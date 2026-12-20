#pragma once
#include <windows.h>
#include <wincrypt.h>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <deque>
#include <mutex>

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

enum class AiApiFormat {
    OpenAiCompat = 0  // Unified OpenAI-Compatible HTTPS (/models, /chat/completions, Bearer auth)
};

struct AiProviderProfile {
    std::wstring id;        // Stable unique lowercase ID used for config & per-provider disabled_models
    std::wstring name;      // Display name (e.g. "Google Gemini", "OpenRouter", "Groq")
    std::wstring base_url;  // Cloud HTTPS base URL (e.g. "https://generativelanguage.googleapis.com/v1beta/openai")
    int format = 0;         // Unified 0 = OpenAI-Compatible across all cloud providers (including Google Gemini)
    std::wstring api_key;   // Decrypted in memory; stored DPAPI-encrypted in config.ini
    std::wstring active_model;
    std::vector<std::wstring> fetched_models;
    std::vector<std::wstring> custom_models;

    bool isConfigured() const { return !api_key.empty() && !base_url.empty(); }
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

struct AppConfig {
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

    // [AI] — Open user-configurable cloud provider interface
    int ai_provider = 0; // Active index into ai_providers
    bool ai_auto_failover = true;
    std::wstring ai_thinking_level = L"low";
    bool ai_show_thinking = false;
    std::vector<AiProviderProfile> ai_providers;
    int ai_input_pos = 1;
    int chat_style = 0;
    bool chat_show_model = true;
    int chat_max_height_pct = 62;
    int chat_line_spacing = 1;
    int chat_code_style = 0;
    int chat_scrollbar_style = 0;

    // [Clipboard]
    bool clipboard_enabled = true;
    int clipboard_max_items = 30;
    bool clipboard_persist = true;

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

    // [DisabledModels] (canonical lowercase keys: "<provider_id>|<model_id>")
    std::set<std::wstring> disabled_models;

    // [ModelMaxTokens] (canonical lowercase keys: "<provider_id>|<model_id>" -> max output tokens per response; 0/absent = default)
    std::map<std::wstring, int> model_max_tokens;

    int clampProviderIdx(int idx) const {
        if (ai_providers.empty()) return -1;
        return std::clamp(idx, 0, static_cast<int>(ai_providers.size()) - 1);
    }

    const AiProviderProfile* getProvider(int idx) const {
        if (idx < 0 || idx >= static_cast<int>(ai_providers.size())) return nullptr;
        return &ai_providers[static_cast<size_t>(idx)];
    }

    AiProviderProfile* getProvider(int idx) {
        if (idx < 0 || idx >= static_cast<int>(ai_providers.size())) return nullptr;
        return &ai_providers[static_cast<size_t>(idx)];
    }

    int findProviderIndexById(const std::wstring& id) const {
        std::wstring low = trim(id);
        for (auto& c : low) c = static_cast<wchar_t>(towlower(c));
        for (size_t i = 0; i < ai_providers.size(); ++i) {
            std::wstring pid = ai_providers[i].id;
            for (auto& c : pid) c = static_cast<wchar_t>(towlower(c));
            if (pid == low) return static_cast<int>(i);
        }
        return -1;
    }

    std::wstring nextUniqueProviderId(const std::wstring& desiredName) const {
        std::wstring slug;
        for (wchar_t c : desiredName) {
            if (iswalnum(c)) slug.push_back(static_cast<wchar_t>(towlower(c)));
            else if (c == L'_' || c == L'-') slug.push_back(c);
            if (slug.size() >= 18) break;
        }
        if (slug.empty()) slug = L"provider";
        if (findProviderIndexById(slug) < 0) return slug;
        for (int n = 2; n < 1000; ++n) {
            std::wstring cand = slug + std::to_wstring(n);
            if (findProviderIndexById(cand) < 0) return cand;
        }
        return L"provider_" + std::to_wstring(GetTickCount64() & 0xFFFF);
    }

    bool hasApiKeyForProvider(int providerIdx) const {
        const auto* p = getProvider(providerIdx);
        return p && p->isConfigured();
    }

    bool hasAnyConfiguredProvider() const {
        for (const auto& p : ai_providers) {
            if (p.isConfigured()) return true;
        }
        return false;
    }

    static std::wstring modelDisableKeyById(const std::wstring& providerId, const std::wstring& model) {
        std::wstring pid = trim(providerId);
        for (auto& c : pid) c = static_cast<wchar_t>(towlower(c));
        std::wstring m = trim(model);
        for (auto& c : m) c = static_cast<wchar_t>(towlower(c));
        return pid + L"|" + m;
    }

    std::wstring modelDisableKey(int providerIdx, const std::wstring& model) const {
        const auto* p = getProvider(providerIdx);
        return modelDisableKeyById(p ? p->id : L"", model);
    }

    bool isModelDisabled(int providerIdx, const std::wstring& model) const {
        const auto* p = getProvider(providerIdx);
        if (!p || model.empty()) return false;
        return disabled_models.count(modelDisableKeyById(p->id, model)) > 0;
    }

    void setModelDisabled(int providerIdx, const std::wstring& model, bool disabled) {
        const auto* p = getProvider(providerIdx);
        if (!p || model.empty()) return;
        std::wstring k = modelDisableKeyById(p->id, model);
        if (disabled) disabled_models.insert(std::move(k));
        else disabled_models.erase(k);
    }

    int getModelMaxTokensById(const std::wstring& providerId, const std::wstring& model) const {
        if (providerId.empty() || model.empty()) return 0;
        auto it = model_max_tokens.find(modelDisableKeyById(providerId, model));
        return (it != model_max_tokens.end() && it->second > 0) ? it->second : 0;
    }

    int getModelMaxTokens(int providerIdx, const std::wstring& model) const {
        const auto* p = getProvider(providerIdx);
        if (!p || model.empty()) return 0;
        return getModelMaxTokensById(p->id, model);
    }

