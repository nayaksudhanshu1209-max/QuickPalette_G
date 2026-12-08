#pragma once
#include <windows.h>
#include <winhttp.h>
#include <thread>
#include <mutex>
#include <fstream>
#include <filesystem>
#include <string>
#include <vector>
#include <cstdio>
#include <ctime>
#include "../../core/plugin_api.h"
#include "../../core/config.h"

class QuickAnswerPlugin : public IPlugin {
    AppContext* ctx_ = nullptr;
    std::mutex history_mtx_;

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

        ctx_->show_answer_card(L"Thinking (" + model + L")...", L"Asking Gemini...");

        std::thread([this, prompt, apiKey, model]() {
            std::wstring path = L"/v1beta/models/" + model + L":generateContent";
            std::wstring headers = L"Content-Type: application/json\r\nx-goog-api-key: " + apiKey + L"\r\n";

            std::string systemHint = "Answer concisely in plain text (1-4 short sentences, no markdown formatting): ";
            std::string body = "{\"contents\":[{\"parts\":[{\"text\":\"" +
                jsonEscape(systemHint + AppConfig::toUtf8(prompt)) + "\"}]}]}";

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

            if (response.empty()) {
                ctx_->show_answer_card(L"Connection Error", L"Could not reach Gemini. Check your internet connection.");
                return;
            }

            if (statusCode != 200) {
                std::string err = extractJsonStringField(response, "message");
                std::wstring errW = err.empty() ? (L"HTTP Error " + std::to_wstring(statusCode)) : AppConfig::fromUtf8(err);
                ctx_->show_answer_card(L"Gemini API Error (" + model + L")", errW);
                return;
            }

            size_t candPos = response.find("\"candidates\"");
            std::string ans = extractJsonStringField(response, "text", candPos == std::string::npos ? 0 : candPos);
            if (ans.empty()) {
                ctx_->show_answer_card(L"No Answer", L"Gemini returned an empty response.");
            } else {
                appendChatHistory(model, prompt, ans);
                ctx_->show_answer_card(L"Answer • " + model + L"  (Enter / Ctrl+C to copy, Esc to close)", AppConfig::fromUtf8(ans));
            }
        }).detach();
    }

public:
    std::wstring name() const override { return L"Quick Answer"; }
    void init(AppContext& ctx) override { ctx_ = &ctx; }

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
