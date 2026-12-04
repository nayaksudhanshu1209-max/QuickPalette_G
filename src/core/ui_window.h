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
    static constexpr int WIN_WIDTH = 680;
    static constexpr int HEADER_H = 58;
    static constexpr int ROW_H = 48;
    static constexpr int CAT_H = 22;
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

    // Animation & interaction state
    float current_height = (float)HEADER_H;
    float target_height = (float)HEADER_H;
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

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"QuickPaletteWindowClass";
        RegisterClassExW(&wc);

        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int x = (sx - WIN_WIDTH) / 2;
        int y = sy / 5;

        hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
            wc.lpszClassName, L"QuickPalette",
            WS_POPUP,
            x, y, WIN_WIDTH, HEADER_H,
            nullptr, nullptr, hInst, this
        );
        if (!hwnd) return false;

        ShellUtils::enableGlassEffect(hwnd);
        SetLayeredWindowAttributes(hwnd, 0, 245, LWA_ALPHA);

        ctx.config = config;
        ctx.main_hwnd = hwnd;
        ctx.hide_palette = [this]() { hide(); };
        ctx.reload_config = [this]() {
            config->load();
            ShellUtils::setRunAtStartup(config->run_at_startup);
            for (auto& p : *plugins) p->onConfigReload(ctx);
            updateQuery();
        };
        ctx.refresh_results = [this]() { updateQuery(); };

        for (auto& p : *plugins) p->init(ctx);
        return true;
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
        current_height = (float)HEADER_H;
        target_height = (float)HEADER_H;
        current_alpha = config->animations ? 0.0f : 245.0f;

        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        SetWindowPos(hwnd, HWND_TOPMOST, (sx - WIN_WIDTH) / 2, sy / 5, WIN_WIDTH, HEADER_H, SWP_SHOWWINDOW);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        is_visible = true;
        caret_visible = true;

        SetTimer(hwnd, TIMER_ANIM, 16, nullptr);
        SetTimer(hwnd, TIMER_CARET, 530, nullptr);
        updateQuery();
        InvalidateRect(hwnd, nullptr, FALSE);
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

            // Filter hidden items
            results.erase(std::remove_if(results.begin(), results.end(), [&](const SearchResult& r) {
                return !r.id.empty() && config->hidden_ids.count(r.id) > 0;
            }), results.end());

            // Sort: local categories first (higher score), then online/web
            std::stable_sort(results.begin(), results.end(), [](const SearchResult& a, const SearchResult& b) {
                bool aWeb = (a.category == L"Web");
                bool bWeb = (b.category == L"Web");
                if (aWeb != bWeb) return !aWeb;
                return a.score > b.score;
            });

            if ((int)results.size() > config->max_results)
                results.resize(config->max_results);

            // Compute inline ghost-text completion from top result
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

        // Calculate target window height (header + categorized rows)
        int h = HEADER_H;
        if (!results.empty()) {
            h += 8;
            std::wstring lastCat;
            for (const auto& r : results) {
                if (r.category != lastCat) {
                    h += CAT_H;
                    lastCat = r.category;
                }
                h += ROW_H;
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
    void resizeToCurrentHeight() {
        RECT rc;
        GetWindowRect(hwnd, &rc);
        SetWindowPos(hwnd, HWND_TOPMOST, rc.left, rc.top, WIN_WIDTH, (int)current_height, SWP_NOACTIVATE);
    }

    void executeSelected() {
        if (selected_idx >= 0 && selected_idx < (int)results.size()) {
            auto fn = results[selected_idx].on_execute;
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

        // Flicker-free double buffer
        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
        HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, memBmp);

        {
            Gdiplus::Graphics g(memDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            // Glassy dark base
            Gdiplus::SolidBrush bgBrush(Gdiplus::Color(235, 22, 22, 28));
            g.FillRectangle(&bgBrush, 0, 0, w, h);

            // Subtle outer border
            Gdiplus::Pen borderPen(Gdiplus::Color(90, 255, 255, 255), 1.0f);
            g.DrawRectangle(&borderPen, 0, 0, w - 1, h - 1);

            Gdiplus::FontFamily fontFam(L"Segoe UI");
            Gdiplus::Font inputFont(&fontFam, 16, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font chipFont(&fontFam, 13, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font titleFont(&fontFam, 14, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font subFont(&fontFam, 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font catFont(&fontFam, 10.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font badgeFont(&fontFam, 10, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

            Gdiplus::SolidBrush whiteBrush(Gdiplus::Color(255, 245, 245, 250));
            Gdiplus::SolidBrush mutedBrush(Gdiplus::Color(255, 145, 148, 160));
            Gdiplus::SolidBrush ghostBrush(Gdiplus::Color(150, 145, 148, 160));

            // Search icon (magnifying glass)
            Gdiplus::Pen iconPen(Gdiplus::Color(220, 130, 180, 255), 2.0f);
            g.DrawEllipse(&iconPen, 20.0f, 20.0f, 14.0f, 14.0f);
            g.DrawLine(&iconPen, 32.0f, 32.0f, 38.0f, 38.0f);

            float cursorX = 50.0f;

            // Active search-trigger chip pill
            if (active_chip.has_value()) {
                Gdiplus::RectF box;
                g.MeasureString(active_chip->label.c_str(), -1, &chipFont, Gdiplus::PointF(0, 0), &box);
                float chipW = box.Width + 20.0f;
                float chipH = 28.0f;
                float chipY = (HEADER_H - chipH) / 2.0f;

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

            // Input text or placeholder
            if (input_text.empty() && !active_chip.has_value()) {
                g.DrawString(L"Search apps, files, settings, or type 'g ' / 'yt ' ...", -1,
                    &inputFont, Gdiplus::PointF(cursorX, 17.0f), &mutedBrush);
            } else {
                Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
                fmt.SetFormatFlags(Gdiplus::StringFormatFlagsMeasureTrailingSpaces);

                g.DrawString(input_text.c_str(), -1, &inputFont, Gdiplus::PointF(cursorX, 17.0f), &fmt, &whiteBrush);

                Gdiplus::RectF textBounds;
                float textW = 0.0f;
                if (!input_text.empty()) {
                    g.MeasureString(input_text.c_str(), -1, &inputFont, Gdiplus::PointF(0, 0), &fmt, &textBounds);
                    textW = textBounds.Width;
                }

                // Inline ghost text
                if (!current_ghost.empty()) {
                    g.DrawString(current_ghost.c_str(), -1, &inputFont,
                        Gdiplus::PointF(cursorX + textW, 17.0f), &fmt, &ghostBrush);
                }

                // Blinking caret
                if (caret_visible) {
                    Gdiplus::Pen caretPen(Gdiplus::Color(255, 99, 179, 237), 1.8f);
                    g.DrawLine(&caretPen, cursorX + textW + 1.0f, 16.0f, cursorX + textW + 1.0f, 40.0f);
                }
            }

            // Settings gear button (right side of search bar)
            gear_rect = { w - 44, 14, w - 14, 44 };
            g.DrawString(L"\u2699", -1, &inputFont, Gdiplus::PointF((float)gear_rect.left + 5, 16.0f), &mutedBrush);

            // Divider & categorized results
            row_rects.clear();
            if (!results.empty()) {
                Gdiplus::Pen divPen(Gdiplus::Color(40, 255, 255, 255), 1.0f);
                g.DrawLine(&divPen, 12, HEADER_H, w - 12, HEADER_H);

                float y = (float)HEADER_H + 6.0f;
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

                    Gdiplus::RectF rowBox(10.0f, y, (float)w - 20.0f, (float)ROW_H - 4.0f);
                    row_rects.push_back({ i, { (LONG)rowBox.X, (LONG)rowBox.Y, (LONG)(rowBox.X + rowBox.Width), (LONG)(rowBox.Y + rowBox.Height) } });

                    bool sel = (i == selected_idx);
                    if (sel) {
                        Gdiplus::GraphicsPath selPath;
                        addRoundedRect(selPath, rowBox.X, rowBox.Y, rowBox.Width, rowBox.Height, 8.0f);
                        Gdiplus::SolidBrush selBg(Gdiplus::Color(55, 99, 179, 237));
                        g.FillPath(&selBg, &selPath);

                        // Left accent pill
                        Gdiplus::SolidBrush barBrush(Gdiplus::Color(255, 99, 179, 237));
                        g.FillRectangle(&barBrush, rowBox.X + 2.0f, rowBox.Y + 10.0f, 3.0f, rowBox.Height - 20.0f);
                    }

                    // Badge icon
                    Gdiplus::GraphicsPath badgePath;
                    addRoundedRect(badgePath, rowBox.X + 12.0f, rowBox.Y + 8.0f, 34.0f, 28.0f, 6.0f);
                    Gdiplus::SolidBrush badgeBg(Gdiplus::Color(
                        55, GetRValue(item.accent), GetGValue(item.accent), GetBValue(item.accent)));
                    g.FillPath(&badgeBg, &badgePath);
                    Gdiplus::SolidBrush badgeFg(Gdiplus::Color(
                        255, GetRValue(item.accent), GetGValue(item.accent), GetBValue(item.accent)));
                    g.DrawString(item.badge.c_str(), -1, &badgeFont,
                        Gdiplus::PointF(rowBox.X + 16.0f, rowBox.Y + 15.0f), &badgeFg);

                    // Title & subtitle
                    g.DrawString(item.title.c_str(), -1, &titleFont,
                        Gdiplus::PointF(rowBox.X + 56.0f, rowBox.Y + 5.0f), &whiteBrush);
                    g.DrawString(item.subtitle.c_str(), -1, &subFont,
                        Gdiplus::PointF(rowBox.X + 56.0f, rowBox.Y + 24.0f), &mutedBrush);

                    y += ROW_H;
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
                if (self->current_alpha < 245.0f) {
                    self->current_alpha = std::min(245.0f, self->current_alpha + 40.0f);
                    SetLayeredWindowAttributes(h, 0, (BYTE)self->current_alpha, LWA_ALPHA);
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
            if (wp == VK_ESCAPE) {
                self->hide();
                return 0;
            }
            if (wp == VK_RETURN) {
                self->executeSelected();
                return 0;
            }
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
                        if (psz) {
                            self->input_text += psz;
                            GlobalUnlock(hData);
                        }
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
                // Only trigger search chips on the first word of an empty box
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
            if (PtInRect(&self->gear_rect, pt)) {
                self->openSettingsDirectly();
                return 0;
            }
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
        case WM_LBUTTONUP: {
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
            if (LOWORD(wp) == WA_INACTIVE && self->is_visible) {
                self->hide();
            }
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
};
