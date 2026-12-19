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
        int provider_idx = 0;
        std::wstring provider_id;
        std::wstring provider_name;
        std::wstring base_url;
        int format = 0; // 0 = OpenAI-Compatible, 1 = Gemini Native
        std::wstring api_key;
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

    static std::wstring cooldownKey(const std::wstring& providerId, const std::wstring& model) {
        return toLower(providerId) + L"|" + toLower(model);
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

        std::wstring out = L"Re:\n> ";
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

    void markModelCooldownMs(const std::wstring& providerId, const std::wstring& model, ULONGLONG durationMs) {
        if (durationMs == 0) return;
        std::lock_guard<std::mutex> lock(model_mtx_);
        model_cooldown_until_[cooldownKey(providerId, model)] = GetTickCount64() + durationMs;
    }

    void markModelCooldown(const std::wstring& providerId, const std::wstring& model, DWORD status, int retryAfterSec = 0) {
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
        markModelCooldownMs(providerId, model, durationMs);
    }

    bool isModelCoolingDown(const std::wstring& providerId, const std::wstring& model) {
        std::lock_guard<std::mutex> lock(model_mtx_);
        auto it = model_cooldown_until_.find(cooldownKey(providerId, model));
        if (it == model_cooldown_until_.end()) return false;
        return GetTickCount64() < it->second;
    }

    bool isModelBlockedForSession(const std::wstring& providerId, const std::wstring& model) {
        std::lock_guard<std::mutex> lock(model_mtx_);
        auto it = model_cooldown_until_.find(cooldownKey(providerId, model));
        if (it == model_cooldown_until_.end()) return false;
        ULONGLONG now = GetTickCount64();
        return it->second > now && (it->second - now) > 600000ULL;
    }

    void recordModelTtft(const std::wstring& providerId, const std::wstring& model, double ttftMs) {
        if (ttftMs < 1.0) return;
        std::lock_guard<std::mutex> lock(model_mtx_);
        std::wstring k = cooldownKey(providerId, model);
        auto it = model_ttft_ema_ms_.find(k);
        if (it == model_ttft_ema_ms_.end()) model_ttft_ema_ms_[k] = ttftMs;
        else it->second = it->second * 0.65 + ttftMs * 0.35;
    }

    double getModelTtftMs(const std::wstring& providerId, const std::wstring& model) {
        std::lock_guard<std::mutex> lock(model_mtx_);
        auto it = model_ttft_ema_ms_.find(cooldownKey(providerId, model));
        return (it == model_ttft_ema_ms_.end()) ? 2500.0 : it->second;
    }

    static bool isExcludedNonChatModel(const std::string& lowName) {
        static const char* kExcluded[] = {
            "whisper", "tts", "orpheus", "playai", "guard", "safeguard",
            "embed", "rerank", "moderation", "audio", "speech", "parakeet",
            "imagen", "veo", "diffusion", "flux", "sdxl", "dall-e", "realtime",
            "transcribe", "aqa", "robotics", "computer-use", "deep-research",
            "bionemo", "alphafold", "proteina", "nvclip", "deplot", "riva",
            "translate", "ocr", "parse", "reward", "corrdiff", "fourcastnet",
            "molmim", "diffdock", "openfold", "esmfold", "boltz"
        };
        for (const char* ex : kExcluded) {
            if (lowName.find(ex) != std::string::npos) return true;
        }
        return false;
    }

    static std::vector<std::wstring> fetchProviderModelsSync(const AiProviderProfile& prof) {
        std::wstring key = HttpUtils::sanitizeApiKey(prof.api_key);
        if (key.empty() || prof.base_url.empty()) return {};

        HttpUtils::HttpsUrlParts url;
        if (!HttpUtils::parseHttpsUrl(prof.base_url, url)) return {};

        std::string resp;
        DWORD status = 0;
        std::wstring err;

        if (prof.isGeminiNative()) {
            std::wstring path = HttpUtils::joinPath(url.base_path, L"/models?pageSize=200");
            std::vector<std::string> headers = { "x-goog-api-key: " + AppConfig::toUtf8(key) };
            if (!HttpUtils::httpsRequest(L"GET", url.host, path, headers, "", 12, resp, status, err) || status != 200) {
                return {};
            }

            size_t modelsPos = resp.find("\"models\"");
            if (modelsPos == std::string::npos) return {};
            size_t arrStart = resp.find('[', modelsPos);
            if (arrStart == std::string::npos) return {};

            std::vector<std::wstring> out;
            size_t pos = arrStart + 1;
            while (pos < resp.size() && out.size() < 80) {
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
                std::string low = toLowerAscii(name);
                if (isExcludedNonChatModel(low) || low.find("image") != std::string::npos) continue;

                std::wstring wName = AppConfig::fromUtf8(name);
                bool dup = false;
                for (const auto& e : out) if (toLower(e) == toLower(wName)) { dup = true; break; }
                if (!dup) out.push_back(std::move(wName));
            }
            return out;
        }

        // Standard OpenAI-Compatible GET {base_url}/models
        std::wstring path = HttpUtils::joinPath(url.base_path, L"/models");
        std::vector<std::string> headers = { "Authorization: Bearer " + AppConfig::toUtf8(key) };
        if (!HttpUtils::httpsRequest(L"GET", url.host, path, headers, "", 12, resp, status, err) || status != 200) {
            return {};
        }

        size_t dataPos = resp.find("\"data\"");
        size_t arrStart = (dataPos != std::string::npos) ? resp.find('[', dataPos) : resp.find('[');
        if (arrStart == std::string::npos) return {};

        std::vector<std::wstring> out;
        size_t pos = arrStart + 1;
        while (pos < resp.size() && out.size() < 200) {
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
            if (isExcludedNonChatModel(toLowerAscii(id))) continue;

            std::wstring wId = AppConfig::fromUtf8(id);
            bool dup = false;
            for (const auto& e : out) if (toLower(e) == toLower(wId)) { dup = true; break; }
            if (!dup) out.push_back(std::move(wId));
        }
        return out;
    }

    void prewarmConfiguredProviders() const {
        if (!ctx_ || !ctx_->config) return;
        for (const auto& p : ctx_->config->ai_providers) {
            if (p.isConfigured()) HttpUtils::prewarmUrl(p.base_url);
        }
    }

    void triggerBackgroundModelDiscovery(bool forceRefresh = false) {
        if (!ctx_ || !ctx_->config) return;
        std::vector<AiProviderProfile> toFetch;
        for (const auto& p : ctx_->config->ai_providers) {
            if (!p.isConfigured()) continue;
            if (forceRefresh || !AiModels::Registry::instance().isLoaded(p.id)) {
                toFetch.push_back(p);
            }
        }
        if (toFetch.empty()) return;

        bool expected = false;
        if (!bg_fetching_models_.compare_exchange_strong(expected, true)) return;

        std::thread([this, toFetch]() {
            bool anyFetched = false;
            for (const auto& prof : toFetch) {
                auto list = fetchProviderModelsSync(prof);
                if (!list.empty()) {
                    AiModels::Registry::instance().setModels(prof.id, list);
                    anyFetched = true;
                }
            }
            if (anyFetched && ctx_ && ctx_->config) {
                AiModels::Registry::instance().syncToConfig(*ctx_->config);
                AiModels::ensureValidActiveProvider(*ctx_->config);
                ctx_->config->save();
            }
            bg_fetching_models_.store(false, std::memory_order_relaxed);
        }).detach();
    }

    std::vector<ModelTarget> buildCandidateTargets(const std::vector<AiProviderProfile>& providers,
                                                   int primaryProviderIdx,
                                                   bool autoFailover,
                                                   bool hasImages,
                                                   const std::set<std::wstring>& disabledModels) {
        std::vector<ModelTarget> ordered;
        int n = static_cast<int>(providers.size());
        if (n == 0) return ordered;

        auto isDisabled = [&](const std::wstring& provId, const std::wstring& m) {
            return disabledModels.count(AppConfig::modelDisableKeyById(provId, m)) > 0;
        };

        auto addUnique = [&](int pIdx, const AiProviderProfile& p, const std::wstring& m) {
            if (m.empty() || !p.isConfigured()) return;
            if (isDisabled(p.id, m)) return;
            if (hasImages && !AiModels::isVisionModel(p.format, m)) return;

            std::wstring key = cooldownKey(p.id, m);
            for (const auto& ex : ordered) {
                if (cooldownKey(ex.provider_id, ex.model) == key) return;
            }
            ordered.push_back({ pIdx, p.id, p.name, p.base_url, p.format, HttpUtils::sanitizeApiKey(p.api_key), m });
        };

        auto appendProviderPool = [&](int pIdx) {
            if (pIdx < 0 || pIdx >= n) return;
            const auto& p = providers[static_cast<size_t>(pIdx)];
            if (!p.isConfigured()) return;

            auto live = AiModels::Registry::instance().getModels(p.id);
            const auto& fetched = !live.empty() ? live : p.fetched_models;

            if (!p.active_model.empty()) {
                addUnique(pIdx, p, p.active_model);
            }
            for (const auto& m : p.custom_models) addUnique(pIdx, p, m);
            for (const auto& m : fetched) addUnique(pIdx, p, m);
        };

        int first = std::clamp(primaryProviderIdx, 0, n - 1);
        if (!providers[static_cast<size_t>(first)].isConfigured()) {
            for (int i = 0; i < n; ++i) {
                if (providers[static_cast<size_t>(i)].isConfigured()) { first = i; break; }
            }
        }

        appendProviderPool(first);
        if (autoFailover) {
            for (int i = 0; i < n; ++i) {
                if (i != first) appendProviderPool(i);
            }
        } else if (hasImages && ordered.empty()) {
            for (int i = 0; i < n; ++i) {
                if (i != first) appendProviderPool(i);
            }
        }

        // If vision filter excluded all models on an OpenAI-compatible provider, allow primary model anyway
        if (ordered.empty() && hasImages) {
            const auto& p = providers[static_cast<size_t>(first)];
            if (p.isConfigured() && !p.active_model.empty() && !isDisabled(p.id, p.active_model)) {
                ordered.push_back({ first, p.id, p.name, p.base_url, p.format, HttpUtils::sanitizeApiKey(p.api_key), p.active_model });
            }
        }

        std::vector<ModelTarget> healthy;
        std::vector<ModelTarget> cooling;
        for (size_t i = 0; i < ordered.size(); ++i) {
            const auto& t = ordered[i];
            if (i > 0 && isModelBlockedForSession(t.provider_id, t.model)) continue;
            if (isModelCoolingDown(t.provider_id, t.model)) cooling.push_back(t);
            else healthy.push_back(t);
        }

        // Keep user's primary model at index 0; sort healthy backups by fastest observed TTFT
        if (healthy.size() > 2) {
            std::stable_sort(healthy.begin() + 1, healthy.end(), [&](const ModelTarget& a, const ModelTarget& b) {
                return getModelTtftMs(a.provider_id, a.model) < getModelTtftMs(b.provider_id, b.model);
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

        int prov = ctx_->config ? ctx_->config->clampProviderIdx(ctx_->config->ai_provider) : -1;
        const auto* actP = (ctx_->config && prov >= 0) ? ctx_->config->getProvider(prov) : nullptr;
        std::wstring activeModel = (actP && !actP->active_model.empty()) ? actP->active_model : found.model;
        std::wstring activeThink = ctx_->config ? ctx_->config->ai_thinking_level : L"low";

        ctx_->show_answer_card(
            ctx_->config ? AiModels::formatModelPillLabel(*ctx_->config, prov, activeModel, activeThink) : AiModels::shortModelName(activeModel),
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
                contentW = L"Describe.";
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
                                              bool webSearch = false,
                                              bool minimalPayload = false) {
        const std::wstring lowModel = toLower(model);
        const std::wstring effThink = AiModels::clampThinkingLevel(1, model, requestedThinkingLevel);
        const bool isGemma = AiModels::isGemmaModel(model);

        std::string body = "{";
        if (!minimalPayload && !isGemma) {
            const std::string sysPrompt = "Direct, accurate. Use only basic Markdown (headings, bold, lists, tables, code blocks) and $...$/$$...$$ for math/chem. ASCII punctuation only; no emojis or filler.";
            body += "\"systemInstruction\":{\"parts\":[{\"text\":\"" + jsonEscape(sysPrompt) + "\"}]},";
        }

        if (!minimalPayload && webSearch && !isGemma) {
            body += "\"tools\":[{\"google_search\":{}}],";
        }

        bool isFlashLiteNativeMinimal = (lowModel.find(L"flash-lite") != std::wstring::npos && effThink == L"minimal");
        if (!minimalPayload && effThink != L"off" && !isFlashLiteNativeMinimal) {
            std::string lvlUpper = toUpperAscii(AppConfig::toUtf8(effThink));
            body += "\"generationConfig\":{\"thinkingConfig\":{\"thinkingLevel\":\"" + lvlUpper + "\"}},";
        }

        body += "\"contents\":" + contentsJson + "}";
        return body;
    }

    static std::string buildOpenAiRequestJson(const std::vector<ChatTurn>& list,
                                              const std::wstring& baseUrl,
                                              const std::wstring& model,
                                              const std::wstring& requestedThinkingLevel,
                                              bool showReasoning,
                                              bool webSearch = false,
                                              bool codeExec = false,
                                              bool minimalPayload = false,
                                              bool useStream = true) {
        const std::wstring lowModel = toLower(model);
        const std::wstring lowUrl = toLower(baseUrl);
        const std::wstring effThink = AiModels::clampThinkingLevel(0, model, requestedThinkingLevel);
        const bool isReasoner = AiModels::isReasoningModel(0, model);
        const bool visionOk = AiModels::isVisionModel(0, model);
        const bool isNim = (lowUrl.find(L"nvidia.com") != std::wstring::npos);

        std::string body = "{\"model\":\"" + jsonEscape(AppConfig::toUtf8(model)) +
                           "\",\"stream\":" + (useStream ? "true" : "false");

        if (!minimalPayload && isReasoner && effThink != L"off") {
            if (isNim && (lowModel.find(L"qwen3") != std::wstring::npos || lowModel.find(L"qwq") != std::wstring::npos ||
                          lowModel.find(L"nemotron-3") != std::wstring::npos)) {
                body += std::string(",\"chat_template_kwargs\":{\"enable_thinking\":") +
                        ((effThink != L"minimal") ? "true}" : "false}");
            } else if (isNim && (lowModel.find(L"kimi-k2") != std::wstring::npos || lowModel.find(L"deepseek") != std::wstring::npos)) {
                body += std::string(",\"chat_template_kwargs\":{\"thinking\":") +
                        ((effThink != L"minimal") ? "true}" : "false}");
            } else if (isNim && lowModel.find(L"minimax-m3") != std::wstring::npos) {
                std::string mode = (effThink == L"minimal") ? "disabled" : ((effThink == L"high") ? "enabled" : "adaptive");
                body += ",\"chat_template_kwargs\":{\"thinking_mode\":\"" + mode + "\"}";
            } else {
                std::string effApi = (effThink == L"minimal") ? "none" : ((effThink == L"xhigh") ? "high" : AppConfig::toUtf8(effThink));
                if (effApi == "none" && (lowModel.find(L"gpt-oss") != std::wstring::npos || lowModel.find(L"kimi-k3") != std::wstring::npos)) {
                    effApi = "low";
                }
                body += ",\"reasoning_effort\":\"" + effApi + "\"";
            }
            if (lowUrl.find(L"groq.com") != std::wstring::npos && lowModel.find(L"qwen3") != std::wstring::npos) {
                body += showReasoning ? ",\"reasoning_format\":\"parsed\"" : ",\"reasoning_format\":\"hidden\"";
            }
        }

        // Groq GPT-OSS built-in tools: browser_search & code_interpreter
        if (!minimalPayload && (webSearch || codeExec) && AiModels::isGroqToolModel(baseUrl, model)) {
            std::string tools;
            if (webSearch) tools += "{\"type\":\"browser_search\"}";
            if (codeExec) {
                if (!tools.empty()) tools += ",";
                tools += "{\"type\":\"code_interpreter\"}";
            }
            if (!tools.empty()) {
                body += ",\"tools\":[" + tools + "]";
            }
        }

        const std::string sysPrompt = "Direct, accurate. Use only basic Markdown (headings, bold, lists, tables, code blocks) and $...$/$$...$$ for math/chem. ASCII punctuation only; no emojis or filler.";
        body += ",\"messages\":[{\"role\":\"system\",\"content\":\"" + jsonEscape(sysPrompt) + "\"}";

        size_t startIdx = list.size();
        size_t budgetChars = 0;
        constexpr size_t kHistoryCharBudget = 24000;
        while (startIdx > 0) {
            size_t idx = startIdx - 1;
            size_t turnLen = list[idx].text.size() + 64;
            if (startIdx < list.size() && (budgetChars + turnLen > kHistoryCharBudget || (list.size() - idx) > 14)) {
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
                if (contentW.empty()) contentW = L"Describe.";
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

    // ==================== MAIN OPEN-PROVIDER STREAMING ENGINE ====================
    void fetchAiAnswer(const std::wstring& rawPayload, bool retryExistingLastTurn = false) {
        if (!ctx_ || !ctx_->config || !ctx_->show_answer_card) return;

        if (!ctx_->config->hasAnyConfiguredProvider()) {
            std::wstring msg;
            appendTaggedBlock(msg, L"INFO",
                L"No AI provider configured yet. Open QuickPalette Settings (gear icon or Ctrl+,) -> AI -> click + Add to configure any OpenAI-Compatible or Gemini Native provider (see ? Guide inside Settings).");
            ctx_->show_answer_card(L"Add AI Provider", msg);
            return;
        }

        std::vector<std::wstring> rawImages;
        std::wstring quote, question;
        parseIncomingPayload(rawPayload, rawImages, quote, question);

        const AppConfig cfgSnapshot = *ctx_->config;
        const int primaryProviderIdx = cfgSnapshot.clampProviderIdx(cfgSnapshot.ai_provider);
        const bool autoFailover = cfgSnapshot.ai_auto_failover;
        const std::wstring thinkingLevel = cfgSnapshot.ai_thinking_level.empty() ? L"low" : cfgSnapshot.ai_thinking_level;
        const bool showReasoning = cfgSnapshot.ai_show_thinking;
        const bool webSearch = cfgSnapshot.ai_web_search;
        const bool codeExec = cfgSnapshot.ai_code_exec;

        std::wstring storedText;
        if (!quote.empty()) {
            storedText.push_back(kQuoteMark);
            storedText += quote;
            storedText.push_back(kQuoteMark);
        }
        storedText += question.empty() ? L"Describe." : question;

        uint64_t chatId = 0;
        uint64_t myReqId = ++req_seq_;
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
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
            cfgSnapshot.ai_providers, primaryProviderIdx, autoFailover, hasImages, cfgSnapshot.disabled_models
        );

        std::wstring initialModel = initialTargets.empty()
            ? (cfgSnapshot.getProvider(primaryProviderIdx) ? cfgSnapshot.getProvider(primaryProviderIdx)->active_model : L"")
            : initialTargets.front().model;
        int initialProvIdx = initialTargets.empty() ? primaryProviderIdx : initialTargets.front().provider_idx;
        std::wstring initialLabel = AiModels::formatModelPillLabel(cfgSnapshot, initialProvIdx, initialModel, thinkingLevel);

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

        std::thread([this, storedText, savedImages, cfgSnapshot, primaryProviderIdx,
                     autoFailover, thinkingLevel, showReasoning, webSearch, codeExec,
                     hasImages, chatId, myReqId, snapshot, cancelFlag]() {

            auto isCancelled = [&]() -> bool {
                return cancelFlag && cancelFlag->load(std::memory_order_relaxed);
            };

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
                if (!stillActive) {
                    std::vector<ChatTurn> bgErr = snapshot;
                    bgErr.push_back({ false, L"**[" + errTitle + L"]** " + errMsg, {} });
                    upsertSavedSession(chatId, L"", bgErr);
                } else if (ctx_ && ctx_->show_answer_card) {
                    ctx_->show_answer_card(errTitle, formatTranscript(cur, L"[Error] " + errMsg));
                }
            };

            // Discover live models on demand for any configured provider whose catalog isn't loaded yet
            bool anyFresh = false;
            for (const auto& p : cfgSnapshot.ai_providers) {
                if (p.isConfigured() && p.custom_models.empty() && !AiModels::Registry::instance().isLoaded(p.id)) {
                    auto list = fetchProviderModelsSync(p);
                    if (!list.empty()) {
                        AiModels::Registry::instance().setModels(p.id, list);
                        anyFresh = true;
                    }
                }
            }
            if (anyFresh && ctx_ && ctx_->config) {
                AiModels::Registry::instance().syncToConfig(*ctx_->config);
                AiModels::ensureValidActiveProvider(*ctx_->config);
                ctx_->config->save();
            }

            std::vector<ModelTarget> candidates = buildCandidateTargets(
                cfgSnapshot.ai_providers, primaryProviderIdx, autoFailover, hasImages, cfgSnapshot.disabled_models
            );
            if (candidates.empty()) {
                showError(L"No Enabled Models", L"Open Settings -> AI -> Models to enable a model, click Refresh Models, or add a custom model ID.");
                return;
            }

            bool needGeminiContents = false;
            for (const auto& c : candidates) if (c.format == 1) { needGeminiContents = true; break; }
            const std::string geminiContentsJson = needGeminiContents ? buildGeminiContentsJson(snapshot) : "";

            std::vector<std::wstring> triedKeys;
            std::set<std::wstring> refreshedProvIds;

            std::string finalAnswerUtf8;
            int usedProvIdx = primaryProviderIdx;
            std::wstring usedModel;
            bool succeeded = false;
            bool lastNetOk = false;
            DWORD lastStatus = 0;
            std::string lastErrorBody;
            std::wstring lastNetErr;
            std::wstring lastFailReason;

            for (size_t idx = 0; idx < candidates.size() && !succeeded && !isCancelled(); ++idx) {
                const ModelTarget target = candidates[idx];
                const std::wstring tKey = cooldownKey(target.provider_id, target.model);
                if (std::find(triedKeys.begin(), triedKeys.end(), tKey) != triedKeys.end()) {
                    continue;
                }
                triedKeys.push_back(tKey);

                HttpUtils::HttpsUrlParts urlParts;
                std::wstring urlErr;
                if (!HttpUtils::parseHttpsUrl(target.base_url, urlParts, &urlErr)) {
                    lastNetOk = false;
                    lastNetErr = target.provider_name + L": " + urlErr;
                    lastFailReason = target.provider_name + L" (invalid HTTPS URL)";
                    continue;
                }

                const std::wstring pillLabel = AiModels::formatModelPillLabel(cfgSnapshot, target.provider_idx, target.model, thinkingLevel);
                const int maxTries = (idx == 0 && !isModelCoolingDown(target.provider_id, target.model)) ? 2 : 1;
                bool useMinimalRetry = false;
                bool useNonStreamFallback = false;

                for (int attempt = 0; attempt < maxTries && !succeeded && !isCancelled(); ++attempt) {
                    if (idx > 0 && attempt == 0) {
                        std::wstring routeMsg = lastFailReason.empty()
                            ? (L"Routing to " + pillLabel + L"...")
                            : (lastFailReason + L" -> Routing to " + pillLabel + L"...");
                        publishJobUpdate(pillLabel, L"Switching...", routeMsg);
                    }

                    const bool isOpenAiCompat = (target.format == 0);
                    const bool nonStream = (isOpenAiCompat && useNonStreamFallback);
                    const std::string body = isOpenAiCompat
                        ? buildOpenAiRequestJson(snapshot, target.base_url, target.model, thinkingLevel,
                                                 showReasoning, webSearch, codeExec, useMinimalRetry, !nonStream)
                        : buildGeminiRequestJson(geminiContentsJson, target.model, thinkingLevel, webSearch, useMinimalRetry);

                    std::string repContent;
                    std::string repReasoning;
                    lastErrorBody.clear();
                    lastNetErr.clear();
                    lastStatus = 0;
                    int retryAfterSec = 0;
                    bool sseEmbeddedError = false;

                    std::wstring path = isOpenAiCompat
                        ? HttpUtils::joinPath(urlParts.base_path, L"/chat/completions")
                        : HttpUtils::joinPath(urlParts.base_path, L"/models/" + target.model + L":streamGenerateContent?alt=sse");

                    std::vector<std::string> headers = {
                        "Content-Type: application/json",
                        nonStream ? "Accept: application/json" : "Accept: text/event-stream",
                        "Cache-Control: no-cache",
                        isOpenAiCompat
                            ? ("Authorization: Bearer " + AppConfig::toUtf8(target.api_key))
                            : ("x-goog-api-key: " + AppConfig::toUtf8(target.api_key))
                    };

                    std::string sseBuf;
                    std::string rawRespAccum;
                    const ULONGLONG reqStartTick = GetTickCount64();
                    bool ttftRecorded = false;
                    ULONGLONG lastUiTick = 0;
                    ULONGLONG lastThinkTick = 0;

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
                            if (!dr.empty()) { repReasoning += dr; reasonArrived = true; if (showReasoning) changed = true; }
                            if (!dc.empty()) { repContent += dc; changed = true; }
                        } else {
                            std::string delta = extractGeminiReplyText(payload);
                            if (!delta.empty()) { repContent += delta; changed = true; }
                        }

                        if ((changed || reasonArrived) && !ttftRecorded) {
                            ttftRecorded = true;
                            recordModelTtft(target.provider_id, target.model,
                                static_cast<double>(std::max<ULONGLONG>(1, GetTickCount64() - reqStartTick)));
                        }

                        if (changed) {
                            std::string disp = isOpenAiCompat
                                ? composeGroqDisplayUtf8(repReasoning, repContent, showReasoning, false)
                                : repContent;
                            if (!disp.empty()) {
                                ULONGLONG now = GetTickCount64();
                                if (lastUiTick == 0 || (now - lastUiTick) >= 33ULL) {
                                    lastUiTick = now;
                                    std::wstring dispW = AppConfig::fromUtf8(disp);
                                    publishJobUpdate(pillLabel, L"Streaming...", L"", &dispW);
                                }
                            }
                        } else if (reasonArrived && repContent.empty() && !showReasoning) {
                            ULONGLONG now = GetTickCount64();
                            if (lastThinkTick == 0 || (now - lastThinkTick) >= 280ULL) {
                                lastThinkTick = now;
                                publishJobUpdate(pillLabel, L"Reasoning...",
                                    L"Thinking (" + std::to_wstring(repReasoning.size()) + L" chars)...");
                            }
                        }
                    };

                    const bool hasBackups = autoFailover && (idx + 1 < candidates.size());
                    const bool isReasoner = AiModels::isReasoningModel(target.format, target.model);
                    const int readTimeoutSec = hasBackups ? (isReasoner ? 55 : 35) : 95;

                    if (nonStream) {
                        std::string respBody;
                        lastNetOk = HttpUtils::httpsRequest(
                            L"POST", urlParts.host, path, headers, body, readTimeoutSec,
                            respBody, lastStatus, lastNetErr
                        );
                        if (lastNetOk && lastStatus == 200) {
                            extractGroqDelta(respBody, repContent, repReasoning);
                        } else {
                            lastErrorBody = std::move(respBody);
                        }
                    } else {
                        lastNetOk = HttpUtils::httpsStreamRequest(
                            L"POST", urlParts.host, path, headers, body, readTimeoutSec,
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
                            lastErrorBody, lastStatus, retryAfterSec, lastNetErr, cancelFlag.get()
                        );
                    }
                    if (isCancelled()) return;

                    if (lastNetOk && lastStatus == 200) {
                        if (!nonStream && !sseBuf.empty()) processSseLine(sseBuf);
                        if (isOpenAiCompat && repContent.empty() && repReasoning.empty() &&
                            !rawRespAccum.empty() && rawRespAccum.find('{') != std::string::npos &&
                            rawRespAccum.find("data:") == std::string::npos) {
                            extractGroqDelta(rawRespAccum, repContent, repReasoning);
                        }
                        std::string finalCandidate = isOpenAiCompat
                            ? composeGroqDisplayUtf8(repReasoning, repContent, showReasoning, true)
                            : repContent;
                        if (!finalCandidate.empty()) {
                            finalAnswerUtf8 = std::move(finalCandidate);
                            usedProvIdx = target.provider_idx;
                            usedModel = target.model;
                            succeeded = true;
                            break;
                        }
                        if (sseEmbeddedError) {
                            lastStatus = 503;
                        } else if (attempt + 1 < maxTries) {
                            useMinimalRetry = true;
                            if (isOpenAiCompat) useNonStreamFallback = true;
                            continue;
                        }
                    }

                    std::wstring shortM = AiModels::shortModelName(target.model);
                    if (!lastNetOk) lastFailReason = shortM + L" (network error)";
                    else if (lastStatus == 200) lastFailReason = shortM + L" (empty reply)";
                    else lastFailReason = shortM + L" (HTTP " + std::to_wstring(lastStatus) + L")";

                    if (lastNetOk && (lastStatus == 401 || lastStatus == 403)) {
                        if (!autoFailover) {
                            idx = candidates.size();
                            break;
                        }
                        for (const auto& c : candidates) {
                            if (c.provider_id == target.provider_id) {
                                triedKeys.push_back(cooldownKey(c.provider_id, c.model));
                            }
                        }
                        break;
                    }

                    if (lastNetOk && (lastStatus == 400 || lastStatus == 422 || lastStatus == 500)) {
                        if (isModelTermsOrUnsupportedError(lastErrorBody)) {
                            markModelCooldownMs(target.provider_id, target.model, 86400000ULL);
                            lastFailReason = shortM + L" (unsupported)";
                            break;
                        }
                        if (!useMinimalRetry && attempt + 1 < maxTries) {
                            useMinimalRetry = true;
                            continue;
                        }
                        if (lastStatus != 500) break;
                    }

                    if (lastNetOk && isFailoverStatus(lastStatus) && refreshedProvIds.insert(target.provider_id).second) {
                        if (const auto* prof = cfgSnapshot.getProvider(target.provider_idx)) {
                            auto list = fetchProviderModelsSync(*prof);
                            if (!list.empty()) {
                                AiModels::Registry::instance().setModels(prof->id, list);
                                auto fresh = buildCandidateTargets(
                                    cfgSnapshot.ai_providers, primaryProviderIdx, autoFailover, hasImages, cfgSnapshot.disabled_models
                                );
                                for (const auto& f : fresh) {
                                    std::wstring fk = cooldownKey(f.provider_id, f.model);
                                    bool present = false;
                                    for (const auto& c : candidates) {
                                        if (cooldownKey(c.provider_id, c.model) == fk) { present = true; break; }
                                    }
                                    if (!present) candidates.push_back(f);
                                }
                            }
                        }
                    }

                    if (lastNetOk && (lastStatus == 429 || lastStatus == 404 || lastStatus == 410)) {
                        markModelCooldown(target.provider_id, target.model, lastStatus, retryAfterSec);
                        if (lastStatus == 429 && !sleepInterruptible(60, cancelFlag)) return;
                        break;
                    }

                    if (!lastNetOk && lastNetErr.find(L"12002") != std::wstring::npos) {
                        markModelCooldownMs(target.provider_id, target.model, 180000ULL);
                        break;
                    }

                    if (lastNetOk && isFailoverStatus(lastStatus) && (attempt + 1 >= maxTries)) {
                        markModelCooldown(target.provider_id, target.model, lastStatus, retryAfterSec);
                    }

                    int waitMs = 300 + static_cast<int>(GetTickCount64() % 220);
                    if (retryAfterSec > 0 && retryAfterSec <= 2) waitMs = retryAfterSec * 1000;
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

            std::wstring finalTag = AiModels::formatModelPillLabel(cfgSnapshot, usedProvIdx, usedModel, thinkingLevel);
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
            prewarmConfiguredProviders();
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
            prewarmConfiguredProviders();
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
        int p = ctx_->config->clampProviderIdx(provider);
        if (p < 0) return;
        ctx_->config->ai_provider = p;
        if (auto* prof = ctx_->config->getProvider(p)) {
            prof->active_model = model;
            ctx_->config->ai_thinking_level = AiModels::clampThinkingLevel(prof->format, model, ctx_->config->ai_thinking_level);
        }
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

        int prov = (ctx_ && ctx_->config) ? ctx_->config->clampProviderIdx(ctx_->config->ai_provider) : -1;
        const auto* actP = (ctx_ && ctx_->config && prov >= 0) ? ctx_->config->getProvider(prov) : nullptr;
        std::wstring activeModel = actP ? actP->active_model : L"";
        std::wstring activeThink = (ctx_ && ctx_->config) ? ctx_->config->ai_thinking_level : L"low";
        std::wstring cleanTitle = (ctx_ && ctx_->config)
            ? AiModels::formatModelPillLabel(*ctx_->config, prov, activeModel, activeThink)
            : L"AI";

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
                prewarmConfiguredProviders();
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

        size_t limit = std::min<size_t>(snap.size(), kMaxSavedSessions);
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
