#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include "LauncherItem.h"

class Config {
public:
    static std::vector<LauncherItem> LoadLauncherItems();
    static bool SaveLauncherItems(const std::vector<LauncherItem>& items);
    static bool PathExists(const std::wstring& path);

    // Settings management
    static void LoadSettings(int& x, int& y, int& w, int& h, std::wstring& theme);
    static void SaveSettings(int x, int y, int w, int h, const std::wstring& theme);
    static bool LoadPinnedState();
    static void SavePinnedState(bool pinned);
    static void LoadHotkey(UINT& modifiers, UINT& vk);
    static void SaveHotkey(UINT modifiers, UINT vk);
    static void LoadProfiles(std::vector<std::wstring>& profiles, std::wstring& activeProfile);
    static void SaveProfiles(const std::vector<std::wstring>& profiles, const std::wstring& activeProfile);
    static bool GetStartWithWindows();
    static void SetStartWithWindows(bool enable);

private:
    static std::wstring GetAppDirectory();
};
