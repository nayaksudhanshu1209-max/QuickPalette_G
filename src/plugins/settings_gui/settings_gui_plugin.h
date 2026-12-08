#pragma once
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shellapi.h>
#include <gdiplus.h>
#include <sstream>
#include <fstream>
#include <filesystem>
#include <vector>
#include <set>
#include <thread>
#include <mutex>
#include <atomic>
#include <memory>
#include <algorithm>
#include "../../core/plugin_api.h"
#include "../../core/config.h"
#include "../../core/shell_utils.h"
#include "../../core/http_utils.h"
#include "../../core/line_icons.h"

class SettingsGuiPlugin : public IPlugin {
    AppContext* ctx_ = nullptr;
    HWND dlg_ = nullptr;
    HWND preview_hwnd_ = nullptr;

    HFONT font_ui_ = nullptr;
    HFONT font_bold_ = nullptr;
    HFONT font_mono_ = nullptr;
    HBRUSH br_bg_ = nullptr;
    HBRUSH br_surface_ = nullptr;
    HBRUSH br_input_ = nullptr;

    int active_tab_ = 0; // 0: General, 1: Appearance, 2: Folders, 3: Bangs, 4: Commands, 5: AI
    std::wstring status_msg_;

    // Live model dropdown fetch state
    std::shared_ptr<std::atomic<bool>> dlg_alive_;
    std::mutex models_mtx_;
    std::vector<std::wstring> fetched_models_;
    std::wstring fetched_model_status_;
    bool models_loaded_once_ = false;
    bool models_loading_ = false;

    // Live preview state (synced with sliders & style toggles)
    struct PreviewState {
        int win_width = 680;
        int header_height = 58;
        int row_height = 46;
        int corner_radius = 12;
        int opacity = 240;
        int font_size = 16;
        int y_offset_percent = 20;
        int launcher_style = 0; // 0: Zen Flow, 1: Hybrid Quick-Dock
        int chat_style = 0;     // 0: Right-Aligned Pills, 1: Editorial Hairline
        bool glass_blur = true;
        COLORREF bg_color = RGB(22, 22, 28);
        COLORREF accent_color = RGB(99, 179, 237);
    } preview_;

    static constexpr int WIN_W = 810;
    static constexpr int WIN_H = 625;
    static constexpr int SIDEBAR_W = 180;
    static constexpr int FOOTER_H = 58;
    static constexpr UINT_PTR TIMER_PREVIEW_HIDE = 10;
    static constexpr UINT WM_MODELS_LOADED = WM_APP + 20;
    bool is_dragging_slider_ = false;

    enum {
        // General
        IDC_HOTKEY = 301,
        IDC_STARTUP,
        IDC_ANIM,
        IDC_MAXRES,
        IDC_UNHIDE,
        // Appearance Style Toggles
        IDC_STYLE_ZEN,
        IDC_STYLE_DOCK,
        IDC_CHAT_PILL,
        IDC_CHAT_HAIRLINE,
        // Appearance Sliders
        IDC_SLD_WIDTH,
        IDC_SLD_HDR_H,
        IDC_SLD_ROW_H,
        IDC_SLD_RADIUS,
        IDC_SLD_OPACITY,
        IDC_SLD_FONTSIZE,
        IDC_SLD_YPOS,
        // Appearance Value Labels
        IDC_VAL_WIDTH,
        IDC_VAL_HDR_H,
        IDC_VAL_ROW_H,
        IDC_VAL_RADIUS,
        IDC_VAL_OPACITY,
        IDC_VAL_FONTSIZE,
        IDC_VAL_YPOS,
        // Appearance Other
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
        // AI
        IDC_API_KEY,
        IDC_API_STATUS,
        IDC_CLEAR_KEY,
        IDC_AI_MODEL,
        IDC_REFRESH_MODELS,
        IDC_MODEL_STATUS,
        IDC_OPEN_HISTORY,
        IDC_CLEAR_HISTORY,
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
    RECT nav_rects_[6]{};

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
            r.subtitle = L"";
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

    static std::wstring getHistoryPath() {
        return (std::filesystem::path(AppConfig::getExeDir()) / L"ai_history.txt").wstring();
    }

    static std::wstring getSessionsPath() {
        return (std::filesystem::path(AppConfig::getExeDir()) / L"ai_sessions.dat").wstring();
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
        float d = std::min(r * 2.0f, std::min(w, h));
        path.AddArc(x, y, d, d, 180, 90);
        path.AddArc(x + w - d, y, d, d, 270, 90);
        path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
        path.AddArc(x, y + h - d, d, d, 90, 90);
        path.CloseFigure();
    }

    static std::string extractJsonError(const std::string& json) {
        size_t pos = json.find("\"message\"");
        if (pos == std::string::npos) return "";
        pos = json.find(':', pos + 9);
        if (pos == std::string::npos) return "";
        pos = json.find('"', pos + 1);
        if (pos == std::string::npos) return "";
        pos++;
        std::string out;
        while (pos < json.size() && json[pos] != '"') {
            if (json[pos] == '\\' && pos + 1 < json.size()) pos++;
            out.push_back(json[pos++]);
        }
        return out;
    }

    static std::vector<std::wstring> parseAvailableModels(const std::string& json) {
        std::vector<std::wstring> geminiModels;
        std::vector<std::wstring> otherModels;
        std::set<std::wstring> seen;

        size_t pos = 0;
        while (true) {
            size_t nameKey = json.find("\"name\"", pos);
            if (nameKey == std::string::npos) break;

            size_t colon = json.find(':', nameKey + 6);
            if (colon == std::string::npos) break;
            size_t q1 = json.find('"', colon + 1);
            if (q1 == std::string::npos) break;
            size_t q2 = json.find('"', q1 + 1);
            if (q2 == std::string::npos) break;

            std::string rawName = json.substr(q1 + 1, q2 - q1 - 1);
            size_t nextName = json.find("\"name\"", q2 + 1);
            size_t blockEnd = (nextName == std::string::npos) ? json.size() : nextName;

            if (rawName.rfind("models/", 0) == 0) {
                std::string block = json.substr(q2 + 1, blockEnd - (q2 + 1));
                size_t methodsPos = block.find("\"supportedGenerationMethods\"");
                if (methodsPos != std::string::npos &&
                    block.find("\"generateContent\"", methodsPos) != std::string::npos) {
                    std::wstring id = AppConfig::fromUtf8(rawName.substr(7));
                    if (!id.empty() && seen.insert(id).second) {
                        if (id.rfind(L"gemini", 0) == 0) geminiModels.push_back(id);
                        else otherModels.push_back(id);
                    }
                }
            }
            pos = q2 + 1;
        }

        geminiModels.insert(geminiModels.end(), otherModels.begin(), otherModels.end());
        return geminiModels;
    }

