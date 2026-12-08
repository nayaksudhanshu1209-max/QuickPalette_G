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

struct FrecencyEntry {
    int count = 0;
    long long last_used = 0; // Unix epoch seconds
};

struct AppConfig {
    std::wstring ini_path;

    // [General]
    std::wstring hotkey = L"Ctrl+Space";
    bool run_at_startup = false;
    bool animations = true;
    int max_results = 8;

    // [AI]
    std::wstring gemini_api_key; // Decrypted in memory only
    std::wstring gemini_model = L"gemini-3.5-flash-lite";

    // [Appearance]
    int win_width = 680;
    int header_height = 58;
    int row_height = 46;
    int corner_radius = 12;
    int opacity = 240;
    bool glass_blur = true;
    int font_size = 16;
    int y_offset_percent = 20;
    int launcher_style = 0; // 0: Zen Flow, 1: Hybrid Quick-Dock + Flow
    int chat_style = 0;     // 0: Right-Aligned User Pills, 1: Editorial Hairline
    COLORREF bg_color = RGB(22, 22, 28);
    COLORREF accent_color = RGB(99, 179, 237);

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

    void setDefaults() {
        hotkey = L"Ctrl+Space";
        run_at_startup = false;
        animations = true;
        max_results = 8;
        gemini_model = L"gemini-3.5-flash-lite";

        win_width = 680;
        header_height = 58;
        row_height = 46;
        corner_radius = 12;
        opacity = 240;
        glass_blur = true;
        font_size = 16;
        y_offset_percent = 20;
        launcher_style = 0;
        chat_style = 0;
        bg_color = RGB(22, 22, 28);
        accent_color = RGB(99, 179, 237);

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

        gemini_api_key.clear();
        gemini_model = L"gemini-3.5-flash-lite";
        launcher_style = 0;
        chat_style = 0;
        search_folders.clear();
        bangs.clear();
        custom_commands.clear();
        hidden_ids.clear();
        url_habits.clear();
        frecency.clear();

        std::string line_utf8;
        std::wstring section;
        while (std::getline(f, line_utf8)) {
            std::wstring line = trim(fromUtf8(line_utf8));
            if (line.empty() || line[0] == L';' || line[0] == L'#') continue;
            if (line.front() == L'[' && line.back() == L']') {
                section = line.substr(1, line.size() - 2);
                continue;
            }
            size_t eq = line.find(L'=');
            if (eq == std::wstring::npos) continue;
            std::wstring key = trim(line.substr(0, eq));
            std::wstring val = trim(line.substr(eq + 1));

            if (section == L"General") {
                if (key == L"hotkey") hotkey = val;
                else if (key == L"run_at_startup") run_at_startup = (val == L"1" || val == L"true");
                else if (key == L"animations") animations = (val == L"1" || val == L"true");
                else if (key == L"max_results") max_results = std::clamp(_wtoi(val.c_str()), 3, 15);
            } else if (section == L"AI") {
                if (key == L"api_key_enc") gemini_api_key = decryptSecret(val);
                else if (key == L"model" && !val.empty()) gemini_model = val;
            } else if (section == L"Appearance") {
                if (key == L"width") win_width = std::clamp(_wtoi(val.c_str()), 450, 1000);
                else if (key == L"header_height") header_height = std::clamp(_wtoi(val.c_str()), 44, 80);
                else if (key == L"row_height") row_height = std::clamp(_wtoi(val.c_str()), 36, 64);
                else if (key == L"corner_radius") corner_radius = std::clamp(_wtoi(val.c_str()), 0, 24);
                else if (key == L"opacity") opacity = std::clamp(_wtoi(val.c_str()), 140, 255);
                else if (key == L"glass_blur") glass_blur = (val == L"1" || val == L"true");
                else if (key == L"font_size") font_size = std::clamp(_wtoi(val.c_str()), 12, 22);
                else if (key == L"y_offset_percent") y_offset_percent = std::clamp(_wtoi(val.c_str()), 5, 45);
                else if (key == L"launcher_style") launcher_style = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"chat_style") chat_style = std::clamp(_wtoi(val.c_str()), 0, 1);
                else if (key == L"bg_color") bg_color = parseHexColor(val, bg_color);
                else if (key == L"accent_color") accent_color = parseHexColor(val, accent_color);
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
    }

    void save() const {
        std::ofstream f(ini_path, std::ios::trunc);
        if (!f.is_open()) return;

        f << "[General]\n";
        f << "hotkey=" << toUtf8(hotkey) << "\n";
        f << "run_at_startup=" << (run_at_startup ? "true" : "false") << "\n";
        f << "animations=" << (animations ? "true" : "false") << "\n";
        f << "max_results=" << max_results << "\n\n";

        f << "[AI]\n";
        f << "model=" << toUtf8(gemini_model) << "\n";
        if (!gemini_api_key.empty())
            f << "api_key_enc=" << toUtf8(encryptSecret(gemini_api_key)) << "\n";
        f << "\n";

        f << "[Appearance]\n";
        f << "width=" << win_width << "\n";
        f << "header_height=" << header_height << "\n";
        f << "row_height=" << row_height << "\n";
        f << "corner_radius=" << corner_radius << "\n";
        f << "opacity=" << opacity << "\n";
        f << "glass_blur=" << (glass_blur ? "true" : "false") << "\n";
        f << "font_size=" << font_size << "\n";
        f << "y_offset_percent=" << y_offset_percent << "\n";
        f << "launcher_style=" << launcher_style << "\n";
        f << "chat_style=" << chat_style << "\n";
        f << "bg_color=" << toUtf8(colorToHex(bg_color)) << "\n";
        f << "accent_color=" << toUtf8(colorToHex(accent_color)) << "\n\n";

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