    void setModelMaxTokens(int providerIdx, const std::wstring& model, int maxTokens) {
        const auto* p = getProvider(providerIdx);
        if (!p || model.empty()) return;
        std::wstring k = modelDisableKeyById(p->id, model);
        if (maxTokens <= 0) {
            model_max_tokens.erase(k);
        } else {
            model_max_tokens[std::move(k)] = std::clamp(maxTokens, 16, 1000000);
        }
    }

    void removeProviderAt(int idx) {
        if (idx < 0 || idx >= static_cast<int>(ai_providers.size())) return;
        std::wstring prefix = ai_providers[static_cast<size_t>(idx)].id;
        for (auto& c : prefix) c = static_cast<wchar_t>(towlower(c));
        prefix.push_back(L'|');
        for (auto it = disabled_models.begin(); it != disabled_models.end(); ) {
            if (it->rfind(prefix, 0) == 0) it = disabled_models.erase(it);
            else ++it;
        }
        for (auto it = model_max_tokens.begin(); it != model_max_tokens.end(); ) {
            if (it->first.rfind(prefix, 0) == 0) it = model_max_tokens.erase(it);
            else ++it;
        }
        ai_providers.erase(ai_providers.begin() + idx);
        if (ai_providers.empty()) ai_provider = 0;
        else ai_provider = std::clamp(ai_provider, 0, static_cast<int>(ai_providers.size()) - 1);
    }

    bool addCustomModelToProvider(int idx, const std::wstring& rawModel) {
        auto* p = getProvider(idx);
        if (!p) return false;
        std::wstring m = trim(rawModel);
        if (m.empty()) return false;
        std::wstring low = m;
        for (auto& c : low) c = static_cast<wchar_t>(towlower(c));
        auto existsIn = [&](const std::vector<std::wstring>& vec) {
            for (const auto& x : vec) {
                std::wstring lx = x;
                for (auto& c : lx) c = static_cast<wchar_t>(towlower(c));
                if (lx == low) return true;
            }
            return false;
        };
        if (!existsIn(p->custom_models)) {
            p->custom_models.push_back(m);
        }
        setModelDisabled(idx, m, false);
        if (p->active_model.empty()) p->active_model = m;
        return true;
    }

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
        wchar_t buf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        std::wstring p(buf);
        size_t pos = p.find_last_of(L"\\/");
        return (pos == std::wstring::npos) ? L"." : p.substr(0, pos);
    }

