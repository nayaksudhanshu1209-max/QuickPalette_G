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
#include "../../core/texify_ocr.h"

class QuickAnswerPlugin : public IPlugin {
    static constexpr wchar_t kImgMark   = 0x1C;
    static constexpr wchar_t kQuoteMark = 0x1D;
    static constexpr wchar_t kTurnMark  = 0x1E;
    static constexpr wchar_t kFieldMark = 0x1F;
    static constexpr size_t  kMaxSavedSessions = 50;
    static constexpr size_t  kMaxPromptImages  = 3;

    struct ChatTurn {
        bool is_user = true;
        std::wstring text;
        std::vector<std::wstring> images;
    };

    struct SavedSession {
        uint64_t id = 0;
        int64_t updated_at = 0;
        std::wstring model;
        std::vector<ChatTurn> turns;
    };

    struct ModelTarget {
        int provider = AI_PROVIDER_GROQ;
        std::wstring model;
        std::wstring api_key;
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

    // Per-"provider|model" cooldown & EMA TTFT (ms) for fast cross-provider failover
    std::unordered_map<std::wstring, ULONGLONG> model_cooldown_until_;
    std::unordered_map<std::wstring, double> model_ttft_ema_ms_;

    static std::wstring cooldownKey(int provider, const std::wstring& model) {
        return AppConfig::providerKeyPrefix(provider) + L"|" + AiModels::lowerCopy(model);
    }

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
        if (low.find("rate_limit") != std::string::npos || low.find("resource_exhausted") != std::string::npos || low.find("\"code\":429") != std::string::npos) return 429;
        if (low.find("capacity") != std::string::npos || low.find("\"code\":498") != std::string::npos) return 498;
        if (low.find("too large") != std::string::npos || low.find("\"code\":413") != std::string::npos) return 413;
        if (low.find("invalid_request") != std::string::npos || low.find("invalid_argument") != std::string::npos || low.find("\"code\":400") != std::string::npos) return 400;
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

