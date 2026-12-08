#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <optional>
#include <algorithm>
#include <sstream>
#include <cmath>
#include <cwctype>
#include <gdiplus.h>

struct AppConfig; // Forward declaration
class IPlugin;    // Forward declaration

struct ChipInfo {
    std::wstring trigger;   // e.g. "g", "f", "pwr", "?", "cb"
    std::wstring label;     // e.g. "Google", "Files", "Power Plan", "Ask", "Clipboard"
    COLORREF color = RGB(59, 130, 246);
};

struct SearchResult {
    std::wstring id;            // Unique ID (used for hiding & frecency tracking)
    std::wstring title;         // Main display text
    std::wstring subtitle;      // Secondary description or right-aligned metadata
    std::wstring category;      // e.g. "Apps", "Files", "Settings", "Commands", "Web", "Recent Chats", "Clipboard"
    std::wstring badge;         // Short text icon (e.g. "APP", "FILE", "SET", "WEB", "=", "CB")
    std::wstring shell_path;    // File path or shell:AppsFolder\... for Context Menu, Drag-Drop & Auto Line-Art Icons
    std::wstring dock_action;   // Launch target for "Add to Quick-Dock" (falls back to shell_path if empty)
    std::wstring ghost_text;    // Optional full completion string for Tab ghost-text
    int score = 0;              // Higher = shown first
    bool keep_open = false;     // If true, pressing Enter keeps the palette open
    COLORREF accent = RGB(99, 179, 237);
    std::function<void()> on_execute;
    std::function<void()> on_delete; // Optional delete action (e.g. remove a saved chat or clipboard item)
};

struct AppContext {
    AppConfig* config = nullptr;
    HWND main_hwnd = nullptr;
    std::vector<std::unique_ptr<IPlugin>>* plugins = nullptr;
    std::function<void()> hide_palette;
    std::function<void()> reload_config;
    std::function<void()> refresh_results;
    std::function<void(const std::wstring& trigger)> activate_chip;
    std::function<void(const std::wstring& title, const std::wstring& body)> show_answer_card;
};

class IPlugin {
public:
    virtual ~IPlugin() = default;

    virtual std::wstring name() const = 0;
    virtual void init(AppContext& ctx) {}
    virtual void onConfigReload(AppContext& ctx) {}
    virtual void onPaletteHide() {}
    virtual void onClipboardUpdate(HWND hwnd) {}

    virtual std::optional<ChipInfo> matchChip(const std::wstring& trigger) const {
        return std::nullopt;
    }

    virtual void query(
        const std::wstring& text,
        const std::optional<ChipInfo>& active_chip,
        std::vector<SearchResult>& out_results
    ) = 0;

    virtual bool customDrawRow(
        Gdiplus::Graphics& g,
        const SearchResult& item,
        const Gdiplus::RectF& bounds,
        bool selected
    ) { return false; }
};

inline std::wstring toLower(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

inline std::vector<std::wstring> splitWords(const std::wstring& s) {
    std::vector<std::wstring> out;
    std::wstring cur;
    for (wchar_t c : s) {
        if (iswalnum(c)) {
            cur.push_back((wchar_t)towlower(c));
        } else if (!cur.empty()) {
            out.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// Fast Damerau-Levenshtein distance (handles missing, extra, wrong, or swapped letters)
inline int editDistance(const std::wstring& a, const std::wstring& b) {
    const size_t n = a.size(), m = b.size();
    if (n == 0) return (int)m;
    if (m == 0) return (int)n;
    if (std::abs((int)n - (int)m) > 2) return 3;

    std::vector<std::vector<int>> dp(n + 1, std::vector<int>(m + 1, 0));
    for (size_t i = 0; i <= n; ++i) dp[i][0] = (int)i;
    for (size_t j = 0; j <= m; ++j) dp[0][j] = (int)j;

    for (size_t i = 1; i <= n; ++i) {
        for (size_t j = 1; j <= m; ++j) {
            int cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            int val = std::min({ dp[i - 1][j] + 1, dp[i][j - 1] + 1, dp[i - 1][j - 1] + cost });
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                val = std::min(val, dp[i - 2][j - 2] + 1);
            }
            dp[i][j] = val;
        }
    }
    return dp[n][m];
}

// Typo-tolerant fuzzy scorer
inline int fuzzyScore(const std::wstring& query_lower, const std::wstring& target) {
    if (query_lower.empty()) return 10;
    std::wstring t = toLower(target);
    if (t == query_lower) return 1000;
    if (t.rfind(query_lower, 0) == 0) return 820 - (int)t.size();
    size_t pos = t.find(query_lower);
    if (pos != std::wstring::npos) return 550 - (int)pos * 4;

    size_t qi = 0;
    int bonus = 0;
    for (size_t ti = 0; ti < t.size() && qi < query_lower.size(); ++ti) {
        if (t[ti] == query_lower[qi]) {
            if (ti == 0 || t[ti - 1] == L' ' || t[ti - 1] == L'-' || t[ti - 1] == L'_') bonus += 18;
            qi++;
        }
    }
    if (qi == query_lower.size()) return 260 + bonus - (int)t.size();

    if (query_lower.size() >= 3) {
        auto qWords = splitWords(query_lower);
        auto tWords = splitWords(t);
        if (!qWords.empty() && !tWords.empty()) {
            int total = 0;
            int matched = 0;
            for (const auto& qw : qWords) {
                int bestWordScore = 0;
                int maxDist = (qw.size() >= 6) ? 2 : 1;
                for (const auto& tw : tWords) {
                    if (tw.rfind(qw, 0) == 0) {
                        bestWordScore = std::max(bestWordScore, 420);
                    } else if (qw.size() >= 3) {
                        std::wstring cmp = (tw.size() > qw.size() + 1) ? tw.substr(0, qw.size()) : tw;
                        int d = editDistance(qw, cmp);
                        if (d <= maxDist) {
                            bestWordScore = std::max(bestWordScore, (d == 1 ? 300 : 180) - d * 40);
                        }
                    }
                }
                if (bestWordScore > 0) {
                    matched++;
                    total += bestWordScore;
                }
            }
            if (matched == (int)qWords.size()) {
                return total / (int)qWords.size();
            }
        }
    }
    return 0;
}

// Multi-word + typo-tolerant synonym matcher
inline int matchWithSynonyms(const std::wstring& query_lower, const std::wstring& title, const std::wstring& synonyms) {
    int direct = fuzzyScore(query_lower, title);
    if (direct >= 500) return direct;

    int synBest = 0;
    auto qWords = splitWords(query_lower);
    auto pool = splitWords(title + L" " + synonyms);
    if (qWords.empty() || pool.empty()) return direct;

    int matched = 0;
    int total = 0;
    for (const auto& qw : qWords) {
        int best = 0;
        int maxDist = (qw.size() >= 6) ? 2 : 1;
        for (const auto& pw : pool) {
            if (pw == qw) { best = std::max(best, 600); break; }
            if (pw.rfind(qw, 0) == 0) { best = std::max(best, 460); }
            else if (qw.size() >= 3) {
                std::wstring cmp = (pw.size() > qw.size() + 1) ? pw.substr(0, qw.size()) : pw;
                int d = editDistance(qw, cmp);
                if (d <= maxDist) best = std::max(best, (d == 1 ? 320 : 200));
            }
        }
        if (best > 0) {
            matched++;
            total += best;
        }
    }
    if (matched == (int)qWords.size()) {
        synBest = total / (int)qWords.size();
    }
    return std::max(direct, synBest);
}
