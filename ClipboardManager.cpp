#include "ClipboardManager.h"
#include "Config.h"
#include <gdiplus.h>
#include <shlobj.h>
#include <shellapi.h>
#include <algorithm>
#include <cwctype>
#include <cstdio>

namespace {

std::string WideToUtf8(const std::wstring& ws) {
    if (ws.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, ws.data(), (int)ws.size(), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), (int)ws.size(), &out[0], len, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &out[0], len);
    return out;
}

std::string Base64Encode(const std::string& data) {
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);
    int val = 0, valb = -6;
    for (unsigned char c : data) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            out.push_back(tbl[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) out.push_back(tbl[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

std::string Base64Decode(const std::string& in) {
    static int T[256];
    static bool init = false;
    if (!init) {
        for (int i = 0; i < 256; ++i) T[i] = -1;
        for (int i = 0; i < 64; ++i) {
            T[(unsigned char)"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"[i]] = i;
        }
        init = true;
    }
    std::string out;
    int val = 0, valb = -8;
    for (unsigned char c : in) {
        if (T[c] == -1) break;
        val = (val << 6) + T[c];
        valb += 6;
        if (valb >= 0) {
            out.push_back((char)((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out;
}

bool GetEncoderClsid(const wchar_t* format, CLSID* pClsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return false;
    std::vector<BYTE> buf(size);
    auto* pInfo = (Gdiplus::ImageCodecInfo*)buf.data();
    Gdiplus::GetImageEncoders(num, size, pInfo);
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(pInfo[i].MimeType, format) == 0) {
            *pClsid = pInfo[i].Clsid;
            return true;
        }
    }
    return false;
}

} // namespace

ClipboardManager::ClipboardManager() {
    m_cfRtf = RegisterClipboardFormatW(L"Rich Text Format");
}

uint64_t ClipboardManager::ComputeHash(const void* data, size_t len) {
    const uint8_t* bytes = (const uint8_t*)data;
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= bytes[i];
        h *= 1099511628211ULL;
    }
    return h;
}

uint64_t ClipboardManager::CurrentFileTimeTicks() {
    FILETIME ft = {};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER uli = {};
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    return uli.QuadPart;
}

std::wstring ClipboardManager::GetForegroundAppName() {
    HWND hwnd = GetForegroundWindow();
    if (!hwnd) return L"";
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid) return L"";
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return L"";
    wchar_t path[MAX_PATH] = {};
    DWORD sz = _countof(path);
    std::wstring name;
    if (QueryFullProcessImageNameW(hProc, 0, path, &sz)) {
        std::wstring full(path, sz);
        size_t pos = full.find_last_of(L"\\/");
        name = (pos == std::wstring::npos) ? full : full.substr(pos + 1);
    }
    CloseHandle(hProc);
    return name;
}

std::wstring ClipboardManager::MakePreviewTitle(const std::wstring& text) {
    std::wstring out;
    out.reserve(80);
    bool prevSpace = true;
    for (wchar_t ch : text) {
        if (ch == L'\r' || ch == L'\n' || ch == L'\t' || ch == L' ') {
            if (!prevSpace) {
                out.push_back(L' ');
                prevSpace = true;
            }
        } else {
            out.push_back(ch);
            prevSpace = false;
        }
        if (out.size() >= 80) break;
    }
    while (!out.empty() && out.back() == L' ') out.pop_back();
    return out.empty() ? L"(Empty)" : out;
}

std::wstring ClipboardManager::GetClipboardStorageDir() {
    wchar_t appDataPath[MAX_PATH] = {};
    std::wstring baseDir = L".";
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appDataPath))) {
        baseDir = std::wstring(appDataPath) + L"\\QuickLaunch";
        CreateDirectoryW(baseDir.c_str(), nullptr);
    }
    std::wstring imgDir = baseDir + L"\\clipboard_images";
    CreateDirectoryW(imgDir.c_str(), nullptr);
    return imgDir;
}

std::wstring ClipboardManager::GetHistoryFilePath() {
    wchar_t appDataPath[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appDataPath))) {
        std::wstring dir = std::wstring(appDataPath) + L"\\QuickLaunch";
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir + L"\\clipboard_history.dat";
    }
    return L"clipboard_history.dat";
}

