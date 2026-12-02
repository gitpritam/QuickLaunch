#include "LauncherWindow.h"
#include "Config.h"
#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>
#include <cwctype>
#include <shlobj.h>
#include <algorithm>

#pragma comment(lib, "comctl32.lib")

#define TIMER_TICK 1
#define TIMER_INTERVAL 16 // ~60fps
#define ITEM_HEIGHT 54
#define HEADER_HEIGHT 40
#define TABS_Y 40
#define TABS_HEIGHT 30
#define SEARCH_BOX_Y 75
#define SEARCH_BOX_HEIGHT 45
#define LIST_Y (SEARCH_BOX_Y + SEARCH_BOX_HEIGHT + 10)

// Custom message to handle closing popup from hook thread / background context safely
#define WM_CLOSE_POPUP (WM_USER + 12)

LauncherWindow* LauncherWindow::s_pInstance = nullptr;
HHOOK LauncherWindow::s_hMouseHook = nullptr;

LauncherWindow::LauncherWindow() {
    s_pInstance = this;
    
    // Create fonts
    m_hFontTitle = CreateFontW(16, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    m_hFontPath = CreateFontW(12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    m_hFontSearch = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

LauncherWindow::~LauncherWindow() {
    UninstallMouseHook();
    
    if (m_hFontTitle) DeleteObject(m_hFontTitle);
    if (m_hFontPath) DeleteObject(m_hFontPath);
    if (m_hFontSearch) DeleteObject(m_hFontSearch);

    for (auto& item : m_allItems) {
        if (item.hIcon) {
            DestroyIcon(item.hIcon);
        }
    }

    if (s_pInstance == this) {
        s_pInstance = nullptr;
    }
}

bool LauncherWindow::Create(HINSTANCE hInstance) {
    m_hInstance = hInstance;

    // Load window geometry settings
    std::wstring theme;
    Config::LoadSettings(m_x, m_y, m_width, m_height, theme);
    Config::LoadProfiles(m_profiles, m_activeProfile);
    m_windowPinned = Config::LoadPinnedState();
    // Reset selection/hover states
    m_selectedIndex = 0;
    m_hoveredIndex = -1;

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = LauncherWindow::WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"QuickLauncherWindowClass";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);

    RegisterClassExW(&wc);

    m_hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED,
        L"QuickLauncherWindowClass",
        L"Quick Launcher",
        WS_POPUP,
        CW_USEDEFAULT, CW_USEDEFAULT, m_width, m_height,
        nullptr, nullptr, hInstance, this
    );

    if (!m_hwnd) return false;

    DragAcceptFiles(m_hwnd, TRUE);
    ChangeWindowMessageFilterEx(m_hwnd, WM_DROPFILES, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(m_hwnd, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(m_hwnd, 0x0049, MSGFLT_ALLOW, nullptr);

    // Create custom-styled Edit control inside the search box region
    m_hwndEdit = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        44, SEARCH_BOX_Y + 10, m_width - 64, 17,
        m_hwnd, nullptr, hInstance, nullptr
    );

    if (m_hwndEdit) {
        SendMessageW(m_hwndEdit, WM_SETFONT, (WPARAM)m_hFontSearch, TRUE);
        SendMessageW(m_hwndEdit, EM_SETCUEBANNER, FALSE, (LPARAM)L"Search files, folders...");
        // Subclass edit control to capture key events like arrow keys, enter, esc
        SetWindowSubclass(m_hwndEdit, LauncherWindow::EditSubclassProc, 0, (DWORD_PTR)this);
    }

    // Set rounded corners using DWM or window region (16px radius)
    RECT rc;
    GetWindowRect(m_hwnd, &rc);
    HRGN hRgn = CreateRoundRectRgn(0, 0, rc.right - rc.left + 1, rc.bottom - rc.top + 1, 16, 16);
    SetWindowRgn(m_hwnd, hRgn, TRUE);

    // Initial opacity is 0
    SetLayeredWindowAttributes(m_hwnd, 0, 0, LWA_ALPHA);

    ReloadItems();

    return true;
}

void LauncherWindow::SetItems(const std::vector<LauncherItem>& items) {
    for (auto& item : m_allItems) {
        if (item.hIcon) DestroyIcon(item.hIcon);
    }
    m_allItems = items;
    FilterItems();
}

void LauncherWindow::ReloadItems() {
    SetItems(Config::LoadLauncherItems());
}

void LauncherWindow::FilterItems() {
    ScrollToActiveProfileTab();
    std::stable_sort(m_allItems.begin(), m_allItems.end(), [](const LauncherItem& a, const LauncherItem& b) {
        if (a.pinned != b.pinned) {
            return a.pinned && !b.pinned;
        }
        return a.launchCount > b.launchCount;
    });

    std::wstring filter;
    if (m_hwndEdit) {
        int len = GetWindowTextLengthW(m_hwndEdit);
        if (len > 0) {
            std::vector<wchar_t> buf(len + 1);
            GetWindowTextW(m_hwndEdit, buf.data(), len + 1);
            filter = buf.data();
            std::transform(filter.begin(), filter.end(), filter.begin(), ::towlower);
        }
    }

    m_filteredIndices.clear();
    for (size_t i = 0; i < m_allItems.size(); ++i) {
        std::wstring itemProfile = m_allItems[i].profile.empty() ? L"Default" : m_allItems[i].profile;
        if (_wcsicmp(itemProfile.c_str(), m_activeProfile.c_str()) != 0) {
            continue;
        }

        if (filter.empty()) {
            m_filteredIndices.push_back(i);
            continue;
        }

        std::wstring titleLower = m_allItems[i].title;
        std::wstring pathLower = m_allItems[i].path;
        std::transform(titleLower.begin(), titleLower.end(), titleLower.begin(), ::towlower);
        std::transform(pathLower.begin(), pathLower.end(), pathLower.begin(), ::towlower);

        if (titleLower.find(filter) != std::wstring::npos || pathLower.find(filter) != std::wstring::npos) {
            m_filteredIndices.push_back(i);
        }
    }

    m_selectedIndex = 0;
    m_hoveredIndex = -1;
    m_targetScrollOffset = 0;
    m_scrollOffset = 0;

    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void LauncherWindow::PositionNearTrayOrCursor() {
    if (m_x != CW_USEDEFAULT && m_y != CW_USEDEFAULT) {
        POINT ptSaved = { m_x + 10, m_y + 10 };
        HMONITOR hMonitor = MonitorFromPoint(ptSaved, MONITOR_DEFAULTTONULL);
        if (hMonitor) {
            SetWindowPos(m_hwnd, HWND_TOPMOST, m_x, m_y, m_width, m_height, SWP_NOACTIVATE | SWP_NOSIZE);
            return;
        }
    }

    POINT pt = {};
    GetCursorPos(&pt);

    // Try to find the taskbar position
    APPBARDATA abd = {};
    abd.cbSize = sizeof(APPBARDATA);
    SHAppBarMessage(ABM_GETTASKBARPOS, &abd);

    int targetX = pt.x - m_width / 2;
    int targetY = pt.y - m_height / 2;

    // Check taskbar edge to position window elegantly near the tray icon
    if (abd.hWnd) {
        switch (abd.uEdge) {
            case ABE_BOTTOM:
                targetX = abd.rc.right - m_width - 20;
                targetY = abd.rc.top - m_height - 10;
                break;
            case ABE_TOP:
                targetX = abd.rc.right - m_width - 20;
                targetY = abd.rc.bottom + 10;
                break;
            case ABE_LEFT:
                targetX = abd.rc.right + 10;
                targetY = abd.rc.bottom - m_height - 20;
                break;
            case ABE_RIGHT:
                targetX = abd.rc.left - m_width - 10;
                targetY = abd.rc.bottom - m_height - 20;
                break;
        }
    }

    // Ensure it fits within the working area of the monitor
    HMONITOR hMonitor = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(MONITORINFO);
    GetMonitorInfoW(hMonitor, &mi);

    if (targetX < mi.rcWork.left) targetX = mi.rcWork.left + 10;
    if (targetX + m_width > mi.rcWork.right) targetX = mi.rcWork.right - m_width - 10;
    if (targetY < mi.rcWork.top) targetY = mi.rcWork.top + 10;
    if (targetY + m_height > mi.rcWork.bottom) targetY = mi.rcWork.bottom - m_height - 10;

    SetWindowPos(m_hwnd, HWND_TOPMOST, targetX, targetY, m_width, m_height, SWP_NOACTIVATE | SWP_NOSIZE);
}

void LauncherWindow::Show() {
    if (m_visible && !m_animating) return;

    PositionNearTrayOrCursor();
    ShowWindow(m_hwnd, SW_SHOW);
    SetForegroundWindow(m_hwnd);
    if (m_hwndEdit) {
        SetFocus(m_hwndEdit);
    }

    m_visible = true;
    InstallMouseHook(this);
    StartFade(true);
}

void LauncherWindow::Hide() {
    if (!m_visible && !m_animating) return;

    UninstallMouseHook();
    StartFade(false);
}

void LauncherWindow::Toggle() {
    if (m_visible) {
        Hide();
    } else {
        Show();
    }
}

void LauncherWindow::StartFade(bool fadeIn) {
    m_animating = true;
    m_fadingIn = fadeIn;
    SetTimer(m_hwnd, TIMER_TICK, TIMER_INTERVAL, nullptr);
}

void LauncherWindow::StopFade() {
    KillTimer(m_hwnd, TIMER_TICK);
    m_animating = false;
}

void LauncherWindow::InstallMouseHook(LauncherWindow* pWindow) {
    s_pInstance = pWindow;
    if (!s_hMouseHook) {
        s_hMouseHook = SetWindowsHookExW(WH_MOUSE_LL, LauncherWindow::MouseHookProc, GetModuleHandle(NULL), 0);
    }
}

void LauncherWindow::UninstallMouseHook() {
    if (s_hMouseHook) {
        UnhookWindowsHookEx(s_hMouseHook);
        s_hMouseHook = nullptr;
    }
}

LRESULT CALLBACK LauncherWindow::MouseHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && s_pInstance) {
        if (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN || wParam == WM_MBUTTONDOWN || wParam == WM_NCLBUTTONDOWN) {
            HWND hwndLauncher = s_pInstance->GetHWND();

            // Use GetCursorPos to get the point in our process DPI space
            POINT pt;
            GetCursorPos(&pt);

            // 1. Check if the mouse is physically inside the launcher's window rect
            RECT rc;
            GetWindowRect(hwndLauncher, &rc);
            if (PtInRect(&rc, pt)) {
                return CallNextHookEx(nullptr, nCode, wParam, lParam);
            }

            // 2. Check by window handle (handles child windows or edit box)
            HWND hwndClicked = WindowFromPoint(pt);
            if (hwndClicked == hwndLauncher || IsChild(hwndLauncher, hwndClicked)) {
                return CallNextHookEx(nullptr, nCode, wParam, lParam);
            }

            // 3. Check if it's a standard context menu click
            wchar_t className[256];
            if (hwndClicked && GetClassNameW(hwndClicked, className, 256)) {
                if (wcscmp(className, L"#32768") == 0) {
                    return CallNextHookEx(nullptr, nCode, wParam, lParam);
                }
            }

            // Clicked outside launcher! Close it.
            PostMessageW(hwndLauncher, WM_CLOSE_POPUP, 0, 0);
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK LauncherWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    LauncherWindow* pThis = nullptr;
    if (msg == WM_NCCREATE) {
        CREATESTRUCTW* pCreate = (CREATESTRUCTW*)lParam;
        pThis = (LauncherWindow*)pCreate->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)pThis);
    } else {
        pThis = (LauncherWindow*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }

    if (pThis) {
        return pThis->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT LauncherWindow::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CLOSE_POPUP: {
            if (!m_windowPinned) {
                Hide();
            }
            return 0;
        }
        case WM_ACTIVATEAPP: {
            if (wParam == FALSE && !m_windowPinned) {
                // Application lost activation, hide launcher
                Hide();
            }
            return 0;
        }
        case WM_DROPFILES: {
            HDROP hDrop = (HDROP)wParam;
            UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < count; ++i) {
                wchar_t szPath[MAX_PATH];
                if (DragQueryFileW(hDrop, i, szPath, MAX_PATH)) {
                    std::wstring path(szPath);
                    
                    // Check duplicate
                    bool exists = false;
                    for (const auto& item : m_allItems) {
                        if (_wcsicmp(item.path.c_str(), path.c_str()) == 0) {
                            exists = true;
                            break;
                        }
                    }
                    if (exists) continue;

                    std::wstring title = path.substr(path.find_last_of(L"\\/") + 1);
                    if (title.empty()) title = path;

                    LauncherItem item;
                    item.title = title;
                    item.path = path;
                    item.profile = m_activeProfile;
                    m_allItems.push_back(item);
                }
            }
            DragFinish(hDrop);
            Config::SaveLauncherItems(m_allItems);
            FilterItems();
            return 0;
        }
        case WM_NCHITTEST: {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hwnd, &pt);
            if (PtInRect(&m_rcPlusButton, pt) || PtInRect(&m_rcPinButton, pt)) {
                return HTCLIENT;
            }
            if (pt.y < HEADER_HEIGHT) {
                return HTCAPTION; // behave like a title bar
            }
            return HTCLIENT;
        }
        case WM_SIZE: {
            OnSize(LOWORD(lParam), HIWORD(lParam));
            return 0;
        }
        case WM_COMMAND: {
            if (HIWORD(wParam) == EN_CHANGE && (HWND)lParam == m_hwndEdit) {
                FilterItems();
            }
            return 0;
        }
        case WM_TIMER: {
            if (wParam == TIMER_TICK) {
                bool needsRedraw = false;

                // Handle fading
                if (m_animating) {
                    if (m_fadingIn) {
                        if (m_alpha < 255 - 30) {
                            m_alpha += 30;
                        } else {
                            m_alpha = 255;
                            StopFade();
                        }
                    } else {
                        if (m_alpha > 30) {
                            m_alpha -= 30;
                        } else {
                            m_alpha = 0;
                            StopFade();
                            ShowWindow(m_hwnd, SW_HIDE);
                            m_visible = false;
                        }
                    }
                    SetLayeredWindowAttributes(m_hwnd, 0, m_alpha, LWA_ALPHA);
                }

                // Handle smooth scrolling
                if (m_scrollOffset != m_targetScrollOffset) {
                    int diff = m_targetScrollOffset - m_scrollOffset;
                    int step = diff / 4;
                    if (step == 0) {
                        step = (diff > 0) ? 1 : -1;
                    }
                    m_scrollOffset += step;
                    if (abs(m_targetScrollOffset - m_scrollOffset) < 2) {
                        m_scrollOffset = m_targetScrollOffset;
                    }
                    needsRedraw = true;
                }

                if (needsRedraw || m_animating) {
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                } else if (!m_animating && m_scrollOffset == m_targetScrollOffset) {
                    // No animations running, we can pause the timer
                    KillTimer(hwnd, TIMER_TICK);
                }
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
            int linesToScroll = zDelta / WHEEL_DELTA;

            // Check if mouse is over the profile tabs area
            POINT ptMouse;
            GetCursorPos(&ptMouse);
            ScreenToClient(hwnd, &ptMouse);

            if (ptMouse.y >= TABS_Y && ptMouse.y < TABS_Y + TABS_HEIGHT) {
                int totalWidth = 0;
                HDC hdc = GetDC(hwnd);
                HGDIOBJ oldFont = SelectObject(hdc, m_hFontPath);
                for (const auto& name : m_profiles) {
                    SIZE textSize;
                    GetTextExtentPoint32W(hdc, name.c_str(), (int)name.length(), &textSize);
                    totalWidth += (textSize.cx + 24) + 8;
                }
                SelectObject(hdc, oldFont);
                ReleaseDC(hwnd, hdc);

                int maxScroll = totalWidth - (m_width - 40);
                if (maxScroll < 0) maxScroll = 0;

                m_profileScrollOffset -= linesToScroll * 20; // 20px per notch scroll
                m_profileScrollOffset = std::clamp(m_profileScrollOffset, 0, maxScroll);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }

            int maxScroll = (int)(m_filteredIndices.size() * ITEM_HEIGHT) - (m_height - LIST_Y);
            if (maxScroll < 0) maxScroll = 0;

            m_targetScrollOffset -= linesToScroll * ITEM_HEIGHT;
            m_targetScrollOffset = std::clamp(m_targetScrollOffset, 0, maxScroll);

            SetTimer(hwnd, TIMER_TICK, TIMER_INTERVAL, nullptr);
            return 0;
        }
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            POINT ptMouse = { x, y };

            // Check Plus Button hover
            bool isOverPlus = PtInRect(&m_rcPlusButton, ptMouse) != FALSE;
            if (isOverPlus != m_hoveredPlusButton) {
                m_hoveredPlusButton = isOverPlus;
                InvalidateRect(hwnd, &m_rcPlusButton, FALSE);
            }

            // Check Pin Button hover
            bool isOverPin = PtInRect(&m_rcPinButton, ptMouse) != FALSE;
            if (isOverPin != m_hoveredPinButton) {
                m_hoveredPinButton = isOverPin;
                InvalidateRect(hwnd, &m_rcPinButton, FALSE);
            }

            // Check Profile Tabs hover
            int hoveredTab = -1;
            for (size_t i = 0; i < m_profileTabs.size(); ++i) {
                if (PtInRect(&m_profileTabs[i].rect, ptMouse)) {
                    hoveredTab = (int)i;
                    break;
                }
            }
            if (hoveredTab != m_hoveredProfileIndex) {
                m_hoveredProfileIndex = hoveredTab;
                InvalidateRect(hwnd, nullptr, FALSE);
            }

            if (y >= LIST_Y) {
                int relativeY = y - LIST_Y + m_scrollOffset;
                int hoverIdx = relativeY / ITEM_HEIGHT;
                if (hoverIdx >= 0 && (size_t)hoverIdx < m_filteredIndices.size()) {
                    if (m_hoveredIndex != hoverIdx) {
                        m_hoveredIndex = hoverIdx;
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                } else {
                    if (m_hoveredIndex != -1) {
                        m_hoveredIndex = -1;
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                }
            } else {
                if (m_hoveredIndex != -1) {
                    m_hoveredIndex = -1;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }

            // Track mouse to clear hover when mouse leaves window
            TRACKMOUSEEVENT tme = {};
            tme.cbSize = sizeof(TRACKMOUSEEVENT);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd;
            TrackMouseEvent(&tme);

            return 0;
        }
        case WM_MOUSELEAVE: {
            bool needsRedraw = false;
            if (m_hoveredIndex != -1) {
                m_hoveredIndex = -1;
                needsRedraw = true;
            }
            if (m_hoveredPlusButton) {
                m_hoveredPlusButton = false;
                needsRedraw = true;
            }
            if (m_hoveredPinButton) {
                m_hoveredPinButton = false;
                needsRedraw = true;
            }
            if (m_hoveredProfileIndex != -1) {
                m_hoveredProfileIndex = -1;
                needsRedraw = true;
            }
            if (needsRedraw) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT ptMouse = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            if (PtInRect(&m_rcPlusButton, ptMouse)) {
                ShowPlusMenu();
                return 0;
            }
            if (PtInRect(&m_rcPinButton, ptMouse)) {
                m_windowPinned = !m_windowPinned;
                Config::SavePinnedState(m_windowPinned);
                InvalidateRect(hwnd, &m_rcPinButton, FALSE);
                return 0;
            }

            // Check Profile Tabs click
            for (size_t i = 0; i < m_profileTabs.size(); ++i) {
                if (PtInRect(&m_profileTabs[i].rect, ptMouse)) {
                    m_activeProfile = m_profileTabs[i].name;
                    Config::SaveProfiles(m_profiles, m_activeProfile);
                    FilterItems();
                    return 0;
                }
            }

            if (ptMouse.y >= LIST_Y) {
                int relativeY = ptMouse.y - LIST_Y + m_scrollOffset;
                int clickIdx = relativeY / ITEM_HEIGHT;
                if (clickIdx >= 0 && (size_t)clickIdx < m_filteredIndices.size()) {
                    m_selectedIndex = clickIdx;
                    LaunchSelected();
                }
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            POINT ptMouse = { x, y };

            // Check Profile Tabs right-click
            for (size_t i = 0; i < m_profileTabs.size(); ++i) {
                if (PtInRect(&m_profileTabs[i].rect, ptMouse)) {
                    POINT ptScreen = ptMouse;
                    ClientToScreen(hwnd, &ptScreen);
                    ShowProfileContextMenu(i, ptScreen);
                    return 0;
                }
            }

            if (y >= LIST_Y) {
                int relativeY = y - LIST_Y + m_scrollOffset;
                int clickIdx = relativeY / ITEM_HEIGHT;
                if (clickIdx >= 0 && (size_t)clickIdx < m_filteredIndices.size()) {
                    m_selectedIndex = clickIdx;
                    POINT pt = { x, y };
                    ClientToScreen(hwnd, &pt);
                    ShowItemContextMenu(clickIdx, pt);
                }
            }
            return 0;
        }
        case WM_PAINT: {
            OnPaint(hwnd);
            return 0;
        }
        case WM_DESTROY: {
            // Save position and size settings on close
            RECT rc;
            GetWindowRect(hwnd, &rc);
            Config::SaveSettings(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, L"Dark");
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void LauncherWindow::OnSize(int w, int h) {
    m_width = w;
    m_height = h;

    if (m_hwndEdit) {
        SetWindowPos(m_hwndEdit, nullptr, 44, SEARCH_BOX_Y + 11, m_width - 64, 18, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    RECT rc;
    GetWindowRect(m_hwnd, &rc);
    HRGN hRgn = CreateRoundRectRgn(0, 0, m_width + 1, m_height + 1, 16, 16);
    SetWindowRgn(m_hwnd, hRgn, TRUE);
}

void LauncherWindow::DrawItem(HDC hdc, int index, const RECT& rect, bool selected, bool hovered) {
    size_t actualIdx = m_filteredIndices[index];
    LauncherItem& item = m_allItems[actualIdx];

    // Lazy load the icon
    if (!item.iconLoaded) {
        SHFILEINFOW sfi = {};
        DWORD_PTR res = SHGetFileInfoW(
            item.path.c_str(),
            0,
            &sfi,
            sizeof(sfi),
            SHGFI_ICON | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES
        );
        if (res && sfi.hIcon) {
            item.hIcon = sfi.hIcon;
        }
        item.iconLoaded = true;
    }

    // Set background color for item base
    HBRUSH hBgBrush = CreateSolidBrush(RGB(18, 18, 18));
    FillRect(hdc, &rect, hBgBrush);
    DeleteObject(hBgBrush);

    if (selected || hovered) {
        COLORREF bgCol = selected ? RGB(99, 102, 241) : RGB(32, 32, 32);
        HBRUSH hHighlightBrush = CreateSolidBrush(bgCol);
        HPEN hNullPen = CreatePen(PS_NULL, 0, 0);
        HGDIOBJ oldPen = SelectObject(hdc, hNullPen);
        HGDIOBJ oldBrush = SelectObject(hdc, hHighlightBrush);

        RECT rcHighlight = rect;
        rcHighlight.left += 8;
        rcHighlight.right -= 8;
        rcHighlight.top += 4;
        rcHighlight.bottom -= 4;

        RoundRect(hdc, rcHighlight.left, rcHighlight.top, rcHighlight.right, rcHighlight.bottom, 8, 8);

        SelectObject(hdc, oldPen);
        SelectObject(hdc, oldBrush);
        DeleteObject(hHighlightBrush);
        DeleteObject(hNullPen);
    }

    // Draw Icon
    if (item.hIcon) {
        DrawIconEx(hdc, rect.left + 20, rect.top + (ITEM_HEIGHT - 16) / 2, item.hIcon, 16, 16, 0, nullptr, DI_NORMAL);
    }

    // Draw Title
    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, m_hFontTitle);
    SetTextColor(hdc, selected ? RGB(255, 255, 255) : (hovered ? RGB(245, 245, 245) : RGB(220, 220, 220)));
    std::wstring displayTitle = item.title;
    if (item.pinned) {
        displayTitle += L" \u2605"; // Star icon suffix
    }
    RECT rcTitle = { rect.left + 48, rect.top + 8, rect.right - 20, rect.top + 26 };
    DrawTextW(hdc, displayTitle.c_str(), (int)displayTitle.length(), &rcTitle, DT_LEFT | DT_NOPREFIX | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Draw Path
    SelectObject(hdc, m_hFontPath);
    SetTextColor(hdc, selected ? RGB(220, 224, 254) : (hovered ? RGB(170, 170, 170) : RGB(140, 140, 140)));
    
    std::wstring pathStr = item.path;
    RECT rcPath = { rect.left + 48, rect.top + 28, rect.right - 20, rect.bottom - 4 };
    DrawTextW(hdc, pathStr.c_str(), (int)pathStr.length(), &rcPath, DT_LEFT | DT_NOPREFIX | DT_SINGLELINE | DT_END_ELLIPSIS);
}

void LauncherWindow::OnPaint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);

    // Double buffering
    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBM = CreateCompatibleBitmap(hdc, m_width, m_height);
    HGDIOBJ oldBM = SelectObject(memDC, memBM);

    // Background
    HBRUSH bgBrush = CreateSolidBrush(RGB(18, 18, 18));
    RECT rcClient = { 0, 0, m_width, m_height };
    FillRect(memDC, &rcClient, bgBrush);
    DeleteObject(bgBrush);

    // Title / Header
    SetBkMode(memDC, TRANSPARENT);
    SelectObject(memDC, m_hFontTitle);
    SetTextColor(memDC, RGB(240, 240, 240));
    TextOutW(memDC, 20, 12, L"Quick Launcher", 14);

    // Draw Plus Button
    m_rcPlusButton = { m_width - 36, 12, m_width - 16, 32 };
    if (m_hoveredPlusButton) {
        HBRUSH hBrushHover = CreateSolidBrush(RGB(35, 35, 35));
        HPEN hNullPen = CreatePen(PS_NULL, 0, 0);
        HGDIOBJ oldPenP = SelectObject(memDC, hNullPen);
        HGDIOBJ oldBrushP = SelectObject(memDC, hBrushHover);
        RoundRect(memDC, m_rcPlusButton.left, m_rcPlusButton.top, m_rcPlusButton.right, m_rcPlusButton.bottom, 6, 6);
        SelectObject(memDC, oldPenP);
        SelectObject(memDC, oldBrushP);
        DeleteObject(hBrushHover);
        DeleteObject(hNullPen);
    }
    HPEN plusPen = CreatePen(PS_SOLID, 2, RGB(220, 220, 220));
    HGDIOBJ oldPen2 = SelectObject(memDC, plusPen);
    MoveToEx(memDC, m_width - 26, 17, nullptr);
    LineTo(memDC, m_width - 26, 27);
    MoveToEx(memDC, m_width - 31, 22, nullptr);
    LineTo(memDC, m_width - 21, 22);
    SelectObject(memDC, oldPen2);
    DeleteObject(plusPen);

    // Draw Pin Button
    m_rcPinButton = { m_width - 66, 12, m_width - 46, 32 };
    if (m_hoveredPinButton) {
        HBRUSH hBrushHover = CreateSolidBrush(RGB(35, 35, 35));
        HPEN hNullPen = CreatePen(PS_NULL, 0, 0);
        HGDIOBJ oldPenP = SelectObject(memDC, hNullPen);
        HGDIOBJ oldBrushP = SelectObject(memDC, hBrushHover);
        RoundRect(memDC, m_rcPinButton.left, m_rcPinButton.top, m_rcPinButton.right, m_rcPinButton.bottom, 6, 6);
        SelectObject(memDC, oldPenP);
        SelectObject(memDC, oldBrushP);
        DeleteObject(hBrushHover);
        DeleteObject(hNullPen);
    }
    {
        int cx = m_width - 56;
        int cy = 22;
        COLORREF pinColor = m_windowPinned ? RGB(99, 102, 241) : RGB(130, 130, 130);
        HPEN pinPen = CreatePen(PS_SOLID, 2, pinColor);
        HGDIOBJ oldPenPin = SelectObject(memDC, pinPen);

        if (m_windowPinned) {
            // Pinned state: Vertical pin pointing down, solid looking (filled, or drawn with multiple lines)
            // Head
            MoveToEx(memDC, cx - 4, cy - 5, nullptr);
            LineTo(memDC, cx + 5, cy - 5);
            
            // Neck/Body (thick line)
            HPEN thickPen = CreatePen(PS_SOLID, 4, pinColor);
            HGDIOBJ oldThick = SelectObject(memDC, thickPen);
            MoveToEx(memDC, cx, cy - 4, nullptr);
            LineTo(memDC, cx, cy + 1);
            SelectObject(memDC, oldThick);
            DeleteObject(thickPen);

            // Collar/base
            MoveToEx(memDC, cx - 5, cy + 1, nullptr);
            LineTo(memDC, cx + 6, cy + 1);

            // Needle
            MoveToEx(memDC, cx, cy + 1, nullptr);
            LineTo(memDC, cx, cy + 9);
        } else {
            // Unpinned state: Tilted/diagonal pin pointing down-left
            // Needle:
            MoveToEx(memDC, cx - 1, cy + 1, nullptr);
            LineTo(memDC, cx - 7, cy + 7);
            
            // Collar:
            MoveToEx(memDC, cx - 4, cy - 4, nullptr);
            LineTo(memDC, cx + 4, cy + 4);

            // Neck:
            MoveToEx(memDC, cx, cy, nullptr);
            LineTo(memDC, cx + 4, cy - 4);

            // Head:
            MoveToEx(memDC, cx + 1, cy - 7, nullptr);
            LineTo(memDC, cx + 7, cy - 1);
        }

        SelectObject(memDC, oldPenPin);
        DeleteObject(pinPen);
    }

    // Draw Profiles Tabs
    m_profileTabs.clear();
    HRGN hTabsClipRgn = CreateRectRgn(20, TABS_Y, m_width - 20, TABS_Y + TABS_HEIGHT);
    SelectClipRgn(memDC, hTabsClipRgn);

    int currentX = 20 - m_profileScrollOffset;
    SelectObject(memDC, m_hFontPath);

    for (size_t i = 0; i < m_profiles.size(); ++i) {
        std::wstring name = m_profiles[i];
        SIZE textSize;
        GetTextExtentPoint32W(memDC, name.c_str(), (int)name.length(), &textSize);

        int tabWidth = textSize.cx + 24;
        int tabHeight = 22;
        RECT rcTab = { currentX, TABS_Y + (TABS_HEIGHT - tabHeight)/2, currentX + tabWidth, TABS_Y + (TABS_HEIGHT - tabHeight)/2 + tabHeight };

        ProfileTabRect tr;
        tr.rect = rcTab;
        tr.name = name;
        m_profileTabs.push_back(tr);

        bool isActive = (name == m_activeProfile);
        bool isHovered = ((int)i == m_hoveredProfileIndex);

        COLORREF bgCol = isActive ? RGB(99, 102, 241) : (isHovered ? RGB(45, 45, 45) : RGB(28, 28, 28));
        COLORREF fgCol = isActive ? RGB(255, 255, 255) : (isHovered ? RGB(240, 240, 240) : RGB(150, 150, 150));

        HBRUSH hTabBrush = CreateSolidBrush(bgCol);
        HPEN hNullPen = CreatePen(PS_NULL, 0, 0);
        HGDIOBJ oldPenP = SelectObject(memDC, hNullPen);
        HGDIOBJ oldBrushP = SelectObject(memDC, hTabBrush);

        RoundRect(memDC, rcTab.left, rcTab.top, rcTab.right, rcTab.bottom, 6, 6);

        SelectObject(memDC, oldPenP);
        SelectObject(memDC, oldBrushP);
        DeleteObject(hTabBrush);
        DeleteObject(hNullPen);

        SetTextColor(memDC, fgCol);
        RECT rcText = rcTab;
        DrawTextW(memDC, name.c_str(), (int)name.length(), &rcText, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        currentX += tabWidth + 8;
    }

    SelectClipRgn(memDC, nullptr);
    DeleteObject(hTabsClipRgn);

    // Search Box Container background
    HBRUSH searchBgBrush = CreateSolidBrush(RGB(28, 28, 28));
    RECT rcSearchBox = { 10, SEARCH_BOX_Y, m_width - 10, SEARCH_BOX_Y + 40 };
    
    HPEN borderPen = CreatePen(PS_SOLID, 1, RGB(40, 40, 40));
    HGDIOBJ oldPen = SelectObject(memDC, borderPen);
    HGDIOBJ oldBrush = SelectObject(memDC, searchBgBrush);
    
    RoundRect(memDC, rcSearchBox.left, rcSearchBox.top, rcSearchBox.right, rcSearchBox.bottom, 10, 10);
    
    SelectObject(memDC, oldPen);
    SelectObject(memDC, oldBrush);
    DeleteObject(borderPen);
    DeleteObject(searchBgBrush);

    // Draw Magnifying Glass Search Icon inside the search container
    HPEN iconPen = CreatePen(PS_SOLID, 2, RGB(130, 130, 130));
    HGDIOBJ oldPen3 = SelectObject(memDC, iconPen);
    HGDIOBJ oldBrush3 = SelectObject(memDC, GetStockObject(NULL_BRUSH));
    
    int cx = 26;
    int cy = SEARCH_BOX_Y + 20;
    int r = 4;
    Ellipse(memDC, cx - r, cy - r, cx + r, cy + r);
    
    MoveToEx(memDC, cx + 3, cy + 3, nullptr);
    LineTo(memDC, cx + 7, cy + 7);
    
    SelectObject(memDC, oldBrush3);
    SelectObject(memDC, oldPen3);
    DeleteObject(iconPen);

    // Items list clipping region to prevent drawing items on header/search area
    HRGN hClipRgn = CreateRectRgn(10, LIST_Y, m_width - 10, m_height - 10);
    SelectClipRgn(memDC, hClipRgn);

    // Draw visible items
    int listHeight = m_height - LIST_Y;
    int firstVisibleIdx = m_scrollOffset / ITEM_HEIGHT;
    int lastVisibleIdx = (m_scrollOffset + listHeight) / ITEM_HEIGHT + 1;

    firstVisibleIdx = std::clamp(firstVisibleIdx, 0, (int)m_filteredIndices.size() - 1);
    lastVisibleIdx = std::clamp(lastVisibleIdx, 0, (int)m_filteredIndices.size() - 1);

    if (!m_filteredIndices.empty()) {
        for (int i = firstVisibleIdx; i <= lastVisibleIdx; ++i) {
            RECT rcItem = {
                10,
                LIST_Y + i * ITEM_HEIGHT - m_scrollOffset,
                m_width - 10,
                LIST_Y + (i + 1) * ITEM_HEIGHT - m_scrollOffset
            };
            DrawItem(memDC, i, rcItem, i == m_selectedIndex, i == m_hoveredIndex);
        }
    } else {
        // Show empty message
        SelectObject(memDC, m_hFontTitle);
        SetTextColor(memDC, RGB(130, 130, 130));
        RECT rcEmpty = { 20, LIST_Y + 20, m_width - 20, LIST_Y + 120 };
        DrawTextW(memDC, L"No matching items found.\n\nDrag & drop files or folders\nhere to add them to this list.", -1, &rcEmpty, DT_CENTER | DT_WORDBREAK);
    }

    SelectClipRgn(memDC, nullptr);
    DeleteObject(hClipRgn);

    // Blit to screen
    BitBlt(hdc, 0, 0, m_width, m_height, memDC, 0, 0, SRCCOPY);

    SelectObject(memDC, oldBM);
    DeleteObject(memBM);
    DeleteDC(memDC);

    EndPaint(hwnd, &ps);
}

void LauncherWindow::ScrollToSelection() {
    if (m_selectedIndex < 0 || (size_t)m_selectedIndex >= m_filteredIndices.size()) return;

    int itemY = m_selectedIndex * ITEM_HEIGHT;
    int listHeight = m_height - LIST_Y - 10;

    if (itemY < m_targetScrollOffset) {
        m_targetScrollOffset = itemY;
    } else if (itemY + ITEM_HEIGHT > m_targetScrollOffset + listHeight) {
        m_targetScrollOffset = itemY + ITEM_HEIGHT - listHeight;
    }

    int maxScroll = (int)(m_filteredIndices.size() * ITEM_HEIGHT) - listHeight;
    if (maxScroll < 0) maxScroll = 0;
    m_targetScrollOffset = std::clamp(m_targetScrollOffset, 0, maxScroll);

    SetTimer(m_hwnd, TIMER_TICK, TIMER_INTERVAL, nullptr);
}

void LauncherWindow::LaunchSelected() {
    if (m_selectedIndex < 0 || (size_t)m_selectedIndex >= m_filteredIndices.size()) return;

    size_t actualIdx = m_filteredIndices[m_selectedIndex];
    std::wstring path = m_allItems[actualIdx].path;

    HINSTANCE res = ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if ((INT_PTR)res <= 32) {
        std::wstring msg = L"Could not open " + path + L". (Error: " + std::to_wstring((INT_PTR)res) + L")";
        MessageBoxW(m_hwnd, msg.c_str(), L"Launcher Error", MB_ICONERROR | MB_OK);
    } else {
        m_allItems[actualIdx].launchCount++;
        Config::SaveLauncherItems(m_allItems);
        if (!m_windowPinned) {
            Hide();
        }
    }
}

LRESULT CALLBACK LauncherWindow::EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    LauncherWindow* pWindow = (LauncherWindow*)dwRefData;

    switch (msg) {
        case WM_GETDLGCODE:
            return DLGC_WANTALLKEYS;

        case WM_KEYDOWN: {
            if (wParam == VK_DOWN) {
                if (!pWindow->m_filteredIndices.empty()) {
                    pWindow->m_selectedIndex = (pWindow->m_selectedIndex + 1) % pWindow->m_filteredIndices.size();
                    pWindow->ScrollToSelection();
                    InvalidateRect(pWindow->m_hwnd, nullptr, FALSE);
                }
                return 0;
            } else if (wParam == VK_UP) {
                if (!pWindow->m_filteredIndices.empty()) {
                    pWindow->m_selectedIndex = (pWindow->m_selectedIndex - 1 + pWindow->m_filteredIndices.size()) % pWindow->m_filteredIndices.size();
                    pWindow->ScrollToSelection();
                    InvalidateRect(pWindow->m_hwnd, nullptr, FALSE);
                }
                return 0;
            } else if (wParam == VK_LEFT && (GetKeyState(VK_CONTROL) & 0x8000)) {
                if (!pWindow->m_profiles.empty()) {
                    auto it = std::find(pWindow->m_profiles.begin(), pWindow->m_profiles.end(), pWindow->m_activeProfile);
                    size_t idx = 0;
                    if (it != pWindow->m_profiles.end()) {
                        idx = std::distance(pWindow->m_profiles.begin(), it);
                    }
                    if (idx == 0) {
                        idx = pWindow->m_profiles.size() - 1;
                    } else {
                        idx--;
                    }
                    pWindow->m_activeProfile = pWindow->m_profiles[idx];
                    Config::SaveProfiles(pWindow->m_profiles, pWindow->m_activeProfile);
                    pWindow->FilterItems();
                    InvalidateRect(pWindow->m_hwnd, nullptr, FALSE);
                }
                return 0;
            } else if (wParam == VK_RIGHT && (GetKeyState(VK_CONTROL) & 0x8000)) {
                if (!pWindow->m_profiles.empty()) {
                    auto it = std::find(pWindow->m_profiles.begin(), pWindow->m_profiles.end(), pWindow->m_activeProfile);
                    size_t idx = 0;
                    if (it != pWindow->m_profiles.end()) {
                        idx = std::distance(pWindow->m_profiles.begin(), it);
                    }
                    idx = (idx + 1) % pWindow->m_profiles.size();
                    pWindow->m_activeProfile = pWindow->m_profiles[idx];
                    Config::SaveProfiles(pWindow->m_profiles, pWindow->m_activeProfile);
                    pWindow->FilterItems();
                    InvalidateRect(pWindow->m_hwnd, nullptr, FALSE);
                }
                return 0;
            } else if (wParam == VK_RETURN) {
                pWindow->LaunchSelected();
                return 0;
            } else if (wParam == VK_ESCAPE) {
                pWindow->Hide();
                return 0;
            } else if (wParam == 'F' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                // Ctrl+F selects all text in search box
                SendMessageW(hwnd, EM_SETSEL, 0, -1);
                return 0;
            }
            break;
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            // Style the edit control's text and background
            HDC hdc = (HDC)wParam;
            SetTextColor(hdc, RGB(240, 240, 240));
            SetBkColor(hdc, RGB(28, 28, 28));
            static HBRUSH hBrushEdit = CreateSolidBrush(RGB(28, 28, 28));
            return (LRESULT)hBrushEdit;
        }
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void LauncherWindow::ShowPlusMenu() {
    UninstallMouseHook();
    HMENU hMenu = CreatePopupMenu();
    if (hMenu) {
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 3001, L"Add File...");
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 3002, L"Add Folder...");
        InsertMenuW(hMenu, -1, MF_SEPARATOR, 0, nullptr);
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 3003, L"Settings...");

        POINT pt = { m_rcPlusButton.left, m_rcPlusButton.bottom };
        ClientToScreen(m_hwnd, &pt);

        SetForegroundWindow(m_hwnd);
        int selection = TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD, pt.x, pt.y, 0, m_hwnd, nullptr);
        DestroyMenu(hMenu);

        if (selection == 3001) {
            PromptAddFile();
        } else if (selection == 3002) {
            PromptAddFolder();
        } else if (selection == 3003) {
            ShowSettingsDialog();
        }
    }
    if (m_visible) {
        InstallMouseHook(this);
    }
}

void LauncherWindow::PromptAddFile() {
    std::vector<wchar_t> szFile(32768, 0);
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hwnd;
    ofn.lpstrFile = szFile.data();
    ofn.nMaxFile = (DWORD)szFile.size();
    ofn.lpstrFilter = L"All Files\0*.*\0Executables\0*.exe;*.bat;*.cmd\0";
    ofn.nFilterIndex = 1;
    ofn.lpstrInitialDir = nullptr;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_NODEREFERENCELINKS;

    if (GetOpenFileNameW(&ofn)) {
        wchar_t* p = szFile.data();
        std::wstring dir = p;
        p += dir.length() + 1;

        if (*p == L'\0') {
            // Only a single file selected
            std::wstring path = dir;
            
            // Check duplicate
            bool exists = false;
            for (const auto& item : m_allItems) {
                if (_wcsicmp(item.path.c_str(), path.c_str()) == 0) {
                    exists = true;
                    break;
                }
            }

            if (!exists) {
                std::wstring title = path.substr(path.find_last_of(L"\\/") + 1);
                LauncherItem item;
                item.title = title;
                item.path = path;
                item.profile = m_activeProfile;
                m_allItems.push_back(item);
            }
        } else {
            // Multiple files selected
            while (*p != L'\0') {
                std::wstring fileName = p;
                std::wstring path = dir + L"\\" + fileName;

                // Check duplicate
                bool exists = false;
                for (const auto& item : m_allItems) {
                    if (_wcsicmp(item.path.c_str(), path.c_str()) == 0) {
                        exists = true;
                        break;
                    }
                }

                if (!exists) {
                    LauncherItem item;
                    item.title = fileName;
                    item.path = path;
                    item.profile = m_activeProfile;
                    m_allItems.push_back(item);
                }

                p += fileName.length() + 1;
            }
        }
        Config::SaveLauncherItems(m_allItems);
        FilterItems();
    }
}

void LauncherWindow::PromptAddFolder() {
    BROWSEINFOW bi = { 0 };
    bi.hwndOwner = m_hwnd;
    bi.lpszTitle = L"Select Folder to Add:";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (pidl != nullptr) {
        wchar_t szDir[MAX_PATH];
        if (SHGetPathFromIDListW(pidl, szDir)) {
            std::wstring path(szDir);

            // Check duplicate
            bool exists = false;
            for (const auto& item : m_allItems) {
                if (_wcsicmp(item.path.c_str(), path.c_str()) == 0) {
                    exists = true;
                    break;
                }
            }

            if (!exists) {
                std::wstring title = path.substr(path.find_last_of(L"\\/") + 1);
                if (title.empty()) {
                    title = path;
                }

                LauncherItem item;
                item.title = title;
                item.path = path;
                item.profile = m_activeProfile;
                m_allItems.push_back(item);
                Config::SaveLauncherItems(m_allItems);
                FilterItems();
            }
        }
        CoTaskMemFree(pidl);
    }
}

void LauncherWindow::ShowItemContextMenu(int index, const POINT& pt) {
    UninstallMouseHook();
    HMENU hMenu = CreatePopupMenu();
    if (hMenu) {
        size_t actualIdx = m_filteredIndices[index];
        bool isPinned = m_allItems[actualIdx].pinned;

        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 4001, L"Launch");
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 4002, L"Open Folder Location");
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 4004, isPinned ? L"Unpin from Top" : L"Pin to Top");
        InsertMenuW(hMenu, -1, MF_SEPARATOR, 0, nullptr);
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 4003, L"Remove");

        SetForegroundWindow(m_hwnd);
        int selection = TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD, pt.x, pt.y, 0, m_hwnd, nullptr);
        DestroyMenu(hMenu);

        if (selection == 4001) {
            LaunchSelected();
        } else if (selection == 4002) {
            std::wstring path = m_allItems[actualIdx].path;
            std::wstring args = L"/select,\"" + path + L"\"";
            ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
        } else if (selection == 4003) {
            if (m_allItems[actualIdx].hIcon) {
                DestroyIcon(m_allItems[actualIdx].hIcon);
            }
            m_allItems.erase(m_allItems.begin() + actualIdx);
            Config::SaveLauncherItems(m_allItems);
            FilterItems();
        } else if (selection == 4004) {
            m_allItems[actualIdx].pinned = !isPinned;
            Config::SaveLauncherItems(m_allItems);
            FilterItems();
        }
    }
    if (m_visible) {
        InstallMouseHook(this);
    }
}

