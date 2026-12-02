#include "BackupManager.h"
#include "Config.h"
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

void AppendJsonString(std::string& out, const std::wstring& ws) {
    std::string utf8 = WideToUtf8(ws);
    out.push_back('"');
    for (unsigned char c : utf8) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", (unsigned int)c);
                    out += buf;
                } else {
                    out.push_back((char)c);
                }
                break;
        }
    }
    out.push_back('"');
}

std::wstring CurrentIsoTimestamp() {
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    wchar_t buf[32] = {};
    std::swprintf(buf, _countof(buf), L"%04u-%02u-%02u %02u:%02u:%02u",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

bool ContainsIgnoreCase(const std::vector<std::wstring>& list, const std::wstring& target) {
    for (const auto& s : list) {
        if (_wcsicmp(s.c_str(), target.c_str()) == 0) return true;
    }
    return false;
}

// Lightweight recursive-descent UTF-8 JSON parser for BackupData
class JsonParser {
public:
    explicit JsonParser(const std::string& src) : m_src(src), m_pos(0) {}

    bool ParseBackup(BackupData& out, std::wstring& err) {
        SkipWs();
        if (!Consume('{')) {
            err = L"Invalid backup file: expected JSON object.";
            return false;
        }

        out = BackupData{};
        out.categories.clear();
        out.hasSettings = false;

        SkipWs();
        if (Peek() == '}') {
            Advance();
            return true;
        }

        while (true) {
            std::wstring key;
            if (!ParseString(key)) { err = L"Invalid JSON key."; return false; }
            SkipWs();
            if (!Consume(':')) { err = L"Expected ':' after JSON key."; return false; }
            SkipWs();

            if (key == L"app") {
                if (!ParseString(out.app)) { err = L"Invalid 'app' value."; return false; }
            } else if (key == L"formatVersion") {
                long long v = 1;
                if (!ParseInt(v)) { err = L"Invalid 'formatVersion' value."; return false; }
                out.formatVersion = (int)v;
            } else if (key == L"exportedAt") {
                if (!ParseString(out.exportedAt)) { err = L"Invalid 'exportedAt' value."; return false; }
            } else if (key == L"hasSettings") {
                if (!ParseBool(out.hasSettings)) { err = L"Invalid 'hasSettings' value."; return false; }
            } else if (key == L"activeProfile") {
                if (!ParseString(out.activeProfile)) { err = L"Invalid 'activeProfile' value."; return false; }
            } else if (key == L"settings") {
                if (!ParseSettings(out.settings, err)) return false;
            } else if (key == L"categories") {
                if (!ParseCategories(out.categories, err)) return false;
            } else {
                if (!SkipValue()) { err = L"Invalid JSON value."; return false; }
            }

            SkipWs();
            if (Consume(',')) {
                SkipWs();
                continue;
            }
            if (Consume('}')) break;
            err = L"Unexpected character in root JSON object.";
            return false;
        }

        if (out.app != L"QuickLauncher") {
            err = L"This file is not a QuickLauncher backup.";
            return false;
        }
        return true;
    }

private:
    const std::string& m_src;
    size_t m_pos;

    char Peek() const { return (m_pos < m_src.size()) ? m_src[m_pos] : '\0'; }
    char Advance() { return (m_pos < m_src.size()) ? m_src[m_pos++] : '\0'; }

    void SkipWs() {
        while (m_pos < m_src.size()) {
            char c = m_src[m_pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++m_pos;
            else break;
        }
    }

    bool Consume(char ch) {
        SkipWs();
        if (Peek() == ch) {
            ++m_pos;
            return true;
        }
        return false;
    }

    static int HexVal(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    }

    bool ParseString(std::wstring& out) {
        SkipWs();
        if (Peek() != '"') return false;
        ++m_pos;

        std::string utf8;
        while (m_pos < m_src.size()) {
            char c = Advance();
            if (c == '"') {
                out = Utf8ToWide(utf8);
                return true;
            }
            if (c == '\\') {
                if (m_pos >= m_src.size()) return false;
                char esc = Advance();
                switch (esc) {
                    case '"':  utf8.push_back('"'); break;
                    case '\\': utf8.push_back('\\'); break;
                    case '/':  utf8.push_back('/'); break;
                    case 'b':  utf8.push_back('\b'); break;
                    case 'f':  utf8.push_back('\f'); break;
                    case 'n':  utf8.push_back('\n'); break;
                    case 'r':  utf8.push_back('\r'); break;
                    case 't':  utf8.push_back('\t'); break;
                    case 'u': {
                        if (m_pos + 4 > m_src.size()) return false;
                        unsigned int cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            int hv = HexVal(Advance());
                            if (hv < 0) return false;
                            cp = (cp << 4) | (unsigned int)hv;
                        }
                        if (cp < 0x80) {
                            utf8.push_back((char)cp);
                        } else if (cp < 0x800) {
                            utf8.push_back((char)(0xC0 | (cp >> 6)));
                            utf8.push_back((char)(0x80 | (cp & 0x3F)));
                        } else {
                            utf8.push_back((char)(0xE0 | (cp >> 12)));
                            utf8.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
                            utf8.push_back((char)(0x80 | (cp & 0x3F)));
                        }
                        break;
                    }
                    default: return false;
                }
            } else {
                utf8.push_back(c);
            }
        }
        return false;
    }

    bool ParseInt(long long& out) {
        SkipWs();
        size_t start = m_pos;
        if (Peek() == '-') ++m_pos;
        if (m_pos >= m_src.size() || m_src[m_pos] < '0' || m_src[m_pos] > '9') return false;
        while (m_pos < m_src.size() && m_src[m_pos] >= '0' && m_src[m_pos] <= '9') ++m_pos;
        std::string numStr = m_src.substr(start, m_pos - start);
        out = std::strtoll(numStr.c_str(), nullptr, 10);
        return true;
    }

    bool ParseBool(bool& out) {
        SkipWs();
        if (m_src.compare(m_pos, 4, "true") == 0) {
            m_pos += 4;
            out = true;
            return true;
        }
        if (m_src.compare(m_pos, 5, "false") == 0) {
            m_pos += 5;
            out = false;
            return true;
        }
        return false;
    }

    bool SkipValue() {
        SkipWs();
        char c = Peek();
        if (c == '"') {
            std::wstring dummy;
            return ParseString(dummy);
        }
        if (c == '{') {
            Advance();
            SkipWs();
            if (Peek() == '}') { Advance(); return true; }
            while (true) {
                std::wstring k;
                if (!ParseString(k) || !Consume(':') || !SkipValue()) return false;
                SkipWs();
                if (Consume(',')) continue;
                if (Consume('}')) return true;
                return false;
            }
        }
        if (c == '[') {
            Advance();
            SkipWs();
            if (Peek() == ']') { Advance(); return true; }
            while (true) {
                if (!SkipValue()) return false;
                SkipWs();
                if (Consume(',')) continue;
                if (Consume(']')) return true;
                return false;
            }
        }
        if (c == 't' || c == 'f') {
            bool b = false;
            return ParseBool(b);
        }
        if (m_src.compare(m_pos, 4, "null") == 0) {
            m_pos += 4;
            return true;
        }
        long long n = 0;
        if (ParseInt(n)) {
            if (Peek() == '.') {
                ++m_pos;
                while (m_pos < m_src.size() && m_src[m_pos] >= '0' && m_src[m_pos] <= '9') ++m_pos;
            }
            return true;
        }
        return false;
    }

    bool ParseSettings(BackupSettings& s, std::wstring& err) {
        if (m_src.compare(m_pos, 4, "null") == 0) {
            m_pos += 4;
            return true;
        }
        if (!Consume('{')) { err = L"Invalid 'settings' object."; return false; }
        SkipWs();
        if (Peek() == '}') { Advance(); return true; }

        while (true) {
            std::wstring k;
            if (!ParseString(k) || !Consume(':')) { err = L"Invalid key in 'settings'."; return false; }
            long long num = 0;
            bool b = false;
            if (k == L"windowX") { if (!ParseInt(num)) return false; s.windowX = (int)num; }
            else if (k == L"windowY") { if (!ParseInt(num)) return false; s.windowY = (int)num; }
            else if (k == L"windowWidth") { if (!ParseInt(num)) return false; s.windowWidth = (int)num; }
            else if (k == L"windowHeight") { if (!ParseInt(num)) return false; s.windowHeight = (int)num; }
            else if (k == L"theme") { if (!ParseString(s.theme)) return false; }
            else if (k == L"pinned") { if (!ParseBool(b)) return false; s.pinned = b; }
            else if (k == L"showPath") { if (!ParseBool(b)) return false; s.showPath = b; }
            else if (k == L"startWithWindows") { if (!ParseBool(b)) return false; s.startWithWindows = b; }
            else if (k == L"hotkeyModifiers") { if (!ParseInt(num)) return false; s.hotkeyModifiers = (UINT)num; }
            else if (k == L"hotkeyVk") { if (!ParseInt(num)) return false; s.hotkeyVk = (UINT)num; }
            else { if (!SkipValue()) return false; }

            SkipWs();
            if (Consume(',')) continue;
            if (Consume('}')) return true;
            err = L"Invalid 'settings' JSON.";
            return false;
        }
    }

    bool ParseCategories(std::vector<BackupCategory>& cats, std::wstring& err) {
        if (!Consume('[')) { err = L"Invalid 'categories' array."; return false; }
        SkipWs();
        if (Peek() == ']') { Advance(); return true; }

        while (true) {
            if (!Consume('{')) { err = L"Invalid category object."; return false; }
            BackupCategory cat;
            SkipWs();
            if (Peek() != '}') {
                while (true) {
                    std::wstring k;
                    if (!ParseString(k) || !Consume(':')) { err = L"Invalid category key."; return false; }
                    if (k == L"name") {
                        if (!ParseString(cat.name)) return false;
                    } else if (k == L"items") {
                        if (!ParseItems(cat.items, cat.name, err)) return false;
                    } else {
                        if (!SkipValue()) return false;
                    }
                    SkipWs();
                    if (Consume(',')) continue;
                    if (Consume('}')) break;
                    err = L"Malformed category object.";
                    return false;
                }
            } else {
                Advance();
            }

            if (!cat.name.empty()) {
                for (auto& it : cat.items) it.profile = cat.name;
                cats.push_back(std::move(cat));
            }
            SkipWs();
            if (Consume(',')) continue;
            if (Consume(']')) return true;
            err = L"Malformed 'categories' array.";
            return false;
        }
    }

    bool ParseItems(std::vector<LauncherItem>& items, const std::wstring& catName, std::wstring& err) {
        if (!Consume('[')) { err = L"Invalid 'items' array."; return false; }
        SkipWs();
        if (Peek() == ']') { Advance(); return true; }

        while (true) {
            if (!Consume('{')) { err = L"Invalid item object."; return false; }
            LauncherItem item;
            item.profile = catName;
            SkipWs();
            if (Peek() != '}') {
                while (true) {
                    std::wstring k;
                    if (!ParseString(k) || !Consume(':')) { err = L"Invalid item key."; return false; }
                    long long num = 0;
                    bool b = false;
                    if (k == L"title") { if (!ParseString(item.title)) return false; }
                    else if (k == L"path") { if (!ParseString(item.path)) return false; }
                    else if (k == L"pinned") { if (!ParseBool(b)) return false; item.pinned = b; }
                    else if (k == L"launchCount") { if (!ParseInt(num)) return false; item.launchCount = (int)num; }
                    else { if (!SkipValue()) return false; }

                    SkipWs();
                    if (Consume(',')) continue;
                    if (Consume('}')) break;
                    err = L"Malformed item object.";
                    return false;
                }
            } else {
                Advance();
            }

            if (!item.title.empty() && !item.path.empty()) {
                items.push_back(std::move(item));
            }
            SkipWs();
            if (Consume(',')) continue;
            if (Consume(']')) return true;
            err = L"Malformed 'items' array.";
            return false;
        }
    }
};

} // namespace

BackupData BackupManager::BuildSnapshot(
    const std::vector<LauncherItem>& allItems,
    const std::vector<std::wstring>& profiles,
    const std::wstring& activeProfile,
    int winX, int winY, int winW, int winH,
    const std::wstring& theme,
    bool pinned,
    bool showPath
) {
    BackupData data;
    data.exportedAt = CurrentIsoTimestamp();
    data.hasSettings = true;
    data.settings.windowX = winX;
    data.settings.windowY = winY;
    data.settings.windowWidth = winW;
    data.settings.windowHeight = winH;
    data.settings.theme = theme;
    data.settings.pinned = pinned;
    data.settings.showPath = showPath;
    data.settings.startWithWindows = Config::GetStartWithWindows();
    Config::LoadHotkey(data.settings.hotkeyModifiers, data.settings.hotkeyVk);
    data.activeProfile = activeProfile;

    for (const auto& prof : profiles) {
        BackupCategory cat;
        cat.name = prof;
        for (const auto& item : allItems) {
            std::wstring p = item.profile.empty() ? L"Default" : item.profile;
            if (_wcsicmp(p.c_str(), prof.c_str()) == 0) {
                cat.items.push_back(item);
            }
        }
        data.categories.push_back(std::move(cat));
    }

    return data;
}

bool BackupManager::ExportToFile(
    const std::wstring& filePath,
    const BackupData& snapshot,
    bool includeSettings,
    const std::vector<std::wstring>& selectedCategories,
    std::wstring& outError
) {
    std::string json;
    json.reserve(4096);
    json += "{\n";
    json += "  \"app\": "; AppendJsonString(json, snapshot.app); json += ",\n";
    json += "  \"formatVersion\": " + std::to_string(snapshot.formatVersion) + ",\n";
    json += "  \"exportedAt\": "; AppendJsonString(json, CurrentIsoTimestamp()); json += ",\n";
    json += "  \"hasSettings\": "; json += (includeSettings ? "true" : "false"); json += ",\n";

    if (includeSettings) {
        const auto& s = snapshot.settings;
        json += "  \"settings\": {\n";
        json += "    \"windowX\": " + std::to_string(s.windowX) + ",\n";
        json += "    \"windowY\": " + std::to_string(s.windowY) + ",\n";
        json += "    \"windowWidth\": " + std::to_string(s.windowWidth) + ",\n";
        json += "    \"windowHeight\": " + std::to_string(s.windowHeight) + ",\n";
        json += "    \"theme\": "; AppendJsonString(json, s.theme); json += ",\n";
        json += "    \"pinned\": "; json += (s.pinned ? "true" : "false"); json += ",\n";
        json += "    \"showPath\": "; json += (s.showPath ? "true" : "false"); json += ",\n";
        json += "    \"startWithWindows\": "; json += (s.startWithWindows ? "true" : "false"); json += ",\n";
        json += "    \"hotkeyModifiers\": " + std::to_string(s.hotkeyModifiers) + ",\n";
        json += "    \"hotkeyVk\": " + std::to_string(s.hotkeyVk) + "\n";
        json += "  },\n";
        json += "  \"activeProfile\": "; AppendJsonString(json, snapshot.activeProfile); json += ",\n";
    } else {
        json += "  \"settings\": null,\n";
        json += "  \"activeProfile\": ";
        AppendJsonString(json, selectedCategories.empty() ? L"Default" : selectedCategories[0]);
        json += ",\n";
    }

    std::vector<const BackupCategory*> catsToWrite;
    for (const auto& cat : snapshot.categories) {
        if (ContainsIgnoreCase(selectedCategories, cat.name)) {
            catsToWrite.push_back(&cat);
        }
    }

    json += "  \"categories\": [";
    for (size_t ci = 0; ci < catsToWrite.size(); ++ci) {
        const auto* cat = catsToWrite[ci];
        json += (ci == 0) ? "\n    {\n" : ",\n    {\n";
        json += "      \"name\": "; AppendJsonString(json, cat->name); json += ",\n";
        json += "      \"items\": [";
        for (size_t ii = 0; ii < cat->items.size(); ++ii) {
            const auto& it = cat->items[ii];
            json += (ii == 0) ? "\n        {\n" : ",\n        {\n";
            json += "          \"title\": "; AppendJsonString(json, it.title); json += ",\n";
            json += "          \"path\": "; AppendJsonString(json, it.path); json += ",\n";
            json += "          \"pinned\": "; json += (it.pinned ? "true" : "false"); json += ",\n";
            json += "          \"launchCount\": " + std::to_string(it.launchCount) + "\n";
            json += "        }";
        }
        json += cat->items.empty() ? "]\n" : "\n      ]\n";
        json += "    }";
    }
    json += catsToWrite.empty() ? "]\n" : "\n  ]\n";
    json += "}\n";

    HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        outError = L"Could not create export file.";
        return false;
    }

    DWORD written = 0;
    BOOL ok = WriteFile(hFile, json.data(), (DWORD)json.size(), &written, nullptr);
    CloseHandle(hFile);
    if (!ok || written != json.size()) {
        outError = L"Failed to write all data to export file.";
        return false;
    }
    return true;
}

bool BackupManager::LoadFromFile(const std::wstring& filePath, BackupData& outData, std::wstring& outError) {
    HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        outError = L"Could not open selected backup file.";
        return false;
    }

    LARGE_INTEGER fileSize = {};
    if (!GetFileSizeEx(hFile, &fileSize) || fileSize.QuadPart <= 0 || fileSize.QuadPart > 16 * 1024 * 1024) {
        CloseHandle(hFile);
        outError = L"Backup file is empty or exceeds size limit.";
        return false;
    }

    std::string content((size_t)fileSize.QuadPart, '\0');
    DWORD bytesRead = 0;
    BOOL ok = ReadFile(hFile, &content[0], (DWORD)content.size(), &bytesRead, nullptr);
    CloseHandle(hFile);
    if (!ok || bytesRead == 0) {
        outError = L"Failed to read backup file.";
        return false;
    }
    content.resize(bytesRead);

    // Strip UTF-8 BOM if present
    if (content.size() >= 3 &&
        (unsigned char)content[0] == 0xEF &&
        (unsigned char)content[1] == 0xBB &&
        (unsigned char)content[2] == 0xBF) {
        content.erase(0, 3);
    }

    JsonParser parser(content);
    return parser.ParseBackup(outData, outError);
}
