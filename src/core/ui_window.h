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
#include <mutex>
#include <functional>
#include <unordered_map>
#include "plugin_api.h"
#include "config.h"
#include "shell_utils.h"
#include "line_icons.h"
#include "markdown_renderer.h"

class PaletteWindow {
public:
    enum class WindowRole {
        Palette,
        Ai,
        Clipboard
    };

    enum class ResizeCorner {
        None = 0,
        TopLeft,
        TopRight,
        BottomLeft,
        BottomRight
    };

    static constexpr int DRAG_BAR_STRIP_H = 14;
    static constexpr int RESIZE_CORNER_SZ = 15;
    static constexpr int AI_MIN_W = 420;
    static constexpr int AI_MIN_H = 180;
    static constexpr int RECENT_HDR_H = 24;
    static constexpr int DOCK_H = 44;
    static constexpr int QUOTE_BAR_H = 34;
    static constexpr int ATTACH_BAR_H = 54;
    static constexpr int MAX_AI_IMAGES = 5;
    static constexpr int AI_INPUT_VISIBLE_LINES = 2;
    static constexpr int AI_TOOLBAR_H = 30;
    static constexpr int MENU_ITEM_H = 34;
    static constexpr int MENU_W = 236;
    static constexpr int AI_MENU_ITEM_H = 26;
    static constexpr int AI_MENU_W = 286;
    static constexpr int MENU_MAX_VISIBLE = 11;
    static constexpr int TIMER_ANIM = 1;
    static constexpr int TIMER_CARET = 2;
    static constexpr int TIMER_QUERY = 3;
    static constexpr UINT WM_REBIND_HOTKEY      = WM_APP + 2;
    static constexpr UINT WM_SYNC_NOFOCUS_HOOKS = WM_APP + 6;
    static constexpr UINT WM_ANSWER_READY       = WM_APP + 10;
    static constexpr UINT WM_ICON_READY         = WM_APP + 11;

    HWND hwnd = nullptr;
    WindowRole role_ = WindowRole::Palette;
    bool owns_plugins_ = true;
    std::vector<HWND> sibling_hwnds_;
    std::function<void()> on_open_ai_window;
    std::function<void()> on_open_cb_window;
    std::function<void(const std::wstring&)> on_send_image_to_ai;
    std::function<void()> on_open_settings;
    std::function<void()> on_reload_all;
    std::function<void()> on_refresh_all;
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

    // Previous foreground window tracking (for <1 min paste suggestion & no-focus cb pasting)
    HWND prev_fg_hwnd_ = nullptr;
    bool prev_had_text_cursor_ = false;
    bool no_focus_cb_mode_ = false;
    bool direct_chip_mode_ = false; // True when opened directly via shortcut (e.g. Win+F) rather than Palette bang

    struct MenuAction {
        std::wstring label;
        std::function<void()> fn;
        bool checked = false;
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

    // Inline Quick Answer / Chat state
    bool answer_open = false;
    bool preserved_chat_ = false;
    std::wstring answer_title;
    std::wstring answer_body;
    std::wstring copied_code_snippet;
    mutable std::mutex answer_mtx;
    QpMarkdown::DocumentLayout md_layout;
    QpMarkdown::ViewportCache chat_cache;
    float answer_scroll = 0.0f;
    float target_scroll = 0.0f;
    float answer_max_scroll = 0.0f;
    float answer_content_h = 0.0f;
    bool answer_auto_scroll = true;
    bool user_scrolled_chat_ = false;
    RECT answer_scroll_track{};
    bool dragging_scrollbar = false;

    // Scrollable list state (enables scrolling all 30-100 Clipboard clips & long lists)
    int list_scroll_top_ = 0;
    RECT list_scroll_track_{};
    bool dragging_list_scrollbar_ = false;

    // In-palette Clipboard Full-Text Viewer state
    bool clip_viewer_open_ = false;
    std::wstring clip_viewer_text_;
    std::function<void()> clip_viewer_paste_fn_;
    RECT clip_back_rc_{};
    RECT clip_copy_rc_{};
    RECT clip_paste_rc_{};

    // Multi-image AI attachment strip (up to 5 images per prompt)
    std::vector<std::wstring> attached_ai_images_;
    std::vector<RECT> attach_close_rcs_;
    RECT attach_add_rc_{};
    RECT ai_back_btn_rc_{};
    RECT attach_btn_rc_{};
    RECT retry_btn_rc_{};
    RECT action_btn_rc_{};
    RECT model_pill_rc_{};
    bool ai_picker_menu_ = false;

