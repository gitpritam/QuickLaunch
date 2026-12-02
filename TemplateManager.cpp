#include "TemplateManager.h"
#include "ClipboardTransformer.h"
#include <windows.h>
#include <shlobj.h>
#include <cwctype>
#include <cstdio>

static std::string TmWideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], len, nullptr, nullptr);
    return s;
}

static std::wstring TmUtf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], len);
    return w;
}

static std::string TmB64Encode(const std::string& in) {
    static const char* B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0, valb = -6;
    for (unsigned char c : in) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            out.push_back(B64[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) out.push_back(B64[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

static std::string TmB64Decode(const std::string& in) {
    static const int T[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63,52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
    };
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

std::wstring TemplateManager::GetTemplatesFilePath() {
    wchar_t appData[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appData))) {
        std::wstring dir = std::wstring(appData) + L"\\QuickLaunch";
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir + L"\\clipboard_templates.dat";
    }
    return L"clipboard_templates.dat";
}

void TemplateManager::Load() {
    m_templates.clear();
    FILE* f = nullptr;
    if (_wfopen_s(&f, GetTemplatesFilePath().c_str(), L"r, ccs=UTF-8") != 0 || !f) return;
    wchar_t buf[4096];
    while (fgetws(buf, _countof(buf), f)) {
        std::wstring line = buf;
        while (!line.empty() && (line.back() == L'\n' || line.back() == L'\r')) line.pop_back();
        if (line.empty()) continue;
        std::string u8 = TmWideToUtf8(line);
        std::vector<std::string> cols;
        size_t s = 0;
        for (;;) {
            size_t p = u8.find('|', s);
            if (p == std::string::npos) { cols.push_back(u8.substr(s)); break; }
            cols.push_back(u8.substr(s, p - s));
            s = p + 1;
        }
        if (cols.size() >= 4) {
            ClipboardTemplate t;
            t.id = std::strtoull(cols[0].c_str(), nullptr, 10);
            t.name = TmUtf8ToWide(TmB64Decode(cols[1]));
            t.category = TmUtf8ToWide(TmB64Decode(cols[2]));
            t.content = TmUtf8ToWide(TmB64Decode(cols[3]));
            if (t.id >= m_nextId) m_nextId = t.id + 1;
            m_templates.push_back(std::move(t));
        }
    }
    fclose(f);
}

void TemplateManager::Save() const {
    FILE* f = nullptr;
    if (_wfopen_s(&f, GetTemplatesFilePath().c_str(), L"w, ccs=UTF-8") != 0 || !f) return;
    for (const auto& t : m_templates) {
        fwprintf(f, L"%llu|%hs|%hs|%hs\n",
            (unsigned long long)t.id,
            TmB64Encode(TmWideToUtf8(t.name)).c_str(),
            TmB64Encode(TmWideToUtf8(t.category)).c_str(),
            TmB64Encode(TmWideToUtf8(t.content)).c_str()
        );
    }
    fclose(f);
}

void TemplateManager::AddTemplate(const std::wstring& name, const std::wstring& category, const std::wstring& content) {
    ClipboardTemplate t;
    t.id = m_nextId++;
    t.name = name;
    t.category = category.empty() ? L"Personal" : category;
    t.content = content;
    m_templates.push_back(std::move(t));
    Save();
}

void TemplateManager::DeleteTemplate(uint64_t id) {
    for (size_t i = 0; i < m_templates.size(); ++i) {
        if (m_templates[i].id == id) {
            m_templates.erase(m_templates.begin() + i);
            Save();
            return;
        }
    }
}

std::vector<size_t> TemplateManager::Search(const std::wstring& query, const std::wstring& categoryFilter) const {
    auto toLower = [](std::wstring s) {
        for (wchar_t& c : s) c = (wchar_t)std::towlower(c);
        return s;
    };
    std::wstring q = toLower(query);
    std::wstring cat = toLower(categoryFilter);
    std::vector<size_t> res;
    for (size_t i = 0; i < m_templates.size(); ++i) {
        const auto& t = m_templates[i];
        if (!cat.empty() && toLower(t.category) != cat) continue;
        if (q.empty() || toLower(t.name).find(q) != std::wstring::npos || toLower(t.content).find(q) != std::wstring::npos) {
            res.push_back(i);
        }
    }
    return res;
}

std::vector<std::wstring> TemplateManager::ExtractVariables(const std::wstring& content) {
    std::vector<std::wstring> vars;
    size_t pos = 0;
    while ((pos = content.find(L"{{", pos)) != std::wstring::npos) {
        size_t end = content.find(L"}}", pos + 2);
        if (end == std::wstring::npos) break;
        std::wstring v = content.substr(pos + 2, end - (pos + 2));
        if (v != L"date" && v != L"time" && !v.empty()) {
            bool exists = false;
            for (const auto& x : vars) if (x == v) { exists = true; break; }
            if (!exists) vars.push_back(v);
        }
        pos = end + 2;
    }
    return vars;
}

std::wstring TemplateManager::RenderTemplate(
    const std::wstring& content,
    const std::vector<std::pair<std::wstring, std::wstring>>& vars
) {
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    wchar_t dateBuf[32], timeBuf[32];
    swprintf_s(dateBuf, L"%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
    swprintf_s(timeBuf, L"%02d:%02d", st.wHour, st.wMinute);

    std::wstring out = ClipboardTransformer::FindAndReplace(content, L"{{date}}", dateBuf);
    out = ClipboardTransformer::FindAndReplace(out, L"{{time}}", timeBuf);
    for (const auto& kv : vars) {
        out = ClipboardTransformer::FindAndReplace(out, L"{{" + kv.first + L"}}", kv.second);
    }
    return out;
}
