#pragma once
#include <windows.h>
#include <wincrypt.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <array>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <cwctype>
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

enum AiProviderId : int {
    AI_PROVIDER_GROQ   = 0,
    AI_PROVIDER_NVIDIA = 1,
    AI_PROVIDER_GEMINI = 2,
    AI_PROVIDER_COUNT  = 3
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

    // [AI] — Multi-provider support: 0 = Groq, 1 = NVIDIA NIM, 2 = Google Gemini (all DPAPI encrypted, NO max token limit)
    int ai_provider = AI_PROVIDER_GROQ;
    std::wstring groq_api_key;
    std::wstring groq_model = L"openai/gpt-oss-120b";
    std::vector<std::wstring> groq_fetched_models;
    std::vector<std::wstring> groq_custom_models;

    std::wstring nvidia_api_key;
    std::wstring nvidia_model = L"nvidia/nemotron-3.5-super-vl-120b-a12b";
    std::vector<std::wstring> nvidia_fetched_models;
    std::vector<std::wstring> nvidia_custom_models;

    std::wstring gemini_api_key;
    std::wstring gemini_model = L"gemini-helium";
    std::vector<std::wstring> gemini_fetched_models;
    std::vector<std::wstring> gemini_custom_models;

    std::wstring ai_thinking_level = L"low"; // off/none | minimal | low | medium | high | xhigh (auto-clamped per provider+model)
    bool ai_show_thinking = false;
    bool ai_auto_failover = true;
    int ai_text_timeout_sec = 3;         // First-response timeout (sec) for text prompts before switching models
    int ai_image_timeout_sec = 5;        // First-response timeout (sec) for image prompts before switching models
    int ai_max_failover_models = 4;      // Max models to try (2..6) before falling back to AI web bang
    std::wstring ai_fallback_bang = L"ai"; // Bang trigger opened in browser if no AI model responds (empty = off)
    bool ai_use_texify_ocr = true;         // Extract image text/LaTeX locally via one-shot Texify helper before sending query
    std::set<std::wstring> ai_disabled_models; // lowercase "groq|id", "nvidia|id", "gemini|id"

    // [AI] — Chat Display & Markdown Preview
    int ai_input_pos = 1;           // 1 = Bottom, 0 = Top
    int chat_style = 0;             // 0 = User Pills, 1 = Hairline, 2 = Indented
    bool chat_show_model = true;
    int chat_max_height_pct = 62;
    int chat_line_spacing = 1;      // 0 = Compact, 1 = Comfy, 2 = Airy
    int chat_code_style = 0;
    int chat_scrollbar_style = 0;   // 0 = Thin, 1 = Auto, 2 = Hidden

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
    std::wstring placeholder_text = L"Search apps, files, or ? to ask AI...";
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

    static std::wstring lowerCopyW(std::wstring s) {
        for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
        return s;
    }

    static std::wstring providerKeyPrefix(int p) {
        if (p == AI_PROVIDER_NVIDIA) return L"nvidia";
        if (p == AI_PROVIDER_GEMINI) return L"gemini";
        return L"groq";
    }

    static int clampProvider(int p) {
        return std::clamp(p, 0, AI_PROVIDER_COUNT - 1);
    }

    const std::wstring& providerApiKey(int p) const {
        if (p == AI_PROVIDER_NVIDIA) return nvidia_api_key;
        if (p == AI_PROVIDER_GEMINI) return gemini_api_key;
        return groq_api_key;
    }

    static void wipeString(std::wstring& s) {
        if (!s.empty()) {
            SecureZeroMemory(s.data(), s.size() * sizeof(wchar_t));
            s.clear();
        }
    }

    void setProviderApiKey(int p, const std::wstring& key) {
        std::wstring& slot = (p == AI_PROVIDER_NVIDIA) ? nvidia_api_key
                           : ((p == AI_PROVIDER_GEMINI) ? gemini_api_key : groq_api_key);
        if (key.empty()) {
            wipeString(slot);
        } else {
            slot = key;
        }
    }

    const std::wstring& providerModel(int p) const {
        if (p == AI_PROVIDER_NVIDIA) return nvidia_model;
        if (p == AI_PROVIDER_GEMINI) return gemini_model;
        return groq_model;
    }

    void setProviderModel(int p, const std::wstring& model) {
        if (p == AI_PROVIDER_NVIDIA) nvidia_model = model;
        else if (p == AI_PROVIDER_GEMINI) gemini_model = model;
        else groq_model = model;
    }

    std::vector<std::wstring>& providerFetched(int p) {
        if (p == AI_PROVIDER_NVIDIA) return nvidia_fetched_models;
        if (p == AI_PROVIDER_GEMINI) return gemini_fetched_models;
        return groq_fetched_models;
    }

    const std::vector<std::wstring>& providerFetched(int p) const {
        if (p == AI_PROVIDER_NVIDIA) return nvidia_fetched_models;
        if (p == AI_PROVIDER_GEMINI) return gemini_fetched_models;
        return groq_fetched_models;
    }

    std::vector<std::wstring>& providerCustom(int p) {
        if (p == AI_PROVIDER_NVIDIA) return nvidia_custom_models;
        if (p == AI_PROVIDER_GEMINI) return gemini_custom_models;
        return groq_custom_models;
    }

