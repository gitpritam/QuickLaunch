#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include "LauncherItem.h"
#include "LauncherRenderer.h"
#include "SearchEngine.h"
#include "Theme.h"
#include "TemplateManager.h"

class LauncherWindow {
public:
    LauncherWindow();
    ~LauncherWindow();

    bool Create(HINSTANCE hInstance);
    void Show();
    void Hide();
    void Toggle();
    bool IsVisible() const { return m_visible; }
    HWND GetHWND() const { return m_hwnd; }

    void SetItems(const std::vector<LauncherItem>& items);
    void ReloadItems();
    void OnClipboardUpdate();
    void OpenQuickLaunchTab();
    void OpenClipboardTab();
    void ToggleShowPath();
    void ShowSettingsDialog();
    void ShowBackupDialog();

    static void InstallMouseHook(LauncherWindow* pWindow);
    static void UninstallMouseHook();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
    static LRESULT CALLBACK MouseHookProc(int nCode, WPARAM wParam, LPARAM lParam);

    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void OnPaint(HWND hwnd);
    void OnSize(int w, int h);
    void UpdateLayout();
    void RecreateFonts();
    void RecreateEditBrush();
    void RefreshDpi();
    int Scale(int logicalPx) const { return ScalePx(logicalPx, m_dpi); }

    void FilterItems();
    void RebuildSearchIndex();
    bool ValidateItemPaths();
    void LaunchSelected();
    void LaunchItem(int filteredIndex);
    void OpenItemEditor(size_t actualIdx);
    void ScrollToSelection();
    void StartFade(bool fadeIn);
    void StopFade();
    void PositionNearTrayOrCursor();

    void PromptAddFile();
    void PromptAddFolder();
    bool ItemExistsInActiveProfile(const std::wstring& path) const;
    bool AddItemToActiveProfile(const std::wstring& path, const std::wstring& titleOverride = L"");
    void ShowItemContextMenu(int index, const POINT& pt);
    void ShowPlusMenu();

    void ShowProfileContextMenu(size_t index, const POINT& pt);
    void PromptRenameProfile(size_t index);
    void PromptCreateProfile();
    void DeleteProfile(size_t index);
    void ScrollToActiveProfileTab();

    int CurrentItemHeight() const {
        bool twoLine = (m_activeSidebarTab == SidebarTab::Clipboard) ? true : m_showPath;
        return LauncherRenderer::ItemHeight(m_dpi, twoLine);
    }
    int CurrentTotalCount() const {
        if (m_activeSidebarTab == SidebarTab::Clipboard) {
            return (int)m_clipboardFilteredIndices.size() + (m_clipboardHasMore ? 1 : 0);
        }
        return (int)m_filteredIndices.size();
    }

    HWND m_hwnd = nullptr;
    HWND m_hwndEdit = nullptr;
    HINSTANCE m_hInstance = nullptr;
    UINT m_dpi = 96;

    std::vector<LauncherItem> m_allItems;
    std::vector<size_t> m_filteredIndices;
    SearchEngine m_searchEngine;

    ClipboardManager m_clipboard;
    TemplateManager m_templates;
    std::vector<size_t> m_clipboardFilteredIndices;
    SidebarTab m_activeSidebarTab = SidebarTab::QuickLaunch;
    ClipboardSortMode m_clipboardSort = ClipboardSortMode::Newest;
    size_t m_clipboardLimit = 50;
    bool m_clipboardHasMore = false;

    std::vector<std::wstring> m_profiles;
    std::wstring m_activeProfile;
    int m_hoveredProfileIndex = -1;
    std::vector<ProfileTabRect> m_profileTabs;
    int m_profileScrollOffset = 0;

    int m_selectedIndex = 0;
    int m_hoveredIndex = -1;
    int m_scrollOffset = 0;
    int m_wheelRemainder = 0;
    int m_hWheelRemainder = 0;

    int m_x = CW_USEDEFAULT;
    int m_y = CW_USEDEFAULT;
    int m_width = 380;
    int m_height = 540;
    bool m_hasPosition = false;
    std::wstring m_theme = L"Dark";

    RECT m_rcSidebarLaunch = {};
    RECT m_rcSidebarClipboard = {};
    RECT m_rcClipNewest = {};
    RECT m_rcClipOldest = {};
    RECT m_rcClipMostUsed = {};
    RECT m_rcClipFilter = {};
    RECT m_rcClipCollection = {};
    RECT m_rcClipClear = {};
    bool m_hoveredSidebarLaunch = false;
    bool m_hoveredSidebarClipboard = false;

    RECT m_rcPinButton = {};
    RECT m_rcSettingsButton = {};
    RECT m_rcPlusButton = {};
    RECT m_rcClearButton = {};
    bool m_hoveredPinButton = false;
    bool m_hoveredSettingsButton = false;
    bool m_hoveredPlusButton = false;
    bool m_hoveredClearButton = false;
    bool m_windowPinned = false;
    bool m_showPath = true;
    bool m_searchFocused = false;
    bool m_hasSearchText = false;

    // P1: Clipboard Organization
    bool m_clipboardBulkMode = false;
    std::vector<size_t> m_clipboardBulkSelected;
    std::wstring m_clipboardCollectionFilter;
    bool m_clipboardFavoritesOnly = false;
    int m_clipboardTypeFilter = -1;
    std::vector<uint64_t> m_clipboardRevealedIds;
    void ShowClipboardContextMenu(int filteredIndex, const POINT& ptScreen);

    bool m_visible = false;
    bool m_animating = false;
    bool m_fadingIn = false;
    BYTE m_alpha = 0;
    int m_modalDepth = 0;

    struct ScopedModalGuard {
        LauncherWindow& win;
        explicit ScopedModalGuard(LauncherWindow& w) : win(w) {
            if (win.m_modalDepth++ == 0) {
                LauncherWindow::UninstallMouseHook();
            }
        }
        ~ScopedModalGuard() {
            if (--win.m_modalDepth == 0 && win.m_visible) {
                if (win.m_hwndEdit) SetFocus(win.m_hwndEdit);
                if (!win.m_windowPinned) {
                    LauncherWindow::InstallMouseHook(&win);
                }
            }
        }
    };

    HFONT m_hFontTitle = nullptr;
    HFONT m_hFontItemTitle = nullptr;
    HFONT m_hFontPath = nullptr;
    HFONT m_hFontSearch = nullptr;
    HFONT m_hFontBadge = nullptr;
    HBRUSH m_hEditBrush = nullptr;
    HICON m_hAppIcon = nullptr;

    static LauncherWindow* s_pInstance;
    static HHOOK s_hMouseHook;
};
