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

    // Double-buffer for zero-flicker settings painting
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

    // 5 clean, practical tabs: 0=General, 1=Appearance, 2=AI, 3=Clipboard & Dock, 4=Search & Rules
    int active_tab_ = 0;
    std::wstring pending_keys_[3];
    bool syncing_ai_ui_ = false;
    bool ai_manage_models_mode_ = false;
    int ui_shown_provider_ = 0;
    std::vector<std::wstring> manage_model_items_;
    std::wstring status_msg_;
    AppConfig draft_;

    // Live model dropdown fetch state (Gemini + Groq)
    std::shared_ptr<std::atomic<bool>> dlg_alive_;
    std::mutex models_mtx_;
    std::vector<std::wstring> fetched_gemini_models_;
    std::vector<std::wstring> fetched_groq_models_;
    std::vector<std::wstring> fetched_nvidia_models_;
    std::wstring fetched_model_status_;
    bool models_loaded_once_ = false;
    bool models_loading_ = false;

    static constexpr int WIN_W = 920;
    static constexpr int WIN_H = 680;
    static constexpr int SIDEBAR_W = 186;
    static constexpr int FOOTER_H = 56;
    static constexpr int NUM_TABS = 5;
    static constexpr UINT_PTR TIMER_PREVIEW_HIDE = 10;
    static constexpr UINT WM_MODELS_LOADED = WM_APP + 20;
    bool is_dragging_slider_ = false;

    enum {
        // Tab 0: General
        IDC_HOTKEY = 401,
        IDC_MAXRES,
        IDC_WIN_KEY,
        IDC_STARTUP,
        IDC_UNHIDE,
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

        // Tab 2: AI (Redesigned single-provider focus — zero clutter)
        IDC_PROV_GEMINI = 520,
        IDC_PROV_GROQ,
        IDC_PROV_NVIDIA,
        IDC_AI_FAILOVER,
        IDC_MANAGE_MODELS,
        IDC_REFRESH_MODELS,
        IDC_MGR_SUBTITLE,
        IDC_MGR_LIST,
        IDC_MGR_ENABLE_ALL,
        IDC_MGR_ONLY_PRIMARY,
        IDC_MGR_BACK,
        IDC_AI_KEY_LABEL,
        IDC_API_KEY,
        IDC_CLEAR_KEY,
        IDC_AI_MODEL_LABEL,
        IDC_AI_MODEL,
        IDC_AI_THINKING,
        IDC_MODEL_STATUS,
        IDC_GROQ_SEARCH,
        IDC_GROQ_CODE,
        IDC_GROQ_SHOW_THINK,
        IDC_USAGE_STATUS,
        IDC_RESET_USAGE,
        IDC_AI_INPUT_POS,
        IDC_CHAT_STYLE,
        IDC_CHAT_SPACING,
        IDC_CHAT_SCROLLBAR,
        IDC_SLD_CHATH,
        IDC_VAL_CHATH,
        IDC_CHAT_SHOW_MODEL,
        IDC_OPEN_HISTORY,
        IDC_CLEAR_HISTORY,

        // Tab 3: Clipboard & Dock
        IDC_CB_ENABLE = 580,
        IDC_CB_PERSIST,
        IDC_CB_MAX,
        IDC_CB_CLEAR,
        IDC_DOCK_ENABLE,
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

    // ==================== LIVE MODEL FETCHING (GEMINI + GROQ) ====================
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

    static std::string toLowerAscii(std::string s) {
        for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return s;
    }

    static std::vector<std::wstring> parseGeminiModels(const std::string& json) {
        std::vector<std::pair<int, std::wstring>> ranked;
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
                    std::string idUtf8 = rawName.substr(7);
                    std::string low = toLowerAscii(idUtf8);
                    bool excluded = (low.find("image") != std::string::npos || low.find("tts") != std::string::npos ||
                                     low.find("audio") != std::string::npos || low.find("embedding") != std::string::npos ||
                                     low.find("imagen") != std::string::npos || low.find("veo") != std::string::npos ||
                                     low.find("aqa") != std::string::npos || low.find("robotics") != std::string::npos);
                    if (!excluded) {
                        std::wstring id = AppConfig::fromUtf8(idUtf8);
                        if (!id.empty() && seen.insert(id).second) {
                            int sc = 10;
                            if (low.find("4-hydrogen") != std::string::npos) sc = 400;
                            else if (low.find("3.8-flash") != std::string::npos) sc = 360;
                            else if (low.find("3.5-flash-lite") != std::string::npos) sc = 340;
                            else if (low.find("3.1-flash-lite") != std::string::npos) sc = 320;
                            else if (low.find("gemini-4") != std::string::npos) sc = 300;
                            else if (low.find("flash-lite") != std::string::npos) sc = 260;
                            else if (low.find("flash") != std::string::npos) sc = 240;
                            else if (low.find("gemma-4") != std::string::npos) sc = 180;
                            else if (low.rfind("gemini-", 0) == 0) sc = 140;
                            ranked.push_back({ sc, id });
                        }
                    }
                }
            }
            pos = q2 + 1;
        }
        std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        std::vector<std::wstring> out;
        out.reserve(ranked.size());
        for (auto& item : ranked) out.push_back(std::move(item.second));
        return out;
    }

    static std::vector<std::wstring> parseGroqModels(const std::string& json) {
        std::vector<std::pair<int, std::wstring>> ranked;
        std::set<std::wstring> seen;
        size_t dataPos = json.find("\"data\"");
        if (dataPos == std::string::npos) return {};
        size_t arrStart = json.find('[', dataPos);
        if (arrStart == std::string::npos) return {};

        size_t pos = arrStart + 1;
        while (pos < json.size()) {
            while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\n' || json[pos] == '\r' || json[pos] == '\t' || json[pos] == ','))
                pos++;
            if (pos >= json.size() || json[pos] == ']') break;
            if (json[pos] != '{') { pos++; continue; }

            size_t objStart = pos;
            int depth = 0;
            bool inStr = false;
            while (pos < json.size()) {
                char c = json[pos++];
                if (inStr) {
                    if (c == '\\' && pos < json.size()) pos++;
                    else if (c == '"') inStr = false;
                } else {
                    if (c == '"') inStr = true;
                    else if (c == '{') depth++;
                    else if (c == '}') { depth--; if (depth == 0) break; }
                }
            }

            std::string obj = json.substr(objStart, pos - objStart);
            if (obj.find("\"active\":false") != std::string::npos || obj.find("\"active\": false") != std::string::npos)
                continue;

            size_t idKey = obj.find("\"id\"");
            if (idKey == std::string::npos) continue;
            size_t colon = obj.find(':', idKey + 4);
            if (colon == std::string::npos) continue;
            size_t q1 = obj.find('"', colon + 1);
            if (q1 == std::string::npos) continue;
            size_t q2 = obj.find('"', q1 + 1);
            if (q2 == std::string::npos) continue;

            std::string idUtf8 = obj.substr(q1 + 1, q2 - q1 - 1);
            std::string low = toLowerAscii(idUtf8);
            static const char* kGroqExcluded[] = {
                "whisper", "tts", "orpheus", "playai", "guard", "safeguard",
                "embed", "rerank", "moderation", "audio", "speech", "compound", "distil-whisper"
            };
            bool excluded = false;
            for (const char* ex : kGroqExcluded) {
                if (low.find(ex) != std::string::npos) { excluded = true; break; }
            }
            if (excluded) continue;

            std::wstring id = AppConfig::fromUtf8(idUtf8);
            if (!id.empty() && seen.insert(id).second) {
                int sc = 200;
                if (low == "openai/gpt-oss-120b") sc = 420;
                else if (low.find("qwen3.8") != std::string::npos || low.find("qwen3") != std::string::npos) sc = 395;
                else if (low.find("llama-3.3-70b") != std::string::npos) sc = 385;
                else if (low.find("llama-4-maverick") != std::string::npos) sc = 375;
                else if (low.find("llama-4-scout") != std::string::npos) sc = 365;
                else if (low == "openai/gpt-oss-20b") sc = 350;
                else if (low.find("kimi") != std::string::npos) sc = 340;
                else if (low.find("llama-3.1-8b") != std::string::npos) sc = 310;
                else if (low.find("allam") != std::string::npos) sc = 260;
                ranked.push_back({ sc, id });
            }
        }
        std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        std::vector<std::wstring> out;
        out.reserve(ranked.size());
        for (auto& item : ranked) out.push_back(std::move(item.second));
        return out;
    }


    static std::vector<std::wstring> parseNvidiaModels(const std::string& json) {
        std::vector<std::pair<int, std::wstring>> ranked;
        std::set<std::wstring> seen;
        size_t dataPos = json.find("\"data\"");
        if (dataPos == std::string::npos) return {};
        size_t arrStart = json.find('[', dataPos);
        if (arrStart == std::string::npos) return {};

        static const char* kExcluded[] = {
            "embed", "rerank", "reward", "guard", "safety", "parse", "ocr",
            "riva", "translate", "whisper", "tts", "audio", "speech", "parakeet",
            "diffusion", "flux", "sdxl", "cosmos", "paligemma", "usdcode", "bionemo",
            "evo-", "alphafold", "proteina", "nvclip", "clip", "grounding", "detect",
            "segment", "deplot", "neva", "fuyu", "vila", "trellis", "edify", "corrdiff",
            "fourcastnet", "molmim", "diffdock", "openfold", "esmfold", "boltz"
        };

        size_t pos = arrStart + 1;
        while (pos < json.size()) {
            while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\n' || json[pos] == '\r' || json[pos] == '\t' || json[pos] == ','))
                pos++;
            if (pos >= json.size() || json[pos] == ']') break;
            if (json[pos] != '{') { pos++; continue; }

            size_t objStart = pos;
            int depth = 0;
            bool inStr = false;
            while (pos < json.size()) {
                char c = json[pos++];
                if (inStr) {
                    if (c == '\\' && pos < json.size()) pos++;
                    else if (c == '"') inStr = false;
                } else {
                    if (c == '"') inStr = true;
                    else if (c == '{') depth++;
                    else if (c == '}') { depth--; if (depth == 0) break; }
                }
            }

            std::string obj = json.substr(objStart, pos - objStart);
            size_t idKey = obj.find("\"id\"");
            if (idKey == std::string::npos) continue;
            size_t colon = obj.find(':', idKey + 4);
            if (colon == std::string::npos) continue;
            size_t q1 = obj.find('"', colon + 1);
            if (q1 == std::string::npos) continue;
            size_t q2 = obj.find('"', q1 + 1);
            if (q2 == std::string::npos) continue;

            std::string idUtf8 = obj.substr(q1 + 1, q2 - q1 - 1);
            std::string low = toLowerAscii(idUtf8);
            bool excluded = false;
            for (const char* ex : kExcluded) {
                if (low.find(ex) != std::string::npos) { excluded = true; break; }
            }
            if (excluded) continue;

            std::wstring id = AppConfig::fromUtf8(idUtf8);
            if (!id.empty() && seen.insert(id).second) {
                int sc = 100;
                if (low == "meta/llama-3.3-70b-instruct") sc = 430;
                else if (low.find("deepseek-v4-flash") != std::string::npos) sc = 420;
                else if (low.find("deepseek-v3.2") != std::string::npos) sc = 415;
                else if (low.find("deepseek-v4-pro") != std::string::npos) sc = 410;
                else if (low.find("nemotron-3.5-super-vl") != std::string::npos) sc = 405;
                else if (low.find("nemotron-3-super-120b") != std::string::npos) sc = 400;
                else if (low.find("llama-3.3-nemotron-super-49b-v1.5") != std::string::npos) sc = 395;
                else if (low.find("qwen3-next-80b") != std::string::npos || low.find("qwen3.6") != std::string::npos) sc = 385;
                else if (low.find("gpt-oss-120b") != std::string::npos) sc = 380;
                else if (low.find("llama-4-maverick") != std::string::npos) sc = 375;
                else if (low.find("llama-4-scout") != std::string::npos) sc = 370;
                else if (low.find("nemotron-3-nano-30b") != std::string::npos) sc = 365;
                else if (low.find("deepseek-r1") != std::string::npos) sc = 355;
                else if (low.find("kimi-k2") != std::string::npos || low.find("kimi-k3") != std::string::npos) sc = 340;
                else if (low.find("glm-5") != std::string::npos || low.find("glm-4.7") != std::string::npos) sc = 335;
                else if (low.find("minimax-m3") != std::string::npos) sc = 330;
                else if (low.find("mistral-nemotron") != std::string::npos) sc = 320;
                else if (low.find("qwen") != std::string::npos || low.find("llama") != std::string::npos ||
                         low.find("nemotron") != std::string::npos || low.find("deepseek") != std::string::npos ||
                         low.find("mistral") != std::string::npos || low.find("gemma") != std::string::npos) sc = 200;
                else continue;
                ranked.push_back({ sc, id });
            }
        }
        std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        std::vector<std::wstring> out;
        out.reserve(ranked.size());
        for (auto& item : ranked) out.push_back(std::move(item.second));
        return out;
    }

    static std::wstring thinkingLevelFromIndex(int idx) {
        switch (idx) {
        case 0: return L"minimal";
        case 1: return L"low";
        case 2: return L"medium";
        case 3: return L"high";
        case 4: return L"xhigh";
        default: return L"low";
        }
    }

    static int thinkingIndexFromLevel(const std::wstring& lvl) {
        std::wstring low = toLower(AppConfig::trim(lvl));
        if (low == L"minimal" || low == L"none") return 0;
        if (low == L"low") return 1;
        if (low == L"medium" || low == L"med") return 2;
        if (low == L"high") return 3;
        if (low == L"xhigh") return 4;
        return 1;
    }

    void stashActiveProviderEdits(HWND h) {
        if (!h || syncing_ai_ui_ || ai_manage_models_mode_) return;
        int p = std::clamp(ui_shown_provider_, 0, 2);
        pending_keys_[p] = HttpUtils::sanitizeApiKey(getEditText(GetDlgItem(h, IDC_API_KEY)));
        HWND mCombo = GetDlgItem(h, IDC_AI_MODEL);
        if (mCombo) {
            int sel = (int)SendMessageW(mCombo, CB_GETCURSEL, 0, 0);
            if (sel >= 0) {
                wchar_t buf[256]{};
                if (SendMessageW(mCombo, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)buf) != CB_ERR) {
                    std::wstring m = AppConfig::trim(buf);
                    if (!m.empty() && AiModels::Registry::instance().containsModel(p, m)) {
                        if (p == 0) draft_.gemini_model = m;
                        else if (p == 1) draft_.groq_model = m;
                        else draft_.nvidia_model = m;
                    }
                }
            }
        }
    }

    std::wstring formatProviderQuotaLine(int prov) const {
        if (prov == 1) return AiModels::RateLimitTracker::instance().formatGroqQuotaLine();
        if (prov == 2) return AiModels::RateLimitTracker::instance().formatNimQuotaLine();
        auto st = AiModels::UsageTracker::instance().getForModel(draft_.gemini_model);
        return L"Gemini Usage (" + AiModels::shortModelName(0, draft_.gemini_model) + L"): " +
               std::to_wstring(st.prompts) + L" prompts  \u00B7  " + std::to_wstring(st.responses) + L" responses";
    }

    void refreshManageModelsList(HWND h, bool rebuildItems = true) {
        if (!h) return;
        int p = std::clamp(draft_.ai_provider, 0, 2);
        AiModels::ensurePrimaryModelEnabled(draft_, p);

        HWND lb = GetDlgItem(h, IDC_MGR_LIST);
        if (rebuildItems) {
            manage_model_items_ = AiModels::getAllCatalogModelsForProvider(p, &draft_);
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
            // Preserve exact scroll offset & repaint in-place with ZERO blink and ZERO reallocation!
            int topIdx = (int)SendMessageW(lb, LB_GETTOPINDEX, 0, 0);
            SendMessageW(lb, LB_SETCURSEL, (WPARAM)-1, 0);
            if (topIdx >= 0) SendMessageW(lb, LB_SETTOPINDEX, (WPARAM)topIdx, 0);
            InvalidateRect(lb, nullptr, FALSE);
        }

        int enabledCnt = 0;
        for (const auto& m : manage_model_items_) {
            if (!draft_.isModelDisabled(p, m)) enabledCnt++;
        }

        // Dynamic toggle button: "Disable All" when all are enabled, otherwise "Enable All"
        bool allEnabled = (!manage_model_items_.empty() && enabledCnt == (int)manage_model_items_.size());
        SetWindowTextW(GetDlgItem(h, IDC_MGR_ENABLE_ALL), allEnabled ? L"Disable All" : L"Enable All");

        std::wstring sub = manage_model_items_.empty()
            ? (L"No fetched " + AiModels::providerDisplayName(p) + L" models yet. Save a " + AiModels::providerDisplayName(p) + L" API key and click Refresh Models.")
            : (L"Click any fetched " + AiModels::providerDisplayName(p) +
               L" model to enable/disable it (" +
               std::to_wstring(enabledCnt) + L" of " + std::to_wstring(manage_model_items_.size()) + L" enabled).");
        SetWindowTextW(GetDlgItem(h, IDC_MGR_SUBTITLE), sub.c_str());

        std::wstring mgrBtn = L"Models (" + std::to_wstring(enabledCnt) + L"/" +
            std::to_wstring(manage_model_items_.size()) + L")";
        SetWindowTextW(GetDlgItem(h, IDC_MANAGE_MODELS), mgrBtn.c_str());
        repaintButtons(h, { IDC_MANAGE_MODELS, IDC_MGR_ENABLE_ALL });
    }

    void updateAiSubViewVisibility(HWND h) {
        if (!h || active_tab_ != 2) return;
        bool mgr = ai_manage_models_mode_;
        int p = std::clamp(draft_.ai_provider, 0, 2);

        static const int kNormalIds[] = {
            IDC_AI_FAILOVER, IDC_MANAGE_MODELS, IDC_REFRESH_MODELS,
            IDC_AI_KEY_LABEL, IDC_API_KEY, IDC_CLEAR_KEY,
            IDC_AI_MODEL_LABEL, IDC_AI_MODEL, IDC_AI_THINKING, IDC_MODEL_STATUS,
            IDC_USAGE_STATUS, IDC_RESET_USAGE,
            IDC_AI_INPUT_POS, IDC_CHAT_STYLE, IDC_CHAT_SPACING, IDC_CHAT_SCROLLBAR,
            IDC_SLD_CHATH, IDC_VAL_CHATH, IDC_CHAT_SHOW_MODEL, IDC_OPEN_HISTORY, IDC_CLEAR_HISTORY
        };
        static const int kMgrIds[] = {
            IDC_MGR_SUBTITLE, IDC_MGR_LIST, IDC_MGR_ENABLE_ALL, IDC_MGR_ONLY_PRIMARY, IDC_MGR_BACK
        };

        // Hide/show all Tab 2 static labels cleanly
        for (const auto& tc : tab_controls_) {
            if (tc.tab != 2) continue;
            int cid = GetDlgCtrlID(tc.hwnd);
            if (cid == IDC_PROV_GEMINI || cid == IDC_PROV_GROQ || cid == IDC_PROV_NVIDIA) {
                ShowWindow(tc.hwnd, SW_SHOW);
                continue;
            }
            bool isMgrCtrl = false;
            for (int mid : kMgrIds) if (cid == mid) { isMgrCtrl = true; break; }
            if (isMgrCtrl) {
                ShowWindow(tc.hwnd, mgr ? SW_SHOW : SW_HIDE);
            } else if (cid == IDC_GROQ_SEARCH || cid == IDC_GROQ_CODE) {
                ShowWindow(tc.hwnd, (!mgr && p == 1) ? SW_SHOW : SW_HIDE);
            } else if (cid == IDC_GROQ_SHOW_THINK) {
                ShowWindow(tc.hwnd, (!mgr && (p == 1 || p == 2)) ? SW_SHOW : SW_HIDE);
            } else {
                bool isNorm = (cid == 0);
                for (int nid : kNormalIds) if (cid == nid) { isNorm = true; break; }
                ShowWindow(tc.hwnd, (!mgr && isNorm) ? SW_SHOW : SW_HIDE);
            }
        }
        RedrawWindow(h, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }

    void syncActiveProviderControls(HWND h) {
        if (!h) return;
        syncing_ai_ui_ = true;
        int p = std::clamp(draft_.ai_provider, 0, 2);
        AiModels::ensurePrimaryModelEnabled(draft_, p);

        const std::wstring& savedKey = (p == 1) ? ctx_->config->groq_api_key
                                     : ((p == 2) ? ctx_->config->nvidia_api_key : ctx_->config->gemini_api_key);
        bool hasSaved = !savedKey.empty();
        std::wstring keyLbl;
        if (p == 0) keyLbl = hasSaved ? L"Gemini API Key  (Saved \u2014 leave blank to keep)" : L"Gemini API Key  (Not saved \u2014 aistudio.google.com)";
        else if (p == 1) keyLbl = hasSaved ? L"Groq API Key  (Saved \u2014 leave blank to keep)" : L"Groq API Key  (Not saved \u2014 console.groq.com)";
        else keyLbl = hasSaved ? L"NVIDIA NIM API Key  (Saved \u2014 leave blank to keep)" : L"NVIDIA NIM API Key  (Not saved \u2014 nvapi-... from build.nvidia.com)";

        SetWindowTextW(GetDlgItem(h, IDC_AI_KEY_LABEL), keyLbl.c_str());
        SetWindowTextW(GetDlgItem(h, IDC_API_KEY), pending_keys_[p].c_str());

        ui_shown_provider_ = p;
        std::wstring modLbl = AiModels::providerDisplayName(p) + L" Model (Fetched Only):";
        SetWindowTextW(GetDlgItem(h, IDC_AI_MODEL_LABEL), modLbl.c_str());

        HWND mCombo = GetDlgItem(h, IDC_AI_MODEL);
        if (mCombo) {
            SendMessageW(mCombo, CB_RESETCONTENT, 0, 0);
            std::vector<std::wstring> list = AiModels::getEnabledModelsForProvider(p, draft_);
            if (list.empty()) {
                bool hasFetched = !AiModels::getAllCatalogModelsForProvider(p, &draft_).empty();
                std::wstring emptyMsg = hasFetched
                    ? (L"(All " + AiModels::providerDisplayName(p) + L" models disabled - open Models to enable)")
                    : (hasSaved
                        ? (L"(Click Refresh Models to fetch " + AiModels::providerDisplayName(p) + L" models)")
                        : (L"(Save " + AiModels::providerDisplayName(p) + L" API key & Refresh Models)"));
                SendMessageW(mCombo, CB_ADDSTRING, 0, (LPARAM)emptyMsg.c_str());
                SendMessageW(mCombo, CB_SETCURSEL, 0, 0);
            } else {
                std::wstring curM = (p == 1) ? draft_.groq_model : ((p == 2) ? draft_.nvidia_model : draft_.gemini_model);
                int matchIdx = 0;
                for (int i = 0; i < (int)list.size(); ++i) {
                    SendMessageW(mCombo, CB_ADDSTRING, 0, (LPARAM)list[i].c_str());
                    if (toLower(list[i]) == toLower(curM)) matchIdx = i;
                }
                SendMessageW(mCombo, CB_SETCURSEL, (WPARAM)matchIdx, 0);
            }
        }

        refreshManageModelsList(h);
        SetWindowTextW(GetDlgItem(h, IDC_USAGE_STATUS), formatProviderQuotaLine(p).c_str());
        if (active_tab_ == 2) updateAiSubViewVisibility(h);
        repaintButtons(h, { IDC_PROV_GEMINI, IDC_PROV_GROQ, IDC_PROV_NVIDIA });
        syncing_ai_ui_ = false;
    }

    void refreshAvailableModels(HWND h) {
        if (!h || models_loading_) return;
        stashActiveProviderEdits(h);

        std::wstring geminiKey = !pending_keys_[0].empty() ? pending_keys_[0] : HttpUtils::sanitizeApiKey(ctx_->config->gemini_api_key);
        std::wstring groqKey   = !pending_keys_[1].empty() ? pending_keys_[1] : HttpUtils::sanitizeApiKey(ctx_->config->groq_api_key);
        std::wstring nvidiaKey = !pending_keys_[2].empty() ? pending_keys_[2] : HttpUtils::sanitizeApiKey(ctx_->config->nvidia_api_key);

        if (geminiKey.empty() && groqKey.empty() && nvidiaKey.empty()) {
            SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), L"Save a Gemini, Groq, or NVIDIA NIM key first to fetch live models.");
            return;
        }

        models_loading_ = true;
        SetWindowTextW(GetDlgItem(h, IDC_MODEL_STATUS), L"Fetching live models from configured APIs...");
        auto alive = dlg_alive_;

        std::thread([this, h, geminiKey, groqKey, nvidiaKey, alive]() {
            std::vector<std::wstring> gParsed, qParsed, nParsed;
            std::vector<std::wstring> msgs;

            if (!geminiKey.empty()) {
                std::vector<std::string> headers = { "x-goog-api-key: " + AppConfig::toUtf8(geminiKey) };
                std::string resp; DWORD sc = 0; std::wstring err;
                bool ok = HttpUtils::httpsRequest(L"GET", L"generativelanguage.googleapis.com", L"/v1beta/models?pageSize=200", headers, "", 15, resp, sc, err);
                if (!ok) msgs.push_back(L"Gemini: err");
                else if (sc != 200) msgs.push_back(L"Gemini: HTTP " + std::to_wstring(sc));
                else {
                    gParsed = parseGeminiModels(resp);
                    if (!gParsed.empty()) AiModels::Registry::instance().setGeminiModels(gParsed);
                    msgs.push_back(L"Gemini: " + std::to_wstring(gParsed.size()));
                }
            }

            if (!groqKey.empty()) {
                std::vector<std::string> headers = { "Authorization: Bearer " + AppConfig::toUtf8(groqKey) };
                std::string resp; DWORD sc = 0; std::wstring err;
                bool ok = HttpUtils::httpsRequest(L"GET", L"api.groq.com", L"/openai/v1/models", headers, "", 15, resp, sc, err);
                if (!ok) msgs.push_back(L"Groq: err");
                else if (sc != 200) msgs.push_back(L"Groq: HTTP " + std::to_wstring(sc));
                else {
                    qParsed = parseGroqModels(resp);
                    if (!qParsed.empty()) AiModels::Registry::instance().setGroqModels(qParsed);
                    msgs.push_back(L"Groq: " + std::to_wstring(qParsed.size()));
                }
            }

            if (!nvidiaKey.empty()) {
                std::vector<std::string> headers = { "Authorization: Bearer " + AppConfig::toUtf8(nvidiaKey) };
                std::string resp; DWORD sc = 0; std::wstring err;
                bool ok = HttpUtils::httpsRequest(L"GET", L"integrate.api.nvidia.com", L"/v1/models", headers, "", 15, resp, sc, err);
                if (!ok) msgs.push_back(L"NIM: err");
                else if (sc != 200) msgs.push_back(L"NIM: HTTP " + std::to_wstring(sc));
                else {
                    nParsed = parseNvidiaModels(resp);
                    if (!nParsed.empty()) AiModels::Registry::instance().setNvidiaModels(nParsed);
                    msgs.push_back(L"NIM: " + std::to_wstring(nParsed.size()));
                }
            }

            std::wstring combined = L"Live models -> ";
            for (size_t i = 0; i < msgs.size(); ++i) {
                if (i > 0) combined += L"  |  ";
                combined += msgs[i];
            }
            {
                std::lock_guard<std::mutex> lock(models_mtx_);
                fetched_gemini_models_ = std::move(gParsed);
                fetched_groq_models_ = std::move(qParsed);
                fetched_nvidia_models_ = std::move(nParsed);
                fetched_model_status_ = std::move(combined);
            }
            if (alive && alive->load()) PostMessageW(h, WM_MODELS_LOADED, 0, 0);
        }).detach();
    }

    static void populateComboWithModels(HWND combo, const std::vector<std::wstring>& list, const std::wstring& fallbackCur) {
        if (!combo || list.empty()) return;
        std::wstring current = AppConfig::trim(getEditText(combo));
        if (current.empty()) current = fallbackCur;
        SendMessageW(combo, CB_RESETCONTENT, 0, 0);
        int matchIdx = -1;
        for (int i = 0; i < (int)list.size(); ++i) {
            SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)list[i].c_str());
            if (list[i] == current) matchIdx = i;
        }
        if (matchIdx >= 0) SendMessageW(combo, CB_SETCURSEL, (WPARAM)matchIdx, 0);
        else if (!current.empty()) SetWindowTextW(combo, current.c_str());
        else SendMessageW(combo, CB_SETCURSEL, 0, 0);
    }



    void refreshUsageLabel(HWND h) {
        if (!h) return;
        HWND lbl = GetDlgItem(h, IDC_USAGE_STATUS);
        if (lbl) SetWindowTextW(lbl, formatProviderQuotaLine(draft_.ai_provider).c_str());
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
        if (ctx_ && ctx_->config) {
            AiModels::Registry::instance().syncToConfig(*ctx_->config);
            AiModels::ensureValidActiveProvider(*ctx_->config);
            ctx_->config->save();
        }
        syncActiveProviderControls(h);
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
        draft_.y_offset_percent = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_YPOS), TBM_GETPOS, 0, 0), 0, 45);
        draft_.font_size        = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_FONTSIZE), TBM_GETPOS, 0, 0), 12, 22);
        draft_.row_height       = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_ROW_H), TBM_GETPOS, 0, 0), 34, 64);
        draft_.icon_size        = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_ICONSZ), TBM_GETPOS, 0, 0), 12, 22);
        draft_.chat_max_height_pct = std::clamp((int)SendMessageW(GetDlgItem(h, IDC_SLD_CHATH), TBM_GETPOS, 0, 0), 35, 80);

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
        setVal(IDC_VAL_YPOS,      std::to_wstring(draft_.y_offset_percent) + L"%");
        setVal(IDC_VAL_FONTSIZE,  std::to_wstring(draft_.font_size) + L"px");
        setVal(IDC_VAL_ROW_H,     std::to_wstring(draft_.row_height) + L"px");
        setVal(IDC_VAL_ICONSZ,    std::to_wstring(draft_.icon_size) + L"px");
        setVal(IDC_VAL_CHATH,     std::to_wstring(draft_.chat_max_height_pct) + L"%");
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
        int x = (sx - w) / 2;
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
        if (dlg_ && IsWindow(dlg_)) { SetForegroundWindow(dlg_); return; }
        INITCOMMONCONTROLSEX icex{ sizeof(icex), ICC_BAR_CLASSES | ICC_WIN95_CLASSES };
        InitCommonControlsEx(&icex);

        draft_ = *ctx_->config;
        pending_keys_[0].clear(); pending_keys_[1].clear(); pending_keys_[2].clear();
        ai_manage_models_mode_ = false;
        ui_shown_provider_ = std::clamp(draft_.ai_provider, 0, 2);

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
    }

    void switchTab(int tab) {
        active_tab_ = std::clamp(tab, 0, NUM_TABS - 1);
        if (active_tab_ != 2) ai_manage_models_mode_ = false;
        SendMessageW(dlg_, WM_SETREDRAW, FALSE, 0);
        for (const auto& tc : tab_controls_) {
            ShowWindow(tc.hwnd, (tc.tab == active_tab_) ? SW_SHOW : SW_HIDE);
        }
        SendMessageW(dlg_, WM_SETREDRAW, TRUE, 0);

        if (active_tab_ != 1) hidePreviewWindow();
        if (active_tab_ == 2) {
            syncActiveProviderControls(dlg_);
            if (!models_loaded_once_ &&
                (!ctx_->config->gemini_api_key.empty() || !ctx_->config->groq_api_key.empty() || !ctx_->config->nvidia_api_key.empty())) {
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
            // Automatically prevent '&' from becoming an underline mnemonic in STATIC labels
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
        // Card 1 (y=52, h=156): Launch & Shortcut
        addCtrl(0, L"STATIC", L"Global Hotkey:", 0, ix, 86, 98, 18, 0);
        addCtrl(0, L"EDIT", draft_.hotkey.c_str(), WS_BORDER | ES_AUTOHSCROLL, ix + 102, 82, 160, 24, IDC_HOTKEY,
            L"Global keyboard shortcut (e.g. Ctrl+Space, Alt+Space).");

        addCtrl(0, L"STATIC", L"Max Results (3-15):", 0, ix + 282, 86, 118, 18, 0);
        addCtrl(0, L"EDIT", std::to_wstring(draft_.max_results).c_str(), WS_BORDER | ES_NUMBER, ix + 404, 82, 54, 24, IDC_MAXRES,
            L"Maximum visible rows in search results and clipboard viewport.");

        addCtrl(0, L"BUTTON", L"Unhide Hidden", BS_OWNERDRAW, ix + iw - 146, 81, 146, 26, IDC_UNHIDE,
            L"Restores all apps, files, or commands previously hidden via context menu.");

        setChk(addCtrl(0, L"BUTTON", L"Open with Windows key (Win+shortcuts like Win+D, Win+E, Win+L still work)", BS_AUTOCHECKBOX, ix, 120, iw, 22, IDC_WIN_KEY,
            L"Solo Windows key tap opens QuickPalette. All Win+key combos keep working normally."), draft_.open_with_win_key);

        setChk(addCtrl(0, L"BUTTON", L"Run silently at Windows Startup (0 boot lag)", BS_AUTOCHECKBOX, ix, 148, 360, 22, IDC_STARTUP,
            L"Starts QuickPalette hidden in the system tray on Windows sign-in."), draft_.run_at_startup);

        addCtrl(0, L"STATIC", L"Tip: Press Ctrl+, inside QuickPalette to open Settings anytime (even if the gear icon is hidden).", 0, ix, 178, iw, 18, 0);

        // Card 2 (y=220, h=144): Motion & Animations
        setChk(addCtrl(0, L"BUTTON", L"Enable Smooth Animations", BS_AUTOCHECKBOX, ix, 252, 210, 22, IDC_ANIM,
            L"Master toggle for all UI animations. Turn off for instant 0ms transitions."), draft_.animations);
        addCompactSlider(0, ix + 240, 252, L"Speed:", 1, 10, draft_.anim_speed, IDC_SLD_ANIMSPEED, IDC_VAL_ANIMSPEED,
            L"Animation speed (1 = relaxed, 10 = ultra-snappy).");

        setChk(addCtrl(0, L"BUTTON", L"Fade-In", BS_AUTOCHECKBOX, ix, 290, 125, 22, IDC_ANIM_FADE, L"Fade window on open."), draft_.anim_fade);
        setChk(addCtrl(0, L"BUTTON", L"Height Rollout", BS_AUTOCHECKBOX, ix + 145, 290, 140, 22, IDC_ANIM_HEIGHT, L"Smoothly animate height."), draft_.anim_height);
        setChk(addCtrl(0, L"BUTTON", L"Selection Pill", BS_AUTOCHECKBOX, ix + 305, 290, 135, 22, IDC_ANIM_SEL, L"Glide active selection highlight."), draft_.anim_selection);
        setChk(addCtrl(0, L"BUTTON", L"Smooth Chat Scroll", BS_AUTOCHECKBOX, ix + 460, 290, 165, 22, IDC_ANIM_SCROLL, L"Eased scrolling in AI chat."), draft_.anim_scroll);

        addCtrl(0, L"STATIC", L"Power Tips: Type 'pwr' for Power Plans, 'hib' to Hibernate Windows, 'sleep' to Sleep, or 'cb' for Clipboard.", 0, ix, 328, iw, 18, 0);

        // ==================== TAB 1: APPEARANCE ====================
        // Card 1 (y=52, h=142): Themes & Colors
        const auto& themes = AppConfig::getBuiltInThemes();
        int tW = (iw - 24) / 4;
        for (int i = 0; i < (int)themes.size() && i < 8; ++i) {
            int col = i % 4, row = i / 4;
            addCtrl(1, L"BUTTON", themes[i].name, BS_OWNERDRAW,
                ix + col * (tW + 8), 80 + row * 36, tW, 30, IDC_THEME_BASE + i,
                L"Click to preview this theme preset.");
        }

        addCtrl(1, L"STATIC", L"Bg:", 0, ix, 160, 26, 18, 0);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(draft_.bg_color).c_str(), WS_BORDER, ix + 28, 156, 78, 24, IDC_BGCOLOR, L"Background hex color.", true);
        addCtrl(1, L"STATIC", L"Accent:", 0, ix + 122, 160, 48, 18, 0);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(draft_.accent_color).c_str(), WS_BORDER, ix + 174, 156, 78, 24, IDC_ACCENT, L"Accent hex color.", true);
        setChk(addCtrl(1, L"BUTTON", L"Text:", BS_AUTOCHECKBOX, ix + 268, 158, 56, 20, IDC_CUSTOM_TXT_CHK, L"Override automatic text color."), draft_.custom_text_color_enabled);
        addCtrl(1, L"EDIT", AppConfig::colorToHex(draft_.text_color).c_str(), WS_BORDER, ix + 328, 156, 78, 24, IDC_TXTCOLOR, L"Custom text hex color.", true);
        addCtrl(1, L"BUTTON", L"Live Preview", BS_OWNERDRAW, ix + iw - 126, 155, 126, 26, IDC_SHOW_PREVIEW, L"Shows a live floating preview of your appearance settings.");

        // Card 2 (y=204, h=222): Window & Layout
        int col2 = ix + 324;
        addCompactSlider(1, ix,   232, L"Width:",      450, 1000, draft_.win_width,        IDC_SLD_WIDTH,    IDC_VAL_WIDTH,    L"Palette window width.");
        addCompactSlider(1, col2, 232, L"Opacity:",    140,  255, draft_.opacity,          IDC_SLD_OPACITY,  IDC_VAL_OPACITY,  L"Window opacity.");
        addCompactSlider(1, ix,   260, L"Corner Rad:",   0,   24, draft_.corner_radius,    IDC_SLD_RADIUS,   IDC_VAL_RADIUS,   L"Outer corner radius.");
        addCompactSlider(1, col2, 260, L"Edge Offset:",  0,   45, draft_.y_offset_percent, IDC_SLD_YPOS,     IDC_VAL_YPOS,     L"Distance from top or bottom screen edge.");
        addCompactSlider(1, ix,   288, L"Font Size:",   12,   22, draft_.font_size,        IDC_SLD_FONTSIZE, IDC_VAL_FONTSIZE, L"Base font size.");
        addCompactSlider(1, col2, 288, L"Row Height:",  34,   64, draft_.row_height,       IDC_SLD_ROW_H,    IDC_VAL_ROW_H,    L"Result row height.");

        int dGap = 14;
        int dW = (iw - dGap * 2) / 3;
        addCtrl(1, L"STATIC", L"Font:", 0, ix, 326, 40, 18, 0);
        HWND ffCombo = addCtrl(1, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, ix + 44, 322, dW - 44, 150, IDC_FONT_FAMILY, L"UI Font family.");
        const wchar_t* fonts[4] = { L"Segoe UI", L"Segoe UI Variable", L"Consolas", L"Cascadia Mono" };
        int ffSel = 0;
        for (int i = 0; i < 4; ++i) {
            SendMessageW(ffCombo, CB_ADDSTRING, 0, (LPARAM)fonts[i]);
            if (draft_.font_family == fonts[i]) ffSel = i;
        }
        SendMessageW(ffCombo, CB_SETCURSEL, (WPARAM)ffSel, 0);

        addCtrl(1, L"STATIC", L"Search Bar:", 0, ix + dW + dGap, 326, 72, 18, 0);
        addDrop(1, ix + dW + dGap + 74, 322, dW - 74, { L"Top", L"Bottom" }, draft_.search_box_pos, IDC_SEARCH_POS, L"Search bar position.");

        addCtrl(1, L"STATIC", L"Selection:", 0, ix + (dW + dGap) * 2, 326, 62, 18, 0);
        addDrop(1, ix + (dW + dGap) * 2 + 64, 322, dW - 64, { L"Pill", L"Tint", L"Outline", L"Stripe", L"Glow" }, draft_.selection_style, IDC_SEL_STYLE, L"Active row highlight style.");

        addCtrl(1, L"STATIC", L"Caret:", 0, ix, 358, 40, 18, 0);
        addDrop(1, ix + 44, 354, dW - 44, { L"Thin", L"Medium", L"Underline", L"Block", L"Focus Char" }, draft_.caret_style, IDC_CARET_STYLE, L"Text cursor style.");

        addCtrl(1, L"STATIC", L"Border:", 0, ix + dW + dGap, 358, 72, 18, 0);
        addDrop(1, ix + dW + dGap + 74, 354, dW - 74, { L"Off", L"Subtle", L"Accent" }, draft_.border_style, IDC_BORDER_STYLE, L"Outer window border style.");

        addCtrl(1, L"STATIC", L"Density:", 0, ix + (dW + dGap) * 2, 358, 62, 18, 0);
        addDrop(1, ix + (dW + dGap) * 2 + 64, 354, dW - 64, { L"Compact", L"Balanced", L"Spacious" }, draft_.padding_mode, IDC_PAD_MODE, L"Inner window margin density.");

        setChk(addCtrl(1, L"BUTTON", L"Glass Blur",   BS_AUTOCHECKBOX, ix,       392, 92,  22, IDC_BLUR,            L"Translucent layered appearance."), draft_.glass_blur);
        setChk(addCtrl(1, L"BUTTON", L"Grouped",      BS_AUTOCHECKBOX, ix + 98,  392, 82,  22, IDC_CAT_GROUP,       L"Group results by category."), draft_.categorize_results);
        setChk(addCtrl(1, L"BUTTON", L"Subtitles",    BS_AUTOCHECKBOX, ix + 188, 392, 86,  22, IDC_SHOW_SUBTITLES,  L"Show secondary file paths / info."), draft_.show_subtitles);
        setChk(addCtrl(1, L"BUTTON", L"Type Labels",  BS_AUTOCHECKBOX, ix + 282, 392, 98,  22, IDC_SHOW_TYPELABELS, L"Show right-aligned App / File labels."), draft_.show_type_labels);
        setChk(addCtrl(1, L"BUTTON", L"Alt+1..9",     BS_AUTOCHECKBOX, ix + 390, 392, 84,  22, IDC_SHOW_QUICKNUMS,  L"Show quick-launch numbers."), draft_.show_quick_numbers);
        setChk(addCtrl(1, L"BUTTON", L"Settings Gear",BS_AUTOCHECKBOX, ix + 484, 392, 118, 22, IDC_SHOW_GEAR,       L"Show gear icon in search bar."), draft_.show_settings_icon);

        // Card 3 (y=436, h=124): Icons
        addCtrl(1, L"STATIC", L"Icon Style:", 0, ix, 468, 72, 18, 0);
        addCtrl(1, L"BUTTON", L"Original", BS_OWNERDRAW, ix + 78,  464, 116, 26, IDC_ICON_ORIGINAL, L"Displays real full-color Windows app & file icons.");
        addCtrl(1, L"BUTTON", L"Brand",    BS_OWNERDRAW, ix + 202, 464, 116, 26, IDC_ICON_BRAND,    L"Crisp vector brand icons + auto line-art outlines.");
        addCtrl(1, L"BUTTON", L"Generic",  BS_OWNERDRAW, ix + 326, 464, 116, 26, IDC_ICON_GENERIC,  L"Uniform minimal vector category icons.");
        addCtrl(1, L"BUTTON", L"Hidden",   BS_OWNERDRAW, ix + 450, 464, 116, 26, IDC_ICON_HIDDEN,   L"Hides all icons for a pure text list.");

        setChk(addCtrl(1, L"BUTTON", L"Follow Theme Color (Brand / Generic)", BS_AUTOCHECKBOX, ix, 502, 248, 22, IDC_ICON_FOLLOW_THEME,
            L"Tints Brand and Generic icons with your active theme accent color instead of monochrome."), draft_.icon_tint == 1);
        addCompactSlider(1, ix + 258, 502, L"Size:", 12, 22, draft_.icon_size, IDC_SLD_ICONSZ, IDC_VAL_ICONSZ, L"Icon size in pixels.");
        addCtrl(1, L"BUTTON", L"Clear Cache", BS_OWNERDRAW, ix + iw - 96, 500, 96, 26, IDC_ICON_CLEAR_BTN, L"Clears cached app icons so they regenerate fresh.");
        addCtrl(1, L"STATIC", L"Original shows native Windows icons; Brand & Generic can adapt to your theme accent color.", 0, ix, 534, iw, 16, 0);

        // ==================== TAB 2: AI (CLEAN 2-CARD PROVIDER-FOCUSED DESIGN) ====================
        // Card 1 (y=52, h=290): Provider, API Key, Model & Live Quota
        addCtrl(2, L"BUTTON", L"Gemini",     BS_OWNERDRAW, ix,       82, 80,  28, IDC_PROV_GEMINI, L"Configure and use Google Gemini as primary provider.");
        addCtrl(2, L"BUTTON", L"Groq",       BS_OWNERDRAW, ix + 86,  82, 68,  28, IDC_PROV_GROQ,   L"Configure and use Groq as primary provider.");
        addCtrl(2, L"BUTTON", L"NVIDIA NIM", BS_OWNERDRAW, ix + 160, 82, 98,  28, IDC_PROV_NVIDIA, L"Configure and use NVIDIA NIM (40 RPM free) as primary provider.");

        setChk(addCtrl(2, L"BUTTON", L"Auto Failover", BS_AUTOCHECKBOX, ix + 270, 85, 106, 22, IDC_AI_FAILOVER,
            L"Automatically switches across enabled models & configured providers on 429/503/timeout."), draft_.ai_auto_failover);
        addCtrl(2, L"BUTTON", L"Models",         BS_OWNERDRAW, ix + iw - 246, 82, 116, 28, IDC_MANAGE_MODELS,
            L"Enable or disable individual models for Gemini, Groq, and NVIDIA NIM.");
        addCtrl(2, L"BUTTON", L"Refresh Models", BS_OWNERDRAW, ix + iw - 122, 82, 122, 28, IDC_REFRESH_MODELS,
            L"Fetches live models from all providers with saved API keys.");

        // Dedicated "Manage Models" sub-view controls (shown when Manage Models is clicked)
        addCtrl(2, L"BUTTON", L"Disable All", BS_OWNERDRAW, ix + iw - 296, 82, 94,  28, IDC_MGR_ENABLE_ALL,   L"Toggles all models for this provider off or on.");
        addCtrl(2, L"BUTTON", L"Only Active", BS_OWNERDRAW, ix + iw - 196, 82, 98,  28, IDC_MGR_ONLY_PRIMARY, L"Keeps only the current primary model enabled.");
        addCtrl(2, L"BUTTON", L"< Back",      BS_OWNERDRAW, ix + iw - 92,  82, 92,  28, IDC_MGR_BACK,         L"Returns to AI provider settings.");
        addCtrl(2, L"STATIC", L"", 0, ix, 122, iw, 20, IDC_MGR_SUBTITLE);
        addCtrl(2, L"LISTBOX", L"", LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_BORDER,
            ix, 148, iw, 392, IDC_MGR_LIST, L"Click any model row to enable or disable it.", true);

        // Row 2: Wide API Key field for active provider (encrypted locally via DPAPI)
        addCtrl(2, L"STATIC", L"API Key:", 0, ix, 126, iw, 18, IDC_AI_KEY_LABEL);
        addCtrl(2, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | ES_PASSWORD, ix, 147, iw - 106, 26, IDC_API_KEY,
            L"Encrypted locally via Windows DPAPI. Switching provider tabs keeps unsaved text until Save & Apply.");
        addCtrl(2, L"BUTTON", L"Clear Key", BS_OWNERDRAW, ix + iw - 98, 146, 98, 28, IDC_CLEAR_KEY,
            L"Clears the saved API key for the currently selected provider.");

        // Row 3: Wide Model Selector (420px+) + Thinking Level
        int modelW = iw - 210;
        addCtrl(2, L"STATIC", L"Model:", 0, ix, 188, modelW, 18, IDC_AI_MODEL_LABEL);
        addCtrl(2, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, ix, 209, modelW, 220, IDC_AI_MODEL,
            L"Strictly live-fetched enabled models for the selected provider.", true);

        addCtrl(2, L"STATIC", L"Thinking Level:", 0, ix + modelW + 14, 188, 196, 18, 0);
        addDrop(2, ix + modelW + 14, 209, 196,
            { L"Minimal / Instant", L"Low (Fast)", L"Medium", L"High (Thinking)", L"XHigh (Deep)" },
            thinkingIndexFromLevel(draft_.gemini_thinking_level), IDC_AI_THINKING,
            L"Thinking depth (auto-adapted per model family; unsupported models ignore it safely).");

        // Row 4: Contextual Provider Options (only visible for relevant provider) + Live Model Sync Status
        setChk(addCtrl(2, L"BUTTON", L"Browser Search (GPT-OSS)", BS_AUTOCHECKBOX, ix,       250, 182, 22, IDC_GROQ_SEARCH, L"Enables Groq built-in web browsing on GPT-OSS models."), draft_.groq_browser_search);
        setChk(addCtrl(2, L"BUTTON", L"Python Exec (GPT-OSS)",    BS_AUTOCHECKBOX, ix + 190, 250, 168, 22, IDC_GROQ_CODE,   L"Enables Groq Python sandbox on GPT-OSS models."), draft_.groq_code_exec);
        setChk(addCtrl(2, L"BUTTON", L"Show Thinking",            BS_AUTOCHECKBOX, ix + 366, 250, 118, 22, IDC_GROQ_SHOW_THINK, L"Shows reasoning trace above answers on Groq & NVIDIA NIM."), draft_.groq_reasoning_format == L"parsed");
        addCtrl(2, L"STATIC", L"", SS_RIGHT, ix + 488, 252, iw - 488, 18, IDC_MODEL_STATUS);

        // Row 5: Clean Single-Provider Live Quota Bar + Reset Stats
        addCtrl(2, L"STATIC", L"", 0, ix, 298, iw - 114, 20, IDC_USAGE_STATUS, L"Live rolling RPM/RPD quota tracker for the selected provider.");
        addCtrl(2, L"BUTTON", L"Reset Stats", BS_OWNERDRAW, ix + iw - 104, 294, 104, 26, IDC_RESET_USAGE, L"Resets all model usage & quota counters.");

        // Card 2 (y=356, h=200): Chat Display & History
        int cW = (iw - 30) / 4;
        addCtrl(2, L"STATIC", L"Chat Input:", 0, ix, 386, cW, 18, 0);
        addDrop(2, ix, 406, cW, { L"Bottom", L"Top" }, (draft_.ai_input_pos == 1 ? 0 : 1), IDC_AI_INPUT_POS, L"AI prompt input position.");

        addCtrl(2, L"STATIC", L"Message Style:", 0, ix + (cW + 10), 386, cW, 18, 0);
        addDrop(2, ix + (cW + 10), 406, cW, { L"User Pills", L"Hairline", L"Indented" }, draft_.chat_style, IDC_CHAT_STYLE, L"Visual style of your prompt turns.");

        addCtrl(2, L"STATIC", L"Line Spacing:", 0, ix + (cW + 10) * 2, 386, cW, 18, 0);
        addDrop(2, ix + (cW + 10) * 2, 406, cW, { L"Compact", L"Comfy", L"Airy" }, draft_.chat_line_spacing, IDC_CHAT_SPACING, L"AI chat reading line height.");

        addCtrl(2, L"STATIC", L"Scrollbar:", 0, ix + (cW + 10) * 3, 386, cW, 18, 0);
        addDrop(2, ix + (cW + 10) * 3, 406, cW, { L"Thin", L"Auto", L"Hidden" }, draft_.chat_scrollbar_style, IDC_CHAT_SCROLLBAR, L"Chat scrollbar visibility.");

        addCompactSlider(2, ix, 450, L"Max Height:", 35, 80, draft_.chat_max_height_pct, IDC_SLD_CHATH, IDC_VAL_CHATH, L"Max chat viewport height (% of monitor).");
        setChk(addCtrl(2, L"BUTTON", L"Show Model & Quota Pill", BS_AUTOCHECKBOX, ix + 324, 450, 190, 22, IDC_CHAT_SHOW_MODEL, L"Shows clickable provider/model/quota pill in ? mode."), draft_.chat_show_model);

        addCtrl(2, L"BUTTON", L"Open History", BS_OWNERDRAW, ix,       498, 114, 28, IDC_OPEN_HISTORY,  L"Opens ai_history.txt in Notepad.");
        addCtrl(2, L"BUTTON", L"Clear Chats",  BS_OWNERDRAW, ix + 124, 498, 108, 28, IDC_CLEAR_HISTORY, L"Deletes saved chats & AI images.");
        addCtrl(2, L"STATIC", L"Shortcuts:  Ctrl+M Models  \u00B7  Ctrl+T Think  \u00B7  Ctrl+R Retry  \u00B7  Ctrl+V Image", SS_RIGHT, ix + 244, 504, iw - 244, 18, 0);

        // ==================== TAB 3: CLIPBOARD & DOCK ====================
        // Card 1 (y=52, h=124): Clipboard History
        setChk(addCtrl(3, L"BUTTON", L"Enable Clipboard History", BS_AUTOCHECKBOX, ix, 84, 195, 22, IDC_CB_ENABLE,
            L"Captures copied text and screenshots via Windows clipboard listener (0% idle CPU)."), draft_.clipboard_enabled);
        setChk(addCtrl(3, L"BUTTON", L"Persist Across Restarts", BS_AUTOCHECKBOX, ix + 210, 84, 195, 22, IDC_CB_PERSIST,
            L"Saves clipboard history on disk so clips survive Windows restarts."), draft_.clipboard_persist);
        addCtrl(3, L"BUTTON", L"Clear Clips", BS_OWNERDRAW, ix + iw - 116, 82, 116, 26, IDC_CB_CLEAR, L"Deletes all saved clips and screenshots.");

        addCtrl(3, L"STATIC", L"Max Clips (5-100):", 0, ix, 124, 118, 18, 0);
        addCtrl(3, L"EDIT", std::to_wstring(draft_.clipboard_max_items).c_str(), WS_BORDER | ES_NUMBER, ix + 122, 120, 64, 24, IDC_CB_MAX,
            L"Maximum copied text & image clips retained.");
        addCtrl(3, L"STATIC", L"Press cb + Space to scroll all clips. Right-click (or Right Arrow) -> View Full Text.", 0, ix + 202, 124, iw - 202, 18, 0);

        // Card 2 (y=188, h=374): Quick-Dock Bar
        setChk(addCtrl(3, L"BUTTON", L"Enable Quick-Dock Bar", BS_AUTOCHECKBOX, ix, 220, 175, 22, IDC_DOCK_ENABLE,
            L"Shows your pinned quick-action buttons when opening QuickPalette."), draft_.launcher_style == 1);
        addCtrl(3, L"STATIC", L"Style:", 0, ix + 195, 222, 42, 18, 0);
        addDrop(3, ix + 240, 218, 130, { L"Rounded Pills", L"Ghost Text", L"Icon Only" }, draft_.dock_style, IDC_DOCK_STYLE, L"Quick-Dock button appearance.");
        addCtrl(3, L"STATIC", L"Position:", 0, ix + 390, 222, 56, 18, 0);
        addDrop(3, ix + 450, 218, 130, { L"Below Search", L"Above Search" }, draft_.dock_position, IDC_DOCK_POS, L"Quick-Dock placement.");

        addCtrl(3, L"STATIC", L"Add Preset:", 0, ix, 260, 78, 18, 0);
        addDrop(3, ix + 82, 256, 220,
            { L"Ask AI", L"Clipboard", L"Calculator", L"Settings", L"Lock PC", L"Sleep PC", L"Hibernate PC", L"Terminal", L"Microsoft Edge" },
            0, IDC_DOCK_PRESET, L"Pick a preset action to append to your Quick-Dock.");
        addCtrl(3, L"BUTTON", L"+ Add Preset", BS_OWNERDRAW, ix + 312, 255, 108, 26, IDC_DOCK_ADD_BTN, L"Appends the chosen preset to your Quick-Dock list.");
        addCtrl(3, L"BUTTON", L"Reset Default Dock", BS_OWNERDRAW, ix + iw - 148, 255, 148, 26, IDC_DOCK_RESET, L"Restores the 5 default Quick-Dock buttons.");

        addCtrl(3, L"STATIC", L"Dock Buttons (Format: Label|Action — one per line):", 0, ix, 294, iw, 18, 0);
        std::wstring dockTxt;
        for (const auto& d : draft_.dock_items) dockTxt += d.label + L"|" + d.action + L"\r\n";
        addCtrl(3, L"EDIT", dockTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, ix, 316, iw, 232, IDC_DOCK_EDIT,
            L"Supports apps, folders, URLs, and internal:ask / internal:clipboard / internal:settings / internal:lock / internal:sleep / internal:hibernate.", true);

        // ==================== TAB 4: SEARCH & RULES ====================
        // Card 1 (y=52, h=148): Indexed Folders
        addCtrl(4, L"BUTTON", L"+ Browse Folder", BS_OWNERDRAW, ix + iw - 132, 60, 132, 24, IDC_ADD_FOLDER, L"Add a folder to fast file search.");
        std::wstring foldersTxt;
        for (const auto& f : draft_.search_folders) foldersTxt += f + L"\r\n";
        addCtrl(4, L"EDIT", foldersTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, ix, 90, iw, 98, IDC_FOLDERS,
            L"One folder path per line.", true);

        // Card 2 (y=210, h=164): Web Bangs
        std::wstring bangsTxt;
        for (const auto& b : draft_.bangs) bangsTxt += b.trigger + L"=" + b.label + L"|" + b.url_template + L"\r\n";
        addCtrl(4, L"EDIT", bangsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, ix, 240, iw, 122, IDC_BANGS,
            L"Format: trigger=Chip Label|https://site.com/search?q={q}", true);

        // Card 3 (y=384, h=176): Custom Commands
        std::wstring cmdsTxt;
        for (const auto& c : draft_.custom_commands) cmdsTxt += c.name + L"=" + c.command + L"\r\n";
        addCtrl(4, L"EDIT", cmdsTxt.c_str(), WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, ix, 414, iw, 134, IDC_CMDS,
            L"Format: Command Name=executable or shell command", true);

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

        // Tab 2: AI (commit active provider inputs + any staged keys/models from other provider tabs)
        stashActiveProviderEdits(h);
        bool keyUpdated = false;
        if (!pending_keys_[0].empty()) { draft_.gemini_api_key = pending_keys_[0]; pending_keys_[0].clear(); keyUpdated = true; }
        else draft_.gemini_api_key = cfg->gemini_api_key;

        if (!pending_keys_[1].empty()) { draft_.groq_api_key = pending_keys_[1]; pending_keys_[1].clear(); keyUpdated = true; }
        else draft_.groq_api_key = cfg->groq_api_key;

        if (!pending_keys_[2].empty()) { draft_.nvidia_api_key = pending_keys_[2]; pending_keys_[2].clear(); keyUpdated = true; }
        else draft_.nvidia_api_key = cfg->nvidia_api_key;

        draft_.ai_auto_failover = (SendMessageW(GetDlgItem(h, IDC_AI_FAILOVER), BM_GETCHECK, 0, 0) == BST_CHECKED);
        AiModels::Registry::instance().syncToConfig(draft_);
        AiModels::ensureValidActiveProvider(draft_);

        int thinkSel = (int)SendMessageW(GetDlgItem(h, IDC_AI_THINKING), CB_GETCURSEL, 0, 0);
        if (thinkSel >= 0) draft_.gemini_thinking_level = thinkingLevelFromIndex(thinkSel);

        draft_.groq_browser_search = (SendMessageW(GetDlgItem(h, IDC_GROQ_SEARCH), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.groq_code_exec      = (SendMessageW(GetDlgItem(h, IDC_GROQ_CODE), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.groq_reasoning_format = (SendMessageW(GetDlgItem(h, IDC_GROQ_SHOW_THINK), BM_GETCHECK, 0, 0) == BST_CHECKED) ? L"parsed" : L"hidden";
        draft_.chat_show_model     = (SendMessageW(GetDlgItem(h, IDC_CHAT_SHOW_MODEL), BM_GETCHECK, 0, 0) == BST_CHECKED);

        // Tab 3: Clipboard & Dock
        draft_.clipboard_enabled   = (SendMessageW(GetDlgItem(h, IDC_CB_ENABLE), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.clipboard_persist   = (SendMessageW(GetDlgItem(h, IDC_CB_PERSIST), BM_GETCHECK, 0, 0) == BST_CHECKED);
        draft_.clipboard_max_items = std::clamp(_wtoi(getEditText(GetDlgItem(h, IDC_CB_MAX)).c_str()), 5, 100);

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

        // Preserve live runtime maps from active config
        draft_.ini_path   = cfg->ini_path;
        draft_.hidden_ids = cfg->hidden_ids;
        draft_.url_habits = cfg->url_habits;
        draft_.frecency   = cfg->frecency;
        AiModels::UsageTracker::instance().syncToConfig(draft_);
        AiModels::RateLimitTracker::instance().syncToConfig(draft_);

        *cfg = draft_;
        cfg->save();
        initThemeResources();

        BOOL dark = cfg->isLightTheme() ? FALSE : TRUE;
        DwmSetWindowAttribute(h, 20, &dark, sizeof(dark));

        if (ctx_->reload_config) ctx_->reload_config();
        PostMessageW(ctx_->main_hwnd, WM_APP + 2, 0, 0);
        if (active_tab_ == 2) syncActiveProviderControls(h);
        setStatus(h, L"Saved to config.ini & applied!");

        if (keyUpdated) {
            models_loaded_once_ = false;
            refreshAvailableModels(h);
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
                L"General", L"Appearance", L"AI", L"Clipboard & Dock", L"Search & Rules"
            };
            static const LineIcons::IconKind tabIcons[NUM_TABS] = {
                LineIcons::IconKind::Gear,
                LineIcons::IconKind::Sliders,
                LineIcons::IconKind::Sparkles,
                LineIcons::IconKind::Clipboard,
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

            // Clean rounded section cards per tab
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
            } else if (active_tab_ == 1) {
                drawCard(52, 142, L"THEMES & COLORS");
                drawCard(204, 222, L"WINDOW & LAYOUT");
                drawCard(436, 124, L"ICONS");

                // Compact color preview underlines under Bg / Accent / Text hex boxes
                int ix = cx + 14;
                COLORREF cBg = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_BGCOLOR)), bg);
                COLORREF cAc = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_ACCENT)), acc);
                COLORREF cTx = AppConfig::parseHexColor(getEditText(GetDlgItem(h, IDC_TXTCOLOR)), fg);
                auto drawSw = [&](int sx, COLORREF c) {
                    Gdiplus::SolidBrush sb(Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c)));
                    g.FillRectangle(&sb, sx, 182, 78, 4);
                };
                drawSw(ix + 28, cBg);
                drawSw(ix + 174, cAc);
                drawSw(ix + 328, cTx);
            } else if (active_tab_ == 2) {
                if (ai_manage_models_mode_) {
                    drawCard(52, 504, L"MANAGE ENABLED MODELS (PER API PROVIDER)");
                } else {
                    drawCard(52, 290, L"AI PROVIDER, API KEY & MODEL");
                    drawCard(356, 200, L"CHAT DISPLAY & HISTORY");
                }
            } else if (active_tab_ == 3) {
                drawCard(52, 124, L"CLIPBOARD HISTORY");
                drawCard(188, 374, L"QUICK-DOCK BAR");
            } else if (active_tab_ == 4) {
                drawCard(52, 148, L"INDEXED FOLDERS");
                drawCard(210, 164, L"WEB BANGS (trigger=Label|https://...{q})");
                drawCard(384, 176, L"CUSTOM COMMANDS (Name=executable or command)");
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
        case IDC_PROV_GEMINI:   return draft_.ai_provider == 0;
        case IDC_PROV_GROQ:     return draft_.ai_provider == 1;
        case IDC_PROV_NVIDIA:   return draft_.ai_provider == 2;
        default: return false;
        }
    }

    void drawManageModelItem(LPDRAWITEMSTRUCT dis) {
        if ((int)dis->itemID < 0 || dis->itemID >= manage_model_items_.size()) return;
        RECT r = dis->rcItem;
        int bw = r.right - r.left;
        int bh = r.bottom - r.top;
        if (bw <= 0 || bh <= 0) return;

        int p = std::clamp(draft_.ai_provider, 0, 2);
        const std::wstring& modelId = manage_model_items_[dis->itemID];
        bool enabled = !draft_.isModelDisabled(p, modelId);
        std::wstring curPrim = (p == 1) ? draft_.groq_model : ((p == 2) ? draft_.nvidia_model : draft_.gemini_model);
        bool isPrimary = enabled && (toLower(modelId) == toLower(curPrim));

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

            // Crisp custom rounded checkbox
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

            // Full monospace model ID (dimmed when disabled)
            Gdiplus::FontFamily monoFam(L"Consolas");
            Gdiplus::Font mFont(&monoFam, 12.5f, enabled ? Gdiplus::FontStyleRegular : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::SolidBrush txtBr(enabled
                ? Gdiplus::Color(255, GetRValue(fg), GetGValue(fg), GetBValue(fg))
                : Gdiplus::Color(150, GetRValue(mut), GetGValue(mut), GetBValue(mut)));
            Gdiplus::StringFormat sf;
            sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
            sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
            float rightReserve = isPrimary ? 82.0f : 16.0f;
            g.DrawString(modelId.c_str(), -1, &mFont,
                Gdiplus::RectF(38.0f, 0.0f, std::max(80.0f, (float)bw - 38.0f - rightReserve), (float)bh), &sf, &txtBr);

            if (isPrimary) {
                float px = (float)bw - 72.0f, py = ((float)bh - 18.0f) * 0.5f;
                Gdiplus::GraphicsPath pPath;
                addRoundedRect(pPath, px, py, 60.0f, 18.0f, 5.0f);
                Gdiplus::SolidBrush pFill(Gdiplus::Color(48, GetRValue(acc), GetGValue(acc), GetBValue(acc)));
                Gdiplus::Pen pPen(Gdiplus::Color(130, GetRValue(acc), GetGValue(acc), GetBValue(acc)), 1.0f);
                g.FillPath(&pFill, &pPath);
                g.DrawPath(&pPen, &pPath);

                Gdiplus::FontFamily uiFam(L"Segoe UI");
                Gdiplus::Font bFont(&uiFam, 10.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                Gdiplus::SolidBrush bBr(Gdiplus::Color(245, GetRValue(acc), GetGValue(acc), GetBValue(acc)));
                Gdiplus::StringFormat csf;
                csf.SetAlignment(Gdiplus::StringAlignmentCenter);
                csf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                g.DrawString(L"PRIMARY", -1, &bFont, Gdiplus::RectF(px, py, 60.0f, 18.0f), &csf, &bBr);
            }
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
                if (dis->CtlID == IDC_PROV_GEMINI || dis->CtlID == IDC_PROV_GROQ || dis->CtlID == IDC_PROV_NVIDIA) {
                    bool hasK = (dis->CtlID == IDC_PROV_GEMINI) ? (!ctx_->config->gemini_api_key.empty() || !pending_keys_[0].empty())
                              : ((dis->CtlID == IDC_PROV_GROQ) ? (!ctx_->config->groq_api_key.empty() || !pending_keys_[1].empty())
                                                               : (!ctx_->config->nvidia_api_key.empty() || !pending_keys_[2].empty()));
                    Gdiplus::SolidBrush dotBr(hasK ? Gdiplus::Color(235, 52, 211, 153) : Gdiplus::Color(90, 148, 163, 184));
                    g.FillEllipse(&dotBr, (float)bw - 12.0f, 5.0f, 6.0f, 6.0f);
                }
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
            if (dis && dis->CtlID == IDC_MGR_LIST) {
                self->drawManageModelItem(dis);
            } else if (dis) {
                self->drawOwnerButton(dis);
            }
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

            // Tab 2: AI
            case IDC_PROV_GEMINI:
            case IDC_PROV_GROQ:
            case IDC_PROV_NVIDIA: {
                self->stashActiveProviderEdits(h);
                self->draft_.ai_provider = (id == IDC_PROV_GROQ) ? 1 : ((id == IDC_PROV_NVIDIA) ? 2 : 0);
                self->syncActiveProviderControls(h);
                break;
            }

            case IDC_CLEAR_KEY: {
                int p = std::clamp(self->draft_.ai_provider, 0, 2);
                self->pending_keys_[p].clear();
                if (p == 0) { self->ctx_->config->gemini_api_key.clear(); self->draft_.gemini_api_key.clear(); self->ctx_->config->fetched_gemini_models.clear(); self->draft_.fetched_gemini_models.clear(); }
                else if (p == 1) { self->ctx_->config->groq_api_key.clear(); self->draft_.groq_api_key.clear(); self->ctx_->config->fetched_groq_models.clear(); self->draft_.fetched_groq_models.clear(); }
                else { self->ctx_->config->nvidia_api_key.clear(); self->draft_.nvidia_api_key.clear(); self->ctx_->config->fetched_nvidia_models.clear(); self->draft_.fetched_nvidia_models.clear(); }
                AiModels::Registry::instance().clearProvider(p);
                self->ctx_->config->save();
                self->models_loaded_once_ = false;
                self->syncActiveProviderControls(h);
                self->setStatus(h, L"Saved " + AiModels::providerDisplayName(p) + L" API key cleared.");
                break;
            }

            case IDC_MANAGE_MODELS:
                self->stashActiveProviderEdits(h);
                self->ai_manage_models_mode_ = true;
                self->syncActiveProviderControls(h);
                break;

            case IDC_MGR_BACK:
                self->ai_manage_models_mode_ = false;
                self->syncActiveProviderControls(h);
                break;

            case IDC_MGR_ENABLE_ALL: {
                int p = std::clamp(self->draft_.ai_provider, 0, 2);
                int enabledCnt = 0;
                for (const auto& item : self->manage_model_items_) {
                    if (!self->draft_.isModelDisabled(p, item)) enabledCnt++;
                }
                bool disableAll = (!self->manage_model_items_.empty() && enabledCnt == (int)self->manage_model_items_.size());
                for (const auto& item : self->manage_model_items_) {
                    self->draft_.setModelDisabled(p, item, disableAll);
                }
                self->refreshManageModelsList(h, false);
                self->setStatus(h, (disableAll ? L"Disabled all " : L"Enabled all ") +
                    AiModels::providerDisplayName(p) + L" models. Click Save & Apply to persist.");
                break;
            }

            case IDC_MGR_ONLY_PRIMARY: {
                int p = std::clamp(self->draft_.ai_provider, 0, 2);
                if (!self->manage_model_items_.empty()) {
                    AiModels::ensurePrimaryModelEnabled(self->draft_, p);
                    std::wstring prim = (p == 1) ? self->draft_.groq_model : ((p == 2) ? self->draft_.nvidia_model : self->draft_.gemini_model);
                    bool foundPrim = false;
                    for (const auto& item : self->manage_model_items_) {
                        if (toLower(item) == toLower(prim)) { foundPrim = true; break; }
                    }
                    if (!foundPrim) prim = self->manage_model_items_.front();
                    for (const auto& item : self->manage_model_items_) {
                        bool isP = (toLower(item) == toLower(prim));
                        self->draft_.setModelDisabled(p, item, !isP);
                    }
                }
                self->refreshManageModelsList(h, false);
                self->setStatus(h, L"Kept only primary model enabled. Click Save & Apply to persist.");
                break;
            }

            case IDC_MGR_LIST: {
                if (code == LBN_SELCHANGE) {
                    HWND lb = GetDlgItem(h, IDC_MGR_LIST);
                    int sel = lb ? (int)SendMessageW(lb, LB_GETCURSEL, 0, 0) : -1;
                    if (sel >= 0 && sel < (int)self->manage_model_items_.size()) {
                        int p = std::clamp(self->draft_.ai_provider, 0, 2);
                        std::wstring m = self->manage_model_items_[sel]; // By value — never a dangling reference!
                        bool currentlyDisabled = self->draft_.isModelDisabled(p, m);
                        self->draft_.setModelDisabled(p, m, !currentlyDisabled);
                        AiModels::ensurePrimaryModelEnabled(self->draft_, p);
                        self->refreshManageModelsList(h, false);
                        self->setStatus(h, (currentlyDisabled ? L"Enabled " : L"Disabled ") + m + L". Click Save & Apply.");
                    }
                }
                break;
            }

            case IDC_REFRESH_MODELS:
                self->refreshAvailableModels(h);
                break;

            case IDC_RESET_USAGE:
                AiModels::UsageTracker::instance().clearAll(self->ctx_->config);
                AiModels::RateLimitTracker::instance().clearAll(self->ctx_->config);
                self->draft_.model_usage.clear();
                self->refreshUsageLabel(h);
                self->setStatus(h, L"Live RPM/RPD quota tracker & usage counters reset.");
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
                std::filesystem::remove_all(std::filesystem::path(getAiImagesDirPath()), ec);
                if (self->ctx_->reload_config) self->ctx_->reload_config();
                self->setStatus(h, L"AI chat history & saved images cleared.");
                break;
            }

            // Tab 3: Clipboard & Dock
            case IDC_CB_CLEAR: {
                std::error_code ec;
                std::filesystem::remove(std::filesystem::path(getClipboardPath()), ec);
                std::filesystem::remove_all(std::filesystem::path(getClipboardImagesDirPath()), ec);
                if (self->ctx_->reload_config) self->ctx_->reload_config();
                self->setStatus(h, L"Clipboard history & saved images cleared.");
                break;
            }

            case IDC_DOCK_ADD_BTN: {
                static const wchar_t* kPresetLines[] = {
                    L"Ask AI|internal:ask",
                    L"Clipboard|internal:clipboard",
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

            // Tab 4 & Footer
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
