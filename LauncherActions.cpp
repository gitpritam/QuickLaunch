#include "LauncherWindow.h"
#include "ClipboardDetector.h"
#include "ClipboardTransformer.h"
#include "Config.h"
#include "Dialogs.h"
#include "TrayIcon.h"
#include <shellapi.h>
#include <shlobj.h>
#include <cwctype>
#include <algorithm>

static std::wstring ExtractTitleFromPath(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos || pos + 1 >= path.length()) {
        return path;
    }
    std::wstring title = path.substr(pos + 1);
    return title.empty() ? path : title;
}

bool LauncherWindow::ValidateItemPaths() {
    bool anyChanged = false;
    for (auto& item : m_allItems) {
        bool missing = !Config::PathExists(item.path);
        if (missing != item.pathMissing) {
            item.pathMissing = missing;
            if (item.hIcon) {
                DestroyIcon(item.hIcon);
                item.hIcon = nullptr;
            }
            item.iconLoaded = false;
            anyChanged = true;
        }
    }
    return anyChanged;
}

void LauncherWindow::RebuildSearchIndex() {
    std::stable_sort(m_allItems.begin(), m_allItems.end(), [](const LauncherItem& a, const LauncherItem& b) {
        if (a.pinned != b.pinned) return a.pinned && !b.pinned;
        return a.launchCount > b.launchCount;
    });
    m_searchEngine.BuildIndex(m_allItems);
}

void LauncherWindow::SetItems(const std::vector<LauncherItem>& items) {
    for (auto& item : m_allItems) {
        if (item.hIcon) DestroyIcon(item.hIcon);
    }
    m_allItems = items;
    ValidateItemPaths();
    RebuildSearchIndex();
    FilterItems();
}

void LauncherWindow::ReloadItems() {
    SetItems(Config::LoadLauncherItems());
}

void LauncherWindow::OnClipboardUpdate() {
    if (m_clipboard.CaptureCurrentClipboard(m_hwnd)) {
        if (m_activeSidebarTab == SidebarTab::Clipboard) {
            FilterItems();
        }
    }
}

void LauncherWindow::OpenQuickLaunchTab() {
    if (m_visible && m_activeSidebarTab == SidebarTab::QuickLaunch) {
        Hide();
        return;
    }
    m_activeSidebarTab = SidebarTab::QuickLaunch;
    m_scrollOffset = 0;
    m_hoveredIndex = -1;
    FilterItems();
    if (!m_visible) Show();
}

void LauncherWindow::OpenClipboardTab() {
    if (m_visible && m_activeSidebarTab == SidebarTab::Clipboard) {
        Hide();
        return;
    }
    m_activeSidebarTab = SidebarTab::Clipboard;
    m_scrollOffset = 0;
    m_hoveredIndex = -1;
    FilterItems();
    if (!m_visible) Show();
}

void LauncherWindow::FilterItems() {
    ScrollToActiveProfileTab();

    std::wstring query;
    if (m_hwndEdit) {
        int len = GetWindowTextLengthW(m_hwndEdit);
        m_hasSearchText = (len > 0);
        if (len > 0) {
            query.resize(len);
            GetWindowTextW(m_hwndEdit, &query[0], len + 1);
        }
    }

    if (m_activeSidebarTab == SidebarTab::Clipboard) {
        m_clipboardFilteredIndices = m_clipboard.Query(
            query, m_clipboardSort, m_clipboardLimit + 1,
            m_clipboardCollectionFilter, m_clipboardFavoritesOnly, m_clipboardTypeFilter
        );
        m_clipboardHasMore = m_clipboardFilteredIndices.size() > m_clipboardLimit;
        if (m_clipboardHasMore) {
            m_clipboardFilteredIndices.resize(m_clipboardLimit);
        }
    } else {
        m_filteredIndices = m_searchEngine.Search(m_activeProfile, query);
    }

    m_selectedIndex = 0;
    m_hoveredIndex = -1;
    m_scrollOffset = 0;
    m_wheelRemainder = 0;

    LauncherRenderer::ComputeProfileTabs(
        m_hwnd, m_width, m_dpi, m_hFontPath, m_profiles, m_profileScrollOffset, m_profileTabs
    );
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

bool LauncherWindow::ItemExistsInActiveProfile(const std::wstring& path) const {
    for (const auto& item : m_allItems) {
        std::wstring itemProfile = item.profile.empty() ? L"Default" : item.profile;
        if (_wcsicmp(itemProfile.c_str(), m_activeProfile.c_str()) == 0 &&
            _wcsicmp(item.path.c_str(), path.c_str()) == 0) {
            return true;
        }
    }
    return false;
}

bool LauncherWindow::AddItemToActiveProfile(const std::wstring& path, const std::wstring& titleOverride) {
    if (path.empty() || ItemExistsInActiveProfile(path)) return false;

    LauncherItem item;
    item.title = titleOverride.empty() ? ExtractTitleFromPath(path) : titleOverride;
    item.path = path;
    item.profile = m_activeProfile;
    item.pathMissing = !Config::PathExists(path);
    m_allItems.push_back(item);
    return true;
}

void LauncherWindow::LaunchSelected() {
    LaunchItem(m_selectedIndex);
}

void LauncherWindow::OpenItemEditor(size_t actualIdx) {
    if (actualIdx >= m_allItems.size()) return;

    ScopedModalGuard modalGuard(*this);

    ItemDialogData dlgData;
    dlgData.title = m_allItems[actualIdx].title;
    dlgData.path = m_allItems[actualIdx].path;
    dlgData.isMissing = m_allItems[actualIdx].pathMissing;

    ItemDialogAction action = ItemEditorDialog::Show(m_hwnd, m_dpi, GetThemeColors(m_theme), dlgData);
    if (action == ItemDialogAction::Save) {
        LauncherItem& item = m_allItems[actualIdx];
        item.title = dlgData.title;
        item.path = dlgData.path;
        item.pathMissing = !Config::PathExists(item.path);
        if (item.hIcon) {
            DestroyIcon(item.hIcon);
            item.hIcon = nullptr;
        }
        item.iconLoaded = false;
        Config::SaveLauncherItems(m_allItems);
        RebuildSearchIndex();
        FilterItems();
    } else if (action == ItemDialogAction::Delete) {
        if (m_allItems[actualIdx].hIcon) {
            DestroyIcon(m_allItems[actualIdx].hIcon);
        }
        m_allItems.erase(m_allItems.begin() + actualIdx);
        Config::SaveLauncherItems(m_allItems);
        RebuildSearchIndex();
        FilterItems();
    }
}

void LauncherWindow::LaunchItem(int filteredIndex) {
    if (m_activeSidebarTab == SidebarTab::Clipboard) {
        if (filteredIndex < 0) return;
        if (m_clipboardHasMore && filteredIndex == (int)m_clipboardFilteredIndices.size()) {
            m_clipboardLimit += 50;
            FilterItems();
            return;
        }
        if ((size_t)filteredIndex < m_clipboardFilteredIndices.size()) {
            size_t actualIdx = m_clipboardFilteredIndices[filteredIndex];
            if (m_clipboardBulkMode) {
                auto it = std::find(m_clipboardBulkSelected.begin(), m_clipboardBulkSelected.end(), actualIdx);
                if (it != m_clipboardBulkSelected.end()) {
                    m_clipboardBulkSelected.erase(it);
                } else {
                    m_clipboardBulkSelected.push_back(actualIdx);
                }
                InvalidateRect(m_hwnd, nullptr, FALSE);
                return;
            }
            if (m_clipboard.RestoreToClipboard(m_hwnd, actualIdx)) {
                if (!m_windowPinned) {
                    Hide();
                    ShowWindow(m_hwnd, SW_HIDE);
                    Sleep(120);
                    INPUT inputs[4] = {};
                    inputs[0].type = INPUT_KEYBOARD; inputs[0].ki.wVk = VK_CONTROL;
                    inputs[1].type = INPUT_KEYBOARD; inputs[1].ki.wVk = 'V';
                    inputs[2].type = INPUT_KEYBOARD; inputs[2].ki.wVk = 'V'; inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
                    inputs[3].type = INPUT_KEYBOARD; inputs[3].ki.wVk = VK_CONTROL; inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
                    SendInput(4, inputs, sizeof(INPUT));
                } else {
                    FilterItems();
                }
            }
        }
        return;
    }

    if (filteredIndex < 0 || (size_t)filteredIndex >= m_filteredIndices.size()) return;

    if (ValidateItemPaths()) {
        InvalidateRect(m_hwnd, nullptr, FALSE);
        UpdateWindow(m_hwnd);
    }

    size_t actualIdx = m_filteredIndices[filteredIndex];
    std::wstring path = m_allItems[actualIdx].path;

    if (m_allItems[actualIdx].pathMissing || !Config::PathExists(path)) {
        m_allItems[actualIdx].pathMissing = true;
        InvalidateRect(m_hwnd, nullptr, FALSE);
        OpenItemEditor(actualIdx);
        return;
    }

    HINSTANCE res = ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if ((INT_PTR)res <= 32) {
        ScopedModalGuard modalGuard(*this);
        std::wstring msg = L"Could not open " + path + L". (Error: " + std::to_wstring((INT_PTR)res) + L")";
        MessageBoxW(m_hwnd, msg.c_str(), L"Launcher Error", MB_ICONERROR | MB_OK);
    } else {
        m_allItems[actualIdx].launchCount++;
        Config::SaveLauncherItems(m_allItems);
        RebuildSearchIndex();
        if (!m_windowPinned) {
            Hide();
        } else {
            FilterItems();
        }
    }
}

void LauncherWindow::ShowPlusMenu() {
    ScopedModalGuard modalGuard(*this);
    HMENU hMenu = CreatePopupMenu();
    if (hMenu) {
        if (m_activeSidebarTab == SidebarTab::QuickLaunch) {
            InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 3001, L"Add File...");
            InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 3002, L"Add Folder...");
            InsertMenuW(hMenu, -1, MF_SEPARATOR, 0, nullptr);
            InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 3004, L"Add New Profile...");
            InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 3005, L"Import / Export...");
            InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 3003, L"Settings...");
        } else {
            InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING | (m_clipboard.IsPrivateMode() ? MF_CHECKED : 0), 3010, L"Private Mode (Pause)");
            InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING | (m_clipboardBulkMode ? MF_CHECKED : 0), 3011, L"Bulk Select Mode");
            InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 3012, L"Clear History");
            InsertMenuW(hMenu, -1, MF_SEPARATOR, 0, nullptr);
            InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 3005, L"Import / Export...");
            InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 3003, L"Settings...");
        }

        POINT pt = { m_rcPlusButton.left, m_rcPlusButton.bottom };
        ClientToScreen(m_hwnd, &pt);

        SetForegroundWindow(m_hwnd);
        int selection = TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD, pt.x, pt.y, 0, m_hwnd, nullptr);
        DestroyMenu(hMenu);

        if (selection == 3001) PromptAddFile();
        else if (selection == 3002) PromptAddFolder();
        else if (selection == 3003) ShowSettingsDialog();
        else if (selection == 3004) PromptCreateProfile();
        else if (selection == 3005) ShowBackupDialog();
        else if (selection == 3010) {
            m_clipboard.SetPrivateMode(!m_clipboard.IsPrivateMode());
        } else if (selection == 3011) {
            m_clipboardBulkMode = !m_clipboardBulkMode;
            m_clipboardBulkSelected.clear();
            InvalidateRect(m_hwnd, nullptr, FALSE);
        } else if (selection == 3012) {
            m_clipboard.ClearHistoryKeepPinnedAndFavorites();
            FilterItems();
        }
    }
}

