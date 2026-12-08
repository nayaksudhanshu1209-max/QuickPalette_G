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

    static std::wstring sanitizeApiKey(const std::wstring& raw) {
        std::wstring clean;
        clean.reserve(raw.size());
        for (wchar_t c : raw) {
            if (c >= 33 && c <= 126 && c != L'"' && c != L'\'') {
                clean.push_back(c);
            }
        }
        return clean;
    }

    static std::wstring describeWinHttpError(DWORD err, const wchar_t* stage) {
        if (err == 12007) return L"DNS failed (12007) - cannot resolve generativelanguage.googleapis.com.";
        if (err == 12002) return L"Connection timed out (12002) at " + std::wstring(stage) + L".";
        if (err == 12029) return L"Cannot connect (12029) - blocked by firewall, proxy, or offline.";
        if (err == 12175) return L"TLS/SSL handshake failed (12175) - check system date/time or VPN.";
        return L"WinHTTP error " + std::to_wstring(err) + L" at " + std::wstring(stage) + L".";
    }

    static bool runWinHttpPost(const std::wstring& host, const std::wstring& path,
                               const std::wstring& headers, const std::string& body,
                               std::string& outBody, DWORD& outStatus,
                               DWORD& outErr, const wchar_t*& outStage) {
        static constexpr DWORD kTls12 = 0x00000800;
        static constexpr DWORD kTls13 = 0x00002000;
        const DWORD accessModes[2] = { WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_ACCESS_TYPE_NO_PROXY };

        outBody.clear();
        outStatus = 0;
        outErr = 0;
        outStage = L"Open";

        for (int attempt = 0; attempt < 2; ++attempt) {
            HINTERNET hSession = WinHttpOpen(L"QuickPalette/1.0", accessModes[attempt],
                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
            if (!hSession) {
                outErr = GetLastError();
                outStage = L"Open";
                continue;
            }

            DWORD prot = kTls12 | kTls13;
            if (!WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &prot, sizeof(prot))) {
                prot = kTls12;
                WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &prot, sizeof(prot));
            }
            WinHttpSetTimeouts(hSession, 10000, 10000, 15000, 60000);

            bool ok = false;
            HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
            if (!hConnect) {
                outErr = GetLastError();
                outStage = L"Connect";
            } else {
                HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", path.c_str(),
                    nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
                if (!hRequest) {
                    outErr = GetLastError();
                    outStage = L"OpenRequest";
                } else {
                    if (!WinHttpSendRequest(hRequest, headers.c_str(), (DWORD)-1L,
                            (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0)) {
                        outErr = GetLastError();
                        outStage = L"SendRequest";
                    } else if (!WinHttpReceiveResponse(hRequest, nullptr)) {
                        outErr = GetLastError();
                        outStage = L"ReceiveResponse";
                    } else {
                        DWORD sz = sizeof(outStatus);
                        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &sz, WINHTTP_NO_HEADER_INDEX);

                        DWORD avail = 0;
                        while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                            std::string chunk(avail, '\0');
                            DWORD read = 0;
                            if (WinHttpReadData(hRequest, chunk.data(), avail, &read) && read > 0) {
                                outBody.append(chunk.data(), read);
                            }
                        }
                        ok = true;
                    }
                    WinHttpCloseHandle(hRequest);
                }
                WinHttpCloseHandle(hConnect);
            }
            WinHttpCloseHandle(hSession);
            if (ok) return true;
        }
        return false;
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

    static std::wstring formatTranscript(const std::vector<ChatTurn>& list, const std::wstring& infoNote = L"") {
        std::wstring out;
        for (const auto& turn : list) {
            out += turn.is_user ? L"\x1EUSER\x1F" : L"\x1EAI\x1F";
            out += turn.text;
        }
        if (!infoNote.empty()) {
            out += L"\x1EINFO\x1F";
            out += infoNote;
        }
        return out;
    }

    static std::string buildRequestJson(const std::vector<ChatTurn>& list) {
        const std::string sysPrompt =
            "You are a helpful AI assistant inside QuickPalette on Windows. "
            "Give complete, natural, well-structured answers with no artificial length limit. "
            "Use standard Markdown formatting whenever helpful (headings, bold, italics, bullet or numbered lists, tables, blockquotes, and fenced code blocks). "
            "Respond using text only: do not generate, embed, or attach media files, images, audio, video, or downloadable files.";

        std::string body = "{\"systemInstruction\":{\"parts\":[{\"text\":\"" + jsonEscape(sysPrompt) + "\"}]},\"contents\":[";
        for (size_t i = 0; i < list.size(); ++i) {
            if (i > 0) body += ",";
            std::string role = list[i].is_user ? "user" : "model";
            std::string txt = AppConfig::toUtf8(list[i].text);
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

        std::wstring apiKey = sanitizeApiKey(ctx_->config->gemini_api_key);
        std::wstring model = ctx_->config->gemini_model.empty()
            ? L"gemini-3.5-flash-lite"
            : ctx_->config->gemini_model;

        if (apiKey.empty()) {
            ctx_->show_answer_card(
                L"Gemini API Key Required",
                L"\x1EINFO\x1FOpen QuickPalette Settings (click the gear icon) -> AI tab -> paste your Gemini API key and click Save & Apply."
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
            formatTranscript(snapshot, L"Thinking...")
        );

        std::thread([this, prompt, apiKey, model, mySession, snapshot]() {
            std::wstring path = L"/v1beta/models/" + model + L":generateContent";
            std::wstring headers = L"Content-Type: application/json\r\nx-goog-api-key: " + apiKey + L"\r\n";
            std::string body = buildRequestJson(snapshot);

            std::string response;
            DWORD statusCode = 0;
            DWORD lastErr = 0;
            const wchar_t* errStage = L"Open";

            bool ok = runWinHttpPost(L"generativelanguage.googleapis.com", path, headers, body,
                response, statusCode, lastErr, errStage);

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

            if (!ok) {
                showError(L"Connection Error", describeWinHttpError(lastErr, errStage));
                return;
            }

            if (statusCode != 200) {
                std::string err = extractJsonStringField(response, "message");
                std::wstring errW = err.empty() ? (L"HTTP Error " + std::to_wstring(statusCode)) : AppConfig::fromUtf8(err);
                showError(L"Gemini API Error (" + model + L")", errW);
                return;
            }

            std::string ans = extractGeminiReplyText(response);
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
