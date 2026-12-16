#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <string>
#include <vector>
#include <list>
#include <unordered_map>
#include <mutex>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <cstdint>
#include <cstring>
#include "config.h"
#include "line_icons.h"

namespace QpMarkdown {

    static constexpr wchar_t kImgMark   = 0x1C;
    static constexpr wchar_t kQuoteMark = 0x1D;
    static constexpr wchar_t kTurnMark  = 0x1E;
    static constexpr wchar_t kFieldMark = 0x1F;

    struct InlineSpan {
        std::wstring text;
        bool bold = false;
        bool italic = false;
        bool code = false;
        bool strike = false;
        bool link = false;
        int script = 0; // 0 = normal, 1 = superscript, -1 = subscript
        std::wstring url;
    };

    struct LayoutSeg {
        std::wstring text;
        float x = 0.0f;
        float w = 0.0f;
        bool bold = false;
        bool italic = false;
        bool code = false;
        bool strike = false;
        bool link = false;
        int script = 0;
        std::wstring url;
    };

    struct LayoutLine {
        float y = 0.0f;
        float h = 0.0f;
        std::vector<LayoutSeg> segs;
    };

    struct MathElem {
        bool is_frac = false;
        float x = 0.0f;
        float w = 0.0f;
        std::vector<LayoutSeg> segs;
        std::vector<LayoutSeg> num_segs;
        std::vector<LayoutSeg> den_segs;
        float num_w = 0.0f;
        float den_w = 0.0f;
    };

    struct MathRow {
        float y = 0.0f;
        float h = 0.0f;
        float total_w = 0.0f;
        std::vector<MathElem> elems;
        std::wstring plain_text;
    };

    struct TableRowLayout {
        bool is_header = false;
        float y = 0.0f;
        float h = 0.0f;
        std::vector<std::vector<LayoutLine>> cells;
    };

    enum class BlockKind {
        UserTurn,
        InfoNote,
        Heading,
        Paragraph,
        ListItem,
        Blockquote,
        CodeBlock,
        MathBlock,
        Table,
        Divider,
        ImageCard
    };

    struct LayoutBlock {
        BlockKind kind = BlockKind::Paragraph;
        float y = 0.0f;
        float h = 0.0f;
        float indent = 0.0f;
        float pill_w = 0.0f;
        int level = 0;              // Heading level 1..6, list nest px, or callout type (0=normal,1=NOTE,2=TIP,3=WARNING)
        int checkbox = 0;           // 0 = none, 1 = unchecked [ ], 2 = checked [x]
        std::wstring label;
        std::wstring raw_code;      // Code, LaTeX snippet, or ImageCard file path
        std::wstring quote_excerpt; // Optional quoted reference inside UserTurn
        std::vector<LayoutLine> quote_lines;
        float quote_h = 0.0f;
        std::vector<std::wstring> images; // Attached thumbnails inside UserTurn
        float img_strip_h = 0.0f;
        float img_w = 0.0f;         // Fitted width for ImageCard
        float img_h = 0.0f;         // Fitted height for ImageCard
        std::vector<LayoutLine> lines;
        std::vector<MathRow> math_rows;
        std::vector<float> col_widths;
        std::vector<TableRowLayout> table_rows;
    };

    struct CodeCopyHit {
        std::wstring code;
        RECT rc{}; // Relative to chat viewport
    };

    struct LinkHit {
        std::wstring url;
        RECT rc{}; // Relative to chat viewport
    };

    struct ImageActionHit {
        std::wstring path;
        bool is_open = false; // false = Copy Image, true = Open Image
        RECT rc{};            // Relative to chat viewport
    };

    struct SelLine {
        float doc_x = 0.0f;
        float doc_y = 0.0f;
        float h = 0.0f;
        size_t text_start = 0;
        std::wstring text;
        std::vector<float> char_xs; // size == text.size() + 1, offsets from doc_x
    };

    inline COLORREF blendColor(COLORREF base, COLORREF ov, int alpha255) {
        int a = std::clamp(alpha255, 0, 255);
        int inv = 255 - a;
        int r = (GetRValue(base) * inv + GetRValue(ov) * a) / 255;
        int g = (GetGValue(base) * inv + GetGValue(ov) * a) / 255;
        int b = (GetBValue(base) * inv + GetBValue(ov) * a) / 255;
        return RGB(std::clamp(r, 0, 255), std::clamp(g, 0, 255), std::clamp(b, 0, 255));
    }

    inline Gdiplus::Color toGdipColor(COLORREF c, int alpha255 = 255) {
        return Gdiplus::Color(
            static_cast<BYTE>(std::clamp(alpha255, 0, 255)),
            GetRValue(c), GetGValue(c), GetBValue(c)
        );
    }