void LauncherWindow::PromptAddFile() {
    ScopedModalGuard modalGuard(*this);
    std::vector<wchar_t> szFile(32768, 0);
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hwnd;
    ofn.lpstrFile = szFile.data();
    ofn.nMaxFile = (DWORD)szFile.size();
    ofn.lpstrFilter = L"All Files\0*.*\0Executables\0*.exe;*.bat;*.cmd\0";
    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_NODEREFERENCELINKS;

    if (GetOpenFileNameW(&ofn)) {
        wchar_t* p = szFile.data();
        std::wstring dir = p;
        p += dir.length() + 1;
        bool addedAny = false;

        if (*p == L'\0') {
            if (AddItemToActiveProfile(dir)) addedAny = true;
        } else {
            bool hasTrailingSlash = !dir.empty() && (dir.back() == L'\\' || dir.back() == L'/');
            while (*p != L'\0') {
                std::wstring fileName = p;
                std::wstring path = hasTrailingSlash ? (dir + fileName) : (dir + L"\\" + fileName);
                if (AddItemToActiveProfile(path, fileName)) addedAny = true;
                p += fileName.length() + 1;
            }
        }

        if (addedAny) {
            Config::SaveLauncherItems(m_allItems);
            RebuildSearchIndex();
            FilterItems();
        }
    }
}

void LauncherWindow::PromptAddFolder() {
    ScopedModalGuard modalGuard(*this);
    BROWSEINFOW bi = {};
    bi.hwndOwner = m_hwnd;
    bi.lpszTitle = L"Select Folder to Add:";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (pidl != nullptr) {
        wchar_t szDir[MAX_PATH] = {};
        if (SHGetPathFromIDListW(pidl, szDir)) {
            if (AddItemToActiveProfile(szDir)) {
                Config::SaveLauncherItems(m_allItems);
                RebuildSearchIndex();
                FilterItems();
            }
        }
        CoTaskMemFree(pidl);
    }
}

void LauncherWindow::ShowItemContextMenu(int index, const POINT& pt) {
    if (index < 0 || (size_t)index >= m_filteredIndices.size()) return;

    ScopedModalGuard modalGuard(*this);
    HMENU hMenu = CreatePopupMenu();
    if (hMenu) {
        size_t actualIdx = m_filteredIndices[index];
        bool isPinned = m_allItems[actualIdx].pinned;

        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 4001, L"Launch");
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 4002, L"Open Folder Location");
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 4005, L"Edit Path / Title...");
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 4004, isPinned ? L"Unpin from Top" : L"Pin to Top");
        InsertMenuW(hMenu, -1, MF_SEPARATOR, 0, nullptr);
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 4003, L"Delete");

        SetForegroundWindow(m_hwnd);
        int selection = TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD, pt.x, pt.y, 0, m_hwnd, nullptr);
        DestroyMenu(hMenu);

        if (selection == 4001) {
            LaunchItem(index);
        } else if (selection == 4002) {
            std::wstring path = m_allItems[actualIdx].path;
            if (!Config::PathExists(path)) {
                OpenItemEditor(actualIdx);
            } else {
                std::wstring args = L"/select,\"" + path + L"\"";
                ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
            }
        } else if (selection == 4005) {
            OpenItemEditor(actualIdx);
        } else if (selection == 4003) {
            if (m_allItems[actualIdx].hIcon) DestroyIcon(m_allItems[actualIdx].hIcon);
            m_allItems.erase(m_allItems.begin() + actualIdx);
            Config::SaveLauncherItems(m_allItems);
            RebuildSearchIndex();
            FilterItems();
        } else if (selection == 4004) {
            m_allItems[actualIdx].pinned = !isPinned;
            Config::SaveLauncherItems(m_allItems);
            RebuildSearchIndex();
            FilterItems();
        }
    }
}

