#include "TrayIcon.h"
#include "Config.h"

TrayIcon::TrayIcon(HWND hwndOwner, UINT uID)
    : m_hwndOwner(hwndOwner), m_uID(uID), m_added(false) {
    ZeroMemory(&m_nid, sizeof(m_nid));
    m_nid.cbSize = sizeof(m_nid);
}

TrayIcon::~TrayIcon() {
    Remove();
}

bool TrayIcon::Create(HICON hIcon, const wchar_t* tooltip) {
    if (m_added) {
        Remove();
    }

    m_nid.hWnd = m_hwndOwner;
    m_nid.uID = m_uID;
    m_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    m_nid.uCallbackMessage = WM_TRAYICON;
    m_nid.hIcon = hIcon;

    if (tooltip) {
        wcsncpy_s(m_nid.szTip, tooltip, _TRUNCATE);
    }

    m_added = Shell_NotifyIconW(NIM_ADD, &m_nid) != FALSE;
    return m_added;
}

bool TrayIcon::Recreate() {
    m_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    m_added = Shell_NotifyIconW(NIM_ADD, &m_nid) != FALSE;
    return m_added;
}

bool TrayIcon::Remove() {
    if (!m_added) return false;
    m_added = !(Shell_NotifyIconW(NIM_DELETE, &m_nid));
    return !m_added;
}

void TrayIcon::ShowNotification(const wchar_t* title, const wchar_t* msg, DWORD flags) {
    if (!m_added) return;
    NOTIFYICONDATAW nid = m_nid;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = flags;
    if (title) {
        wcsncpy_s(nid.szInfoTitle, title, _TRUNCATE);
    }
    if (msg) {
        wcsncpy_s(nid.szInfo, msg, _TRUNCATE);
    }
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void TrayIcon::ShowContextMenu(int x, int y) {
    HMENU hMenu = CreatePopupMenu();
    if (hMenu) {
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, ID_TRAY_OPEN, L"Open Launcher");
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, ID_TRAY_RELOAD, L"Reload");
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, ID_TRAY_SETTINGS, L"Settings");
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, ID_TRAY_IMPORT_EXPORT, L"Import / Export...");

        bool showPath = Config::LoadShowPath();
        UINT showPathFlags = MF_BYPOSITION | MF_STRING | (showPath ? MF_CHECKED : MF_UNCHECKED);
        InsertMenuW(hMenu, -1, showPathFlags, ID_TRAY_SHOW_PATH, L"Show Paths on Cards");

        bool startWithWin = Config::GetStartWithWindows();
        UINT startupFlags = MF_BYPOSITION | MF_STRING | (startWithWin ? MF_CHECKED : MF_UNCHECKED);
        InsertMenuW(hMenu, -1, startupFlags, ID_TRAY_STARTUP, L"Start with Windows");

        InsertMenuW(hMenu, -1, MF_SEPARATOR, 0, nullptr);
        InsertMenuW(hMenu, -1, MF_BYPOSITION | MF_STRING, ID_TRAY_EXIT, L"Exit");

        // SetForegroundWindow + WM_NULL is required by TrackPopupMenu so clicking outside closes the menu reliably
        SetForegroundWindow(m_hwndOwner);
        TrackPopupMenu(hMenu, TPM_BOTTOMALIGN | TPM_LEFTALIGN, x, y, 0, m_hwndOwner, nullptr);
        PostMessageW(m_hwndOwner, WM_NULL, 0, 0);
        DestroyMenu(hMenu);
    }
}