    inline void addRoundedPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
        if (w <= 0.5f || h <= 0.5f) return;
        if (r <= 0.5f) {
            path.AddRectangle(Gdiplus::RectF(x, y, w, h));
            return;
        }
        float d = std::min(r * 2.0f, std::min(w, h));
        path.AddArc(x, y, d, d, 180, 90);
        path.AddArc(x + w - d, y, d, d, 270, 90);
        path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
        path.AddArc(x, y + h - d, d, d, 90, 90);
        path.CloseFigure();
    }

    inline void configureTypographicFormat(Gdiplus::StringFormat& fmt) {
        fmt.SetFormatFlags(
            fmt.GetFormatFlags()
            | Gdiplus::StringFormatFlagsMeasureTrailingSpaces
            | Gdiplus::StringFormatFlagsNoWrap
        );
    }

    // ==================== LOW-RAM SCALED IMAGE THUMBNAIL LRU CACHE ====================
    // Stores only scaled 32bpp BGRA pixel bytes (zero GDI+ objects kept alive across GdiplusShutdown)
    class ImageCache {
        static constexpr size_t kMaxEntries = 36;

    public:
        struct Entry {
            bool valid = false;
            int w = 0;
            int h = 0;
            int orig_w = 0;
            int orig_h = 0;
            std::vector<uint8_t> bgra;
        };

    private:
        std::mutex mtx_;
        std::list<std::wstring> lru_;
        std::unordered_map<std::wstring, std::pair<Entry, std::list<std::wstring>::iterator>> map_;

        void putLocked(const std::wstring& key, Entry&& e) {
            auto it = map_.find(key);
            if (it != map_.end()) {
                lru_.erase(it->second.second);
                lru_.push_front(key);
                it->second = { std::move(e), lru_.begin() };
                return;
            }
            if (map_.size() >= kMaxEntries && !lru_.empty()) {
                map_.erase(lru_.back());
                lru_.pop_back();
            }
            lru_.push_front(key);
            map_[key] = { std::move(e), lru_.begin() };
        }

    public:
        static ImageCache& instance() {
            static ImageCache* inst = new ImageCache();
            return *inst;
        }

        bool getScaled(const std::wstring& path, int maxW, int maxH, Entry& out) {
            if (path.empty() || maxW <= 0 || maxH <= 0) return false;
            std::wstring key = path + L"|" + std::to_wstring(maxW) + L"x" + std::to_wstring(maxH);
            {
                std::lock_guard<std::mutex> lock(mtx_);
                auto it = map_.find(key);
                if (it != map_.end()) {
                    lru_.erase(it->second.second);
                    lru_.push_front(key);
                    it->second.second = lru_.begin();
                    if (!it->second.first.valid) return false;
                    out = it->second.first;
                    return true;
                }
            }

            Entry built;
            Gdiplus::Bitmap src(path.c_str());
            if (src.GetLastStatus() == Gdiplus::Ok && src.GetWidth() > 0 && src.GetHeight() > 0) {
                int sw = static_cast<int>(src.GetWidth());
                int sh = static_cast<int>(src.GetHeight());
                built.orig_w = sw;
                built.orig_h = sh;

                double scale = std::min(1.0, std::min(static_cast<double>(maxW) / sw, static_cast<double>(maxH) / sh));
                int dw = std::max(1, static_cast<int>(std::round(sw * scale)));
                int dh = std::max(1, static_cast<int>(std::round(sh * scale)));

                Gdiplus::Bitmap scaled(dw, dh, PixelFormat32bppARGB);
                {
                    Gdiplus::Graphics g(&scaled);
                    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);
                    g.DrawImage(&src, 0, 0, dw, dh);
                }

                Gdiplus::Rect lockRc(0, 0, dw, dh);
                Gdiplus::BitmapData bd{};
                if (scaled.LockBits(&lockRc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) == Gdiplus::Ok) {
                    built.w = dw;
                    built.h = dh;
                    built.bgra.resize(static_cast<size_t>(dw) * static_cast<size_t>(dh) * 4);
                    const uint8_t* srcBase = static_cast<const uint8_t*>(bd.Scan0);
                    for (int y = 0; y < dh; ++y) {
                        const uint8_t* rowPtr = (bd.Stride >= 0)
                            ? (srcBase + static_cast<size_t>(y) * static_cast<size_t>(bd.Stride))
                            : (srcBase + static_cast<size_t>(dh - 1 - y) * static_cast<size_t>(-bd.Stride));
                        memcpy(built.bgra.data() + static_cast<size_t>(y) * static_cast<size_t>(dw) * 4,
                               rowPtr, static_cast<size_t>(dw) * 4);
                    }
                    scaled.UnlockBits(&bd);
                    built.valid = true;
                }
            }

            {
                std::lock_guard<std::mutex> lock(mtx_);
                out = built;
                putLocked(key, std::move(built));
            }
            return out.valid;
        }

        bool getDimensions(const std::wstring& path, int maxW, int maxH, int& outOrigW, int& outOrigH) {
            Entry e;
            if (!getScaled(path, maxW, maxH, e)) return false;
            outOrigW = e.orig_w;
            outOrigH = e.orig_h;
            return true;
        }
    };

    inline bool drawRoundedImage(Gdiplus::Graphics& g, const std::wstring& path,
                                 float x, float y, float w, float h, float radius,
                                 bool cover = true, int cacheMaxW = 384, int cacheMaxH = 256) {
        ImageCache::Entry e;
        if (!ImageCache::instance().getScaled(path, cacheMaxW, cacheMaxH, e) || e.bgra.empty())
            return false;

        Gdiplus::Bitmap bmp(e.w, e.h, e.w * 4, PixelFormat32bppARGB, e.bgra.data());
        float sx = w / static_cast<float>(e.w);
        float sy = h / static_cast<float>(e.h);
        float sc = cover ? std::max(sx, sy) : std::min(sx, sy);
        float dw = static_cast<float>(e.w) * sc;
        float dh = static_cast<float>(e.h) * sc;
        float dx = x + (w - dw) * 0.5f;
        float dy = y + (h - dh) * 0.5f;

        Gdiplus::GraphicsState st = g.Save();
        Gdiplus::GraphicsPath clip;
        addRoundedPath(clip, x, y, w, h, radius);
        g.SetClip(&clip, Gdiplus::CombineModeIntersect);
        g.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
        g.DrawImage(&bmp, Gdiplus::RectF(dx, dy, dw, dh));
        g.Restore(st);
        return true;
    }

    struct GdiFontSet {
        float baseSize = 0.0f;
        std::wstring faceName;
        HFONT regular = nullptr;
        HFONT bold = nullptr;
        HFONT italic = nullptr;
        HFONT boldItalic = nullptr;
        HFONT strike = nullptr;
        HFONT link = nullptr;
        HFONT code = nullptr;
        HFONT scriptReg = nullptr;
        HFONT scriptBold = nullptr;
        HFONT scriptItalic = nullptr;
        HFONT h1 = nullptr;
        HFONT h2 = nullptr;
        HFONT h3 = nullptr;
        HFONT smallReg = nullptr;
        HFONT smallBold = nullptr;
        HFONT promptBold = nullptr;

        GdiFontSet() = default;
        ~GdiFontSet() { destroy(); }
        GdiFontSet(const GdiFontSet&) = delete;
        GdiFontSet& operator=(const GdiFontSet&) = delete;

        static HFONT makeFont(float px, int weight, bool ital, bool under, bool strk, const wchar_t* face) {
            return CreateFontW(
                -static_cast<int>(std::round(px)), 0, 0, 0, weight,
                ital ? TRUE : FALSE, under ? TRUE : FALSE, strk ? TRUE : FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face
            );
        }

        void destroy() {
            auto del = [](HFONT& f) { if (f) { DeleteObject(f); f = nullptr; } };
            del(regular); del(bold); del(italic); del(boldItalic);
            del(strike); del(link); del(code);
            del(scriptReg); del(scriptBold); del(scriptItalic);
            del(h1); del(h2); del(h3); del(smallReg); del(smallBold); del(promptBold);
            baseSize = 0.0f;
            faceName.clear();
        }

        void ensure(float basePx, const std::wstring& face) {
            std::wstring fName = face.empty() ? L"Segoe UI" : face;
            if (regular && std::abs(basePx - baseSize) < 0.1f && faceName == fName) return;
            destroy();
            baseSize = basePx;
            faceName = fName;
            float scPx = std::max(9.5f, basePx * 0.72f);
            regular      = makeFont(basePx, FW_NORMAL, false, false, false, faceName.c_str());
            bold         = makeFont(basePx, FW_BOLD,   false, false, false, faceName.c_str());
            italic       = makeFont(basePx, FW_NORMAL, true,  false, false, faceName.c_str());
            boldItalic   = makeFont(basePx, FW_BOLD,   true,  false, false, faceName.c_str());
            strike       = makeFont(basePx, FW_NORMAL, false, false, true,  faceName.c_str());
            link         = makeFont(basePx, FW_NORMAL, false, true,  false, faceName.c_str());
            code         = makeFont(std::max(11.0f, basePx - 1.0f), FW_NORMAL, false, false, false, L"Consolas");
            scriptReg    = makeFont(scPx,   FW_NORMAL, false, false, false, faceName.c_str());
            scriptBold   = makeFont(scPx,   FW_BOLD,   false, false, false, faceName.c_str());
            scriptItalic = makeFont(scPx,   FW_NORMAL, true,  false, false, faceName.c_str());
            h1           = makeFont(basePx + 5.5f, FW_BOLD, false, false, false, faceName.c_str());
            h2           = makeFont(basePx + 3.0f, FW_BOLD, false, false, false, faceName.c_str());
            h3           = makeFont(basePx + 1.2f, FW_BOLD, false, false, false, faceName.c_str());
            smallReg     = makeFont(std::max(10.5f, basePx - 2.2f), FW_NORMAL, false, false, false, faceName.c_str());
            smallBold    = makeFont(std::max(10.5f, basePx - 2.2f), FW_BOLD,   false, false, false, faceName.c_str());
            promptBold   = makeFont(basePx + 1.5f, FW_BOLD, false, false, false, faceName.c_str());
        }

        HFONT pickFont(const LayoutSeg& seg, int headingLevel = 0, bool forceBold = false) const {
            if (seg.code) return code;
            if (seg.script != 0) {
                if (seg.bold || forceBold) return scriptBold;
                if (seg.italic) return scriptItalic;
                return scriptReg;
            }
            if (headingLevel == 1) return h1;
            if (headingLevel == 2) return h2;
            if (headingLevel >= 3) return h3;
            bool b = seg.bold || forceBold;
            if (seg.strike) return strike;
            if (seg.link) return link;
            if (b && seg.italic) return boldItalic;
            if (b) return bold;
            if (seg.italic) return italic;
            return regular;
        }
    };

    inline float measureFastW(HDC hdc, HFONT font, const std::wstring& s) {
        if (s.empty() || !hdc || !font) return 0.0f;
        HGDIOBJ old = SelectObject(hdc, font);
        SIZE sz{};
        GetTextExtentPoint32W(hdc, s.c_str(), static_cast<int>(s.size()), &sz);
        SelectObject(hdc, old);
        return static_cast<float>(sz.cx);
    }

    inline void measureCharCumulativeX(HDC hdc, HFONT font, const std::wstring& s, std::vector<int>& outDx) {
        outDx.clear();
        if (s.empty() || !hdc || !font) return;
        outDx.resize(s.size(), 0);
        HGDIOBJ old = SelectObject(hdc, font);
        SIZE sz{};
        int fit = 0;
        GetTextExtentExPointW(hdc, s.c_str(), static_cast<int>(s.size()), 1000000, &fit, outDx.data(), &sz);
        SelectObject(hdc, old);
    }

    // ==================== LATEX MATH & CHEMISTRY PARSER ====================
    inline const std::unordered_map<std::wstring, std::wstring>& latexSymbolTable() {
        static const std::unordered_map<std::wstring, std::wstring> tbl = {
            {L"alpha", L"\u03B1"}, {L"beta", L"\u03B2"}, {L"gamma", L"\u03B3"}, {L"delta", L"\u03B4"},
            {L"epsilon", L"\u03B5"}, {L"varepsilon", L"\u03B5"}, {L"zeta", L"\u03B6"}, {L"eta", L"\u03B7"},
            {L"theta", L"\u03B8"}, {L"vartheta", L"\u03D1"}, {L"iota", L"\u03B9"}, {L"kappa", L"\u03BA"},
            {L"lambda", L"\u03BB"}, {L"mu", L"\u03BC"}, {L"nu", L"\u03BD"}, {L"xi", L"\u03BE"},
            {L"pi", L"\u03C0"}, {L"varpi", L"\u03D6"}, {L"rho", L"\u03C1"}, {L"varrho", L"\u03F1"},
            {L"sigma", L"\u03C3"}, {L"varsigma", L"\u03C2"}, {L"tau", L"\u03C4"}, {L"upsilon", L"\u03C5"},
            {L"phi", L"\u03C6"}, {L"varphi", L"\u03C6"}, {L"chi", L"\u03C7"}, {L"psi", L"\u03C8"}, {L"omega", L"\u03C9"},
            {L"Gamma", L"\u0393"}, {L"Delta", L"\u0394"}, {L"Theta", L"\u0398"}, {L"Lambda", L"\u039B"},
            {L"Xi", L"\u039E"}, {L"Pi", L"\u03A0"}, {L"Sigma", L"\u03A3"}, {L"Upsilon", L"\u03A5"},
            {L"Phi", L"\u03A6"}, {L"Psi", L"\u03A8"}, {L"Omega", L"\u03A9"},
            {L"times", L"\u00D7"}, {L"cdot", L"\u00B7"}, {L"div", L"\u00F7"}, {L"pm", L"\u00B1"}, {L"mp", L"\u2213"},
            {L"neq", L"\u2260"}, {L"ne", L"\u2260"}, {L"leq", L"\u2264"}, {L"le", L"\u2264"},
            {L"geq", L"\u2265"}, {L"ge", L"\u2265"}, {L"approx", L"\u2248"}, {L"equiv", L"\u2261"},
            {L"sim", L"\u223C"}, {L"simeq", L"\u2243"}, {L"cong", L"\u2245"}, {L"propto", L"\u221D"},
            {L"infty", L"\u221E"}, {L"partial", L"\u2202"}, {L"nabla", L"\u2207"},
            {L"int", L"\u222B"}, {L"iint", L"\u222C"}, {L"iiint", L"\u222D"}, {L"oint", L"\u222E"},
            {L"sum", L"\u2211"}, {L"prod", L"\u220F"}, {L"degree", L"\u00B0"}, {L"circ", L"\u00B0"},
            {L"angle", L"\u2220"}, {L"perp", L"\u22A5"}, {L"parallel", L"\u2225"}, {L"triangle", L"\u25B3"},
            {L"therefore", L"\u2234"}, {L"because", L"\u2235"}, {L"forall", L"\u2200"}, {L"exists", L"\u2203"},
            {L"in", L"\u2208"}, {L"notin", L"\u2209"}, {L"subset", L"\u2282"}, {L"subseteq", L"\u2286"},
            {L"supset", L"\u2283"}, {L"supseteq", L"\u2287"}, {L"cup", L"\u222A"}, {L"cap", L"\u2229"},
            {L"emptyset", L"\u2205"}, {L"varnothing", L"\u2205"}, {L"neg", L"\u00AC"}, {L"land", L"\u2227"}, {L"lor", L"\u2228"},
            {L"dots", L"\u2026"}, {L"ldots", L"\u2026"}, {L"cdots", L"\u22EF"}, {L"vdots", L"\u22EE"},
            {L"hbar", L"\u210F"}, {L"ell", L"\u2113"}, {L"Re", L"\u211C"}, {L"Im", L"\u2111"}, {L"aleph", L"\u2135"},
            {L"star", L"\u2605"}, {L"bullet", L"\u2022"}, {L"oplus", L"\u2295"}, {L"otimes", L"\u2297"},
            {L"rightarrow", L"\u2192"}, {L"to", L"\u2192"}, {L"longrightarrow", L"\u27F6"},
            {L"leftarrow", L"\u2190"}, {L"gets", L"\u2190"}, {L"leftrightarrow", L"\u2194"},
            {L"Rightarrow", L"\u21D2"}, {L"implies", L"\u21D2"}, {L"Leftarrow", L"\u21D0"},
            {L"Leftrightarrow", L"\u21D4"}, {L"iff", L"\u21D4"}, {L"mapsto", L"\u21A6"},
            {L"rightleftharpoons", L"\u21CC"}, {L"leftrightharpoons", L"\u21CB"},
            {L"uparrow", L"\u2191"}, {L"downarrow", L"\u2193"},
            {L"sin", L"sin"}, {L"cos", L"cos"}, {L"tan", L"tan"}, {L"cot", L"cot"}, {L"sec", L"sec"}, {L"csc", L"csc"},
            {L"arcsin", L"arcsin"}, {L"arccos", L"arccos"}, {L"arctan", L"arctan"},
            {L"sinh", L"sinh"}, {L"cosh", L"cosh"}, {L"tanh", L"tanh"},
            {L"log", L"log"}, {L"ln", L"ln"}, {L"exp", L"exp"}, {L"lim", L"lim"}, {L"max", L"max"}, {L"min", L"min"},
            {L"det", L"det"}, {L"gcd", L"gcd"}, {L"mod", L"mod"}, {L"bmod", L"mod"}, {L"pmod", L"mod"}
        };
        return tbl;
    }

    inline void pushSpanMerged(std::vector<InlineSpan>& out, const std::wstring& txt,
                               bool bold, bool italic, bool code, bool strike, bool link,
                               int script, const std::wstring& url = L"") {
        if (txt.empty()) return;
        if (!out.empty() && !code && !out.back().code &&
            out.back().bold == bold && out.back().italic == italic &&
            out.back().strike == strike && out.back().link == link &&
            out.back().script == script && out.back().url == url) {
            out.back().text += txt;
            return;
        }
        out.push_back({ txt, bold, italic, code, strike, link, script, url });
    }

    inline std::wstring readLatexGroup(const std::wstring& s, size_t& i) {
        while (i < s.size() && s[i] == L' ') i++;
        if (i >= s.size()) return L"";
        if (s[i] == L'{') {
            int depth = 1;
            size_t start = ++i;
            while (i < s.size() && depth > 0) {
                if (s[i] == L'\\' && i + 1 < s.size()) { i += 2; continue; }
                if (s[i] == L'{') depth++;
                else if (s[i] == L'}') depth--;
                if (depth > 0) i++;
            }
            std::wstring res = s.substr(start, i - start);
            if (i < s.size() && s[i] == L'}') i++;
            return res;
        }
        if (s[i] == L'\\') {
            size_t start = i++;
            if (i < s.size() && iswalpha(s[i])) {
                while (i < s.size() && iswalpha(s[i])) i++;
            } else if (i < s.size()) {
                i++;
            }
            return s.substr(start, i - start);
        }
        return std::wstring(1, s[i++]);
    }

    inline bool isSimpleToken(const std::wstring& s) {
        std::wstring t = AppConfig::trim(s);
        if (t.empty() || t.size() > 10) return false;
        for (wchar_t c : t) {
            if (c == L' ' || c == L'+' || c == L'-' || c == L'=' || c == L'\\') return false;
        }
        return true;
    }

    inline void parseLatexChemistry(const std::wstring& ce, bool bold, int script, std::vector<InlineSpan>& out);

    inline void parseLatexSpans(const std::wstring& s, bool bold, bool italic, int script, std::vector<InlineSpan>& out) {
        size_t i = 0;
        const size_t n = s.size();
        while (i < n) {
            wchar_t c = s[i];
            if (c == L' ' || c == L'\t') {
                while (i < n && (s[i] == L' ' || s[i] == L'\t')) i++;
                continue;
            }
            if (c == L'{') {
                std::wstring grp = readLatexGroup(s, i);
                parseLatexSpans(grp, bold, italic, script, out);
                continue;
            }
            if (c == L'}') { i++; continue; }

            if (c == L'_') {
                i++;
                std::wstring arg = readLatexGroup(s, i);
                parseLatexSpans(arg, bold, false, -1, out);
                continue;
            }
            if (c == L'^') {
                i++;
                std::wstring arg = readLatexGroup(s, i);
                parseLatexSpans(arg, bold, false, 1, out);
                continue;
            }

            if (c == L'\\') {
                i++;
                if (i >= n) break;
                if (!iswalpha(s[i])) {
                    wchar_t esc = s[i++];
                    if (esc == L',' || esc == L':' || esc == L';' || esc == L' ') {
                        pushSpanMerged(out, L" ", bold, false, false, false, false, script);
                    } else if (esc == L'!') {
                    } else if (esc == L'\\') {
                        pushSpanMerged(out, L"  ", bold, false, false, false, false, script);
                    } else {
                        pushSpanMerged(out, std::wstring(1, esc), bold, false, false, false, false, script);
                    }
                    continue;
                }
                size_t cmdStart = i;
                while (i < n && iswalpha(s[i])) i++;
                std::wstring cmd = s.substr(cmdStart, i - cmdStart);

                if (cmd == L"text" || cmd == L"textrm" || cmd == L"mathrm" || cmd == L"operatorname" || cmd == L"mathsf" || cmd == L"textnormal") {
                    std::wstring grp = readLatexGroup(s, i);
                    pushSpanMerged(out, grp, bold, false, false, false, false, script);
                } else if (cmd == L"textbf" || cmd == L"mathbf" || cmd == L"boldsymbol" || cmd == L"bm") {
                    std::wstring grp = readLatexGroup(s, i);
                    parseLatexSpans(grp, true, false, script, out);
                } else if (cmd == L"textit" || cmd == L"mathit") {
                    std::wstring grp = readLatexGroup(s, i);
                    parseLatexSpans(grp, bold, true, script, out);
                } else if (cmd == L"texttt" || cmd == L"mathtt") {
                    std::wstring grp = readLatexGroup(s, i);
                    pushSpanMerged(out, grp, bold, false, true, false, false, script);
                } else if (cmd == L"ce") {
                    std::wstring grp = readLatexGroup(s, i);
                    parseLatexChemistry(grp, bold, script, out);
                } else if (cmd == L"frac" || cmd == L"dfrac" || cmd == L"tfrac" || cmd == L"cfrac") {
                    std::wstring num = readLatexGroup(s, i);
                    std::wstring den = readLatexGroup(s, i);
                    bool wrapN = !isSimpleToken(num);
                    bool wrapD = !isSimpleToken(den);
                    if (wrapN) pushSpanMerged(out, L"(", bold, false, false, false, false, script);
                    parseLatexSpans(num, bold, italic, script, out);
                    if (wrapN) pushSpanMerged(out, L")", bold, false, false, false, false, script);
                    pushSpanMerged(out, L" / ", bold, false, false, false, false, script);
                    if (wrapD) pushSpanMerged(out, L"(", bold, false, false, false, false, script);
                    parseLatexSpans(den, bold, italic, script, out);
                    if (wrapD) pushSpanMerged(out, L")", bold, false, false, false, false, script);
                } else if (cmd == L"sqrt") {
                    while (i < n && s[i] == L' ') i++;
                    if (i < n && s[i] == L'[') {
                        size_t rb = s.find(L']', i + 1);
                        if (rb != std::wstring::npos) {
                            std::wstring rootIdx = s.substr(i + 1, rb - i - 1);
                            parseLatexSpans(rootIdx, bold, false, 1, out);
                            i = rb + 1;
                        }
                    }
                    std::wstring arg = readLatexGroup(s, i);
                    pushSpanMerged(out, L"\u221A", bold, false, false, false, false, script);
                    bool wrap = !isSimpleToken(arg);
                    if (wrap) pushSpanMerged(out, L"(", bold, false, false, false, false, script);
                    parseLatexSpans(arg, bold, italic, script, out);
                    if (wrap) pushSpanMerged(out, L")", bold, false, false, false, false, script);
                } else if (cmd == L"vec" || cmd == L"hat" || cmd == L"bar" || cmd == L"overline" || cmd == L"tilde" || cmd == L"dot") {
                    std::wstring arg = readLatexGroup(s, i);
                    parseLatexSpans(arg, bold, italic, script, out);
                    wchar_t comb = (cmd == L"vec") ? 0x20D7 : (cmd == L"hat") ? 0x0302 :
                                   (cmd == L"tilde") ? 0x0303 : (cmd == L"dot") ? 0x0307 : 0x0304;
                    pushSpanMerged(out, std::wstring(1, comb), bold, false, false, false, false, script);
                } else if (cmd == L"boxed") {
                    std::wstring arg = readLatexGroup(s, i);
                    pushSpanMerged(out, L"[ ", bold, false, false, false, false, script);
                    parseLatexSpans(arg, true, italic, script, out);
                    pushSpanMerged(out, L" ]", bold, false, false, false, false, script);
                } else if (cmd == L"left" || cmd == L"right" || cmd == L"big" || cmd == L"Big" ||
                           cmd == L"bigg" || cmd == L"Bigg" || cmd == L"displaystyle" || cmd == L"textstyle" ||
                           cmd == L"limits" || cmd == L"nolimits") {
                    while (i < n && s[i] == L' ') i++;
                    if ((cmd == L"left" || cmd == L"right") && i < n && s[i] == L'.') i++;
                } else if (cmd == L"quad") {
                    pushSpanMerged(out, L"  ", bold, false, false, false, false, script);
                } else if (cmd == L"qquad") {
                    pushSpanMerged(out, L"    ", bold, false, false, false, false, script);
                } else if (cmd == L"begin" || cmd == L"end") {
                    readLatexGroup(s, i);
                } else {
                    const auto& tbl = latexSymbolTable();
                    auto it = tbl.find(cmd);
                    if (it != tbl.end()) {
                        bool isOp = (cmd == L"times" || cmd == L"cdot" || cmd == L"div" || cmd == L"pm" ||
                                     cmd == L"mp" || cmd == L"neq" || cmd == L"ne" || cmd == L"leq" || cmd == L"le" ||
                                     cmd == L"geq" || cmd == L"ge" || cmd == L"approx" || cmd == L"equiv" ||
                                     cmd == L"propto" || cmd == L"rightarrow" || cmd == L"to" || cmd == L"Rightarrow" ||
                                     cmd == L"implies" || cmd == L"rightleftharpoons" || cmd == L"iff");
                        std::wstring sym = (isOp && script == 0) ? (L" " + it->second + L" ") : it->second;
                        pushSpanMerged(out, sym, bold, false, false, false, false, script);
                    } else {
                        pushSpanMerged(out, cmd, bold, false, false, false, false, script);
                    }
                }
                continue;
            }

            if (script == 0 && (c == L'=' || c == L'+' || c == L'-' || c == L'<' || c == L'>')) {
                bool unaryMinus = (c == L'-') && (out.empty() ||
                    (!out.back().text.empty() && (out.back().text.back() == L'(' || out.back().text.back() == L'=' || out.back().text.back() == L' ')));
                if (unaryMinus) {
                    pushSpanMerged(out, L"\u2212", bold, false, false, false, false, script);
                } else {
                    std::wstring op = (c == L'-') ? L" \u2212 " : (std::wstring(L" ") + c + L" ");
                    pushSpanMerged(out, op, bold, false, false, false, false, script);
                }
                i++;
                continue;
            }

            if (c == L',') {
                pushSpanMerged(out, L", ", bold, false, false, false, false, script);
                i++;
                continue;
            }

            bool isVar = ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z'));
            pushSpanMerged(out, std::wstring(1, c), bold, (isVar && script == 0) ? true : italic, false, false, false, script);
            i++;
        }
    }

    inline void parseLatexChemistry(const std::wstring& ce, bool bold, int script, std::vector<InlineSpan>& out) {
        size_t i = 0;
        const size_t n = ce.size();
        while (i < n) {
            if (ce.compare(i, 3, L"<=>") == 0) {
                pushSpanMerged(out, L" \u21CC ", bold, false, false, false, false, script);
                i += 3;
                continue;
            }
            if (ce.compare(i, 2, L"->") == 0) {
                pushSpanMerged(out, L" \u2192 ", bold, false, false, false, false, script);
                i += 2;
                continue;
            }
            if (ce[i] == L'^' || ce[i] == L'_') {
                int sc = (ce[i] == L'^') ? 1 : -1;
                i++;
                std::wstring arg = readLatexGroup(ce, i);
                pushSpanMerged(out, arg, bold, false, false, false, false, sc);
                continue;
            }
            if (iswdigit(ce[i]) && i > 0 && (iswalpha(ce[i - 1]) || ce[i - 1] == L')' || ce[i - 1] == L']')) {
                std::wstring digs;
                while (i < n && iswdigit(ce[i])) digs.push_back(ce[i++]);
                pushSpanMerged(out, digs, bold, false, false, false, false, -1);
                continue;
            }
            pushSpanMerged(out, std::wstring(1, ce[i++]), bold, false, false, false, false, script);
        }
    }

    inline bool looksLikeInlineMath(const std::wstring& content) {
        if (content.empty()) return false;
        if (content.front() == L' ' || content.back() == L' ') return false;
        // Reject currency amounts like "$5" or "$12.50"
        bool allMoney = true;
        for (wchar_t c : content) {
            if (!iswdigit(c) && c != L'.' && c != L',' && c != L'k' && c != L'K' && c != L'M' && c != L'B') {
                allMoney = false;
                break;
            }
        }
        if (allMoney) return false;
        if (content.find_first_of(L"\\_^={}+*/()<>~") != std::wstring::npos) return true;
        if (content.find(L' ') == std::wstring::npos) return true;
        return false;
    }

    inline void parseInlineImpl(const std::wstring& s, bool bold, bool italic, bool strike,
                                int script, std::vector<InlineSpan>& out) {
        size_t i = 0;
        const size_t n = s.size();

        while (i < n) {
            if (s[i] == L'\\' && i + 1 < n && s[i + 1] == L'(') {
                size_t end = s.find(L"\\)", i + 2);
                if (end != std::wstring::npos) {
                    parseLatexSpans(s.substr(i + 2, end - i - 2), bold, italic, script, out);
                    i = end + 2;
                    continue;
                }
            }

            if (s[i] == L'$') {
                bool isDouble = (i + 1 < n && s[i + 1] == L'$');
                if (isDouble) {
                    size_t end = s.find(L"$$", i + 2);
                    if (end != std::wstring::npos && end > i + 2) {
                        parseLatexSpans(s.substr(i + 2, end - i - 2), bold, italic, script, out);
                        i = end + 2;
                        continue;
                    }
                } else {
                    size_t end = i + 1;
                    while (end < n) {
                        if (s[end] == L'\\' && end + 1 < n) { end += 2; continue; }
                        if (s[end] == L'$') break;
                        end++;
                    }
                    if (end < n && end > i + 1) {
                        std::wstring mathBody = s.substr(i + 1, end - i - 1);
                        if (looksLikeInlineMath(mathBody)) {
                            parseLatexSpans(mathBody, bold, italic, script, out);
                            i = end + 1;
                            continue;
                        }
                    }
                }
            }

            // Markdown punctuation escape ONLY (never strip LaTeX backslashes)
            if (s[i] == L'\\' && i + 1 < n) {
                wchar_t nxt = s[i + 1];
                if (nxt == L'*' || nxt == L'_' || nxt == L'`' || nxt == L'$' || nxt == L'\\' ||
                    nxt == L'[' || nxt == L']' || nxt == L'~' || nxt == L'#' || nxt == L'|') {
                    pushSpanMerged(out, std::wstring(1, nxt), bold, italic, false, strike, false, script);
                    i += 2;
                    continue;
                }
            }

            if (s[i] == L'`') {
                size_t ticks = 1;
                while (i + ticks < n && s[i + ticks] == L'`') ticks++;
                std::wstring closeTicks(ticks, L'`');
                size_t end = s.find(closeTicks, i + ticks);
                if (end != std::wstring::npos && end > i + ticks) {
                    std::wstring codeTxt = s.substr(i + ticks, end - (i + ticks));
                    if (ticks > 1 && codeTxt.size() >= 2 && codeTxt.front() == L' ' && codeTxt.back() == L' ') {
                        codeTxt = codeTxt.substr(1, codeTxt.size() - 2);
                    }
                    pushSpanMerged(out, codeTxt, false, false, true, false, false, 0);
                    i = end + ticks;
                    continue;
                }
            }

            if (s[i] == L'<') {
                auto matchTag = [&](const wchar_t* openTag, const wchar_t* closeTag,
                                    bool nb, bool ni, bool nc, int ns) -> bool {
                    size_t oLen = wcslen(openTag);
                    if (s.compare(i, oLen, openTag) != 0) return false;
                    size_t end = s.find(closeTag, i + oLen);
                    if (end == std::wstring::npos) return false;
                    std::wstring inner = s.substr(i + oLen, end - (i + oLen));
                    if (nc) pushSpanMerged(out, inner, false, false, true, false, false, 0);
                    else parseInlineImpl(inner, nb, ni, strike, ns, out);
                    i = end + wcslen(closeTag);
                    return true;
                };
                if (matchTag(L"<sub>", L"</sub>", bold, italic, false, -1)) continue;
                if (matchTag(L"<sup>", L"</sup>", bold, italic, false, 1)) continue;
                if (matchTag(L"<b>", L"</b>", true, italic, false, script)) continue;
                if (matchTag(L"<strong>", L"</strong>", true, italic, false, script)) continue;
                if (matchTag(L"<i>", L"</i>", bold, true, false, script)) continue;
                if (matchTag(L"<em>", L"</em>", bold, true, false, script)) continue;
                if (matchTag(L"<code>", L"</code>", false, false, true, 0)) continue;
            }

            if (i + 2 < n && s[i] == L'*' && s[i + 1] == L'*' && s[i + 2] == L'*') {
                size_t end = s.find(L"***", i + 3);
                if (end != std::wstring::npos && end > i + 3) {
                    parseInlineImpl(s.substr(i + 3, end - i - 3), true, true, strike, script, out);
                    i = end + 3;
                    continue;
                }
            }

            if (i + 1 < n && ((s[i] == L'*' && s[i + 1] == L'*') || (s[i] == L'_' && s[i + 1] == L'_'))) {
                std::wstring delim = s.substr(i, 2);
                size_t end = s.find(delim, i + 2);
                if (end != std::wstring::npos && end > i + 2) {
                    parseInlineImpl(s.substr(i + 2, end - i - 2), true, italic, strike, script, out);
                    i = end + 2;
                    continue;
                }
            }

            if (i + 1 < n && s[i] == L'~' && s[i + 1] == L'~') {
                size_t end = s.find(L"~~", i + 2);
                if (end != std::wstring::npos && end > i + 2) {
                    parseInlineImpl(s.substr(i + 2, end - i - 2), bold, italic, true, script, out);
                    i = end + 2;
                    continue;
                }
            }

            if (s[i] == L'*' && i + 1 < n && s[i + 1] != L' ' && s[i + 1] != L'*') {
                size_t end = s.find(L'*', i + 1);
                if (end != std::wstring::npos && end > i + 1 && s[end - 1] != L' ') {
                    parseInlineImpl(s.substr(i + 1, end - i - 1), bold, true, strike, script, out);
                    i = end + 1;
                    continue;
                }
            }

            if (s[i] == L'_' && i + 1 < n && s[i + 1] != L' ' && s[i + 1] != L'_' &&
                (i == 0 || !iswalnum(s[i - 1]))) {
                size_t end = s.find(L'_', i + 1);
                while (end != std::wstring::npos && end + 1 < n && iswalnum(s[end + 1])) {
                    end = s.find(L'_', end + 1);
                }
                if (end != std::wstring::npos && end > i + 1 && s[end - 1] != L' ') {
                    parseInlineImpl(s.substr(i + 1, end - i - 1), bold, true, strike, script, out);
                    i = end + 1;
                    continue;
                }
            }

            if (s[i] == L'[') {
                size_t closeBr = s.find(L"](", i + 1);
                if (closeBr != std::wstring::npos) {
                    size_t closePar = s.find(L')', closeBr + 2);
                    if (closePar != std::wstring::npos) {
                        std::wstring lbl = s.substr(i + 1, closeBr - i - 1);
                        std::wstring url = AppConfig::trim(s.substr(closeBr + 2, closePar - (closeBr + 2)));
                        pushSpanMerged(out, lbl, bold, italic, false, strike, true, script, url);
                        i = closePar + 1;
                        continue;
                    }
                }
            }

            pushSpanMerged(out, std::wstring(1, s[i++]), bold, italic, false, strike, false, script);
        }
    }

    inline std::vector<InlineSpan> parseInline(const std::wstring& raw) {
        std::wstring s;
        s.reserve(raw.size());
        for (wchar_t c : raw) {
            if (c == L'\r') continue;
            if (c == L'\n') s.push_back(L' ');
            else s.push_back(c);
        }
        std::vector<InlineSpan> out;
        parseInlineImpl(s, false, false, false, 0, out);
        return out;
    }

    inline std::vector<std::wstring> splitLines(const std::wstring& s) {
        std::wstring cleaned;
        cleaned.reserve(s.size());
        for (size_t i = 0; i < s.size(); ) {
            if (s[i] == L'\r') { i++; continue; }
            if (s[i] == L'<') {
                if (s.compare(i, 4, L"<br>") == 0) { cleaned.push_back(L'\n'); i += 4; continue; }
                if (s.compare(i, 5, L"<br/>") == 0) { cleaned.push_back(L'\n'); i += 5; continue; }
                if (s.compare(i, 6, L"<br />") == 0) { cleaned.push_back(L'\n'); i += 6; continue; }
            }
            cleaned.push_back(s[i++]);
        }

        std::vector<std::wstring> out;
        std::wstring cur;
        for (wchar_t c : cleaned) {
            if (c == L'\n') {
                out.push_back(cur);
                cur.clear();
            } else {
                cur.push_back(c);
            }
        }
        out.push_back(cur);
        return out;
    }

    inline bool isHorizontalRule(const std::wstring& line) {
        std::wstring t = AppConfig::trim(line);
        if (t.size() < 3) return false;
        wchar_t ch = t[0];
        if (ch != L'-' && ch != L'*' && ch != L'_') return false;
        int cnt = 0;
        for (wchar_t c : t) {
            if (c == ch) cnt++;
            else if (c != L' ') return false;
        }
        return cnt >= 3;
    }

    inline bool isTableSeparator(const std::wstring& line) {
        std::wstring t = AppConfig::trim(line);
        if (t.find(L'|') == std::wstring::npos || t.find(L'-') == std::wstring::npos) return false;
        for (wchar_t c : t) {
            if (c != L'|' && c != L'-' && c != L':' && c != L' ' && c != L'\t') return false;
        }
        return true;
    }

    inline std::vector<std::wstring> splitTableRow(const std::wstring& line) {
        std::wstring t = AppConfig::trim(line);
        if (!t.empty() && t.front() == L'|') t.erase(0, 1);
        if (!t.empty() && t.back() == L'|') t.pop_back();

        std::vector<std::wstring> cols;
        std::wstring cur;
        for (size_t i = 0; i < t.size(); ++i) {
            if (t[i] == L'\\' && i + 1 < t.size() && t[i + 1] == L'|') {
                cur.push_back(L'|');
                i++;
            } else if (t[i] == L'|') {
                cols.push_back(AppConfig::trim(cur));
                cur.clear();
            } else {
                cur.push_back(t[i]);
            }
        }
        cols.push_back(AppConfig::trim(cur));
        return cols;
    }

    inline float spacingFactor(int lineSpacingMode) {
        if (lineSpacingMode == 0) return 1.36f;
        if (lineSpacingMode == 2) return 1.66f;
        return 1.50f;
    }

    inline std::vector<LayoutLine> wrapRichSpans(
        HDC hdc,
        const GdiFontSet& fonts,
        const std::vector<InlineSpan>& spans,
        float maxW,
        int headingLevel = 0,
        bool forceBold = false,
        bool forceItalic = false,
        HFONT overrideFont = nullptr,
        float overrideLineH = 0.0f,
        float spMult = 1.50f) {

        float lineH = (overrideLineH > 0.0f) ? overrideLineH
                    : (headingLevel == 1 ? fonts.baseSize + 4.5f
                     : headingLevel == 2 ? fonts.baseSize + 2.5f
                     : headingLevel >= 3 ? fonts.baseSize + 1.0f
                                         : fonts.baseSize) * spMult;

        std::vector<LayoutLine> lines;
        LayoutLine curLine;
        curLine.h = lineH;
        float curX = 0.0f;

        auto pushNewLine = [&]() {
            lines.push_back(std::move(curLine));
            curLine = LayoutLine{};
            curLine.h = lineH;
            curX = 0.0f;
        };

        auto emitPiece = [&](const std::wstring& token, const InlineSpan& style) {
            if (token.empty()) return;
            LayoutSeg seg;
            seg.text = token;
            seg.bold = style.bold || forceBold;
            seg.italic = style.italic || forceItalic;
            seg.code = style.code;
            seg.strike = style.strike;
            seg.link = style.link;
            seg.script = style.script;
            seg.url = style.url;

            HFONT f = overrideFont ? overrideFont : fonts.pickFont(seg, headingLevel, forceBold);
            float pad = seg.code ? 8.0f : 0.0f;
            float tw = measureFastW(hdc, f, token) + pad;

            bool allSpaces = (token.find_first_not_of(L' ') == std::wstring::npos);
            if (allSpaces && curX <= 0.1f && !lines.empty()) return;

            if (curX > 0.1f && curX + tw > maxW && !allSpaces && seg.script == 0) {
                pushNewLine();
            }

            if (tw > maxW && token.size() > 1 && !allSpaces) {
                std::wstring chunk;
                for (size_t k = 0; k < token.size(); ++k) {
                    std::wstring nextChunk = chunk + token[k];
                    float nw = measureFastW(hdc, f, nextChunk) + pad;
                    if (!chunk.empty() && curX + nw > maxW) {
                        LayoutSeg sPart = seg;
                        sPart.text = chunk;
                        sPart.x = curX;
                        sPart.w = measureFastW(hdc, f, chunk) + pad;
                        curLine.segs.push_back(std::move(sPart));
                        pushNewLine();
                        chunk.assign(1, token[k]);
                    } else {
                        chunk = std::move(nextChunk);
                    }
                }
                if (!chunk.empty()) {
                    LayoutSeg sPart = seg;
                    sPart.text = chunk;
                    sPart.x = curX;
                    sPart.w = measureFastW(hdc, f, chunk) + pad;
                    curX += sPart.w;
                    curLine.segs.push_back(std::move(sPart));
                }
                return;
            }

            if (!seg.code && !curLine.segs.empty()) {
                auto& prev = curLine.segs.back();
                if (!prev.code && prev.bold == seg.bold && prev.italic == seg.italic &&
                    prev.strike == seg.strike && prev.link == seg.link &&
                    prev.script == seg.script && prev.url == seg.url) {
                    prev.text += seg.text;
                    prev.w = measureFastW(hdc, f, prev.text);
                    curX = prev.x + prev.w;
                    return;
                }
            }

            seg.x = curX;
            seg.w = tw;
            curX += tw;
            curLine.segs.push_back(std::move(seg));
        };

        for (const auto& sp : spans) {
            if (sp.code || sp.script != 0) {
                emitPiece(sp.text, sp);
                continue;
            }
            size_t i = 0;
            while (i < sp.text.size()) {
                size_t start = i;
                bool isSp = (sp.text[i] == L' ');
                while (i < sp.text.size() && (sp.text[i] == L' ') == isSp) i++;
                emitPiece(sp.text.substr(start, i - start), sp);
            }
        }

        if (!curLine.segs.empty() || lines.empty()) {
            lines.push_back(std::move(curLine));
        }

        float yOff = 0.0f;
        for (auto& ln : lines) {
            ln.y = yOff;
            yOff += ln.h;
        }
        return lines;
    }

    inline std::vector<LayoutLine> wrapPlainCodeLines(
        HDC hdc,
        const GdiFontSet& fonts,
        const std::vector<std::wstring>& rawLines,
        float maxW) {

        float lineH = std::max(11.0f, fonts.baseSize - 1.0f) * 1.48f;
        std::vector<LayoutLine> out;
        float yOff = 0.0f;

        for (const auto& raw : rawLines) {
            std::wstring expanded;
            expanded.reserve(raw.size() + 8);
            for (wchar_t c : raw) {
                if (c == L'\t') expanded += L"    ";
                else if (c != L'\r') expanded.push_back(c);
            }
            if (expanded.empty()) {
                LayoutLine emptyLn;
                emptyLn.y = yOff;
                emptyLn.h = lineH;
                out.push_back(std::move(emptyLn));
                yOff += lineH;
                continue;
            }
            float fullW = measureFastW(hdc, fonts.code, expanded);
            if (fullW <= maxW) {
                LayoutLine ln;
                ln.y = yOff;
                ln.h = lineH;
                ln.segs.push_back({ std::move(expanded), 0.0f, fullW, false, false, true, false, false, 0, L"" });
                out.push_back(std::move(ln));
                yOff += lineH;
                continue;
            }

            std::wstring cur;
            for (size_t i = 0; i < expanded.size(); ++i) {
                cur.push_back(expanded[i]);
                if (cur.size() > 1 && measureFastW(hdc, fonts.code, cur) > maxW) {
                    wchar_t lastC = cur.back();
                    cur.pop_back();
                    LayoutLine ln;
                    ln.y = yOff;
                    ln.h = lineH;
                    ln.segs.push_back({ cur, 0.0f, measureFastW(hdc, fonts.code, cur), false, false, true, false, false, 0, L"" });
                    out.push_back(std::move(ln));
                    yOff += lineH;
                    cur.assign(1, lastC);
                }
            }
            LayoutLine ln;
            ln.y = yOff;
            ln.h = lineH;
            ln.segs.push_back({ cur, 0.0f, measureFastW(hdc, fonts.code, cur), false, false, true, false, false, 0, L"" });
            out.push_back(std::move(ln));
            yOff += lineH;
        }
        return out;
    }

    inline MathRow buildDisplayMathRow(HDC hdc, const GdiFontSet& fonts, const std::wstring& line) {
        MathRow row;
        auto layoutSpansLinear = [&](const std::vector<InlineSpan>& spans, std::vector<LayoutSeg>& outSegs) -> float {
            float x = 0.0f;
            for (const auto& sp : spans) {
                LayoutSeg seg;
                seg.text = sp.text;
                seg.bold = sp.bold;
                seg.italic = sp.italic;
                seg.code = sp.code;
                seg.strike = sp.strike;
                seg.link = sp.link;
                seg.script = sp.script;
                HFONT f = fonts.pickFont(seg, 0, false);
                seg.x = x;
                seg.w = measureFastW(hdc, f, seg.text);
                x += seg.w;
                outSegs.push_back(std::move(seg));
            }
            return x;
        };

        auto spansToPlain = [](const std::vector<InlineSpan>& sp) {
            std::wstring r;
            for (const auto& x : sp) r += x.text;
            return r;
        };

        bool hasFrac = false;
        float curX = 0.0f;
        size_t pos = 0;
        const size_t n = line.size();

        auto flushPlainChunk = [&](const std::wstring& chunk) {
            if (AppConfig::trim(chunk).empty()) return;
            std::vector<InlineSpan> sp;
            parseLatexSpans(chunk, false, false, 0, sp);
            if (sp.empty()) return;
            MathElem el;
            el.is_frac = false;
            el.x = curX;
            el.w = layoutSpansLinear(sp, el.segs);
            curX += el.w;
            row.plain_text += spansToPlain(sp);
            row.elems.push_back(std::move(el));
        };

        size_t chunkStart = 0;
        while (pos < n) {
            bool isFracCmd = false;
            size_t cmdLen = 0;
            if (line.compare(pos, 5, L"\\frac") == 0 && (pos + 5 >= n || !iswalpha(line[pos + 5]))) { isFracCmd = true; cmdLen = 5; }
            else if (line.compare(pos, 6, L"\\dfrac") == 0 && (pos + 6 >= n || !iswalpha(line[pos + 6]))) { isFracCmd = true; cmdLen = 6; }
            else if (line.compare(pos, 6, L"\\tfrac") == 0 && (pos + 6 >= n || !iswalpha(line[pos + 6]))) { isFracCmd = true; cmdLen = 6; }

            if (isFracCmd) {
                flushPlainChunk(line.substr(chunkStart, pos - chunkStart));
                pos += cmdLen;
                std::wstring numStr = readLatexGroup(line, pos);
                std::wstring denStr = readLatexGroup(line, pos);
                chunkStart = pos;

                std::vector<InlineSpan> numSp, denSp;
                parseLatexSpans(numStr, false, false, 0, numSp);
                parseLatexSpans(denStr, false, false, 0, denSp);

                MathElem el;
                el.is_frac = true;
                el.x = curX + 4.0f;
                el.num_w = layoutSpansLinear(numSp, el.num_segs);
                el.den_w = layoutSpansLinear(denSp, el.den_segs);
                el.w = std::max(el.num_w, el.den_w) + 12.0f;
                curX += el.w + 8.0f;
                hasFrac = true;
                row.plain_text += L"(" + spansToPlain(numSp) + L")/(" + spansToPlain(denSp) + L")";
                row.elems.push_back(std::move(el));
                continue;
            }
            pos++;
        }
        flushPlainChunk(line.substr(chunkStart));

        row.total_w = curX;
        row.h = hasFrac ? (fonts.baseSize * 2.85f) : (fonts.baseSize * 1.65f);
        return row;
    }
