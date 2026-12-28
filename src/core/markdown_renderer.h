#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <d2d1.h>
#include <dwrite.h>
#include <ole2.h>
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <mutex>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <filesystem>
#include <utility>
#include "config.h"
#include "math_typesetter.h"

namespace QpMarkdown {

    inline constexpr wchar_t kImgMark   = 0x1C;
    inline constexpr wchar_t kQuoteMark = 0x1D;
    inline constexpr wchar_t kTurnMark  = 0x1E;
    inline constexpr wchar_t kFieldMark = 0x1F;

    inline float spacingFactor(int lineSpacing) {
        if (lineSpacing == 0) return 1.28f;
        if (lineSpacing == 2) return 1.62f;
        return 1.44f;
    }

    inline COLORREF blendColor(COLORREF base, COLORREF target, int alpha255) {
        int a = std::clamp(alpha255, 0, 255);
        int inv = 255 - a;
        int r = (GetRValue(base) * inv + GetRValue(target) * a + 127) / 255;
        int g = (GetGValue(base) * inv + GetGValue(target) * a + 127) / 255;
        int b = (GetBValue(base) * inv + GetBValue(target) * a + 127) / 255;
        return RGB(r, g, b);
    }

    inline Gdiplus::Color toGdipColor(COLORREF c, BYTE a = 255) {
        return Gdiplus::Color(a, GetRValue(c), GetGValue(c), GetBValue(c));
    }

