#include "Config.h"
#include <cstdio>
#include <iostream>
#include <algorithm>
#include <cwctype>
#include <sstream>

std::wstring Config::GetAppDirectory() {
    wchar_t buffer[MAX_PATH];
    GetModuleFileNameW(NULL, buffer, MAX_PATH);
    std::wstring::size_type pos = std::wstring(buffer).find_last_of(L"\\/");
    return std::wstring(buffer).substr(0, pos);
}

bool Config::PathExists(const std::wstring& path) {
    DWORD attrib = GetFileAttributesW(path.c_str());
    return (attrib != INVALID_FILE_ATTRIBUTES);
}

std::wstring ConvertToWString(const std::string& str) {
    if (str.empty()) return L"";
    int size_needed = MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), NULL, 0);
    std::wstring wstrTo(size_needed, 0);
    MultiByteToWideChar(CP_UTF8, 0, &str[0], (int)str.size(), &wstrTo[0], size_needed);
    return wstrTo;
}

std::vector<LauncherItem> Config::LoadLauncherItems() {
    std::vector<LauncherItem> items;
    std::wstring appDir = GetAppDirectory();
    std::wstring txtPath = appDir + L"\\launcher.txt";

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
        wchar_t line[1024];
        while (fgetws(line, 1024, f)) {
            std::wstring wline(line);
            while (!wline.empty() && (wline.back() == L'\n' || wline.back() == L'\r')) {
                wline.pop_back();
            }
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
    std::wstring appDir = GetAppDirectory();
    std::wstring txtPath = appDir + L"\\launcher.txt";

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

void Config::LoadSettings(int& x, int& y, int& w, int& h, std::wstring& theme) {
    std::wstring appDir = GetAppDirectory();
    std::wstring iniPath = appDir + L"\\settings.ini";

    // Set defaults
    x = CW_USEDEFAULT;
    y = CW_USEDEFAULT;
    w = 350;
    h = 500;
    theme = L"Dark";

    x = GetPrivateProfileIntW(L"Window", L"X", CW_USEDEFAULT, iniPath.c_str());
    y = GetPrivateProfileIntW(L"Window", L"Y", CW_USEDEFAULT, iniPath.c_str());
    w = GetPrivateProfileIntW(L"Window", L"Width", 350, iniPath.c_str());
    h = GetPrivateProfileIntW(L"Window", L"Height", 500, iniPath.c_str());

    wchar_t themeBuf[64];
    GetPrivateProfileStringW(L"Theme", L"Name", L"Dark", themeBuf, 64, iniPath.c_str());
    theme = themeBuf;
}

void Config::SaveSettings(int x, int y, int w, int h, const std::wstring& theme) {
    std::wstring appDir = GetAppDirectory();
    std::wstring iniPath = appDir + L"\\settings.ini";

    WritePrivateProfileStringW(L"Window", L"X", std::to_wstring(x).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Window", L"Y", std::to_wstring(y).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Window", L"Width", std::to_wstring(w).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Window", L"Height", std::to_wstring(h).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Theme", L"Name", theme.c_str(), iniPath.c_str());
}

UINT ParseModifier(const std::wstring& str) {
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

UINT ParseKey(const std::wstring& str) {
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
    return VK_SPACE; // Default fallback
}

void Config::LoadHotkey(UINT& modifiers, UINT& vk) {
    std::wstring appDir = GetAppDirectory();
    std::wstring iniPath = appDir + L"\\settings.ini";

    wchar_t modBuf[128];
    GetPrivateProfileStringW(L"Hotkey", L"Modifiers", L"Control", modBuf, 128, iniPath.c_str());
    modifiers = ParseModifier(modBuf);

    wchar_t keyBuf[128];
    GetPrivateProfileStringW(L"Hotkey", L"Key", L"Space", keyBuf, 128, iniPath.c_str());
    vk = ParseKey(keyBuf);

    // Write defaults to settings.ini if they don't exist
    FILE* f = nullptr;
    if (_wfopen_s(&f, iniPath.c_str(), L"r") != 0 || !f) {
        WritePrivateProfileStringW(L"Hotkey", L"Modifiers", L"Control", iniPath.c_str());
        WritePrivateProfileStringW(L"Hotkey", L"Key", L"Space", iniPath.c_str());
    } else {
        fclose(f);
    }
}

void Config::SaveHotkey(UINT modifiers, UINT vk) {
    std::wstring appDir = GetAppDirectory();
    std::wstring iniPath = appDir + L"\\settings.ini";

    std::wstring modStr = L"";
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
    std::wstring appDir = GetAppDirectory();
    std::wstring iniPath = appDir + L"\\settings.ini";

    wchar_t activeBuf[256];
    GetPrivateProfileStringW(L"Profiles", L"Active", L"Default", activeBuf, 256, iniPath.c_str());
    activeProfile = activeBuf;

    wchar_t listBuf[2048];
    GetPrivateProfileStringW(L"Profiles", L"List", L"Default", listBuf, 2048, iniPath.c_str());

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
}

void Config::SaveProfiles(const std::vector<std::wstring>& profiles, const std::wstring& activeProfile) {
    std::wstring appDir = GetAppDirectory();
    std::wstring iniPath = appDir + L"\\settings.ini";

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
        wchar_t value[MAX_PATH];
        DWORD size = sizeof(value);
        res = RegQueryValueExW(hKey, L"QuickLauncher", nullptr, nullptr, (LPBYTE)value, &size);
        RegCloseKey(hKey);
        return (res == ERROR_SUCCESS);
    }
    return false;
}

void Config::SetStartWithWindows(bool enable) {
    HKEY hKey;
    LONG res = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_WRITE, &hKey);
    if (res == ERROR_SUCCESS) {
        if (enable) {
            wchar_t buffer[MAX_PATH];
            GetModuleFileNameW(NULL, buffer, MAX_PATH);
            std::wstring val = L"\"" + std::wstring(buffer) + L"\"";
            RegSetValueExW(hKey, L"QuickLauncher", 0, REG_SZ, (const BYTE*)val.c_str(), (DWORD)((val.length() + 1) * sizeof(wchar_t)));
        } else {
            RegDeleteValueW(hKey, L"QuickLauncher");
        }
        RegCloseKey(hKey);
    }
}

bool Config::LoadPinnedState() {
    std::wstring appDir = GetAppDirectory();
    std::wstring iniPath = appDir + L"\\settings.ini";
    return GetPrivateProfileIntW(L"Window", L"Pinned", 0, iniPath.c_str()) != 0;
}

void Config::SavePinnedState(bool pinned) {
    std::wstring appDir = GetAppDirectory();
    std::wstring iniPath = appDir + L"\\settings.ini";
    WritePrivateProfileStringW(L"Window", L"Pinned", pinned ? L"1" : L"0", iniPath.c_str());
}

