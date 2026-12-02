#pragma once

#include <string>
#include <cstddef>

namespace ClipboardTransformer {
    std::wstring ToUppercase(const std::wstring& text);
    std::wstring ToLowercase(const std::wstring& text);
    std::wstring ToTitleCase(const std::wstring& text);
    std::wstring ToSentenceCase(const std::wstring& text);

    std::wstring RemoveExtraSpaces(const std::wstring& text);
    std::wstring RemoveEmptyLines(const std::wstring& text);
    std::wstring RemoveDuplicateLines(const std::wstring& text);
    std::wstring SortLines(const std::wstring& text);
    std::wstring ReverseText(const std::wstring& text);
    std::wstring ReverseLines(const std::wstring& text);

    std::wstring FindAndReplace(const std::wstring& text, const std::wstring& findStr, const std::wstring& replaceStr);
    void CountText(const std::wstring& text, size_t& outChars, size_t& outWords, size_t& outLines);

    std::wstring ExtractEmails(const std::wstring& text);
    std::wstring ExtractUrls(const std::wstring& text);
    std::wstring TextToMarkdown(const std::wstring& text);
}
