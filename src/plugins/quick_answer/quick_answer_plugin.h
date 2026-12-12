#pragma once
#include <windows.h>
#include <thread>
#include <mutex>
#include <atomic>
#include <memory>
#include <fstream>
#include <filesystem>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <cstdio>
#include <ctime>
#include <cstdint>
#include <algorithm>
#include "../../core/plugin_api.h"
#include "../../core/config.h"
#include "../../core/http_utils.h"
#include "../../core/shell_utils.h"

class QuickAnswerPlugin : public IPlugin {
    static constexpr wchar_t kImgMark          = 0x1C;
    static constexpr wchar_t kQuoteMark        = 0x1D;
    static constexpr wchar_t kTurnMark         = 0x1E;
    static constexpr wchar_t kFieldMark        = 0x1F;
    static constexpr size_t  kMaxSavedSessions = 50;
    static constexpr size_t  kMaxPromptImages  = 5;
    static constexpr int     kMaxFallbackHops  = 3;

    struct ChatTurn {
        bool is_user = true;
        std::wstring text;
        std::vector<std::wstring> images; // Uploaded image paths under ai_images/
    };

    struct SavedSession {
        uint64_t id = 0;
        int64_t updated_at = 0;
        std::wstring model;
        std::vector<ChatTurn> turns;
    };

    struct ModelUsageRecord {
        int32_t day_key = 0;                 // YYYYMMDD in Pacific Time
        int32_t day_count = 0;               // Requests used today
        std::vector<int64_t> recent_ts;      // UTC timestamps within last 60s
        int64_t cooldown_until = 0;          // UTC epoch until model cools down
        std::wstring cooldown_reason;        // e.g. "Busy", "RPM", "Daily", "Paid"
    };

    struct SharedState {
        std::mutex history_mtx;
        std::mutex session_mtx;
        std::mutex usage_mtx;
        std::vector<ChatTurn> turns;
        uint64_t active_chat_id = 0;
        std::wstring session_model;          // Sticky model override for current chat
        std::vector<SavedSession> saved_sessions;
        std::map<std::wstring, ModelUsageRecord> usage;
        std::atomic<bool> alive{ true };
    };

    AppContext* ctx_ = nullptr;
    std::shared_ptr<SharedState> state_ = std::make_shared<SharedState>();