    static std::string toUtf8(const std::wstring& w) {
        if (w.empty()) return {};
        int sz = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
        std::string out(sz, 0);
        WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), out.data(), sz, nullptr, nullptr);
        return out;
    }

    static std::wstring fromUtf8(const std::string& s) {
        if (s.empty()) return {};
        int sz = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
        std::wstring out(sz, 0);
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), out.data(), sz);
        return out;
    }

    static std::wstring trim(const std::wstring& s) {
        size_t a = s.find_first_not_of(L" \t\r\n");
        if (a == std::wstring::npos) return L"";
        size_t b = s.find_last_not_of(L" \t\r\n");
        return s.substr(a, b - a + 1);
    }

    static bool parseBool(const std::wstring& val) {
        return (val == L"1" || val == L"true" || val == L"True" || val == L"yes");
    }

    bool hasDockAction(const std::wstring& action) const {
        std::wstring target = trim(action);
        for (auto& c : target) c = (wchar_t)towlower(c);
        if (target.empty()) return false;
        for (const auto& d : dock_items) {
            std::wstring cur = trim(d.action);
            for (auto& c : cur) c = (wchar_t)towlower(c);
            if (cur == target) return true;
        }
        return false;
    }

    bool toggleDockItem(const std::wstring& label, const std::wstring& action) {
        std::wstring target = trim(action);
        std::wstring targetLow = target;
        for (auto& c : targetLow) c = (wchar_t)towlower(c);
        if (targetLow.empty()) return false;

        for (auto it = dock_items.begin(); it != dock_items.end(); ++it) {
            std::wstring cur = trim(it->action);
            for (auto& c : cur) c = (wchar_t)towlower(c);
            if (cur == targetLow) {
                dock_items.erase(it);
                return false;
            }
        }
        std::wstring cleanLbl = trim(label);
        if (cleanLbl.size() > 26) cleanLbl = cleanLbl.substr(0, 24) + L"..";
        for (auto& c : cleanLbl) if (c == L'|') c = L'-';
        dock_items.push_back({ cleanLbl.empty() ? target : cleanLbl, target });
        return true;
    }

    static std::wstring encryptSecret(const std::wstring& plain) {
        if (plain.empty()) return L"";
        std::string utf8 = toUtf8(plain);
        DATA_BLOB in{ (DWORD)utf8.size(), reinterpret_cast<BYTE*>(utf8.data()) };
        DATA_BLOB out{};
        if (!CryptProtectData(&in, L"QuickPaletteKey", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
            return L"";

        static const wchar_t* hex = L"0123456789ABCDEF";
        std::wstring res;
        res.reserve(out.cbData * 2);
        for (DWORD i = 0; i < out.cbData; ++i) {
            res.push_back(hex[out.pbData[i] >> 4]);
            res.push_back(hex[out.pbData[i] & 0x0F]);
        }
        LocalFree(out.pbData);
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
            bytes.push_back((BYTE)((hi << 4) | lo));
        }

        DATA_BLOB in{ (DWORD)bytes.size(), bytes.data() };
        DATA_BLOB out{};
        if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
            return L"";

        std::string utf8(reinterpret_cast<char*>(out.pbData), out.cbData);
        LocalFree(out.pbData);
        return fromUtf8(utf8);
    }

    static std::wstring normalizePrefix(std::wstring q) {
        q = trim(q);
        for (auto& c : q) c = (wchar_t)towlower(c);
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

    void recordUsage(const std::wstring& queryText, const std::wstring& itemId) {
        if (itemId.empty() || itemId == L"fallback:web" || itemId == L"calc:result" ||
            itemId == L"qa:ask" || itemId.rfind(L"qa:hist:", 0) == 0 ||
            itemId.rfind(L"cb:", 0) == 0)
            return;
        long long now = (long long)std::time(nullptr);

        auto& g = frecency[L"g|" + itemId];
        g.count++;
        g.last_used = now;

        std::wstring pref = normalizePrefix(queryText);
        if (!pref.empty()) {
            auto& p = frecency[L"p|" + pref + L"|" + itemId];
            p.count++;
            p.last_used = now;
        }
    }

    int getFrecencyBoost(const std::wstring& queryText, const std::wstring& itemId) const {
        if (itemId.empty()) return 0;
        long long now = (long long)std::time(nullptr);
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
        if (swscanf_s(s.c_str(), L"%x", &rgb) != 1) return fallback;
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

        ai_provider = 0;
        ai_auto_failover = true;
        ai_thinking_level = L"low";
        ai_show_thinking = false;
        ai_providers.clear();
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
        disabled_models.clear();
        model_max_tokens.clear();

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
        std::ifstream f(ini_path);
        if (!f.is_open()) {
            setDefaults();
            save();
            return;
        }

        setDefaults();
        ai_providers.clear();
        search_folders.clear();
        bangs.clear();
        custom_commands.clear();
        dock_items.clear();
        icon_presets.clear();
        disabled_models.clear();
        model_max_tokens.clear();
        hidden_ids.clear();
        url_habits.clear();
        frecency.clear();

        // Legacy migration buffers (auto-migrates older hardcoded Gemini/Groq/NVIDIA config.ini)
        std::wstring legGemKey, legGroqKey, legNimKey;
        std::wstring legGemModel = L"gemini-2.5-flash";
        std::wstring legGroqModel = L"openai/gpt-oss-120b";
        std::wstring legNimModel = L"meta/llama-3.3-70b-instruct";
        std::wstring legProvider;
        std::wstring activeProviderId;
        std::vector<std::wstring> legGemFetched, legGroqFetched, legNimFetched;

        bool sawDockSection = false;
        std::string line_utf8;
        std::wstring section;
        while (std::getline(f, line_utf8)) {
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
                if (key == L"hotkey") hotkey = val;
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
                if (key == L"active_provider_id" && !val.empty()) activeProviderId = val;
                else if (key == L"auto_failover") ai_auto_failover = parseBool(val);
                else if (key == L"thinking_level" && !val.empty()) ai_thinking_level = val;
                else if (key == L"show_thinking") ai_show_thinking = parseBool(val);
                else if (key == L"groq_reasoning_format" && !val.empty()) ai_show_thinking = (val == L"parsed");
                else if (key == L"ai_input_pos") ai_input_pos = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"chat_style") chat_style = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"chat_show_model") chat_show_model = parseBool(val);
                else if (key == L"chat_max_height_pct") chat_max_height_pct = std::clamp(_wtoi(val.c_str()), 35, 80);
                else if (key == L"chat_line_spacing") chat_line_spacing = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"chat_code_style") chat_code_style = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"chat_scrollbar_style") chat_scrollbar_style = std::clamp(_wtoi(val.c_str()), 0, 2);
                // Legacy keys captured for one-time migration
                else if (key == L"api_key_enc") legGemKey = decryptSecret(val);
                else if (key == L"groq_api_key_enc") legGroqKey = decryptSecret(val);
                else if (key == L"nvidia_api_key_enc") legNimKey = decryptSecret(val);
                else if (key == L"provider") legProvider = val;
                else if (key == L"model" && !val.empty()) legGemModel = val;
                else if (key == L"groq_model" && !val.empty()) legGroqModel = val;
                else if (key == L"nvidia_model" && !val.empty()) legNimModel = val;
            } else if (section.rfind(L"AIProvider:", 0) == 0) {
                std::wstring pid = trim(section.substr(11));
                if (!pid.empty()) {
                    int idx = findProviderIndexById(pid);
                    if (idx < 0) {
                        AiProviderProfile p;
                        p.id = pid;
                        p.name = pid;
                        ai_providers.push_back(std::move(p));
                        idx = static_cast<int>(ai_providers.size()) - 1;
                    }
                    auto& prof = ai_providers[static_cast<size_t>(idx)];
                    if (key == L"name" && !val.empty()) prof.name = val;
                    else if (key == L"base_url") prof.base_url = trim(val);
                    else if (key == L"format") {
                        prof.format = 0; // Unified OpenAI-Compatible (auto-migrated below for Google Gemini URLs)
                    }
                    else if (key == L"api_key_enc") prof.api_key = decryptSecret(val);
                    else if (key == L"active_model") prof.active_model = trim(val);
                    else if (key.rfind(L"fetched", 0) == 0 && !val.empty()) prof.fetched_models.push_back(val);
                    else if (key.rfind(L"custom", 0) == 0 && !val.empty()) prof.custom_models.push_back(val);
                }
            } else if (section == L"Clipboard") {
                if (key == L"enabled") clipboard_enabled = parseBool(val);
                else if (key == L"max_items") clipboard_max_items = std::clamp(_wtoi(val.c_str()), 5, 100);
                else if (key == L"persist") clipboard_persist = parseBool(val);
            } else if (section == L"Appearance") {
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
                if (pipe != std::wstring::npos) {
                    BangDef b;
                    b.trigger = key;
                    b.label = trim(val.substr(0, pipe));
                    b.url_template = trim(val.substr(pipe + 1));
                    if (key == L"yt") b.color = RGB(239, 68, 68);
                    else if (key == L"w") b.color = RGB(148, 163, 184);
                    else if (key == L"gh") b.color = RGB(139, 92, 246);
                    else b.color = RGB(59, 130, 246);
                    bangs.push_back(b);
                }
            } else if (section == L"Commands") {
                if (!key.empty() && !val.empty()) custom_commands.push_back({key, val});
            } else if (section == L"Hidden") {
                if (!val.empty()) hidden_ids.insert(val);
            } else if (section == L"DisabledModels") {
                if (!val.empty()) {
                    std::wstring lowV = val;
                    for (auto& c : lowV) c = static_cast<wchar_t>(towlower(c));
                    disabled_models.insert(lowV);
                }
            } else if (section == L"ModelMaxTokens") {
                int tokVal = _wtoi(val.c_str());
                if (!key.empty() && tokVal > 0) {
                    std::wstring lowK = key;
                    for (auto& c : lowK) c = static_cast<wchar_t>(towlower(c));
                    size_t bar = lowK.find(L'|');
                    if (bar != std::wstring::npos && lowK.compare(bar + 1, 7, L"models/") == 0 && lowK.size() > bar + 8) {
                        lowK.erase(bar + 1, 7);
                    }
                    model_max_tokens[std::move(lowK)] = std::clamp(tokVal, 16, 1000000);
                }
            } else if (section == L"FetchedModels") {
                if (!val.empty()) {
                    if (key.rfind(L"gemini", 0) == 0) legGemFetched.push_back(val);
                    else if (key.rfind(L"groq", 0) == 0) legGroqFetched.push_back(val);
                    else if (key.rfind(L"nvidia", 0) == 0) legNimFetched.push_back(val);
                }
            } else if (section == L"Habits") {
                if (!key.empty()) url_habits[key] = _wtoi(val.c_str());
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

        // Auto-migrate legacy Gemini / Groq / NVIDIA keys into dynamic OpenAI-Compatible profiles
        bool migratedLegacy = false;
        if (ai_providers.empty() && (!legGemKey.empty() || !legGroqKey.empty() || !legNimKey.empty())) {
            if (!legGemKey.empty()) {
                AiProviderProfile p;
                p.id = L"gemini";
                p.name = L"Google Gemini";
                p.base_url = L"https://generativelanguage.googleapis.com/v1beta/openai";
                p.format = 0;
                p.api_key = legGemKey;
                p.active_model = legGemModel;
                p.fetched_models = legGemFetched;
                ai_providers.push_back(std::move(p));
            }
            if (!legGroqKey.empty()) {
                AiProviderProfile p;
                p.id = L"groq";
                p.name = L"Groq";
                p.base_url = L"https://api.groq.com/openai/v1";
                p.format = 0;
                p.api_key = legGroqKey;
                p.active_model = legGroqModel;
                p.fetched_models = legGroqFetched;
                ai_providers.push_back(std::move(p));
            }
            if (!legNimKey.empty()) {
                AiProviderProfile p;
                p.id = L"nvidia";
                p.name = L"NVIDIA NIM";
                p.base_url = L"https://integrate.api.nvidia.com/v1";
                p.format = 0;
                p.api_key = legNimKey;
                p.active_model = legNimModel;
                p.fetched_models = legNimFetched;
                ai_providers.push_back(std::move(p));
            }
            if (legProvider == L"groq" || legProvider == L"1") activeProviderId = L"groq";
            else if (legProvider == L"nvidia" || legProvider == L"nim" || legProvider == L"2") activeProviderId = L"nvidia";
            else activeProviderId = L"gemini";
            migratedLegacy = true;
        }

        // Auto-migrate any existing Gemini Native base URL to Google's OpenAI-Compatible endpoint & clean models/ prefix
        auto stripModelsPref = [](std::wstring& s) {
            if (s.rfind(L"models/", 0) == 0 && s.size() > 7) s = s.substr(7);
        };
        for (auto& p : ai_providers) {
            if (p.format != 0) { p.format = 0; migratedLegacy = true; }
            std::wstring lowUrl = p.base_url;
            for (auto& c : lowUrl) c = static_cast<wchar_t>(towlower(c));
            if (lowUrl.find(L"generativelanguage.googleapis.com") != std::wstring::npos &&
                lowUrl.find(L"/openai") == std::wstring::npos) {
                while (!p.base_url.empty() && p.base_url.back() == L'/') p.base_url.pop_back();
                p.base_url += L"/openai";
                migratedLegacy = true;
            }
            stripModelsPref(p.active_model);
            for (auto& m : p.fetched_models) stripModelsPref(m);
            for (auto& m : p.custom_models) stripModelsPref(m);
            if (p.api_key.empty()) p.fetched_models.clear();
        }

        ai_provider = 0;
        if (!activeProviderId.empty()) {
            int foundIdx = findProviderIndexById(activeProviderId);
            if (foundIdx >= 0) ai_provider = foundIdx;
        }
        if (migratedLegacy) save();
    }

    void save() const {
        std::ofstream f(ini_path, std::ios::trunc);
        if (!f.is_open()) return;

        auto bStr = [](bool v) { return v ? "true" : "false"; };

        f << "[General]\n";
        f << "hotkey=" << toUtf8(hotkey) << "\n";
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
        if (const auto* actP = getProvider(clampProviderIdx(ai_provider))) {
            f << "active_provider_id=" << toUtf8(actP->id) << "\n";
        }
        f << "auto_failover=" << bStr(ai_auto_failover) << "\n";
        f << "thinking_level=" << toUtf8(ai_thinking_level) << "\n";
        f << "show_thinking=" << bStr(ai_show_thinking) << "\n";
        f << "ai_input_pos=" << ai_input_pos << "\n";
        f << "chat_style=" << chat_style << "\n";
        f << "chat_show_model=" << bStr(chat_show_model) << "\n";
        f << "chat_max_height_pct=" << chat_max_height_pct << "\n";
        f << "chat_line_spacing=" << chat_line_spacing << "\n";
        f << "chat_code_style=" << chat_code_style << "\n";
        f << "chat_scrollbar_style=" << chat_scrollbar_style << "\n\n";

        for (const auto& p : ai_providers) {
            if (p.id.empty()) continue;
            f << "[AIProvider:" << toUtf8(p.id) << "]\n";
            f << "name=" << toUtf8(p.name) << "\n";
            f << "base_url=" << toUtf8(p.base_url) << "\n";
            f << "format=openai\n";
            if (!p.api_key.empty())
                f << "api_key_enc=" << toUtf8(encryptSecret(p.api_key)) << "\n";
            if (!p.active_model.empty())
                f << "active_model=" << toUtf8(p.active_model) << "\n";
            if (!p.api_key.empty()) {
                for (size_t i = 0; i < p.fetched_models.size(); ++i)
                    f << "fetched" << i << "=" << toUtf8(p.fetched_models[i]) << "\n";
            }
            for (size_t i = 0; i < p.custom_models.size(); ++i)
                f << "custom" << i << "=" << toUtf8(p.custom_models[i]) << "\n";
            f << "\n";
        }

        f << "[Clipboard]\n";
        f << "enabled=" << bStr(clipboard_enabled) << "\n";
        f << "max_items=" << clipboard_max_items << "\n";
        f << "persist=" << bStr(clipboard_persist) << "\n\n";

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
        f << "font_family=" << toUtf8(font_family) << "\n";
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
        f << "placeholder_text=" << toUtf8(placeholder_text) << "\n";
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
            f << "btn" << (i + 1) << "=" << toUtf8(dock_items[i].label) << "|" << toUtf8(dock_items[i].action) << "\n";
        f << "\n";

        f << "[IconPresets]\n";
        for (const auto& [k, v] : icon_presets)
            f << toUtf8(k) << "=" << v << "\n";
        f << "\n";

        f << "[Folders]\n";
        for (size_t i = 0; i < search_folders.size(); ++i)
            f << "dir" << (i + 1) << "=" << toUtf8(search_folders[i]) << "\n";
        f << "\n";

        f << "[Bangs]\n";
        for (const auto& b : bangs)
            f << toUtf8(b.trigger) << "=" << toUtf8(b.label) << "|" << toUtf8(b.url_template) << "\n";
        f << "\n";

        f << "[Commands]\n";
        for (const auto& c : custom_commands)
            f << toUtf8(c.name) << "=" << toUtf8(c.command) << "\n";
        f << "\n";

        f << "[Hidden]\n";
        int idx = 1;
        for (const auto& h : hidden_ids)
            f << "item" << idx++ << "=" << toUtf8(h) << "\n";
        f << "\n";

        f << "[Habits]\n";
        for (const auto& [domain, count] : url_habits)
            f << toUtf8(domain) << "=" << count << "\n";
        f << "\n";

        f << "[Frecency]\n";
        for (const auto& [k, e] : frecency)
            f << toUtf8(k) << "=" << e.count << "," << e.last_used << "\n";
        if (!disabled_models.empty()) {
            f << "\n[DisabledModels]\n";
            int dIdx = 1;
            for (const auto& dm : disabled_models)
                f << "item" << dIdx++ << "=" << toUtf8(dm) << "\n";
        }
        if (!model_max_tokens.empty()) {
            f << "\n[ModelMaxTokens]\n";
            for (const auto& [k, v] : model_max_tokens) {
                if (v > 0) f << toUtf8(k) << "=" << v << "\n";
            }
        }
    }

    bool parseHotkey(UINT& mods, UINT& vk) const {
        mods = 0;
        vk = VK_SPACE;
        std::wstring s = hotkey;
        std::wstringstream ss(s);
        std::wstring tok;
        while (std::getline(ss, tok, L'+')) {
            tok = trim(tok);
            for (auto& c : tok) c = (wchar_t)towlower(c);
            if (tok == L"ctrl" || tok == L"control") mods |= MOD_CONTROL;
            else if (tok == L"alt") mods |= MOD_ALT;
            else if (tok == L"shift") mods |= MOD_SHIFT;
            else if (tok == L"win") mods |= MOD_WIN;
            else if (tok == L"space") vk = VK_SPACE;
            else if (tok.size() == 1) vk = (UINT)towupper(tok[0]);
        }
        return mods != 0;
    }
};
namespace AiModels {

