#pragma once

#include <windows.h>
#include <string>

struct ThemeColors {
    bool isLight;
    COLORREF bg;
    COLORREF headerBg;
    COLORREF surface;
    COLORREF surfaceHover;
    COLORREF cardSelected;
    COLORREF cardSelectedBorder;
    COLORREF border;
    COLORREF divider;
    COLORREF accent;
    COLORREF accentHover;
    COLORREF textPrimary;
    COLORREF textSecondary;
    COLORREF textOnAccent;
    COLORREF textMuted;
    COLORREF editBg;
    COLORREF editText;
    COLORREF pinInactive;
    COLORREF dangerBg;
    COLORREF dangerHover;
    COLORREF dangerText;
    COLORREF warningText;
    COLORREF scrollbarTrack;
    COLORREF scrollbarThumb;
};

ThemeColors GetThemeColors(const std::wstring& themeName);

inline int ScalePx(int logicalPx, UINT dpi) {
    return MulDiv(logicalPx, (int)dpi, 96);
}

HFONT CreateAppFont(int pointSize, int weight, UINT dpi, const wchar_t* face = L"Segoe UI");
void ClampRectToMonitorWorkArea(int& x, int& y, int w, int h, HWND hwndRef);
void ApplyDarkTitleBar(HWND hwnd, bool dark);

void FillRoundRect(HDC hdc, const RECT& rc, int radius, COLORREF fillCol, COLORREF borderCol = 0, int borderWidth = 0);
void DrawWarningTriangleIcon(HDC hdc, int x, int y, int size, UINT dpi);
void DrawPlusIcon(HDC hdc, const RECT& rc, COLORREF color, UINT dpi);
void DrawPinIcon(HDC hdc, const RECT& rc, bool pinned, COLORREF color, UINT dpi);
void DrawGearIcon(HDC hdc, const RECT& rc, COLORREF color, UINT dpi);
void DrawSearchIcon(HDC hdc, int cx, int cy, COLORREF color, UINT dpi);
void DrawClearIcon(HDC hdc, const RECT& rc, COLORREF color, UINT dpi);
void DrawSidebarLaunchIcon(HDC hdc, const RECT& rc, COLORREF color, UINT dpi);
void DrawSidebarClipboardIcon(HDC hdc, const RECT& rc, COLORREF color, UINT dpi);
