#include "Config.h"
#include <cstdio>
#include <algorithm>
#include <cwctype>
#include <sstream>
#include <shlobj.h>

std::wstring Config::GetExecutablePath() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        DWORD len = GetModuleFileNameW(nullptr, &path[0], (DWORD)path.size());
        if (len == 0) {
            return L"";
        }
        if (len < path.size() - 1) {
            path.resize(len);
            return path;
        }
        if (path.size() >= 32768) {
            path.resize(len);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

std::wstring Config::GetAppDirectory() {
    std::wstring exePath = GetExecutablePath();
    std::wstring::size_type pos = exePath.find_last_of(L"\\/");
    if (pos == std::wstring::npos) {
        return L".";
    }
    return exePath.substr(0, pos);
}

static bool IsDirectoryWritable(const std::wstring& dir) {
    std::wstring probe = dir + L"\\.ql_write_test.tmp";
    HANDLE hFile = CreateFileW(
        probe.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE,
        nullptr
    );
    if (hFile != INVALID_HANDLE_VALUE) {
        CloseHandle(hFile);
        return true;
    }
    return false;
}

std::wstring Config::GetConfigDirectory() {
    static std::wstring cachedDir;
    if (!cachedDir.empty()) {
        return cachedDir;
    }

    std::wstring appDir = GetAppDirectory();
    std::wstring portableTxt = appDir + L"\\launcher.txt";
    std::wstring portableIni = appDir + L"\\settings.ini";

    // Preserve portable behavior when config already sits next to the executable and is writable
    if ((PathExists(portableTxt) || PathExists(portableIni)) && IsDirectoryWritable(appDir)) {
        cachedDir = appDir;
        return cachedDir;
    }

    wchar_t appDataPath[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appDataPath))) {
        std::wstring configDir = std::wstring(appDataPath) + L"\\QuickLaunch";
        if (CreateDirectoryW(configDir.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS) {
            cachedDir = configDir;
            return cachedDir;
        }
    }

    cachedDir = appDir;
    return cachedDir;
}

bool Config::PathExists(const std::wstring& path) {
    DWORD attrib = GetFileAttributesW(path.c_str());
    return (attrib != INVALID_FILE_ATTRIBUTES);
}

static bool ReadFullLine(FILE* f, std::wstring& outLine) {
    outLine.clear();
    wchar_t chunk[1024];
    bool readAny = false;
    while (fgetws(chunk, _countof(chunk), f)) {
        readAny = true;
        outLine += chunk;
        if (!outLine.empty() && outLine.back() == L'\n') {
            break;
        }
    }
    while (!outLine.empty() && (outLine.back() == L'\n' || outLine.back() == L'\r')) {
        outLine.pop_back();
    }
    return readAny;
}

std::vector<LauncherItem> Config::LoadLauncherItems() {
    std::vector<LauncherItem> items;
    std::wstring txtPath = GetConfigDirectory() + L"\\launcher.txt";

    FILE* f = nullptr;
    if (_wfopen_s(&f, txtPath.c_str(), L"r, ccs=UTF-8") != 0 || !f) {
        if (_wfopen_s(&f, txtPath.c_str(), L"w, ccs=UTF-8") == 0 && f) {
            fwprintf(f, L"Default|Windows Directory|C:\\Windows|0|0\n");
            fwprintf(f, L"Default|System32|C:\\Windows\\System32|0|0\n");
            fwprintf(f, L"Default|Cmd|C:\\Windows\\System32\\cmd.exe|0|0\n");
            fclose(f);
        }
        _wfopen_s(&f, txtPath.c_str(), L"r, ccs=UTF-8");
    }

    if (f) {
        std::wstring wline;
        while (ReadFullLine(f, wline)) {
            if (wline.empty()) continue;

            std::vector<std::wstring> tokens;
            std::wstring token;
            std::wstringstream ss(wline);
            while (std::getline(ss, token, L'|')) {
                tokens.push_back(token);
            }

            if (tokens.size() < 2) continue;

            LauncherItem item;
            if (tokens.size() >= 5) {
                item.profile = tokens[0];
                item.title = tokens[1];
                item.path = tokens[2];
                item.pinned = (tokens[3] == L"1");
                item.launchCount = _wtoi(tokens[4].c_str());
            } else {
                item.profile = L"Default";
                item.title = tokens[0];
                item.path = tokens[1];
                if (tokens.size() >= 3) {
                    item.pinned = (tokens[2] == L"1");
                }
                if (tokens.size() >= 4) {
                    item.launchCount = _wtoi(tokens[3].c_str());
                }
            }

            if (item.title.empty() || item.path.empty()) continue;

            items.push_back(item);
        }
        fclose(f);
    }
    return items;
}

