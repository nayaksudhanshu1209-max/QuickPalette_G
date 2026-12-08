#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <vector>
#include <memory>
#include <string>
#include <optional>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <mutex>
#include <functional>
#include "plugin_api.h"
#include "config.h"
#include "shell_utils.h"
#include "line_icons.h"

namespace QpMarkdown {

    static constexpr wchar_t kTurnMark  = 0x1E;
    static constexpr wchar_t kFieldMark = 0x1F;

    struct InlineSpan {
        std::wstring text;
        bool bold = false;
        bool italic = false;
        bool code = false;
        bool strike = false;
        bool link = false;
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
    };

    struct LayoutLine {
        float y = 0.0f;
        float h = 0.0f;
        std::vector<LayoutSeg> segs;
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
        Table,
        Divider
    };

    struct LayoutBlock {
        BlockKind kind = BlockKind::Paragraph;
        float y = 0.0f;
        float h = 0.0f;
        float indent = 0.0f;
        float pill_w = 0.0f; // Fitted width for right-aligned user pills
        int level = 0;       // Heading level 1..4 or list nest px
        std::wstring label;
        std::vector<LayoutLine> lines;
        std::vector<float> col_widths;
        std::vector<TableRowLayout> table_rows;
    };

    inline COLORREF blendColor(COLORREF base, COLORREF ov, int alpha255) {
        int inv = 255 - alpha255;
        int r = (GetRValue(base) * inv + GetRValue(ov) * alpha255) / 255;
        int g = (GetGValue(base) * inv + GetGValue(ov) * alpha255) / 255;
        int b = (GetBValue(base) * inv + GetBValue(ov) * alpha255) / 255;
        return RGB(std::clamp(r, 0, 255), std::clamp(g, 0, 255), std::clamp(b, 0, 255));
    }

    inline void addRoundedPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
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

    // Exact advance width for the 1-4 line search box caret positioning
    inline float measureAdvanceW(Gdiplus::Graphics& g, const Gdiplus::Font& font,
                                 const Gdiplus::StringFormat& fmt, const std::wstring& s) {
        if (s.empty()) return 0.0f;

        std::wstring probe = s + L"|";
        Gdiplus::StringFormat localFmt(&fmt);
        Gdiplus::CharacterRange range(static_cast<INT>(s.size()), 1);
        localFmt.SetMeasurableCharacterRanges(1, &range);

        Gdiplus::Region measRegion;
        Gdiplus::RectF layout(0.0f, 0.0f, 100000.0f, 1000.0f);
        if (g.MeasureCharacterRanges(probe.c_str(), static_cast<INT>(probe.size()),
                &font, layout, &localFmt, 1, &measRegion) == Gdiplus::Ok) {
            Gdiplus::RectF bounds;
            if (measRegion.GetBounds(&bounds, &g) == Gdiplus::Ok && bounds.Width > 0.0f) {
                return bounds.X;
            }
        }

        Gdiplus::RectF box;
        g.MeasureString(s.c_str(), -1, &font, Gdiplus::PointF(0, 0), &fmt, &box);
        return box.Width;
    }

    struct GdiFontSet {
        float baseSize = 0.0f;
        HFONT regular = nullptr;
        HFONT bold = nullptr;
        HFONT italic = nullptr;
        HFONT boldItalic = nullptr;
        HFONT strike = nullptr;
        HFONT link = nullptr;
        HFONT code = nullptr;
        HFONT h1 = nullptr;
        HFONT h2 = nullptr;
        HFONT h3 = nullptr;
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
            del(h1); del(h2); del(h3); del(smallBold); del(promptBold);
            baseSize = 0.0f;
        }

        void ensure(float basePx) {
            if (regular && std::abs(basePx - baseSize) < 0.1f) return;
            destroy();
            baseSize = basePx;
            regular    = makeFont(basePx, FW_NORMAL, false, false, false, L"Segoe UI");
            bold       = makeFont(basePx, FW_SEMIBOLD, false, false, false, L"Segoe UI");
            italic     = makeFont(basePx, FW_NORMAL, true,  false, false, L"Segoe UI");
            boldItalic = makeFont(basePx, FW_SEMIBOLD, true, false, false, L"Segoe UI");
            strike     = makeFont(basePx, FW_NORMAL, false, false, true,  L"Segoe UI");
            link       = makeFont(basePx, FW_NORMAL, false, true,  false, L"Segoe UI");
            code       = makeFont(std::max(11.0f, basePx - 1.0f), FW_NORMAL, false, false, false, L"Consolas");
            h1         = makeFont(basePx + 4.5f, FW_SEMIBOLD, false, false, false, L"Segoe UI");
            h2         = makeFont(basePx + 2.5f, FW_SEMIBOLD, false, false, false, L"Segoe UI");
            h3         = makeFont(basePx + 1.0f, FW_SEMIBOLD, false, false, false, L"Segoe UI");
            smallBold  = makeFont(std::max(10.5f, basePx - 2.5f), FW_SEMIBOLD, false, false, false, L"Segoe UI");
            promptBold = makeFont(basePx + 1.5f, FW_SEMIBOLD, false, false, false, L"Segoe UI");
        }

