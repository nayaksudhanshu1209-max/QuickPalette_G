#pragma once
#include <windows.h>
#include <wincrypt.h>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <cwctype>

struct BangDef {
    std::wstring trigger;
    std::wstring label;
    std::wstring url_template;
    COLORREF color = RGB(59, 130, 246);
};

struct CustomCmdDef {
    std::wstring name;
    std::wstring command;
};

struct DockItemDef {
    std::wstring label;
    std::wstring action;
};

struct FrecencyEntry {
    int count = 0;
    long long last_used = 0;
};

struct ThemePreset {
    const wchar_t* name;
    COLORREF bg_color;
    COLORREF accent_color;
    bool glass_blur;
    int opacity;
    int corner_radius;
    int border_style;
    int selection_style;
};

struct ModelQuotaSpec {
    bool is_free = true;
    int rpm = 10;   // Requests per minute (0 = unlimited / unknown)
    int rpd = 250;  // Requests per day (0 = unlimited / unknown)
};

struct AppConfig {
    static constexpr size_t kMaxFrecencyEntries = 400;
    static constexpr size_t kMaxHabitEntries    = 200;

    std::wstring ini_path;

    // [General]
    std::wstring hotkey = L"Ctrl+Space";
    bool open_with_win_key = true;
    bool run_at_startup = false;
    bool animations = true;
    int anim_speed = 6;
    bool anim_fade = true;
    bool anim_height = true;
    bool anim_selection = true;
    bool anim_scroll = true;
    int max_results = 8;

    // [AI]
    std::wstring gemini_api_key;
    std::wstring gemini_model = L"gemini-4-hydrogen";
    int ai_model_tier = 0;         // 0: Free Only, 1: All Models, 2: Paid Only
    bool ai_auto_fallback = true;  // Auto-switch on 503/429/5xx and retry immediately
    bool ai_web_search = true;     // Google Search grounding (Settings-only toggle)
    std::vector<std::wstring> ai_fallback_models;
    int ai_input_pos = 1;
    int chat_style = 0;
    bool chat_show_model = true;
    int chat_max_height_pct = 62;
    int chat_line_spacing = 1;
    int chat_code_style = 0;
    int chat_scrollbar_style = 0;

    // [AIQuotas] & [AIPaidModels]
    std::map<std::wstring, ModelQuotaSpec> ai_model_quotas;
    std::set<std::wstring> ai_paid_detected;

    // [Clipboard]
    bool clipboard_enabled = true;
    int clipboard_max_items = 30;
    bool clipboard_persist = true;

    // ==================== SUGGESTION LIMITS & PRECEDENCE ====================
    int limit_apps     = 4;
    int limit_settings = 2;
    int limit_files    = 2;
    int limit_commands = 2;
    int limit_other    = 2;
    std::vector<std::wstring> category_order = { L"apps", L"settings", L"files", L"commands", L"other" };

    static std::vector<std::wstring> defaultCategoryOrder() {
        return { L"apps", L"settings", L"files", L"commands", L"other" };
    }