void ClipboardManager::EnforceMaxHistory() {
    if (m_entries.size() <= m_maxHistory) return;
    while (m_entries.size() > m_maxHistory) {
        const auto& last = m_entries.back();
        if (last.type == ClipboardItemType::Image && !last.imagePath.empty()) {
            DeleteFileW(last.imagePath.c_str());
        }
        m_entries.pop_back();
    }
}

bool ClipboardManager::AddTextEntry(const std::wstring& text, const std::wstring& sourceApp, const std::string& rtf) {
    if (text.empty()) return false;
    uint64_t hash = ComputeHash(text.data(), text.size() * sizeof(wchar_t));
    ClipboardItemType type = rtf.empty() ? ClipboardItemType::Text : ClipboardItemType::RichText;

    for (size_t i = 0; i < m_entries.size(); ++i) {
        if ((m_entries[i].type == ClipboardItemType::Text || m_entries[i].type == ClipboardItemType::RichText) &&
            m_entries[i].contentHash == hash &&
            m_entries[i].textContent == text) {
            m_entries[i].timestamp = CurrentFileTimeTicks();
            m_entries[i].useCount++;
            if (!rtf.empty()) {
                m_entries[i].rtfContent = rtf;
                m_entries[i].type = ClipboardItemType::RichText;
            }
            if (i != 0) {
                ClipboardEntry moved = std::move(m_entries[i]);
                m_entries.erase(m_entries.begin() + i);
                m_entries.insert(m_entries.begin(), std::move(moved));
            }
            Save();
            return true;
        }
    }

    ClipboardEntry entry;
    entry.id = m_nextId++;
    entry.contentHash = hash;
    entry.type = type;
    entry.title = MakePreviewTitle(text);
    entry.textContent = text;
    entry.rtfContent = rtf;
    entry.byteSize = text.size() * sizeof(wchar_t) + rtf.size();
    entry.sourceApp = sourceApp;
    entry.timestamp = CurrentFileTimeTicks();
    entry.useCount = 1;

    m_entries.insert(m_entries.begin(), std::move(entry));
    EnforceMaxHistory();
    Save();
    return true;
}

bool ClipboardManager::AddFilesEntry(const std::vector<std::wstring>& files, const std::wstring& sourceApp) {
    if (files.empty()) return false;
    std::wstring joined;
    for (size_t i = 0; i < files.size(); ++i) {
        if (i > 0) joined += L"\n";
        joined += files[i];
    }
    uint64_t hash = ComputeHash(joined.data(), joined.size() * sizeof(wchar_t));

    for (size_t i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i].type == ClipboardItemType::File && m_entries[i].contentHash == hash) {
            m_entries[i].timestamp = CurrentFileTimeTicks();
            m_entries[i].useCount++;
            if (i != 0) {
                ClipboardEntry moved = std::move(m_entries[i]);
                m_entries.erase(m_entries.begin() + i);
                m_entries.insert(m_entries.begin(), std::move(moved));
            }
            Save();
            return true;
        }
    }

    ClipboardEntry entry;
    entry.id = m_nextId++;
    entry.contentHash = hash;
    entry.type = ClipboardItemType::File;
    entry.filePaths = files;
    entry.textContent = joined;
    if (files.size() == 1) {
        size_t pos = files[0].find_last_of(L"\\/");
        entry.title = (pos == std::wstring::npos) ? files[0] : files[0].substr(pos + 1);
    } else {
        entry.title = std::to_wstring(files.size()) + L" files copied";
    }
    entry.sourceApp = sourceApp;
    entry.timestamp = CurrentFileTimeTicks();
    entry.useCount = 1;

    m_entries.insert(m_entries.begin(), std::move(entry));
    EnforceMaxHistory();
    Save();
    return true;
}

bool ClipboardManager::SaveBitmapAsPng(HBITMAP hBitmap, const std::wstring& outPath, int& outW, int& outH, size_t& outBytes) const {
    if (!hBitmap) return false;
    Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromHBITMAP(hBitmap, nullptr);
    if (!bmp) return false;

    outW = (int)bmp->GetWidth();
    outH = (int)bmp->GetHeight();

    CLSID pngClsid = {};
    bool ok = false;
    if (GetEncoderClsid(L"image/png", &pngClsid)) {
        if (bmp->Save(outPath.c_str(), &pngClsid, nullptr) == Gdiplus::Ok) {
            WIN32_FILE_ATTRIBUTE_DATA fad = {};
            if (GetFileAttributesExW(outPath.c_str(), GetFileExInfoStandard, &fad)) {
                outBytes = (size_t)fad.nFileSizeLow;
            }
            ok = true;
        }
    }
    delete bmp;
    return ok;
}