    void refreshAvailableModels(HWND h) {
        if (!h || models_loading_) return;

        std::wstring apiKey = HttpUtils::sanitizeApiKey(getEditText(GetDlgItem(h, IDC_API_KEY)));
        if (apiKey.empty()) apiKey = HttpUtils::sanitizeApiKey(ctx_->config->gemini_api_key);

        if (apiKey.empty()) {
            SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), L"Enter & save your Gemini API key first to load live models.");
            return;
        }

        models_loading_ = true;
        SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), L"Fetching available models from Gemini API...");
        auto alive = dlg_alive_;

        std::thread([this, h, apiKey, alive]() {
            std::vector<std::string> headers = {
                "x-goog-api-key: " + AppConfig::toUtf8(apiKey)
            };
            std::string response;
            DWORD statusCode = 0;
            std::wstring netErr;

            bool ok = HttpUtils::httpsRequest(
                L"GET",
                L"generativelanguage.googleapis.com",
                L"/v1beta/models?pageSize=200",
                headers,
                "",
                20,
                response,
                statusCode,
                netErr
            );

            std::vector<std::wstring> parsed;
            std::wstring msg;
            if (!ok) {
                msg = netErr;
            } else if (statusCode != 200) {
                std::string err = extractJsonError(response);
                msg = err.empty()
                    ? (L"Failed to list models (HTTP " + std::to_wstring(statusCode) + L")")
                    : (L"API Error: " + AppConfig::fromUtf8(err));
            } else if (response.empty()) {
                msg = L"Empty response from Gemini API (HTTP 200).";
            } else {
                parsed = parseAvailableModels(response);
                if (parsed.empty()) {
                    msg = L"No generateContent models returned for this API key.";
                } else {
                    msg = L"Loaded " + std::to_wstring(parsed.size()) + L" available models from your API.";
                }
            }

            {
                std::lock_guard<std::mutex> lock(models_mtx_);
                fetched_models_ = std::move(parsed);
                fetched_model_status_ = std::move(msg);
            }

            if (alive && alive->load()) {
                PostMessageW(h, WM_MODELS_LOADED, 0, 0);
            }
        }).detach();
    }

    void applyLoadedModelsToCombo(HWND h) {
        models_loading_ = false;
        models_loaded_once_ = true;

        std::vector<std::wstring> list;
        std::wstring status;
        {
            std::lock_guard<std::mutex> lock(models_mtx_);
            list = fetched_models_;
            status = fetched_model_status_;
        }

        HWND combo = GetDlgItem(h, IDC_AI_MODEL);
        if (combo && !list.empty()) {
            std::wstring current = AppConfig::trim(getEditText(combo));
            if (current.empty()) current = ctx_->config->gemini_model;

            SendMessageW(combo, CB_RESETCONTENT, 0, 0);
            int matchIdx = -1;
            for (int i = 0; i < (int)list.size(); ++i) {
                SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)list[i].c_str());
                if (list[i] == current) matchIdx = i;
            }
            if (matchIdx >= 0) {
                SendMessageW(combo, CB_SETCURSEL, (WPARAM)matchIdx, 0);
            } else if (!current.empty()) {
                SetWindowTextW(combo, current.c_str());
            } else {
                SendMessageW(combo, CB_SETCURSEL, 0, 0);
            }
        }
        SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), status.c_str());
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

    // ==================== LIVE MINIMALIST PALETTE PREVIEW ====================
    void ensurePreviewWindow() {
        if (preview_hwnd_ && IsWindow(preview_hwnd_)) return;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = previewWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"QuickPaletteDemoPreviewClass";
        RegisterClassExW(&wc);

        preview_hwnd_ = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE,
            wc.lpszClassName, L"QuickPalette Preview",
            WS_POPUP,
            0, 0, preview_.win_width, preview_.header_height,
            nullptr, nullptr, wc.hInstance, this
        );
    }

    void hidePreviewWindow() {
        if (preview_hwnd_ && IsWindow(preview_hwnd_)) {
            ShowWindow(preview_hwnd_, SW_HIDE);
        }
    }

    void destroyPreviewWindow() {
        if (preview_hwnd_ && IsWindow(preview_hwnd_)) {
            DestroyWindow(preview_hwnd_);
        }
        preview_hwnd_ = nullptr;
    }

    void updatePreviewFromControls(HWND h, bool showNow) {
        if (!h) return;
        preview_.win_width = (int)SendMessageW(GetDlgItem(h, IDC_SLD_WIDTH), TBM_GETPOS, 0, 0);
        preview_.header_height = (int)SendMessageW(GetDlgItem(h, IDC_SLD_HDR_H), TBM_GETPOS, 0, 0);
        preview_.row_height = (int)SendMessageW(GetDlgItem(h, IDC_SLD_ROW_H), TBM_GETPOS, 0, 0);
        preview_.corner_radius = (int)SendMessageW(GetDlgItem(h, IDC_SLD_RADIUS), TBM_GETPOS, 0, 0);
        preview_.opacity = (int)SendMessageW(GetDlgItem(h, IDC_SLD_OPACITY), TBM_GETPOS, 0, 0);
        preview_.font_size = (int)SendMessageW(GetDlgItem(h, IDC_SLD_FONTSIZE), TBM_GETPOS, 0, 0);
        preview_.y_offset_percent = (int)SendMessageW(GetDlgItem(h, IDC_SLD_YPOS), TBM_GETPOS, 0, 0);
        preview_.glass_blur = (SendMessageW(GetDlgItem(h, IDC_BLUR), BM_GETCHECK, 0, 0) == BST_CHECKED);
        preview_.bg_color = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_BGCOLOR)), ctx_->config->bg_color);
        preview_.accent_color = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_ACCENT)), ctx_->config->accent_color);

        SetWindowTextW(GetDlgItem(h, IDC_VAL_WIDTH), (std::to_wstring(preview_.win_width) + L" px").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_HDR_H), (std::to_wstring(preview_.header_height) + L" px").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_ROW_H), (std::to_wstring(preview_.row_height) + L" px").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_RADIUS), (std::to_wstring(preview_.corner_radius) + L" px").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_OPACITY), std::to_wstring(preview_.opacity).c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_FONTSIZE), (std::to_wstring(preview_.font_size) + L" px").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_YPOS), (std::to_wstring(preview_.y_offset_percent) + L"%").c_str());

        if (!showNow || active_tab_ != 1) return;

        ensurePreviewWindow();
        if (!preview_hwnd_) return;

        int dockExtra = (preview_.launcher_style == 1) ? 46 : 0;
        int totalH = preview_.header_height + dockExtra + (preview_.row_height * 3) + 20;
        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int x = (sx - preview_.win_width) / 2;
        int y = (sy * preview_.y_offset_percent) / 100;

        ShellUtils::enableGlassEffect(preview_hwnd_, preview_.glass_blur, preview_.corner_radius);
        SetLayeredWindowAttributes(preview_hwnd_, RGB(1, 0, 1), (BYTE)preview_.opacity, LWA_COLORKEY | LWA_ALPHA);
        SetWindowPos(preview_hwnd_, HWND_TOPMOST, x, y, preview_.win_width, totalH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ShellUtils::applyRoundedRegion(preview_hwnd_, preview_.win_width, totalH, preview_.corner_radius);
        InvalidateRect(preview_hwnd_, nullptr, FALSE);
        UpdateWindow(preview_hwnd_);
    }

    void paintPreview(HWND h, HDC hdc) {
        RECT rc;
        GetClientRect(h, &rc);
        int w = rc.right - rc.left;
        int hh = rc.bottom - rc.top;
        if (w <= 0 || hh <= 0) return;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, hh);
        HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, memBmp);

        {
            Gdiplus::Graphics g(memDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            BYTE bgR = GetRValue(preview_.bg_color);
            BYTE bgG = GetGValue(preview_.bg_color);
            BYTE bgB = GetBValue(preview_.bg_color);
            BYTE acR = GetRValue(preview_.accent_color);
            BYTE acG = GetGValue(preview_.accent_color);
            BYTE acB = GetBValue(preview_.accent_color);

            Gdiplus::SolidBrush keyBrush(Gdiplus::Color(255, 1, 0, 1));
            g.FillRectangle(&keyBrush, 0, 0, w, hh);

            Gdiplus::GraphicsPath borderPath;
            addRoundedRect(borderPath, 0.5f, 0.5f, (float)w - 1.5f, (float)hh - 1.5f, (float)preview_.corner_radius);
            Gdiplus::SolidBrush bgBrush(Gdiplus::Color(255, bgR, bgG, bgB));
            g.FillPath(&bgBrush, &borderPath);

            Gdiplus::Pen borderPen(Gdiplus::Color(55, 255, 255, 255), 1.0f);
            g.DrawPath(&borderPen, &borderPath);

            float fInput = (float)preview_.font_size;
            float fTitle = std::max(12.0f, fInput - 1.5f);

            Gdiplus::FontFamily fam(L"Segoe UI");
            Gdiplus::Font inputFont(&fam, fInput, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font titleFont(&fam, fTitle, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font metaFont(&fam, 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font dockFont(&fam, 12.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

            Gdiplus::SolidBrush whiteBr(Gdiplus::Color(255, 242, 244, 250));
            Gdiplus::SolidBrush mutedBr(Gdiplus::Color(255, 136, 142, 158));
            Gdiplus::SolidBrush softBr(Gdiplus::Color(255, 175, 182, 198));

            int hdrH = preview_.header_height;
            float midY = hdrH / 2.0f;
            float textY = midY - (fInput * 0.68f);

            LineIcons::draw(g, LineIcons::IconKind::Search, 20.0f, midY - 9.0f, 18.0f,
                Gdiplus::Color(235, acR, acG, acB), 1.7f);
            g.DrawString(L"Live Preview", -1, &inputFont, Gdiplus::PointF(50.0f, textY), &whiteBr);
            LineIcons::draw(g, LineIcons::IconKind::Gear, (float)w - 37.0f, midY - 8.5f, 17.0f,
                Gdiplus::Color(185, 160, 168, 185), 1.4f);

            Gdiplus::Pen divPen(Gdiplus::Color(24, 255, 255, 255), 1.0f);
            g.DrawLine(&divPen, 16, hdrH, w - 16, hdrH);

            float y = (float)hdrH + 8.0f;

            if (preview_.launcher_style == 1) {
                // Show Hybrid Quick-Dock pills in preview
                const wchar_t* dLabels[4] = { L"Ask AI", L"Calculator", L"Settings", L"Lock PC" };
                const LineIcons::IconKind dIcons[4] = {
                    LineIcons::IconKind::Sparkles, LineIcons::IconKind::Calculator,
                    LineIcons::IconKind::Gear, LineIcons::IconKind::Lock
                };
                float dx = 16.0f;
                float dy = (float)hdrH + 10.0f;
                for (int i = 0; i < 4; ++i) {
                    Gdiplus::RectF lb;
                    g.MeasureString(dLabels[i], -1, &dockFont, Gdiplus::PointF(0, 0), &lb);
                    float cw = std::round(lb.Width) + 38.0f;
                    if (dx + cw > (float)w - 16.0f) break;

                    Gdiplus::GraphicsPath cp;
                    addRoundedRect(cp, dx, dy, cw, 30.0f, 15.0f);
                    Gdiplus::SolidBrush cBg(i == 0 ? Gdiplus::Color(55, acR, acG, acB) : Gdiplus::Color(14, 255, 255, 255));
                    Gdiplus::Pen cPen(i == 0 ? Gdiplus::Color(115, acR, acG, acB) : Gdiplus::Color(28, 255, 255, 255), 1.0f);
                    g.FillPath(&cBg, &cp);
                    g.DrawPath(&cPen, &cp);

                    LineIcons::draw(g, dIcons[i], dx + 11.0f, dy + 8.0f, 14.0f,
                        i == 0 ? Gdiplus::Color(255, acR, acG, acB) : Gdiplus::Color(210, 185, 192, 208), 1.4f);
                    Gdiplus::StringFormat dSf;
                    dSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    g.DrawString(dLabels[i], -1, &dockFont, Gdiplus::RectF(dx + 29.0f, dy, cw - 34.0f, 30.0f), &dSf, &whiteBr);
                    dx += cw + 8.0f;
                }
                y = (float)hdrH + 50.0f;
            }

            float pillRadius = std::min(10.0f, (float)std::max(6, preview_.corner_radius - 2));
            int rowH = preview_.row_height;
            const wchar_t* titles[3] = { L"File Explorer", L"Desktop Notes.txt", L"Display Settings" };
            const wchar_t* types[3]  = { L"App", L"File", L"Setting" };
            const LineIcons::IconKind icons[3] = {
                LineIcons::IconKind::Folder, LineIcons::IconKind::FileText, LineIcons::IconKind::Sliders
            };

            Gdiplus::StringFormat leftSf;
            leftSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            Gdiplus::StringFormat rightSf;
            rightSf.SetAlignment(Gdiplus::StringAlignmentFar);
            rightSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);

            for (int i = 0; i < 3; ++i) {
                Gdiplus::RectF rowBox(12.0f, y + 2.0f, (float)w - 24.0f, (float)rowH - 4.0f);
                bool sel = (i == 0);
                if (sel) {
                    Gdiplus::GraphicsPath selPath;
                    addRoundedRect(selPath, rowBox.X, rowBox.Y, rowBox.Width, rowBox.Height, pillRadius);
                    Gdiplus::SolidBrush selBg(Gdiplus::Color(48, acR, acG, acB));
                    g.FillPath(&selBg, &selPath);
                    Gdiplus::Pen selBorder(Gdiplus::Color(92, acR, acG, acB), 1.0f);
                    g.DrawPath(&selBorder, &selPath);
                }

                LineIcons::draw(g, icons[i], rowBox.X + 16.0f, rowBox.Y + (rowBox.Height - 16.5f) / 2.0f, 16.5f,
                    sel ? Gdiplus::Color(255, 240, 244, 252) : Gdiplus::Color(195, 165, 172, 190), 1.45f);

                g.DrawString(titles[i], -1, &titleFont,
                    Gdiplus::RectF(rowBox.X + 46.0f, rowBox.Y, rowBox.Width - 150.0f, rowBox.Height), &leftSf, &whiteBr);

                float rightMargin = sel ? 34.0f : 14.0f;
                if (sel) {
                    LineIcons::draw(g, LineIcons::IconKind::ArrowRight,
                        rowBox.X + rowBox.Width - 28.0f, rowBox.Y + (rowBox.Height - 13.0f) / 2.0f,
                        13.0f, Gdiplus::Color(225, acR, acG, acB), 1.5f);
                }
                g.DrawString(types[i], -1, &metaFont,
                    Gdiplus::RectF(rowBox.X + rowBox.Width - rightMargin - 80.0f, rowBox.Y, 80.0f, rowBox.Height),
                    &rightSf, sel ? &softBr : &mutedBr);

                y += (float)rowH;
            }
        }

        BitBlt(hdc, 0, 0, w, hh, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
    }

    static LRESULT CALLBACK previewWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        SettingsGuiPlugin* self = nullptr;
        if (msg == WM_NCCREATE) {
            self = reinterpret_cast<SettingsGuiPlugin*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<SettingsGuiPlugin*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        }
        if (!self) return DefWindowProcW(h, msg, wp, lp);

        if (msg == WM_PAINT) {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(h, &ps);
            self->paintPreview(h, hdc);
            EndPaint(h, &ps);
            return 0;
        }
        if (msg == WM_ERASEBKGND) return 1;
        return DefWindowProcW(h, msg, wp, lp);
    }

    // ==================== MAIN SETTINGS WINDOW ====================
    void openWindow() {
        if (dlg_ && IsWindow(dlg_)) {
            SetForegroundWindow(dlg_);
            return;
        }
        INITCOMMONCONTROLSEX icex{ sizeof(icex), ICC_BAR_CLASSES };
        InitCommonControlsEx(&icex);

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
        int y = std::max(80, (sy - WIN_H) / 2 + 30);

        dlg_alive_ = std::make_shared<std::atomic<bool>>(true);
        models_loaded_once_ = false;
        models_loading_ = false;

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
        active_tab_ = std::clamp(tab, 0, 5);
        for (const auto& tc : tab_controls_) {
            ShowWindow(tc.hwnd, (tc.tab == active_tab_) ? SW_SHOW : SW_HIDE);
        }
        if (active_tab_ != 1) hidePreviewWindow();
        if (active_tab_ == 5 && !models_loaded_once_ && !ctx_->config->gemini_api_key.empty()) {
            refreshAvailableModels(dlg_);
        }
        InvalidateRect(dlg_, nullptr, TRUE);
    }

    void populateControls(HWND h) {
        tab_controls_.clear();
        initThemeResources();

        RECT cliRc{};
        GetClientRect(h, &cliRc);
        int cliW = cliRc.right - cliRc.left;
        int cliH = cliRc.bottom - cliRc.top;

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
        preview_.launcher_style = cfg->launcher_style;
        preview_.chat_style = cfg->chat_style;

        int cx = SIDEBAR_W + 26;
        int cw = cliW - SIDEBAR_W - 52;

        // ==================== TAB 0: GENERAL ====================
        addCtrl(0, L"STATIC", L"Global Hotkey (e.g. Ctrl+Space, Alt+Space, Win+Q):", 0, cx, 70, 360, 20, 0);
        addCtrl(0, L"EDIT", cfg->hotkey.c_str(), WS_BORDER | ES_AUTOHSCROLL, cx, 94, 240, 28, IDC_HOTKEY);

        addCtrl(0, L"STATIC", L"Max Visible Results (3 - 15):", 0, cx, 142, 220, 20, 0);
        addCtrl(0, L"EDIT", std::to_wstring(cfg->max_results).c_str(), WS_BORDER | ES_NUMBER, cx + 225, 138, 70, 26, IDC_MAXRES);

        HWND chkStart = addCtrl(0, L"BUTTON", L"Run silently at Windows Startup (no boot lag)", BS_AUTOCHECKBOX, cx, 186, 380, 24, IDC_STARTUP);
        SendMessageW(chkStart, BM_SETCHECK, cfg->run_at_startup ? BST_CHECKED : BST_UNCHECKED, 0);

        HWND chkAnim = addCtrl(0, L"BUTTON", L"Enable smooth fade, slide & scroll animations", BS_AUTOCHECKBOX, cx, 220, 380, 24, IDC_ANIM);
        SendMessageW(chkAnim, BM_SETCHECK, cfg->animations ? BST_CHECKED : BST_UNCHECKED, 0);

        addCtrl(0, L"STATIC", L"Hidden Items Management:", 0, cx, 272, 240, 20, 0);
        addCtrl(0, L"BUTTON", L"Unhide All Hidden Items", BS_OWNERDRAW, cx, 298, 200, 34, IDC_UNHIDE);

        // ==================== TAB 1: APPEARANCE (STYLES + SLIDERS + LIVE DEMO) ====================
        addCtrl(1, L"STATIC", L"Quick Theme Presets (drag sliders or click styles to preview):", 0, cx, 56, cw, 20, 0);
        addCtrl(1, L"BUTTON", L"Midnight Glass", BS_OWNERDRAW, cx,       78, 125, 28, IDC_PRESET_GLASS);
        addCtrl(1, L"BUTTON", L"OLED Black",     BS_OWNERDRAW, cx + 135, 78, 115, 28, IDC_PRESET_OLED);
        addCtrl(1, L"BUTTON", L"Nord Dark",      BS_OWNERDRAW, cx + 260, 78, 115, 28, IDC_PRESET_NORD);
        addCtrl(1, L"BUTTON", L"Compact Mode",   BS_OWNERDRAW, cx + 385, 78, 125, 28, IDC_PRESET_COMPACT);

        // Launcher & Chat Style Selectors
        addCtrl(1, L"STATIC", L"Launcher Layout:", 0, cx, 120, 130, 20, 0);
        addCtrl(1, L"BUTTON", L"Zen Flow",          BS_OWNERDRAW, cx + 135, 115, 165, 28, IDC_STYLE_ZEN);
        addCtrl(1, L"BUTTON", L"Hybrid Quick-Dock", BS_OWNERDRAW, cx + 310, 115, 175, 28, IDC_STYLE_DOCK);

        addCtrl(1, L"STATIC", L"AI Chat Style:", 0, cx, 154, 130, 20, 0);
        addCtrl(1, L"BUTTON", L"Right-Aligned Pills", BS_OWNERDRAW, cx + 135, 149, 165, 28, IDC_CHAT_PILL);
        addCtrl(1, L"BUTTON", L"Editorial Hairline",  BS_OWNERDRAW, cx + 310, 149, 175, 28, IDC_CHAT_HAIRLINE);

        auto addSlider = [&](const wchar_t* lbl, int minV, int maxV, int curV, int row, int sldId, int valId) {
            int y = 190 + row * 31;
            addCtrl(1, L"STATIC", lbl, 0, cx, y + 4, 155, 20, 0);
            HWND sld = addCtrl(1, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS, cx + 160, y, 315, 24, sldId);
            SendMessageW(sld, TBM_SETRANGE, TRUE, MAKELONG(minV, maxV));
            SendMessageW(sld, TBM_SETPOS, TRUE, curV);
            addCtrl(1, L"STATIC", std::to_wstring(curV).c_str(), SS_RIGHT, cx + 480, y + 4, 65, 20, valId, true);
        };

        addSlider(L"Palette Width:",      450, 1000, cfg->win_width,        0, IDC_SLD_WIDTH,    IDC_VAL_WIDTH);
        addSlider(L"Search Bar Height:",   44,   80, cfg->header_height,    1, IDC_SLD_HDR_H,    IDC_VAL_HDR_H);
        addSlider(L"Result Row Height:",   36,   64, cfg->row_height,       2, IDC_SLD_ROW_H,    IDC_VAL_ROW_H);
        addSlider(L"Corner Radius:",        0,   24, cfg->corner_radius,    3, IDC_SLD_RADIUS,   IDC_VAL_RADIUS);
        addSlider(L"Opacity:",            140,  255, cfg->opacity,          4, IDC_SLD_OPACITY,  IDC_VAL_OPACITY);
        addSlider(L"Font Size:",           12,   22, cfg->font_size,        5, IDC_SLD_FONTSIZE, IDC_VAL_FONTSIZE);
        addSlider(L"Top Screen Pos %:",     5,   45, cfg->y_offset_percent, 6, IDC_SLD_YPOS,     IDC_VAL_YPOS);

        HWND chkBlur = addCtrl(1, L"BUTTON", L"Enable Glass Blur Effect", BS_AUTOCHECKBOX, cx, 412, 220, 24, IDC_BLUR);
        SendMessageW(chkBlur, BM_SETCHECK, cfg->glass_blur ? BST_CHECKED : BST_UNCHECKED, 0);

        addCtrl(1, L"STATIC", L"Background:", 0, cx, 448, 90, 20, 0);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(cfg->bg_color).c_str(), WS_BORDER, cx + 95, 444, 85, 26, IDC_BGCOLOR, true);

        addCtrl(1, L"STATIC", L"Accent:", 0, cx + 220, 448, 60, 20, 0);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(cfg->accent_color).c_str(), WS_BORDER, cx + 285, 444, 85, 26, IDC_ACCENT, true);

        // ==================== TAB 2: FOLDERS ====================
        addCtrl(2, L"STATIC", L"Only these folders are indexed for file search (keeps HDD fast):", 0, cx, 68, cw, 20, 0);
        std::wstring foldersTxt;
        for (const auto& f : cfg->search_folders) foldersTxt += f + L"\r\n";
        addCtrl(2, L"EDIT", foldersTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 96, cw, 315, IDC_FOLDERS, true);
        addCtrl(2, L"BUTTON", L"+ Browse & Add Folder", BS_OWNERDRAW, cx, 422, 190, 34, IDC_ADD_FOLDER);

        // ==================== TAB 3: BANGS ====================
        addCtrl(3, L"STATIC", L"Format: trigger=Chip Label|https://site.com/search?q={q}", 0, cx, 68, cw, 20, 0);
        std::wstring bangsTxt;
        for (const auto& b : cfg->bangs) bangsTxt += b.trigger + L"=" + b.label + L"|" + b.url_template + L"\r\n";
        addCtrl(3, L"EDIT", bangsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 96, cw, 360, IDC_BANGS, true);

        // ==================== TAB 4: COMMANDS ====================
        addCtrl(4, L"STATIC", L"Format: Command Name=executable or shell command", 0, cx, 68, cw, 20, 0);
        std::wstring cmdsTxt;
        for (const auto& c : cfg->custom_commands) cmdsTxt += c.name + L"=" + c.command + L"\r\n";
        addCtrl(4, L"EDIT", cmdsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 96, cw, 360, IDC_CMDS, true);

        // ==================== TAB 5: AI (LIVE MODEL DROPDOWN + CHAT HISTORY) ====================
        addCtrl(5, L"STATIC", L"Gemini API Key (encrypted locally via Windows DPAPI):", 0, cx, 68, cw, 20, 0);
        addCtrl(5, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | ES_PASSWORD, cx, 92, 385, 28, IDC_API_KEY);
        addCtrl(5, L"BUTTON", L"Clear Key", BS_OWNERDRAW, cx + 395, 91, 135, 30, IDC_CLEAR_KEY);

        const wchar_t* keyStat = cfg->gemini_api_key.empty()
            ? L"Status: No API key saved yet"
            : L"Status: API key saved (leave box blank to keep current key)";
        addCtrl(5, L"STATIC", keyStat, 0, cx, 128, cw, 20, IDC_API_STATUS);

        addCtrl(5, L"STATIC", L"Model (live dropdown of models available for your API key):", 0, cx, 168, cw, 20, 0);
        HWND combo = addCtrl(5, L"COMBOBOX", L"", CBS_DROPDOWN | WS_VSCROLL | CBS_AUTOHSCROLL, cx, 192, 385, 220, IDC_AI_MODEL, true);
        if (!cfg->gemini_model.empty()) {
            SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)cfg->gemini_model.c_str());
            SendMessageW(combo, CB_SETCURSEL, 0, 0);
        }
        addCtrl(5, L"BUTTON", L"Refresh Models", BS_OWNERDRAW, cx + 395, 191, 135, 28, IDC_REFRESH_MODELS);

        const wchar_t* modStat = cfg->gemini_api_key.empty()
            ? L"Enter your API key and click 'Refresh Models' to load available models."
            : L"Click 'Refresh Models' to reload currently available models.";
        addCtrl(5, L"STATIC", modStat, 0, cx, 228, cw, 44, IDC_MODEL_STATUS);

        addCtrl(5, L"STATIC", L"Chat History (saved locally & browsable inside ? mode when empty):", 0, cx, 286, cw, 20, 0);
        addCtrl(5, L"BUTTON", L"Open Chat History", BS_OWNERDRAW, cx,       312, 175, 34, IDC_OPEN_HISTORY);
        addCtrl(5, L"BUTTON", L"Clear History",     BS_OWNERDRAW, cx + 185, 312, 145, 34, IDC_CLEAR_HISTORY);

        addCtrl(5, L"STATIC",
            L"How to use: Type ? then Space in QuickPalette.\r\n"
            L"Leave empty to browse & resume Recent Chats, or type to start a new chat.\r\n"
            L"Press Enter to send, Ctrl+C to copy last reply, Delete to remove a history item.",
            0, cx, 368, cw, 62, 0);

        // ==================== PERSISTENT FOOTER ====================
        int fy = cliH - FOOTER_H + 12;
        addCtrl(-1, L"BUTTON", L"Save & Apply",    BS_OWNERDRAW, cliW - 160, fy, 140, 34, IDC_SAVE);
        addCtrl(-1, L"BUTTON", L"Open config.ini", BS_OWNERDRAW, cliW - 305, fy, 135, 34, IDC_OPEN_INI);
        addCtrl(-1, L"BUTTON", L"Reset Defaults",  BS_OWNERDRAW, cliW - 440, fy, 125, 34, IDC_RESET);

        updatePreviewFromControls(h, false);
        switchTab(0);
    }

    void applyPreset(HWND h, int w, int hdr, int row, int rad, int op, bool blur, const wchar_t* bg, const wchar_t* acc) {
        SendMessageW(GetDlgItem(h, IDC_SLD_WIDTH), TBM_SETPOS, TRUE, w);
        SendMessageW(GetDlgItem(h, IDC_SLD_HDR_H), TBM_SETPOS, TRUE, hdr);
        SendMessageW(GetDlgItem(h, IDC_SLD_ROW_H), TBM_SETPOS, TRUE, row);
        SendMessageW(GetDlgItem(h, IDC_SLD_RADIUS), TBM_SETPOS, TRUE, rad);
        SendMessageW(GetDlgItem(h, IDC_SLD_OPACITY), TBM_SETPOS, TRUE, op);
        SendMessageW(GetDlgItem(h, IDC_BLUR), BM_SETCHECK, blur ? BST_CHECKED : BST_UNCHECKED, 0);
        SetWindowTextW(GetDlgItem(h, IDC_BGCOLOR), bg);
        SetWindowTextW(GetDlgItem(h, IDC_ACCENT), acc);
        updatePreviewFromControls(h, true);
        SetTimer(h, TIMER_PREVIEW_HIDE, 1400, nullptr);
        status_msg_ = L"Preset previewing. Click 'Save & Apply' to keep.";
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
        updatePreviewFromControls(h, false);
        auto* cfg = ctx_->config;
        cfg->hotkey = AppConfig::trim(getEditText(GetDlgItem(h, IDC_HOTKEY)));
        cfg->run_at_startup = (SendMessageW(GetDlgItem(h, IDC_STARTUP), BM_GETCHECK, 0, 0) == BST_CHECKED);
        cfg->animations = (SendMessageW(GetDlgItem(h, IDC_ANIM), BM_GETCHECK, 0, 0) == BST_CHECKED);
        cfg->max_results = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_MAXRES)).c_str()), 3, 15);

        bool keyUpdated = false;
        std::wstring newKey = HttpUtils::sanitizeApiKey(getEditText(GetDlgItem(h, IDC_API_KEY)));
        if (!newKey.empty()) {
            cfg->gemini_api_key = newKey;
            keyUpdated = true;
            SetWindowTextW(GetDlgItem(h, IDC_API_KEY), L"");
            SetWindowTextW(GetDlgItem(h, IDC_API_STATUS), L"Status: API key saved (leave box blank to keep current key)");
        }
        std::wstring newModel = AppConfig::trim(getEditText(GetDlgItem(h, IDC_AI_MODEL)));
        if (!newModel.empty()) {
            cfg->gemini_model = newModel;
        }

        cfg->win_width = std::clamp(preview_.win_width, 450, 1000);
        cfg->header_height = std::clamp(preview_.header_height, 44, 80);
        cfg->row_height = std::clamp(preview_.row_height, 36, 64);
        cfg->corner_radius = std::clamp(preview_.corner_radius, 0, 24);
        cfg->opacity = std::clamp(preview_.opacity, 140, 255);
        cfg->font_size = std::clamp(preview_.font_size, 12, 22);
        cfg->y_offset_percent = std::clamp(preview_.y_offset_percent, 5, 45);
        cfg->launcher_style = std::clamp(preview_.launcher_style, 0, 1);
        cfg->chat_style = std::clamp(preview_.chat_style, 0, 1);
        cfg->glass_blur = preview_.glass_blur;
        cfg->bg_color = preview_.bg_color;
        cfg->accent_color = preview_.accent_color;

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

        if (keyUpdated) {
            models_loaded_once_ = false;
            refreshAvailableModels(h);
        }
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

        Gdiplus::SolidBrush bgBrush(Gdiplus::Color(255, GetRValue(bg), GetGValue(bg), GetBValue(bg)));
        Gdiplus::SolidBrush sideBrush(Gdiplus::Color(255, GetRValue(side), GetGValue(side), GetBValue(side)));
        g.FillRectangle(&bgBrush, 0, 0, rc.right, rc.bottom);
        g.FillRectangle(&sideBrush, 0, 0, SIDEBAR_W, rc.bottom);

        Gdiplus::Pen divPen(Gdiplus::Color(30, 255, 255, 255), 1.0f);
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

        g.DrawString(L"QuickPalette", -1, &titleF, Gdiplus::PointF(20.0f, 20.0f), &whiteBr);

        static const wchar_t* tabs[6] = { L"General", L"Appearance", L"Folders", L"Bangs & Web", L"Commands", L"AI" };
        static const LineIcons::IconKind tabIcons[6] = {
            LineIcons::IconKind::Gear,
            LineIcons::IconKind::Sliders,
            LineIcons::IconKind::Folder,
            LineIcons::IconKind::Browser,
            LineIcons::IconKind::Command,
            LineIcons::IconKind::Sparkles
        };

        for (int i = 0; i < 6; ++i) {
            float y = 72.0f + i * 44.0f;
            nav_rects_[i] = { 12, (LONG)y, SIDEBAR_W - 12, (LONG)(y + 36) };
            bool sel = (i == active_tab_);
            if (sel) {
                Gdiplus::GraphicsPath p;
                addRoundedRect(p, 12.0f, y, (float)(SIDEBAR_W - 24), 36.0f, 8.0f);
                Gdiplus::SolidBrush selBr(Gdiplus::Color(45, GetRValue(acc), GetGValue(acc), GetBValue(acc)));
                g.FillPath(&selBr, &p);
                Gdiplus::Pen selPen(Gdiplus::Color(85, GetRValue(acc), GetGValue(acc), GetBValue(acc)), 1.0f);
                g.DrawPath(&selPen, &p);
            }
            LineIcons::draw(g, tabIcons[i], 22.0f, y + 10.5f, 15.0f,
                sel ? Gdiplus::Color(255, GetRValue(acc), GetGValue(acc), GetBValue(acc))
                    : Gdiplus::Color(190, 148, 152, 165), 1.4f);

            g.DrawString(tabs[i], -1, &navF, Gdiplus::PointF(44.0f, y + 8.0f),
                sel ? &whiteBr : &mutedBr);
        }

        g.DrawString(tabs[active_tab_], -1, &headF, Gdiplus::PointF((float)(SIDEBAR_W + 26), 18.0f), &whiteBr);

        if (active_tab_ == 1) {
            COLORREF cBg = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_BGCOLOR)), bg);
            COLORREF cAc = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_ACCENT)), acc);
            Gdiplus::SolidBrush sw1(Gdiplus::Color(255, GetRValue(cBg), GetGValue(cBg), GetBValue(cBg)));
            Gdiplus::SolidBrush sw2(Gdiplus::Color(255, GetRValue(cAc), GetGValue(cAc), GetBValue(cAc)));
            Gdiplus::Pen swPen(Gdiplus::Color(120, 255, 255, 255), 1.0f);
            g.FillRectangle(&sw1, SIDEBAR_W + 26 + 95, 474, 85, 8);
            g.DrawRectangle(&swPen, SIDEBAR_W + 26 + 95, 474, 85, 8);
            g.FillRectangle(&sw2, SIDEBAR_W + 26 + 285, 474, 85, 8);
            g.DrawRectangle(&swPen, SIDEBAR_W + 26 + 285, 474, 85, 8);
        }

        if (!status_msg_.empty()) {
            g.DrawString(status_msg_.c_str(), -1, &statF,
                Gdiplus::PointF((float)(SIDEBAR_W + 20), (float)(rc.bottom - FOOTER_H + 20)), &accBr);
        }
    }

    bool isToggleActive(UINT ctlId) const {
        if (ctlId == IDC_STYLE_ZEN)      return preview_.launcher_style == 0;
        if (ctlId == IDC_STYLE_DOCK)     return preview_.launcher_style == 1;
        if (ctlId == IDC_CHAT_PILL)      return preview_.chat_style == 0;
        if (ctlId == IDC_CHAT_HAIRLINE)  return preview_.chat_style == 1;
        return false;
    }

    void drawOwnerButton(LPDRAWITEMSTRUCT dis) {
        Gdiplus::Graphics g(dis->hDC);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        RECT r = dis->rcItem;
        bool primary = (dis->CtlID == IDC_SAVE);
        bool activeToggle = isToggleActive(dis->CtlID);
        bool pressed = (dis->itemState & ODS_SELECTED) != 0;

        COLORREF bg = ctx_->config->bg_color;
        COLORREF acc = ctx_->config->accent_color;

        Gdiplus::SolidBrush outerBr(Gdiplus::Color(255, GetRValue(bg), GetGValue(bg), GetBValue(bg)));
        g.FillRectangle(&outerBr, r.left, r.top, r.right - r.left, r.bottom - r.top);

        Gdiplus::GraphicsPath path;
        addRoundedRect(path, (float)r.left + 1, (float)r.top + 1,
            (float)(r.right - r.left - 2), (float)(r.bottom - r.top - 2), 7.0f);

        if (primary) {
            COLORREF fill = shadeColor(acc, pressed ? -25 : 0);
            Gdiplus::SolidBrush fillBr(Gdiplus::Color(255, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
            g.FillPath(&fillBr, &path);
        } else if (activeToggle) {
            Gdiplus::SolidBrush fillBr(Gdiplus::Color(55, GetRValue(acc), GetGValue(acc), GetBValue(acc)));
            g.FillPath(&fillBr, &path);
            Gdiplus::Pen borderPen(Gdiplus::Color(150, GetRValue(acc), GetGValue(acc), GetBValue(acc)), 1.2f);
            g.DrawPath(&borderPen, &path);
        } else {
            COLORREF fill = shadeColor(bg, pressed ? 28 : 16);
            Gdiplus::SolidBrush fillBr(Gdiplus::Color(255, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
            g.FillPath(&fillBr, &path);
            Gdiplus::Pen borderPen(Gdiplus::Color(48, 255, 255, 255), 1.0f);
            g.DrawPath(&borderPen, &path);
        }

        wchar_t text[128]{};
        GetWindowTextW(dis->hwndItem, text, 128);

        Gdiplus::FontFamily fam(L"Segoe UI");
        Gdiplus::Font f(&fam, 13.0f, (primary || activeToggle) ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::SolidBrush txtBr(primary
            ? Gdiplus::Color(255, 16, 18, 24)
            : (activeToggle ? Gdiplus::Color(255, 248, 250, 255) : Gdiplus::Color(255, 215, 220, 232)));
        g.DrawString(text, -1, &f,
            Gdiplus::RectF((float)r.left, (float)r.top, (float)(r.right - r.left), (float)(r.bottom - r.top)),
            &sf, &txtBr);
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

        case WM_MODELS_LOADED:
            self->applyLoadedModelsToCombo(h);
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(h, &ps);
            self->paintWindow(h, hdc);
            EndPaint(h, &ps);
            return 0;
        }

        case WM_HSCROLL: {
            UINT code = LOWORD(wp);
            if (code == TB_THUMBTRACK) {
                self->is_dragging_slider_ = true;
                KillTimer(h, TIMER_PREVIEW_HIDE);
                self->updatePreviewFromControls(h, true);
            } else if (code == TB_ENDTRACK) {
                if (self->is_dragging_slider_) {
                    self->is_dragging_slider_ = false;
                    KillTimer(h, TIMER_PREVIEW_HIDE);
                    self->hidePreviewWindow();
                } else {
                    SetTimer(h, TIMER_PREVIEW_HIDE, 600, nullptr);
                }
            } else {
                self->updatePreviewFromControls(h, true);
                SetTimer(h, TIMER_PREVIEW_HIDE, 600, nullptr);
            }
            return 0;
        }

        case WM_TIMER:
            if (wp == TIMER_PREVIEW_HIDE) {
                KillTimer(h, TIMER_PREVIEW_HIDE);
                self->hidePreviewWindow();
            }
            return 0;

        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, RGB(225, 228, 236));
            SetBkColor(hdc, self->ctx_->config->bg_color);
            return (LRESULT)self->br_bg_;
        }

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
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
            for (int i = 0; i < 6; ++i) {
                if (PtInRect(&self->nav_rects_[i], pt)) {
                    self->switchTab(i);
                    return 0;
                }
            }
            return 0;
        }

        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);

            if ((id == IDC_BGCOLOR || id == IDC_ACCENT) && code == EN_CHANGE && self->active_tab_ == 1) {
                self->updatePreviewFromControls(h, true);
                SetTimer(h, TIMER_PREVIEW_HIDE, 1200, nullptr);
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }

            switch (id) {
            case IDC_STYLE_ZEN:
                self->preview_.launcher_style = 0;
                self->updatePreviewFromControls(h, true);
                SetTimer(h, TIMER_PREVIEW_HIDE, 1500, nullptr);
                self->status_msg_ = L"Zen Flow selected. Click 'Save & Apply' to keep.";
                InvalidateRect(GetDlgItem(h, IDC_STYLE_ZEN), nullptr, FALSE);
                InvalidateRect(GetDlgItem(h, IDC_STYLE_DOCK), nullptr, FALSE);
                InvalidateRect(h, nullptr, TRUE);
                break;

            case IDC_STYLE_DOCK:
                self->preview_.launcher_style = 1;
                self->updatePreviewFromControls(h, true);
                SetTimer(h, TIMER_PREVIEW_HIDE, 1500, nullptr);
                self->status_msg_ = L"Hybrid Quick-Dock selected. Click 'Save & Apply' to keep.";
                InvalidateRect(GetDlgItem(h, IDC_STYLE_ZEN), nullptr, FALSE);
                InvalidateRect(GetDlgItem(h, IDC_STYLE_DOCK), nullptr, FALSE);
                InvalidateRect(h, nullptr, TRUE);
                break;

            case IDC_CHAT_PILL:
                self->preview_.chat_style = 0;
                self->status_msg_ = L"Right-Aligned Pills selected. Click 'Save & Apply' to keep.";
                InvalidateRect(GetDlgItem(h, IDC_CHAT_PILL), nullptr, FALSE);
                InvalidateRect(GetDlgItem(h, IDC_CHAT_HAIRLINE), nullptr, FALSE);
                InvalidateRect(h, nullptr, TRUE);
                break;

            case IDC_CHAT_HAIRLINE:
                self->preview_.chat_style = 1;
                self->status_msg_ = L"Editorial Hairline selected. Click 'Save & Apply' to keep.";
                InvalidateRect(GetDlgItem(h, IDC_CHAT_PILL), nullptr, FALSE);
                InvalidateRect(GetDlgItem(h, IDC_CHAT_HAIRLINE), nullptr, FALSE);
                InvalidateRect(h, nullptr, TRUE);
                break;

            case IDC_BLUR:
                self->updatePreviewFromControls(h, true);
                SetTimer(h, TIMER_PREVIEW_HIDE, 1200, nullptr);
                break;

            case IDC_SAVE:
                self->saveFromControls(h);
                break;

            case IDC_OPEN_INI:
                ShellExecuteW(nullptr, L"open", L"notepad.exe", self->ctx_->config->ini_path.c_str(), nullptr, SW_SHOWNORMAL);
                break;

            case IDC_ADD_FOLDER:
                self->browseAndAddFolder(h);
                break;

            case IDC_UNHIDE:
                self->ctx_->config->hidden_ids.clear();
                self->ctx_->config->save();
                self->status_msg_ = L"All hidden items restored.";
                InvalidateRect(h, nullptr, TRUE);
                break;

            case IDC_CLEAR_KEY:
                self->ctx_->config->gemini_api_key.clear();
                self->ctx_->config->save();
                self->models_loaded_once_ = false;
                SetWindowTextW(GetDlgItem(h, IDC_API_KEY), L"");
                SetWindowTextW(GetDlgItem(h, IDC_API_STATUS), L"Status: No API key saved yet");
                SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), L"Enter your API key and click 'Refresh Models' to load available models.");
                self->status_msg_ = L"Saved API key cleared.";
                InvalidateRect(h, nullptr, TRUE);
                break;

            case IDC_REFRESH_MODELS:
                self->refreshAvailableModels(h);
                break;

            case IDC_OPEN_HISTORY: {
                std::wstring histPath = getHistoryPath();
                std::error_code ec;
                if (!std::filesystem::exists(std::filesystem::path(histPath), ec)) {
                    std::ofstream createF(std::filesystem::path(histPath), std::ios::app);
                }
                ShellExecuteW(nullptr, L"open", L"notepad.exe", histPath.c_str(), nullptr, SW_SHOWNORMAL);
                break;
            }

            case IDC_CLEAR_HISTORY: {
                std::ofstream clearF(std::filesystem::path(getHistoryPath()), std::ios::trunc);
                std::error_code ec;
                std::filesystem::remove(std::filesystem::path(getSessionsPath()), ec);
                if (self->ctx_->reload_config) self->ctx_->reload_config();
                self->status_msg_ = L"AI chat history & recent chats cleared.";
                InvalidateRect(h, nullptr, TRUE);
                break;
            }

            case IDC_RESET:
                self->ctx_->config->setDefaults();
                self->ctx_->config->save();
                if (self->ctx_->reload_config) self->ctx_->reload_config();
                DestroyWindow(h);
                self->openWindow();
                break;

            case IDC_PRESET_GLASS:   self->applyPreset(h, 680, 58, 46, 12, 240, true,  L"#16161C", L"#63B3ED"); break;
            case IDC_PRESET_OLED:    self->applyPreset(h, 680, 56, 46, 10, 252, false, L"#0A0A0D", L"#A78BFA"); break;
            case IDC_PRESET_NORD:    self->applyPreset(h, 700, 58, 46, 14, 242, true,  L"#2E3440", L"#88C0D0"); break;
            case IDC_PRESET_COMPACT: self->applyPreset(h, 540, 48, 40, 8,  245, false, L"#18181F", L"#34D399"); break;
            }
            return 0;
        }

        case WM_DESTROY:
            if (self->dlg_alive_) self->dlg_alive_->store(false);
            KillTimer(h, TIMER_PREVIEW_HIDE);
            self->destroyPreviewWindow();
            self->cleanupThemeResources();
            self->dlg_ = nullptr;
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
};
