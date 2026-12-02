#pragma once

#include <windows.h>
#include <shellapi.h>

#define WM_TRAYICON (WM_USER + 1)
#define WM_RELOAD_HOTKEY (WM_APP + 1)

#define ID_TRAY_OPEN 2001
#define ID_TRAY_RELOAD 2002
#define ID_TRAY_SETTINGS 2003
#define ID_TRAY_EXIT 2004
#define ID_TRAY_STARTUP 2005
#define ID_TRAY_SHOW_PATH 2007
#define ID_TRAY_IMPORT_EXPORT 2008

class TrayIcon {
public:
    TrayIcon(HWND hwndOwner, UINT uID);
    ~TrayIcon();

    bool Create(HICON hIcon, const wchar_t* tooltip);
    bool Recreate();
    bool Remove();
    void ShowContextMenu(int x, int y);
    void ShowNotification(const wchar_t* title, const wchar_t* msg, DWORD flags = NIIF_WARNING);

private:
    HWND m_hwndOwner;
    UINT m_uID;
    NOTIFYICONDATAW m_nid;
    bool m_added;
};
