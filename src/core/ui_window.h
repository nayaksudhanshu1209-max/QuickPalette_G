#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <vector>
#include <memory>
#include <string>
#include <optional>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <mutex>
#include "plugin_api.h"
#include "config.h"
#include "shell_utils.h"

class PaletteWindow {
public:
    static constexpr int CAT_H = 22;
    static constexpr int MAX_INPUT_LINES = 4;
    static constexpr int MENU_ITEM_H = 32;
    static constexpr int MENU_W = 220;
    static constexpr int TIMER_ANIM = 1;
    static constexpr int TIMER_CARET = 2;
    static constexpr UINT WM_ANSWER_READY = WM_APP + 10;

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

    struct MenuAction {
        std::wstring label;
        std::function<void()> fn;
    };
    bool menu_open = false;
    int menu_idx = 0;
    std::vector<MenuAction> menu_items;
    RECT menu_box{};

    // Inline Quick Answer / Chat Card state
    bool answer_open = false;
    std::wstring answer_title;
    std::wstring answer_body;
    std::mutex answer_mtx;
    float answer_scroll = 0.0f;
    float answer_max_scroll = 0.0f;
    float answer_content_h = 0.0f;
    bool answer_auto_scroll = true;

    int current_header_h = 58;
    float current_height = 58.0f;
    float target_height = 58.0f;
    float current_alpha = 0.0f;
    bool caret_visible = true;
    bool is_visible = false;
    bool dragging_candidate = false;
    POINT drag_start_pt{};
    int drag_item_idx = -1;

    struct RowRect {
        int result_idx;
        RECT rc;
    };
    std::vector<RowRect> row_rects;
    RECT gear_rect{};

    bool create(HINSTANCE hInst, AppConfig* cfg, std::vector<std::unique_ptr<IPlugin>>* plugList) {
        config = cfg;
        plugins = plugList;
        current_header_h = config->header_height;
        current_height = (float)config->header_height;
        target_height = (float)config->header_height;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"QuickPaletteWindowClass";
        RegisterClassExW(&wc);

        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int x = (sx - config->win_width) / 2;
        int y = (sy * config->y_offset_percent) / 100;

        hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
            wc.lpszClassName, L"QuickPalette",
            WS_POPUP,
            x, y, config->win_width, config->header_height,
            nullptr, nullptr, hInst, this
        );
        if (!hwnd) return false;

        applyAppearance();

        ctx.config = config;
        ctx.main_hwnd = hwnd;
        ctx.hide_palette = [this]() { hide(); };
        ctx.reload_config = [this]() {
            config->load();
            ShellUtils::setRunAtStartup(config->run_at_startup);
            applyAppearance();
            for (auto& p : *plugins) p->onConfigReload(ctx);
            updateQuery();
        };
        ctx.refresh_results = [this]() { updateQuery(); };
        ctx.show_answer_card = [this](const std::wstring& title, const std::wstring& body) {
            {
                std::lock_guard<std::mutex> lock(answer_mtx);
                answer_title = title;
                answer_body = body;
                answer_open = true;
                answer_auto_scroll = true;
            }
            PostMessageW(hwnd, WM_ANSWER_READY, 0, 0);
        };