void LauncherWindow::ShowProfileContextMenu(size_t index, const POINT& pt) {
    if (index >= m_profiles.size()) return;

    ScopedModalGuard modalGuard(*this);
    HMENU hMenu = CreatePopupMenu();
    if (hMenu) {
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 5001, L"Rename Profile...");
        UINT deleteFlags = MF_BYPOSITION | MF_STRING | (m_profiles.size() <= 1 ? MF_GRAYED : 0);
        InsertMenuW(hMenu, -1, deleteFlags, 5002, L"Delete Profile");
        InsertMenuW(hMenu, -1, MF_SEPARATOR, 0, nullptr);
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, 5003, L"Add New Profile...");

        SetForegroundWindow(m_hwnd);
        int selection = TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD, pt.x, pt.y, 0, m_hwnd, nullptr);
        DestroyMenu(hMenu);

        if (selection == 5001) PromptRenameProfile(index);
        else if (selection == 5002) DeleteProfile(index);
        else if (selection == 5003) PromptCreateProfile();
    }
}

void LauncherWindow::PromptRenameProfile(size_t index) {
    if (index >= m_profiles.size()) return;

    ScopedModalGuard modalGuard(*this);
    std::wstring oldName = m_profiles[index];
    std::wstring newName = oldName;
    if (InputDialog::Show(m_hwnd, m_dpi, GetThemeColors(m_theme), L"Rename Profile", L"Enter new profile name:", newName)) {
        if (newName == oldName) return;
        for (size_t i = 0; i < m_profiles.size(); ++i) {
            if (i != index && _wcsicmp(m_profiles[i].c_str(), newName.c_str()) == 0) {
                MessageBoxW(m_hwnd, L"A profile with this name already exists.", L"Rename Error", MB_OK | MB_ICONWARNING);
                return;
            }
        }
        m_profiles[index] = newName;
        if (_wcsicmp(m_activeProfile.c_str(), oldName.c_str()) == 0) m_activeProfile = newName;
        for (auto& item : m_allItems) {
            if (_wcsicmp(item.profile.c_str(), oldName.c_str()) == 0) item.profile = newName;
        }
        Config::SaveProfiles(m_profiles, m_activeProfile);
        Config::SaveLauncherItems(m_allItems);
        RebuildSearchIndex();
        FilterItems();
    }
}

void LauncherWindow::PromptCreateProfile() {
    ScopedModalGuard modalGuard(*this);
    std::wstring newName;
    if (InputDialog::Show(m_hwnd, m_dpi, GetThemeColors(m_theme), L"Create Profile", L"Enter profile name:", newName)) {
        for (const auto& name : m_profiles) {
            if (_wcsicmp(name.c_str(), newName.c_str()) == 0) {
                MessageBoxW(m_hwnd, L"A profile with this name already exists.", L"Create Error", MB_OK | MB_ICONWARNING);
                return;
            }
        }
        m_profiles.push_back(newName);
        m_activeProfile = newName;
        Config::SaveProfiles(m_profiles, m_activeProfile);
        FilterItems();
    }
}

void LauncherWindow::DeleteProfile(size_t index) {
    if (index >= m_profiles.size() || m_profiles.size() <= 1) return;

    ScopedModalGuard modalGuard(*this);
    std::wstring targetName = m_profiles[index];
    std::wstring msg = L"Are you sure you want to delete profile \"" + targetName + L"\" and all its items?";
    if (MessageBoxW(m_hwnd, msg.c_str(), L"Delete Profile", MB_YESNO | MB_ICONWARNING) == IDYES) {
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
        if (_wcsicmp(m_activeProfile.c_str(), targetName.c_str()) == 0) m_activeProfile = m_profiles[0];

        Config::SaveProfiles(m_profiles, m_activeProfile);
        Config::SaveLauncherItems(m_allItems);
        RebuildSearchIndex();
        FilterItems();
    }
}

void LauncherWindow::ScrollToActiveProfileTab() {
    if (m_profiles.empty() || !m_hwnd) return;

    size_t activeIdx = 0;
    for (size_t i = 0; i < m_profiles.size(); ++i) {
        if (_wcsicmp(m_profiles[i].c_str(), m_activeProfile.c_str()) == 0) {
            activeIdx = i;
            break;
        }
    }

    HDC hdc = GetDC(m_hwnd);
    if (!hdc) return;
    HGDIOBJ oldFont = SelectObject(hdc, m_hFontPath);

    int currentX = Scale(14);
    int tabLeft = Scale(14);
    int tabWidth = 0;
    int totalWidth = 0;

    for (size_t i = 0; i < m_profiles.size(); ++i) {
        SIZE textSize = {};
        GetTextExtentPoint32W(hdc, m_profiles[i].c_str(), (int)m_profiles[i].length(), &textSize);
        int w = textSize.cx + Scale(22);
        if (i == activeIdx) {
            tabLeft = currentX;
            tabWidth = w;
        }
        currentX += w + Scale(8);
        totalWidth += w + Scale(8);
    }

    SelectObject(hdc, oldFont);
    ReleaseDC(m_hwnd, hdc);

    int visibleWidth = std::max(0, m_width - Scale(28));
    int maxScroll = std::max(0, totalWidth - visibleWidth);
    int tabRight = tabLeft + tabWidth;

    if (tabLeft - m_profileScrollOffset < Scale(14)) {
        m_profileScrollOffset = tabLeft - Scale(14);
    } else if (tabRight - m_profileScrollOffset > Scale(14) + visibleWidth) {
        m_profileScrollOffset = tabRight - Scale(14) - visibleWidth;
    }
    m_profileScrollOffset = std::clamp(m_profileScrollOffset, 0, maxScroll);
}

