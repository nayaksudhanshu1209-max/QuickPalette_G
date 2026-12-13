#pragma once
#include "../../core/plugin_api.h"
#include "../../core/config.h"
#include <windows.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#pragma comment(lib, "winhttp.lib")

class QuickAnswerPlugin : public IPlugin {
public:
    ~QuickAnswerPlugin() override {
        if (state_) {
            state_->stop.store(true);
            state_->request_gen.fetch_add(1);
        }
    }

    std::wstring name() const override { return L"QuickAnswer"; }

    void init(AppContext& ctx) override {
        ctx_ = &ctx;
        base_dir_ = resolveExeDir();
        images_dir_ = base_dir_ + L"\\ai_images";
        sessions_file_ = base_dir_ + L"\\ai_sessions.dat";
        history_file_ = base_dir_ + L"\\ai_history.txt";

        state_ = std::make_shared<SharedState>();
        state_->images_dir = images_dir_;
        state_->sessions_file = sessions_file_;
        state_->history_file = history_file_;
        syncCallbacksFromContext(ctx);
        syncConfigFromContext(ctx);

        loadSessions();
        {
            std::lock_guard<std::mutex> lk(state_->mu);
            if (pruneExpiredSessionsLocked()) {
                saveSessionsLocked();
            }
            sweepOrphanImagesLocked();
        }
        pruneHistoryFile24h();

        // Wrap attach_ai_image so UI image chips stay synced with plugin pending_images
        auto prevAttach = ctx.attach_ai_image;
        ctx.attach_ai_image = [this, prevAttach](const std::wstring& path) {
            {
                std::lock_guard<std::mutex> lk(state_->mu);
                if (path.empty()) {
                    state_->pending_images.clear();
                } else if (path[0] == L'-') {
                    std::wstring target = path.substr(1);
                    auto& imgs = state_->pending_images;
                    imgs.erase(std::remove(imgs.begin(), imgs.end(), target), imgs.end());
                } else {
                    std::wstring managed = copyToAiImagesDir(path);
                    state_->pending_images.push_back(managed.empty() ? path : managed);
                }
            }
            if (prevAttach) prevAttach(path);
        };

        // Model switcher menu (Free tier first, then Paid tier, with live usage/cooldowns)
        ctx.get_ai_model_menu = [this]() -> std::vector<AiModelMenuItem> {
            std::lock_guard<std::mutex> lk(state_->mu);
            return buildModelMenuLocked();
        };

        ctx.select_ai_model = [this](const std::wstring& modelId) {
            if (modelId.empty()) return;
            {
                std::lock_guard<std::mutex> lk(state_->mu);
                state_->active_model = modelId;
            }
            if (ctx_ && ctx_->config) {
                cfgSetActiveModel(ctx_->config, modelId, PrioTag<4>{});
                cfgSaveIfPresent(ctx_->config, PrioTag<2>{});
            }
        };

        ctx.get_active_ai_model_tag = [this]() -> std::wstring {
            std::lock_guard<std::mutex> lk(state_->mu);
            return shortModelLabel(state_->active_model);
        };

        ctx.get_ai_model_usage_summary = [this](const std::wstring& modelId) -> std::wstring {
            std::lock_guard<std::mutex> lk(state_->mu);
            return formatUsageMetaLocked(modelId);
        };

        // Active chat ID for per-chat unsent query drafts in ui_window.h
        ctx.get_active_ai_chat_id = [this]() -> uint64_t {
            std::lock_guard<std::mutex> lk(state_->mu);
            return state_->active_chat_id;
        };

        // Ctrl+N inside '?' mode: starts a fresh conversation without altering saved chats
        ctx.start_new_ai_chat = [this]() {
            std::lock_guard<std::mutex> lk(state_->mu);
            state_->request_gen.fetch_add(1);
            state_->active_chat_id = 0;
            state_->turns.clear();
            state_->pending_images.clear();
            state_->is_loading = false;
        };

        // Zero-match "Ask AI" fallback from root search: opens fresh chat & sends immediately
        ctx.ask_ai_direct = [this](const std::wstring& q) {
            if (q.empty()) return;
            {
                std::lock_guard<std::mutex> lk(state_->mu);
                state_->request_gen.fetch_add(1);
                state_->active_chat_id = 0;
                state_->turns.clear();
                state_->pending_images.clear();
                state_->is_loading = false;
            }
            startGeminiQuery(q, {});
        };
    }

    void onConfigReload(AppContext& ctx) override {
        ctx_ = &ctx;
        if (!state_) return;
        syncCallbacksFromContext(ctx);
        syncConfigFromContext(ctx);
    }

    void onPaletteHide() override {
        if (!state_) return;
        std::lock_guard<std::mutex> lk(state_->mu);
        state_->request_gen.fetch_add(1);
        state_->active_chat_id = 0;
        state_->turns.clear();
        state_->pending_images.clear();
        state_->is_loading = false;
    }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        std::wstring low = toLower(trigger);
        if (low == L"?" || low == L"ask" || low == L"ai") {
            return ChipInfo{ L"?", L"Ask", RGB(139, 92, 246) };
        }
        return std::nullopt;
    }

    void query(
        const std::wstring& text,
        const std::optional<ChipInfo>& active_chip,
        std::vector<SearchResult>& out_results
    ) override {
        if (!active_chip || active_chip->trigger != L"?" || !state_) return;

        // 1. Empty '?' input -> Show ALL active Recent Chats from the last 24 hours (scrollable)
        if (text.empty()) {
            std::vector<ChatSession> snapshot;
            {
                std::lock_guard<std::mutex> lk(state_->mu);
                if (pruneExpiredSessionsLocked()) {
                    saveSessionsLocked();
                }
                snapshot = state_->sessions;
            }

            if (snapshot.empty()) {
                SearchResult hint;
                hint.id = L"ai:empty";
                hint.title = L"Ask Gemini anything\u2026";
                hint.subtitle = L"Type your question and press Enter \u00B7 Ctrl+V to attach an image \u00B7 Ctrl+N new chat";
                hint.category = L"Recent Chats";
                hint.badge = L"AI";
                hint.accent = RGB(139, 92, 246);
                hint.score = 1;
                hint.keep_open = true;
                hint.on_execute = []() {};
                out_results.push_back(std::move(hint));
                return;
            }

            const int64_t now = currentUnixSec();
            int rank = 0;
            for (const auto& sess : snapshot) {
                SearchResult r;
                r.id = L"ai:chat:" + std::to_wstring(sess.id);
                r.title = sess.title.empty() ? L"Untitled Chat" : sess.title;

                size_t turnCount = sess.turns.size();
                std::wstring turnLabel = std::to_wstring(turnCount) + (turnCount == 1 ? L" turn" : L" turns");
                std::wstring age = formatAge(now > sess.updated_at ? (now - sess.updated_at) : 0);
                std::wstring modelTag = sess.model_id.empty() ? L"" : (L" \u00B7 " + shortModelLabel(sess.model_id));
                r.subtitle = turnLabel + L" \u00B7 " + age + modelTag;

                r.category = L"Recent Chats";
                r.badge = L"AI";
                r.accent = RGB(139, 92, 246);
                r.score = 10000 - rank++;
                r.keep_open = true;

                uint64_t sessId = sess.id;
                r.on_execute = [this, sessId]() { openSavedSession(sessId); };
                r.on_delete = [this, sessId]() { deleteSavedSession(sessId); };
                out_results.push_back(std::move(r));
            }
            return;
        }

        // 2. Non-empty '?' input -> Action row to send prompt (or follow-up in active chat)
        std::wstring activeTag;
        size_t imgCount = 0;
        bool hasActiveChat = false;
        {
            std::lock_guard<std::mutex> lk(state_->mu);
            activeTag = shortModelLabel(state_->active_model);
            imgCount = state_->pending_images.size();
            hasActiveChat = (state_->active_chat_id != 0 || !state_->turns.empty());
        }

        SearchResult askRow;
        askRow.id = L"ai:submit";
        askRow.title = (hasActiveChat ? L"Follow up: " : L"Ask AI: ") + text;
        askRow.subtitle = L"Model: " + activeTag +
            (imgCount > 0 ? (L" \u00B7 " + std::to_wstring(imgCount) + (imgCount == 1 ? L" image" : L" images")) : L"") +
            L" \u00B7 Enter to send \u00B7 Ctrl+N new chat";
        askRow.category = L"AI";
        askRow.badge = L"AI";
        askRow.accent = RGB(139, 92, 246);
        askRow.score = 10000;
        askRow.keep_open = true;

        std::wstring promptCopy = text;
        askRow.on_execute = [this, promptCopy]() {
            std::vector<std::wstring> imgs;
            {
                std::lock_guard<std::mutex> lk(state_->mu);
                imgs = std::move(state_->pending_images);
                state_->pending_images.clear();
            }
            startGeminiQuery(promptCopy, imgs);
        };
        out_results.push_back(std::move(askRow));
    }

