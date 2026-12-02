#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include "BackupManager.h"
#include "Theme.h"

struct SettingsDialogData {
    bool startWithWindows = false;
    bool alwaysPinned = false;
    bool showPath = true;
    std::wstring theme = L"Dark";
    int windowWidth = 400;
    int windowHeight = 560;
    UINT hotkeyModifiers = 0;
    UINT hotkeyVk = 0;
    bool clipPrivateMode = false;
    int clipExpireDays = 7;
    int clipMaxHistory = 1000;
    bool clipClearOnExit = false;
    UINT clipHotkeyMod = MOD_CONTROL | MOD_SHIFT;
    UINT clipHotkeyVk = 'V';
    bool accepted = false;
};

enum class ItemDialogAction {
    Cancel,
    Save,
    Delete
};

struct ItemDialogData {
    std::wstring title;
    std::wstring path;
    bool isMissing = false;
    ItemDialogAction action = ItemDialogAction::Cancel;
};

struct BackupImportResult {
    bool imported = false;
    bool applySettings = false;
    bool replaceExisting = false;
    BackupSettings settings;
    std::wstring activeProfile;
    std::vector<BackupCategory> categories;
};

class InputDialog {
public:
    static bool Show(
        HWND hwndOwner,
        UINT dpi,
        const ThemeColors& colors,
        const std::wstring& title,
        const std::wstring& prompt,
        std::wstring& inOutValue
    );
};

class SettingsDialog {
public:
    static bool Show(
        HWND hwndOwner,
        UINT dpi,
        const ThemeColors& colors,
        SettingsDialogData& inOutData
    );
};

class ItemEditorDialog {
public:
    static ItemDialogAction Show(
        HWND hwndOwner,
        UINT dpi,
        const ThemeColors& colors,
        ItemDialogData& inOutData
    );
};

class BackupDialog {
public:
    static bool Show(
        HWND hwndOwner,
        UINT dpi,
        const ThemeColors& colors,
        const BackupData& currentSnapshot,
        BackupImportResult& outResult
    );
};
