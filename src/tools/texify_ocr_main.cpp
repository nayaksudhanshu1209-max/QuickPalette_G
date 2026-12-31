#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <gdiplus.h>
#include <io.h>
#include <fcntl.h>
#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#pragma comment(lib, "gdiplus.lib")

namespace {

std::string readFileUtf8(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f.is_open()) return {};
    auto sz = f.tellg();
    if (sz <= 0 || sz > 64 * 1024 * 1024) return {};
    f.seekg(0);
    std::string out(static_cast<size_t>(sz), '\0');
    if (!f.read(out.data(), sz)) return {};
    return out;
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int sz = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (sz <= 0) return {};
    std::string out(static_cast<size_t>(sz), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), sz, nullptr, nullptr);
    return out;
}

// ==================== MINIMAL ROBUST JSON SCANNER (FOR config.json & tokenizer.json) ====================
void skipWs(const std::string& s, size_t& pos) {
    while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) pos++;
}

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80u) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

bool readJsonString(const std::string& s, size_t& pos, std::string& out) {
    skipWs(s, pos);
    if (pos >= s.size() || s[pos] != '"') return false;
    pos++;
    out.clear();
    while (pos < s.size()) {
        char c = s[pos++];
        if (c == '"') return true;
        if (c == '\\' && pos < s.size()) {
            char e = s[pos++];
            switch (e) {
            case '"':  out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/':  out.push_back('/'); break;
            case 'b':  out.push_back('\b'); break;
            case 'f':  out.push_back('\f'); break;
            case 'n':  out.push_back('\n'); break;
            case 'r':  out.push_back('\r'); break;
            case 't':  out.push_back('\t'); break;
            case 'u':
                if (pos + 4 <= s.size()) {
                    unsigned int cp = 0;
                    sscanf_s(s.substr(pos, 4).c_str(), "%x", &cp);
                    pos += 4;
                    if (cp >= 0xD800u && cp <= 0xDBFFu && pos + 6 <= s.size() &&
                        s[pos] == '\\' && s[pos + 1] == 'u') {
                        unsigned int low = 0;
                        sscanf_s(s.substr(pos + 2, 4).c_str(), "%x", &low);
                        if (low >= 0xDC00u && low <= 0xDFFFu) {
                            pos += 6;
                            cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                        }
                    }
                    appendUtf8(out, cp);
                }
                break;
            default:
                out.push_back(e);
                break;
            }
        } else {
            out.push_back(c);
        }
    }
    return false;
}