    const std::vector<std::wstring>& providerCustom(int p) const {
        if (p == AI_PROVIDER_NVIDIA) return nvidia_custom_models;
        if (p == AI_PROVIDER_GEMINI) return gemini_custom_models;
        return groq_custom_models;
    }

    bool hasProviderKey(int p) const {
        return !trim(providerApiKey(p)).empty();
    }

    bool hasGroqKey() const {
        return hasProviderKey(AI_PROVIDER_GROQ);
    }

    bool hasAnyAiKey() const {
        return hasProviderKey(AI_PROVIDER_GROQ) ||
               hasProviderKey(AI_PROVIDER_NVIDIA) ||
               hasProviderKey(AI_PROVIDER_GEMINI);
    }

    static std::wstring disabledKeyFor(int p, const std::wstring& model) {
        return providerKeyPrefix(p) + L"|" + lowerCopyW(trim(model));
    }

    bool isModelDisabled(int p, const std::wstring& model) const {
        if (model.empty()) return false;
        return ai_disabled_models.count(disabledKeyFor(p, model)) > 0;
    }

    void setModelDisabled(int p, const std::wstring& model, bool disabled) {
        std::wstring k = disabledKeyFor(p, model);
        if (trim(model).empty()) return;
        if (disabled) ai_disabled_models.insert(std::move(k));
        else ai_disabled_models.erase(k);
    }

