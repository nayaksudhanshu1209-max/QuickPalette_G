#pragma once
#include <windows.h>
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <unordered_map>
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
#include "../../core/shell_utils.h"

class QuickAnswerPlugin : public IPlugin {
    static constexpr wchar_t kImgMark   = 0x1C;
    static constexpr wchar_t kQuoteMark = 0x1D;
    static constexpr wchar_t kTurnMark  = 0x1E;
    static constexpr wchar_t kFieldMark = 0x1F;
    static constexpr size_t  kMaxSavedSessions = 50;
    static constexpr size_t  kMaxPromptImages  = 5;
    static constexpr wchar_t kGeminiHost[] = L"generativelanguage.googleapis.com";
    static constexpr wchar_t kGroqHost[]   = L"api.groq.com";
    static constexpr wchar_t kNvidiaHost[] = L"integrate.api.nvidia.com";

    struct ChatTurn {
        bool is_user = true;
        std::wstring text;
        std::vector<std::wstring> images; // User-attached disk paths under ai_images/
    };

    struct SavedSession {
        uint64_t id = 0;
        int64_t updated_at = 0;
        std::wstring model;
        std::vector<ChatTurn> turns;
    };

    struct ModelTarget {
        int provider = 0; // 0 = Gemini, 1 = Groq, 2 = NVIDIA NIM
        std::wstring model;
    };

    struct ActiveJob {
        uint64_t chat_id = 0;
        uint64_t req_id = 0;
        std::shared_ptr<std::atomic<bool>> cancel_flag;
        std::wstring model_label;   // e.g. "llama-3.3-70b · 1/40m"
        std::wstring status_tag;    // e.g. "Thinking...", "Reasoning...", "Streaming...", "Switching..."
        std::wstring status_note;   // info banner while no reply text yet
        std::wstring partial_text;  // streamed text accumulated so far
        std::vector<ChatTurn> base_turns; // full turn snapshot including the pending user prompt
    };

    AppContext* ctx_ = nullptr;
    std::mutex history_mtx_;
    mutable std::mutex session_mtx_;
    std::mutex model_mtx_;
    std::vector<ChatTurn> turns_;
    uint64_t active_chat_id_ = 0;
    uint64_t active_chat_req_id_ = 0;
    std::unordered_map<uint64_t, ActiveJob> active_jobs_;
    std::atomic<uint64_t> req_seq_{ 0 };
    std::atomic<bool> bg_fetching_models_{ false };
    std::vector<SavedSession> saved_sessions_;