    inline std::wstring lowerCopy(std::wstring s) {
        for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
        return s;
    }

    struct ModelEntry {
        int provider = 0; // Index into AppConfig::ai_providers
        std::wstring model;
    };

    // Quick-fill templates ONLY for Settings "+ Add" menu (all unified OpenAI-Compatible HTTPS)
    struct ProviderTemplate {
        const wchar_t* menu_label;
        const wchar_t* default_name;
        const wchar_t* base_url;
        int format; // Always 0 = OpenAI-Compatible
    };

    inline const std::vector<ProviderTemplate>& getProviderTemplates() {
        static const std::vector<ProviderTemplate> list = {
            { L"Custom (OpenAI-Compatible)", L"Custom AI",       L"https://",                                               0 },
            { L"Google Gemini",              L"Google Gemini",   L"https://generativelanguage.googleapis.com/v1beta/openai", 0 },
            { L"OpenRouter",                 L"OpenRouter",      L"https://openrouter.ai/api/v1",                           0 },
            { L"Groq",                       L"Groq",            L"https://api.groq.com/openai/v1",                         0 },
            { L"NVIDIA NIM",                 L"NVIDIA NIM",      L"https://integrate.api.nvidia.com/v1",                    0 },
            { L"OpenAI",                     L"OpenAI",          L"https://api.openai.com/v1",                              0 },
            { L"DeepSeek",                   L"DeepSeek",        L"https://api.deepseek.com/v1",                            0 },
            { L"Together AI",                L"Together AI",     L"https://api.together.xyz/v1",                            0 },
            { L"Fireworks AI",               L"Fireworks AI",    L"https://api.fireworks.ai/inference/v1",                  0 }
        };
        return list;
    }

