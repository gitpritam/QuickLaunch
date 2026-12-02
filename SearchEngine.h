#pragma once

#include <string>
#include <vector>
#include <unordered_map>
#include "LauncherItem.h"

class SearchEngine {
public:
    void BuildIndex(const std::vector<LauncherItem>& items);
    std::vector<size_t> Search(const std::wstring& activeProfile, const std::wstring& rawQuery) const;

private:
    struct IndexedItem {
        size_t itemIndex = 0;
        std::wstring titleLower;
        std::wstring pathLower;
        std::wstring fileNameLower;
        std::wstring acronymLower;
        std::vector<std::wstring> titleWords;
        std::vector<std::wstring> pathWords;
        bool pinned = false;
        int launchCount = 0;
    };

    struct ProfileIndex {
        std::vector<size_t> orderedItemIndices; // Pre-sorted by pinned, launchCount
        std::unordered_map<std::wstring, std::vector<size_t>> prefixMap;
        std::unordered_map<std::wstring, std::vector<size_t>> trigramMap;
        std::unordered_map<std::wstring, std::vector<size_t>> delete1Map;
        std::unordered_map<std::wstring, std::vector<size_t>> delete2Map;
    };

    std::vector<IndexedItem> m_items;
    std::unordered_map<std::wstring, ProfileIndex> m_profiles;

    static std::wstring ToLower(const std::wstring& s);
    static std::vector<std::wstring> Tokenize(const std::wstring& s);
    static void AddUniquePosting(std::vector<size_t>& vec, size_t idx);
    static int DamerauLevenshteinBounded(const std::wstring& a, const std::wstring& b, int maxDist);
    int ScoreSingleToken(const IndexedItem& item, const std::wstring& tok) const;
    void CollectCandidatesForToken(
        const ProfileIndex& pIdx,
        const std::wstring& tok,
        std::vector<size_t>& outCandidates
    ) const;
};