    static bool sleepInterruptible(int totalMs, const std::shared_ptr<std::atomic<bool>>& cancelFlag) {
        int remaining = totalMs;
        while (remaining > 0) {
            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) return false;
            int chunk = std::min(remaining, 40);
            std::this_thread::sleep_for(std::chrono::milliseconds(chunk));
            remaining -= chunk;
        }
        return !(cancelFlag && cancelFlag->load(std::memory_order_relaxed));
    }

    static std::wstring buildLiveJobTranscript(const ActiveJob& job) {
        if (!job.partial_text.empty()) {
            std::vector<ChatTurn> live = job.base_turns;
            live.push_back({ false, job.partial_text, {} });
            return formatTranscript(live);
        }
        return formatTranscript(job.base_turns, job.status_note.empty() ? L"Thinking..." : job.status_note);
    }

    // Per-(provider|model) cooldown & EMA time-to-first-token (ms) maps for fast, smart failover
    std::unordered_map<std::wstring, ULONGLONG> model_cooldown_until_;
    std::unordered_map<std::wstring, double> model_ttft_ema_ms_;

    static std::filesystem::path getSessionsFilePath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"ai_sessions.dat";
    }

    static std::filesystem::path getHistoryTxtPath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"ai_history.txt";
    }

    static std::filesystem::path getAiImagesDir() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"ai_images";
    }

    static std::string toLowerAscii(std::string s) {
        for (char& c : s) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return s;
    }

    static std::string toUpperAscii(std::string s) {
        for (char& c : s) {
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        }
        return s;
    }

    static std::wstring cooldownKey(int provider, const std::wstring& model) {
        const wchar_t* pref = (provider == 1) ? L"groq|" : ((provider == 2) ? L"nvidia|" : L"gemini|");
        return std::wstring(pref) + toLower(model);
    }

    // ==================== PAYLOAD & JSON HELPERS ====================
    static void parseIncomingPayload(const std::wstring& raw,
                                     std::vector<std::wstring>& outImages,
                                     std::wstring& outQuote,
                                     std::wstring& outQuestion) {
        outImages.clear();
        outQuote.clear();
        outQuestion.clear();
        size_t pos = 0;

        if (pos < raw.size() && raw[pos] == kImgMark) {
            size_t endI = raw.find(kImgMark, pos + 1);
            if (endI != std::wstring::npos) {
                std::wstring joined = raw.substr(pos + 1, endI - pos - 1);
                size_t cur = 0;
                while (cur <= joined.size() && outImages.size() < kMaxPromptImages) {
                    size_t sep = joined.find(kFieldMark, cur);
                    std::wstring p = (sep == std::wstring::npos) ? joined.substr(cur) : joined.substr(cur, sep - cur);
                    p = AppConfig::trim(p);
                    if (!p.empty()) outImages.push_back(std::move(p));
                    if (sep == std::wstring::npos) break;
                    cur = sep + 1;
                }
                pos = endI + 1;
            }
        }

        if (pos < raw.size() && raw[pos] == kQuoteMark) {
            size_t endQ = raw.find(kQuoteMark, pos + 1);
            if (endQ != std::wstring::npos) {
                outQuote = AppConfig::trim(raw.substr(pos + 1, endQ - pos - 1));
                pos = endQ + 1;
            }
        }

        outQuestion = AppConfig::trim(raw.substr(pos));
    }

    static std::wstring formatPromptForModel(const std::wstring& rawText) {
        std::vector<std::wstring> dummyImgs;
        std::wstring quote, question;
        parseIncomingPayload(rawText, dummyImgs, quote, question);

        if (quote.empty()) return question;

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

    static void skipJsonWs(const std::string& json, size_t& pos) {
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n'))
            pos++;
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
                    else if (ch == close) {
                        depth--;
                        if (depth == 0) break;
                    }
                }
            }
        } else {
            while (pos < json.size() && json[pos] != ',' && json[pos] != '}' && json[pos] != ']')
                pos++;
        }
    }

    // Safe depth-1 JSON object lookup: skips string contents & nested objects so embedded quotes never spoof keys
    static bool findTopLevelFieldPos(const std::string& obj, const std::string& targetKey, size_t& outValPos) {
        size_t pos = 0;
        skipJsonWs(obj, pos);
        if (pos >= obj.size() || obj[pos] != '{') return false;
        pos++;
        while (pos < obj.size()) {
            skipJsonWs(obj, pos);
            if (pos >= obj.size() || obj[pos] == '}') return false;
            if (obj[pos] == ',') { pos++; continue; }
            if (obj[pos] != '"') { pos++; continue; }
            pos++;
            std::string key = readJsonStringAt(obj, pos);
            skipJsonWs(obj, pos);
            if (pos >= obj.size() || obj[pos] != ':') return false;
            pos++;
            skipJsonWs(obj, pos);
            if (key == targetKey) {
                outValPos = pos;
                return true;
            }
            skipJsonValue(obj, pos);
        }
        return false;
    }

    static std::string extractTopLevelString(const std::string& obj, const std::string& targetKey) {
        size_t valPos = 0;
        if (!findTopLevelFieldPos(obj, targetKey, valPos)) return "";
        if (valPos >= obj.size() || obj[valPos] != '"') return "";
        valPos++;
        return readJsonStringAt(obj, valPos);
    }

    // True ONLY if the SSE JSON payload actually has a top-level "error": { ... } object (never "error": null or text!)
    static bool hasTopLevelErrorObject(const std::string& json) {
        size_t valPos = 0;
        if (!findTopLevelFieldPos(json, "error", valPos)) return false;
        return (valPos < json.size() && objCharIsObjectOrString(json[valPos]));
    }

    static bool objCharIsObjectOrString(char c) {
        return c == '{' || c == '"';
    }

    static std::string extractJsonStringField(const std::string& json, const std::string& field, size_t startPos = 0) {
        std::string key = "\"" + field + "\"";
        size_t pos = json.find(key, startPos);
        if (pos == std::string::npos) return "";
        pos = json.find(':', pos + key.size());
        if (pos == std::string::npos) return "";
        pos++;
        skipJsonWs(json, pos);
        if (pos >= json.size() || json[pos] != '"') return "";
        pos++;
        return readJsonStringAt(json, pos);
    }

    static std::string extractGeminiReplyText(const std::string& json) {
        std::string text;
        size_t candPos = json.find("\"candidates\"");
        size_t partsPos = json.find("\"parts\"", candPos == std::string::npos ? 0 : candPos);
        if (partsPos == std::string::npos) {
            return extractJsonStringField(json, "text", candPos == std::string::npos ? 0 : candPos);
        }
        size_t arrStart = json.find('[', partsPos);
        if (arrStart == std::string::npos) {
            return extractJsonStringField(json, "text", partsPos);
        }

        bool skippedThought = false;
        size_t pos = arrStart + 1;
        while (pos < json.size()) {
            while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\n' || json[pos] == '\r' || json[pos] == '\t' || json[pos] == ','))
                pos++;
            if (pos >= json.size() || json[pos] == ']') break;
            if (json[pos] != '{') { pos++; continue; }

            size_t objStart = pos;
            skipJsonValue(json, pos);
            std::string partObj = json.substr(objStart, pos - objStart);

            size_t thPos = 0;
            if (findTopLevelFieldPos(partObj, "thought", thPos) && partObj.compare(thPos, 4, "true") == 0) {
                skippedThought = true;
                continue;
            }

            std::string txt = extractTopLevelString(partObj, "text");
            if (!txt.empty()) text += txt;
        }

        if (text.empty() && !skippedThought) {
            text = extractJsonStringField(json, "text", candPos == std::string::npos ? 0 : candPos);
        }
        return text;
    }

    // Extracts text whether the field is a plain JSON string OR a list of {"text": "..."} / string chunks (e.g. Kimi K2.6 on NIM)
    static std::string extractTopLevelStringOrParts(const std::string& obj, const std::string& targetKey) {
        size_t valPos = 0;
        if (!findTopLevelFieldPos(obj, targetKey, valPos) || valPos >= obj.size()) return "";
        if (obj[valPos] == '"') {
            valPos++;
            return readJsonStringAt(obj, valPos);
        }
        if (obj[valPos] == '[') {
            std::string acc;
            size_t pos = valPos + 1;
            while (pos < obj.size()) {
                skipJsonWs(obj, pos);
                if (pos >= obj.size() || obj[pos] == ']') break;
                if (obj[pos] == ',') { pos++; continue; }
                if (obj[pos] == '"') {
                    pos++;
                    acc += readJsonStringAt(obj, pos);
                } else if (obj[pos] == '{') {
                    size_t st = pos;
                    skipJsonValue(obj, pos);
                    std::string item = obj.substr(st, pos - st);
                    std::string t = extractTopLevelString(item, "text");
                    if (t.empty()) t = extractTopLevelString(item, "content");
                    if (t.empty()) t = extractTopLevelString(item, "thinking");
                    acc += t;
                } else {
                    skipJsonValue(obj, pos);
                }
            }
            return acc;
        }
        return "";
    }

    static void extractGroqDelta(const std::string& json, std::string& outContent, std::string& outReasoning) {
        outContent.clear();
        outReasoning.clear();

        size_t choicesVal = 0;
        if (!findTopLevelFieldPos(json, "choices", choicesVal) || choicesVal >= json.size() || json[choicesVal] != '[') {
            return;
        }
        size_t pos = choicesVal + 1;
        skipJsonWs(json, pos);
        if (pos >= json.size() || json[pos] != '{') return;

        size_t choiceStart = pos;
        skipJsonValue(json, pos);
        std::string choiceObj = json.substr(choiceStart, pos - choiceStart);

        size_t deltaVal = 0;
        if (!findTopLevelFieldPos(choiceObj, "delta", deltaVal)) {
            if (!findTopLevelFieldPos(choiceObj, "message", deltaVal)) return;
        }
        if (deltaVal >= choiceObj.size() || choiceObj[deltaVal] != '{') return;

        size_t dPos = deltaVal;
        skipJsonValue(choiceObj, dPos);
        std::string deltaObj = choiceObj.substr(deltaVal, dPos - deltaVal);

        outContent = extractTopLevelStringOrParts(deltaObj, "content");
        outReasoning = extractTopLevelStringOrParts(deltaObj, "reasoning");
        if (outReasoning.empty()) {
            outReasoning = extractTopLevelStringOrParts(deltaObj, "reasoning_content");
        }
    }

    // Strips <think>...</think> blocks (including in-progress streaming <think> blocks) when reasoning is hidden
    static std::string stripThinkTags(const std::string& raw) {
        std::string out;
        out.reserve(raw.size());
        size_t pos = 0;
        while (pos < raw.size()) {
            size_t open = raw.find("<think>", pos);
            if (open == std::string::npos) {
                out.append(raw, pos, std::string::npos);
                break;
            }
            out.append(raw, pos, open - pos);
            size_t close = raw.find("</think>", open + 7);
            if (close == std::string::npos) {
                // Still streaming inside <think>...</think>; hide until closing tag arrives
                break;
            }
            pos = close + 8;
            while (pos < raw.size() && (raw[pos] == '\n' || raw[pos] == '\r')) pos++;
        }
        return out;
    }

    // Strips OpenAI/Groq browser_search inline citation markers like 【1†L61-L63】 (UTF-8: E3 80 90 ... E2 80 A0 ... E3 80 91)
    static std::string stripGroqCitations(const std::string& raw) {
        static const std::string kOpen   = "\xE3\x80\x90"; // 【
        static const std::string kClose  = "\xE3\x80\x91"; // 】
        static const std::string kDagger = "\xE2\x80\xA0"; // †

        std::string out;
        out.reserve(raw.size());
        size_t pos = 0;
        while (pos < raw.size()) {
            size_t open = raw.find(kOpen, pos);
            if (open == std::string::npos) {
                out.append(raw, pos, std::string::npos);
                break;
            }
            out.append(raw, pos, open - pos);
            size_t close = raw.find(kClose, open + kOpen.size());
            if (close == std::string::npos) {
                // Incomplete citation tag still streaming at end of buffer — hold back cleanly
                size_t rem = raw.size() - open;
                if (rem <= 40) break;
                out.append(raw, open, std::string::npos);
                break;
            }
            std::string inner = raw.substr(open + kOpen.size(), close - (open + kOpen.size()));
            bool looksLikeCitation = (inner.find(kDagger) != std::string::npos) ||
                                     (!inner.empty() && inner.size() <= 16 &&
                                      inner.find_first_not_of("0123456789L-,: ") == std::string::npos);
            if (looksLikeCitation) {
                // Trim a single leftover space before punctuation if citation sat between word and punctuation
                pos = close + kClose.size();
                if (!out.empty() && out.back() == ' ' && pos < raw.size() &&
                    (raw[pos] == '.' || raw[pos] == ',' || raw[pos] == ';' || raw[pos] == ':' || raw[pos] == ')' || raw[pos] == ']')) {
                    out.pop_back();
                }
            } else {
                out.append(raw, open, (close + kClose.size()) - open);
                pos = close + kClose.size();
            }
        }
        return out;
    }

    static std::string composeGroqDisplayUtf8(const std::string& reasoning, const std::string& content,
                                              bool showReasoning, bool fallbackReasoningIfEmpty = false) {
        std::string cleanContent = stripGroqCitations(showReasoning ? content : stripThinkTags(content));
        std::string cleanReason = stripGroqCitations(reasoning);
        if (!showReasoning) {
            if (!cleanContent.empty() || !fallbackReasoningIfEmpty || cleanReason.empty()) {
                return cleanContent;
            }
            // Reasoning model exhausted budget before emitting final content: surface reasoning cleanly instead of failing
            return "> *Thinking (hit token limit before final summary):*\n\n" + cleanReason;
        }
        if (cleanReason.empty()) return cleanContent;
        std::string out = "> *Thinking:* ";
        for (char c : cleanReason) {
            if (c == '\r') continue;
            if (c == '\n') out += "\n> ";
            else out.push_back(c);
        }
        if (!cleanContent.empty()) {
            out += "\n\n" + cleanContent;
        }
        return out;
    }

    // ==================== LIVE MODEL AUTO-FETCH & COOLDOWN ROUTING ====================
    static bool isModelTermsOrUnsupportedError(const std::string& errBody) {
        std::string low = toLowerAscii(errBody);
        return (low.find("model_terms_required") != std::string::npos ||
                low.find("requires terms acceptance") != std::string::npos ||
                low.find("does not support chat completions") != std::string::npos ||
                low.find("model_decommissioned") != std::string::npos ||
                low.find("has been decommissioned") != std::string::npos);
    }

    void markModelCooldownMs(int provider, const std::wstring& model, ULONGLONG durationMs) {
        if (durationMs == 0) return;
        std::lock_guard<std::mutex> lock(model_mtx_);
        model_cooldown_until_[cooldownKey(provider, model)] = GetTickCount64() + durationMs;
    }

    void markModelCooldown(int provider, const std::wstring& model, DWORD status, int retryAfterSec = 0) {
        ULONGLONG durationMs = 0;
        if (status == 503 || status == 500 || status == 502 || status == 504) {
            durationMs = 180000ULL;
        } else if (status == 429) {
            if (retryAfterSec > 0 && retryAfterSec <= 300) {
                durationMs = static_cast<ULONGLONG>(retryAfterSec) * 1000ULL;
            } else {
                durationMs = 60000ULL;
            }
        } else if (status == 404 || status == 410) {
            durationMs = 86400000ULL;
        }
        markModelCooldownMs(provider, model, durationMs);
    }

    bool isModelCoolingDown(int provider, const std::wstring& model) {
        std::lock_guard<std::mutex> lock(model_mtx_);
        auto it = model_cooldown_until_.find(cooldownKey(provider, model));
        if (it == model_cooldown_until_.end()) return false;
        return GetTickCount64() < it->second;
    }

    bool isModelBlockedForSession(int provider, const std::wstring& model) {
        std::lock_guard<std::mutex> lock(model_mtx_);
        auto it = model_cooldown_until_.find(cooldownKey(provider, model));
        if (it == model_cooldown_until_.end()) return false;
        ULONGLONG now = GetTickCount64();
        return it->second > now && (it->second - now) > 600000ULL;
    }

    void recordModelTtft(int provider, const std::wstring& model, double ttftMs) {
        if (ttftMs < 1.0) return;
        std::lock_guard<std::mutex> lock(model_mtx_);
        std::wstring k = cooldownKey(provider, model);
        auto it = model_ttft_ema_ms_.find(k);
        if (it == model_ttft_ema_ms_.end()) model_ttft_ema_ms_[k] = ttftMs;
        else it->second = it->second * 0.65 + ttftMs * 0.35;
    }

    double getModelTtftMs(int provider, const std::wstring& model) {
        std::lock_guard<std::mutex> lock(model_mtx_);
        auto it = model_ttft_ema_ms_.find(cooldownKey(provider, model));
        return (it == model_ttft_ema_ms_.end()) ? 2500.0 : it->second;
    }

    static int rankGeminiModel(const std::string& lowName) {
        bool isGemini = (lowName.rfind("gemini-", 0) == 0);
        bool isGemma  = (lowName.rfind("gemma-4-", 0) == 0);
        if (!isGemini && !isGemma) return -1;

        static const char* kExcluded[] = {
            "image", "tts", "audio", "embedding", "aqa", "robotics",
            "computer-use", "deep-research", "live", "imagen", "veo",
            "thinking-exp", "learnlm", "vision", "customtools"
        };
        for (const char* ex : kExcluded) {
            if (lowName.find(ex) != std::string::npos) return -1;
        }

        int score = 0;
        if (lowName.find("4-hydrogen") != std::string::npos) score += 420;
        else if (lowName.find("3.8-flash") != std::string::npos) score += 380;
        else if (lowName.find("3.5-flash-lite") != std::string::npos) score += 360;
        else if (lowName.find("3.1-flash-lite") != std::string::npos) score += 340;
        else if (lowName.find("flash-lite") != std::string::npos) score += 300;
        else if (lowName.find("flash") != std::string::npos) score += 260;
        else if (isGemma && lowName.find("31b") != std::string::npos) score += 180;
        else if (isGemma) score += 140;
        else if (lowName.find("4-neon") != std::string::npos || lowName.find("4-carbon") != std::string::npos ||
                 lowName.find("pro") != std::string::npos) score += 60;
        else return -1;

        if (lowName.find("preview") == std::string::npos &&
            lowName.find("-exp") == std::string::npos &&
            lowName.find("experimental") == std::string::npos) {
            score += 80;
        }
        return score;
    }

    static int rankGroqModel(const std::string& lowName) {
        if (lowName.empty()) return -1;
        static const char* kExcluded[] = {
            "whisper", "tts", "orpheus", "playai", "guard", "safeguard",
            "embed", "rerank", "moderation", "audio", "speech", "compound", "distil-whisper"
        };
        for (const char* ex : kExcluded) {
            if (lowName.find(ex) != std::string::npos) return -1;
        }
        if (lowName == "openai/gpt-oss-120b") return 420;
        if (lowName.find("qwen3.8") != std::string::npos || lowName.find("qwen3") != std::string::npos) return 395;
        if (lowName.find("llama-3.3-70b") != std::string::npos) return 385;
        if (lowName.find("llama-4-maverick") != std::string::npos) return 375;
        if (lowName.find("llama-4-scout") != std::string::npos) return 365;
        if (lowName == "openai/gpt-oss-20b") return 350;
        if (lowName.find("kimi") != std::string::npos) return 340;
        if (lowName.find("llama-3.1-8b") != std::string::npos) return 310;
        if (lowName.find("allam") != std::string::npos) return 260;
        return 200;
    }

    static std::vector<std::wstring> fetchGeminiModelsSync(const std::wstring& apiKey) {
        if (apiKey.empty()) return {};
        std::string resp;
        DWORD status = 0;
        std::wstring err;
        std::vector<std::string> headers = { "x-goog-api-key: " + AppConfig::toUtf8(apiKey) };
        if (!HttpUtils::httpsRequest(L"GET", kGeminiHost, L"/v1beta/models?pageSize=200",
                                     headers, "", 10, resp, status, err) || status != 200) {
            return {};
        }

        size_t modelsPos = resp.find("\"models\"");
        if (modelsPos == std::string::npos) return {};
        size_t arrStart = resp.find('[', modelsPos);
        if (arrStart == std::string::npos) return {};

        std::vector<std::pair<int, std::wstring>> ranked;
        size_t pos = arrStart + 1;
        while (pos < resp.size()) {
            while (pos < resp.size() && (resp[pos] == ' ' || resp[pos] == '\n' || resp[pos] == '\r' || resp[pos] == '\t' || resp[pos] == ','))
                pos++;
            if (pos >= resp.size() || resp[pos] == ']') break;
            if (resp[pos] != '{') { pos++; continue; }

            size_t objStart = pos;
            skipJsonValue(resp, pos);
            std::string obj = resp.substr(objStart, pos - objStart);
            if (obj.find("\"generateContent\"") == std::string::npos) continue;

            std::string name = extractTopLevelString(obj, "name");
            if (name.rfind("models/", 0) == 0) name = name.substr(7);
            if (name.empty()) continue;

            int score = rankGeminiModel(toLowerAscii(name));
            if (score > 0) ranked.push_back({ score, AppConfig::fromUtf8(name) });
        }

        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        std::vector<std::wstring> out;
        for (const auto& item : ranked) {
            if (out.size() >= 12) break;
            bool dup = false;
            for (const auto& e : out) if (toLower(e) == toLower(item.second)) { dup = true; break; }
            if (!dup) out.push_back(item.second);
        }
        return out;
    }

    static std::vector<std::wstring> fetchGroqModelsSync(const std::wstring& apiKey) {
        if (apiKey.empty()) return {};
        std::string resp;
        DWORD status = 0;
        std::wstring err;
        std::vector<std::string> headers = { "Authorization: Bearer " + AppConfig::toUtf8(apiKey) };
        if (!HttpUtils::httpsRequest(L"GET", kGroqHost, L"/openai/v1/models",
                                     headers, "", 10, resp, status, err) || status != 200) {
            return {};
        }

        size_t dataPos = resp.find("\"data\"");
        if (dataPos == std::string::npos) return {};
        size_t arrStart = resp.find('[', dataPos);
        if (arrStart == std::string::npos) return {};

        std::vector<std::pair<int, std::wstring>> ranked;
        size_t pos = arrStart + 1;
        while (pos < resp.size()) {
            while (pos < resp.size() && (resp[pos] == ' ' || resp[pos] == '\n' || resp[pos] == '\r' || resp[pos] == '\t' || resp[pos] == ','))
                pos++;
            if (pos >= resp.size() || resp[pos] == ']') break;
            if (resp[pos] != '{') { pos++; continue; }

            size_t objStart = pos;
            skipJsonValue(resp, pos);
            std::string obj = resp.substr(objStart, pos - objStart);

            size_t actPos = 0;
            if (findTopLevelFieldPos(obj, "active", actPos) && obj.compare(actPos, 5, "false") == 0) {
                continue;
            }
            std::string id = extractTopLevelString(obj, "id");
            if (id.empty()) continue;

            int score = rankGroqModel(toLowerAscii(id));
            if (score > 0) ranked.push_back({ score, AppConfig::fromUtf8(id) });
        }

        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        std::vector<std::wstring> out;
        for (const auto& item : ranked) {
            if (out.size() >= 12) break;
            bool dup = false;
            for (const auto& e : out) if (toLower(e) == toLower(item.second)) { dup = true; break; }
            if (!dup) out.push_back(item.second);
        }
        return out;
    }


    static int rankNvidiaModel(const std::string& lowName) {
        if (lowName.empty()) return -1;
        static const char* kExcluded[] = {
            "embed", "rerank", "reward", "guard", "safety", "parse", "ocr",
            "riva", "translate", "whisper", "tts", "audio", "speech", "parakeet",
            "diffusion", "flux", "sdxl", "cosmos", "paligemma", "usdcode", "bionemo",
            "evo-", "alphafold", "proteina", "nvclip", "clip", "grounding", "detect",
            "segment", "deplot", "neva", "fuyu", "vila", "trellis", "edify", "corrdiff",
            "fourcastnet", "molmim", "diffdock", "openfold", "esmfold", "boltz"
        };
        for (const char* ex : kExcluded) {
            if (lowName.find(ex) != std::string::npos) return -1;
        }

        int score = 100;
        if (lowName == "meta/llama-3.3-70b-instruct") score = 430;
        else if (lowName.find("deepseek-v4-flash") != std::string::npos) score = 420;
        else if (lowName.find("deepseek-v3.2") != std::string::npos) score = 415;
        else if (lowName.find("deepseek-v4-pro") != std::string::npos) score = 410;
        else if (lowName.find("nemotron-3.5-super-vl") != std::string::npos) score = 405;
        else if (lowName.find("nemotron-3-super-120b") != std::string::npos) score = 400;
        else if (lowName.find("llama-3.3-nemotron-super-49b-v1.5") != std::string::npos) score = 395;
        else if (lowName.find("llama-3.3-nemotron-super-49b") != std::string::npos) score = 390;
        else if (lowName.find("qwen3-next-80b") != std::string::npos || lowName.find("qwen3.6") != std::string::npos) score = 385;
        else if (lowName.find("gpt-oss-120b") != std::string::npos) score = 380;
        else if (lowName.find("llama-4-maverick") != std::string::npos) score = 375;
        else if (lowName.find("llama-4-scout") != std::string::npos) score = 370;
        else if (lowName.find("nemotron-3-nano-30b") != std::string::npos) score = 365;
        else if (lowName.find("nemotron-3.5-lightning") != std::string::npos) score = 360;
        else if (lowName.find("deepseek-r1") != std::string::npos) score = 355;
        else if (lowName.find("kimi-k2") != std::string::npos || lowName.find("kimi-k3") != std::string::npos) score = 340;
        else if (lowName.find("glm-5") != std::string::npos || lowName.find("glm-4.7") != std::string::npos) score = 335;
        else if (lowName.find("minimax-m3") != std::string::npos) score = 330;
        else if (lowName.find("mistral-nemotron") != std::string::npos) score = 320;
        else if (lowName.find("gpt-oss-20b") != std::string::npos) score = 310;
        else if (lowName.find("llama-3.1-70b") != std::string::npos) score = 300;
        else if (lowName.find("qwen") != std::string::npos || lowName.find("llama") != std::string::npos ||
                 lowName.find("nemotron") != std::string::npos || lowName.find("deepseek") != std::string::npos ||
                 lowName.find("mistral") != std::string::npos || lowName.find("phi-4") != std::string::npos ||
                 lowName.find("gemma") != std::string::npos) score = 200;
        else return -1;
        return score;
    }

    static std::vector<std::wstring> fetchNvidiaModelsSync(const std::wstring& apiKey) {
        if (apiKey.empty()) return {};
        std::string resp;
        DWORD status = 0;
        std::wstring err;
        std::vector<std::string> headers = { "Authorization: Bearer " + AppConfig::toUtf8(apiKey) };
        if (!HttpUtils::httpsRequest(L"GET", kNvidiaHost, L"/v1/models",
                                     headers, "", 12, resp, status, err) || status != 200) {
            return {};
        }

        size_t dataPos = resp.find("\"data\"");
        if (dataPos == std::string::npos) return {};
        size_t arrStart = resp.find('[', dataPos);
        if (arrStart == std::string::npos) return {};

        std::vector<std::pair<int, std::wstring>> ranked;
        size_t pos = arrStart + 1;
        while (pos < resp.size()) {
            while (pos < resp.size() && (resp[pos] == ' ' || resp[pos] == '\n' || resp[pos] == '\r' || resp[pos] == '\t' || resp[pos] == ','))
                pos++;
            if (pos >= resp.size() || resp[pos] == ']') break;
            if (resp[pos] != '{') { pos++; continue; }

            size_t objStart = pos;
            skipJsonValue(resp, pos);
            std::string obj = resp.substr(objStart, pos - objStart);

            std::string id = extractTopLevelString(obj, "id");
            if (id.empty()) continue;

            int score = rankNvidiaModel(toLowerAscii(id));
            if (score > 0) ranked.push_back({ score, AppConfig::fromUtf8(id) });
        }

        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        std::vector<std::wstring> out;
        for (const auto& item : ranked) {
            if (out.size() >= 20) break;
            bool dup = false;
            for (const auto& e : out) if (toLower(e) == toLower(item.second)) { dup = true; break; }
            if (!dup) out.push_back(item.second);
        }
        return out;
    }

    void triggerBackgroundModelDiscovery(bool forceRefresh = false) {
        if (!ctx_ || !ctx_->config) return;
        std::wstring gKey = HttpUtils::sanitizeApiKey(ctx_->config->gemini_api_key);
        std::wstring qKey = HttpUtils::sanitizeApiKey(ctx_->config->groq_api_key);
        std::wstring nKey = HttpUtils::sanitizeApiKey(ctx_->config->nvidia_api_key);

        bool needG = !gKey.empty() && (forceRefresh || !AiModels::Registry::instance().isLoaded(0));
        bool needQ = !qKey.empty() && (forceRefresh || !AiModels::Registry::instance().isLoaded(1));
        bool needN = !nKey.empty() && (forceRefresh || !AiModels::Registry::instance().isLoaded(2));
        if (!needG && !needQ && !needN) return;

        bool expected = false;
        if (!bg_fetching_models_.compare_exchange_strong(expected, true)) return;

        std::thread([this, gKey, qKey, nKey, needG, needQ, needN]() {
            bool anyFetched = false;
            if (needG) {
                auto list = fetchGeminiModelsSync(gKey);
                if (!list.empty()) { AiModels::Registry::instance().setGeminiModels(list); anyFetched = true; }
            }
            if (needQ) {
                auto list = fetchGroqModelsSync(qKey);
                if (!list.empty()) { AiModels::Registry::instance().setGroqModels(list); anyFetched = true; }
            }
            if (needN) {
                auto list = fetchNvidiaModelsSync(nKey);
                if (!list.empty()) { AiModels::Registry::instance().setNvidiaModels(list); anyFetched = true; }
            }
            if (anyFetched && ctx_ && ctx_->config) {
                AiModels::Registry::instance().syncToConfig(*ctx_->config);
                AiModels::ensureValidActiveProvider(*ctx_->config);
                ctx_->config->save();
            }
            bg_fetching_models_.store(false, std::memory_order_relaxed);
        }).detach();
    }

    std::vector<ModelTarget> buildCandidateTargets(int primaryProvider,
                                                   const std::wstring& geminiPrimary,
                                                   const std::wstring& groqPrimary,
                                                   const std::wstring& nvidiaPrimary,
                                                   bool hasGeminiKey,
                                                   bool hasGroqKey,
                                                   bool hasNvidiaKey,
                                                   bool autoFailover,
                                                   bool hasImages,
                                                   const std::set<std::wstring>& disabledModels) {
        std::vector<ModelTarget> ordered;
        auto hasKeyFor = [&](int prov) {
            if (prov == 0) return hasGeminiKey;
            if (prov == 1) return hasGroqKey;
            if (prov == 2) return hasNvidiaKey;
            return false;
        };
        auto isDisabled = [&](int prov, const std::wstring& m) {
            return disabledModels.count(AppConfig::modelDisableKey(prov, m)) > 0;
        };
        auto addUnique = [&](int prov, const std::wstring& m) {
            if (m.empty() || !hasKeyFor(prov)) return;
            if (isDisabled(prov, m)) return;
            if (prov == 1 && hasImages && !AiModels::isGroqVisionModel(m)) return;
            if (prov == 2 && hasImages && !AiModels::isNvidiaVisionModel(m)) return;

            std::wstring low = toLower(m);
            for (const auto& ex : ordered) {
                if (ex.provider == prov && toLower(ex.model) == low) return;
            }
            ordered.push_back({ prov, m });
        };

        auto appendProviderPool = [&](int prov) {
            if (!hasKeyFor(prov)) return;
            auto fetched = AiModels::Registry::instance().getModels(prov);
            const std::wstring& prim = (prov == 1) ? groqPrimary : ((prov == 2) ? nvidiaPrimary : geminiPrimary);

            // Put this provider's primary model first ONLY if it belongs to this provider's fetched list
            // (or if fetched list hasn't loaded yet and user saved a model)
            if (!prim.empty()) {
                bool inFetched = fetched.empty();
                for (const auto& fm : fetched) {
                    if (toLower(fm) == toLower(prim)) { inFetched = true; break; }
                }
                if (inFetched) addUnique(prov, prim);
            }
            for (const auto& m : fetched) addUnique(prov, m);
        };

        int firstProv = std::clamp(primaryProvider, 0, 2);
        if (!hasKeyFor(firstProv)) {
            if (hasGeminiKey) firstProv = 0;
            else if (hasGroqKey) firstProv = 1;
            else if (hasNvidiaKey) firstProv = 2;
        }

        appendProviderPool(firstProv);
        if (autoFailover) {
            for (int p = 0; p < 3; ++p) {
                if (p != firstProv && hasKeyFor(p)) appendProviderPool(p);
            }
        } else if (hasImages && ordered.empty()) {
            for (int p : { 0, 1, 2 }) {
                if (p != firstProv && hasKeyFor(p)) appendProviderPool(p);
            }
        }

        // Only fall back to saved primary if NO fetched list exists yet (never override explicit user disables!)
        if (ordered.empty() && hasKeyFor(firstProv)) {
            auto fetched = AiModels::Registry::instance().getModels(firstProv);
            if (fetched.empty()) {
                const std::wstring& prim = (firstProv == 1) ? groqPrimary : ((firstProv == 2) ? nvidiaPrimary : geminiPrimary);
                if (!prim.empty() && !isDisabled(firstProv, prim)) ordered.push_back({ firstProv, prim });
            }
        }

        std::vector<ModelTarget> healthy;
        std::vector<ModelTarget> cooling;
        for (size_t i = 0; i < ordered.size(); ++i) {
            const auto& t = ordered[i];
            if (i > 0 && isModelBlockedForSession(t.provider, t.model)) continue;
            bool quotaExhausted = false;
            if (t.provider == 1) {
                auto q = AiModels::RateLimitTracker::instance().getSnapshot(t.model);
                quotaExhausted = (q.is_rpd_limited || q.is_rpm_limited || q.retry_wait_sec > 0);
            } else if (t.provider == 2) {
                auto q = AiModels::RateLimitTracker::instance().getNimSnapshot();
                quotaExhausted = (q.is_rpm_limited || q.retry_wait_sec > 0);
            }
            if (isModelCoolingDown(t.provider, t.model) || quotaExhausted) cooling.push_back(t);
            else healthy.push_back(t);
        }

        // Keep user's chosen primary model at index 0; sort healthy backups by fastest observed TTFT for snappy failover!
        if (healthy.size() > 2) {
            std::stable_sort(healthy.begin() + 1, healthy.end(), [&](const ModelTarget& a, const ModelTarget& b) {
                return getModelTtftMs(a.provider, a.model) < getModelTtftMs(b.provider, b.model);
            });
        }
        healthy.insert(healthy.end(), cooling.begin(), cooling.end());
        return healthy;
    }

    static bool isFailoverStatus(DWORD status) {
        return status == 429 || status == 500 || status == 502 || status == 503 || status == 504 || status == 404 || status == 410;
    }

    static std::string mimeFromPath(const std::wstring& path) {
        std::wstring low = toLower(path);
        if (low.size() > 4 && low.substr(low.size() - 4) == L".png") return "image/png";
        if (low.size() > 5 && low.substr(low.size() - 5) == L".webp") return "image/webp";
        return "image/jpeg";
    }

    static std::string readFileAsBase64(const std::wstring& path) {
        std::ifstream f(std::filesystem::path(path), std::ios::binary | std::ios::ate);
        if (!f.is_open()) return {};
        auto sz = f.tellg();
        if (sz <= 0 || sz > 18 * 1024 * 1024) return {};
        f.seekg(0);
        std::vector<uint8_t> buf(static_cast<size_t>(sz));
        if (!f.read(reinterpret_cast<char*>(buf.data()), sz)) return {};
        return ShellUtils::base64Encode(buf.data(), buf.size());
    }

    static void appendTaggedBlock(std::wstring& out, const wchar_t* tag, const std::wstring& body,
                                  const std::vector<std::wstring>& imgs = {}) {
        out.push_back(kTurnMark);
        out += tag;
        out.push_back(kFieldMark);
        if (!imgs.empty()) {
            out.push_back(kImgMark);
            for (size_t i = 0; i < imgs.size(); ++i) {
                if (i > 0) out.push_back(kFieldMark);
                out += imgs[i];
            }
            out.push_back(kImgMark);
        }
        out += body;
    }

    static std::wstring formatTranscript(const std::vector<ChatTurn>& list, const std::wstring& infoNote = L"") {
        std::wstring out;
        for (const auto& turn : list) {
            appendTaggedBlock(out, turn.is_user ? L"USER" : L"AI", turn.text, turn.images);
        }
        if (!infoNote.empty()) {
            appendTaggedBlock(out, L"INFO", infoNote);
        }
        return out;
    }

    static std::wstring makeSingleLineTitle(const ChatTurn& turn) {
        std::vector<std::wstring> dummyImgs;
        std::wstring quote, question;
        parseIncomingPayload(turn.text, dummyImgs, quote, question);
        std::wstring src = !question.empty() ? question : quote;
        if (src.empty() && !turn.images.empty()) {
            src = (turn.images.size() == 1) ? L"[Image]" : (L"[" + std::to_wstring(turn.images.size()) + L" Images]");
        }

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

        const char magic[4] = { 'Q', 'P', 'C', '2' };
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
                uint32_t ic = static_cast<uint32_t>(std::min<size_t>(t.images.size(), 16));
                writePod(f, ic);
                for (uint32_t k = 0; k < ic; ++k) {
                    writeString(f, t.images[k]);
                }
            }
        }
    }

    void loadSessions() {
        std::lock_guard<std::mutex> lock(history_mtx_);
        saved_sessions_.clear();

        std::ifstream f(getSessionsFilePath(), std::ios::binary);
        if (!f.is_open()) return;

        char magic[4]{};
        if (!f.read(magic, 4) || magic[0] != 'Q' || magic[1] != 'P' || magic[2] != 'C')
            return;

        bool isV1 = (magic[3] == '1');
        bool isV2 = (magic[3] == '2');
        if (!isV1 && !isV2) return;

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
                std::vector<std::wstring> imgs;
                if (isV2) {
                    uint32_t ic = 0;
                    if (!readPod(f, ic) || ic > 32) { ok = false; break; }
                    for (uint32_t k = 0; k < ic; ++k) {
                        std::wstring ip;
                        if (!readString(f, ip)) { ok = false; break; }
                        if (ShellUtils::isRealFilePath(ip)) imgs.push_back(std::move(ip));
                    }
                    if (!ok) break;
                }
                s.turns.push_back({ u != 0, std::move(txt), std::move(imgs) });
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
        while (saved_sessions_.size() > kMaxSavedSessions) {
            for (const auto& t : saved_sessions_.back().turns) {
                for (const auto& ip : t.images) {
                    std::error_code ec;
                    std::filesystem::remove(std::filesystem::path(ip), ec);
                }
            }
            saved_sessions_.pop_back();
        }
        saveSessionsLocked();
    }

    void appendChatHistoryTxt(const std::wstring& model, const std::wstring& promptText,
                              size_t userImgCount, const std::string& answerUtf8) {
        std::lock_guard<std::mutex> lock(history_mtx_);

        std::time_t now = std::time(nullptr);
        std::tm localTm{};
        localtime_s(&localTm, &now);
        char timeBuf[32]{};
        std::strftime(timeBuf, sizeof(timeBuf), "%Y-%m-%d %H:%M:%S", &localTm);

        std::ofstream f(getHistoryTxtPath(), std::ios::app | std::ios::binary);
        if (!f.is_open()) return;

        std::vector<std::wstring> dummyImgs;
        std::wstring quote, question;
        parseIncomingPayload(promptText, dummyImgs, quote, question);

        f << "============================================================\r\n";
        f << "[" << timeBuf << "] Model: " << AppConfig::toUtf8(model) << "\r\n";
        if (userImgCount > 0) {
            f << "Attached Images: " << userImgCount << "\r\n";
        }
        if (!quote.empty()) {
            f << "Quoted: " << AppConfig::toUtf8(quote) << "\r\n";
        }
        f << "Q: " << AppConfig::toUtf8(question) << "\r\n";
        f << "A: " << answerUtf8 << "\r\n\r\n";
    }

    void openSavedSession(uint64_t chatId) {
        if (!ctx_ || !ctx_->show_answer_card) return;

        // First check if this chat is actively generating in the background — reconnect live!
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            auto jit = active_jobs_.find(chatId);
            if (jit != active_jobs_.end()) {
                active_chat_id_ = chatId;
                active_chat_req_id_ = jit->second.req_id;
                turns_ = jit->second.base_turns;
                std::wstring title = jit->second.model_label + L" \u00B7 " + jit->second.status_tag;
                std::wstring body = buildLiveJobTranscript(jit->second);
                ctx_->show_answer_card(title, body);
                return;
            }
        }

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
            active_chat_req_id_ = 0;
            turns_ = found.turns;
        }

        int prov = ctx_->config ? ctx_->config->ai_provider : 0;
        std::wstring activeModel = ctx_->config
            ? (prov == 1 ? ctx_->config->groq_model : (prov == 2 ? ctx_->config->nvidia_model : ctx_->config->gemini_model))
            : found.model;
        std::wstring activeThink = ctx_->config ? ctx_->config->gemini_thinking_level : L"low";

        ctx_->show_answer_card(
            AiModels::formatModelPillLabel(prov, activeModel, activeThink),
            formatTranscript(found.turns)
        );
    }

    void deleteSavedSession(uint64_t chatId) {
        {
            std::lock_guard<std::mutex> lock(history_mtx_);
            for (const auto& s : saved_sessions_) {
                if (s.id == chatId) {
                    for (const auto& t : s.turns) {
                        for (const auto& ip : t.images) {
                            std::error_code ec;
                            std::filesystem::remove(std::filesystem::path(ip), ec);
                        }
                    }
                }
            }
            saved_sessions_.erase(
                std::remove_if(saved_sessions_.begin(), saved_sessions_.end(),
                    [chatId](const SavedSession& s) { return s.id == chatId; }),
                saved_sessions_.end()
            );
            saveSessionsLocked();
        }
        if (ctx_ && ctx_->refresh_results) ctx_->refresh_results();
    }

    // ==================== REQUEST JSON BUILDERS ====================
    static std::string buildGeminiContentsJson(const std::vector<ChatTurn>& list) {
        std::string contents = "[";
        size_t imgStartIdx = (list.size() > 3) ? (list.size() - 3) : 0;
        bool wroteTurn = false;

        for (size_t i = 0; i < list.size(); ++i) {
            const auto& t = list[i];
            std::string partsJson;
            bool firstPart = true;

            if (i >= imgStartIdx && !t.images.empty()) {
                for (const auto& imgPath : t.images) {
                    std::string b64 = readFileAsBase64(imgPath);
                    if (b64.empty()) continue;
                    if (!firstPart) partsJson += ",";
                    firstPart = false;
                    partsJson += "{\"inlineData\":{\"mimeType\":\"" + mimeFromPath(imgPath) +
                                 "\",\"data\":\"" + b64 + "\"}}";
                }
            }

            std::wstring contentW = t.is_user ? formatPromptForModel(t.text) : t.text;
            if (contentW.empty() && t.is_user && !t.images.empty()) {
                contentW = L"Analyze this image.";
            }

            if (!contentW.empty()) {
                if (!firstPart) partsJson += ",";
                firstPart = false;
                partsJson += "{\"text\":\"" + jsonEscape(AppConfig::toUtf8(contentW)) + "\"}";
            }

            if (partsJson.empty()) continue;
            if (wroteTurn) contents += ",";
            wroteTurn = true;
            std::string role = t.is_user ? "user" : "model";
            contents += "{\"role\":\"" + role + "\",\"parts\":[" + partsJson + "]}";
        }

        contents += "]";
        return contents;
    }

    static std::string buildGeminiRequestJson(const std::string& contentsJson,
                                              const std::wstring& model,
                                              const std::wstring& requestedThinkingLevel,
                                              bool minimalPayload = false) {
        const std::wstring lowModel = toLower(model);
        const std::wstring effThink = AiModels::clampThinkingLevel(0, model, requestedThinkingLevel);
        const bool isGemma = AiModels::isGemmaModel(model);

        std::string body = "{";
        if (!minimalPayload && !isGemma) {
            const std::string sysPrompt = "You are a fast, accurate assistant. Give direct, well-reasoned answers using clean Markdown (bold key terms, concise bullets, headings, fenced code blocks). Always wrap math/chemistry LaTeX in $...$ or $$...$$, including inside tables. Be concise for simple queries and thorough for complex technical, math, or coding problems. Never add filler intros.";
            body += "\"systemInstruction\":{\"parts\":[{\"text\":\"" + jsonEscape(sysPrompt) + "\"}]},";
        }

        bool isFlashLiteNativeMinimal = (lowModel.find(L"flash-lite") != std::wstring::npos && effThink == L"minimal");
        if (!minimalPayload && effThink != L"off" && !isFlashLiteNativeMinimal) {
            std::string lvlUpper = toUpperAscii(AppConfig::toUtf8(effThink));
            body += "\"generationConfig\":{\"thinkingConfig\":{\"thinkingLevel\":\"" + lvlUpper + "\"}},";
        }

        body += "\"contents\":" + contentsJson + "}";
        return body;
    }

    static std::string buildGroqRequestJson(const std::vector<ChatTurn>& list,
                                            const std::wstring& model,
                                            const std::wstring& requestedThinkingLevel,
                                            bool browserSearch,
                                            bool codeExec,
                                            bool showReasoning,
                                            bool minimalPayload = false) {
        const std::wstring lowModel = toLower(model);
        const bool isGptOss = (lowModel.find(L"gpt-oss") != std::wstring::npos);
        const bool isQwen3  = (lowModel.find(L"qwen3") != std::wstring::npos);
        const bool supportsTools = AiModels::isGroqToolModel(model);
        const size_t maxImgs = AiModels::maxImagesForGroqModel(model);
        const std::string effApi = AiModels::groqReasoningEffortApiValue(model, requestedThinkingLevel);

        std::string body = "{\"model\":\"" + jsonEscape(AppConfig::toUtf8(model)) + "\",\"stream\":true";

        if (!minimalPayload) {
            if (!effApi.empty()) {
                body += ",\"reasoning_effort\":\"" + effApi + "\"";
            }

            // Per Groq docs: GPT-OSS separates reasoning into delta.reasoning by default;
            // omitting include_reasoning avoids streaming quirks while client-side filtering keeps answers clean.
            // Qwen 3 uses reasoning_format ("parsed" / "hidden") instead of include_reasoning.
            if (isQwen3) {
                body += showReasoning ? ",\"reasoning_format\":\"parsed\"" : ",\"reasoning_format\":\"hidden\"";
            } else if (!isGptOss && AiModels::isGroqReasoningModel(model) && showReasoning) {
                body += ",\"include_reasoning\":true";
            }

            if (supportsTools && (browserSearch || codeExec)) {
                body += ",\"tools\":[";
                bool firstTool = true;
                if (browserSearch) {
                    body += "{\"type\":\"browser_search\"}";
                    firstTool = false;
                }
                if (codeExec) {
                    if (!firstTool) body += ",";
                    body += "{\"type\":\"code_interpreter\"}";
                }
                body += "]";
                if (browserSearch) {
                    body += ",\"citation_options\":\"disabled\"";
                }
            }
        }

        // Stable system message maximizes Groq automatic Prompt Caching
        const std::string sysPrompt = "You are a fast, accurate assistant. Give direct, well-reasoned answers using clean Markdown (bold key terms, concise bullets, headings, fenced code blocks). Always wrap math/chemistry LaTeX in $...$ or $$...$$, including inside tables. Be concise for simple queries and thorough for complex technical, math, or coding problems. Never add filler intros.";
        body += ",\"messages\":[{\"role\":\"system\",\"content\":\"" + jsonEscape(sysPrompt) + "\"}";

        // Per-model character/token budget trimmer (6.5K chars for allam-2-7b's 4K context; 18K chars for 8K TPM models)
        size_t startIdx = list.size();
        size_t budgetChars = 0;
        const size_t kGroqHistoryCharBudget = AiModels::getGroqLimits(model).max_history_chars;
        while (startIdx > 0) {
            size_t idx = startIdx - 1;
            size_t turnLen = list[idx].text.size() + 64;
            if (startIdx < list.size() && (budgetChars + turnLen > kGroqHistoryCharBudget || (list.size() - idx) > 12)) {
                break;
            }
            budgetChars += turnLen;
            startIdx = idx;
        }
        size_t imgStartIdx = (list.size() > 2) ? (list.size() - 2) : 0;

        for (size_t i = startIdx; i < list.size(); ++i) {
            const auto& t = list[i];
            std::wstring contentW = t.is_user ? formatPromptForModel(t.text) : t.text;
            std::string role = t.is_user ? "user" : "assistant";

            bool attachImgs = (t.is_user && maxImgs > 0 && i >= imgStartIdx && !t.images.empty());
            if (attachImgs) {
                if (contentW.empty()) contentW = L"Analyze this image.";
                std::string parts = "[{\"type\":\"text\",\"text\":\"" + jsonEscape(AppConfig::toUtf8(contentW)) + "\"}";
                size_t added = 0;
                for (const auto& imgPath : t.images) {
                    if (added >= maxImgs) break;
                    std::string b64 = readFileAsBase64(imgPath);
                    if (b64.empty()) continue;
                    parts += ",{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:" +
                             mimeFromPath(imgPath) + ";base64," + b64 + "\"}}";
                    added++;
                }
                parts += "]";
                body += ",{\"role\":\"user\",\"content\":" + parts + "}";
            } else {
                if (contentW.empty()) continue;
                body += ",{\"role\":\"" + role + "\",\"content\":\"" + jsonEscape(AppConfig::toUtf8(contentW)) + "\"}";
            }
        }

        body += "]}";
        return body;
    }


    static std::string buildNvidiaRequestJson(const std::vector<ChatTurn>& list,
                                              const std::wstring& model,
                                              const std::wstring& requestedThinkingLevel,
                                              bool minimalPayload = false,
                                              bool useStream = true) {
        const std::wstring lowModel = toLower(model);
        const std::wstring effThink = AiModels::clampThinkingLevel(2, model, requestedThinkingLevel);
        const int thinkStyle = AiModels::nvidiaThinkingStyle(model);
        const bool isReasoner = AiModels::isNvidiaReasoningModel(model);
        const bool visionOk = AiModels::isNvidiaVisionModel(model);
        // Generous token ceiling for reasoning models (Kimi/DeepSeek/MiniMax M3) so thinking never starves final content
        const int maxToks = (isReasoner && !minimalPayload) ? 16384 : 8192;

        std::string body = "{\"model\":\"" + jsonEscape(AppConfig::toUtf8(model)) +
                           "\",\"stream\":" + (useStream ? "true" : "false") +
                           ",\"max_tokens\":" + std::to_string(maxToks);

        if (!minimalPayload) {
            if (thinkStyle == 3 && effThink != L"off") {
                std::string effApi = (effThink == L"minimal") ? "none" : AppConfig::toUtf8(effThink);
                // Kimi K3 & GPT-OSS do not accept "none" — clamp to "low"
                if (effApi == "none" && (lowModel.find(L"kimi-k3") != std::wstring::npos || lowModel.find(L"gpt-oss") != std::wstring::npos)) {
                    effApi = "low";
                }
                body += ",\"reasoning_effort\":\"" + effApi + "\"";
                if (lowModel.find(L"kimi-k3") != std::wstring::npos) {
                    body += ",\"temperature\":1.0,\"top_p\":0.95";
                }
            } else if (thinkStyle == 1 && effThink != L"off") {
                bool enableT = (effThink != L"minimal");
                body += std::string(",\"chat_template_kwargs\":{\"enable_thinking\":") + (enableT ? "true}" : "false}");
            } else if (thinkStyle == 2 && effThink != L"off") {
                bool enableT = (effThink != L"minimal");
                body += std::string(",\"chat_template_kwargs\":{\"thinking\":") + (enableT ? "true}" : "false}");
                if (lowModel.find(L"kimi-k2") != std::wstring::npos) {
                    body += enableT ? ",\"temperature\":1.0,\"top_p\":0.95" : ",\"temperature\":0.6,\"top_p\":0.95";
                }
            } else if (thinkStyle == 4 && effThink != L"off") {
                // MiniMax M3 / M3.1 Flash native thinking_mode: disabled / adaptive / enabled
                std::string mode = (effThink == L"minimal") ? "disabled" : ((effThink == L"high") ? "enabled" : "adaptive");
                body += ",\"temperature\":1.0,\"top_p\":0.95,\"chat_template_kwargs\":{\"thinking_mode\":\"" + mode + "\"}";
            } else if (thinkStyle == 5 && effThink != L"off") {
                // Older GLM-5.2 / GLM-5 / GLM-4.7 on NVIDIA NIM
                bool enableT = (effThink != L"minimal");
                body += enableT
                    ? ",\"chat_template_kwargs\":{\"enable_thinking\":true,\"clear_thinking\":false}"
                    : ",\"chat_template_kwargs\":{\"enable_thinking\":false}";
            } else if (thinkStyle == 6 && effThink != L"off") {
                // GLM-5.3 / GLM-5.3-Flash on NVIDIA NIM: reasoning_effort ("low"|"high"|"max") + clear_thinking:true
                std::string effApi = (effThink == L"xhigh") ? "max" : ((effThink == L"high") ? "high" : "low");
                body += ",\"reasoning_effort\":\"" + effApi + "\",\"chat_template_kwargs\":{\"clear_thinking\":true}";
            }
        }

        // Always use standard "system" role (never "developer", which causes HTTP 500 on NIM with chat_template_kwargs)
        const std::string sysPrompt = "You are a fast, accurate assistant. Give direct, well-reasoned answers using clean Markdown (bold key terms, concise bullets, headings, fenced code blocks). Always wrap math/chemistry LaTeX in $...$ or $$...$$, including inside tables. Be concise for simple queries and thorough for complex technical, math, or coding problems. Never add filler intros.";
        body += ",\"messages\":[{\"role\":\"system\",\"content\":\"" + jsonEscape(sysPrompt) + "\"}";

        // Keep context clean and fast (~28K chars across recent 14 turns)
        size_t startIdx = list.size();
        size_t budgetChars = 0;
        constexpr size_t kNimHistoryCharBudget = 28000;
        while (startIdx > 0) {
            size_t idx = startIdx - 1;
            size_t turnLen = list[idx].text.size() + 64;
            if (startIdx < list.size() && (budgetChars + turnLen > kNimHistoryCharBudget || (list.size() - idx) > 14)) {
                break;
            }
            budgetChars += turnLen;
            startIdx = idx;
        }
        size_t imgStartIdx = (list.size() > 2) ? (list.size() - 2) : 0;

        for (size_t i = startIdx; i < list.size(); ++i) {
            const auto& t = list[i];
            std::wstring contentW = t.is_user ? formatPromptForModel(t.text) : t.text;
            std::string role = t.is_user ? "user" : "assistant";

            bool attachImgs = (t.is_user && visionOk && i >= imgStartIdx && !t.images.empty());
            if (attachImgs) {
                if (contentW.empty()) contentW = L"Analyze this image.";
                std::string parts = "[{\"type\":\"text\",\"text\":\"" + jsonEscape(AppConfig::toUtf8(contentW)) + "\"}";
                size_t added = 0;
                for (const auto& imgPath : t.images) {
                    if (added >= 4) break;
                    std::string b64 = readFileAsBase64(imgPath);
                    if (b64.empty()) continue;
                    parts += ",{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:" +
                             mimeFromPath(imgPath) + ";base64," + b64 + "\"}}";
                    added++;
                }
                parts += "]";
                body += ",{\"role\":\"user\",\"content\":" + parts + "}";
            } else {
                if (contentW.empty()) continue;
                body += ",{\"role\":\"" + role + "\",\"content\":\"" + jsonEscape(AppConfig::toUtf8(contentW)) + "\"}";
            }
        }

        body += "]}";
        return body;
    }

    // ==================== MAIN FETCH & MULTI-PROVIDER STREAMING ENGINE ====================
    void fetchAiAnswer(const std::wstring& rawPayload, bool retryExistingLastTurn = false) {
        if (!ctx_ || !ctx_->config || !ctx_->show_answer_card) return;

        std::wstring geminiKey = HttpUtils::sanitizeApiKey(ctx_->config->gemini_api_key);
        std::wstring groqKey   = HttpUtils::sanitizeApiKey(ctx_->config->groq_api_key);
        std::wstring nvidiaKey = HttpUtils::sanitizeApiKey(ctx_->config->nvidia_api_key);

        if (geminiKey.empty() && groqKey.empty() && nvidiaKey.empty()) {
            std::wstring msg;
            appendTaggedBlock(msg, L"INFO",
                L"Open QuickPalette Settings (gear icon or Ctrl+,) -> AI -> paste a Gemini, Groq, or NVIDIA NIM (nvapi-) API key and click Save & Apply.");
            ctx_->show_answer_card(L"API Key Needed", msg);
            return;
        }

        std::vector<std::wstring> rawImages;
        std::wstring quote, question;
        parseIncomingPayload(rawPayload, rawImages, quote, question);

        const int primaryProvider = ctx_->config->ai_provider;
        const bool autoFailover = ctx_->config->ai_auto_failover;
        const std::set<std::wstring> disabledModels = ctx_->config->disabled_models;
        const std::wstring geminiPrimary = ctx_->config->gemini_model;
        const std::wstring groqPrimary   = ctx_->config->groq_model;
        const std::wstring nvidiaPrimary = ctx_->config->nvidia_model;
        const std::wstring thinkingLevel = ctx_->config->gemini_thinking_level.empty() ? L"low" : ctx_->config->gemini_thinking_level;
        const bool groqBrowserSearch = ctx_->config->groq_browser_search;
        const bool groqCodeExec      = ctx_->config->groq_code_exec;
        const bool groqShowReasoning = (ctx_->config->groq_reasoning_format == L"parsed");

        std::wstring storedText;
        if (!quote.empty()) {
            storedText.push_back(kQuoteMark);
            storedText += quote;
            storedText.push_back(kQuoteMark);
        }
        storedText += question.empty()
            ? ((rawImages.size() == 1) ? L"Analyze this image." : L"Analyze these images.")
            : question;

        uint64_t chatId = 0;
        uint64_t myReqId = ++req_seq_;
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            // Don't start a duplicate overlapping request inside a chat that is already generating
            if (active_chat_id_ != 0 && active_jobs_.count(active_chat_id_) > 0) {
                return;
            }
            if (active_chat_id_ == 0) {
                active_chat_id_ = (static_cast<uint64_t>(std::time(nullptr)) << 16) ^ ((GetTickCount64() ^ myReqId) & 0xFFFF);
            }
            chatId = active_chat_id_;
            active_chat_req_id_ = myReqId;
        }

        std::vector<std::wstring> savedImages;
        std::vector<ChatTurn> snapshot;
        auto cancelFlag = std::make_shared<std::atomic<bool>>(false);

        if (retryExistingLastTurn) {
            std::lock_guard<std::mutex> lock(session_mtx_);
            if (turns_.empty() || !turns_.back().is_user) return;
            storedText = turns_.back().text;
            savedImages = turns_.back().images;
            snapshot = turns_;
        } else {
            ULONGLONG tick = GetTickCount64();
            auto aiImgDir = getAiImagesDir();
            for (size_t i = 0; i < rawImages.size() && savedImages.size() < kMaxPromptImages; ++i) {
                std::wstring dst = (aiImgDir / (L"att_" + std::to_wstring(chatId) + L"_" +
                    std::to_wstring(tick) + L"_" + std::to_wstring(i) + L".jpg")).wstring();
                if (ShellUtils::prepareImageForAi(rawImages[i], dst, 1600)) {
                    savedImages.push_back(std::move(dst));
                }
            }
            std::lock_guard<std::mutex> lock(session_mtx_);
            turns_.push_back({ true, storedText, savedImages });
            snapshot = turns_;
        }

        bool hasImages = !savedImages.empty();
        if (!hasImages) {
            size_t imgStartIdx = (snapshot.size() > 2) ? (snapshot.size() - 2) : 0;
            for (size_t i = imgStartIdx; i < snapshot.size(); ++i) {
                if (!snapshot[i].images.empty()) { hasImages = true; break; }
            }
        }

        std::vector<ModelTarget> initialTargets = buildCandidateTargets(
            primaryProvider, geminiPrimary, groqPrimary, nvidiaPrimary,
            !geminiKey.empty(), !groqKey.empty(), !nvidiaKey.empty(), autoFailover, hasImages, disabledModels
        );

        std::wstring initialModel = initialTargets.empty()
            ? (primaryProvider == 1 ? groqPrimary : (primaryProvider == 2 ? nvidiaPrimary : geminiPrimary))
            : initialTargets.front().model;
        int initialProv = initialTargets.empty() ? primaryProvider : initialTargets.front().provider;
        std::wstring initialLabel = AiModels::formatModelPillLabel(initialProv, initialModel, thinkingLevel);

        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            ActiveJob job;
            job.chat_id = chatId;
            job.req_id = myReqId;
            job.cancel_flag = cancelFlag;
            job.model_label = initialLabel;
            job.status_tag = L"Thinking...";
            job.status_note = L"Thinking...";
            job.base_turns = snapshot;
            active_jobs_[chatId] = std::move(job);
        }

        upsertSavedSession(chatId, initialModel, snapshot);

        ctx_->show_answer_card(
            initialLabel + L" \u00B7 Thinking...",
            formatTranscript(snapshot, L"Thinking...")
        );

        std::thread([this, storedText, savedImages, geminiKey, groqKey, nvidiaKey,
                     primaryProvider, autoFailover, disabledModels, geminiPrimary, groqPrimary, nvidiaPrimary,
                     thinkingLevel, groqBrowserSearch, groqCodeExec, groqShowReasoning,
                     hasImages, chatId, myReqId, snapshot, cancelFlag]() {
            const std::string geminiContentsJson = !geminiKey.empty() ? buildGeminiContentsJson(snapshot) : "";

            auto isCancelled = [&]() -> bool {
                return cancelFlag && cancelFlag->load(std::memory_order_relaxed);
            };

            // Updates background job buffer ALWAYS, and pushes live to UI whenever user is viewing this chatId
            auto publishJobUpdate = [&](const std::wstring& modelLbl, const std::wstring& statusTag,
                                        const std::wstring& statusNote, const std::wstring* partialOverride = nullptr) {
                if (isCancelled()) return;
                bool showNow = false;
                std::wstring cardTitle, cardBody;
                {
                    std::lock_guard<std::mutex> lock(session_mtx_);
                    auto it = active_jobs_.find(chatId);
                    if (it == active_jobs_.end() || it->second.req_id != myReqId) return;
                    it->second.model_label = modelLbl;
                    it->second.status_tag = statusTag;
                    it->second.status_note = statusNote;
                    if (partialOverride) it->second.partial_text = *partialOverride;
                    if (active_chat_id_ == chatId) {
                        showNow = true;
                        cardTitle = modelLbl + L" \u00B7 " + statusTag;
                        cardBody = buildLiveJobTranscript(it->second);
                    }
                }
                if (showNow && ctx_ && ctx_->show_answer_card) {
                    ctx_->show_answer_card(cardTitle, cardBody);
                }
            };

            auto showError = [&](const std::wstring& errTitle, const std::wstring& errMsg) {
                if (isCancelled()) return;
                bool stillActive = false;
                std::vector<ChatTurn> cur;
                {
                    std::lock_guard<std::mutex> lock(session_mtx_);
                    auto jit = active_jobs_.find(chatId);
                    if (jit != active_jobs_.end() && jit->second.req_id == myReqId) {
                        active_jobs_.erase(jit);
                    }
                    if (active_chat_id_ == chatId) {
                        stillActive = true;
                        if (!turns_.empty() && turns_.back().is_user && turns_.back().text == storedText) {
                            turns_.pop_back();
                        }
                        cur = turns_;
                    }
                }
                // Persist an error turn if completed in background so reopening explains what happened
                if (!stillActive) {
                    std::vector<ChatTurn> bgErr = snapshot;
                    bgErr.push_back({ false, L"**[" + errTitle + L"]** " + errMsg, {} });
                    upsertSavedSession(chatId, (primaryProvider == 1 ? groqPrimary : (primaryProvider == 2 ? nvidiaPrimary : geminiPrimary)), bgErr);
                } else if (ctx_ && ctx_->show_answer_card) {
                    ctx_->show_answer_card(errTitle, formatTranscript(cur, L"[Error] " + errMsg));
                }
            };

            // If a configured provider hasn't fetched its live catalog yet, fetch it now before routing
            bool anyFresh = false;
            if (!geminiKey.empty() && !AiModels::Registry::instance().isLoaded(0)) {
                auto list = fetchGeminiModelsSync(geminiKey);
                if (!list.empty()) { AiModels::Registry::instance().setGeminiModels(list); anyFresh = true; }
            }
            if (!groqKey.empty() && !AiModels::Registry::instance().isLoaded(1)) {
                auto list = fetchGroqModelsSync(groqKey);
                if (!list.empty()) { AiModels::Registry::instance().setGroqModels(list); anyFresh = true; }
            }
            if (!nvidiaKey.empty() && !AiModels::Registry::instance().isLoaded(2)) {
                auto list = fetchNvidiaModelsSync(nvidiaKey);
                if (!list.empty()) { AiModels::Registry::instance().setNvidiaModels(list); anyFresh = true; }
            }
            if (anyFresh && ctx_ && ctx_->config) {
                AiModels::Registry::instance().syncToConfig(*ctx_->config);
                AiModels::ensureValidActiveProvider(*ctx_->config);
                ctx_->config->save();
            }

            std::vector<ModelTarget> candidates = buildCandidateTargets(
                primaryProvider, geminiPrimary, groqPrimary, nvidiaPrimary,
                !geminiKey.empty(), !groqKey.empty(), !nvidiaKey.empty(), autoFailover, hasImages, disabledModels
            );
            if (candidates.empty()) {
                showError(L"No Enabled Models", L"Open Settings -> AI -> Models to enable at least one model (or click Refresh Models).");
                return;
            }
            std::vector<std::wstring> triedKeys;
            bool discoveredGeminiThisReq = false;
            bool discoveredGroqThisReq = false;
            bool discoveredNvidiaThisReq = false;

            std::string finalAnswerUtf8;
            int usedProvider = primaryProvider;
            std::wstring usedModel = (primaryProvider == 1) ? groqPrimary : (primaryProvider == 2 ? nvidiaPrimary : geminiPrimary);
            bool succeeded = false;
            bool lastNetOk = false;
            DWORD lastStatus = 0;
            std::string lastErrorBody;
            std::wstring lastNetErr;
            std::wstring lastFailReason;

            for (size_t idx = 0; idx < candidates.size() && !succeeded && !isCancelled(); ++idx) {
                const ModelTarget target = candidates[idx];
                const std::wstring tKey = cooldownKey(target.provider, target.model);
                if (std::find(triedKeys.begin(), triedKeys.end(), tKey) != triedKeys.end()) {
                    continue;
                }
                triedKeys.push_back(tKey);

                // Pre-flight quota check for Groq: skip immediately if RPM/RPD limit is already reached and another model exists
                if (target.provider == 1) {
                    auto qs = AiModels::RateLimitTracker::instance().getSnapshot(target.model);
                    bool hasMoreCandidates = (idx + 1 < candidates.size());
                    if (qs.is_rpd_limited) {
                        std::wstring waitTxt = AiModels::formatWaitDuration(qs.rpd_reset_sec);
                        lastFailReason = AiModels::shortModelName(1, target.model) +
                            L" (RPD " + std::to_wstring(qs.rpd_used) + L"/" + std::to_wstring(qs.rpd_limit) + L", resets " + waitTxt + L")";
                        if (hasMoreCandidates) continue;
                        showError(L"Daily Limit Reached", lastFailReason + L". Switch model or wait for UTC midnight reset.");
                        return;
                    }
                    if (qs.is_rpm_limited) {
                        std::wstring waitTxt = AiModels::formatWaitDuration(qs.rpm_reset_sec);
                        lastFailReason = AiModels::shortModelName(1, target.model) +
                            L" (RPM " + std::to_wstring(qs.rpm_used) + L"/" + std::to_wstring(qs.rpm_limit) + L", resets " + waitTxt + L")";
                        if (hasMoreCandidates) continue;
                        showError(L"Minute Limit Reached", lastFailReason + L". Try again in " + waitTxt + L".");
                        return;
                    }
                }

                // Pre-flight quota check for NVIDIA NIM (40 RPM free tier)
                if (target.provider == 2) {
                    auto qs = AiModels::RateLimitTracker::instance().getNimSnapshot();
                    bool hasMoreCandidates = (idx + 1 < candidates.size());
                    if (qs.is_rpm_limited) {
                        std::wstring waitTxt = AiModels::formatWaitDuration(qs.rpm_reset_sec);
                        lastFailReason = L"NVIDIA NIM (RPM " + std::to_wstring(qs.rpm_used) + L"/" + std::to_wstring(qs.rpm_limit) + L", resets " + waitTxt + L")";
                        if (hasMoreCandidates) continue;
                        showError(L"Minute Limit Reached", lastFailReason + L". Try again in " + waitTxt + L".");
                        return;
                    }
                }

                // Actively track prompt sent & rolling RPM / daily RPD for this model
                AiModels::UsageTracker::instance().recordPrompt(target.model, ctx_ ? ctx_->config : nullptr);
                if (target.provider == 1) {
                    AiModels::RateLimitTracker::instance().recordAttempt(target.model, ctx_ ? ctx_->config : nullptr);
                } else if (target.provider == 2) {
                    AiModels::RateLimitTracker::instance().recordNimAttempt();
                }

                const std::wstring pillLabel = AiModels::formatModelPillLabel(target.provider, target.model, thinkingLevel);
                const int maxTries = (target.provider == 2 || (idx == 0 && !isModelCoolingDown(target.provider, target.model))) ? 2 : 1;
                bool useMinimalRetry = false;
                bool useNonStreamFallback = false;

                for (int attempt = 0; attempt < maxTries && !succeeded && !isCancelled(); ++attempt) {
                    if (idx > 0 && attempt == 0) {
                        std::wstring routeMsg = lastFailReason.empty()
                            ? (L"Routing to " + pillLabel + L"...")
                            : (lastFailReason + L" -> Routing to " + pillLabel + L"...");
                        publishJobUpdate(pillLabel, L"Switching...", routeMsg);
                    }

                    const bool isOpenAiCompat = (target.provider == 1 || target.provider == 2);
                    const bool nimNonStream = (target.provider == 2 && useNonStreamFallback);
                    const std::string body = (target.provider == 1)
                        ? buildGroqRequestJson(snapshot, target.model, thinkingLevel,
                                               groqBrowserSearch, groqCodeExec, groqShowReasoning, useMinimalRetry)
                        : ((target.provider == 2)
                            ? buildNvidiaRequestJson(snapshot, target.model, thinkingLevel, useMinimalRetry, !nimNonStream)
                            : buildGeminiRequestJson(geminiContentsJson, target.model, thinkingLevel, useMinimalRetry));

                    std::string repContent;
                    std::string repReasoning;
                    lastErrorBody.clear();
                    lastNetErr.clear();
                    lastStatus = 0;
                    int retryAfterSec = 0;
                    bool sseEmbeddedError = false;

                    std::wstring host = (target.provider == 1) ? kGroqHost : ((target.provider == 2) ? kNvidiaHost : kGeminiHost);
                    std::wstring path = (target.provider == 1)
                        ? L"/openai/v1/chat/completions"
                        : ((target.provider == 2)
                            ? L"/v1/chat/completions"
                            : (L"/v1beta/models/" + target.model + L":streamGenerateContent?alt=sse"));

                    std::vector<std::string> headers = {
                        "Content-Type: application/json",
                        nimNonStream ? "Accept: application/json" : "Accept: text/event-stream",
                        "Cache-Control: no-cache",
                        (target.provider == 1)
                            ? ("Authorization: Bearer " + AppConfig::toUtf8(groqKey))
                            : ((target.provider == 2)
                                ? ("Authorization: Bearer " + AppConfig::toUtf8(nvidiaKey))
                                : ("x-goog-api-key: " + AppConfig::toUtf8(geminiKey)))
                    };

                    std::string sseBuf;
                    std::string rawRespAccum;
                    const ULONGLONG reqStartTick = GetTickCount64();
                    bool ttftRecorded = false;
                    ULONGLONG lastUiTick = 0;
                    ULONGLONG lastThinkTick = 0;
                    std::vector<ChatTurn> liveTurns = snapshot;
                    liveTurns.push_back({ false, L"", {} });

                    auto processSseLine = [&](const std::string& rawLine) {
                        std::string line = rawLine;
                        if (!line.empty() && line.back() == '\r') line.pop_back();
                        if (line.rfind("data:", 0) != 0) return;

                        size_t start = 5;
                        while (start < line.size() && line[start] == ' ') start++;
                        std::string payload = line.substr(start);
                        if (payload.empty() || payload == "[DONE]") return;

                        if (hasTopLevelErrorObject(payload) && repContent.empty()) {
                            sseEmbeddedError = true;
                            lastErrorBody = payload;
                            return;
                        }

                        bool changed = false;
                        bool reasonArrived = false;
                        if (isOpenAiCompat) {
                            std::string dc, dr;
                            extractGroqDelta(payload, dc, dr);
                            if (!dr.empty()) { repReasoning += dr; reasonArrived = true; if (groqShowReasoning) changed = true; }
                            if (!dc.empty()) { repContent += dc; changed = true; }
                        } else {
                            std::string delta = extractGeminiReplyText(payload);
                            if (!delta.empty()) { repContent += delta; changed = true; }
                        }

                        if ((changed || reasonArrived) && !ttftRecorded) {
                            ttftRecorded = true;
                            recordModelTtft(target.provider, target.model,
                                static_cast<double>(std::max<ULONGLONG>(1, GetTickCount64() - reqStartTick)));
                        }

                        if (changed) {
                            std::string disp = isOpenAiCompat
                                ? composeGroqDisplayUtf8(repReasoning, repContent, groqShowReasoning, false)
                                : repContent;
                            if (!disp.empty()) {
                                ULONGLONG now = GetTickCount64();
                                if (lastUiTick == 0 || (now - lastUiTick) >= 33ULL) {
                                    lastUiTick = now;
                                    std::wstring dispW = AppConfig::fromUtf8(disp);
                                    publishJobUpdate(pillLabel, L"Streaming...", L"", &dispW);
                                }
                            }
                        } else if (reasonArrived && repContent.empty() && !groqShowReasoning) {
                            ULONGLONG now = GetTickCount64();
                            if (lastThinkTick == 0 || (now - lastThinkTick) >= 280ULL) {
                                lastThinkTick = now;
                                publishJobUpdate(pillLabel, L"Reasoning...",
                                    L"Thinking (" + std::to_wstring(repReasoning.size()) + L" chars)...");
                            }
                        }
                    };

                    // Smart adaptive timeout: fail over quickly from hung free endpoints when backups exist,
                    // while allowing generous time when running the final/only model
                    const bool hasBackups = autoFailover && (idx + 1 < candidates.size());
                    const bool isNimReasoner = (target.provider == 2 && AiModels::isNvidiaReasoningModel(target.model));
                    const int readTimeoutSec = hasBackups
                        ? (target.provider == 2 ? (isNimReasoner ? 55 : 35) : 30)
                        : (target.provider == 2 ? 95 : 60);
                    HttpUtils::RateLimitHeaders rlHeaders{};

                    if (nimNonStream) {
                        std::string respBody;
                        lastNetOk = HttpUtils::httpsRequest(
                            L"POST", host, path, headers, body, readTimeoutSec,
                            respBody, lastStatus, lastNetErr
                        );
                        if (lastNetOk && lastStatus == 200) {
                            extractGroqDelta(respBody, repContent, repReasoning);
                        } else {
                            lastErrorBody = std::move(respBody);
                        }
                    } else {
                        lastNetOk = HttpUtils::httpsStreamRequest(
                            L"POST", host, path, headers, body, readTimeoutSec,
                            [&](const char* data, size_t len) -> bool {
                                if (rawRespAccum.size() < 262144) rawRespAccum.append(data, len);
                                sseBuf.append(data, len);
                                size_t nl = 0;
                                while ((nl = sseBuf.find('\n')) != std::string::npos) {
                                    processSseLine(sseBuf.substr(0, nl));
                                    sseBuf.erase(0, nl + 1);
                                }
                                return true;
                            },
                            lastErrorBody, lastStatus, retryAfterSec, lastNetErr, cancelFlag.get(),
                            isOpenAiCompat ? &rlHeaders : nullptr
                        );
                    }
                    if (isCancelled()) return;

                    if (target.provider == 1 && lastNetOk && (rlHeaders.any() || lastStatus == 429)) {
                        AiModels::RateLimitTracker::instance().updateFromServerHeaders(
                            target.model,
                            rlHeaders.limit_requests, rlHeaders.remaining_requests, rlHeaders.reset_requests_sec,
                            rlHeaders.limit_tokens, rlHeaders.remaining_tokens, rlHeaders.reset_tokens_sec,
                            retryAfterSec, lastStatus, ctx_ ? ctx_->config : nullptr
                        );
                    } else if (target.provider == 2 && lastNetOk && lastStatus == 429) {
                        AiModels::RateLimitTracker::instance().markNimRateLimited(retryAfterSec);
                    }

                    if (lastNetOk && lastStatus == 200) {
                        if (!nimNonStream && !sseBuf.empty()) processSseLine(sseBuf);
                        // Some OpenAI-compatible gateways ignore stream:true and return a single JSON object without "data:"
                        if (isOpenAiCompat && repContent.empty() && repReasoning.empty() &&
                            !rawRespAccum.empty() && rawRespAccum.find('{') != std::string::npos &&
                            rawRespAccum.find("data:") == std::string::npos) {
                            extractGroqDelta(rawRespAccum, repContent, repReasoning);
                        }
                        std::string finalCandidate = isOpenAiCompat
                            ? composeGroqDisplayUtf8(repReasoning, repContent, groqShowReasoning, true)
                            : repContent;
                        if (!finalCandidate.empty()) {
                            finalAnswerUtf8 = std::move(finalCandidate);
                            usedProvider = target.provider;
                            usedModel = target.model;
                            succeeded = true;
                            break;
                        }
                        if (sseEmbeddedError) {
                            lastStatus = 503;
                        } else if (attempt + 1 < maxTries) {
                            // Empty 200: retry SAME model cleanly with minimal payload (and non-stream on NIM)
                            useMinimalRetry = true;
                            if (target.provider == 2) useNonStreamFallback = true;
                            continue;
                        }
                    }

                    // Record transparent short failure reason for the status banner
                    std::wstring shortM = AiModels::shortModelName(target.provider, target.model);
                    if (!lastNetOk) {
                        lastFailReason = shortM + L" (network error)";
                    } else if (lastStatus == 200) {
                        lastFailReason = shortM + L" (empty reply)";
                    } else {
                        lastFailReason = shortM + L" (HTTP " + std::to_wstring(lastStatus) + L")";
                    }

                    // Fatal auth errors (401/403): skip remaining models of THIS provider if failover is enabled
                    if (lastNetOk && (lastStatus == 401 || lastStatus == 403)) {
                        if (!autoFailover) {
                            idx = candidates.size();
                            break;
                        }
                        for (const auto& c : candidates) {
                            if (c.provider == target.provider) {
                                triedKeys.push_back(cooldownKey(c.provider, c.model));
                            }
                        }
                        break;
                    }

                    // HTTP 400 / 422 / 500 on optional thinking kwargs -> retry SAME model ONCE with clean minimal payload
                    if (lastNetOk && (lastStatus == 400 || lastStatus == 422 || lastStatus == 500)) {
                        if (isModelTermsOrUnsupportedError(lastErrorBody)) {
                            markModelCooldownMs(target.provider, target.model, 86400000ULL);
                            lastFailReason = shortM + L" (terms/unsupported)";
                            break;
                        }
                        if (!useMinimalRetry && attempt + 1 < maxTries) {
                            useMinimalRetry = true;
                            continue;
                        }
                        if (lastStatus != 500) break;
                    }

                    // Discover live models on first failover error for this provider
                    if (lastNetOk && isFailoverStatus(lastStatus)) {
                        bool refreshed = false;
                        if (target.provider == 0 && !discoveredGeminiThisReq && !geminiKey.empty()) {
                            discoveredGeminiThisReq = true;
                            auto list = fetchGeminiModelsSync(geminiKey);
                            if (!list.empty()) {
                                AiModels::Registry::instance().setGeminiModels(list);
                                refreshed = true;
                            }
                        } else if (target.provider == 1 && !discoveredGroqThisReq && !groqKey.empty()) {
                            discoveredGroqThisReq = true;
                            auto list = fetchGroqModelsSync(groqKey);
                            if (!list.empty()) {
                                AiModels::Registry::instance().setGroqModels(list);
                                refreshed = true;
                            }
                        } else if (target.provider == 2 && !discoveredNvidiaThisReq && !nvidiaKey.empty()) {
                            discoveredNvidiaThisReq = true;
                            auto list = fetchNvidiaModelsSync(nvidiaKey);
                            if (!list.empty()) {
                                AiModels::Registry::instance().setNvidiaModels(list);
                                refreshed = true;
                            }
                        }
                        if (refreshed) {
                            auto fresh = buildCandidateTargets(
                                primaryProvider, geminiPrimary, groqPrimary, nvidiaPrimary,
                                !geminiKey.empty(), !groqKey.empty(), !nvidiaKey.empty(), autoFailover, hasImages, disabledModels
                            );
                            for (const auto& f : fresh) {
                                std::wstring fk = cooldownKey(f.provider, f.model);
                                bool present = false;
                                for (const auto& c : candidates) {
                                    if (cooldownKey(c.provider, c.model) == fk) { present = true; break; }
                                }
                                if (!present) candidates.push_back(f);
                            }
                        }
                    }

                    // 429, 404, or 410 (EOL): cool down immediately and hop to next healthy model with minimal delay
                    if (lastNetOk && (lastStatus == 429 || lastStatus == 404 || lastStatus == 410)) {
                        markModelCooldown(target.provider, target.model, lastStatus, retryAfterSec);
                        if (lastStatus == 429 && !sleepInterruptible(60, cancelFlag)) return;
                        break;
                    }

                    // Stalled/timed-out model (e.g. Kimi K3 server hang): cool down and immediately try next healthy model
                    if (!lastNetOk && lastNetErr.find(L"12002") != std::wstring::npos) {
                        markModelCooldownMs(target.provider, target.model, 180000ULL);
                        break;
                    }

                    // 503 / 5xx high demand: cool down after retries on this model are exhausted
                    if (lastNetOk && isFailoverStatus(lastStatus) && (attempt + 1 >= maxTries)) {
                        markModelCooldown(target.provider, target.model, lastStatus, retryAfterSec);
                    }

                    int waitMs = 300 + static_cast<int>(GetTickCount64() % 220);
                    if (retryAfterSec > 0 && retryAfterSec <= 2) {
                        waitMs = retryAfterSec * 1000;
                    }
                    if (!sleepInterruptible(waitMs, cancelFlag)) return;
                }
            }

            if (isCancelled()) return;

            if (!succeeded) {
                if (!lastNetOk) {
                    showError(L"Connection Error", lastNetErr);
                } else if (lastStatus != 200) {
                    std::string err = extractJsonStringField(lastErrorBody, "message");
                    if (err.empty()) err = extractJsonStringField(lastErrorBody, "detail");
                    std::wstring errW = err.empty()
                        ? (L"HTTP Error " + std::to_wstring(lastStatus))
                        : AppConfig::fromUtf8(err);
                    showError(L"API Error", errW);
                } else {
                    showError(L"Empty Reply", L"Model returned an empty response.");
                }
                return;
            }

            // Actively track completed response for the exact model that generated it
            AiModels::UsageTracker::instance().recordResponse(usedModel, ctx_ ? ctx_->config : nullptr);

            appendChatHistoryTxt(usedModel, storedText, savedImages.size(), finalAnswerUtf8);
            std::wstring ansW = AppConfig::fromUtf8(finalAnswerUtf8);

            std::vector<ChatTurn> completed = snapshot;
            completed.push_back({ false, ansW, {} });

            bool stillActive = false;
            {
                std::lock_guard<std::mutex> lock(session_mtx_);
                auto jit = active_jobs_.find(chatId);
                if (jit != active_jobs_.end() && jit->second.req_id == myReqId) {
                    active_jobs_.erase(jit);
                }
                if (active_chat_id_ == chatId) {
                    stillActive = true;
                    turns_ = completed;
                }
            }

            upsertSavedSession(chatId, usedModel, completed);

            std::wstring finalTag = AiModels::formatModelPillLabel(usedProvider, usedModel, thinkingLevel);
            if (stillActive && ctx_ && ctx_->show_answer_card) {
                ctx_->show_answer_card(finalTag, formatTranscript(completed));
            }
        }).detach();
    }