    static std::wstring normalizeCategoryKey(const std::wstring& raw) {
        size_t s = 0, e = raw.size();
        while (s < e && (raw[s] == L' ' || raw[s] == L'\t' || raw[s] == L'\r' || raw[s] == L'\n')) ++s;
        while (e > s && (raw[e - 1] == L' ' || raw[e - 1] == L'\t' || raw[e - 1] == L'\r' || raw[e - 1] == L'\n')) --e;
        std::wstring k = raw.substr(s, e - s);
        for (wchar_t& c : k) {
            if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + 32);
        }
        if (k == L"app" || k == L"apps" || k == L"application" || k == L"applications") return L"apps";
        if (k == L"setting" || k == L"settings" || k == L"windows settings" || k == L"control panel") return L"settings";
        if (k == L"file" || k == L"files" || k == L"folder" || k == L"folders") return L"files";
        if (k == L"command" || k == L"commands" || k == L"quick actions" || k == L"system" || k == L"power" || k == L"power plan") return L"commands";
        if (k == L"other" || k == L"others") return L"other";
        return L"";
    }

    static std::wstring categoryDisplayName(const std::wstring& key) {
        std::wstring k = normalizeCategoryKey(key);
        if (k == L"apps")     return L"Apps";
        if (k == L"settings") return L"Settings";
        if (k == L"files")    return L"Files";
        if (k == L"commands") return L"Commands";
        return L"Other";
    }

    static std::wstring mapResultCategoryToBucket(const std::wstring& category, const std::wstring& id = L"") {
        std::wstring k = normalizeCategoryKey(category);
        if (!k.empty()) return k;
        std::wstring lowCat = category;
        for (wchar_t& c : lowCat) {
            if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + 32);
        }
        if (lowCat.find(L"app") != std::wstring::npos) return L"apps";
        if (lowCat.find(L"setting") != std::wstring::npos || lowCat.find(L"control") != std::wstring::npos) return L"settings";
        if (lowCat.find(L"file") != std::wstring::npos || lowCat.find(L"folder") != std::wstring::npos) return L"files";
        if (lowCat.find(L"command") != std::wstring::npos || lowCat.find(L"action") != std::wstring::npos ||
            lowCat.find(L"power") != std::wstring::npos || lowCat.find(L"system") != std::wstring::npos) return L"commands";
        if (id.rfind(L"app:", 0) == 0) return L"apps";
        if (id.rfind(L"set:", 0) == 0 || id.rfind(L"winset:", 0) == 0) return L"settings";
        if (id.rfind(L"file:", 0) == 0) return L"files";
        if (id.rfind(L"cmd:", 0) == 0 || id.rfind(L"pwr:", 0) == 0) return L"commands";
        return L"other";
    }

    static std::vector<std::wstring> parseCategoryOrder(const std::wstring& csv) {
        std::vector<std::wstring> out;
        auto pushUnique = [&](const std::wstring& raw) {
            std::wstring k = normalizeCategoryKey(raw);
            if (!k.empty() && std::find(out.begin(), out.end(), k) == out.end()) {
                out.push_back(std::move(k));
            }
        };
        size_t start = 0;
        while (start <= csv.size()) {
            size_t comma = csv.find(L',', start);
            std::wstring tok = (comma == std::wstring::npos)
                ? csv.substr(start)
                : csv.substr(start, comma - start);
            pushUnique(tok);
            if (comma == std::wstring::npos) break;
            start = comma + 1;
        }
        for (const auto& defK : defaultCategoryOrder()) pushUnique(defK);
        return out;
    }

    static std::wstring joinCategoryOrder(const std::vector<std::wstring>& order) {
        std::wstring res;
        auto full = order.empty() ? defaultCategoryOrder() : order;
        for (size_t i = 0; i < full.size(); ++i) {
            if (i > 0) res += L",";
            res += full[i];
        }
        return res;
    }

    static int parseClampedLimit(const std::wstring& val, int fallback) {
        if (val.empty()) return fallback;
        wchar_t* endPtr = nullptr;
        long v = std::wcstol(val.c_str(), &endPtr, 10);
        if (endPtr == val.c_str()) return fallback;
        return std::clamp(static_cast<int>(v), 0, 10);
    }

    int getCategoryLimit(const std::wstring& key) const {
        std::wstring k = normalizeCategoryKey(key);
        if (k == L"apps")     return std::clamp(limit_apps, 0, 10);
        if (k == L"settings") return std::clamp(limit_settings, 0, 10);
        if (k == L"files")    return std::clamp(limit_files, 0, 10);
        if (k == L"commands") return std::clamp(limit_commands, 0, 10);
        return std::clamp(limit_other, 0, 10);
    }

    void setCategoryLimit(const std::wstring& key, int val) {
        int clamped = std::clamp(val, 0, 10);
        std::wstring k = normalizeCategoryKey(key);
        if (k == L"apps")          limit_apps = clamped;
        else if (k == L"settings") limit_settings = clamped;
        else if (k == L"files")    limit_files = clamped;
        else if (k == L"commands") limit_commands = clamped;
        else if (k == L"other")    limit_other = clamped;
    }
    

    // [Appearance] — Surface, Geometry & Typography
    int win_width = 680;
    int header_height = 56;
    int row_height = 46;
    int corner_radius = 12;
    int item_radius = 10;
    int opacity = 242;
    bool glass_blur = true;
    int border_style = 1;
    int padding_mode = 1;
    int row_gap = 2;
    std::wstring font_family = L"Segoe UI";
    int font_size = 16;
    int y_offset_percent = 20;
    COLORREF bg_color = RGB(22, 22, 28);
    COLORREF accent_color = RGB(99, 179, 237);
    bool custom_text_color_enabled = false;
    COLORREF text_color = RGB(242, 244, 250);

    // [Appearance] — Search Bar & Input Controls
    int search_box_pos = 0;
    bool show_settings_icon = true;
    bool show_search_icon = true;
    bool chip_replaces_search_icon = true;
    int chip_style = 0;
    bool show_placeholder = true;
    std::wstring placeholder_text = L"Search or type ? to ask...";
    int caret_style = 0;
    bool caret_blink = true;
    int header_divider = 1;

    // [Appearance] — Launcher, Suggestions & Quick-Dock
    int launcher_style = 0;
    int dock_style = 0;
    int dock_position = 0;
    bool categorize_results = false;
    int selection_style = 0;
    bool show_subtitles = true;
    bool show_type_labels = true;
    bool show_selection_arrow = true;
    bool highlight_matches = true;
    bool show_quick_numbers = false;

    // [Appearance] — Icons
    int icon_mode = 0;
    int icon_tint = 0;
    int icon_size = 16;

    // [QuickDock]
    std::vector<DockItemDef> dock_items;

    // [IconPresets]
    std::map<std::wstring, int> icon_presets;

    // [Folders]
    std::vector<std::wstring> search_folders;

    // [Bangs]
    std::vector<BangDef> bangs;

    // [Commands]
    std::vector<CustomCmdDef> custom_commands;

    // [Hidden]
    std::set<std::wstring> hidden_ids;

    // [Habits]
    std::map<std::wstring, int> url_habits;

    // [Frecency]
    std::map<std::wstring, FrecencyEntry> frecency;

    static const std::vector<ThemePreset>& getBuiltInThemes() {
        static const std::vector<ThemePreset> themes = {
            { L"Midnight Glass",   RGB(22, 22, 28),    RGB(99, 179, 237),  true,  242, 12, 1, 0 },
            { L"OLED Pitch",       RGB(9, 9, 12),      RGB(167, 139, 250), false, 252, 12, 1, 0 },
            { L"Linear Slate",     RGB(24, 25, 32),    RGB(129, 140, 248), false, 248, 10, 1, 2 },
            { L"Nord Frost",       RGB(46, 52, 64),    RGB(136, 192, 208), true,  244, 12, 1, 0 },
            { L"Catppuccin Mocha", RGB(30, 30, 46),    RGB(180, 190, 254), true,  245, 14, 1, 0 },
            { L"Rose Pine",        RGB(25, 23, 36),    RGB(235, 188, 186), false, 248, 12, 1, 1 },
            { L"Emerald Carbon",   RGB(20, 24, 25),    RGB(52, 211, 153),  false, 248, 10, 1, 3 },
            { L"Minimal Paper",    RGB(244, 245, 247), RGB(37, 99, 235),   false, 250, 12, 1, 0 }
        };
        return themes;
    }

    bool isLightTheme() const {
        double luma = 0.299 * GetRValue(bg_color) + 0.587 * GetGValue(bg_color) + 0.114 * GetBValue(bg_color);
        return luma > 150.0;
    }

    COLORREF effectiveTextColor() const {
        if (custom_text_color_enabled) return text_color;
        return isLightTheme() ? RGB(24, 26, 32) : RGB(242, 244, 250);
    }

    COLORREF effectiveMutedColor() const {
        return isLightTheme() ? RGB(104, 112, 128) : RGB(140, 146, 162);
    }

    static std::wstring getExeDir() {
        static const std::wstring cached = []() -> std::wstring {
            std::wstring buf(MAX_PATH, L'\0');
            for (;;) {
                DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
                if (len == 0) return L".";
                if (len < buf.size() - 1) {
                    buf.resize(len);
                    break;
                }
                if (buf.size() >= 32768) {
                    buf.resize(len);
                    break;
                }
                buf.resize(buf.size() * 2);
            }
            size_t pos = buf.find_last_of(L"\\/");
            return (pos == std::wstring::npos) ? L"." : buf.substr(0, pos);
        }();
        return cached;
    }

    static std::string toUtf8(const std::wstring& w) {
        if (w.empty()) return {};
        int sz = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
        if (sz <= 0) return {};
        std::string out(static_cast<size_t>(sz), '\0');
        WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), sz, nullptr, nullptr);
        return out;
    }

    static std::wstring fromUtf8(const std::string& s) {
        if (s.empty()) return {};
        int sz = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
        if (sz <= 0) return {};
        std::wstring out(static_cast<size_t>(sz), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), sz);
        return out;
    }

    static std::wstring trim(const std::wstring& s) {
        size_t a = s.find_first_not_of(L" \t\r\n");
        if (a == std::wstring::npos) return L"";
        size_t b = s.find_last_not_of(L" \t\r\n");
        return s.substr(a, b - a + 1);
    }

    static std::wstring sanitizeIniField(const std::wstring& raw, bool stripEq = false) {
        std::wstring out;
        out.reserve(raw.size());
        for (wchar_t c : raw) {
            if (c == L'\r' || c == L'\n' || c == L'\0') continue;
            if (stripEq && c == L'=') continue;
            out.push_back(c);
        }
        return out;
    }

    static bool parseBool(const std::wstring& val) {
        std::wstring low = trim(val);
        for (auto& c : low) c = static_cast<wchar_t>(towlower(c));
        return (low == L"1" || low == L"true" || low == L"yes" || low == L"on");
    }

    // ==================== AI TIER, QUOTA & FALLBACK HELPERS ====================
    static std::wstring normalizeModelId(const std::wstring& raw) {
        std::wstring s = trim(raw);
        for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
        if (s.rfind(L"models/", 0) == 0) s = s.substr(7);
        return s;
    }

    static bool isModelFreeByDefault(const std::wstring& modelId) {
        std::wstring m = normalizeModelId(modelId);
        if (m.empty()) return false;

        // Explicitly paid / non-free-text families
        static const wchar_t* kPaidTokens[] = {
            L"ultra", L"carbon", L"argon", L"neon", L"pro",
            L"imagen", L"veo", L"lyria", L"-image", L"image-",
            L"-tts", L"audio", L"robotics", L"computer-use",
            L"deep-research", L"embedding", L"aqa"
        };
        for (const wchar_t* tok : kPaidTokens) {
            if (m.find(tok) != std::wstring::npos) return false;
        }

        // Known free-tier Gemini / Gemma chat families
        if (m.find(L"hydrogen") != std::wstring::npos ||
            m.find(L"flash-lite") != std::wstring::npos ||
            m.find(L"flash") != std::wstring::npos ||
            m.find(L"gemma") != std::wstring::npos) {
            return true;
        }
        return false;
    }

    ModelQuotaSpec getModelQuotaSpec(const std::wstring& modelId) const {
        std::wstring m = normalizeModelId(modelId);
        auto it = ai_model_quotas.find(m);
        if (it != ai_model_quotas.end()) {
            return it->second;
        }
        if (ai_paid_detected.count(m) > 0) {
            return ModelQuotaSpec{ false, 0, 0 };
        }
        if (!isModelFreeByDefault(m)) {
            return ModelQuotaSpec{ false, 0, 0 };
        }
        if (m.find(L"gemma") != std::wstring::npos) {
            return ModelQuotaSpec{ true, 30, 14400 };
        }
        if (m.find(L"flash-lite") != std::wstring::npos) {
            return ModelQuotaSpec{ true, 15, 1000 };
        }
        if (m.find(L"hydrogen") != std::wstring::npos) {
            return ModelQuotaSpec{ true, 10, 250 };
        }
        if (m.find(L"2.5-flash") != std::wstring::npos || m.find(L"3.") != std::wstring::npos) {
            return ModelQuotaSpec{ true, 10, 250 };
        }
        return ModelQuotaSpec{ true, 10, 250 };
    }

    bool isModelAllowedByTier(const std::wstring& modelId, int tierOverride = -1) const {
        int tier = (tierOverride >= 0) ? tierOverride : ai_model_tier;
        if (tier == 1) return true; // All Models
        bool isFree = getModelQuotaSpec(modelId).is_free;
        return (tier == 0) ? isFree : !isFree;
    }

    void setDefaultAiFallbacks() {
        ai_fallback_models = {
            L"gemini-4-hydrogen",
            L"gemini-3.8-flash",
            L"gemini-3.6-flash",
            L"gemini-3.5-flash-lite",
            L"gemini-3.1-flash-lite",
            L"gemini-2.5-flash-lite"
        };
    }

    static std::wstring joinFallbackModels(const std::vector<std::wstring>& list) {
        std::wstring out;
        for (size_t i = 0; i < list.size(); ++i) {
            if (i > 0) out += L", ";
            out += list[i];
        }
        return out;
    }

    static std::vector<std::wstring> parseFallbackModels(const std::wstring& raw) {
        std::vector<std::wstring> out;
        std::set<std::wstring> seen;
        std::wstring cur;
        auto pushCur = [&]() {
            std::wstring m = normalizeModelId(cur);
            cur.clear();
            if (!m.empty() && seen.insert(m).second) out.push_back(std::move(m));
        };
        for (wchar_t c : raw) {
            if (c == L',' || c == L';' || c == L'\n' || c == L'\r') pushCur();
            else cur.push_back(c);
        }
        pushCur();
        return out;
    }

    static COLORREF defaultBangColor(const std::wstring& trigger) {
        std::wstring low = trim(trigger);
        for (auto& c : low) c = static_cast<wchar_t>(towlower(c));
        if (low == L"g")   return RGB(66, 133, 244);
        if (low == L"yt")  return RGB(239, 68, 68);
        if (low == L"w")   return RGB(156, 163, 175);
        if (low == L"gh")  return RGB(139, 92, 246);
        if (low == L"ddg") return RGB(249, 115, 22);
        return RGB(59, 130, 246);
    }

    bool hasDockAction(const std::wstring& action) const {
        std::wstring target = trim(action);
        for (auto& c : target) c = static_cast<wchar_t>(towlower(c));
        if (target.empty()) return false;
        for (const auto& d : dock_items) {
            std::wstring cur = trim(d.action);
            for (auto& c : cur) c = static_cast<wchar_t>(towlower(c));
            if (cur == target) return true;
        }
        return false;
    }

    bool toggleDockItem(const std::wstring& label, const std::wstring& action) {
        std::wstring target = sanitizeIniField(trim(action));
        std::wstring targetLow = target;
        for (auto& c : targetLow) c = static_cast<wchar_t>(towlower(c));
        if (targetLow.empty()) return false;

        for (auto it = dock_items.begin(); it != dock_items.end(); ++it) {
            std::wstring cur = trim(it->action);
            for (auto& c : cur) c = static_cast<wchar_t>(towlower(c));
            if (cur == targetLow) {
                dock_items.erase(it);
                return false;
            }
        }
        std::wstring cleanLbl = sanitizeIniField(trim(label));
        if (cleanLbl.size() > 26) cleanLbl = cleanLbl.substr(0, 24) + L"..";
        for (auto& c : cleanLbl) if (c == L'|') c = L'-';
        dock_items.push_back({ cleanLbl.empty() ? target : cleanLbl, target });
        return true;
    }
    static std::wstring encryptSecret(const std::wstring& plain) {
        if (plain.empty()) return L"";
        std::string utf8 = toUtf8(plain);
        if (utf8.empty()) return L"";

        DATA_BLOB inBlob{ static_cast<DWORD>(utf8.size()), reinterpret_cast<BYTE*>(utf8.data()) };
        DATA_BLOB outBlob{};
        BOOL ok = CryptProtectData(&inBlob, L"QuickPaletteKey", nullptr, nullptr, nullptr,
            CRYPTPROTECT_UI_FORBIDDEN, &outBlob);
        SecureZeroMemory(utf8.data(), utf8.size());
        if (!ok) return L"";

        static const wchar_t* hex = L"0123456789ABCDEF";
        std::wstring res;
        res.reserve(static_cast<size_t>(outBlob.cbData) * 2);
        for (DWORD i = 0; i < outBlob.cbData; ++i) {
            res.push_back(hex[outBlob.pbData[i] >> 4]);
            res.push_back(hex[outBlob.pbData[i] & 0x0F]);
        }
        LocalFree(outBlob.pbData);
        return res;
    }

    static std::wstring decryptSecret(const std::wstring& hexStr) {
        if (hexStr.size() < 2 || (hexStr.size() % 2) != 0) return L"";
        std::vector<BYTE> bytes;
        bytes.reserve(hexStr.size() / 2);
        auto hexVal = [](wchar_t c) -> int {
            if (c >= L'0' && c <= L'9') return c - L'0';
            if (c >= L'A' && c <= L'F') return 10 + (c - L'A');
            if (c >= L'a' && c <= L'f') return 10 + (c - L'a');
            return -1;
        };
        for (size_t i = 0; i < hexStr.size(); i += 2) {
            int hi = hexVal(hexStr[i]);
            int lo = hexVal(hexStr[i + 1]);
            if (hi < 0 || lo < 0) return L"";
            bytes.push_back(static_cast<BYTE>((hi << 4) | lo));
        }

        DATA_BLOB inBlob{ static_cast<DWORD>(bytes.size()), bytes.data() };
        DATA_BLOB outBlob{};
        if (!CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob))
            return L"";

        std::string utf8(reinterpret_cast<char*>(outBlob.pbData), outBlob.cbData);
        SecureZeroMemory(outBlob.pbData, outBlob.cbData);
        LocalFree(outBlob.pbData);

        std::wstring plain = fromUtf8(utf8);
        if (!utf8.empty()) SecureZeroMemory(utf8.data(), utf8.size());
        return plain;
    }

    static std::wstring normalizePrefix(std::wstring q) {
        q = trim(q);
        for (auto& c : q) c = static_cast<wchar_t>(towlower(c));
        if (q.size() > 12) q = q.substr(0, 12);
        return q;
    }

    static int calcRecencyMultiplier(long long lastUsed, long long now) {
        long long age = std::max(0LL, now - lastUsed);
        if (age < 3600) return 4;
        if (age < 86400) return 3;
        if (age < 86400 * 7) return 2;
        return 1;
    }

    void pruneFrecency() {
        if (frecency.size() <= kMaxFrecencyEntries) return;
        std::vector<std::pair<std::wstring, FrecencyEntry>> items(frecency.begin(), frecency.end());
        long long now = static_cast<long long>(std::time(nullptr));
        auto rank = [now](const FrecencyEntry& e) -> long long {
            return static_cast<long long>(e.count) * calcRecencyMultiplier(e.last_used, now) * 1000LL +
                   (e.last_used / 3600LL);
        };
        std::sort(items.begin(), items.end(), [&](const auto& a, const auto& b) {
            return rank(a.second) > rank(b.second);
        });
        size_t keep = kMaxFrecencyEntries - 40;
        frecency.clear();
        for (size_t i = 0; i < std::min(keep, items.size()); ++i) {
            frecency.emplace(std::move(items[i].first), items[i].second);
        }
    }

    void pruneHabits() {
        if (url_habits.size() <= kMaxHabitEntries) return;
        std::vector<std::pair<std::wstring, int>> items(url_habits.begin(), url_habits.end());
        std::sort(items.begin(), items.end(), [](const auto& a, const auto& b) {
            return a.second > b.second;
        });
        size_t keep = kMaxHabitEntries - 20;
        url_habits.clear();
        for (size_t i = 0; i < std::min(keep, items.size()); ++i) {
            url_habits.emplace(std::move(items[i].first), items[i].second);
        }
    }

    void recordUsage(const std::wstring& queryText, const std::wstring& itemId) {
        if (itemId.empty() || itemId == L"fallback:web" || itemId == L"calc:result" ||
            itemId == L"qa:ask" || itemId.rfind(L"qa:hist:", 0) == 0 ||
            itemId.rfind(L"cb:", 0) == 0)
            return;
        long long now = static_cast<long long>(std::time(nullptr));

        auto& g = frecency[L"g|" + itemId];
        g.count++;
        g.last_used = now;

        std::wstring pref = normalizePrefix(queryText);
        if (!pref.empty()) {
            auto& p = frecency[L"p|" + pref + L"|" + itemId];
            p.count++;
            p.last_used = now;
        }
        if (frecency.size() > kMaxFrecencyEntries) pruneFrecency();
    }

    int getFrecencyBoost(const std::wstring& queryText, const std::wstring& itemId) const {
        if (itemId.empty()) return 0;
        long long now = static_cast<long long>(std::time(nullptr));
        int boost = 0;

        auto git = frecency.find(L"g|" + itemId);
        if (git != frecency.end()) {
            int mult = calcRecencyMultiplier(git->second.last_used, now);
            boost += std::min(git->second.count * 25 * mult, 350);
        }

        std::wstring pref = normalizePrefix(queryText);
        if (!pref.empty()) {
            auto pit = frecency.find(L"p|" + pref + L"|" + itemId);
            if (pit != frecency.end()) {
                int mult = calcRecencyMultiplier(pit->second.last_used, now);
                boost += std::min(pit->second.count * 70 * mult, 600);
            }
        }
        return boost;
    }

    static COLORREF parseHexColor(const std::wstring& hex, COLORREF fallback) {
        std::wstring s = trim(hex);
        if (!s.empty() && s[0] == L'#') s = s.substr(1);
        if (s.size() != 6) return fallback;
        unsigned int rgb = 0;
        for (wchar_t c : s) {
            rgb <<= 4;
            if (c >= L'0' && c <= L'9') rgb |= static_cast<unsigned int>(c - L'0');
            else if (c >= L'A' && c <= L'F') rgb |= static_cast<unsigned int>(10 + (c - L'A'));
            else if (c >= L'a' && c <= L'f') rgb |= static_cast<unsigned int>(10 + (c - L'a'));
            else return fallback;
        }
        return RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
    }

    static std::wstring colorToHex(COLORREF c) {
        wchar_t buf[16]{};
        swprintf_s(buf, L"#%02X%02X%02X", GetRValue(c), GetGValue(c), GetBValue(c));
        return buf;
    }

    void setDefaultDock() {
        dock_items = {
            { L"Ask AI",     L"internal:ask" },
            { L"Clipboard",  L"internal:clipboard" },
            { L"Calculator", L"calc.exe" },
            { L"Settings",   L"internal:settings" },
            { L"Lock PC",    L"internal:lock" }
        };
    }

    void setDefaults() {
        hotkey = L"Ctrl+Space";
        open_with_win_key = true;
        run_at_startup = false;
        animations = true;
        anim_speed = 6;
        anim_fade = true;
        anim_height = true;
        anim_selection = true;
        anim_scroll = true;
        max_results = 8;

        gemini_model = L"gemini-4-hydrogen";
        ai_model_tier = 0;
        ai_auto_fallback = true;
        ai_web_search = true;
        setDefaultAiFallbacks();
        ai_model_quotas.clear();
        ai_paid_detected.clear();
        ai_input_pos = 1;
        chat_style = 0;
        chat_show_model = true;
        chat_max_height_pct = 62;
        chat_line_spacing = 1;
        chat_code_style = 0;
        chat_scrollbar_style = 0;

        clipboard_enabled = true;
        clipboard_max_items = 30;
        clipboard_persist = true;

        win_width = 680;
        header_height = 56;
        row_height = 46;
        corner_radius = 12;
        item_radius = 10;
        opacity = 242;
        glass_blur = true;
        border_style = 1;
        padding_mode = 1;
        row_gap = 2;
        font_family = L"Segoe UI";
        font_size = 16;
        y_offset_percent = 20;
        bg_color = RGB(22, 22, 28);
        accent_color = RGB(99, 179, 237);
        custom_text_color_enabled = false;
        text_color = RGB(242, 244, 250);

        search_box_pos = 0;
        show_settings_icon = true;
        show_search_icon = true;
        chip_replaces_search_icon = true;
        chip_style = 0;
        show_placeholder = true;
        placeholder_text = L"Search or type ? to ask...";
        caret_style = 0;
        caret_blink = true;
        header_divider = 1;

        launcher_style = 0;
        dock_style = 0;
        dock_position = 0;
        categorize_results = false;
        selection_style = 0;
        show_subtitles = true;
        show_type_labels = true;
        show_selection_arrow = true;
        highlight_matches = true;
        show_quick_numbers = false;

        icon_mode = 0;
        icon_tint = 0;
        icon_size = 16;

        setDefaultDock();
        icon_presets.clear();

        search_folders.clear();
        wchar_t userProfile[MAX_PATH]{};
        if (GetEnvironmentVariableW(L"USERPROFILE", userProfile, MAX_PATH)) {
            std::wstring up(userProfile);
            search_folders.push_back(up + L"\\Desktop");
            search_folders.push_back(up + L"\\Documents");
            search_folders.push_back(up + L"\\Downloads");
        }

        bangs = {
            {L"g",  L"Google",     L"https://www.google.com/search?q={q}",                     RGB(66, 133, 244)},
            {L"yt", L"YouTube",    L"https://www.youtube.com/results?search_query={q}",        RGB(239, 68, 68)},
            {L"w",  L"Wikipedia",  L"https://en.wikipedia.org/wiki/Special:Search?search={q}", RGB(156, 163, 175)},
            {L"gh", L"GitHub",     L"https://github.com/search?q={q}",                         RGB(139, 92, 246)},
            {L"ddg",L"DuckDuckGo", L"https://duckduckgo.com/?q={q}",                           RGB(249, 115, 22)}
        };

        custom_commands = {
            {L"Open Notepad", L"notepad.exe"},
            {L"Open Task Manager", L"taskmgr.exe"},
            {L"Open Command Prompt", L"cmd.exe"}
        };
    }

    void load() {
        ini_path = getExeDir() + L"\\config.ini";
        std::ifstream f(std::filesystem::path(ini_path), std::ios::binary);
        if (!f.is_open()) {
            setDefaults();
            save();
            return;
        }

        setDefaults();
        gemini_api_key.clear();
        ai_fallback_models.clear();
        ai_model_quotas.clear();
        ai_paid_detected.clear();
        search_folders.clear();
        bangs.clear();
        custom_commands.clear();
        dock_items.clear();
        icon_presets.clear();
        hidden_ids.clear();
        url_habits.clear();
        frecency.clear();

        bool sawDockSection = false;
        bool sawFallbackKey = false;
        bool firstLine = true;
        std::string line_utf8;
        std::wstring section;
        while (std::getline(f, line_utf8)) {
            if (firstLine) {
                firstLine = false;
                if (line_utf8.size() >= 3 &&
                    static_cast<unsigned char>(line_utf8[0]) == 0xEF &&
                    static_cast<unsigned char>(line_utf8[1]) == 0xBB &&
                    static_cast<unsigned char>(line_utf8[2]) == 0xBF) {
                    line_utf8.erase(0, 3);
                }
            }

            std::wstring line = trim(fromUtf8(line_utf8));
            if (line.empty() || line[0] == L';' || line[0] == L'#') continue;
            if (line.front() == L'[' && line.back() == L']') {
                section = line.substr(1, line.size() - 2);
                if (section == L"QuickDock") sawDockSection = true;
                continue;
            }
            size_t eq = line.find(L'=');
            if (eq == std::wstring::npos) continue;
            std::wstring key = trim(line.substr(0, eq));
            std::wstring val = trim(line.substr(eq + 1));

            if (section == L"General") {
                if (key == L"hotkey" && !val.empty()) hotkey = val;
                else if (key == L"open_with_win_key") open_with_win_key = parseBool(val);
                else if (key == L"run_at_startup") run_at_startup = parseBool(val);
                else if (key == L"animations") animations = parseBool(val);
                else if (key == L"anim_speed") anim_speed = std::clamp(_wtoi(val.c_str()), 1, 10);
                else if (key == L"anim_fade") anim_fade = parseBool(val);
                else if (key == L"anim_height") anim_height = parseBool(val);
                else if (key == L"anim_selection") anim_selection = parseBool(val);
                else if (key == L"anim_scroll") anim_scroll = parseBool(val);
                else if (key == L"max_results") max_results = std::clamp(_wtoi(val.c_str()), 3, 15);
            } else if (section == L"AI") {
                if (key == L"api_key_enc") gemini_api_key = decryptSecret(val);
                else if (key == L"model" && !val.empty()) gemini_model = val;
                else if (key == L"model_tier") ai_model_tier = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"auto_fallback") ai_auto_fallback = parseBool(val);
                else if (key == L"web_search") ai_web_search = parseBool(val);
                else if (key == L"fallback_models") {
                    sawFallbackKey = true;
                    ai_fallback_models = parseFallbackModels(val);
                }
                else if (key == L"ai_input_pos") ai_input_pos = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"chat_style") chat_style = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"chat_show_model") chat_show_model = parseBool(val);
                else if (key == L"chat_max_height_pct") chat_max_height_pct = std::clamp(_wtoi(val.c_str()), 35, 80);
                else if (key == L"chat_line_spacing") chat_line_spacing = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"chat_code_style") chat_code_style = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"chat_scrollbar_style") chat_scrollbar_style = std::clamp(_wtoi(val.c_str()), 0, 2);
            } else if (section == L"AIQuotas") {
                std::wstring m = normalizeModelId(key);
                if (!m.empty()) {
                    size_t p1 = val.find(L'|');
                    size_t p2 = (p1 != std::wstring::npos) ? val.find(L'|', p1 + 1) : std::wstring::npos;
                    if (p1 != std::wstring::npos && p2 != std::wstring::npos) {
                        ModelQuotaSpec q;
                        q.is_free = parseBool(val.substr(0, p1));
                        q.rpm = std::clamp(_wtoi(val.substr(p1 + 1, p2 - p1 - 1).c_str()), 0, 10000);
                        q.rpd = std::clamp(_wtoi(val.substr(p2 + 1).c_str()), 0, 1000000);
                        ai_model_quotas[m] = q;
                    }
                }
            } else if (section == L"AIPaidModels") {
                std::wstring m = normalizeModelId(val);
                if (!m.empty()) ai_paid_detected.insert(m);
            } else if (section == L"Clipboard") {
                if (key == L"enabled") clipboard_enabled = parseBool(val);
                else if (key == L"max_items") clipboard_max_items = std::clamp(_wtoi(val.c_str()), 5, 100);
                else if (key == L"persist") clipboard_persist = parseBool(val);
            } 
            else if (section == L"SuggestionLimits") {
                if (key == L"order")         category_order = parseCategoryOrder(val);
                else if (key == L"apps")     limit_apps     = parseClampedLimit(val, 4);
                else if (key == L"settings") limit_settings = parseClampedLimit(val, 2);
                else if (key == L"files")    limit_files    = parseClampedLimit(val, 2);
                else if (key == L"commands") limit_commands = parseClampedLimit(val, 2);
                else if (key == L"other")    limit_other    = parseClampedLimit(val, 2);
            }
            
            else if (section == L"Appearance") {
                if (key == L"width") win_width = std::clamp(_wtoi(val.c_str()), 450, 1000);
                else if (key == L"header_height") header_height = std::clamp(_wtoi(val.c_str()), 42, 80);
                else if (key == L"row_height") row_height = std::clamp(_wtoi(val.c_str()), 34, 64);
                else if (key == L"corner_radius") corner_radius = std::clamp(_wtoi(val.c_str()), 0, 24);
                else if (key == L"item_radius") item_radius = std::clamp(_wtoi(val.c_str()), 0, 18);
                else if (key == L"opacity") opacity = std::clamp(_wtoi(val.c_str()), 140, 255);
                else if (key == L"glass_blur") glass_blur = parseBool(val);
                else if (key == L"border_style") border_style = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"padding_mode") padding_mode = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"row_gap") row_gap = std::clamp(_wtoi(val.c_str()), 0, 8);
                else if (key == L"font_family" && !val.empty()) font_family = val;
                else if (key == L"font_size") font_size = std::clamp(_wtoi(val.c_str()), 12, 22);
                else if (key == L"y_offset_percent") y_offset_percent = std::clamp(_wtoi(val.c_str()), 0, 45);
                else if (key == L"launcher_style") launcher_style = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"chat_style") chat_style = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"bg_color") bg_color = parseHexColor(val, bg_color);
                else if (key == L"accent_color") accent_color = parseHexColor(val, accent_color);
                else if (key == L"custom_text_color_enabled") custom_text_color_enabled = parseBool(val);
                else if (key == L"text_color") text_color = parseHexColor(val, text_color);
                else if (key == L"search_box_pos") search_box_pos = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"show_settings_icon") show_settings_icon = parseBool(val);
                else if (key == L"show_search_icon") show_search_icon = parseBool(val);
                else if (key == L"chip_replaces_search_icon") chip_replaces_search_icon = parseBool(val);
                else if (key == L"chip_style") chip_style = std::clamp(_wtoi(val.c_str()), 0, 3);
                else if (key == L"show_placeholder") show_placeholder = parseBool(val);
                else if (key == L"placeholder_text") placeholder_text = val;
                else if (key == L"caret_style") caret_style = std::clamp(_wtoi(val.c_str()), 0, 4);
                else if (key == L"caret_blink") caret_blink = parseBool(val);
                else if (key == L"header_divider") header_divider = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"dock_style") dock_style = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"dock_position") dock_position = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"categorize_results") categorize_results = parseBool(val);
                else if (key == L"selection_style") selection_style = std::clamp(_wtoi(val.c_str()), 0, 4);
                else if (key == L"show_subtitles") show_subtitles = parseBool(val);
                else if (key == L"show_type_labels") show_type_labels = parseBool(val);
                else if (key == L"show_selection_arrow") show_selection_arrow = parseBool(val);
                else if (key == L"highlight_matches") highlight_matches = parseBool(val);
                else if (key == L"show_quick_numbers") show_quick_numbers = parseBool(val);
                else if (key == L"icon_mode") icon_mode = std::clamp(_wtoi(val.c_str()), 0, 3);
                else if (key == L"icon_tint") icon_tint = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"icon_size") icon_size = std::clamp(_wtoi(val.c_str()), 12, 22);
            } else if (section == L"QuickDock") {
                size_t pipe = val.find(L'|');
                if (pipe != std::wstring::npos) {
                    std::wstring lbl = trim(val.substr(0, pipe));
                    std::wstring act = trim(val.substr(pipe + 1));
                    if (!lbl.empty() && !act.empty()) dock_items.push_back({ lbl, act });
                }
            } else if (section == L"IconPresets") {
                if (!key.empty()) icon_presets[key] = std::clamp(_wtoi(val.c_str()), 0, 4);
            } else if (section == L"Folders") {
                if (!val.empty()) search_folders.push_back(val);
            } else if (section == L"Bangs") {
                size_t pipe = val.find(L'|');
                if (pipe != std::wstring::npos && !key.empty()) {
                    BangDef b;
                    b.trigger = key;
                    b.label = trim(val.substr(0, pipe));
                    b.url_template = trim(val.substr(pipe + 1));
                    b.color = defaultBangColor(key);
                    if (!b.label.empty() && !b.url_template.empty()) bangs.push_back(std::move(b));
                }
            } else if (section == L"Commands") {
                if (!key.empty() && !val.empty()) custom_commands.push_back({ key, val });
            } else if (section == L"Hidden") {
                if (!val.empty()) hidden_ids.insert(val);
            } else if (section == L"Habits") {
                int cnt = _wtoi(val.c_str());
                if (!key.empty() && cnt > 0) url_habits[key] = cnt;
            } else if (section == L"Frecency") {
                size_t comma = val.find(L',');
                if (comma != std::wstring::npos && !key.empty()) {
                    FrecencyEntry e;
                    e.count = _wtoi(val.substr(0, comma).c_str());
                    e.last_used = _wtoi64(val.substr(comma + 1).c_str());
                    if (e.count > 0) frecency[key] = e;
                }
            }
        }

        if (!sawDockSection) setDefaultDock();
        if (!sawFallbackKey) setDefaultAiFallbacks();
        if (frecency.size() > kMaxFrecencyEntries) pruneFrecency();
        if (url_habits.size() > kMaxHabitEntries) pruneHabits();
    }

    void save() const {
        std::wstring targetPath = ini_path.empty() ? (getExeDir() + L"\\config.ini") : ini_path;
        std::wstring tmpPath = targetPath + L".tmp";

        std::ofstream f(std::filesystem::path(tmpPath), std::ios::binary | std::ios::trunc);
        if (!f.is_open()) return;

        auto bStr = [](bool v) { return v ? "true" : "false"; };
        auto sVal = [](const std::wstring& w) { return toUtf8(sanitizeIniField(w, false)); };
        auto sKey = [](const std::wstring& w) { return toUtf8(sanitizeIniField(w, true)); };

        f << "[General]\n";
        f << "hotkey=" << sVal(hotkey) << "\n";
        f << "open_with_win_key=" << bStr(open_with_win_key) << "\n";
        f << "run_at_startup=" << bStr(run_at_startup) << "\n";
        f << "animations=" << bStr(animations) << "\n";
        f << "anim_speed=" << anim_speed << "\n";
        f << "anim_fade=" << bStr(anim_fade) << "\n";
        f << "anim_height=" << bStr(anim_height) << "\n";
        f << "anim_selection=" << bStr(anim_selection) << "\n";
        f << "anim_scroll=" << bStr(anim_scroll) << "\n";
        f << "max_results=" << max_results << "\n\n";

        f << "[AI]\n";
        f << "model=" << sVal(gemini_model) << "\n";
        f << "model_tier=" << ai_model_tier << "\n";
        f << "auto_fallback=" << bStr(ai_auto_fallback) << "\n";
        f << "web_search=" << bStr(ai_web_search) << "\n";
        f << "fallback_models=" << sVal(joinFallbackModels(ai_fallback_models)) << "\n";
        f << "ai_input_pos=" << ai_input_pos << "\n";
        f << "chat_style=" << chat_style << "\n";
        f << "chat_show_model=" << bStr(chat_show_model) << "\n";
        f << "chat_max_height_pct=" << chat_max_height_pct << "\n";
        f << "chat_line_spacing=" << chat_line_spacing << "\n";
        f << "chat_code_style=" << chat_code_style << "\n";
        f << "chat_scrollbar_style=" << chat_scrollbar_style << "\n";
        if (!gemini_api_key.empty())
            f << "api_key_enc=" << toUtf8(encryptSecret(gemini_api_key)) << "\n";
        f << "\n";

        if (!ai_model_quotas.empty()) {
            f << "[AIQuotas]\n";
            for (const auto& [m, q] : ai_model_quotas)
                f << sKey(m) << "=" << (q.is_free ? 1 : 0) << "|" << q.rpm << "|" << q.rpd << "\n";
            f << "\n";
        }

        if (!ai_paid_detected.empty()) {
            f << "[AIPaidModels]\n";
            int pIdx = 1;
            for (const auto& m : ai_paid_detected)
                f << "m" << pIdx++ << "=" << sVal(m) << "\n";
            f << "\n";
        }

        f << "[Clipboard]\n";
        f << "enabled=" << bStr(clipboard_enabled) << "\n";
        f << "max_items=" << clipboard_max_items << "\n";
        f << "persist=" << bStr(clipboard_persist) << "\n\n";

        f << "\n[SuggestionLimits]\n";
        f << "order="    << toUtf8(joinCategoryOrder(category_order)) << "\n";
        f << "apps="     << std::clamp(limit_apps, 0, 10)     << "\n";
        f << "settings=" << std::clamp(limit_settings, 0, 10) << "\n";
        f << "files="    << std::clamp(limit_files, 0, 10)    << "\n";
        f << "commands=" << std::clamp(limit_commands, 0, 10) << "\n";
        f << "other="    << std::clamp(limit_other, 0, 10)    << "\n";

        f << "[Appearance]\n";
        f << "width=" << win_width << "\n";
        f << "header_height=" << header_height << "\n";
        f << "row_height=" << row_height << "\n";
        f << "corner_radius=" << corner_radius << "\n";
        f << "item_radius=" << item_radius << "\n";
        f << "opacity=" << opacity << "\n";
        f << "glass_blur=" << bStr(glass_blur) << "\n";
        f << "border_style=" << border_style << "\n";
        f << "padding_mode=" << padding_mode << "\n";
        f << "row_gap=" << row_gap << "\n";
        f << "font_family=" << sVal(font_family) << "\n";
        f << "font_size=" << font_size << "\n";
        f << "y_offset_percent=" << y_offset_percent << "\n";
        f << "bg_color=" << toUtf8(colorToHex(bg_color)) << "\n";
        f << "accent_color=" << toUtf8(colorToHex(accent_color)) << "\n";
        f << "custom_text_color_enabled=" << bStr(custom_text_color_enabled) << "\n";
        f << "text_color=" << toUtf8(colorToHex(text_color)) << "\n";
        f << "search_box_pos=" << search_box_pos << "\n";
        f << "show_settings_icon=" << bStr(show_settings_icon) << "\n";
        f << "show_search_icon=" << bStr(show_search_icon) << "\n";
        f << "chip_replaces_search_icon=" << bStr(chip_replaces_search_icon) << "\n";
        f << "chip_style=" << chip_style << "\n";
        f << "show_placeholder=" << bStr(show_placeholder) << "\n";
        f << "placeholder_text=" << sVal(placeholder_text) << "\n";
        f << "caret_style=" << caret_style << "\n";
        f << "caret_blink=" << bStr(caret_blink) << "\n";
        f << "header_divider=" << header_divider << "\n";
        f << "launcher_style=" << launcher_style << "\n";
        f << "dock_style=" << dock_style << "\n";
        f << "dock_position=" << dock_position << "\n";
        f << "categorize_results=" << bStr(categorize_results) << "\n";
        f << "selection_style=" << selection_style << "\n";
        f << "show_subtitles=" << bStr(show_subtitles) << "\n";
        f << "show_type_labels=" << bStr(show_type_labels) << "\n";
        f << "show_selection_arrow=" << bStr(show_selection_arrow) << "\n";
        f << "highlight_matches=" << bStr(highlight_matches) << "\n";
        f << "show_quick_numbers=" << bStr(show_quick_numbers) << "\n";
        f << "icon_mode=" << icon_mode << "\n";
        f << "icon_tint=" << icon_tint << "\n";
        f << "icon_size=" << icon_size << "\n\n";

        f << "[QuickDock]\n";
        for (size_t i = 0; i < dock_items.size(); ++i)
            f << "btn" << (i + 1) << "=" << sVal(dock_items[i].label) << "|" << sVal(dock_items[i].action) << "\n";
        f << "\n";

        f << "[IconPresets]\n";
        for (const auto& [k, v] : icon_presets)
            f << sKey(k) << "=" << v << "\n";
        f << "\n";

        f << "[Folders]\n";
        for (size_t i = 0; i < search_folders.size(); ++i)
            f << "dir" << (i + 1) << "=" << sVal(search_folders[i]) << "\n";
        f << "\n";

        f << "[Bangs]\n";
        for (const auto& b : bangs)
            f << sKey(b.trigger) << "=" << sVal(b.label) << "|" << sVal(b.url_template) << "\n";
        f << "\n";

        f << "[Commands]\n";
        for (const auto& c : custom_commands)
            f << sKey(c.name) << "=" << sVal(c.command) << "\n";
        f << "\n";

        f << "[Hidden]\n";
        int idx = 1;
        for (const auto& h : hidden_ids)
            f << "item" << idx++ << "=" << sVal(h) << "\n";
        f << "\n";

        f << "[Habits]\n";
        size_t habWritten = 0;
        for (const auto& [domain, count] : url_habits) {
            if (++habWritten > kMaxHabitEntries) break;
            f << sKey(domain) << "=" << count << "\n";
        }
        f << "\n";

        f << "[Frecency]\n";
        size_t freWritten = 0;
        for (const auto& [k, e] : frecency) {
            if (++freWritten > kMaxFrecencyEntries) break;
            f << sKey(k) << "=" << e.count << "," << e.last_used << "\n";
        }

        f.flush();
        bool writeOk = f.good();
        f.close();

        if (writeOk) {
            if (!MoveFileExW(tmpPath.c_str(), targetPath.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                DeleteFileW(tmpPath.c_str());
            }
        } else {
            DeleteFileW(tmpPath.c_str());
        }
    }

    bool parseHotkey(UINT& mods, UINT& vk) const {
        mods = 0;
        vk = 0;
        std::wstring s = hotkey;
        std::wstringstream ss(s);
        std::wstring tok;
        while (std::getline(ss, tok, L'+')) {
            tok = trim(tok);
            for (auto& c : tok) c = static_cast<wchar_t>(towlower(c));
            if (tok.empty()) continue;

            if (tok == L"ctrl" || tok == L"control") mods |= MOD_CONTROL;
            else if (tok == L"alt") mods |= MOD_ALT;
            else if (tok == L"shift") mods |= MOD_SHIFT;
            else if (tok == L"win" || tok == L"super") mods |= MOD_WIN;
            else if (tok == L"space") vk = VK_SPACE;
            else if (tok == L"tab") vk = VK_TAB;
            else if (tok == L"enter" || tok == L"return") vk = VK_RETURN;
            else if (tok == L"esc" || tok == L"escape") vk = VK_ESCAPE;
            else if (tok == L"backspace") vk = VK_BACK;
            else if (tok == L"delete" || tok == L"del") vk = VK_DELETE;
            else if (tok == L"insert" || tok == L"ins") vk = VK_INSERT;
            else if (tok == L"home") vk = VK_HOME;
            else if (tok == L"end") vk = VK_END;
            else if (tok == L"pgup" || tok == L"pageup") vk = VK_PRIOR;
            else if (tok == L"pgdn" || tok == L"pagedown") vk = VK_NEXT;
            else if (tok == L"up") vk = VK_UP;
            else if (tok == L"down") vk = VK_DOWN;
            else if (tok == L"left") vk = VK_LEFT;
            else if (tok == L"right") vk = VK_RIGHT;
            else if (tok.size() >= 2 && tok[0] == L'f' && iswdigit(tok[1])) {
                int fNum = _wtoi(tok.c_str() + 1);
                if (fNum >= 1 && fNum <= 24) vk = static_cast<UINT>(VK_F1 + (fNum - 1));
            } else if (tok.size() == 1) {
                wchar_t ch = tok[0];
                if ((ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9')) {
                    vk = static_cast<UINT>(towupper(ch));
                } else {
                    switch (ch) {
                    case L';':  vk = VK_OEM_1; break;
                    case L'=':  vk = VK_OEM_PLUS; break;
                    case L',':  vk = VK_OEM_COMMA; break;
                    case L'-':  vk = VK_OEM_MINUS; break;
                    case L'.':  vk = VK_OEM_PERIOD; break;
                    case L'/':  vk = VK_OEM_2; break;
                    case L'`':  vk = VK_OEM_3; break;
                    case L'[':  vk = VK_OEM_4; break;
                    case L'\\': vk = VK_OEM_5; break;
                    case L']':  vk = VK_OEM_6; break;
                    case L'\'': vk = VK_OEM_7; break;
                    default: break;
                    }
                }
            }
        }
        return (mods != 0 && vk != 0);
    }
};