struct DocumentLayout {
        std::wstring source_body;
        float cached_width = 0.0f;
        float cached_font_size = 0.0f;
        std::wstring cached_face;
        int cached_chat_style = -1;
        int cached_spacing = -1;
        float total_height = 0.0f;
        float last_turn_y = 0.0f;
        uint64_t version = 1;
        GdiFontSet fonts;
        std::vector<LayoutBlock> blocks;
        mutable std::vector<CodeCopyHit> code_copy_hits;
        mutable std::vector<LinkHit> link_hits;
        mutable std::vector<ImageActionHit> image_action_hits;
        std::wstring latest_code_block;

        // Exact selection index
        std::wstring plain_text;
        std::vector<SelLine> sel_lines;

        void invalidate() {
            source_body.clear();
            cached_width = 0.0f;
            cached_chat_style = -1;
            cached_spacing = -1;
            blocks.clear();
            code_copy_hits.clear();
            link_hits.clear();
            image_action_hits.clear();
            latest_code_block.clear();
            plain_text.clear();
            sel_lines.clear();
            total_height = 0.0f;
            last_turn_y = 0.0f;
            version++;
        }

        void indexLinesForSelection(HDC hdc, const std::vector<LayoutLine>& lines,
                                    float baseX, float baseY, int headingLevel, bool forceBold,
                                    HFONT overrideFont = nullptr) {
            std::vector<int> dx;
            for (const auto& ln : lines) {
                SelLine sl;
                sl.doc_x = baseX;
                sl.doc_y = baseY + ln.y;
                sl.h = ln.h;
                sl.text_start = plain_text.size();

                float lastEdge = 0.0f;
                for (const auto& seg : ln.segs) {
                    if (seg.text.empty()) continue;
                    HFONT f = overrideFont ? overrideFont : fonts.pickFont(seg, headingLevel, forceBold);
                    float pad = seg.code ? 4.0f : 0.0f;
                    measureCharCumulativeX(hdc, f, seg.text, dx);
                    float segBase = seg.x + pad;
                    for (size_t k = 0; k < seg.text.size(); ++k) {
                        float leftOff = (k == 0) ? 0.0f : static_cast<float>(dx[k - 1]);
                        sl.char_xs.push_back(segBase + leftOff);
                        sl.text.push_back(seg.text[k]);
                        plain_text.push_back(seg.text[k]);
                    }
                    lastEdge = segBase + (dx.empty() ? seg.w : static_cast<float>(dx.back()));
                }
                sl.char_xs.push_back(lastEdge);
                if (!sl.text.empty()) {
                    sel_lines.push_back(std::move(sl));
                    plain_text.push_back(L'\n');
                }
            }
        }