void LauncherWindow::ToggleShowPath() {
    m_showPath = !m_showPath;
    Config::SaveShowPath(m_showPath);

    int listVisibleHeight = std::max(0, m_height - LauncherRenderer::ListY(m_dpi) - LauncherRenderer::BottomPadding(m_dpi));
    int itemH = CurrentItemHeight();
    int maxScroll = std::max(0, CurrentTotalCount() * itemH - listVisibleHeight);
    m_scrollOffset = std::clamp(m_scrollOffset, 0, maxScroll);

    if (m_hwnd) {
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void LauncherWindow::ShowSettingsDialog() {
    ScopedModalGuard modalGuard(*this);

    SettingsDialogData data;
    data.startWithWindows = Config::GetStartWithWindows();
    data.alwaysPinned = m_windowPinned;
    data.showPath = m_showPath;
    data.theme = m_theme;
    data.windowWidth = MulDiv(m_width, 96, (int)m_dpi);
    data.windowHeight = MulDiv(m_height, 96, (int)m_dpi);
    Config::LoadHotkey(data.hotkeyModifiers, data.hotkeyVk);
    Config::LoadClipboardSettings(
        data.clipPrivateMode, data.clipExpireDays, data.clipMaxHistory,
        data.clipClearOnExit, data.clipHotkeyMod, data.clipHotkeyVk
    );

    if (SettingsDialog::Show(m_hwnd, m_dpi, GetThemeColors(m_theme), data)) {
        Config::SaveClipboardSettings(
            data.clipPrivateMode, data.clipExpireDays, data.clipMaxHistory,
            data.clipClearOnExit, data.clipHotkeyMod, data.clipHotkeyVk
        );
        m_clipboard.SetPrivateMode(data.clipPrivateMode);
        m_clipboard.SetExpirationDays(data.clipExpireDays);
        m_clipboard.SetMaxHistory((size_t)data.clipMaxHistory);
        m_clipboard.SetClearOnExit(data.clipClearOnExit);
        m_clipboard.PurgeExpired();
        UnregisterHotKey(m_hwnd, 2);
        RegisterHotKey(m_hwnd, 2, data.clipHotkeyMod | MOD_NOREPEAT, data.clipHotkeyVk);
        Config::SetStartWithWindows(data.startWithWindows);

        m_windowPinned = data.alwaysPinned;
        Config::SavePinnedState(m_windowPinned);

        m_showPath = data.showPath;
        Config::SaveShowPath(m_showPath);

        if (_wcsicmp(m_theme.c_str(), data.theme.c_str()) != 0) {
            m_theme = data.theme;
            RecreateEditBrush();
        }

        int newW = Scale(data.windowWidth);
        int newH = Scale(data.windowHeight);

        HMONITOR hMon = MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = {};
        mi.cbSize = sizeof(MONITORINFO);
        if (GetMonitorInfoW(hMon, &mi)) {
            int maxW = (int)(mi.rcWork.right - mi.rcWork.left);
            int maxH = (int)(mi.rcWork.bottom - mi.rcWork.top);
            newW = std::min(newW, maxW);
            newH = std::min(newH, maxH);
        }

        if (newW != m_width || newH != m_height) {
            RECT rc = {};
            GetWindowRect(m_hwnd, &rc);
            int nx = rc.left;
            int ny = rc.top;
            ClampRectToMonitorWorkArea(nx, ny, newW, newH, m_hwnd);
            SetWindowPos(m_hwnd, nullptr, nx, ny, newW, newH, SWP_NOZORDER | SWP_NOACTIVATE);
            m_x = nx;
            m_y = ny;
            m_hasPosition = true;
        }

        int savedLogicalW = MulDiv(m_width, 96, (int)m_dpi);
        int savedLogicalH = MulDiv(m_height, 96, (int)m_dpi);
        Config::SaveSettings(m_hasPosition ? m_x : CW_USEDEFAULT, m_hasPosition ? m_y : CW_USEDEFAULT,
            savedLogicalW, savedLogicalH, m_theme);

        Config::SaveHotkey(data.hotkeyModifiers, data.hotkeyVk);

        HWND hwndMain = FindWindowW(L"QuickLauncherMainClass", nullptr);
        if (hwndMain && !SendMessageW(hwndMain, WM_RELOAD_HOTKEY, 0, 0)) {
            MessageBoxW(m_hwnd,
                L"Could not register the selected global shortcut key. It may already be in use by another application.",
                L"Shortcut Error", MB_OK | MB_ICONWARNING);
        }

        int listVisibleHeight = std::max(0, m_height - LauncherRenderer::ListY(m_dpi) - LauncherRenderer::BottomPadding(m_dpi));
        int itemH = CurrentItemHeight();
        int maxScroll = std::max(0, CurrentTotalCount() * itemH - listVisibleHeight);
        m_scrollOffset = std::clamp(m_scrollOffset, 0, maxScroll);

        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void LauncherWindow::ShowBackupDialog() {
    ScopedModalGuard modalGuard(*this);

    int logicalW = MulDiv(m_width, 96, (int)m_dpi);
    int logicalH = MulDiv(m_height, 96, (int)m_dpi);
    BackupData snapshot = BackupManager::BuildSnapshot(
        m_allItems, m_profiles, m_activeProfile,
        m_hasPosition ? m_x : CW_USEDEFAULT, m_hasPosition ? m_y : CW_USEDEFAULT,
        logicalW, logicalH, m_theme, m_windowPinned, m_showPath
    );

    BackupImportResult result;
    if (!BackupDialog::Show(m_hwnd, m_dpi, GetThemeColors(m_theme), snapshot, result)) {
        return;
    }

    if (result.applySettings) {
        const auto& s = result.settings;
        Config::SetStartWithWindows(s.startWithWindows);

        m_windowPinned = s.pinned;
        Config::SavePinnedState(m_windowPinned);

        m_showPath = s.showPath;
        Config::SaveShowPath(m_showPath);

        if (_wcsicmp(m_theme.c_str(), s.theme.c_str()) != 0) {
            m_theme = (s.theme == L"Light") ? L"Light" : L"Dark";
            RecreateEditBrush();
        }

        int clampedW = std::clamp(s.windowWidth, 300, 1200);
        int clampedH = std::clamp(s.windowHeight, 340, 1200);
        int newW = Scale(clampedW);
        int newH = Scale(clampedH);

        HMONITOR hMon = MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = {};
        mi.cbSize = sizeof(MONITORINFO);
        if (GetMonitorInfoW(hMon, &mi)) {
            newW = std::min(newW, (int)(mi.rcWork.right - mi.rcWork.left));
            newH = std::min(newH, (int)(mi.rcWork.bottom - mi.rcWork.top));
        }

        if (s.windowX != CW_USEDEFAULT && s.windowY != CW_USEDEFAULT) {
            POINT pt = { s.windowX + Scale(10), s.windowY + Scale(10) };
            if (MonitorFromPoint(pt, MONITOR_DEFAULTTONULL)) {
                m_x = s.windowX;
                m_y = s.windowY;
                m_hasPosition = true;
            }
        }
        int nx = m_hasPosition ? m_x : 0;
        int ny = m_hasPosition ? m_y : 0;
        if (m_hasPosition) {
            ClampRectToMonitorWorkArea(nx, ny, newW, newH, m_hwnd);
            m_x = nx;
            m_y = ny;
        }
        SetWindowPos(m_hwnd, nullptr, nx, ny, newW, newH,
            (m_hasPosition ? 0 : SWP_NOMOVE) | SWP_NOZORDER | SWP_NOACTIVATE);

        Config::SaveSettings(m_hasPosition ? m_x : CW_USEDEFAULT, m_hasPosition ? m_y : CW_USEDEFAULT,
            MulDiv(m_width, 96, (int)m_dpi), MulDiv(m_height, 96, (int)m_dpi), m_theme);

        Config::SaveHotkey(s.hotkeyModifiers, s.hotkeyVk);
        HWND hwndMain = FindWindowW(L"QuickLauncherMainClass", nullptr);
        if (hwndMain) {
            SendMessageW(hwndMain, WM_RELOAD_HOTKEY, 0, 0);
        }
    }

    if (!result.categories.empty()) {
        if (result.replaceExisting) {
            for (auto& it : m_allItems) {
                if (it.hIcon) DestroyIcon(it.hIcon);
            }
            m_allItems.clear();
            m_profiles.clear();
            for (const auto& cat : result.categories) {
                m_profiles.push_back(cat.name);
                for (auto item : cat.items) {
                    item.profile = cat.name;
                    m_allItems.push_back(std::move(item));
                }
            }
            if (!m_profiles.empty()) {
                m_activeProfile = m_profiles[0];
                for (const auto& p : m_profiles) {
                    if (_wcsicmp(p.c_str(), result.activeProfile.c_str()) == 0) {
                        m_activeProfile = p;
                        break;
                    }
                }
            }
        } else {
            for (const auto& cat : result.categories) {
                std::wstring targetProf = cat.name;
                bool profExists = false;
                for (const auto& p : m_profiles) {
                    if (_wcsicmp(p.c_str(), cat.name.c_str()) == 0) {
                        targetProf = p;
                        profExists = true;
                        break;
                    }
                }
                if (!profExists) {
                    m_profiles.push_back(cat.name);
                }
                for (auto item : cat.items) {
                    bool dup = false;
                    for (const auto& existing : m_allItems) {
                        std::wstring ep = existing.profile.empty() ? L"Default" : existing.profile;
                        if (_wcsicmp(ep.c_str(), targetProf.c_str()) == 0 &&
                            _wcsicmp(existing.path.c_str(), item.path.c_str()) == 0) {
                            dup = true;
                            break;
                        }
                    }
                    if (!dup) {
                        item.profile = targetProf;
                        m_allItems.push_back(std::move(item));
                    }
                }
            }
        }
        Config::SaveProfiles(m_profiles, m_activeProfile);
        Config::SaveLauncherItems(m_allItems);
    }

    ValidateItemPaths();
    RebuildSearchIndex();
    FilterItems();
    MessageBoxW(m_hwnd, L"Import completed successfully!", L"Import Complete", MB_OK | MB_ICONINFORMATION);
}

void LauncherWindow::ShowClipboardContextMenu(int filteredIndex, const POINT& ptScreen) {
    if (filteredIndex < 0 || (size_t)filteredIndex >= m_clipboardFilteredIndices.size()) return;
    size_t actualIdx = m_clipboardFilteredIndices[filteredIndex];
    const auto& entries = m_clipboard.GetEntries();
    if (actualIdx >= entries.size()) return;
    const ClipboardEntry& entry = entries[actualIdx];

    ScopedModalGuard modalGuard(*this);
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    enum {
        CMD_PIN = 1,
        CMD_PIN_UP,
        CMD_PIN_DOWN,
        CMD_FAV,
        CMD_COL_OFFICE,
        CMD_COL_DEV,
        CMD_COL_PERSONAL,
        CMD_COL_CLEAR,
        CMD_CAT_TEXT,
        CMD_CAT_RTF,
        CMD_CAT_IMG,
        CMD_CAT_FILE,
        CMD_BULK_TOGGLE,
        CMD_BULK_DELETE,
        CMD_BULK_EXPORT,
        CMD_DELETE,
        CMD_SMART_OPEN_URL,
        CMD_SMART_COPY_DOMAIN,
        CMD_SMART_MAILTO,
        CMD_SMART_JSON_FMT,
        CMD_SMART_JSON_MIN,
        CMD_SMART_JSON_YAML,
        CMD_SMART_JWT_DECODE,
        CMD_SMART_B64_DECODE,
        CMD_SMART_OPEN_PATH,
        CMD_SMART_COLOR_RGB,
        CMD_ADD_TO_QUICK_LAUNCH,
        CMD_TR_UPPER,
        CMD_TR_LOWER,
        CMD_TR_TITLE,
        CMD_TR_SENTENCE,
        CMD_TR_SPACES,
        CMD_TR_EMPTY_LINES,
        CMD_TR_DUP_LINES,
        CMD_TR_SORT_LINES,
        CMD_TR_REV_TEXT,
        CMD_TR_REV_LINES,
        CMD_TR_EMAILS,
        CMD_TR_URLS,
        CMD_TR_MD,
        CMD_TR_STATS,
        CMD_TPL_SAVE,
        CMD_IMG_SAVE,
        CMD_FILE_OPEN,
        CMD_FILE_FOLDER,
        CMD_FILE_COPY_PATH,
        CMD_FILTER_ALL,
        CMD_FILTER_TEXT,
        CMD_FILTER_IMG,
        CMD_FILTER_FILE,
        CMD_ADV_MD,
        CMD_ADV_HTML,
        CMD_ADV_JSON,
        CMD_ADV_JOIN_NL,
        CMD_ADV_JOIN_COMMA,
        CMD_PRIV_REVEAL,
        CMD_PRIV_MODE,
        CMD_PRIV_EXP_7,
        CMD_PRIV_EXP_30,
        CMD_PRIV_EXP_NEVER,
        CMD_PRIV_MAX_500,
        CMD_PRIV_MAX_1000,
        CMD_PRIV_MAX_2000,
        CMD_PRIV_EXIT_CLEAR,
        CMD_PASTE_DIRECT,
        CMD_PASTE_PLAIN,
        CMD_TPL_BASE = 1000
    };

    SmartContentType smartType = (entry.type == ClipboardItemType::Text || entry.type == ClipboardItemType::RichText)
        ? ClipboardDetector::Detect(entry.textContent)
        : SmartContentType::None;

    if (smartType == SmartContentType::Url) {
        AppendMenuW(hMenu, MF_STRING, CMD_SMART_OPEN_URL, L"Open URL");
        AppendMenuW(hMenu, MF_STRING, CMD_SMART_COPY_DOMAIN, L"Copy Domain");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    } else if (smartType == SmartContentType::Email) {
        AppendMenuW(hMenu, MF_STRING, CMD_SMART_MAILTO, L"Send Email (mailto:)");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    } else if (smartType == SmartContentType::Json) {
        AppendMenuW(hMenu, MF_STRING, CMD_SMART_JSON_FMT, L"Format JSON & Copy");
        AppendMenuW(hMenu, MF_STRING, CMD_SMART_JSON_MIN, L"Minify JSON & Copy");
        AppendMenuW(hMenu, MF_STRING, CMD_SMART_JSON_YAML, L"Convert to YAML & Copy");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    } else if (smartType == SmartContentType::Jwt) {
        AppendMenuW(hMenu, MF_STRING, CMD_SMART_JWT_DECODE, L"Decode JWT Payload & Copy");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    } else if (smartType == SmartContentType::Base64) {
        AppendMenuW(hMenu, MF_STRING, CMD_SMART_B64_DECODE, L"Decode Base64 & Copy");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    } else if (smartType == SmartContentType::FilePath) {
        AppendMenuW(hMenu, MF_STRING, CMD_SMART_OPEN_PATH, L"Open Path");
        AppendMenuW(hMenu, MF_STRING, CMD_ADD_TO_QUICK_LAUNCH, L"Add to Quick Launch");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    } else if (entry.type == ClipboardItemType::File && !entry.filePaths.empty()) {
        AppendMenuW(hMenu, MF_STRING, CMD_FILE_OPEN, L"Open File");
        AppendMenuW(hMenu, MF_STRING, CMD_FILE_FOLDER, L"Open Containing Folder");
        AppendMenuW(hMenu, MF_STRING, CMD_FILE_COPY_PATH, L"Copy File Path");
        AppendMenuW(hMenu, MF_STRING, CMD_ADD_TO_QUICK_LAUNCH, L"Add to Quick Launch");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    } else if (entry.type == ClipboardItemType::Image && !entry.imagePath.empty()) {
        AppendMenuW(hMenu, MF_STRING, CMD_IMG_SAVE, L"Save Image...");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    } else if (smartType == SmartContentType::Color) {
        AppendMenuW(hMenu, MF_STRING, CMD_SMART_COLOR_RGB, L"Copy RGB(...)");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    }

    AppendMenuW(hMenu, MF_STRING, CMD_PASTE_DIRECT, L"Paste Directly");
    if (entry.type == ClipboardItemType::RichText || entry.type == ClipboardItemType::Text) {
        AppendMenuW(hMenu, MF_STRING, CMD_PASTE_PLAIN, L"Paste as Plain Text");
    }
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, CMD_PIN, entry.pinned ? L"Unpin Item" : L"Pin Item");
    if (entry.pinned) {
        AppendMenuW(hMenu, MF_STRING, CMD_PIN_UP, L"Move Pin Up");
        AppendMenuW(hMenu, MF_STRING, CMD_PIN_DOWN, L"Move Pin Down");
    }
    AppendMenuW(hMenu, MF_STRING, CMD_FAV, entry.favorite ? L"Remove from Favorites" : L"Add to Favorites");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    HMENU hColMenu = CreatePopupMenu();
    AppendMenuW(hColMenu, MF_STRING, CMD_COL_OFFICE, L"Office");
    AppendMenuW(hColMenu, MF_STRING, CMD_COL_DEV, L"Development");
    AppendMenuW(hColMenu, MF_STRING, CMD_COL_PERSONAL, L"Personal");
    AppendMenuW(hColMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hColMenu, MF_STRING, CMD_COL_CLEAR, L"Clear Collection");
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hColMenu, L"Set Collection");

    HMENU hCatMenu = CreatePopupMenu();
    AppendMenuW(hCatMenu, MF_STRING, CMD_CAT_TEXT, L"Text");
    AppendMenuW(hCatMenu, MF_STRING, CMD_CAT_RTF, L"Rich Text");
    AppendMenuW(hCatMenu, MF_STRING, CMD_CAT_IMG, L"Image");
    AppendMenuW(hCatMenu, MF_STRING, CMD_CAT_FILE, L"File");
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hCatMenu, L"Change Category");

    if (entry.type == ClipboardItemType::Text || entry.type == ClipboardItemType::RichText) {
        HMENU hTrMenu = CreatePopupMenu();
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_UPPER, L"UPPERCASE");
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_LOWER, L"lowercase");
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_TITLE, L"Title Case");
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_SENTENCE, L"Sentence case");
        AppendMenuW(hTrMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_SPACES, L"Remove Extra Spaces");
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_EMPTY_LINES, L"Remove Empty Lines");
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_DUP_LINES, L"Remove Duplicate Lines");
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_SORT_LINES, L"Sort Lines (A-Z)");
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_REV_TEXT, L"Reverse Text");
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_REV_LINES, L"Reverse Lines");
        AppendMenuW(hTrMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_EMAILS, L"Extract Emails");
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_URLS, L"Extract URLs");
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_MD, L"Convert to Markdown");
        AppendMenuW(hTrMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hTrMenu, MF_STRING, CMD_TR_STATS, L"Text Stats...");
        AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hTrMenu, L"Transform");
        AppendMenuW(hMenu, MF_STRING, CMD_TPL_SAVE, L"Save as Template");
    }

    HMENU hTplMenu = CreatePopupMenu();
    const auto& tpls = m_templates.GetTemplates();
    if (tpls.empty()) {
        AppendMenuW(hTplMenu, MF_STRING | MF_GRAYED, 0, L"(No templates saved)");
    } else {
        for (size_t ti = 0; ti < tpls.size() && ti < 50; ++ti) {
            std::wstring lbl = L"[" + tpls[ti].category + L"] " + tpls[ti].name;
            AppendMenuW(hTplMenu, MF_STRING, CMD_TPL_BASE + (UINT_PTR)ti, lbl.c_str());
        }
    }
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hTplMenu, L"Templates");

    HMENU hAdvMenu = CreatePopupMenu();
    AppendMenuW(hAdvMenu, MF_STRING, CMD_ADV_MD, L"Copy as Markdown");
    AppendMenuW(hAdvMenu, MF_STRING, CMD_ADV_HTML, L"Copy as HTML");
    AppendMenuW(hAdvMenu, MF_STRING, CMD_ADV_JSON, L"Copy as JSON");
    if (m_clipboardBulkMode && m_clipboardBulkSelected.size() > 1) {
        AppendMenuW(hAdvMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hAdvMenu, MF_STRING, CMD_ADV_JOIN_NL, L"Copy Selected Joined (Newline)");
        AppendMenuW(hAdvMenu, MF_STRING, CMD_ADV_JOIN_COMMA, L"Copy Selected Joined (Comma)");
    }
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hAdvMenu, L"Advanced Copy");

    if (entry.isSensitive) {
        bool isRev = std::find(m_clipboardRevealedIds.begin(), m_clipboardRevealedIds.end(), entry.id) != m_clipboardRevealedIds.end();
        AppendMenuW(hMenu, MF_STRING, CMD_PRIV_REVEAL, isRev ? L"Hide Sensitive Text" : L"Reveal Sensitive Text");
    }

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, CMD_BULK_TOGGLE, m_clipboardBulkMode ? L"Exit Bulk Select Mode" : L"Bulk Select Mode");
    if (m_clipboardBulkMode && !m_clipboardBulkSelected.empty()) {
        AppendMenuW(hMenu, MF_STRING, CMD_BULK_DELETE, L"Bulk Delete Selected");
        AppendMenuW(hMenu, MF_STRING, CMD_BULK_EXPORT, L"Bulk Export Selected...");
    }
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, CMD_DELETE, L"Delete Item");

    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, ptScreen.x, ptScreen.y, 0, m_hwnd, nullptr);
    DestroyMenu(hMenu);

    switch (cmd) {
        case CMD_PIN: m_clipboard.TogglePin(actualIdx); FilterItems(); break;
        case CMD_PIN_UP: m_clipboard.MovePinnedItem(actualIdx, -1); FilterItems(); break;
        case CMD_PIN_DOWN: m_clipboard.MovePinnedItem(actualIdx, 1); FilterItems(); break;
        case CMD_FAV: m_clipboard.ToggleFavorite(actualIdx); FilterItems(); break;
        case CMD_COL_OFFICE: m_clipboard.SetCollection(actualIdx, L"Office"); FilterItems(); break;
        case CMD_COL_DEV: m_clipboard.SetCollection(actualIdx, L"Development"); FilterItems(); break;
        case CMD_COL_PERSONAL: m_clipboard.SetCollection(actualIdx, L"Personal"); FilterItems(); break;
        case CMD_COL_CLEAR: m_clipboard.SetCollection(actualIdx, L""); FilterItems(); break;
        case CMD_CAT_TEXT: m_clipboard.SetCategory(actualIdx, ClipboardItemType::Text); FilterItems(); break;
        case CMD_CAT_RTF: m_clipboard.SetCategory(actualIdx, ClipboardItemType::RichText); FilterItems(); break;
        case CMD_CAT_IMG: m_clipboard.SetCategory(actualIdx, ClipboardItemType::Image); FilterItems(); break;
        case CMD_CAT_FILE: m_clipboard.SetCategory(actualIdx, ClipboardItemType::File); FilterItems(); break;
        case CMD_BULK_TOGGLE:
            m_clipboardBulkMode = !m_clipboardBulkMode;
            m_clipboardBulkSelected.clear();
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        case CMD_BULK_DELETE:
            m_clipboard.BulkDelete(m_clipboardBulkSelected);
            m_clipboardBulkSelected.clear();
            m_clipboardBulkMode = false;
            FilterItems();
            break;
        case CMD_BULK_EXPORT: {
            wchar_t fileBuf[MAX_PATH] = L"clipboard_export.txt";
            OPENFILENAMEW ofn = {};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = m_hwnd;
            ofn.lpstrFilter = L"Text Files (*.txt)\0*.txt\0All Files (*.*)\0*.*\0";
            ofn.lpstrFile = fileBuf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
            ofn.lpstrDefExt = L"txt";
            if (GetSaveFileNameW(&ofn)) {
                m_clipboard.BulkExport(m_clipboardBulkSelected, fileBuf);
            }
            break;
        }
        case CMD_DELETE:
            m_clipboard.BulkDelete({actualIdx});
            FilterItems();
            break;
        case CMD_SMART_OPEN_URL:
            ShellExecuteW(nullptr, L"open", entry.textContent.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case CMD_SMART_COPY_DOMAIN:
            m_clipboard.AddTextEntry(ClipboardDetector::ExtractDomain(entry.textContent), L"QuickLaunch");
            m_clipboard.RestoreToClipboard(m_hwnd, m_clipboard.GetEntries().size() - 1);
            FilterItems();
            break;
        case CMD_SMART_MAILTO: {
            std::wstring url = L"mailto:" + entry.textContent;
            ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        }
        case CMD_SMART_JSON_FMT:
            m_clipboard.AddTextEntry(ClipboardDetector::FormatJson(entry.textContent), L"QuickLaunch");
            m_clipboard.RestoreToClipboard(m_hwnd, m_clipboard.GetEntries().size() - 1);
            FilterItems();
            break;
        case CMD_SMART_JSON_MIN:
            m_clipboard.AddTextEntry(ClipboardDetector::MinifyJson(entry.textContent), L"QuickLaunch");
            m_clipboard.RestoreToClipboard(m_hwnd, m_clipboard.GetEntries().size() - 1);
            FilterItems();
            break;
        case CMD_SMART_JSON_YAML:
            m_clipboard.AddTextEntry(ClipboardDetector::JsonToYaml(entry.textContent), L"QuickLaunch");
            m_clipboard.RestoreToClipboard(m_hwnd, m_clipboard.GetEntries().size() - 1);
            FilterItems();
            break;
        case CMD_SMART_JWT_DECODE:
            m_clipboard.AddTextEntry(ClipboardDetector::DecodeJwtPayload(entry.textContent), L"QuickLaunch");
            m_clipboard.RestoreToClipboard(m_hwnd, m_clipboard.GetEntries().size() - 1);
            FilterItems();
            break;
        case CMD_SMART_B64_DECODE:
            m_clipboard.AddTextEntry(ClipboardDetector::DecodeBase64(entry.textContent), L"QuickLaunch");
            m_clipboard.RestoreToClipboard(m_hwnd, m_clipboard.GetEntries().size() - 1);
            FilterItems();
            break;
        case CMD_SMART_OPEN_PATH:
            ShellExecuteW(nullptr, L"open", entry.textContent.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case CMD_SMART_COLOR_RGB:
            m_clipboard.AddTextEntry(ClipboardDetector::HexColorToRgb(entry.textContent), L"QuickLaunch");
            m_clipboard.RestoreToClipboard(m_hwnd, m_clipboard.GetEntries().size() - 1);
            FilterItems();
            break;
        case CMD_ADD_TO_QUICK_LAUNCH: {
            bool added = false;
            if (entry.type == ClipboardItemType::File && !entry.filePaths.empty()) {
                for (const auto& fp : entry.filePaths) {
                    if (AddItemToActiveProfile(fp)) added = true;
                }
            } else if (!entry.textContent.empty()) {
                if (AddItemToActiveProfile(entry.textContent)) added = true;
            }
            if (added) {
                Config::SaveLauncherItems(m_allItems);
                RebuildSearchIndex();
                FilterItems();
            }
            break;
        }
        case CMD_TR_UPPER:
        case CMD_TR_LOWER:
        case CMD_TR_TITLE:
        case CMD_TR_SENTENCE:
        case CMD_TR_SPACES:
        case CMD_TR_EMPTY_LINES:
        case CMD_TR_DUP_LINES:
        case CMD_TR_SORT_LINES:
        case CMD_TR_REV_TEXT:
        case CMD_TR_REV_LINES:
        case CMD_TR_EMAILS:
        case CMD_TR_URLS:
        case CMD_TR_MD: {
            std::wstring res;
            if (cmd == CMD_TR_UPPER) res = ClipboardTransformer::ToUppercase(entry.textContent);
            else if (cmd == CMD_TR_LOWER) res = ClipboardTransformer::ToLowercase(entry.textContent);
            else if (cmd == CMD_TR_TITLE) res = ClipboardTransformer::ToTitleCase(entry.textContent);
            else if (cmd == CMD_TR_SENTENCE) res = ClipboardTransformer::ToSentenceCase(entry.textContent);
            else if (cmd == CMD_TR_SPACES) res = ClipboardTransformer::RemoveExtraSpaces(entry.textContent);
            else if (cmd == CMD_TR_EMPTY_LINES) res = ClipboardTransformer::RemoveEmptyLines(entry.textContent);
            else if (cmd == CMD_TR_DUP_LINES) res = ClipboardTransformer::RemoveDuplicateLines(entry.textContent);
            else if (cmd == CMD_TR_SORT_LINES) res = ClipboardTransformer::SortLines(entry.textContent);
            else if (cmd == CMD_TR_REV_TEXT) res = ClipboardTransformer::ReverseText(entry.textContent);
            else if (cmd == CMD_TR_REV_LINES) res = ClipboardTransformer::ReverseLines(entry.textContent);
            else if (cmd == CMD_TR_EMAILS) res = ClipboardTransformer::ExtractEmails(entry.textContent);
            else if (cmd == CMD_TR_URLS) res = ClipboardTransformer::ExtractUrls(entry.textContent);
            else if (cmd == CMD_TR_MD) res = ClipboardTransformer::TextToMarkdown(entry.textContent);
            if (!res.empty()) {
                m_clipboard.AddTextEntry(res, L"QuickLaunch");
                const auto& all = m_clipboard.GetEntries();
                for (size_t i = all.size(); i-- > 0;) {
                    if (all[i].textContent == res) {
                        m_clipboard.RestoreToClipboard(m_hwnd, i);
                        break;
                    }
                }
                FilterItems();
            }
            break;
        }
        case CMD_TR_STATS: {
            size_t chars = 0, words = 0, lines = 0;
            ClipboardTransformer::CountText(entry.textContent, chars, words, lines);
            std::wstring msg = L"Characters: " + std::to_wstring(chars) +
                L"\nWords: " + std::to_wstring(words) +
                L"\nLines: " + std::to_wstring(lines);
            MessageBoxW(m_hwnd, msg.c_str(), L"Text Statistics", MB_ICONINFORMATION | MB_OK);
            break;
        }
        case CMD_TPL_SAVE: {
            std::wstring tplName = entry.customName.empty() ? entry.title : entry.customName;
            if (tplName.size() > 32) tplName = tplName.substr(0, 32);
            m_templates.AddTemplate(tplName, entry.collection.empty() ? L"Personal" : entry.collection, entry.textContent);
            MessageBoxW(m_hwnd, (L"Saved template: " + tplName).c_str(), L"Templates", MB_ICONINFORMATION | MB_OK);
            break;
        }
        case CMD_IMG_SAVE: {
            wchar_t fileBuf[MAX_PATH] = L"clipboard_image.png";
            OPENFILENAMEW ofn = {};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = m_hwnd;
            ofn.lpstrFilter = L"PNG Image (*.png)\0*.png\0All Files (*.*)\0*.*\0";
            ofn.lpstrFile = fileBuf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
            ofn.lpstrDefExt = L"png";
            if (GetSaveFileNameW(&ofn)) {
                CopyFileW(entry.imagePath.c_str(), fileBuf, FALSE);
            }
            break;
        }
        case CMD_FILE_OPEN:
            if (!entry.filePaths.empty()) {
                ShellExecuteW(nullptr, L"open", entry.filePaths[0].c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            break;
        case CMD_FILE_FOLDER:
            if (!entry.filePaths.empty()) {
                std::wstring arg = L"/select,\"" + entry.filePaths[0] + L"\"";
                ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
            }
            break;
        case CMD_FILE_COPY_PATH:
            m_clipboard.AddTextEntry(entry.textContent, L"QuickLaunch");
            m_clipboard.RestoreToClipboard(m_hwnd, m_clipboard.GetEntries().size() - 1);
            FilterItems();
            break;
        case CMD_FILTER_ALL: m_clipboardTypeFilter = -1; FilterItems(); break;
        case CMD_FILTER_TEXT: m_clipboardTypeFilter = 0; FilterItems(); break;
        case CMD_FILTER_IMG: m_clipboardTypeFilter = 2; FilterItems(); break;
        case CMD_FILTER_FILE: m_clipboardTypeFilter = 3; FilterItems(); break;
        case CMD_ADV_MD: {
            std::wstring md = ClipboardTransformer::TextToMarkdown(entry.textContent);
            m_clipboard.AddTextEntry(md, L"QuickLaunch");
            m_clipboard.RestoreToClipboard(m_hwnd, m_clipboard.GetEntries().size() - 1);
            FilterItems();
            break;
        }
        case CMD_ADV_HTML: {
            std::wstring html = L"<p>" + ClipboardTransformer::FindAndReplace(entry.textContent, L"\n", L"<br>\n") + L"</p>";
            m_clipboard.AddTextEntry(html, L"QuickLaunch");
            m_clipboard.RestoreToClipboard(m_hwnd, m_clipboard.GetEntries().size() - 1);
            FilterItems();
            break;
        }
        case CMD_ADV_JSON: {
            std::wstring escaped = ClipboardTransformer::FindAndReplace(entry.textContent, L"\"", L"\\\"");
            escaped = ClipboardTransformer::FindAndReplace(escaped, L"\r\n", L"\\n");
            escaped = ClipboardTransformer::FindAndReplace(escaped, L"\n", L"\\n");
            std::wstring json = L"{\"text\":\"" + escaped + L"\"}";
            m_clipboard.AddTextEntry(json, L"QuickLaunch");
            m_clipboard.RestoreToClipboard(m_hwnd, m_clipboard.GetEntries().size() - 1);
            FilterItems();
            break;
        }
        case CMD_ADV_JOIN_NL:
        case CMD_ADV_JOIN_COMMA: {
            std::wstring sep = (cmd == CMD_ADV_JOIN_NL) ? L"\r\n" : L", ";
            std::wstring joined;
            const auto& all = m_clipboard.GetEntries();
            for (size_t idx : m_clipboardBulkSelected) {
                if (idx < all.size()) {
                    if (!joined.empty()) joined += sep;
                    joined += all[idx].textContent;
                }
            }
            if (!joined.empty()) {
                m_clipboard.AddTextEntry(joined, L"QuickLaunch");
                m_clipboard.RestoreToClipboard(m_hwnd, m_clipboard.GetEntries().size() - 1);
                FilterItems();
            }
            break;
        }
        case CMD_PRIV_REVEAL: {
            auto it = std::find(m_clipboardRevealedIds.begin(), m_clipboardRevealedIds.end(), entry.id);
            if (it != m_clipboardRevealedIds.end()) m_clipboardRevealedIds.erase(it);
            else m_clipboardRevealedIds.push_back(entry.id);
            InvalidateRect(m_hwnd, nullptr, FALSE);
            break;
        }
        case CMD_PRIV_MODE: m_clipboard.SetPrivateMode(!m_clipboard.IsPrivateMode()); break;
        case CMD_PRIV_EXP_7: m_clipboard.SetExpirationDays(7); m_clipboard.PurgeExpired(); FilterItems(); break;
        case CMD_PRIV_EXP_30: m_clipboard.SetExpirationDays(30); m_clipboard.PurgeExpired(); FilterItems(); break;
        case CMD_PRIV_EXP_NEVER: m_clipboard.SetExpirationDays(0); break;
        case CMD_PRIV_MAX_500: m_clipboard.SetMaxHistory(500); break;
        case CMD_PRIV_MAX_1000: m_clipboard.SetMaxHistory(1000); break;
        case CMD_PRIV_MAX_2000: m_clipboard.SetMaxHistory(2000); break;
        case CMD_PASTE_DIRECT:
        case CMD_PASTE_PLAIN: {
            if (cmd == CMD_PASTE_PLAIN && !entry.textContent.empty()) {
                m_clipboard.AddTextEntry(entry.textContent, L"QuickLaunch");
                const auto& all = m_clipboard.GetEntries();
                for (size_t i = all.size(); i-- > 0;) {
                    if (all[i].textContent == entry.textContent) {
                        m_clipboard.RestoreToClipboard(m_hwnd, i);
                        break;
                    }
                }
            } else {
                m_clipboard.RestoreToClipboard(m_hwnd, actualIdx);
            }
            Hide();
            ShowWindow(m_hwnd, SW_HIDE);
            Sleep(120);
            INPUT inputs[4] = {};
            inputs[0].type = INPUT_KEYBOARD; inputs[0].ki.wVk = VK_CONTROL;
            inputs[1].type = INPUT_KEYBOARD; inputs[1].ki.wVk = 'V';
            inputs[2].type = INPUT_KEYBOARD; inputs[2].ki.wVk = 'V'; inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
            inputs[3].type = INPUT_KEYBOARD; inputs[3].ki.wVk = VK_CONTROL; inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
            SendInput(4, inputs, sizeof(INPUT));
            break;
        }
        case CMD_PRIV_EXIT_CLEAR: m_clipboard.SetClearOnExit(!m_clipboard.GetClearOnExit()); break;
        default:
            if (cmd >= CMD_TPL_BASE) {
                size_t ti = (size_t)(cmd - CMD_TPL_BASE);
                if (ti < m_templates.GetTemplates().size()) {
                    const std::wstring& raw = m_templates.GetTemplates()[ti].content;
                    auto varNames = TemplateManager::ExtractVariables(raw);
                    std::vector<std::pair<std::wstring, std::wstring>> vars;
                    for (const auto& vn : varNames) {
                        std::wstring val;
                        if (InputDialog::Show(m_hwnd, m_dpi, GetThemeColors(m_theme), L"Template Variable", L"Value for {{" + vn + L"}}:", val)) {
                            vars.push_back({vn, val});
                        }
                    }
                    std::wstring rendered = TemplateManager::RenderTemplate(raw, vars);
                    m_clipboard.AddTextEntry(rendered, L"Template");
                    const auto& all = m_clipboard.GetEntries();
                    for (size_t i = all.size(); i-- > 0;) {
                        if (all[i].textContent == rendered) {
                            m_clipboard.RestoreToClipboard(m_hwnd, i);
                            break;
                        }
                    }
                    FilterItems();
                }
            }
            break;
    }
}
