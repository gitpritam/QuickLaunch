#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include "LauncherItem.h"
#include "ClipboardManager.h"
#include "Theme.h"

enum class SidebarTab {
    QuickLaunch,
    Clipboard
};

struct ProfileTabRect {
    RECT rect;
    std::wstring name;
};

struct LauncherRenderState {
    int width = 420;
    int height = 560;
    UINT dpi = 96;
    ThemeColors colors = {};
    HICON hAppIcon = nullptr;

    HFONT hFontTitle = nullptr;
    HFONT hFontItemTitle = nullptr;
    HFONT hFontPath = nullptr;
    HFONT hFontBadge = nullptr;

    SidebarTab activeSidebarTab = SidebarTab::QuickLaunch;
    RECT rcSidebarLaunch = {};
    RECT rcSidebarClipboard = {};
    bool hoveredSidebarLaunch = false;
    bool hoveredSidebarClipboard = false;

    bool windowPinned = false;
    bool showPath = true;
    bool searchFocused = false;
    bool hasSearchText = false;

    bool hoveredPinButton = false;
    bool hoveredSettingsButton = false;
    bool hoveredPlusButton = false;
    bool hoveredClearButton = false;

    RECT rcPinButton = {};
    RECT rcSettingsButton = {};
    RECT rcPlusButton = {};
    RECT rcClearButton = {};

    // QuickLaunch data
    const std::vector<std::wstring>* profiles = nullptr;
    std::wstring activeProfile;
    int hoveredProfileIndex = -1;
    int profileScrollOffset = 0;
    std::vector<ProfileTabRect>* profileTabs = nullptr;

    std::vector<LauncherItem>* allItems = nullptr;
    const std::vector<size_t>* filteredIndices = nullptr;

    // Clipboard data
    const std::vector<ClipboardEntry>* clipboardEntries = nullptr;
    const std::vector<size_t>* clipboardFilteredIndices = nullptr;
    ClipboardSortMode clipboardSort = ClipboardSortMode::Newest;
    bool clipboardHasMore = false;
    bool clipboardBulkMode = false;
    const std::vector<size_t>* clipboardBulkSelected = nullptr;
    const std::vector<uint64_t>* clipboardRevealedIds = nullptr;
    int clipboardTypeFilter = -1;
    std::wstring clipboardCollectionFilter;
    RECT rcClipSortNewest = {};
    RECT rcClipSortOldest = {};
    RECT rcClipSortMostUsed = {};
    RECT rcClipFilter = {};
    RECT rcClipCollection = {};
    RECT rcClipClear = {};

    int selectedIndex = 0;
    int hoveredIndex = -1;
    int scrollOffset = 0;
};

class LauncherRenderer {
public:
    static int SidebarWidth(UINT dpi) { return ScalePx(48, dpi); }
    static int ContentLeft(UINT dpi) { return SidebarWidth(dpi); }
    static int HeaderHeight(UINT dpi) { return ScalePx(42, dpi); }
    static int TabsY(UINT dpi) { return ScalePx(48, dpi); }
    static int TabsHeight(UINT dpi) { return ScalePx(30, dpi); }
    static int SearchBoxY(UINT dpi) { return ScalePx(84, dpi); }
    static int SearchBoxHeight(UINT dpi) { return ScalePx(36, dpi); }
    static int ListY(UINT dpi) { return SearchBoxY(dpi) + SearchBoxHeight(dpi) + ScalePx(8, dpi); }
    static int ItemHeight(UINT dpi, bool showPath = true) { return ScalePx(showPath ? 50 : 38, dpi); }
    static int BottomPadding(UINT dpi) { return ScalePx(10, dpi); }

    static void ComputeLayoutRects(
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
    );

    static void ComputeProfileTabs(
        HWND hwnd,
        int width,
        UINT dpi,
        HFONT hFontPath,
        const std::vector<std::wstring>& profiles,
        int profileScrollOffset,
        std::vector<ProfileTabRect>& outTabs
    );

    static int ComputeTotalProfileTabsWidth(
        HWND hwnd,
        UINT dpi,
        HFONT hFontPath,
        const std::vector<std::wstring>& profiles
    );

    static void Render(HWND hwnd, HDC hdc, LauncherRenderState& state);

private:
    static void DrawLauncherItem(
        HDC hdc,
        const LauncherRenderState& state,
        int filteredPos,
        const RECT& rect,
        bool selected,
        bool hovered
    );

    static void DrawClipboardItem(
        HDC hdc,
        const LauncherRenderState& state,
        int filteredPos,
        const RECT& rect,
        bool selected,
        bool hovered
    );
};