    bool addCustomModel(int p, const std::wstring& rawModel) {
        std::wstring m = trim(rawModel);
        if (m.empty()) return false;
        auto& custom = providerCustom(p);
        std::wstring lm = lowerCopyW(m);
        bool exists = false;
        for (const auto& ex : custom) {
            if (lowerCopyW(ex) == lm) { exists = true; break; }
        }
        if (!exists) custom.push_back(m);
        setModelDisabled(p, m, false);
        if (providerModel(p).empty()) setProviderModel(p, m);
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

    static std::wstring getExePath() {
        wchar_t buf[MAX_PATH]{};
        GetModuleFileNameW(nullptr, buf, MAX_PATH);
        return std::wstring(buf);
    }

    static std::wstring getExeDir() {
        std::wstring p = getExePath();
        size_t pos = p.find_last_of(L"\\/");
        return (pos == std::wstring::npos) ? L"." : p.substr(0, pos);
    }

    static bool isDirWritable(const std::filesystem::path& dir) {
        std::filesystem::path probe = dir / (L".qp_write_probe_" + std::to_wstring(GetCurrentProcessId()));
        HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
            FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        CloseHandle(h);
        return true;
    }

    static bool isInstalledMode() {
        static const bool s_installed = []() -> bool {
            std::error_code ec;
            std::filesystem::path exeDir(getExeDir());

            if (std::filesystem::exists(exeDir / L"portable.txt", ec) ||
                std::filesystem::exists(exeDir / L"portable.marker", ec)) {
                return false;
            }
            if (std::filesystem::exists(exeDir / L"installed.marker", ec)) {
                return true;
            }

            std::wstring lowExe = lowerCopyW(exeDir.wstring());
            auto startsWithEnvDir = [&](const wchar_t* envVar, const wchar_t* suffix) {
                wchar_t buf[MAX_PATH]{};
                DWORD len = GetEnvironmentVariableW(envVar, buf, MAX_PATH);
                if (len == 0 || len >= MAX_PATH) return false;
                std::wstring prefix = lowerCopyW(std::wstring(buf) + suffix);
                return !prefix.empty() && lowExe.rfind(prefix, 0) == 0;
            };

            if (startsWithEnvDir(L"ProgramFiles", L"") ||
                startsWithEnvDir(L"ProgramFiles(x86)", L"") ||
                startsWithEnvDir(L"LOCALAPPDATA", L"\\Programs")) {
                return true;
            }

            if (!isDirWritable(exeDir)) {
                return true;
            }
            return false;
        }();
        return s_installed;
    }

    static bool isPortableMode() {
        return !isInstalledMode();
    }

    static std::wstring getDataDir() {
        if (!isInstalledMode()) {
            return getExeDir();
        }
        std::filesystem::path appDataBase;
        PWSTR knownPath = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &knownPath)) && knownPath) {
            appDataBase = std::filesystem::path(knownPath);
            CoTaskMemFree(knownPath);
        } else {
            wchar_t envBuf[MAX_PATH]{};
            if (GetEnvironmentVariableW(L"APPDATA", envBuf, MAX_PATH) > 0) {
                appDataBase = std::filesystem::path(envBuf);
            }
        }
        if (appDataBase.empty()) return getExeDir();

        std::filesystem::path dataDir = appDataBase / L"QuickPalette";
        std::error_code ec;
        std::filesystem::create_directories(dataDir, ec);
        return dataDir.wstring();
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

    static std::wstring encryptSecret(const std::wstring& plain) {
        if (plain.empty()) return L"";
        std::string utf8 = toUtf8(plain);
        DATA_BLOB in{ (DWORD)utf8.size(), reinterpret_cast<BYTE*>(utf8.data()) };
        DATA_BLOB out{};
        BOOL encOk = CryptProtectData(&in, L"QuickPaletteAiKey", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
        if (!utf8.empty()) SecureZeroMemory(utf8.data(), utf8.size());
        if (!encOk)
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

    const BangDef* findBangByTrigger(const std::wstring& trig) const {
        auto toLow = [](std::wstring s) {
            for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
            return s;
        };
        std::wstring low = toLow(trim(trig));
        if (low.empty()) return nullptr;
        for (const auto& b : bangs) {
            if (toLow(trim(b.trigger)) == low) return &b;
        }
        return nullptr;
    }

    bool hasDockAction(const std::wstring& action) const {
        std::wstring target = lowerCopyW(trim(action));
        if (target.empty()) return false;
        for (const auto& d : dock_items) {
            if (lowerCopyW(trim(d.action)) == target) return true;
        }
        return false;
    }

    bool toggleDockItem(const std::wstring& label, const std::wstring& action) {
        std::wstring target = trim(action);
        std::wstring targetLow = lowerCopyW(target);
        if (targetLow.empty()) return false;

        for (auto it = dock_items.begin(); it != dock_items.end(); ++it) {
            if (lowerCopyW(trim(it->action)) == targetLow) {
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

    static std::wstring normalizePrefix(std::wstring q) {
        q = lowerCopyW(trim(q));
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
            itemId == L"qa:ask" || itemId.rfind(L"qa:hist:", 0) == 0)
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
            { L"Files",      L"internal:files" },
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

        ai_provider = AI_PROVIDER_GROQ;
        groq_api_key.clear();
        groq_model = L"openai/gpt-oss-120b";
        groq_fetched_models.clear();
        groq_custom_models.clear();

        nvidia_api_key.clear();
        nvidia_model = L"nvidia/nemotron-3.5-super-vl-120b-a12b";
        nvidia_fetched_models.clear();
        nvidia_custom_models.clear();

        gemini_api_key.clear();
        gemini_model = L"gemini-helium";
        gemini_fetched_models.clear();
        gemini_custom_models.clear();

        ai_thinking_level = L"low";
        ai_show_thinking = false;
        ai_auto_failover = true;
        ai_text_timeout_sec = 3;
        ai_image_timeout_sec = 5;
        ai_max_failover_models = 4;
        ai_fallback_bang = L"ai";
        ai_use_texify_ocr = true;
        ai_disabled_models.clear();

        ai_input_pos = 1;
        chat_style = 0;
        chat_show_model = true;
        chat_max_height_pct = 62;
        chat_line_spacing = 1;
        chat_code_style = 0;
        chat_scrollbar_style = 0;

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
        placeholder_text = L"Search apps, files, or ? to ask AI...";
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
            {L"ai", L"Google AI",  L"https://www.google.com/search?q={q}&udm=50",              RGB(66, 133, 244)},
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
        std::filesystem::path iniPath = std::filesystem::path(getDataDir()) / L"config.ini";
        ini_path = iniPath.wstring();
        std::ifstream f(iniPath);
        if (!f.is_open()) {
            setDefaults();
            save();
            return;
        }

        setDefaults();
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
            std::wstring secLow = lowerCopyW(section);

            auto loadProviderKV = [&](int p) {
                if (key == L"api_key_enc") {
                    std::wstring dec = decryptSecret(val);
                    if (!dec.empty()) setProviderApiKey(p, dec);
                } else if (key == L"model" || key == L"active_model") {
                    if (!val.empty()) setProviderModel(p, val);
                } else if (key.rfind(L"fetched", 0) == 0 && !val.empty()) {
                    providerFetched(p).push_back(val);
                } else if (key.rfind(L"custom", 0) == 0 && !val.empty()) {
                    providerCustom(p).push_back(val);
                }
            };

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
                if (key == L"active_provider") ai_provider = clampProvider(_wtoi(val.c_str()));
                else if (key == L"thinking_level" && !val.empty()) ai_thinking_level = val;
                else if (key == L"show_thinking") ai_show_thinking = parseBool(val);
                else if (key == L"auto_failover") ai_auto_failover = parseBool(val);
                else if (key == L"text_timeout_sec") ai_text_timeout_sec = std::clamp(_wtoi(val.c_str()), 1, 15);
                else if (key == L"image_timeout_sec") ai_image_timeout_sec = std::clamp(_wtoi(val.c_str()), 2, 20);
                else if (key == L"max_failover_models") ai_max_failover_models = std::clamp(_wtoi(val.c_str()), 2, 6);
                else if (key == L"fallback_bang") ai_fallback_bang = trim(val);
                else if (key == L"use_texify_ocr") ai_use_texify_ocr = parseBool(val);
                else if (key == L"ai_input_pos") ai_input_pos = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"chat_style") chat_style = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"chat_show_model") chat_show_model = parseBool(val);
                else if (key == L"chat_max_height_pct") chat_max_height_pct = std::clamp(_wtoi(val.c_str()), 35, 80);
                else if (key == L"chat_line_spacing") chat_line_spacing = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"chat_code_style") chat_code_style = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"chat_scrollbar_style") chat_scrollbar_style = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"groq_api_key_enc") {
                    std::wstring dec = decryptSecret(val);
                    if (!dec.empty()) groq_api_key = std::move(dec);
                } else if (key == L"groq_model" && !val.empty()) groq_model = val;
            } else if (section == L"Groq") {
                loadProviderKV(AI_PROVIDER_GROQ);
                if (key == L"thinking_level" && !val.empty()) ai_thinking_level = val;
                else if (key == L"show_thinking") ai_show_thinking = parseBool(val);
                else if (key == L"auto_failover") ai_auto_failover = parseBool(val);
                else if (key == L"text_timeout_sec") ai_text_timeout_sec = std::clamp(_wtoi(val.c_str()), 1, 15);
                else if (key == L"image_timeout_sec") ai_image_timeout_sec = std::clamp(_wtoi(val.c_str()), 2, 20);
                else if (key == L"max_failover_models") ai_max_failover_models = std::clamp(_wtoi(val.c_str()), 2, 6);
                else if (key == L"fallback_bang") ai_fallback_bang = trim(val);
                else if (key == L"use_texify_ocr") ai_use_texify_ocr = parseBool(val);
                else if (key == L"ai_input_pos") ai_input_pos = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"chat_style") chat_style = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"chat_show_model") chat_show_model = parseBool(val);
                else if (key == L"chat_max_height_pct") chat_max_height_pct = std::clamp(_wtoi(val.c_str()), 35, 80);
                else if (key == L"chat_line_spacing") chat_line_spacing = std::clamp(_wtoi(val.c_str()), 0, 2);
                else if (key == L"chat_code_style") chat_code_style = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"chat_scrollbar_style") chat_scrollbar_style = std::clamp(_wtoi(val.c_str()), 0, 2);
            } else if (section == L"Nvidia" || secLow == L"aiprovider:nvidia") {
                loadProviderKV(AI_PROVIDER_NVIDIA);
            } else if (section == L"Gemini" || secLow == L"aiprovider:gemini") {
                loadProviderKV(AI_PROVIDER_GEMINI);
            } else if (secLow == L"aiprovider:groq") {
                loadProviderKV(AI_PROVIDER_GROQ);
            } else if (section == L"GroqDisabledModels") {
                if (!val.empty()) ai_disabled_models.insert(L"groq|" + lowerCopyW(val));
            } else if (section == L"AiDisabledModels" || section == L"DisabledModels") {
                std::wstring lowV = lowerCopyW(val);
                if (lowV.find(L'|') != std::wstring::npos) {
                    ai_disabled_models.insert(lowV);
                } else if (!lowV.empty()) {
                    ai_disabled_models.insert(L"groq|" + lowV);
                }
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
                    if (!lbl.empty() && !act.empty() && lowerCopyW(act) != L"internal:clipboard") {
                        dock_items.push_back({ lbl, act });
                    }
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
        if (!hasProviderKey(AI_PROVIDER_GROQ)) groq_fetched_models.clear();
        if (!hasProviderKey(AI_PROVIDER_NVIDIA)) nvidia_fetched_models.clear();
        if (!hasProviderKey(AI_PROVIDER_GEMINI)) gemini_fetched_models.clear();
    }

    void save() const {
        std::filesystem::path p(ini_path);
        if (p.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(p.parent_path(), ec);
        }
        std::ofstream f(p, std::ios::trunc);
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
        f << "active_provider=" << clampProvider(ai_provider) << "\n";
        f << "thinking_level=" << toUtf8(ai_thinking_level) << "\n";
        f << "show_thinking=" << bStr(ai_show_thinking) << "\n";
        f << "auto_failover=" << bStr(ai_auto_failover) << "\n";
        f << "text_timeout_sec=" << std::clamp(ai_text_timeout_sec, 1, 15) << "\n";
        f << "image_timeout_sec=" << std::clamp(ai_image_timeout_sec, 2, 20) << "\n";
        f << "max_failover_models=" << std::clamp(ai_max_failover_models, 2, 6) << "\n";
        f << "fallback_bang=" << toUtf8(trim(ai_fallback_bang)) << "\n";
        f << "use_texify_ocr=" << bStr(ai_use_texify_ocr) << "\n";
        f << "ai_input_pos=" << ai_input_pos << "\n";
        f << "chat_style=" << chat_style << "\n";
        f << "chat_show_model=" << bStr(chat_show_model) << "\n";
        f << "chat_max_height_pct=" << chat_max_height_pct << "\n";
        f << "chat_line_spacing=" << chat_line_spacing << "\n";
        f << "chat_code_style=" << chat_code_style << "\n";
        f << "chat_scrollbar_style=" << chat_scrollbar_style << "\n\n";

        auto writeProviderSec = [&](const char* secName, int p) {
            f << "[" << secName << "]\n";
            const auto& k = providerApiKey(p);
            if (!k.empty()) f << "api_key_enc=" << toUtf8(encryptSecret(k)) << "\n";
            f << "model=" << toUtf8(providerModel(p)) << "\n";
            if (!k.empty()) {
                const auto& fm = providerFetched(p);
                for (size_t i = 0; i < fm.size(); ++i) f << "fetched" << i << "=" << toUtf8(fm[i]) << "\n";
            }
            const auto& cm = providerCustom(p);
            for (size_t i = 0; i < cm.size(); ++i) f << "custom" << i << "=" << toUtf8(cm[i]) << "\n";
            f << "\n";
        };
        writeProviderSec("Groq",   AI_PROVIDER_GROQ);
        writeProviderSec("Nvidia", AI_PROVIDER_NVIDIA);
        writeProviderSec("Gemini", AI_PROVIDER_GEMINI);

        if (!ai_disabled_models.empty()) {
            f << "[AiDisabledModels]\n";
            int dIdx = 1;
            for (const auto& dm : ai_disabled_models)
                f << "item" << dIdx++ << "=" << toUtf8(dm) << "\n";
            f << "\n";
        }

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
            tok = lowerCopyW(trim(tok));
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

// ==================== UNIFIED MULTI-PROVIDER CAPABILITIES & REGISTRY (DEC 2026) ====================
namespace AiModels {

    struct ProviderInfo {
        int id;
        const wchar_t* display_name;
        const wchar_t* chip_label;
        const wchar_t* short_tag;
        const wchar_t* host;
        const wchar_t* base_url;
        const wchar_t* models_path;
        const wchar_t* chat_path;
        const wchar_t* key_site;
        const wchar_t* key_prefix_hint;
        COLORREF color;
    };

    inline const ProviderInfo& providerInfo(int p) {
        static const ProviderInfo kInfos[AI_PROVIDER_COUNT] = {
            {
                AI_PROVIDER_GROQ,
                L"Groq",
                L"Groq",
                L"Groq",
                L"api.groq.com",
                L"https://api.groq.com/openai/v1",
                L"/openai/v1/models",
                L"/openai/v1/chat/completions",
                L"console.groq.com",
                L"gsk_...",
                RGB(245, 80, 54)
            },
            {
                AI_PROVIDER_NVIDIA,
                L"NVIDIA NIM",
                L"NVIDIA",
                L"NV",
                L"integrate.api.nvidia.com",
                L"https://integrate.api.nvidia.com/v1",
                L"/v1/models",
                L"/v1/chat/completions",
                L"build.nvidia.com",
                L"nvapi-...",
                RGB(118, 185, 0)
            },
            {
                AI_PROVIDER_GEMINI,
                L"Google Gemini",
                L"Gemini",
                L"Gem",
                L"generativelanguage.googleapis.com",
                L"https://generativelanguage.googleapis.com/v1beta/openai",
                L"/v1beta/openai/models",
                L"/v1beta/openai/chat/completions",
                L"aistudio.google.com",
                L"AIza... or AQ....",
                RGB(96, 165, 250)
            }
        };
        return kInfos[AppConfig::clampProvider(p)];
    }

    inline std::wstring lowerCopy(std::wstring s) {
        return AppConfig::lowerCopyW(std::move(s));
    }

    inline std::string normalizeModelId(int provider, std::string id) {
        if (provider == AI_PROVIDER_GEMINI && id.rfind("models/", 0) == 0 && id.size() > 7) {
            id.erase(0, 7);
        }
        return id;
    }

    inline const std::vector<std::wstring>& defaultCatalog(int provider) {
        static const std::vector<std::wstring> kGroq = {
            L"openai/gpt-oss-120b",
            L"openai/gpt-oss-20b",
            L"qwen/qwen3.8-27b",
            L"llama-3.3-70b-versatile",
            L"llama-3.1-8b-instant"
        };
        static const std::vector<std::wstring> kNvidia = {
            L"nvidia/nemotron-3.5-super-vl-120b-a12b",
            L"nvidia/nemotron-3.5-lightning-30b-a3b",
            L"nvidia/nemotron-3-ultra-550b-a55b",
            L"deepseek-ai/deepseek-v4.1-flash"
        };
        static const std::vector<std::wstring> kGemini = {
            L"gemini-helium",
            L"gemini-3.8-flash",
            L"gemini-3.5-flash-lite",
            L"gemini-4-hydrogen",
            L"gemini-4-carbon"
        };
        if (provider == AI_PROVIDER_NVIDIA) return kNvidia;
        if (provider == AI_PROVIDER_GEMINI) return kGemini;
        return kGroq;
    }

    inline bool isExcludedNonChatModel(int provider, const std::string& lowId) {
        static const char* kCommonExcl[] = {
            "whisper", "orpheus", "guard", "safeguard", "tts", "playai",
            "embed", "rerank", "moderation", "audio", "speech", "compound",
            "transcribe", "diffusion", "flux", "imagen", "reward", "retriever",
            "parse", "ocr", "bge-", "e5-", "clip", "sdxl", "canary", "parakeet",
            "riva", "nemoretriever", "deplot", "kosmos", "paligemma-embed"
        };
        for (const char* ex : kCommonExcl) {
            if (lowId.find(ex) != std::string::npos) return true;
        }
        if (provider == AI_PROVIDER_GEMINI) {
            static const char* kGemExcl[] = {
                "veo", "lyria", "live", "robotics", "deep-research", "antigravity",
                "decision", "nano-banana", "flash-image", "pro-image", "computer-use",
                "aqa", "genie", "learnlm", "bison", "gecko"
            };
            for (const char* ex : kGemExcl) {
                if (lowId.find(ex) != std::string::npos) return true;
            }
        }
        return false;
    }

    inline bool isVisionModel(int provider, const std::wstring& model) {
        if (model.empty()) return false;
        std::wstring low = lowerCopy(model);
        if (provider == AI_PROVIDER_GEMINI) {
            return (low.find(L"gemini") != std::wstring::npos);
        }
        if (low.find(L"gpt-oss") != std::wstring::npos) return false;
        if (provider == AI_PROVIDER_GROQ) {
            return (low.find(L"qwen3.8") != std::wstring::npos ||
                    low.find(L"muse-spark") != std::wstring::npos ||
                    low.find(L"-vl") != std::wstring::npos ||
                    low.find(L"vl-") != std::wstring::npos ||
                    low.find(L"vision") != std::wstring::npos ||
                    low.find(L"multimodal") != std::wstring::npos ||
                    low.find(L"llama-4") != std::wstring::npos);
        }
        // NVIDIA NIM
        return (low.find(L"super-vl") != std::wstring::npos ||
                low.find(L"-vl") != std::wstring::npos ||
                low.find(L"vl-") != std::wstring::npos ||
                low.find(L"vision") != std::wstring::npos ||
                low.find(L"omni") != std::wstring::npos ||
                low.find(L"multimodal") != std::wstring::npos ||
                low.find(L"pixtral") != std::wstring::npos ||
                low.find(L"gemma-3") != std::wstring::npos ||
                low.find(L"kimi-k3") != std::wstring::npos ||
                low.find(L"kimi-k2.6") != std::wstring::npos);
    }

    inline size_t maxImagesForModel(int provider, const std::wstring& model) {
        if (provider == AI_PROVIDER_GROQ && lowerCopy(model).find(L"muse-spark") != std::wstring::npos) return 5;
        return 3;
    }

    inline bool isReasoningModel(int provider, const std::wstring& model) {
        if (model.empty()) return false;
        std::wstring low = lowerCopy(model);
        if (provider == AI_PROVIDER_GEMINI) {
            return (low.find(L"gemini-4") != std::wstring::npos ||
                    low.find(L"gemini-helium") != std::wstring::npos ||
                    low.find(L"gemini-3") != std::wstring::npos ||
                    low.find(L"gemini-2.5") != std::wstring::npos);
        }
        return (low.find(L"gpt-oss") != std::wstring::npos ||
                low.find(L"qwen3") != std::wstring::npos ||
                low.find(L"muse-spark") != std::wstring::npos ||
                low.find(L"nemotron-3") != std::wstring::npos ||
                low.find(L"deepseek-r1") != std::wstring::npos ||
                low.find(L"deepseek-v4") != std::wstring::npos ||
                low.find(L"qwq") != std::wstring::npos ||
                low.find(L"thinking") != std::wstring::npos ||
                low.find(L"reasoning") != std::wstring::npos);
    }

    // Exact Dec 2026 valid reasoning_effort / thinking levels per provider + model (verified against official docs)
    inline std::vector<std::wstring> validThinkingLevels(int provider, const std::wstring& model) {
        if (model.empty()) return {};
        std::wstring low = lowerCopy(model);

        if (provider == AI_PROVIDER_NVIDIA) {
            // Official NVIDIA NIM 2.0.13 docs for Nemotron 3.5 Super 120B A12B:
            //   Instant (none) -> chat_template_kwargs: {"enable_thinking": false}
            //   Active         -> reasoning_effort: "low" | "medium" | "high"
            // UI Minimal maps to "low", UI XHigh maps to "high" (never collapsed to 2 levels, never sends unsupported values).
            if (low.find(L"nemotron-3.5-super") != std::wstring::npos ||
                low.find(L"nemotron-3.5-120b") != std::wstring::npos ||
                low.find(L"nemotron-3.5-lightning") != std::wstring::npos) {
                return { L"none", L"low", L"medium", L"high" };
            }
            // NVIDIA Nemotron 3 Ultra 550B: official API reference documents none, medium, high.
            if (low.find(L"nemotron-3-ultra") != std::wstring::npos) {
                return { L"none", L"medium", L"high" };
            }
            if (low.find(L"nemotron-3") != std::wstring::npos) {
                return { L"none", L"low", L"medium", L"high" };
            }
            return {};
        }

        if (provider == AI_PROVIDER_GEMINI) {
            if (low.find(L"gemini-helium") != std::wstring::npos ||
                low.find(L"gemini-4-helium") != std::wstring::npos) {
                return { L"minimal", L"low", L"medium", L"high", L"xhigh" };
            }
            if (low.find(L"gemini-4-hydrogen") != std::wstring::npos ||
                low.find(L"gemini-4-neon") != std::wstring::npos) {
                return { L"low", L"medium", L"high", L"xhigh" }; // rejects none & minimal
            }
            if (low.find(L"gemini-4") != std::wstring::npos) {
                return { L"low", L"medium", L"high" }; // carbon rejects none, minimal & xhigh
            }
            if (low.find(L"gemini-3-pro") != std::wstring::npos ||
                low.find(L"gemini-3.0-pro") != std::wstring::npos) {
                return { L"low", L"high" }; // Gemini 3 Pro OpenAI-compat rejects medium & minimal
            }
            if (low.find(L"gemini-3") != std::wstring::npos) {
                return { L"low", L"medium", L"high" }; // Gemini 3 / 3.8 Flash OpenAI-compat rejects minimal
            }
            if (low.find(L"gemini-2.5") != std::wstring::npos) {
                return { L"none", L"low", L"medium", L"high" };
            }
            return {};
        }

        // Groq — strictly gate reasoning parameters to known reasoning models
        if (!isReasoningModel(provider, model)) return {};
        if (low.find(L"gpt-oss") != std::wstring::npos) {
            return { L"low", L"medium", L"high" };
        }
        if (low.find(L"qwen3.8") != std::wstring::npos || low.find(L"qwen3") != std::wstring::npos) {
            return { L"none", L"low", L"medium", L"high" };
        }
        if (low.find(L"muse-spark") != std::wstring::npos) {
            return { L"low", L"medium", L"high", L"xhigh" };
        }
        return { L"none", L"low", L"medium", L"high" };
    }

    inline std::wstring clampThinkingLevel(int provider, const std::wstring& model, const std::wstring& requested) {
        auto valid = validThinkingLevels(provider, model);
        if (valid.empty()) return L"off";
        std::wstring req = lowerCopy(AppConfig::trim(requested));
        if (req.empty()) req = L"low";

        auto has = [&](const wchar_t* lvl) -> bool {
            for (const auto& v : valid) if (v == lvl) return true;
            return false;
        };

        if (has(req.c_str())) return req;

        // Instant ("none"): prefer none -> minimal -> low -> first
        if (req == L"none" || req == L"off") {
            if (has(L"none")) return L"none";
            if (has(L"minimal")) return L"minimal";
            if (has(L"low")) return L"low";
            return valid.front();
        }
        // Minimal: map to nearest ACTIVE reasoning level (never collapse active Minimal to "none"!)
        if (req == L"minimal") {
            if (has(L"low")) return L"low";
            if (has(L"medium")) return L"medium";
            return valid.front();
        }
        // Low: map to nearest ACTIVE reasoning level (e.g. medium on Nemotron 3 Ultra — never disable to "none"!)
        if (req == L"low") {
            if (has(L"minimal")) return L"minimal";
            if (has(L"medium")) return L"medium";
            if (has(L"high")) return L"high";
            return valid.front();
        }
        // Medium: prefer medium -> low -> high
        if (req == L"medium") {
            if (has(L"low")) return L"low";
            if (has(L"high")) return L"high";
            return valid.back();
        }
        // High / XHigh / Max: highest supported active level
        if (req == L"xhigh" || req == L"max" || req == L"high") {
            if (req == L"high" && has(L"high")) return L"high";
            return valid.back();
        }
        return valid.front();
    }

    inline std::wstring shortThinkingTag(const std::wstring& lvl) {
        std::wstring l = lowerCopy(lvl);
        if (l == L"none") return L"off";
        if (l == L"minimal") return L"min";
        if (l == L"low") return L"low";
        if (l == L"medium") return L"med";
        if (l == L"high") return L"high";
        if (l == L"xhigh") return L"xhigh";
        return L"";
    }

    inline std::wstring friendlyThinkingLabel(const std::wstring& lvl) {
        std::wstring l = lowerCopy(lvl);
        if (l == L"none") return L"Off (Instant)";
        if (l == L"minimal") return L"Minimal (Fast)";
        if (l == L"low") return L"Low";
        if (l == L"medium") return L"Medium";
        if (l == L"high") return L"High";
        if (l == L"xhigh") return L"XHigh";
        return L"Auto";
    }

    inline std::wstring shortModelName(const std::wstring& model) {
        if (model.empty()) return L"AI";
        size_t slash = model.find(L'/');
        std::wstring base = (slash != std::wstring::npos && slash + 1 < model.size()) ? model.substr(slash + 1) : model;
        if (base.size() > 26) {
            size_t instPos = base.rfind(L"-instruct");
            if (instPos != std::wstring::npos && instPos + 9 == base.size()) {
                base = base.substr(0, instPos);
            }
        }
        return base;
    }

    inline std::wstring formatModelPillLabel(int provider, const std::wstring& model, const std::wstring& requestedLevel) {
        if (model.empty()) return L"Add API Key";
        std::wstring name = shortModelName(model);
        if (name.size() > 24) name = name.substr(0, 22) + L"..";
        std::wstring eff = clampThinkingLevel(provider, model, requestedLevel);
        return (eff == L"off") ? name : (name + L" \u00B7 " + shortThinkingTag(eff));
    }

    struct ModelEntry {
        int provider = 0;
        std::wstring model;
    };

    class Registry {
        std::mutex mtx_;
        std::array<std::vector<std::wstring>, AI_PROVIDER_COUNT> models_;
        std::array<bool, AI_PROVIDER_COUNT> loaded_{ false, false, false };

        static std::vector<std::wstring> dedup(const std::vector<std::wstring>& list) {
            std::vector<std::wstring> out;
            for (const auto& raw : list) {
                std::wstring m = AppConfig::trim(raw);
                if (m.empty()) continue;
                std::wstring lm = lowerCopy(m);
                bool dup = false;
                for (const auto& e : out) if (lowerCopy(e) == lm) { dup = true; break; }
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
            for (int p = 0; p < AI_PROVIDER_COUNT; ++p) {
                if (!cfg.hasProviderKey(p)) {
                    models_[p].clear();
                    loaded_[p] = false;
                } else if (!cfg.providerFetched(p).empty() && models_[p].empty()) {
                    models_[p] = dedup(cfg.providerFetched(p));
                    loaded_[p] = !models_[p].empty();
                }
            }
        }

        void syncToConfig(AppConfig& cfg) {
            std::lock_guard<std::mutex> lock(mtx_);
            for (int p = 0; p < AI_PROVIDER_COUNT; ++p) {
                if (!cfg.hasProviderKey(p)) {
                    cfg.providerFetched(p).clear();
                } else if (!models_[p].empty()) {
                    cfg.providerFetched(p) = models_[p];
                }
            }
        }

        void setModels(int p, const std::vector<std::wstring>& list) {
            int cp = AppConfig::clampProvider(p);
            auto clean = dedup(list);
            std::lock_guard<std::mutex> lock(mtx_);
            models_[cp] = std::move(clean);
            loaded_[cp] = !models_[cp].empty();
        }

        void clearProvider(int p) {
            int cp = AppConfig::clampProvider(p);
            std::lock_guard<std::mutex> lock(mtx_);
            models_[cp].clear();
            loaded_[cp] = false;
        }

        bool isLoaded(int p) {
            int cp = AppConfig::clampProvider(p);
            std::lock_guard<std::mutex> lock(mtx_);
            return loaded_[cp];
        }

        std::vector<std::wstring> getModels(int p) {
            int cp = AppConfig::clampProvider(p);
            std::lock_guard<std::mutex> lock(mtx_);
            return models_[cp];
        }
    };

    inline std::vector<std::wstring> getAllCatalogModels(int provider, const AppConfig& cfg) {
        int p = AppConfig::clampProvider(provider);
        std::vector<std::wstring> out;
        auto pushUnique = [&](const std::wstring& raw) {
            std::wstring m = AppConfig::trim(raw);
            if (m.empty()) return;
            std::wstring lm = lowerCopy(m);
            for (const auto& ex : out) if (lowerCopy(ex) == lm) return;
            out.push_back(std::move(m));
        };

        auto live = Registry::instance().getModels(p);
        const auto& fetched = !live.empty() ? live : cfg.providerFetched(p);

        for (const auto& d : defaultCatalog(p)) {
            if (fetched.empty()) {
                pushUnique(d);
            } else {
                for (const auto& f : fetched) {
                    if (lowerCopy(f) == lowerCopy(d)) { pushUnique(f); break; }
                }
            }
        }
        for (const auto& m : cfg.providerCustom(p)) pushUnique(m);
        for (const auto& m : fetched) pushUnique(m);
        return out;
    }

    inline std::vector<std::wstring> getEnabledModels(int provider, const AppConfig& cfg) {
        int p = AppConfig::clampProvider(provider);
        auto all = getAllCatalogModels(p, cfg);
        std::vector<std::wstring> out;
        for (const auto& m : all) {
            if (!cfg.isModelDisabled(p, m)) out.push_back(m);
        }
        return out;
    }

    inline std::vector<ModelEntry> getAllEnabledMixedModels(const AppConfig& cfg) {
        std::vector<ModelEntry> out;
        for (int p = 0; p < AI_PROVIDER_COUNT; ++p) {
            if (!cfg.hasProviderKey(p)) continue;
            auto list = getEnabledModels(p, cfg);
            for (const auto& m : list) {
                out.push_back({ p, m });
            }
        }
        return out;
    }

    inline std::vector<ModelEntry> getAllEnabledVisionModels(const AppConfig& cfg) {
        std::vector<ModelEntry> out;
        for (int p = 0; p < AI_PROVIDER_COUNT; ++p) {
            if (!cfg.hasProviderKey(p)) continue;
            for (const auto& m : getEnabledModels(p, cfg)) {
                if (isVisionModel(p, m)) out.push_back({ p, m });
            }
        }
        return out;
    }

    inline void ensureActiveSelectionValid(AppConfig& cfg) {
        cfg.ai_provider = AppConfig::clampProvider(cfg.ai_provider);
        if (!cfg.hasProviderKey(cfg.ai_provider)) {
            for (int p = 0; p < AI_PROVIDER_COUNT; ++p) {
                if (cfg.hasProviderKey(p) && !getEnabledModels(p, cfg).empty()) {
                    cfg.ai_provider = p;
                    break;
                }
            }
        }
        for (int p = 0; p < AI_PROVIDER_COUNT; ++p) {
            auto enabled = getEnabledModels(p, cfg);
            if (enabled.empty()) continue;
            std::wstring curLow = lowerCopy(AppConfig::trim(cfg.providerModel(p)));
            bool ok = false;
            for (const auto& m : enabled) {
                if (lowerCopy(m) == curLow) { cfg.setProviderModel(p, m); ok = true; break; }
            }
            if (!ok) cfg.setProviderModel(p, enabled.front());
        }
    }

} // namespace AiModels
