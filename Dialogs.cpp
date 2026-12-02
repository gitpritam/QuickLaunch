#include "Dialogs.h"
#include "DialogChrome.h"
#include "Config.h"
#include "resource.h"
#include <commctrl.h>
#include <shlobj.h>
#include <uxtheme.h>
#include <vector>

void InitDialogChrome(DialogChrome& chrome, UINT dpi, const ThemeColors& colors) {
    chrome.dpi = dpi;
    chrome.colors = colors;
    chrome.hFont = CreateAppFont(10, FW_NORMAL, dpi);
    chrome.hFontBold = CreateAppFont(10, FW_SEMIBOLD, dpi);
    chrome.hBrushBg = CreateSolidBrush(colors.headerBg);
    chrome.hBrushEdit = CreateSolidBrush(colors.editBg);
}

void DestroyDialogChrome(DialogChrome& chrome) {
    if (chrome.hFont) DeleteObject(chrome.hFont);
    if (chrome.hFontBold) DeleteObject(chrome.hFontBold);
    if (chrome.hBrushBg) DeleteObject(chrome.hBrushBg);
    if (chrome.hBrushEdit) DeleteObject(chrome.hBrushEdit);
}

LRESULT HandleDialogCtlColor(UINT msg, WPARAM wParam, const DialogChrome* chrome) {
    if (!chrome) return 0;
    HDC hdc = (HDC)wParam;
    if (msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN) {
        SetTextColor(hdc, chrome->colors.textPrimary);
        SetBkColor(hdc, chrome->colors.headerBg);
        return (LRESULT)chrome->hBrushBg;
    }
    if (msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX) {
        SetTextColor(hdc, chrome->colors.editText);
        SetBkColor(hdc, chrome->colors.editBg);
        return (LRESULT)chrome->hBrushEdit;
    }
    return 0;
}

bool HandleDialogDrawItem(const DRAWITEMSTRUCT* dis, const DialogChrome* chrome, int dangerId) {
    if (!dis || !chrome) return false;

    if (dis->CtlType == ODT_BUTTON) {
        DialogBtnRole role = DialogBtnRole::Secondary;
        if ((int)dis->CtlID == IDOK) role = DialogBtnRole::Primary;
        else if ((int)dis->CtlID == dangerId) role = DialogBtnRole::Danger;

        bool pressed = (dis->itemState & ODS_SELECTED) != 0;
        bool focused = (dis->itemState & ODS_FOCUS) != 0;
        bool disabled = (dis->itemState & ODS_DISABLED) != 0;

        COLORREF fill = chrome->colors.surface;
        COLORREF border = focused ? chrome->colors.cardSelectedBorder : chrome->colors.border;
        COLORREF text = disabled ? chrome->colors.textMuted : chrome->colors.textPrimary;

        if (role == DialogBtnRole::Primary) {
            fill = disabled ? chrome->colors.surface : (pressed ? chrome->colors.accentHover : chrome->colors.accent);
            border = disabled ? chrome->colors.border : (focused ? chrome->colors.textOnAccent : chrome->colors.accent);
            text = disabled ? chrome->colors.textMuted : chrome->colors.textOnAccent;
        } else if (role == DialogBtnRole::Danger) {
            fill = pressed ? chrome->colors.dangerHover : chrome->colors.dangerBg;
            border = focused ? chrome->colors.dangerText : chrome->colors.dangerBg;
            text = chrome->colors.dangerText;
        } else if (pressed && !disabled) {
            fill = chrome->colors.surfaceHover;
        }

        FillRect(dis->hDC, &dis->rcItem, chrome->hBrushBg);
        FillRoundRect(dis->hDC, dis->rcItem, ScalePx(10, chrome->dpi), fill, border, 1);

        wchar_t label[128] = {};
        GetWindowTextW(dis->hwndItem, label, _countof(label));
        SetBkMode(dis->hDC, TRANSPARENT);
        SetTextColor(dis->hDC, text);
        HGDIOBJ oldFont = SelectObject(dis->hDC, (role == DialogBtnRole::Primary) ? chrome->hFontBold : chrome->hFont);
        RECT rcText = dis->rcItem;
        DrawTextW(dis->hDC, label, -1, &rcText, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dis->hDC, oldFont);
        return true;
    }

    if (dis->CtlType == ODT_COMBOBOX) {
        bool selected = (dis->itemState & ODS_SELECTED) != 0;
        COLORREF bg = selected ? chrome->colors.accent : chrome->colors.editBg;
        COLORREF fg = selected ? chrome->colors.textOnAccent : chrome->colors.editText;

        HBRUSH hBrush = CreateSolidBrush(bg);
        FillRect(dis->hDC, &dis->rcItem, hBrush);
        DeleteObject(hBrush);

        if (dis->itemID != (UINT)-1) {
            wchar_t text[128] = {};
            SendMessageW(dis->hwndItem, CB_GETLBTEXT, dis->itemID, (LPARAM)text);
            SetBkMode(dis->hDC, TRANSPARENT);
            SetTextColor(dis->hDC, fg);
            HGDIOBJ oldFont = SelectObject(dis->hDC, chrome->hFont);
            RECT rcText = dis->rcItem;
            rcText.left += ScalePx(8, chrome->dpi);
            DrawTextW(dis->hDC, text, -1, &rcText, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dis->hDC, oldFont);
        }
        return true;
    }

    return false;
}