    inline std::wstring providerDisplayName(const AppConfig& cfg, int providerIdx) {
        if (const auto* p = cfg.getProvider(providerIdx)) {
            return p->name.empty() ? p->id : p->name;
        }
        return L"AI Provider";
    }

    inline std::wstring providerShortTag(const AppConfig& cfg, int providerIdx) {
        std::wstring n = providerDisplayName(cfg, providerIdx);
        if (n.size() > 12) n = n.substr(0, 12);
        return n;
    }

    inline bool isGemmaModel(const std::wstring& model) {
        std::wstring low = lowerCopy(model);
        return low.rfind(L"gemma-", 0) == 0 || low.find(L"/gemma-") != std::wstring::npos;
    }

    inline bool isGeminiModel(const std::wstring& model) {
        return lowerCopy(model).find(L"gemini") != std::wstring::npos;
    }

    inline bool isVisionModel(int /*format*/, const std::wstring& model) {
        if (model.empty()) return false;
        std::wstring low = lowerCopy(model);
        // Explicitly text-only models (never send image_url parts!)
        if (low.find(L"gpt-oss") != std::wstring::npos) return false;
        return (low.find(L"-vl") != std::wstring::npos ||
                low.find(L"vl-") != std::wstring::npos ||
                low.find(L"vision") != std::wstring::npos ||
                low.find(L"omni") != std::wstring::npos ||
                low.find(L"multimodal") != std::wstring::npos ||
                low.find(L"gpt-4o") != std::wstring::npos ||
                low.find(L"gpt-4.1") != std::wstring::npos ||
                low.find(L"gpt-5") != std::wstring::npos ||
                low.find(L"claude-3") != std::wstring::npos ||
                low.find(L"claude-4") != std::wstring::npos ||
                low.find(L"gemini") != std::wstring::npos ||
                low.find(L"gemma-3") != std::wstring::npos ||
                low.find(L"llama-4") != std::wstring::npos ||
                low.find(L"maverick") != std::wstring::npos ||
                low.find(L"scout") != std::wstring::npos ||
                low.find(L"qwen3.6") != std::wstring::npos ||
                low.find(L"qwen3.8") != std::wstring::npos ||
                low.find(L"kimi-k2.5") != std::wstring::npos ||
                low.find(L"kimi-k2.6") != std::wstring::npos ||
                low.find(L"kimi-k3") != std::wstring::npos ||
                low.find(L"minimax-m3") != std::wstring::npos ||
                low.find(L"glm-5.3") != std::wstring::npos ||
                low.find(L"pixtral") != std::wstring::npos);
    }