        HFONT pickFont(const LayoutSeg& seg, int headingLevel = 0, bool forceBold = false) const {
            if (seg.code) return code;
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

    inline std::vector<InlineSpan> parseInline(const std::wstring& raw) {
        std::wstring s;
        s.reserve(raw.size());
        for (wchar_t c : raw) {
            if (c == L'\r') continue;
            if (c == L'\n') s.push_back(L' ');
            else s.push_back(c);
        }

        std::vector<InlineSpan> out;
        std::wstring plain;
        auto flushPlain = [&]() {
            if (!plain.empty()) {
                out.push_back({ plain, false, false, false, false, false });
                plain.clear();
            }
        };

        size_t i = 0;
        const size_t n = s.size();
        while (i < n) {
            if (s[i] == L'\\' && i + 1 < n) {
                plain.push_back(s[i + 1]);
                i += 2;
                continue;
            }
            if (s[i] == L'`') {
                size_t end = s.find(L'`', i + 1);
                if (end != std::wstring::npos && end > i + 1) {
                    flushPlain();
                    out.push_back({ s.substr(i + 1, end - i - 1), false, false, true, false, false });
                    i = end + 1;
                    continue;
                }
            }
            if (i + 2 < n && s[i] == L'*' && s[i + 1] == L'*' && s[i + 2] == L'*') {
                size_t end = s.find(L"***", i + 3);
                if (end != std::wstring::npos && end > i + 3) {
                    flushPlain();
                    out.push_back({ s.substr(i + 3, end - i - 3), true, true, false, false, false });
                    i = end + 3;
                    continue;
                }
            }
            if (i + 1 < n && ((s[i] == L'*' && s[i + 1] == L'*') || (s[i] == L'_' && s[i + 1] == L'_'))) {
                std::wstring delim = s.substr(i, 2);
                size_t end = s.find(delim, i + 2);
                if (end != std::wstring::npos && end > i + 2) {
                    flushPlain();
                    out.push_back({ s.substr(i + 2, end - i - 2), true, false, false, false, false });
                    i = end + 2;
                    continue;
                }
            }
            if (i + 1 < n && s[i] == L'~' && s[i + 1] == L'~') {
                size_t end = s.find(L"~~", i + 2);
                if (end != std::wstring::npos && end > i + 2) {
                    flushPlain();
                    out.push_back({ s.substr(i + 2, end - i - 2), false, false, false, true, false });
                    i = end + 2;
                    continue;
                }
            }
            if (s[i] == L'*' && i + 1 < n && s[i + 1] != L' ' && s[i + 1] != L'*') {
                size_t end = s.find(L'*', i + 1);
                if (end != std::wstring::npos && end > i + 1 && s[end - 1] != L' ') {
                    flushPlain();
                    out.push_back({ s.substr(i + 1, end - i - 1), false, true, false, false, false });
                    i = end + 1;
                    continue;
                }
            }
            if (s[i] == L'[') {
                size_t closeBr = s.find(L"](", i + 1);
                if (closeBr != std::wstring::npos) {
                    size_t closePar = s.find(L')', closeBr + 2);
                    if (closePar != std::wstring::npos) {
                        flushPlain();
                        out.push_back({ s.substr(i + 1, closeBr - i - 1), false, false, false, false, true });
                        i = closePar + 1;
                        continue;
                    }
                }
            }
            plain.push_back(s[i++]);
        }
        flushPlain();
        return out;
    }

    inline std::vector<std::wstring> splitLines(const std::wstring& s) {
        std::vector<std::wstring> out;
        std::wstring cur;
        for (wchar_t c : s) {
            if (c == L'\r') continue;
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

    inline std::vector<LayoutLine> wrapRichSpans(
        HDC hdc,
        const GdiFontSet& fonts,
        const std::vector<InlineSpan>& spans,
        float maxW,
        int headingLevel = 0,
        bool forceBold = false,
        bool forceItalic = false,
        HFONT overrideFont = nullptr,
        float overrideLineH = 0.0f) {

        float lineH = (overrideLineH > 0.0f) ? overrideLineH
                    : (headingLevel == 1 ? fonts.baseSize + 4.5f
                     : headingLevel == 2 ? fonts.baseSize + 2.5f
                     : headingLevel >= 3 ? fonts.baseSize + 1.0f
                                         : fonts.baseSize) * 1.50f;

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

            HFONT f = overrideFont ? overrideFont : fonts.pickFont(seg, headingLevel, forceBold);
            float pad = seg.code ? 8.0f : 0.0f;
            float tw = measureFastW(hdc, f, token) + pad;

            bool allSpaces = (token.find_first_not_of(L' ') == std::wstring::npos);
            if (allSpaces && curX <= 0.1f && !lines.empty()) return;

            if (curX > 0.1f && curX + tw > maxW && !allSpaces) {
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
                    prev.strike == seg.strike && prev.link == seg.link) {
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
            if (sp.code) {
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
                ln.segs.push_back({ std::move(expanded), 0.0f, fullW, false, false, true, false, false });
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
                    ln.segs.push_back({ cur, 0.0f, measureFastW(hdc, fonts.code, cur), false, false, true, false, false });
                    out.push_back(std::move(ln));
                    yOff += lineH;
                    cur.assign(1, lastC);
                }
            }
            LayoutLine ln;
            ln.y = yOff;
            ln.h = lineH;
            ln.segs.push_back({ cur, 0.0f, measureFastW(hdc, fonts.code, cur), false, false, true, false, false });
            out.push_back(std::move(ln));
            yOff += lineH;
        }
        return out;
    }

    struct DocumentLayout {
        std::wstring source_body;
        float cached_width = 0.0f;
        float cached_font_size = 0.0f;
        int cached_chat_style = -1;
        float total_height = 0.0f;
        float last_turn_y = 0.0f;
        uint64_t version = 1;
        GdiFontSet fonts;
        std::vector<LayoutBlock> blocks;

        void invalidate() {
            source_body.clear();
            cached_width = 0.0f;
            cached_chat_style = -1;
            blocks.clear();
            total_height = 0.0f;
            last_turn_y = 0.0f;
            version++;
        }

        void ensureBuilt(HDC hdc, const std::wstring& body, float width, float baseFontPx, int chatStyle) {
            if (body == source_body &&
                std::abs(width - cached_width) < 0.5f &&
                std::abs(baseFontPx - cached_font_size) < 0.1f &&
                cached_chat_style == chatStyle) {
                return;
            }

            source_body = body;
            cached_width = width;
            cached_font_size = baseFontPx;
            cached_chat_style = chatStyle;
            blocks.clear();
            total_height = 0.0f;
            last_turn_y = 0.0f;
            version++;

            fonts.ensure(baseFontPx);

            struct RawTurn { int kind; std::wstring text; }; // 0=User, 1=AI, 2=Info
            std::vector<RawTurn> turns;

            if (body.find(kTurnMark) == std::wstring::npos) {
                turns.push_back({ 1, body });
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
                    int k = (tag == L"USER") ? 0 : (tag == L"INFO" ? 2 : 1);
                    turns.push_back({ k, content });
                    pos = (nextM == std::wstring::npos) ? body.size() : nextM;
                }
            }

            float curY = 6.0f;

            for (size_t tIdx = 0; tIdx < turns.size(); ++tIdx) {
                const auto& turn = turns[tIdx];

                if (turn.kind == 0) {
                    if (tIdx > 0) curY += 18.0f;
                    last_turn_y = curY;

                    LayoutBlock blk;
                    blk.kind = BlockKind::UserTurn;
                    blk.y = curY;

                    auto uLines = splitLines(turn.text);
                    float yOff = 0.0f;
                    float maxLineW = 0.0f;

                    if (chatStyle == 0) {
                        // Right-aligned compact pill fitted to content width
                        float maxTextW = std::max(100.0f, width * 0.78f - 28.0f);
                        for (const auto& uln : uLines) {
                            std::vector<InlineSpan> sp = { { uln, false, false, false, false, false } };
                            auto wrapped = wrapRichSpans(hdc, fonts, sp, maxTextW);
                            for (auto& wl : wrapped) {
                                wl.y = yOff;
                                yOff += wl.h;
                                if (!wl.segs.empty()) {
                                    maxLineW = std::max(maxLineW, wl.segs.back().x + wl.segs.back().w);
                                }
                                blk.lines.push_back(std::move(wl));
                            }
                        }
                        blk.pill_w = std::clamp(maxLineW + 28.0f, 52.0f, width * 0.82f);
                        blk.h = yOff + 16.0f;
                    } else {
                        // Left-aligned editorial hairline (no bubble, crisp accent title)
                        float maxTextW = std::max(100.0f, width - 20.0f);
                        float promptLineH = (baseFontPx + 1.5f) * 1.42f;
                        for (const auto& uln : uLines) {
                            std::vector<InlineSpan> sp = { { uln, true, false, false, false, false } };
                            auto wrapped = wrapRichSpans(hdc, fonts, sp, maxTextW, 0, true, false,
                                fonts.promptBold, promptLineH);
                            for (auto& wl : wrapped) {
                                wl.y = yOff;
                                yOff += wl.h;
                                blk.lines.push_back(std::move(wl));
                            }
                        }
                        blk.h = yOff + 6.0f;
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
                        std::vector<InlineSpan> sp = { { iln, false, true, false, false, false } };
                        auto wrapped = wrapRichSpans(hdc, fonts, sp, std::max(80.0f, width - 16.0f));
                        for (auto& wl : wrapped) {
                            wl.y = yOff;
                            yOff += wl.h;
                            blk.lines.push_back(std::move(wl));
                        }
                    }
                    blk.h = yOff + 8.0f;
                    curY += blk.h + 6.0f;
                    blocks.push_back(std::move(blk));
                    continue;
                }

                // AI Markdown response (no bulky GEMINI label; flows cleanly)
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

                    // 1. Fenced Code Block
                    if (trimmed.rfind(L"```", 0) == 0) {
                        std::wstring lang = AppConfig::trim(trimmed.substr(3));
                        std::vector<std::wstring> codeLines;
                        i++;
                        while (i < rawLines.size()) {
                            if (AppConfig::trim(rawLines[i]).rfind(L"```", 0) == 0) {
                                i++;
                                break;
                            }
                            codeLines.push_back(rawLines[i]);
                            i++;
                        }
                        if (codeLines.empty()) codeLines.push_back(L"");

                        LayoutBlock blk;
                        blk.kind = BlockKind::CodeBlock;
                        blk.y = curY;
                        blk.label = lang;
                        blk.lines = wrapPlainCodeLines(hdc, fonts, codeLines, std::max(80.0f, width - 28.0f));
                        float contentH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                        float topPad = lang.empty() ? 12.0f : 28.0f;
                        blk.h = topPad + contentH + 12.0f;
                        curY += blk.h + 10.0f;
                        blocks.push_back(std::move(blk));
                        continue;
                    }

                    // 2. Modern Borderless Markdown Table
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

                            std::vector<float> weights(numCols, 64.0f);
                            for (const auto& r : rawRows) {
                                for (size_t c = 0; c < r.size() && c < numCols; ++c) {
                                    float lenScore = std::clamp(static_cast<float>(r[c].size()) * 6.5f + 24.0f, 64.0f, 280.0f);
                                    weights[c] = std::max(weights[c], lenScore);
                                }
                            }
                            float sumW = 0.0f;
                            for (float wt : weights) sumW += wt;
                            blk.col_widths.resize(numCols);
                            float usedW = 0.0f;
                            for (size_t c = 0; c < numCols; ++c) {
                                if (c + 1 == numCols) {
                                    blk.col_widths[c] = std::max(44.0f, width - usedW);
                                } else {
                                    blk.col_widths[c] = std::max(48.0f, (weights[c] / sumW) * width);
                                    usedW += blk.col_widths[c];
                                }
                            }

                            float rowY = 0.0f;
                            for (size_t rIdx = 0; rIdx < rawRows.size(); ++rIdx) {
                                TableRowLayout tr;
                                tr.is_header = (rIdx == 0);
                                tr.y = rowY;
                                tr.cells.resize(numCols);
                                float maxCellH = fonts.baseSize * 1.50f;

                                for (size_t cIdx = 0; cIdx < numCols; ++cIdx) {
                                    std::wstring cellTxt = (cIdx < rawRows[rIdx].size()) ? rawRows[rIdx][cIdx] : L"";
                                    auto sp = parseInline(cellTxt);
                                    tr.cells[cIdx] = wrapRichSpans(hdc, fonts, sp,
                                        std::max(32.0f, blk.col_widths[cIdx] - 16.0f), 0, tr.is_header, false);
                                    if (!tr.cells[cIdx].empty()) {
                                        float ch = tr.cells[cIdx].back().y + tr.cells[cIdx].back().h;
                                        maxCellH = std::max(maxCellH, ch);
                                    }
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

                    // 3. Horizontal Rule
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

                    // 4. Heading (# to ####)
                    if (trimmed[0] == L'#') {
                        int lvl = 0;
                        while (lvl < 4 && lvl < (int)trimmed.size() && trimmed[lvl] == L'#') lvl++;
                        if (lvl > 0 && lvl < (int)trimmed.size() && trimmed[lvl] == L' ') {
                            std::wstring hTxt = AppConfig::trim(trimmed.substr(lvl + 1));
                            if (curY > 8.0f) curY += 6.0f;
                            LayoutBlock blk;
                            blk.kind = BlockKind::Heading;
                            blk.level = lvl;
                            blk.y = curY;
                            blk.lines = wrapRichSpans(hdc, fonts, parseInline(hTxt), width, lvl, true, false);
                            float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                            blk.h = textH + (lvl == 1 ? 6.0f : 3.0f);
                            curY += blk.h + 4.0f;
                            blocks.push_back(std::move(blk));
                            i++;
                            continue;
                        }
                    }

                    // 5. Blockquote (>)
                    if (trimmed[0] == L'>') {
                        std::wstring qTxt = AppConfig::trim(trimmed.substr(1));
                        LayoutBlock blk;
                        blk.kind = BlockKind::Blockquote;
                        blk.y = curY;
                        blk.indent = 16.0f;
                        blk.lines = wrapRichSpans(hdc, fonts, parseInline(qTxt),
                            std::max(80.0f, width - blk.indent - 8.0f), 0, false, true);
                        float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                        blk.h = textH + 6.0f;
                        curY += blk.h + 5.0f;
                        blocks.push_back(std::move(blk));
                        i++;
                        continue;
                    }

                    // 6. Bullet or Numbered List Item
                    size_t leadSp = 0;
                    while (leadSp < line.size() && (line[leadSp] == L' ' || line[leadSp] == L'\t')) leadSp++;
                    std::wstring rest = line.substr(leadSp);

                    bool isBullet = (rest.size() >= 2 && (rest[0] == L'-' || rest[0] == L'*' || rest[0] == L'+') && rest[1] == L' ');
                    std::wstring listPrefix;
                    std::wstring itemBody;
                    if (isBullet) {
                        listPrefix = L"\u2022";
                        itemBody = rest.substr(2);
                    } else {
                        size_t dPos = 0;
                        while (dPos < rest.size() && iswdigit(rest[dPos])) dPos++;
                        if (dPos > 0 && dPos + 1 < rest.size() && (rest[dPos] == L'.' || rest[dPos] == L')') && rest[dPos + 1] == L' ') {
                            listPrefix = rest.substr(0, dPos + 1);
                            itemBody = rest.substr(dPos + 2);
                        }
                    }

                    if (!listPrefix.empty()) {
                        float nestIndent = std::min(48.0f, static_cast<float>(leadSp / 2) * 14.0f);
                        float prefixW = std::max(18.0f, measureFastW(hdc, fonts.bold, listPrefix) + 8.0f);

                        LayoutBlock blk;
                        blk.kind = BlockKind::ListItem;
                        blk.y = curY;
                        blk.indent = nestIndent + prefixW;
                        blk.label = listPrefix;
                        blk.level = static_cast<int>(nestIndent);
                        blk.lines = wrapRichSpans(hdc, fonts, parseInline(itemBody),
                            std::max(80.0f, width - blk.indent));
                        float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                        blk.h = textH;
                        curY += blk.h + 4.0f;
                        blocks.push_back(std::move(blk));
                        i++;
                        continue;
                    }

                    // 7. Standard Paragraph Line
                    LayoutBlock blk;
                    blk.kind = BlockKind::Paragraph;
                    blk.y = curY;
                    blk.lines = wrapRichSpans(hdc, fonts, parseInline(line), width);
                    float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                    blk.h = textH;
                    curY += blk.h + 4.0f;
                    blocks.push_back(std::move(blk));
                    i++;
                }
            }

            total_height = curY + 10.0f;
        }

        void drawToDC(HDC dc, int viewW, int viewH, float scrollY,
                      COLORREF bgColor, COLORREF accColor, int chatStyle) const {

            // Native GDI FillRect first -> completely eliminates the 1px black edge artifact
            RECT fullRc{ 0, 0, viewW, viewH };
            HBRUSH clearBr = CreateSolidBrush(bgColor);
            FillRect(dc, &fullRc, clearBr);
            DeleteObject(clearBr);

            BYTE bgR = GetRValue(bgColor), bgG = GetGValue(bgColor), bgB = GetBValue(bgColor);
            BYTE acR = GetRValue(accColor), acG = GetGValue(accColor), acB = GetBValue(accColor);
            float fW = static_cast<float>(viewW);
            float fH = static_cast<float>(viewH);

            // PASS 1: Vector shapes (user pills / editorial hairlines / code blocks / borderless tables)
            {
                Gdiplus::Graphics g(dc);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

                Gdiplus::SolidBrush codePillBr(Gdiplus::Color(85, 0, 0, 0));
                Gdiplus::Pen codePillBorder(Gdiplus::Color(40, 255, 255, 255), 1.0f);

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
                        if (chatStyle == 0) {
                            // Right-aligned compact user pill
                            float px = std::max(2.0f, fW - blk.pill_w - 2.0f);
                            Gdiplus::GraphicsPath uPath;
                            addRoundedPath(uPath, px, by, blk.pill_w, blk.h, 11.0f);
                            COLORREF pillFill = blendColor(bgColor, accColor, 68);
                            Gdiplus::SolidBrush uBg(Gdiplus::Color(255, GetRValue(pillFill), GetGValue(pillFill), GetBValue(pillFill)));
                            g.FillPath(&uBg, &uPath);
                            Gdiplus::Pen uPen(Gdiplus::Color(95, acR, acG, acB), 1.0f);
                            g.DrawPath(&uPen, &uPath);
                        } else {
                            // Left-aligned editorial hairline (2.5px vertical accent bar, zero box)
                            Gdiplus::GraphicsPath barPath;
                            addRoundedPath(barPath, 1.0f, by + 2.0f, 2.8f, std::max(14.0f, blk.h - 4.0f), 1.4f);
                            Gdiplus::SolidBrush barBr(Gdiplus::Color(235, acR, acG, acB));
                            g.FillPath(&barBr, &barPath);
                        }
                        break;
                    }
                    case BlockKind::Heading:
                        drawCodePills(blk.lines, 0.0f, by);
                        if (blk.level == 1) {
                            Gdiplus::Pen hLine(Gdiplus::Color(42, 255, 255, 255), 1.0f);
                            g.DrawLine(&hLine, 0.0f, by + blk.h - 2.0f, fW, by + blk.h - 2.0f);
                        }
                        break;

                    case BlockKind::Paragraph:
                        drawCodePills(blk.lines, 0.0f, by);
                        break;

                    case BlockKind::ListItem:
                        drawCodePills(blk.lines, blk.indent, by);
                        break;

                    case BlockKind::Blockquote: {
                        Gdiplus::GraphicsPath barPath;
                        addRoundedPath(barPath, 2.0f, by + 3.0f, 2.5f, std::max(10.0f, blk.h - 6.0f), 1.2f);
                        Gdiplus::SolidBrush barBr(Gdiplus::Color(155, acR, acG, acB));
                        g.FillPath(&barBr, &barPath);
                        drawCodePills(blk.lines, blk.indent, by + 3.0f);
                        break;
                    }
                    case BlockKind::CodeBlock: {
                        Gdiplus::GraphicsPath cbPath;
                        addRoundedPath(cbPath, 0.5f, by, fW - 1.5f, blk.h, 9.0f);
                        BYTE cbR = (BYTE)std::max(0, (int)bgR - 9);
                        BYTE cbG = (BYTE)std::max(0, (int)bgG - 9);
                        BYTE cbB = (BYTE)std::max(0, (int)bgB - 9);
                        Gdiplus::SolidBrush cbBg(Gdiplus::Color(255, cbR, cbG, cbB));
                        g.FillPath(&cbBg, &cbPath);
                        Gdiplus::Pen cbBorder(Gdiplus::Color(38, 255, 255, 255), 1.0f);
                        g.DrawPath(&cbBorder, &cbPath);

                        if (!blk.label.empty()) {
                            Gdiplus::Pen sepPen(Gdiplus::Color(24, 255, 255, 255), 1.0f);
                            g.DrawLine(&sepPen, 10.0f, by + 24.0f, fW - 10.0f, by + 24.0f);
                        }
                        break;
                    }
                    case BlockKind::Table: {
                        // Modern sleek table: subtle header bar + clean horizontal row hairlines only
                        Gdiplus::Pen rowLine(Gdiplus::Color(32, 255, 255, 255), 1.0f);
                        Gdiplus::Pen hdrLine(Gdiplus::Color(60, 255, 255, 255), 1.0f);
                        for (size_t rIdx = 0; rIdx < blk.table_rows.size(); ++rIdx) {
                            const auto& row = blk.table_rows[rIdx];
                            float ry = by + row.y;
                            if (ry + row.h < -8.0f || ry > fH + 8.0f) continue;

                            if (row.is_header) {
                                Gdiplus::GraphicsPath hdrPath;
                                addRoundedPath(hdrPath, 0.0f, ry, fW - 1.0f, row.h, 6.0f);
                                Gdiplus::SolidBrush hdrBg(Gdiplus::Color(18, 255, 255, 255));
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
                        Gdiplus::Pen hrPen(Gdiplus::Color(40, 255, 255, 255), 1.0f);
                        g.DrawLine(&hrPen, 0.0f, by + 6.0f, fW, by + 6.0f);
                        break;
                    }
                    default:
                        break;
                    }
                }
            }

            // PASS 2: Fast ClearType GDI TextOutW
            int savedDC = SaveDC(dc);
            SetBkMode(dc, TRANSPARENT);

            const COLORREF colWhite = RGB(238, 241, 248);
            const COLORREF colMuted = RGB(158, 164, 180);
            const COLORREF colCode  = RGB(222, 230, 245);
            const COLORREF colAcc   = accColor;
            const COLORREF colSoftAcc = blendColor(accColor, RGB(255, 255, 255), 95);

            HFONT activeFont = nullptr;
            COLORREF activeCol = CLR_INVALID;

            auto drawTxt = [&](HFONT f, COLORREF col, float x, float y, const std::wstring& txt) {
                if (txt.empty()) return;
                if (f != activeFont) { SelectObject(dc, f); activeFont = f; }
                if (col != activeCol) { SetTextColor(dc, col); activeCol = col; }
                TextOutW(dc, static_cast<int>(std::round(x)), static_cast<int>(std::round(y)),
                    txt.c_str(), static_cast<int>(txt.size()));
            };

            auto drawLines = [&](const std::vector<LayoutLine>& lines, float baseX, float baseY,
                                 int headingLevel, bool forceBold, COLORREF defaultCol, HFONT overrideFont = nullptr) {
                for (const auto& ln : lines) {
                    float ly = baseY + ln.y;
                    if (ly + ln.h < -4.0f || ly > fH + 4.0f) continue;
                    for (const auto& seg : ln.segs) {
                        HFONT f = overrideFont ? overrideFont : fonts.pickFont(seg, headingLevel, forceBold);
                        if (seg.code) {
                            drawTxt(f, colCode, baseX + seg.x + 4.0f, ly + 1.5f, seg.text);
                        } else {
                            COLORREF c = seg.link ? colSoftAcc : defaultCol;
                            drawTxt(f, c, baseX + seg.x, ly + 1.0f, seg.text);
                        }
                    }
                }
            };

            for (const auto& blk : blocks) {
                float by = blk.y - scrollY;
                if (by + blk.h < -12.0f || by > fH + 12.0f) continue;

                switch (blk.kind) {
                case BlockKind::UserTurn:
                    if (chatStyle == 0) {
                        float px = std::max(2.0f, fW - blk.pill_w - 2.0f);
                        drawLines(blk.lines, px + 14.0f, by + 8.0f, 0, false, RGB(248, 250, 255));
                    } else {
                        drawLines(blk.lines, 14.0f, by + 3.0f, 0, true, colSoftAcc, fonts.promptBold);
                    }
                    break;

                case BlockKind::InfoNote:
                    drawLines(blk.lines, 2.0f, by + 4.0f, 0, false, colMuted);
                    break;

                case BlockKind::Heading:
                    drawLines(blk.lines, 0.0f, by, blk.level, true, (blk.level <= 2) ? colSoftAcc : colWhite);
                    break;

                case BlockKind::Paragraph:
                    drawLines(blk.lines, 0.0f, by, 0, false, colWhite);
                    break;

                case BlockKind::ListItem:
                    drawTxt(fonts.bold, colSoftAcc, static_cast<float>(blk.level) + 2.0f, by + 1.0f, blk.label);
                    drawLines(blk.lines, blk.indent, by, 0, false, colWhite);
                    break;

                case BlockKind::Blockquote:
                    drawLines(blk.lines, blk.indent, by + 3.0f, 0, false, colMuted);
                    break;

                case BlockKind::CodeBlock: {
                    float codeY = by + 12.0f;
                    if (!blk.label.empty()) {
                        drawTxt(fonts.smallBold, colMuted, 14.0f, by + 6.0f, blk.label);
                        codeY = by + 30.0f;
                    }
                    for (const auto& ln : blk.lines) {
                        float ly = codeY + ln.y;
                        if (ly + ln.h < -4.0f || ly > fH + 4.0f) continue;
                        if (!ln.segs.empty()) {
                            drawTxt(fonts.code, colCode, 14.0f, ly + 1.0f, ln.segs[0].text);
                        }
                    }
                    break;
                }
                case BlockKind::Table:
                    for (const auto& row : blk.table_rows) {
                        float ry = by + row.y;
                        if (ry + row.h < -8.0f || ry > fH + 8.0f) continue;
                        float cx = 0.0f;
                        COLORREF rowCol = row.is_header ? colSoftAcc : colWhite;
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

    struct ViewportCache {
        HDC dc = nullptr;
        HBITMAP bmp = nullptr;
        HBITMAP oldBmp = nullptr;
        int w = 0;
        int h = 0;
        uint64_t layoutVer = 0;
        float scrollY = -1.0f;
        COLORREF bg = 0;
        COLORREF acc = 0;
        int style = -1;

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
            w = h = 0;
            invalidate();
        }

        void ensureRendered(HDC refDC, const DocumentLayout& layout,
                            int reqW, int reqH, float curScroll,
                            COLORREF bgColor, COLORREF accColor, int chatStyle) {
            if (reqW <= 0 || reqH <= 0) return;

            if (dc && bmp && w == reqW && h == reqH &&
                layoutVer == layout.version &&
                std::abs(scrollY - curScroll) < 0.25f &&
                bg == bgColor && acc == accColor && style == chatStyle) {
                return;
            }

            if (!dc || w != reqW || h != reqH) {
                destroy();
                dc = CreateCompatibleDC(refDC);
                bmp = CreateCompatibleBitmap(refDC, reqW, reqH);
                oldBmp = (HBITMAP)SelectObject(dc, bmp);
                w = reqW;
                h = reqH;
            }

            layout.drawToDC(dc, reqW, reqH, curScroll, bgColor, accColor, chatStyle);
            layoutVer = layout.version;
            scrollY = curScroll;
            bg = bgColor;
            acc = accColor;
            style = chatStyle;
        }
    };
} // namespace QpMarkdown

class PaletteWindow {
public:
    static constexpr int RECENT_HDR_H = 24;
    static constexpr int DOCK_H = 44;
    static constexpr int MAX_INPUT_LINES = 4;
    static constexpr int MENU_ITEM_H = 34;
    static constexpr int MENU_W = 224;
    static constexpr int TIMER_ANIM = 1;
    static constexpr int TIMER_CARET = 2;
    static constexpr UINT WM_ANSWER_READY = WM_APP + 10;

    HWND hwnd = nullptr;
    AppConfig* config = nullptr;
    std::vector<std::unique_ptr<IPlugin>>* plugins = nullptr;
    AppContext ctx;

    std::wstring input_text;
    size_t caret_pos = 0;
    size_t sel_anchor = 0;
    std::optional<ChipInfo> active_chip;
    std::vector<SearchResult> results;
    int selected_idx = 0;
    std::wstring current_ghost;

    bool rename_mode = false;
    std::wstring rename_target_path;

    struct MenuAction {
        std::wstring label;
        std::function<void()> fn;
    };
    bool menu_open = false;
    int menu_idx = 0;
    std::vector<MenuAction> menu_items;
    RECT menu_box{};

    // Hybrid Quick-Dock items
    struct DockAction {
        std::wstring label;
        LineIcons::IconKind icon;
        std::function<void()> fn;
        RECT rc{};
    };
    std::vector<DockAction> dock_actions;
    int dock_selected_idx = 0;
    int dock_hover_idx = -1;

    // Inline Quick Answer / Chat state
    bool answer_open = false;
    std::wstring answer_title;
    std::wstring answer_body;
    std::mutex answer_mtx;
    QpMarkdown::DocumentLayout md_layout;
    QpMarkdown::ViewportCache chat_cache;
    float answer_scroll = 0.0f;
    float target_scroll = 0.0f;
    float answer_max_scroll = 0.0f;
    float answer_content_h = 0.0f;
    bool answer_auto_scroll = true;
    RECT answer_scroll_track{};
    bool dragging_scrollbar = false;

    // Persistent window backbuffer (eliminates per-frame HBITMAP allocation lag)
    HDC win_buf_dc = nullptr;
    HBITMAP win_buf_bmp = nullptr;
    HBITMAP win_buf_old = nullptr;
    int win_buf_w = 0;
    int win_buf_h = 0;

    int current_header_h = 58;
    float current_height = 58.0f;
    float target_height = 58.0f;
    float current_alpha = 0.0f;
    float sel_pill_y = 0.0f;
    bool sel_pill_init = false;
    bool rgn_dirty = true;
    bool caret_visible = true;
    bool is_visible = false;
    bool dragging_candidate = false;
    POINT drag_start_pt{};
    int drag_item_idx = -1;

    struct RowRect {
        int result_idx;
        RECT rc;
    };
    std::vector<RowRect> row_rects;
    RECT gear_rect{};

    ~PaletteWindow() { destroyBackbuffer(); }

    bool create(HINSTANCE hInst, AppConfig* cfg, std::vector<std::unique_ptr<IPlugin>>* plugList) {
        config = cfg;
        plugins = plugList;
        current_header_h = config->header_height;
        current_height = (float)config->header_height;
        target_height = (float)config->header_height;
        buildDockActions();

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"QuickPaletteWindowClass";
        RegisterClassExW(&wc);

        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int x = (sx - config->win_width) / 2;
        int y = (sy * config->y_offset_percent) / 100;

        hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
            wc.lpszClassName, L"QuickPalette",
            WS_POPUP,
            x, y, config->win_width, config->header_height,
            nullptr, nullptr, hInst, this
        );
        if (!hwnd) return false;

        applyAppearance();

        ctx.config = config;
        ctx.main_hwnd = hwnd;
        ctx.hide_palette = [this]() { hide(); };
        ctx.reload_config = [this]() {
            config->load();
            ShellUtils::setRunAtStartup(config->run_at_startup);
            applyAppearance();
            for (auto& p : *plugins) p->onConfigReload(ctx);
            updateQuery();
        };
        ctx.refresh_results = [this]() { updateQuery(); };
        ctx.show_answer_card = [this](const std::wstring& title, const std::wstring& body) {
            {
                std::lock_guard<std::mutex> lock(answer_mtx);
                answer_title = title;
                answer_body = body;
                answer_open = true;
                answer_auto_scroll = true;
            }
            PostMessageW(hwnd, WM_ANSWER_READY, 0, 0);
        };

        for (auto& p : *plugins) p->init(ctx);
        return true;
    }

    void applyAppearance() {
        ShellUtils::enableGlassEffect(hwnd, config->glass_blur, config->corner_radius);
        SetLayeredWindowAttributes(hwnd, RGB(1, 0, 1), (BYTE)config->opacity, LWA_COLORKEY | LWA_ALPHA);
        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int x = (sx - config->win_width) / 2;
        int y = (sy * config->y_offset_percent) / 100;
        SetWindowPos(hwnd, HWND_TOPMOST, x, y, config->win_width, (int)current_height, SWP_NOACTIVATE);
        ShellUtils::applyRoundedRegion(hwnd, config->win_width, (int)current_height, config->corner_radius);
        rgn_dirty = false;
        md_layout.invalidate();
        chat_cache.invalidate();
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void toggle() {
        if (is_visible) hide();
        else show();
    }

    void show() {
        input_text.clear();
        caret_pos = 0;
        sel_anchor = 0;
        active_chip.reset();
        results.clear();
        selected_idx = 0;
        dock_selected_idx = 0;
        dock_hover_idx = -1;
        sel_pill_init = false;
        current_ghost.clear();
        menu_open = false;
        rename_mode = false;
        rename_target_path.clear();
        dragging_scrollbar = false;
        md_layout.invalidate();
        chat_cache.invalidate();
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            target_scroll = 0.0f;
            answer_max_scroll = 0.0f;
            answer_auto_scroll = true;
        }

        current_header_h = config->header_height;
        int initialH = current_header_h + (isQuickDockVisible() ? (DOCK_H + 8) : 0);
        current_height = (float)initialH;
        target_height = (float)initialH;
        current_alpha = config->animations ? 0.0f : (float)config->opacity;

        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int x = (sx - config->win_width) / 2;
        int y = (sy * config->y_offset_percent) / 100;

        SetLayeredWindowAttributes(hwnd, RGB(1, 0, 1), (BYTE)current_alpha, LWA_COLORKEY | LWA_ALPHA);
        SetWindowPos(hwnd, HWND_TOPMOST, x, y, config->win_width, initialH, SWP_NOACTIVATE | SWP_HIDEWINDOW);
        ShellUtils::applyRoundedRegion(hwnd, config->win_width, initialH, config->corner_radius);
        rgn_dirty = false;

        is_visible = true;
        caret_visible = true;
        ShowWindow(hwnd, SW_SHOW);
        UpdateWindow(hwnd);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);

        SetTimer(hwnd, TIMER_ANIM, 16, nullptr);
        SetTimer(hwnd, TIMER_CARET, 530, nullptr);
    }

    void hide() {
        is_visible = false;
        menu_open = false;
        rename_mode = false;
        dragging_scrollbar = false;
        sel_pill_init = false;
        md_layout.invalidate();
        chat_cache.destroy();
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            target_scroll = 0.0f;
            answer_max_scroll = 0.0f;
        }
        if (plugins) {
            for (auto& p : *plugins) p->onPaletteHide();
        }
        KillTimer(hwnd, TIMER_ANIM);
        KillTimer(hwnd, TIMER_CARET);
        ShowWindow(hwnd, SW_HIDE);
    }

    void updateQuery() {
        bool keepChatActive = (active_chip.has_value() && active_chip->trigger == L"?");
        if (!keepChatActive) {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            target_scroll = 0.0f;
            answer_max_scroll = 0.0f;
            md_layout.invalidate();
            chat_cache.invalidate();
        }

        if (rename_mode) {
            current_header_h = computeHeaderHeight();
            target_height = (float)current_header_h;
            if (!config->animations) { current_height = target_height; resizeToCurrentHeight(true); }
            InvalidateRect(hwnd, nullptr, FALSE);
            return;
        }

        menu_open = false;
        results.clear();
        current_ghost.clear();

        if (!input_text.empty() || active_chip.has_value()) {
            for (auto& p : *plugins) {
                p->query(input_text, active_chip, results);
            }

            results.erase(std::remove_if(results.begin(), results.end(), [&](const SearchResult& r) {
                return !r.id.empty() && config->hidden_ids.count(r.id) > 0;
            }), results.end());

            if (results.empty() && !active_chip.has_value()) {
                std::wstring trimmed = AppConfig::trim(input_text);
                if (!trimmed.empty()) {
                    std::wstring label = L"Google";
                    std::wstring tmpl = L"https://www.google.com/search?q={q}";
                    COLORREF accent = RGB(66, 133, 244);

                    if (!config->bangs.empty()) {
                        const BangDef* def = &config->bangs[0];
                        for (const auto& b : config->bangs) {
                            if (toLower(b.trigger) == L"g") { def = &b; break; }
                        }
                        label = def->label;
                        tmpl = def->url_template;
                        accent = def->color;
                    }

                    SearchResult r;
                    r.id = L"fallback:web";
                    r.title = L"Search " + label + L" for \"" + trimmed + L"\"";
                    r.subtitle = L"";
                    r.category = L"Web";
                    r.badge = L"WEB";
                    r.score = 1;
                    r.accent = accent;
                    r.on_execute = [tmpl, trimmed]() {
                        std::wstring url = tmpl;
                        std::wstring encoded = ShellUtils::urlEncode(trimmed);
                        size_t pos = url.find(L"{q}");
                        if (pos != std::wstring::npos) url.replace(pos, 3, encoded);
                        else url += encoded;
                        if (url.find(L"://") == std::wstring::npos) url = L"https://" + url;
                        ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    };
                    results.push_back(std::move(r));
                }
            }

            for (auto& r : results) {
                r.score += config->getFrecencyBoost(input_text, r.id);
            }

            std::stable_sort(results.begin(), results.end(), [](const SearchResult& a, const SearchResult& b) {
                bool aWeb = (a.category == L"Web");
                bool bWeb = (b.category == L"Web");
                if (aWeb != bWeb) return !aWeb;
                return a.score > b.score;
            });

            if ((int)results.size() > config->max_results)
                results.resize(config->max_results);

            if (!input_text.empty() && !results.empty()) {
                std::wstring candidate = !results[0].ghost_text.empty() ? results[0].ghost_text : results[0].title;
                std::wstring lowIn = toLower(input_text);
                std::wstring lowCand = toLower(candidate);
                if (lowCand.size() > lowIn.size() && lowCand.rfind(lowIn, 0) == 0) {
                    current_ghost = candidate.substr(input_text.size());
                }
            }
        }

        if (results.empty()) sel_pill_init = false;
        selected_idx = results.empty() ? 0 : std::clamp(selected_idx, 0, (int)results.size() - 1);
        recalcTargetHeight();
        InvalidateRect(hwnd, nullptr, FALSE);
    }

private:
    void buildDockActions() {
        dock_actions.clear();
        dock_actions.push_back({ L"Ask AI", LineIcons::IconKind::Sparkles, [this]() {
            active_chip = ChipInfo{ L"?", L"Ask", RGB(167, 139, 250) };
            input_text.clear();
            caret_pos = sel_anchor = 0;
            updateQuery();
        } });
        dock_actions.push_back({ L"Calculator", LineIcons::IconKind::Calculator, [this]() {
            hide();
            ShellExecuteW(nullptr, L"open", L"calc.exe", nullptr, nullptr, SW_SHOWNORMAL);
        } });
        dock_actions.push_back({ L"Settings", LineIcons::IconKind::Gear, [this]() {
            openSettingsDirectly();
        } });
        dock_actions.push_back({ L"Lock PC", LineIcons::IconKind::Lock, [this]() {
            hide();
            LockWorkStation();
        } });
    }

    bool isQuickDockVisible() const {
        return config && config->launcher_style == 1 && !active_chip.has_value() && !rename_mode && !answer_open;
    }

    bool isRecentChatsMode() const {
        return !results.empty() && results[0].category == L"Recent Chats";
    }

    void destroyBackbuffer() {
        if (win_buf_dc) {
            if (win_buf_old) SelectObject(win_buf_dc, win_buf_old);
            if (win_buf_bmp) DeleteObject(win_buf_bmp);
            DeleteDC(win_buf_dc);
        }
        win_buf_dc = nullptr;
        win_buf_bmp = nullptr;
        win_buf_old = nullptr;
        win_buf_w = win_buf_h = 0;
    }

    HDC ensureBackbuffer(HDC refDC, int w, int h) {
        if (win_buf_dc && win_buf_bmp && win_buf_w == w && win_buf_h == h) {
            return win_buf_dc;
        }
        destroyBackbuffer();
        win_buf_dc = CreateCompatibleDC(refDC);
        win_buf_bmp = CreateCompatibleBitmap(refDC, w, h);
        win_buf_old = (HBITMAP)SelectObject(win_buf_dc, win_buf_bmp);
        win_buf_w = w;
        win_buf_h = h;
        return win_buf_dc;
    }

    bool hasSelection() const { return sel_anchor != caret_pos; }
    size_t selStart() const { return std::min(sel_anchor, caret_pos); }
    size_t selEnd() const { return std::max(sel_anchor, caret_pos); }

    void deleteSelection() {
        if (!hasSelection()) return;
        size_t a = selStart(), b = selEnd();
        input_text.erase(a, b - a);
        caret_pos = sel_anchor = a;
    }

    void insertTextAtCaret(const std::wstring& s) {
        if (hasSelection()) deleteSelection();
        input_text.insert(caret_pos, s);
        caret_pos += s.size();
        sel_anchor = caret_pos;
    }

    static std::wstring extractLatestReply(const std::wstring& transcript) {
        std::wstring marker;
        marker.push_back(QpMarkdown::kTurnMark);
        marker += L"AI";
        marker.push_back(QpMarkdown::kFieldMark);

        size_t pos = transcript.rfind(marker);
        if (pos == std::wstring::npos) return transcript;
        size_t start = pos + marker.size();
        size_t end = transcript.find(QpMarkdown::kTurnMark, start);
        return (end == std::wstring::npos) ? transcript.substr(start) : transcript.substr(start, end - start);
    }

    // ==================== THEMED CONTEXT MENU ====================
    void openThemedContextMenu(int idx) {
        if (idx < 0 || idx >= (int)results.size()) return;
        selected_idx = idx;
        menu_items.clear();
        menu_idx = 0;

        const SearchResult item = results[idx];
        bool isFile = (item.category == L"Files");
        bool isApp  = (item.category == L"Apps");
        bool isWeb  = (item.category == L"Web");
        bool isCalc = (item.category == L"Calculator");
        bool isHist = (item.category == L"Recent Chats");
        bool realFile = ShellUtils::isRealFilePath(item.shell_path);
        bool isDir    = ShellUtils::isDirectoryPath(item.shell_path);

        if (isHist) {
            menu_items.push_back({ L"Continue Chat", [this, item]() {
                if (item.on_execute) item.on_execute();
            } });
            if (item.on_delete) {
                auto delFn = item.on_delete;
                menu_items.push_back({ L"Delete Chat", [this, delFn]() {
                    menu_open = false;
                    delFn();
                } });
            }
        } else if (isCalc) {
            menu_items.push_back({ L"Copy Result", [this, item]() { hide(); if (item.on_execute) item.on_execute(); } });
        } else if (isWeb) {
            menu_items.push_back({ L"Open in Browser", [this, item]() { hide(); if (item.on_execute) item.on_execute(); } });
        } else {
            menu_items.push_back({ L"Open", [this, item]() {
                if (!item.keep_open) hide();
                if (item.on_execute) item.on_execute();
            } });
        }

        if (isFile && realFile) {
            std::wstring p = item.shell_path;
            if (!isDir) {
                menu_items.push_back({ L"Open With...", [this, p]() { hide(); ShellUtils::openWithDialog(p); } });
            }
            menu_items.push_back({ L"Open File Location",   [this, p]() { hide(); ShellUtils::openFileLocation(p); } });
            menu_items.push_back({ L"Rename",               [this, p]() { startInlineRename(p); } });
            menu_items.push_back({ L"Delete (Recycle Bin)", [this, p]() {
                ShellUtils::deleteToRecycleBin(hwnd, p);
                menu_open = false;
                if (ctx.reload_config) ctx.reload_config();
            } });
            menu_items.push_back({ L"Properties",           [this, p]() { hide(); ShellUtils::showFileProperties(hwnd, p); } });
            menu_items.push_back({ L"Windows Shell Menu...", [this, p]() {
                menu_open = false;
                POINT pt; GetCursorPos(&pt);
                ShellUtils::showContextMenu(hwnd, p, pt);
            } });
        } else if (isApp) {
            std::wstring p = item.shell_path;
            if (realFile) {
                menu_items.push_back({ L"Run as Administrator", [this, p]() { hide(); ShellUtils::runAsAdmin(p); } });
                menu_items.push_back({ L"Open File Location",   [this, p]() { hide(); ShellUtils::openFileLocation(p); } });
                menu_items.push_back({ L"Properties",           [this, p]() { hide(); ShellUtils::showFileProperties(hwnd, p); } });
            } else {
                menu_items.push_back({ L"App Settings", [this]() {
                    hide();
                    ShellExecuteW(nullptr, L"open", L"ms-settings:appsfeatures", nullptr, nullptr, SW_SHOWNORMAL);
                } });
            }
        }

        if (!isHist && !item.id.empty() && item.id != L"calc:result" &&
            item.id != L"fallback:web" && item.id != L"qa:ask") {
            std::wstring id = item.id;
            menu_items.push_back({ L"Hide from QuickPalette", [this, id]() {
                config->hidden_ids.insert(id);
                config->save();
                menu_open = false;
                updateQuery();
            } });
        }

        menu_open = !menu_items.empty();
        recalcTargetHeight();
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    void executeMenuAction() {
        if (!menu_open || menu_idx < 0 || menu_idx >= (int)menu_items.size()) return;
        auto fn = menu_items[menu_idx].fn;
        menu_open = false;
        if (fn) fn();
    }

    void startInlineRename(const std::wstring& path) {
        menu_open = false;
        rename_mode = true;
        rename_target_path = path;
        active_chip = ChipInfo{ L"rename", L"Rename", config->accent_color };
        input_text = std::filesystem::path(path).filename().wstring();
        sel_anchor = 0;
        caret_pos = input_text.size();
        results.clear();
        updateQuery();
    }

    void commitInlineRename() {
        std::wstring newName = AppConfig::trim(input_text);
        if (!newName.empty()) {
            ShellUtils::renamePath(rename_target_path, newName);
        }
        rename_mode = false;
        rename_target_path.clear();
        active_chip.reset();
        input_text.clear();
        caret_pos = sel_anchor = 0;
        if (ctx.reload_config) ctx.reload_config();
    }

    float getRowTopY(int rowIndex) const {
        float y = (float)current_header_h + 6.0f;
        if (isQuickDockVisible()) y += (float)DOCK_H;
        if (isRecentChatsMode())  y += (float)RECENT_HDR_H;
        y += (float)(rowIndex * config->row_height);
        return y;
    }

    void recalcTargetHeight() {
        current_header_h = computeHeaderHeight();

        bool isAns = false;
        std::wstring bodyCopy;
        bool autoScroll = false;
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            isAns = answer_open;
            if (isAns) {
                bodyCopy = answer_body;
                autoScroll = answer_auto_scroll;
            }
        }
        if (isAns) {
            int sy = GetSystemMetrics(SM_CYSCREEN);
            int topY = (sy * config->y_offset_percent) / 100;
            int maxBodyH = std::clamp(sy - topY - current_header_h - 80, 240, 540);

            float contentW = std::max(160.0f, (float)config->win_width - 52.0f);
            float baseFontPx = std::max(12.0f, (float)config->font_size - 2.0f);

            HDC hdc = GetDC(hwnd);
            if (hdc) {
                md_layout.ensureBuilt(hdc, bodyCopy, contentW, baseFontPx, config->chat_style);
                ReleaseDC(hwnd, hdc);
            }

            float contentH = std::max(44.0f, md_layout.total_height);
            int viewH = std::clamp((int)std::ceil(contentH), 64, maxBodyH);

            answer_content_h = contentH;
            answer_max_scroll = std::max(0.0f, contentH - (float)viewH);
            if (autoScroll) {
                float latestSpan = contentH - md_layout.last_turn_y;
                if (latestSpan > (float)viewH && md_layout.last_turn_y > 0.0f) {
                    target_scroll = std::clamp(md_layout.last_turn_y, 0.0f, answer_max_scroll);
                } else {
                    target_scroll = answer_max_scroll;
                }
                answer_scroll = target_scroll;
                std::lock_guard<std::mutex> lock(answer_mtx);
                answer_auto_scroll = false;
            } else {
                target_scroll = std::clamp(target_scroll, 0.0f, answer_max_scroll);
                answer_scroll = std::clamp(answer_scroll, 0.0f, answer_max_scroll);
            }

            target_height = (float)(current_header_h + viewH + 22);
            if (!config->animations) {
                current_height = target_height;
                resizeToCurrentHeight(true);
            }
            return;
        }

        int h = current_header_h;
        bool dockVis = isQuickDockVisible();
        if (dockVis) h += DOCK_H + 8;

        if (!results.empty()) {
            h += (dockVis ? 2 : 10);
            if (isRecentChatsMode()) h += RECENT_HDR_H;
            h += (int)results.size() * config->row_height;
            h += 10;
        }

        if (menu_open && !menu_items.empty()) {
            int menuH = (int)menu_items.size() * MENU_ITEM_H + 12;
            int minH = current_header_h + menuH + 16;
            if (h < minH) h = minH;
        }

        target_height = (float)h;
        if (!config->animations) {
            current_height = target_height;
            resizeToCurrentHeight(true);
        }
    }

    static float measureTextW(Gdiplus::Graphics& g, const Gdiplus::Font& font,
                              const Gdiplus::StringFormat& fmt, const std::wstring& s) {
        return QpMarkdown::measureAdvanceW(g, font, fmt, s);
    }

    struct WrappedLine {
        std::wstring text;
        size_t start_idx;
    };

    static std::vector<WrappedLine> wrapInputLines(
        Gdiplus::Graphics& g, const Gdiplus::Font& font,
        const Gdiplus::StringFormat& fmt, const std::wstring& text, float maxW) {

        std::vector<WrappedLine> lines;
        if (text.empty()) {
            lines.push_back({ L"", 0 });
            return lines;
        }

        if (text.find(L'\n') == std::wstring::npos && text.find(L'\r') == std::wstring::npos &&
            measureTextW(g, font, fmt, text) <= maxW) {
            lines.push_back({ text, 0 });
            return lines;
        }

        std::wstring cur;
        size_t lineStart = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            wchar_t c = text[i];
            if (c == L'\r') continue;
            if (c == L'\n') {
                lines.push_back({ cur, lineStart });
                cur.clear();
                lineStart = i + 1;
                continue;
            }
            cur.push_back(c);
            if (cur.size() > 1 && measureTextW(g, font, fmt, cur) > maxW) {
                size_t brk = cur.find_last_of(L" \\/", cur.size() - 2);
                if (brk != std::wstring::npos && brk > 0) {
                    lines.push_back({ cur.substr(0, brk + 1), lineStart });
                    lineStart += (brk + 1);
                    cur = cur.substr(brk + 1);
                } else {
                    cur.pop_back();
                    lines.push_back({ cur, lineStart });
                    lineStart = i;
                    cur.assign(1, c);
                }
            }
        }
        lines.push_back({ cur, lineStart });

        if ((int)lines.size() > MAX_INPUT_LINES) {
            lines.erase(lines.begin(), lines.end() - MAX_INPUT_LINES);
        }
        return lines;
    }

    int computeHeaderHeight() {
        if (input_text.empty()) return config->header_height;
        HDC hdc = GetDC(hwnd);
        if (!hdc) return config->header_height;

        int computedH = config->header_height;
        {
            Gdiplus::Graphics g(hdc);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            float fInput = (float)config->font_size;
            Gdiplus::FontFamily fontFam(L"Segoe UI");
            Gdiplus::Font inputFont(&fontFam, fInput, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font chipFont(&fontFam, std::max(11.0f, fInput - 3.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

            float cursorX = 50.0f;
            if (active_chip.has_value()) {
                Gdiplus::RectF box;
                g.MeasureString(active_chip->label.c_str(), -1, &chipFont, Gdiplus::PointF(0, 0), &box);
                cursorX += (box.Width + 20.0f) + 10.0f;
            }

            float rightReserve = answer_open ? 168.0f : 54.0f;
            float availW = std::max(120.0f, (float)config->win_width - cursorX - rightReserve);
            Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
            QpMarkdown::configureTypographicFormat(fmt);

            auto lines = wrapInputLines(g, inputFont, fmt, input_text, availW);
            if (lines.size() > 1) {
                float lineH = fInput * 1.4f;
                computedH = config->header_height + (int)std::ceil((lines.size() - 1) * lineH);
            }
        }
        ReleaseDC(hwnd, hdc);
        return computedH;
    }

    // Only rebuild Win32 HRGN when animation settles to prevent DWM blur stutter
    void resizeToCurrentHeight(bool applyRgn) {
        RECT rc;
        GetWindowRect(hwnd, &rc);
        int newH = std::max(config->header_height, (int)std::round(current_height));
        SetWindowPos(hwnd, HWND_TOPMOST, rc.left, rc.top, config->win_width, newH,
            SWP_NOACTIVATE | SWP_NOZORDER);
        if (applyRgn) {
            ShellUtils::applyRoundedRegion(hwnd, config->win_width, newH, config->corner_radius);
            rgn_dirty = false;
        } else {
            rgn_dirty = true;
        }
    }

    void executeSelected() {
        if (rename_mode) {
            commitInlineRename();
            return;
        }
        if (menu_open) {
            executeMenuAction();
            return;
        }

        // Hybrid Quick-Dock keyboard execution when input box is empty
        if (isQuickDockVisible() && input_text.empty() && results.empty()) {
            if (dock_selected_idx >= 0 && dock_selected_idx < (int)dock_actions.size()) {
                auto fn = dock_actions[dock_selected_idx].fn;
                if (fn) fn();
            }
            return;
        }

        // Ask / Chat Mode
        if (active_chip.has_value() && active_chip->trigger == L"?") {
            std::wstring trimmed = AppConfig::trim(input_text);
            if (!trimmed.empty()) {
                if (!results.empty() && results[0].on_execute) {
                    auto fn = results[0].on_execute;
                    input_text.clear();
                    caret_pos = 0;
                    sel_anchor = 0;
                    fn();
                    updateQuery();
                }
                return;
            }
            // Empty input & no open chat -> open the selected Recent Chat
            bool isAns = false;
            {
                std::lock_guard<std::mutex> lock(answer_mtx);
                isAns = answer_open;
            }
            if (!isAns && selected_idx >= 0 && selected_idx < (int)results.size() && results[selected_idx].on_execute) {
                auto fn = results[selected_idx].on_execute;
                fn();
            }
            return;
        }

        if (selected_idx >= 0 && selected_idx < (int)results.size()) {
            auto fn = results[selected_idx].on_execute;
            bool keepOpen = results[selected_idx].keep_open;
            if (!active_chip.has_value() && !results[selected_idx].id.empty()) {
                config->recordUsage(input_text, results[selected_idx].id);
                config->save();
            }
            if (!keepOpen) hide();
            if (fn) fn();
        }
    }

    void openSettingsDirectly() {
        rename_mode = false;
        menu_open = false;
        md_layout.invalidate();
        chat_cache.invalidate();
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
        }
        input_text = L"settings";
        caret_pos = sel_anchor = input_text.size();
        active_chip.reset();
        updateQuery();
        for (size_t i = 0; i < results.size(); ++i) {
            if (results[i].id == L"internal:settings_gui") {
                selected_idx = (int)i;
                executeSelected();
                return;
            }
        }
    }

    static void addRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
        QpMarkdown::addRoundedPath(path, x, y, w, h, r);
    }

    void paint(HDC hdc) {
        RECT rc;
        GetClientRect(hwnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (w <= 0 || h <= 0) return;

        HDC memDC = ensureBackbuffer(hdc, w, h);

        bool isAns = false;
        std::wstring tCopy, bCopy;
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            isAns = answer_open;
            if (isAns) {
                tCopy = answer_title;
                bCopy = answer_body;
            }
        }

        int hdrH = current_header_h;
        RECT chatClipRc{ 0, 0, 0, 0 };

        if (isAns) {
            int clipX = 20;
            int clipY = hdrH + 10;
            int clipW = std::max(140, w - 48);
            int clipH = std::max(24, h - hdrH - 22);
            chatClipRc = { clipX, clipY, clipX + clipW, clipY + clipH };

            float baseMdFont = std::max(12.0f, (float)config->font_size - 2.0f);
            md_layout.ensureBuilt(memDC, bCopy, (float)clipW, baseMdFont, config->chat_style);
            answer_content_h = std::max(44.0f, md_layout.total_height);
            answer_max_scroll = std::max(0.0f, answer_content_h - (float)clipH);
            target_scroll = std::clamp(target_scroll, 0.0f, answer_max_scroll);
            answer_scroll = std::clamp(answer_scroll, 0.0f, answer_max_scroll);

            chat_cache.ensureRendered(memDC, md_layout, clipW, clipH,
                answer_scroll, config->bg_color, config->accent_color, config->chat_style);
        }

        {
            Gdiplus::Graphics g(memDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            BYTE bgR = GetRValue(config->bg_color);
            BYTE bgG = GetGValue(config->bg_color);
            BYTE bgB = GetBValue(config->bg_color);
            BYTE acR = GetRValue(config->accent_color);
            BYTE acG = GetGValue(config->accent_color);
            BYTE acB = GetBValue(config->accent_color);

            Gdiplus::SolidBrush keyBrush(Gdiplus::Color(255, 1, 0, 1));
            g.FillRectangle(&keyBrush, 0, 0, w, h);

            Gdiplus::GraphicsPath borderPath;
            addRoundedRect(borderPath, 0.5f, 0.5f, (float)w - 1.5f, (float)h - 1.5f, (float)config->corner_radius);
            Gdiplus::SolidBrush bgBrush(Gdiplus::Color(255, bgR, bgG, bgB));
            g.FillPath(&bgBrush, &borderPath);

            Gdiplus::Pen borderPen(Gdiplus::Color(55, 255, 255, 255), 1.0f);
            g.DrawPath(&borderPen, &borderPath);

            float fInput = (float)config->font_size;
            float fTitle = std::max(12.0f, fInput - 1.5f);
            float fSub   = std::max(10.5f, fInput - 4.0f);

            Gdiplus::FontFamily fontFam(L"Segoe UI");
            Gdiplus::Font inputFont(&fontFam, fInput, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font chipFont(&fontFam, std::max(11.0f, fInput - 3.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font titleFont(&fontFam, fTitle, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font subFont(&fontFam, fSub, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font metaFont(&fontFam, 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font catFont(&fontFam, 10.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font dockFont(&fontFam, 12.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font menuFont(&fontFam, 13.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

            Gdiplus::SolidBrush whiteBrush(Gdiplus::Color(255, 242, 244, 250));
            Gdiplus::SolidBrush mutedBrush(Gdiplus::Color(255, 136, 142, 158));
            Gdiplus::SolidBrush softBrush(Gdiplus::Color(255, 175, 182, 198));
            Gdiplus::SolidBrush ghostBrush(Gdiplus::Color(145, 145, 150, 165));

            int baseHdrH = config->header_height;
            float midY = baseHdrH / 2.0f;

            // Minimalist vector Search icon
            LineIcons::draw(g, LineIcons::IconKind::Search, 20.0f, midY - 9.0f, 18.0f,
                Gdiplus::Color(235, acR, acG, acB), 1.7f);

            // Minimalist vector Gear icon on the right
            gear_rect = { w - 44, (int)(midY - 15), w - 14, (int)(midY + 15) };
            LineIcons::draw(g, LineIcons::IconKind::Gear, (float)gear_rect.left + 7.0f, midY - 8.5f, 17.0f,
                Gdiplus::Color(185, 160, 168, 185), 1.4f);

            // Compact model pill in header when chat is active
            float rightReserve = 52.0f;
            if (isAns && !tCopy.empty()) {
                Gdiplus::RectF tagBox;
                g.MeasureString(tCopy.c_str(), -1, &metaFont, Gdiplus::PointF(0, 0), &tagBox);
                float tagW = std::min(160.0f, tagBox.Width + 16.0f);
                float tagH = 22.0f;
                float tagX = (float)gear_rect.left - tagW - 8.0f;
                float tagY = midY - tagH / 2.0f;

                Gdiplus::GraphicsPath tagPath;
                addRoundedRect(tagPath, tagX, tagY, tagW, tagH, 6.0f);
                Gdiplus::SolidBrush tagBg(Gdiplus::Color(16, 255, 255, 255));
                g.FillPath(&tagBg, &tagPath);
                Gdiplus::Pen tagPen(Gdiplus::Color(35, 255, 255, 255), 1.0f);
                g.DrawPath(&tagPen, &tagPath);

                Gdiplus::StringFormat tagSf;
                tagSf.SetAlignment(Gdiplus::StringAlignmentCenter);
                tagSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                tagSf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                tagSf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
                g.DrawString(tCopy.c_str(), -1, &metaFont,
                    Gdiplus::RectF(tagX + 4.0f, tagY, tagW - 8.0f, tagH), &tagSf, &softBrush);

                rightReserve = (float)w - tagX + 10.0f;
            }

            float cursorX = 50.0f;
            float textY = midY - (fInput * 0.68f);

            if (active_chip.has_value()) {
                Gdiplus::RectF box;
                g.MeasureString(active_chip->label.c_str(), -1, &chipFont, Gdiplus::PointF(0, 0), &box);
                float chipW = box.Width + 20.0f;
                float chipH = 26.0f;
                float chipY = (baseHdrH - chipH) / 2.0f;

                Gdiplus::GraphicsPath chipPath;
                addRoundedRect(chipPath, cursorX, chipY, chipW, chipH, 8.0f);
                Gdiplus::SolidBrush chipBg(Gdiplus::Color(
                    225, GetRValue(active_chip->color), GetGValue(active_chip->color), GetBValue(active_chip->color)));
                g.FillPath(&chipBg, &chipPath);

                Gdiplus::StringFormat cSf;
                cSf.SetAlignment(Gdiplus::StringAlignmentCenter);
                cSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                g.DrawString(active_chip->label.c_str(), -1, &chipFont,
                    Gdiplus::RectF(cursorX, chipY, chipW, chipH), &cSf, &whiteBrush);

                cursorX += chipW + 10.0f;
            }

            Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
            QpMarkdown::configureTypographicFormat(fmt);
            float availW = std::max(100.0f, (float)w - cursorX - rightReserve);

            if (input_text.empty() && !active_chip.has_value()) {
                g.DrawString(L"Search or type ? to ask...", -1, &inputFont,
                    Gdiplus::RectF(cursorX, textY, availW, fInput * 1.5f), &fmt, &mutedBrush);
                if (caret_visible && !menu_open) {
                    Gdiplus::Pen caretPen(Gdiplus::Color(255, acR, acG, acB), 1.8f);
                    g.DrawLine(&caretPen, cursorX, textY + 1.0f, cursorX, textY + fInput * 1.25f);
                }
            } else {
                float lineH = fInput * 1.4f;
                auto lines = wrapInputLines(g, inputFont, fmt, input_text, availW);

                size_t sA = selStart(), sB = selEnd();
                float caretDrawX = cursorX;
                float caretDrawY = textY;

                float curY = textY;
                for (size_t i = 0; i < lines.size(); ++i) {
                    const auto& ln = lines[i];
                    size_t lnStart = ln.start_idx;
                    size_t lnEnd = ln.start_idx + ln.text.size();

                    if (sA != sB && sB > lnStart && sA < lnEnd) {
                        size_t hs = std::max(sA, lnStart) - lnStart;
                        size_t he = std::min(sB, lnEnd) - lnStart;
                        float x1 = cursorX + measureTextW(g, inputFont, fmt, ln.text.substr(0, hs));
                        float x2 = cursorX + measureTextW(g, inputFont, fmt, ln.text.substr(0, he));
                        Gdiplus::SolidBrush selFill(Gdiplus::Color(105, acR, acG, acB));
                        g.FillRectangle(&selFill, x1, curY, std::max(2.0f, x2 - x1), fInput * 1.32f);
                    }

                    if (!ln.text.empty()) {
                        g.DrawString(ln.text.c_str(), -1, &inputFont,
                            Gdiplus::RectF(cursorX, curY, availW + 20.0f, lineH + 8.0f), &fmt, &whiteBrush);
                    }

                    if (caret_pos >= lnStart && caret_pos <= lnEnd) {
                        caretDrawX = cursorX + measureTextW(g, inputFont, fmt, ln.text.substr(0, caret_pos - lnStart));
                        caretDrawY = curY;
                    }

                    if (i + 1 < lines.size()) curY += lineH;
                }

                if (input_text.empty() && active_chip.has_value() && active_chip->trigger == L"?") {
                    const wchar_t* ph = isAns ? L"Ask a follow-up..." : L"Type to start a new chat...";
                    g.DrawString(ph, -1, &inputFont,
                        Gdiplus::RectF(cursorX + 4.0f, textY, availW, lineH + 8.0f), &fmt, &mutedBrush);
                } else if (!current_ghost.empty() && !isAns && lines.size() == 1 && caret_pos == input_text.size() && !hasSelection()) {
                    float lastW = measureTextW(g, inputFont, fmt, lines[0].text);
                    float ghostW = measureTextW(g, inputFont, fmt, current_ghost);
                    if (lastW + ghostW <= availW) {
                        g.DrawString(current_ghost.c_str(), -1, &inputFont,
                            Gdiplus::RectF(cursorX + lastW, textY, availW - lastW + 10.0f, lineH + 8.0f), &fmt, &ghostBrush);
                    }
                }

                if (caret_visible && !menu_open) {
                    Gdiplus::Pen caretPen(Gdiplus::Color(255, acR, acG, acB), 1.8f);
                    g.DrawLine(&caretPen, caretDrawX, caretDrawY + 1.0f, caretDrawX, caretDrawY + fInput * 1.25f);
                }
            }

            // Ultra-subtle hairline separating header only when body content is visible
            bool hasBody = isAns || isQuickDockVisible() || !results.empty();
            if (hasBody) {
                Gdiplus::Pen divPen(Gdiplus::Color(24, 255, 255, 255), 1.0f);
                g.DrawLine(&divPen, 16, hdrH, w - 16, hdrH);
            }

            row_rects.clear();
            answer_scroll_track = { 0, 0, 0, 0 };

            // Hybrid Quick-Dock horizontal action pills
            if (isQuickDockVisible()) {
                float dx = 16.0f;
                float dy = (float)hdrH + 10.0f;
                float chipH = 30.0f;
                bool keyboardOnDock = input_text.empty() && results.empty();

                for (int i = 0; i < (int)dock_actions.size(); ++i) {
                    auto& act = dock_actions[i];
                    Gdiplus::RectF lblBox;
                    g.MeasureString(act.label.c_str(), -1, &dockFont, Gdiplus::PointF(0, 0), &lblBox);
                    float chipW = std::round(lblBox.Width) + 38.0f;
                    if (dx + chipW > (float)w - 16.0f) {
                        act.rc = { 0, 0, 0, 0 };
                        continue;
                    }
                    act.rc = { (LONG)dx, (LONG)dy, (LONG)(dx + chipW), (LONG)(dy + chipH) };

                    bool active = (keyboardOnDock && i == dock_selected_idx) || (i == dock_hover_idx);
                    Gdiplus::GraphicsPath cp;
                    addRoundedRect(cp, dx, dy, chipW, chipH, 15.0f);
                    if (active) {
                        Gdiplus::SolidBrush cBg(Gdiplus::Color(55, acR, acG, acB));
                        g.FillPath(&cBg, &cp);
                        Gdiplus::Pen cPen(Gdiplus::Color(115, acR, acG, acB), 1.0f);
                        g.DrawPath(&cPen, &cp);
                    } else {
                        Gdiplus::SolidBrush cBg(Gdiplus::Color(14, 255, 255, 255));
                        g.FillPath(&cBg, &cp);
                        Gdiplus::Pen cPen(Gdiplus::Color(28, 255, 255, 255), 1.0f);
                        g.DrawPath(&cPen, &cp);
                    }

                    Gdiplus::Color icCol = active
                        ? Gdiplus::Color(255, acR, acG, acB)
                        : Gdiplus::Color(210, 185, 192, 208);
                    LineIcons::draw(g, act.icon, dx + 11.0f, dy + 8.0f, 14.0f, icCol, 1.4f);

                    Gdiplus::StringFormat dSf;
                    dSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    g.DrawString(act.label.c_str(), -1, &dockFont,
                        Gdiplus::RectF(dx + 29.0f, dy, chipW - 34.0f, chipH), &dSf, &whiteBrush);

                    dx += chipW + 8.0f;
                }
            }

            if (isAns) {
                // Thin minimal scrollbar on the far right edge
                if (answer_max_scroll > 1.0f && answer_content_h > 1.0f) {
                    float trackX = (float)w - 11.0f;
                    float trackY = (float)chatClipRc.top;
                    float trackH = (float)(chatClipRc.bottom - chatClipRc.top);
                    answer_scroll_track = { (LONG)(trackX - 8.0f), (LONG)trackY, (LONG)(trackX + 10.0f), (LONG)(trackY + trackH) };

                    float thumbH = std::max(28.0f, trackH * (trackH / answer_content_h));
                    float ratio = std::clamp(answer_scroll / answer_max_scroll, 0.0f, 1.0f);
                    float thumbY = trackY + ratio * (trackH - thumbH);

                    Gdiplus::SolidBrush thumbBr(Gdiplus::Color(dragging_scrollbar ? 210 : 115, acR, acG, acB));
                    Gdiplus::GraphicsPath thumbPath;
                    addRoundedRect(thumbPath, trackX, thumbY, 4.0f, thumbH, 2.0f);
                    g.FillPath(&thumbBr, &thumbPath);
                }
            } else if (!results.empty()) {
                float y = (float)hdrH + (isQuickDockVisible() ? (float)(DOCK_H + 6) : 8.0f);
                int rowH = config->row_height;
                float pillRadius = std::min(10.0f, (float)std::max(6, config->corner_radius - 2));
                bool recentMode = isRecentChatsMode();

                if (recentMode) {
                    g.DrawString(L"RECENT CHATS", -1, &catFont, Gdiplus::PointF(22.0f, y + 4.0f), &mutedBrush);
                    y += (float)RECENT_HDR_H;
                }

                // Snap floating selection pill on first paint
                float targetPillY = y + (float)(selected_idx * rowH);
                if (!sel_pill_init || !config->animations) {
                    sel_pill_y = targetPillY;
                    sel_pill_init = true;
                }

                // Draw smooth sliding floating selection pill behind the active row
                COLORREF pillTint = (recentMode || (active_chip.has_value() && active_chip->trigger == L"?"))
                    ? RGB(167, 139, 250)
                    : config->accent_color;
                BYTE pr = GetRValue(pillTint), pg = GetGValue(pillTint), pb = GetBValue(pillTint);

                Gdiplus::RectF pillBox(12.0f, sel_pill_y + 2.0f, (float)w - 24.0f, (float)rowH - 4.0f);
                Gdiplus::GraphicsPath selPath;
                addRoundedRect(selPath, pillBox.X, pillBox.Y, pillBox.Width, pillBox.Height, pillRadius);
                Gdiplus::SolidBrush selBg(Gdiplus::Color(48, pr, pg, pb));
                g.FillPath(&selBg, &selPath);
                Gdiplus::Pen selBorder(Gdiplus::Color(92, pr, pg, pb), 1.0f);
                g.DrawPath(&selBorder, &selPath);

                Gdiplus::StringFormat trimSf;
                trimSf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                trimSf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

                Gdiplus::StringFormat rightSf;
                rightSf.SetAlignment(Gdiplus::StringAlignmentFar);
                rightSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                rightSf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

                for (int i = 0; i < (int)results.size(); ++i) {
                    const auto& item = results[i];
                    Gdiplus::RectF rowBox(12.0f, y + 2.0f, (float)w - 24.0f, (float)rowH - 4.0f);
                    row_rects.push_back({ i, { (LONG)rowBox.X, (LONG)rowBox.Y, (LONG)(rowBox.X + rowBox.Width), (LONG)(rowBox.Y + rowBox.Height) } });

                    bool sel = (i == selected_idx);

                    // Minimalist Lucide-style vector line icon on the left
                    LineIcons::IconKind iconKind = LineIcons::resolve(item.category, item.badge, item.title, item.shell_path);
                    float iconSz = 16.5f;
                    float iconX = rowBox.X + 16.0f;
                    float iconY = rowBox.Y + (rowBox.Height - iconSz) / 2.0f;
                    Gdiplus::Color iconCol = sel
                        ? Gdiplus::Color(255, 240, 244, 252)
                        : Gdiplus::Color(195, 165, 172, 190);
                    LineIcons::draw(g, iconKind, iconX, iconY, iconSz, iconCol, 1.45f);

                    // Right-aligned quiet label + subtle arrow on selected row
                    std::wstring rightText = recentMode
                        ? item.subtitle
                        : LineIcons::friendlyTypeLabel(item.category, item.badge);

                    float rightMargin = 14.0f;
                    if (sel) {
                        LineIcons::draw(g, LineIcons::IconKind::ArrowRight,
                            rowBox.X + rowBox.Width - 28.0f, rowBox.Y + (rowBox.Height - 13.0f) / 2.0f,
                            13.0f, Gdiplus::Color(225, pr, pg, pb), 1.5f);
                        rightMargin = 34.0f;
                    }

                    float rightLabelW = 0.0f;
                    if (!rightText.empty()) {
                        Gdiplus::RectF rBox;
                        g.MeasureString(rightText.c_str(), -1, &metaFont, Gdiplus::PointF(0, 0), &rBox);
                        rightLabelW = std::min(160.0f, rBox.Width + 10.0f);
                        g.DrawString(rightText.c_str(), -1, &metaFont,
                            Gdiplus::RectF(rowBox.X + rowBox.Width - rightMargin - rightLabelW, rowBox.Y,
                                rightLabelW, rowBox.Height),
                            &rightSf, sel ? &softBrush : &mutedBrush);
                    }

                    float textLeft = rowBox.X + 46.0f;
                    float textMaxW = std::max(80.0f, rowBox.Width - 46.0f - rightMargin - rightLabelW - 12.0f);

                    bool showTwoLines = (!recentMode && !item.subtitle.empty());
                    if (!showTwoLines) {
                        Gdiplus::StringFormat cTrim(&trimSf);
                        cTrim.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                        g.DrawString(item.title.c_str(), -1, &titleFont,
                            Gdiplus::RectF(textLeft, rowBox.Y, textMaxW, rowBox.Height), &cTrim, &whiteBrush);
                    } else {
                        g.DrawString(item.title.c_str(), -1, &titleFont,
                            Gdiplus::RectF(textLeft, rowBox.Y + rowBox.Height * 0.10f, textMaxW, fTitle * 1.4f),
                            &trimSf, &whiteBrush);
                        g.DrawString(item.subtitle.c_str(), -1, &subFont,
                            Gdiplus::RectF(textLeft, rowBox.Y + rowBox.Height * 0.54f, textMaxW, fSub * 1.4f),
                            &trimSf, &mutedBrush);
                    }

                    y += (float)rowH;
                }
            }

            // Integrated Themed Context Menu Overlay
            if (menu_open && !menu_items.empty()) {
                int mH = (int)menu_items.size() * MENU_ITEM_H + 12;
                int mX = w - MENU_W - 18;
                int mY = hdrH + 8;

                for (const auto& rr : row_rects) {
                    if (rr.result_idx == selected_idx) {
                        mY = rr.rc.top;
                        break;
                    }
                }
                if (mY + mH > h - 8) {
                    mY = std::max(hdrH + 8, h - mH - 8);
                }

                menu_box = { mX, mY, mX + MENU_W, mY + mH };

                Gdiplus::SolidBrush dimBr(Gdiplus::Color(65, 0, 0, 0));
                g.FillRectangle(&dimBr, 0, hdrH + 1, w, h - hdrH - 1);

                float mRad = std::min(10.0f, (float)std::max(6, config->corner_radius));
                Gdiplus::GraphicsPath mPath;
                addRoundedRect(mPath, (float)mX, (float)mY, (float)MENU_W, (float)mH, mRad);

                BYTE mR = (BYTE)std::min(255, (int)bgR + 12);
                BYTE mG = (BYTE)std::min(255, (int)bgG + 12);
                BYTE mB = (BYTE)std::min(255, (int)bgB + 14);
                Gdiplus::SolidBrush mBg(Gdiplus::Color(252, mR, mG, mB));
                g.FillPath(&mBg, &mPath);

                Gdiplus::Pen mBorder(Gdiplus::Color(85, acR, acG, acB), 1.0f);
                g.DrawPath(&mBorder, &mPath);

                for (int i = 0; i < (int)menu_items.size(); ++i) {
                    float iy = (float)(mY + 6 + i * MENU_ITEM_H);
                    if (i == menu_idx) {
                        Gdiplus::GraphicsPath hPath;
                        addRoundedRect(hPath, (float)(mX + 6), iy, (float)(MENU_W - 12), (float)(MENU_ITEM_H - 2), 7.0f);
                        Gdiplus::SolidBrush hBg(Gdiplus::Color(68, acR, acG, acB));
                        g.FillPath(&hBg, &hPath);
                    }
                    Gdiplus::StringFormat mSf;
                    mSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    g.DrawString(menu_items[i].label.c_str(), -1, &menuFont,
                        Gdiplus::RectF((float)(mX + 16), iy, (float)(MENU_W - 28), (float)(MENU_ITEM_H - 2)),
                        &mSf, &whiteBrush);
                }
            }
        }

        if (isAns && chat_cache.dc) {
            BitBlt(memDC, chatClipRc.left, chatClipRc.top,
                chatClipRc.right - chatClipRc.left,
                chatClipRc.bottom - chatClipRc.top,
                chat_cache.dc, 0, 0, SRCCOPY);
        }

        BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
    }

    int hitTestRow(POINT pt) const {
        for (const auto& rr : row_rects) {
            if (PtInRect(&rr.rc, pt)) return rr.result_idx;
        }
        return -1;
    }

    int hitTestDock(POINT pt) const {
        if (!isQuickDockVisible()) return -1;
        for (int i = 0; i < (int)dock_actions.size(); ++i) {
            if (PtInRect(&dock_actions[i].rc, pt)) return i;
        }
        return -1;
    }

    int hitTestMenu(POINT pt) const {
        if (!menu_open || !PtInRect(&menu_box, pt)) return -1;
        int idx = (pt.y - (menu_box.top + 6)) / MENU_ITEM_H;
        if (idx >= 0 && idx < (int)menu_items.size()) return idx;
        return -1;
    }

    void scrollFromTrackY(int ptY) {
        int trackH = answer_scroll_track.bottom - answer_scroll_track.top;
        if (trackH <= 1 || answer_max_scroll <= 0.0f) return;
        float ratio = std::clamp((float)(ptY - answer_scroll_track.top) / (float)trackH, 0.0f, 1.0f);
        target_scroll = ratio * answer_max_scroll;
        answer_scroll = target_scroll;
        InvalidateRect(hwnd, nullptr, FALSE);
    }

    static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        PaletteWindow* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = reinterpret_cast<PaletteWindow*>(cs->lpCreateParams);
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<PaletteWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        }
        if (!self) return DefWindowProcW(h, msg, wp, lp);

        switch (msg) {
        case WM_ANSWER_READY:
            if (self->is_visible) {
                self->recalcTargetHeight();
                InvalidateRect(h, nullptr, FALSE);
            } else {
                std::lock_guard<std::mutex> lock(self->answer_mtx);
                self->answer_open = false;
            }
            return 0;

        case WM_MOUSEWHEEL: {
            bool ansOpen = false;
            {
                std::lock_guard<std::mutex> lock(self->answer_mtx);
                ansOpen = self->answer_open;
            }
            if (ansOpen && self->answer_max_scroll > 0.0f) {
                int delta = GET_WHEEL_DELTA_WPARAM(wp);
                float step = (delta > 0 ? -76.0f : 76.0f);
                self->target_scroll = std::clamp(self->target_scroll + step, 0.0f, self->answer_max_scroll);
                if (!self->config->animations) {
                    self->answer_scroll = self->target_scroll;
                    InvalidateRect(h, nullptr, FALSE);
                }
            }
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(h, &ps);
            self->paint(hdc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;

        case WM_TIMER:
            if (wp == TIMER_ANIM) {
                bool changed = false;

                // Smooth height interpolation (rebuilds HRGN only when settled)
                if (std::abs(self->current_height - self->target_height) > 0.8f) {
                    self->current_height += (self->target_height - self->current_height) * 0.36f;
                    self->resizeToCurrentHeight(false);
                    changed = true;
                } else if (self->current_height != self->target_height || self->rgn_dirty) {
                    self->current_height = self->target_height;
                    self->resizeToCurrentHeight(true);
                    changed = true;
                }

                // Smooth fade-in
                float targetAlpha = (float)self->config->opacity;
                if (self->current_alpha < targetAlpha) {
                    self->current_alpha = std::min(targetAlpha, self->current_alpha + 48.0f);
                    SetLayeredWindowAttributes(h, RGB(1, 0, 1), (BYTE)self->current_alpha, LWA_COLORKEY | LWA_ALPHA);
                    changed = true;
                }

                // Smooth eased chat scrolling
                if (std::abs(self->answer_scroll - self->target_scroll) > 0.4f) {
                    self->answer_scroll += (self->target_scroll - self->answer_scroll) * 0.34f;
                    changed = true;
                } else if (self->answer_scroll != self->target_scroll) {
                    self->answer_scroll = self->target_scroll;
                    changed = true;
                }

                // Smooth sliding selection pill
                if (self->sel_pill_init && !self->results.empty() && !self->answer_open) {
                    float desiredY = self->getRowTopY(self->selected_idx);
                    if (std::abs(self->sel_pill_y - desiredY) > 0.4f) {
                        self->sel_pill_y += (desiredY - self->sel_pill_y) * 0.42f;
                        changed = true;
                    } else if (self->sel_pill_y != desiredY) {
                        self->sel_pill_y = desiredY;
                        changed = true;
                    }
                }

                if (changed) InvalidateRect(h, nullptr, FALSE);
            } else if (wp == TIMER_CARET) {
                self->caret_visible = !self->caret_visible;
                RECT hdrRc{ 0, 0, self->config->win_width, self->current_header_h };
                InvalidateRect(h, &hdrRc, FALSE);
            }
            return 0;

        case WM_KEYDOWN: {
            self->caret_visible = true;
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

            bool ansOpen = false;
            {
                std::lock_guard<std::mutex> lock(self->answer_mtx);
                ansOpen = self->answer_open;
            }

            if (self->menu_open) {
                if (wp == VK_ESCAPE || wp == VK_LEFT) {
                    self->menu_open = false;
                    self->recalcTargetHeight();
                    InvalidateRect(h, nullptr, FALSE);
                    return 0;
                }
                if (wp == VK_DOWN) {
                    self->menu_idx = (self->menu_idx + 1) % (int)self->menu_items.size();
                    InvalidateRect(h, nullptr, FALSE);
                    return 0;
                }
                if (wp == VK_UP) {
                    self->menu_idx = (self->menu_idx - 1 + (int)self->menu_items.size()) % (int)self->menu_items.size();
                    InvalidateRect(h, nullptr, FALSE);
                    return 0;
                }
                if (wp == VK_RETURN || wp == VK_RIGHT) {
                    self->executeMenuAction();
                    return 0;
                }
                return 0;
            }

            if (wp == VK_ESCAPE) {
                if (self->rename_mode) {
                    self->rename_mode = false;
                    self->active_chip.reset();
                    self->input_text.clear();
                    self->caret_pos = self->sel_anchor = 0;
                    self->updateQuery();
                } else {
                    self->hide();
                }
                return 0;
            }

            if (wp == VK_RETURN) {
                self->executeSelected();
                return 0;
            }

            if (ctrl && wp == 'A') {
                self->sel_anchor = 0;
                self->caret_pos = self->input_text.size();
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            if (ctrl && wp == 'C') {
                if (self->hasSelection()) {
                    size_t a = self->selStart(), b = self->selEnd();
                    ShellUtils::copyTextToClipboard(h, self->input_text.substr(a, b - a));
                } else if (ansOpen) {
                    std::wstring bodyCopy;
                    {
                        std::lock_guard<std::mutex> lock(self->answer_mtx);
                        bodyCopy = self->answer_body;
                        self->answer_title = L"Copied";
                    }
                    ShellUtils::copyTextToClipboard(h, extractLatestReply(bodyCopy));
                    RECT hdrRc{ 0, 0, self->config->win_width, self->current_header_h };
                    InvalidateRect(h, &hdrRc, FALSE);
                }
                return 0;
            }
            if (ctrl && wp == 'X') {
                if (self->hasSelection()) {
                    size_t a = self->selStart(), b = self->selEnd();
                    ShellUtils::copyTextToClipboard(h, self->input_text.substr(a, b - a));
                    self->deleteSelection();
                    self->updateQuery();
                }
                return 0;
            }
            if (ctrl && wp == 'V') {
                if (OpenClipboard(h)) {
                    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
                    if (hData) {
                        wchar_t* psz = static_cast<wchar_t*>(GlobalLock(hData));
                        if (psz) { self->insertTextAtCaret(psz); GlobalUnlock(hData); }
                    }
                    CloseClipboard();
                    self->updateQuery();
                }
                return 0;
            }

            // Left/Right navigate Hybrid Quick-Dock when input is empty
            if (self->isQuickDockVisible() && self->input_text.empty() && self->results.empty()) {
                int nDock = (int)self->dock_actions.size();
                if (nDock > 0 && wp == VK_LEFT) {
                    self->dock_selected_idx = (self->dock_selected_idx - 1 + nDock) % nDock;
                    InvalidateRect(h, nullptr, FALSE);
                    return 0;
                }
                if (nDock > 0 && wp == VK_RIGHT) {
                    self->dock_selected_idx = (self->dock_selected_idx + 1) % nDock;
                    InvalidateRect(h, nullptr, FALSE);
                    return 0;
                }
            }

            if (wp == VK_LEFT) {
                if (!shift && self->hasSelection()) {
                    self->caret_pos = self->sel_anchor = self->selStart();
                } else if (self->caret_pos > 0) {
                    self->caret_pos--;
                    if (!shift) self->sel_anchor = self->caret_pos;
                }
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_RIGHT) {
                if (!shift && !self->hasSelection() && self->caret_pos == self->input_text.size()
                    && !self->rename_mode && !ansOpen && !self->results.empty()) {
                    self->openThemedContextMenu(self->selected_idx);
                    return 0;
                }
                if (!shift && self->hasSelection()) {
                    self->caret_pos = self->sel_anchor = self->selEnd();
                } else if (self->caret_pos < self->input_text.size()) {
                    self->caret_pos++;
                    if (!shift) self->sel_anchor = self->caret_pos;
                }
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_HOME) {
                self->caret_pos = 0;
                if (!shift) self->sel_anchor = 0;
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_END) {
                self->caret_pos = self->input_text.size();
                if (!shift) self->sel_anchor = self->caret_pos;
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            if (wp == VK_DELETE) {
                if (self->hasSelection()) {
                    self->deleteSelection();
                    self->updateQuery();
                } else if (self->caret_pos < self->input_text.size()) {
                    self->input_text.erase(self->caret_pos, 1);
                    self->updateQuery();
                } else if (self->input_text.empty() && !ansOpen &&
                           self->selected_idx >= 0 && self->selected_idx < (int)self->results.size() &&
                           self->results[self->selected_idx].on_delete) {
                    auto delFn = self->results[self->selected_idx].on_delete;
                    delFn();
                }
                return 0;
            }

            if (wp == VK_DOWN || wp == VK_NEXT) {
                if (ansOpen) {
                    float step = (wp == VK_NEXT) ? 200.0f : 56.0f;
                    self->target_scroll = std::clamp(self->target_scroll + step, 0.0f, self->answer_max_scroll);
                    if (!self->config->animations) {
                        self->answer_scroll = self->target_scroll;
                        InvalidateRect(h, nullptr, FALSE);
                    }
                } else if (!self->results.empty()) {
                    self->selected_idx = (self->selected_idx + 1) % (int)self->results.size();
                    if (!self->config->animations) self->sel_pill_y = self->getRowTopY(self->selected_idx);
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            if (wp == VK_UP || wp == VK_PRIOR) {
                if (ansOpen) {
                    float step = (wp == VK_PRIOR) ? 200.0f : 56.0f;
                    self->target_scroll = std::clamp(self->target_scroll - step, 0.0f, self->answer_max_scroll);
                    if (!self->config->animations) {
                        self->answer_scroll = self->target_scroll;
                        InvalidateRect(h, nullptr, FALSE);
                    }
                } else if (!self->results.empty()) {
                    self->selected_idx = (self->selected_idx - 1 + (int)self->results.size()) % (int)self->results.size();
                    if (!self->config->animations) self->sel_pill_y = self->getRowTopY(self->selected_idx);
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            if (wp == VK_TAB) {
                if (!self->current_ghost.empty() && !ansOpen) {
                    self->caret_pos = self->sel_anchor = self->input_text.size();
                    self->insertTextAtCaret(self->current_ghost);
                    self->updateQuery();
                } else if (!self->results.empty() && !ansOpen) {
                    int n = (int)self->results.size();
                    self->selected_idx = shift ? (self->selected_idx - 1 + n) % n : (self->selected_idx + 1) % n;
                    if (!self->config->animations) self->sel_pill_y = self->getRowTopY(self->selected_idx);
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            return 0;
        }

        case WM_CHAR:
            if (self->menu_open) return 0;
            self->caret_visible = true;
            if (wp == VK_BACK) {
                if (self->hasSelection()) {
                    self->deleteSelection();
                    self->updateQuery();
                } else if (self->caret_pos > 0) {
                    if (GetKeyState(VK_CONTROL) & 0x8000) {
                        self->input_text.erase(0, self->caret_pos);
                        self->caret_pos = self->sel_anchor = 0;
                    } else {
                        self->input_text.erase(self->caret_pos - 1, 1);
                        self->caret_pos--;
                        self->sel_anchor = self->caret_pos;
                    }
                    self->updateQuery();
                } else if (self->active_chip.has_value() && !self->rename_mode) {
                    self->active_chip.reset();
                    self->md_layout.invalidate();
                    self->chat_cache.invalidate();
                    {
                        std::lock_guard<std::mutex> lock(self->answer_mtx);
                        self->answer_open = false;
                        self->answer_scroll = 0.0f;
                        self->target_scroll = 0.0f;
                        self->answer_max_scroll = 0.0f;
                    }
                    if (self->plugins) {
                        for (auto& p : *self->plugins) p->onPaletteHide();
                    }
                    self->updateQuery();
                }
                return 0;
            }
            if (wp == VK_SPACE && !self->rename_mode && !self->active_chip.has_value()
                && !self->input_text.empty() && self->caret_pos == self->input_text.size()
                && self->input_text.find(L' ') == std::wstring::npos) {
                std::wstring trig = toLower(self->input_text);
                for (auto& p : *self->plugins) {
                    if (auto chip = p->matchChip(trig)) {
                        self->active_chip = chip;
                        self->input_text.clear();
                        self->caret_pos = self->sel_anchor = 0;
                        self->updateQuery();
                        return 0;
                    }
                }
            }
            if (wp >= 32) {
                self->insertTextAtCaret(std::wstring(1, (wchar_t)wp));
                self->updateQuery();
            }
            return 0;

        case WM_LBUTTONDOWN: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            if (self->menu_open) {
                int mIdx = self->hitTestMenu(pt);
                if (mIdx >= 0) {
                    self->menu_idx = mIdx;
                    self->executeMenuAction();
                } else {
                    self->menu_open = false;
                    self->recalcTargetHeight();
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            if (PtInRect(&self->gear_rect, pt)) { self->openSettingsDirectly(); return 0; }

            int dIdx = self->hitTestDock(pt);
            if (dIdx >= 0 && dIdx < (int)self->dock_actions.size()) {
                auto fn = self->dock_actions[dIdx].fn;
                if (fn) fn();
                return 0;
            }

            if (self->answer_max_scroll > 1.0f && PtInRect(&self->answer_scroll_track, pt)) {
                self->dragging_scrollbar = true;
                SetCapture(h);
                self->scrollFromTrackY(pt.y);
                return 0;
            }

            int idx = self->hitTestRow(pt);
            if (idx >= 0) {
                self->selected_idx = idx;
                self->dragging_candidate = true;
                self->drag_start_pt = pt;
                self->drag_item_idx = idx;
                SetCapture(h);
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            if (self->dragging_scrollbar) {
                self->scrollFromTrackY(pt.y);
                return 0;
            }
            if (self->menu_open) {
                int mIdx = self->hitTestMenu(pt);
                if (mIdx >= 0 && mIdx != self->menu_idx) {
                    self->menu_idx = mIdx;
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            int dIdx = self->hitTestDock(pt);
            if (dIdx != self->dock_hover_idx) {
                self->dock_hover_idx = dIdx;
                InvalidateRect(h, nullptr, FALSE);
            }
            if (self->dragging_candidate && self->drag_item_idx >= 0 && self->drag_item_idx < (int)self->results.size()) {
                if (std::abs(pt.x - self->drag_start_pt.x) > 6 || std::abs(pt.y - self->drag_start_pt.y) > 6) {
                    self->dragging_candidate = false;
                    ReleaseCapture();
                    std::wstring path = self->results[self->drag_item_idx].shell_path;
                    if (!path.empty()) ShellUtils::startShellDrag(h, path);
                }
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (self->dragging_scrollbar) {
                self->dragging_scrollbar = false;
                ReleaseCapture();
                InvalidateRect(h, nullptr, FALSE);
                return 0;
            }
            if (self->dragging_candidate) {
                self->dragging_candidate = false;
                ReleaseCapture();
                self->executeSelected();
            }
            return 0;

        case WM_RBUTTONUP: {
            POINT pt{ (short)LOWORD(lp), (short)HIWORD(lp) };
            int idx = self->hitTestRow(pt);
            if (idx >= 0 && idx < (int)self->results.size()) {
                self->openThemedContextMenu(idx);
            }
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE && self->is_visible) self->hide();
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
};
