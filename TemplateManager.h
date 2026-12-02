#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include <utility>

struct ClipboardTemplate {
    uint64_t id = 0;
    std::wstring name;
    std::wstring category; // Office, Development, Personal, etc.
    std::wstring content;
};

class TemplateManager {
public:
    void Load();
    void Save() const;

    void AddTemplate(const std::wstring& name, const std::wstring& category, const std::wstring& content);
    void DeleteTemplate(uint64_t id);
    const std::vector<ClipboardTemplate>& GetTemplates() const { return m_templates; }

    std::vector<size_t> Search(const std::wstring& query, const std::wstring& categoryFilter = L"") const;

    static std::vector<std::wstring> ExtractVariables(const std::wstring& content);
    static std::wstring RenderTemplate(
        const std::wstring& content,
        const std::vector<std::pair<std::wstring, std::wstring>>& vars = {}
    );

private:
    std::vector<ClipboardTemplate> m_templates;
    uint64_t m_nextId = 1;
    static std::wstring GetTemplatesFilePath();
};
