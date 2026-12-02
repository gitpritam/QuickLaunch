#include "Theme.h"
#include <gdiplus.h>
#include <algorithm>
#include <cmath>

namespace {

Gdiplus::Color ToGpColor(COLORREF c, BYTE alpha = 255) {
    return Gdiplus::Color(alpha, GetRValue(c), GetGValue(c), GetBValue(c));
}

void AddRoundRectPath(Gdiplus::GraphicsPath& path, Gdiplus::REAL x, Gdiplus::REAL y, Gdiplus::REAL w, Gdiplus::REAL h, Gdiplus::REAL r) {
    Gdiplus::REAL d = r * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    if (d <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

Gdiplus::REAL IconStrokeWidth(UINT dpi) {
    return std::max(1.4f, 1.55f * ((Gdiplus::REAL)dpi / 96.0f));
}

} // namespace

ThemeColors GetThemeColors(const std::wstring& themeName) {
    if (_wcsicmp(themeName.c_str(), L"Light") == 0) {
        return {
            true,
            RGB(245, 246, 250), // bg
            RGB(255, 255, 255), // headerBg
            RGB(236, 238, 245), // surface
            RGB(226, 229, 239), // surfaceHover
            RGB(238, 240, 255), // cardSelected
            RGB(99, 102, 241),  // cardSelectedBorder
            RGB(210, 214, 226), // border
            RGB(226, 229, 238), // divider
            RGB(79, 70, 229),   // accent
            RGB(67, 56, 202),   // accentHover
            RGB(22, 24, 34),    // textPrimary
            RGB(92, 98, 114),   // textSecondary
            RGB(255, 255, 255), // textOnAccent
            RGB(130, 136, 152), // textMuted
            RGB(255, 255, 255), // editBg
            RGB(22, 24, 34),    // editText
            RGB(100, 108, 126), // pinInactive
            RGB(220, 38, 38),   // dangerBg
            RGB(185, 28, 28),   // dangerHover
            RGB(255, 255, 255), // dangerText
            RGB(190, 24, 24),   // warningText
            RGB(230, 233, 242), // scrollbarTrack
            RGB(182, 188, 204)  // scrollbarThumb
        };
    }

    return {
        false,
        RGB(18, 19, 26),    // bg
        RGB(25, 27, 36),    // headerBg
        RGB(32, 35, 46),    // surface
        RGB(44, 48, 62),    // surfaceHover
        RGB(44, 48, 78),    // cardSelected
        RGB(122, 125, 255), // cardSelectedBorder
        RGB(54, 58, 74),    // border
        RGB(38, 41, 54),    // divider
        RGB(99, 102, 241),  // accent
        RGB(118, 121, 250), // accentHover
        RGB(244, 246, 250), // textPrimary
        RGB(162, 168, 186), // textSecondary
        RGB(255, 255, 255), // textOnAccent
        RGB(120, 126, 144), // textMuted
        RGB(30, 33, 44),    // editBg
        RGB(244, 246, 250), // editText
        RGB(152, 158, 178), // pinInactive
        RGB(220, 38, 38),   // dangerBg
        RGB(239, 68, 68),   // dangerHover
        RGB(255, 255, 255), // dangerText
        RGB(252, 165, 165), // warningText
        RGB(28, 30, 40),    // scrollbarTrack
        RGB(74, 79, 100)    // scrollbarThumb
    };
}

HFONT CreateAppFont(int pointSize, int weight, UINT dpi, const wchar_t* face) {
    int height = -MulDiv(pointSize, (int)dpi, 72);
    return CreateFontW(
        height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, face
    );
}

void ClampRectToMonitorWorkArea(int& x, int& y, int w, int h, HWND hwndRef) {
    HMONITOR hMon = MonitorFromWindow(hwndRef, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(MONITORINFO);
    if (GetMonitorInfoW(hMon, &mi)) {
        if (x + w > mi.rcWork.right) x = mi.rcWork.right - w;
        if (y + h > mi.rcWork.bottom) y = mi.rcWork.bottom - h;
        if (x < mi.rcWork.left) x = mi.rcWork.left;
        if (y < mi.rcWork.top) y = mi.rcWork.top;
    }
}

void ApplyDarkTitleBar(HWND hwnd, bool dark) {
    HMODULE hDwmapi = LoadLibraryW(L"dwmapi.dll");
    if (!hDwmapi) return;

    typedef HRESULT (WINAPI* PFN_DwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);
    FARPROC rawProc = GetProcAddress(hDwmapi, "DwmSetWindowAttribute");
    if (rawProc) {
        auto pDwmSet = reinterpret_cast<PFN_DwmSetWindowAttribute>(reinterpret_cast<void*>(rawProc));
        BOOL val = dark ? TRUE : FALSE;
        if (FAILED(pDwmSet(hwnd, 20, &val, sizeof(val)))) {
            pDwmSet(hwnd, 19, &val, sizeof(val));
        }
    }
    FreeLibrary(hDwmapi);
}

void FillRoundRect(HDC hdc, const RECT& rc, int radius, COLORREF fillCol, COLORREF borderCol, int borderWidth) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

    Gdiplus::REAL inset = (borderWidth > 0) ? (borderWidth * 0.5f) : 0.0f;
    Gdiplus::REAL x = (Gdiplus::REAL)rc.left + inset;
    Gdiplus::REAL y = (Gdiplus::REAL)rc.top + inset;
    Gdiplus::REAL w = (Gdiplus::REAL)(rc.right - rc.left) - borderWidth;
    Gdiplus::REAL h = (Gdiplus::REAL)(rc.bottom - rc.top) - borderWidth;
    if (w <= 0 || h <= 0) return;

    Gdiplus::GraphicsPath path;
    AddRoundRectPath(path, x, y, w, h, (Gdiplus::REAL)radius * 0.5f);

    Gdiplus::SolidBrush brush(ToGpColor(fillCol));
    g.FillPath(&brush, &path);

    if (borderWidth > 0) {
        Gdiplus::Pen pen(ToGpColor(borderCol), (Gdiplus::REAL)borderWidth);
        g.DrawPath(&pen, &path);
    }
}

void DrawWarningTriangleIcon(HDC hdc, int x, int y, int size, UINT dpi) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

    Gdiplus::REAL s = (Gdiplus::REAL)size;
    Gdiplus::REAL pad = std::max(1.2f, (Gdiplus::REAL)ScalePx(1, dpi));
    Gdiplus::PointF pts[3] = {
        { x + s * 0.5f, y + pad },
        { x + s - pad,  y + s - pad },
        { x + pad,      y + s - pad }
    };

    Gdiplus::SolidBrush triBrush(Gdiplus::Color(42, 245, 158, 11));
    Gdiplus::Pen triPen(Gdiplus::Color(255, 245, 158, 11), IconStrokeWidth(dpi));
    triPen.SetLineJoin(Gdiplus::LineJoinRound);
    g.FillPolygon(&triBrush, pts, 3);
    g.DrawPolygon(&triPen, pts, 3);

    Gdiplus::REAL cx = x + s * 0.5f;
    Gdiplus::REAL strokeW = IconStrokeWidth(dpi);
    Gdiplus::Pen exclPen(Gdiplus::Color(255, 245, 158, 11), strokeW);
    exclPen.SetStartCap(Gdiplus::LineCapRound);
    exclPen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&exclPen, cx, y + s * 0.36f, cx, y + s * 0.60f);