// Custom Modal Input Dialog implementation
struct InputDialogParams {
    std::wstring title;
    std::wstring prompt;
    std::wstring value;
    bool accepted = false;
    HFONT hFont = nullptr;
};

class InputDialog {
public:
    static bool Show(HWND hwndOwner, const std::wstring& title, const std::wstring& prompt, std::wstring& outValue) {
        InputDialogParams params;
        params.title = title;
        params.prompt = prompt;
        params.value = outValue;
        params.hFont = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

        HINSTANCE hInstance = (HINSTANCE)GetWindowLongPtrW(hwndOwner, GWLP_HINSTANCE);

        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.lpfnWndProc = InputDialog::DlgProc;
        wc.hInstance = hInstance;
        wc.lpszClassName = L"QuickLauncherInputDialogClass";
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = CreateSolidBrush(RGB(32, 32, 32));

        RegisterClassExW(&wc);

        RECT rcOwner;
        GetWindowRect(hwndOwner, &rcOwner);
        int w = 320;
        int h = 160;
        int x = rcOwner.left + (rcOwner.right - rcOwner.left - w) / 2;
        int y = rcOwner.top + (rcOwner.bottom - rcOwner.top - h) / 2;

        HWND hwndDlg = CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
            L"QuickLauncherInputDialogClass",
            title.c_str(),
            WS_POPUP | WS_CAPTION | WS_SYSMENU,
            x, y, w, h,
            hwndOwner, nullptr, hInstance, &params
        );