    inline void addTopRoundedPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
        if (w <= 0.5f || h <= 0.5f) return;
        if (r <= 0.5f) {
            path.AddRectangle(Gdiplus::RectF(x, y, w, h));
            return;
        }
        float rad = (std::min)(r, (std::min)(w * 0.5f, h));
        float d = rad * 2.0f;
        path.AddArc(x, y, d, d, 180.0f, 90.0f);
        path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
        path.AddLine(x + w, y + h, x, y + h);
        path.CloseFigure();
    }

    inline void addRoundedPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
        if (w <= 0.5f || h <= 0.5f) return;
        if (r <= 0.5f) {
            path.AddRectangle(Gdiplus::RectF(x, y, w, h));
            return;
        }
        float d = (std::min)(r * 2.0f, (std::min)(w, h));
        path.AddArc(x, y, d, d, 180.0f, 90.0f);
        path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
        path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
        path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
        path.CloseFigure();
    }

    // ==================== NON-LOCKING CACHED IMAGE LOADER ====================
    namespace Detail {
        struct CachedThumb {
            std::unique_ptr<Gdiplus::Bitmap> bmp;
            int src_w = 0;
            int src_h = 0;
            uint64_t stamp = 0;
        };

        class ImageCache {
            std::mutex mtx_;
            std::unordered_map<std::wstring, CachedThumb> map_;
            uint64_t seq_ = 0;

            static std::unique_ptr<Gdiplus::Bitmap> loadBitmapNoLock(const std::wstring& path) {
                std::filesystem::path fp(path);
                std::ifstream f(fp, std::ios::binary | std::ios::ate);
                if (!f.is_open()) return nullptr;
                auto sz = f.tellg();
                if (sz <= 0 || sz > 32 * 1024 * 1024) return nullptr;
                f.seekg(0);

                HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, static_cast<SIZE_T>(sz));
                if (!hMem) return nullptr;
                void* ptr = GlobalLock(hMem);
                if (!ptr) { GlobalFree(hMem); return nullptr; }
                bool ok = static_cast<bool>(f.read(reinterpret_cast<char*>(ptr), sz));
                GlobalUnlock(hMem);
                if (!ok) { GlobalFree(hMem); return nullptr; }

                IStream* stream = nullptr;
                if (FAILED(CreateStreamOnHGlobal(hMem, TRUE, &stream)) || !stream) {
                    GlobalFree(hMem);
                    return nullptr;
                }
                std::unique_ptr<Gdiplus::Bitmap> raw{ Gdiplus::Bitmap::FromStream(stream) };
                stream->Release();
                if (!raw || raw->GetLastStatus() != Gdiplus::Ok || raw->GetWidth() == 0 || raw->GetHeight() == 0) {
                    return nullptr;
                }
                return raw;
            }

        public:
            static ImageCache& instance() {
                static ImageCache* inst = new ImageCache();
                return *inst;
            }

            bool getBitmapAndDims(const std::wstring& path, int maxW, int maxH,
                                  Gdiplus::Bitmap*& outBmp, int& outSrcW, int& outSrcH) {
                if (path.empty()) return false;
                std::wstring key = path + L"|" + std::to_wstring(maxW) + L"x" + std::to_wstring(maxH);
                {
                    std::lock_guard<std::mutex> lock(mtx_);
                    auto it = map_.find(key);
                    if (it != map_.end()) {
                        it->second.stamp = ++seq_;
                        outBmp = it->second.bmp.get();
                        outSrcW = it->second.src_w;
                        outSrcH = it->second.src_h;
                        return outBmp != nullptr;
                    }
                }

                auto raw = loadBitmapNoLock(path);
                if (!raw) return false;
                int sw = static_cast<int>(raw->GetWidth());
                int sh = static_cast<int>(raw->GetHeight());
                int tw = sw, th = sh;
                if (maxW > 0 && maxH > 0 && (sw > maxW || sh > maxH)) {
                    float scale = (std::min)(static_cast<float>(maxW) / sw, static_cast<float>(maxH) / sh);
                    tw = (std::max)(1, static_cast<int>(std::round(sw * scale)));
                    th = (std::max)(1, static_cast<int>(std::round(sh * scale)));
                }

                auto scaled = std::make_unique<Gdiplus::Bitmap>(tw, th, PixelFormat32bppPARGB);
                if (scaled->GetLastStatus() != Gdiplus::Ok) return false;
                {
                    Gdiplus::Graphics sg(scaled.get());
                    sg.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                    sg.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
                    sg.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
                    sg.DrawImage(raw.get(), 0, 0, tw, th);
                }

                std::lock_guard<std::mutex> lock(mtx_);
                if (map_.size() >= 48) {
                    auto oldest = map_.begin();
                    for (auto it = map_.begin(); it != map_.end(); ++it) {
                        if (it->second.stamp < oldest->second.stamp) oldest = it;
                    }
                    if (oldest != map_.end()) map_.erase(oldest);
                }
                CachedThumb entry;
                entry.bmp = std::move(scaled);
                entry.src_w = sw;
                entry.src_h = sh;
                entry.stamp = ++seq_;
                auto [it, ins] = map_.emplace(key, std::move(entry));
                outBmp = it->second.bmp.get();
                outSrcW = it->second.src_w;
                outSrcH = it->second.src_h;
                return outBmp != nullptr;
            }
        };

        // ==================== UNICODE SANITIZER (PREVENTS GDI TOFU BOXES) ====================
        inline std::wstring normalizeUnicodeForGdi(const std::wstring& s) {
            std::wstring out;
            out.reserve(s.size());
            for (wchar_t c : s) {
                switch (c) {
                case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2212:
                    out.push_back(L'-'); break;
                case 0x2014: case 0x2015:
                    out += L" - "; break;
                case 0x00A0: case 0x2000: case 0x2001: case 0x2002: case 0x2003:
                case 0x2004: case 0x2005: case 0x2006: case 0x2007: case 0x2008:
                case 0x2009: case 0x200A: case 0x202F: case 0x205F: case 0x3000:
                    out.push_back(L' '); break;
                case 0x200B: case 0x200C: case 0x2060: case 0xFEFF:
                    break; // Zero-width invisible chars (preserve U+200D ZWJ for compound emojis)
                case 0x2018: case 0x2019: case 0x201A: case 0x2032:
                    out.push_back(L'\''); break;
                case 0x201C: case 0x201D: case 0x201E: case 0x2033:
                    out.push_back(L'"'); break;
                case 0x2026:
                    out += L"..."; break;
                default:
                    out.push_back(c); break;
                }
            }
            return out;
        }

        // ==================== LATEX MATH & CHEMISTRY UNICODE PRETTY-PRINTER ====================
        // Only uses codepoints guaranteed in Cambria Math / Segoe UI (zero missing-glyph tofu boxes!)
        inline std::wstring flattenScriptDigitsToAscii(const std::wstring& s) {
            std::wstring out;
            out.reserve(s.size());
            for (wchar_t c : s) {
                switch (c) {
                case 0x2070: case 0x2080: out.push_back(L'0'); break;
                case 0x00B9: case 0x2081: out.push_back(L'1'); break;
                case 0x00B2: case 0x2082: out.push_back(L'2'); break;
                case 0x00B3: case 0x2083: out.push_back(L'3'); break;
                case 0x2074: case 0x2084: out.push_back(L'4'); break;
                case 0x2075: case 0x2085: out.push_back(L'5'); break;
                case 0x2076: case 0x2086: out.push_back(L'6'); break;
                case 0x2077: case 0x2087: out.push_back(L'7'); break;
                case 0x2078: case 0x2088: out.push_back(L'8'); break;
                case 0x2079: case 0x2089: out.push_back(L'9'); break;
                case 0x207A: case 0x208A: out.push_back(L'+'); break;
                case 0x207B: case 0x208B: out.push_back(L'-'); break;
                case 0x207C: case 0x208C: out.push_back(L'='); break;
                case 0x207D: case 0x208D: out.push_back(L'('); break;
                case 0x207E: case 0x208E: out.push_back(L')'); break;
                case 0x207F: out.push_back(L'n'); break;
                default: out.push_back(c); break;
                }
            }
            return out;
        }

        inline std::wstring toSuperscript(const std::wstring& s) {
            if (s.empty()) return L"";
            std::wstring out;
            for (wchar_t c : s) {
                switch (c) {
                case L'0': out += L"\u2070"; break;
                case L'1': out += L"\u00B9"; break;
                case L'2': out += L"\u00B2"; break;
                case L'3': out += L"\u00B3"; break;
                case L'4': out += L"\u2074"; break;
                case L'5': out += L"\u2075"; break;
                case L'6': out += L"\u2076"; break;
                case L'7': out += L"\u2077"; break;
                case L'8': out += L"\u2078"; break;
                case L'9': out += L"\u2079"; break;
                case L'+': out += L"\u207A"; break;
                case L'-': out += L"\u207B"; break;
                case L'=': out += L"\u207C"; break;
                case L'(': out += L"\u207D"; break;
                case L')': out += L"\u207E"; break;
                case L'n': out += L"\u207F"; break;
                default: {
                    std::wstring flat = flattenScriptDigitsToAscii(s);
                    return (flat.size() > 1) ? (L"^(" + flat + L")") : (L"^" + flat);
                }
                }
            }
            return out;
        }

        inline std::wstring toSubscript(const std::wstring& s) {
            if (s.empty()) return L"";
            std::wstring out;
            for (wchar_t c : s) {
                switch (c) {
                case L'0': out += L"\u2080"; break;
                case L'1': out += L"\u2081"; break;
                case L'2': out += L"\u2082"; break;
                case L'3': out += L"\u2083"; break;
                case L'4': out += L"\u2084"; break;
                case L'5': out += L"\u2085"; break;
                case L'6': out += L"\u2086"; break;
                case L'7': out += L"\u2087"; break;
                case L'8': out += L"\u2088"; break;
                case L'9': out += L"\u2089"; break;
                case L'+': out += L"\u208A"; break;
                case L'-': out += L"\u208B"; break;
                case L'=': out += L"\u208C"; break;
                case L'(': out += L"\u208D"; break;
                case L')': out += L"\u208E"; break;
                default: {
                    std::wstring flat = flattenScriptDigitsToAscii(s);
                    return (flat.size() > 1) ? (L"_(" + flat + L")") : (L"_" + flat);
                }
                }
            }
            return out;
        }

        inline std::wstring readBracedGroup(const std::wstring& s, size_t& pos) {
            while (pos < s.size() && s[pos] == L' ') pos++;
            if (pos >= s.size()) return L"";
            if (s[pos] != L'{') {
                // Handle single command token like \gamma in \frac{R}{\gamma} or single char like 1 in \frac13
                if (s[pos] == L'\\' && pos + 1 < s.size() && iswalpha(s[pos + 1])) {
                    size_t st = pos++;
                    while (pos < s.size() && iswalpha(s[pos])) pos++;
                    return s.substr(st, pos - st);
                }
                std::wstring single(1, s[pos++]);
                return single;
            }
            pos++;
            int depth = 1;
            size_t start = pos;
            while (pos < s.size() && depth > 0) {
                if (s[pos] == L'{') depth++;
                else if (s[pos] == L'}') depth--;
                if (depth > 0) pos++;
            }
            std::wstring inner = s.substr(start, pos - start);
            if (pos < s.size() && s[pos] == L'}') pos++;
            return inner;
        }

        inline std::wstring formatLatexExpr(const std::wstring& rawIn) {
            static const std::unordered_map<std::wstring, std::wstring> kSyms = {
                {L"alpha", L"\u03B1"}, {L"beta", L"\u03B2"}, {L"gamma", L"\u03B3"}, {L"delta", L"\u03B4"},
                {L"epsilon", L"\u03B5"}, {L"varepsilon", L"\u03B5"}, {L"zeta", L"\u03B6"}, {L"eta", L"\u03B7"},
                {L"theta", L"\u03B8"}, {L"vartheta", L"\u03B8"}, {L"iota", L"\u03B9"}, {L"kappa", L"\u03BA"},
                {L"lambda", L"\u03BB"}, {L"mu", L"\u03BC"}, {L"nu", L"\u03BD"}, {L"xi", L"\u03BE"},
                {L"pi", L"\u03C0"}, {L"varpi", L"\u03C0"}, {L"rho", L"\u03C1"}, {L"varrho", L"\u03C1"},
                {L"sigma", L"\u03C3"}, {L"varsigma", L"\u03C3"}, {L"tau", L"\u03C4"}, {L"upsilon", L"\u03C5"},
                {L"phi", L"\u03C6"}, {L"varphi", L"\u03C6"}, {L"chi", L"\u03C7"}, {L"psi", L"\u03C8"},
                {L"omega", L"\u03C9"},
                {L"Gamma", L"\u0393"}, {L"Delta", L"\u0394"}, {L"Theta", L"\u0398"}, {L"Lambda", L"\u039B"},
                {L"Xi", L"\u039E"}, {L"Pi", L"\u03A0"}, {L"Sigma", L"\u03A3"}, {L"Upsilon", L"\u03A5"},
                {L"Phi", L"\u03A6"}, {L"Psi", L"\u03A8"}, {L"Omega", L"\u03A9"},
                {L"times", L"\u00D7"}, {L"cdot", L"\u00B7"}, {L"cdotp", L"\u00B7"}, {L"bullet", L"\u2022"},
                {L"div", L"\u00F7"}, {L"pm", L"\u00B1"}, {L"mp", L"\u2213"}, {L"ast", L"*"}, {L"star", L"\u2605"},
                {L"oplus", L"\u2295"}, {L"otimes", L"\u2297"}, {L"odot", L"\u2299"},
                {L"le", L"\u2264"}, {L"leq", L"\u2264"}, {L"leqslant", L"\u2264"},
                {L"ge", L"\u2265"}, {L"geq", L"\u2265"}, {L"geqslant", L"\u2265"},
                {L"ne", L"\u2260"}, {L"neq", L"\u2260"}, {L"ll", L"\u226A"}, {L"gg", L"\u226B"},
                {L"approx", L"\u2248"}, {L"equiv", L"\u2261"}, {L"propto", L"\u221D"},
                {L"sim", L"~"}, {L"simeq", L"\u2248"}, {L"cong", L"\u2245"}, {L"infty", L"\u221E"},
                {L"partial", L"\u2202"}, {L"nabla", L"\u2207"},
                {L"int", L"\u222B"}, {L"iint", L"\u222C"}, {L"iiint", L"\u222D"}, {L"oint", L"\u222E"},
                {L"sum", L"\u2211"}, {L"prod", L"\u220F"},
                {L"in", L"\u2208"}, {L"notin", L"\u2209"}, {L"ni", L"\u220B"},
                {L"subset", L"\u2282"}, {L"supset", L"\u2283"}, {L"subseteq", L"\u2286"}, {L"supseteq", L"\u2287"},
                {L"cup", L"\u222A"}, {L"cap", L"\u2229"}, {L"setminus", L"\\"},
                {L"forall", L"\u2200"}, {L"exists", L"\u2203"}, {L"nexists", L"\u2204"},
                {L"neg", L"\u00AC"}, {L"lnot", L"\u00AC"}, {L"land", L"\u2227"}, {L"lor", L"\u2228"},
                {L"emptyset", L"\u2205"}, {L"varnothing", L"\u2205"},
                {L"degree", L"\u00B0"}, {L"circ", L"\u00B0"}, {L"prime", L"'"}, {L"hbar", L"\u210F"},
                {L"ell", L"\u2113"}, {L"Re", L"\u211C"}, {L"Im", L"\u2111"}, {L"aleph", L"\u2135"},
                {L"to", L"\u2192"}, {L"gets", L"\u2190"}, {L"mapsto", L"\u21A6"},
                {L"rightarrow", L"\u2192"}, {L"longrightarrow", L"\u2192"},
                {L"leftarrow", L"\u2190"}, {L"longleftarrow", L"\u2190"},
                {L"leftrightarrow", L"\u2194"}, {L"longleftrightarrow", L"\u2194"},
                {L"uparrow", L"\u2191"}, {L"downarrow", L"\u2193"}, {L"updownarrow", L"\u2195"},
                {L"rightleftharpoons", L"\u21CC"},
                {L"Rightarrow", L"\u21D2"}, {L"Longrightarrow", L"\u21D2"}, {L"implies", L"\u21D2"},
                {L"Leftarrow", L"\u21D0"}, {L"Longleftarrow", L"\u21D0"}, {L"impliedby", L"\u21D0"},
                {L"Leftrightarrow", L"\u21D4"}, {L"Longleftrightarrow", L"\u21D4"}, {L"iff", L"\u21D4"},
                {L"therefore", L"\u2234"}, {L"because", L"\u2235"}, {L"angle", L"\u2220"},
                {L"perp", L"\u22A5"}, {L"parallel", L"\u2225"}, {L"triangle", L"\u25B3"},
                {L"langle", L"\u27E8"}, {L"rangle", L"\u27E9"},
                {L"lfloor", L"\u230A"}, {L"rfloor", L"\u230B"},
                {L"lceil", L"\u2308"}, {L"rceil", L"\u2309"},
                {L"vert", L"|"}, {L"lvert", L"|"}, {L"rvert", L"|"},
                {L"Vert", L"\u2016"}, {L"lVert", L"\u2016"}, {L"rVert", L"\u2016"},
                {L"dots", L"..."}, {L"ldots", L"..."}, {L"cdots", L"\u00B7\u00B7\u00B7"},
                {L"vdots", L"\u22EE"}, {L"ddots", L"\u22F1"},
                {L"quad", L"  "}, {L"qquad", L"   "},
                {L"enspace", L" "}, {L"thinspace", L" "}, {L"medspace", L" "}, {L"thickspace", L" "},
                {L"negthinspace", L""}, {L"hfill", L" "}, {L"vfill", L""}, {L"strut", L""},
                {L"sin", L"sin"}, {L"cos", L"cos"}, {L"tan", L"tan"}, {L"cot", L"cot"},
                {L"sec", L"sec"}, {L"csc", L"csc"},
                {L"arcsin", L"arcsin"}, {L"arccos", L"arccos"}, {L"arctan", L"arctan"},
                {L"sinh", L"sinh"}, {L"cosh", L"cosh"}, {L"tanh", L"tanh"}, {L"coth", L"coth"},
                {L"log", L"log"}, {L"ln", L"ln"}, {L"lg", L"lg"}, {L"lim", L"lim"},
                {L"limsup", L"lim sup"}, {L"liminf", L"lim inf"}, {L"sup", L"sup"}, {L"inf", L"inf"},
                {L"exp", L"exp"}, {L"max", L"max"}, {L"min", L"min"}, {L"arg", L"arg"},
                {L"det", L"det"}, {L"dim", L"dim"}, {L"ker", L"ker"}, {L"deg", L"deg"}, {L"gcd", L"gcd"},
                {L"Pr", L"Pr"}
            };

            std::wstring raw = normalizeUnicodeForGdi(rawIn);
            std::wstring out;
            out.reserve(raw.size());
            size_t i = 0;
            while (i < raw.size()) {
                wchar_t c = raw[i];
                if (c == L'\\') {
                    i++;
                    if (i >= raw.size()) break;
                    if (!iswalpha(raw[i])) {
                        wchar_t esc = raw[i++];
                        if (esc == L',' || esc == L';' || esc == L':' || esc == L' ') out.push_back(L' ');
                        else if (esc == L'\\') {
                            if (i < raw.size() && raw[i] == L'[') {
                                size_t rb = raw.find(L']', i + 1);
                                if (rb != std::wstring::npos && rb - i <= 12) i = rb + 1;
                            }
                            out.push_back(L'\n');
                        }
                        else if (esc == L'|') out += L"\u2016";
                        else if (esc == L'!' || esc == L'[' || esc == L']' || esc == L'(' || esc == L')') {}
                        else out.push_back(esc);
                        continue;
                    }
                    size_t st = i;
                    while (i < raw.size() && iswalpha(raw[i])) i++;
                    std::wstring cmd = raw.substr(st, i - st);
                    if (cmd == L"frac" || cmd == L"dfrac" || cmd == L"tfrac" || cmd == L"cfrac") {
                        std::wstring num = formatLatexExpr(readBracedGroup(raw, i));
                        std::wstring den = formatLatexExpr(readBracedGroup(raw, i));
                        bool needNumP = num.find_first_of(L"+-/ ") != std::wstring::npos;
                        bool needDenP = den.find_first_of(L"+-/ ") != std::wstring::npos;
                        out += (needNumP ? (L"(" + num + L")") : num) + L"/" + (needDenP ? (L"(" + den + L")") : den);
                    } else if (cmd == L"binom" || cmd == L"dbinom" || cmd == L"tbinom") {
                        std::wstring top = formatLatexExpr(readBracedGroup(raw, i));
                        std::wstring bot = formatLatexExpr(readBracedGroup(raw, i));
                        out += L"C(" + top + L", " + bot + L")";
                    } else if (cmd == L"overset" || cmd == L"stackrel") {
                        std::wstring top = formatLatexExpr(readBracedGroup(raw, i));
                        std::wstring base = formatLatexExpr(readBracedGroup(raw, i));
                        out += base + (top.empty() ? L"" : (L"[" + top + L"]"));
                    } else if (cmd == L"underset") {
                        std::wstring bot = formatLatexExpr(readBracedGroup(raw, i));
                        std::wstring base = formatLatexExpr(readBracedGroup(raw, i));
                        out += base + (bot.empty() ? L"" : (L"_" + bot));
                    } else if (cmd == L"sqrt") {
                        if (i < raw.size() && raw[i] == L'[') {
                            size_t rb = raw.find(L']', i + 1);
                            if (rb != std::wstring::npos) {
                                out += toSuperscript(formatLatexExpr(raw.substr(i + 1, rb - i - 1)));
                                i = rb + 1;
                            }
                        }
                        std::wstring arg = formatLatexExpr(readBracedGroup(raw, i));
                        out += L"\u221A(" + arg + L")";
                    } else if (cmd == L"mathbb") {
                        std::wstring g = readBracedGroup(raw, i);
                        if (g == L"R") out += L"\u211D";
                        else if (g == L"N") out += L"\u2115";
                        else if (g == L"Z") out += L"\u2124";
                        else if (g == L"Q") out += L"\u211A";
                        else if (g == L"C") out += L"\u2102";
                        else out += formatLatexExpr(g);
                    } else if (cmd == L"text" || cmd == L"textrm" || cmd == L"textsf" || cmd == L"texttt" ||
                               cmd == L"textbf" || cmd == L"textit" || cmd == L"mathrm" || cmd == L"mathbf" ||
                               cmd == L"mathit" || cmd == L"mathsf" || cmd == L"mathtt" || cmd == L"mathcal" ||
                               cmd == L"mathfrak" || cmd == L"mathscr" || cmd == L"boldsymbol" || cmd == L"bm" ||
                               cmd == L"pmb" || cmd == L"mbox" || cmd == L"hbox" || cmd == L"ce" ||
                               cmd == L"operatorname" || cmd == L"ensuremath" || cmd == L"cancel" ||
                               cmd == L"bcancel" || cmd == L"xcancel" || cmd == L"vec" || cmd == L"hat" ||
                               cmd == L"widehat" || cmd == L"bar" || cmd == L"overline" || cmd == L"underline" ||
                               cmd == L"tilde" || cmd == L"widetilde" || cmd == L"overrightarrow" ||
                               cmd == L"overleftarrow" || cmd == L"dot" || cmd == L"ddot" ||
                               cmd == L"mathord" || cmd == L"mathop" || cmd == L"mathbin" || cmd == L"mathrel" ||
                               cmd == L"mathopen" || cmd == L"mathclose" || cmd == L"mathinner" || cmd == L"smash") {
                        if (cmd == L"operatorname" && i < raw.size() && raw[i] == L'*') i++;
                        if (cmd == L"smash" && i < raw.size() && raw[i] == L'[') {
                            size_t rb = raw.find(L']', i + 1);
                            if (rb != std::wstring::npos && rb - i <= 4) i = rb + 1;
                        }
                        out += formatLatexExpr(readBracedGroup(raw, i));
                    } else if (cmd == L"boxed") {
                        out += L"[ " + formatLatexExpr(readBracedGroup(raw, i)) + L" ]";
                    } else if (cmd == L"textcolor" || cmd == L"colorbox") {
                        readBracedGroup(raw, i); // color name
                        out += formatLatexExpr(readBracedGroup(raw, i));
                    } else if (cmd == L"color" || cmd == L"tag" || cmd == L"label" || cmd == L"ref" ||
                               cmd == L"eqref" || cmd == L"hspace" || cmd == L"vspace" || cmd == L"kern" ||
                               cmd == L"mkern" || cmd == L"phantom" || cmd == L"hphantom" || cmd == L"vphantom") {
                        if ((cmd == L"hspace" || cmd == L"vspace") && i < raw.size() && raw[i] == L'*') i++;
                        readBracedGroup(raw, i);
                    } else if (cmd == L"begin" || cmd == L"end") {
                        std::wstring env = readBracedGroup(raw, i);
                        if (cmd == L"begin") {
                            while (i < raw.size() && raw[i] == L' ') i++;
                            if (i < raw.size() && raw[i] == L'[') {
                                size_t rb = raw.find(L']', i + 1);
                                if (rb != std::wstring::npos && rb - i <= 6) i = rb + 1;
                            }
                            if (env == L"array" && i < raw.size() && raw[i] == L'{') {
                                readBracedGroup(raw, i);
                            }
                        }
                    } else if (cmd == L"left" || cmd == L"right" || cmd == L"middle") {
                        // Consume invisible delimiter dot in \left. ... \right|
                        size_t j = i;
                        while (j < raw.size() && raw[j] == L' ') j++;
                        if (j < raw.size() && raw[j] == L'.') i = j + 1;
                    } else if (cmd == L"big" || cmd == L"Big" || cmd == L"bigg" || cmd == L"Bigg" ||
                               cmd == L"bigl" || cmd == L"bigr" || cmd == L"bigm" ||
                               cmd == L"Bigl" || cmd == L"Bigr" || cmd == L"Bigm" ||
                               cmd == L"biggl" || cmd == L"biggr" || cmd == L"biggm" ||
                               cmd == L"Biggl" || cmd == L"Biggr" || cmd == L"Biggm" ||
                               cmd == L"displaystyle" || cmd == L"textstyle" ||
                               cmd == L"scriptstyle" || cmd == L"scriptscriptstyle" ||
                               cmd == L"rm" || cmd == L"bf" || cmd == L"it" || cmd == L"sf" || cmd == L"tt" ||
                               cmd == L"limits" || cmd == L"nolimits" || cmd == L"nonumber" ||
                               cmd == L"notag" || cmd == L"allowbreak" || cmd == L"nobreak" || cmd == L"linebreak") {
                        // Skip pure LaTeX sizing / delimiter-modifier / formatting tokens
                    } else {
                        auto it = kSyms.find(cmd);
                        if (it != kSyms.end()) out += it->second;
                        else out += cmd;
                    }
                } else if (c == L'&') {
                    if (!out.empty() && out.back() != L' ') out.push_back(L' ');
                    i++;
                } else if (c == L'^') {
                    i++;
                    std::wstring grp = formatLatexExpr(readBracedGroup(raw, i));
                    out += toSuperscript(grp);
                } else if (c == L'_') {
                    i++;
                    std::wstring grp = formatLatexExpr(readBracedGroup(raw, i));
                    out += toSubscript(grp);
                } else if (c == L'{' || c == L'}') {
                    i++;
                } else {
                    out.push_back(c);
                    i++;
                }
            }
            return out;
        }

        // ==================== DIRECT2D + DIRECTWRITE COLOR EMOJI SUPPORT ====================
        inline IDWriteFactory* getSharedDWriteFactory() {
            static IDWriteFactory* s_factory = nullptr;
            static bool s_tried = false;
            if (!s_tried) {
                s_tried = true;
                DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                    reinterpret_cast<IUnknown**>(&s_factory));
            }
            return s_factory;
        }

        inline ID2D1Factory* getSharedD2DFactory() {
            static ID2D1Factory* s_factory = nullptr;
            static bool s_tried = false;
            if (!s_tried) {
                s_tried = true;
                D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &s_factory);
            }
            return s_factory;
        }

        inline bool isHighSurrogate(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }
        inline bool isLowSurrogate(wchar_t c)  { return c >= 0xDC00 && c <= 0xDFFF; }

        inline uint32_t decodeCodepointAt(const std::wstring& s, size_t pos, size_t& outUnits) {
            if (pos >= s.size()) { outUnits = 0; return 0; }
            wchar_t c = s[pos];
            if (isHighSurrogate(c) && pos + 1 < s.size() && isLowSurrogate(s[pos + 1])) {
                outUnits = 2;
                return 0x10000u + ((static_cast<uint32_t>(c - 0xD800) << 10) |
                                   static_cast<uint32_t>(s[pos + 1] - 0xDC00));
            }
            outUnits = 1;
            return static_cast<uint32_t>(c);
        }

        inline bool isRegionalIndicator(uint32_t cp) { return cp >= 0x1F1E6u && cp <= 0x1F1FFu; }
        inline bool isSkinToneModifier(uint32_t cp)  { return cp >= 0x1F3FBu && cp <= 0x1F3FFu; }
        inline bool isTagChar(uint32_t cp)           { return cp >= 0xE0020u && cp <= 0xE007Fu; }

        inline bool isBmpEmojiBase(uint32_t cp) {
            // Keep LaTeX \star (U+2605) monochrome unless U+FE0F follows
            if (cp == 0x2605) return false;
            // Keep markdown checkboxes U+2610 / U+2611 monochrome unless U+FE0F follows
            if (cp == 0x2610 || cp == 0x2611) return false;
            if (cp == 0x203C || cp == 0x2049 || cp == 0x2139) return true;
            if (cp == 0x231A || cp == 0x231B || cp == 0x2328 || cp == 0x23CF) return true;
            if (cp >= 0x23E9 && cp <= 0x23F3) return true;
            if (cp >= 0x23F8 && cp <= 0x23FA) return true;
            if (cp == 0x24C2 || cp == 0x25FD || cp == 0x25FE) return true;
            if (cp >= 0x2600 && cp <= 0x26FF) return true;
            if (cp == 0x2702 || cp == 0x2705 || (cp >= 0x2708 && cp <= 0x270D) ||
                cp == 0x270F || cp == 0x2712 || cp == 0x2714 || cp == 0x2716 ||
                cp == 0x271D || cp == 0x2721 || cp == 0x2728 || cp == 0x2733 ||
                cp == 0x2734 || cp == 0x2744 || cp == 0x2747 || cp == 0x274C ||
                cp == 0x274E || (cp >= 0x2753 && cp <= 0x2755) || cp == 0x2757 ||
                cp == 0x2763 || cp == 0x2764 || (cp >= 0x2795 && cp <= 0x2797) ||
                cp == 0x27A1 || cp == 0x27B0 || cp == 0x27BF) return true;
            if (cp == 0x2934 || cp == 0x2935 || (cp >= 0x2B05 && cp <= 0x2B07) ||
                cp == 0x2B1B || cp == 0x2B1C || cp == 0x2B50 || cp == 0x2B55 ||
                cp == 0x3030 || cp == 0x303D || cp == 0x3297 || cp == 0x3299) return true;
            return false;
        }

        inline bool isEmojiBaseCodepoint(uint32_t cp) {
            if (cp >= 0x1F000u && cp <= 0x1FAFFu) return true;
            if (cp >= 0x1F000u && cp <= 0x1FFFFu) {
                return (cp < 0x1D400u || cp > 0x1D7FFu); // Skip math alphanumerics
            }
            return isBmpEmojiBase(cp);
        }

        // Returns UTF-16 code-unit length of an atomic emoji cluster at pos, or 0 if not an emoji.
        inline size_t readEmojiClusterLen(const std::wstring& s, size_t pos) {
            if (pos >= s.size()) return 0;

            // 1. Keycap sequence: [0-9#*] [U+FE0F] U+20E3
            wchar_t c0 = s[pos];
            if ((c0 >= L'0' && c0 <= L'9') || c0 == L'#' || c0 == L'*') {
                if (pos + 1 < s.size() && s[pos + 1] == 0x20E3) return 2;
                if (pos + 2 < s.size() && s[pos + 1] == 0xFE0F && s[pos + 2] == 0x20E3) return 3;
            }

            size_t u0 = 0;
            uint32_t cp0 = decodeCodepointAt(s, pos, u0);
            if (u0 == 0) return 0;

            // 2. Regional indicator flag pair (e.g. IN, US, JP)
            if (isRegionalIndicator(cp0)) {
                size_t u1 = 0;
                uint32_t cp1 = decodeCodepointAt(s, pos + u0, u1);
                if (u1 > 0 && isRegionalIndicator(cp1)) return u0 + u1;
                return u0;
            }

            // 3. Explicit text-presentation selector U+FE0E overrides emoji rendering
            if (pos + u0 < s.size() && s[pos + u0] == 0xFE0E) return 0;

            bool isEmoji = isEmojiBaseCodepoint(cp0);
            if (!isEmoji && pos + u0 < s.size() && s[pos + u0] == 0xFE0F) {
                if (cp0 == 0x00A9 || cp0 == 0x00AE || cp0 == 0x2122 ||
                    (cp0 >= 0x2194 && cp0 <= 0x21AA) || (cp0 >= 0x25AA && cp0 <= 0x25FE) ||
                    (cp0 >= 0x2600 && cp0 <= 0x27BF)) {
                    isEmoji = true;
                }
            }
            if (!isEmoji) return 0;

            // 4. Consume variation selectors, skin-tone modifiers, tag sequences, keycaps, and ZWJ chains
            size_t cur = pos + u0;
            while (cur < s.size()) {
                size_t u = 0;
                uint32_t cp = decodeCodepointAt(s, cur, u);
                if (u == 0) break;
                if (cp == 0xFE0F || isSkinToneModifier(cp) || isTagChar(cp) || cp == 0x20E3) {
                    cur += u;
                    continue;
                }
                if (cp == 0x200D && cur + u < s.size()) {
                    size_t nextPos = cur + u;
                    size_t nu = 0;
                    uint32_t ncp = decodeCodepointAt(s, nextPos, nu);
                    if (nu > 0 && (isEmojiBaseCodepoint(ncp) || ncp == 0x2640 || ncp == 0x2642 ||
                                   ncp == 0x2695 || ncp == 0x2696 || ncp == 0x2708 || ncp == 0x2764 ||
                                   ncp == 0x1F525 || ncp == 0x1FA79 ||
                                   (nextPos + nu < s.size() && s[nextPos + nu] == 0xFE0F))) {
                        cur = nextPos + nu;
                        continue;
                    }
                }
                break;
            }
            return cur - pos;
        }

    } // namespace Detail

    inline bool drawRoundedImage(Gdiplus::Graphics& g, const std::wstring& path,
                                 float x, float y, float w, float h, float rad,
                                 bool cover = true, int cacheW = 0, int cacheH = 0) {
        if (path.empty() || w <= 1.0f || h <= 1.0f) return false;
        Gdiplus::Bitmap* bmp = nullptr;
        int sw = 0, sh = 0;
        int cw = (cacheW > 0) ? cacheW : static_cast<int>(std::ceil(w * 1.5f));
        int ch = (cacheH > 0) ? cacheH : static_cast<int>(std::ceil(h * 1.5f));
        if (!Detail::ImageCache::instance().getBitmapAndDims(path, cw, ch, bmp, sw, sh) || !bmp) {
            return false;
        }

        float bw = static_cast<float>(bmp->GetWidth());
        float bh = static_cast<float>(bmp->GetHeight());
        if (bw <= 0.0f || bh <= 0.0f) return false;

        Gdiplus::GraphicsState st = g.Save();
        Gdiplus::GraphicsPath clipP;
        addRoundedPath(clipP, x, y, w, h, rad);
        g.SetClip(&clipP, Gdiplus::CombineModeIntersect);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);

        if (cover) {
            float scale = (std::max)(w / bw, h / bh);
            float dw = bw * scale;
            float dh = bh * scale;
            float dx = x + (w - dw) * 0.5f;
            float dy = y + (h - dh) * 0.5f;
            g.DrawImage(bmp, Gdiplus::RectF(dx, dy, dw, dh));
        } else {
            float scale = (std::min)(w / bw, h / bh);
            float dw = bw * scale;
            float dh = bh * scale;
            float dx = x + (w - dw) * 0.5f;
            float dy = y + (h - dh) * 0.5f;
            g.DrawImage(bmp, Gdiplus::RectF(dx, dy, dw, dh));
        }

        g.Restore(st);
        return true;
    }

    // ==================== HIT-TEST TARGETS ====================
    struct CodeCopyHit {
        RECT rc{};
        std::wstring code;
    };

    struct LinkHit {
        RECT rc{};
        std::wstring url;
    };

    struct ImageActionHit {
        RECT rc{};
        std::wstring path;
        bool is_open = false;
    };

    // ==================== DOCUMENT LAYOUT & MARKDOWN ENGINE ====================
    enum class SpanStyle : uint8_t {
        Normal = 0,
        Bold,
        Italic,
        BoldItalic,
        Code,
        Link,
        Strike,
        Math,
        MathBold,
        Muted,
        MutedItalic,
        H1,
        H2,
        H3,
        CodeBlock,
        TableHeader,
        Emoji
    };

    struct StyledSpan {
        std::wstring text;
        SpanStyle style = SpanStyle::Normal;
        std::wstring url;
        uint8_t size_tier = 0; // Emoji & inline math scaling: 0=body, 1=H1, 2=H2, 3=H3, 4=code
        std::wstring raw_latex; // Non-empty for true 2D typeset math/physics/chemistry spans
    };

    struct LayoutSegment {
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
        std::wstring text;
        SpanStyle style = SpanStyle::Normal;
        std::wstring url;
        uint8_t size_tier = 0;
        int math_box_idx = -1; // Index into DocumentLayout::math_boxes when >= 0
        size_t sel_start = 0;
        size_t sel_end = 0;
        std::vector<float> char_xs; // size = text.size() + 1 (relative to x)
    };

    struct LayoutBox {
        enum class Kind : uint8_t {
            UserPill = 0,
            UserHairline,
            UserAccentBar,
            QuoteBar,
            CodeCard,
            HorizontalRule,
            TableBg,
            TableHeaderBg,
            TableGridLine,
            InfoBanner,
            InlineImage,
            MathBlock
        };
        Kind kind = Kind::UserPill;
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
        float r = 6.0f;
        std::wstring label;     // Code language, or image path
        std::wstring code_body; // Raw code text for Copy button
    };

    struct FontBucket {
        std::wstring family;
        int base_px = 0;
        HFONT normal = nullptr;
        HFONT bold = nullptr;
        HFONT italic = nullptr;
        HFONT bold_italic = nullptr;
        HFONT mono = nullptr;
        HFONT mono_sm = nullptr;
        HFONT h1 = nullptr;
        HFONT h2 = nullptr;
        HFONT h3 = nullptr;
        HFONT math = nullptr;
        HFONT math_bold = nullptr;
        HFONT small_ui = nullptr;

        static HFONT make(float px, int weight, BOOL ital, BOOL strike, BOOL under, const wchar_t* face) {
            return CreateFontW(
                -static_cast<int>(std::round(px)), 0, 0, 0, weight,
                ital, under, strike, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face
            );
        }

        void destroy() {
            auto del = [](HFONT& f) { if (f) { DeleteObject(f); f = nullptr; } };
            del(normal); del(bold); del(italic); del(bold_italic);
            del(mono); del(mono_sm); del(h1); del(h2); del(h3); del(math); del(math_bold); del(small_ui);
            family.clear();
            base_px = 0;
        }

        ~FontBucket() { destroy(); }

        void ensure(const std::wstring& reqFam, float basePx) {
            std::wstring f = reqFam.empty() ? L"Segoe UI" : reqFam;
            int px = (std::max)(11, static_cast<int>(std::round(basePx)));
            if (normal && family == f && base_px == px) return;
            destroy();
            family = f;
            base_px = px;
            float bp = static_cast<float>(px);

            normal      = make(bp,          FW_NORMAL,   FALSE, FALSE, FALSE, f.c_str());
            bold        = make(bp,          FW_SEMIBOLD, FALSE, FALSE, FALSE, f.c_str());
            italic      = make(bp,          FW_NORMAL,   TRUE,  FALSE, FALSE, f.c_str());
            bold_italic = make(bp,          FW_SEMIBOLD, TRUE,  FALSE, FALSE, f.c_str());
            mono        = make((std::max)(11.0f, bp - 1.0f), FW_NORMAL, FALSE, FALSE, FALSE, L"Consolas");
            mono_sm     = make((std::max)(10.5f, bp - 2.0f), FW_NORMAL, FALSE, FALSE, FALSE, L"Consolas");
            h1          = make(bp * 1.32f,  FW_BOLD,     FALSE, FALSE, FALSE, f.c_str());
            h2          = make(bp * 1.18f,  FW_BOLD,     FALSE, FALSE, FALSE, f.c_str());
            h3          = make(bp * 1.07f,  FW_SEMIBOLD, FALSE, FALSE, FALSE, f.c_str());
            math        = make(bp * 1.04f,  FW_NORMAL,   FALSE, FALSE, FALSE, L"Cambria Math");
            math_bold   = make(bp * 1.04f,  FW_BOLD,     FALSE, FALSE, FALSE, L"Cambria Math");
            small_ui    = make(11.0f,       FW_SEMIBOLD, FALSE, FALSE, FALSE, f.c_str());
        }

        HFONT fontFor(SpanStyle st) const {
            switch (st) {
            case SpanStyle::Bold:
            case SpanStyle::TableHeader: return bold;
            case SpanStyle::Italic:
            case SpanStyle::MutedItalic: return italic;
            case SpanStyle::BoldItalic:  return bold_italic;
            case SpanStyle::Code:        return mono;
            case SpanStyle::CodeBlock:   return mono_sm;
            case SpanStyle::H1:          return h1;
            case SpanStyle::H2:          return h2;
            case SpanStyle::H3:          return h3;
            case SpanStyle::Math:        return math ? math : bold_italic;
            case SpanStyle::MathBold:    return math_bold ? math_bold : (math ? math : bold_italic);
            default:                     return normal;
            }
        }
    };

    struct DocumentLayout {
        float total_height = 0.0f;
        float last_turn_y = 0.0f;
        std::wstring latest_code_block;
        std::vector<CodeCopyHit> code_copy_hits;
        std::vector<LinkHit> link_hits;
        std::vector<ImageActionHit> image_action_hits;

        std::vector<LayoutBox> boxes;
        std::vector<LayoutSegment> segments;
        std::vector<QpMath::MathBox> math_boxes;
        std::wstring selectable_text;
        uint64_t version = 0;

    private:
        bool valid_ = false;
        std::wstring key_raw_;
        float key_w_ = 0.0f;
        float key_font_px_ = 0.0f;
        std::wstring key_family_;
        int key_chat_style_ = -1;
        int key_spacing_ = -1;
        FontBucket meas_fonts_;
        QpMath::MathFontPool meas_math_fonts_;
        std::unordered_map<int, IDWriteTextFormat*> dw_meas_fmts_;
        std::unordered_map<std::wstring, float> emoji_w_cache_;

        static float emojiPxForTier(float basePx, uint8_t tier) {
            if (tier == 1) return basePx * 1.24f;
            if (tier == 2) return basePx * 1.12f;
            if (tier == 3) return basePx * 1.04f;
            if (tier == 4) return (std::max)(10.5f, basePx - 1.5f);
            return basePx;
        }

        static uint8_t tierForStyle(SpanStyle st) {
            if (st == SpanStyle::H1) return 1;
            if (st == SpanStyle::H2) return 2;
            if (st == SpanStyle::H3) return 3;
            if (st == SpanStyle::Code || st == SpanStyle::CodeBlock) return 4;
            return 0;
        }

        IDWriteTextFormat* getMeasEmojiFmt(float px) {
            int key = (std::max)(10, static_cast<int>(std::round(px)));
            auto it = dw_meas_fmts_.find(key);
            if (it != dw_meas_fmts_.end()) return it->second;
            IDWriteFactory* dw = Detail::getSharedDWriteFactory();
            if (!dw) return nullptr;
            IDWriteTextFormat* fmt = nullptr;
            if (FAILED(dw->CreateTextFormat(L"Segoe UI Emoji", nullptr,
                    DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                    static_cast<float>(key), L"", &fmt)) || !fmt) {
                return nullptr;
            }
            fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            dw_meas_fmts_[key] = fmt;
            return fmt;
        }

        float measureEmojiW(const std::wstring& emoji, float basePx, uint8_t tier) {
            float epx = emojiPxForTier(basePx, tier);
            int keyPx = (std::max)(10, static_cast<int>(std::round(epx)));
            std::wstring cacheKey = std::to_wstring(keyPx) + L"|" + emoji;
            auto cit = emoji_w_cache_.find(cacheKey);
            if (cit != emoji_w_cache_.end()) return cit->second;

            float w = epx * 1.15f + 2.0f;
            if (IDWriteFactory* dw = Detail::getSharedDWriteFactory()) {
                if (IDWriteTextFormat* fmt = getMeasEmojiFmt(epx)) {
                    IDWriteTextLayout* tl = nullptr;
                    if (SUCCEEDED(dw->CreateTextLayout(emoji.c_str(), static_cast<UINT32>(emoji.size()),
                            fmt, 240.0f, epx * 2.0f, &tl)) && tl) {
                        DWRITE_TEXT_METRICS tm{};
                        if (SUCCEEDED(tl->GetMetrics(&tm))) {
                            w = (std::max)(epx * 0.95f, tm.widthIncludingTrailingWhitespace) + 2.5f;
                        }
                        tl->Release();
                    }
                }
            }
            if (emoji_w_cache_.size() > 512) emoji_w_cache_.clear();
            emoji_w_cache_[cacheKey] = w;
            return w;
        }

        static void splitAndPushEmoji(std::vector<StyledSpan>& spans, const std::wstring& txt,
                                      SpanStyle st, const std::wstring& url = L"") {
            if (txt.empty()) return;
            uint8_t tier = tierForStyle(st);
            auto appendRaw = [&](const std::wstring& piece, SpanStyle pst, uint8_t ptier) {
                if (piece.empty()) return;
                if (pst != SpanStyle::Emoji && !spans.empty() && spans.back().style == pst &&
                    spans.back().url == url && pst != SpanStyle::Code && pst != SpanStyle::Link) {
                    spans.back().text += piece;
                } else {
                    spans.push_back({ piece, pst, (pst == SpanStyle::Emoji ? L"" : url), ptier });
                }
            };

            size_t i = 0;
            size_t plainStart = 0;
            while (i < txt.size()) {
                size_t eLen = Detail::readEmojiClusterLen(txt, i);
                if (eLen > 0) {
                    if (i > plainStart) appendRaw(txt.substr(plainStart, i - plainStart), st, tier);
                    appendRaw(txt.substr(i, eLen), SpanStyle::Emoji, tier);
                    i += eLen;
                    plainStart = i;
                } else {
                    i++;
                }
            }
            if (plainStart < txt.size()) appendRaw(txt.substr(plainStart), st, tier);
        }

    public:
        ~DocumentLayout() {
            meas_math_fonts_.destroy();
            for (auto& kv : dw_meas_fmts_) {
                if (kv.second) kv.second->Release();
            }
            dw_meas_fmts_.clear();
        }
    private:

        static std::wstring trimW(const std::wstring& s) {
            size_t a = s.find_first_not_of(L" \t\r\n");
            if (a == std::wstring::npos) return L"";
            size_t b = s.find_last_not_of(L" \t\r\n");
            return s.substr(a, b - a + 1);
        }

        static std::vector<std::wstring> splitLines(const std::wstring& text) {
            std::vector<std::wstring> out;
            size_t pos = 0;
            while (pos <= text.size()) {
                size_t nl = text.find(L'\n', pos);
                std::wstring line = (nl == std::wstring::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
                if (!line.empty() && line.back() == L'\r') line.pop_back();
                out.push_back(std::move(line));
                if (nl == std::wstring::npos) break;
                pos = nl + 1;
            }
            return out;
        }

        static size_t findDelimOutsideCodeMath(const std::wstring& line, size_t start, const std::wstring& delim) {
            size_t i = start;
            const size_t n = line.size();
            while (i + delim.size() <= n) {
                if (line.compare(i, delim.size(), delim) == 0) {
                    if ((delim == L"*" || delim == L"_") && (i > 0 && line[i - 1] == L' ')) {
                        i++;
                        continue;
                    }
                    if (delim == L"_" && i + 1 < n && iswalnum(line[i + 1])) {
                        i++;
                        continue;
                    }
                    return i;
                }
                if (line[i] == L'`') {
                    size_t close = line.find(L'`', i + 1);
                    if (close != std::wstring::npos) { i = close + 1; continue; }
                }
                if (line[i] == L'\\' && i + 1 < n && (line[i + 1] == L'(' || line[i + 1] == L'[')) {
                    const wchar_t* cTok = (line[i + 1] == L'(') ? L"\\)" : L"\\]";
                    size_t close = line.find(cTok, i + 2);
                    if (close != std::wstring::npos) { i = close + 2; continue; }
                }
                if (line[i] == L'$') {
                    bool dbl = (i + 1 < n && line[i + 1] == L'$');
                    size_t dLen = dbl ? 2 : 1;
                    size_t close = line.find(dbl ? L"$$" : L"$", i + dLen);
                    if (close != std::wstring::npos) { i = close + dLen; continue; }
                }
                if (line[i] == L'\\' && i + 1 < n) { i += 2; continue; }
                i++;
            }
            return std::wstring::npos;
        }

        static bool isBoldBaseStyle(SpanStyle st) {
            return st == SpanStyle::Bold || st == SpanStyle::BoldItalic ||
                   st == SpanStyle::H1 || st == SpanStyle::H2 || st == SpanStyle::H3 ||
                   st == SpanStyle::TableHeader;
        }

        static std::vector<StyledSpan> parseInlineMarkdown(const std::wstring& rawLine,
                                                             SpanStyle baseStyle = SpanStyle::Normal,
                                                             int depth = 0) {
            std::wstring line = Detail::normalizeUnicodeForGdi(rawLine);
            std::vector<StyledSpan> spans;
            auto pushSpan = [&](const std::wstring& txt, SpanStyle st, const std::wstring& url = L"",
                                const std::wstring& rawLatex = L"", uint8_t forceTier = 255) {
                if (txt.empty() && rawLatex.empty()) return;
                uint8_t tier = (forceTier == 255) ? tierForStyle(st) : forceTier;
                if (!rawLatex.empty()) {
                    spans.push_back({ txt.empty() ? rawLatex : txt, st, L"", tier, rawLatex });
                    return;
                }
                if (st == SpanStyle::Code) {
                    spans.push_back({ txt, st, url, tier, L"" });
                    return;
                }
                splitAndPushEmoji(spans, txt, st, url);
            };
            auto appendChildren = [&](const std::wstring& inner, SpanStyle childBase) {
                if (depth >= 4) { pushSpan(inner, childBase); return; }
                auto kids = parseInlineMarkdown(inner, childBase, depth + 1);
                for (auto& k : kids) pushSpan(k.text, k.style, k.url, k.raw_latex, k.size_tier);
            };

            const SpanStyle mathSt = isBoldBaseStyle(baseStyle) ? SpanStyle::MathBold : SpanStyle::Math;
            size_t i = 0;
            const size_t n = line.size();
            std::wstring acc;
            auto flushAcc = [&]() {
                if (!acc.empty()) { pushSpan(acc, baseStyle); acc.clear(); }
            };

            while (i < n) {
                // 1a. Inline LaTeX math: \( ... \) or \[ ... \]
                if (line[i] == L'\\' && i + 1 < n && (line[i + 1] == L'(' || line[i + 1] == L'[')) {
                    const wchar_t* closeTok = (line[i + 1] == L'(') ? L"\\)" : L"\\]";
                    size_t close = line.find(closeTok, i + 2);
                    if (close != std::wstring::npos && close > i + 2) {
                        std::wstring expr = line.substr(i + 2, close - (i + 2));
                        flushAcc();
                        std::wstring pretty = Detail::formatLatexExpr(expr);
                        for (auto& ch : pretty) if (ch == L'\n') ch = L' ';
                        pushSpan(pretty, mathSt, L"", expr, tierForStyle(baseStyle));
                        i = close + 2;
                        continue;
                    }
                }

                // 1b. Inline LaTeX math: $$...$$ or $...$
                if (line[i] == L'$') {
                    bool dbl = (i + 1 < n && line[i + 1] == L'$');
                    size_t delimLen = dbl ? 2 : 1;
                    size_t close = line.find(dbl ? L"$$" : L"$", i + delimLen);
                    if (close != std::wstring::npos && close > i + delimLen) {
                        std::wstring expr = line.substr(i + delimLen, close - (i + delimLen));
                        bool looksCurrency = (!dbl && !expr.empty() && iswdigit(expr[0]) &&
                            expr.find_first_of(L"\\^_+-=/*<>()[]{}") == std::wstring::npos &&
                            expr.find(L' ') != std::wstring::npos);
                        if (!looksCurrency) {
                            flushAcc();
                            std::wstring pretty = Detail::formatLatexExpr(expr);
                            for (auto& ch : pretty) if (ch == L'\n') ch = L' ';
                            pushSpan(pretty, mathSt, L"", expr, tierForStyle(baseStyle));
                            i = close + delimLen;
                            continue;
                        }
                    }
                }

                // 2. Inline code `...`
                if (line[i] == L'`') {
                    size_t close = line.find(L'`', i + 1);
                    if (close != std::wstring::npos && close > i + 1) {
                        flushAcc();
                        pushSpan(line.substr(i + 1, close - i - 1), SpanStyle::Code);
                        i = close + 1;
                        continue;
                    }
                }

                // 3. Markdown link [label](url)
                if (line[i] == L'[') {
                    size_t rb = line.find(L']', i + 1);
                    if (rb != std::wstring::npos && rb + 1 < n && line[rb + 1] == L'(') {
                        size_t rp = line.find(L')', rb + 2);
                        if (rp != std::wstring::npos) {
                            std::wstring lbl = line.substr(i + 1, rb - i - 1);
                            std::wstring url = trimW(line.substr(rb + 2, rp - rb - 2));
                            if (!lbl.empty() && !url.empty()) {
                                flushAcc();
                                pushSpan(lbl, SpanStyle::Link, url);
                                i = rp + 1;
                                continue;
                            }
                        }
                    }
                }

                // 4. Bare https:// or http:// auto-link
                if ((line.compare(i, 8, L"https://") == 0 || line.compare(i, 7, L"http://") == 0)) {
                    size_t end = i;
                    while (end < n && !iswspace(line[end]) && line[end] != L')' && line[end] != L']' && line[end] != L'>') {
                        end++;
                    }
                    while (end > i && (line[end - 1] == L'.' || line[end - 1] == L',' || line[end - 1] == L';')) {
                        end--;
                    }
                    if (end > i + 8) {
                        flushAcc();
                        std::wstring url = line.substr(i, end - i);
                        pushSpan(url, SpanStyle::Link, url);
                        i = end;
                        continue;
                    }
                }

                // 5. Bold+Italic ***...*** (recursive!)
                if (i + 2 < n && line[i] == L'*' && line[i + 1] == L'*' && line[i + 2] == L'*') {
                    size_t close = findDelimOutsideCodeMath(line, i + 3, L"***");
                    if (close != std::wstring::npos && close > i + 3) {
                        flushAcc();
                        appendChildren(line.substr(i + 3, close - i - 3), SpanStyle::BoldItalic);
                        i = close + 3;
                        continue;
                    }
                }

                // 6. Bold **...** or __...__ (recursive — parses math/code/links inside bold!)
                if (i + 1 < n && ((line[i] == L'*' && line[i + 1] == L'*') || (line[i] == L'_' && line[i + 1] == L'_'))) {
                    std::wstring delim = line.substr(i, 2);
                    size_t close = findDelimOutsideCodeMath(line, i + 2, delim);
                    if (close != std::wstring::npos && close > i + 2) {
                        flushAcc();
                        SpanStyle childSt = isBoldBaseStyle(baseStyle) ? baseStyle : SpanStyle::Bold;
                        appendChildren(line.substr(i + 2, close - i - 2), childSt);
                        i = close + 2;
                        continue;
                    }
                }

                // 7. Strikethrough ~~...~~ (recursive!)
                if (i + 1 < n && line[i] == L'~' && line[i + 1] == L'~') {
                    size_t close = findDelimOutsideCodeMath(line, i + 2, L"~~");
                    if (close != std::wstring::npos && close > i + 2) {
                        flushAcc();
                        appendChildren(line.substr(i + 2, close - i - 2), SpanStyle::Strike);
                        i = close + 2;
                        continue;
                    }
                }

                // 8. Italic *...* (recursive!)
                if (line[i] == L'*' && i + 1 < n && line[i + 1] != L' ' && line[i + 1] != L'*') {
                    size_t close = findDelimOutsideCodeMath(line, i + 1, L"*");
                    if (close != std::wstring::npos && close > i + 1) {
                        flushAcc();
                        SpanStyle childSt = (baseStyle == SpanStyle::Muted)
                            ? SpanStyle::MutedItalic
                            : (isBoldBaseStyle(baseStyle) ? SpanStyle::BoldItalic : SpanStyle::Italic);
                        appendChildren(line.substr(i + 1, close - i - 1), childSt);
                        i = close + 1;
                        continue;
                    }
                }

                // 8b. Italic _..._ (guarded against snake_case identifiers!)
                if (line[i] == L'_' && i + 1 < n && line[i + 1] != L' ' && line[i + 1] != L'_' &&
                    (i == 0 || !iswalnum(line[i - 1]))) {
                    size_t close = findDelimOutsideCodeMath(line, i + 1, L"_");
                    if (close != std::wstring::npos && close > i + 1) {
                        flushAcc();
                        SpanStyle childSt = (baseStyle == SpanStyle::Muted)
                            ? SpanStyle::MutedItalic
                            : (isBoldBaseStyle(baseStyle) ? SpanStyle::BoldItalic : SpanStyle::Italic);
                        appendChildren(line.substr(i + 1, close - i - 1), childSt);
                        i = close + 1;
                        continue;
                    }
                }

                // 9. Backslash escape (skip \( \[ so they stay handled cleanly above)
                if (line[i] == L'\\' && i + 1 < n && wcschr(L"*_`~[]()#$\\", line[i + 1]) != nullptr) {
                    acc.push_back(line[i + 1]);
                    i += 2;
                    continue;
                }

                acc.push_back(line[i++]);
            }
            flushAcc();
            return spans;
        }

        static float measureTextW(HDC hdc, HFONT font, const std::wstring& s) {
            if (s.empty() || !hdc || !font) return 0.0f;
            HGDIOBJ old = SelectObject(hdc, font);
            SIZE sz{};
            GetTextExtentPoint32W(hdc, s.c_str(), static_cast<int>(s.size()), &sz);
            SelectObject(hdc, old);
            return static_cast<float>(sz.cx);
        }

        static void computeCharXs(HDC hdc, HFONT font, const std::wstring& s, std::vector<float>& outXs) {
            outXs.resize(s.size() + 1, 0.0f);
            if (s.empty() || !hdc || !font) return;
            HGDIOBJ old = SelectObject(hdc, font);
            std::vector<INT> dx(s.size(), 0);
            SIZE sz{};
            int fit = 0;
            if (GetTextExtentExPointW(hdc, s.c_str(), static_cast<int>(s.size()), 0x7FFFFFFF, &fit, dx.data(), &sz)) {
                for (size_t i = 0; i < s.size(); ++i) outXs[i + 1] = static_cast<float>(dx[i]);
            } else {
                float acc = 0.0f;
                for (size_t i = 0; i < s.size(); ++i) {
                    SIZE csz{};
                    GetTextExtentPoint32W(hdc, &s[i], 1, &csz);
                    acc += static_cast<float>(csz.cx);
                    outXs[i + 1] = acc;
                }
            }
            SelectObject(hdc, old);
        }

        void appendSelectableNewline() {
            if (!selectable_text.empty() && selectable_text.back() != L'\n') {
                selectable_text.push_back(L'\n');
            }
        }

        // Wraps and emits styled spans (including true 2D inline MathBoxes & full-color Emojis)
        float layoutStyledSpans(HDC hdc, const std::vector<StyledSpan>& spans,
                                float xStart, float maxW, float yStart, float lineH, bool addNewlineAtEnd = true) {
            if (spans.empty()) return yStart;

            struct WordToken {
                std::wstring text;
                SpanStyle style;
                std::wstring url;
                uint8_t size_tier = 0;
                int math_box_idx = -1;
                float w = 0.0f;
                float ascent = 0.0f;
                float descent = 0.0f;
                bool is_space = false;
            };

            const float basePx = (key_font_px_ > 0.0f) ? key_font_px_ : 14.0f;
            const float defaultAsc  = lineH * 0.72f;
            const float defaultDesc = lineH * 0.28f;

            std::vector<WordToken> tokens;
            for (const auto& sp : spans) {
                // 1. True 2D inline Math / Physics / Chemistry box
                if (!sp.raw_latex.empty() && (sp.style == SpanStyle::Math || sp.style == SpanStyle::MathBold)) {
                    float mPx = basePx * 1.04f;
                    if (sp.size_tier == 1) mPx = basePx * 1.30f;
                    else if (sp.size_tier == 2) mPx = basePx * 1.16f;
                    else if (sp.size_tier == 3) mPx = basePx * 1.06f;
                    bool boldM = (sp.style == SpanStyle::MathBold);
                    QpMath::MathBox mb = QpMath::buildMathBox(hdc, meas_math_fonts_, sp.raw_latex, mPx, false, boldM, maxW);
                    int mIdx = static_cast<int>(math_boxes.size());
                    float mw = mb.width + 2.0f;
                    float masc = mb.ascent;
                    float mdesc = mb.descent;
                    math_boxes.push_back(std::move(mb));
                    tokens.push_back({ sp.text, sp.style, L"", sp.size_tier, mIdx, mw, masc, mdesc, false });
                    continue;
                }

                // 2. Full-color Emoji cluster
                if (sp.style == SpanStyle::Emoji) {
                    float tw = measureEmojiW(sp.text, basePx, sp.size_tier);
                    tokens.push_back({ sp.text, SpanStyle::Emoji, L"", sp.size_tier, -1, tw, defaultAsc, defaultDesc, false });
                    continue;
                }

                // 3. Inline code pill
                HFONT f = meas_fonts_.fontFor(sp.style);
                float extraPad = (sp.style == SpanStyle::Code) ? 8.0f : 0.0f;
                if (sp.style == SpanStyle::Code) {
                    float tw = measureTextW(hdc, f, sp.text) + extraPad;
                    tokens.push_back({ sp.text, sp.style, sp.url, sp.size_tier, -1, tw, defaultAsc, defaultDesc, false });
                    continue;
                }

                // 4. Standard styled text split into word + whitespace tokens
                size_t p = 0;
                while (p < sp.text.size()) {
                    bool ws = (sp.text[p] == L' ' || sp.text[p] == L'\t');
                    size_t st = p;
                    while (p < sp.text.size() && ((sp.text[p] == L' ' || sp.text[p] == L'\t') == ws)) p++;
                    std::wstring piece = sp.text.substr(st, p - st);
                    float tw = measureTextW(hdc, f, piece);
                    tokens.push_back({ std::move(piece), sp.style, sp.url, sp.size_tier, -1, tw, defaultAsc, defaultDesc, ws });
                }
            }

            float curX = xStart;
            float curY = yStart;
            bool lineHasContent = false;
            size_t lineSegStart = segments.size();
            float lineAsc = defaultAsc;
            float lineDesc = defaultDesc;

            // Aligns every segment on the completed visual line to a single shared baseline & returns line advance height
            auto finalizeCurrentLine = [&]() -> float {
                float totalLineH = (std::max)(lineH, lineAsc + lineDesc + 2.0f);
                if (totalLineH > lineH + 0.5f && segments.size() > lineSegStart) {
                    float baselineY = curY + lineAsc + 1.0f;
                    for (size_t si = lineSegStart; si < segments.size(); ++si) {
                        auto& seg = segments[si];
                        if (seg.math_box_idx >= 0 && seg.math_box_idx < static_cast<int>(math_boxes.size())) {
                            const auto& mb = math_boxes[seg.math_box_idx];
                            seg.y = baselineY - mb.ascent;
                            seg.h = mb.height();
                        } else {
                            seg.y = baselineY - defaultAsc;
                            seg.h = lineH;
                        }
                    }
                } else if (segments.size() > lineSegStart) {
                    float baselineY = curY + defaultAsc;
                    for (size_t si = lineSegStart; si < segments.size(); ++si) {
                        auto& seg = segments[si];
                        if (seg.math_box_idx >= 0 && seg.math_box_idx < static_cast<int>(math_boxes.size())) {
                            const auto& mb = math_boxes[seg.math_box_idx];
                            seg.y = baselineY - mb.ascent;
                            seg.h = mb.height();
                        }
                    }
                }
                lineSegStart = segments.size();
                lineAsc = defaultAsc;
                lineDesc = defaultDesc;
                return totalLineH;
            };

            auto emitSeg = [&](const std::wstring& txt, SpanStyle st, const std::wstring& url, uint8_t tier,
                               int mathIdx, float x, float y, float w) {
                if (txt.empty() && mathIdx < 0) return;
                LayoutSegment seg;
                seg.x = x;
                seg.y = y;
                seg.w = w;
                seg.h = lineH;
                seg.text = txt;
                seg.style = st;
                seg.url = url;
                seg.size_tier = tier;
                seg.math_box_idx = mathIdx;
                seg.sel_start = selectable_text.size();
                selectable_text += txt;
                seg.sel_end = selectable_text.size();
                if (mathIdx >= 0 || st == SpanStyle::Emoji) {
                    seg.char_xs.assign(txt.size() + 1, 0.0f);
                    if (mathIdx >= 0 && txt.size() > 1) {
                        for (size_t k = 1; k <= txt.size(); ++k) {
                            seg.char_xs[k] = w * (static_cast<float>(k) / static_cast<float>(txt.size()));
                        }
                    } else {
                        size_t half = txt.size() / 2;
                        for (size_t k = half + 1; k <= txt.size(); ++k) seg.char_xs[k] = w;
                    }
                } else {
                    computeCharXs(hdc, meas_fonts_.fontFor(st), txt, seg.char_xs);
                    if (st == SpanStyle::Code) {
                        for (auto& cx : seg.char_xs) cx += 4.0f;
                    }
                }
                segments.push_back(std::move(seg));
            };

            for (const auto& tok : tokens) {
                if (tok.is_space && !lineHasContent) continue;
                if (lineHasContent && (curX - xStart) + tok.w > maxW) {
                    curY += finalizeCurrentLine();
                    curX = xStart;
                    lineHasContent = false;
                    if (!selectable_text.empty() && selectable_text.back() != L' ' && selectable_text.back() != L'\n') {
                        selectable_text.push_back(L' ');
                    }
                    if (tok.is_space) continue;
                }

                // Break overlong single text tokens (URLs / long identifiers) across lines
                if (tok.w > maxW && tok.text.size() > 1 && tok.style != SpanStyle::Emoji && tok.math_box_idx < 0) {
                    HFONT f = meas_fonts_.fontFor(tok.style);
                    size_t off = 0;
                    while (off < tok.text.size()) {
                        float avail = (std::max)(24.0f, maxW - (curX - xStart));
                        HGDIOBJ old = SelectObject(hdc, f);
                        int fit = 0;
                        SIZE sz{};
                        GetTextExtentExPointW(hdc, tok.text.c_str() + off, static_cast<int>(tok.text.size() - off),
                            static_cast<int>(std::floor(avail)), &fit, nullptr, &sz);
                        SelectObject(hdc, old);
                        if (fit <= 0) fit = 1;
                        std::wstring part = tok.text.substr(off, static_cast<size_t>(fit));
                        float pw = measureTextW(hdc, f, part) + (tok.style == SpanStyle::Code ? 8.0f : 0.0f);
                        emitSeg(part, tok.style, tok.url, tok.size_tier, -1, curX, curY, pw);
                        curX += pw;
                        lineHasContent = true;
                        off += static_cast<size_t>(fit);
                        if (off < tok.text.size()) {
                            curY += finalizeCurrentLine();
                            curX = xStart;
                            lineHasContent = false;
                        }
                    }
                    continue;
                }

                lineAsc  = (std::max)(lineAsc,  tok.ascent);
                lineDesc = (std::max)(lineDesc, tok.descent);
                emitSeg(tok.text, tok.style, tok.url, tok.size_tier, tok.math_box_idx, curX, curY, tok.w);
                curX += tok.w;
                lineHasContent = true;
            }

            float finalAdv = finalizeCurrentLine();
            if (addNewlineAtEnd) appendSelectableNewline();
            return curY + finalAdv;
        }

        static bool isTableSeparatorLine(const std::wstring& line) {
            std::wstring t = trimW(line);
            if (t.find(L'|') == std::wstring::npos || t.find(L'-') == std::wstring::npos) return false;
            for (wchar_t c : t) {
                if (c != L'|' && c != L'-' && c != L':' && c != L' ' && c != L'\t') return false;
            }
            return true;
        }

        static std::vector<std::wstring> parseTableRow(const std::wstring& line) {
            std::wstring t = trimW(line);
            if (!t.empty() && t.front() == L'|') t.erase(0, 1);
            if (!t.empty() && t.back() == L'|' && !(t.size() >= 2 && t[t.size() - 2] == L'\\')) t.pop_back();
            std::vector<std::wstring> cells;
            std::wstring cur;
            bool inCode = false;
            bool inMath = false;
            for (size_t i = 0; i < t.size(); ++i) {
                wchar_t c = t[i];
                if (c == L'\\' && i + 1 < t.size() && t[i + 1] == L'|' && !inCode) {
                    cur.push_back(L'|');
                    i++;
                    continue;
                }
                if (c == L'`') inCode = !inCode;
                else if (c == L'$' && !inCode && !(i > 0 && t[i - 1] == L'\\')) inMath = !inMath;

                if (c == L'|' && !inCode && !inMath) {
                    cells.push_back(trimW(cur));
                    cur.clear();
                } else {
                    cur.push_back(c);
                }
            }
            cells.push_back(trimW(cur));
            return cells;
        }

        static bool isHorizontalRule(const std::wstring& line) {
            std::wstring t = trimW(line);
            if (t.size() < 3) return false;
            wchar_t ch = t[0];
            if (ch != L'-' && ch != L'*' && ch != L'_') return false;
            int count = 0;
            for (wchar_t c : t) {
                if (c == ch) count++;
                else if (c != L' ') return false;
            }
            return count >= 3;
        }

        float layoutMarkdownBlock(HDC hdc, const std::wstring& text, float xLeft, float width,
                                  float yCur, float baseFontPx, float lineH, bool rawPlainMode = false) {
            auto lines = splitLines(text);
            size_t i = 0;

            if (rawPlainMode) {
                for (const auto& ln : lines) {
                    std::wstring clean = Detail::normalizeUnicodeForGdi(ln);
                    if (clean.empty()) { yCur += lineH * 0.55f; continue; }
                    std::vector<StyledSpan> sps;
                    splitAndPushEmoji(sps, clean, SpanStyle::Normal);
                    yCur = layoutStyledSpans(hdc, sps, xLeft, width, yCur, lineH);
                }
                return yCur;
            }

            while (i < lines.size()) {
                const std::wstring& rawLn = lines[i];
                std::wstring trimmed = trimW(rawLn);

                if (trimmed.empty()) {
                    yCur += lineH * 0.45f;
                    i++;
                    continue;
                }

                // 1. Fenced code block ```lang
                if (trimmed.rfind(L"```", 0) == 0) {
                    std::wstring lang = trimW(trimmed.substr(3));
                    std::vector<std::wstring> codeLines;
                    i++;
                    while (i < lines.size()) {
                        if (trimW(lines[i]).rfind(L"```", 0) == 0) { i++; break; }
                        codeLines.push_back(lines[i]);
                        i++;
                    }
                    std::wstring fullCode;
                    for (size_t ci = 0; ci < codeLines.size(); ++ci) {
                        if (ci > 0) fullCode += L"\n";
                        fullCode += codeLines[ci];
                    }
                    latest_code_block = fullCode;

                    float codeLineH = (std::max)(15.0f, (baseFontPx - 1.5f) * 1.42f);
                    float cardTop = yCur + 3.0f;
                    float headerH = 26.0f;
                    float innerY = cardTop + headerH + 6.0f;
                    float codeX = xLeft + 10.0f;
                    float codeMaxW = (std::max)(80.0f, width - 20.0f);

                    size_t boxIdx = boxes.size();
                    LayoutBox card;
                    card.kind = LayoutBox::Kind::CodeCard;
                    card.x = xLeft;
                    card.y = cardTop;
                    card.w = width;
                    card.r = 8.0f;
                    card.label = lang.empty() ? L"code" : lang;
                    card.code_body = fullCode;
                    boxes.push_back(std::move(card));

                    if (codeLines.empty()) {
                        innerY += codeLineH;
                    } else {
                        for (const auto& cl : codeLines) {
                            if (cl.empty()) {
                                innerY += codeLineH * 0.85f;
                                appendSelectableNewline();
                            } else {
                                std::vector<StyledSpan> cs;
                                splitAndPushEmoji(cs, cl, SpanStyle::CodeBlock);
                                innerY = layoutStyledSpans(hdc, cs, codeX, codeMaxW, innerY, codeLineH);
                            }
                        }
                    }

                    boxes[boxIdx].h = (innerY + 8.0f) - cardTop;
                    yCur = cardTop + boxes[boxIdx].h + 8.0f;
                    continue;
                }

                // 2. Display LaTeX math block: $$ ... $$ OR \[ ... \] (single-line or multi-line)
                const bool isDollarBlock = (trimmed.rfind(L"$$", 0) == 0);
                const bool isBracketBlock = (trimmed.rfind(L"\\[", 0) == 0);
                if (isDollarBlock || isBracketBlock) {
                    const std::wstring closeDelim = isDollarBlock ? L"$$" : L"\\]";
                    std::wstring expr;
                    std::wstring firstRest = trimW(trimmed.substr(2));
                    size_t closeOnSame = firstRest.find(closeDelim);
                    std::wstring trailingText;
                    if (closeOnSame != std::wstring::npos) {
                        expr = trimW(firstRest.substr(0, closeOnSame));
                        trailingText = trimW(firstRest.substr(closeOnSame + closeDelim.size()));
                        i++;
                    } else {
                        if (!firstRest.empty()) expr = firstRest;
                        i++;
                        while (i < lines.size()) {
                            std::wstring t2 = trimW(lines[i]);
                            size_t cPos = t2.find(closeDelim);
                            if (cPos != std::wstring::npos) {
                                std::wstring before = trimW(t2.substr(0, cPos));
                                trailingText = trimW(t2.substr(cPos + closeDelim.size()));
                                if (!before.empty()) {
                                    if (!expr.empty()) expr += L"\n";
                                    expr += before;
                                }
                                i++;
                                break;
                            }
                            if (!t2.empty()) {
                                if (!expr.empty()) expr += L"\n";
                                expr += t2;
                            }
                            i++;
                        }
                    }

                    std::wstring trimmedExpr = trimW(expr);
                    if (!trimmedExpr.empty()) {
                        float cardTop = yCur + 4.0f;
                        float innerY = cardTop + 8.0f;
                        float maxMathW = (std::max)(80.0f, width - 28.0f);
                        float dispPx = baseFontPx * 1.08f;
                        size_t mBoxIdx = boxes.size();
                        boxes.push_back({ LayoutBox::Kind::MathBlock, xLeft, cardTop, width, 0.0f, 8.0f, L"", L"" });

                        auto emitDisplayMathBox = [&](const std::wstring& subExpr) {
                            std::wstring tSub = trimW(subExpr);
                            if (tSub.empty()) return;
                            QpMath::MathBox mb = QpMath::buildMathBox(hdc, meas_math_fonts_, tSub, dispPx, true, false, maxMathW);
                            if (mb.width <= 0.5f && mb.height() <= 0.5f) return;

                            std::wstring plainCopy = Detail::formatLatexExpr(tSub);
                            if (plainCopy.empty()) plainCopy = tSub;

                            int mbIdx = static_cast<int>(math_boxes.size());
                            float mw = mb.width;
                            float mh = (std::max)(lineH, mb.height());
                            math_boxes.push_back(std::move(mb));

                            LayoutSegment seg;
                            seg.x = xLeft + 14.0f;
                            seg.y = innerY;
                            seg.w = mw;
                            seg.h = mh;
                            seg.text = plainCopy;
                            seg.style = SpanStyle::Math;
                            seg.math_box_idx = mbIdx;
                            seg.sel_start = selectable_text.size();
                            selectable_text += plainCopy;
                            seg.sel_end = selectable_text.size();
                            seg.char_xs.assign(plainCopy.size() + 1, 0.0f);
                            for (size_t k = 1; k <= plainCopy.size(); ++k) {
                                seg.char_xs[k] = mw * (static_cast<float>(k) / static_cast<float>(plainCopy.size()));
                            }
                            segments.push_back(std::move(seg));
                            appendSelectableNewline();
                            innerY += mh + 6.0f;
                        };

                        bool hasEnvOrLineBreak = (trimmedExpr.find(L"\\begin{") != std::wstring::npos ||
                                                  trimmedExpr.find(L"\\\\") != std::wstring::npos);
                        if (hasEnvOrLineBreak) {
                            emitDisplayMathBox(trimmedExpr);
                        } else {
                            auto rawLines = splitLines(trimmedExpr);
                            for (const auto& rl : rawLines) emitDisplayMathBox(rl);
                        }

                        if (innerY <= cardTop + 8.5f) {
                            boxes.pop_back();
                        } else {
                            boxes[mBoxIdx].h = (innerY + 2.0f) - cardTop;
                            yCur = cardTop + boxes[mBoxIdx].h + 7.0f;
                        }
                    }
                    if (!trailingText.empty()) {
                        auto ts = parseInlineMarkdown(trailingText, SpanStyle::Normal);
                        yCur = layoutStyledSpans(hdc, ts, xLeft, width, yCur, lineH) + 2.0f;
                    }
                    continue;
                }

                // 3. Markdown Table (header | row followed by |---| separator)
                if (trimmed.find(L'|') != std::wstring::npos && i + 1 < lines.size() && isTableSeparatorLine(lines[i + 1])) {
                    auto headerCells = parseTableRow(trimmed);
                    i += 2;
                    std::vector<std::vector<std::wstring>> bodyRows;
                    while (i < lines.size()) {
                        std::wstring rt = trimW(lines[i]);
                        if (rt.empty() || rt.find(L'|') == std::wstring::npos) break;
                        bodyRows.push_back(parseTableRow(rt));
                        i++;
                    }

                    size_t numCols = headerCells.size();
                    for (const auto& br : bodyRows) numCols = (std::max)(numCols, br.size());
                    if (numCols > 0) {
                        float tableTop = yCur + 4.0f;
                        float cellPadX = 8.0f;
                        float cellPadY = 5.0f;
                        float tLineH = lineH * 0.94f;

                        // Proportional column widths based on actual measured header + cell content
                        auto approxSpanW = [&](const std::vector<StyledSpan>& sps) {
                            float tw = 0.0f;
                            for (const auto& sp : sps) {
                                if (!sp.raw_latex.empty()) {
                                    QpMath::MathBox mb = QpMath::buildMathBox(hdc, meas_math_fonts_, sp.raw_latex,
                                        (key_font_px_ > 0.0f ? key_font_px_ : 14.0f) * 1.02f, false, sp.style == SpanStyle::MathBold, 0.0f);
                                    tw += mb.width + 2.0f;
                                } else if (sp.style == SpanStyle::Emoji) {
                                    tw += measureEmojiW(sp.text, key_font_px_ > 0.0f ? key_font_px_ : 14.0f, sp.size_tier);
                                } else {
                                    tw += measureTextW(hdc, meas_fonts_.fontFor(sp.style), sp.text) + (sp.style == SpanStyle::Code ? 8.0f : 0.0f);
                                }
                            }
                            return tw;
                        };
                        std::vector<float> colDesired(numCols, 44.0f);
                        for (size_t c = 0; c < numCols; ++c) {
                            if (c < headerCells.size()) {
                                float w0 = approxSpanW(parseInlineMarkdown(headerCells[c], SpanStyle::TableHeader)) + cellPadX * 2.0f + 4.0f;
                                colDesired[c] = (std::max)(colDesired[c], (std::min)(w0, width * 0.60f));
                            }
                            for (const auto& br : bodyRows) {
                                if (c < br.size()) {
                                    float wc = approxSpanW(parseInlineMarkdown(br[c], SpanStyle::Normal)) + cellPadX * 2.0f + 4.0f;
                                    colDesired[c] = (std::max)(colDesired[c], (std::min)(wc, width * 0.65f));
                                }
                            }
                        }
                        float totalDesired = 0.0f;
                        for (float cw0 : colDesired) totalDesired += cw0;
                        std::vector<float> colWidths(numCols, width / static_cast<float>(numCols));
                        if (totalDesired > 1.0f) {
                            float minCol = (std::min)(44.0f, width / static_cast<float>(numCols));
                            if (totalDesired <= width) {
                                float extra = (width - totalDesired) / static_cast<float>(numCols);
                                for (size_t c = 0; c < numCols; ++c) colWidths[c] = colDesired[c] + extra;
                            } else {
                                float sumScaled = 0.0f;
                                for (size_t c = 0; c < numCols; ++c) {
                                    colWidths[c] = (std::max)(minCol, colDesired[c] * (width / totalDesired));
                                    sumScaled += colWidths[c];
                                }
                                if (sumScaled > 1.0f) {
                                    float fix = width / sumScaled;
                                    for (size_t c = 0; c < numCols; ++c) colWidths[c] *= fix;
                                }
                            }
                        }
                        std::vector<float> colXs(numCols, xLeft);
                        for (size_t c = 1; c < numCols; ++c) colXs[c] = colXs[c - 1] + colWidths[c - 1];

                        size_t bgBoxIdx = boxes.size();
                        boxes.push_back({ LayoutBox::Kind::TableBg, xLeft, tableTop, width, 0.0f, 7.0f, L"", L"" });

                        // Header row (emit TableHeaderBg first, then TableBg border redraws neatly on top in Pass 1)
                        float hdrBottom = tableTop + cellPadY;
                        for (size_t c = 0; c < numCols; ++c) {
                            std::wstring cellTxt = (c < headerCells.size()) ? headerCells[c] : L"";
                            auto sps = parseInlineMarkdown(cellTxt, SpanStyle::TableHeader);
                            float cy = layoutStyledSpans(hdc, sps, colXs[c] + cellPadX,
                                (std::max)(24.0f, colWidths[c] - cellPadX * 2.0f), tableTop + cellPadY, tLineH, false);
                            hdrBottom = (std::max)(hdrBottom, cy);
                            if (c + 1 < numCols) selectable_text += L"\t";
                        }
                        appendSelectableNewline();
                        float hdrH = (hdrBottom + cellPadY) - tableTop;
                        boxes.push_back({ LayoutBox::Kind::TableHeaderBg, xLeft, tableTop, width, hdrH, 7.0f, L"", L"" });

                        float rowY = tableTop + hdrH;
                        for (const auto& br : bodyRows) {
                            boxes.push_back({ LayoutBox::Kind::TableGridLine, xLeft, rowY, width, 1.0f, 0.0f, L"", L"" });
                            float rBottom = rowY + cellPadY;
                            for (size_t c = 0; c < numCols; ++c) {
                                std::wstring cellTxt = (c < br.size()) ? br[c] : L"";
                                auto sps = parseInlineMarkdown(cellTxt, SpanStyle::Normal);
                                float cy = layoutStyledSpans(hdc, sps, colXs[c] + cellPadX,
                                    (std::max)(24.0f, colWidths[c] - cellPadX * 2.0f), rowY + cellPadY, tLineH, false);
                                rBottom = (std::max)(rBottom, cy);
                                if (c + 1 < numCols) selectable_text += L"\t";
                            }
                            appendSelectableNewline();
                            rowY = rBottom + cellPadY;
                        }

                        boxes[bgBoxIdx].h = rowY - tableTop;
                        yCur = rowY + 8.0f;
                        continue;
                    }
                }

                // 4. Horizontal Rule
                if (isHorizontalRule(trimmed)) {
                    boxes.push_back({ LayoutBox::Kind::HorizontalRule, xLeft, yCur + 6.0f, width, 1.0f, 0.0f, L"", L"" });
                    yCur += 14.0f;
                    i++;
                    continue;
                }

                // 5. Headings (# / ## / ### / ####)
                if (trimmed[0] == L'#') {
                    size_t hashes = 0;
                    while (hashes < trimmed.size() && hashes < 6 && trimmed[hashes] == L'#') hashes++;
                    if (hashes < trimmed.size() && trimmed[hashes] == L' ') {
                        std::wstring hTxt = trimW(trimmed.substr(hashes + 1));
                        while (!hTxt.empty() && hTxt.back() == L'#') hTxt.pop_back();
                        hTxt = trimW(hTxt);
                        SpanStyle hSt = (hashes == 1) ? SpanStyle::H1 : (hashes == 2 ? SpanStyle::H2 : SpanStyle::H3);
                        float hLineH = (hashes == 1) ? (lineH * 1.30f) : (hashes == 2 ? (lineH * 1.18f) : (lineH * 1.08f));
                        yCur += 4.0f;
                        auto sps = parseInlineMarkdown(hTxt, hSt);
                        yCur = layoutStyledSpans(hdc, sps, xLeft, width, yCur, hLineH);
                        yCur += 3.0f;
                        i++;
                        continue;
                    }
                }

                // 6. Blockquote (> ...)
                if (trimmed[0] == L'>') {
                    float qTop = yCur + 2.0f;
                    float qY = qTop;
                    while (i < lines.size()) {
                        std::wstring qt = trimW(lines[i]);
                        if (qt.empty() || qt[0] != L'>') break;
                        std::wstring inner = trimW(qt.substr(1));
                        auto sps = parseInlineMarkdown(inner, SpanStyle::Muted);
                        qY = layoutStyledSpans(hdc, sps, xLeft + 12.0f, (std::max)(60.0f, width - 14.0f), qY, lineH * 0.96f);
                        i++;
                    }
                    boxes.push_back({ LayoutBox::Kind::QuoteBar, xLeft + 2.0f, qTop + 1.0f, 3.0f, (std::max)(12.0f, qY - qTop - 2.0f), 1.5f, L"", L"" });
                    yCur = qY + 4.0f;
                    continue;
                }

                // 7. Unordered list (- , * , + , • ) + task checkboxes (- [ ] / - [x])
                size_t indentSpaces = 0;
                for (wchar_t ic : rawLn) {
                    if (ic == L' ') indentSpaces += 1;
                    else if (ic == L'\t') indentSpaces += 4;
                    else break;
                }
                float extraIndent = (std::min)(42.0f, static_cast<float>(indentSpaces / 2) * 14.0f);
                if (trimmed.size() > 2 &&
                    ((trimmed[0] == L'-' || trimmed[0] == L'*' || trimmed[0] == L'+' || trimmed[0] == L'\u2022') && trimmed[1] == L' ')) {
                    std::wstring itemBody = trimW(trimmed.substr(2));
                    std::wstring marker = L"\u2022";
                    float markerW = 14.0f;
                    if (itemBody.size() >= 3 && itemBody[0] == L'[' && itemBody[2] == L']' &&
                        (itemBody[1] == L' ' || itemBody[1] == L'x' || itemBody[1] == L'X')) {
                        marker = (itemBody[1] == L' ') ? L"\u2610" : L"\u2611";
                        markerW = 18.0f;
                        itemBody = trimW(itemBody.substr(3));
                    }
                    std::vector<StyledSpan> bullet = { { marker, SpanStyle::Bold, L"", 0 } };
                    layoutStyledSpans(hdc, bullet, xLeft + extraIndent + 4.0f, markerW, yCur, lineH, false);
                    selectable_text += L" ";
                    auto sps = parseInlineMarkdown(itemBody, SpanStyle::Normal);
                    yCur = layoutStyledSpans(hdc, sps, xLeft + extraIndent + markerW + 4.0f,
                        (std::max)(60.0f, width - extraIndent - markerW - 4.0f), yCur, lineH);
                    yCur += 2.0f;
                    i++;
                    continue;
                }

                // 8. Ordered list (1. , 2. , ...)
                {
                    size_t d = 0;
                    while (d < trimmed.size() && iswdigit(trimmed[d])) d++;
                    if (d > 0 && d + 1 < trimmed.size() && (trimmed[d] == L'.' || trimmed[d] == L')') && trimmed[d + 1] == L' ') {
                        std::wstring numLbl = trimmed.substr(0, d + 1);
                        std::wstring itemBody = trimW(trimmed.substr(d + 2));
                        float numW = (std::max)(20.0f, measureTextW(hdc, meas_fonts_.bold, numLbl) + 6.0f);
                        std::vector<StyledSpan> numSp = { { numLbl, SpanStyle::Bold, L"" } };
                        layoutStyledSpans(hdc, numSp, xLeft + extraIndent + 2.0f, numW, yCur, lineH, false);
                        selectable_text += L" ";
                        auto sps = parseInlineMarkdown(itemBody, SpanStyle::Normal);
                        yCur = layoutStyledSpans(hdc, sps, xLeft + extraIndent + numW + 2.0f,
                            (std::max)(60.0f, width - extraIndent - numW - 2.0f), yCur, lineH);
                        yCur += 2.0f;
                        i++;
                        continue;
                    }
                }

                // 9. Standard paragraph line
                auto sps = parseInlineMarkdown(trimmed, SpanStyle::Normal);
                yCur = layoutStyledSpans(hdc, sps, xLeft, width, yCur, lineH);
                yCur += 2.0f;
                i++;
            }
            return yCur;
        }

        struct ParsedTurn {
            std::wstring tag;
            std::vector<std::wstring> images;
            std::wstring quote;
            std::wstring body;
        };

        static std::vector<ParsedTurn> parseTurns(const std::wstring& raw) {
            std::vector<ParsedTurn> out;
            if (raw.empty()) return out;

            size_t pos = 0;
            if (raw.find(kTurnMark) == std::wstring::npos) {
                out.push_back({ L"AI", {}, L"", raw });
                return out;
            }

            while (pos < raw.size()) {
                size_t tm = raw.find(kTurnMark, pos);
                if (tm == std::wstring::npos) break;
                size_t fm = raw.find(kFieldMark, tm + 1);
                if (fm == std::wstring::npos) break;
                size_t nextTm = raw.find(kTurnMark, fm + 1);

                ParsedTurn pt;
                pt.tag = raw.substr(tm + 1, fm - (tm + 1));
                std::wstring payload = (nextTm == std::wstring::npos)
                    ? raw.substr(fm + 1)
                    : raw.substr(fm + 1, nextTm - (fm + 1));

                size_t p = 0;
                if (p < payload.size() && payload[p] == kImgMark) {
                    size_t endI = payload.find(kImgMark, p + 1);
                    if (endI != std::wstring::npos) {
                        std::wstring joined = payload.substr(p + 1, endI - (p + 1));
                        size_t cur = 0;
                        while (cur <= joined.size()) {
                            size_t sep = joined.find(kFieldMark, cur);
                            std::wstring ip = trimW((sep == std::wstring::npos) ? joined.substr(cur) : joined.substr(cur, sep - cur));
                            if (!ip.empty()) pt.images.push_back(std::move(ip));
                            if (sep == std::wstring::npos) break;
                            cur = sep + 1;
                        }
                        p = endI + 1;
                    }
                }
                if (p < payload.size() && payload[p] == kQuoteMark) {
                    size_t endQ = payload.find(kQuoteMark, p + 1);
                    if (endQ != std::wstring::npos) {
                        pt.quote = trimW(payload.substr(p + 1, endQ - (p + 1)));
                        p = endQ + 1;
                    }
                }
                pt.body = payload.substr(p);
                out.push_back(std::move(pt));
                if (nextTm == std::wstring::npos) break;
                pos = nextTm;
            }
            return out;
        }

    public:
        void invalidate() {
            valid_ = false;
        }

        void ensureBuilt(HDC hdc, const std::wstring& rawTranscript, float width, float baseFontPx,
                         const std::wstring& fontFamily, int chatStyle, int lineSpacing) {
            if (valid_ && key_raw_ == rawTranscript && std::abs(key_w_ - width) < 0.5f &&
                std::abs(key_font_px_ - baseFontPx) < 0.1f && key_family_ == fontFamily &&
                key_chat_style_ == chatStyle && key_spacing_ == lineSpacing) {
                return;
            }

            key_raw_ = rawTranscript;
            key_w_ = width;
            key_font_px_ = baseFontPx;
            key_family_ = fontFamily;
            key_chat_style_ = chatStyle;
            key_spacing_ = lineSpacing;
            valid_ = true;
            version++;

            boxes.clear();
            segments.clear();
            math_boxes.clear();
            selectable_text.clear();
            latest_code_block.clear();
            code_copy_hits.clear();
            link_hits.clear();
            image_action_hits.clear();
            total_height = 0.0f;
            last_turn_y = 0.0f;

            meas_fonts_.ensure(fontFamily, baseFontPx);
            float lineH = (std::max)(16.0f, baseFontPx * spacingFactor(lineSpacing));
            float y = 4.0f;

            auto turns = parseTurns(rawTranscript);
            for (size_t ti = 0; ti < turns.size(); ++ti) {
                const auto& t = turns[ti];
                if (ti > 0) {
                    y += 8.0f;
                    appendSelectableNewline();
                }
                if (t.tag == L"USER" || ti == turns.size() - 1) {
                    last_turn_y = (std::max)(0.0f, y - 4.0f);
                }

                if (t.tag == L"USER") {
                    // Render attached images above user text if any
                    if (!t.images.empty()) {
                        float imgX = 6.0f;
                        float imgMaxH = 128.0f;
                        float rowMaxH = 0.0f;
                        for (const auto& ip : t.images) {
                            Gdiplus::Bitmap* bmp = nullptr;
                            int sw = 0, sh = 0;
                            float dw = 120.0f, dh = 96.0f;
                            if (Detail::ImageCache::instance().getBitmapAndDims(ip, 360, 240, bmp, sw, sh) && sw > 0 && sh > 0) {
                                float aspect = static_cast<float>(sw) / static_cast<float>(sh);
                                dh = (std::min)(imgMaxH, (std::max)(72.0f, 110.0f));
                                dw = std::clamp(dh * aspect, 76.0f, (std::min)(220.0f, width - 16.0f));
                            }
                            if (imgX + dw > width - 4.0f && imgX > 6.0f) {
                                y += rowMaxH + 8.0f;
                                imgX = 6.0f;
                                rowMaxH = 0.0f;
                            }
                            boxes.push_back({ LayoutBox::Kind::InlineImage, imgX, y, dw, dh, 8.0f, ip, L"" });
                            imgX += dw + 10.0f;
                            rowMaxH = (std::max)(rowMaxH, dh);
                        }
                        if (rowMaxH > 0.0f) y += rowMaxH + 8.0f;
                    }

                    if (!t.quote.empty()) {
                        float qtTop = y;
                        std::vector<StyledSpan> qsp;
                        splitAndPushEmoji(qsp, L"\"" + t.quote + L"\"", SpanStyle::MutedItalic);
                        float qtEnd = layoutStyledSpans(hdc, qsp, 14.0f, (std::max)(60.0f, width - 22.0f), qtTop, lineH * 0.92f);
                        boxes.push_back({ LayoutBox::Kind::QuoteBar, 4.0f, qtTop + 1.0f, 2.5f, (std::max)(12.0f, qtEnd - qtTop - 2.0f), 1.2f, L"", L"" });
                        y = qtEnd + 4.0f;
                    }

                    if (!t.body.empty()) {
                        if (chatStyle == 0) {
                            // User Pill
                            float pillTop = y;
                            size_t bIdx = boxes.size();
                            boxes.push_back({ LayoutBox::Kind::UserPill, 0.0f, pillTop, width, 0.0f, 9.0f, L"", L"" });
                            float endY = layoutMarkdownBlock(hdc, t.body, 12.0f, (std::max)(60.0f, width - 24.0f), pillTop + 7.0f, baseFontPx, lineH, false);
                            boxes[bIdx].h = (endY + 5.0f) - pillTop;
                            y = pillTop + boxes[bIdx].h + 4.0f;
                        } else if (chatStyle == 1) {
                            // Hairline
                            float endY = layoutMarkdownBlock(hdc, t.body, 4.0f, (std::max)(60.0f, width - 8.0f), y, baseFontPx, lineH, false);
                            boxes.push_back({ LayoutBox::Kind::UserHairline, 4.0f, endY + 4.0f, width - 8.0f, 1.0f, 0.0f, L"", L"" });
                            y = endY + 10.0f;
                        } else {
                            // Indented with accent bar
                            float barTop = y;
                            float endY = layoutMarkdownBlock(hdc, t.body, 12.0f, (std::max)(60.0f, width - 16.0f), y, baseFontPx, lineH, false);
                            boxes.push_back({ LayoutBox::Kind::UserAccentBar, 2.0f, barTop + 2.0f, 3.0f, (std::max)(14.0f, endY - barTop - 4.0f), 1.5f, L"", L"" });
                            y = endY + 4.0f;
                        }
                    }
                } else if (t.tag == L"INFO") {
                    float boxTop = y;
                    size_t bIdx = boxes.size();
                    boxes.push_back({ LayoutBox::Kind::InfoBanner, 0.0f, boxTop, width, 0.0f, 8.0f, L"", L"" });
                    std::vector<StyledSpan> isp;
                    splitAndPushEmoji(isp, t.body, SpanStyle::Muted);
                    float endY = layoutStyledSpans(hdc, isp, 11.0f, (std::max)(60.0f, width - 22.0f), boxTop + 7.0f, lineH * 0.96f);
                    boxes[bIdx].h = (endY + 5.0f) - boxTop;
                    y = boxTop + boxes[bIdx].h + 4.0f;
                } else if (t.tag == L"RAW") {
                    y = layoutMarkdownBlock(hdc, t.body, 4.0f, (std::max)(60.0f, width - 8.0f), y, baseFontPx, lineH, true);
                } else {
                    // AI Markdown turn
                    y = layoutMarkdownBlock(hdc, t.body, 4.0f, (std::max)(60.0f, width - 8.0f), y, baseFontPx, lineH, false);
                }
            }

            total_height = y + 8.0f;
        }

        size_t hitTestChar(float docX, float docY) const {
            if (segments.empty()) return 0;

            const LayoutSegment* best = nullptr;
            float bestDist = 1e9f;

            for (const auto& seg : segments) {
                float dy = 0.0f;
                if (docY < seg.y) dy = seg.y - docY;
                else if (docY > seg.y + seg.h) dy = docY - (seg.y + seg.h);

                float dx = 0.0f;
                if (docX < seg.x) dx = seg.x - docX;
                else if (docX > seg.x + seg.w) dx = docX - (seg.x + seg.w);

                float dist = dy * 100.0f + dx;
                if (dist < bestDist) {
                    bestDist = dist;
                    best = &seg;
                }
            }
            if (!best || best->char_xs.empty()) return 0;

            float relX = docX - best->x;
            if (best->style == SpanStyle::Emoji) {
                size_t snap = (relX >= best->w * 0.5f) ? best->text.size() : 0;
                return (std::min)(selectable_text.size(), best->sel_start + snap);
            }
            size_t bestOff = 0;
            float bestXDiff = 1e9f;
            for (size_t i = 0; i < best->char_xs.size(); ++i) {
                float d = std::abs(best->char_xs[i] - relX);
                if (d < bestXDiff) {
                    bestXDiff = d;
                    bestOff = i;
                }
            }
            return (std::min)(selectable_text.size(), best->sel_start + bestOff);
        }

        std::pair<size_t, size_t> wordBoundsAt(size_t idx) const {
            if (selectable_text.empty()) return { 0, 0 };
            size_t n = selectable_text.size();
            size_t p = (std::min)(idx, n > 0 ? n - 1 : 0);
            auto isWord = [](wchar_t c) { return iswalnum(c) || c == L'_'; };
            size_t a = p, b = p;
            if (isWord(selectable_text[p])) {
                while (a > 0 && isWord(selectable_text[a - 1])) a--;
                while (b < n && isWord(selectable_text[b])) b++;
            } else {
                while (a > 0 && !iswspace(selectable_text[a - 1]) && !isWord(selectable_text[a - 1])) a--;
                while (b < n && !iswspace(selectable_text[b]) && !isWord(selectable_text[b])) b++;
            }
            return { a, b };
        }

        std::wstring getSelectedText(size_t a, size_t b) const {
            if (a == b || selectable_text.empty()) return L"";
            size_t s = (std::min)(a, b);
            size_t e = (std::min)(selectable_text.size(), (std::max)(a, b));
            return (e > s) ? selectable_text.substr(s, e - s) : L"";
        }

        bool getSelectionViewportRect(size_t a, size_t b, float scrollY, RECT& outRel) const {
            if (a == b || segments.empty()) return false;
            size_t s = (std::min)(a, b);
            size_t e = (std::max)(a, b);
            bool found = false;
            float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;

            for (const auto& seg : segments) {
                if (seg.sel_end <= s || seg.sel_start >= e) continue;
                size_t lo = (std::max)(s, seg.sel_start) - seg.sel_start;
                size_t hi = (std::min)(e, seg.sel_end) - seg.sel_start;
                if (lo >= seg.char_xs.size() || hi >= seg.char_xs.size()) continue;
                float x1 = seg.x + seg.char_xs[lo];
                float x2 = seg.x + seg.char_xs[hi];
                float y1 = seg.y - scrollY;
                float y2 = seg.y + seg.h - scrollY;
                minX = (std::min)(minX, x1);
                minY = (std::min)(minY, y1);
                maxX = (std::max)(maxX, x2);
                maxY = (std::max)(maxY, y2);
                found = true;
            }
            if (!found) return false;
            outRel = {
                static_cast<LONG>(std::floor(minX)),
                static_cast<LONG>(std::floor(minY)),
                static_cast<LONG>(std::ceil(maxX)),
                static_cast<LONG>(std::ceil(maxY))
            };
            return true;
        }
    };

    // ==================== CLEARTYPE VIEWPORT CACHE ====================
    struct ViewportCache {
        uint32_t* bits = nullptr;
        int w = 0;
        int h = 0;

    private:
        HDC dc_ = nullptr;
        HBITMAP bmp_ = nullptr;
        HBITMAP old_ = nullptr;
        ID2D1DCRenderTarget* d2d_rt_ = nullptr;
        ID2D1SolidColorBrush* d2d_brush_ = nullptr;
        std::unordered_map<int, IDWriteTextFormat*> dw_draw_fmts_;
        FontBucket fonts_;
        QpMath::MathFontPool math_fonts_;

        void destroyD2DTarget() {
            if (d2d_brush_) { d2d_brush_->Release(); d2d_brush_ = nullptr; }
            if (d2d_rt_) { d2d_rt_->Release(); d2d_rt_ = nullptr; }
            for (auto& kv : dw_draw_fmts_) {
                if (kv.second) kv.second->Release();
            }
            dw_draw_fmts_.clear();
        }

        bool ensureD2DTarget() {
            if (d2d_rt_ && d2d_brush_) return true;
            ID2D1Factory* fac = Detail::getSharedD2DFactory();
            if (!fac) return false;
            D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                96.0f, 96.0f,
                D2D1_RENDER_TARGET_USAGE_NONE,
                D2D1_FEATURE_LEVEL_DEFAULT
            );
            if (FAILED(fac->CreateDCRenderTarget(&props, &d2d_rt_)) || !d2d_rt_) {
                destroyD2DTarget();
                return false;
            }
            if (FAILED(d2d_rt_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &d2d_brush_)) || !d2d_brush_) {
                destroyD2DTarget();
                return false;
            }
            return true;
        }

        IDWriteTextFormat* getDrawEmojiFmt(float basePx, uint8_t tier) {
            float epx = basePx;
            if (tier == 1) epx = basePx * 1.24f;
            else if (tier == 2) epx = basePx * 1.12f;
            else if (tier == 3) epx = basePx * 1.04f;
            else if (tier == 4) epx = (std::max)(10.5f, basePx - 1.5f);

            int key = (std::max)(10, static_cast<int>(std::round(epx)));
            auto it = dw_draw_fmts_.find(key);
            if (it != dw_draw_fmts_.end()) return it->second;
            IDWriteFactory* dw = Detail::getSharedDWriteFactory();
            if (!dw) return nullptr;
            IDWriteTextFormat* fmt = nullptr;
            if (FAILED(dw->CreateTextFormat(L"Segoe UI Emoji", nullptr,
                    DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                    static_cast<float>(key), L"", &fmt)) || !fmt) {
                return nullptr;
            }
            fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            dw_draw_fmts_[key] = fmt;
            return fmt;
        }

        bool valid_ = false;
        uint64_t last_ver_ = 0;
        int last_scroll_px_ = -999999;
        COLORREF last_bg_ = 0;
        COLORREF last_acc_ = 0;
        COLORREF last_fg_ = 0;
        std::wstring last_copied_;
        size_t last_sel_a_ = 0;
        size_t last_sel_b_ = 0;

        bool ensureSurface(HDC refDC, int nw, int nh) {
            if (dc_ && bmp_ && bits && w == nw && h == nh) return true;
            destroy();
            if (nw <= 0 || nh <= 0) return false;
            dc_ = CreateCompatibleDC(refDC);
            if (!dc_) return false;

            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = nw;
            bmi.bmiHeader.biHeight = -nh;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;

            void* rawBits = nullptr;
            bmp_ = CreateDIBSection(dc_, &bmi, DIB_RGB_COLORS, &rawBits, nullptr, 0);
            if (!bmp_ || !rawBits) {
                destroy();
                return false;
            }
            old_ = static_cast<HBITMAP>(SelectObject(dc_, bmp_));
            bits = static_cast<uint32_t*>(rawBits);
            w = nw;
            h = nh;
            return true;
        }

    public:
        ~ViewportCache() { destroy(); }

        void invalidate() {
            valid_ = false;
        }

        void destroy() {
            destroyD2DTarget();
            if (dc_) {
                if (old_) SelectObject(dc_, old_);
                if (bmp_) DeleteObject(bmp_);
                DeleteDC(dc_);
            }
            dc_ = nullptr;
            bmp_ = nullptr;
            old_ = nullptr;
            bits = nullptr;
            w = 0;
            h = 0;
            valid_ = false;
            fonts_.destroy();
            math_fonts_.destroy();
        }

        void ensureRendered(HDC refDC, DocumentLayout& layout, int viewW, int viewH,
                            float scrollY, const AppConfig& cfg,
                            const std::wstring& copiedCodeSnippet,
                            size_t selAnchor, size_t selPos) {
            int scrollPx = static_cast<int>(std::round(scrollY));
            COLORREF fgCol = cfg.effectiveTextColor();
            if (valid_ && bits && w == viewW && h == viewH &&
                last_ver_ == layout.version && last_scroll_px_ == scrollPx &&
                last_bg_ == cfg.bg_color && last_acc_ == cfg.accent_color && last_fg_ == fgCol &&
                last_copied_ == copiedCodeSnippet && last_sel_a_ == selAnchor && last_sel_b_ == selPos) {
                return;
            }

            if (!ensureSurface(refDC, viewW, viewH)) return;

            valid_ = true;
            last_ver_ = layout.version;
            last_scroll_px_ = scrollPx;
            last_bg_ = cfg.bg_color;
            last_acc_ = cfg.accent_color;
            last_fg_ = fgCol;
            last_copied_ = copiedCodeSnippet;
            last_sel_a_ = selAnchor;
            last_sel_b_ = selPos;

            layout.code_copy_hits.clear();
            layout.link_hits.clear();
            layout.image_action_hits.clear();

            float baseFontPx = (std::max)(12.0f, static_cast<float>(cfg.font_size) - 2.0f);
            fonts_.ensure(cfg.font_family, baseFontPx);

            bool isLight = cfg.isLightTheme();
            COLORREF bgCol  = cfg.bg_color;
            COLORREF accCol = cfg.accent_color;
            COLORREF mutCol = cfg.effectiveMutedColor();
            COLORREF pillBg = isLight ? blendColor(bgCol, accCol, 28) : blendColor(bgCol, RGB(255, 255, 255), 18);
            COLORREF codeBg = isLight ? blendColor(bgCol, RGB(0, 0, 0), 14) : blendColor(bgCol, RGB(0, 0, 0), 72);
            COLORREF codeHdrBg = isLight ? blendColor(bgCol, RGB(0, 0, 0), 24) : blendColor(bgCol, RGB(255, 255, 255), 12);
            COLORREF inlineCodeBg = isLight ? blendColor(bgCol, RGB(0, 0, 0), 20) : blendColor(bgCol, RGB(255, 255, 255), 22);
            COLORREF tableBg = isLight ? blendColor(bgCol, RGB(0, 0, 0), 8) : blendColor(bgCol, RGB(255, 255, 255), 10);
            COLORREF tableHdrBg = isLight ? blendColor(bgCol, accCol, 32) : blendColor(bgCol, accCol, 36);
            COLORREF infoBg = isLight ? blendColor(bgCol, accCol, 20) : blendColor(bgCol, RGB(255, 255, 255), 14);
            COLORREF linkCol = isLight ? blendColor(accCol, RGB(0, 0, 0), 35) : blendColor(accCol, RGB(255, 255, 255), 55);
            COLORREF mathCol = isLight ? blendColor(fgCol, accCol, 42) : blendColor(fgCol, accCol, 34);
            COLORREF selBg = isLight ? blendColor(bgCol, accCol, 85) : blendColor(bgCol, accCol, 95);

            // Store deferred labels to draw cleanly in the GDI ClearType text pass
            struct BadgeText {
                RECT rc;
                std::wstring text;
                COLORREF col;
                int align;
            };
            std::vector<BadgeText> badgeTexts;

            // ==================== PASS 1: GDI+ BOXES, BORDERS, IMAGES & HIGHLIGHTS ====================
            {
                Gdiplus::Bitmap canvas(viewW, viewH, viewW * 4, PixelFormat32bppPARGB, reinterpret_cast<BYTE*>(bits));
                Gdiplus::Graphics g(&canvas);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
                g.Clear(toGdipColor(bgCol, 255));

                for (const auto& bx : layout.boxes) {
                    float by = bx.y - scrollY;
                    if (by + bx.h < -8.0f || by > static_cast<float>(viewH) + 8.0f) continue;

                    switch (bx.kind) {
                    case LayoutBox::Kind::UserPill: {
                        Gdiplus::GraphicsPath p;
                        addRoundedPath(p, bx.x, by, bx.w, bx.h, bx.r);
                        Gdiplus::SolidBrush br(toGdipColor(pillBg, 255));
                        Gdiplus::Pen pen(toGdipColor(accCol, 65), 1.0f);
                        g.FillPath(&br, &p);
                        g.DrawPath(&pen, &p);
                        break;
                    }
                    case LayoutBox::Kind::UserHairline:
                    case LayoutBox::Kind::HorizontalRule: {
                        Gdiplus::Pen pen(Gdiplus::Color(isLight ? 38 : 34, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                        g.DrawLine(&pen, bx.x, by, bx.x + bx.w, by);
                        break;
                    }
                    case LayoutBox::Kind::UserAccentBar:
                    case LayoutBox::Kind::QuoteBar: {
                        Gdiplus::GraphicsPath p;
                        addRoundedPath(p, bx.x, by, bx.w, bx.h, bx.r);
                        Gdiplus::SolidBrush br(toGdipColor(accCol, bx.kind == LayoutBox::Kind::UserAccentBar ? 230 : 175));
                        g.FillPath(&br, &p);
                        break;
                    }
                    case LayoutBox::Kind::InfoBanner: {
                        Gdiplus::GraphicsPath p;
                        addRoundedPath(p, bx.x, by, bx.w, bx.h, bx.r);
                        Gdiplus::SolidBrush br(toGdipColor(infoBg, 255));
                        Gdiplus::Pen pen(Gdiplus::Color(isLight ? 36 : 32, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                        g.FillPath(&br, &p);
                        g.DrawPath(&pen, &p);
                        break;
                    }
                    case LayoutBox::Kind::MathBlock: {
                        Gdiplus::GraphicsPath p;
                        addRoundedPath(p, bx.x, by, bx.w, bx.h, bx.r);
                        COLORREF mBg = isLight ? blendColor(bgCol, accCol, 14) : blendColor(bgCol, RGB(255, 255, 255), 10);
                        Gdiplus::SolidBrush br(toGdipColor(mBg, 255));
                        Gdiplus::Pen pen(Gdiplus::Color(isLight ? 32 : 28, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                        g.FillPath(&br, &p);
                        g.DrawPath(&pen, &p);
                        Gdiplus::SolidBrush bar(toGdipColor(accCol, 170));
                        g.FillRectangle(&bar, bx.x + 1.0f, by + 4.0f, 2.5f, (std::max)(8.0f, bx.h - 8.0f));
                        break;
                    }
                    case LayoutBox::Kind::CodeCard: {
                        Gdiplus::GraphicsPath p;
                        addRoundedPath(p, bx.x, by, bx.w, bx.h, bx.r);
                        Gdiplus::SolidBrush br(toGdipColor(codeBg, 255));
                        g.FillPath(&br, &p);

                        // Top header bar
                        Gdiplus::GraphicsState st = g.Save();
                        g.SetClip(&p, Gdiplus::CombineModeIntersect);
                        Gdiplus::SolidBrush hbr(toGdipColor(codeHdrBg, 255));
                        g.FillRectangle(&hbr, bx.x, by, bx.w, 26.0f);
                        g.Restore(st);

                        Gdiplus::Pen borderPen(Gdiplus::Color(isLight ? 42 : 40, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                        g.DrawPath(&borderPen, &p);

                        // Language label (left)
                        badgeTexts.push_back({
                            { static_cast<LONG>(bx.x + 10.0f), static_cast<LONG>(by), static_cast<LONG>(bx.x + bx.w - 72.0f), static_cast<LONG>(by + 26.0f) },
                            bx.label, mutCol, 0
                        });

                        // Copy / Copied button (right)
                        bool copied = (!copiedCodeSnippet.empty() && copiedCodeSnippet == bx.code_body);
                        float btnW = copied ? 58.0f : 48.0f;
                        float btnH = 19.0f;
                        float btnX = bx.x + bx.w - btnW - 7.0f;
                        float btnY = by + 3.5f;
                        Gdiplus::GraphicsPath bp;
                        addRoundedPath(bp, btnX, btnY, btnW, btnH, 5.0f);
                        Gdiplus::SolidBrush bBg(copied ? toGdipColor(accCol, 65) : Gdiplus::Color(24, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                        Gdiplus::Pen bPen(copied ? toGdipColor(accCol, 165) : Gdiplus::Color(44, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                        g.FillPath(&bBg, &bp);
                        g.DrawPath(&bPen, &bp);

                        RECT hitRc{ static_cast<LONG>(btnX), static_cast<LONG>(btnY), static_cast<LONG>(btnX + btnW), static_cast<LONG>(btnY + btnH) };
                        layout.code_copy_hits.push_back({ hitRc, bx.code_body });
                        badgeTexts.push_back({ hitRc, copied ? L"Copied" : L"Copy", copied ? accCol : fgCol, 1 });
                        break;
                    }
                    case LayoutBox::Kind::TableBg: {
                        Gdiplus::GraphicsPath p;
                        addRoundedPath(p, bx.x, by, bx.w, bx.h, bx.r);
                        Gdiplus::SolidBrush br(toGdipColor(tableBg, 255));
                        Gdiplus::Pen pen(Gdiplus::Color(isLight ? 40 : 38, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                        g.FillPath(&br, &p);
                        g.DrawPath(&pen, &p);
                        break;
                    }
                    case LayoutBox::Kind::TableHeaderBg: {
                        Gdiplus::GraphicsPath p;
                        addTopRoundedPath(p, bx.x + 0.5f, by + 0.5f, bx.w - 1.0f, bx.h - 0.5f, bx.r);
                        Gdiplus::SolidBrush br(toGdipColor(tableHdrBg, 255));
                        g.FillPath(&br, &p);
                        break;
                    }
                    case LayoutBox::Kind::TableGridLine: {
                        Gdiplus::Pen pen(Gdiplus::Color(isLight ? 30 : 28, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                        g.DrawLine(&pen, bx.x + 1.0f, by, bx.x + bx.w - 1.0f, by);
                        break;
                    }
                    case LayoutBox::Kind::InlineImage: {
                        drawRoundedImage(g, bx.label, bx.x, by, bx.w, bx.h, bx.r, true, 320, 220);
                        Gdiplus::GraphicsPath ip;
                        addRoundedPath(ip, bx.x, by, bx.w, bx.h, bx.r);
                        Gdiplus::Pen iPen(toGdipColor(accCol, 85), 1.0f);
                        g.DrawPath(&iPen, &ip);

                        // Bottom-right Copy / Open mini overlay buttons
                        bool copiedImg = (!copiedCodeSnippet.empty() && copiedCodeSnippet == bx.label);
                        float bH = 18.0f;
                        float openW = 36.0f;
                        float copyW = copiedImg ? 46.0f : 36.0f;
                        float oX = bx.x + bx.w - openW - 4.0f;
                        float cX = oX - copyW - 4.0f;
                        float bY = by + bx.h - bH - 4.0f;

                        auto drawImgBtn = [&](float rx, float rw, const wchar_t* lbl, bool isOpen) {
                            Gdiplus::GraphicsPath bp;
                            addRoundedPath(bp, rx, bY, rw, bH, 5.0f);
                            Gdiplus::SolidBrush bBg(Gdiplus::Color(205, 18, 20, 26));
                            g.FillPath(&bBg, &bp);
                            RECT rc{ static_cast<LONG>(rx), static_cast<LONG>(bY), static_cast<LONG>(rx + rw), static_cast<LONG>(bY + bH) };
                            layout.image_action_hits.push_back({ rc, bx.label, isOpen });
                            badgeTexts.push_back({ rc, lbl, RGB(242, 244, 250), 1 });
                        };
                        if (bx.w >= 96.0f) {
                            drawImgBtn(cX, copyW, copiedImg ? L"Copied" : L"Copy", false);
                            drawImgBtn(oX, openW, L"Open", true);
                        }
                        break;
                    }
                    }
                }

                // Inline code pills & text selection highlights
                size_t selS = (std::min)(selAnchor, selPos);
                size_t selE = (std::max)(selAnchor, selPos);
                bool hasSel = (selS != selE);

                for (const auto& seg : layout.segments) {
                    float sy = seg.y - scrollY;
                    if (sy + seg.h < -4.0f || sy > static_cast<float>(viewH) + 4.0f) continue;

                    if (seg.style == SpanStyle::Code) {
                        Gdiplus::GraphicsPath cp;
                        addRoundedPath(cp, seg.x, sy + 1.0f, seg.w, seg.h - 2.0f, 4.0f);
                        Gdiplus::SolidBrush cBr(toGdipColor(inlineCodeBg, 255));
                        g.FillPath(&cBr, &cp);
                    }

                    if (seg.math_box_idx >= 0 && seg.math_box_idx < static_cast<int>(layout.math_boxes.size())) {
                        QpMath::drawMathVectors(g, layout.math_boxes[seg.math_box_idx], seg.x, sy, mathCol);
                    }

                    if (hasSel && seg.sel_end > selS && seg.sel_start < selE) {
                        size_t lo = (std::max)(selS, seg.sel_start) - seg.sel_start;
                        size_t hi = (std::min)(selE, seg.sel_end) - seg.sel_start;
                        if (lo < seg.char_xs.size() && hi < seg.char_xs.size()) {
                            float hx1 = seg.x + seg.char_xs[lo];
                            float hx2 = seg.x + seg.char_xs[hi];
                            Gdiplus::SolidBrush sBr(toGdipColor(selBg, 210));
                            g.FillRectangle(&sBr, hx1, sy, (std::max)(2.0f, hx2 - hx1), seg.h);
                        }
                    }
                }
            }

            // ==================== PASS 2: CRISP GDI CLEARTYPE TEXT ====================
            {
                int saved = SaveDC(dc_);
                SetBkMode(dc_, TRANSPARENT);
                RECT fullClip{ 0, 0, viewW, viewH };

                for (const auto& seg : layout.segments) {
                    if (seg.style == SpanStyle::Emoji) continue;
                    float sy = seg.y - scrollY;
                    if (sy + seg.h < -4.0f || sy > static_cast<float>(viewH) + 4.0f) continue;

                    if (seg.math_box_idx >= 0 && seg.math_box_idx < static_cast<int>(layout.math_boxes.size())) {
                        QpMath::drawMathTexts(dc_, math_fonts_, layout.math_boxes[seg.math_box_idx],
                            seg.x, sy, mathCol, fullClip);
                        continue;
                    }

                    HFONT font = fonts_.fontFor(seg.style);
                    COLORREF col = fgCol;
                    if (seg.style == SpanStyle::Link) col = linkCol;
                    else if (seg.style == SpanStyle::Math || seg.style == SpanStyle::MathBold) col = mathCol;
                    else if (seg.style == SpanStyle::Muted || seg.style == SpanStyle::MutedItalic || seg.style == SpanStyle::Strike) col = mutCol;
                    else if (seg.style == SpanStyle::Code) col = isLight ? blendColor(accCol, RGB(0, 0, 0), 65) : blendColor(accCol, RGB(255, 255, 255), 110);

                    HGDIOBJ oldF = SelectObject(dc_, font);
                    SetTextColor(dc_, col);

                    SIZE sz{};
                    GetTextExtentPoint32W(dc_, seg.text.c_str(), static_cast<int>(seg.text.size()), &sz);
                    int drawX = static_cast<int>(std::round(seg.x + (seg.style == SpanStyle::Code ? 4.0f : 0.0f)));
                    int drawY = static_cast<int>(std::round(sy + (seg.h - sz.cy) * 0.5f));

                    ExtTextOutW(dc_, drawX, drawY, ETO_CLIPPED, &fullClip,
                        seg.text.c_str(), static_cast<UINT>(seg.text.size()), nullptr);

                    if (seg.style == SpanStyle::Link) {
                        HPEN uPen = CreatePen(PS_SOLID, 1, col);
                        HGDIOBJ oldP = SelectObject(dc_, uPen);
                        int uy = drawY + sz.cy - 1;
                        MoveToEx(dc_, drawX, uy, nullptr);
                        LineTo(dc_, drawX + sz.cx, uy);
                        SelectObject(dc_, oldP);
                        DeleteObject(uPen);

                        RECT lrc{ drawX, static_cast<LONG>(std::floor(sy)), drawX + sz.cx, static_cast<LONG>(std::ceil(sy + seg.h)) };
                        layout.link_hits.push_back({ lrc, seg.url });
                    } else if (seg.style == SpanStyle::Strike) {
                        HPEN sPen = CreatePen(PS_SOLID, 1, col);
                        HGDIOBJ oldP = SelectObject(dc_, sPen);
                        int midY = drawY + sz.cy / 2;
                        MoveToEx(dc_, drawX, midY, nullptr);
                        LineTo(dc_, drawX + sz.cx, midY);
                        SelectObject(dc_, oldP);
                        DeleteObject(sPen);
                    }

                    SelectObject(dc_, oldF);
                }

                // Draw code header language & Copy/Open badge texts
                HGDIOBJ oldF = SelectObject(dc_, fonts_.small_ui);
                for (const auto& bt : badgeTexts) {
                    SetTextColor(dc_, bt.col);
                    SIZE sz{};
                    GetTextExtentPoint32W(dc_, bt.text.c_str(), static_cast<int>(bt.text.size()), &sz);
                    int dx = bt.rc.left;
                    if (bt.align == 1) dx = bt.rc.left + ((bt.rc.right - bt.rc.left) - sz.cx) / 2;
                    int dy = bt.rc.top + ((bt.rc.bottom - bt.rc.top) - sz.cy) / 2;
                    ExtTextOutW(dc_, dx, dy, ETO_CLIPPED, &bt.rc, bt.text.c_str(), static_cast<UINT>(bt.text.size()), nullptr);
                }
                SelectObject(dc_, oldF);

                RestoreDC(dc_, saved);
            }

            // ==================== PASS 2.5: DIRECT2D + DIRECTWRITE COLOR EMOJIS ====================
            // Restore opaque alpha BEFORE Direct2D BindDC because GDI ExtTextOutW zeroes alpha on touched pixels!
            GdiFlush();
            const size_t totalPxAll = static_cast<size_t>(viewW) * static_cast<size_t>(viewH);
            for (size_t i = 0; i < totalPxAll; ++i) {
                bits[i] |= 0xFF000000u;
            }

            bool hasVisibleEmoji = false;
            for (const auto& seg : layout.segments) {
                if (seg.style != SpanStyle::Emoji) continue;
                float sy = seg.y - scrollY;
                if (sy + seg.h >= -4.0f && sy <= static_cast<float>(viewH) + 4.0f) {
                    hasVisibleEmoji = true;
                    break;
                }
            }
            if (hasVisibleEmoji) {
                IDWriteFactory* dw = Detail::getSharedDWriteFactory();
                if (dw && ensureD2DTarget()) {
                    RECT bindRc{ 0, 0, viewW, viewH };
                    if (SUCCEEDED(d2d_rt_->BindDC(dc_, &bindRc))) {
                        d2d_brush_->SetColor(D2D1::ColorF(
                            GetRValue(fgCol) / 255.0f,
                            GetGValue(fgCol) / 255.0f,
                            GetBValue(fgCol) / 255.0f,
                            1.0f
                        ));
                        d2d_rt_->BeginDraw();
                        d2d_rt_->SetTransform(D2D1::Matrix3x2F::Identity());
                        for (const auto& seg : layout.segments) {
                            if (seg.style != SpanStyle::Emoji) continue;
                            float sy = seg.y - scrollY;
                            if (sy + seg.h < -4.0f || sy > static_cast<float>(viewH) + 4.0f) continue;
                            if (IDWriteTextFormat* fmt = getDrawEmojiFmt(baseFontPx, seg.size_tier)) {
                                IDWriteTextLayout* tl = nullptr;
                                if (SUCCEEDED(dw->CreateTextLayout(
                                        seg.text.c_str(), static_cast<UINT32>(seg.text.size()),
                                        fmt, seg.w + 4.0f, seg.h, &tl)) && tl) {
                                    d2d_rt_->DrawTextLayout(
                                        D2D1::Point2F(seg.x - 2.0f, sy),
                                        tl,
                                        d2d_brush_,
                                        static_cast<D2D1_DRAW_TEXT_OPTIONS>(
                                            D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT |
                                            D2D1_DRAW_TEXT_OPTIONS_CLIP)
                                    );
                                    tl->Release();
                                }
                            }
                        }
                        HRESULT endHr = d2d_rt_->EndDraw();
                        if (endHr == D2DERR_RECREATE_TARGET) {
                            destroyD2DTarget();
                        }
                    }
                } else {
                    int savedFb = SaveDC(dc_);
                    SetBkMode(dc_, TRANSPARENT);
                    RECT fbClip{ 0, 0, viewW, viewH };
                    HFONT fbFont = CreateFontW(-static_cast<int>(std::round(baseFontPx)), 0, 0, 0,
                        FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI Emoji");
                    HGDIOBJ oldFb = SelectObject(dc_, fbFont ? fbFont : fonts_.normal);
                    SetTextColor(dc_, fgCol);
                    for (const auto& seg : layout.segments) {
                        if (seg.style != SpanStyle::Emoji) continue;
                        float sy = seg.y - scrollY;
                        if (sy + seg.h < -4.0f || sy > static_cast<float>(viewH) + 4.0f) continue;
                        ExtTextOutW(dc_, static_cast<int>(std::round(seg.x)), static_cast<int>(std::round(sy)),
                            ETO_CLIPPED, &fbClip, seg.text.c_str(), static_cast<UINT>(seg.text.size()), nullptr);
                    }
                    SelectObject(dc_, oldFb);
                    if (fbFont) DeleteObject(fbFont);
                    RestoreDC(dc_, savedFb);
                }
                GdiFlush();
                for (size_t i = 0; i < totalPxAll; ++i) {
                    bits[i] |= 0xFF000000u;
                }
            }
        }
    };

} // namespace QpMarkdown