bool Config::SaveLauncherItems(const std::vector<LauncherItem>& items) {
    std::wstring txtPath = GetConfigDirectory() + L"\\launcher.txt";

    FILE* f = nullptr;
    if (_wfopen_s(&f, txtPath.c_str(), L"w, ccs=UTF-8") == 0 && f) {
        for (const auto& item : items) {
            std::wstring prof = item.profile.empty() ? L"Default" : item.profile;
            fwprintf(f, L"%ls|%ls|%ls|%d|%d\n", prof.c_str(), item.title.c_str(), item.path.c_str(), item.pinned ? 1 : 0, item.launchCount);
        }
        fclose(f);
        return true;
    }
    return false;
}

static int ReadIniInt(const wchar_t* section, const wchar_t* key, int defaultVal, const std::wstring& iniPath) {
    wchar_t buf[64] = {};
    DWORD len = GetPrivateProfileStringW(section, key, L"", buf, _countof(buf), iniPath.c_str());
    if (len == 0) {
        return defaultVal;
    }
    wchar_t* endPtr = nullptr;
    long parsed = std::wcstol(buf, &endPtr, 10);
    if (endPtr == buf) {
        return defaultVal;
    }
    return (int)parsed;
}

void Config::LoadSettings(int& x, int& y, int& w, int& h, std::wstring& theme) {
    std::wstring iniPath = GetConfigDirectory() + L"\\settings.ini";

    x = ReadIniInt(L"Window", L"X", CW_USEDEFAULT, iniPath);
    y = ReadIniInt(L"Window", L"Y", CW_USEDEFAULT, iniPath);
    w = ReadIniInt(L"Window", L"Width", 400, iniPath);
    h = ReadIniInt(L"Window", L"Height", 560, iniPath);

    if (w < 300) w = 400;
    if (h < 340) h = 560;

    wchar_t themeBuf[64] = {};
    GetPrivateProfileStringW(L"Theme", L"Name", L"Dark", themeBuf, _countof(themeBuf), iniPath.c_str());
    theme = themeBuf;
}

void Config::SaveSettings(int x, int y, int w, int h, const std::wstring& theme) {
    std::wstring iniPath = GetConfigDirectory() + L"\\settings.ini";

    if (x != CW_USEDEFAULT && y != CW_USEDEFAULT) {
        WritePrivateProfileStringW(L"Window", L"X", std::to_wstring(x).c_str(), iniPath.c_str());
        WritePrivateProfileStringW(L"Window", L"Y", std::to_wstring(y).c_str(), iniPath.c_str());
    }
    WritePrivateProfileStringW(L"Window", L"Width", std::to_wstring(w).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Window", L"Height", std::to_wstring(h).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Theme", L"Name", theme.c_str(), iniPath.c_str());
}

static UINT ParseModifier(const std::wstring& str) {
    UINT mod = 0;
    std::wstring lower = str;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
    if (lower.find(L"ctrl") != std::wstring::npos || lower.find(L"control") != std::wstring::npos) {
        mod |= MOD_CONTROL;
    }
    if (lower.find(L"alt") != std::wstring::npos) {
        mod |= MOD_ALT;
    }
    if (lower.find(L"shift") != std::wstring::npos) {
        mod |= MOD_SHIFT;
    }
    if (lower.find(L"win") != std::wstring::npos || lower.find(L"windows") != std::wstring::npos) {
        mod |= MOD_WIN;
    }
    return mod;
}

static UINT ParseKey(const std::wstring& str) {
    std::wstring lower = str;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
    if (lower == L"space") return VK_SPACE;
    if (lower == L"tab") return VK_TAB;
    if (lower == L"enter" || lower == L"return") return VK_RETURN;
    if (lower == L"escape" || lower == L"esc") return VK_ESCAPE;
    if (lower.length() == 1) {
        wchar_t ch = lower[0];
        if (ch >= L'a' && ch <= L'z') {
            return 'A' + (ch - L'a');
        }
        if (ch >= L'0' && ch <= L'9') {
            return '0' + (ch - L'0');
        }
    }
    if (lower.length() >= 2 && lower[0] == L'f') {
        int num = _wtoi(lower.substr(1).c_str());
        if (num >= 1 && num <= 12) {
            return VK_F1 + (num - 1);
        }
    }
    return VK_SPACE;
}

