#include "LauncherRenderer.h"
#include "Config.h"
#include "ClipboardDetector.h"
#include <shellapi.h>
#include <algorithm>
#include <unordered_map>
#include <gdiplus.h>

void LauncherRenderer::ComputeLayoutRects(
    int width,
    UINT dpi,
    RECT& rcSidebarLaunch,
    RECT& rcSidebarClipboard,
    RECT& rcPin,
    RECT& rcSettings,
    RECT& rcPlus,
    RECT& rcClear,
    RECT& rcClipNewest,
    RECT& rcClipOldest,
    RECT& rcClipMostUsed,
    RECT& rcClipFilter,
    RECT& rcClipCollection,
    RECT& rcClipClear
) {
    int sbW = SidebarWidth(dpi);
    int sbBtn = ScalePx(34, dpi);
    int sbLeft = (sbW - sbBtn) / 2;
    int sbTop1 = HeaderHeight(dpi) + ScalePx(12, dpi);
    rcSidebarLaunch = { sbLeft, sbTop1, sbLeft + sbBtn, sbTop1 + sbBtn };
    rcSidebarClipboard = { sbLeft, sbTop1 + sbBtn + ScalePx(8, dpi), sbLeft + sbBtn, sbTop1 + 2 * sbBtn + ScalePx(8, dpi) };

    int btnSize = ScalePx(26, dpi);
    int top = (HeaderHeight(dpi) - btnSize) / 2;
    int rightPad = ScalePx(12, dpi);
    int gap = ScalePx(6, dpi);

    rcPlus = { width - rightPad - btnSize, top, width - rightPad, top + btnSize };
    rcSettings = { rcPlus.left - gap - btnSize, top, rcPlus.left - gap, top + btnSize };
    rcPin = { rcSettings.left - gap - btnSize, top, rcSettings.left - gap, top + btnSize };

    int clearSize = ScalePx(20, dpi);
    int sbY = SearchBoxY(dpi);
    int sbH = SearchBoxHeight(dpi);
    int clearTop = sbY + (sbH - clearSize) / 2;
    int clearRight = width - ScalePx(18, dpi);
    rcClear = { clearRight - clearSize, clearTop, clearRight, clearTop + clearSize };

    int cLeft = ContentLeft(dpi) + ScalePx(12, dpi);
    int tabH = ScalePx(24, dpi);
    int tabTop = TabsY(dpi) + (TabsHeight(dpi) - tabH) / 2;
    int tabGap = ScalePx(6, dpi);
    rcClipNewest = { cLeft, tabTop, cLeft + ScalePx(48, dpi), tabTop + tabH };
    rcClipOldest = { rcClipNewest.right + tabGap, tabTop, rcClipNewest.right + tabGap + ScalePx(46, dpi), tabTop + tabH };
    rcClipMostUsed = { rcClipOldest.right + tabGap, tabTop, rcClipOldest.right + tabGap + ScalePx(62, dpi), tabTop + tabH };
    rcClipFilter = { rcClipMostUsed.right + tabGap, tabTop, rcClipMostUsed.right + tabGap + ScalePx(50, dpi), tabTop + tabH };
    rcClipCollection = { rcClipFilter.right + tabGap, tabTop, rcClipFilter.right + tabGap + ScalePx(50, dpi), tabTop + tabH };
    rcClipClear = { width - ScalePx(12, dpi) - ScalePx(42, dpi), tabTop, width - ScalePx(12, dpi), tabTop + tabH };
}

void LauncherRenderer::ComputeProfileTabs(
    HWND hwnd,
    int width,
    UINT dpi,
    HFONT hFontPath,
    const std::vector<std::wstring>& profiles,
    int profileScrollOffset,
    std::vector<ProfileTabRect>& outTabs
) {
    (void)width;
    outTabs.clear();
    if (!hwnd || !hFontPath) return;

    HDC hdc = GetDC(hwnd);
    if (!hdc) return;

    HGDIOBJ oldFont = SelectObject(hdc, hFontPath);
    int currentX = ContentLeft(dpi) + ScalePx(12, dpi) - profileScrollOffset;
    int tabHeight = ScalePx(24, dpi);
    int tabTop = TabsY(dpi) + (TabsHeight(dpi) - tabHeight) / 2;

    for (const auto& name : profiles) {
        SIZE textSize = {};
        GetTextExtentPoint32W(hdc, name.c_str(), (int)name.length(), &textSize);
        int tabWidth = textSize.cx + ScalePx(20, dpi);
        RECT rcTab = { currentX, tabTop, currentX + tabWidth, tabTop + tabHeight };
        outTabs.push_back({ rcTab, name });
        currentX += tabWidth + ScalePx(6, dpi);
    }

    SelectObject(hdc, oldFont);
    ReleaseDC(hwnd, hdc);
}

