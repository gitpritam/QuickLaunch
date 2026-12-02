#include "ClipboardDetector.h"
#include <windows.h>
#include <cwctype>
#include <algorithm>
#include <vector>

namespace ClipboardDetector {

static std::wstring Trim(const std::wstring& s) {
    size_t start = 0;
    while (start < s.size() && std::iswspace(s[start])) start++;
    size_t end = s.size();
    while (end > start && std::iswspace(s[end - 1])) end--;
    return s.substr(start, end - start);
}

static bool StartsWithI(const std::wstring& s, const wchar_t* prefix) {
    size_t len = wcslen(prefix);
    if (s.size() < len) return false;
    return _wcsnicmp(s.c_str(), prefix, len) == 0;
}

static bool IsHex(wchar_t c) {
    return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F');
}

static bool IsUuid(const std::wstring& s) {
    if (s.size() != 36) return false;
    for (size_t i = 0; i < 36; ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (s[i] != L'-') return false;
        } else if (!IsHex(s[i])) {
            return false;
        }
    }
    return true;
}

static bool IsIpv4(const std::wstring& s) {
    int dots = 0;
    int num = 0;
    int digits = 0;
    for (wchar_t c : s) {
        if (c == L'.') {
            if (digits == 0 || num > 255) return false;
            dots++;
            num = 0;
            digits = 0;
        } else if (c >= L'0' && c <= L'9') {
            num = num * 10 + (c - L'0');
            digits++;
            if (digits > 3 || num > 255) return false;
        } else {
            return false;
        }
    }
    return dots == 3 && digits > 0 && num <= 255;
}