        for (auto& p : *plugins) p->init(ctx);
        return true;
    }

    void applyAppearance() {
        ShellUtils::enableGlassEffect(hwnd, config->glass_blur, config->corner_radius);
        SetLayeredWindowAttributes(hwnd, RGB(1, 0, 1), (BYTE)config->opacity, LWA_COLORKEY | LWA_ALPHA);
        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int x = (sx - config->win_width) / 2;
        int y = (sy * config->y_offset_percent) / 100;
        SetWindowPos(hwnd, HWND_TOPMOST, x, y, config->win_width, (int)current_height, SWP_NOACTIVATE);
        ShellUtils::applyRoundedRegion(hwnd, config->win_width, (int)current_height, config->corner_radius);
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void toggle() {
        if (is_visible) hide();
        else show();
    }

    void show() {
        input_text.clear();
        caret_pos = 0;
        sel_anchor = 0;
        active_chip.reset();
        results.clear();
        selected_idx = 0;
        current_ghost.clear();
        menu_open = false;
        rename_mode = false;
        rename_target_path.clear();
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            answer_max_scroll = 0.0f;
            answer_auto_scroll = true;
        }

        current_header_h = config->header_height;
        current_height = (float)config->header_height;
        target_height = (float)config->header_height;
        current_alpha = config->animations ? 0.0f : (float)config->opacity;

        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int x = (sx - config->win_width) / 2;
        int y = (sy * config->y_offset_percent) / 100;

        SetLayeredWindowAttributes(hwnd, RGB(1, 0, 1), (BYTE)current_alpha, LWA_COLORKEY | LWA_ALPHA);
        SetWindowPos(hwnd, HWND_TOPMOST, x, y, config->win_width, config->header_height,
            SWP_NOACTIVATE | SWP_HIDEWINDOW);
        ShellUtils::applyRoundedRegion(hwnd, config->win_width, config->header_height, config->corner_radius);

        is_visible = true;
        caret_visible = true;
        ShowWindow(hwnd, SW_SHOW);
        UpdateWindow(hwnd);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);

        SetTimer(hwnd, TIMER_ANIM, 16, nullptr);
        SetTimer(hwnd, TIMER_CARET, 530, nullptr);
    }

    void hide() {
        is_visible = false;
        menu_open = false;
        rename_mode = false;
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            answer_max_scroll = 0.0f;
        }
        if (plugins) {
            for (auto& p : *plugins) p->onPaletteHide();
        }
        KillTimer(hwnd, TIMER_ANIM);
        KillTimer(hwnd, TIMER_CARET);
        ShowWindow(hwnd, SW_HIDE);
    }

    void updateQuery() {
        bool keepChatActive = (active_chip.has_value() && active_chip->trigger == L"?");
        if (!keepChatActive) {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            answer_max_scroll = 0.0f;
        }

        if (rename_mode) {
            current_header_h = computeHeaderHeight();
            target_height = (float)current_header_h;
            if (!config->animations) { current_height = target_height; resizeToCurrentHeight(); }
            InvalidateRect(hwnd, nullptr, FALSE);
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

                    SearchResult r;
                    r.id = L"fallback:web";
                    r.title = L"Search " + label + L" for \"" + trimmed + L"\"";
                    r.subtitle = L"";
                    r.category = L"Web";
                    r.badge = L"WEB";
                    r.score = 1;
                    r.accent = accent;
                    r.on_execute = [tmpl, trimmed]() {
                        std::wstring url = tmpl;
                        std::wstring encoded = ShellUtils::urlEncode(trimmed);
                        size_t pos = url.find(L"{q}");
                        if (pos != std::wstring::npos) url.replace(pos, 3, encoded);
                        else url += encoded;
                        if (url.find(L"://") == std::wstring::npos) url = L"https://" + url;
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

            if ((int)results.size() > config->max_results)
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

        selected_idx = results.empty() ? 0 : std::clamp(selected_idx, 0, (int)results.size() - 1);
        recalcTargetHeight();
        InvalidateRect(hwnd, nullptr, FALSE);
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

    static void configureInputFormat(Gdiplus::StringFormat& fmt) {
        // Preserve GenericTypographic flags (NoFitBlackBox / LineLimit) so GDI+ never adds 1/6-em padding
        fmt.SetFormatFlags(
            fmt.GetFormatFlags()
            | Gdiplus::StringFormatFlagsMeasureTrailingSpaces
            | Gdiplus::StringFormatFlagsNoWrap
        );
    }

    static std::wstring extractLatestReply(const std::wstring& transcript) {
        const std::wstring marker = L"Gemini: ";
        size_t pos = transcript.rfind(marker);
        if (pos == std::wstring::npos) return transcript;
        return transcript.substr(pos + marker.size());
    }

    // ==================== THEMED CONTEXT MENU ====================
    void openThemedContextMenu(int idx) {
        if (idx < 0 || idx >= (int)results.size()) return;
        selected_idx = idx;
        menu_items.clear();
        menu_idx = 0;

        const SearchResult item = results[idx];
        bool isFile = (item.category == L"Files");
        bool isApp  = (item.category == L"Apps");
        bool isWeb  = (item.category == L"Web");
        bool isCalc = (item.category == L"Calculator");
        bool realFile = ShellUtils::isRealFilePath(item.shell_path);
        bool isDir    = ShellUtils::isDirectoryPath(item.shell_path);

        // 1. Primary action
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

        // 2. Category-specific actions (verified real paths only -> no "Windows cannot find" errors)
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

        // 3. Universal Hide action
        if (!item.id.empty() && item.id != L"calc:result" && item.id != L"fallback:web" && item.id != L"qa:ask") {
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
        InvalidateRect(hwnd, nullptr, FALSE);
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

    void recalcTargetHeight() {
        current_header_h = computeHeaderHeight();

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
            HDC hdc = GetDC(hwnd);
            int cardH = 90;
            float contentH = 40.0f;
            if (hdc) {
                Gdiplus::Graphics g(hdc);
                g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
                float fTitle = std::max(11.0f, (float)config->font_size - 2.0f);
                Gdiplus::FontFamily fam(L"Segoe UI");
                Gdiplus::Font bodyF(&fam, fTitle, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                Gdiplus::RectF layout(0, 0, (float)config->win_width - 60.0f, 10000.0f);
                Gdiplus::RectF measured;
                g.MeasureString(bodyCopy.c_str(), -1, &bodyF, layout, &measured);
                contentH = std::ceil(measured.Height) + 8.0f;
                cardH = std::clamp((int)contentH + 52, 92, 380);
                ReleaseDC(hwnd, hdc);
            }

            float visibleTextH = std::max(20.0f, (float)cardH - 42.0f);
            answer_content_h = contentH;
            answer_max_scroll = std::max(0.0f, contentH - visibleTextH);
            if (autoScroll) {
                answer_scroll = answer_max_scroll;
                std::lock_guard<std::mutex> lock(answer_mtx);
                answer_auto_scroll = false;
            } else {
                answer_scroll = std::clamp(answer_scroll, 0.0f, answer_max_scroll);
            }

            target_height = (float)(current_header_h + cardH + 14);
            if (!config->animations) {
                current_height = target_height;
                resizeToCurrentHeight();
            }
            return;
        }

        int h = current_header_h;
        if (!results.empty()) {
            h += 8;
            std::wstring lastCat;
            for (const auto& r : results) {
                if (r.category != lastCat) {
                    h += CAT_H;
                    lastCat = r.category;
                }
                h += config->row_height;
            }
            h += 8;
        }
        if (menu_open && !menu_items.empty()) {
            int menuH = (int)menu_items.size() * MENU_ITEM_H + 12;
            int minH = current_header_h + menuH + 16;
            if (h < minH) h = minH;
        }
        target_height = (float)h;
        if (!config->animations) {
            current_height = target_height;
            resizeToCurrentHeight();
        }
    }

    // Exact pixel advance width via MeasureCharacterRanges sentinel (fixes caret drifting right)
    static float measureTextW(Gdiplus::Graphics& g, const Gdiplus::Font& font,
                              const Gdiplus::StringFormat& fmt, const std::wstring& s) {
        if (s.empty()) return 0.0f;

        std::wstring probe = s + L"|";
        Gdiplus::StringFormat localFmt(&fmt);
        Gdiplus::CharacterRange range(static_cast<INT>(s.size()), 1);
        localFmt.SetMeasurableCharacterRanges(1, &range);

        Gdiplus::Region reg;
        Gdiplus::RectF layout(0.0f, 0.0f, 100000.0f, 1000.0f);
        if (g.MeasureCharacterRanges(probe.c_str(), static_cast<INT>(probe.size()), &font, layout, &localFmt, 1, ®) == Gdiplus::Ok) {
            Gdiplus::RectF bounds;
            if (reg.GetBounds(&bounds, &g) == Gdiplus::Ok && bounds.Width > 0.0f) {
                return bounds.X;
            }
        }

        Gdiplus::RectF box;
        g.MeasureString(s.c_str(), -1, &font, Gdiplus::PointF(0, 0), &fmt, &box);
        return box.Width;
    }

    struct WrappedLine {
        std::wstring text;
        size_t start_idx;
    };

    static std::vector<WrappedLine> wrapInputLines(
        Gdiplus::Graphics& g, const Gdiplus::Font& font,
        const Gdiplus::StringFormat& fmt, const std::wstring& text, float maxW) {

        std::vector<WrappedLine> lines;
        if (text.empty()) {
            lines.push_back({ L"", 0 });
            return lines;
        }

        std::wstring cur;
        size_t lineStart = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            wchar_t c = text[i];
            if (c == L'\r') continue;
            if (c == L'\n') {
                lines.push_back({ cur, lineStart });
                cur.clear();
                lineStart = i + 1;
                continue;
            }
            cur.push_back(c);
            if (cur.size() > 1 && measureTextW(g, font, fmt, cur) > maxW) {
                size_t brk = cur.find_last_of(L" \\/", cur.size() - 2);
                if (brk != std::wstring::npos && brk > 0) {
                    lines.push_back({ cur.substr(0, brk + 1), lineStart });
                    lineStart += (brk + 1);
                    cur = cur.substr(brk + 1);
                } else {
                    cur.pop_back();
                    lines.push_back({ cur, lineStart });
                    lineStart = i;
                    cur.assign(1, c);
                }
            }
        }
        lines.push_back({ cur, lineStart });

        if ((int)lines.size() > MAX_INPUT_LINES) {
            lines.erase(lines.begin(), lines.end() - MAX_INPUT_LINES);
        }
        return lines;
    }

    int computeHeaderHeight() {
        if (input_text.empty()) return config->header_height;
        HDC hdc = GetDC(hwnd);
        if (!hdc) return config->header_height;

        int computedH = config->header_height;
        {
            Gdiplus::Graphics g(hdc);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            float fInput = (float)config->font_size;
            Gdiplus::FontFamily fontFam(L"Segoe UI");
            Gdiplus::Font inputFont(&fontFam, fInput, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font chipFont(&fontFam, std::max(11.0f, fInput - 3.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

            float cursorX = 50.0f;
            if (active_chip.has_value()) {
                Gdiplus::RectF box;
                g.MeasureString(active_chip->label.c_str(), -1, &chipFont, Gdiplus::PointF(0, 0), &box);
                cursorX += (box.Width + 20.0f) + 10.0f;
            }

            float availW = std::max(120.0f, (float)config->win_width - cursorX - 54.0f);
            Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
            configureInputFormat(fmt);

            auto lines = wrapInputLines(g, inputFont, fmt, input_text, availW);
            if (lines.size() > 1) {
                float lineH = fInput * 1.4f;
                computedH = config->header_height + (int)std::ceil((lines.size() - 1) * lineH);
            }
        }
        ReleaseDC(hwnd, hdc);
        return computedH;
    }

    void resizeToCurrentHeight() {
        RECT rc;
        GetWindowRect(hwnd, &rc);
        SetWindowPos(hwnd, HWND_TOPMOST, rc.left, rc.top, config->win_width, (int)current_height, SWP_NOACTIVATE);
        ShellUtils::applyRoundedRegion(hwnd, config->win_width, (int)current_height, config->corner_radius);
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

        // Continuous Chat Mode (? chip): Enter sends the current prompt and clears input for the next message
        if (active_chip.has_value() && active_chip->trigger == L"?") {
            std::wstring trimmed = AppConfig::trim(input_text);
            if (!trimmed.empty() && !results.empty() && results[0].on_execute) {
                auto fn = results[0].on_execute;
                input_text.clear();
                caret_pos = 0;
                sel_anchor = 0;
                fn();
                updateQuery();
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

    void openSettingsDirectly() {
        rename_mode = false;
        menu_open = false;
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
                selected_idx = (int)i;
                executeSelected();
                return;
            }
        }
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

    void paint(HDC hdc) {
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (w <= 0 || h <= 0) return;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
        HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, memBmp);

        {
            Gdiplus::Graphics g(memDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            BYTE bgR = GetRValue(config->bg_color);
            BYTE bgG = GetGValue(config->bg_color);
            BYTE bgB = GetBValue(config->bg_color);
            BYTE acR = GetRValue(config->accent_color);
            BYTE acG = GetGValue(config->accent_color);
            BYTE acB = GetBValue(config->accent_color);

            Gdiplus::SolidBrush keyBrush(Gdiplus::Color(255, 1, 0, 1));
            g.FillRectangle(&keyBrush, 0, 0, w, h);

            Gdiplus::GraphicsPath borderPath;
            addRoundedRect(borderPath, 0.5f, 0.5f, (float)w - 1.5f, (float)h - 1.5f, (float)config->corner_radius);
            Gdiplus::SolidBrush bgBrush(Gdiplus::Color(240, bgR, bgG, bgB));
            g.FillPath(&bgBrush, &borderPath);

            Gdiplus::Pen borderPen(Gdiplus::Color(85, 255, 255, 255), 1.2f);
            g.DrawPath(&borderPen, &borderPath);

            float fInput = (float)config->font_size;
            float fTitle = std::max(11.0f, fInput - 2.0f);
            float fSub = std::max(10.0f, fInput - 4.5f);

            Gdiplus::FontFamily fontFam(L"Segoe UI");
            Gdiplus::Font inputFont(&fontFam, fInput, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font chipFont(&fontFam, std::max(11.0f, fInput - 3.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font titleFont(&fontFam, fTitle, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font subFont(&fontFam, fSub, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font catFont(&fontFam, 10.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font badgeFont(&fontFam, 10, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font menuFont(&fontFam, 13.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

            Gdiplus::SolidBrush whiteBrush(Gdiplus::Color(255, 245, 245, 250));
            Gdiplus::SolidBrush mutedBrush(Gdiplus::Color(255, 145, 148, 160));
            Gdiplus::SolidBrush ghostBrush(Gdiplus::Color(150, 145, 148, 160));

            int baseHdrH = config->header_height;
            int hdrH = current_header_h;
            float midY = baseHdrH / 2.0f;

            Gdiplus::Pen iconPen(Gdiplus::Color(220, acR, acG, acB), 2.0f);
            g.DrawEllipse(&iconPen, 20.0f, midY - 9.0f, 14.0f, 14.0f);
            g.DrawLine(&iconPen, 32.0f, midY + 3.0f, 38.0f, midY + 9.0f);

            float cursorX = 50.0f;
            float textY = midY - (fInput * 0.68f);

            if (active_chip.has_value()) {
                Gdiplus::RectF box;
                g.MeasureString(active_chip->label.c_str(), -1, &chipFont, Gdiplus::PointF(0, 0), &box);
                float chipW = box.Width + 20.0f;
                float chipH = 28.0f;
                float chipY = (baseHdrH - chipH) / 2.0f;

                Gdiplus::GraphicsPath chipPath;
                addRoundedRect(chipPath, cursorX, chipY, chipW, chipH, 8.0f);
                Gdiplus::SolidBrush chipBg(Gdiplus::Color(
                    230, GetRValue(active_chip->color), GetGValue(active_chip->color), GetBValue(active_chip->color)));
                g.FillPath(&chipBg, &chipPath);
                g.DrawString(active_chip->label.c_str(), -1, &chipFont,
                    Gdiplus::PointF(cursorX + 10.0f, chipY + 5.0f), &whiteBrush);

                cursorX += chipW + 10.0f;
            }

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

            Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
            configureInputFormat(fmt);

            if (input_text.empty() && !active_chip.has_value()) {
                g.DrawString(L"Search", -1, &inputFont, Gdiplus::RectF(cursorX, textY, 300.0f, fInput * 1.5f), &fmt, &mutedBrush);
            } else {
                float availW = std::max(120.0f, (float)w - cursorX - 54.0f);
                float lineH = fInput * 1.4f;
                auto lines = wrapInputLines(g, inputFont, fmt, input_text, availW);

                size_t sA = selStart(), sB = selEnd();
                float caretDrawX = cursorX;
                float caretDrawY = textY;

                float curY = textY;
                for (size_t i = 0; i < lines.size(); ++i) {
                    const auto& ln = lines[i];
                    size_t lnStart = ln.start_idx;
                    size_t lnEnd = ln.start_idx + ln.text.size();

                    if (sA != sB && sB > lnStart && sA < lnEnd) {
                        size_t hs = std::max(sA, lnStart) - lnStart;
                        size_t he = std::min(sB, lnEnd) - lnStart;
                        float x1 = cursorX + measureTextW(g, inputFont, fmt, ln.text.substr(0, hs));
                        float x2 = cursorX + measureTextW(g, inputFont, fmt, ln.text.substr(0, he));
                        Gdiplus::SolidBrush selFill(Gdiplus::Color(115, acR, acG, acB));
                        g.FillRectangle(&selFill, x1, curY, std::max(2.0f, x2 - x1), fInput * 1.32f);
                    }

                    if (!ln.text.empty()) {
                        g.DrawString(ln.text.c_str(), -1, &inputFont,
                            Gdiplus::RectF(cursorX, curY, 10000.0f, lineH + 8.0f), &fmt, &whiteBrush);
                    }

                    if (caret_pos >= lnStart && caret_pos <= lnEnd) {
                        caretDrawX = cursorX + measureTextW(g, inputFont, fmt, ln.text.substr(0, caret_pos - lnStart));
                        caretDrawY = curY;
                    }

                    if (i + 1 < lines.size()) curY += lineH;
                }

                // Follow-up placeholder when chat is open and search box is empty
                if (input_text.empty() && isAns && active_chip.has_value() && active_chip->trigger == L"?") {
                    g.DrawString(L"Ask a follow-up...", -1, &inputFont,
                        Gdiplus::RectF(cursorX + 4.0f, textY, availW, lineH + 8.0f), &fmt, &mutedBrush);
                } else if (!current_ghost.empty() && !isAns && lines.size() == 1 && caret_pos == input_text.size() && !hasSelection()) {
                    float lastW = measureTextW(g, inputFont, fmt, lines[0].text);
                    float ghostW = measureTextW(g, inputFont, fmt, current_ghost);
                    if (lastW + ghostW <= availW) {
                        g.DrawString(current_ghost.c_str(), -1, &inputFont,
                            Gdiplus::RectF(cursorX + lastW, textY, availW - lastW + 10.0f, lineH + 8.0f), &fmt, &ghostBrush);
                    }
                }

                if (caret_visible && !menu_open) {
                    Gdiplus::Pen caretPen(Gdiplus::Color(255, acR, acG, acB), 1.8f);
                    g.DrawLine(&caretPen, caretDrawX, caretDrawY + 1.0f, caretDrawX, caretDrawY + fInput * 1.25f);
                }
            }

            gear_rect = { w - 44, (int)(midY - 15), w - 14, (int)(midY + 15) };
            g.DrawString(L"\u2699", -1, &inputFont, Gdiplus::PointF((float)gear_rect.left + 5, textY), &mutedBrush);

            row_rects.clear();

            if (isAns) {
                Gdiplus::Pen divPen(Gdiplus::Color(40, 255, 255, 255), 1.0f);
                g.DrawLine(&divPen, 12, hdrH, w - 12, hdrH);

                Gdiplus::RectF card(14.0f, (float)hdrH + 10.0f, (float)w - 28.0f, (float)std::max(40, h - hdrH - 20));
                Gdiplus::GraphicsPath cPath;
                addRoundedRect(cPath, card.X, card.Y, card.Width, card.Height, std::min(10.0f, (float)std::max(6, config->corner_radius)));
                Gdiplus::SolidBrush cBg(Gdiplus::Color(35, acR, acG, acB));
                g.FillPath(&cBg, &cPath);
                Gdiplus::Pen cBorder(Gdiplus::Color(90, acR, acG, acB), 1.0f);
                g.DrawPath(&cBorder, &cPath);

                Gdiplus::SolidBrush accBrush(Gdiplus::Color(255, acR, acG, acB));
                g.DrawString(tCopy.c_str(), -1, &catFont, Gdiplus::PointF(card.X + 12.0f, card.Y + 10.0f), &accBrush);

                Gdiplus::RectF clipRect(card.X + 12.0f, card.Y + 30.0f, card.Width - 30.0f, std::max(10.0f, card.Height - 40.0f));
                Gdiplus::GraphicsState st = g.Save();
                g.SetClip(clipRect);

                Gdiplus::RectF textRect(clipRect.X, clipRect.Y - answer_scroll, clipRect.Width, std::max(clipRect.Height, answer_content_h + 40.0f));
                g.DrawString(bCopy.c_str(), -1, &titleFont, textRect, nullptr, &whiteBrush);
                g.Restore(st);

                // Subtle scrollbar thumb when conversation overflows
                if (answer_max_scroll > 1.0f && answer_content_h > 1.0f) {
                    float trackX = card.X + card.Width - 9.0f;
                    float trackY = clipRect.Y;
                    float trackH = clipRect.Height;
                    float thumbH = std::max(24.0f, trackH * (trackH / answer_content_h));
                    float ratio = std::clamp(answer_scroll / answer_max_scroll, 0.0f, 1.0f);
                    float thumbY = trackY + ratio * (trackH - thumbH);

                    Gdiplus::SolidBrush thumbBr(Gdiplus::Color(120, acR, acG, acB));
                    Gdiplus::GraphicsPath thumbPath;
                    addRoundedRect(thumbPath, trackX, thumbY, 4.0f, thumbH, 2.0f);
                    g.FillPath(&thumbBr, &thumbPath);
                }
            } else if (!results.empty()) {
                Gdiplus::Pen divPen(Gdiplus::Color(40, 255, 255, 255), 1.0f);
                g.DrawLine(&divPen, 12, hdrH, w - 12, hdrH);

                float y = (float)hdrH + 6.0f;
                int rowH = config->row_height;
                float itemRadius = std::min(8.0f, (float)config->corner_radius);
                std::wstring lastCat;

                for (int i = 0; i < (int)results.size(); ++i) {
                    const auto& item = results[i];
                    if (item.category != lastCat) {
                        std::wstring catUpper = item.category;
                        for (auto& c : catUpper) c = (wchar_t)towupper(c);
                        g.DrawString(catUpper.c_str(), -1, &catFont, Gdiplus::PointF(18.0f, y + 3.0f), &mutedBrush);
                        y += CAT_H;
                        lastCat = item.category;
                    }

                    Gdiplus::RectF rowBox(10.0f, y, (float)w - 20.0f, (float)rowH - 4.0f);
                    row_rects.push_back({ i, { (LONG)rowBox.X, (LONG)rowBox.Y, (LONG)(rowBox.X + rowBox.Width), (LONG)(rowBox.Y + rowBox.Height) } });

                    bool sel = (i == selected_idx);
                    if (sel) {
                        Gdiplus::GraphicsPath selPath;
                        addRoundedRect(selPath, rowBox.X, rowBox.Y, rowBox.Width, rowBox.Height, itemRadius);
                        Gdiplus::SolidBrush selBg(Gdiplus::Color(55, acR, acG, acB));
                        g.FillPath(&selBg, &selPath);

                        Gdiplus::SolidBrush barBrush(Gdiplus::Color(255, acR, acG, acB));
                        g.FillRectangle(&barBrush, rowBox.X + 2.0f, rowBox.Y + 8.0f, 3.0f, rowBox.Height - 16.0f);
                    }

                    float badgeY = rowBox.Y + (rowBox.Height - 26.0f) / 2.0f;
                    Gdiplus::GraphicsPath badgePath;
                    addRoundedRect(badgePath, rowBox.X + 12.0f, badgeY, 34.0f, 26.0f, std::min(6.0f, itemRadius));
                    Gdiplus::SolidBrush badgeBg(Gdiplus::Color(
                        55, GetRValue(item.accent), GetGValue(item.accent), GetBValue(item.accent)));
                    g.FillPath(&badgeBg, &badgePath);
                    Gdiplus::SolidBrush badgeFg(Gdiplus::Color(
                        255, GetRValue(item.accent), GetGValue(item.accent), GetBValue(item.accent)));
                    g.DrawString(item.badge.c_str(), -1, &badgeFont,
                        Gdiplus::PointF(rowBox.X + 16.0f, badgeY + 6.0f), &badgeFg);

                    if (item.subtitle.empty()) {
                        float titleY = rowBox.Y + (rowBox.Height - fTitle * 1.35f) / 2.0f;
                        g.DrawString(item.title.c_str(), -1, &titleFont,
                            Gdiplus::PointF(rowBox.X + 56.0f, titleY), &whiteBrush);
                    } else {
                        float titleY = rowBox.Y + (rowBox.Height * 0.12f);
                        float subY = rowBox.Y + (rowBox.Height * 0.52f);
                        g.DrawString(item.title.c_str(), -1, &titleFont,
                            Gdiplus::PointF(rowBox.X + 56.0f, titleY), &whiteBrush);
                        g.DrawString(item.subtitle.c_str(), -1, &subFont,
                            Gdiplus::PointF(rowBox.X + 56.0f, subY), &mutedBrush);
                    }

                    y += rowH;
                }
            }

            // Integrated Themed Context Menu Overlay (anchored next to the selected suggestion)
            if (menu_open && !menu_items.empty()) {
                int mH = (int)menu_items.size() * MENU_ITEM_H + 12;
                int mX = w - MENU_W - 18;
                int mY = hdrH + 8;

                for (const auto& rr : row_rects) {
                    if (rr.result_idx == selected_idx) {
                        mY = rr.rc.top;
                        break;
                    }
                }
                if (mY + mH > h - 8) {
                    mY = std::max(hdrH + 8, h - mH - 8);
                }

                menu_box = { mX, mY, mX + MENU_W, mY + mH };

                Gdiplus::SolidBrush dimBr(Gdiplus::Color(70, 0, 0, 0));
                g.FillRectangle(&dimBr, 0, hdrH + 1, w, h - hdrH - 1);

                float mRad = std::min(10.0f, (float)std::max(6, config->corner_radius));
                Gdiplus::GraphicsPath mPath;
                addRoundedRect(mPath, (float)mX, (float)mY, (float)MENU_W, (float)mH, mRad);

                BYTE mR = (BYTE)std::min(255, (int)bgR + 12);
                BYTE mG = (BYTE)std::min(255, (int)bgG + 12);
                BYTE mB = (BYTE)std::min(255, (int)bgB + 14);
                Gdiplus::SolidBrush mBg(Gdiplus::Color(250, mR, mG, mB));
                g.FillPath(&mBg, &mPath);

                Gdiplus::Pen mBorder(Gdiplus::Color(110, acR, acG, acB), 1.2f);
                g.DrawPath(&mBorder, &mPath);

                for (int i = 0; i < (int)menu_items.size(); ++i) {
                    float iy = (float)(mY + 6 + i * MENU_ITEM_H);
                    if (i == menu_idx) {
                        Gdiplus::GraphicsPath hPath;
                        addRoundedRect(hPath, (float)(mX + 6), iy, (float)(MENU_W - 12), (float)(MENU_ITEM_H - 2), 6.0f);
                        Gdiplus::SolidBrush hBg(Gdiplus::Color(80, acR, acG, acB));
                        g.FillPath(&hBg, &hPath);
                    }
                    g.DrawString(menu_items[i].label.c_str(), -1, &menuFont,
                        Gdiplus::PointF((float)(mX + 16), iy + 6.0f), &whiteBrush);
                }
            }
        }

        BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
    }

    int hitTestRow(POINT pt) const {
        for (const auto& rr : row_rects) {
            if (PtInRect(&rr.rc, pt)) return rr.result_idx;
        }
        return -1;
    }

    int hitTestMenu(POINT pt) const {
        if (!menu_open || !PtInRect(&menu_box, pt)) return -1;
        int idx = (pt.y - (menu_box.top + 6)) / MENU_ITEM_H;
        if (idx >= 0 && idx < (int)menu_items.size()) return idx;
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
        case WM_ANSWER_READY:
            if (self->is_visible) {
                self->recalcTargetHeight();
                InvalidateRect(h, nullptr, FALSE);
            } else {
                std::lock_guard<std::mutex> lock(self->answer_mtx);
                self->answer_open = false;
            }
            return 0;

        case WM_MOUSEWHEEL: {
            bool ansOpen = false;
            {
                std::lock_guard<std::mutex> lock(self->answer_mtx);
                ansOpen = self->answer_open;
            }
            if (ansOpen && self->answer_max_scroll > 0.0f) {
                int delta = GET_WHEEL_DELTA_WPARAM(wp);
                self->answer_scroll = std::clamp(
                    self->answer_scroll - (delta > 0 ? 36.0f : -36.0f),
                    0.0f, self->answer_max_scroll
                );
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(h, &ps);
            self->paint(hdc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;

        case WM_TIMER:
            if (wp == TIMER_ANIM) {
                bool changed = false;
                if (std::abs(self->current_height - self->target_height) > 0.8f) {
                    self->current_height += (self->target_height - self->current_height) * 0.35f;
                    self->resizeToCurrentHeight();
                    changed = true;
                } else if (self->current_height != self->target_height) {
                    self->current_height = self->target_height;
                    self->resizeToCurrentHeight();
                    changed = true;
                }
                float targetAlpha = (float)self->config->opacity;
                if (self->current_alpha < targetAlpha) {
                    self->current_alpha = std::min(targetAlpha, self->current_alpha + 40.0f);
                    SetLayeredWindowAttributes(h, RGB(1, 0, 1), (BYTE)self->current_alpha, LWA_COLORKEY | LWA_ALPHA);
                    changed = true;
                }
                if (changed) InvalidateRect(h, nullptr, FALSE);
            } else if (wp == TIMER_CARET) {
                self->caret_visible = !self->caret_visible;
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;

        case WM_KEYDOWN: {
            self->caret_visible = true;
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

            bool ansOpen = false;
            {
                std::lock_guard<std::mutex> lock(self->answer_mtx);
                ansOpen = self->answer_open;
            }

            if (self->menu_open) {
                if (wp == VK_ESCAPE || wp == VK_LEFT) {
                    self->menu_open = false;
                    self->recalcTargetHeight();
                    InvalidateRect(h, nullptr, FALSE);
                    return 0;
                }
                if (wp == VK_DOWN) {
                    self->menu_idx = (self->menu_idx + 1) % (int)self->menu_items.size();
                    InvalidateRect(h, nullptr, FALSE);
                    return 0;
                }
                if (wp == VK_UP) {
                    self->menu_idx = (self->menu_idx - 1 + (int)self->menu_items.size()) % (int)self->menu_items.size();
                    InvalidateRect(h, nullptr, FALSE);
                    return 0;
                }
                if (wp == VK_RETURN || wp == VK_RIGHT) {
                    self->executeMenuAction();
                    return 0;
                }
                return 0;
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
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            if (ctrl && wp == 'C') {
                if (self->hasSelection()) {
                    size_t a = self->selStart(), b = self->selEnd();
                    ShellUtils::copyTextToClipboard(h, self->input_text.substr(a, b - a));
                } else if (ansOpen) {
                    std::wstring bodyCopy;
                    {
                        std::lock_guard<std::mutex> lock(self->answer_mtx);
                        bodyCopy = self->answer_body;
                        self->answer_title = L"Copied latest reply!  (Enter: send next, Esc: close)";
                    }
                    ShellUtils::copyTextToClipboard(h, extractLatestReply(bodyCopy));
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            if (ctrl && wp == 'X') {
                if (self->hasSelection()) {
                    size_t a = self->selStart(), b = self->selEnd();
                    ShellUtils::copyTextToClipboard(h, self->input_text.substr(a, b - a));
                    self->deleteSelection();
                    self->updateQuery();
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
                    self->updateQuery();
                }
                return 0;
            }

            if (wp == VK_LEFT) {
                if (!shift && self->hasSelection()) {
                    self->caret_pos = self->sel_anchor = self->selStart();
                } else if (self->caret_pos > 0) {
                    self->caret_pos--;
                    if (!shift) self->sel_anchor = self->caret_pos;
                }
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_RIGHT) {
                if (!shift && !self->hasSelection() && self->caret_pos == self->input_text.size()
                    && !self->rename_mode && !ansOpen && !self->results.empty()) {
                    self->openThemedContextMenu(self->selected_idx);
                    return 0;
                }
                if (!shift && self->hasSelection()) {
                    self->caret_pos = self->sel_anchor = self->selEnd();
                } else if (self->caret_pos < self->input_text.size()) {
                    self->caret_pos++;
                    if (!shift) self->sel_anchor = self->caret_pos;
                }
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_HOME) {
                self->caret_pos = 0;
                if (!shift) self->sel_anchor = 0;
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_END) {
                self->caret_pos = self->input_text.size();
                if (!shift) self->sel_anchor = self->caret_pos;
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_DELETE) {
                if (self->hasSelection()) {
                    self->deleteSelection();
                    self->updateQuery();
                } else if (self->caret_pos < self->input_text.size()) {
                    self->input_text.erase(self->caret_pos, 1);
                    self->updateQuery();
                }
                return 0;
            }

            // Scroll chat when Answer Card is open, otherwise navigate results
            if (wp == VK_DOWN || wp == VK_NEXT) {
                if (ansOpen) {
                    float step = (wp == VK_NEXT) ? 140.0f : 32.0f;
                    self->answer_scroll = std::clamp(self->answer_scroll + step, 0.0f, self->answer_max_scroll);
                    InvalidateRect(h, nullptr, FALSE);
                } else if (!self->results.empty()) {
                    self->selected_idx = (self->selected_idx + 1) % (int)self->results.size();
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            if (wp == VK_UP || wp == VK_PRIOR) {
                if (ansOpen) {
                    float step = (wp == VK_PRIOR) ? 140.0f : 32.0f;
                    self->answer_scroll = std::clamp(self->answer_scroll - step, 0.0f, self->answer_max_scroll);
                    InvalidateRect(h, nullptr, FALSE);
                } else if (!self->results.empty()) {
                    self->selected_idx = (self->selected_idx - 1 + (int)self->results.size()) % (int)self->results.size();
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            if (wp == VK_TAB) {
                if (!self->current_ghost.empty() && !ansOpen) {
                    self->caret_pos = self->sel_anchor = self->input_text.size();
                    self->insertTextAtCaret(self->current_ghost);
                    self->updateQuery();
                } else if (!self->results.empty() && !ansOpen) {
                    int n = (int)self->results.size();
                    self->selected_idx = shift ? (self->selected_idx - 1 + n) % n : (self->selected_idx + 1) % n;
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            return 0;
        }

        case WM_CHAR:
            if (self->menu_open) return 0;
            self->caret_visible = true;
            if (wp == VK_BACK) {
                if (self->hasSelection()) {
                    self->deleteSelection();
                    self->updateQuery();
                } else if (self->caret_pos > 0) {
                    if (GetKeyState(VK_CONTROL) & 0x8000) {
                        self->input_text.erase(0, self->caret_pos);
                        self->caret_pos = self->sel_anchor = 0;
                    } else {
                        self->input_text.erase(self->caret_pos - 1, 1);
                        self->caret_pos--;
                        self->sel_anchor = self->caret_pos;
                    }
                    self->updateQuery();
                } else if (self->active_chip.has_value() && !self->rename_mode) {
                    self->active_chip.reset();
                    {
                        std::lock_guard<std::mutex> lock(self->answer_mtx);
                        self->answer_open = false;
                        self->answer_scroll = 0.0f;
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
                    if (auto chip = p->matchChip(trig)) {
                        self->active_chip = chip;
                        self->input_text.clear();
                        self->caret_pos = self->sel_anchor = 0;
                        self->updateQuery();
                        return 0;
                    }
                }
            }
            if (wp >= 32) {
                self->insertTextAtCaret(std::wstring(1, (wchar_t)wp));
                self->updateQuery();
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
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            if (PtInRect(&self->gear_rect, pt)) { self->openSettingsDirectly(); return 0; }
            int idx = self->hitTestRow(pt);
            if (idx >= 0) {
                self->selected_idx = idx;
                self->dragging_candidate = true;
                self->drag_start_pt = pt;
                self->drag_item_idx = idx;
                SetCapture(h);
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            if (self->menu_open) {
                int mIdx = self->hitTestMenu(pt);
                if (mIdx >= 0 && mIdx != self->menu_idx) {
                    self->menu_idx = mIdx;
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            if (self->dragging_candidate && self->drag_item_idx >= 0 && self->drag_item_idx < (int)self->results.size()) {
                if (std::abs(pt.x - self->drag_start_pt.x) > 6 || std::abs(pt.y - self->drag_start_pt.y) > 6) {
                    self->dragging_candidate = false;
                    ReleaseCapture();
                    std::wstring path = self->results[self->drag_item_idx].shell_path;
                    if (!path.empty()) ShellUtils::startShellDrag(h, path);
                }
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (self->dragging_candidate) {
                self->dragging_candidate = false;
                ReleaseCapture();
                self->executeSelected();
            }
            return 0;

        case WM_RBUTTONUP: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            int idx = self->hitTestRow(pt);
            if (idx >= 0 && idx < (int)self->results.size()) {
                self->openThemedContextMenu(idx);
            }
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE && self->is_visible) self->hide();
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
};
