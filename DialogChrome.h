#pragma once

#include <windows.h>
#include <string>
#include "Theme.h"

enum class DialogBtnRole {
    Secondary,
    Primary,
    Danger
};

struct DialogChrome {
    UINT dpi = 96;
    ThemeColors colors = {};
    HFONT hFont = nullptr;
    HFONT hFontBold = nullptr;
    HBRUSH hBrushBg = nullptr;
    HBRUSH hBrushEdit = nullptr;
};

void InitDialogChrome(DialogChrome& chrome, UINT dpi, const ThemeColors& colors);
void DestroyDialogChrome(DialogChrome& chrome);
LRESULT HandleDialogCtlColor(UINT msg, WPARAM wParam, const DialogChrome* chrome);
bool HandleDialogDrawItem(const DRAWITEMSTRUCT* dis, const DialogChrome* chrome, int dangerId = -1);
void CloseModalWindow(HWND hwnd);

void RunModalDialog(
    HWND hwndOwner,
    const wchar_t* className,
    WNDPROC dlgProc,
    const std::wstring& title,
    int width,
    int height,
    const DialogChrome& chrome,
    void* userParam
);

HWND CreateDlgControl(
    HWND parent,
    const wchar_t* cls,
    const wchar_t* text,
    DWORD style,
    DWORD exStyle,
    int x, int y, int w, int h,
    int id,
    HFONT font,
    bool disableUxTheme = false
);
