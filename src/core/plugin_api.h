#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <string_view>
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

struct AiModelMenuItem {
    std::wstring id;          // Full Gemini model ID (e.g. "gemini-3.5-flash-lite")
    std::wstring label;       // Short display name (e.g. "3.5-flash-lite")
    std::wstring meta;        // Live usage or cooldown badge (e.g. "2/15m · 14/1000d" or "Busy 42s")
    bool is_active = false;
    bool is_free = true;
    bool on_cooldown = false;
};

struct SearchResult {
    std::wstring id;                 // Unique ID (used for hiding & frecency tracking)
    std::wstring title;              // Main display text
    std::wstring subtitle;           // Secondary description or right-aligned metadata
    std::wstring category;           // e.g. "Apps", "Files", "Settings", "Commands", "Web", "Recent Chats", "Clipboard"
    std::wstring badge;              // Short text icon (e.g. "APP", "FILE", "SET", "WEB", "=", "CB")
    std::wstring shell_path;         // File path or shell:AppsFolder\... for Context Menu, Drag-Drop & Auto Line-Art Icons
    std::wstring dock_action;        // Launch target for "Add to Quick-Dock" (falls back to shell_path if empty)
    std::wstring preview_image_path; // Optional image file path for row thumbnail preview (e.g. Clipboard images)
    std::wstring ghost_text;         // Optional full completion string for Tab ghost-text
    int score = 0;                   // Higher = shown first
    bool keep_open = false;          // If true, pressing Enter keeps the palette open
    bool is_pinned = false;          // If true, visually marked as pinned (e.g. pinned Clipboard items)
    COLORREF accent = RGB(99, 179, 237);
    std::function<void()> on_execute;
    std::function<void()> on_delete; // Optional delete action (e.g. remove a saved chat or clipboard item)
    std::function<void()> on_pin;    // Optional pin/unpin toggle (e.g. Ctrl+P on Clipboard items)
};

struct AppContext {
    AppConfig* config = nullptr;
    HWND main_hwnd = nullptr;
    std::vector<std::unique_ptr<IPlugin>>* plugins = nullptr;
    std::function<void()> hide_palette;
    std::function<void()> reload_config;
    std::function<void()> refresh_results;
    std::function<void(const std::wstring& trigger)> activate_chip;
    std::function<void(const std::wstring& imagePath)> attach_ai_image;
    std::function<void(const std::wstring& title, const std::wstring& body)> show_answer_card;
    std::function<void(const std::wstring& query)> restore_ai_query;

    // QuickPalette internal action hooks (used by Inline Quick Actions)
    std::function<void()> open_settings;
    std::function<void()> clear_icon_cache;
    std::function<void()> exit_app;

    // Quick AI model switcher, chat lifecycle & quota callbacks (registered by QuickAnswerPlugin)
    std::function<std::vector<AiModelMenuItem>()> get_ai_model_menu;
    std::function<void(const std::wstring& modelId)> select_ai_model;
    std::function<std::wstring()> get_active_ai_model_tag;
    std::function<std::wstring(const std::wstring& modelId)> get_ai_model_usage_summary;
    std::function<uint64_t()> get_active_ai_chat_id;
    std::function<void()> start_new_ai_chat;
    std::function<void(const std::wstring& query)> ask_ai_direct;
    std::function<void(uint64_t chatId)> on_ai_session_opened;
};

class IPlugin {
public:
    virtual ~IPlugin() = default;

    virtual std::wstring name() const = 0;
    virtual void init(AppContext& ctx) {}
    virtual void onConfigReload(AppContext& ctx) {}
    virtual void onPaletteHide() {}
    virtual void onClipboardUpdate(HWND hwnd) {}

