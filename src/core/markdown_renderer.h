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
        bool underline = false;
        bool highlight = false;
        bool kbd = false;
        bool upright = false; // Preserves upright math text/units inside italic blockquotes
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
        bool underline = false;
        bool highlight = false;
        bool kbd = false;
        bool upright = false;
        int syntax_role = 0; // 0=normal, 1=keyword, 2=string, 3=comment, 4=number, 5=preproc, 6=diff+, 7=diff-, 8=diff@@
    };

    struct LayoutLine {
        float y = 0.0f;
        float h = 0.0f;
        int diff_kind = 0; // 0=none, 1=added(+), 2=removed(-), 3=hunk(@@)
        std::vector<LayoutSeg> segs;
    };

    enum class MathElemKind {
        Run,
        Frac,
        Binom,
        SubSup,
        Boxed,
        Sqrt
    };

    struct DiagramNode {
        std::wstring id;
        std::wstring label;
        int shape = 0; // 0=rect/rounded, 1=stadium, 2=diamond, 3=circle
        int layer = 0;
        int order = 0;
        float x = 0.0f, y = 0.0f, w = 80.0f, h = 32.0f;
    };

    struct DiagramEdge {
        int from = -1;
        int to = -1;
        std::wstring label;
        bool dashed = false;
        bool thick = false;
    };

    struct DiagramLayout {
        bool is_sequence = false;
        bool horizontal = false;
        std::vector<DiagramNode> nodes;
        std::vector<DiagramEdge> edges;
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
        ImageCard,
        DiagramBlock,
        DetailsBlock,
        DefinitionItem,
        FootnoteItem
    };

    struct LayoutBlock {
        BlockKind kind = BlockKind::Paragraph;
        float y = 0.0f;
        float h = 0.0f;
        float indent = 0.0f;
        float pill_w = 0.0f;
        int level = 0;              // Heading level 1..6, list nest px, or callout type (0=normal,1=NOTE/INFO,2=TIP/SUCCESS,3=WARNING,4=CAUTION/DANGER/BUG,5=IMPORTANT/EXAMPLE)
        int checkbox = 0;           // 0 = none, 1 = unchecked [ ], 2 = checked [x]
        std::wstring label;
        std::wstring raw_code;      // Code, LaTeX, Mermaid source, or ImageCard file path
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
        std::vector<int> col_aligns; // 0=left, 1=center, 2=right
        std::vector<TableRowLayout> table_rows;
        DiagramLayout diagram;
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
        // Cached GDI per-glyph fallback fonts (eliminates missing-glyph boxes for Unicode math/chem/arrows)
        HFONT symFallback = nullptr;
        HFONT symSmallFallback = nullptr;
        HFONT mathFallback = nullptr;
        HFONT mathSmallFallback = nullptr;
        mutable std::unordered_map<uint64_t, HFONT> glyph_font_cache_;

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
            del(symFallback); del(symSmallFallback); del(mathFallback); del(mathSmallFallback);
            glyph_font_cache_.clear();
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
            symFallback       = makeFont(basePx, FW_NORMAL, false, false, false, L"Segoe UI Symbol");
            symSmallFallback  = makeFont(scPx,   FW_NORMAL, false, false, false, L"Segoe UI Symbol");
            mathFallback      = makeFont(basePx, FW_NORMAL, false, false, false, L"Cambria Math");
            mathSmallFallback = makeFont(scPx,   FW_NORMAL, false, false, false, L"Cambria Math");
        }

        static bool fontHasGlyph(HDC hdc, HFONT f, wchar_t ch) {
            if (!hdc || !f) return false;
            HGDIOBJ old = SelectObject(hdc, f);
            WORD gi = 0xFFFF;
            DWORD r = GetGlyphIndicesW(hdc, &ch, 1, &gi, GGI_MARK_NONEXISTING_GLYPHS);
            SelectObject(hdc, old);
            return (r != GDI_ERROR && gi != 0xFFFF);
        }

        HFONT resolveFontForChar(HDC hdc, HFONT primary, wchar_t ch) const {
            if (ch < 128 || !hdc || !primary) return primary;
            uint64_t key = (static_cast<uint64_t>(reinterpret_cast<uintptr_t>(primary)) << 16) ^ static_cast<uint64_t>(ch);
            auto it = glyph_font_cache_.find(key);
            if (it != glyph_font_cache_.end()) return it->second;

            HFONT chosen = nullptr;
            if (fontHasGlyph(hdc, primary, ch)) {
                chosen = primary;
            } else {
                bool isSmall = (primary == scriptReg || primary == scriptBold || primary == scriptItalic ||
                                primary == smallReg || primary == smallBold);
                HFONT cand1 = isSmall ? symSmallFallback : symFallback;
                HFONT cand2 = isSmall ? mathSmallFallback : mathFallback;
                if (fontHasGlyph(hdc, cand1, ch)) chosen = cand1;
                else if (fontHasGlyph(hdc, cand2, ch)) chosen = cand2;
                else if (primary != regular && fontHasGlyph(hdc, regular, ch)) chosen = regular;
            }
            if (glyph_font_cache_.size() > 4096) glyph_font_cache_.clear();
            glyph_font_cache_[key] = chosen;
            return chosen;
        }

        static bool hasNonAscii(const std::wstring& s) {
            for (wchar_t c : s) if (c >= 128) return true;
            return false;
        }

        float measureWithFallback(HDC hdc, HFONT primary, const std::wstring& s) const {
            if (s.empty() || !hdc || !primary) return 0.0f;
            if (!hasNonAscii(s)) {
                HGDIOBJ old = SelectObject(hdc, primary);
                SIZE sz{};
                GetTextExtentPoint32W(hdc, s.c_str(), static_cast<int>(s.size()), &sz);
                SelectObject(hdc, old);
                return static_cast<float>(sz.cx);
            }
            int total = 0;
            size_t i = 0, n = s.size();
            while (i < n) {
                HFONT runF = resolveFontForChar(hdc, primary, s[i]);
                size_t j = i + 1;
                while (j < n && resolveFontForChar(hdc, primary, s[j]) == runF) j++;
                if (runF) {
                    HGDIOBJ old = SelectObject(hdc, runF);
                    SIZE sz{};
                    GetTextExtentPoint32W(hdc, s.c_str() + i, static_cast<int>(j - i), &sz);
                    SelectObject(hdc, old);
                    total += sz.cx;
                }
                i = j;
            }
            return static_cast<float>(total);
        }

        void measureCharXWithFallback(HDC hdc, HFONT primary, const std::wstring& s, std::vector<int>& outDx) const {
            outDx.clear();
            if (s.empty() || !hdc || !primary) return;
            outDx.resize(s.size(), 0);
            if (!hasNonAscii(s)) {
                HGDIOBJ old = SelectObject(hdc, primary);
                SIZE sz{};
                int fit = 0;
                GetTextExtentExPointW(hdc, s.c_str(), static_cast<int>(s.size()), 1000000, &fit, outDx.data(), &sz);
                SelectObject(hdc, old);
                return;
            }
            int curX = 0;
            size_t i = 0, n = s.size();
            while (i < n) {
                HFONT runF = resolveFontForChar(hdc, primary, s[i]);
                size_t j = i + 1;
                while (j < n && resolveFontForChar(hdc, primary, s[j]) == runF) j++;
                size_t len = j - i;
                if (runF) {
                    std::vector<int> localDx(len, 0);
                    HGDIOBJ old = SelectObject(hdc, runF);
                    SIZE sz{};
                    int fit = 0;
                    GetTextExtentExPointW(hdc, s.c_str() + i, static_cast<int>(len), 1000000, &fit, localDx.data(), &sz);
                    SelectObject(hdc, old);
                    for (size_t k = 0; k < len; ++k) outDx[i + k] = curX + localDx[k];
                    curX += sz.cx;
                } else {
                    for (size_t k = 0; k < len; ++k) outDx[i + k] = curX;
                }
                i = j;
            }
        }

        void drawWithFallback(HDC hdc, HFONT primary, COLORREF col, float x, float y, const std::wstring& s) const {
            if (s.empty() || !hdc || !primary) return;
            SetTextColor(hdc, col);
            int iy = static_cast<int>(std::round(y));
            if (!hasNonAscii(s)) {
                HGDIOBJ old = SelectObject(hdc, primary);
                TextOutW(hdc, static_cast<int>(std::round(x)), iy, s.c_str(), static_cast<int>(s.size()));
                SelectObject(hdc, old);
                return;
            }
            int curX = static_cast<int>(std::round(x));
            size_t i = 0, n = s.size();
            while (i < n) {
                HFONT runF = resolveFontForChar(hdc, primary, s[i]);
                size_t j = i + 1;
                while (j < n && resolveFontForChar(hdc, primary, s[j]) == runF) j++;
                if (runF) {
                    HGDIOBJ old = SelectObject(hdc, runF);
                    SIZE sz{};
                    TextOutW(hdc, curX, iy, s.c_str() + i, static_cast<int>(j - i));
                    GetTextExtentPoint32W(hdc, s.c_str() + i, static_cast<int>(j - i), &sz);
                    SelectObject(hdc, old);
                    curX += sz.cx;
                }
                i = j;
            }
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
            if (seg.kbd) return smallBold;
            if (seg.strike) return strike;
            if (seg.link || seg.underline) return link;
            bool it = seg.italic && !seg.upright;
            if (b && it) return boldItalic;
            if (b) return bold;
            if (it) return italic;
            return regular;
        }
    };

    inline float measureFastW(HDC hdc, HFONT font, const std::wstring& s, const GdiFontSet* fonts = nullptr) {
        if (fonts) return fonts->measureWithFallback(hdc, font, s);
        if (s.empty() || !hdc || !font) return 0.0f;
        HGDIOBJ old = SelectObject(hdc, font);
        SIZE sz{};
        GetTextExtentPoint32W(hdc, s.c_str(), static_cast<int>(s.size()), &sz);
        SelectObject(hdc, old);
        return static_cast<float>(sz.cx);
    }

    inline void measureCharCumulativeX(HDC hdc, HFONT font, const std::wstring& s, std::vector<int>& outDx, const GdiFontSet* fonts = nullptr) {
        if (fonts) { fonts->measureCharXWithFallback(hdc, font, s, outDx); return; }
        outDx.clear();
        if (s.empty() || !hdc || !font) return;
        outDx.resize(s.size(), 0);
        HGDIOBJ old = SelectObject(hdc, font);
        SIZE sz{};
        int fit = 0;
        GetTextExtentExPointW(hdc, s.c_str(), static_cast<int>(s.size()), 1000000, &fit, outDx.data(), &sz);
        SelectObject(hdc, old);
    }

    // Maps Unicode subscript/superscript codepoints to clean ASCII + script direction (-1 sub, +1 sup)
    inline bool decodeUnicodeScriptChar(wchar_t c, wchar_t& outAscii, int& outScript) {
        if (c >= 0x2080 && c <= 0x2089) { outAscii = static_cast<wchar_t>(L'0' + (c - 0x2080)); outScript = -1; return true; }
        if (c >= 0x2074 && c <= 0x2079) { outAscii = static_cast<wchar_t>(L'0' + (c - 0x2070)); outScript = +1; return true; }
        switch (c) {
        case 0x2070: outAscii = L'0'; outScript = +1; return true;
        case 0x00B9: outAscii = L'1'; outScript = +1; return true;
        case 0x00B2: outAscii = L'2'; outScript = +1; return true;
        case 0x00B3: outAscii = L'3'; outScript = +1; return true;
        case 0x207A: outAscii = L'+'; outScript = +1; return true;
        case 0x207B: outAscii = L'-'; outScript = +1; return true;
        case 0x207C: outAscii = L'='; outScript = +1; return true;
        case 0x207D: outAscii = L'('; outScript = +1; return true;
        case 0x207E: outAscii = L')'; outScript = +1; return true;
        case 0x207F: outAscii = L'n'; outScript = +1; return true;
        case 0x2071: outAscii = L'i'; outScript = +1; return true;
        case 0x208A: outAscii = L'+'; outScript = -1; return true;
        case 0x208B: outAscii = L'-'; outScript = -1; return true;
        case 0x208C: outAscii = L'='; outScript = -1; return true;
        case 0x208D: outAscii = L'('; outScript = -1; return true;
        case 0x208E: outAscii = L')'; outScript = -1; return true;
        case 0x2090: outAscii = L'a'; outScript = -1; return true;
        case 0x2091: outAscii = L'e'; outScript = -1; return true;
        case 0x2092: outAscii = L'o'; outScript = -1; return true;
        case 0x2093: outAscii = L'x'; outScript = -1; return true;
        case 0x2095: outAscii = L'h'; outScript = -1; return true;
        case 0x2096: outAscii = L'k'; outScript = -1; return true;
        case 0x2097: outAscii = L'l'; outScript = -1; return true;
        case 0x2098: outAscii = L'm'; outScript = -1; return true;
        case 0x2099: outAscii = L'n'; outScript = -1; return true;
        case 0x209A: outAscii = L'p'; outScript = -1; return true;
        case 0x209B: outAscii = L's'; outScript = -1; return true;
        case 0x209C: outAscii = L't'; outScript = -1; return true;
        default: return false;
        }
    }

    // Normalizes exotic Unicode hyphens, NBSP/narrow spaces, invisible format chars, and emojis that GDI draws as boxes
    inline std::wstring sanitizeForGdi(const std::wstring& raw, bool forCode = false) {
        std::wstring out;
        out.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); ++i) {
            wchar_t c = raw[i];
            // Strip UTF-16 surrogate pairs (emojis / astral chars that GDI TextOutW renders as boxes)
            if (c >= 0xD800 && c <= 0xDFFF) continue;
            // Strip invisible format/variation/zero-width chars that GDI draws as boxes
            if (c == 0x00AD || (c >= 0x200B && c <= 0x200F) ||
                (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) ||
                (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF) {
                continue;
            }
            // Exotic hyphens (especially U+2011 non-breaking hyphen used heavily by LLMs) -> clean ASCII '-'
            if (c == 0x2010 || c == 0x2011 || c == 0x2012 || c == 0x2015 || c == 0xFE63 || c == 0xFF0D) {
                out.push_back(L'-');
                continue;
            }
            // Exotic spaces (NBSP, narrow NBSP U+202F, en/em/thin spaces) -> regular space
            if (c == 0x00A0 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x205F || c == 0x3000) {
                out.push_back(L' ');
                continue;
            }
            if (forCode) {
                if (c == 0x2212 || c == 0x2013 || c == 0x2014) { out.push_back(L'-'); continue; }
                if (c == 0x2018 || c == 0x2019) { out.push_back(L'\''); continue; }
                if (c == 0x201C || c == 0x201D) { out.push_back(L'"'); continue; }
                if (c == 0x2571) { out.push_back(L'/'); continue; }
                if (c == 0x2572) { out.push_back(L'\\'); continue; }
                wchar_t ascii = 0; int sc = 0;
                if (decodeUnicodeScriptChar(c, ascii, sc)) {
                    out.push_back(ascii);
                    continue;
                }
            }
            out.push_back(c);
        }
        return out;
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
                               int script, const std::wstring& url = L"",
                               bool underline = false, bool highlight = false,
                               bool kbd = false, bool upright = false) {
        if (txt.empty()) return;
        if (!out.empty() && !code && !out.back().code && !kbd && !out.back().kbd &&
            out.back().bold == bold && out.back().italic == italic &&
            out.back().strike == strike && out.back().link == link &&
            out.back().script == script && out.back().url == url &&
            out.back().underline == underline && out.back().highlight == highlight &&
            out.back().upright == upright) {
            out.back().text += txt;
            return;
        }
        out.push_back({ txt, bold, italic, code, strike, link, script, url, underline, highlight, kbd, upright });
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
        const size_t mathOutStart = out.size();
        bool pendingSpace = false;

        auto flushPendingSpace = [&](wchar_t nextCh) {
            if (!pendingSpace) return;
            pendingSpace = false;
            if (script != 0 || out.size() <= mathOutStart || outEndsWithSpace(out)) return;
            if (!outEndsWithWordLike(out)) return;
            if (iswalnum(nextCh) || (nextCh >= 0x0370 && nextCh <= 0x03FF)) {
                pushSpanMerged(out, L" ", bold, false, false, false, false, 0, L"", false, false, false, true);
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
                        pushSpanMerged(out, grp, bold, false, false, false, false, script, L"", false, false, false, true);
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
                } else if (cmd == L"pu") {
                    std::wstring grp = readLatexGroup(s, i);
                    pendingSpace = false;
                    parseLatexChemistry(grp, bold, script, out);
                } else if (cmd == L"bra") {
                    std::wstring arg = readLatexGroup(s, i);
                    pendingSpace = false;
                    pushSpanMerged(out, L"\u27E8", bold, false, false, false, false, script, L"", false, false, false, true);
                    parseLatexSpans(arg, bold, italic, script, out, uprightMode);
                    pushSpanMerged(out, L"|", bold, false, false, false, false, script, L"", false, false, false, true);
                } else if (cmd == L"ket") {
                    std::wstring arg = readLatexGroup(s, i);
                    pendingSpace = false;
                    pushSpanMerged(out, L"|", bold, false, false, false, false, script, L"", false, false, false, true);
                    parseLatexSpans(arg, bold, italic, script, out, uprightMode);
                    pushSpanMerged(out, L"\u27E9", bold, false, false, false, false, script, L"", false, false, false, true);
                } else if (cmd == L"braket") {
                    std::wstring arg = readLatexGroup(s, i);
                    pendingSpace = false;
                    pushSpanMerged(out, L"\u27E8", bold, false, false, false, false, script, L"", false, false, false, true);
                    parseLatexSpans(arg, bold, italic, script, out, uprightMode);
                    pushSpanMerged(out, L"\u27E9", bold, false, false, false, false, script, L"", false, false, false, true);
                } else if (cmd == L"abs") {
                    std::wstring arg = readLatexGroup(s, i);
                    pendingSpace = false;
                    pushSpanMerged(out, L"|", bold, false, false, false, false, script, L"", false, false, false, true);
                    parseLatexSpans(arg, bold, italic, script, out, uprightMode);
                    pushSpanMerged(out, L"|", bold, false, false, false, false, script, L"", false, false, false, true);
                } else if (cmd == L"norm") {
                    std::wstring arg = readLatexGroup(s, i);
                    pendingSpace = false;
                    pushSpanMerged(out, L"\u2016", bold, false, false, false, false, script, L"", false, false, false, true);
                    parseLatexSpans(arg, bold, italic, script, out, uprightMode);
                    pushSpanMerged(out, L"\u2016", bold, false, false, false, false, script, L"", false, false, false, true);
                } else if (cmd == L"dv" || cmd == L"pdv") {
                    std::wstring ord = readLatexOptBracket(s, i);
                    std::wstring num = readLatexGroup(s, i);
                    std::wstring den = readLatexGroup(s, i);
                    std::wstring dSym = (cmd == L"pdv") ? L"\u2202" : L"d";
                    pendingSpace = false;
                    pushSpanMerged(out, dSym, bold, false, false, false, false, script, L"", false, false, false, true);
                    if (!ord.empty()) parseLatexSpans(ord, bold, false, 1, out, true);
                    if (!den.empty()) {
                        parseLatexSpans(num, bold, italic, script, out, uprightMode);
                        pushSpanMerged(out, L"/" + dSym, bold, false, false, false, false, script, L"", false, false, false, true);
                        parseLatexSpans(den, bold, italic, script, out, uprightMode);
                        if (!ord.empty()) parseLatexSpans(ord, bold, false, 1, out, true);
                    } else {
                        pushSpanMerged(out, L"/" + dSym, bold, false, false, false, false, script, L"", false, false, false, true);
                        parseLatexSpans(num, bold, italic, script, out, uprightMode);
                    }
                } else if (cmd == L"cancelto") {
                    std::wstring toVal = readLatexGroup(s, i);
                    std::wstring arg = readLatexGroup(s, i);
                    std::vector<InlineSpan> tmp;
                    parseLatexSpans(arg, bold, italic, script, tmp, uprightMode);
                    for (auto& sp : tmp) {
                        pushSpanMerged(out, sp.text, sp.bold, sp.italic, sp.code, true, sp.link, sp.script, sp.url);
                    }
                    if (!toVal.empty()) {
                        pushSpanMerged(out, L"\u2192", bold, false, false, false, false, 1);
                        parseLatexSpans(toVal, bold, false, 1, out, true);
                    }
                    pendingSpace = false;
                } else if (cmd == L"sout") {
                    std::wstring arg = readLatexGroup(s, i);
                    std::vector<InlineSpan> tmp;
                    parseLatexSpans(arg, bold, italic, script, tmp, uprightMode);
                    for (auto& sp : tmp) {
                        pushSpanMerged(out, sp.text, sp.bold, sp.italic, sp.code, true, sp.link, sp.script, sp.url);
                    }
                    pendingSpace = false;
                } else if (cmd == L"not") {
                    while (i < n && s[i] == L' ') i++;
                    if (i < n && s[i] == L'=') { i++; pushSpanMerged(out, L" \u2260 ", bold, false, false, false, false, script); }
                    else if (s.compare(i, 3, L"\\in") == 0) { i += 3; pushSpanMerged(out, L" \u2209 ", bold, false, false, false, false, script); }
                    else pushSpanMerged(out, L"\u00AC", bold, false, false, false, false, script);
                    pendingSpace = false;
                } else if (cmd == L"frac" || cmd == L"dfrac" || cmd == L"tfrac" || cmd == L"cfrac") {
                    std::wstring num = readLatexGroup(s, i);
                    std::wstring den = readLatexGroup(s, i);
                    std::wstring tn = AppConfig::trim(num), td = AppConfig::trim(den);
                    pendingSpace = false;
                    std::wstring vulgar;
                    if (script == 0) {
                        if (tn == L"1" && td == L"2") vulgar = L"\u00BD";
                        else if (tn == L"1" && td == L"3") vulgar = L"\u2153";
                        else if (tn == L"2" && td == L"3") vulgar = L"\u2154";
                        else if (tn == L"1" && td == L"4") vulgar = L"\u00BC";
                        else if (tn == L"3" && td == L"4") vulgar = L"\u00BE";
                    }
                    if (!vulgar.empty()) {
                        pushSpanMerged(out, vulgar, bold, false, false, false, false, script, L"", false, false, false, true);
                    } else {
                        bool wrapN = !isSimpleToken(num);
                        bool wrapD = !isSimpleToken(den);
                        bool simpleNumDen = (!wrapN && !wrapD && tn.size() <= 3 && td.size() <= 3);
                        if (wrapN) pushSpanMerged(out, L"(", bold, false, false, false, false, script, L"", false, false, false, true);
                        parseLatexSpans(num, bold, italic, script, out, uprightMode);
                        if (wrapN) pushSpanMerged(out, L")", bold, false, false, false, false, script, L"", false, false, false, true);
                        pushSpanMerged(out, (script != 0 || simpleNumDen) ? L"/" : L" / ", bold, false, false, false, false, script, L"", false, false, false, true);
                        if (wrapD) pushSpanMerged(out, L"(", bold, false, false, false, false, script, L"", false, false, false, true);
                        parseLatexSpans(den, bold, italic, script, out, uprightMode);
                        if (wrapD) pushSpanMerged(out, L")", bold, false, false, false, false, script, L"", false, false, false, true);
                    }
                    // Add a thin clean space when a fraction is followed immediately by a chemical formula/variable (e.g., \frac{1}{2}N_2 -> ½ N₂)
                    if (script == 0) {
                        size_t pk = i;
                        while (pk < n && s[pk] == L' ') pk++;
                        if (pk < n && (iswalpha(s[pk]) || s[pk] == L'\\')) {
                            pushSpanMerged(out, L" ", bold, false, false, false, false, 0, L"", false, false, false, true);
                        }
                    }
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
                for (size_t idx = out.size(); idx > mathOutStart && prevNonSp == 0; --idx) {
                    const auto& prevSp = out[idx - 1];
                    if (prevSp.script != 0) { prevNonSp = L'x'; break; }
                    for (auto cit = prevSp.text.rbegin(); cit != prevSp.text.rend(); ++cit) {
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
            pushSpanMerged(out, std::wstring(1, c), bold, useItal, false, false, false, script, L"", false, false, false, uprightMode || !useItal);
            i++;
        }
    }

    inline bool looksLikeInlineMath(const std::wstring& full, size_t openPos, size_t closePos) {
        if (closePos <= openPos + 1 || closePos >= full.size()) return false;
        // Reject currency pairs like "$5 and $10", "$5-$10", "$10/$20", "$5, $10" where closing '$' starts another price
        if (closePos + 1 < full.size() && iswdigit(full[closePos + 1])) return false;
        // Reject suffix currency like "5$ or 10$" where opening '$' immediately follows a digit
        if (openPos > 0 && iswdigit(full[openPos - 1])) return false;

        std::wstring raw = full.substr(openPos + 1, closePos - openPos - 1);
        if (raw.empty()) return false;

        bool leadSp  = (raw.front() == L' ' || raw.front() == L'\t');
        bool trailSp = (raw.back()  == L' ' || raw.back()  == L'\t');
        // Asymmetric trailing space (e.g. "$5 and $foo" or "$10, while $B$") is prose between unrelated '$' signs
        if (trailSp && !leadSp) return false;
        if (trailSp && closePos + 1 < full.size()) {
            size_t k = closePos + 1;
            while (k < full.size() && (full[k] == L' ' || full[k] == L'\t')) k++;
            if (k < full.size() && iswdigit(full[k])) return false;
        }

        std::wstring trimmed = AppConfig::trim(raw);
        if (trimmed.empty()) return false;

        // Single token (no internal spaces): always math — covers $0$, $100$, $3.14$, $B$, $K$, $M$, $k$, $A$, $x$, $+20$, $-80$
        if (trimmed.find(L' ') == std::wstring::npos && trimmed.find(L'\t') == std::wstring::npos) {
            return true;
        }

        bool hasLatexCmd = (trimmed.find(L'\\') != std::wstring::npos);
        if (!hasLatexCmd) {
            // Sentence boundary inside $...$ without LaTeX commands indicates accidental pairing across prose
            if (trimmed.find(L". ") != std::wstring::npos ||
                trimmed.find(L"? ") != std::wstring::npos ||
                trimmed.find(L"! ") != std::wstring::npos) {
                return false;
            }
        }

        // Any math operator, delimiter, command, or non-ASCII math/Greek symbol
        if (trimmed.find_first_of(L"\\_^={}+-*/()[]<>~|,;:'") != std::wstring::npos) return true;
        for (wchar_t c : trimmed) {
            if (c >= 0x00B0) return true; // Greek letters, arrows, ±, ×, ÷, °, ≤, ≥, −, etc.
        }

        // Short spaced expressions without operators (e.g. "$100 kJ$", "$2 mol$", "$A B$"):
        // reject if it contains plain English prose connectors (e.g. "$ 5 and $ foo")
        static const std::unordered_map<std::wstring, int> proseWords = {
            {L"and",1},{L"or",1},{L"to",1},{L"for",1},{L"of",1},{L"the",1},{L"is",1},
            {L"are",1},{L"was",1},{L"with",1},{L"from",1},{L"but",1},{L"than",1},{L"per",1},{L"each",1}
        };
        int wordCount = 0;
        size_t pos = 0;
        while (pos < trimmed.size()) {
            while (pos < trimmed.size() && iswspace(trimmed[pos])) pos++;
            size_t st = pos;
            while (pos < trimmed.size() && !iswspace(trimmed[pos])) pos++;
            if (pos > st) {
                wordCount++;
                std::wstring w = trimmed.substr(st, pos - st);
                for (auto& ch : w) ch = static_cast<wchar_t>(towlower(ch));
                if (proseWords.find(w) != proseWords.end()) return false;
            }
        }
        return wordCount <= 4;
    }

    inline std::wstring decodeBasicHtmlEntities(const std::wstring& s) {
        if (s.find(L'&') == std::wstring::npos) return s;
        static const std::unordered_map<std::wstring, std::wstring> ent = {
            {L"nbsp",L" "},{L"lt",L"<"},{L"gt",L">"},{L"amp",L"&"},{L"quot",L"\""},{L"apos",L"'"},
            {L"mdash",L"\u2014"},{L"ndash",L"\u2013"},{L"hellip",L"\u2026"},{L"bull",L"\u2022"},
            {L"copy",L"\u00A9"},{L"reg",L"\u00AE"},{L"trade",L"\u2122"},{L"deg",L"\u00B0"},
            {L"times",L"\u00D7"},{L"divide",L"\u00F7"},{L"minus",L"\u2212"},{L"plusmn",L"\u00B1"},
            {L"middot",L"\u00B7"},{L"rarr",L"\u2192"},{L"larr",L"\u2190"},{L"harr",L"\u2194"},
            {L"uarr",L"\u2191"},{L"darr",L"\u2193"},{L"rArr",L"\u21D2"},{L"lArr",L"\u21D0"},{L"hArr",L"\u21D4"},
            {L"le",L"\u2264"},{L"ge",L"\u2265"},{L"ne",L"\u2260"},{L"asymp",L"\u2248"},{L"equiv",L"\u2261"},
            {L"infin",L"\u221E"},{L"radic",L"\u221A"},{L"sum",L"\u2211"},{L"int",L"\u222B"},{L"part",L"\u2202"},
            {L"alpha",L"\u03B1"},{L"beta",L"\u03B2"},{L"gamma",L"\u03B3"},{L"delta",L"\u03B4"},
            {L"theta",L"\u03B8"},{L"lambda",L"\u03BB"},{L"mu",L"\u03BC"},{L"pi",L"\u03C0"},
            {L"rho",L"\u03C1"},{L"sigma",L"\u03C3"},{L"tau",L"\u03C4"},{L"phi",L"\u03C6"},{L"omega",L"\u03C9"},
            {L"Delta",L"\u0394"},{L"Sigma",L"\u03A3"},{L"Omega",L"\u03A9"},{L"Pi",L"\u03A0"}
        };
        std::wstring out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ) {
            if (s[i] == L'&') {
                size_t semi = s.find(L';', i + 1);
                if (semi != std::wstring::npos && semi - i <= 12) {
                    std::wstring name = s.substr(i + 1, semi - i - 1);
                    if (!name.empty() && name[0] == L'#') {
                        unsigned int cp = 0;
                        bool ok = false;
                        if (name.size() > 2 && (name[1] == L'x' || name[1] == L'X')) {
                            for (size_t k = 2; k < name.size(); ++k) {
                                wchar_t c = name[k];
                                if (c >= L'0' && c <= L'9') { cp = (cp << 4) | (c - L'0'); ok = true; }
                                else if (c >= L'a' && c <= L'f') { cp = (cp << 4) | (10 + c - L'a'); ok = true; }
                                else if (c >= L'A' && c <= L'F') { cp = (cp << 4) | (10 + c - L'A'); ok = true; }
                                else { ok = false; break; }
                            }
                        } else if (name.size() > 1) {
                            for (size_t k = 1; k < name.size(); ++k) {
                                wchar_t c = name[k];
                                if (c >= L'0' && c <= L'9') { cp = cp * 10 + (c - L'0'); ok = true; }
                                else { ok = false; break; }
                            }
                        }
                        if (ok && cp >= 32 && cp <= 0xFFFF) {
                            out.push_back(static_cast<wchar_t>(cp));
                            i = semi + 1;
                            continue;
                        }
                    } else {
                        auto it = ent.find(name);
                        if (it != ent.end()) {
                            out += it->second;
                            i = semi + 1;
                            continue;
                        }
                    }
                }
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
                        if (looksLikeInlineMath(s, i, end)) {
                            std::wstring mathBody = AppConfig::trim(s.substr(i + 1, end - i - 1));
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
                    codeTxt = sanitizeForGdi(codeTxt, true);
                    pushSpanMerged(out, codeTxt, false, false, true, false, false, 0);
                    i = end + ticks;
                    continue;
                }
            }

            if (s[i] == L'<') {
                // Angle-bracket autolinks: <https://...> or <http://...>
                if (s.compare(i, 8, L"<http://") == 0 || s.compare(i, 9, L"<https://") == 0) {
                    size_t gt = s.find(L'>', i + 7);
                    if (gt != std::wstring::npos && gt > i + 8) {
                        std::wstring url = s.substr(i + 1, gt - i - 1);
                        if (url.find(L' ') == std::wstring::npos) {
                            pushSpanMerged(out, url, bold, italic, false, strike, true, script, url);
                            i = gt + 1;
                            continue;
                        }
                    }
                }
                auto matchTag = [&](const wchar_t* openTag, const wchar_t* closeTag,
                                    bool nb, bool ni, bool nc, bool nst, int ns,
                                    bool nu = false, bool nh = false, bool nkbd = false) -> bool {
                    size_t oLen = wcslen(openTag);
                    if (s.compare(i, oLen, openTag) != 0) return false;
                    size_t end = s.find(closeTag, i + oLen);
                    if (end == std::wstring::npos) return false;
                    std::wstring inner = s.substr(i + oLen, end - (i + oLen));
                    if (nc) pushSpanMerged(out, inner, false, false, true, false, false, 0);
                    else if (nkbd) pushSpanMerged(out, inner, true, false, false, false, false, 0, L"", false, false, true, true);
                    else if (nu || nh) {
                        std::vector<InlineSpan> tmp;
                        parseInlineImpl(inner, nb, ni, nst, ns, tmp);
                        for (auto& sp : tmp) {
                            pushSpanMerged(out, sp.text, sp.bold, sp.italic, sp.code, sp.strike, sp.link, sp.script,
                                           sp.url, sp.underline || nu, sp.highlight || nh, sp.kbd, sp.upright);
                        }
                    } else {
                        parseInlineImpl(inner, nb, ni, nst, ns, out);
                    }
                    i = end + wcslen(closeTag);
                    return true;
                };
                if (matchTag(L"<sub>", L"</sub>", bold, italic, false, strike, -1)) continue;
                if (matchTag(L"<sup>", L"</sup>", bold, italic, false, strike, 1)) continue;
                if (matchTag(L"<b>", L"</b>", true, italic, false, strike, script)) continue;
                if (matchTag(L"<strong>", L"</strong>", true, italic, false, strike, script)) continue;
                if (matchTag(L"<i>", L"</i>", bold, true, false, strike, script)) continue;
                if (matchTag(L"<em>", L"</em>", bold, true, false, strike, script)) continue;
                if (matchTag(L"<code>", L"</code>", false, false, true, false, 0)) continue;
                if (matchTag(L"<del>", L"</del>", bold, italic, false, true, script)) continue;
                if (matchTag(L"<s>", L"</s>", bold, italic, false, true, script)) continue;
                if (matchTag(L"<u>", L"</u>", bold, italic, false, strike, script, true, false, false)) continue;
                if (matchTag(L"<ins>", L"</ins>", bold, italic, false, strike, script, true, false, false)) continue;
                if (matchTag(L"<mark>", L"</mark>", bold, italic, false, strike, script, false, true, false)) continue;
                if (matchTag(L"<kbd>", L"</kbd>", true, false, false, false, 0, false, false, true)) continue;
                // Anchor tag <a href="...">label</a>
                if (s.compare(i, 3, L"<a ") == 0) {
                    size_t closeOpen = s.find(L'>', i + 3);
                    size_t closeA = (closeOpen != std::wstring::npos) ? s.find(L"</a>", closeOpen + 1) : std::wstring::npos;
                    if (closeA != std::wstring::npos) {
                        std::wstring attrs = s.substr(i + 3, closeOpen - i - 3);
                        std::wstring href;
                        size_t hp = attrs.find(L"href=");
                        if (hp != std::wstring::npos && hp + 6 < attrs.size()) {
                            wchar_t q = attrs[hp + 5];
                            if (q == L'"' || q == L'\'') {
                                size_t qe = attrs.find(q, hp + 6);
                                if (qe != std::wstring::npos) href = attrs.substr(hp + 6, qe - (hp + 6));
                            }
                        }
                        std::wstring lbl = s.substr(closeOpen + 1, closeA - (closeOpen + 1));
                        pushSpanMerged(out, lbl, bold, italic, false, strike, !href.empty(), script, href);
                        i = closeA + 4;
                        continue;
                    }
                }
                // Strip stray harmless HTML wrapper tags (<span>, </span>, <div...>, <p>, </p>, <center>, <font...>)
                if (i + 2 < n && (iswalpha(s[i + 1]) || (s[i + 1] == L'/' && iswalpha(s[i + 2])))) {
                    size_t gt = s.find(L'>', i + 1);
                    if (gt != std::wstring::npos && gt - i <= 64) {
                        std::wstring tagInner = s.substr(i + 1, gt - i - 1);
                        size_t ns = (!tagInner.empty() && tagInner[0] == L'/') ? 1 : 0;
                        size_t ne = ns;
                        while (ne < tagInner.size() && iswalnum(tagInner[ne])) ne++;
                        std::wstring tn = tagInner.substr(ns, ne - ns);
                        for (auto& ch : tn) ch = static_cast<wchar_t>(towlower(ch));
                        if (tn == L"span" || tn == L"div" || tn == L"p" || tn == L"center" ||
                            tn == L"font" || tn == L"small" || tn == L"big" || tn == L"section" ||
                            tn == L"article" || tn == L"header" || tn == L"footer" || tn == L"br") {
                            i = gt + 1;
                            continue;
                        }
                    }
                }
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

            if (i + 1 < n && s[i] == L'=' && s[i + 1] == L'=' && (i == 0 || s[i - 1] != L'=')) {
                size_t end = s.find(L"==", i + 2);
                if (end != std::wstring::npos && end > i + 2 && s[i + 2] != L' ') {
                    std::vector<InlineSpan> tmp;
                    parseInlineImpl(s.substr(i + 2, end - i - 2), bold, italic, strike, script, tmp);
                    for (auto& sp : tmp) {
                        pushSpanMerged(out, sp.text, sp.bold, sp.italic, sp.code, sp.strike, sp.link, sp.script,
                                       sp.url, sp.underline, true, sp.kbd, sp.upright);
                    }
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

            // Markdown Image ![alt](url) -> clean clickable link chip
            if (s[i] == L'!' && i + 1 < n && s[i + 1] == L'[') {
                size_t closeBr = s.find(L"](", i + 2);
                if (closeBr != std::wstring::npos) {
                    size_t closePar = s.find(L')', closeBr + 2);
                    if (closePar != std::wstring::npos) {
                        std::wstring alt = AppConfig::trim(s.substr(i + 2, closeBr - (i + 2)));
                        std::wstring url = AppConfig::trim(s.substr(closeBr + 2, closePar - (closeBr + 2)));
                        if (alt.empty()) alt = L"Image";
                        pushSpanMerged(out, L"[" + alt + L"]", bold, italic, false, strike, !url.empty(), script, url);
                        i = closePar + 1;
                        continue;
                    }
                }
            }

            // Inline Footnote reference [^1] -> superscript [1]
            if (s[i] == L'[' && i + 2 < n && s[i + 1] == L'^') {
                size_t closeBr = s.find(L']', i + 2);
                if (closeBr != std::wstring::npos && closeBr - (i + 2) <= 12) {
                    std::wstring fnId = s.substr(i + 2, closeBr - (i + 2));
                    if (fnId.find(L' ') == std::wstring::npos) {
                        pushSpanMerged(out, L"[" + fnId + L"]", false, false, false, false, false, 1, L"", false, false, false, true);
                        i = closeBr + 1;
                        continue;
                    }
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

            // Bare URL autolink: https://... or http://...
            if ((s.compare(i, 8, L"https://") == 0 || s.compare(i, 7, L"http://") == 0) &&
                (i == 0 || iswspace(s[i - 1]) || s[i - 1] == L'(' || s[i - 1] == L'[')) {
                size_t uEnd = i;
                while (uEnd < n && !iswspace(s[uEnd]) && s[uEnd] != L')' && s[uEnd] != L']' &&
                       s[uEnd] != L'<' && s[uEnd] != L'>' && s[uEnd] != L'"') {
                    uEnd++;
                }
                while (uEnd > i && (s[uEnd - 1] == L'.' || s[uEnd - 1] == L',' || s[uEnd - 1] == L';' || s[uEnd - 1] == L':')) {
                    uEnd--;
                }
                if (uEnd > i + 10) {
                    std::wstring url = s.substr(i, uEnd - i);
                    pushSpanMerged(out, url, bold, italic, false, strike, true, script, url);
                    i = uEnd;
                    continue;
                }
            }

            wchar_t scAscii = 0;
            int scDir = 0;
            if (decodeUnicodeScriptChar(s[i], scAscii, scDir)) {
                pushSpanMerged(out, std::wstring(1, scAscii), bold, italic, false, strike, false, scDir);
                i++;
            } else {
                pushSpanMerged(out, std::wstring(1, s[i++]), bold, italic, false, strike, false, script);
            }
        }
    }

    inline std::vector<InlineSpan> parseInline(const std::wstring& raw) {
        std::wstring dec = sanitizeForGdi(decodeBasicHtmlEntities(raw), false);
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
                out.push_back(sanitizeForGdi(line, true));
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
            seg.italic = style.upright ? false : (style.italic || forceItalic);
            seg.code = style.code;
            seg.strike = style.strike;
            seg.link = style.link;
            seg.script = style.script;
            seg.url = style.url;
            seg.underline = style.underline;
            seg.highlight = style.highlight;
            seg.kbd = style.kbd;
            seg.upright = style.upright;

            HFONT f = overrideFont ? overrideFont : fonts.pickFont(seg, headingLevel, forceBold);
            float pad = seg.code ? 8.0f : (seg.kbd ? 10.0f : 0.0f);
            float tw = measureFastW(hdc, f, token, &fonts) + pad;

            bool allSpaces = (token.find_first_not_of(L' ') == std::wstring::npos);
            if (allSpaces && curX <= 0.1f && !lines.empty()) return;

            if (curX > 0.1f && curX + tw > maxW && !allSpaces && seg.script == 0) {
                pushNewLine();
            }

            if (tw > maxW && token.size() > 1 && !allSpaces) {
                std::wstring chunk;
                for (size_t k = 0; k < token.size(); ++k) {
                    std::wstring nextChunk = chunk + token[k];
                    float nw = measureFastW(hdc, f, nextChunk, &fonts) + pad;
                    if (!chunk.empty() && curX + nw > maxW) {
                        LayoutSeg sPart = seg;
                        sPart.text = chunk;
                        sPart.x = curX;
                        sPart.w = measureFastW(hdc, f, chunk, &fonts) + pad;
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
                    sPart.w = measureFastW(hdc, f, chunk, &fonts) + pad;
                    curX += sPart.w;
                    curLine.segs.push_back(std::move(sPart));
                }
                return;
            }

            if (!seg.code && !seg.kbd && !curLine.segs.empty()) {
                auto& prev = curLine.segs.back();
                if (!prev.code && !prev.kbd && prev.bold == seg.bold && prev.italic == seg.italic &&
                    prev.strike == seg.strike && prev.link == seg.link &&
                    prev.script == seg.script && prev.url == seg.url &&
                    prev.underline == seg.underline && prev.highlight == seg.highlight &&
                    prev.upright == seg.upright) {
                    prev.text += seg.text;
                    prev.w = measureFastW(hdc, f, prev.text, &fonts);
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
            if (sp.code || sp.kbd || sp.script != 0) {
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


    inline bool isHexColorCode(const std::wstring& s, COLORREF& outCol) {
        if (s.size() != 7 || s[0] != L'#') return false;
        unsigned int rgb = 0;
        for (size_t i = 1; i < 7; ++i) {
            wchar_t c = s[i];
            unsigned int d = 0;
            if (c >= L'0' && c <= L'9') d = c - L'0';
            else if (c >= L'a' && c <= L'f') d = 10 + (c - L'a');
            else if (c >= L'A' && c <= L'F') d = 10 + (c - L'A');
            else return false;
            rgb = (rgb << 4) | d;
        }
        outCol = RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
        return true;
    }

    inline bool isSyntaxKeyword(const std::wstring& w) {
        static const std::unordered_map<std::wstring, int> kw = {
            {L"if",1},{L"else",1},{L"elif",1},{L"for",1},{L"while",1},{L"do",1},{L"switch",1},{L"case",1},{L"default",1},
            {L"break",1},{L"continue",1},{L"return",1},{L"yield",1},{L"try",1},{L"catch",1},{L"except",1},{L"finally",1},
            {L"throw",1},{L"raise",1},{L"with",1},{L"as",1},{L"pass",1},{L"in",1},{L"is",1},{L"not",1},{L"and",1},{L"or",1},
            {L"def",1},{L"class",1},{L"struct",1},{L"enum",1},{L"union",1},{L"namespace",1},{L"template",1},{L"typename",1},
            {L"public",1},{L"private",1},{L"protected",1},{L"virtual",1},{L"override",1},{L"static",1},{L"const",1},
            {L"constexpr",1},{L"inline",1},{L"extern",1},{L"auto",1},{L"void",1},{L"int",1},{L"float",1},{L"double",1},
            {L"bool",1},{L"char",1},{L"wchar_t",1},{L"size_t",1},{L"uint8_t",1},{L"uint32_t",1},{L"int64_t",1},
            {L"true",1},{L"false",1},{L"True",1},{L"False",1},{L"None",1},{L"null",1},{L"nullptr",1},{L"undefined",1},
            {L"let",1},{L"var",1},{L"function",1},{L"async",1},{L"await",1},{L"export",1},{L"import",1},{L"from",1},
            {L"new",1},{L"delete",1},{L"this",1},{L"self",1},{L"super",1},{L"fn",1},{L"mut",1},{L"pub",1},{L"impl",1},
            {L"trait",1},{L"match",1},{L"func",1},{L"package",1},{L"defer",1},{L"go",1},{L"select",1},{L"SELECT",1},
            {L"FROM",1},{L"WHERE",1},{L"INSERT",1},{L"UPDATE",1},{L"DELETE",1},{L"JOIN",1},{L"CREATE",1},{L"TABLE",1},
            {L"GROUP",1},{L"ORDER",1},{L"BY",1},{L"LIMIT",1},{L"VALUES",1},{L"INTO",1},{L"SET",1},{L"USING",1},{L"using",1}
        };
        return kw.find(w) != kw.end();
    }

    inline std::vector<LayoutSeg> tokenizeCodeLine(HDC hdc, const GdiFontSet& fonts,
                                                   const std::wstring& line, const std::wstring& langLow,
                                                   int& outDiffKind) {
        outDiffKind = 0;
        std::vector<LayoutSeg> segs;
        if (line.empty()) return segs;

        if (langLow == L"diff" || langLow == L"patch") {
            int role = 0;
            if (line.rfind(L"@@", 0) == 0) { role = 8; outDiffKind = 3; }
            else if (line[0] == L'+' && line.rfind(L"+++", 0) != 0) { role = 6; outDiffKind = 1; }
            else if (line[0] == L'-' && line.rfind(L"---", 0) != 0) { role = 7; outDiffKind = 2; }
            LayoutSeg sg;
            sg.text = line; sg.x = 0.0f; sg.w = measureFastW(hdc, fonts.code, line, &fonts);
            sg.code = true; sg.syntax_role = role;
            segs.push_back(std::move(sg));
            return segs;
        }

        bool hashComment = (langLow == L"py" || langLow == L"python" || langLow == L"bash" || langLow == L"sh" ||
                            langLow == L"shell" || langLow == L"yaml" || langLow == L"yml" || langLow == L"toml" ||
                            langLow == L"powershell" || langLow == L"ps1" || langLow == L"cmake" || langLow == L"r");
        bool dashComment = (langLow == L"sql" || langLow == L"lua" || langLow == L"haskell");
        bool isJson = (langLow == L"json" || langLow == L"jsonc");

        float curX = 0.0f;
        auto pushTok = [&](const std::wstring& txt, int role) {
            if (txt.empty()) return;
            if (!segs.empty() && segs.back().syntax_role == role) {
                segs.back().text += txt;
                segs.back().w = measureFastW(hdc, fonts.code, segs.back().text, &fonts);
                curX = segs.back().x + segs.back().w;
                return;
            }
            LayoutSeg sg;
            sg.text = txt; sg.x = curX; sg.w = measureFastW(hdc, fonts.code, txt, &fonts);
            sg.code = true; sg.syntax_role = role;
            curX += sg.w;
            segs.push_back(std::move(sg));
        };

        size_t i = 0, n = line.size();
        while (i < n) {
            wchar_t c = line[i];
            // Single-line comments
            if ((c == L'/' && i + 1 < n && line[i + 1] == L'/') ||
                (dashComment && c == L'-' && i + 1 < n && line[i + 1] == L'-') ||
                (hashComment && c == L'#')) {
                pushTok(line.substr(i), 3);
                break;
            }
            // Inline block comment /* ... */
            if (c == L'/' && i + 1 < n && line[i + 1] == L'*') {
                size_t endC = line.find(L"*/", i + 2);
                if (endC == std::wstring::npos) { pushTok(line.substr(i), 3); break; }
                pushTok(line.substr(i, endC + 2 - i), 3);
                i = endC + 2;
                continue;
            }
            // Preprocessor / decorator (#include, @decorator)
            if ((c == L'#' && !hashComment && i == line.find_first_not_of(L' ')) ||
                (c == L'@' && i + 1 < n && iswalpha(line[i + 1]))) {
                size_t st = i++;
                while (i < n && (iswalnum(line[i]) || line[i] == L'_')) i++;
                pushTok(line.substr(st, i - st), 5);
                continue;
            }
            // Strings
            if (c == L'"' || c == L'\'' || c == L'`') {
                wchar_t q = c;
                size_t st = i++;
                while (i < n) {
                    if (line[i] == L'\\' && i + 1 < n) { i += 2; continue; }
                    if (line[i] == q) { i++; break; }
                    i++;
                }
                int sRole = 2;
                if (isJson) {
                    size_t pk = i;
                    while (pk < n && line[pk] == L' ') pk++;
                    if (pk < n && line[pk] == L':') sRole = 5; // JSON key in cyan/accent
                }
                pushTok(line.substr(st, i - st), sRole);
                continue;
            }
            // Numbers
            if (iswdigit(c) && (i == 0 || (!iswalnum(line[i - 1]) && line[i - 1] != L'_'))) {
                size_t st = i++;
                while (i < n && (iswalnum(line[i]) || line[i] == L'.' || line[i] == L'_')) i++;
                pushTok(line.substr(st, i - st), 4);
                continue;
            }
            // Identifiers / Keywords
            if (iswalpha(c) || c == L'_') {
                size_t st = i++;
                while (i < n && (iswalnum(line[i]) || line[i] == L'_')) i++;
                std::wstring word = line.substr(st, i - st);
                pushTok(word, isSyntaxKeyword(word) ? 1 : 0);
                continue;
            }
            pushTok(std::wstring(1, c), 0);
            i++;
        }
        return segs;
    }

    inline std::vector<int> parseTableAlignments(const std::wstring& sepLine) {
        std::vector<int> aligns;
        auto cols = splitTableRow(sepLine);
        for (const auto& c : cols) {
            std::wstring t = AppConfig::trim(c);
            bool l = (!t.empty() && t.front() == L':');
            bool r = (!t.empty() && t.back() == L':');
            if (l && r) aligns.push_back(1);
            else if (r) aligns.push_back(2);
            else aligns.push_back(0);
        }
        return aligns;
    }

    // ==================== NATIVE MERMAID FLOWCHART & SEQUENCE DIAGRAM ENGINE ====================
    inline bool parseAndLayoutMermaid(HDC hdc, const GdiFontSet& fonts,
                                      const std::vector<std::wstring>& rawLines,
                                      float maxW, DiagramLayout& outDiag, float& outH) {
        outDiag = DiagramLayout{};
        outH = 0.0f;
        if (rawLines.empty()) return false;

        std::wstring firstNonEmpty;
        size_t startIdx = 0;
        for (size_t i = 0; i < rawLines.size(); ++i) {
            std::wstring t = AppConfig::trim(rawLines[i]);
            if (!t.empty() && t.rfind(L"%%", 0) != 0) { firstNonEmpty = t; startIdx = i + 1; break; }
        }
        if (firstNonEmpty.empty()) return false;

        std::wstring headLow = firstNonEmpty;
        for (auto& c : headLow) c = static_cast<wchar_t>(towlower(c));

        bool isSeq = (headLow.rfind(L"sequencediagram", 0) == 0);
        bool isFlow = (headLow.rfind(L"flowchart", 0) == 0 || headLow.rfind(L"graph", 0) == 0 ||
                       headLow.rfind(L"statediagram", 0) == 0);
        if (!isSeq && !isFlow) return false;

        outDiag.is_sequence = isSeq;
        outDiag.horizontal = (!isSeq && (headLow.find(L" lr") != std::wstring::npos || headLow.find(L" rl") != std::wstring::npos));

        std::unordered_map<std::wstring, int> idMap;
        auto getOrCreateNode = [&](const std::wstring& rawSpec) -> int {
            std::wstring t = AppConfig::trim(rawSpec);
            while (!t.empty() && t.back() == L';') t.pop_back();
            t = AppConfig::trim(t);
            if (t.empty()) return -1;

            std::wstring id = t, lbl = t;
            int shape = 0;
            size_t br = t.find_first_of(L"[({");
            if (br != std::wstring::npos && br > 0) {
                id = AppConfig::trim(t.substr(0, br));
                std::wstring rest = t.substr(br);
                if (rest.size() >= 4 && rest.rfind(L"([", 0) == 0 && rest.substr(rest.size() - 2) == L"])") {
                    shape = 1; lbl = rest.substr(2, rest.size() - 4);
                } else if (rest.size() >= 4 && rest.rfind(L"((", 0) == 0 && rest.substr(rest.size() - 2) == L"))") {
                    shape = 3; lbl = rest.substr(2, rest.size() - 4);
                } else if (rest.size() >= 2 && rest.front() == L'{' && rest.back() == L'}') {
                    shape = 2; lbl = rest.substr(1, rest.size() - 2);
                } else if (rest.size() >= 2 && rest.front() == L'(' && rest.back() == L')') {
                    shape = 1; lbl = rest.substr(1, rest.size() - 2);
                } else if (rest.size() >= 2 && rest.front() == L'[' && rest.back() == L']') {
                    shape = 0; lbl = rest.substr(1, rest.size() - 2);
                }
                lbl = AppConfig::trim(lbl);
                if (lbl.size() >= 2 && ((lbl.front() == L'"' && lbl.back() == L'"') || (lbl.front() == L'\'' && lbl.back() == L'\''))) {
                    lbl = lbl.substr(1, lbl.size() - 2);
                }
            }
            if (id.empty()) return -1;
            auto it = idMap.find(id);
            if (it != idMap.end()) {
                if (lbl != id && outDiag.nodes[it->second].label == id) {
                    outDiag.nodes[it->second].label = lbl;
                    outDiag.nodes[it->second].shape = shape;
                }
                return it->second;
            }
            int idx = static_cast<int>(outDiag.nodes.size());
            idMap[id] = idx;
            outDiag.nodes.push_back({ id, lbl, shape, 0, 0, 0, 0, 80.0f, 30.0f });
            return idx;
        };

        if (isSeq) {
            for (size_t i = startIdx; i < rawLines.size(); ++i) {
                std::wstring ln = AppConfig::trim(rawLines[i]);
                if (ln.empty() || ln.rfind(L"%%", 0) == 0) continue;
                std::wstring low = ln; for (auto& c : low) c = static_cast<wchar_t>(towlower(c));
                if (low.rfind(L"participant ", 0) == 0 || low.rfind(L"actor ", 0) == 0) {
                    size_t sp = ln.find(L' ');
                    std::wstring rest = AppConfig::trim(ln.substr(sp + 1));
                    size_t asPos = rest.find(L" as ");
                    if (asPos != std::wstring::npos) {
                        std::wstring id = AppConfig::trim(rest.substr(0, asPos));
                        std::wstring lbl = AppConfig::trim(rest.substr(asPos + 4));
                        int idx = getOrCreateNode(id);
                        if (idx >= 0) outDiag.nodes[idx].label = lbl;
                    } else {
                        getOrCreateNode(rest);
                    }
                    continue;
                }
                static const wchar_t* seqArrows[] = { L"-->>", L"->>", L"-->", L"->", L"-x", L"--x" };
                for (const wchar_t* arr : seqArrows) {
                    size_t ap = ln.find(arr);
                    if (ap != std::wstring::npos) {
                        std::wstring lhs = AppConfig::trim(ln.substr(0, ap));
                        std::wstring rhsAll = AppConfig::trim(ln.substr(ap + wcslen(arr)));
                        std::wstring rhs = rhsAll, msg;
                        size_t colon = rhsAll.find(L':');
                        if (colon != std::wstring::npos) {
                            rhs = AppConfig::trim(rhsAll.substr(0, colon));
                            msg = AppConfig::trim(rhsAll.substr(colon + 1));
                        }
                        int a = getOrCreateNode(lhs);
                        int b = getOrCreateNode(rhs);
                        if (a >= 0 && b >= 0) {
                            bool dashed = (arr[0] == L'-' && arr[1] == L'-');
                            outDiag.edges.push_back({ a, b, msg, dashed, false });
                        }
                        break;
                    }
                }
            }
            if (outDiag.nodes.empty() || outDiag.edges.empty()) return false;

            size_t nActors = outDiag.nodes.size();
            float usableW = std::max(180.0f, maxW - 24.0f);
            float colW = usableW / static_cast<float>(nActors);
            for (size_t i = 0; i < nActors; ++i) {
                auto& nd = outDiag.nodes[i];
                float tw = measureFastW(hdc, fonts.smallBold, nd.label, &fonts) + 18.0f;
                nd.w = std::clamp(tw, 56.0f, std::max(60.0f, colW - 8.0f));
                nd.h = 26.0f;
                nd.x = 12.0f + colW * (static_cast<float>(i) + 0.5f) - nd.w * 0.5f;
                nd.y = 34.0f;
            }
            outH = 34.0f + 26.0f + 18.0f + static_cast<float>(outDiag.edges.size()) * 32.0f + 16.0f;
            return true;
        }

        // Flowchart / Graph / State parser
        for (size_t i = startIdx; i < rawLines.size(); ++i) {
            std::wstring ln = AppConfig::trim(rawLines[i]);
            if (ln.empty() || ln.rfind(L"%%", 0) == 0) continue;
            std::wstring low = ln; for (auto& c : low) c = static_cast<wchar_t>(towlower(c));
            if (low.rfind(L"subgraph", 0) == 0 || low == L"end" || low.rfind(L"style ", 0) == 0 ||
                low.rfind(L"classdef ", 0) == 0 || low.rfind(L"class ", 0) == 0 || low.rfind(L"linkstyle ", 0) == 0) {
                continue;
            }

            // Support chained edges A --> B --> C and labeled edges A -->|Yes| B or A -- Yes --> B
            size_t cursor = 0;
            int prevNode = -1;
            while (cursor < ln.size()) {
                size_t bestPos = std::wstring::npos;
                size_t bestLen = 0;
                bool dashed = false, thick = false;
                std::wstring edgeLbl;

                auto tryArrow = [&](const wchar_t* tok, bool d, bool th) {
                    size_t p = ln.find(tok, cursor);
                    if (p != std::wstring::npos && p < bestPos) {
                        bestPos = p; bestLen = wcslen(tok); dashed = d; thick = th;
                    }
                };
                tryArrow(L"-.->", true, false);
                tryArrow(L"==>", false, true);
                tryArrow(L"-->", false, false);
                tryArrow(L"---", false, false);
                tryArrow(L"->", false, false);

                if (bestPos == std::wstring::npos) {
                    if (prevNode < 0) getOrCreateNode(ln.substr(cursor));
                    break;
                }

                std::wstring leftPart = AppConfig::trim(ln.substr(cursor, bestPos - cursor));
                // Check for "A -- label --> B" syntax
                if (!dashed && !thick) {
                    size_t dPos = leftPart.rfind(L" -- ");
                    if (dPos != std::wstring::npos) {
                        edgeLbl = AppConfig::trim(leftPart.substr(dPos + 4));
                        leftPart = AppConfig::trim(leftPart.substr(0, dPos));
                    }
                }
                int fromIdx = (prevNode >= 0 && leftPart.empty()) ? prevNode : getOrCreateNode(leftPart);
                cursor = bestPos + bestLen;
                while (cursor < ln.size() && ln[cursor] == L' ') cursor++;

                // Check for -->|label| syntax
                if (cursor < ln.size() && ln[cursor] == L'|') {
                    size_t endPipe = ln.find(L'|', cursor + 1);
                    if (endPipe != std::wstring::npos) {
                        edgeLbl = AppConfig::trim(ln.substr(cursor + 1, endPipe - cursor - 1));
                        cursor = endPipe + 1;
                        while (cursor < ln.size() && ln[cursor] == L' ') cursor++;
                    }
                }

                // Find next arrow for chaining
                size_t nextArr = std::wstring::npos;
                for (const wchar_t* tok : { L"-.->", L"==>", L"-->", L"---", L"->" }) {
                    size_t p = ln.find(tok, cursor);
                    if (p != std::wstring::npos && p < nextArr) nextArr = p;
                }
                std::wstring rightPart = AppConfig::trim(nextArr == std::wstring::npos
                    ? ln.substr(cursor) : ln.substr(cursor, nextArr - cursor));
                int toIdx = getOrCreateNode(rightPart);
                if (fromIdx >= 0 && toIdx >= 0) {
                    outDiag.edges.push_back({ fromIdx, toIdx, edgeLbl, dashed, thick });
                    prevNode = toIdx;
                }
                if (nextArr == std::wstring::npos) break;
                cursor = nextArr;
            }
        }

        if (outDiag.nodes.size() < 2 || outDiag.edges.empty() || outDiag.nodes.size() > 24) return false;

        // Topological layering (BFS longest-path with cycle guard)
        int nNodes = static_cast<int>(outDiag.nodes.size());
        std::vector<int> indeg(nNodes, 0);
        for (const auto& e : outDiag.edges) {
            if (e.from != e.to) indeg[e.to]++;
        }
        std::vector<int> layer(nNodes, 0);
        for (int iter = 0; iter < nNodes; ++iter) {
            bool changed = false;
            for (const auto& e : outDiag.edges) {
                if (e.from != e.to && layer[e.to] < layer[e.from] + 1 && layer[e.from] + 1 < nNodes) {
                    layer[e.to] = layer[e.from] + 1;
                    changed = true;
                }
            }
            if (!changed) break;
        }
        int maxLayer = 0;
        for (int i = 0; i < nNodes; ++i) {
            outDiag.nodes[i].layer = layer[i];
            maxLayer = std::max(maxLayer, layer[i]);
        }

        std::vector<std::vector<int>> buckets(maxLayer + 1);
        for (int i = 0; i < nNodes; ++i) buckets[layer[i]].push_back(i);

        // If horizontal diagram is too wide for palette width, switch cleanly to vertical TD layout
        float usableW = std::max(180.0f, maxW - 28.0f);
        if (outDiag.horizontal && (maxLayer + 1) * 115.0f > usableW) {
            outDiag.horizontal = false;
        }

        for (auto& nd : outDiag.nodes) {
            float tw = measureFastW(hdc, fonts.smallBold, nd.label, &fonts) + (nd.shape == 2 ? 32.0f : 22.0f);
            nd.w = std::clamp(tw, 68.0f, std::min(190.0f, usableW - 12.0f));
            nd.h = (nd.shape == 2) ? 38.0f : 30.0f;
        }

        if (outDiag.horizontal) {
            float colGap = 28.0f;
            std::vector<float> colW(maxLayer + 1, 70.0f);
            float totalW = 0.0f;
            for (int l = 0; l <= maxLayer; ++l) {
                for (int idx : buckets[l]) colW[l] = std::max(colW[l], outDiag.nodes[idx].w);
                totalW += colW[l] + (l > 0 ? colGap : 0.0f);
            }
            float startX = std::max(14.0f, (maxW - totalW) * 0.5f);
            float curX = startX;
            float maxColH = 0.0f;
            for (int l = 0; l <= maxLayer; ++l) {
                float curY = 38.0f;
                for (int idx : buckets[l]) {
                    auto& nd = outDiag.nodes[idx];
                    nd.x = curX + (colW[l] - nd.w) * 0.5f;
                    nd.y = curY;
                    curY += nd.h + 18.0f;
                }
                maxColH = std::max(maxColH, curY);
                curX += colW[l] + colGap;
            }
            outH = std::max(96.0f, maxColH + 8.0f);
        } else {
            float curY = 38.0f;
            float rowGap = 32.0f;
            for (int l = 0; l <= maxLayer; ++l) {
                const auto& b = buckets[l];
                if (b.empty()) continue;
                float sumW = 0.0f, maxNH = 30.0f;
                for (size_t k = 0; k < b.size(); ++k) {
                    sumW += outDiag.nodes[b[k]].w + (k > 0 ? 18.0f : 0.0f);
                    maxNH = std::max(maxNH, outDiag.nodes[b[k]].h);
                }
                if (sumW > usableW && b.size() > 1) {
                    float eachW = std::max(64.0f, (usableW - 14.0f * (float)(b.size() - 1)) / (float)b.size());
                    sumW = 0.0f;
                    for (size_t k = 0; k < b.size(); ++k) {
                        outDiag.nodes[b[k]].w = std::min(outDiag.nodes[b[k]].w, eachW);
                        sumW += outDiag.nodes[b[k]].w + (k > 0 ? 14.0f : 0.0f);
                    }
                }
                float x = std::max(14.0f, (maxW - sumW) * 0.5f);
                for (int idx : b) {
                    auto& nd = outDiag.nodes[idx];
                    nd.x = x;
                    nd.y = curY + (maxNH - nd.h) * 0.5f;
                    x += nd.w + 16.0f;
                }
                curY += maxNH + rowGap;
            }
            outH = std::max(96.0f, curY - 12.0f);
        }
        return true;
    }

    inline std::vector<LayoutLine> wrapPlainCodeLines(
        HDC hdc,
        const GdiFontSet& fonts,
        const std::vector<std::wstring>& rawLines,
        float maxW,
        const std::wstring& lang = L"") {

        std::wstring langLow = AppConfig::trim(lang);
        for (auto& c : langLow) c = static_cast<wchar_t>(towlower(c));

        float lineH = std::max(11.0f, fonts.baseSize - 1.0f) * 1.48f;
        std::vector<LayoutLine> out;
        float yOff = 0.0f;

        auto emitLine = [&](const std::wstring& txt) {
            LayoutLine ln;
            ln.y = yOff;
            ln.h = lineH;
            if (!txt.empty()) {
                ln.segs = tokenizeCodeLine(hdc, fonts, txt, langLow, ln.diff_kind);
            }
            out.push_back(std::move(ln));
            yOff += lineH;
        };

        for (const auto& raw : rawLines) {
            std::wstring expanded;
            expanded.reserve(raw.size() + 8);
            for (wchar_t c : raw) {
                if (c == L'\t') expanded += L"    ";
                else if (c != L'\r') expanded.push_back(c);
            }
            if (expanded.empty() || measureFastW(hdc, fonts.code, expanded, &fonts) <= maxW) {
                emitLine(expanded);
                continue;
            }

            std::wstring cur;
            for (size_t i = 0; i < expanded.size(); ++i) {
                cur.push_back(expanded[i]);
                if (cur.size() > 1 && measureFastW(hdc, fonts.code, cur, &fonts) > maxW) {
                    wchar_t lastC = cur.back();
                    cur.pop_back();
                    emitLine(cur);
                    cur.assign(1, lastC);
                }
            }
            emitLine(cur);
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
                seg.w = measureFastW(hdc, f, seg.text, &fonts);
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

                if (cmd == L"boxed") {
                    flushPlainChunk(pos);
                    pos = ce;
                    std::wstring inner = readLatexGroup(line, pos);
                    chunkStart = pos;

                    std::vector<InlineSpan> boxSp;
                    parseLatexSpans(inner, true, false, 0, boxSp);
                    MathElem el;
                    el.kind = MathElemKind::Boxed;
                    el.base_w = layoutSpansLinear(boxSp, el.segs);
                    el.w = el.base_w + 18.0f;
                    allElems.push_back(std::move(el));
                    elemPlains.push_back(spansToPlain(boxSp));
                    continue;
                }

                if (cmd == L"sqrt") {
                    flushPlainChunk(pos);
                    pos = ce;
                    std::wstring rootIdx = readLatexOptBracket(line, pos);
                    std::wstring radStr = readLatexGroup(line, pos);
                    chunkStart = pos;

                    std::vector<InlineSpan> radSp;
                    parseLatexSpans(radStr, false, false, 0, radSp);
                    MathElem el;
                    el.kind = MathElemKind::Sqrt;
                    el.base_w = layoutSpansLinear(radSp, el.segs);
                    if (!rootIdx.empty()) {
                        std::vector<InlineSpan> idxSp;
                        parseLatexSpans(rootIdx, false, false, 1, idxSp, true);
                        el.num_w = layoutSpansLinear(idxSp, el.num_segs);
                    }
                    float hookW = std::max(13.0f, el.num_w + 8.0f);
                    el.w = hookW + el.base_w + 6.0f;
                    allElems.push_back(std::move(el));
                    elemPlains.push_back(L"\u221A(" + spansToPlain(radSp) + L")");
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
                    baseSeg.w = measureFastW(hdc, fonts.mathOp, opSym, &fonts);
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
        float tagReserve = pml.eq_tag.empty() ? 0.0f : (measureFastW(hdc, fonts.smallReg, pml.eq_tag, &fonts) + 18.0f);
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
            float padBefore = (el.kind == MathElemKind::Frac || el.kind == MathElemKind::Binom || el.kind == MathElemKind::Boxed || el.kind == MathElemKind::Sqrt) ? 3.0f : 0.0f;
            float padAfter  = (el.kind == MathElemKind::Frac || el.kind == MathElemKind::Binom || el.kind == MathElemKind::Boxed || el.kind == MathElemKind::Sqrt) ? 3.0f : 0.0f;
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
                    measureCharCumulativeX(hdc, f, seg.text, dx, &fonts);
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
                        if (tr.rfind(L"<details", 0) == 0 || tr == L"<hr>" || tr == L"<hr/>" || tr == L"<hr />") return true;
                        if (tr.rfind(L"[^", 0) == 0 && tr.find(L"]:") != std::wstring::npos) return true;
                        if (tr.size() >= 2 && tr[0] == L':' && (tr[1] == L' ' || tr[1] == L'\t')) return true;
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

                            std::wstring langLow = lang;
                            for (auto& ch : langLow) ch = static_cast<wchar_t>(towlower(ch));
                            if (langLow == L"mermaid") {
                                DiagramLayout diag;
                                float diagH = 0.0f;
                                if (parseAndLayoutMermaid(hdc, fonts, codeLines, width, diag, diagH)) {
                                    LayoutBlock blk;
                                    blk.kind = BlockKind::DiagramBlock;
                                    blk.y = curY;
                                    blk.h = diagH;
                                    blk.label = diag.is_sequence ? L"sequence" : L"diagram";
                                    blk.raw_code = std::move(joinedCode);
                                    blk.diagram = std::move(diag);
                                    curY += blk.h + 10.0f;
                                    blocks.push_back(std::move(blk));
                                    continue;
                                }
                            }

                            LayoutBlock blk;
                            blk.kind = BlockKind::CodeBlock;
                            blk.y = curY;
                            blk.label = lang;
                            blk.raw_code = std::move(joinedCode);
                            blk.lines = wrapPlainCodeLines(hdc, fonts, codeLines, std::max(80.0f, width - 28.0f), lang);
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

                        // 2b. HTML <details><summary>...</summary>...</details> Disclosure Card
                        if (trimmed.rfind(L"<details", 0) == 0) {
                            std::wstring summaryTxt = L"Details";
                            std::vector<std::wstring> detLines;
                            std::wstring first = trimmed;
                            size_t gt = first.find(L'>');
                            if (gt != std::wstring::npos && gt + 1 < first.size()) {
                                first = AppConfig::trim(first.substr(gt + 1));
                                if (!first.empty()) detLines.push_back(first);
                            }
                            i++;
                            while (i < rawLines.size()) {
                                std::wstring rt = AppConfig::trim(rawLines[i]);
                                size_t endD = rt.find(L"</details>");
                                if (endD != std::wstring::npos) {
                                    std::wstring bef = AppConfig::trim(rt.substr(0, endD));
                                    if (!bef.empty()) detLines.push_back(bef);
                                    i++;
                                    break;
                                }
                                detLines.push_back(rt);
                                i++;
                            }
                            std::vector<std::wstring> bodyLns;
                            for (const auto& dl : detLines) {
                                size_t s1 = dl.find(L"<summary>");
                                size_t s2 = dl.find(L"</summary>");
                                if (s1 != std::wstring::npos && s2 != std::wstring::npos && s2 > s1 + 9) {
                                    summaryTxt = AppConfig::trim(dl.substr(s1 + 9, s2 - (s1 + 9)));
                                    std::wstring restAfter = AppConfig::trim(dl.substr(s2 + 10));
                                    if (!restAfter.empty()) bodyLns.push_back(restAfter);
                                } else if (!dl.empty()) {
                                    bodyLns.push_back(dl);
                                }
                            }
                            LayoutBlock blk;
                            blk.kind = BlockKind::DetailsBlock;
                            blk.y = curY;
                            blk.label = summaryTxt;
                            blk.indent = 12.0f;
                            float bYOff = 0.0f;
                            for (const auto& bl : bodyLns) {
                                auto wrapped = wrapRichSpans(hdc, fonts, parseInline(bl), std::max(80.0f, width - 28.0f), 0, false, false, nullptr, 0.0f, spMult);
                                for (auto& ln : wrapped) { ln.y = bYOff; bYOff += ln.h; blk.lines.push_back(std::move(ln)); }
                            }
                            blk.h = 30.0f + std::max(fonts.baseSize * spMult, bYOff) + 10.0f;
                            indexLinesForSelection(hdc, blk.lines, 14.0f, blk.y + 30.0f, 0, false);
                            curY += blk.h + 8.0f;
                            blocks.push_back(std::move(blk));
                            continue;
                        }

                        // 3. Markdown Table
                        if (line.find(L'|') != std::wstring::npos &&
                            i + 1 < rawLines.size() && isTableSeparator(rawLines[i + 1])) {
                            std::vector<int> tblAligns = parseTableAlignments(rawLines[i + 1]);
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
                                blk.col_aligns = tblAligns;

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
                                                    maxWordW = std::max(maxWordW, measureFastW(hdc, fonts.bold, visTxt.substr(ws, wi - ws), &fonts));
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

                        // 4. Horizontal Rule (---, ***, ___, <hr>)
                        if (isHorizontalRule(line) || trimmed == L"<hr>" || trimmed == L"<hr/>" || trimmed == L"<hr />") {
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

                        // 5b. Setext Headings (Title\n=== or Subtitle\n---)
                        if (i + 1 < rawLines.size()) {
                            std::wstring nxtT = AppConfig::trim(rawLines[i + 1]);
                            bool isEq = (nxtT.size() >= 3 && nxtT.find_first_not_of(L'=') == std::wstring::npos);
                            bool isDash = (nxtT.size() >= 3 && nxtT.find_first_not_of(L'-') == std::wstring::npos && trimmed.find(L'|') == std::wstring::npos);
                            if (isEq || isDash) {
                                int lvl = isEq ? 1 : 2;
                                if (curY > 8.0f) curY += 8.0f;
                                LayoutBlock blk;
                                blk.kind = BlockKind::Heading;
                                blk.level = lvl;
                                blk.y = curY;
                                blk.lines = wrapRichSpans(hdc, fonts, parseInline(trimmed), width, lvl, true, false, nullptr, 0.0f, spMult);
                                float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                                blk.h = textH + (lvl == 1 ? 6.0f : 3.0f);
                                indexLinesForSelection(hdc, blk.lines, 0.0f, blk.y, lvl, true);
                                curY += blk.h + 4.0f;
                                blocks.push_back(std::move(blk));
                                i += 2;
                                continue;
                            }
                        }

                        // 5c. Footnote Definition ([^1]: footnote text)
                        if (trimmed.rfind(L"[^", 0) == 0) {
                            size_t fnEnd = trimmed.find(L"]:");
                            if (fnEnd != std::wstring::npos && fnEnd > 2 && fnEnd <= 16) {
                                std::wstring fnId = trimmed.substr(2, fnEnd - 2);
                                std::wstring fnBody = AppConfig::trim(trimmed.substr(fnEnd + 2));
                                LayoutBlock blk;
                                blk.kind = BlockKind::FootnoteItem;
                                blk.y = curY;
                                blk.label = L"[" + fnId + L"]";
                                blk.indent = std::max(24.0f, measureFastW(hdc, fonts.smallBold, blk.label, &fonts) + 8.0f);
                                blk.lines = wrapRichSpans(hdc, fonts, parseInline(fnBody),
                                    std::max(80.0f, width - blk.indent), 0, false, false, fonts.smallReg,
                                    std::max(10.5f, fonts.baseSize - 2.0f) * spMult, spMult);
                                float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                                blk.h = textH + 2.0f;
                                indexLinesForSelection(hdc, blk.lines, blk.indent, blk.y, 0, false, fonts.smallReg);
                                curY += blk.h + 4.0f;
                                blocks.push_back(std::move(blk));
                                i++;
                                continue;
                            }
                        }

                        // 5d. Definition List (Term\n: Definition)
                        if (i + 1 < rawLines.size()) {
                            std::wstring nxtT = AppConfig::trim(rawLines[i + 1]);
                            if (nxtT.size() >= 2 && nxtT[0] == L':' && (nxtT[1] == L' ' || nxtT[1] == L'\t')) {
                                LayoutBlock blk;
                                blk.kind = BlockKind::DefinitionItem;
                                blk.y = curY;
                                blk.indent = 16.0f;
                                blk.quote_lines = wrapRichSpans(hdc, fonts, parseInline(trimmed), width, 0, true, false, nullptr, 0.0f, spMult);
                                blk.quote_h = blk.quote_lines.empty() ? 0.0f : (blk.quote_lines.back().y + blk.quote_lines.back().h);
                                float defY = 0.0f;
                                i++;
                                while (i < rawLines.size()) {
                                    std::wstring dt = AppConfig::trim(rawLines[i]);
                                    if (dt.size() < 2 || dt[0] != L':' || (dt[1] != L' ' && dt[1] != L'\t')) break;
                                    std::wstring defBody = AppConfig::trim(dt.substr(1));
                                    auto wrapped = wrapRichSpans(hdc, fonts, parseInline(defBody), std::max(80.0f, width - blk.indent), 0, false, false, nullptr, 0.0f, spMult);
                                    for (auto& ln : wrapped) { ln.y = defY; defY += ln.h; blk.lines.push_back(std::move(ln)); }
                                    i++;
                                }
                                blk.h = blk.quote_h + defY + 4.0f;
                                indexLinesForSelection(hdc, blk.quote_lines, 0.0f, blk.y, 0, true);
                                indexLinesForSelection(hdc, blk.lines, blk.indent, blk.y + blk.quote_h + 2.0f, 0, false);
                                curY += blk.h + 6.0f;
                                blocks.push_back(std::move(blk));
                                continue;
                            }
                        }

                        // 6. Blockquote / GitHub & Obsidian Callout (group consecutive '>' lines into one clean block)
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
                                std::wstring fUp = first;
                                for (auto& ch : fUp) ch = static_cast<wchar_t>(towupper(ch));
                                auto matchCallout = [&](const wchar_t* tag, int lvl, const wchar_t* title) -> bool {
                                    size_t tl = wcslen(tag);
                                    if (fUp.compare(0, tl, tag) != 0) return false;
                                    callout = lvl;
                                    std::wstring customTitle = AppConfig::trim(first.substr(tl));
                                    cLabel = customTitle.empty() ? std::wstring(title) : customTitle;
                                    first.clear();
                                    return true;
                                };
                                if (matchCallout(L"[!NOTE]", 1, L"Note") || matchCallout(L"[!INFO]", 1, L"Info") ||
                                    matchCallout(L"[!SUMMARY]", 1, L"Summary") || matchCallout(L"[!ABSTRACT]", 1, L"Abstract") ||
                                    matchCallout(L"[!TIP]", 2, L"Tip") || matchCallout(L"[!SUCCESS]", 2, L"Success") ||
                                    matchCallout(L"[!HINT]", 2, L"Hint") || matchCallout(L"[!WARNING]", 3, L"Warning") ||
                                    matchCallout(L"[!QUESTION]", 3, L"Question") || matchCallout(L"[!CAUTION]", 4, L"Caution") ||
                                    matchCallout(L"[!DANGER]", 4, L"Danger") || matchCallout(L"[!BUG]", 4, L"Bug") ||
                                    matchCallout(L"[!IMPORTANT]", 5, L"Important") || matchCallout(L"[!EXAMPLE]", 5, L"Example") ||
                                    matchCallout(L"[!QUOTE]", 1, L"Quote")) {}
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
                            float prefixW = (chkState > 0) ? 22.0f : std::max(18.0f, measureFastW(hdc, fonts.bold, listPrefix, &fonts) + 8.0f);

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

                Gdiplus::SolidBrush hlPillBr(Gdiplus::Color(light ? 78 : 70, 250, 204, 21));
                Gdiplus::SolidBrush kbdBgBr(Gdiplus::Color(light ? 28 : 42, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255));
                Gdiplus::Pen kbdBorder(Gdiplus::Color(light ? 88 : 95, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.1f);

                auto drawCodePills = [&](const std::vector<LayoutLine>& lines, float baseX, float baseY) {
                    for (const auto& ln : lines) {
                        float ly = baseY + ln.y;
                        if (ly + ln.h < -4.0f || ly > fH + 4.0f) continue;
                        for (const auto& seg : ln.segs) {
                            if (seg.highlight) {
                                Gdiplus::GraphicsPath hp;
                                addRoundedPath(hp, baseX + seg.x, ly + 1.0f, std::max(6.0f, seg.w), ln.h - 3.0f, 3.0f);
                                g.FillPath(&hlPillBr, &hp);
                            }
                            if (seg.kbd) {
                                Gdiplus::GraphicsPath kp;
                                addRoundedPath(kp, baseX + seg.x + 1.0f, ly + 1.0f,
                                    std::max(12.0f, seg.w - 2.0f), ln.h - 3.0f, 4.0f);
                                g.FillPath(&kbdBgBr, &kp);
                                g.DrawPath(&kbdBorder, &kp);
                                g.DrawLine(&kbdBorder, baseX + seg.x + 3.0f, ly + ln.h - 1.5f,
                                    baseX + seg.x + seg.w - 3.0f, ly + ln.h - 1.5f);
                                continue;
                            }
                            if (!seg.code) continue;
                            Gdiplus::GraphicsPath pill;
                            addRoundedPath(pill, baseX + seg.x + 1.0f, ly + 1.0f,
                                std::max(8.0f, seg.w - 2.0f), ln.h - 3.0f, 4.0f);
                            g.FillPath(&codePillBr, &pill);
                            g.DrawPath(&codePillBorder, &pill);
                            COLORREF swCol{};
                            if (isHexColorCode(seg.text, swCol)) {
                                Gdiplus::SolidBrush swBr(toGdipColor(swCol, 255));
                                g.FillEllipse(&swBr, baseX + seg.x + seg.w - 9.0f, ly + 3.0f, 6.0f, 6.0f);
                            }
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
                        Gdiplus::Color barCol = (blk.level == 2) ? Gdiplus::Color(225, 52, 211, 153)
                                              : (blk.level == 3) ? Gdiplus::Color(225, 251, 191, 36)
                                              : (blk.level == 4) ? Gdiplus::Color(225, 248, 113, 113)
                                              : (blk.level == 5) ? Gdiplus::Color(225, 167, 139, 250)
                                                                 : Gdiplus::Color(195, acR, acG, acB);
                        if (blk.level > 0) {
                            Gdiplus::GraphicsPath cBgPath;
                            addRoundedPath(cBgPath, 1.0f, by + 1.0f, fW - 2.0f, std::max(16.0f, blk.h - 2.0f), 7.0f);
                            Gdiplus::SolidBrush cBgBr(Gdiplus::Color(light ? 22 : 26, barCol.GetR(), barCol.GetG(), barCol.GetB()));
                            g.FillPath(&cBgBr, &cBgPath);
                        }
                        Gdiplus::GraphicsPath barPath;
                        addRoundedPath(barPath, 2.0f, by + 3.0f, 3.0f, std::max(10.0f, blk.h - 6.0f), 1.5f);
                        Gdiplus::SolidBrush barBr(barCol);
                        g.FillPath(&barBr, &barPath);
                        drawCodePills(blk.lines, blk.indent, by + 3.0f);
                        break;
                    }
                    case BlockKind::DetailsBlock: {
                        Gdiplus::GraphicsPath dPath;
                        addRoundedPath(dPath, 0.5f, by, fW - 1.5f, blk.h, 8.0f);
                        Gdiplus::SolidBrush dBg(Gdiplus::Color(light ? 14 : 20, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255));
                        Gdiplus::Pen dBorder(Gdiplus::Color(strokeAlpha + 6, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                        g.FillPath(&dBg, &dPath);
                        g.DrawPath(&dBorder, &dPath);
                        Gdiplus::Pen sepPen(Gdiplus::Color(strokeAlpha, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
                        g.DrawLine(&sepPen, 10.0f, by + 26.0f, fW - 10.0f, by + 26.0f);
                        drawCodePills(blk.lines, 14.0f, by + 30.0f);
                        break;
                    }
                    case BlockKind::DefinitionItem:
                        drawCodePills(blk.quote_lines, 0.0f, by);
                        drawCodePills(blk.lines, blk.indent, by + blk.quote_h + 2.0f);
                        break;
                    case BlockKind::FootnoteItem:
                        drawCodePills(blk.lines, blk.indent, by);
                        break;
                    case BlockKind::DiagramBlock: {
                        Gdiplus::GraphicsPath dgPath;
                        addRoundedPath(dgPath, 0.5f, by, fW - 1.5f, blk.h, 9.0f);
                        COLORREF dgCol = light ? blendColor(cfg.bg_color, RGB(0, 0, 0), 10)
                                               : blendColor(cfg.bg_color, RGB(0, 0, 0), 50);
                        Gdiplus::SolidBrush dgBg(toGdipColor(dgCol, 255));
                        g.FillPath(&dgBg, &dgPath);
                        Gdiplus::Pen dgBorder(Gdiplus::Color(55, acR, acG, acB), 1.0f);
                        g.DrawPath(&dgBorder, &dgPath);

                        Gdiplus::Pen edgePen(toGdipColor(mutCol, 220), 1.4f);
                        Gdiplus::Pen dashedPen(toGdipColor(mutCol, 200), 1.3f);
                        dashedPen.SetDashStyle(Gdiplus::DashStyleDash);
                        Gdiplus::Pen thickPen(Gdiplus::Color(225, acR, acG, acB), 2.1f);
                        Gdiplus::SolidBrush arrowBr(toGdipColor(mutCol, 230));

                        auto drawArrowHead = [&](float tx, float ty, float fx, float fy) {
                            float dx = tx - fx, dy = ty - fy;
                            float len = std::sqrt(dx * dx + dy * dy);
                            if (len < 1.0f) return;
                            dx /= len; dy /= len;
                            float sz = 6.5f;
                            Gdiplus::PointF pts[3] = {
                                { tx, ty },
                                { tx - dx * sz - dy * (sz * 0.55f), ty - dy * sz + dx * (sz * 0.55f) },
                                { tx - dx * sz + dy * (sz * 0.55f), ty - dy * sz - dx * (sz * 0.55f) }
                            };
                            g.FillPolygon(&arrowBr, pts, 3);
                        };

                        if (blk.diagram.is_sequence) {
                            // Vertical lifelines
                            Gdiplus::Pen lifePen(Gdiplus::Color(70, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.1f);
                            lifePen.SetDashStyle(Gdiplus::DashStyleDash);
                            for (const auto& nd : blk.diagram.nodes) {
                                float cx = nd.x + nd.w * 0.5f;
                                g.DrawLine(&lifePen, cx, by + nd.y + nd.h, cx, by + blk.h - 10.0f);
                            }
                            // Horizontal message arrows
                            for (size_t ei = 0; ei < blk.diagram.edges.size(); ++ei) {
                                const auto& e = blk.diagram.edges[ei];
                                if (e.from < 0 || e.to < 0 || e.from >= (int)blk.diagram.nodes.size() || e.to >= (int)blk.diagram.nodes.size()) continue;
                                float x1 = blk.diagram.nodes[e.from].x + blk.diagram.nodes[e.from].w * 0.5f;
                                float x2 = blk.diagram.nodes[e.to].x + blk.diagram.nodes[e.to].w * 0.5f;
                                float ey = by + 78.0f + static_cast<float>(ei) * 32.0f;
                                Gdiplus::Pen& ep = e.dashed ? dashedPen : edgePen;
                                if (e.from == e.to) {
                                    g.DrawLine(&ep, x1, ey - 6.0f, x1 + 22.0f, ey - 6.0f);
                                    g.DrawLine(&ep, x1 + 22.0f, ey - 6.0f, x1 + 22.0f, ey + 6.0f);
                                    g.DrawLine(&ep, x1 + 22.0f, ey + 6.0f, x1 + 2.0f, ey + 6.0f);
                                    drawArrowHead(x1 + 2.0f, ey + 6.0f, x1 + 14.0f, ey + 6.0f);
                                } else {
                                    g.DrawLine(&ep, x1, ey, x2, ey);
                                    drawArrowHead(x2, ey, x1, ey);
                                }
                            }
                        } else {
                            // Flowchart edges first (behind node boxes)
                            for (const auto& e : blk.diagram.edges) {
                                if (e.from < 0 || e.to < 0 || e.from >= (int)blk.diagram.nodes.size() || e.to >= (int)blk.diagram.nodes.size()) continue;
                                const auto& a = blk.diagram.nodes[e.from];
                                const auto& b = blk.diagram.nodes[e.to];
                                float x1, y1, x2, y2;
                                if (blk.diagram.horizontal) {
                                    x1 = a.x + a.w; y1 = by + a.y + a.h * 0.5f;
                                    x2 = b.x;       y2 = by + b.y + b.h * 0.5f;
                                } else {
                                    x1 = a.x + a.w * 0.5f; y1 = by + a.y + a.h;
                                    x2 = b.x + b.w * 0.5f; y2 = by + b.y;
                                }
                                Gdiplus::Pen& ep = e.thick ? thickPen : (e.dashed ? dashedPen : edgePen);
                                g.DrawLine(&ep, x1, y1, x2, y2);
                                drawArrowHead(x2, y2, x1, y1);
                            }
                        }

                        // Nodes on top
                        COLORREF nodeFillCol = light ? blendColor(cfg.bg_color, accCol, 28)
                                                     : blendColor(cfg.bg_color, accCol, 52);
                        Gdiplus::SolidBrush nodeFill(toGdipColor(nodeFillCol, 255));
                        Gdiplus::Pen nodeBorder(Gdiplus::Color(175, acR, acG, acB), 1.25f);
                        for (const auto& nd : blk.diagram.nodes) {
                            float nx = nd.x, ny = by + nd.y;
                            if (nd.shape == 2) {
                                Gdiplus::PointF pts[4] = {
                                    { nx + nd.w * 0.5f, ny },
                                    { nx + nd.w, ny + nd.h * 0.5f },
                                    { nx + nd.w * 0.5f, ny + nd.h },
                                    { nx, ny + nd.h * 0.5f }
                                };
                                g.FillPolygon(&nodeFill, pts, 4);
                                g.DrawPolygon(&nodeBorder, pts, 4);
                            } else if (nd.shape == 3) {
                                g.FillEllipse(&nodeFill, nx, ny, nd.w, nd.h);
                                g.DrawEllipse(&nodeBorder, nx, ny, nd.w, nd.h);
                            } else {
                                float nr = (nd.shape == 1) ? (nd.h * 0.5f) : 7.0f;
                                Gdiplus::GraphicsPath np;
                                addRoundedPath(np, nx, ny, nd.w, nd.h, nr);
                                g.FillPath(&nodeFill, &np);
                                g.DrawPath(&nodeBorder, &np);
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

                        float codeY = by + 32.0f;
                        for (const auto& ln : blk.lines) {
                            if (ln.diff_kind == 0) continue;
                            float ly = codeY + ln.y;
                            if (ly + ln.h < -4.0f || ly > fH + 4.0f) continue;
                            Gdiplus::SolidBrush diffBr(
                                ln.diff_kind == 1 ? Gdiplus::Color(38, 52, 211, 153) :
                                ln.diff_kind == 2 ? Gdiplus::Color(38, 248, 113, 113) :
                                                    Gdiplus::Color(32, acR, acG, acB));
                            g.FillRectangle(&diffBr, 2.0f, ly, fW - 4.0f, ln.h);
                        }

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
                                } else if (el.kind == MathElemKind::Boxed) {
                                    float bx = baseX + el.x + 1.0f;
                                    float byBox = midY - fonts.baseSize * 0.85f;
                                    float bhBox = fonts.baseSize * 1.72f;
                                    Gdiplus::GraphicsPath bp;
                                    addRoundedPath(bp, bx, byBox, el.w - 2.0f, bhBox, 5.0f);
                                    Gdiplus::SolidBrush bFill(Gdiplus::Color(light ? 26 : 36, acR, acG, acB));
                                    Gdiplus::Pen bPen(Gdiplus::Color(200, acR, acG, acB), 1.35f);
                                    g.FillPath(&bFill, &bp);
                                    g.DrawPath(&bPen, &bp);
                                } else if (el.kind == MathElemKind::Sqrt) {
                                    float hookW = std::max(13.0f, el.num_w + 8.0f);
                                    float sx = baseX + el.x;
                                    float topY = midY - fonts.baseSize * 0.72f;
                                    float botY = midY + fonts.baseSize * 0.56f;
                                    float vx = sx + hookW;
                                    g.DrawLine(&fracPen, sx + 1.0f, midY + 1.0f, sx + hookW * 0.35f, midY - 1.0f);
                                    g.DrawLine(&fracPen, sx + hookW * 0.35f, midY - 1.0f, sx + hookW * 0.65f, botY);
                                    g.DrawLine(&fracPen, sx + hookW * 0.65f, botY, vx, topY);
                                    g.DrawLine(&fracPen, vx, topY, sx + el.w - 2.0f, topY);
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
                                if ((rIdx % 2) == 0) {
                                    Gdiplus::SolidBrush altBg(Gdiplus::Color(8, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255));
                                    g.FillRectangle(&altBg, 0.0f, ry, fW - 1.0f, row.h);
                                }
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

            auto drawTxt = [&](HFONT f, COLORREF col, float x, float y, const std::wstring& txt) {
                if (txt.empty()) return;
                fonts.drawWithFallback(dc, f, col, x, y, txt);
            };

            auto drawSegsAt = [&](const std::vector<LayoutSeg>& segs, float baseX, float baseY, float lineH,
                                  int headingLevel, bool forceBold, COLORREF defaultCol, HFONT overrideFont = nullptr) {
                for (const auto& seg : segs) {
                    HFONT f = overrideFont ? overrideFont : fonts.pickFont(seg, headingLevel, forceBold);
                    float yOff = 1.0f;
                    if (seg.script > 0) yOff = -1.5f;
                    else if (seg.script < 0) yOff = fonts.baseSize * 0.38f;

                    if (seg.kbd) {
                        drawTxt(f, fgCol, baseX + seg.x + 5.0f, baseY + 2.5f, seg.text);
                    } else if (seg.code) {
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

                case BlockKind::DetailsBlock:
                    drawTxt(fonts.smallBold, softAccCol, 12.0f, by + 6.0f, L"\u25BE " + blk.label);
                    drawLines(blk.lines, 14.0f, by + 30.0f, 0, false, fgCol);
                    break;

                case BlockKind::DefinitionItem:
                    drawLines(blk.quote_lines, 0.0f, by, 0, true, softAccCol);
                    drawLines(blk.lines, blk.indent, by + blk.quote_h + 2.0f, 0, false, fgCol);
                    break;

                case BlockKind::FootnoteItem:
                    drawTxt(fonts.smallBold, softAccCol, 0.0f, by + 1.0f, blk.label);
                    drawLines(blk.lines, blk.indent, by, 0, false, mutCol, fonts.smallReg);
                    break;

                case BlockKind::DiagramBlock: {
                    drawTxt(fonts.smallBold, mutCol, 12.0f, by + 6.0f, blk.label);
                    for (const auto& nd : blk.diagram.nodes) {
                        float tw = measureFastW(dc, fonts.smallBold, nd.label, &fonts);
                        float tx = nd.x + std::max(4.0f, (nd.w - tw) * 0.5f);
                        float ty = by + nd.y + (nd.h - std::max(10.5f, fonts.baseSize - 2.2f)) * 0.5f - 1.0f;
                        drawTxt(fonts.smallBold, fgCol, tx, ty, nd.label);
                    }
                    if (blk.diagram.is_sequence) {
                        for (size_t ei = 0; ei < blk.diagram.edges.size(); ++ei) {
                            const auto& e = blk.diagram.edges[ei];
                            if (e.label.empty() || e.from < 0 || e.to < 0) continue;
                            float x1 = blk.diagram.nodes[e.from].x + blk.diagram.nodes[e.from].w * 0.5f;
                            float x2 = blk.diagram.nodes[e.to].x + blk.diagram.nodes[e.to].w * 0.5f;
                            float ey = by + 78.0f + static_cast<float>(ei) * 32.0f - 15.0f;
                            float tw = measureFastW(dc, fonts.smallReg, e.label, &fonts);
                            float lx = std::clamp((x1 + x2) * 0.5f - tw * 0.5f, 10.0f, std::max(10.0f, fW - tw - 10.0f));
                            drawTxt(fonts.smallReg, softAccCol, lx, ey, e.label);
                        }
                    } else {
                        for (const auto& e : blk.diagram.edges) {
                            if (e.label.empty() || e.from < 0 || e.to < 0) continue;
                            const auto& a = blk.diagram.nodes[e.from];
                            const auto& b = blk.diagram.nodes[e.to];
                            float mx = (a.x + a.w * 0.5f + b.x + b.w * 0.5f) * 0.5f;
                            float my = by + (a.y + a.h * 0.5f + b.y + b.h * 0.5f) * 0.5f - 7.0f;
                            float tw = measureFastW(dc, fonts.smallReg, e.label, &fonts);
                            drawTxt(fonts.smallReg, softAccCol, std::clamp(mx - tw * 0.5f, 8.0f, std::max(8.0f, fW - tw - 8.0f)), my, e.label);
                        }
                    }
                    break;
                }

                case BlockKind::CodeBlock: {
                    if (!blk.label.empty()) {
                        drawTxt(fonts.smallBold, mutCol, 14.0f, by + 5.0f, blk.label);
                    }
                    bool isCopied = (!copiedCodeSnippet.empty() && copiedCodeSnippet == blk.raw_code);
                    float btnW = isCopied ? 68.0f : 58.0f;
                    float btnX = fW - btnW - 10.0f;
                    drawTxt(fonts.smallBold, isCopied ? colCopied : mutCol,
                        btnX + 20.0f, by + 5.0f, isCopied ? L"Copied" : L"Copy");

                    COLORREF synKw   = light ? RGB(124, 58, 237)  : RGB(192, 132, 252);
                    COLORREF synStr  = light ? RGB(5, 150, 105)   : RGB(110, 231, 183);
                    COLORREF synCom  = light ? RGB(107, 114, 128) : RGB(130, 142, 162);
                    COLORREF synNum  = light ? RGB(217, 119, 6)   : RGB(251, 191, 36);
                    COLORREF synPre  = light ? RGB(2, 132, 199)   : RGB(56, 189, 248);
                    COLORREF synAdd  = light ? RGB(5, 122, 85)    : RGB(110, 231, 183);
                    COLORREF synDel  = light ? RGB(220, 38, 38)   : RGB(252, 165, 165);

                    float codeY = by + 32.0f;
                    for (const auto& ln : blk.lines) {
                        float ly = codeY + ln.y;
                        if (ly + ln.h < -4.0f || ly > fH + 4.0f) continue;
                        for (const auto& sg : ln.segs) {
                            COLORREF sc = colCodeTxt;
                            switch (sg.syntax_role) {
                            case 1: sc = synKw; break;
                            case 2: sc = synStr; break;
                            case 3: sc = synCom; break;
                            case 4: sc = synNum; break;
                            case 5: sc = synPre; break;
                            case 6: sc = synAdd; break;
                            case 7: sc = synDel; break;
                            case 8: sc = softAccCol; break;
                            default: break;
                            }
                            drawTxt(fonts.code, sc, 14.0f + sg.x, ly + 1.0f, sg.text);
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
                            } else if (el.kind == MathElemKind::Boxed) {
                                drawSegsAt(el.segs, baseX + el.x + 9.0f, midY - fonts.baseSize * 0.62f, fonts.baseSize * 1.3f, 0, true, softAccCol);
                            } else if (el.kind == MathElemKind::Sqrt) {
                                float hookW = std::max(13.0f, el.num_w + 8.0f);
                                if (!el.num_segs.empty()) {
                                    drawSegsAt(el.num_segs, baseX + el.x + 1.0f, midY - fonts.baseSize * 0.78f, fonts.baseSize, 0, false, fgCol, fonts.scriptReg);
                                }
                                drawSegsAt(el.segs, baseX + el.x + hookW + 2.0f, midY - fonts.baseSize * 0.56f, fonts.baseSize * 1.3f, 0, false, fgCol);
                            } else {
                                drawSegsAt(el.segs, baseX + el.x, midY - fonts.baseSize * 0.65f, fonts.baseSize * 1.3f, 0, false, fgCol);
                            }
                        }
                        if (!mr.eq_tag.empty()) {
                            float tw = measureFastW(dc, fonts.smallReg, mr.eq_tag, &fonts);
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
                                int align = (cIdx < blk.col_aligns.size()) ? blk.col_aligns[cIdx] : 0;
                                float cellInnerW = std::max(20.0f, blk.col_widths[cIdx] - 16.0f);
                                for (const auto& ln : row.cells[cIdx]) {
                                    float ly = ry + 7.0f + ln.y;
                                    if (ly + ln.h < -4.0f || ly > fH + 4.0f) continue;
                                    float lnW = ln.segs.empty() ? 0.0f : (ln.segs.back().x + ln.segs.back().w);
                                    float offX = 0.0f;
                                    if (align == 1) offX = std::max(0.0f, (cellInnerW - lnW) * 0.5f);
                                    else if (align == 2) offX = std::max(0.0f, cellInnerW - lnW);
                                    drawSegsAt(ln.segs, cx + 8.0f + offX, ly, ln.h, 0, row.is_header, rowCol);
                                }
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
