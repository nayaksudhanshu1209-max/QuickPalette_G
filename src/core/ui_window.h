#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <vector>
#include <memory>
#include <string>
#include <optional>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <unordered_map>
#include "plugin_api.h"
#include "config.h"
#include "shell_utils.h"
#include "line_icons.h"

class PaletteWindow {
public:
    static constexpr int CAT_HDR_H = 24;
    static constexpr int DOCK_H = 44;
    static constexpr int MENU_ITEM_H = 34;
    static constexpr int MENU_W = 236;
    static constexpr int MENU_MAX_VISIBLE = 11;
    static constexpr int TIMER_ANIM = 1;
    static constexpr int TIMER_CARET = 2;
    static constexpr int TIMER_QUERY = 3;
    static constexpr UINT WM_REBIND_HOTKEY = WM_APP + 2;
    static constexpr UINT WM_SYNC_HOOKS    = WM_APP + 6;
    static constexpr UINT WM_ICON_READY    = WM_APP + 11;

    HWND hwnd = nullptr;
    AppConfig* config = nullptr;
    std::vector<std::unique_ptr<IPlugin>>* plugins = nullptr;
    AppContext ctx;

    std::wstring input_text;
    size_t caret_pos = 0;
    size_t sel_anchor = 0;
    std::optional<ChipInfo> active_chip;
    std::vector<SearchResult> results;
    int selected_idx = 0;
    std::wstring current_ghost;

    bool rename_mode = false;
    std::wstring rename_target_path;
    bool direct_chip_mode_ = false; // True when opened directly via Win+F rather than typing "f "

    struct MenuAction {
        std::wstring label;
        std::function<void()> fn;
    };
    bool menu_open = false;
    int menu_idx = 0;
    int menu_scroll_top_ = 0;
    std::vector<MenuAction> menu_items;
    RECT menu_box{};

    struct DockAction {
        std::wstring label;
        std::wstring action;
        LineIcons::IconKind icon;
        std::function<void()> fn;
        RECT rc{};
    };
    std::vector<DockAction> dock_actions;
    int dock_selected_idx = 0;
    int dock_hover_idx = -1;

    // Scrollable list state for chips that return more items than max_results
    int list_scroll_top_ = 0;
    RECT list_scroll_track_{};
    bool dragging_list_scrollbar_ = false;

    // Grow-only 32-bit premultiplied ARGB layered backbuffer
    HDC win_buf_dc = nullptr;
    HBITMAP win_buf_bmp = nullptr;
    HBITMAP win_buf_old = nullptr;
    void* win_buf_bits = nullptr;
    int win_buf_w = 0;
    int win_buf_cap_h = 0;
    std::vector<uint8_t> alpha_mask_; // Preserves rounded-corner alpha across native GDI TextOutW pass

    // Cached native Win32 ClearType HFONTs (uniform weight, zero GDI+ hinting artifacts)
    struct GdiUiFontSet {
        std::wstring face;
        int size = 0;
        HFONT input = nullptr;
        HFONT focusChar = nullptr;
        HFONT chip = nullptr;
        HFONT title = nullptr;
        HFONT sub = nullptr;
        HFONT meta = nullptr;
        HFONT cat = nullptr;
        HFONT dock = nullptr;
        HFONT menu = nullptr;

        static HFONT make(float px, int weight, const wchar_t* f) {
            return CreateFontW(
                -static_cast<int>(std::round(px)), 0, 0, 0, weight,
                FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, f
            );
        }

        void destroy() {
            auto del = [](HFONT& h) { if (h) { DeleteObject(h); h = nullptr; } };
            del(input); del(focusChar); del(chip); del(title); del(sub);
            del(meta); del(cat); del(dock); del(menu);
            face.clear();
            size = 0;
        }

        void ensure(const std::wstring& reqFace, int fInput) {
            std::wstring fName = reqFace.empty() ? L"Segoe UI" : reqFace;
            if (input && face == fName && size == fInput) return;
            destroy();
            face = fName;
            size = fInput;

            float fi = static_cast<float>(fInput);
            float fTitle = std::max(12.0f, fi - 1.5f);
            float fSub   = std::max(10.5f, fi - 4.0f);

            input     = make(fi, FW_NORMAL, fName.c_str());
            focusChar = make(fi + 3.5f, FW_BOLD, fName.c_str());
            chip      = make(std::max(11.0f, fi - 3.0f), FW_SEMIBOLD, fName.c_str());
            title     = make(fTitle, FW_NORMAL, fName.c_str());
            sub       = make(fSub, FW_NORMAL, fName.c_str());
            meta      = make(11.5f, FW_NORMAL, fName.c_str());
            cat       = make(10.5f, FW_SEMIBOLD, fName.c_str());
            dock      = make(12.5f, FW_NORMAL, fName.c_str());
            menu      = make(13.0f, FW_NORMAL, fName.c_str());
        }
    } gdi_fonts_;

    // Deterministic per-character width cache (matches GDI TextOutW input font to the exact pixel)
    HDC meas_dc_ = nullptr;
    HFONT meas_font_ = nullptr;
    int meas_font_sz_ = 0;
    std::wstring meas_font_face_;
    std::unordered_map<wchar_t, float> char_width_cache_;

    int current_header_h = 56;
    float input_scroll_x_ = 0.0f;
    float current_height = 56.0f;
    float target_height = 56.0f;
    float current_alpha = 0.0f;
    float sel_pill_y = 0.0f;
    bool sel_pill_init = false;
    bool caret_visible = true;
    bool is_visible = false;
    bool anim_timer_active_ = false;
    bool query_pending_ = false;
    bool dragging_candidate = false;
    POINT drag_start_pt{};
    int drag_item_idx = -1;

    struct RowRect {
        int result_idx;
        RECT rc;
    };
    struct CatHeader {
        float y;
        std::wstring label;
    };
    std::vector<RowRect> row_rects;
    RECT gear_rect{};

    ~PaletteWindow() {
        destroyBackbuffer();
        destroyCharMeasure();
        gdi_fonts_.destroy();
    }

    static COLORREF blendColor(COLORREF base, COLORREF over, int alpha255) {
        int a = std::clamp(alpha255, 0, 255);
        int inv = 255 - a;
        int r = (GetRValue(base) * inv + GetRValue(over) * a + 127) / 255;
        int g = (GetGValue(base) * inv + GetGValue(over) * a + 127) / 255;
        int b = (GetBValue(base) * inv + GetBValue(over) * a + 127) / 255;
        return RGB(r, g, b);
    }

    static Gdiplus::Color toGdipColor(COLORREF c, BYTE alpha = 255) {
        return Gdiplus::Color(alpha, GetRValue(c), GetGValue(c), GetBValue(c));
    }

    static void addRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
        if (w <= 0.5f || h <= 0.5f) return;
        if (r <= 0.5f) { path.AddRectangle(Gdiplus::RectF(x, y, w, h)); return; }
        float d = std::min(r * 2.0f, std::min(w, h));
        path.AddArc(x, y, d, d, 180, 90);
        path.AddArc(x + w - d, y, d, d, 270, 90);
        path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
        path.AddArc(x, y + h - d, d, d, 90, 90);
        path.CloseFigure();
    }

    bool isOwnOrSettingsWindow(HWND cand) const {
        if (!cand) return false;
        if (cand == hwnd) return true;
        wchar_t cls[64]{};
        GetClassNameW(cand, cls, 64);
        if (wcscmp(cls, L"QuickPaletteModernSettingsClass") == 0) return true;
        DWORD pid = 0;
        GetWindowThreadProcessId(cand, &pid);
        return (pid == GetCurrentProcessId() && wcscmp(cls, L"#32770") == 0);
    }

    static RECT getWorkAreaRect() {
        RECT wa{};
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0) && (wa.bottom - wa.top) > 200) {
            return wa;
        }
        return { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    }

    int activeWinW() const {
        int baseW = config ? config->win_width : 680;
        RECT wa = getWorkAreaRect();
        int maxW = std::max(360, static_cast<int>(wa.right - wa.left) - 16);
        return std::clamp(baseW, 360, maxW);
    }

    void ensureTopmost() const {
        if (!hwnd || !is_visible) return;
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }

    bool create(HINSTANCE hInst, AppConfig* cfg, std::vector<std::unique_ptr<IPlugin>>* plugList) {
        config = cfg;
        plugins = plugList;
        current_header_h = config->header_height;
        rebuildDockActions();

        int initialH = computeCollapsedHeight();
        current_height = (float)initialH;
        target_height = (float)initialH;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"QuickPaletteWindowClass";
        RegisterClassExW(&wc);

        int x = 0, y = 0;
        computeAnchoredTopLeft(initialH, x, y);

        hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
            wc.lpszClassName, L"QuickPalette",
            WS_POPUP,
            x, y, activeWinW(), initialH,
            nullptr, nullptr, hInst, this
        );
        if (!hwnd) return false;

        ShellUtils::preparePerPixelLayeredWindow(hwnd);
        LineIcons::AppIconCache::instance().setNotifyWindow(hwnd, WM_ICON_READY);

        ctx.config = config;
        ctx.main_hwnd = hwnd;
        ctx.plugins = plugins;
        ctx.hide_palette = [this]() { hide(); };
        ctx.reload_config = [this]() {
            config->load();
            ShellUtils::setRunAtStartup(config->run_at_startup);
            rebuildDockActions();
            applyAppearance();
            for (auto& p : *plugins) p->onConfigReload(ctx);
            if (is_visible) updateQuery();
        };
        ctx.refresh_results = [this]() {
            if (is_visible) updateQuery();
        };
        ctx.activate_chip = [this](const std::wstring& trig) {
            activateChipInternal(trig);
        };

        for (auto& p : *plugins) p->init(ctx);
        applyAppearance();
        return true;
    }

    void applyAppearance() {
        ShellUtils::preparePerPixelLayeredWindow(hwnd);
        char_width_cache_.clear();
        gdi_fonts_.destroy();
        if (is_visible) {
            current_alpha = (float)config->opacity;
            presentLayered();
        }
    }

    void toggle() {
        if (is_visible) hide();
        else show();
    }

    bool isDirectChipActive(const std::wstring& trig) const {
        return is_visible && active_chip.has_value() && active_chip->trigger == trig;
    }

    void toggleDirectChip(const std::wstring& trig) {
        if (isDirectChipActive(trig)) hide();
        else showDirectChip(trig);
    }

    void showDirectChip(const std::wstring& trig) {
        std::optional<ChipInfo> foundChip;
        if (plugins) {
            for (auto& p : *plugins) {
                if (auto ch = p->matchChip(trig)) {
                    foundChip = ch;
                    break;
                }
            }
        }
        if (!foundChip.has_value()) {
            if (trig == L"f") {
                foundChip = ChipInfo{ L"f", L"Files", config ? config->accent_color : RGB(96, 165, 250) };
            } else {
                show();
                return;
            }
        }

        cancelPendingQuery();
        menu_open = false;
        rename_mode = false;
        rename_target_path.clear();
        dragging_list_scrollbar_ = false;
        list_scroll_top_ = 0;
        dock_hover_idx = -1;

        input_text.clear();
        caret_pos = 0;
        sel_anchor = 0;
        input_scroll_x_ = 0.0f;
        active_chip = foundChip;
        direct_chip_mode_ = true;
        results.clear();
        selected_idx = 0;
        dock_selected_idx = 0;
        sel_pill_init = false;
        current_ghost.clear();

        updateQueryImpl(false);
        current_header_h = config->header_height;
        recalcTargetHeight();
        current_height = target_height;

        bool useFade = config->animations && config->anim_fade;
        current_alpha = useFade ? 18.0f : (float)config->opacity;
        ShellUtils::preparePerPixelLayeredWindow(hwnd);

        is_visible = true;
        caret_visible = true;
        presentLayered();

        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        ensureTopmost();

        if (useFade && current_alpha < (float)config->opacity) ensureAnimTimer();
        else stopAnimTimer();

        if (config->caret_blink) SetTimer(hwnd, TIMER_CARET, 530, nullptr);
        else KillTimer(hwnd, TIMER_CARET);
        notifyHostSyncHooks();
    }

    void show() {
        cancelPendingQuery();
        menu_open = false;
        rename_mode = false;
        rename_target_path.clear();
        dragging_list_scrollbar_ = false;
        list_scroll_top_ = 0;
        dock_hover_idx = -1;
        direct_chip_mode_ = false;

        input_text.clear();
        caret_pos = 0;
        sel_anchor = 0;
        input_scroll_x_ = 0.0f;
        active_chip.reset();
        results.clear();
        selected_idx = 0;
        dock_selected_idx = 0;
        sel_pill_init = false;
        current_ghost.clear();

        current_header_h = config->header_height;
        recalcTargetHeight();
        current_height = target_height;

        bool useFade = config->animations && config->anim_fade;
        current_alpha = useFade ? 18.0f : (float)config->opacity;
        ShellUtils::preparePerPixelLayeredWindow(hwnd);

        is_visible = true;
        caret_visible = true;
        presentLayered();

        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        ensureTopmost();

        if (useFade && current_alpha < (float)config->opacity) ensureAnimTimer();
        else stopAnimTimer();

        if (config->caret_blink) SetTimer(hwnd, TIMER_CARET, 530, nullptr);
        else KillTimer(hwnd, TIMER_CARET);
        notifyHostSyncHooks();
    }

    void hide() {
        is_visible = false;
        menu_open = false;
        rename_mode = false;
        dragging_list_scrollbar_ = false;
        list_scroll_top_ = 0;
        sel_pill_init = false;
        direct_chip_mode_ = false;
        cancelPendingQuery();
        stopAnimTimer();
        KillTimer(hwnd, TIMER_CARET);
        gdi_fonts_.destroy();
        if (plugins) {
            for (auto& p : *plugins) p->onPaletteHide();
        }
        ShowWindow(hwnd, SW_HIDE);
        notifyHostSyncHooks();
    }

    void updateQuery() {
        updateQueryImpl(true);
    }

    void updateQueryImpl(bool doPresent) {
        cancelPendingQuery();

        if (rename_mode) {
            current_header_h = config->header_height;
            target_height = (float)current_header_h;
            if (!config->animations || !config->anim_height) current_height = target_height;
            else if (std::abs(current_height - target_height) > 0.6f) ensureAnimTimer();
            if (doPresent) presentLayered();
            return;
        }

        menu_open = false;
        results.clear();
        current_ghost.clear();

        if (!input_text.empty() || active_chip.has_value()) {
            for (auto& p : *plugins) {
                p->query(input_text, active_chip, results);
            }

            results.erase(std::remove_if(results.begin(), results.end(), [&](const SearchResult& r) {
                return !r.id.empty() && config->hidden_ids.count(r.id) > 0;
            }), results.end());

            if (results.empty() && !active_chip.has_value()) {
                std::wstring trimmed = AppConfig::trim(input_text);
                if (!trimmed.empty()) {
                    std::wstring label = L"Google";
                    std::wstring tmpl = L"https://www.google.com/search?q={q}";
                    COLORREF accent = RGB(66, 133, 244);

                    if (!config->bangs.empty()) {
                        const BangDef* def = &config->bangs[0];
                        for (const auto& b : config->bangs) {
                            if (toLower(b.trigger) == L"g") { def = &b; break; }
                        }
                        label = def->label;
                        tmpl = def->url_template;
                        accent = def->color;
                    }

                    std::wstring url = tmpl;
                    std::wstring encoded = ShellUtils::urlEncode(trimmed);
                    size_t pos = url.find(L"{q}");
                    if (pos != std::wstring::npos) url.replace(pos, 3, encoded);
                    else url += encoded;
                    if (url.find(L"://") == std::wstring::npos) url = L"https://" + url;

                    SearchResult r;
                    r.id = L"fallback:web";
                    r.title = L"Search " + label + L" for \"" + trimmed + L"\"";
                    r.subtitle = L"";
                    r.category = L"Web";
                    r.badge = L"WEB";
                    r.dock_action = url;
                    r.score = 1;
                    r.accent = accent;
                    r.on_execute = [url]() {
                        ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    };
                    results.push_back(std::move(r));
                }
            }

            for (auto& r : results) {
                r.score += config->getFrecencyBoost(input_text, r.id);
            }

            std::stable_sort(results.begin(), results.end(), [](const SearchResult& a, const SearchResult& b) {
                bool aWeb = (a.category == L"Web");
                bool bWeb = (b.category == L"Web");
                if (aWeb != bWeb) return !aWeb;
                return a.score > b.score;
            });

            if (!active_chip.has_value() && (int)results.size() > config->max_results) {
                results.resize(config->max_results);
            }

            if (!input_text.empty() && !results.empty()) {
                std::wstring candidate = !results[0].ghost_text.empty() ? results[0].ghost_text : results[0].title;
                std::wstring lowIn = toLower(input_text);
                std::wstring lowCand = toLower(candidate);
                if (lowCand.size() > lowIn.size() && lowCand.rfind(lowIn, 0) == 0) {
                    current_ghost = candidate.substr(input_text.size());
                }
            }
        }

        if (results.empty()) sel_pill_init = false;
        selected_idx = 0;
        list_scroll_top_ = 0;
        recalcTargetHeight();
        if (doPresent) presentLayered();
    }

    void activateChipInternal(const std::wstring& trig) {
        for (auto& p : *plugins) {
            if (auto ch = p->matchChip(trig)) {
                active_chip = ch;
                direct_chip_mode_ = false;
                input_text.clear();
                caret_pos = sel_anchor = 0;
                input_scroll_x_ = 0.0f;
                cancelPendingQuery();
                updateQuery();
                return;
            }
        }
    }

    void rebuildDockActions() {
        dock_actions.clear();
        if (!config) return;
        for (const auto& item : config->dock_items) {
            DockAction da;
            da.label = item.label;
            da.action = item.action;
            da.icon = LineIcons::resolveForDockAction(item.label, item.action);
            std::wstring actCopy = item.action;
            da.fn = [this, actCopy]() { executeDockAction(actCopy); };
            dock_actions.push_back(std::move(da));
        }
        if (dock_selected_idx >= (int)dock_actions.size()) dock_selected_idx = 0;
    }

    void openSettingsDirectly() {
        cancelPendingQuery();
        rename_mode = false;
        menu_open = false;
        input_text = L"settings";
        caret_pos = sel_anchor = input_text.size();
        active_chip.reset();
        direct_chip_mode_ = false;
        updateQuery();
        for (size_t i = 0; i < results.size(); ++i) {
            if (results[i].id == L"internal:settings_gui") {
                selected_idx = (int)i;
                executeSelected();
                return;
            }
        }
    }