void skipJsonVal(const std::string& s, size_t& pos) {
    skipWs(s, pos);
    if (pos >= s.size()) return;
    char c = s[pos];
    if (c == '"') {
        std::string tmp;
        readJsonString(s, pos, tmp);
    } else if (c == '{' || c == '[') {
        char open = c, close = (c == '{') ? '}' : ']';
        int depth = 0;
        bool inStr = false;
        while (pos < s.size()) {
            char ch = s[pos++];
            if (inStr) {
                if (ch == '\\' && pos < s.size()) pos++;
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
        while (pos < s.size() && s[pos] != ',' && s[pos] != '}' && s[pos] != ']' &&
               s[pos] != ' ' && s[pos] != '\n' && s[pos] != '\r' && s[pos] != '\t') {
            pos++;
        }
    }
}

bool readJsonInt64(const std::string& s, size_t& pos, int64_t& out) {
    skipWs(s, pos);
    if (pos >= s.size()) return false;
    size_t st = pos;
    if (s[pos] == '-' || s[pos] == '+') pos++;
    if (pos >= s.size() || s[pos] < '0' || s[pos] > '9') { pos = st; return false; }
    while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') pos++;
    out = std::stoll(s.substr(st, pos - st));
    return true;
}

bool readJsonDouble(const std::string& s, size_t& pos, double& out) {
    skipWs(s, pos);
    if (pos >= s.size()) return false;
    size_t st = pos;
    if (s[pos] == '-' || s[pos] == '+') pos++;
    bool any = false;
    while (pos < s.size() && ((s[pos] >= '0' && s[pos] <= '9') || s[pos] == '.' ||
           s[pos] == 'e' || s[pos] == 'E' || s[pos] == '-' || s[pos] == '+')) {
        if (s[pos] >= '0' && s[pos] <= '9') any = true;
        pos++;
    }
    if (!any) { pos = st; return false; }
    out = std::stod(s.substr(st, pos - st));
    return true;
}

bool findObjectKey(const std::string& s, size_t objStart, const std::string& target, size_t& valPos) {
    size_t pos = objStart;
    skipWs(s, pos);
    if (pos >= s.size() || s[pos] != '{') return false;
    pos++;
    while (pos < s.size()) {
        skipWs(s, pos);
        if (pos >= s.size() || s[pos] == '}') return false;
        if (s[pos] == ',') { pos++; continue; }
        std::string key;
        if (!readJsonString(s, pos, key)) return false;
        skipWs(s, pos);
        if (pos >= s.size() || s[pos] != ':') return false;
        pos++;
        skipWs(s, pos);
        if (key == target) {
            valPos = pos;
            return true;
        }
        skipJsonVal(s, pos);
    }
    return false;
}

// ==================== MODEL CONFIG & PREPROCESSOR CONFIG ====================
struct TexifyConfig {
    int img_w = 420;
    int img_h = 420;
    std::array<float, 3> mean = { 0.485f, 0.456f, 0.406f };
    std::array<float, 3> std  = { 0.229f, 0.224f, 0.225f };
    int64_t bos_id = 0;
    int64_t pad_id = 1;
    int64_t eos_id = 2;
    int64_t decoder_start_id = 0;
    int max_tokens = 384;
};

void loadConfigs(const std::filesystem::path& modelDir, TexifyConfig& cfg) {
    std::string cjson = readFileUtf8(modelDir / L"config.json");
    if (!cjson.empty()) {
        size_t vp = 0;
        if (findObjectKey(cjson, 0, "decoder_start_token_id", vp)) readJsonInt64(cjson, vp, cfg.decoder_start_id);
        if (findObjectKey(cjson, 0, "bos_token_id", vp)) readJsonInt64(cjson, vp, cfg.bos_id);
        if (findObjectKey(cjson, 0, "eos_token_id", vp)) readJsonInt64(cjson, vp, cfg.eos_id);
        if (findObjectKey(cjson, 0, "pad_token_id", vp)) readJsonInt64(cjson, vp, cfg.pad_id);
        if (findObjectKey(cjson, 0, "decoder", vp)) {
            size_t dv = 0;
            if (findObjectKey(cjson, vp, "bos_token_id", dv)) readJsonInt64(cjson, dv, cfg.bos_id);
            if (findObjectKey(cjson, vp, "eos_token_id", dv)) readJsonInt64(cjson, dv, cfg.eos_id);
            if (findObjectKey(cjson, vp, "pad_token_id", dv)) readJsonInt64(cjson, dv, cfg.pad_id);
        }
        if (cfg.decoder_start_id < 0) cfg.decoder_start_id = cfg.bos_id;
    }

    std::string pjson = readFileUtf8(modelDir / L"preprocessor_config.json");
    if (!pjson.empty()) {
        size_t vp = 0;
        if (findObjectKey(pjson, 0, "size", vp)) {
            size_t sv = 0;
            int64_t v = 0;
            if (findObjectKey(pjson, vp, "height", sv) && readJsonInt64(pjson, sv, v) && v >= 128 && v <= 1024)
                cfg.img_h = static_cast<int>(v);
            if (findObjectKey(pjson, vp, "width", sv) && readJsonInt64(pjson, sv, v) && v >= 128 && v <= 1024)
                cfg.img_w = static_cast<int>(v);
        }
        auto readVec3 = [&](const char* key, std::array<float, 3>& dst) {
            size_t p = 0;
            if (!findObjectKey(pjson, 0, key, p)) return;
            skipWs(pjson, p);
            if (p >= pjson.size() || pjson[p] != '[') return;
            p++;
            for (int k = 0; k < 3; ++k) {
                skipWs(pjson, p);
                if (p < pjson.size() && pjson[p] == ',') p++;
                double dv = 0.0;
                if (readJsonDouble(pjson, p, dv)) dst[k] = static_cast<float>(dv);
            }
        };
        readVec3("image_mean", cfg.mean);
        readVec3("image_std",  cfg.std);
    }
}

// ==================== BYTE-LEVEL BPE / SENTENCEPIECE TOKENIZER DECODER ====================
class TexifyTokenizer {
    std::unordered_map<int64_t, std::string> id_to_token_;
    std::unordered_set<int64_t> special_ids_;
    std::unordered_map<uint32_t, uint8_t> gpt2_unicode_to_byte_;
    bool is_byte_level_ = true;

    void initGpt2ByteMap() {
        std::vector<int> bs;
        for (int b = 33; b <= 126; ++b) bs.push_back(b);
        for (int b = 161; b <= 172; ++b) bs.push_back(b);
        for (int b = 174; b <= 255; ++b) bs.push_back(b);
        std::vector<int> cs = bs;
        int n = 0;
        for (int b = 0; b < 256; ++b) {
            if (std::find(bs.begin(), bs.end(), b) == bs.end()) {
                bs.push_back(b);
                cs.push_back(256 + n);
                n++;
            }
        }
        for (size_t i = 0; i < bs.size(); ++i) {
            gpt2_unicode_to_byte_[static_cast<uint32_t>(cs[i])] = static_cast<uint8_t>(bs[i]);
        }
    }

    static bool nextUtf8Codepoint(const std::string& s, size_t& pos, uint32_t& cp) {
        if (pos >= s.size()) return false;
        uint8_t c0 = static_cast<uint8_t>(s[pos]);
        if (c0 < 0x80u) { cp = c0; pos += 1; return true; }
        if ((c0 & 0xE0u) == 0xC0u && pos + 1 < s.size()) {
            cp = ((c0 & 0x1Fu) << 6) | (static_cast<uint8_t>(s[pos + 1]) & 0x3Fu);
            pos += 2;
            return true;
        }
        if ((c0 & 0xF0u) == 0xE0u && pos + 2 < s.size()) {
            cp = ((c0 & 0x0Fu) << 12) |
                 ((static_cast<uint8_t>(s[pos + 1]) & 0x3Fu) << 6) |
                 (static_cast<uint8_t>(s[pos + 2]) & 0x3Fu);
            pos += 3;
            return true;
        }
        if ((c0 & 0xF8u) == 0xF0u && pos + 3 < s.size()) {
            cp = ((c0 & 0x07u) << 18) |
                 ((static_cast<uint8_t>(s[pos + 1]) & 0x3Fu) << 12) |
                 ((static_cast<uint8_t>(s[pos + 2]) & 0x3Fu) << 6) |
                 (static_cast<uint8_t>(s[pos + 3]) & 0x3Fu);
            pos += 4;
            return true;
        }
        cp = c0;
        pos += 1;
        return true;
    }

public:
    TexifyTokenizer() { initGpt2ByteMap(); }

    bool load(const std::filesystem::path& path) {
        std::string json = readFileUtf8(path);
        if (json.empty()) return false;

        // Detect decoder type (ByteLevel vs Metaspace/WordPiece)
        size_t decPos = 0;
        if (findObjectKey(json, 0, "decoder", decPos)) {
            size_t tPos = 0;
            if (findObjectKey(json, decPos, "type", tPos)) {
                std::string dt;
                if (readJsonString(json, tPos, dt)) {
                    is_byte_level_ = (dt == "ByteLevel");
                }
            }
        }

        // Parse model.vocab
        size_t modelPos = 0;
        if (findObjectKey(json, 0, "model", modelPos)) {
            size_t vocabPos = 0;
            if (findObjectKey(json, modelPos, "vocab", vocabPos)) {
                skipWs(json, vocabPos);
                if (vocabPos < json.size() && json[vocabPos] == '{') {
                    vocabPos++;
                    while (vocabPos < json.size()) {
                        skipWs(json, vocabPos);
                        if (vocabPos >= json.size() || json[vocabPos] == '}') break;
                        if (json[vocabPos] == ',') { vocabPos++; continue; }
                        std::string tok;
                        if (!readJsonString(json, vocabPos, tok)) break;
                        skipWs(json, vocabPos);
                        if (vocabPos >= json.size() || json[vocabPos] != ':') break;
                        vocabPos++;
                        int64_t id = 0;
                        if (!readJsonInt64(json, vocabPos, id)) break;
                        id_to_token_[id] = std::move(tok);
                    }
                }
            }
        }

        // Parse added_tokens
        size_t addedPos = 0;
        if (findObjectKey(json, 0, "added_tokens", addedPos)) {
            skipWs(json, addedPos);
            if (addedPos < json.size() && json[addedPos] == '[') {
                addedPos++;
                while (addedPos < json.size()) {
                    skipWs(json, addedPos);
                    if (addedPos >= json.size() || json[addedPos] == ']') break;
                    if (json[addedPos] == ',') { addedPos++; continue; }
                    if (json[addedPos] != '{') { skipJsonVal(json, addedPos); continue; }
                    size_t objPos = addedPos;
                    size_t idP = 0, ctP = 0, spP = 0;
                    int64_t id = -1;
                    std::string content;
                    bool isSpecial = false;
                    if (findObjectKey(json, objPos, "id", idP)) readJsonInt64(json, idP, id);
                    if (findObjectKey(json, objPos, "content", ctP)) readJsonString(json, ctP, content);
                    if (findObjectKey(json, objPos, "special", spP)) {
                        skipWs(json, spP);
                        isSpecial = (json.compare(spP, 4, "true") == 0);
                    }
                    if (id >= 0) {
                        id_to_token_[id] = content;
                        if (isSpecial) special_ids_.insert(id);
                    }
                    skipJsonVal(json, addedPos);
                }
            }
        }

        return !id_to_token_.empty();
    }

    std::string decode(const std::vector<int64_t>& ids) const {
        std::string raw;
        for (int64_t id : ids) {
            if (special_ids_.count(id) > 0) continue;
            auto it = id_to_token_.find(id);
            if (it == id_to_token_.end()) continue;
            const std::string& t = it->second;
            if (t == "<s>" || t == "</s>" || t == "<pad>" || t == "<unk>") continue;
            raw += t;
        }

        if (is_byte_level_) {
            std::string bytes;
            bytes.reserve(raw.size());
            size_t pos = 0;
            uint32_t cp = 0;
            while (nextUtf8Codepoint(raw, pos, cp)) {
                auto bit = gpt2_unicode_to_byte_.find(cp);
                if (bit != gpt2_unicode_to_byte_.end()) {
                    bytes.push_back(static_cast<char>(bit->second));
                } else {
                    appendUtf8(bytes, cp);
                }
            }
            return bytes;
        }

        // Metaspace / SentencePiece fallback: replace U+2581 (E2 96 81) with space
        std::string out;
        out.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); ) {
            if (i + 2 < raw.size() &&
                static_cast<uint8_t>(raw[i]) == 0xE2u &&
                static_cast<uint8_t>(raw[i + 1]) == 0x96u &&
                static_cast<uint8_t>(raw[i + 2]) == 0x81u) {
                out.push_back(' ');
                i += 3;
            } else {
                out.push_back(raw[i++]);
            }
        }
        return out;
    }
};

