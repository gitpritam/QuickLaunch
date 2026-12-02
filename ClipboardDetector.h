#pragma once

#include <string>

enum class SmartContentType {
    None,
    Url,
    Email,
    Phone,
    Json,
    Sql,
    Html,
    Css,
    Color,
    IpAddress,
    Uuid,
    Jwt,
    Base64,
    FilePath,
    Code
};

namespace ClipboardDetector {
    SmartContentType Detect(const std::wstring& text);
    const wchar_t* Label(SmartContentType type);

    std::wstring ExtractDomain(const std::wstring& url);
    bool IsValidJson(const std::wstring& text);
    std::wstring FormatJson(const std::wstring& text);
    std::wstring MinifyJson(const std::wstring& text);
    std::wstring JsonToYaml(const std::wstring& text);
    std::wstring DecodeBase64(const std::wstring& b64);
    std::wstring DecodeJwtPayload(const std::wstring& jwt);
    std::wstring HexColorToRgb(const std::wstring& hex);
}