bool ClipboardManager::CaptureCurrentClipboard(HWND hwndOwner) {
    if (m_privateMode) return false;
    if (m_ignoreNextUpdate) {
        m_ignoreNextUpdate = false;
        return false;
    }

    if (!OpenClipboard(hwndOwner)) {
        return false;
    }

    std::wstring srcApp = GetForegroundAppName();
    bool captured = false;

    if (IsClipboardFormatAvailable(CF_HDROP)) {
        HANDLE hDrop = GetClipboardData(CF_HDROP);
        if (hDrop) {
            HDROP drop = (HDROP)GlobalLock(hDrop);
            if (drop) {
                UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
                std::vector<std::wstring> files;
                for (UINT i = 0; i < count; ++i) {
                    UINT len = DragQueryFileW(drop, i, nullptr, 0);
                    if (len > 0) {
                        std::wstring p(len + 1, L'\0');
                        if (DragQueryFileW(drop, i, &p[0], len + 1)) {
                            p.resize(len);
                            files.push_back(std::move(p));
                        }
                    }
                }
                GlobalUnlock(hDrop);
                CloseClipboard();
                return AddFilesEntry(files, srcApp);
            }
        }
    } else if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        HANDLE hText = GetClipboardData(CF_UNICODETEXT);
        std::wstring text;
        if (hText) {
            const wchar_t* ptr = (const wchar_t*)GlobalLock(hText);
            if (ptr) {
                text = ptr;
                GlobalUnlock(hText);
            }
        }
        std::string rtf;
        if (m_cfRtf && IsClipboardFormatAvailable(m_cfRtf)) {
            HANDLE hRtf = GetClipboardData(m_cfRtf);
            if (hRtf) {
                const char* rptr = (const char*)GlobalLock(hRtf);
                if (rptr) {
                    rtf = rptr;
                    GlobalUnlock(hRtf);
                }
            }
        }
        CloseClipboard();
        return AddTextEntry(text, srcApp, rtf);
    } else if (IsClipboardFormatAvailable(CF_BITMAP)) {
        uint64_t nowTick = GetTickCount64();
        if (nowTick - m_lastImageCaptureTick < 1500) {
            CloseClipboard();
            return false;
        }
        HBITMAP hBmp = (HBITMAP)GetClipboardData(CF_BITMAP);
        if (hBmp) {
            uint64_t id = m_nextId++;
            std::wstring imgPath = GetClipboardStorageDir() + L"\\clip_" + std::to_wstring(id) + L".png";
            int w = 0, h = 0;
            size_t bytes = 0;
            if (SaveBitmapAsPng(hBmp, imgPath, w, h, bytes)) {
                m_lastImageCaptureTick = GetTickCount64();
                ClipboardEntry entry;
                entry.id = id;
                entry.contentHash = ComputeHash(&bytes, sizeof(bytes)) ^ ((uint64_t)w << 32) ^ (uint64_t)h;
                entry.type = ClipboardItemType::Image;
                entry.title = L"Image (" + std::to_wstring(w) + L" x " + std::to_wstring(h) + L")";
                entry.imagePath = imgPath;
                entry.imageWidth = w;
                entry.imageHeight = h;
                entry.byteSize = bytes;
                entry.sourceApp = srcApp;
                entry.timestamp = CurrentFileTimeTicks();
                entry.useCount = 1;
                m_entries.insert(m_entries.begin(), std::move(entry));
                EnforceMaxHistory();
                Save();
                captured = true;
            }
        }
    }

    CloseClipboard();
    return captured;
}