    Gdiplus::SolidBrush dotBrush(Gdiplus::Color(255, 245, 158, 11));
    Gdiplus::REAL dotR = std::max(0.95f, strokeW * 0.55f);
    g.FillEllipse(&dotBrush, cx - dotR, y + s * 0.74f - dotR, dotR * 2.0f, dotR * 2.0f);
}

void DrawPlusIcon(HDC hdc, const RECT& rc, COLORREF color, UINT dpi) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

    Gdiplus::REAL cx = (rc.left + rc.right) * 0.5f;
    Gdiplus::REAL cy = (rc.top + rc.bottom) * 0.5f;
    Gdiplus::REAL arm = 5.5f * ((Gdiplus::REAL)dpi / 96.0f);
    Gdiplus::Pen pen(ToGpColor(color), IconStrokeWidth(dpi));
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);

    g.DrawLine(&pen, cx, cy - arm, cx, cy + arm);
    g.DrawLine(&pen, cx - arm, cy, cx + arm, cy);
}

void DrawPinIcon(HDC hdc, const RECT& rc, bool pinned, COLORREF color, UINT dpi) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

    Gdiplus::REAL cx = (rc.left + rc.right) * 0.5f;
    Gdiplus::REAL cy = (rc.top + rc.bottom) * 0.5f;
    Gdiplus::REAL scale = (Gdiplus::REAL)dpi / 96.0f;

    g.TranslateTransform(cx, cy);
    if (!pinned) {
        g.RotateTransform(38.0f);
    }

    // Sleek outline pushpin centered around (0, 0) in logical units [-6..+6]
    Gdiplus::PointF bodyPts[6] = {
        { -3.2f * scale, -5.2f * scale },
        {  3.2f * scale, -5.2f * scale },
        {  2.4f * scale, -1.2f * scale },
        {  4.4f * scale,  1.6f * scale },
        { -4.4f * scale,  1.6f * scale },
        { -2.4f * scale, -1.2f * scale }
    };

    Gdiplus::GraphicsPath bodyPath;
    bodyPath.AddPolygon(bodyPts, 6);

    if (pinned) {
        Gdiplus::SolidBrush fillBrush(ToGpColor(color, 55));
        g.FillPath(&fillBrush, &bodyPath);
    }

    Gdiplus::Pen pen(ToGpColor(color), IconStrokeWidth(dpi));
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);

    g.DrawPath(&pen, &bodyPath);
    g.DrawLine(&pen, 0.0f, 1.6f * scale, 0.0f, 6.2f * scale);
}

