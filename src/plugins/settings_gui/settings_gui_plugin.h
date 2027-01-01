#pragma once
#include <windows.h>
#include <commctrl.h>
#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif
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
#include <condition_variable>
#include <chrono>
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
#include "../../core/texify_ocr.h"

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

    HDC dlg_buf_dc_ = nullptr;
    HBITMAP dlg_buf_bmp_ = nullptr;
    HBITMAP dlg_buf_old_ = nullptr;
    int dlg_buf_w_ = 0;
    int dlg_buf_h_ = 0;

    HDC prev_buf_dc_ = nullptr;
    HBITMAP prev_buf_bmp_ = nullptr;
    HBITMAP prev_buf_old_ = nullptr;
    void* prev_buf_bits_ = nullptr;
    int prev_buf_w_ = 0;
    int prev_buf_h_ = 0;

    // 5 clean tabs: 0=General, 1=Appearance, 2=NVIDIA AI, 3=Quick-Dock, 4=Search & Rules
    int active_tab_ = 0;
    bool syncing_ai_ui_ = false;
    bool manage_models_view_ = false;
    std::vector<std::wstring> manage_model_items_;
    std::vector<std::wstring> fallback_bang_triggers_;
    std::vector<std::wstring> thinking_level_values_;
    std::wstring status_msg_;
    AppConfig draft_;

    // Lightweight worker-lifecycle tracking (prevents background callbacks touching destroyed plugin/UI on shutdown)
    std::shared_ptr<std::atomic<bool>> plugin_alive_ = std::make_shared<std::atomic<bool>>(true);
    std::mutex worker_mtx_;
    std::condition_variable worker_cv_;
    int active_workers_ = 0;

    struct WorkerSlot {
        SettingsGuiPlugin* owner = nullptr;
        std::shared_ptr<std::atomic<bool>> alive;
        bool active = false;
        WorkerSlot(SettingsGuiPlugin* o, std::shared_ptr<std::atomic<bool>> tok) : owner(o), alive(std::move(tok)) {
            if (owner && alive && alive->load(std::memory_order_acquire)) {
                std::lock_guard<std::mutex> lk(owner->worker_mtx_);
                if (alive->load(std::memory_order_acquire)) {
                    ++owner->active_workers_;
                    active = true;
                }
            }
        }
        WorkerSlot(const WorkerSlot&) = delete;
        WorkerSlot& operator=(const WorkerSlot&) = delete;
        ~WorkerSlot() {
            if (active && owner) {
                std::lock_guard<std::mutex> lk(owner->worker_mtx_);
                if (owner->active_workers_ > 0) --owner->active_workers_;
                if (owner->active_workers_ == 0) owner->worker_cv_.notify_all();
            }
        }
        bool isAlive() const { return active && alive && alive->load(std::memory_order_acquire); }
    };

    // Live NVIDIA NIM /v1/models fetch state
    std::shared_ptr<std::atomic<bool>> dlg_alive_;
    std::mutex models_mtx_;
    std::wstring fetched_model_status_;
    bool models_loaded_once_ = false;
    bool models_loading_ = false;

    // On-demand Texify OCR model download state
    std::mutex texify_mtx_;
    std::wstring texify_status_msg_;
    std::atomic<bool> texify_downloading_{ false };
    std::shared_ptr<std::atomic<bool>> texify_cancel_;

    static constexpr int WIN_W = 920;
    static constexpr int WIN_H = 680;
    static constexpr int SIDEBAR_W = 186;
    static constexpr int FOOTER_H = 56;
    static constexpr int NUM_TABS = 5;
    static constexpr UINT_PTR TIMER_PREVIEW_HIDE = 10;
    static constexpr UINT WM_MODELS_LOADED = WM_APP + 20;
    static constexpr UINT WM_TEXIFY_STATUS = WM_APP + 21;
    bool is_dragging_slider_ = false;

    enum {
        // Tab 0: General
        IDC_HOTKEY = 401,
        IDC_MAXRES,
        IDC_WIN_KEY,
        IDC_STARTUP,
        IDC_UNHIDE,
        IDC_OPEN_DATA_DIR,
        IDC_ANIM,
        IDC_SLD_ANIMSPEED,
        IDC_VAL_ANIMSPEED,
        IDC_ANIM_FADE,
        IDC_ANIM_HEIGHT,
        IDC_ANIM_SEL,
        IDC_ANIM_SCROLL,

        // Tab 1: Appearance
        IDC_THEME_BASE = 430, // 430..437
        IDC_BGCOLOR = 445,
        IDC_ACCENT,
        IDC_CUSTOM_TXT_CHK,
        IDC_TXTCOLOR,
        IDC_SHOW_PREVIEW,
        IDC_SLD_WIDTH,
        IDC_VAL_WIDTH,
        IDC_SLD_OPACITY,
        IDC_VAL_OPACITY,
        IDC_SLD_RADIUS,
        IDC_VAL_RADIUS,
        IDC_SLD_XPOS,
        IDC_VAL_XPOS,
        IDC_SLD_YPOS,
        IDC_VAL_YPOS,
        IDC_SLD_FONTSIZE,
        IDC_VAL_FONTSIZE,
        IDC_SLD_ROW_H,
        IDC_VAL_ROW_H,
        IDC_FONT_FAMILY,
        IDC_SEARCH_POS,
        IDC_SEL_STYLE,
        IDC_CARET_STYLE,
        IDC_BORDER_STYLE,
        IDC_PAD_MODE,
        IDC_BLUR,
        IDC_CAT_GROUP,
        IDC_SHOW_SUBTITLES,
        IDC_SHOW_TYPELABELS,
        IDC_SHOW_QUICKNUMS,
        IDC_SHOW_GEAR,
        IDC_ICON_ORIGINAL,
        IDC_ICON_BRAND,
        IDC_ICON_GENERIC,
        IDC_ICON_HIDDEN,
        IDC_ICON_FOLLOW_THEME,
        IDC_SLD_ICONSZ,
        IDC_VAL_ICONSZ,
        IDC_ICON_CLEAR_BTN,

        // Tab 2: NVIDIA AI
        IDC_AI_KEY_LABEL = 520,
        IDC_API_KEY,
        IDC_CLEAR_KEY,
        IDC_REFRESH_MODELS,
        IDC_MANAGE_MODELS,
        IDC_AI_MODEL_LABEL,
        IDC_AI_MODEL,
        IDC_AI_THINK_LABEL,
        IDC_AI_THINKING,
        IDC_AI_FAILOVER,
        IDC_SHOW_THINK,
        IDC_MODEL_STATUS,
        IDC_SLD_AI_TEXT_TO,
        IDC_VAL_AI_TEXT_TO,
        IDC_SLD_AI_IMG_TO,
        IDC_VAL_AI_IMG_TO,
        IDC_AI_FALLBACK_BANG,
        IDC_AI_MAX_FAILOVER,
        IDC_AI_OCR_MODE,
        IDC_AI_TEXIFY_BTN,
        IDC_TEXIFY_STATUS,
        IDC_MGR_SUBTITLE,
        IDC_MGR_CUSTOM_EDIT,
        IDC_MGR_CUSTOM_ADD,
        IDC_MGR_LIST,
        IDC_MGR_ENABLE_ALL,
        IDC_MGR_ONLY_PRIMARY,
        IDC_MGR_BACK,
        IDC_AI_INPUT_POS,
        IDC_CHAT_STYLE,
        IDC_CHAT_SPACING,
        IDC_CHAT_SCROLLBAR,
        IDC_SLD_CHATH,
        IDC_VAL_CHATH,
        IDC_CHAT_SHOW_MODEL,
        IDC_AI_SAVE_HISTORY,
        IDC_AI_MAX_HISTORY,
        IDC_OPEN_HISTORY,
        IDC_CLEAR_HISTORY,

        // Tab 3: Quick-Dock
        IDC_DOCK_ENABLE = 580,
        IDC_DOCK_STYLE,
        IDC_DOCK_POS,
        IDC_DOCK_PRESET,
        IDC_DOCK_ADD_BTN,
        IDC_DOCK_RESET,
        IDC_DOCK_EDIT,

        // Tab 4: Search & Rules
        IDC_FOLDERS = 620,
        IDC_ADD_FOLDER,
        IDC_BANGS,
        IDC_CMDS,
        IDC_SLASH_PRESETS,

        // Footer
        IDC_SAVE = 720,
        IDC_OPEN_INI,
        IDC_RESET
    };

    struct TabControl {
        int tab;
        HWND hwnd;
        bool in_card = true;
    };
    std::vector<TabControl> tab_controls_;
    RECT nav_rects_[NUM_TABS]{};