        if (!hwndDlg) {
            DeleteObject(wc.hbrBackground);
            DeleteObject(params.hFont);
            return false;
        }

        EnableWindow(hwndOwner, FALSE);

        ShowWindow(hwndDlg, SW_SHOW);
        UpdateWindow(hwndDlg);

        MSG msg;
        while (IsWindow(hwndDlg) && GetMessageW(&msg, nullptr, 0, 0)) {
            if (!IsDialogMessageW(hwndDlg, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }

        EnableWindow(hwndOwner, TRUE);
        SetForegroundWindow(hwndOwner);

        DeleteObject(wc.hbrBackground);
        DeleteObject(params.hFont);
        UnregisterClassW(L"QuickLauncherInputDialogClass", hInstance);

        if (params.accepted) {
            outValue = params.value;
            return true;
        }
        return false;
    }

private:
    static LRESULT CALLBACK DlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        InputDialogParams* pParams = nullptr;
        if (msg == WM_NCCREATE) {
            CREATESTRUCTW* pCreate = (CREATESTRUCTW*)lParam;
            pParams = (InputDialogParams*)pCreate->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)pParams);
        } else {
            pParams = (InputDialogParams*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
        }

        switch (msg) {
            case WM_CREATE: {
                if (pParams) {
                    HWND hwndStatic = CreateWindowExW(
                        0, L"STATIC", pParams->prompt.c_str(),
                        WS_CHILD | WS_VISIBLE | SS_LEFT,
                        15, 15, 290, 20,
                        hwnd, nullptr, (HINSTANCE)GetWindowLongPtrW(hwnd, GWLP_HINSTANCE), nullptr
                    );
                    SendMessageW(hwndStatic, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);

                    HWND hwndEdit = CreateWindowExW(
                        WS_EX_CLIENTEDGE, L"EDIT", pParams->value.c_str(),
                        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
                        15, 40, 274, 24,
                        hwnd, (HMENU)101, (HINSTANCE)GetWindowLongPtrW(hwnd, GWLP_HINSTANCE), nullptr
                    );
                    SendMessageW(hwndEdit, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);
                    SetFocus(hwndEdit);
                    SendMessageW(hwndEdit, EM_SETSEL, 0, -1);

                    HWND hwndOK = CreateWindowExW(
                        0, L"BUTTON", L"OK",
                        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP,
                        110, 80, 80, 26,
                        hwnd, (HMENU)IDOK, (HINSTANCE)GetWindowLongPtrW(hwnd, GWLP_HINSTANCE), nullptr
                    );
                    SendMessageW(hwndOK, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);

                    HWND hwndCancel = CreateWindowExW(
                        0, L"BUTTON", L"Cancel",
                        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
                        200, 80, 80, 26,
                        hwnd, (HMENU)IDCANCEL, (HINSTANCE)GetWindowLongPtrW(hwnd, GWLP_HINSTANCE), nullptr
                    );
                    SendMessageW(hwndCancel, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);
                }
                return 0;
            }
            case WM_CTLCOLORSTATIC: {
                HDC hdc = (HDC)wParam;
                SetTextColor(hdc, RGB(220, 220, 220));
                SetBkColor(hdc, RGB(32, 32, 32));
                static HBRUSH hBrushStatic = CreateSolidBrush(RGB(32, 32, 32));
                return (LRESULT)hBrushStatic;
            }
            case WM_CTLCOLOREDIT: {
                HDC hdc = (HDC)wParam;
                SetTextColor(hdc, RGB(220, 220, 220));
                SetBkColor(hdc, RGB(45, 45, 45));
                static HBRUSH hBrushEdit = CreateSolidBrush(RGB(45, 45, 45));
                return (LRESULT)hBrushEdit;
            }
            case WM_COMMAND: {
                int id = LOWORD(wParam);
                if (id == IDOK) {
                    wchar_t buf[256] = {0};
                    GetDlgItemTextW(hwnd, 101, buf, 256);
                    std::wstring val = buf;
                    val.erase(0, val.find_first_not_of(L" \t\r\n"));
                    val.erase(val.find_last_not_of(L" \t\r\n") + 1);

                    if (val.empty()) {
                        MessageBoxW(hwnd, L"Name cannot be empty.", L"Input Error", MB_OK | MB_ICONWARNING);
                        return 0;
                    }
                    if (val.find(L'|') != std::wstring::npos || val.find(L',') != std::wstring::npos) {
                        MessageBoxW(hwnd, L"Name cannot contain ',' or '|' characters.", L"Input Error", MB_OK | MB_ICONWARNING);
                        return 0;
                    }
                    if (pParams) {
                        pParams->value = val;
                        pParams->accepted = true;
                    }
                    DestroyWindow(hwnd);
                } else if (id == IDCANCEL) {
                    DestroyWindow(hwnd);
                }
                return 0;
            }
            case WM_CLOSE: {
                DestroyWindow(hwnd);
                return 0;
            }
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};

void LauncherWindow::ShowProfileContextMenu(size_t index, const POINT& pt) {
    UninstallMouseHook();
    HMENU hMenu = CreatePopupMenu();
    if (hMenu) {
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 5001, L"Rename Profile...");
        
        UINT deleteFlags = MF_BYPOSITION | MF_STRING;
        if (m_profiles.size() <= 1) {
            deleteFlags |= MF_GRAYED;
        }
        InsertMenuW(hMenu, -1, deleteFlags, 5002, L"Delete Profile");
        InsertMenuW(hMenu, -1, MF_SEPARATOR, 0, nullptr);
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 5003, L"Add New Profile...");

        SetForegroundWindow(m_hwnd);
        int selection = TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD, pt.x, pt.y, 0, m_hwnd, nullptr);
        DestroyMenu(hMenu);

        if (selection == 5001) {
            PromptRenameProfile(index);
        } else if (selection == 5002) {
            DeleteProfile(index);
        } else if (selection == 5003) {
            PromptCreateProfile();
        }
    }
    if (m_visible) {
        InstallMouseHook(this);
    }
}