void Config::LoadHotkey(UINT& modifiers, UINT& vk) {
    std::wstring iniPath = GetConfigDirectory() + L"\\settings.ini";

    wchar_t modBuf[128] = {};
    DWORD modLen = GetPrivateProfileStringW(L"Hotkey", L"Modifiers", L"", modBuf, _countof(modBuf), iniPath.c_str());
    if (modLen == 0) {
        modifiers = MOD_CONTROL;
        WritePrivateProfileStringW(L"Hotkey", L"Modifiers", L"Control", iniPath.c_str());
    } else {
        modifiers = ParseModifier(modBuf);
    }

    wchar_t keyBuf[128] = {};
    DWORD keyLen = GetPrivateProfileStringW(L"Hotkey", L"Key", L"", keyBuf, _countof(keyBuf), iniPath.c_str());
    if (keyLen == 0) {
        vk = VK_SPACE;
        WritePrivateProfileStringW(L"Hotkey", L"Key", L"Space", iniPath.c_str());
    } else {
        vk = ParseKey(keyBuf);
    }
}

void Config::SaveHotkey(UINT modifiers, UINT vk) {
    std::wstring iniPath = GetConfigDirectory() + L"\\settings.ini";

    std::wstring modStr;
    if (modifiers & MOD_CONTROL) modStr += L"Control+";
    if (modifiers & MOD_ALT) modStr += L"Alt+";
    if (modifiers & MOD_SHIFT) modStr += L"Shift+";
    if (modifiers & MOD_WIN) modStr += L"Win+";
    if (!modStr.empty() && modStr.back() == L'+') {
        modStr.pop_back();
    }
    if (modStr.empty()) modStr = L"None";

    std::wstring keyStr = L"Space";
    if (vk == VK_SPACE) keyStr = L"Space";
    else if (vk == VK_TAB) keyStr = L"Tab";
    else if (vk == VK_RETURN) keyStr = L"Enter";
    else if (vk == VK_ESCAPE) keyStr = L"Escape";
    else if (vk >= 'A' && vk <= 'Z') {
        keyStr = std::wstring(1, (wchar_t)vk);
    } else if (vk >= '0' && vk <= '9') {
        keyStr = std::wstring(1, (wchar_t)vk);
    } else if (vk >= VK_F1 && vk <= VK_F12) {
        keyStr = L"F" + std::to_wstring(vk - VK_F1 + 1);
    }

    WritePrivateProfileStringW(L"Hotkey", L"Modifiers", modStr.c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Hotkey", L"Key", keyStr.c_str(), iniPath.c_str());
}

void Config::LoadProfiles(std::vector<std::wstring>& profiles, std::wstring& activeProfile) {
    std::wstring iniPath = GetConfigDirectory() + L"\\settings.ini";

    wchar_t activeBuf[256] = {};
    GetPrivateProfileStringW(L"Profiles", L"Active", L"Default", activeBuf, _countof(activeBuf), iniPath.c_str());
    activeProfile = activeBuf;

    wchar_t listBuf[2048] = {};
    GetPrivateProfileStringW(L"Profiles", L"List", L"Default", listBuf, _countof(listBuf), iniPath.c_str());

    std::wstring listStr = listBuf;
    profiles.clear();
    std::wstringstream ss(listStr);
    std::wstring item;
    while (std::getline(ss, item, L',')) {
        if (!item.empty()) {
            profiles.push_back(item);
        }
    }

    if (profiles.empty()) {
        profiles.push_back(L"Default");
    }

    // Ensure activeProfile matches an entry in profiles (case-insensitively)
    bool foundActive = false;
    for (const auto& p : profiles) {
        if (_wcsicmp(p.c_str(), activeProfile.c_str()) == 0) {
            activeProfile = p;
            foundActive = true;
            break;
        }
    }
    if (!foundActive) {
        activeProfile = profiles[0];
    }
}

void Config::SaveProfiles(const std::vector<std::wstring>& profiles, const std::wstring& activeProfile) {
    std::wstring iniPath = GetConfigDirectory() + L"\\settings.ini";

    std::wstring listStr;
    for (size_t i = 0; i < profiles.size(); ++i) {
        listStr += profiles[i];
        if (i < profiles.size() - 1) {
            listStr += L",";
        }
    }

    WritePrivateProfileStringW(L"Profiles", L"Active", activeProfile.c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Profiles", L"List", listStr.c_str(), iniPath.c_str());
}

bool Config::GetStartWithWindows() {
    HKEY hKey;
    LONG res = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ, &hKey);
    if (res == ERROR_SUCCESS) {
        DWORD size = 0;
        res = RegQueryValueExW(hKey, L"QuickLauncher", nullptr, nullptr, nullptr, &size);
        RegCloseKey(hKey);
        return (res == ERROR_SUCCESS && size > 0);
    }
    return false;
}

void Config::SetStartWithWindows(bool enable) {
    HKEY hKey;
    LONG res = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_WRITE, &hKey);
    if (res == ERROR_SUCCESS) {
        if (enable) {
            std::wstring exePath = GetExecutablePath();
            std::wstring val = L"\"" + exePath + L"\"";
            RegSetValueExW(hKey, L"QuickLauncher", 0, REG_SZ, (const BYTE*)val.c_str(), (DWORD)((val.length() + 1) * sizeof(wchar_t)));
        } else {
            RegDeleteValueW(hKey, L"QuickLauncher");
        }
        RegCloseKey(hKey);
    }
}