bool ClipboardManager::RestoreToClipboard(HWND hwndOwner, size_t entryIndex) {
    if (entryIndex >= m_entries.size()) return false;
    ClipboardEntry& entry = m_entries[entryIndex];

    m_ignoreNextUpdate = true;
    if (!OpenClipboard(hwndOwner)) {
        m_ignoreNextUpdate = false;
        return false;
    }
    EmptyClipboard();

    bool ok = false;
    if (entry.type == ClipboardItemType::Text || entry.type == ClipboardItemType::RichText) {
        size_t bytes = (entry.textContent.size() + 1) * sizeof(wchar_t);
        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (hMem) {
            void* dst = GlobalLock(hMem);
            if (dst) {
                memcpy(dst, entry.textContent.c_str(), bytes);
                GlobalUnlock(hMem);
                SetClipboardData(CF_UNICODETEXT, hMem);
                ok = true;
            } else {
                GlobalFree(hMem);
            }
        }
        if (entry.type == ClipboardItemType::RichText && !entry.rtfContent.empty() && m_cfRtf) {
            size_t rbytes = entry.rtfContent.size() + 1;
            HGLOBAL hRtf = GlobalAlloc(GMEM_MOVEABLE, rbytes);
            if (hRtf) {
                void* rdst = GlobalLock(hRtf);
                if (rdst) {
                    memcpy(rdst, entry.rtfContent.c_str(), rbytes);
                    GlobalUnlock(hRtf);
                    SetClipboardData(m_cfRtf, hRtf);
                } else {
                    GlobalFree(hRtf);
                }
            }
        }
    } else if (entry.type == ClipboardItemType::Image && !entry.imagePath.empty()) {
        Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromFile(entry.imagePath.c_str());
        if (bmp) {
            HBITMAP hBmp = nullptr;
            if (bmp->GetHBITMAP(Gdiplus::Color(255, 255, 255), &hBmp) == Gdiplus::Ok && hBmp) {
                SetClipboardData(CF_BITMAP, hBmp);
                ok = true;
            }
            delete bmp;
        }
    } else if (entry.type == ClipboardItemType::File && !entry.filePaths.empty()) {
        size_t totalChars = 1; // final double-null
        for (const auto& p : entry.filePaths) totalChars += p.size() + 1;
        size_t totalBytes = sizeof(DROPFILES) + totalChars * sizeof(wchar_t);
        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, totalBytes);
        if (hMem) {
            DROPFILES* df = (DROPFILES*)GlobalLock(hMem);
            if (df) {
                df->pFiles = sizeof(DROPFILES);
                df->fWide = TRUE;
                wchar_t* dst = (wchar_t*)((BYTE*)df + sizeof(DROPFILES));
                for (const auto& p : entry.filePaths) {
                    memcpy(dst, p.c_str(), (p.size() + 1) * sizeof(wchar_t));
                    dst += p.size() + 1;
                }
                GlobalUnlock(hMem);
                SetClipboardData(CF_HDROP, hMem);
                ok = true;
            } else {
                GlobalFree(hMem);
            }
        }
    }

    CloseClipboard();
    if (ok) {
        entry.useCount++;
        entry.timestamp = CurrentFileTimeTicks();
        Save();
    } else {
        m_ignoreNextUpdate = false;
    }
    return ok;
}

void ClipboardManager::ClearAll() {
    for (const auto& e : m_entries) {
        if (e.type == ClipboardItemType::Image && !e.imagePath.empty()) {
            DeleteFileW(e.imagePath.c_str());
        }
    }
    m_entries.clear();
    Save();
}

