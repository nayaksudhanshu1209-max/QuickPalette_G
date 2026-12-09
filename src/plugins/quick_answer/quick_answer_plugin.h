#pragma once
#include <windows.h>
#include <thread>
#include <mutex>
#include <atomic>
#include <fstream>
#include <filesystem>
#include <string>
#include <vector>
#include <cstdio>
#include <ctime>
#include <cstdint>
#include <algorithm>
#include "../../core/plugin_api.h"
#include "../../core/config.h"
#include "../../core/http_utils.h"

class QuickAnswerPlugin : public IPlugin {
    static constexpr wchar_t kQuoteMark = 0x1D;
    static constexpr wchar_t kTurnMark  = 0x1E;
    static constexpr wchar_t kFieldMark = 0x1F;
    static constexpr size_t  kMaxSavedSessions = 50;

    struct ChatTurn {
        bool is_user = true;
        std::wstring text;
    };

    struct SavedSession {
        uint64_t id = 0;
        int64_t updated_at = 0;
        std::wstring model;
        std::vector<ChatTurn> turns;
    };

    AppContext* ctx_ = nullptr;
    std::mutex history_mtx_;
    std::mutex session_mtx_;
    std::vector<ChatTurn> turns_;
    uint64_t active_chat_id_ = 0;
    std::vector<SavedSession> saved_sessions_;

