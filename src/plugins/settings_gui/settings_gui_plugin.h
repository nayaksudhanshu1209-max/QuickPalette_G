#pragma once
#include <windows.h>
#include <shellapi.h>
#include <sstream>
#include <algorithm>
#include "../../core/plugin_api.h"
#include "../../core/config.h"

class SettingsGuiPlugin : public IPlugin {
    AppContext* ctx_ = nullptr;
    HWND dlg_ = nullptr;

    enum {
        IDC_HOTKEY = 201,
        IDC_STARTUP = 202,
        IDC_ANIM = 203,
        IDC_FOLDERS = 204,
        IDC_BANGS = 205,
        IDC_CMDS = 206,
        IDC_SAVE = 207,
        IDC_OPEN_INI = 208,
        IDC_UNHIDE = 209,
        // Appearance controls
        IDC_WIDTH = 210,
        IDC_HDR_H = 211,
        IDC_ROW_H = 212,
        IDC_RADIUS = 213,
        IDC_OPACITY = 214,
        IDC_BLUR = 215,
        IDC_FONTSIZE = 216,
        IDC_YPOS = 217,
        IDC_MAXRES = 218,
        IDC_BGCOLOR = 219,
        IDC_ACCENT = 220
    };

public:
    std::wstring name() const override { return L"Settings GUI"; }
    void init(AppContext& ctx) override { ctx_ = &ctx; }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (active_chip.has_value() || text.empty()) return;
        int sc = fuzzyScore(toLower(text), L"QuickPalette Settings");
        if (sc > 0) {
            SearchResult r;
            r.id = L"internal:settings_gui";
            r.title = L"QuickPalette Settings";
            r.subtitle = L"Edit appearance, size, corners, hotkey, bangs & config.ini";
            r.category = L"Commands";
            r.badge = L"CFG";
            r.score = sc + 250;
            r.accent = RGB(99, 179, 237);
            r.on_execute = [this]() { openWindow(); };
            out.push_back(std::move(r));
        }
    }