        size_t hitTestChar(float docX, float docY) const {
            if (sel_lines.empty()) return 0;
            size_t bestIdx = 0;
            float bestDist = 1e9f;
            for (size_t i = 0; i < sel_lines.size(); ++i) {
                const auto& sl = sel_lines[i];
                if (docY >= sl.doc_y && docY <= sl.doc_y + sl.h) {
                    bestIdx = i;
                    bestDist = 0.0f;
                    break;
                }
                float d = (docY < sl.doc_y) ? (sl.doc_y - docY) : (docY - (sl.doc_y + sl.h));
                if (d < bestDist) {
                    bestDist = d;
                    bestIdx = i;
                }
            }

            const auto& sl = sel_lines[bestIdx];
            float relX = docX - sl.doc_x;
            if (relX <= 0.0f || sl.char_xs.size() <= 1) return sl.text_start;
            if (relX >= sl.char_xs.back()) return sl.text_start + sl.text.size();

            for (size_t k = 0; k < sl.text.size(); ++k) {
                float mid = (sl.char_xs[k] + sl.char_xs[k + 1]) * 0.5f;
                if (relX < mid) return sl.text_start + k;
            }
            return sl.text_start + sl.text.size();
        }

        std::pair<size_t, size_t> wordBoundsAt(size_t pos) const {
            if (plain_text.empty()) return { 0, 0 };
            size_t p = std::min(pos, plain_text.size() - 1);
            auto isWord = [](wchar_t c) { return iswalnum(c) || c == L'_' || c == L'-'; };
            if (!isWord(plain_text[p])) {
                if (p > 0 && isWord(plain_text[p - 1])) p--;
                else return { p, std::min(plain_text.size(), p + 1) };
            }
            size_t a = p, b = p + 1;
            while (a > 0 && isWord(plain_text[a - 1])) a--;
            while (b < plain_text.size() && isWord(plain_text[b])) b++;
            return { a, b };
        }

        std::wstring getSelectedText(size_t selA, size_t selB) const {
            size_t a = std::min(selA, selB);
            size_t b = std::max(selA, selB);
            a = std::min(a, plain_text.size());
            b = std::min(b, plain_text.size());
            if (b <= a) return L"";
            return AppConfig::trim(plain_text.substr(a, b - a));
        }

        bool getSelectionViewportRect(size_t selA, size_t selB, float scrollY, RECT& outRc) const {
            size_t a = std::min(selA, selB);
            size_t b = std::max(selA, selB);
            if (b <= a) return false;

            float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
            bool any = false;
            for (const auto& sl : sel_lines) {
                size_t lStart = sl.text_start;
                size_t lEnd = sl.text_start + sl.text.size();
                if (b <= lStart || a >= lEnd) continue;
                size_t ca = std::max(a, lStart) - lStart;
                size_t cb = std::min(b, lEnd) - lStart;
                if (cb <= ca || cb >= sl.char_xs.size()) continue;
                float x1 = sl.doc_x + sl.char_xs[ca];
                float x2 = sl.doc_x + sl.char_xs[cb];
                float y1 = sl.doc_y - scrollY;
                float y2 = y1 + sl.h;
                minX = std::min(minX, x1);
                minY = std::min(minY, y1);
                maxX = std::max(maxX, x2);
                maxY = std::max(maxY, y2);
                any = true;
            }
            if (!any) return false;
            outRc = { (LONG)minX, (LONG)minY, (LONG)maxX, (LONG)maxY };
            return true;
        }

