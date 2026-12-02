#include "Dialogs.h"
#include "DialogChrome.h"
#include <commctrl.h>

namespace {

struct BackupDialogState {
    DialogChrome chrome;
    const BackupData* snapshot = nullptr;
    BackupData loadedBackup;
    std::wstring loadedFilePath;
    bool hasLoadedBackup = false;
    bool isImportMode = false;
    BackupImportResult result;
};

void PopulateCategoryList(HWND hwnd, BackupDialogState* state) {
    HWND hwndList = GetDlgItem(hwnd, 407);
    if (!hwndList || !state) return;

    ListView_DeleteAllItems(hwndList);

    const std::vector<BackupCategory>* cats = state->isImportMode
        ? (state->hasLoadedBackup ? &state->loadedBackup.categories : nullptr)
        : (state->snapshot ? &state->snapshot->categories : nullptr);

    if (!cats) return;

    for (size_t i = 0; i < cats->size(); ++i) {
        const auto& cat = (*cats)[i];
        std::wstring label = cat.name + L"  (" + std::to_wstring(cat.items.size()) +
            (cat.items.size() == 1 ? L" item)" : L" items)");

        LVITEMW lvi = {};
        lvi.mask = LVIF_TEXT;
        lvi.iItem = (int)i;
        lvi.iSubItem = 0;
        lvi.pszText = const_cast<wchar_t*>(label.c_str());
        int row = ListView_InsertItem(hwndList, &lvi);
        if (row >= 0) {
            ListView_SetCheckState(hwndList, row, TRUE);
        }
    }
}

void UpdateBackupDialogModeUi(HWND hwnd, BackupDialogState* state) {
    if (!state) return;
    bool imp = state->isImportMode;

    EnableWindow(GetDlgItem(hwnd, 403), imp ? TRUE : FALSE);
    EnableWindow(GetDlgItem(hwnd, 408), imp ? TRUE : FALSE);

    if (!imp) {
        SetDlgItemTextW(hwnd, 409, L"Choose settings & categories below, then click Export.");
        EnableWindow(GetDlgItem(hwnd, 404), TRUE);
        SendMessageW(GetDlgItem(hwnd, 404), BM_SETCHECK, BST_CHECKED, 0);
        SetDlgItemTextW(hwnd, IDOK, L"Export to File...");
        EnableWindow(GetDlgItem(hwnd, IDOK), TRUE);
    } else {
        SetDlgItemTextW(hwnd, IDOK, L"Import Selected");
        if (state->hasLoadedBackup) {
            std::wstring info = L"Loaded: " + state->loadedFilePath;
            if (!state->loadedBackup.exportedAt.empty()) {
                info += L"  (" + state->loadedBackup.exportedAt + L")";
            }
            SetDlgItemTextW(hwnd, 409, info.c_str());
            EnableWindow(GetDlgItem(hwnd, 404), state->loadedBackup.hasSettings ? TRUE : FALSE);
            SendMessageW(GetDlgItem(hwnd, 404), BM_SETCHECK,
                state->loadedBackup.hasSettings ? BST_CHECKED : BST_UNCHECKED, 0);
            EnableWindow(GetDlgItem(hwnd, IDOK), TRUE);
        } else {
            SetDlgItemTextW(hwnd, 409, L"Click 'Choose File...' to load a QuickLauncher JSON backup.");
            EnableWindow(GetDlgItem(hwnd, 404), FALSE);
            SendMessageW(GetDlgItem(hwnd, 404), BM_SETCHECK, BST_UNCHECKED, 0);
            EnableWindow(GetDlgItem(hwnd, IDOK), FALSE);
        }
    }

    PopulateCategoryList(hwnd, state);
    InvalidateRect(GetDlgItem(hwnd, IDOK), nullptr, FALSE);
}

void SetAllCategoriesChecked(HWND hwnd, BOOL checked) {
    HWND hwndList = GetDlgItem(hwnd, 407);
    if (!hwndList) return;
    int count = ListView_GetItemCount(hwndList);
    for (int i = 0; i < count; ++i) {
        ListView_SetCheckState(hwndList, i, checked);
    }
}

void BrowseAndLoadBackup(HWND hwnd, BackupDialogState* state) {
    if (!state) return;
    wchar_t szFile[MAX_PATH] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = _countof(szFile);
    ofn.lpstrFilter = L"QuickLauncher Backup (*.json)\0*.json\0All Files (*.*)\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetOpenFileNameW(&ofn)) {
        BackupData parsed;
        std::wstring err;
        if (!BackupManager::LoadFromFile(szFile, parsed, err)) {
            MessageBoxW(hwnd, err.c_str(), L"Import Error", MB_OK | MB_ICONERROR);
            return;
        }
        state->loadedBackup = std::move(parsed);
        state->loadedFilePath = szFile;
        state->hasLoadedBackup = true;
        UpdateBackupDialogModeUi(hwnd, state);
    }
}