void LauncherWindow::PromptRenameProfile(size_t index) {
    std::wstring oldName = m_profiles[index];
    std::wstring newName = oldName;
    if (InputDialog::Show(m_hwnd, L"Rename Profile", L"Enter new profile name:", newName)) {
        if (newName != oldName) {
            bool exists = false;
            for (const auto& name : m_profiles) {
                if (_wcsicmp(name.c_str(), newName.c_str()) == 0) {
                    exists = true;
                    break;
                }
            }
            if (exists) {
                MessageBoxW(m_hwnd, L"A profile with this name already exists.", L"Rename Error", MB_OK | MB_ICONWARNING);
                return;
            }

            m_profiles[index] = newName;
            if (m_activeProfile == oldName) {
                m_activeProfile = newName;
            }
            for (auto& item : m_allItems) {
                if (_wcsicmp(item.profile.c_str(), oldName.c_str()) == 0) {
                    item.profile = newName;
                }
            }
            Config::SaveProfiles(m_profiles, m_activeProfile);
            Config::SaveLauncherItems(m_allItems);
            FilterItems();
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
    }
}

void LauncherWindow::PromptCreateProfile() {
    std::wstring newName = L"";
    if (InputDialog::Show(m_hwnd, L"Create Profile", L"Enter profile name:", newName)) {
        bool exists = false;
        for (const auto& name : m_profiles) {
            if (_wcsicmp(name.c_str(), newName.c_str()) == 0) {
                exists = true;
                break;
            }
        }
        if (exists) {
            MessageBoxW(m_hwnd, L"A profile with this name already exists.", L"Create Error", MB_OK | MB_ICONWARNING);
            return;
        }

        m_profiles.push_back(newName);
        m_activeProfile = newName;
        Config::SaveProfiles(m_profiles, m_activeProfile);
        FilterItems();
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void LauncherWindow::DeleteProfile(size_t index) {
    std::wstring targetName = m_profiles[index];
    std::wstring msg = L"Are you sure you want to delete profile \"" + targetName + L"\" and all its items?";
    if (MessageBoxW(m_hwnd, msg.c_str(), L"Delete Profile", MB_YESNO | MB_ICONWARNING) == IDYES) {
        // Erase launcher items matching profile
        m_allItems.erase(
            std::remove_if(m_allItems.begin(), m_allItems.end(),
                [&](const LauncherItem& item) {
                    std::wstring p = item.profile.empty() ? L"Default" : item.profile;
                    if (_wcsicmp(p.c_str(), targetName.c_str()) == 0) {
                        if (item.hIcon) DestroyIcon(item.hIcon);
                        return true;
                    }
                    return false;
                }),
            m_allItems.end()
        );

        m_profiles.erase(m_profiles.begin() + index);

        if (_wcsicmp(m_activeProfile.c_str(), targetName.c_str()) == 0) {
            m_activeProfile = m_profiles[0];
        }

        Config::SaveProfiles(m_profiles, m_activeProfile);
        Config::SaveLauncherItems(m_allItems);
        FilterItems();
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void LauncherWindow::ScrollToActiveProfileTab() {
    size_t activeIdx = 0;
    for (size_t i = 0; i < m_profiles.size(); ++i) {
        if (m_profiles[i] == m_activeProfile) {
            activeIdx = i;
            break;
        }
    }

    HDC hdc = GetDC(m_hwnd);
    HGDIOBJ oldFont = SelectObject(hdc, m_hFontPath);
    int currentX = 20;
    int tabLeft = 20;
    int tabWidth = 0;
    for (size_t i = 0; i < m_profiles.size(); ++i) {
        SIZE textSize;
        GetTextExtentPoint32W(hdc, m_profiles[i].c_str(), (int)m_profiles[i].length(), &textSize);
        int w = textSize.cx + 24;
        if (i == activeIdx) {
            tabLeft = currentX;
            tabWidth = w;
            break;
        }
        currentX += w + 8;
    }

    int totalWidth = currentX;
    for (size_t i = activeIdx; i < m_profiles.size(); ++i) {
        SIZE textSize;
        GetTextExtentPoint32W(hdc, m_profiles[i].c_str(), (int)m_profiles[i].length(), &textSize);
        int w = textSize.cx + 24;
        totalWidth += w + 8;
    }

    SelectObject(hdc, oldFont);
    ReleaseDC(m_hwnd, hdc);

    int maxScroll = totalWidth - (m_width - 40);
    if (maxScroll < 0) maxScroll = 0;

    int visibleWidth = m_width - 40;
    int tabRight = tabLeft + tabWidth;

    if (tabLeft - m_profileScrollOffset < 20) {
        m_profileScrollOffset = tabLeft - 20;
    } else if (tabRight - m_profileScrollOffset > 20 + visibleWidth) {
        m_profileScrollOffset = tabRight - 20 - visibleWidth;
    }

    m_profileScrollOffset = std::clamp(m_profileScrollOffset, 0, maxScroll);
}

// Custom Modal Settings Dialog implementation
struct SettingsParams {
    bool startWithWindows = false;
    bool alwaysPinned = false;
    UINT hotkeyModifiers = 0;
    UINT hotkeyVk = 0;
    bool accepted = false;
    HFONT hFont = nullptr;
};

struct HotkeyKeyItem {
    std::wstring name;
    UINT vk;
};

class SettingsDialog {
public:
    static LRESULT CALLBACK DlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        SettingsParams* pParams = nullptr;
        if (msg == WM_NCCREATE) {
            CREATESTRUCTW* pCreate = (CREATESTRUCTW*)lParam;
            pParams = (SettingsParams*)pCreate->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)pParams);
        } else {
            pParams = (SettingsParams*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
        }

        // Define available hotkeys
        static std::vector<HotkeyKeyItem> keyItems;
        if (keyItems.empty()) {
            keyItems = {
                { L"Space", VK_SPACE },
                { L"Tab", VK_TAB },
                { L"Enter", VK_RETURN },
                { L"Escape", VK_ESCAPE }
            };
            for (char ch = 'A'; ch <= 'Z'; ++ch) {
                keyItems.push_back({ std::wstring(1, (wchar_t)ch), (UINT)ch });
            }
            for (char ch = '0'; ch <= '9'; ++ch) {
                keyItems.push_back({ std::wstring(1, (wchar_t)ch), (UINT)ch });
            }
            for (int f = 1; f <= 12; ++f) {
                keyItems.push_back({ L"F" + std::to_wstring(f), (UINT)(VK_F1 + f - 1) });
            }
        }

        switch (msg) {
            case WM_CREATE: {
                if (pParams) {
                    HINSTANCE hInstance = (HINSTANCE)GetWindowLongPtrW(hwnd, GWLP_HINSTANCE);

                    // Create GroupBox: General Settings
                    HWND hwndGenGrp = CreateWindowExW(0, L"BUTTON", L"General Settings",
                        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                        15, 10, 330, 80, hwnd, nullptr, hInstance, nullptr);
                    SendMessageW(hwndGenGrp, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);

                    // Create Checkbox: Start with Windows
                    HWND hwndStartup = CreateWindowExW(0, L"BUTTON", L"Start Quick Launcher with Windows",
                        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                        30, 30, 300, 20, hwnd, (HMENU)201, hInstance, nullptr);
                    SendMessageW(hwndStartup, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);
                    SendMessageW(hwndStartup, BM_SETCHECK, pParams->startWithWindows ? BST_CHECKED : BST_UNCHECKED, 0);

                    // Create Checkbox: Stay Pinned Open
                    HWND hwndPinned = CreateWindowExW(0, L"BUTTON", L"Stay Pinned Open (Don't auto-hide)",
                        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                        30, 55, 300, 20, hwnd, (HMENU)202, hInstance, nullptr);
                    SendMessageW(hwndPinned, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);
                    SendMessageW(hwndPinned, BM_SETCHECK, pParams->alwaysPinned ? BST_CHECKED : BST_UNCHECKED, 0);

                    // Create GroupBox: Hotkey Settings
                    HWND hwndHkGrp = CreateWindowExW(0, L"BUTTON", L"Global Shortcut Key",
                        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                        15, 100, 330, 160, hwnd, nullptr, hInstance, nullptr);
                    SendMessageW(hwndHkGrp, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);

                    // Modifiers checkboxes
                    HWND hwndCtrl = CreateWindowExW(0, L"BUTTON", L"Ctrl",
                        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                        30, 125, 60, 20, hwnd, (HMENU)203, hInstance, nullptr);
                    SendMessageW(hwndCtrl, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);
                    SendMessageW(hwndCtrl, BM_SETCHECK, (pParams->hotkeyModifiers & MOD_CONTROL) ? BST_CHECKED : BST_UNCHECKED, 0);

                    HWND hwndAlt = CreateWindowExW(0, L"BUTTON", L"Alt",
                        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                        100, 125, 60, 20, hwnd, (HMENU)204, hInstance, nullptr);
                    SendMessageW(hwndAlt, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);
                    SendMessageW(hwndAlt, BM_SETCHECK, (pParams->hotkeyModifiers & MOD_ALT) ? BST_CHECKED : BST_UNCHECKED, 0);

                    HWND hwndShift = CreateWindowExW(0, L"BUTTON", L"Shift",
                        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                        170, 125, 60, 20, hwnd, (HMENU)205, hInstance, nullptr);
                    SendMessageW(hwndShift, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);
                    SendMessageW(hwndShift, BM_SETCHECK, (pParams->hotkeyModifiers & MOD_SHIFT) ? BST_CHECKED : BST_UNCHECKED, 0);

                    HWND hwndWin = CreateWindowExW(0, L"BUTTON", L"Win",
                        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
                        240, 125, 60, 20, hwnd, (HMENU)206, hInstance, nullptr);
                    SendMessageW(hwndWin, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);
                    SendMessageW(hwndWin, BM_SETCHECK, (pParams->hotkeyModifiers & MOD_WIN) ? BST_CHECKED : BST_UNCHECKED, 0);

                    // Label: Key
                    HWND hwndKeyLbl = CreateWindowExW(0, L"STATIC", L"Shortcut Key:",
                        WS_CHILD | WS_VISIBLE | SS_LEFT,
                        30, 160, 150, 20, hwnd, nullptr, hInstance, nullptr);
                    SendMessageW(hwndKeyLbl, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);

                    // Combobox Key selection
                    HWND hwndCombo = CreateWindowExW(0, L"COMBOBOX", L"",
                        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                        30, 185, 200, 200, hwnd, (HMENU)207, hInstance, nullptr);
                    SendMessageW(hwndCombo, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);

                    // Populate Combobox
                    int selectIdx = 0;
                    for (size_t i = 0; i < keyItems.size(); ++i) {
                        SendMessageW(hwndCombo, CB_ADDSTRING, 0, (LPARAM)keyItems[i].name.c_str());
                        if (keyItems[i].vk == pParams->hotkeyVk) {
                            selectIdx = (int)i;
                        }
                    }
                    SendMessageW(hwndCombo, CB_SETCURSEL, selectIdx, 0);

                    // Save button
                    HWND hwndSave = CreateWindowExW(0, L"BUTTON", L"Save Settings",
                        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON | WS_TABSTOP,
                        145, 275, 100, 28, hwnd, (HMENU)IDOK, hInstance, nullptr);
                    SendMessageW(hwndSave, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);

                    // Cancel button
                    HWND hwndCancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
                        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
                        255, 275, 90, 28, hwnd, (HMENU)IDCANCEL, hInstance, nullptr);
                    SendMessageW(hwndCancel, WM_SETFONT, (WPARAM)pParams->hFont, TRUE);
                }
                return 0;
            }
            case WM_CTLCOLORSTATIC: {
                HDC hdc = (HDC)wParam;
                SetTextColor(hdc, RGB(220, 220, 220));
                SetBkColor(hdc, RGB(32, 32, 32));
                static HBRUSH hBrushStatic = CreateSolidBrush(RGB(32, 32, 32));
                return (LRESULT)hBrushStatic;
            }
            case WM_COMMAND: {
                int id = LOWORD(wParam);
                if (id == IDOK) {
                    if (pParams) {
                        pParams->startWithWindows = SendMessageW(GetDlgItem(hwnd, 201), BM_GETCHECK, 0, 0) == BST_CHECKED;
                        pParams->alwaysPinned = SendMessageW(GetDlgItem(hwnd, 202), BM_GETCHECK, 0, 0) == BST_CHECKED;

                        pParams->hotkeyModifiers = 0;
                        if (SendMessageW(GetDlgItem(hwnd, 203), BM_GETCHECK, 0, 0) == BST_CHECKED) pParams->hotkeyModifiers |= MOD_CONTROL;
                        if (SendMessageW(GetDlgItem(hwnd, 204), BM_GETCHECK, 0, 0) == BST_CHECKED) pParams->hotkeyModifiers |= MOD_ALT;
                        if (SendMessageW(GetDlgItem(hwnd, 205), BM_GETCHECK, 0, 0) == BST_CHECKED) pParams->hotkeyModifiers |= MOD_SHIFT;
                        if (SendMessageW(GetDlgItem(hwnd, 206), BM_GETCHECK, 0, 0) == BST_CHECKED) pParams->hotkeyModifiers |= MOD_WIN;

                        int curSel = (int)SendMessageW(GetDlgItem(hwnd, 207), CB_GETCURSEL, 0, 0);
                        if (curSel >= 0 && curSel < (int)keyItems.size()) {
                            pParams->hotkeyVk = keyItems[curSel].vk;
                        }

                        pParams->accepted = true;
                    }
                    DestroyWindow(hwnd);
                } else if (id == IDCANCEL) {
                    DestroyWindow(hwnd);
                }
                return 0;
            }
            case WM_CLOSE: {
                DestroyWindow(hwnd);
                return 0;
            }
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
};

void LauncherWindow::ShowSettingsDialog() {
    UninstallMouseHook();

    SettingsParams params;
    params.startWithWindows = Config::GetStartWithWindows();
    params.alwaysPinned = m_windowPinned;
    Config::LoadHotkey(params.hotkeyModifiers, params.hotkeyVk);

    params.hFont = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    HINSTANCE hInstance = (HINSTANCE)GetWindowLongPtrW(m_hwnd, GWLP_HINSTANCE);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = SettingsDialog::DlgProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"QuickLauncherSettingsDialogClass";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(32, 32, 32));

    RegisterClassExW(&wc);

    RECT rcOwner;
    GetWindowRect(m_hwnd, &rcOwner);
    int w = 380;
    int h = 360;
    int x = rcOwner.left + (rcOwner.right - rcOwner.left - w) / 2;
    int y = rcOwner.top + (rcOwner.bottom - rcOwner.top - h) / 2;

    HWND hwndDlg = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        L"QuickLauncherSettingsDialogClass",
        L"Settings",
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, w, h,
        m_hwnd, nullptr, hInstance, &params
    );

    if (hwndDlg) {
        EnableWindow(m_hwnd, FALSE);

        ShowWindow(hwndDlg, SW_SHOW);
        UpdateWindow(hwndDlg);

        MSG msg;
        while (IsWindow(hwndDlg) && GetMessageW(&msg, nullptr, 0, 0)) {
            if (!IsDialogMessageW(hwndDlg, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }

        EnableWindow(m_hwnd, TRUE);
        SetForegroundWindow(m_hwnd);

        if (params.accepted) {
            // Save startup settings
            Config::SetStartWithWindows(params.startWithWindows);

            // Save pinned state
            m_windowPinned = params.alwaysPinned;
            Config::SavePinnedState(m_windowPinned);

            // Save hotkey settings
            Config::SaveHotkey(params.hotkeyModifiers, params.hotkeyVk);

            // Notify main window to reload hotkey settings
            HWND hwndMain = FindWindowW(L"QuickLauncherMainClass", nullptr);
            if (hwndMain) {
                SendMessageW(hwndMain, WM_COMMAND, MAKEWPARAM(2006, 0), 0);
            }

            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
    }

    DeleteObject(wc.hbrBackground);
    DeleteObject(params.hFont);
    UnregisterClassW(L"QuickLauncherSettingsDialogClass", hInstance);

    if (m_visible) {
        InstallMouseHook(this);
    }
}