public:
    std::wstring name() const override { return L"Quick Answer"; }

    void init(AppContext& ctx) override {
        ctx_ = &ctx;
        loadSessions();
        if (ctx_ && ctx_->config) {
            AiModels::Registry::instance().loadFromConfig(*ctx_->config);
            AiModels::ensureValidActiveProvider(*ctx_->config);
            AiModels::UsageTracker::instance().loadFromConfig(*ctx_->config);
            AiModels::RateLimitTracker::instance().loadFromConfig(*ctx_->config);
            if (!ctx_->config->gemini_api_key.empty()) HttpUtils::prewarmHost(kGeminiHost);
            if (!ctx_->config->groq_api_key.empty())   HttpUtils::prewarmHost(kGroqHost);
            if (!ctx_->config->nvidia_api_key.empty()) HttpUtils::prewarmHost(kNvidiaHost);
            triggerBackgroundModelDiscovery(false);
        }
    }

    void onConfigReload(AppContext& ctx) override {
        ctx_ = &ctx;
        loadSessions();
        {
            std::lock_guard<std::mutex> lock(model_mtx_);
            model_cooldown_until_.clear();
        }
        if (ctx_ && ctx_->config) {
            AiModels::Registry::instance().loadFromConfig(*ctx_->config);
            AiModels::ensureValidActiveProvider(*ctx_->config);
            AiModels::UsageTracker::instance().loadFromConfig(*ctx_->config);
            AiModels::RateLimitTracker::instance().loadFromConfig(*ctx_->config);
            if (!ctx_->config->gemini_api_key.empty()) HttpUtils::prewarmHost(kGeminiHost);
            if (!ctx_->config->groq_api_key.empty())   HttpUtils::prewarmHost(kGroqHost);
            if (!ctx_->config->nvidia_api_key.empty()) HttpUtils::prewarmHost(kNvidiaHost);
            triggerBackgroundModelDiscovery(false);
        }
    }

    void onPaletteHide() override {
        // Detach UI view ONLY — active background jobs keep running until finished or explicitly stopped!
        std::lock_guard<std::mutex> lock(session_mtx_);
        turns_.clear();
        active_chat_id_ = 0;
        active_chat_req_id_ = 0;
    }

    bool isGeneratingActiveChat() const override {
        std::lock_guard<std::mutex> lock(session_mtx_);
        return (active_chat_id_ != 0 && active_jobs_.count(active_chat_id_) > 0);
    }

    bool canRetryActiveChat() const override {
        std::lock_guard<std::mutex> lock(session_mtx_);
        if (active_chat_id_ == 0 || active_jobs_.count(active_chat_id_) > 0 || turns_.empty()) return false;
        for (const auto& t : turns_) {
            if (t.is_user) return true;
        }
        return false;
    }

    void retryActiveChatWithModel(int provider, const std::wstring& model) override {
        if (!ctx_ || !ctx_->config || model.empty()) return;
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            if (active_chat_id_ == 0 || active_jobs_.count(active_chat_id_) > 0 || turns_.empty()) return;
            // Remove any trailing assistant reply so retry cleanly replaces the last answer
            while (!turns_.empty() && !turns_.back().is_user) {
                turns_.pop_back();
            }
            if (turns_.empty()) return;
        }

        // Switch active provider & model cleanly to the chosen retry model
        int p = std::clamp(provider, 0, 2);
        ctx_->config->ai_provider = p;
        if (p == 1) ctx_->config->groq_model = model;
        else if (p == 2) ctx_->config->nvidia_model = model;
        else ctx_->config->gemini_model = model;
        ctx_->config->gemini_thinking_level = AiModels::clampThinkingLevel(p, model, ctx_->config->gemini_thinking_level);
        ctx_->config->save();

        fetchAiAnswer(L"", true);
    }

    void stopActiveGeneration() override {
        uint64_t chatId = 0;
        ActiveJob stoppedJob;
        bool found = false;
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            if (active_chat_id_ == 0) return;
            auto it = active_jobs_.find(active_chat_id_);
            if (it == active_jobs_.end()) return;
            chatId = active_chat_id_;
            if (it->second.cancel_flag) {
                it->second.cancel_flag->store(true, std::memory_order_relaxed);
            }
            stoppedJob = std::move(it->second);
            active_jobs_.erase(it);
            found = true;
        }
        if (!found) return;

        int prov = (ctx_ && ctx_->config) ? ctx_->config->ai_provider : 0;
        std::wstring activeModel = (ctx_ && ctx_->config)
            ? (prov == 1 ? ctx_->config->groq_model : (prov == 2 ? ctx_->config->nvidia_model : ctx_->config->gemini_model))
            : L"";
        std::wstring activeThink = (ctx_ && ctx_->config) ? ctx_->config->gemini_thinking_level : L"low";
        std::wstring cleanTitle = AiModels::formatModelPillLabel(prov, activeModel, activeThink);

        std::vector<ChatTurn> finalTurns = stoppedJob.base_turns;
        if (!stoppedJob.partial_text.empty()) {
            finalTurns.push_back({ false, stoppedJob.partial_text + L"\n\n*(Stopped)*", {} });
            {
                std::lock_guard<std::mutex> lock(session_mtx_);
                if (active_chat_id_ == chatId) turns_ = finalTurns;
            }
            upsertSavedSession(chatId, activeModel, finalTurns);
            if (ctx_ && ctx_->show_answer_card) {
                ctx_->show_answer_card(cleanTitle, formatTranscript(finalTurns));
            }
        } else {
            {
                std::lock_guard<std::mutex> lock(session_mtx_);
                if (active_chat_id_ == chatId) turns_ = finalTurns;
            }
            if (ctx_ && ctx_->show_answer_card) {
                ctx_->show_answer_card(cleanTitle, formatTranscript(finalTurns, L"Stopped."));
            }
        }
    }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        if (trigger == L"?") {
            if (ctx_ && ctx_->config) {
                if (!ctx_->config->gemini_api_key.empty()) HttpUtils::prewarmHost(kGeminiHost);
                if (!ctx_->config->groq_api_key.empty())   HttpUtils::prewarmHost(kGroqHost);
            if (!ctx_->config->nvidia_api_key.empty()) HttpUtils::prewarmHost(kNvidiaHost);
                const_cast<QuickAnswerPlugin*>(this)->triggerBackgroundModelDiscovery(false);
            }
            return ChipInfo{ L"?", L"Ask", RGB(167, 139, 250) };
        }
        return std::nullopt;
    }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (!active_chip.has_value() || active_chip->trigger != L"?") return;

        std::vector<std::wstring> imgs;
        std::wstring quote, question;
        parseIncomingPayload(text, imgs, quote, question);

        if (!question.empty() || !imgs.empty()) {
            SearchResult r;
            r.id = L"qa:ask";
            if (!imgs.empty() && question.empty()) {
                r.title = (imgs.size() == 1)
                    ? L"Ask AI about attached image"
                    : (L"Ask AI about " + std::to_wstring(imgs.size()) + L" attached images");
                r.subtitle = L"Press Enter to analyze, or type a question";
            } else {
                r.title = quote.empty() ? (L"Ask: \"" + question + L"\"") : (L"Reply: \"" + question + L"\"");
                r.subtitle = imgs.empty() ? L"" : (std::to_wstring(imgs.size()) + L" image(s) attached");
            }
            r.category = L"Quick Answer";
            r.badge = L"?";
            r.score = 3000;
            r.keep_open = true;
            r.accent = RGB(167, 139, 250);
            std::wstring fullPayload = text;
            r.on_execute = [this, fullPayload]() { fetchAiAnswer(fullPayload); };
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
            r.title = L"Type a question, or Ctrl+V / Ctrl+O to attach images";
            r.subtitle = L"Click model pill or Ctrl+M (models), Ctrl+T (thinking), Ctrl+R (retry with other model)";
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
                if (t.is_user) {
                    firstPrompt = makeSingleLineTitle(t);
                    break;
                }
            }

            std::wstring liveStatus;
            {
                std::lock_guard<std::mutex> lock(session_mtx_);
                auto jit = active_jobs_.find(sess.id);
                if (jit != active_jobs_.end()) {
                    liveStatus = jit->second.status_tag;
                }
            }
            size_t msgCount = sess.turns.size();
            std::wstring meta = !liveStatus.empty()
                ? (L"\u2022 " + liveStatus)
                : (formatRelativeTime(sess.updated_at) + L" \u00B7 " +
                   std::to_wstring(msgCount) + (msgCount == 1 ? L" msg" : L" msgs"));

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
