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
    std::wstring action; // e.g. "internal:ask", "shell:AppsFolder\...", "https://...", "calc.exe"
};

struct FrecencyEntry {
    int count = 0;
    long long last_used = 0; // Unix epoch seconds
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
    int anim_speed = 6;        // 1 (Relaxed) .. 10 (Ultra-Snappy)
    bool anim_fade = true;
    bool anim_height = true;
    bool anim_selection = true;
    bool anim_scroll = true;
    int max_results = 8;

    // [AI]
    std::wstring gemini_api_key; // Decrypted in memory only
    std::wstring gemini_model = L"gemini-3.5-flash-lite";
    int ai_input_pos = 1;           // 0: Top, 1: Bottom (default Bottom)
    int chat_style = 0;             // 0: Right-Aligned Pills, 1: Editorial Hairline, 2: Minimal Indented
    bool chat_show_model = true;
    int chat_max_height_pct = 62;   // 35 .. 80 (% of screen height)
    int chat_line_spacing = 1;      // 0: Compact, 1: Comfortable, 2: Airy
    int chat_code_style = 0;        // 0: Recessed Box, 1: Minimal Outline
    int chat_scrollbar_style = 0;   // 0: Thin Pill, 1: Auto-Hide, 2: Hidden

    // [Clipboard]
    bool clipboard_enabled = true;
    int clipboard_max_items = 30;   // 5 .. 100
    bool clipboard_persist = true;

    // [Appearance] — Surface, Geometry & Typography
    int win_width = 680;
    int header_height = 56;
    int row_height = 46;
    int corner_radius = 12;
    int item_radius = 10;
    int opacity = 242;
    bool glass_blur = true;
    int border_style = 1;           // 0: Off, 1: Subtle 1px, 2: Accent 1px
    int padding_mode = 1;           // 0: Compact, 1: Balanced, 2: Spacious
    int row_gap = 2;                // 0 .. 8 px
    std::wstring font_family = L"Segoe UI";
    int font_size = 16;
    int y_offset_percent = 20;      // 0 .. 45% (0% = flush at top edge or bottom edge)
    COLORREF bg_color = RGB(22, 22, 28);
    COLORREF accent_color = RGB(99, 179, 237);
    bool custom_text_color_enabled = false;
    COLORREF text_color = RGB(242, 244, 250);

    // [Appearance] — Search Bar & Input Controls
    int search_box_pos = 0;         // 0: Top, 1: Bottom
    bool show_settings_icon = true;
    bool show_search_icon = true;
    bool chip_replaces_search_icon = true;
    int chip_style = 0;             // 0: Solid Pill, 1: Soft Tinted, 2: Outline, 3: Accent Text
    bool show_placeholder = true;
    std::wstring placeholder_text = L"Search or type ? to ask...";
    int caret_style = 0;            // 0: Thin Bar, 1: Medium Bar, 2: Underline, 3: Block, 4: Focus Char
    bool caret_blink = true;
    int header_divider = 1;         // 0: None, 1: Subtle Hairline, 2: Full-Width

    // [Appearance] — Launcher, Suggestions & Quick-Dock
    int launcher_style = 0;         // 0: Zen Flow, 1: Hybrid Quick-Dock + Flow
    int dock_style = 0;             // 0: Rounded Pills, 1: Borderless Ghost, 2: Icon-Only
    int dock_position = 0;          // 0: Below Search Bar, 1: Above Search Bar
    bool categorize_results = false;// false: Unified Flat Stream, true: Grouped with Headers
    int selection_style = 0;        // 0: Floating Pill, 1: Soft Tinted Row, 2: Thin Outline, 3: Left Accent Stripe, 4: Minimal Text Glow
    bool show_subtitles = true;
    bool show_type_labels = true;
    bool show_selection_arrow = true;
    bool highlight_matches = true;
    bool show_quick_numbers = false;// Subtle 1..9 shortcut hints (Alt+1..9)

    // [Appearance] — Icons
    int icon_mode = 0;              // 0: Brand Pack + Auto Line-Art, 1: Generic Vector Line Icons, 2: Monochrome Silhouette, 3: Hidden
    int icon_tint = 0;              // 0: Adaptive Monochrome, 1: Accent Colored
    int icon_size = 16;             // 12 .. 22 px

    // [QuickDock]
    std::vector<DockItemDef> dock_items;

    // [IconPresets] (Per-app Retry Line-Art preset: 0=Crisp, 1=Bold, 2=Fine, 3=Silhouette, 4=Generic)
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

        gemini_model = L"gemini-3.5-flash-lite";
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
        std::ifstream f(ini_path);
        if (!f.is_open()) {
            setDefaults();
            save();
            return;
        }

        setDefaults();
        gemini_api_key.clear();
        search_folders.clear();
        bangs.clear();
        custom_commands.clear();
        dock_items.clear();
        icon_presets.clear();
        hidden_ids.clear();
        url_habits.clear();
        frecency.clear();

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
                else if (key == L"model" && !val.empty()) gemini_model = val;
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
        f << "model=" << toUtf8(gemini_model) << "\n";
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
