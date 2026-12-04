#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <functional>
#include <optional>
#include <gdiplus.h>

struct AppConfig; // Forward declaration

struct ChipInfo {
    std::wstring trigger;   // e.g. "g"
    std::wstring label;     // e.g. "Google"
    COLORREF color = RGB(59, 130, 246);
};

struct SearchResult {
    std::wstring id;            // Unique ID (used for hiding items)
    std::wstring title;         // Main display text
    std::wstring subtitle;      // Secondary description
    std::wstring category;      // e.g. "Apps", "Files", "Settings", "Commands", "Web"
    std::wstring badge;         // Short text icon (e.g. "APP", "FILE", "SET", "WEB", "=")
    std::wstring shell_path;    // File path or shell:AppsFolder\... for Context Menu & Drag-Drop
    std::wstring ghost_text;    // Optional full completion string for Tab ghost-text
    int score = 0;              // Higher = shown first
    COLORREF accent = RGB(99, 179, 237);
    std::function<void()> on_execute;
};

struct AppContext {
    AppConfig* config = nullptr;
    HWND main_hwnd = nullptr;
    std::function<void()> hide_palette;
    std::function<void()> reload_config;
    std::function<void()> refresh_results;
};

class IPlugin {
public:
    virtual ~IPlugin() = default;

    // Plugin identifier
    virtual std::wstring name() const = 0;

    // Called once on startup (heavy indexing should run asynchronously inside this)
    virtual void init(AppContext& ctx) {}

    // Called when config.ini is reloaded
    virtual void onConfigReload(AppContext& ctx) {}

    // Check if first-word + space should become a visual chip
    virtual std::optional<ChipInfo> matchChip(const std::wstring& trigger) const {
        return std::nullopt;
    }

    // Query results. If a chip is active, active_chip->trigger is passed.
    virtual void query(
        const std::wstring& text,
        const std::optional<ChipInfo>& active_chip,
        std::vector<SearchResult>& out_results
    ) = 0;

    // Optional custom UI hook for plugins that draw custom cards/rows (return true if handled)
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

inline int fuzzyScore(const std::wstring& query_lower, const std::wstring& target) {
    if (query_lower.empty()) return 10;
    std::wstring t = toLower(target);
    if (t == query_lower) return 1000;
    if (t.rfind(query_lower, 0) == 0) return 800 - (int)t.size();
    size_t pos = t.find(query_lower);
    if (pos != std::wstring::npos) return 500 - (int)pos * 5;

    // Subsequence match
    size_t qi = 0;
    int bonus = 0;
    for (size_t ti = 0; ti < t.size() && qi < query_lower.size(); ++ti) {
        if (t[ti] == query_lower[qi]) {
            if (ti == 0 || t[ti - 1] == L' ' || t[ti - 1] == L'-' || t[ti - 1] == L'_') bonus += 15;
            qi++;
        }
    }
    if (qi == query_lower.size()) return 200 + bonus - (int)t.size();
    return 0;
}
