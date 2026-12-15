#pragma once
#include <windows.h>
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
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

    struct ChatTurn {
        bool is_user = true;
        std::wstring text;
        std::vector<std::wstring> images; // Disk paths under ai_images/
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
    uint64_t active_chat_req_id_ = 0;
    std::atomic<uint64_t> req_seq_{ 0 };
    std::vector<SavedSession> saved_sessions_;

    static std::filesystem::path getSessionsFilePath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"ai_sessions.dat";
    }

    static std::filesystem::path getHistoryTxtPath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"ai_history.txt";
    }

    static std::filesystem::path getAiImagesDir() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"ai_images";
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

    static bool parseImageGenCommand(const std::wstring& question, std::wstring& outCleanPrompt) {
        std::wstring q = AppConfig::trim(question);
        if (q.size() < 4) return false;
        std::wstring lowPref = toLower(q.substr(0, 4));
        if (lowPref != L"/img") return false;
        if (q.size() > 4 && !iswspace(q[4])) return false;
        outCleanPrompt = AppConfig::trim(q.substr(4));
        return true;
    }

    static std::wstring formatPromptForModel(const std::wstring& rawText, bool stripImgPrefix = false) {
        std::vector<std::wstring> dummyImgs;
        std::wstring quote, question;
        parseIncomingPayload(rawText, dummyImgs, quote, question);

        if (stripImgPrefix) {
            std::wstring clean;
            if (parseImageGenCommand(question, clean)) question = clean;
        }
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

    struct ExtractedReply {
        std::string text;
        std::vector<std::pair<std::string, std::string>> inline_images; // (mimeType, base64)
    };

    static ExtractedReply extractGeminiReplyParts(const std::string& json) {
        ExtractedReply rep;
        size_t candPos = json.find("\"candidates\"");
        size_t partsPos = json.find("\"parts\"", candPos == std::string::npos ? 0 : candPos);
        if (partsPos == std::string::npos) {
            rep.text = extractJsonStringField(json, "text", candPos == std::string::npos ? 0 : candPos);
            return rep;
        }
        size_t arrStart = json.find('[', partsPos);
        if (arrStart == std::string::npos) {
            rep.text = extractJsonStringField(json, "text", partsPos);
            return rep;
        }

        bool skippedThought = false;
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
            if (isThought) {
                skippedThought = true;
                continue;
            }

            size_t inlPos = partObj.find("\"inlineData\"");
            if (inlPos == std::string::npos) inlPos = partObj.find("\"inline_data\"");
            if (inlPos != std::string::npos) {
                std::string mime = extractJsonStringField(partObj, "mimeType", inlPos);
                if (mime.empty()) mime = extractJsonStringField(partObj, "mime_type", inlPos);
                std::string data = extractJsonStringField(partObj, "data", inlPos);
                if (!data.empty()) {
                    if (mime.empty()) mime = "image/png";
                    rep.inline_images.push_back({ std::move(mime), std::move(data) });
                }
            } else {
                std::string txt = extractJsonStringField(partObj, "text", 0);
                if (!txt.empty()) rep.text += txt;
            }
        }

        // Only run fallback extraction if we didn't intentionally filter out a thought-only SSE chunk
        if (rep.text.empty() && rep.inline_images.empty() && !skippedThought) {
            rep.text = extractJsonStringField(json, "text", candPos == std::string::npos ? 0 : candPos);
        }
        return rep;
    }

    static std::vector<std::wstring> buildModelFallbackChain(const std::wstring& primary, bool isImageGen) {
        std::vector<std::wstring> chain;
        auto addUnique = [&](const std::wstring& m) {
            if (m.empty()) return;
            std::wstring low = toLower(m);
            for (const auto& existing : chain) {
                if (toLower(existing) == low) return;
            }
            chain.push_back(m);
        };

        addUnique(primary);
        if (isImageGen) {
            addUnique(L"gemini-3.1-flash-lite-image");
            addUnique(L"gemini-3.1-flash-image");
            addUnique(L"gemini-2.5-flash-image");
        } else {
            addUnique(L"gemini-3.5-flash-lite");
            addUnique(L"gemini-3.1-flash-lite");
            addUnique(L"gemini-2.5-flash-lite");
            addUnique(L"gemini-3.8-flash");
        }
        return chain;
    }

    static bool isFailoverStatus(DWORD status) {
        return status == 429 || status == 500 || status == 502 || status == 503 || status == 504 || status == 404;
    }

    static std::string mimeFromPath(const std::wstring& path) {
        std::wstring low = toLower(path);
        if (low.size() > 4 && low.substr(low.size() - 4) == L".png") return "image/png";
        if (low.size() > 5 && low.substr(low.size() - 5) == L".webp") return "image/webp";
        return "image/jpeg";
    }

    static std::wstring extFromMime(const std::string& mime) {
        if (mime.find("jpeg") != std::string::npos || mime.find("jpg") != std::string::npos) return L".jpg";
        if (mime.find("webp") != std::string::npos) return L".webp";
        return L".png";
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
                              size_t userImgCount, const std::string& answerUtf8, size_t aiImgCount) {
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
        f << "A: " << answerUtf8;
        if (aiImgCount > 0) {
            f << (answerUtf8.empty() ? "" : "\r\n") << "[Generated " << aiImgCount << " image(s)]";
        }
        f << "\r\n\r\n";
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
            active_chat_req_id_ = 0;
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

    static std::string buildRequestJson(const std::vector<ChatTurn>& list, bool isImageGen) {
        std::string body = "{";
        if (isImageGen) {
            body += "\"generationConfig\":{\"responseModalities\":[\"TEXT\",\"IMAGE\"]},";
        } else {
            const std::string sysPrompt =
                "Respond using text and Markdown only. Do not generate, embed, or attach images, audio, video, or downloadable files.";
            body += "\"systemInstruction\":{\"parts\":[{\"text\":\"" + jsonEscape(sysPrompt) + "\"}]},";
        }

        body += "\"contents\":[";
        // Include full image bytes only for the latest 3 turns to stay lean on RAM & upload bandwidth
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

            std::wstring contentW = t.is_user
                ? formatPromptForModel(t.text, isImageGen && (i + 1 == list.size()))
                : t.text;
            if (contentW.empty() && t.is_user && !t.images.empty()) {
                contentW = isImageGen ? L"Edit or recreate this image." : L"Analyze this image.";
            }

            if (!contentW.empty()) {
                if (!firstPart) partsJson += ",";
                firstPart = false;
                partsJson += "{\"text\":\"" + jsonEscape(AppConfig::toUtf8(contentW)) + "\"}";
            }

            if (partsJson.empty()) continue;
            if (wroteTurn) body += ",";
            wroteTurn = true;
            std::string role = t.is_user ? "user" : "model";
            body += "{\"role\":\"" + role + "\",\"parts\":[" + partsJson + "]}";
        }

        body += "]}";
        return body;
    }

    void fetchGeminiAnswer(const std::wstring& rawPayload) {
        if (!ctx_ || !ctx_->config || !ctx_->show_answer_card) return;

        std::wstring apiKey = HttpUtils::sanitizeApiKey(ctx_->config->gemini_api_key);
        if (apiKey.empty()) {
            std::wstring msg;
            appendTaggedBlock(msg, L"INFO",
                L"Open QuickPalette Settings (click the gear icon or press Ctrl+,) -> AI & Clipboard -> paste your Gemini API key and click Save & Apply.");
            ctx_->show_answer_card(L"API Key Needed", msg);
            return;
        }

        std::vector<std::wstring> rawImages;
        std::wstring quote, question;
        parseIncomingPayload(rawPayload, rawImages, quote, question);

        std::wstring imgGenPrompt;
        bool isImageGen = parseImageGenCommand(question, imgGenPrompt);
        if (isImageGen && imgGenPrompt.empty() && rawImages.empty()) {
            std::wstring msg;
            appendTaggedBlock(msg, L"INFO", L"Usage: /img <describe the image to generate>");
            ctx_->show_answer_card(L"Image Prompt Needed", msg);
            return;
        }

        std::wstring model = isImageGen
            ? (ctx_->config->gemini_image_model.empty() ? L"gemini-2.5-flash-image" : ctx_->config->gemini_image_model)
            : (ctx_->config->gemini_model.empty() ? L"gemini-3.5-flash-lite" : ctx_->config->gemini_model);

        // Rebuild stored text without the leading \x1C image block (images live cleanly in turn.images)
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
            if (active_chat_id_ == 0) {
                active_chat_id_ = (static_cast<uint64_t>(std::time(nullptr)) << 16) ^ (GetTickCount64() & 0xFFFF);
            }
            chatId = active_chat_id_;
            active_chat_req_id_ = myReqId;
        }

        // Persist & resize attached images into ai_images/ so Recent Chats keep them safely
        std::vector<std::wstring> savedImages;
        ULONGLONG tick = GetTickCount64();
        auto aiImgDir = getAiImagesDir();
        for (size_t i = 0; i < rawImages.size() && savedImages.size() < kMaxPromptImages; ++i) {
            std::wstring dst = (aiImgDir / (L"att_" + std::to_wstring(chatId) + L"_" +
                std::to_wstring(tick) + L"_" + std::to_wstring(i) + L".jpg")).wstring();
            if (ShellUtils::prepareImageForAi(rawImages[i], dst, 1600)) {
                savedImages.push_back(std::move(dst));
            }
        }

        std::vector<ChatTurn> snapshot;
        {
            std::lock_guard<std::mutex> lock(session_mtx_);
            turns_.push_back({ true, storedText, savedImages });
            snapshot = turns_;
        }

        // Persist the query right away so it is never lost even if the palette closes mid-request
        upsertSavedSession(chatId, model, snapshot);

        std::wstring waitLabel = isImageGen ? L"Generating image..." : L"Thinking...";
        ctx_->show_answer_card(
            shortModelTag(model) + L" \u00B7 " + waitLabel,
            formatTranscript(snapshot, waitLabel)
        );

        std::thread([this, storedText, savedImages, apiKey, model, chatId, myReqId, snapshot, isImageGen]() {
            const std::string body = buildRequestJson(snapshot, isImageGen);
            const std::vector<std::wstring> candidateModels = buildModelFallbackChain(model, isImageGen);

            auto isUiActive = [&]() -> bool {
                std::lock_guard<std::mutex> lock(session_mtx_);
                return (active_chat_id_ == chatId && active_chat_req_id_ == myReqId);
            };

            auto showError = [&](const std::wstring& errTitle, const std::wstring& errMsg) {
                bool stillActive = false;
                std::vector<ChatTurn> cur;
                {
                    std::lock_guard<std::mutex> lock(session_mtx_);
                    if (active_chat_id_ == chatId && active_chat_req_id_ == myReqId) {
                        stillActive = true;
                        if (!turns_.empty() && turns_.back().is_user && turns_.back().text == storedText) {
                            turns_.pop_back();
                        }
                        cur = turns_;
                    }
                }
                if (stillActive && ctx_ && ctx_->show_answer_card) {
                    ctx_->show_answer_card(errTitle, formatTranscript(cur, L"[Error] " + errMsg));
                }
            };

            ExtractedReply rep;
            std::wstring usedModel = model;
            bool succeeded = false;
            bool lastNetOk = false;
            DWORD lastStatus = 0;
            std::string lastErrorBody;
            std::wstring lastNetErr;

            for (size_t mIdx = 0; mIdx < candidateModels.size() && !succeeded; ++mIdx) {
                const std::wstring& tryModel = candidateModels[mIdx];
                // Allow 1 quick retry on the primary model for transient 5xx/network hiccups;
                // on 429/404 switch straight to the next model pool for near-instant recovery.
                const int maxTriesForModel = (mIdx == 0) ? 2 : 1;

                for (int attempt = 0; attempt < maxTriesForModel && !succeeded; ++attempt) {
                    if (mIdx > 0 && attempt == 0 && isUiActive() && ctx_ && ctx_->show_answer_card) {
                        ctx_->show_answer_card(
                            shortModelTag(tryModel) + L" \u00B7 Switching...",
                            formatTranscript(snapshot, L"Primary model busy, routing to " + shortModelTag(tryModel) + L"...")
                        );
                    }

                    rep = ExtractedReply{};
                    lastErrorBody.clear();
                    lastNetErr.clear();
                    lastStatus = 0;
                    int retryAfterSec = 0;

                    if (isImageGen) {
                        std::wstring path = L"/v1beta/models/" + tryModel + L":generateContent";
                        std::vector<std::string> headers = {
                            "Content-Type: application/json",
                            "x-goog-api-key: " + AppConfig::toUtf8(apiKey)
                        };
                        std::string response;
                        lastNetOk = HttpUtils::httpsRequest(
                            L"POST", kGeminiHost, path, headers, body, 120,
                            response, lastStatus, lastNetErr
                        );
                        if (lastNetOk && lastStatus == 200) {
                            rep = extractGeminiReplyParts(response);
                            if (!rep.text.empty() || !rep.inline_images.empty()) {
                                usedModel = tryModel;
                                succeeded = true;
                            }
                        } else if (lastNetOk) {
                            lastErrorBody = std::move(response);
                        }
                    } else {
                        std::wstring path = L"/v1beta/models/" + tryModel + L":streamGenerateContent?alt=sse";
                        std::vector<std::string> headers = {
                            "Content-Type: application/json",
                            "Accept: text/event-stream",
                            "Cache-Control: no-cache",
                            "x-goog-api-key: " + AppConfig::toUtf8(apiKey)
                        };

                        std::string sseBuf;
                        ULONGLONG lastUiTick = 0;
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

                            ExtractedReply delta = extractGeminiReplyParts(payload);
                            bool changed = false;
                            if (!delta.text.empty()) {
                                rep.text += delta.text;
                                changed = true;
                            }
                            for (auto& img : delta.inline_images) {
                                rep.inline_images.push_back(std::move(img));
                            }

                            if (changed && isUiActive() && ctx_ && ctx_->show_answer_card) {
                                ULONGLONG now = GetTickCount64();
                                // Immediate paint on first token, then smooth ~22 FPS throttled updates
                                if (lastUiTick == 0 || (now - lastUiTick) >= 45ULL) {
                                    lastUiTick = now;
                                    liveTurns.back().text = AppConfig::fromUtf8(rep.text);
                                    ctx_->show_answer_card(
                                        shortModelTag(tryModel) + L" \u00B7 Streaming...",
                                        formatTranscript(liveTurns)
                                    );
                                }
                            }
                        };

                        lastNetOk = HttpUtils::httpsStreamRequest(
                            L"POST", kGeminiHost, path, headers, body, 60,
                            [&](const char* data, size_t len) -> bool {
                                sseBuf.append(data, len);
                                size_t nl = 0;
                                while ((nl = sseBuf.find('\n')) != std::string::npos) {
                                    processSseLine(sseBuf.substr(0, nl));
                                    sseBuf.erase(0, nl + 1);
                                }
                                return true;
                            },
                            lastErrorBody, lastStatus, retryAfterSec, lastNetErr, nullptr
                        );

                        if (lastNetOk && lastStatus == 200) {
                            if (!sseBuf.empty()) processSseLine(sseBuf);
                            if (!rep.text.empty() || !rep.inline_images.empty()) {
                                usedModel = tryModel;
                                succeeded = true;
                            }
                        }
                    }

                    if (succeeded) break;

                    // Fatal client/auth errors (400, 401, 403): stop immediately without wasting retries
                    if (lastNetOk && lastStatus != 200 && !isFailoverStatus(lastStatus)) {
                        mIdx = candidateModels.size();
                        break;
                    }

                    // Rate-limited (429) or deprecated (404): immediately jump to next fallback model
                    if (lastNetOk && (lastStatus == 429 || lastStatus == 404)) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(120 + (GetTickCount64() % 130)));
                        break;
                    }

                    // Transient 5xx or network error: brief jittered backoff before retry / failover
                    int waitMs = 300 + static_cast<int>(GetTickCount64() % 250);
                    if (retryAfterSec > 0 && retryAfterSec <= 2) {
                        waitMs = retryAfterSec * 1000;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(waitMs));
                }
            }

            if (!succeeded) {
                if (!lastNetOk) {
                    showError(L"Connection Error", lastNetErr);
                } else if (lastStatus != 200) {
                    std::string err = extractJsonStringField(lastErrorBody, "message");
                    std::wstring errW = err.empty()
                        ? (L"HTTP Error " + std::to_wstring(lastStatus))
                        : AppConfig::fromUtf8(err);
                    showError(L"API Error", errW);
                } else {
                    showError(L"Empty Reply", L"Model returned an empty response.");
                }
                return;
            }

            // Decode any AI-generated images to disk under ai_images/
            std::vector<std::wstring> generatedPaths;
            if (!rep.inline_images.empty()) {
                std::error_code ec;
                auto dir = getAiImagesDir();
                std::filesystem::create_directories(dir, ec);
                ULONGLONG gTick = GetTickCount64();
                for (size_t i = 0; i < rep.inline_images.size(); ++i) {
                    std::vector<uint8_t> bytes;
                    if (!ShellUtils::base64Decode(rep.inline_images[i].second, bytes) || bytes.empty())
                        continue;
                    std::wstring outPath = (dir / (L"gen_" + std::to_wstring(chatId) + L"_" +
                        std::to_wstring(gTick) + L"_" + std::to_wstring(i) + extFromMime(rep.inline_images[i].first))).wstring();
                    std::ofstream imgF(std::filesystem::path(outPath), std::ios::binary | std::ios::trunc);
                    if (imgF.is_open()) {
                        imgF.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                        imgF.close();
                        generatedPaths.push_back(std::move(outPath));
                    }
                }
            }

            appendChatHistoryTxt(usedModel, storedText, savedImages.size(), rep.text, generatedPaths.size());
            std::wstring ansW = AppConfig::fromUtf8(rep.text);

            bool stillActive = false;
            std::vector<ChatTurn> updated;
            {
                std::lock_guard<std::mutex> lock(session_mtx_);
                if (active_chat_id_ == chatId) {
                    stillActive = true;
                    turns_.push_back({ false, ansW, generatedPaths });
                    updated = turns_;
                }
            }

            if (stillActive) {
                upsertSavedSession(chatId, usedModel, updated);
                if (ctx_ && ctx_->show_answer_card) {
                    ctx_->show_answer_card(shortModelTag(usedModel), formatTranscript(updated));
                }
            } else {
                std::vector<ChatTurn> bgCompleted = snapshot;
                bgCompleted.push_back({ false, ansW, generatedPaths });
                upsertSavedSession(chatId, usedModel, bgCompleted);
            }
        }).detach();
    }