    static std::filesystem::path getSessionsFilePath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"ai_sessions.dat";
    }

    static std::filesystem::path getHistoryTxtPath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"ai_history.txt";
    }

    static std::filesystem::path getAiImagesDir() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"ai_images";
    }

    static std::filesystem::path getUsageFilePath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"ai_usage.dat";
    }

    static std::wstring sanitizeModelSegment(const std::wstring& rawModel, const std::wstring& fallback) {
        std::wstring clean;
        clean.reserve(rawModel.size());
        for (wchar_t c : rawModel) {
            if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                (c >= L'0' && c <= L'9') || c == L'-' || c == L'.' || c == L'_') {
                clean.push_back(c);
            }
        }
        return clean.empty() ? fallback : clean;
    }

    static std::string currentDateIso() {
        std::time_t now = std::time(nullptr);
        std::tm localTm{};
        localtime_s(&localTm, &now);
        char buf[16]{};
        std::strftime(buf, sizeof(buf), "%Y-%m-%d", &localTm);
        return buf;
    }

    // Google AI Studio free-tier daily quotas reset at midnight Pacific Time (UTC-8 / UTC-7 DST)
    static int64_t pacificOffsetSeconds(int64_t utcSec) {
        std::time_t t = static_cast<std::time_t>(utcSec);
        std::tm g{};
        gmtime_s(&g, &t);
        int mon = g.tm_mon + 1;
        if (mon > 3 && mon < 11) return -7 * 3600;
        if (mon < 3 || mon > 11) return -8 * 3600;
        // Approximate 2nd Sunday of March / 1st Sunday of November
        int prevSunday = g.tm_mday - g.tm_wday;
        if (mon == 3) return (prevSunday >= 8) ? (-7 * 3600) : (-8 * 3600);
        return (prevSunday < 1) ? (-7 * 3600) : (-8 * 3600);
    }

    static int32_t pacificDayKey(int64_t utcSec) {
        std::time_t pt = static_cast<std::time_t>(utcSec + pacificOffsetSeconds(utcSec));
        std::tm tmPt{};
        gmtime_s(&tmPt, &pt);
        return (tmPt.tm_year + 1900) * 10000 + (tmPt.tm_mon + 1) * 100 + tmPt.tm_mday;
    }

    static int64_t nextPacificMidnightUtc(int64_t utcSec) {
        int64_t off = pacificOffsetSeconds(utcSec);
        int64_t ptSec = utcSec + off;
        int64_t secIntoDay = ptSec % 86400;
        if (secIntoDay < 0) secIntoDay += 86400;
        return utcSec + (86400 - secIntoDay) + 5;
    }

    static void parseIncomingPayload(const std::wstring& raw,
                                     std::vector<std::wstring>& outImages,
                                     std::wstring& outQuote,
                                     std::wstring& outQuestion) {
        outImages.clear();
        outQuote.clear();
        outQuestion.clear();
        size_t pos = 0;

        // 1. Optional leading image list: \x1Cpath1\x1Fpath2\x1C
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

        // 2. Optional quoted excerpt: \x1Dquote\x1D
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

        std::wstring out = L"Quote:\n> ";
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
            else if (c >= 0x20) out.push_back(static_cast<char>(c));
        }
        return out;
    }

    static void appendUtf8Codepoint(std::string& out, unsigned int cp) {
        if (cp < 0x80) {
            out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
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
                    if (sscanf_s(json.substr(pos, 4).c_str(), "%x", &cp) == 1) {
                        pos += 4;
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 <= json.size() &&
                            json[pos] == '\\' && json[pos + 1] == 'u') {
                            unsigned int low = 0;
                            if (sscanf_s(json.substr(pos + 2, 4).c_str(), "%x", &low) == 1 &&
                                low >= 0xDC00 && low <= 0xDFFF) {
                                pos += 6;
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                            }
                        }
                        appendUtf8Codepoint(out, cp);
                    } else {
                        pos += 4;
                    }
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

    static int extractRetryDelaySeconds(const std::string& json, int fallbackSec) {
        std::string raw = extractJsonStringField(json, "retryDelay");
        if (raw.empty()) return fallbackSec;
        int sec = 0;
        for (char c : raw) {
            if (c >= '0' && c <= '9') sec = sec * 10 + (c - '0');
            else break;
        }
        return (sec > 0) ? std::clamp(sec, 5, 300) : fallbackSec;
    }

    static std::string extractGeminiReplyText(const std::string& json) {
        std::string out;
        size_t candPos = json.find("\"candidates\"");
        size_t partsPos = json.find("\"parts\"", candPos == std::string::npos ? 0 : candPos);
        if (partsPos == std::string::npos) {
            return extractJsonStringField(json, "text", candPos == std::string::npos ? 0 : candPos);
        }
        size_t arrStart = json.find('[', partsPos);
        if (arrStart == std::string::npos) {
            return extractJsonStringField(json, "text", partsPos);
        }

        size_t pos = arrStart + 1;
        while (pos < json.size()) {
            while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\n' ||
                   json[pos] == '\r' || json[pos] == '\t' || json[pos] == ','))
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
            if (isThought) continue;

            std::string txt = extractJsonStringField(partObj, "text", 0);
            if (!txt.empty()) out += txt;
        }

        if (out.empty()) {
            out = extractJsonStringField(json, "text", candPos == std::string::npos ? 0 : candPos);
        }
        return out;
    }

    static std::vector<std::pair<std::string, std::string>> extractGroundingSources(const std::string& json) {
        std::vector<std::pair<std::string, std::string>> sources;
        size_t gmPos = json.find("\"groundingChunks\"");
        if (gmPos == std::string::npos) return sources;
        size_t arrStart = json.find('[', gmPos);
        if (arrStart == std::string::npos) return sources;

        std::set<std::string> seenUrls;
        size_t pos = arrStart + 1;
        while (pos < json.size() && sources.size() < 5) {
            while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\n' ||
                   json[pos] == '\r' || json[pos] == '\t' || json[pos] == ','))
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

            std::string chunk = json.substr(objStart, pos - objStart);
            size_t webPos = chunk.find("\"web\"");
            if (webPos == std::string::npos) continue;

            std::string uri = extractJsonStringField(chunk, "uri", webPos);
            std::string title = extractJsonStringField(chunk, "title", webPos);
            if (uri.empty()) continue;
            if (uri.rfind("http://", 0) != 0 && uri.rfind("https://", 0) != 0) continue;
            if (!seenUrls.insert(uri).second) continue;

            if (title.empty()) title = "Source";
            for (char& c : title) {
                if (c == '[' || c == ']' || c == '(' || c == ')' || c == '\r' || c == '\n') c = ' ';
            }
            if (title.size() > 36) title = title.substr(0, 34) + "..";
            sources.push_back({ std::move(title), std::move(uri) });
        }
        return sources;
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

    static std::wstring shortModelTag(const std::wstring& model) {
        if (model.rfind(L"gemini-", 0) == 0 && model.size() > 7) {
            return model.substr(7);
        }
        return model;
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
        int64_t now = static_cast<int64_t>(std::time(nullptr));
        int64_t diff = std::max<int64_t>(0, now - ts);
        if (diff < 60) return L"Just now";
        if (diff < 3600) return std::to_wstring(diff / 60) + L"m ago";
        if (diff < 86400) return std::to_wstring(diff / 3600) + L"h ago";
        if (diff < 172800) return L"Yesterday";

        std::time_t t = static_cast<std::time_t>(ts);
        std::tm localTm{};
        localtime_s(&localTm, &t);
        wchar_t buf[32]{};
        wcsftime(buf, 32, L"%b %d", &localTm);
        return buf;
    }
    // ==================== BINARY I/O & USAGE TRACKER (ai_usage.dat) ====================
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

    static void pruneUsageRecordLocked(ModelUsageRecord& rec, int64_t nowUtc) {
        int32_t todayPt = pacificDayKey(nowUtc);
        if (rec.day_key != todayPt) {
            rec.day_key = todayPt;
            rec.day_count = 0;
            if (rec.cooldown_reason == L"Daily") {
                rec.cooldown_until = 0;
                rec.cooldown_reason.clear();
            }
        }
        rec.recent_ts.erase(
            std::remove_if(rec.recent_ts.begin(), rec.recent_ts.end(),
                [nowUtc](int64_t ts) { return (nowUtc - ts) >= 60; }),
            rec.recent_ts.end()
        );
        if (rec.cooldown_until > 0 && nowUtc >= rec.cooldown_until && rec.cooldown_reason != L"Paid") {
            rec.cooldown_until = 0;
            rec.cooldown_reason.clear();
        }
    }

    static void saveUsageLocked(const std::shared_ptr<SharedState>& st) {
        auto target = getUsageFilePath();
        auto tmp = target;
        tmp += L".tmp";

        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f.is_open()) return;

        const char magic[4] = { 'Q', 'P', 'U', '1' };
        f.write(magic, 4);

        uint32_t count = static_cast<uint32_t>(std::min<size_t>(st->usage.size(), 128));
        writePod(f, count);
        uint32_t written = 0;
        for (const auto& [mId, rec] : st->usage) {
            if (written++ >= count) break;
            writeString(f, mId);
            writePod(f, rec.day_key);
            writePod(f, rec.day_count);
            writePod(f, rec.cooldown_until);
            writeString(f, rec.cooldown_reason);
        }

        f.flush();
        bool ok = f.good();
        f.close();
        if (ok) {
            if (!MoveFileExW(tmp.c_str(), target.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                DeleteFileW(tmp.c_str());
            }
        } else {
            DeleteFileW(tmp.c_str());
        }
    }

    void loadUsage() {
        std::lock_guard<std::mutex> lock(state_->usage_mtx);
        state_->usage.clear();

        std::ifstream f(getUsageFilePath(), std::ios::binary);
        if (!f.is_open()) return;

        char magic[4]{};
        if (!f.read(magic, 4) || magic[0] != 'Q' || magic[1] != 'P' || magic[2] != 'U' || magic[3] != '1')
            return;

        uint32_t count = 0;
        if (!readPod(f, count) || count > 200) return;

        int64_t nowUtc = static_cast<int64_t>(std::time(nullptr));
        for (uint32_t i = 0; i < count; ++i) {
            std::wstring mId;
            ModelUsageRecord rec;
            if (!readString(f, mId) || !readPod(f, rec.day_key) || !readPod(f, rec.day_count) ||
                !readPod(f, rec.cooldown_until) || !readString(f, rec.cooldown_reason)) {
                break;
            }
            pruneUsageRecordLocked(rec, nowUtc);
            if (!mId.empty()) state_->usage[AppConfig::normalizeModelId(mId)] = std::move(rec);
        }
    }

    static void recordModelSuccess(const std::shared_ptr<SharedState>& st, const std::wstring& modelId) {
        std::wstring m = AppConfig::normalizeModelId(modelId);
        int64_t nowUtc = static_cast<int64_t>(std::time(nullptr));
        std::lock_guard<std::mutex> lock(st->usage_mtx);
        auto& rec = st->usage[m];
        pruneUsageRecordLocked(rec, nowUtc);
        rec.day_count++;
        rec.recent_ts.push_back(nowUtc);
        if (rec.cooldown_reason != L"Paid") {
            rec.cooldown_until = 0;
            rec.cooldown_reason.clear();
        }
        saveUsageLocked(st);
    }

    static void setModelCooldown(const std::shared_ptr<SharedState>& st, const std::wstring& modelId,
                                 int64_t untilUtc, const std::wstring& reason) {
        std::wstring m = AppConfig::normalizeModelId(modelId);
        int64_t nowUtc = static_cast<int64_t>(std::time(nullptr));
        std::lock_guard<std::mutex> lock(st->usage_mtx);
        auto& rec = st->usage[m];
        pruneUsageRecordLocked(rec, nowUtc);
        rec.cooldown_until = untilUtc;
        rec.cooldown_reason = reason;
        saveUsageLocked(st);
    }

    std::wstring formatUsageMetaLocked(const std::wstring& modelId, int64_t nowUtc, bool& outOnCooldown) const {
        outOnCooldown = false;
        std::wstring m = AppConfig::normalizeModelId(modelId);
        ModelQuotaSpec spec = ctx_ && ctx_->config ? ctx_->config->getModelQuotaSpec(m) : ModelQuotaSpec{};

        int rpmUsed = 0;
        int dayUsed = 0;
        int64_t cdUntil = 0;
        std::wstring cdReason;

        auto it = state_->usage.find(m);
        if (it != state_->usage.end()) {
            ModelUsageRecord copy = it->second;
            pruneUsageRecordLocked(copy, nowUtc);
            rpmUsed = static_cast<int>(copy.recent_ts.size());
            dayUsed = copy.day_count;
            cdUntil = copy.cooldown_until;
            cdReason = copy.cooldown_reason;
        }

        if (cdReason == L"Paid") {
            outOnCooldown = true;
            return L"Paid / limit 0";
        }
        if (cdUntil > nowUtc) {
            outOnCooldown = true;
            int64_t rem = cdUntil - nowUtc;
            if (cdReason == L"Daily") return L"Daily cap";
            return (cdReason.empty() ? L"Busy " : (cdReason + L" ")) + std::to_wstring(rem) + L"s";
        }

        if (!spec.is_free) {
            return (dayUsed > 0) ? (L"Paid \u00B7 " + std::to_wstring(dayUsed) + L" today") : L"Paid";
        }

        std::wstring rpmStr = (spec.rpm > 0)
            ? (std::to_wstring(rpmUsed) + L"/" + std::to_wstring(spec.rpm) + L"m")
            : (std::to_wstring(rpmUsed) + L"/m");
        std::wstring dayStr = (spec.rpd > 0)
            ? (std::to_wstring(dayUsed) + L"/" + std::to_wstring(spec.rpd) + L"d")
            : (std::to_wstring(dayUsed) + L"/d");
        return rpmStr + L" \u00B7 " + dayStr;
    }

    // ==================== PERSISTENT SESSION STORAGE (ai_sessions.dat) ====================
    static void saveSessionsLocked(const std::shared_ptr<SharedState>& st) {
        auto target = getSessionsFilePath();
        auto tmp = target;
        tmp += L".tmp";

        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f.is_open()) return;

        const char magic[4] = { 'Q', 'P', 'C', '2' };
        f.write(magic, 4);

        uint32_t count = static_cast<uint32_t>(std::min(st->saved_sessions.size(), kMaxSavedSessions));
        writePod(f, count);
        for (uint32_t i = 0; i < count; ++i) {
            const auto& s = st->saved_sessions[i];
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

        f.flush();
        bool ok = f.good();
        f.close();
        if (ok) {
            if (!MoveFileExW(tmp.c_str(), target.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                DeleteFileW(tmp.c_str());
            }
        } else {
            DeleteFileW(tmp.c_str());
        }
    }

    void loadSessions() {
        std::lock_guard<std::mutex> lock(state_->history_mtx);
        state_->saved_sessions.clear();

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
            if (!s.turns.empty()) state_->saved_sessions.push_back(std::move(s));
        }

        std::sort(state_->saved_sessions.begin(), state_->saved_sessions.end(),
            [](const SavedSession& a, const SavedSession& b) { return a.updated_at > b.updated_at; });
    }

    static void upsertSavedSession(const std::shared_ptr<SharedState>& st, uint64_t chatId,
                                   const std::wstring& model, const std::vector<ChatTurn>& thread) {
        if (thread.empty()) return;
        std::lock_guard<std::mutex> lock(st->history_mtx);

        int64_t now = static_cast<int64_t>(std::time(nullptr));
        bool updated = false;
        for (auto& s : st->saved_sessions) {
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
            st->saved_sessions.insert(st->saved_sessions.begin(), std::move(s));
        }

        std::sort(st->saved_sessions.begin(), st->saved_sessions.end(),
            [](const SavedSession& a, const SavedSession& b) { return a.updated_at > b.updated_at; });
        while (st->saved_sessions.size() > kMaxSavedSessions) {
            for (const auto& t : st->saved_sessions.back().turns) {
                for (const auto& ip : t.images) {
                    std::error_code ec;
                    std::filesystem::remove(std::filesystem::path(ip), ec);
                }
            }
            st->saved_sessions.pop_back();
        }
        saveSessionsLocked(st);
    }

    static void appendChatHistoryTxt(const std::shared_ptr<SharedState>& st,
                                     const std::wstring& model, const std::wstring& promptText,
                                     size_t userImgCount, const std::string& answerUtf8) {
        std::lock_guard<std::mutex> lock(st->history_mtx);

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
        if (userImgCount > 0) f << "Attached Images: " << userImgCount << "\r\n";
        if (!quote.empty())   f << "Quoted: " << AppConfig::toUtf8(quote) << "\r\n";
        f << "Q: " << AppConfig::toUtf8(question) << "\r\n";
        f << "A: " << answerUtf8 << "\r\n\r\n";
    }

    void openSavedSession(uint64_t chatId) {
        if (!ctx_ || !ctx_->show_answer_card) return;

        SavedSession found;
        bool ok = false;
        {
            std::lock_guard<std::mutex> lock(state_->history_mtx);
            for (const auto& s : state_->saved_sessions) {
                if (s.id == chatId) { found = s; ok = true; break; }
            }
        }
        if (!ok || found.turns.empty()) return;

        std::wstring activeModel = resolveActiveModelId();
        {
            std::lock_guard<std::mutex> lock(state_->session_mtx);
            state_->active_chat_id = found.id;
            state_->turns = found.turns;
            state_->session_model = activeModel;
        }
        ctx_->show_answer_card(shortModelTag(activeModel), formatTranscript(found.turns));
    }

    void deleteSavedSession(uint64_t chatId) {
        {
            std::lock_guard<std::mutex> lock(state_->history_mtx);
            for (const auto& s : state_->saved_sessions) {
                if (s.id == chatId) {
                    for (const auto& t : s.turns) {
                        for (const auto& ip : t.images) {
                            std::error_code ec;
                            std::filesystem::remove(std::filesystem::path(ip), ec);
                        }
                    }
                }
            }
            state_->saved_sessions.erase(
                std::remove_if(state_->saved_sessions.begin(), state_->saved_sessions.end(),
                    [chatId](const SavedSession& s) { return s.id == chatId; }),
                state_->saved_sessions.end()
            );
            saveSessionsLocked(state_);
        }
        if (ctx_ && ctx_->refresh_results) ctx_->refresh_results();
    }

    // Multi-turn per-chat payload: sends sliding window of current chat's history
    // with strict user/model role alternation, stripped old Sources footers, and Gemma safety.
    static std::string buildConversationRequestJson(const std::vector<ChatTurn>& turns,
                                                    const std::wstring& modelId,
                                                    bool useWebSearch) {
        constexpr size_t kMaxHistoryTurns = 16;
        constexpr size_t kMaxContextChars = 24000;

        struct NormTurn {
            bool is_user = true;
            std::wstring text;
            std::vector<std::wstring> images;
        };

        bool latestHasImages = (!turns.empty() && !turns.back().images.empty());
        std::vector<NormTurn> normalized;
        normalized.reserve(turns.size());

        for (size_t i = 0; i < turns.size(); ++i) {
            const auto& t = turns[i];
            std::wstring cleanText = t.is_user ? formatPromptForModel(t.text) : t.text;

            if (!t.is_user) {
                size_t srcPos = cleanText.rfind(L"\n\n**Sources:** ");
                if (srcPos != std::wstring::npos) {
                    cleanText = cleanText.substr(0, srcPos);
                }
            }

            // Include image bytes on the current turn, or carry over the immediately preceding
            // user turn's image(s) for direct follow-up questions about that image.
            bool keepImages = t.is_user && !t.images.empty() &&
                ((i + 1 == turns.size()) || (!latestHasImages && i + 3 == turns.size()));

            std::vector<std::wstring> imgs;
            if (keepImages) imgs = t.images;

            if (cleanText.empty()) {
                if (!imgs.empty()) {
                    cleanText = (imgs.size() == 1) ? L"Analyze this image." : L"Analyze these images.";
                } else if (!t.images.empty()) {
                    cleanText = (t.images.size() == 1)
                        ? L"[User attached 1 image earlier]"
                        : (L"[User attached " + std::to_wstring(t.images.size()) + L" images earlier]");
                } else {
                    continue;
                }
            }

            // Guarantee strict role alternation required by Gemini generateContent
            if (!normalized.empty() && normalized.back().is_user == t.is_user) {
                normalized.back().text += L"\n\n" + cleanText;
                for (auto& ip : imgs) normalized.back().images.push_back(std::move(ip));
            } else {
                normalized.push_back({ t.is_user, std::move(cleanText), std::move(imgs) });
            }
        }

        if (normalized.empty()) {
            normalized.push_back({ true, L"Hello", {} });
        }

        // Sliding window from the newest turn backwards within turn & character budgets
        size_t startIdx = normalized.size() - 1;
        size_t totalChars = normalized.back().text.size();
        size_t keptTurns = 1;
        while (startIdx > 0 && keptTurns < kMaxHistoryTurns) {
            size_t nextLen = normalized[startIdx - 1].text.size();
            if (totalChars + nextLen > kMaxContextChars) break;
            startIdx--;
            totalChars += nextLen;
            keptTurns++;
        }

        // Gemini requires the first item in contents[] to have role "user"
        while (startIdx + 1 < normalized.size() && !normalized[startIdx].is_user) {
            startIdx++;
        }

        const std::string sysPrompt =
            "Concise. Markdown & LaTeX ($/$$) only; no HTML. Date: " + currentDateIso() + ".";
        bool isGemma = (AppConfig::normalizeModelId(modelId).find(L"gemma") != std::wstring::npos);

        std::string body = "{";
        if (!isGemma) {
            body += "\"systemInstruction\":{\"parts\":[{\"text\":\"" + jsonEscape(sysPrompt) + "\"}]},";
            if (useWebSearch) {
                body += "\"tools\":[{\"google_search\":{}}],";
            }
        }

        body += "\"contents\":[";
        for (size_t i = startIdx; i < normalized.size(); ++i) {
            if (i > startIdx) body += ",";
            const auto& nt = normalized[i];

            std::string partsJson;
            bool firstPart = true;
            for (const auto& imgPath : nt.images) {
                std::string b64 = readFileAsBase64(imgPath);
                if (b64.empty()) continue;
                if (!firstPart) partsJson += ",";
                firstPart = false;
                partsJson += "{\"inlineData\":{\"mimeType\":\"" + mimeFromPath(imgPath) +
                             "\",\"data\":\"" + b64 + "\"}}";
            }

            std::string txtUtf8 = AppConfig::toUtf8(nt.text);
            if (isGemma && i == startIdx && nt.is_user) {
                txtUtf8 = "[Instructions: " + sysPrompt + "]\n\n" + txtUtf8;
            }
            if (!txtUtf8.empty()) {
                if (!firstPart) partsJson += ",";
                firstPart = false;
                partsJson += "{\"text\":\"" + jsonEscape(txtUtf8) + "\"}";
            }
            if (partsJson.empty()) {
                partsJson = "{\"text\":\"...\"}";
            }

            body += "{\"role\":\"";
            body += nt.is_user ? "user" : "model";
            body += "\",\"parts\":[" + partsJson + "]}";
        }
        body += "]}";
        return body;
    }

    std::wstring resolveActiveModelId() const {
        std::wstring sessM;
        {
            std::lock_guard<std::mutex> lock(state_->session_mtx);
            sessM = state_->session_model;
        }
        if (!sessM.empty()) return sanitizeModelSegment(sessM, L"gemini-4-hydrogen");
        if (ctx_ && ctx_->config && !ctx_->config->gemini_model.empty()) {
            return sanitizeModelSegment(ctx_->config->gemini_model, L"gemini-4-hydrogen");
        }
        return L"gemini-4-hydrogen";
    }

    // Single-pass ordered candidate list across ALL models in the selected tier (no loop)
    std::vector<std::wstring> buildCandidateModels(const std::wstring& primaryModel) const {
        std::vector<std::wstring> ordered;
        std::set<std::wstring> seen;
        auto pushUnique = [&](const std::wstring& m) {
            std::wstring clean = sanitizeModelSegment(AppConfig::normalizeModelId(m), L"");
            if (!clean.empty() && seen.insert(clean).second) ordered.push_back(std::move(clean));
        };

        pushUnique(primaryModel);
        if (ctx_ && ctx_->config && ctx_->config->ai_auto_fallback) {
            for (const auto& fb : ctx_->config->ai_fallback_models) {
                if (ctx_->config->isModelAllowedByTier(fb)) pushUnique(fb);
            }
        }

        int64_t nowUtc = static_cast<int64_t>(std::time(nullptr));
        std::vector<std::wstring> ready;
        std::vector<std::wstring> cooling;
        {
            std::lock_guard<std::mutex> lock(state_->usage_mtx);
            for (const auto& m : ordered) {
                bool isPaidBlocked = false;
                bool onCd = false;
                auto it = state_->usage.find(m);
                if (it != state_->usage.end()) {
                    ModelUsageRecord copy = it->second;
                    pruneUsageRecordLocked(copy, nowUtc);
                    if (copy.cooldown_reason == L"Paid") isPaidBlocked = true;
                    else if (copy.cooldown_until > nowUtc) onCd = true;
                }
                if (isPaidBlocked) continue;
                if (onCd) cooling.push_back(m);
                else ready.push_back(m);
            }
        }
        ready.insert(ready.end(), cooling.begin(), cooling.end());
        if (ready.empty()) ready = ordered;
        return ready;
    }

    // Dropdown order strictly matches the user's configured model sequence
    std::vector<AiModelMenuItem> buildModelMenu() const {
        std::vector<AiModelMenuItem> items;
        if (!ctx_ || !ctx_->config) return items;

        std::wstring activeId = AppConfig::normalizeModelId(resolveActiveModelId());
        std::vector<std::wstring> pool;
        std::set<std::wstring> seen;
        auto addIfAllowed = [&](const std::wstring& raw, bool forceInclude = false) {
            std::wstring m = AppConfig::normalizeModelId(raw);
            if (m.empty()) return;
            if (!forceInclude && !ctx_->config->isModelAllowedByTier(m)) return;
            if (seen.insert(m).second) pool.push_back(std::move(m));
        };

        for (const auto& fb : ctx_->config->ai_fallback_models) addIfAllowed(fb, false);
        addIfAllowed(ctx_->config->gemini_model, false);
        addIfAllowed(activeId, true);

        int64_t nowUtc = static_cast<int64_t>(std::time(nullptr));
        std::lock_guard<std::mutex> lock(state_->usage_mtx);
        for (const auto& m : pool) {
            AiModelMenuItem it;
            it.id = m;
            it.label = shortModelTag(m);
            it.is_active = (m == activeId);
            it.is_free = ctx_->config->getModelQuotaSpec(m).is_free;
            it.meta = formatUsageMetaLocked(m, nowUtc, it.on_cooldown);
            items.push_back(std::move(it));
        }
        return items;
    }

    void selectModelFromChat(const std::wstring& modelId) {
        std::wstring clean = sanitizeModelSegment(AppConfig::normalizeModelId(modelId), L"");
        if (clean.empty()) return;
        {
            std::lock_guard<std::mutex> lock(state_->session_mtx);
            state_->session_model = clean;
        }
        if (ctx_ && ctx_->config) {
            ctx_->config->gemini_model = clean;
            ctx_->config->save();
        }
    }

    std::wstring getUsageSummaryForModel(const std::wstring& modelId) const {
        std::wstring m = AppConfig::normalizeModelId(modelId.empty() ? resolveActiveModelId() : modelId);
        int64_t nowUtc = static_cast<int64_t>(std::time(nullptr));
        std::lock_guard<std::mutex> lock(state_->usage_mtx);
        bool cd = false;
        return formatUsageMetaLocked(m, nowUtc, cd);
    }

    static bool isSearchToolRejection(DWORD statusCode, const std::string& resp) {
        if (statusCode != 400 && statusCode != 404) return false;
        std::string low = resp;
        for (char& c : low) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        return (low.find("google_search") != std::string::npos ||
                low.find("search") != std::string::npos ||
                low.find("grounding") != std::string::npos ||
                low.find("tools") != std::string::npos);
    }

    void fetchGeminiAnswer(const std::wstring& rawPayload) {
        if (!ctx_ || !ctx_->config || !ctx_->show_answer_card) return;

        std::wstring apiKey = HttpUtils::sanitizeApiKey(ctx_->config->gemini_api_key);
        if (apiKey.empty()) {
            std::wstring msg;
            appendTaggedBlock(msg, L"INFO",
                L"Open QuickPalette Settings (gear icon or Ctrl+,) -> AI & Clipboard -> paste your Gemini API key and click Save & Apply.");
            ctx_->show_answer_card(L"API Key Needed", msg);
            return;
        }

        std::vector<std::wstring> rawImages;
        std::wstring quote, question;
        parseIncomingPayload(rawPayload, rawImages, quote, question);

        std::wstring storedText;
        if (!quote.empty()) {
            storedText.push_back(kQuoteMark);
            storedText += quote;
            storedText.push_back(kQuoteMark);
        }
        storedText += question.empty()
            ? ((rawImages.size() == 1) ? L"Analyze this image." : L"Analyze these images.")
            : question;

        std::wstring primaryModel = resolveActiveModelId();
        std::vector<std::wstring> candidates = buildCandidateModels(primaryModel);
        bool autoFallback = ctx_->config->ai_auto_fallback;
        bool webSearchEnabled = ctx_->config->ai_web_search;
        if (candidates.empty()) candidates.push_back(primaryModel);

        auto st = state_;
        uint64_t chatId = 0;
        {
            std::lock_guard<std::mutex> lock(st->session_mtx);
            if (st->active_chat_id == 0) {
                st->active_chat_id = (static_cast<uint64_t>(std::time(nullptr)) << 16) ^ (GetTickCount64() & 0xFFFF);
            }
            chatId = st->active_chat_id;
        }

        std::vector<std::wstring> savedImages;
        ULONGLONG tick = GetTickCount64();
        auto aiImgDir = getAiImagesDir();
        for (size_t i = 0; i < rawImages.size() && savedImages.size() < kMaxPromptImages; ++i) {
            std::wstring dst = (aiImgDir / (L"att_" + std::to_wstring(chatId) + L"_" +
                std::to_wstring(tick) + L"_" + std::to_wstring(i) + L".jpg")).wstring();
            if (ShellUtils::prepareImageForAi(rawImages[i], dst, 1600)) {
                savedImages.push_back(std::move(dst));
                std::wstring lowSrc = toLower(rawImages[i]);
                if (lowSrc.find(L"\\ai_images\\paste_") != std::wstring::npos ||
                    lowSrc.find(L"/ai_images/paste_") != std::wstring::npos) {
                    std::error_code ec;
                    std::filesystem::remove(std::filesystem::path(rawImages[i]), ec);
                }
            }
        }

        std::vector<ChatTurn> snapshot;
        {
            std::lock_guard<std::mutex> lock(st->session_mtx);
            st->turns.push_back({ true, storedText, savedImages });
            snapshot = st->turns;
        }

        std::wstring firstModel = candidates[0];
        upsertSavedSession(st, chatId, firstModel, snapshot);
        ctx_->show_answer_card(
            shortModelTag(firstModel) + L" \u00B7 Thinking...",
            formatTranscript(snapshot, L"Thinking...")
        );

        auto showCardFn = ctx_->show_answer_card;
        auto restoreQueryFn = ctx_->restore_ai_query;
        HWND mainHwnd = ctx_->main_hwnd;

        std::thread([st, storedText, question, savedImages, apiKey, candidates, autoFallback, webSearchEnabled,
                     chatId, snapshot, showCardFn, restoreQueryFn, mainHwnd]() {
            auto canPostUi = [&]() -> bool {
                return st->alive.load(std::memory_order_acquire) &&
                       showCardFn && (mainHwnd == nullptr || IsWindow(mainHwnd));
            };
            auto showError = [&](const std::wstring& errTitle, const std::wstring& errMsg) {
                if (!st->alive.load(std::memory_order_acquire)) return;
                bool stillActive = false;
                std::vector<ChatTurn> cur;
                {
                    std::lock_guard<std::mutex> lock(st->session_mtx);
                    if (st->active_chat_id == chatId) {
                        stillActive = true;
                        if (!st->turns.empty() && st->turns.back().is_user && st->turns.back().text == storedText) {
                            st->turns.pop_back();
                        }
                        cur = st->turns;
                    }
                }
                if (stillActive && canPostUi()) {
                    std::wstring errBlock = L"[Error] " + errMsg;
                    if (!question.empty()) {
                        std::wstring labelQ = question;
                        for (wchar_t& c : labelQ) {
                            if (c == L'[' || c == L']' || c == L'(' || c == L')' || c == L'\r' || c == L'\n') c = L' ';
                        }
                        if (labelQ.size() > 48) labelQ = labelQ.substr(0, 46) + L"..";
                        std::wstring webUrl = L"https://www.google.com/search?q=" + ShellUtils::urlEncode(question);
                        errBlock += L"\n\n[Search Google for \"" + labelQ + L"\"](" + webUrl + L")";
                    }
                    showCardFn(errTitle, formatTranscript(cur, errBlock));
                    if (!question.empty() && restoreQueryFn) {
                        restoreQueryFn(question);
                    }
                }
            };

            // Try every model in the active tier once (in exact configured order, zero looping)
            size_t maxAttempts = autoFallback ? candidates.size() : 1;
            std::wstring lastErrTitle = L"API Error";
            std::wstring lastErrMsg = L"Request failed.";

            for (size_t attempt = 0; attempt < maxAttempts; ++attempt) {
                if (!st->alive.load(std::memory_order_acquire)) return;
                const std::wstring& model = candidates[attempt];
                bool trySearch = webSearchEnabled;

                std::string response;
                DWORD statusCode = 0;
                std::wstring netErr;
                bool ok = false;

                for (int searchPass = 0; searchPass < 2; ++searchPass) {
                    std::wstring path = L"/v1beta/models/" + model + L":generateContent";
                    std::vector<std::string> headers = {
                        "Content-Type: application/json",
                        "x-goog-api-key: " + AppConfig::toUtf8(apiKey)
                    };
                    std::string body = buildConversationRequestJson(snapshot, model, trySearch);
                    response.clear();
                    statusCode = 0;
                    netErr.clear();

                    ok = HttpUtils::httpsRequest(
                        L"POST", L"generativelanguage.googleapis.com",
                        path, headers, body, 60, response, statusCode, netErr
                    );

                    if (ok && trySearch && isSearchToolRejection(statusCode, response)) {
                        trySearch = false;
                        continue; // Retry same model cleanly without google_search tool
                    }
                    break;
                }

                if (!ok) {
                    showError(L"Connection Error", netErr);
                    return;
                }

                if (statusCode == 200) {
                    std::string replyUtf8 = extractGeminiReplyText(response);
                    if (replyUtf8.empty()) {
                        lastErrTitle = L"Empty Reply";
                        lastErrMsg = L"Model returned an empty response.";
                        if (attempt + 1 < maxAttempts) continue;
                        showError(lastErrTitle, lastErrMsg);
                        return;
                    }

                    auto sources = extractGroundingSources(response);
                    if (!sources.empty()) {
                        replyUtf8 += "\n\n**Sources:** ";
                        for (size_t si = 0; si < sources.size(); ++si) {
                            if (si > 0) replyUtf8 += " \xC2\xB7 ";
                            replyUtf8 += "[" + sources[si].first + "](" + sources[si].second + ")";
                        }
                    }

                    recordModelSuccess(st, model);
                    appendChatHistoryTxt(st, model, storedText, savedImages.size(), replyUtf8);
                    std::wstring ansW = AppConfig::fromUtf8(replyUtf8);

                    bool stillActive = false;
                    std::vector<ChatTurn> updated;
                    {
                        std::lock_guard<std::mutex> lock(st->session_mtx);
                        if (st->active_chat_id == chatId) {
                            stillActive = true;
                            st->session_model = model;
                            st->turns.push_back({ false, ansW, {} });
                            updated = st->turns;
                        }
                    }

                    if (stillActive) {
                        upsertSavedSession(st, chatId, model, updated);
                        if (canPostUi()) {
                            showCardFn(shortModelTag(model), formatTranscript(updated));
                        }
                    } else {
                        std::vector<ChatTurn> bgCompleted = snapshot;
                        bgCompleted.push_back({ false, ansW, {} });
                        upsertSavedSession(st, chatId, model, bgCompleted);
                    }
                    return;
                }

                std::string errMsg = extractJsonStringField(response, "message");
                std::wstring errW = errMsg.empty() ? (L"HTTP Error " + std::to_wstring(statusCode)) : AppConfig::fromUtf8(errMsg);
                lastErrTitle = L"API Error";
                lastErrMsg = errW;

                std::string lowResp = response;
                for (char& c : lowResp) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);

                int64_t nowUtc = static_cast<int64_t>(std::time(nullptr));
                bool retryable = false;
                if (statusCode == 503 || statusCode == 500 || statusCode == 502 || statusCode == 504 ||
                    lowResp.find("high demand") != std::string::npos || lowResp.find("overloaded") != std::string::npos) {
                    setModelCooldown(st, model, nowUtc + 60, L"Busy");
                    retryable = true;
                } else if (statusCode == 429) {
                    if (lowResp.find("limit: 0") != std::string::npos || lowResp.find("limit\": 0") != std::string::npos ||
                        lowResp.find("limit\":0") != std::string::npos) {
                        setModelCooldown(st, model, nextPacificMidnightUtc(nowUtc), L"Paid");
                    } else if (lowResp.find("perday") != std::string::npos || lowResp.find("daily") != std::string::npos) {
                        setModelCooldown(st, model, nextPacificMidnightUtc(nowUtc), L"Daily");
                    } else {
                        int delaySec = extractRetryDelaySeconds(response, 60);
                        setModelCooldown(st, model, nowUtc + delaySec, L"RPM");
                    }
                    retryable = true;
                }

                if (retryable && attempt + 1 < maxAttempts) {
                    const std::wstring& nextModel = candidates[attempt + 1];
                    if (canPostUi()) {
                        std::wstring note = shortModelTag(model) + L" unavailable \u2192 trying " + shortModelTag(nextModel) + L"...";
                        showCardFn(shortModelTag(nextModel) + L" \u00B7 Retrying...", formatTranscript(snapshot, note));
                    }
                    continue;
                }

                showError(lastErrTitle, lastErrMsg);
                return;
            }
            showError(lastErrTitle, lastErrMsg);
        }).detach();
    }