    inline bool isReasoningModel(int /*format*/, const std::wstring& model) {
        if (model.empty()) return false;
        std::wstring low = lowerCopy(model);
        if (isGemmaModel(model)) return false;
        if (low.find(L"gemini") != std::wstring::npos) {
            if (low.find(L"gemini-1.") != std::wstring::npos ||
                low.find(L"gemini-2.0") != std::wstring::npos ||
                low.find(L"-image") != std::wstring::npos) {
                return false;
            }
            return true;
        }
        return (low.find(L"gpt-oss") != std::wstring::npos ||
                low.find(L"o1") != std::wstring::npos ||
                low.find(L"o3") != std::wstring::npos ||
                low.find(L"o4") != std::wstring::npos ||
                low.find(L"gpt-5") != std::wstring::npos ||
                low.find(L"qwen3") != std::wstring::npos ||
                low.find(L"qwq") != std::wstring::npos ||
                low.find(L"deepseek-r1") != std::wstring::npos ||
                low.find(L"deepseek-v3") != std::wstring::npos ||
                low.find(L"deepseek-v4") != std::wstring::npos ||
                low.find(L"deepseek-reasoner") != std::wstring::npos ||
                low.find(L"nemotron-3") != std::wstring::npos ||
                low.find(L"kimi-k2.5") != std::wstring::npos ||
                low.find(L"kimi-k2.6") != std::wstring::npos ||
                low.find(L"kimi-k2-thinking") != std::wstring::npos ||
                low.find(L"kimi-k3") != std::wstring::npos ||
                low.find(L"minimax-m3") != std::wstring::npos ||
                low.find(L"glm-4.7") != std::wstring::npos ||
                low.find(L"glm-5") != std::wstring::npos ||
                low.find(L"thinking") != std::wstring::npos ||
                low.find(L"reasoning") != std::wstring::npos);
    }

    // Provider- and model-exact supported thinking levels matching each vendor's official API docs
    inline std::vector<std::wstring> validThinkingLevels(const std::wstring& baseUrl, const std::wstring& model) {
        if (model.empty() || !isReasoningModel(0, model)) return {};
        std::wstring low = lowerCopy(model);
        std::wstring lowUrl = lowerCopy(baseUrl);
        bool isGroq = (lowUrl.find(L"groq.com") != std::wstring::npos);
        bool isNim  = (lowUrl.find(L"nvidia.com") != std::wstring::npos);

        // 1. Google Gemini (https://generativelanguage.googleapis.com/v1beta/openai)
        if (low.find(L"gemini") != std::wstring::npos) {
            if (low.find(L"gemini-helium") != std::wstring::npos) {
                return { L"minimal", L"low", L"medium", L"high", L"xhigh" };
            }
            if (low.find(L"gemini-4-hydrogen") != std::wstring::npos ||
                low.find(L"gemini-4-neon") != std::wstring::npos) {
                return { L"low", L"medium", L"high", L"xhigh" };
            }
            if (low.find(L"gemini-4-") != std::wstring::npos ||
                low.find(L"gemini-3.8-") != std::wstring::npos ||
                low.find(L"gemini-2.5-pro") != std::wstring::npos) {
                return { L"low", L"medium", L"high" };
            }
            if (low.find(L"gemini-3-pro") != std::wstring::npos ||
                low.find(L"gemini-3.0-pro") != std::wstring::npos) {
                return { L"low", L"high" };
            }
            // gemini-flash-latest, gemini-flash-lite-latest, gemini-3-flash, gemini-3.1-flash-lite, gemini-2.5-flash
            return { L"minimal", L"low", L"medium", L"high" };
        }

        // 2. Groq GPT-OSS 120B / 20B (reasoning_effort: low | medium | high; cannot disable)
        if (low.find(L"gpt-oss") != std::wstring::npos) {
            return { L"low", L"medium", L"high" };
        }

        // 3. Qwen 3.8 27B: Groq supports none/low/medium/high; NVIDIA NIM supports off/low/medium/xhigh
        if (low.find(L"qwen3.8") != std::wstring::npos) {
            if (isGroq) return { L"minimal", L"low", L"medium", L"high" };
            if (isNim)  return { L"minimal", L"low", L"medium", L"xhigh" };
            return { L"minimal", L"low", L"medium", L"high" };
        }

        // 4. NVIDIA NIM MiniMax-M3.1-Flash (off via thinking_mode=disabled; enabled via low | high | max)
        if (low.find(L"minimax-m3") != std::wstring::npos) {
            if (isNim) return { L"minimal", L"low", L"high", L"max" };
            return { L"minimal", L"low", L"medium", L"high" };
        }

        // 5. NVIDIA NIM Kimi K3.1 Pro (off via thinking=false; reasoning_effort: low | high | max; medium/minimal return HTTP 400!)
        if (low.find(L"kimi-k3") != std::wstring::npos) {
            return { L"minimal", L"low", L"high", L"max" };
        }

        // 6. NVIDIA NIM Nemotron 3.5 Super VL 120B (chat_template_kwargs: off | medium_effort | on)
        if (low.find(L"nemotron-3.5") != std::wstring::npos) {
            return { L"minimal", L"medium", L"high" };
        }

        // 7. NVIDIA NIM GLM-5.3-Flash (always reasons; reasoning_effort: low | high | max)
        if (low.find(L"glm-5.3") != std::wstring::npos) {
            return { L"low", L"high", L"max" };
        }

        if (low.find(L"deepseek-r1") != std::wstring::npos || low.find(L"qwq") != std::wstring::npos) {
            return { L"minimal", L"high" };
        }
        return { L"minimal", L"low", L"medium", L"high" };
    }

