#include "LauncherWindow.h"
#include "Dialogs.h"
#include "Config.h"
#include "TrayIcon.h"
#include "resource.h"
#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#endif

#define TIMER_TICK 1
#define TIMER_INTERVAL 16 // ~60fps
#define WM_CLOSE_POPUP (WM_USER + 12)

LauncherWindow* LauncherWindow::s_pInstance = nullptr;
HHOOK LauncherWindow::s_hMouseHook = nullptr;

LauncherWindow::LauncherWindow() {
    s_pInstance = this;
}

LauncherWindow::~LauncherWindow() {
    UninstallMouseHook();

    if (m_hwnd && IsWindow(m_hwnd)) {
        DestroyWindow(m_hwnd);
    }

    if (m_hFontTitle) DeleteObject(m_hFontTitle);
    if (m_hFontItemTitle) DeleteObject(m_hFontItemTitle);
    if (m_hFontPath) DeleteObject(m_hFontPath);
    if (m_hFontSearch) DeleteObject(m_hFontSearch);
    if (m_hFontBadge) DeleteObject(m_hFontBadge);
    if (m_hEditBrush) DeleteObject(m_hEditBrush);
    if (m_hAppIcon) DestroyIcon(m_hAppIcon);

    for (auto& item : m_allItems) {
        if (item.hIcon) DestroyIcon(item.hIcon);
    }

    if (s_pInstance == this) {
        s_pInstance = nullptr;
    }
}

void LauncherWindow::RefreshDpi() {
    UINT dpi = 96;
    if (m_hwnd) {
        HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
        if (hUser32) {
            typedef UINT (WINAPI* PFN_GetDpiForWindow)(HWND);
            FARPROC rawProc = GetProcAddress(hUser32, "GetDpiForWindow");
            if (rawProc) {
                auto pGetDpiForWindow = reinterpret_cast<PFN_GetDpiForWindow>(reinterpret_cast<void*>(rawProc));
                UINT winDpi = pGetDpiForWindow(m_hwnd);
                if (winDpi > 0) dpi = winDpi;
            }
        }
    }
    if (dpi == 96) {
        HDC hdc = GetDC(m_hwnd);
        if (hdc) {
            int logX = GetDeviceCaps(hdc, LOGPIXELSX);
            if (logX > 0) dpi = (UINT)logX;
            ReleaseDC(m_hwnd, hdc);
        }
    }
    m_dpi = dpi;
}

void LauncherWindow::RecreateFonts() {
    if (m_hFontTitle) DeleteObject(m_hFontTitle);
    if (m_hFontItemTitle) DeleteObject(m_hFontItemTitle);
    if (m_hFontPath) DeleteObject(m_hFontPath);
    if (m_hFontSearch) DeleteObject(m_hFontSearch);
    if (m_hFontBadge) DeleteObject(m_hFontBadge);

    m_hFontTitle = CreateAppFont(11, FW_SEMIBOLD, m_dpi);
    m_hFontItemTitle = CreateAppFont(10, FW_SEMIBOLD, m_dpi);
    m_hFontPath = CreateAppFont(9, FW_NORMAL, m_dpi);
    m_hFontSearch = CreateAppFont(10, FW_NORMAL, m_dpi);
    m_hFontBadge = CreateAppFont(8, FW_SEMIBOLD, m_dpi);

    if (m_hAppIcon) {
        DestroyIcon(m_hAppIcon);
        m_hAppIcon = nullptr;
    }
    if (m_hInstance) {
        int iconSz = Scale(20);
        m_hAppIcon = (HICON)LoadImageW(m_hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, iconSz, iconSz, LR_DEFAULTCOLOR);
    }

    if (m_hwndEdit) {
        SendMessageW(m_hwndEdit, WM_SETFONT, (WPARAM)m_hFontSearch, TRUE);
    }
}

void LauncherWindow::RecreateEditBrush() {
    if (m_hEditBrush) DeleteObject(m_hEditBrush);
    m_hEditBrush = CreateSolidBrush(GetThemeColors(m_theme).editBg);
}