private:
    static std::wstring getEditText(HWND h) {
        int len = GetWindowTextLengthW(h);
        std::wstring s(len, L'\0');
        GetWindowTextW(h, s.data(), len + 1);
        return s;
    }

    void openWindow() {
        if (dlg_ && IsWindow(dlg_)) {
            SetForegroundWindow(dlg_);
            return;
        }
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"QuickPaletteSettingsClass";
        RegisterClassExW(&wc);

        dlg_ = CreateWindowExW(0, wc.lpszClassName, L"QuickPalette Settings (config.ini)",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
            CW_USEDEFAULT, CW_USEDEFAULT, 760, 560,
            nullptr, nullptr, wc.hInstance, this);
        ShowWindow(dlg_, SW_SHOW);
        UpdateWindow(dlg_);
    }

    void populateControls(HWND h) {
        HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        auto makeCtrl = [&](const wchar_t* cls, const wchar_t* txt, DWORD style, int x, int y, int w, int ht, int id) {
            HWND c = CreateWindowExW(0, cls, txt, WS_CHILD | WS_VISIBLE | style, x, y, w, ht, h, (HMENU)(INT_PTR)id, nullptr, nullptr);
            SendMessageW(c, WM_SETFONT, (WPARAM)font, TRUE);
            return c;
        };

        auto* cfg = ctx_->config;

        // === LEFT COLUMN: General, Folders, Bangs, Commands ===
        makeCtrl(L"STATIC", L"Global Hotkey (e.g. Ctrl+Space, Alt+Space):", 0, 16, 14, 240, 18, 0);
        makeCtrl(L"EDIT", cfg->hotkey.c_str(), WS_BORDER | ES_AUTOHSCROLL, 16, 34, 200, 24, IDC_HOTKEY);

        HWND chkStart = makeCtrl(L"BUTTON", L"Run at Windows Startup", BS_AUTOCHECKBOX, 232, 34, 200, 22, IDC_STARTUP);
        SendMessageW(chkStart, BM_SETCHECK, cfg->run_at_startup ? BST_CHECKED : BST_UNCHECKED, 0);

        HWND chkAnim = makeCtrl(L"BUTTON", L"Smooth UI Animations", BS_AUTOCHECKBOX, 232, 58, 200, 22, IDC_ANIM);
        SendMessageW(chkAnim, BM_SETCHECK, cfg->animations ? BST_CHECKED : BST_UNCHECKED, 0);

        std::wstring foldersTxt;
        for (const auto& f : cfg->search_folders) foldersTxt += f + L"\r\n";
        makeCtrl(L"STATIC", L"Scoped File Search Folders (one path per line):", 0, 16, 86, 430, 18, 0);
        makeCtrl(L"EDIT", foldersTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, 16, 106, 430, 80, IDC_FOLDERS);

        std::wstring bangsTxt;
        for (const auto& b : cfg->bangs) bangsTxt += b.trigger + L"=" + b.label + L"|" + b.url_template + L"\r\n";
        makeCtrl(L"STATIC", L"Search-Trigger Chips / Bangs (trigger=Label|URL with {q}):", 0, 16, 198, 430, 18, 0);
        makeCtrl(L"EDIT", bangsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, 16, 218, 430, 100, IDC_BANGS);

        std::wstring cmdsTxt;
        for (const auto& c : cfg->custom_commands) cmdsTxt += c.name + L"=" + c.command + L"\r\n";
        makeCtrl(L"STATIC", L"User-Defined Commands (Name=Command):", 0, 16, 330, 430, 18, 0);
        makeCtrl(L"EDIT", cmdsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, 16, 350, 430, 90, IDC_CMDS);

        // === RIGHT COLUMN: Look & Feel (Appearance) ===
        int rx = 470;
        makeCtrl(L"STATIC", L"--- LOOK & FEEL ---", 0, rx, 14, 240, 18, 0);

        auto addNumRow = [&](const wchar_t* lbl, int val, int y, int id) {
            makeCtrl(L"STATIC", lbl, 0, rx, y + 3, 175, 18, 0);
            makeCtrl(L"EDIT", std::to_wstring(val).c_str(), WS_BORDER | ES_NUMBER, rx + 180, y, 75, 22, id);
        };

        addNumRow(L"Palette Width (450-1000):",   cfg->win_width,        42,  IDC_WIDTH);
        addNumRow(L"Search Bar Height (44-80):",  cfg->header_height,    72,  IDC_HDR_H);
        addNumRow(L"Result Row Height (36-64):",  cfg->row_height,       102, IDC_ROW_H);
        addNumRow(L"Corner Radius (0-24):",       cfg->corner_radius,    132, IDC_RADIUS);
        addNumRow(L"Opacity (140-255):",          cfg->opacity,          162, IDC_OPACITY);
        addNumRow(L"Font Size (12-22):",          cfg->font_size,        192, IDC_FONTSIZE);
        addNumRow(L"Vertical Pos % (5-45):",      cfg->y_offset_percent, 222, IDC_YPOS);
        addNumRow(L"Max Results (3-15):",         cfg->max_results,      252, IDC_MAXRES);

        HWND chkBlur = makeCtrl(L"BUTTON", L"Enable Glass Blur Effect", BS_AUTOCHECKBOX, rx, 286, 240, 22, IDC_BLUR);
        SendMessageW(chkBlur, BM_SETCHECK, cfg->glass_blur ? BST_CHECKED : BST_UNCHECKED, 0);

        makeCtrl(L"STATIC", L"Background Color (#RRGGBB):", 0, rx, 322, 175, 18, 0);
        makeCtrl(L"EDIT", AppConfig::colorToHex(cfg->bg_color).c_str(), WS_BORDER, rx + 180, 319, 75, 22, IDC_BGCOLOR);

        makeCtrl(L"STATIC", L"Accent Color (#RRGGBB):", 0, rx, 352, 175, 18, 0);
        makeCtrl(L"EDIT", AppConfig::colorToHex(cfg->accent_color).c_str(), WS_BORDER, rx + 180, 349, 75, 22, IDC_ACCENT);

        // === BOTTOM ACTION BUTTONS ===
        makeCtrl(L"BUTTON", L"Save & Apply", BS_DEFPUSHBUTTON, 16, 462, 160, 34, IDC_SAVE);
        makeCtrl(L"BUTTON", L"Open config.ini", 0, 188, 462, 130, 34, IDC_OPEN_INI);
        makeCtrl(L"BUTTON", L"Unhide All Items", 0, 330, 462, 130, 34, IDC_UNHIDE);
    }

    void saveFromControls(HWND h) {
        auto* cfg = ctx_->config;
        cfg->hotkey = AppConfig::trim(getEditText(GetDlgItem(h, IDC_HOTKEY)));
        cfg->run_at_startup = (SendMessageW(GetDlgItem(h, IDC_STARTUP), BM_GETCHECK, 0, 0) == BST_CHECKED);
        cfg->animations = (SendMessageW(GetDlgItem(h, IDC_ANIM), BM_GETCHECK, 0, 0) == BST_CHECKED);

        // Appearance values
        cfg->win_width = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_WIDTH)).c_str()), 450, 1000);
        cfg->header_height = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_HDR_H)).c_str()), 44, 80);
        cfg->row_height = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_ROW_H)).c_str()), 36, 64);
        cfg->corner_radius = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_RADIUS)).c_str()), 0, 24);
        cfg->opacity = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_OPACITY)).c_str()), 140, 255);
        cfg->font_size = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_FONTSIZE)).c_str()), 12, 22);
        cfg->y_offset_percent = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_YPOS)).c_str()), 5, 45);
        cfg->max_results = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_MAXRES)).c_str()), 3, 15);
        cfg->glass_blur = (SendMessageW(GetDlgItem(h, IDC_BLUR), BM_GETCHECK, 0, 0) == BST_CHECKED);
        cfg->bg_color = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_BGCOLOR)), cfg->bg_color);
        cfg->accent_color = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_ACCENT)), cfg->accent_color);

        // Folders
        cfg->search_folders.clear();
        std::wstringstream fs(getEditText(GetDlgItem(h, IDC_FOLDERS)));
        std::wstring line;
        while (std::getline(fs, line)) {
            line = AppConfig::trim(line);
            if (!line.empty()) cfg->search_folders.push_back(line);
        }

        // Bangs
        cfg->bangs.clear();
        std::wstringstream bs(getEditText(GetDlgItem(h, IDC_BANGS)));
        while (std::getline(bs, line)) {
            line = AppConfig::trim(line);
            size_t eq = line.find(L'=');
            size_t pipe = line.find(L'|');
            if (eq != std::wstring::npos && pipe != std::wstring::npos && pipe > eq) {
                cfg->bangs.push_back({
                    AppConfig::trim(line.substr(0, eq)),
                    AppConfig::trim(line.substr(eq + 1, pipe - eq - 1)),
                    AppConfig::trim(line.substr(pipe + 1)),
                    RGB(59, 130, 246)
                });
            }
        }

        // Commands
        cfg->custom_commands.clear();
        std::wstringstream cs(getEditText(GetDlgItem(h, IDC_CMDS)));
        while (std::getline(cs, line)) {
            line = AppConfig::trim(line);
            size_t eq = line.find(L'=');
            if (eq != std::wstring::npos) {
                cfg->custom_commands.push_back({
                    AppConfig::trim(line.substr(0, eq)),
                    AppConfig::trim(line.substr(eq + 1))
                });
            }
        }

        cfg->save();
        if (ctx_->reload_config) ctx_->reload_config();
        PostMessageW(ctx_->main_hwnd, WM_APP + 2, 0, 0);
        MessageBoxW(h, L"Saved to config.ini and applied immediately!", L"QuickPalette", MB_OK | MB_ICONINFORMATION);
    }

    static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        SettingsGuiPlugin* self = nullptr;
        if (msg == WM_NCCREATE) {
            self = reinterpret_cast<SettingsGuiPlugin*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<SettingsGuiPlugin*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        }
        if (!self) return DefWindowProcW(h, msg, wp, lp);

        switch (msg) {
        case WM_CREATE:
            self->populateControls(h);
            return 0;
        case WM_COMMAND:
            if (LOWORD(wp) == IDC_SAVE) self->saveFromControls(h);
            else if (LOWORD(wp) == IDC_OPEN_INI)
                ShellExecuteW(nullptr, L"open", L"notepad.exe", self->ctx_->config->ini_path.c_str(), nullptr, SW_SHOWNORMAL);
            else if (LOWORD(wp) == IDC_UNHIDE) {
                self->ctx_->config->hidden_ids.clear();
                self->ctx_->config->save();
                MessageBoxW(h, L"All hidden items restored.", L"QuickPalette", MB_OK);
            }
            return 0;
        case WM_DESTROY:
            self->dlg_ = nullptr;
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
};
