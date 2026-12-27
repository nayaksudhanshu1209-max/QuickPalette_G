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
    static constexpr size_t  kMaxPromptImages  = 3; // Exact Groq vision cap for qwen/qwen3.8-27b

    struct ChatTurn {
        bool is_user = true;
        std::wstring text;
        std::vector<std::wstring> images; // Disk paths under <DataDir>/ai_images/
    };

    struct SavedSession {
        uint64_t id = 0;
        int64_t updated_at = 0;
        std::wstring model;
        std::vector<ChatTurn> turns;
    };

    struct ActiveJob {
        uint64_t chat_id = 0;
        uint64_t req_id = 0;
        std::shared_ptr<std::atomic<bool>> cancel_flag;
        std::wstring model_label;
        std::wstring status_tag;
        std::wstring status_note;
        std::wstring partial_text;
        std::vector<ChatTurn> base_turns;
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

    // Per-model cooldown & EMA TTFT (ms) for fast Groq failover
    std::unordered_map<std::wstring, ULONGLONG> model_cooldown_until_;
    std::unordered_map<std::wstring, double> model_ttft_ema_ms_;

    static std::filesystem::path getSessionsFilePath() {
        return std::filesystem::path(AppConfig::getDataDir()) / L"ai_sessions.dat";
    }

    static std::filesystem::path getHistoryTxtPath() {
        return std::filesystem::path(AppConfig::getDataDir()) / L"ai_history.txt";
    }

    static std::filesystem::path getAiImagesDir() {
        return std::filesystem::path(AppConfig::getDataDir()) / L"ai_images";
    }

    static std::string toLowerAscii(std::string s) {
        for (char& c : s) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        }
        return s;
    }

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

    static bool hasTopLevelErrorObject(const std::string& json) {
        size_t valPos = 0;
        if (!findTopLevelFieldPos(json, "error", valPos)) return false;
        return (valPos < json.size() && (json[valPos] == '{' || json[valPos] == '"'));
    }

    static DWORD extractEmbeddedErrorStatus(const std::string& json) {
        std::string low = toLowerAscii(json);
        if (low.find("rate_limit") != std::string::npos || low.find("\"code\":429") != std::string::npos) return 429;
        if (low.find("capacity") != std::string::npos || low.find("\"code\":498") != std::string::npos) return 498;
        if (low.find("too large") != std::string::npos || low.find("\"code\":413") != std::string::npos) return 413;
        if (low.find("invalid_request") != std::string::npos || low.find("\"code\":400") != std::string::npos) return 400;
        if (low.find("\"code\":401") != std::string::npos) return 401;
        if (low.find("\"code\":403") != std::string::npos) return 403;
        if (low.find("\"code\":404") != std::string::npos) return 404;
        if (low.find("\"code\":422") != std::string::npos) return 422;
        if (low.find("\"code\":500") != std::string::npos) return 500;
        return 503;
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
            if (close == std::string::npos) break;
            pos = close + 8;
            while (pos < raw.size() && (raw[pos] == '\n' || raw[pos] == '\r')) pos++;
        }
        return out;
    }

    static std::string composeGroqDisplayUtf8(const std::string& reasoning, const std::string& content,
                                              bool showReasoning, bool fallbackReasoningIfEmpty = false) {
        std::string cleanContent = showReasoning ? content : stripThinkTags(content);
        if (!showReasoning) {
            if (!cleanContent.empty() || !fallbackReasoningIfEmpty || reasoning.empty()) {
                return cleanContent;
            }
            return "> *Thinking (reached token limit before final summary):*\n\n" + reasoning;
        }
        if (reasoning.empty()) return cleanContent;
        std::string out = "> *Thinking:* ";
        for (char c : reasoning) {
            if (c == '\r') continue;
            if (c == '\n') out += "\n> ";
            else out.push_back(c);
        }
        if (!cleanContent.empty()) out += "\n\n" + cleanContent;
        return out;
    }

    // ==================== COOLDOWN, TTFT & LIVE /models DISCOVERY ====================
    static bool isModelDecommissionedOrUnsupported(const std::string& errBody) {
        std::string low = toLowerAscii(errBody);
        return (low.find("model_decommissioned") != std::string::npos ||
                low.find("has been decommissioned") != std::string::npos ||
                low.find("model_terms_required") != std::string::npos ||
                low.find("does not exist") != std::string::npos ||
                low.find("does not support chat completions") != std::string::npos);
    }

    static bool isGroqFailoverStatus(DWORD status) {
        // Includes Groq's custom 498 (Flex Tier Capacity Exceeded) per Dec 2026 Groq error docs
        return status == 429 || status == 498 || status == 500 || status == 502 ||
               status == 503 || status == 504 || status == 404 || status == 410;
    }

    void markModelCooldownMs(const std::wstring& model, ULONGLONG durationMs) {
        if (durationMs == 0) return;
        std::lock_guard<std::mutex> lock(model_mtx_);
        model_cooldown_until_[GroqModels::lowerCopy(model)] = GetTickCount64() + durationMs;
    }

    void markModelCooldown(const std::wstring& model, DWORD status, int retryAfterSec = 0) {
        ULONGLONG ms = 0;
        if (status == 429) {
            ms = (retryAfterSec > 0 && retryAfterSec <= 300) ? static_cast<ULONGLONG>(retryAfterSec) * 1000ULL : 45000ULL;
        } else if (status == 498 || status == 503 || status == 502 || status == 504) {
            ms = (retryAfterSec > 0 && retryAfterSec <= 120) ? static_cast<ULONGLONG>(retryAfterSec) * 1000ULL : 35000ULL;
        } else if (status == 500) {
            ms = 45000ULL;
        } else if (status == 404 || status == 410) {
            ms = 86400000ULL;
        }
        markModelCooldownMs(model, ms);
    }

    bool isModelCoolingDown(const std::wstring& model) {
        std::lock_guard<std::mutex> lock(model_mtx_);
        auto it = model_cooldown_until_.find(GroqModels::lowerCopy(model));
        return it != model_cooldown_until_.end() && GetTickCount64() < it->second;
    }

    bool isModelBlockedForSession(const std::wstring& model) {
        std::lock_guard<std::mutex> lock(model_mtx_);
        auto it = model_cooldown_until_.find(GroqModels::lowerCopy(model));
        if (it == model_cooldown_until_.end()) return false;
        ULONGLONG now = GetTickCount64();
        return it->second > now && (it->second - now) > 600000ULL;
    }

    void recordModelTtft(const std::wstring& model, double ttftMs) {
        if (ttftMs < 1.0) return;
        std::lock_guard<std::mutex> lock(model_mtx_);
        std::wstring k = GroqModels::lowerCopy(model);
        auto it = model_ttft_ema_ms_.find(k);
        if (it == model_ttft_ema_ms_.end()) model_ttft_ema_ms_[k] = ttftMs;
        else it->second = it->second * 0.65 + ttftMs * 0.35;
    }

    double getModelTtftMs(const std::wstring& model) {
        std::lock_guard<std::mutex> lock(model_mtx_);
        auto it = model_ttft_ema_ms_.find(GroqModels::lowerCopy(model));
        return (it == model_ttft_ema_ms_.end()) ? 1200.0 : it->second;
    }

    static std::vector<std::wstring> fetchGroqModelsSync(const std::wstring& rawKey) {
        std::wstring key = HttpUtils::sanitizeApiKey(rawKey);
        if (key.empty()) return {};

        std::string resp;
        DWORD status = 0;
        std::wstring err;
        std::vector<std::string> headers = { "Authorization: Bearer " + AppConfig::toUtf8(key) };
        if (!HttpUtils::httpsRequest(L"GET", GroqModels::kHost, GroqModels::kModelsPath, headers, "", 12, resp, status, err) ||
            status != 200) {
            return {};
        }

        size_t dataPos = resp.find("\"data\"");
        size_t arrStart = (dataPos != std::string::npos) ? resp.find('[', dataPos) : resp.find('[');
        if (arrStart == std::string::npos) return {};

        std::vector<std::wstring> out;
        size_t pos = arrStart + 1;
        while (pos < resp.size() && out.size() < 120) {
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
            if (GroqModels::isExcludedNonChatModel(toLowerAscii(id))) continue;

            std::wstring wId = AppConfig::fromUtf8(id);
            bool dup = false;
            for (const auto& e : out) if (GroqModels::lowerCopy(e) == GroqModels::lowerCopy(wId)) { dup = true; break; }
            if (!dup) out.push_back(std::move(wId));
        }
        return out;
    }

    void prewarmGroq() const {
        if (ctx_ && ctx_->config && ctx_->config->hasGroqKey()) {
            HttpUtils::prewarmUrl(GroqModels::kBaseUrl);
        }
    }

    void triggerBackgroundModelDiscovery(bool forceRefresh = false) {
        if (!ctx_ || !ctx_->config || !ctx_->config->hasGroqKey()) return;
        if (!forceRefresh && GroqModels::Registry::instance().isLoaded()) return;

        bool expected = false;
        if (!bg_fetching_models_.compare_exchange_strong(expected, true)) return;

        std::wstring key = ctx_->config->groq_api_key;
        std::thread([this, key]() {
            auto list = fetchGroqModelsSync(key);
            if (!list.empty()) {
                GroqModels::Registry::instance().setModels(list);
                if (ctx_ && ctx_->config) {
                    GroqModels::Registry::instance().syncToConfig(*ctx_->config);
                    GroqModels::ensureActiveModelValid(*ctx_->config);
                    ctx_->config->save();
                }
            }
            bg_fetching_models_.store(false, std::memory_order_relaxed);
        }).detach();
    }

    std::vector<std::wstring> buildCandidateModels(const AppConfig& cfg, bool hasImages) {
        std::vector<std::wstring> ordered;
        auto pushUnique = [&](const std::wstring& m) {
            if (m.empty() || cfg.isGroqModelDisabled(m)) return;
            if (hasImages && !GroqModels::isVisionModel(m)) return;
            std::wstring lm = GroqModels::lowerCopy(m);
            for (const auto& ex : ordered) if (GroqModels::lowerCopy(ex) == lm) return;
            ordered.push_back(m);
        };

        // 1. User's active model first (if compatible with images)
        pushUnique(cfg.groq_model);

        // 2. Remaining enabled Groq models when failover is on (or auto-routing images to qwen/qwen3.8-27b!)
        if (cfg.groq_auto_failover || (hasImages && ordered.empty())) {
            for (const auto& m : GroqModels::getEnabledModels(cfg)) {
                pushUnique(m);
            }
        }

        // If user attached an image and qwen/qwen3.8-27b wasn't in fetched list yet, still include it unless explicitly disabled
        if (hasImages && ordered.empty() && !cfg.isGroqModelDisabled(L"qwen/qwen3.8-27b")) {
            ordered.push_back(L"qwen/qwen3.8-27b");
        }

        std::vector<std::wstring> healthy;
        std::vector<std::wstring> cooling;
        for (size_t i = 0; i < ordered.size(); ++i) {
            const auto& m = ordered[i];
            if (i > 0 && isModelBlockedForSession(m)) continue;
            if (isModelCoolingDown(m)) cooling.push_back(m);
            else healthy.push_back(m);
        }

        // Keep user's preferred model at index 0; sort healthy backups by fastest observed TTFT
        if (healthy.size() > 2) {
            std::stable_sort(healthy.begin() + 1, healthy.end(), [&](const std::wstring& a, const std::wstring& b) {
                return getModelTtftMs(a) < getModelTtftMs(b);
            });
        }
        healthy.insert(healthy.end(), cooling.begin(), cooling.end());
        return healthy;
    }

    static std::string mimeFromPath(const std::wstring& path) {
        std::wstring low = GroqModels::lowerCopy(path);
        if (low.size() > 4 && low.substr(low.size() - 4) == L".png") return "image/png";
        if (low.size() > 5 && low.substr(low.size() - 5) == L".webp") return "image/webp";
        return "image/jpeg";
    }

    static std::string readFileAsBase64(const std::wstring& path) {
        std::ifstream f(std::filesystem::path(path), std::ios::binary | std::ios::ate);
        if (!f.is_open()) return {};
        auto sz = f.tellg();
        if (sz <= 0 || sz > 10 * 1024 * 1024) return {};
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
            if (clean.size() >= 68) { clean += L"..."; break; }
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

    // ==================== PERSISTENT SESSION STORAGE (<DataDir>/ai_sessions.dat) ====================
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
        std::filesystem::path p = getSessionsFilePath();
        if (p.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(p.parent_path(), ec);
        }
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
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
                for (uint32_t k = 0; k < ic; ++k) writeString(f, t.images[k]);
            }
        }
    }

    void loadSessions() {
        std::lock_guard<std::mutex> lock(history_mtx_);
        saved_sessions_.clear();

        std::filesystem::path p = getSessionsFilePath();
        std::ifstream f(p, std::ios::binary);
        if (!f.is_open()) return;

        char magic[4]{};
        if (!f.read(magic, 4) || magic[0] != 'Q' || magic[1] != 'P' || magic[2] != 'C') return;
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
                if (!model.empty()) s.model = model;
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

        std::filesystem::path hp = getHistoryTxtPath();
        if (hp.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(hp.parent_path(), ec);
        }
        std::ofstream f(hp, std::ios::app | std::ios::binary);
        if (!f.is_open()) return;

        std::vector<std::wstring> dummyImgs;
        std::wstring quote, question;
        parseIncomingPayload(promptText, dummyImgs, quote, question);

        f << "============================================================\r\n";
        f << "[" << timeBuf << "] Groq Model: " << AppConfig::toUtf8(model) << "\r\n";
        if (userImgCount > 0) f << "Attached Images: " << userImgCount << "\r\n";
        if (!quote.empty())   f << "Quoted: " << AppConfig::toUtf8(quote) << "\r\n";
        f << "Q: " << AppConfig::toUtf8(question) << "\r\n";
        f << "A: " << answerUtf8 << "\r\n\r\n";
    }

    void openSavedSession(uint64_t chatId) {
        if (!ctx_ || !ctx_->show_answer_card) return;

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
                if (s.id == chatId) { found = s; ok = true; break; }
            }
        }
        if (!ok || found.turns.empty()) return;

        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            active_chat_id_ = found.id;
            active_chat_req_id_ = 0;
            turns_ = found.turns;
        }

        std::wstring activeModel = (ctx_->config && !ctx_->config->groq_model.empty()) ? ctx_->config->groq_model : found.model;
        std::wstring activeThink = ctx_->config ? ctx_->config->groq_thinking_level : L"low";

        ctx_->show_answer_card(
            GroqModels::formatModelPillLabel(activeModel, activeThink),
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

    // ==================== EXACT OFFICIAL GROQ CHAT COMPLETIONS JSON BUILDER ====================
    static std::string buildGroqRequestJson(const std::vector<ChatTurn>& list,
                                            const std::wstring& model,
                                            const std::wstring& requestedThinkingLevel,
                                            bool showReasoning,
                                            int maxTokens = 0,
                                            bool minimalPayload = false,
                                            bool compactHistory = false,
                                            bool useStream = true,
                                            const std::unordered_map<std::wstring, std::string>* imgB64Cache = nullptr) {
        const std::wstring lowModel = GroqModels::lowerCopy(model);
        const std::wstring effThink = GroqModels::clampThinkingLevel(model, requestedThinkingLevel);
        const bool isReasoner = GroqModels::isReasoningModel(model);
        const bool visionOk = GroqModels::isVisionModel(model);

        std::string body = "{\"model\":\"" + jsonEscape(AppConfig::toUtf8(model)) +
                           "\",\"stream\":" + (useStream ? "true" : "false");

        // Exact official Groq reasoning parameters (include_reasoning & reasoning_format are mutually exclusive!)
        if (!minimalPayload && isReasoner && effThink != L"off") {
            if (lowModel.find(L"gpt-oss") != std::wstring::npos ||
                lowModel.find(L"muse-spark") != std::wstring::npos) {
                body += ",\"reasoning_effort\":\"" + AppConfig::toUtf8(effThink) + "\"";
                body += showReasoning ? ",\"include_reasoning\":true" : ",\"include_reasoning\":false";
            } else if (lowModel.find(L"qwen3") != std::wstring::npos) {
                if (effThink == L"none") {
                    body += ",\"reasoning_effort\":\"none\"";
                } else {
                    body += ",\"reasoning_effort\":\"" + AppConfig::toUtf8(effThink) + "\"";
                    body += showReasoning ? ",\"reasoning_format\":\"parsed\"" : ",\"reasoning_format\":\"hidden\"";
                }
            } else {
                body += ",\"reasoning_effort\":\"" + AppConfig::toUtf8(effThink) + "\"";
            }
        }

        // Official Groq output token cap key: max_completion_tokens (clamped to model ceiling)
        if (!minimalPayload && maxTokens > 0) {
            int capped = std::clamp(maxTokens, 16, GroqModels::maxCompletionTokensCeiling(model));
            body += ",\"max_completion_tokens\":" + std::to_string(capped);
        }

        body += ",\"messages\":[";
        const std::string sysPrompt =
            "Direct, accurate, well-structured answers. Use clean Markdown (headings, bold, lists, tables, fenced code blocks) and $...$/$$...$$ for math or chemistry. No filler.";
        body += "{\"role\":\"system\",\"content\":\"" + jsonEscape(sysPrompt) + "\"}";

        // Trim trailing assistant turns (prevents HTTP 400 assistant-prefill issues)
        size_t endIdx = list.size();
        while (endIdx > 0 && !list[endIdx - 1].is_user) endIdx--;

        size_t startIdx = endIdx;
        if (compactHistory && endIdx > 0) {
            // 413 recovery mode: send only the latest user turn so request fits comfortably under Groq's size limit
            startIdx = endIdx - 1;
        } else {
            size_t budgetChars = 0;
            constexpr size_t kHistoryCharBudget = 20000;
            while (startIdx > 0) {
                size_t idx = startIdx - 1;
                size_t turnLen = list[idx].text.size() + 64;
                if (startIdx < endIdx && (budgetChars + turnLen > kHistoryCharBudget || (endIdx - idx) > 12)) {
                    break;
                }
                budgetChars += turnLen;
                startIdx = idx;
            }
        }

        // Attach images ONLY for the single most recent user turn with images (within last 3 turns)
        size_t activeImgTurnIdx = std::wstring::npos;
        size_t imgLookbackStart = (endIdx > 3) ? (endIdx - 3) : startIdx;
        if (imgLookbackStart < startIdx) imgLookbackStart = startIdx;
        for (size_t i = endIdx; i > imgLookbackStart; --i) {
            size_t idx = i - 1;
            if (list[idx].is_user && !list[idx].images.empty()) {
                activeImgTurnIdx = idx;
                break;
            }
        }

        const size_t maxImgs = GroqModels::maxImagesForModel(model);
        const size_t maxTotalB64Bytes = compactHistory ? (1400u * 1024u) : (3100u * 1024u); // Safely under Groq's 4MB base64 limit

        for (size_t i = startIdx; i < endIdx; ++i) {
            const auto& t = list[i];
            std::wstring contentW = t.is_user ? formatPromptForModel(t.text) : t.text;
            std::string role = t.is_user ? "user" : "assistant";

            bool attachImgs = (t.is_user && visionOk && i == activeImgTurnIdx && !t.images.empty());
            if (attachImgs) {
                if (contentW.empty()) contentW = L"Describe this image clearly.";
                std::string parts = "[{\"type\":\"text\",\"text\":\"" + jsonEscape(AppConfig::toUtf8(contentW)) + "\"}";
                size_t added = 0;
                size_t usedB64 = 0;
                for (const auto& imgPath : t.images) {
                    if (added >= maxImgs) break;
                    std::string b64;
                    if (imgB64Cache) {
                        auto cit = imgB64Cache->find(imgPath);
                        if (cit != imgB64Cache->end()) b64 = cit->second;
                    }
                    if (b64.empty()) b64 = readFileAsBase64(imgPath);
                    if (b64.empty()) continue;
                    if (added > 0 && usedB64 + b64.size() > maxTotalB64Bytes) break;
                    parts += ",{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:" +
                             mimeFromPath(imgPath) + ";base64," + b64 + "\"}}";
                    usedB64 += b64.size();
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

    // ==================== MAIN BULLETPROOF GROQ STREAMING ENGINE ====================
    void fetchGroqAnswer(const std::wstring& rawPayload, bool retryExistingLastTurn = false) {
        if (!ctx_ || !ctx_->config || !ctx_->show_answer_card) return;

        if (!ctx_->config->hasGroqKey()) {
            std::wstring msg;
            appendTaggedBlock(msg, L"INFO",
                L"Groq API key not set yet. Open QuickPalette Settings (gear icon or Ctrl+,) -> Groq AI -> paste your Groq API key and click Save & Apply.");
            ctx_->show_answer_card(L"Add Groq Key", msg);
            return;
        }

        std::vector<std::wstring> rawImages;
        std::wstring quote, question;
        parseIncomingPayload(rawPayload, rawImages, quote, question);

        const AppConfig cfgSnapshot = *ctx_->config;
        const std::wstring apiKey = HttpUtils::sanitizeApiKey(cfgSnapshot.groq_api_key);
        const std::wstring thinkingLevel = cfgSnapshot.groq_thinking_level.empty() ? L"low" : cfgSnapshot.groq_thinking_level;
        const bool showReasoning = cfgSnapshot.groq_show_thinking;
        const bool autoFailover = cfgSnapshot.groq_auto_failover;

        std::wstring storedText;
        if (!quote.empty()) {
            storedText.push_back(kQuoteMark);
            storedText += quote;
            storedText.push_back(kQuoteMark);
        }
        storedText += question.empty() ? L"Describe this image." : question;

        uint64_t chatId = 0;
        uint64_t myReqId = ++req_seq_;
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            if (active_chat_id_ != 0 && active_jobs_.count(active_chat_id_) > 0) return;
            if (active_chat_id_ == 0) {
                active_chat_id_ = (static_cast<uint64_t>(std::time(nullptr)) << 16) ^ ((GetTickCount64() ^ myReqId) & 0xFFFF);
            }
            chatId = active_chat_id_;
            active_chat_req_id_ = myReqId;
        }

        std::vector<ChatTurn> snapshot;
        auto cancelFlag = std::make_shared<std::atomic<bool>>(false);

        if (retryExistingLastTurn) {
            std::lock_guard<std::mutex> lock(session_mtx_);
            if (turns_.empty() || !turns_.back().is_user) return;
            storedText = turns_.back().text;
            rawImages = turns_.back().images;
            snapshot = turns_;
        } else {
            std::lock_guard<std::mutex> lock(session_mtx_);
            turns_.push_back({ true, storedText, rawImages });
            snapshot = turns_;
        }

        bool hasImages = !rawImages.empty();
        if (!hasImages) {
            size_t lookStart = (snapshot.size() > 3) ? (snapshot.size() - 3) : 0;
            for (size_t i = lookStart; i < snapshot.size(); ++i) {
                if (snapshot[i].is_user && !snapshot[i].images.empty()) { hasImages = true; break; }
            }
        }

        std::vector<std::wstring> initialTargets = buildCandidateModels(cfgSnapshot, hasImages);
        std::wstring initialModel = initialTargets.empty() ? cfgSnapshot.groq_model : initialTargets.front();
        std::wstring initialLabel = GroqModels::formatModelPillLabel(initialModel, thinkingLevel);
        std::wstring startStatus = (!retryExistingLastTurn && !rawImages.empty()) ? L"Preparing image..." : L"Thinking...";

        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            ActiveJob job;
            job.chat_id = chatId;
            job.req_id = myReqId;
            job.cancel_flag = cancelFlag;
            job.model_label = initialLabel;
            job.status_tag = startStatus;
            job.status_note = startStatus;
            job.base_turns = snapshot;
            active_jobs_[chatId] = std::move(job);
        }

        ctx_->show_answer_card(
            initialLabel + L" \u00B7 " + startStatus,
            formatTranscript(snapshot, startStatus)
        );

        std::thread([this, storedText, rawImages, retryExistingLastTurn, initialModel, initialLabel,
                     cfgSnapshot, apiKey, autoFailover, thinkingLevel, showReasoning,
                     hasImages, chatId, myReqId, snapshot, cancelFlag]() mutable {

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

            // 1. Off-UI-thread compact image prep (1024px -> 768px -> 512px if needed so Groq 4MB base64 limit never hits)
            std::vector<std::wstring> savedImages;
            if (retryExistingLastTurn) {
                savedImages = rawImages;
            } else if (!rawImages.empty()) {
                ULONGLONG tick = GetTickCount64();
                auto aiImgDir = getAiImagesDir();
                std::error_code dirEc;
                std::filesystem::create_directories(aiImgDir, dirEc);
                for (size_t i = 0; i < rawImages.size() && savedImages.size() < kMaxPromptImages; ++i) {
                    if (isCancelled()) return;
                    std::wstring dst = (aiImgDir / (L"att_" + std::to_wstring(chatId) + L"_" +
                        std::to_wstring(tick) + L"_" + std::to_wstring(i) + L".jpg")).wstring();
                    if (ShellUtils::prepareImageForAi(rawImages[i], dst, 1024)) {
                        std::error_code fec;
                        auto fsz = std::filesystem::file_size(std::filesystem::path(dst), fec);
                        if (!fec && fsz > 420u * 1024u) {
                            ShellUtils::prepareImageForAi(rawImages[i], dst, 768);
                            fsz = std::filesystem::file_size(std::filesystem::path(dst), fec);
                            if (!fec && fsz > 380u * 1024u) {
                                ShellUtils::prepareImageForAi(rawImages[i], dst, 512);
                            }
                        }
                        savedImages.push_back(std::move(dst));
                    }
                }
                if (!snapshot.empty() && snapshot.back().is_user) snapshot.back().images = savedImages;
                {
                    std::lock_guard<std::mutex> lock(session_mtx_);
                    auto jit = active_jobs_.find(chatId);
                    if (jit != active_jobs_.end() && jit->second.req_id == myReqId &&
                        !jit->second.base_turns.empty() && jit->second.base_turns.back().is_user) {
                        jit->second.base_turns.back().images = savedImages;
                    }
                    if (active_chat_id_ == chatId && !turns_.empty() && turns_.back().is_user && turns_.back().text == storedText) {
                        turns_.back().images = savedImages;
                    }
                }
                publishJobUpdate(initialLabel, L"Thinking...", L"Thinking...");
            }

            upsertSavedSession(chatId, initialModel, snapshot);

            // Single-pass Base64 cache in RAM across failovers
            std::unordered_map<std::wstring, std::string> imgB64Cache;
            if (hasImages) {
                size_t lookStart = (snapshot.size() > 3) ? (snapshot.size() - 3) : 0;
                for (size_t i = snapshot.size(); i > lookStart; --i) {
                    const auto& trn = snapshot[i - 1];
                    if (trn.is_user && !trn.images.empty()) {
                        for (size_t k = 0; k < trn.images.size() && k < kMaxPromptImages; ++k) {
                            std::string b64 = readFileAsBase64(trn.images[k]);
                            if (!b64.empty()) imgB64Cache[trn.images[k]] = std::move(b64);
                        }
                        break;
                    }
                }
            }
            if (isCancelled()) return;

            std::vector<std::wstring> candidates = buildCandidateModels(cfgSnapshot, hasImages);
            if (candidates.empty()) {
                if (hasImages) {
                    showError(L"Vision Model Disabled", L"Enable qwen/qwen3.8-27b in Settings -> Groq AI -> Models to analyze images.");
                } else {
                    showError(L"No Enabled Models", L"Open Settings -> Groq AI -> Models to enable at least one Groq model.");
                }
                return;
            }

            std::vector<std::wstring> triedModels;
            std::string finalAnswerUtf8;
            std::wstring usedModel;
            bool succeeded = false;
            bool lastNetOk = false;
            DWORD lastStatus = 0;
            std::string lastErrorBody;
            std::wstring lastNetErr;
            std::wstring lastFailReason;
            std::wstring lastTriedModelShort;

            for (size_t idx = 0; idx < candidates.size() && !succeeded && !isCancelled(); ++idx) {
                const std::wstring targetModel = candidates[idx];
                const std::wstring mKey = GroqModels::lowerCopy(targetModel);
                if (std::find(triedModels.begin(), triedModels.end(), mKey) != triedModels.end()) continue;
                triedModels.push_back(mKey);
                lastTriedModelShort = GroqModels::shortModelName(targetModel);

                const std::wstring pillLabel = GroqModels::formatModelPillLabel(targetModel, thinkingLevel);
                const bool hasBackups = autoFailover && (idx + 1 < candidates.size());
                const int maxTries = 2;
                bool useMinimalRetry = false;
                bool useCompactHistory = false;
                bool useNonStreamFallback = false;

                for (int attempt = 0; attempt < maxTries && !succeeded && !isCancelled(); ++attempt) {
                    if (idx > 0 && attempt == 0) {
                        std::wstring routeMsg = lastFailReason.empty()
                            ? (L"Routing to " + pillLabel + L"...")
                            : (lastFailReason + L" -> Routing to " + pillLabel + L"...");
                        publishJobUpdate(pillLabel, L"Switching...", routeMsg);
                    }

                    const bool nonStream = useNonStreamFallback;
                    const int targetMaxTokens = cfgSnapshot.getGroqModelMaxTokens(targetModel);
                    const std::string body = buildGroqRequestJson(
                        snapshot, targetModel, thinkingLevel, showReasoning,
                        targetMaxTokens, useMinimalRetry, useCompactHistory, !nonStream, &imgB64Cache
                    );

                    std::string repContent;
                    std::string repReasoning;
                    lastErrorBody.clear();
                    lastNetErr.clear();
                    lastStatus = 0;
                    int retryAfterSec = 0;
                    bool sseEmbeddedError = false;

                    std::vector<std::string> headers = {
                        "Content-Type: application/json",
                        nonStream ? "Accept: application/json" : "Accept: text/event-stream",
                        "Cache-Control: no-cache",
                        "Authorization: Bearer " + AppConfig::toUtf8(apiKey)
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
                        std::string dc, dr;
                        extractGroqDelta(payload, dc, dr);
                        if (!dr.empty()) { repReasoning += dr; reasonArrived = true; if (showReasoning) changed = true; }
                        if (!dc.empty()) { repContent += dc; changed = true; }

                        if ((changed || reasonArrived) && !ttftRecorded) {
                            ttftRecorded = true;
                            recordModelTtft(targetModel,
                                static_cast<double>(std::max<ULONGLONG>(1, GetTickCount64() - reqStartTick)));
                        }

                        if (changed) {
                            std::string disp = composeGroqDisplayUtf8(repReasoning, repContent, showReasoning, false);
                            if (!disp.empty()) {
                                ULONGLONG now = GetTickCount64();
                                if (lastUiTick == 0 || (now - lastUiTick) >= 45ULL) {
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

                    const bool isReasoner = GroqModels::isReasoningModel(targetModel);
                    const int readTimeoutSec = hasBackups
                        ? ((hasImages || isReasoner) ? 30 : 22)
                        : ((hasImages || isReasoner) ? 70 : 55);

                    if (nonStream) {
                        std::string respBody;
                        lastNetOk = HttpUtils::httpsRequest(
                            L"POST", GroqModels::kHost, GroqModels::kChatPath, headers, body, readTimeoutSec,
                            respBody, lastStatus, lastNetErr
                        );
                        if (lastNetOk && lastStatus == 200) {
                            if (hasTopLevelErrorObject(respBody)) {
                                sseEmbeddedError = true;
                                lastErrorBody = respBody;
                            } else {
                                extractGroqDelta(respBody, repContent, repReasoning);
                            }
                        } else {
                            lastErrorBody = std::move(respBody);
                        }
                    } else {
                        lastNetOk = HttpUtils::httpsStreamRequest(
                            L"POST", GroqModels::kHost, GroqModels::kChatPath, headers, body, readTimeoutSec,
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
                        if (repContent.empty() && repReasoning.empty() && !sseEmbeddedError &&
                            !rawRespAccum.empty() && rawRespAccum.find('{') != std::string::npos &&
                            rawRespAccum.find("data:") == std::string::npos) {
                            if (hasTopLevelErrorObject(rawRespAccum)) {
                                sseEmbeddedError = true;
                                lastErrorBody = rawRespAccum;
                            } else {
                                extractGroqDelta(rawRespAccum, repContent, repReasoning);
                            }
                        }
                        std::string finalCandidate = composeGroqDisplayUtf8(repReasoning, repContent, showReasoning, true);
                        if (!finalCandidate.empty()) {
                            finalAnswerUtf8 = std::move(finalCandidate);
                            usedModel = targetModel;
                            succeeded = true;
                            break;
                        }
                        if (sseEmbeddedError) {
                            lastStatus = extractEmbeddedErrorStatus(lastErrorBody);
                        } else if (attempt + 1 < maxTries) {
                            useMinimalRetry = true;
                            useNonStreamFallback = true;
                            continue;
                        }
                    }

                    std::wstring shortM = GroqModels::shortModelName(targetModel);
                    if (!lastNetOk) lastFailReason = shortM + L" (timeout/net)";
                    else if (lastStatus == 200) lastFailReason = shortM + L" (empty reply)";
                    else lastFailReason = shortM + L" (HTTP " + std::to_wstring(lastStatus) + L")";

                    // Auth error: stop immediately with clear message
                    if (lastNetOk && (lastStatus == 401 || lastStatus == 403)) {
                        idx = candidates.size();
                        break;
                    }

                    // HTTP 413 (Request Too Large): silently self-heal by trimming to latest turn & retrying once!
                    if (lastNetOk && lastStatus == 413) {
                        if (!useCompactHistory && attempt + 1 < maxTries) {
                            useCompactHistory = true;
                            continue;
                        }
                        break;
                    }

                    // HTTP 400 / 422: if decommissioned, block for session; else 1 minimal-payload retry
                    if (lastNetOk && (lastStatus == 400 || lastStatus == 422)) {
                        if (isModelDecommissionedOrUnsupported(lastErrorBody)) {
                            markModelCooldownMs(targetModel, 86400000ULL);
                            lastFailReason = shortM + L" (unavailable)";
                            break;
                        }
                        if (!useMinimalRetry && attempt + 1 < maxTries) {
                            useMinimalRetry = true;
                            continue;
                        }
                        break;
                    }

                    // HTTP 429 / 498 / 500 / 502 / 503 / 504 / 404 / 410
                    if (lastNetOk && isGroqFailoverStatus(lastStatus)) {
                        markModelCooldown(targetModel, lastStatus, retryAfterSec);
                        if (hasBackups || lastStatus == 404 || lastStatus == 410) {
                            break; // Hop immediately to next healthy Groq model!
                        }
                        // Last model: respect short Retry-After (<= 6s) or do 1 brief backoff retry
                        if (attempt + 1 < maxTries) {
                            int waitMs = (retryAfterSec > 0 && retryAfterSec <= 6) ? (retryAfterSec * 1000) : 900;
                            publishJobUpdate(pillLabel, L"Retrying...",
                                L"Groq busy (HTTP " + std::to_wstring(lastStatus) + L") — retrying in " +
                                std::to_wstring(std::max(1, waitMs / 1000)) + L"s...");
                            if (!sleepInterruptible(waitMs, cancelFlag)) return;
                            continue;
                        }
                        break;
                    }

                    // Network / WinHTTP timeout
                    if (!lastNetOk) {
                        if (lastNetErr.find(L"12002") != std::wstring::npos) {
                            markModelCooldownMs(targetModel, 35000ULL);
                        }
                        if (hasBackups) break;
                        if (attempt + 1 < maxTries) {
                            if (!sleepInterruptible(600, cancelFlag)) return;
                            continue;
                        }
                    }
                    break;
                }
            }

            if (isCancelled()) return;

            if (!succeeded) {
                if (!lastNetOk) {
                    showError(L"Connection Error", lastNetErr);
                } else if (lastStatus == 401 || lastStatus == 403) {
                    showError(L"Invalid Groq Key", L"Groq rejected your API key (HTTP " + std::to_wstring(lastStatus) + L"). Update it in Settings -> Groq AI.");
                } else if (lastStatus != 200) {
                    std::string err = extractJsonStringField(lastErrorBody, "message");
                    if (err.empty()) err = extractJsonStringField(lastErrorBody, "detail");
                    std::wstring errW = err.empty()
                        ? (L"HTTP Error " + std::to_wstring(lastStatus))
                        : (L"HTTP " + std::to_wstring(lastStatus) + L": " + AppConfig::fromUtf8(err));
                    if (!lastTriedModelShort.empty()) errW = lastTriedModelShort + L" - " + errW;
                    showError(L"Groq API Error", errW);
                } else {
                    showError(L"Empty Reply", L"Groq returned an empty response.");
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

            std::wstring finalTag = GroqModels::formatModelPillLabel(usedModel, thinkingLevel);
            if (stillActive && ctx_ && ctx_->show_answer_card) {
                ctx_->show_answer_card(finalTag, formatTranscript(completed));
            }
        }).detach();
    }

public:
    std::wstring name() const override { return L"Groq AI"; }

    void init(AppContext& ctx) override {
        ctx_ = &ctx;
        loadSessions();
        if (ctx_ && ctx_->config) {
            GroqModels::Registry::instance().loadFromConfig(*ctx_->config);
            GroqModels::ensureActiveModelValid(*ctx_->config);
            prewarmGroq();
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
            GroqModels::Registry::instance().loadFromConfig(*ctx_->config);
            GroqModels::ensureActiveModelValid(*ctx_->config);
            prewarmGroq();
            triggerBackgroundModelDiscovery(false);
        }
    }

    void onPaletteHide() override {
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

    void retryActiveChatWithModel(int /*provider*/, const std::wstring& model) override {
        if (!ctx_ || !ctx_->config || model.empty()) return;
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            if (active_chat_id_ == 0 || active_jobs_.count(active_chat_id_) > 0 || turns_.empty()) return;
            while (!turns_.empty() && !turns_.back().is_user) turns_.pop_back();
            if (turns_.empty()) return;
        }
        ctx_->config->groq_model = model;
        ctx_->config->groq_thinking_level = GroqModels::clampThinkingLevel(model, ctx_->config->groq_thinking_level);
        ctx_->config->save();
        fetchGroqAnswer(L"", true);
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
            if (it->second.cancel_flag) it->second.cancel_flag->store(true, std::memory_order_relaxed);
            stoppedJob = std::move(it->second);
            active_jobs_.erase(it);
            found = true;
        }
        if (!found) return;

        std::wstring activeModel = (ctx_ && ctx_->config) ? ctx_->config->groq_model : L"";
        std::wstring activeThink = (ctx_ && ctx_->config) ? ctx_->config->groq_thinking_level : L"low";
        std::wstring cleanTitle = GroqModels::formatModelPillLabel(activeModel, activeThink);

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
                prewarmGroq();
                const_cast<QuickAnswerPlugin*>(this)->triggerBackgroundModelDiscovery(false);
            }
            return ChipInfo{ L"?", L"Groq", RGB(245, 80, 54) };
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
                    ? L"Ask Groq about attached image"
                    : (L"Ask Groq about " + std::to_wstring(imgs.size()) + L" attached images");
                r.subtitle = L"Press Enter to analyze with Qwen 3.8 Vision, or type a question";
            } else {
                r.title = quote.empty() ? (L"Ask Groq: \"" + question + L"\"") : (L"Reply: \"" + question + L"\"");
                r.subtitle = imgs.empty() ? L"" : (std::to_wstring(imgs.size()) + L" image(s) attached (auto-routes to Vision)");
            }
            r.category = L"Quick Answer";
            r.badge = L"?";
            r.score = 3000;
            r.keep_open = true;
            r.accent = RGB(245, 80, 54);
            std::wstring fullPayload = text;
            r.on_execute = [this, fullPayload]() { fetchGroqAnswer(fullPayload); };
            out.push_back(std::move(r));
            return;
        }

        // Empty search box -> show saved recent chats right inside the AI window
        std::vector<SavedSession> snap;
        {
            std::lock_guard<std::mutex> lock(history_mtx_);
            snap = saved_sessions_;
        }

        if (snap.empty()) {
            SearchResult r;
            r.id = L"qa:ask";
            r.title = L"Ask Groq anything, or Ctrl+V / Ctrl+O to attach up to 3 images";
            r.subtitle = L"Ctrl+M switch model | Ctrl+T thinking | Ctrl+R retry with another Groq model";
            r.category = L"Quick Answer";
            r.badge = L"?";
            r.score = 2000;
            r.keep_open = true;
            r.accent = RGB(245, 80, 54);
            out.push_back(std::move(r));
            return;
        }

        size_t limit = std::min<size_t>(snap.size(), kMaxSavedSessions);
        for (size_t i = 0; i < limit; ++i) {
            const auto& sess = snap[i];
            std::wstring firstPrompt = L"Untitled Chat";
            for (const auto& t : sess.turns) {
                if (t.is_user) { firstPrompt = makeSingleLineTitle(t); break; }
            }

            std::wstring liveStatus;
            {
                std::lock_guard<std::mutex> lock(session_mtx_);
                auto jit = active_jobs_.find(sess.id);
                if (jit != active_jobs_.end()) liveStatus = jit->second.status_tag;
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
            r.accent = RGB(245, 80, 54);
            uint64_t sid = sess.id;
            r.on_execute = [this, sid]() { openSavedSession(sid); };
            r.on_delete  = [this, sid]() { deleteSavedSession(sid); };
            out.push_back(std::move(r));
        }
    }
};