public:
    ~QuickAnswerPlugin() override {
        state_->alive.store(false, std::memory_order_release);
    }

    std::wstring name() const override { return L"Quick Answer"; }

    void init(AppContext& ctx) override {
        ctx_ = &ctx;
        loadSessions();
        loadUsage();
        ctx.get_ai_model_menu = [this]() { return buildModelMenu(); };
        ctx.select_ai_model = [this](const std::wstring& id) { selectModelFromChat(id); };
        ctx.get_active_ai_model_tag = [this]() { return shortModelTag(resolveActiveModelId()); };
        ctx.get_ai_model_usage_summary = [this](const std::wstring& id) { return getUsageSummaryForModel(id); };
    }

    void onConfigReload(AppContext& ctx) override {
        ctx_ = &ctx;
        loadSessions();
        loadUsage();
        std::lock_guard<std::mutex> lock(state_->session_mtx);
        if (ctx_ && ctx_->config && !ctx_->config->gemini_model.empty()) {
            state_->session_model = AppConfig::normalizeModelId(ctx_->config->gemini_model);
        }
    }

    void onPaletteHide() override {
        std::lock_guard<std::mutex> lock(state_->session_mtx);
        state_->turns.clear();
        state_->active_chat_id = 0;
        state_->session_model.clear();
    }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        if (trigger == L"?") return ChipInfo{ L"?", L"Ask", RGB(167, 139, 250) };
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
            r.on_execute = [this, fullPayload]() { fetchGeminiAnswer(fullPayload); };
            out.push_back(std::move(r));
            return;
        }

        std::vector<SavedSession> snap;
        {
            std::lock_guard<std::mutex> lock(state_->history_mtx);
            snap = state_->saved_sessions;
        }

        if (snap.empty()) {
            SearchResult r;
            r.id = L"qa:ask";
            r.title = L"Type a question, Ctrl+V / Ctrl+O to attach images, or Ctrl+M to switch model";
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
                if (t.is_user) { firstPrompt = makeSingleLineTitle(t); break; }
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
