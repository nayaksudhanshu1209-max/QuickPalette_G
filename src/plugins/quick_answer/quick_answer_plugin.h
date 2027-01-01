#pragma once
#include <windows.h>
#include <thread>
#include <mutex>
#include <condition_variable>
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
#include "../../core/win_ocr.h"

class QuickAnswerPlugin : public IPlugin {
    static constexpr wchar_t kRestorePromptMark = 0x18;
    static constexpr wchar_t kVarSep     = 0x19;
    static constexpr wchar_t kSkipOcrMark = 0x1A;
    static constexpr wchar_t kVarBarMark = 0x1B;
    static constexpr wchar_t kImgMark    = 0x1C;
    static constexpr wchar_t kQuoteMark  = 0x1D;
    static constexpr wchar_t kTurnMark   = 0x1E;
    static constexpr wchar_t kFieldMark  = 0x1F;
    static constexpr size_t  kMaxSavedSessionsCap = 100;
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
        int provider = AI_PROVIDER_NVIDIA;
        std::wstring model;
        std::wstring api_key;
    };

    struct RaceVariant {
        enum class State : uint8_t {
            Waiting = 0,
            Streaming,
            Done,
            Error,
            Stopped
        };
        int idx = 0;
        int provider = AI_PROVIDER_NVIDIA;
        std::wstring model;
        std::wstring tab_label;
        std::wstring pill_label;
        std::wstring short_name;
        COLORREF accent = RGB(99, 179, 237);

        State state = State::Waiting;
        bool in_background = false;
        bool has_content = false;
        bool has_activity = false;
        bool settled = false;
        bool logged_txt = false;

        std::wstring text;          // Live partial or final markdown reply
        std::wstring status_tag;    // e.g. "Thinking...", "Streaming...", "Reasoning..."
        std::wstring status_note;   // Shown in INFO banner while waiting/errored

        // Diagnostic info if this worker failed
        bool last_net_ok = false;
        DWORD last_status = 0;
        std::wstring last_net_err;
        std::string last_err_body;
        bool failed_before_send = false;
        std::wstring err_title;
        std::wstring err_msg;
    };

    struct RaceSession {
        uint64_t chat_id = 0;
        uint64_t req_id = 0;
        std::vector<ChatTurn> base_turns;
        std::wstring stored_text;
        std::vector<std::wstring> saved_images;
        std::wstring thinking_level;
        bool show_reasoning = false;
        AppConfig cfg_snapshot;
        bool has_images = false;
        std::shared_ptr<std::atomic<bool>> cancel_flag;

        std::mutex mtx;
        std::condition_variable cv;
        std::vector<std::shared_ptr<RaceVariant>> variants;
        int selected_idx = 0;
        bool user_selected = false;
        bool has_any_content = false;
        bool stop_launching = false;
        bool fallback_fired = false;
        bool prepping = true;
        std::wstring prep_label;
        std::wstring prep_status;
        int active_workers = 0;
        int last_tried_prov = AI_PROVIDER_NVIDIA;
        std::wstring last_tried_model_short;
        bool failed_auth_providers[AI_PROVIDER_COUNT]{ false };
        uint64_t touched_seq = 0;
    };

    AppContext* ctx_ = nullptr;
    std::mutex history_mtx_;
    mutable std::mutex session_mtx_;
    std::mutex model_mtx_;
    std::vector<ChatTurn> turns_;
    uint64_t active_chat_id_ = 0;
    uint64_t active_chat_req_id_ = 0;
    std::unordered_map<uint64_t, std::shared_ptr<RaceSession>> active_races_;
    std::atomic<uint64_t> req_seq_{ 0 };
    std::atomic<uint64_t> race_touch_seq_{ 0 };
    std::atomic<bool> bg_fetching_models_{ false };
    std::vector<SavedSession> saved_sessions_;

    // Lightweight worker-lifecycle tracking (prevents use-after-free during application shutdown)
    std::shared_ptr<std::atomic<bool>> alive_token_ = std::make_shared<std::atomic<bool>>(true);
    std::mutex worker_mtx_;
    std::condition_variable worker_cv_;
    int active_bg_workers_ = 0;

    struct WorkerSlot {
        QuickAnswerPlugin* owner = nullptr;
        std::shared_ptr<std::atomic<bool>> alive;
        bool active = false;
        WorkerSlot(QuickAnswerPlugin* o, std::shared_ptr<std::atomic<bool>> tok) : owner(o), alive(std::move(tok)) {
            if (owner && alive && alive->load(std::memory_order_acquire)) {
                std::lock_guard<std::mutex> lk(owner->worker_mtx_);
                if (alive->load(std::memory_order_acquire)) {
                    ++owner->active_bg_workers_;
                    active = true;
                }
            }
        }
        WorkerSlot(const WorkerSlot&) = delete;
        WorkerSlot& operator=(const WorkerSlot&) = delete;
        WorkerSlot(WorkerSlot&& other) noexcept : owner(other.owner), alive(std::move(other.alive)), active(other.active) {
            other.owner = nullptr;
            other.active = false;
        }
        ~WorkerSlot() {
            if (active && owner) {
                std::lock_guard<std::mutex> lk(owner->worker_mtx_);
                if (owner->active_bg_workers_ > 0) --owner->active_bg_workers_;
                if (owner->active_bg_workers_ == 0) owner->worker_cv_.notify_all();
            }
        }
        bool isAlive() const { return active && alive && alive->load(std::memory_order_acquire); }
    };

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

    static std::wstring formatTabLabel(int, const std::wstring& model) {
        std::wstring base = AiModels::shortModelName(model);
        if (base.size() > 20) base = base.substr(0, 19) + L"..";
        return base;
    }

    static wchar_t variantStateChar(RaceVariant::State st) {
        switch (st) {
        case RaceVariant::State::Streaming: return L'S';
        case RaceVariant::State::Done:      return L'D';
        case RaceVariant::State::Error:     return L'E';
        case RaceVariant::State::Stopped:   return L'X';
        default:                            return L'W';
        }
    }

    static void sanitizeTabField(std::wstring& s) {
        for (auto& c : s) {
            if (c == kVarBarMark || c == kVarSep || c == kFieldMark || c == kTurnMark) c = L' ';
        }
    }

    // Encodes multi-model switcher header before the first kTurnMark so markdown_renderer ignores it seamlessly.
    static void renderRaceLocked(const RaceSession& race, std::wstring& outTitle, std::wstring& outBody) {
        if (race.variants.empty()) {
            outTitle = race.prep_label + L" \u00B7 " + (race.prep_status.empty() ? L"Thinking..." : race.prep_status);
            outBody = formatTranscript(race.base_turns, race.prep_status.empty() ? L"Thinking..." : race.prep_status);
            return;
        }

        int selIdx = std::clamp(race.selected_idx, 0, static_cast<int>(race.variants.size()) - 1);
        const auto& sel = race.variants[static_cast<size_t>(selIdx)];

        bool anyNonError = false;
        for (const auto& v : race.variants) {
            if (v->state != RaceVariant::State::Error) { anyNonError = true; break; }
        }

        // Build visible tabs: hide dead hard-error tabs once at least one real model is waiting/streaming/done
        std::vector<std::shared_ptr<RaceVariant>> visTabs;
        visTabs.reserve(race.variants.size());
        for (const auto& v : race.variants) {
            if (v->state != RaceVariant::State::Error || v->idx == sel->idx || !anyNonError) {
                visTabs.push_back(v);
            }
        }

        std::wstring header;
        if (visTabs.size() >= 2) {
            header.push_back(kVarBarMark);
            for (size_t i = 0; i < visTabs.size(); ++i) {
                if (i > 0) header.push_back(kVarSep);
                const auto& v = visTabs[i];
                std::wstring lbl = v->tab_label;
                sanitizeTabField(lbl);
                header += std::to_wstring(v->idx);
                header.push_back(kFieldMark);
                header += lbl;
                header.push_back(kFieldMark);
                header.push_back(variantStateChar(v->state));
                header.push_back(kFieldMark);
                header.push_back(v->idx == sel->idx ? L'1' : L'0');
                header.push_back(kFieldMark);
                header += std::to_wstring(static_cast<unsigned long>(v->accent));
            }
            header.push_back(kVarBarMark);
        }

        if (sel->state == RaceVariant::State::Done) {
            outTitle = sel->pill_label;
        } else if (sel->state == RaceVariant::State::Stopped) {
            outTitle = sel->pill_label + L" \u00B7 Stopped";
        } else if (sel->state == RaceVariant::State::Error) {
            outTitle = sel->err_title.empty() ? (sel->pill_label + L" \u00B7 Error") : sel->err_title;
        } else {
            std::wstring tag = sel->status_tag.empty() ? L"Thinking..." : sel->status_tag;
            outTitle = sel->pill_label + L" \u00B7 " + tag;
        }

        if (!sel->text.empty()) {
            std::vector<ChatTurn> live = race.base_turns;
            std::wstring displayTxt = sel->text;
            if (sel->state == RaceVariant::State::Stopped &&
                displayTxt.find(L"*(Stopped)*") == std::wstring::npos) {
                displayTxt += L"\n\n*(Stopped)*";
            }
            live.push_back({ false, std::move(displayTxt), {} });
            outBody = header + formatTranscript(live);
        } else if (sel->state == RaceVariant::State::Error) {
            std::wstring msg = sel->err_msg.empty() ? L"Model failed to respond." : sel->err_msg;
            outBody = header + formatTranscript(race.base_turns, L"[Error] " + msg);
        } else if (sel->state == RaceVariant::State::Stopped) {
            outBody = header + formatTranscript(race.base_turns, L"Stopped.");
        } else {
            std::wstring note = sel->status_note.empty() ? L"Thinking..." : sel->status_note;
            outBody = header + formatTranscript(race.base_turns, note);
        }
    }

    static bool isRaceActivelyGeneratingLocked(const RaceSession& race) {
        if (race.cancel_flag && race.cancel_flag->load(std::memory_order_relaxed)) return false;
        if (race.prepping) return true;
        if (race.variants.empty()) return false;
        if (!race.has_any_content && race.active_workers > 0) return true;
        int selIdx = std::clamp(race.selected_idx, 0, static_cast<int>(race.variants.size()) - 1);
        const auto& sel = race.variants[static_cast<size_t>(selIdx)];
        if (sel->state == RaceVariant::State::Streaming) return true;
        if (sel->state == RaceVariant::State::Waiting && !sel->settled) return true;
        return false;
    }

    void pruneRacesLocked() {
        if (active_races_.size() <= 14) return;
        std::vector<std::pair<uint64_t, uint64_t>> candidates;
        for (const auto& [cid, r] : active_races_) {
            if (cid == active_chat_id_) continue;
            if (r->active_workers > 0) continue;
            candidates.push_back({ r->touched_seq, cid });
        }
        std::sort(candidates.begin(), candidates.end());
        size_t i = 0;
        while (active_races_.size() > 12 && i < candidates.size()) {
            active_races_.erase(candidates[i++].second);
        }
    }

    // ==================== PAYLOAD & JSON HELPERS ====================
    static void parseIncomingPayload(const std::wstring& raw,
                                     std::vector<std::wstring>& outImages,
                                     std::wstring& outQuote,
                                     std::wstring& outQuestion,
                                     bool* outSkipOcr = nullptr) {
        outImages.clear();
        outQuote.clear();
        outQuestion.clear();
        if (outSkipOcr) *outSkipOcr = false;
        size_t pos = 0;
        if (pos < raw.size() && raw[pos] == kSkipOcrMark) {
            if (outSkipOcr) *outSkipOcr = true;
            ++pos;
        }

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

    static std::wstring expandSlashPreset(const std::wstring& question, const AppConfig* cfg) {
        if (!cfg || question.size() < 2 || question[0] != L'/') return question;
        size_t sp = question.find_first_of(L" \t\r\n");
        std::wstring token = (sp == std::wstring::npos) ? question.substr(1) : question.substr(1, sp - 1);
        const SlashPresetDef* preset = cfg->findSlashPreset(token);
        if (!preset || preset->instruction.empty()) return question;
        std::wstring rest = (sp == std::wstring::npos) ? L"" : AppConfig::trim(question.substr(sp));
        if (rest.empty()) return preset->instruction;
        return L"[Instruction: " + preset->instruction + L"]\n\n" + rest;
    }

    static std::wstring formatPromptForModel(const std::wstring& rawText, const AppConfig* cfg = nullptr) {
        std::vector<std::wstring> dummyImgs;
        std::wstring quote, question;
        parseIncomingPayload(rawText, dummyImgs, quote, question);
        std::wstring expanded = expandSlashPreset(question, cfg);
        if (quote.empty()) return expanded;

        std::wstring out = L"Re:\n> ";
        for (wchar_t c : quote) {
            if (c == L'\r') continue;
            if (c == L'\n') out += L"\n> ";
            else out.push_back(c);
        }
        out += L"\n\n";
        out += expanded;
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

    static void extractOpenAiDelta(const std::string& json, std::string& outContent, std::string& outReasoning,
                                   std::string* outFinishReason = nullptr) {
        outContent.clear();
        outReasoning.clear();
        if (outFinishReason) outFinishReason->clear();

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

        if (outFinishReason) {
            *outFinishReason = extractTopLevelString(choiceObj, "finish_reason");
        }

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

    // Prevents U+FFFD corruption when a TCP chunk splits a multi-byte UTF-8 codepoint mid-character.
    static std::string trimIncompleteUtf8Tail(const std::string& s) {
        if (s.empty()) return s;
        size_t n = s.size();
        size_t cont = 0;
        while (cont < 3 && cont < n && (static_cast<unsigned char>(s[n - 1 - cont]) & 0xC0) == 0x80) {
            ++cont;
        }
        if (cont == n) return s; // Stray continuation bytes only — leave intact
        unsigned char lead = static_cast<unsigned char>(s[n - 1 - cont]);
        size_t expected = 1;
        if ((lead & 0x80) == 0x00) expected = 1;
        else if ((lead & 0xE0) == 0xC0) expected = 2;
        else if ((lead & 0xF0) == 0xE0) expected = 3;
        else if ((lead & 0xF8) == 0xF0) expected = 4;
        else return s;
        if (cont + 1 < expected) {
            return s.substr(0, n - 1 - cont);
        }
        return s;
    }

    static std::string stripThinkTags(const std::string& raw, bool isStreaming = false) {
        std::string out;
        out.reserve(raw.size());
        size_t pos = 0;
        while (pos < raw.size()) {
            size_t open = raw.find("<think>", pos);
            if (open == std::string::npos) {
                std::string tail = raw.substr(pos);
                // While streaming, hold back a trailing partial "<think>" prefix so raw tag fragments never flash.
                if (isStreaming && !tail.empty()) {
                    static constexpr const char kOpenTag[] = "<think>";
                    size_t maxCheck = std::min<size_t>(tail.size(), 6);
                    for (size_t k = maxCheck; k >= 1; --k) {
                        if (tail.compare(tail.size() - k, k, kOpenTag, k) == 0) {
                            tail.resize(tail.size() - k);
                            break;
                        }
                    }
                }
                out.append(tail);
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

    static void splitInlineThinkTags(const std::string& raw, std::string& outThink, std::string& outVisible) {
        outThink.clear();
        outVisible.clear();
        size_t pos = 0;
        while (pos < raw.size()) {
            size_t open = raw.find("<think>", pos);
            if (open == std::string::npos) {
                outVisible.append(raw, pos, std::string::npos);
                break;
            }
            outVisible.append(raw, pos, open - pos);
            size_t close = raw.find("</think>", open + 7);
            if (close == std::string::npos) {
                if (!outThink.empty()) outThink.push_back('\n');
                outThink.append(raw, open + 7, std::string::npos);
                break;
            }
            if (!outThink.empty()) outThink.push_back('\n');
            outThink.append(raw, open + 7, close - (open + 7));
            pos = close + 8;
            while (pos < raw.size() && (raw[pos] == '\n' || raw[pos] == '\r')) pos++;
        }
    }

    static std::string composeDisplayUtf8(const std::string& reasoning, const std::string& content,
                                          bool showReasoning, bool isFinal = false) {
        std::string safeReason = isFinal ? reasoning : trimIncompleteUtf8Tail(reasoning);
        std::string safeContent = isFinal ? content : trimIncompleteUtf8Tail(content);

        if (!showReasoning) {
            // Never display reasoning tokens as ordinary response text!
            return stripThinkTags(safeContent, !isFinal);
        }

        std::string inlineThink, visible;
        splitInlineThinkTags(safeContent, inlineThink, visible);
        std::string combinedThink = safeReason;
        if (!inlineThink.empty()) {
            if (!combinedThink.empty()) combinedThink += "\n";
            combinedThink += inlineThink;
        }
        if (combinedThink.empty()) return visible;

        std::string out = "> *Thinking:* ";
        for (char c : combinedThink) {
            if (c == '\r') continue;
            if (c == '\n') out += "\n> ";
            else out.push_back(c);
        }
        if (!visible.empty()) out += "\n\n" + visible;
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
        return status == 408 || status == 429 || status == 498 || status == 500 || status == 502 ||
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
                const auto& pi = AiModels::providerInfo(p);
                HttpUtils::prewarmProvider(pi.host, pi.models_path, ctx_->config->providerApiKey(p));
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

        auto slot = std::make_shared<WorkerSlot>(this, alive_token_);
        if (!slot->isAlive()) {
            bg_fetching_models_.store(false, std::memory_order_relaxed);
            return;
        }
        std::thread([this, keys, slot]() {
            bool anyUpdated = false;
            for (int p = 0; p < AI_PROVIDER_COUNT; ++p) {
                if (!slot->isAlive()) break;
                if (keys[p].empty()) continue;
                auto list = fetchProviderModelsSync(p, keys[p]);
                if (!slot->isAlive()) break;
                if (!list.empty()) {
                    AiModels::Registry::instance().setModels(p, list);
                    anyUpdated = true;
                }
            }
            if (anyUpdated && slot->isAlive() && ctx_ && ctx_->config) {
                AiModels::Registry::instance().syncToConfig(*ctx_->config);
                AiModels::ensureActiveSelectionValid(*ctx_->config);
                ctx_->config->save();
            }
            if (slot->isAlive()) {
                bg_fetching_models_.store(false, std::memory_order_relaxed);
            }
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

        // Ensure NVIDIA Vision fallback model is considered if user attached image without fetched list yet
        if (hasImages && ordered.empty()) {
            if (cfg.hasProviderKey(AI_PROVIDER_NVIDIA) && !cfg.isModelDisabled(AI_PROVIDER_NVIDIA, L"nvidia/nemotron-3.5-super-vl-120b-a12b"))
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

        // Rank NVIDIA backup models by speed tier + observed EMA TTFT for fast hedged failover
        if (healthy.size() > 2) {
            auto nimSpeedTier = [](const std::wstring& m) -> int {
                std::wstring lm = AiModels::lowerCopy(m);
                if (lm.find(L"bolt") != std::wstring::npos || lm.find(L"lightning") != std::wstring::npos) return 0;
                if (lm.find(L"super-vl") != std::wstring::npos) return 1;
                if (lm.find(L"deepseek-v4.1-flash") != std::wstring::npos) return 4; // Frequently queued on free NIM
                return 2;
            };
            std::stable_sort(healthy.begin() + 1, healthy.end(), [&](const ModelTarget& a, const ModelTarget& b) {
                int ta = nimSpeedTier(a.model);
                int tb = nimSpeedTier(b.model);
                if (ta != tb) return ta < tb;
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

    size_t configuredMaxHistoryChats() const {
        if (!ctx_ || !ctx_->config) return 20;
        return std::min(ctx_->config->effectiveMaxHistoryChats(), kMaxSavedSessionsCap);
    }

    void pruneSavedSessionsLocked(size_t maxKeep) {
        while (saved_sessions_.size() > maxKeep) {
            for (const auto& t : saved_sessions_.back().turns) {
                for (const auto& ip : t.images) {
                    std::error_code ec;
                    std::filesystem::remove(std::filesystem::path(ip), ec);
                }
            }
            saved_sessions_.pop_back();
        }
    }

    void saveSessionsLocked() {
        size_t maxKeep = configuredMaxHistoryChats();
        std::filesystem::path p = getSessionsFilePath();
        if (maxKeep == 0) {
            pruneSavedSessionsLocked(0);
            std::error_code ec;
            std::filesystem::remove(p, ec);
            std::filesystem::remove(getHistoryTxtPath(), ec);
            return;
        }
        pruneSavedSessionsLocked(maxKeep);
        if (p.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(p.parent_path(), ec);
        }
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        if (!f.is_open()) return;

        const char magic[4] = { 'Q', 'P', 'C', '2' };
        f.write(magic, 4);

        uint32_t count = static_cast<uint32_t>(std::min(saved_sessions_.size(), maxKeep));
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

        size_t maxKeep = configuredMaxHistoryChats();
        std::filesystem::path p = getSessionsFilePath();
        if (maxKeep == 0) {
            std::error_code ec;
            std::filesystem::remove(p, ec);
            return;
        }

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

        if (saved_sessions_.size() > maxKeep) {
            pruneSavedSessionsLocked(maxKeep);
            saveSessionsLocked();
        }
    }

    void upsertSavedSession(uint64_t chatId, const std::wstring& model, const std::vector<ChatTurn>& thread) {
        if (thread.empty()) return;
        size_t maxKeep = configuredMaxHistoryChats();
        if (maxKeep == 0) return;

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
        pruneSavedSessionsLocked(maxKeep);
        saveSessionsLocked();
    }

    void appendChatHistoryTxt(int provider, const std::wstring& model, const std::wstring& promptText,
                              size_t userImgCount, const std::string& answerUtf8) {
        if (configuredMaxHistoryChats() == 0) return;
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
        // Redact any accidentally pasted API keys or Authorization Bearer tokens before writing history
        std::wstring safeQ = ApiErrors::redactSecrets(question);
        std::wstring safeA = ApiErrors::redactSecrets(AppConfig::fromUtf8(answerUtf8));
        f << "Q: " << AppConfig::toUtf8(safeQ) << "\r\n";
        f << "A: " << AppConfig::toUtf8(safeA) << "\r\n\r\n";
    }

    void openSavedSession(uint64_t chatId) {
        if (!ctx_ || !ctx_->show_answer_card) return;

        {
            std::shared_ptr<RaceSession> race;
            {
                std::lock_guard<std::mutex> lock(session_mtx_);
                auto rit = active_races_.find(chatId);
                if (rit != active_races_.end()) {
                    race = rit->second;
                    active_chat_id_ = chatId;
                    active_chat_req_id_ = race->req_id;
                    race->touched_seq = ++race_touch_seq_;
                }
            }
            if (race) {
                std::wstring title, body;
                std::vector<ChatTurn> syncedTurns;
                {
                    std::lock_guard<std::mutex> rlk(race->mtx);
                    renderRaceLocked(*race, title, body);
                    syncedTurns = race->base_turns;
                    if (!race->variants.empty()) {
                        int si = std::clamp(race->selected_idx, 0, static_cast<int>(race->variants.size()) - 1);
                        if (!race->variants[si]->text.empty()) {
                            syncedTurns.push_back({ false, race->variants[si]->text, {} });
                        }
                    }
                }
                {
                    std::lock_guard<std::mutex> lock(session_mtx_);
                    if (active_chat_id_ == chatId) turns_ = syncedTurns;
                }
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

        int ap = ctx_->config ? AppConfig::clampProvider(ctx_->config->ai_provider) : AI_PROVIDER_NVIDIA;
        std::wstring activeModel = (ctx_->config && !ctx_->config->providerModel(ap).empty()) ? ctx_->config->providerModel(ap) : found.model;
        std::wstring activeThink = ctx_->config ? ctx_->config->ai_thinking_level : L"low";

        ctx_->show_answer_card(
            AiModels::formatModelPillLabel(ap, activeModel, activeThink),
            formatTranscript(found.turns)
        );
    }

    void deleteSavedSession(uint64_t chatId) {
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            auto rit = active_races_.find(chatId);
            if (rit != active_races_.end()) {
                if (rit->second->cancel_flag) rit->second->cancel_flag->store(true, std::memory_order_relaxed);
                active_races_.erase(rit);
            }
        }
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
                                                const std::unordered_map<std::wstring, std::string>* imgB64Cache = nullptr,
                                                const AppConfig* cfg = nullptr) {
        const std::wstring lowModel = AiModels::lowerCopy(model);
        const std::wstring effThink = AiModels::clampThinkingLevel(provider, model, requestedThinkingLevel);
        const bool visionOk = AiModels::isVisionModel(provider, model);

        std::string body;
        body.reserve(2048);
        body += "{\"model\":\"" + jsonEscape(AppConfig::toUtf8(model)) +
                "\",\"stream\":" + (useStream ? "true" : "false");

        // Official NVIDIA NIM reasoning_effort mapping verified against build.nvidia.com API reference (Dec 2026):
        //   - nvidia/nemotron-3.5-super-vl-120b-a12b: strictly "none", "low", or "high" (never "medium" / "xhigh").
        //   - nvidia/nemotron-3-ultra-550b-a55b:      strictly "none", "medium", or "high".
        //   - Never sends contradictory chat_template_kwargs alongside reasoning_effort.
        //   - Never sends reasoning fields to non-reasoning models (effThink == "off").
        if (!minimalPayload && effThink != L"off") {
            body += ",\"reasoning_effort\":\"" + AppConfig::toUtf8(effThink) + "\"";
        }

        body += ",\"messages\":[";
        const std::string sysPrompt =
            "Direct, accurate, concise Markdown answers. Math: $...$ inline, $$...$$ block (no \\(...\\)/\\[...\\]/\\bigl). ASCII punctuation, no filler.";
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

        // Merge consecutive same-role text turns so messages strictly alternate user <-> assistant
        // (required by NVIDIA Nemotron 3.5 NIM & stricter OpenAI-compatible servers).
        struct OutMsg {
            bool is_user = true;
            std::wstring text;
            std::vector<std::wstring> imgs;
        };
        std::vector<OutMsg> outMsgs;
        for (size_t i = startIdx; i < endIdx; ++i) {
            const auto& t = list[i];
            std::wstring contentW = t.is_user ? formatPromptForModel(t.text, cfg) : t.text;
            bool attachImgs = (t.is_user && visionOk && i == activeImgTurnIdx && !t.images.empty());
            if (!attachImgs && contentW.empty()) continue;
            if (!outMsgs.empty() && outMsgs.back().is_user == t.is_user) {
                if (!contentW.empty()) {
                    if (!outMsgs.back().text.empty()) outMsgs.back().text += L"\n\n";
                    outMsgs.back().text += contentW;
                }
                if (attachImgs) {
                    for (const auto& ip : t.images) outMsgs.back().imgs.push_back(ip);
                }
            } else {
                OutMsg m;
                m.is_user = t.is_user;
                m.text = contentW;
                if (attachImgs) m.imgs = t.images;
                outMsgs.push_back(std::move(m));
            }
        }

        for (const auto& m : outMsgs) {
            std::string role = m.is_user ? "user" : "assistant";
            if (m.is_user && !m.imgs.empty()) {
                std::wstring txt = m.text.empty() ? L"Describe this image clearly." : m.text;
                std::string parts = "[{\"type\":\"text\",\"text\":\"" + jsonEscape(AppConfig::toUtf8(txt)) + "\"}";
                size_t added = 0;
                size_t usedB64 = 0;
                for (const auto& imgPath : m.imgs) {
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
                if (m.text.empty()) continue;
                body += ",{\"role\":\"" + role + "\",\"content\":\"" + jsonEscape(AppConfig::toUtf8(m.text)) + "\"}";
            }
        }

        body += "]}";
        return body;
    }

    // ==================== MAIN HEDGED MULTI-MODEL STREAMING ENGINE ====================
    // Starts Model 0 immediately; if no answer arrives within Text/Image Wait, sends Model 0 to the
    // background (does NOT kill it!) and immediately dispatches the same prompt to the next model.
    // Whichever model replies first takes the stage; all other responding/background models remain
    // available in the top switcher bar without interrupting what is currently showing.
    void publishRaceToUiIfActive(const std::shared_ptr<RaceSession>& race) {
        if (!race || !alive_token_ || !alive_token_->load(std::memory_order_acquire) || !ctx_ || !ctx_->show_answer_card) return;
        std::wstring title, body;
        {
            std::lock_guard<std::mutex> rlk(race->mtx);
            renderRaceLocked(*race, title, body);
        }
        bool showNow = false;
        {
            std::lock_guard<std::mutex> slk(session_mtx_);
            if (active_chat_id_ == race->chat_id && active_chat_req_id_ == race->req_id) {
                showNow = true;
            }
        }
        if (showNow) {
            ctx_->show_answer_card(title, body);
        }
    }

    bool tryOpenFallbackBangForRace(const std::shared_ptr<RaceSession>& race) {
        const AppConfig& cfgSnapshot = race->cfg_snapshot;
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
        parseIncomingPayload(race->stored_text, dummyImgs, qQuote, qText);
        std::wstring searchPrompt = qText;
        if (!qQuote.empty()) {
            searchPrompt = qQuote + (searchPrompt.empty() ? L"" : (L" — " + searchPrompt));
        }
        searchPrompt = AppConfig::trim(searchPrompt);
        if (searchPrompt.empty()) searchPrompt = L"Analyze this image";
        if (searchPrompt.size() > 1800) searchPrompt.resize(1800);

        for (const auto& ip : race->saved_images) {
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

        bool removeEmptySession = false;
        size_t baseSz = race->base_turns.size();
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            auto rit = active_races_.find(race->chat_id);
            if (rit != active_races_.end() && rit->second == race) active_races_.erase(rit);
            if (active_chat_id_ == race->chat_id && active_chat_req_id_ == race->req_id) {
                if (!turns_.empty() && turns_.back().is_user && turns_.back().text == race->stored_text) {
                    turns_.pop_back();
                }
                removeEmptySession = turns_.empty();
            }
        }
        if (removeEmptySession && baseSz <= 1) {
            std::lock_guard<std::mutex> lock(history_mtx_);
            saved_sessions_.erase(
                std::remove_if(saved_sessions_.begin(), saved_sessions_.end(),
                    [cid = race->chat_id](const SavedSession& s) { return s.id == cid; }),
                saved_sessions_.end()
            );
            saveSessionsLocked();
        }

        ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (ctx_ && ctx_->hide_palette) ctx_->hide_palette();
        return true;
    }

    void finalizeAllFailedRace(const std::shared_ptr<RaceSession>& race) {
        if (!race) return;
        if (race->cancel_flag && race->cancel_flag->load(std::memory_order_relaxed)) return;

        std::shared_ptr<RaceVariant> lastErrVar;
        int lastProv = AI_PROVIDER_NVIDIA;
        std::wstring lastModelShort;
        {
            std::lock_guard<std::mutex> rlk(race->mtx);
            if (race->has_any_content || race->fallback_fired) return;
            race->fallback_fired = true;
            lastProv = race->last_tried_prov;
            lastModelShort = race->last_tried_model_short;
            for (int i = static_cast<int>(race->variants.size()) - 1; i >= 0; --i) {
                if (race->variants[i]->state == RaceVariant::State::Error) {
                    lastErrVar = race->variants[i];
                    break;
                }
            }
        }

        if (tryOpenFallbackBangForRace(race)) return;

        std::wstring errTitle = L"Connection Error";
        std::wstring errMsg = L"No AI model responded.";
        if (lastErrVar) {
            const auto& lpi = AiModels::providerInfo(lastErrVar->provider);
            ApiErrors::Info einfo = !lastErrVar->last_net_ok
                ? ApiErrors::formatNetworkFailure(lpi.display_name, AiModels::shortModelName(lastErrVar->model), lastErrVar->last_net_err)
                : ApiErrors::formatHttpFailure(lpi.display_name, AiModels::shortModelName(lastErrVar->model), lastErrVar->last_status, lastErrVar->last_err_body);
            errTitle = std::move(einfo.title);
            errMsg = std::move(einfo.message);
        }
        (void)lastProv;
        (void)lastModelShort;

        bool stillActive = false;
        std::vector<ChatTurn> cur;
        std::wstring restoreQuestion;
        {
            std::vector<std::wstring> dImgs;
            std::wstring dQuote, dQuest;
            parseIncomingPayload(race->stored_text, dImgs, dQuote, dQuest);
            if (!dQuest.empty() && dQuest != L"Describe this image.") restoreQuestion = dQuest;
            for (auto& ch : restoreQuestion) {
                if (ch == kRestorePromptMark || ch == kVarBarMark) ch = L' ';
            }
        }
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            auto rit = active_races_.find(race->chat_id);
            if (rit != active_races_.end() && rit->second == race) active_races_.erase(rit);
            if (active_chat_id_ == race->chat_id && active_chat_req_id_ == race->req_id) {
                stillActive = true;
                // Keep the failed user turn in turns_ so instant Retry (Ctrl+R / Retry button) works immediately!
                cur = turns_;
            }
        }
        if (!stillActive) {
            std::vector<ChatTurn> bgErr = race->base_turns;
            bgErr.push_back({ false, L"**[" + errTitle + L"]** " + errMsg, {} });
            upsertSavedSession(race->chat_id, L"", bgErr);
        } else if (ctx_ && ctx_->show_answer_card) {
            std::wstring payload;
            if (!restoreQuestion.empty()) {
                payload.push_back(kRestorePromptMark);
                payload += restoreQuestion;
                payload.push_back(kRestorePromptMark);
            }
            payload += formatTranscript(cur, L"[Error] " + errMsg + L"  (Edit below & press Enter, or press Ctrl+R to retry)");
            ctx_->show_answer_card(errTitle, payload);
        }
    }

    void spawnHedgedWorker(const std::shared_ptr<RaceSession>& race,
                           const std::shared_ptr<RaceVariant>& v,
                           const ModelTarget& target,
                           const std::vector<ChatTurn>& apiSnapshot,
                           const std::unordered_map<std::wstring, std::string>& imgB64Cache,
                           bool hasImages,
                           bool hasBackups) {
        auto cancelFlag = race->cancel_flag;
        // Preserve the user's chosen thinking level faithfully across all providers & models
        // (each model clamps only unsupported values via AiModels::clampThinkingLevel, never silently overwriting!).
        const std::wstring thinkingLevel = race->thinking_level;
        const bool showReasoning = race->show_reasoning;
        const bool hasFallbackBang = !AppConfig::trim(race->cfg_snapshot.ai_fallback_bang).empty();

        auto slot = std::make_shared<WorkerSlot>(this, alive_token_);
        if (!slot->isAlive()) {
            std::lock_guard<std::mutex> rlk(race->mtx);
            v->settled = true;
            if (race->active_workers > 0) race->active_workers--;
            race->cv.notify_all();
            return;
        }
        std::thread([this, slot, race, v, target, apiSnapshot, imgB64Cache, hasImages, hasBackups,
                     cancelFlag, thinkingLevel, showReasoning, hasFallbackBang]() {
            auto isCancelled = [&]() -> bool {
                return !slot->isAlive() || (cancelFlag && cancelFlag->load(std::memory_order_relaxed));
            };

            const auto& pi = AiModels::providerInfo(target.provider);
            const std::wstring effThink = AiModels::clampThinkingLevel(target.provider, target.model, thinkingLevel);
            const bool activeReasoning = (effThink != L"off" && effThink != L"none");
            // Distinguish per-chunk inactivity timeout vs total wall-clock timeout per provider & reasoning mode
            const int streamTimeoutSec = (activeReasoning || hasImages || target.provider == AI_PROVIDER_NVIDIA) ? 75 : 45;
            const int totalTimeoutSec  = (activeReasoning || hasImages || target.provider == AI_PROVIDER_NVIDIA) ? 240 : 120;
            const int maxTries = 2;

            bool useMinimalRetry = false;
            bool useCompactHistory = false;
            bool useNonStreamFallback = false;
            bool succeeded = false;
            std::string finalAnswerUtf8;
            bool lastNetOk = false;
            DWORD lastStatus = 0;
            std::string lastErrorBody;
            std::wstring lastNetErr;
            bool failedBeforeSend = false;

            for (int attempt = 0; attempt < maxTries && !succeeded && !isCancelled(); ++attempt) {
                const bool nonStream = useNonStreamFallback;
                const std::string body = buildProviderRequestJson(
                    apiSnapshot, target.provider, target.model, thinkingLevel, showReasoning,
                    useMinimalRetry, useCompactHistory, !nonStream, &imgB64Cache, &race->cfg_snapshot
                );

                std::string repContent;
                std::string repReasoning;
                lastErrorBody.clear();
                lastNetErr.clear();
                lastStatus = 0;
                int retryAfterSec = 0;
                bool sseEmbeddedError = false;
                failedBeforeSend = false;

                std::vector<std::string> headers = {
                    "Content-Type: application/json",
                    nonStream ? "Accept: application/json" : "Accept: text/event-stream",
                    "Cache-Control: no-cache",
                    "Authorization: Bearer " + AppConfig::toUtf8(target.api_key)
                };

                std::string sseBuf;
                std::string rawRespAccum;
                std::string finishReason;
                bool seenDone = false;
                bool inInlineThink = false;
                const ULONGLONG reqStartTick = GetTickCount64();
                bool ttftRecorded = false;
                ULONGLONG lastUiTick = 0;
                ULONGLONG lastThinkTick = 0;

                auto processSseLine = [&](const std::string& rawLine) {
                    if (isCancelled() || seenDone) return;
                    std::string line = rawLine;
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    if (line.empty() || line[0] == ':') return; // SSE keep-alive comment / blank separator
                    if (line.rfind("data:", 0) != 0) return;

                    size_t start = 5;
                    while (start < line.size() && line[start] == ' ') start++;
                    std::string payload = line.substr(start);
                    if (payload.empty()) return;
                    if (payload == "[DONE]") { seenDone = true; return; }
                    if (payload.front() != '{') return; // Ignore malformed/non-JSON frame safely

                    if (hasTopLevelErrorObject(payload) && repContent.empty()) {
                        sseEmbeddedError = true;
                        lastErrorBody = payload;
                        return;
                    }

                    bool changed = false;
                    bool reasonArrived = false;
                    std::string dc, dr, fr;
                    extractOpenAiDelta(payload, dc, dr, &fr);
                    if (!fr.empty()) finishReason = fr;
                    if (!dr.empty()) { repReasoning += dr; reasonArrived = true; if (showReasoning) changed = true; }
                    if (!dc.empty()) {
                        repContent += dc;
                        // Detect inline <think>...</think> blocks emitted inside content by some NIM/Qwen endpoints
                        if (!showReasoning) {
                            if (dc.find("<think>") != std::string::npos) inInlineThink = true;
                            if (dc.find("</think>") != std::string::npos) inInlineThink = false;
                            if (inInlineThink) reasonArrived = true;
                            else changed = true;
                        } else {
                            changed = true;
                        }
                    }

                    if ((changed || reasonArrived) && !ttftRecorded) {
                        ttftRecorded = true;
                        recordModelTtft(target.provider, target.model,
                            static_cast<double>(std::max<ULONGLONG>(1, GetTickCount64() - reqStartTick)));
                    }

                    if (changed) {
                        std::string disp = composeDisplayUtf8(repReasoning, repContent, showReasoning, false);
                        if (!disp.empty()) {
                            ULONGLONG now = GetTickCount64();
                            bool firstClaim = false;
                            bool shouldPublish = false;
                            {
                                std::lock_guard<std::mutex> rlk(race->mtx);
                                v->has_activity = true;
                                v->state = RaceVariant::State::Streaming;
                                v->status_tag = L"Streaming...";
                                v->status_note.clear();
                                v->text = AppConfig::fromUtf8(disp);

                                if (!v->has_content) {
                                    v->has_content = true;
                                    firstClaim = true;
                                    if (!race->has_any_content) {
                                        // First responder claims the stage — even if it was a previous backgrounded model!
                                        race->has_any_content = true;
                                        race->stop_launching = true;
                                        if (!race->user_selected) {
                                            race->selected_idx = v->idx;
                                        }
                                    }
                                    shouldPublish = true;
                                } else if (v->idx == race->selected_idx && (lastUiTick == 0 || (now - lastUiTick) >= 28ULL)) {
                                    shouldPublish = true;
                                }
                            }
                            if (firstClaim) race->cv.notify_all();
                            if (shouldPublish) {
                                lastUiTick = now;
                                publishRaceToUiIfActive(race);
                            }
                        }
                    } else if (reasonArrived && repContent.empty() && !showReasoning) {
                        ULONGLONG now = GetTickCount64();
                        bool firstAct = false;
                        bool shouldPublish = false;
                        {
                            std::lock_guard<std::mutex> rlk(race->mtx);
                            if (!v->has_activity) { v->has_activity = true; firstAct = true; }
                            if (!v->has_content && (lastThinkTick == 0 || (now - lastThinkTick) >= 280ULL)) {
                                v->status_tag = v->in_background ? L"Reasoning (bg)..." : L"Reasoning...";
                                v->status_note = L"Thinking (" + std::to_wstring(repReasoning.size()) + L" chars)...";
                                shouldPublish = (v->idx == race->selected_idx);
                            }
                        }
                        if (firstAct) race->cv.notify_all();
                        if (shouldPublish) {
                            lastThinkTick = now;
                            publishRaceToUiIfActive(race);
                        }
                    }
                };

                if (nonStream) {
                    std::string respBody;
                    lastNetOk = HttpUtils::httpsRequest(
                        L"POST", pi.host, pi.chat_path, headers, body, streamTimeoutSec,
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
                    // Pass firstByteTimeoutSec = 0 so HttpUtils runs cleanly without a cross-thread handle-close watchdog;
                    // the coordinator handles hedging at exact Text/Image Wait while this worker keeps running in background!
                    lastNetOk = HttpUtils::httpsStreamRequest(
                        L"POST", pi.host, pi.chat_path, headers, body, streamTimeoutSec,
                        [&](const char* data, size_t len) -> bool {
                            if (isCancelled()) return false;
                            if (rawRespAccum.size() < 262144) rawRespAccum.append(data, len);
                            sseBuf.append(data, len);
                            size_t nl = 0;
                            while ((nl = sseBuf.find('\n')) != std::string::npos) {
                                processSseLine(sseBuf.substr(0, nl));
                                sseBuf.erase(0, nl + 1);
                            }
                            return !isCancelled();
                        },
                        lastErrorBody, lastStatus, retryAfterSec, lastNetErr, cancelFlag.get(),
                        INTERNET_DEFAULT_HTTPS_PORT, true, 0, &failedBeforeSend, totalTimeoutSec
                    );
                }
                if (isCancelled()) break;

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
                        succeeded = true;
                        break;
                    }
                    if (sseEmbeddedError) {
                        lastStatus = extractEmbeddedErrorStatus(lastErrorBody);
                    } else if (!repReasoning.empty() && repContent.empty()) {
                        // Model spent its tokens on reasoning without emitting final answer text (e.g. length cutoff).
                        if (attempt + 1 < maxTries) {
                            useMinimalRetry = true;
                            useNonStreamFallback = true;
                            continue;
                        }
                        lastErrorBody = "{\"error\":{\"message\":\"Model ended after reasoning without final answer text (finish_reason=" +
                                        (finishReason.empty() ? "unknown" : finishReason) + "). Try a lower Thinking Level.\"}}";
                        lastStatus = 200;
                        break;
                    } else if (attempt + 1 < maxTries) {
                        useMinimalRetry = true;
                        useNonStreamFallback = true;
                        continue;
                    }
                }

                // Auth error (401)
                if (lastNetOk && lastStatus == 401) {
                    std::lock_guard<std::mutex> rlk(race->mtx);
                    race->failed_auth_providers[target.provider] = true;
                    break;
                }
                // HTTP 403: Per-model or project access restriction — NEVER mark entire provider key invalid!
                if (lastNetOk && lastStatus == 403) {
                    markModelCooldownMs(target.provider, target.model, 3600000ULL);
                    break;
                }
                // HTTP 413: compact history & retry once
                if (lastNetOk && lastStatus == 413) {
                    if (!useCompactHistory && attempt + 1 < maxTries) {
                        useCompactHistory = true;
                        continue;
                    }
                    break;
                }
                // HTTP 400 / 422
                if (lastNetOk && (lastStatus == 400 || lastStatus == 422)) {
                    if (isModelDecommissionedOrUnsupported(lastErrorBody)) {
                        markModelCooldownMs(target.provider, target.model, 86400000ULL);
                        break;
                    }
                    if (!useMinimalRetry && attempt + 1 < maxTries) {
                        useMinimalRetry = true;
                        continue;
                    }
                    break;
                }
                // HTTP 429 / 498 / 5xx / 404 / 410
                if (lastNetOk && isFailoverStatus(lastStatus)) {
                    markModelCooldown(target.provider, target.model, lastStatus, retryAfterSec);
                    if (hasBackups || hasFallbackBang || lastStatus == 404 || lastStatus == 410) {
                        break;
                    }
                    if (attempt + 1 < maxTries) {
                        int waitMs = (retryAfterSec > 0 && retryAfterSec <= 6) ? (retryAfterSec * 1000) : 900;
                        if (!sleepInterruptible(waitMs, cancelFlag)) break;
                        continue;
                    }
                    break;
                }
                // Network / timeout error
                if (!lastNetOk) {
                    if (!failedBeforeSend && lastNetErr.find(L"12002") != std::wstring::npos) {
                        markModelCooldownMs(target.provider, target.model, 15000ULL);
                    }
                    break;
                }
                break;
            }

            // Finalize this worker's outcome
            bool checkAllFailed = false;
            bool shouldLogTxt = false;
            std::wstring chosenModelForSave;
            std::vector<ChatTurn> saveTurns;
            bool shouldSaveSession = false;

            {
                std::lock_guard<std::mutex> rlk(race->mtx);
                v->settled = true;
                v->last_net_ok = lastNetOk;
                v->last_status = lastStatus;
                v->last_net_err = lastNetErr;
                v->last_err_body = lastErrorBody;
                v->failed_before_send = failedBeforeSend;

                if (race->active_workers > 0) race->active_workers--;

                if (isCancelled()) {
                    if (v->state != RaceVariant::State::Done) {
                        v->state = RaceVariant::State::Stopped;
                        v->status_tag = L"Stopped";
                    }
                } else if (succeeded && !finalAnswerUtf8.empty()) {
                    std::wstring ansW = AppConfig::fromUtf8(finalAnswerUtf8);
                    v->text = ansW;
                    v->state = RaceVariant::State::Done;
                    v->status_tag.clear();
                    v->status_note.clear();
                    v->has_activity = true;
                    if (!v->has_content) {
                        v->has_content = true;
                        if (!race->has_any_content) {
                            race->has_any_content = true;
                            race->stop_launching = true;
                            if (!race->user_selected) race->selected_idx = v->idx;
                        }
                    }
                    if (!v->logged_txt) {
                        v->logged_txt = true;
                        shouldLogTxt = true;
                    }
                    if (v->idx == race->selected_idx) {
                        chosenModelForSave = v->model;
                        saveTurns = race->base_turns;
                        saveTurns.push_back({ false, ansW, {} });
                        shouldSaveSession = true;
                    }
                } else if (v->has_content && !v->text.empty()) {
                    // Partial streamed text survived a mid-stream drop
                    v->state = RaceVariant::State::Done;
                    v->status_tag.clear();
                    if (v->idx == race->selected_idx) {
                        chosenModelForSave = v->model;
                        saveTurns = race->base_turns;
                        saveTurns.push_back({ false, v->text, {} });
                        shouldSaveSession = true;
                    }
                } else {
                    v->state = RaceVariant::State::Error;
                    v->status_tag = L"Failed";
                    ApiErrors::Info einfo = !lastNetOk
                        ? ApiErrors::formatNetworkFailure(pi.display_name, AiModels::shortModelName(target.model), lastNetErr)
                        : ApiErrors::formatHttpFailure(pi.display_name, AiModels::shortModelName(target.model), lastStatus, lastErrorBody);
                    v->err_title = std::move(einfo.title);
                    v->err_msg = std::move(einfo.message);
                }

                race->last_tried_prov = target.provider;
                race->last_tried_model_short = v->short_name;
                race->touched_seq = ++race_touch_seq_;

                if (!race->has_any_content && race->stop_launching && race->active_workers == 0 && !isCancelled()) {
                    checkAllFailed = true;
                }
            }

            race->cv.notify_all();

            if (shouldSaveSession) {
                std::lock_guard<std::mutex> slk(session_mtx_);
                if (active_chat_id_ == race->chat_id && active_chat_req_id_ == race->req_id) {
                    turns_ = saveTurns;
                }
            }

            // Paint final response to UI FIRST, then persist to disk so file I/O adds 0ms latency!
            if (checkAllFailed) {
                finalizeAllFailedRace(race);
            } else if (!isCancelled()) {
                publishRaceToUiIfActive(race);
            }

            if (shouldLogTxt) {
                appendChatHistoryTxt(target.provider, target.model, race->stored_text,
                                     race->saved_images.size(), finalAnswerUtf8);
            }
            if (shouldSaveSession) {
                upsertSavedSession(race->chat_id, chosenModelForSave, saveTurns);
            }
        }).detach();
    }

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
                L"No NVIDIA NIM API key saved yet. Open Settings (gear icon or Ctrl+,) -> NVIDIA AI -> add your nvapi-... key from build.nvidia.com and click Save & Apply.");
            ctx_->show_answer_card(L"Add API Key", msg);
            return;
        }

        std::vector<std::wstring> rawImages;
        std::wstring quote, question;
        bool skipOcr = false;
        parseIncomingPayload(rawPayload, rawImages, quote, question, &skipOcr);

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
        std::vector<ChatTurn> snapshot;
        auto cancelFlag = std::make_shared<std::atomic<bool>>(false);

        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            if (active_chat_id_ != 0) {
                auto rit = active_races_.find(active_chat_id_);
                if (rit != active_races_.end()) {
                    std::lock_guard<std::mutex> rlk(rit->second->mtx);
                    if (isRaceActivelyGeneratingLocked(*rit->second)) return;
                    // Cancel any slow trailing background workers from the previous completed turn
                    if (rit->second->cancel_flag) rit->second->cancel_flag->store(true, std::memory_order_relaxed);
                }
            }
            if (active_chat_id_ == 0) {
                active_chat_id_ = (static_cast<uint64_t>(std::time(nullptr)) << 16) ^ ((GetTickCount64() ^ myReqId) & 0xFFFF);
            }
            chatId = active_chat_id_;
            active_chat_req_id_ = myReqId;

            if (retryExistingLastTurn) {
                if (turns_.empty() || !turns_.back().is_user) return;
                storedText = turns_.back().text;
                rawImages = turns_.back().images;
                snapshot = turns_;
            } else {
                if (!turns_.empty() && turns_.back().is_user) {
                    // Replace previous unanswered/failed user turn cleanly when user edits & resends
                    if (rawImages.empty() && !turns_.back().images.empty()) {
                        rawImages = turns_.back().images;
                    }
                    turns_.back() = { true, storedText, rawImages };
                } else {
                    turns_.push_back({ true, storedText, rawImages });
                }
                snapshot = turns_;
            }
        }

        const bool willRunWinOcr    = (!skipOcr && !rawImages.empty() && cfgSnapshot.ai_ocr_mode == AI_OCR_WIN_TEXT && WinOcr::isAvailable());
        const bool willRunTexifyOcr = (!skipOcr && !rawImages.empty() && cfgSnapshot.ai_ocr_mode == AI_OCR_TEXIFY_MATH && TexifyOcr::isReady());
        const bool willRunAnyOcr    = (willRunWinOcr || willRunTexifyOcr);
        bool hasImages = !rawImages.empty() && !willRunAnyOcr;
        if (!hasImages && !willRunAnyOcr) {
            size_t lookStart = (snapshot.size() > 3) ? (snapshot.size() - 3) : 0;
            for (size_t i = lookStart; i < snapshot.size(); ++i) {
                if (snapshot[i].is_user && !snapshot[i].images.empty()) { hasImages = true; break; }
            }
        }

        std::vector<ModelTarget> initialTargets = buildCandidateTargets(cfgSnapshot, hasImages);
        int initialProv = initialTargets.empty() ? cfgSnapshot.ai_provider : initialTargets.front().provider;
        std::wstring initialModel = initialTargets.empty() ? cfgSnapshot.providerModel(initialProv) : initialTargets.front().model;
        std::wstring initialLabel = AiModels::formatModelPillLabel(initialProv, initialModel, thinkingLevel);
        std::wstring startStatus = willRunWinOcr
            ? L"Extracting text (Win OCR)..."
            : (willRunTexifyOcr
                ? L"Extracting text (Texify)..."
                : ((!retryExistingLastTurn && !rawImages.empty()) ? L"Preparing image..." : L"Thinking..."));

        auto race = std::make_shared<RaceSession>();
        race->chat_id = chatId;
        race->req_id = myReqId;
        race->base_turns = snapshot;
        race->stored_text = storedText;
        race->thinking_level = thinkingLevel;
        race->show_reasoning = showReasoning;
        race->cfg_snapshot = cfgSnapshot;
        race->has_images = hasImages;
        race->cancel_flag = cancelFlag;
        race->prepping = true;
        race->prep_label = initialLabel;
        race->prep_status = startStatus;
        race->touched_seq = ++race_touch_seq_;

        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            active_races_[chatId] = race;
            pruneRacesLocked();
        }

        ctx_->show_answer_card(
            initialLabel + L" \u00B7 " + startStatus,
            formatTranscript(snapshot, startStatus)
        );

        auto slot = std::make_shared<WorkerSlot>(this, alive_token_);
        if (!slot->isAlive()) return;
        std::thread([this, slot, race, rawImages, retryExistingLastTurn, initialModel, initialLabel,
                     cfgSnapshot, autoFailover, thinkingLevel,
                     willRunWinOcr, willRunTexifyOcr, hasImages, chatId, myReqId, cancelFlag]() mutable {

            auto isCancelled = [&]() -> bool {
                return !slot->isAlive() || (cancelFlag && cancelFlag->load(std::memory_order_relaxed));
            };

            // 1. Off-UI-thread compact image prep (1024px -> 768px -> 512px)
            std::vector<std::wstring> savedImages;
            std::vector<ChatTurn> snapshot = race->base_turns;
            std::wstring storedText = race->stored_text;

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
                    std::lock_guard<std::mutex> rlk(race->mtx);
                    race->base_turns = snapshot;
                    race->saved_images = savedImages;
                    race->prep_status = L"Thinking...";
                }
                {
                    std::lock_guard<std::mutex> slk(session_mtx_);
                    if (active_chat_id_ == chatId && active_chat_req_id_ == myReqId &&
                        !turns_.empty() && turns_.back().is_user && turns_.back().text == storedText) {
                        turns_.back().images = savedImages;
                    }
                }
                publishRaceToUiIfActive(race);
            }

            // 1b. On-demand local OCR (Instant Win OCR or HDD-Safe Texify Math OCR)
            std::vector<ChatTurn> apiSnapshot = snapshot;
            if (willRunWinOcr || willRunTexifyOcr) {
                const std::vector<std::wstring>& ocrImgs = !savedImages.empty() ? savedImages : rawImages;
                std::wstring ocrText, ocrErr;
                {
                    std::lock_guard<std::mutex> rlk(race->mtx);
                    race->prep_status = willRunWinOcr
                        ? L"Extracting text (Win OCR)..."
                        : L"Extracting text & equations with Texify...";
                }
                publishRaceToUiIfActive(race);
                bool ocrOk = false;
                if (willRunWinOcr) {
                    for (const auto& ip : ocrImgs) {
                        std::wstring part, pErr;
                        if (WinOcr::runOcrSync(ip, part, pErr, cancelFlag.get()) && !part.empty()) {
                            if (!ocrText.empty()) ocrText += L"\n\n";
                            ocrText += part;
                        }
                    }
                    ocrOk = !ocrText.empty();
                } else {
                    ocrOk = TexifyOcr::runOcrBatchSync(ocrImgs, ocrText, ocrErr, cancelFlag.get()) && !ocrText.empty();
                }
                if (ocrOk) {
                    hasImages = false;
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
                        if (uQuest.empty() || uQuest == L"Describe this image.") merged += ocrText;
                        else merged += uQuest + L"\n\n" + ocrText;

                        apiSnapshot.back().text = merged;
                        apiSnapshot.back().images.clear();
                        snapshot.back().text = merged;
                        snapshot.back().images.clear();
                        std::wstring oldStored = storedText;
                        storedText = merged;
                        savedImages.clear();
                        {
                            std::lock_guard<std::mutex> rlk(race->mtx);
                            race->base_turns = snapshot;
                            race->stored_text = merged;
                            race->saved_images.clear();
                            race->has_images = false;
                            race->prep_status = L"Thinking...";
                        }
                        {
                            std::lock_guard<std::mutex> slk(session_mtx_);
                            if (active_chat_id_ == chatId && active_chat_req_id_ == myReqId &&
                                !turns_.empty() && turns_.back().is_user && turns_.back().text == oldStored) {
                                turns_.back().text = merged;
                                turns_.back().images.clear();
                            }
                        }
                    }
                    for (auto& trn : apiSnapshot) trn.images.clear();
                    publishRaceToUiIfActive(race);
                } else {
                    if (isCancelled()) return;
                    hasImages = !savedImages.empty() || !rawImages.empty();
                    std::lock_guard<std::mutex> rlk(race->mtx);
                    race->has_images = hasImages;
                    race->prep_status = L"Thinking (Vision)...";
                }
            }

            {
                std::lock_guard<std::mutex> rlk(race->mtx);
                race->saved_images = savedImages;
                race->has_images = hasImages;
                race->prepping = false;
            }
            // Note: Do NOT block Model 0 launch on disk I/O — session saves after Model 0 is on the wire!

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
            if (candidates.size() > maxModelsToTry) candidates.resize(maxModelsToTry);

            if (candidates.empty()) {
                if (tryOpenFallbackBangForRace(race)) return;
                std::wstring title = hasImages ? L"Vision Model Disabled" : L"No Enabled Models";
                std::wstring msg = hasImages
                    ? L"Enable a Vision model (e.g. nvidia/nemotron-3.5-super-vl-120b-a12b) in Settings -> NVIDIA AI -> Models."
                    : L"Open Settings -> NVIDIA AI -> Models to enable at least one model.";
                {
                    std::lock_guard<std::mutex> lock(session_mtx_);
                    auto rit = active_races_.find(chatId);
                    if (rit != active_races_.end() && rit->second == race) active_races_.erase(rit);
                    if (active_chat_id_ == chatId && active_chat_req_id_ == myReqId &&
                        !turns_.empty() && turns_.back().is_user && turns_.back().text == storedText) {
                        turns_.pop_back();
                    }
                }
                if (ctx_ && ctx_->show_answer_card) {
                    ctx_->show_answer_card(title, formatTranscript(race->base_turns, L"[Error] " + msg));
                }
                return;
            }

            const int hedgeWaitSec = hasImages
                ? std::clamp(cfgSnapshot.ai_image_timeout_sec, 2, 20)
                : std::clamp(cfgSnapshot.ai_text_timeout_sec, 1, 15);

            std::vector<std::wstring> triedKeys;
            bool launchedAny = false;

            // 2. Hedged Coordinator Loop:
            //    Launch Model i -> wait up to hedgeWaitSec -> if no answer yet, send it to background
            //    (keep it running!) and immediately launch Model i+1 with the exact same command.
            for (size_t idx = 0; idx < candidates.size() && !isCancelled(); ++idx) {
                const ModelTarget target = candidates[idx];
                {
                    std::lock_guard<std::mutex> rlk(race->mtx);
                    if (race->has_any_content || race->stop_launching) break;
                    if (race->failed_auth_providers[target.provider]) continue;
                }

                const std::wstring mKey = cooldownKey(target.provider, target.model);
                if (std::find(triedKeys.begin(), triedKeys.end(), mKey) != triedKeys.end()) continue;
                triedKeys.push_back(mKey);

                const auto& pi = AiModels::providerInfo(target.provider);
                auto v = std::make_shared<RaceVariant>();
                v->provider = target.provider;
                v->model = target.model;
                v->tab_label = formatTabLabel(target.provider, target.model);
                v->pill_label = AiModels::formatModelPillLabel(target.provider, target.model, thinkingLevel);
                v->short_name = std::wstring(pi.short_tag) + L" " + AiModels::shortModelName(target.model);
                v->accent = pi.color;
                v->state = RaceVariant::State::Waiting;
                v->status_tag = (idx == 0) ? L"Thinking..." : L"Trying backup...";
                v->status_note = (idx == 0)
                    ? L"Thinking..."
                    : (L"Previous model(s) running in background \u00B7 trying " + std::wstring(pi.display_name) + L" " + v->pill_label + L"...");

                bool hasBackups = autoFailover && (idx + 1 < candidates.size());
                {
                    std::lock_guard<std::mutex> rlk(race->mtx);
                    if (race->has_any_content || race->stop_launching) break;
                    v->idx = static_cast<int>(race->variants.size());
                    // Mark earlier waiting variants as backgrounded when hedging a new model
                    for (auto& prev : race->variants) {
                        if (prev->state == RaceVariant::State::Waiting && !prev->settled) {
                            prev->in_background = true;
                            prev->status_tag = L"In bg...";
                            prev->status_note = L"Waiting in background for " + prev->short_name + L"...";
                        }
                    }
                    race->variants.push_back(v);
                    race->active_workers++;
                    race->last_tried_prov = target.provider;
                    race->last_tried_model_short = v->short_name;
                    if (!race->has_any_content && !race->user_selected) {
                        race->selected_idx = v->idx;
                    }
                }
                launchedAny = true;
                publishRaceToUiIfActive(race);

                spawnHedgedWorker(race, v, target, apiSnapshot, imgB64Cache, hasImages, hasBackups);

                // Persist initial user turn AFTER Model 0 is already on the wire (0ms TTFT penalty!)
                if (idx == 0) {
                    upsertSavedSession(chatId, initialModel, snapshot);
                }

                // If this is the last candidate, no more hedges to launch — exit launch loop and wait cleanly
                if (idx + 1 >= candidates.size()) break;

                // Wait hedgeWaitSec for first response; if a reasoning model is actively streaming thoughts,
                // allow up to max(hedgeWaitSec * 2, 10s) before sending it to background & hedging the next model.
                const auto baseDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(hedgeWaitSec);
                const auto activeReasonDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(std::max(hedgeWaitSec * 2, 10));
                {
                    std::unique_lock<std::mutex> rlk(race->mtx);
                    while (!isCancelled() && !v->settled && !v->has_content && !race->has_any_content && !race->stop_launching) {
                        auto dl = v->has_activity ? activeReasonDeadline : baseDeadline;
                        if (std::chrono::steady_clock::now() >= dl) break;
                        race->cv.wait_until(rlk, dl);
                    }
                    if (race->has_any_content || race->stop_launching) break;
                    if (!v->settled && !v->has_content) {
                        // Timeout expired without visible answer -> move this model to background (keep it alive!)
                        v->in_background = true;
                        v->status_tag = L"In bg...";
                        v->status_note = L"Moved to background after " + std::to_wstring(hedgeWaitSec) + L"s \u00B7 still waiting...";
                    }
                }
            }

            // 3. No more candidates to launch — mark stop_launching = true; if all workers already failed, finalize now!
            bool finalizeNow = false;
            {
                std::lock_guard<std::mutex> rlk(race->mtx);
                race->stop_launching = true;
                if (!launchedAny || (!race->has_any_content && race->active_workers == 0 && !isCancelled())) {
                    finalizeNow = true;
                }
            }
            if (finalizeNow) {
                finalizeAllFailedRace(race);
            }
        }).detach();
    }

    void switchActiveVariant(int targetIdx) {
        std::shared_ptr<RaceSession> race;
        {
            std::lock_guard<std::mutex> slk(session_mtx_);
            if (active_chat_id_ == 0) return;
            auto rit = active_races_.find(active_chat_id_);
            if (rit == active_races_.end()) return;
            race = rit->second;
        }
        if (!race) return;

        std::wstring title, body;
        std::vector<ChatTurn> saveTurns;
        std::wstring saveModel;
        bool shouldSave = false;
        bool changed = false;

        {
            std::lock_guard<std::mutex> rlk(race->mtx);
            if (targetIdx < 0 || targetIdx >= static_cast<int>(race->variants.size())) return;
            changed = true;
            race->selected_idx = targetIdx;
            race->user_selected = true;
            race->touched_seq = ++race_touch_seq_;
            renderRaceLocked(*race, title, body);

            const auto& sel = race->variants[static_cast<size_t>(targetIdx)];
            if (!sel->text.empty()) {
                saveTurns = race->base_turns;
                saveTurns.push_back({ false, sel->text, {} });
                saveModel = sel->model;
                shouldSave = (sel->state == RaceVariant::State::Done || sel->state == RaceVariant::State::Stopped);
            }
        }
        if (!changed) return;

        if (!saveTurns.empty()) {
            std::lock_guard<std::mutex> slk(session_mtx_);
            if (active_chat_id_ == race->chat_id && active_chat_req_id_ == race->req_id) {
                turns_ = saveTurns;
            }
        }
        if (shouldSave) {
            upsertSavedSession(race->chat_id, saveModel, saveTurns);
        }
        if (ctx_ && ctx_->show_answer_card) {
            ctx_->show_answer_card(title, body);
        }
    }

public:
    ~QuickAnswerPlugin() override { shutdown(); }

    void shutdown() override {
        if (alive_token_) alive_token_->store(false, std::memory_order_release);
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            for (auto& [cid, race] : active_races_) {
                if (race && race->cancel_flag) race->cancel_flag->store(true, std::memory_order_relaxed);
                if (race) race->cv.notify_all();
            }
            active_races_.clear();
        }
        std::unique_lock<std::mutex> wlk(worker_mtx_);
        worker_cv_.wait_for(wlk, std::chrono::milliseconds(2500), [this]() {
            return active_bg_workers_ == 0;
        });
    }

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
        pruneRacesLocked();
    }

    bool isGeneratingActiveChat() const override {
        std::shared_ptr<RaceSession> race;
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            if (active_chat_id_ == 0) return false;
            auto rit = active_races_.find(active_chat_id_);
            if (rit == active_races_.end()) return false;
            race = rit->second;
        }
        std::lock_guard<std::mutex> rlk(race->mtx);
        return isRaceActivelyGeneratingLocked(*race);
    }

    bool canRetryActiveChat() const override {
        if (isGeneratingActiveChat()) return false;
        std::lock_guard<std::mutex> lock(session_mtx_);
        if (active_chat_id_ == 0 || turns_.empty()) return false;
        for (const auto& t : turns_) {
            if (t.is_user) return true;
        }
        return false;
    }

    void retryActiveChatWithModel(int provider, const std::wstring& model) override {
        if (!ctx_ || !ctx_->config || model.empty()) return;
        if (isGeneratingActiveChat()) return;
        int p = AppConfig::clampProvider(provider);
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            if (active_chat_id_ == 0 || turns_.empty()) return;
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
        std::shared_ptr<RaceSession> race;
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            if (active_chat_id_ == 0) return;
            auto rit = active_races_.find(active_chat_id_);
            if (rit == active_races_.end()) return;
            race = rit->second;
        }
        if (!race) return;

        if (race->cancel_flag) race->cancel_flag->store(true, std::memory_order_relaxed);
        race->cv.notify_all();

        std::wstring title, body;
        std::vector<ChatTurn> finalTurns;
        std::wstring saveModel;
        bool hasSavedText = false;

        {
            std::lock_guard<std::mutex> rlk(race->mtx);
            race->stop_launching = true;
            race->prepping = false;
            for (auto& v : race->variants) {
                if (v->state == RaceVariant::State::Waiting || v->state == RaceVariant::State::Streaming) {
                    v->state = RaceVariant::State::Stopped;
                    v->status_tag = L"Stopped";
                }
            }
            renderRaceLocked(*race, title, body);
            finalTurns = race->base_turns;
            if (!race->variants.empty()) {
                int si = std::clamp(race->selected_idx, 0, static_cast<int>(race->variants.size()) - 1);
                const auto& sel = race->variants[static_cast<size_t>(si)];
                if (!sel->text.empty()) {
                    std::wstring t = sel->text;
                    if (t.find(L"*(Stopped)*") == std::wstring::npos) t += L"\n\n*(Stopped)*";
                    finalTurns.push_back({ false, std::move(t), {} });
                    saveModel = sel->model;
                    hasSavedText = true;
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            if (active_chat_id_ == race->chat_id && active_chat_req_id_ == race->req_id) {
                turns_ = finalTurns;
            }
        }
        if (hasSavedText) upsertSavedSession(race->chat_id, saveModel, finalTurns);
        if (ctx_ && ctx_->show_answer_card) ctx_->show_answer_card(title, body);
    }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        if (trigger == L"?") {
            int ap = AI_PROVIDER_NVIDIA;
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
        // Zero-ABI-change variant switcher channel from PaletteWindow top tabs / Ctrl+Tab
        if (text.size() > 8 && text[0] == kVarBarMark && text.compare(1, 7, L"SWITCH:") == 0) {
            int idx = _wtoi(text.c_str() + 8);
            switchActiveVariant(idx);
            return;
        }
        if (!active_chip.has_value() || active_chip->trigger != L"?") return;

        int ap = (ctx_ && ctx_->config) ? AppConfig::clampProvider(ctx_->config->ai_provider) : AI_PROVIDER_NVIDIA;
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

        size_t maxKeep = configuredMaxHistoryChats();
        if (maxKeep == 0 || snap.empty()) return;

        size_t limit = std::min<size_t>(snap.size(), maxKeep);
        for (size_t i = 0; i < limit; ++i) {
            const auto& sess = snap[i];
            std::wstring firstPrompt = L"Untitled Chat";
            for (const auto& t : sess.turns) {
                if (t.is_user) { firstPrompt = makeSingleLineTitle(t); break; }
            }

            std::wstring liveStatus;
            {
                std::lock_guard<std::mutex> lock(session_mtx_);
                auto rit = active_races_.find(sess.id);
                if (rit != active_races_.end()) {
                    std::lock_guard<std::mutex> rlk(rit->second->mtx);
                    if (isRaceActivelyGeneratingLocked(*rit->second)) {
                        liveStatus = rit->second->variants.empty()
                            ? rit->second->prep_status
                            : rit->second->variants[std::clamp(rit->second->selected_idx, 0, (int)rit->second->variants.size() - 1)]->status_tag;
                    }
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
            r.accent = pi.color;
            uint64_t sid = sess.id;
            r.on_execute = [this, sid]() { openSavedSession(sid); };
            r.on_delete  = [this, sid]() { deleteSavedSession(sid); };
            out.push_back(std::move(r));
        }
    }
};
