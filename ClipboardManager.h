#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include <cstdint>

enum class ClipboardItemType {
    Text,
    RichText,
    Image,
    File
};

enum class ClipboardSortMode {
    Newest,
    Oldest,
    MostUsed
};

struct ClipboardEntry {
    uint64_t id = 0;
    uint64_t contentHash = 0;
    ClipboardItemType type = ClipboardItemType::Text;
    std::wstring title;        // Preview or custom name
    std::wstring textContent;  // Plain text (or joined file paths)
    std::string rtfContent;    // Raw RTF bytes if RichText
    std::wstring imagePath;    // Saved PNG path for Image
    int imageWidth = 0;
    int imageHeight = 0;
    size_t byteSize = 0;
    std::vector<std::wstring> filePaths;
    std::wstring sourceApp;
    uint64_t timestamp = 0;    // FILETIME 100ns ticks
    int useCount = 1;

    // P1: Organization
    bool pinned = false;
    int pinOrder = 0;
    bool favorite = false;
    std::wstring collection;
    bool manualCategory = false;
    std::vector<std::wstring> tags;
    std::wstring customName;
    bool isSensitive = false;
};

class ClipboardManager {
public:
    ClipboardManager();

    void Load();
    void Save() const;

    bool CaptureCurrentClipboard(HWND hwndOwner);
    bool RestoreToClipboard(HWND hwndOwner, size_t entryIndex);
    void ClearAll();
    void ClearHistoryKeepPinnedAndFavorites();

    const std::vector<ClipboardEntry>& GetEntries() const { return m_entries; }
    std::vector<size_t> Query(
        const std::wstring& search,
        ClipboardSortMode sortMode,
        size_t limit,
        const std::wstring& collectionFilter = L"",
        bool favoritesOnly = false,
        int typeFilter = -1
    ) const;

    // P1: Organization
    void TogglePin(size_t entryIndex);
    void ToggleFavorite(size_t entryIndex);
    void MovePinnedItem(size_t entryIndex, int delta);
    void SetCollection(size_t entryIndex, const std::wstring& collection);
    void SetCategory(size_t entryIndex, ClipboardItemType category);
    void AddTag(size_t entryIndex, const std::wstring& tag);
    void RemoveTag(size_t entryIndex, const std::wstring& tag);
    void RenameItem(size_t entryIndex, const std::wstring& newName);
    std::vector<std::wstring> GetCollections() const;
    void RenameCollection(const std::wstring& oldName, const std::wstring& newName);
    void DeleteCollection(const std::wstring& name);
    void BulkDelete(const std::vector<size_t>& entryIndices);
    bool BulkExport(const std::vector<size_t>& entryIndices, const std::wstring& outFilePath) const;

    void SetMaxHistory(size_t maxItems) { m_maxHistory = maxItems; }
    size_t GetMaxHistory() const { return m_maxHistory; }
    void SetIgnoreNextUpdate(bool ignore) { m_ignoreNextUpdate = ignore; }

    // P5: Privacy & Security
    void SetPrivateMode(bool enabled) { m_privateMode = enabled; }
    bool IsPrivateMode() const { return m_privateMode; }
    void SetExpirationDays(int days) { m_expirationDays = days; }
    int GetExpirationDays() const { return m_expirationDays; }
    void SetClearOnExit(bool enabled) { m_clearOnExit = enabled; }
    bool GetClearOnExit() const { return m_clearOnExit; }
    void PurgeExpired();
    static bool IsSensitiveContent(const std::wstring& text);

    // Helpers exposed for testing
    bool AddTextEntry(const std::wstring& text, const std::wstring& sourceApp, const std::string& rtf = "");
    bool AddFilesEntry(const std::vector<std::wstring>& files, const std::wstring& sourceApp);

private:
    std::vector<ClipboardEntry> m_entries;
    size_t m_maxHistory = 1000;
    uint64_t m_nextId = 1;
    bool m_ignoreNextUpdate = false;
    UINT m_cfRtf = 0;
    uint64_t m_lastImageCaptureTick = 0;
    bool m_privateMode = false;
    int m_expirationDays = 7;
    bool m_clearOnExit = false;

    static uint64_t ComputeHash(const void* data, size_t len);
    static uint64_t CurrentFileTimeTicks();
    static std::wstring GetForegroundAppName();
    static std::wstring MakePreviewTitle(const std::wstring& text);
    static std::wstring GetClipboardStorageDir();
    static std::wstring GetHistoryFilePath();
    void EnforceMaxHistory();
    bool SaveBitmapAsPng(HBITMAP hBitmap, const std::wstring& outPath, int& outW, int& outH, size_t& outBytes) const;
};