std::vector<size_t> ClipboardManager::Query(
    const std::wstring& search,
    ClipboardSortMode sortMode,
    size_t limit,
    const std::wstring& collectionFilter,
    bool favoritesOnly,
    int typeFilter
) const {
    auto toLower = [](std::wstring s) {
        for (wchar_t& c : s) c = (wchar_t)std::towlower(c);
        return s;
    };
    std::wstring qLower = toLower(search);
    std::wstring colLower = toLower(collectionFilter);

    std::vector<size_t> indices;
    indices.reserve(m_entries.size());

    for (size_t i = 0; i < m_entries.size(); ++i) {
        const auto& e = m_entries[i];
        if (favoritesOnly && !e.favorite) continue;
        if (!colLower.empty() && toLower(e.collection) != colLower) continue;
        if (typeFilter == 0 && e.type != ClipboardItemType::Text && e.type != ClipboardItemType::RichText) continue;
        if (typeFilter == 2) {
            bool isImg = (e.type == ClipboardItemType::Image);
            if (!isImg && e.type == ClipboardItemType::File) {
                for (const auto& fp : e.filePaths) {
                    size_t dot = fp.find_last_of(L'.');
                    if (dot != std::wstring::npos) {
                        std::wstring ext = fp.substr(dot);
                        if (_wcsicmp(ext.c_str(), L".png") == 0 || _wcsicmp(ext.c_str(), L".jpg") == 0 ||
                            _wcsicmp(ext.c_str(), L".jpeg") == 0 || _wcsicmp(ext.c_str(), L".bmp") == 0 ||
                            _wcsicmp(ext.c_str(), L".gif") == 0 || _wcsicmp(ext.c_str(), L".webp") == 0) {
                            isImg = true;
                            break;
                        }
                    }
                }
            }
            if (!isImg) continue;
        }
        if (typeFilter == 3 && e.type != ClipboardItemType::File) continue;

        if (qLower.empty()) {
            indices.push_back(i);
            continue;
        }
        bool matched = toLower(e.title).find(qLower) != std::wstring::npos ||
                       toLower(e.customName).find(qLower) != std::wstring::npos ||
                       toLower(e.textContent).find(qLower) != std::wstring::npos ||
                       toLower(e.sourceApp).find(qLower) != std::wstring::npos ||
                       toLower(e.collection).find(qLower) != std::wstring::npos;
        if (!matched) {
            for (const auto& t : e.tags) {
                if (toLower(t).find(qLower) != std::wstring::npos) {
                    matched = true;
                    break;
                }
            }
        }
        if (matched) {
            indices.push_back(i);
        }
    }

    std::sort(indices.begin(), indices.end(), [&](size_t a, size_t b) {
        const auto& ea = m_entries[a];
        const auto& eb = m_entries[b];
        if (ea.pinned != eb.pinned) return ea.pinned > eb.pinned;
        if (ea.pinned && eb.pinned) {
            if (ea.pinOrder != eb.pinOrder) return ea.pinOrder < eb.pinOrder;
        }
        if (sortMode == ClipboardSortMode::Oldest) {
            if (ea.timestamp != eb.timestamp) return ea.timestamp < eb.timestamp;
            return ea.id < eb.id;
        }
        if (sortMode == ClipboardSortMode::MostUsed) {
            if (ea.useCount != eb.useCount) return ea.useCount > eb.useCount;
        }
        if (ea.timestamp != eb.timestamp) return ea.timestamp > eb.timestamp;
        return ea.id > eb.id;
    });

    if (limit > 0 && indices.size() > limit) {
        indices.resize(limit);
    }
    return indices;
}

void ClipboardManager::Save() const {
    std::wstring path = GetHistoryFilePath();
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"w, ccs=UTF-8") != 0 || !f) return;

    for (const auto& e : m_entries) {
        std::string textB64 = Base64Encode(WideToUtf8(e.textContent));
        std::string rtfB64 = Base64Encode(e.rtfContent);
        std::string imgB64 = Base64Encode(WideToUtf8(e.imagePath));
        std::string appB64 = Base64Encode(WideToUtf8(e.sourceApp));
        std::string titleB64 = Base64Encode(WideToUtf8(e.title));
        std::string colB64 = Base64Encode(WideToUtf8(e.collection));
        std::wstring joinedTags;
        for (size_t ti = 0; ti < e.tags.size(); ++ti) {
            if (ti > 0) joinedTags += L"\n";
            joinedTags += e.tags[ti];
        }
        std::string tagsB64 = Base64Encode(WideToUtf8(joinedTags));
        std::string customNameB64 = Base64Encode(WideToUtf8(e.customName));

        fwprintf(f, L"%llu|%llu|%d|%d|%d|%zu|%llu|%d|%hs|%hs|%hs|%hs|%hs|%d|%d|%d|%hs|%d|%hs|%hs\n",
            (unsigned long long)e.id,
            (unsigned long long)e.contentHash,
            (int)e.type,
            e.imageWidth,
            e.imageHeight,
            e.byteSize,
            (unsigned long long)e.timestamp,
            e.useCount,
            titleB64.c_str(),
            textB64.c_str(),
            rtfB64.c_str(),
            imgB64.c_str(),
            appB64.c_str(),
            e.pinned ? 1 : 0,
            e.pinOrder,
            e.favorite ? 1 : 0,
            colB64.c_str(),
            e.manualCategory ? 1 : 0,
            tagsB64.c_str(),
            customNameB64.c_str()
        );
    }
    fclose(f);
}