void CloseModalWindow(HWND hwnd) {
    HWND hwndOwner = GetWindow(hwnd, GW_OWNER);
    if (hwndOwner) {
        EnableWindow(hwndOwner, TRUE);
        SetForegroundWindow(hwndOwner);
    }
    DestroyWindow(hwnd);
}

void RunModalDialog(
    HWND hwndOwner,
    const wchar_t* className,
    WNDPROC dlgProc,
    const std::wstring& title,
    int width,
    int height,
    const DialogChrome& chrome,
    void* userParam
) {
    HINSTANCE hInstance = (HINSTANCE)GetWindowLongPtrW(hwndOwner, GWLP_HINSTANCE);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = dlgProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = className;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = chrome.hBrushBg;
    wc.hIcon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);

    RegisterClassExW(&wc);

    RECT rcOwner = {};
    GetWindowRect(hwndOwner, &rcOwner);
    int x = rcOwner.left + (rcOwner.right - rcOwner.left - width) / 2;
    int y = rcOwner.top + (rcOwner.bottom - rcOwner.top - height) / 2;
    ClampRectToMonitorWorkArea(x, y, width, height, hwndOwner);

    HWND hwndDlg = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        className,
        title.c_str(),
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, width, height,
        hwndOwner, nullptr, hInstance, userParam
    );

    if (hwndDlg) {
        ApplyDarkTitleBar(hwndDlg, !chrome.colors.isLight);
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
    }

    UnregisterClassW(className, hInstance);
}

HWND CreateDlgControl(
    HWND parent,
    const wchar_t* cls,
    const wchar_t* text,
    DWORD style,
    DWORD exStyle,
    int x, int y, int w, int h,
    int id,
    HFONT font,
    bool disableUxTheme
) {
    HINSTANCE hInst = (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE);
    HWND hwndCtrl = CreateWindowExW(
        exStyle, cls, text, style, x, y, w, h,
        parent, (HMENU)(INT_PTR)id, hInst, nullptr
    );
    if (hwndCtrl) {
        if (disableUxTheme) {
            SetWindowTheme(hwndCtrl, L"", L"");
        }
        if (font) {
            SendMessageW(hwndCtrl, WM_SETFONT, (WPARAM)font, TRUE);
        }
    }
    return hwndCtrl;
}

namespace {

std::wstring TrimWhitespace(const std::wstring& input) {
    size_t first = input.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) {
        return L"";
    }
    size_t last = input.find_last_not_of(L" \t\r\n");
    return input.substr(first, last - first + 1);
}

std::wstring ExtractBaseName(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos || pos + 1 >= path.length()) {
        return path;
    }
    std::wstring name = path.substr(pos + 1);
    return name.empty() ? path : name;
}

// ---------------- InputDialog ----------------

struct InputDialogState {
    DialogChrome chrome;
    std::wstring prompt;
    std::wstring value;
    bool accepted = false;
};

LRESULT CALLBACK InputDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    InputDialogState* state = nullptr;
    if (msg == WM_NCCREATE) {
        state = (InputDialogState*)((CREATESTRUCTW*)lParam)->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)state);
    } else {
        state = (InputDialogState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }

    switch (msg) {
        case WM_CREATE: {
            if (state) {
                auto S = [&](int px) { return ScalePx(px, state->chrome.dpi); };
                CreateDlgControl(hwnd, L"STATIC", state->prompt.c_str(),
                    WS_CHILD | WS_VISIBLE | SS_LEFT, 0,
                    S(18), S(16), S(300), S(22), 0, state->chrome.hFont);

                HWND hwndEdit = CreateDlgControl(hwnd, L"EDIT", state->value.c_str(),
                    WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                    S(18), S(44), S(300), S(28), 101, state->chrome.hFont);
                SetFocus(hwndEdit);
                SendMessageW(hwndEdit, EM_SETSEL, 0, -1);

                CreateDlgControl(hwnd, L"BUTTON", L"OK",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(136), S(88), S(88), S(32), IDOK, state->chrome.hFontBold);

                CreateDlgControl(hwnd, L"BUTTON", L"Cancel",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(232), S(88), S(86), S(32), IDCANCEL, state->chrome.hFont);
            }
            return 0;
        }
        case WM_DRAWITEM:
            if (HandleDialogDrawItem((const DRAWITEMSTRUCT*)lParam, state ? &state->chrome : nullptr)) {
                return TRUE;
            }
            break;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            LRESULT res = HandleDialogCtlColor(msg, wParam, state ? &state->chrome : nullptr);
            if (res) return res;
            break;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == IDOK && state) {
                wchar_t buf[256] = {};
                GetDlgItemTextW(hwnd, 101, buf, _countof(buf));
                std::wstring val = TrimWhitespace(buf);

                if (val.empty()) {
                    MessageBoxW(hwnd, L"Name cannot be empty.", L"Input Error", MB_OK | MB_ICONWARNING);
                    return 0;
                }
                if (val.find(L'|') != std::wstring::npos || val.find(L',') != std::wstring::npos) {
                    MessageBoxW(hwnd, L"Name cannot contain ',' or '|' characters.", L"Input Error", MB_OK | MB_ICONWARNING);
                    return 0;
                }
                state->value = val;
                state->accepted = true;
                CloseModalWindow(hwnd);
            } else if (id == IDCANCEL) {
                CloseModalWindow(hwnd);
            }
            return 0;
        }
        case WM_CLOSE:
            CloseModalWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ---------------- SettingsDialog ----------------