static bool IsJwt(const std::wstring& s) {
    size_t d1 = s.find(L'.');
    if (d1 == std::wstring::npos || d1 < 4) return false;
    size_t d2 = s.find(L'.', d1 + 1);
    if (d2 == std::wstring::npos || d2 <= d1 + 4) return false;
    if (s.find(L'.', d2 + 1) != std::wstring::npos) return false;
    for (wchar_t c : s) {
        if (c == L'.') continue;
        if (!((c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
              (c >= L'0' && c <= L'9') || c == L'-' || c == L'_' || c == L'=')) {
            return false;
        }
    }
    return s.size() >= 20;
}

static bool IsBase64(const std::wstring& s) {
    if (s.size() < 8 || (s.size() % 4) != 0) return false;
    bool hasNonAlphaNum = false;
    for (size_t i = 0; i < s.size(); ++i) {
        wchar_t c = s[i];
        if (c == L'=') {
            if (i < s.size() - 2) return false;
            hasNonAlphaNum = true;
            continue;
        }
        if ((c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9')) continue;
        if (c == L'+' || c == L'/') { hasNonAlphaNum = true; continue; }
        return false;
    }
    return hasNonAlphaNum || s.back() == L'=';
}

static bool IsEmail(const std::wstring& s) {
    if (s.size() < 5 || s.find(L' ') != std::wstring::npos) return false;
    size_t at = s.find(L'@');
    if (at == std::wstring::npos || at == 0 || at + 3 >= s.size()) return false;
    if (s.find(L'@', at + 1) != std::wstring::npos) return false;
    size_t dot = s.find(L'.', at + 2);
    return dot != std::wstring::npos && dot + 1 < s.size();
}

static bool IsPhone(const std::wstring& s) {
    int digits = 0;
    for (wchar_t c : s) {
        if (c >= L'0' && c <= L'9') digits++;
        else if (c != L'+' && c != L'-' && c != L' ' && c != L'(' && c != L')') return false;
    }
    return digits >= 7 && digits <= 15;
}

static bool IsWindowsFilePath(const std::wstring& s) {
    if (s.size() >= 3 && std::iswalpha(s[0]) && s[1] == L':' && (s[2] == L'\\' || s[2] == L'/')) {
        return s.find(L'\n') == std::wstring::npos;
    }
    return false;
}

SmartContentType Detect(const std::wstring& text) {
    std::wstring s = Trim(text);
    if (s.empty()) return SmartContentType::None;

    if (StartsWithI(s, L"http://") || StartsWithI(s, L"https://") || StartsWithI(s, L"ftp://")) {
        if (s.find(L' ') == std::wstring::npos) return SmartContentType::Url;
    }
    if (IsEmail(s)) return SmartContentType::Email;
    if (IsUuid(s)) return SmartContentType::Uuid;
    if (IsIpv4(s)) return SmartContentType::IpAddress;
    if (s[0] == L'#' && (s.size() == 4 || s.size() == 7 || s.size() == 9)) {
        bool ok = true;
        for (size_t i = 1; i < s.size(); ++i) if (!IsHex(s[i])) { ok = false; break; }
        if (ok) return SmartContentType::Color;
    }
    if (IsWindowsFilePath(s)) return SmartContentType::FilePath;
    if (IsJwt(s)) return SmartContentType::Jwt;
    if (IsPhone(s)) return SmartContentType::Phone;

    if ((s.front() == L'{' && s.back() == L'}') || (s.front() == L'[' && s.back() == L']')) {
        if (IsValidJson(s)) return SmartContentType::Json;
    }

    if (StartsWithI(s, L"SELECT ") || StartsWithI(s, L"INSERT ") ||
        StartsWithI(s, L"UPDATE ") || StartsWithI(s, L"DELETE ") ||
        StartsWithI(s, L"CREATE TABLE")) {
        return SmartContentType::Sql;
    }

    if (s.front() == L'<' && s.back() == L'>' && s.find(L"</") != std::wstring::npos) {
        return SmartContentType::Html;
    }

    if (s.find(L'{') != std::wstring::npos && s.find(L'}') != std::wstring::npos &&
        s.find(L':') != std::wstring::npos && s.find(L';') != std::wstring::npos &&
        s.find(L"function") == std::wstring::npos && s.find(L"const ") == std::wstring::npos) {
        return SmartContentType::Css;
    }

    if (IsBase64(s)) return SmartContentType::Base64;

    if (s.find(L"const ") != std::wstring::npos || s.find(L"function ") != std::wstring::npos ||
        s.find(L"class ") != std::wstring::npos || s.find(L"def ") != std::wstring::npos ||
        s.find(L"#include") != std::wstring::npos || s.find(L"import ") != std::wstring::npos) {
        return SmartContentType::Code;
    }

    return SmartContentType::None;
}

const wchar_t* Label(SmartContentType type) {
    switch (type) {
        case SmartContentType::Url: return L"URL";
        case SmartContentType::Email: return L"EMAIL";
        case SmartContentType::Phone: return L"PHONE";
        case SmartContentType::Json: return L"JSON";
        case SmartContentType::Sql: return L"SQL";
        case SmartContentType::Html: return L"HTML";
        case SmartContentType::Css: return L"CSS";
        case SmartContentType::Color: return L"COLOR";
        case SmartContentType::IpAddress: return L"IP";
        case SmartContentType::Uuid: return L"UUID";
        case SmartContentType::Jwt: return L"JWT";
        case SmartContentType::Base64: return L"BASE64";
        case SmartContentType::FilePath: return L"PATH";
        case SmartContentType::Code: return L"CODE";
        default: return L"";
    }
}

std::wstring ExtractDomain(const std::wstring& url) {
    std::wstring s = Trim(url);
    size_t pos = s.find(L"://");
    size_t start = (pos != std::wstring::npos) ? pos + 3 : 0;
    size_t end = s.find_first_of(L"/?#", start);
    return s.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
}

bool IsValidJson(const std::wstring& text) {
    std::wstring s = Trim(text);
    if (s.empty()) return false;
    if (!((s.front() == L'{' && s.back() == L'}') || (s.front() == L'[' && s.back() == L']'))) return false;
    int depth = 0;
    bool inStr = false;
    bool esc = false;
    for (wchar_t c : s) {
        if (esc) { esc = false; continue; }
        if (c == L'\\' && inStr) { esc = true; continue; }
        if (c == L'"') { inStr = !inStr; continue; }
        if (inStr) continue;
        if (c == L'{' || c == L'[') depth++;
        else if (c == L'}' || c == L']') {
            depth--;
            if (depth < 0) return false;
        }
    }
    return !inStr && depth == 0;
}

std::wstring FormatJson(const std::wstring& text) {
    std::wstring out;
    int indent = 0;
    bool inStr = false;
    bool esc = false;
    for (wchar_t c : text) {
        if (esc) { out += c; esc = false; continue; }
        if (c == L'\\' && inStr) { out += c; esc = true; continue; }
        if (c == L'"') { out += c; inStr = !inStr; continue; }
        if (inStr) { out += c; continue; }
        if (std::iswspace(c)) continue;
        if (c == L'{' || c == L'[') {
            out += c;
            out += L'\n';
            indent += 2;
            out.append(indent, L' ');
        } else if (c == L'}' || c == L']') {
            out += L'\n';
            indent = std::max(0, indent - 2);
            out.append(indent, L' ');
            out += c;
        } else if (c == L',') {
            out += L",\n";
            out.append(indent, L' ');
        } else if (c == L':') {
            out += L": ";
        } else {
            out += c;
        }
    }
    return out;
}

std::wstring MinifyJson(const std::wstring& text) {
    std::wstring out;
    bool inStr = false;
    bool esc = false;
    for (wchar_t c : text) {
        if (esc) { out += c; esc = false; continue; }
        if (c == L'\\' && inStr) { out += c; esc = true; continue; }
        if (c == L'"') { out += c; inStr = !inStr; continue; }
        if (!inStr && std::iswspace(c)) continue;
        out += c;
    }
    return out;
}

std::wstring JsonToYaml(const std::wstring& text) {
    std::wstring formatted = FormatJson(text);
    std::wstring out;
    size_t pos = 0;
    while (pos < formatted.size()) {
        size_t nl = formatted.find(L'\n', pos);
        std::wstring line = (nl == std::wstring::npos) ? formatted.substr(pos) : formatted.substr(pos, nl - pos);
        pos = (nl == std::wstring::npos) ? formatted.size() : nl + 1;
        std::wstring trimmed = Trim(line);
        if (trimmed == L"{" || trimmed == L"}" || trimmed == L"[" || trimmed == L"]" ||
            trimmed == L"}," || trimmed == L"],") {
            continue;
        }
        if (!line.empty() && line.back() == L',') line.pop_back();
        std::wstring cleaned;
        for (wchar_t c : line) {
            if (c != L'"') cleaned += c;
        }
        if (cleaned.size() >= 2 && cleaned[0] == L' ' && cleaned[1] == L' ') {
            cleaned.erase(0, 2);
        }
        out += cleaned + L"\n";
    }
    return out;
}

std::wstring DecodeBase64(const std::wstring& b64) {
    static const int T[256] = {
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,62,-1,63,52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
        -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,63,
        -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
        -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
    };
    std::string bytes;
    int val = 0, valb = -8;
    for (wchar_t wc : b64) {
        if (wc > 255) continue;
        int d = T[(unsigned char)wc];
        if (d == -1) continue;
        val = (val << 6) + d;
        valb += 6;
        if (valb >= 0) {
            bytes.push_back((char)((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    if (bytes.empty()) return L"";
    int wlen = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), nullptr, 0);
    std::wstring out(wlen, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), &out[0], wlen);
    return out;
}

std::wstring DecodeJwtPayload(const std::wstring& jwt) {
    size_t d1 = jwt.find(L'.');
    if (d1 == std::wstring::npos) return L"";
    size_t d2 = jwt.find(L'.', d1 + 1);
    if (d2 == std::wstring::npos) return L"";
    return FormatJson(DecodeBase64(jwt.substr(d1 + 1, d2 - d1 - 1)));
}

std::wstring HexColorToRgb(const std::wstring& hex) {
    std::wstring s = Trim(hex);
    if (s.empty() || s[0] != L'#') return L"";
    unsigned int r = 0, g = 0, b = 0;
    if (s.size() == 7) {
        swscanf_s(s.c_str() + 1, L"%02x%02x%02x", &r, &g, &b);
    } else if (s.size() == 4) {
        swscanf_s(s.c_str() + 1, L"%1x%1x%1x", &r, &g, &b);
        r *= 17; g *= 17; b *= 17;
    } else {
        return L"";
    }
    return L"rgb(" + std::to_wstring(r) + L", " + std::to_wstring(g) + L", " + std::to_wstring(b) + L")";
}

} // namespace ClipboardDetector
