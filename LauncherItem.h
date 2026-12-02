#pragma once

#include <windows.h>
#include <string>

struct LauncherItem {
    std::wstring title;
    std::wstring path;
    std::wstring profile;
    HICON hIcon = nullptr;
    bool iconLoaded = false;
    bool pathMissing = false;
    bool pinned = false;
    int launchCount = 0;
};