struct HotkeyKeyItem {
    std::wstring name;
    UINT vk;
};

const std::vector<HotkeyKeyItem>& GetHotkeyItems() {
    static std::vector<HotkeyKeyItem> items;
    if (items.empty()) {
        items = {
            { L"Space", VK_SPACE },
            { L"Tab", VK_TAB },
            { L"Enter", VK_RETURN },
            { L"Escape", VK_ESCAPE }
        };
        for (char ch = 'A'; ch <= 'Z'; ++ch) {
            items.push_back({ std::wstring(1, (wchar_t)ch), (UINT)ch });
        }
        for (char ch = '0'; ch <= '9'; ++ch) {
            items.push_back({ std::wstring(1, (wchar_t)ch), (UINT)ch });
        }
        for (int f = 1; f <= 12; ++f) {
            items.push_back({ L"F" + std::to_wstring(f), (UINT)(VK_F1 + f - 1) });
        }
    }
    return items;
}

struct SettingsDialogState {
    DialogChrome chrome;
    SettingsDialogData data;
};

LRESULT CALLBACK SettingsDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsDialogState* state = nullptr;
    if (msg == WM_NCCREATE) {
        state = (SettingsDialogState*)((CREATESTRUCTW*)lParam)->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)state);
    } else {
        state = (SettingsDialogState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }

    const auto& keyItems = GetHotkeyItems();

    switch (msg) {
        case WM_CREATE: {
            if (state) {
                auto S = [&](int px) { return ScalePx(px, state->chrome.dpi); };

                CreateDlgControl(hwnd, L"BUTTON", L"General",
                    WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 0,
                    S(16), S(12), S(364), S(150), 0, state->chrome.hFontBold, true);

                HWND hwndStartup = CreateDlgControl(hwnd, L"BUTTON", L"Start Quick Launcher with Windows",
                    WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, 0,
                    S(32), S(38), S(330), S(24), 201, state->chrome.hFont, true);
                SendMessageW(hwndStartup, BM_SETCHECK, state->data.startWithWindows ? BST_CHECKED : BST_UNCHECKED, 0);

                HWND hwndPinned = CreateDlgControl(hwnd, L"BUTTON", L"Stay Pinned Open (Don't auto-hide)",
                    WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, 0,
                    S(32), S(66), S(330), S(24), 202, state->chrome.hFont, true);
                SendMessageW(hwndPinned, BM_SETCHECK, state->data.alwaysPinned ? BST_CHECKED : BST_UNCHECKED, 0);

                HWND hwndShowPath = CreateDlgControl(hwnd, L"BUTTON", L"Show file/folder path on cards",
                    WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, 0,
                    S(32), S(94), S(330), S(24), 213, state->chrome.hFont, true);
                SendMessageW(hwndShowPath, BM_SETCHECK, state->data.showPath ? BST_CHECKED : BST_UNCHECKED, 0);

                CreateDlgControl(hwnd, L"STATIC", L"Theme:",
                    WS_CHILD | WS_VISIBLE | SS_LEFT, 0,
                    S(32), S(127), S(64), S(22), 0, state->chrome.hFont);

                HWND hwndTheme = CreateDlgControl(hwnd, L"COMBOBOX", L"",
                    WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_TABSTOP, 0,
                    S(102), S(123), S(150), S(120), 208, state->chrome.hFont);
                SetWindowTheme(hwndTheme, state->chrome.colors.isLight ? L"Explorer" : L"DarkMode_CFD", nullptr);
                SendMessageW(hwndTheme, CB_ADDSTRING, 0, (LPARAM)L"Dark");
                SendMessageW(hwndTheme, CB_ADDSTRING, 0, (LPARAM)L"Light");
                int themeIdx = (_wcsicmp(state->data.theme.c_str(), L"Light") == 0) ? 1 : 0;
                SendMessageW(hwndTheme, CB_SETCURSEL, themeIdx, 0);

                CreateDlgControl(hwnd, L"BUTTON", L"Window Size (px)",
                    WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 0,
                    S(16), S(172), S(364), S(74), 0, state->chrome.hFontBold, true);

                CreateDlgControl(hwnd, L"STATIC", L"Width:",
                    WS_CHILD | WS_VISIBLE | SS_LEFT, 0,
                    S(32), S(203), S(52), S(22), 0, state->chrome.hFont);

                HWND hwndWidth = CreateDlgControl(hwnd, L"EDIT", std::to_wstring(state->data.windowWidth).c_str(),
                    WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                    S(88), S(200), S(92), S(26), 209, state->chrome.hFont);

                HWND hwndWidthSpin = CreateDlgControl(hwnd, UPDOWN_CLASSW, L"",
                    WS_CHILD | WS_VISIBLE | UDS_SETBUDDYINT | UDS_ALIGNRIGHT | UDS_ARROWKEYS | UDS_NOTHOUSANDS, 0,
                    0, 0, 0, 0, 211, nullptr);
                SendMessageW(hwndWidthSpin, UDM_SETBUDDY, (WPARAM)hwndWidth, 0);
                SendMessageW(hwndWidthSpin, UDM_SETRANGE32, 300, 1200);
                SendMessageW(hwndWidthSpin, UDM_SETPOS32, 0, state->data.windowWidth);

                CreateDlgControl(hwnd, L"STATIC", L"Height:",
                    WS_CHILD | WS_VISIBLE | SS_LEFT, 0,
                    S(204), S(203), S(56), S(22), 0, state->chrome.hFont);

                HWND hwndHeight = CreateDlgControl(hwnd, L"EDIT", std::to_wstring(state->data.windowHeight).c_str(),
                    WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                    S(264), S(200), S(96), S(26), 210, state->chrome.hFont);

                HWND hwndHeightSpin = CreateDlgControl(hwnd, UPDOWN_CLASSW, L"",
                    WS_CHILD | WS_VISIBLE | UDS_SETBUDDYINT | UDS_ALIGNRIGHT | UDS_ARROWKEYS | UDS_NOTHOUSANDS, 0,
                    0, 0, 0, 0, 212, nullptr);
                SendMessageW(hwndHeightSpin, UDM_SETBUDDY, (WPARAM)hwndHeight, 0);
                SendMessageW(hwndHeightSpin, UDM_SETRANGE32, 340, 1200);
                SendMessageW(hwndHeightSpin, UDM_SETPOS32, 0, state->data.windowHeight);

                CreateDlgControl(hwnd, L"BUTTON", L"Global Shortcut Key",
                    WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 0,
                    S(16), S(256), S(364), S(146), 0, state->chrome.hFontBold, true);

                auto addMod = [&](const wchar_t* lbl, int x, int id, UINT modFlag) {
                    HWND cb = CreateDlgControl(hwnd, L"BUTTON", lbl,
                        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, 0,
                        S(x), S(284), S(72), S(24), id, state->chrome.hFont, true);
                    SendMessageW(cb, BM_SETCHECK, (state->data.hotkeyModifiers & modFlag) ? BST_CHECKED : BST_UNCHECKED, 0);
                };
                addMod(L"Ctrl", 32, 203, MOD_CONTROL);
                addMod(L"Alt", 112, 204, MOD_ALT);
                addMod(L"Shift", 192, 205, MOD_SHIFT);
                addMod(L"Win", 272, 206, MOD_WIN);

                CreateDlgControl(hwnd, L"STATIC", L"Shortcut Key:",
                    WS_CHILD | WS_VISIBLE | SS_LEFT, 0,
                    S(32), S(320), S(160), S(22), 0, state->chrome.hFont);

                HWND hwndCombo = CreateDlgControl(hwnd, L"COMBOBOX", L"",
                    WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP, 0,
                    S(32), S(346), S(220), S(220), 207, state->chrome.hFont);
                SetWindowTheme(hwndCombo, state->chrome.colors.isLight ? L"Explorer" : L"DarkMode_CFD", nullptr);

                int selectIdx = 0;
                for (size_t i = 0; i < keyItems.size(); ++i) {
                    SendMessageW(hwndCombo, CB_ADDSTRING, 0, (LPARAM)keyItems[i].name.c_str());
                    if (keyItems[i].vk == state->data.hotkeyVk) {
                        selectIdx = (int)i;
                    }
                }
                SendMessageW(hwndCombo, CB_SETCURSEL, selectIdx, 0);

                CreateDlgControl(hwnd, L"BUTTON", L"Clipboard Privacy & Shortcut",
                    WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 0,
                    S(16), S(412), S(364), S(160), 0, state->chrome.hFontBold, true);

                HWND cbPriv = CreateDlgControl(hwnd, L"BUTTON", L"Private Mode (Pause)",
                    WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, 0,
                    S(32), S(438), S(165), S(22), 214, state->chrome.hFont, true);
                SendMessageW(cbPriv, BM_SETCHECK, state->data.clipPrivateMode ? BST_CHECKED : BST_UNCHECKED, 0);

                HWND cbExit = CreateDlgControl(hwnd, L"BUTTON", L"Clear History on Exit",
                    WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, 0,
                    S(204), S(438), S(165), S(22), 215, state->chrome.hFont, true);
                SendMessageW(cbExit, BM_SETCHECK, state->data.clipClearOnExit ? BST_CHECKED : BST_UNCHECKED, 0);

                CreateDlgControl(hwnd, L"STATIC", L"Expire Days (0=Never):",
                    WS_CHILD | WS_VISIBLE | SS_LEFT, 0,
                    S(32), S(468), S(130), S(20), 0, state->chrome.hFont);
                CreateDlgControl(hwnd, L"EDIT", std::to_wstring(state->data.clipExpireDays).c_str(),
                    WS_CHILD | WS_VISIBLE | WS_BORDER | ES_NUMBER | WS_TABSTOP, 0,
                    S(164), S(466), S(54), S(22), 216, state->chrome.hFont);

                CreateDlgControl(hwnd, L"STATIC", L"Max Items:",
                    WS_CHILD | WS_VISIBLE | SS_LEFT, 0,
                    S(228), S(468), S(68), S(20), 0, state->chrome.hFont);
                CreateDlgControl(hwnd, L"EDIT", std::to_wstring(state->data.clipMaxHistory).c_str(),
                    WS_CHILD | WS_VISIBLE | WS_BORDER | ES_NUMBER | WS_TABSTOP, 0,
                    S(298), S(466), S(66), S(22), 217, state->chrome.hFont);

                CreateDlgControl(hwnd, L"STATIC", L"Clipboard Shortcut:",
                    WS_CHILD | WS_VISIBLE | SS_LEFT, 0,
                    S(32), S(498), S(160), S(20), 0, state->chrome.hFont);

                auto addClipMod = [&](const wchar_t* lbl, int x, int id, UINT modFlag) {
                    HWND cb = CreateDlgControl(hwnd, L"BUTTON", lbl,
                        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, 0,
                        S(x), S(524), S(48), S(22), id, state->chrome.hFont, true);
                    SendMessageW(cb, BM_SETCHECK, (state->data.clipHotkeyMod & modFlag) ? BST_CHECKED : BST_UNCHECKED, 0);
                };
                addClipMod(L"Ctrl", 32, 218, MOD_CONTROL);
                addClipMod(L"Alt", 82, 219, MOD_ALT);
                addClipMod(L"Shift", 132, 220, MOD_SHIFT);
                addClipMod(L"Win", 188, 222, MOD_WIN);

                HWND hwndClipCombo = CreateDlgControl(hwnd, L"COMBOBOX", L"",
                    WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL | WS_TABSTOP, 0,
                    S(244), S(522), S(120), S(220), 221, state->chrome.hFont);
                SetWindowTheme(hwndClipCombo, state->chrome.colors.isLight ? L"Explorer" : L"DarkMode_CFD", nullptr);
                int clipSelIdx = 0;
                for (size_t i = 0; i < keyItems.size(); ++i) {
                    SendMessageW(hwndClipCombo, CB_ADDSTRING, 0, (LPARAM)keyItems[i].name.c_str());
                    if (keyItems[i].vk == state->data.clipHotkeyVk) clipSelIdx = (int)i;
                }
                SendMessageW(hwndClipCombo, CB_SETCURSEL, clipSelIdx, 0);

                CreateDlgControl(hwnd, L"BUTTON", L"Save Settings",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(162), S(586), S(114), S(32), IDOK, state->chrome.hFontBold);

                CreateDlgControl(hwnd, L"BUTTON", L"Cancel",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(284), S(586), S(96), S(32), IDCANCEL, state->chrome.hFont);
            }
            return 0;
        }
        case WM_MEASUREITEM: {
            MEASUREITEMSTRUCT* mis = (MEASUREITEMSTRUCT*)lParam;
            if (mis && mis->CtlType == ODT_COMBOBOX && state) {
                mis->itemHeight = ScalePx(24, state->chrome.dpi);
                return TRUE;
            }
            break;
        }
        case WM_DRAWITEM:
            if (HandleDialogDrawItem((const DRAWITEMSTRUCT*)lParam, state ? &state->chrome : nullptr)) {
                return TRUE;
            }
            break;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            LRESULT res = HandleDialogCtlColor(msg, wParam, state ? &state->chrome : nullptr);
            if (res) return res;
            break;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == IDOK && state) {
                UINT mods = 0;
                if (SendMessageW(GetDlgItem(hwnd, 203), BM_GETCHECK, 0, 0) == BST_CHECKED) mods |= MOD_CONTROL;
                if (SendMessageW(GetDlgItem(hwnd, 204), BM_GETCHECK, 0, 0) == BST_CHECKED) mods |= MOD_ALT;
                if (SendMessageW(GetDlgItem(hwnd, 205), BM_GETCHECK, 0, 0) == BST_CHECKED) mods |= MOD_SHIFT;
                if (SendMessageW(GetDlgItem(hwnd, 206), BM_GETCHECK, 0, 0) == BST_CHECKED) mods |= MOD_WIN;

                UINT vk = state->data.hotkeyVk;
                int curSel = (int)SendMessageW(GetDlgItem(hwnd, 207), CB_GETCURSEL, 0, 0);
                if (curSel >= 0 && curSel < (int)keyItems.size()) {
                    vk = keyItems[curSel].vk;
                }

                bool isFunctionKey = (vk >= VK_F1 && vk <= VK_F12);
                if (mods == 0 && !isFunctionKey) {
                    MessageBoxW(hwnd,
                        L"Please select at least one modifier key (Ctrl, Alt, Shift, or Win) unless using a function key (F1-F12).",
                        L"Invalid Shortcut", MB_OK | MB_ICONWARNING);
                    return 0;
                }

                int newW = (int)GetDlgItemInt(hwnd, 209, nullptr, FALSE);
                int newH = (int)GetDlgItemInt(hwnd, 210, nullptr, FALSE);
                if (newW < 300 || newW > 1200 || newH < 340 || newH > 1200) {
                    MessageBoxW(hwnd,
                        L"Width must be between 300 and 1200 px, and Height must be between 340 and 1200 px.",
                        L"Invalid Window Size", MB_OK | MB_ICONWARNING);
                    return 0;
                }

                int themeSel = (int)SendMessageW(GetDlgItem(hwnd, 208), CB_GETCURSEL, 0, 0);
                state->data.theme = (themeSel == 1) ? L"Light" : L"Dark";
                state->data.windowWidth = newW;
                state->data.windowHeight = newH;
                state->data.startWithWindows = SendMessageW(GetDlgItem(hwnd, 201), BM_GETCHECK, 0, 0) == BST_CHECKED;
                state->data.alwaysPinned = SendMessageW(GetDlgItem(hwnd, 202), BM_GETCHECK, 0, 0) == BST_CHECKED;
                state->data.showPath = SendMessageW(GetDlgItem(hwnd, 213), BM_GETCHECK, 0, 0) == BST_CHECKED;
                state->data.hotkeyModifiers = mods;
                state->data.hotkeyVk = vk;

                state->data.clipPrivateMode = SendMessageW(GetDlgItem(hwnd, 214), BM_GETCHECK, 0, 0) == BST_CHECKED;
                state->data.clipClearOnExit = SendMessageW(GetDlgItem(hwnd, 215), BM_GETCHECK, 0, 0) == BST_CHECKED;
                state->data.clipExpireDays = (int)GetDlgItemInt(hwnd, 216, nullptr, FALSE);
                int maxHist = (int)GetDlgItemInt(hwnd, 217, nullptr, FALSE);
                state->data.clipMaxHistory = std::max(50, maxHist);

                UINT cMods = 0;
                if (SendMessageW(GetDlgItem(hwnd, 218), BM_GETCHECK, 0, 0) == BST_CHECKED) cMods |= MOD_CONTROL;
                if (SendMessageW(GetDlgItem(hwnd, 219), BM_GETCHECK, 0, 0) == BST_CHECKED) cMods |= MOD_ALT;
                if (SendMessageW(GetDlgItem(hwnd, 220), BM_GETCHECK, 0, 0) == BST_CHECKED) cMods |= MOD_SHIFT;
                if (SendMessageW(GetDlgItem(hwnd, 222), BM_GETCHECK, 0, 0) == BST_CHECKED) cMods |= MOD_WIN;
                if (cMods != 0) state->data.clipHotkeyMod = cMods;
                int cSel = (int)SendMessageW(GetDlgItem(hwnd, 221), CB_GETCURSEL, 0, 0);
                if (cSel >= 0 && cSel < (int)keyItems.size()) {
                    state->data.clipHotkeyVk = keyItems[cSel].vk;
                }

                state->data.accepted = true;
                CloseModalWindow(hwnd);
            } else if (id == IDCANCEL) {
                CloseModalWindow(hwnd);
            }
            return 0;
        }
        case WM_CLOSE:
            CloseModalWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ---------------- ItemEditorDialog (Missing Item & Edit Item) ----------------

