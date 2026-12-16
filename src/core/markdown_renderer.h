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

    enum class MathElemKind {
        Run,
        Frac,
        Binom,
        SubSup
    };

    struct MathElem {
        MathElemKind kind = MathElemKind::Run;
        bool big_op = false;
        bool break_before = false;
        float x = 0.0f;
        float w = 0.0f;
        std::vector<LayoutSeg> segs;
        std::vector<LayoutSeg> num_segs;
        std::vector<LayoutSeg> den_segs;
        float base_w = 0.0f;
        float num_w = 0.0f;
        float den_w = 0.0f;
    };

    struct MathRow {
        float y = 0.0f;
        float h = 0.0f;
        float total_w = 0.0f;
        int delim_kind = 0; // 0=none, 1=cases '{', 2=pmatrix '()', 3=bmatrix '[]', 4=vmatrix '||', 5=Vmatrix '‖‖', 6=Bmatrix '{}'
        bool delim_first = false;
        bool delim_last = false;
        std::wstring eq_tag;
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
        HFONT mathOp = nullptr;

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
            del(h1); del(h2); del(h3); del(smallReg); del(smallBold); del(promptBold); del(mathOp);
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
            mathOp       = makeFont(basePx * 1.42f, FW_NORMAL, false, false, false, faceName.c_str());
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

    // ==================== COMPREHENSIVE PHYSICS, CHEMISTRY & MATHS LATEX PARSER ====================
    inline const std::unordered_map<std::wstring, std::wstring>& latexSymbolTable() {
        static const std::unordered_map<std::wstring, std::wstring> tbl = {
            // Greek lowercase & uppercase
            {L"alpha", L"\u03B1"}, {L"beta", L"\u03B2"}, {L"gamma", L"\u03B3"}, {L"delta", L"\u03B4"},
            {L"epsilon", L"\u03B5"}, {L"varepsilon", L"\u03B5"}, {L"zeta", L"\u03B6"}, {L"eta", L"\u03B7"},
            {L"theta", L"\u03B8"}, {L"vartheta", L"\u03D1"}, {L"iota", L"\u03B9"}, {L"kappa", L"\u03BA"}, {L"varkappa", L"\u03F0"},
            {L"lambda", L"\u03BB"}, {L"mu", L"\u03BC"}, {L"nu", L"\u03BD"}, {L"xi", L"\u03BE"},
            {L"pi", L"\u03C0"}, {L"varpi", L"\u03D6"}, {L"rho", L"\u03C1"}, {L"varrho", L"\u03F1"},
            {L"sigma", L"\u03C3"}, {L"varsigma", L"\u03C2"}, {L"tau", L"\u03C4"}, {L"upsilon", L"\u03C5"},
            {L"phi", L"\u03C6"}, {L"varphi", L"\u03C6"}, {L"chi", L"\u03C7"}, {L"psi", L"\u03C8"}, {L"omega", L"\u03C9"},
            {L"Gamma", L"\u0393"}, {L"Delta", L"\u0394"}, {L"Theta", L"\u0398"}, {L"Lambda", L"\u039B"},
            {L"Xi", L"\u039E"}, {L"Pi", L"\u03A0"}, {L"Sigma", L"\u03A3"}, {L"Upsilon", L"\u03A5"},
            {L"Phi", L"\u03A6"}, {L"Psi", L"\u03A8"}, {L"Omega", L"\u03A9"},
            // Operators & relations
            {L"times", L"\u00D7"}, {L"cdot", L"\u00B7"}, {L"div", L"\u00F7"}, {L"pm", L"\u00B1"}, {L"mp", L"\u2213"},
            {L"neq", L"\u2260"}, {L"ne", L"\u2260"}, {L"leq", L"\u2264"}, {L"le", L"\u2264"}, {L"leqslant", L"\u2264"},
            {L"geq", L"\u2265"}, {L"ge", L"\u2265"}, {L"geqslant", L"\u2265"},
            {L"approx", L"\u2248"}, {L"equiv", L"\u2261"}, {L"sim", L"\u223C"}, {L"simeq", L"\u2243"},
            {L"cong", L"\u2245"}, {L"propto", L"\u221D"}, {L"ll", L"\u226A"}, {L"gg", L"\u226B"},
            {L"prec", L"\u227A"}, {L"succ", L"\u227B"}, {L"preceq", L"\u2AAF"}, {L"succeq", L"\u2AB0"},
            {L"doteq", L"\u2250"}, {L"triangleq", L"\u225C"}, {L"asymp", L"\u224D"}, {L"models", L"\u22A7"}, {L"vdash", L"\u22A2"},
            // Calculus, geometry, logic, sets
            {L"infty", L"\u221E"}, {L"partial", L"\u2202"}, {L"nabla", L"\u2207"},
            {L"int", L"\u222B"}, {L"iint", L"\u222C"}, {L"iiint", L"\u222D"}, {L"oint", L"\u222E"},
            {L"sum", L"\u2211"}, {L"prod", L"\u220F"}, {L"coprod", L"\u2210"},
            {L"bigcup", L"\u22C3"}, {L"bigcap", L"\u22C2"}, {L"bigoplus", L"\u2A01"}, {L"bigotimes", L"\u2A02"},
            {L"degree", L"\u00B0"}, {L"circ", L"\u00B0"}, {L"prime", L"\u2032"},
            {L"angle", L"\u2220"}, {L"measuredangle", L"\u2221"}, {L"perp", L"\u22A5"}, {L"parallel", L"\u2225"},
            {L"triangle", L"\u25B3"}, {L"Box", L"\u25A1"}, {L"square", L"\u25A1"},
            {L"therefore", L"\u2234"}, {L"because", L"\u2235"}, {L"forall", L"\u2200"}, {L"exists", L"\u2203"}, {L"nexists", L"\u2204"},
            {L"in", L"\u2208"}, {L"notin", L"\u2209"}, {L"ni", L"\u220B"},
            {L"subset", L"\u2282"}, {L"subseteq", L"\u2286"}, {L"supset", L"\u2283"}, {L"supseteq", L"\u2287"},
            {L"cup", L"\u222A"}, {L"cap", L"\u2229"}, {L"setminus", L"\\"}, {L"backslash", L"\\"},
            {L"emptyset", L"\u2205"}, {L"varnothing", L"\u2205"}, {L"neg", L"\u00AC"}, {L"lnot", L"\u00AC"},
            {L"land", L"\u2227"}, {L"wedge", L"\u2227"}, {L"lor", L"\u2228"}, {L"vee", L"\u2228"},
            {L"dots", L"\u2026"}, {L"ldots", L"\u2026"}, {L"cdots", L"\u22EF"}, {L"vdots", L"\u22EE"}, {L"ddots", L"\u22F1"},
            {L"hbar", L"\u210F"}, {L"ell", L"\u2113"}, {L"Re", L"\u211C"}, {L"Im", L"\u2111"}, {L"aleph", L"\u2135"}, {L"wp", L"\u2118"},
            {L"star", L"\u2605"}, {L"ast", L"\u2217"}, {L"bullet", L"\u2022"},
            {L"oplus", L"\u2295"}, {L"otimes", L"\u2297"}, {L"odot", L"\u2299"},
            {L"dagger", L"\u2020"}, {L"ddagger", L"\u2021"}, {L"top", L"\u22A4"}, {L"bot", L"\u22A5"}, {L"checkmark", L"\u2713"},
            // Delimiters
            {L"langle", L"\u27E8"}, {L"rangle", L"\u27E9"},
            {L"lfloor", L"\u230A"}, {L"rfloor", L"\u230B"}, {L"lceil", L"\u2308"}, {L"rceil", L"\u2309"},
            {L"lvert", L"|"}, {L"rvert", L"|"}, {L"vert", L"|"}, {L"mid", L" | "},
            {L"lVert", L"\u2016"}, {L"rVert", L"\u2016"}, {L"Vert", L"\u2016"},
            {L"lbrace", L"{"}, {L"rbrace", L"}"}, {L"lbrack", L"["}, {L"rbrack", L"]"},
            // Arrows & chemistry arrows
            {L"rightarrow", L"\u2192"}, {L"to", L"\u2192"}, {L"longrightarrow", L"\u27F6"},
            {L"leftarrow", L"\u2190"}, {L"gets", L"\u2190"}, {L"longleftarrow", L"\u27F5"},
            {L"leftrightarrow", L"\u2194"}, {L"longleftrightarrow", L"\u27F7"},
            {L"Rightarrow", L"\u21D2"}, {L"implies", L"\u21D2"}, {L"Longrightarrow", L"\u27F9"},
            {L"Leftarrow", L"\u21D0"}, {L"impliedby", L"\u21D0"}, {L"Longleftarrow", L"\u27F8"},
            {L"Leftrightarrow", L"\u21D4"}, {L"iff", L"\u21D4"}, {L"Longleftrightarrow", L"\u27FA"},
            {L"mapsto", L"\u21A6"}, {L"longmapsto", L"\u27FC"},
            {L"rightleftharpoons", L"\u21CC"}, {L"leftrightharpoons", L"\u21CB"},
            {L"uparrow", L"\u2191"}, {L"downarrow", L"\u2193"}, {L"updownarrow", L"\u2195"},
            {L"nearrow", L"\u2197"}, {L"searrow", L"\u2198"},
            // Physics / Chemistry standalone symbols
            {L"AA", L"\u00C5"}, {L"angstrom", L"\u00C5"}, {L"ohm", L"\u03A9"}, {L"celsius", L"\u00B0C"}
        };
        return tbl;
    }

    inline bool isLatexMathFunction(const std::wstring& cmd) {
        static const std::unordered_map<std::wstring, int> fns = {
            {L"sin",1},{L"cos",1},{L"tan",1},{L"cot",1},{L"sec",1},{L"csc",1},
            {L"arcsin",1},{L"arccos",1},{L"arctan",1},{L"arccot",1},{L"arcsec",1},{L"arccsc",1},
            {L"sinh",1},{L"cosh",1},{L"tanh",1},{L"coth",1},{L"sech",1},{L"csch",1},
            {L"ln",1},{L"log",1},{L"exp",1},{L"lim",1},{L"limsup",1},{L"liminf",1},
            {L"max",1},{L"min",1},{L"sup",1},{L"inf",1},{L"det",1},{L"gcd",1},{L"lcm",1},
            {L"arg",1},{L"deg",1},{L"dim",1},{L"ker",1},{L"hom",1},{L"Pr",1},
            {L"mod",1},{L"bmod",1},{L"pmod",1},{L"sgn",1},{L"erf",1},{L"Var",1},{L"Cov",1},
            {L"tr",1},{L"rank",1},{L"span",1},{L"diag",1},{L"Res",1}
        };
        return fns.find(cmd) != fns.end();
    }

    inline bool isLatexSpacingOperator(const std::wstring& cmd) {
        static const std::unordered_map<std::wstring, int> ops = {
            {L"times",1},{L"cdot",1},{L"div",1},{L"pm",1},{L"mp",1},
            {L"neq",1},{L"ne",1},{L"leq",1},{L"le",1},{L"leqslant",1},
            {L"geq",1},{L"ge",1},{L"geqslant",1},{L"approx",1},{L"equiv",1},
            {L"sim",1},{L"simeq",1},{L"cong",1},{L"propto",1},{L"ll",1},{L"gg",1},
            {L"in",1},{L"notin",1},{L"subset",1},{L"subseteq",1},{L"supset",1},{L"supseteq",1},
            {L"cup",1},{L"cap",1},{L"land",1},{L"lor",1},{L"wedge",1},{L"vee",1},
            {L"oplus",1},{L"otimes",1},{L"odot",1},{L"perp",1},{L"parallel",1},
            {L"rightarrow",1},{L"to",1},{L"longrightarrow",1},{L"leftarrow",1},{L"gets",1},{L"longleftarrow",1},
            {L"leftrightarrow",1},{L"longleftrightarrow",1},{L"Rightarrow",1},{L"implies",1},{L"Longrightarrow",1},
            {L"Leftarrow",1},{L"impliedby",1},{L"Longleftarrow",1},{L"Leftrightarrow",1},{L"iff",1},{L"Longleftrightarrow",1},
            {L"mapsto",1},{L"longmapsto",1},{L"rightleftharpoons",1},{L"leftrightharpoons",1}
        };
        return ops.find(cmd) != ops.end();
    }

    inline bool isLatexSizeOrLayoutCmd(const std::wstring& cmd) {
        static const std::unordered_map<std::wstring, int> ign = {
            {L"left",1},{L"right",1},{L"middle",1},
            {L"big",1},{L"Big",1},{L"bigg",1},{L"Bigg",1},
            {L"bigl",1},{L"bigr",1},{L"bigm",1},
            {L"Bigl",1},{L"Bigr",1},{L"Bigm",1},
            {L"biggl",1},{L"biggr",1},{L"biggm",1},
            {L"Biggl",1},{L"Biggr",1},{L"Biggm",1},
            {L"displaystyle",1},{L"textstyle",1},{L"scriptstyle",1},{L"scriptscriptstyle",1},
            {L"limits",1},{L"nolimits",1},{L"mathstrut",1},{L"strut",1},
            {L"nonumber",1},{L"notag",1},{L"allowbreak",1},{L"nobreak",1},
            {L"linebreak",1},{L"hfill",1},{L"vfill",1},{L"smash",1},{L"mathclap",1},{L"mathrlap",1},{L"mathllap",1}
        };
        return ign.find(cmd) != ign.end();
    }

    inline std::wstring mapBlackboardChar(wchar_t c) {
        switch (c) {
        case L'R': return L"\u211D";
        case L'N': return L"\u2115";
        case L'Z': return L"\u2124";
        case L'Q': return L"\u211A";
        case L'C': return L"\u2102";
        case L'H': return L"\u210D";
        case L'P': return L"\u2119";
        case L'E': return L"\U0001D53C";
        case L'F': return L"\U0001D53D";
        case L'K': return L"\U0001D542";
        case L'I': return L"\U0001D540";
        default: return std::wstring(1, c);
        }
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

    inline bool outEndsWithWordLike(const std::vector<InlineSpan>& out) {
        if (out.empty() || out.back().text.empty()) return false;
        wchar_t ch = out.back().text.back();
        if (ch == L'\u0394' || ch == L'\u03B4' || ch == L'\u2202' || ch == L'\u2207') return false; // Δ, δ, ∂, ∇ bind tightly to ΔH, Δx, ∂y, ∇f
        if (iswalnum(ch)) return true;
        if (ch >= 0x0370 && ch <= 0x03FF) return true; // Greek letters
        if (ch == L')' || ch == L']' || ch == L'}' || ch == L'\u00B0' || ch == L'\u2032') return true;
        return false;
    }

    inline bool outEndsWithSpace(const std::vector<InlineSpan>& out) {
        return !out.empty() && !out.back().text.empty() && out.back().text.back() == L' ';
    }

    inline std::wstring readLatexGroup(const std::wstring& s, size_t& i) {
        while (i < s.size() && (s[i] == L' ' || s[i] == L'\t')) i++;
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

    inline std::wstring readLatexOptBracket(const std::wstring& s, size_t& i) {
        size_t save = i;
        while (i < s.size() && (s[i] == L' ' || s[i] == L'\t')) i++;
        if (i >= s.size() || s[i] != L'[') { i = save; return L""; }
        int depth = 1;
        size_t start = ++i;
        while (i < s.size() && depth > 0) {
            if (s[i] == L'\\' && i + 1 < s.size()) { i += 2; continue; }
            if (s[i] == L'[') depth++;
            else if (s[i] == L']') depth--;
            if (depth > 0) i++;
        }
        std::wstring res = s.substr(start, i - start);
        if (i < s.size() && s[i] == L']') i++;
        return res;
    }

    inline bool isSimpleToken(const std::wstring& s) {
        std::wstring t = AppConfig::trim(s);
        if (t.empty() || t.size() > 10) return false;
        for (wchar_t c : t) {
            if (c == L' ' || c == L'+' || c == L'-' || c == L'=' || c == L'\\') return false;
        }
        return true;
    }

    inline void parseLatexSpans(const std::wstring& s, bool bold, bool italic, int script,
                                std::vector<InlineSpan>& out, bool uprightMode = false);

    inline void parseSiUnit(const std::wstring& u, bool bold, int script, std::vector<InlineSpan>& out) {
        static const std::unordered_map<std::wstring, std::wstring> units = {
            {L"meter",L"m"},{L"metre",L"m"},{L"second",L"s"},{L"gram",L"g"},{L"kilogram",L"kg"},
            {L"mole",L"mol"},{L"kelvin",L"K"},{L"ampere",L"A"},{L"volt",L"V"},{L"ohm",L"\u03A9"},
            {L"watt",L"W"},{L"joule",L"J"},{L"newton",L"N"},{L"pascal",L"Pa"},{L"hertz",L"Hz"},
            {L"coulomb",L"C"},{L"farad",L"F"},{L"henry",L"H"},{L"tesla",L"T"},{L"weber",L"Wb"},
            {L"siemens",L"S"},{L"lumen",L"lm"},{L"lux",L"lx"},{L"becquerel",L"Bq"},
            {L"electronvolt",L"eV"},{L"liter",L"L"},{L"litre",L"L"},{L"angstrom",L"\u00C5"},
            {L"celsius",L"\u00B0C"},{L"degree",L"\u00B0"},{L"radian",L"rad"},{L"steradian",L"sr"},
            {L"minute",L"min"},{L"hour",L"h"},{L"day",L"d"},{L"percent",L"%"},
            {L"kilo",L"k"},{L"milli",L"m"},{L"micro",L"\u03BC"},{L"nano",L"n"},{L"pico",L"p"},
            {L"femto",L"f"},{L"centi",L"c"},{L"deci",L"d"},{L"mega",L"M"},{L"giga",L"G"},{L"tera",L"T"}
        };
        size_t i = 0, n = u.size();
        while (i < n) {
            if (u[i] == L'\\') {
                i++;
                size_t st = i;
                while (i < n && iswalpha(u[i])) i++;
                std::wstring cmd = u.substr(st, i - st);
                if (cmd == L"per") {
                    pushSpanMerged(out, L"/", bold, false, false, false, false, script);
                } else if (cmd == L"squared") {
                    pushSpanMerged(out, L"2", bold, false, false, false, false, 1);
                } else if (cmd == L"cubed") {
                    pushSpanMerged(out, L"3", bold, false, false, false, false, 1);
                } else if (cmd == L"tothe") {
                    std::wstring expG = readLatexGroup(u, i);
                    parseLatexSpans(expG, bold, false, 1, out, true);
                } else {
                    auto it = units.find(cmd);
                    if (it != units.end()) {
                        pushSpanMerged(out, it->second, bold, false, false, false, false, script);
                    } else {
                        pushSpanMerged(out, cmd, bold, false, false, false, false, script);
                    }
                }
            } else if (u[i] == L'^' || u[i] == L'_') {
                int sc = (u[i] == L'^') ? 1 : -1;
                i++;
                std::wstring grp = readLatexGroup(u, i);
                parseLatexSpans(grp, bold, false, sc, out, true);
            } else if (u[i] == L'.') {
                pushSpanMerged(out, L"\u00B7", bold, false, false, false, false, script);
                i++;
            } else {
                pushSpanMerged(out, std::wstring(1, u[i++]), bold, false, false, false, false, script);
            }
        }
    }

    inline void parseLatexChemistry(const std::wstring& ce, bool bold, int script, std::vector<InlineSpan>& out) {
        size_t i = 0;
        const size_t n = ce.size();
        bool atFormulaStart = true;

        auto consumeArrowConditions = [&](const std::wstring& arrowSym) {
            std::wstring above = readLatexOptBracket(ce, i);
            std::wstring below = readLatexOptBracket(ce, i);
            pushSpanMerged(out, (outEndsWithSpace(out) ? arrowSym : (L" " + arrowSym)), bold, false, false, false, false, script);
            if (!above.empty() || !below.empty()) {
                pushSpanMerged(out, L"(", bold, false, false, false, false, 1);
                if (!above.empty()) parseLatexChemistry(above, bold, 1, out);
                if (!below.empty()) {
                    if (!above.empty()) pushSpanMerged(out, L"/", bold, false, false, false, false, 1);
                    parseLatexChemistry(below, bold, 1, out);
                }
                pushSpanMerged(out, L")", bold, false, false, false, false, 1);
            }
            pushSpanMerged(out, L" ", bold, false, false, false, false, script);
            atFormulaStart = true;
        };

        while (i < n) {
            wchar_t c = ce[i];
            if (c == L' ' || c == L'\t') {
                while (i < n && (ce[i] == L' ' || ce[i] == L'\t')) i++;
                if (!outEndsWithSpace(out)) {
                    pushSpanMerged(out, L" ", bold, false, false, false, false, script);
                }
                atFormulaStart = true;
                continue;
            }
            if (ce.compare(i, 4, L"<=>>") == 0 || ce.compare(i, 4, L"<<=>") == 0) {
                i += 4;
                consumeArrowConditions(L"\u21CC");
                continue;
            }
            if (ce.compare(i, 3, L"<=>") == 0) {
                i += 3;
                consumeArrowConditions(L"\u21CC");
                continue;
            }
            if (ce.compare(i, 3, L"<->") == 0) {
                i += 3;
                consumeArrowConditions(L"\u2194");
                continue;
            }
            if (ce.compare(i, 2, L"->") == 0) {
                i += 2;
                consumeArrowConditions(L"\u2192");
                continue;
            }
            if (ce.compare(i, 2, L"<-") == 0) {
                i += 2;
                consumeArrowConditions(L"\u2190");
                continue;
            }
            if (ce.compare(i, 3, L"(v)") == 0) {
                pushSpanMerged(out, L"\u2193", bold, false, false, false, false, script);
                i += 3;
                continue;
            }
            if (ce.compare(i, 3, L"(^)") == 0) {
                pushSpanMerged(out, L"\u2191", bold, false, false, false, false, script);
                i += 3;
                continue;
            }
            if (c == L'\\') {
                size_t cmdStart = i + 1;
                size_t k = cmdStart;
                while (k < n && iswalpha(ce[k])) k++;
                std::wstring cmd = ce.substr(cmdStart, k - cmdStart);
                if (!cmd.empty()) {
                    i = k;
                    if (cmd == L"text" || cmd == L"mathrm") {
                        std::wstring grp = readLatexGroup(ce, i);
                        pushSpanMerged(out, grp, bold, false, false, false, false, script);
                    } else {
                        const auto& tbl = latexSymbolTable();
                        auto it = tbl.find(cmd);
                        if (it != tbl.end()) pushSpanMerged(out, it->second, bold, false, false, false, false, script);
                        else pushSpanMerged(out, cmd, bold, false, false, false, false, script);
                    }
                    atFormulaStart = false;
                    continue;
                }
                i++;
                if (i < n) pushSpanMerged(out, std::wstring(1, ce[i++]), bold, false, false, false, false, script);
                continue;
            }
            if (c == L'^' || c == L'_') {
                int sc = (c == L'^') ? 1 : -1;
                i++;
                if (i < n && ce[i] == L'{') {
                    std::wstring grp = readLatexGroup(ce, i);
                    parseLatexSpans(grp, bold, false, sc, out, true);
                } else {
                    std::wstring tok;
                    while (i < n && (iswdigit(ce[i]) || ce[i] == L'+' || ce[i] == L'-')) {
                        wchar_t ch = ce[i++];
                        tok.push_back(ch == L'-' ? L'\u2212' : ch);
                        if (ch == L'+' || ch == L'-') break;
                    }
                    if (tok.empty() && i < n) tok.push_back(ce[i++]);
                    pushSpanMerged(out, tok, bold, false, false, false, false, sc);
                }
                atFormulaStart = false;
                continue;
            }
            if (c == L'#') {
                pushSpanMerged(out, L"\u2261", bold, false, false, false, false, script);
                i++;
                continue;
            }
            if ((c == L'.' || c == L'*') && !atFormulaStart && i + 1 < n && (iswdigit(ce[i + 1]) || iswalpha(ce[i + 1]))) {
                pushSpanMerged(out, L"\u00B7", bold, false, false, false, false, script);
                i++;
                atFormulaStart = true;
                continue;
            }
            if (!atFormulaStart && (c == L'+' || c == L'-')) {
                bool atTokenEnd = (i + 1 >= n || ce[i + 1] == L' ' || ce[i + 1] == L',' ||
                                   ce[i + 1] == L')' || ce[i + 1] == L']' || ce[i + 1] == L';');
                if (atTokenEnd) {
                    pushSpanMerged(out, (c == L'-') ? L"\u2212" : L"+", bold, false, false, false, false, 1);
                    i++;
                    continue;
                }
            }
            if (iswdigit(c) && !atFormulaStart) {
                size_t k = i;
                while (k < n && iswdigit(ce[k])) k++;
                if (k < n && (ce[k] == L'+' || ce[k] == L'-') &&
                    (k + 1 >= n || ce[k + 1] == L' ' || ce[k + 1] == L',' || ce[k + 1] == L')')) {
                    std::wstring chg = ce.substr(i, k - i);
                    chg.push_back(ce[k] == L'-' ? L'\u2212' : L'+');
                    pushSpanMerged(out, chg, bold, false, false, false, false, 1);
                    i = k + 1;
                    continue;
                }
                std::wstring digs = ce.substr(i, k - i);
                pushSpanMerged(out, digs, bold, false, false, false, false, -1);
                i = k;
                continue;
            }
            if (c == L'{' || c == L'}') { i++; continue; }

            if (c == L'-' && !atFormulaStart) {
                pushSpanMerged(out, L"\u2212", bold, false, false, false, false, script);
                i++;
                continue;
            }
            pushSpanMerged(out, std::wstring(1, c), bold, false, false, false, false, script);
            if (iswalpha(c) || c == L')' || c == L']') atFormulaStart = false;
            else if (c == L'+' || c == L'=') atFormulaStart = true;
            i++;
        }
    }

    inline void parseLatexSpans(const std::wstring& s, bool bold, bool italic, int script,
                                std::vector<InlineSpan>& out, bool uprightMode) {
        size_t i = 0;
        const size_t n = s.size();
        bool pendingSpace = false;

        auto flushPendingSpace = [&](wchar_t nextCh) {
            if (!pendingSpace) return;
            pendingSpace = false;
            if (script != 0 || out.empty() || outEndsWithSpace(out)) return;
            if (!outEndsWithWordLike(out)) return;
            if (iswalnum(nextCh) || (nextCh >= 0x0370 && nextCh <= 0x03FF)) {
                pushSpanMerged(out, L" ", bold, false, false, false, false, 0);
            }
        };

        while (i < n) {
            wchar_t c = s[i];
            if (c == L' ' || c == L'\t' || c == L'\r' || c == L'\n') {
                while (i < n && (s[i] == L' ' || s[i] == L'\t' || s[i] == L'\r' || s[i] == L'\n')) i++;
                pendingSpace = true;
                continue;
            }
            if (c == L'&') {
                i++;
                if (script == 0 && !out.empty() && !outEndsWithSpace(out)) {
                    pushSpanMerged(out, L"  ", bold, false, false, false, false, 0);
                }
                pendingSpace = false;
                continue;
            }
            if (c == L'{') {
                std::wstring grp = readLatexGroup(s, i);
                if (pendingSpace) {
                    size_t fIdx = 0;
                    while (fIdx < grp.size() && grp[fIdx] == L' ') fIdx++;
                    if (fIdx < grp.size()) flushPendingSpace(grp[fIdx]);
                    else pendingSpace = false;
                }
                parseLatexSpans(grp, bold, italic, script, out, uprightMode);
                continue;
            }
            if (c == L'}') { i++; continue; }

            if (c == L'_') {
                pendingSpace = false;
                i++;
                std::wstring arg = readLatexGroup(s, i);
                parseLatexSpans(arg, bold, false, -1, out, uprightMode);
                continue;
            }
            if (c == L'^') {
                pendingSpace = false;
                i++;
                std::wstring arg = readLatexGroup(s, i);
                parseLatexSpans(arg, bold, false, 1, out, uprightMode);
                continue;
            }
            if (c == L'\'') {
                pendingSpace = false;
                pushSpanMerged(out, L"\u2032", bold, false, false, false, false, script);
                i++;
                continue;
            }

            if (c == L'\\') {
                i++;
                if (i >= n) break;
                if (!iswalpha(s[i])) {
                    wchar_t esc = s[i++];
                    pendingSpace = false;
                    if (esc == L',' || esc == L':' || esc == L';' || esc == L' ') {
                        if (!outEndsWithSpace(out))
                            pushSpanMerged(out, L" ", bold, false, false, false, false, script);
                    } else if (esc == L'!') {
                    } else if (esc == L'\\') {
                        readLatexOptBracket(s, i);
                        pushSpanMerged(out, L"  ", bold, false, false, false, false, script);
                    } else if (esc == L'|') {
                        pushSpanMerged(out, L"\u2016", bold, false, false, false, false, script);
                    } else {
                        pushSpanMerged(out, std::wstring(1, esc), bold, false, false, false, false, script);
                    }
                    continue;
                }
                size_t cmdStart = i;
                while (i < n && iswalpha(s[i])) i++;
                std::wstring cmd = s.substr(cmdStart, i - cmdStart);
                if (i < n && s[i] == L'*') {
                    if (cmd == L"tag" || cmd == L"operatorname" || cmd == L"hspace" || cmd == L"vspace") i++;
                }

                if (isLatexSizeOrLayoutCmd(cmd)) {
                    while (i < n && s[i] == L' ') i++;
                    if ((cmd == L"left" || cmd == L"right" || cmd == L"middle") && i < n && s[i] == L'.') i++;
                    pendingSpace = false;
                } else if (cmd == L"label" || cmd == L"phantom" || cmd == L"hphantom" || cmd == L"vphantom" ||
                           cmd == L"hspace" || cmd == L"vspace" || cmd == L"color" || cmd == L"mspace") {
                    readLatexGroup(s, i);
                    pendingSpace = false;
                } else if (cmd == L"tag") {
                    std::wstring grp = readLatexGroup(s, i);
                    if (!grp.empty()) {
                        pushSpanMerged(out, L"  (" + grp + L")", bold, false, false, false, false, 0);
                    }
                    pendingSpace = false;
                } else if (cmd == L"textcolor") {
                    readLatexGroup(s, i);
                    std::wstring grp = readLatexGroup(s, i);
                    parseLatexSpans(grp, bold, italic, script, out, uprightMode);
                    pendingSpace = false;
                } else if (cmd == L"text" || cmd == L"textrm" || cmd == L"textnormal" || cmd == L"textsf" || cmd == L"mbox" || cmd == L"hbox") {
                    std::wstring grp = readLatexGroup(s, i);
                    if (pendingSpace && !outEndsWithSpace(out) && !grp.empty() && grp.front() != L' ') {
                        pushSpanMerged(out, L" ", bold, false, false, false, false, script);
                    }
                    pendingSpace = false;
                    if (grp.find(L'\\') == std::wstring::npos && grp.find(L'$') == std::wstring::npos) {
                        pushSpanMerged(out, grp, bold, false, false, false, false, script);
                    } else {
                        size_t k = 0;
                        while (k < grp.size()) {
                            if (grp[k] == L'$') {
                                size_t endD = grp.find(L'$', k + 1);
                                if (endD != std::wstring::npos && endD > k + 1) {
                                    parseLatexSpans(grp.substr(k + 1, endD - k - 1), bold, false, script, out, false);
                                    k = endD + 1;
                                    continue;
                                }
                            }
                            if (grp[k] == L'\\' && k + 1 < grp.size()) {
                                size_t cs = k + 1;
                                size_t ce2 = cs;
                                while (ce2 < grp.size() && iswalpha(grp[ce2])) ce2++;
                                std::wstring subCmd = grp.substr(cs, ce2 - cs);
                                const auto& tbl = latexSymbolTable();
                                auto it = tbl.find(subCmd);
                                if (it != tbl.end()) {
                                    pushSpanMerged(out, it->second, bold, false, false, false, false, script);
                                    k = ce2;
                                    continue;
                                }
                                if (ce2 == cs) {
                                    pushSpanMerged(out, std::wstring(1, grp[cs]), bold, false, false, false, false, script);
                                    k = cs + 1;
                                    continue;
                                }
                            }
                            pushSpanMerged(out, std::wstring(1, grp[k++]), bold, false, false, false, false, script);
                        }
                    }
                } else if (cmd == L"mathrm" || cmd == L"operatorname" || cmd == L"mathsf" || cmd == L"rm") {
                    std::wstring grp = readLatexGroup(s, i);
                    flushPendingSpace(L'a');
                    parseLatexSpans(grp, bold, false, script, out, true);
                } else if (cmd == L"textbf" || cmd == L"mathbf" || cmd == L"boldsymbol" || cmd == L"bm" || cmd == L"bf") {
                    std::wstring grp = readLatexGroup(s, i);
                    flushPendingSpace(L'a');
                    parseLatexSpans(grp, true, false, script, out, true);
                } else if (cmd == L"textit" || cmd == L"mathit") {
                    std::wstring grp = readLatexGroup(s, i);
                    flushPendingSpace(L'a');
                    parseLatexSpans(grp, bold, true, script, out, false);
                } else if (cmd == L"texttt" || cmd == L"mathtt") {
                    std::wstring grp = readLatexGroup(s, i);
                    flushPendingSpace(L'a');
                    pushSpanMerged(out, grp, bold, false, true, false, false, script);
                } else if (cmd == L"mathbb") {
                    std::wstring grp = readLatexGroup(s, i);
                    flushPendingSpace(L'a');
                    std::wstring mapped;
                    for (wchar_t ch : grp) mapped += mapBlackboardChar(ch);
                    pushSpanMerged(out, mapped, bold, false, false, false, false, script);
                } else if (cmd == L"mathcal" || cmd == L"mathscr" || cmd == L"mathfrak") {
                    std::wstring grp = readLatexGroup(s, i);
                    flushPendingSpace(L'a');
                    pushSpanMerged(out, grp, bold, true, false, false, false, script);
                } else if (cmd == L"ce") {
                    std::wstring grp = readLatexGroup(s, i);
                    pendingSpace = false;
                    parseLatexChemistry(grp, bold, script, out);
                } else if (cmd == L"SI" || cmd == L"qty") {
                    std::wstring val = readLatexGroup(s, i);
                    std::wstring unit = readLatexGroup(s, i);
                    flushPendingSpace(L'0');
                    parseLatexSpans(val, bold, false, script, out, true);
                    pushSpanMerged(out, L" ", bold, false, false, false, false, script);
                    parseSiUnit(unit, bold, script, out);
                } else if (cmd == L"si" || cmd == L"unit") {
                    std::wstring unit = readLatexGroup(s, i);
                    flushPendingSpace(L'a');
                    parseSiUnit(unit, bold, script, out);
                } else if (cmd == L"num") {
                    std::wstring num = readLatexGroup(s, i);
                    flushPendingSpace(L'0');
                    size_t ePos = num.find_first_of(L"eE");
                    if (ePos != std::wstring::npos && ePos > 0 && ePos + 1 < num.size()) {
                        pushSpanMerged(out, num.substr(0, ePos) + L" \u00D7 10", bold, false, false, false, false, script);
                        std::wstring expStr = num.substr(ePos + 1);
                        for (auto& ch : expStr) if (ch == L'-') ch = L'\u2212';
                        pushSpanMerged(out, expStr, bold, false, false, false, false, 1);
                    } else {
                        pushSpanMerged(out, num, bold, false, false, false, false, script);
                    }
                } else if (cmd == L"frac" || cmd == L"dfrac" || cmd == L"tfrac" || cmd == L"cfrac") {
                    std::wstring num = readLatexGroup(s, i);
                    std::wstring den = readLatexGroup(s, i);
                    pendingSpace = false;
                    bool wrapN = !isSimpleToken(num);
                    bool wrapD = !isSimpleToken(den);
                    if (wrapN) pushSpanMerged(out, L"(", bold, false, false, false, false, script);
                    parseLatexSpans(num, bold, italic, script, out, uprightMode);
                    if (wrapN) pushSpanMerged(out, L")", bold, false, false, false, false, script);
                    pushSpanMerged(out, (script != 0) ? L"/" : L" / ", bold, false, false, false, false, script);
                    if (wrapD) pushSpanMerged(out, L"(", bold, false, false, false, false, script);
                    parseLatexSpans(den, bold, italic, script, out, uprightMode);
                    if (wrapD) pushSpanMerged(out, L")", bold, false, false, false, false, script);
                } else if (cmd == L"binom" || cmd == L"dbinom" || cmd == L"tbinom") {
                    std::wstring top = readLatexGroup(s, i);
                    std::wstring bot = readLatexGroup(s, i);
                    flushPendingSpace(L'C');
                    pushSpanMerged(out, L"C(", bold, false, false, false, false, script);
                    parseLatexSpans(top, bold, italic, script, out, uprightMode);
                    pushSpanMerged(out, L", ", bold, false, false, false, false, script);
                    parseLatexSpans(bot, bold, italic, script, out, uprightMode);
                    pushSpanMerged(out, L")", bold, false, false, false, false, script);
                } else if (cmd == L"sqrt") {
                    pendingSpace = false;
                    std::wstring rootIdx = readLatexOptBracket(s, i);
                    if (!rootIdx.empty()) {
                        parseLatexSpans(rootIdx, bold, false, 1, out, true);
                    }
                    std::wstring arg = readLatexGroup(s, i);
                    pushSpanMerged(out, L"\u221A", bold, false, false, false, false, script);
                    bool wrap = !isSimpleToken(arg);
                    if (wrap) pushSpanMerged(out, L"(", bold, false, false, false, false, script);
                    parseLatexSpans(arg, bold, italic, script, out, uprightMode);
                    if (wrap) pushSpanMerged(out, L")", bold, false, false, false, false, script);
                } else if (cmd == L"vec" || cmd == L"overrightarrow" || cmd == L"overleftarrow" ||
                           cmd == L"hat" || cmd == L"widehat" || cmd == L"bar" || cmd == L"overline" ||
                           cmd == L"tilde" || cmd == L"widetilde" || cmd == L"dot" || cmd == L"ddot" || cmd == L"dddot") {
                    flushPendingSpace(L'a');
                    std::wstring arg = readLatexGroup(s, i);
                    parseLatexSpans(arg, bold, italic, script, out, uprightMode);
                    wchar_t comb = (cmd == L"vec" || cmd == L"overrightarrow") ? 0x20D7 :
                                   (cmd == L"overleftarrow") ? 0x20D6 :
                                   (cmd == L"hat" || cmd == L"widehat") ? 0x0302 :
                                   (cmd == L"tilde" || cmd == L"widetilde") ? 0x0303 :
                                   (cmd == L"dot") ? 0x0307 :
                                   (cmd == L"ddot") ? 0x0308 :
                                   (cmd == L"dddot") ? 0x20DB : 0x0304;
                    pushSpanMerged(out, std::wstring(1, comb), bold, false, false, false, false, script);
                } else if (cmd == L"underline") {
                    std::wstring arg = readLatexGroup(s, i);
                    parseLatexSpans(arg, bold, italic, script, out, uprightMode);
                    pendingSpace = false;
                } else if (cmd == L"cancel" || cmd == L"bcancel" || cmd == L"xcancel") {
                    std::wstring arg = readLatexGroup(s, i);
                    std::vector<InlineSpan> tmp;
                    parseLatexSpans(arg, bold, italic, script, tmp, uprightMode);
                    for (auto& sp : tmp) {
                        pushSpanMerged(out, sp.text, sp.bold, sp.italic, sp.code, true, sp.link, sp.script, sp.url);
                    }
                    pendingSpace = false;
                } else if (cmd == L"boxed") {
                    std::wstring arg = readLatexGroup(s, i);
                    pendingSpace = false;
                    pushSpanMerged(out, L"[ ", bold, false, false, false, false, script);
                    parseLatexSpans(arg, true, italic, script, out, uprightMode);
                    pushSpanMerged(out, L" ]", bold, false, false, false, false, script);
                } else if (cmd == L"underbrace" || cmd == L"overbrace") {
                    std::wstring arg = readLatexGroup(s, i);
                    parseLatexSpans(arg, bold, italic, script, out, uprightMode);
                    while (i < n && s[i] == L' ') i++;
                    if (i < n && (s[i] == L'_' || s[i] == L'^')) {
                        i++;
                        std::wstring lbl = readLatexGroup(s, i);
                        if (!lbl.empty()) {
                            pushSpanMerged(out, L" (", bold, false, false, false, false, script);
                            parseLatexSpans(lbl, bold, false, script, out, true);
                            pushSpanMerged(out, L")", bold, false, false, false, false, script);
                        }
                    }
                    pendingSpace = false;
                } else if (cmd == L"overset" || cmd == L"stackrel" || cmd == L"underset") {
                    std::wstring ann = readLatexGroup(s, i);
                    std::wstring base = readLatexGroup(s, i);
                    pendingSpace = false;
                    parseLatexSpans(base, bold, italic, script, out, uprightMode);
                    if (!ann.empty()) {
                        int annSc = (cmd == L"underset") ? -1 : 1;
                        pushSpanMerged(out, L"(", bold, false, false, false, false, annSc);
                        parseLatexSpans(ann, bold, false, annSc, out, true);
                        pushSpanMerged(out, L")", bold, false, false, false, false, annSc);
                    }
                } else if (cmd == L"xrightarrow" || cmd == L"xleftarrow" || cmd == L"xrightleftharpoons" || cmd == L"xlongequal") {
                    std::wstring below = readLatexOptBracket(s, i);
                    std::wstring above = readLatexGroup(s, i);
                    pendingSpace = false;
                    std::wstring sym = (cmd == L"xleftarrow") ? L"\u2190" :
                                       (cmd == L"xrightleftharpoons") ? L"\u21CC" :
                                       (cmd == L"xlongequal") ? L"=" : L"\u2192";
                    pushSpanMerged(out, L" " + sym, bold, false, false, false, false, script);
                    if (!above.empty() || !below.empty()) {
                        pushSpanMerged(out, L"(", bold, false, false, false, false, 1);
                        if (!above.empty()) parseLatexSpans(above, bold, false, 1, out, true);
                        if (!below.empty()) {
                            if (!above.empty()) pushSpanMerged(out, L"/", bold, false, false, false, false, 1);
                            parseLatexSpans(below, bold, false, 1, out, true);
                        }
                        pushSpanMerged(out, L")", bold, false, false, false, false, 1);
                    }
                    pushSpanMerged(out, L" ", bold, false, false, false, false, script);
                } else if (cmd == L"quad") {
                    pendingSpace = false;
                    pushSpanMerged(out, L"  ", bold, false, false, false, false, script);
                } else if (cmd == L"qquad") {
                    pendingSpace = false;
                    pushSpanMerged(out, L"    ", bold, false, false, false, false, script);
                } else if (cmd == L"begin" || cmd == L"end") {
                    std::wstring env = readLatexGroup(s, i);
                    if (cmd == L"begin" && env == L"array") readLatexGroup(s, i);
                    pendingSpace = false;
                } else if (isLatexMathFunction(cmd)) {
                    if (script == 0 && outEndsWithWordLike(out) && !outEndsWithSpace(out)) {
                        pushSpanMerged(out, L" ", bold, false, false, false, false, 0);
                    }
                    pendingSpace = false;
                    std::wstring dispFn = (cmd == L"bmod" || cmd == L"pmod") ? L"mod" : cmd;
                    pushSpanMerged(out, dispFn, bold, false, false, false, false, script);
                    size_t pk = i;
                    while (pk < n && (s[pk] == L' ' || s[pk] == L'\t')) pk++;
                    if (script == 0 && pk < n) {
                        wchar_t nc = s[pk];
                        bool noTrailSp = (nc == L'(' || nc == L'[' || nc == L')' || nc == L']' ||
                                          nc == L'_' || nc == L'^' || nc == L',' || nc == L'.' ||
                                          nc == L';' || nc == L':' || nc == L'+' || nc == L'-' ||
                                          nc == L'=' || nc == L'<' || nc == L'>' || nc == L'&' ||
                                          nc == L'}' || nc == L'\'');
                        if (!noTrailSp) {
                            pushSpanMerged(out, L" ", bold, false, false, false, false, 0);
                        }
                    }
                } else {
                    const auto& tbl = latexSymbolTable();
                    auto it = tbl.find(cmd);
                    if (it != tbl.end()) {
                        bool isOp = isLatexSpacingOperator(cmd);
                        if (!isOp) flushPendingSpace(L'a');
                        else pendingSpace = false;
                        std::wstring sym = (isOp && script == 0) ? (L" " + it->second + L" ") : it->second;
                        if (isOp && script == 0 && outEndsWithSpace(out) && !sym.empty() && sym.front() == L' ') {
                            sym.erase(0, 1);
                        }
                        pushSpanMerged(out, sym, bold, false, false, false, false, script);
                        if (script == 0 && (cmd == L"int" || cmd == L"iint" || cmd == L"iiint" || cmd == L"oint" ||
                                            cmd == L"sum" || cmd == L"prod")) {
                            size_t pk = i;
                            while (pk < n && (s[pk] == L' ' || s[pk] == L'\t')) pk++;
                            if (pk < n && s[pk] != L'_' && s[pk] != L'^') {
                                pushSpanMerged(out, L" ", bold, false, false, false, false, 0);
                            }
                        }
                    } else {
                        flushPendingSpace(L'a');
                        pushSpanMerged(out, cmd, bold, false, false, false, false, script);
                    }
                }
                continue;
            }

            if (script != 0 && c == L'-') {
                pendingSpace = false;
                pushSpanMerged(out, L"\u2212", bold, false, false, false, false, script);
                i++;
                continue;
            }

            if (script == 0 && (c == L'=' || c == L'+' || c == L'-' || c == L'<' || c == L'>')) {
                pendingSpace = false;
                wchar_t prevNonSp = 0;
                for (auto it = out.rbegin(); it != out.rend() && prevNonSp == 0; ++it) {
                    if (it->script != 0) { prevNonSp = L'x'; break; } // Preceded by sub/superscript operand -> binary operator
                    for (auto cit = it->text.rbegin(); cit != it->text.rend(); ++cit) {
                        if (*cit != L' ') { prevNonSp = *cit; break; }
                    }
                }
                bool unarySign = (c == L'-' || c == L'+') && (prevNonSp == 0 ||
                    prevNonSp == L'(' || prevNonSp == L'[' || prevNonSp == L'{' ||
                    prevNonSp == L'=' || prevNonSp == L',' || prevNonSp == L'<' || prevNonSp == L'>' ||
                    prevNonSp == L'\u2264' || prevNonSp == L'\u2265' || prevNonSp == L'\u2248' ||
                    prevNonSp == L'\u2192' || prevNonSp == L'\u21D2' || prevNonSp == L'\u21CC' ||
                    prevNonSp == L'+' || prevNonSp == L'\u2212' || prevNonSp == L'\u00D7');
                if (unarySign) {
                    pushSpanMerged(out, (c == L'-') ? L"\u2212" : L"+", bold, false, false, false, false, script);
                } else {
                    std::wstring op = (c == L'-') ? L" \u2212 " : (std::wstring(L" ") + c + L" ");
                    if (outEndsWithSpace(out) && !op.empty() && op.front() == L' ') op.erase(0, 1);
                    pushSpanMerged(out, op, bold, false, false, false, false, script);
                }
                i++;
                continue;
            }

            if (c == L',') {
                pendingSpace = false;
                pushSpanMerged(out, (script == 0) ? L", " : L",", bold, false, false, false, false, script);
                i++;
                continue;
            }

            flushPendingSpace(c);
            bool isVar = ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z'));
            bool useItal = uprightMode ? false : ((isVar && script == 0) ? true : italic);
            pushSpanMerged(out, std::wstring(1, c), bold, useItal, false, false, false, script);
            i++;
        }
    }

    inline bool looksLikeInlineMath(const std::wstring& content) {
        if (content.empty()) return false;
        if (content.front() == L' ' || content.back() == L' ') return false;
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

    inline std::wstring decodeBasicHtmlEntities(const std::wstring& s) {
        if (s.find(L'&') == std::wstring::npos) return s;
        std::wstring out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ) {
            if (s[i] == L'&') {
                if (s.compare(i, 6, L"&nbsp;") == 0)  { out.push_back(L' '); i += 6; continue; }
                if (s.compare(i, 4, L"&lt;") == 0)    { out.push_back(L'<'); i += 4; continue; }
                if (s.compare(i, 4, L"&gt;") == 0)    { out.push_back(L'>'); i += 4; continue; }
                if (s.compare(i, 5, L"&amp;") == 0)   { out.push_back(L'&'); i += 5; continue; }
                if (s.compare(i, 7, L"&times;") == 0) { out.push_back(L'\u00D7'); i += 7; continue; }
                if (s.compare(i, 7, L"&minus;") == 0) { out.push_back(L'\u2212'); i += 7; continue; }
                if (s.compare(i, 6, L"&rarr;") == 0)  { out.push_back(L'\u2192'); i += 6; continue; }
                if (s.compare(i, 6, L"&larr;") == 0)  { out.push_back(L'\u2190'); i += 6; continue; }
                if (s.compare(i, 6, L"&harr;") == 0)  { out.push_back(L'\u2194'); i += 6; continue; }
            }
            out.push_back(s[i++]);
        }
        return out;
    }


    inline bool isBareLatexArgCmd(const std::wstring& cmd) {
        static const std::unordered_map<std::wstring, int> m = {
            {L"text",1},{L"textrm",1},{L"mathrm",1},{L"textbf",1},{L"mathbf",1},
            {L"textit",1},{L"mathit",1},{L"texttt",1},{L"mathbb",1},{L"mathcal",1},
            {L"ce",1},{L"SI",2},{L"qty",2},{L"si",1},{L"unit",1},{L"num",1},
            {L"frac",2},{L"dfrac",2},{L"tfrac",2},{L"cfrac",2},{L"binom",2},{L"dbinom",2},{L"tbinom",2},
            {L"sqrt",1},{L"vec",1},{L"hat",1},{L"bar",1},{L"overline",1},{L"tilde",1},
            {L"dot",1},{L"ddot",1},{L"boxed",1},{L"cancel",1},{L"underline",1},
            {L"overset",2},{L"underset",2},{L"stackrel",2},
            {L"xrightarrow",1},{L"xleftarrow",1},{L"xrightleftharpoons",1}
        };
        return m.find(cmd) != m.end();
    }

    inline int bareLatexArgCount(const std::wstring& cmd) {
        if (cmd == L"frac" || cmd == L"dfrac" || cmd == L"tfrac" || cmd == L"cfrac" ||
            cmd == L"binom" || cmd == L"dbinom" || cmd == L"tbinom" ||
            cmd == L"SI" || cmd == L"qty" ||
            cmd == L"overset" || cmd == L"underset" || cmd == L"stackrel") return 2;
        return 1;
    }

    inline bool isWindowsPathBackslash(const std::wstring& s, size_t bsPos, size_t cmdEnd) {
        // Reject C:\... or ...\foo\bar paths
        if (bsPos >= 1 && s[bsPos - 1] == L':') return true;
        if (cmdEnd < s.size() && s[cmdEnd] == L'\\') return true;
        if (bsPos >= 2 && s[bsPos - 1] == L'\\') return true;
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

            if (s[i] == L'\\' && i + 1 < n && s[i + 1] == L'[') {
                size_t end = s.find(L"\\]", i + 2);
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

            if (s[i] == L'\\' && i + 1 < n) {
                wchar_t nxt = s[i + 1];
                if (nxt == L'*' || nxt == L'_' || nxt == L'`' || nxt == L'$' || nxt == L'\\' ||
                    nxt == L'[' || nxt == L']' || nxt == L'~' || nxt == L'#' || nxt == L'|') {
                    pushSpanMerged(out, std::wstring(1, nxt), bold, italic, false, strike, false, script);
                    i += 2;
                    continue;
                }
                // Bare (undelimited) LaTeX commands outside $...$ (e.g., \text{rxn}, \frac{a}{b}, \ce{H2O}, \Delta)
                if (iswalpha(nxt)) {
                    size_t cmdStart = i + 1;
                    size_t cmdEnd = cmdStart;
                    while (cmdEnd < n && iswalpha(s[cmdEnd])) cmdEnd++;
                    std::wstring cmd = s.substr(cmdStart, cmdEnd - cmdStart);

                    if (!isWindowsPathBackslash(s, i, cmdEnd)) {
                        if (isBareLatexArgCmd(cmd)) {
                            size_t pk = cmdEnd;
                            while (pk < n && s[pk] == L' ') pk++;
                            // Require '{' or '[' immediately after arg-taking command (prevents false hits on file paths)
                            if (pk < n && (s[pk] == L'{' || s[pk] == L'[')) {
                                size_t endPos = pk;
                                if (s[endPos] == L'[') readLatexOptBracket(s, endPos);
                                int needArgs = bareLatexArgCount(cmd);
                                bool okArgs = true;
                                for (int a = 0; a < needArgs; ++a) {
                                    while (endPos < n && s[endPos] == L' ') endPos++;
                                    if (endPos < n && s[endPos] == L'{') {
                                        readLatexGroup(s, endPos);
                                    } else {
                                        okArgs = false;
                                        break;
                                    }
                                }
                                if (okArgs) {
                                    parseLatexSpans(s.substr(i, endPos - i), bold, italic, script, out, true);
                                    i = endPos;
                                    continue;
                                }
                            }
                        } else if (isLatexSizeOrLayoutCmd(cmd)) {
                            // Strip leaked bare \bigl, \bigr, \Bigl, \Bigr, \left, \right
                            size_t after = cmdEnd;
                            if ((cmd == L"left" || cmd == L"right") && after < n && s[after] == L'.') after++;
                            i = after;
                            continue;
                        } else {
                            const auto& tbl = latexSymbolTable();
                            auto it = tbl.find(cmd);
                            if (it != tbl.end()) {
                                bool safeAfter = (cmdEnd >= n || (!iswalnum(s[cmdEnd]) && s[cmdEnd] != L'\\' && s[cmdEnd] != L'/'));
                                bool safeBefore = (i == 0 || (s[i - 1] != L':' && s[i - 1] != L'/'));
                                if (safeAfter && safeBefore) {
                                    pushSpanMerged(out, it->second, bold, false, false, strike, false, script);
                                    i = cmdEnd;
                                    continue;
                                }
                            }
                        }
                    }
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

            // Bare braced subscript/superscript outside $...$ (e.g. ΔH_{\text{rxn}}, ΣH_{\text{products}}, Fe^{2+}, 10^{-5})
            if ((s[i] == L'_' || s[i] == L'^') && i > 0 && !iswspace(s[i - 1]) &&
                i + 1 < n && s[i + 1] == L'{') {
                int sc = (s[i] == L'^') ? 1 : -1;
                size_t gPos = i + 1;
                std::wstring grp = readLatexGroup(s, gPos);
                if (!grp.empty()) {
                    parseLatexSpans(grp, bold, false, sc, out, false);
                    i = gPos;
                    continue;
                }
            }

            // Bare simple exponent outside $...$ (e.g. m/s^2, 10^-5, x^2, Fe^2+, Cl^-)
            if (s[i] == L'^' && i > 0 && !iswspace(s[i - 1]) && i + 1 < n && !iswspace(s[i + 1])) {
                size_t k = i + 1;
                std::wstring tok;
                if (s[k] == L'-' || s[k] == L'+') {
                    tok.push_back(s[k] == L'-' ? L'\u2212' : L'+');
                    k++;
                }
                while (k < n && iswdigit(s[k])) tok.push_back(s[k++]);
                if (!tok.empty() && k < n && (s[k] == L'+' || s[k] == L'-')) {
                    tok.push_back(s[k] == L'-' ? L'\u2212' : L'+');
                    k++;
                }
                if (!tok.empty()) {
                    pushSpanMerged(out, tok, bold, false, false, strike, false, 1);
                    i = k;
                    continue;
                }
            }

            // Bare numeric subscript outside $...$ (e.g. H_2O, CO_2, v_0, x_1 — never breaks snake_case_2)
            if (s[i] == L'_' && i > 0 && iswalpha(s[i - 1]) && i + 1 < n && iswdigit(s[i + 1])) {
                size_t k = i + 1;
                while (k < n && iswdigit(s[k])) k++;
                bool looksSnake = (k < n && (s[k] == L'_' || (s[k] >= L'a' && s[k] <= L'z')));
                if (!looksSnake) {
                    pushSpanMerged(out, s.substr(i + 1, k - (i + 1)), bold, false, false, strike, false, -1);
                    i = k;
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
        std::wstring dec = decodeBasicHtmlEntities(raw);
        std::wstring s;
        s.reserve(dec.size());
        for (wchar_t c : dec) {
            if (c == L'\r') continue;
            if (c == L'\n') s.push_back(L' ');
            else s.push_back(c);
        }
        std::vector<InlineSpan> out;
        parseInlineImpl(s, false, false, false, 0, out);
        return out;
    }

    inline bool hasUnclosedInlineMath(const std::wstring& s) {
        bool inParenMath = false;
        bool inDollarMath = false;
        bool inCode = false;
        for (size_t i = 0; i < s.size(); ++i) {
            wchar_t c = s[i];
            if (c == L'`' && !inParenMath && !inDollarMath) { inCode = !inCode; continue; }
            if (inCode) continue;
            if (c == L'\\' && i + 1 < s.size()) {
                wchar_t nxt = s[i + 1];
                if (nxt == L'(' && !inDollarMath) { inParenMath = true; i++; continue; }
                if (nxt == L')' && inParenMath) { inParenMath = false; i++; continue; }
                i++;
                continue;
            }
            if (c == L'$' && !inParenMath) {
                if (i + 1 < s.size() && s[i + 1] == L'$') { i++; continue; }
                inDollarMath = !inDollarMath;
            }
        }
        return inParenMath || inDollarMath;
    }

    inline bool isLatexDisplayEnvName(const std::wstring& env) {
        static const std::unordered_map<std::wstring, int> envs = {
            {L"align",1},{L"align*",1},{L"aligned",1},{L"equation",1},{L"equation*",1},
            {L"gather",1},{L"gather*",1},{L"gathered",1},{L"multline",1},{L"multline*",1},
            {L"eqnarray",1},{L"eqnarray*",1},{L"cases",1},{L"dcases",1},
            {L"pmatrix",1},{L"bmatrix",1},{L"vmatrix",1},{L"Vmatrix",1},{L"Bmatrix",1},
            {L"matrix",1},{L"smallmatrix",1},{L"array",1},{L"split",1}
        };
        return envs.find(env) != envs.end();
    }

    inline int delimKindForEnv(const std::wstring& env) {
        if (env == L"cases" || env == L"dcases") return 1;
        if (env == L"pmatrix") return 2;
        if (env == L"bmatrix") return 3;
        if (env == L"vmatrix") return 4;
        if (env == L"Vmatrix") return 5;
        if (env == L"Bmatrix") return 6;
        return 0;
    }

    inline std::vector<std::wstring> normalizeMarkdownLines(const std::wstring& text) {
        std::vector<std::wstring> raw;
        {
            std::wstring cleaned;
            cleaned.reserve(text.size());
            for (size_t i = 0; i < text.size(); ) {
                if (text[i] == L'\r') { i++; continue; }
                if (text[i] == L'<') {
                    if (text.compare(i, 4, L"<br>") == 0) { cleaned.push_back(L'\n'); i += 4; continue; }
                    if (text.compare(i, 5, L"<br/>") == 0) { cleaned.push_back(L'\n'); i += 5; continue; }
                    if (text.compare(i, 6, L"<br />") == 0) { cleaned.push_back(L'\n'); i += 6; continue; }
                }
                cleaned.push_back(text[i++]);
            }
            size_t p = 0;
            while (p <= cleaned.size()) {
                size_t nl = cleaned.find(L'\n', p);
                if (nl == std::wstring::npos) { raw.push_back(cleaned.substr(p)); break; }
                raw.push_back(cleaned.substr(p, nl - p));
                p = nl + 1;
            }
        }

        std::vector<std::wstring> out;
        bool inCodeFence = false;
        std::wstring fenceTok;
        bool inDispMath = false;
        std::wstring dispClose;

        for (const auto& line : raw) {
            std::wstring tr = AppConfig::trim(line);
            if (!inDispMath && (tr.rfind(L"```", 0) == 0 || tr.rfind(L"~~~", 0) == 0)) {
                std::wstring tok = (tr[0] == L'~') ? L"~~~" : L"```";
                if (!inCodeFence) { inCodeFence = true; fenceTok = tok; }
                else if (tok == fenceTok) { inCodeFence = false; fenceTok.clear(); }
                out.push_back(line);
                continue;
            }
            if (inCodeFence) {
                out.push_back(line);
                continue;
            }
            if (inDispMath) {
                size_t cPos = line.find(dispClose);
                if (cPos != std::wstring::npos) {
                    out.push_back(line.substr(0, cPos + dispClose.size()));
                    std::wstring after = AppConfig::trim(line.substr(cPos + dispClose.size()));
                    inDispMath = false;
                    dispClose.clear();
                    if (!after.empty()) out.push_back(after);
                } else {
                    out.push_back(line);
                }
                continue;
            }

            if (!tr.empty() && tr.find(L'|') != std::wstring::npos &&
                (tr.front() == L'|' || tr.find(L" | ") != std::wstring::npos)) {
                out.push_back(line);
                continue;
            }

            size_t pos = 0;
            bool splitAny = false;
            std::wstring rem = line;
            while (pos < rem.size()) {
                size_t pB = rem.find(L"\\[", pos);
                size_t pD = rem.find(L"$$", pos);
                size_t hit = std::min(pB, pD);
                if (hit == std::wstring::npos) break;

                size_t ticksBefore = 0;
                for (size_t k = 0; k < hit; ++k) if (rem[k] == L'`') ticksBefore++;
                if ((ticksBefore % 2) == 1) { pos = hit + 2; continue; }

                std::wstring closeT = (hit == pB) ? L"\\]" : L"$$";
                std::wstring before = AppConfig::trim(rem.substr(0, hit));
                if (!before.empty()) {
                    out.push_back(before);
                    splitAny = true;
                }
                size_t endHit = rem.find(closeT, hit + 2);
                if (endHit != std::wstring::npos) {
                    out.push_back(rem.substr(hit, endHit - hit + 2));
                    rem = AppConfig::trim(rem.substr(endHit + 2));
                    pos = 0;
                    splitAny = true;
                } else {
                    out.push_back(rem.substr(hit));
                    inDispMath = true;
                    dispClose = closeT;
                    rem.clear();
                    splitAny = true;
                    break;
                }
            }
            if (!splitAny) out.push_back(line);
            else if (!rem.empty()) out.push_back(rem);
        }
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

    struct ParsedMathLine {
        std::wstring expr;
        std::wstring eq_tag;
        int delim_kind = 0;
        bool delim_first = false;
        bool delim_last = false;
    };

    inline std::vector<std::wstring> splitTopLevelMathRows(const std::wstring& body) {
        std::vector<std::wstring> rows;
        std::wstring cur;
        int envDepth = 0;
        for (size_t i = 0; i < body.size(); ) {
            if (body[i] == L'\\' && i + 1 < body.size()) {
                if (body[i + 1] == L'\\' && envDepth == 0) {
                    i += 2;
                    if (i < body.size() && body[i] == L'*') i++;
                    readLatexOptBracket(body, i);
                    std::wstring t = AppConfig::trim(cur);
                    if (!t.empty()) rows.push_back(std::move(t));
                    cur.clear();
                    continue;
                }
                if (body.compare(i, 6, L"\\begin") == 0) {
                    size_t k = i + 6;
                    std::wstring env = readLatexGroup(body, k);
                    if (env == L"cases" || env == L"dcases" || env == L"pmatrix" || env == L"bmatrix" ||
                        env == L"vmatrix" || env == L"Vmatrix" || env == L"Bmatrix" || env == L"matrix" || env == L"array") {
                        envDepth++;
                    }
                    cur.append(body, i, k - i);
                    i = k;
                    continue;
                }
                if (body.compare(i, 4, L"\\end") == 0) {
                    size_t k = i + 4;
                    std::wstring env = readLatexGroup(body, k);
                    if (envDepth > 0 && (env == L"cases" || env == L"dcases" || env == L"pmatrix" || env == L"bmatrix" ||
                        env == L"vmatrix" || env == L"Vmatrix" || env == L"Bmatrix" || env == L"matrix" || env == L"array")) {
                        envDepth--;
                    }
                    cur.append(body, i, k - i);
                    i = k;
                    continue;
                }
            }
            cur.push_back(body[i++]);
        }
        std::wstring tail = AppConfig::trim(cur);
        if (!tail.empty()) rows.push_back(std::move(tail));
        return rows;
    }

    inline std::wstring extractAndStripEqTag(std::wstring& expr) {
        std::wstring foundTag;
        size_t pos = 0;
        while ((pos = expr.find(L"\\tag", pos)) != std::wstring::npos) {
            size_t k = pos + 4;
            if (k < expr.size() && iswalpha(expr[k])) { pos = k; continue; }
            bool starred = false;
            if (k < expr.size() && expr[k] == L'*') { starred = true; k++; }
            std::wstring val = readLatexGroup(expr, k);
            if (!val.empty()) {
                foundTag = starred ? val : (L"(" + val + L")");
            }
            expr.erase(pos, k - pos);
        }
        pos = 0;
        while ((pos = expr.find(L"\\label", pos)) != std::wstring::npos) {
            size_t k = pos + 6;
            if (k < expr.size() && iswalpha(expr[k])) { pos = k; continue; }
            readLatexGroup(expr, k);
            expr.erase(pos, k - pos);
        }
        expr = AppConfig::trim(expr);
        return foundTag;
    }

    inline std::vector<ParsedMathLine> prepareDisplayMathLines(const std::vector<std::wstring>& rawMathLines) {
        std::wstring joined;
        for (size_t i = 0; i < rawMathLines.size(); ++i) {
            std::wstring t = AppConfig::trim(rawMathLines[i]);
            if (t.empty()) continue;
            if (!joined.empty()) joined += L"\n";
            joined += t;
        }
        if (joined.empty()) return {};

        std::wstring globalTag;
        int outerDelim = 0;
        auto tryUnwrapOuterEnv = [&]() -> bool {
            std::wstring tr = AppConfig::trim(joined);
            if (tr.rfind(L"\\begin", 0) != 0) return false;
            size_t k = 6;
            std::wstring env = readLatexGroup(tr, k);
            if (!isLatexDisplayEnvName(env)) return false;
            std::wstring endTok = L"\\end{" + env + L"}";
            size_t endPos = tr.rfind(endTok);
            if (endPos == std::wstring::npos) return false;
            std::wstring afterEnd = AppConfig::trim(tr.substr(endPos + endTok.size()));
            if (!afterEnd.empty()) {
                std::wstring tTag = extractAndStripEqTag(afterEnd);
                if (!tTag.empty()) globalTag = tTag;
                if (!afterEnd.empty()) return false;
            }
            if (env == L"array") readLatexGroup(tr, k);
            int dk = delimKindForEnv(env);
            if (dk != 0) outerDelim = dk;
            joined = AppConfig::trim(tr.substr(k, endPos - k));
            return true;
        };
        while (tryUnwrapOuterEnv()) {}

        std::vector<std::wstring> pieces;
        if (joined.find(L"\\\\") != std::wstring::npos) {
            pieces = splitTopLevelMathRows(joined);
        } else {
            size_t p = 0;
            std::wstring acc;
            int braceDepth = 0;
            while (p <= joined.size()) {
                size_t nl = joined.find(L'\n', p);
                std::wstring ln = AppConfig::trim((nl == std::wstring::npos) ? joined.substr(p) : joined.substr(p, nl - p));
                if (!ln.empty()) {
                    if (!acc.empty()) acc += L" ";
                    acc += ln;
                    for (size_t j = 0; j < ln.size(); ++j) {
                        if (ln[j] == L'\\' && j + 1 < ln.size()) { j++; continue; }
                        if (ln[j] == L'{') braceDepth++;
                        else if (ln[j] == L'}' && braceDepth > 0) braceDepth--;
                    }
                    if (braceDepth == 0) {
                        pieces.push_back(acc);
                        acc.clear();
                    }
                }
                if (nl == std::wstring::npos) break;
                p = nl + 1;
            }
            if (!acc.empty()) pieces.push_back(acc);
        }

        std::vector<ParsedMathLine> out;
        for (auto& pc : pieces) {
            for (auto& ch : pc) if (ch == L'\n' || ch == L'\r') ch = L' ';
            std::wstring rowTag = extractAndStripEqTag(pc);
            if (pc.empty()) {
                if (!rowTag.empty()) {
                    if (!out.empty() && out.back().eq_tag.empty()) out.back().eq_tag = rowTag;
                    else globalTag = rowTag;
                }
                continue;
            }
            std::wstring cleaned;
            cleaned.reserve(pc.size());
            for (size_t j = 0; j < pc.size(); ++j) {
                if (pc[j] == L'&' && (j == 0 || pc[j - 1] != L'\\')) {
                    if (outerDelim != 0) cleaned += L" \\quad ";
                    else cleaned.push_back(L' ');
                } else {
                    cleaned.push_back(pc[j]);
                }
            }
            cleaned = AppConfig::trim(cleaned);
            if (cleaned.empty()) continue;

            ParsedMathLine pml;
            pml.expr = std::move(cleaned);
            pml.eq_tag = std::move(rowTag);
            pml.delim_kind = outerDelim;
            out.push_back(std::move(pml));
        }

        if (!out.empty()) {
            if (!globalTag.empty()) {
                if (out.back().eq_tag.empty()) out.back().eq_tag = globalTag;
            }
            if (outerDelim != 0) {
                out.front().delim_first = true;
                out.back().delim_last = true;
            }
        }
        return out;
    }

    inline bool isBigMathOpCmd(const std::wstring& cmd, std::wstring& outSym) {
        if (cmd == L"int")    { outSym = L"\u222B"; return true; }
        if (cmd == L"iint")   { outSym = L"\u222C"; return true; }
        if (cmd == L"iiint")  { outSym = L"\u222D"; return true; }
        if (cmd == L"oint")   { outSym = L"\u222E"; return true; }
        if (cmd == L"sum")    { outSym = L"\u2211"; return true; }
        if (cmd == L"prod")   { outSym = L"\u220F"; return true; }
        if (cmd == L"coprod") { outSym = L"\u2210"; return true; }
        if (cmd == L"bigcup") { outSym = L"\u22C3"; return true; }
        if (cmd == L"bigcap") { outSym = L"\u22C2"; return true; }
        return false;
    }

    inline std::vector<MathRow> buildDisplayMathRows(
        HDC hdc, const GdiFontSet& fonts,
        const ParsedMathLine& pml, float maxMathW) {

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

        std::vector<MathElem> allElems;
        std::vector<std::wstring> elemPlains;

        auto pushRunSpans = [&](const std::vector<InlineSpan>& spans) {
            if (spans.empty()) return;
            std::vector<InlineSpan> cur;
            bool nextBreak = false;
            auto flushCur = [&]() {
                if (cur.empty()) return;
                MathElem el;
                el.kind = MathElemKind::Run;
                el.break_before = nextBreak;
                el.w = layoutSpansLinear(cur, el.segs);
                allElems.push_back(std::move(el));
                elemPlains.push_back(spansToPlain(cur));
                cur.clear();
                nextBreak = false;
            };
            for (const auto& sp : spans) {
                if (sp.script == 0 && !sp.code && sp.text.size() <= 5 &&
                    (sp.text.find(L'=') != std::wstring::npos || sp.text.find(L'+') != std::wstring::npos ||
                     sp.text.find(L'\u2212') != std::wstring::npos || sp.text.find(L'\u2192') != std::wstring::npos ||
                     sp.text.find(L'\u21D2') != std::wstring::npos || sp.text.find(L'\u21CC') != std::wstring::npos ||
                     sp.text.find(L'\u21D4') != std::wstring::npos)) {
                    flushCur();
                    nextBreak = true;
                    cur.push_back(sp);
                } else {
                    cur.push_back(sp);
                }
            }
            flushCur();
        };

        const std::wstring& line = pml.expr;
        const size_t n = line.size();
        size_t pos = 0;
        size_t chunkStart = 0;

        auto flushPlainChunk = [&](size_t endPos) {
            if (endPos <= chunkStart) return;
            std::wstring chunk = line.substr(chunkStart, endPos - chunkStart);
            if (AppConfig::trim(chunk).empty()) return;
            std::vector<InlineSpan> sp;
            parseLatexSpans(chunk, false, false, 0, sp);
            pushRunSpans(sp);
        };

        auto readOptSubSup = [&](std::wstring& outSub, std::wstring& outSup) {
            for (int pass = 0; pass < 2; ++pass) {
                size_t k = pos;
                while (k < n && (line[k] == L' ' || line[k] == L'\t')) k++;
                if (k < n && line[k] == L'\\' &&
                    (line.compare(k, 7, L"\\limits") == 0 || line.compare(k, 9, L"\\nolimits") == 0)) {
                    k += (line[k + 1] == L'l') ? 7 : 9;
                    pos = k;
                    while (k < n && (line[k] == L' ' || line[k] == L'\t')) k++;
                }
                if (k < n && line[k] == L'_' && outSub.empty()) {
                    pos = k + 1;
                    outSub = readLatexGroup(line, pos);
                } else if (k < n && line[k] == L'^' && outSup.empty()) {
                    pos = k + 1;
                    outSup = readLatexGroup(line, pos);
                } else {
                    break;
                }
            }
        };

        while (pos < n) {
            if (line[pos] == L'\\') {
                size_t cs = pos + 1;
                size_t ce = cs;
                while (ce < n && iswalpha(line[ce])) ce++;
                std::wstring cmd = line.substr(cs, ce - cs);

                if (cmd == L"frac" || cmd == L"dfrac" || cmd == L"tfrac" || cmd == L"cfrac") {
                    flushPlainChunk(pos);
                    pos = ce;
                    std::wstring numStr = readLatexGroup(line, pos);
                    std::wstring denStr = readLatexGroup(line, pos);
                    chunkStart = pos;

                    std::vector<InlineSpan> numSp, denSp;
                    parseLatexSpans(numStr, false, false, 0, numSp);
                    parseLatexSpans(denStr, false, false, 0, denSp);

                    MathElem el;
                    el.kind = MathElemKind::Frac;
                    el.num_w = layoutSpansLinear(numSp, el.num_segs);
                    el.den_w = layoutSpansLinear(denSp, el.den_segs);
                    el.w = std::max(el.num_w, el.den_w) + 14.0f;
                    allElems.push_back(std::move(el));
                    elemPlains.push_back(L"(" + spansToPlain(numSp) + L")/(" + spansToPlain(denSp) + L")");
                    continue;
                }

                if (cmd == L"binom" || cmd == L"dbinom" || cmd == L"tbinom") {
                    flushPlainChunk(pos);
                    pos = ce;
                    std::wstring topStr = readLatexGroup(line, pos);
                    std::wstring botStr = readLatexGroup(line, pos);
                    chunkStart = pos;

                    std::vector<InlineSpan> topSp, botSp;
                    parseLatexSpans(topStr, false, false, 0, topSp);
                    parseLatexSpans(botStr, false, false, 0, botSp);

                    MathElem el;
                    el.kind = MathElemKind::Binom;
                    el.num_w = layoutSpansLinear(topSp, el.num_segs);
                    el.den_w = layoutSpansLinear(botSp, el.den_segs);
                    el.w = std::max(el.num_w, el.den_w) + 22.0f;
                    allElems.push_back(std::move(el));
                    elemPlains.push_back(L"C(" + spansToPlain(topSp) + L", " + spansToPlain(botSp) + L")");
                    continue;
                }

                std::wstring opSym;
                if (isBigMathOpCmd(cmd, opSym)) {
                    flushPlainChunk(pos);
                    pos = ce;
                    std::wstring subStr, supStr;
                    readOptSubSup(subStr, supStr);
                    chunkStart = pos;

                    MathElem el;
                    el.kind = MathElemKind::SubSup;
                    el.big_op = true;
                    LayoutSeg baseSeg;
                    baseSeg.text = opSym;
                    baseSeg.x = 0.0f;
                    baseSeg.w = measureFastW(hdc, fonts.mathOp, opSym);
                    el.base_w = baseSeg.w;
                    el.segs.push_back(std::move(baseSeg));

                    std::wstring pStr = opSym;
                    if (!subStr.empty()) {
                        std::vector<InlineSpan> subSp;
                        parseLatexSpans(subStr, false, false, -1, subSp);
                        el.den_w = layoutSpansLinear(subSp, el.den_segs);
                        pStr += L"_" + spansToPlain(subSp);
                    }
                    if (!supStr.empty()) {
                        std::vector<InlineSpan> supSp;
                        parseLatexSpans(supStr, false, false, 1, supSp);
                        el.num_w = layoutSpansLinear(supSp, el.num_segs);
                        pStr += L"^" + spansToPlain(supSp);
                    }
                    float scriptW = std::max(el.num_w, el.den_w);
                    el.w = el.base_w + (scriptW > 0.0f ? (scriptW + 6.0f) : 4.0f);
                    allElems.push_back(std::move(el));
                    elemPlains.push_back(pStr + L" ");
                    continue;
                }

                pos = (ce > cs) ? ce : std::min(n, pos + 2);
                continue;
            }
            pos++;
        }
        flushPlainChunk(n);

        std::vector<MathRow> rows;
        float tagReserve = pml.eq_tag.empty() ? 0.0f : (measureFastW(hdc, fonts.smallReg, pml.eq_tag) + 18.0f);
        float availW = std::max(120.0f, maxMathW - tagReserve);

        MathRow curRow;
        float curX = 0.0f;
        bool rowHasTall = false;

        auto finalizeRow = [&]() {
            if (curRow.elems.empty()) return;
            curRow.total_w = curX;
            curRow.h = rowHasTall ? (fonts.baseSize * 2.75f) : (fonts.baseSize * 1.70f);
            curRow.delim_kind = pml.delim_kind;
            rows.push_back(std::move(curRow));
            curRow = MathRow{};
            curX = 0.0f;
            rowHasTall = false;
        };

        for (size_t idx = 0; idx < allElems.size(); ++idx) {
            MathElem& el = allElems[idx];
            float padBefore = (el.kind == MathElemKind::Frac || el.kind == MathElemKind::Binom) ? 3.0f : 0.0f;
            float padAfter  = (el.kind == MathElemKind::Frac || el.kind == MathElemKind::Binom) ? 3.0f : 0.0f;
            float needed = padBefore + el.w + padAfter;

            if (!curRow.elems.empty() && curX + needed > availW) {
                finalizeRow();
            }

            el.x = curX + padBefore;
            curX += needed;
            if (el.kind == MathElemKind::Frac || el.kind == MathElemKind::Binom ||
                (el.kind == MathElemKind::SubSup && (el.big_op || (!el.num_segs.empty() && !el.den_segs.empty())))) {
                rowHasTall = true;
            }
            curRow.plain_text += elemPlains[idx];
            curRow.elems.push_back(std::move(el));
        }
        finalizeRow();

        if (!rows.empty()) {
            rows.back().eq_tag = pml.eq_tag;
            if (pml.delim_first) rows.front().delim_first = true;
            if (pml.delim_last)  rows.back().delim_last = true;
        }
        return rows;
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
                    auto rawLines = normalizeMarkdownLines(turn.text);
                    auto isBlockStarter = [&](size_t idx) -> bool {
                        if (idx >= rawLines.size()) return true;
                        std::wstring tr = AppConfig::trim(rawLines[idx]);
                        if (tr.empty()) return true;
                        if (tr.rfind(L"```", 0) == 0 || tr.rfind(L"~~~", 0) == 0) return true;
                        if (tr.rfind(L"$$", 0) == 0 || tr.rfind(L"\\[", 0) == 0) return true;
                        if (tr.rfind(L"\\begin{", 0) == 0) {
                            size_t k = 6;
                            if (isLatexDisplayEnvName(readLatexGroup(tr, k))) return true;
                        }
                        if (tr[0] == L'#' || tr[0] == L'>') return true;
                        if (isHorizontalRule(tr)) return true;
                        if (tr.find(L'|') != std::wstring::npos && idx + 1 < rawLines.size() && isTableSeparator(rawLines[idx + 1])) return true;
                        if (tr.size() >= 2 && (tr[0] == L'-' || tr[0] == L'*' || tr[0] == L'+' || tr[0] == L'\u2022') &&
                            (tr[1] == L' ' || tr[1] == L'\t')) return true;
                        size_t dp = 0;
                        while (dp < tr.size() && iswdigit(tr[dp])) dp++;
                        if (dp > 0 && dp + 1 < tr.size() && (tr[dp] == L'.' || tr[dp] == L')') &&
                            (tr[dp + 1] == L' ' || tr[dp + 1] == L'\t')) return true;
                        return false;
                    };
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

                        // 2. Display Math Block ($$ ... $$, \[ ... \], or bare \begin{align/equation/cases/pmatrix}...)
                        bool isDoubleDollar = (trimmed.rfind(L"$$", 0) == 0);
                        bool isBracketMath  = (trimmed.rfind(L"\\[", 0) == 0);
                        std::wstring bareEnvName;
                        if (!isDoubleDollar && !isBracketMath && trimmed.rfind(L"\\begin{", 0) == 0) {
                            size_t k = 6;
                            std::wstring cand = readLatexGroup(trimmed, k);
                            if (isLatexDisplayEnvName(cand)) bareEnvName = cand;
                        }
                        if (isDoubleDollar || isBracketMath || !bareEnvName.empty()) {
                            std::vector<std::wstring> mathLines;
                            std::wstring rawMath;

                            if (!bareEnvName.empty()) {
                                std::wstring closeTok = L"\\end{" + bareEnvName + L"}";
                                mathLines.push_back(trimmed);
                                rawMath = trimmed;
                                bool done = (trimmed.find(closeTok) != std::wstring::npos);
                                i++;
                                while (!done && i < rawLines.size()) {
                                    std::wstring rt = AppConfig::trim(rawLines[i]);
                                    if (!rt.empty()) {
                                        if (!rawMath.empty()) rawMath.push_back(L'\n');
                                        rawMath += rt;
                                        mathLines.push_back(rt);
                                    }
                                    if (rt.find(closeTok) != std::wstring::npos) done = true;
                                    i++;
                                }
                            } else {
                                std::wstring closeTok = isDoubleDollar ? L"$$" : L"\\]";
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
                            }

                            auto prepared = prepareDisplayMathLines(mathLines);
                            if (!prepared.empty()) {
                                LayoutBlock blk;
                                blk.kind = BlockKind::MathBlock;
                                blk.y = curY;
                                blk.raw_code = rawMath;
                                float my = 12.0f;
                                float maxMathW = std::max(140.0f, width - 48.0f);
                                for (const auto& pml : prepared) {
                                    auto builtRows = buildDisplayMathRows(hdc, fonts, pml, maxMathW);
                                    for (auto& mr : builtRows) {
                                        mr.y = my;
                                        if (!mr.plain_text.empty()) {
                                            SelLine sl;
                                            float startX = std::max(16.0f, (width - mr.total_w) * 0.5f);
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
                                }
                                blk.h = std::max(46.0f, my + 8.0f);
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

                                // Pre-parse inline spans so column sizing measures rendered text, not raw LaTeX tokens
                                std::vector<std::vector<std::vector<InlineSpan>>> parsedCells(rawRows.size());
                                std::vector<float> weights(numCols, 64.0f);
                                std::vector<float> minCols(numCols, 58.0f);
                                for (size_t rIdx = 0; rIdx < rawRows.size(); ++rIdx) {
                                    parsedCells[rIdx].resize(numCols);
                                    for (size_t c = 0; c < numCols; ++c) {
                                        std::wstring cellTxt = (c < rawRows[rIdx].size()) ? rawRows[rIdx][c] : L"";
                                        parsedCells[rIdx][c] = parseInline(cellTxt);
                                        std::wstring visTxt;
                                        for (const auto& sp : parsedCells[rIdx][c]) visTxt += sp.text;
                                        float cap = (rIdx == 0) ? 160.0f : 210.0f;
                                        float lenScore = std::clamp(static_cast<float>(visTxt.size()) * 6.2f + 28.0f, 64.0f, cap);
                                        weights[c] = std::max(weights[c], lenScore);
                                        if (rIdx == 0 && !visTxt.empty()) {
                                            // Keep longest single header word (e.g. "Symbol", "Meaning") from splitting mid-word
                                            float maxWordW = 0.0f;
                                            size_t wi = 0;
                                            while (wi < visTxt.size()) {
                                                while (wi < visTxt.size() && visTxt[wi] == L' ') wi++;
                                                size_t ws = wi;
                                                while (wi < visTxt.size() && visTxt[wi] != L' ') wi++;
                                                if (wi > ws) {
                                                    maxWordW = std::max(maxWordW, measureFastW(hdc, fonts.bold, visTxt.substr(ws, wi - ws)));
                                                }
                                            }
                                            minCols[c] = std::clamp(maxWordW + 20.0f, 58.0f, std::min(108.0f, width / static_cast<float>(numCols) * 1.15f));
                                        }
                                    }
                                }
                                float sumMin = 0.0f;
                                for (float mc : minCols) sumMin += mc;
                                if (sumMin > width && sumMin > 1.0f) {
                                    float sc = width / sumMin;
                                    for (float& mc : minCols) mc *= sc;
                                    sumMin = width;
                                }
                                float extraW = std::max(0.0f, width - sumMin);
                                float sumExtraWt = 0.0f;
                                std::vector<float> extraWts(numCols, 0.0f);
                                for (size_t c = 0; c < numCols; ++c) {
                                    extraWts[c] = std::max(1.0f, weights[c] - minCols[c]);
                                    sumExtraWt += extraWts[c];
                                }
                                blk.col_widths.resize(numCols);
                                float usedW = 0.0f;
                                for (size_t c = 0; c < numCols; ++c) {
                                    if (c + 1 == numCols) {
                                        blk.col_widths[c] = std::max(44.0f, width - usedW);
                                    } else {
                                        blk.col_widths[c] = minCols[c] + (sumExtraWt > 0.0f ? (extraW * (extraWts[c] / sumExtraWt)) : 0.0f);
                                        usedW += blk.col_widths[c];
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
                                        const auto& sp = parsedCells[rIdx][cIdx];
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
                            while (i + 1 < rawLines.size() && !isBlockStarter(i + 1)) {
                                bool indentedCont = (!rawLines[i + 1].empty() && (rawLines[i + 1][0] == L' ' || rawLines[i + 1][0] == L'\t'));
                                if (!indentedCont && !hasUnclosedInlineMath(itemBody)) break;
                                itemBody += L" " + AppConfig::trim(rawLines[i + 1]);
                                i++;
                            }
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

                        // 8. Standard Paragraph (merge soft-wrapped lines & multi-line inline math \(...\) / $...$)
                        std::wstring paraBody = trimmed;
                        while (i + 1 < rawLines.size() && !isBlockStarter(i + 1)) {
                            paraBody += L" " + AppConfig::trim(rawLines[i + 1]);
                            i++;
                        }
                        LayoutBlock blk;
                        blk.kind = BlockKind::Paragraph;
                        blk.y = curY;
                        blk.lines = wrapRichSpans(hdc, fonts, parseInline(paraBody), width, 0, false, false, nullptr, 0.0f, spMult);
                        float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                        blk.h = textH;
                        indexLinesForSelection(hdc, blk.lines, 0.0f, blk.y, 0, false);
                        curY += blk.h + 5.0f;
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

                        Gdiplus::Pen fracPen(toGdipColor(fgCol, 225), 1.25f);
                        fracPen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);

                        if (!blk.math_rows.empty() && blk.math_rows.front().delim_kind != 0) {
                            int dk = blk.math_rows.front().delim_kind;
                            float maxRW = 0.0f;
                            for (const auto& r : blk.math_rows) maxRW = std::max(maxRW, r.total_w);
                            float topY = by + blk.math_rows.front().y + 2.0f;
                            float botY = by + blk.math_rows.back().y + blk.math_rows.back().h - 2.0f;
                            float leftX = std::max(12.0f, (fW - maxRW) * 0.5f - 10.0f);
                            float rightX = std::min(fW - 14.0f, (fW + maxRW) * 0.5f + 10.0f);
                            float midAll = (topY + botY) * 0.5f;

                            if (dk == 1 || dk == 6) {
                                g.DrawBezier(&fracPen, leftX + 6.0f, topY, leftX, topY, leftX + 4.0f, midAll - 4.0f, leftX - 2.0f, midAll);
                                g.DrawBezier(&fracPen, leftX - 2.0f, midAll, leftX + 4.0f, midAll + 4.0f, leftX, botY, leftX + 6.0f, botY);
                                if (dk == 6) {
                                    g.DrawBezier(&fracPen, rightX - 6.0f, topY, rightX, topY, rightX - 4.0f, midAll - 4.0f, rightX + 2.0f, midAll);
                                    g.DrawBezier(&fracPen, rightX + 2.0f, midAll, rightX - 4.0f, midAll + 4.0f, rightX, botY, rightX - 6.0f, botY);
                                }
                            } else if (dk == 2) {
                                g.DrawBezier(&fracPen, leftX + 6.0f, topY, leftX - 2.0f, topY + (botY - topY) * 0.25f, leftX - 2.0f, botY - (botY - topY) * 0.25f, leftX + 6.0f, botY);
                                g.DrawBezier(&fracPen, rightX - 6.0f, topY, rightX + 2.0f, topY + (botY - topY) * 0.25f, rightX + 2.0f, botY - (botY - topY) * 0.25f, rightX - 6.0f, botY);
                            } else if (dk == 3) {
                                g.DrawLine(&fracPen, leftX + 5.0f, topY, leftX, topY);
                                g.DrawLine(&fracPen, leftX, topY, leftX, botY);
                                g.DrawLine(&fracPen, leftX, botY, leftX + 5.0f, botY);
                                g.DrawLine(&fracPen, rightX - 5.0f, topY, rightX, topY);
                                g.DrawLine(&fracPen, rightX, topY, rightX, botY);
                                g.DrawLine(&fracPen, rightX, botY, rightX - 5.0f, botY);
                            } else if (dk == 4 || dk == 5) {
                                g.DrawLine(&fracPen, leftX + 2.0f, topY, leftX + 2.0f, botY);
                                g.DrawLine(&fracPen, rightX - 2.0f, topY, rightX - 2.0f, botY);
                                if (dk == 5) {
                                    g.DrawLine(&fracPen, leftX + 5.0f, topY, leftX + 5.0f, botY);
                                    g.DrawLine(&fracPen, rightX - 5.0f, topY, rightX - 5.0f, botY);
                                }
                            }
                        }

                        for (const auto& mr : blk.math_rows) {
                            float tagShift = mr.eq_tag.empty() ? 0.0f : 14.0f;
                            float baseX = std::max(14.0f, (fW - tagShift - mr.total_w) * 0.5f);
                            float midY = by + mr.y + mr.h * 0.5f;
                            for (const auto& el : mr.elems) {
                                if (el.kind == MathElemKind::Frac) {
                                    g.DrawLine(&fracPen, baseX + el.x + 2.0f, midY, baseX + el.x + el.w - 2.0f, midY);
                                } else if (el.kind == MathElemKind::Binom) {
                                    float lx = baseX + el.x + 2.0f;
                                    float rx = baseX + el.x + el.w - 2.0f;
                                    float ty = midY - fonts.baseSize * 1.12f;
                                    float bty = midY + fonts.baseSize * 1.12f;
                                    g.DrawBezier(&fracPen, lx + 5.0f, ty, lx - 1.0f, midY - fonts.baseSize * 0.45f, lx - 1.0f, midY + fonts.baseSize * 0.45f, lx + 5.0f, bty);
                                    g.DrawBezier(&fracPen, rx - 5.0f, ty, rx + 1.0f, midY - fonts.baseSize * 0.45f, rx + 1.0f, midY + fonts.baseSize * 0.45f, rx - 5.0f, bty);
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
                        float tagShift = mr.eq_tag.empty() ? 0.0f : 14.0f;
                        float baseX = std::max(14.0f, (fW - tagShift - mr.total_w) * 0.5f);
                        float midY = by + mr.y + mr.h * 0.5f;
                        for (const auto& el : mr.elems) {
                            if (el.kind == MathElemKind::Frac || el.kind == MathElemKind::Binom) {
                                float numX = baseX + el.x + (el.w - el.num_w) * 0.5f;
                                float denX = baseX + el.x + (el.w - el.den_w) * 0.5f;
                                drawSegsAt(el.num_segs, numX, midY - fonts.baseSize * 1.22f, fonts.baseSize * 1.2f, 0, false, fgCol);
                                drawSegsAt(el.den_segs, denX, midY + 2.5f, fonts.baseSize * 1.2f, 0, false, fgCol);
                            } else if (el.kind == MathElemKind::SubSup) {
                                if (el.big_op) {
                                    if (!el.segs.empty()) {
                                        drawTxt(fonts.mathOp, fgCol, baseX + el.x, midY - fonts.baseSize * 0.92f, el.segs[0].text);
                                    }
                                    float sx = baseX + el.x + el.base_w + 2.0f;
                                    if (!el.num_segs.empty()) {
                                        drawSegsAt(el.num_segs, sx, midY - fonts.baseSize * 0.95f, fonts.baseSize, 0, false, fgCol, fonts.scriptReg);
                                    }
                                    if (!el.den_segs.empty()) {
                                        drawSegsAt(el.den_segs, sx, midY + fonts.baseSize * 0.05f, fonts.baseSize, 0, false, fgCol, fonts.scriptReg);
                                    }
                                } else {
                                    drawSegsAt(el.segs, baseX + el.x, midY - fonts.baseSize * 0.65f, fonts.baseSize * 1.3f, 0, false, fgCol);
                                    float sx = baseX + el.x + el.base_w + 1.0f;
                                    if (!el.num_segs.empty()) {
                                        drawSegsAt(el.num_segs, sx, midY - fonts.baseSize * 0.85f, fonts.baseSize, 0, false, fgCol, fonts.scriptReg);
                                    }
                                    if (!el.den_segs.empty()) {
                                        drawSegsAt(el.den_segs, sx, midY + fonts.baseSize * 0.05f, fonts.baseSize, 0, false, fgCol, fonts.scriptReg);
                                    }
                                }
                            } else {
                                drawSegsAt(el.segs, baseX + el.x, midY - fonts.baseSize * 0.65f, fonts.baseSize * 1.3f, 0, false, fgCol);
                            }
                        }
                        if (!mr.eq_tag.empty()) {
                            float tw = measureFastW(dc, fonts.smallReg, mr.eq_tag);
                            float tagX = std::max(14.0f, fW - tw - 12.0f);
                            if (mr.y < 24.0f) tagX = std::max(14.0f, fW - tw - 36.0f);
                            drawTxt(fonts.smallReg, mutCol, tagX, midY - fonts.baseSize * 0.48f, mr.eq_tag);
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