int LauncherRenderer::ComputeTotalProfileTabsWidth(
    HWND hwnd,
    UINT dpi,
    HFONT hFontPath,
    const std::vector<std::wstring>& profiles
) {
    if (!hwnd || !hFontPath) return 0;
    HDC hdc = GetDC(hwnd);
    if (!hdc) return 0;

    HGDIOBJ oldFont = SelectObject(hdc, hFontPath);
    int totalWidth = 0;
    for (const auto& name : profiles) {
        SIZE textSize = {};
        GetTextExtentPoint32W(hdc, name.c_str(), (int)name.length(), &textSize);
        totalWidth += textSize.cx + ScalePx(20, dpi) + ScalePx(6, dpi);
    }
    SelectObject(hdc, oldFont);
    ReleaseDC(hwnd, hdc);
    return totalWidth;
}

void LauncherRenderer::DrawLauncherItem(
    HDC hdc,
    const LauncherRenderState& state,
    int filteredPos,
    const RECT& rect,
    bool selected,
    bool hovered
) {
    size_t actualIdx = (*state.filteredIndices)[filteredPos];
    LauncherItem& item = (*state.allItems)[actualIdx];
    const ThemeColors& colors = state.colors;
    UINT dpi = state.dpi;

    if (!item.pathMissing && !item.iconLoaded) {
        SHFILEINFOW sfi = {};
        UINT iconFlag = (dpi >= 120) ? SHGFI_LARGEICON : SHGFI_SMALLICON;
        DWORD_PTR res = SHGetFileInfoW(item.path.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | iconFlag);
        if (res && sfi.hIcon) {
            item.hIcon = sfi.hIcon;
        }
        item.iconLoaded = true;
    }

    RECT rcCard = rect;
    rcCard.left += ScalePx(2, dpi);
    rcCard.right -= ScalePx(2, dpi);
    rcCard.top += ScalePx(2, dpi);
    rcCard.bottom -= ScalePx(2, dpi);

    if (selected) {
        FillRoundRect(hdc, rcCard, ScalePx(12, dpi), colors.cardSelected, colors.cardSelectedBorder, 1);
        int barW = ScalePx(3, dpi);
        int barPadY = ScalePx(8, dpi);
        RECT rcBar = {
            rcCard.left + ScalePx(4, dpi),
            rcCard.top + barPadY,
            rcCard.left + ScalePx(4, dpi) + barW,
            rcCard.bottom - barPadY
        };
        FillRoundRect(hdc, rcBar, barW, item.pathMissing ? colors.dangerBg : colors.accent);
    } else if (hovered) {
        FillRoundRect(hdc, rcCard, ScalePx(12, dpi), colors.surfaceHover, colors.border, 1);
    }

    int wellSize = ScalePx(state.showPath ? 30 : 26, dpi);
    int wellX = rcCard.left + ScalePx(12, dpi);
    int wellY = rcCard.top + ((rcCard.bottom - rcCard.top) - wellSize) / 2;
    RECT rcWell = { wellX, wellY, wellX + wellSize, wellY + wellSize };
    COLORREF wellFill = item.pathMissing
        ? (colors.isLight ? RGB(254, 242, 242) : RGB(48, 28, 32))
        : (selected ? colors.surfaceHover : colors.surface);
    FillRoundRect(hdc, rcWell, ScalePx(10, dpi), wellFill);

    int iconSize = ScalePx(16, dpi);
    int iconX = wellX + (wellSize - iconSize) / 2;
    int iconY = wellY + (wellSize - iconSize) / 2;

    if (item.pathMissing) {
        DrawWarningTriangleIcon(hdc, iconX, iconY, iconSize, dpi);
    } else if (item.hIcon) {
        DrawIconEx(hdc, iconX, iconY, item.hIcon, iconSize, iconSize, 0, nullptr, DI_NORMAL);
    }

    SetBkMode(hdc, TRANSPARENT);
    int textLeft = wellX + wellSize + ScalePx(10, dpi);
    int titleRight = rcCard.right - ScalePx(10, dpi);

    if (item.pathMissing) {
        int badgeW = ScalePx(54, dpi);
        int badgeH = ScalePx(17, dpi);
        int badgeTop = state.showPath
            ? (rcCard.top + ScalePx(5, dpi))
            : (rcCard.top + ((rcCard.bottom - rcCard.top) - badgeH) / 2);
        RECT rcBadge = {
            rcCard.right - ScalePx(8, dpi) - badgeW,
            badgeTop,
            rcCard.right - ScalePx(8, dpi),
            badgeTop + badgeH
        };
        titleRight = rcBadge.left - ScalePx(6, dpi);

        FillRoundRect(hdc, rcBadge, ScalePx(8, dpi), colors.dangerBg);
        SelectObject(hdc, state.hFontBadge);
        SetTextColor(hdc, colors.dangerText);
        DrawTextW(hdc, L"Missing", 7, &rcBadge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } else if (item.pinned) {
        int pinW = ScalePx(16, dpi);
        int starH = ScalePx(18, dpi);
        int starTop = state.showPath
            ? (rcCard.top + ScalePx(5, dpi))
            : (rcCard.top + ((rcCard.bottom - rcCard.top) - starH) / 2);
        RECT rcStar = {
            rcCard.right - ScalePx(8, dpi) - pinW,
            starTop,
            rcCard.right - ScalePx(8, dpi),
            starTop + starH
        };
        titleRight = rcStar.left - ScalePx(4, dpi);
        SelectObject(hdc, state.hFontPath);
        SetTextColor(hdc, colors.accent);
        DrawTextW(hdc, L"\u2605", 1, &rcStar, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    if (state.showPath) {
        SelectObject(hdc, state.hFontItemTitle);
        SetTextColor(hdc, colors.textPrimary);
        RECT rcTitle = { textLeft, rcCard.top + ScalePx(4, dpi), titleRight, rcCard.top + ScalePx(24, dpi) };
        DrawTextW(hdc, item.title.c_str(), (int)item.title.length(), &rcTitle,
            DT_LEFT | DT_NOPREFIX | DT_SINGLELINE | DT_END_ELLIPSIS);

        SelectObject(hdc, state.hFontPath);
        std::wstring subtitle = item.pathMissing ? (L"Not found (click to edit/delete): " + item.path) : item.path;
        SetTextColor(hdc, item.pathMissing ? colors.warningText : colors.textSecondary);
        RECT rcPath = { textLeft, rcCard.top + ScalePx(24, dpi), rcCard.right - ScalePx(10, dpi), rcCard.bottom - ScalePx(4, dpi) };
        DrawTextW(hdc, subtitle.c_str(), (int)subtitle.length(), &rcPath,
            DT_LEFT | DT_NOPREFIX | DT_SINGLELINE | DT_END_ELLIPSIS);
    } else {
        SelectObject(hdc, state.hFontItemTitle);
        SetTextColor(hdc, item.pathMissing ? colors.warningText : colors.textPrimary);
        RECT rcTitle = { textLeft, rcCard.top, titleRight, rcCard.bottom };
        DrawTextW(hdc, item.title.c_str(), (int)item.title.length(), &rcTitle,
            DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
}

void LauncherRenderer::DrawClipboardItem(
    HDC hdc,
    const LauncherRenderState& state,
    int filteredPos,
    const RECT& rect,
    bool selected,
    bool hovered
) {
    const ThemeColors& colors = state.colors;
    UINT dpi = state.dpi;

    RECT rcCard = rect;
    rcCard.left += ScalePx(2, dpi);
    rcCard.right -= ScalePx(2, dpi);
    rcCard.top += ScalePx(2, dpi);
    rcCard.bottom -= ScalePx(2, dpi);

    // "Load more..." row
    if (state.clipboardHasMore && (size_t)filteredPos == state.clipboardFilteredIndices->size()) {
        FillRoundRect(hdc, rcCard, ScalePx(12, dpi), hovered ? colors.surfaceHover : colors.surface, colors.border, 1);
        SetBkMode(hdc, TRANSPARENT);
        SelectObject(hdc, state.hFontItemTitle);
        SetTextColor(hdc, colors.accent);
        DrawTextW(hdc, L"Load older clipboard entries...", -1, &rcCard, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        return;
    }

    size_t entryIdx = (*state.clipboardFilteredIndices)[filteredPos];
    const ClipboardEntry& entry = (*state.clipboardEntries)[entryIdx];

    if (selected) {
        FillRoundRect(hdc, rcCard, ScalePx(12, dpi), colors.cardSelected, colors.cardSelectedBorder, 1);
    } else if (hovered) {
        FillRoundRect(hdc, rcCard, ScalePx(12, dpi), colors.surfaceHover, colors.border, 1);
    }

    // Type badge pill on left
    int badgeW = ScalePx(36, dpi);
    int badgeH = ScalePx(24, dpi);
    int badgeX = rcCard.left + ScalePx(10, dpi);
    int badgeY = rcCard.top + ((rcCard.bottom - rcCard.top) - badgeH) / 2;
    RECT rcType = { badgeX, badgeY, badgeX + badgeW, badgeY + badgeH };

    const wchar_t* typeLbl = L"TXT";
    COLORREF typeCol = colors.accent;
    bool isSingleFolder = false;
    if (entry.type == ClipboardItemType::RichText) { typeLbl = L"RTF"; typeCol = RGB(139, 92, 246); }
    else if (entry.type == ClipboardItemType::Image) { typeLbl = L"IMG"; typeCol = RGB(16, 185, 129); }
    else if (entry.type == ClipboardItemType::File) {
        if (entry.filePaths.size() == 1) {
            DWORD attrs = GetFileAttributesW(entry.filePaths[0].c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
                isSingleFolder = true;
            }
        }
        typeLbl = isSingleFolder ? L"DIR" : L"FILE";
        typeCol = RGB(245, 158, 11);
    }

    FillRoundRect(hdc, rcType, ScalePx(8, dpi), typeCol);
    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, state.hFontBadge);
    SetTextColor(hdc, RGB(255, 255, 255));
    DrawTextW(hdc, typeLbl, -1, &rcType, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    int textLeft = badgeX + badgeW + ScalePx(10, dpi);
    int textRight = rcCard.right - ScalePx(10, dpi);

    SelectObject(hdc, state.hFontItemTitle);
    SetTextColor(hdc, colors.textPrimary);
    std::wstring displayTitle;
    if (state.clipboardBulkMode && state.clipboardBulkSelected) {
        bool isSel = std::find(state.clipboardBulkSelected->begin(), state.clipboardBulkSelected->end(), entryIdx) != state.clipboardBulkSelected->end();
        displayTitle += isSel ? L"[✓] " : L"[ ] ";
    }
    bool isRevealed = true;
    if (entry.isSensitive) {
        isRevealed = state.clipboardRevealedIds &&
            std::find(state.clipboardRevealedIds->begin(), state.clipboardRevealedIds->end(), entry.id) != state.clipboardRevealedIds->end();
    }
    if (entry.isSensitive && !isRevealed) {
        displayTitle += L"•••••••• (Sensitive)";
    } else {
        displayTitle += entry.customName.empty() ? entry.title : entry.customName;
    }

    int titleRight = textRight;
    std::wstring thumbPath;
    if (entry.type == ClipboardItemType::Image && !entry.imagePath.empty()) {
        thumbPath = entry.imagePath;
    } else if (entry.type == ClipboardItemType::File && entry.filePaths.size() == 1) {
        const std::wstring& fp = entry.filePaths[0];
        size_t dot = fp.find_last_of(L'.');
        if (dot != std::wstring::npos) {
            std::wstring ext = fp.substr(dot);
            if (_wcsicmp(ext.c_str(), L".png") == 0 || _wcsicmp(ext.c_str(), L".jpg") == 0 ||
                _wcsicmp(ext.c_str(), L".jpeg") == 0 || _wcsicmp(ext.c_str(), L".bmp") == 0 ||
                _wcsicmp(ext.c_str(), L".gif") == 0) {
                thumbPath = fp;
            }
        }
    }
    if (!thumbPath.empty()) {
        int thumbSize = (rcCard.bottom - rcCard.top) - ScalePx(8, dpi);
        RECT rcThumb = { titleRight - thumbSize, rcCard.top + ScalePx(4, dpi), titleRight, rcCard.bottom - ScalePx(4, dpi) };
        titleRight = rcThumb.left - ScalePx(6, dpi);

        static std::unordered_map<std::wstring, HBITMAP> s_thumbCache;
        auto it = s_thumbCache.find(thumbPath);
        if (it == s_thumbCache.end()) {
            HBITMAP hbm = nullptr;
            Gdiplus::Image src(thumbPath.c_str());
            if (src.GetLastStatus() == Gdiplus::Ok) {
                Gdiplus::Bitmap tiny(36, 36, PixelFormat32bppPARGB);
                Gdiplus::Graphics g(&tiny);
                g.SetInterpolationMode(Gdiplus::InterpolationModeLowQuality);
                g.DrawImage(&src, 0, 0, 36, 36);
                tiny.GetHBITMAP(Gdiplus::Color(0, 0, 0, 0), &hbm);
            }
            it = s_thumbCache.emplace(thumbPath, hbm).first;
        }
        if (it->second) {
            HDC memThumb = CreateCompatibleDC(hdc);
            HGDIOBJ oldBm = SelectObject(memThumb, it->second);
            SetStretchBltMode(hdc, COLORONCOLOR);
            StretchBlt(hdc, rcThumb.left, rcThumb.top, thumbSize, thumbSize, memThumb, 0, 0, 36, 36, SRCCOPY);
            SelectObject(memThumb, oldBm);
            DeleteDC(memThumb);
        }
    }

    int iconTop = rcCard.top + ScalePx(4, dpi);
    int iconH = ScalePx(18, dpi);
    int iconW = ScalePx(16, dpi);
    if (entry.favorite) {
        RECT rcFav = { titleRight - iconW, iconTop, titleRight, iconTop + iconH };
        titleRight = rcFav.left - ScalePx(2, dpi);
        SelectObject(hdc, state.hFontPath);
        SetTextColor(hdc, RGB(245, 158, 11));
        DrawTextW(hdc, L"\u2605", 1, &rcFav, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    if (entry.pinned) {
        RECT rcPin = { titleRight - iconW, iconTop, titleRight, iconTop + iconH };
        titleRight = rcPin.left - ScalePx(2, dpi);
        SelectObject(hdc, state.hFontPath);
        SetTextColor(hdc, colors.accent);
        DrawTextW(hdc, L"📌", -1, &rcPin, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    SelectObject(hdc, state.hFontItemTitle);
    SetTextColor(hdc, colors.textPrimary);
    RECT rcTitle = { textLeft, rcCard.top + ScalePx(4, dpi), titleRight, rcCard.top + ScalePx(24, dpi) };
    DrawTextW(hdc, displayTitle.c_str(), (int)displayTitle.length(), &rcTitle,
        DT_LEFT | DT_NOPREFIX | DT_SINGLELINE | DT_END_ELLIPSIS);

    std::wstring meta;
    if (entry.type == ClipboardItemType::Text || entry.type == ClipboardItemType::RichText) {
        SmartContentType st = ClipboardDetector::Detect(entry.textContent);
        if (st != SmartContentType::None) {
            meta += L"[";
            meta += ClipboardDetector::Label(st);
            meta += L"]";
        }
    }
    if (!entry.collection.empty()) {
        if (!meta.empty()) meta += L" ";
        meta += L"[" + entry.collection + L"]";
    }
    for (const auto& t : entry.tags) {
        if (!meta.empty()) meta += L" ";
        meta += L"#" + t;
    }
    if (!entry.sourceApp.empty()) {
        if (!meta.empty()) meta += L"  •  ";
        meta += entry.sourceApp;
    }
    if (entry.type == ClipboardItemType::Image) {
        if (!meta.empty()) meta += L"  •  ";
        meta += L"PNG  •  " + std::to_wstring(entry.imageWidth) + L"×" + std::to_wstring(entry.imageHeight);
        if (entry.byteSize > 0) {
            if (entry.byteSize >= 1024 * 1024) {
                meta += L"  •  " + std::to_wstring(entry.byteSize / (1024 * 1024)) + L" MB";
            } else {
                meta += L"  •  " + std::to_wstring(std::max<size_t>(1, entry.byteSize / 1024)) + L" KB";
            }
        }
    } else if (entry.type == ClipboardItemType::File) {
        if (!meta.empty()) meta += L"  •  ";
        if (isSingleFolder) {
            meta += L"Folder";
        } else {
            meta += std::to_wstring(entry.filePaths.size()) + (entry.filePaths.size() == 1 ? L" file" : L" files");
        }
    }
    if (entry.useCount > 1) {
        if (!meta.empty()) meta += L"  •  ";
        meta += L"Copied " + std::to_wstring(entry.useCount) + L"x";
    }
    if (meta.empty()) meta = L"Click to copy";

    SelectObject(hdc, state.hFontPath);
    SetTextColor(hdc, colors.textSecondary);
    RECT rcMeta = { textLeft, rcCard.top + ScalePx(24, dpi), textRight, rcCard.bottom - ScalePx(4, dpi) };
    DrawTextW(hdc, meta.c_str(), (int)meta.length(), &rcMeta,
        DT_LEFT | DT_NOPREFIX | DT_SINGLELINE | DT_END_ELLIPSIS);
}

void LauncherRenderer::Render(HWND hwnd, HDC hdc, LauncherRenderState& state) {
    const ThemeColors& colors = state.colors;
    UINT dpi = state.dpi;
    int w = state.width;
    int h = state.height;
    int sbW = SidebarWidth(dpi);
    int cLeft = ContentLeft(dpi);

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBM = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBM = SelectObject(memDC, memBM);
    HGDIOBJ oldFont = SelectObject(memDC, state.hFontTitle);

    // Base background
    HBRUSH bgBrush = CreateSolidBrush(colors.bg);
    RECT rcClient = { 0, 0, w, h };
    FillRect(memDC, &rcClient, bgBrush);
    DeleteObject(bgBrush);

    // Sidebar background
    HBRUSH sbBrush = CreateSolidBrush(colors.headerBg);
    RECT rcSidebar = { 0, 0, sbW, h };
    FillRect(memDC, &rcSidebar, sbBrush);
    DeleteObject(sbBrush);

    // Header band
    HBRUSH headerBrush = CreateSolidBrush(colors.headerBg);
    RECT rcHeader = { sbW, 0, w, HeaderHeight(dpi) };
    FillRect(memDC, &rcHeader, headerBrush);
    DeleteObject(headerBrush);

    // Dividers (header bottom + sidebar right)
    HPEN divPen = CreatePen(PS_SOLID, 1, colors.divider);
    HGDIOBJ oldDivPen = SelectObject(memDC, divPen);
    MoveToEx(memDC, sbW, HeaderHeight(dpi), nullptr);
    LineTo(memDC, w, HeaderHeight(dpi));
    MoveToEx(memDC, sbW, 0, nullptr);
    LineTo(memDC, sbW, h);
    SelectObject(memDC, oldDivPen);
    DeleteObject(divPen);

    // Sidebar icons
    auto drawSidebarBtn = [&](const RECT& rc, bool active, bool hovered) {
        if (active) {
            FillRoundRect(memDC, rc, ScalePx(12, dpi), colors.cardSelected, colors.cardSelectedBorder, 1);
        } else if (hovered) {
            FillRoundRect(memDC, rc, ScalePx(12, dpi), colors.surfaceHover);
        }
    };
    drawSidebarBtn(state.rcSidebarLaunch, state.activeSidebarTab == SidebarTab::QuickLaunch, state.hoveredSidebarLaunch);
    DrawSidebarLaunchIcon(memDC, state.rcSidebarLaunch,
        (state.activeSidebarTab == SidebarTab::QuickLaunch) ? colors.accent : (state.hoveredSidebarLaunch ? colors.textPrimary : colors.pinInactive), dpi);

    drawSidebarBtn(state.rcSidebarClipboard, state.activeSidebarTab == SidebarTab::Clipboard, state.hoveredSidebarClipboard);
    DrawSidebarClipboardIcon(memDC, state.rcSidebarClipboard,
        (state.activeSidebarTab == SidebarTab::Clipboard) ? colors.accent : (state.hoveredSidebarClipboard ? colors.textPrimary : colors.pinInactive), dpi);

    // App icon + title
    int badgeSize = ScalePx(20, dpi);
    int badgeY = (HeaderHeight(dpi) - badgeSize) / 2;
    if (state.hAppIcon) {
        DrawIconEx(memDC, cLeft + ScalePx(12, dpi), badgeY, state.hAppIcon, badgeSize, badgeSize, 0, nullptr, DI_NORMAL);
    }

    SetBkMode(memDC, TRANSPARENT);
    SelectObject(memDC, state.hFontTitle);
    SetTextColor(memDC, colors.textPrimary);
    const wchar_t* hdrTitle = (state.activeSidebarTab == SidebarTab::QuickLaunch) ? L"Quick Launcher" : L"Clipboard History";
    RECT rcAppTitle = { cLeft + ScalePx(38, dpi), 0, state.rcPinButton.left - ScalePx(8, dpi), HeaderHeight(dpi) };
    DrawTextW(memDC, hdrTitle, -1, &rcAppTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Header buttons
    auto drawHeaderBtnBg = [&](const RECT& rc, bool hovered, bool active) {
        if (hovered || active) {
            COLORREF fill = active ? colors.cardSelected : colors.surfaceHover;
            FillRoundRect(memDC, rc, ScalePx(14, dpi), fill);
        }
    };

    drawHeaderBtnBg(state.rcPinButton, state.hoveredPinButton, state.windowPinned);
    DrawPinIcon(memDC, state.rcPinButton, state.windowPinned,
        state.windowPinned ? colors.accent : (state.hoveredPinButton ? colors.textPrimary : colors.pinInactive), dpi);

    drawHeaderBtnBg(state.rcSettingsButton, state.hoveredSettingsButton, false);
    DrawGearIcon(memDC, state.rcSettingsButton,
        state.hoveredSettingsButton ? colors.textPrimary : colors.pinInactive, dpi);

    drawHeaderBtnBg(state.rcPlusButton, state.hoveredPlusButton, false);
    DrawPlusIcon(memDC, state.rcPlusButton,
        state.hoveredPlusButton ? colors.textPrimary : colors.pinInactive, dpi);

    // Tabs row: Profile Tabs OR Clipboard Sort/Clear
    if (state.activeSidebarTab == SidebarTab::QuickLaunch) {
        if (state.profiles && state.profileTabs) {
            ComputeProfileTabs(hwnd, w, dpi, state.hFontPath, *state.profiles, state.profileScrollOffset, *state.profileTabs);

            HRGN hTabsClipRgn = CreateRectRgn(cLeft + ScalePx(12, dpi), TabsY(dpi), w - ScalePx(12, dpi), TabsY(dpi) + TabsHeight(dpi));
            SelectClipRgn(memDC, hTabsClipRgn);
            SelectObject(memDC, state.hFontPath);

            for (size_t i = 0; i < state.profileTabs->size(); ++i) {
                const auto& tab = (*state.profileTabs)[i];
                bool isActive = (_wcsicmp(tab.name.c_str(), state.activeProfile.c_str()) == 0);
                bool isHovered = ((int)i == state.hoveredProfileIndex);

                COLORREF bgCol = isActive ? colors.accent : (isHovered ? colors.surfaceHover : colors.surface);
                COLORREF bdrCol = isActive ? colors.accent : colors.border;
                COLORREF fgCol = isActive ? colors.textOnAccent : (isHovered ? colors.textPrimary : colors.textSecondary);

                FillRoundRect(memDC, tab.rect, ScalePx(8, dpi), bgCol, bdrCol, isActive ? 0 : 1);
                SetTextColor(memDC, fgCol);
                RECT rcText = tab.rect;
                DrawTextW(memDC, tab.name.c_str(), (int)tab.name.length(), &rcText,
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }

            SelectClipRgn(memDC, nullptr);
            DeleteObject(hTabsClipRgn);
        }
    } else {
        SelectObject(memDC, state.hFontPath);
        auto drawSortPill = [&](const RECT& rc, const wchar_t* lbl, bool active) {
            FillRoundRect(memDC, rc, ScalePx(8, dpi), active ? colors.accent : colors.surface,
                active ? colors.accent : colors.border, active ? 0 : 1);
            SetTextColor(memDC, active ? colors.textOnAccent : colors.textSecondary);
            RECT r = rc;
            DrawTextW(memDC, lbl, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        };
        drawSortPill(state.rcClipSortNewest, L"Newest", state.clipboardSort == ClipboardSortMode::Newest);
        drawSortPill(state.rcClipSortOldest, L"Oldest", state.clipboardSort == ClipboardSortMode::Oldest);
        drawSortPill(state.rcClipSortMostUsed, L"Most Used", state.clipboardSort == ClipboardSortMode::MostUsed);

        const wchar_t* filterLbl = L"All ▼";
        if (state.clipboardTypeFilter == 0) filterLbl = L"Text ▼";
        else if (state.clipboardTypeFilter == 2) filterLbl = L"Img ▼";
        else if (state.clipboardTypeFilter == 3) filterLbl = L"File ▼";
        drawSortPill(state.rcClipFilter, filterLbl, state.clipboardTypeFilter != -1);

        std::wstring colLbl = state.clipboardCollectionFilter.empty() ? L"Col ▼" : (state.clipboardCollectionFilter.substr(0, 5) + L" ▼");
        drawSortPill(state.rcClipCollection, colLbl.c_str(), !state.clipboardCollectionFilter.empty());

        FillRoundRect(memDC, state.rcClipClear, ScalePx(8, dpi), colors.surface, colors.border, 1);
        SetTextColor(memDC, colors.warningText);
        RECT rcClr = state.rcClipClear;
        DrawTextW(memDC, L"Clear", -1, &rcClr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    // Search Box container
    RECT rcSearchBox = { cLeft + ScalePx(12, dpi), SearchBoxY(dpi), w - ScalePx(12, dpi), SearchBoxY(dpi) + SearchBoxHeight(dpi) };
    FillRoundRect(memDC, rcSearchBox, ScalePx(10, dpi), colors.editBg,
        state.searchFocused ? colors.accent : colors.border, 1);

    DrawSearchIcon(memDC, cLeft + ScalePx(28, dpi), SearchBoxY(dpi) + SearchBoxHeight(dpi) / 2,
        state.searchFocused ? colors.accent : colors.textMuted, dpi);

    if (state.hasSearchText) {
        if (state.hoveredClearButton) {
            FillRoundRect(memDC, state.rcClearButton, ScalePx(11, dpi), colors.surfaceHover);
        }
        DrawClearIcon(memDC, state.rcClearButton,
            state.hoveredClearButton ? colors.textPrimary : colors.textMuted, dpi);
    }

    // Items list
    int listY = ListY(dpi);
    bool compact = (state.activeSidebarTab == SidebarTab::QuickLaunch) ? state.showPath : true;
    int itemH = ItemHeight(dpi, compact);
    int bottomPad = BottomPadding(dpi);
    int listHeight = std::max(0, h - listY - bottomPad);

    int totalCount = 0;
    if (state.activeSidebarTab == SidebarTab::QuickLaunch) {
        totalCount = state.filteredIndices ? (int)state.filteredIndices->size() : 0;
    } else {
        totalCount = state.clipboardFilteredIndices ? (int)state.clipboardFilteredIndices->size() : 0;
        if (state.clipboardHasMore) totalCount += 1;
    }

    bool showScrollbar = (totalCount * itemH > listHeight);
    int listRight = showScrollbar ? (w - ScalePx(16, dpi)) : (w - ScalePx(10, dpi));

    HRGN hClipRgn = CreateRectRgn(cLeft + ScalePx(10, dpi), listY, listRight, h - bottomPad);
    SelectClipRgn(memDC, hClipRgn);

    if (totalCount > 0) {
        int maxIdx = totalCount - 1;
        int firstVisibleIdx = std::clamp(state.scrollOffset / itemH, 0, maxIdx);
        int lastVisibleIdx = std::clamp((state.scrollOffset + listHeight) / itemH + 1, 0, maxIdx);

        for (int i = firstVisibleIdx; i <= lastVisibleIdx; ++i) {
            RECT rcItem = {
                cLeft + ScalePx(10, dpi),
                listY + i * itemH - state.scrollOffset,
                listRight,
                listY + (i + 1) * itemH - state.scrollOffset
            };
            if (state.activeSidebarTab == SidebarTab::QuickLaunch) {
                DrawLauncherItem(memDC, state, i, rcItem, i == state.selectedIndex, i == state.hoveredIndex);
            } else {
                DrawClipboardItem(memDC, state, i, rcItem, i == state.selectedIndex, i == state.hoveredIndex);
            }
        }
    } else {
        SelectObject(memDC, state.hFontItemTitle);
        SetTextColor(memDC, colors.textMuted);
        RECT rcEmpty = { cLeft + ScalePx(20, dpi), listY + ScalePx(28, dpi), w - ScalePx(20, dpi), listY + ScalePx(150, dpi) };
        const wchar_t* emptyMsg = (state.activeSidebarTab == SidebarTab::QuickLaunch)
            ? L"No matching items found.\n\nDrag & drop files or folders here\nor click + to add shortcuts."
            : L"Clipboard history is empty.\n\nCopy text, images, or files anywhere\nand they will appear here automatically.";
        DrawTextW(memDC, emptyMsg, -1, &rcEmpty, DT_CENTER | DT_WORDBREAK);
    }

    SelectClipRgn(memDC, nullptr);
    DeleteObject(hClipRgn);

    if (showScrollbar && listHeight > ScalePx(20, dpi)) {
        int totalH = totalCount * itemH;
        int trackX = w - ScalePx(10, dpi);
        int trackW = ScalePx(4, dpi);
        RECT rcTrack = { trackX, listY + ScalePx(2, dpi), trackX + trackW, h - bottomPad - ScalePx(2, dpi) };
        FillRoundRect(memDC, rcTrack, trackW, colors.scrollbarTrack);

        int trackH = rcTrack.bottom - rcTrack.top;
        int thumbH = std::max(ScalePx(24, dpi), MulDiv(trackH, listHeight, totalH));
        int maxScroll = std::max(1, totalH - listHeight);
        int thumbTop = rcTrack.top + MulDiv(trackH - thumbH, state.scrollOffset, maxScroll);
        RECT rcThumb = { trackX, thumbTop, trackX + trackW, thumbTop + thumbH };
        FillRoundRect(memDC, rcThumb, trackW, colors.scrollbarThumb);
    }

    // Outer border
    HPEN outerPen = CreatePen(PS_SOLID, 1, colors.border);
    HGDIOBJ oldOuterPen = SelectObject(memDC, outerPen);
    HGDIOBJ oldOuterBrush = SelectObject(memDC, GetStockObject(NULL_BRUSH));
    int r = ScalePx(16, dpi);
    RoundRect(memDC, 0, 0, w, h, r, r);
    SelectObject(memDC, oldOuterBrush);
    SelectObject(memDC, oldOuterPen);
    DeleteObject(outerPen);

    BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);

    SelectObject(memDC, oldFont);
    SelectObject(memDC, oldBM);
    DeleteObject(memBM);
    DeleteDC(memDC);
}
