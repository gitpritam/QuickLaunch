#include "SearchEngine.h"
#include <algorithm>
#include <cwctype>
#include <iterator>

std::wstring SearchEngine::ToLower(const std::wstring& s) {
    std::wstring out = s;
    for (wchar_t& ch : out) {
        ch = (wchar_t)std::towlower(ch);
    }
    return out;
}

std::vector<std::wstring> SearchEngine::Tokenize(const std::wstring& s) {
    std::vector<std::wstring> tokens;
    std::wstring cur;
    for (wchar_t ch : s) {
        if (std::iswalnum(ch)) {
            cur.push_back((wchar_t)std::towlower(ch));
        } else if (!cur.empty()) {
            tokens.push_back(std::move(cur));
            cur.clear();
        }
    }
    if (!cur.empty()) {
        tokens.push_back(std::move(cur));
    }
    return tokens;
}

void SearchEngine::AddUniquePosting(std::vector<size_t>& vec, size_t idx) {
    if (vec.empty() || vec.back() != idx) {
        vec.push_back(idx);
    }
}

int SearchEngine::DamerauLevenshteinBounded(const std::wstring& a, const std::wstring& b, int maxDist) {
    const int n = (int)a.size();
    const int m = (int)b.size();
    if (std::abs(n - m) > maxDist) return maxDist + 1;
    if (n == 0) return m;
    if (m == 0) return n;

    // Stack-friendly DP for typical word/query lengths (<= 64)
    if (n > 64 || m > 64) {
        return maxDist + 1;
    }

    int dp[65][65];
    for (int i = 0; i <= n; ++i) dp[i][0] = i;
    for (int j = 0; j <= m; ++j) dp[0][j] = j;

    for (int i = 1; i <= n; ++i) {
        int rowMin = maxDist + 1;
        for (int j = 1; j <= m; ++j) {
            int cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            int val = std::min({
                dp[i - 1][j] + 1,
                dp[i][j - 1] + 1,
                dp[i - 1][j - 1] + cost
            });
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                val = std::min(val, dp[i - 2][j - 2] + 1);
            }
            dp[i][j] = val;
            if (val < rowMin) rowMin = val;
        }
        if (rowMin > maxDist) {
            return maxDist + 1;
        }
    }
    return dp[n][m];
}

void SearchEngine::BuildIndex(const std::vector<LauncherItem>& items) {
    m_items.clear();
    m_profiles.clear();
    m_items.reserve(items.size());

    for (size_t i = 0; i < items.size(); ++i) {
        const LauncherItem& src = items[i];

        IndexedItem entry;
        entry.itemIndex = i;
        entry.titleLower = ToLower(src.title);
        entry.pathLower = ToLower(src.path);
        entry.pinned = src.pinned;
        entry.launchCount = src.launchCount;

        size_t slashPos = entry.pathLower.find_last_of(L"\\/");
        entry.fileNameLower = (slashPos == std::wstring::npos)
            ? entry.pathLower
            : entry.pathLower.substr(slashPos + 1);

        entry.titleWords = Tokenize(src.title);
        entry.pathWords = Tokenize(entry.fileNameLower);
        for (const auto& w : entry.titleWords) {
            if (!w.empty()) entry.acronymLower.push_back(w[0]);
        }

        std::wstring profKey = src.profile.empty() ? L"default" : ToLower(src.profile);
        ProfileIndex& pIdx = m_profiles[profKey];
        pIdx.orderedItemIndices.push_back(i);

        auto indexWord = [&](const std::wstring& w, bool indexDeletes) {
            if (w.empty()) return;
            const size_t maxPref = std::min<size_t>(w.size(), 24);
            for (size_t len = 1; len <= maxPref; ++len) {
                AddUniquePosting(pIdx.prefixMap[w.substr(0, len)], i);
            }
            if (w.size() >= 3) {
                for (size_t k = 0; k + 3 <= w.size(); ++k) {
                    AddUniquePosting(pIdx.trigramMap[w.substr(k, 3)], i);
                }
            }
            if (!indexDeletes) return;

            // SymSpell 1-delete keys (covers 1 insertion, deletion, substitution, or transposition)
            if (w.size() >= 3 && w.size() <= 24) {
                for (size_t d = 0; d < w.size(); ++d) {
                    std::wstring del1 = w.substr(0, d) + w.substr(d + 1);
                    AddUniquePosting(pIdx.delete1Map[del1], i);

                    // 2-delete keys for longer title words (6..16 chars)
                    if (w.size() >= 6 && w.size() <= 16) {
                        for (size_t d2 = d; d2 < del1.size(); ++d2) {
                            std::wstring del2 = del1.substr(0, d2) + del1.substr(d2 + 1);
                            AddUniquePosting(pIdx.delete2Map[del2], i);
                        }
                    }
                }
            }
        };

        // Index full title/acronym prefixes & trigrams
        indexWord(entry.acronymLower, false);
        if (entry.titleLower.size() >= 3) {
            for (size_t k = 0; k + 3 <= entry.titleLower.size(); ++k) {
                AddUniquePosting(pIdx.trigramMap[entry.titleLower.substr(k, 3)], i);
            }
        }
        if (!entry.titleLower.empty()) {
            const size_t maxPref = std::min<size_t>(entry.titleLower.size(), 24);
            for (size_t len = 1; len <= maxPref; ++len) {
                AddUniquePosting(pIdx.prefixMap[entry.titleLower.substr(0, len)], i);
            }
        }

        for (const auto& w : entry.titleWords) {
            indexWord(w, true);
        }
        // Index compact initial+word combinations (e.g. "wdir" for "Windows Directory")
        if (entry.titleWords.size() >= 2 && !entry.titleWords[0].empty()) {
            wchar_t firstCh = entry.titleWords[0][0];
            for (size_t wi = 1; wi < entry.titleWords.size(); ++wi) {
                const auto& w = entry.titleWords[wi];
                const size_t maxSub = std::min<size_t>(w.size(), 12);
                for (size_t len = 1; len <= maxSub; ++len) {
                    std::wstring combo(1, firstCh);
                    combo += w.substr(0, len);
                    AddUniquePosting(pIdx.prefixMap[combo], i);
                }
            }
        }
        for (const auto& w : entry.pathWords) {
            indexWord(w, true);
        }

        // Also index short 1-2 char substrings for path folders/names via prefixMap
        for (const auto& pw : Tokenize(entry.pathLower)) {
            if (!pw.empty()) {
                AddUniquePosting(pIdx.prefixMap[pw.substr(0, 1)], i);
                if (pw.size() >= 2) AddUniquePosting(pIdx.prefixMap[pw.substr(0, 2)], i);
                if (pw.size() >= 3) AddUniquePosting(pIdx.prefixMap[pw.substr(0, 3)], i);
            }
        }

        m_items.push_back(std::move(entry));
    }
}

