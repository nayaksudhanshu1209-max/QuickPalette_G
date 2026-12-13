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
#include <unordered_set>
#include "plugin_api.h"
#include "config.h"
#include "shell_utils.h"
#include "line_icons.h"
#include "markdown_renderer.h"

class PaletteWindow {
public:
    static constexpr int RECENT_HDR_H = 24;
    static constexpr int DOCK_H = 44;
    static constexpr int QUOTE_BAR_H = 34;
    static constexpr int ATTACH_BAR_H = 54;
    static constexpr int MAX_AI_IMAGES = 5;
    static constexpr int MAX_INPUT_LINES = 4;
    static constexpr size_t MAX_INPUT_CHARS = 4096;
    static constexpr int MENU_ITEM_H = 34;
    static constexpr int MENU_W = 236;
    static constexpr int MODEL_MENU_W = 308;
    static constexpr int TIMER_ANIM = 1;
    static constexpr int TIMER_CARET = 2;
    static constexpr int TIMER_QUERY = 3;
    static constexpr UINT WM_REBIND_HOTKEY      = WM_APP + 2;
    static constexpr UINT WM_SYNC_NOFOCUS_HOOKS = WM_APP + 6;
    static constexpr UINT WM_ANSWER_READY       = WM_APP + 10;
    static constexpr UINT WM_ICON_READY         = WM_APP + 11;
    static constexpr UINT WM_RESTORE_QUERY      = WM_APP + 12;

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

    // Previous foreground window & active monitor tracking
    HWND prev_fg_hwnd_ = nullptr;
    RECT active_work_rc_{};
    bool prev_had_text_cursor_ = false;
    bool no_focus_cb_mode_ = false;

    struct MenuAction {
        std::wstring label;
        std::function<void()> fn;
    };
    bool menu_open = false;
    int menu_idx = 0;
    std::vector<MenuAction> menu_items;
    RECT menu_box{};

    // In-chat quick model switcher popover (clickable header pill & Ctrl+M)
    bool model_menu_open_ = false;
    int model_menu_idx_ = 0;
    std::vector<AiModelMenuItem> model_menu_items_;
    RECT model_menu_box_{};
    RECT model_tag_rc_{};
    bool hover_model_tag_ = false;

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
    static constexpr ULONGLONG kAiResumeTimeoutMs = 60000ULL;
    ULONGLONG preserved_chat_hide_ms_ = 0;

    struct AiChatDraft {
        std::wstring input;
        std::wstring quote;
    };
    std::unordered_map<uint64_t, AiChatDraft> ai_chat_drafts_;
    int list_scroll_offset_ = 0;
    std::wstring answer_title;
    std::wstring answer_body;
    std::wstring copied_code_snippet;
    std::wstring pending_restore_query_;
    mutable std::mutex answer_mtx;
    QpMarkdown::DocumentLayout md_layout;
    QpMarkdown::ViewportCache chat_cache;
    float answer_scroll = 0.0f;
    float target_scroll = 0.0f;
    float answer_max_scroll = 0.0f;
    float answer_content_h = 0.0f;
    bool answer_auto_scroll = true;
    RECT answer_scroll_track{};
    bool dragging_scrollbar = false;

    // Multi-image AI attachment strip (up to 5 images per prompt)
    std::vector<std::wstring> attached_ai_images_;
    std::unordered_set<std::wstring> temp_pasted_images_;
    std::vector<RECT> attach_close_rcs_;
    RECT attach_add_rc_{};
    RECT attach_btn_rc_{};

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

    // Search input mouse click/drag caret state
    struct WrappedLine {
        std::wstring text;
        size_t start_idx = 0;
    };
    std::vector<WrappedLine> last_wrapped_input_;
    RECT input_hit_rc_{};
    float input_cursor_x_ = 0.0f;
    float input_text_y_ = 0.0f;
    float input_line_h_ = 22.0f;
    bool selecting_input_ = false;
    bool modal_dialog_open_ = false;