    static void extractOpenAiDelta(const std::string& json, std::string& outContent, std::string& outReasoning) {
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

    static std::string composeDisplayUtf8(const std::string& reasoning, const std::string& content,
                                          bool showReasoning, bool fallbackReasoningIfEmpty = false) {
        std::string cleanContent = showReasoning ? content : stripThinkTags(content);
        if (!showReasoning) {
            if (!cleanContent.empty() || !fallbackReasoningIfEmpty || reasoning.empty()) {
                return cleanContent;
            }
            return "> *Thinking:*\n\n" + reasoning;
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
                low.find("function '") != std::string::npos ||
                low.find("not found for account") != std::string::npos ||
                low.find("does not support chat completions") != std::string::npos);
    }

    static bool isFailoverStatus(DWORD status) {
        return status == 429 || status == 498 || status == 500 || status == 502 ||
               status == 503 || status == 504 || status == 404 || status == 410;
    }

    void markModelCooldownMs(int provider, const std::wstring& model, ULONGLONG durationMs) {
        if (durationMs == 0) return;
        std::lock_guard<std::mutex> lock(model_mtx_);
        model_cooldown_until_[cooldownKey(provider, model)] = GetTickCount64() + durationMs;
    }

    void markModelCooldown(int provider, const std::wstring& model, DWORD status, int retryAfterSec = 0) {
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
        markModelCooldownMs(provider, model, ms);
    }

    bool isModelCoolingDown(int provider, const std::wstring& model) {
        std::lock_guard<std::mutex> lock(model_mtx_);
        auto it = model_cooldown_until_.find(cooldownKey(provider, model));
        return it != model_cooldown_until_.end() && GetTickCount64() < it->second;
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
        return (it == model_ttft_ema_ms_.end()) ? 1200.0 : it->second;
    }

    static std::vector<std::wstring> fetchProviderModelsSync(int provider, const std::wstring& rawKey) {
        std::wstring key = HttpUtils::sanitizeApiKey(rawKey);
        if (key.empty()) return {};

        const auto& pi = AiModels::providerInfo(provider);
        std::string resp;
        DWORD status = 0;
        std::wstring err;
        std::vector<std::string> headers = { "Authorization: Bearer " + AppConfig::toUtf8(key) };
        if (!HttpUtils::httpsRequest(L"GET", pi.host, pi.models_path, headers, "", 20, resp, status, err) ||
            status != 200) {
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
            std::string id = AiModels::normalizeModelId(provider, extractTopLevelString(obj, "id"));
            if (id.empty()) continue;
            if (AiModels::isExcludedNonChatModel(provider, toLowerAscii(id))) continue;

            std::wstring wId = AppConfig::fromUtf8(id);
            bool dup = false;
            for (const auto& e : out) if (AiModels::lowerCopy(e) == AiModels::lowerCopy(wId)) { dup = true; break; }
            if (!dup) out.push_back(std::move(wId));
        }
        return out;
    }

    void prewarmConfigured() const {
        if (!ctx_ || !ctx_->config) return;
        for (int p = 0; p < AI_PROVIDER_COUNT; ++p) {
            if (ctx_->config->hasProviderKey(p)) {
                HttpUtils::prewarmUrl(AiModels::providerInfo(p).base_url);
            }
        }
    }

    void triggerBackgroundModelDiscovery(bool forceRefresh = false) {
        if (!ctx_ || !ctx_->config || !ctx_->config->hasAnyAiKey()) return;

        bool needAny = false;
        std::array<std::wstring, AI_PROVIDER_COUNT> keys;
        for (int p = 0; p < AI_PROVIDER_COUNT; ++p) {
            if (ctx_->config->hasProviderKey(p) && (forceRefresh || !AiModels::Registry::instance().isLoaded(p))) {
                keys[p] = ctx_->config->providerApiKey(p);
                needAny = true;
            }
        }
        if (!needAny) return;

        bool expected = false;
        if (!bg_fetching_models_.compare_exchange_strong(expected, true)) return;

        std::thread([this, keys]() {
            bool anyUpdated = false;
            for (int p = 0; p < AI_PROVIDER_COUNT; ++p) {
                if (keys[p].empty()) continue;
                auto list = fetchProviderModelsSync(p, keys[p]);
                if (!list.empty()) {
                    AiModels::Registry::instance().setModels(p, list);
                    anyUpdated = true;
                }
            }
            if (anyUpdated && ctx_ && ctx_->config) {
                AiModels::Registry::instance().syncToConfig(*ctx_->config);
                AiModels::ensureActiveSelectionValid(*ctx_->config);
                ctx_->config->save();
            }
            bg_fetching_models_.store(false, std::memory_order_relaxed);
        }).detach();
    }

    std::vector<ModelTarget> buildCandidateTargets(const AppConfig& cfg, bool hasImages) {
        std::vector<ModelTarget> ordered;
        auto pushUnique = [&](int p, const std::wstring& m) {
            if (!cfg.hasProviderKey(p) || m.empty() || cfg.isModelDisabled(p, m)) return;
            if (hasImages && !AiModels::isVisionModel(p, m)) return;
            std::wstring key = cooldownKey(p, m);
            for (const auto& ex : ordered) {
                if (cooldownKey(ex.provider, ex.model) == key) return;
            }
            ordered.push_back({ p, m, HttpUtils::sanitizeApiKey(cfg.providerApiKey(p)) });
        };

        int activeP = AppConfig::clampProvider(cfg.ai_provider);
        // 1. User's active provider + active model first
        pushUnique(activeP, cfg.providerModel(activeP));

        // 2. Remaining enabled models on the active provider
        if (cfg.ai_auto_failover || (hasImages && ordered.empty())) {
            for (const auto& m : AiModels::getEnabledModels(activeP, cfg)) {
                pushUnique(activeP, m);
            }
        }

        // 3. Enabled models across all other configured providers (seamless cross-provider failover & vision auto-routing!)
        if (cfg.ai_auto_failover || (hasImages && ordered.empty())) {
            for (int p = 0; p < AI_PROVIDER_COUNT; ++p) {
                if (p == activeP || !cfg.hasProviderKey(p)) continue;
                pushUnique(p, cfg.providerModel(p));
                for (const auto& m : AiModels::getEnabledModels(p, cfg)) {
                    pushUnique(p, m);
                }
            }
        }

        // Ensure vision fallback model is considered if user attached image on Groq without fetched list yet
        if (hasImages && ordered.empty()) {
            if (cfg.hasProviderKey(AI_PROVIDER_GROQ) && !cfg.isModelDisabled(AI_PROVIDER_GROQ, L"qwen/qwen3.8-27b"))
                ordered.push_back({ AI_PROVIDER_GROQ, L"qwen/qwen3.8-27b", HttpUtils::sanitizeApiKey(cfg.groq_api_key) });
            else if (cfg.hasProviderKey(AI_PROVIDER_GEMINI) && !cfg.isModelDisabled(AI_PROVIDER_GEMINI, L"gemini-helium"))
                ordered.push_back({ AI_PROVIDER_GEMINI, L"gemini-helium", HttpUtils::sanitizeApiKey(cfg.gemini_api_key) });
            else if (cfg.hasProviderKey(AI_PROVIDER_NVIDIA) && !cfg.isModelDisabled(AI_PROVIDER_NVIDIA, L"nvidia/nemotron-3.5-super-vl-120b-a12b"))
                ordered.push_back({ AI_PROVIDER_NVIDIA, L"nvidia/nemotron-3.5-super-vl-120b-a12b", HttpUtils::sanitizeApiKey(cfg.nvidia_api_key) });
        }

        std::vector<ModelTarget> healthy;
        std::vector<ModelTarget> cooling;
        for (size_t i = 0; i < ordered.size(); ++i) {
            const auto& t = ordered[i];
            if (i > 0 && isModelBlockedForSession(t.provider, t.model)) continue;
            if (isModelCoolingDown(t.provider, t.model)) cooling.push_back(t);
            else healthy.push_back(t);
        }

        if (healthy.size() > 2) {
            std::stable_sort(healthy.begin() + 1, healthy.end(), [&](const ModelTarget& a, const ModelTarget& b) {
                // Prefer active provider backups slightly ahead of cross-provider, then fastest observed TTFT
                bool aSame = (a.provider == activeP);
                bool bSame = (b.provider == activeP);
                if (aSame != bSame) return aSame;
                return getModelTtftMs(a.provider, a.model) < getModelTtftMs(b.provider, b.model);
            });
        }
        healthy.insert(healthy.end(), cooling.begin(), cooling.end());
        return healthy;
    }

    static std::string mimeFromPath(const std::wstring& path) {
        std::wstring low = AiModels::lowerCopy(path);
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

    void appendChatHistoryTxt(int provider, const std::wstring& model, const std::wstring& promptText,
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

        const auto& pi = AiModels::providerInfo(provider);
        f << "============================================================\r\n";
        f << "[" << timeBuf << "] " << AppConfig::toUtf8(pi.display_name) << " Model: " << AppConfig::toUtf8(model) << "\r\n";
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

        int ap = ctx_->config ? AppConfig::clampProvider(ctx_->config->ai_provider) : AI_PROVIDER_GROQ;
        std::wstring activeModel = (ctx_->config && !ctx_->config->providerModel(ap).empty()) ? ctx_->config->providerModel(ap) : found.model;
        std::wstring activeThink = ctx_->config ? ctx_->config->ai_thinking_level : L"low";

        ctx_->show_answer_card(
            AiModels::formatModelPillLabel(ap, activeModel, activeThink),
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

    // ==================== PER-PROVIDER CHAT COMPLETIONS JSON BUILDER (NO MAX TOKEN LIMIT!) ====================
    static std::string buildProviderRequestJson(const std::vector<ChatTurn>& list,
                                                int provider,
                                                const std::wstring& model,
                                                const std::wstring& requestedThinkingLevel,
                                                bool showReasoning,
                                                bool minimalPayload = false,
                                                bool compactHistory = false,
                                                bool useStream = true,
                                                const std::unordered_map<std::wstring, std::string>* imgB64Cache = nullptr) {
        const std::wstring lowModel = AiModels::lowerCopy(model);
        const std::wstring effThink = AiModels::clampThinkingLevel(provider, model, requestedThinkingLevel);
        const bool visionOk = AiModels::isVisionModel(provider, model);

        std::string body = "{\"model\":\"" + jsonEscape(AppConfig::toUtf8(model)) +
                           "\",\"stream\":" + (useStream ? "true" : "false");

        // Exact provider-specific reasoning fields (NO max_tokens / max_completion_tokens anywhere!)
        if (!minimalPayload && effThink != L"off") {
            if (provider == AI_PROVIDER_GROQ) {
                // Groq: include_reasoning and reasoning_format are mutually exclusive!
                if (lowModel.find(L"gpt-oss") != std::wstring::npos ||
                    lowModel.find(L"muse-spark") != std::wstring::npos) {
                    body += ",\"reasoning_effort\":\"" + AppConfig::toUtf8(effThink) + "\"";
                    // Always stream reasoning chunks as keep-alive heartbeats (UI hides them when showReasoning==false)
                    body += ",\"include_reasoning\":true";
                } else if (lowModel.find(L"qwen3") != std::wstring::npos) {
                    if (effThink == L"none") {
                        body += ",\"reasoning_effort\":\"none\"";
                    } else {
                        body += ",\"reasoning_effort\":\"" + AppConfig::toUtf8(effThink) + "\"";
                        body += ",\"reasoning_format\":\"parsed\"";
                    }
                } else {
                    body += ",\"reasoning_effort\":\"" + AppConfig::toUtf8(effThink) + "\"";
                }
            } else if (provider == AI_PROVIDER_GEMINI) {
                // Google Gemini OpenAI compat (Dec 2026): ONLY reasoning_effort (no include_reasoning / reasoning_format!)
                // AiModels::clampThinkingLevel already prevents sending "none"/"minimal" to Gemini 4 Hydrogen/Carbon/Neon!
                body += ",\"reasoning_effort\":\"" + AppConfig::toUtf8(effThink) + "\"";
            }
            // NVIDIA NIM: intentionally omits reasoning_effort & Groq flags for maximum compatibility across hosted NIMs
        }

        body += ",\"messages\":[";
        const std::string sysPrompt =
            "Direct, accurate, well-structured answers. Use clean Markdown (headings, bold, lists, tables, fenced code blocks). "
            "For math/chemistry always use $...$ for inline and $$...$$ for display blocks (never \\(...\\) or \\[...\\], and never \\bigl/\\bigr). "
            "Use standard ASCII hyphens and punctuation only; no filler.";
        body += "{\"role\":\"system\",\"content\":\"" + jsonEscape(sysPrompt) + "\"}";

        // Trim trailing assistant turns (prevents HTTP 400 assistant-prefill errors)
        size_t endIdx = list.size();
        while (endIdx > 0 && !list[endIdx - 1].is_user) endIdx--;

        size_t startIdx = endIdx;
        if (compactHistory && endIdx > 0) {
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

        const size_t maxImgs = AiModels::maxImagesForModel(provider, model);
        const size_t maxTotalB64Bytes = compactHistory ? (1400u * 1024u) : (3100u * 1024u);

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

    // ==================== MAIN MULTI-PROVIDER STREAMING ENGINE ====================
    void fetchAnswer(const std::wstring& rawPayload, bool retryExistingLastTurn = false) {
        if (!ctx_ || !ctx_->config || !ctx_->show_answer_card) return;

        if (!ctx_->config->hasAnyAiKey()) {
            std::wstring trig = AppConfig::trim(ctx_->config->ai_fallback_bang);
            if (!trig.empty()) {
                std::wstring urlTmpl;
                if (const BangDef* b = ctx_->config->findBangByTrigger(trig)) urlTmpl = b->url_template;
                else if (AiModels::lowerCopy(trig) == L"ai") urlTmpl = L"https://www.google.com/search?q={q}&udm=50";
                if (!urlTmpl.empty()) {
                    std::vector<std::wstring> imgs;
                    std::wstring qQuote, qText;
                    parseIncomingPayload(rawPayload, imgs, qQuote, qText);
                    const bool runOcr = !imgs.empty() && ctx_->config->ai_use_texify_ocr && TexifyOcr::isReady();
                    HWND mainHwnd = ctx_->main_hwnd;
                    if (ctx_->hide_palette) ctx_->hide_palette();

                    std::thread([imgs, qQuote, qText, urlTmpl, runOcr, mainHwnd]() {
                        std::wstring ocrText, ocrErr;
                        if (runOcr) {
                            TexifyOcr::runOcrBatchSync(imgs, ocrText, ocrErr, nullptr);
                        }
                        for (const auto& ip : imgs) {
                            if (ShellUtils::isRealFilePath(ip)) {
                                ShellUtils::copyImageFileToClipboard(mainHwnd, ip);
                                break;
                            }
                        }
                        std::wstring prompt = qQuote.empty() ? qText : (qQuote + (qText.empty() ? L"" : (L" — " + qText)));
                        prompt = AppConfig::trim(prompt);
                        if (!ocrText.empty()) {
                            prompt = prompt.empty() ? ocrText : (prompt + L" " + ocrText);
                        }
                        if (prompt.empty()) prompt = L"Analyze this image";
                        if (prompt.size() > 1800) prompt.resize(1800);
                        std::wstring url = urlTmpl;
                        std::wstring encoded = ShellUtils::urlEncode(prompt);
                        size_t pos = url.find(L"{q}");
                        if (pos != std::wstring::npos) url.replace(pos, 3, encoded);
                        else url += encoded;
                        if (url.find(L"://") == std::wstring::npos) url = L"https://" + url;
                        ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    }).detach();
                    return;
                }
            }
            std::wstring msg;
            appendTaggedBlock(msg, L"INFO",
                L"No AI API key saved yet. Open Settings (gear icon or Ctrl+,) -> AI Providers -> add a key for Groq, NVIDIA NIM, or Google Gemini and click Save & Apply.");
            ctx_->show_answer_card(L"Add API Key", msg);
            return;
        }

        std::vector<std::wstring> rawImages;
        std::wstring quote, question;
        parseIncomingPayload(rawPayload, rawImages, quote, question);

        const AppConfig cfgSnapshot = *ctx_->config;
        const std::wstring thinkingLevel = cfgSnapshot.ai_thinking_level.empty() ? L"low" : cfgSnapshot.ai_thinking_level;
        const bool showReasoning = cfgSnapshot.ai_show_thinking;
        const bool autoFailover = cfgSnapshot.ai_auto_failover;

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

        const bool willRunTexifyOcr = (!rawImages.empty() && cfgSnapshot.ai_use_texify_ocr && TexifyOcr::isReady());
        bool hasImages = !rawImages.empty() && !willRunTexifyOcr;
        if (!hasImages && !willRunTexifyOcr) {
            size_t lookStart = (snapshot.size() > 3) ? (snapshot.size() - 3) : 0;
            for (size_t i = lookStart; i < snapshot.size(); ++i) {
                if (snapshot[i].is_user && !snapshot[i].images.empty()) { hasImages = true; break; }
            }
        }

        std::vector<ModelTarget> initialTargets = buildCandidateTargets(cfgSnapshot, hasImages);
        int initialProv = initialTargets.empty() ? cfgSnapshot.ai_provider : initialTargets.front().provider;
        std::wstring initialModel = initialTargets.empty() ? cfgSnapshot.providerModel(initialProv) : initialTargets.front().model;
        std::wstring initialLabel = AiModels::formatModelPillLabel(initialProv, initialModel, thinkingLevel);
        std::wstring startStatus = willRunTexifyOcr
            ? L"Extracting text (Texify)..."
            : ((!retryExistingLastTurn && !rawImages.empty()) ? L"Preparing image..." : L"Thinking...");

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
                     cfgSnapshot, autoFailover, thinkingLevel, showReasoning,
                     willRunTexifyOcr, hasImages, chatId, myReqId, snapshot, cancelFlag]() mutable {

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

            std::vector<std::wstring> savedImages;
            std::wstring extractedOcrText;

            auto tryOpenFallbackBang = [&]() -> bool {
                std::wstring trig = AppConfig::trim(cfgSnapshot.ai_fallback_bang);
                if (trig.empty()) return false;

                std::wstring urlTmpl;
                if (const BangDef* b = cfgSnapshot.findBangByTrigger(trig)) {
                    urlTmpl = b->url_template;
                } else if (AiModels::lowerCopy(trig) == L"ai") {
                    urlTmpl = L"https://www.google.com/search?q={q}&udm=50";
                }
                if (urlTmpl.empty()) return false;

                std::vector<std::wstring> dummyImgs;
                std::wstring qQuote, qText;
                parseIncomingPayload(storedText, dummyImgs, qQuote, qText);
                std::wstring searchPrompt = qText;
                if (!qQuote.empty()) {
                    searchPrompt = qQuote + (searchPrompt.empty() ? L"" : (L" — " + searchPrompt));
                }
                searchPrompt = AppConfig::trim(searchPrompt);
                if (!extractedOcrText.empty()) {
                    if (searchPrompt.empty() || searchPrompt == L"Describe this image.") {
                        searchPrompt = extractedOcrText;
                    } else if (searchPrompt.find(extractedOcrText) == std::wstring::npos) {
                        searchPrompt += L" " + extractedOcrText;
                    }
                }
                if (searchPrompt.empty()) searchPrompt = L"Analyze this image";
                if (searchPrompt.size() > 1800) searchPrompt.resize(1800);

                // Option 1: If image(s) attached, copy the image to Windows clipboard so user can press Ctrl+V in Google AI Mode
                const std::vector<std::wstring>& imgsToUse = !savedImages.empty() ? savedImages : rawImages;
                for (const auto& ip : imgsToUse) {
                    if (ShellUtils::isRealFilePath(ip)) {
                        ShellUtils::copyImageFileToClipboard(ctx_ ? ctx_->main_hwnd : nullptr, ip);
                        break;
                    }
                }

                std::wstring url = urlTmpl;
                std::wstring encoded = ShellUtils::urlEncode(searchPrompt);
                size_t pos = url.find(L"{q}");
                if (pos != std::wstring::npos) url.replace(pos, 3, encoded);
                else url += encoded;
                if (url.find(L"://") == std::wstring::npos) url = L"https://" + url;

                // Clean up active job and unanswered user turn so chat history stays tidy
                bool removeEmptySession = false;
                {
                    std::lock_guard<std::mutex> lock(session_mtx_);
                    auto jit = active_jobs_.find(chatId);
                    if (jit != active_jobs_.end() && jit->second.req_id == myReqId) {
                        active_jobs_.erase(jit);
                    }
                    if (active_chat_id_ == chatId) {
                        if (!turns_.empty() && turns_.back().is_user && turns_.back().text == storedText) {
                            turns_.pop_back();
                        }
                        removeEmptySession = turns_.empty();
                    }
                }
                if (removeEmptySession && snapshot.size() <= 1) {
                    std::lock_guard<std::mutex> lock(history_mtx_);
                    saved_sessions_.erase(
                        std::remove_if(saved_sessions_.begin(), saved_sessions_.end(),
                            [chatId](const SavedSession& s) { return s.id == chatId; }),
                        saved_sessions_.end()
                    );
                    saveSessionsLocked();
                }

                ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                if (ctx_ && ctx_->hide_palette) {
                    ctx_->hide_palette();
                }
                return true;
            };

            // 1. Off-UI-thread compact image prep (1024px -> 768px -> 512px to stay well under Groq/Gemini/NIM limits)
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

            // 1b. On-demand Texify OCR (one-shot qp_texify_ocr.exe -> exits immediately, 0 MB idle RAM!)
            std::vector<ChatTurn> apiSnapshot = snapshot;
            if (willRunTexifyOcr) {
                const std::vector<std::wstring>& ocrImgs = !savedImages.empty() ? savedImages : rawImages;
                std::wstring ocrErr;
                publishJobUpdate(initialLabel, L"OCR (Texify)...", L"Extracting text & equations with Texify...");
                if (TexifyOcr::runOcrBatchSync(ocrImgs, extractedOcrText, ocrErr, cancelFlag.get()) &&
                    !extractedOcrText.empty()) {
                    hasImages = false;
                    // Replace image with extracted text in BOTH the API request AND the visible USER query turn!
                    if (!apiSnapshot.empty() && apiSnapshot.back().is_user) {
                        std::vector<std::wstring> dummyI;
                        std::wstring uQuote, uQuest;
                        parseIncomingPayload(apiSnapshot.back().text, dummyI, uQuote, uQuest);
                        std::wstring merged;
                        if (!uQuote.empty()) {
                            merged.push_back(kQuoteMark);
                            merged += uQuote;
                            merged.push_back(kQuoteMark);
                        }
                        if (uQuest.empty() || uQuest == L"Describe this image.") {
                            merged += extractedOcrText;
                        } else {
                            merged += uQuest + L"\n\n" + extractedOcrText;
                        }
                        apiSnapshot.back().text = merged;
                        apiSnapshot.back().images.clear();

                        if (!snapshot.empty() && snapshot.back().is_user) {
                            snapshot.back().text = merged;
                            snapshot.back().images.clear();
                        }
                        std::wstring oldStored = storedText;
                        storedText = merged;
                        savedImages.clear();

                        {
                            std::lock_guard<std::mutex> lock(session_mtx_);
                            auto jit = active_jobs_.find(chatId);
                            if (jit != active_jobs_.end() && jit->second.req_id == myReqId &&
                                !jit->second.base_turns.empty() && jit->second.base_turns.back().is_user) {
                                jit->second.base_turns.back().text = merged;
                                jit->second.base_turns.back().images.clear();
                            }
                            if (active_chat_id_ == chatId && !turns_.empty() && turns_.back().is_user &&
                                turns_.back().text == oldStored) {
                                turns_.back().text = merged;
                                turns_.back().images.clear();
                            }
                        }
                    }
                    // Strip older turn images too so text-only models are never blocked
                    for (auto& trn : apiSnapshot) trn.images.clear();
                    publishJobUpdate(initialLabel, L"Thinking...", L"Thinking...");
                } else {
                    if (isCancelled()) return;
                    // Texify returned empty or failed -> seamlessly fall back to Vision model with the image
                    hasImages = !savedImages.empty() || !rawImages.empty();
                    publishJobUpdate(initialLabel, L"Thinking...", L"Thinking (Vision)...");
                }
            }

            upsertSavedSession(chatId, initialModel, snapshot);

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

            std::vector<ModelTarget> candidates = buildCandidateTargets(cfgSnapshot, hasImages);
            const size_t maxModelsToTry = autoFailover
                ? static_cast<size_t>(std::clamp(cfgSnapshot.ai_max_failover_models, 2, 6))
                : 1u;
            if (candidates.size() > maxModelsToTry) {
                candidates.resize(maxModelsToTry);
            }
            if (candidates.empty()) {
                if (tryOpenFallbackBang()) return;
                if (hasImages) {
                    showError(L"Vision Model Disabled", L"Enable a Vision model (Groq qwen3.8-27b, Gemini, or NVIDIA Nemotron Super VL) in Settings -> AI Providers.");
                } else {
                    showError(L"No Enabled Models", L"Open Settings -> AI Providers -> Models to enable at least one model.");
                }
                return;
            }

            std::vector<std::wstring> triedKeys;
            std::string finalAnswerUtf8;
            int usedProvider = AI_PROVIDER_GROQ;
            std::wstring usedModel;
            bool succeeded = false;
            bool lastNetOk = false;
            DWORD lastStatus = 0;
            std::string lastErrorBody;
            std::wstring lastNetErr;
            std::wstring lastFailReason;
            int lastTriedProv = AI_PROVIDER_GROQ;
            std::wstring lastTriedModelShort;
            bool failedAuthProviders[AI_PROVIDER_COUNT]{ false, false, false };

            for (size_t idx = 0; idx < candidates.size() && !succeeded && !isCancelled(); ++idx) {
                const ModelTarget target = candidates[idx];
                if (failedAuthProviders[target.provider]) continue;
                const std::wstring mKey = cooldownKey(target.provider, target.model);
                if (std::find(triedKeys.begin(), triedKeys.end(), mKey) != triedKeys.end()) continue;
                triedKeys.push_back(mKey);

                const auto& pi = AiModels::providerInfo(target.provider);
                lastTriedProv = target.provider;
                lastTriedModelShort = std::wstring(pi.short_tag) + L" " + AiModels::shortModelName(target.model);

                const std::wstring pillLabel = AiModels::formatModelPillLabel(target.provider, target.model, thinkingLevel);
                const bool hasBackups = autoFailover && (idx + 1 < candidates.size());
                const int maxTries = 2;
                bool useMinimalRetry = false;
                bool useCompactHistory = false;
                bool useNonStreamFallback = false;

                for (int attempt = 0; attempt < maxTries && !succeeded && !isCancelled(); ++attempt) {
                    if (idx > 0 && attempt == 0) {
                        std::wstring routeMsg = lastFailReason.empty()
                            ? (L"Routing to " + std::wstring(pi.display_name) + L" " + pillLabel + L"...")
                            : (lastFailReason + L" -> Switching to " + std::wstring(pi.display_name) + L" " + pillLabel + L"...");
                        publishJobUpdate(pillLabel, L"Switching...", routeMsg);
                    }

                    const bool nonStream = useNonStreamFallback;
                    const std::string body = buildProviderRequestJson(
                        apiSnapshot, target.provider, target.model, thinkingLevel, showReasoning,
                        useMinimalRetry, useCompactHistory, !nonStream, &imgB64Cache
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
                        "Authorization: Bearer " + AppConfig::toUtf8(target.api_key)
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
                        extractOpenAiDelta(payload, dc, dr);
                        if (!dr.empty()) { repReasoning += dr; reasonArrived = true; if (showReasoning) changed = true; }
                        if (!dc.empty()) { repContent += dc; changed = true; }

                        if ((changed || reasonArrived) && !ttftRecorded) {
                            ttftRecorded = true;
                            recordModelTtft(target.provider, target.model,
                                static_cast<double>(std::max<ULONGLONG>(1, GetTickCount64() - reqStartTick)));
                        }

                        if (changed) {
                            std::string disp = composeDisplayUtf8(repReasoning, repContent, showReasoning, false);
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

                    const bool isReasoner = AiModels::isReasoningModel(target.provider, target.model);
                    const int firstByteTimeoutSec = hasImages
                        ? std::clamp(cfgSnapshot.ai_image_timeout_sec, 2, 20)
                        : std::clamp(cfgSnapshot.ai_text_timeout_sec, 1, 15);
                    const int streamTimeoutSec = (hasImages || isReasoner || target.provider == AI_PROVIDER_NVIDIA) ? 55 : 35;

                    if (nonStream) {
                        std::string respBody;
                        lastNetOk = HttpUtils::httpsRequest(
                            L"POST", pi.host, pi.chat_path, headers, body, firstByteTimeoutSec,
                            respBody, lastStatus, lastNetErr
                        );
                        if (lastNetOk && lastStatus == 200) {
                            if (hasTopLevelErrorObject(respBody)) {
                                sseEmbeddedError = true;
                                lastErrorBody = respBody;
                            } else {
                                extractOpenAiDelta(respBody, repContent, repReasoning);
                            }
                        } else {
                            lastErrorBody = std::move(respBody);
                        }
                    } else {
                        lastNetOk = HttpUtils::httpsStreamRequest(
                            L"POST", pi.host, pi.chat_path, headers, body, streamTimeoutSec,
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
                            INTERNET_DEFAULT_HTTPS_PORT, true, firstByteTimeoutSec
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
                                extractOpenAiDelta(rawRespAccum, repContent, repReasoning);
                            }
                        }
                        std::string finalCandidate = composeDisplayUtf8(repReasoning, repContent, showReasoning, true);
                        if (!finalCandidate.empty()) {
                            finalAnswerUtf8 = std::move(finalCandidate);
                            usedProvider = target.provider;
                            usedModel = target.model;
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

                    std::wstring shortM = std::wstring(pi.short_tag) + L" " + AiModels::shortModelName(target.model);
                    if (!lastNetOk) lastFailReason = shortM + L" (timeout/net)";
                    else if (lastStatus == 200) lastFailReason = shortM + L" (empty reply)";
                    else lastFailReason = shortM + L" (HTTP " + std::to_wstring(lastStatus) + L")";

                    // Auth error (401): mark provider failed; fail over to OTHER providers if available!
                    if (lastNetOk && lastStatus == 401) {
                        failedAuthProviders[target.provider] = true;
                        break;
                    }

                    // HTTP 403: on NVIDIA NIM specific models/vision can return 403; fail over to next model/provider!
                    if (lastNetOk && lastStatus == 403) {
                        if (target.provider == AI_PROVIDER_NVIDIA && hasBackups) {
                            markModelCooldownMs(target.provider, target.model, 3600000ULL);
                            break;
                        }
                        failedAuthProviders[target.provider] = true;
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

                    // HTTP 400 / 422: if unavailable/decommissioned, block for session; else 1 minimal-payload retry
                    if (lastNetOk && (lastStatus == 400 || lastStatus == 422)) {
                        if (isModelDecommissionedOrUnsupported(lastErrorBody)) {
                            markModelCooldownMs(target.provider, target.model, 86400000ULL);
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
                    if (lastNetOk && isFailoverStatus(lastStatus)) {
                        markModelCooldown(target.provider, target.model, lastStatus, retryAfterSec);
                        if (hasBackups || !AppConfig::trim(cfgSnapshot.ai_fallback_bang).empty() ||
                            lastStatus == 404 || lastStatus == 410) {
                            break;
                        }
                        if (attempt + 1 < maxTries) {
                            int waitMs = (retryAfterSec > 0 && retryAfterSec <= 6) ? (retryAfterSec * 1000) : 900;
                            publishJobUpdate(pillLabel, L"Retrying...",
                                std::wstring(pi.display_name) + L" busy (HTTP " + std::to_wstring(lastStatus) + L") — retrying in " +
                                std::to_wstring(std::max(1, waitMs / 1000)) + L"s...");
                            if (!sleepInterruptible(waitMs, cancelFlag)) return;
                            continue;
                        }
                        break;
                    }

                    // Network / WinHTTP first-response timeout -> switch immediately to next model (or AI Bang fallback)
                    if (!lastNetOk) {
                        if (lastNetErr.find(L"12002") != std::wstring::npos) {
                            markModelCooldownMs(target.provider, target.model, 15000ULL);
                        }
                        break;
                    }
                    break;
                }
            }

            if (isCancelled()) return;

            if (!succeeded) {
                if (tryOpenFallbackBang()) {
                    return;
                }
                const auto& lpi = AiModels::providerInfo(lastTriedProv);
                if (!lastNetOk) {
                    showError(L"Connection Error", lastNetErr);
                } else if (lastStatus == 401 || lastStatus == 403) {
                    std::wstring hint = (lastTriedProv == AI_PROVIDER_NVIDIA && lastStatus == 403)
                        ? L"NVIDIA NIM returned HTTP 403 (check Public API Endpoints permission at build.nvidia.com or try another provider)."
                        : (std::wstring(lpi.display_name) + L" rejected your API key (HTTP " + std::to_wstring(lastStatus) + L"). Update it in Settings -> AI Providers.");
                    showError(L"Auth Error", hint);
                } else if (lastStatus != 200) {
                    std::string err = extractJsonStringField(lastErrorBody, "message");
                    if (err.empty()) err = extractJsonStringField(lastErrorBody, "detail");
                    std::wstring errW = err.empty()
                        ? (L"HTTP Error " + std::to_wstring(lastStatus))
                        : (L"HTTP " + std::to_wstring(lastStatus) + L": " + AppConfig::fromUtf8(err));
                    if (!lastTriedModelShort.empty()) errW = lastTriedModelShort + L" - " + errW;
                    showError(std::wstring(lpi.display_name) + L" API Error", errW);
                } else {
                    showError(L"Empty Reply", std::wstring(lpi.display_name) + L" returned an empty response.");
                }
                return;
            }

            appendChatHistoryTxt(usedProvider, usedModel, storedText, savedImages.size(), finalAnswerUtf8);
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
    std::wstring name() const override { return L"AI Chat"; }

    void init(AppContext& ctx) override {
        ctx_ = &ctx;
        loadSessions();
        if (ctx_ && ctx_->config) {
            AiModels::Registry::instance().loadFromConfig(*ctx_->config);
            AiModels::ensureActiveSelectionValid(*ctx_->config);
            prewarmConfigured();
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
            AiModels::ensureActiveSelectionValid(*ctx_->config);
            prewarmConfigured();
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

    void retryActiveChatWithModel(int provider, const std::wstring& model) override {
        if (!ctx_ || !ctx_->config || model.empty()) return;
        int p = AppConfig::clampProvider(provider);
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            if (active_chat_id_ == 0 || active_jobs_.count(active_chat_id_) > 0 || turns_.empty()) return;
            while (!turns_.empty() && !turns_.back().is_user) turns_.pop_back();
            if (turns_.empty()) return;
        }
        ctx_->config->ai_provider = p;
        ctx_->config->setProviderModel(p, model);
        ctx_->config->ai_thinking_level = AiModels::clampThinkingLevel(p, model, ctx_->config->ai_thinking_level);
        ctx_->config->save();
        fetchAnswer(L"", true);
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

        int ap = (ctx_ && ctx_->config) ? AppConfig::clampProvider(ctx_->config->ai_provider) : AI_PROVIDER_GROQ;
        std::wstring activeModel = (ctx_ && ctx_->config) ? ctx_->config->providerModel(ap) : L"";
        std::wstring activeThink = (ctx_ && ctx_->config) ? ctx_->config->ai_thinking_level : L"low";
        std::wstring cleanTitle = AiModels::formatModelPillLabel(ap, activeModel, activeThink);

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
            int ap = AI_PROVIDER_GROQ;
            if (ctx_ && ctx_->config) {
                ap = AppConfig::clampProvider(ctx_->config->ai_provider);
                prewarmConfigured();
                const_cast<QuickAnswerPlugin*>(this)->triggerBackgroundModelDiscovery(false);
            }
            const auto& pi = AiModels::providerInfo(ap);
            return ChipInfo{ L"?", pi.chip_label, pi.color };
        }
        return std::nullopt;
    }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (!active_chip.has_value() || active_chip->trigger != L"?") return;

        int ap = (ctx_ && ctx_->config) ? AppConfig::clampProvider(ctx_->config->ai_provider) : AI_PROVIDER_GROQ;
        const auto& pi = AiModels::providerInfo(ap);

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
                bool useOcr = (ctx_ && ctx_->config && ctx_->config->ai_use_texify_ocr && TexifyOcr::isReady());
                r.subtitle = useOcr ? L"Press Enter to extract text (Texify OCR) & ask AI" : L"Press Enter to analyze with Vision";
            } else {
                bool useOcr = (ctx_ && ctx_->config && ctx_->config->ai_use_texify_ocr && TexifyOcr::isReady());
                r.title = quote.empty() ? (L"Ask " + std::wstring(pi.display_name) + L": \"" + question + L"\"") : (L"Reply: \"" + question + L"\"");
                r.subtitle = imgs.empty() ? L"" : (std::to_wstring(imgs.size()) + (useOcr ? L" image(s) attached (Texify OCR -> text)" : L" image(s) attached (auto-routes to Vision)"));
            }
            r.category = L"Quick Answer";
            r.badge = L"?";
            r.score = 3000;
            r.keep_open = true;
            r.accent = pi.color;
            std::wstring fullPayload = text;
            r.on_execute = [this, fullPayload]() { fetchAnswer(fullPayload); };
            out.push_back(std::move(r));
            return;
        }

        std::vector<SavedSession> snap;
        {
            std::lock_guard<std::mutex> lock(history_mtx_);
            snap = saved_sessions_;
        }

        if (snap.empty()) {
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
            r.accent = pi.color;
            uint64_t sid = sess.id;
            r.on_execute = [this, sid]() { openSavedSession(sid); };
            r.on_delete  = [this, sid]() { deleteSavedSession(sid); };
            out.push_back(std::move(r));
        }
    }
};