    // Chat text selection & quote-reply state
    RECT last_chat_clip_rc{};
    bool selecting_chat_ = false;
    size_t chat_sel_anchor_ = 0;
    size_t chat_sel_pos_ = 0;
    DWORD last_chat_click_ms_ = 0;
    POINT last_chat_click_pt_{};
    bool float_bar_visible_ = false;
    RECT float_bar_rc_{};
    RECT float_copy_rc_{};
    RECT float_reply_rc_{};
    std::wstring quoted_ref_text_;
    RECT quote_bar_close_rc_{};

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
        HFONT pill = nullptr;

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
            del(meta); del(cat); del(dock); del(menu); del(pill);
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
            pill      = make(12.0f, FW_SEMIBOLD, fName.c_str());
        }
    } gdi_fonts_;

    // Deterministic per-character width cache (matches GDI TextOutW input font to the exact pixel)
    HDC meas_dc_ = nullptr;
    HFONT meas_font_ = nullptr;
    int meas_font_sz_ = 0;
    std::wstring meas_font_face_;
    std::unordered_map<wchar_t, float> char_width_cache_;

    int current_header_h = 56;
    int input_scroll_line_ = 0;
    float input_scroll_x_ = 0.0f;
    RECT input_box_rc_{};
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

    // Floating drag bar (AI + Clipboard) & 4-corner resize state (AI only)
    RECT drag_bar_rc_{};
    bool drag_bar_hover_ = false;
    bool drag_win_active_ = false;
    bool user_dragged_ = false;
    bool has_custom_pos_ = false;
    int custom_pos_x_ = 0;
    int custom_pos_y_ = 0;
    POINT drag_win_start_cursor_{};
    RECT drag_win_start_rect_{};

    ResizeCorner hover_corner_ = ResizeCorner::None;
    ResizeCorner resize_corner_ = ResizeCorner::None;
    POINT resize_start_cursor_{};
    RECT resize_start_rect_{};
    int ai_custom_w_ = 0;
    int ai_custom_h_ = 0;

    ~PaletteWindow() {
        destroyBackbuffer();
        destroyCharMeasure();
        gdi_fonts_.destroy();
    }

    bool isNoFocusClipboardActive() const {
        return is_visible && no_focus_cb_mode_;
    }

    bool isUserDragged() const {
        return user_dragged_;
    }

    bool hasDragBar() const {
        return role_ == WindowRole::Ai || role_ == WindowRole::Clipboard;
    }

    bool hasResizeCorners() const {
        return role_ == WindowRole::Ai;
    }

    int topBarH() const {
        return hasDragBar() ? DRAG_BAR_STRIP_H : 0;
    }

    bool isOwnWindow(HWND cand) const {
        if (!cand) return false;
        if (cand == hwnd) return true;
        for (HWND s : sibling_hwnds_) {
            if (s == cand) return true;
        }
        return false;
    }

    bool isOwnOrSettingsWindow(HWND cand) const {
        if (isOwnWindow(cand)) return true;
        if (!cand) return false;
        wchar_t cls[64]{};
        GetClassNameW(cand, cls, 64);
        if (wcscmp(cls, L"QuickPaletteModernSettingsClass") == 0) return true;
        // Also ignore our own modal dialogs (e.g. Open File image picker #32770)
        DWORD pid = 0;
        GetWindowThreadProcessId(cand, &pid);
        if (pid == GetCurrentProcessId() && wcscmp(cls, L"#32770") == 0) return true;
        return false;
    }

    static RECT getWorkAreaForPoint(POINT pt) {
        HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        if (hMon) {
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hMon, &mi) && (mi.rcWork.bottom - mi.rcWork.top) > 120) {
                return mi.rcWork;
            }
        }
        return getWorkAreaRect();
    }

    RECT getActiveWorkArea() const {
        if (has_custom_pos_) {
            POINT p{ custom_pos_x_ + 20, custom_pos_y_ + 20 };
            return getWorkAreaForPoint(p);
        }
        return getWorkAreaRect();
    }

    int activeWinW() const {
        int baseW = config ? config->win_width : 680;
        if (role_ == WindowRole::Ai && ai_custom_w_ > 0) {
            baseW = ai_custom_w_;
        }
        RECT wa = getActiveWorkArea();
        int maxW = std::max(360, static_cast<int>(wa.right - wa.left) - 16);
        return std::clamp(baseW, 360, maxW);
    }

    void ensureTopmost() const {
        if (!hwnd || !is_visible) return;
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }

    void receiveAnswerCard(const std::wstring& title, const std::wstring& body) {
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            bool wasOpen = answer_open;
            bool isStreaming = (title.find(L"Streaming") != std::wstring::npos);
            bool isNewPrompt = (title.find(L"Thinking") != std::wstring::npos);
            bool wasBusy = (answer_title.find(L"Streaming") != std::wstring::npos ||
                            answer_title.find(L"Thinking") != std::wstring::npos ||
                            answer_title.find(L"Switching") != std::wstring::npos);
            bool isOpenedChat = (!isStreaming && !wasBusy);
            clip_viewer_open_ = false;
            answer_title = title;
            answer_body = body;
            answer_open = true;
            if (!wasOpen || isNewPrompt || isOpenedChat) {
                user_scrolled_chat_ = false;
                answer_auto_scroll = true;
            } else {
                answer_auto_scroll = !user_scrolled_chat_;
            }
        }
        if (hwnd) PostMessageW(hwnd, WM_ANSWER_READY, 0, 0);
    }

    bool create(HINSTANCE hInst, AppConfig* cfg, std::vector<std::unique_ptr<IPlugin>>* plugList,
                WindowRole role = WindowRole::Palette, bool initPlugins = true) {
        role_ = role;
        owns_plugins_ = initPlugins;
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

        const wchar_t* winTitle = (role_ == WindowRole::Ai) ? L"QuickPalette AI"
                                : ((role_ == WindowRole::Clipboard) ? L"QuickPalette Clipboard" : L"QuickPalette");

        hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
            wc.lpszClassName, winTitle,
            WS_POPUP,
            x, y, activeWinW(), initialH,
            nullptr, nullptr, hInst, this
        );
        if (!hwnd) return false;

        ShellUtils::preparePerPixelLayeredWindow(hwnd);
        if (initPlugins) {
            LineIcons::AppIconCache::instance().setNotifyWindow(hwnd, WM_ICON_READY);
        }

        ctx.config = config;
        ctx.main_hwnd = hwnd;
        ctx.plugins = plugins;
        ctx.hide_palette = [this]() { hide(false); };
        ctx.reload_config = [this]() {
            if (on_reload_all) { on_reload_all(); return; }
            config->load();
            ShellUtils::setRunAtStartup(config->run_at_startup);
            rebuildDockActions();
            applyAppearance();
            for (auto& p : *plugins) p->onConfigReload(ctx);
            updateQuery();
        };
        ctx.refresh_results = [this]() {
            if (on_refresh_all) { on_refresh_all(); return; }
            updateQuery();
        };
        ctx.activate_chip = [this](const std::wstring& trig) {
            if (role_ == WindowRole::Palette && trig == L"?" && on_open_ai_window) {
                hide(false);
                on_open_ai_window();
                return;
            }
            if (role_ == WindowRole::Palette && trig == L"cb" && on_open_cb_window) {
                hide(false);
                on_open_cb_window();
                return;
            }
            activateChipInternal(trig);
        };
        ctx.attach_ai_image = [this](const std::wstring& imgPath) {
            if (on_send_image_to_ai) { on_send_image_to_ai(imgPath); return; }
            attachImageToAiFromExternal(imgPath);
        };
        ctx.show_answer_card = [this](const std::wstring& title, const std::wstring& body) {
            receiveAnswerCard(title, body);
        };

        if (initPlugins) {
            for (auto& p : *plugins) p->init(ctx);
        }
        applyAppearance();
        return true;
    }

    // Determines smart spawn point for Win+V Clipboard (valid text caret if available, else mouse cursor)
    POINT getClipboardSpawnPoint() const {
        HWND fg = prev_fg_hwnd_ ? prev_fg_hwnd_ : GetForegroundWindow();
        if (fg && !isOwnOrSettingsWindow(fg)) {
            DWORD tid = GetWindowThreadProcessId(fg, nullptr);
            if (tid != 0) {
                GUITHREADINFO gui{};
                gui.cbSize = sizeof(gui);
                if (GetGUIThreadInfo(tid, &gui) && gui.hwndCaret && !IsRectEmpty(&gui.rcCaret)) {
                    POINT cp{ gui.rcCaret.left, gui.rcCaret.bottom };
                    if (ClientToScreen(gui.hwndCaret, &cp)) {
                        RECT fgRc{};
                        if (GetWindowRect(fg, &fgRc) && PtInRect(&fgRc, cp)) {
                            return cp;
                        }
                    }
                }
            }
        }
        POINT mp{};
        GetCursorPos(&mp);
        return mp;
    }

    // Clamps Clipboard popup strictly inside the monitor work area so it is never cut off on any edge
    static void clampPopupAtCursor(POINT cursorPt, int winW, int winH, int& outX, int& outY) {
        RECT wa = getWorkAreaForPoint(cursorPt);
        int desiredX = cursorPt.x + 8;
        int desiredY = cursorPt.y + 12;

        if (desiredX + winW > wa.right - 6) {
            desiredX = cursorPt.x - winW - 6;
        }
        if (desiredY + winH > wa.bottom - 6) {
            desiredY = cursorPt.y - winH - 8;
        }
        int maxX = std::max<int>(wa.left + 4, wa.right - winW - 4);
        int maxY = std::max<int>(wa.top + 4, wa.bottom - winH - 4);
        if (winW >= wa.right - wa.left) outX = wa.left;
        else outX = std::clamp(desiredX, static_cast<int>(wa.left + 4), maxX);

        if (winH >= wa.bottom - wa.top) outY = wa.top;
        else outY = std::clamp(desiredY, static_cast<int>(wa.top + 4), maxY);
    }

    // Re-clamps any custom/dragged window position so the window (or its top grab bar) stays reachable on screen
    static void clampRectInsideMonitor(int& x, int& y, int w, int h, bool keepEntireWindowInside) {
        POINT ref{ x + std::min(w, 80) / 2, y + 8 };
        RECT wa = getWorkAreaForPoint(ref);
        if (keepEntireWindowInside) {
            int maxX = std::max<int>(wa.left + 4, wa.right - w - 4);
            int maxY = std::max<int>(wa.top + 4, wa.bottom - h - 4);
            x = (w >= wa.right - wa.left) ? wa.left : std::clamp(x, static_cast<int>(wa.left + 4), maxX);
            y = (h >= wa.bottom - wa.top) ? wa.top  : std::clamp(y, static_cast<int>(wa.top + 4), maxY);
        } else {
            // Allow dragging across multi-monitor virtual desktop while keeping top drag strip on-screen
            int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
            int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
            int vw = std::max(640, GetSystemMetrics(SM_CXVIRTUALSCREEN));
            int vh = std::max(480, GetSystemMetrics(SM_CYVIRTUALSCREEN));
            x = std::clamp(x, vx - w + 120, vx + vw - 120);
            y = std::clamp(y, vy, vy + vh - 48);
        }
    }

    void toggleFromShortcut() {
        if (is_visible) {
            hide(role_ == WindowRole::Ai && isAnswerOpen());
        } else {
            show();
        }
    }

    bool isDirectChipActive(const std::wstring& trig) const {
        return is_visible && active_chip.has_value() && active_chip->trigger == trig;
    }

    void showDirectChip(const std::wstring& trig) {
        // Record previous foreground window BEFORE taking focus
        HWND fg = GetForegroundWindow();
        if (fg && !isOwnOrSettingsWindow(fg)) {
            wchar_t cls[64]{};
            GetClassNameW(fg, cls, 64);
            if (wcscmp(cls, L"QuickPaletteHostClass") != 0) {
                prev_fg_hwnd_ = fg;
            }
        }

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

        exitNoFocusClipboardMode(false);
        cancelPendingQuery();
        menu_open = false;
        ai_picker_menu_ = false;
        rename_mode = false;
        rename_target_path.clear();
        dragging_scrollbar = false;
        dragging_list_scrollbar_ = false;
        drag_win_active_ = false;
        drag_bar_hover_ = false;
        hover_corner_ = ResizeCorner::None;
        resize_corner_ = ResizeCorner::None;
        user_dragged_ = false;
        has_custom_pos_ = false;
        clip_viewer_open_ = false;
        clip_viewer_text_.clear();
        clip_viewer_paste_fn_ = nullptr;
        list_scroll_top_ = 0;
        dock_hover_idx = -1;
        prev_had_text_cursor_ = false;
        preserved_chat_ = false;

        input_text.clear();
        caret_pos = 0;
        sel_anchor = 0;
        input_scroll_line_ = 0;
        input_scroll_x_ = 0.0f;
        active_chip = foundChip;
        direct_chip_mode_ = true;
        results.clear();
        selected_idx = 0;
        dock_selected_idx = 0;
        sel_pill_init = false;
        current_ghost.clear();
        copied_code_snippet.clear();
        clearChatSelection();
        quoted_ref_text_.clear();
        attached_ai_images_.clear();
        md_layout.invalidate();
        chat_cache.invalidate();
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            target_scroll = 0.0f;
            answer_max_scroll = 0.0f;
            answer_auto_scroll = true;
            user_scrolled_chat_ = false;
        }

        // Load chip results BEFORE showing so the window opens directly in File Search (never flashes empty Palette)
        updateQueryNoPresent();
        current_header_h = computeHeaderHeight();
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

        if (useFade && current_alpha < (float)config->opacity) {
            ensureAnimTimer();
        } else {
            stopAnimTimer();
        }

        if (config->caret_blink) {
            SetTimer(hwnd, TIMER_CARET, 530, nullptr);
        } else {
            KillTimer(hwnd, TIMER_CARET);
        }
        notifyHostSyncHooks();
    }

    void toggleDirectChip(const std::wstring& trig) {
        if (isDirectChipActive(trig)) {
            hide(false);
        } else {
            showDirectChip(trig);
        }
    }

    void applyAppearance() {
        ShellUtils::preparePerPixelLayeredWindow(hwnd);
        char_width_cache_.clear();
        gdi_fonts_.destroy();
        md_layout.invalidate();
        chat_cache.invalidate();
        if (is_visible) {
            current_alpha = (float)config->opacity;
            presentLayered();
        }
    }

    void toggle() {
        if (is_visible) hide(false);
        else show();
    }

    void show() {
        // Record previous foreground window BEFORE taking focus (used for <1m paste suggestion & no-focus cb)
        HWND fg = GetForegroundWindow();
        if (fg && !isOwnOrSettingsWindow(fg)) {
            wchar_t cls[64]{};
            GetClassNameW(fg, cls, 64);
            if (wcscmp(cls, L"QuickPaletteHostClass") != 0) {
                prev_fg_hwnd_ = fg;
            }
        }

        cancelPendingQuery();
        menu_open = false;
        ai_picker_menu_ = false;
        rename_mode = false;
        rename_target_path.clear();
        dragging_scrollbar = false;
        dragging_list_scrollbar_ = false;
        drag_win_active_ = false;
        drag_bar_hover_ = false;
        hover_corner_ = ResizeCorner::None;
        resize_corner_ = ResizeCorner::None;
        user_dragged_ = false;
        has_custom_pos_ = false;
        clip_viewer_open_ = false;
        clip_viewer_text_.clear();
        clip_viewer_paste_fn_ = nullptr;
        list_scroll_top_ = 0;
        dock_hover_idx = -1;
        prev_had_text_cursor_ = false;
        direct_chip_mode_ = false;

        if (role_ == WindowRole::Clipboard) {
            // Standalone Clipboard: locked to 'cb' chip, no-focus overlay, spawns at cursor clamped to monitor
            input_text.clear();
            caret_pos = sel_anchor = 0;
            input_scroll_line_ = 0;
            input_scroll_x_ = 0.0f;
            current_ghost.clear();
            copied_code_snippet.clear();
            clearChatSelection();
            quoted_ref_text_.clear();
            attached_ai_images_.clear();
            sel_pill_init = false;
            {
                std::lock_guard<std::mutex> lock(answer_mtx);
                answer_open = false;
                answer_scroll = target_scroll = answer_max_scroll = 0.0f;
            }
            active_chip = ChipInfo{ L"cb", L"Clipboard", RGB(52, 211, 153) };
            enterNoFocusClipboardMode();
            // Load clips BEFORE computing cursor-clamped position so full height is known upfront
            updateQueryNoPresent();
            POINT spawnPt = getClipboardSpawnPoint();
            int winW = activeWinW();
            int winH = std::max(60, static_cast<int>(std::round(target_height)));
            current_height = target_height;
            clampPopupAtCursor(spawnPt, winW, winH, custom_pos_x_, custom_pos_y_);
            has_custom_pos_ = true;

            bool useFade = config->animations && config->anim_fade;
            current_alpha = useFade ? 18.0f : (float)config->opacity;
            ShellUtils::preparePerPixelLayeredWindow(hwnd);
            is_visible = true;
            caret_visible = false;
            presentLayered();
            ShowWindow(hwnd, SW_SHOWNOACTIVATE);
            ensureTopmost();
            if (useFade && current_alpha < (float)config->opacity) ensureAnimTimer();
            else stopAnimTimer();
            KillTimer(hwnd, TIMER_CARET);
            notifyHostSyncHooks();
            return;
        }

        exitNoFocusClipboardMode(false);

        if (role_ == WindowRole::Ai) {
            // Standalone AI: locked to '?' chip, always opens in default position (unless dragged after opening)
            active_chip = ChipInfo{ L"?", L"Ask", RGB(167, 139, 250) };
            bool resumeChat = preserved_chat_ && isAnswerOpen();
            preserved_chat_ = false;
            if (resumeChat) {
                md_layout.invalidate();
                chat_cache.invalidate();
                recalcTargetHeight();
                current_height = target_height;
                if (!input_text.empty() || !attached_ai_images_.empty()) query_pending_ = true;
            } else {
                input_text.clear();
                caret_pos = sel_anchor = 0;
                input_scroll_line_ = 0;
                input_scroll_x_ = 0.0f;
                results.clear();
                selected_idx = 0;
                sel_pill_init = false;
                current_ghost.clear();
                copied_code_snippet.clear();
                clearChatSelection();
                quoted_ref_text_.clear();
                attached_ai_images_.clear();
                md_layout.invalidate();
                chat_cache.invalidate();
                {
                    std::lock_guard<std::mutex> lock(answer_mtx);
                    answer_open = false;
                    answer_scroll = target_scroll = answer_max_scroll = 0.0f;
                    answer_auto_scroll = true;
                    user_scrolled_chat_ = false;
                }
                updateQueryNoPresent();
                current_height = target_height;
            }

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
            return;
        }

        // Default: Main Palette window
        preserved_chat_ = false;
        input_text.clear();
        caret_pos = 0;
        sel_anchor = 0;
        input_scroll_line_ = 0;
        input_scroll_x_ = 0.0f;
        active_chip.reset();
        results.clear();
        selected_idx = 0;
        dock_selected_idx = 0;
        sel_pill_init = false;
        current_ghost.clear();
        copied_code_snippet.clear();
        clearChatSelection();
        quoted_ref_text_.clear();
        attached_ai_images_.clear();
        md_layout.invalidate();
        chat_cache.invalidate();
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            target_scroll = 0.0f;
            answer_max_scroll = 0.0f;
            answer_auto_scroll = true;
            user_scrolled_chat_ = false;
        }

        // Smart recent-paste suggestion (< 60 seconds) ONLY if a recent clip exists & target has a text cursor
        std::optional<SearchResult> recentPaste;
        if (plugins) {
            for (auto& p : *plugins) {
                if (auto rc = p->getRecentClip(60)) {
                    recentPaste = std::move(rc);
                    break;
                }
            }
        }
        if (recentPaste.has_value() && ShellUtils::isTextInputFocused(prev_fg_hwnd_)) {
            prev_had_text_cursor_ = true;
            results.push_back(std::move(*recentPaste));
        }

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

        if (useFade && current_alpha < (float)config->opacity) {
            ensureAnimTimer();
        } else {
            stopAnimTimer();
        }

        if (config->caret_blink) {
            SetTimer(hwnd, TIMER_CARET, 530, nullptr);
        } else {
            KillTimer(hwnd, TIMER_CARET);
        }
        notifyHostSyncHooks();
    }

    void hide(bool preserveChat = false) {
        bool keepChat = preserveChat && (role_ == WindowRole::Ai) && isAnswerOpen();

        if (no_focus_cb_mode_) {
            exitNoFocusClipboardMode(false);
        }
        if (drag_win_active_ || resize_corner_ != ResizeCorner::None) {
            drag_win_active_ = false;
            resize_corner_ = ResizeCorner::None;
            ReleaseCapture();
        }

        is_visible = false;
        menu_open = false;
        ai_picker_menu_ = false;
        rename_mode = false;
        dragging_scrollbar = false;
        dragging_list_scrollbar_ = false;
        drag_bar_hover_ = false;
        hover_corner_ = ResizeCorner::None;
        user_dragged_ = false;
        has_custom_pos_ = false;
        clip_viewer_open_ = false;
        clip_viewer_text_.clear();
        clip_viewer_paste_fn_ = nullptr;
        list_scroll_top_ = 0;
        selecting_chat_ = false;
        sel_pill_init = false;
        prev_had_text_cursor_ = false;
        direct_chip_mode_ = false;
        cancelPendingQuery();
        stopAnimTimer();
        KillTimer(hwnd, TIMER_CARET);
        chat_cache.destroy();
        gdi_fonts_.destroy();

        if (keepChat) {
            preserved_chat_ = true;
        } else {
            preserved_chat_ = false;
            copied_code_snippet.clear();
            clearChatSelection();
            quoted_ref_text_.clear();
            attached_ai_images_.clear();
            md_layout.invalidate();
            {
                std::lock_guard<std::mutex> lock(answer_mtx);
                answer_open = false;
                answer_scroll = 0.0f;
                target_scroll = 0.0f;
                answer_max_scroll = 0.0f;
            }
            // Only the standalone AI window owns QuickAnswerPlugin's active chat state
            if (plugins && role_ == WindowRole::Ai) {
                for (auto& p : *plugins) p->onPaletteHide();
            }
        }
        ShowWindow(hwnd, SW_HIDE);
        notifyHostSyncHooks();
    }

    // Handles intercepted mouse-wheel events while hovering over the no-focus Clipboard panel
    void handleNoFocusWheel(int delta) {
        if (!isNoFocusClipboardActive()) return;
        if (clip_viewer_open_ && isAnswerOpen()) {
            if (answer_max_scroll > 0.0f) {
                float step = computeMouseWheelStep(delta);
                if (step != 0.0f) {
                    target_scroll = std::clamp(target_scroll + step, 0.0f, answer_max_scroll);
                    if (!config->animations || !config->anim_scroll) {
                        answer_scroll = target_scroll;
                        presentLayered();
                    } else {
                        ensureAnimTimer();
                    }
                }
            }
            return;
        }
        scrollListByWheel(delta);
    }

    // Handles intercepted navigation keys while the no-focus Clipboard panel is open
    void handleNoFocusKey(WPARAM vk) {
        if (!isNoFocusClipboardActive()) return;

        if (menu_open) {
            if (vk == VK_ESCAPE || vk == VK_LEFT) {
                menu_open = false;
                recalcTargetHeight();
                presentLayered();
            } else if (vk == VK_DOWN) {
                menu_idx = (menu_idx + 1) % (int)menu_items.size();
                presentLayered();
            } else if (vk == VK_UP) {
                menu_idx = (menu_idx - 1 + (int)menu_items.size()) % (int)menu_items.size();
                presentLayered();
            } else if (vk == VK_RETURN || vk == VK_RIGHT) {
                executeMenuAction();
            }
            return;
        }

        if (clip_viewer_open_) {
            if (vk == VK_ESCAPE || vk == VK_LEFT) {
                closeClipViewer();
            } else if (vk == VK_RETURN) {
                auto fn = clip_viewer_paste_fn_;
                hide(false);
                if (fn) fn();
            } else if (vk == VK_UP || vk == VK_DOWN || vk == VK_PRIOR || vk == VK_NEXT) {
                bool isDown = (vk == VK_DOWN || vk == VK_NEXT);
                float baseFontPx = std::max(12.0f, static_cast<float>(config->font_size) - 2.0f);
                float lineH = baseFontPx * QpMarkdown::spacingFactor(config->chat_line_spacing);
                float viewH = static_cast<float>(last_chat_clip_rc.bottom - last_chat_clip_rc.top);
                float mag = (vk == VK_NEXT || vk == VK_PRIOR) ? std::max(lineH * 4.0f, viewH - lineH) : (lineH * 2.5f);
                target_scroll = std::clamp(target_scroll + (isDown ? mag : -mag), 0.0f, answer_max_scroll);
                if (!config->animations || !config->anim_scroll) {
                    answer_scroll = target_scroll;
                    presentLayered();
                } else {
                    ensureAnimTimer();
                }
            }
            return;
        }

        if (vk == VK_ESCAPE) {
            hide(false);
            return;
        }
        if (vk == VK_RETURN) {
            executeSelected();
            return;
        }
        if (vk == VK_RIGHT) {
            if (!results.empty()) openThemedContextMenu(selected_idx);
            return;
        }
        if (vk == VK_DELETE) {
            if (selected_idx >= 0 && selected_idx < (int)results.size() && results[selected_idx].on_delete) {
                auto delFn = results[selected_idx].on_delete;
                delFn();
            }
            return;
        }
        if (vk == VK_UP || vk == VK_DOWN || vk == VK_TAB || vk == VK_PRIOR || vk == VK_NEXT) {
            if (!results.empty()) {
                int stepAmt = (vk == VK_PRIOR || vk == VK_NEXT) ? std::max(1, maxVisibleListRows() - 1) : 1;
                int dir = (vk == VK_UP || vk == VK_PRIOR) ? -stepAmt : stepAmt;
                if (isListBottomUp() && vk != VK_TAB) dir = -dir;
                int n = (int)results.size();
                if (stepAmt == 1) {
                    selected_idx = (selected_idx + dir + n) % n;
                } else {
                    selected_idx = std::clamp(selected_idx + dir, 0, n - 1);
                }
                bool scrolled = ensureSelectedVisible();
                if (scrolled || !config->animations || !config->anim_selection) {
                    int hdrTop = 0; float dY = 0.0f; std::vector<float> rYs; std::vector<CatHeader> chs;
                    computeLayoutMetrics((int)std::round(current_height), hdrTop, dY, rYs, chs);
                    if (selected_idx < (int)rYs.size()) sel_pill_y = rYs[selected_idx];
                } else {
                    ensureAnimTimer();
                }
                presentLayered();
            }
            return;
        }
    }

    void updateQuery() {
        updateQueryImpl(true);
    }

    void updateQueryNoPresent() {
        updateQueryImpl(false);
    }

    void updateQueryImpl(bool doPresent) {
        cancelPendingQuery();
        if (role_ == WindowRole::Ai && !active_chip.has_value()) active_chip = ChipInfo{ L"?", L"Ask", RGB(167, 139, 250) };
        if (role_ == WindowRole::Clipboard && !active_chip.has_value()) active_chip = ChipInfo{ L"cb", L"Clipboard", RGB(52, 211, 153) };
        bool keepChatActive = (role_ == WindowRole::Ai) || (active_chip.has_value() && active_chip->trigger == L"?");
        clip_viewer_open_ = false;
        clip_viewer_text_.clear();
        clip_viewer_paste_fn_ = nullptr;
        if (!keepChatActive) {
            preserved_chat_ = false;
            clearChatSelection();
            quoted_ref_text_.clear();
            attached_ai_images_.clear();
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            target_scroll = 0.0f;
            answer_max_scroll = 0.0f;
            user_scrolled_chat_ = false;
            md_layout.invalidate();
            chat_cache.invalidate();
        }

        if (rename_mode) {
            current_header_h = computeHeaderHeight();
            target_height = (float)current_header_h;
            if (!config->animations || !config->anim_height) {
                current_height = target_height;
            } else if (std::abs(current_height - target_height) > 0.6f) {
                ensureAnimTimer();
            }
            if (doPresent) presentLayered();
            return;
        }

        menu_open = false;
        ai_picker_menu_ = false;
        results.clear();
        current_ghost.clear();

        if (input_text.empty() && !active_chip.has_value() && prev_had_text_cursor_) {
            for (auto& p : *plugins) {
                if (auto rc = p->getRecentClip(60)) {
                    results.push_back(std::move(*rc));
                    break;
                }
            }
        } else if (!input_text.empty() || active_chip.has_value()) {
            std::wstring queryPayload = input_text;
            if (keepChatActive && (!attached_ai_images_.empty() || !quoted_ref_text_.empty())) {
                queryPayload.clear();
                if (!attached_ai_images_.empty()) {
                    queryPayload.push_back(QpMarkdown::kImgMark);
                    for (size_t i = 0; i < attached_ai_images_.size(); ++i) {
                        if (i > 0) queryPayload.push_back(QpMarkdown::kFieldMark);
                        queryPayload += attached_ai_images_[i];
                    }
                    queryPayload.push_back(QpMarkdown::kImgMark);
                }
                if (!quoted_ref_text_.empty()) {
                    queryPayload.push_back(QpMarkdown::kQuoteMark);
                    queryPayload += quoted_ref_text_;
                    queryPayload.push_back(QpMarkdown::kQuoteMark);
                }
                queryPayload += input_text;
            }

            for (auto& p : *plugins) {
                p->query(queryPayload, active_chip, results);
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

            bool isScrollableList = (active_chip.has_value() && (active_chip->trigger == L"cb" || active_chip->trigger == L"?")) || no_focus_cb_mode_;
            if (!isScrollableList && (int)results.size() > config->max_results)
                results.resize(config->max_results);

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

private:
    void notifyHostSyncHooks() const {
        if (HWND host = FindWindowW(L"QuickPaletteHostClass", nullptr)) {
            PostMessageW(host, WM_SYNC_NOFOCUS_HOOKS, 0, 0);
        }
    }

    void enterNoFocusClipboardMode() {
        no_focus_cb_mode_ = true;
        if (hwnd) {
            LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            if (!(ex & WS_EX_NOACTIVATE)) {
                SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_NOACTIVATE);
            }
        }
        // Return focus immediately to previous window so its text cursor stays active for instant pasting
        if (prev_fg_hwnd_ && IsWindow(prev_fg_hwnd_) && prev_fg_hwnd_ != hwnd) {
            SetForegroundWindow(prev_fg_hwnd_);
        }
        notifyHostSyncHooks();
    }

    void exitNoFocusClipboardMode(bool refocusPalette) {
        if (!no_focus_cb_mode_) return;
        no_focus_cb_mode_ = false;
        if (hwnd) {
            LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            if (ex & WS_EX_NOACTIVATE) {
                SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex & ~WS_EX_NOACTIVATE);
            }
            if (refocusPalette && is_visible) {
                SetForegroundWindow(hwnd);
                SetFocus(hwnd);
            }
        }
        notifyHostSyncHooks();
    }

public:
    void activateChipInternal(const std::wstring& trig) {
        for (auto& p : *plugins) {
            if (auto ch = p->matchChip(trig)) {
                active_chip = ch;
                direct_chip_mode_ = false;
                input_text.clear();
                caret_pos = sel_anchor = 0;
                clearChatSelection();
                quoted_ref_text_.clear();
                if (trig != L"?") attached_ai_images_.clear();
                cancelPendingQuery();
                if (trig == L"cb") {
                    enterNoFocusClipboardMode();
                } else {
                    exitNoFocusClipboardMode(true);
                }
                updateQuery();
                return;
            }
        }
    }

    public:
    void attachImageToAiFromExternal(const std::wstring& imgPath) {
        if (imgPath.empty() || !ShellUtils::isRealFilePath(imgPath)) return;
        if (role_ != WindowRole::Ai && on_send_image_to_ai) {
            on_send_image_to_ai(imgPath);
            return;
        }
        if (!is_visible) {
            show();
        }
        exitNoFocusClipboardMode(true);
        if (!isChatMode()) {
            active_chip = ChipInfo{ L"?", L"Ask", RGB(167, 139, 250) };
            input_text.clear();
            caret_pos = sel_anchor = 0;
            clearChatSelection();
            quoted_ref_text_.clear();
        }
        if ((int)attached_ai_images_.size() < MAX_AI_IMAGES) {
            attached_ai_images_.push_back(imgPath);
        }
        updateQuery();
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        ensureTopmost();
    }
    private:

    void attachClipboardImageToAi() {
        if ((int)attached_ai_images_.size() >= MAX_AI_IMAGES) return;
        auto dir = std::filesystem::path(AppConfig::getExeDir()) / L"ai_images";
        std::wstring outPng = (dir / (L"paste_" + std::to_wstring(GetTickCount64()) + L".png")).wstring();
        int w = 0, h = 0;
        uint64_t hash = 0;
        if (ShellUtils::captureClipboardImageToPng(hwnd, outPng, w, h, hash)) {
            attached_ai_images_.push_back(std::move(outPng));
            recalcTargetHeight();
            updateQuery();
        }
    }

    void pickImagesForAi() {
        if (!isChatMode() || (int)attached_ai_images_.size() >= MAX_AI_IMAGES) return;
        size_t remain = static_cast<size_t>(MAX_AI_IMAGES - (int)attached_ai_images_.size());
        // Preserve chat while file dialog takes focus
        bool prevPreserved = preserved_chat_;
        preserved_chat_ = true;
        auto picked = ShellUtils::pickImageFilesDialog(hwnd, remain);
        preserved_chat_ = prevPreserved;

        if (!is_visible) {
            ShowWindow(hwnd, SW_SHOW);
            is_visible = true;
        }
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);

        if (!picked.empty()) {
            for (const auto& p : picked) {
                if ((int)attached_ai_images_.size() >= MAX_AI_IMAGES) break;
                attached_ai_images_.push_back(p);
            }
            recalcTargetHeight();
            updateQuery();
        } else {
            presentLayered();
        }
    }

    bool isAnswerOpen() const {
        std::lock_guard<std::mutex> lock(answer_mtx);
        return answer_open;
    }

    bool isHeaderHidden() const {
        return no_focus_cb_mode_;
    }

    int effectiveHeaderH() const {
        return isHeaderHidden() ? 0 : current_header_h;
    }

    int attachBarHeight() const {
        return (isChatMode() && !attached_ai_images_.empty()) ? ATTACH_BAR_H : 0;
    }

    int quoteBarHeight() const {
        return (isChatMode() && !quoted_ref_text_.empty()) ? QUOTE_BAR_H : 0;
    }

    float computeMouseWheelStep(int wheelDelta) const {
        UINT scrollLines = 3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &scrollLines, 0);
        if (scrollLines == 0) return 0.0f;

        float notches = static_cast<float>(wheelDelta) / static_cast<float>(WHEEL_DELTA);
        float baseFontPx = std::max(12.0f, static_cast<float>(config->font_size) - 2.0f);
        float lineH = baseFontPx * QpMarkdown::spacingFactor(config->chat_line_spacing);

        if (scrollLines == WHEEL_PAGESCROLL) {
            float viewH = static_cast<float>(last_chat_clip_rc.bottom - last_chat_clip_rc.top);
            float pageStep = std::max(lineH * 3.0f, viewH - lineH);
            return -notches * pageStep;
        }
        return -notches * static_cast<float>(scrollLines) * lineH;
    }

    void ensureAnimTimer() {
        if (!anim_timer_active_ && hwnd && is_visible) {
            SetTimer(hwnd, TIMER_ANIM, 16, nullptr);
            anim_timer_active_ = true;
        }
    }

    void stopAnimTimer() {
        if (anim_timer_active_ && hwnd) {
            KillTimer(hwnd, TIMER_ANIM);
        }
        anim_timer_active_ = false;
    }

    void cancelPendingQuery() {
        if (query_pending_ && hwnd) {
            KillTimer(hwnd, TIMER_QUERY);
        }
        query_pending_ = false;
    }

    void flushPendingQuery() {
        if (query_pending_) {
            updateQuery();
        }
    }

    void onInputEdited() {
        if (!current_ghost.empty()) current_ghost.clear();
        // Composer height is strictly fixed per mode — typing never resizes or shifts the palette
        presentLayered();

        if (rename_mode) return;
        if (isChatMode() && isAnswerOpen()) {
            query_pending_ = true;
            SetTimer(hwnd, TIMER_QUERY, 80, nullptr);
            return;
        }

        query_pending_ = true;
        SetTimer(hwnd, TIMER_QUERY, 22, nullptr);
    }

    bool hasChatSelection() const {
        return chat_sel_anchor_ != chat_sel_pos_;
    }

    void clearChatSelection() {
        selecting_chat_ = false;
        chat_sel_anchor_ = 0;
        chat_sel_pos_ = 0;
        float_bar_visible_ = false;
        float_bar_rc_ = { 0, 0, 0, 0 };
        float_copy_rc_ = { 0, 0, 0, 0 };
        float_reply_rc_ = { 0, 0, 0, 0 };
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

    bool isChatMode() const {
        return active_chip.has_value() && active_chip->trigger == L"?";
    }

    bool isAiGenerating() const {
        if (!plugins) return false;
        for (const auto& p : *plugins) {
            if (p && p->isGeneratingActiveChat()) return true;
        }
        return false;
    }

    void stopAiGeneration() {
        if (!plugins) return;
        for (auto& p : *plugins) {
            if (p) p->stopActiveGeneration();
        }
        presentLayered();
    }

    bool canRetryAiChat() const {
        if (!plugins || !isChatMode() || isAiGenerating()) return false;
        for (const auto& p : *plugins) {
            if (p && p->canRetryActiveChat()) return true;
        }
        return false;
    }

    void retryAiChatWithModel(int provider, const std::wstring& model) {
        if (!plugins) return;
        menu_open = false;
        ai_picker_menu_ = false;
        for (auto& p : *plugins) {
            if (p && p->canRetryActiveChat()) {
                p->retryActiveChatWithModel(provider, model);
                break;
            }
        }
        recalcTargetHeight();
        presentLayered();
    }

    void ensureMenuSelectionVisible() {
        int n = static_cast<int>(menu_items.size());
        if (n <= MENU_MAX_VISIBLE) { menu_scroll_top_ = 0; return; }
        int maxTop = n - MENU_MAX_VISIBLE;
        if (menu_idx < menu_scroll_top_) menu_scroll_top_ = menu_idx;
        else if (menu_idx >= menu_scroll_top_ + MENU_MAX_VISIBLE) menu_scroll_top_ = menu_idx - MENU_MAX_VISIBLE + 1;
        menu_scroll_top_ = std::clamp(menu_scroll_top_, 0, maxTop);
    }

    bool isInputAtBottom() const {
        if (!config) return false;
        if (isChatMode()) return config->ai_input_pos == 1;
        return config->search_box_pos == 1;
    }

    // Clipboard always lists newest at the top and older items downward
    bool isListBottomUp() const {
        if (no_focus_cb_mode_ || role_ == WindowRole::Clipboard) return false;
        return isInputAtBottom();
    }

    void returnToRecentChats() {
        if (!isChatMode() || !isAnswerOpen()) return;
        menu_open = false;
        ai_picker_menu_ = false;
        preserved_chat_ = false;
        copied_code_snippet.clear();
        clearChatSelection();
        quoted_ref_text_.clear();
        attached_ai_images_.clear();
        input_text.clear();
        caret_pos = sel_anchor = 0;
        input_scroll_line_ = 0;
        md_layout.invalidate();
        chat_cache.invalidate();
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            target_scroll = 0.0f;
            answer_max_scroll = 0.0f;
            user_scrolled_chat_ = false;
        }
        if (plugins && role_ == WindowRole::Ai) {
            for (auto& p : *plugins) p->onPaletteHide();
        }
        updateQuery();
    }

    bool isQuickDockVisible() const {
        return config && config->launcher_style == 1 && !active_chip.has_value() &&
               !rename_mode && !answer_open && !no_focus_cb_mode_;
    }

    bool isRecentChatsMode() const {
        return !results.empty() && results[0].category == L"Recent Chats";
    }

    int computeCollapsedHeight() const {
        int h = topBarH() + effectiveHeaderH();
        if (isQuickDockVisible()) h += DOCK_H + 8;
        if (role_ == WindowRole::Ai && ai_custom_h_ > 0) return std::max(AI_MIN_H, ai_custom_h_);
        return std::max(40, h);
    }

    static RECT getWorkAreaRect() {
        RECT wa{};
        if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0) && (wa.bottom - wa.top) > 200) {
            return wa;
        }
        return { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    }

    void computeAnchoredTopLeft(int winH, int& outX, int& outY) const {
        if (has_custom_pos_) {
            outX = custom_pos_x_;
            outY = custom_pos_y_;
            clampRectInsideMonitor(outX, outY, activeWinW(), winH,
                role_ == WindowRole::Clipboard && !user_dragged_);
            return;
        }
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
        int minH = isHeaderHidden() ? 48 : config->header_height;
        int h = std::max(minH, (int)std::round(current_height));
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

    void executeDockAction(const std::wstring& actionStr) {
        std::wstring low = toLower(AppConfig::trim(actionStr));
        if (low == L"internal:ask") {
            if (on_open_ai_window) {
                if (role_ == WindowRole::Palette) hide(false);
                on_open_ai_window();
            } else if (ctx.activate_chip) {
                ctx.activate_chip(L"?");
            }
            return;
        }
        if (low == L"internal:clipboard") {
            if (on_open_cb_window) {
                if (role_ == WindowRole::Palette) hide(false);
                on_open_cb_window();
            } else if (ctx.activate_chip) {
                ctx.activate_chip(L"cb");
            }
            return;
        }
        if (low == L"internal:settings") {
            openSettingsDirectly();
            return;
        }
        if (low == L"internal:lock") {
            hide(false);
            LockWorkStation();
            return;
        }
        if (low == L"internal:sleep" || low == L"internal:hibernate") {
            bool hib = (low == L"internal:hibernate");
            hide(false);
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
            hide(false);
            PostQuitMessage(0);
            return;
        }
        hide(false);
        ShellUtils::launchActionString(actionStr);
    }

public:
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
private:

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

    static bool isWordChar(wchar_t c) {
        return iswalnum(c) || c == L'_';
    }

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

    static std::wstring extractLatestReply(const std::wstring& transcript) {
        std::wstring marker;
        marker.push_back(QpMarkdown::kTurnMark);
        marker += L"AI";
        marker.push_back(QpMarkdown::kFieldMark);

        size_t pos = transcript.rfind(marker);
        if (pos == std::wstring::npos) return transcript;
        size_t start = pos + marker.size();
        size_t end = transcript.find(QpMarkdown::kTurnMark, start);
        std::wstring raw = (end == std::wstring::npos) ? transcript.substr(start) : transcript.substr(start, end - start);
        if (!raw.empty() && raw[0] == QpMarkdown::kImgMark) {
            size_t endI = raw.find(QpMarkdown::kImgMark, 1);
            if (endI != std::wstring::npos) raw = raw.substr(endI + 1);
        }
        return raw;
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
        if (!config) return 8;
        int base = std::clamp(config->max_results, 5, 15);
        if (role_ == WindowRole::Clipboard) {
            RECT wa = getActiveWorkArea();
            int availH = std::max(160, static_cast<int>(wa.bottom - wa.top) - topBarH() - 36);
            int step = std::max(30, effectiveRowStep());
            int fit = std::max(3, availH / step);
            return std::min(base, fit);
        }
        if (role_ == WindowRole::Ai && !isAnswerOpen()) {
            RECT wa = getActiveWorkArea();
            int workH = static_cast<int>(wa.bottom - wa.top);
            int maxWinH = (ai_custom_h_ > 0)
                ? std::clamp(ai_custom_h_, AI_MIN_H, std::max(280, workH - 16))
                : std::min(workH - 36, std::max(280, (workH * std::clamp(config->chat_max_height_pct, 35, 80)) / 100));
            int overhead = topBarH() + effectiveHeaderH() + attachBarHeight() + quoteBarHeight() + RECENT_HDR_H + 28;
            int availH = std::max(60, maxWinH - overhead);
            int step = std::max(30, effectiveRowStep());
            int fit = std::max(2, availH / step);
            return std::min(base, fit);
        }
        return base;
    }

    int visibleListCount() const {
        return std::min<int>((int)results.size(), maxVisibleListRows());
    }

    bool isListScrollable() const {
        return !isAnswerOpen() && (int)results.size() > maxVisibleListRows();
    }

    void clampListScroll() {
        int maxTop = std::max(0, (int)results.size() - maxVisibleListRows());
        list_scroll_top_ = std::clamp(list_scroll_top_, 0, maxTop);
    }

    bool ensureSelectedVisible() {
        if (results.empty()) { list_scroll_top_ = 0; return false; }
        int vis = maxVisibleListRows();
        int prev = list_scroll_top_;
        if (selected_idx < list_scroll_top_) {
            list_scroll_top_ = selected_idx;
        } else if (selected_idx >= list_scroll_top_ + vis) {
            list_scroll_top_ = selected_idx - vis + 1;
        }
        clampListScroll();
        return list_scroll_top_ != prev;
    }

    void scrollListByWheel(int delta) {
        if (!isListScrollable()) return;
        int vis = maxVisibleListRows();
        int maxTop = std::max(0, (int)results.size() - vis);
        int linesPerNotch = 2;
        int steps = (delta > 0) ? -linesPerNotch : linesPerNotch;
        if (isListBottomUp()) steps = -steps;
        int newTop = std::clamp(list_scroll_top_ + steps, 0, maxTop);
        if (newTop != list_scroll_top_) {
            list_scroll_top_ = newTop;
            // Keep active selection inside visible viewport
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
        if (isListBottomUp()) ratio = 1.0f - ratio;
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

    void openClipViewer(const std::wstring& fullText, std::function<void()> pasteFn) {
        menu_open = false;
        ai_picker_menu_ = false;
        clip_viewer_open_ = true;
        clip_viewer_text_ = fullText;
        clip_viewer_paste_fn_ = std::move(pasteFn);
        clearChatSelection();
        md_layout.invalidate();
        chat_cache.invalidate();
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_title = L"Clipboard Text";
            std::wstring rawTagged;
            rawTagged.push_back(QpMarkdown::kTurnMark);
            rawTagged += L"RAW";
            rawTagged.push_back(QpMarkdown::kFieldMark);
            rawTagged += fullText;
            answer_body = std::move(rawTagged);
            answer_open = true;
            answer_scroll = 0.0f;
            target_scroll = 0.0f;
            answer_max_scroll = 0.0f;
            answer_auto_scroll = false;
            user_scrolled_chat_ = false;
        }
        recalcTargetHeight();
        presentLayered();
    }

    void closeClipViewer() {
        if (!clip_viewer_open_) return;
        clip_viewer_open_ = false;
        clip_viewer_text_.clear();
        clip_viewer_paste_fn_ = nullptr;
        clearChatSelection();
        md_layout.invalidate();
        chat_cache.invalidate();
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            target_scroll = 0.0f;
            answer_max_scroll = 0.0f;
            user_scrolled_chat_ = false;
        }
        recalcTargetHeight();
        presentLayered();
    }

    // ==================== THEMED CONTEXT MENU ====================
    void openThemedContextMenu(int idx) {
        if (idx < 0 || idx >= (int)results.size()) return;
        selected_idx = idx;
        ai_picker_menu_ = false;
        menu_items.clear();
        menu_idx = 0;
        menu_scroll_top_ = 0;

        const SearchResult item = results[idx];
        bool isFile = (item.category == L"Files");
        bool isApp  = (item.category == L"Apps");
        bool isWeb  = (item.category == L"Web");
        bool isCalc = (item.category == L"Calculator");
        bool isHist = (item.category == L"Recent Chats");
        bool isClip = (item.category == L"Clipboard" || item.category == L"Recent Copy");
        bool realFile = ShellUtils::isRealFilePath(item.shell_path);
        bool isDir    = ShellUtils::isDirectoryPath(item.shell_path);

        if (isHist) {
            menu_items.push_back({ L"Continue Chat", [this, item]() {
                if (item.on_execute) item.on_execute();
            } });
            if (item.on_delete) {
                auto delFn = item.on_delete;
                menu_items.push_back({ L"Delete Chat", [this, delFn]() {
                    menu_open = false;
                    delFn();
                } });
            }
        } else if (isClip) {
            if (!item.full_text.empty()) {
                std::wstring fullTxt = item.full_text;
                auto pasteFn = item.on_execute;
                menu_items.push_back({ L"View Full Text", [this, fullTxt, pasteFn]() {
                    openClipViewer(fullTxt, pasteFn);
                } });
            }
            menu_items.push_back({ L"Paste Now", [this, item]() {
                hide(false);
                if (item.on_execute) item.on_execute();
            } });
            if (!item.preview_image_path.empty()) {
                std::wstring imgP = item.preview_image_path;
                menu_items.push_back({ L"Ask AI with Image", [this, imgP]() {
                    menu_open = false;
                    attachImageToAiFromExternal(imgP);
                } });
                menu_items.push_back({ L"Open Image", [this, imgP]() {
                    hide(false);
                    ShellExecuteW(nullptr, L"open", imgP.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                } });
            }
            if (item.on_delete) {
                auto delFn = item.on_delete;
                menu_items.push_back({ L"Remove Clip", [this, delFn]() {
                    menu_open = false;
                    delFn();
                } });
            }
        } else if (isCalc) {
            menu_items.push_back({ L"Copy Result", [this, item]() { hide(false); if (item.on_execute) item.on_execute(); } });
        } else if (isWeb) {
            menu_items.push_back({ L"Open in Browser", [this, item]() { hide(false); if (item.on_execute) item.on_execute(); } });
        } else {
            menu_items.push_back({ L"Open", [this, item]() {
                if (!item.keep_open) hide(false);
                if (item.on_execute) item.on_execute();
            } });
        }

        std::wstring dockAct = !item.dock_action.empty() ? item.dock_action : item.shell_path;
        if (dockAct.empty()) {
            if (item.id == L"internal:settings_gui") dockAct = L"internal:settings";
            else if (item.id == L"cb:open") dockAct = L"internal:clipboard";
            else if (item.id == L"qa:ask") dockAct = L"internal:ask";
        }
        if (!isHist && !isClip && !isCalc && !dockAct.empty()) {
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
                menu_items.push_back({ L"Open With...", [this, p]() { hide(false); ShellUtils::openWithDialog(p); } });
            }
            menu_items.push_back({ L"Open File Location",   [this, p]() { hide(false); ShellUtils::openFileLocation(p); } });
            menu_items.push_back({ L"Rename",               [this, p]() { startInlineRename(p); } });
            menu_items.push_back({ L"Delete (Recycle Bin)", [this, p]() {
                ShellUtils::deleteToRecycleBin(hwnd, p);
                menu_open = false;
                if (ctx.reload_config) ctx.reload_config();
            } });
            menu_items.push_back({ L"Properties",           [this, p]() { hide(false); ShellUtils::showFileProperties(hwnd, p); } });
            menu_items.push_back({ L"Windows Shell Menu...", [this, p]() {
                menu_open = false;
                POINT pt; GetCursorPos(&pt);
                ShellUtils::showContextMenu(hwnd, p, pt);
            } });
        } else if (isApp) {
            std::wstring p = item.shell_path;
            if (realFile) {
                menu_items.push_back({ L"Run as Administrator", [this, p]() { hide(false); ShellUtils::runAsAdmin(p); } });
                menu_items.push_back({ L"Open File Location",   [this, p]() { hide(false); ShellUtils::openFileLocation(p); } });
                menu_items.push_back({ L"Properties",           [this, p]() { hide(false); ShellUtils::showFileProperties(hwnd, p); } });
            } else {
                menu_items.push_back({ L"App Settings", [this]() {
                    hide(false);
                    ShellExecuteW(nullptr, L"open", L"ms-settings:appsfeatures", nullptr, nullptr, SW_SHOWNORMAL);
                } });
            }
        }

        if (!isHist && !isClip && !item.id.empty() && item.id != L"calc:result" &&
            item.id != L"fallback:web" && item.id != L"qa:ask") {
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
        ai_picker_menu_ = false;
        if (fn) fn();
    }

    std::wstring modelForProvider(int provider) const {
        if (!config) return L"";
        auto enabled = AiModels::getEnabledModelsForProvider(provider, *config);
        std::wstring saved = (provider == 1) ? config->groq_model
                           : ((provider == 2) ? config->nvidia_model : config->gemini_model);
        if (enabled.empty()) return config->hasApiKeyForProvider(provider) ? saved : L"";
        for (const auto& m : enabled) {
            if (toLower(m) == toLower(saved)) return m;
        }
        return enabled.front();
    }

    std::wstring activeAiModel() const {
        if (!config) return L"";
        int cur = std::clamp(config->ai_provider, 0, 2);
        std::wstring m = modelForProvider(cur);
        if (!m.empty()) return m;
        auto mixed = AiModels::getAllEnabledMixedModels(*config);
        return mixed.empty() ? L"" : mixed.front().model;
    }

    int activeAiProviderResolved() const {
        if (!config) return 0;
        int cur = std::clamp(config->ai_provider, 0, 2);
        if (!modelForProvider(cur).empty()) return cur;
        auto mixed = AiModels::getAllEnabledMixedModels(*config);
        return mixed.empty() ? cur : mixed.front().provider;
    }

    void refreshActiveAiTitle() {
        if (!config) return;
        std::lock_guard<std::mutex> lock(answer_mtx);
        if (answer_open &&
            answer_title.find(L"Streaming") == std::wstring::npos &&
            answer_title.find(L"Thinking") == std::wstring::npos &&
            answer_title.find(L"Switching") == std::wstring::npos) {
            answer_title = AiModels::formatModelPillLabel(
                config->ai_provider, activeAiModel(), config->gemini_thinking_level
            );
        }
    }

    void applyAiSelection(int provider, const std::wstring& model, const std::wstring& level) {
        if (!config) return;
        config->ai_provider = std::clamp(provider, 0, 2);
        if (config->ai_provider == 1) config->groq_model = model;
        else if (config->ai_provider == 2) config->nvidia_model = model;
        else config->gemini_model = model;
        config->gemini_thinking_level = AiModels::clampThinkingLevel(config->ai_provider, model, level);
        config->save();
        refreshActiveAiTitle();
        menu_open = false;
        ai_picker_menu_ = false;
        recalcTargetHeight();
        presentLayered();
    }

    void cycleAiThinkingLevel() {
        if (!config) return;
        int prov = config->ai_provider;
        std::wstring m = activeAiModel();
        auto valid = AiModels::validThinkingLevels(prov, m);
        if (valid.empty()) return;
        std::wstring cur = AiModels::clampThinkingLevel(prov, m, config->gemini_thinking_level);
        size_t nextIdx = 0;
        for (size_t i = 0; i < valid.size(); ++i) {
            if (valid[i] == cur) { nextIdx = (i + 1) % valid.size(); break; }
        }
        applyAiSelection(prov, m, valid[nextIdx]);
    }

    int curMenuItemH() const { return ai_picker_menu_ ? AI_MENU_ITEM_H : MENU_ITEM_H; }
    int curMenuW() const     { return ai_picker_menu_ ? AI_MENU_W : MENU_W; }

    // Helper: builds unified short display name for mixed list (only adds provider tag if two providers share the exact same short name)
    static std::wstring mixedModelDisplayName(const AiModels::ModelEntry& entry, const std::vector<AiModels::ModelEntry>& all) {
        std::wstring base = AiModels::shortModelName(entry.provider, entry.model);
        std::wstring lowBase = toLower(base);
        int dupCount = 0;
        for (const auto& other : all) {
            if (toLower(AiModels::shortModelName(other.provider, other.model)) == lowBase) dupCount++;
        }
        if (dupCount > 1) {
            base += L" (" + AiModels::providerShortTag(entry.provider) + L")";
        }
        return base;
    }

    void openAiUsageStatsMenu() {
        if (!config) return;
        menu_items.clear();
        menu_idx = 0;
        menu_scroll_top_ = 0;
        ai_picker_menu_ = true;

        if (config->hasApiKeyForProvider(1)) {
            auto groqFetched = AiModels::getEnabledModelsForProvider(1, *config);
            size_t cap = std::min<size_t>(groqFetched.size(), 4);
            for (size_t i = 0; i < cap; ++i) {
                std::wstring m = groqFetched[i];
                std::wstring line = L"  " + AiModels::RateLimitTracker::instance().formatModelStatusLine(m);
                menu_items.push_back({ line, [this, m]() {
                    applyAiSelection(1, m, config->gemini_thinking_level);
                } });
            }
        }

        if (config->hasApiKeyForProvider(2)) {
            auto nq = AiModels::RateLimitTracker::instance().getNimSnapshot();
            std::wstring nimLine = L"  NVIDIA NIM: " + std::to_wstring(nq.rpm_used) + L"/" +
                std::to_wstring(nq.rpm_limit) + L"m (" + std::to_wstring(nq.rpd_used) + L" today)";
            if (nq.is_rpm_limited) nimLine += L" [Wait " + AiModels::formatWaitDuration(nq.rpm_reset_sec) + L"]";
            else if (nq.retry_wait_sec > 0) nimLine += L" [Wait " + AiModels::formatWaitDuration(nq.retry_wait_sec) + L"]";
            menu_items.push_back({ nimLine, [this]() { openAiModelPickerMenu(); } });
        }

        auto all = AiModels::UsageTracker::instance().getAllSorted();
        int shown = 0;
        for (const auto& kv : all) {
            if (shown >= 3) break;
            std::wstring lbl = L"  " + AiModels::shortAnyModelName(kv.first) + L": " +
                std::to_wstring(kv.second.prompts) + L"p / " +
                std::to_wstring(kv.second.responses) + L"r";
            menu_items.push_back({ lbl, [this]() { openAiUsageStatsMenu(); } });
            shown++;
        }

        menu_items.push_back({ L"  Reset Quota & Stats", [this]() {
            AiModels::UsageTracker::instance().clearAll(config);
            AiModels::RateLimitTracker::instance().clearAll(config);
            refreshActiveAiTitle();
            openAiModelPickerMenu();
        } });
        menu_items.push_back({ L"< Back", [this]() { openAiModelPickerMenu(); } });
        menu_open = !menu_items.empty();
        recalcTargetHeight();
        presentLayered();
    }

    // Unified mixed "Retry Last Prompt With..." model picker across all configured providers!
    void openAiRetryModelMenu() {
        if (!config || !canRetryAiChat()) return;
        menu_items.clear();
        menu_idx = 0;
        menu_scroll_top_ = 0;
        ai_picker_menu_ = true;

        int curProv = activeAiProviderResolved();
        std::wstring curModelLow = toLower(activeAiModel());
        auto mixed = AiModels::getAllEnabledMixedModels(*config);

        if (mixed.empty()) {
            menu_items.push_back({ L"  No models fetched (Open Settings)", [this]() { openSettingsDirectly(); } });
        } else {
            // Put OTHER models first so retrying with a different model is 1 click / Enter away, current model at end
            std::vector<AiModels::ModelEntry> ordered;
            for (const auto& e : mixed) {
                if (!(e.provider == curProv && toLower(e.model) == curModelLow)) ordered.push_back(e);
            }
            for (const auto& e : mixed) {
                if (e.provider == curProv && toLower(e.model) == curModelLow) ordered.push_back(e);
            }
            for (const auto& e : ordered) {
                bool isCur = (e.provider == curProv && toLower(e.model) == curModelLow);
                std::wstring lbl = L"Retry: " + mixedModelDisplayName(e, mixed) +
                    (isCur ? L" (current)" : L"");
                int p = e.provider;
                std::wstring m = e.model;
                menu_items.push_back({ lbl, [this, p, m]() {
                    retryAiChatWithModel(p, m);
                } });
            }
        }

        menu_open = !menu_items.empty();
        ensureMenuSelectionVisible();
        recalcTargetHeight();
        presentLayered();
    }

    // Unified flat mixed model selector for ? search bar (all enabled fetched models mixed together + single thinking toggle!)
    void openAiModelPickerMenu() {
        if (!config) return;
        menu_items.clear();
        menu_idx = 0;
        menu_scroll_top_ = 0;
        ai_picker_menu_ = true;

        int prov = activeAiProviderResolved();
        std::wstring curModel = activeAiModel();
        std::wstring curModelLow = toLower(curModel);
        auto mixed = AiModels::getAllEnabledMixedModels(*config);

        // 1. Single-click Thinking toggle row (ONLY shown if the active model supports thinking!)
        auto validThink = AiModels::validThinkingLevels(prov, curModel);
        if (!validThink.empty()) {
            std::wstring curLvl = AiModels::clampThinkingLevel(prov, curModel, config->gemini_thinking_level);
            menu_items.push_back({
                L"Think: " + AiModels::friendlyThinkingLabel(prov, curLvl) + L"  [cycle]",
                [this]() {
                    cycleAiThinkingLevel();
                    openAiModelPickerMenu();
                }
            });
        }

        // 2. Quick Retry-with-other-model entry when a chat turn is open
        if (canRetryAiChat() && !mixed.empty()) {
            menu_items.push_back({
                L"Retry last prompt with...  >",
                [this]() { openAiRetryModelMenu(); }
            });
        }

        // 3. Flat mixed list of ALL enabled fetched models across all configured providers (no provider separation!)
        if (mixed.empty()) {
            menu_items.push_back({
                L"No enabled models - Open Settings",
                [this]() { openSettingsDirectly(); }
            });
        } else {
            for (const auto& e : mixed) {
                bool active = (e.provider == prov && toLower(e.model) == curModelLow);
                if (active) menu_idx = static_cast<int>(menu_items.size());
                std::wstring lbl = mixedModelDisplayName(e, mixed);
                int p = e.provider;
                std::wstring m = e.model;
                menu_items.push_back({ lbl, [this, p, m]() {
                    applyAiSelection(p, m, config->gemini_thinking_level);
                }, active });
            }
        }

        // 4. Compact Groq GPT-OSS tool toggles (only shown when active model supports them)
        if (prov == 1 && AiModels::isGroqToolModel(curModel)) {
            menu_items.push_back({
                std::wstring(L"Web Search: ") + (config->groq_browser_search ? L"On" : L"Off"),
                [this]() {
                    config->groq_browser_search = !config->groq_browser_search;
                    config->save();
                    openAiModelPickerMenu();
                }
            });
            menu_items.push_back({
                std::wstring(L"Python Exec: ") + (config->groq_code_exec ? L"On" : L"Off"),
                [this]() {
                    config->groq_code_exec = !config->groq_code_exec;
                    config->save();
                    openAiModelPickerMenu();
                }
            });
        }

        // 5. Compact Quota / Stats row
        menu_items.push_back({
            L"Quota & Stats  >",
            [this]() { openAiUsageStatsMenu(); }
        });

        menu_open = !menu_items.empty();
        ensureMenuSelectionVisible();
        recalcTargetHeight();
        presentLayered();
    }

    void renderMenuOverlay(int w, int h, float rad, int mX, int mY, int mW, int mH, int itemH,
                           bool isLight, COLORREF fgCol, BYTE acR, BYTE acG, BYTE acB) {
        size_t totalPx = static_cast<size_t>(w) * static_cast<size_t>(h);
        {
            Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
            Gdiplus::Graphics g(&canvas);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            Gdiplus::GraphicsPath bgPath;
            addRoundedRect(bgPath, 0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f, rad);
            g.SetClip(&bgPath);
            Gdiplus::SolidBrush dimBr(Gdiplus::Color(ai_picker_menu_ ? 55 : 95, 0, 0, 0));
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
            COLORREF mCol = isLight ? QpMarkdown::blendColor(config->bg_color, RGB(0, 0, 0), 12)
                                    : QpMarkdown::blendColor(config->bg_color, RGB(255, 255, 255), 16);
            Gdiplus::SolidBrush mBg(QpMarkdown::toGdipColor(mCol, 255));
            g.FillPath(&mBg, &mPath);

            int totalM = static_cast<int>(menu_items.size());
            int visM = std::min(totalM, MENU_MAX_VISIBLE);
            int topM = std::clamp(menu_scroll_top_, 0, std::max(0, totalM - visM));
            bool hasScroll = (totalM > visM);
            float rightPad = hasScroll ? 12.0f : 5.0f;

            if (menu_idx >= topM && menu_idx < topM + visM) {
                float iy = (float)(mY + 5 + (menu_idx - topM) * itemH);
                Gdiplus::GraphicsPath hPath;
                addRoundedRect(hPath, (float)(mX + 5), iy, (float)mW - 5.0f - rightPad, (float)(itemH - 2), 6.0f);
                COLORREF hiRowCol = QpMarkdown::blendColor(mCol, config->accent_color, isLight ? 45 : 72);
                Gdiplus::SolidBrush hBg(QpMarkdown::toGdipColor(hiRowCol, 255));
                g.FillPath(&hBg, &hPath);
            }

            // Crisp vector checkmark for active selected model (zero font glyph fallback issues!)
            for (int vi = 0; vi < visM; ++vi) {
                int i = topM + vi;
                if (menu_items[i].checked) {
                    float cy = (float)(mY + 5 + vi * itemH) + (float)(itemH - 2) * 0.5f;
                    float cx = (float)(mX + 12);
                    Gdiplus::Pen chkPen(Gdiplus::Color(255, acR, acG, acB), 1.85f);
                    chkPen.SetStartCap(Gdiplus::LineCapRound);
                    chkPen.SetEndCap(Gdiplus::LineCapRound);
                    chkPen.SetLineJoin(Gdiplus::LineJoinRound);
                    g.DrawLine(&chkPen, cx, cy + 0.5f, cx + 3.0f, cy + 3.5f);
                    g.DrawLine(&chkPen, cx + 3.0f, cy + 3.5f, cx + 8.5f, cy - 3.0f);
                }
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
            HFONT mFont = ai_picker_menu_ ? gdi_fonts_.meta : gdi_fonts_.menu;
            int totalM = static_cast<int>(menu_items.size());
            int visM = std::min(totalM, MENU_MAX_VISIBLE);
            int topM = std::clamp(menu_scroll_top_, 0, std::max(0, totalM - visM));
            bool anyChecked = false;
            for (const auto& mi : menu_items) if (mi.checked) { anyChecked = true; break; }
            float leftInset = anyChecked ? 25.0f : 11.0f;
            float textW = (float)mW - leftInset - (totalM > visM ? 15.0f : 9.0f);
            for (int vi = 0; vi < visM; ++vi) {
                int i = topM + vi;
                float iy = (float)(mY + 5 + vi * itemH);
                drawGdiTextBox(win_buf_dc, mFont, fgCol, menu_items[i].label,
                    (float)mX + leftInset, iy, textW, (float)(itemH - 2), 0, true, true);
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

    void computeLayoutMetrics(int winH, int& outHdrTopY, float& outDockY,
                              std::vector<float>& outRowYs, std::vector<CatHeader>& outCatHeaders) const {
        outRowYs.clear();
        outCatHeaders.clear();
        bool bottomBox = isInputAtBottom();
        bool dockVis = isQuickDockVisible();
        bool dockAbove = (config->dock_position == 1);
        bool grouped = !no_focus_cb_mode_ && (config->categorize_results || isRecentChatsMode());
        int step = effectiveRowStep();
        int hdrH = effectiveHeaderH();
        int auxH = attachBarHeight() + quoteBarHeight();
        int n = (int)results.size();
        int vis = visibleListCount();
        int maxTop = std::max(0, n - vis);
        int topIdx = std::clamp(list_scroll_top_, 0, maxTop);
        int endIdx = std::min(n, topIdx + vis);
        outRowYs.assign(n, -10000.0f);

        int tBarH = topBarH();
        if (no_focus_cb_mode_) {
            outHdrTopY = tBarH;
            outDockY = 0.0f;
            float y = (float)tBarH + 6.0f;
            for (int i = topIdx; i < endIdx; ++i) {
                outRowYs[i] = y;
                y += (float)step;
            }
            return;
        }

        if (bottomBox) {
            outHdrTopY = std::max(tBarH, winH - hdrH);
            float bottomCursor = (float)(outHdrTopY - auxH) - 8.0f;

            if (dockVis && !dockAbove) {
                outDockY = bottomCursor - 34.0f;
                bottomCursor = outDockY - 8.0f;
            } else {
                outDockY = (float)tBarH + 10.0f;
            }

            for (int i = topIdx; i < endIdx; ++i) {
                bottomCursor -= (float)step;
                outRowYs[i] = bottomCursor;
                if (grouped && (i == endIdx - 1 || results[i].category != results[i + 1].category)) {
                    bottomCursor -= (float)RECENT_HDR_H;
                    outCatHeaders.push_back({ bottomCursor + 4.0f, results[i].category });
                }
            }
            if (dockVis && dockAbove) {
                outDockY = std::max((float)tBarH + 10.0f, bottomCursor - (float)DOCK_H + 6.0f);
            }
        } else {
            outHdrTopY = tBarH;
            float y = (float)(tBarH + hdrH + auxH) + 8.0f;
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
                    y += (float)RECENT_HDR_H;
                    lastCat = results[i].category;
                }
                outRowYs[i] = y;
                y += (float)step;
            }

            if (dockVis && !dockAbove) {
                outDockY = (n == 0) ? ((float)(hdrH + auxH) + 10.0f) : (y + 4.0f);
            }
        }
    }

    void recalcTargetHeight() {
        current_header_h = computeHeaderHeight();
        int tBarH = topBarH();
        int hdrH = effectiveHeaderH();
        int auxH = attachBarHeight() + quoteBarHeight();

        bool isAns = false;
        std::wstring bodyCopy;
        bool autoScroll = false;
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            isAns = answer_open;
            if (isAns) {
                bodyCopy = answer_body;
                autoScroll = answer_auto_scroll;
            }
        }
        if (isAns) {
            RECT wa = getActiveWorkArea();
            int workH = wa.bottom - wa.top;
            int clipBarH = clip_viewer_open_ ? 38 : 0;
            bool useCustomAiH = (role_ == WindowRole::Ai && ai_custom_h_ > 0);
            int maxWindowH = useCustomAiH
                ? std::clamp(ai_custom_h_, std::max(AI_MIN_H, tBarH + hdrH + auxH + 72), std::max(280, workH - 16))
                : std::clamp((workH * std::clamp(config->chat_max_height_pct, 35, 80)) / 100 + tBarH + hdrH + 22,
                             260, std::max(280, workH - 24));
            int maxBodyH = std::max(64, maxWindowH - tBarH - hdrH - auxH - clipBarH - 22);

            float contentW = std::max(160.0f, (float)activeWinW() - (float)(padOuter() * 2 + 24));
            float baseFontPx = std::max(12.0f, (float)config->font_size - 2.0f);

            HDC hdc = GetDC(hwnd);
            if (hdc) {
                md_layout.ensureBuilt(hdc, bodyCopy, contentW, baseFontPx,
                    config->font_family, config->chat_style, config->chat_line_spacing);
                ReleaseDC(hwnd, hdc);
            }

            float contentH = std::max(44.0f, md_layout.total_height);
            int viewH = useCustomAiH ? maxBodyH : std::clamp((int)std::ceil(contentH), 64, maxBodyH);

            answer_content_h = contentH;
            answer_max_scroll = std::max(0.0f, contentH - (float)viewH);
            if (autoScroll) {
                float latestSpan = contentH - md_layout.last_turn_y;
                if (latestSpan > (float)viewH && md_layout.last_turn_y > 0.0f) {
                    target_scroll = std::clamp(md_layout.last_turn_y, 0.0f, answer_max_scroll);
                } else {
                    target_scroll = answer_max_scroll;
                }
                answer_scroll = target_scroll;
                std::lock_guard<std::mutex> lock(answer_mtx);
                answer_auto_scroll = false;
            } else {
                target_scroll = std::clamp(target_scroll, 0.0f, answer_max_scroll);
                answer_scroll = std::clamp(answer_scroll, 0.0f, answer_max_scroll);
                if (!config->animations || !config->anim_scroll) answer_scroll = target_scroll;
            }

            int desiredH = tBarH + hdrH + auxH + clipBarH + viewH + 22;
            if (menu_open && !menu_items.empty()) {
                int menuH = std::min<int>((int)menu_items.size(), MENU_MAX_VISIBLE) * curMenuItemH() + 10;
                desiredH = std::max(desiredH, tBarH + hdrH + menuH + 14);
            }
            desiredH = std::min(desiredH, std::max(280, workH - 16));
            target_height = (float)desiredH;
            if (!config->animations || !config->anim_height || resize_corner_ != ResizeCorner::None) {
                current_height = target_height;
            } else if (std::abs(current_height - target_height) > 0.6f) {
                ensureAnimTimer();
            }
            return;
        }

        int h = tBarH + hdrH + auxH;
        bool dockVis = isQuickDockVisible();
        if (dockVis) h += DOCK_H + 8;

        if (!results.empty()) {
            clampListScroll();
            int vis = visibleListCount();
            int endIdx = std::min<int>((int)results.size(), list_scroll_top_ + vis);
            h += no_focus_cb_mode_ ? 16 : (dockVis ? 6 : 14);
            bool grouped = !no_focus_cb_mode_ && (config->categorize_results || isRecentChatsMode());
            int step = effectiveRowStep();
            std::wstring lastCat;
            for (int i = list_scroll_top_; i < endIdx; ++i) {
                if (grouped && results[i].category != lastCat) {
                    h += RECENT_HDR_H;
                    lastCat = results[i].category;
                }
                h += step;
            }
            if (!no_focus_cb_mode_) h += 10;
        } else if (no_focus_cb_mode_) {
            h = tBarH + 54;
        }

        if (menu_open && !menu_items.empty()) {
            int menuH = std::min<int>((int)menu_items.size(), MENU_MAX_VISIBLE) * curMenuItemH() + 10;
            int minH = tBarH + hdrH + menuH + 14;
            if (h < minH) h = minH;
        }

        if (role_ == WindowRole::Ai && ai_custom_h_ > 0) {
            RECT wa = getActiveWorkArea();
            int workH = wa.bottom - wa.top;
            h = std::clamp(ai_custom_h_, std::max(AI_MIN_H, tBarH + hdrH + auxH + 40), std::max(280, workH - 16));
        }

        target_height = (float)std::max(48, h);
        if (!config->animations || !config->anim_height) {
            current_height = target_height;
        } else if (std::abs(current_height - target_height) > 0.6f) {
            ensureAnimTimer();
        }
    }

    struct WrappedLine {
        std::wstring text;
        size_t start_idx;
    };

    std::vector<WrappedLine> wrapInputLines(const std::wstring& text, float maxW) {
        std::vector<WrappedLine> lines;
        if (text.empty()) {
            lines.push_back({ L"", 0 });
            return lines;
        }

        if (text.find(L'\n') == std::wstring::npos && text.find(L'\r') == std::wstring::npos &&
            measureDeterministic(text) <= maxW) {
            lines.push_back({ text, 0 });
            return lines;
        }

        std::wstring cur;
        float curW = 0.0f;
        size_t lineStart = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            wchar_t c = text[i];
            if (c == L'\r') continue;
            if (c == L'\n') {
                lines.push_back({ cur, lineStart });
                cur.clear();
                curW = 0.0f;
                lineStart = i + 1;
                continue;
            }
            float cw = getCharAdvance(c);
            cur.push_back(c);
            curW += cw;
            if (cur.size() > 1 && curW > maxW) {
                size_t brk = cur.find_last_of(L" \\/", cur.size() - 2);
                if (brk != std::wstring::npos && brk > 0) {
                    lines.push_back({ cur.substr(0, brk + 1), lineStart });
                    lineStart += (brk + 1);
                    cur = cur.substr(brk + 1);
                    curW = measureDeterministic(cur);
                } else {
                    cur.pop_back();
                    lines.push_back({ cur, lineStart });
                    lineStart = i;
                    cur.assign(1, c);
                    curW = cw;
                }
            }
        }
        lines.push_back({ cur, lineStart });

        return lines;
    }

    int computeAiTextAreaHeight() const {
        float lineH = (float)config->font_size * 1.38f;
        return static_cast<int>(std::ceil(lineH * AI_INPUT_VISIBLE_LINES)) + 12;
    }

    int computeHeaderHeight() {
        if (isHeaderHidden()) return 0;
        if (isChatMode()) {
            // Fixed two-row composer: full-width 2-line scrollable input + 30px bottom toolbar (NEVER resizes while typing!)
            return std::max(config->header_height + 28, computeAiTextAreaHeight() + AI_TOOLBAR_H + 8);
        }
        // Normal search mode: strictly fixed single-line height with smooth horizontal scroll (NEVER resizes!)
        return config->header_height;
    }

    void executeSelected() {
        if (rename_mode) {
            commitInlineRename();
            return;
        }
        if (menu_open) {
            executeMenuAction();
            return;
        }

        flushPendingQuery();

        if (isQuickDockVisible() && input_text.empty() && results.empty()) {
            if (dock_selected_idx >= 0 && dock_selected_idx < (int)dock_actions.size()) {
                auto fn = dock_actions[dock_selected_idx].fn;
                if (fn) fn();
            }
            return;
        }

        if (isChatMode()) {
            if (isAiGenerating()) return;
            std::wstring trimmed = AppConfig::trim(input_text);
            if (!trimmed.empty() || !attached_ai_images_.empty()) {
                if (!results.empty() && results[0].on_execute) {
                    auto fn = results[0].on_execute;
                    input_text.clear();
                    caret_pos = 0;
                    sel_anchor = 0;
                    quoted_ref_text_.clear();
                    attached_ai_images_.clear();
                    clearChatSelection();
                    fn();
                    updateQuery();
                }
                return;
            }
            if (!isAnswerOpen() && selected_idx >= 0 && selected_idx < (int)results.size() && results[selected_idx].on_execute) {
                auto fn = results[selected_idx].on_execute;
                fn();
            }
            return;
        }

        if (selected_idx >= 0 && selected_idx < (int)results.size()) {
            auto fn = results[selected_idx].on_execute;
            bool keepOpen = results[selected_idx].keep_open || (role_ == WindowRole::Clipboard && user_dragged_);
            if (!active_chip.has_value() && !results[selected_idx].id.empty()) {
                config->recordUsage(input_text, results[selected_idx].id);
                config->save();
            }
            if (!keepOpen) hide(false);
            if (fn) fn();
        }
    }

public:
    void openSettingsDirectly() {
        if (role_ != WindowRole::Palette && on_open_settings) {
            on_open_settings();
            return;
        }
        exitNoFocusClipboardMode(true);
        cancelPendingQuery();
        preserved_chat_ = false;
        rename_mode = false;
        menu_open = false;
        clearChatSelection();
        quoted_ref_text_.clear();
        attached_ai_images_.clear();
        md_layout.invalidate();
        chat_cache.invalidate();
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
        }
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
    static void addRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
        QpMarkdown::addRoundedPath(path, x, y, w, h, r);
    }

    void drawStandardCaret(Gdiplus::Graphics& g, float cx, float cy, float lineH, BYTE acR, BYTE acG, BYTE acB) const {
        if (!caret_visible || menu_open || isHeaderHidden()) return;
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

    // Uniform ClearType GDI title rendering with exact-advance match highlighting (zero spacing gaps)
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

        COLORREF hiCol = isLight ? QpMarkdown::blendColor(accCol, RGB(0, 0, 0), 45)
                                 : QpMarkdown::blendColor(accCol, RGB(255, 255, 255), 85);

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

    // Restores per-pixel alpha mask after Win32 GDI ClearType TextOutW writes onto the 32-bit DIB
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

    void renderToBackbuffer(int w, int h) {
        bool isAns = false;
        std::wstring tCopy, bCopy;
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            isAns = answer_open;
            if (isAns) {
                tCopy = answer_title;
                bCopy = answer_body;
            }
        }

        int pad = padOuter();
        int tBarH = topBarH();
        int hdrH = effectiveHeaderH();
        int aBarH = attachBarHeight();
        int qBarH = quoteBarHeight();
        int auxH = aBarH + qBarH;
        int hdrTopY = 0;
        float dockY = 0.0f;
        std::vector<float> rowYs;
        std::vector<CatHeader> catHeaders;
        computeLayoutMetrics(h, hdrTopY, dockY, rowYs, catHeaders);

        drag_bar_rc_ = { 0, 0, 0, 0 };
        if (hasDragBar()) {
            int dHitW = std::min(w - 48, 96);
            int dHitX = (w - dHitW) / 2;
            drag_bar_rc_ = { dHitX, 0, dHitX + dHitW, DRAG_BAR_STRIP_H + 2 };
        }

        clip_back_rc_ = { 0, 0, 0, 0 };
        clip_copy_rc_ = { 0, 0, 0, 0 };
        clip_paste_rc_ = { 0, 0, 0, 0 };
        int clipBarH = (isAns && clip_viewer_open_) ? 38 : 0;
        RECT chatClipRc{ 0, 0, 0, 0 };
        if (isAns) {
            int clipX = pad + 8;
            int clipY = (isInputAtBottom() ? (tBarH + 10) : (tBarH + hdrH + auxH + 10)) + clipBarH;
            int clipW = std::max(140, w - (pad * 2 + 24));
            int clipH = std::max(24, h - tBarH - hdrH - auxH - clipBarH - 22);
            chatClipRc = { clipX, clipY, clipX + clipW, clipY + clipH };
            last_chat_clip_rc = chatClipRc;

            float baseMdFont = std::max(12.0f, (float)config->font_size - 2.0f);
            md_layout.ensureBuilt(win_buf_dc, bCopy, (float)clipW, baseMdFont,
                config->font_family, config->chat_style, config->chat_line_spacing);
            answer_content_h = std::max(44.0f, md_layout.total_height);
            answer_max_scroll = std::max(0.0f, answer_content_h - (float)clipH);
            target_scroll = std::clamp(target_scroll, 0.0f, answer_max_scroll);
            answer_scroll = std::clamp(answer_scroll, 0.0f, answer_max_scroll);

            chat_cache.ensureRendered(win_buf_dc, md_layout, clipW, clipH,
                answer_scroll, *config, copied_code_snippet, chat_sel_anchor_, chat_sel_pos_);
        } else {
            last_chat_clip_rc = { 0, 0, 0, 0 };
        }

        bool isLight = config->isLightTheme();
        COLORREF fgCol = config->effectiveTextColor();
        COLORREF mutCol = config->effectiveMutedColor();
        COLORREF softMutCol = isLight ? QpMarkdown::blendColor(mutCol, fgCol, 55)
                                      : QpMarkdown::blendColor(mutCol, fgCol, 70);
        COLORREF softAccCol = isLight ? QpMarkdown::blendColor(config->accent_color, RGB(0, 0, 0), 55)
                                      : QpMarkdown::blendColor(config->accent_color, RGB(255, 255, 255), 95);
        COLORREF ghostCol = QpMarkdown::blendColor(config->bg_color, mutCol, 155);
        COLORREF whiteCol = RGB(248, 250, 255);

        BYTE bgR = GetRValue(config->bg_color), bgG = GetGValue(config->bg_color), bgB = GetBValue(config->bg_color);
        BYTE acR = GetRValue(config->accent_color), acG = GetGValue(config->accent_color), acB = GetBValue(config->accent_color);
        float rad = std::min((float)config->corner_radius, (float)std::min(w, h) * 0.48f);

        float fInput = (float)config->font_size;
        float fTitle = std::max(12.0f, fInput - 1.5f);
        float fSub   = std::max(10.5f, fInput - 4.0f);
        gdi_fonts_.ensure(config->font_family, config->font_size);

        // Precompute header / composer geometry using exact GDI font metrics
        bool hideHdr = isHeaderHidden();
        bool chatComposer = (!hideHdr && isChatMode());
        float lineH = fInput * 1.38f;
        int baseHdrH = config->header_height;
        float hdrCenterY = (float)hdrTopY + baseHdrH * 0.5f;
        float toolbarCenterY = hdrCenterY;
        float textY = hdrCenterY - (fInput * 0.62f);

        bool hasChip = active_chip.has_value();
        bool showSearchIcon = !hideHdr && !chatComposer && config->show_search_icon && !(hasChip && config->chip_replaces_search_icon);
        float cursorX = showSearchIcon ? 50.0f : (float)(pad + 10);
        float chipX = cursorX, chipY = 0.0f, chipW = 0.0f, chipH = chatComposer ? 22.0f : 26.0f;

        gear_rect = { 0, 0, 0, 0 };
        ai_back_btn_rc_ = { 0, 0, 0, 0 };
        attach_btn_rc_ = { 0, 0, 0, 0 };
        retry_btn_rc_ = { 0, 0, 0, 0 };
        action_btn_rc_ = { 0, 0, 0, 0 };
        model_pill_rc_ = { 0, 0, 0, 0 };
        input_box_rc_ = { 0, 0, 0, 0 };

        float tagX = 0.0f, tagY = 0.0f, tagW = 0.0f, tagH = 22.0f;
        std::wstring pillText;
        bool drawModelTag = (!hideHdr && (isChatMode() || (config->chat_show_model && isAns && !tCopy.empty())));

        float availW = 100.0f;
        int aiTextAreaH = computeAiTextAreaHeight();
        float inputClipTop = (float)hdrTopY + 4.0f;
        float inputClipBot = (float)(hdrTopY + hdrH) - 4.0f;

        if (chatComposer) {
            // Two-row fixed composer:
            //   Top row (100% full width): 2-line scrollable typing box
            //   Bottom row (30px toolbar): [Ask] chip on left, [model + quota pill ▾] [🖼] [⚙] on right
            textY = (float)hdrTopY + 9.0f;
            cursorX = (float)(pad + 10);
            availW = std::max(140.0f, (float)w - (float)(pad * 2 + 24));
            inputClipTop = (float)hdrTopY + 5.0f;
            inputClipBot = (float)hdrTopY + (float)aiTextAreaH + 1.0f;
            input_box_rc_ = {
                static_cast<LONG>(cursorX - 4.0f), static_cast<LONG>(inputClipTop),
                static_cast<LONG>(cursorX + availW + 6.0f), static_cast<LONG>(inputClipBot)
            };

            toolbarCenterY = (float)hdrTopY + (float)aiTextAreaH + (float)AI_TOOLBAR_H * 0.5f + 2.0f;
            float leftAnchor = (float)std::max(pad + 8, role_ == WindowRole::Ai ? 16 : 8);
            if (isAns) {
                float bkW = 24.0f;
                float bkH = chipH;
                ai_back_btn_rc_ = {
                    static_cast<LONG>(leftAnchor),
                    static_cast<LONG>(toolbarCenterY - bkH * 0.5f),
                    static_cast<LONG>(leftAnchor + bkW),
                    static_cast<LONG>(toolbarCenterY + bkH * 0.5f)
                };
                leftAnchor += bkW + 6.0f;
            }
            if (hasChip) {
                chipX = leftAnchor;
                chipW = std::round(measureGdiTextW(win_buf_dc, gdi_fonts_.chip, active_chip->label)) + 18.0f;
                chipY = toolbarCenterY - chipH * 0.5f;
            }

            float rightAnchor = (float)w - (float)std::max(pad + 6, role_ == WindowRole::Ai ? 18 : 6);
            // Primary Send / Stop button anchored at far right of the composer toolbar
            action_btn_rc_ = { (int)(rightAnchor - 26.0f), (int)(toolbarCenterY - 13.0f),
                               (int)rightAnchor, (int)(toolbarCenterY + 13.0f) };
            rightAnchor = (float)action_btn_rc_.left - 5.0f;

            attach_btn_rc_ = { (int)(rightAnchor - 26.0f), (int)(toolbarCenterY - 13.0f),
                               (int)rightAnchor, (int)(toolbarCenterY + 13.0f) };
            rightAnchor = (float)attach_btn_rc_.left - 4.0f;

            if (canRetryAiChat()) {
                retry_btn_rc_ = { (int)(rightAnchor - 26.0f), (int)(toolbarCenterY - 13.0f),
                                  (int)rightAnchor, (int)(toolbarCenterY + 13.0f) };
                rightAnchor = (float)retry_btn_rc_.left - 4.0f;
            }

            if (config->show_settings_icon) {
                gear_rect = { (int)(rightAnchor - 26.0f), (int)(toolbarCenterY - 13.0f),
                              (int)rightAnchor, (int)(toolbarCenterY + 13.0f) };
                rightAnchor = (float)gear_rect.left - 6.0f;
            }

            if (drawModelTag) {
                bool isLiveStatus = (isAns && !tCopy.empty() &&
                    (tCopy.find(L"Thinking") != std::wstring::npos ||
                     tCopy.find(L"Reasoning") != std::wstring::npos ||
                     tCopy.find(L"Streaming") != std::wstring::npos ||
                     tCopy.find(L"Switching") != std::wstring::npos ||
                     tCopy.find(L"Error") != std::wstring::npos ||
                     tCopy.find(L"Limit") != std::wstring::npos));
                if (isLiveStatus) {
                    pillText = tCopy;
                } else if (config->chat_show_model) {
                    pillText = AiModels::formatModelPillLabel(
                        activeAiProviderResolved(), activeAiModel(), config->gemini_thinking_level
                    );
                } else {
                    pillText = AiModels::formatCompactModelLabel(
                        activeAiProviderResolved(), activeAiModel(), config->gemini_thinking_level
                    );
                }
                float maxPillW = std::max(84.0f, rightAnchor - (chipX + chipW + 10.0f));
                float mw = measureGdiTextW(win_buf_dc, gdi_fonts_.meta, pillText);
                // Reserve 16px on right for crisp GDI+ down-chevron
                tagW = std::min(std::min(280.0f, maxPillW), std::round(mw) + 26.0f);
                tagX = rightAnchor - tagW;
                tagY = toolbarCenterY - tagH * 0.5f;
                model_pill_rc_ = { (LONG)tagX, (LONG)tagY, (LONG)(tagX + tagW), (LONG)(tagY + tagH) };
            }
        } else if (!hideHdr) {
            if (hasChip) {
                chipW = std::round(measureGdiTextW(win_buf_dc, gdi_fonts_.chip, active_chip->label)) + 20.0f;
                chipY = (float)hdrTopY + (baseHdrH - chipH) * 0.5f;
                cursorX += chipW + 10.0f;
            }
            float rightAnchor = (float)w - (float)pad - 4.0f;
            if (config->show_settings_icon) {
                gear_rect = { w - 44, (int)(hdrCenterY - 15), w - 14, (int)(hdrCenterY + 15) };
                rightAnchor = (float)gear_rect.left - 6.0f;
            }
            if (drawModelTag) {
                pillText = tCopy;
                float mw = measureGdiTextW(win_buf_dc, gdi_fonts_.meta, pillText);
                tagW = std::min(240.0f, std::round(mw) + 18.0f);
                tagX = rightAnchor - tagW;
                tagY = hdrCenterY - tagH * 0.5f;
                rightAnchor = tagX - 8.0f;
            }
            availW = std::max(100.0f, rightAnchor - cursorX);
            inputClipTop = (float)hdrTopY + 4.0f;
            inputClipBot = (float)(hdrTopY + baseHdrH) - 4.0f;
            input_box_rc_ = {
                static_cast<LONG>(cursorX - 2.0f), static_cast<LONG>(inputClipTop),
                static_cast<LONG>(cursorX + availW + 2.0f), static_cast<LONG>(inputClipBot)
            };
        }

        // Compute visible input lines (2-line scrollable window in AI mode; single horizontally scrolling line in search mode)
        std::vector<WrappedLine> allInputLines;
        std::vector<WrappedLine> wrappedInput;
        int totalInputLines = 1;
        float inputScrollX = 0.0f;
        if (!hideHdr && !(input_text.empty() && !hasChip)) {
            if (chatComposer) {
                allInputLines = wrapInputLines(input_text, availW);
                totalInputLines = static_cast<int>(allInputLines.size());
                int caretLine = std::max(0, totalInputLines - 1);
                for (int li = 0; li < totalInputLines; ++li) {
                    size_t st = allInputLines[li].start_idx;
                    size_t en = st + allInputLines[li].text.size();
                    if (caret_pos >= st && caret_pos <= en) {
                        caretLine = li;
                        if (caret_pos < en || li + 1 == totalInputLines || allInputLines[li + 1].start_idx > caret_pos) {
                            break;
                        }
                    }
                }
                int maxScrollLine = std::max(0, totalInputLines - AI_INPUT_VISIBLE_LINES);
                if (caretLine < input_scroll_line_) input_scroll_line_ = caretLine;
                else if (caretLine >= input_scroll_line_ + AI_INPUT_VISIBLE_LINES) {
                    input_scroll_line_ = caretLine - AI_INPUT_VISIBLE_LINES + 1;
                }
                input_scroll_line_ = std::clamp(input_scroll_line_, 0, maxScrollLine);
                int visEnd = std::min(totalInputLines, input_scroll_line_ + AI_INPUT_VISIBLE_LINES);
                for (int li = input_scroll_line_; li < visEnd; ++li) {
                    wrappedInput.push_back(allInputLines[li]);
                }
            } else {
                wrappedInput.push_back({ input_text, 0 });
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
            }
        } else {
            input_scroll_line_ = 0;
            input_scroll_x_ = 0.0f;
        }

        // Precompute Quick-Dock chip rects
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

        // Precompute row text layout info so PASS A (shapes/icons/thumbs) and PASS B (ClearType text) align to the pixel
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
        answer_scroll_track = { 0, 0, 0, 0 };
        list_scroll_track_ = { 0, 0, 0, 0 };
        attach_close_rcs_.clear();
        attach_add_rc_ = { 0, 0, 0, 0 };
        quote_bar_close_rc_ = { 0, 0, 0, 0 };

        bool recentMode = isRecentChatsMode();
        float iconSz = (float)std::clamp(config->icon_size, 12, 22);
        bool showIcons = (config->icon_mode != 3);
        bool listScrollable = (!isAns && (int)results.size() > maxVisibleListRows());
        int visListStart = listScrollable ? std::clamp(list_scroll_top_, 0, std::max(0, (int)results.size() - maxVisibleListRows())) : 0;
        int visListEnd = std::min<int>((int)results.size(), visListStart + visibleListCount());

        if (!isAns && !results.empty() && !rowYs.empty()) {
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
                if (config->show_quick_numbers && !no_focus_cb_mode_ && (i - visListStart) < 9) {
                    rm.hasNum = true;
                    rm.numX = lx;
                    lx += 20.0f;
                }

                if (!item.preview_image_path.empty()) {
                    float thumbH = std::max(26.0f, (float)rowH - 10.0f);
                    float thumbW = std::round(thumbH * 1.45f);
                    lx += thumbW + 12.0f;
                } else if (showIcons) {
                    lx += iconSz + 12.0f;
                }
                rm.leftCursor = lx;

                if (recentMode) rm.rightText = item.subtitle;
                else if (config->show_type_labels) rm.rightText = LineIcons::friendlyTypeLabel(item.category, item.badge);

                rm.rightMargin = (rm.sel && config->show_selection_arrow) ? 32.0f : 12.0f;
                if (!rm.rightText.empty()) {
                    float rw = measureGdiTextW(win_buf_dc, gdi_fonts_.meta, rm.rightText);
                    rm.rightLabelW = std::min(165.0f, std::round(rw) + 8.0f);
                }
                rm.textMaxW = std::max(70.0f, rm.box.X + rm.box.Width - rm.leftCursor - rm.rightMargin - rm.rightLabelW - 10.0f);
                rm.showTwoLines = (!recentMode && config->show_subtitles && !item.subtitle.empty());
            }
        }

        // Precompute context / compact AI picker menu box
        int mX = 0, mY = 0, mW = curMenuW(), mH = 0, mItemH = curMenuItemH();
        if (menu_open && !menu_items.empty()) {
            mH = std::min<int>((int)menu_items.size(), MENU_MAX_VISIBLE) * mItemH + 10;
            if (ai_picker_menu_ && model_pill_rc_.right > model_pill_rc_.left) {
                mX = std::clamp((int)model_pill_rc_.right - mW, pad, std::max(pad, w - mW - pad));
                mY = isInputAtBottom() ? (hdrTopY - mH - 6) : (tBarH + hdrH + 6);
            } else {
                mX = w - mW - pad - 4;
                mY = isInputAtBottom() ? std::max(tBarH + 4, hdrTopY - mH - 8) : (tBarH + hdrH + 8);
                for (const auto& rr : row_rects) {
                    if (rr.result_idx == selected_idx) { mY = rr.rc.top; break; }
                }
            }
            mY = std::clamp(mY, tBarH + 4, std::max(tBarH + 4, h - mH - 8));
            menu_box = { mX, mY, mX + mW, mY + mH };
        }

        // Zero-clear active w * h slice
        memset(win_buf_bits, 0, static_cast<size_t>(w) * static_cast<size_t>(h) * 4);

        // ==================== PASS A: GDI+ SURFACES, PILLS, ICONS & THUMBNAILS ====================
        float caretDrawX = cursorX;
        float caretDrawY = textY;
        bool focusCharActive = (!hideHdr && config->caret_style == 4 && !hasSelection() && caret_pos > 0 && !menu_open);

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

            // Header chrome
            if (!hideHdr) {
                if (showSearchIcon) {
                    LineIcons::draw(g, LineIcons::IconKind::Search, 20.0f, hdrCenterY - 9.0f, 18.0f,
                        Gdiplus::Color(235, acR, acG, acB), 1.7f);
                }

                if (config->show_settings_icon) {
                    float gearIconSz = chatComposer ? 15.0f : 17.0f;
                    float gx = (float)gear_rect.left + ((float)(gear_rect.right - gear_rect.left) - gearIconSz) * 0.5f;
                    float gy = toolbarCenterY - gearIconSz * 0.5f;
                    LineIcons::draw(g, LineIcons::IconKind::Gear, gx, gy, gearIconSz,
                        QpMarkdown::toGdipColor(mutCol, 215), 1.45f);
                }

                if (chatComposer) {
                    if (ai_back_btn_rc_.right > ai_back_btn_rc_.left) {
                        float bx = (float)ai_back_btn_rc_.left;
                        float by = (float)ai_back_btn_rc_.top;
                        float bw = (float)(ai_back_btn_rc_.right - ai_back_btn_rc_.left);
                        float bh = (float)(ai_back_btn_rc_.bottom - ai_back_btn_rc_.top);
                        Gdiplus::GraphicsPath bkP;
                        addRoundedRect(bkP, bx, by, bw, bh, 6.0f);
                        Gdiplus::SolidBrush bkBg(Gdiplus::Color(22, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                        Gdiplus::Pen bkBorder(Gdiplus::Color(40, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                        g.FillPath(&bkBg, &bkP);
                        g.DrawPath(&bkBorder, &bkP);

                        float bCx = bx + bw * 0.5f;
                        float bCy = by + bh * 0.5f;
                        Gdiplus::Pen bkPen(QpMarkdown::toGdipColor(fgCol, 220), 1.65f);
                        bkPen.SetStartCap(Gdiplus::LineCapRound);
                        bkPen.SetEndCap(Gdiplus::LineCapRound);
                        bkPen.SetLineJoin(Gdiplus::LineJoinRound);
                        g.DrawLine(&bkPen, bCx + 4.0f, bCy, bCx - 4.0f, bCy);
                        g.DrawLine(&bkPen, bCx - 0.5f, bCy - 3.5f, bCx - 4.0f, bCy);
                        g.DrawLine(&bkPen, bCx - 0.5f, bCy + 3.5f, bCx - 4.0f, bCy);
                    }
                    bool full = ((int)attached_ai_images_.size() >= MAX_AI_IMAGES);
                    bool hasImgs = !attached_ai_images_.empty();
                    Gdiplus::Color icCol = full
                        ? QpMarkdown::toGdipColor(mutCol, 105)
                        : (hasImgs ? Gdiplus::Color(245, acR, acG, acB) : QpMarkdown::toGdipColor(mutCol, 215));
                    float ix = (float)attach_btn_rc_.left + ((float)(attach_btn_rc_.right - attach_btn_rc_.left) - 15.0f) * 0.5f;
                    LineIcons::draw(g, LineIcons::IconKind::Image,
                        ix, toolbarCenterY - 7.5f, 15.0f, icCol, 1.45f);

                    if (retry_btn_rc_.right > retry_btn_rc_.left) {
                        bool hadErr = (isAns && (tCopy.find(L"Error") != std::wstring::npos || tCopy.find(L"Empty") != std::wstring::npos || tCopy.find(L"Limit") != std::wstring::npos));
                        float rCx = (float)retry_btn_rc_.left + (float)(retry_btn_rc_.right - retry_btn_rc_.left) * 0.5f;
                        float rCy = toolbarCenterY;
                        Gdiplus::Color rCol = hadErr ? Gdiplus::Color(245, acR, acG, acB) : QpMarkdown::toGdipColor(mutCol, 220);
                        Gdiplus::Pen rPen(rCol, 1.55f);
                        rPen.SetStartCap(Gdiplus::LineCapRound);
                        rPen.SetEndCap(Gdiplus::LineCapRound);
                        g.DrawArc(&rPen, rCx - 5.8f, rCy - 5.8f, 11.6f, 11.6f, -60.0f, 290.0f);
                        g.DrawLine(&rPen, rCx + 2.8f, rCy - 5.4f, rCx + 5.6f, rCy - 3.6f);
                        g.DrawLine(&rPen, rCx + 5.6f, rCy - 3.6f, rCx + 2.2f, rCy - 1.9f);
                    }

                    // Send button -> smoothly replaced by Stop button while AI is thinking/streaming
                    bool generating = isAiGenerating();
                    float abX = (float)action_btn_rc_.left;
                    float abY = (float)action_btn_rc_.top + 1.0f;
                    float abW = (float)(action_btn_rc_.right - action_btn_rc_.left);
                    float abH = (float)(action_btn_rc_.bottom - action_btn_rc_.top) - 2.0f;
                    float abCx = abX + abW * 0.5f;
                    float abCy = abY + abH * 0.5f;
                    Gdiplus::GraphicsPath abP;
                    addRoundedRect(abP, abX, abY, abW, abH, 7.0f);

                    if (generating) {
                        Gdiplus::SolidBrush stopBg(Gdiplus::Color(235, 224, 62, 62));
                        g.FillPath(&stopBg, &abP);
                        Gdiplus::GraphicsPath sqP;
                        addRoundedRect(sqP, abCx - 4.0f, abCy - 4.0f, 8.0f, 8.0f, 1.8f);
                        Gdiplus::SolidBrush sqBr(Gdiplus::Color(255, 252, 253, 255));
                        g.FillPath(&sqBr, &sqP);
                    } else {
                        bool canSend = !AppConfig::trim(input_text).empty() || !attached_ai_images_.empty();
                        if (canSend) {
                            Gdiplus::SolidBrush sendBg(Gdiplus::Color(235, acR, acG, acB));
                            g.FillPath(&sendBg, &abP);
                        } else {
                            Gdiplus::SolidBrush sendBg(Gdiplus::Color(22, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                            Gdiplus::Pen sendPen(Gdiplus::Color(40, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                            g.FillPath(&sendBg, &abP);
                            g.DrawPath(&sendPen, &abP);
                        }
                        Gdiplus::Color arrCol = canSend
                            ? (ShellUtils::isLightColor(config->accent_color)
                                ? Gdiplus::Color(255, 18, 20, 26)
                                : Gdiplus::Color(255, 250, 252, 255))
                            : QpMarkdown::toGdipColor(mutCol, 175);
                        Gdiplus::Pen arrPen(arrCol, 1.8f);
                        arrPen.SetStartCap(Gdiplus::LineCapRound);
                        arrPen.SetEndCap(Gdiplus::LineCapRound);
                        arrPen.SetLineJoin(Gdiplus::LineJoinRound);
                        g.DrawLine(&arrPen, abCx, abCy + 4.5f, abCx, abCy - 4.5f);
                        g.DrawLine(&arrPen, abCx - 4.0f, abCy - 0.5f, abCx, abCy - 4.5f);
                        g.DrawLine(&arrPen, abCx + 4.0f, abCy - 0.5f, abCx, abCy - 4.5f);
                    }

                    // Subtle scrollbar thumb inside the fixed 2-line typing box when prompt wraps beyond 2 lines
                    if (totalInputLines > AI_INPUT_VISIBLE_LINES) {
                        float trX = cursorX + availW + 3.0f;
                        float trY = textY + 1.0f;
                        float trH = std::max(18.0f, lineH * AI_INPUT_VISIBLE_LINES - 2.0f);
                        float thH = std::max(10.0f, trH * ((float)AI_INPUT_VISIBLE_LINES / (float)totalInputLines));
                        float ratio = (float)input_scroll_line_ / (float)std::max(1, totalInputLines - AI_INPUT_VISIBLE_LINES);
                        float thY = trY + ratio * (trH - thH);
                        Gdiplus::GraphicsPath itP;
                        addRoundedRect(itP, trX, thY, 3.0f, thH, 1.5f);
                        Gdiplus::SolidBrush itBr(Gdiplus::Color(125, acR, acG, acB));
                        g.FillPath(&itBr, &itP);
                    }
                }

                if (drawModelTag) {
                    Gdiplus::GraphicsPath tagPath;
                    addRoundedRect(tagPath, tagX, tagY, tagW, tagH, 6.0f);
                    Gdiplus::SolidBrush tagBg(Gdiplus::Color(18, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                    g.FillPath(&tagBg, &tagPath);
                    Gdiplus::Pen tagPen(Gdiplus::Color(35, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                    g.DrawPath(&tagPen, &tagPath);
                    if (chatComposer) {
                        // Crisp small vector down-chevron on right of model pill
                        float cx = tagX + tagW - 10.5f;
                        float cy = tagY + tagH * 0.5f - 1.5f;
                        Gdiplus::Pen chevPen(QpMarkdown::toGdipColor(softMutCol, 220), 1.35f);
                        chevPen.SetStartCap(Gdiplus::LineCapRound);
                        chevPen.SetEndCap(Gdiplus::LineCapRound);
                        chevPen.SetLineJoin(Gdiplus::LineJoinRound);
                        g.DrawLine(&chevPen, cx - 3.0f, cy, cx, cy + 3.2f);
                        g.DrawLine(&chevPen, cx, cy + 3.2f, cx + 3.0f, cy);
                    }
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

                // Input selection fill, focus-space underline, and standard caret position (strictly clipped inside input box)
                Gdiplus::GraphicsState inpSt = g.Save();
                g.SetClip(Gdiplus::RectF(cursorX - 2.0f, inputClipTop, availW + 6.0f, std::max(10.0f, inputClipBot - inputClipTop)),
                          Gdiplus::CombineModeIntersect);
                bool caretFoundInView = wrappedInput.empty();
                if (!wrappedInput.empty()) {
                    size_t sA = selStart(), sB = selEnd();
                    float curY = textY;
                    for (size_t i = 0; i < wrappedInput.size(); ++i) {
                        const auto& ln = wrappedInput[i];
                        size_t lnStart = ln.start_idx;
                        size_t lnEnd = ln.start_idx + ln.text.size();

                        if (sA != sB && sB > lnStart && sA < lnEnd) {
                            size_t hs = std::max(sA, lnStart) - lnStart;
                            size_t he = std::min(sB, lnEnd) - lnStart;
                            float x1 = cursorX - inputScrollX + measureDeterministic(ln.text.substr(0, hs));
                            float x2 = cursorX - inputScrollX + measureDeterministic(ln.text.substr(0, he));
                            Gdiplus::SolidBrush selFill(Gdiplus::Color(105, acR, acG, acB));
                            g.FillRectangle(&selFill, x1, curY, std::max(2.0f, x2 - x1), fInput * 1.28f);
                        }

                        float cx = cursorX - inputScrollX;
                        for (size_t j = 0; j < ln.text.size(); ++j) {
                            size_t gIdx = lnStart + j;
                            wchar_t ch = ln.text[j];
                            float cw = getCharAdvance(ch);
                            if (gIdx == caret_pos && !caretFoundInView) { caretDrawX = cx; caretDrawY = curY; caretFoundInView = true; }
                            bool isFocusGlyph = (focusCharActive && gIdx == caret_pos - 1);
                            if (isFocusGlyph) {
                                if (ch == L' ') {
                                    Gdiplus::SolidBrush spBr(Gdiplus::Color(185, acR, acG, acB));
                                    g.FillRectangle(&spBr, cx + 0.5f, curY + fInput * 1.06f, std::max(5.0f, cw), 2.5f);
                                }
                                cx += cw + 2.2f;
                            } else {
                                cx += cw;
                            }
                        }
                        if (caret_pos == lnEnd && !caretFoundInView) { caretDrawX = cx; caretDrawY = curY; caretFoundInView = true; }
                        if (i + 1 < wrappedInput.size()) curY += lineH;
                    }
                }
                if (!focusCharActive && caretFoundInView) {
                    drawStandardCaret(g, caretDrawX, caretDrawY, lineH, acR, acG, acB);
                }
                g.Restore(inpSt);
            }

            // Attached Images Strip (up to 5 thumbnails in ? mode)
            if (aBarH > 0) {
                float ay = isInputAtBottom() ? (float)(hdrTopY - aBarH + 4) : (float)(tBarH + hdrH + 4);
                float ax = (float)(pad + 8);
                constexpr float kThumb = 42.0f;
                constexpr float kGap = 8.0f;

                Gdiplus::Pen thumbBorder(Gdiplus::Color(80, acR, acG, acB), 1.0f);
                Gdiplus::SolidBrush xBg(Gdiplus::Color(215, 22, 24, 30));
                Gdiplus::Pen xPen(Gdiplus::Color(245, 248, 250, 255), 1.3f);

                for (size_t i = 0; i < attached_ai_images_.size() && i < (size_t)MAX_AI_IMAGES; ++i) {
                    QpMarkdown::drawRoundedImage(g, attached_ai_images_[i], ax, ay, kThumb, kThumb, 7.0f, true, 96, 96);
                    Gdiplus::GraphicsPath tp;
                    addRoundedRect(tp, ax, ay, kThumb, kThumb, 7.0f);
                    g.DrawPath(&thumbBorder, &tp);

                    float bx = ax + kThumb - 13.0f;
                    float by = ay - 2.0f;
                    g.FillEllipse(&xBg, bx, by, 15.0f, 15.0f);
                    g.DrawLine(&xPen, bx + 4.5f, by + 4.5f, bx + 10.5f, by + 10.5f);
                    g.DrawLine(&xPen, bx + 10.5f, by + 4.5f, bx + 4.5f, by + 10.5f);
                    attach_close_rcs_.push_back({ (LONG)(bx - 2), (LONG)(by - 2), (LONG)(bx + 17), (LONG)(by + 17) });

                    ax += kThumb + kGap;
                }

                if ((int)attached_ai_images_.size() < MAX_AI_IMAGES) {
                    Gdiplus::GraphicsPath addP;
                    addRoundedRect(addP, ax, ay, kThumb, kThumb, 7.0f);
                    Gdiplus::SolidBrush addBg(Gdiplus::Color(16, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                    Gdiplus::Pen addPen(Gdiplus::Color(55, acR, acG, acB), 1.1f);
                    addPen.SetDashStyle(Gdiplus::DashStyleDash);
                    g.FillPath(&addBg, &addP);
                    g.DrawPath(&addPen, &addP);

                    Gdiplus::Pen plusPen(Gdiplus::Color(215, acR, acG, acB), 1.6f);
                    float cx = ax + kThumb * 0.5f, cy = ay + kThumb * 0.5f;
                    g.DrawLine(&plusPen, cx - 6.0f, cy, cx + 6.0f, cy);
                    g.DrawLine(&plusPen, cx, cy - 6.0f, cx, cy + 6.0f);
                    attach_add_rc_ = { (LONG)ax, (LONG)ay, (LONG)(ax + kThumb), (LONG)(ay + kThumb) };
                }
            }

            // Dismissible Quoted Reference Bar background
            if (qBarH > 0) {
                float qy = isInputAtBottom() ? (float)(hdrTopY - aBarH - qBarH + 2) : (float)(tBarH + hdrH + aBarH + 2);
                float qx = (float)(pad + 6);
                float qw = std::max(100.0f, (float)(w - (pad + 6) * 2));
                float qh = (float)(qBarH - 6);

                Gdiplus::GraphicsPath qp;
                addRoundedRect(qp, qx, qy, qw, qh, 7.0f);
                Gdiplus::SolidBrush qBg(Gdiplus::Color(26, acR, acG, acB));
                Gdiplus::Pen qBorder(Gdiplus::Color(68, acR, acG, acB), 1.0f);
                g.FillPath(&qBg, &qp);
                g.DrawPath(&qBorder, &qp);

                Gdiplus::SolidBrush qBar(Gdiplus::Color(230, acR, acG, acB));
                g.FillRectangle(&qBar, qx + 6.0f, qy + 5.0f, 2.5f, qh - 10.0f);

                float closeX = qx + qw - 24.0f;
                quote_bar_close_rc_ = { (LONG)(closeX - 4.0f), (LONG)qy, (LONG)(qx + qw), (LONG)(qy + qh) };
                Gdiplus::Pen xPen(QpMarkdown::toGdipColor(mutCol, 220), 1.4f);
                g.DrawLine(&xPen, closeX + 3.0f, qy + qh * 0.5f - 4.0f, closeX + 11.0f, qy + qh * 0.5f + 4.0f);
                g.DrawLine(&xPen, closeX + 11.0f, qy + qh * 0.5f - 4.0f, closeX + 3.0f, qy + qh * 0.5f + 4.0f);
            }

            // Divider between search box and body
            bool hasBody = isAns || dockVis || !results.empty();
            if (!hideHdr && hasBody && config->header_divider > 0) {
                float divY = isInputAtBottom() ? (float)(hdrTopY - auxH) : (float)(tBarH + hdrH + auxH);
                float inset = (config->header_divider == 2) ? 0.0f : (float)(pad + 4);
                Gdiplus::Pen divPen(Gdiplus::Color(isLight ? 26 : 24,
                    isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                g.DrawLine(&divPen, inset, divY, (float)w - inset, divY);
            }

            // Quick-Dock backgrounds & icons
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

                    Gdiplus::Color icCol = active
                        ? Gdiplus::Color(255, acR, acG, acB)
                        : QpMarkdown::toGdipColor(softMutCol, 225);
                    if (iconOnly) {
                        LineIcons::draw(g, act.icon, dx + (cw - 15.0f) * 0.5f, dy + 7.5f, 15.0f, icCol, 1.45f);
                    } else {
                        LineIcons::draw(g, act.icon, dx + 11.0f, dy + 8.0f, 14.0f, icCol, 1.4f);
                    }
                }
            }

            // In-palette Clipboard Full-Text Viewer top action bar
            if (isAns && clip_viewer_open_) {
                float barY = (float)(isInputAtBottom() ? (tBarH + 6) : (tBarH + hdrH + auxH + 6));
                float btnH = 26.0f;
                clip_back_rc_  = { pad + 4, (LONG)barY, pad + 78, (LONG)(barY + btnH) };
                clip_paste_rc_ = { w - pad - 68, (LONG)barY, w - pad - 4, (LONG)(barY + btnH) };
                clip_copy_rc_  = { clip_paste_rc_.left - 66, (LONG)barY, clip_paste_rc_.left - 6, (LONG)(barY + btnH) };

                auto drawPillBtn = [&](const RECT& r, bool primary) {
                    Gdiplus::GraphicsPath bp;
                    addRoundedRect(bp, (float)r.left, (float)r.top, (float)(r.right - r.left), (float)(r.bottom - r.top), 7.0f);
                    if (primary) {
                        Gdiplus::SolidBrush bBg(Gdiplus::Color(215, acR, acG, acB));
                        g.FillPath(&bBg, &bp);
                    } else {
                        Gdiplus::SolidBrush bBg(Gdiplus::Color(20, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                        Gdiplus::Pen bPen(Gdiplus::Color(42, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                        g.FillPath(&bBg, &bp);
                        g.DrawPath(&bPen, &bp);
                    }
                };
                drawPillBtn(clip_back_rc_, false);
                drawPillBtn(clip_copy_rc_, false);
                drawPillBtn(clip_paste_rc_, true);

                Gdiplus::Pen sepPen(Gdiplus::Color(isLight ? 26 : 24, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                g.DrawLine(&sepPen, (float)(pad + 4), barY + btnH + 6.0f, (float)(w - pad - 4), barY + btnH + 6.0f);
            }

            // Chat scrollbar OR results selection pill + row icons / image thumbnails
            if (isAns) {
                if (config->chat_scrollbar_style != 2 && answer_max_scroll > 1.0f && answer_content_h > 1.0f) {
                    float trackX = (float)w - (float)pad - 2.0f;
                    float trackY = (float)chatClipRc.top;
                    float trackH = (float)(chatClipRc.bottom - chatClipRc.top);
                    answer_scroll_track = { (LONG)(trackX - 8.0f), (LONG)trackY, (LONG)(trackX + 10.0f), (LONG)(trackY + trackH) };

                    float thumbH = std::max(28.0f, trackH * (trackH / answer_content_h));
                    float ratio = std::clamp(answer_scroll / answer_max_scroll, 0.0f, 1.0f);
                    float thumbY = trackY + ratio * (trackH - thumbH);

                    int thumbAlpha = (config->chat_scrollbar_style == 1 && !dragging_scrollbar) ? 55 : (dragging_scrollbar ? 220 : 120);
                    Gdiplus::SolidBrush thumbBr(Gdiplus::Color(thumbAlpha, acR, acG, acB));
                    Gdiplus::GraphicsPath thumbPath;
                    addRoundedRect(thumbPath, trackX, thumbY, 4.0f, thumbH, 2.0f);
                    g.FillPath(&thumbBr, &thumbPath);
                }
            } else if (!rowMeta.empty()) {
                int rowH = config->row_height;
                float pillRadius = std::min((float)config->item_radius, (float)rowH * 0.45f);
                float targetPillY = rowYs[std::clamp(selected_idx, 0, (int)rowYs.size() - 1)];
                if (!sel_pill_init || !config->animations || !config->anim_selection) {
                    sel_pill_y = targetPillY;
                    sel_pill_init = true;
                }

                COLORREF pillTint = (recentMode || (hasChip && active_chip->trigger == L"?"))
                    ? RGB(167, 139, 250)
                    : (no_focus_cb_mode_ ? RGB(52, 211, 153) : config->accent_color);
                BYTE pr = GetRValue(pillTint), pg = GetGValue(pillTint), pb = GetBValue(pillTint);

                float rowLeft = (float)pad;
                float scrollReserve = listScrollable ? 10.0f : 0.0f;
                float rowW = std::max(120.0f, (float)w - (float)(pad * 2) - scrollReserve);
                Gdiplus::RectF pillBox(rowLeft, sel_pill_y, rowW, (float)rowH);

                if (config->selection_style == 0) {
                    Gdiplus::GraphicsPath selPath;
                    addRoundedRect(selPath, pillBox.X, pillBox.Y, pillBox.Width, pillBox.Height, pillRadius);
                    Gdiplus::SolidBrush selBg(Gdiplus::Color(48, pr, pg, pb));
                    Gdiplus::Pen selBorder(Gdiplus::Color(95, pr, pg, pb), 1.0f);
                    g.FillPath(&selBg, &selPath);
                    g.DrawPath(&selBorder, &selPath);
                } else if (config->selection_style == 1) {
                    Gdiplus::GraphicsPath selPath;
                    addRoundedRect(selPath, pillBox.X, pillBox.Y, pillBox.Width, pillBox.Height, pillRadius);
                    Gdiplus::SolidBrush selBg(Gdiplus::Color(36, pr, pg, pb));
                    g.FillPath(&selBg, &selPath);
                } else if (config->selection_style == 2) {
                    Gdiplus::GraphicsPath selPath;
                    addRoundedRect(selPath, pillBox.X, pillBox.Y, pillBox.Width, pillBox.Height, pillRadius);
                    Gdiplus::Pen selPen(Gdiplus::Color(145, pr, pg, pb), 1.2f);
                    g.DrawPath(&selPen, &selPath);
                } else if (config->selection_style == 3) {
                    Gdiplus::GraphicsPath barPath;
                    addRoundedRect(barPath, pillBox.X + 2.0f, pillBox.Y + 6.0f, 3.5f, pillBox.Height - 12.0f, 1.7f);
                    Gdiplus::SolidBrush barBr(Gdiplus::Color(240, pr, pg, pb));
                    g.FillPath(&barBr, &barPath);
                }

                Gdiplus::Pen thumbBorder(Gdiplus::Color(65, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                for (int i = visListStart; i < visListEnd; ++i) {
                    const auto& item = results[i];
                    const auto& rm = rowMeta[i];
                    float icX = rm.box.X + 12.0f + (rm.hasNum ? 20.0f : 0.0f);

                    if (!item.preview_image_path.empty()) {
                        float thumbH = std::max(26.0f, (float)rowH - 10.0f);
                        float thumbW = std::round(thumbH * 1.45f);
                        float thumbY = rm.box.Y + ((float)rowH - thumbH) * 0.5f;
                        QpMarkdown::drawRoundedImage(g, item.preview_image_path, icX, thumbY, thumbW, thumbH, 5.0f, true, 96, 64);
                        Gdiplus::GraphicsPath tp;
                        addRoundedRect(tp, icX, thumbY, thumbW, thumbH, 5.0f);
                        g.DrawPath(&thumbBorder, &tp);
                    } else if (showIcons) {
                        Gdiplus::Color icCol = (config->icon_tint == 1)
                            ? Gdiplus::Color(rm.sel ? 255 : 210, acR, acG, acB)
                            : (rm.sel ? QpMarkdown::toGdipColor(fgCol, 255) : QpMarkdown::toGdipColor(softMutCol, 210));
                        LineIcons::drawForItem(g, *config, item.category, item.badge, item.title, item.shell_path,
                            icX, rm.box.Y + ((float)rowH - iconSz) * 0.5f, iconSz, icCol, 1.45f, false);
                    }

                    if (rm.sel && config->show_selection_arrow) {
                        LineIcons::draw(g, LineIcons::IconKind::ArrowRight,
                            rm.box.X + rm.box.Width - 26.0f, rm.box.Y + ((float)rowH - 13.0f) * 0.5f,
                            13.0f, Gdiplus::Color(225, pr, pg, pb), 1.5f);
                    }
                }

                // Draw thin scrollbar when list has more items than visible window (e.g., Clipboard history)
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
                    if (isListBottomUp()) ratio = 1.0f - ratio;
                    float thumbY = trackY + ratio * (trackH - thumbH);

                    Gdiplus::SolidBrush thumbBr(Gdiplus::Color(dragging_list_scrollbar_ ? 225 : 135, pr, pg, pb));
                    Gdiplus::GraphicsPath tp;
                    addRoundedRect(tp, trackX, thumbY, 4.0f, thumbH, 2.0f);
                    g.FillPath(&thumbBr, &tp);
                }
            }

           
        }

        // Snapshot rounded-corner alpha mask BEFORE Win32 GDI ClearType text pass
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

            if (!hideHdr) {
                if (drawModelTag) {
                    float rightChv = chatComposer ? 16.0f : 4.0f;
                    drawGdiTextBox(win_buf_dc, gdi_fonts_.meta, softMutCol, pillText,
                        tagX + 7.0f, tagY, std::max(24.0f, tagW - 7.0f - rightChv), tagH, 0, true, true);
                }

                if (hasChip) {
                    COLORREF chipTxt = (config->chip_style == 0) ? whiteCol : active_chip->color;
                    drawGdiTextBox(win_buf_dc, gdi_fonts_.chip, chipTxt, active_chip->label,
                        chipX, chipY, chipW, chipH, 1, true, false);
                }

                if (input_text.empty() && !hasChip) {
                    if (config->show_placeholder) {
                        std::wstring ph = config->placeholder_text.empty()
                            ? L"Search or type ? to ask..."
                            : config->placeholder_text;
                        drawGdiTextBox(win_buf_dc, gdi_fonts_.input, mutCol, ph,
                            cursorX, textY, availW, lineH, 0, false, true);
                    }
                } else {
                    float curY = textY;
                    int savedClipDC = SaveDC(win_buf_dc);
                    IntersectClipRect(win_buf_dc,
                        static_cast<int>(std::floor(cursorX - 2.0f)),
                        static_cast<int>(std::floor(inputClipTop)),
                        static_cast<int>(std::ceil(cursorX + availW + 4.0f)),
                        static_cast<int>(std::ceil(inputClipBot)));
                    HGDIOBJ oldF = SelectObject(win_buf_dc, gdi_fonts_.input);
                    for (size_t i = 0; i < wrappedInput.size(); ++i) {
                        const auto& ln = wrappedInput[i];
                        size_t lnStart = ln.start_idx;
                        float cx = cursorX - inputScrollX;

                        for (size_t j = 0; j < ln.text.size(); ++j) {
                            size_t gIdx = lnStart + j;
                            wchar_t ch = ln.text[j];
                            float cw = getCharAdvance(ch);
                            bool isFocusGlyph = (focusCharActive && gIdx == caret_pos - 1);

                            if (isFocusGlyph) {
                                if (ch != L' ' && cx + cw >= cursorX - 4.0f && cx <= cursorX + availW + 4.0f) {
                                    SelectObject(win_buf_dc, gdi_fonts_.focusChar);
                                    SetTextColor(win_buf_dc, config->accent_color);
                                    TextOutW(win_buf_dc, static_cast<int>(std::round(cx - 0.5f)),
                                        static_cast<int>(std::round(curY - 2.6f)), &ch, 1);
                                    SelectObject(win_buf_dc, gdi_fonts_.input);
                                }
                                cx += cw + 2.2f;
                            } else {
                                if (ch != L' ' && cx + cw >= cursorX - 4.0f && cx <= cursorX + availW + 4.0f) {
                                    SetTextColor(win_buf_dc, fgCol);
                                    TextOutW(win_buf_dc, static_cast<int>(std::round(cx)),
                                        static_cast<int>(std::round(curY)), &ch, 1);
                                }
                                cx += cw;
                            }
                        }
                        if (i + 1 < wrappedInput.size()) curY += lineH;
                    }
                    SelectObject(win_buf_dc, oldF);
                    RestoreDC(win_buf_dc, savedClipDC);

                    if (input_text.empty() && hasChip && active_chip->trigger == L"?") {
                        if (config->show_placeholder) {
                            const wchar_t* ph = !quoted_ref_text_.empty()
                                ? L"Reply to quoted excerpt..."
                                : (!attached_ai_images_.empty()
                                    ? L"Ask about image(s) or press Enter..."
                                    : (isAns ? L"Ask a follow-up..." : L"Ask anything, or Ctrl+V image..."));
                            drawGdiTextBox(win_buf_dc, gdi_fonts_.input, mutCol, ph,
                                cursorX + 2.0f, textY, availW, lineH, 0, false, true);
                        }
                    } else if (!current_ghost.empty() && !isAns && wrappedInput.size() == 1 &&
                               caret_pos == input_text.size() && !hasSelection() && config->show_placeholder) {
                        float ghostW = measureDeterministic(current_ghost);
                        if ((caretDrawX - cursorX) + ghostW <= availW) {
                            drawGdiTextBox(win_buf_dc, gdi_fonts_.input, ghostCol, current_ghost,
                                caretDrawX, textY, availW - (caretDrawX - cursorX), lineH, 0, false, false);
                        }
                    }
                }
            }

            // Attachment count badge on the right of the attachment strip
            if (aBarH > 0) {
                float ay = isInputAtBottom() ? (float)(hdrTopY - aBarH + 4) : (float)(tBarH + hdrH + 4);
                std::wstring badgeTxt = std::to_wstring(attached_ai_images_.size()) + L"/" + std::to_wstring(MAX_AI_IMAGES) + L" images";
                drawGdiTextBox(win_buf_dc, gdi_fonts_.meta, mutCol, badgeTxt,
                    (float)(w - pad - 96), ay, 88.0f, 42.0f, 2, true, false);
            }

            // Quote bar text
            if (qBarH > 0) {
                float qy = isInputAtBottom() ? (float)(hdrTopY - aBarH - qBarH + 2) : (float)(tBarH + hdrH + aBarH + 2);
                float qx = (float)(pad + 6);
                float qw = std::max(100.0f, (float)(w - (pad + 6) * 2));
                float qh = (float)(qBarH - 6);

                std::wstring previewQ = quoted_ref_text_;
                for (auto& c : previewQ) if (c == L'\r' || c == L'\n') c = L' ';
                previewQ = L"> \"" + previewQ + L"\"";
                drawGdiTextBox(win_buf_dc, gdi_fonts_.meta, softMutCol, previewQ,
                    qx + 15.0f, qy, qw - 44.0f, qh, 0, true, true);
            }

            // Quick-Dock text labels
            if (dockVis && config->dock_style != 2) {
                for (const auto& act : dock_actions) {
                    if (act.rc.right <= act.rc.left) continue;
                    drawGdiTextBox(win_buf_dc, gdi_fonts_.dock, fgCol, act.label,
                        (float)act.rc.left + 29.0f, (float)act.rc.top,
                        (float)(act.rc.right - act.rc.left) - 34.0f,
                        (float)(act.rc.bottom - act.rc.top), 0, true, false);
                }
            }

            // In-palette Clipboard Full-Text Viewer header labels
            if (isAns && clip_viewer_open_) {
                drawGdiTextBox(win_buf_dc, gdi_fonts_.pill, fgCol, L"< Back",
                    (float)clip_back_rc_.left, (float)clip_back_rc_.top,
                    (float)(clip_back_rc_.right - clip_back_rc_.left), (float)(clip_back_rc_.bottom - clip_back_rc_.top), 1, true, false);
                drawGdiTextBox(win_buf_dc, gdi_fonts_.meta, softMutCol,
                    L"Full Clipboard Text (" + std::to_wstring(clip_viewer_text_.size()) + L" chars)",
                    (float)clip_back_rc_.right + 10.0f, (float)clip_back_rc_.top,
                    std::max(60.0f, (float)(clip_copy_rc_.left - clip_back_rc_.right - 20)),
                    (float)(clip_back_rc_.bottom - clip_back_rc_.top), 0, true, true);
                drawGdiTextBox(win_buf_dc, gdi_fonts_.pill, fgCol, L"Copy",
                    (float)clip_copy_rc_.left, (float)clip_copy_rc_.top,
                    (float)(clip_copy_rc_.right - clip_copy_rc_.left), (float)(clip_copy_rc_.bottom - clip_copy_rc_.top), 1, true, false);
                COLORREF pasteTxt = ShellUtils::isLightColor(config->accent_color) ? RGB(16, 18, 24) : whiteCol;
                drawGdiTextBox(win_buf_dc, gdi_fonts_.pill, pasteTxt, L"Paste",
                    (float)clip_paste_rc_.left, (float)clip_paste_rc_.top,
                    (float)(clip_paste_rc_.right - clip_paste_rc_.left), (float)(clip_paste_rc_.bottom - clip_paste_rc_.top), 1, true, false);
            }

            // Category headers & Result rows
            if (!isAns && !rowMeta.empty()) {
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

        // Restore smooth anti-aliased alpha mask after GDI ClearType text pass
        restoreAlphaAfterGdi(w, h);

        if (!isAns) {
            float_bar_visible_ = false;
            if (menu_open && !menu_items.empty()) {
                renderMenuOverlay(w, h, rad, mX, mY, mW, mH, mItemH, isLight, fgCol, acR, acG, acB);
            }

            Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
            Gdiplus::Graphics g(&canvas);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
            drawOuterBorder(g, w, h, rad, isLight, acR, acG, acB);
            drawDragAndResizeChrome(g, w, h, isLight, mutCol, acR, acG, acB);
            return;
        }

        // ==================== PASS C: COMPOSITE CLEARTYPE AI CHAT VIEWPORT ====================
        if (chat_cache.bits && chatClipRc.left >= 0) {
            uint32_t* dstBase = static_cast<uint32_t*>(win_buf_bits);
            const uint32_t* srcBase = chat_cache.bits;
            int copyW = std::min<int>(chat_cache.w, w - static_cast<int>(chatClipRc.left));
            int copyH = std::min<int>(chat_cache.h, h - static_cast<int>(chatClipRc.top));
            if (copyW > 0 && copyH > 0) {
                for (int row = 0; row < copyH; ++row) {
                    int dy = static_cast<int>(chatClipRc.top) + row;
                    if (dy < 0 || dy >= h) continue;
                    uint32_t* dstRow = dstBase + dy * w + chatClipRc.left;
                    const uint32_t* srcRow = srcBase + row * chat_cache.w;
                    for (int col = 0; col < copyW; ++col) {
                        uint32_t da = dstRow[col] >> 24;
                        if (da == 255) {
                            dstRow[col] = srcRow[col];
                        } else if (da > 0) {
                            uint32_t s = srcRow[col];
                            uint32_t sr = (((s >> 16) & 0xFF) * da + 127) / 255;
                            uint32_t sg = (((s >> 8)  & 0xFF) * da + 127) / 255;
                            uint32_t sb = (( s        & 0xFF) * da + 127) / 255;
                            dstRow[col] = (da << 24) | (sr << 16) | (sg << 8) | sb;
                        }
                    }
                }
            }
        }

        // ==================== PASS D: FLOATING "COPY | REPLY" PILL & OUTER BORDER ====================
        float_bar_visible_ = false;
        float pillX = 0.0f, pillY = 0.0f, pillW = 132.0f, pillH = 28.0f;
        if (hasChatSelection() && !selecting_chat_ && !menu_open) {
            RECT selRel{};
            if (md_layout.getSelectionViewportRect(chat_sel_anchor_, chat_sel_pos_, answer_scroll, selRel)) {
                float centerX = (float)chatClipRc.left + (float)(selRel.left + selRel.right) * 0.5f;
                pillX = std::clamp(centerX - pillW * 0.5f, (float)(pad + 8), (float)w - (float)pad - pillW - 8.0f);
                pillY = (float)chatClipRc.top + (float)selRel.top - pillH - 6.0f;
                if (pillY < (float)chatClipRc.top + 4.0f) {
                    pillY = std::min((float)chatClipRc.bottom - pillH - 4.0f, (float)chatClipRc.top + (float)selRel.bottom + 6.0f);
                }

                float_bar_visible_ = true;
                float_bar_rc_   = { (LONG)pillX, (LONG)pillY, (LONG)(pillX + pillW), (LONG)(pillY + pillH) };
                float_copy_rc_  = { (LONG)pillX, (LONG)pillY, (LONG)(pillX + pillW * 0.5f), (LONG)(pillY + pillH) };
                float_reply_rc_ = { (LONG)(pillX + pillW * 0.5f), (LONG)pillY, (LONG)(pillX + pillW), (LONG)(pillY + pillH) };

                {
                    Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
                    Gdiplus::Graphics g(&canvas);
                    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

                    COLORREF barCol = isLight ? QpMarkdown::blendColor(config->bg_color, RGB(0, 0, 0), 16)
                                              : QpMarkdown::blendColor(config->bg_color, RGB(255, 255, 255), 24);
                    Gdiplus::GraphicsPath fp;
                    addRoundedRect(fp, pillX, pillY, pillW, pillH, 8.0f);
                    Gdiplus::SolidBrush fBg(QpMarkdown::toGdipColor(barCol, 252));
                    Gdiplus::Pen fPen(Gdiplus::Color(135, acR, acG, acB), 1.1f);
                    g.FillPath(&fBg, &fp);
                    g.DrawPath(&fPen, &fp);

                    Gdiplus::Pen midPen(Gdiplus::Color(48, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                    g.DrawLine(&midPen, pillX + pillW * 0.5f, pillY + 5.0f, pillX + pillW * 0.5f, pillY + pillH - 5.0f);

                    LineIcons::draw(g, LineIcons::IconKind::Copy, pillX + 10.0f, pillY + 8.5f, 11.0f, QpMarkdown::toGdipColor(fgCol, 220), 1.35f);
                    LineIcons::draw(g, LineIcons::IconKind::Chat, pillX + pillW * 0.5f + 9.0f, pillY + 8.5f, 11.0f, Gdiplus::Color(255, acR, acG, acB), 1.35f);
                }

                // Crisp GDI ClearType text inside the floating pill
                int savedDC = SaveDC(win_buf_dc);
                SetBkMode(win_buf_dc, TRANSPARENT);
                drawGdiTextBox(win_buf_dc, gdi_fonts_.pill, fgCol, L"Copy", pillX + 24.0f, pillY, 42.0f, pillH, 0, true, false);
                drawGdiTextBox(win_buf_dc, gdi_fonts_.pill, config->accent_color, L"Reply", pillX + pillW * 0.5f + 23.0f, pillY, 44.0f, pillH, 0, true, false);
                RestoreDC(win_buf_dc, savedDC);

                GdiFlush();
                uint32_t* px = static_cast<uint32_t*>(win_buf_bits);
                int x0 = std::clamp((int)pillX + 2, 0, w - 1);
                int x1 = std::clamp((int)(pillX + pillW) - 2, 0, w);
                int y0 = std::clamp((int)pillY + 2, 0, h - 1);
                int y1 = std::clamp((int)(pillY + pillH) - 2, 0, h);
                for (int row = y0; row < y1; ++row) {
                    for (int col = x0; col < x1; ++col) {
                        px[row * w + col] |= 0xFF000000u;
                    }
                }
            }
        }

        if (menu_open && !menu_items.empty()) {
            renderMenuOverlay(w, h, rad, mX, mY, mW, mH, mItemH, isLight, fgCol, acR, acG, acB);
        }

        {
            Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
            Gdiplus::Graphics g(&canvas);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
            drawOuterBorder(g, w, h, rad, isLight, acR, acG, acB);
            drawDragAndResizeChrome(g, w, h, isLight, mutCol, acR, acG, acB);
        }
    }

    void drawDragAndResizeChrome(Gdiplus::Graphics& g, int w, int h, bool isLight, COLORREF mutCol, BYTE acR, BYTE acG, BYTE acB) const {
        if (hasDragBar()) {
            bool active = drag_bar_hover_ || drag_win_active_;
            float barW = active ? 60.0f : 44.0f;
            float barH = 4.0f;
            float bx = ((float)w - barW) * 0.5f;
            float by = 5.0f;
            Gdiplus::GraphicsPath gp;
            addRoundedRect(gp, bx, by, barW, barH, 2.0f);
            Gdiplus::Color col = active
                ? Gdiplus::Color(235, acR, acG, acB)
                : (user_dragged_
                    ? Gdiplus::Color(155, acR, acG, acB)
                    : Gdiplus::Color(isLight ? 90 : 105, GetRValue(mutCol), GetGValue(mutCol), GetBValue(mutCol)));
            Gdiplus::SolidBrush br(col);
            g.FillPath(&br, &gp);
        }
        if (hasResizeCorners()) {
            auto drawGrip = [&](bool isRight, bool isBottom, bool hot) {
                Gdiplus::Color col = hot
                    ? Gdiplus::Color(235, acR, acG, acB)
                    : Gdiplus::Color(isLight ? 65 : 75, GetRValue(mutCol), GetGValue(mutCol), GetBValue(mutCol));
                Gdiplus::Pen pen(col, hot ? 1.6f : 1.2f);
                pen.SetStartCap(Gdiplus::LineCapRound);
                pen.SetEndCap(Gdiplus::LineCapRound);
                float sx = isRight ? (float)(w - 5) : 5.0f;
                float sy = isBottom ? (float)(h - 5) : 5.0f;
                float dirX = isRight ? -1.0f : 1.0f;
                float dirY = isBottom ? -1.0f : 1.0f;
                g.DrawLine(&pen, sx + dirX * 1.0f, sy + dirY * 6.0f, sx + dirX * 6.0f, sy + dirY * 1.0f);
                g.DrawLine(&pen, sx + dirX * 5.0f, sy + dirY * 8.0f, sx + dirX * 8.0f, sy + dirY * 5.0f);
            };
            bool tlHot = (hover_corner_ == ResizeCorner::TopLeft     || resize_corner_ == ResizeCorner::TopLeft);
            bool trHot = (hover_corner_ == ResizeCorner::TopRight    || resize_corner_ == ResizeCorner::TopRight);
            bool blHot = (hover_corner_ == ResizeCorner::BottomLeft  || resize_corner_ == ResizeCorner::BottomLeft);
            bool brHot = (hover_corner_ == ResizeCorner::BottomRight || resize_corner_ == ResizeCorner::BottomRight);
            // Always show subtle bottom corner grips; show top corner grips on hover/drag
            if (tlHot) drawGrip(false, false, true);
            if (trHot) drawGrip(true,  false, true);
            drawGrip(false, true, blHot);
            drawGrip(true,  true, brHot);
        }
    }

    ResizeCorner hitTestResizeCorner(POINT pt) const {
        if (!hasResizeCorners() || !hwnd) return ResizeCorner::None;
        int w = activeWinW();
        int h = std::max(48, (int)std::round(current_height));
        const int cs = RESIZE_CORNER_SZ;
        if (pt.x >= 0 && pt.x < cs && pt.y >= 0 && pt.y < cs) return ResizeCorner::TopLeft;
        if (pt.x >= w - cs && pt.x <= w && pt.y >= 0 && pt.y < cs) return ResizeCorner::TopRight;
        if (pt.x >= 0 && pt.x < cs && pt.y >= h - cs && pt.y <= h) return ResizeCorner::BottomLeft;
        if (pt.x >= w - cs && pt.x <= w && pt.y >= h - cs && pt.y <= h) return ResizeCorner::BottomRight;
        return ResizeCorner::None;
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

    int hitTestCodeCopy(POINT pt) const {
        if (!PtInRect(&last_chat_clip_rc, pt)) return -1;
        POINT rel{ pt.x - last_chat_clip_rc.left, pt.y - last_chat_clip_rc.top };
        for (int i = 0; i < (int)md_layout.code_copy_hits.size(); ++i) {
            if (PtInRect(&md_layout.code_copy_hits[i].rc, rel)) return i;
        }
        return -1;
    }

    int hitTestChatLink(POINT pt) const {
        if (!PtInRect(&last_chat_clip_rc, pt)) return -1;
        POINT rel{ pt.x - last_chat_clip_rc.left, pt.y - last_chat_clip_rc.top };
        for (int i = 0; i < (int)md_layout.link_hits.size(); ++i) {
            if (PtInRect(&md_layout.link_hits[i].rc, rel)) return i;
        }
        return -1;
    }

    int hitTestChatImageAction(POINT pt) const {
        if (!PtInRect(&last_chat_clip_rc, pt)) return -1;
        POINT rel{ pt.x - last_chat_clip_rc.left, pt.y - last_chat_clip_rc.top };
        for (int i = 0; i < (int)md_layout.image_action_hits.size(); ++i) {
            if (PtInRect(&md_layout.image_action_hits[i].rc, rel)) return i;
        }
        return -1;
    }

    int hitTestMenu(POINT pt) const {
        if (!menu_open || !PtInRect(&menu_box, pt)) return -1;
        int totalM = static_cast<int>(menu_items.size());
        int visM = std::min(totalM, MENU_MAX_VISIBLE);
        int topM = std::clamp(menu_scroll_top_, 0, std::max(0, totalM - visM));
        int rel = (pt.y - (menu_box.top + 5)) / curMenuItemH();
        if (rel >= 0 && rel < visM && (topM + rel) < totalM) return topM + rel;
        return -1;
    }

    void scrollFromTrackY(int ptY) {
        int trackH = answer_scroll_track.bottom - answer_scroll_track.top;
        if (trackH <= 1 || answer_max_scroll <= 0.0f) return;
        float ratio = std::clamp((float)(ptY - answer_scroll_track.top) / (float)trackH, 0.0f, 1.0f);
        target_scroll = ratio * answer_max_scroll;
        answer_scroll = target_scroll;
        user_scrolled_chat_ = (target_scroll < answer_max_scroll - 20.0f);
        presentLayered();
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
        case WM_MOUSEACTIVATE:
            if (self->no_focus_cb_mode_) {
                return MA_NOACTIVATE;
            }
            break;

        case WM_WINDOWPOSCHANGING: {
            auto* pos = reinterpret_cast<WINDOWPOS*>(lp);
            if (pos && self->is_visible && !(pos->flags & SWP_NOZORDER)) {
                if (pos->hwndInsertAfter != HWND_TOPMOST && !self->isOwnWindow(pos->hwndInsertAfter)) {
                    pos->hwndInsertAfter = HWND_TOPMOST;
                }
            }
            break;
        }

        case WM_DISPLAYCHANGE: {
            if (self->is_visible && self->has_custom_pos_) {
                int w = self->activeWinW();
                int ch = std::max(48, (int)std::round(self->current_height));
                clampRectInsideMonitor(self->custom_pos_x_, self->custom_pos_y_, w, ch,
                    self->role_ == WindowRole::Clipboard && !self->user_dragged_);
                self->presentLayered();
                self->ensureTopmost();
            }
            return 0;
        }

        case WM_SETCURSOR: {
            if (LOWORD(lp) == HTCLIENT) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(h, &pt);
                ResizeCorner rc = (self->resize_corner_ != ResizeCorner::None)
                    ? self->resize_corner_ : self->hitTestResizeCorner(pt);
                if (rc == ResizeCorner::TopLeft || rc == ResizeCorner::BottomRight) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZENWSE));
                    return TRUE;
                }
                if (rc == ResizeCorner::TopRight || rc == ResizeCorner::BottomLeft) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZENESW));
                    return TRUE;
                }
                if (self->drag_win_active_ || (self->hasDragBar() && PtInRect(&self->drag_bar_rc_, pt))) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                    return TRUE;
                }
            }
            break;
        }

        case WM_CAPTURECHANGED: {
            if (self->drag_win_active_ || self->resize_corner_ != ResizeCorner::None) {
                self->drag_win_active_ = false;
                self->resize_corner_ = ResizeCorner::None;
                self->presentLayered();
            }
            return 0;
        }

        case WM_REBIND_HOTKEY:
            if (HWND host = FindWindowW(L"QuickPaletteHostClass", nullptr)) {
                PostMessageW(host, WM_REBIND_HOTKEY, wp, lp);
            }
            return 0;

        case WM_ANSWER_READY:
            if (self->is_visible) {
                if (!self->selecting_chat_ && !self->hasChatSelection()) {
                    self->clearChatSelection();
                }
                self->recalcTargetHeight();
                self->presentLayered();
            } else if (self->preserved_chat_) {
                self->clearChatSelection();
                self->md_layout.invalidate();
                self->chat_cache.invalidate();
            } else {
                std::lock_guard<std::mutex> lock(self->answer_mtx);
                self->answer_open = false;
            }
            return 0;

        case WM_ICON_READY:
            if (self->is_visible && !self->isAnswerOpen()) {
                self->presentLayered();
            }
            return 0;

        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            if (self->menu_open && (int)self->menu_items.size() > MENU_MAX_VISIBLE) {
                int maxTop = static_cast<int>(self->menu_items.size()) - MENU_MAX_VISIBLE;
                self->menu_scroll_top_ = std::clamp(self->menu_scroll_top_ + (delta > 0 ? -2 : 2), 0, maxTop);
                self->presentLayered();
                return 0;
            }
            if (self->isChatMode() && !self->input_text.empty()) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(h, &pt);
                if (PtInRect(&self->input_box_rc_, pt)) {
                    float availW = std::max(140.0f, (float)self->activeWinW() - (float)(self->padOuter() * 2 + 24));
                    int totalLines = (int)self->wrapInputLines(self->input_text, availW).size();
                    int maxSc = std::max(0, totalLines - AI_INPUT_VISIBLE_LINES);
                    if (maxSc > 0) {
                        self->input_scroll_line_ = std::clamp(self->input_scroll_line_ + (delta > 0 ? -1 : 1), 0, maxSc);
                        self->presentLayered();
                        return 0;
                    }
                }
            }
            if (self->isAnswerOpen()) {
                if (self->answer_max_scroll > 0.0f) {
                    float step = self->computeMouseWheelStep(delta);
                    if (step != 0.0f) {
                        self->target_scroll = std::clamp(self->target_scroll + step, 0.0f, self->answer_max_scroll);
                        self->user_scrolled_chat_ = (self->target_scroll < self->answer_max_scroll - 20.0f);
                        if (!self->config->animations || !self->config->anim_scroll) {
                            self->answer_scroll = self->target_scroll;
                            self->presentLayered();
                        } else {
                            self->ensureAnimTimer();
                        }
                    }
                }
            } else {
                self->scrollListByWheel(delta);
            }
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

                if (self->sel_pill_init && self->isListBottomUp() && self->current_height != prevH) {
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

                if (std::abs(self->answer_scroll - self->target_scroll) > 0.4f) {
                    if (self->config->animations && self->config->anim_scroll) {
                        self->answer_scroll += (self->target_scroll - self->answer_scroll) * self->animLerpFactor(0.36f);
                        stillActive = true;
                    } else {
                        self->answer_scroll = self->target_scroll;
                    }
                    changed = true;
                } else if (self->answer_scroll != self->target_scroll) {
                    self->answer_scroll = self->target_scroll;
                    changed = true;
                }

                if (self->sel_pill_init && !self->results.empty() && !self->isAnswerOpen()) {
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
                if (self->config->caret_blink && !focusCharActive && !self->isHeaderHidden()) {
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
            bool ansOpen = self->isAnswerOpen();

            if (self->menu_open) {
                if (wp == VK_ESCAPE || wp == VK_LEFT) {
                    self->menu_open = false;
                    self->ai_picker_menu_ = false;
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

            if (ctrl && wp == 'O' && self->isChatMode()) {
                self->pickImagesForAi();
                return 0;
            }
            if (ctrl && wp == 'M' && self->isChatMode()) {
                self->openAiModelPickerMenu();
                return 0;
            }
            if (ctrl && wp == 'T' && self->isChatMode()) {
                self->cycleAiThinkingLevel();
                return 0;
            }
            if (ctrl && wp == 'R' && self->canRetryAiChat()) {
                self->openAiRetryModelMenu();
                return 0;
            }

            if (alt && self->config->show_quick_numbers && !ansOpen) {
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
                if (self->clip_viewer_open_) {
                    self->closeClipViewer();
                } else if (self->hasChatSelection()) {
                    self->clearChatSelection();
                    self->presentLayered();
                } else if (!self->quoted_ref_text_.empty()) {
                    self->quoted_ref_text_.clear();
                    self->recalcTargetHeight();
                    self->presentLayered();
                } else if (!self->attached_ai_images_.empty()) {
                    self->attached_ai_images_.clear();
                    self->recalcTargetHeight();
                    self->updateQuery();
                } else if (self->rename_mode) {
                    self->rename_mode = false;
                    self->active_chip.reset();
                    self->input_text.clear();
                    self->caret_pos = self->sel_anchor = 0;
                    self->updateQuery();
                } else {
                    self->hide(false);
                }
                return 0;
            }

            if (wp == VK_RETURN) {
                if (shift && self->isChatMode()) {
                    self->insertTextAtCaret(L"\n");
                    self->onInputEdited();
                } else {
                    self->executeSelected();
                }
                return 0;
            }

            if (ctrl && wp == 'A') {
                self->sel_anchor = 0;
                self->caret_pos = self->input_text.size();
                self->presentLayered();
                return 0;
            }
            if (ctrl && shift && wp == 'C') {
                if (ansOpen && !self->md_layout.latest_code_block.empty()) {
                    self->copied_code_snippet = self->md_layout.latest_code_block;
                    self->chat_cache.invalidate();
                    ShellUtils::copyTextToClipboard(h, self->copied_code_snippet);
                    self->presentLayered();
                }
                return 0;
            }
            if (ctrl && wp == 'C') {
                if (self->hasSelection()) {
                    size_t a = self->selStart(), b = self->selEnd();
                    ShellUtils::copyTextToClipboard(h, self->input_text.substr(a, b - a));
                } else if (ansOpen && self->hasChatSelection()) {
                    std::wstring selTxt = self->md_layout.getSelectedText(self->chat_sel_anchor_, self->chat_sel_pos_);
                    if (!selTxt.empty()) {
                        ShellUtils::copyTextToClipboard(h, selTxt);
                        {
                            std::lock_guard<std::mutex> lock(self->answer_mtx);
                            if (self->config->chat_show_model) self->answer_title = L"Copied selection";
                        }
                        self->presentLayered();
                    }
                } else if (ansOpen) {
                    std::wstring bodyCopy;
                    {
                        std::lock_guard<std::mutex> lock(self->answer_mtx);
                        bodyCopy = self->answer_body;
                        if (self->config->chat_show_model) self->answer_title = L"Copied";
                    }
                    ShellUtils::copyTextToClipboard(h, extractLatestReply(bodyCopy));
                    self->presentLayered();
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
                if (self->isChatMode() && !IsClipboardFormatAvailable(CF_UNICODETEXT) && ShellUtils::hasClipboardImage()) {
                    self->attachClipboardImageToAi();
                    return 0;
                }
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
                if (alt && self->isChatMode() && ansOpen) {
                    self->returnToRecentChats();
                    return 0;
                }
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
                if (!ctrl && !shift && !self->hasSelection() && self->caret_pos == self->input_text.size()
                    && !self->rename_mode && !ansOpen) {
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
                } else if (self->input_text.empty() && !ansOpen &&
                           self->selected_idx >= 0 && self->selected_idx < (int)self->results.size() &&
                           self->results[self->selected_idx].on_delete) {
                    auto delFn = self->results[self->selected_idx].on_delete;
                    delFn();
                }
                return 0;
            }

            if (wp == VK_DOWN || wp == VK_NEXT || wp == VK_UP || wp == VK_PRIOR) {
                bool isDown = (wp == VK_DOWN || wp == VK_NEXT);
                if (ansOpen) {
                    float baseFontPx = std::max(12.0f, static_cast<float>(self->config->font_size) - 2.0f);
                    float lineH = baseFontPx * QpMarkdown::spacingFactor(self->config->chat_line_spacing);
                    float viewH = static_cast<float>(self->last_chat_clip_rc.bottom - self->last_chat_clip_rc.top);
                    float mag = (wp == VK_NEXT || wp == VK_PRIOR)
                        ? std::max(lineH * 4.0f, viewH - lineH)
                        : (lineH * 2.0f);
                    self->target_scroll = std::clamp(self->target_scroll + (isDown ? mag : -mag), 0.0f, self->answer_max_scroll);
                    self->user_scrolled_chat_ = (self->target_scroll < self->answer_max_scroll - 20.0f);
                    if (!self->config->animations || !self->config->anim_scroll) {
                        self->answer_scroll = self->target_scroll;
                        self->presentLayered();
                    } else {
                        self->ensureAnimTimer();
                    }
                } else {
                    self->flushPendingQuery();
                    if (!self->results.empty()) {
                        int stepAmt = (wp == VK_NEXT || wp == VK_PRIOR) ? std::max(1, self->maxVisibleListRows() - 1) : 1;
                        int dir = isDown ? stepAmt : -stepAmt;
                        if (self->isListBottomUp()) dir = -dir;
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
                }
                return 0;
            }
            if (wp == VK_TAB) {
                self->flushPendingQuery();
                if (!self->current_ghost.empty() && !ansOpen) {
                    self->caret_pos = self->sel_anchor = self->input_text.size();
                    self->insertTextAtCaret(self->current_ghost);
                    self->updateQuery();
                } else if (!self->results.empty() && !ansOpen) {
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
            if (self->menu_open || self->no_focus_cb_mode_) return 0;
            self->caret_visible = true;
            // Windows translates Ctrl+Backspace into WM_CHAR 0x7F (ASCII DEL) — delete previous word cleanly!
            if (wp == 0x7F) {
                if (self->deletePreviousWord()) {
                    self->onInputEdited();
                }
                return 0;
            }
            if (wp == VK_BACK) {
                if (self->hasSelection()) {
                    self->deleteSelection();
                    self->onInputEdited();
                } else if (self->caret_pos > 0) {
                    if (GetKeyState(VK_CONTROL) & 0x8000) {
                        self->deletePreviousWord();
                    } else {
                        self->input_text.erase(self->caret_pos - 1, 1);
                        self->caret_pos--;
                        self->sel_anchor = self->caret_pos;
                    }
                    self->onInputEdited();
                } else if (!self->quoted_ref_text_.empty()) {
                    self->quoted_ref_text_.clear();
                    self->recalcTargetHeight();
                    self->presentLayered();
                } else if (!self->attached_ai_images_.empty()) {
                    self->attached_ai_images_.pop_back();
                    self->recalcTargetHeight();
                    self->updateQuery();
                } else if (self->role_ == WindowRole::Ai) {
                    // Standalone AI window: Backspace on empty box does nothing (never goes back to Palette)
                    return 0;
                } else if (self->direct_chip_mode_ && self->active_chip.has_value() && !self->rename_mode) {
                    // Opened directly via shortcut (e.g. Win+F): Backspace on empty box hides window
                    self->hide(false);
                } else if (self->active_chip.has_value() && !self->rename_mode) {
                    // Opened via Palette bang (e.g. f + Space): Backspace returns to normal Palette
                    self->active_chip.reset();
                    self->direct_chip_mode_ = false;
                    self->preserved_chat_ = false;
                    self->copied_code_snippet.clear();
                    self->clearChatSelection();
                    self->md_layout.invalidate();
                    self->chat_cache.invalidate();
                    {
                        std::lock_guard<std::mutex> lock(self->answer_mtx);
                        self->answer_open = false;
                        self->answer_scroll = 0.0f;
                        self->target_scroll = 0.0f;
                        self->answer_max_scroll = 0.0f;
                    }
                    // Guard so backing out of a Palette chip never wipes an active chat inside g_aiWin
                    if (self->plugins && self->role_ == WindowRole::Ai) {
                        for (auto& p : *self->plugins) p->onPaletteHide();
                    }
                    self->updateQuery();
                } else if (self->role_ == WindowRole::Palette && !self->rename_mode) {
                    // Empty Palette search box: fresh Backspace tap closes the Palette
                    if ((lp & (1 << 30)) == 0) {
                        self->hide(false);
                    }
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
            if (!self->menu_open && self->hasResizeCorners()) {
                ResizeCorner corner = self->hitTestResizeCorner(pt);
                if (corner != ResizeCorner::None) {
                    self->resize_corner_ = corner;
                    GetCursorPos(&self->resize_start_cursor_);
                    GetWindowRect(h, &self->resize_start_rect_);
                    SetCapture(h);
                    self->presentLayered();
                    return 0;
                }
            }
            if (!self->menu_open && self->hasDragBar() && PtInRect(&self->drag_bar_rc_, pt)) {
                self->drag_win_active_ = true;
                GetCursorPos(&self->drag_win_start_cursor_);
                GetWindowRect(h, &self->drag_win_start_rect_);
                SetCapture(h);
                self->presentLayered();
                return 0;
            }
            if (self->menu_open) {
                int mIdx = self->hitTestMenu(pt);
                if (mIdx >= 0) {
                    self->menu_idx = mIdx;
                    self->executeMenuAction();
                } else {
                    self->menu_open = false;
                    self->ai_picker_menu_ = false;
                    self->recalcTargetHeight();
                    self->presentLayered();
                }
                return 0;
            }

            if (self->float_bar_visible_ && PtInRect(&self->float_bar_rc_, pt)) {
                std::wstring selTxt = self->md_layout.getSelectedText(self->chat_sel_anchor_, self->chat_sel_pos_);
                if (!selTxt.empty()) {
                    if (PtInRect(&self->float_copy_rc_, pt)) {
                        ShellUtils::copyTextToClipboard(h, selTxt);
                        {
                            std::lock_guard<std::mutex> lock(self->answer_mtx);
                            if (self->config->chat_show_model) self->answer_title = L"Copied selection";
                        }
                        self->clearChatSelection();
                        self->presentLayered();
                    } else if (PtInRect(&self->float_reply_rc_, pt)) {
                        self->quoted_ref_text_ = selTxt;
                        self->clearChatSelection();
                        self->recalcTargetHeight();
                        self->updateQuery();
                    }
                }
                return 0;
            }

            // Attachment strip clicks (remove single image or '+' add more)
            for (size_t i = 0; i < self->attach_close_rcs_.size() && i < self->attached_ai_images_.size(); ++i) {
                if (PtInRect(&self->attach_close_rcs_[i], pt)) {
                    self->attached_ai_images_.erase(self->attached_ai_images_.begin() + static_cast<ptrdiff_t>(i));
                    self->recalcTargetHeight();
                    self->updateQuery();
                    return 0;
                }
            }
            if (!self->attached_ai_images_.empty() && PtInRect(&self->attach_add_rc_, pt)) {
                self->pickImagesForAi();
                return 0;
            }
            if (self->isChatMode() && !self->isHeaderHidden() && self->ai_back_btn_rc_.right > self->ai_back_btn_rc_.left &&
                PtInRect(&self->ai_back_btn_rc_, pt)) {
                self->returnToRecentChats();
                return 0;
            }
            if (self->isChatMode() && !self->isHeaderHidden() && PtInRect(&self->action_btn_rc_, pt)) {
                if (self->isAiGenerating()) {
                    self->stopAiGeneration();
                } else {
                    self->executeSelected();
                }
                return 0;
            }
            if (self->isChatMode() && !self->isHeaderHidden() && PtInRect(&self->attach_btn_rc_, pt)) {
                self->pickImagesForAi();
                return 0;
            }
            if (self->isChatMode() && !self->isHeaderHidden() && self->retry_btn_rc_.right > self->retry_btn_rc_.left &&
                PtInRect(&self->retry_btn_rc_, pt)) {
                self->openAiRetryModelMenu();
                return 0;
            }
            if (self->isChatMode() && !self->isHeaderHidden() &&
                PtInRect(&self->model_pill_rc_, pt)) {
                self->openAiModelPickerMenu();
                return 0;
            }

            if (!self->quoted_ref_text_.empty() && PtInRect(&self->quote_bar_close_rc_, pt)) {
                self->quoted_ref_text_.clear();
                self->recalcTargetHeight();
                self->updateQuery();
                return 0;
            }

            if (!self->isHeaderHidden() && self->config->show_settings_icon && PtInRect(&self->gear_rect, pt)) {
                self->openSettingsDirectly();
                return 0;
            }

            // Inline AI image actions (Copy Image / Open Image)
            int imgActIdx = self->hitTestChatImageAction(pt);
            if (imgActIdx >= 0 && imgActIdx < (int)self->md_layout.image_action_hits.size()) {
                const auto& act = self->md_layout.image_action_hits[imgActIdx];
                if (act.is_open) {
                    ShellExecuteW(nullptr, L"open", act.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                } else {
                    if (ShellUtils::copyImageFileToClipboard(h, act.path)) {
                        self->copied_code_snippet = act.path;
                        self->chat_cache.invalidate();
                        self->presentLayered();
                    }
                }
                return 0;
            }

            int copyIdx = self->hitTestCodeCopy(pt);
            if (copyIdx >= 0 && copyIdx < (int)self->md_layout.code_copy_hits.size()) {
                self->copied_code_snippet = self->md_layout.code_copy_hits[copyIdx].code;
                self->chat_cache.invalidate();
                ShellUtils::copyTextToClipboard(h, self->copied_code_snippet);
                self->presentLayered();
                return 0;
            }

            int dIdx = self->hitTestDock(pt);
            if (dIdx >= 0 && dIdx < (int)self->dock_actions.size()) {
                auto fn = self->dock_actions[dIdx].fn;
                if (fn) fn();
                return 0;
            }

            if (self->clip_viewer_open_) {
                if (PtInRect(&self->clip_back_rc_, pt)) {
                    self->closeClipViewer();
                    return 0;
                }
                if (PtInRect(&self->clip_copy_rc_, pt)) {
                    ShellUtils::copyTextToClipboard(h, self->clip_viewer_text_);
                    return 0;
                }
                if (PtInRect(&self->clip_paste_rc_, pt)) {
                    auto fn = self->clip_viewer_paste_fn_;
                    if (self->role_ == WindowRole::Clipboard && self->user_dragged_) {
                        self->closeClipViewer();
                    } else {
                        self->hide(false);
                    }
                    if (fn) fn();
                    return 0;
                }
            }

            if (self->isListScrollable() && PtInRect(&self->list_scroll_track_, pt)) {
                self->dragging_list_scrollbar_ = true;
                if (!self->no_focus_cb_mode_) SetCapture(h);
                self->scrollListFromTrackY(pt.y);
                return 0;
            }

            if (self->answer_max_scroll > 1.0f && PtInRect(&self->answer_scroll_track, pt)) {
                self->dragging_scrollbar = true;
                SetCapture(h);
                self->scrollFromTrackY(pt.y);
                return 0;
            }

            if (self->isAnswerOpen() && PtInRect(&self->last_chat_clip_rc, pt)) {
                float docX = (float)(pt.x - self->last_chat_clip_rc.left);
                float docY = (float)(pt.y - self->last_chat_clip_rc.top) + self->answer_scroll;
                size_t charIdx = self->md_layout.hitTestChar(docX, docY);

                DWORD nowMs = GetTickCount();
                bool isDblClick = (nowMs - self->last_chat_click_ms_ <= GetDoubleClickTime()) &&
                                  (std::abs((int)(pt.x - self->last_chat_click_pt_.x)) <= 5) &&
                                  (std::abs((int)(pt.y - self->last_chat_click_pt_.y)) <= 5);
                self->last_chat_click_ms_ = nowMs;
                self->last_chat_click_pt_ = pt;

                if (isDblClick) {
                    auto [wa, wb] = self->md_layout.wordBoundsAt(charIdx);
                    self->chat_sel_anchor_ = wa;
                    self->chat_sel_pos_ = wb;
                    self->selecting_chat_ = false;
                    self->presentLayered();
                } else {
                    self->chat_sel_anchor_ = charIdx;
                    self->chat_sel_pos_ = charIdx;
                    self->selecting_chat_ = true;
                    SetCapture(h);
                    self->presentLayered();
                }
                return 0;
            }

            if (self->hasChatSelection()) {
                self->clearChatSelection();
                self->presentLayered();
            }

            int idx = self->hitTestRow(pt);
            if (idx >= 0) {
                self->selected_idx = idx;
                self->dragging_candidate = true;
                self->drag_start_pt = pt;
                self->drag_item_idx = idx;
                if (!self->no_focus_cb_mode_) SetCapture(h);
                self->presentLayered();
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            if (self->drag_win_active_) {
                POINT cur{};
                GetCursorPos(&cur);
                int dx = cur.x - self->drag_win_start_cursor_.x;
                int dy = cur.y - self->drag_win_start_cursor_.y;
                if (std::abs(dx) >= 2 || std::abs(dy) >= 2) {
                    self->user_dragged_ = true;
                    self->has_custom_pos_ = true;
                }
                int nx = self->drag_win_start_rect_.left + dx;
                int ny = self->drag_win_start_rect_.top + dy;
                int ww = self->drag_win_start_rect_.right - self->drag_win_start_rect_.left;
                int wh = self->drag_win_start_rect_.bottom - self->drag_win_start_rect_.top;
                clampRectInsideMonitor(nx, ny, ww, wh, false);
                self->custom_pos_x_ = nx;
                self->custom_pos_y_ = ny;
                SetWindowPos(h, HWND_TOPMOST, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
                return 0;
            }
            if (self->resize_corner_ != ResizeCorner::None) {
                POINT cur{};
                GetCursorPos(&cur);
                int dx = cur.x - self->resize_start_cursor_.x;
                int dy = cur.y - self->resize_start_cursor_.y;
                RECT wa = getWorkAreaForPoint(cur);
                int maxW = std::max(AI_MIN_W, static_cast<int>(wa.right - wa.left) - 16);
                int minH = std::max(AI_MIN_H, self->topBarH() + self->effectiveHeaderH() + self->attachBarHeight() + self->quoteBarHeight() + 64);
                int maxH = std::max(minH, static_cast<int>(wa.bottom - wa.top) - 16);

                int l = self->resize_start_rect_.left;
                int t = self->resize_start_rect_.top;
                int r = self->resize_start_rect_.right;
                int b = self->resize_start_rect_.bottom;

                if (self->resize_corner_ == ResizeCorner::TopLeft || self->resize_corner_ == ResizeCorner::BottomLeft) {
                    l = std::clamp(l + dx, r - maxW, r - AI_MIN_W);
                } else {
                    r = std::clamp(r + dx, l + AI_MIN_W, l + maxW);
                }
                if (self->resize_corner_ == ResizeCorner::TopLeft || self->resize_corner_ == ResizeCorner::TopRight) {
                    t = std::clamp(t + dy, b - maxH, b - minH);
                } else {
                    b = std::clamp(b + dy, t + minH, t + maxH);
                }

                int newW = r - l;
                int newH = b - t;
                if (newW != self->ai_custom_w_ || newH != self->ai_custom_h_ || l != self->custom_pos_x_ || t != self->custom_pos_y_) {
                    self->user_dragged_ = true;
                    self->has_custom_pos_ = true;
                    self->custom_pos_x_ = l;
                    self->custom_pos_y_ = t;
                    self->ai_custom_w_ = newW;
                    self->ai_custom_h_ = newH;
                    self->current_height = self->target_height = static_cast<float>(newH);
                    self->recalcTargetHeight();
                    self->presentLayered();
                }
                return 0;
            }
            if (self->hasDragBar() || self->hasResizeCorners()) {
                bool newDragHover = self->hasDragBar() && !self->menu_open && PtInRect(&self->drag_bar_rc_, pt);
                ResizeCorner newCornerHover = self->hasResizeCorners() && !self->menu_open ? self->hitTestResizeCorner(pt) : ResizeCorner::None;
                if (newDragHover != self->drag_bar_hover_ || newCornerHover != self->hover_corner_) {
                    self->drag_bar_hover_ = newDragHover;
                    self->hover_corner_ = newCornerHover;
                    self->presentLayered();
                }
            }
            if (self->dragging_list_scrollbar_) {
                self->scrollListFromTrackY(pt.y);
                return 0;
            }
            if (self->dragging_scrollbar) {
                self->scrollFromTrackY(pt.y);
                return 0;
            }
            if (self->selecting_chat_) {
                float docX = (float)(pt.x - self->last_chat_clip_rc.left);
                float docY = (float)(pt.y - self->last_chat_clip_rc.top) + self->answer_scroll;
                size_t newPos = self->md_layout.hitTestChar(docX, docY);
                if (newPos != self->chat_sel_pos_) {
                    self->chat_sel_pos_ = newPos;
                    self->presentLayered();
                }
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
            if (!self->no_focus_cb_mode_ && self->dragging_candidate &&
                self->drag_item_idx >= 0 && self->drag_item_idx < (int)self->results.size()) {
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
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            if (self->drag_win_active_) {
                self->drag_win_active_ = false;
                ReleaseCapture();
                self->presentLayered();
                self->ensureTopmost();
                self->notifyHostSyncHooks();
                return 0;
            }
            if (self->resize_corner_ != ResizeCorner::None) {
                self->resize_corner_ = ResizeCorner::None;
                ReleaseCapture();
                self->presentLayered();
                self->ensureTopmost();
                self->notifyHostSyncHooks();
                return 0;
            }
            if (self->dragging_list_scrollbar_) {
                self->dragging_list_scrollbar_ = false;
                if (!self->no_focus_cb_mode_) ReleaseCapture();
                self->presentLayered();
                return 0;
            }
            if (self->dragging_scrollbar) {
                self->dragging_scrollbar = false;
                ReleaseCapture();
                self->presentLayered();
                return 0;
            }
            if (self->selecting_chat_) {
                self->selecting_chat_ = false;
                ReleaseCapture();
                if (!self->hasChatSelection()) {
                    int linkIdx = self->hitTestChatLink(pt);
                    if (linkIdx >= 0 && linkIdx < (int)self->md_layout.link_hits.size()) {
                        std::wstring url = self->md_layout.link_hits[linkIdx].url;
                        std::wstring low = toLower(url);
                        if (low.rfind(L"http://", 0) == 0 || low.rfind(L"https://", 0) == 0) {
                            ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                        }
                    }
                }
                self->presentLayered();
                return 0;
            }
            if (self->dragging_candidate) {
                self->dragging_candidate = false;
                if (!self->no_focus_cb_mode_) ReleaseCapture();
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
            if (LOWORD(wp) == WA_INACTIVE && self->is_visible && !self->no_focus_cb_mode_) {
                HWND newFg = reinterpret_cast<HWND>(lp);
                bool toOwnOrSettings = self->isOwnOrSettingsWindow(newFg);
                if (!toOwnOrSettings && !self->user_dragged_ && !self->drag_win_active_ &&
                    self->resize_corner_ == ResizeCorner::None) {
                    self->hide(self->role_ == WindowRole::Ai && self->isAnswerOpen());
                }
            } else if (LOWORD(wp) != WA_INACTIVE && self->is_visible) {
                self->ensureTopmost();
            }
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
};