struct ItemDialogState {
    DialogChrome chrome;
    ItemDialogData data;
    std::wstring initialDefaultTitle;
};

static void BrowseForReplacementPath(HWND hwnd, ItemDialogState* state, bool isFolder) {
    std::wstring chosen;
    if (isFolder) {
        BROWSEINFOW bi = {};
        bi.hwndOwner = hwnd;
        bi.lpszTitle = L"Select Folder:";
        bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
        if (pidl) {
            wchar_t szDir[MAX_PATH] = {};
            if (SHGetPathFromIDListW(pidl, szDir)) {
                chosen = szDir;
            }
            CoTaskMemFree(pidl);
        }
    } else {
        std::vector<wchar_t> szFile(32768, 0);
        OPENFILENAMEW ofn = {};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFile = szFile.data();
        ofn.nMaxFile = (DWORD)szFile.size();
        ofn.lpstrFilter = L"All Files\0*.*\0Executables\0*.exe;*.bat;*.cmd\0";
        ofn.nFilterIndex = 1;
        ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER | OFN_NODEREFERENCELINKS;
        if (GetOpenFileNameW(&ofn)) {
            chosen = szFile.data();
        }
    }

    if (!chosen.empty()) {
        SetDlgItemTextW(hwnd, 302, chosen.c_str());
        if (state) {
            wchar_t titleBuf[512] = {};
            GetDlgItemTextW(hwnd, 301, titleBuf, _countof(titleBuf));
            std::wstring curTitle = TrimWhitespace(titleBuf);
            if (curTitle.empty() || curTitle == state->initialDefaultTitle) {
                std::wstring newTitle = ExtractBaseName(chosen);
                SetDlgItemTextW(hwnd, 301, newTitle.c_str());
                state->initialDefaultTitle = newTitle;
            }
        }
    }
}