void ClipboardManager::Load() {
    m_entries.clear();
    std::wstring path = GetHistoryFilePath();
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"r, ccs=UTF-8") != 0 || !f) return;

    std::wstring line;
    wchar_t chunk[2048];
    while (fgetws(chunk, _countof(chunk), f)) {
        line += chunk;
        if (!line.empty() && line.back() == L'\n') {
            while (!line.empty() && (line.back() == L'\n' || line.back() == L'\r')) line.pop_back();
            if (!line.empty()) {
                std::vector<std::string> cols;
                std::string u8 = WideToUtf8(line);
                size_t start = 0;
                for (;;) {
                    size_t pos = u8.find('|', start);
                    if (pos == std::string::npos) {
                        cols.push_back(u8.substr(start));
                        break;
                    }
                    cols.push_back(u8.substr(start, pos - start));
                    start = pos + 1;
                }
                if (cols.size() >= 13) {
                    ClipboardEntry e;
                    e.id = std::strtoull(cols[0].c_str(), nullptr, 10);
                    e.contentHash = std::strtoull(cols[1].c_str(), nullptr, 10);
                    e.type = (ClipboardItemType)std::atoi(cols[2].c_str());
                    e.imageWidth = std::atoi(cols[3].c_str());
                    e.imageHeight = std::atoi(cols[4].c_str());
                    e.byteSize = (size_t)std::strtoull(cols[5].c_str(), nullptr, 10);
                    e.timestamp = std::strtoull(cols[6].c_str(), nullptr, 10);
                    e.useCount = std::atoi(cols[7].c_str());
                    e.title = Utf8ToWide(Base64Decode(cols[8]));
                    e.textContent = Utf8ToWide(Base64Decode(cols[9]));
                    e.rtfContent = Base64Decode(cols[10]);
                    e.imagePath = Utf8ToWide(Base64Decode(cols[11]));
                    e.sourceApp = Utf8ToWide(Base64Decode(cols[12]));
                    if (cols.size() >= 20) {
                        e.pinned = std::atoi(cols[13].c_str()) != 0;
                        e.pinOrder = std::atoi(cols[14].c_str());
                        e.favorite = std::atoi(cols[15].c_str()) != 0;
                        e.collection = Utf8ToWide(Base64Decode(cols[16]));
                        e.manualCategory = std::atoi(cols[17].c_str()) != 0;
                        std::wstring joinedTags = Utf8ToWide(Base64Decode(cols[18]));
                        if (!joinedTags.empty()) {
                            size_t ts = 0;
                            for (;;) {
                                size_t tp = joinedTags.find(L'\n', ts);
                                if (tp == std::wstring::npos) {
                                    e.tags.push_back(joinedTags.substr(ts));
                                    break;
                                }
                                e.tags.push_back(joinedTags.substr(ts, tp - ts));
                                ts = tp + 1;
                            }
                        }
                        e.customName = Utf8ToWide(Base64Decode(cols[19]));
                    }

                    if (e.type == ClipboardItemType::File && !e.textContent.empty()) {
                        size_t s = 0;
                        for (;;) {
                            size_t p = e.textContent.find(L'\n', s);
                            if (p == std::wstring::npos) {
                                e.filePaths.push_back(e.textContent.substr(s));
                                break;
                            }
                            e.filePaths.push_back(e.textContent.substr(s, p - s));
                            s = p + 1;
                        }
                    }

                    e.isSensitive = IsSensitiveContent(e.textContent);
                    if (e.id >= m_nextId) m_nextId = e.id + 1;
                    m_entries.push_back(std::move(e));
                }
            }
            line.clear();
        }
    }
    fclose(f);
}

void ClipboardManager::TogglePin(size_t entryIndex) {
    if (entryIndex >= m_entries.size()) return;
    auto& e = m_entries[entryIndex];
    e.pinned = !e.pinned;
    if (e.pinned) {
        int maxOrder = 0;
        for (const auto& item : m_entries) {
            if (item.pinned && item.pinOrder > maxOrder) maxOrder = item.pinOrder;
        }
        e.pinOrder = maxOrder + 1;
    } else {
        e.pinOrder = 0;
    }
    Save();
}