    inline std::vector<std::wstring> validThinkingLevels(int /*format*/, const std::wstring& model) {
        return validThinkingLevels(std::wstring{}, model);
    }

    inline std::wstring clampThinkingLevel(const std::wstring& baseUrl, const std::wstring& model, const std::wstring& requested) {
        auto valid = validThinkingLevels(baseUrl, model);
        if (valid.empty()) return L"off";
        std::wstring req = lowerCopy(AppConfig::trim(requested));
        if (req == L"none") req = L"minimal";
        if (req.empty()) req = valid.front();

        auto hasVal = [&](const wchar_t* target) {
            for (const auto& v : valid) if (v == target) return true;
            return false;
        };
        if (hasVal(req.c_str())) return req;

        // Cross-model smooth mapping (e.g. xhigh <-> max, medium -> high on low/high/max models, low -> medium on Nemotron 3.5)
        if (req == L"minimal") return valid.front();
        if (req == L"xhigh" || req == L"max") return valid.back();
        if (req == L"high") {
            if (hasVal(L"xhigh")) return L"xhigh";
            if (hasVal(L"max"))   return L"max";
            return valid.back();
        }
        if (req == L"medium") {
            if (hasVal(L"high")) return L"high";
            if (hasVal(L"low"))  return L"low";
            return valid.front();
        }
        if (req == L"low") {
            if (hasVal(L"medium")) return L"medium";
            if (hasVal(L"high"))   return L"high";
            return valid.front();
        }
        return valid.front();
    }

    inline std::wstring clampThinkingLevel(int /*format*/, const std::wstring& model, const std::wstring& requested) {
        return clampThinkingLevel(std::wstring{}, model, requested);
    }

    inline std::wstring shortThinkingTag(const std::wstring& lvl) {
        std::wstring l = lowerCopy(lvl);
        if (l == L"minimal" || l == L"none") return L"min";
        if (l == L"low") return L"low";
        if (l == L"medium") return L"med";
        if (l == L"high") return L"high";
        if (l == L"xhigh") return L"xhigh";
        if (l == L"max") return L"max";
        return L"";
    }

    inline std::wstring friendlyThinkingLabel(const std::wstring& lvl) {
        std::wstring l = lowerCopy(lvl);
        if (l == L"minimal" || l == L"none") return L"Instant / Off";
        if (l == L"low") return L"Low";
        if (l == L"medium") return L"Medium";
        if (l == L"high") return L"High";
        if (l == L"xhigh") return L"XHigh";
        if (l == L"max") return L"Max";
        return L"Off";
    }

    inline std::wstring shortModelName(const std::wstring& model) {
        if (model.empty()) return L"No Model";
        if (model.rfind(L"gemini-", 0) == 0 && model.size() > 7) {
            return model.substr(7);
        }
        size_t slash = model.find(L'/');
        std::wstring base = (slash != std::wstring::npos && slash + 1 < model.size()) ? model.substr(slash + 1) : model;
        if (base.size() > 24) {
            size_t instPos = base.rfind(L"-instruct");
            if (instPos != std::wstring::npos && instPos + 9 == base.size()) {
                base = base.substr(0, instPos);
            }
        }
        return base;
    }

    inline std::wstring formatCompactModelLabel(const std::wstring& baseUrl, const std::wstring& model, const std::wstring& requestedLevel) {
        if (model.empty()) return L"Select Model";
        std::wstring name = shortModelName(model);
        if (name.size() > 22) name = name.substr(0, 20) + L"..";
        std::wstring eff = clampThinkingLevel(baseUrl, model, requestedLevel);
        return (eff == L"off") ? name : (name + L" \u00B7 " + shortThinkingTag(eff));
    }

    inline std::wstring formatCompactModelLabel(int /*format*/, const std::wstring& model, const std::wstring& requestedLevel) {
        return formatCompactModelLabel(std::wstring{}, model, requestedLevel);
    }

    inline std::wstring formatModelPillLabel(const AppConfig& cfg, int providerIdx,
                                             const std::wstring& model, const std::wstring& requestedLevel) {
        if (model.empty()) {
            return cfg.ai_providers.empty() ? L"Add AI Provider" : L"Select Model";
        }
        const auto* p = cfg.getProvider(providerIdx);
        std::wstring bUrl = p ? p->base_url : L"";
        std::wstring name = shortModelName(model);
        if (name.size() > 24) name = name.substr(0, 22) + L"..";
        std::wstring eff = clampThinkingLevel(bUrl, model, requestedLevel);
        return (eff == L"off") ? name : (name + L" \u00B7 " + shortThinkingTag(eff));
    }

    // Dynamic thread-safe fetched model registry keyed by provider ID (zero hardcoded providers)
    class Registry {
        std::mutex mtx_;
        std::map<std::wstring, std::vector<std::wstring>> by_id_;
        std::set<std::wstring> loaded_ids_;

        static std::wstring normId(const std::wstring& id) {
            return lowerCopy(AppConfig::trim(id));
        }

        static std::vector<std::wstring> dedup(const std::vector<std::wstring>& list) {
            std::vector<std::wstring> out;
            for (const auto& raw : list) {
                std::wstring m = AppConfig::trim(raw);
                if (m.empty()) continue;
                std::wstring low = lowerCopy(m);
                bool dup = false;
                for (const auto& e : out) {
                    if (lowerCopy(e) == low) { dup = true; break; }
                }
                if (!dup) out.push_back(std::move(m));
            }
            return out;
        }

