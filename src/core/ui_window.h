#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <vector>
#include <memory>
#include <string>
#include <optional>
#include <algorithm>
#include <cmath>
#include "plugin_api.h"
#include "config.h"
#include "shell_utils.h"

class PaletteWindow {
public:
    static constexpr int CAT_H = 22;
    static constexpr int MAX_INPUT_LINES = 4;
    static constexpr int TIMER_ANIM = 1;
    static constexpr int TIMER_CARET = 2;

    HWND hwnd = nullptr;
    AppConfig* config = nullptr;
    std::vector<std::unique_ptr<IPlugin>>* plugins = nullptr;
    AppContext ctx;

    std::wstring input_text;
    std::optional<ChipInfo> active_chip;
    std::vector<SearchResult> results;
    int selected_idx = 0;
    std::wstring current_ghost;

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
        active_chip.reset();
        results.clear();
        selected_idx = 0;
        current_ghost.clear();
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
        KillTimer(hwnd, TIMER_ANIM);
        KillTimer(hwnd, TIMER_CARET);
        ShowWindow(hwnd, SW_HIDE);
    }

    void updateQuery() {
        results.clear();
        current_ghost.clear();

        if (!input_text.empty() || active_chip.has_value()) {
            for (auto& p : *plugins) {
                p->query(input_text, active_chip, results);
            }

            results.erase(std::remove_if(results.begin(), results.end(), [&](const SearchResult& r) {
                return !r.id.empty() && config->hidden_ids.count(r.id) > 0;
            }), results.end());

            // Automatic web search fallback when no results match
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

            // Apply Frecency (frequency + recency per query prefix)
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

        // Dynamically calculate multiline header height
        current_header_h = computeHeaderHeight();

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
        target_height = (float)h;
        if (!config->animations) {
            current_height = target_height;
            resizeToCurrentHeight();
        }
        InvalidateRect(hwnd, nullptr, FALSE);
    }

private:
    static float measureTextW(Gdiplus::Graphics& g, const Gdiplus::Font& font,
                              const Gdiplus::StringFormat& fmt, const std::wstring& s) {
        if (s.empty()) return 0.0f;
        Gdiplus::RectF box;
        g.MeasureString(s.c_str(), -1, &font, Gdiplus::PointF(0, 0), &fmt, &box);
        return box.Width;
    }

    // Wraps input_text cleanly across words, slashes, or long unbroken tokens
    static std::vector<std::wstring> wrapInputLines(
        Gdiplus::Graphics& g, const Gdiplus::Font& font,
        const Gdiplus::StringFormat& fmt, const std::wstring& text, float maxW) {

        std::vector<std::wstring> lines;
        if (text.empty()) {
            lines.push_back(L"");
            return lines;
        }

        std::wstring cur;
        for (size_t i = 0; i < text.size(); ++i) {
            wchar_t c = text[i];
            if (c == L'\r') continue;
            if (c == L'\n') {
                lines.push_back(cur);
                cur.clear();
                continue;
            }
            cur.push_back(c);
            if (cur.size() > 1 && measureTextW(g, font, fmt, cur) > maxW) {
                size_t brk = cur.find_last_of(L" \\/", cur.size() - 2);
                if (brk != std::wstring::npos && brk > 0) {
                    lines.push_back(cur.substr(0, brk + 1));
                    cur = cur.substr(brk + 1);
                } else {
                    cur.pop_back();
                    lines.push_back(cur);
                    cur.assign(1, c);
                }
            }
        }
        lines.push_back(cur);

        // Keep the latest MAX_INPUT_LINES lines visible if text exceeds cap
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
            fmt.SetFormatFlags(Gdiplus::StringFormatFlagsMeasureTrailingSpaces);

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
        if (selected_idx >= 0 && selected_idx < (int)results.size()) {
            auto fn = results[selected_idx].on_execute;
            if (!active_chip.has_value() && !results[selected_idx].id.empty()) {
                config->recordUsage(input_text, results[selected_idx].id);
                config->save();
            }
            hide();
            if (fn) fn();
        }
    }

    void openSettingsDirectly() {
        input_text = L"settings";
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

            // Clear outside corners with transparent color key
            Gdiplus::SolidBrush keyBrush(Gdiplus::Color(255, 1, 0, 1));
            g.FillRectangle(&keyBrush, 0, 0, w, h);

            // Rounded background fill + outer border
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

            Gdiplus::SolidBrush whiteBrush(Gdiplus::Color(255, 245, 245, 250));
            Gdiplus::SolidBrush mutedBrush(Gdiplus::Color(255, 145, 148, 160));
            Gdiplus::SolidBrush ghostBrush(Gdiplus::Color(150, 145, 148, 160));

            // Anchor icon, chip, and gear to the first line height
            int baseHdrH = config->header_height;
            int hdrH = current_header_h;
            float midY = baseHdrH / 2.0f;

            // Search icon
            Gdiplus::Pen iconPen(Gdiplus::Color(220, acR, acG, acB), 2.0f);
            g.DrawEllipse(&iconPen, 20.0f, midY - 9.0f, 14.0f, 14.0f);
            g.DrawLine(&iconPen, 32.0f, midY + 3.0f, 38.0f, midY + 9.0f);

            float cursorX = 50.0f;
            float textY = midY - (fInput * 0.68f);

            // Active search-trigger chip pill
            if (active_chip.has_value()) {
                Gdiplus::RectF box;
                g.MeasureString(active_chip->label.c_str(), -1, &chipFont, Gdiplus::PointF(0, 0), &box);
                float chipW = box.Width + 20.0f;
                float chipH = 28.0f;
                float chipY = (baseHdrH - chipH) / 2.0f;

                Gdiplus::GraphicsPath chipPath;
                addRoundedRect(chipPath, cursorX, chipY, chipW, chipH, 8.0f);
                Gdiplus::SolidBrush chipBg(Gdiplus::Color(
                    230,
                    GetRValue(active_chip->color),
                    GetGValue(active_chip->color),
                    GetBValue(active_chip->color)
                ));
                g.FillPath(&chipBg, &chipPath);
                g.DrawString(active_chip->label.c_str(), -1, &chipFont,
                    Gdiplus::PointF(cursorX + 10.0f, chipY + 5.0f), &whiteBrush);

                cursorX += chipW + 10.0f;
            }

            // Input text (with automatic multiline wrapping) or placeholder
            if (input_text.empty() && !active_chip.has_value()) {
                g.DrawString(L"Search", -1,
                    &inputFont, Gdiplus::PointF(cursorX, textY), &mutedBrush);
            } else {
                Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
                fmt.SetFormatFlags(Gdiplus::StringFormatFlagsMeasureTrailingSpaces);

                float availW = std::max(120.0f, (float)w - cursorX - 54.0f);
                float lineH = fInput * 1.4f;
                auto lines = wrapInputLines(g, inputFont, fmt, input_text, availW);

                float curY = textY;
                for (size_t i = 0; i < lines.size(); ++i) {
                    if (!lines[i].empty()) {
                        g.DrawString(lines[i].c_str(), -1, &inputFont,
                            Gdiplus::PointF(cursorX, curY), &fmt, &whiteBrush);
                    }
                    if (i + 1 < lines.size()) curY += lineH;
                }

                float lastLineW = measureTextW(g, inputFont, fmt, lines.back());

                // Inline ghost text (shown when it fits on the current line)
                if (!current_ghost.empty() && lines.size() == 1) {
                    float ghostW = measureTextW(g, inputFont, fmt, current_ghost);
                    if (lastLineW + ghostW <= availW) {
                        g.DrawString(current_ghost.c_str(), -1, &inputFont,
                            Gdiplus::PointF(cursorX + lastLineW, curY), &fmt, &ghostBrush);
                    }
                }

                // Blinking caret at the end of the active line
                if (caret_visible) {
                    Gdiplus::Pen caretPen(Gdiplus::Color(255, acR, acG, acB), 1.8f);
                    float caretTop = curY + 1.0f;
                    float caretBot = curY + fInput * 1.25f;
                    g.DrawLine(&caretPen, cursorX + lastLineW + 1.0f, caretTop, cursorX + lastLineW + 1.0f, caretBot);
                }
            }

            // Settings gear button
            gear_rect = { w - 44, (int)(midY - 15), w - 14, (int)(midY + 15) };
            g.DrawString(L"\u2699", -1, &inputFont, Gdiplus::PointF((float)gear_rect.left + 5, textY), &mutedBrush);

            // Categorized results
            row_rects.clear();
            if (!results.empty()) {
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

                    // Badge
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

                    // Title & optional subtitle (vertically centered when subtitle is empty)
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

        case WM_KEYDOWN:
            self->caret_visible = true;
            if (wp == VK_ESCAPE) { self->hide(); return 0; }
            if (wp == VK_RETURN) { self->executeSelected(); return 0; }
            if (wp == VK_DOWN) {
                if (!self->results.empty()) {
                    self->selected_idx = (self->selected_idx + 1) % (int)self->results.size();
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            if (wp == VK_UP) {
                if (!self->results.empty()) {
                    self->selected_idx = (self->selected_idx - 1 + (int)self->results.size()) % (int)self->results.size();
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            if (wp == VK_RIGHT && !self->current_ghost.empty()) {
                self->input_text += self->current_ghost;
                self->updateQuery();
                return 0;
            }
            if (wp == VK_TAB) {
                if (!self->current_ghost.empty()) {
                    self->input_text += self->current_ghost;
                    self->updateQuery();
                } else if (!self->results.empty()) {
                    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                    int n = (int)self->results.size();
                    self->selected_idx = shift ? (self->selected_idx - 1 + n) % n : (self->selected_idx + 1) % n;
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            if (wp == 'V' && (GetKeyState(VK_CONTROL) & 0x8000)) {
                if (OpenClipboard(h)) {
                    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
                    if (hData) {
                        wchar_t* psz = static_cast<wchar_t*>(GlobalLock(hData));
                        if (psz) { self->input_text += psz; GlobalUnlock(hData); }
                    }
                    CloseClipboard();
                    self->updateQuery();
                }
                return 0;
            }
            return 0;

        case WM_CHAR:
            self->caret_visible = true;
            if (wp == VK_BACK) {
                if (!self->input_text.empty()) {
                    if (GetKeyState(VK_CONTROL) & 0x8000) self->input_text.clear();
                    else self->input_text.pop_back();
                    self->updateQuery();
                } else if (self->active_chip.has_value()) {
                    self->active_chip.reset();
                    self->updateQuery();
                }
                return 0;
            }
            if (wp == VK_SPACE && !self->active_chip.has_value() && !self->input_text.empty()
                && self->input_text.find(L' ') == std::wstring::npos) {
                std::wstring trig = toLower(self->input_text);
                for (auto& p : *self->plugins) {
                    if (auto chip = p->matchChip(trig)) {
                        self->active_chip = chip;
                        self->input_text.clear();
                        self->updateQuery();
                        return 0;
                    }
                }
            }
            if (wp >= 32) {
                self->input_text.push_back((wchar_t)wp);
                self->updateQuery();
            }
            return 0;

        case WM_LBUTTONDOWN: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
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
                self->selected_idx = idx;
                InvalidateRect(h, nullptr, FALSE);
                ClientToScreen(h, &pt);
                if (ShellUtils::showContextMenu(h, self->results[idx].shell_path, pt)) {
                    if (!self->results[idx].id.empty()) {
                        self->config->hidden_ids.insert(self->results[idx].id);
                        self->config->save();
                        self->updateQuery();
                    }
                }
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
