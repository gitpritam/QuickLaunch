#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include "LauncherItem.h"

struct BackupSettings {
    int windowX = CW_USEDEFAULT;
    int windowY = CW_USEDEFAULT;
    int windowWidth = 400;
    int windowHeight = 560;
    std::wstring theme = L"Dark";
    bool pinned = false;
    bool showPath = true;
    bool startWithWindows = false;
    UINT hotkeyModifiers = MOD_CONTROL;
    UINT hotkeyVk = VK_SPACE;
};

struct BackupCategory {
    std::wstring name;
    std::vector<LauncherItem> items;
};

struct BackupData {
    std::wstring app = L"QuickLauncher";
    int formatVersion = 1;
    std::wstring exportedAt;
    bool hasSettings = false;
    BackupSettings settings;
    std::wstring activeProfile = L"Default";
    std::vector<BackupCategory> categories;
};

class BackupManager {
public:
    static BackupData BuildSnapshot(
        const std::vector<LauncherItem>& allItems,
        const std::vector<std::wstring>& profiles,
        const std::wstring& activeProfile,
        int winX, int winY, int winW, int winH,
        const std::wstring& theme,
        bool pinned,
        bool showPath
    );

    static bool ExportToFile(
        const std::wstring& filePath,
        const BackupData& snapshot,
        bool includeSettings,
        const std::vector<std::wstring>& selectedCategories,
        std::wstring& outError
    );

    static bool LoadFromFile(
        const std::wstring& filePath,
        BackupData& outData,
        std::wstring& outError
    );
};