    static std::filesystem::path getSessionsFilePath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"ai_sessions.dat";
    }

    static std::filesystem::path getHistoryTxtPath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"ai_history.txt";
    }

    static void splitQuotedPrompt(const std::wstring& raw, std::wstring& outQuote, std::wstring& outQuestion) {
        outQuote.clear();
        outQuestion = raw;
        if (!raw.empty() && raw[0] == kQuoteMark) {
            size_t endQ = raw.find(kQuoteMark, 1);
            if (endQ != std::wstring::npos) {
                outQuote = AppConfig::trim(raw.substr(1, endQ - 1));
                outQuestion = AppConfig::trim(raw.substr(endQ + 1));
            }
        }
    }

    static std::wstring formatPromptForModel(const std::wstring& raw) {
        std::wstring quote, question;
        splitQuotedPrompt(raw, quote, question);
        if (quote.empty()) return raw;

        std::wstring out = L"Regarding the following excerpt from our conversation:\n> ";
        for (wchar_t c : quote) {
            if (c == L'\r') continue;
            if (c == L'\n') out += L"\n> ";
            else out.push_back(c);
        }
        out += L"\n\n";
        out += question;
        return out;
    }

    static std::string jsonEscape(const std::string& s) {
        std::string out;
        out.reserve(s.size() + 16);
        for (unsigned char c : s) {
            if (c == '"') out += "\\\"";
            else if (c == '\\') out += "\\\\";
            else if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else if (c == '\t') out += "\\t";
            else if (c >= 0x20) out.push_back((char)c);
        }
        return out;
    }

    static void appendUtf8Codepoint(std::string& out, unsigned int cp) {
        if (cp < 0x80) {
            out.push_back((char)cp);
        } else if (cp < 0x800) {
            out.push_back((char)(0xC0 | (cp >> 6)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back((char)(0xE0 | (cp >> 12)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        } else {
            out.push_back((char)(0xF0 | (cp >> 18)));
            out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (cp & 0x3F)));
        }
    }

    static std::string readJsonStringAt(const std::string& json, size_t& pos) {
        std::string out;
        while (pos < json.size()) {
            char c = json[pos++];
            if (c == '"') break;
            if (c == '\\' && pos < json.size()) {
                char e = json[pos++];
                if (e == 'n') out.push_back('\n');
                else if (e == 'r') {}
                else if (e == 't') out.push_back('\t');
                else if (e == '"' || e == '\\' || e == '/') out.push_back(e);
                else if (e == 'u' && pos + 4 <= json.size()) {
                    unsigned int cp = 0;
                    sscanf_s(json.substr(pos, 4).c_str(), "%x", &cp);
                    pos += 4;
                    if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 <= json.size() &&
                        json[pos] == '\\' && json[pos + 1] == 'u') {
                        unsigned int low = 0;
                        sscanf_s(json.substr(pos + 2, 4).c_str(), "%x", &low);
                        if (low >= 0xDC00 && low <= 0xDFFF) {
                            pos += 6;
                            cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                        }
                    }
                    appendUtf8Codepoint(out, cp);
                }
            } else {
                out.push_back(c);
            }
        }
        return out;
    }

    static std::string extractJsonStringField(const std::string& json, const std::string& field, size_t startPos = 0) {
        std::string key = "\"" + field + "\"";
        size_t pos = json.find(key, startPos);
        if (pos == std::string::npos) return "";
        pos = json.find(':', pos + key.size());
        if (pos == std::string::npos) return "";
        pos = json.find('"', pos + 1);
        if (pos == std::string::npos) return "";
        pos++;
        return readJsonStringAt(json, pos);
    }

    static std::string extractGeminiReplyText(const std::string& json) {
        size_t candPos = json.find("\"candidates\"");
        size_t partsPos = json.find("\"parts\"", candPos == std::string::npos ? 0 : candPos);
        if (partsPos == std::string::npos) {
            return extractJsonStringField(json, "text", candPos == std::string::npos ? 0 : candPos);
        }
        size_t arrStart = json.find('[', partsPos);
        if (arrStart == std::string::npos) {
            return extractJsonStringField(json, "text", partsPos);
        }

        std::string result;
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
                    else if (c == '}') {
                        depth--;
                        if (depth == 0) break;
                    }
                }
            }

            std::string partObj = json.substr(objStart, pos - objStart);
            bool isThought = (partObj.find("\"thought\":true") != std::string::npos ||
                              partObj.find("\"thought\": true") != std::string::npos);
            if (!isThought) {
                std::string txt = extractJsonStringField(partObj, "text", 0);
                if (!txt.empty()) result += txt;
            }
        }

        if (result.empty()) {
            return extractJsonStringField(json, "text", candPos == std::string::npos ? 0 : candPos);
        }
        return result;
    }

    static void appendTaggedBlock(std::wstring& out, const wchar_t* tag, const std::wstring& body) {
        out.push_back(kTurnMark);
        out += tag;
        out.push_back(kFieldMark);
        out += body;
    }

    static std::wstring formatTranscript(const std::vector<ChatTurn>& list, const std::wstring& infoNote = L"") {
        std::wstring out;
        for (const auto& turn : list) {
            appendTaggedBlock(out, turn.is_user ? L"USER" : L"AI", turn.text);
        }
        if (!infoNote.empty()) {
            appendTaggedBlock(out, L"INFO", infoNote);
        }
        return out;
    }

    static std::wstring shortModelTag(const std::wstring& model) {
        if (model.rfind(L"gemini-", 0) == 0 && model.size() > 7) {
            return model.substr(7);
        }
        return model;
    }

    static std::wstring makeSingleLineTitle(const std::wstring& raw) {
        std::wstring quote, question;
        splitQuotedPrompt(raw, quote, question);
        const std::wstring& src = !question.empty() ? question : quote;

        std::wstring clean;
        clean.reserve(std::min<size_t>(src.size(), 80));
        bool lastSp = false;
        for (wchar_t c : src) {
            if (c == L'\r' || c == L'\n' || c == L'\t') c = L' ';
            if (c == L' ') {
                if (!clean.empty() && !lastSp) clean.push_back(L' ');
                lastSp = true;
            } else {
                clean.push_back(c);
                lastSp = false;
            }
            if (clean.size() >= 68) {
                clean += L"...";
                break;
            }
        }
        return AppConfig::trim(clean);
    }

    static std::wstring formatRelativeTime(int64_t ts) {
        int64_t now = (int64_t)std::time(nullptr);
        int64_t diff = std::max<int64_t>(0, now - ts);
        if (diff < 60) return L"Just now";
        if (diff < 3600) return std::to_wstring(diff / 60) + L"m ago";
        if (diff < 86400) return std::to_wstring(diff / 3600) + L"h ago";
        if (diff < 172800) return L"Yesterday";

        std::time_t t = (std::time_t)ts;
        std::tm localTm{};
        localtime_s(&localTm, &t);
        wchar_t buf[32]{};
        wcsftime(buf, 32, L"%b %d", &localTm);
        return buf;
    }

    // ==================== PERSISTENT SESSION STORAGE (ai_sessions.dat) ====================
    template <typename T>
    static void writePod(std::ofstream& f, const T& v) {
        f.write(reinterpret_cast<const char*>(&v), sizeof(T));
    }

    template <typename T>
    static bool readPod(std::ifstream& f, T& v) {
        return static_cast<bool>(f.read(reinterpret_cast<char*>(&v), sizeof(T)));
    }

    static void writeString(std::ofstream& f, const std::wstring& ws) {
        std::string utf8 = AppConfig::toUtf8(ws);
        uint32_t len = static_cast<uint32_t>(utf8.size());
        writePod(f, len);
        if (len > 0) f.write(utf8.data(), len);
    }

    static bool readString(std::ifstream& f, std::wstring& out) {
        uint32_t len = 0;
        if (!readPod(f, len) || len > 10 * 1024 * 1024) return false;
        std::string utf8(len, '\0');
        if (len > 0 && !f.read(utf8.data(), len)) return false;
        out = AppConfig::fromUtf8(utf8);
        return true;
    }

    void saveSessionsLocked() {
        std::ofstream f(getSessionsFilePath(), std::ios::binary | std::ios::trunc);
        if (!f.is_open()) return;

        const char magic[4] = { 'Q', 'P', 'C', '1' };
        f.write(magic, 4);

        uint32_t count = static_cast<uint32_t>(std::min(saved_sessions_.size(), kMaxSavedSessions));
        writePod(f, count);
        for (uint32_t i = 0; i < count; ++i) {
            const auto& s = saved_sessions_[i];
            writePod(f, s.id);
            writePod(f, s.updated_at);
            writeString(f, s.model);
            uint32_t tc = static_cast<uint32_t>(s.turns.size());
            writePod(f, tc);
            for (const auto& t : s.turns) {
                uint8_t u = t.is_user ? 1 : 0;
                writePod(f, u);
                writeString(f, t.text);
            }
        }
    }

    void loadSessions() {
        std::lock_guard<std::mutex> lock(history_mtx_);
        saved_sessions_.clear();

        std::ifstream f(getSessionsFilePath(), std::ios::binary);
        if (!f.is_open()) return;

        char magic[4]{};
        if (!f.read(magic, 4) || magic[0] != 'Q' || magic[1] != 'P' || magic[2] != 'C' || magic[3] != '1')
            return;

        uint32_t count = 0;
        if (!readPod(f, count) || count > 200) return;

        for (uint32_t i = 0; i < count; ++i) {
            SavedSession s;
            if (!readPod(f, s.id) || !readPod(f, s.updated_at) || !readString(f, s.model)) break;
            uint32_t tc = 0;
            if (!readPod(f, tc) || tc > 500) break;
            bool ok = true;
            for (uint32_t j = 0; j < tc; ++j) {
                uint8_t u = 1;
                std::wstring txt;
                if (!readPod(f, u) || !readString(f, txt)) { ok = false; break; }
                s.turns.push_back({ u != 0, std::move(txt) });
            }
            if (!ok) break;
            if (!s.turns.empty()) saved_sessions_.push_back(std::move(s));
        }

        std::sort(saved_sessions_.begin(), saved_sessions_.end(), [](const SavedSession& a, const SavedSession& b) {
            return a.updated_at > b.updated_at;
        });
    }

    void upsertSavedSession(uint64_t chatId, const std::wstring& model, const std::vector<ChatTurn>& thread) {
        if (thread.empty()) return;
        std::lock_guard<std::mutex> lock(history_mtx_);

        int64_t now = (int64_t)std::time(nullptr);
        bool updated = false;
        for (auto& s : saved_sessions_) {
            if (s.id == chatId) {
                s.updated_at = now;
                s.model = model;
                s.turns = thread;
                updated = true;
                break;
            }
        }
        if (!updated) {
            SavedSession s;
            s.id = chatId;
            s.updated_at = now;
            s.model = model;
            s.turns = thread;
            saved_sessions_.insert(saved_sessions_.begin(), std::move(s));
        }

        std::sort(saved_sessions_.begin(), saved_sessions_.end(), [](const SavedSession& a, const SavedSession& b) {
            return a.updated_at > b.updated_at;
        });
        if (saved_sessions_.size() > kMaxSavedSessions) {
            saved_sessions_.resize(kMaxSavedSessions);
        }
        saveSessionsLocked();
    }

    void appendChatHistoryTxt(const std::wstring& model, const std::wstring& prompt, const std::string& answerUtf8) {
        std::lock_guard<std::mutex> lock(history_mtx_);

        std::time_t now = std::time(nullptr);
        std::tm localTm{};
        localtime_s(&localTm, &now);
        char timeBuf[32]{};
        std::strftime(timeBuf, sizeof(timeBuf), "%Y-%m-%d %H:%M:%S", &localTm);

        std::ofstream f(getHistoryTxtPath(), std::ios::app | std::ios::binary);
        if (!f.is_open()) return;

        std::wstring quote, question;
        splitQuotedPrompt(prompt, quote, question);

        f << "============================================================\r\n";
        f << "[" << timeBuf << "] Model: " << AppConfig::toUtf8(model) << "\r\n";
        if (!quote.empty()) {
            f << "Quoted: " << AppConfig::toUtf8(quote) << "\r\n";
        }
        f << "Q: " << AppConfig::toUtf8(question) << "\r\n";
        f << "A: " << answerUtf8 << "\r\n\r\n";
    }

    void openSavedSession(uint64_t chatId) {
        if (!ctx_ || !ctx_->show_answer_card) return;

        SavedSession found;
        bool ok = false;
        {
            std::lock_guard<std::mutex> lock(history_mtx_);
            for (const auto& s : saved_sessions_) {
                if (s.id == chatId) {
                    found = s;
                    ok = true;
                    break;
                }
            }
        }
        if (!ok || found.turns.empty()) return;

        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            active_chat_id_ = found.id;
            turns_ = found.turns;
        }

        std::wstring activeModel = (ctx_->config && !ctx_->config->gemini_model.empty())
            ? ctx_->config->gemini_model
            : (found.model.empty() ? L"gemini-3.5-flash-lite" : found.model);

        ctx_->show_answer_card(shortModelTag(activeModel), formatTranscript(found.turns));
    }

    void deleteSavedSession(uint64_t chatId) {
        {
            std::lock_guard<std::mutex> lock(history_mtx_);
            saved_sessions_.erase(
                std::remove_if(saved_sessions_.begin(), saved_sessions_.end(),
                    [chatId](const SavedSession& s) { return s.id == chatId; }),
                saved_sessions_.end()
            );
            saveSessionsLocked();
        }
        if (ctx_ && ctx_->refresh_results) ctx_->refresh_results();
    }

    static std::string buildRequestJson(const std::vector<ChatTurn>& list) {
        const std::string sysPrompt =
            "Respond using text and Markdown only. Do not generate, embed, or attach images, audio, video, or downloadable files.";

        std::string body = "{\"systemInstruction\":{\"parts\":[{\"text\":\"" + jsonEscape(sysPrompt) + "\"}]},\"contents\":[";
        for (size_t i = 0; i < list.size(); ++i) {
            if (i > 0) body += ",";
            std::string role = list[i].is_user ? "user" : "model";
            std::wstring contentW = list[i].is_user ? formatPromptForModel(list[i].text) : list[i].text;
            std::string txt = AppConfig::toUtf8(contentW);
            body += "{\"role\":\"" + role + "\",\"parts\":[{\"text\":\"" + jsonEscape(txt) + "\"}]}";
        }
        body += "]}";
        return body;
    }

    void fetchGeminiAnswer(const std::wstring& prompt) {
        if (!ctx_ || !ctx_->config || !ctx_->show_answer_card) return;

        std::wstring apiKey = HttpUtils::sanitizeApiKey(ctx_->config->gemini_api_key);
        std::wstring model = ctx_->config->gemini_model.empty()
            ? L"gemini-3.5-flash-lite"
            : ctx_->config->gemini_model;

        if (apiKey.empty()) {
            std::wstring msg;
            appendTaggedBlock(msg, L"INFO",
                L"Open QuickPalette Settings (click the gear icon or press Ctrl+,) -> AI & Clipboard -> paste your Gemini API key and click Save & Apply.");
            ctx_->show_answer_card(L"API Key Needed", msg);
            return;
        }

        uint64_t chatId = 0;
        std::vector<ChatTurn> snapshot;
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            if (active_chat_id_ == 0) {
                active_chat_id_ = (static_cast<uint64_t>(std::time(nullptr)) << 16) ^ (GetTickCount64() & 0xFFFF);
            }
            chatId = active_chat_id_;
            turns_.push_back({ true, prompt });
            snapshot = turns_;
        }

        // Persist the query right away so it is never lost even if the palette closes mid-request
        upsertSavedSession(chatId, model, snapshot);

        ctx_->show_answer_card(
            shortModelTag(model) + L" \u00B7 Thinking...",
            formatTranscript(snapshot, L"Thinking...")
        );

        std::thread([this, prompt, apiKey, model, chatId, snapshot]() {
            std::wstring path = L"/v1beta/models/" + model + L":generateContent";
            std::vector<std::string> headers = {
                "Content-Type: application/json",
                "x-goog-api-key: " + AppConfig::toUtf8(apiKey)
            };
            std::string body = buildRequestJson(snapshot);

            std::string response;
            DWORD statusCode = 0;
            std::wstring netErr;

            bool ok = HttpUtils::httpsRequest(
                L"POST",
                L"generativelanguage.googleapis.com",
                path,
                headers,
                body,
                60,
                response,
                statusCode,
                netErr
            );

            auto showError = [&](const std::wstring& errTitle, const std::wstring& errMsg) {
                bool stillActive = false;
                std::vector<ChatTurn> cur;
                {
                    std::lock_guard<std::mutex> lock(session_mtx_);
                    if (active_chat_id_ == chatId) {
                        stillActive = true;
                        if (!turns_.empty() && turns_.back().is_user && turns_.back().text == prompt) {
                            turns_.pop_back();
                        }
                        cur = turns_;
                    }
                }
                if (stillActive && ctx_ && ctx_->show_answer_card) {
                    ctx_->show_answer_card(errTitle, formatTranscript(cur, L"[Error] " + errMsg));
                }
            };

            if (!ok) {
                showError(L"Connection Error", netErr);
                return;
            }

            if (statusCode != 200) {
                std::string err = extractJsonStringField(response, "message");
                std::wstring errW = err.empty() ? (L"HTTP Error " + std::to_wstring(statusCode)) : AppConfig::fromUtf8(err);
                showError(L"API Error", errW);
                return;
            }

            std::string ans = extractGeminiReplyText(response);
            if (ans.empty()) {
                showError(L"Empty Reply", L"Model returned an empty response.");
                return;
            }

            // Always log & save in the background — even if the user closed the palette while thinking
            appendChatHistoryTxt(model, prompt, ans);
            std::wstring ansW = AppConfig::fromUtf8(ans);

            bool stillActive = false;
            std::vector<ChatTurn> updated;
            {
                std::lock_guard<std::mutex> lock(session_mtx_);
                if (active_chat_id_ == chatId) {
                    stillActive = true;
                    turns_.push_back({ false, ansW });
                    updated = turns_;
                }
            }

            if (stillActive) {
                upsertSavedSession(chatId, model, updated);
                if (ctx_ && ctx_->show_answer_card) {
                    ctx_->show_answer_card(shortModelTag(model), formatTranscript(updated));
                }
            } else {
                // Palette was reset or switched to another chat while thinking: still store full reply in saved session
                std::vector<ChatTurn> bgCompleted = snapshot;
                bgCompleted.push_back({ false, ansW });
                upsertSavedSession(chatId, model, bgCompleted);
            }
        }).detach();
    }