LRESULT CALLBACK ItemEditorDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ItemDialogState* state = nullptr;
    if (msg == WM_NCCREATE) {
        state = (ItemDialogState*)((CREATESTRUCTW*)lParam)->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)state);
    } else {
        state = (ItemDialogState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }

    switch (msg) {
        case WM_CREATE: {
            if (state) {
                auto S = [&](int px) { return ScalePx(px, state->chrome.dpi); };

                const wchar_t* banner = state->data.isMissing
                    ? L"Path not found! Edit the path below, browse to a new location, or delete this item."
                    : L"Update the shortcut title or target path below.";

                CreateDlgControl(hwnd, L"STATIC", banner,
                    WS_CHILD | WS_VISIBLE | SS_LEFT, 0,
                    S(18), S(14), S(424), S(38), 300, state->chrome.hFontBold);

                CreateDlgControl(hwnd, L"STATIC", L"Title:",
                    WS_CHILD | WS_VISIBLE | SS_LEFT, 0,
                    S(18), S(60), S(380), S(20), 0, state->chrome.hFont);

                CreateDlgControl(hwnd, L"EDIT", state->data.title.c_str(),
                    WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                    S(18), S(82), S(424), S(28), 301, state->chrome.hFont);

                CreateDlgControl(hwnd, L"STATIC", L"Path:",
                    WS_CHILD | WS_VISIBLE | SS_LEFT, 0,
                    S(18), S(120), S(380), S(20), 0, state->chrome.hFont);

                HWND hwndPath = CreateDlgControl(hwnd, L"EDIT", state->data.path.c_str(),
                    WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE,
                    S(18), S(142), S(276), S(28), 302, state->chrome.hFont);
                SetFocus(hwndPath);
                SendMessageW(hwndPath, EM_SETSEL, 0, -1);

                CreateDlgControl(hwnd, L"BUTTON", L"File...",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(302), S(141), S(66), S(30), 303, state->chrome.hFont);

                CreateDlgControl(hwnd, L"BUTTON", L"Folder...",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(374), S(141), S(68), S(30), 304, state->chrome.hFont);

                CreateDlgControl(hwnd, L"BUTTON", L"Delete Item",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(18), S(190), S(110), S(32), 305, state->chrome.hFontBold);

                CreateDlgControl(hwnd, L"BUTTON", L"Save Path",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(242), S(190), S(104), S(32), IDOK, state->chrome.hFontBold);

                CreateDlgControl(hwnd, L"BUTTON", L"Cancel",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(354), S(190), S(88), S(32), IDCANCEL, state->chrome.hFont);
            }
            return 0;
        }
        case WM_DRAWITEM:
            if (HandleDialogDrawItem((const DRAWITEMSTRUCT*)lParam, state ? &state->chrome : nullptr, 305)) {
                return TRUE;
            }
            break;
        case WM_CTLCOLORSTATIC: {
            if (state && GetDlgCtrlID((HWND)lParam) == 300 && state->data.isMissing) {
                HDC hdc = (HDC)wParam;
                SetTextColor(hdc, state->chrome.colors.warningText);
                SetBkColor(hdc, state->chrome.colors.headerBg);
                return (LRESULT)state->chrome.hBrushBg;
            }
            LRESULT res = HandleDialogCtlColor(msg, wParam, state ? &state->chrome : nullptr);
            if (res) return res;
            break;
        }
        case WM_CTLCOLOREDIT: {
            LRESULT res = HandleDialogCtlColor(msg, wParam, state ? &state->chrome : nullptr);
            if (res) return res;
            break;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == 303) {
                BrowseForReplacementPath(hwnd, state, false);
            } else if (id == 304) {
                BrowseForReplacementPath(hwnd, state, true);
            } else if (id == 305 && state) {
                state->data.action = ItemDialogAction::Delete;
                CloseModalWindow(hwnd);
            } else if (id == IDOK && state) {
                wchar_t titleBuf[512] = {};
                wchar_t pathBuf[32768] = {};
                GetDlgItemTextW(hwnd, 301, titleBuf, _countof(titleBuf));
                GetDlgItemTextW(hwnd, 302, pathBuf, _countof(pathBuf));

                std::wstring newTitle = TrimWhitespace(titleBuf);
                std::wstring newPath = TrimWhitespace(pathBuf);

                if (newPath.empty()) {
                    MessageBoxW(hwnd, L"Path cannot be empty.", L"Invalid Path", MB_OK | MB_ICONWARNING);
                    return 0;
                }
                if (newTitle.find(L'|') != std::wstring::npos || newPath.find(L'|') != std::wstring::npos) {
                    MessageBoxW(hwnd, L"Title and path cannot contain '|' characters.", L"Invalid Input", MB_OK | MB_ICONWARNING);
                    return 0;
                }
                if (!Config::PathExists(newPath)) {
                    int choice = MessageBoxW(hwnd,
                        L"The specified path does not exist on disk.\n\nSave this path anyway?",
                        L"Path Not Found", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
                    if (choice != IDYES) {
                        return 0;
                    }
                }
                if (newTitle.empty()) {
                    newTitle = ExtractBaseName(newPath);
                }

                state->data.title = newTitle;
                state->data.path = newPath;
                state->data.action = ItemDialogAction::Save;
                CloseModalWindow(hwnd);
            } else if (id == IDCANCEL) {
                if (state) state->data.action = ItemDialogAction::Cancel;
                CloseModalWindow(hwnd);
            }
            return 0;
        }
        case WM_CLOSE:
            if (state) state->data.action = ItemDialogAction::Cancel;
            CloseModalWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

bool InputDialog::Show(
    HWND hwndOwner,
    UINT dpi,
    const ThemeColors& colors,
    const std::wstring& title,
    const std::wstring& prompt,
    std::wstring& inOutValue
) {
    InputDialogState state;
    InitDialogChrome(state.chrome, dpi, colors);
    state.prompt = prompt;
    state.value = inOutValue;

    RunModalDialog(
        hwndOwner,
        L"QuickLauncherInputDialogClass",
        InputDlgProc,
        title,
        ScalePx(352, dpi),
        ScalePx(172, dpi),
        state.chrome,
        &state
    );

    DestroyDialogChrome(state.chrome);

    if (state.accepted) {
        inOutValue = state.value;
        return true;
    }
    return false;
}

bool SettingsDialog::Show(
    HWND hwndOwner,
    UINT dpi,
    const ThemeColors& colors,
    SettingsDialogData& inOutData
) {
    SettingsDialogState state;
    InitDialogChrome(state.chrome, dpi, colors);
    state.data = inOutData;
    state.data.accepted = false;

    RunModalDialog(
        hwndOwner,
        L"QuickLauncherSettingsDialogClass",
        SettingsDlgProc,
        L"Quick Launcher Settings",
        ScalePx(412, dpi),
        ScalePx(670, dpi),
        state.chrome,
        &state
    );

    DestroyDialogChrome(state.chrome);

    if (state.data.accepted) {
        inOutData = state.data;
        return true;
    }
    return false;
}

ItemDialogAction ItemEditorDialog::Show(
    HWND hwndOwner,
    UINT dpi,
    const ThemeColors& colors,
    ItemDialogData& inOutData
) {
    ItemDialogState state;
    InitDialogChrome(state.chrome, dpi, colors);
    state.data = inOutData;
    state.data.action = ItemDialogAction::Cancel;
    state.initialDefaultTitle = ExtractBaseName(inOutData.path);

    std::wstring dlgTitle = inOutData.isMissing ? L"Missing Item - Edit Path or Delete" : L"Edit Shortcut";
    RunModalDialog(
        hwndOwner,
        L"QuickLauncherItemEditorDialogClass",
        ItemEditorDlgProc,
        dlgTitle,
        ScalePx(476, dpi),
        ScalePx(274, dpi),
        state.chrome,
        &state
    );

    DestroyDialogChrome(state.chrome);

    if (state.data.action == ItemDialogAction::Save) {
        inOutData.title = state.data.title;
        inOutData.path = state.data.path;
    }
    return state.data.action;
}