bool LauncherWindow::Create(HINSTANCE hInstance) {
    m_hInstance = hInstance;

    int logicalW = 400;
    int logicalH = 560;
    Config::LoadSettings(m_x, m_y, logicalW, logicalH, m_theme);
    if (logicalW < 300) logicalW = 300;
    if (logicalH < 340) logicalH = 340;
    m_hasPosition = (m_x != CW_USEDEFAULT && m_y != CW_USEDEFAULT);
    Config::LoadProfiles(m_profiles, m_activeProfile);
    m_windowPinned = Config::LoadPinnedState();
    m_showPath = Config::LoadShowPath();
    m_clipboard.Load();
    {
        bool pm = false, coe = false;
        int expD = 7, maxH = 1000;
        UINT cMod = 0, cVk = 0;
        Config::LoadClipboardSettings(pm, expD, maxH, coe, cMod, cVk);
        m_clipboard.SetPrivateMode(pm);
        m_clipboard.SetExpirationDays(expD);
        m_clipboard.SetMaxHistory((size_t)maxH);
        m_clipboard.SetClearOnExit(coe);
        m_clipboard.PurgeExpired();
    }
    m_templates.Load();

    RefreshDpi();
    m_width = Scale(logicalW);
    m_height = Scale(logicalH);
    RecreateFonts();
    RecreateEditBrush();

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = LauncherWindow::WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"QuickLauncherWindowClass";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassExW(&wc);

    m_hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED,
        L"QuickLauncherWindowClass",
        L"Quick Launcher",
        WS_POPUP,
        0, 0, m_width, m_height,
        nullptr, nullptr, hInstance, this
    );
    if (!m_hwnd) return false;

    UINT prevDpi = m_dpi;
    RefreshDpi();
    if (m_dpi != prevDpi) {
        m_width = Scale(logicalW);
        m_height = Scale(logicalH);
        RecreateFonts();
        SetWindowPos(m_hwnd, nullptr, 0, 0, m_width, m_height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    DragAcceptFiles(m_hwnd, TRUE);
    ChangeWindowMessageFilterEx(m_hwnd, WM_DROPFILES, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(m_hwnd, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(m_hwnd, 0x0049, MSGFLT_ALLOW, nullptr);

    m_hwndEdit = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        Scale(44), LauncherRenderer::SearchBoxY(m_dpi) + Scale(11),
        m_width - Scale(88), Scale(18),
        m_hwnd, nullptr, hInstance, nullptr
    );
    if (m_hwndEdit) {
        SendMessageW(m_hwndEdit, WM_SETFONT, (WPARAM)m_hFontSearch, TRUE);
        SendMessageW(m_hwndEdit, EM_SETCUEBANNER, FALSE, (LPARAM)L"Search apps, files, folders...");
        SetWindowSubclass(m_hwndEdit, LauncherWindow::EditSubclassProc, 0, (DWORD_PTR)this);
    }

    UpdateLayout();
    SetLayeredWindowAttributes(m_hwnd, 0, 0, LWA_ALPHA);
    ReloadItems();
    return true;
}

void LauncherWindow::UpdateLayout() {
    LauncherRenderer::ComputeLayoutRects(
        m_width, m_dpi,
        m_rcSidebarLaunch, m_rcSidebarClipboard,
        m_rcPinButton, m_rcSettingsButton, m_rcPlusButton, m_rcClearButton,
        m_rcClipNewest, m_rcClipOldest, m_rcClipMostUsed, m_rcClipFilter, m_rcClipCollection, m_rcClipClear
    );

    if (m_hwndEdit) {
        int sbY = LauncherRenderer::SearchBoxY(m_dpi);
        int sbH = LauncherRenderer::SearchBoxHeight(m_dpi);
        int editH = Scale(20);
        int editY = sbY + (sbH - editH) / 2;
        int editLeft = LauncherRenderer::ContentLeft(m_dpi) + Scale(42);
        int editRight = m_rcClearButton.left - Scale(6);
        SetWindowPos(m_hwndEdit, nullptr, editLeft, editY,
            std::max(Scale(80), editRight - editLeft), editH, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    if (m_hwnd) {
        int radius = Scale(16);
        HRGN hRgn = CreateRoundRectRgn(0, 0, m_width + 1, m_height + 1, radius, radius);
        if (hRgn && !SetWindowRgn(m_hwnd, hRgn, TRUE)) {
            DeleteObject(hRgn);
        }
    }

    LauncherRenderer::ComputeProfileTabs(
        m_hwnd, m_width, m_dpi, m_hFontPath, m_profiles, m_profileScrollOffset, m_profileTabs
    );
}

void LauncherWindow::PositionNearTrayOrCursor() {
    if (m_hasPosition && m_x != CW_USEDEFAULT && m_y != CW_USEDEFAULT) {
        POINT ptSaved = { m_x + Scale(10), m_y + Scale(10) };
        if (MonitorFromPoint(ptSaved, MONITOR_DEFAULTTONULL)) {
            SetWindowPos(m_hwnd, HWND_TOPMOST, m_x, m_y, m_width, m_height, SWP_NOACTIVATE | SWP_NOSIZE);
            return;
        }
    }

    POINT pt = {};
    GetCursorPos(&pt);

    APPBARDATA abd = {};
    abd.cbSize = sizeof(APPBARDATA);
    SHAppBarMessage(ABM_GETTASKBARPOS, &abd);

    int targetX = pt.x - m_width / 2;
    int targetY = pt.y - m_height / 2;
    int margin = Scale(10);
    int edgeMargin = Scale(20);

    if (abd.hWnd) {
        switch (abd.uEdge) {
            case ABE_BOTTOM:
                targetX = abd.rc.right - m_width - edgeMargin;
                targetY = abd.rc.top - m_height - margin;
                break;
            case ABE_TOP:
                targetX = abd.rc.right - m_width - edgeMargin;
                targetY = abd.rc.bottom + margin;
                break;
            case ABE_LEFT:
                targetX = abd.rc.right + margin;
                targetY = abd.rc.bottom - m_height - edgeMargin;
                break;
            case ABE_RIGHT:
                targetX = abd.rc.left - m_width - margin;
                targetY = abd.rc.bottom - m_height - edgeMargin;
                break;
        }
    }

    HMONITOR hMonitor = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(MONITORINFO);
    GetMonitorInfoW(hMonitor, &mi);

    if (targetX < mi.rcWork.left) targetX = mi.rcWork.left + margin;
    if (targetX + m_width > mi.rcWork.right) targetX = mi.rcWork.right - m_width - margin;
    if (targetY < mi.rcWork.top) targetY = mi.rcWork.top + margin;
    if (targetY + m_height > mi.rcWork.bottom) targetY = mi.rcWork.bottom - m_height - margin;

    m_x = targetX;
    m_y = targetY;
    m_hasPosition = true;
    SetWindowPos(m_hwnd, HWND_TOPMOST, targetX, targetY, m_width, m_height, SWP_NOACTIVATE | SWP_NOSIZE);
}

void LauncherWindow::Show() {
    if (ValidateItemPaths() && m_hwnd) {
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }

    if (m_visible && (!m_animating || m_fadingIn)) return;

    PositionNearTrayOrCursor();
    ShowWindow(m_hwnd, SW_SHOW);
    SetForegroundWindow(m_hwnd);
    if (m_hwndEdit) SetFocus(m_hwndEdit);

    m_visible = true;
    if (!m_windowPinned) InstallMouseHook(this);
    StartFade(true);
}

void LauncherWindow::Hide() {
    if (!m_visible && (!m_animating || !m_fadingIn)) return;

    UninstallMouseHook();
    StartFade(false);
}

void LauncherWindow::Toggle() {
    if (m_visible && (!m_animating || m_fadingIn)) {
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
        s_hMouseHook = SetWindowsHookExW(WH_MOUSE_LL, LauncherWindow::MouseHookProc, GetModuleHandleW(nullptr), 0);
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
            POINT pt;
            GetCursorPos(&pt);

            RECT rc;
            GetWindowRect(hwndLauncher, &rc);
            if (PtInRect(&rc, pt)) return CallNextHookEx(nullptr, nCode, wParam, lParam);

            HWND hwndClicked = WindowFromPoint(pt);
            if (hwndClicked == hwndLauncher || IsChild(hwndLauncher, hwndClicked)) {
                return CallNextHookEx(nullptr, nCode, wParam, lParam);
            }

            wchar_t className[256] = {};
            if (hwndClicked && GetClassNameW(hwndClicked, className, _countof(className))) {
                if (wcscmp(className, L"#32768") == 0) {
                    return CallNextHookEx(nullptr, nCode, wParam, lParam);
                }
            }

            PostMessageW(hwndLauncher, WM_CLOSE_POPUP, 0, 0);
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK LauncherWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    LauncherWindow* pThis = nullptr;
    if (msg == WM_NCCREATE) {
        pThis = (LauncherWindow*)((CREATESTRUCTW*)lParam)->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)pThis);
    } else {
        pThis = (LauncherWindow*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }

    if (pThis) return pThis->HandleMessage(hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT LauncherWindow::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CLOSE_POPUP:
            if (!m_windowPinned && m_modalDepth == 0) Hide();
            return 0;

        case WM_ACTIVATEAPP:
            if (wParam == FALSE && !m_windowPinned && m_modalDepth == 0) Hide();
            return 0;

        case WM_DROPFILES: {
            HDROP hDrop = (HDROP)wParam;
            UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
            bool addedAny = false;
            for (UINT i = 0; i < count; ++i) {
                UINT pathLen = DragQueryFileW(hDrop, i, nullptr, 0);
                if (pathLen > 0) {
                    std::wstring path(pathLen + 1, L'\0');
                    if (DragQueryFileW(hDrop, i, &path[0], pathLen + 1)) {
                        path.resize(pathLen);
                        if (AddItemToActiveProfile(path)) addedAny = true;
                    }
                }
            }
            DragFinish(hDrop);
            if (addedAny) {
                Config::SaveLauncherItems(m_allItems);
                RebuildSearchIndex();
                FilterItems();
            }
            return 0;
        }

        case WM_GETMINMAXINFO: {
            MINMAXINFO* pMmi = (MINMAXINFO*)lParam;
            pMmi->ptMinTrackSize.x = Scale(300);
            pMmi->ptMinTrackSize.y = Scale(340);
            return 0;
        }

        case WM_NCHITTEST: {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hwnd, &pt);

            const int border = Scale(6);
            bool left = pt.x < border;
            bool right = pt.x >= m_width - border;
            bool top = pt.y < border;
            bool bottom = pt.y >= m_height - border;

            if (top && left) return HTTOPLEFT;
            if (top && right) return HTTOPRIGHT;
            if (bottom && left) return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
            if (top) return HTTOP;
            if (bottom) return HTBOTTOM;

            if (PtInRect(&m_rcPinButton, pt) || PtInRect(&m_rcSettingsButton, pt) || PtInRect(&m_rcPlusButton, pt)) {
                return HTCLIENT;
            }
            if (pt.x >= LauncherRenderer::ContentLeft(m_dpi) && pt.y < LauncherRenderer::HeaderHeight(m_dpi)) {
                return HTCAPTION;
            }
            return HTCLIENT;
        }

        case WM_MOVE:
            if (m_visible || m_hasPosition) {
                RECT rc;
                if (GetWindowRect(hwnd, &rc)) {
                    m_x = rc.left;
                    m_y = rc.top;
                    m_hasPosition = true;
                }
            }
            return 0;

        case WM_SIZE:
            OnSize(LOWORD(lParam), HIWORD(lParam));
            return 0;

        case WM_DPICHANGED: {
            m_dpi = HIWORD(wParam);
            RecreateFonts();
            for (auto& item : m_allItems) {
                if (item.hIcon) {
                    DestroyIcon(item.hIcon);
                    item.hIcon = nullptr;
                }
                item.iconLoaded = false;
            }
            const RECT* prcNew = (const RECT*)lParam;
            SetWindowPos(hwnd, nullptr,
                prcNew->left, prcNew->top,
                prcNew->right - prcNew->left, prcNew->bottom - prcNew->top,
                SWP_NOZORDER | SWP_NOACTIVATE);
            UpdateLayout();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC:
            if ((HWND)lParam == m_hwndEdit) {
                HDC hdc = (HDC)wParam;
                ThemeColors colors = GetThemeColors(m_theme);
                SetTextColor(hdc, colors.editText);
                SetBkColor(hdc, colors.editBg);
                return (LRESULT)m_hEditBrush;
            }
            break;

        case WM_COMMAND:
            if ((HWND)lParam == m_hwndEdit) {
                WORD notif = HIWORD(wParam);
                if (notif == EN_CHANGE) {
                    FilterItems();
                } else if (notif == EN_SETFOCUS) {
                    m_searchFocused = true;
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (notif == EN_KILLFOCUS) {
                    m_searchFocused = false;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;

        case WM_TIMER:
            if (wParam == TIMER_TICK) {
                if (m_animating) {
                    if (m_fadingIn) {
                        if (m_alpha < 255 - 30) m_alpha += 30;
                        else { m_alpha = 255; StopFade(); }
                    } else {
                        if (m_alpha > 30) m_alpha -= 30;
                        else {
                            m_alpha = 0;
                            StopFade();
                            ShowWindow(m_hwnd, SW_HIDE);
                            m_visible = false;
                        }
                    }
                    SetLayeredWindowAttributes(m_hwnd, 0, m_alpha, LWA_ALPHA);
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                } else {
                    KillTimer(hwnd, TIMER_TICK);
                }
            }
            return 0;

        case WM_MOUSEWHEEL: {
            int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
            POINT ptMouse;
            GetCursorPos(&ptMouse);
            ScreenToClient(hwnd, &ptMouse);

            int tabsY = LauncherRenderer::TabsY(m_dpi);
            int tabsH = LauncherRenderer::TabsHeight(m_dpi);
            if (ptMouse.y >= tabsY && ptMouse.y < tabsY + tabsH) {
                int totalWidth = LauncherRenderer::ComputeTotalProfileTabsWidth(hwnd, m_dpi, m_hFontPath, m_profiles);
                int maxScroll = std::max(0, totalWidth - (m_width - Scale(28)));
                int num = m_hWheelRemainder + zDelta * Scale(32);
                int deltaPx = num / WHEEL_DELTA;
                m_hWheelRemainder = num % WHEEL_DELTA;
                m_profileScrollOffset = std::clamp(m_profileScrollOffset - deltaPx, 0, maxScroll);
                LauncherRenderer::ComputeProfileTabs(
                    hwnd, m_width, m_dpi, m_hFontPath, m_profiles, m_profileScrollOffset, m_profileTabs
                );
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }

            int listY = LauncherRenderer::ListY(m_dpi);
            int bottomY = m_height - LauncherRenderer::BottomPadding(m_dpi);
            int listVisibleHeight = std::max(0, bottomY - listY);
            int itemH = CurrentItemHeight();
            int totalCount = CurrentTotalCount();
            int maxScroll = std::max(0, totalCount * itemH - listVisibleHeight);

            UINT scrollLines = 3;
            SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &scrollLines, 0);
            int stepPerNotch = (scrollLines == WHEEL_PAGESCROLL)
                ? std::max(itemH, listVisibleHeight)
                : (std::max(1, (int)scrollLines) * Scale(18));

            int num = m_wheelRemainder + zDelta * stepPerNotch;
            int deltaPx = num / WHEEL_DELTA;
            m_wheelRemainder = num % WHEEL_DELTA;

            int newOffset = std::clamp(m_scrollOffset - deltaPx, 0, maxScroll);
            if (newOffset != m_scrollOffset) {
                m_scrollOffset = newOffset;
                if (ptMouse.x >= LauncherRenderer::ContentLeft(m_dpi) && ptMouse.y >= listY && ptMouse.y < bottomY) {
                    int hoverIdx = (ptMouse.y - listY + m_scrollOffset) / itemH;
                    m_hoveredIndex = (hoverIdx >= 0 && hoverIdx < totalCount) ? hoverIdx : -1;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_MOUSEHWHEEL: {
            int zDelta = GET_WHEEL_DELTA_WPARAM(wParam);
            int totalWidth = LauncherRenderer::ComputeTotalProfileTabsWidth(hwnd, m_dpi, m_hFontPath, m_profiles);
            int maxScroll = std::max(0, totalWidth - (m_width - Scale(28)));
            int num = m_hWheelRemainder + zDelta * Scale(32);
            int deltaPx = num / WHEEL_DELTA;
            m_hWheelRemainder = num % WHEEL_DELTA;
            int newOffset = std::clamp(m_profileScrollOffset + deltaPx, 0, maxScroll);
            if (newOffset != m_profileScrollOffset) {
                m_profileScrollOffset = newOffset;
                LauncherRenderer::ComputeProfileTabs(
                    hwnd, m_width, m_dpi, m_hFontPath, m_profiles, m_profileScrollOffset, m_profileTabs
                );
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            POINT ptMouse = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            bool needsRedraw = false;

            auto checkHover = [&](const RECT& rc, bool& state) {
                bool over = PtInRect(&rc, ptMouse) != FALSE;
                if (over != state) {
                    state = over;
                    needsRedraw = true;
                }
            };
            checkHover(m_rcPinButton, m_hoveredPinButton);
            checkHover(m_rcSettingsButton, m_hoveredSettingsButton);
            checkHover(m_rcPlusButton, m_hoveredPlusButton);
            checkHover(m_rcSidebarLaunch, m_hoveredSidebarLaunch);
            checkHover(m_rcSidebarClipboard, m_hoveredSidebarClipboard);

            bool overClear = m_hasSearchText && (PtInRect(&m_rcClearButton, ptMouse) != FALSE);
            if (overClear != m_hoveredClearButton) {
                m_hoveredClearButton = overClear;
                needsRedraw = true;
            }

            int hoveredTab = -1;
            for (size_t i = 0; i < m_profileTabs.size(); ++i) {
                if (PtInRect(&m_profileTabs[i].rect, ptMouse)) {
                    hoveredTab = (int)i;
                    break;
                }
            }
            if (hoveredTab != m_hoveredProfileIndex) {
                m_hoveredProfileIndex = hoveredTab;
                needsRedraw = true;
            }

            int listY = LauncherRenderer::ListY(m_dpi);
            int bottomY = m_height - LauncherRenderer::BottomPadding(m_dpi);
            int newHoverIdx = -1;
            if (ptMouse.x >= LauncherRenderer::ContentLeft(m_dpi) && ptMouse.y >= listY && ptMouse.y < bottomY) {
                int hoverIdx = (ptMouse.y - listY + m_scrollOffset) / CurrentItemHeight();
                int totalCount = CurrentTotalCount();
                if (hoverIdx >= 0 && hoverIdx < totalCount) {
                    newHoverIdx = hoverIdx;
                }
            }
            if (newHoverIdx != m_hoveredIndex) {
                m_hoveredIndex = newHoverIdx;
                needsRedraw = true;
            }

            if (needsRedraw) InvalidateRect(hwnd, nullptr, FALSE);

            TRACKMOUSEEVENT tme = { sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            return 0;
        }

        case WM_MOUSELEAVE:
            if (m_hoveredIndex != -1 || m_hoveredPinButton || m_hoveredSettingsButton ||
                m_hoveredPlusButton || m_hoveredClearButton || m_hoveredProfileIndex != -1 ||
                m_hoveredSidebarLaunch || m_hoveredSidebarClipboard) {
                m_hoveredIndex = -1;
                m_hoveredPinButton = false;
                m_hoveredSettingsButton = false;
                m_hoveredPlusButton = false;
                m_hoveredClearButton = false;
                m_hoveredProfileIndex = -1;
                m_hoveredSidebarLaunch = false;
                m_hoveredSidebarClipboard = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;

        case WM_LBUTTONDOWN: {
            if (ValidateItemPaths()) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            POINT ptMouse = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

            if (PtInRect(&m_rcPlusButton, ptMouse)) {
                ShowPlusMenu();
                return 0;
            }
            if (PtInRect(&m_rcSettingsButton, ptMouse)) {
                ShowSettingsDialog();
                return 0;
            }
            if (PtInRect(&m_rcPinButton, ptMouse)) {
                m_windowPinned = !m_windowPinned;
                Config::SavePinnedState(m_windowPinned);
                if (m_windowPinned) UninstallMouseHook();
                else if (m_visible) InstallMouseHook(this);
                InvalidateRect(hwnd, &m_rcPinButton, FALSE);
                return 0;
            }
            if (m_hasSearchText && PtInRect(&m_rcClearButton, ptMouse)) {
                if (m_hwndEdit) {
                    SetWindowTextW(m_hwndEdit, L"");
                    SetFocus(m_hwndEdit);
                }
                return 0;
            }

            if (PtInRect(&m_rcSidebarLaunch, ptMouse)) {
                if (m_activeSidebarTab != SidebarTab::QuickLaunch) {
                    m_activeSidebarTab = SidebarTab::QuickLaunch;
                    m_scrollOffset = 0;
                    m_hoveredIndex = -1;
                    FilterItems();
                }
                return 0;
            }
            if (PtInRect(&m_rcSidebarClipboard, ptMouse)) {
                if (m_activeSidebarTab != SidebarTab::Clipboard) {
                    m_activeSidebarTab = SidebarTab::Clipboard;
                    m_scrollOffset = 0;
                    m_hoveredIndex = -1;
                    m_clipboardLimit = 50;
                    FilterItems();
                }
                return 0;
            }

            if (m_activeSidebarTab == SidebarTab::Clipboard) {
                if (PtInRect(&m_rcClipNewest, ptMouse)) {
                    m_clipboardSort = ClipboardSortMode::Newest;
                    FilterItems();
                    return 0;
                }
                if (PtInRect(&m_rcClipOldest, ptMouse)) {
                    m_clipboardSort = ClipboardSortMode::Oldest;
                    FilterItems();
                    return 0;
                }
                if (PtInRect(&m_rcClipMostUsed, ptMouse)) {
                    m_clipboardSort = ClipboardSortMode::MostUsed;
                    FilterItems();
                    return 0;
                }
                if (PtInRect(&m_rcClipFilter, ptMouse)) {
                    ScopedModalGuard modalGuard(*this);
                    HMENU hFilterMenu = CreatePopupMenu();
                    if (hFilterMenu) {
                        AppendMenuW(hFilterMenu, MF_STRING | (m_clipboardTypeFilter == -1 ? MF_CHECKED : 0), 1, L"All Types");
                        AppendMenuW(hFilterMenu, MF_STRING | (m_clipboardTypeFilter == 0 ? MF_CHECKED : 0), 2, L"Text Only");
                        AppendMenuW(hFilterMenu, MF_STRING | (m_clipboardTypeFilter == 2 ? MF_CHECKED : 0), 3, L"Images Only");
                        AppendMenuW(hFilterMenu, MF_STRING | (m_clipboardTypeFilter == 3 ? MF_CHECKED : 0), 4, L"Files Only");
                        POINT ptPop = { m_rcClipFilter.left, m_rcClipFilter.bottom + Scale(2) };
                        ClientToScreen(hwnd, &ptPop);
                        int cmd = TrackPopupMenu(hFilterMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, ptPop.x, ptPop.y, 0, hwnd, nullptr);
                        DestroyMenu(hFilterMenu);
                        if (cmd == 1) { m_clipboardTypeFilter = -1; FilterItems(); }
                        else if (cmd == 2) { m_clipboardTypeFilter = 0; FilterItems(); }
                        else if (cmd == 3) { m_clipboardTypeFilter = 2; FilterItems(); }
                        else if (cmd == 4) { m_clipboardTypeFilter = 3; FilterItems(); }
                    }
                    return 0;
                }
                if (PtInRect(&m_rcClipCollection, ptMouse)) {
                    ScopedModalGuard modalGuard(*this);
                    HMENU hColMenu = CreatePopupMenu();
                    if (hColMenu) {
                        AppendMenuW(hColMenu, MF_STRING | (m_clipboardCollectionFilter.empty() ? MF_CHECKED : 0), 1, L"All Collections");
                        auto cols = m_clipboard.GetCollections();
                        for (size_t ci = 0; ci < cols.size(); ++ci) {
                            UINT chk = (_wcsicmp(m_clipboardCollectionFilter.c_str(), cols[ci].c_str()) == 0) ? MF_CHECKED : 0;
                            AppendMenuW(hColMenu, MF_STRING | chk, (UINT_PTR)(ci + 2), cols[ci].c_str());
                        }
                        AppendMenuW(hColMenu, MF_SEPARATOR, 0, nullptr);
                        AppendMenuW(hColMenu, MF_STRING, 9001, L"+ New Collection...");
                        if (!m_clipboardCollectionFilter.empty()) {
                            AppendMenuW(hColMenu, MF_STRING, 9002, L"Rename Collection...");
                            AppendMenuW(hColMenu, MF_STRING, 9003, L"Delete Collection");
                        }
                        POINT ptPop = { m_rcClipCollection.left, m_rcClipCollection.bottom + Scale(2) };
                        ClientToScreen(hwnd, &ptPop);
                        int cmd = TrackPopupMenu(hColMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, ptPop.x, ptPop.y, 0, hwnd, nullptr);
                        DestroyMenu(hColMenu);
                        if (cmd == 1) {
                            m_clipboardCollectionFilter.clear();
                            FilterItems();
                        } else if (cmd == 9001) {
                            std::wstring newCol;
                            if (InputDialog::Show(hwnd, m_dpi, GetThemeColors(m_theme), L"New Collection", L"Collection name:", newCol) && !newCol.empty()) {
                                m_clipboardCollectionFilter = newCol;
                                FilterItems();
                            }
                        } else if (cmd == 9002 && !m_clipboardCollectionFilter.empty()) {
                            std::wstring newCol = m_clipboardCollectionFilter;
                            if (InputDialog::Show(hwnd, m_dpi, GetThemeColors(m_theme), L"Rename Collection", L"New name:", newCol) && !newCol.empty()) {
                                m_clipboard.RenameCollection(m_clipboardCollectionFilter, newCol);
                                m_clipboardCollectionFilter = newCol;
                                FilterItems();
                            }
                        } else if (cmd == 9003 && !m_clipboardCollectionFilter.empty()) {
                            m_clipboard.DeleteCollection(m_clipboardCollectionFilter);
                            m_clipboardCollectionFilter.clear();
                            FilterItems();
                        } else if (cmd >= 2 && (size_t)(cmd - 2) < cols.size()) {
                            m_clipboardCollectionFilter = cols[cmd - 2];
                            FilterItems();
                        }
                    }
                    return 0;
                }
                if (PtInRect(&m_rcClipClear, ptMouse)) {
                    m_clipboard.ClearHistoryKeepPinnedAndFavorites();
                    FilterItems();
                    return 0;
                }
            } else {
                for (size_t i = 0; i < m_profileTabs.size(); ++i) {
                    if (PtInRect(&m_profileTabs[i].rect, ptMouse)) {
                        m_activeProfile = m_profileTabs[i].name;
                        Config::SaveProfiles(m_profiles, m_activeProfile);
                        FilterItems();
                        return 0;
                    }
                }
            }

            int listY = LauncherRenderer::ListY(m_dpi);
            int bottomY = m_height - LauncherRenderer::BottomPadding(m_dpi);
            if (ptMouse.x >= LauncherRenderer::ContentLeft(m_dpi) && ptMouse.y >= listY && ptMouse.y < bottomY) {
                int clickIdx = (ptMouse.y - listY + m_scrollOffset) / CurrentItemHeight();
                int totalCount = CurrentTotalCount();
                if (clickIdx >= 0 && clickIdx < totalCount) {
                    m_selectedIndex = clickIdx;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    LaunchItem(clickIdx);
                }
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            if (ValidateItemPaths()) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            POINT ptMouse = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

            if (m_activeSidebarTab == SidebarTab::QuickLaunch) {
                for (size_t i = 0; i < m_profileTabs.size(); ++i) {
                    if (PtInRect(&m_profileTabs[i].rect, ptMouse)) {
                        POINT ptScreen = ptMouse;
                        ClientToScreen(hwnd, &ptScreen);
                        ShowProfileContextMenu(i, ptScreen);
                        return 0;
                    }
                }
            }

            int listY = LauncherRenderer::ListY(m_dpi);
            int bottomY = m_height - LauncherRenderer::BottomPadding(m_dpi);
            if (ptMouse.x >= LauncherRenderer::ContentLeft(m_dpi) && ptMouse.y >= listY && ptMouse.y < bottomY) {
                int clickIdx = (ptMouse.y - listY + m_scrollOffset) / CurrentItemHeight();
                POINT ptScreen = ptMouse;
                ClientToScreen(hwnd, &ptScreen);
                if (m_activeSidebarTab == SidebarTab::Clipboard) {
                    if (clickIdx >= 0 && (size_t)clickIdx < m_clipboardFilteredIndices.size()) {
                        ShowClipboardContextMenu(clickIdx, ptScreen);
                    }
                    return 0;
                }
            }
            if (ptMouse.y >= listY && ptMouse.y < bottomY) {
                int clickIdx = (ptMouse.y - listY + m_scrollOffset) / CurrentItemHeight();
                if (clickIdx >= 0 && (size_t)clickIdx < m_filteredIndices.size()) {
                    m_selectedIndex = clickIdx;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    POINT ptScreen = ptMouse;
                    ClientToScreen(hwnd, &ptScreen);
                    ShowItemContextMenu(clickIdx, ptScreen);
                }
            }
            return 0;
        }

        case WM_PAINT:
            OnPaint(hwnd);
            return 0;

        case WM_HOTKEY:
            if (wParam == 2) {
                OpenClipboardTab();
            }
            return 0;

        case WM_DESTROY: {
            if (m_hwndEdit) {
                RemoveWindowSubclass(m_hwndEdit, LauncherWindow::EditSubclassProc, 0);
            }
            if (m_hasPosition) {
                RECT rc;
                if (GetWindowRect(hwnd, &rc)) {
                    m_x = rc.left;
                    m_y = rc.top;
                }
            }
            int logicalW = MulDiv(m_width, 96, (int)m_dpi);
            int logicalH = MulDiv(m_height, 96, (int)m_dpi);
            Config::SaveSettings(m_hasPosition ? m_x : CW_USEDEFAULT, m_hasPosition ? m_y : CW_USEDEFAULT, logicalW, logicalH, m_theme);
            return 0;
        }

        case WM_NCDESTROY:
            m_hwnd = nullptr;
            m_hwndEdit = nullptr;
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void LauncherWindow::OnSize(int w, int h) {
    m_width = w;
    m_height = h;
    UpdateLayout();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void LauncherWindow::OnPaint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);

    LauncherRenderState state;
    state.width = m_width;
    state.height = m_height;
    state.dpi = m_dpi;
    state.colors = GetThemeColors(m_theme);
    state.hAppIcon = m_hAppIcon;
    state.hFontTitle = m_hFontTitle;
    state.hFontItemTitle = m_hFontItemTitle;
    state.hFontPath = m_hFontPath;
    state.hFontBadge = m_hFontBadge;
    state.windowPinned = m_windowPinned;
    state.showPath = m_showPath;
    state.searchFocused = m_searchFocused;
    state.hasSearchText = m_hasSearchText;
    state.hoveredPinButton = m_hoveredPinButton;
    state.activeSidebarTab = m_activeSidebarTab;
    state.rcSidebarLaunch = m_rcSidebarLaunch;
    state.rcSidebarClipboard = m_rcSidebarClipboard;
    state.hoveredSidebarLaunch = m_hoveredSidebarLaunch;
    state.hoveredSidebarClipboard = m_hoveredSidebarClipboard;
    state.clipboardEntries = &m_clipboard.GetEntries();
    state.clipboardFilteredIndices = &m_clipboardFilteredIndices;
    state.clipboardSort = m_clipboardSort;
    state.clipboardHasMore = m_clipboardHasMore;
    state.clipboardTypeFilter = m_clipboardTypeFilter;
    state.clipboardCollectionFilter = m_clipboardCollectionFilter;
    state.clipboardBulkMode = m_clipboardBulkMode;
    state.clipboardBulkSelected = &m_clipboardBulkSelected;
    state.clipboardRevealedIds = &m_clipboardRevealedIds;
    state.rcClipSortNewest = m_rcClipNewest;
    state.rcClipSortOldest = m_rcClipOldest;
    state.rcClipSortMostUsed = m_rcClipMostUsed;
    state.rcClipFilter = m_rcClipFilter;
    state.rcClipCollection = m_rcClipCollection;
    state.rcClipClear = m_rcClipClear;
    state.hoveredSettingsButton = m_hoveredSettingsButton;
    state.hoveredPlusButton = m_hoveredPlusButton;
    state.hoveredClearButton = m_hoveredClearButton;
    state.rcPinButton = m_rcPinButton;
    state.rcSettingsButton = m_rcSettingsButton;
    state.rcPlusButton = m_rcPlusButton;
    state.rcClearButton = m_rcClearButton;
    state.profiles = &m_profiles;
    state.activeProfile = m_activeProfile;
    state.hoveredProfileIndex = m_hoveredProfileIndex;
    state.profileScrollOffset = m_profileScrollOffset;
    state.profileTabs = &m_profileTabs;
    state.allItems = &m_allItems;
    state.filteredIndices = &m_filteredIndices;
    state.selectedIndex = m_selectedIndex;
    state.hoveredIndex = m_hoveredIndex;
    state.scrollOffset = m_scrollOffset;

    LauncherRenderer::Render(hwnd, hdc, state);
    EndPaint(hwnd, &ps);
}

void LauncherWindow::ScrollToSelection() {
    int totalCount = CurrentTotalCount();
    if (m_selectedIndex < 0 || m_selectedIndex >= totalCount) return;

    int itemH = CurrentItemHeight();
    int itemY = m_selectedIndex * itemH;
    int listHeight = std::max(0, m_height - LauncherRenderer::ListY(m_dpi) - LauncherRenderer::BottomPadding(m_dpi));

    if (itemY < m_scrollOffset) {
        m_scrollOffset = itemY;
    } else if (itemY + itemH > m_scrollOffset + listHeight) {
        m_scrollOffset = itemY + itemH - listHeight;
    }

    int maxScroll = std::max(0, totalCount * itemH - listHeight);
    m_scrollOffset = std::clamp(m_scrollOffset, 0, maxScroll);
}

LRESULT CALLBACK LauncherWindow::EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    (void)uIdSubclass;
    LauncherWindow* pWindow = (LauncherWindow*)dwRefData;

    switch (msg) {
        case WM_GETDLGCODE:
            return DLGC_WANTALLKEYS;

        case WM_KEYDOWN: {
            if (wParam == VK_DOWN) {
                int sz = pWindow->CurrentTotalCount();
                if (sz > 0) {
                    pWindow->m_selectedIndex = (pWindow->m_selectedIndex + 1) % sz;
                    pWindow->ScrollToSelection();
                    InvalidateRect(pWindow->m_hwnd, nullptr, FALSE);
                }
                return 0;
            } else if (wParam == VK_UP) {
                int sz = pWindow->CurrentTotalCount();
                if (sz > 0) {
                    pWindow->m_selectedIndex = (pWindow->m_selectedIndex - 1 + sz) % sz;
                    pWindow->ScrollToSelection();
                    InvalidateRect(pWindow->m_hwnd, nullptr, FALSE);
                }
                return 0;
            } else if ((wParam == VK_LEFT || wParam == VK_RIGHT) && (GetKeyState(VK_CONTROL) & 0x8000)) {
                if (!pWindow->m_profiles.empty()) {
                    size_t idx = 0;
                    for (size_t i = 0; i < pWindow->m_profiles.size(); ++i) {
                        if (_wcsicmp(pWindow->m_profiles[i].c_str(), pWindow->m_activeProfile.c_str()) == 0) {
                            idx = i;
                            break;
                        }
                    }
                    if (wParam == VK_LEFT) idx = (idx == 0) ? (pWindow->m_profiles.size() - 1) : (idx - 1);
                    else idx = (idx + 1) % pWindow->m_profiles.size();
                    pWindow->m_activeProfile = pWindow->m_profiles[idx];
                    Config::SaveProfiles(pWindow->m_profiles, pWindow->m_activeProfile);
                    pWindow->FilterItems();
                }
                return 0;
            } else if (wParam == VK_RETURN) {
                pWindow->LaunchSelected();
                return 0;
            } else if (wParam == VK_ESCAPE) {
                pWindow->Hide();
                return 0;
            } else if (wParam == 'F' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                SendMessageW(hwnd, EM_SETSEL, 0, -1);
                return 0;
            }
            break;
        }
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}
