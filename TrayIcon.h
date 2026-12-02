#pragma once

#include <windows.h>
#include <shellapi.h>

#define WM_TRAYICON (WM_USER + 1)
#define ID_TRAY_OPEN 2001
#define ID_TRAY_RELOAD 2002
#define ID_TRAY_SETTINGS 2003
#define ID_TRAY_EXIT 2004
#define ID_TRAY_STARTUP 2005

class TrayIcon {
public:
    TrayIcon(HWND hwndOwner, UINT uID);
    ~TrayIcon();

    bool Create(HICON hIcon, const wchar_t* tooltip);
    bool Remove();
    void ShowContextMenu(int x, int y);

private:
    HWND m_hwndOwner;
    UINT m_uID;
    NOTIFYICONDATAW m_nid;
    bool m_added;
};
