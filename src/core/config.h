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

struct ModelUsageEntry {
    int prompts = 0;
    int responses = 0;
    long long last_used = 0;
    int day_utc = 0;   // YYYYMMDD UTC date for daily RPD tracking
    int day_reqs = 0;  // Requests sent on day_utc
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

    // [AI]
    int ai_provider = 0; // 0 = Gemini primary, 1 = Groq primary, 2 = NVIDIA NIM primary
    bool ai_auto_failover = true;
    std::wstring gemini_api_key;
    std::wstring gemini_model = L"gemini-4-hydrogen";
    std::wstring gemini_thinking_level = L"low";
    std::wstring gemini_image_model = L"gemini-2.5-flash-image";
    std::wstring groq_api_key;
    std::wstring groq_model = L"openai/gpt-oss-120b";
    std::wstring nvidia_api_key;
    std::wstring nvidia_model = L"meta/llama-3.3-70b-instruct";
    bool groq_browser_search = false;
    bool groq_code_exec = false;
    std::wstring groq_reasoning_format = L"hidden"; // "hidden" or "parsed" 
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

    // [ModelUsage]
    std::map<std::wstring, ModelUsageEntry> model_usage;

    // [FetchedModels]  (strictly per-provider live fetched model caches persisted across restarts)
    std::vector<std::wstring> fetched_gemini_models;
    std::vector<std::wstring> fetched_groq_models;
    std::vector<std::wstring> fetched_nvidia_models;

    // [DisabledModels]  (canonical lowercase keys: "gemini|<id>", "groq|<id>", "nvidia|<id>")
    std::set<std::wstring> disabled_models;

    bool hasApiKeyForProvider(int provider) const {
        if (provider == 1) return !groq_api_key.empty();
        if (provider == 2) return !nvidia_api_key.empty();
        return !gemini_api_key.empty();
    }

    static std::wstring modelDisableKey(int provider, const std::wstring& model) {
        std::wstring m = trim(model);
        for (auto& c : m) c = static_cast<wchar_t>(towlower(c));
        const wchar_t* pref = (provider == 1) ? L"groq|" : ((provider == 2) ? L"nvidia|" : L"gemini|");
        return std::wstring(pref) + m;
    }

    bool isModelDisabled(int provider, const std::wstring& model) const {
        if (model.empty()) return false;
        return disabled_models.count(modelDisableKey(provider, model)) > 0;
    }

