#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shellapi.h>
#include <gdiplus.h>
#include <sstream>
#include <vector>
#include <algorithm>
#include "../../core/plugin_api.h"
#include "../../core/config.h"

class SettingsGuiPlugin : public IPlugin {
    AppContext* ctx_ = nullptr;
    HWND dlg_ = nullptr;

    HFONT font_ui_ = nullptr;
    HFONT font_bold_ = nullptr;
    HFONT font_mono_ = nullptr;
    HBRUSH br_bg_ = nullptr;
    HBRUSH br_surface_ = nullptr;
    HBRUSH br_input_ = nullptr;

    int active_tab_ = 0; // 0: General, 1: Appearance, 2: Folders, 3: Bangs, 4: Commands
    std::wstring status_msg_;

    static constexpr int WIN_W = 780;
    static constexpr int WIN_H = 560;
    static constexpr int SIDEBAR_W = 175;
    static constexpr int FOOTER_H = 58;

    enum {
        // General
        IDC_HOTKEY = 301,
        IDC_STARTUP,
        IDC_ANIM,
        IDC_MAXRES,
        IDC_UNHIDE,
        // Appearance
        IDC_WIDTH,
        IDC_HDR_H,
        IDC_ROW_H,
        IDC_RADIUS,
        IDC_OPACITY,
        IDC_FONTSIZE,
        IDC_YPOS,
        IDC_BLUR,
        IDC_BGCOLOR,
        IDC_ACCENT,
        IDC_PRESET_GLASS,
        IDC_PRESET_OLED,
        IDC_PRESET_NORD,
        IDC_PRESET_COMPACT,
        // Folders
        IDC_FOLDERS,
        IDC_ADD_FOLDER,
        // Bangs
        IDC_BANGS,
        // Commands
        IDC_CMDS,
        // Footer
        IDC_SAVE,
        IDC_OPEN_INI,
        IDC_RESET
    };

    struct TabControl {
        int tab;
        HWND hwnd;
    };
    std::vector<TabControl> tab_controls_;
    RECT nav_rects_[5]{};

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
            r.subtitle = L"Customize theme, size, folders, bangs & config.ini";
            r.category = L"Commands";
            r.badge = L"CFG";
            r.score = sc + 250;
            r.accent = ctx_->config->accent_color;
            r.on_execute = [this]() { openWindow(); };
            out.push_back(std::move(r));
        }
    }

