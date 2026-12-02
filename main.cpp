#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include "TrayIcon.h"
#include "LauncherWindow.h"
#include "Config.h"
#include "resource.h"

// Ensure common controls are initialized
#pragma comment(lib, "comctl32.lib")

// Global variables
TrayIcon* g_pTrayIcon = nullptr;
LauncherWindow* g_pLauncherWindow = nullptr;
HWND g_hMainWnd = nullptr;

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            // Initialize common controls for subclassing and visual styles
            INITCOMMONCONTROLSEX icex;
            icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
            icex.dwICC = ICC_STANDARD_CLASSES;
            InitCommonControlsEx(&icex);

            // Create Launcher Window
            g_pLauncherWindow = new LauncherWindow();
            if (!g_pLauncherWindow->Create((HINSTANCE)GetWindowLongPtrW(hwnd, GWLP_HINSTANCE))) {
                MessageBoxW(hwnd, L"Failed to create Launcher Window", L"Error", MB_ICONERROR);
                return -1;
            }

            // Create Tray Icon
            g_pTrayIcon = new TrayIcon(hwnd, 1);
            HINSTANCE hInstance = (HINSTANCE)GetWindowLongPtrW(hwnd, GWLP_HINSTANCE);
            HICON hIcon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
            if (!hIcon) {
                hIcon = LoadIcon(NULL, IDI_APPLICATION); // Fallback standard icon
            }
            g_pTrayIcon->Create(hIcon, L"Quick Launcher");

            // Register global hotkey
            UINT modifiers = 0;
            UINT vk = 0;
            Config::LoadHotkey(modifiers, vk);
            RegisterHotKey(hwnd, 1001, modifiers, vk);

            return 0;
        }

        case WM_TRAYICON: {
            switch (lParam) {
                case WM_LBUTTONUP:
                    if (g_pLauncherWindow) {
                        g_pLauncherWindow->Toggle();
                    }
                    break;
                case WM_RBUTTONUP: {
                    POINT pt;
                    GetCursorPos(&pt);
                    if (g_pTrayIcon) {
                        g_pTrayIcon->ShowContextMenu(pt.x, pt.y);
                    }
                    break;
                }
            }
            return 0;
        }

        case WM_COMMAND: {
            int wmId = LOWORD(wParam);
            switch (wmId) {
                case ID_TRAY_OPEN:
                    if (g_pLauncherWindow) {
                        g_pLauncherWindow->Show();
                    }
                    break;
                case ID_TRAY_RELOAD:
                    if (g_pLauncherWindow) {
                        g_pLauncherWindow->ReloadItems();
                    }
                    break;
                case ID_TRAY_SETTINGS: {
                    if (g_pLauncherWindow) {
                        g_pLauncherWindow->Show();
                        g_pLauncherWindow->ShowSettingsDialog();
                    }
                    break;
                }
                case 2006: { // Reload Hotkey Settings
                    UnregisterHotKey(hwnd, 1001);
                    UINT modifiers = 0;
                    UINT vk = 0;
                    Config::LoadHotkey(modifiers, vk);
                    RegisterHotKey(hwnd, 1001, modifiers, vk);
                    break;
                }
                case ID_TRAY_STARTUP: {
                    bool current = Config::GetStartWithWindows();
                    Config::SetStartWithWindows(!current);
                    break;
                }
                case ID_TRAY_EXIT:
                    DestroyWindow(hwnd);
                    break;
            }
            return 0;
        }

        case WM_HOTKEY: {
            if (wParam == 1001) {
                if (g_pLauncherWindow) {
                    g_pLauncherWindow->Toggle();
                }
            }
            return 0;
        }

        case WM_DESTROY:
            UnregisterHotKey(hwnd, 1001);
            if (g_pTrayIcon) {
                delete g_pTrayIcon;
                g_pTrayIcon = nullptr;
            }
            if (g_pLauncherWindow) {
                delete g_pLauncherWindow;
                g_pLauncherWindow = nullptr;
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    // Set DPI awareness dynamically for per-monitor V2 support on modern Windows
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        typedef BOOL (WINAPI* PFN_SetProcessDpiAwarenessContext)(void*);
        PFN_SetProcessDpiAwarenessContext pSetDpi = (PFN_SetProcessDpiAwarenessContext)GetProcAddress(hUser32, "SetProcessDpiAwarenessContext");
        if (pSetDpi) {
            pSetDpi((void*)-4); // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
        } else {
            SetProcessDPIAware(); // Fallback for older OS versions
        }
    } else {
        SetProcessDPIAware();
    }

    // Prevent multiple instances of the app
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\QuickLauncherMutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // App is already running
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    WNDCLASSEXW wcx = {};
    wcx.cbSize = sizeof(WNDCLASSEXW);
    wcx.lpfnWndProc = MainWndProc;
    wcx.hInstance = hInstance;
    wcx.lpszClassName = L"QuickLauncherMainClass";
    wcx.hIcon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED);

    if (!RegisterClassExW(&wcx)) {
        return 0;
    }

    // Message-only window or hidden window to anchor the tray icon
    g_hMainWnd = CreateWindowExW(
        0, L"QuickLauncherMainClass", L"Quick Launcher Main",
        0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, hInstance, nullptr
    );

    if (!g_hMainWnd) {
        return 0;
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (hMutex) {
        ReleaseMutex(hMutex);
        CloseHandle(hMutex);
    }

    return (int)msg.wParam;
}
