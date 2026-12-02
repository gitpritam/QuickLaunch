#include "ClipboardTransformer.h"
#include <cwctype>
#include <vector>
#include <algorithm>
#include <set>

namespace ClipboardTransformer {

static std::vector<std::wstring> SplitLines(const std::wstring& text) {
    std::vector<std::wstring> lines;
    size_t start = 0;
    for (;;) {
        size_t pos = text.find(L'\n', start);
        if (pos == std::wstring::npos) {
            std::wstring l = text.substr(start);
            if (!l.empty() && l.back() == L'\r') l.pop_back();
            lines.push_back(l);
            break;
        }
        std::wstring l = text.substr(start, pos - start);
        if (!l.empty() && l.back() == L'\r') l.pop_back();
        lines.push_back(l);
        start = pos + 1;
    }
    return lines;
}

static std::wstring JoinLines(const std::vector<std::wstring>& lines) {
    std::wstring out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) out += L"\r\n";
        out += lines[i];
    }
    return out;
}

std::wstring ToUppercase(const std::wstring& text) {
    std::wstring out = text;
    for (wchar_t& c : out) c = (wchar_t)std::towupper(c);
    return out;
}

std::wstring ToLowercase(const std::wstring& text) {
    std::wstring out = text;
    for (wchar_t& c : out) c = (wchar_t)std::towlower(c);
    return out;
}

std::wstring ToTitleCase(const std::wstring& text) {
    std::wstring out = text;
    bool newWord = true;
    for (wchar_t& c : out) {
        if (std::iswspace(c)) {
            newWord = true;
        } else if (newWord) {
            c = (wchar_t)std::towupper(c);
            newWord = false;
        } else {
            c = (wchar_t)std::towlower(c);
        }
    }
    return out;
}

std::wstring ToSentenceCase(const std::wstring& text) {
    std::wstring out = text;
    bool newSentence = true;
    for (wchar_t& c : out) {
        if (c == L'.' || c == L'!' || c == L'?') {
            newSentence = true;
        } else if (!std::iswspace(c)) {
            if (newSentence) {
                c = (wchar_t)std::towupper(c);
                newSentence = false;
            } else {
                c = (wchar_t)std::towlower(c);
            }
        }
    }
    return out;
}

std::wstring RemoveExtraSpaces(const std::wstring& text) {
    std::wstring out;
    bool prevSpace = false;
    for (wchar_t c : text) {
        if (c == L' ' || c == L'\t') {
            if (!prevSpace) {
                out += L' ';
                prevSpace = true;
            }
        } else {
            out += c;
            prevSpace = false;
        }
    }
    return out;
}

std::wstring RemoveEmptyLines(const std::wstring& text) {
    auto lines = SplitLines(text);
    std::vector<std::wstring> kept;
    for (const auto& l : lines) {
        bool allSpace = true;
        for (wchar_t c : l) {
            if (!std::iswspace(c)) { allSpace = false; break; }
        }
        if (!allSpace) kept.push_back(l);
    }
    return JoinLines(kept);
}

std::wstring RemoveDuplicateLines(const std::wstring& text) {
    auto lines = SplitLines(text);
    std::vector<std::wstring> kept;
    std::set<std::wstring> seen;
    for (const auto& l : lines) {
        if (seen.insert(l).second) {
            kept.push_back(l);
        }
    }
    return JoinLines(kept);
}

std::wstring SortLines(const std::wstring& text) {
    auto lines = SplitLines(text);
    std::sort(lines.begin(), lines.end());
    return JoinLines(lines);
}

std::wstring ReverseText(const std::wstring& text) {
    std::wstring out = text;
    std::reverse(out.begin(), out.end());
    return out;
}

std::wstring ReverseLines(const std::wstring& text) {
    auto lines = SplitLines(text);
    std::reverse(lines.begin(), lines.end());
    return JoinLines(lines);
}

std::wstring FindAndReplace(const std::wstring& text, const std::wstring& findStr, const std::wstring& replaceStr) {
    if (findStr.empty()) return text;
    std::wstring out = text;
    size_t pos = 0;
    while ((pos = out.find(findStr, pos)) != std::wstring::npos) {
        out.replace(pos, findStr.size(), replaceStr);
        pos += replaceStr.size();
    }
    return out;
}

void CountText(const std::wstring& text, size_t& outChars, size_t& outWords, size_t& outLines) {
    outChars = text.size();
    outWords = 0;
    outLines = text.empty() ? 0 : 1;
    bool inWord = false;
    for (wchar_t c : text) {
        if (c == L'\n') outLines++;
        if (std::iswspace(c)) {
            inWord = false;
        } else if (!inWord) {
            inWord = true;
            outWords++;
        }
    }
}

std::wstring ExtractEmails(const std::wstring& text) {
    std::vector<std::wstring> found;
    size_t i = 0;
    while (i < text.size()) {
        if (std::iswspace(text[i])) { i++; continue; }
        size_t start = i;
        while (i < text.size() && !std::iswspace(text[i]) && text[i] != L',' && text[i] != L';' && text[i] != L'<' && text[i] != L'>') i++;
        std::wstring tok = text.substr(start, i - start);
        size_t at = tok.find(L'@');
        if (at != std::wstring::npos && at > 0 && tok.find(L'.', at + 1) != std::wstring::npos) {
            found.push_back(tok);
        }
        i++;
    }
    return JoinLines(found);
}

std::wstring ExtractUrls(const std::wstring& text) {
    std::vector<std::wstring> found;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t h1 = text.find(L"http://", pos);
        size_t h2 = text.find(L"https://", pos);
        size_t start = std::min(h1, h2);
        if (start == std::wstring::npos) break;
        size_t end = start;
        while (end < text.size() && !std::iswspace(text[end]) && text[end] != L'"' && text[end] != L'\'' && text[end] != L')') end++;
        found.push_back(text.substr(start, end - start));
        pos = end;
    }
    return JoinLines(found);
}

std::wstring TextToMarkdown(const std::wstring& text) {
    auto lines = SplitLines(text);
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i == 0 && !lines[i].empty() && lines[i][0] != L'#') {
            lines[i] = L"# " + lines[i];
        } else if (lines[i].size() > 2 && lines[i][0] == L'-' && lines[i][1] != L' ') {
            lines[i] = L"- " + lines[i].substr(1);
        }
    }
    return JoinLines(lines);
}

} // namespace ClipboardTransformer
