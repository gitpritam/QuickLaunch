#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include "LauncherItem.h"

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
    void ShowSettingsDialog();

    // Mouse hook helper
    static void InstallMouseHook(LauncherWindow* pWindow);
    static void UninstallMouseHook();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
    static LRESULT CALLBACK MouseHookProc(int nCode, WPARAM wParam, LPARAM lParam);

    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void OnPaint(HWND hwnd);
    void OnSize(int w, int h);
    void FilterItems();
    void LaunchSelected();
    void ScrollToSelection();
    void UpdateScrollInfo();
    void DrawItem(HDC hdc, int index, const RECT& rect, bool selected, bool hovered);
    void StartFade(bool fadeIn);
    void StopFade();
    void PositionNearTrayOrCursor();
    void PromptAddFile();
    void PromptAddFolder();
    void ShowItemContextMenu(int index, const POINT& pt);
    void ShowPlusMenu();
    
    // Profile Management
    struct ProfileTabRect {
        RECT rect;
        std::wstring name;
    };
    void ShowProfileContextMenu(size_t index, const POINT& pt);
    void PromptRenameProfile(size_t index);
    void PromptCreateProfile();
    void DeleteProfile(size_t index);

    HWND m_hwnd = nullptr;
    HWND m_hwndEdit = nullptr;
    WNDPROC m_pOrigEditProc = nullptr;
    HINSTANCE m_hInstance = nullptr;

    std::vector<LauncherItem> m_allItems;
    std::vector<size_t> m_filteredIndices; // indices into m_allItems

    // Profile State
    std::vector<std::wstring> m_profiles;
    std::wstring m_activeProfile;
    int m_hoveredProfileIndex = -1;
    std::vector<ProfileTabRect> m_profileTabs;
    int m_profileScrollOffset = 0;
    void ScrollToActiveProfileTab();

    // UI State
    int m_selectedIndex = 0;
    int m_hoveredIndex = -1;
    int m_scrollOffset = 0; // vertical scroll offset in pixels
    int m_targetScrollOffset = 0; // smooth scroll target
    
    // Window position / size
    int m_x = CW_USEDEFAULT;
    int m_y = CW_USEDEFAULT;
    int m_width = 350;
    int m_height = 500;

    // Plus Button State
    RECT m_rcPlusButton = {};
    bool m_hoveredPlusButton = false;

    // Pin Button State
    RECT m_rcPinButton = {};
    bool m_hoveredPinButton = false;
    bool m_windowPinned = false;

    // Fading State
    bool m_visible = false;
    bool m_animating = false;
    bool m_fadingIn = false;
    BYTE m_alpha = 0;

    // Font handles
    HFONT m_hFontTitle = nullptr;
    HFONT m_hFontPath = nullptr;
    HFONT m_hFontSearch = nullptr;

    // Static pointer for mouse hook callback
    static LauncherWindow* s_pInstance;
    static HHOOK s_hMouseHook;
};