void DrawGearIcon(HDC hdc, const RECT& rc, COLORREF color, UINT dpi) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

    Gdiplus::REAL cx = (rc.left + rc.right) * 0.5f;
    Gdiplus::REAL cy = (rc.top + rc.bottom) * 0.5f;
    Gdiplus::REAL scale = (Gdiplus::REAL)dpi / 96.0f;

    // Continuous 6-tooth Fluent/Lucide-style cog silhouette
    const int teeth = 6;
    const int ptsPerTooth = 4;
    const int totalPts = teeth * ptsPerTooth;
    Gdiplus::PointF pts[totalPts];

    Gdiplus::REAL rOut = 7.2f * scale;
    Gdiplus::REAL rIn = 5.1f * scale;
    const double twoPi = 6.283185307179586;

    for (int i = 0; i < teeth; ++i) {
        double base = (i * twoPi) / teeth - 1.57079632679;
        double step = twoPi / teeth;
        double angles[4] = {
            base - step * 0.14,
            base + step * 0.14,
            base + step * 0.34,
            base + step * 0.66
        };
        Gdiplus::REAL radii[4] = { rOut, rOut, rIn, rIn };
        for (int j = 0; j < 4; ++j) {
            int idx = i * 4 + j;
            pts[idx].X = cx + (Gdiplus::REAL)(std::cos(angles[j]) * radii[j]);
            pts[idx].Y = cy + (Gdiplus::REAL)(std::sin(angles[j]) * radii[j]);
        }
    }

    Gdiplus::GraphicsPath gearPath;
    gearPath.AddPolygon(pts, totalPts);

    Gdiplus::Pen pen(ToGpColor(color), IconStrokeWidth(dpi));
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPath(&pen, &gearPath);

    Gdiplus::REAL rHole = 2.4f * scale;
    g.DrawEllipse(&pen, cx - rHole, cy - rHole, rHole * 2.0f, rHole * 2.0f);
}

void DrawSearchIcon(HDC hdc, int cx, int cy, COLORREF color, UINT dpi) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

    Gdiplus::REAL scale = (Gdiplus::REAL)dpi / 96.0f;
    Gdiplus::Pen pen(ToGpColor(color), IconStrokeWidth(dpi));
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);

    Gdiplus::REAL r = 5.0f * scale;
    Gdiplus::REAL fcx = (Gdiplus::REAL)cx - 1.2f * scale;
    Gdiplus::REAL fcy = (Gdiplus::REAL)cy - 1.2f * scale;
    g.DrawEllipse(&pen, fcx - r, fcy - r, r * 2.0f, r * 2.0f);
    g.DrawLine(&pen, fcx + r * 0.71f, fcy + r * 0.71f, fcx + r * 1.48f, fcy + r * 1.48f);
}

void DrawClearIcon(HDC hdc, const RECT& rc, COLORREF color, UINT dpi) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

    Gdiplus::REAL cx = (rc.left + rc.right) * 0.5f;
    Gdiplus::REAL cy = (rc.top + rc.bottom) * 0.5f;
    Gdiplus::REAL d = 3.8f * ((Gdiplus::REAL)dpi / 96.0f);
    Gdiplus::Pen pen(ToGpColor(color), IconStrokeWidth(dpi));
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);

    g.DrawLine(&pen, cx - d, cy - d, cx + d, cy + d);
    g.DrawLine(&pen, cx + d, cy - d, cx - d, cy + d);
}

void DrawSidebarLaunchIcon(HDC hdc, const RECT& rc, COLORREF color, UINT dpi) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

    Gdiplus::REAL cx = (rc.left + rc.right) * 0.5f;
    Gdiplus::REAL cy = (rc.top + rc.bottom) * 0.5f;
    Gdiplus::REAL s = (Gdiplus::REAL)dpi / 96.0f;

    Gdiplus::PointF pts[6] = {
        { cx + 1.0f * s, cy - 8.0f * s },
        { cx - 6.0f * s, cy + 1.0f * s },
        { cx - 0.5f * s, cy + 1.0f * s },
        { cx - 1.5f * s, cy + 8.0f * s },
        { cx + 6.0f * s, cy - 1.0f * s },
        { cx + 0.5f * s, cy - 1.0f * s }
    };
    Gdiplus::Pen pen(ToGpColor(color), IconStrokeWidth(dpi));
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPolygon(&pen, pts, 6);
}

void DrawSidebarClipboardIcon(HDC hdc, const RECT& rc, COLORREF color, UINT dpi) {
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

    Gdiplus::REAL cx = (rc.left + rc.right) * 0.5f;
    Gdiplus::REAL cy = (rc.top + rc.bottom) * 0.5f;
    Gdiplus::REAL s = (Gdiplus::REAL)dpi / 96.0f;

    Gdiplus::Pen pen(ToGpColor(color), IconStrokeWidth(dpi));
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    // Outer clipboard board
    Gdiplus::GraphicsPath board;
    AddRoundRectPath(board, cx - 6.0f * s, cy - 5.5f * s, 12.0f * s, 13.5f * s, 2.0f * s);
    g.DrawPath(&pen, &board);

    // Top clip
    Gdiplus::GraphicsPath clip;
    AddRoundRectPath(clip, cx - 3.0f * s, cy - 7.5f * s, 6.0f * s, 3.2f * s, 1.0f * s);
    g.DrawPath(&pen, &clip);
}
