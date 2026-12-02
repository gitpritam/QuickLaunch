#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <gdiplus.h>
#include "TrayIcon.h"
#include "LauncherWindow.h"
#include "Config.h"
#include "resource.h"

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#endif

#define HOTKEY_ID 1001

// Global variables
TrayIcon* g_pTrayIcon = nullptr;
LauncherWindow* g_pLauncherWindow = nullptr;
HWND g_hMainWnd = nullptr;
UINT g_wmTaskbarCreated = 0;
UINT g_wmShowLauncher = 0;

static bool RegisterConfiguredHotkey(HWND hwnd) {
    UINT modifiers = 0;
    UINT vk = 0;
    Config::LoadHotkey(modifiers, vk);
    bool pm = false, coe = false;
    int expD = 7, maxH = 1000;
    UINT clipMod = MOD_CONTROL | MOD_SHIFT, clipVk = 'V';
    Config::LoadClipboardSettings(pm, expD, maxH, coe, clipMod, clipVk);
    return RegisterHotKey(hwnd, HOTKEY_ID, modifiers, vk) != FALSE &&
           (RegisterHotKey(hwnd, 2, clipMod | MOD_NOREPEAT, clipVk) != FALSE || true);
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_wmTaskbarCreated && msg == g_wmTaskbarCreated) {
        if (g_pTrayIcon) {
            g_pTrayIcon->Recreate();
        }
        return 0;
    }

    if (g_wmShowLauncher && msg == g_wmShowLauncher) {
        if (g_pLauncherWindow) {
            g_pLauncherWindow->Show();
        }
        return 0;
    }

    switch (msg) {
        case WM_CREATE: {
            // Initialize common controls for subclassing and visual styles
            INITCOMMONCONTROLSEX icex;
            icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
            icex.dwICC = ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES | ICC_UPDOWN_CLASS;
            InitCommonControlsEx(&icex);

            HINSTANCE hInstance = (HINSTANCE)GetWindowLongPtrW(hwnd, GWLP_HINSTANCE);

            // Create Launcher Window
            g_pLauncherWindow = new LauncherWindow();
            if (!g_pLauncherWindow->Create(hInstance)) {
                delete g_pLauncherWindow;
                g_pLauncherWindow = nullptr;
                MessageBoxW(hwnd, L"Failed to create Launcher Window", L"Error", MB_ICONERROR);
                return -1;
            }

            // Create Tray Icon
            g_pTrayIcon = new TrayIcon(hwnd, 1);
            HICON hIcon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
            if (!hIcon) {
                hIcon = LoadIconW(nullptr, IDI_APPLICATION);
            }
            g_pTrayIcon->Create(hIcon, L"Quick Launcher");

            AddClipboardFormatListener(hwnd);

            // Register global hotkey
            if (!RegisterConfiguredHotkey(hwnd)) {
                g_pTrayIcon->ShowNotification(
                    L"Quick Launcher",
                    L"Could not register global shortcut key. It may be in use by another application.",
                    NIIF_WARNING
                );
            }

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

        case WM_RELOAD_HOTKEY: {
            UnregisterHotKey(hwnd, HOTKEY_ID);
            return RegisterConfiguredHotkey(hwnd) ? TRUE : FALSE;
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
                case ID_TRAY_SETTINGS:
                    if (g_pLauncherWindow) {
                        g_pLauncherWindow->Show();
                        g_pLauncherWindow->ShowSettingsDialog();
                    }
                    break;
                case ID_TRAY_IMPORT_EXPORT:
                    if (g_pLauncherWindow) {
                        g_pLauncherWindow->Show();
                        g_pLauncherWindow->ShowBackupDialog();
                    }
                    break;
                case ID_TRAY_SHOW_PATH:
                    if (g_pLauncherWindow) {
                        g_pLauncherWindow->ToggleShowPath();
                    } else {
                        Config::SaveShowPath(!Config::LoadShowPath());
                    }
                    break;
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
            if (wParam == HOTKEY_ID && g_pLauncherWindow) {
                g_pLauncherWindow->OpenQuickLaunchTab();
            } else if (wParam == 2 && g_pLauncherWindow) {
                g_pLauncherWindow->OpenClipboardTab();
            }
            return 0;
        }

        case WM_CLIPBOARDUPDATE:
            if (g_pLauncherWindow) {
                g_pLauncherWindow->OnClipboardUpdate();
            }
            return 0;

        case WM_DESTROY:
            RemoveClipboardFormatListener(hwnd);
            UnregisterHotKey(hwnd, HOTKEY_ID);
            UnregisterHotKey(hwnd, 2);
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
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    // Set DPI awareness dynamically for per-monitor V2 support on modern Windows
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        typedef BOOL (WINAPI* PFN_SetProcessDpiAwarenessContext)(void*);
        FARPROC rawProc = GetProcAddress(hUser32, "SetProcessDpiAwarenessContext");
        if (rawProc) {
            PFN_SetProcessDpiAwarenessContext pSetDpi = reinterpret_cast<PFN_SetProcessDpiAwarenessContext>(reinterpret_cast<void*>(rawProc));
            pSetDpi((void*)-4); // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
        } else {
            SetProcessDPIAware();
        }
    } else {
        SetProcessDPIAware();
    }

    g_wmShowLauncher = RegisterWindowMessageW(L"QuickLauncher_ShowWindow");
    g_wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    // Prevent multiple instances of the app
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\QuickLauncherMutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND hwndExisting = FindWindowW(L"QuickLauncherMainClass", nullptr);
        if (hwndExisting && g_wmShowLauncher) {
            PostMessageW(hwndExisting, g_wmShowLauncher, 0, 0);
        }
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    struct GdiplusGuard {
        ULONG_PTR token = 0;
        GdiplusGuard() {
            Gdiplus::GdiplusStartupInput input;
            Gdiplus::GdiplusStartup(&token, &input, nullptr);
        }
        ~GdiplusGuard() {
            if (token) Gdiplus::GdiplusShutdown(token);
        }
    } gdiplusGuard;

    WNDCLASSEXW wcx = {};
    wcx.cbSize = sizeof(WNDCLASSEXW);
    wcx.lpfnWndProc = MainWndProc;
    wcx.hInstance = hInstance;
    wcx.lpszClassName = L"QuickLauncherMainClass";
    wcx.hIcon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED);

    if (!RegisterClassExW(&wcx)) {
        if (hMutex) {
            ReleaseMutex(hMutex);
            CloseHandle(hMutex);
        }
        return 0;
    }

    // Hidden top-level owner window (receives TaskbarCreated broadcasts and supports SetForegroundWindow)
    g_hMainWnd = CreateWindowExW(
        0, L"QuickLauncherMainClass", L"Quick Launcher Main",
        WS_OVERLAPPED, 0, 0, 0, 0,
        nullptr, nullptr, hInstance, nullptr
    );

    if (!g_hMainWnd) {
        if (hMutex) {
            ReleaseMutex(hMutex);
            CloseHandle(hMutex);
        }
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
