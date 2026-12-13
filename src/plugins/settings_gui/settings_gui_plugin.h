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
#include <cstdint>
#include <cmath>
#include "../../core/plugin_api.h"
#include "../../core/config.h"
#include "../../core/shell_utils.h"
#include "../../core/http_utils.h"
#include "../../core/line_icons.h"
#include "../../core/markdown_renderer.h"

class SettingsGuiPlugin : public IPlugin {
    AppContext* ctx_ = nullptr;
    HWND dlg_ = nullptr;
    HWND tooltip_hwnd_ = nullptr;
    HWND preview_hwnd_ = nullptr;

    HFONT font_ui_ = nullptr;
    HFONT font_bold_ = nullptr;
    HFONT font_mono_ = nullptr;
    HBRUSH br_bg_ = nullptr;
    HBRUSH br_surface_ = nullptr;
    HBRUSH br_input_ = nullptr;

    // Double-buffer for zero-blink settings painting
    HDC dlg_buf_dc_ = nullptr;
    HBITMAP dlg_buf_bmp_ = nullptr;
    HBITMAP dlg_buf_old_ = nullptr;
    int dlg_buf_w_ = 0;
    int dlg_buf_h_ = 0;

    // 32-bit DIB buffer for smooth anti-aliased UpdateLayeredWindow live preview
    HDC prev_buf_dc_ = nullptr;
    HBITMAP prev_buf_bmp_ = nullptr;
    HBITMAP prev_buf_old_ = nullptr;
    void* prev_buf_bits_ = nullptr;
    int prev_buf_w_ = 0;
    int prev_buf_h_ = 0;

    int active_tab_ = 0; // 0: General, 1: Themes & Look, 2: Layout & UI, 3: Quick-Dock, 4: Icons, 5: Search & Rules, 6: AI & Clipboard
    std::wstring status_msg_;

    // Live draft config synced with controls & live preview (committed on Save & Apply)
    AppConfig draft_;

    // Exit-safe live model dropdown fetch state (prevents use-after-free on exit mid-fetch)
    struct ModelsState {
        std::mutex mtx;
        std::vector<std::wstring> models;
        std::wstring status;
        std::atomic<bool> alive{ true };
    };
    std::shared_ptr<ModelsState> models_state_;
    std::vector<std::wstring> all_fetched_models_;
    bool models_loaded_once_ = false;
    bool models_loading_ = false;
    std::vector<std::wstring> visible_order_models_;
    int model_drag_idx_ = -1;
    int cat_drag_idx_ = -1;
    bool syncing_cat_edits_ = false;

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
        IDC_WIN_KEY,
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
        IDC_CARET_FOCUS,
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
        IDC_ICON_IMPORT_BTN,
        IDC_ICON_RESET_IMG_BTN,

        // Tab 5: Search & Rules
        IDC_FOLDERS = 640,
        IDC_ADD_FOLDER,
        IDC_BANGS,
        IDC_CMDS,
        IDC_CAT_ORDER,
        IDC_CAT_UP,
        IDC_CAT_DOWN,
        IDC_CAT_RESET,
        IDC_LIM_APPS,
        IDC_LIM_SETTINGS,
        IDC_LIM_FILES,
        IDC_LIM_COMMANDS,
        IDC_LIM_OTHER,

        // Tab 6: AI & Clipboard
        IDC_API_KEY = 660,
        IDC_API_STATUS,
        IDC_CLEAR_KEY,
        IDC_TIER_FREE,
        IDC_TIER_ALL,
        IDC_TIER_PAID,
        IDC_AI_MODEL,
        IDC_MODEL_USAGE,
        IDC_REFRESH_MODELS,
        IDC_MODEL_STATUS,
        IDC_AI_AUTO_FALLBACK,
        IDC_AI_WEB_SEARCH,
        IDC_AI_FALLBACKS,
        IDC_MODEL_UP,
        IDC_MODEL_DOWN,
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