void ClipboardManager::ToggleFavorite(size_t entryIndex) {
    if (entryIndex >= m_entries.size()) return;
    m_entries[entryIndex].favorite = !m_entries[entryIndex].favorite;
    Save();
}

void ClipboardManager::MovePinnedItem(size_t entryIndex, int delta) {
    if (entryIndex >= m_entries.size() || !m_entries[entryIndex].pinned || delta == 0) return;
    std::vector<size_t> pinnedIndices;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i].pinned) pinnedIndices.push_back(i);
    }
    std::sort(pinnedIndices.begin(), pinnedIndices.end(), [&](size_t a, size_t b) {
        if (m_entries[a].pinOrder != m_entries[b].pinOrder) {
            return m_entries[a].pinOrder < m_entries[b].pinOrder;
        }
        return m_entries[a].id < m_entries[b].id;
    });
    auto it = std::find(pinnedIndices.begin(), pinnedIndices.end(), entryIndex);
    if (it == pinnedIndices.end()) return;
    size_t pos = (size_t)(it - pinnedIndices.begin());
    int targetPos = (int)pos + delta;
    if (targetPos < 0 || targetPos >= (int)pinnedIndices.size()) return;
    std::swap(pinnedIndices[pos], pinnedIndices[(size_t)targetPos]);
    for (size_t i = 0; i < pinnedIndices.size(); ++i) {
        m_entries[pinnedIndices[i]].pinOrder = (int)i + 1;
    }
    Save();
}

void ClipboardManager::SetCollection(size_t entryIndex, const std::wstring& collection) {
    if (entryIndex >= m_entries.size()) return;
    m_entries[entryIndex].collection = collection;
    Save();
}

void ClipboardManager::SetCategory(size_t entryIndex, ClipboardItemType category) {
    if (entryIndex >= m_entries.size()) return;
    m_entries[entryIndex].type = category;
    m_entries[entryIndex].manualCategory = true;
    Save();
}

void ClipboardManager::AddTag(size_t entryIndex, const std::wstring& tag) {
    if (entryIndex >= m_entries.size() || tag.empty()) return;
    auto& tags = m_entries[entryIndex].tags;
    for (const auto& t : tags) {
        if (_wcsicmp(t.c_str(), tag.c_str()) == 0) return;
    }
    tags.push_back(tag);
    Save();
}

void ClipboardManager::RemoveTag(size_t entryIndex, const std::wstring& tag) {
    if (entryIndex >= m_entries.size()) return;
    auto& tags = m_entries[entryIndex].tags;
    tags.erase(std::remove_if(tags.begin(), tags.end(), [&](const std::wstring& t) {
        return _wcsicmp(t.c_str(), tag.c_str()) == 0;
    }), tags.end());
    Save();
}

void ClipboardManager::RenameItem(size_t entryIndex, const std::wstring& newName) {
    if (entryIndex >= m_entries.size()) return;
    m_entries[entryIndex].customName = newName;
    Save();
}

std::vector<std::wstring> ClipboardManager::GetCollections() const {
    std::vector<std::wstring> cols;
    for (const auto& e : m_entries) {
        if (e.collection.empty()) continue;
        bool exists = false;
        for (const auto& c : cols) {
            if (_wcsicmp(c.c_str(), e.collection.c_str()) == 0) {
                exists = true;
                break;
            }
        }
        if (!exists) cols.push_back(e.collection);
    }
    std::sort(cols.begin(), cols.end());
    return cols;
}

void ClipboardManager::BulkDelete(const std::vector<size_t>& entryIndices) {
    if (entryIndices.empty()) return;
    std::vector<size_t> sorted = entryIndices;
    std::sort(sorted.rbegin(), sorted.rend());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    for (size_t idx : sorted) {
        if (idx < m_entries.size()) {
            if (m_entries[idx].type == ClipboardItemType::Image && !m_entries[idx].imagePath.empty()) {
                DeleteFileW(m_entries[idx].imagePath.c_str());
            }
            m_entries.erase(m_entries.begin() + idx);
        }
    }
    Save();
}

