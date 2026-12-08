#pragma once
#include <windows.h>
#include <winhttp.h>
#include <thread>
#include <mutex>
#include <atomic>
#include <fstream>
#include <filesystem>
#include <string>
#include <vector>
#include <cstdio>
#include <ctime>
#include "../../core/plugin_api.h"
#include "../../core/config.h"

class QuickAnswerPlugin : public IPlugin {
    struct ChatTurn {
        bool is_user = true;
        std::wstring text;
    };

    AppContext* ctx_ = nullptr;
    std::mutex history_mtx_;
    std::mutex session_mtx_;
    std::vector<ChatTurn> turns_;
    std::atomic<uint64_t> session_id_{ 0 };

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

    static std::string extractJsonStringField(const std::string& json, const std::string& field, size_t startPos = 0) {
        std::string key = "\"" + field + "\"";
        size_t pos = json.find(key, startPos);
        if (pos == std::string::npos) return "";
        pos = json.find(':', pos + key.size());
        if (pos == std::string::npos) return "";
        pos = json.find('"', pos + 1);
        if (pos == std::string::npos) return "";
        pos++; // Skip opening quote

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
                    if (cp < 0x80) {
                        out.push_back((char)cp);
                    } else if (cp < 0x800) {
                        out.push_back((char)(0xC0 | (cp >> 6)));
                        out.push_back((char)(0x80 | (cp & 0x3F)));
                    } else {
                        out.push_back((char)(0xE0 | (cp >> 12)));
                        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
                        out.push_back((char)(0x80 | (cp & 0x3F)));
                    }
                }
            } else {
                out.push_back(c);
            }
        }
        return out;
    }

    static std::wstring formatTranscript(const std::vector<ChatTurn>& list, const std::wstring& pendingNote = L"") {
        std::wstring out;
        for (size_t i = 0; i < list.size(); ++i) {
            if (i > 0) out += L"\n\n";
            out += (list[i].is_user ? L"You: " : L"Gemini: ") + list[i].text;
        }
        if (!pendingNote.empty()) {
            if (!out.empty()) out += L"\n\n";
            out += pendingNote;
        }
        return out;
    }

    static std::string buildContentsJson(const std::vector<ChatTurn>& list) {
        const std::string hint = "Answer concisely in plain text (1-4 short sentences, no markdown formatting): ";
        std::string body = "{\"contents\":[";
        for (size_t i = 0; i < list.size(); ++i) {
            if (i > 0) body += ",";
            std::string role = list[i].is_user ? "user" : "model";
            std::string txt = AppConfig::toUtf8(list[i].text);
            if (i == 0 && list[i].is_user) txt = hint + txt;
            body += "{\"role\":\"" + role + "\",\"parts\":[{\"text\":\"" + jsonEscape(txt) + "\"}]}";
        }
        body += "]}";
        return body;
    }

    void appendChatHistory(const std::wstring& model, const std::wstring& prompt, const std::string& answerUtf8) {
        std::lock_guard<std::mutex> lock(history_mtx_);

        std::time_t now = std::time(nullptr);
        std::tm localTm{};
        localtime_s(&localTm, &now);
        char timeBuf[32]{};
        std::strftime(timeBuf, sizeof(timeBuf), "%Y-%m-%d %H:%M:%S", &localTm);

        std::filesystem::path histPath = std::filesystem::path(AppConfig::getExeDir()) / L"ai_history.txt";
        std::ofstream f(histPath, std::ios::app | std::ios::binary);
        if (!f.is_open()) return;

        f << "============================================================\r\n";
        f << "[" << timeBuf << "] Model: " << AppConfig::toUtf8(model) << "\r\n";
        f << "Q: " << AppConfig::toUtf8(prompt) << "\r\n";
        f << "A: " << answerUtf8 << "\r\n\r\n";
    }

    void fetchGeminiAnswer(const std::wstring& prompt) {
        if (!ctx_ || !ctx_->config || !ctx_->show_answer_card) return;

        std::wstring apiKey = ctx_->config->gemini_api_key;
        std::wstring model = ctx_->config->gemini_model.empty()
            ? L"gemini-3.5-flash-lite"
            : ctx_->config->gemini_model;

        if (apiKey.empty()) {
            ctx_->show_answer_card(
                L"Gemini API Key Required",
                L"Open QuickPalette Settings (click the gear icon) -> AI tab -> paste your Gemini API key and click Save & Apply."
            );
            return;
        }

        uint64_t mySession = session_id_.load();
        std::vector<ChatTurn> snapshot;
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            turns_.push_back({ true, prompt });
            snapshot = turns_;
        }

        ctx_->show_answer_card(
            L"Chat • " + model + L"  (Thinking...)",
            formatTranscript(snapshot, L"Gemini: Thinking...")
        );

        std::thread([this, prompt, apiKey, model, mySession, snapshot]() {
            std::wstring path = L"/v1beta/models/" + model + L":generateContent";
            std::wstring headers = L"Content-Type: application/json\r\nx-goog-api-key: " + apiKey + L"\r\n";
            std::string body = buildContentsJson(snapshot);

            std::string response;
            DWORD statusCode = 0;

            HINTERNET hSession = WinHttpOpen(L"QuickPalette/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
            if (hSession) {
                WinHttpSetTimeouts(hSession, 5000, 5000, 10000, 15000);
                HINTERNET hConnect = WinHttpConnect(hSession, L"generativelanguage.googleapis.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
                if (hConnect) {
                    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", path.c_str(),
                        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
                    if (hRequest) {
                        if (WinHttpSendRequest(hRequest, headers.c_str(), (DWORD)headers.size(),
                            (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0) &&
                            WinHttpReceiveResponse(hRequest, nullptr)) {

                            DWORD sz = sizeof(statusCode);
                            WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &sz, WINHTTP_NO_HEADER_INDEX);

                            DWORD avail = 0;
                            while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                                std::string chunk(avail, '\0');
                                DWORD read = 0;
                                if (WinHttpReadData(hRequest, chunk.data(), avail, &read) && read > 0) {
                                    response.append(chunk.data(), read);
                                }
                            }
                        }
                        WinHttpCloseHandle(hRequest);
                    }
                    WinHttpCloseHandle(hConnect);
                }
                WinHttpCloseHandle(hSession);
            }

            if (session_id_.load() != mySession) return;

            auto showError = [&](const std::wstring& errTitle, const std::wstring& errMsg) {
                std::vector<ChatTurn> cur;
                {
                    std::lock_guard<std::mutex> lock(session_mtx_);
                    if (session_id_.load() != mySession) return;
                    if (!turns_.empty() && turns_.back().is_user && turns_.back().text == prompt) {
                        turns_.pop_back();
                    }
                    cur = turns_;
                }
                ctx_->show_answer_card(errTitle, formatTranscript(cur, L"[Error] " + errMsg));
            };

            if (response.empty()) {
                showError(L"Connection Error", L"Could not reach Gemini. Check your internet connection.");
                return;
            }

            if (statusCode != 200) {
                std::string err = extractJsonStringField(response, "message");
                std::wstring errW = err.empty() ? (L"HTTP Error " + std::to_wstring(statusCode)) : AppConfig::fromUtf8(err);
                showError(L"Gemini API Error (" + model + L")", errW);
                return;
            }

            size_t candPos = response.find("\"candidates\"");
            std::string ans = extractJsonStringField(response, "text", candPos == std::string::npos ? 0 : candPos);
            if (ans.empty()) {
                showError(L"No Answer", L"Gemini returned an empty response.");
                return;
            }

            appendChatHistory(model, prompt, ans);

            std::vector<ChatTurn> updated;
            {
                std::lock_guard<std::mutex> lock(session_mtx_);
                if (session_id_.load() != mySession) return;
                turns_.push_back({ false, AppConfig::fromUtf8(ans) });
                updated = turns_;
            }

            ctx_->show_answer_card(
                L"Chat • " + model + L"  (Enter: send, Ctrl+C: copy last, Esc: close)",
                formatTranscript(updated)
            );
        }).detach();
    }

public:
    std::wstring name() const override { return L"Quick Answer"; }
    void init(AppContext& ctx) override { ctx_ = &ctx; }

    void onPaletteHide() override {
        session_id_.fetch_add(1);
        std::lock_guard<std::mutex> lock(session_mtx_);
        turns_.clear();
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

        std::wstring q = AppConfig::trim(text);
        SearchResult r;
        r.id = L"qa:ask";
        r.title = q.empty() ? L"Type a question and press Enter..." : (L"Ask: \"" + q + L"\"");
        r.subtitle = L"";
        r.category = L"Quick Answer";
        r.badge = L" ? ";
        r.score = 2000;
        r.keep_open = true;
        r.accent = RGB(167, 139, 250);
        r.on_execute = [this, q]() {
            if (!q.empty()) fetchGeminiAnswer(q);
        };
        out.push_back(std::move(r));
    }
};