public:
    std::wstring name() const override { return L"Quick Answer"; }

    void init(AppContext& ctx) override {
        ctx_ = &ctx;
        loadSessions();
    }

    void onConfigReload(AppContext& ctx) override {
        ctx_ = &ctx;
        loadSessions();
    }

    // Only resets the active foreground pointer; in-flight requests still finish & save in background
    void onPaletteHide() override {
        std::lock_guard<std::mutex> lock(session_mtx_);
        turns_.clear();
        active_chat_id_ = 0;
    }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        if (trigger == L"?") {
            return ChipInfo{ L"?", L"Ask", RGB(167, 139, 250) };
        }
        return std::nullopt;
    }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (!active_chip.has_value() || active_chip->trigger != L"?") return;

        std::wstring quote, question;
        splitQuotedPrompt(text, quote, question);
        std::wstring q = AppConfig::trim(question);

        if (!q.empty()) {
            SearchResult r;
            r.id = L"qa:ask";
            r.title = quote.empty() ? (L"Ask: \"" + q + L"\"") : (L"Reply: \"" + q + L"\"");
            r.subtitle = L"";
            r.category = L"Quick Answer";
            r.badge = L"?";
            r.score = 3000;
            r.keep_open = true;
            r.accent = RGB(167, 139, 250);
            std::wstring fullPayload = text;
            r.on_execute = [this, fullPayload]() { fetchGeminiAnswer(fullPayload); };
            out.push_back(std::move(r));
            return;
        }

        // Empty search box -> show saved recent chats right inside the palette
        std::vector<SavedSession> snap;
        {
            std::lock_guard<std::mutex> lock(history_mtx_);
            snap = saved_sessions_;
        }

        if (snap.empty()) {
            SearchResult r;
            r.id = L"qa:ask";
            r.title = L"Type a question and press Enter...";
            r.subtitle = L"";
            r.category = L"Quick Answer";
            r.badge = L"?";
            r.score = 2000;
            r.keep_open = true;
            r.accent = RGB(167, 139, 250);
            out.push_back(std::move(r));
            return;
        }

        size_t limit = std::min<size_t>(snap.size(), 8);
        for (size_t i = 0; i < limit; ++i) {
            const auto& sess = snap[i];
            std::wstring firstPrompt = L"Untitled Chat";
            for (const auto& t : sess.turns) {
                if (t.is_user && !t.text.empty()) {
                    firstPrompt = makeSingleLineTitle(t.text);
                    break;
                }
            }

            size_t msgCount = sess.turns.size();
            std::wstring meta = formatRelativeTime(sess.updated_at) + L" \u00B7 " +
                std::to_wstring(msgCount) + (msgCount == 1 ? L" msg" : L" msgs");

            SearchResult r;
            r.id = L"qa:hist:" + std::to_wstring(sess.id);
            r.title = firstPrompt;
            r.subtitle = meta;
            r.category = L"Recent Chats";
            r.badge = L"CHAT";
            r.score = 2500 - static_cast<int>(i);
            r.keep_open = true;
            r.accent = RGB(167, 139, 250);
            uint64_t sid = sess.id;
            r.on_execute = [this, sid]() { openSavedSession(sid); };
            r.on_delete  = [this, sid]() { deleteSavedSession(sid); };
            out.push_back(std::move(r));
        }
    }
};