private:
    static std::wstring getEditText(HWND h) {
        if (!h) return L"";
        int len = GetWindowTextLengthW(h);
        std::wstring s(len, L'\0');
        GetWindowTextW(h, s.data(), len + 1);
        return s;
    }

    static COLORREF shadeColor(COLORREF c, int delta) {
        int r = std::clamp((int)GetRValue(c) + delta, 0, 255);
        int g = std::clamp((int)GetGValue(c) + delta, 0, 255);
        int b = std::clamp((int)GetBValue(c) + delta, 0, 255);
        return RGB(r, g, b);
    }

    static void addRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
        if (r <= 0.5f) {
            path.AddRectangle(Gdiplus::RectF(x, y, w, h));
            return;
        }
        float d = r * 2.0f;
        path.AddArc(x, y, d, d, 180, 90);
        path.AddArc(x + w - d, y, d, d, 270, 90);
        path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
        path.AddArc(x, y + h - d, d, d, 90, 90);
        path.CloseFigure();
    }

    void initThemeResources() {
        cleanupThemeResources();
        COLORREF bg = ctx_->config->bg_color;
        br_bg_ = CreateSolidBrush(bg);
        br_surface_ = CreateSolidBrush(shadeColor(bg, 10));
        br_input_ = CreateSolidBrush(shadeColor(bg, 18));

        font_ui_ = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        font_bold_ = CreateFontW(-14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        font_mono_ = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            FIXED_PITCH | FF_MODERN, L"Consolas");
    }

    void cleanupThemeResources() {
        if (font_ui_) { DeleteObject(font_ui_); font_ui_ = nullptr; }
        if (font_bold_) { DeleteObject(font_bold_); font_bold_ = nullptr; }
        if (font_mono_) { DeleteObject(font_mono_); font_mono_ = nullptr; }
        if (br_bg_) { DeleteObject(br_bg_); br_bg_ = nullptr; }
        if (br_surface_) { DeleteObject(br_surface_); br_surface_ = nullptr; }
        if (br_input_) { DeleteObject(br_input_); br_input_ = nullptr; }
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
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"QuickPaletteModernSettingsClass";
        RegisterClassExW(&wc);

        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int x = (sx - WIN_W) / 2;
        int y = (sy - WIN_H) / 2;

        dlg_ = CreateWindowExW(0, wc.lpszClassName, L"QuickPalette Settings",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
            x, y, WIN_W, WIN_H,
            nullptr, nullptr, wc.hInstance, this);

        BOOL dark = TRUE;
        DwmSetWindowAttribute(dlg_, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
        int corner = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(dlg_, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));

        ShowWindow(dlg_, SW_SHOW);
        UpdateWindow(dlg_);
    }

    void switchTab(int tab) {
        active_tab_ = std::clamp(tab, 0, 4);
        for (const auto& tc : tab_controls_) {
            ShowWindow(tc.hwnd, (tc.tab == active_tab_) ? SW_SHOW : SW_HIDE);
        }
        InvalidateRect(dlg_, nullptr, TRUE);
    }

    void populateControls(HWND h) {
        tab_controls_.clear();
        initThemeResources();

        auto addCtrl = [&](int tab, const wchar_t* cls, const wchar_t* txt, DWORD style,
                           int x, int y, int w, int ht, int id, bool mono = false) {
            HWND c = CreateWindowExW(0, cls, txt, WS_CHILD | style,
                x, y, w, ht, h, (HMENU)(INT_PTR)id, nullptr, nullptr);
            SendMessageW(c, WM_SETFONT, (WPARAM)(mono ? font_mono_ : font_ui_), TRUE);
            if (tab >= 0) tab_controls_.push_back({ tab, c });
            else ShowWindow(c, SW_SHOW);
            return c;
        };

        auto* cfg = ctx_->config;
        int cx = SIDEBAR_W + 26;
        int cw = WIN_W - SIDEBAR_W - 64;

        // ==================== TAB 0: GENERAL ====================
        addCtrl(0, L"STATIC", L"Global Hotkey (e.g. Ctrl+Space, Alt+Space, Win+Q):", 0, cx, 70, 360, 20, 0);
        addCtrl(0, L"EDIT", cfg->hotkey.c_str(), WS_BORDER | ES_AUTOHSCROLL, cx, 94, 240, 28, IDC_HOTKEY);

        addCtrl(0, L"STATIC", L"Max Visible Results (3 - 15):", 0, cx, 142, 220, 20, 0);
        addCtrl(0, L"EDIT", std::to_wstring(cfg->max_results).c_str(), WS_BORDER | ES_NUMBER, cx + 225, 138, 70, 26, IDC_MAXRES);

        HWND chkStart = addCtrl(0, L"BUTTON", L"Run silently at Windows Startup (no boot lag)", BS_AUTOCHECKBOX, cx, 186, 380, 24, IDC_STARTUP);
        SendMessageW(chkStart, BM_SETCHECK, cfg->run_at_startup ? BST_CHECKED : BST_UNCHECKED, 0);

        HWND chkAnim = addCtrl(0, L"BUTTON", L"Enable smooth fade & height animations", BS_AUTOCHECKBOX, cx, 220, 380, 24, IDC_ANIM);
        SendMessageW(chkAnim, BM_SETCHECK, cfg->animations ? BST_CHECKED : BST_UNCHECKED, 0);

        addCtrl(0, L"STATIC", L"Hidden Items Management:", 0, cx, 272, 240, 20, 0);
        addCtrl(0, L"BUTTON", L"Unhide All Hidden Items", BS_OWNERDRAW, cx, 298, 200, 34, IDC_UNHIDE);

        // ==================== TAB 1: APPEARANCE ====================
        addCtrl(1, L"STATIC", L"Quick Theme Presets:", 0, cx, 66, 200, 20, 0);
        addCtrl(1, L"BUTTON", L"Midnight Glass", BS_OWNERDRAW, cx, 90, 125, 30, IDC_PRESET_GLASS);
        addCtrl(1, L"BUTTON", L"OLED Black",     BS_OWNERDRAW, cx + 135, 90, 115, 30, IDC_PRESET_OLED);
        addCtrl(1, L"BUTTON", L"Nord Dark",      BS_OWNERDRAW, cx + 260, 90, 115, 30, IDC_PRESET_NORD);
        addCtrl(1, L"BUTTON", L"Compact Mode",   BS_OWNERDRAW, cx + 385, 90, 125, 30, IDC_PRESET_COMPACT);

        auto addNum = [&](const wchar_t* lbl, int val, int col, int row, int id) {
            int x = cx + col * 270;
            int y = 142 + row * 38;
            addCtrl(1, L"STATIC", lbl, 0, x, y + 4, 175, 20, 0);
            addCtrl(1, L"EDIT", std::to_wstring(val).c_str(), WS_BORDER | ES_NUMBER, x + 180, y, 72, 26, id);
        };

        addNum(L"Width (450-1000):",        cfg->win_width,        0, 0, IDC_WIDTH);
        addNum(L"Header Height (44-80):",   cfg->header_height,    0, 1, IDC_HDR_H);
        addNum(L"Row Height (36-64):",      cfg->row_height,       0, 2, IDC_ROW_H);
        addNum(L"Corner Radius (0-24):",    cfg->corner_radius,    0, 3, IDC_RADIUS);

        addNum(L"Opacity (140-255):",       cfg->opacity,          1, 0, IDC_OPACITY);
        addNum(L"Font Size (12-22):",       cfg->font_size,        1, 1, IDC_FONTSIZE);
        addNum(L"Top Offset % (5-45):",     cfg->y_offset_percent, 1, 2, IDC_YPOS);

        HWND chkBlur = addCtrl(1, L"BUTTON", L"Enable Glass Blur Effect", BS_AUTOCHECKBOX, cx + 270, 142 + 3 * 38 + 2, 240, 24, IDC_BLUR);
        SendMessageW(chkBlur, BM_SETCHECK, cfg->glass_blur ? BST_CHECKED : BST_UNCHECKED, 0);

        addCtrl(1, L"STATIC", L"Background (#RRGGBB):", 0, cx, 316, 175, 20, 0);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(cfg->bg_color).c_str(), WS_BORDER, cx + 180, 312, 85, 26, IDC_BGCOLOR, true);

        addCtrl(1, L"STATIC", L"Accent (#RRGGBB):", 0, cx + 270, 316, 145, 20, 0);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(cfg->accent_color).c_str(), WS_BORDER, cx + 420, 312, 85, 26, IDC_ACCENT, true);

        // ==================== TAB 2: FOLDERS ====================
        addCtrl(2, L"STATIC", L"Only these folders are indexed for file search (keeps HDD fast):", 0, cx, 68, cw, 20, 0);
        std::wstring foldersTxt;
        for (const auto& f : cfg->search_folders) foldersTxt += f + L"\r\n";
        addCtrl(2, L"EDIT", foldersTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 96, cw, 280, IDC_FOLDERS, true);
        addCtrl(2, L"BUTTON", L"+ Browse & Add Folder", BS_OWNERDRAW, cx, 388, 190, 34, IDC_ADD_FOLDER);

        // ==================== TAB 3: BANGS ====================
        addCtrl(3, L"STATIC", L"Format: trigger=Chip Label|https://site.com/search?q={q}", 0, cx, 68, cw, 20, 0);
        std::wstring bangsTxt;
        for (const auto& b : cfg->bangs) bangsTxt += b.trigger + L"=" + b.label + L"|" + b.url_template + L"\r\n";
        addCtrl(3, L"EDIT", bangsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 96, cw, 320, IDC_BANGS, true);

        // ==================== TAB 4: COMMANDS ====================
        addCtrl(4, L"STATIC", L"Format: Command Name=executable or shell command", 0, cx, 68, cw, 20, 0);
        std::wstring cmdsTxt;
        for (const auto& c : cfg->custom_commands) cmdsTxt += c.name + L"=" + c.command + L"\r\n";
        addCtrl(4, L"EDIT", cmdsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 96, cw, 320, IDC_CMDS, true);

        // ==================== PERSISTENT FOOTER ====================
        int fy = WIN_H - FOOTER_H - 26;
        addCtrl(-1, L"BUTTON", L"Save & Apply",    BS_OWNERDRAW, WIN_W - 175, fy, 140, 34, IDC_SAVE);
        addCtrl(-1, L"BUTTON", L"Open config.ini", BS_OWNERDRAW, WIN_W - 320, fy, 135, 34, IDC_OPEN_INI);
        addCtrl(-1, L"BUTTON", L"Reset Defaults",  BS_OWNERDRAW, WIN_W - 455, fy, 125, 34, IDC_RESET);

        switchTab(0);
    }

    void applyPreset(HWND h, int w, int hdr, int row, int rad, int op, bool blur, const wchar_t* bg, const wchar_t* acc) {
        SetWindowTextW(GetDlgItem(h, IDC_WIDTH), std::to_wstring(w).c_str());
        SetWindowTextW(GetDlgItem(h, IDC_HDR_H), std::to_wstring(hdr).c_str());
        SetWindowTextW(GetDlgItem(h, IDC_ROW_H), std::to_wstring(row).c_str());
        SetWindowTextW(GetDlgItem(h, IDC_RADIUS), std::to_wstring(rad).c_str());
        SetWindowTextW(GetDlgItem(h, IDC_OPACITY), std::to_wstring(op).c_str());
        SendMessageW(GetDlgItem(h, IDC_BLUR), BM_SETCHECK, blur ? BST_CHECKED : BST_UNCHECKED, 0);
        SetWindowTextW(GetDlgItem(h, IDC_BGCOLOR), bg);
        SetWindowTextW(GetDlgItem(h, IDC_ACCENT), acc);
        status_msg_ = L"Preset loaded. Click 'Save & Apply' to activate.";
        InvalidateRect(h, nullptr, TRUE);
    }

    void browseAndAddFolder(HWND h) {
        BROWSEINFOW bi{};
        bi.hwndOwner = h;
        bi.lpszTitle = L"Select a folder for QuickPalette file search";
        bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
        if (pidl) {
            wchar_t path[MAX_PATH]{};
            if (SHGetPathFromIDListW(pidl, path)) {
                HWND ed = GetDlgItem(h, IDC_FOLDERS);
                std::wstring cur = getEditText(ed);
                if (!cur.empty() && cur.back() != L'\n') cur += L"\r\n";
                cur += std::wstring(path) + L"\r\n";
                SetWindowTextW(ed, cur.c_str());
            }
            CoTaskMemFree(pidl);
        }
    }

    void saveFromControls(HWND h) {
        auto* cfg = ctx_->config;
        cfg->hotkey = AppConfig::trim(getEditText(GetDlgItem(h, IDC_HOTKEY)));
        cfg->run_at_startup = (SendMessageW(GetDlgItem(h, IDC_STARTUP), BM_GETCHECK, 0, 0) == BST_CHECKED);
        cfg->animations = (SendMessageW(GetDlgItem(h, IDC_ANIM), BM_GETCHECK, 0, 0) == BST_CHECKED);
        cfg->max_results = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_MAXRES)).c_str()), 3, 15);

        cfg->win_width = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_WIDTH)).c_str()), 450, 1000);
        cfg->header_height = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_HDR_H)).c_str()), 44, 80);
        cfg->row_height = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_ROW_H)).c_str()), 36, 64);
        cfg->corner_radius = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_RADIUS)).c_str()), 0, 24);
        cfg->opacity = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_OPACITY)).c_str()), 140, 255);
        cfg->font_size = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_FONTSIZE)).c_str()), 12, 22);
        cfg->y_offset_percent = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_YPOS)).c_str()), 5, 45);
        cfg->glass_blur = (SendMessageW(GetDlgItem(h, IDC_BLUR), BM_GETCHECK, 0, 0) == BST_CHECKED);
        cfg->bg_color = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_BGCOLOR)), cfg->bg_color);
        cfg->accent_color = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_ACCENT)), cfg->accent_color);

        cfg->search_folders.clear();
        std::wstringstream fs(getEditText(GetDlgItem(h, IDC_FOLDERS)));
        std::wstring line;
        while (std::getline(fs, line)) {
            line = AppConfig::trim(line);
            if (!line.empty()) cfg->search_folders.push_back(line);
        }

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
        initThemeResources();
        if (ctx_->reload_config) ctx_->reload_config();
        PostMessageW(ctx_->main_hwnd, WM_APP + 2, 0, 0);
        status_msg_ = L"Saved to config.ini & applied!";
        InvalidateRect(h, nullptr, TRUE);
    }

    void paintWindow(HWND h, HDC hdc) {
        RECT rc;
        GetClientRect(h, &rc);
        Gdiplus::Graphics g(hdc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        COLORREF bg = ctx_->config->bg_color;
        COLORREF side = shadeColor(bg, -6);
        COLORREF acc = ctx_->config->accent_color;

        // Main background + Sidebar
        Gdiplus::SolidBrush bgBrush(Gdiplus::Color(255, GetRValue(bg), GetGValue(bg), GetBValue(bg)));
        Gdiplus::SolidBrush sideBrush(Gdiplus::Color(255, GetRValue(side), GetGValue(side), GetBValue(side)));
        g.FillRectangle(&bgBrush, 0, 0, rc.right, rc.bottom);
        g.FillRectangle(&sideBrush, 0, 0, SIDEBAR_W, rc.bottom);

        // Dividers
        Gdiplus::Pen divPen(Gdiplus::Color(35, 255, 255, 255), 1.0f);
        g.DrawLine(&divPen, SIDEBAR_W, 0, SIDEBAR_W, rc.bottom);
        g.DrawLine(&divPen, SIDEBAR_W, rc.bottom - FOOTER_H, rc.right, rc.bottom - FOOTER_H);

        Gdiplus::FontFamily fam(L"Segoe UI");
        Gdiplus::Font titleF(&fam, 16, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font navF(&fam, 14, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font headF(&fam, 18, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font statF(&fam, 12.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush whiteBr(Gdiplus::Color(255, 240, 242, 248));
        Gdiplus::SolidBrush mutedBr(Gdiplus::Color(255, 148, 152, 165));
        Gdiplus::SolidBrush accBr(Gdiplus::Color(255, GetRValue(acc), GetGValue(acc), GetBValue(acc)));

        // Sidebar branding
        g.DrawString(L"QuickPalette", -1, &titleF, Gdiplus::PointF(20.0f, 20.0f), &whiteBr);

        static const wchar_t* tabs[5] = { L"General", L"Appearance", L"Folders", L"Bangs & Web", L"Commands" };
        for (int i = 0; i < 5; ++i) {
            float y = 72.0f + i * 44.0f;
            nav_rects_[i] = { 12, (LONG)y, SIDEBAR_W - 12, (LONG)(y + 36) };
            if (i == active_tab_) {
                Gdiplus::GraphicsPath p;
                addRoundedRect(p, 12.0f, y, (float)(SIDEBAR_W - 24), 36.0f, 8.0f);
                Gdiplus::SolidBrush selBr(Gdiplus::Color(45, GetRValue(acc), GetGValue(acc), GetBValue(acc)));
                g.FillPath(&selBr, &p);
                g.FillRectangle(&accBr, 14.0f, y + 8.0f, 3.0f, 20.0f);
            }
            g.DrawString(tabs[i], -1, &navF, Gdiplus::PointF(28.0f, y + 8.0f),
                (i == active_tab_) ? &whiteBr : &mutedBr);
        }

        // Page Header
        g.DrawString(tabs[active_tab_], -1, &headF, Gdiplus::PointF((float)(SIDEBAR_W + 26), 20.0f), &whiteBr);

        // Live color swatches on Appearance tab
        if (active_tab_ == 1) {
            COLORREF cBg = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_BGCOLOR)), bg);
            COLORREF cAc = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_ACCENT)), acc);
            Gdiplus::SolidBrush sw1(Gdiplus::Color(255, GetRValue(cBg), GetGValue(cBg), GetBValue(cBg)));
            Gdiplus::SolidBrush sw2(Gdiplus::Color(255, GetRValue(cAc), GetGValue(cAc), GetBValue(cAc)));
            Gdiplus::Pen swPen(Gdiplus::Color(120, 255, 255, 255), 1.0f);
            g.FillRectangle(&sw1, SIDEBAR_W + 26 + 180, 344, 85, 10);
            g.DrawRectangle(&swPen, SIDEBAR_W + 26 + 180, 344, 85, 10);
            g.FillRectangle(&sw2, SIDEBAR_W + 26 + 420, 344, 85, 10);
            g.DrawRectangle(&swPen, SIDEBAR_W + 26 + 420, 344, 85, 10);
        }

        // Footer status text
        if (!status_msg_.empty()) {
            g.DrawString(status_msg_.c_str(), -1, &statF,
                Gdiplus::PointF((float)(SIDEBAR_W + 20), (float)(rc.bottom - FOOTER_H + 20)), &accBr);
        }
    }

    void drawOwnerButton(LPDRAWITEMSTRUCT dis) {
        Gdiplus::Graphics g(dis->hDC);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        RECT r = dis->rcItem;
        bool primary = (dis->CtlID == IDC_SAVE);
        bool pressed = (dis->itemState & ODS_SELECTED) != 0;

        COLORREF bg = ctx_->config->bg_color;
        COLORREF acc = ctx_->config->accent_color;
        COLORREF fill = primary ? shadeColor(acc, pressed ? -25 : 0)
                                : shadeColor(bg, pressed ? 28 : 18);

        Gdiplus::SolidBrush outerBr(Gdiplus::Color(255, GetRValue(bg), GetGValue(bg), GetBValue(bg)));
        g.FillRectangle(&outerBr, r.left, r.top, r.right - r.left, r.bottom - r.top);

        Gdiplus::GraphicsPath path;
        addRoundedRect(path, (float)r.left + 1, (float)r.top + 1, (float)(r.right - r.left - 2), (float)(r.bottom - r.top - 2), 7.0f);
        Gdiplus::SolidBrush fillBr(Gdiplus::Color(255, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
        g.FillPath(&fillBr, &path);

        if (!primary) {
            Gdiplus::Pen borderPen(Gdiplus::Color(55, 255, 255, 255), 1.0f);
            g.DrawPath(&borderPen, &path);
        }

        wchar_t text[128]{};
        GetWindowTextW(dis->hwndItem, text, 128);

        Gdiplus::FontFamily fam(L"Segoe UI");
        Gdiplus::Font f(&fam, 13.5f, primary ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::SolidBrush txtBr(primary ? Gdiplus::Color(255, 16, 18, 24) : Gdiplus::Color(255, 235, 238, 245));
        g.DrawString(text, -1, &f, Gdiplus::RectF((float)r.left, (float)r.top, (float)(r.right - r.left), (float)(r.bottom - r.top)), &sf, &txtBr);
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

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(h, &ps);
            self->paintWindow(h, hdc);
            EndPaint(h, &ps);
            return 0;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, RGB(225, 228, 236));
            SetBkColor(hdc, self->ctx_->config->bg_color);
            return (LRESULT)self->br_bg_;
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, RGB(242, 244, 250));
            SetBkColor(hdc, shadeColor(self->ctx_->config->bg_color, 18));
            return (LRESULT)self->br_input_;
        }

        case WM_CTLCOLORBTN: {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, RGB(230, 233, 240));
            SetBkColor(hdc, self->ctx_->config->bg_color);
            return (LRESULT)self->br_bg_;
        }

        case WM_DRAWITEM:
            self->drawOwnerButton(reinterpret_cast<LPDRAWITEMSTRUCT>(lp));
            return TRUE;

        case WM_LBUTTONDOWN: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            for (int i = 0; i < 5; ++i) {
                if (PtInRect(&self->nav_rects_[i], pt)) {
                    self->switchTab(i);
                    return 0;
                }
            }
            return 0;
        }

        case WM_COMMAND:
            switch (LOWORD(wp)) {
            case IDC_SAVE:          self->saveFromControls(h); break;
            case IDC_OPEN_INI:      ShellExecuteW(nullptr, L"open", L"notepad.exe", self->ctx_->config->ini_path.c_str(), nullptr, SW_SHOWNORMAL); break;
            case IDC_ADD_FOLDER:    self->browseAndAddFolder(h); break;
            case IDC_UNHIDE:
                self->ctx_->config->hidden_ids.clear();
                self->ctx_->config->save();
                self->status_msg_ = L"All hidden items restored.";
                InvalidateRect(h, nullptr, TRUE);
                break;
            case IDC_RESET:
                self->ctx_->config->setDefaults();
                self->ctx_->config->save();
                if (self->ctx_->reload_config) self->ctx_->reload_config();
                DestroyWindow(h);
                self->openWindow();
                break;
            case IDC_PRESET_GLASS:   self->applyPreset(h, 680, 58, 48, 12, 240, true,  L"#16161C", L"#63B3ED"); break;
            case IDC_PRESET_OLED:    self->applyPreset(h, 680, 56, 46, 10, 252, false, L"#0A0A0D", L"#A78BFA"); break;
            case IDC_PRESET_NORD:    self->applyPreset(h, 700, 58, 48, 14, 242, true,  L"#2E3440", L"#88C0D0"); break;
            case IDC_PRESET_COMPACT: self->applyPreset(h, 540, 48, 40, 8,  245, false, L"#18181F", L"#34D399"); break;
            }
            return 0;

        case WM_DESTROY:
            self->cleanupThemeResources();
            self->dlg_ = nullptr;
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
};