public:
    ~SettingsGuiPlugin() override { shutdown(); }

    void shutdown() override {
        if (plugin_alive_) plugin_alive_->store(false, std::memory_order_release);
        if (dlg_alive_) dlg_alive_->store(false, std::memory_order_release);
        if (texify_cancel_) texify_cancel_->store(true, std::memory_order_relaxed);
        if (dlg_ && IsWindow(dlg_)) {
            DestroyWindow(dlg_);
            dlg_ = nullptr;
        }
        std::unique_lock<std::mutex> wlk(worker_mtx_);
        worker_cv_.wait_for(wlk, std::chrono::milliseconds(2000), [this]() {
            return active_workers_ == 0;
        });
    }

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
        std::wstring s(len, L'\0');
        GetWindowTextW(h, s.data(), len + 1);
        return s;
    }

    static std::wstring getHistoryPath() {
        return (std::filesystem::path(AppConfig::getDataDir()) / L"ai_history.txt").wstring();
    }

    static std::wstring getSessionsPath() {
        return (std::filesystem::path(AppConfig::getDataDir()) / L"ai_sessions.dat").wstring();
    }

    static std::wstring getAiImagesDirPath() {
        return (std::filesystem::path(AppConfig::getDataDir()) / L"ai_images").wstring();
    }

    static COLORREF shadeColor(COLORREF c, int delta) {
        int r = std::clamp((int)GetRValue(c) + delta, 0, 255);
        int g = std::clamp((int)GetGValue(c) + delta, 0, 255);
        int b = std::clamp((int)GetBValue(c) + delta, 0, 255);
        return RGB(r, g, b);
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

    // ==================== NVIDIA NIM LIVE /v1/models FETCH & JSON PARSING ====================
    static std::string toLowerAscii(std::string s) {
        for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return s;
    }

    static void skipJsonWs(const std::string& json, size_t& pos) {
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) pos++;
    }

    static std::string readJsonStr(const std::string& json, size_t& pos) {
        std::string out;
        while (pos < json.size()) {
            char c = json[pos++];
            if (c == '"') break;
            if (c == '\\' && pos < json.size()) {
                char e = json[pos++];
                if (e == 'n') out.push_back('\n');
                else if (e == 'r') {}
                else if (e == 't') out.push_back('\t');
                else out.push_back(e);
            } else out.push_back(c);
        }
        return out;
    }

    static void skipJsonValue(const std::string& json, size_t& pos) {
        skipJsonWs(json, pos);
        if (pos >= json.size()) return;
        char c = json[pos];
        if (c == '"') {
            pos++;
            while (pos < json.size()) {
                char ch = json[pos++];
                if (ch == '\\' && pos < json.size()) pos++;
                else if (ch == '"') break;
            }
        } else if (c == '{' || c == '[') {
            char open = c, close = (c == '{') ? '}' : ']';
            int depth = 0;
            bool inStr = false;
            while (pos < json.size()) {
                char ch = json[pos++];
                if (inStr) {
                    if (ch == '\\' && pos < json.size()) pos++;
                    else if (ch == '"') inStr = false;
                } else {
                    if (ch == '"') inStr = true;
                    else if (ch == open) depth++;
                    else if (ch == close) { depth--; if (depth == 0) break; }
                }
            }
        } else {
            while (pos < json.size() && json[pos] != ',' && json[pos] != '}' && json[pos] != ']') pos++;
        }
    }

    static std::string extractTopLevelStr(const std::string& obj, const std::string& targetKey) {
        size_t pos = 0;
        skipJsonWs(obj, pos);
        if (pos >= obj.size() || obj[pos] != '{') return "";
        pos++;
        while (pos < obj.size()) {
            skipJsonWs(obj, pos);
            if (pos >= obj.size() || obj[pos] == '}') return "";
            if (obj[pos] == ',') { pos++; continue; }
            if (obj[pos] != '"') { pos++; continue; }
            pos++;
            std::string key = readJsonStr(obj, pos);
            skipJsonWs(obj, pos);
            if (pos >= obj.size() || obj[pos] != ':') return "";
            pos++;
            skipJsonWs(obj, pos);
            if (key == targetKey) {
                if (pos >= obj.size() || obj[pos] != '"') return "";
                pos++;
                return readJsonStr(obj, pos);
            }
            skipJsonValue(obj, pos);
        }
        return "";
    }

    static std::vector<std::wstring> parseProviderModelsJson(int provider, const std::string& json) {
        std::vector<std::wstring> out;
        size_t dataPos = json.find("\"data\"");
        size_t arrStart = (dataPos != std::string::npos) ? json.find('[', dataPos) : json.find('[');
        if (arrStart == std::string::npos) return out;
        size_t pos = arrStart + 1;
        while (pos < json.size() && out.size() < 200) {
            while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\n' || json[pos] == '\r' || json[pos] == '\t' || json[pos] == ',')) pos++;
            if (pos >= json.size() || json[pos] == ']') break;
            if (json[pos] != '{') { pos++; continue; }
            size_t objStart = pos;
            skipJsonValue(json, pos);
            std::string obj = json.substr(objStart, pos - objStart);

            if (obj.find("\"active\":false") != std::string::npos || obj.find("\"active\": false") != std::string::npos) {
                continue;
            }
            std::string id = AiModels::normalizeModelId(provider, extractTopLevelStr(obj, "id"));
            if (id.empty()) continue;
            if (AiModels::isExcludedNonChatModel(provider, toLowerAscii(id))) continue;

            std::wstring w = AppConfig::fromUtf8(id);
            bool dup = false;
            for (const auto& ex : out) if (AiModels::lowerCopy(ex) == AiModels::lowerCopy(w)) { dup = true; break; }
            if (!dup) out.push_back(std::move(w));
        }
        return out;
    }

    void syncThinkingComboForModel(HWND h, const std::wstring& model) {
        HWND cb = GetDlgItem(h, IDC_AI_THINKING);
        if (!cb) return;
        SendMessageW(cb, CB_RESETCONTENT, 0, 0);
        thinking_level_values_.clear();

        auto valid = AiModels::validThinkingLevels(AI_PROVIDER_NVIDIA, model);
        if (valid.empty()) {
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"Not Supported");
            SendMessageW(cb, CB_SETCURSEL, 0, 0);
            EnableWindow(cb, FALSE);
            return;
        }

        EnableWindow(cb, TRUE);
        std::wstring clamped = AiModels::clampThinkingLevel(AI_PROVIDER_NVIDIA, model, draft_.ai_thinking_level);
        int selIdx = 0;
        for (int i = 0; i < (int)valid.size(); ++i) {
            std::wstring lbl = AiModels::friendlyThinkingLabel(valid[i]);
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)lbl.c_str());
            thinking_level_values_.push_back(valid[i]);
            if (valid[i] == clamped) selIdx = i;
        }
        SendMessageW(cb, CB_SETCURSEL, (WPARAM)selIdx, 0);
    }

    void refreshManageModelsList(HWND h, bool rebuildItems = true) {
        if (!h) return;
        int p = AI_PROVIDER_NVIDIA;
        const auto& pi = AiModels::providerInfo(p);
        AiModels::ensureActiveSelectionValid(draft_);

        HWND lb = GetDlgItem(h, IDC_MGR_LIST);
        if (rebuildItems) {
            manage_model_items_ = AiModels::getAllCatalogModels(p, draft_);
            if (lb) {
                SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
                SendMessageW(lb, LB_RESETCONTENT, 0, 0);
                for (const auto& m : manage_model_items_) {
                    SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)m.c_str());
                }
                SendMessageW(lb, LB_SETCURSEL, (WPARAM)-1, 0);
                SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
                InvalidateRect(lb, nullptr, FALSE);
            }
        } else if (lb) {
            int topIdx = (int)SendMessageW(lb, LB_GETTOPINDEX, 0, 0);
            SendMessageW(lb, LB_SETCURSEL, (WPARAM)-1, 0);
            if (topIdx >= 0) SendMessageW(lb, LB_SETTOPINDEX, (WPARAM)topIdx, 0);
            InvalidateRect(lb, nullptr, FALSE);
        }

        int enabledCnt = 0;
        for (const auto& m : manage_model_items_) {
            if (!draft_.isModelDisabled(p, m)) enabledCnt++;
        }

        bool allEnabled = (!manage_model_items_.empty() && enabledCnt == (int)manage_model_items_.size());
        SetWindowTextW(GetDlgItem(h, IDC_MGR_ENABLE_ALL), allEnabled ? L"Disable All" : L"Enable All");

        std::wstring sub = std::wstring(pi.display_name) + L" \u2014 click any model to enable/disable (" +
            std::to_wstring(enabledCnt) + L" of " + std::to_wstring(manage_model_items_.size()) + L" enabled).";
        SetWindowTextW(GetDlgItem(h, IDC_MGR_SUBTITLE), sub.c_str());

        std::wstring mgrBtn = L"Models (" + std::to_wstring(enabledCnt) + L"/" +
            std::to_wstring(manage_model_items_.size()) + L")";
        SetWindowTextW(GetDlgItem(h, IDC_MANAGE_MODELS), mgrBtn.c_str());
        repaintButtons(h, { IDC_MANAGE_MODELS, IDC_MGR_ENABLE_ALL });
    }

    void updateAiSubViewVisibility(HWND h) {
        if (!h || active_tab_ != 2) return;
        static const int kMgrIds[] = {
            IDC_MGR_SUBTITLE, IDC_MGR_CUSTOM_EDIT, IDC_MGR_CUSTOM_ADD,
            IDC_MGR_LIST, IDC_MGR_ENABLE_ALL, IDC_MGR_ONLY_PRIMARY, IDC_MGR_BACK
        };
        auto isMgr = [&](int id) {
            for (int m : kMgrIds) if (m == id) return true;
            return false;
        };
        for (const auto& tc : tab_controls_) {
            if (tc.tab != 2) continue;
            int cid = GetDlgCtrlID(tc.hwnd);
            bool show = manage_models_view_ ? isMgr(cid) : !isMgr(cid);
            ShowWindow(tc.hwnd, show ? SW_SHOW : SW_HIDE);
        }
        RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }

    void populateFallbackBangCombo(HWND h) {
        HWND cb = GetDlgItem(h, IDC_AI_FALLBACK_BANG);
        if (!cb) return;

        // Parse live bangs from Tab 4 edit box if present, else fall back to draft_.bangs
        std::vector<BangDef> liveBangs;
        HWND bEdit = GetDlgItem(h, IDC_BANGS);
        if (bEdit) {
            std::wstringstream bs(getEditText(bEdit));
            std::wstring line;
            while (std::getline(bs, line)) {
                line = AppConfig::trim(line);
                size_t eq = line.find(L'=');
                size_t pipe = line.find(L'|');
                if (eq != std::wstring::npos && pipe != std::wstring::npos && pipe > eq) {
                    liveBangs.push_back({
                        AppConfig::trim(line.substr(0, eq)),
                        AppConfig::trim(line.substr(eq + 1, pipe - eq - 1)),
                        AppConfig::trim(line.substr(pipe + 1)),
                        RGB(59, 130, 246)
                    });
                }
            }
        }
        if (liveBangs.empty()) liveBangs = draft_.bangs;

        // Ensure default "ai" (Google AI Mode udm=50) option is always selectable even on older config.ini
        bool hasAiBang = false;
        for (const auto& b : liveBangs) {
            if (AiModels::lowerCopy(AppConfig::trim(b.trigger)) == L"ai") { hasAiBang = true; break; }
        }
        if (!hasAiBang) {
            liveBangs.insert(liveBangs.begin(), { L"ai", L"Google AI", L"https://www.google.com/search?q={q}&udm=50", RGB(66, 133, 244) });
        }

        SendMessageW(cb, CB_RESETCONTENT, 0, 0);
        fallback_bang_triggers_.clear();
        SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"Off (Show Error)");
        fallback_bang_triggers_.push_back(L"");

        std::wstring curLow = AiModels::lowerCopy(AppConfig::trim(draft_.ai_fallback_bang));
        int selIdx = 0;
        for (const auto& b : liveBangs) {
            std::wstring trig = AppConfig::trim(b.trigger);
            if (trig.empty()) continue;
            std::wstring disp = trig + L" \u2014 " + b.label;
            int idx = (int)SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)disp.c_str());
            fallback_bang_triggers_.push_back(trig);
            if (!curLow.empty() && AiModels::lowerCopy(trig) == curLow) selIdx = idx;
        }
        SendMessageW(cb, CB_SETCURSEL, (WPARAM)selIdx, 0);
    }

    void updateTexifyControls(HWND h) {
        if (!h) return;
        HWND btn = GetDlgItem(h, IDC_AI_TEXIFY_BTN);
        HWND st  = GetDlgItem(h, IDC_TEXIFY_STATUS);
        bool downloading = texify_downloading_.load(std::memory_order_relaxed);
        bool installed   = TexifyOcr::isModelInstalled();
        bool helperOk    = TexifyOcr::isHelperAvailable();

        std::wstring statusTxt;
        if (downloading) {
            std::lock_guard<std::mutex> lock(texify_mtx_);
            statusTxt = texify_status_msg_.empty() ? L"Downloading Texify..." : texify_status_msg_;
            if (btn) SetWindowTextW(btn, L"Cancel Download");
        } else if (installed) {
            uint64_t mb = TexifyOcr::getInstalledModelBytes() / (1024u * 1024u);
            if (btn) SetWindowTextW(btn, L"Delete Texify");
            statusTxt = helperOk
                ? (L"Ready (" + std::to_wstring(mb) + L" MB, 0 MB idle)")
                : (L"Model ready (" + std::to_wstring(mb) + L" MB) - qp_texify_ocr.exe missing");
        } else {
            if (btn) SetWindowTextW(btn, L"Download Texify");
            std::lock_guard<std::mutex> lock(texify_mtx_);
            statusTxt = !texify_status_msg_.empty()
                ? texify_status_msg_
                : (helperOk ? L"Not downloaded (~316 MB, 0 MB idle)" : L"Not downloaded (requires qp_texify_ocr.exe)");
        }
        if (st) SetWindowTextW(st, statusTxt.c_str());
        repaintButtons(h, { IDC_AI_TEXIFY_BTN });
    }

    void handleTexifyButton(HWND h) {
        if (!h) return;
        if (texify_downloading_.load(std::memory_order_relaxed)) {
            if (texify_cancel_) texify_cancel_->store(true, std::memory_order_relaxed);
            {
                std::lock_guard<std::mutex> lock(texify_mtx_);
                texify_status_msg_ = L"Cancelling...";
            }
            updateTexifyControls(h);
            return;
        }
        if (TexifyOcr::isModelInstalled()) {
            TexifyOcr::deleteModelFiles();
            {
                std::lock_guard<std::mutex> lock(texify_mtx_);
                texify_status_msg_ = L"Texify model deleted (0 MB on disk)";
            }
            updateTexifyControls(h);
            setStatus(h, L"Deleted local Texify OCR model files.");
            return;
        }

        texify_downloading_.store(true, std::memory_order_relaxed);
        texify_cancel_ = std::make_shared<std::atomic<bool>>(false);
        {
            std::lock_guard<std::mutex> lock(texify_mtx_);
            texify_status_msg_ = L"Starting Texify download...";
        }
        updateTexifyControls(h);

        auto slot = std::make_shared<WorkerSlot>(this, plugin_alive_);
        if (!slot->isAlive()) {
            texify_downloading_.store(false, std::memory_order_relaxed);
            return;
        }
        auto alive  = dlg_alive_;
        auto cancel = texify_cancel_;
        std::thread([this, slot, h, alive, cancel]() {
            std::wstring err;
            bool ok = TexifyOcr::downloadModelFiles(
                [this, slot, h, alive](const std::wstring& msg) {
                    if (!slot->isAlive()) return;
                    {
                        std::lock_guard<std::mutex> lock(texify_mtx_);
                        texify_status_msg_ = msg;
                    }
                    if (alive && alive->load() && IsWindow(h)) PostMessageW(h, WM_TEXIFY_STATUS, 0, 0);
                },
                cancel.get(),
                err
            );
            if (!slot->isAlive()) return;
            {
                std::lock_guard<std::mutex> lock(texify_mtx_);
                texify_status_msg_ = ok ? L"" : (err.empty() ? L"Download failed" : err);
            }
            texify_downloading_.store(false, std::memory_order_relaxed);
            if (alive && alive->load() && IsWindow(h)) PostMessageW(h, WM_TEXIFY_STATUS, ok ? 1 : 2, 0);
        }).detach();
    }

    void syncAiControls(HWND h) {
        if (!h) return;
        syncing_ai_ui_ = true;

        int p = AI_PROVIDER_NVIDIA;
        const auto& pi = AiModels::providerInfo(p);
        bool hasSaved = draft_.hasProviderKey(p);

        std::wstring keyLbl = std::wstring(pi.display_name) + L" API Key  " +
            (hasSaved
                ? L"(Saved \u2014 leave blank to keep current key)"
                : (L"(Not saved yet \u2014 get a key at " + std::wstring(pi.key_site) + L"; DPAPI encrypted)"));
        SetWindowTextW(GetDlgItem(h, IDC_AI_KEY_LABEL), keyLbl.c_str());

        HWND edKey = GetDlgItem(h, IDC_API_KEY);
        if (edKey) {
            SendMessageW(edKey, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(pi.key_prefix_hint));
        }

        std::wstring modelLbl = std::wstring(pi.display_name) + L" Active Model:";
        SetWindowTextW(GetDlgItem(h, IDC_AI_MODEL_LABEL), modelLbl.c_str());

        HWND mCombo = GetDlgItem(h, IDC_AI_MODEL);
        if (mCombo) {
            SendMessageW(mCombo, CB_RESETCONTENT, 0, 0);
            auto list = AiModels::getEnabledModels(p, draft_);
            if (list.empty()) {
                SendMessageW(mCombo, CB_ADDSTRING, 0, (LPARAM)L"(All models disabled - open Models to enable)");
                SendMessageW(mCombo, CB_SETCURSEL, 0, 0);
            } else {
                int matchIdx = 0;
                for (int i = 0; i < (int)list.size(); ++i) {
                    SendMessageW(mCombo, CB_ADDSTRING, 0, (LPARAM)list[i].c_str());
                    if (AiModels::lowerCopy(list[i]) == AiModels::lowerCopy(draft_.providerModel(p))) matchIdx = i;
                }
                SendMessageW(mCombo, CB_SETCURSEL, (WPARAM)matchIdx, 0);
            }
        }
        syncThinkingComboForModel(h, draft_.providerModel(p));
        SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), hasSaved ? L"Key saved" : L"");
        if (HWND hOcr = GetDlgItem(h, IDC_AI_OCR_MODE)) SendMessageW(hOcr, CB_SETCURSEL, (WPARAM)std::clamp(draft_.ai_ocr_mode, 0, 2), 0);
        if (HWND hSh = GetDlgItem(h, IDC_AI_SAVE_HISTORY)) SendMessageW(hSh, BM_SETCHECK, draft_.ai_save_history ? BST_CHECKED : BST_UNCHECKED, 0);
        if (HWND hMh = GetDlgItem(h, IDC_AI_MAX_HISTORY)) EnableWindow(hMh, draft_.ai_save_history ? TRUE : FALSE);
        populateFallbackBangCombo(h);
        updateTexifyControls(h);
        refreshManageModelsList(h, true);
        if (active_tab_ == 2) updateAiSubViewVisibility(h);
        syncing_ai_ui_ = false;
    }

    void refreshProviderModels(HWND h, int p) {
        if (!h || models_loading_) return;
        p = AppConfig::clampProvider(p);
        const auto& pi = AiModels::providerInfo(p);

        std::wstring rawTyped = getEditText(GetDlgItem(h, IDC_API_KEY));
        std::wstring typedKey = HttpUtils::sanitizeApiKey(rawTyped);
        if (!AppConfig::trim(rawTyped).empty() && typedKey.empty()) {
            SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), (std::wstring(pi.display_name) + L": API key contains invalid characters.").c_str());
            return;
        }
        std::wstring key = !typedKey.empty() ? typedKey : HttpUtils::sanitizeApiKey(draft_.providerApiKey(p));
        if (key.empty()) {
            SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), (L"Paste your " + std::wstring(pi.display_name) + L" API key first.").c_str());
            return;
        }

        auto slot = std::make_shared<WorkerSlot>(this, plugin_alive_);
        if (!slot->isAlive()) return;

        models_loading_ = true;
        SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), (L"Testing " + std::wstring(pi.display_name) + L" key & fetching models...").c_str());
        auto alive = dlg_alive_;

        std::thread([this, slot, h, p, key, alive]() {
            const auto& info = AiModels::providerInfo(p);
            std::string resp;
            DWORD sc = 0;
            std::wstring err;
            std::vector<std::string> headers = { "Authorization: Bearer " + AppConfig::toUtf8(key) };
            bool ok = HttpUtils::httpsRequest(L"GET", info.host, info.models_path, headers, "", 16, resp, sc, err);
            if (!slot->isAlive()) return;

            std::wstring status;
            if (!ok) {
                auto einfo = ApiErrors::formatNetworkFailure(info.display_name, L"", err);
                status = einfo.message;
            } else if (sc != 200) {
                auto einfo = ApiErrors::formatHttpFailure(info.display_name, L"", sc, resp);
                status = einfo.message;
            } else {
                auto parsed = parseProviderModelsJson(p, resp);
                if (!parsed.empty()) {
                    AiModels::Registry::instance().setModels(p, parsed);
                    status = L"Connected! " + std::to_wstring(parsed.size()) + L" live " + std::wstring(info.display_name) + L" models";
                } else {
                    status = std::wstring(info.display_name) + L": Model discovery failed (empty or unexpected JSON response).";
                }
            }
            {
                std::lock_guard<std::mutex> lock(models_mtx_);
                fetched_model_status_ = std::move(status);
            }
            if (alive && alive->load() && IsWindow(h)) PostMessageW(h, WM_MODELS_LOADED, 0, 0);
        }).detach();
    }

    void applyLoadedModelsToCombo(HWND h) {
        models_loading_ = false;
        models_loaded_once_ = true;
        std::wstring status;
        {
            std::lock_guard<std::mutex> lock(models_mtx_);
            status = fetched_model_status_;
        }
        AiModels::Registry::instance().syncToConfig(draft_);
        if (ctx_ && ctx_->config && ctx_->config->hasAnyAiKey()) {
            AiModels::Registry::instance().syncToConfig(*ctx_->config);
            AiModels::ensureActiveSelectionValid(*ctx_->config);
            ctx_->config->save();
        }
        syncAiControls(h);
        SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), status.c_str());
    }

    // ==================== BUFFER & THEME RESOURCES ====================
    void destroyDlgBuffer() {
        if (dlg_buf_dc_) {
            if (dlg_buf_old_) SelectObject(dlg_buf_dc_, dlg_buf_old_);
            if (dlg_buf_bmp_) DeleteObject(dlg_buf_bmp_);
            DeleteDC(dlg_buf_dc_);
        }
        dlg_buf_dc_ = nullptr; dlg_buf_bmp_ = nullptr; dlg_buf_old_ = nullptr;
        dlg_buf_w_ = dlg_buf_h_ = 0;
    }

    HDC ensureDlgBuffer(HDC refDC, int w, int h) {
        if (dlg_buf_dc_ && dlg_buf_bmp_ && dlg_buf_w_ == w && dlg_buf_h_ == h) return dlg_buf_dc_;
        destroyDlgBuffer();
        dlg_buf_dc_ = CreateCompatibleDC(refDC);
        dlg_buf_bmp_ = CreateCompatibleBitmap(refDC, w, h);
        dlg_buf_old_ = (HBITMAP)SelectObject(dlg_buf_dc_, dlg_buf_bmp_);
        dlg_buf_w_ = w; dlg_buf_h_ = h;
        return dlg_buf_dc_;
    }

    void destroyPrevBuffer() {
        if (prev_buf_dc_) {
            if (prev_buf_old_) SelectObject(prev_buf_dc_, prev_buf_old_);
            if (prev_buf_bmp_) DeleteObject(prev_buf_bmp_);
            DeleteDC(prev_buf_dc_);
        }
        prev_buf_dc_ = nullptr; prev_buf_bmp_ = nullptr; prev_buf_old_ = nullptr;
        prev_buf_bits_ = nullptr; prev_buf_w_ = prev_buf_h_ = 0;
    }

    bool ensurePrevBuffer(int w, int h) {
        if (prev_buf_dc_ && prev_buf_bmp_ && prev_buf_bits_ && prev_buf_w_ == w && prev_buf_h_ == h) return true;
        destroyPrevBuffer();
        HDC screenDC = GetDC(nullptr);
        prev_buf_dc_ = CreateCompatibleDC(screenDC);
        ReleaseDC(nullptr, screenDC);

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        prev_buf_bmp_ = CreateDIBSection(prev_buf_dc_, &bmi, DIB_RGB_COLORS, &prev_buf_bits_, nullptr, 0);
        if (!prev_buf_bmp_ || !prev_buf_bits_) { destroyPrevBuffer(); return false; }
        prev_buf_old_ = (HBITMAP)SelectObject(prev_buf_dc_, prev_buf_bmp_);
        prev_buf_w_ = w; prev_buf_h_ = h;
        return true;
    }

    COLORREF cardColor() const {
        return shadeColor(draft_.bg_color, draft_.isLightTheme() ? -5 : 9);
    }

    void initThemeResources() {
        cleanupThemeResources();
        COLORREF bg = draft_.bg_color;
        bool light = draft_.isLightTheme();
        br_bg_ = CreateSolidBrush(bg);
        br_surface_ = CreateSolidBrush(cardColor());
        br_input_ = CreateSolidBrush(shadeColor(bg, light ? -12 : 18));

        font_ui_ = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        font_bold_ = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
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

    // ==================== LIVE PALETTE PREVIEW ====================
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
            wc.lpszClassName, L"QuickPalette Preview", WS_POPUP,
            0, 0, draft_.win_width, draft_.header_height,
            nullptr, nullptr, wc.hInstance, this
        );
        if (preview_hwnd_) ShellUtils::preparePerPixelLayeredWindow(preview_hwnd_);
    }

    void hidePreviewWindow() {
        if (preview_hwnd_ && IsWindow(preview_hwnd_)) ShowWindow(preview_hwnd_, SW_HIDE);
    }

    void destroyPreviewWindow() {
        if (preview_hwnd_ && IsWindow(preview_hwnd_)) DestroyWindow(preview_hwnd_);
        preview_hwnd_ = nullptr;
        destroyPrevBuffer();
    }

    static int getComboIdx(HWND h, int id, int fallback) {
        HWND c = GetDlgItem(h, id);
        if (!c) return fallback;
        int sel = (int)SendMessageW(c, CB_GETCURSEL, 0, 0);
        return (sel >= 0) ? sel : fallback;
    }

    void syncDraftFromControls(HWND h) {
        if (!h) return;
        draft_.anim_speed       = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_ANIMSPEED), TBM_GETPOS, 0, 0), 1, 10);
        draft_.win_width        = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_WIDTH), TBM_GETPOS, 0, 0), 450, 1000);
        draft_.opacity          = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_OPACITY), TBM_GETPOS, 0, 0), 140, 255);
        draft_.corner_radius    = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_RADIUS), TBM_GETPOS, 0, 0), 0, 24);
        draft_.x_offset_percent = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_XPOS), TBM_GETPOS, 0, 0), 0, 100);
        draft_.y_offset_percent = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_YPOS), TBM_GETPOS, 0, 0), 0, 45);
        draft_.font_size        = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_FONTSIZE), TBM_GETPOS, 0, 0), 12, 22);
        draft_.row_height       = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_ROW_H), TBM_GETPOS, 0, 0), 34, 64);
        draft_.icon_size        = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_ICONSZ), TBM_GETPOS, 0, 0), 12, 22);
        draft_.chat_max_height_pct = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_CHATH), TBM_GETPOS, 0, 0), 35, 80);
        if (HWND sTextTo = GetDlgItem(h, IDC_SLD_AI_TEXT_TO))
            draft_.ai_text_timeout_sec = std::clamp((int)SendMessageW(sTextTo, TBM_GETPOS, 0, 0), 1, 15);
        if (HWND sImgTo = GetDlgItem(h, IDC_SLD_AI_IMG_TO))
            draft_.ai_image_timeout_sec = std::clamp((int)SendMessageW(sImgTo, TBM_GETPOS, 0, 0), 2, 20);

        draft_.bg_color     = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_BGCOLOR)), draft_.bg_color);
        draft_.accent_color = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_ACCENT)), draft_.accent_color);
        draft_.custom_text_color_enabled = (SendMessageW(GetDlgItem(h, IDC_CUSTOM_TXT_CHK), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.text_color   = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_TXTCOLOR)), draft_.text_color);

        HWND ffCombo = GetDlgItem(h, IDC_FONT_FAMILY);
        if (ffCombo) {
            int sel = (int)SendMessageW(ffCombo, CB_GETCURSEL, 0, 0);
            if (sel >= 0) {
                wchar_t buf[128]{};
                if (SendMessageW(ffCombo, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)buf) != CB_ERR) {
                    std::wstring picked = AppConfig::trim(buf);
                    if (!picked.empty()) draft_.font_family = picked;
                }
            }
        }

        draft_.search_box_pos  = std::clamp(getComboIdx(h, IDC_SEARCH_POS, draft_.search_box_pos), 0, 1);
        draft_.selection_style = std::clamp(getComboIdx(h, IDC_SEL_STYLE, draft_.selection_style), 0, 4);
        draft_.caret_style     = std::clamp(getComboIdx(h, IDC_CARET_STYLE, draft_.caret_style), 0, 4);
        draft_.border_style    = std::clamp(getComboIdx(h, IDC_BORDER_STYLE, draft_.border_style), 0, 2);
        draft_.padding_mode    = std::clamp(getComboIdx(h, IDC_PAD_MODE, draft_.padding_mode), 0, 2);

        draft_.glass_blur          = (SendMessageW(GetDlgItem(h, IDC_BLUR), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.categorize_results  = (SendMessageW(GetDlgItem(h, IDC_CAT_GROUP), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.show_subtitles      = (SendMessageW(GetDlgItem(h, IDC_SHOW_SUBTITLES), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.show_type_labels    = (SendMessageW(GetDlgItem(h, IDC_SHOW_TYPELABELS), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.show_quick_numbers  = (SendMessageW(GetDlgItem(h, IDC_SHOW_QUICKNUMS), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.show_settings_icon  = (SendMessageW(GetDlgItem(h, IDC_SHOW_GEAR), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.icon_tint           = (SendMessageW(GetDlgItem(h, IDC_ICON_FOLLOW_THEME), BM_GETCHECK, 0, 0) == BST_CHECKED) ? 1 : 0;

        draft_.ai_input_pos        = (getComboIdx(h, IDC_AI_INPUT_POS, draft_.ai_input_pos == 1 ? 0 : 1) == 0) ? 1 : 0;
        draft_.chat_style          = std::clamp(getComboIdx(h, IDC_CHAT_STYLE, draft_.chat_style), 0, 2);
        draft_.chat_line_spacing   = std::clamp(getComboIdx(h, IDC_CHAT_SPACING, draft_.chat_line_spacing), 0, 2);
        draft_.chat_scrollbar_style = std::clamp(getComboIdx(h, IDC_CHAT_SCROLLBAR, draft_.chat_scrollbar_style), 0, 2);
        draft_.ai_max_failover_models = std::clamp(getComboIdx(h, IDC_AI_MAX_FAILOVER, draft_.ai_max_failover_models - 2) + 2, 2, 6);
        draft_.ai_ocr_mode = std::clamp(getComboIdx(h, IDC_AI_OCR_MODE, draft_.ai_ocr_mode), 0, 2);
        draft_.ai_use_texify_ocr = (draft_.ai_ocr_mode == AI_OCR_TEXIFY_MATH);
        int fbIdx = getComboIdx(h, IDC_AI_FALLBACK_BANG, -1);
        if (fbIdx >= 0 && fbIdx < (int)fallback_bang_triggers_.size()) {
            draft_.ai_fallback_bang = fallback_bang_triggers_[fbIdx];
        }

        draft_.launcher_style      = (SendMessageW(GetDlgItem(h, IDC_DOCK_ENABLE), BM_GETCHECK, 0, 0) == BST_CHECKED) ? 1 : 0;
        draft_.dock_style          = std::clamp(getComboIdx(h, IDC_DOCK_STYLE, draft_.dock_style), 0, 2);
        draft_.dock_position       = std::clamp(getComboIdx(h, IDC_DOCK_POS, draft_.dock_position), 0, 1);

        auto setVal = [&](int id, const std::wstring& s) {
            HWND c = GetDlgItem(h, id);
            if (c && getEditText(c) != s) SetWindowTextW(c, s.c_str());
        };
        setVal(IDC_VAL_ANIMSPEED, std::to_wstring(draft_.anim_speed) + L"/10");
        setVal(IDC_VAL_WIDTH,     std::to_wstring(draft_.win_width) + L"px");
        setVal(IDC_VAL_OPACITY,   std::to_wstring(draft_.opacity));
        setVal(IDC_VAL_RADIUS,    std::to_wstring(draft_.corner_radius) + L"px");
        setVal(IDC_VAL_XPOS,      std::to_wstring(draft_.x_offset_percent) + L"%");
        setVal(IDC_VAL_YPOS,      std::to_wstring(draft_.y_offset_percent) + L"%");
        setVal(IDC_VAL_FONTSIZE,  std::to_wstring(draft_.font_size) + L"px");
        setVal(IDC_VAL_ROW_H,     std::to_wstring(draft_.row_height) + L"px");
        setVal(IDC_VAL_ICONSZ,    std::to_wstring(draft_.icon_size) + L"px");
        setVal(IDC_VAL_CHATH,       std::to_wstring(draft_.chat_max_height_pct) + L"%");
        setVal(IDC_VAL_AI_TEXT_TO,  std::to_wstring(draft_.ai_text_timeout_sec) + L"s");
        setVal(IDC_VAL_AI_IMG_TO,   std::to_wstring(draft_.ai_image_timeout_sec) + L"s");
    }

    void showLivePreview(HWND h, int autoHideMs = 0) {
        syncDraftFromControls(h);
        ensurePreviewWindow();
        if (!preview_hwnd_) return;

        int dockExtra = (draft_.launcher_style == 1) ? 44 : 0;
        int rowStep = draft_.row_height + draft_.row_gap;
        int w = draft_.win_width;
        int totalH = draft_.header_height + dockExtra + (rowStep * 3) + 24;
        if (!ensurePrevBuffer(w, totalH)) return;

        renderPreviewToBuffer(w, totalH);

        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int freeW = std::max(0, sx - w - 16);
        int x = 8 + (freeW * std::clamp(draft_.x_offset_percent, 0, 100)) / 100;
        int offsetPx = (sy * std::clamp(draft_.y_offset_percent, 0, 45)) / 100;
        int y = (draft_.search_box_pos == 1)
            ? std::clamp(sy - offsetPx - totalH, 0, std::max(0, sy - totalH))
            : std::clamp(offsetPx, 0, std::max(0, sy - totalH));

        POINT ptDst{ x, y };
        SIZE szWnd{ w, totalH };
        POINT ptSrc{ 0, 0 };
        BLENDFUNCTION bf{ AC_SRC_OVER, 0, (BYTE)draft_.opacity, AC_SRC_ALPHA };

        HDC screenDC = GetDC(nullptr);
        UpdateLayeredWindow(preview_hwnd_, screenDC, &ptDst, &szWnd, prev_buf_dc_, &ptSrc, 0, &bf, ULW_ALPHA);
        ReleaseDC(nullptr, screenDC);
        ShowWindow(preview_hwnd_, SW_SHOWNOACTIVATE);

        if (autoHideMs > 0) SetTimer(h, TIMER_PREVIEW_HIDE, autoHideMs, nullptr);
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
        float rad = std::min((float)draft_.corner_radius, (float)std::min(w, hh) * 0.48f);

        Gdiplus::GraphicsPath borderPath;
        addRoundedRect(borderPath, 0.5f, 0.5f, (float)w - 1.0f, (float)hh - 1.0f, rad);
        Gdiplus::SolidBrush bgBrush(Gdiplus::Color(255, bgR, bgG, bgB));
        g.FillPath(&bgBrush, &borderPath);
        g.SetClip(&borderPath);

        std::wstring face = draft_.font_family.empty() ? L"Segoe UI" : draft_.font_family;
        Gdiplus::FontFamily reqFam(face.c_str());
        Gdiplus::FontFamily fallbackFam(L"Segoe UI");
        const Gdiplus::FontFamily* pFam = reqFam.IsAvailable() ? &reqFam : &fallbackFam;

        float fInput = (float)draft_.font_size;
        float fTitle = std::max(12.0f, fInput - 1.5f);
        Gdiplus::Font inputFont(pFam, fInput, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font titleFont(pFam, fTitle, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font metaFont(pFam, 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush fgBr(Gdiplus::Color(255, GetRValue(fgCol), GetGValue(fgCol), GetBValue(fgCol)));
        Gdiplus::SolidBrush mutBr(Gdiplus::Color(255, GetRValue(mutCol), GetGValue(mutCol), GetBValue(mutCol)));

        int pad = (draft_.padding_mode == 0) ? 8 : (draft_.padding_mode == 2 ? 18 : 12);
        int hdrH = draft_.header_height;
        bool bottomBox = (draft_.search_box_pos == 1);
        int hdrTopY = bottomBox ? std::max(0, hh - hdrH) : 0;
        float midY = (float)hdrTopY + hdrH * 0.5f;
        float textY = midY - (fInput * 0.68f);

        LineIcons::draw(g, LineIcons::IconKind::Search, 20.0f, midY - 9.0f, 18.0f, Gdiplus::Color(235, acR, acG, acB), 1.7f);
        g.DrawString(L"Live Preview", -1, &inputFont, Gdiplus::PointF(50.0f, textY), &fgBr);
        if (draft_.show_settings_icon) {
            LineIcons::draw(g, LineIcons::IconKind::Gear, (float)w - 37.0f, midY - 8.5f, 17.0f,
                Gdiplus::Color(200, GetRValue(mutCol), GetGValue(mutCol), GetBValue(mutCol)), 1.4f);
        }

        float divY = bottomBox ? (float)hdrTopY : (float)hdrH;
        Gdiplus::Pen divPen(Gdiplus::Color(light ? 26 : 24, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
        g.DrawLine(&divPen, (float)(pad + 4), divY, (float)w - (float)(pad + 4), divY);

        const wchar_t* titles[3] = { L"Microsoft Edge", L"Visual Studio Code", L"Notes.txt" };
        const wchar_t* types[3]  = { L"App", L"App", L"File" };
        const LineIcons::IconKind icons[3] = {
            LineIcons::IconKind::BrandEdge, LineIcons::IconKind::BrandVSCode, LineIcons::IconKind::FileText
        };

        int rowH = draft_.row_height;
        int step = rowH + draft_.row_gap;
        float pillRad = std::min((float)draft_.item_radius, (float)rowH * 0.45f);
        float icSz = (float)draft_.icon_size;

        Gdiplus::StringFormat leftSf; leftSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::StringFormat rightSf; rightSf.SetAlignment(Gdiplus::StringAlignmentFar); rightSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        for (int i = 0; i < 3; ++i) {
            float ry = bottomBox ? ((float)hdrTopY - 8.0f - (float)(i + 1) * (float)step) : ((float)hdrH + 10.0f + (float)i * (float)step);
            Gdiplus::RectF rowBox((float)pad, ry, (float)(w - pad * 2), (float)rowH);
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
            g.DrawString(titles[i], -1, &titleFont, Gdiplus::RectF(lx, rowBox.Y, rowBox.Width - 110.0f, rowBox.Height), &leftSf, &fgBr);
            if (draft_.show_type_labels) {
                g.DrawString(types[i], -1, &metaFont, Gdiplus::RectF(rowBox.X + rowBox.Width - 84.0f, rowBox.Y, 70.0f, rowBox.Height), &rightSf, &mutBr);
            }
        }

        g.ResetClip();
        if (draft_.border_style == 1) {
            Gdiplus::GraphicsPath bp;
            addRoundedRect(bp, 0.75f, 0.75f, (float)w - 1.5f, (float)hh - 1.5f, rad);
            Gdiplus::Pen borderPen(Gdiplus::Color(light ? 45 : 62, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
            g.DrawPath(&borderPen, &bp);
        } else if (draft_.border_style == 2) {
            Gdiplus::GraphicsPath bp;
            addRoundedRect(bp, 0.85f, 0.85f, (float)w - 1.7f, (float)hh - 1.7f, rad);
            Gdiplus::Pen borderPen(Gdiplus::Color(135, acR, acG, acB), 1.25f);
            g.DrawPath(&borderPen, &bp);
        }
    }

    static LRESULT CALLBACK previewWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_ERASEBKGND) return 1;
        if (msg == WM_PAINT) { PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps); return 0; }
        return DefWindowProcW(h, msg, wp, lp);
    }

    // ==================== MAIN SETTINGS WINDOW ====================
    void openWindow() {
        if (dlg_ && IsWindow(dlg_)) { ShowWindow(dlg_, SW_RESTORE); SetWindowPos(dlg_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE); BringWindowToTop(dlg_); SetForegroundWindow(dlg_); return; }
        INITCOMMONCONTROLSEX icex{ sizeof(icex), ICC_BAR_CLASSES | ICC_WIN95_CLASSES };
        InitCommonControlsEx(&icex);

        draft_ = *ctx_->config;
        draft_.run_at_startup = ShellUtils::isRunAtStartupEnabled();
        manage_models_view_ = false;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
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
            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
            x, y, WIN_W, WIN_H, nullptr, nullptr, wc.hInstance, this);

        BOOL dark = draft_.isLightTheme() ? FALSE : TRUE;
        DwmSetWindowAttribute(dlg_, 20, &dark, sizeof(dark));
        int corner = 2;
        DwmSetWindowAttribute(dlg_, 33, &corner, sizeof(corner));

        ShowWindow(dlg_, SW_SHOW);
        UpdateWindow(dlg_);
        SetWindowPos(dlg_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        BringWindowToTop(dlg_);
        SetForegroundWindow(dlg_);
    }

    void switchTab(int tab) {
        active_tab_ = std::clamp(tab, 0, NUM_TABS - 1);
        if (active_tab_ != 2) manage_models_view_ = false;
        SendMessageW(dlg_, WM_SETREDRAW, FALSE, 0);
        for (const auto& tc : tab_controls_) {
            ShowWindow(tc.hwnd, (tc.tab == active_tab_) ? SW_SHOW : SW_HIDE);
        }
        SendMessageW(dlg_, WM_SETREDRAW, TRUE, 0);

        if (active_tab_ != 1) hidePreviewWindow();
        if (active_tab_ == 2) {
            syncAiControls(dlg_);
            if (!models_loaded_once_ && draft_.hasProviderKey(AI_PROVIDER_NVIDIA)) {
                refreshProviderModels(dlg_, AI_PROVIDER_NVIDIA);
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
            if (wcscmp(cls, L"STATIC") == 0) style |= SS_NOPREFIX;
            HWND c = CreateWindowExW(0, cls, txt, WS_CHILD | style,
                x, y, w, ht, h, (HMENU)(INT_PTR)id, nullptr, nullptr);
            SendMessageW(c, WM_SETFONT, (WPARAM)(mono ? font_mono_ : font_ui_), TRUE);
            if (hint) addTooltip(h, c, hint);
            if (tab >= 0) tab_controls_.push_back({ tab, c, true });
            else ShowWindow(c, SW_SHOW);
            return c;
        };

        auto setChk = [&](HWND c, bool v) {
            SendMessageW(c, BM_SETCHECK, v ? BST_CHECKED : BST_UNCHECKED, 0);
        };

        auto addDrop = [&](int tab, int x, int y, int w, std::initializer_list<const wchar_t*> items, int curSel, int id, const wchar_t* hint) {
            HWND cb = addCtrl(tab, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, x, y, w, 180, id, hint);
            for (const wchar_t* it : items) SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)it);
            SendMessageW(cb, CB_SETCURSEL, (WPARAM)std::max(0, curSel), 0);
            return cb;
        };

        auto addCompactSlider = [&](int tab, int colX, int y, const wchar_t* lbl,
                                    int minV, int maxV, int curV, int sldId, int valId, const wchar_t* hint) {
            addCtrl(tab, L"STATIC", lbl, 0, colX, y + 3, 86, 18, 0, hint);
            HWND sld = addCtrl(tab, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS, colX + 88, y, 168, 22, sldId, hint);
            SendMessageW(sld, TBM_SETRANGE, TRUE, MAKELONG(minV, maxV));
            SendMessageW(sld, TBM_SETPOS, TRUE, curV);
            addCtrl(tab, L"STATIC", std::to_wstring(curV).c_str(), SS_RIGHT, colX + 260, y + 3, 46, 18, valId, hint, true);
        };

        int cx = SIDEBAR_W + 22;
        int cw = cliW - SIDEBAR_W - 44;
        int ix = cx + 14;
        int iw = cw - 28;

        // ==================== TAB 0: GENERAL ====================
        addCtrl(0, L"STATIC", L"Global Hotkey:", 0, ix, 86, 98, 18, 0);
        addCtrl(0, L"EDIT", draft_.hotkey.c_str(), WS_BORDER | ES_AUTOHSCROLL, ix + 102, 82, 160, 24, IDC_HOTKEY,
            L"Global keyboard shortcut (e.g. Ctrl+Space, Alt+Space).");

        addCtrl(0, L"STATIC", L"Max Results (3-15):", 0, ix + 282, 86, 118, 18, 0);
        addCtrl(0, L"EDIT", std::to_wstring(draft_.max_results).c_str(), WS_BORDER | ES_NUMBER, ix + 404, 82, 54, 24, IDC_MAXRES,
            L"Maximum visible rows in search results.");

        addCtrl(0, L"BUTTON", L"Unhide Hidden", BS_OWNERDRAW, ix + iw - 146, 81, 146, 26, IDC_UNHIDE,
            L"Restores all apps, files, or commands previously hidden via context menu.");

        setChk(addCtrl(0, L"BUTTON", L"Open with Windows key (Win+shortcuts like Win+D, Win+E, Win+L still work)", BS_AUTOCHECKBOX, ix, 120, iw, 22, IDC_WIN_KEY,
            L"Solo Windows key tap opens QuickPalette. All Win+key combos keep working normally."), draft_.open_with_win_key);

        setChk(addCtrl(0, L"BUTTON", L"Run silently at Windows Startup (0 boot lag)", BS_AUTOCHECKBOX, ix, 148, 360, 22, IDC_STARTUP,
            L"Starts QuickPalette hidden in the system tray on Windows sign-in."), draft_.run_at_startup);

        addCtrl(0, L"STATIC", L"Shortcuts:  Win+C AI Chat  |  Win+F File Search  |  Ctrl+, Settings  |  g / yt / w / gh + Space", 0, ix, 178, iw, 18, 0);

        setChk(addCtrl(0, L"BUTTON", L"Enable Smooth Animations", BS_AUTOCHECKBOX, ix, 252, 210, 22, IDC_ANIM,
            L"Master toggle for all UI animations. Turn off for instant 0ms transitions."), draft_.animations);
        addCompactSlider(0, ix + 240, 252, L"Speed:", 1, 10, draft_.anim_speed, IDC_SLD_ANIMSPEED, IDC_VAL_ANIMSPEED,
            L"Animation speed (1 = relaxed, 10 = ultra-snappy).");

        setChk(addCtrl(0, L"BUTTON", L"Fade-In", BS_AUTOCHECKBOX, ix, 290, 125, 22, IDC_ANIM_FADE, L"Fade window on open."), draft_.anim_fade);
        setChk(addCtrl(0, L"BUTTON", L"Height Rollout", BS_AUTOCHECKBOX, ix + 145, 290, 140, 22, IDC_ANIM_HEIGHT, L"Smoothly animate height."), draft_.anim_height);
        setChk(addCtrl(0, L"BUTTON", L"Selection Pill", BS_AUTOCHECKBOX, ix + 305, 290, 135, 22, IDC_ANIM_SEL, L"Glide active selection highlight."), draft_.anim_selection);
        setChk(addCtrl(0, L"BUTTON", L"Smooth Chat Scroll", BS_AUTOCHECKBOX, ix + 460, 290, 165, 22, IDC_ANIM_SCROLL, L"Eased scrolling in NVIDIA AI chat."), draft_.anim_scroll);

        addCtrl(0, L"STATIC", L"Power Tips: Type 'pwr' for Power Plans, 'hib' to Hibernate Windows, 'sleep' to Sleep, or '? ' for AI.", 0, ix, 328, iw, 18, 0);

        std::wstring modeStr = AppConfig::isInstalledMode()
            ? (L"Mode: Installed  (data in " + AppConfig::getDataDir() + L")")
            : (L"Mode: Portable  (data in " + AppConfig::getDataDir() + L")");
        addCtrl(0, L"STATIC", modeStr.c_str(), 0, ix, 412, iw - 156, 20, 0);
        addCtrl(0, L"BUTTON", L"Open Data Folder", BS_OWNERDRAW, ix + iw - 146, 408, 146, 26, IDC_OPEN_DATA_DIR,
            L"Opens the folder where QuickPalette stores config.ini and NVIDIA AI chat history.");
        addCtrl(0, L"STATIC", L"Tip: Create an empty 'portable.txt' next to QuickPalette.exe to force Portable mode anywhere.", 0, ix, 444, iw, 18, 0);

        // ==================== TAB 1: APPEARANCE ====================
        const auto& themes = AppConfig::getBuiltInThemes();
        int tW = (iw - 24) / 4;
        for (int i = 0; i < (int)themes.size() && i < 8; ++i) {
            int col = i % 4, row = i / 4;
            addCtrl(1, L"BUTTON", themes[i].name, BS_OWNERDRAW,
                ix + col * (tW + 8), 76 + row * 34, tW, 28, IDC_THEME_BASE + i,
                L"Click to preview this theme preset.");
        }

        addCtrl(1, L"STATIC", L"Bg:", 0, ix, 152, 26, 18, 0);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(draft_.bg_color).c_str(), WS_BORDER, ix + 28, 148, 78, 24, IDC_BGCOLOR, L"Background hex color.", true);
        addCtrl(1, L"STATIC", L"Accent:", 0, ix + 122, 152, 48, 18, 0);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(draft_.accent_color).c_str(), WS_BORDER, ix + 174, 148, 78, 24, IDC_ACCENT, L"Accent hex color.", true);
        setChk(addCtrl(1, L"BUTTON", L"Text:", BS_AUTOCHECKBOX, ix + 268, 150, 56, 20, IDC_CUSTOM_TXT_CHK, L"Override automatic text color."), draft_.custom_text_color_enabled);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(draft_.text_color).c_str(), WS_BORDER, ix + 328, 148, 78, 24, IDC_TXTCOLOR, L"Custom text hex color.", true);
        addCtrl(1, L"BUTTON", L"Live Preview", BS_OWNERDRAW, ix + iw - 126, 147, 126, 26, IDC_SHOW_PREVIEW, L"Shows a live floating preview of your appearance settings.");

        int col2 = ix + 324;
        addCompactSlider(1, ix,   220, L"Width:",      450, 1000, draft_.win_width,        IDC_SLD_WIDTH,    IDC_VAL_WIDTH,    L"Palette window width.");
        addCompactSlider(1, col2, 220, L"Opacity:",    140,  255, draft_.opacity,          IDC_SLD_OPACITY,  IDC_VAL_OPACITY,  L"Window opacity.");
        addCompactSlider(1, ix,   246, L"Corner Rad:",   0,   24, draft_.corner_radius,    IDC_SLD_RADIUS,   IDC_VAL_RADIUS,   L"Outer corner radius.");
        addCompactSlider(1, col2, 246, L"Font Size:",   12,   22, draft_.font_size,        IDC_SLD_FONTSIZE, IDC_VAL_FONTSIZE, L"Base font size.");
        addCompactSlider(1, ix,   272, L"Horiz Pos:",    0,  100, draft_.x_offset_percent, IDC_SLD_XPOS,     IDC_VAL_XPOS,     L"Default horizontal screen position (0%=Left, 50%=Center, 100%=Right).");
        addCompactSlider(1, col2, 272, L"Vert Pos:",     0,   45, draft_.y_offset_percent, IDC_SLD_YPOS,     IDC_VAL_YPOS,     L"Default vertical distance from top or bottom screen edge.");
        addCompactSlider(1, ix,   298, L"Row Height:",  34,   64, draft_.row_height,       IDC_SLD_ROW_H,    IDC_VAL_ROW_H,    L"Result row height.");
        addCtrl(1, L"STATIC", L"Search Bar:", 0, col2, 301, 84, 18, 0);
        addDrop(1, col2 + 88, 297, std::max(120, iw - (col2 - ix) - 88), { L"Top", L"Bottom" }, draft_.search_box_pos, IDC_SEARCH_POS, L"Search bar position.");

        int dGap = 14;
        int dW = (iw - dGap * 2) / 3;
        addCtrl(1, L"STATIC", L"Font:", 0, ix, 334, 40, 18, 0);
        HWND ffCombo = addCtrl(1, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, ix + 44, 330, dW - 44, 150, IDC_FONT_FAMILY, L"UI Font family.");
        const wchar_t* fonts[4] = { L"Segoe UI", L"Segoe UI Variable", L"Consolas", L"Cascadia Mono" };
        int ffSel = 0;
        for (int i = 0; i < 4; ++i) {
            SendMessageW(ffCombo, CB_ADDSTRING, 0, (LPARAM)fonts[i]);
            if (draft_.font_family == fonts[i]) ffSel = i;
        }
        SendMessageW(ffCombo, CB_SETCURSEL, (WPARAM)ffSel, 0);

        addCtrl(1, L"STATIC", L"Selection:", 0, ix + dW + dGap, 334, 62, 18, 0);
        addDrop(1, ix + dW + dGap + 64, 330, dW - 64, { L"Pill", L"Tint", L"Outline", L"Stripe", L"Glow" }, draft_.selection_style, IDC_SEL_STYLE, L"Active row highlight style.");

        addCtrl(1, L"STATIC", L"Caret:", 0, ix + (dW + dGap) * 2, 334, 44, 18, 0);
        addDrop(1, ix + (dW + dGap) * 2 + 46, 330, dW - 46, { L"Thin", L"Medium", L"Underline", L"Block", L"Focus Char" }, draft_.caret_style, IDC_CARET_STYLE, L"Text cursor style.");

        addCtrl(1, L"STATIC", L"Border:", 0, ix, 366, 48, 18, 0);
        addDrop(1, ix + 50, 362, dW - 50, { L"Off", L"Subtle", L"Accent" }, draft_.border_style, IDC_BORDER_STYLE, L"Outer window border style.");

        addCtrl(1, L"STATIC", L"Density:", 0, ix + dW + dGap, 366, 56, 18, 0);
        addDrop(1, ix + dW + dGap + 58, 362, dW - 58, { L"Compact", L"Balanced", L"Spacious" }, draft_.padding_mode, IDC_PAD_MODE, L"Inner window margin density.");

        setChk(addCtrl(1, L"BUTTON", L"Glass Blur",   BS_AUTOCHECKBOX, ix,       398, 92,  22, IDC_BLUR,            L"Translucent layered appearance."), draft_.glass_blur);
        setChk(addCtrl(1, L"BUTTON", L"Grouped",      BS_AUTOCHECKBOX, ix + 98,  398, 82,  22, IDC_CAT_GROUP,       L"Group results by category."), draft_.categorize_results);
        setChk(addCtrl(1, L"BUTTON", L"Subtitles",    BS_AUTOCHECKBOX, ix + 188, 398, 86,  22, IDC_SHOW_SUBTITLES,  L"Show secondary file paths / info."), draft_.show_subtitles);
        setChk(addCtrl(1, L"BUTTON", L"Type Labels",  BS_AUTOCHECKBOX, ix + 282, 398, 98,  22, IDC_SHOW_TYPELABELS, L"Show right-aligned App / File labels."), draft_.show_type_labels);
        setChk(addCtrl(1, L"BUTTON", L"Alt+1..9",     BS_AUTOCHECKBOX, ix + 390, 398, 84,  22, IDC_SHOW_QUICKNUMS,  L"Show quick-launch numbers."), draft_.show_quick_numbers);
        setChk(addCtrl(1, L"BUTTON", L"Settings Gear",BS_AUTOCHECKBOX, ix + 484, 398, 118, 22, IDC_SHOW_GEAR,       L"Show gear icon in search bar."), draft_.show_settings_icon);

        addCtrl(1, L"STATIC", L"Icon Style:", 0, ix, 478, 72, 18, 0);
        addCtrl(1, L"BUTTON", L"Original", BS_OWNERDRAW, ix + 78,  474, 116, 26, IDC_ICON_ORIGINAL, L"Displays real full-color Windows app & file icons.");
        addCtrl(1, L"BUTTON", L"Brand",    BS_OWNERDRAW, ix + 202, 474, 116, 26, IDC_ICON_BRAND,    L"Crisp vector brand icons + auto line-art outlines.");
        addCtrl(1, L"BUTTON", L"Generic",  BS_OWNERDRAW, ix + 326, 474, 116, 26, IDC_ICON_GENERIC,  L"Uniform minimal vector category icons.");
        addCtrl(1, L"BUTTON", L"Hidden",   BS_OWNERDRAW, ix + 450, 474, 116, 26, IDC_ICON_HIDDEN,   L"Hides all icons for a pure text list.");

        setChk(addCtrl(1, L"BUTTON", L"Follow Theme Color (Brand / Generic)", BS_AUTOCHECKBOX, ix, 510, 248, 22, IDC_ICON_FOLLOW_THEME,
            L"Tints Brand and Generic icons with your active theme accent color instead of monochrome."), draft_.icon_tint == 1);
        addCompactSlider(1, ix + 258, 510, L"Size:", 12, 22, draft_.icon_size, IDC_SLD_ICONSZ, IDC_VAL_ICONSZ, L"Icon size in pixels.");
        addCtrl(1, L"BUTTON", L"Clear Cache", BS_OWNERDRAW, ix + iw - 96, 508, 96, 26, IDC_ICON_CLEAR_BTN, L"Clears cached app icons so they regenerate fresh.");
        addCtrl(1, L"STATIC", L"Original shows native Windows icons; Brand & Generic can adapt to your theme accent color.", 0, ix, 542, iw, 16, 0);

        // ==================== TAB 2: NVIDIA AI ====================
        // Card 1 (y=52, h=280): NVIDIA NIM API Key, Model, Reasoning, Failover & Texify OCR
        addCtrl(2, L"STATIC", L"NVIDIA NIM API Key:", 0, ix, 78, iw, 16, IDC_AI_KEY_LABEL);
        addCtrl(2, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | ES_PASSWORD, ix, 96, iw - 230, 26, IDC_API_KEY,
            L"NVIDIA NIM API key from build.nvidia.com (encrypted locally via Windows DPAPI).");
        addCtrl(2, L"BUTTON", L"Test & Refresh", BS_OWNERDRAW, ix + iw - 222, 95, 120, 28, IDC_REFRESH_MODELS,
            L"Tests your NVIDIA NIM API key and fetches live active models.");
        addCtrl(2, L"BUTTON", L"Clear Key",      BS_OWNERDRAW, ix + iw - 94,  95, 94,  28, IDC_CLEAR_KEY,
            L"Removes the saved NVIDIA NIM API key.");

        int thinkW = 176;
        int modelW = iw - thinkW - 10;
        addCtrl(2, L"STATIC", L"NVIDIA NIM Active Model:", 0, ix, 132, modelW, 16, IDC_AI_MODEL_LABEL);
        addCtrl(2, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, ix, 150, modelW, 220, IDC_AI_MODEL,
            L"Active NVIDIA NIM model (images auto-route to Vision models like Nemotron 3.5 Super VL).", true);

        int thinkX = ix + modelW + 10;
        addCtrl(2, L"STATIC", L"Thinking Level:", 0, thinkX, 132, thinkW, 16, IDC_AI_THINK_LABEL);
        addCtrl(2, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, thinkX, 150, thinkW, 180, IDC_AI_THINKING,
            L"Shows only documented reasoning_effort modes for the active NVIDIA model (e.g. Off / Low / High for Nemotron 3.5 Super).");

        setChk(addCtrl(2, L"BUTTON", L"Auto Failover", BS_AUTOCHECKBOX, ix, 190, 114, 22, IDC_AI_FAILOVER,
            L"Automatically hedges/switches across enabled NVIDIA NIM models on 429/503/timeout."), draft_.ai_auto_failover);
        setChk(addCtrl(2, L"BUTTON", L"Show Thinking", BS_AUTOCHECKBOX, ix + 122, 190, 122, 22, IDC_SHOW_THINK,
            L"Shows reasoning trace above answers when supported."), draft_.ai_show_thinking);
        addCtrl(2, L"BUTTON", L"Models", BS_OWNERDRAW, ix + 250, 187, 114, 28, IDC_MANAGE_MODELS,
            L"Enable or disable individual NVIDIA NIM models or add custom model IDs.");
        addCtrl(2, L"STATIC", L"", SS_RIGHT, ix + 372, 193, iw - 372, 18, IDC_MODEL_STATUS);

        addCompactSlider(2, ix,   224, L"Text Wait:",  1, 15, draft_.ai_text_timeout_sec,  IDC_SLD_AI_TEXT_TO, IDC_VAL_AI_TEXT_TO,
            L"Seconds to wait for first token on text prompts before hedging the next model in background.");
        addCompactSlider(2, col2, 224, L"Image Wait:", 2, 20, draft_.ai_image_timeout_sec, IDC_SLD_AI_IMG_TO,  IDC_VAL_AI_IMG_TO,
            L"Seconds to wait for first token when an image is attached before hedging the next model.");

        addCtrl(2, L"STATIC", L"Fallback Bang:", 0, ix, 260, 92, 18, 0,
            L"Web bang to open automatically if no NVIDIA model responds (attached image is auto-copied to clipboard).");
        addCtrl(2, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, ix + 94, 257, 220, 200, IDC_AI_FALLBACK_BANG,
            L"Choose which web bang handles prompts if all tried NVIDIA models time out or fail.");
        addCtrl(2, L"STATIC", L"Max Models:", 0, col2, 260, 84, 18, 0,
            L"Maximum number of NVIDIA models to try before opening your Fallback Bang.");
        addDrop(2, col2 + 88, 257, std::max(100, iw - (col2 - ix) - 88),
            { L"2 models", L"3 models", L"4 models", L"5 models", L"6 models" },
            std::clamp(draft_.ai_max_failover_models - 2, 0, 4), IDC_AI_MAX_FAILOVER,
            L"Cap how many models Auto Failover tries before switching to your Fallback Bang.");

        addCtrl(2, L"STATIC", L"Image OCR:", 0, ix, 296, 68, 18, 0);
        addDrop(2, ix + 70, 293, 168,
            { L"Cloud Vision (Direct)", L"Instant Text (Win OCR)", L"Math LaTeX (Texify)" },
            std::clamp(draft_.ai_ocr_mode, 0, 2), IDC_AI_OCR_MODE,
            L"Cloud Vision sends image directly to Nemotron; Instant Text uses <0.5s Windows OCR; Math LaTeX uses HDD-Safe local Texify. Cycle anytime via Ctrl+Shift+O.");
        addCtrl(2, L"BUTTON", L"Download Texify", BS_OWNERDRAW, ix + 246, 292, 126, 26, IDC_AI_TEXIFY_BTN,
            L"Downloads quantized Xenova/texify ONNX weights into DataDir\\models\\texify.");
        addCtrl(2, L"STATIC", L"", SS_RIGHT, ix + 378, 297, iw - 378, 18, IDC_TEXIFY_STATUS);

        // Manage Models sub-view (covers Tab 2 cleanly when open)
        addCtrl(2, L"BUTTON", L"Disable All", BS_OWNERDRAW, ix + iw - 296, 80, 94, 28, IDC_MGR_ENABLE_ALL,
            L"Toggles all NVIDIA NIM models off or on.");
        addCtrl(2, L"BUTTON", L"Only Active", BS_OWNERDRAW, ix + iw - 196, 80, 98, 28, IDC_MGR_ONLY_PRIMARY,
            L"Keeps only the active NVIDIA NIM model enabled.");
        addCtrl(2, L"BUTTON", L"< Back",      BS_OWNERDRAW, ix + iw - 92,  80, 92, 28, IDC_MGR_BACK,
            L"Returns to NVIDIA AI settings.");
        addCtrl(2, L"STATIC", L"", 0, ix, 116, iw, 18, IDC_MGR_SUBTITLE);
        addCtrl(2, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, ix, 140, iw - 114, 26, IDC_MGR_CUSTOM_EDIT,
            L"Type any NVIDIA NIM model ID to add it manually.", true);
        addCtrl(2, L"BUTTON", L"+ Add Model", BS_OWNERDRAW, ix + iw - 106, 139, 106, 28, IDC_MGR_CUSTOM_ADD,
            L"Adds the custom model ID to NVIDIA NIM.");
        addCtrl(2, L"LISTBOX", L"", LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_BORDER,
            ix, 174, iw, 368, IDC_MGR_LIST, L"Click any model row to enable or disable it.", true);

        // Card 2 (y=342, h=228): Markdown Preview, Chat Display & History Retention
        int cW = (iw - 30) / 4;
        addCtrl(2, L"STATIC", L"Chat Input:", 0, ix, 368, cW, 18, 0);
        addDrop(2, ix, 386, cW, { L"Bottom", L"Top" }, (draft_.ai_input_pos == 1 ? 0 : 1), IDC_AI_INPUT_POS, L"AI prompt input position.");

        addCtrl(2, L"STATIC", L"Message Style:", 0, ix + (cW + 10), 368, cW, 18, 0);
        addDrop(2, ix + (cW + 10), 386, cW, { L"User Pills", L"Hairline", L"Indented" }, draft_.chat_style, IDC_CHAT_STYLE, L"Visual style of your prompt turns.");

        addCtrl(2, L"STATIC", L"Line Spacing:", 0, ix + (cW + 10) * 2, 368, cW, 18, 0);
        addDrop(2, ix + (cW + 10) * 2, 386, cW, { L"Compact", L"Comfy", L"Airy" }, draft_.chat_line_spacing, IDC_CHAT_SPACING, L"Markdown reading line height.");

        addCtrl(2, L"STATIC", L"Scrollbar:", 0, ix + (cW + 10) * 3, 368, cW, 18, 0);
        addDrop(2, ix + (cW + 10) * 3, 386, cW, { L"Thin", L"Auto", L"Hidden" }, draft_.chat_scrollbar_style, IDC_CHAT_SCROLLBAR, L"Chat scrollbar visibility.");

        addCompactSlider(2, ix, 422, L"Max Height:", 35, 80, draft_.chat_max_height_pct, IDC_SLD_CHATH, IDC_VAL_CHATH, L"Max chat viewport height (% of monitor).");
        setChk(addCtrl(2, L"BUTTON", L"Show Model Pill", BS_AUTOCHECKBOX, ix + 324, 422, 160, 22, IDC_CHAT_SHOW_MODEL, L"Shows clickable model pill in Win+C / ? mode."), draft_.chat_show_model);

        setChk(addCtrl(2, L"BUTTON", L"Save Chat History", BS_AUTOCHECKBOX, ix, 458, 148, 22, IDC_AI_SAVE_HISTORY,
            L"Uncheck to keep zero chat history on disk (clears saved chats when saved)."), draft_.ai_save_history);
        addCtrl(2, L"STATIC", L"Keep Chats (1-100):", 0, ix + 158, 461, 122, 18, 0,
            L"Maximum number of recent chats to keep in history (oldest chats are pruned automatically).");
        HWND hMaxHist = addCtrl(2, L"EDIT", std::to_wstring(std::clamp(draft_.ai_max_history_chats, 0, 100)).c_str(),
            WS_BORDER | ES_NUMBER, ix + 284, 457, 54, 24, IDC_AI_MAX_HISTORY,
            L"Enter how many chats to keep (1-100, or 0 for none).");
        EnableWindow(hMaxHist, draft_.ai_save_history ? TRUE : FALSE);
        addCtrl(2, L"BUTTON", L"Open History", BS_OWNERDRAW, ix + iw - 230, 455, 114, 28, IDC_OPEN_HISTORY,  L"Opens ai_history.txt in Notepad.");
        addCtrl(2, L"BUTTON", L"Clear Chats",  BS_OWNERDRAW, ix + iw - 108, 455, 108, 28, IDC_CLEAR_HISTORY, L"Deletes saved chats & AI images.");

        addCtrl(2, L"STATIC", L"Shortcuts:  Win+C AI  \u00B7  Win+Shift+C Snip  \u00B7  / Presets  \u00B7  Ctrl+Shift+O OCR  \u00B7  Ctrl+N New  \u00B7  Ctrl+R Retry", 0, ix, 498, iw, 18, 0);
        addCtrl(2, L"STATIC", L"Paste screenshots (Ctrl+V) in Win+C or web bangs (ai / g) to auto-extract LaTeX & text with Texify.", 0, ix, 526, iw, 18, 0);

        // ==================== TAB 3: QUICK-DOCK ====================
        setChk(addCtrl(3, L"BUTTON", L"Enable Quick-Dock Bar", BS_AUTOCHECKBOX, ix, 84, 175, 22, IDC_DOCK_ENABLE,
            L"Shows your pinned quick-action buttons when opening QuickPalette."), draft_.launcher_style == 1);
        addCtrl(3, L"STATIC", L"Style:", 0, ix + 195, 86, 42, 18, 0);
        addDrop(3, ix + 240, 82, 130, { L"Rounded Pills", L"Ghost Text", L"Icon Only" }, draft_.dock_style, IDC_DOCK_STYLE, L"Quick-Dock button appearance.");
        addCtrl(3, L"STATIC", L"Position:", 0, ix + 390, 86, 56, 18, 0);
        addDrop(3, ix + 450, 82, 130, { L"Below Search", L"Above Search" }, draft_.dock_position, IDC_DOCK_POS, L"Quick-Dock placement.");

        addCtrl(3, L"STATIC", L"Add Preset:", 0, ix, 124, 78, 18, 0);
        addDrop(3, ix + 82, 120, 220,
            { L"Ask AI", L"Files", L"Calculator", L"Settings", L"Lock PC", L"Sleep PC", L"Hibernate PC", L"Terminal", L"Microsoft Edge" },
            0, IDC_DOCK_PRESET, L"Pick a preset action to append to your Quick-Dock.");
        addCtrl(3, L"BUTTON", L"+ Add Preset", BS_OWNERDRAW, ix + 312, 119, 108, 26, IDC_DOCK_ADD_BTN, L"Appends the chosen preset to your Quick-Dock list.");
        addCtrl(3, L"BUTTON", L"Reset Default Dock", BS_OWNERDRAW, ix + iw - 148, 119, 148, 26, IDC_DOCK_RESET, L"Restores the default Quick-Dock buttons.");

        addCtrl(3, L"STATIC", L"Dock Buttons (Format: Label|Action — one per line):", 0, ix, 158, iw, 18, 0);
        std::wstring dockTxt;
        for (const auto& d : draft_.dock_items) dockTxt += d.label + L"|" + d.action + L"\r\n";
        addCtrl(3, L"EDIT", dockTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, ix, 180, iw, 362, IDC_DOCK_EDIT,
            L"Supports apps, folders, URLs, and internal:ask / internal:files / internal:settings / internal:lock / internal:sleep / internal:hibernate.", true);

        // ==================== TAB 4: SEARCH & RULES ====================
        addCtrl(4, L"BUTTON", L"+ Browse Folder", BS_OWNERDRAW, ix + iw - 132, 58, 132, 24, IDC_ADD_FOLDER, L"Add a folder to fast file search.");
        std::wstring foldersTxt;
        for (const auto& f : draft_.search_folders) foldersTxt += f + L"\r\n";
        addCtrl(4, L"EDIT", foldersTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, ix, 86, iw, 74, IDC_FOLDERS,
            L"One folder path per line.", true);

        std::wstring bangsTxt;
        for (const auto& b : draft_.bangs) bangsTxt += b.trigger + L"=" + b.label + L"|" + b.url_template + L"\r\n";
        addCtrl(4, L"EDIT", bangsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, ix, 202, iw, 88, IDC_BANGS,
            L"Format: trigger=Chip Label|https://site.com/search?q={q}", true);

        std::wstring cmdsTxt;
        for (const auto& c : draft_.custom_commands) cmdsTxt += c.name + L"=" + c.command + L"\r\n";
        addCtrl(4, L"EDIT", cmdsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, ix, 332, iw, 82, IDC_CMDS,
            L"Format: Command Name=executable or shell command", true);

        std::wstring slashTxt;
        for (const auto& sp : draft_.slash_presets) slashTxt += sp.trigger + L"=" + sp.label + L"|" + sp.instruction + L"\r\n";
        addCtrl(4, L"EDIT", slashTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, ix, 456, iw, 106, IDC_SLASH_PRESETS,
            L"Format: trigger=Display Label|Instruction sent to AI when you type /trigger in Win+C.", true);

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

        SendMessageW(h, WM_SETREDRAW, FALSE, 0);
        SetWindowTextW(GetDlgItem(h, IDC_BGCOLOR), AppConfig::colorToHex(t.bg_color).c_str());
        SetWindowTextW(GetDlgItem(h, IDC_ACCENT), AppConfig::colorToHex(t.accent_color).c_str());
        SendMessageW(GetDlgItem(h, IDC_BLUR), BM_SETCHECK, t.glass_blur ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessageW(GetDlgItem(h, IDC_CUSTOM_TXT_CHK), BM_SETCHECK, BST_UNCHECKED, 0);
        SendMessageW(GetDlgItem(h, IDC_SLD_OPACITY), TBM_SETPOS, TRUE, t.opacity);
        SendMessageW(GetDlgItem(h, IDC_SLD_RADIUS), TBM_SETPOS, TRUE, t.corner_radius);
        SendMessageW(GetDlgItem(h, IDC_BORDER_STYLE), CB_SETCURSEL, (WPARAM)t.border_style, 0);
        SendMessageW(GetDlgItem(h, IDC_SEL_STYLE), CB_SETCURSEL, (WPARAM)t.selection_style, 0);
        initThemeResources();
        BOOL dark = draft_.isLightTheme() ? FALSE : TRUE;
        DwmSetWindowAttribute(h, 20, &dark, sizeof(dark));
        status_msg_ = std::wstring(L"Theme '") + t.name + L"' previewing. Click Save & Apply to keep.";
        SendMessageW(h, WM_SETREDRAW, TRUE, 0);

        RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        showLivePreview(h, 1600);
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

        // Tab 0: General
        draft_.hotkey = AppConfig::trim(getEditText(GetDlgItem(h, IDC_HOTKEY)));
        draft_.open_with_win_key = (SendMessageW(GetDlgItem(h, IDC_WIN_KEY), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.max_results = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_MAXRES)).c_str()), 3, 15);
        draft_.run_at_startup = (SendMessageW(GetDlgItem(h, IDC_STARTUP), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.animations = (SendMessageW(GetDlgItem(h, IDC_ANIM), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.anim_fade = (SendMessageW(GetDlgItem(h, IDC_ANIM_FADE), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.anim_height = (SendMessageW(GetDlgItem(h, IDC_ANIM_HEIGHT), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.anim_selection = (SendMessageW(GetDlgItem(h, IDC_ANIM_SEL), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.anim_scroll = (SendMessageW(GetDlgItem(h, IDC_ANIM_SCROLL), BM_GETCHECK, 0, 0) == BST_CHECKED);

        // Tab 2: NVIDIA AI
        int curP = AI_PROVIDER_NVIDIA;
        bool keyUpdated = false;
        std::wstring typedKey = HttpUtils::sanitizeApiKey(getEditText(GetDlgItem(h, IDC_API_KEY)));
        if (!typedKey.empty()) {
            draft_.setProviderApiKey(curP, typedKey);
            draft_.ai_provider = AI_PROVIDER_NVIDIA;
            SetWindowTextW(GetDlgItem(h, IDC_API_KEY), L"");
            keyUpdated = true;
        }
        HWND mCombo = GetDlgItem(h, IDC_AI_MODEL);
        if (mCombo) {
            int sel = (int)SendMessageW(mCombo, CB_GETCURSEL, 0, 0);
            if (sel >= 0) {
                wchar_t buf[256]{};
                if (SendMessageW(mCombo, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)buf) != CB_ERR) {
                    std::wstring m = AppConfig::trim(buf);
                    if (!m.empty() && m.front() != L'(') {
                        draft_.setProviderModel(curP, m);
                    }
                }
            }
        }
        int thinkSel = (int)SendMessageW(GetDlgItem(h, IDC_AI_THINKING), CB_GETCURSEL, 0, 0);
        if (thinkSel >= 0 && thinkSel < (int)thinking_level_values_.size()) {
            draft_.ai_thinking_level = thinking_level_values_[thinkSel];
        }

        draft_.ai_auto_failover = (SendMessageW(GetDlgItem(h, IDC_AI_FAILOVER), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.ai_show_thinking = (SendMessageW(GetDlgItem(h, IDC_SHOW_THINK), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.ai_ocr_mode = std::clamp(getComboIdx(h, IDC_AI_OCR_MODE, draft_.ai_ocr_mode), 0, 2);
        draft_.ai_use_texify_ocr = (draft_.ai_ocr_mode == AI_OCR_TEXIFY_MATH);
        draft_.chat_show_model = (SendMessageW(GetDlgItem(h, IDC_CHAT_SHOW_MODEL), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.ai_save_history = (SendMessageW(GetDlgItem(h, IDC_AI_SAVE_HISTORY), BM_GETCHECK, 0, 0) == BST_CHECKED);
        int parsedHist = _wtoi(getEditText(GetDlgItem(h, IDC_AI_MAX_HISTORY)).c_str());
        draft_.ai_max_history_chats = std::clamp(parsedHist, 0, 100);
        if (draft_.ai_save_history && draft_.ai_max_history_chats == 0) {
            draft_.ai_save_history = false;
            SendMessageW(GetDlgItem(h, IDC_AI_SAVE_HISTORY), BM_SETCHECK, BST_UNCHECKED, 0);
        }
        AiModels::Registry::instance().syncToConfig(draft_);
        AiModels::ensureActiveSelectionValid(draft_);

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

        // Tab 4: Search & Rules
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

        draft_.slash_presets.clear();
        std::wstringstream ss(getEditText(GetDlgItem(h, IDC_SLASH_PRESETS)));
        while (std::getline(ss, line)) {
            line = AppConfig::trim(line);
            size_t eq = line.find(L'=');
            if (eq != std::wstring::npos) {
                std::wstring trig = AppConfig::trim(line.substr(0, eq));
                if (!trig.empty() && trig.front() == L'/') trig.erase(0, 1);
                std::wstring rhs = AppConfig::trim(line.substr(eq + 1));
                size_t pipe = rhs.find(L'|');
                std::wstring lbl = (pipe != std::wstring::npos) ? AppConfig::trim(rhs.substr(0, pipe)) : trig;
                std::wstring instr = (pipe != std::wstring::npos) ? AppConfig::trim(rhs.substr(pipe + 1)) : rhs;
                if (!trig.empty() && !instr.empty()) {
                    draft_.slash_presets.push_back({ trig, lbl.empty() ? trig : lbl, instr });
                }
            }
        }

        draft_.ini_path   = cfg->ini_path;
        draft_.hidden_ids = cfg->hidden_ids;
        draft_.url_habits = cfg->url_habits;
        draft_.frecency   = cfg->frecency;

        std::wstring saveErr;
        if (!draft_.save(&saveErr)) {
            setStatus(h, saveErr.empty() ? L"Failed to save config.ini. Previous settings preserved." : saveErr);
            return;
        }
        *cfg = draft_;
        initThemeResources();

        BOOL dark = cfg->isLightTheme() ? FALSE : TRUE;
        DwmSetWindowAttribute(h, 20, &dark, sizeof(dark));

        if (ctx_->reload_config) ctx_->reload_config();
        PostMessageW(ctx_->main_hwnd, WM_APP + 2, 0, 0);
        if (active_tab_ == 2) syncAiControls(h);
        setStatus(h, L"Saved to config.ini & applied!");

        if (keyUpdated) {
            models_loaded_once_ = false;
            refreshProviderModels(h, curP);
        }
    }

    // ==================== DOUBLE-BUFFERED CARD-BASED PAINT ====================
    void paintWindow(HWND h, HDC hdc) {
        RECT rc;
        GetClientRect(h, &rc);
        int w = rc.right - rc.left;
        int hh = rc.bottom - rc.top;
        if (w <= 0 || hh <= 0) return;

        HDC memDC = ensureDlgBuffer(hdc, w, hh);
        {
            Gdiplus::Graphics g(memDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            bool light = draft_.isLightTheme();
            COLORREF bg = draft_.bg_color;
            COLORREF side = shadeColor(bg, light ? -8 : -6);
            COLORREF card = cardColor();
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
            Gdiplus::Font titleF(&fam, 16.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font navF(&fam, 13.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font headF(&fam, 18.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font cardHeadF(&fam, 11.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font statF(&fam, 12.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

            Gdiplus::SolidBrush fgBr(Gdiplus::Color(255, GetRValue(fg), GetGValue(fg), GetBValue(fg)));
            Gdiplus::SolidBrush mutBr(Gdiplus::Color(255, GetRValue(mut), GetGValue(mut), GetBValue(mut)));
            Gdiplus::SolidBrush accBr(Gdiplus::Color(255, GetRValue(acc), GetGValue(acc), GetBValue(acc)));

            g.DrawString(L"QuickPalette", -1, &titleF, Gdiplus::PointF(20.0f, 18.0f), &fgBr);

            static const wchar_t* tabs[NUM_TABS] = {
                L"General", L"Appearance", L"NVIDIA AI", L"Quick-Dock", L"Search & Rules"
            };
            static const LineIcons::IconKind tabIcons[NUM_TABS] = {
                LineIcons::IconKind::Gear,
                LineIcons::IconKind::Sliders,
                LineIcons::IconKind::Sparkles,
                LineIcons::IconKind::App,
                LineIcons::IconKind::Folder
            };

            for (int i = 0; i < NUM_TABS; ++i) {
                float y = 66.0f + i * 44.0f;
                nav_rects_[i] = { 12, (LONG)y, SIDEBAR_W - 12, (LONG)(y + 36) };
                bool sel = (i == active_tab_);
                if (sel) {
                    Gdiplus::GraphicsPath p;
                    addRoundedRect(p, 12.0f, y, (float)(SIDEBAR_W - 24), 36.0f, 8.0f);
                    Gdiplus::SolidBrush selBr(Gdiplus::Color(45, GetRValue(acc), GetGValue(acc), GetBValue(acc)));
                    Gdiplus::Pen selPen(Gdiplus::Color(85, GetRValue(acc), GetGValue(acc), GetBValue(acc)), 1.0f);
                    g.FillPath(&selBr, &p);
                    g.DrawPath(&selPen, &p);
                }
                LineIcons::draw(g, tabIcons[i], 22.0f, y + 10.5f, 15.0f,
                    sel ? Gdiplus::Color(255, GetRValue(acc), GetGValue(acc), GetBValue(acc))
                        : Gdiplus::Color(200, GetRValue(mut), GetGValue(mut), GetBValue(mut)), 1.45f);
                g.DrawString(tabs[i], -1, &navF, Gdiplus::PointF(44.0f, y + 8.5f), sel ? &fgBr : &mutBr);
            }

            int cx = SIDEBAR_W + 22;
            int cw = w - SIDEBAR_W - 44;
            g.DrawString(tabs[active_tab_], -1, &headF, Gdiplus::PointF((float)cx, 15.0f), &fgBr);

            auto drawCard = [&](int y, int ch, const wchar_t* label) {
                Gdiplus::GraphicsPath cp;
                addRoundedRect(cp, (float)cx, (float)y, (float)cw, (float)ch, 10.0f);
                Gdiplus::SolidBrush cBg(Gdiplus::Color(255, GetRValue(card), GetGValue(card), GetBValue(card)));
                Gdiplus::Pen cPen(Gdiplus::Color(light ? 28 : 26, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                g.FillPath(&cBg, &cp);
                g.DrawPath(&cPen, &cp);
                g.DrawString(label, -1, &cardHeadF, Gdiplus::PointF((float)(cx + 14), (float)(y + 9)), &accBr);
            };

            if (active_tab_ == 0) {
                drawCard(52, 156, L"LAUNCH & SHORTCUT");
                drawCard(220, 144, L"MOTION & ANIMATIONS");
                drawCard(376, 104, L"STORAGE MODE");
            } else if (active_tab_ == 1) {
                drawCard(52, 134, L"THEMES & COLORS");
                drawCard(194, 246, L"WINDOW & LAYOUT");
                drawCard(448, 120, L"ICONS");

                int ix = cx + 14;
                COLORREF cBg = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_BGCOLOR)), bg);
                COLORREF cAc = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_ACCENT)), acc);
                COLORREF cTx = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_TXTCOLOR)), fg);
                auto drawSw = [&](int sx, COLORREF c) {
                    Gdiplus::SolidBrush sb(Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c)));
                    g.FillRectangle(&sb, sx, 174, 78, 4);
                };
                drawSw(ix + 28, cBg);
                drawSw(ix + 174, cAc);
                drawSw(ix + 328, cTx);
            } else if (active_tab_ == 2) {
                if (manage_models_view_) {
                    drawCard(52, 504, L"MANAGE ENABLED MODELS");
                } else {
                    drawCard(52, 280, L"NVIDIA NIM — API KEY, MODEL & REASONING");
                    drawCard(342, 228, L"MARKDOWN PREVIEW, CHAT DISPLAY & HISTORY");
                }
            } else if (active_tab_ == 3) {
                drawCard(52, 504, L"QUICK-DOCK BAR");
            } else if (active_tab_ == 4) {
                drawCard(52, 116, L"INDEXED FOLDERS");
                drawCard(176, 122, L"WEB BANGS (trigger=Label|https://...{q})");
                drawCard(306, 116, L"CUSTOM COMMANDS (Name=executable or command)");
                drawCard(430, 140, L"AI /SLASH PRESETS (trigger=Label|Instruction)");
            }

            if (!status_msg_.empty()) {
                Gdiplus::StringFormat stSf;
                stSf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                stSf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
                g.DrawString(status_msg_.c_str(), -1, &statF,
                    Gdiplus::RectF((float)(SIDEBAR_W + 18), (float)(hh - FOOTER_H + 19),
                        std::max(100.0f, (float)(w - SIDEBAR_W - 470)), 22.0f), &stSf, &accBr);
            }
        }
        BitBlt(hdc, 0, 0, w, hh, memDC, 0, 0, SRCCOPY);
    }

    bool isToggleActive(UINT id) const {
        switch (id) {
        case IDC_ICON_ORIGINAL: return draft_.icon_mode == 2;
        case IDC_ICON_BRAND:    return draft_.icon_mode == 0;
        case IDC_ICON_GENERIC:  return draft_.icon_mode == 1;
        case IDC_ICON_HIDDEN:   return draft_.icon_mode == 3;

        default: return false;
        }
    }

    void drawManageModelItem(LPDRAWITEMSTRUCT dis) {
        if ((int)dis->itemID < 0 || dis->itemID >= manage_model_items_.size()) return;
        RECT r = dis->rcItem;
        int bw = r.right - r.left;
        int bh = r.bottom - r.top;
        if (bw <= 0 || bh <= 0) return;

        int p = AI_PROVIDER_NVIDIA;
        const std::wstring& modelId = manage_model_items_[dis->itemID];
        bool enabled = !draft_.isModelDisabled(p, modelId);
        bool isPrimary = enabled && (AiModels::lowerCopy(modelId) == AiModels::lowerCopy(draft_.providerModel(p)));
        bool isVis = AiModels::isVisionModel(p, modelId);

        HDC memDC = CreateCompatibleDC(dis->hDC);
        HBITMAP memBmp = CreateCompatibleBitmap(dis->hDC, bw, bh);
        HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, memBmp);

        {
            Gdiplus::Graphics g(memDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            bool light = draft_.isLightTheme();
            COLORREF inputBg = shadeColor(draft_.bg_color, light ? -12 : 18);
            COLORREF rowBg = (dis->itemID % 2 == 1) ? shadeColor(inputBg, light ? -4 : 5) : inputBg;
            COLORREF acc = draft_.accent_color;
            COLORREF fg = draft_.effectiveTextColor();
            COLORREF mut = draft_.effectiveMutedColor();

            Gdiplus::SolidBrush bgBr(Gdiplus::Color(255, GetRValue(rowBg), GetGValue(rowBg), GetBValue(rowBg)));
            g.FillRectangle(&bgBr, 0, 0, bw, bh);

            float cbX = 12.0f, cbY = ((float)bh - 16.0f) * 0.5f;
            Gdiplus::GraphicsPath cbPath;
            addRoundedRect(cbPath, cbX, cbY, 16.0f, 16.0f, 4.0f);
            if (enabled) {
                Gdiplus::SolidBrush cbFill(Gdiplus::Color(235, GetRValue(acc), GetGValue(acc), GetBValue(acc)));
                g.FillPath(&cbFill, &cbPath);
                Gdiplus::Pen chkPen(ShellUtils::isLightColor(acc) ? Gdiplus::Color(255, 18, 20, 26) : Gdiplus::Color(255, 250, 252, 255), 1.9f);
                chkPen.SetStartCap(Gdiplus::LineCapRound);
                chkPen.SetEndCap(Gdiplus::LineCapRound);
                g.DrawLine(&chkPen, cbX + 3.6f, cbY + 8.3f, cbX + 6.7f, cbY + 11.4f);
                g.DrawLine(&chkPen, cbX + 6.7f, cbY + 11.4f, cbX + 12.6f, cbY + 5.0f);
            } else {
                Gdiplus::Pen cbBorder(Gdiplus::Color(135, GetRValue(mut), GetGValue(mut), GetBValue(mut)), 1.3f);
                g.DrawPath(&cbBorder, &cbPath);
            }

            float rightCursor = (float)bw - 10.0f;
            Gdiplus::FontFamily uiFam(L"Segoe UI");
            Gdiplus::StringFormat csf;
            csf.SetAlignment(Gdiplus::StringAlignmentCenter);
            csf.SetLineAlignment(Gdiplus::StringAlignmentCenter);

            auto drawTag = [&](const wchar_t* txt, float tagW, COLORREF col, bool bold) {
                rightCursor -= tagW;
                float py = ((float)bh - 18.0f) * 0.5f;
                Gdiplus::GraphicsPath pPath;
                addRoundedRect(pPath, rightCursor, py, tagW, 18.0f, 5.0f);
                Gdiplus::SolidBrush pFill(Gdiplus::Color(44, GetRValue(col), GetGValue(col), GetBValue(col)));
                Gdiplus::Pen pPen(Gdiplus::Color(135, GetRValue(col), GetGValue(col), GetBValue(col)), 1.0f);
                g.FillPath(&pFill, &pPath);
                g.DrawPath(&pPen, &pPath);
                Gdiplus::Font bFont(&uiFam, 10.0f, bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                Gdiplus::SolidBrush bBr(Gdiplus::Color(245, GetRValue(col), GetGValue(col), GetBValue(col)));
                g.DrawString(txt, -1, &bFont, Gdiplus::RectF(rightCursor, py, tagW, 18.0f), &csf, &bBr);
                rightCursor -= 6.0f;
            };

            if (isPrimary) drawTag(L"PRIMARY", 60.0f, acc, true);
            if (isVis)     drawTag(L"VISION", 52.0f, RGB(52, 211, 153), true);

            Gdiplus::FontFamily monoFam(L"Consolas");
            Gdiplus::Font mFont(&monoFam, 12.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::SolidBrush txtBr(enabled
                ? Gdiplus::Color(255, GetRValue(fg), GetGValue(fg), GetBValue(fg))
                : Gdiplus::Color(150, GetRValue(mut), GetGValue(mut), GetBValue(mut)));
            Gdiplus::StringFormat sf;
            sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
            sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
            g.DrawString(modelId.c_str(), -1, &mFont,
                Gdiplus::RectF(38.0f, 0.0f, std::max(80.0f, rightCursor - 42.0f), (float)bh), &sf, &txtBr);
        }

        BitBlt(dis->hDC, r.left, r.top, bw, bh, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
    }

    void drawOwnerButton(LPDRAWITEMSTRUCT dis) {
        RECT r = dis->rcItem;
        int bw = r.right - r.left;
        int bh = r.bottom - r.top;
        if (bw <= 0 || bh <= 0) return;

        HDC memDC = CreateCompatibleDC(dis->hDC);
        HBITMAP memBmp = CreateCompatibleBitmap(dis->hDC, bw, bh);
        HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, memBmp);

        {
            Gdiplus::Graphics g(memDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            bool light = draft_.isLightTheme();
            bool isFooter = (dis->CtlID == IDC_SAVE || dis->CtlID == IDC_OPEN_INI || dis->CtlID == IDC_RESET);
            COLORREF outerBg = isFooter ? draft_.bg_color : cardColor();
            COLORREF acc = draft_.accent_color;
            COLORREF fg = draft_.effectiveTextColor();

            Gdiplus::SolidBrush outerBr(Gdiplus::Color(255, GetRValue(outerBg), GetGValue(outerBg), GetBValue(outerBg)));
            g.FillRectangle(&outerBr, 0, 0, bw, bh);

            if (dis->CtlID >= IDC_THEME_BASE && dis->CtlID < IDC_THEME_BASE + 8) {
                int tIdx = (int)(dis->CtlID - IDC_THEME_BASE);
                const auto& t = AppConfig::getBuiltInThemes()[tIdx];
                bool active = (draft_.bg_color == t.bg_color && draft_.accent_color == t.accent_color);

                Gdiplus::GraphicsPath path;
                addRoundedRect(path, 1.0f, 1.0f, (float)(bw - 2), (float)(bh - 2), 7.0f);
                Gdiplus::SolidBrush fillBr(Gdiplus::Color(255, GetRValue(t.bg_color), GetGValue(t.bg_color), GetBValue(t.bg_color)));
                g.FillPath(&fillBr, &path);

                Gdiplus::Pen borderPen(active
                    ? Gdiplus::Color(235, GetRValue(t.accent_color), GetGValue(t.accent_color), GetBValue(t.accent_color))
                    : Gdiplus::Color(60, 140, 145, 160), active ? 1.8f : 1.0f);
                g.DrawPath(&borderPen, &path);

                Gdiplus::SolidBrush dotBr(Gdiplus::Color(255, GetRValue(t.accent_color), GetGValue(t.accent_color), GetBValue(t.accent_color)));
                g.FillEllipse(&dotBr, 10.0f, (float)bh * 0.5f - 4.5f, 9.0f, 9.0f);

                bool tLight = ShellUtils::isLightColor(t.bg_color);
                Gdiplus::SolidBrush txtBr(tLight ? Gdiplus::Color(255, 24, 26, 32) : Gdiplus::Color(255, 238, 242, 248));
                Gdiplus::FontFamily fam(L"Segoe UI");
                Gdiplus::Font f(&fam, 12.0f, active ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                Gdiplus::StringFormat sf;
                sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                g.DrawString(t.name, -1, &f, Gdiplus::RectF(24.0f, 0.0f, (float)(bw - 28), (float)bh), &sf, &txtBr);
            } else {
                bool primary = (dis->CtlID == IDC_SAVE);
                bool activeToggle = isToggleActive(dis->CtlID);
                bool pressed = (dis->itemState & ODS_SELECTED) != 0;

                Gdiplus::GraphicsPath path;
                addRoundedRect(path, 1.0f, 1.0f, (float)(bw - 2), (float)(bh - 2), 7.0f);

                if (primary) {
                    COLORREF fill = shadeColor(acc, pressed ? -25 : 0);
                    Gdiplus::SolidBrush fillBr(Gdiplus::Color(255, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
                    g.FillPath(&fillBr, &path);
                } else if (activeToggle) {
                    Gdiplus::SolidBrush fillBr(Gdiplus::Color(light ? 42 : 55, GetRValue(acc), GetGValue(acc), GetBValue(acc)));
                    g.FillPath(&fillBr, &path);
                    Gdiplus::Pen borderPen(Gdiplus::Color(175, GetRValue(acc), GetGValue(acc), GetBValue(acc)), 1.2f);
                    g.DrawPath(&borderPen, &path);
                } else {
                    COLORREF fill = shadeColor(outerBg, light ? (pressed ? -18 : -8) : (pressed ? 24 : 12));
                    Gdiplus::SolidBrush fillBr(Gdiplus::Color(255, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
                    g.FillPath(&fillBr, &path);
                    Gdiplus::Pen borderPen(Gdiplus::Color(light ? 35 : 44, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                    g.DrawPath(&borderPen, &path);
                }

                wchar_t text[128]{};
                GetWindowTextW(dis->hwndItem, text, 128);
                Gdiplus::FontFamily fam(L"Segoe UI");
                Gdiplus::Font f(&fam, 12.0f, (primary || activeToggle) ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                Gdiplus::StringFormat sf;
                sf.SetAlignment(Gdiplus::StringAlignmentCenter);
                sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                Gdiplus::SolidBrush txtBr(primary
                    ? (ShellUtils::isLightColor(acc) ? Gdiplus::Color(255, 16, 18, 24) : Gdiplus::Color(255, 250, 252, 255))
                    : Gdiplus::Color(255, GetRValue(fg), GetGValue(fg), GetBValue(fg)));
                g.DrawString(text, -1, &f, Gdiplus::RectF(0.0f, 0.0f, (float)bw, (float)bh), &sf, &txtBr);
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

        case WM_TEXIFY_STATUS:
            self->updateTexifyControls(h);
            if (wp == 1) self->setStatus(h, L"Texify OCR model ready (0 MB idle RAM)!");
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
            bool previewTab = (self->active_tab_ == 1);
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
            SetBkColor(hdc, self->cardColor());
            return (LRESULT)self->br_surface_;
        }

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            HDC hdc = (HDC)wp;
            SetTextColor(hdc, self->draft_.effectiveTextColor());
            SetBkColor(hdc, shadeColor(self->draft_.bg_color, self->draft_.isLightTheme() ? -12 : 18));
            return (LRESULT)self->br_input_;
        }

        case WM_MEASUREITEM: {
            auto* mis = reinterpret_cast<LPMEASUREITEMSTRUCT>(lp);
            if (mis && mis->CtlID == IDC_MGR_LIST) {
                mis->itemHeight = 30;
                return TRUE;
            }
            break;
        }

        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<LPDRAWITEMSTRUCT>(lp);
            if (dis && dis->CtlID == IDC_MGR_LIST) self->drawManageModelItem(dis);
            else if (dis) self->drawOwnerButton(dis);
            return TRUE;
        }

        case WM_LBUTTONDOWN: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            for (int i = 0; i < NUM_TABS; ++i) {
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

            if ((id == IDC_FONT_FAMILY || id == IDC_SEARCH_POS || id == IDC_SEL_STYLE ||
                 id == IDC_CARET_STYLE || id == IDC_BORDER_STYLE || id == IDC_PAD_MODE) &&
                code == CBN_SELCHANGE && self->active_tab_ == 1) {
                self->showLivePreview(h, 1400);
                return 0;
            }

            if ((id == IDC_BGCOLOR || id == IDC_ACCENT || id == IDC_TXTCOLOR) && code == EN_CHANGE && self->active_tab_ == 1) {
                self->showLivePreview(h, 1400);
                RECT swRc{ SIDEBAR_W + 22, 180, WIN_W - 22, 188 };
                InvalidateRect(h, &swRc, FALSE);
                return 0;
            }

            switch (id) {
            case IDC_SHOW_PREVIEW:
                self->showLivePreview(h, 2500);
                break;

            case IDC_BLUR:
            case IDC_CUSTOM_TXT_CHK:
            case IDC_CAT_GROUP:
            case IDC_SHOW_SUBTITLES:
            case IDC_SHOW_TYPELABELS:
            case IDC_SHOW_QUICKNUMS:
            case IDC_SHOW_GEAR:
            case IDC_ICON_FOLLOW_THEME:
                if (self->active_tab_ == 1) self->showLivePreview(h, 1200);
                break;

            case IDC_ICON_ORIGINAL: self->draft_.icon_mode = 2; self->repaintButtons(h, { IDC_ICON_ORIGINAL, IDC_ICON_BRAND, IDC_ICON_GENERIC, IDC_ICON_HIDDEN }); self->showLivePreview(h, 1200); break;
            case IDC_ICON_BRAND:    self->draft_.icon_mode = 0; self->repaintButtons(h, { IDC_ICON_ORIGINAL, IDC_ICON_BRAND, IDC_ICON_GENERIC, IDC_ICON_HIDDEN }); self->showLivePreview(h, 1200); break;
            case IDC_ICON_GENERIC:  self->draft_.icon_mode = 1; self->repaintButtons(h, { IDC_ICON_ORIGINAL, IDC_ICON_BRAND, IDC_ICON_GENERIC, IDC_ICON_HIDDEN }); self->showLivePreview(h, 1200); break;
            case IDC_ICON_HIDDEN:   self->draft_.icon_mode = 3; self->repaintButtons(h, { IDC_ICON_ORIGINAL, IDC_ICON_BRAND, IDC_ICON_GENERIC, IDC_ICON_HIDDEN }); self->showLivePreview(h, 1200); break;

            case IDC_ICON_CLEAR_BTN:
                LineIcons::AppIconCache::instance().clearAll();
                self->draft_.icon_presets.clear();
                self->ctx_->config->icon_presets.clear();
                self->ctx_->config->save();
                self->setStatus(h, L"Icon cache cleared. Icons will regenerate fresh on next search.");
                break;

            case IDC_OPEN_DATA_DIR:
                ShellExecuteW(nullptr, L"open", AppConfig::getDataDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                break;

            // Tab 2: NVIDIA AI
            case IDC_AI_SAVE_HISTORY: {
                bool on = (SendMessageW(GetDlgItem(h, IDC_AI_SAVE_HISTORY), BM_GETCHECK, 0, 0) == BST_CHECKED);
                self->draft_.ai_save_history = on;
                HWND hEd = GetDlgItem(h, IDC_AI_MAX_HISTORY);
                if (hEd) {
                    EnableWindow(hEd, on ? TRUE : FALSE);
                    if (on && _wtoi(getEditText(hEd).c_str()) <= 0) {
                        SetWindowTextW(hEd, L"20");
                        self->draft_.ai_max_history_chats = 20;
                    }
                }
                break;
            }

            case IDC_AI_FALLBACK_BANG:
            case IDC_AI_MAX_FAILOVER: {
                if (!self->syncing_ai_ui_ && code == CBN_SELCHANGE) {
                    self->syncDraftFromControls(h);
                }
                break;
            }
            case IDC_AI_MODEL: {
                if (code == CBN_SELCHANGE && !self->syncing_ai_ui_) {
                    int p = AI_PROVIDER_NVIDIA;
                    HWND mCombo = GetDlgItem(h, IDC_AI_MODEL);
                    int sel = mCombo ? (int)SendMessageW(mCombo, CB_GETCURSEL, 0, 0) : -1;
                    if (sel >= 0) {
                        wchar_t buf[256]{};
                        if (SendMessageW(mCombo, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)buf) != CB_ERR) {
                            std::wstring cand = AppConfig::trim(buf);
                            if (!cand.empty() && cand.front() != L'(') {
                                self->draft_.setProviderModel(p, cand);
                                self->syncThinkingComboForModel(h, cand);
                            }
                        }
                    }
                }
                break;
            }

            case IDC_CLEAR_KEY: {
                int p = AI_PROVIDER_NVIDIA;
                const auto& pi = AiModels::providerInfo(p);
                self->draft_.setProviderApiKey(p, L"");
                self->draft_.providerFetched(p).clear();
                SetWindowTextW(GetDlgItem(h, IDC_API_KEY), L"");
                AiModels::Registry::instance().clearProvider(p);
                AppConfig tmpCfg = *self->ctx_->config;
                tmpCfg.setProviderApiKey(p, L"");
                tmpCfg.providerFetched(p).clear();
                AiModels::ensureActiveSelectionValid(tmpCfg);
                std::wstring clearErr;
                if (!tmpCfg.save(&clearErr)) {
                    self->setStatus(h, clearErr.empty() ? L"Failed to update config.ini." : clearErr);
                    break;
                }
                *self->ctx_->config = std::move(tmpCfg);
                self->models_loaded_once_ = false;
                self->syncAiControls(h);
                self->setStatus(h, L"Cleared saved " + std::wstring(pi.display_name) + L" API key.");
                break;
            }

            case IDC_REFRESH_MODELS:
                self->refreshProviderModels(h, AI_PROVIDER_NVIDIA);
                break;

            case IDC_AI_TEXIFY_BTN:
                self->handleTexifyButton(h);
                break;

            case IDC_MANAGE_MODELS:
                self->manage_models_view_ = true;
                self->syncAiControls(h);
                break;

            case IDC_MGR_BACK:
                self->manage_models_view_ = false;
                self->syncAiControls(h);
                break;

            case IDC_MGR_CUSTOM_ADD: {
                int p = AI_PROVIDER_NVIDIA;
                std::wstring customId = AppConfig::trim(getEditText(GetDlgItem(h, IDC_MGR_CUSTOM_EDIT)));
                if (customId.empty()) {
                    self->setStatus(h, L"Enter a model ID first.");
                } else if (self->draft_.addCustomModel(p, customId)) {
                    SetWindowTextW(GetDlgItem(h, IDC_MGR_CUSTOM_EDIT), L"");
                    self->refreshManageModelsList(h, true);
                    self->setStatus(h, L"Added " + customId + L". Click Save & Apply to persist.");
                }
                break;
            }

            case IDC_MGR_ENABLE_ALL: {
                int p = AI_PROVIDER_NVIDIA;
                int enabledCnt = 0;
                for (const auto& item : self->manage_model_items_) {
                    if (!self->draft_.isModelDisabled(p, item)) enabledCnt++;
                }
                bool disableAll = (!self->manage_model_items_.empty() && enabledCnt == (int)self->manage_model_items_.size());
                for (const auto& item : self->manage_model_items_) {
                    self->draft_.setModelDisabled(p, item, disableAll);
                }
                self->refreshManageModelsList(h, false);
                self->setStatus(h, disableAll ? L"Disabled all models for this provider. Click Save & Apply." : L"Enabled all models for this provider. Click Save & Apply.");
                break;
            }

            case IDC_MGR_ONLY_PRIMARY: {
                int p = AI_PROVIDER_NVIDIA;
                if (!self->manage_model_items_.empty()) {
                    AiModels::ensureActiveSelectionValid(self->draft_);
                    std::wstring prim = self->draft_.providerModel(p);
                    for (const auto& item : self->manage_model_items_) {
                        bool isP = (AiModels::lowerCopy(item) == AiModels::lowerCopy(prim));
                        self->draft_.setModelDisabled(p, item, !isP);
                    }
                }
                self->refreshManageModelsList(h, false);
                self->setStatus(h, L"Kept only active model enabled. Click Save & Apply.");
                break;
            }

            case IDC_MGR_LIST: {
                if (code == LBN_SELCHANGE) {
                    int p = AI_PROVIDER_NVIDIA;
                    HWND lb = GetDlgItem(h, IDC_MGR_LIST);
                    int sel = lb ? (int)SendMessageW(lb, LB_GETCURSEL, 0, 0) : -1;
                    if (sel >= 0 && sel < (int)self->manage_model_items_.size()) {
                        std::wstring m = self->manage_model_items_[sel];
                        bool currentlyDisabled = self->draft_.isModelDisabled(p, m);
                        self->draft_.setModelDisabled(p, m, !currentlyDisabled);
                        AiModels::ensureActiveSelectionValid(self->draft_);
                        self->refreshManageModelsList(h, false);
                        self->setStatus(h, (currentlyDisabled ? L"Enabled " : L"Disabled ") + m + L". Click Save & Apply.");
                    }
                }
                break;
            }

            case IDC_OPEN_HISTORY: {
                std::wstring histPath = getHistoryPath();
                std::filesystem::path hp(histPath);
                std::error_code ec;
                if (!std::filesystem::exists(hp, ec)) {
                    if (hp.has_parent_path()) std::filesystem::create_directories(hp.parent_path(), ec);
                    std::ofstream createF(hp, std::ios::app);
                }
                ShellExecuteW(nullptr, L"open", L"notepad.exe", histPath.c_str(), nullptr, SW_SHOWNORMAL);
                break;
            }

            case IDC_CLEAR_HISTORY: {
                std::filesystem::path hp(getHistoryPath());
                std::ofstream clearF(hp, std::ios::trunc);
                std::error_code ec;
                std::filesystem::remove(std::filesystem::path(getSessionsPath()), ec);
                std::filesystem::remove_all(std::filesystem::path(getAiImagesDirPath()), ec);
                if (self->ctx_->reload_config) self->ctx_->reload_config();
                self->setStatus(h, L"AI chat history & saved images cleared.");
                break;
            }

            // Tab 3: Quick-Dock
            case IDC_DOCK_ADD_BTN: {
                static const wchar_t* kPresetLines[] = {
                    L"Ask AI|internal:ask",
                    L"Files|internal:files",
                    L"Calculator|calc.exe",
                    L"Settings|internal:settings",
                    L"Lock PC|internal:lock",
                    L"Sleep PC|internal:sleep",
                    L"Hibernate PC|internal:hibernate",
                    L"Terminal|wt.exe",
                    L"Edge|msedge.exe"
                };
                int sel = getComboIdx(h, IDC_DOCK_PRESET, 0);
                if (sel >= 0 && sel < (int)(sizeof(kPresetLines) / sizeof(kPresetLines[0]))) {
                    self->appendDockLine(h, kPresetLines[sel]);
                }
                break;
            }

            case IDC_DOCK_RESET: {
                self->draft_.setDefaultDock();
                std::wstring txt;
                for (const auto& d : self->draft_.dock_items) txt += d.label + L"|" + d.action + L"\r\n";
                SetWindowTextW(GetDlgItem(h, IDC_DOCK_EDIT), txt.c_str());
                break;
            }

            case IDC_ADD_FOLDER:
                self->browseAndAddFolder(h);
                break;

            case IDC_UNHIDE:
                self->ctx_->config->hidden_ids.clear();
                self->draft_.hidden_ids.clear();
                self->ctx_->config->save();
                self->setStatus(h, L"All hidden items restored.");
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
                PostMessageW(self->ctx_->main_hwnd, WM_APP + 2, 0, 0);
                DestroyWindow(h);
                self->openWindow();
                break;
            }
            return 0;
        }

        case WM_DESTROY:
            if (self->dlg_alive_) self->dlg_alive_->store(false);
            if (self->texify_cancel_) self->texify_cancel_->store(true, std::memory_order_relaxed);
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