    public:
        static Registry& instance() {
            static Registry* inst = new Registry();
            return *inst;
        }

        void loadFromConfig(const AppConfig& cfg) {
            std::lock_guard<std::mutex> lock(mtx_);
            for (const auto& p : cfg.ai_providers) {
                std::wstring id = normId(p.id);
                if (id.empty()) continue;
                if (!p.isConfigured()) {
                    by_id_.erase(id);
                    loaded_ids_.erase(id);
                } else if (!p.fetched_models.empty() && by_id_[id].empty()) {
                    by_id_[id] = dedup(p.fetched_models);
                    if (!by_id_[id].empty()) loaded_ids_.insert(id);
                }
            }
        }

        void syncToConfig(AppConfig& cfg) {
            std::lock_guard<std::mutex> lock(mtx_);
            for (auto& p : cfg.ai_providers) {
                std::wstring id = normId(p.id);
                if (!p.isConfigured()) {
                    p.fetched_models.clear();
                    continue;
                }
                auto it = by_id_.find(id);
                if (it != by_id_.end()) {
                    p.fetched_models = it->second;
                }
            }
        }

        void setModels(const std::wstring& provId, const std::vector<std::wstring>& list) {
            std::wstring id = normId(provId);
            if (id.empty()) return;
            auto clean = dedup(list);
            std::lock_guard<std::mutex> lock(mtx_);
            by_id_[id] = std::move(clean);
            if (!by_id_[id].empty()) loaded_ids_.insert(id);
            else loaded_ids_.erase(id);
        }

        void clearProvider(const std::wstring& provId) {
            std::wstring id = normId(provId);
            std::lock_guard<std::mutex> lock(mtx_);
            by_id_.erase(id);
            loaded_ids_.erase(id);
        }

        void clearAll() {
            std::lock_guard<std::mutex> lock(mtx_);
            by_id_.clear();
            loaded_ids_.clear();
        }

        bool isLoaded(const std::wstring& provId) {
            std::lock_guard<std::mutex> lock(mtx_);
            return loaded_ids_.count(normId(provId)) > 0;
        }

        std::vector<std::wstring> getModels(const std::wstring& provId) {
            std::lock_guard<std::mutex> lock(mtx_);
            auto it = by_id_.find(normId(provId));
            return (it != by_id_.end()) ? it->second : std::vector<std::wstring>{};
        }
    };

    // Combines live fetched models + user-added custom models for one provider (deduplicated)
    inline std::vector<std::wstring> getAllCatalogModelsForProvider(int providerIdx, const AppConfig& cfg) {
        const auto* p = cfg.getProvider(providerIdx);
        if (!p || !p->isConfigured()) return {};
        std::vector<std::wstring> out;
        auto pushUnique = [&](const std::wstring& raw) {
            std::wstring m = AppConfig::trim(raw);
            if (m.empty()) return;
            std::wstring lm = lowerCopy(m);
            for (const auto& ex : out) {
                if (lowerCopy(ex) == lm) return;
            }
            out.push_back(std::move(m));
        };
        for (const auto& m : p->custom_models) pushUnique(m);
        auto live = Registry::instance().getModels(p->id);
        for (const auto& m : live) pushUnique(m);
        if (live.empty()) {
            for (const auto& m : p->fetched_models) pushUnique(m);
        }
        return out;
    }

    inline std::vector<std::wstring> getEnabledModelsForProvider(int providerIdx, const AppConfig& cfg) {
        auto all = getAllCatalogModelsForProvider(providerIdx, cfg);
        std::vector<std::wstring> enabled;
        for (const auto& m : all) {
            if (!cfg.isModelDisabled(providerIdx, m)) enabled.push_back(m);
        }
        return enabled;
    }

    // Unified flat mixed list of ALL enabled models across all configured providers (active provider first)
    inline std::vector<ModelEntry> getAllEnabledMixedModels(const AppConfig& cfg) {
        std::vector<ModelEntry> out;
        int n = static_cast<int>(cfg.ai_providers.size());
        if (n == 0) return out;
        int first = cfg.clampProviderIdx(cfg.ai_provider);
        for (int off = 0; off < n; ++off) {
            int idx = (first + off) % n;
            if (!cfg.hasApiKeyForProvider(idx)) continue;
            auto list = getEnabledModelsForProvider(idx, cfg);
            for (const auto& m : list) {
                out.push_back({ idx, m });
            }
        }
        return out;
    }

    inline void ensurePrimaryModelEnabled(AppConfig& cfg, int providerIdx) {
        auto* p = cfg.getProvider(providerIdx);
        if (!p) return;
        auto enabled = getEnabledModelsForProvider(providerIdx, cfg);
        if (enabled.empty()) return;
        std::wstring lowP = lowerCopy(AppConfig::trim(p->active_model));
        for (const auto& m : enabled) {
            if (lowerCopy(m) == lowP) {
                p->active_model = m;
                return;
            }
        }
        p->active_model = enabled.front();
    }

    inline void ensureValidActiveProvider(AppConfig& cfg) {
        int n = static_cast<int>(cfg.ai_providers.size());
        if (n == 0) { cfg.ai_provider = 0; return; }
        for (int i = 0; i < n; ++i) ensurePrimaryModelEnabled(cfg, i);
        int cur = cfg.clampProviderIdx(cfg.ai_provider);
        cfg.ai_provider = cur;
        if (cfg.hasApiKeyForProvider(cur) && !getEnabledModelsForProvider(cur, cfg).empty()) return;
        for (int i = 0; i < n; ++i) {
            if (cfg.hasApiKeyForProvider(i) && !getEnabledModelsForProvider(i, cfg).empty()) {
                cfg.ai_provider = i;
                return;
            }
        }
        for (int i = 0; i < n; ++i) {
            if (cfg.hasApiKeyForProvider(i)) {
                cfg.ai_provider = i;
                return;
            }
        }
    }

} // namespace AiModels