bool ClipboardManager::BulkExport(const std::vector<size_t>& entryIndices, const std::wstring& outFilePath) const {
    if (entryIndices.empty() || outFilePath.empty()) return false;
    FILE* f = nullptr;
    if (_wfopen_s(&f, outFilePath.c_str(), L"w, ccs=UTF-8") != 0 || !f) return false;
    for (size_t idx : entryIndices) {
        if (idx >= m_entries.size()) continue;
        const auto& e = m_entries[idx];
        const std::wstring& name = e.customName.empty() ? e.title : e.customName;
        fwprintf(f, L"=== %s ===\n%s\n\n", name.c_str(), e.textContent.c_str());
    }
    fclose(f);
    return true;
}

void ClipboardManager::ClearHistoryKeepPinnedAndFavorites() {
    m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(), [](const ClipboardEntry& e) {
        if (e.pinned || e.favorite) return false;
        if (e.type == ClipboardItemType::Image && !e.imagePath.empty()) {
            DeleteFileW(e.imagePath.c_str());
        }
        return true;
    }), m_entries.end());
    Save();
}

bool ClipboardManager::IsSensitiveContent(const std::wstring& text) {
    if (text.empty() || text.size() > 256) return false;
    std::wstring s = text;
    while (!s.empty() && std::iswspace(s.front())) s.erase(s.begin());
    while (!s.empty() && std::iswspace(s.back())) s.pop_back();
    if (s.empty()) return false;

    // 1. 4-8 digit OTP
    if (s.size() >= 4 && s.size() <= 8) {
        bool allDigits = true;
        for (wchar_t c : s) {
            if (c < L'0' || c > L'9') { allDigits = false; break; }
        }
        if (allDigits) return true;
    }

    // 2. Common API key / token prefixes
    if (s.rfind(L"sk-", 0) == 0 || s.rfind(L"ghp_", 0) == 0 ||
        s.rfind(L"AIza", 0) == 0 || s.rfind(L"AKIA", 0) == 0 ||
        s.rfind(L"Bearer ", 0) == 0) {
        return true;
    }

    // 3. Password-like: no spaces, 8-64 chars, has upper+lower+digit+symbol
    if (s.size() >= 8 && s.size() <= 64 && s.find(L' ') == std::wstring::npos && s.find(L'\n') == std::wstring::npos) {
        bool hasU = false, hasL = false, hasD = false, hasSym = false;
        for (wchar_t c : s) {
            if (c >= L'A' && c <= L'Z') hasU = true;
            else if (c >= L'a' && c <= L'z') hasL = true;
            else if (c >= L'0' && c <= L'9') hasD = true;
            else hasSym = true;
        }
        if ((hasU && hasL && hasD && hasSym) && s.find(L"://") == std::wstring::npos && s.find(L'\\') == std::wstring::npos) {
            return true;
        }
    }
    return false;
}

void ClipboardManager::PurgeExpired() {
    if (m_expirationDays <= 0) return;
    uint64_t now = CurrentFileTimeTicks();
    uint64_t maxAgeTicks = (uint64_t)m_expirationDays * 24ULL * 3600ULL * 10000000ULL;
    size_t before = m_entries.size();
    m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(), [&](const ClipboardEntry& e) {
        if (e.pinned || e.favorite) return false;
        if (now > e.timestamp && (now - e.timestamp) > maxAgeTicks) {
            if (e.type == ClipboardItemType::Image && !e.imagePath.empty()) {
                DeleteFileW(e.imagePath.c_str());
            }
            return true;
        }
        return false;
    }), m_entries.end());
    if (m_entries.size() != before) {
        Save();
    }
}

void ClipboardManager::RenameCollection(const std::wstring& oldName, const std::wstring& newName) {
    if (oldName.empty() || newName.empty()) return;
    for (auto& e : m_entries) {
        if (_wcsicmp(e.collection.c_str(), oldName.c_str()) == 0) {
            e.collection = newName;
        }
    }
    Save();
}

void ClipboardManager::DeleteCollection(const std::wstring& name) {
    if (name.empty()) return;
    for (auto& e : m_entries) {
        if (_wcsicmp(e.collection.c_str(), name.c_str()) == 0) {
            e.collection.clear();
        }
    }
    Save();
}