bool Config::LoadPinnedState() {
    std::wstring iniPath = GetConfigDirectory() + L"\\settings.ini";
    return ReadIniInt(L"Window", L"Pinned", 0, iniPath) != 0;
}

void Config::SavePinnedState(bool pinned) {
    std::wstring iniPath = GetConfigDirectory() + L"\\settings.ini";
    WritePrivateProfileStringW(L"Window", L"Pinned", pinned ? L"1" : L"0", iniPath.c_str());
}

bool Config::LoadShowPath() {
    std::wstring iniPath = GetConfigDirectory() + L"\\settings.ini";
    return ReadIniInt(L"Window", L"ShowPath", 1, iniPath) != 0;
}

void Config::SaveShowPath(bool showPath) {
    std::wstring iniPath = GetConfigDirectory() + L"\\settings.ini";
    WritePrivateProfileStringW(L"Window", L"ShowPath", showPath ? L"1" : L"0", iniPath.c_str());
}

void Config::LoadClipboardSettings(bool& privateMode, int& expireDays, int& maxHistory, bool& clearOnExit, UINT& clipMod, UINT& clipVk) {
    std::wstring iniPath = GetConfigDirectory() + L"\\settings.ini";
    privateMode = GetPrivateProfileIntW(L"Clipboard", L"PrivateMode", 0, iniPath.c_str()) != 0;
    expireDays = (int)GetPrivateProfileIntW(L"Clipboard", L"ExpireDays", 7, iniPath.c_str());
    maxHistory = (int)GetPrivateProfileIntW(L"Clipboard", L"MaxHistory", 1000, iniPath.c_str());
    if (maxHistory < 50) maxHistory = 50;
    clearOnExit = GetPrivateProfileIntW(L"Clipboard", L"ClearOnExit", 0, iniPath.c_str()) != 0;
    clipMod = (UINT)GetPrivateProfileIntW(L"Clipboard", L"HotkeyMod", MOD_CONTROL | MOD_SHIFT, iniPath.c_str());
    clipVk = (UINT)GetPrivateProfileIntW(L"Clipboard", L"HotkeyVk", 'V', iniPath.c_str());
}

void Config::SaveClipboardSettings(bool privateMode, int expireDays, int maxHistory, bool clearOnExit, UINT clipMod, UINT clipVk) {
    std::wstring iniPath = GetConfigDirectory() + L"\\settings.ini";
    WritePrivateProfileStringW(L"Clipboard", L"PrivateMode", privateMode ? L"1" : L"0", iniPath.c_str());
    WritePrivateProfileStringW(L"Clipboard", L"ExpireDays", std::to_wstring(expireDays).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Clipboard", L"MaxHistory", std::to_wstring(maxHistory).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Clipboard", L"ClearOnExit", clearOnExit ? L"1" : L"0", iniPath.c_str());
    WritePrivateProfileStringW(L"Clipboard", L"HotkeyMod", std::to_wstring(clipMod).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Clipboard", L"HotkeyVk", std::to_wstring(clipVk).c_str(), iniPath.c_str());
}