void SearchEngine::CollectCandidatesForToken(
    const ProfileIndex& pIdx,
    const std::wstring& tok,
    std::vector<size_t>& outCandidates
) const {
    outCandidates.clear();
    auto appendFrom = [&](const std::unordered_map<std::wstring, std::vector<size_t>>& map, const std::wstring& key) {
        auto it = map.find(key);
        if (it != map.end()) {
            outCandidates.insert(outCandidates.end(), it->second.begin(), it->second.end());
        }
    };

    // O(1) prefix & acronym lookup
    appendFrom(pIdx.prefixMap, tok);

    // O(1) trigram lookup for mid-word substrings
    if (tok.size() >= 3) {
        appendFrom(pIdx.trigramMap, tok.substr(0, 3));
        if (tok.size() >= 4) {
            appendFrom(pIdx.trigramMap, tok.substr(tok.size() - 3));
        }
    }

    // O(1) SymSpell fuzzy typo lookup (1-edit for len >= 3)
    if (tok.size() >= 3 && tok.size() <= 24) {
        appendFrom(pIdx.delete1Map, tok); // Query missing 1 char compared to indexed word
        for (size_t d = 0; d < tok.size(); ++d) {
            std::wstring qDel1 = tok.substr(0, d) + tok.substr(d + 1);
            appendFrom(pIdx.prefixMap, qDel1);   // Query has 1 extra char
            appendFrom(pIdx.delete1Map, qDel1);  // 1 substitution or adjacent transposition
            if (tok.size() >= 6) {
                appendFrom(pIdx.delete2Map, qDel1);
            }
        }
    }

    // O(1) SymSpell 2-edit lookup for longer words (len >= 6)
    if (tok.size() >= 6 && tok.size() <= 20) {
        appendFrom(pIdx.delete2Map, tok); // Query missing 2 chars compared to indexed word
        for (size_t d = 0; d < tok.size(); ++d) {
            std::wstring qDel1 = tok.substr(0, d) + tok.substr(d + 1);
            for (size_t d2 = d; d2 < qDel1.size(); ++d2) {
                std::wstring qDel2 = qDel1.substr(0, d2) + qDel1.substr(d2 + 1);
                appendFrom(pIdx.delete2Map, qDel2);
            }
        }
    }

    std::sort(outCandidates.begin(), outCandidates.end());
    outCandidates.erase(std::unique(outCandidates.begin(), outCandidates.end()), outCandidates.end());
}