// ==================== GDI+ IMAGE PREPROCESSOR (420x420 + DARK-MODE AUTO-INVERT) ====================
bool preprocessImage(const std::wstring& imgPath, const TexifyConfig& cfg, std::vector<float>& outNchw) {
    std::unique_ptr<Gdiplus::Bitmap> src(Gdiplus::Bitmap::FromFile(imgPath.c_str(), FALSE));
    if (!src || src->GetLastStatus() != Gdiplus::Ok) return false;
    const int sw = static_cast<int>(src->GetWidth());
    const int sh = static_cast<int>(src->GetHeight());
    if (sw <= 0 || sh <= 0) return false;

    const int tw = cfg.img_w;
    const int th = cfg.img_h;
    float scale = std::min(static_cast<float>(tw) / static_cast<float>(sw),
                           static_cast<float>(th) / static_cast<float>(sh));
    int rw = std::max(1, std::min(tw, static_cast<int>(std::round(sw * scale))));
    int rh = std::max(1, std::min(th, static_cast<int>(std::round(sh * scale))));
    int ox = (tw - rw) / 2;
    int oy = (th - rh) / 2;

    // Inspect source border luminance to detect dark-mode screenshots (Texify expects dark text on white)
    double borderLumaSum = 0.0;
    int borderSamples = 0;
    const int stepX = std::max(1, sw / 24);
    const int stepY = std::max(1, sh / 24);
    auto samplePx = [&](int px, int py) {
        Gdiplus::Color col;
        if (src->GetPixel(px, py, &col) == Gdiplus::Ok) {
            double a = col.GetA() / 255.0;
            double r = col.GetR() * a + 255.0 * (1.0 - a);
            double g = col.GetG() * a + 255.0 * (1.0 - a);
            double b = col.GetB() * a + 255.0 * (1.0 - a);
            borderLumaSum += (0.299 * r + 0.587 * g + 0.114 * b);
            borderSamples++;
        }
    };
    for (int x = 0; x < sw; x += stepX) { samplePx(x, 0); samplePx(x, sh - 1); }
    for (int y = 0; y < sh; y += stepY) { samplePx(0, y); samplePx(sw - 1, y); }
    bool invertDarkMode = (borderSamples > 0 && (borderLumaSum / borderSamples) < 110.0);

    // Fast tight-crop of uniform outer margins so equations fill the 420x420 budget cleanly
    int cropL = 0, cropT = 0, cropR = sw, cropB = sh;
    if (sw > 48 && sh > 48) {
        Gdiplus::Color refC;
        src->GetPixel(0, 0, &refC);
        int rLuma = static_cast<int>((refC.GetR() * 299 + refC.GetG() * 587 + refC.GetB() * 114) / 1000);
        int minX = sw, maxX = -1, minY = sh, maxY = -1;
        int sStep = std::max(1, std::min(sw, sh) / 96);
        for (int y = 0; y < sh; y += sStep) {
            for (int x = 0; x < sw; x += sStep) {
                Gdiplus::Color c;
                if (src->GetPixel(x, y, &c) == Gdiplus::Ok) {
                    int l = static_cast<int>((c.GetR() * 299 + c.GetG() * 587 + c.GetB() * 114) / 1000);
                    if (std::abs(l - rLuma) > 22) {
                        if (x < minX) minX = x;
                        if (x > maxX) maxX = x;
                        if (y < minY) minY = y;
                        if (y > maxY) maxY = y;
                    }
                }
            }
        }
        if (maxX > minX + 12 && maxY > minY + 12) {
            int pad = std::max(8, sStep * 2);
            cropL = std::max(0, minX - pad);
            cropT = std::max(0, minY - pad);
            cropR = std::min(sw, maxX + pad);
            cropB = std::min(sh, maxY + pad);
        }
    }
    int cw = std::max(1, cropR - cropL);
    int ch = std::max(1, cropB - cropT);
    double cropScale = std::min(static_cast<double>(tw) / static_cast<double>(cw),
                                static_cast<double>(th) / static_cast<double>(ch));
    int crw = std::max(1, static_cast<int>(std::round(cw * cropScale)));
    int crh = std::max(1, static_cast<int>(std::round(ch * cropScale)));
    int cox = (tw - crw) / 2;
    int coy = (th - crh) / 2;
    (void)ox; (void)oy; (void)rw; (void)rh;

    Gdiplus::Bitmap canvas(tw, th, PixelFormat32bppARGB);
    if (canvas.GetLastStatus() != Gdiplus::Ok) return false;
    {
        Gdiplus::Graphics g(&canvas);
        g.Clear(invertDarkMode ? Gdiplus::Color(255, 18, 18, 22) : Gdiplus::Color(255, 255, 255, 255));
        g.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
        g.DrawImage(src.get(), Gdiplus::Rect(cox, coy, crw, crh), cropL, cropT, cw, ch, Gdiplus::UnitPixel);
    }

    Gdiplus::Rect lockRc(0, 0, tw, th);
    Gdiplus::BitmapData bd{};
    if (canvas.LockBits(&lockRc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) {
        return false;
    }

    const size_t planeSz = static_cast<size_t>(tw) * static_cast<size_t>(th);
    outNchw.assign(planeSz * 3u, 0.0f);

    const uint8_t* base = static_cast<const uint8_t*>(bd.Scan0);
    for (int y = 0; y < th; ++y) {
        const uint8_t* row = base + y * bd.Stride;
        for (int x = 0; x < tw; ++x) {
            uint8_t b = row[x * 4 + 0];
            uint8_t g = row[x * 4 + 1];
            uint8_t r = row[x * 4 + 2];
            if (invertDarkMode) {
                r = static_cast<uint8_t>(255u - r);
                g = static_cast<uint8_t>(255u - g);
                b = static_cast<uint8_t>(255u - b);
            }
            size_t idx = static_cast<size_t>(y) * static_cast<size_t>(tw) + static_cast<size_t>(x);
            outNchw[0 * planeSz + idx] = (static_cast<float>(r) / 255.0f - cfg.mean[0]) / cfg.std[0];
            outNchw[1 * planeSz + idx] = (static_cast<float>(g) / 255.0f - cfg.mean[1]) / cfg.std[1];
            outNchw[2 * planeSz + idx] = (static_cast<float>(b) / 255.0f - cfg.mean[2]) / cfg.std[2];
        }
    }
    canvas.UnlockBits(&bd);
    return true;
}

std::string trimUtf8(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// ==================== MERGED DECODER KV-CACHE INFERENCE ====================
bool runTexifyInference(const std::filesystem::path& modelDir,
                        const std::wstring& imagePath,
                        int maxTokensOverride,
                        std::string& outText,
                        std::string& outErr) {
    TexifyConfig cfg;
    loadConfigs(modelDir, cfg);
    if (maxTokensOverride > 16 && maxTokensOverride <= 1024) {
        cfg.max_tokens = maxTokensOverride;
    }

    TexifyTokenizer tok;
    if (!tok.load(modelDir / L"tokenizer.json")) {
        outErr = "Failed to load tokenizer.json";
        return false;
    }

    std::vector<float> pixelValues;
    if (!preprocessImage(imagePath, cfg, pixelValues)) {
        outErr = "Failed to decode or preprocess input image";
        return false;
    }

    std::filesystem::path encPath = modelDir / L"encoder_model.onnx";
    std::filesystem::path decPath = modelDir / L"decoder_model_merged.onnx";
    if (!std::filesystem::exists(encPath) || !std::filesystem::exists(decPath)) {
        outErr = "Missing encoder_model.onnx or decoder_model_merged.onnx";
        return false;
    }

    Ort::Env env(ORT_LOGGING_LEVEL_ERROR, "qp_texify_ocr");
    Ort::SessionOptions opts;
    // Leave half of logical cores free for Windows DWM/UI and disable ORT thread-pool busy-spinning
    // so the desktop never lags or freezes while OCR runs.
    unsigned int totalCores = std::thread::hardware_concurrency();
    unsigned int intraThreads = (totalCores <= 2u) ? 1u : std::min(4u, std::max(2u, totalCores / 2u));
    opts.SetIntraOpNumThreads(static_cast<int>(intraThreads));
    opts.SetInterOpNumThreads(1);
    opts.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
    // ORT_ENABLE_BASIC skips multi-second graph rewrites on every one-shot launch while keeping fast int8 kernels!
    opts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_BASIC);
    opts.AddConfigEntry("session.intra_op.allow_spinning", "0");
    opts.AddConfigEntry("session.inter_op.allow_spinning", "0");

    Ort::AllocatorWithDefaultOptions alloc;
    Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

    // 1. Run Vision Encoder in a tight scope and DESTROY encSess BEFORE loading decSess!
    //    This cuts peak memory usage almost in half and prevents Windows pagefile thrashing.
    std::vector<int64_t> encOutShape;
    std::vector<float> encHiddenBuf;
    {
        Ort::Session encSess(env, encPath.c_str(), opts);
        auto encInNameAlloc  = encSess.GetInputNameAllocated(0, alloc);
        auto encOutNameAlloc = encSess.GetOutputNameAllocated(0, alloc);
        const char* encInNames[]  = { encInNameAlloc.get() };
        const char* encOutNames[] = { encOutNameAlloc.get() };

        std::array<int64_t, 4> encInShape = { 1, 3, cfg.img_h, cfg.img_w };
        Ort::Value encInTensor = Ort::Value::CreateTensor<float>(
            memInfo, pixelValues.data(), pixelValues.size(), encInShape.data(), encInShape.size()
        );

        auto encOuts = encSess.Run(Ort::RunOptions{ nullptr }, encInNames, &encInTensor, 1, encOutNames, 1);
        if (encOuts.empty()) {
            outErr = "Encoder returned empty output";
            return false;
        }

        auto encOutInfo = encOuts[0].GetTensorTypeAndShapeInfo();
        encOutShape = encOutInfo.GetShape();
        size_t encOutCount = encOutInfo.GetElementCount();
        const float* encOutPtr = encOuts[0].GetTensorData<float>();
        encHiddenBuf.assign(encOutPtr, encOutPtr + encOutCount);
    }
    // Free pixelValues immediately once encoder completes
    std::vector<float>().swap(pixelValues);

    // 2. Load Merged Decoder AFTER encoder memory is fully released
    Ort::Session decSess(env, decPath.c_str(), opts);

    size_t decInCount = decSess.GetInputCount();
    size_t decOutCount = decSess.GetOutputCount();

    std::vector<std::string> decInNamesStr(decInCount);
    std::vector<const char*> decInNames(decInCount);
    std::vector<std::vector<int64_t>> decInShapes(decInCount);
    std::vector<ONNXTensorElementDataType> decInTypes(decInCount);

    for (size_t i = 0; i < decInCount; ++i) {
        decInNamesStr[i] = decSess.GetInputNameAllocated(i, alloc).get();
        decInNames[i] = decInNamesStr[i].c_str();
        auto ti = decSess.GetInputTypeInfo(i).GetTensorTypeAndShapeInfo();
        decInShapes[i] = ti.GetShape();
        decInTypes[i] = ti.GetElementType();
    }

    std::vector<std::string> decOutNamesStr(decOutCount);
    std::vector<const char*> decOutNames(decOutCount);
    int logitsOutIdx = 0;
    std::unordered_map<std::string, size_t> outNameToIdx;
    for (size_t i = 0; i < decOutCount; ++i) {
        decOutNamesStr[i] = decSess.GetOutputNameAllocated(i, alloc).get();
        decOutNames[i] = decOutNamesStr[i].c_str();
        outNameToIdx[decOutNamesStr[i]] = i;
        if (decOutNamesStr[i] == "logits") logitsOutIdx = static_cast<int>(i);
    }

    // Map each past_key_values.* input to its corresponding present.* output
    std::vector<int> pastToPresentOut(decInCount, -1);
    std::vector<bool> isEncoderCacheIn(decInCount, false);
    for (size_t i = 0; i < decInCount; ++i) {
        const std::string& nm = decInNamesStr[i];
        if (nm.rfind("past_key_values.", 0) == 0) {
            std::string presName = "present." + nm.substr(16);
            auto it = outNameToIdx.find(presName);
            if (it != outNameToIdx.end()) pastToPresentOut[i] = static_cast<int>(it->second);
            if (nm.find(".encoder.") != std::string::npos) isEncoderCacheIn[i] = true;
        }
    }

    // Zero-copy Ort::Value KV-cache ownership (eliminates 24+ std::vector<float> copies per token!)
    std::vector<Ort::Value> kvValues;
    kvValues.reserve(decInCount);
    std::vector<bool> kvReady(decInCount, false);
    float dummyZero = 0.0f;

    for (size_t i = 0; i < decInCount; ++i) {
        if (pastToPresentOut[i] < 0) {
            kvValues.emplace_back(nullptr);
            continue;
        }
        std::vector<int64_t> sh = decInShapes[i];
        if (sh.size() == 4) {
            sh[0] = 1;
            if (sh[1] <= 0) sh[1] = 16;
            sh[2] = 0; // sequence length = 0 on first pass
            if (sh[3] <= 0) sh[3] = 64;
        } else {
            sh = { 1, 16, 0, 64 };
        }
        kvValues.push_back(Ort::Value::CreateTensor<float>(memInfo, &dummyZero, 0, sh.data(), sh.size()));
    }

    // Pre-create static encoder_hidden_states view once (reused across all steps)
    Ort::Value encHiddenTensor = Ort::Value::CreateTensor<float>(
        memInfo, encHiddenBuf.data(), encHiddenBuf.size(), encOutShape.data(), encOutShape.size()
    );
    int64_t dummyMaskOne = 1;
    std::array<int64_t, 2> maskShape = { 1, 1 };
    Ort::Value dummyMaskTensor = Ort::Value::CreateTensor<int64_t>(
        memInfo, &dummyMaskOne, 1, maskShape.data(), maskShape.size()
    );

    // 3. Greedy autoregressive decode loop with zero-copy KV-cache & tight repetition guard
    std::vector<int64_t> generated;
    generated.reserve(static_cast<size_t>(cfg.max_tokens) + 2u);
    int64_t curToken = cfg.decoder_start_id;
    generated.push_back(curToken);

    std::array<int64_t, 2> idsShape = { 1, 1 };
    std::array<int64_t, 1> boolShape = { 1 };
    Ort::RunOptions runOpts;

    std::vector<const OrtValue*> decInputPtrs(decInCount, nullptr);

    for (int step = 0; step < cfg.max_tokens; ++step) {
        bool useCacheVal = (step > 0);
        int64_t stepTokenVal = curToken;

        Ort::Value idsTensor = Ort::Value::CreateTensor<int64_t>(
            memInfo, &stepTokenVal, 1, idsShape.data(), idsShape.size()
        );
        Ort::Value cacheBranchTensor = Ort::Value::CreateTensor<bool>(
            memInfo, &useCacheVal, 1, boolShape.data(), boolShape.size()
        );

        for (size_t i = 0; i < decInCount; ++i) {
            const std::string& nm = decInNamesStr[i];
            if (nm == "input_ids") {
                decInputPtrs[i] = idsTensor;
            } else if (nm == "encoder_hidden_states") {
                decInputPtrs[i] = encHiddenTensor;
            } else if (nm == "use_cache_branch") {
                decInputPtrs[i] = cacheBranchTensor;
            } else if (pastToPresentOut[i] >= 0) {
                decInputPtrs[i] = kvValues[i];
            } else {
                decInputPtrs[i] = dummyMaskTensor;
            }
        }

        std::vector<OrtValue*> rawOuts(decOutCount, nullptr);
        Ort::ThrowOnError(Ort::GetApi().Run(
            decSess, runOpts,
            decInNames.data(), decInputPtrs.data(), decInCount,
            decOutNames.data(), decOutCount, rawOuts.data()
        ));

        std::vector<Ort::Value> decOuts;
        decOuts.reserve(decOutCount);
        for (size_t i = 0; i < decOutCount; ++i) {
            decOuts.emplace_back(rawOuts[i]);
        }

        // Argmax over last position logits: shape [1, seq, vocab]
        auto lInfo = decOuts[logitsOutIdx].GetTensorTypeAndShapeInfo();
        auto lShape = lInfo.GetShape();
        const float* lData = decOuts[logitsOutIdx].GetTensorData<float>();
        int64_t vocabSize = lShape.empty() ? 0 : lShape.back();
        if (vocabSize <= 0) break;
        size_t offset = (lInfo.GetElementCount() >= static_cast<size_t>(vocabSize))
            ? (lInfo.GetElementCount() - static_cast<size_t>(vocabSize)) : 0;

        int64_t bestId = 0;
        float bestVal = lData[offset];
        for (int64_t v = 1; v < vocabSize; ++v) {
            float val = lData[offset + static_cast<size_t>(v)];
            if (val > bestVal) {
                bestVal = val;
                bestId = v;
            }
        }

        if (bestId == cfg.eos_id || bestId == cfg.pad_id) break;
        generated.push_back(bestId);
        curToken = bestId;

        // Guard against degenerate infinite token loops (1-gram, 2-gram, 3-gram)
        if (generated.size() >= 14) {
            size_t n = generated.size();
            bool stuck1 = true;
            for (size_t k = 1; k < 10; ++k) if (generated[n - 1 - k] != generated[n - 1]) { stuck1 = false; break; }
            bool stuck2 = (generated[n - 1] == generated[n - 3] && generated[n - 2] == generated[n - 4] &&
                           generated[n - 3] == generated[n - 5] && generated[n - 4] == generated[n - 6] &&
                           generated[n - 5] == generated[n - 7] && generated[n - 6] == generated[n - 8]);
            bool stuck3 = (n >= 12 &&
                           generated[n - 1] == generated[n - 4] && generated[n - 2] == generated[n - 5] && generated[n - 3] == generated[n - 6] &&
                           generated[n - 4] == generated[n - 7] && generated[n - 5] == generated[n - 8] && generated[n - 6] == generated[n - 9]);
            if (stuck1 || stuck2 || stuck3) break;
        }

        // Zero-copy move of present KV tensors directly into next step's past KV slots!
        for (size_t i = 0; i < decInCount; ++i) {
            int outIdx = pastToPresentOut[i];
            if (outIdx < 0) continue;
            if (isEncoderCacheIn[i] && step > 0 && kvReady[i]) continue;
            auto pInfo = decOuts[outIdx].GetTensorTypeAndShapeInfo();
            if (pInfo.GetElementCount() == 0) continue;
            kvValues[i] = std::move(decOuts[outIdx]);
            kvReady[i] = true;
        }
    }

    outText = trimUtf8(tok.decode(generated));
    return true;
}

} // namespace