    static RECT getWorkAreaForWindow(HWND ref) {
        HMONITOR mon = ref ? MonitorFromWindow(ref, MONITOR_DEFAULTTONEAREST)
                           : MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (mon && GetMonitorInfoW(mon, &mi)) return mi.rcWork;
        return RECT{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    }

    static void openInNotepadQuoted(const std::wstring& path) {
        if (path.empty()) return;
        std::wstring args = L"\"" + path + L"\"";
        ShellExecuteW(nullptr, L"open", L"notepad.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    }

public:
    ~SettingsGuiPlugin() override {
        if (models_state_) models_state_->alive.store(false, std::memory_order_release);
        if (dlg_ && IsWindow(dlg_)) {
            DestroyWindow(dlg_);
        }
        destroyPreviewWindow();
        destroyDlgBuffer();
        cleanupThemeResources();
    }

    std::wstring name() const override { return L"Settings GUI"; }
    void init(AppContext& ctx) override { ctx_ = &ctx; }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (active_chip.has_value() || text.empty() || !ctx_ || !ctx_->config) return;
        int sc = fuzzyScore(toLower(text), L"QuickPalette Settings");
        if (sc > 0) {
            SearchResult r;
            r.id = L"internal:settings_gui";
            r.title = L"QuickPalette Settings";
            r.subtitle = L"";
            r.category = L"Commands";
            r.badge = L"CFG";
            r.dock_action = L"internal:settings";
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
        if (len <= 0) return L"";
        std::wstring s(static_cast<size_t>(len), L'\0');
        int got = GetWindowTextW(h, s.data(), len + 1);
        if (got >= 0 && static_cast<size_t>(got) < s.size()) s.resize(static_cast<size_t>(got));
        return s;
    }

    static std::wstring getHistoryPath() {
        return (std::filesystem::path(AppConfig::getExeDir()) / L"ai_history.txt").wstring();
    }

    static std::wstring getSessionsPath() {
        return (std::filesystem::path(AppConfig::getExeDir()) / L"ai_sessions.dat").wstring();
    }

    static std::wstring getAiImagesDirPath() {
        return (std::filesystem::path(AppConfig::getExeDir()) / L"ai_images").wstring();
    }

    static std::wstring getClipboardPath() {
        return (std::filesystem::path(AppConfig::getExeDir()) / L"clipboard_history.dat").wstring();
    }

    static std::wstring getClipboardImagesDirPath() {
        return (std::filesystem::path(AppConfig::getExeDir()) / L"clipboard_images").wstring();
    }

    static COLORREF shadeColor(COLORREF c, int delta) {
        int r = std::clamp(static_cast<int>(GetRValue(c)) + delta, 0, 255);
        int g = std::clamp(static_cast<int>(GetGValue(c)) + delta, 0, 255);
        int b = std::clamp(static_cast<int>(GetBValue(c)) + delta, 0, 255);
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

    void addTooltip(HWND parent, HWND target, const wchar_t* hint) {
        if (!tooltip_hwnd_ || !target || !hint || !hint[0]) return;
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        ti.hwnd = parent;
        ti.uId = reinterpret_cast<UINT_PTR>(target);
        ti.lpszText = const_cast<LPWSTR>(hint);
        SendMessageW(tooltip_hwnd_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
    }

    void setStatus(HWND h, const std::wstring& msg) {
        status_msg_ = msg;
        RECT rc{};
        GetClientRect(h, &rc);
        RECT stRc{ SIDEBAR_W + 2, rc.bottom - FOOTER_H + 2, rc.right - 450, rc.bottom - 2 };
        InvalidateRect(h, &stRc, FALSE);
    }

    void repaintButtons(HWND h, std::initializer_list<int> ids) {
        for (int id : ids) {
            HWND c = GetDlgItem(h, id);
            if (c) InvalidateRect(c, nullptr, FALSE);
        }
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
                    std::wstring low = AppConfig::normalizeModelId(id);
                    bool skipNonChat = (low.find(L"embedding") != std::wstring::npos ||
                                        low.find(L"-image") != std::wstring::npos ||
                                        low.find(L"image-") != std::wstring::npos ||
                                        low.find(L"-tts") != std::wstring::npos ||
                                        low.find(L"imagen") != std::wstring::npos ||
                                        low.find(L"veo") != std::wstring::npos);
                    if (!id.empty() && !skipNonChat && seen.insert(id).second) {
                        if (low.rfind(L"gemini", 0) == 0) geminiModels.push_back(id);
                        else otherModels.push_back(id);
                    }
                }
            }
            pos = q2 + 1;
        }

        geminiModels.insert(geminiModels.end(), otherModels.begin(), otherModels.end());
        return geminiModels;
    }

    void updateModelUsageLabel(HWND h) {
        HWND lbl = GetDlgItem(h, IDC_MODEL_USAGE);
        if (!lbl) return;
        std::wstring m = AppConfig::normalizeModelId(getEditText(GetDlgItem(h, IDC_AI_MODEL)));
        if (m.empty()) m = AppConfig::normalizeModelId(draft_.gemini_model);

        std::wstring text;
        if (ctx_ && ctx_->get_ai_model_usage_summary) {
            text = L"Quota: " + ctx_->get_ai_model_usage_summary(m);
        } else {
            ModelQuotaSpec q = draft_.getModelQuotaSpec(m);
            text = q.is_free
                ? (L"Free: " + std::to_wstring(q.rpm) + L" RPM \u00B7 " + std::to_wstring(q.rpd) + L"/day")
                : L"Paid tier model";
        }
        SetWindowTextW(lbl, text.c_str());
    }

    void mergeFetchedModelsIntoOrder() {
        std::set<std::wstring> seen;
        std::vector<std::wstring> merged;
        auto push = [&](const std::wstring& raw) {
            std::wstring m = AppConfig::normalizeModelId(raw);
            if (!m.empty() && seen.insert(m).second) merged.push_back(std::move(m));
        };
        for (const auto& m : draft_.ai_fallback_models) push(m);
        for (const auto& m : all_fetched_models_) push(m);
        draft_.ai_fallback_models = std::move(merged);
    }

    void syncOrderListBox(HWND h, int selectIdx = -1) {
        HWND lb = GetDlgItem(h, IDC_AI_FALLBACKS);
        if (!lb) return;
        SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
        SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < visible_order_models_.size(); ++i) {
            std::wstring row = std::to_wstring(i + 1) + L".  " + visible_order_models_[i];
            SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        }
        if (selectIdx >= 0 && selectIdx < static_cast<int>(visible_order_models_.size())) {
            SendMessageW(lb, LB_SETCURSEL, static_cast<WPARAM>(selectIdx), 0);
        }
        SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(lb, nullptr, FALSE);
    }

    void reorderVisibleModel(HWND h, int fromIdx, int toIdx) {
        int n = static_cast<int>(visible_order_models_.size());
        if (fromIdx < 0 || fromIdx >= n || toIdx < 0 || toIdx >= n || fromIdx == toIdx) return;

        std::wstring moved = visible_order_models_[static_cast<size_t>(fromIdx)];
        visible_order_models_.erase(visible_order_models_.begin() + fromIdx);
        visible_order_models_.insert(visible_order_models_.begin() + toIdx, moved);

        // Write visible order back into draft_.ai_fallback_models while preserving hidden-tier models
        std::set<std::wstring> visSet(visible_order_models_.begin(), visible_order_models_.end());
        std::vector<std::wstring> updated;
        updated.reserve(draft_.ai_fallback_models.size() + visible_order_models_.size());
        size_t visPos = 0;
        for (const auto& m : draft_.ai_fallback_models) {
            std::wstring norm = AppConfig::normalizeModelId(m);
            if (visSet.count(norm) > 0) {
                if (visPos < visible_order_models_.size()) {
                    updated.push_back(visible_order_models_[visPos++]);
                }
            } else if (!norm.empty()) {
                updated.push_back(norm);
            }
        }
        while (visPos < visible_order_models_.size()) {
            updated.push_back(visible_order_models_[visPos++]);
        }
        draft_.ai_fallback_models = std::move(updated);

        syncOrderListBox(h, toIdx);

        // Keep Active Model dropdown in the exact same order
        HWND combo = GetDlgItem(h, IDC_AI_MODEL);
        if (combo) {
            std::wstring cur = AppConfig::normalizeModelId(getEditText(combo));
            SendMessageW(combo, CB_RESETCONTENT, 0, 0);
            int matchIdx = -1;
            for (int i = 0; i < static_cast<int>(visible_order_models_.size()); ++i) {
                SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(visible_order_models_[static_cast<size_t>(i)].c_str()));
                if (visible_order_models_[static_cast<size_t>(i)] == cur) matchIdx = i;
            }
            if (matchIdx >= 0) SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(matchIdx), 0);
            else if (!visible_order_models_.empty()) SendMessageW(combo, CB_SETCURSEL, 0, 0);
        }
    }

    static LRESULT CALLBACK modelOrderListProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<SettingsGuiPlugin*>(GetPropW(h, L"QPSelf"));
        auto oldProc = reinterpret_cast<WNDPROC>(GetPropW(h, L"QPOldProc"));
        if (!self || !oldProc) return DefWindowProcW(h, msg, wp, lp);

        switch (msg) {
        case WM_LBUTTONDOWN: {
            LRESULT lr = CallWindowProcW(oldProc, h, msg, wp, lp);
            DWORD pt = MAKELPARAM(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
            LRESULT hit = SendMessageW(h, LB_ITEMFROMPOINT, 0, pt);
            if (HIWORD(hit) == 0) {
                int idx = LOWORD(hit);
                if (idx >= 0 && idx < static_cast<int>(self->visible_order_models_.size())) {
                    self->model_drag_idx_ = idx;
                    SetCapture(h);
                }
            }
            return lr;
        }
        case WM_MOUSEMOVE: {
            if (self->model_drag_idx_ >= 0 && (wp & MK_LBUTTON)) {
                int count = static_cast<int>(self->visible_order_models_.size());
                if (count > 1) {
                    short y = static_cast<short>(HIWORD(lp));
                    LRESULT hit = SendMessageW(h, LB_ITEMFROMPOINT, 0, MAKELPARAM(8, std::max<short>(2, y)));
                    int target = std::clamp(static_cast<int>(LOWORD(hit)), 0, count - 1);
                    if (target != self->model_drag_idx_) {
                        self->reorderVisibleModel(GetParent(h), self->model_drag_idx_, target);
                        self->model_drag_idx_ = target;
                    }
                }
                return 0;
            }
            break;
        }
        case WM_LBUTTONUP:
        case WM_CAPTURECHANGED:
            if (self->model_drag_idx_ >= 0) {
                self->model_drag_idx_ = -1;
                if (GetCapture() == h) ReleaseCapture();
            }
            break;
        case WM_NCDESTROY:
            RemovePropW(h, L"QPSelf");
            RemovePropW(h, L"QPOldProc");
            break;
        }
        return CallWindowProcW(oldProc, h, msg, wp, lp);
    }

    void syncCategoryOrderListBox(HWND h, int selectIdx = -1) {
        HWND lb = GetDlgItem(h, IDC_CAT_ORDER);
        if (!lb) return;
        if (draft_.category_order.empty()) {
            draft_.category_order = AppConfig::defaultCategoryOrder();
        }
        if (selectIdx < 0) {
            selectIdx = static_cast<int>(SendMessageW(lb, LB_GETCURSEL, 0, 0));
        }

        SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
        SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < draft_.category_order.size(); ++i) {
            const std::wstring& key = draft_.category_order[i];
            int cap = draft_.getCategoryLimit(key);
            std::wstring capTag = (cap <= 0) ? L"Off" : (L"Max " + std::to_wstring(cap));
            std::wstring row = std::to_wstring(i + 1) + L".  " +
                AppConfig::categoryDisplayName(key) + L"  (" + capTag + L")";
            SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        }
        int n = static_cast<int>(draft_.category_order.size());
        if (n > 0) {
            int clampedSel = (selectIdx >= 0 && selectIdx < n) ? selectIdx : 0;
            SendMessageW(lb, LB_SETCURSEL, static_cast<WPARAM>(clampedSel), 0);
        }
        SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(lb, nullptr, FALSE);
    }

    void syncCategoryLimitEditsFromDraft(HWND h) {
        syncing_cat_edits_ = true;
        auto setNum = [&](int id, int v) {
            HWND ed = GetDlgItem(h, id);
            if (ed) SetWindowTextW(ed, std::to_wstring(std::clamp(v, 0, 10)).c_str());
        };
        setNum(IDC_LIM_APPS,     draft_.limit_apps);
        setNum(IDC_LIM_SETTINGS, draft_.limit_settings);
        setNum(IDC_LIM_FILES,    draft_.limit_files);
        setNum(IDC_LIM_COMMANDS, draft_.limit_commands);
        setNum(IDC_LIM_OTHER,    draft_.limit_other);
        syncing_cat_edits_ = false;
    }

    void reorderCategory(HWND h, int fromIdx, int toIdx) {
        int n = static_cast<int>(draft_.category_order.size());
        if (fromIdx < 0 || fromIdx >= n || toIdx < 0 || toIdx >= n || fromIdx == toIdx) return;

        std::wstring moved = draft_.category_order[static_cast<size_t>(fromIdx)];
        draft_.category_order.erase(draft_.category_order.begin() + fromIdx);
        draft_.category_order.insert(draft_.category_order.begin() + toIdx, moved);
        syncCategoryOrderListBox(h, toIdx);
    }

    static LRESULT CALLBACK catOrderListProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<SettingsGuiPlugin*>(GetPropW(h, L"QPCatSelf"));
        auto oldProc = reinterpret_cast<WNDPROC>(GetPropW(h, L"QPCatOldProc"));
        if (!self || !oldProc) return DefWindowProcW(h, msg, wp, lp);

        switch (msg) {
        case WM_LBUTTONDOWN: {
            LRESULT lr = CallWindowProcW(oldProc, h, msg, wp, lp);
            DWORD pt = MAKELPARAM(static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)));
            LRESULT hit = SendMessageW(h, LB_ITEMFROMPOINT, 0, pt);
            if (HIWORD(hit) == 0) {
                int idx = LOWORD(hit);
                if (idx >= 0 && idx < static_cast<int>(self->draft_.category_order.size())) {
                    self->cat_drag_idx_ = idx;
                    SetCapture(h);
                }
            }
            return lr;
        }
        case WM_MOUSEMOVE: {
            if (self->cat_drag_idx_ >= 0 && (wp & MK_LBUTTON)) {
                int count = static_cast<int>(self->draft_.category_order.size());
                if (count > 1) {
                    short y = static_cast<short>(HIWORD(lp));
                    LRESULT hit = SendMessageW(h, LB_ITEMFROMPOINT, 0, MAKELPARAM(8, std::max<short>(2, y)));
                    int target = std::clamp(static_cast<int>(LOWORD(hit)), 0, count - 1);
                    if (target != self->cat_drag_idx_) {
                        self->reorderCategory(GetParent(h), self->cat_drag_idx_, target);
                        self->cat_drag_idx_ = target;
                    }
                }
                return 0;
            }
            break;
        }
        case WM_LBUTTONUP:
        case WM_CAPTURECHANGED:
            if (self->cat_drag_idx_ >= 0) {
                self->cat_drag_idx_ = -1;
                if (GetCapture() == h) ReleaseCapture();
            }
            break;
        case WM_NCDESTROY:
            RemovePropW(h, L"QPCatSelf");
            RemovePropW(h, L"QPCatOldProc");
            break;
        }
        return CallWindowProcW(oldProc, h, msg, wp, lp);
    }

    void rebuildModelComboForTier(HWND h, bool updateStatusLine = true) {
        HWND combo = GetDlgItem(h, IDC_AI_MODEL);
        if (!combo) return;

        mergeFetchedModelsIntoOrder();

        std::wstring current = AppConfig::normalizeModelId(getEditText(combo));
        if (current.empty()) current = AppConfig::normalizeModelId(draft_.gemini_model);

        visible_order_models_.clear();
        std::set<std::wstring> seen;
        int freeCnt = 0, paidCnt = 0;

        auto consider = [&](const std::wstring& raw) {
            std::wstring m = AppConfig::normalizeModelId(raw);
            if (m.empty() || !seen.insert(m).second) return;
            bool isFree = draft_.getModelQuotaSpec(m).is_free;
            if (isFree) freeCnt++; else paidCnt++;
            if (draft_.isModelAllowedByTier(m, draft_.ai_model_tier)) {
                visible_order_models_.push_back(m);
            }
        };

        for (const auto& m : draft_.ai_fallback_models) consider(m);
        consider(draft_.gemini_model);

        SendMessageW(combo, CB_RESETCONTENT, 0, 0);
        int matchIdx = -1;
        for (int i = 0; i < static_cast<int>(visible_order_models_.size()); ++i) {
            SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(visible_order_models_[static_cast<size_t>(i)].c_str()));
            if (visible_order_models_[static_cast<size_t>(i)] == current) matchIdx = i;
        }
        if (matchIdx >= 0) {
            SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(matchIdx), 0);
        } else if (!visible_order_models_.empty()) {
            SendMessageW(combo, CB_SETCURSEL, 0, 0);
        } else if (!current.empty()) {
            SetWindowTextW(combo, current.c_str());
        }

        syncOrderListBox(h, (matchIdx >= 0) ? matchIdx : 0);

        if (updateStatusLine && !all_fetched_models_.empty()) {
            const wchar_t* tierLbl = (draft_.ai_model_tier == 0) ? L"Free Only"
                                   : (draft_.ai_model_tier == 2 ? L"Paid Only" : L"All");
            std::wstring msg = L"Showing " + std::to_wstring(visible_order_models_.size()) + L" (" + tierLbl +
                L") \u00B7 " + std::to_wstring(freeCnt) + L" Free, " + std::to_wstring(paidCnt) + L" Paid from API.";
            SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), msg.c_str());
        }
        updateModelUsageLabel(h);
    }

    void refreshAvailableModels(HWND h) {
        if (!h || models_loading_ || !ctx_ || !ctx_->config) return;

        std::wstring apiKey = HttpUtils::sanitizeApiKey(getEditText(GetDlgItem(h, IDC_API_KEY)));
        if (apiKey.empty()) apiKey = HttpUtils::sanitizeApiKey(ctx_->config->gemini_api_key);

        if (apiKey.empty()) {
            SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), L"Enter & save your Gemini API key first to load live models.");
            return;
        }

        if (!models_state_) models_state_ = std::make_shared<ModelsState>();
        models_loading_ = true;
        SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), L"Fetching available models from Gemini API...");
        auto mState = models_state_;

        std::thread([h, apiKey, mState]() {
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
            if (!mState || !mState->alive.load(std::memory_order_acquire)) return;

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
                msg = parsed.empty()
                    ? L"No generateContent chat models returned for this API key."
                    : (L"Loaded " + std::to_wstring(parsed.size()) + L" chat models from your API.");
            }

            {
                std::lock_guard<std::mutex> lock(mState->mtx);
                mState->models = std::move(parsed);
                mState->status = std::move(msg);
            }

            if (mState->alive.load(std::memory_order_acquire) && IsWindow(h)) {
                PostMessageW(h, WM_MODELS_LOADED, 0, 0);
            }
        }).detach();
    }

    void applyLoadedModelsToCombo(HWND h) {
        models_loading_ = false;
        models_loaded_once_ = true;
        if (!models_state_) return;

        std::vector<std::wstring> list;
        std::wstring status;
        {
            std::lock_guard<std::mutex> lock(models_state_->mtx);
            list = models_state_->models;
            status = models_state_->status;
        }

        if (!list.empty()) {
            all_fetched_models_ = std::move(list);
            rebuildModelComboForTier(h, true);
        } else {
            SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), status.c_str());
        }
    }
    // ==================== APP ICON STUDIO HELPERS ====================
    static std::wstring formatStudioRow(const LineIcons::CachedAppInfo& app) {
        std::wstring row = app.title + L"  [" + LineIcons::AppIconCache::presetName(app.preset);
        if (app.has_custom_image) row += L" \u00B7 Custom";
        row += L"]";
        return row;
    }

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
                bool isCust = LineIcons::AppIconCache::instance().hasCustomSource(key);
                studio_apps_.push_back({ key, r.title, r.shell_path, preset, isCust });
                if (studio_apps_.size() >= 40) break;
            }
        }

        HWND lb = GetDlgItem(h, IDC_ICON_LIST);
        if (!lb) return;
        SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
        SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (const auto& app : studio_apps_) {
            std::wstring row = formatStudioRow(app);
            SendMessageW(lb, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
        }
        if (!studio_apps_.empty()) {
            studio_selected_ = 0;
            SendMessageW(lb, LB_SETCURSEL, 0, 0);
        }
        SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(lb, nullptr, FALSE);
        InvalidateRect(h, &icon_preview_box_, FALSE);
    }

    void updateStudioListRow(HWND h, int idx) {
        if (idx < 0 || idx >= static_cast<int>(studio_apps_.size())) return;
        HWND lb = GetDlgItem(h, IDC_ICON_LIST);
        if (!lb) return;
        std::wstring row = formatStudioRow(studio_apps_[static_cast<size_t>(idx)]);
        SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
        SendMessageW(lb, LB_DELETESTRING, static_cast<WPARAM>(idx), 0);
        SendMessageW(lb, LB_INSERTSTRING, static_cast<WPARAM>(idx), reinterpret_cast<LPARAM>(row.c_str()));
        SendMessageW(lb, LB_SETCURSEL, static_cast<WPARAM>(idx), 0);
        SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(lb, nullptr, FALSE);
        InvalidateRect(h, &icon_preview_box_, FALSE);
    }

    void applyStudioAppPreset(HWND h, int newPreset) {
        if (!ctx_ || !ctx_->config) return;
        if (studio_selected_ < 0 || studio_selected_ >= static_cast<int>(studio_apps_.size())) {
            setStatus(h, L"Select an app in the list first (or search for an app name).");
            return;
        }
        auto& app = studio_apps_[static_cast<size_t>(studio_selected_)];
        app.preset = std::clamp(newPreset, 0, 4);
        LineIcons::AppIconCache::instance().retryAppIcon(app.title, app.shell_path, app.preset);

        draft_.icon_presets[app.key] = app.preset;
        ctx_->config->icon_presets[app.key] = app.preset;
        ctx_->config->save();

        updateStudioListRow(h, studio_selected_);
        setStatus(h, L"Updated icon for " + app.title + L" -> " + LineIcons::AppIconCache::presetName(app.preset));
    }

    void importCustomStudioImage(HWND h) {
        if (!ctx_ || !ctx_->config) return;
        if (studio_selected_ < 0 || studio_selected_ >= static_cast<int>(studio_apps_.size())) {
            setStatus(h, L"Select an app in the list first, then click Load Image...");
            return;
        }
        std::wstring imgPath = ShellUtils::pickImageFileDialog(h);
        if (imgPath.empty()) return;

        auto& app = studio_apps_[static_cast<size_t>(studio_selected_)];
        int usePreset = (app.preset == 4) ? 0 : app.preset;
        if (LineIcons::AppIconCache::instance().importCustomImage(app.title, app.shell_path, imgPath, usePreset)) {
            app.preset = usePreset;
            app.has_custom_image = true;
            draft_.icon_presets[app.key] = app.preset;
            ctx_->config->icon_presets[app.key] = app.preset;
            ctx_->config->save();
            updateStudioListRow(h, studio_selected_);
            setStatus(h, L"Converted custom image into line-art icon for " + app.title + L"!");
        } else {
            setStatus(h, L"Could not read that image file. Try a PNG, JPG, ICO, or BMP.");
        }
    }

    void resetCustomStudioImage(HWND h) {
        if (!ctx_ || !ctx_->config) return;
        if (studio_selected_ < 0 || studio_selected_ >= static_cast<int>(studio_apps_.size())) {
            setStatus(h, L"Select an app in the list first.");
            return;
        }
        auto& app = studio_apps_[static_cast<size_t>(studio_selected_)];
        app.preset = 0;
        app.has_custom_image = false;
        LineIcons::AppIconCache::instance().resetCustomImage(app.title, app.shell_path, 0);
        draft_.icon_presets.erase(app.key);
        ctx_->config->icon_presets.erase(app.key);
        ctx_->config->save();
        updateStudioListRow(h, studio_selected_);
        setStatus(h, L"Reset " + app.title + L" back to its default Windows icon.");
    }

    // ==================== BUFFER & THEME RESOURCES ====================
    void destroyDlgBuffer() {
        if (dlg_buf_dc_) {
            if (dlg_buf_old_) SelectObject(dlg_buf_dc_, dlg_buf_old_);
            if (dlg_buf_bmp_) DeleteObject(dlg_buf_bmp_);
            DeleteDC(dlg_buf_dc_);
        }
        dlg_buf_dc_ = nullptr;
        dlg_buf_bmp_ = nullptr;
        dlg_buf_old_ = nullptr;
        dlg_buf_w_ = dlg_buf_h_ = 0;
    }

    HDC ensureDlgBuffer(HDC refDC, int w, int h) {
        if (dlg_buf_dc_ && dlg_buf_bmp_ && dlg_buf_w_ == w && dlg_buf_h_ == h) return dlg_buf_dc_;
        destroyDlgBuffer();
        dlg_buf_dc_ = CreateCompatibleDC(refDC);
        if (!dlg_buf_dc_) return nullptr;
        dlg_buf_bmp_ = CreateCompatibleBitmap(refDC, w, h);
        if (!dlg_buf_bmp_) {
            destroyDlgBuffer();
            return nullptr;
        }
        dlg_buf_old_ = static_cast<HBITMAP>(SelectObject(dlg_buf_dc_, dlg_buf_bmp_));
        dlg_buf_w_ = w;
        dlg_buf_h_ = h;
        return dlg_buf_dc_;
    }

    void destroyPrevBuffer() {
        if (prev_buf_dc_) {
            if (prev_buf_old_) SelectObject(prev_buf_dc_, prev_buf_old_);
            if (prev_buf_bmp_) DeleteObject(prev_buf_bmp_);
            DeleteDC(prev_buf_dc_);
        }
        prev_buf_dc_ = nullptr;
        prev_buf_bmp_ = nullptr;
        prev_buf_old_ = nullptr;
        prev_buf_bits_ = nullptr;
        prev_buf_w_ = prev_buf_h_ = 0;
    }

    bool ensurePrevBuffer(int w, int h) {
        if (prev_buf_dc_ && prev_buf_bmp_ && prev_buf_bits_ && prev_buf_w_ == w && prev_buf_h_ == h) return true;
        destroyPrevBuffer();
        HDC screenDC = GetDC(nullptr);
        prev_buf_dc_ = CreateCompatibleDC(screenDC);
        ReleaseDC(nullptr, screenDC);
        if (!prev_buf_dc_) return false;

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        prev_buf_bmp_ = CreateDIBSection(prev_buf_dc_, &bmi, DIB_RGB_COLORS, &prev_buf_bits_, nullptr, 0);
        if (!prev_buf_bmp_ || !prev_buf_bits_) {
            destroyPrevBuffer();
            return false;
        }
        prev_buf_old_ = static_cast<HBITMAP>(SelectObject(prev_buf_dc_, prev_buf_bmp_));
        prev_buf_w_ = w;
        prev_buf_h_ = h;
        return true;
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

    // ==================== SMOOTH 32-BIT LIVE PALETTE PREVIEW ====================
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
        if (preview_hwnd_) {
            ShellUtils::preparePerPixelLayeredWindow(preview_hwnd_);
        }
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
        destroyPrevBuffer();
    }

    void syncDraftFromControls(HWND h) {
        if (!h) return;
        draft_.anim_speed = std::clamp(static_cast<int>(SendMessageW(GetDlgItem(h, IDC_SLD_ANIMSPEED), TBM_GETPOS, 0, 0)), 1, 10);
        draft_.win_width = std::clamp(static_cast<int>(SendMessageW(GetDlgItem(h, IDC_SLD_WIDTH), TBM_GETPOS, 0, 0)), 450, 1000);
        draft_.header_height = std::clamp(static_cast<int>(SendMessageW(GetDlgItem(h, IDC_SLD_HDR_H), TBM_GETPOS, 0, 0)), 42, 80);
        draft_.row_height = std::clamp(static_cast<int>(SendMessageW(GetDlgItem(h, IDC_SLD_ROW_H), TBM_GETPOS, 0, 0)), 34, 64);
        draft_.row_gap = std::clamp(static_cast<int>(SendMessageW(GetDlgItem(h, IDC_SLD_ROWGAP), TBM_GETPOS, 0, 0)), 0, 8);
        draft_.corner_radius = std::clamp(static_cast<int>(SendMessageW(GetDlgItem(h, IDC_SLD_RADIUS), TBM_GETPOS, 0, 0)), 0, 24);
        draft_.item_radius = std::clamp(static_cast<int>(SendMessageW(GetDlgItem(h, IDC_SLD_ITEMRAD), TBM_GETPOS, 0, 0)), 0, 18);
        draft_.opacity = std::clamp(static_cast<int>(SendMessageW(GetDlgItem(h, IDC_SLD_OPACITY), TBM_GETPOS, 0, 0)), 140, 255);
        draft_.y_offset_percent = std::clamp(static_cast<int>(SendMessageW(GetDlgItem(h, IDC_SLD_YPOS), TBM_GETPOS, 0, 0)), 0, 45);
        draft_.font_size = std::clamp(static_cast<int>(SendMessageW(GetDlgItem(h, IDC_SLD_FONTSIZE), TBM_GETPOS, 0, 0)), 12, 22);
        draft_.icon_size = std::clamp(static_cast<int>(SendMessageW(GetDlgItem(h, IDC_SLD_ICONSZ), TBM_GETPOS, 0, 0)), 12, 22);
        draft_.chat_max_height_pct = std::clamp(static_cast<int>(SendMessageW(GetDlgItem(h, IDC_SLD_CHATH), TBM_GETPOS, 0, 0)), 35, 80);

        draft_.glass_blur = (SendMessageW(GetDlgItem(h, IDC_BLUR), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.bg_color = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_BGCOLOR)), draft_.bg_color);
        draft_.accent_color = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_ACCENT)), draft_.accent_color);
        draft_.custom_text_color_enabled = (SendMessageW(GetDlgItem(h, IDC_CUSTOM_TXT_CHK), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.text_color = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_TXTCOLOR)), draft_.text_color);

        HWND ffCombo = GetDlgItem(h, IDC_FONT_FAMILY);
        if (ffCombo) {
            int sel = static_cast<int>(SendMessageW(ffCombo, CB_GETCURSEL, 0, 0));
            if (sel >= 0) {
                wchar_t buf[128]{};
                if (SendMessageW(ffCombo, CB_GETLBTEXT, static_cast<WPARAM>(sel), reinterpret_cast<LPARAM>(buf)) != CB_ERR) {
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

        auto setVal = [&](int id, const std::wstring& s) {
            HWND c = GetDlgItem(h, id);
            if (c && getEditText(c) != s) SetWindowTextW(c, s.c_str());
        };
        setVal(IDC_VAL_ANIMSPEED, std::to_wstring(draft_.anim_speed) + L" / 10");
        setVal(IDC_VAL_WIDTH,     std::to_wstring(draft_.win_width) + L" px");
        setVal(IDC_VAL_HDR_H,     std::to_wstring(draft_.header_height) + L" px");
        setVal(IDC_VAL_ROW_H,     std::to_wstring(draft_.row_height) + L" px");
        setVal(IDC_VAL_ROWGAP,    std::to_wstring(draft_.row_gap) + L" px");
        setVal(IDC_VAL_RADIUS,    std::to_wstring(draft_.corner_radius) + L" px");
        setVal(IDC_VAL_ITEMRAD,   std::to_wstring(draft_.item_radius) + L" px");
        setVal(IDC_VAL_OPACITY,   std::to_wstring(draft_.opacity));
        setVal(IDC_VAL_YPOS,      std::to_wstring(draft_.y_offset_percent) + L"%");
        setVal(IDC_VAL_FONTSIZE,  std::to_wstring(draft_.font_size) + L" px");
        setVal(IDC_VAL_ICONSZ,    std::to_wstring(draft_.icon_size) + L" px");
        setVal(IDC_VAL_CHATH,     std::to_wstring(draft_.chat_max_height_pct) + L"%");
    }

    void showLivePreview(HWND h, int autoHideMs = 0) {
        syncDraftFromControls(h);
        ensurePreviewWindow();
        if (!preview_hwnd_) return;

        RECT workRc = getWorkAreaForWindow(h);
        int workW = std::max(360, static_cast<int>(workRc.right - workRc.left));
        int workH = std::max(240, static_cast<int>(workRc.bottom - workRc.top));

        int dockExtra = (draft_.launcher_style == 1) ? 46 : 0;
        int catExtra = draft_.categorize_results ? 48 : 0;
        int rowStep = draft_.row_height + draft_.row_gap;
        int w = std::min(draft_.win_width, std::max(360, workW - 16));
        int totalH = draft_.header_height + dockExtra + catExtra + (rowStep * 3) + 26;
        if (!ensurePrevBuffer(w, totalH)) return;

        renderPreviewToBuffer(w, totalH);

        int x = workRc.left + (workW - w) / 2;
        int offsetPx = (workH * std::clamp(draft_.y_offset_percent, 0, 45)) / 100;
        int minY = static_cast<int>(workRc.top);
        int maxY = std::max(minY, static_cast<int>(workRc.bottom) - totalH);
        int y = (draft_.search_box_pos == 1)
            ? std::clamp(static_cast<int>(workRc.bottom) - offsetPx - totalH, minY, maxY)
            : std::clamp(minY + offsetPx, minY, maxY);

        POINT ptDst{ x, y };
        SIZE szWnd{ w, totalH };
        POINT ptSrc{ 0, 0 };
        BLENDFUNCTION bf{ AC_SRC_OVER, 0, static_cast<BYTE>(draft_.opacity), AC_SRC_ALPHA };

        HDC screenDC = GetDC(nullptr);
        UpdateLayeredWindow(preview_hwnd_, screenDC, &ptDst, &szWnd, prev_buf_dc_, &ptSrc, 0, &bf, ULW_ALPHA);
        ReleaseDC(nullptr, screenDC);
        ShowWindow(preview_hwnd_, SW_SHOWNOACTIVATE);

        if (autoHideMs > 0) {
            SetTimer(h, TIMER_PREVIEW_HIDE, static_cast<UINT>(autoHideMs), nullptr);
        }
    }

    void renderPreviewToBuffer(int w, int hh) {
        Gdiplus::Bitmap canvas(w, hh, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(prev_buf_bits_));
        Gdiplus::Graphics g(&canvas);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        bool light = draft_.isLightTheme();
        COLORREF fgCol = draft_.effectiveTextColor();
        COLORREF mutCol = draft_.effectiveMutedColor();
        BYTE bgR = GetRValue(draft_.bg_color), bgG = GetGValue(draft_.bg_color), bgB = GetBValue(draft_.bg_color);
        BYTE acR = GetRValue(draft_.accent_color), acG = GetGValue(draft_.accent_color), acB = GetBValue(draft_.accent_color);
        float rad = std::min(static_cast<float>(draft_.corner_radius), static_cast<float>(std::min(w, hh)) * 0.48f);

        Gdiplus::GraphicsPath borderPath;
        addRoundedRect(borderPath, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(hh) - 1.0f, rad);
        Gdiplus::SolidBrush bgBrush(Gdiplus::Color(255, bgR, bgG, bgB));
        g.FillPath(&bgBrush, &borderPath);
        g.SetClip(&borderPath);

        std::wstring face = draft_.font_family.empty() ? L"Segoe UI" : draft_.font_family;
        Gdiplus::FontFamily reqFam(face.c_str());
        Gdiplus::FontFamily fallbackFam(L"Segoe UI");
        const Gdiplus::FontFamily* pFam = reqFam.IsAvailable() ? &reqFam : &fallbackFam;

        float fInput = static_cast<float>(draft_.font_size);
        float fTitle = std::max(12.0f, fInput - 1.5f);
        Gdiplus::Font inputFont(pFam, fInput, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font focusFont(pFam, fInput + 3.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font titleFont(pFam, fTitle, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font metaFont(pFam, 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font catFont(pFam, 10.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font dockFont(pFam, 12.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush fgBr(Gdiplus::Color(255, GetRValue(fgCol), GetGValue(fgCol), GetBValue(fgCol)));
        Gdiplus::SolidBrush mutBr(Gdiplus::Color(255, GetRValue(mutCol), GetGValue(mutCol), GetBValue(mutCol)));
        Gdiplus::SolidBrush accBr(Gdiplus::Color(255, acR, acG, acB));

        int pad = (draft_.padding_mode == 0) ? 8 : (draft_.padding_mode == 2 ? 18 : 12);
        int hdrH = draft_.header_height;
        bool bottomBox = (draft_.search_box_pos == 1);
        int hdrTopY = bottomBox ? std::max(0, hh - hdrH) : 0;
        float midY = static_cast<float>(hdrTopY) + hdrH * 0.5f;
        float textY = midY - (fInput * 0.68f);

        float cursorX = draft_.show_search_icon ? 50.0f : static_cast<float>(pad + 10);
        if (draft_.show_search_icon) {
            LineIcons::draw(g, LineIcons::IconKind::Search, 20.0f, midY - 9.0f, 18.0f,
                Gdiplus::Color(235, acR, acG, acB), 1.7f);
        }

        if (draft_.caret_style == 4) {
            std::wstring sample = L"Live Previe";
            Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
            Gdiplus::RectF box;
            g.MeasureString(sample.c_str(), -1, &inputFont, Gdiplus::PointF(0, 0), &sf, &box);
            g.DrawString(sample.c_str(), -1, &inputFont, Gdiplus::PointF(cursorX, textY), &sf, &fgBr);
            g.DrawString(L"w", -1, &focusFont, Gdiplus::PointF(cursorX + box.Width, textY - 2.6f), &sf, &accBr);
        } else {
            std::wstring hdrText = draft_.show_placeholder ? draft_.placeholder_text : L"Live Preview";
            g.DrawString(hdrText.c_str(), -1, &inputFont, Gdiplus::PointF(cursorX, textY), &fgBr);
        }

        if (draft_.show_settings_icon) {
            LineIcons::draw(g, LineIcons::IconKind::Gear, static_cast<float>(w) - 37.0f, midY - 8.5f, 17.0f,
                Gdiplus::Color(200, GetRValue(mutCol), GetGValue(mutCol), GetBValue(mutCol)), 1.4f);
        }

        if (draft_.header_divider > 0) {
            float divY = bottomBox ? static_cast<float>(hdrTopY) : static_cast<float>(hdrH);
            float inset = (draft_.header_divider == 2) ? 0.0f : static_cast<float>(pad + 4);
            Gdiplus::Pen divPen(Gdiplus::Color(light ? 26 : 24, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
            g.DrawLine(&divPen, inset, divY, static_cast<float>(w) - inset, divY);
        }

        const wchar_t* titles[3] = { L"Microsoft Edge", L"Visual Studio Code", L"Desktop Notes.txt" };
        const wchar_t* cats[3]   = { L"Apps", L"Apps", L"Files" };
        const wchar_t* types[3]  = { L"App", L"App", L"File" };
        const LineIcons::IconKind icons[3] = {
            LineIcons::IconKind::BrandEdge, LineIcons::IconKind::BrandVSCode, LineIcons::IconKind::FileText
        };

        float rowYs[3]{};
        float dockY = bottomBox ? 10.0f : (static_cast<float>(hdrH) + 10.0f);
        int rowH = draft_.row_height;
        int step = rowH + draft_.row_gap;

        if (bottomBox) {
            float bc = static_cast<float>(hdrTopY) - 8.0f;
            if (draft_.launcher_style == 1 && draft_.dock_position == 0) {
                dockY = bc - 34.0f;
                bc = dockY - 8.0f;
            }
            for (int i = 0; i < 3; ++i) {
                bc -= static_cast<float>(step);
                rowYs[i] = bc;
                if (draft_.categorize_results && (i == 2 || std::wstring(cats[i]) != cats[i + 1])) {
                    bc -= 22.0f;
                    std::wstring cu = cats[i];
                    for (auto& c : cu) c = static_cast<wchar_t>(towupper(c));
                    g.DrawString(cu.c_str(), -1, &catFont, Gdiplus::PointF(static_cast<float>(pad + 10), bc + 3.0f), &mutBr);
                }
            }
        } else {
            float y = static_cast<float>(hdrH) + 10.0f;
            if (draft_.launcher_style == 1 && draft_.dock_position == 1) {
                dockY = y;
                y += 42.0f;
            }
            std::wstring lastCat;
            for (int i = 0; i < 3; ++i) {
                if (draft_.categorize_results && lastCat != cats[i]) {
                    std::wstring cu = cats[i];
                    for (auto& c : cu) c = static_cast<wchar_t>(towupper(c));
                    g.DrawString(cu.c_str(), -1, &catFont, Gdiplus::PointF(static_cast<float>(pad + 10), y + 2.0f), &mutBr);
                    y += 22.0f;
                    lastCat = cats[i];
                }
                rowYs[i] = y;
                y += static_cast<float>(step);
            }
            if (draft_.launcher_style == 1 && draft_.dock_position == 0) {
                dockY = y + 2.0f;
            }
        }

        if (draft_.launcher_style == 1) {
            const wchar_t* dLabels[4] = { L"Ask AI", L"Clipboard", L"Settings", L"Lock PC" };
            const LineIcons::IconKind dIcons[4] = {
                LineIcons::IconKind::Sparkles, LineIcons::IconKind::Clipboard,
                LineIcons::IconKind::Gear, LineIcons::IconKind::Lock
            };
            float dx = static_cast<float>(pad + 4);
            for (int i = 0; i < 4; ++i) {
                bool iconOnly = (draft_.dock_style == 2);
                float cw = 34.0f;
                if (!iconOnly) {
                    Gdiplus::RectF lb;
                    g.MeasureString(dLabels[i], -1, &dockFont, Gdiplus::PointF(0, 0), &lb);
                    cw = std::round(lb.Width) + 38.0f;
                }
                if (dx + cw > static_cast<float>(w - (pad + 4))) break;
                if (draft_.dock_style != 1) {
                    Gdiplus::GraphicsPath cp;
                    addRoundedRect(cp, dx, dockY, cw, 30.0f, 15.0f);
                    Gdiplus::SolidBrush cBg(i == 0 ? Gdiplus::Color(55, acR, acG, acB)
                        : Gdiplus::Color(14, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255));
                    Gdiplus::Pen cPen(i == 0 ? Gdiplus::Color(115, acR, acG, acB)
                        : Gdiplus::Color(28, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                    g.FillPath(&cBg, &cp);
                    g.DrawPath(&cPen, &cp);
                }
                LineIcons::draw(g, dIcons[i], iconOnly ? dx + 9.5f : dx + 11.0f, dockY + 8.0f, 14.0f,
                    i == 0 ? Gdiplus::Color(255, acR, acG, acB)
                           : Gdiplus::Color(210, GetRValue(mutCol), GetGValue(mutCol), GetBValue(mutCol)), 1.4f);
                if (!iconOnly) {
                    Gdiplus::StringFormat dSf;
                    dSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    g.DrawString(dLabels[i], -1, &dockFont, Gdiplus::RectF(dx + 29.0f, dockY, cw - 34.0f, 30.0f), &dSf, &fgBr);
                }
                dx += cw + 8.0f;
            }
        }

        Gdiplus::StringFormat leftSf;
        leftSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::StringFormat rightSf;
        rightSf.SetAlignment(Gdiplus::StringAlignmentFar);
        rightSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        float pillRad = std::min(static_cast<float>(draft_.item_radius), static_cast<float>(rowH) * 0.45f);
        float icSz = static_cast<float>(draft_.icon_size);

        for (int i = 0; i < 3; ++i) {
            Gdiplus::RectF rowBox(static_cast<float>(pad), rowYs[i], static_cast<float>(w - pad * 2), static_cast<float>(rowH));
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
                LineIcons::draw(g, ik, lx, rowBox.Y + (static_cast<float>(rowH) - icSz) * 0.5f, icSz, icCol, 1.45f);
                lx += icSz + 12.0f;
            }

            g.DrawString(titles[i], -1, &titleFont,
                Gdiplus::RectF(lx, rowBox.Y, rowBox.Width - 130.0f, rowBox.Height), &leftSf, &fgBr);

            float rm = (sel && draft_.show_selection_arrow) ? 32.0f : 12.0f;
            if (sel && draft_.show_selection_arrow) {
                LineIcons::draw(g, LineIcons::IconKind::ArrowRight,
                    rowBox.X + rowBox.Width - 26.0f, rowBox.Y + (static_cast<float>(rowH) - 13.0f) * 0.5f,
                    13.0f, Gdiplus::Color(225, acR, acG, acB), 1.5f);
            }
            if (draft_.show_type_labels) {
                g.DrawString(types[i], -1, &metaFont,
                    Gdiplus::RectF(rowBox.X + rowBox.Width - rm - 72.0f, rowBox.Y, 72.0f, rowBox.Height),
                    &rightSf, &mutBr);
            }
        }

        g.ResetClip();
        if (draft_.border_style == 1) {
            Gdiplus::GraphicsPath bp;
            addRoundedRect(bp, 0.75f, 0.75f, static_cast<float>(w) - 1.5f, static_cast<float>(hh) - 1.5f, rad);
            Gdiplus::Pen borderPen(Gdiplus::Color(light ? 45 : 62, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
            g.DrawPath(&borderPen, &bp);
        } else if (draft_.border_style == 2) {
            Gdiplus::GraphicsPath bp;
            addRoundedRect(bp, 0.85f, 0.85f, static_cast<float>(w) - 1.7f, static_cast<float>(hh) - 1.7f, rad);
            Gdiplus::Pen borderPen(Gdiplus::Color(135, acR, acG, acB), 1.25f);
            g.DrawPath(&borderPen, &bp);
        }
    }

    static LRESULT CALLBACK previewWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_ERASEBKGND) return 1;
        if (msg == WM_PAINT) {
            PAINTSTRUCT ps;
            BeginPaint(h, &ps);
            EndPaint(h, &ps);
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
    // ==================== MAIN SETTINGS WINDOW ====================
    void openWindow() {
        if (!ctx_ || !ctx_->config) return;
        if (dlg_ && IsWindow(dlg_)) {
            SetForegroundWindow(dlg_);
            return;
        }
        INITCOMMONCONTROLSEX icex{ sizeof(icex), ICC_BAR_CLASSES | ICC_WIN95_CLASSES };
        InitCommonControlsEx(&icex);

        draft_ = *ctx_->config;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = L"QuickPaletteModernSettingsClass";
        RegisterClassExW(&wc);

        RECT workRc = getWorkAreaForWindow(ctx_->main_hwnd);
        int workW = static_cast<int>(workRc.right - workRc.left);
        int workH = static_cast<int>(workRc.bottom - workRc.top);
        int x = workRc.left + std::max(0, (workW - WIN_W) / 2);
        int y = workRc.top + std::max(16, (workH - WIN_H) / 2);

        models_state_ = std::make_shared<ModelsState>();
        all_fetched_models_.clear();
        models_loaded_once_ = false;
        models_loading_ = false;

        dlg_ = CreateWindowExW(0, wc.lpszClassName, L"QuickPalette Settings",
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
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
        SendMessageW(dlg_, WM_SETREDRAW, FALSE, 0);
        for (const auto& tc : tab_controls_) {
            ShowWindow(tc.hwnd, (tc.tab == active_tab_) ? SW_SHOW : SW_HIDE);
        }
        SendMessageW(dlg_, WM_SETREDRAW, TRUE, 0);

        if (active_tab_ != 1 && active_tab_ != 2) hidePreviewWindow();
        if (active_tab_ == 4) populateIconList(dlg_, getEditText(GetDlgItem(dlg_, IDC_ICON_SEARCH)));
        if (active_tab_ == 6) {
            updateModelUsageLabel(dlg_);
            if (!models_loaded_once_ && ctx_ && ctx_->config && !ctx_->config->gemini_api_key.empty()) {
                refreshAvailableModels(dlg_);
            }
        }
        RedrawWindow(dlg_, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }

    void populateControls(HWND h) {
        tab_controls_.clear();
        initThemeResources();

        tooltip_hwnd_ = CreateWindowExW(
            WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
            WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
            h, nullptr, GetModuleHandleW(nullptr), nullptr
        );
        if (tooltip_hwnd_) {
            SendMessageW(tooltip_hwnd_, TTM_SETMAXTIPWIDTH, 0, 290);
            SendMessageW(tooltip_hwnd_, TTM_SETDELAYTIME, TTDT_INITIAL, 240);
            SendMessageW(tooltip_hwnd_, TTM_SETDELAYTIME, TTDT_AUTOPOP, 12000);
        }

        RECT cliRc{};
        GetClientRect(h, &cliRc);
        int cliW = cliRc.right - cliRc.left;
        int cliH = cliRc.bottom - cliRc.top;

        auto addCtrl = [&](int tab, const wchar_t* cls, const wchar_t* txt, DWORD style,
                           int x, int y, int w, int ht, int id, const wchar_t* hint = nullptr, bool mono = false) {
            HWND c = CreateWindowExW(0, cls, txt, WS_CHILD | style,
                x, y, w, ht, h, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
            SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(mono ? font_mono_ : font_ui_), TRUE);
            if (hint) addTooltip(h, c, hint);
            if (tab >= 0) tab_controls_.push_back({ tab, c });
            else ShowWindow(c, SW_SHOW);
            return c;
        };

        auto setChk = [&](HWND c, bool v) {
            SendMessageW(c, BM_SETCHECK, v ? BST_CHECKED : BST_UNCHECKED, 0);
        };

        auto addColSlider = [&](int tab, int colX, int y, const wchar_t* lbl,
                                int minV, int maxV, int curV, int sldId, int valId, const wchar_t* hint) {
            addCtrl(tab, L"STATIC", lbl, 0, colX, y + 3, 108, 20, 0, hint);
            HWND sld = addCtrl(tab, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS, colX + 110, y, 150, 24, sldId, hint);
            SendMessageW(sld, TBM_SETRANGE, TRUE, MAKELONG(minV, maxV));
            SendMessageW(sld, TBM_SETPOS, TRUE, curV);
            addCtrl(tab, L"STATIC", std::to_wstring(curV).c_str(), SS_RIGHT, colX + 262, y + 3, 54, 20, valId, hint, true);
        };

        int cx = SIDEBAR_W + 24;
        int cw = cliW - SIDEBAR_W - 48;

        // ==================== TAB 0: GENERAL & MOTION ====================
        addCtrl(0, L"STATIC", L"Global Hotkey (e.g. Ctrl+Space, Alt+Space, Win+Q):", 0, cx, 62, 340, 20, 0);
        addCtrl(0, L"EDIT", draft_.hotkey.c_str(), WS_BORDER | ES_AUTOHSCROLL, cx, 86, 230, 26, IDC_HOTKEY,
            L"Global keyboard shortcut used anywhere in Windows to open or hide QuickPalette.");

        addCtrl(0, L"STATIC", L"Max Visible Results (3 - 15):", 0, cx + 310, 62, 220, 20, 0);
        addCtrl(0, L"EDIT", std::to_wstring(draft_.max_results).c_str(), WS_BORDER | ES_NUMBER, cx + 310, 86, 80, 26, IDC_MAXRES,
            L"Maximum number of matching suggestions shown at once.");

        setChk(addCtrl(0, L"BUTTON", L"Open with Windows key (replaces Start Menu; Win+shortcuts still work)", BS_AUTOCHECKBOX, cx, 124, 520, 24, IDC_WIN_KEY,
            L"Tapping the Windows key opens QuickPalette instead of the Start Menu. All Win+key shortcuts (Win+D, Win+E, Win+L, Win+Shift+S, etc.) keep working normally, and Ctrl+Esc still opens the Start Menu."), draft_.open_with_win_key);

        setChk(addCtrl(0, L"BUTTON", L"Run silently at Windows Startup (0 boot lag)", BS_AUTOCHECKBOX, cx, 154, 360, 24, IDC_STARTUP,
            L"Starts QuickPalette hidden in the system tray when you sign in to Windows."), draft_.run_at_startup);
        addCtrl(0, L"BUTTON", L"Unhide All Hidden Items", BS_OWNERDRAW, cx, 188, 195, 32, IDC_UNHIDE,
            L"Restores all apps, files, or commands you previously hid via the context menu.");

        addCtrl(0, L"STATIC", L"Motion & Animation Controls:", 0, cx, 238, 300, 20, 0);
        setChk(addCtrl(0, L"BUTTON", L"Enable smooth animations (master toggle)", BS_AUTOCHECKBOX, cx, 264, 340, 24, IDC_ANIM,
            L"Master switch for all motion effects. Turn off for instant zero-animation transitions."), draft_.animations);

        addCtrl(0, L"STATIC", L"Animation Speed:", 0, cx, 300, 130, 20, 0);
        HWND sldSpd = addCtrl(0, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS, cx + 135, 296, 250, 24, IDC_SLD_ANIMSPEED,
            L"Controls how fast fade-in, height expansion, pill gliding, and chat scrolling animate (1 = relaxed, 10 = ultra-snappy).");
        SendMessageW(sldSpd, TBM_SETRANGE, TRUE, MAKELONG(1, 10));
        SendMessageW(sldSpd, TBM_SETPOS, TRUE, draft_.anim_speed);
        addCtrl(0, L"STATIC", L"6 / 10", SS_RIGHT, cx + 392, 300, 65, 20, IDC_VAL_ANIMSPEED, nullptr, true);

        setChk(addCtrl(0, L"BUTTON", L"Window Fade-In", BS_AUTOCHECKBOX, cx, 336, 220, 24, IDC_ANIM_FADE,
            L"Smoothly fades the palette in when summoned."), draft_.anim_fade);
        setChk(addCtrl(0, L"BUTTON", L"Smooth Height Rollout", BS_AUTOCHECKBOX, cx + 260, 336, 240, 24, IDC_ANIM_HEIGHT,
            L"Smoothly expands and shrinks the palette height as results appear."), draft_.anim_height);
        setChk(addCtrl(0, L"BUTTON", L"Sliding Selection Pill", BS_AUTOCHECKBOX, cx, 366, 220, 24, IDC_ANIM_SEL,
            L"Glides the selection highlight smoothly between rows when navigating."), draft_.anim_selection);
        setChk(addCtrl(0, L"BUTTON", L"Smooth Eased Chat Scroll", BS_AUTOCHECKBOX, cx + 260, 366, 240, 24, IDC_ANIM_SCROLL,
            L"Applies smooth inertia when scrolling long AI conversations."), draft_.anim_scroll);

        addCtrl(0, L"STATIC",
            L"Tip: Hover over any option in Settings to see a quick hint.\r\n"
            L"Press Ctrl+, (Comma) inside QuickPalette to open Settings even if the gear icon is hidden.",
            0, cx, 416, cw, 44, 0);

        // ==================== TAB 1: THEMES & LOOK ====================
        addCtrl(1, L"STATIC", L"Built-in Minimalist Themes (click any card to preview):", 0, cx, 54, cw, 18, 0);
        const auto& themes = AppConfig::getBuiltInThemes();
        for (int i = 0; i < static_cast<int>(themes.size()) && i < 8; ++i) {
            int col = i % 4;
            int row = i / 4;
            addCtrl(1, L"BUTTON", themes[static_cast<size_t>(i)].name, BS_OWNERDRAW,
                cx + col * 168, 76 + row * 46, 160, 38, IDC_THEME_BASE + i,
                L"Applies this minimalist color, corner radius, border, and selection preset.");
        }

        int rCol = cx + 340;
        addColSlider(1, cx,   176, L"Width:",         450, 1000, draft_.win_width,        IDC_SLD_WIDTH,   IDC_VAL_WIDTH,
            L"Horizontal width of the QuickPalette window in pixels.");
        addColSlider(1, cx,   206, L"Bar Height:",     42,   80, draft_.header_height,    IDC_SLD_HDR_H,   IDC_VAL_HDR_H,
            L"Height of the single-line search bar in pixels.");
        addColSlider(1, cx,   236, L"Row Height:",     34,   64, draft_.row_height,       IDC_SLD_ROW_H,   IDC_VAL_ROW_H,
            L"Height of each suggestion row in pixels.");
        addColSlider(1, cx,   266, L"Row Gap:",         0,    8, draft_.row_gap,          IDC_SLD_ROWGAP,  IDC_VAL_ROWGAP,
            L"Vertical spacing between adjacent suggestion rows.");

        addColSlider(1, rCol, 176, L"Corner Rad:",      0,   24, draft_.corner_radius,    IDC_SLD_RADIUS,  IDC_VAL_RADIUS,
            L"Smooth anti-aliased rounding of the outer palette corners.");
        addColSlider(1, rCol, 206, L"Pill Rad:",        0,   18, draft_.item_radius,      IDC_SLD_ITEMRAD, IDC_VAL_ITEMRAD,
            L"Corner rounding of the selected row highlight pill.");
        addColSlider(1, rCol, 236, L"Opacity:",       140,  255, draft_.opacity,          IDC_SLD_OPACITY, IDC_VAL_OPACITY,
            L"Window transparency level (140 = translucent, 255 = fully solid).");
        addColSlider(1, rCol, 266, L"Edge Offset %:",   0,   45, draft_.y_offset_percent, IDC_SLD_YPOS,    IDC_VAL_YPOS,
            L"Distance from top edge (Top Search) or bottom edge (Bottom Search). Set 0% to dock flush against the screen edge.");

        addCtrl(1, L"STATIC", L"Font Family:", 0, cx, 306, 86, 20, 0);
        HWND ffCombo = addCtrl(1, L"COMBOBOX", L"", CBS_DROPDOWN | WS_VSCROLL, cx + 90, 302, 185, 160, IDC_FONT_FAMILY,
            L"Typeface used for the search input, suggestions, and AI chat.");
        const wchar_t* fonts[4] = { L"Segoe UI", L"Segoe UI Variable", L"Consolas", L"Cascadia Mono" };
        for (const wchar_t* f : fonts) SendMessageW(ffCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(f));
        SetWindowTextW(ffCombo, draft_.font_family.c_str());

        addColSlider(1, rCol, 304, L"Font Size:", 12, 22, draft_.font_size, IDC_SLD_FONTSIZE, IDC_VAL_FONTSIZE,
            L"Base font size in pixels for the search bar and results.");

        setChk(addCtrl(1, L"BUTTON", L"Glass Transparency", BS_AUTOCHECKBOX, cx, 344, 155, 24, IDC_BLUR,
            L"Uses smooth translucent layering with anti-aliased edges."), draft_.glass_blur);
        addCtrl(1, L"STATIC", L"Border:", 0, cx + 185, 346, 54, 20, 0);
        addCtrl(1, L"BUTTON", L"Off",    BS_OWNERDRAW, cx + 244, 342, 74, 28, IDC_BORDER_OFF,    L"No outer border around the palette.");
        addCtrl(1, L"BUTTON", L"Subtle", BS_OWNERDRAW, cx + 324, 342, 74, 28, IDC_BORDER_SUBTLE, L"Crisp 1px neutral hairline border.");
        addCtrl(1, L"BUTTON", L"Accent", BS_OWNERDRAW, cx + 404, 342, 74, 28, IDC_BORDER_ACCENT, L"Tints the outer 1px border with your accent color.");

        addCtrl(1, L"STATIC", L"Spacing:", 0, cx, 384, 70, 20, 0);
        addCtrl(1, L"BUTTON", L"Compact",  BS_OWNERDRAW, cx + 90,  380, 92, 28, IDC_PAD_COMPACT,  L"Tighter inner margins for maximum density.");
        addCtrl(1, L"BUTTON", L"Balanced", BS_OWNERDRAW, cx + 188, 380, 92, 28, IDC_PAD_BALANCED, L"Default balanced inner margins.");
        addCtrl(1, L"BUTTON", L"Spacious", BS_OWNERDRAW, cx + 286, 380, 92, 28, IDC_PAD_SPACIOUS, L"Extra breathing room around lists and chat.");

        addCtrl(1, L"STATIC", L"Background:", 0, cx, 426, 84, 20, 0);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(draft_.bg_color).c_str(), WS_BORDER, cx + 88, 422, 82, 26, IDC_BGCOLOR,
            L"Window surface hex color (e.g. #16161C or #F4F5F7). Text contrast adapts automatically.", true);

        addCtrl(1, L"STATIC", L"Accent:", 0, cx + 188, 426, 54, 20, 0);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(draft_.accent_color).c_str(), WS_BORDER, cx + 246, 422, 82, 26, IDC_ACCENT,
            L"Highlight hex color used for selection pills, caret, matched letters, and active chips.", true);

        setChk(addCtrl(1, L"BUTTON", L"Custom Text:", BS_AUTOCHECKBOX, cx + 346, 424, 114, 24, IDC_CUSTOM_TXT_CHK,
            L"Override automatic dark/light text contrast with your own text hex color."), draft_.custom_text_color_enabled);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(draft_.text_color).c_str(), WS_BORDER, cx + 464, 422, 82, 26, IDC_TXTCOLOR,
            L"Custom primary text hex color when Custom Text is checked.", true);

        addCtrl(1, L"BUTTON", L"Show Live Preview", BS_OWNERDRAW, cx, 474, 165, 32, IDC_SHOW_PREVIEW_1,
            L"Temporarily displays a floating live preview of your current theme and geometry settings.");

        // ==================== TAB 2: LAYOUT & UI ====================
        addCtrl(2, L"STATIC", L"Launcher:", 0, cx, 62, 80, 20, 0);
        addCtrl(2, L"BUTTON", L"Zen Flow",   BS_OWNERDRAW, cx + 96,  58, 108, 28, IDC_STYLE_ZEN,
            L"Ultra-minimal search bar that expands smoothly only when you type.");
        addCtrl(2, L"BUTTON", L"Quick-Dock", BS_OWNERDRAW, cx + 210, 58, 108, 28, IDC_STYLE_DOCK,
            L"Adds your customizable quick-action buttons right inside the launcher.");

        addCtrl(2, L"STATIC", L"Search Box:", 0, cx + 345, 62, 84, 20, 0);
        addCtrl(2, L"BUTTON", L"Top",    BS_OWNERDRAW, cx + 434, 58, 100, 28, IDC_SEARCH_TOP,
            L"Places search bar at the top and expands downward (top-most match at top).");
        addCtrl(2, L"BUTTON", L"Bottom", BS_OWNERDRAW, cx + 540, 58, 100, 28, IDC_SEARCH_BOT,
            L"Places search bar at the bottom, expands upward, and flips ranking so best match sits right above your input.");

        addCtrl(2, L"STATIC", L"Suggestions:", 0, cx, 100, 90, 20, 0);
        addCtrl(2, L"BUTTON", L"Flat Stream", BS_OWNERDRAW, cx + 96,  96, 108, 28, IDC_CAT_FLAT,
            L"Shows one seamless list without category headers.");
        addCtrl(2, L"BUTTON", L"Categorized", BS_OWNERDRAW, cx + 210, 96, 108, 28, IDC_CAT_GROUP,
            L"Groups suggestions with subtle category labels (Apps, Files, Settings, etc.).");

        addCtrl(2, L"STATIC", L"Divider:", 0, cx + 345, 100, 65, 20, 0);
        addCtrl(2, L"BUTTON", L"None",   BS_OWNERDRAW, cx + 434, 96, 65, 28, IDC_DIV_NONE,   L"No divider line between search bar and results.");
        addCtrl(2, L"BUTTON", L"Subtle", BS_OWNERDRAW, cx + 505, 96, 65, 28, IDC_DIV_SUBTLE, L"Inset subtle hairline divider.");
        addCtrl(2, L"BUTTON", L"Full",   BS_OWNERDRAW, cx + 576, 96, 64, 28, IDC_DIV_FULL,   L"Edge-to-edge divider line.");

        addCtrl(2, L"STATIC", L"Selection:", 0, cx, 140, 86, 20, 0);
        addCtrl(2, L"BUTTON", L"Pill",    BS_OWNERDRAW, cx + 96,  136, 98, 28, IDC_SEL_PILL,    L"Floating rounded pill with subtle accent border.");
        addCtrl(2, L"BUTTON", L"Tint",    BS_OWNERDRAW, cx + 200, 136, 98, 28, IDC_SEL_TINT,    L"Soft borderless tinted highlight row.");
        addCtrl(2, L"BUTTON", L"Outline", BS_OWNERDRAW, cx + 304, 136, 98, 28, IDC_SEL_OUTLINE, L"Hollow accent outline around the active row.");
        addCtrl(2, L"BUTTON", L"Stripe",  BS_OWNERDRAW, cx + 408, 136, 98, 28, IDC_SEL_STRIPE,  L"Minimal vertical accent stripe on the left edge.");
        addCtrl(2, L"BUTTON", L"Glow",    BS_OWNERDRAW, cx + 512, 136, 98, 28, IDC_SEL_GLOW,    L"Zero box — highlights only the active row text in your accent color.");

        addCtrl(2, L"STATIC", L"Chip Style:", 0, cx, 180, 86, 20, 0);
        addCtrl(2, L"BUTTON", L"Solid",   BS_OWNERDRAW, cx + 96,  176, 104, 28, IDC_CHIP_SOLID,   L"Filled accent pill for active mode chips (Ask, Clipboard, Google, etc.).");
        addCtrl(2, L"BUTTON", L"Soft",    BS_OWNERDRAW, cx + 206, 176, 104, 28, IDC_CHIP_SOFT,    L"Translucent tinted chip with thin accent outline.");
        addCtrl(2, L"BUTTON", L"Outline", BS_OWNERDRAW, cx + 316, 176, 104, 28, IDC_CHIP_OUTLINE, L"Hollow outlined mode chip.");
        addCtrl(2, L"BUTTON", L"Text",    BS_OWNERDRAW, cx + 426, 176, 104, 28, IDC_CHIP_TEXT,    L"Clean borderless colored text label for active chips.");

        addCtrl(2, L"STATIC", L"Caret:", 0, cx, 220, 78, 20, 0);
        addCtrl(2, L"BUTTON", L"Thin",       BS_OWNERDRAW, cx + 84,  216, 76, 28, IDC_CARET_THIN,  L"Classic thin vertical cursor line.");
        addCtrl(2, L"BUTTON", L"Medium",     BS_OWNERDRAW, cx + 165, 216, 76, 28, IDC_CARET_MED,   L"Thicker vertical bar cursor.");
        addCtrl(2, L"BUTTON", L"Under",      BS_OWNERDRAW, cx + 246, 216, 76, 28, IDC_CARET_UNDER, L"Terminal-style underline cursor.");
        addCtrl(2, L"BUTTON", L"Block",      BS_OWNERDRAW, cx + 327, 216, 76, 28, IDC_CARET_BLOCK, L"Translucent block cursor.");
        addCtrl(2, L"BUTTON", L"Focus Char", BS_OWNERDRAW, cx + 408, 216, 92, 28, IDC_CARET_FOCUS,
            L"Enlarges and colors the character directly before the caret (the letter Backspace will delete) in your accent color.");
        setChk(addCtrl(2, L"BUTTON", L"Blink", BS_AUTOCHECKBOX, cx + 512, 218, 86, 24, IDC_CARET_BLINK,
            L"Toggles cursor blinking for standard caret styles."), draft_.caret_blink);

        setChk(addCtrl(2, L"BUTTON", L"Show Placeholder:", BS_AUTOCHECKBOX, cx, 264, 150, 24, IDC_SHOW_PLACEHOLDER,
            L"Shows subtle hint text when the search box is empty."), draft_.show_placeholder);
        addCtrl(2, L"EDIT", draft_.placeholder_text.c_str(), WS_BORDER | ES_AUTOHSCROLL, cx + 158, 262, 482, 26, IDC_PLACEHOLDER_TXT,
            L"Custom placeholder text shown in the empty search box.");

        addCtrl(2, L"STATIC", L"Search Bar & Row Elements:", 0, cx, 306, 280, 20, 0);
        setChk(addCtrl(2, L"BUTTON", L"Show Settings Gear Icon (Ctrl+, always works)", BS_AUTOCHECKBOX, cx, 334, 325, 24, IDC_SHOW_GEAR,
            L"Shows or hides the gear icon on the right side of the search box."), draft_.show_settings_icon);
        setChk(addCtrl(2, L"BUTTON", L"Show Subtitles / File Paths", BS_AUTOCHECKBOX, cx + 340, 334, 300, 24, IDC_SHOW_SUBTITLES,
            L"Shows secondary info like file paths or clip timestamps under result titles."), draft_.show_subtitles);
        setChk(addCtrl(2, L"BUTTON", L"Show Search Magnifier Icon", BS_AUTOCHECKBOX, cx, 364, 325, 24, IDC_SHOW_SEARCH_ICON,
            L"Shows or hides the magnifying glass icon on the left side of the search box."), draft_.show_search_icon);
        setChk(addCtrl(2, L"BUTTON", L"Show Right-Aligned Type Labels (App / File)", BS_AUTOCHECKBOX, cx + 340, 364, 310, 24, IDC_SHOW_TYPELABELS,
            L"Displays subtle right-aligned labels like App, File, Setting, or Clip."), draft_.show_type_labels);
        setChk(addCtrl(2, L"BUTTON", L"Active Chip Replaces Search Icon", BS_AUTOCHECKBOX, cx, 394, 325, 24, IDC_CHIP_REPLACES_ICON,
            L"When a chip (? / cb / g) is active, hide the magnifier so the chip sits cleanly on the left."), draft_.chip_replaces_search_icon);
        setChk(addCtrl(2, L"BUTTON", L"Show Active Row Arrow (->)", BS_AUTOCHECKBOX, cx + 340, 394, 300, 24, IDC_SHOW_ARROW,
            L"Shows a minimal right-arrow indicator on the currently selected row."), draft_.show_selection_arrow);
        setChk(addCtrl(2, L"BUTTON", L"Highlight Typed Letters in Matches", BS_AUTOCHECKBOX, cx, 424, 325, 24, IDC_HIGHLIGHT_MATCHES,
            L"Tints the exact letters you typed inside each matching result title."), draft_.highlight_matches);
        setChk(addCtrl(2, L"BUTTON", L"Show Quick-Launch Numbers (Alt+1..9)", BS_AUTOCHECKBOX, cx + 340, 424, 300, 24, IDC_SHOW_QUICKNUMS,
            L"Shows 1\u20139 index numbers on rows so pressing Alt+1..9 launches them immediately."), draft_.show_quick_numbers);

        addCtrl(2, L"BUTTON", L"Preview Layout Now", BS_OWNERDRAW, cx, 470, 170, 32, IDC_SHOW_PREVIEW_2,
            L"Opens a floating live preview showing your exact search bar position, caret, and row layout.");

        // ==================== TAB 3: QUICK-DOCK ====================
        setChk(addCtrl(3, L"BUTTON", L"Enable Hybrid Quick-Dock Action Bar", BS_AUTOCHECKBOX, cx, 60, 320, 24, IDC_DOCK_ENABLE,
            L"Shows your pinned quick-action buttons right inside the palette when opening it."), draft_.launcher_style == 1);

        addCtrl(3, L"STATIC", L"Dock Style:", 0, cx, 98, 95, 20, 0);
        addCtrl(3, L"BUTTON", L"Rounded Pills", BS_OWNERDRAW, cx + 102, 94, 125, 28, IDC_DOCK_PILL,     L"Translucent rounded pill chips with icon + label.");
        addCtrl(3, L"BUTTON", L"Ghost Text",    BS_OWNERDRAW, cx + 233, 94, 125, 28, IDC_DOCK_GHOST,    L"Borderless minimal text buttons with accent underline on hover.");
        addCtrl(3, L"BUTTON", L"Icon Only",     BS_OWNERDRAW, cx + 364, 94, 125, 28, IDC_DOCK_ICONONLY, L"Compact icon-only quick buttons.");

        addCtrl(3, L"STATIC", L"Dock Position:", 0, cx, 136, 95, 20, 0);
        addCtrl(3, L"BUTTON", L"Below Search", BS_OWNERDRAW, cx + 102, 132, 125, 28, IDC_DOCK_BELOW, L"Places Quick-Dock next to the search bar (below in Top mode, just above bar in Bottom mode).");
        addCtrl(3, L"BUTTON", L"Above Search", BS_OWNERDRAW, cx + 233, 132, 125, 28, IDC_DOCK_ABOVE, L"Places Quick-Dock at the top edge of the results area.");

        addCtrl(3, L"STATIC", L"Quick-Add Presets (or right-click / Right-Arrow any suggestion -> Add to Quick-Dock):", 0, cx, 176, cw, 20, 0);
        addCtrl(3, L"BUTTON", L"+ Ask AI",    BS_OWNERDRAW, cx,       200, 88, 28, IDC_DOCK_ADD_ASK,  L"Adds an Ask AI button to your dock.");
        addCtrl(3, L"BUTTON", L"+ Clipboard", BS_OWNERDRAW, cx + 94,  200, 96, 28, IDC_DOCK_ADD_CB,   L"Adds a Clipboard History button to your dock.");
        addCtrl(3, L"BUTTON", L"+ Calc",      BS_OWNERDRAW, cx + 196, 200, 76, 28, IDC_DOCK_ADD_CALC, L"Adds Windows Calculator to your dock.");
        addCtrl(3, L"BUTTON", L"+ Settings",  BS_OWNERDRAW, cx + 278, 200, 90, 28, IDC_DOCK_ADD_SET,  L"Adds QuickPalette Settings to your dock.");
        addCtrl(3, L"BUTTON", L"+ Lock PC",   BS_OWNERDRAW, cx + 374, 200, 88, 28, IDC_DOCK_ADD_LOCK, L"Adds a one-click Lock PC button.");
        addCtrl(3, L"BUTTON", L"+ Terminal",  BS_OWNERDRAW, cx + 468, 200, 92, 28, IDC_DOCK_ADD_TERM, L"Adds Windows Terminal to your dock.");
        addCtrl(3, L"BUTTON", L"+ Edge",      BS_OWNERDRAW, cx + 566, 200, 78, 28, IDC_DOCK_ADD_EDGE, L"Adds Microsoft Edge to your dock.");

        addCtrl(3, L"STATIC", L"Custom Dock Buttons (Format: Label|Action \u2014 delete or reorder lines freely):", 0, cx, 242, cw, 20, 0);
        std::wstring dockTxt;
        for (const auto& d : draft_.dock_items) dockTxt += d.label + L"|" + d.action + L"\r\n";
        addCtrl(3, L"EDIT", dockTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 266, cw, 215, IDC_DOCK_EDIT,
            L"Each line is Label|Action. Supports apps, folders, URLs, ms-settings:, and internal:ask / internal:clipboard / internal:settings / internal:lock.", true);
        addCtrl(3, L"BUTTON", L"Reset Default Dock", BS_OWNERDRAW, cx, 492, 165, 32, IDC_DOCK_RESET,
            L"Restores the 5 default Quick-Dock buttons.");

        // ==================== TAB 4: ICONS (APP ICON STUDIO) ====================
        addCtrl(4, L"STATIC", L"Icon Mode:", 0, cx, 60, 86, 20, 0);
        addCtrl(4, L"BUTTON", L"Brand + Auto", BS_OWNERDRAW, cx + 92,  56, 126, 28, IDC_ICON_MODE_BRAND,
            L"Uses crisp vector brand icons for popular apps and auto-generated line-art outlines for all other apps.");
        addCtrl(4, L"BUTTON", L"Generic Line", BS_OWNERDRAW, cx + 224, 56, 126, 28, IDC_ICON_MODE_GEN,
            L"Uses uniform minimalist vector category icons everywhere.");
        addCtrl(4, L"BUTTON", L"Silhouette",   BS_OWNERDRAW, cx + 356, 56, 126, 28, IDC_ICON_MODE_SIL,
            L"Renders real app icons as clean monochrome silhouettes.");
        addCtrl(4, L"BUTTON", L"Hidden",       BS_OWNERDRAW, cx + 488, 56, 126, 28, IDC_ICON_MODE_HIDE,
            L"Hides all row icons for a pure typography interface.");

        addCtrl(4, L"STATIC", L"Icon Tint:", 0, cx, 100, 86, 20, 0);
        addCtrl(4, L"BUTTON", L"Monochrome", BS_OWNERDRAW, cx + 92,  96, 118, 28, IDC_ICON_TINT_MONO,
            L"Matches icons to your adaptive foreground text color.");
        addCtrl(4, L"BUTTON", L"Accent",     BS_OWNERDRAW, cx + 216, 96, 118, 28, IDC_ICON_TINT_ACC,
            L"Tints all icons with your chosen UI accent color.");

        addColSlider(4, cx + 355, 96, L"Icon Size:", 12, 22, draft_.icon_size, IDC_SLD_ICONSZ, IDC_VAL_ICONSZ,
            L"Size of icons shown beside each suggestion row (12\u201322 px).");

        addCtrl(4, L"STATIC", L"App Icon Studio \u2014 Retry Auto Line-Art or Import a Custom Image (1 KB persistent disk cache):", 0, cx, 142, cw, 20, 0);
        addCtrl(4, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, cx, 168, 275, 26, IDC_ICON_SEARCH,
            L"Type any installed app name (including Windows prebuilt apps) and click Find App.");
        addCtrl(4, L"BUTTON", L"Find App",    BS_OWNERDRAW, cx + 283, 167, 92, 28, IDC_ICON_FIND_BTN,   L"Searches all indexed apps to inspect or customize their line-art icon.");
        addCtrl(4, L"BUTTON", L"Show Cached", BS_OWNERDRAW, cx + 382, 167, 110, 28, IDC_ICON_CACHED_BTN, L"Lists apps whose line-art masks are currently cached on disk.");
        addCtrl(4, L"BUTTON", L"Clear Cache", BS_OWNERDRAW, cx + 499, 167, 110, 28, IDC_ICON_CLEAR_BTN,  L"Deletes all cached masks & custom imports; icons regenerate lazily next time they appear.");

        addCtrl(4, L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
            cx, 206, 336, 322, IDC_ICON_LIST,
            L"Click an app to preview its rendered line icon and try different presets or import a custom image.");

        int rx = cx + 350;
        int rw = cw - 350;
        icon_preview_box_ = { rx, 206, rx + rw, 354 };
        addCtrl(4, L"BUTTON", L"Retry Line-Art (Cycle Preset)", BS_OWNERDRAW, rx, 364, rw, 30, IDC_ICON_RETRY_BTN,
            L"Cycles through Crisp, Bold, Fine, Silhouette, and Generic presets and saves the new 1 KB mask.");
        int pw3 = (rw - 12) / 3;
        addCtrl(4, L"BUTTON", L"Crisp",      BS_OWNERDRAW, rx,              400, pw3, 28, IDC_ICON_PRESET_0, L"Balanced Sobel outline detection.");
        addCtrl(4, L"BUTTON", L"Bold",       BS_OWNERDRAW, rx + pw3 + 6,    400, pw3, 28, IDC_ICON_PRESET_1, L"Thicker, high-visibility contour lines.");
        addCtrl(4, L"BUTTON", L"Fine",       BS_OWNERDRAW, rx + (pw3+6)*2,  400, pw3, 28, IDC_ICON_PRESET_2, L"High-detail interior line extraction.");
        int pw2 = (rw - 6) / 2;
        addCtrl(4, L"BUTTON", L"Silhouette", BS_OWNERDRAW, rx,              434, pw2, 28, IDC_ICON_PRESET_3, L"Solid monochrome silhouette of the app icon.");
        addCtrl(4, L"BUTTON", L"Generic",    BS_OWNERDRAW, rx + pw2 + 6,    434, pw2, 28, IDC_ICON_PRESET_4, L"Fall back to the standard vector line icon.");
        addCtrl(4, L"BUTTON", L"Load Image...", BS_OWNERDRAW, rx,           470, pw2, 30, IDC_ICON_IMPORT_BTN,
            L"Pick any PNG, JPG, ICO, or BMP image from your PC and convert it into a crisp line-art icon for this app.");
        addCtrl(4, L"BUTTON", L"Reset Icon",    BS_OWNERDRAW, rx + pw2 + 6, 470, pw2, 30, IDC_ICON_RESET_IMG_BTN,
            L"Removes any custom image/preset and reverts to the app's original Windows icon.");

        addCtrl(4, L"STATIC", L"Imported images stay cached on disk and support all presets above.", 0, rx, 506, rw, 28, 0);

        // ==================== TAB 5: SEARCH & RULES ====================
        addCtrl(5, L"STATIC", L"Root Search Precedence & Per-Category Caps (drag to reorder; 0 = disabled, refills empty slots):", 0, cx, 50, cw, 18, 0);

        HWND catLb = addCtrl(5, L"LISTBOX", L"", WS_BORDER | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
            cx, 72, 240, 106, IDC_CAT_ORDER,
            L"Drag any category up or down to set root-search precedence (top = highest priority). Empty slots dynamically refill in this same order.", true);
        if (catLb) {
            SetPropW(catLb, L"QPCatSelf", this);
            WNDPROC prevCatProc = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(catLb, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(catOrderListProc)));
            SetPropW(catLb, L"QPCatOldProc", reinterpret_cast<HANDLE>(prevCatProc));
        }

        addCtrl(5, L"BUTTON", L"Move Up",   BS_OWNERDRAW, cx + 248, 72,  94, 32, IDC_CAT_UP,    L"Raise selected category's precedence.");
        addCtrl(5, L"BUTTON", L"Move Down", BS_OWNERDRAW, cx + 248, 110, 94, 32, IDC_CAT_DOWN,  L"Lower selected category's precedence.");
        addCtrl(5, L"BUTTON", L"Reset",     BS_OWNERDRAW, cx + 248, 148, 94, 30, IDC_CAT_RESET, L"Restore default category order (Apps, Settings, Files, Commands, Other) and caps.");

        int lx1 = cx + 356;
        int lx2 = cx + 518;
        syncing_cat_edits_ = true;
        addCtrl(5, L"STATIC", L"Apps Max:",     0, lx1, 75,  80, 20, 0);
        addCtrl(5, L"EDIT", std::to_wstring(std::clamp(draft_.limit_apps, 0, 10)).c_str(),     WS_BORDER | ES_NUMBER, lx1 + 82, 72,  48, 24, IDC_LIM_APPS,
            L"Max Apps shown in Pass 1 (0-10). Set 0 to hide Apps from root search.", true);

        addCtrl(5, L"STATIC", L"Settings Max:", 0, lx2, 75,  90, 20, 0);
        addCtrl(5, L"EDIT", std::to_wstring(std::clamp(draft_.limit_settings, 0, 10)).c_str(), WS_BORDER | ES_NUMBER, lx2 + 92, 72,  48, 24, IDC_LIM_SETTINGS,
            L"Max Windows Settings shown in Pass 1 (0-10). Set 0 to hide from root search.", true);

        addCtrl(5, L"STATIC", L"Files Max:",    0, lx1, 109, 80, 20, 0);
        addCtrl(5, L"EDIT", std::to_wstring(std::clamp(draft_.limit_files, 0, 10)).c_str(),    WS_BORDER | ES_NUMBER, lx1 + 82, 106, 48, 24, IDC_LIM_FILES,
            L"Max local Files shown in Pass 1 (0-10). Set 0 to hide from root search.", true);

        addCtrl(5, L"STATIC", L"Commands:",     0, lx2, 109, 90, 20, 0);
        addCtrl(5, L"EDIT", std::to_wstring(std::clamp(draft_.limit_commands, 0, 10)).c_str(), WS_BORDER | ES_NUMBER, lx2 + 92, 106, 48, 24, IDC_LIM_COMMANDS,
            L"Max Commands & Power Plans shown in Pass 1 (0-10). Set 0 to hide.", true);

        addCtrl(5, L"STATIC", L"Other Max:",    0, lx1, 143, 80, 20, 0);
        addCtrl(5, L"EDIT", std::to_wstring(std::clamp(draft_.limit_other, 0, 10)).c_str(),    WS_BORDER | ES_NUMBER, lx1 + 82, 140, 48, 24, IDC_LIM_OTHER,
            L"Max Other items (URLs, Recent Clip, Web) in Pass 1 (0-10). Calculator always stays #1.", true);

        addCtrl(5, L"STATIC", L"0-10 per type\r\n0 = off (no refill)", 0, lx2, 138, 146, 34, 0);
        syncing_cat_edits_ = false;
        syncCategoryOrderListBox(h, 0);

        addCtrl(5, L"STATIC", L"Indexed Folders (keeps HDD fast):", 0, cx, 194, 300, 18, 0);
        addCtrl(5, L"BUTTON", L"+ Browse Folder", BS_OWNERDRAW, cx + cw - 135, 190, 135, 24, IDC_ADD_FOLDER,
            L"Browse for a folder to include in QuickPalette's fast file search.");
        std::wstring foldersTxt;
        for (const auto& f : draft_.search_folders) foldersTxt += f + L"\r\n";
        addCtrl(5, L"EDIT", foldersTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 218, cw, 84, IDC_FOLDERS,
            L"One folder path per line. Only these folders are scanned for local files.", true);

        addCtrl(5, L"STATIC", L"Web Bangs (Format: trigger=Chip Label|https://site.com/search?q={q}):", 0, cx, 310, cw, 18, 0);
        std::wstring bangsTxt;
        for (const auto& b : draft_.bangs) bangsTxt += b.trigger + L"=" + b.label + L"|" + b.url_template + L"\r\n";
        addCtrl(5, L"EDIT", bangsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 330, cw, 100, IDC_BANGS,
            L"Type trigger + Space (e.g. g, yt, gh) to search directly on that site.", true);

        addCtrl(5, L"STATIC", L"Custom Commands (Format: Command Name=executable or shell command):", 0, cx, 438, cw, 18, 0);
        std::wstring cmdsTxt;
        for (const auto& c : draft_.custom_commands) cmdsTxt += c.name + L"=" + c.command + L"\r\n";
        addCtrl(5, L"EDIT", cmdsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, cx, 458, cw, 98, IDC_CMDS,
            L"Define custom launch commands searchable by name.", true);

        // ==================== TAB 6: AI & CLIPBOARD ====================
        bool hasSavedKey = (ctx_ && ctx_->config && !ctx_->config->gemini_api_key.empty());

        addCtrl(6, L"STATIC", L"Gemini API Key (encrypted locally via Windows DPAPI):", 0, cx, 48, cw, 18, 0);
        addCtrl(6, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | ES_PASSWORD, cx, 68, 480, 26, IDC_API_KEY,
            L"Paste your Google AI Studio Gemini API key. Encrypted securely per Windows user.");
        addCtrl(6, L"BUTTON", L"Clear Key", BS_OWNERDRAW, cx + 490, 67, 135, 28, IDC_CLEAR_KEY,
            L"Erases your saved API key from config.ini.");

        const wchar_t* keyStat = hasSavedKey
            ? L"Status: API key saved (leave box blank to keep current key)"
            : L"Status: No API key saved yet";
        addCtrl(6, L"STATIC", keyStat, 0, cx, 98, cw, 18, IDC_API_STATUS);

        addCtrl(6, L"STATIC", L"Model Tier:", 0, cx, 122, 84, 20, 0);
        addCtrl(6, L"BUTTON", L"Free Only",  BS_OWNERDRAW, cx + 88,  118, 96, 26, IDC_TIER_FREE,
            L"Shows only free-tier Gemini & Gemma models (Hydrogen, Flash, Flash-Lite, Gemma) in Settings and the chat switcher.");
        addCtrl(6, L"BUTTON", L"All Models", BS_OWNERDRAW, cx + 190, 118, 96, 26, IDC_TIER_ALL,
            L"Shows both Free and Paid Gemini models.");
        addCtrl(6, L"BUTTON", L"Paid Only",  BS_OWNERDRAW, cx + 292, 118, 96, 26, IDC_TIER_PAID,
            L"Shows only paid-tier Gemini models (Pro, Argon, Carbon, etc.).");
        addCtrl(6, L"BUTTON", L"Refresh Models", BS_OWNERDRAW, cx + 490, 118, 135, 26, IDC_REFRESH_MODELS,
            L"Queries Gemini API for the live list of chat models supported by your key.");

        addCtrl(6, L"STATIC", L"Active Model:", 0, cx, 152, 88, 20, 0);
        addCtrl(6, L"COMBOBOX", L"", CBS_DROPDOWN | WS_VSCROLL | CBS_AUTOHSCROLL, cx + 92, 148, 275, 210, IDC_AI_MODEL,
            L"Primary Gemini model for ? chat and uploaded image analysis. You can also switch fast via Ctrl+M in chat.", true);
        addCtrl(6, L"STATIC", L"Quota: --", 0, cx + 376, 152, 250, 20, IDC_MODEL_USAGE,
            L"Active local RPM (60s window) and Daily (midnight PT reset) usage for the selected model.", true);

        const wchar_t* modStat = hasSavedKey
            ? L"Click 'Refresh Models' to load live Free & Paid models from your API key."
            : L"Enter your API key and click 'Refresh Models' to load available models.";
        addCtrl(6, L"STATIC", modStat, 0, cx, 178, cw, 18, IDC_MODEL_STATUS);

        setChk(addCtrl(6, L"BUTTON", L"Auto-Fallback on 503/429 errors", BS_AUTOCHECKBOX, cx, 202, 265, 22, IDC_AI_AUTO_FALLBACK,
            L"If a model hits high demand (503) or rate limits (429), cools it down and immediately retries with the next preferred model."), draft_.ai_auto_fallback);
        setChk(addCtrl(6, L"BUTTON", L"Live Google Search Grounding (up-to-date answers + sources)", BS_AUTOCHECKBOX, cx + 275, 202, 375, 22, IDC_AI_WEB_SEARCH,
            L"Enables Google Search grounding for real-time facts and clickable Sources. Automatically retries without search if a model does not support it."), draft_.ai_web_search);

        addCtrl(6, L"STATIC", L"Model Order (drag & drop to reorder \u2014 used by dropdown & auto-fallback):", 0, cx, 226, 520, 18, 0);
        HWND ordLb = addCtrl(6, L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
            cx, 246, 520, 74, IDC_AI_FALLBACKS,
            L"Drag any model up or down to change its priority. Both the Ctrl+M switcher and auto-fallback follow this exact order.", true);
        if (ordLb) {
            SetPropW(ordLb, L"QPSelf", this);
            WNDPROC prevProc = reinterpret_cast<WNDPROC>(
                SetWindowLongPtrW(ordLb, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(modelOrderListProc)));
            SetPropW(ordLb, L"QPOldProc", reinterpret_cast<HANDLE>(prevProc));
        }
        addCtrl(6, L"BUTTON", L"Move Up",   BS_OWNERDRAW, cx + 528, 246, 97, 34, IDC_MODEL_UP,   L"Move selected model higher in priority.");
        addCtrl(6, L"BUTTON", L"Move Down", BS_OWNERDRAW, cx + 528, 286, 97, 34, IDC_MODEL_DOWN, L"Move selected model lower in priority.");

        addCtrl(6, L"STATIC", L"Chat Input:", 0, cx, 330, 86, 20, 0);
        addCtrl(6, L"BUTTON", L"Bottom", BS_OWNERDRAW, cx + 92,  326, 88, 26, IDC_AI_POS_BOT, L"Pins the AI prompt box to the bottom edge for natural chat flow.");
        addCtrl(6, L"BUTTON", L"Top",    BS_OWNERDRAW, cx + 186, 326, 88, 26, IDC_AI_POS_TOP, L"Keeps the AI prompt box at the top of the palette.");

        addCtrl(6, L"STATIC", L"Msg Style:", 0, cx + 296, 330, 76, 20, 0);
        addCtrl(6, L"BUTTON", L"User Pills", BS_OWNERDRAW, cx + 376, 326, 86, 26, IDC_CHAT_PILL,     L"Right-aligned compact pill for your prompts.");
        addCtrl(6, L"BUTTON", L"Hairline",   BS_OWNERDRAW, cx + 468, 326, 82, 26, IDC_CHAT_HAIRLINE, L"Left-aligned bold editorial prompt with a vertical accent hairline.");
        addCtrl(6, L"BUTTON", L"Indented",   BS_OWNERDRAW, cx + 556, 326, 82, 26, IDC_CHAT_INDENT,   L"Minimal borderless accent prompt with no bubble or bar.");

        addCtrl(6, L"STATIC", L"Code Box:", 0, cx, 362, 86, 20, 0);
        addCtrl(6, L"BUTTON", L"Recessed", BS_OWNERDRAW, cx + 92,  358, 88, 26, IDC_CODE_RECESSED, L"Slightly darker recessed box for AI code blocks (with Copy button).");
        addCtrl(6, L"BUTTON", L"Outline",  BS_OWNERDRAW, cx + 186, 358, 88, 26, IDC_CODE_OUTLINE,  L"Transparent outlined box for AI code blocks.");

        addCtrl(6, L"STATIC", L"Scrollbar:", 0, cx + 296, 362, 76, 20, 0);
        addCtrl(6, L"BUTTON", L"Thin",   BS_OWNERDRAW, cx + 376, 358, 86, 26, IDC_SCROLL_THIN, L"Always shows a minimal 4px accent scrollbar when scrollable.");
        addCtrl(6, L"BUTTON", L"Auto",   BS_OWNERDRAW, cx + 468, 358, 82, 26, IDC_SCROLL_AUTO, L"Faint scrollbar that brightens when dragging.");
        addCtrl(6, L"BUTTON", L"Hidden", BS_OWNERDRAW, cx + 556, 358, 82, 26, IDC_SCROLL_HIDE, L"Hides scrollbar completely (scroll with mouse wheel or Up/Down).");

        addCtrl(6, L"STATIC", L"Line Space:", 0, cx, 394, 86, 20, 0);
        addCtrl(6, L"BUTTON", L"Compact", BS_OWNERDRAW, cx + 92,  390, 80, 26, IDC_SPACE_COMPACT, L"Tighter line spacing to fit more text per screen.");
        addCtrl(6, L"BUTTON", L"Comfy",   BS_OWNERDRAW, cx + 178, 390, 80, 26, IDC_SPACE_COMFY,   L"Default comfortable reading line height.");
        addCtrl(6, L"BUTTON", L"Airy",    BS_OWNERDRAW, cx + 264, 390, 80, 26, IDC_SPACE_AIRY,    L"Generous airy line spacing for long explanations.");
        setChk(addCtrl(6, L"BUTTON", L"Show Model Pill in Chat", BS_AUTOCHECKBOX, cx + 376, 392, 220, 24, IDC_CHAT_SHOW_MODEL,
            L"Shows the clickable quick model-switcher pill inside the ? chat header (Ctrl+M always works)."), draft_.chat_show_model);

        addColSlider(6, cx, 426, L"Max Height:", 35, 80, draft_.chat_max_height_pct, IDC_SLD_CHATH, IDC_VAL_CHATH,
            L"Maximum chat viewport height as a percentage of your monitor height.");
        addCtrl(6, L"BUTTON", L"Open History", BS_OWNERDRAW, cx + 376, 424, 124, 26, IDC_OPEN_HISTORY,  L"Opens the readable ai_history.txt transcript in Notepad.");
        addCtrl(6, L"BUTTON", L"Clear Chats",  BS_OWNERDRAW, cx + 508, 424, 124, 26, IDC_CLEAR_HISTORY, L"Clears ai_history.txt, Recent Chats, and uploaded AI images.");

        addCtrl(6, L"STATIC", L"Clipboard History (cb + Space opens no-focus paste panel for text & full-res images):", 0, cx, 462, cw, 20, 0);
        setChk(addCtrl(6, L"BUTTON", L"Enable Clipboard History", BS_AUTOCHECKBOX, cx, 486, 205, 24, IDC_CB_ENABLE,
            L"Records copied text and full-resolution screenshots via Windows WM_CLIPBOARDUPDATE (0% idle CPU)."), draft_.clipboard_enabled);
        setChk(addCtrl(6, L"BUTTON", L"Persist Across Restarts", BS_AUTOCHECKBOX, cx + 220, 486, 200, 24, IDC_CB_PERSIST,
            L"Saves your clipboard history locally so clips and screenshots remain available after restarting Windows."), draft_.clipboard_persist);
        addCtrl(6, L"BUTTON", L"Clear Clips", BS_OWNERDRAW, cx + 490, 484, 135, 28, IDC_CB_CLEAR,
            L"Deletes all saved clipboard text entries and PNG image files immediately.");

        addCtrl(6, L"STATIC", L"Max Clips (5 - 100):", 0, cx, 522, 135, 20, 0);
        addCtrl(6, L"EDIT", std::to_wstring(draft_.clipboard_max_items).c_str(), WS_BORDER | ES_NUMBER, cx + 140, 518, 65, 26, IDC_CB_MAX,
            L"Maximum number of recent copied text & image items kept in memory/disk.");
        addCtrl(6, L"STATIC", L"AI Tips: Click model pill or Ctrl+M to switch models. Ctrl+V / Ctrl+O attach up to 5 images.", 0, cx + 220, 520, 420, 32, 0);

        rebuildModelComboForTier(h, false);
        
        // ==================== PERSISTENT FOOTER ====================
        int fy = cliH - FOOTER_H + 11;
        addCtrl(-1, L"BUTTON", L"Save & Apply",    BS_OWNERDRAW, cliW - 160, fy, 140, 34, IDC_SAVE,     L"Saves all changes to config.ini and applies them immediately.");
        addCtrl(-1, L"BUTTON", L"Open config.ini", BS_OWNERDRAW, cliW - 305, fy, 135, 34, IDC_OPEN_INI, L"Opens your raw config.ini file in Notepad.");
        addCtrl(-1, L"BUTTON", L"Reset Defaults",  BS_OWNERDRAW, cliW - 440, fy, 125, 34, IDC_RESET,    L"Resets all QuickPalette settings back to factory defaults.");

        syncDraftFromControls(h);
        switchTab(0);
    }

    void applyBuiltInTheme(HWND h, int idx) {
        const auto& themes = AppConfig::getBuiltInThemes();
        if (idx < 0 || idx >= static_cast<int>(themes.size())) return;
        const auto& t = themes[static_cast<size_t>(idx)];

        draft_.bg_color = t.bg_color;
        draft_.accent_color = t.accent_color;
        draft_.glass_blur = t.glass_blur;
        draft_.opacity = t.opacity;
        draft_.corner_radius = t.corner_radius;
        draft_.border_style = t.border_style;
        draft_.selection_style = t.selection_style;
        draft_.custom_text_color_enabled = false;

        SendMessageW(h, WM_SETREDRAW, FALSE, 0);
        SetWindowTextW(GetDlgItem(h, IDC_BGCOLOR), AppConfig::colorToHex(t.bg_color).c_str());
        SetWindowTextW(GetDlgItem(h, IDC_ACCENT), AppConfig::colorToHex(t.accent_color).c_str());
        SendMessageW(GetDlgItem(h, IDC_BLUR), BM_SETCHECK, t.glass_blur ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(GetDlgItem(h, IDC_CUSTOM_TXT_CHK), BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(GetDlgItem(h, IDC_SLD_OPACITY), TBM_SETPOS, TRUE, t.opacity);
        SendMessageW(GetDlgItem(h, IDC_SLD_RADIUS), TBM_SETPOS, TRUE, t.corner_radius);
        initThemeResources();
        BOOL dark = draft_.isLightTheme() ? FALSE : TRUE;
        DwmSetWindowAttribute(h, 20, &dark, sizeof(dark));
        status_msg_ = std::wstring(L"Theme '") + t.name + L"' previewing. Click Save & Apply to keep.";
        SendMessageW(h, WM_SETREDRAW, TRUE, 0);

        RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        showLivePreview(h, 1800);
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
        if (!ctx_ || !ctx_->config) return;
        syncDraftFromControls(h);
        auto* cfg = ctx_->config;

        // Tab 0
        std::wstring hk = AppConfig::trim(getEditText(GetDlgItem(h, IDC_HOTKEY)));
        if (!hk.empty()) draft_.hotkey = hk;
        draft_.open_with_win_key = (SendMessageW(GetDlgItem(h, IDC_WIN_KEY), BM_GETCHECK, 0, 0) == BST_CHECKED);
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
        draft_.limit_apps     = AppConfig::parseClampedLimit(getEditText(GetDlgItem(h, IDC_LIM_APPS)),     draft_.limit_apps);
        draft_.limit_settings = AppConfig::parseClampedLimit(getEditText(GetDlgItem(h, IDC_LIM_SETTINGS)), draft_.limit_settings);
        draft_.limit_files    = AppConfig::parseClampedLimit(getEditText(GetDlgItem(h, IDC_LIM_FILES)),    draft_.limit_files);
        draft_.limit_commands = AppConfig::parseClampedLimit(getEditText(GetDlgItem(h, IDC_LIM_COMMANDS)), draft_.limit_commands);
        draft_.limit_other    = AppConfig::parseClampedLimit(getEditText(GetDlgItem(h, IDC_LIM_OTHER)),    draft_.limit_other);
        if (draft_.category_order.empty()) {
            draft_.category_order = AppConfig::defaultCategoryOrder();
        }
        syncCategoryLimitEditsFromDraft(h);
        syncCategoryOrderListBox(h);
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
                std::wstring trig = AppConfig::trim(line.substr(0, eq));
                std::wstring lbl  = AppConfig::trim(line.substr(eq + 1, pipe - eq - 1));
                std::wstring tmpl = AppConfig::trim(line.substr(pipe + 1));
                if (!trig.empty() && !lbl.empty() && !tmpl.empty()) {
                    draft_.bangs.push_back({ trig, lbl, tmpl, AppConfig::defaultBangColor(trig) });
                }
            }
        }

        draft_.custom_commands.clear();
        std::wstringstream cs(getEditText(GetDlgItem(h, IDC_CMDS)));
        while (std::getline(cs, line)) {
            line = AppConfig::trim(line);
            size_t eq = line.find(L'=');
            if (eq != std::wstring::npos) {
                std::wstring cname = AppConfig::trim(line.substr(0, eq));
                std::wstring cexec = AppConfig::trim(line.substr(eq + 1));
                if (!cname.empty() && !cexec.empty()) {
                    draft_.custom_commands.push_back({ cname, cexec });
                }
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
        std::wstring newModel = AppConfig::normalizeModelId(getEditText(GetDlgItem(h, IDC_AI_MODEL)));
        if (!newModel.empty()) draft_.gemini_model = newModel;

        draft_.ai_auto_fallback = (SendMessageW(GetDlgItem(h, IDC_AI_AUTO_FALLBACK), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.ai_web_search = (SendMessageW(GetDlgItem(h, IDC_AI_WEB_SEARCH), BM_GETCHECK, 0, 0) == BST_CHECKED);
        
        draft_.chat_show_model = (SendMessageW(GetDlgItem(h, IDC_CHAT_SHOW_MODEL), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.clipboard_enabled = (SendMessageW(GetDlgItem(h, IDC_CB_ENABLE), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.clipboard_persist = (SendMessageW(GetDlgItem(h, IDC_CB_PERSIST), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.clipboard_max_items = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_CB_MAX)).c_str()), 5, 100);

        // Preserve live runtime maps from active config
        draft_.ini_path = cfg->ini_path;
        draft_.hidden_ids = cfg->hidden_ids;
        draft_.url_habits = cfg->url_habits;
        draft_.frecency = cfg->frecency;
        draft_.ai_model_quotas = cfg->ai_model_quotas;
        draft_.ai_paid_detected = cfg->ai_paid_detected;

        *cfg = draft_;
        cfg->save();
        initThemeResources();

        BOOL dark = cfg->isLightTheme() ? FALSE : TRUE;
        DwmSetWindowAttribute(h, 20, &dark, sizeof(dark));

        if (ctx_->reload_config) ctx_->reload_config();
        if (ctx_->main_hwnd && IsWindow(ctx_->main_hwnd)) {
            PostMessageW(ctx_->main_hwnd, WM_APP + 2, 0, 0);
        }
        updateModelUsageLabel(h);
        setStatus(h, L"Saved to config.ini & applied!");

        if (keyUpdated) {
            models_loaded_once_ = false;
            refreshAvailableModels(h);
        }
    }
    // Double-buffered paint -> eliminates settings window flicker completely
    void paintWindow(HWND h, HDC hdc) {
        RECT rc{};
        GetClientRect(h, &rc);
        int w = rc.right - rc.left;
        int hh = rc.bottom - rc.top;
        if (w <= 0 || hh <= 0) return;

        HDC memDC = ensureDlgBuffer(hdc, w, hh);
        if (!memDC) return;

        {
            Gdiplus::Graphics g(memDC);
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
            g.FillRectangle(&bgBrush, 0, 0, w, hh);
            g.FillRectangle(&sideBrush, 0, 0, SIDEBAR_W, hh);

            Gdiplus::Pen divPen(Gdiplus::Color(light ? 28 : 30, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
            g.DrawLine(&divPen, SIDEBAR_W, 0, SIDEBAR_W, hh);
            g.DrawLine(&divPen, SIDEBAR_W, hh - FOOTER_H, w, hh - FOOTER_H);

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
                LineIcons::IconKind::Gear, LineIcons::IconKind::Sliders, LineIcons::IconKind::App,
                LineIcons::IconKind::Command, LineIcons::IconKind::Image, LineIcons::IconKind::Folder,
                LineIcons::IconKind::Sparkles
            };

            for (int i = 0; i < 7; ++i) {
                float y = 66.0f + i * 42.0f;
                nav_rects_[i] = { 12, static_cast<LONG>(y), SIDEBAR_W - 12, static_cast<LONG>(y + 35) };
                bool sel = (i == active_tab_);
                if (sel) {
                    Gdiplus::GraphicsPath p;
                    addRoundedRect(p, 12.0f, y, static_cast<float>(SIDEBAR_W - 24), 35.0f, 8.0f);
                    Gdiplus::SolidBrush selBr(Gdiplus::Color(45, GetRValue(acc), GetGValue(acc), GetBValue(acc)));
                    g.FillPath(&selBr, &p);
                    Gdiplus::Pen selPen(Gdiplus::Color(85, GetRValue(acc), GetGValue(acc), GetBValue(acc)), 1.0f);
                    g.DrawPath(&selPen, &p);
                }
                LineIcons::draw(g, tabIcons[i], 22.0f, y + 10.0f, 15.0f,
                    sel ? Gdiplus::Color(255, GetRValue(acc), GetGValue(acc), GetBValue(acc))
                        : Gdiplus::Color(200, GetRValue(mut), GetGValue(mut), GetBValue(mut)), 1.4f);

                g.DrawString(tabs[i], -1, &navF, Gdiplus::PointF(44.0f, y + 8.0f), sel ? &fgBr : &mutBr);
            }

            g.DrawString(tabs[active_tab_], -1, &headF, Gdiplus::PointF(static_cast<float>(SIDEBAR_W + 24), 16.0f), &fgBr);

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

            if (active_tab_ == 4) {
                Gdiplus::RectF box(static_cast<float>(icon_preview_box_.left), static_cast<float>(icon_preview_box_.top),
                    static_cast<float>(icon_preview_box_.right - icon_preview_box_.left),
                    static_cast<float>(icon_preview_box_.bottom - icon_preview_box_.top));
                Gdiplus::GraphicsPath p;
                addRoundedRect(p, box.X, box.Y, box.Width, box.Height, 10.0f);
                COLORREF cardCol = shadeColor(bg, light ? -6 : 10);
                Gdiplus::SolidBrush cb(Gdiplus::Color(255, GetRValue(cardCol), GetGValue(cardCol), GetBValue(cardCol)));
                Gdiplus::Pen cp(Gdiplus::Color(45, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                g.FillPath(&cb, &p);
                g.DrawPath(&cp, &p);

                if (studio_selected_ >= 0 && studio_selected_ < static_cast<int>(studio_apps_.size())) {
                    const auto& app = studio_apps_[static_cast<size_t>(studio_selected_)];
                    Gdiplus::Color icCol = (draft_.icon_tint == 1)
                        ? Gdiplus::Color(255, GetRValue(acc), GetGValue(acc), GetBValue(acc))
                        : Gdiplus::Color(255, GetRValue(fg), GetGValue(fg), GetBValue(fg));

                    LineIcons::drawForItem(g, draft_, L"Apps", L"APP", app.title, app.shell_path,
                        box.X + 24.0f, box.Y + 20.0f, 48.0f, icCol, 1.5f);
                    LineIcons::drawForItem(g, draft_, L"Apps", L"APP", app.title, app.shell_path,
                        box.X + 90.0f, box.Y + 46.0f, 18.0f, icCol, 1.45f);

                    Gdiplus::StringFormat sf;
                    sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
                    g.DrawString(app.title.c_str(), -1, &navF,
                        Gdiplus::RectF(box.X + 16.0f, box.Y + 84.0f, box.Width - 32.0f, 22.0f), &sf, &fgBr);

                    std::wstring pLbl = std::wstring(L"Preset: ") + LineIcons::AppIconCache::presetName(app.preset);
                    if (app.has_custom_image) pLbl += L" (Custom Image)";
                    g.DrawString(pLbl.c_str(), -1, &smallF,
                        Gdiplus::RectF(box.X + 16.0f, box.Y + 110.0f, box.Width - 32.0f, 20.0f), &sf, &accBr);
                } else {
                    Gdiplus::StringFormat csf;
                    csf.SetAlignment(Gdiplus::StringAlignmentCenter);
                    csf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    g.DrawString(L"No cached apps yet.\nSearch an app name to inspect,\nretry presets, or import an image.",
                        -1, &smallF, box, &csf, &mutBr);
                }
            }

            if (!status_msg_.empty()) {
                Gdiplus::StringFormat stSf;
                stSf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                stSf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
                g.DrawString(status_msg_.c_str(), -1, &statF,
                    Gdiplus::RectF(static_cast<float>(SIDEBAR_W + 18), static_cast<float>(hh - FOOTER_H + 19),
                        std::max(100.0f, static_cast<float>(w - SIDEBAR_W - 470)), 22.0f), &stSf, &accBr);
            }
        }

        BitBlt(hdc, 0, 0, w, hh, memDC, 0, 0, SRCCOPY);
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
        case IDC_CARET_FOCUS:     return draft_.caret_style == 4;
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
        case IDC_TIER_FREE:       return draft_.ai_model_tier == 0;
        case IDC_TIER_ALL:        return draft_.ai_model_tier == 1;
        case IDC_TIER_PAID:       return draft_.ai_model_tier == 2;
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

    // Double-buffered owner-draw button -> zero flicker on click/toggle
    void drawOwnerButton(LPDRAWITEMSTRUCT dis) {
        RECT r = dis->rcItem;
        int bw = r.right - r.left;
        int bh = r.bottom - r.top;
        if (bw <= 0 || bh <= 0) return;

        HDC memDC = CreateCompatibleDC(dis->hDC);
        if (!memDC) return;
        HBITMAP memBmp = CreateCompatibleBitmap(dis->hDC, bw, bh);
        if (!memBmp) {
            DeleteDC(memDC);
            return;
        }
        HBITMAP oldBmp = static_cast<HBITMAP>(SelectObject(memDC, memBmp));

        {
            Gdiplus::Graphics g(memDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            bool light = draft_.isLightTheme();
            COLORREF bg = draft_.bg_color;
            COLORREF acc = draft_.accent_color;
            COLORREF fg = draft_.effectiveTextColor();

            Gdiplus::SolidBrush outerBr(Gdiplus::Color(255, GetRValue(bg), GetGValue(bg), GetBValue(bg)));
            g.FillRectangle(&outerBr, 0, 0, bw, bh);

            if (dis->CtlID >= IDC_THEME_BASE && dis->CtlID < IDC_THEME_BASE + 8) {
                int tIdx = static_cast<int>(dis->CtlID - IDC_THEME_BASE);
                const auto& t = AppConfig::getBuiltInThemes()[static_cast<size_t>(tIdx)];
                bool active = (draft_.bg_color == t.bg_color && draft_.accent_color == t.accent_color);

                Gdiplus::GraphicsPath path;
                addRoundedRect(path, 1.0f, 1.0f, static_cast<float>(bw - 2), static_cast<float>(bh - 2), 8.0f);
                Gdiplus::SolidBrush fillBr(Gdiplus::Color(255, GetRValue(t.bg_color), GetGValue(t.bg_color), GetBValue(t.bg_color)));
                g.FillPath(&fillBr, &path);

                Gdiplus::Pen borderPen(active
                    ? Gdiplus::Color(235, GetRValue(t.accent_color), GetGValue(t.accent_color), GetBValue(t.accent_color))
                    : Gdiplus::Color(60, 140, 145, 160), active ? 1.8f : 1.0f);
                g.DrawPath(&borderPen, &path);

                Gdiplus::SolidBrush dotBr(Gdiplus::Color(255, GetRValue(t.accent_color), GetGValue(t.accent_color), GetBValue(t.accent_color)));
                g.FillEllipse(&dotBr, 11.0f, static_cast<float>(bh) * 0.5f - 5.0f, 10.0f, 10.0f);

                bool tLight = ShellUtils::isLightColor(t.bg_color);
                Gdiplus::SolidBrush txtBr(tLight ? Gdiplus::Color(255, 24, 26, 32) : Gdiplus::Color(255, 238, 242, 248));
                Gdiplus::FontFamily fam(L"Segoe UI");
                Gdiplus::Font f(&fam, 12.5f, active ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                Gdiplus::StringFormat sf;
                sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                g.DrawString(t.name, -1, &f, Gdiplus::RectF(27.0f, 0.0f, static_cast<float>(bw - 32), static_cast<float>(bh)), &sf, &txtBr);
            } else {
                bool primary = (dis->CtlID == IDC_SAVE);
                bool activeToggle = isToggleActive(dis->CtlID);
                bool pressed = (dis->itemState & ODS_SELECTED) != 0;

                Gdiplus::GraphicsPath path;
                addRoundedRect(path, 1.0f, 1.0f, static_cast<float>(bw - 2), static_cast<float>(bh - 2), 7.0f);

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
                g.DrawString(text, -1, &f, Gdiplus::RectF(0.0f, 0.0f, static_cast<float>(bw), static_cast<float>(bh)), &sf, &txtBr);
            }
        }

        BitBlt(dis->hDC, r.left, r.top, bw, bh, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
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
        case WM_ERASEBKGND:
            return 1;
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
            if (self->active_tab_ == 4) InvalidateRect(h, &self->icon_preview_box_, FALSE);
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
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, self->draft_.effectiveTextColor());
            SetBkColor(hdc, self->draft_.bg_color);
            return reinterpret_cast<LRESULT>(self->br_bg_);
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, self->draft_.effectiveTextColor());
            SetBkColor(hdc, shadeColor(self->draft_.bg_color, self->draft_.isLightTheme() ? -12 : 18));
            return reinterpret_cast<LRESULT>(self->br_input_);
        }
        case WM_DRAWITEM:
            self->drawOwnerButton(reinterpret_cast<LPDRAWITEMSTRUCT>(lp));
            return TRUE;
        case WM_LBUTTONDOWN: {
            POINT pt{ static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
            for (int i = 0; i < 7; ++i) {
                if (PtInRect(&self->nav_rects_[i], pt)) {
                    if (i != self->active_tab_) self->switchTab(i);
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
                self->studio_selected_ = static_cast<int>(SendMessageW(GetDlgItem(h, IDC_ICON_LIST), LB_GETCURSEL, 0, 0));
                InvalidateRect(h, &self->icon_preview_box_, FALSE);
                return 0;
            }
            if (id == IDC_FONT_FAMILY && (code == CBN_SELCHANGE || code == CBN_EDITCHANGE) && self->active_tab_ == 1) {
                self->showLivePreview(h, 1400);
                return 0;
            }
            if (id == IDC_AI_MODEL && (code == CBN_SELCHANGE || code == CBN_EDITCHANGE)) {
                if (code == CBN_SELCHANGE) {
                    HWND cb = GetDlgItem(h, IDC_AI_MODEL);
                    int sel = static_cast<int>(SendMessageW(cb, CB_GETCURSEL, 0, 0));
                    if (sel >= 0) {
                        wchar_t buf[128]{};
                        if (SendMessageW(cb, CB_GETLBTEXT, static_cast<WPARAM>(sel), reinterpret_cast<LPARAM>(buf)) != CB_ERR) {
                            std::wstring m = AppConfig::normalizeModelId(buf);
                            std::wstring txt;
                            if (self->ctx_ && self->ctx_->get_ai_model_usage_summary) {
                                txt = L"Quota: " + self->ctx_->get_ai_model_usage_summary(m);
                            } else {
                                ModelQuotaSpec q = self->draft_.getModelQuotaSpec(m);
                                txt = q.is_free
                                    ? (L"Free: " + std::to_wstring(q.rpm) + L" RPM \u00B7 " + std::to_wstring(q.rpd) + L"/day")
                                    : L"Paid tier model";
                            }
                            SetWindowTextW(GetDlgItem(h, IDC_MODEL_USAGE), txt.c_str());
                            return 0;
                        }
                    }
                }
                self->updateModelUsageLabel(h);
                return 0;
            }
            if ((id == IDC_BGCOLOR || id == IDC_ACCENT || id == IDC_TXTCOLOR) && code == EN_CHANGE && self->active_tab_ == 1) {
                self->showLivePreview(h, 1400);
                RECT swRc{ SIDEBAR_W + 24, 450, WIN_W - 20, 464 };
                InvalidateRect(h, &swRc, FALSE);
                return 0;
            }

            if (id >= IDC_LIM_APPS && id <= IDC_LIM_OTHER && code == EN_CHANGE && !self->syncing_cat_edits_) {
                std::wstring txt = getEditText(GetDlgItem(h, id));
                if (!txt.empty()) {
                    int val = AppConfig::parseClampedLimit(txt, 0);
                    if (id == IDC_LIM_APPS)          self->draft_.limit_apps = val;
                    else if (id == IDC_LIM_SETTINGS) self->draft_.limit_settings = val;
                    else if (id == IDC_LIM_FILES)    self->draft_.limit_files = val;
                    else if (id == IDC_LIM_COMMANDS) self->draft_.limit_commands = val;
                    else if (id == IDC_LIM_OTHER)    self->draft_.limit_other = val;
                    self->syncCategoryOrderListBox(h);
                }
                return 0;
            }

            switch (id) {
            case IDC_SHOW_PREVIEW_1:
            case IDC_SHOW_PREVIEW_2: self->showLivePreview(h, 2500); break;
            case IDC_BLUR:
            case IDC_CUSTOM_TXT_CHK: self->showLivePreview(h, 1400); break;
            case IDC_BORDER_OFF:    self->draft_.border_style = 0; self->repaintButtons(h, { IDC_BORDER_OFF, IDC_BORDER_SUBTLE, IDC_BORDER_ACCENT }); self->showLivePreview(h, 1400); break;
            case IDC_BORDER_SUBTLE: self->draft_.border_style = 1; self->repaintButtons(h, { IDC_BORDER_OFF, IDC_BORDER_SUBTLE, IDC_BORDER_ACCENT }); self->showLivePreview(h, 1400); break;
            case IDC_BORDER_ACCENT: self->draft_.border_style = 2; self->repaintButtons(h, { IDC_BORDER_OFF, IDC_BORDER_SUBTLE, IDC_BORDER_ACCENT }); self->showLivePreview(h, 1400); break;
            case IDC_PAD_COMPACT:   self->draft_.padding_mode = 0; self->repaintButtons(h, { IDC_PAD_COMPACT, IDC_PAD_BALANCED, IDC_PAD_SPACIOUS }); self->showLivePreview(h, 1400); break;
            case IDC_PAD_BALANCED:  self->draft_.padding_mode = 1; self->repaintButtons(h, { IDC_PAD_COMPACT, IDC_PAD_BALANCED, IDC_PAD_SPACIOUS }); self->showLivePreview(h, 1400); break;
            case IDC_PAD_SPACIOUS:  self->draft_.padding_mode = 2; self->repaintButtons(h, { IDC_PAD_COMPACT, IDC_PAD_BALANCED, IDC_PAD_SPACIOUS }); self->showLivePreview(h, 1400); break;
            case IDC_STYLE_ZEN:
                self->draft_.launcher_style = 0;
                SendMessageW(GetDlgItem(h, IDC_DOCK_ENABLE), BM_SETCHECK, BST_UNCHECKED, 0);
                self->repaintButtons(h, { IDC_STYLE_ZEN, IDC_STYLE_DOCK });
                self->showLivePreview(h, 1400);
                break;
            case IDC_STYLE_DOCK:
                self->draft_.launcher_style = 1;
                SendMessageW(GetDlgItem(h, IDC_DOCK_ENABLE), BM_SETCHECK, BST_CHECKED, 0);
                self->repaintButtons(h, { IDC_STYLE_ZEN, IDC_STYLE_DOCK });
                self->showLivePreview(h, 1400);
                break;
            case IDC_SEARCH_TOP:  self->draft_.search_box_pos = 0; self->repaintButtons(h, { IDC_SEARCH_TOP, IDC_SEARCH_BOT }); self->showLivePreview(h, 1400); break;
            case IDC_SEARCH_BOT:  self->draft_.search_box_pos = 1; self->repaintButtons(h, { IDC_SEARCH_TOP, IDC_SEARCH_BOT }); self->showLivePreview(h, 1400); break;
            case IDC_CAT_FLAT:    self->draft_.categorize_results = false; self->repaintButtons(h, { IDC_CAT_FLAT, IDC_CAT_GROUP }); self->showLivePreview(h, 1400); break;
            case IDC_CAT_GROUP:   self->draft_.categorize_results = true;  self->repaintButtons(h, { IDC_CAT_FLAT, IDC_CAT_GROUP }); self->showLivePreview(h, 1400); break;
            case IDC_DIV_NONE:    self->draft_.header_divider = 0; self->repaintButtons(h, { IDC_DIV_NONE, IDC_DIV_SUBTLE, IDC_DIV_FULL }); self->showLivePreview(h, 1400); break;
            case IDC_DIV_SUBTLE:  self->draft_.header_divider = 1; self->repaintButtons(h, { IDC_DIV_NONE, IDC_DIV_SUBTLE, IDC_DIV_FULL }); self->showLivePreview(h, 1400); break;
            case IDC_DIV_FULL:    self->draft_.header_divider = 2; self->repaintButtons(h, { IDC_DIV_NONE, IDC_DIV_SUBTLE, IDC_DIV_FULL }); self->showLivePreview(h, 1400); break;
            case IDC_SEL_PILL:    self->draft_.selection_style = 0; self->repaintButtons(h, { IDC_SEL_PILL, IDC_SEL_TINT, IDC_SEL_OUTLINE, IDC_SEL_STRIPE, IDC_SEL_GLOW }); self->showLivePreview(h, 1400); break;
            case IDC_SEL_TINT:    self->draft_.selection_style = 1; self->repaintButtons(h, { IDC_SEL_PILL, IDC_SEL_TINT, IDC_SEL_OUTLINE, IDC_SEL_STRIPE, IDC_SEL_GLOW }); self->showLivePreview(h, 1400); break;
            case IDC_SEL_OUTLINE: self->draft_.selection_style = 2; self->repaintButtons(h, { IDC_SEL_PILL, IDC_SEL_TINT, IDC_SEL_OUTLINE, IDC_SEL_STRIPE, IDC_SEL_GLOW }); self->showLivePreview(h, 1400); break;
            case IDC_SEL_STRIPE:  self->draft_.selection_style = 3; self->repaintButtons(h, { IDC_SEL_PILL, IDC_SEL_TINT, IDC_SEL_OUTLINE, IDC_SEL_STRIPE, IDC_SEL_GLOW }); self->showLivePreview(h, 1400); break;
            case IDC_SEL_GLOW:    self->draft_.selection_style = 4; self->repaintButtons(h, { IDC_SEL_PILL, IDC_SEL_TINT, IDC_SEL_OUTLINE, IDC_SEL_STRIPE, IDC_SEL_GLOW }); self->showLivePreview(h, 1400); break;
            case IDC_CHIP_SOLID:   self->draft_.chip_style = 0; self->repaintButtons(h, { IDC_CHIP_SOLID, IDC_CHIP_SOFT, IDC_CHIP_OUTLINE, IDC_CHIP_TEXT }); break;
            case IDC_CHIP_SOFT:    self->draft_.chip_style = 1; self->repaintButtons(h, { IDC_CHIP_SOLID, IDC_CHIP_SOFT, IDC_CHIP_OUTLINE, IDC_CHIP_TEXT }); break;
            case IDC_CHIP_OUTLINE: self->draft_.chip_style = 2; self->repaintButtons(h, { IDC_CHIP_SOLID, IDC_CHIP_SOFT, IDC_CHIP_OUTLINE, IDC_CHIP_TEXT }); break;
            case IDC_CHIP_TEXT:    self->draft_.chip_style = 3; self->repaintButtons(h, { IDC_CHIP_SOLID, IDC_CHIP_SOFT, IDC_CHIP_OUTLINE, IDC_CHIP_TEXT }); break;
            case IDC_CARET_THIN:   self->draft_.caret_style = 0; self->repaintButtons(h, { IDC_CARET_THIN, IDC_CARET_MED, IDC_CARET_UNDER, IDC_CARET_BLOCK, IDC_CARET_FOCUS }); break;
            case IDC_CARET_MED:    self->draft_.caret_style = 1; self->repaintButtons(h, { IDC_CARET_THIN, IDC_CARET_MED, IDC_CARET_UNDER, IDC_CARET_BLOCK, IDC_CARET_FOCUS }); break;
            case IDC_CARET_UNDER:  self->draft_.caret_style = 2; self->repaintButtons(h, { IDC_CARET_THIN, IDC_CARET_MED, IDC_CARET_UNDER, IDC_CARET_BLOCK, IDC_CARET_FOCUS }); break;
            case IDC_CARET_BLOCK:  self->draft_.caret_style = 3; self->repaintButtons(h, { IDC_CARET_THIN, IDC_CARET_MED, IDC_CARET_UNDER, IDC_CARET_BLOCK, IDC_CARET_FOCUS }); break;
            case IDC_CARET_FOCUS:  self->draft_.caret_style = 4; self->repaintButtons(h, { IDC_CARET_THIN, IDC_CARET_MED, IDC_CARET_UNDER, IDC_CARET_BLOCK, IDC_CARET_FOCUS }); self->showLivePreview(h, 1600); break;
            case IDC_SHOW_GEAR:
            case IDC_SHOW_SEARCH_ICON:
            case IDC_SHOW_TYPELABELS:
            case IDC_SHOW_ARROW:
            case IDC_SHOW_QUICKNUMS:
            case IDC_SHOW_PLACEHOLDER: self->showLivePreview(h, 1400); break;
            case IDC_DOCK_ENABLE: {
                bool on = (SendMessageW(GetDlgItem(h, IDC_DOCK_ENABLE), BM_GETCHECK, 0, 0) == BST_CHECKED);
                self->draft_.launcher_style = on ? 1 : 0;
                self->repaintButtons(h, { IDC_STYLE_ZEN, IDC_STYLE_DOCK });
                break;
            }
            case IDC_DOCK_PILL:     self->draft_.dock_style = 0; self->repaintButtons(h, { IDC_DOCK_PILL, IDC_DOCK_GHOST, IDC_DOCK_ICONONLY }); break;
            case IDC_DOCK_GHOST:    self->draft_.dock_style = 1; self->repaintButtons(h, { IDC_DOCK_PILL, IDC_DOCK_GHOST, IDC_DOCK_ICONONLY }); break;
            case IDC_DOCK_ICONONLY: self->draft_.dock_style = 2; self->repaintButtons(h, { IDC_DOCK_PILL, IDC_DOCK_GHOST, IDC_DOCK_ICONONLY }); break;
            case IDC_DOCK_BELOW:    self->draft_.dock_position = 0; self->repaintButtons(h, { IDC_DOCK_BELOW, IDC_DOCK_ABOVE }); break;
            case IDC_DOCK_ABOVE:    self->draft_.dock_position = 1; self->repaintButtons(h, { IDC_DOCK_BELOW, IDC_DOCK_ABOVE }); break;
            case IDC_DOCK_ADD_ASK:  self->appendDockLine(h, L"Ask AI|internal:ask"); break;
            case IDC_DOCK_ADD_CB:   self->appendDockLine(h, L"Clipboard|internal:clipboard"); break;
            case IDC_DOCK_ADD_CALC: self->appendDockLine(h, L"Calculator|calc.exe"); break;
            case IDC_DOCK_ADD_SET:  self->appendDockLine(h, L"Settings|internal:settings"); break;
            case IDC_DOCK_ADD_LOCK: self->appendDockLine(h, L"Lock PC|internal:lock"); break;
            case IDC_DOCK_ADD_TERM: self->appendDockLine(h, L"Terminal|wt.exe"); break;
            case IDC_DOCK_ADD_EDGE: self->appendDockLine(h, L"Edge|msedge.exe"); break;
            case IDC_DOCK_RESET: {
                self->draft_.setDefaultDock();
                std::wstring txt;
                for (const auto& d : self->draft_.dock_items) txt += d.label + L"|" + d.action + L"\r\n";
                SetWindowTextW(GetDlgItem(h, IDC_DOCK_EDIT), txt.c_str());
                break;
            }
            case IDC_ICON_MODE_BRAND: self->draft_.icon_mode = 0; self->repaintButtons(h, { IDC_ICON_MODE_BRAND, IDC_ICON_MODE_GEN, IDC_ICON_MODE_SIL, IDC_ICON_MODE_HIDE }); InvalidateRect(h, &self->icon_preview_box_, FALSE); break;
            case IDC_ICON_MODE_GEN:   self->draft_.icon_mode = 1; self->repaintButtons(h, { IDC_ICON_MODE_BRAND, IDC_ICON_MODE_GEN, IDC_ICON_MODE_SIL, IDC_ICON_MODE_HIDE }); InvalidateRect(h, &self->icon_preview_box_, FALSE); break;
            case IDC_ICON_MODE_SIL:   self->draft_.icon_mode = 2; self->repaintButtons(h, { IDC_ICON_MODE_BRAND, IDC_ICON_MODE_GEN, IDC_ICON_MODE_SIL, IDC_ICON_MODE_HIDE }); InvalidateRect(h, &self->icon_preview_box_, FALSE); break;
            case IDC_ICON_MODE_HIDE:  self->draft_.icon_mode = 3; self->repaintButtons(h, { IDC_ICON_MODE_BRAND, IDC_ICON_MODE_GEN, IDC_ICON_MODE_SIL, IDC_ICON_MODE_HIDE }); InvalidateRect(h, &self->icon_preview_box_, FALSE); break;
            case IDC_ICON_TINT_MONO:  self->draft_.icon_tint = 0; self->repaintButtons(h, { IDC_ICON_TINT_MONO, IDC_ICON_TINT_ACC }); InvalidateRect(h, &self->icon_preview_box_, FALSE); break;
            case IDC_ICON_TINT_ACC:   self->draft_.icon_tint = 1; self->repaintButtons(h, { IDC_ICON_TINT_MONO, IDC_ICON_TINT_ACC }); InvalidateRect(h, &self->icon_preview_box_, FALSE); break;
            case IDC_ICON_FIND_BTN:   self->populateIconList(h, getEditText(GetDlgItem(h, IDC_ICON_SEARCH))); break;
            case IDC_ICON_CACHED_BTN: SetWindowTextW(GetDlgItem(h, IDC_ICON_SEARCH), L""); self->populateIconList(h, L""); break;
            case IDC_ICON_CLEAR_BTN:
                LineIcons::AppIconCache::instance().clearAll();
                self->draft_.icon_presets.clear();
                if (self->ctx_ && self->ctx_->config) {
                    self->ctx_->config->icon_presets.clear();
                    self->ctx_->config->save();
                }
                self->populateIconList(h, L"");
                self->setStatus(h, L"Icon cache cleared. Icons will regenerate lazily on next use.");
                break;
            case IDC_ICON_RETRY_BTN:
                if (self->studio_selected_ >= 0 && self->studio_selected_ < static_cast<int>(self->studio_apps_.size())) {
                    int nextP = (self->studio_apps_[static_cast<size_t>(self->studio_selected_)].preset + 1) % 5;
                    self->applyStudioAppPreset(h, nextP);
                } else {
                    self->setStatus(h, L"Select an app in the list first to retry its line-art icon.");
                }
                break;
            case IDC_ICON_PRESET_0:      self->applyStudioAppPreset(h, 0); break;
            case IDC_ICON_PRESET_1:      self->applyStudioAppPreset(h, 1); break;
            case IDC_ICON_PRESET_2:      self->applyStudioAppPreset(h, 2); break;
            case IDC_ICON_PRESET_3:      self->applyStudioAppPreset(h, 3); break;
            case IDC_ICON_PRESET_4:      self->applyStudioAppPreset(h, 4); break;
            case IDC_ICON_IMPORT_BTN:    self->importCustomStudioImage(h); break;
            case IDC_ICON_RESET_IMG_BTN: self->resetCustomStudioImage(h); break;
            case IDC_TIER_FREE:
                self->draft_.ai_model_tier = 0;
                self->repaintButtons(h, { IDC_TIER_FREE, IDC_TIER_ALL, IDC_TIER_PAID });
                self->rebuildModelComboForTier(h, true);
                break;
            case IDC_TIER_ALL:
                self->draft_.ai_model_tier = 1;
                self->repaintButtons(h, { IDC_TIER_FREE, IDC_TIER_ALL, IDC_TIER_PAID });
                self->rebuildModelComboForTier(h, true);
                break;
            case IDC_TIER_PAID:
                self->draft_.ai_model_tier = 2;
                self->repaintButtons(h, { IDC_TIER_FREE, IDC_TIER_ALL, IDC_TIER_PAID });
                self->rebuildModelComboForTier(h, true);
                break;
            case IDC_MODEL_UP: {
                int sel = static_cast<int>(SendMessageW(GetDlgItem(h, IDC_AI_FALLBACKS), LB_GETCURSEL, 0, 0));
                if (sel > 0) self->reorderVisibleModel(h, sel, sel - 1);
                break;
            }
            case IDC_MODEL_DOWN: {
                int sel = static_cast<int>(SendMessageW(GetDlgItem(h, IDC_AI_FALLBACKS), LB_GETCURSEL, 0, 0));
                if (sel >= 0 && sel + 1 < static_cast<int>(self->visible_order_models_.size())) {
                    self->reorderVisibleModel(h, sel, sel + 1);
                }
                break;
            }
            case IDC_AI_POS_BOT:    self->draft_.ai_input_pos = 1; self->repaintButtons(h, { IDC_AI_POS_BOT, IDC_AI_POS_TOP }); break;
            case IDC_AI_POS_TOP:    self->draft_.ai_input_pos = 0; self->repaintButtons(h, { IDC_AI_POS_BOT, IDC_AI_POS_TOP }); break;
            case IDC_CHAT_PILL:     self->draft_.chat_style = 0; self->repaintButtons(h, { IDC_CHAT_PILL, IDC_CHAT_HAIRLINE, IDC_CHAT_INDENT }); break;
            case IDC_CHAT_HAIRLINE: self->draft_.chat_style = 1; self->repaintButtons(h, { IDC_CHAT_PILL, IDC_CHAT_HAIRLINE, IDC_CHAT_INDENT }); break;
            case IDC_CHAT_INDENT:   self->draft_.chat_style = 2; self->repaintButtons(h, { IDC_CHAT_PILL, IDC_CHAT_HAIRLINE, IDC_CHAT_INDENT }); break;
            case IDC_CODE_RECESSED: self->draft_.chat_code_style = 0; self->repaintButtons(h, { IDC_CODE_RECESSED, IDC_CODE_OUTLINE }); break;
            case IDC_CODE_OUTLINE:  self->draft_.chat_code_style = 1; self->repaintButtons(h, { IDC_CODE_RECESSED, IDC_CODE_OUTLINE }); break;
            case IDC_SCROLL_THIN:   self->draft_.chat_scrollbar_style = 0; self->repaintButtons(h, { IDC_SCROLL_THIN, IDC_SCROLL_AUTO, IDC_SCROLL_HIDE }); break;
            case IDC_SCROLL_AUTO:   self->draft_.chat_scrollbar_style = 1; self->repaintButtons(h, { IDC_SCROLL_THIN, IDC_SCROLL_AUTO, IDC_SCROLL_HIDE }); break;
            case IDC_SCROLL_HIDE:   self->draft_.chat_scrollbar_style = 2; self->repaintButtons(h, { IDC_SCROLL_THIN, IDC_SCROLL_AUTO, IDC_SCROLL_HIDE }); break;
            case IDC_SPACE_COMPACT: self->draft_.chat_line_spacing = 0; self->repaintButtons(h, { IDC_SPACE_COMPACT, IDC_SPACE_COMFY, IDC_SPACE_AIRY }); break;
            case IDC_SPACE_COMFY:   self->draft_.chat_line_spacing = 1; self->repaintButtons(h, { IDC_SPACE_COMPACT, IDC_SPACE_COMFY, IDC_SPACE_AIRY }); break;
            case IDC_SPACE_AIRY:    self->draft_.chat_line_spacing = 2; self->repaintButtons(h, { IDC_SPACE_COMPACT, IDC_SPACE_COMFY, IDC_SPACE_AIRY }); break;
            case IDC_CLEAR_KEY:
                if (self->ctx_ && self->ctx_->config) {
                    self->ctx_->config->gemini_api_key.clear();
                    self->ctx_->config->save();
                }
                self->draft_.gemini_api_key.clear();
                self->all_fetched_models_.clear();
                self->models_loaded_once_ = false;
                self->rebuildModelComboForTier(h, false);
                SetWindowTextW(GetDlgItem(h, IDC_API_KEY), L"");
                SetWindowTextW(GetDlgItem(h, IDC_API_STATUS), L"Status: No API key saved yet");
                SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), L"Enter your API key and click 'Refresh Models' to load available models.");
                self->setStatus(h, L"Saved API key cleared.");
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
                openInNotepadQuoted(histPath);
                break;
            }
            case IDC_CLEAR_HISTORY: {
                std::ofstream clearF(std::filesystem::path(getHistoryPath()), std::ios::trunc);
                std::error_code ec;
                std::filesystem::remove(std::filesystem::path(getSessionsPath()), ec);
                std::filesystem::remove_all(std::filesystem::path(getAiImagesDirPath()), ec);
                QpMarkdown::ImageCache::instance().clear();
                if (self->ctx_ && self->ctx_->reload_config) self->ctx_->reload_config();
                self->setStatus(h, L"AI chat history, recent chats & uploaded images cleared.");
                break;
            }
            case IDC_CB_CLEAR: {
                std::error_code ec;
                std::filesystem::remove(std::filesystem::path(AppConfig::getExeDir()) / L"clipboard.dat", ec);
                std::filesystem::remove(std::filesystem::path(getClipboardPath()), ec);
                QpMarkdown::ImageCache::instance().clear();
                if (self->ctx_ && self->ctx_->reload_config) self->ctx_->reload_config();
                self->setStatus(h, L"Unpinned clipboard history cleared (pinned clips preserved).");
                break;
            }
            case IDC_ADD_FOLDER:
                self->browseAndAddFolder(h);
                break;

            case IDC_CAT_UP: {
                int sel = static_cast<int>(SendMessageW(GetDlgItem(h, IDC_CAT_ORDER), LB_GETCURSEL, 0, 0));
                if (sel > 0) self->reorderCategory(h, sel, sel - 1);
                break;
            }
            case IDC_CAT_DOWN: {
                int sel = static_cast<int>(SendMessageW(GetDlgItem(h, IDC_CAT_ORDER), LB_GETCURSEL, 0, 0));
                if (sel >= 0 && sel + 1 < static_cast<int>(self->draft_.category_order.size())) {
                    self->reorderCategory(h, sel, sel + 1);
                }
                break;
            }
            case IDC_CAT_RESET:
                self->draft_.category_order = AppConfig::defaultCategoryOrder();
                self->draft_.limit_apps = 4;
                self->draft_.limit_settings = 2;
                self->draft_.limit_files = 2;
                self->draft_.limit_commands = 2;
                self->draft_.limit_other = 2;
                self->syncCategoryLimitEditsFromDraft(h);
                self->syncCategoryOrderListBox(h, 0);
                self->setStatus(h, L"Category precedence & caps reset. Click Save & Apply to keep.");
                break;
            
            case IDC_UNHIDE:
                if (self->ctx_ && self->ctx_->config) {
                    self->ctx_->config->hidden_ids.clear();
                    self->ctx_->config->save();
                }
                self->draft_.hidden_ids.clear();
                self->setStatus(h, L"All hidden items restored.");
                break;
            case IDC_SAVE:
                self->saveFromControls(h);
                break;
            case IDC_OPEN_INI:
                if (self->ctx_ && self->ctx_->config) openInNotepadQuoted(self->ctx_->config->ini_path);
                break;
            case IDC_RESET:
                if (self->ctx_ && self->ctx_->config) {
                    self->ctx_->config->setDefaults();
                    self->ctx_->config->save();
                    if (self->ctx_->reload_config) self->ctx_->reload_config();
                    if (self->ctx_->main_hwnd && IsWindow(self->ctx_->main_hwnd)) {
                        PostMessageW(self->ctx_->main_hwnd, WM_APP + 2, 0, 0);
                    }
                }
                DestroyWindow(h);
                self->openWindow();
                break;
            }
            return 0;
        }
        case WM_DESTROY:
            if (self->models_state_) self->models_state_->alive.store(false, std::memory_order_release);
            KillTimer(h, TIMER_PREVIEW_HIDE);
            self->destroyPreviewWindow();
            self->destroyDlgBuffer();
            self->cleanupThemeResources();
            self->tooltip_hwnd_ = nullptr;
            self->dlg_ = nullptr;
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
};