int SearchEngine::ScoreSingleToken(const IndexedItem& item, const std::wstring& tok) const {
    if (tok.empty()) return 0;

    // 1. Exact title match
    if (item.titleLower == tok) return 1000;

    // 2. Title prefix match
    if (item.titleLower.rfind(tok, 0) == 0) return 900 - (int)std::min<size_t>(item.titleLower.size(), 50);

    // 3. Word prefix match in title
    for (size_t wi = 0; wi < item.titleWords.size(); ++wi) {
        if (item.titleWords[wi].rfind(tok, 0) == 0) {
            return (wi == 0 ? 840 : 780) - (int)std::min<size_t>(item.titleWords[wi].size(), 40);
        }
    }

    // 4. Acronym match (e.g., "wd" -> "Windows Directory")
    if (tok.size() >= 2 && !item.acronymLower.empty() && item.acronymLower.rfind(tok, 0) == 0) {
        return 740;
    }

    // 5. Title contiguous substring match
    size_t posTitle = item.titleLower.find(tok);
    if (posTitle != std::wstring::npos) {
        return 680 - (int)std::min<size_t>(posTitle, 40);
    }

    // 6. Ordered subsequence match in title (smart partial: "wdir" -> "Windows Directory")
    if (tok.size() >= 2) {
        size_t qi = 0;
        for (size_t ti = 0; ti < item.titleLower.size() && qi < tok.size(); ++ti) {
            if (item.titleLower[ti] == tok[qi]) ++qi;
        }
        if (qi == tok.size()) {
            return 600 - (int)std::min<size_t>(item.titleLower.size(), 50);
        }
    }

    // 7. Filename / path substring match
    if (item.fileNameLower.find(tok) != std::wstring::npos) return 540;
    if (item.pathLower.find(tok) != std::wstring::npos) return 460;

    // 8. Fuzzy typo tolerance against title/filename words (Damerau-Levenshtein)
    if (tok.size() >= 3) {
        int maxDist = (tok.size() >= 6) ? 2 : 1;
        int bestDist = maxDist + 1;

        for (const auto& w : item.titleWords) {
            int d = DamerauLevenshteinBounded(tok, w, maxDist);
            if (d < bestDist) bestDist = d;
            // Also check fuzzy match against prefix of a long word
            if (w.size() > tok.size() + 1) {
                int dp = DamerauLevenshteinBounded(tok, w.substr(0, tok.size()), 1);
                if (dp < bestDist) bestDist = dp;
            }
        }
        for (const auto& w : item.pathWords) {
            int d = DamerauLevenshteinBounded(tok, w, maxDist);
            if (d < bestDist) bestDist = d;
        }

        if (bestDist <= maxDist) {
            return (bestDist == 1) ? 400 : 280;
        }
    }

    return 0;
}

std::vector<size_t> SearchEngine::Search(const std::wstring& activeProfile, const std::wstring& rawQuery) const {
    std::wstring profKey = activeProfile.empty() ? L"default" : ToLower(activeProfile);
    auto profIt = m_profiles.find(profKey);
    if (profIt == m_profiles.end()) {
        return {};
    }

    const ProfileIndex& pIdx = profIt->second;
    std::vector<std::wstring> queryTokens = Tokenize(rawQuery);
    if (queryTokens.empty()) {
        // Check if user typed punctuation-only filter
        std::wstring trimmed = ToLower(rawQuery);
        size_t first = trimmed.find_first_not_of(L" \t\r\n");
        if (first == std::wstring::npos) {
            return pIdx.orderedItemIndices;
        }
        queryTokens.push_back(trimmed.substr(first));
    }

    std::vector<size_t> candidates;
    CollectCandidatesForToken(pIdx, queryTokens[0], candidates);

    // Intersect candidates for multi-token queries in O(1) per hash lookup
    if (queryTokens.size() > 1 && !candidates.empty()) {
        std::vector<size_t> nextCand;
        std::vector<size_t> intersected;
        for (size_t t = 1; t < queryTokens.size(); ++t) {
            CollectCandidatesForToken(pIdx, queryTokens[t], nextCand);
            intersected.clear();
            std::set_intersection(
                candidates.begin(), candidates.end(),
                nextCand.begin(), nextCand.end(),
                std::back_inserter(intersected)
            );
            candidates.swap(intersected);
            if (candidates.empty()) break;
        }
    }

    struct ScoredMatch {
        size_t index;
        int score;
        bool pinned;
        int launchCount;
    };

    std::vector<ScoredMatch> scored;
    scored.reserve(candidates.size());

    for (size_t idx : candidates) {
        if (idx >= m_items.size()) continue;
        const IndexedItem& item = m_items[idx];

        int totalScore = 0;
        bool allMatched = true;
        for (const auto& tok : queryTokens) {
            int s = ScoreSingleToken(item, tok);
            if (s <= 0) {
                allMatched = false;
                break;
            }
            totalScore += s;
        }
        if (allMatched) {
            scored.push_back({ idx, totalScore, item.pinned, item.launchCount });
        }
    }

    std::stable_sort(scored.begin(), scored.end(), [](const ScoredMatch& a, const ScoredMatch& b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.pinned != b.pinned) return a.pinned && !b.pinned;
        return a.launchCount > b.launchCount;
    });

    std::vector<size_t> results;
    results.reserve(scored.size());
    for (const auto& m : scored) {
        results.push_back(m.index);
    }
    return results;
}