int wmain(int argc, wchar_t* argv[]) {
    _setmode(_fileno(stdout), _O_BINARY);
    // Keep foreground desktop & apps responsive during OCR by lowering thread & memory priority
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    MEMORY_PRIORITY_INFORMATION memPrio{};
    memPrio.MemoryPriority = MEMORY_PRIORITY_BELOW_NORMAL;
    SetProcessInformation(GetCurrentProcess(), ProcessMemoryPriority, &memPrio, sizeof(memPrio));

    std::wstring modelDirStr;
    std::wstring imagePathStr;
    int maxTokens = 256;

    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--model-dir" && i + 1 < argc) {
            modelDirStr = argv[++i];
        } else if (a == L"--image" && i + 1 < argc) {
            imagePathStr = argv[++i];
        } else if (a == L"--max-tokens" && i + 1 < argc) {
            maxTokens = _wtoi(argv[++i]);
        } else if (imagePathStr.empty()) {
            imagePathStr = a;
        }
    }

    if (modelDirStr.empty() || imagePathStr.empty()) {
        std::cerr << "Usage: qp_texify_ocr.exe --model-dir <dir> --image <path> [--max-tokens 384]\n";
        return 2;
    }

    Gdiplus::GdiplusStartupInput gdiIn;
    ULONG_PTR gdiTok = 0;
    if (Gdiplus::GdiplusStartup(&gdiTok, &gdiIn, nullptr) != Gdiplus::Ok) {
        std::cerr << "GDI+ init failed\n";
        return 3;
    }

    std::string text, err;
    bool ok = false;
    try {
        ok = runTexifyInference(std::filesystem::path(modelDirStr), imagePathStr, maxTokens, text, err);
    } catch (const Ort::Exception& ex) {
        err = std::string("ONNX Runtime error: ") + ex.what();
        ok = false;
    } catch (const std::exception& ex) {
        err = std::string("OCR exception: ") + ex.what();
        ok = false;
    }

    Gdiplus::GdiplusShutdown(gdiTok);

    if (!ok) {
        std::cerr << (err.empty() ? "Texify OCR failed" : err) << "\n";
        return 1;
    }

    if (!text.empty()) {
        fwrite(text.data(), 1, text.size(), stdout);
        fflush(stdout);
    }
    return 0;
}
