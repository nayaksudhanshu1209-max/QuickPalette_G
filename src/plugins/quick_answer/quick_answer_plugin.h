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

    struct SharedState {
        std::mutex history_mtx;
        std::mutex session_mtx;
        std::vector<ChatTurn> turns;
        uint64_t active_chat_id = 0;
        std::vector<SavedSession> saved_sessions;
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

        if (rep.text.empty() && rep.inline_images.empty()) {
            rep.text = extractJsonStringField(json, "text", candPos == std::string::npos ? 0 : candPos);
        }
        return rep;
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
                                     size_t userImgCount, const std::string& answerUtf8, size_t aiImgCount) {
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
            std::lock_guard<std::mutex> lock(state_->history_mtx);
            for (const auto& s : state_->saved_sessions) {
                if (s.id == chatId) {
                    found = s;
                    ok = true;
                    break;
                }
            }
        }
        if (!ok || found.turns.empty()) return;

        {
            std::lock_guard<std::mutex> lock(state_->session_mtx);
            state_->active_chat_id = found.id;
            state_->turns = found.turns;
        }

        std::wstring activeModel = (ctx_->config && !ctx_->config->gemini_model.empty())
            ? ctx_->config->gemini_model
            : (found.model.empty() ? L"gemini-3.5-flash-lite" : found.model);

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
            ? sanitizeModelSegment(ctx_->config->gemini_image_model, L"gemini-2.5-flash-image")
            : sanitizeModelSegment(ctx_->config->gemini_model, L"gemini-3.5-flash-lite");

        std::wstring storedText;
        if (!quote.empty()) {
            storedText.push_back(kQuoteMark);
            storedText += quote;
            storedText.push_back(kQuoteMark);
        }
        storedText += question.empty()
            ? ((rawImages.size() == 1) ? L"Analyze this image." : L"Analyze these images.")
            : question;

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

        upsertSavedSession(st, chatId, model, snapshot);

        std::wstring waitLabel = isImageGen ? L"Generating image..." : L"Thinking...";
        ctx_->show_answer_card(
            shortModelTag(model) + L" \u00B7 " + waitLabel,
            formatTranscript(snapshot, waitLabel)
        );

        auto showCardFn = ctx_->show_answer_card;
        HWND mainHwnd = ctx_->main_hwnd;

        std::thread([st, storedText, savedImages, apiKey, model, chatId, snapshot, isImageGen, showCardFn, mainHwnd]() {
            auto canPostUi = [&]() -> bool {
                return st->alive.load(std::memory_order_acquire) &&
                       showCardFn &&
                       (mainHwnd == nullptr || IsWindow(mainHwnd));
            };

            std::wstring path = L"/v1beta/models/" + model + L":generateContent";
            std::vector<std::string> headers = {
                "Content-Type: application/json",
                "x-goog-api-key: " + AppConfig::toUtf8(apiKey)
            };
            std::string body = buildRequestJson(snapshot, isImageGen);

            std::string response;
            DWORD statusCode = 0;
            std::wstring netErr;

            bool ok = HttpUtils::httpsRequest(
                L"POST",
                L"generativelanguage.googleapis.com",
                path,
                headers,
                body,
                isImageGen ? 120 : 60,
                response,
                statusCode,
                netErr
            );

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
                    showCardFn(errTitle, formatTranscript(cur, L"[Error] " + errMsg));
                }
            };

            if (!ok) {
                showError(L"Connection Error", netErr);
                return;
            }

            if (statusCode != 200) {
                std::string err = extractJsonStringField(response, "message");
                std::wstring errW = err.empty() ? (L"HTTP Error " + std::to_wstring(statusCode)) : AppConfig::fromUtf8(err);
                showError(L"API Error", errW);
                return;
            }

            ExtractedReply rep = extractGeminiReplyParts(response);
            if (rep.text.empty() && rep.inline_images.empty()) {
                showError(L"Empty Reply", L"Model returned an empty response.");
                return;
            }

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

            appendChatHistoryTxt(st, model, storedText, savedImages.size(), rep.text, generatedPaths.size());
            std::wstring ansW = AppConfig::fromUtf8(rep.text);

            bool stillActive = false;
            std::vector<ChatTurn> updated;
            {
                std::lock_guard<std::mutex> lock(st->session_mtx);
                if (st->active_chat_id == chatId) {
                    stillActive = true;
                    st->turns.push_back({ false, ansW, generatedPaths });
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
                bgCompleted.push_back({ false, ansW, generatedPaths });
                upsertSavedSession(st, chatId, model, bgCompleted);
            }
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
    }

    void onConfigReload(AppContext& ctx) override {
        ctx_ = &ctx;
        loadSessions();
    }

    void onPaletteHide() override {
        std::lock_guard<std::mutex> lock(state_->session_mtx);
        state_->turns.clear();
        state_->active_chat_id = 0;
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
            std::lock_guard<std::mutex> lock(state_->history_mtx);
            snap = state_->saved_sessions;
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