    void setModelDisabled(int provider, const std::wstring& model, bool disabled) {
        if (model.empty()) return;
        std::wstring k = modelDisableKey(provider, model);
        if (disabled) disabled_models.insert(std::move(k));
        else disabled_models.erase(k);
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
        gemini_model = L"gemini-4-hydrogen";
        gemini_thinking_level = L"low";
        gemini_image_model = L"gemini-2.5-flash-image";
        groq_model = L"openai/gpt-oss-120b";
        nvidia_model = L"meta/llama-3.3-70b-instruct";
        groq_browser_search = false;
        groq_code_exec = false;
        groq_reasoning_format = L"hidden";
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
        fetched_gemini_models.clear();
        fetched_groq_models.clear();
        fetched_nvidia_models.clear();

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
        gemini_api_key.clear();
        groq_api_key.clear();
        nvidia_api_key.clear();
        search_folders.clear();
        bangs.clear();
        custom_commands.clear();
        dock_items.clear();
        icon_presets.clear();
        disabled_models.clear();
        fetched_gemini_models.clear();
        fetched_groq_models.clear();
        fetched_nvidia_models.clear();
        hidden_ids.clear();
        url_habits.clear();
        frecency.clear();
        model_usage.clear();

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
                if (key == L"api_key_enc") gemini_api_key = decryptSecret(val);
                else if (key == L"groq_api_key_enc") groq_api_key = decryptSecret(val);
                else if (key == L"nvidia_api_key_enc") nvidia_api_key = decryptSecret(val);
                else if (key == L"provider") {
                    if (val == L"groq" || val == L"1") ai_provider = 1;
                    else if (val == L"nvidia" || val == L"nim" || val == L"2") ai_provider = 2;
                    else ai_provider = 0;
                }
                else if (key == L"auto_failover") ai_auto_failover = parseBool(val);
                else if (key == L"model" && !val.empty()) gemini_model = val;
                else if (key == L"thinking_level" && !val.empty()) gemini_thinking_level = val;
                else if (key == L"image_model" && !val.empty()) gemini_image_model = val;
                else if (key == L"groq_model" && !val.empty()) groq_model = val;
                else if (key == L"nvidia_model" && !val.empty()) nvidia_model = val;
                else if (key == L"groq_browser_search") groq_browser_search = parseBool(val);
                else if (key == L"groq_code_exec") groq_code_exec = parseBool(val);
                else if (key == L"groq_reasoning_format" && !val.empty()) {
                    groq_reasoning_format = (val == L"parsed") ? L"parsed" : L"hidden";
                }
                else if (key == L"ai_input_pos") ai_input_pos = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"chat_style") chat_style = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"chat_show_model") chat_show_model = parseBool(val);
                else if (key == L"chat_max_height_pct") chat_max_height_pct = std::clamp(_wtoi(val.c_str()), 35, 80);
                else if (key == L"chat_line_spacing") chat_line_spacing = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"chat_code_style") chat_code_style = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"chat_scrollbar_style") chat_scrollbar_style = std::clamp(_wtoi(val.c_str()), 0, 2);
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
            } else if (section == L"FetchedModels") {
                if (!val.empty()) {
                    if (key.rfind(L"gemini", 0) == 0) fetched_gemini_models.push_back(val);
                    else if (key.rfind(L"groq", 0) == 0) fetched_groq_models.push_back(val);
                    else if (key.rfind(L"nvidia", 0) == 0) fetched_nvidia_models.push_back(val);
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
            } else if (section == L"ModelUsage") {
                if (!key.empty() && !val.empty()) {
                    std::vector<std::wstring> parts;
                    size_t st = 0;
                    while (st <= val.size()) {
                        size_t cm = val.find(L',', st);
                        parts.push_back(cm == std::wstring::npos ? val.substr(st) : val.substr(st, cm - st));
                        if (cm == std::wstring::npos) break;
                        st = cm + 1;
                    }
                    if (parts.size() >= 2) {
                        ModelUsageEntry u;
                        u.prompts   = std::max(0, _wtoi(parts[0].c_str()));
                        u.responses = std::max(0, _wtoi(parts[1].c_str()));
                        if (parts.size() >= 3) u.last_used = _wtoi64(parts[2].c_str());
                        if (parts.size() >= 4) u.day_utc   = std::max(0, _wtoi(parts[3].c_str()));
                        if (parts.size() >= 5) u.day_reqs  = std::max(0, _wtoi(parts[4].c_str()));
                        if (u.prompts > 0 || u.responses > 0 || u.day_reqs > 0) model_usage[key] = u;
                    }
                }
            }
        }

        if (!sawDockSection) setDefaultDock();

        // Drop cached fetched models for any provider that has no saved API key
        if (gemini_api_key.empty()) fetched_gemini_models.clear();
        if (groq_api_key.empty())   fetched_groq_models.clear();
        if (nvidia_api_key.empty()) fetched_nvidia_models.clear();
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
        f << "provider=" << (ai_provider == 1 ? "groq" : (ai_provider == 2 ? "nvidia" : "gemini")) << "\n";
        f << "auto_failover=" << bStr(ai_auto_failover) << "\n";
        f << "model=" << toUtf8(gemini_model) << "\n";
        f << "thinking_level=" << toUtf8(gemini_thinking_level) << "\n";
        f << "image_model=" << toUtf8(gemini_image_model) << "\n";
        f << "groq_model=" << toUtf8(groq_model) << "\n";
        f << "nvidia_model=" << toUtf8(nvidia_model) << "\n";
        f << "groq_browser_search=" << bStr(groq_browser_search) << "\n";
        f << "groq_code_exec=" << bStr(groq_code_exec) << "\n";
        f << "groq_reasoning_format=" << toUtf8(groq_reasoning_format) << "\n";
        f << "ai_input_pos=" << ai_input_pos << "\n";
        f << "chat_style=" << chat_style << "\n";
        f << "chat_show_model=" << bStr(chat_show_model) << "\n";
        f << "chat_max_height_pct=" << chat_max_height_pct << "\n";
        f << "chat_line_spacing=" << chat_line_spacing << "\n";
        f << "chat_code_style=" << chat_code_style << "\n";
        f << "chat_scrollbar_style=" << chat_scrollbar_style << "\n";
        if (!gemini_api_key.empty())
            f << "api_key_enc=" << toUtf8(encryptSecret(gemini_api_key)) << "\n";
        if (!groq_api_key.empty())
            f << "groq_api_key_enc=" << toUtf8(encryptSecret(groq_api_key)) << "\n";
        if (!nvidia_api_key.empty())
            f << "nvidia_api_key_enc=" << toUtf8(encryptSecret(nvidia_api_key)) << "\n";
        f << "\n";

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
        f << "\n[ModelUsage]\n";
        for (const auto& [k, u] : model_usage)
            f << toUtf8(k) << "=" << u.prompts << "," << u.responses << "," << u.last_used
              << "," << u.day_utc << "," << u.day_reqs << "\n";
        if (!disabled_models.empty()) {
            f << "\n[DisabledModels]\n";
            int dIdx = 1;
            for (const auto& dm : disabled_models)
                f << "item" << dIdx++ << "=" << toUtf8(dm) << "\n";
        }
        if ((!gemini_api_key.empty() && !fetched_gemini_models.empty()) ||
            (!groq_api_key.empty() && !fetched_groq_models.empty()) ||
            (!nvidia_api_key.empty() && !fetched_nvidia_models.empty())) {
            f << "\n[FetchedModels]\n";
            if (!gemini_api_key.empty()) {
                for (size_t i = 0; i < fetched_gemini_models.size(); ++i)
                    f << "gemini" << i << "=" << toUtf8(fetched_gemini_models[i]) << "\n";
            }
            if (!groq_api_key.empty()) {
                for (size_t i = 0; i < fetched_groq_models.size(); ++i)
                    f << "groq" << i << "=" << toUtf8(fetched_groq_models[i]) << "\n";
            }
            if (!nvidia_api_key.empty()) {
                for (size_t i = 0; i < fetched_nvidia_models.size(); ++i)
                    f << "nvidia" << i << "=" << toUtf8(fetched_nvidia_models[i]) << "\n";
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

    inline std::wstring providerDisplayName(int provider) {
        if (provider == 1) return L"Groq";
        if (provider == 2) return L"NVIDIA NIM";
        return L"Gemini";
    }

    inline std::wstring providerShortTag(int provider) {
        if (provider == 1) return L"Groq";
        if (provider == 2) return L"NIM";
        return L"Gemini";
    }

    struct ModelEntry {
        int provider = 0; // 0 = Gemini, 1 = Groq, 2 = NVIDIA NIM
        std::wstring model;
    };

    struct ModelQuotaLimits {
        int rpm = 30;
        int rpd = 1000;
        int tpm = 12000;
        int tpd = 200000;
        size_t max_history_chars = 18000;
    };

    inline bool isGemmaModel(const std::wstring& model) {
        return lowerCopy(model).rfind(L"gemma-", 0) == 0;
    }

    // Dynamic capability detection for ANY live-fetched Groq chat model
    inline bool isGroqToolModel(const std::wstring& model) {
        std::wstring low = lowerCopy(model);
        return (low.find(L"gpt-oss") != std::wstring::npos);
    }

    inline bool isGroqVisionModel(const std::wstring& model) {
        std::wstring low = lowerCopy(model);
        return (low.find(L"qwen3.8") != std::wstring::npos ||
                low.find(L"llama-4") != std::wstring::npos ||
                low.find(L"maverick") != std::wstring::npos ||
                low.find(L"scout") != std::wstring::npos ||
                low.find(L"vision") != std::wstring::npos ||
                low.find(L"-vl") != std::wstring::npos);
    }

    inline size_t maxImagesForGroqModel(const std::wstring& model) {
        return isGroqVisionModel(model) ? 3 : 0;
    }

    inline bool isGroqReasoningModel(const std::wstring& model) {
        std::wstring low = lowerCopy(model);
        return (low.find(L"gpt-oss") != std::wstring::npos ||
                low.find(L"qwen3") != std::wstring::npos ||
                low.find(L"qwq") != std::wstring::npos ||
                low.find(L"deepseek-r1") != std::wstring::npos ||
                low.find(L"thinking") != std::wstring::npos ||
                low.find(L"reasoning") != std::wstring::npos);
    }

    inline ModelQuotaLimits getGroqLimits(const std::wstring& model) {
        std::wstring low = lowerCopy(AppConfig::trim(model));
        if (low.find(L"allam-2-7b") != std::wstring::npos) {
            return { 10, 100, 6000, 500000, 6500 };
        }
        if (low.find(L"gpt-oss") != std::wstring::npos || low.find(L"qwen3.8") != std::wstring::npos) {
            return { 10, 100, 8000, 200000, 18000 };
        }
        return { 30, 1000, 12000, 500000, 18000 };
    }

    // NVIDIA NIM multimodal / vision model detection (standard OpenAI image_url on integrate.api.nvidia.com)
    inline bool isNvidiaVisionModel(const std::wstring& model) {
        std::wstring low = lowerCopy(model);
        return (low.find(L"-vl") != std::wstring::npos ||
                low.find(L"vl-") != std::wstring::npos ||
                low.find(L"vision") != std::wstring::npos ||
                low.find(L"omni") != std::wstring::npos ||
                low.find(L"llama-4") != std::wstring::npos ||
                low.find(L"qwen3.6") != std::wstring::npos ||
                low.find(L"kimi-k2.5") != std::wstring::npos ||
                low.find(L"kimi-k2.6") != std::wstring::npos ||
                low.find(L"kimi-k3") != std::wstring::npos ||
                low.find(L"minimax-m3") != std::wstring::npos ||
                low.find(L"phi-4-multimodal") != std::wstring::npos);
    }

    // Exact per-family NVIDIA NIM thinking parameter style:
    // 0 = Standard instruct (NO thinking kwargs — e.g. llama-3.3, kimi-k2-instruct, devstral, minimax-m2.7)
    // 1 = chat_template_kwargs: {"enable_thinking": true|false} (Qwen3, QwQ, Nemotron-3 Super/Nano/Ultra)
    // 2 = chat_template_kwargs: {"thinking": true|false} (Kimi K2.5, Kimi K2.6, Kimi K2-thinking, DeepSeek V3/V4/R1)
    // 3 = reasoning_effort: "low"|"medium"|"high" (Kimi K3/K3.1, Nemotron 3.5, GPT-OSS, Inkling)
    // 4 = chat_template_kwargs: {"thinking_mode": "disabled"|"adaptive"|"enabled"} (MiniMax M3 / M3.1)
    // 5 = chat_template_kwargs: {"enable_thinking": true, "clear_thinking": false} (older GLM-5.2 / GLM-5 / GLM-4.7)
    // 6 = reasoning_effort: "low"|"high"|"max" + chat_template_kwargs: {"clear_thinking": true} (GLM-5.3 / GLM-5.3-Flash)
    inline int nvidiaThinkingStyle(const std::wstring& model) {
        std::wstring low = lowerCopy(model);
        if (low.find(L"kimi-k2-instruct") != std::wstring::npos) {
            return 0;
        }
        if (low.find(L"glm-5.3") != std::wstring::npos || low.find(L"glm-5-3") != std::wstring::npos) {
            return 6;
        }
        if (low.find(L"kimi-k3") != std::wstring::npos ||
            low.find(L"nemotron-3.5") != std::wstring::npos ||
            low.find(L"gpt-oss") != std::wstring::npos ||
            low.find(L"inkling") != std::wstring::npos) {
            return 3;
        }
        if (low.find(L"minimax-m3") != std::wstring::npos) {
            return 4;
        }
        if (low.find(L"glm-5") != std::wstring::npos || low.find(L"glm-4.7") != std::wstring::npos) {
            return 5;
        }
        if (low.find(L"kimi-k2.5") != std::wstring::npos ||
            low.find(L"kimi-k2.6") != std::wstring::npos ||
            low.find(L"kimi-k2-thinking") != std::wstring::npos ||
            low.find(L"deepseek-v4") != std::wstring::npos ||
            low.find(L"deepseek-v3") != std::wstring::npos ||
            low.find(L"deepseek-r1") != std::wstring::npos) {
            return 2;
        }
        if (low.find(L"qwen3") != std::wstring::npos ||
            low.find(L"qwq") != std::wstring::npos ||
            low.find(L"nemotron-3") != std::wstring::npos) {
            return 1;
        }
        return 0;
    }

    inline bool isNvidiaReasoningModel(const std::wstring& model) {
        std::wstring low = lowerCopy(model);
        return nvidiaThinkingStyle(model) != 0 ||
               low.find(L"thinking") != std::wstring::npos ||
               low.find(L"reasoning") != std::wstring::npos;
    }

    inline std::vector<std::wstring> validThinkingLevels(int provider, const std::wstring& model) {
        if (model.empty()) return {};
        std::wstring low = lowerCopy(model);
        if (provider == 1) { // Groq
            if (low.find(L"qwen3") != std::wstring::npos) {
                return { L"minimal", L"low", L"medium", L"high" };
            }
            if (low.find(L"gpt-oss") != std::wstring::npos) {
                return { L"low", L"medium", L"high" };
            }
            if (low.find(L"deepseek-r1") != std::wstring::npos || low.find(L"qwq") != std::wstring::npos) {
                return { L"minimal", L"high" };
            }
            return {};
        }

        if (provider == 2) { // NVIDIA NIM
            int st = nvidiaThinkingStyle(model);
            if (st == 3) {
                if (low.find(L"kimi-k3") != std::wstring::npos || low.find(L"gpt-oss") != std::wstring::npos) {
                    return { L"low", L"medium", L"high" };
                }
                return { L"minimal", L"low", L"medium", L"high" };
            }
            if (st == 4) {
                return { L"minimal", L"medium", L"high" };
            }
            if (st == 6) {
                return { L"low", L"high", L"xhigh" };
            }
            if (st == 1 || st == 2 || st == 5) {
                return { L"minimal", L"high" };
            }
            return {};
        }

        // Gemini
        if (low.rfind(L"gemma-", 0) == 0 || low.rfind(L"gemini-2.", 0) == 0) return {};
        if (low.rfind(L"gemini-4-hydrogen", 0) == 0 || low.rfind(L"gemini-4-neon", 0) == 0) {
            return { L"low", L"medium", L"high", L"xhigh" };
        }
        if (low.rfind(L"gemini-4-", 0) == 0 || low.rfind(L"gemini-3.8-", 0) == 0) {
            return { L"low", L"medium", L"high" };
        }
        return { L"minimal", L"low", L"medium", L"high" };
    }

    inline std::wstring clampThinkingLevel(int provider, const std::wstring& model, const std::wstring& requested) {
        auto valid = validThinkingLevels(provider, model);
        if (valid.empty()) return L"off";
        std::wstring req = lowerCopy(AppConfig::trim(requested));
        if (req == L"none") req = L"minimal";
        if (req.empty()) req = valid.front();
        for (const auto& v : valid) {
            if (v == req) return v;
        }
        if (req == L"minimal") return valid.front();
        if (req == L"xhigh") return valid.back();
        if (valid.size() == 2 && valid[0] == L"minimal" && valid[1] == L"high") {
            return (req == L"minimal") ? L"minimal" : L"high";
        }
        if (req == L"medium") {
            for (const auto& v : valid) if (v == L"high") return v;
        }
        return valid.front();
    }

    inline std::string groqReasoningEffortApiValue(const std::wstring& model, const std::wstring& requested) {
        std::wstring eff = clampThinkingLevel(1, model, requested);
        if (eff == L"off") return "";
        if (eff == L"minimal") return "none";
        return AppConfig::toUtf8(eff);
    }

    inline std::wstring shortModelName(int provider, const std::wstring& model) {
        if (model.empty()) return L"No Model";
        if (provider == 0 && model.rfind(L"gemini-", 0) == 0 && model.size() > 7) {
            return model.substr(7);
        }
        size_t slash = model.find(L'/');
        std::wstring base = (slash != std::wstring::npos && slash + 1 < model.size()) ? model.substr(slash + 1) : model;
        if (provider == 2 && base.size() > 24) {
            size_t instPos = base.rfind(L"-instruct");
            if (instPos != std::wstring::npos && instPos + 9 == base.size()) {
                base = base.substr(0, instPos);
            }
        }
        return base;
    }

    inline std::wstring shortAnyModelName(const std::wstring& model) {
        if (model.rfind(L"gemini-", 0) == 0 && model.size() > 7) return model.substr(7);
        size_t slash = model.find(L'/');
        if (slash != std::wstring::npos && slash + 1 < model.size()) return model.substr(slash + 1);
        return model;
    }

    inline std::wstring shortThinkingTag(const std::wstring& level) {
        if (level == L"minimal" || level == L"none") return L"min";
        if (level == L"medium") return L"med";
        return level;
    }

    inline std::wstring friendlyThinkingLabel(int provider, const std::wstring& level) {
        if (level == L"minimal" || level == L"none") return (provider == 0) ? L"Minimal" : L"Off";
        if (level == L"low") return L"Low";
        if (level == L"medium") return L"Medium";
        if (level == L"high") return L"High";
        if (level == L"xhigh") return (provider == 2) ? L"Max" : L"XHigh";
        return level;
    }

    inline int currentUtcDayInt() {
        std::time_t now = std::time(nullptr);
        std::tm utcTm{};
        gmtime_s(&utcTm, &now);
        return (utcTm.tm_year + 1900) * 10000 + (utcTm.tm_mon + 1) * 100 + utcTm.tm_mday;
    }

    inline int secondsUntilUtcMidnight() {
        std::time_t now = std::time(nullptr);
        std::tm utcTm{};
        gmtime_s(&utcTm, &now);
        int elapsed = utcTm.tm_hour * 3600 + utcTm.tm_min * 60 + utcTm.tm_sec;
        return std::max(1, 86400 - elapsed);
    }

    inline std::wstring formatWaitDuration(int sec) {
        if (sec <= 0) return L"0s";
        if (sec < 60) return std::to_wstring(sec) + L"s";
        int mins = sec / 60;
        int remS = sec % 60;
        if (mins < 60) {
            return (remS > 0) ? (std::to_wstring(mins) + L"m" + std::to_wstring(remS) + L"s")
                              : (std::to_wstring(mins) + L"m");
        }
        int hrs = mins / 60;
        int remM = mins % 60;
        return (remM > 0) ? (std::to_wstring(hrs) + L"h" + std::to_wstring(remM) + L"m")
                          : (std::to_wstring(hrs) + L"h");
    }

    inline std::wstring formatCompactTokens(int tok) {
        if (tok < 0) return L"?";
        if (tok >= 1000) {
            int tenths = (tok + 50) / 100;
            int whole = tenths / 10;
            int frac = tenths % 10;
            if (frac == 0) return std::to_wstring(whole) + L"K";
            return std::to_wstring(whole) + L"." + std::to_wstring(frac) + L"K";
        }
        return std::to_wstring(tok);
    }

    // ==================== STRICT FETCHED-ONLY PER-PROVIDER REGISTRY ====================
    // Never returns hardcoded models or models from another provider.
    class Registry {
        std::mutex mtx_;
        std::vector<std::wstring> gemini_;
        std::vector<std::wstring> groq_;
        std::vector<std::wstring> nvidia_;
        bool gemini_loaded_ = false;
        bool groq_loaded_ = false;
        bool nvidia_loaded_ = false;

        static std::vector<std::wstring> dedup(const std::vector<std::wstring>& in) {
            std::vector<std::wstring> out;
            for (const auto& m : in) {
                std::wstring t = AppConfig::trim(m);
                if (t.empty()) continue;
                std::wstring low = lowerCopy(t);
                bool seen = false;
                for (const auto& ex : out) {
                    if (lowerCopy(ex) == low) { seen = true; break; }
                }
                if (!seen) out.push_back(std::move(t));
            }
            return out;
        }
    public:
        static Registry& instance() {
            static Registry r;
            return r;
        }

        void loadFromConfig(const AppConfig& cfg) {
            std::lock_guard<std::mutex> lock(mtx_);
            if (!cfg.gemini_api_key.empty() && !cfg.fetched_gemini_models.empty() && gemini_.empty()) {
                gemini_ = dedup(cfg.fetched_gemini_models);
                gemini_loaded_ = !gemini_.empty();
            } else if (cfg.gemini_api_key.empty()) {
                gemini_.clear();
                gemini_loaded_ = false;
            }

            if (!cfg.groq_api_key.empty() && !cfg.fetched_groq_models.empty() && groq_.empty()) {
                groq_ = dedup(cfg.fetched_groq_models);
                groq_loaded_ = !groq_.empty();
            } else if (cfg.groq_api_key.empty()) {
                groq_.clear();
                groq_loaded_ = false;
            }

            if (!cfg.nvidia_api_key.empty() && !cfg.fetched_nvidia_models.empty() && nvidia_.empty()) {
                nvidia_ = dedup(cfg.fetched_nvidia_models);
                nvidia_loaded_ = !nvidia_.empty();
            } else if (cfg.nvidia_api_key.empty()) {
                nvidia_.clear();
                nvidia_loaded_ = false;
            }
        }

        void syncToConfig(AppConfig& cfg) {
            std::lock_guard<std::mutex> lock(mtx_);
            cfg.fetched_gemini_models = cfg.gemini_api_key.empty() ? std::vector<std::wstring>{} : gemini_;
            cfg.fetched_groq_models   = cfg.groq_api_key.empty()   ? std::vector<std::wstring>{} : groq_;
            cfg.fetched_nvidia_models = cfg.nvidia_api_key.empty() ? std::vector<std::wstring>{} : nvidia_;
        }

        void setGeminiModels(const std::vector<std::wstring>& list) {
            auto clean = dedup(list);
            std::lock_guard<std::mutex> lock(mtx_);
            gemini_ = std::move(clean);
            gemini_loaded_ = !gemini_.empty();
        }

        void setGroqModels(const std::vector<std::wstring>& list) {
            auto clean = dedup(list);
            std::lock_guard<std::mutex> lock(mtx_);
            groq_ = std::move(clean);
            groq_loaded_ = !groq_.empty();
        }

        void setNvidiaModels(const std::vector<std::wstring>& list) {
            auto clean = dedup(list);
            std::lock_guard<std::mutex> lock(mtx_);
            nvidia_ = std::move(clean);
            nvidia_loaded_ = !nvidia_.empty();
        }

        void clearProvider(int provider) {
            std::lock_guard<std::mutex> lock(mtx_);
            if (provider == 1) { groq_.clear(); groq_loaded_ = false; }
            else if (provider == 2) { nvidia_.clear(); nvidia_loaded_ = false; }
            else { gemini_.clear(); gemini_loaded_ = false; }
        }

        void clearAll() {
            std::lock_guard<std::mutex> lock(mtx_);
            gemini_.clear();
            groq_.clear();
            nvidia_.clear();
            gemini_loaded_ = false;
            groq_loaded_ = false;
            nvidia_loaded_ = false;
        }

        bool isLoaded(int provider) {
            std::lock_guard<std::mutex> lock(mtx_);
            if (provider == 1) return groq_loaded_;
            if (provider == 2) return nvidia_loaded_;
            return gemini_loaded_;
        }

        // Strictly returns ONLY fetched models for this specific provider (never hardcoded defaults!)
        std::vector<std::wstring> getModels(int provider) {
            std::lock_guard<std::mutex> lock(mtx_);
            if (provider == 1) return groq_;
            if (provider == 2) return nvidia_;
            return gemini_;
        }

        bool containsModel(int provider, const std::wstring& model) {
            std::wstring low = lowerCopy(AppConfig::trim(model));
            if (low.empty()) return false;
            std::lock_guard<std::mutex> lock(mtx_);
            const auto& vec = (provider == 1) ? groq_ : ((provider == 2) ? nvidia_ : gemini_);
            for (const auto& m : vec) {
                if (lowerCopy(m) == low) return true;
            }
            return false;
        }
    };

    // ==================== LIVE ACTIVE RPM / RPD / TPM QUOTA TRACKER (GROQ + NVIDIA NIM) ====================
    struct QuotaSnapshot {
        int rpm_used = 0;
        int rpm_limit = 10;
        int rpm_reset_sec = 0;

        int rpd_used = 0;
        int rpd_limit = 100;
        int rpd_reset_sec = 0;

        int tpm_remaining = -1;
        int tpm_limit = 8000;
        int tpm_reset_sec = 0;
        int tpd_limit = 200000;

        int retry_wait_sec = 0;
        bool is_rpm_limited = false;
        bool is_rpd_limited = false;
        bool is_tpm_limited = false;
    };

    class RateLimitTracker {
        static constexpr const wchar_t* kNimPoolKey = L"__nvidia_nim_global__";
        static constexpr int kNimRpmLimit = 40; // NVIDIA NIM free tier: 40 RPM across integrate.api.nvidia.com

        struct ModelState {
            std::deque<long long> minute_stamps;
            int day_utc = 0;
            int day_used = 0;
            int server_rpd_limit = -1;
            long long server_rpd_reset_at = 0;
            int server_tpm_limit = -1;
            int server_tpm_remaining = -1;
            long long server_tpm_reset_at = 0;
            long long blocked_until = 0;
        };

        std::mutex mtx_;
        std::map<std::wstring, ModelState> states_;

        static std::wstring normKey(const std::wstring& model) {
            return lowerCopy(AppConfig::trim(model));
        }

        static void pruneWindow(ModelState& st, long long nowSec, int todayUtc) {
            while (!st.minute_stamps.empty() && (nowSec - st.minute_stamps.front()) >= 60) {
                st.minute_stamps.pop_front();
            }
            if (st.day_utc != todayUtc) {
                st.day_utc = todayUtc;
                st.day_used = 0;
                st.server_rpd_reset_at = 0;
            }
            if (st.server_tpm_reset_at > 0 && nowSec >= st.server_tpm_reset_at) {
                st.server_tpm_remaining = st.server_tpm_limit;
                st.server_tpm_reset_at = 0;
            }
            if (st.blocked_until > 0 && nowSec >= st.blocked_until) {
                st.blocked_until = 0;
            }
        }

    public:
        static RateLimitTracker& instance() {
            static RateLimitTracker t;
            return t;
        }

        void loadFromConfig(const AppConfig& cfg) {
            std::lock_guard<std::mutex> lock(mtx_);
            int today = currentUtcDayInt();
            for (const auto& [k, u] : cfg.model_usage) {
                auto& st = states_[normKey(k)];
                if (u.day_utc == today) {
                    st.day_utc = today;
                    st.day_used = std::max(st.day_used, u.day_reqs);
                } else {
                    st.day_utc = today;
                    st.day_used = 0;
                }
            }
        }

        void syncToConfig(AppConfig& cfg) {
            std::lock_guard<std::mutex> lock(mtx_);
            int today = currentUtcDayInt();
            long long nowSec = static_cast<long long>(std::time(nullptr));
            for (auto& [k, st] : states_) {
                if (k == kNimPoolKey) continue;
                pruneWindow(st, nowSec, today);
                if (st.day_used > 0) {
                    auto& u = cfg.model_usage[k];
                    u.day_utc = today;
                    u.day_reqs = st.day_used;
                }
            }
        }

        void recordAttempt(const std::wstring& model, AppConfig* cfgToPersist = nullptr) {
            std::wstring key = normKey(model);
            if (key.empty()) return;
            long long nowSec = static_cast<long long>(std::time(nullptr));
            int today = currentUtcDayInt();

            std::lock_guard<std::mutex> lock(mtx_);
            auto& st = states_[key];
            pruneWindow(st, nowSec, today);
            st.minute_stamps.push_back(nowSec);
            st.day_used++;
            if (cfgToPersist) {
                auto& u = cfgToPersist->model_usage[key];
                u.day_utc = today;
                u.day_reqs = st.day_used;
                cfgToPersist->save();
            }
        }

        void recordNimAttempt() {
            long long nowSec = static_cast<long long>(std::time(nullptr));
            int today = currentUtcDayInt();
            std::lock_guard<std::mutex> lock(mtx_);
            auto& st = states_[kNimPoolKey];
            pruneWindow(st, nowSec, today);
            st.minute_stamps.push_back(nowSec);
            st.day_used++;
        }

        void markNimRateLimited(int retryAfterSec) {
            long long nowSec = static_cast<long long>(std::time(nullptr));
            int waitSec = (retryAfterSec > 0 && retryAfterSec <= 300) ? retryAfterSec : 15;
            std::lock_guard<std::mutex> lock(mtx_);
            auto& st = states_[kNimPoolKey];
            st.blocked_until = std::max(st.blocked_until, nowSec + waitSec);
        }

        QuotaSnapshot getNimSnapshot() {
            QuotaSnapshot snap;
            snap.rpm_limit = kNimRpmLimit;
            snap.rpd_limit = 0;
            snap.tpm_limit = 0;

            long long nowSec = static_cast<long long>(std::time(nullptr));
            int today = currentUtcDayInt();

            std::lock_guard<std::mutex> lock(mtx_);
            auto it = states_.find(kNimPoolKey);
            if (it != states_.end()) {
                auto& st = it->second;
                pruneWindow(st, nowSec, today);
                snap.rpm_used = static_cast<int>(st.minute_stamps.size());
                if (!st.minute_stamps.empty()) {
                    snap.rpm_reset_sec = std::max(1, static_cast<int>(60 - (nowSec - st.minute_stamps.front())));
                }
                snap.rpd_used = st.day_used;
                if (st.blocked_until > nowSec) {
                    snap.retry_wait_sec = static_cast<int>(st.blocked_until - nowSec);
                }
            }
            snap.is_rpm_limited = (snap.rpm_used >= snap.rpm_limit);
            return snap;
        }

        std::wstring formatNimPillQuota() {
            QuotaSnapshot q = getNimSnapshot();
            if (q.is_rpm_limited) {
                return L"RPM " + std::to_wstring(q.rpm_used) + L"/" + std::to_wstring(q.rpm_limit) +
                       L" (" + formatWaitDuration(q.rpm_reset_sec) + L")";
            }
            if (q.retry_wait_sec > 0) {
                return L"WAIT " + formatWaitDuration(q.retry_wait_sec);
            }
            return std::to_wstring(q.rpm_used) + L"/" + std::to_wstring(q.rpm_limit) + L"m";
        }

        void updateFromServerHeaders(const std::wstring& model,
                                     int limitReq, int remReq, int resetReqSec,
                                     int limitTok, int remTok, int resetTokSec,
                                     int retryAfterSec, DWORD statusCode,
                                     AppConfig* cfgToPersist = nullptr) {
            std::wstring key = normKey(model);
            if (key.empty()) return;
            long long nowSec = static_cast<long long>(std::time(nullptr));
            int today = currentUtcDayInt();

            std::lock_guard<std::mutex> lock(mtx_);
            auto& st = states_[key];
            pruneWindow(st, nowSec, today);

            bool dirtyDay = false;
            if (limitReq > 0) st.server_rpd_limit = limitReq;
            if (remReq >= 0) {
                int effLim = (st.server_rpd_limit > 0) ? st.server_rpd_limit : getGroqLimits(model).rpd;
                int srvUsed = std::clamp(effLim - remReq, 0, effLim);
                if (srvUsed != st.day_used) {
                    st.day_used = srvUsed;
                    dirtyDay = true;
                }
            }
            if (resetReqSec > 0) st.server_rpd_reset_at = nowSec + resetReqSec;

            if (limitTok > 0) st.server_tpm_limit = limitTok;
            if (remTok >= 0) st.server_tpm_remaining = remTok;
            if (resetTokSec > 0) st.server_tpm_reset_at = nowSec + resetTokSec;

            if (statusCode == 429) {
                int waitSec = retryAfterSec;
                if (waitSec <= 0 && resetTokSec > 0) waitSec = resetTokSec;
                if (waitSec <= 0) waitSec = 15;
                st.blocked_until = std::max(st.blocked_until, nowSec + waitSec);
            }

            if (dirtyDay && cfgToPersist) {
                auto& u = cfgToPersist->model_usage[key];
                u.day_utc = today;
                u.day_reqs = st.day_used;
                cfgToPersist->save();
            }
        }

        QuotaSnapshot getSnapshot(const std::wstring& model) {
            QuotaSnapshot snap;
            ModelQuotaLimits base = getGroqLimits(model);
            snap.rpm_limit = base.rpm;
            snap.rpd_limit = base.rpd;
            snap.tpm_limit = base.tpm;
            snap.tpd_limit = base.tpd;

            std::wstring key = normKey(model);
            long long nowSec = static_cast<long long>(std::time(nullptr));
            int today = currentUtcDayInt();

            std::lock_guard<std::mutex> lock(mtx_);
            auto it = states_.find(key);
            if (it != states_.end()) {
                auto& st = it->second;
                pruneWindow(st, nowSec, today);

                snap.rpm_used = static_cast<int>(st.minute_stamps.size());
                if (!st.minute_stamps.empty()) {
                    snap.rpm_reset_sec = std::max(1, static_cast<int>(60 - (nowSec - st.minute_stamps.front())));
                }
                if (st.server_rpd_limit > 0) snap.rpd_limit = st.server_rpd_limit;
                snap.rpd_used = std::clamp(st.day_used, 0, snap.rpd_limit);
                snap.rpd_reset_sec = (st.server_rpd_reset_at > nowSec)
                    ? static_cast<int>(st.server_rpd_reset_at - nowSec)
                    : secondsUntilUtcMidnight();

                if (st.server_tpm_limit > 0) snap.tpm_limit = st.server_tpm_limit;
                snap.tpm_remaining = st.server_tpm_remaining;
                if (st.server_tpm_reset_at > nowSec) {
                    snap.tpm_reset_sec = static_cast<int>(st.server_tpm_reset_at - nowSec);
                }
                if (st.blocked_until > nowSec) {
                    snap.retry_wait_sec = static_cast<int>(st.blocked_until - nowSec);
                }
            } else {
                snap.rpd_reset_sec = secondsUntilUtcMidnight();
            }

            snap.is_rpm_limited = (snap.rpm_used >= snap.rpm_limit);
            snap.is_rpd_limited = (snap.rpd_used >= snap.rpd_limit);
            snap.is_tpm_limited = (snap.tpm_remaining >= 0 && snap.tpm_remaining < 250 && snap.tpm_reset_sec > 0);
            return snap;
        }

        std::wstring formatPillQuota(const std::wstring& model) {
            QuotaSnapshot q = getSnapshot(model);
            if (q.is_rpd_limited) {
                return L"RPD " + std::to_wstring(q.rpd_used) + L"/" + std::to_wstring(q.rpd_limit) +
                       L" (" + formatWaitDuration(q.rpd_reset_sec) + L")";
            }
            if (q.is_rpm_limited) {
                return L"RPM " + std::to_wstring(q.rpm_used) + L"/" + std::to_wstring(q.rpm_limit) +
                       L" (" + formatWaitDuration(q.rpm_reset_sec) + L")";
            }
            if (q.retry_wait_sec > 0) {
                return L"WAIT " + formatWaitDuration(q.retry_wait_sec);
            }
            return std::to_wstring(q.rpm_used) + L"/" + std::to_wstring(q.rpm_limit) + L"m " +
                   std::to_wstring(q.rpd_used) + L"/" + std::to_wstring(q.rpd_limit) + L"d";
        }

        std::wstring formatModelStatusLine(const std::wstring& model) {
            QuotaSnapshot q = getSnapshot(model);
            std::wstring out = shortModelName(1, model) + L": " +
                std::to_wstring(q.rpm_used) + L"/" + std::to_wstring(q.rpm_limit) + L"m \u00B7 " +
                std::to_wstring(q.rpd_used) + L"/" + std::to_wstring(q.rpd_limit) + L"d";
            if (q.is_rpd_limited) {
                out += L" [RPD " + formatWaitDuration(q.rpd_reset_sec) + L"]";
            } else if (q.is_rpm_limited) {
                out += L" [RPM " + formatWaitDuration(q.rpm_reset_sec) + L"]";
            } else if (q.retry_wait_sec > 0) {
                out += L" [Wait " + formatWaitDuration(q.retry_wait_sec) + L"]";
            } else if (q.tpm_remaining >= 0) {
                out += L" \u00B7 " + formatCompactTokens(q.tpm_remaining) + L"/" + formatCompactTokens(q.tpm_limit);
            }
            return out;
        }

        std::wstring formatGroqQuotaLine() {
            auto list = Registry::instance().getModels(1);
            if (list.empty()) return L"Groq Quota: Save Groq API key & click Refresh Models";
            std::wstring out = L"Groq Quota: ";
            size_t cap = std::min<size_t>(list.size(), 4);
            for (size_t i = 0; i < cap; ++i) {
                if (i > 0) out += L"  \u00B7  ";
                QuotaSnapshot q = getSnapshot(list[i]);
                std::wstring nm = shortModelName(1, list[i]);
                if (nm.size() > 12) nm = nm.substr(0, 12);
                out += nm + L" " + std::to_wstring(q.rpm_used) + L"/" + std::to_wstring(q.rpm_limit) + L"m " +
                       std::to_wstring(q.rpd_used) + L"/" + std::to_wstring(q.rpd_limit) + L"d";
            }
            return out;
        }

        std::wstring formatNimQuotaLine() {
            QuotaSnapshot nq = getNimSnapshot();
            std::wstring out = L"NVIDIA NIM Quota: " + std::to_wstring(nq.rpm_used) + L"/" +
                std::to_wstring(nq.rpm_limit) + L" req/min  \u00B7  " +
                std::to_wstring(nq.rpd_used) + L" requests today";
            if (nq.is_rpm_limited) out += L"  (resets in " + formatWaitDuration(nq.rpm_reset_sec) + L")";
            else if (nq.retry_wait_sec > 0) out += L"  (cooldown " + formatWaitDuration(nq.retry_wait_sec) + L")";
            return out;
        }

        void clearAll(AppConfig* cfgToPersist = nullptr) {
            std::lock_guard<std::mutex> lock(mtx_);
            states_.clear();
            if (cfgToPersist) {
                for (auto& [k, u] : cfgToPersist->model_usage) {
                    u.day_reqs = 0;
                    u.day_utc = currentUtcDayInt();
                }
                cfgToPersist->save();
            }
        }
    };

    inline std::wstring formatCompactModelLabel(int provider, const std::wstring& model, const std::wstring& requestedLevel) {
        if (model.empty()) return L"Select Model";
        std::wstring name = shortModelName(provider, model);
        if (name.size() > 22) name = name.substr(0, 20) + L"..";
        std::wstring eff = clampThinkingLevel(provider, model, requestedLevel);
        return (eff == L"off") ? name : (name + L" \u00B7 " + shortThinkingTag(eff));
    }

    inline std::wstring formatModelPillLabel(int provider, const std::wstring& model, const std::wstring& requestedLevel) {
        if (model.empty()) return L"Select Model";
        std::wstring name = shortModelName(provider, model);
        std::wstring eff = clampThinkingLevel(provider, model, requestedLevel);
        std::wstring base = (eff == L"off") ? name : (name + L" \u00B7 " + shortThinkingTag(eff));
        if (provider == 1) {
            base += L" \u00B7 " + RateLimitTracker::instance().formatPillQuota(model);
        } else if (provider == 2) {
            base += L" \u00B7 " + RateLimitTracker::instance().formatNimPillQuota();
        }
        return base;
    }

    // STRICTLY fetched-only models for a single provider (Settings UI — completely separate per provider!)
    inline std::vector<std::wstring> getAllCatalogModelsForProvider(int provider, const AppConfig* cfg = nullptr) {
        if (cfg && !cfg->hasApiKeyForProvider(provider)) {
            return {};
        }
        return Registry::instance().getModels(provider);
    }

    // Strictly enabled fetched models for a single provider (returns empty if user disabled all models for this provider)
    inline std::vector<std::wstring> getEnabledModelsForProvider(int provider, const AppConfig& cfg) {
        auto all = getAllCatalogModelsForProvider(provider, &cfg);
        if (all.empty()) return {};
        std::vector<std::wstring> enabled;
        for (const auto& m : all) {
            if (!cfg.isModelDisabled(provider, m)) enabled.push_back(m);
        }
        return enabled;
    }

    // Unified mixed list of ALL enabled fetched models across all configured providers (for ? Search Bar selector!)
    inline std::vector<ModelEntry> getAllEnabledMixedModels(const AppConfig& cfg) {
        std::vector<ModelEntry> out;
        int firstProv = std::clamp(cfg.ai_provider, 0, 2);
        int order[3] = { firstProv, (firstProv + 1) % 3, (firstProv + 2) % 3 };
        for (int p : order) {
            if (!cfg.hasApiKeyForProvider(p)) continue;
            auto list = getEnabledModelsForProvider(p, cfg);
            for (const auto& m : list) {
                out.push_back({ p, m });
            }
        }
        return out;
    }

    // Ensures a provider's active primary model is strictly from its OWN enabled fetched models (never mixed!)
    inline void ensurePrimaryModelEnabled(AppConfig& cfg, int provider) {
        std::wstring& primary = (provider == 1) ? cfg.groq_model
                              : ((provider == 2) ? cfg.nvidia_model : cfg.gemini_model);
        auto enabled = getEnabledModelsForProvider(provider, cfg);
        if (enabled.empty()) return;
        std::wstring lowP = lowerCopy(AppConfig::trim(primary));
        for (const auto& m : enabled) {
            if (lowerCopy(m) == lowP) {
                primary = m;
                return;
            }
        }
        primary = enabled.front();
    }

    // Ensures active ai_provider points to a configured provider with fetched models (if any exist)
    inline void ensureValidActiveProvider(AppConfig& cfg) {
        for (int p = 0; p < 3; ++p) ensurePrimaryModelEnabled(cfg, p);
        int cur = std::clamp(cfg.ai_provider, 0, 2);
        if (cfg.hasApiKeyForProvider(cur) && !getEnabledModelsForProvider(cur, cfg).empty()) {
            return;
        }
        for (int p = 0; p < 3; ++p) {
            if (cfg.hasApiKeyForProvider(p) && !getEnabledModelsForProvider(p, cfg).empty()) {
                cfg.ai_provider = p;
                return;
            }
        }
        for (int p = 0; p < 3; ++p) {
            if (cfg.hasApiKeyForProvider(p)) {
                cfg.ai_provider = p;
                return;
            }
        }
    }

    // Thread-safe active tracker for per-model prompts sent & responses generated
    class UsageTracker {
        std::mutex mtx_;
        std::map<std::wstring, ModelUsageEntry> stats_;
    public:
        static UsageTracker& instance() {
            static UsageTracker t;
            return t;
        }

        static std::wstring normalizeKey(const std::wstring& model) {
            return lowerCopy(AppConfig::trim(model));
        }

        void loadFromConfig(const AppConfig& cfg) {
            std::lock_guard<std::mutex> lock(mtx_);
            stats_ = cfg.model_usage;
        }

        void syncToConfig(AppConfig& cfg) {
            std::lock_guard<std::mutex> lock(mtx_);
            for (const auto& [k, u] : stats_) {
                auto& dst = cfg.model_usage[k];
                dst.prompts = u.prompts;
                dst.responses = u.responses;
                dst.last_used = u.last_used;
            }
        }

        void recordPrompt(const std::wstring& model, AppConfig* cfgToPersist = nullptr) {
            std::wstring key = normalizeKey(model);
            if (key.empty()) return;
            std::lock_guard<std::mutex> lock(mtx_);
            auto& e = stats_[key];
            e.prompts++;
            e.last_used = static_cast<long long>(std::time(nullptr));
            if (cfgToPersist) {
                auto& dst = cfgToPersist->model_usage[key];
                dst.prompts = e.prompts;
                dst.responses = e.responses;
                dst.last_used = e.last_used;
                cfgToPersist->save();
            }
        }

        void recordResponse(const std::wstring& model, AppConfig* cfgToPersist = nullptr) {
            std::wstring key = normalizeKey(model);
            if (key.empty()) return;
            std::lock_guard<std::mutex> lock(mtx_);
            auto& e = stats_[key];
            e.responses++;
            e.last_used = static_cast<long long>(std::time(nullptr));
            if (cfgToPersist) {
                auto& dst = cfgToPersist->model_usage[key];
                dst.prompts = e.prompts;
                dst.responses = e.responses;
                dst.last_used = e.last_used;
                cfgToPersist->save();
            }
        }

        ModelUsageEntry getForModel(const std::wstring& model) {
            std::wstring key = normalizeKey(model);
            std::lock_guard<std::mutex> lock(mtx_);
            auto it = stats_.find(key);
            if (it == stats_.end()) return {};
            return it->second;
        }

        std::vector<std::pair<std::wstring, ModelUsageEntry>> getAllSorted() {
            std::vector<std::pair<std::wstring, ModelUsageEntry>> out;
            {
                std::lock_guard<std::mutex> lock(mtx_);
                for (const auto& kv : stats_) {
                    if (kv.second.prompts > 0 || kv.second.responses > 0) {
                        out.push_back(kv);
                    }
                }
            }
            std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
                if (a.second.responses != b.second.responses) return a.second.responses > b.second.responses;
                if (a.second.prompts != b.second.prompts) return a.second.prompts > b.second.prompts;
                return a.second.last_used > b.second.last_used;
            });
            return out;
        }

        void clearAll(AppConfig* cfgToPersist = nullptr) {
            std::lock_guard<std::mutex> lock(mtx_);
            stats_.clear();
            if (cfgToPersist) {
                cfgToPersist->model_usage.clear();
                cfgToPersist->save();
            }
        }
    };

} // namespace AiModels