        static void stripTurnImages(std::wstring& content, std::vector<std::wstring>& outImgs) {
            outImgs.clear();
            if (!content.empty() && content[0] == kImgMark) {
                size_t endI = content.find(kImgMark, 1);
                if (endI != std::wstring::npos) {
                    std::wstring joined = content.substr(1, endI - 1);
                    size_t cur = 0;
                    while (cur <= joined.size()) {
                        size_t sep = joined.find(kFieldMark, cur);
                        std::wstring p = (sep == std::wstring::npos) ? joined.substr(cur) : joined.substr(cur, sep - cur);
                        p = AppConfig::trim(p);
                        if (!p.empty()) outImgs.push_back(std::move(p));
                        if (sep == std::wstring::npos) break;
                        cur = sep + 1;
                    }
                    content = content.substr(endI + 1);
                }
            }
        }

        void ensureBuilt(HDC hdc, const std::wstring& body, float width, float baseFontPx,
                         const std::wstring& fontFace, int chatStyle, int lineSpacingMode) {
            std::wstring fName = fontFace.empty() ? L"Segoe UI" : fontFace;
            if (body == source_body &&
                std::abs(width - cached_width) < 0.5f &&
                std::abs(baseFontPx - cached_font_size) < 0.1f &&
                cached_face == fName &&
                cached_chat_style == chatStyle &&
                cached_spacing == lineSpacingMode) {
                return;
            }

            source_body = body;
            cached_width = width;
            cached_font_size = baseFontPx;
            cached_face = fName;
            cached_chat_style = chatStyle;
            cached_spacing = lineSpacingMode;
            blocks.clear();
            code_copy_hits.clear();
            link_hits.clear();
            image_action_hits.clear();
            latest_code_block.clear();
            plain_text.clear();
            sel_lines.clear();
            total_height = 0.0f;
            last_turn_y = 0.0f;
            version++;

            fonts.ensure(baseFontPx, fName);
            float spMult = spacingFactor(lineSpacingMode);

            struct RawTurn {
                int kind;
                std::wstring text;
                std::vector<std::wstring> images;
            };
            std::vector<RawTurn> turns;

            if (body.find(kTurnMark) == std::wstring::npos) {
                turns.push_back({ 1, body, {} });
            } else {
                size_t pos = 0;
                while (pos < body.size()) {
                    size_t m = body.find(kTurnMark, pos);
                    if (m == std::wstring::npos) break;
                    size_t fSep = body.find(kFieldMark, m + 1);
                    if (fSep == std::wstring::npos) break;
                    std::wstring tag = body.substr(m + 1, fSep - m - 1);
                    size_t nextM = body.find(kTurnMark, fSep + 1);
                    std::wstring content = (nextM == std::wstring::npos)
                        ? body.substr(fSep + 1)
                        : body.substr(fSep + 1, nextM - fSep - 1);
                    int k = (tag == L"USER") ? 0 : (tag == L"INFO" ? 2 : (tag == L"RAW" ? 3 : 1));
                    std::vector<std::wstring> tImgs;
                    stripTurnImages(content, tImgs);
                    turns.push_back({ k, std::move(content), std::move(tImgs) });
                    pos = (nextM == std::wstring::npos) ? body.size() : nextM;
                }
            }

            float curY = 6.0f;

            for (size_t tIdx = 0; tIdx < turns.size(); ++tIdx) {
                const auto& turn = turns[tIdx];

                if (turn.kind == 0) {
                    if (tIdx > 0) curY += 16.0f;
                    last_turn_y = curY;

                    std::wstring quoteTxt;
                    std::wstring userMain = turn.text;
                    if (!turn.text.empty() && turn.text[0] == kQuoteMark) {
                        size_t endQ = turn.text.find(kQuoteMark, 1);
                        if (endQ != std::wstring::npos) {
                            quoteTxt = AppConfig::trim(turn.text.substr(1, endQ - 1));
                            userMain = AppConfig::trim(turn.text.substr(endQ + 1));
                        }
                    }

                    LayoutBlock blk;
                    blk.kind = BlockKind::UserTurn;
                    blk.y = curY;
                    blk.quote_excerpt = quoteTxt;
                    blk.images = turn.images;

                    float maxTextW = (chatStyle == 0) ? std::max(100.0f, width * 0.78f - 28.0f)
                                                      : std::max(100.0f, width - 20.0f);

                    float maxLineW = 0.0f;
                    if (!blk.images.empty()) {
                        constexpr float kThumb = 46.0f;
                        constexpr float kGap = 6.0f;
                        size_t cnt = std::min<size_t>(blk.images.size(), 5);
                        float stripW = static_cast<float>(cnt) * kThumb + static_cast<float>(cnt - 1) * kGap;
                        maxLineW = std::max(maxLineW, stripW);
                        blk.img_strip_h = kThumb + 6.0f;
                    }

                    if (!quoteTxt.empty()) {
                        std::wstring singleQ = quoteTxt;
                        for (auto& c : singleQ) if (c == L'\r' || c == L'\n') c = L' ';
                        if (singleQ.size() > 140) singleQ = singleQ.substr(0, 137) + L"...";
                        std::vector<InlineSpan> qsp = { { singleQ, false, true, false, false, false, 0, L"" } };
                        blk.quote_lines = wrapRichSpans(hdc, fonts, qsp, std::max(80.0f, maxTextW - 14.0f),
                            0, false, true, fonts.smallReg, (baseFontPx - 2.0f) * 1.42f, spMult);
                        if (blk.quote_lines.size() > 2) blk.quote_lines.resize(2);
                        float qy = 0.0f;
                        for (auto& ql : blk.quote_lines) {
                            ql.y = qy;
                            qy += ql.h;
                            if (!ql.segs.empty()) maxLineW = std::max(maxLineW, ql.segs.back().x + ql.segs.back().w + 14.0f);
                        }
                        blk.quote_h = qy + 8.0f;
                    }

                    auto uLines = splitLines(userMain);
                    float yOff = 0.0f;
                    float preExtra = (blk.img_strip_h > 0.0f ? blk.img_strip_h + 4.0f : 0.0f)
                                   + (blk.quote_h > 0.0f ? blk.quote_h + 6.0f : 0.0f);

                    if (chatStyle == 0) {
                        for (const auto& uln : uLines) {
                            std::vector<InlineSpan> sp = { { uln, false, false, false, false, false, 0, L"" } };
                            auto wrapped = wrapRichSpans(hdc, fonts, sp, maxTextW, 0, false, false, nullptr, 0.0f, spMult);
                            for (auto& wl : wrapped) {
                                wl.y = yOff;
                                yOff += wl.h;
                                if (!wl.segs.empty()) maxLineW = std::max(maxLineW, wl.segs.back().x + wl.segs.back().w);
                                blk.lines.push_back(std::move(wl));
                            }
                        }
                        blk.pill_w = std::clamp(maxLineW + 28.0f, 56.0f, width * 0.84f);
                        blk.h = preExtra + yOff + 16.0f;
                        float px = std::max(2.0f, width - blk.pill_w - 2.0f);
                        indexLinesForSelection(hdc, blk.lines, px + 14.0f, blk.y + 8.0f + preExtra, 0, false);
                    } else if (chatStyle == 1) {
                        float promptLineH = (baseFontPx + 1.5f) * (spMult * 0.95f);
                        for (const auto& uln : uLines) {
                            std::vector<InlineSpan> sp = { { uln, true, false, false, false, false, 0, L"" } };
                            auto wrapped = wrapRichSpans(hdc, fonts, sp, maxTextW, 0, true, false, fonts.promptBold, promptLineH, spMult);
                            for (auto& wl : wrapped) {
                                wl.y = yOff;
                                yOff += wl.h;
                                blk.lines.push_back(std::move(wl));
                            }
                        }
                        blk.h = preExtra + yOff + 6.0f;
                        indexLinesForSelection(hdc, blk.lines, 14.0f, blk.y + 3.0f + preExtra, 0, true, fonts.promptBold);
                    } else {
                        for (const auto& uln : uLines) {
                            std::vector<InlineSpan> sp = { { uln, true, false, false, false, false, 0, L"" } };
                            auto wrapped = wrapRichSpans(hdc, fonts, sp, maxTextW, 0, true, false, nullptr, 0.0f, spMult);
                            for (auto& wl : wrapped) {
                                wl.y = yOff;
                                yOff += wl.h;
                                blk.lines.push_back(std::move(wl));
                            }
                        }
                        blk.h = preExtra + yOff + 4.0f;
                        indexLinesForSelection(hdc, blk.lines, 4.0f, blk.y + 2.0f + preExtra, 0, true);
                    }

                    curY += blk.h + 12.0f;
                    blocks.push_back(std::move(blk));
                    continue;
                }

                if (turn.kind == 2) {
                    if (tIdx > 0) curY += 4.0f;
                    LayoutBlock blk;
                    blk.kind = BlockKind::InfoNote;
                    blk.y = curY;
                    auto iLines = splitLines(turn.text);
                    float yOff = 0.0f;
                    for (const auto& iln : iLines) {
                        std::vector<InlineSpan> sp = { { iln, false, true, false, false, false, 0, L"" } };
                        auto wrapped = wrapRichSpans(hdc, fonts, sp, std::max(80.0f, width - 16.0f), 0, false, false, nullptr, 0.0f, spMult);
                        for (auto& wl : wrapped) {
                            wl.y = yOff;
                            yOff += wl.h;
                            blk.lines.push_back(std::move(wl));
                        }
                    }
                    blk.h = yOff + 8.0f;
                    indexLinesForSelection(hdc, blk.lines, 2.0f, blk.y + 4.0f, 0, false);
                    curY += blk.h + 6.0f;
                    blocks.push_back(std::move(blk));
                    continue;
                }

                // Raw Plain Text Turn (e.g., Clipboard View Full Text — exact characters, no Markdown stripping)
                if (turn.kind == 3) {
                    std::wstring norm;
                    norm.reserve(turn.text.size());
                    for (wchar_t c : turn.text) {
                        if (c == L'\r') continue;
                        if (c == L'\t') norm += L"    ";
                        else norm.push_back(c);
                    }
                    std::vector<std::wstring> rawLns;
                    size_t lp = 0;
                    while (lp <= norm.size()) {
                        size_t nl = norm.find(L'\n', lp);
                        if (nl == std::wstring::npos) { rawLns.push_back(norm.substr(lp)); break; }
                        rawLns.push_back(norm.substr(lp, nl - lp));
                        lp = nl + 1;
                    }
                    for (const auto& rln : rawLns) {
                        if (rln.empty()) {
                            curY += fonts.baseSize * spMult * 0.65f;
                            continue;
                        }
                        LayoutBlock blk;
                        blk.kind = BlockKind::Paragraph;
                        blk.y = curY;
                        std::vector<InlineSpan> sp = { { rln, false, false, false, false, false, 0, L"" } };
                        blk.lines = wrapRichSpans(hdc, fonts, sp, width, 0, false, false, nullptr, 0.0f, spMult);
                        float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                        blk.h = textH;
                        indexLinesForSelection(hdc, blk.lines, 0.0f, blk.y, 0, false);
                        curY += blk.h + 2.0f;
                        blocks.push_back(std::move(blk));
                    }
                    continue;
                }

                // AI Turn: Markdown text blocks
                if (!AppConfig::trim(turn.text).empty()) {
                    auto rawLines = splitLines(turn.text);
                    size_t i = 0;
                    while (i < rawLines.size()) {
                        const std::wstring& line = rawLines[i];
                        std::wstring trimmed = AppConfig::trim(line);

                        if (trimmed.empty()) {
                            curY += 7.0f;
                            i++;
                            continue;
                        }

                        // 1. Fenced Code Block (``` or ~~~)
                        if (trimmed.rfind(L"```", 0) == 0 || trimmed.rfind(L"~~~", 0) == 0) {
                            std::wstring fenceTok = (trimmed[0] == L'~') ? L"~~~" : L"```";
                            std::wstring lang = AppConfig::trim(trimmed.substr(3));
                            std::vector<std::wstring> codeLines;
                            std::wstring joinedCode;
                            i++;
                            while (i < rawLines.size()) {
                                if (AppConfig::trim(rawLines[i]).rfind(fenceTok, 0) == 0) {
                                    i++;
                                    break;
                                }
                                if (!codeLines.empty()) joinedCode.push_back(L'\n');
                                joinedCode += rawLines[i];
                                codeLines.push_back(rawLines[i]);
                                i++;
                            }
                            if (codeLines.empty()) codeLines.push_back(L"");
                            latest_code_block = joinedCode;

                            LayoutBlock blk;
                            blk.kind = BlockKind::CodeBlock;
                            blk.y = curY;
                            blk.label = lang;
                            blk.raw_code = std::move(joinedCode);
                            blk.lines = wrapPlainCodeLines(hdc, fonts, codeLines, std::max(80.0f, width - 28.0f));
                            float contentH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                            blk.h = 30.0f + contentH + 12.0f;
                            indexLinesForSelection(hdc, blk.lines, 14.0f, blk.y + 32.0f, 0, false, fonts.code);
                            curY += blk.h + 10.0f;
                            blocks.push_back(std::move(blk));
                            continue;
                        }

                        // 2. Display Math Block ($$ ... $$ or \[ ... \])
                        bool isDoubleDollar = (trimmed.rfind(L"$$", 0) == 0);
                        bool isBracketMath  = (trimmed.rfind(L"\\[", 0) == 0);
                        if (isDoubleDollar || isBracketMath) {
                            std::wstring closeTok = isDoubleDollar ? L"$$" : L"\\]";
                            std::vector<std::wstring> mathLines;
                            std::wstring rawMath;

                            std::wstring firstRest = AppConfig::trim(trimmed.substr(2));
                            size_t sameLineEnd = firstRest.rfind(closeTok);
                            if (!firstRest.empty() && sameLineEnd != std::wstring::npos && sameLineEnd + 2 == firstRest.size()) {
                                std::wstring single = AppConfig::trim(firstRest.substr(0, sameLineEnd));
                                if (!single.empty()) { mathLines.push_back(single); rawMath = single; }
                                i++;
                            } else {
                                if (!firstRest.empty()) { mathLines.push_back(firstRest); rawMath = firstRest; }
                                i++;
                                while (i < rawLines.size()) {
                                    std::wstring rt = AppConfig::trim(rawLines[i]);
                                    size_t cPos = rt.find(closeTok);
                                    if (cPos != std::wstring::npos) {
                                        std::wstring before = AppConfig::trim(rt.substr(0, cPos));
                                        if (!before.empty()) {
                                            if (!rawMath.empty()) rawMath.push_back(L'\n');
                                            rawMath += before;
                                            mathLines.push_back(before);
                                        }
                                        i++;
                                        break;
                                    }
                                    if (!rt.empty()) {
                                        if (!rawMath.empty()) rawMath.push_back(L'\n');
                                        rawMath += rt;
                                        mathLines.push_back(rt);
                                    }
                                    i++;
                                }
                            }

                            if (!mathLines.empty()) {
                                LayoutBlock blk;
                                blk.kind = BlockKind::MathBlock;
                                blk.y = curY;
                                blk.raw_code = rawMath;
                                float my = 10.0f;
                                for (const auto& ml : mathLines) {
                                    MathRow mr = buildDisplayMathRow(hdc, fonts, ml);
                                    mr.y = my;
                                    if (!mr.plain_text.empty()) {
                                        SelLine sl;
                                        float startX = std::max(14.0f, (width - mr.total_w) * 0.5f);
                                        sl.doc_x = startX;
                                        sl.doc_y = blk.y + mr.y;
                                        sl.h = mr.h;
                                        sl.text_start = plain_text.size();
                                        sl.text = mr.plain_text;
                                        float step = (mr.plain_text.empty()) ? 0.0f : (mr.total_w / (float)mr.plain_text.size());
                                        for (size_t k = 0; k <= mr.plain_text.size(); ++k) {
                                            sl.char_xs.push_back(step * (float)k);
                                        }
                                        plain_text += mr.plain_text + L"\n";
                                        sel_lines.push_back(std::move(sl));
                                    }
                                    my += mr.h + 6.0f;
                                    blk.math_rows.push_back(std::move(mr));
                                }
                                blk.h = std::max(44.0f, my + 8.0f);
                                curY += blk.h + 10.0f;
                                blocks.push_back(std::move(blk));
                                continue;
                            }
                        }

                        // 3. Markdown Table
                        if (line.find(L'|') != std::wstring::npos &&
                            i + 1 < rawLines.size() && isTableSeparator(rawLines[i + 1])) {
                            std::vector<std::vector<std::wstring>> rawRows;
                            rawRows.push_back(splitTableRow(line));
                            i += 2;
                            while (i < rawLines.size() && rawLines[i].find(L'|') != std::wstring::npos &&
                                   !AppConfig::trim(rawLines[i]).empty()) {
                                rawRows.push_back(splitTableRow(rawLines[i]));
                                i++;
                            }

                            size_t numCols = 0;
                            for (const auto& r : rawRows) numCols = std::max(numCols, r.size());
                            if (numCols > 0) {
                                LayoutBlock blk;
                                blk.kind = BlockKind::Table;
                                blk.y = curY;

                                std::vector<float> weights(numCols, 72.0f);
                                for (size_t rIdx = 0; rIdx < rawRows.size(); ++rIdx) {
                                    const auto& r = rawRows[rIdx];
                                    for (size_t c = 0; c < r.size() && c < numCols; ++c) {
                                        float cap = (rIdx == 0) ? 180.0f : 220.0f;
                                        float lenScore = std::clamp(static_cast<float>(r[c].size()) * 5.8f + 34.0f, 72.0f, cap);
                                        weights[c] = std::max(weights[c], lenScore);
                                    }
                                }
                                float minCol = std::min(78.0f, std::max(54.0f, width / static_cast<float>(numCols) * 0.65f));
                                float sumW = 0.0f;
                                for (float wt : weights) sumW += wt;
                                blk.col_widths.resize(numCols);
                                float rawSum = 0.0f;
                                for (size_t c = 0; c < numCols; ++c) {
                                    blk.col_widths[c] = std::max(minCol, (weights[c] / sumW) * width);
                                    rawSum += blk.col_widths[c];
                                }
                                if (rawSum > 1.0f) {
                                    float scale = width / rawSum;
                                    float usedW = 0.0f;
                                    for (size_t c = 0; c < numCols; ++c) {
                                        if (c + 1 == numCols) {
                                            blk.col_widths[c] = std::max(44.0f, width - usedW);
                                        } else {
                                            blk.col_widths[c] = blk.col_widths[c] * scale;
                                            usedW += blk.col_widths[c];
                                        }
                                    }
                                }

                                float rowY = 0.0f;
                                for (size_t rIdx = 0; rIdx < rawRows.size(); ++rIdx) {
                                    TableRowLayout tr;
                                    tr.is_header = (rIdx == 0);
                                    tr.y = rowY;
                                    tr.cells.resize(numCols);
                                    float maxCellH = fonts.baseSize * spMult;

                                    float cx = 0.0f;
                                    for (size_t cIdx = 0; cIdx < numCols; ++cIdx) {
                                        std::wstring cellTxt = (cIdx < rawRows[rIdx].size()) ? rawRows[rIdx][cIdx] : L"";
                                        auto sp = parseInline(cellTxt);
                                        tr.cells[cIdx] = wrapRichSpans(hdc, fonts, sp,
                                            std::max(32.0f, blk.col_widths[cIdx] - 16.0f), 0, tr.is_header, false, nullptr, 0.0f, spMult);
                                        indexLinesForSelection(hdc, tr.cells[cIdx], cx + 8.0f, blk.y + rowY + 7.0f, 0, tr.is_header);
                                        if (!tr.cells[cIdx].empty()) {
                                            float ch = tr.cells[cIdx].back().y + tr.cells[cIdx].back().h;
                                            maxCellH = std::max(maxCellH, ch);
                                        }
                                        cx += blk.col_widths[cIdx];
                                    }
                                    tr.h = maxCellH + 14.0f;
                                    rowY += tr.h;
                                    blk.table_rows.push_back(std::move(tr));
                                }
                                blk.h = rowY;
                                curY += blk.h + 12.0f;
                                blocks.push_back(std::move(blk));
                            }
                            continue;
                        }

                        // 4. Horizontal Rule
                        if (isHorizontalRule(line)) {
                            LayoutBlock blk;
                            blk.kind = BlockKind::Divider;
                            blk.y = curY;
                            blk.h = 12.0f;
                            curY += blk.h + 4.0f;
                            blocks.push_back(std::move(blk));
                            i++;
                            continue;
                        }

                        // 5. Headings (# to ######)
                        if (trimmed[0] == L'#') {
                            int lvl = 0;
                            while (lvl < 6 && lvl < (int)trimmed.size() && trimmed[lvl] == L'#') lvl++;
                            if (lvl > 0 && lvl < (int)trimmed.size() && (trimmed[lvl] == L' ' || trimmed[lvl] == L'\t')) {
                                std::wstring hTxt = AppConfig::trim(trimmed.substr(lvl + 1));
                                while (!hTxt.empty() && hTxt.back() == L'#') hTxt.pop_back();
                                hTxt = AppConfig::trim(hTxt);
                                if (curY > 8.0f) curY += 8.0f;
                                LayoutBlock blk;
                                blk.kind = BlockKind::Heading;
                                blk.level = lvl;
                                blk.y = curY;
                                blk.lines = wrapRichSpans(hdc, fonts, parseInline(hTxt), width, std::min(lvl, 3), true, false, nullptr, 0.0f, spMult);
                                float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                                blk.h = textH + (lvl == 1 ? 6.0f : 3.0f);
                                indexLinesForSelection(hdc, blk.lines, 0.0f, blk.y, std::min(lvl, 3), true);
                                curY += blk.h + 4.0f;
                                blocks.push_back(std::move(blk));
                                i++;
                                continue;
                            }
                        }

                        // 6. Blockquote / Callout (group consecutive '>' lines into one clean block)
                        if (trimmed[0] == L'>') {
                            std::vector<std::wstring> qLines;
                            while (i < rawLines.size()) {
                                std::wstring qt = AppConfig::trim(rawLines[i]);
                                if (qt.empty() || qt[0] != L'>') break;
                                qLines.push_back(AppConfig::trim(qt.substr(1)));
                                i++;
                            }
                            int callout = 0;
                            std::wstring cLabel;
                            if (!qLines.empty()) {
                                std::wstring& first = qLines[0];
                                if (first.rfind(L"[!NOTE]", 0) == 0) { callout = 1; cLabel = L"Note"; first = AppConfig::trim(first.substr(7)); }
                                else if (first.rfind(L"[!TIP]", 0) == 0) { callout = 2; cLabel = L"Tip"; first = AppConfig::trim(first.substr(6)); }
                                else if (first.rfind(L"[!WARNING]", 0) == 0) { callout = 3; cLabel = L"Warning"; first = AppConfig::trim(first.substr(10)); }
                                else if (first.rfind(L"[!IMPORTANT]", 0) == 0) { callout = 1; cLabel = L"Important"; first = AppConfig::trim(first.substr(12)); }
                            }

                            LayoutBlock blk;
                            blk.kind = BlockKind::Blockquote;
                            blk.y = curY;
                            blk.level = callout;
                            blk.label = cLabel;
                            blk.indent = 16.0f;
                            float qMaxW = std::max(80.0f, width - blk.indent - 8.0f);
                            float qYOff = 0.0f;
                            if (!cLabel.empty()) {
                                auto hdrLines = wrapRichSpans(hdc, fonts, parseInline(cLabel), qMaxW, 0, true, false, nullptr, 0.0f, spMult);
                                for (auto& ln : hdrLines) { ln.y = qYOff; qYOff += ln.h; blk.lines.push_back(std::move(ln)); }
                            }
                            for (const auto& ql : qLines) {
                                if (ql.empty()) {
                                    if (!blk.lines.empty()) qYOff += fonts.baseSize * 0.45f;
                                    continue;
                                }
                                auto wrapped = wrapRichSpans(hdc, fonts, parseInline(ql), qMaxW, 0, false, callout == 0, nullptr, 0.0f, spMult);
                                for (auto& ln : wrapped) { ln.y = qYOff; qYOff += ln.h; blk.lines.push_back(std::move(ln)); }
                            }
                            blk.h = std::max(fonts.baseSize * spMult, qYOff) + 6.0f;
                            indexLinesForSelection(hdc, blk.lines, blk.indent, blk.y + 3.0f, 0, false);
                            curY += blk.h + 6.0f;
                            blocks.push_back(std::move(blk));
                            continue;
                        }

                        // 7. Bullet, Task Checkbox, or Numbered List Item
                        size_t leadSp = 0;
                        while (leadSp < line.size() && (line[leadSp] == L' ' || line[leadSp] == L'\t')) leadSp++;
                        std::wstring rest = line.substr(leadSp);

                        bool isBullet = (rest.size() >= 2 && (rest[0] == L'-' || rest[0] == L'*' || rest[0] == L'+' || rest[0] == L'\u2022') &&
                                         (rest[1] == L' ' || rest[1] == L'\t'));
                        std::wstring listPrefix;
                        std::wstring itemBody;
                        int chkState = 0;

                        if (isBullet) {
                            size_t bStart = 1;
                            while (bStart < rest.size() && (rest[bStart] == L' ' || rest[bStart] == L'\t')) bStart++;
                            std::wstring after = rest.substr(bStart);
                            if (after.size() >= 4 && after[0] == L'[' && (after[1] == L' ' || after[1] == L'x' || after[1] == L'X') && after[2] == L']' && after[3] == L' ') {
                                chkState = (after[1] == L' ') ? 1 : 2;
                                listPrefix = L" ";
                                itemBody = AppConfig::trim(after.substr(4));
                            } else {
                                listPrefix = L"\u2022";
                                itemBody = after;
                            }
                        } else {
                            size_t dPos = 0;
                            while (dPos < rest.size() && iswdigit(rest[dPos])) dPos++;
                            if (dPos > 0 && dPos + 1 < rest.size() && (rest[dPos] == L'.' || rest[dPos] == L')') &&
                                (rest[dPos + 1] == L' ' || rest[dPos + 1] == L'\t')) {
                                listPrefix = rest.substr(0, dPos + 1);
                                size_t bStart = dPos + 1;
                                while (bStart < rest.size() && (rest[bStart] == L' ' || rest[bStart] == L'\t')) bStart++;
                                itemBody = rest.substr(bStart);
                            }
                        }

                        if (!listPrefix.empty()) {
                            float nestIndent = std::min(48.0f, static_cast<float>(leadSp / 2) * 14.0f);
                            float prefixW = (chkState > 0) ? 22.0f : std::max(18.0f, measureFastW(hdc, fonts.bold, listPrefix) + 8.0f);

                            LayoutBlock blk;
                            blk.kind = BlockKind::ListItem;
                            blk.y = curY;
                            blk.indent = nestIndent + prefixW;
                            blk.label = listPrefix;
                            blk.level = static_cast<int>(nestIndent);
                            blk.checkbox = chkState;
                            blk.lines = wrapRichSpans(hdc, fonts, parseInline(itemBody),
                                std::max(80.0f, width - blk.indent), 0, false, false, nullptr, 0.0f, spMult);
                            float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                            blk.h = textH;
                            indexLinesForSelection(hdc, blk.lines, blk.indent, blk.y, 0, false);
                            curY += blk.h + 4.0f;
                            blocks.push_back(std::move(blk));
                            i++;
                            continue;
                        }

                        // 8. Standard Paragraph Line
                        LayoutBlock blk;
                        blk.kind = BlockKind::Paragraph;
                        blk.y = curY;
                        blk.lines = wrapRichSpans(hdc, fonts, parseInline(line), width, 0, false, false, nullptr, 0.0f, spMult);
                        float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                        blk.h = textH;
                        indexLinesForSelection(hdc, blk.lines, 0.0f, blk.y, 0, false);
                        curY += blk.h + 4.0f;
                        blocks.push_back(std::move(blk));
                        i++;
                    }
                }

                // AI Turn: Generated Image Cards (from /img)
                for (const auto& imgPath : turn.images) {
                    int origW = 0, origH = 0;
                    float maxImgW = std::min(std::max(160.0f, width - 20.0f), 420.0f);
                    float maxImgH = 260.0f;
                    float dispW = 240.0f, dispH = 160.0f;
                    std::wstring resLbl = L"Generated Image";

                    if (ImageCache::instance().getDimensions(imgPath, 420, 280, origW, origH) && origW > 0 && origH > 0) {
                        double sc = std::min(1.0, std::min(static_cast<double>(maxImgW) / origW, static_cast<double>(maxImgH) / origH));
                        dispW = std::max(120.0f, static_cast<float>(std::round(origW * sc)));
                        dispH = std::max(80.0f, static_cast<float>(std::round(origH * sc)));
                        resLbl = L"Image \u00B7 " + std::to_wstring(origW) + L"\u00D7" + std::to_wstring(origH);
                    }

                    LayoutBlock blk;
                    blk.kind = BlockKind::ImageCard;
                    blk.y = curY + 2.0f;
                    blk.raw_code = imgPath;
                    blk.label = resLbl;
                    blk.img_w = dispW;
                    blk.img_h = dispH;
                    blk.pill_w = std::max(dispW + 16.0f, 220.0f);
                    blk.h = 30.0f + dispH + 10.0f;
                    curY += blk.h + 12.0f;
                    blocks.push_back(std::move(blk));
                }
            }

            total_height = curY + 10.0f;
        }