LRESULT CALLBACK BackupDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    BackupDialogState* state = nullptr;
    if (msg == WM_NCCREATE) {
        state = (BackupDialogState*)((CREATESTRUCTW*)lParam)->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)state);
    } else {
        state = (BackupDialogState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }

    switch (msg) {
        case WM_CREATE: {
            if (state) {
                auto S = [&](int px) { return ScalePx(px, state->chrome.dpi); };

                CreateDlgControl(hwnd, L"BUTTON", L"Action",
                    WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 0,
                    S(16), S(10), S(436), S(86), 0, state->chrome.hFontBold, true);

                HWND rExport = CreateDlgControl(hwnd, L"BUTTON", L"Export Settings & Categories",
                    WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 0,
                    S(32), S(34), S(210), S(24), 401, state->chrome.hFont, true);
                SendMessageW(rExport, BM_SETCHECK, BST_CHECKED, 0);

                CreateDlgControl(hwnd, L"BUTTON", L"Import from Backup",
                    WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | WS_TABSTOP, 0,
                    S(250), S(34), S(186), S(24), 402, state->chrome.hFont, true);

                CreateDlgControl(hwnd, L"STATIC", L"",
                    WS_CHILD | WS_VISIBLE | SS_LEFT | SS_PATHELLIPSIS, 0,
                    S(32), S(64), S(292), S(22), 409, state->chrome.hFont);

                CreateDlgControl(hwnd, L"BUTTON", L"Choose File...",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(332), S(59), S(106), S(28), 403, state->chrome.hFont);

                CreateDlgControl(hwnd, L"BUTTON", L"Select Data to Include",
                    WS_CHILD | WS_VISIBLE | BS_GROUPBOX, 0,
                    S(16), S(106), S(436), S(278), 0, state->chrome.hFontBold, true);

                CreateDlgControl(hwnd, L"BUTTON", L"Application Settings & Metadata (Theme, Size, Pin, Hotkey)",
                    WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, 0,
                    S(32), S(132), S(406), S(24), 404, state->chrome.hFont, true);

                CreateDlgControl(hwnd, L"STATIC", L"Categories & Shortcut Paths:",
                    WS_CHILD | WS_VISIBLE | SS_LEFT, 0,
                    S(32), S(166), S(220), S(22), 0, state->chrome.hFont);

                CreateDlgControl(hwnd, L"BUTTON", L"All",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(318), S(162), S(56), S(24), 405, state->chrome.hFont);

                CreateDlgControl(hwnd, L"BUTTON", L"None",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(382), S(162), S(56), S(24), 406, state->chrome.hFont);

                HWND hwndList = CreateDlgControl(hwnd, WC_LISTVIEWW, L"",
                    WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT | LVS_NOCOLUMNHEADER | LVS_SINGLESEL | WS_TABSTOP,
                    0, S(32), S(194), S(406), S(146), 407, state->chrome.hFont);

                ListView_SetExtendedListViewStyle(hwndList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);
                ListView_SetBkColor(hwndList, state->chrome.colors.editBg);
                ListView_SetTextBkColor(hwndList, state->chrome.colors.editBg);
                ListView_SetTextColor(hwndList, state->chrome.colors.editText);

                LVCOLUMNW lvc = {};
                lvc.mask = LVCF_WIDTH;
                lvc.cx = S(380);
                ListView_InsertColumn(hwndList, 0, &lvc);

                CreateDlgControl(hwnd, L"BUTTON", L"Replace existing categories/items (uncheck to merge)",
                    WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP, 0,
                    S(32), S(350), S(406), S(24), 408, state->chrome.hFont, true);

                CreateDlgControl(hwnd, L"BUTTON", L"Export to File...",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(212), S(398), S(136), S(32), IDOK, state->chrome.hFontBold);

                CreateDlgControl(hwnd, L"BUTTON", L"Close",
                    WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP, 0,
                    S(356), S(398), S(96), S(32), IDCANCEL, state->chrome.hFont);

                UpdateBackupDialogModeUi(hwnd, state);
            }
            return 0;
        }
        case WM_DRAWITEM:
            if (HandleDialogDrawItem((const DRAWITEMSTRUCT*)lParam, state ? &state->chrome : nullptr)) {
                return TRUE;
            }
            break;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            LRESULT res = HandleDialogCtlColor(msg, wParam, state ? &state->chrome : nullptr);
            if (res) return res;
            break;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (id == 401 && state) {
                state->isImportMode = false;
                UpdateBackupDialogModeUi(hwnd, state);
            } else if (id == 402 && state) {
                state->isImportMode = true;
                UpdateBackupDialogModeUi(hwnd, state);
                if (!state->hasLoadedBackup) {
                    BrowseAndLoadBackup(hwnd, state);
                }
            } else if (id == 403 && state) {
                BrowseAndLoadBackup(hwnd, state);
            } else if (id == 405) {
                SetAllCategoriesChecked(hwnd, TRUE);
            } else if (id == 406) {
                SetAllCategoriesChecked(hwnd, FALSE);
            } else if (id == IDOK && state) {
                bool includeSettings = SendMessageW(GetDlgItem(hwnd, 404), BM_GETCHECK, 0, 0) == BST_CHECKED;
                HWND hwndList = GetDlgItem(hwnd, 407);
                int count = hwndList ? ListView_GetItemCount(hwndList) : 0;

                if (!state->isImportMode) {
                    std::vector<std::wstring> selectedCats;
                    if (state->snapshot) {
                        for (int i = 0; i < count && (size_t)i < state->snapshot->categories.size(); ++i) {
                            if (ListView_GetCheckState(hwndList, i)) {
                                selectedCats.push_back(state->snapshot->categories[i].name);
                            }
                        }
                    }

                    if (!includeSettings && selectedCats.empty()) {
                        MessageBoxW(hwnd, L"Please select Settings and/or at least one Category to export.",
                            L"Nothing Selected", MB_OK | MB_ICONWARNING);
                        return 0;
                    }

                    wchar_t szFile[MAX_PATH] = L"QuickLauncher_Backup.json";
                    OPENFILENAMEW ofn = {};
                    ofn.lStructSize = sizeof(ofn);
                    ofn.hwndOwner = hwnd;
                    ofn.lpstrFile = szFile;
                    ofn.nMaxFile = _countof(szFile);
                    ofn.lpstrFilter = L"QuickLauncher Backup (*.json)\0*.json\0All Files (*.*)\0*.*\0";
                    ofn.lpstrDefExt = L"json";
                    ofn.nFilterIndex = 1;
                    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

                    if (GetSaveFileNameW(&ofn) && state->snapshot) {
                        std::wstring err;
                        if (BackupManager::ExportToFile(szFile, *state->snapshot, includeSettings, selectedCats, err)) {
                            MessageBoxW(hwnd, L"Backup exported successfully!", L"Export Complete", MB_OK | MB_ICONINFORMATION);
                        } else {
                            MessageBoxW(hwnd, err.c_str(), L"Export Failed", MB_OK | MB_ICONERROR);
                        }
                    }
                } else {
                    if (!state->hasLoadedBackup) return 0;

                    std::vector<BackupCategory> chosenCats;
                    for (int i = 0; i < count && (size_t)i < state->loadedBackup.categories.size(); ++i) {
                        if (ListView_GetCheckState(hwndList, i)) {
                            chosenCats.push_back(state->loadedBackup.categories[i]);
                        }
                    }

                    if (!includeSettings && chosenCats.empty()) {
                        MessageBoxW(hwnd, L"Please select Settings and/or at least one Category to import.",
                            L"Nothing Selected", MB_OK | MB_ICONWARNING);
                        return 0;
                    }

                    state->result.imported = true;
                    state->result.applySettings = includeSettings && state->loadedBackup.hasSettings;
                    state->result.replaceExisting = SendMessageW(GetDlgItem(hwnd, 408), BM_GETCHECK, 0, 0) == BST_CHECKED;
                    state->result.settings = state->loadedBackup.settings;
                    state->result.activeProfile = state->loadedBackup.activeProfile;
                    state->result.categories = std::move(chosenCats);
                    CloseModalWindow(hwnd);
                }
            } else if (id == IDCANCEL) {
                CloseModalWindow(hwnd);
            }
            return 0;
        }
        case WM_CLOSE:
            CloseModalWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

bool BackupDialog::Show(
    HWND hwndOwner,
    UINT dpi,
    const ThemeColors& colors,
    const BackupData& currentSnapshot,
    BackupImportResult& outResult
) {
    BackupDialogState state;
    InitDialogChrome(state.chrome, dpi, colors);
    state.snapshot = &currentSnapshot;
    state.isImportMode = false;

    RunModalDialog(
        hwndOwner,
        L"QuickLauncherBackupDialogClass",
        BackupDlgProc,
        L"Quick Launcher - Import & Export",
        ScalePx(484, dpi),
        ScalePx(484, dpi),
        state.chrome,
        &state
    );

    DestroyDialogChrome(state.chrome);

    if (state.result.imported) {
        outResult = std::move(state.result);
        return true;
    }
    return false;
}