    // Returns a smart paste suggestion if a recent clipboard item exists within maxAgeSeconds
    virtual std::optional<SearchResult> getRecentClip(int maxAgeSeconds) {
        (void)maxAgeSeconds;
        return std::nullopt;
    }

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

inline wchar_t fastLowerChar(wchar_t c) {
    if (c >= L'A' && c <= L'Z') return static_cast<wchar_t>(c + 32);
    if (c < 128) return c;
    return static_cast<wchar_t>(towlower(c));
}

inline bool fastIsAlnum(wchar_t c) {
    if (c < 128) {
        return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9');
    }
    return iswalnum(c) != 0;
}

inline std::wstring toLower(std::wstring s) {
    for (auto& c : s) c = fastLowerChar(c);
    return s;
}

inline std::vector<std::wstring> splitWords(const std::wstring& s) {
    std::vector<std::wstring> out;
    std::wstring cur;
    for (wchar_t c : s) {
        if (fastIsAlnum(c)) {
            cur.push_back(fastLowerChar(c));
        } else if (!cur.empty()) {
            out.push_back(std::move(cur));
            cur.clear();
        }
    }
    if (!cur.empty()) out.push_back(std::move(cur));
    return out;
}

inline size_t splitWordsView(std::wstring_view s, std::wstring_view* out, size_t maxOut) {
    size_t count = 0;
    size_t i = 0;
    const size_t n = s.size();
    while (i < n && count < maxOut) {
        while (i < n && !fastIsAlnum(s[i])) ++i;
        if (i >= n) break;
        size_t start = i;
        while (i < n && fastIsAlnum(s[i])) ++i;
        out[count++] = s.substr(start, i - start);
    }
    return count;
}

inline int editDistance(std::wstring_view a, std::wstring_view b) {
    const size_t n = a.size(), m = b.size();
    if (n == 0) return static_cast<int>(m);
    if (m == 0) return static_cast<int>(n);
    if (std::abs(static_cast<int>(n) - static_cast<int>(m)) > 2) return 3;

    constexpr size_t kMaxStack = 48;
    if (n > kMaxStack || m > kMaxStack) return 3;

    int prev2[kMaxStack + 1]{};
    int prev1[kMaxStack + 1]{};
    int curr[kMaxStack + 1]{};

    for (size_t j = 0; j <= m; ++j) prev1[j] = static_cast<int>(j);

    for (size_t i = 1; i <= n; ++i) {
        curr[0] = static_cast<int>(i);
        int rowMin = curr[0];
        const wchar_t ca = a[i - 1];
        for (size_t j = 1; j <= m; ++j) {
            const wchar_t cb = b[j - 1];
            int cost = (ca == cb) ? 0 : 1;
            int val = std::min({ prev1[j] + 1, curr[j - 1] + 1, prev1[j - 1] + cost });
            if (i > 1 && j > 1 && ca == b[j - 2] && a[i - 2] == cb) {
                val = std::min(val, prev2[j - 2] + 1);
            }
            curr[j] = val;
            if (val < rowMin) rowMin = val;
        }
        if (rowMin > 2) return 3;
        for (size_t j = 0; j <= m; ++j) {
            prev2[j] = prev1[j];
            prev1[j] = curr[j];
        }
    }
    return prev1[m];
}

inline int fuzzyScore(const std::wstring& query_lower, const std::wstring& target) {
    if (query_lower.empty()) return 10;
    const size_t qLen = query_lower.size();
    const size_t tLen = target.size();
    if (tLen == 0) return 0;

    wchar_t stackBuf[256];
    std::wstring heapBuf;
    wchar_t* tData = stackBuf;
    if (tLen > 256) {
        heapBuf.resize(tLen);
        tData = heapBuf.data();
    }
    for (size_t i = 0; i < tLen; ++i) tData[i] = fastLowerChar(target[i]);

    std::wstring_view q(query_lower);
    std::wstring_view t(tData, tLen);

    if (t == q) return 1000;
    if (tLen >= qLen && t.compare(0, qLen, q) == 0) {
        return 820 - std::min<int>(static_cast<int>(tLen), 180);
    }

    size_t pos = t.find(q);
    if (pos != std::wstring_view::npos) {
        int boundaryBonus = (pos > 0 && !fastIsAlnum(t[pos - 1])) ? 35 : 0;
        int posPenalty = std::min<int>(static_cast<int>(pos) * 2, 240);
        return 550 + boundaryBonus - posPenalty;
    }

    if (tLen > 256) {
        std::wstring_view qWords[12];
        size_t qCnt = splitWordsView(q, qWords, 12);
        if (qCnt > 1) {
            for (size_t wi = 0; wi < qCnt; ++wi) {
                if (t.find(qWords[wi]) == std::wstring_view::npos) return 0;
            }
            return 280;
        }
        return 0;
    }

    if (qLen <= tLen) {
        size_t qi = 0;
        int bonus = 0;
        for (size_t ti = 0; ti < tLen && qi < qLen; ++ti) {
            if (t[ti] == q[qi]) {
                if (ti == 0 || t[ti - 1] == L' ' || t[ti - 1] == L'-' || t[ti - 1] == L'_') bonus += 18;
                ++qi;
            }
        }
        if (qi == qLen) {
            int lenPenalty = std::min<int>(static_cast<int>(tLen), 160);
            return std::max(80, 260 + std::min(bonus, 120) - lenPenalty);
        }
    }

    if (qLen >= 3) {
        std::wstring_view qWords[12];
        std::wstring_view tWords[32];
        size_t qCnt = splitWordsView(q, qWords, 12);
        size_t tCnt = splitWordsView(t, tWords, 32);
        if (qCnt > 0 && tCnt > 0) {
            int total = 0;
            size_t matched = 0;
            for (size_t wi = 0; wi < qCnt; ++wi) {
                std::wstring_view qw = qWords[wi];
                int bestWordScore = 0;
                int maxDist = (qw.size() >= 6) ? 2 : 1;
                for (size_t ti = 0; ti < tCnt; ++ti) {
                    std::wstring_view tw = tWords[ti];
                    if (tw.size() >= qw.size() && tw.compare(0, qw.size(), qw) == 0) {
                        bestWordScore = std::max(bestWordScore, 420);
                        break;
                    } else if (qw.size() >= 3) {
                        std::wstring_view cmp = (tw.size() > qw.size() + 1) ? tw.substr(0, qw.size()) : tw;
                        int d = editDistance(qw, cmp);
                        if (d <= maxDist) {
                            bestWordScore = std::max(bestWordScore, (d == 1 ? 300 : 180) - d * 40);
                        }
                    }
                }
                if (bestWordScore > 0) {
                    ++matched;
                    total += bestWordScore;
                } else {
                    return 0;
                }
            }
            if (matched == qCnt) {
                return total / static_cast<int>(qCnt);
            }
        }
    }
    return 0;
}

inline int matchWithSynonyms(const std::wstring& query_lower, const std::wstring& title, const std::wstring& synonyms) {
    int direct = fuzzyScore(query_lower, title);
    if (direct >= 500) return direct;

    std::wstring_view qWords[12];
    size_t qCnt = splitWordsView(query_lower, qWords, 12);
    if (qCnt == 0) return direct;

    const size_t combLen = title.size() + 1 + synonyms.size();
    wchar_t stackPool[512];
    std::wstring heapPool;
    wchar_t* pData = stackPool;
    if (combLen > 512) {
        heapPool.resize(combLen);
        pData = heapPool.data();
    }
    size_t idx = 0;
    for (wchar_t c : title) pData[idx++] = fastLowerChar(c);
    pData[idx++] = L' ';
    for (wchar_t c : synonyms) pData[idx++] = fastLowerChar(c);

    std::wstring_view poolWords[64];
    size_t pCnt = splitWordsView(std::wstring_view(pData, combLen), poolWords, 64);
    if (pCnt == 0) return direct;

    size_t matched = 0;
    int total = 0;
    for (size_t wi = 0; wi < qCnt; ++wi) {
        std::wstring_view qw = qWords[wi];
        int best = 0;
        int maxDist = (qw.size() >= 6) ? 2 : 1;
        for (size_t pi = 0; pi < pCnt; ++pi) {
            std::wstring_view pw = poolWords[pi];
            if (pw == qw) { best = std::max(best, 600); break; }
            if (pw.size() >= qw.size() && pw.compare(0, qw.size(), qw) == 0) {
                best = std::max(best, 460);
            } else if (qw.size() >= 3) {
                std::wstring_view cmp = (pw.size() > qw.size() + 1) ? pw.substr(0, qw.size()) : pw;
                int d = editDistance(qw, cmp);
                if (d <= maxDist) best = std::max(best, (d == 1 ? 320 : 200));
            }
        }
        if (best > 0) {
            ++matched;
            total += best;
        } else {
            return direct;
        }
    }
    int synBest = (matched == qCnt) ? (total / static_cast<int>(qCnt)) : 0;
    return std::max(direct, synBest);
}