private:
    void notifyHostSyncHooks() const {
        if (HWND host = FindWindowW(L"QuickPaletteHostClass", nullptr)) {
            PostMessageW(host, WM_SYNC_HOOKS, 0, 0);
        }
    }

    void ensureAnimTimer() {
        if (!anim_timer_active_ && hwnd && is_visible) {
            SetTimer(hwnd, TIMER_ANIM, 16, nullptr);
            anim_timer_active_ = true;
        }
    }

    void stopAnimTimer() {
        if (anim_timer_active_ && hwnd) KillTimer(hwnd, TIMER_ANIM);
        anim_timer_active_ = false;
    }

    void cancelPendingQuery() {
        if (query_pending_ && hwnd) KillTimer(hwnd, TIMER_QUERY);
        query_pending_ = false;
    }

    void flushPendingQuery() {
        if (query_pending_) updateQuery();
    }

    void onInputEdited() {
        if (!current_ghost.empty()) current_ghost.clear();
        presentLayered();
        if (rename_mode) return;
        query_pending_ = true;
        SetTimer(hwnd, TIMER_QUERY, 22, nullptr);
    }

    float animLerpFactor(float baseRate) const {
        float speedScale = 0.55f + (std::clamp(config->anim_speed, 1, 10) - 1) * 0.16f;
        return std::clamp(baseRate * speedScale, 0.12f, 0.92f);
    }

    int padOuter() const {
        if (!config) return 12;
        if (config->padding_mode == 0) return 8;
        if (config->padding_mode == 2) return 18;
        return 12;
    }

    int effectiveRowStep() const {
        if (!config) return 48;
        return config->row_height + std::clamp(config->row_gap, 0, 8);
    }

    bool isInputAtBottom() const {
        return config && config->search_box_pos == 1;
    }

    bool isQuickDockVisible() const {
        return config && config->launcher_style == 1 && !active_chip.has_value() && !rename_mode;
    }

    int computeCollapsedHeight() const {
        int h = current_header_h;
        if (isQuickDockVisible()) h += DOCK_H + 8;
        return std::max(40, h);
    }

    void computeAnchoredTopLeft(int winH, int& outX, int& outY) const {
        RECT wa = getWorkAreaRect();
        int sw = wa.right - wa.left;
        int sh = wa.bottom - wa.top;
        int ww = activeWinW();
        outX = wa.left + std::max(0, (sw - ww) / 2);
        int pct = std::clamp(config->y_offset_percent, 0, 45);
        int offsetPx = (sh * pct) / 100;
        if (isInputAtBottom()) {
            int bottomEdge = wa.bottom - offsetPx;
            outY = std::clamp(bottomEdge - winH, (int)wa.top + 8, std::max((int)wa.top + 8, (int)wa.bottom - winH - 8));
        } else {
            outY = std::clamp((int)wa.top + offsetPx, (int)wa.top + 8, std::max((int)wa.top + 8, (int)wa.bottom - winH - 8));
        }
    }

    void executeDockAction(const std::wstring& actionStr) {
        std::wstring low = toLower(AppConfig::trim(actionStr));
        if (low == L"internal:files") {
            activateChipInternal(L"f");
            return;
        }
        if (low == L"internal:settings") {
            openSettingsDirectly();
            return;
        }
        if (low == L"internal:lock") {
            hide();
            LockWorkStation();
            return;
        }
        if (low == L"internal:sleep" || low == L"internal:hibernate") {
            bool hib = (low == L"internal:hibernate");
            hide();
            using FnSuspend = BOOLEAN(WINAPI*)(BOOLEAN, BOOLEAN, BOOLEAN);
            if (HMODULE mod = LoadLibraryW(L"powrprof.dll")) {
                if (auto fn = reinterpret_cast<FnSuspend>(GetProcAddress(mod, "SetSuspendState"))) {
                    if (fn(hib ? TRUE : FALSE, FALSE, FALSE)) return;
                }
            }
            if (hib) ShellExecuteW(nullptr, L"open", L"shutdown.exe", L"/h", nullptr, SW_HIDE);
            return;
        }
        if (low == L"internal:quit") {
            hide();
            PostQuitMessage(0);
            return;
        }
        hide();
        ShellUtils::launchActionString(actionStr);
    }

    // ==================== DETERMINISTIC CHAR MEASUREMENT ====================
    void destroyCharMeasure() {
        if (meas_font_) { DeleteObject(meas_font_); meas_font_ = nullptr; }
        if (meas_dc_) { DeleteDC(meas_dc_); meas_dc_ = nullptr; }
        meas_font_sz_ = 0;
        meas_font_face_.clear();
        char_width_cache_.clear();
    }

    void ensureCharMeasure() {
        std::wstring face = (config && !config->font_family.empty()) ? config->font_family : L"Segoe UI";
        int sz = config ? config->font_size : 16;
        if (meas_dc_ && meas_font_ && meas_font_sz_ == sz && meas_font_face_ == face) return;

        destroyCharMeasure();
        HDC screen = GetDC(nullptr);
        meas_dc_ = CreateCompatibleDC(screen);
        ReleaseDC(nullptr, screen);

        meas_font_ = CreateFontW(
            -sz, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face.c_str()
        );
        meas_font_sz_ = sz;
        meas_font_face_ = face;
        char_width_cache_.clear();
    }

    float getCharAdvance(wchar_t ch) {
        if (ch == L'\r' || ch == L'\n') return 0.0f;
        ensureCharMeasure();
        if (ch == L'\t') return getCharAdvance(L' ') * 4.0f;

        auto it = char_width_cache_.find(ch);
        if (it != char_width_cache_.end()) return it->second;

        HGDIOBJ old = SelectObject(meas_dc_, meas_font_);
        SIZE sz{};
        GetTextExtentPoint32W(meas_dc_, &ch, 1, &sz);
        SelectObject(meas_dc_, old);

        float w = std::max(1.0f, static_cast<float>(sz.cx));
        char_width_cache_[ch] = w;
        return w;
    }

    float measureDeterministic(const std::wstring& s) {
        float total = 0.0f;
        for (wchar_t c : s) total += getCharAdvance(c);
        return total;
    }

    static float measureGdiTextW(HDC dc, HFONT font, const std::wstring& s) {
        if (s.empty() || !dc || !font) return 0.0f;
        HGDIOBJ old = SelectObject(dc, font);
        SIZE sz{};
        GetTextExtentPoint32W(dc, s.c_str(), static_cast<int>(s.size()), &sz);
        SelectObject(dc, old);
        return static_cast<float>(sz.cx);
    }

    static std::wstring ellipsizeGdi(HDC dc, HFONT font, const std::wstring& s, float maxW) {
        if (s.empty() || maxW <= 6.0f) return L"";
        if (measureGdiTextW(dc, font, s) <= maxW) return s;

        std::wstring dots = L"...";
        float dotsW = measureGdiTextW(dc, font, dots);
        if (dotsW >= maxW) return L"";

        HGDIOBJ old = SelectObject(dc, font);
        SIZE sz{};
        int fit = 0;
        GetTextExtentExPointW(dc, s.c_str(), static_cast<int>(s.size()),
            static_cast<int>(std::floor(maxW - dotsW)), &fit, nullptr, &sz);
        SelectObject(dc, old);
        if (fit <= 0) return dots;
        return s.substr(0, static_cast<size_t>(fit)) + dots;
    }

    static void drawGdiTextBox(HDC dc, HFONT font, COLORREF col,
                               const std::wstring& s, float x, float y, float w, float h,
                               int hAlign = 0, bool vCenter = true, bool ellipsis = true) {
        if (s.empty() || w <= 2.0f || h <= 2.0f) return;
        std::wstring txt = ellipsis ? ellipsizeGdi(dc, font, s, w) : s;
        if (txt.empty()) return;

        HGDIOBJ oldF = SelectObject(dc, font);
        SetTextColor(dc, col);

        SIZE sz{};
        GetTextExtentPoint32W(dc, txt.c_str(), static_cast<int>(txt.size()), &sz);

        int drawX = static_cast<int>(std::round(x));
        if (hAlign == 1) drawX = static_cast<int>(std::round(x + (w - sz.cx) * 0.5f));
        else if (hAlign == 2) drawX = static_cast<int>(std::round(x + w - sz.cx));

        int drawY = vCenter
            ? static_cast<int>(std::round(y + (h - sz.cy) * 0.5f))
            : static_cast<int>(std::round(y));

        RECT clipRc{
            static_cast<LONG>(std::floor(x)),
            static_cast<LONG>(std::floor(y)),
            static_cast<LONG>(std::ceil(x + w)),
            static_cast<LONG>(std::ceil(y + h))
        };
        ExtTextOutW(dc, drawX, drawY, ETO_CLIPPED, &clipRc, txt.c_str(), static_cast<UINT>(txt.size()), nullptr);
        SelectObject(dc, oldF);
    }

    // ==================== GROW-ONLY 32-BIT LAYERED BACKBUFFER ====================
    void destroyBackbuffer() {
        if (win_buf_dc) {
            if (win_buf_old) SelectObject(win_buf_dc, win_buf_old);
            if (win_buf_bmp) DeleteObject(win_buf_bmp);
            DeleteDC(win_buf_dc);
        }
        win_buf_dc = nullptr;
        win_buf_bmp = nullptr;
        win_buf_old = nullptr;
        win_buf_bits = nullptr;
        win_buf_w = win_buf_cap_h = 0;
    }

    bool ensureBackbuffer(int w, int h) {
        if (win_buf_dc && win_buf_bmp && win_buf_bits && win_buf_w == w && win_buf_cap_h >= h) {
            return true;
        }
        int newCapH = std::max(h + 96, 540);
        destroyBackbuffer();

        HDC screenDC = GetDC(nullptr);
        win_buf_dc = CreateCompatibleDC(screenDC);
        ReleaseDC(nullptr, screenDC);

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -newCapH;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        win_buf_bmp = CreateDIBSection(win_buf_dc, &bmi, DIB_RGB_COLORS, &win_buf_bits, nullptr, 0);
        if (!win_buf_bmp || !win_buf_bits) {
            destroyBackbuffer();
            return false;
        }
        win_buf_old = (HBITMAP)SelectObject(win_buf_dc, win_buf_bmp);
        win_buf_w = w;
        win_buf_cap_h = newCapH;
        return true;
    }

    void presentLayered() {
        if (!hwnd || !is_visible) return;

        int w = activeWinW();
        int h = std::max(config->header_height, (int)std::round(current_height));
        if (w <= 0 || h <= 0) return;
        if (!ensureBackbuffer(w, h)) return;

        renderToBackbuffer(w, h);

        int x = 0, y = 0;
        computeAnchoredTopLeft(h, x, y);

        POINT ptDst{ x, y };
        SIZE szWnd{ w, h };
        POINT ptSrc{ 0, 0 };
        BLENDFUNCTION bf{};
        bf.BlendOp = AC_SRC_OVER;
        bf.BlendFlags = 0;
        bool hasOpaqueMenu = (menu_open && !menu_items.empty());
        bf.SourceConstantAlpha = hasOpaqueMenu
            ? 255
            : static_cast<BYTE>(std::clamp((int)std::round(current_alpha), 0, 255));
        bf.AlphaFormat = AC_SRC_ALPHA;

        HDC screenDC = GetDC(nullptr);
        UpdateLayeredWindow(hwnd, screenDC, &ptDst, &szWnd, win_buf_dc, &ptSrc, 0, &bf, ULW_ALPHA);
        ReleaseDC(nullptr, screenDC);
    }

    bool hasSelection() const { return sel_anchor != caret_pos; }
    size_t selStart() const { return std::min(sel_anchor, caret_pos); }
    size_t selEnd() const { return std::max(sel_anchor, caret_pos); }

    void deleteSelection() {
        if (!hasSelection()) return;
        size_t a = selStart(), b = selEnd();
        input_text.erase(a, b - a);
        caret_pos = sel_anchor = a;
    }

    void insertTextAtCaret(const std::wstring& s) {
        if (hasSelection()) deleteSelection();
        input_text.insert(caret_pos, s);
        caret_pos += s.size();
        sel_anchor = caret_pos;
    }

    static bool isWordChar(wchar_t c) { return iswalnum(c) || c == L'_'; }

    size_t findPrevWordBoundary(size_t pos) const {
        size_t p = std::min(pos, input_text.size());
        while (p > 0 && iswspace(input_text[p - 1])) p--;
        if (p > 0) {
            if (isWordChar(input_text[p - 1])) {
                while (p > 0 && isWordChar(input_text[p - 1])) p--;
            } else {
                while (p > 0 && !iswspace(input_text[p - 1]) && !isWordChar(input_text[p - 1])) p--;
            }
        }
        return p;
    }

    size_t findNextWordBoundary(size_t pos) const {
        size_t n = input_text.size();
        size_t p = std::min(pos, n);
        if (p < n) {
            if (isWordChar(input_text[p])) {
                while (p < n && isWordChar(input_text[p])) p++;
            } else if (!iswspace(input_text[p])) {
                while (p < n && !iswspace(input_text[p]) && !isWordChar(input_text[p])) p++;
            }
        }
        while (p < n && iswspace(input_text[p])) p++;
        return p;
    }

    bool deletePreviousWord() {
        if (hasSelection()) { deleteSelection(); return true; }
        if (caret_pos == 0) return false;
        size_t p = findPrevWordBoundary(caret_pos);
        if (p < caret_pos) {
            input_text.erase(p, caret_pos - p);
            caret_pos = sel_anchor = p;
            return true;
        }
        return false;
    }

    bool deleteNextWord() {
        if (hasSelection()) { deleteSelection(); return true; }
        if (caret_pos >= input_text.size()) return false;
        size_t p = findNextWordBoundary(caret_pos);
        if (p > caret_pos) {
            input_text.erase(caret_pos, p - caret_pos);
            sel_anchor = caret_pos;
            return true;
        }
        return false;
    }

    static std::wstring cleanDockLabel(const std::wstring& title) {
        std::wstring lbl = AppConfig::trim(title);
        if (lbl.rfind(L"Open ", 0) == 0 && lbl.size() > 5) lbl = lbl.substr(5);
        if (lbl.size() > 9 && lbl.substr(lbl.size() - 9) == L" Homepage") {
            lbl = lbl.substr(0, lbl.size() - 9);
        }
        if (lbl.size() > 24) lbl = lbl.substr(0, 22) + L"..";
        return lbl;
    }

    int maxVisibleListRows() const {
        return config ? std::clamp(config->max_results, 3, 15) : 8;
    }

    int visibleListCount() const {
        return std::min<int>((int)results.size(), maxVisibleListRows());
    }

    bool isListScrollable() const {
        return (int)results.size() > maxVisibleListRows();
    }

    void clampListScroll() {
        int maxTop = std::max(0, (int)results.size() - maxVisibleListRows());
        list_scroll_top_ = std::clamp(list_scroll_top_, 0, maxTop);
    }

    bool ensureSelectedVisible() {
        if (results.empty()) { list_scroll_top_ = 0; return false; }
        int vis = maxVisibleListRows();
        int prev = list_scroll_top_;
        if (selected_idx < list_scroll_top_) list_scroll_top_ = selected_idx;
        else if (selected_idx >= list_scroll_top_ + vis) list_scroll_top_ = selected_idx - vis + 1;
        clampListScroll();
        return list_scroll_top_ != prev;
    }

    void scrollListByWheel(int delta) {
        if (!isListScrollable()) return;
        int vis = maxVisibleListRows();
        int maxTop = std::max(0, (int)results.size() - vis);
        int steps = (delta > 0) ? -2 : 2;
        if (isInputAtBottom()) steps = -steps;
        int newTop = std::clamp(list_scroll_top_ + steps, 0, maxTop);
        if (newTop != list_scroll_top_) {
            list_scroll_top_ = newTop;
            if (selected_idx < list_scroll_top_) selected_idx = list_scroll_top_;
            else if (selected_idx >= list_scroll_top_ + vis) selected_idx = list_scroll_top_ + vis - 1;
            int hdrTop = 0; float dY = 0.0f; std::vector<float> rYs; std::vector<CatHeader> chs;
            computeLayoutMetrics((int)std::round(current_height), hdrTop, dY, rYs, chs);
            if (selected_idx < (int)rYs.size()) sel_pill_y = rYs[selected_idx];
            presentLayered();
        }
    }

    void scrollListFromTrackY(int ptY) {
        int trackH = list_scroll_track_.bottom - list_scroll_track_.top;
        int vis = maxVisibleListRows();
        int maxTop = std::max(0, (int)results.size() - vis);
        if (trackH <= 1 || maxTop <= 0) return;
        float ratio = std::clamp((float)(ptY - list_scroll_track_.top) / (float)trackH, 0.0f, 1.0f);
        if (isInputAtBottom()) ratio = 1.0f - ratio;
        int newTop = std::clamp((int)std::round(ratio * (float)maxTop), 0, maxTop);
        if (newTop != list_scroll_top_) {
            list_scroll_top_ = newTop;
            if (selected_idx < list_scroll_top_) selected_idx = list_scroll_top_;
            else if (selected_idx >= list_scroll_top_ + vis) selected_idx = list_scroll_top_ + vis - 1;
            int hdrTop = 0; float dY = 0.0f; std::vector<float> rYs; std::vector<CatHeader> chs;
            computeLayoutMetrics((int)std::round(current_height), hdrTop, dY, rYs, chs);
            if (selected_idx < (int)rYs.size()) sel_pill_y = rYs[selected_idx];
            presentLayered();
        }
    }

    void ensureMenuSelectionVisible() {
        int n = static_cast<int>(menu_items.size());
        if (n <= MENU_MAX_VISIBLE) { menu_scroll_top_ = 0; return; }
        int maxTop = n - MENU_MAX_VISIBLE;
        if (menu_idx < menu_scroll_top_) menu_scroll_top_ = menu_idx;
        else if (menu_idx >= menu_scroll_top_ + MENU_MAX_VISIBLE) menu_scroll_top_ = menu_idx - MENU_MAX_VISIBLE + 1;
        menu_scroll_top_ = std::clamp(menu_scroll_top_, 0, maxTop);
    }

    // ==================== THEMED CONTEXT MENU ====================
    void openThemedContextMenu(int idx) {
        if (idx < 0 || idx >= (int)results.size()) return;
        selected_idx = idx;
        menu_items.clear();
        menu_idx = 0;
        menu_scroll_top_ = 0;

        const SearchResult item = results[idx];
        bool isFile = (item.category == L"Files");
        bool isApp  = (item.category == L"Apps");
        bool isWeb  = (item.category == L"Web");
        bool isCalc = (item.category == L"Calculator");
        bool realFile = ShellUtils::isRealFilePath(item.shell_path);
        bool isDir    = ShellUtils::isDirectoryPath(item.shell_path);

        if (isCalc) {
            menu_items.push_back({ L"Copy Result", [this, item]() { hide(); if (item.on_execute) item.on_execute(); } });
        } else if (isWeb) {
            menu_items.push_back({ L"Open in Browser", [this, item]() { hide(); if (item.on_execute) item.on_execute(); } });
        } else {
            menu_items.push_back({ L"Open", [this, item]() {
                if (!item.keep_open) hide();
                if (item.on_execute) item.on_execute();
            } });
        }

        std::wstring dockAct = !item.dock_action.empty() ? item.dock_action : item.shell_path;
        if (dockAct.empty() && item.id == L"internal:settings_gui") dockAct = L"internal:settings";
        if (!isCalc && !dockAct.empty()) {
            bool pinned = config->hasDockAction(dockAct);
            std::wstring lbl = cleanDockLabel(item.title);
            menu_items.push_back({ pinned ? L"Remove from Quick-Dock" : L"Add to Quick-Dock", [this, lbl, dockAct]() {
                config->toggleDockItem(lbl, dockAct);
                config->save();
                rebuildDockActions();
                menu_open = false;
                recalcTargetHeight();
                presentLayered();
            } });
        }

        if (isFile && realFile) {
            std::wstring p = item.shell_path;
            if (!isDir) {
                menu_items.push_back({ L"Open With...", [this, p]() { hide(); ShellUtils::openWithDialog(p); } });
            }
            menu_items.push_back({ L"Open File Location",   [this, p]() { hide(); ShellUtils::openFileLocation(p); } });
            menu_items.push_back({ L"Rename",               [this, p]() { startInlineRename(p); } });
            menu_items.push_back({ L"Delete (Recycle Bin)", [this, p]() {
                ShellUtils::deleteToRecycleBin(hwnd, p);
                menu_open = false;
                if (ctx.reload_config) ctx.reload_config();
            } });
            menu_items.push_back({ L"Properties",           [this, p]() { hide(); ShellUtils::showFileProperties(hwnd, p); } });
            menu_items.push_back({ L"Windows Shell Menu...", [this, p]() {
                menu_open = false;
                POINT pt; GetCursorPos(&pt);
                ShellUtils::showContextMenu(hwnd, p, pt);
            } });
        } else if (isApp) {
            std::wstring p = item.shell_path;
            if (realFile) {
                menu_items.push_back({ L"Run as Administrator", [this, p]() { hide(); ShellUtils::runAsAdmin(p); } });
                menu_items.push_back({ L"Open File Location",   [this, p]() { hide(); ShellUtils::openFileLocation(p); } });
                menu_items.push_back({ L"Properties",           [this, p]() { hide(); ShellUtils::showFileProperties(hwnd, p); } });
            } else {
                menu_items.push_back({ L"App Settings", [this]() {
                    hide();
                    ShellExecuteW(nullptr, L"open", L"ms-settings:appsfeatures", nullptr, nullptr, SW_SHOWNORMAL);
                } });
            }
        }

        if (!item.id.empty() && item.id != L"calc:result" && item.id != L"fallback:web") {
            std::wstring id = item.id;
            menu_items.push_back({ L"Hide from QuickPalette", [this, id]() {
                config->hidden_ids.insert(id);
                config->save();
                menu_open = false;
                updateQuery();
            } });
        }

        menu_open = !menu_items.empty();
        recalcTargetHeight();
        presentLayered();
    }

    void executeMenuAction() {
        if (!menu_open || menu_idx < 0 || menu_idx >= (int)menu_items.size()) return;
        auto fn = menu_items[menu_idx].fn;
        menu_open = false;
        if (fn) fn();
    }

    void startInlineRename(const std::wstring& path) {
        menu_open = false;
        rename_mode = true;
        rename_target_path = path;
        active_chip = ChipInfo{ L"rename", L"Rename", config->accent_color };
        input_text = std::filesystem::path(path).filename().wstring();
        sel_anchor = 0;
        caret_pos = input_text.size();
        results.clear();
        updateQuery();
    }

    void commitInlineRename() {
        std::wstring newName = AppConfig::trim(input_text);
        if (!newName.empty()) {
            ShellUtils::renamePath(rename_target_path, newName);
        }
        rename_mode = false;
        rename_target_path.clear();
        active_chip.reset();
        input_text.clear();
        caret_pos = sel_anchor = 0;
        if (ctx.reload_config) ctx.reload_config();
    }

    void executeSelected() {
        if (rename_mode) { commitInlineRename(); return; }
        if (menu_open) { executeMenuAction(); return; }

        flushPendingQuery();

        if (isQuickDockVisible() && input_text.empty() && results.empty()) {
            if (dock_selected_idx >= 0 && dock_selected_idx < (int)dock_actions.size()) {
                auto fn = dock_actions[dock_selected_idx].fn;
                if (fn) fn();
            }
            return;
        }

        if (selected_idx >= 0 && selected_idx < (int)results.size()) {
            auto fn = results[selected_idx].on_execute;
            bool keepOpen = results[selected_idx].keep_open;
            if (!active_chip.has_value() && !results[selected_idx].id.empty()) {
                config->recordUsage(input_text, results[selected_idx].id);
                config->save();
            }
            if (!keepOpen) hide();
            if (fn) fn();
        }
    }

    void computeLayoutMetrics(int winH, int& outHdrTopY, float& outDockY,
                              std::vector<float>& outRowYs, std::vector<CatHeader>& outCatHeaders) const {
        outRowYs.clear();
        outCatHeaders.clear();
        bool bottomBox = isInputAtBottom();
        bool dockVis = isQuickDockVisible();
        bool dockAbove = (config->dock_position == 1);
        bool grouped = config->categorize_results;
        int step = effectiveRowStep();
        int hdrH = current_header_h;
        int n = (int)results.size();
        int vis = visibleListCount();
        int maxTop = std::max(0, n - vis);
        int topIdx = std::clamp(list_scroll_top_, 0, maxTop);
        int endIdx = std::min(n, topIdx + vis);
        outRowYs.assign(n, -10000.0f);

        if (bottomBox) {
            outHdrTopY = std::max(0, winH - hdrH);
            float bottomCursor = (float)outHdrTopY - 8.0f;

            if (dockVis && !dockAbove) {
                outDockY = bottomCursor - 34.0f;
                bottomCursor = outDockY - 8.0f;
            } else {
                outDockY = 10.0f;
            }

            for (int i = topIdx; i < endIdx; ++i) {
                bottomCursor -= (float)step;
                outRowYs[i] = bottomCursor;
                if (grouped && (i == endIdx - 1 || results[i].category != results[i + 1].category)) {
                    bottomCursor -= (float)CAT_HDR_H;
                    outCatHeaders.push_back({ bottomCursor + 4.0f, results[i].category });
                }
            }
            if (dockVis && dockAbove) {
                outDockY = std::max(10.0f, bottomCursor - (float)DOCK_H + 6.0f);
            }
        } else {
            outHdrTopY = 0;
            float y = (float)hdrH + 8.0f;
            if (dockVis && dockAbove) {
                outDockY = y;
                y += (float)(DOCK_H + 4);
            } else {
                outDockY = y;
            }

            std::wstring lastCat;
            for (int i = topIdx; i < endIdx; ++i) {
                if (grouped && results[i].category != lastCat) {
                    outCatHeaders.push_back({ y + 3.0f, results[i].category });
                    y += (float)CAT_HDR_H;
                    lastCat = results[i].category;
                }
                outRowYs[i] = y;
                y += (float)step;
            }

            if (dockVis && !dockAbove) {
                outDockY = (n == 0) ? ((float)hdrH + 10.0f) : (y + 4.0f);
            }
        }
    }

    void recalcTargetHeight() {
        current_header_h = config->header_height;
        int h = current_header_h;
        bool dockVis = isQuickDockVisible();
        if (dockVis) h += DOCK_H + 8;

        if (!results.empty()) {
            clampListScroll();
            int vis = visibleListCount();
            int endIdx = std::min<int>((int)results.size(), list_scroll_top_ + vis);
            h += dockVis ? 6 : 14;
            bool grouped = config->categorize_results;
            int step = effectiveRowStep();
            std::wstring lastCat;
            for (int i = list_scroll_top_; i < endIdx; ++i) {
                if (grouped && results[i].category != lastCat) {
                    h += CAT_HDR_H;
                    lastCat = results[i].category;
                }
                h += step;
            }
            h += 10;
        }

        if (menu_open && !menu_items.empty()) {
            int menuH = std::min<int>((int)menu_items.size(), MENU_MAX_VISIBLE) * MENU_ITEM_H + 10;
            int minH = current_header_h + menuH + 14;
            if (h < minH) h = minH;
        }

        target_height = (float)std::max(48, h);
        if (!config->animations || !config->anim_height) {
            current_height = target_height;
        } else if (std::abs(current_height - target_height) > 0.6f) {
            ensureAnimTimer();
        }
    }

    void drawStandardCaret(Gdiplus::Graphics& g, float cx, float cy, float lineH, BYTE acR, BYTE acG, BYTE acB) const {
        if (!caret_visible || menu_open) return;
        Gdiplus::Color cCol(255, acR, acG, acB);
        if (config->caret_style == 0 || config->caret_style == 4) {
            Gdiplus::Pen pen(cCol, 1.8f);
            g.DrawLine(&pen, cx, cy + 1.0f, cx, cy + lineH * 0.88f);
        } else if (config->caret_style == 1) {
            Gdiplus::SolidBrush br(cCol);
            g.FillRectangle(&br, cx, cy + 1.0f, 3.0f, lineH * 0.88f);
        } else if (config->caret_style == 2) {
            Gdiplus::Pen pen(cCol, 2.0f);
            g.DrawLine(&pen, cx, cy + lineH * 0.92f, cx + 8.0f, cy + lineH * 0.92f);
        } else {
            Gdiplus::SolidBrush br(Gdiplus::Color(90, acR, acG, acB));
            g.FillRectangle(&br, cx, cy + 1.0f, 8.5f, lineH * 0.88f);
            Gdiplus::Pen pen(cCol, 1.4f);
            g.DrawLine(&pen, cx, cy + 1.0f, cx, cy + lineH * 0.88f);
        }
    }

    void drawTitleWithMatchGdi(HDC dc, HFONT font, const std::wstring& title,
                               float x, float y, float maxW, float boxH,
                               bool vCenter, bool isLight, COLORREF fgCol, COLORREF accCol) const {
        if (title.empty() || maxW <= 4.0f) return;
        std::wstring disp = ellipsizeGdi(dc, font, title, maxW);
        if (disp.empty()) return;

        std::wstring qLow = toLower(AppConfig::trim(input_text));
        if (!config->highlight_matches || qLow.empty() || active_chip.has_value()) {
            drawGdiTextBox(dc, font, fgCol, disp, x, y, maxW, boxH, 0, vCenter, false);
            return;
        }

        std::wstring dLow = toLower(disp);
        size_t pos = dLow.find(qLow);
        if (pos == std::wstring::npos || pos + qLow.size() > disp.size()) {
            drawGdiTextBox(dc, font, fgCol, disp, x, y, maxW, boxH, 0, vCenter, false);
            return;
        }

        COLORREF hiCol = isLight ? blendColor(accCol, RGB(0, 0, 0), 45)
                                 : blendColor(accCol, RGB(255, 255, 255), 85);

        HGDIOBJ oldF = SelectObject(dc, font);
        SIZE fullSz{};
        GetTextExtentPoint32W(dc, disp.c_str(), static_cast<int>(disp.size()), &fullSz);

        int baseX = static_cast<int>(std::round(x));
        int drawY = vCenter
            ? static_cast<int>(std::round(y + (boxH - fullSz.cy) * 0.5f))
            : static_cast<int>(std::round(y));

        RECT clipRc{
            static_cast<LONG>(std::floor(x)),
            static_cast<LONG>(std::floor(y)),
            static_cast<LONG>(std::ceil(x + maxW)),
            static_cast<LONG>(std::ceil(y + boxH))
        };

        std::wstring pre = disp.substr(0, pos);
        std::wstring preHit = disp.substr(0, pos + qLow.size());
        std::wstring hit = disp.substr(pos, qLow.size());
        std::wstring suf = disp.substr(pos + qLow.size());

        SIZE szPre{}, szPreHit{};
        if (!pre.empty()) GetTextExtentPoint32W(dc, pre.c_str(), static_cast<int>(pre.size()), &szPre);
        GetTextExtentPoint32W(dc, preHit.c_str(), static_cast<int>(preHit.size()), &szPreHit);

        if (!pre.empty()) {
            SetTextColor(dc, fgCol);
            ExtTextOutW(dc, baseX, drawY, ETO_CLIPPED, &clipRc, pre.c_str(), static_cast<UINT>(pre.size()), nullptr);
        }
        if (!hit.empty()) {
            SetTextColor(dc, hiCol);
            ExtTextOutW(dc, baseX + szPre.cx, drawY, ETO_CLIPPED, &clipRc, hit.c_str(), static_cast<UINT>(hit.size()), nullptr);
        }
        if (!suf.empty()) {
            SetTextColor(dc, fgCol);
            ExtTextOutW(dc, baseX + szPreHit.cx, drawY, ETO_CLIPPED, &clipRc, suf.c_str(), static_cast<UINT>(suf.size()), nullptr);
        }
        SelectObject(dc, oldF);
    }

    void drawOuterBorder(Gdiplus::Graphics& g, int w, int h, float rad, bool isLight, BYTE acR, BYTE acG, BYTE acB) const {
        if (config->border_style == 1) {
            Gdiplus::GraphicsPath bp;
            addRoundedRect(bp, 0.75f, 0.75f, (float)w - 1.5f, (float)h - 1.5f, rad);
            Gdiplus::Pen borderPen(Gdiplus::Color(isLight ? 45 : 62,
                isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
            g.DrawPath(&borderPen, &bp);
        } else if (config->border_style == 2) {
            Gdiplus::GraphicsPath bp;
            addRoundedRect(bp, 0.85f, 0.85f, (float)w - 1.7f, (float)h - 1.7f, rad);
            Gdiplus::Pen borderPen(Gdiplus::Color(135, acR, acG, acB), 1.25f);
            g.DrawPath(&borderPen, &bp);
        }
    }

    void restoreAlphaAfterGdi(int w, int h) {
        GdiFlush();
        uint32_t* px = static_cast<uint32_t*>(win_buf_bits);
        size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
        for (size_t i = 0; i < count; ++i) {
            uint8_t a = alpha_mask_[i];
            if (a == 255) {
                px[i] |= 0xFF000000u;
            } else if (a == 0) {
                px[i] = 0;
            } else if ((px[i] >> 24) == 0) {
                uint32_t s = px[i];
                uint32_t sr = (((s >> 16) & 0xFF) * a + 127) / 255;
                uint32_t sg = (((s >> 8)  & 0xFF) * a + 127) / 255;
                uint32_t sb = (( s        & 0xFF) * a + 127) / 255;
                px[i] = (static_cast<uint32_t>(a) << 24) | (sr << 16) | (sg << 8) | sb;
            }
        }
    }

    void renderMenuOverlay(int w, int h, float rad, int mX, int mY, int mW, int mH,
                           bool isLight, COLORREF fgCol, BYTE acR, BYTE acG, BYTE acB) {
        size_t totalPx = static_cast<size_t>(w) * static_cast<size_t>(h);
        {
            Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
            Gdiplus::Graphics g(&canvas);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            Gdiplus::GraphicsPath bgPath;
            addRoundedRect(bgPath, 0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f, rad);
            g.SetClip(&bgPath);
            Gdiplus::SolidBrush dimBr(Gdiplus::Color(95, 0, 0, 0));
            g.FillRectangle(&dimBr, 0, 0, w, h);
        }

        GdiFlush();
        uint32_t winAlpha = static_cast<uint32_t>(std::clamp((int)std::round(current_alpha), 0, 255));
        if (winAlpha < 255) {
            uint32_t* px = static_cast<uint32_t*>(win_buf_bits);
            for (size_t i = 0; i < totalPx; ++i) {
                uint32_t p = px[i];
                if (p == 0) continue;
                uint32_t a = ((p >> 24) & 0xFF) * winAlpha;
                uint32_t r = ((p >> 16) & 0xFF) * winAlpha;
                uint32_t g = ((p >> 8)  & 0xFF) * winAlpha;
                uint32_t b = ( p        & 0xFF) * winAlpha;
                px[i] = (((a + 127) / 255) << 24) |
                        (((r + 127) / 255) << 16) |
                        (((g + 127) / 255) << 8)  |
                         ((b + 127) / 255);
            }
        }

        {
            Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
            Gdiplus::Graphics g(&canvas);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

            Gdiplus::GraphicsPath bgPath;
            addRoundedRect(bgPath, 0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f, rad);
            g.SetClip(&bgPath);

            float mRad = std::min(10.0f, (float)std::max(6, config->corner_radius - 2));

            Gdiplus::GraphicsPath shPath;
            addRoundedRect(shPath, (float)mX - 1.0f, (float)mY + 2.0f, (float)mW + 2.0f, (float)mH + 2.0f, mRad + 1.0f);
            Gdiplus::SolidBrush shBr(Gdiplus::Color(115, 0, 0, 0));
            g.FillPath(&shBr, &shPath);

            Gdiplus::GraphicsPath mPath;
            addRoundedRect(mPath, (float)mX, (float)mY, (float)mW, (float)mH, mRad);
            COLORREF mCol = isLight ? blendColor(config->bg_color, RGB(0, 0, 0), 12)
                                    : blendColor(config->bg_color, RGB(255, 255, 255), 16);
            Gdiplus::SolidBrush mBg(toGdipColor(mCol, 255));
            g.FillPath(&mBg, &mPath);

            int totalM = static_cast<int>(menu_items.size());
            int visM = std::min(totalM, MENU_MAX_VISIBLE);
            int topM = std::clamp(menu_scroll_top_, 0, std::max(0, totalM - visM));
            bool hasScroll = (totalM > visM);
            float rightPad = hasScroll ? 12.0f : 5.0f;

            if (menu_idx >= topM && menu_idx < topM + visM) {
                float iy = (float)(mY + 5 + (menu_idx - topM) * MENU_ITEM_H);
                Gdiplus::GraphicsPath hPath;
                addRoundedRect(hPath, (float)(mX + 5), iy, (float)mW - 5.0f - rightPad, (float)(MENU_ITEM_H - 2), 6.0f);
                COLORREF hiRowCol = blendColor(mCol, config->accent_color, isLight ? 45 : 72);
                Gdiplus::SolidBrush hBg(toGdipColor(hiRowCol, 255));
                g.FillPath(&hBg, &hPath);
            }

            if (hasScroll) {
                float trX = (float)(mX + mW - 7);
                float trY = (float)(mY + 6);
                float trH = std::max(20.0f, (float)(mH - 12));
                float thH = std::max(18.0f, trH * ((float)visM / (float)totalM));
                float ratio = (float)topM / (float)std::max(1, totalM - visM);
                float thY = trY + ratio * (trH - thH);
                Gdiplus::GraphicsPath sbP;
                addRoundedRect(sbP, trX, thY, 3.5f, thH, 1.7f);
                Gdiplus::SolidBrush sbBr(Gdiplus::Color(165, acR, acG, acB));
                g.FillPath(&sbBr, &sbP);
            }

            Gdiplus::Pen mBorder(Gdiplus::Color(150, acR, acG, acB), 1.0f);
            g.DrawPath(&mBorder, &mPath);
        }

        GdiFlush();
        int rx0 = std::clamp(mX, 0, w);
        int ry0 = std::clamp(mY, 0, h);
        int rx1 = std::clamp(mX + mW, 0, w);
        int ry1 = std::clamp(mY + mH, 0, h);
        int rw = std::max(0, rx1 - rx0);
        int rh = std::max(0, ry1 - ry0);
        std::vector<uint8_t> menuAlpha(static_cast<size_t>(rw) * static_cast<size_t>(rh), 255);
        {
            const uint32_t* px = static_cast<const uint32_t*>(win_buf_bits);
            for (int row = 0; row < rh; ++row) {
                for (int col = 0; col < rw; ++col) {
                    menuAlpha[static_cast<size_t>(row) * rw + col] =
                        static_cast<uint8_t>(px[(ry0 + row) * w + (rx0 + col)] >> 24);
                }
            }
        }

        {
            int savedDC = SaveDC(win_buf_dc);
            SetBkMode(win_buf_dc, TRANSPARENT);
            int totalM = static_cast<int>(menu_items.size());
            int visM = std::min(totalM, MENU_MAX_VISIBLE);
            int topM = std::clamp(menu_scroll_top_, 0, std::max(0, totalM - visM));
            float textW = (float)mW - 11.0f - (totalM > visM ? 15.0f : 9.0f);
            for (int vi = 0; vi < visM; ++vi) {
                int i = topM + vi;
                float iy = (float)(mY + 5 + vi * MENU_ITEM_H);
                drawGdiTextBox(win_buf_dc, gdi_fonts_.menu, fgCol, menu_items[i].label,
                    (float)mX + 11.0f, iy, textW, (float)(MENU_ITEM_H - 2), 0, true, true);
            }
            RestoreDC(win_buf_dc, savedDC);
        }

        GdiFlush();
        {
            uint32_t* px = static_cast<uint32_t*>(win_buf_bits);
            for (int row = 0; row < rh; ++row) {
                for (int col = 0; col < rw; ++col) {
                    uint8_t a = menuAlpha[static_cast<size_t>(row) * rw + col];
                    uint32_t& dst = px[(ry0 + row) * w + (rx0 + col)];
                    if (a == 255) dst |= 0xFF000000u;
                    else if (a == 0) dst = 0;
                    else if ((dst >> 24) == 0) {
                        uint32_t sr = (((dst >> 16) & 0xFF) * a + 127) / 255;
                        uint32_t sg = (((dst >> 8)  & 0xFF) * a + 127) / 255;
                        uint32_t sb = (( dst        & 0xFF) * a + 127) / 255;
                        dst = (static_cast<uint32_t>(a) << 24) | (sr << 16) | (sg << 8) | sb;
                    }
                }
            }
        }
    }

    void renderToBackbuffer(int w, int h) {
        int pad = padOuter();
        int hdrH = current_header_h;
        int hdrTopY = 0;
        float dockY = 0.0f;
        std::vector<float> rowYs;
        std::vector<CatHeader> catHeaders;
        computeLayoutMetrics(h, hdrTopY, dockY, rowYs, catHeaders);

        bool isLight = config->isLightTheme();
        COLORREF fgCol = config->effectiveTextColor();
        COLORREF mutCol = config->effectiveMutedColor();
        COLORREF softMutCol = isLight ? blendColor(mutCol, fgCol, 55) : blendColor(mutCol, fgCol, 70);
        COLORREF softAccCol = isLight ? blendColor(config->accent_color, RGB(0, 0, 0), 55)
                                      : blendColor(config->accent_color, RGB(255, 255, 255), 95);
        COLORREF ghostCol = blendColor(config->bg_color, mutCol, 155);
        COLORREF whiteCol = RGB(248, 250, 255);

        BYTE bgR = GetRValue(config->bg_color), bgG = GetGValue(config->bg_color), bgB = GetBValue(config->bg_color);
        BYTE acR = GetRValue(config->accent_color), acG = GetGValue(config->accent_color), acB = GetBValue(config->accent_color);
        float rad = std::min((float)config->corner_radius, (float)std::min(w, h) * 0.48f);

        float fInput = (float)config->font_size;
        float fTitle = std::max(12.0f, fInput - 1.5f);
        float fSub   = std::max(10.5f, fInput - 4.0f);
        gdi_fonts_.ensure(config->font_family, config->font_size);

        float lineH = fInput * 1.38f;
        float hdrCenterY = (float)hdrTopY + hdrH * 0.5f;
        float textY = hdrCenterY - (fInput * 0.62f);

        bool hasChip = active_chip.has_value();
        bool showSearchIcon = config->show_search_icon && !(hasChip && config->chip_replaces_search_icon);
        float cursorX = showSearchIcon ? 50.0f : (float)(pad + 10);
        float chipX = cursorX, chipY = 0.0f, chipW = 0.0f, chipH = 26.0f;

        if (hasChip) {
            chipW = std::round(measureGdiTextW(win_buf_dc, gdi_fonts_.chip, active_chip->label)) + 20.0f;
            chipY = (float)hdrTopY + (hdrH - chipH) * 0.5f;
            cursorX += chipW + 10.0f;
        }

        gear_rect = { 0, 0, 0, 0 };
        float rightAnchor = (float)w - (float)pad - 4.0f;
        if (config->show_settings_icon) {
            gear_rect = { w - 44, (int)(hdrCenterY - 15), w - 14, (int)(hdrCenterY + 15) };
            rightAnchor = (float)gear_rect.left - 6.0f;
        }
        float availW = std::max(100.0f, rightAnchor - cursorX);
        float inputClipTop = (float)hdrTopY + 4.0f;
        float inputClipBot = (float)(hdrTopY + hdrH) - 4.0f;

        float inputScrollX = 0.0f;
        if (!input_text.empty()) {
            float caretRawX = measureDeterministic(input_text.substr(0, std::min(caret_pos, input_text.size())));
            float fullRawW = measureDeterministic(input_text);
            float maxScrollX = std::max(0.0f, fullRawW - availW + 12.0f);
            if (caretRawX - input_scroll_x_ > availW - 10.0f) {
                input_scroll_x_ = caretRawX - (availW - 10.0f);
            } else if (caretRawX - input_scroll_x_ < 0.0f) {
                input_scroll_x_ = caretRawX;
            }
            input_scroll_x_ = std::clamp(input_scroll_x_, 0.0f, maxScrollX);
            inputScrollX = input_scroll_x_;
        } else {
            input_scroll_x_ = 0.0f;
        }

        bool dockVis = isQuickDockVisible();
        if (dockVis) {
            float dx = (float)(pad + 4);
            float dChipH = 30.0f;
            for (int i = 0; i < (int)dock_actions.size(); ++i) {
                auto& act = dock_actions[i];
                bool iconOnly = (config->dock_style == 2);
                float dChipW = 34.0f;
                if (!iconOnly) {
                    float lw = measureGdiTextW(win_buf_dc, gdi_fonts_.dock, act.label);
                    dChipW = std::round(lw) + 38.0f;
                }
                if (dx + dChipW > (float)w - (float)(pad + 4)) {
                    act.rc = { 0, 0, 0, 0 };
                    continue;
                }
                act.rc = { (LONG)dx, (LONG)dockY, (LONG)(dx + dChipW), (LONG)(dockY + dChipH) };
                dx += dChipW + 8.0f;
            }
        }

        struct RowDrawMeta {
            float leftCursor = 0.0f;
            float numX = 0.0f;
            bool hasNum = false;
            float rightMargin = 12.0f;
            float rightLabelW = 0.0f;
            std::wstring rightText;
            float textMaxW = 70.0f;
            bool showTwoLines = false;
            bool sel = false;
            Gdiplus::RectF box;
        };
        std::vector<RowDrawMeta> rowMeta;
        row_rects.clear();
        list_scroll_track_ = { 0, 0, 0, 0 };

        float iconSz = (float)std::clamp(config->icon_size, 12, 22);
        bool showIcons = (config->icon_mode != 3);
        bool listScrollable = ((int)results.size() > maxVisibleListRows());
        int visListStart = listScrollable ? std::clamp(list_scroll_top_, 0, std::max(0, (int)results.size() - maxVisibleListRows())) : 0;
        int visListEnd = std::min<int>((int)results.size(), visListStart + visibleListCount());

        if (!results.empty() && !rowYs.empty()) {
            int rowH = config->row_height;
            float rowLeft = (float)pad;
            float scrollReserve = listScrollable ? 10.0f : 0.0f;
            float rowW = std::max(120.0f, (float)w - (float)(pad * 2) - scrollReserve);
            rowMeta.resize(results.size());

            for (int i = visListStart; i < visListEnd; ++i) {
                const auto& item = results[i];
                auto& rm = rowMeta[i];
                rm.box = Gdiplus::RectF(rowLeft, rowYs[i], rowW, (float)rowH);
                row_rects.push_back({ i, { (LONG)rm.box.X, (LONG)rm.box.Y, (LONG)(rm.box.X + rm.box.Width), (LONG)(rm.box.Y + rm.box.Height) } });
                rm.sel = (i == selected_idx);

                float lx = rm.box.X + 12.0f;
                if (config->show_quick_numbers && (i - visListStart) < 9) {
                    rm.hasNum = true;
                    rm.numX = lx;
                    lx += 20.0f;
                }
                if (showIcons) lx += iconSz + 12.0f;
                rm.leftCursor = lx;

                if (config->show_type_labels) rm.rightText = LineIcons::friendlyTypeLabel(item.category, item.badge);
                rm.rightMargin = (rm.sel && config->show_selection_arrow) ? 32.0f : 12.0f;
                if (!rm.rightText.empty()) {
                    float rw = measureGdiTextW(win_buf_dc, gdi_fonts_.meta, rm.rightText);
                    rm.rightLabelW = std::min(165.0f, std::round(rw) + 8.0f);
                }
                rm.textMaxW = std::max(70.0f, rm.box.X + rm.box.Width - rm.leftCursor - rm.rightMargin - rm.rightLabelW - 10.0f);
                rm.showTwoLines = (config->show_subtitles && !item.subtitle.empty());
            }
        }

        int mX = 0, mY = 0, mW = MENU_W, mH = 0;
        if (menu_open && !menu_items.empty()) {
            mH = std::min<int>((int)menu_items.size(), MENU_MAX_VISIBLE) * MENU_ITEM_H + 10;
            mX = w - mW - pad - 4;
            mY = isInputAtBottom() ? std::max(4, hdrTopY - mH - 8) : (hdrH + 8);
            for (const auto& rr : row_rects) {
                if (rr.result_idx == selected_idx) { mY = rr.rc.top; break; }
            }
            mY = std::clamp(mY, 4, std::max(4, h - mH - 8));
            menu_box = { mX, mY, mX + mW, mY + mH };
        }

        memset(win_buf_bits, 0, static_cast<size_t>(w) * static_cast<size_t>(h) * 4);

        // ==================== PASS A: GDI+ SURFACES, PILLS & ICONS ====================
        float caretDrawX = cursorX;
        bool focusCharActive = (config->caret_style == 4 && !hasSelection() && caret_pos > 0 && !menu_open);

        {
            Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
            Gdiplus::Graphics g(&canvas);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

            Gdiplus::GraphicsPath bgPath;
            addRoundedRect(bgPath, 0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f, rad);
            Gdiplus::SolidBrush bgBrush(Gdiplus::Color(255, bgR, bgG, bgB));
            g.FillPath(&bgBrush, &bgPath);
            g.SetClip(&bgPath);

            if (showSearchIcon) {
                LineIcons::draw(g, LineIcons::IconKind::Search, 20.0f, hdrCenterY - 9.0f, 18.0f,
                    Gdiplus::Color(235, acR, acG, acB), 1.7f);
            }

            if (config->show_settings_icon) {
                float gx = (float)gear_rect.left + ((float)(gear_rect.right - gear_rect.left) - 17.0f) * 0.5f;
                LineIcons::draw(g, LineIcons::IconKind::Gear, gx, hdrCenterY - 8.5f, 17.0f,
                    toGdipColor(mutCol, 215), 1.45f);
            }

            if (hasChip) {
                BYTE cr = GetRValue(active_chip->color), cg = GetGValue(active_chip->color), cb = GetBValue(active_chip->color);
                if (config->chip_style == 0) {
                    Gdiplus::GraphicsPath chipPath;
                    addRoundedRect(chipPath, chipX, chipY, chipW, chipH, 8.0f);
                    Gdiplus::SolidBrush chipBg(Gdiplus::Color(230, cr, cg, cb));
                    g.FillPath(&chipBg, &chipPath);
                } else if (config->chip_style == 1) {
                    Gdiplus::GraphicsPath chipPath;
                    addRoundedRect(chipPath, chipX, chipY, chipW, chipH, 8.0f);
                    Gdiplus::SolidBrush chipBg(Gdiplus::Color(48, cr, cg, cb));
                    Gdiplus::Pen chipPen(Gdiplus::Color(115, cr, cg, cb), 1.0f);
                    g.FillPath(&chipBg, &chipPath);
                    g.DrawPath(&chipPen, &chipPath);
                } else if (config->chip_style == 2) {
                    Gdiplus::GraphicsPath chipPath;
                    addRoundedRect(chipPath, chipX, chipY, chipW, chipH, 8.0f);
                    Gdiplus::Pen chipPen(Gdiplus::Color(175, cr, cg, cb), 1.2f);
                    g.DrawPath(&chipPen, &chipPath);
                }
            }

            Gdiplus::GraphicsState inpSt = g.Save();
            g.SetClip(Gdiplus::RectF(cursorX - 2.0f, inputClipTop, availW + 6.0f, std::max(10.0f, inputClipBot - inputClipTop)),
                      Gdiplus::CombineModeIntersect);
            if (!input_text.empty()) {
                size_t sA = selStart(), sB = selEnd();
                if (sA != sB) {
                    float x1 = cursorX - inputScrollX + measureDeterministic(input_text.substr(0, sA));
                    float x2 = cursorX - inputScrollX + measureDeterministic(input_text.substr(0, sB));
                    Gdiplus::SolidBrush selFill(Gdiplus::Color(105, acR, acG, acB));
                    g.FillRectangle(&selFill, x1, textY, std::max(2.0f, x2 - x1), fInput * 1.28f);
                }
                float cx = cursorX - inputScrollX;
                for (size_t j = 0; j < input_text.size(); ++j) {
                    wchar_t ch = input_text[j];
                    float cw = getCharAdvance(ch);
                    if (j == caret_pos) caretDrawX = cx;
                    bool isFocusGlyph = (focusCharActive && j == caret_pos - 1);
                    if (isFocusGlyph) {
                        if (ch == L' ') {
                            Gdiplus::SolidBrush spBr(Gdiplus::Color(185, acR, acG, acB));
                            g.FillRectangle(&spBr, cx + 0.5f, textY + fInput * 1.06f, std::max(5.0f, cw), 2.5f);
                        }
                        cx += cw + 2.2f;
                    } else {
                        cx += cw;
                    }
                }
                if (caret_pos == input_text.size()) caretDrawX = cx;
            }
            if (!focusCharActive) {
                drawStandardCaret(g, caretDrawX, textY, lineH, acR, acG, acB);
            }
            g.Restore(inpSt);

            bool hasBody = dockVis || !results.empty();
            if (hasBody && config->header_divider > 0) {
                float divY = isInputAtBottom() ? (float)hdrTopY : (float)hdrH;
                float inset = (config->header_divider == 2) ? 0.0f : (float)(pad + 4);
                Gdiplus::Pen divPen(Gdiplus::Color(isLight ? 26 : 24,
                    isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                g.DrawLine(&divPen, inset, divY, (float)w - inset, divY);
            }

            if (dockVis) {
                bool keyboardOnDock = input_text.empty() && results.empty();
                for (int i = 0; i < (int)dock_actions.size(); ++i) {
                    const auto& act = dock_actions[i];
                    if (act.rc.right <= act.rc.left) continue;
                    float dx = (float)act.rc.left;
                    float dy = (float)act.rc.top;
                    float cw = (float)(act.rc.right - act.rc.left);
                    float ch = (float)(act.rc.bottom - act.rc.top);
                    bool active = (keyboardOnDock && i == dock_selected_idx) || (i == dock_hover_idx);
                    bool iconOnly = (config->dock_style == 2);

                    if (config->dock_style != 1) {
                        Gdiplus::GraphicsPath cp;
                        addRoundedRect(cp, dx, dy, cw, ch, 15.0f);
                        if (active) {
                            Gdiplus::SolidBrush cBg(Gdiplus::Color(55, acR, acG, acB));
                            Gdiplus::Pen cPen(Gdiplus::Color(115, acR, acG, acB), 1.0f);
                            g.FillPath(&cBg, &cp);
                            g.DrawPath(&cPen, &cp);
                        } else if (config->dock_style == 0) {
                            Gdiplus::SolidBrush cBg(Gdiplus::Color(14, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                            Gdiplus::Pen cPen(Gdiplus::Color(28, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                            g.FillPath(&cBg, &cp);
                            g.DrawPath(&cPen, &cp);
                        }
                    } else if (active) {
                        Gdiplus::SolidBrush barBr(Gdiplus::Color(220, acR, acG, acB));
                        g.FillRectangle(&barBr, dx + 6.0f, dy + ch - 2.0f, cw - 12.0f, 2.0f);
                    }

                    Gdiplus::Color icCol = active ? Gdiplus::Color(255, acR, acG, acB) : toGdipColor(softMutCol, 225);
                    if (iconOnly) {
                        LineIcons::draw(g, act.icon, dx + (cw - 15.0f) * 0.5f, dy + 7.5f, 15.0f, icCol, 1.45f);
                    } else {
                        LineIcons::draw(g, act.icon, dx + 11.0f, dy + 8.0f, 14.0f, icCol, 1.4f);
                    }
                }
            }

            if (!rowMeta.empty()) {
                int rowH = config->row_height;
                float pillRadius = std::min((float)config->item_radius, (float)rowH * 0.45f);
                float targetPillY = rowYs[std::clamp(selected_idx, 0, (int)rowYs.size() - 1)];
                if (!sel_pill_init || !config->animations || !config->anim_selection) {
                    sel_pill_y = targetPillY;
                    sel_pill_init = true;
                }

                float rowLeft = (float)pad;
                float scrollReserve = listScrollable ? 10.0f : 0.0f;
                float rowW = std::max(120.0f, (float)w - (float)(pad * 2) - scrollReserve);
                Gdiplus::RectF pillBox(rowLeft, sel_pill_y, rowW, (float)rowH);

                if (config->selection_style == 0) {
                    Gdiplus::GraphicsPath selPath;
                    addRoundedRect(selPath, pillBox.X, pillBox.Y, pillBox.Width, pillBox.Height, pillRadius);
                    Gdiplus::SolidBrush selBg(Gdiplus::Color(48, acR, acG, acB));
                    Gdiplus::Pen selBorder(Gdiplus::Color(95, acR, acG, acB), 1.0f);
                    g.FillPath(&selBg, &selPath);
                    g.DrawPath(&selBorder, &selPath);
                } else if (config->selection_style == 1) {
                    Gdiplus::GraphicsPath selPath;
                    addRoundedRect(selPath, pillBox.X, pillBox.Y, pillBox.Width, pillBox.Height, pillRadius);
                    Gdiplus::SolidBrush selBg(Gdiplus::Color(36, acR, acG, acB));
                    g.FillPath(&selBg, &selPath);
                } else if (config->selection_style == 2) {
                    Gdiplus::GraphicsPath selPath;
                    addRoundedRect(selPath, pillBox.X, pillBox.Y, pillBox.Width, pillBox.Height, pillRadius);
                    Gdiplus::Pen selPen(Gdiplus::Color(145, acR, acG, acB), 1.2f);
                    g.DrawPath(&selPen, &selPath);
                } else if (config->selection_style == 3) {
                    Gdiplus::GraphicsPath barPath;
                    addRoundedRect(barPath, pillBox.X + 2.0f, pillBox.Y + 6.0f, 3.5f, pillBox.Height - 12.0f, 1.7f);
                    Gdiplus::SolidBrush barBr(Gdiplus::Color(240, acR, acG, acB));
                    g.FillPath(&barBr, &barPath);
                }

                for (int i = visListStart; i < visListEnd; ++i) {
                    const auto& item = results[i];
                    const auto& rm = rowMeta[i];
                    float icX = rm.box.X + 12.0f + (rm.hasNum ? 20.0f : 0.0f);

                    if (showIcons) {
                        Gdiplus::Color icCol = (config->icon_tint == 1)
                            ? Gdiplus::Color(rm.sel ? 255 : 210, acR, acG, acB)
                            : (rm.sel ? toGdipColor(fgCol, 255) : toGdipColor(softMutCol, 210));
                        LineIcons::drawForItem(g, *config, item.category, item.badge, item.title, item.shell_path,
                            icX, rm.box.Y + ((float)rowH - iconSz) * 0.5f, iconSz, icCol, 1.45f, false);
                    }

                    if (rm.sel && config->show_selection_arrow) {
                        LineIcons::draw(g, LineIcons::IconKind::ArrowRight,
                            rm.box.X + rm.box.Width - 26.0f, rm.box.Y + ((float)rowH - 13.0f) * 0.5f,
                            13.0f, Gdiplus::Color(225, acR, acG, acB), 1.5f);
                    }
                }

                if (listScrollable && visListEnd > visListStart) {
                    float minY = rowYs[visListStart];
                    float maxY = rowYs[visListEnd - 1];
                    if (minY > maxY) std::swap(minY, maxY);
                    float trackX = (float)w - (float)pad - 3.0f;
                    float trackY = minY + 2.0f;
                    float trackH = std::max(32.0f, (maxY + (float)rowH) - minY - 4.0f);
                    list_scroll_track_ = { (LONG)(trackX - 8.0f), (LONG)trackY, (LONG)(trackX + 10.0f), (LONG)(trackY + trackH) };

                    float totalCnt = static_cast<float>(results.size());
                    float visCnt = static_cast<float>(visListEnd - visListStart);
                    float maxTopF = std::max(1.0f, totalCnt - visCnt);
                    float thumbH = std::max(24.0f, trackH * (visCnt / totalCnt));
                    float ratio = std::clamp(static_cast<float>(visListStart) / maxTopF, 0.0f, 1.0f);
                    if (isInputAtBottom()) ratio = 1.0f - ratio;
                    float thumbY = trackY + ratio * (trackH - thumbH);

                    Gdiplus::SolidBrush thumbBr(Gdiplus::Color(dragging_list_scrollbar_ ? 225 : 135, acR, acG, acB));
                    Gdiplus::GraphicsPath tp;
                    addRoundedRect(tp, trackX, thumbY, 4.0f, thumbH, 2.0f);
                    g.FillPath(&thumbBr, &tp);
                }
            }
        }

        GdiFlush();
        size_t totalPx = static_cast<size_t>(w) * static_cast<size_t>(h);
        alpha_mask_.resize(totalPx);
        {
            const uint32_t* px = static_cast<const uint32_t*>(win_buf_bits);
            for (size_t i = 0; i < totalPx; ++i) {
                alpha_mask_[i] = static_cast<uint8_t>(px[i] >> 24);
            }
        }

        // ==================== PASS B: UNIFORM NATIVE GDI CLEARTYPE TEXT ====================
        {
            int savedDC = SaveDC(win_buf_dc);
            SetBkMode(win_buf_dc, TRANSPARENT);

            if (hasChip) {
                COLORREF chipTxt = (config->chip_style == 0) ? whiteCol : active_chip->color;
                drawGdiTextBox(win_buf_dc, gdi_fonts_.chip, chipTxt, active_chip->label,
                    chipX, chipY, chipW, chipH, 1, true, false);
            }

            if (input_text.empty() && !hasChip) {
                if (config->show_placeholder) {
                    std::wstring ph = config->placeholder_text.empty()
                        ? L"Search apps, files, or web..."
                        : config->placeholder_text;
                    drawGdiTextBox(win_buf_dc, gdi_fonts_.input, mutCol, ph,
                        cursorX, textY, availW, lineH, 0, false, true);
                }
            } else {
                int savedClipDC = SaveDC(win_buf_dc);
                IntersectClipRect(win_buf_dc,
                    static_cast<int>(std::floor(cursorX - 2.0f)),
                    static_cast<int>(std::floor(inputClipTop)),
                    static_cast<int>(std::ceil(cursorX + availW + 4.0f)),
                    static_cast<int>(std::ceil(inputClipBot)));
                HGDIOBJ oldF = SelectObject(win_buf_dc, gdi_fonts_.input);
                float cx = cursorX - inputScrollX;
                for (size_t j = 0; j < input_text.size(); ++j) {
                    wchar_t ch = input_text[j];
                    float cw = getCharAdvance(ch);
                    bool isFocusGlyph = (focusCharActive && j == caret_pos - 1);
                    if (isFocusGlyph) {
                        if (ch != L' ' && cx + cw >= cursorX - 4.0f && cx <= cursorX + availW + 4.0f) {
                            SelectObject(win_buf_dc, gdi_fonts_.focusChar);
                            SetTextColor(win_buf_dc, config->accent_color);
                            TextOutW(win_buf_dc, static_cast<int>(std::round(cx - 0.5f)),
                                static_cast<int>(std::round(textY - 2.6f)), &ch, 1);
                            SelectObject(win_buf_dc, gdi_fonts_.input);
                        }
                        cx += cw + 2.2f;
                    } else {
                        if (ch != L' ' && cx + cw >= cursorX - 4.0f && cx <= cursorX + availW + 4.0f) {
                            SetTextColor(win_buf_dc, fgCol);
                            TextOutW(win_buf_dc, static_cast<int>(std::round(cx)),
                                static_cast<int>(std::round(textY)), &ch, 1);
                        }
                        cx += cw;
                    }
                }
                SelectObject(win_buf_dc, oldF);
                RestoreDC(win_buf_dc, savedClipDC);

                if (!current_ghost.empty() && caret_pos == input_text.size() && !hasSelection() && config->show_placeholder) {
                    float ghostW = measureDeterministic(current_ghost);
                    if ((caretDrawX - cursorX) + ghostW <= availW) {
                        drawGdiTextBox(win_buf_dc, gdi_fonts_.input, ghostCol, current_ghost,
                            caretDrawX, textY, availW - (caretDrawX - cursorX), lineH, 0, false, false);
                    }
                }
            }

            if (dockVis && config->dock_style != 2) {
                for (const auto& act : dock_actions) {
                    if (act.rc.right <= act.rc.left) continue;
                    drawGdiTextBox(win_buf_dc, gdi_fonts_.dock, fgCol, act.label,
                        (float)act.rc.left + 29.0f, (float)act.rc.top,
                        (float)(act.rc.right - act.rc.left) - 34.0f,
                        (float)(act.rc.bottom - act.rc.top), 0, true, false);
                }
            }

            if (!rowMeta.empty()) {
                for (const auto& ch : catHeaders) {
                    std::wstring catUpper = ch.label;
                    for (auto& c : catUpper) c = (wchar_t)towupper(c);
                    drawGdiTextBox(win_buf_dc, gdi_fonts_.cat, mutCol, catUpper,
                        (float)(pad + 10), ch.y, (float)(w - pad * 2 - 20), 18.0f, 0, false, true);
                }

                for (int i = visListStart; i < visListEnd; ++i) {
                    const auto& item = results[i];
                    const auto& rm = rowMeta[i];

                    if (rm.hasNum) {
                        drawGdiTextBox(win_buf_dc, gdi_fonts_.meta, mutCol, std::to_wstring((i - visListStart) + 1),
                            rm.numX, rm.box.Y, 16.0f, rm.box.Height, 2, true, false);
                    }
                    if (!rm.rightText.empty()) {
                        drawGdiTextBox(win_buf_dc, gdi_fonts_.meta, rm.sel ? softMutCol : mutCol, rm.rightText,
                            rm.box.X + rm.box.Width - rm.rightMargin - rm.rightLabelW, rm.box.Y,
                            rm.rightLabelW, rm.box.Height, 2, true, true);
                    }

                    COLORREF rowFg = (rm.sel && config->selection_style == 4) ? softAccCol : fgCol;
                    if (!rm.showTwoLines) {
                        drawTitleWithMatchGdi(win_buf_dc, gdi_fonts_.title, item.title,
                            rm.leftCursor, rm.box.Y, rm.textMaxW, rm.box.Height,
                            true, isLight, rowFg, config->accent_color);
                    } else {
                        drawTitleWithMatchGdi(win_buf_dc, gdi_fonts_.title, item.title,
                            rm.leftCursor, rm.box.Y + rm.box.Height * 0.11f,
                            rm.textMaxW, fTitle * 1.35f, false, isLight, rowFg, config->accent_color);
                        drawGdiTextBox(win_buf_dc, gdi_fonts_.sub, mutCol, item.subtitle,
                            rm.leftCursor, rm.box.Y + rm.box.Height * 0.54f,
                            rm.textMaxW, fSub * 1.35f, 0, false, true);
                    }
                }
            }

            RestoreDC(win_buf_dc, savedDC);
        }

        restoreAlphaAfterGdi(w, h);

        if (menu_open && !menu_items.empty()) {
            renderMenuOverlay(w, h, rad, mX, mY, mW, mH, isLight, fgCol, acR, acG, acB);
        }

        {
            Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
            Gdiplus::Graphics g(&canvas);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
            drawOuterBorder(g, w, h, rad, isLight, acR, acG, acB);
        }
    }

    int hitTestRow(POINT pt) const {
        for (const auto& rr : row_rects) {
            if (PtInRect(&rr.rc, pt)) return rr.result_idx;
        }
        return -1;
    }

    int hitTestDock(POINT pt) const {
        if (!isQuickDockVisible()) return -1;
        for (int i = 0; i < (int)dock_actions.size(); ++i) {
            if (PtInRect(&dock_actions[i].rc, pt)) return i;
        }
        return -1;
    }

    int hitTestMenu(POINT pt) const {
        if (!menu_open || !PtInRect(&menu_box, pt)) return -1;
        int totalM = static_cast<int>(menu_items.size());
        int visM = std::min(totalM, MENU_MAX_VISIBLE);
        int topM = std::clamp(menu_scroll_top_, 0, std::max(0, totalM - visM));
        int rel = (pt.y - (menu_box.top + 5)) / MENU_ITEM_H;
        if (rel >= 0 && rel < visM && (topM + rel) < totalM) return topM + rel;
        return -1;
    }

    static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        PaletteWindow* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = reinterpret_cast<PaletteWindow*>(cs->lpCreateParams);
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<PaletteWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        }
        if (!self) return DefWindowProcW(h, msg, wp, lp);

        switch (msg) {
        case WM_WINDOWPOSCHANGING: {
            auto* pos = reinterpret_cast<WINDOWPOS*>(lp);
            if (pos && self->is_visible && !(pos->flags & SWP_NOZORDER)) {
                if (pos->hwndInsertAfter != HWND_TOPMOST) pos->hwndInsertAfter = HWND_TOPMOST;
            }
            break;
        }

        case WM_REBIND_HOTKEY:
            if (HWND host = FindWindowW(L"QuickPaletteHostClass", nullptr)) {
                PostMessageW(host, WM_REBIND_HOTKEY, wp, lp);
            }
            return 0;

        case WM_ICON_READY:
            if (self->is_visible) self->presentLayered();
            return 0;

        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            if (self->menu_open && (int)self->menu_items.size() > MENU_MAX_VISIBLE) {
                int maxTop = static_cast<int>(self->menu_items.size()) - MENU_MAX_VISIBLE;
                self->menu_scroll_top_ = std::clamp(self->menu_scroll_top_ + (delta > 0 ? -2 : 2), 0, maxTop);
                self->presentLayered();
                return 0;
            }
            self->scrollListByWheel(delta);
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(h, &ps);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;

        case WM_DESTROY:
            self->stopAnimTimer();
            self->cancelPendingQuery();
            KillTimer(h, TIMER_CARET);
            self->gdi_fonts_.destroy();
            return 0;

        case WM_TIMER:
            if (wp == TIMER_QUERY) {
                self->updateQuery();
                return 0;
            }
            if (wp == TIMER_ANIM) {
                bool changed = false;
                bool stillActive = false;
                float prevH = self->current_height;

                if (self->config->animations && self->config->anim_height) {
                    float hRate = self->animLerpFactor(0.38f);
                    if (std::abs(self->current_height - self->target_height) > 0.6f) {
                        self->current_height += (self->target_height - self->current_height) * hRate;
                        changed = true;
                        stillActive = true;
                    } else if (self->current_height != self->target_height) {
                        self->current_height = self->target_height;
                        changed = true;
                    }
                } else if (self->current_height != self->target_height) {
                    self->current_height = self->target_height;
                    changed = true;
                }

                if (self->sel_pill_init && self->isInputAtBottom() && self->current_height != prevH) {
                    self->sel_pill_y += (self->current_height - prevH);
                }

                float targetAlpha = (float)self->config->opacity;
                if (self->current_alpha < targetAlpha) {
                    if (self->config->animations && self->config->anim_fade) {
                        float aStep = 28.0f * self->animLerpFactor(1.4f);
                        self->current_alpha = std::min(targetAlpha, self->current_alpha + aStep);
                        if (self->current_alpha < targetAlpha) stillActive = true;
                    } else {
                        self->current_alpha = targetAlpha;
                    }
                    changed = true;
                }

                if (self->sel_pill_init && !self->results.empty()) {
                    int idx = std::clamp(self->selected_idx, 0, (int)self->results.size() - 1);
                    int hdrTop = 0; float dY = 0.0f;
                    std::vector<float> rYs;
                    std::vector<CatHeader> chs;
                    self->computeLayoutMetrics((int)std::round(self->current_height), hdrTop, dY, rYs, chs);
                    float desiredY = (idx < (int)rYs.size() && rYs[idx] > -1000.0f) ? rYs[idx] : self->sel_pill_y;

                    if (std::abs(self->sel_pill_y - desiredY) > 0.4f) {
                        if (self->config->animations && self->config->anim_selection) {
                            self->sel_pill_y += (desiredY - self->sel_pill_y) * self->animLerpFactor(0.45f);
                            stillActive = true;
                        } else {
                            self->sel_pill_y = desiredY;
                        }
                        changed = true;
                    } else if (self->sel_pill_y != desiredY) {
                        self->sel_pill_y = desiredY;
                        changed = true;
                    }
                }

                if (changed) self->presentLayered();
                if (!stillActive) self->stopAnimTimer();
            } else if (wp == TIMER_CARET) {
                bool focusCharActive = (self->config->caret_style == 4 && !self->hasSelection() && self->caret_pos > 0);
                if (self->config->caret_blink && !focusCharActive) {
                    self->caret_visible = !self->caret_visible;
                    self->presentLayered();
                }
            }
            return 0;

        case WM_KEYDOWN: {
            self->caret_visible = true;
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;

            if (self->menu_open) {
                if (wp == VK_ESCAPE || wp == VK_LEFT) {
                    self->menu_open = false;
                    self->recalcTargetHeight();
                    self->presentLayered();
                    return 0;
                }
                if (wp == VK_DOWN) {
                    self->menu_idx = (self->menu_idx + 1) % (int)self->menu_items.size();
                    self->ensureMenuSelectionVisible();
                    self->presentLayered();
                    return 0;
                }
                if (wp == VK_UP) {
                    self->menu_idx = (self->menu_idx - 1 + (int)self->menu_items.size()) % (int)self->menu_items.size();
                    self->ensureMenuSelectionVisible();
                    self->presentLayered();
                    return 0;
                }
                if (wp == VK_RETURN || wp == VK_RIGHT) {
                    self->executeMenuAction();
                    return 0;
                }
                return 0;
            }

            if (ctrl && wp == VK_OEM_COMMA) {
                self->openSettingsDirectly();
                return 0;
            }

            if (alt && self->config->show_quick_numbers) {
                self->flushPendingQuery();
                if (!self->results.empty()) {
                    int digit = -1;
                    if (wp >= '1' && wp <= '9') digit = (int)(wp - '1');
                    else if (wp >= VK_NUMPAD1 && wp <= VK_NUMPAD9) digit = (int)(wp - VK_NUMPAD1);
                    if (digit >= 0 && digit < (int)self->results.size()) {
                        self->selected_idx = digit;
                        self->executeSelected();
                        return 0;
                    }
                }
            }

            if (wp == VK_ESCAPE) {
                if (self->rename_mode) {
                    self->rename_mode = false;
                    self->active_chip.reset();
                    self->input_text.clear();
                    self->caret_pos = self->sel_anchor = 0;
                    self->updateQuery();
                } else {
                    self->hide();
                }
                return 0;
            }

            if (wp == VK_RETURN) {
                self->executeSelected();
                return 0;
            }

            if (ctrl && wp == 'A') {
                self->sel_anchor = 0;
                self->caret_pos = self->input_text.size();
                self->presentLayered();
                return 0;
            }
            if (ctrl && wp == 'C') {
                if (self->hasSelection()) {
                    size_t a = self->selStart(), b = self->selEnd();
                    ShellUtils::copyTextToClipboard(h, self->input_text.substr(a, b - a));
                }
                return 0;
            }
            if (ctrl && wp == 'X') {
                if (self->hasSelection()) {
                    size_t a = self->selStart(), b = self->selEnd();
                    ShellUtils::copyTextToClipboard(h, self->input_text.substr(a, b - a));
                    self->deleteSelection();
                    self->onInputEdited();
                }
                return 0;
            }
            if (ctrl && wp == 'V') {
                if (OpenClipboard(h)) {
                    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
                    if (hData) {
                        wchar_t* psz = static_cast<wchar_t*>(GlobalLock(hData));
                        if (psz) { self->insertTextAtCaret(psz); GlobalUnlock(hData); }
                    }
                    CloseClipboard();
                    self->onInputEdited();
                }
                return 0;
            }

            if (self->isQuickDockVisible() && self->input_text.empty() && self->results.empty()) {
                int nDock = (int)self->dock_actions.size();
                if (nDock > 0 && wp == VK_LEFT) {
                    self->dock_selected_idx = (self->dock_selected_idx - 1 + nDock) % nDock;
                    self->presentLayered();
                    return 0;
                }
                if (nDock > 0 && wp == VK_RIGHT) {
                    self->dock_selected_idx = (self->dock_selected_idx + 1) % nDock;
                    self->presentLayered();
                    return 0;
                }
            }

            if (wp == VK_LEFT) {
                if (!shift && self->hasSelection()) {
                    self->caret_pos = self->sel_anchor = self->selStart();
                } else if (self->caret_pos > 0) {
                    self->caret_pos = ctrl ? self->findPrevWordBoundary(self->caret_pos) : (self->caret_pos - 1);
                    if (!shift) self->sel_anchor = self->caret_pos;
                }
                self->presentLayered();
                return 0;
            }
            if (wp == VK_RIGHT) {
                if (!ctrl && !shift && !self->hasSelection() && self->caret_pos == self->input_text.size() && !self->rename_mode) {
                    self->flushPendingQuery();
                    if (!self->results.empty()) {
                        self->openThemedContextMenu(self->selected_idx);
                        return 0;
                    }
                }
                if (!shift && self->hasSelection()) {
                    self->caret_pos = self->sel_anchor = self->selEnd();
                } else if (self->caret_pos < self->input_text.size()) {
                    self->caret_pos = ctrl ? self->findNextWordBoundary(self->caret_pos) : (self->caret_pos + 1);
                    if (!shift) self->sel_anchor = self->caret_pos;
                }
                self->presentLayered();
                return 0;
            }
            if (wp == VK_HOME) {
                self->caret_pos = 0;
                if (!shift) self->sel_anchor = 0;
                self->presentLayered();
                return 0;
            }
            if (wp == VK_END) {
                self->caret_pos = self->input_text.size();
                if (!shift) self->sel_anchor = self->caret_pos;
                self->presentLayered();
                return 0;
            }
            if (wp == VK_DELETE) {
                if (self->hasSelection()) {
                    self->deleteSelection();
                    self->onInputEdited();
                } else if (ctrl && self->deleteNextWord()) {
                    self->onInputEdited();
                } else if (self->caret_pos < self->input_text.size()) {
                    self->input_text.erase(self->caret_pos, 1);
                    self->onInputEdited();
                }
                return 0;
            }

            if (wp == VK_DOWN || wp == VK_NEXT || wp == VK_UP || wp == VK_PRIOR) {
                bool isDown = (wp == VK_DOWN || wp == VK_NEXT);
                self->flushPendingQuery();
                if (!self->results.empty()) {
                    int stepAmt = (wp == VK_NEXT || wp == VK_PRIOR) ? std::max(1, self->maxVisibleListRows() - 1) : 1;
                    int dir = isDown ? stepAmt : -stepAmt;
                    if (self->isInputAtBottom()) dir = -dir;
                    int n = (int)self->results.size();
                    if (stepAmt == 1) self->selected_idx = (self->selected_idx + dir + n) % n;
                    else self->selected_idx = std::clamp(self->selected_idx + dir, 0, n - 1);
                    bool scrolled = self->ensureSelectedVisible();
                    if (scrolled || !self->config->animations || !self->config->anim_selection) {
                        int hdrTop = 0; float dY = 0.0f; std::vector<float> rYs; std::vector<CatHeader> chs;
                        self->computeLayoutMetrics((int)std::round(self->current_height), hdrTop, dY, rYs, chs);
                        if (self->selected_idx < (int)rYs.size()) self->sel_pill_y = rYs[self->selected_idx];
                    } else {
                        self->ensureAnimTimer();
                    }
                    self->presentLayered();
                }
                return 0;
            }
            if (wp == VK_TAB) {
                self->flushPendingQuery();
                if (!self->current_ghost.empty()) {
                    self->caret_pos = self->sel_anchor = self->input_text.size();
                    self->insertTextAtCaret(self->current_ghost);
                    self->updateQuery();
                } else if (!self->results.empty()) {
                    int n = (int)self->results.size();
                    self->selected_idx = shift ? (self->selected_idx - 1 + n) % n : (self->selected_idx + 1) % n;
                    bool scrolled = self->ensureSelectedVisible();
                    if (scrolled) {
                        int hdrTop = 0; float dY = 0.0f; std::vector<float> rYs; std::vector<CatHeader> chs;
                        self->computeLayoutMetrics((int)std::round(self->current_height), hdrTop, dY, rYs, chs);
                        if (self->selected_idx < (int)rYs.size()) self->sel_pill_y = rYs[self->selected_idx];
                    } else if (self->config->animations && self->config->anim_selection) {
                        self->ensureAnimTimer();
                    }
                    self->presentLayered();
                }
                return 0;
            }
            return 0;
        }

        case WM_CHAR:
            if (self->menu_open) return 0;
            self->caret_visible = true;
            if (wp == 0x7F) {
                if (self->deletePreviousWord()) self->onInputEdited();
                return 0;
            }
            if (wp == VK_BACK) {
                if (self->hasSelection()) {
                    self->deleteSelection();
                    self->onInputEdited();
                } else if (self->caret_pos > 0) {
                    if (GetKeyState(VK_CONTROL) & 0x8000) self->deletePreviousWord();
                    else {
                        self->input_text.erase(self->caret_pos - 1, 1);
                        self->caret_pos--;
                        self->sel_anchor = self->caret_pos;
                    }
                    self->onInputEdited();
                } else if (self->direct_chip_mode_ && self->active_chip.has_value() && !self->rename_mode) {
                    self->hide();
                } else if (self->active_chip.has_value() && !self->rename_mode) {
                    self->active_chip.reset();
                    self->direct_chip_mode_ = false;
                    self->updateQuery();
                } else if (!self->rename_mode) {
                    if ((lp & (1 << 30)) == 0) self->hide();
                }
                return 0;
            }
            if (wp == VK_SPACE && !self->rename_mode && !self->active_chip.has_value()
                && !self->input_text.empty() && self->caret_pos == self->input_text.size()
                && self->input_text.find(L' ') == std::wstring::npos) {
                std::wstring trig = toLower(self->input_text);
                for (auto& p : *self->plugins) {
                    if (p->matchChip(trig).has_value()) {
                        self->activateChipInternal(trig);
                        return 0;
                    }
                }
            }
            if (wp >= 32 && wp != 127) {
                self->insertTextAtCaret(std::wstring(1, (wchar_t)wp));
                self->onInputEdited();
            }
            return 0;

        case WM_LBUTTONDOWN: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            if (self->menu_open) {
                int mIdx = self->hitTestMenu(pt);
                if (mIdx >= 0) {
                    self->menu_idx = mIdx;
                    self->executeMenuAction();
                } else {
                    self->menu_open = false;
                    self->recalcTargetHeight();
                    self->presentLayered();
                }
                return 0;
            }

            if (self->config->show_settings_icon && PtInRect(&self->gear_rect, pt)) {
                self->openSettingsDirectly();
                return 0;
            }

            int dIdx = self->hitTestDock(pt);
            if (dIdx >= 0 && dIdx < (int)self->dock_actions.size()) {
                auto fn = self->dock_actions[dIdx].fn;
                if (fn) fn();
                return 0;
            }

            if (self->isListScrollable() && PtInRect(&self->list_scroll_track_, pt)) {
                self->dragging_list_scrollbar_ = true;
                SetCapture(h);
                self->scrollListFromTrackY(pt.y);
                return 0;
            }

            int idx = self->hitTestRow(pt);
            if (idx >= 0) {
                self->selected_idx = idx;
                self->dragging_candidate = true;
                self->drag_start_pt = pt;
                self->drag_item_idx = idx;
                SetCapture(h);
                self->presentLayered();
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            if (self->dragging_list_scrollbar_) {
                self->scrollListFromTrackY(pt.y);
                return 0;
            }
            if (self->menu_open) {
                int mIdx = self->hitTestMenu(pt);
                if (mIdx >= 0 && mIdx != self->menu_idx) {
                    self->menu_idx = mIdx;
                    self->presentLayered();
                }
                return 0;
            }
            int dIdx = self->hitTestDock(pt);
            if (dIdx != self->dock_hover_idx) {
                self->dock_hover_idx = dIdx;
                self->presentLayered();
            }
            if (self->dragging_candidate && self->drag_item_idx >= 0 && self->drag_item_idx < (int)self->results.size()) {
                if (std::abs((int)(pt.x - self->drag_start_pt.x)) > 6 || std::abs((int)(pt.y - self->drag_start_pt.y)) > 6) {
                    self->dragging_candidate = false;
                    ReleaseCapture();
                    std::wstring path = self->results[self->drag_item_idx].shell_path;
                    if (!path.empty()) ShellUtils::startShellDrag(h, path);
                }
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (self->dragging_list_scrollbar_) {
                self->dragging_list_scrollbar_ = false;
                ReleaseCapture();
                self->presentLayered();
                return 0;
            }
            if (self->dragging_candidate) {
                self->dragging_candidate = false;
                ReleaseCapture();
                self->executeSelected();
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            int idx = self->hitTestRow(pt);
            if (idx >= 0 && idx < (int)self->results.size()) {
                self->openThemedContextMenu(idx);
            }
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE && self->is_visible) {
                HWND newFg = reinterpret_cast<HWND>(lp);
                if (!self->isOwnOrSettingsWindow(newFg)) {
                    self->hide();
                }
            } else if (LOWORD(wp) != WA_INACTIVE && self->is_visible) {
                self->ensureTopmost();
            }
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
};