        void drawToDC(HDC dc, int viewW, int viewH, float scrollY,
                      const AppConfig& cfg, const std::wstring& copiedCodeSnippet,
                      size_t selA = 0, size_t selB = 0) const {

            code_copy_hits.clear();
            link_hits.clear();
            image_action_hits.clear();

            RECT fullRc{ 0, 0, viewW, viewH };
            HBRUSH clearBr = CreateSolidBrush(cfg.bg_color);
            FillRect(dc, &fullRc, clearBr);
            DeleteObject(clearBr);

            bool light = cfg.isLightTheme();
            COLORREF fgCol = cfg.effectiveTextColor();
            COLORREF mutCol = cfg.effectiveMutedColor();
            COLORREF accCol = cfg.accent_color;
            COLORREF softAccCol = light ? blendColor(accCol, RGB(0, 0, 0), 55)
                                        : blendColor(accCol, RGB(255, 255, 255), 95);

            BYTE acR = GetRValue(accCol), acG = GetGValue(accCol), acB = GetBValue(accCol);
            int strokeAlpha = light ? 42 : 34;
            float fW = static_cast<float>(viewW);
            float fH = static_cast<float>(viewH);

            // PASS 1: Vector shapes, cards, inline images, checkboxes, fraction bars & selection highlight
            {
                Gdiplus::Graphics g(dc);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

                COLORREF pillFillCol = light ? blendColor(cfg.bg_color, accCol, 38)
                                             : blendColor(cfg.bg_color, accCol, 68);
                Gdiplus::SolidBrush codePillBr(Gdiplus::Color(light ? 18 : 85, 0, 0, 0));
                Gdiplus::Pen codePillBorder(Gdiplus::Color(strokeAlpha,
                    light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);

                auto drawCodePills = [&](const std::vector<LayoutLine>& lines, float baseX, float baseY) {
                    for (const auto& ln : lines) {
                        float ly = baseY + ln.y;
                        if (ly + ln.h < -4.0f || ly > fH + 4.0f) continue;
                        for (const auto& seg : ln.segs) {
                            if (!seg.code) continue;
                            Gdiplus::GraphicsPath pill;
                            addRoundedPath(pill, baseX + seg.x + 1.0f, ly + 1.0f,
                                std::max(8.0f, seg.w - 2.0f), ln.h - 3.0f, 4.0f);
                            g.FillPath(&codePillBr, &pill);
                            g.DrawPath(&codePillBorder, &pill);
                        }
                    }
                };

                for (const auto& blk : blocks) {
                    float by = blk.y - scrollY;
                    if (by + blk.h < -12.0f || by > fH + 12.0f) continue;

                    switch (blk.kind) {
                    case BlockKind::UserTurn: {
                        float contentX = 4.0f;
                        float contentY = by + 2.0f;
                        if (cfg.chat_style == 0) {
                            float px = std::max(2.0f, fW - blk.pill_w - 2.0f);
                            contentX = px + 14.0f;
                            contentY = by + 8.0f;
                            Gdiplus::GraphicsPath uPath;
                            addRoundedPath(uPath, px, by, blk.pill_w, blk.h, 11.0f);
                            Gdiplus::SolidBrush uBg(toGdipColor(pillFillCol, 255));
                            g.FillPath(&uBg, &uPath);
                            Gdiplus::Pen uPen(Gdiplus::Color(95, acR, acG, acB), 1.0f);
                            g.DrawPath(&uPen, &uPath);

                            if (blk.quote_h > 0.0f) {
                                float qBarY = contentY + (blk.img_strip_h > 0.0f ? blk.img_strip_h + 4.0f : 0.0f) + 1.0f;
                                Gdiplus::GraphicsPath qBar;
                                addRoundedPath(qBar, px + 12.0f, qBarY, 2.5f, blk.quote_h - 6.0f, 1.2f);
                                Gdiplus::SolidBrush qb(Gdiplus::Color(200, acR, acG, acB));
                                g.FillPath(&qb, &qBar);
                            }
                        } else if (cfg.chat_style == 1) {
                            contentX = 14.0f;
                            contentY = by + 3.0f;
                            Gdiplus::GraphicsPath barPath;
                            addRoundedPath(barPath, 1.0f, by + 2.0f, 2.8f, std::max(14.0f, blk.h - 4.0f), 1.4f);
                            Gdiplus::SolidBrush barBr(Gdiplus::Color(235, acR, acG, acB));
                            g.FillPath(&barBr, &barPath);
                        }

                        if (!blk.images.empty()) {
                            constexpr float kThumb = 46.0f;
                            constexpr float kGap = 6.0f;
                            float tx = contentX;
                            Gdiplus::Pen thumbBorder(Gdiplus::Color(70, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                            for (size_t k = 0; k < blk.images.size() && k < 5; ++k) {
                                drawRoundedImage(g, blk.images[k], tx, contentY, kThumb, kThumb, 6.0f, true, 96, 96);
                                Gdiplus::GraphicsPath tp;
                                addRoundedPath(tp, tx, contentY, kThumb, kThumb, 6.0f);
                                g.DrawPath(&thumbBorder, &tp);
                                image_action_hits.push_back({
                                    blk.images[k], true,
                                    { (LONG)tx, (LONG)contentY, (LONG)(tx + kThumb), (LONG)(contentY + kThumb) }
                                });
                                tx += kThumb + kGap;
                            }
                        }
                        break;
                    }
                    case BlockKind::ImageCard: {
                        float cardW = std::min(fW - 2.0f, blk.pill_w);
                        Gdiplus::GraphicsPath cPath;
                        addRoundedPath(cPath, 0.5f, by, cardW, blk.h, 10.0f);
                        COLORREF cbCol = light ? blendColor(cfg.bg_color, RGB(0, 0, 0), 12)
                                               : blendColor(cfg.bg_color, RGB(0, 0, 0), 55);
                        Gdiplus::SolidBrush cBg(toGdipColor(cbCol, 255));
                        g.FillPath(&cBg, &cPath);
                        Gdiplus::Pen cBorder(Gdiplus::Color(strokeAlpha + 10,
                            light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                        g.DrawPath(&cBorder, &cPath);

                        // Header buttons: [Copy] [Open]
                        bool isCopied = (!copiedCodeSnippet.empty() && copiedCodeSnippet == blk.raw_code);
                        float openW = 46.0f;
                        float copyW = isCopied ? 68.0f : 56.0f;
                        float btnH = 19.0f;
                        float openX = cardW - openW - 8.0f;
                        float copyX = openX - copyW - 6.0f;
                        float btnY = by + 5.0f;

                        Gdiplus::GraphicsPath cpBtnPath;
                        addRoundedPath(cpBtnPath, copyX, btnY, copyW, btnH, 5.0f);
                        Gdiplus::SolidBrush cpBtnBg(isCopied
                            ? Gdiplus::Color(55, 52, 211, 153)
                            : Gdiplus::Color(22, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255));
                        g.FillPath(&cpBtnBg, &cpBtnPath);
                        LineIcons::draw(g, isCopied ? LineIcons::IconKind::Check : LineIcons::IconKind::Copy,
                            copyX + 5.0f, btnY + 4.0f, 11.0f,
                            isCopied ? Gdiplus::Color(255, 52, 211, 153) : toGdipColor(mutCol, 220), 1.35f);
                        image_action_hits.push_back({
                            blk.raw_code, false,
                            { (LONG)copyX, (LONG)btnY, (LONG)(copyX + copyW), (LONG)(btnY + btnH) }
                        });

                        Gdiplus::GraphicsPath openPath;
                        addRoundedPath(openPath, openX, btnY, openW, btnH, 5.0f);
                        Gdiplus::SolidBrush openBg(Gdiplus::Color(22, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255));
                        g.FillPath(&openBg, &openPath);
                        image_action_hits.push_back({
                            blk.raw_code, true,
                            { (LONG)openX, (LONG)btnY, (LONG)(openX + openW), (LONG)(btnY + btnH) }
                        });

                        float imgX = 8.0f + std::max(0.0f, (cardW - 16.0f - blk.img_w) * 0.5f);
                        float imgY = by + 30.0f;
                        drawRoundedImage(g, blk.raw_code, imgX, imgY, blk.img_w, blk.img_h, 7.0f, false, 420, 280);
                        image_action_hits.push_back({
                            blk.raw_code, true,
                            { (LONG)imgX, (LONG)imgY, (LONG)(imgX + blk.img_w), (LONG)(imgY + blk.img_h) }
                        });
                        break;
                    }
                    case BlockKind::Heading:
                        drawCodePills(blk.lines, 0.0f, by);
                        if (blk.level == 1) {
                            Gdiplus::Pen hLine(Gdiplus::Color(strokeAlpha, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                            g.DrawLine(&hLine, 0.0f, by + blk.h - 2.0f, fW, by + blk.h - 2.0f);
                        }
                        break;

                    case BlockKind::Paragraph:
                        drawCodePills(blk.lines, 0.0f, by);
                        break;

                    case BlockKind::ListItem:
                        if (blk.checkbox > 0) {
                            float cx = static_cast<float>(blk.level) + 2.0f;
                            float cy = by + 3.0f;
                            Gdiplus::GraphicsPath chkBox;
                            addRoundedPath(chkBox, cx, cy, 13.0f, 13.0f, 3.0f);
                            if (blk.checkbox == 2) {
                                Gdiplus::SolidBrush cb(Gdiplus::Color(220, acR, acG, acB));
                                g.FillPath(&cb, &chkBox);
                                LineIcons::draw(g, LineIcons::IconKind::Check, cx + 1.5f, cy + 1.5f, 10.0f,
                                    Gdiplus::Color(255, 255, 255, 255), 1.6f);
                            } else {
                                Gdiplus::Pen cp(toGdipColor(mutCol, 210), 1.25f);
                                g.DrawPath(&cp, &chkBox);
                            }
                        }
                        drawCodePills(blk.lines, blk.indent, by);
                        break;

                    case BlockKind::Blockquote: {
                        Gdiplus::Color barCol = (blk.level == 2) ? Gdiplus::Color(210, 52, 211, 153)
                                              : (blk.level == 3) ? Gdiplus::Color(210, 251, 191, 36)
                                                                 : Gdiplus::Color(165, acR, acG, acB);
                        Gdiplus::GraphicsPath barPath;
                        addRoundedPath(barPath, 2.0f, by + 3.0f, 2.8f, std::max(10.0f, blk.h - 6.0f), 1.4f);
                        Gdiplus::SolidBrush barBr(barCol);
                        g.FillPath(&barBr, &barPath);
                        drawCodePills(blk.lines, blk.indent, by + 3.0f);
                        break;
                    }
                    case BlockKind::CodeBlock: {
                        Gdiplus::GraphicsPath cbPath;
                        addRoundedPath(cbPath, 0.5f, by, fW - 1.5f, blk.h, 9.0f);
                        COLORREF cbCol = light ? blendColor(cfg.bg_color, RGB(0, 0, 0), 14)
                                               : blendColor(cfg.bg_color, RGB(0, 0, 0), 65);
                        if (cfg.chat_code_style == 0) {
                            Gdiplus::SolidBrush cbBg(toGdipColor(cbCol, 255));
                            g.FillPath(&cbBg, &cbPath);
                        }
                        Gdiplus::Pen cbBorder(Gdiplus::Color(strokeAlpha + 8,
                            light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                        g.DrawPath(&cbBorder, &cbPath);

                        Gdiplus::Pen sepPen(Gdiplus::Color(strokeAlpha,
                            light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                        g.DrawLine(&sepPen, 10.0f, by + 26.0f, fW - 10.0f, by + 26.0f);

                        bool isCopied = (!copiedCodeSnippet.empty() && copiedCodeSnippet == blk.raw_code);
                        float btnW = isCopied ? 68.0f : 58.0f;
                        float btnH = 19.0f;
                        float btnX = fW - btnW - 10.0f;
                        float btnY = by + 4.0f;

                        Gdiplus::GraphicsPath btnPath;
                        addRoundedPath(btnPath, btnX, btnY, btnW, btnH, 5.0f);
                        Gdiplus::SolidBrush btnBg(isCopied
                            ? Gdiplus::Color(55, 52, 211, 153)
                            : Gdiplus::Color(22, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255));
                        g.FillPath(&btnBg, &btnPath);

                        LineIcons::draw(g, isCopied ? LineIcons::IconKind::Check : LineIcons::IconKind::Copy,
                            btnX + 6.0f, btnY + 4.0f, 11.0f,
                            isCopied ? Gdiplus::Color(255, 52, 211, 153) : toGdipColor(mutCol, 220), 1.35f);

                        code_copy_hits.push_back({
                            blk.raw_code,
                            { (LONG)btnX, (LONG)btnY, (LONG)(btnX + btnW), (LONG)(btnY + btnH) }
                        });
                        break;
                    }
                    case BlockKind::MathBlock: {
                        Gdiplus::GraphicsPath mbPath;
                        addRoundedPath(mbPath, 0.5f, by, fW - 1.5f, blk.h, 9.0f);
                        COLORREF mbCol = light ? blendColor(cfg.bg_color, accCol, 12)
                                               : blendColor(cfg.bg_color, RGB(0, 0, 0), 40);
                        Gdiplus::SolidBrush mbBg(toGdipColor(mbCol, 255));
                        g.FillPath(&mbBg, &mbPath);
                        Gdiplus::Pen mbBorder(Gdiplus::Color(55, acR, acG, acB), 1.0f);
                        g.DrawPath(&mbBorder, &mbPath);

                        Gdiplus::Pen fracPen(toGdipColor(fgCol, 220), 1.25f);
                        for (const auto& mr : blk.math_rows) {
                            float baseX = std::max(14.0f, (fW - mr.total_w) * 0.5f);
                            float midY = by + mr.y + mr.h * 0.5f;
                            for (const auto& el : mr.elems) {
                                if (el.is_frac) {
                                    g.DrawLine(&fracPen, baseX + el.x + 2.0f, midY, baseX + el.x + el.w - 2.0f, midY);
                                }
                            }
                        }

                        bool isCopied = (!copiedCodeSnippet.empty() && copiedCodeSnippet == blk.raw_code);
                        float btnW = 24.0f, btnH = 20.0f;
                        float btnX = fW - btnW - 8.0f;
                        float btnY = by + 6.0f;
                        LineIcons::draw(g, isCopied ? LineIcons::IconKind::Check : LineIcons::IconKind::Copy,
                            btnX + 6.0f, btnY + 4.0f, 11.0f,
                            isCopied ? Gdiplus::Color(255, 52, 211, 153) : toGdipColor(mutCol, 185), 1.35f);
                        code_copy_hits.push_back({
                            blk.raw_code,
                            { (LONG)btnX, (LONG)btnY, (LONG)(btnX + btnW), (LONG)(btnY + btnH) }
                        });
                        break;
                    }
                    case BlockKind::Table: {
                        Gdiplus::Pen rowLine(Gdiplus::Color(strokeAlpha,
                            light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                        Gdiplus::Pen hdrLine(Gdiplus::Color(strokeAlpha + 22,
                            light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                        for (size_t rIdx = 0; rIdx < blk.table_rows.size(); ++rIdx) {
                            const auto& row = blk.table_rows[rIdx];
                            float ry = by + row.y;
                            if (ry + row.h < -8.0f || ry > fH + 8.0f) continue;

                            if (row.is_header) {
                                Gdiplus::GraphicsPath hdrPath;
                                addRoundedPath(hdrPath, 0.0f, ry, fW - 1.0f, row.h, 6.0f);
                                Gdiplus::SolidBrush hdrBg(Gdiplus::Color(18,
                                    light ? 0 : 255, light ? 0 : 255, light ? 0 : 255));
                                g.FillPath(&hdrBg, &hdrPath);
                                g.DrawLine(&hdrLine, 0.0f, ry + row.h, fW - 1.0f, ry + row.h);
                            } else {
                                g.DrawLine(&rowLine, 0.0f, ry + row.h, fW - 1.0f, ry + row.h);
                            }
                            float cx = 0.0f;
                            for (size_t cIdx = 0; cIdx < blk.col_widths.size(); ++cIdx) {
                                if (cIdx < row.cells.size()) {
                                    drawCodePills(row.cells[cIdx], cx + 8.0f, ry + 7.0f);
                                }
                                cx += blk.col_widths[cIdx];
                            }
                        }
                        break;
                    }
                    case BlockKind::Divider: {
                        Gdiplus::Pen hrPen(Gdiplus::Color(strokeAlpha + 8,
                            light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                        g.DrawLine(&hrPen, 0.0f, by + 6.0f, fW, by + 6.0f);
                        break;
                    }
                    default:
                        break;
                    }
                }

                // Draw active drag/double-click text selection highlight behind ClearType text
                size_t sA = std::min(selA, selB);
                size_t sB = std::max(selA, selB);
                if (sB > sA) {
                    Gdiplus::SolidBrush selBr(Gdiplus::Color(light ? 88 : 110, acR, acG, acB));
                    for (const auto& sl : sel_lines) {
                        float ly = sl.doc_y - scrollY;
                        if (ly + sl.h < -4.0f || ly > fH + 4.0f) continue;
                        size_t lStart = sl.text_start;
                        size_t lEnd = sl.text_start + sl.text.size();
                        if (sB <= lStart || sA >= lEnd) continue;
                        size_t ca = std::max(sA, lStart) - lStart;
                        size_t cb = std::min(sB, lEnd) - lStart;
                        if (cb <= ca || cb >= sl.char_xs.size()) continue;
                        float x1 = sl.doc_x + sl.char_xs[ca];
                        float x2 = sl.doc_x + sl.char_xs[cb];
                        Gdiplus::GraphicsPath sp;
                        addRoundedPath(sp, x1 - 1.0f, ly, std::max(3.0f, x2 - x1 + 2.0f), sl.h - 1.0f, 3.0f);
                        g.FillPath(&selBr, &sp);
                    }
                }
            }

            // PASS 2: Fast ClearType GDI TextOutW
            int savedDC = SaveDC(dc);
            SetBkMode(dc, TRANSPARENT);

            COLORREF colUserPillTxt = light ? RGB(20, 24, 34) : RGB(248, 250, 255);
            COLORREF colCodeTxt = light ? RGB(30, 41, 59) : RGB(222, 230, 245);
            COLORREF colCopied = RGB(52, 211, 153);

            HFONT activeFont = nullptr;
            COLORREF activeCol = CLR_INVALID;

            auto drawTxt = [&](HFONT f, COLORREF col, float x, float y, const std::wstring& txt) {
                if (txt.empty()) return;
                if (f != activeFont) { SelectObject(dc, f); activeFont = f; }
                if (col != activeCol) { SetTextColor(dc, col); activeCol = col; }
                TextOutW(dc, static_cast<int>(std::round(x)), static_cast<int>(std::round(y)),
                    txt.c_str(), static_cast<int>(txt.size()));
            };

            auto drawSegsAt = [&](const std::vector<LayoutSeg>& segs, float baseX, float baseY, float lineH,
                                  int headingLevel, bool forceBold, COLORREF defaultCol, HFONT overrideFont = nullptr) {
                for (const auto& seg : segs) {
                    HFONT f = overrideFont ? overrideFont : fonts.pickFont(seg, headingLevel, forceBold);
                    float yOff = 1.0f;
                    if (seg.script > 0) yOff = -1.5f;
                    else if (seg.script < 0) yOff = fonts.baseSize * 0.38f;

                    if (seg.code) {
                        drawTxt(f, colCodeTxt, baseX + seg.x + 4.0f, baseY + 1.5f, seg.text);
                    } else {
                        COLORREF c = seg.link ? softAccCol : defaultCol;
                        drawTxt(f, c, baseX + seg.x, baseY + yOff, seg.text);
                        if (seg.link && !seg.url.empty()) {
                            link_hits.push_back({
                                seg.url,
                                { (LONG)(baseX + seg.x), (LONG)baseY, (LONG)(baseX + seg.x + seg.w), (LONG)(baseY + lineH) }
                            });
                        }
                    }
                }
            };

            auto drawLines = [&](const std::vector<LayoutLine>& lines, float baseX, float baseY,
                                 int headingLevel, bool forceBold, COLORREF defaultCol, HFONT overrideFont = nullptr) {
                for (const auto& ln : lines) {
                    float ly = baseY + ln.y;
                    if (ly + ln.h < -4.0f || ly > fH + 4.0f) continue;
                    drawSegsAt(ln.segs, baseX, ly, ln.h, headingLevel, forceBold, defaultCol, overrideFont);
                }
            };

            for (const auto& blk : blocks) {
                float by = blk.y - scrollY;
                if (by + blk.h < -12.0f || by > fH + 12.0f) continue;

                switch (blk.kind) {
                case BlockKind::UserTurn: {
                    float imgExtra = (blk.img_strip_h > 0.0f) ? (blk.img_strip_h + 4.0f) : 0.0f;
                    float qExtra = imgExtra + ((blk.quote_h > 0.0f) ? (blk.quote_h + 6.0f) : 0.0f);
                    if (cfg.chat_style == 0) {
                        float px = std::max(2.0f, fW - blk.pill_w - 2.0f);
                        if (blk.quote_h > 0.0f) {
                            drawLines(blk.quote_lines, px + 20.0f, by + 8.0f + imgExtra, 0, false, mutCol, fonts.smallReg);
                        }
                        drawLines(blk.lines, px + 14.0f, by + 8.0f + qExtra, 0, false, colUserPillTxt);
                    } else if (cfg.chat_style == 1) {
                        if (blk.quote_h > 0.0f) {
                            drawLines(blk.quote_lines, 14.0f, by + 3.0f + imgExtra, 0, false, mutCol, fonts.smallReg);
                        }
                        drawLines(blk.lines, 14.0f, by + 3.0f + qExtra, 0, true, softAccCol, fonts.promptBold);
                    } else {
                        if (blk.quote_h > 0.0f) {
                            drawLines(blk.quote_lines, 4.0f, by + 2.0f + imgExtra, 0, false, mutCol, fonts.smallReg);
                        }
                        drawLines(blk.lines, 4.0f, by + 2.0f + qExtra, 0, true, softAccCol);
                    }
                    break;
                }

                case BlockKind::ImageCard: {
                    float cardW = std::min(fW - 2.0f, blk.pill_w);
                    drawTxt(fonts.smallBold, mutCol, 10.0f, by + 6.0f, blk.label);

                    bool isCopied = (!copiedCodeSnippet.empty() && copiedCodeSnippet == blk.raw_code);
                    float openW = 46.0f;
                    float copyW = isCopied ? 68.0f : 56.0f;
                    float openX = cardW - openW - 8.0f;
                    float copyX = openX - copyW - 6.0f;

                    drawTxt(fonts.smallBold, isCopied ? colCopied : mutCol,
                        copyX + 19.0f, by + 6.0f, isCopied ? L"Copied" : L"Copy");
                    drawTxt(fonts.smallBold, softAccCol,
                        openX + 9.0f, by + 6.0f, L"Open");
                    break;
                }

                case BlockKind::InfoNote:
                    drawLines(blk.lines, 2.0f, by + 4.0f, 0, false, mutCol);
                    break;

                case BlockKind::Heading:
                    drawLines(blk.lines, 0.0f, by, std::min(blk.level, 3), true, (blk.level <= 2) ? softAccCol : fgCol);
                    break;

                case BlockKind::Paragraph:
                    drawLines(blk.lines, 0.0f, by, 0, false, fgCol);
                    break;

                case BlockKind::ListItem:
                    if (blk.checkbox == 0) {
                        drawTxt(fonts.bold, softAccCol, static_cast<float>(blk.level) + 2.0f, by + 1.0f, blk.label);
                    }
                    drawLines(blk.lines, blk.indent, by, 0, false, fgCol);
                    break;

                case BlockKind::Blockquote:
                    drawLines(blk.lines, blk.indent, by + 3.0f, 0, false, blk.level > 0 ? fgCol : mutCol);
                    break;

                case BlockKind::CodeBlock: {
                    if (!blk.label.empty()) {
                        drawTxt(fonts.smallBold, mutCol, 14.0f, by + 5.0f, blk.label);
                    }
                    bool isCopied = (!copiedCodeSnippet.empty() && copiedCodeSnippet == blk.raw_code);
                    float btnW = isCopied ? 68.0f : 58.0f;
                    float btnX = fW - btnW - 10.0f;
                    drawTxt(fonts.smallBold, isCopied ? colCopied : mutCol,
                        btnX + 20.0f, by + 5.0f, isCopied ? L"Copied" : L"Copy");

                    float codeY = by + 32.0f;
                    for (const auto& ln : blk.lines) {
                        float ly = codeY + ln.y;
                        if (ly + ln.h < -4.0f || ly > fH + 4.0f) continue;
                        if (!ln.segs.empty()) {
                            drawTxt(fonts.code, colCodeTxt, 14.0f, ly + 1.0f, ln.segs[0].text);
                        }
                    }
                    break;
                }
                case BlockKind::MathBlock: {
                    for (const auto& mr : blk.math_rows) {
                        float baseX = std::max(14.0f, (fW - mr.total_w) * 0.5f);
                        float midY = by + mr.y + mr.h * 0.5f;
                        for (const auto& el : mr.elems) {
                            if (el.is_frac) {
                                float numX = baseX + el.x + (el.w - el.num_w) * 0.5f;
                                float denX = baseX + el.x + (el.w - el.den_w) * 0.5f;
                                drawSegsAt(el.num_segs, numX, midY - fonts.baseSize * 1.25f, fonts.baseSize * 1.2f, 0, false, fgCol);
                                drawSegsAt(el.den_segs, denX, midY + 3.0f, fonts.baseSize * 1.2f, 0, false, fgCol);
                            } else {
                                drawSegsAt(el.segs, baseX + el.x, midY - fonts.baseSize * 0.65f, fonts.baseSize * 1.3f, 0, false, fgCol);
                            }
                        }
                    }
                    break;
                }
                case BlockKind::Table:
                    for (const auto& row : blk.table_rows) {
                        float ry = by + row.y;
                        if (ry + row.h < -8.0f || ry > fH + 8.0f) continue;
                        float cx = 0.0f;
                        COLORREF rowCol = row.is_header ? softAccCol : fgCol;
                        for (size_t cIdx = 0; cIdx < blk.col_widths.size(); ++cIdx) {
                            if (cIdx < row.cells.size()) {
                                drawLines(row.cells[cIdx], cx + 8.0f, ry + 7.0f, 0, row.is_header, rowCol);
                            }
                            cx += blk.col_widths[cIdx];
                        }
                    }
                    break;

                default:
                    break;
                }
            }

            RestoreDC(dc, savedDC);
        }
    };

    // 32-bit DIBSection viewport cache with opaque alpha restoration for UpdateLayeredWindow compositing
    struct ViewportCache {
        HDC dc = nullptr;
        HBITMAP bmp = nullptr;
        HBITMAP oldBmp = nullptr;
        uint32_t* bits = nullptr;
        int w = 0;
        int h = 0;
        uint64_t layoutVer = 0;
        float scrollY = -1.0f;
        COLORREF bg = 0;
        COLORREF acc = 0;
        COLORREF txt = 0;
        int style = -1;
        int codeStyle = -1;
        size_t selA = 0;
        size_t selB = 0;
        std::wstring copiedSnip;

        ViewportCache() = default;
        ~ViewportCache() { destroy(); }
        ViewportCache(const ViewportCache&) = delete;
        ViewportCache& operator=(const ViewportCache&) = delete;

        void invalidate() {
            layoutVer = 0;
            scrollY = -1.0f;
        }

        void destroy() {
            if (dc) {
                if (oldBmp) SelectObject(dc, oldBmp);
                if (bmp) DeleteObject(bmp);
                DeleteDC(dc);
            }
            dc = nullptr;
            bmp = nullptr;
            oldBmp = nullptr;
            bits = nullptr;
            w = h = 0;
            invalidate();
        }

        void ensureRendered(HDC refDC, const DocumentLayout& layout,
                            int reqW, int reqH, float curScroll,
                            const AppConfig& cfg, const std::wstring& copiedCodeSnippet,
                            size_t curSelA = 0, size_t curSelB = 0) {
            if (reqW <= 0 || reqH <= 0) return;

            COLORREF effTxt = cfg.effectiveTextColor();
            if (dc && bmp && bits && w == reqW && h == reqH &&
                layoutVer == layout.version &&
                std::abs(scrollY - curScroll) < 0.25f &&
                bg == cfg.bg_color && acc == cfg.accent_color && txt == effTxt &&
                style == cfg.chat_style && codeStyle == cfg.chat_code_style &&
                selA == curSelA && selB == curSelB &&
                copiedSnip == copiedCodeSnippet) {
                return;
            }

            if (!dc || !bits || w != reqW || h != reqH) {
                destroy();
                dc = CreateCompatibleDC(refDC);
                BITMAPINFO bmi{};
                bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bmi.bmiHeader.biWidth = reqW;
                bmi.bmiHeader.biHeight = -reqH;
                bmi.bmiHeader.biPlanes = 1;
                bmi.bmiHeader.biBitCount = 32;
                bmi.bmiHeader.biCompression = BI_RGB;
                void* pBits = nullptr;
                bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &pBits, nullptr, 0);
                if (!bmp || !pBits) {
                    destroy();
                    return;
                }
                bits = static_cast<uint32_t*>(pBits);
                oldBmp = (HBITMAP)SelectObject(dc, bmp);
                w = reqW;
                h = reqH;
            }

            layout.drawToDC(dc, reqW, reqH, curScroll, cfg, copiedCodeSnippet, curSelA, curSelB);
            GdiFlush();
            size_t totalPx = static_cast<size_t>(reqW) * static_cast<size_t>(reqH);
            for (size_t i = 0; i < totalPx; ++i) {
                bits[i] |= 0xFF000000u;
            }

            layoutVer = layout.version;
            scrollY = curScroll;
            bg = cfg.bg_color;
            acc = cfg.accent_color;
            txt = effTxt;
            style = cfg.chat_style;
            codeStyle = cfg.chat_code_style;
            selA = curSelA;
            selB = curSelB;
            copiedSnip = copiedCodeSnippet;
        }
    };
} // namespace QpMarkdown
