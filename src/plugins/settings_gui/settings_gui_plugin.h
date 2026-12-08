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

    int active_tab_ = 0; // 0: General, 1: Themes & Look, 2: Layout & UI, 3: Quick-Dock, 4: Icons, 5: Search & Rules, 6: AI & Clipboard
    std::wstring status_msg_;

    // Live draft config synced with controls & live preview (committed on Save & Apply)
    AppConfig draft_;

    // Live model dropdown fetch state
    std::shared_ptr<std::atomic<bool>> dlg_alive_;
    std::mutex models_mtx_;
    std::vector<std::wstring> fetched_models_;
    std::wstring fetched_model_status_;
    bool models_loaded_once_ = false;
    bool models_loading_ = false;

    // App Icon Studio state (Tab 4)
    std::vector<LineIcons::CachedAppInfo> studio_apps_;
    int studio_selected_ = -1;

    static constexpr int WIN_W = 920;
    static constexpr int WIN_H = 680;
    static constexpr int SIDEBAR_W = 186;
    static constexpr int FOOTER_H = 56;
    static constexpr UINT_PTR TIMER_PREVIEW_HIDE = 10;
    static constexpr UINT WM_MODELS_LOADED = WM_APP + 20;
    bool is_dragging_slider_ = false;

    enum {
        // Tab 0: General & Motion
        IDC_HOTKEY = 401,
        IDC_MAXRES,
        IDC_STARTUP,
        IDC_UNHIDE,
        IDC_ANIM,
        IDC_SLD_ANIMSPEED,
        IDC_VAL_ANIMSPEED,
        IDC_ANIM_FADE,
        IDC_ANIM_HEIGHT,
        IDC_ANIM_SEL,
        IDC_ANIM_SCROLL,

        // Tab 1: Themes & Look
        IDC_THEME_BASE = 430, // 430..437 (8 built-in themes)
        IDC_SLD_WIDTH = 445,
        IDC_SLD_HDR_H,
        IDC_SLD_ROW_H,
        IDC_SLD_ROWGAP,
        IDC_SLD_RADIUS,
        IDC_SLD_ITEMRAD,
        IDC_SLD_OPACITY,
        IDC_SLD_YPOS,
        IDC_SLD_FONTSIZE,
        IDC_VAL_WIDTH,
        IDC_VAL_HDR_H,
        IDC_VAL_ROW_H,
        IDC_VAL_ROWGAP,
        IDC_VAL_RADIUS,
        IDC_VAL_ITEMRAD,
        IDC_VAL_OPACITY,
        IDC_VAL_YPOS,
        IDC_VAL_FONTSIZE,
        IDC_FONT_FAMILY,
        IDC_BLUR,
        IDC_BORDER_OFF,
        IDC_BORDER_SUBTLE,
        IDC_BORDER_ACCENT,
        IDC_PAD_COMPACT,
        IDC_PAD_BALANCED,
        IDC_PAD_SPACIOUS,
        IDC_BGCOLOR,
        IDC_ACCENT,
        IDC_CUSTOM_TXT_CHK,
        IDC_TXTCOLOR,
        IDC_SHOW_PREVIEW_1,

        // Tab 2: Layout & UI
        IDC_STYLE_ZEN = 500,
        IDC_STYLE_DOCK,
        IDC_SEARCH_TOP,
        IDC_SEARCH_BOT,
        IDC_CAT_FLAT,
        IDC_CAT_GROUP,
        IDC_DIV_NONE,
        IDC_DIV_SUBTLE,
        IDC_DIV_FULL,
        IDC_SEL_PILL,
        IDC_SEL_TINT,
        IDC_SEL_OUTLINE,
        IDC_SEL_STRIPE,
        IDC_SEL_GLOW,
        IDC_CHIP_SOLID,
        IDC_CHIP_SOFT,
        IDC_CHIP_OUTLINE,
        IDC_CHIP_TEXT,
        IDC_CARET_THIN,
        IDC_CARET_MED,
        IDC_CARET_UNDER,
        IDC_CARET_BLOCK,
        IDC_CARET_BLINK,
        IDC_SHOW_PLACEHOLDER,
        IDC_PLACEHOLDER_TXT,
        IDC_SHOW_GEAR,
        IDC_SHOW_SEARCH_ICON,
        IDC_CHIP_REPLACES_ICON,
        IDC_HIGHLIGHT_MATCHES,
        IDC_SHOW_SUBTITLES,
        IDC_SHOW_TYPELABELS,
        IDC_SHOW_ARROW,
        IDC_SHOW_QUICKNUMS,
        IDC_SHOW_PREVIEW_2,

        // Tab 3: Quick-Dock
        IDC_DOCK_ENABLE = 560,
        IDC_DOCK_PILL,
        IDC_DOCK_GHOST,
        IDC_DOCK_ICONONLY,
        IDC_DOCK_BELOW,
        IDC_DOCK_ABOVE,
        IDC_DOCK_ADD_ASK,
        IDC_DOCK_ADD_CB,
        IDC_DOCK_ADD_CALC,
        IDC_DOCK_ADD_SET,
        IDC_DOCK_ADD_LOCK,
        IDC_DOCK_ADD_TERM,
        IDC_DOCK_ADD_EDGE,
        IDC_DOCK_EDIT,
        IDC_DOCK_RESET,

        // Tab 4: Icons (App Icon Studio)
        IDC_ICON_MODE_BRAND = 600,
        IDC_ICON_MODE_GEN,
        IDC_ICON_MODE_SIL,
        IDC_ICON_MODE_HIDE,
        IDC_ICON_TINT_MONO,
        IDC_ICON_TINT_ACC,
        IDC_SLD_ICONSZ,
        IDC_VAL_ICONSZ,
        IDC_ICON_SEARCH,
        IDC_ICON_FIND_BTN,
        IDC_ICON_CACHED_BTN,
        IDC_ICON_CLEAR_BTN,
        IDC_ICON_LIST,
        IDC_ICON_RETRY_BTN,
        IDC_ICON_PRESET_0,
        IDC_ICON_PRESET_1,
        IDC_ICON_PRESET_2,
        IDC_ICON_PRESET_3,
        IDC_ICON_PRESET_4,

        // Tab 5: Search & Rules
        IDC_FOLDERS = 640,
        IDC_ADD_FOLDER,
        IDC_BANGS,
        IDC_CMDS,

        // Tab 6: AI & Clipboard
        IDC_API_KEY = 660,
        IDC_API_STATUS,
        IDC_CLEAR_KEY,
        IDC_AI_MODEL,
        IDC_REFRESH_MODELS,
        IDC_MODEL_STATUS,
        IDC_AI_POS_BOT,
        IDC_AI_POS_TOP,
        IDC_CHAT_PILL,
        IDC_CHAT_HAIRLINE,
        IDC_CHAT_INDENT,
        IDC_CODE_RECESSED,
        IDC_CODE_OUTLINE,
        IDC_SCROLL_THIN,
        IDC_SCROLL_AUTO,
        IDC_SCROLL_HIDE,
        IDC_SPACE_COMPACT,
        IDC_SPACE_COMFY,
        IDC_SPACE_AIRY,
        IDC_CHAT_SHOW_MODEL,
        IDC_SLD_CHATH,
        IDC_VAL_CHATH,
        IDC_OPEN_HISTORY,
        IDC_CLEAR_HISTORY,
        IDC_CB_ENABLE,
        IDC_CB_PERSIST,
        IDC_CB_MAX,
        IDC_CB_CLEAR,

        // Footer
        IDC_SAVE = 720,
        IDC_OPEN_INI,
        IDC_RESET
    };

    struct TabControl {
        int tab;
        HWND hwnd;
    };
    std::vector<TabControl> tab_controls_;
    RECT nav_rects_[7]{};
    RECT icon_preview_box_{};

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

    static std::wstring getClipboardPath() {
        return (std::filesystem::path(AppConfig::getExeDir()) / L"clipboard_history.dat").wstring();
    }

    static COLORREF shadeColor(COLORREF c, int delta) {
        int r = std::clamp((int)GetRValue(c) + delta, 0, 255);
        int g = std::clamp((int)GetGValue(c) + delta, 0, 255);
        int b = std::clamp((int)GetBValue(c) + delta, 0, 255);
        return RGB(r, g, b);
    }

    static void addRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
        if (w <= 0.5f || h <= 0.5f) return;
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

    // ==================== APP ICON STUDIO HELPERS ====================
    void populateIconList(HWND h, const std::wstring& searchQuery) {
        studio_apps_.clear();
        studio_selected_ = -1;

        std::wstring q = AppConfig::trim(searchQuery);
        if (q.empty()) {
            studio_apps_ = LineIcons::AppIconCache::instance().listCachedApps();
            for (auto& app : studio_apps_) {
                auto it = draft_.icon_presets.find(app.key);
                if (it != draft_.icon_presets.end()) app.preset = it->second;
            }
        } else if (ctx_ && ctx_->plugins) {
            std::vector<SearchResult> found;
            for (auto& p : *ctx_->plugins) {
                p->query(q, std::nullopt, found);
            }
            std::set<std::wstring> seen;
            for (const auto& r : found) {
                if (toLower(r.category) != L"apps" || r.shell_path.empty()) continue;
                std::wstring key = LineIcons::AppIconCache::instance().makeAppKey(r.shell_path, r.title);
                if (!seen.insert(key).second) continue;
                int preset = 0;
                auto it = draft_.icon_presets.find(key);
                if (it != draft_.icon_presets.end()) preset = it->second;
                studio_apps_.push_back({ key, r.title, r.shell_path, preset });
                if (studio_apps_.size() >= 40) break;
            }
        }

        HWND lb = GetDlgItem(h, IDC_ICON_LIST);
        if (!lb) return;
        SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (const auto& app : studio_apps_) {
            std::wstring row = app.title + L"  [" + LineIcons::AppIconCache::presetName(app.preset) + L"]";
            SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)row.c_str());
        }
        if (!studio_apps_.empty()) {
            studio_selected_ = 0;
            SendMessageW(lb, LB_SETCURSEL, 0, 0);
        }
        InvalidateRect(h, nullptr, FALSE);
    }

    void applyStudioAppPreset(HWND h, int newPreset) {
        if (studio_selected_ < 0 || studio_selected_ >= (int)studio_apps_.size()) {
            status_msg_ = L"Select an app in the list first (or search for an app name).";
            InvalidateRect(h, nullptr, TRUE);
            return;
        }
        auto& app = studio_apps_[studio_selected_];
        app.preset = std::clamp(newPreset, 0, 4);
        LineIcons::AppIconCache::instance().retryAppIcon(app.title, app.shell_path, app.preset);

        draft_.icon_presets[app.key] = app.preset;
        ctx_->config->icon_presets[app.key] = app.preset;
        ctx_->config->save();

        HWND lb = GetDlgItem(h, IDC_ICON_LIST);
        if (lb) {
            std::wstring row = app.title + L"  [" + LineIcons::AppIconCache::presetName(app.preset) + L"]";
            SendMessageW(lb, LB_DELETESTRING, (WPARAM)studio_selected_, 0);
            SendMessageW(lb, LB_INSERTSTRING, (WPARAM)studio_selected_, (LPARAM)row.c_str());
            SendMessageW(lb, LB_SETCURSEL, (WPARAM)studio_selected_, 0);
        }

        status_msg_ = L"Updated icon for " + app.title + L" -> " + LineIcons::AppIconCache::presetName(app.preset);
        InvalidateRect(h, nullptr, TRUE);
    }

    void initThemeResources() {
        cleanupThemeResources();
        COLORREF bg = draft_.bg_color;
        bool light = draft_.isLightTheme();
        br_bg_ = CreateSolidBrush(bg);
        br_surface_ = CreateSolidBrush(shadeColor(bg, light ? -8 : 10));
        br_input_ = CreateSolidBrush(shadeColor(bg, light ? -12 : 18));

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

    // ==================== LIVE PALETTE PREVIEW WINDOW ====================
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
            0, 0, draft_.win_width, draft_.header_height,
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

    void syncDraftFromControls(HWND h) {
        if (!h) return;
        draft_.anim_speed = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_ANIMSPEED), TBM_GETPOS, 0, 0), 1, 10);
        draft_.win_width = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_WIDTH), TBM_GETPOS, 0, 0), 450, 1000);
        draft_.header_height = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_HDR_H), TBM_GETPOS, 0, 0), 42, 80);
        draft_.row_height = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_ROW_H), TBM_GETPOS, 0, 0), 34, 64);
        draft_.row_gap = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_ROWGAP), TBM_GETPOS, 0, 0), 0, 8);
        draft_.corner_radius = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_RADIUS), TBM_GETPOS, 0, 0), 0, 24);
        draft_.item_radius = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_ITEMRAD), TBM_GETPOS, 0, 0), 0, 18);
        draft_.opacity = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_OPACITY), TBM_GETPOS, 0, 0), 140, 255);
        draft_.y_offset_percent = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_YPOS), TBM_GETPOS, 0, 0), 5, 45);
        draft_.font_size = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_FONTSIZE), TBM_GETPOS, 0, 0), 12, 22);
        draft_.icon_size = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_ICONSZ), TBM_GETPOS, 0, 0), 12, 22);
        draft_.chat_max_height_pct = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_CHATH), TBM_GETPOS, 0, 0), 35, 80);

        draft_.glass_blur = (SendMessageW(GetDlgItem(h, IDC_BLUR), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.bg_color = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_BGCOLOR)), draft_.bg_color);
        draft_.accent_color = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_ACCENT)), draft_.accent_color);
        draft_.custom_text_color_enabled = (SendMessageW(GetDlgItem(h, IDC_CUSTOM_TXT_CHK), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.text_color = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_TXTCOLOR)), draft_.text_color);

        HWND ffCombo = GetDlgItem(h, IDC_FONT_FAMILY);
        if (ffCombo) {
            int sel = (int)SendMessageW(ffCombo, CB_GETCURSEL, 0, 0);
            if (sel >= 0) {
                wchar_t buf[128]{};
                if (SendMessageW(ffCombo, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)buf) != CB_ERR) {
                    std::wstring picked = AppConfig::trim(buf);
                    if (!picked.empty()) draft_.font_family = picked;
                }
            } else {
                std::wstring ff = AppConfig::trim(getEditText(ffCombo));
                if (!ff.empty()) draft_.font_family = ff;
            }
        }

        draft_.caret_blink = (SendMessageW(GetDlgItem(h, IDC_CARET_BLINK), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.show_placeholder = (SendMessageW(GetDlgItem(h, IDC_SHOW_PLACEHOLDER), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.placeholder_text = getEditText(GetDlgItem(h, IDC_PLACEHOLDER_TXT));
        draft_.show_settings_icon = (SendMessageW(GetDlgItem(h, IDC_SHOW_GEAR), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.show_search_icon = (SendMessageW(GetDlgItem(h, IDC_SHOW_SEARCH_ICON), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.chip_replaces_search_icon = (SendMessageW(GetDlgItem(h, IDC_CHIP_REPLACES_ICON), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.highlight_matches = (SendMessageW(GetDlgItem(h, IDC_HIGHLIGHT_MATCHES), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.show_subtitles = (SendMessageW(GetDlgItem(h, IDC_SHOW_SUBTITLES), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.show_type_labels = (SendMessageW(GetDlgItem(h, IDC_SHOW_TYPELABELS), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.show_selection_arrow = (SendMessageW(GetDlgItem(h, IDC_SHOW_ARROW), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.show_quick_numbers = (SendMessageW(GetDlgItem(h, IDC_SHOW_QUICKNUMS), BM_GETCHECK, 0, 0) == BST_CHECKED);

        SetWindowTextW(GetDlgItem(h, IDC_VAL_ANIMSPEED), (std::to_wstring(draft_.anim_speed) + L" / 10").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_WIDTH), (std::to_wstring(draft_.win_width) + L" px").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_HDR_H), (std::to_wstring(draft_.header_height) + L" px").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_ROW_H), (std::to_wstring(draft_.row_height) + L" px").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_ROWGAP), (std::to_wstring(draft_.row_gap) + L" px").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_RADIUS), (std::to_wstring(draft_.corner_radius) + L" px").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_ITEMRAD), (std::to_wstring(draft_.item_radius) + L" px").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_OPACITY), std::to_wstring(draft_.opacity).c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_YPOS), (std::to_wstring(draft_.y_offset_percent) + L"%").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_FONTSIZE), (std::to_wstring(draft_.font_size) + L" px").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_ICONSZ), (std::to_wstring(draft_.icon_size) + L" px").c_str());
        SetWindowTextW(GetDlgItem(h, IDC_VAL_CHATH), (std::to_wstring(draft_.chat_max_height_pct) + L"%").c_str());
    }

    void showLivePreview(HWND h, int autoHideMs = 0) {
        syncDraftFromControls(h);
        ensurePreviewWindow();
        if (!preview_hwnd_) return;

        int dockExtra = (draft_.launcher_style == 1) ? 46 : 0;
        int catExtra = draft_.categorize_results ? 48 : 0;
        int rowStep = draft_.row_height + draft_.row_gap;
        int totalH = draft_.header_height + dockExtra + catExtra + (rowStep * 3) + 24;

        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int x = (sx - draft_.win_width) / 2;
        int y = (sy * draft_.y_offset_percent) / 100;

        ShellUtils::enableGlassEffect(preview_hwnd_, draft_.glass_blur, draft_.corner_radius, draft_.bg_color);
        ShellUtils::clearRoundedRegion(preview_hwnd_);
        SetLayeredWindowAttributes(preview_hwnd_, RGB(1, 0, 1), (BYTE)draft_.opacity, LWA_COLORKEY | LWA_ALPHA);
        SetWindowPos(preview_hwnd_, HWND_TOPMOST, x, y, draft_.win_width, totalH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(preview_hwnd_, nullptr, FALSE);
        UpdateWindow(preview_hwnd_);

        if (autoHideMs > 0) {
            SetTimer(h, TIMER_PREVIEW_HIDE, autoHideMs, nullptr);
        }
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

            bool light = draft_.isLightTheme();
            COLORREF fgCol = draft_.effectiveTextColor();
            COLORREF mutCol = draft_.effectiveMutedColor();
            BYTE bgR = GetRValue(draft_.bg_color), bgG = GetGValue(draft_.bg_color), bgB = GetBValue(draft_.bg_color);
            BYTE acR = GetRValue(draft_.accent_color), acG = GetGValue(draft_.accent_color), acB = GetBValue(draft_.accent_color);

            Gdiplus::SolidBrush keyBrush(Gdiplus::Color(255, 1, 0, 1));
            g.FillRectangle(&keyBrush, 0, 0, w, hh);

            Gdiplus::GraphicsPath borderPath;
            addRoundedRect(borderPath, 0.5f, 0.5f, (float)w - 1.5f, (float)hh - 1.5f, (float)draft_.corner_radius);
            Gdiplus::SolidBrush bgBrush(Gdiplus::Color(255, bgR, bgG, bgB));
            g.FillPath(&bgBrush, &borderPath);

            if (draft_.border_style == 1) {
                Gdiplus::Pen borderPen(Gdiplus::Color(light ? 38 : 55, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                g.DrawPath(&borderPen, &borderPath);
            } else if (draft_.border_style == 2) {
                Gdiplus::Pen borderPen(Gdiplus::Color(115, acR, acG, acB), 1.2f);
                g.DrawPath(&borderPen, &borderPath);
            }

            std::wstring face = draft_.font_family.empty() ? L"Segoe UI" : draft_.font_family;
            Gdiplus::FontFamily reqFam(face.c_str());
            Gdiplus::FontFamily fallbackFam(L"Segoe UI");
            const Gdiplus::FontFamily* pFam = reqFam.IsAvailable() ? &reqFam : &fallbackFam;

            float fInput = (float)draft_.font_size;
            float fTitle = std::max(12.0f, fInput - 1.5f);
            Gdiplus::Font inputFont(pFam, fInput, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font titleFont(pFam, fTitle, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font metaFont(pFam, 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font catFont(pFam, 10.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font dockFont(pFam, 12.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

            Gdiplus::SolidBrush fgBr(Gdiplus::Color(255, GetRValue(fgCol), GetGValue(fgCol), GetBValue(fgCol)));
            Gdiplus::SolidBrush mutBr(Gdiplus::Color(255, GetRValue(mutCol), GetGValue(mutCol), GetBValue(mutCol)));

            int pad = (draft_.padding_mode == 0) ? 8 : (draft_.padding_mode == 2 ? 18 : 12);
            int hdrH = draft_.header_height;
            int hdrTopY = (draft_.search_box_pos == 1) ? std::max(0, hh - hdrH) : 0;
            float midY = (float)hdrTopY + hdrH * 0.5f;
            float textY = midY - (fInput * 0.68f);

            float cursorX = draft_.show_search_icon ? 50.0f : (float)(pad + 10);
            if (draft_.show_search_icon) {
                LineIcons::draw(g, LineIcons::IconKind::Search, 20.0f, midY - 9.0f, 18.0f,
                    Gdiplus::Color(235, acR, acG, acB), 1.7f);
            }
            std::wstring hdrText = draft_.show_placeholder ? draft_.placeholder_text : L"Live Preview";
            g.DrawString(hdrText.c_str(), -1, &inputFont, Gdiplus::PointF(cursorX, textY), &fgBr);
            if (draft_.show_settings_icon) {
                LineIcons::draw(g, LineIcons::IconKind::Gear, (float)w - 37.0f, midY - 8.5f, 17.0f,
                    Gdiplus::Color(200, GetRValue(mutCol), GetGValue(mutCol), GetBValue(mutCol)), 1.4f);
            }

            if (draft_.header_divider > 0) {
                float divY = (draft_.search_box_pos == 1) ? (float)hdrTopY : (float)hdrH;
                float inset = (draft_.header_divider == 2) ? 0.0f : (float)(pad + 4);
                Gdiplus::Pen divPen(Gdiplus::Color(light ? 26 : 24, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                g.DrawLine(&divPen, inset, divY, (float)w - inset, divY);
            }

            float y = (draft_.search_box_pos == 1) ? 10.0f : ((float)hdrH + 10.0f);

            if (draft_.launcher_style == 1) {
                const wchar_t* dLabels[4] = { L"Ask AI", L"Clipboard", L"Settings", L"Lock PC" };
                const LineIcons::IconKind dIcons[4] = {
                    LineIcons::IconKind::Sparkles, LineIcons::IconKind::Clipboard,
                    LineIcons::IconKind::Gear, LineIcons::IconKind::Lock
                };
                float dx = (float)(pad + 4);
                for (int i = 0; i < 4; ++i) {
                    bool iconOnly = (draft_.dock_style == 2);
                    float cw = 34.0f;
                    if (!iconOnly) {
                        Gdiplus::RectF lb;
                        g.MeasureString(dLabels[i], -1, &dockFont, Gdiplus::PointF(0, 0), &lb);
                        cw = std::round(lb.Width) + 38.0f;
                    }
                    if (dx + cw > (float)w - (float)(pad + 4)) break;
                    if (draft_.dock_style != 1) {
                        Gdiplus::GraphicsPath cp;
                        addRoundedRect(cp, dx, y, cw, 30.0f, 15.0f);
                        Gdiplus::SolidBrush cBg(i == 0 ? Gdiplus::Color(55, acR, acG, acB)
                            : Gdiplus::Color(14, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255));
                        Gdiplus::Pen cPen(i == 0 ? Gdiplus::Color(115, acR, acG, acB)
                            : Gdiplus::Color(28, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                        g.FillPath(&cBg, &cp);
                        g.DrawPath(&cPen, &cp);
                    }
                    LineIcons::draw(g, dIcons[i], iconOnly ? dx + 9.5f : dx + 11.0f, y + 8.0f, 14.0f,
                        i == 0 ? Gdiplus::Color(255, acR, acG, acB)
                               : Gdiplus::Color(210, GetRValue(mutCol), GetGValue(mutCol), GetBValue(mutCol)), 1.4f);
                    if (!iconOnly) {
                        Gdiplus::StringFormat dSf;
                        dSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                        g.DrawString(dLabels[i], -1, &dockFont, Gdiplus::RectF(dx + 29.0f, y, cw - 34.0f, 30.0f), &dSf, &fgBr);
                    }
                    dx += cw + 8.0f;
                }
                y += 42.0f;
            }

            const wchar_t* titles[3] = { L"Microsoft Edge", L"Visual Studio Code", L"Desktop Notes.txt" };
            const wchar_t* cats[3]   = { L"Apps", L"Apps", L"Files" };
            const wchar_t* types[3]  = { L"App", L"App", L"File" };
            const LineIcons::IconKind icons[3] = {
                LineIcons::IconKind::BrandEdge, LineIcons::IconKind::BrandVSCode, LineIcons::IconKind::FileText
            };

            Gdiplus::StringFormat leftSf;
            leftSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            Gdiplus::StringFormat rightSf;
            rightSf.SetAlignment(Gdiplus::StringAlignmentFar);
            rightSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);

            int rowH = draft_.row_height;
            float pillRad = std::min((float)draft_.item_radius, (float)rowH * 0.45f);
            float icSz = (float)draft_.icon_size;
            std::wstring lastCat;

            for (int i = 0; i < 3; ++i) {
                if (draft_.categorize_results && lastCat != cats[i]) {
                    std::wstring cu = cats[i];
                    for (auto& c : cu) c = (wchar_t)towupper(c);
                    g.DrawString(cu.c_str(), -1, &catFont, Gdiplus::PointF((float)(pad + 10), y + 2.0f), &mutBr);
                    y += 22.0f;
                    lastCat = cats[i];
                }

                Gdiplus::RectF rowBox((float)pad, y, (float)(w - pad * 2), (float)rowH);
                bool sel = (i == 0);
                if (sel) {
                    Gdiplus::GraphicsPath sp;
                    addRoundedRect(sp, rowBox.X, rowBox.Y, rowBox.Width, rowBox.Height, pillRad);
                    if (draft_.selection_style == 0) {
                        Gdiplus::SolidBrush sb(Gdiplus::Color(48, acR, acG, acB));
                        Gdiplus::Pen spen(Gdiplus::Color(95, acR, acG, acB), 1.0f);
                        g.FillPath(&sb, &sp); g.DrawPath(&spen, &sp);
                    } else if (draft_.selection_style == 1) {
                        Gdiplus::SolidBrush sb(Gdiplus::Color(36, acR, acG, acB));
                        g.FillPath(&sb, &sp);
                    } else if (draft_.selection_style == 2) {
                        Gdiplus::Pen spen(Gdiplus::Color(145, acR, acG, acB), 1.2f);
                        g.DrawPath(&spen, &sp);
                    } else if (draft_.selection_style == 3) {
                        Gdiplus::SolidBrush sb(Gdiplus::Color(240, acR, acG, acB));
                        g.FillRectangle(&sb, rowBox.X + 2.0f, rowBox.Y + 6.0f, 3.5f, rowBox.Height - 12.0f);
                    }
                }

                float lx = rowBox.X + 12.0f;
                if (draft_.show_quick_numbers) {
                    std::wstring ns = std::to_wstring(i + 1);
                    g.DrawString(ns.c_str(), -1, &metaFont, Gdiplus::RectF(lx, rowBox.Y, 16.0f, rowBox.Height), &rightSf, &mutBr);
                    lx += 20.0f;
                }
                if (draft_.icon_mode != 3) {
                    LineIcons::IconKind ik = (draft_.icon_mode == 1 && i < 2) ? LineIcons::IconKind::App : icons[i];
                    Gdiplus::Color icCol = (draft_.icon_tint == 1)
                        ? Gdiplus::Color(255, acR, acG, acB)
                        : (sel ? Gdiplus::Color(255, GetRValue(fgCol), GetGValue(fgCol), GetBValue(fgCol))
                               : Gdiplus::Color(200, GetRValue(mutCol), GetGValue(mutCol), GetBValue(mutCol)));
                    LineIcons::draw(g, ik, lx, rowBox.Y + ((float)rowH - icSz) * 0.5f, icSz, icCol, 1.45f);
                    lx += icSz + 12.0f;
                }

                g.DrawString(titles[i], -1, &titleFont,
                    Gdiplus::RectF(lx, rowBox.Y, rowBox.Width - 130.0f, rowBox.Height), &leftSf, &fgBr);

                float rm = (sel && draft_.show_selection_arrow) ? 32.0f : 12.0f;
                if (sel && draft_.show_selection_arrow) {
                    LineIcons::draw(g, LineIcons::IconKind::ArrowRight,
                        rowBox.X + rowBox.Width - 26.0f, rowBox.Y + ((float)rowH - 13.0f) * 0.5f,
                        13.0f, Gdiplus::Color(225, acR, acG, acB), 1.5f);
                }
                if (draft_.show_type_labels) {
                    g.DrawString(types[i], -1, &metaFont,
                        Gdiplus::RectF(rowBox.X + rowBox.Width - rm - 72.0f, rowBox.Y, 72.0f, rowBox.Height),
                        &rightSf, &mutBr);
                }
                y += (float)(rowH + draft_.row_gap);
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

        draft_ = *ctx_->config;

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
        int y = std::max(40, (sy - WIN_H) / 2 + 20);

        dlg_alive_ = std::make_shared<std::atomic<bool>>(true);
        models_loaded_once_ = false;
        models_loading_ = false;

        dlg_ = CreateWindowExW(0, wc.lpszClassName, L"QuickPalette Settings",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
            x, y, WIN_W, WIN_H,
            nullptr, nullptr, wc.hInstance, this);

        BOOL dark = draft_.isLightTheme() ? FALSE : TRUE;
        DwmSetWindowAttribute(dlg_, 20, &dark, sizeof(dark));
        int corner = 2;
        DwmSetWindowAttribute(dlg_, 33, &corner, sizeof(corner));

        ShowWindow(dlg_, SW_SHOW);
        UpdateWindow(dlg_);
    }

    void switchTab(int tab) {
        active_tab_ = std::clamp(tab, 0, 6);
        for (const auto& tc : tab_controls_) {
            ShowWindow(tc.hwnd, (tc.tab == active_tab_) ? SW_SHOW : SW_HIDE);
        }
        if (active_tab_ != 1 && active_tab_ != 2) hidePreviewWindow();
        if (active_tab_ == 4) populateIconList(dlg_, getEditText(GetDlgItem(dlg_, IDC_ICON_SEARCH)));
        if (active_tab_ == 6 && !models_loaded_once_ && !ctx_->config->gemini_api_key.empty()) {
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

        auto setChk = [&](HWND c, bool v) {
            SendMessageW(c, BM_SETCHECK, v ? BST_CHECKED : BST_UNCHECKED, 0);
        };

        auto addColSlider = [&](int tab, int colX, int y, const wchar_t* lbl,
                                int minV, int maxV, int curV, int sldId, int valId) {
            addCtrl(tab, L"STATIC", lbl, 0, colX, y + 3, 108, 20, 0);
            HWND sld = addCtrl(tab, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS, colX + 110, y, 150, 24, sldId);
            SendMessageW(sld, TBM_SETRANGE, TRUE, MAKELONG(minV, maxV));
            SendMessageW(sld, TBM_SETPOS, TRUE, curV);
            addCtrl(tab, L"STATIC", std::to_wstring(curV).c_str(), SS_RIGHT, colX + 262, y + 3, 54, 20, valId, true);
        };

        int cx = SIDEBAR_W + 24;
        int cw = cliW - SIDEBAR_W - 48;

        // ==================== TAB 0: GENERAL & MOTION ====================
        addCtrl(0, L"STATIC", L"Global Hotkey (e.g. Ctrl+Space, Alt+Space, Win+Q):", 0, cx, 62, 340, 20, 0);
        addCtrl(0, L"EDIT", draft_.hotkey.c_str(), WS_BORDER | ES_AUTOHSCROLL, cx, 86, 230, 26, IDC_HOTKEY);

        addCtrl(0, L"STATIC", L"Max Visible Results (3 - 15):", 0, cx + 310, 62, 220, 20, 0);
        addCtrl(0, L"EDIT", std::to_wstring(draft_.max_results).c_str(), WS_BORDER | ES_NUMBER, cx + 310, 86, 80, 26, IDC_MAXRES);

        setChk(addCtrl(0, L"BUTTON", L"Run silently at Windows Startup (0 boot lag)", BS_AUTOCHECKBOX, cx, 128, 360, 24, IDC_STARTUP), draft_.run_at_startup);
        addCtrl(0, L"BUTTON", L"Unhide All Hidden Items", BS_OWNERDRAW, cx, 162, 195, 32, IDC_UNHIDE);

        addCtrl(0, L"STATIC", L"Motion & Animation Controls:", 0, cx, 214, 300, 20, 0);
        setChk(addCtrl(0, L"BUTTON", L"Enable smooth animations (master toggle)", BS_AUTOCHECKBOX, cx, 240, 340, 24, IDC_ANIM), draft_.animations);

        addCtrl(0, L"STATIC", L"Animation Speed:", 0, cx, 276, 130, 20, 0);
        HWND sldSpd = addCtrl(0, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS, cx + 135, 272, 250, 24, IDC_SLD_ANIMSPEED);
        SendMessageW(sldSpd, TBM_SETRANGE, TRUE, MAKELONG(1, 10));
        SendMessageW(sldSpd, TBM_SETPOS, TRUE, draft_.anim_speed);
        addCtrl(0, L"STATIC", L"6 / 10", SS_RIGHT, cx + 392, 276, 65, 20, IDC_VAL_ANIMSPEED, true);

        setChk(addCtrl(0, L"BUTTON", L"Window Fade-In", BS_AUTOCHECKBOX, cx, 312, 220, 24, IDC_ANIM_FADE), draft_.anim_fade);
        setChk(addCtrl(0, L"BUTTON", L"Smooth Height Rollout", BS_AUTOCHECKBOX, cx + 260, 312, 240, 24, IDC_ANIM_HEIGHT), draft_.anim_height);
        setChk(addCtrl(0, L"BUTTON", L"Sliding Selection Pill", BS_AUTOCHECKBOX, cx, 342, 220, 24, IDC_ANIM_SEL), draft_.anim_selection);
        setChk(addCtrl(0, L"BUTTON", L"Smooth Eased Chat Scroll", BS_AUTOCHECKBOX, cx + 260, 342, 240, 24, IDC_ANIM_SCROLL), draft_.anim_scroll);

        addCtrl(0, L"STATIC",
            L"Tip: Press Ctrl+, (Comma) anytime inside QuickPalette to open Settings,\r\n"
            L"even if you choose to hide the gear icon from the search bar.",
            0, cx, 396, cw, 40, 0);

        // ==================== TAB 1: THEMES & LOOK ====================
        addCtrl(1, L"STATIC", L"Built-in Minimalist Themes (click any card to preview):", 0, cx, 54, cw, 18, 0);
        const auto& themes = AppConfig::getBuiltInThemes();
        for (int i = 0; i < (int)themes.size() && i < 8; ++i) {
            int col = i % 4;
            int row = i / 4;
            addCtrl(1, L"BUTTON", themes[i].name, BS_OWNERDRAW,
                cx + col * 168, 76 + row * 46, 160, 38, IDC_THEME_BASE + i);
        }

        int rCol = cx + 340;
        addColSlider(1, cx,   176, L"Width:",        450, 1000, draft_.win_width,        IDC_SLD_WIDTH,   IDC_VAL_WIDTH);
        addColSlider(1, cx,   206, L"Bar Height:",    42,   80, draft_.header_height,    IDC_SLD_HDR_H,   IDC_VAL_HDR_H);
        addColSlider(1, cx,   236, L"Row Height:",    34,   64, draft_.row_height,       IDC_SLD_ROW_H,   IDC_VAL_ROW_H);
        addColSlider(1, cx,   266, L"Row Gap:",        0,    8, draft_.row_gap,          IDC_SLD_ROWGAP,  IDC_VAL_ROWGAP);

        addColSlider(1, rCol, 176, L"Corner Rad:",     0,   24, draft_.corner_radius,    IDC_SLD_RADIUS,  IDC_VAL_RADIUS);
        addColSlider(1, rCol, 206, L"Pill Rad:",       0,   18, draft_.item_radius,      IDC_SLD_ITEMRAD, IDC_VAL_ITEMRAD);
        addColSlider(1, rCol, 236, L"Opacity:",      140,  255, draft_.opacity,          IDC_SLD_OPACITY, IDC_VAL_OPACITY);
        addColSlider(1, rCol, 266, L"Screen Y %:",     5,   45, draft_.y_offset_percent, IDC_SLD_YPOS,    IDC_VAL_YPOS);

        addCtrl(1, L"STATIC", L"Font Family:", 0, cx, 306, 86, 20, 0);
        HWND ffCombo = addCtrl(1, L"COMBOBOX", L"", CBS_DROPDOWN | WS_VSCROLL, cx + 90, 302, 185, 160, IDC_FONT_FAMILY);
        const wchar_t* fonts[4] = { L"Segoe UI", L"Segoe UI Variable", L"Consolas", L"Cascadia Mono" };
        for (const wchar_t* f : fonts) SendMessageW(ffCombo, CB_ADDSTRING, 0, (LPARAM)f);
        SetWindowTextW(ffCombo, draft_.font_family.c_str());

        addColSlider(1, rCol, 304, L"Font Size:", 12, 22, draft_.font_size, IDC_SLD_FONTSIZE, IDC_VAL_FONTSIZE);

        setChk(addCtrl(1, L"BUTTON", L"Glass Blur Effect", BS_AUTOCHECKBOX, cx, 344, 155, 24, IDC_BLUR), draft_.glass_blur);
        addCtrl(1, L"STATIC", L"Border:", 0, cx + 185, 346, 54, 20, 0);
        addCtrl(1, L"BUTTON", L"Off",    BS_OWNERDRAW, cx + 244, 342, 74, 28, IDC_BORDER_OFF);
        addCtrl(1, L"BUTTON", L"Subtle", BS_OWNERDRAW, cx + 324, 342, 74, 28, IDC_BORDER_SUBTLE);
        addCtrl(1, L"BUTTON", L"Accent", BS_OWNERDRAW, cx + 404, 342, 74, 28, IDC_BORDER_ACCENT);

        addCtrl(1, L"STATIC", L"Spacing:", 0, cx, 384, 70, 20, 0);
        addCtrl(1, L"BUTTON", L"Compact",  BS_OWNERDRAW, cx + 90,  380, 92, 28, IDC_PAD_COMPACT);
        addCtrl(1, L"BUTTON", L"Balanced", BS_OWNERDRAW, cx + 188, 380, 92, 28, IDC_PAD_BALANCED);
        addCtrl(1, L"BUTTON", L"Spacious", BS_OWNERDRAW, cx + 286, 380, 92, 28, IDC_PAD_SPACIOUS);

        addCtrl(1, L"STATIC", L"Background:", 0, cx, 426, 84, 20, 0);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(draft_.bg_color).c_str(), WS_BORDER, cx + 88, 422, 82, 26, IDC_BGCOLOR, true);

        addCtrl(1, L"STATIC", L"Accent:", 0, cx + 188, 426, 54, 20, 0);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(draft_.accent_color).c_str(), WS_BORDER, cx + 246, 422, 82, 26, IDC_ACCENT, true);

        setChk(addCtrl(1, L"BUTTON", L"Custom Text:", BS_AUTOCHECKBOX, cx + 346, 424, 114, 24, IDC_CUSTOM_TXT_CHK), draft_.custom_text_color_enabled);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(draft_.text_color).c_str(), WS_BORDER, cx + 464, 422, 82, 26, IDC_TXTCOLOR, true);

        addCtrl(1, L"BUTTON", L"Show Live Preview", BS_OWNERDRAW, cx, 474, 165, 32, IDC_SHOW_PREVIEW_1);

        // ==================== TAB 2: LAYOUT & UI ====================
        addCtrl(2, L"STATIC", L"Launcher:", 0, cx, 62, 80, 20, 0);
        addCtrl(2, L"BUTTON", L"Zen Flow",   BS_OWNERDRAW, cx + 96,  58, 108, 28, IDC_STYLE_ZEN);
        addCtrl(2, L"BUTTON", L"Quick-Dock", BS_OWNERDRAW, cx + 210, 58, 108, 28, IDC_STYLE_DOCK);

        addCtrl(2, L"STATIC", L"Search Box:", 0, cx + 345, 62, 84, 20, 0);
        addCtrl(2, L"BUTTON", L"Top",    BS_OWNERDRAW, cx + 434, 58, 100, 28, IDC_SEARCH_TOP);
        addCtrl(2, L"BUTTON", L"Bottom", BS_OWNERDRAW, cx + 540, 58, 100, 28, IDC_SEARCH_BOT);

        addCtrl(2, L"STATIC", L"Suggestions:", 0, cx, 100, 90, 20, 0);
        addCtrl(2, L"BUTTON", L"Flat Stream", BS_OWNERDRAW, cx + 96,  96, 108, 28, IDC_CAT_FLAT);
        addCtrl(2, L"BUTTON", L"Categorized", BS_OWNERDRAW, cx + 210, 96, 108, 28, IDC_CAT_GROUP);

        addCtrl(2, L"STATIC", L"Divider:", 0, cx + 345, 100, 65, 20, 0);
        addCtrl(2, L"BUTTON", L"None",   BS_OWNERDRAW, cx + 434, 96, 65, 28, IDC_DIV_NONE);
        addCtrl(2, L"BUTTON", L"Subtle", BS_OWNERDRAW, cx + 505, 96, 65, 28, IDC_DIV_SUBTLE);
        addCtrl(2, L"BUTTON", L"Full",   BS_OWNERDRAW, cx + 576, 96, 64, 28, IDC_DIV_FULL);

        addCtrl(2, L"STATIC", L"Selection:", 0, cx, 140, 86, 20, 0);
        addCtrl(2, L"BUTTON", L"Pill",    BS_OWNERDRAW, cx + 96,  136, 98, 28, IDC_SEL_PILL);
        addCtrl(2, L"BUTTON", L"Tint",    BS_OWNERDRAW, cx + 200, 136, 98, 28, IDC_SEL_TINT);
        addCtrl(2, L"BUTTON", L"Outline", BS_OWNERDRAW, cx + 304, 136, 98, 28, IDC_SEL_OUTLINE);
        addCtrl(2, L"BUTTON", L"Stripe",  BS_OWNERDRAW, cx + 408, 136, 98, 28, IDC_SEL_STRIPE);
        addCtrl(2, L"BUTTON", L"Glow",    BS_OWNERDRAW, cx + 512, 136, 98, 28, IDC_SEL_GLOW);

        addCtrl(2, L"STATIC", L"Chip Style:", 0, cx, 180, 86, 20, 0);
        addCtrl(2, L"BUTTON", L"Solid",   BS_OWNERDRAW, cx + 96,  176, 104, 28, IDC_CHIP_SOLID);
        addCtrl(2, L"BUTTON", L"Soft",    BS_OWNERDRAW, cx + 206, 176, 104, 28, IDC_CHIP_SOFT);
        addCtrl(2, L"BUTTON", L"Outline", BS_OWNERDRAW, cx + 316, 176, 104, 28, IDC_CHIP_OUTLINE);
        addCtrl(2, L"BUTTON", L"Text",    BS_OWNERDRAW, cx + 426, 176, 104, 28, IDC_CHIP_TEXT);

        addCtrl(2, L"STATIC", L"Caret Style:", 0, cx, 220, 86, 20, 0);
        addCtrl(2, L"BUTTON", L"Thin",   BS_OWNERDRAW, cx + 96,  216, 84, 28, IDC_CARET_THIN);
        addCtrl(2, L"BUTTON", L"Medium", BS_OWNERDRAW, cx + 186, 216, 84, 28, IDC_CARET_MED);
        addCtrl(2, L"BUTTON", L"Under",  BS_OWNERDRAW, cx + 276, 216, 84, 28, IDC_CARET_UNDER);
        addCtrl(2, L"BUTTON", L"Block",  BS_OWNERDRAW, cx + 366, 216, 84, 28, IDC_CARET_BLOCK);
        setChk(addCtrl(2, L"BUTTON", L"Blink Caret", BS_AUTOCHECKBOX, cx + 470, 218, 120, 24, IDC_CARET_BLINK), draft_.caret_blink);

        setChk(addCtrl(2, L"BUTTON", L"Show Placeholder:", BS_AUTOCHECKBOX, cx, 264, 150, 24, IDC_SHOW_PLACEHOLDER), draft_.show_placeholder);
        addCtrl(2, L"EDIT", draft_.placeholder_text.c_str(), WS_BORDER | ES_AUTOHSCROLL, cx + 158, 262, 482, 26, IDC_PLACEHOLDER_TXT);

        addCtrl(2, L"STATIC", L"Search Bar & Row Elements:", 0, cx, 306, 280, 20, 0);
        setChk(addCtrl(2, L"BUTTON", L"Show Settings Gear Icon (Ctrl+, always works)", BS_AUTOCHECKBOX, cx, 334, 325, 24, IDC_SHOW_GEAR), draft_.show_settings_icon);
        setChk(addCtrl(2, L"BUTTON", L"Show Subtitles / File Paths", BS_AUTOCHECKBOX, cx + 340, 334, 300, 24, IDC_SHOW_SUBTITLES), draft_.show_subtitles);
        setChk(addCtrl(2, L"BUTTON", L"Show Search Magnifier Icon", BS_AUTOCHECKBOX, cx, 364, 325, 24, IDC_SHOW_SEARCH_ICON), draft_.show_search_icon);
        setChk(addCtrl(2, L"BUTTON", L"Show Right-Aligned Type Labels (App / File)", BS_AUTOCHECKBOX, cx + 340, 364, 310, 24, IDC_SHOW_TYPELABELS), draft_.show_type_labels);
        setChk(addCtrl(2, L"BUTTON", L"Active Chip Replaces Search Icon", BS_AUTOCHECKBOX, cx, 394, 325, 24, IDC_CHIP_REPLACES_ICON), draft_.chip_replaces_search_icon);
        setChk(addCtrl(2, L"BUTTON", L"Show Active Row Arrow (->)", BS_AUTOCHECKBOX, cx + 340, 394, 300, 24, IDC_SHOW_ARROW), draft_.show_selection_arrow);
        setChk(addCtrl(2, L"BUTTON", L"Highlight Typed Letters in Matches", BS_AUTOCHECKBOX, cx, 424, 325, 24, IDC_HIGHLIGHT_MATCHES), draft_.highlight_matches);
        setChk(addCtrl(2, L"BUTTON", L"Show Quick-Launch Numbers (Alt+1..9)", BS_AUTOCHECKBOX, cx + 340, 424, 300, 24, IDC_SHOW_QUICKNUMS), draft_.show_quick_numbers);

        addCtrl(2, L"BUTTON", L"Preview Layout Now", BS_OWNERDRAW, cx, 470, 170, 32, IDC_SHOW_PREVIEW_2);

        // ==================== TAB 3: QUICK-DOCK ====================
        setChk(addCtrl(3, L"BUTTON", L"Enable Hybrid Quick-Dock Action Bar", BS_AUTOCHECKBOX, cx, 60, 320, 24, IDC_DOCK_ENABLE), draft_.launcher_style == 1);

        addCtrl(3, L"STATIC", L"Dock Style:", 0, cx, 98, 95, 20, 0);
        addCtrl(3, L"BUTTON", L"Rounded Pills", BS_OWNERDRAW, cx + 102, 94, 125, 28, IDC_DOCK_PILL);
        addCtrl(3, L"BUTTON", L"Ghost Text",    BS_OWNERDRAW, cx + 233, 94, 125, 28, IDC_DOCK_GHOST);
        addCtrl(3, L"BUTTON", L"Icon Only",     BS_OWNERDRAW, cx + 364, 94, 125, 28, IDC_DOCK_ICONONLY);

        addCtrl(3, L"STATIC", L"Dock Position:", 0, cx, 136, 95, 20, 0);
        addCtrl(3, L"BUTTON", L"Below Search", BS_OWNERDRAW, cx + 102, 132, 125, 28, IDC_DOCK_BELOW);
        addCtrl(3, L"BUTTON", L"Above Search", BS_OWNERDRAW, cx + 233, 132, 125, 28, IDC_DOCK_ABOVE);

        addCtrl(3, L"STATIC", L"Quick-Add Presets (click to append to your dock list):", 0, cx, 176, cw, 20, 0);
        addCtrl(3, L"BUTTON", L"+ Ask AI",    BS_OWNERDRAW, cx,       200, 88, 28, IDC_DOCK_ADD_ASK);
        addCtrl(3, L"BUTTON", L"+ Clipboard", BS_OWNERDRAW, cx + 94,  200, 96, 28, IDC_DOCK_ADD_CB);
        addCtrl(3, L"BUTTON", L"+ Calc",      BS_OWNERDRAW, cx + 196, 200, 76, 28, IDC_DOCK_ADD_CALC);
        addCtrl(3, L"BUTTON", L"+ Settings",  BS_OWNERDRAW, cx + 278, 200, 90, 28, IDC_DOCK_ADD_SET);
        addCtrl(3, L"BUTTON", L"+ Lock PC",   BS_OWNERDRAW, cx + 374, 200, 88, 28, IDC_DOCK_ADD_LOCK);
        addCtrl(3, L"BUTTON", L"+ Terminal",  BS_OWNERDRAW, cx + 468, 200, 92, 28, IDC_DOCK_ADD_TERM);
        addCtrl(3, L"BUTTON", L"+ Edge",      BS_OWNERDRAW, cx + 566, 200, 78, 28, IDC_DOCK_ADD_EDGE);

        addCtrl(3, L"STATIC", L"Custom Dock Buttons (Format: Label|Action — delete or reorder lines freely):", 0, cx, 242, cw, 20, 0);
        std::wstring dockTxt;
        for (const auto& d : draft_.dock_items) dockTxt += d.label + L"|" + d.action + L"\r\n";
        addCtrl(3, L"EDIT", dockTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 266, cw, 215, IDC_DOCK_EDIT, true);
        addCtrl(3, L"BUTTON", L"Reset Default Dock", BS_OWNERDRAW, cx, 492, 165, 32, IDC_DOCK_RESET);

        // ==================== TAB 4: ICONS (APP ICON STUDIO) ====================
        addCtrl(4, L"STATIC", L"Icon Mode:", 0, cx, 60, 86, 20, 0);
        addCtrl(4, L"BUTTON", L"Brand + Auto", BS_OWNERDRAW, cx + 92,  56, 126, 28, IDC_ICON_MODE_BRAND);
        addCtrl(4, L"BUTTON", L"Generic Line", BS_OWNERDRAW, cx + 224, 56, 126, 28, IDC_ICON_MODE_GEN);
        addCtrl(4, L"BUTTON", L"Silhouette",   BS_OWNERDRAW, cx + 356, 56, 126, 28, IDC_ICON_MODE_SIL);
        addCtrl(4, L"BUTTON", L"Hidden",       BS_OWNERDRAW, cx + 488, 56, 126, 28, IDC_ICON_MODE_HIDE);

        addCtrl(4, L"STATIC", L"Icon Tint:", 0, cx, 100, 86, 20, 0);
        addCtrl(4, L"BUTTON", L"Monochrome", BS_OWNERDRAW, cx + 92,  96, 118, 28, IDC_ICON_TINT_MONO);
        addCtrl(4, L"BUTTON", L"Accent",     BS_OWNERDRAW, cx + 216, 96, 118, 28, IDC_ICON_TINT_ACC);

        addColSlider(4, cx + 355, 96, L"Icon Size:", 12, 22, draft_.icon_size, IDC_SLD_ICONSZ, IDC_VAL_ICONSZ);

        addCtrl(4, L"STATIC", L"App Icon Studio — Retry Auto Line-Art (1 KB disk cache, drawn once & reused after restart):", 0, cx, 142, cw, 20, 0);
        addCtrl(4, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, cx, 168, 275, 26, IDC_ICON_SEARCH);
        addCtrl(4, L"BUTTON", L"Find App",    BS_OWNERDRAW, cx + 283, 167, 92, 28, IDC_ICON_FIND_BTN);
        addCtrl(4, L"BUTTON", L"Show Cached", BS_OWNERDRAW, cx + 382, 167, 110, 28, IDC_ICON_CACHED_BTN);
        addCtrl(4, L"BUTTON", L"Clear Cache", BS_OWNERDRAW, cx + 499, 167, 110, 28, IDC_ICON_CLEAR_BTN);

        addCtrl(4, L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
            cx, 206, 345, 315, IDC_ICON_LIST);

        icon_preview_box_ = { cx + 362, 206, cx + cw, 370 };
        addCtrl(4, L"BUTTON", L"Retry Line-Art (Cycle Preset)", BS_OWNERDRAW, cx + 362, 382, cw - 362, 32, IDC_ICON_RETRY_BTN);
        int pw3 = (cw - 362 - 12) / 3;
        addCtrl(4, L"BUTTON", L"Crisp",      BS_OWNERDRAW, cx + 362,              422, pw3, 28, IDC_ICON_PRESET_0);
        addCtrl(4, L"BUTTON", L"Bold",       BS_OWNERDRAW, cx + 362 + pw3 + 6,    422, pw3, 28, IDC_ICON_PRESET_1);
        addCtrl(4, L"BUTTON", L"Fine",       BS_OWNERDRAW, cx + 362 + (pw3+6)*2,  422, pw3, 28, IDC_ICON_PRESET_2);
        int pw2 = (cw - 362 - 6) / 2;
        addCtrl(4, L"BUTTON", L"Silhouette", BS_OWNERDRAW, cx + 362,              456, pw2, 28, IDC_ICON_PRESET_3);
        addCtrl(4, L"BUTTON", L"Generic",    BS_OWNERDRAW, cx + 362 + pw2 + 6,    456, pw2, 28, IDC_ICON_PRESET_4);

        addCtrl(4, L"STATIC", L"Tip: Search any installed app above, select it, and retry presets until crisp.", 0, cx + 362, 492, cw - 362, 36, 0);

        // ==================== TAB 5: SEARCH & RULES ====================
        addCtrl(5, L"STATIC", L"Indexed Folders (keeps HDD fast):", 0, cx, 56, 300, 20, 0);
        addCtrl(5, L"BUTTON", L"+ Browse Folder", BS_OWNERDRAW, cx + cw - 135, 52, 135, 26, IDC_ADD_FOLDER);
        std::wstring foldersTxt;
        for (const auto& f : draft_.search_folders) foldersTxt += f + L"\r\n";
        addCtrl(5, L"EDIT", foldersTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 84, cw, 114, IDC_FOLDERS, true);

        addCtrl(5, L"STATIC", L"Web Bangs (Format: trigger=Chip Label|https://site.com/search?q={q}):", 0, cx, 210, cw, 20, 0);
        std::wstring bangsTxt;
        for (const auto& b : draft_.bangs) bangsTxt += b.trigger + L"=" + b.label + L"|" + b.url_template + L"\r\n";
        addCtrl(5, L"EDIT", bangsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 232, cw, 130, IDC_BANGS, true);

        addCtrl(5, L"STATIC", L"Custom Commands (Format: Command Name=executable or shell command):", 0, cx, 376, cw, 20, 0);
        std::wstring cmdsTxt;
        for (const auto& c : draft_.custom_commands) cmdsTxt += c.name + L"=" + c.command + L"\r\n";
        addCtrl(5, L"EDIT", cmdsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 398, cw, 130, IDC_CMDS, true);

        // ==================== TAB 6: AI & CLIPBOARD ====================
        addCtrl(6, L"STATIC", L"Gemini API Key (encrypted locally via Windows DPAPI):", 0, cx, 54, cw, 18, 0);
        addCtrl(6, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | ES_PASSWORD, cx, 76, 480, 26, IDC_API_KEY);
        addCtrl(6, L"BUTTON", L"Clear Key", BS_OWNERDRAW, cx + 490, 75, 135, 28, IDC_CLEAR_KEY);

        const wchar_t* keyStat = ctx_->config->gemini_api_key.empty()
            ? L"Status: No API key saved yet"
            : L"Status: API key saved (leave box blank to keep current key)";
        addCtrl(6, L"STATIC", keyStat, 0, cx, 108, cw, 18, IDC_API_STATUS);

        addCtrl(6, L"STATIC", L"Model (live dropdown of models available for your API key):", 0, cx, 132, cw, 18, 0);
        HWND combo = addCtrl(6, L"COMBOBOX", L"", CBS_DROPDOWN | WS_VSCROLL | CBS_AUTOHSCROLL, cx, 154, 480, 210, IDC_AI_MODEL, true);
        if (!draft_.gemini_model.empty()) {
            SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)draft_.gemini_model.c_str());
            SendMessageW(combo, CB_SETCURSEL, 0, 0);
        }
        addCtrl(6, L"BUTTON", L"Refresh Models", BS_OWNERDRAW, cx + 490, 153, 135, 28, IDC_REFRESH_MODELS);

        const wchar_t* modStat = ctx_->config->gemini_api_key.empty()
            ? L"Enter your API key and click 'Refresh Models' to load available models."
            : L"Click 'Refresh Models' to reload currently available models.";
        addCtrl(6, L"STATIC", modStat, 0, cx, 188, cw, 30, IDC_MODEL_STATUS);

        addCtrl(6, L"STATIC", L"Chat Input:", 0, cx, 228, 86, 20, 0);
        addCtrl(6, L"BUTTON", L"Bottom", BS_OWNERDRAW, cx + 92,  224, 88, 28, IDC_AI_POS_BOT);
        addCtrl(6, L"BUTTON", L"Top",    BS_OWNERDRAW, cx + 186, 224, 88, 28, IDC_AI_POS_TOP);

        addCtrl(6, L"STATIC", L"Msg Style:", 0, cx + 296, 228, 76, 20, 0);
        addCtrl(6, L"BUTTON", L"User Pills", BS_OWNERDRAW, cx + 376, 224, 86, 28, IDC_CHAT_PILL);
        addCtrl(6, L"BUTTON", L"Hairline",   BS_OWNERDRAW, cx + 468, 224, 82, 28, IDC_CHAT_HAIRLINE);
        addCtrl(6, L"BUTTON", L"Indented",   BS_OWNERDRAW, cx + 556, 224, 82, 28, IDC_CHAT_INDENT);

        addCtrl(6, L"STATIC", L"Code Box:", 0, cx, 266, 86, 20, 0);
        addCtrl(6, L"BUTTON", L"Recessed", BS_OWNERDRAW, cx + 92,  262, 88, 28, IDC_CODE_RECESSED);
        addCtrl(6, L"BUTTON", L"Outline",  BS_OWNERDRAW, cx + 186, 262, 88, 28, IDC_CODE_OUTLINE);

        addCtrl(6, L"STATIC", L"Scrollbar:", 0, cx + 296, 266, 76, 20, 0);
        addCtrl(6, L"BUTTON", L"Thin",   BS_OWNERDRAW, cx + 376, 262, 86, 28, IDC_SCROLL_THIN);
        addCtrl(6, L"BUTTON", L"Auto",   BS_OWNERDRAW, cx + 468, 262, 82, 28, IDC_SCROLL_AUTO);
        addCtrl(6, L"BUTTON", L"Hidden", BS_OWNERDRAW, cx + 556, 262, 82, 28, IDC_SCROLL_HIDE);

        addCtrl(6, L"STATIC", L"Line Space:", 0, cx, 304, 86, 20, 0);
        addCtrl(6, L"BUTTON", L"Compact", BS_OWNERDRAW, cx + 92,  300, 80, 28, IDC_SPACE_COMPACT);
        addCtrl(6, L"BUTTON", L"Comfy",   BS_OWNERDRAW, cx + 178, 300, 80, 28, IDC_SPACE_COMFY);
        addCtrl(6, L"BUTTON", L"Airy",    BS_OWNERDRAW, cx + 264, 300, 80, 28, IDC_SPACE_AIRY);
        setChk(addCtrl(6, L"BUTTON", L"Show Model Badge in Chat", BS_AUTOCHECKBOX, cx + 376, 302, 220, 24, IDC_CHAT_SHOW_MODEL), draft_.chat_show_model);

        addColSlider(6, cx, 342, L"Max Height:", 35, 80, draft_.chat_max_height_pct, IDC_SLD_CHATH, IDC_VAL_CHATH);
        addCtrl(6, L"BUTTON", L"Open History", BS_OWNERDRAW, cx + 376, 340, 124, 28, IDC_OPEN_HISTORY);
        addCtrl(6, L"BUTTON", L"Clear Chats",  BS_OWNERDRAW, cx + 508, 340, 124, 28, IDC_CLEAR_HISTORY);

        addCtrl(6, L"STATIC", L"Clipboard History (type cb + Space — 0% idle CPU native listener):", 0, cx, 392, cw, 20, 0);
        setChk(addCtrl(6, L"BUTTON", L"Enable Clipboard History", BS_AUTOCHECKBOX, cx, 420, 205, 24, IDC_CB_ENABLE), draft_.clipboard_enabled);
        setChk(addCtrl(6, L"BUTTON", L"Persist Across Restarts", BS_AUTOCHECKBOX, cx + 220, 420, 200, 24, IDC_CB_PERSIST), draft_.clipboard_persist);
        addCtrl(6, L"BUTTON", L"Clear Clips", BS_OWNERDRAW, cx + 490, 418, 135, 28, IDC_CB_CLEAR);

        addCtrl(6, L"STATIC", L"Max Clips (5 - 100):", 0, cx, 460, 135, 20, 0);
        addCtrl(6, L"EDIT", std::to_wstring(draft_.clipboard_max_items).c_str(), WS_BORDER | ES_NUMBER, cx + 140, 456, 65, 26, IDC_CB_MAX);
        addCtrl(6, L"STATIC", L"Shortcuts: Enter pastes clip, Delete removes item, Ctrl+Shift+C copies latest AI code block.", 0, cx + 220, 456, 420, 36, 0);

        // ==================== PERSISTENT FOOTER ====================
        int fy = cliH - FOOTER_H + 11;
        addCtrl(-1, L"BUTTON", L"Save & Apply",    BS_OWNERDRAW, cliW - 160, fy, 140, 34, IDC_SAVE);
        addCtrl(-1, L"BUTTON", L"Open config.ini", BS_OWNERDRAW, cliW - 305, fy, 135, 34, IDC_OPEN_INI);
        addCtrl(-1, L"BUTTON", L"Reset Defaults",  BS_OWNERDRAW, cliW - 440, fy, 125, 34, IDC_RESET);

        syncDraftFromControls(h);
        switchTab(0);
    }

    void applyBuiltInTheme(HWND h, int idx) {
        const auto& themes = AppConfig::getBuiltInThemes();
        if (idx < 0 || idx >= (int)themes.size()) return;
        const auto& t = themes[idx];

        draft_.bg_color = t.bg_color;
        draft_.accent_color = t.accent_color;
        draft_.glass_blur = t.glass_blur;
        draft_.opacity = t.opacity;
        draft_.corner_radius = t.corner_radius;
        draft_.border_style = t.border_style;
        draft_.selection_style = t.selection_style;
        draft_.custom_text_color_enabled = false;

        SetWindowTextW(GetDlgItem(h, IDC_BGCOLOR), AppConfig::colorToHex(t.bg_color).c_str());
        SetWindowTextW(GetDlgItem(h, IDC_ACCENT), AppConfig::colorToHex(t.accent_color).c_str());
        SendMessageW(GetDlgItem(h, IDC_BLUR), BM_SETCHECK, t.glass_blur ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(GetDlgItem(h, IDC_CUSTOM_TXT_CHK), BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(GetDlgItem(h, IDC_SLD_OPACITY), TBM_SETPOS, TRUE, t.opacity);
        SendMessageW(GetDlgItem(h, IDC_SLD_RADIUS), TBM_SETPOS, TRUE, t.corner_radius);

        initThemeResources();
        BOOL dark = draft_.isLightTheme() ? FALSE : TRUE;
        DwmSetWindowAttribute(h, 20, &dark, sizeof(dark));

        showLivePreview(h, 1800);
        status_msg_ = std::wstring(L"Theme '") + t.name + L"' previewing. Click Save & Apply to keep.";
        InvalidateRect(h, nullptr, TRUE);
    }

    void appendDockLine(HWND h, const wchar_t* line) {
        HWND ed = GetDlgItem(h, IDC_DOCK_EDIT);
        if (!ed) return;
        std::wstring cur = getEditText(ed);
        if (!cur.empty() && cur.back() != L'\n') cur += L"\r\n";
        cur += line;
        cur += L"\r\n";
        SetWindowTextW(ed, cur.c_str());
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
        syncDraftFromControls(h);
        auto* cfg = ctx_->config;

        // Tab 0
        draft_.hotkey = AppConfig::trim(getEditText(GetDlgItem(h, IDC_HOTKEY)));
        draft_.max_results = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_MAXRES)).c_str()), 3, 15);
        draft_.run_at_startup = (SendMessageW(GetDlgItem(h, IDC_STARTUP), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.animations = (SendMessageW(GetDlgItem(h, IDC_ANIM), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.anim_fade = (SendMessageW(GetDlgItem(h, IDC_ANIM_FADE), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.anim_height = (SendMessageW(GetDlgItem(h, IDC_ANIM_HEIGHT), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.anim_selection = (SendMessageW(GetDlgItem(h, IDC_ANIM_SEL), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.anim_scroll = (SendMessageW(GetDlgItem(h, IDC_ANIM_SCROLL), BM_GETCHECK, 0, 0) == BST_CHECKED);

        // Tab 3: Quick-Dock
        draft_.dock_items.clear();
        std::wstringstream ds(getEditText(GetDlgItem(h, IDC_DOCK_EDIT)));
        std::wstring line;
        while (std::getline(ds, line)) {
            line = AppConfig::trim(line);
            size_t pipe = line.find(L'|');
            if (pipe != std::wstring::npos) {
                std::wstring lbl = AppConfig::trim(line.substr(0, pipe));
                std::wstring act = AppConfig::trim(line.substr(pipe + 1));
                if (!lbl.empty() && !act.empty()) draft_.dock_items.push_back({ lbl, act });
            }
        }

        // Tab 5: Folders, Bangs, Commands
        draft_.search_folders.clear();
        std::wstringstream fs(getEditText(GetDlgItem(h, IDC_FOLDERS)));
        while (std::getline(fs, line)) {
            line = AppConfig::trim(line);
            if (!line.empty()) draft_.search_folders.push_back(line);
        }

        draft_.bangs.clear();
        std::wstringstream bs(getEditText(GetDlgItem(h, IDC_BANGS)));
        while (std::getline(bs, line)) {
            line = AppConfig::trim(line);
            size_t eq = line.find(L'=');
            size_t pipe = line.find(L'|');
            if (eq != std::wstring::npos && pipe != std::wstring::npos && pipe > eq) {
                draft_.bangs.push_back({
                    AppConfig::trim(line.substr(0, eq)),
                    AppConfig::trim(line.substr(eq + 1, pipe - eq - 1)),
                    AppConfig::trim(line.substr(pipe + 1)),
                    RGB(59, 130, 246)
                });
            }
        }

        draft_.custom_commands.clear();
        std::wstringstream cs(getEditText(GetDlgItem(h, IDC_CMDS)));
        while (std::getline(cs, line)) {
            line = AppConfig::trim(line);
            size_t eq = line.find(L'=');
            if (eq != std::wstring::npos) {
                draft_.custom_commands.push_back({
                    AppConfig::trim(line.substr(0, eq)),
                    AppConfig::trim(line.substr(eq + 1))
                });
            }
        }

        // Tab 6: AI & Clipboard
        bool keyUpdated = false;
        std::wstring newKey = HttpUtils::sanitizeApiKey(getEditText(GetDlgItem(h, IDC_API_KEY)));
        if (!newKey.empty()) {
            draft_.gemini_api_key = newKey;
            keyUpdated = true;
            SetWindowTextW(GetDlgItem(h, IDC_API_KEY), L"");
            SetWindowTextW(GetDlgItem(h, IDC_API_STATUS), L"Status: API key saved (leave box blank to keep current key)");
        } else {
            draft_.gemini_api_key = cfg->gemini_api_key;
        }
        std::wstring newModel = AppConfig::trim(getEditText(GetDlgItem(h, IDC_AI_MODEL)));
        if (!newModel.empty()) draft_.gemini_model = newModel;

        draft_.chat_show_model = (SendMessageW(GetDlgItem(h, IDC_CHAT_SHOW_MODEL), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.clipboard_enabled = (SendMessageW(GetDlgItem(h, IDC_CB_ENABLE), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.clipboard_persist = (SendMessageW(GetDlgItem(h, IDC_CB_PERSIST), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.clipboard_max_items = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_CB_MAX)).c_str()), 5, 100);

        // Preserve live runtime maps from active config
        draft_.ini_path = cfg->ini_path;
        draft_.hidden_ids = cfg->hidden_ids;
        draft_.url_habits = cfg->url_habits;
        draft_.frecency = cfg->frecency;

        *cfg = draft_;
        cfg->save();
        initThemeResources();

        BOOL dark = cfg->isLightTheme() ? FALSE : TRUE;
        DwmSetWindowAttribute(h, 20, &dark, sizeof(dark));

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

        bool light = draft_.isLightTheme();
        COLORREF bg = draft_.bg_color;
        COLORREF side = shadeColor(bg, light ? -8 : -6);
        COLORREF acc = draft_.accent_color;
        COLORREF fg = draft_.effectiveTextColor();
        COLORREF mut = draft_.effectiveMutedColor();

        Gdiplus::SolidBrush bgBrush(Gdiplus::Color(255, GetRValue(bg), GetGValue(bg), GetBValue(bg)));
        Gdiplus::SolidBrush sideBrush(Gdiplus::Color(255, GetRValue(side), GetGValue(side), GetBValue(side)));
        g.FillRectangle(&bgBrush, 0, 0, rc.right, rc.bottom);
        g.FillRectangle(&sideBrush, 0, 0, SIDEBAR_W, rc.bottom);

        Gdiplus::Pen divPen(Gdiplus::Color(light ? 28 : 30, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
        g.DrawLine(&divPen, SIDEBAR_W, 0, SIDEBAR_W, rc.bottom);
        g.DrawLine(&divPen, SIDEBAR_W, rc.bottom - FOOTER_H, rc.right, rc.bottom - FOOTER_H);

        Gdiplus::FontFamily fam(L"Segoe UI");
        Gdiplus::Font titleF(&fam, 16, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font navF(&fam, 13.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font headF(&fam, 18, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font statF(&fam, 12.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font smallF(&fam, 12.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush fgBr(Gdiplus::Color(255, GetRValue(fg), GetGValue(fg), GetBValue(fg)));
        Gdiplus::SolidBrush mutBr(Gdiplus::Color(255, GetRValue(mut), GetGValue(mut), GetBValue(mut)));
        Gdiplus::SolidBrush accBr(Gdiplus::Color(255, GetRValue(acc), GetGValue(acc), GetBValue(acc)));

        g.DrawString(L"QuickPalette", -1, &titleF, Gdiplus::PointF(20.0f, 18.0f), &fgBr);

        static const wchar_t* tabs[7] = {
            L"General", L"Themes & Look", L"Layout & UI",
            L"Quick-Dock", L"Icons", L"Search & Rules", L"AI & Clipboard"
        };
        static const LineIcons::IconKind tabIcons[7] = {
            LineIcons::IconKind::Gear,
            LineIcons::IconKind::Sliders,
            LineIcons::IconKind::App,
            LineIcons::IconKind::Command,
            LineIcons::IconKind::Image,
            LineIcons::IconKind::Folder,
            LineIcons::IconKind::Sparkles
        };

        for (int i = 0; i < 7; ++i) {
            float y = 66.0f + i * 42.0f;
            nav_rects_[i] = { 12, (LONG)y, SIDEBAR_W - 12, (LONG)(y + 35) };
            bool sel = (i == active_tab_);
            if (sel) {
                Gdiplus::GraphicsPath p;
                addRoundedRect(p, 12.0f, y, (float)(SIDEBAR_W - 24), 35.0f, 8.0f);
                Gdiplus::SolidBrush selBr(Gdiplus::Color(45, GetRValue(acc), GetGValue(acc), GetBValue(acc)));
                g.FillPath(&selBr, &p);
                Gdiplus::Pen selPen(Gdiplus::Color(85, GetRValue(acc), GetGValue(acc), GetBValue(acc)), 1.0f);
                g.DrawPath(&selPen, &p);
            }
            LineIcons::draw(g, tabIcons[i], 22.0f, y + 10.0f, 15.0f,
                sel ? Gdiplus::Color(255, GetRValue(acc), GetGValue(acc), GetBValue(acc))
                    : Gdiplus::Color(200, GetRValue(mut), GetGValue(mut), GetBValue(mut)), 1.4f);

            g.DrawString(tabs[i], -1, &navF, Gdiplus::PointF(44.0f, y + 8.0f),
                sel ? &fgBr : &mutBr);
        }

        g.DrawString(tabs[active_tab_], -1, &headF, Gdiplus::PointF((float)(SIDEBAR_W + 24), 16.0f), &fgBr);

        // Color swatches on Tab 1
        if (active_tab_ == 1) {
            int cx = SIDEBAR_W + 24;
            COLORREF cBg = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_BGCOLOR)), bg);
            COLORREF cAc = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_ACCENT)), acc);
            COLORREF cTx = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_TXTCOLOR)), fg);
            auto drawSw = [&](int sx, COLORREF c) {
                Gdiplus::SolidBrush sb(Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c)));
                Gdiplus::Pen sp(Gdiplus::Color(110, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                g.FillRectangle(&sb, sx, 452, 82, 7);
                g.DrawRectangle(&sp, sx, 452, 82, 7);
            };
            drawSw(cx + 88, cBg);
            drawSw(cx + 246, cAc);
            drawSw(cx + 464, cTx);
        }

        // Live Icon Preview box on Tab 4 (App Icon Studio)
        if (active_tab_ == 4) {
            Gdiplus::RectF box((float)icon_preview_box_.left, (float)icon_preview_box_.top,
                (float)(icon_preview_box_.right - icon_preview_box_.left),
                (float)(icon_preview_box_.bottom - icon_preview_box_.top));
            Gdiplus::GraphicsPath p;
            addRoundedRect(p, box.X, box.Y, box.Width, box.Height, 10.0f);
            COLORREF cardCol = shadeColor(bg, light ? -6 : 10);
            Gdiplus::SolidBrush cb(Gdiplus::Color(255, GetRValue(cardCol), GetGValue(cardCol), GetBValue(cardCol)));
            Gdiplus::Pen cp(Gdiplus::Color(45, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
            g.FillPath(&cb, &p);
            g.DrawPath(&cp, &p);

            if (studio_selected_ >= 0 && studio_selected_ < (int)studio_apps_.size()) {
                const auto& app = studio_apps_[studio_selected_];
                Gdiplus::Color icCol = (draft_.icon_tint == 1)
                    ? Gdiplus::Color(255, GetRValue(acc), GetGValue(acc), GetBValue(acc))
                    : Gdiplus::Color(255, GetRValue(fg), GetGValue(fg), GetBValue(fg));

                // Draw 48px enlarged preview + 18px actual palette size preview
                LineIcons::drawForItem(g, draft_, L"Apps", L"APP", app.title, app.shell_path,
                    box.X + 26.0f, box.Y + 26.0f, 48.0f, icCol, 1.5f);
                LineIcons::drawForItem(g, draft_, L"Apps", L"APP", app.title, app.shell_path,
                    box.X + 94.0f, box.Y + 52.0f, 18.0f, icCol, 1.45f);

                Gdiplus::StringFormat sf;
                sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
                g.DrawString(app.title.c_str(), -1, &navF,
                    Gdiplus::RectF(box.X + 16.0f, box.Y + 94.0f, box.Width - 32.0f, 22.0f), &sf, &fgBr);

                std::wstring pLbl = std::wstring(L"Preset: ") + LineIcons::AppIconCache::presetName(app.preset);
                g.DrawString(pLbl.c_str(), -1, &smallF,
                    Gdiplus::RectF(box.X + 16.0f, box.Y + 120.0f, box.Width - 32.0f, 20.0f), &sf, &accBr);
            } else {
                Gdiplus::StringFormat csf;
                csf.SetAlignment(Gdiplus::StringAlignmentCenter);
                csf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                g.DrawString(L"No cached apps yet.\nSearch an app name to inspect\nor retry its line-art icon.",
                    -1, &smallF, box, &csf, &mutBr);
            }
        }

        if (!status_msg_.empty()) {
            g.DrawString(status_msg_.c_str(), -1, &statF,
                Gdiplus::PointF((float)(SIDEBAR_W + 18), (float)(rc.bottom - FOOTER_H + 19)), &accBr);
        }
    }

    bool isToggleActive(UINT id) const {
        switch (id) {
        case IDC_BORDER_OFF:      return draft_.border_style == 0;
        case IDC_BORDER_SUBTLE:   return draft_.border_style == 1;
        case IDC_BORDER_ACCENT:   return draft_.border_style == 2;
        case IDC_PAD_COMPACT:     return draft_.padding_mode == 0;
        case IDC_PAD_BALANCED:    return draft_.padding_mode == 1;
        case IDC_PAD_SPACIOUS:    return draft_.padding_mode == 2;
        case IDC_STYLE_ZEN:       return draft_.launcher_style == 0;
        case IDC_STYLE_DOCK:      return draft_.launcher_style == 1;
        case IDC_SEARCH_TOP:      return draft_.search_box_pos == 0;
        case IDC_SEARCH_BOT:      return draft_.search_box_pos == 1;
        case IDC_CAT_FLAT:        return !draft_.categorize_results;
        case IDC_CAT_GROUP:       return draft_.categorize_results;
        case IDC_DIV_NONE:        return draft_.header_divider == 0;
        case IDC_DIV_SUBTLE:      return draft_.header_divider == 1;
        case IDC_DIV_FULL:        return draft_.header_divider == 2;
        case IDC_SEL_PILL:        return draft_.selection_style == 0;
        case IDC_SEL_TINT:        return draft_.selection_style == 1;
        case IDC_SEL_OUTLINE:     return draft_.selection_style == 2;
        case IDC_SEL_STRIPE:      return draft_.selection_style == 3;
        case IDC_SEL_GLOW:        return draft_.selection_style == 4;
        case IDC_CHIP_SOLID:      return draft_.chip_style == 0;
        case IDC_CHIP_SOFT:       return draft_.chip_style == 1;
        case IDC_CHIP_OUTLINE:    return draft_.chip_style == 2;
        case IDC_CHIP_TEXT:       return draft_.chip_style == 3;
        case IDC_CARET_THIN:      return draft_.caret_style == 0;
        case IDC_CARET_MED:       return draft_.caret_style == 1;
        case IDC_CARET_UNDER:     return draft_.caret_style == 2;
        case IDC_CARET_BLOCK:     return draft_.caret_style == 3;
        case IDC_DOCK_PILL:       return draft_.dock_style == 0;
        case IDC_DOCK_GHOST:      return draft_.dock_style == 1;
        case IDC_DOCK_ICONONLY:   return draft_.dock_style == 2;
        case IDC_DOCK_BELOW:      return draft_.dock_position == 0;
        case IDC_DOCK_ABOVE:      return draft_.dock_position == 1;
        case IDC_ICON_MODE_BRAND: return draft_.icon_mode == 0;
        case IDC_ICON_MODE_GEN:   return draft_.icon_mode == 1;
        case IDC_ICON_MODE_SIL:   return draft_.icon_mode == 2;
        case IDC_ICON_MODE_HIDE:  return draft_.icon_mode == 3;
        case IDC_ICON_TINT_MONO:  return draft_.icon_tint == 0;
        case IDC_ICON_TINT_ACC:   return draft_.icon_tint == 1;
        case IDC_AI_POS_BOT:      return draft_.ai_input_pos == 1;
        case IDC_AI_POS_TOP:      return draft_.ai_input_pos == 0;
        case IDC_CHAT_PILL:       return draft_.chat_style == 0;
        case IDC_CHAT_HAIRLINE:   return draft_.chat_style == 1;
        case IDC_CHAT_INDENT:     return draft_.chat_style == 2;
        case IDC_CODE_RECESSED:   return draft_.chat_code_style == 0;
        case IDC_CODE_OUTLINE:    return draft_.chat_code_style == 1;
        case IDC_SCROLL_THIN:     return draft_.chat_scrollbar_style == 0;
        case IDC_SCROLL_AUTO:     return draft_.chat_scrollbar_style == 1;
        case IDC_SCROLL_HIDE:     return draft_.chat_scrollbar_style == 2;
        case IDC_SPACE_COMPACT:   return draft_.chat_line_spacing == 0;
        case IDC_SPACE_COMFY:     return draft_.chat_line_spacing == 1;
        case IDC_SPACE_AIRY:      return draft_.chat_line_spacing == 2;
        default: return false;
        }
    }

    void drawOwnerButton(LPDRAWITEMSTRUCT dis) {
        Gdiplus::Graphics g(dis->hDC);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        RECT r = dis->rcItem;
        bool light = draft_.isLightTheme();
        COLORREF bg = draft_.bg_color;
        COLORREF acc = draft_.accent_color;
        COLORREF fg = draft_.effectiveTextColor();

        Gdiplus::SolidBrush outerBr(Gdiplus::Color(255, GetRValue(bg), GetGValue(bg), GetBValue(bg)));
        g.FillRectangle(&outerBr, r.left, r.top, r.right - r.left, r.bottom - r.top);

        // Special rendering for the 8 Built-in Theme Cards
        if (dis->CtlID >= IDC_THEME_BASE && dis->CtlID < IDC_THEME_BASE + 8) {
            int tIdx = (int)(dis->CtlID - IDC_THEME_BASE);
            const auto& t = AppConfig::getBuiltInThemes()[tIdx];
            bool active = (draft_.bg_color == t.bg_color && draft_.accent_color == t.accent_color);

            Gdiplus::GraphicsPath path;
            addRoundedRect(path, (float)r.left + 1, (float)r.top + 1,
                (float)(r.right - r.left - 2), (float)(r.bottom - r.top - 2), 8.0f);
            Gdiplus::SolidBrush fillBr(Gdiplus::Color(255, GetRValue(t.bg_color), GetGValue(t.bg_color), GetBValue(t.bg_color)));
            g.FillPath(&fillBr, &path);

            Gdiplus::Pen borderPen(active
                ? Gdiplus::Color(235, GetRValue(t.accent_color), GetGValue(t.accent_color), GetBValue(t.accent_color))
                : Gdiplus::Color(60, 140, 145, 160), active ? 1.8f : 1.0f);
            g.DrawPath(&borderPen, &path);

            // Accent dot on left
            Gdiplus::SolidBrush dotBr(Gdiplus::Color(255, GetRValue(t.accent_color), GetGValue(t.accent_color), GetBValue(t.accent_color)));
            g.FillEllipse(&dotBr, (float)r.left + 11.0f, (float)r.top + (float)(r.bottom - r.top) * 0.5f - 5.0f, 10.0f, 10.0f);

            bool tLight = ShellUtils::isLightColor(t.bg_color);
            Gdiplus::SolidBrush txtBr(tLight ? Gdiplus::Color(255, 24, 26, 32) : Gdiplus::Color(255, 238, 242, 248));
            Gdiplus::FontFamily fam(L"Segoe UI");
            Gdiplus::Font f(&fam, 12.5f, active ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::StringFormat sf;
            sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            g.DrawString(t.name, -1, &f,
                Gdiplus::RectF((float)r.left + 27.0f, (float)r.top, (float)(r.right - r.left - 32), (float)(r.bottom - r.top)),
                &sf, &txtBr);
            return;
        }

        bool primary = (dis->CtlID == IDC_SAVE);
        bool activeToggle = isToggleActive(dis->CtlID);
        bool pressed = (dis->itemState & ODS_SELECTED) != 0;

        Gdiplus::GraphicsPath path;
        addRoundedRect(path, (float)r.left + 1, (float)r.top + 1,
            (float)(r.right - r.left - 2), (float)(r.bottom - r.top - 2), 7.0f);

        if (primary) {
            COLORREF fill = shadeColor(acc, pressed ? -25 : 0);
            Gdiplus::SolidBrush fillBr(Gdiplus::Color(255, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
            g.FillPath(&fillBr, &path);
        } else if (activeToggle) {
            Gdiplus::SolidBrush fillBr(Gdiplus::Color(light ? 40 : 55, GetRValue(acc), GetGValue(acc), GetBValue(acc)));
            g.FillPath(&fillBr, &path);
            Gdiplus::Pen borderPen(Gdiplus::Color(165, GetRValue(acc), GetGValue(acc), GetBValue(acc)), 1.2f);
            g.DrawPath(&borderPen, &path);
        } else {
            COLORREF fill = shadeColor(bg, light ? (pressed ? -18 : -8) : (pressed ? 28 : 16));
            Gdiplus::SolidBrush fillBr(Gdiplus::Color(255, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
            g.FillPath(&fillBr, &path);
            Gdiplus::Pen borderPen(Gdiplus::Color(light ? 35 : 46, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
            g.DrawPath(&borderPen, &path);
        }

        wchar_t text[128]{};
        GetWindowTextW(dis->hwndItem, text, 128);

        Gdiplus::FontFamily fam(L"Segoe UI");
        Gdiplus::Font f(&fam, 12.5f, (primary || activeToggle) ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::SolidBrush txtBr(primary
            ? (ShellUtils::isLightColor(acc) ? Gdiplus::Color(255, 16, 18, 24) : Gdiplus::Color(255, 250, 252, 255))
            : Gdiplus::Color(255, GetRValue(fg), GetGValue(fg), GetBValue(fg)));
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
            bool previewTab = (self->active_tab_ == 1 || self->active_tab_ == 2);
            if (code == TB_THUMBTRACK) {
                self->is_dragging_slider_ = true;
                KillTimer(h, TIMER_PREVIEW_HIDE);
                if (previewTab) self->showLivePreview(h, 0);
                else self->syncDraftFromControls(h);
            } else if (code == TB_ENDTRACK) {
                if (self->is_dragging_slider_) {
                    self->is_dragging_slider_ = false;
                    KillTimer(h, TIMER_PREVIEW_HIDE);
                    self->hidePreviewWindow();
                } else if (previewTab) {
                    SetTimer(h, TIMER_PREVIEW_HIDE, 700, nullptr);
                }
            } else {
                if (previewTab) self->showLivePreview(h, 800);
                else self->syncDraftFromControls(h);
            }
            if (self->active_tab_ == 4) InvalidateRect(h, nullptr, FALSE);
            return 0;
        }

        case WM_TIMER:
            if (wp == TIMER_PREVIEW_HIDE) {
                KillTimer(h, TIMER_PREVIEW_HIDE);
                self->hidePreviewWindow();
            }
            return 0;

        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, self->draft_.effectiveTextColor());
            SetBkColor(hdc, self->draft_.bg_color);
            return (LRESULT)self->br_bg_;
        }

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, self->draft_.effectiveTextColor());
            SetBkColor(hdc, shadeColor(self->draft_.bg_color, self->draft_.isLightTheme() ? -12 : 18));
            return (LRESULT)self->br_input_;
        }

        case WM_DRAWITEM:
            self->drawOwnerButton(reinterpret_cast<LPDRAWITEMSTRUCT>(lp));
            return TRUE;

        case WM_LBUTTONDOWN: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            for (int i = 0; i < 7; ++i) {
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

            if (id >= IDC_THEME_BASE && id < IDC_THEME_BASE + 8) {
                self->applyBuiltInTheme(h, id - IDC_THEME_BASE);
                return 0;
            }

            if (id == IDC_ICON_LIST && code == LBN_SELCHANGE) {
                int sel = (int)SendMessageW(GetDlgItem(h, IDC_ICON_LIST), LB_GETCURSEL, 0, 0);
                self->studio_selected_ = sel;
                InvalidateRect(h, &self->icon_preview_box_, FALSE);
                return 0;
            }

            if (id == IDC_FONT_FAMILY && (code == CBN_SELCHANGE || code == CBN_EDITCHANGE) && self->active_tab_ == 1) {
                self->showLivePreview(h, 1400);
                return 0;
            }

            if ((id == IDC_BGCOLOR || id == IDC_ACCENT || id == IDC_TXTCOLOR) && code == EN_CHANGE && self->active_tab_ == 1) {
                self->showLivePreview(h, 1400);
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }

            auto refreshToggle = [&](bool previewNow = false) {
                if (previewNow) self->showLivePreview(h, 1400);
                InvalidateRect(h, nullptr, TRUE);
            };

            switch (id) {
            case IDC_SHOW_PREVIEW_1:
            case IDC_SHOW_PREVIEW_2:
                self->showLivePreview(h, 2500);
                break;

            // Tab 1 toggles
            case IDC_BLUR:
            case IDC_CUSTOM_TXT_CHK:
                self->showLivePreview(h, 1400);
                break;
            case IDC_BORDER_OFF:      self->draft_.border_style = 0; refreshToggle(true); break;
            case IDC_BORDER_SUBTLE:   self->draft_.border_style = 1; refreshToggle(true); break;
            case IDC_BORDER_ACCENT:   self->draft_.border_style = 2; refreshToggle(true); break;
            case IDC_PAD_COMPACT:     self->draft_.padding_mode = 0; refreshToggle(true); break;
            case IDC_PAD_BALANCED:    self->draft_.padding_mode = 1; refreshToggle(true); break;
            case IDC_PAD_SPACIOUS:    self->draft_.padding_mode = 2; refreshToggle(true); break;

            // Tab 2 toggles
            case IDC_STYLE_ZEN:
                self->draft_.launcher_style = 0;
                SendMessageW(GetDlgItem(h, IDC_DOCK_ENABLE), BM_SETCHECK, BST_UNCHECKED, 0);
                refreshToggle(true);
                break;
            case IDC_STYLE_DOCK:
                self->draft_.launcher_style = 1;
                SendMessageW(GetDlgItem(h, IDC_DOCK_ENABLE), BM_SETCHECK, BST_CHECKED, 0);
                refreshToggle(true);
                break;
            case IDC_SEARCH_TOP:      self->draft_.search_box_pos = 0; refreshToggle(true); break;
            case IDC_SEARCH_BOT:      self->draft_.search_box_pos = 1; refreshToggle(true); break;
            case IDC_CAT_FLAT:        self->draft_.categorize_results = false; refreshToggle(true); break;
            case IDC_CAT_GROUP:       self->draft_.categorize_results = true;  refreshToggle(true); break;
            case IDC_DIV_NONE:        self->draft_.header_divider = 0; refreshToggle(true); break;
            case IDC_DIV_SUBTLE:      self->draft_.header_divider = 1; refreshToggle(true); break;
            case IDC_DIV_FULL:        self->draft_.header_divider = 2; refreshToggle(true); break;
            case IDC_SEL_PILL:        self->draft_.selection_style = 0; refreshToggle(true); break;
            case IDC_SEL_TINT:        self->draft_.selection_style = 1; refreshToggle(true); break;
            case IDC_SEL_OUTLINE:     self->draft_.selection_style = 2; refreshToggle(true); break;
            case IDC_SEL_STRIPE:      self->draft_.selection_style = 3; refreshToggle(true); break;
            case IDC_SEL_GLOW:        self->draft_.selection_style = 4; refreshToggle(true); break;
            case IDC_CHIP_SOLID:      self->draft_.chip_style = 0; refreshToggle(false); break;
            case IDC_CHIP_SOFT:       self->draft_.chip_style = 1; refreshToggle(false); break;
            case IDC_CHIP_OUTLINE:    self->draft_.chip_style = 2; refreshToggle(false); break;
            case IDC_CHIP_TEXT:       self->draft_.chip_style = 3; refreshToggle(false); break;
            case IDC_CARET_THIN:      self->draft_.caret_style = 0; refreshToggle(false); break;
            case IDC_CARET_MED:       self->draft_.caret_style = 1; refreshToggle(false); break;
            case IDC_CARET_UNDER:     self->draft_.caret_style = 2; refreshToggle(false); break;
            case IDC_CARET_BLOCK:     self->draft_.caret_style = 3; refreshToggle(false); break;
            case IDC_SHOW_GEAR:
            case IDC_SHOW_SEARCH_ICON:
            case IDC_SHOW_TYPELABELS:
            case IDC_SHOW_ARROW:
            case IDC_SHOW_QUICKNUMS:
            case IDC_SHOW_PLACEHOLDER:
                self->showLivePreview(h, 1400);
                break;

            // Tab 3 Quick-Dock
            case IDC_DOCK_ENABLE: {
                bool on = (SendMessageW(GetDlgItem(h, IDC_DOCK_ENABLE), BM_GETCHECK, 0, 0) == BST_CHECKED);
                self->draft_.launcher_style = on ? 1 : 0;
                refreshToggle(false);
                break;
            }
            case IDC_DOCK_PILL:       self->draft_.dock_style = 0; refreshToggle(false); break;
            case IDC_DOCK_GHOST:      self->draft_.dock_style = 1; refreshToggle(false); break;
            case IDC_DOCK_ICONONLY:   self->draft_.dock_style = 2; refreshToggle(false); break;
            case IDC_DOCK_BELOW:      self->draft_.dock_position = 0; refreshToggle(false); break;
            case IDC_DOCK_ABOVE:      self->draft_.dock_position = 1; refreshToggle(false); break;
            case IDC_DOCK_ADD_ASK:    self->appendDockLine(h, L"Ask AI|internal:ask"); break;
            case IDC_DOCK_ADD_CB:     self->appendDockLine(h, L"Clipboard|internal:clipboard"); break;
            case IDC_DOCK_ADD_CALC:   self->appendDockLine(h, L"Calculator|calc.exe"); break;
            case IDC_DOCK_ADD_SET:    self->appendDockLine(h, L"Settings|internal:settings"); break;
            case IDC_DOCK_ADD_LOCK:   self->appendDockLine(h, L"Lock PC|internal:lock"); break;
            case IDC_DOCK_ADD_TERM:   self->appendDockLine(h, L"Terminal|wt.exe"); break;
            case IDC_DOCK_ADD_EDGE:   self->appendDockLine(h, L"Edge|msedge.exe"); break;
            case IDC_DOCK_RESET: {
                self->draft_.setDefaultDock();
                std::wstring txt;
                for (const auto& d : self->draft_.dock_items) txt += d.label + L"|" + d.action + L"\r\n";
                SetWindowTextW(GetDlgItem(h, IDC_DOCK_EDIT), txt.c_str());
                break;
            }

            // Tab 4 Icons (App Icon Studio)
            case IDC_ICON_MODE_BRAND: self->draft_.icon_mode = 0; refreshToggle(false); break;
            case IDC_ICON_MODE_GEN:   self->draft_.icon_mode = 1; refreshToggle(false); break;
            case IDC_ICON_MODE_SIL:   self->draft_.icon_mode = 2; refreshToggle(false); break;
            case IDC_ICON_MODE_HIDE:  self->draft_.icon_mode = 3; refreshToggle(false); break;
            case IDC_ICON_TINT_MONO:  self->draft_.icon_tint = 0; refreshToggle(false); break;
            case IDC_ICON_TINT_ACC:   self->draft_.icon_tint = 1; refreshToggle(false); break;
            case IDC_ICON_FIND_BTN:
                self->populateIconList(h, getEditText(GetDlgItem(h, IDC_ICON_SEARCH)));
                break;
            case IDC_ICON_CACHED_BTN:
                SetWindowTextW(GetDlgItem(h, IDC_ICON_SEARCH), L"");
                self->populateIconList(h, L"");
                break;
            case IDC_ICON_CLEAR_BTN:
                LineIcons::AppIconCache::instance().clearAll();
                self->draft_.icon_presets.clear();
                self->ctx_->config->icon_presets.clear();
                self->ctx_->config->save();
                self->populateIconList(h, L"");
                self->status_msg_ = L"Icon cache cleared. Icons will regenerate lazily on next use.";
                InvalidateRect(h, nullptr, TRUE);
                break;
            case IDC_ICON_RETRY_BTN:
                if (self->studio_selected_ >= 0 && self->studio_selected_ < (int)self->studio_apps_.size()) {
                    int nextP = (self->studio_apps_[self->studio_selected_].preset + 1) % 5;
                    self->applyStudioAppPreset(h, nextP);
                } else {
                    self->status_msg_ = L"Select an app in the list first to retry its line-art icon.";
                    InvalidateRect(h, nullptr, TRUE);
                }
                break;
            case IDC_ICON_PRESET_0:   self->applyStudioAppPreset(h, 0); break;
            case IDC_ICON_PRESET_1:   self->applyStudioAppPreset(h, 1); break;
            case IDC_ICON_PRESET_2:   self->applyStudioAppPreset(h, 2); break;
            case IDC_ICON_PRESET_3:   self->applyStudioAppPreset(h, 3); break;
            case IDC_ICON_PRESET_4:   self->applyStudioAppPreset(h, 4); break;

            // Tab 6 AI & Clipboard
            case IDC_AI_POS_BOT:      self->draft_.ai_input_pos = 1; refreshToggle(false); break;
            case IDC_AI_POS_TOP:      self->draft_.ai_input_pos = 0; refreshToggle(false); break;
            case IDC_CHAT_PILL:       self->draft_.chat_style = 0; refreshToggle(false); break;
            case IDC_CHAT_HAIRLINE:   self->draft_.chat_style = 1; refreshToggle(false); break;
            case IDC_CHAT_INDENT:     self->draft_.chat_style = 2; refreshToggle(false); break;
            case IDC_CODE_RECESSED:   self->draft_.chat_code_style = 0; refreshToggle(false); break;
            case IDC_CODE_OUTLINE:    self->draft_.chat_code_style = 1; refreshToggle(false); break;
            case IDC_SCROLL_THIN:     self->draft_.chat_scrollbar_style = 0; refreshToggle(false); break;
            case IDC_SCROLL_AUTO:     self->draft_.chat_scrollbar_style = 1; refreshToggle(false); break;
            case IDC_SCROLL_HIDE:     self->draft_.chat_scrollbar_style = 2; refreshToggle(false); break;
            case IDC_SPACE_COMPACT:   self->draft_.chat_line_spacing = 0; refreshToggle(false); break;
            case IDC_SPACE_COMFY:     self->draft_.chat_line_spacing = 1; refreshToggle(false); break;
            case IDC_SPACE_AIRY:      self->draft_.chat_line_spacing = 2; refreshToggle(false); break;

            case IDC_CLEAR_KEY:
                self->ctx_->config->gemini_api_key.clear();
                self->draft_.gemini_api_key.clear();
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

            case IDC_CB_CLEAR: {
                std::error_code ec;
                std::filesystem::remove(std::filesystem::path(getClipboardPath()), ec);
                if (self->ctx_->reload_config) self->ctx_->reload_config();
                self->status_msg_ = L"Clipboard history cleared.";
                InvalidateRect(h, nullptr, TRUE);
                break;
            }

            // General / Rules / Footer
            case IDC_ADD_FOLDER:
                self->browseAndAddFolder(h);
                break;

            case IDC_UNHIDE:
                self->ctx_->config->hidden_ids.clear();
                self->draft_.hidden_ids.clear();
                self->ctx_->config->save();
                self->status_msg_ = L"All hidden items restored.";
                InvalidateRect(h, nullptr, TRUE);
                break;

            case IDC_SAVE:
                self->saveFromControls(h);
                break;

            case IDC_OPEN_INI:
                ShellExecuteW(nullptr, L"open", L"notepad.exe", self->ctx_->config->ini_path.c_str(), nullptr, SW_SHOWNORMAL);
                break;

            case IDC_RESET:
                self->ctx_->config->setDefaults();
                self->ctx_->config->save();
                if (self->ctx_->reload_config) self->ctx_->reload_config();
                DestroyWindow(h);
                self->openWindow();
                break;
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