public:
    std::wstring name() const override { return L"Quick Answer"; }

    void init(AppContext& ctx) override {
        ctx_ = &ctx;
        loadSessions();
        if (ctx_ && ctx_->config && !ctx_->config->gemini_api_key.empty()) {
            HttpUtils::prewarmHost(kGeminiHost);
        }
    }

    void onConfigReload(AppContext& ctx) override {
        ctx_ = &ctx;
        loadSessions();
        if (ctx_ && ctx_->config && !ctx_->config->gemini_api_key.empty()) {
            HttpUtils::prewarmHost(kGeminiHost);
        }
    }

    void onPaletteHide() override {
        std::lock_guard<std::mutex> lock(session_mtx_);
        turns_.clear();
        active_chat_id_ = 0;
        active_chat_req_id_ = 0;
    }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        if (trigger == L"?") {
            if (ctx_ && ctx_->config && !ctx_->config->gemini_api_key.empty()) {
                HttpUtils::prewarmHost(kGeminiHost);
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
            std::wstring genPrompt;
            bool isImgGen = parseImageGenCommand(question, genPrompt);

            SearchResult r;
            r.id = L"qa:ask";
            if (isImgGen) {
                r.title = genPrompt.empty()
                    ? L"Generate Image: type a description..."
                    : (L"Generate Image: \"" + genPrompt + L"\"");
                r.subtitle = L"Uses Image Gen model" + (imgs.empty() ? std::wstring(L"") : (L" \u00B7 " + std::to_wstring(imgs.size()) + L" ref image(s)"));
            } else if (!imgs.empty() && question.empty()) {
                r.title = (imgs.size() == 1)
                    ? L"Ask AI about attached image"
                    : (L"Ask AI about " + std::to_wstring(imgs.size()) + L" attached images");
                r.subtitle = L"Press Enter to analyze, or type a question (or /img ...)";
            } else {
                r.title = quote.empty() ? (L"Ask: \"" + question + L"\"") : (L"Reply: \"" + question + L"\"");
                r.subtitle = imgs.empty() ? L"" : (std::to_wstring(imgs.size()) + L" image(s) attached");
            }
            r.category = L"Quick Answer";
            r.badge = isImgGen ? L"IMG" : L"?";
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
            r.title = L"Type a question, Ctrl+V / Ctrl+O to attach images, or /img to generate";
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
                if (t.is_user) {
                    firstPrompt = makeSingleLineTitle(t);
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