private:
    static constexpr int64_t kSessionRetentionSec = 86400; // 24 hours
    static constexpr size_t  kMaxContextTurns     = 8;     // 16 messages sliding window
    static constexpr size_t  kMaxContextChars     = 24000; // ~6k tokens ceiling

    struct ChatTurn {
        std::wstring user_text;
        std::wstring assistant_text;
        std::vector<std::wstring> images;
    };

    struct ChatSession {
        uint64_t id = 0;
        int64_t created_at = 0;
        int64_t updated_at = 0;
        std::wstring title;
        std::wstring model_id;
        std::vector<ChatTurn> turns;
    };

    struct ModelUsage {
        std::deque<int64_t> minute_hits;
        std::deque<int64_t> day_hits;
        int64_t cooldown_until = 0;
    };

    struct SharedState {
        std::mutex mu;
        std::atomic<bool> stop{ false };
        std::atomic<uint64_t> request_gen{ 0 };

        std::wstring images_dir;
        std::wstring sessions_file;
        std::wstring history_file;

        std::wstring api_key;
        std::wstring active_model = L"gemini-2.5-flash";
        std::vector<std::wstring> free_models;
        std::vector<std::wstring> paid_models;
        bool web_search = true;
        bool auto_fallback = true;

        uint64_t active_chat_id = 0;
        uint64_t next_session_id = 1;
        bool is_loading = false;
        std::vector<ChatTurn> turns;
        std::vector<std::wstring> pending_images;
        std::vector<ChatSession> sessions;
        std::unordered_map<std::wstring, ModelUsage> usage;

        // UI callbacks copied safely for worker threads
        std::function<void(const std::wstring&, const std::wstring&)> cb_show_answer;
        std::function<void(const std::wstring&)> cb_restore_query;
        std::function<void(uint64_t)> cb_session_opened;
        std::function<void()> cb_refresh_results;
    };

    AppContext* ctx_ = nullptr;
    std::wstring base_dir_;
    std::wstring images_dir_;
    std::wstring sessions_file_;
    std::wstring history_file_;
    std::shared_ptr<SharedState> state_;

    // ==================== COMPILE-TIME AppConfig ADAPTERS ====================
    template <int N> struct PrioTag : PrioTag<N - 1> {};
    template <> struct PrioTag<0> {};

    template <typename T>
    static auto cfgApiKey(const T* c, PrioTag<3>) -> decltype(c->gemini_api_key, std::wstring()) { return c->gemini_api_key; }
    template <typename T>
    static auto cfgApiKey(const T* c, PrioTag<2>) -> decltype(c->ai_api_key, std::wstring()) { return c->ai_api_key; }
    template <typename T>
    static auto cfgApiKey(const T* c, PrioTag<1>) -> decltype(c->api_key, std::wstring()) { return c->api_key; }
    template <typename T>
    static std::wstring cfgApiKey(const T*, PrioTag<0>) { return {}; }

    template <typename T>
    static auto cfgActiveModel(const T* c, PrioTag<3>) -> decltype(c->gemini_model, std::wstring()) { return c->gemini_model; }
    template <typename T>
    static auto cfgActiveModel(const T* c, PrioTag<2>) -> decltype(c->ai_model, std::wstring()) { return c->ai_model; }
    template <typename T>
    static auto cfgActiveModel(const T* c, PrioTag<1>) -> decltype(c->active_ai_model, std::wstring()) { return c->active_ai_model; }
    template <typename T>
    static std::wstring cfgActiveModel(const T*, PrioTag<0>) { return {}; }

    template <typename T>
    static auto cfgSetActiveModel(T* c, const std::wstring& m, PrioTag<3>) -> decltype(c->gemini_model = m, void()) { c->gemini_model = m; }
    template <typename T>
    static auto cfgSetActiveModel(T* c, const std::wstring& m, PrioTag<2>) -> decltype(c->ai_model = m, void()) { c->ai_model = m; }
    template <typename T>
    static auto cfgSetActiveModel(T* c, const std::wstring& m, PrioTag<1>) -> decltype(c->active_ai_model = m, void()) { c->active_ai_model = m; }
    template <typename T>
    static void cfgSetActiveModel(T*, const std::wstring&, PrioTag<0>) {}

    template <typename T>
    static auto cfgWebSearch(const T* c, PrioTag<3>) -> decltype(c->ai_web_search, bool()) { return c->ai_web_search; }
    template <typename T>
    static auto cfgWebSearch(const T* c, PrioTag<2>) -> decltype(c->gemini_web_search, bool()) { return c->gemini_web_search; }
    template <typename T>
    static auto cfgWebSearch(const T* c, PrioTag<1>) -> decltype(c->ai_search_grounding, bool()) { return c->ai_search_grounding; }
    template <typename T>
    static bool cfgWebSearch(const T*, PrioTag<0>) { return true; }

    template <typename T>
    static auto cfgAutoFallback(const T* c, PrioTag<2>) -> decltype(c->ai_auto_fallback, bool()) { return c->ai_auto_fallback; }
    template <typename T>
    static auto cfgAutoFallback(const T* c, PrioTag<1>) -> decltype(c->gemini_auto_fallback, bool()) { return c->gemini_auto_fallback; }
    template <typename T>
    static bool cfgAutoFallback(const T*, PrioTag<0>) { return true; }

    static std::vector<std::wstring> normalizeModelList(const std::vector<std::wstring>& v) { return v; }
    static std::vector<std::wstring> normalizeModelList(const std::wstring& csv) {
        std::vector<std::wstring> out;
        size_t start = 0;
        while (start <= csv.size()) {
            size_t comma = csv.find(L',', start);
            std::wstring tok = (comma == std::wstring::npos) ? csv.substr(start) : csv.substr(start, comma - start);
            tok = trimSpaces(tok);
            if (!tok.empty()) out.push_back(std::move(tok));
            if (comma == std::wstring::npos) break;
            start = comma + 1;
        }
        return out;
    }

    template <typename T>
    static auto cfgFreeModels(const T* c, PrioTag<3>) -> decltype(normalizeModelList(c->ai_free_models)) { return normalizeModelList(c->ai_free_models); }
    template <typename T>
    static auto cfgFreeModels(const T* c, PrioTag<2>) -> decltype(normalizeModelList(c->gemini_free_models)) { return normalizeModelList(c->gemini_free_models); }
    template <typename T>
    static auto cfgFreeModels(const T* c, PrioTag<1>) -> decltype(normalizeModelList(c->free_ai_models)) { return normalizeModelList(c->free_ai_models); }
    template <typename T>
    static std::vector<std::wstring> cfgFreeModels(const T*, PrioTag<0>) { return {}; }

    template <typename T>
    static auto cfgPaidModels(const T* c, PrioTag<3>) -> decltype(normalizeModelList(c->ai_paid_models)) { return normalizeModelList(c->ai_paid_models); }
    template <typename T>
    static auto cfgPaidModels(const T* c, PrioTag<2>) -> decltype(normalizeModelList(c->gemini_paid_models)) { return normalizeModelList(c->gemini_paid_models); }
    template <typename T>
    static auto cfgPaidModels(const T* c, PrioTag<1>) -> decltype(normalizeModelList(c->paid_ai_models)) { return normalizeModelList(c->paid_ai_models); }
    template <typename T>
    static std::vector<std::wstring> cfgPaidModels(const T*, PrioTag<0>) { return {}; }

    template <typename T>
    static auto cfgSaveIfPresent(T* c, PrioTag<1>) -> decltype(c->save(), void()) { c->save(); }
    template <typename T>
    static void cfgSaveIfPresent(T*, PrioTag<0>) {}

    // ==================== SYNC CONFIG & CALLBACKS ====================

    void syncCallbacksFromContext(AppContext& ctx) {
        std::lock_guard<std::mutex> lk(state_->mu);
        state_->cb_show_answer = ctx.show_answer_card;
        state_->cb_restore_query = ctx.restore_ai_query;
        state_->cb_session_opened = ctx.on_ai_session_opened;
        state_->cb_refresh_results = ctx.refresh_results;
    }

    void syncConfigFromContext(AppContext& ctx) {
        std::lock_guard<std::mutex> lk(state_->mu);
        if (ctx.config) {
            state_->api_key = trimSpaces(cfgApiKey(ctx.config, PrioTag<4>{}));
            state_->web_search = cfgWebSearch(ctx.config, PrioTag<4>{});
            state_->auto_fallback = cfgAutoFallback(ctx.config, PrioTag<3>{});
            state_->free_models = cfgFreeModels(ctx.config, PrioTag<4>{});
            state_->paid_models = cfgPaidModels(ctx.config, PrioTag<4>{});
            std::wstring cfgModel = trimSpaces(cfgActiveModel(ctx.config, PrioTag<4>{}));
            if (!cfgModel.empty()) state_->active_model = cfgModel;
        }

        if (state_->free_models.empty()) {
            state_->free_models = {
                L"gemini-2.5-flash",
                L"gemini-2.5-flash-lite",
                L"gemma-4-31b-it",
                L"gemma-4-26b-a4b-it",
                L"gemma-3-27b-it"
            };
        }
        if (state_->paid_models.empty()) {
            state_->paid_models = { L"gemini-2.5-pro" };
        }
        if (state_->active_model.empty()) {
            state_->active_model = state_->free_models.front();
        }
        if (state_->api_key.empty()) {
            state_->api_key = readApiKeyFallbackFromIni(base_dir_ + L"\\config.ini");
        }
    }

    // ==================== GENERAL UTILITIES ====================

    static std::wstring resolveExeDir() {
        wchar_t buf[MAX_PATH]{};
        DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
        std::wstring p(buf, len);
        size_t slash = p.find_last_of(L"\\/");
        return (slash != std::wstring::npos) ? p.substr(0, slash) : L".";
    }

    static int64_t currentUnixSec() {
        return std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
    }

    static std::wstring trimSpaces(const std::wstring& s) {
        size_t a = 0, b = s.size();
        while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n')) ++a;
        while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n')) --b;
        return s.substr(a, b - a);
    }

    static std::string utf8Encode(const std::wstring& ws) {
        if (ws.empty()) return {};
        int sz = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
        if (sz <= 0) return {};
        std::string out(static_cast<size_t>(sz), '\0');
        WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), sz, nullptr, nullptr);
        return out;
    }

    static std::wstring utf8Decode(const std::string& s) {
        if (s.empty()) return {};
        int sz = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        if (sz <= 0) return {};
        std::wstring out(static_cast<size_t>(sz), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), sz);
        return out;
    }

    static std::wstring readApiKeyFallbackFromIni(const std::wstring& iniPath) {
        std::ifstream f{ std::filesystem::path(iniPath) };
        if (!f) return {};
        std::string line;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq);
            std::string v = line.substr(eq + 1);
            while (!k.empty() && (k.back() == ' ' || k.back() == '\t')) k.pop_back();
            while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
            if (k == "gemini_api_key" || k == "ai_api_key" || k == "api_key") {
                if (!v.empty()) return utf8Decode(v);
            }
        }
        return {};
    }

    static std::wstring formatAge(int64_t diffSec) {
        if (diffSec < 10) return L"Just now";
        if (diffSec < 60) return std::to_wstring(diffSec) + L"s ago";
        if (diffSec < 3600) return std::to_wstring(diffSec / 60) + L"m ago";
        return std::to_wstring(diffSec / 3600) + L"h ago";
    }

    static std::wstring todayIsoDate() {
        std::time_t t = std::time(nullptr);
        std::tm tmLocal{};
        localtime_s(&tmLocal, &t);
        wchar_t buf[32]{};
        swprintf_s(buf, L"%04d-%02d-%02d", tmLocal.tm_year + 1900, tmLocal.tm_mon + 1, tmLocal.tm_mday);
        return buf;
    }

    static std::wstring shortModelLabel(const std::wstring& modelId) {
        if (modelId.rfind(L"gemini-", 0) == 0) return modelId.substr(7);
        if (modelId.size() > 3 && modelId.substr(modelId.size() - 3) == L"-it") {
            return modelId.substr(0, modelId.size() - 3);
        }
        return modelId.empty() ? L"AI" : modelId;
    }

    static std::wstring makeChatTitle(const std::wstring& prompt) {
        std::wstring clean;
        clean.reserve(72);
        bool lastSpace = true;
        for (wchar_t c : prompt) {
            if (c == L'\r' || c == L'\n' || c == L'\t' || c == L' ') {
                if (!lastSpace) { clean.push_back(L' '); lastSpace = true; }
            } else {
                clean.push_back(c);
                lastSpace = false;
            }
            if (clean.size() >= 64) { clean += L"\u2026"; break; }
        }
        while (!clean.empty() && clean.back() == L' ') clean.pop_back();
        return clean.empty() ? L"New Chat" : clean;
    }

    static bool isLegacyGemmaModel(const std::wstring& modelId) {
        std::wstring low = toLower(modelId);
        // Gemma 4 supports native systemInstruction & tools; only legacy Gemma 2/3 need inline prompt prefix
        return (low.rfind(L"gemma-3", 0) == 0 || low.rfind(L"gemma-2", 0) == 0);
    }

    static void getModelQuotaCaps(const std::wstring& modelId, int& rpm, int& rpd) {
        std::wstring low = toLower(modelId);
        if (low.find(L"gemma") != std::wstring::npos)      { rpm = 30; rpd = 14400; }
        else if (low.find(L"lite") != std::wstring::npos)  { rpm = 15; rpd = 1000; }
        else if (low.find(L"pro") != std::wstring::npos)   { rpm = 5;  rpd = 100; }
        else                                               { rpm = 10; rpd = 250; }
    }

    // ==================== MODEL USAGE & MENU ====================

    void pruneUsageTimestampsLocked(ModelUsage& u, int64_t now) const {
        while (!u.minute_hits.empty() && (now - u.minute_hits.front()) >= 60) u.minute_hits.pop_front();
        while (!u.day_hits.empty() && (now - u.day_hits.front()) >= 86400) u.day_hits.pop_front();
    }

    void recordModelHitLocked(const std::wstring& modelId) {
        int64_t now = currentUnixSec();
        auto& u = state_->usage[modelId];
        pruneUsageTimestampsLocked(u, now);
        u.minute_hits.push_back(now);
        u.day_hits.push_back(now);
    }

    void setModelCooldownLocked(const std::wstring& modelId, int seconds) {
        state_->usage[modelId].cooldown_until = currentUnixSec() + seconds;
    }

    bool isModelOnCooldownLocked(const std::wstring& modelId) const {
        auto it = state_->usage.find(modelId);
        if (it == state_->usage.end()) return false;
        return it->second.cooldown_until > currentUnixSec();
    }

    std::wstring formatUsageMetaLocked(const std::wstring& modelId) {
        int64_t now = currentUnixSec();
        auto& u = state_->usage[modelId];
        pruneUsageTimestampsLocked(u, now);
        if (u.cooldown_until > now) {
            return L"Busy " + std::to_wstring(u.cooldown_until - now) + L"s";
        }
        int rpm = 10, rpd = 250;
        getModelQuotaCaps(modelId, rpm, rpd);
        return std::to_wstring(u.minute_hits.size()) + L"/" + std::to_wstring(rpm) + L"m \u00B7 " +
               std::to_wstring(u.day_hits.size()) + L"/" + std::to_wstring(rpd) + L"d";
    }

    std::vector<AiModelMenuItem> buildModelMenuLocked() {
        std::vector<AiModelMenuItem> menu;
        std::unordered_set<std::wstring> seen;
        auto pushTier = [&](const std::vector<std::wstring>& list, bool isFree) {
            for (const auto& m : list) {
                if (m.empty() || !seen.insert(m).second) continue;
                AiModelMenuItem item;
                item.id = m;
                item.label = shortModelLabel(m);
                item.meta = formatUsageMetaLocked(m);
                item.is_active = (m == state_->active_model);
                item.is_free = isFree;
                item.on_cooldown = isModelOnCooldownLocked(m);
                menu.push_back(std::move(item));
            }
        };
        pushTier(state_->free_models, true);
        pushTier(state_->paid_models, false);
        return menu;
    }

    std::vector<std::wstring> buildFallbackChainLocked() const {
        std::vector<std::wstring> chain;
        std::unordered_set<std::wstring> seen;
        auto tryAdd = [&](const std::wstring& m, bool allowCooldown) {
            if (m.empty() || seen.count(m)) return;
            if (!allowCooldown && isModelOnCooldownLocked(m)) return;
            seen.insert(m);
            chain.push_back(m);
        };

        tryAdd(state_->active_model, false);
        if (state_->auto_fallback) {
            for (const auto& m : state_->free_models) tryAdd(m, false);
            bool activeIsPaid = std::find(state_->paid_models.begin(), state_->paid_models.end(), state_->active_model)
                                != state_->paid_models.end();
            if (activeIsPaid) {
                for (const auto& m : state_->paid_models) tryAdd(m, false);
            }
        }
        // If every model is currently on cooldown, still try the active model
        if (chain.empty() && !state_->active_model.empty()) {
            chain.push_back(state_->active_model);
        }
        return chain;
    }

    // ==================== 24-HOUR CLEANUP & IMAGE LIFECYCLE ====================

    bool isInsideAiImagesDir(const std::wstring& path) const {
        if (path.empty() || images_dir_.empty()) return false;
        std::wstring pLow = toLower(path);
        std::wstring dLow = toLower(images_dir_);
        if (!dLow.empty() && dLow.back() != L'\\' && dLow.back() != L'/') dLow.push_back(L'\\');
        return pLow.rfind(dLow, 0) == 0;
    }

    std::wstring copyToAiImagesDir(const std::wstring& srcPath) const {
        if (srcPath.empty()) return {};
        if (isInsideAiImagesDir(srcPath)) return srcPath;

        std::error_code ec;
        if (!std::filesystem::exists(srcPath, ec)) return srcPath;
        std::filesystem::create_directories(images_dir_, ec);

        std::filesystem::path sp(srcPath);
        std::wstring ext = sp.has_extension() ? toLower(sp.extension().wstring()) : L".png";
        static std::atomic<uint64_t> imgSeq{ 1 };
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        std::wstring dst = images_dir_ + L"\\att_" + std::to_wstring(ms) + L"_" +
                           std::to_wstring(imgSeq.fetch_add(1)) + ext;
        if (std::filesystem::copy_file(sp, std::filesystem::path(dst),
                std::filesystem::copy_options::overwrite_existing, ec)) {
            return dst;
        }
        return srcPath;
    }

    void deleteSessionImages(const std::vector<ChatTurn>& turns) const {
        std::error_code ec;
        for (const auto& t : turns) {
            for (const auto& imgPath : t.images) {
                if (isInsideAiImagesDir(imgPath)) {
                    std::filesystem::remove(imgPath, ec);
                }
            }
        }
    }

    // Prunes saved sessions >= 24h old and removes their cached images in ai_images/.
    // Caller must hold state_->mu.
    bool pruneExpiredSessionsLocked() {
        const int64_t now = currentUnixSec();
        bool removedAny = false;
        auto& list = state_->sessions;

        for (auto it = list.begin(); it != list.end(); ) {
            if (it->updated_at > 0 && (now - it->updated_at) >= kSessionRetentionSec) {
                if (state_->active_chat_id == it->id) {
                    state_->active_chat_id = 0;
                }
                deleteSessionImages(it->turns);
                it = list.erase(it);
                removedAny = true;
            } else {
                ++it;
            }
        }
        return removedAny;
    }

    // Sweeps unreferenced stray images in ai_images/ older than 24 hours (run at startup).
    // Caller must hold state_->mu.
    void sweepOrphanImagesLocked() const {
        if (images_dir_.empty()) return;
        std::error_code ec;
        if (!std::filesystem::exists(images_dir_, ec)) return;

        std::unordered_set<std::wstring> activePaths;
        auto addPath = [&](const std::wstring& p) {
            if (!p.empty()) activePaths.insert(toLower(p));
        };
        for (const auto& t : state_->turns) {
            for (const auto& img : t.images) addPath(img);
        }
        for (const auto& sess : state_->sessions) {
            for (const auto& t : sess.turns) {
                for (const auto& img : t.images) addPath(img);
            }
        }

        const auto fileNow = std::filesystem::file_time_type::clock::now();
        for (const auto& entry : std::filesystem::directory_iterator(images_dir_, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec)) continue;
            std::wstring fullLower = toLower(entry.path().wstring());
            if (activePaths.find(fullLower) != activePaths.end()) continue;

            auto mtime = entry.last_write_time(ec);
            if (!ec && (fileNow - mtime) >= std::chrono::hours(24)) {
                std::filesystem::remove(entry.path(), ec);
            }
        }
    }

    // Keeps ai_history.txt bounded strictly to the last 24 hours.
    static void pruneHistoryFile24hPath(const std::wstring& historyPath) {
        if (historyPath.empty()) return;
        std::error_code ec;
        if (!std::filesystem::exists(historyPath, ec)) return;

        std::ifstream in(std::filesystem::path(historyPath), std::ios::binary);
        if (!in) return;
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        in.close();

        const int64_t now = currentUnixSec();
        const std::string marker = "=== [TS:";
        size_t firstPos = content.find(marker);

        if (firstPos == std::string::npos) {
            auto mtime = std::filesystem::last_write_time(historyPath, ec);
            if (!ec && (std::filesystem::file_time_type::clock::now() - mtime) >= std::chrono::hours(24)) {
                std::filesystem::remove(historyPath, ec);
            }
            return;
        }

        std::string kept;
        size_t pos = firstPos;
        while (pos != std::string::npos) {
            size_t nextPos = content.find(marker, pos + marker.size());
            size_t endBracket = content.find(']', pos + marker.size());
            int64_t ts = 0;
            if (endBracket != std::string::npos) {
                try {
                    ts = std::stoll(content.substr(pos + marker.size(), endBracket - (pos + marker.size())));
                } catch (...) {
                    ts = 0;
                }
            }
            if (ts > 0 && (now - ts) < kSessionRetentionSec) {
                kept += (nextPos == std::string::npos)
                    ? content.substr(pos)
                    : content.substr(pos, nextPos - pos);
            }
            pos = nextPos;
        }

        if (kept.empty()) {
            std::filesystem::remove(historyPath, ec);
        } else if (kept.size() != content.size()) {
            std::wstring tmpPath = historyPath + L".tmp";
            std::ofstream out(std::filesystem::path(tmpPath), std::ios::binary | std::ios::trunc);
            if (out) {
                out.write(kept.data(), static_cast<std::streamsize>(kept.size()));
                out.close();
                MoveFileExW(tmpPath.c_str(), historyPath.c_str(), MOVEFILE_REPLACE_EXISTING);
            }
        }
    }

    void pruneHistoryFile24h() const {
        pruneHistoryFile24hPath(history_file_);
    }

    static void appendHistoryLog(const std::wstring& historyPath, const std::wstring& modelId,
                                 const std::wstring& prompt, const std::wstring& answer) {
        pruneHistoryFile24hPath(historyPath);
        std::ofstream out(std::filesystem::path(historyPath), std::ios::binary | std::ios::app);
        if (!out) return;
        out << "=== [TS:" << currentUnixSec() << "] [" << utf8Encode(modelId) << "] ===\n";
        out << "Q: " << utf8Encode(prompt) << "\n";
        out << "A: " << utf8Encode(answer) << "\n\n";
    }

    // ==================== CONVERSATION DISPLAY & SESSION ACTIONS ====================

    static std::wstring formatConversationMarkdown(const std::vector<ChatTurn>& turns,
                                                   const std::wstring& pendingUser = L"",
                                                   const std::wstring& loadingStatus = L"") {
        std::wstring body;
        const bool showUserHeaders = (turns.size() > 1) || (!turns.empty() && !pendingUser.empty());

        for (size_t i = 0; i < turns.size(); ++i) {
            if (i > 0) body += L"\n\n---\n\n";
            if (showUserHeaders) {
                body += L"> **You:** " + turns[i].user_text + L"\n\n";
            }
            body += turns[i].assistant_text;
        }

        if (!pendingUser.empty()) {
            if (!body.empty()) body += L"\n\n---\n\n";
            if (!turns.empty()) {
                body += L"> **You:** " + pendingUser + L"\n\n";
            }
            body += loadingStatus.empty() ? L"_Thinking\u2026_" : (L"_" + loadingStatus + L"_");
        }
        return body;
    }

    void openSavedSession(uint64_t sessId) {
        std::wstring title;
        std::wstring body;
        std::function<void(const std::wstring&, const std::wstring&)> showCb;
        std::function<void(uint64_t)> openedCb;

        {
            std::lock_guard<std::mutex> lk(state_->mu);
            auto it = std::find_if(state_->sessions.begin(), state_->sessions.end(),
                [sessId](const ChatSession& s) { return s.id == sessId; });
            if (it == state_->sessions.end()) return;

            state_->request_gen.fetch_add(1);
            state_->active_chat_id = it->id;
            state_->turns = it->turns;
            state_->pending_images.clear();
            state_->is_loading = false;

            title = it->title;
            body = formatConversationMarkdown(it->turns);
            showCb = state_->cb_show_answer;
            openedCb = state_->cb_session_opened;
        }

        if (showCb) showCb(title, body);
        if (openedCb) openedCb(sessId);
    }

    void deleteSavedSession(uint64_t sessId) {
        std::function<void()> refreshCb;
        {
            std::lock_guard<std::mutex> lk(state_->mu);
            for (auto it = state_->sessions.begin(); it != state_->sessions.end(); ++it) {
                if (it->id == sessId) {
                    deleteSessionImages(it->turns);
                    if (state_->active_chat_id == sessId) {
                        state_->active_chat_id = 0;
                        state_->turns.clear();
                    }
                    state_->sessions.erase(it);
                    saveSessionsLocked();
                    break;
                }
            }
            refreshCb = state_->cb_refresh_results;
        }
        if (refreshCb) refreshCb();
    }

    // Caller must hold state_->mu.
    void upsertSavedSessionLocked(const std::wstring& usedModel) {
        pruneExpiredSessionsLocked();
        if (state_->turns.empty()) return;

        const int64_t now = currentUnixSec();
        if (state_->active_chat_id == 0) {
            state_->active_chat_id = state_->next_session_id++;
        }

        auto it = std::find_if(state_->sessions.begin(), state_->sessions.end(),
            [&](const ChatSession& s) { return s.id == state_->active_chat_id; });

        if (it != state_->sessions.end()) {
            it->updated_at = now;
            it->model_id = usedModel;
            it->turns = state_->turns;
            if (it->title.empty()) it->title = makeChatTitle(state_->turns.front().user_text);
        } else {
            ChatSession sess;
            sess.id = state_->active_chat_id;
            sess.created_at = now;
            sess.updated_at = now;
            sess.title = makeChatTitle(state_->turns.front().user_text);
            sess.model_id = usedModel;
            sess.turns = state_->turns;
            state_->sessions.push_back(std::move(sess));
        }

        std::sort(state_->sessions.begin(), state_->sessions.end(),
            [](const ChatSession& a, const ChatSession& b) { return a.updated_at > b.updated_at; });

        saveSessionsLocked();
    }

    // ==================== GEMINI DISPATCH & FALLBACK WORKER ====================

    void startGeminiQuery(const std::wstring& prompt, const std::vector<std::wstring>& images) {
        auto st = state_;
        if (!st || prompt.empty()) return;

        const uint64_t myGen = st->request_gen.fetch_add(1) + 1;

        std::wstring apiKey;
        std::vector<std::wstring> chain;
        std::vector<ChatTurn> historySnapshot;
        bool useWebSearch = true;
        std::wstring cardTitle;
        std::function<void(const std::wstring&, const std::wstring&)> showCb;
        std::function<void(const std::wstring&)> restoreCb;

        {
            std::lock_guard<std::mutex> lk(st->mu);
            apiKey = st->api_key;
            chain = buildFallbackChainLocked();
            historySnapshot = st->turns;
            useWebSearch = st->web_search;
            st->is_loading = true;
            cardTitle = historySnapshot.empty()
                ? makeChatTitle(prompt)
                : makeChatTitle(historySnapshot.front().user_text);
            showCb = st->cb_show_answer;
            restoreCb = st->cb_restore_query;
        }

        if (apiKey.empty()) {
            if (showCb) {
                showCb(cardTitle, L"**Missing Gemini API Key**\n\nAdd your free Gemini API key in **QuickPalette Settings \u2192 AI & Clipboard** to use `?` Ask AI.");
            }
            if (restoreCb) restoreCb(prompt);
            return;
        }

        if (showCb) {
            std::wstring status = L"Thinking with " + shortModelLabel(chain.empty() ? L"AI" : chain.front()) + L"\u2026";
            showCb(cardTitle, formatConversationMarkdown(historySnapshot, prompt, status));
        }

        std::thread([this, st, myGen, prompt, images, apiKey, chain, historySnapshot, useWebSearch, cardTitle, showCb, restoreCb]() {
            std::wstring finalAnswer;
            std::wstring usedModel;
            std::wstring lastError;

            for (size_t i = 0; i < chain.size(); ++i) {
                if (st->stop.load() || st->request_gen.load() != myGen) return;

                const std::wstring& modelId = chain[i];
                if (i > 0 && showCb) {
                    std::wstring swStatus = L"Switching to " + shortModelLabel(modelId) + L"\u2026";
                    showCb(cardTitle, formatConversationMarkdown(historySnapshot, prompt, swStatus));
                }

                bool allowSearch = useWebSearch && !isLegacyGemmaModel(modelId);
                std::string payload = buildConversationRequestJson(modelId, historySnapshot, prompt, images, allowSearch);

                DWORD httpStatus = 0;
                std::string respBody;
                bool okNet = httpPostGemini(apiKey, modelId, payload, httpStatus, respBody);

                // If web search tool rejected with 400 on this model, retry once without tools
                if (okNet && httpStatus == 400 && allowSearch) {
                    payload = buildConversationRequestJson(modelId, historySnapshot, prompt, images, false);
                    okNet = httpPostGemini(apiKey, modelId, payload, httpStatus, respBody);
                }

                if (st->stop.load() || st->request_gen.load() != myGen) return;

                if (okNet && httpStatus >= 200 && httpStatus < 300) {
                    std::wstring answer = extractGeminiAnswer(respBody);
                    if (!answer.empty()) {
                        finalAnswer = std::move(answer);
                        usedModel = modelId;
                        std::lock_guard<std::mutex> lk(st->mu);
                        recordModelHitLocked(modelId);
                        break;
                    }
                    lastError = L"Empty response from " + shortModelLabel(modelId);
                } else {
                    std::wstring errDetail = extractGeminiError(respBody);
                    if (httpStatus == 429) {
                        std::lock_guard<std::mutex> lk(st->mu);
                        setModelCooldownLocked(modelId, 60);
                        lastError = shortModelLabel(modelId) + L" rate-limited (429)";
                    } else if (httpStatus == 503 || httpStatus == 500) {
                        std::lock_guard<std::mutex> lk(st->mu);
                        setModelCooldownLocked(modelId, 30);
                        lastError = shortModelLabel(modelId) + L" temporarily busy (" + std::to_wstring(httpStatus) + L")";
                    } else if (!okNet) {
                        lastError = L"Network error connecting to Gemini API";
                    } else {
                        lastError = L"HTTP " + std::to_wstring(httpStatus) +
                            (errDetail.empty() ? L"" : (L": " + errDetail));
                    }
                }
            }

            if (st->stop.load() || st->request_gen.load() != myGen) return;

            if (!finalAnswer.empty()) {
                std::wstring fullBody;
                std::wstring historyFileCopy;
                {
                    std::lock_guard<std::mutex> lk(st->mu);
                    ChatTurn turn;
                    turn.user_text = prompt;
                    turn.assistant_text = finalAnswer;
                    turn.images = images;
                    st->turns.push_back(std::move(turn));
                    st->is_loading = false;
                    upsertSavedSessionLocked(usedModel);
                    fullBody = formatConversationMarkdown(st->turns);
                    historyFileCopy = st->history_file;
                }
                appendHistoryLog(historyFileCopy, usedModel, prompt, finalAnswer);
                if (showCb) showCb(cardTitle, fullBody);
            } else {
                std::wstring errBody;
                {
                    std::lock_guard<std::mutex> lk(st->mu);
                    st->is_loading = false;
                    errBody = formatConversationMarkdown(
                        historySnapshot, L"", L"");
                }
                if (!errBody.empty()) errBody += L"\n\n---\n\n";
                errBody += L"**Request failed:** " + (lastError.empty() ? L"Unknown error" : lastError);
                if (showCb) showCb(cardTitle, errBody);
                if (restoreCb) restoreCb(prompt);
            }
        }).detach();
    }

    // ==================== JSON REQUEST BUILDER (SLIDING WINDOW + TURN 1 PIN) ====================

    static std::string jsonEscape(const std::string& s) {
        std::string out;
        out.reserve(s.size() + 16);
        for (unsigned char c : s) {
            switch (c) {
                case '\"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c < 0x20) {
                        char buf[8]{};
                        snprintf(buf, sizeof(buf), "\\u%04x", c);
                        out += buf;
                    } else {
                        out.push_back(static_cast<char>(c));
                    }
                    break;
            }
        }
        return out;
    }

    static std::string base64Encode(const std::vector<uint8_t>& data) {
        static const char kTbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        out.reserve(((data.size() + 2) / 3) * 4);
        size_t i = 0;
        while (i + 2 < data.size()) {
            uint32_t v = (static_cast<uint32_t>(data[i]) << 16) |
                         (static_cast<uint32_t>(data[i + 1]) << 8) |
                         static_cast<uint32_t>(data[i + 2]);
            out.push_back(kTbl[(v >> 18) & 0x3F]);
            out.push_back(kTbl[(v >> 12) & 0x3F]);
            out.push_back(kTbl[(v >> 6) & 0x3F]);
            out.push_back(kTbl[v & 0x3F]);
            i += 3;
        }
        if (i < data.size()) {
            uint32_t v = static_cast<uint32_t>(data[i]) << 16;
            if (i + 1 < data.size()) v |= static_cast<uint32_t>(data[i + 1]) << 8;
            out.push_back(kTbl[(v >> 18) & 0x3F]);
            out.push_back(kTbl[(v >> 12) & 0x3F]);
            out.push_back((i + 1 < data.size()) ? kTbl[(v >> 6) & 0x3F] : '=');
            out.push_back('=');
        }
        return out;
    }

    static std::string mimeFromPath(const std::wstring& path) {
        std::wstring ext = toLower(std::filesystem::path(path).extension().wstring());
        if (ext == L".jpg" || ext == L".jpeg") return "image/jpeg";
        if (ext == L".webp") return "image/webp";
        if (ext == L".gif")  return "image/gif";
        return "image/png";
    }

    static bool loadFileBytes(const std::wstring& path, std::vector<uint8_t>& out, size_t maxBytes = 10 * 1024 * 1024) {
        std::ifstream f(std::filesystem::path(path), std::ios::binary | std::ios::ate);
        if (!f) return false;
        std::streamsize sz = f.tellg();
        if (sz <= 0 || static_cast<size_t>(sz) > maxBytes) return false;
        f.seekg(0, std::ios::beg);
        out.resize(static_cast<size_t>(sz));
        return static_cast<bool>(f.read(reinterpret_cast<char*>(out.data()), sz));
    }

    static std::string buildConversationRequestJson(
        const std::wstring& modelId,
        const std::vector<ChatTurn>& history,
        const std::wstring& newPrompt,
        const std::vector<std::wstring>& newImages,
        bool enableWebSearch
    ) {
        const std::wstring sysText =
            L"Concise. Use clean Markdown and LaTeX ($...$ / $$...$$). No raw HTML tags. Today: " + todayIsoDate() + L".";
        const bool legacyGemma = isLegacyGemmaModel(modelId);

        // Select turns within sliding window (pin Turn 1 + keep most recent turns under kMaxContextChars)
        std::vector<size_t> selectedIdx;
        if (!history.empty()) {
            size_t totalChars = newPrompt.size();
            std::vector<size_t> tail;
            for (size_t idx = history.size(); idx-- > 0; ) {
                size_t turnChars = history[idx].user_text.size() + history[idx].assistant_text.size();
                if (tail.size() >= kMaxContextTurns) break;
                if (!tail.empty() && totalChars + turnChars > kMaxContextChars) break;
                tail.push_back(idx);
                totalChars += turnChars;
            }
            std::reverse(tail.begin(), tail.end());
            // Pin Turn 1 if trimmed out and room remains
            if (!tail.empty() && tail.front() > 0 && history.size() > 1) {
                size_t t0Chars = history[0].user_text.size() + history[0].assistant_text.size();
                if (t0Chars < 6000) {
                    selectedIdx.push_back(0);
                }
            }
            for (size_t idx : tail) selectedIdx.push_back(idx);
        }

        std::string json = "{";

        if (!legacyGemma) {
            json += "\"systemInstruction\":{\"parts\":[{\"text\":\"";
            json += jsonEscape(utf8Encode(sysText));
            json += "\"}]},";
        }

        json += "\"contents\":[";
        bool firstContent = true;

        auto appendRoleText = [&](const char* role, const std::wstring& text, const std::vector<std::wstring>& imgs) {
            if (!firstContent) json += ",";
            firstContent = false;
            json += "{\"role\":\"";
            json += role;
            json += "\",\"parts\":[";
            bool firstPart = true;
            for (const auto& imgPath : imgs) {
                std::vector<uint8_t> bytes;
                if (loadFileBytes(imgPath, bytes)) {
                    if (!firstPart) json += ",";
                    firstPart = false;
                    json += "{\"inlineData\":{\"mimeType\":\"";
                    json += mimeFromPath(imgPath);
                    json += "\",\"data\":\"";
                    json += base64Encode(bytes);
                    json += "\"}}";
                }
            }
            if (!firstPart) json += ",";
            json += "{\"text\":\"";
            json += jsonEscape(utf8Encode(text));
            json += "\"}]}";
        };

        for (size_t i = 0; i < selectedIdx.size(); ++i) {
            const auto& t = history[selectedIdx[i]];
            std::wstring uText = t.user_text;
            if (legacyGemma && i == 0) {
                uText = L"[Instructions: " + sysText + L"]\n\n" + uText;
            }
            // Drop older turn image bytes to conserve TPM; keep text history intact
            appendRoleText("user", uText, {});
            appendRoleText("model", t.assistant_text, {});
        }

        std::wstring currentUser = newPrompt;
        if (legacyGemma && selectedIdx.empty()) {
            currentUser = L"[Instructions: " + sysText + L"]\n\n" + currentUser;
        }
        appendRoleText("user", currentUser, newImages);
        json += "]";

        if (enableWebSearch && !legacyGemma) {
            json += ",\"tools\":[{\"google_search\":{}}]";
        }

        json += "}";
        return json;
    }

    // ==================== WINHTTP TRANSPORT ====================

    static bool httpPostGemini(
        const std::wstring& apiKey,
        const std::wstring& modelId,
        const std::string& jsonBody,
        DWORD& outStatus,
        std::string& outResponse
    ) {
        outStatus = 0;
        outResponse.clear();

        HINTERNET hSession = WinHttpOpen(
            L"QuickPalette/1.0",
            WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession) return false;

        WinHttpSetTimeouts(hSession, 10000, 10000, 20000, 60000);

        HINTERNET hConnect = WinHttpConnect(
            hSession, L"generativelanguage.googleapis.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (!hConnect) {
            WinHttpCloseHandle(hSession);
            return false;
        }

        std::wstring path = L"/v1beta/models/" + modelId + L":generateContent";
        HINTERNET hRequest = WinHttpOpenRequest(
            hConnect, L"POST", path.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!hRequest) {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            return false;
        }

        std::wstring headers = L"Content-Type: application/json\r\nx-goog-api-key: " + apiKey + L"\r\n";
        BOOL sent = WinHttpSendRequest(
            hRequest,
            headers.c_str(), static_cast<DWORD>(headers.size()),
            const_cast<char*>(jsonBody.data()), static_cast<DWORD>(jsonBody.size()),
            static_cast<DWORD>(jsonBody.size()), 0);

        bool ok = false;
        if (sent && WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD statusSize = sizeof(outStatus);
            WinHttpQueryHeaders(
                hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &statusSize, WINHTTP_NO_HEADER_INDEX);

            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                size_t oldSz = outResponse.size();
                outResponse.resize(oldSz + avail);
                DWORD readBytes = 0;
                if (!WinHttpReadData(hRequest, outResponse.data() + oldSz, avail, &readBytes)) break;
                outResponse.resize(oldSz + readBytes);
            }
            ok = true;
        }

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return ok;
    }

    // ==================== SELF-CONTAINED JSON RESPONSE PARSER ====================

    static void appendUtf8Codepoint(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    static bool parseHex4(const std::string& s, size_t pos, uint16_t& out) {
        if (pos + 4 > s.size()) return false;
        uint16_t val = 0;
        for (size_t i = 0; i < 4; ++i) {
            char c = s[pos + i];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= static_cast<uint16_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint16_t>(10 + c - 'a');
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint16_t>(10 + c - 'A');
            else return false;
        }
        out = val;
        return true;
    }

    static bool parseJsonString(const std::string& json, size_t quotePos, std::string& out, size_t& endPos) {
        if (quotePos >= json.size() || json[quotePos] != '"') return false;
        out.clear();
        size_t i = quotePos + 1;
        while (i < json.size()) {
            char c = json[i++];
            if (c == '"') {
                endPos = i;
                return true;
            }
            if (c == '\\' && i < json.size()) {
                char esc = json[i++];
                switch (esc) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        uint16_t u1 = 0;
                        if (parseHex4(json, i, u1)) {
                            i += 4;
                            uint32_t cp = u1;
                            if (u1 >= 0xD800 && u1 <= 0xDBFF && i + 6 <= json.size() &&
                                json[i] == '\\' && json[i + 1] == 'u') {
                                uint16_t u2 = 0;
                                if (parseHex4(json, i + 2, u2) && u2 >= 0xDC00 && u2 <= 0xDFFF) {
                                    i += 6;
                                    cp = 0x10000 + ((static_cast<uint32_t>(u1 - 0xD800) << 10) | (u2 - 0xDC00));
                                }
                            }
                            appendUtf8Codepoint(out, cp);
                        }
                        break;
                    }
                    default: out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    static size_t findMatchingBracket(const std::string& s, size_t openPos, char openCh, char closeCh) {
        int depth = 0;
        bool inStr = false;
        for (size_t i = openPos; i < s.size(); ++i) {
            char c = s[i];
            if (inStr) {
                if (c == '\\' && i + 1 < s.size()) { ++i; continue; }
                if (c == '"') inStr = false;
            } else {
                if (c == '"') inStr = true;
                else if (c == openCh) ++depth;
                else if (c == closeCh) {
                    if (--depth == 0) return i;
                }
            }
        }
        return std::string::npos;
    }

    static bool extractFieldString(const std::string& scope, const std::string& key, std::string& out, size_t start = 0) {
        std::string needle = "\"" + key + "\"";
        size_t pos = scope.find(needle, start);
        while (pos != std::string::npos) {
            size_t colon = scope.find_first_not_of(" \t\r\n", pos + needle.size());
            if (colon != std::string::npos && scope[colon] == ':') {
                size_t valStart = scope.find_first_not_of(" \t\r\n", colon + 1);
                if (valStart != std::string::npos && scope[valStart] == '"') {
                    size_t endPos = 0;
                    return parseJsonString(scope, valStart, out, endPos);
                }
            }
            pos = scope.find(needle, pos + needle.size());
        }
        return false;
    }

    static std::wstring extractGeminiError(const std::string& json) {
        std::string msg;
        if (extractFieldString(json, "message", msg)) {
            return utf8Decode(msg);
        }
        return {};
    }

    static std::wstring extractGeminiAnswer(const std::string& json) {
        size_t candPos = json.find("\"candidates\"");
        if (candPos == std::string::npos) return {};
        size_t partsKey = json.find("\"parts\"", candPos);
        if (partsKey == std::string::npos) return {};
        size_t arrOpen = json.find('[', partsKey);
        if (arrOpen == std::string::npos) return {};
        size_t arrClose = findMatchingBracket(json, arrOpen, '[', ']');
        if (arrClose == std::string::npos) return {};

        std::string combined;
        size_t cursor = arrOpen + 1;
        while (cursor < arrClose) {
            size_t objOpen = json.find('{', cursor);
            if (objOpen == std::string::npos || objOpen >= arrClose) break;
            size_t objClose = findMatchingBracket(json, objOpen, '{', '}');
            if (objClose == std::string::npos || objClose > arrClose) break;

            std::string partObj = json.substr(objOpen, objClose - objOpen + 1);
            // Skip internal reasoning/thought blocks from thinking models
            bool isThought = (partObj.find("\"thought\":true") != std::string::npos ||
                              partObj.find("\"thought\": true") != std::string::npos);
            if (!isThought) {
                std::string textVal;
                if (extractFieldString(partObj, "text", textVal) && !textVal.empty()) {
                    if (!combined.empty()) combined += "\n";
                    combined += textVal;
                }
            }
            cursor = objClose + 1;
        }

        // Append grounding web sources if present
        size_t chunksKey = json.find("\"groundingChunks\"", arrClose);
        if (chunksKey != std::string::npos) {
            size_t cOpen = json.find('[', chunksKey);
            size_t cClose = (cOpen != std::string::npos) ? findMatchingBracket(json, cOpen, '[', ']') : std::string::npos;
            if (cOpen != std::string::npos && cClose != std::string::npos) {
                std::vector<std::pair<std::string, std::string>> sources;
                std::unordered_set<std::string> seenUri;
                size_t pos = cOpen + 1;
                while (pos < cClose && sources.size() < 5) {
                    size_t oOpen = json.find('{', pos);
                    if (oOpen == std::string::npos || oOpen >= cClose) break;
                    size_t oClose = findMatchingBracket(json, oOpen, '{', '}');
                    if (oClose == std::string::npos || oClose > cClose) break;

                    std::string chunk = json.substr(oOpen, oClose - oOpen + 1);
                    std::string uri, title;
                    if (extractFieldString(chunk, "uri", uri) && !uri.empty() && seenUri.insert(uri).second) {
                        extractFieldString(chunk, "title", title);
                        if (title.empty()) title = uri;
                        sources.emplace_back(std::move(title), std::move(uri));
                    }
                    pos = oClose + 1;
                }
                if (!sources.empty() && !combined.empty()) {
                    combined += "\n\n**Sources:** ";
                    for (size_t i = 0; i < sources.size(); ++i) {
                        if (i > 0) combined += " \u00B7 ";
                        combined += "[" + sources[i].first + "](" + sources[i].second + ")";
                    }
                }
            }
        }

        return utf8Decode(combined);
    }

    // ==================== BINARY PERSISTENCE (QPC2) ====================

    static void writeU32(std::ofstream& f, uint32_t v) { f.write(reinterpret_cast<const char*>(&v), sizeof(v)); }
    static void writeU64(std::ofstream& f, uint64_t v) { f.write(reinterpret_cast<const char*>(&v), sizeof(v)); }
    static void writeI64(std::ofstream& f, int64_t v)  { f.write(reinterpret_cast<const char*>(&v), sizeof(v)); }

    static void writeStr(std::ofstream& f, const std::wstring& ws) {
        std::string u8 = utf8Encode(ws);
        uint32_t len = static_cast<uint32_t>(u8.size());
        writeU32(f, len);
        if (len > 0) f.write(u8.data(), len);
    }

    static bool readU32(std::ifstream& f, uint32_t& v) { return static_cast<bool>(f.read(reinterpret_cast<char*>(&v), sizeof(v))); }
    static bool readU64(std::ifstream& f, uint64_t& v) { return static_cast<bool>(f.read(reinterpret_cast<char*>(&v), sizeof(v))); }
    static bool readI64(std::ifstream& f, int64_t& v)  { return static_cast<bool>(f.read(reinterpret_cast<char*>(&v), sizeof(v))); }

    static bool readStr(std::ifstream& f, std::wstring& out) {
        uint32_t len = 0;
        if (!readU32(f, len) || len > 8 * 1024 * 1024) return false;
        std::string u8(len, '\0');
        if (len > 0 && !f.read(u8.data(), len)) return false;
        out = utf8Decode(u8);
        return true;
    }

    // Caller must hold state_->mu.
    void saveSessionsLocked() const {
        std::wstring tmpPath = state_->sessions_file + L".tmp";
        std::ofstream f(std::filesystem::path(tmpPath), std::ios::binary | std::ios::trunc);
        if (!f) return;

        const char magic[8] = { 'Q', 'P', 'C', '2', '\0', '\0', '\0', '\0' };
        f.write(magic, 8);
        writeU32(f, static_cast<uint32_t>(state_->sessions.size()));

        for (const auto& s : state_->sessions) {
            writeU64(f, s.id);
            writeI64(f, s.created_at);
            writeI64(f, s.updated_at);
            writeStr(f, s.title);
            writeStr(f, s.model_id);
            writeU32(f, static_cast<uint32_t>(s.turns.size()));
            for (const auto& t : s.turns) {
                writeStr(f, t.user_text);
                writeStr(f, t.assistant_text);
                writeU32(f, static_cast<uint32_t>(t.images.size()));
                for (const auto& img : t.images) writeStr(f, img);
            }
        }
        f.flush();
        f.close();

        MoveFileExW(tmpPath.c_str(), state_->sessions_file.c_str(), MOVEFILE_REPLACE_EXISTING);
    }

    void loadSessions() {
        std::lock_guard<std::mutex> lk(state_->mu);
        state_->sessions.clear();

        std::ifstream f(std::filesystem::path(state_->sessions_file), std::ios::binary);
        if (!f) return;

        char magic[8]{};
        if (!f.read(magic, 8)) return;
        if (std::memcmp(magic, "QPC2\0\0\0\0", 8) != 0) return;

        uint32_t count = 0;
        if (!readU32(f, count) || count > 1000) return;

        uint64_t maxId = 0;
        for (uint32_t i = 0; i < count; ++i) {
            ChatSession s;
            uint32_t turnCount = 0;
            if (!readU64(f, s.id) || !readI64(f, s.created_at) || !readI64(f, s.updated_at) ||
                !readStr(f, s.title) || !readStr(f, s.model_id) || !readU32(f, turnCount) || turnCount > 500) {
                break;
            }
            for (uint32_t ti = 0; ti < turnCount; ++ti) {
                ChatTurn t;
                uint32_t imgCount = 0;
                if (!readStr(f, t.user_text) || !readStr(f, t.assistant_text) ||
                    !readU32(f, imgCount) || imgCount > 32) {
                    break;
                }
                for (uint32_t ii = 0; ii < imgCount; ++ii) {
                    std::wstring p;
                    if (!readStr(f, p)) break;
                    if (!p.empty()) t.images.push_back(std::move(p));
                }
                s.turns.push_back(std::move(t));
            }
            if (s.id > maxId) maxId = s.id;
            state_->sessions.push_back(std::move(s));
        }

        state_->next_session_id = maxId + 1;
        std::sort(state_->sessions.begin(), state_->sessions.end(),
            [](const ChatSession& a, const ChatSession& b) { return a.updated_at > b.updated_at; });
    }
};