    // Subtle Apple-style hover feedback
    int hover_row_idx_ = -1;
    bool hover_gear_ = false;
    bool hover_attach_ = false;
    bool mouse_tracked_ = false;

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
        cleanupTempPastedImages();
        destroyBackbuffer();
        destroyCharMeasure();
        gdi_fonts_.destroy();
    }

    bool isNoFocusClipboardActive() const {
        return is_visible && no_focus_cb_mode_;
    }

    bool create(HINSTANCE hInst, AppConfig* cfg, std::vector<std::unique_ptr<IPlugin>>* plugList) {
        config = cfg;
        plugins = plugList;
        current_header_h = config->header_height;
        rebuildDockActions();
        refreshActiveWorkArea();

        int initialH = computeCollapsedHeight();
        current_height = static_cast<float>(initialH);
        target_height = static_cast<float>(initialH);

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
            x, y, effectiveWinWidth(), initialH,
            nullptr, nullptr, hInst, this
        );
        if (!hwnd) return false;

        ShellUtils::preparePerPixelLayeredWindow(hwnd);
        LineIcons::AppIconCache::instance().setNotifyWindow(hwnd, WM_ICON_READY);

        ctx.config = config;
        ctx.main_hwnd = hwnd;
        ctx.plugins = plugins;
        ctx.hide_palette = [this]() { hide(false); };
        ctx.reload_config = [this]() {
            config->load();
            ShellUtils::setRunAtStartup(config->run_at_startup);
            rebuildDockActions();
            applyAppearance();
            for (auto& p : *plugins) p->onConfigReload(ctx);
            updateQuery();
        };
        ctx.refresh_results = [this]() { updateQuery(); };
        ctx.activate_chip = [this](const std::wstring& trig) {
            activateChipInternal(trig);
        };
        ctx.attach_ai_image = [this](const std::wstring& imgPath) {
            attachImageToAiFromExternal(imgPath);
        };
        ctx.show_answer_card = [this](const std::wstring& title, const std::wstring& body) {
            {
                std::lock_guard<std::mutex> lock(answer_mtx);
                answer_title = title;
                answer_body = body;
                answer_open = true;
                answer_auto_scroll = true;
            }
            if (hwnd && IsWindow(hwnd)) {
                PostMessageW(hwnd, WM_ANSWER_READY, 0, 0);
            }
        };
        ctx.restore_ai_query = [this](const std::wstring& q) {
            {
                std::lock_guard<std::mutex> lock(answer_mtx);
                pending_restore_query_ = q;
            }
            if (hwnd && IsWindow(hwnd)) {
                PostMessageW(hwnd, WM_RESTORE_QUERY, 0, 0);
            }
        };

        ctx.open_settings = [this]() { openSettingsDirectly(); };
        ctx.clear_icon_cache = [this]() {
            clearAppIconCacheIfPresent(LineIcons::AppIconCache::instance(), 0);
            if (is_visible) presentLayered();
        };
        ctx.exit_app = [this]() {
            hide(false);
            PostQuitMessage(0);
        };
        ctx.on_ai_session_opened = [this](uint64_t chatId) {
            restoreAiDraftForChat(chatId);
            updateQuery();
        };

        for (auto& p : *plugins) p->init(ctx);
        applyAppearance();
        return true;
    }

    void applyAppearance() {
        ShellUtils::preparePerPixelLayeredWindow(hwnd);
        char_width_cache_.clear();
        gdi_fonts_.destroy();
        md_layout.invalidate();
        chat_cache.invalidate();
        if (is_visible) {
            current_alpha = static_cast<float>(config->opacity);
            presentLayered();
        }
    }

    void toggle() {
        if (is_visible) hide(isChatMode());
        else show();
    }

    void show() {
        HWND fg = GetForegroundWindow();
        if (fg && fg != hwnd) {
            wchar_t cls[64]{};
            GetClassNameW(fg, cls, 64);
            if (wcscmp(cls, L"QuickPaletteHostClass") != 0 && wcscmp(cls, L"QuickPaletteWindowClass") != 0) {
                prev_fg_hwnd_ = fg;
            }
        }
        refreshActiveWorkArea();

        exitNoFocusClipboardMode(false);
        cancelPendingQuery();
        menu_open = false;
        model_menu_open_ = false;
        rename_mode = false;
        rename_target_path.clear();
        dragging_scrollbar = false;
        selecting_input_ = false;
        dock_hover_idx = -1;
        hover_row_idx_ = -1;
        hover_gear_ = false;
        hover_attach_ = false;
        hover_model_tag_ = false;
        mouse_tracked_ = false;
        prev_had_text_cursor_ = false;

        bool withinResumeWindow = preserved_chat_ && isChatMode() &&
            (preserved_chat_hide_ms_ > 0) &&
            ((GetTickCount64() - preserved_chat_hide_ms_) <= kAiResumeTimeoutMs);

        if (preserved_chat_ && !withinResumeWindow) {
            // 60-second timer expired: preserve unsent query in per-chat draft, then reset AI session
            saveCurrentAiDraft();
            if (plugins) {
                for (auto& p : *plugins) p->onPaletteHide();
            }
        }

        bool resumeChat = withinResumeWindow;
        preserved_chat_ = false;
        preserved_chat_hide_ms_ = 0;

        if (resumeChat) {
            md_layout.invalidate();
            chat_cache.invalidate();
            recalcTargetHeight();
            current_height = target_height;
            if (!input_text.empty() || !attached_ai_images_.empty()) {
                query_pending_ = true;
            }
        } else {
            input_text.clear();
            caret_pos = 0;
            sel_anchor = 0;
            active_chip.reset();
            results.clear();
            selected_idx = 0;
            list_scroll_offset_ = 0;
            dock_selected_idx = 0;
            sel_pill_init = false;
            current_ghost.clear();
            copied_code_snippet.clear();
            clearChatSelection();
            quoted_ref_text_.clear();
            cleanupTempPastedImages();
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
            }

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
        }

        bool useFade = config->animations && config->anim_fade;
        current_alpha = useFade ? 18.0f : static_cast<float>(config->opacity);

        ShellUtils::preparePerPixelLayeredWindow(hwnd);

        is_visible = true;
        caret_visible = true;
        presentLayered();

        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);

        if (useFade && current_alpha < static_cast<float>(config->opacity)) {
            ensureAnimTimer();
        } else {
            stopAnimTimer();
        }

        if (config->caret_blink) {
            SetTimer(hwnd, TIMER_CARET, 530, nullptr);
        } else {
            KillTimer(hwnd, TIMER_CARET);
        }
    }

    void hide(bool preserveChat = false) {
        bool keepChat = preserveChat && isChatMode();

        if (no_focus_cb_mode_) {
            exitNoFocusClipboardMode(false);
        }

        is_visible = false;
        menu_open = false;
        model_menu_open_ = false;
        rename_mode = false;
        dragging_scrollbar = false;
        dragging_candidate = false;
        selecting_chat_ = false;
        selecting_input_ = false;
        sel_pill_init = false;
        dock_hover_idx = -1;
        hover_row_idx_ = -1;
        hover_gear_ = false;
        hover_attach_ = false;
        hover_model_tag_ = false;
        mouse_tracked_ = false;
        prev_had_text_cursor_ = false;
        cancelPendingQuery();
        stopAnimTimer();
        KillTimer(hwnd, TIMER_CARET);
        chat_cache.destroy();
        gdi_fonts_.destroy();

        if (keepChat) {
            saveCurrentAiDraft();
            preserved_chat_ = true;
            preserved_chat_hide_ms_ = GetTickCount64();
        } else {
            if (isChatMode()) saveCurrentAiDraft(); // Keep unsent query draft even on Esc
            preserved_chat_ = false;
            preserved_chat_hide_ms_ = 0;
            list_scroll_offset_ = 0;
            copied_code_snippet.clear();
            clearChatSelection();
            quoted_ref_text_.clear();
            cleanupTempPastedImages();
            attached_ai_images_.clear();
            md_layout.invalidate();
            {
                std::lock_guard<std::mutex> lock(answer_mtx);
                answer_open = false;
                answer_scroll = 0.0f;
                target_scroll = 0.0f;
                answer_max_scroll = 0.0f;
            }
            if (plugins) {
                for (auto& p : *plugins) p->onPaletteHide();
            }
        }
        ShowWindow(hwnd, SW_HIDE);
        notifyHostSyncHooks();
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
                menu_idx = (menu_idx + 1) % static_cast<int>(menu_items.size());
                presentLayered();
            } else if (vk == VK_UP) {
                menu_idx = (menu_idx - 1 + static_cast<int>(menu_items.size())) % static_cast<int>(menu_items.size());
                presentLayered();
            } else if (vk == VK_RETURN || vk == VK_RIGHT) {
                executeMenuAction();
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
            if (selected_idx >= 0 && selected_idx < static_cast<int>(results.size()) && results[selected_idx].on_delete) {
                auto delFn = results[selected_idx].on_delete;
                delFn();
            }
            return;
        }
        if (vk == 'P' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            if (selected_idx >= 0 && selected_idx < static_cast<int>(results.size()) && results[selected_idx].on_pin) {
                auto pinFn = results[selected_idx].on_pin;
                pinFn();
            }
            return;
        }
        if (vk == VK_UP || vk == VK_DOWN || vk == VK_PRIOR || vk == VK_NEXT || vk == VK_TAB) {
            if (!results.empty()) {
                int n = static_cast<int>(results.size());
                if (vk == VK_PRIOR || vk == VK_NEXT) {
                    int step = std::max(1, config->max_results - 1);
                    int dir = (vk == VK_NEXT) ? 1 : -1;
                    if (isInputAtBottom()) dir = -dir;
                    selected_idx = std::clamp(selected_idx + dir * step, 0, n - 1);
                } else {
                    int dir = (vk == VK_UP) ? -1 : 1;
                    if (isInputAtBottom() && vk != VK_TAB) dir = -dir;
                    selected_idx = (selected_idx + dir + n) % n;
                }
                ensureSelectedRowVisible();
                if (!config->animations || !config->anim_selection) {
                    int hdrTop = 0; float dY = 0.0f; std::vector<float> rYs; std::vector<CatHeader> chs;
                    computeLayoutMetrics(static_cast<int>(std::round(current_height)), hdrTop, dY, rYs, chs);
                    if (selected_idx < static_cast<int>(rYs.size()) && rYs[selected_idx] > -5000.0f) {
                        sel_pill_y = rYs[selected_idx];
                    }
                } else {
                    ensureAnimTimer();
                }
                presentLayered();
            }
            return;
        }
    }

    void updateQuery() {
        cancelPendingQuery();
        bool keepChatActive = (active_chip.has_value() && active_chip->trigger == L"?");
        if (!keepChatActive) {
            preserved_chat_ = false;
            model_menu_open_ = false;
            hover_model_tag_ = false;
            clearChatSelection();
            quoted_ref_text_.clear();
            cleanupTempPastedImages();
            attached_ai_images_.clear();
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            target_scroll = 0.0f;
            answer_max_scroll = 0.0f;
            md_layout.invalidate();
            chat_cache.invalidate();
        }

        if (rename_mode) {
            current_header_h = computeHeaderHeight();
            target_height = static_cast<float>(current_header_h);
            if (!config->animations || !config->anim_height) {
                current_height = target_height;
            } else if (std::abs(current_height - target_height) > 0.6f) {
                ensureAnimTimer();
            }
            presentLayered();
            return;
        }

        menu_open = false;
        hover_row_idx_ = -1;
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

            for (auto& r : results) {
                r.score += config->getFrecencyBoost(input_text, r.id);
            }

            std::stable_sort(results.begin(), results.end(), [](const SearchResult& a, const SearchResult& b) {
                bool aWeb = (a.category == L"Web");
                bool bWeb = (b.category == L"Web");
                if (aWeb != bWeb) return !aWeb;
                return a.score > b.score;
            });

            if (!active_chip.has_value()) {
                // 2-Pass per-category quotas + dynamic refill (0-limit categories never refill)
                applyRootCategoryQuotas(results);
                list_scroll_offset_ = 0;

                // Zero-match fallbacks: #1 Search Google (default Enter), #2 Ask AI (lower precedence)
                if (results.empty()) {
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
                        r.score = 100;
                        r.accent = accent;
                        r.on_execute = [url]() {
                            ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                        };
                        results.push_back(std::move(r));

                        if (ctx.ask_ai_direct) {
                            std::wstring qCopy = trimmed;
                            SearchResult askR;
                            askR.id = L"fallback:ask_ai";
                            askR.title = L"Ask AI: \"" + qCopy + L"\"";
                            askR.subtitle = L"Start a fresh Gemini chat and send immediately";
                            askR.category = L"AI";
                            askR.badge = L"AI";
                            askR.score = 99; // Strictly lower precedence than Google Search
                            askR.keep_open = true;
                            askR.accent = RGB(139, 92, 246);
                            askR.on_execute = [this, qCopy]() {
                                preserved_chat_ = false;
                                preserved_chat_hide_ms_ = 0;
                                active_chip = ChipInfo{ L"?", L"Ask", RGB(139, 92, 246) };
                                input_text.clear();
                                caret_pos = sel_anchor = 0;
                                quoted_ref_text_.clear();
                                cleanupTempPastedImages();
                                attached_ai_images_.clear();
                                clearChatSelection();
                                list_scroll_offset_ = 0;
                                selected_idx = 0;
                                if (ctx.ask_ai_direct) {
                                    ctx.ask_ai_direct(qCopy);
                                }
                                updateQuery();
                            };
                            results.push_back(std::move(askR));
                        }
                    }
                }
            } else if (isScrollableListActive()) {
                // Keep ALL matching items for 'cb' and '?' Recent Chats (viewport scrolls)
                clampListScroll();
            } else {
                if (static_cast<int>(results.size()) > config->max_results)
                    results.resize(static_cast<size_t>(config->max_results));
                list_scroll_offset_ = 0;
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

        if (results.empty()) {
            sel_pill_init = false;
            selected_idx = 0;
            list_scroll_offset_ = 0;
        } else if (isScrollableListActive()) {
            selected_idx = std::clamp(selected_idx, 0, static_cast<int>(results.size()) - 1);
            ensureSelectedRowVisible();
        } else {
            selected_idx = 0;
            list_scroll_offset_ = 0;
        }

        recalcTargetHeight();
        presentLayered();
    }
    
    private:

    template <typename T>
    static auto clearAppIconCacheIfPresent(T& cache, int) -> decltype(cache.clear(), void()) {
        cache.clear();
    }
    template <typename T>
    static void clearAppIconCacheIfPresent(T&, long) {}

    uint64_t getCurrentAiChatId() const {
        return ctx.get_active_ai_chat_id ? ctx.get_active_ai_chat_id() : 0;
    }

    bool isScrollableListActive() const {
        if (!active_chip.has_value() || isAnswerOpen()) return false;
        if (active_chip->trigger == L"cb") return true;
        if (active_chip->trigger == L"?" && input_text.empty()) return true;
        return false;
    }

    int maxListScrollOffset() const {
        if (!isScrollableListActive()) return 0;
        int vis = std::max(1, config ? config->max_results : 8);
        return std::max(0, static_cast<int>(results.size()) - vis);
    }

    void clampListScroll() {
        list_scroll_offset_ = std::clamp(list_scroll_offset_, 0, maxListScrollOffset());
    }

    void getVisibleRange(int& outStart, int& outEnd) const {
        int total = static_cast<int>(results.size());
        if (!isScrollableListActive()) {
            outStart = 0;
            outEnd = total;
            return;
        }
        int vis = std::max(1, config ? config->max_results : 8);
        int maxOff = std::max(0, total - vis);
        outStart = std::clamp(list_scroll_offset_, 0, maxOff);
        outEnd = std::min(total, outStart + vis);
    }

    void ensureSelectedRowVisible() {
        if (!isScrollableListActive()) {
            list_scroll_offset_ = 0;
            return;
        }
        int vis = std::max(1, config ? config->max_results : 8);
        if (selected_idx < list_scroll_offset_) {
            list_scroll_offset_ = selected_idx;
        } else if (selected_idx >= list_scroll_offset_ + vis) {
            list_scroll_offset_ = selected_idx - vis + 1;
        }
        clampListScroll();
    }

    void saveCurrentAiDraft() {
        if (!isChatMode()) return;
        uint64_t id = getCurrentAiChatId();
        if (input_text.empty() && quoted_ref_text_.empty()) {
            ai_chat_drafts_.erase(id);
        } else {
            ai_chat_drafts_[id] = AiChatDraft{ input_text, quoted_ref_text_ };
        }
    }

    void restoreAiDraftForChat(uint64_t chatId) {
        auto it = ai_chat_drafts_.find(chatId);
        if (it != ai_chat_drafts_.end()) {
            input_text = it->second.input;
            quoted_ref_text_ = it->second.quote;
            caret_pos = sel_anchor = input_text.size();
        } else {
            input_text.clear();
            quoted_ref_text_.clear();
            caret_pos = sel_anchor = 0;
        }
    }

    void startFreshAiChat() {
        if (!isChatMode()) return;
        saveCurrentAiDraft();
        if (ctx.start_new_ai_chat) ctx.start_new_ai_chat();
        preserved_chat_ = false;
        preserved_chat_hide_ms_ = 0;
        model_menu_open_ = false;
        copied_code_snippet.clear();
        clearChatSelection();
        cleanupTempPastedImages();
        attached_ai_images_.clear();
        md_layout.invalidate();
        chat_cache.invalidate();
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            target_scroll = 0.0f;
            answer_max_scroll = 0.0f;
        }
        list_scroll_offset_ = 0;
        selected_idx = 0;
        restoreAiDraftForChat(0);
        updateQuery();
    }

    void applyRootCategoryQuotas(std::vector<SearchResult>& raw) const {
        if (!config || raw.empty()) return;
        int maxRes = std::max(1, config->max_results);
        auto order = config->category_order.empty() ? AppConfig::defaultCategoryOrder() : config->category_order;

        std::vector<SearchResult> calcItems;
        std::unordered_map<std::wstring, std::vector<SearchResult>> buckets;
        for (auto& r : raw) {
            if (r.category == L"Calculator" || r.badge == L"=" || r.id.rfind(L"calc:", 0) == 0) {
                calcItems.push_back(std::move(r));
            } else {
                std::wstring key = AppConfig::mapResultCategoryToBucket(r.category, r.id);
                buckets[key].push_back(std::move(r));
            }
        }

        std::vector<SearchResult> out;
        out.reserve(static_cast<size_t>(maxRes));

        // Pin live Calculator answer at slot #1
        for (auto& c : calcItems) {
            if (static_cast<int>(out.size()) >= maxRes) break;
            out.push_back(std::move(c));
        }

        // Pass 1: Take up to each category's max cap in precedence order
        std::unordered_map<std::wstring, size_t> taken;
        for (const auto& catKey : order) {
            if (static_cast<int>(out.size()) >= maxRes) break;
            int cap = config->getCategoryLimit(catKey);
            if (cap <= 0) continue; // 0 = hidden in root search & never refills
            auto it = buckets.find(catKey);
            if (it == buckets.end()) continue;
            size_t cnt = std::min(static_cast<size_t>(cap), it->second.size());
            for (size_t i = 0; i < cnt && static_cast<int>(out.size()) < maxRes; ++i) {
                out.push_back(std::move(it->second[i]));
                taken[catKey] = i + 1;
            }
        }

        // Pass 2: Dynamically fill remaining empty slots up to max_results (skipping 0-cap buckets)
        if (static_cast<int>(out.size()) < maxRes) {
            for (const auto& catKey : order) {
                if (static_cast<int>(out.size()) >= maxRes) break;
                int cap = config->getCategoryLimit(catKey);
                if (cap <= 0) continue;
                auto it = buckets.find(catKey);
                if (it == buckets.end()) continue;
                for (size_t i = taken[catKey]; i < it->second.size() && static_cast<int>(out.size()) < maxRes; ++i) {
                    out.push_back(std::move(it->second[i]));
                }
            }
        }

        raw = std::move(out);
    }
    
    void notifyHostSyncHooks() const {
        if (HWND host = FindWindowW(L"QuickPaletteHostClass", nullptr)) {
            PostMessageW(host, WM_SYNC_NOFOCUS_HOOKS, 0, 0);
        }
    }

    void removeTempPastedImage(const std::wstring& path) {
        auto it = temp_pasted_images_.find(path);
        if (it != temp_pasted_images_.end()) {
            std::error_code ec;
            std::filesystem::remove(std::filesystem::path(path), ec);
            temp_pasted_images_.erase(it);
        }
    }

    void cleanupTempPastedImages() {
        std::error_code ec;
        for (const auto& p : temp_pasted_images_) {
            std::filesystem::remove(std::filesystem::path(p), ec);
        }
        temp_pasted_images_.clear();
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

    void activateChipInternal(const std::wstring& trig) {
        for (auto& p : *plugins) {
            if (auto ch = p->matchChip(trig)) {
                active_chip = ch;
                selected_idx = 0;
                list_scroll_offset_ = 0;
                model_menu_open_ = false;
                clearChatSelection();
                if (trig == L"?") {
                    restoreAiDraftForChat(getCurrentAiChatId());
                } else {
                    input_text.clear();
                    caret_pos = sel_anchor = 0;
                    quoted_ref_text_.clear();
                    cleanupTempPastedImages();
                    attached_ai_images_.clear();
                }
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

    void attachImageToAiFromExternal(const std::wstring& imgPath) {
        if (imgPath.empty() || !ShellUtils::isRealFilePath(imgPath)) return;
        exitNoFocusClipboardMode(true);
        model_menu_open_ = false;
        if (!isChatMode()) {
            for (auto& p : *plugins) {
                if (auto ch = p->matchChip(L"?")) {
                    active_chip = ch;
                    input_text.clear();
                    caret_pos = sel_anchor = 0;
                    clearChatSelection();
                    quoted_ref_text_.clear();
                    break;
                }
            }
        }
        if (static_cast<int>(attached_ai_images_.size()) < MAX_AI_IMAGES) {
            attached_ai_images_.push_back(imgPath);
        }
        updateQuery();
    }

    void attachClipboardImageToAi() {
        if (static_cast<int>(attached_ai_images_.size()) >= MAX_AI_IMAGES) return;
        auto dir = std::filesystem::path(AppConfig::getExeDir()) / L"ai_images";
        std::wstring outPng = (dir / (L"paste_" + std::to_wstring(GetTickCount64()) + L".png")).wstring();
        int w = 0, h = 0;
        uint64_t hash = 0;
        if (ShellUtils::captureClipboardImageToPng(hwnd, outPng, w, h, hash)) {
            temp_pasted_images_.insert(outPng);
            attached_ai_images_.push_back(std::move(outPng));
            recalcTargetHeight();
            updateQuery();
        }
    }

    void pickImagesForAi() {
        if (!isChatMode() || static_cast<int>(attached_ai_images_.size()) >= MAX_AI_IMAGES) return;
        size_t remain = static_cast<size_t>(MAX_AI_IMAGES - static_cast<int>(attached_ai_images_.size()));
        modal_dialog_open_ = true;
        auto picked = ShellUtils::pickImageFilesDialog(hwnd, remain);
        modal_dialog_open_ = false;

        if (!is_visible) {
            ShowWindow(hwnd, SW_SHOW);
            is_visible = true;
        }
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);

        if (!picked.empty()) {
            for (const auto& p : picked) {
                if (static_cast<int>(attached_ai_images_.size()) >= MAX_AI_IMAGES) break;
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

    void refreshActiveWorkArea() {
        HMONITOR hMon = nullptr;
        if (prev_fg_hwnd_ && IsWindow(prev_fg_hwnd_)) {
            hMon = MonitorFromWindow(prev_fg_hwnd_, MONITOR_DEFAULTTONEAREST);
        }
        if (!hMon) {
            POINT pt{};
            if (GetCursorPos(&pt)) {
                hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
            }
        }
        if (!hMon && hwnd) {
            hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
        }
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (hMon && GetMonitorInfoW(hMon, &mi)) {
            active_work_rc_ = mi.rcWork;
        } else {
            active_work_rc_ = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        }
    }

    int effectiveWinWidth() const {
        int workW = active_work_rc_.right - active_work_rc_.left;
        if (workW <= 0) workW = GetSystemMetrics(SM_CXSCREEN);
        return std::min(config->win_width, std::max(360, workW - 16));
    }

    int effectiveWorkHeight() const {
        int workH = active_work_rc_.bottom - active_work_rc_.top;
        if (workH <= 0) workH = GetSystemMetrics(SM_CYSCREEN);
        return workH;
    }

    void computeAnchoredTopLeft(int winH, int& outX, int& outY) const {
        int workL = active_work_rc_.left;
        int workT = active_work_rc_.top;
        int workW = active_work_rc_.right - active_work_rc_.left;
        int workH = active_work_rc_.bottom - active_work_rc_.top;
        if (workW <= 0 || workH <= 0) {
            workL = 0; workT = 0;
            workW = GetSystemMetrics(SM_CXSCREEN);
            workH = GetSystemMetrics(SM_CYSCREEN);
        }
        int winW = effectiveWinWidth();
        outX = workL + (workW - winW) / 2;
        int pct = std::clamp(config->y_offset_percent, 0, 45);
        int offsetPx = (workH * pct) / 100;
        if (isInputAtBottom()) {
            int bottomEdge = workT + workH - offsetPx;
            outY = std::clamp(bottomEdge - winH, workT, std::max(workT, workT + workH - winH));
        } else {
            outY = std::clamp(workT + offsetPx, workT, std::max(workT, workT + workH - winH));
        }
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

        list_scroll_offset_ = 0;
        selected_idx = 0;

        int newHdrH = computeHeaderHeight();
        if (newHdrH != current_header_h) {
            int delta = newHdrH - current_header_h;
            current_header_h = newHdrH;
            target_height = std::max(static_cast<float>(current_header_h), target_height + static_cast<float>(delta));
            if (!config->animations || !config->anim_height) {
                current_height = target_height;
            } else {
                ensureAnimTimer();
            }
        }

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

    bool isInputAtBottom() const {
        if (!config) return false;
        if (isChatMode()) return config->ai_input_pos == 1;
        return config->search_box_pos == 1;
    }

    bool isQuickDockVisible() const {
        return config && config->launcher_style == 1 && !active_chip.has_value() &&
               !rename_mode && !isAnswerOpen() && !no_focus_cb_mode_;
    }

    bool isRecentChatsMode() const {
        return !results.empty() && results[0].category == L"Recent Chats";
    }

    int computeCollapsedHeight() const {
        int h = effectiveHeaderH();
        if (isQuickDockVisible()) h += DOCK_H + 8;
        return std::max(40, h);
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
        if (!win_buf_dc) return false;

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
        win_buf_old = static_cast<HBITMAP>(SelectObject(win_buf_dc, win_buf_bmp));
        win_buf_w = w;
        win_buf_cap_h = newCapH;
        return true;
    }

    void presentLayered() {
        if (!hwnd || !is_visible) return;

        int w = effectiveWinWidth();
        int minH = isHeaderHidden() ? 48 : config->header_height;
        int h = std::max(minH, static_cast<int>(std::round(current_height)));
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
        bool hasOpaqueOverlay = (menu_open && !menu_items.empty() && !isAnswerOpen()) ||
                                (model_menu_open_ && !model_menu_items_.empty());
        bf.SourceConstantAlpha = hasOpaqueOverlay
            ? 255
            : static_cast<BYTE>(std::clamp(static_cast<int>(std::round(current_alpha)), 0, 255));
        bf.AlphaFormat = AC_SRC_ALPHA;

        HDC screenDC = GetDC(nullptr);
        UpdateLayeredWindow(hwnd, screenDC, &ptDst, &szWnd, win_buf_dc, &ptSrc, 0, &bf, ULW_ALPHA);
        ReleaseDC(nullptr, screenDC);
    }

    void executeDockAction(const std::wstring& actionStr) {
        std::wstring low = toLower(AppConfig::trim(actionStr));
        if (low == L"internal:ask") {
            if (ctx.activate_chip) ctx.activate_chip(L"?");
            return;
        }
        if (low == L"internal:clipboard") {
            if (ctx.activate_chip) ctx.activate_chip(L"cb");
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
        if (low == L"internal:quit") {
            hide(false);
            PostQuitMessage(0);
            return;
        }
        hide(false);
        ShellUtils::launchActionString(actionStr);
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
        if (dock_selected_idx >= static_cast<int>(dock_actions.size())) dock_selected_idx = 0;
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
        if (s.empty()) return;
        if (hasSelection()) deleteSelection();
        if (input_text.size() >= MAX_INPUT_CHARS) return;
        size_t room = MAX_INPUT_CHARS - input_text.size();
        std::wstring clipped = (s.size() > room) ? s.substr(0, room) : s;
        input_text.insert(caret_pos, clipped);
        caret_pos += clipped.size();
        sel_anchor = caret_pos;
    }

    size_t prevWordPos(size_t pos) const {
        if (pos == 0 || input_text.empty()) return 0;
        size_t p = std::min(pos, input_text.size());
        while (p > 0 && iswspace(input_text[p - 1])) p--;
        if (p == 0) return 0;
        bool alnum = fastIsAlnum(input_text[p - 1]);
        while (p > 0 && !iswspace(input_text[p - 1]) && fastIsAlnum(input_text[p - 1]) == alnum) p--;
        return p;
    }

    size_t nextWordPos(size_t pos) const {
        const size_t n = input_text.size();
        if (pos >= n) return n;
        size_t p = pos;
        if (iswspace(input_text[p])) {
            while (p < n && iswspace(input_text[p])) p++;
        } else {
            bool alnum = fastIsAlnum(input_text[p]);
            while (p < n && !iswspace(input_text[p]) && fastIsAlnum(input_text[p]) == alnum) p++;
            while (p < n && iswspace(input_text[p])) p++;
        }
        return p;
    }

    size_t hitTestInputCaret(POINT pt) {
        if (last_wrapped_input_.empty()) return 0;
        float relY = static_cast<float>(pt.y) - input_text_y_;
        int lineIdx = 0;
        if (input_line_h_ > 1.0f) {
            lineIdx = std::clamp(static_cast<int>(std::floor(relY / input_line_h_)),
                0, static_cast<int>(last_wrapped_input_.size()) - 1);
        }
        const auto& ln = last_wrapped_input_[static_cast<size_t>(lineIdx)];
        float relX = static_cast<float>(pt.x) - input_cursor_x_;
        if (relX <= 0.0f) return ln.start_idx;

        float cx = 0.0f;
        for (size_t j = 0; j < ln.text.size(); ++j) {
            float cw = getCharAdvance(ln.text[j]);
            if (relX < cx + cw * 0.5f) {
                return ln.start_idx + j;
            }
            cx += cw;
        }
        return ln.start_idx + ln.text.size();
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
    // ==================== IN-CHAT QUICK MODEL SWITCHER ====================
    void openModelSwitcherMenu() {
        if (!isChatMode() || !ctx.get_ai_model_menu) return;
        auto items = ctx.get_ai_model_menu();
        if (items.empty()) return;
        if (items.size() > 10) items.resize(10);

        menu_open = false;
        clearChatSelection();
        model_menu_items_ = std::move(items);
        model_menu_idx_ = 0;
        for (int i = 0; i < static_cast<int>(model_menu_items_.size()); ++i) {
            if (model_menu_items_[static_cast<size_t>(i)].is_active) {
                model_menu_idx_ = i;
                break;
            }
        }
        model_menu_open_ = true;
        recalcTargetHeight();
        presentLayered();
    }

    void closeModelSwitcherMenu() {
        if (!model_menu_open_) return;
        model_menu_open_ = false;
        recalcTargetHeight();
        presentLayered();
    }

    void executeModelMenuSelection() {
        if (!model_menu_open_ || model_menu_idx_ < 0 ||
            model_menu_idx_ >= static_cast<int>(model_menu_items_.size())) {
            return;
        }
        const AiModelMenuItem chosen = model_menu_items_[static_cast<size_t>(model_menu_idx_)];
        model_menu_open_ = false;
        if (ctx.select_ai_model) {
            ctx.select_ai_model(chosen.id);
        }
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            if (answer_open) {
                answer_title = chosen.label;
            }
        }
        recalcTargetHeight();
        presentLayered();
    }

    // ==================== THEMED CONTEXT MENU ====================
    void openThemedContextMenu(int idx) {
        if (idx < 0 || idx >= static_cast<int>(results.size())) return;
        model_menu_open_ = false;
        selected_idx = idx;
        menu_items.clear();
        menu_idx = 0;

        const SearchResult item = results[static_cast<size_t>(idx)];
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
            menu_items.push_back({ L"Paste Now", [this, item]() {
                hide(false);
                if (item.on_execute) item.on_execute();
            } });

            if (item.on_pin) {
                auto pinFn = item.on_pin;
                menu_items.push_back({ item.is_pinned ? L"Unpin Clip (Ctrl+P)" : L"Pin Clip to Top (Ctrl+P)", [this, pinFn]() {
                    menu_open = false;
                    pinFn();
                } });
            }
            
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
                POINT pt{}; GetCursorPos(&pt);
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
        if (!menu_open || menu_idx < 0 || menu_idx >= static_cast<int>(menu_items.size())) return;
        auto fn = menu_items[static_cast<size_t>(menu_idx)].fn;
        menu_open = false;
        if (fn) fn();
    }

    void startInlineRename(const std::wstring& path) {
        menu_open = false;
        model_menu_open_ = false;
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
        int n = static_cast<int>(results.size());
        int visStart = 0, visEnd = 0;
        getVisibleRange(visStart, visEnd);
        outRowYs.assign(static_cast<size_t>(n), -10000.0f);

        if (no_focus_cb_mode_) {
            outHdrTopY = 0;
            outDockY = 0.0f;
            float y = 10.0f;
            if (bottomBox) {
                float bottomCursor = static_cast<float>(winH) - 10.0f;
                for (int i = visStart; i < visEnd; ++i) {
                    bottomCursor -= static_cast<float>(step);
                    outRowYs[static_cast<size_t>(i)] = bottomCursor;
                }
            } else {
                for (int i = visStart; i < visEnd; ++i) {
                    outRowYs[static_cast<size_t>(i)] = y;
                    y += static_cast<float>(step);
                }
            }
            return;
        }

        if (bottomBox) {
            outHdrTopY = std::max(0, winH - hdrH);
            float bottomCursor = static_cast<float>(outHdrTopY - auxH) - 8.0f;

            if (dockVis && !dockAbove) {
                outDockY = bottomCursor - 34.0f;
                bottomCursor = outDockY - 8.0f;
            } else {
                outDockY = 10.0f;
            }

            for (int i = visStart; i < visEnd; ++i) {
                bottomCursor -= static_cast<float>(step);
                outRowYs[static_cast<size_t>(i)] = bottomCursor;
                if (grouped && (i == visEnd - 1 || results[static_cast<size_t>(i)].category != results[static_cast<size_t>(i + 1)].category)) {
                    bottomCursor -= static_cast<float>(RECENT_HDR_H);
                    outCatHeaders.push_back({ bottomCursor + 4.0f, results[static_cast<size_t>(i)].category });
                }
            }
            if (dockVis && dockAbove) {
                outDockY = std::max(10.0f, bottomCursor - static_cast<float>(DOCK_H) + 6.0f);
            }
        } else {
            outHdrTopY = 0;
            float y = static_cast<float>(hdrH + auxH) + 8.0f;
            if (dockVis && dockAbove) {
                outDockY = y;
                y += static_cast<float>(DOCK_H + 4);
            } else {
                outDockY = y;
            }

            std::wstring lastCat;
            for (int i = visStart; i < visEnd; ++i) {
                if (grouped && results[static_cast<size_t>(i)].category != lastCat) {
                    outCatHeaders.push_back({ y + 3.0f, results[static_cast<size_t>(i)].category });
                    y += static_cast<float>(RECENT_HDR_H);
                    lastCat = results[static_cast<size_t>(i)].category;
                }
                outRowYs[static_cast<size_t>(i)] = y;
                y += static_cast<float>(step);
            }

            if (dockVis && !dockAbove) {
                outDockY = (n == 0) ? (static_cast<float>(hdrH + auxH) + 10.0f) : (y + 4.0f);
            }
        }
    }

    void recalcTargetHeight() {
        current_header_h = computeHeaderHeight();
        int hdrH = effectiveHeaderH();
        int auxH = attachBarHeight() + quoteBarHeight();
        int workH = effectiveWorkHeight();
        int winW = effectiveWinWidth();

        int modelMenuMinH = 0;
        if (model_menu_open_ && !model_menu_items_.empty()) {
            int mmH = static_cast<int>(model_menu_items_.size()) * MENU_ITEM_H + 12;
            modelMenuMinH = hdrH + auxH + mmH + 18;
        }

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
            int maxBodyH = std::clamp((workH * std::clamp(config->chat_max_height_pct, 35, 80)) / 100, 180, std::max(220, workH - hdrH - auxH - 40));

            float contentW = std::max(160.0f, static_cast<float>(winW - (padOuter() * 2 + 24)));
            float baseFontPx = std::max(12.0f, static_cast<float>(config->font_size) - 2.0f);

            HDC hdc = GetDC(hwnd);
            if (hdc) {
                md_layout.ensureBuilt(hdc, bodyCopy, contentW, baseFontPx,
                    config->font_family, config->chat_style, config->chat_line_spacing);
                ReleaseDC(hwnd, hdc);
            }

            float contentH = std::max(44.0f, md_layout.total_height);
            int viewH = std::clamp(static_cast<int>(std::ceil(contentH)), 64, maxBodyH);

            answer_content_h = contentH;
            answer_max_scroll = std::max(0.0f, contentH - static_cast<float>(viewH));
            if (autoScroll) {
                float latestSpan = contentH - md_layout.last_turn_y;
                if (latestSpan > static_cast<float>(viewH) && md_layout.last_turn_y > 0.0f) {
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

            int totalH = std::max(hdrH + auxH + viewH + 22, modelMenuMinH);
            target_height = static_cast<float>(std::clamp(totalH, 64, std::max(120, workH - 16)));
            if (!config->animations || !config->anim_height) {
                current_height = target_height;
            } else if (std::abs(current_height - target_height) > 0.6f) {
                ensureAnimTimer();
            }
            return;
        }

        int h = hdrH + auxH;
        bool dockVis = isQuickDockVisible();
        if (dockVis) h += DOCK_H + 8;

        if (!results.empty()) {
            int visStart = 0, visEnd = 0;
            getVisibleRange(visStart, visEnd);
            h += no_focus_cb_mode_ ? 20 : (dockVis ? 6 : 14);
            bool grouped = !no_focus_cb_mode_ && (config->categorize_results || isRecentChatsMode());
            int step = effectiveRowStep();
            std::wstring lastCat;
            for (int i = visStart; i < visEnd; ++i) {
                const auto& r = results[static_cast<size_t>(i)];
                if (grouped && r.category != lastCat) {
                    h += RECENT_HDR_H;
                    lastCat = r.category;
                }
                h += step;
            }
            if (!no_focus_cb_mode_) h += 10;
        } else if (no_focus_cb_mode_) {
            h = 60;
        }

        if (menu_open && !menu_items.empty()) {
            int menuH = static_cast<int>(menu_items.size()) * MENU_ITEM_H + 12;
            int minH = hdrH + menuH + 16;
            if (h < minH) h = minH;
        }
        if (modelMenuMinH > h) h = modelMenuMinH;

        target_height = static_cast<float>(std::clamp(h, 48, std::max(120, workH - 16)));
        if (!config->animations || !config->anim_height) {
            current_height = target_height;
        } else if (std::abs(current_height - target_height) > 0.6f) {
            ensureAnimTimer();
        }
    }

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

        if (static_cast<int>(lines.size()) > MAX_INPUT_LINES) {
            lines.erase(lines.begin(), lines.end() - MAX_INPUT_LINES);
        }
        return lines;
    }

    int computeHeaderHeight() {
        if (isHeaderHidden() || input_text.empty()) return config->header_height;

        bool hasChip = active_chip.has_value();
        bool showSearch = config->show_search_icon && !(hasChip && config->chip_replaces_search_icon);
        float cursorX = showSearch ? 50.0f : static_cast<float>(padOuter() + 10);

        if (hasChip) {
            cursorX += measureDeterministic(active_chip->label) + 32.0f;
        }

        float rightReserve = (config->show_settings_icon ? 52.0f : 20.0f);
        if (isChatMode()) {
            rightReserve += 34.0f; // Attach image icon button
            if (config->chat_show_model) rightReserve += 145.0f; // Clickable model switcher pill
        }
        float availW = std::max(100.0f, static_cast<float>(effectiveWinWidth()) - cursorX - rightReserve);

        auto lines = wrapInputLines(input_text, availW);
        if (lines.size() > 1) {
            float lineH = static_cast<float>(config->font_size) * 1.4f;
            return config->header_height + static_cast<int>(std::ceil((lines.size() - 1) * lineH));
        }
        return config->header_height;
    }

    void executeSelected() {
        if (rename_mode) {
            commitInlineRename();
            return;
        }
        if (model_menu_open_) {
            executeModelMenuSelection();
            return;
        }
        if (menu_open) {
            executeMenuAction();
            return;
        }

        flushPendingQuery();

        if (isQuickDockVisible() && input_text.empty() && results.empty()) {
            if (dock_selected_idx >= 0 && dock_selected_idx < static_cast<int>(dock_actions.size())) {
                auto fn = dock_actions[static_cast<size_t>(dock_selected_idx)].fn;
                if (fn) fn();
            }
            return;
        }

        if (isChatMode()) {
            std::wstring trimmed = AppConfig::trim(input_text);
            if (!trimmed.empty() || !attached_ai_images_.empty()) {
                if (!results.empty() && results[0].on_execute) {
                    auto fn = results[0].on_execute;
                    ai_chat_drafts_.erase(getCurrentAiChatId());
                    input_text.clear();
                    caret_pos = 0;
                    sel_anchor = 0;
                    quoted_ref_text_.clear();
                    temp_pasted_images_.clear(); // Keep submitted screenshots intact for QuickAnswerPlugin
                    attached_ai_images_.clear();
                    clearChatSelection();
                    fn();
                    updateQuery();
                }
                return;
            }
            if (!isAnswerOpen() && selected_idx >= 0 && selected_idx < static_cast<int>(results.size()) &&
                results[static_cast<size_t>(selected_idx)].on_execute) {
                auto fn = results[static_cast<size_t>(selected_idx)].on_execute;
                fn();
            }
            return;
        }

        if (selected_idx >= 0 && selected_idx < static_cast<int>(results.size())) {
            auto fn = results[static_cast<size_t>(selected_idx)].on_execute;
            bool keepOpen = results[static_cast<size_t>(selected_idx)].keep_open;
            if (!active_chip.has_value() && !results[static_cast<size_t>(selected_idx)].id.empty()) {
                config->recordUsage(input_text, results[static_cast<size_t>(selected_idx)].id);
                config->save();
            }
            if (!keepOpen) hide(false);
            if (fn) fn();
        }
    }

    void openSettingsDirectly() {
        exitNoFocusClipboardMode(true);
        cancelPendingQuery();
        preserved_chat_ = false;
        rename_mode = false;
        menu_open = false;
        model_menu_open_ = false;
        clearChatSelection();
        quoted_ref_text_.clear();
        cleanupTempPastedImages();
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
        updateQuery();
        for (size_t i = 0; i < results.size(); ++i) {
            if (results[i].id == L"internal:settings_gui") {
                selected_idx = static_cast<int>(i);
                executeSelected();
                return;
            }
        }
    }
    static void addRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
        QpMarkdown::addRoundedPath(path, x, y, w, h, r);
    }

    void drawStandardCaret(Gdiplus::Graphics& g, float cx, float cy, float lineH, BYTE acR, BYTE acG, BYTE acB) const {
        if (!caret_visible || menu_open || model_menu_open_ || isHeaderHidden()) return;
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
        if (!isLight && config->border_style > 0 && w > static_cast<int>(rad * 2.0f + 8.0f)) {
            Gdiplus::Pen specPen(Gdiplus::Color(22, 255, 255, 255), 1.0f);
            g.DrawLine(&specPen, std::max(4.0f, rad), 1.35f, static_cast<float>(w) - std::max(4.0f, rad), 1.35f);
        }
        if (config->border_style == 1) {
            Gdiplus::GraphicsPath bp;
            addRoundedRect(bp, 0.75f, 0.75f, static_cast<float>(w) - 1.5f, static_cast<float>(h) - 1.5f, rad);
            Gdiplus::Pen borderPen(Gdiplus::Color(isLight ? 45 : 62,
                isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
            g.DrawPath(&borderPen, &bp);
        } else if (config->border_style == 2) {
            Gdiplus::GraphicsPath bp;
            addRoundedRect(bp, 0.85f, 0.85f, static_cast<float>(w) - 1.7f, static_cast<float>(h) - 1.7f, rad);
            Gdiplus::Pen borderPen(Gdiplus::Color(135, acR, acG, acB), 1.25f);
            g.DrawPath(&borderPen, &bp);
        }
    }

    // Restores per-pixel alpha mask for a sub-rectangle after Win32 GDI ClearType text writes
    void restoreAlphaRegionAfterGdi(int bufW, int rx0, int ry0, int rw, int rh, const std::vector<uint8_t>& savedAlpha) {
        GdiFlush();
        uint32_t* px = static_cast<uint32_t*>(win_buf_bits);
        for (int row = 0; row < rh; ++row) {
            for (int col = 0; col < rw; ++col) {
                uint8_t a = savedAlpha[static_cast<size_t>(row) * static_cast<size_t>(rw) + static_cast<size_t>(col)];
                uint32_t& dst = px[(ry0 + row) * bufW + (rx0 + col)];
                if (a == 255) {
                    dst |= 0xFF000000u;
                } else if (a == 0) {
                    dst = 0;
                } else if ((dst >> 24) == 0) {
                    uint32_t sr = (((dst >> 16) & 0xFF) * a + 127) / 255;
                    uint32_t sg = (((dst >> 8)  & 0xFF) * a + 127) / 255;
                    uint32_t sb = (( dst        & 0xFF) * a + 127) / 255;
                    dst = (static_cast<uint32_t>(a) << 24) | (sr << 16) | (sg << 8) | sb;
                }
            }
        }
    }

    void restoreAlphaAfterGdi(int w, int h) {
        restoreAlphaRegionAfterGdi(w, 0, 0, w, h, alpha_mask_);
    }

    // 100% solid opaque quick model-switcher popover (works over both chat & ? prompt)
    void drawOpaqueModelSwitcherOverlay(int w, int h, float rad, int hdrTopY, int hdrH,
                                        bool isLight, COLORREF fgCol, COLORREF mutCol,
                                        COLORREF softMutCol, BYTE acR, BYTE acG, BYTE acB) {
        if (!model_menu_open_ || model_menu_items_.empty()) return;

        int pad = padOuter();
        size_t totalPx = static_cast<size_t>(w) * static_cast<size_t>(h);
        int mmW = std::min(MODEL_MENU_W, std::max(220, w - pad * 2 - 8));
        int mmH = static_cast<int>(model_menu_items_.size()) * MENU_ITEM_H + 12;
        int mmX = (model_tag_rc_.right > model_tag_rc_.left)
            ? (static_cast<int>(model_tag_rc_.right) - mmW)
            : (w - mmW - pad - 4);
        mmX = std::clamp(mmX, pad + 4, std::max(pad + 4, w - mmW - pad - 4));
        int mmY = isInputAtBottom() ? std::max(8, hdrTopY - mmH - 8) : (hdrH + 8);
        mmY = std::clamp(mmY, 8, std::max(8, h - mmH - 8));
        model_menu_box_ = { mmX, mmY, mmX + mmW, mmY + mmH };

        // 1. Dim underlying surface
        {
            Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
            Gdiplus::Graphics g(&canvas);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            Gdiplus::GraphicsPath bgPath;
            addRoundedRect(bgPath, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f, rad);
            g.SetClip(&bgPath);
            Gdiplus::SolidBrush dimBr(Gdiplus::Color(95, 0, 0, 0));
            g.FillRectangle(&dimBr, 0, 0, w, h);
        }

        // 2. Apply user palette opacity behind the popover so the card stays 100% solid opaque
        GdiFlush();
        uint32_t winAlpha = static_cast<uint32_t>(std::clamp(static_cast<int>(std::round(current_alpha)), 0, 255));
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

        // 3. Draw solid opaque popover card, shadow, selection pill, active dots & accent border
        {
            Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
            Gdiplus::Graphics g(&canvas);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

            Gdiplus::GraphicsPath bgPath;
            addRoundedRect(bgPath, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f, rad);
            g.SetClip(&bgPath);

            float mRad = std::min(10.0f, static_cast<float>(std::max(6, config->corner_radius - 2)));

            Gdiplus::GraphicsPath shPath;
            addRoundedRect(shPath, static_cast<float>(mmX) - 1.0f, static_cast<float>(mmY) + 2.0f,
                static_cast<float>(mmW) + 2.0f, static_cast<float>(mmH) + 2.0f, mRad + 1.0f);
            Gdiplus::SolidBrush shBr(Gdiplus::Color(115, 0, 0, 0));
            g.FillPath(&shBr, &shPath);

            Gdiplus::GraphicsPath mPath;
            addRoundedRect(mPath, static_cast<float>(mmX), static_cast<float>(mmY),
                static_cast<float>(mmW), static_cast<float>(mmH), mRad);
            COLORREF mCol = isLight ? QpMarkdown::blendColor(config->bg_color, RGB(0, 0, 0), 12)
                                    : QpMarkdown::blendColor(config->bg_color, RGB(255, 255, 255), 16);
            Gdiplus::SolidBrush mBg(QpMarkdown::toGdipColor(mCol, 255));
            g.FillPath(&mBg, &mPath);

            if (model_menu_idx_ >= 0 && model_menu_idx_ < static_cast<int>(model_menu_items_.size())) {
                float iy = static_cast<float>(mmY + 6 + model_menu_idx_ * MENU_ITEM_H);
                Gdiplus::GraphicsPath hPath;
                addRoundedRect(hPath, static_cast<float>(mmX + 6), iy,
                    static_cast<float>(mmW - 12), static_cast<float>(MENU_ITEM_H - 2), 7.0f);
                COLORREF hiRowCol = QpMarkdown::blendColor(mCol, config->accent_color, isLight ? 45 : 72);
                Gdiplus::SolidBrush hBg(QpMarkdown::toGdipColor(hiRowCol, 255));
                g.FillPath(&hBg, &hPath);
            }

            Gdiplus::SolidBrush dotBr(Gdiplus::Color(255, acR, acG, acB));
            for (int i = 0; i < static_cast<int>(model_menu_items_.size()); ++i) {
                if (model_menu_items_[static_cast<size_t>(i)].is_active) {
                    float cy = static_cast<float>(mmY + 6 + i * MENU_ITEM_H) + (MENU_ITEM_H - 2) * 0.5f;
                    g.FillEllipse(&dotBr, static_cast<float>(mmX + 13), cy - 3.0f, 6.0f, 6.0f);
                }
            }

            Gdiplus::Pen mBorder(Gdiplus::Color(150, acR, acG, acB), 1.0f);
            g.DrawPath(&mBorder, &mPath);
        }

        // 4. Snapshot popover alpha, draw ClearType labels + live RPM/Daily badges, restore opaque alpha
        GdiFlush();
        int rx0 = std::clamp(mmX, 0, w);
        int ry0 = std::clamp(mmY, 0, h);
        int rx1 = std::clamp(mmX + mmW, 0, w);
        int ry1 = std::clamp(mmY + mmH, 0, h);
        int rw = std::max(0, rx1 - rx0);
        int rh = std::max(0, ry1 - ry0);
        std::vector<uint8_t> menuAlpha(static_cast<size_t>(rw) * static_cast<size_t>(rh), 255);
        {
            const uint32_t* px = static_cast<const uint32_t*>(win_buf_bits);
            for (int row = 0; row < rh; ++row) {
                for (int col = 0; col < rw; ++col) {
                    menuAlpha[static_cast<size_t>(row) * static_cast<size_t>(rw) + static_cast<size_t>(col)] =
                        static_cast<uint8_t>(px[(ry0 + row) * w + (rx0 + col)] >> 24);
                }
            }
        }

        {
            int savedDC = SaveDC(win_buf_dc);
            SetBkMode(win_buf_dc, TRANSPARENT);
            COLORREF warnCol = isLight ? RGB(194, 65, 12) : RGB(251, 146, 60);
            for (int i = 0; i < static_cast<int>(model_menu_items_.size()); ++i) {
                const auto& mi = model_menu_items_[static_cast<size_t>(i)];
                float iy = static_cast<float>(mmY + 6 + i * MENU_ITEM_H);
                float metaW = std::min(126.0f, std::round(measureGdiTextW(win_buf_dc, gdi_fonts_.meta, mi.meta)) + 8.0f);
                float nameX = static_cast<float>(mmX + 25);
                float nameW = std::max(72.0f, static_cast<float>(mmW) - 38.0f - metaW);

                drawGdiTextBox(win_buf_dc, gdi_fonts_.menu, mi.on_cooldown ? mutCol : fgCol, mi.label,
                    nameX, iy, nameW, static_cast<float>(MENU_ITEM_H - 2), 0, true, true);

                COLORREF mTxtCol = mi.on_cooldown ? warnCol : (i == model_menu_idx_ ? softMutCol : mutCol);
                drawGdiTextBox(win_buf_dc, gdi_fonts_.meta, mTxtCol, mi.meta,
                    static_cast<float>(mmX + mmW - 12) - metaW, iy, metaW,
                    static_cast<float>(MENU_ITEM_H - 2), 2, true, true);
            }
            RestoreDC(win_buf_dc, savedDC);
        }

        restoreAlphaRegionAfterGdi(w, rx0, ry0, rw, rh, menuAlpha);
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
        int hdrH = effectiveHeaderH();
        int aBarH = attachBarHeight();
        int qBarH = quoteBarHeight();
        int auxH = aBarH + qBarH;
        int hdrTopY = 0;
        float dockY = 0.0f;
        std::vector<float> rowYs;
        std::vector<CatHeader> catHeaders;
        computeLayoutMetrics(h, hdrTopY, dockY, rowYs, catHeaders);

        RECT chatClipRc{ 0, 0, 0, 0 };
        if (isAns) {
            int clipX = pad + 8;
            int clipY = isInputAtBottom() ? 12 : (hdrH + auxH + 10);
            int clipW = std::max(140, w - (pad * 2 + 24));
            int clipH = std::max(24, h - hdrH - auxH - 22);
            chatClipRc = { clipX, clipY, clipX + clipW, clipY + clipH };
            last_chat_clip_rc = chatClipRc;

            float baseMdFont = std::max(12.0f, static_cast<float>(config->font_size) - 2.0f);
            md_layout.ensureBuilt(win_buf_dc, bCopy, static_cast<float>(clipW), baseMdFont,
                config->font_family, config->chat_style, config->chat_line_spacing);
            answer_content_h = std::max(44.0f, md_layout.total_height);
            answer_max_scroll = std::max(0.0f, answer_content_h - static_cast<float>(clipH));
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
        float rad = std::min(static_cast<float>(config->corner_radius), static_cast<float>(std::min(w, h)) * 0.48f);

        float fInput = static_cast<float>(config->font_size);
        float fTitle = std::max(12.0f, fInput - 1.5f);
        float fSub   = std::max(10.5f, fInput - 4.0f);
        gdi_fonts_.ensure(config->font_family, config->font_size);

        // Precompute header geometry using exact GDI font metrics
        bool hideHdr = isHeaderHidden();
        int baseHdrH = config->header_height;
        float hdrCenterY = static_cast<float>(hdrTopY) + baseHdrH * 0.5f;
        float textY = hdrCenterY - (fInput * 0.62f);

        bool hasChip = active_chip.has_value();
        bool showSearchIcon = !hideHdr && config->show_search_icon && !(hasChip && config->chip_replaces_search_icon);
        float cursorX = showSearchIcon ? 50.0f : static_cast<float>(pad + 10);

        float chipX = cursorX, chipY = 0.0f, chipW = 0.0f, chipH = 26.0f;
        if (!hideHdr && hasChip) {
            chipW = std::round(measureGdiTextW(win_buf_dc, gdi_fonts_.chip, active_chip->label)) + 20.0f;
            chipY = static_cast<float>(hdrTopY) + (baseHdrH - chipH) * 0.5f;
            cursorX += chipW + 10.0f;
        }

        gear_rect = { 0, 0, 0, 0 };
        attach_btn_rc_ = { 0, 0, 0, 0 };
        model_tag_rc_ = { 0, 0, 0, 0 };
        float rightAnchor = static_cast<float>(w - pad - 4);

        if (!hideHdr && config->show_settings_icon) {
            gear_rect = { w - 44, static_cast<LONG>(hdrCenterY - 15), w - 14, static_cast<LONG>(hdrCenterY + 15) };
            rightAnchor = static_cast<float>(gear_rect.left) - 6.0f;
        }
        if (!hideHdr && isChatMode()) {
            attach_btn_rc_ = { static_cast<LONG>(rightAnchor - 28.0f), static_cast<LONG>(hdrCenterY - 14.0f),
                               static_cast<LONG>(rightAnchor), static_cast<LONG>(hdrCenterY + 14.0f) };
            rightAnchor = static_cast<float>(attach_btn_rc_.left) - 6.0f;
        }

        std::wstring modelTagText;
        if (!hideHdr && isChatMode() && config->chat_show_model) {
            if (isAns && !tCopy.empty()) {
                modelTagText = tCopy;
            } else if (ctx.get_active_ai_model_tag) {
                modelTagText = ctx.get_active_ai_model_tag();
            } else {
                modelTagText = config->gemini_model;
            }
        }
        float tagX = 0.0f, tagY = 0.0f, tagW = 0.0f, tagH = 22.0f;
        bool drawModelTag = !modelTagText.empty();
        if (drawModelTag) {
            float mw = measureGdiTextW(win_buf_dc, gdi_fonts_.meta, modelTagText);
            tagW = std::min(176.0f, std::round(mw) + 28.0f);
            tagX = rightAnchor - tagW;
            tagY = hdrCenterY - tagH * 0.5f;
            model_tag_rc_ = {
                static_cast<LONG>(tagX), static_cast<LONG>(tagY),
                static_cast<LONG>(tagX + tagW), static_cast<LONG>(tagY + tagH)
            };
            rightAnchor = tagX - 8.0f;
        }

        float availW = std::max(100.0f, rightAnchor - cursorX);
        float lineH = fInput * 1.4f;
        std::vector<WrappedLine> wrappedInput;
        if (!hideHdr && !(input_text.empty() && !hasChip)) {
            wrappedInput = wrapInputLines(input_text, availW);
        }

        // Cache input hit-test geometry for click-to-place & drag-select caret
        last_wrapped_input_ = wrappedInput;
        input_cursor_x_ = cursorX;
        input_text_y_ = textY;
        input_line_h_ = lineH;
        if (hideHdr) {
            input_hit_rc_ = { 0, 0, 0, 0 };
        } else {
            input_hit_rc_ = {
                static_cast<LONG>(cursorX - 4.0f),
                static_cast<LONG>(hdrTopY + 4),
                static_cast<LONG>(rightAnchor),
                static_cast<LONG>(hdrTopY + hdrH - 4)
            };
        }

        // Precompute Quick-Dock chip rects
        bool dockVis = isQuickDockVisible();
        if (dockVis) {
            float dx = static_cast<float>(pad + 4);
            float dChipH = 30.0f;
            for (int i = 0; i < static_cast<int>(dock_actions.size()); ++i) {
                auto& act = dock_actions[static_cast<size_t>(i)];
                bool iconOnly = (config->dock_style == 2);
                float dChipW = 34.0f;
                if (!iconOnly) {
                    float lw = measureGdiTextW(win_buf_dc, gdi_fonts_.dock, act.label);
                    dChipW = std::round(lw) + 38.0f;
                }
                if (dx + dChipW > static_cast<float>(w - (pad + 4))) {
                    act.rc = { 0, 0, 0, 0 };
                    continue;
                }
                act.rc = { static_cast<LONG>(dx), static_cast<LONG>(dockY),
                           static_cast<LONG>(dx + dChipW), static_cast<LONG>(dockY + dChipH) };
                dx += dChipW + 8.0f;
            }
        }

        // Precompute row text layout info so PASS A and PASS B align to the pixel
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
        attach_close_rcs_.clear();
        attach_add_rc_ = { 0, 0, 0, 0 };
        quote_bar_close_rc_ = { 0, 0, 0, 0 };

        bool recentMode = isRecentChatsMode();
        float iconSz = static_cast<float>(std::clamp(config->icon_size, 12, 22));
        bool showIcons = (config->icon_mode != 3);

        int visStart = 0, visEnd = 0;
        getVisibleRange(visStart, visEnd);

        if (!isAns && !results.empty() && !rowYs.empty() && visEnd > visStart) {
            int rowH = config->row_height;
            float rowLeft = static_cast<float>(pad);
            float rowW = std::max(120.0f, static_cast<float>(w - pad * 2));
            rowMeta.resize(results.size());

            for (int i = visStart; i < visEnd; ++i) {
                const auto& item = results[static_cast<size_t>(i)];
                auto& rm = rowMeta[static_cast<size_t>(i)];
                rm.box = Gdiplus::RectF(rowLeft, rowYs[static_cast<size_t>(i)], rowW, static_cast<float>(rowH));
                row_rects.push_back({
                    i,
                    { static_cast<LONG>(rm.box.X), static_cast<LONG>(rm.box.Y),
                      static_cast<LONG>(rm.box.X + rm.box.Width), static_cast<LONG>(rm.box.Y + rm.box.Height) }
                });
                rm.sel = (i == selected_idx);

                float lx = rm.box.X + 12.0f;
                if (config->show_quick_numbers && !no_focus_cb_mode_ && i < 9) {
                    rm.hasNum = true;
                    rm.numX = lx;
                    lx += 20.0f;
                }

                if (!item.preview_image_path.empty()) {
                    float thumbH = std::max(26.0f, static_cast<float>(rowH) - 10.0f);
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

        // Precompute context menu box
        int mX = 0, mY = 0, mH = 0;
        if (menu_open && !menu_items.empty()) {
            mH = static_cast<int>(menu_items.size()) * MENU_ITEM_H + 12;
            mX = w - MENU_W - pad - 4;
            mY = isInputAtBottom() ? std::max(8, hdrTopY - mH - 8) : (hdrH + 8);
            for (const auto& rr : row_rects) {
                if (rr.result_idx == selected_idx) { mY = rr.rc.top; break; }
            }
            mY = std::clamp(mY, 8, std::max(8, h - mH - 8));
            menu_box = { mX, mY, mX + MENU_W, mY + mH };
        }

        // Zero-clear active w * h slice
        memset(win_buf_bits, 0, static_cast<size_t>(w) * static_cast<size_t>(h) * 4);

        // ==================== PASS A: GDI+ SURFACES, PILLS, ICONS & THUMBNAILS ====================
        float caretDrawX = cursorX;
        float caretDrawY = textY;
        bool focusCharActive = (!hideHdr && config->caret_style == 4 && !hasSelection() &&
                                caret_pos > 0 && !menu_open && !model_menu_open_);

        {
            Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
            Gdiplus::Graphics g(&canvas);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

            Gdiplus::GraphicsPath bgPath;
            addRoundedRect(bgPath, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f, rad);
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
                    if (hover_gear_) {
                        Gdiplus::GraphicsPath hp;
                        addRoundedRect(hp, static_cast<float>(gear_rect.left), static_cast<float>(gear_rect.top),
                            static_cast<float>(gear_rect.right - gear_rect.left),
                            static_cast<float>(gear_rect.bottom - gear_rect.top), 7.0f);
                        Gdiplus::SolidBrush hb(Gdiplus::Color(22, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                        g.FillPath(&hb, &hp);
                    }
                    LineIcons::draw(g, LineIcons::IconKind::Gear, static_cast<float>(gear_rect.left) + 7.0f, hdrCenterY - 8.5f, 17.0f,
                        hover_gear_ ? QpMarkdown::toGdipColor(fgCol, 240) : QpMarkdown::toGdipColor(mutCol, 215), 1.45f);
                }

                if (isChatMode()) {
                    bool full = (static_cast<int>(attached_ai_images_.size()) >= MAX_AI_IMAGES);
                    bool hasImgs = !attached_ai_images_.empty();
                    if (hover_attach_ && !full) {
                        Gdiplus::GraphicsPath hp;
                        addRoundedRect(hp, static_cast<float>(attach_btn_rc_.left), static_cast<float>(attach_btn_rc_.top),
                            static_cast<float>(attach_btn_rc_.right - attach_btn_rc_.left),
                            static_cast<float>(attach_btn_rc_.bottom - attach_btn_rc_.top), 7.0f);
                        Gdiplus::SolidBrush hb(Gdiplus::Color(22, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                        g.FillPath(&hb, &hp);
                    }
                    Gdiplus::Color icCol = full
                        ? QpMarkdown::toGdipColor(mutCol, 105)
                        : (hasImgs ? Gdiplus::Color(245, acR, acG, acB)
                                   : (hover_attach_ ? QpMarkdown::toGdipColor(fgCol, 240) : QpMarkdown::toGdipColor(mutCol, 215)));
                    LineIcons::draw(g, LineIcons::IconKind::Image,
                        static_cast<float>(attach_btn_rc_.left) + 6.0f, hdrCenterY - 8.0f, 16.0f, icCol, 1.45f);
                }

                if (drawModelTag) {
                    bool tagHot = hover_model_tag_ || model_menu_open_;
                    Gdiplus::GraphicsPath tagPath;
                    addRoundedRect(tagPath, tagX, tagY, tagW, tagH, 6.0f);
                    Gdiplus::SolidBrush tagBg(tagHot
                        ? Gdiplus::Color(42, acR, acG, acB)
                        : Gdiplus::Color(18, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                    g.FillPath(&tagBg, &tagPath);
                    Gdiplus::Pen tagPen(tagHot
                        ? Gdiplus::Color(135, acR, acG, acB)
                        : Gdiplus::Color(35, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                    g.DrawPath(&tagPen, &tagPath);

                    // Minimal downward chevron on right edge of clickable model pill
                    float chX = tagX + tagW - 13.0f;
                    float chY = tagY + tagH * 0.5f - 1.5f;
                    Gdiplus::Pen chevPen(tagHot
                        ? Gdiplus::Color(240, acR, acG, acB)
                        : QpMarkdown::toGdipColor(mutCol, 210), 1.35f);
                    chevPen.SetStartCap(Gdiplus::LineCapRound);
                    chevPen.SetEndCap(Gdiplus::LineCapRound);
                    g.DrawLine(&chevPen, chX, chY, chX + 3.2f, chY + 3.2f);
                    g.DrawLine(&chevPen, chX + 3.2f, chY + 3.2f, chX + 6.4f, chY);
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

                // Input selection fill, focus-space underline, and standard caret position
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
                            float x1 = cursorX + measureDeterministic(ln.text.substr(0, hs));
                            float x2 = cursorX + measureDeterministic(ln.text.substr(0, he));
                            Gdiplus::SolidBrush selFill(Gdiplus::Color(105, acR, acG, acB));
                            g.FillRectangle(&selFill, x1, curY, std::max(2.0f, x2 - x1), fInput * 1.28f);
                        }

                        float cx = cursorX;
                        for (size_t j = 0; j < ln.text.size(); ++j) {
                            size_t gIdx = lnStart + j;
                            wchar_t ch = ln.text[j];
                            float cw = getCharAdvance(ch);
                            if (gIdx == caret_pos) { caretDrawX = cx; caretDrawY = curY; }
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
                        if (caret_pos == lnEnd) { caretDrawX = cx; caretDrawY = curY; }
                        if (i + 1 < wrappedInput.size()) curY += lineH;
                    }
                }
                if (!focusCharActive) {
                    drawStandardCaret(g, caretDrawX, caretDrawY, lineH, acR, acG, acB);
                }
            }
            // Attached Images Strip (up to 5 thumbnails in ? mode)
            if (aBarH > 0) {
                float ay = isInputAtBottom() ? static_cast<float>(hdrTopY - aBarH + 4) : static_cast<float>(hdrH + 4);
                float ax = static_cast<float>(pad + 8);
                constexpr float kThumb = 42.0f;
                constexpr float kGap = 8.0f;

                Gdiplus::Pen thumbBorder(Gdiplus::Color(80, acR, acG, acB), 1.0f);
                Gdiplus::SolidBrush xBg(Gdiplus::Color(215, 22, 24, 30));
                Gdiplus::Pen xPen(Gdiplus::Color(245, 248, 250, 255), 1.3f);

                for (size_t i = 0; i < attached_ai_images_.size() && i < static_cast<size_t>(MAX_AI_IMAGES); ++i) {
                    QpMarkdown::drawRoundedImage(g, attached_ai_images_[i], ax, ay, kThumb, kThumb, 7.0f, true, 96, 96);
                    Gdiplus::GraphicsPath tp;
                    addRoundedRect(tp, ax, ay, kThumb, kThumb, 7.0f);
                    g.DrawPath(&thumbBorder, &tp);

                    float bx = ax + kThumb - 13.0f;
                    float by = ay - 2.0f;
                    g.FillEllipse(&xBg, bx, by, 15.0f, 15.0f);
                    g.DrawLine(&xPen, bx + 4.5f, by + 4.5f, bx + 10.5f, by + 10.5f);
                    g.DrawLine(&xPen, bx + 10.5f, by + 4.5f, bx + 4.5f, by + 10.5f);
                    attach_close_rcs_.push_back({
                        static_cast<LONG>(bx - 2), static_cast<LONG>(by - 2),
                        static_cast<LONG>(bx + 17), static_cast<LONG>(by + 17)
                    });

                    ax += kThumb + kGap;
                }

                if (static_cast<int>(attached_ai_images_.size()) < MAX_AI_IMAGES) {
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
                    attach_add_rc_ = {
                        static_cast<LONG>(ax), static_cast<LONG>(ay),
                        static_cast<LONG>(ax + kThumb), static_cast<LONG>(ay + kThumb)
                    };
                }
            }

            // Dismissible Quoted Reference Bar background
            if (qBarH > 0) {
                float qy = isInputAtBottom() ? static_cast<float>(hdrTopY - aBarH - qBarH + 2) : static_cast<float>(hdrH + aBarH + 2);
                float qx = static_cast<float>(pad + 6);
                float qw = std::max(100.0f, static_cast<float>(w - (pad + 6) * 2));
                float qh = static_cast<float>(qBarH - 6);

                Gdiplus::GraphicsPath qp;
                addRoundedRect(qp, qx, qy, qw, qh, 7.0f);
                Gdiplus::SolidBrush qBg(Gdiplus::Color(26, acR, acG, acB));
                Gdiplus::Pen qBorder(Gdiplus::Color(68, acR, acG, acB), 1.0f);
                g.FillPath(&qBg, &qp);
                g.DrawPath(&qBorder, &qp);

                Gdiplus::SolidBrush qBar(Gdiplus::Color(230, acR, acG, acB));
                g.FillRectangle(&qBar, qx + 6.0f, qy + 5.0f, 2.5f, qh - 10.0f);

                float closeX = qx + qw - 24.0f;
                quote_bar_close_rc_ = {
                    static_cast<LONG>(closeX - 4.0f), static_cast<LONG>(qy),
                    static_cast<LONG>(qx + qw), static_cast<LONG>(qy + qh)
                };
                Gdiplus::Pen xPen(QpMarkdown::toGdipColor(mutCol, 220), 1.4f);
                g.DrawLine(&xPen, closeX + 3.0f, qy + qh * 0.5f - 4.0f, closeX + 11.0f, qy + qh * 0.5f + 4.0f);
                g.DrawLine(&xPen, closeX + 11.0f, qy + qh * 0.5f - 4.0f, closeX + 3.0f, qy + qh * 0.5f + 4.0f);
            }

            // Divider between search box and body
            bool hasBody = isAns || dockVis || !results.empty();
            if (!hideHdr && hasBody && config->header_divider > 0) {
                float divY = isInputAtBottom() ? static_cast<float>(hdrTopY - auxH) : static_cast<float>(hdrH + auxH);
                float inset = (config->header_divider == 2) ? 0.0f : static_cast<float>(pad + 4);
                Gdiplus::Pen divPen(Gdiplus::Color(isLight ? 26 : 24,
                    isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                g.DrawLine(&divPen, inset, divY, static_cast<float>(w) - inset, divY);
            }

            // Quick-Dock backgrounds & icons
            if (dockVis) {
                bool keyboardOnDock = input_text.empty() && results.empty();
                for (int i = 0; i < static_cast<int>(dock_actions.size()); ++i) {
                    const auto& act = dock_actions[static_cast<size_t>(i)];
                    if (act.rc.right <= act.rc.left) continue;
                    float dx = static_cast<float>(act.rc.left);
                    float dy = static_cast<float>(act.rc.top);
                    float cw = static_cast<float>(act.rc.right - act.rc.left);
                    float ch = static_cast<float>(act.rc.bottom - act.rc.top);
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

            // Chat scrollbar OR results selection pill + subtle hover row + row icons / image thumbnails
            if (isAns) {
                if (config->chat_scrollbar_style != 2 && answer_max_scroll > 1.0f && answer_content_h > 1.0f) {
                    float trackX = static_cast<float>(w - pad) - 2.0f;
                    float trackY = static_cast<float>(chatClipRc.top);
                    float trackH = static_cast<float>(chatClipRc.bottom - chatClipRc.top);
                    answer_scroll_track = {
                        static_cast<LONG>(trackX - 8.0f), static_cast<LONG>(trackY),
                        static_cast<LONG>(trackX + 10.0f), static_cast<LONG>(trackY + trackH)
                    };

                    float thumbH = std::max(28.0f, trackH * (trackH / answer_content_h));
                    float ratio = std::clamp(answer_scroll / answer_max_scroll, 0.0f, 1.0f);
                    float thumbY = trackY + ratio * (trackH - thumbH);

                    int thumbAlpha = (config->chat_scrollbar_style == 1 && !dragging_scrollbar) ? 55 : (dragging_scrollbar ? 220 : 120);
                    Gdiplus::SolidBrush thumbBr(Gdiplus::Color(thumbAlpha, acR, acG, acB));
                    Gdiplus::GraphicsPath thumbPath;
                    addRoundedRect(thumbPath, trackX, thumbY, 4.0f, thumbH, 2.0f);
                    g.FillPath(&thumbBr, &thumbPath);
                }
            } else if (!rowMeta.empty() && visEnd > visStart) {
                int rowH = config->row_height;
                float pillRadius = std::min(static_cast<float>(config->item_radius), static_cast<float>(rowH) * 0.45f);
                bool selVisible = (selected_idx >= visStart && selected_idx < visEnd);

                // Subtle Apple-style hover wash on non-selected row
                if (!menu_open && !model_menu_open_ && hover_row_idx_ >= visStart &&
                    hover_row_idx_ < visEnd && hover_row_idx_ != selected_idx) {
                    const auto& hbox = rowMeta[static_cast<size_t>(hover_row_idx_)].box;
                    Gdiplus::GraphicsPath hp;
                    addRoundedRect(hp, hbox.X, hbox.Y, hbox.Width, hbox.Height, pillRadius);
                    Gdiplus::SolidBrush hb(Gdiplus::Color(isLight ? 12 : 14, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                    g.FillPath(&hb, &hp);
                }

                COLORREF pillTint = (recentMode || (hasChip && active_chip->trigger == L"?"))
                    ? RGB(167, 139, 250)
                    : (no_focus_cb_mode_ ? RGB(52, 211, 153) : config->accent_color);
                BYTE pr = GetRValue(pillTint), pg = GetGValue(pillTint), pb = GetBValue(pillTint);

                if (selVisible) {
                    float targetPillY = rowYs[static_cast<size_t>(selected_idx)];
                    if (!sel_pill_init || !config->animations || !config->anim_selection) {
                        sel_pill_y = targetPillY;
                        sel_pill_init = true;
                    }
                    float rowLeft = static_cast<float>(pad);
                    float rowW = std::max(120.0f, static_cast<float>(w - pad * 2));
                    Gdiplus::RectF pillBox(rowLeft, sel_pill_y, rowW, static_cast<float>(rowH));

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
                }

                Gdiplus::Pen thumbBorder(Gdiplus::Color(65, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                for (int i = visStart; i < visEnd; ++i) {
                    const auto& item = results[static_cast<size_t>(i)];
                    const auto& rm = rowMeta[static_cast<size_t>(i)];
                    float icX = rm.box.X + 12.0f + (rm.hasNum ? 20.0f : 0.0f);

                    if (!item.preview_image_path.empty()) {
                        float thumbH = std::max(26.0f, static_cast<float>(rowH) - 10.0f);
                        float thumbW = std::round(thumbH * 1.45f);
                        float thumbY = rm.box.Y + (static_cast<float>(rowH) - thumbH) * 0.5f;
                        QpMarkdown::drawRoundedImage(g, item.preview_image_path, icX, thumbY, thumbW, thumbH, 5.0f, true, 96, 64);
                        Gdiplus::GraphicsPath tp;
                        addRoundedRect(tp, icX, thumbY, thumbW, thumbH, 5.0f);
                        g.DrawPath(&thumbBorder, &tp);
                    } else if (showIcons) {
                        Gdiplus::Color icCol = (config->icon_tint == 1)
                            ? Gdiplus::Color(rm.sel ? 255 : 210, acR, acG, acB)
                            : (rm.sel ? QpMarkdown::toGdipColor(fgCol, 255) : QpMarkdown::toGdipColor(softMutCol, 210));
                        LineIcons::drawForItem(g, *config, item.category, item.badge, item.title, item.shell_path,
                            icX, rm.box.Y + (static_cast<float>(rowH) - iconSz) * 0.5f, iconSz, icCol, 1.45f, false);
                    }

                    if (rm.sel && config->show_selection_arrow) {
                        LineIcons::draw(g, LineIcons::IconKind::ArrowRight,
                            rm.box.X + rm.box.Width - 26.0f, rm.box.Y + (static_cast<float>(rowH) - 13.0f) * 0.5f,
                            13.0f, Gdiplus::Color(225, pr, pg, pb), 1.5f);
                    }
                }

                // Thin scrollbar indicator for scrollable 'cb' and '?' Recent Chats lists
                if (isScrollableListActive() && static_cast<int>(results.size()) > (visEnd - visStart)) {
                    float topRowY = std::min(rowYs[static_cast<size_t>(visStart)], rowYs[static_cast<size_t>(visEnd - 1)]);
                    float botRowY = std::max(rowYs[static_cast<size_t>(visStart)], rowYs[static_cast<size_t>(visEnd - 1)]) + static_cast<float>(rowH);
                    float trackX = static_cast<float>(w - pad) - 2.0f;
                    float trackY = topRowY + 4.0f;
                    float trackH = std::max(16.0f, (botRowY - topRowY) - 8.0f);
                    float totalF = static_cast<float>(results.size());
                    float visF = static_cast<float>(visEnd - visStart);
                    float thumbH = std::max(24.0f, trackH * (visF / totalF));
                    int maxOff = maxListScrollOffset();
                    float ratio = (maxOff > 0) ? (static_cast<float>(list_scroll_offset_) / static_cast<float>(maxOff)) : 0.0f;
                    float thumbY = isInputAtBottom()
                        ? (trackY + (1.0f - ratio) * (trackH - thumbH))
                        : (trackY + ratio * (trackH - thumbH));

                    Gdiplus::SolidBrush trackBr(Gdiplus::Color(28, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                    Gdiplus::GraphicsPath trPath;
                    addRoundedRect(trPath, trackX, trackY, 3.5f, trackH, 1.75f);
                    g.FillPath(&trackBr, &trPath);

                    Gdiplus::SolidBrush thumbBr(Gdiplus::Color(145, pr, pg, pb));
                    Gdiplus::GraphicsPath thPath;
                    addRoundedRect(thPath, trackX, thumbY, 3.5f, thumbH, 1.75f);
                    g.FillPath(&thumbBr, &thPath);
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
                    COLORREF tagTxtCol = (hover_model_tag_ || model_menu_open_) ? fgCol : softMutCol;
                    drawGdiTextBox(win_buf_dc, gdi_fonts_.meta, tagTxtCol, modelTagText,
                        tagX + 7.0f, tagY, std::max(16.0f, tagW - 22.0f), tagH, 0, true, true);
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
                    HGDIOBJ oldF = SelectObject(win_buf_dc, gdi_fonts_.input);
                    for (size_t i = 0; i < wrappedInput.size(); ++i) {
                        const auto& ln = wrappedInput[i];
                        size_t lnStart = ln.start_idx;
                        float cx = cursorX;

                        for (size_t j = 0; j < ln.text.size(); ++j) {
                            size_t gIdx = lnStart + j;
                            wchar_t ch = ln.text[j];
                            float cw = getCharAdvance(ch);
                            bool isFocusGlyph = (focusCharActive && gIdx == caret_pos - 1);

                            if (isFocusGlyph) {
                                if (ch != L' ') {
                                    SelectObject(win_buf_dc, gdi_fonts_.focusChar);
                                    SetTextColor(win_buf_dc, config->accent_color);
                                    TextOutW(win_buf_dc, static_cast<int>(std::round(cx - 0.5f)),
                                        static_cast<int>(std::round(curY - 2.6f)), &ch, 1);
                                    SelectObject(win_buf_dc, gdi_fonts_.input);
                                }
                                cx += cw + 2.2f;
                            } else {
                                if (ch != L' ') {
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

                    if (input_text.empty() && hasChip && active_chip->trigger == L"?") {
                        if (config->show_placeholder) {
                            const wchar_t* ph = !quoted_ref_text_.empty()
                                ? L"Reply to quoted excerpt..."
                                : (!attached_ai_images_.empty()
                                    ? L"Ask about image(s) or press Enter..."
                                    : (isAns ? L"Ask a follow-up... (Ctrl+M model)" : L"Ask anything, Ctrl+V image, Ctrl+M model..."));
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
                float ay = isInputAtBottom() ? static_cast<float>(hdrTopY - aBarH + 4) : static_cast<float>(hdrH + 4);
                std::wstring badgeTxt = std::to_wstring(attached_ai_images_.size()) + L"/" + std::to_wstring(MAX_AI_IMAGES) + L" images";
                drawGdiTextBox(win_buf_dc, gdi_fonts_.meta, mutCol, badgeTxt,
                    static_cast<float>(w - pad - 96), ay, 88.0f, 42.0f, 2, true, false);
            }

            // Quote bar text
            if (qBarH > 0) {
                float qy = isInputAtBottom() ? static_cast<float>(hdrTopY - aBarH - qBarH + 2) : static_cast<float>(hdrH + aBarH + 2);
                float qx = static_cast<float>(pad + 6);
                float qw = std::max(100.0f, static_cast<float>(w - (pad + 6) * 2));
                float qh = static_cast<float>(qBarH - 6);

                std::wstring previewQ = quoted_ref_text_;
                for (auto& c : previewQ) if (c == L'\r' || c == L'\n') c = L' ';
                previewQ = L"\u21B3  \"" + previewQ + L"\"";
                drawGdiTextBox(win_buf_dc, gdi_fonts_.meta, softMutCol, previewQ,
                    qx + 15.0f, qy, qw - 44.0f, qh, 0, true, true);
            }

            // Quick-Dock text labels
            if (dockVis && config->dock_style != 2) {
                for (const auto& act : dock_actions) {
                    if (act.rc.right <= act.rc.left) continue;
                    drawGdiTextBox(win_buf_dc, gdi_fonts_.dock, fgCol, act.label,
                        static_cast<float>(act.rc.left) + 29.0f, static_cast<float>(act.rc.top),
                        static_cast<float>(act.rc.right - act.rc.left) - 34.0f,
                        static_cast<float>(act.rc.bottom - act.rc.top), 0, true, false);
                }
            }

            // Category headers & Result rows
            if (!isAns && !rowMeta.empty()) {
                for (const auto& ch : catHeaders) {
                    std::wstring catUpper = ch.label;
                    for (auto& c : catUpper) c = static_cast<wchar_t>(towupper(c));
                    drawGdiTextBox(win_buf_dc, gdi_fonts_.cat, mutCol, catUpper,
                        static_cast<float>(pad + 10), ch.y, static_cast<float>(w - pad * 2 - 20), 18.0f, 0, false, true);
                }

                for (int i = visStart; i < visEnd; ++i) {
                    const auto& item = results[static_cast<size_t>(i)];
                    const auto& rm = rowMeta[static_cast<size_t>(i)];

                    if (rm.hasNum) {
                        drawGdiTextBox(win_buf_dc, gdi_fonts_.meta, mutCol, std::to_wstring(i + 1),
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
            if (model_menu_open_ && !model_menu_items_.empty()) {
                drawOpaqueModelSwitcherOverlay(w, h, rad, hdrTopY, hdrH, isLight, fgCol, mutCol, softMutCol, acR, acG, acB);
            } else if (menu_open && !menu_items.empty()) {
                // 1. Dim the palette surface & underlying text
                {
                    Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
                    Gdiplus::Graphics g(&canvas);
                    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                    Gdiplus::GraphicsPath bgPath;
                    addRoundedRect(bgPath, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f, rad);
                    g.SetClip(&bgPath);
                    Gdiplus::SolidBrush dimBr(Gdiplus::Color(95, 0, 0, 0));
                    g.FillRectangle(&dimBr, 0, 0, w, h);
                }

                // 2. Apply user palette opacity behind the menu so the menu card stays 100% solid opaque
                GdiFlush();
                uint32_t winAlpha = static_cast<uint32_t>(std::clamp(static_cast<int>(std::round(current_alpha)), 0, 255));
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

                // 3. Draw 100% solid opaque context menu card, shadow, active highlight & border on top
                {
                    Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
                    Gdiplus::Graphics g(&canvas);
                    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

                    Gdiplus::GraphicsPath bgPath;
                    addRoundedRect(bgPath, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f, rad);
                    g.SetClip(&bgPath);

                    float mRad = std::min(10.0f, static_cast<float>(std::max(6, config->corner_radius - 2)));

                    Gdiplus::GraphicsPath shPath;
                    addRoundedRect(shPath, static_cast<float>(mX) - 1.0f, static_cast<float>(mY) + 2.0f,
                        static_cast<float>(MENU_W) + 2.0f, static_cast<float>(mH) + 2.0f, mRad + 1.0f);
                    Gdiplus::SolidBrush shBr(Gdiplus::Color(115, 0, 0, 0));
                    g.FillPath(&shBr, &shPath);

                    Gdiplus::GraphicsPath mPath;
                    addRoundedRect(mPath, static_cast<float>(mX), static_cast<float>(mY),
                        static_cast<float>(MENU_W), static_cast<float>(mH), mRad);
                    COLORREF mCol = isLight ? QpMarkdown::blendColor(config->bg_color, RGB(0, 0, 0), 12)
                                            : QpMarkdown::blendColor(config->bg_color, RGB(255, 255, 255), 16);
                    Gdiplus::SolidBrush mBg(QpMarkdown::toGdipColor(mCol, 255));
                    g.FillPath(&mBg, &mPath);

                    if (menu_idx >= 0 && menu_idx < static_cast<int>(menu_items.size())) {
                        float iy = static_cast<float>(mY + 6 + menu_idx * MENU_ITEM_H);
                        Gdiplus::GraphicsPath hPath;
                        addRoundedRect(hPath, static_cast<float>(mX + 6), iy,
                            static_cast<float>(MENU_W - 12), static_cast<float>(MENU_ITEM_H - 2), 7.0f);
                        COLORREF hiRowCol = QpMarkdown::blendColor(mCol, config->accent_color, isLight ? 45 : 72);
                        Gdiplus::SolidBrush hBg(QpMarkdown::toGdipColor(hiRowCol, 255));
                        g.FillPath(&hBg, &hPath);
                    }

                    Gdiplus::Pen mBorder(Gdiplus::Color(150, acR, acG, acB), 1.0f);
                    g.DrawPath(&mBorder, &mPath);
                }

                // 4. Render ClearType menu text and restore opaque menu alpha
                GdiFlush();
                int rx0 = std::clamp(mX, 0, w);
                int ry0 = std::clamp(mY, 0, h);
                int rx1 = std::clamp(mX + MENU_W, 0, w);
                int ry1 = std::clamp(mY + mH, 0, h);
                int rw = std::max(0, rx1 - rx0);
                int rh = std::max(0, ry1 - ry0);
                std::vector<uint8_t> menuAlpha(static_cast<size_t>(rw) * static_cast<size_t>(rh), 255);
                {
                    const uint32_t* px = static_cast<const uint32_t*>(win_buf_bits);
                    for (int row = 0; row < rh; ++row) {
                        for (int col = 0; col < rw; ++col) {
                            menuAlpha[static_cast<size_t>(row) * static_cast<size_t>(rw) + static_cast<size_t>(col)] =
                                static_cast<uint8_t>(px[(ry0 + row) * w + (rx0 + col)] >> 24);
                        }
                    }
                }

                {
                    int savedDC = SaveDC(win_buf_dc);
                    SetBkMode(win_buf_dc, TRANSPARENT);
                    for (int i = 0; i < static_cast<int>(menu_items.size()); ++i) {
                        float iy = static_cast<float>(mY + 6 + i * MENU_ITEM_H);
                        drawGdiTextBox(win_buf_dc, gdi_fonts_.menu, fgCol, menu_items[static_cast<size_t>(i)].label,
                            static_cast<float>(mX + 16), iy, static_cast<float>(MENU_W - 28),
                            static_cast<float>(MENU_ITEM_H - 2), 0, true, true);
                    }
                    RestoreDC(win_buf_dc, savedDC);
                }

                restoreAlphaRegionAfterGdi(w, rx0, ry0, rw, rh, menuAlpha);
            }

            Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
            Gdiplus::Graphics g(&canvas);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
            drawOuterBorder(g, w, h, rad, isLight, acR, acG, acB);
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

        // ==================== PASS D: FLOATING PILL, MODEL POPOVER & OUTER BORDER ====================
        float_bar_visible_ = false;
        float pillX = 0.0f, pillY = 0.0f, pillW = 132.0f, pillH = 28.0f;
        if (!model_menu_open_ && hasChatSelection() && !selecting_chat_) {
            RECT selRel{};
            if (md_layout.getSelectionViewportRect(chat_sel_anchor_, chat_sel_pos_, answer_scroll, selRel)) {
                float centerX = static_cast<float>(chatClipRc.left) + static_cast<float>(selRel.left + selRel.right) * 0.5f;
                pillX = std::clamp(centerX - pillW * 0.5f, static_cast<float>(pad + 8), static_cast<float>(w - pad) - pillW - 8.0f);
                pillY = static_cast<float>(chatClipRc.top + selRel.top) - pillH - 6.0f;
                if (pillY < static_cast<float>(chatClipRc.top) + 4.0f) {
                    pillY = std::min(static_cast<float>(chatClipRc.bottom) - pillH - 4.0f,
                        static_cast<float>(chatClipRc.top + selRel.bottom) + 6.0f);
                }

                float_bar_visible_ = true;
                float_bar_rc_   = { static_cast<LONG>(pillX), static_cast<LONG>(pillY),
                                    static_cast<LONG>(pillX + pillW), static_cast<LONG>(pillY + pillH) };
                float_copy_rc_  = { static_cast<LONG>(pillX), static_cast<LONG>(pillY),
                                    static_cast<LONG>(pillX + pillW * 0.5f), static_cast<LONG>(pillY + pillH) };
                float_reply_rc_ = { static_cast<LONG>(pillX + pillW * 0.5f), static_cast<LONG>(pillY),
                                    static_cast<LONG>(pillX + pillW), static_cast<LONG>(pillY + pillH) };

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

                    Gdiplus::Pen divPillPen(Gdiplus::Color(48, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                    g.DrawLine(&divPillPen, pillX + pillW * 0.5f, pillY + 5.0f, pillX + pillW * 0.5f, pillY + pillH - 5.0f);

                    LineIcons::draw(g, LineIcons::IconKind::Copy, pillX + 10.0f, pillY + 8.5f, 11.0f,
                        QpMarkdown::toGdipColor(fgCol, 220), 1.35f);
                    LineIcons::draw(g, LineIcons::IconKind::Chat, pillX + pillW * 0.5f + 9.0f, pillY + 8.5f, 11.0f,
                        Gdiplus::Color(255, acR, acG, acB), 1.35f);
                }

                // Snapshot pill alpha, draw crisp ClearType text, and restore rounded-corner alpha cleanly
                GdiFlush();
                int px0 = std::clamp(static_cast<int>(std::floor(pillX)), 0, w);
                int py0 = std::clamp(static_cast<int>(std::floor(pillY)), 0, h);
                int px1 = std::clamp(static_cast<int>(std::ceil(pillX + pillW)), 0, w);
                int py1 = std::clamp(static_cast<int>(std::ceil(pillY + pillH)), 0, h);
                int pw = std::max(0, px1 - px0);
                int ph = std::max(0, py1 - py0);
                std::vector<uint8_t> pillAlpha(static_cast<size_t>(pw) * static_cast<size_t>(ph), 255);
                {
                    const uint32_t* px = static_cast<const uint32_t*>(win_buf_bits);
                    for (int row = 0; row < ph; ++row) {
                        for (int col = 0; col < pw; ++col) {
                            pillAlpha[static_cast<size_t>(row) * static_cast<size_t>(pw) + static_cast<size_t>(col)] =
                                static_cast<uint8_t>(px[(py0 + row) * w + (px0 + col)] >> 24);
                        }
                    }
                }

                int savedDC = SaveDC(win_buf_dc);
                SetBkMode(win_buf_dc, TRANSPARENT);
                drawGdiTextBox(win_buf_dc, gdi_fonts_.pill, fgCol, L"Copy", pillX + 24.0f, pillY, 42.0f, pillH, 0, true, false);
                drawGdiTextBox(win_buf_dc, gdi_fonts_.pill, config->accent_color, L"Reply",
                    pillX + pillW * 0.5f + 23.0f, pillY, 44.0f, pillH, 0, true, false);
                RestoreDC(win_buf_dc, savedDC);

                restoreAlphaRegionAfterGdi(w, px0, py0, pw, ph, pillAlpha);
            }
        }

        if (model_menu_open_ && !model_menu_items_.empty()) {
            drawOpaqueModelSwitcherOverlay(w, h, rad, hdrTopY, hdrH, isLight, fgCol, mutCol, softMutCol, acR, acG, acB);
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
        for (int i = 0; i < static_cast<int>(dock_actions.size()); ++i) {
            if (PtInRect(&dock_actions[static_cast<size_t>(i)].rc, pt)) return i;
        }
        return -1;
    }

    int hitTestCodeCopy(POINT pt) const {
        if (!PtInRect(&last_chat_clip_rc, pt)) return -1;
        POINT rel{ pt.x - last_chat_clip_rc.left, pt.y - last_chat_clip_rc.top };
        for (int i = 0; i < static_cast<int>(md_layout.code_copy_hits.size()); ++i) {
            if (PtInRect(&md_layout.code_copy_hits[static_cast<size_t>(i)].rc, rel)) return i;
        }
        return -1;
    }

    int hitTestChatLink(POINT pt) const {
        if (!PtInRect(&last_chat_clip_rc, pt)) return -1;
        POINT rel{ pt.x - last_chat_clip_rc.left, pt.y - last_chat_clip_rc.top };
        for (int i = 0; i < static_cast<int>(md_layout.link_hits.size()); ++i) {
            if (PtInRect(&md_layout.link_hits[static_cast<size_t>(i)].rc, rel)) return i;
        }
        return -1;
    }

    int hitTestChatImageAction(POINT pt) const {
        if (!PtInRect(&last_chat_clip_rc, pt)) return -1;
        POINT rel{ pt.x - last_chat_clip_rc.left, pt.y - last_chat_clip_rc.top };
        for (int i = 0; i < static_cast<int>(md_layout.image_action_hits.size()); ++i) {
            if (PtInRect(&md_layout.image_action_hits[static_cast<size_t>(i)].rc, rel)) return i;
        }
        return -1;
    }

    int hitTestMenu(POINT pt) const {
        if (!menu_open || !PtInRect(&menu_box, pt)) return -1;
        int idx = (pt.y - (menu_box.top + 6)) / MENU_ITEM_H;
        if (idx >= 0 && idx < static_cast<int>(menu_items.size())) return idx;
        return -1;
    }

    int hitTestModelMenu(POINT pt) const {
        if (!model_menu_open_ || !PtInRect(&model_menu_box_, pt)) return -1;
        int idx = (pt.y - (model_menu_box_.top + 6)) / MENU_ITEM_H;
        if (idx >= 0 && idx < static_cast<int>(model_menu_items_.size())) return idx;
        return -1;
    }

    void scrollFromTrackY(int ptY) {
        int trackH = answer_scroll_track.bottom - answer_scroll_track.top;
        if (trackH <= 1 || answer_max_scroll <= 0.0f) return;
        float ratio = std::clamp(static_cast<float>(ptY - answer_scroll_track.top) / static_cast<float>(trackH), 0.0f, 1.0f);
        target_scroll = ratio * answer_max_scroll;
        answer_scroll = target_scroll;
        presentLayered();
    }

    LPCWSTR chooseCursorForPoint(POINT pt) const {
        if (model_menu_open_) {
            return (hitTestModelMenu(pt) >= 0) ? IDC_HAND : IDC_ARROW;
        }
        if (menu_open) {
            return (hitTestMenu(pt) >= 0) ? IDC_HAND : IDC_ARROW;
        }
        if (float_bar_visible_ && PtInRect(&float_bar_rc_, pt)) return IDC_HAND;
        for (const auto& rc : attach_close_rcs_) {
            if (PtInRect(&rc, pt)) return IDC_HAND;
        }
        if (!attached_ai_images_.empty() && PtInRect(&attach_add_rc_, pt)) return IDC_HAND;
        if (isChatMode() && !isHeaderHidden() && PtInRect(&attach_btn_rc_, pt)) return IDC_HAND;
        if (isChatMode() && !isHeaderHidden() && model_tag_rc_.right > model_tag_rc_.left && PtInRect(&model_tag_rc_, pt)) return IDC_HAND;
        if (!quoted_ref_text_.empty() && PtInRect(&quote_bar_close_rc_, pt)) return IDC_HAND;
        if (!isHeaderHidden() && config->show_settings_icon && PtInRect(&gear_rect, pt)) return IDC_HAND;
        if (hitTestDock(pt) >= 0) return IDC_HAND;
        if (isAnswerOpen()) {
            if (hitTestCodeCopy(pt) >= 0 || hitTestChatLink(pt) >= 0 || hitTestChatImageAction(pt) >= 0) return IDC_HAND;
            if (answer_max_scroll > 1.0f && PtInRect(&answer_scroll_track, pt)) return IDC_HAND;
            if (PtInRect(&last_chat_clip_rc, pt)) return IDC_IBEAM;
        } else if (hitTestRow(pt) >= 0) {
            return IDC_HAND;
        }
        if (!isHeaderHidden() && PtInRect(&input_hit_rc_, pt)) return IDC_IBEAM;
        return IDC_ARROW;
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

        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                POINT pt{};
                if (GetCursorPos(&pt) && ScreenToClient(h, &pt)) {
                    SetCursor(LoadCursorW(nullptr, self->chooseCursorForPoint(pt)));
                    return TRUE;
                }
            }
            break;

        case WM_CAPTURECHANGED:
            self->dragging_scrollbar = false;
            self->selecting_chat_ = false;
            self->selecting_input_ = false;
            self->dragging_candidate = false;
            return 0;

        case WM_MOUSELEAVE:
            self->mouse_tracked_ = false;
            if (self->hover_row_idx_ != -1 || self->hover_gear_ || self->hover_attach_ ||
                self->hover_model_tag_ || self->dock_hover_idx != -1) {
                self->hover_row_idx_ = -1;
                self->hover_gear_ = false;
                self->hover_attach_ = false;
                self->hover_model_tag_ = false;
                self->dock_hover_idx = -1;
                self->presentLayered();
            }
            return 0;

        case WM_REBIND_HOTKEY:
            if (HWND host = FindWindowW(L"QuickPaletteHostClass", nullptr)) {
                PostMessageW(host, WM_REBIND_HOTKEY, wp, lp);
            }
            return 0;

        case WM_ANSWER_READY:
            if (self->is_visible) {
                self->clearChatSelection();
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

        case WM_RESTORE_QUERY: {
            std::wstring q;
            {
                std::lock_guard<std::mutex> lock(self->answer_mtx);
                q = std::move(self->pending_restore_query_);
                self->pending_restore_query_.clear();
            }
            if (!q.empty() && self->is_visible && self->isChatMode() && self->input_text.empty()) {
                self->input_text = std::move(q);
                self->caret_pos = self->sel_anchor = self->input_text.size();
                self->onInputEdited();
            }
            return 0;
        }

        case WM_MOUSEWHEEL: {
            if (self->model_menu_open_ || self->menu_open) return 0;
            if (!self->isAnswerOpen() && self->maxListScrollOffset() > 0) {
                int delta = GET_WHEEL_DELTA_WPARAM(wp);
                int lines = std::max(1, std::abs(delta) / WHEEL_DELTA);
                bool scrollFurther = self->isInputAtBottom() ? (delta > 0) : (delta < 0);
                self->list_scroll_offset_ = std::clamp(
                    self->list_scroll_offset_ + (scrollFurther ? lines : -lines),
                    0, self->maxListScrollOffset());
                self->sel_pill_init = false;
                self->presentLayered();
                return 0;
            }
            if (self->isAnswerOpen() && self->answer_max_scroll > 0.0f) {
                int delta = GET_WHEEL_DELTA_WPARAM(wp);
                float step = self->computeMouseWheelStep(delta);
                if (step != 0.0f) {
                    self->target_scroll = std::clamp(self->target_scroll + step, 0.0f, self->answer_max_scroll);
                    if (!self->config->animations || !self->config->anim_scroll) {
                        self->answer_scroll = self->target_scroll;
                        self->presentLayered();
                    } else {
                        self->ensureAnimTimer();
                    }
                }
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

                if (self->sel_pill_init && self->isInputAtBottom() && self->current_height != prevH) {
                    self->sel_pill_y += (self->current_height - prevH);
                }

                float targetAlpha = static_cast<float>(self->config->opacity);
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
                    int idx = std::clamp(self->selected_idx, 0, static_cast<int>(self->results.size()) - 1);
                    int hdrTop = 0; float dY = 0.0f;
                    std::vector<float> rYs;
                    std::vector<CatHeader> chs;
                    self->computeLayoutMetrics(static_cast<int>(std::round(self->current_height)), hdrTop, dY, rYs, chs);
                    float desiredY = (idx < static_cast<int>(rYs.size()) && rYs[static_cast<size_t>(idx)] > -5000.0f)
                        ? rYs[static_cast<size_t>(idx)] : self->sel_pill_y;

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

            if (self->model_menu_open_) {
                if (wp == VK_ESCAPE || wp == VK_LEFT || (ctrl && wp == 'M')) {
                    self->closeModelSwitcherMenu();
                    return 0;
                }
                if (wp == VK_DOWN) {
                    int n = static_cast<int>(self->model_menu_items_.size());
                    if (n > 0) self->model_menu_idx_ = (self->model_menu_idx_ + 1) % n;
                    self->presentLayered();
                    return 0;
                }
                if (wp == VK_UP) {
                    int n = static_cast<int>(self->model_menu_items_.size());
                    if (n > 0) self->model_menu_idx_ = (self->model_menu_idx_ - 1 + n) % n;
                    self->presentLayered();
                    return 0;
                }
                if (wp == VK_RETURN || wp == VK_RIGHT) {
                    self->executeModelMenuSelection();
                    return 0;
                }
                return 0;
            }

            if (self->menu_open) {
                if (wp == VK_ESCAPE || wp == VK_LEFT) {
                    self->menu_open = false;
                    self->recalcTargetHeight();
                    self->presentLayered();
                    return 0;
                }
                if (wp == VK_DOWN) {
                    self->menu_idx = (self->menu_idx + 1) % static_cast<int>(self->menu_items.size());
                    self->presentLayered();
                    return 0;
                }
                if (wp == VK_UP) {
                    self->menu_idx = (self->menu_idx - 1 + static_cast<int>(self->menu_items.size())) % static_cast<int>(self->menu_items.size());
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

            if (ctrl && wp == 'M' && self->isChatMode()) {
                self->openModelSwitcherMenu();
                return 0;
            }

            if (ctrl && wp == 'O' && self->isChatMode()) {
                self->pickImagesForAi();
                return 0;
            }

            if (ctrl && wp == 'N' && self->isChatMode()) {
                self->startFreshAiChat();
                return 0;
            }

            if (ctrl && wp == 'P' && !ansOpen) {
                self->flushPendingQuery();
                if (self->selected_idx >= 0 && self->selected_idx < static_cast<int>(self->results.size()) &&
                    self->results[static_cast<size_t>(self->selected_idx)].on_pin) {
                    auto pinFn = self->results[static_cast<size_t>(self->selected_idx)].on_pin;
                    pinFn();
                    return 0;
                }
            }

            if (alt && self->config->show_quick_numbers && !ansOpen) {
                self->flushPendingQuery();
                if (!self->results.empty()) {
                    int digit = -1;
                    if (wp >= '1' && wp <= '9') digit = static_cast<int>(wp - '1');
                    else if (wp >= VK_NUMPAD1 && wp <= VK_NUMPAD9) digit = static_cast<int>(wp - VK_NUMPAD1);
                    if (digit >= 0 && digit < static_cast<int>(self->results.size())) {
                        self->selected_idx = digit;
                        self->executeSelected();
                        return 0;
                    }
                }
            }

            if (wp == VK_ESCAPE) {
                if (self->hasChatSelection()) {
                    self->clearChatSelection();
                    self->presentLayered();
                } else if (!self->quoted_ref_text_.empty()) {
                    self->quoted_ref_text_.clear();
                    self->recalcTargetHeight();
                    self->presentLayered();
                } else if (!self->attached_ai_images_.empty()) {
                    self->cleanupTempPastedImages();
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
                self->executeSelected();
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
                if (ShellUtils::openClipboardRetry(h)) {
                    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
                    if (hData) {
                        const wchar_t* psz = static_cast<const wchar_t*>(GlobalLock(hData));
                        if (psz) {
                            std::wstring pasted(psz);
                            GlobalUnlock(hData);
                            std::wstring clean;
                            clean.reserve(std::min<size_t>(pasted.size(), MAX_INPUT_CHARS));
                            for (wchar_t c : pasted) {
                                if (c == L'\r') continue;
                                if (c == L'\n') clean.push_back(L' ');
                                else if (c >= 32 && c != 0x7F) clean.push_back(c);
                                if (clean.size() >= MAX_INPUT_CHARS) break;
                            }
                            if (!clean.empty()) {
                                self->insertTextAtCaret(clean);
                                self->onInputEdited();
                            }
                        }
                    }
                    CloseClipboard();
                }
                return 0;
            }

            if (self->isQuickDockVisible() && self->input_text.empty() && self->results.empty()) {
                int nDock = static_cast<int>(self->dock_actions.size());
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
                    self->caret_pos = ctrl ? self->prevWordPos(self->caret_pos) : (self->caret_pos - 1);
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
                    self->caret_pos = ctrl ? self->nextWordPos(self->caret_pos) : (self->caret_pos + 1);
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
                } else if (self->caret_pos < self->input_text.size()) {
                    size_t delEnd = ctrl ? self->nextWordPos(self->caret_pos) : (self->caret_pos + 1);
                    self->input_text.erase(self->caret_pos, delEnd - self->caret_pos);
                    self->onInputEdited();
                } else if (self->input_text.empty() && !ansOpen &&
                           self->selected_idx >= 0 && self->selected_idx < static_cast<int>(self->results.size()) &&
                           self->results[static_cast<size_t>(self->selected_idx)].on_delete) {
                    auto delFn = self->results[static_cast<size_t>(self->selected_idx)].on_delete;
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
                    if (!self->config->animations || !self->config->anim_scroll) {
                        self->answer_scroll = self->target_scroll;
                        self->presentLayered();
                    } else {
                        self->ensureAnimTimer();
                    }
                } else {
                    self->flushPendingQuery();
                    if (!self->results.empty()) {
                        int n = static_cast<int>(self->results.size());
                        if (self->isScrollableListActive() && (wp == VK_PRIOR || wp == VK_NEXT)) {
                            int step = std::max(1, self->config->max_results - 1);
                            int dir = (wp == VK_NEXT) ? 1 : -1;
                            if (self->isInputAtBottom()) dir = -dir;
                            self->selected_idx = std::clamp(self->selected_idx + dir * step, 0, n - 1);
                        } else {
                            int dir = isDown ? 1 : -1;
                            if (self->isInputAtBottom()) dir = -dir;
                            self->selected_idx = (self->selected_idx + dir + n) % n;
                        }
                        self->ensureSelectedRowVisible();
                        if (!self->config->animations || !self->config->anim_selection) {
                            int hdrTop = 0; float dY = 0.0f; std::vector<float> rYs; std::vector<CatHeader> chs;
                            self->computeLayoutMetrics(static_cast<int>(std::round(self->current_height)), hdrTop, dY, rYs, chs);
                            if (self->selected_idx < static_cast<int>(rYs.size()) && rYs[static_cast<size_t>(self->selected_idx)] > -5000.0f) {
                                self->sel_pill_y = rYs[static_cast<size_t>(self->selected_idx)];
                            }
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
                    int n = static_cast<int>(self->results.size());
                    self->selected_idx = shift ? (self->selected_idx - 1 + n) % n : (self->selected_idx + 1) % n;
                    self->ensureSelectedRowVisible();
                    if (self->config->animations && self->config->anim_selection) self->ensureAnimTimer();
                    self->presentLayered();
                }
                return 0;
            }
            return 0;
        }

        case WM_CHAR:
            if (self->menu_open || self->model_menu_open_ || self->no_focus_cb_mode_) return 0;
            self->caret_visible = true;
            // Ctrl+Backspace sends 0x7F (DEL) in Win32 WM_CHAR
            if (wp == 0x7F) {
                if (self->hasSelection()) {
                    self->deleteSelection();
                    self->onInputEdited();
                } else if (self->caret_pos > 0) {
                    size_t startPos = self->prevWordPos(self->caret_pos);
                    self->input_text.erase(startPos, self->caret_pos - startPos);
                    self->caret_pos = self->sel_anchor = startPos;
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
                        size_t startPos = self->prevWordPos(self->caret_pos);
                        self->input_text.erase(startPos, self->caret_pos - startPos);
                        self->caret_pos = self->sel_anchor = startPos;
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
                    std::wstring removed = self->attached_ai_images_.back();
                    self->attached_ai_images_.pop_back();
                    self->removeTempPastedImage(removed);
                    self->recalcTargetHeight();
                    self->updateQuery();
                } else if (self->active_chip.has_value() && !self->rename_mode) {
                if (self->isChatMode()) self->saveCurrentAiDraft();
                    self->preserved_chat_hide_ms_ = 0;
                    self->list_scroll_offset_ = 0;
                    self->active_chip.reset();
                    self->preserved_chat_ = false;
                    self->model_menu_open_ = false;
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
                    if (self->plugins) {
                        for (auto& p : *self->plugins) p->onPaletteHide();
                    }
                    self->updateQuery();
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
            if (wp >= 32 && wp != 0x7F) {
                self->insertTextAtCaret(std::wstring(1, static_cast<wchar_t>(wp)));
                self->onInputEdited();
            }
            return 0;

        case WM_LBUTTONDOWN: {
            POINT pt{ static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
            if (self->model_menu_open_) {
                int mmIdx = self->hitTestModelMenu(pt);
                if (mmIdx >= 0) {
                    self->model_menu_idx_ = mmIdx;
                    self->executeModelMenuSelection();
                } else {
                    self->closeModelSwitcherMenu();
                }
                return 0;
            }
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

            // Clickable AI model switcher pill in ? mode header
            if (self->isChatMode() && !self->isHeaderHidden() &&
                self->model_tag_rc_.right > self->model_tag_rc_.left && PtInRect(&self->model_tag_rc_, pt)) {
                self->openModelSwitcherMenu();
                return 0;
            }

            // Attachment strip clicks (remove single image or '+' add more)
            for (size_t i = 0; i < self->attach_close_rcs_.size() && i < self->attached_ai_images_.size(); ++i) {
                if (PtInRect(&self->attach_close_rcs_[i], pt)) {
                    std::wstring removed = self->attached_ai_images_[i];
                    self->attached_ai_images_.erase(self->attached_ai_images_.begin() + static_cast<ptrdiff_t>(i));
                    self->removeTempPastedImage(removed);
                    self->recalcTargetHeight();
                    self->updateQuery();
                    return 0;
                }
            }
            if (!self->attached_ai_images_.empty() && PtInRect(&self->attach_add_rc_, pt)) {
                self->pickImagesForAi();
                return 0;
            }
            if (self->isChatMode() && !self->isHeaderHidden() && PtInRect(&self->attach_btn_rc_, pt)) {
                self->pickImagesForAi();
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

            // Click-to-place or drag-select caret inside the search input box
            if (!self->isHeaderHidden() && PtInRect(&self->input_hit_rc_, pt)) {
                self->caret_visible = true;
                size_t pos = self->hitTestInputCaret(pt);
                if (GetKeyState(VK_SHIFT) & 0x8000) {
                    self->caret_pos = pos;
                } else {
                    self->caret_pos = self->sel_anchor = pos;
                }
                self->selecting_input_ = true;
                SetCapture(h);
                self->presentLayered();
                return 0;
            }

            // Inline AI image actions (Copy Image / Open Image)
            int imgActIdx = self->hitTestChatImageAction(pt);
            if (imgActIdx >= 0 && imgActIdx < static_cast<int>(self->md_layout.image_action_hits.size())) {
                const auto& act = self->md_layout.image_action_hits[static_cast<size_t>(imgActIdx)];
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
            if (copyIdx >= 0 && copyIdx < static_cast<int>(self->md_layout.code_copy_hits.size())) {
                self->copied_code_snippet = self->md_layout.code_copy_hits[static_cast<size_t>(copyIdx)].code;
                self->chat_cache.invalidate();
                ShellUtils::copyTextToClipboard(h, self->copied_code_snippet);
                self->presentLayered();
                return 0;
            }

            int dIdx = self->hitTestDock(pt);
            if (dIdx >= 0 && dIdx < static_cast<int>(self->dock_actions.size())) {
                auto fn = self->dock_actions[static_cast<size_t>(dIdx)].fn;
                if (fn) fn();
                return 0;
            }

            if (self->answer_max_scroll > 1.0f && PtInRect(&self->answer_scroll_track, pt)) {
                self->dragging_scrollbar = true;
                SetCapture(h);
                self->scrollFromTrackY(pt.y);
                return 0;
            }

            if (self->isAnswerOpen() && PtInRect(&self->last_chat_clip_rc, pt)) {
                float docX = static_cast<float>(pt.x - self->last_chat_clip_rc.left);
                float docY = static_cast<float>(pt.y - self->last_chat_clip_rc.top) + self->answer_scroll;
                size_t charIdx = self->md_layout.hitTestChar(docX, docY);

                DWORD nowMs = GetTickCount();
                bool isDblClick = (nowMs - self->last_chat_click_ms_ <= GetDoubleClickTime()) &&
                                  (std::abs(static_cast<int>(pt.x - self->last_chat_click_pt_.x)) <= 5) &&
                                  (std::abs(static_cast<int>(pt.y - self->last_chat_click_pt_.y)) <= 5);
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
            POINT pt{ static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
            if (!self->mouse_tracked_) {
                TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, h, 0 };
                TrackMouseEvent(&tme);
                self->mouse_tracked_ = true;
            }
            if (self->dragging_scrollbar) {
                self->scrollFromTrackY(pt.y);
                return 0;
            }
            if (self->selecting_input_) {
                size_t pos = self->hitTestInputCaret(pt);
                if (pos != self->caret_pos) {
                    self->caret_pos = pos;
                    self->presentLayered();
                }
                return 0;
            }
            if (self->selecting_chat_) {
                float docX = static_cast<float>(pt.x - self->last_chat_clip_rc.left);
                float docY = static_cast<float>(pt.y - self->last_chat_clip_rc.top) + self->answer_scroll;
                size_t newPos = self->md_layout.hitTestChar(docX, docY);
                if (newPos != self->chat_sel_pos_) {
                    self->chat_sel_pos_ = newPos;
                    self->presentLayered();
                }
                return 0;
            }
            if (self->model_menu_open_) {
                int mmIdx = self->hitTestModelMenu(pt);
                if (mmIdx >= 0 && mmIdx != self->model_menu_idx_) {
                    self->model_menu_idx_ = mmIdx;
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

            bool hoverChanged = false;
            int dIdx = self->hitTestDock(pt);
            if (dIdx != self->dock_hover_idx) {
                self->dock_hover_idx = dIdx;
                hoverChanged = true;
            }
            int rIdx = self->isAnswerOpen() ? -1 : self->hitTestRow(pt);
            if (rIdx != self->hover_row_idx_) {
                self->hover_row_idx_ = rIdx;
                hoverChanged = true;
            }
            bool hGear = (!self->isHeaderHidden() && self->config->show_settings_icon && PtInRect(&self->gear_rect, pt));
            if (hGear != self->hover_gear_) {
                self->hover_gear_ = hGear;
                hoverChanged = true;
            }
            bool hAtt = (!self->isHeaderHidden() && self->isChatMode() && PtInRect(&self->attach_btn_rc_, pt));
            if (hAtt != self->hover_attach_) {
                self->hover_attach_ = hAtt;
                hoverChanged = true;
            }
            bool hModTag = (!self->isHeaderHidden() && self->isChatMode() &&
                            self->model_tag_rc_.right > self->model_tag_rc_.left && PtInRect(&self->model_tag_rc_, pt));
            if (hModTag != self->hover_model_tag_) {
                self->hover_model_tag_ = hModTag;
                hoverChanged = true;
            }
            if (hoverChanged) self->presentLayered();

            if (!self->no_focus_cb_mode_ && self->dragging_candidate &&
                self->drag_item_idx >= 0 && self->drag_item_idx < static_cast<int>(self->results.size())) {
                if (std::abs(static_cast<int>(pt.x - self->drag_start_pt.x)) > 6 ||
                    std::abs(static_cast<int>(pt.y - self->drag_start_pt.y)) > 6) {
                    self->dragging_candidate = false;
                    ReleaseCapture();
                    std::wstring path = self->results[static_cast<size_t>(self->drag_item_idx)].shell_path;
                    if (!path.empty()) ShellUtils::startShellDrag(h, path);
                }
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            POINT pt{ static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
            if (self->dragging_scrollbar) {
                self->dragging_scrollbar = false;
                ReleaseCapture();
                self->presentLayered();
                return 0;
            }
            if (self->selecting_input_) {
                self->selecting_input_ = false;
                ReleaseCapture();
                self->presentLayered();
                return 0;
            }
            if (self->selecting_chat_) {
                self->selecting_chat_ = false;
                ReleaseCapture();
                if (!self->hasChatSelection()) {
                    int linkIdx = self->hitTestChatLink(pt);
                    if (linkIdx >= 0 && linkIdx < static_cast<int>(self->md_layout.link_hits.size())) {
                        std::wstring url = self->md_layout.link_hits[static_cast<size_t>(linkIdx)].url;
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
                if (self->hitTestRow(pt) == self->drag_item_idx) {
                    self->executeSelected();
                }
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            POINT pt{ static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
            if (self->model_menu_open_) {
                self->closeModelSwitcherMenu();
                return 0;
            }
            int idx = self->hitTestRow(pt);
            if (idx >= 0 && idx < static_cast<int>(self->results.size())) {
                self->openThemedContextMenu(idx);
            }
            return 0;
        }

        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE && self->is_visible &&
                !self->no_focus_cb_mode_ && !self->modal_dialog_open_) {
                self->hide(self->isChatMode());
            }
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
};
