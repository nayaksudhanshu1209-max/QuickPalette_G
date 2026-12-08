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
#include "plugin_api.h"
#include "config.h"
#include "shell_utils.h"

namespace QpMarkdown {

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
        AiBadge,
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
        int level = 0; // Heading level 1..4
        std::wstring label; // Bullet/number prefix or code block language
        std::vector<LayoutLine> lines;
        std::vector<float> col_widths;
        std::vector<TableRowLayout> table_rows;
    };

    inline void addRoundedPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
        if (r <= 0.5f) {
            path.AddRectangle(Gdiplus::RectF(x, y, w, h));
            return;
        }
        float d = r * 2.0f;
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

    // Exact advance width via MeasureCharacterRanges sentinel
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

    inline std::vector<InlineSpan> parseInline(const std::wstring& s) {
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

    struct FontSet {
        Gdiplus::FontFamily uiFam{ L"Segoe UI" };
        Gdiplus::FontFamily monoFam{ L"Consolas" };
        Gdiplus::Font regular;
        Gdiplus::Font bold;
        Gdiplus::Font italic;
        Gdiplus::Font boldItalic;
        Gdiplus::Font strike;
        Gdiplus::Font link;
        Gdiplus::Font code;
        Gdiplus::Font h1;
        Gdiplus::Font h2;
        Gdiplus::Font h3;
        Gdiplus::Font smallBold;
        float baseSize;

        explicit FontSet(float basePx)
            : regular(&uiFam, basePx, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel)
            , bold(&uiFam, basePx, Gdiplus::FontStyleBold, Gdiplus::UnitPixel)
            , italic(&uiFam, basePx, Gdiplus::FontStyleItalic, Gdiplus::UnitPixel)
            , boldItalic(&uiFam, basePx, Gdiplus::FontStyleBoldItalic, Gdiplus::UnitPixel)
            , strike(&uiFam, basePx, Gdiplus::FontStyleStrikeout, Gdiplus::UnitPixel)
            , link(&uiFam, basePx, Gdiplus::FontStyleUnderline, Gdiplus::UnitPixel)
            , code(&monoFam, std::max(11.0f, basePx - 1.0f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel)
            , h1(&uiFam, basePx + 4.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel)
            , h2(&uiFam, basePx + 2.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel)
            , h3(&uiFam, basePx + 1.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel)
            , smallBold(&uiFam, std::max(10.5f, basePx - 2.5f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel)
            , baseSize(basePx) {}

        const Gdiplus::Font& pickFont(const LayoutSeg& seg, int headingLevel = 0, bool forceBold = false) const {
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

    inline std::vector<LayoutLine> wrapRichSpans(
        Gdiplus::Graphics& g,
        const FontSet& fonts,
        const Gdiplus::StringFormat& fmt,
        const std::vector<InlineSpan>& spans,
        float maxW,
        int headingLevel = 0,
        bool forceBold = false,
        bool forceItalic = false) {

        float lineH = (headingLevel == 1 ? fonts.baseSize + 4.5f
                     : headingLevel == 2 ? fonts.baseSize + 2.5f
                     : headingLevel >= 3 ? fonts.baseSize + 1.0f
                                         : fonts.baseSize) * 1.48f;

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

            const Gdiplus::Font& f = fonts.pickFont(seg, headingLevel, forceBold);
            float pad = seg.code ? 8.0f : 0.0f;
            float tw = measureAdvanceW(g, f, fmt, token) + pad;

            // Drop leading space on a wrapped line
            bool allSpaces = (token.find_first_not_of(L' ') == std::wstring::npos);
            if (allSpaces && curX <= 0.1f && !lines.empty()) return;

            if (curX > 0.1f && curX + tw > maxW && !allSpaces) {
                pushNewLine();
            }

            if (tw > maxW && token.size() > 1 && !allSpaces) {
                // Character-break an oversized token (e.g. long URL or identifier)
                std::wstring chunk;
                for (size_t k = 0; k < token.size(); ++k) {
                    std::wstring nextChunk = chunk + token[k];
                    float nw = measureAdvanceW(g, f, fmt, nextChunk) + pad;
                    if (!chunk.empty() && curX + nw > maxW) {
                        LayoutSeg sPart = seg;
                        sPart.text = chunk;
                        sPart.x = curX;
                        sPart.w = measureAdvanceW(g, f, fmt, chunk) + pad;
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
                    sPart.w = measureAdvanceW(g, f, fmt, chunk) + pad;
                    curX += sPart.w;
                    curLine.segs.push_back(std::move(sPart));
                }
                return;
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
        Gdiplus::Graphics& g,
        const FontSet& fonts,
        const Gdiplus::StringFormat& fmt,
        const std::vector<std::wstring>& rawLines,
        float maxW) {

        float lineH = std::max(11.0f, fonts.baseSize - 1.0f) * 1.45f;
        std::vector<LayoutLine> out;
        float yOff = 0.0f;

        for (const auto& raw : rawLines) {
            if (raw.empty()) {
                LayoutLine emptyLn;
                emptyLn.y = yOff;
                emptyLn.h = lineH;
                out.push_back(std::move(emptyLn));
                yOff += lineH;
                continue;
            }
            std::wstring cur;
            for (size_t i = 0; i < raw.size(); ++i) {
                wchar_t c = raw[i];
                if (c == L'\t') {
                    cur += L"    ";
                } else {
                    cur.push_back(c);
                }
                if (cur.size() > 1 && measureAdvanceW(g, fonts.code, fmt, cur) > maxW) {
                    wchar_t lastC = cur.back();
                    cur.pop_back();
                    LayoutLine ln;
                    ln.y = yOff;
                    ln.h = lineH;
                    ln.segs.push_back({ cur, 0.0f, measureAdvanceW(g, fonts.code, fmt, cur), false, false, true, false, false });
                    out.push_back(std::move(ln));
                    yOff += lineH;
                    cur.assign(1, lastC);
                }
            }
            LayoutLine ln;
            ln.y = yOff;
            ln.h = lineH;
            ln.segs.push_back({ cur, 0.0f, measureAdvanceW(g, fonts.code, fmt, cur), false, false, true, false, false });
            out.push_back(std::move(ln));
            yOff += lineH;
        }
        return out;
    }

    struct DocumentLayout {
        std::wstring source_body;
        float cached_width = 0.0f;
        float cached_font_size = 0.0f;
        float total_height = 0.0f;
        float last_turn_y = 0.0f;
        std::vector<LayoutBlock> blocks;

        void invalidate() {
            source_body.clear();
            cached_width = 0.0f;
            blocks.clear();
            total_height = 0.0f;
            last_turn_y = 0.0f;
        }

        void ensureBuilt(Gdiplus::Graphics& g, const std::wstring& body, float width, float baseFontPx) {
            if (body == source_body && std::abs(width - cached_width) < 0.5f &&
                std::abs(baseFontPx - cached_font_size) < 0.1f) {
                return;
            }

            source_body = body;
            cached_width = width;
            cached_font_size = baseFontPx;
            blocks.clear();
            total_height = 0.0f;
            last_turn_y = 0.0f;

            FontSet fonts(baseFontPx);
            Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
            configureTypographicFormat(fmt);

            // Split structured chat turns (\x1EUSER\x1F, \x1EAI\x1F, \x1EINFO\x1F)
            struct RawTurn { int kind; std::wstring text; }; // 0=User, 1=AI, 2=Info
            std::vector<RawTurn> turns;

            if (body.find(L'\x1E') == std::wstring::npos) {
                turns.push_back({ 1, body });
            } else {
                size_t pos = 0;
                while (pos < body.size()) {
                    size_t m = body.find(L'\x1E', pos);
                    if (m == std::wstring::npos) break;
                    size_t fSep = body.find(L'\x1F', m + 1);
                    if (fSep == std::wstring::npos) break;
                    std::wstring tag = body.substr(m + 1, fSep - m - 1);
                    size_t nextM = body.find(L'\x1E', fSep + 1);
                    std::wstring content = (nextM == std::wstring::npos)
                        ? body.substr(fSep + 1)
                        : body.substr(fSep + 1, nextM - fSep - 1);
                    int k = (tag == L"USER") ? 0 : (tag == L"INFO" ? 2 : 1);
                    turns.push_back({ k, content });
                    pos = (nextM == std::wstring::npos) ? body.size() : nextM;
                }
            }

            float curY = 2.0f;
            bool multiTurn = turns.size() > 1;

            for (size_t tIdx = 0; tIdx < turns.size(); ++tIdx) {
                const auto& turn = turns[tIdx];

                if (turn.kind == 0) {
                    if (tIdx > 0) curY += 10.0f;
                    last_turn_y = curY;

                    LayoutBlock blk;
                    blk.kind = BlockKind::UserTurn;
                    blk.y = curY;
                    blk.label = L"YOU";
                    std::vector<InlineSpan> sp = { { turn.text, false, false, false, false, false } };
                    blk.lines = wrapRichSpans(g, fonts, fmt, sp, std::max(80.0f, width - 24.0f));
                    float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                    blk.h = textH + 28.0f;
                    curY += blk.h + 8.0f;
                    blocks.push_back(std::move(blk));
                    continue;
                }

                if (turn.kind == 2) {
                    if (tIdx > 0) curY += 4.0f;
                    LayoutBlock blk;
                    blk.kind = BlockKind::InfoNote;
                    blk.y = curY;
                    std::vector<InlineSpan> sp = { { turn.text, false, true, false, false, false } };
                    blk.lines = wrapRichSpans(g, fonts, fmt, sp, std::max(80.0f, width - 20.0f));
                    float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                    blk.h = textH + 14.0f;
                    curY += blk.h + 6.0f;
                    blocks.push_back(std::move(blk));
                    continue;
                }

                // AI Markdown Turn
                if (multiTurn) {
                    LayoutBlock badge;
                    badge.kind = BlockKind::AiBadge;
                    badge.y = curY;
                    badge.label = L"GEMINI";
                    badge.h = 18.0f;
                    curY += badge.h + 2.0f;
                    blocks.push_back(std::move(badge));
                }

                auto rawLines = splitLines(turn.text);
                size_t i = 0;
                while (i < rawLines.size()) {
                    const std::wstring& line = rawLines[i];
                    std::wstring trimmed = AppConfig::trim(line);

                    if (trimmed.empty()) {
                        curY += 6.0f;
                        i++;
                        continue;
                    }

                    // 1. Fenced Code Block (```)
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
                        blk.lines = wrapPlainCodeLines(g, fonts, fmt, codeLines, std::max(80.0f, width - 24.0f));
                        float contentH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                        float topPad = lang.empty() ? 10.0f : 26.0f;
                        blk.h = topPad + contentH + 10.0f;
                        curY += blk.h + 8.0f;
                        blocks.push_back(std::move(blk));
                        continue;
                    }

                    // 2. Markdown Table
                    if (line.find(L'|') != std::wstring::npos &&
                        i + 1 < rawLines.size() && isTableSeparator(rawLines[i + 1])) {
                        std::vector<std::vector<std::wstring>> rawRows;
                        rawRows.push_back(splitTableRow(line));
                        i += 2; // Skip header + separator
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

                            float colW = std::max(48.0f, width / static_cast<float>(numCols));
                            blk.col_widths.assign(numCols, colW);

                            float rowY = 0.0f;
                            for (size_t rIdx = 0; rIdx < rawRows.size(); ++rIdx) {
                                TableRowLayout tr;
                                tr.is_header = (rIdx == 0);
                                tr.y = rowY;
                                tr.cells.resize(numCols);
                                float maxCellH = fonts.baseSize * 1.48f;

                                for (size_t cIdx = 0; cIdx < numCols; ++cIdx) {
                                    std::wstring cellTxt = (cIdx < rawRows[rIdx].size()) ? rawRows[rIdx][cIdx] : L"";
                                    auto sp = parseInline(cellTxt);
                                    tr.cells[cIdx] = wrapRichSpans(g, fonts, fmt, sp,
                                        std::max(32.0f, colW - 14.0f), 0, tr.is_header, false);
                                    if (!tr.cells[cIdx].empty()) {
                                        float ch = tr.cells[cIdx].back().y + tr.cells[cIdx].back().h;
                                        maxCellH = std::max(maxCellH, ch);
                                    }
                                }
                                tr.h = maxCellH + 12.0f;
                                rowY += tr.h;
                                blk.table_rows.push_back(std::move(tr));
                            }
                            blk.h = rowY;
                            curY += blk.h + 10.0f;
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
                            if (curY > 4.0f) curY += 5.0f;
                            LayoutBlock blk;
                            blk.kind = BlockKind::Heading;
                            blk.level = lvl;
                            blk.y = curY;
                            blk.lines = wrapRichSpans(g, fonts, fmt, parseInline(hTxt), width, lvl, true, false);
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
                        blk.lines = wrapRichSpans(g, fonts, fmt, parseInline(qTxt),
                            std::max(80.0f, width - blk.indent - 8.0f), 0, false, true);
                        float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                        blk.h = textH + 8.0f;
                        curY += blk.h + 4.0f;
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
                        float prefixW = std::max(18.0f, measureAdvanceW(g, fonts.bold, fmt, listPrefix) + 8.0f);

                        LayoutBlock blk;
                        blk.kind = BlockKind::ListItem;
                        blk.y = curY;
                        blk.indent = nestIndent + prefixW;
                        blk.label = listPrefix;
                        blk.level = static_cast<int>(nestIndent);
                        blk.lines = wrapRichSpans(g, fonts, fmt, parseInline(itemBody),
                            std::max(80.0f, width - blk.indent));
                        float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                        blk.h = textH;
                        curY += blk.h + 3.0f;
                        blocks.push_back(std::move(blk));
                        i++;
                        continue;
                    }

                    // 7. Standard Paragraph Line
                    LayoutBlock blk;
                    blk.kind = BlockKind::Paragraph;
                    blk.y = curY;
                    blk.lines = wrapRichSpans(g, fonts, fmt, parseInline(line), width);
                    float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                    blk.h = textH;
                    curY += blk.h + 3.0f;
                    blocks.push_back(std::move(blk));
                    i++;
                }
            }

            total_height = curY + 6.0f;
        }

        void draw(Gdiplus::Graphics& g, float originX, float originY, float viewW, float viewH,
                  float scrollY, float baseFontPx, COLORREF bgColor, COLORREF accColor) const {

            FontSet fonts(baseFontPx);
            Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
            configureTypographicFormat(fmt);

            BYTE bgR = GetRValue(bgColor), bgG = GetGValue(bgColor), bgB = GetBValue(bgColor);
            BYTE acR = GetRValue(accColor), acG = GetGValue(accColor), acB = GetBValue(accColor);

            Gdiplus::SolidBrush whiteBr(Gdiplus::Color(255, 242, 244, 250));
            Gdiplus::SolidBrush mutedBr(Gdiplus::Color(255, 165, 170, 185));
            Gdiplus::SolidBrush accBr(Gdiplus::Color(255, acR, acG, acB));
            Gdiplus::SolidBrush codeTxtBr(Gdiplus::Color(255, 226, 232, 245));
            Gdiplus::SolidBrush codePillBr(Gdiplus::Color(70, 0, 0, 0));
            Gdiplus::Pen codePillBorder(Gdiplus::Color(45, 255, 255, 255), 1.0f);

            auto drawLines = [&](const std::vector<LayoutLine>& lines, float baseX, float baseY,
                                 int headingLevel, bool forceBold, const Gdiplus::Brush& defaultBr) {
                for (const auto& ln : lines) {
                    float ly = baseY + ln.y;
                    if (ly + ln.h < originY - 4.0f || ly > originY + viewH + 4.0f) continue;

                    for (const auto& seg : ln.segs) {
                        float sx = baseX + seg.x;
                        const Gdiplus::Font& f = fonts.pickFont(seg, headingLevel, forceBold);
                        if (seg.code) {
                            Gdiplus::GraphicsPath pill;
                            addRoundedPath(pill, sx + 1.0f, ly + 1.0f, std::max(8.0f, seg.w - 2.0f), ln.h - 3.0f, 4.0f);
                            g.FillPath(&codePillBr, &pill);
                            g.DrawPath(&codePillBorder, &pill);
                            g.DrawString(seg.text.c_str(), -1, &f,
                                Gdiplus::RectF(sx + 4.0f, ly + 1.5f, seg.w + 8.0f, ln.h + 4.0f), &fmt, &codeTxtBr);
                        } else {
                            const Gdiplus::Brush& br = seg.link ? static_cast<const Gdiplus::Brush&>(accBr) : defaultBr;
                            g.DrawString(seg.text.c_str(), -1, &f,
                                Gdiplus::RectF(sx, ly, seg.w + 12.0f, ln.h + 4.0f), &fmt, &br);
                        }
                    }
                }
            };

            for (const auto& blk : blocks) {
                float by = originY + blk.y - scrollY;
                if (by + blk.h < originY - 12.0f || by > originY + viewH + 12.0f) continue;

                switch (blk.kind) {
                case BlockKind::UserTurn: {
                    Gdiplus::GraphicsPath uPath;
                    addRoundedPath(uPath, originX, by, viewW, blk.h, 8.0f);
                    Gdiplus::SolidBrush uBg(Gdiplus::Color(42, acR, acG, acB));
                    g.FillPath(&uBg, &uPath);
                    Gdiplus::Pen uPen(Gdiplus::Color(85, acR, acG, acB), 1.0f);
                    g.DrawPath(&uPen, &uPath);

                    g.DrawString(blk.label.c_str(), -1, &fonts.smallBold,
                        Gdiplus::PointF(originX + 10.0f, by + 6.0f), &accBr);
                    drawLines(blk.lines, originX + 10.0f, by + 22.0f, 0, false, whiteBr);
                    break;
                }
                case BlockKind::AiBadge:
                    g.DrawString(blk.label.c_str(), -1, &fonts.smallBold,
                        Gdiplus::PointF(originX + 2.0f, by + 2.0f), &accBr);
                    break;

                case BlockKind::InfoNote: {
                    Gdiplus::GraphicsPath iPath;
                    addRoundedPath(iPath, originX, by, viewW, blk.h, 6.0f);
                    Gdiplus::SolidBrush iBg(Gdiplus::Color(40, 255, 255, 255));
                    g.FillPath(&iBg, &iPath);
                    drawLines(blk.lines, originX + 10.0f, by + 7.0f, 0, false, mutedBr);
                    break;
                }
                case BlockKind::Heading: {
                    const Gdiplus::Brush& hBr = (blk.level <= 2) ? static_cast<const Gdiplus::Brush&>(accBr)
                                                                 : static_cast<const Gdiplus::Brush&>(whiteBr);
                    drawLines(blk.lines, originX, by, blk.level, true, hBr);
                    if (blk.level == 1) {
                        Gdiplus::Pen hLine(Gdiplus::Color(50, acR, acG, acB), 1.0f);
                        g.DrawLine(&hLine, originX, by + blk.h - 2.0f, originX + viewW, by + blk.h - 2.0f);
                    }
                    break;
                }
                case BlockKind::Paragraph:
                    drawLines(blk.lines, originX, by, 0, false, whiteBr);
                    break;

                case BlockKind::ListItem: {
                    float px = originX + static_cast<float>(blk.level) + 2.0f;
                    g.DrawString(blk.label.c_str(), -1, &fonts.bold,
                        Gdiplus::RectF(px, by, blk.indent, fonts.baseSize * 1.6f), &fmt, &accBr);
                    drawLines(blk.lines, originX + blk.indent, by, 0, false, whiteBr);
                    break;
                }
                case BlockKind::Blockquote: {
                    Gdiplus::GraphicsPath qBgPath;
                    addRoundedPath(qBgPath, originX, by, viewW, blk.h, 6.0f);
                    Gdiplus::SolidBrush qBg(Gdiplus::Color(25, 255, 255, 255));
                    g.FillPath(&qBg, &qBgPath);

                    Gdiplus::SolidBrush barBr(Gdiplus::Color(210, acR, acG, acB));
                    g.FillRectangle(&barBr, originX + 2.0f, by + 4.0f, 3.0f, blk.h - 8.0f);
                    drawLines(blk.lines, originX + blk.indent, by + 4.0f, 0, false, mutedBr);
                    break;
                }
                case BlockKind::CodeBlock: {
                    Gdiplus::GraphicsPath cbPath;
                    addRoundedPath(cbPath, originX, by, viewW, blk.h, 8.0f);
                    BYTE cbR = (BYTE)std::max(0, (int)bgR - 10);
                    BYTE cbG = (BYTE)std::max(0, (int)bgG - 10);
                    BYTE cbB = (BYTE)std::max(0, (int)bgB - 10);
                    Gdiplus::SolidBrush cbBg(Gdiplus::Color(235, cbR, cbG, cbB));
                    g.FillPath(&cbBg, &cbPath);
                    Gdiplus::Pen cbBorder(Gdiplus::Color(55, 255, 255, 255), 1.0f);
                    g.DrawPath(&cbBorder, &cbPath);

                    float codeY = by + 10.0f;
                    if (!blk.label.empty()) {
                        g.DrawString(blk.label.c_str(), -1, &fonts.smallBold,
                            Gdiplus::PointF(originX + 12.0f, by + 6.0f), &accBr);
                        Gdiplus::Pen sepPen(Gdiplus::Color(35, 255, 255, 255), 1.0f);
                        g.DrawLine(&sepPen, originX + 8.0f, by + 23.0f, originX + viewW - 8.0f, by + 23.0f);
                        codeY = by + 27.0f;
                    }
                    for (const auto& ln : blk.lines) {
                        float ly = codeY + ln.y;
                        if (ly + ln.h < originY - 4.0f || ly > originY + viewH + 4.0f) continue;
                        if (!ln.segs.empty()) {
                            g.DrawString(ln.segs[0].text.c_str(), -1, &fonts.code,
                                Gdiplus::RectF(originX + 12.0f, ly, viewW - 20.0f, ln.h + 4.0f), &fmt, &codeTxtBr);
                        }
                    }
                    break;
                }
                case BlockKind::Table: {
                    Gdiplus::GraphicsPath tblPath;
                    addRoundedPath(tblPath, originX, by, viewW, blk.h, 6.0f);
                    Gdiplus::SolidBrush tblBg(Gdiplus::Color(150, (BYTE)std::max(0, (int)bgR - 6),
                        (BYTE)std::max(0, (int)bgG - 6), (BYTE)std::max(0, (int)bgB - 6)));
                    g.FillPath(&tblBg, &tblPath);

                    Gdiplus::Pen gridPen(Gdiplus::Color(50, 255, 255, 255), 1.0f);
                    for (size_t rIdx = 0; rIdx < blk.table_rows.size(); ++rIdx) {
                        const auto& row = blk.table_rows[rIdx];
                        float ry = by + row.y;
                        if (row.is_header) {
                            Gdiplus::SolidBrush hdrBg(Gdiplus::Color(55, acR, acG, acB));
                            g.FillRectangle(&hdrBg, originX + 1.0f, ry + 1.0f, viewW - 2.0f, row.h - 1.0f);
                        }
                        if (rIdx > 0) {
                            g.DrawLine(&gridPen, originX, ry, originX + viewW, ry);
                        }
                        float cx = originX;
                        for (size_t cIdx = 0; cIdx < blk.col_widths.size(); ++cIdx) {
                            if (cIdx > 0) {
                                g.DrawLine(&gridPen, cx, ry, cx, ry + row.h);
                            }
                            if (cIdx < row.cells.size()) {
                                drawLines(row.cells[cIdx], cx + 7.0f, ry + 6.0f, 0, row.is_header, whiteBr);
                            }
                            cx += blk.col_widths[cIdx];
                        }
                    }
                    g.DrawPath(&gridPen, &tblPath);
                    break;
                }
                case BlockKind::Divider: {
                    Gdiplus::Pen hrPen(Gdiplus::Color(60, 255, 255, 255), 1.0f);
                    g.DrawLine(&hrPen, originX, by + 6.0f, originX + viewW, by + 6.0f);
                    break;
                }
                }
            }
        }
    };
} // namespace QpMarkdown

class PaletteWindow {
public:
    static constexpr int CAT_H = 22;
    static constexpr int MAX_INPUT_LINES = 4;
    static constexpr int MENU_ITEM_H = 32;
    static constexpr int MENU_W = 220;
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

    // Inline Quick Answer / Chat Card state
    bool answer_open = false;
    std::wstring answer_title;
    std::wstring answer_body;
    std::mutex answer_mtx;
    QpMarkdown::DocumentLayout md_layout;
    float answer_scroll = 0.0f;
    float answer_max_scroll = 0.0f;
    float answer_content_h = 0.0f;
    bool answer_auto_scroll = true;
    RECT answer_scroll_track{};
    bool dragging_scrollbar = false;

    int current_header_h = 58;
    float current_height = 58.0f;
    float target_height = 58.0f;
    float current_alpha = 0.0f;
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

    bool create(HINSTANCE hInst, AppConfig* cfg, std::vector<std::unique_ptr<IPlugin>>* plugList) {
        config = cfg;
        plugins = plugList;
        current_header_h = config->header_height;
        current_height = (float)config->header_height;
        target_height = (float)config->header_height;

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
        md_layout.invalidate();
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
        current_ghost.clear();
        menu_open = false;
        rename_mode = false;
        rename_target_path.clear();
        dragging_scrollbar = false;
        md_layout.invalidate();
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
            answer_max_scroll = 0.0f;
            answer_auto_scroll = true;
        }

        current_header_h = config->header_height;
        current_height = (float)config->header_height;
        target_height = (float)config->header_height;
        current_alpha = config->animations ? 0.0f : (float)config->opacity;

        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        int x = (sx - config->win_width) / 2;
        int y = (sy * config->y_offset_percent) / 100;

        SetLayeredWindowAttributes(hwnd, RGB(1, 0, 1), (BYTE)current_alpha, LWA_COLORKEY | LWA_ALPHA);
        SetWindowPos(hwnd, HWND_TOPMOST, x, y, config->win_width, config->header_height,
            SWP_NOACTIVATE | SWP_HIDEWINDOW);
        ShellUtils::applyRoundedRegion(hwnd, config->win_width, config->header_height, config->corner_radius);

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
        md_layout.invalidate();
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            answer_open = false;
            answer_scroll = 0.0f;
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
            answer_max_scroll = 0.0f;
            md_layout.invalidate();
        }

        if (rename_mode) {
            current_header_h = computeHeaderHeight();
            target_height = (float)current_header_h;
            if (!config->animations) { current_height = target_height; resizeToCurrentHeight(); }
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

        selected_idx = results.empty() ? 0 : std::clamp(selected_idx, 0, (int)results.size() - 1);
        recalcTargetHeight();
        InvalidateRect(hwnd, nullptr, FALSE);
    }

private:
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
        const std::wstring marker = L"\x1EAI\x1F";
        size_t pos = transcript.rfind(marker);
        if (pos == std::wstring::npos) return transcript;
        size_t start = pos + marker.size();
        size_t end = transcript.find(L'\x1E', start);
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
        bool realFile = ShellUtils::isRealFilePath(item.shell_path);
        bool isDir    = ShellUtils::isDirectoryPath(item.shell_path);

        if (isCalc) {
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

        if (!item.id.empty() && item.id != L"calc:result" && item.id != L"fallback:web" && item.id != L"qa:ask") {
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
            int maxCardH = std::clamp(sy - topY - current_header_h - 80, 220, 520);

            float contentW = std::max(160.0f, (float)config->win_width - 66.0f);
            float baseFontPx = std::max(12.0f, (float)config->font_size - 2.0f);

            HDC hdc = GetDC(hwnd);
            if (hdc) {
                Gdiplus::Graphics g(hdc);
                g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
                md_layout.ensureBuilt(g, bodyCopy, contentW, baseFontPx);
                ReleaseDC(hwnd, hdc);
            }

            float contentH = std::max(40.0f, md_layout.total_height);
            int cardH = std::clamp((int)std::ceil(contentH) + 46, 96, maxCardH);
            float visibleTextH = std::max(24.0f, (float)cardH - 42.0f);

            answer_content_h = contentH;
            answer_max_scroll = std::max(0.0f, contentH - visibleTextH);
            if (autoScroll) {
                // If latest turn is longer than the viewport, show its start so you read from the top
                float latestSpan = contentH - md_layout.last_turn_y;
                if (latestSpan > visibleTextH && md_layout.last_turn_y > 0.0f) {
                    answer_scroll = std::clamp(md_layout.last_turn_y, 0.0f, answer_max_scroll);
                } else {
                    answer_scroll = answer_max_scroll;
                }
                std::lock_guard<std::mutex> lock(answer_mtx);
                answer_auto_scroll = false;
            } else {
                answer_scroll = std::clamp(answer_scroll, 0.0f, answer_max_scroll);
            }

            target_height = (float)(current_header_h + cardH + 14);
            if (!config->animations) {
                current_height = target_height;
                resizeToCurrentHeight();
            }
            return;
        }

        int h = current_header_h;
        if (!results.empty()) {
            h += 8;
            std::wstring lastCat;
            for (const auto& r : results) {
                if (r.category != lastCat) {
                    h += CAT_H;
                    lastCat = r.category;
                }
                h += config->row_height;
            }
            h += 8;
        }
        if (menu_open && !menu_items.empty()) {
            int menuH = (int)menu_items.size() * MENU_ITEM_H + 12;
            int minH = current_header_h + menuH + 16;
            if (h < minH) h = minH;
        }
        target_height = (float)h;
        if (!config->animations) {
            current_height = target_height;
            resizeToCurrentHeight();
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

            float availW = std::max(120.0f, (float)config->win_width - cursorX - 54.0f);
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

    void resizeToCurrentHeight() {
        RECT rc;
        GetWindowRect(hwnd, &rc);
        SetWindowPos(hwnd, HWND_TOPMOST, rc.left, rc.top, config->win_width, (int)current_height, SWP_NOACTIVATE);
        ShellUtils::applyRoundedRegion(hwnd, config->win_width, (int)current_height, config->corner_radius);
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

        // Continuous Chat Mode (? chip): Enter sends the prompt and clears the box for follow-ups
        if (active_chip.has_value() && active_chip->trigger == L"?") {
            std::wstring trimmed = AppConfig::trim(input_text);
            if (!trimmed.empty() && !results.empty() && results[0].on_execute) {
                auto fn = results[0].on_execute;
                input_text.clear();
                caret_pos = 0;
                sel_anchor = 0;
                fn();
                updateQuery();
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

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
        HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, memBmp);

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
            Gdiplus::SolidBrush bgBrush(Gdiplus::Color(240, bgR, bgG, bgB));
            g.FillPath(&bgBrush, &borderPath);

            Gdiplus::Pen borderPen(Gdiplus::Color(85, 255, 255, 255), 1.2f);
            g.DrawPath(&borderPen, &borderPath);

            float fInput = (float)config->font_size;
            float fTitle = std::max(11.0f, fInput - 2.0f);
            float fSub = std::max(10.0f, fInput - 4.5f);

            Gdiplus::FontFamily fontFam(L"Segoe UI");
            Gdiplus::Font inputFont(&fontFam, fInput, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font chipFont(&fontFam, std::max(11.0f, fInput - 3.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font titleFont(&fontFam, fTitle, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font subFont(&fontFam, fSub, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font catFont(&fontFam, 10.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font badgeFont(&fontFam, 10, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font menuFont(&fontFam, 13.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

            Gdiplus::SolidBrush whiteBrush(Gdiplus::Color(255, 245, 245, 250));
            Gdiplus::SolidBrush mutedBrush(Gdiplus::Color(255, 145, 148, 160));
            Gdiplus::SolidBrush ghostBrush(Gdiplus::Color(150, 145, 148, 160));

            int baseHdrH = config->header_height;
            int hdrH = current_header_h;
            float midY = baseHdrH / 2.0f;

            Gdiplus::Pen iconPen(Gdiplus::Color(220, acR, acG, acB), 2.0f);
            g.DrawEllipse(&iconPen, 20.0f, midY - 9.0f, 14.0f, 14.0f);
            g.DrawLine(&iconPen, 32.0f, midY + 3.0f, 38.0f, midY + 9.0f);

            float cursorX = 50.0f;
            float textY = midY - (fInput * 0.68f);

            if (active_chip.has_value()) {
                Gdiplus::RectF box;
                g.MeasureString(active_chip->label.c_str(), -1, &chipFont, Gdiplus::PointF(0, 0), &box);
                float chipW = box.Width + 20.0f;
                float chipH = 28.0f;
                float chipY = (baseHdrH - chipH) / 2.0f;

                Gdiplus::GraphicsPath chipPath;
                addRoundedRect(chipPath, cursorX, chipY, chipW, chipH, 8.0f);
                Gdiplus::SolidBrush chipBg(Gdiplus::Color(
                    230, GetRValue(active_chip->color), GetGValue(active_chip->color), GetBValue(active_chip->color)));
                g.FillPath(&chipBg, &chipPath);
                g.DrawString(active_chip->label.c_str(), -1, &chipFont,
                    Gdiplus::PointF(cursorX + 10.0f, chipY + 5.0f), &whiteBrush);

                cursorX += chipW + 10.0f;
            }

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

            Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
            QpMarkdown::configureTypographicFormat(fmt);

            if (input_text.empty() && !active_chip.has_value()) {
                g.DrawString(L"Search", -1, &inputFont, Gdiplus::RectF(cursorX, textY, 300.0f, fInput * 1.5f), &fmt, &mutedBrush);
            } else {
                float availW = std::max(120.0f, (float)w - cursorX - 54.0f);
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
                        Gdiplus::SolidBrush selFill(Gdiplus::Color(115, acR, acG, acB));
                        g.FillRectangle(&selFill, x1, curY, std::max(2.0f, x2 - x1), fInput * 1.32f);
                    }

                    if (!ln.text.empty()) {
                        g.DrawString(ln.text.c_str(), -1, &inputFont,
                            Gdiplus::RectF(cursorX, curY, 10000.0f, lineH + 8.0f), &fmt, &whiteBrush);
                    }

                    if (caret_pos >= lnStart && caret_pos <= lnEnd) {
                        caretDrawX = cursorX + measureTextW(g, inputFont, fmt, ln.text.substr(0, caret_pos - lnStart));
                        caretDrawY = curY;
                    }

                    if (i + 1 < lines.size()) curY += lineH;
                }

                if (input_text.empty() && isAns && active_chip.has_value() && active_chip->trigger == L"?") {
                    g.DrawString(L"Ask a follow-up...", -1, &inputFont,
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

            gear_rect = { w - 44, (int)(midY - 15), w - 14, (int)(midY + 15) };
            g.DrawString(L"\u2699", -1, &inputFont, Gdiplus::PointF((float)gear_rect.left + 5, textY), &mutedBrush);

            row_rects.clear();
            answer_scroll_track = { 0, 0, 0, 0 };

            if (isAns) {
                Gdiplus::Pen divPen(Gdiplus::Color(40, 255, 255, 255), 1.0f);
                g.DrawLine(&divPen, 12, hdrH, w - 12, hdrH);

                Gdiplus::RectF card(14.0f, (float)hdrH + 10.0f, (float)w - 28.0f, (float)std::max(40, h - hdrH - 20));
                Gdiplus::GraphicsPath cPath;
                addRoundedRect(cPath, card.X, card.Y, card.Width, card.Height, std::min(10.0f, (float)std::max(6, config->corner_radius)));
                Gdiplus::SolidBrush cBg(Gdiplus::Color(30, acR, acG, acB));
                g.FillPath(&cBg, &cPath);
                Gdiplus::Pen cBorder(Gdiplus::Color(85, acR, acG, acB), 1.0f);
                g.DrawPath(&cBorder, &cPath);

                Gdiplus::SolidBrush accBrush(Gdiplus::Color(255, acR, acG, acB));
                g.DrawString(tCopy.c_str(), -1, &catFont, Gdiplus::PointF(card.X + 12.0f, card.Y + 9.0f), &accBrush);

                Gdiplus::RectF clipRect(card.X + 12.0f, card.Y + 30.0f, std::max(120.0f, card.Width - 34.0f), std::max(16.0f, card.Height - 40.0f));
                float baseMdFont = std::max(12.0f, fInput - 2.0f);
                md_layout.ensureBuilt(g, bCopy, clipRect.Width, baseMdFont);

                answer_content_h = std::max(40.0f, md_layout.total_height);
                answer_max_scroll = std::max(0.0f, answer_content_h - clipRect.Height);
                answer_scroll = std::clamp(answer_scroll, 0.0f, answer_max_scroll);

                Gdiplus::GraphicsState st = g.Save();
                g.SetClip(clipRect);
                md_layout.draw(g, clipRect.X, clipRect.Y, clipRect.Width, clipRect.Height,
                    answer_scroll, baseMdFont, config->bg_color, config->accent_color);
                g.Restore(st);

                if (answer_max_scroll > 1.0f && answer_content_h > 1.0f) {
                    float trackX = card.X + card.Width - 11.0f;
                    float trackY = clipRect.Y;
                    float trackH = clipRect.Height;
                    answer_scroll_track = { (LONG)(trackX - 6.0f), (LONG)trackY, (LONG)(trackX + 10.0f), (LONG)(trackY + trackH) };

                    Gdiplus::SolidBrush trackBr(Gdiplus::Color(30, 255, 255, 255));
                    Gdiplus::GraphicsPath trackPath;
                    addRoundedRect(trackPath, trackX, trackY, 5.0f, trackH, 2.5f);
                    g.FillPath(&trackBr, &trackPath);

                    float thumbH = std::max(26.0f, trackH * (trackH / answer_content_h));
                    float ratio = std::clamp(answer_scroll / answer_max_scroll, 0.0f, 1.0f);
                    float thumbY = trackY + ratio * (trackH - thumbH);

                    Gdiplus::SolidBrush thumbBr(Gdiplus::Color(dragging_scrollbar ? 220 : 145, acR, acG, acB));
                    Gdiplus::GraphicsPath thumbPath;
                    addRoundedRect(thumbPath, trackX, thumbY, 5.0f, thumbH, 2.5f);
                    g.FillPath(&thumbBr, &thumbPath);
                }
            } else if (!results.empty()) {
                Gdiplus::Pen divPen(Gdiplus::Color(40, 255, 255, 255), 1.0f);
                g.DrawLine(&divPen, 12, hdrH, w - 12, hdrH);

                float y = (float)hdrH + 6.0f;
                int rowH = config->row_height;
                float itemRadius = std::min(8.0f, (float)config->corner_radius);
                std::wstring lastCat;

                for (int i = 0; i < (int)results.size(); ++i) {
                    const auto& item = results[i];
                    if (item.category != lastCat) {
                        std::wstring catUpper = item.category;
                        for (auto& c : catUpper) c = (wchar_t)towupper(c);
                        g.DrawString(catUpper.c_str(), -1, &catFont, Gdiplus::PointF(18.0f, y + 3.0f), &mutedBrush);
                        y += CAT_H;
                        lastCat = item.category;
                    }

                    Gdiplus::RectF rowBox(10.0f, y, (float)w - 20.0f, (float)rowH - 4.0f);
                    row_rects.push_back({ i, { (LONG)rowBox.X, (LONG)rowBox.Y, (LONG)(rowBox.X + rowBox.Width), (LONG)(rowBox.Y + rowBox.Height) } });

                    bool sel = (i == selected_idx);
                    if (sel) {
                        Gdiplus::GraphicsPath selPath;
                        addRoundedRect(selPath, rowBox.X, rowBox.Y, rowBox.Width, rowBox.Height, itemRadius);
                        Gdiplus::SolidBrush selBg(Gdiplus::Color(55, acR, acG, acB));
                        g.FillPath(&selBg, &selPath);

                        Gdiplus::SolidBrush barBrush(Gdiplus::Color(255, acR, acG, acB));
                        g.FillRectangle(&barBrush, rowBox.X + 2.0f, rowBox.Y + 8.0f, 3.0f, rowBox.Height - 16.0f);
                    }

                    float badgeY = rowBox.Y + (rowBox.Height - 26.0f) / 2.0f;
                    Gdiplus::GraphicsPath badgePath;
                    addRoundedRect(badgePath, rowBox.X + 12.0f, badgeY, 34.0f, 26.0f, std::min(6.0f, itemRadius));
                    Gdiplus::SolidBrush badgeBg(Gdiplus::Color(
                        55, GetRValue(item.accent), GetGValue(item.accent), GetBValue(item.accent)));
                    g.FillPath(&badgeBg, &badgePath);
                    Gdiplus::SolidBrush badgeFg(Gdiplus::Color(
                        255, GetRValue(item.accent), GetGValue(item.accent), GetBValue(item.accent)));
                    g.DrawString(item.badge.c_str(), -1, &badgeFont,
                        Gdiplus::PointF(rowBox.X + 16.0f, badgeY + 6.0f), &badgeFg);

                    if (item.subtitle.empty()) {
                        float titleY = rowBox.Y + (rowBox.Height - fTitle * 1.35f) / 2.0f;
                        g.DrawString(item.title.c_str(), -1, &titleFont,
                            Gdiplus::PointF(rowBox.X + 56.0f, titleY), &whiteBrush);
                    } else {
                        float titleY = rowBox.Y + (rowBox.Height * 0.12f);
                        float subY = rowBox.Y + (rowBox.Height * 0.52f);
                        g.DrawString(item.title.c_str(), -1, &titleFont,
                            Gdiplus::PointF(rowBox.X + 56.0f, titleY), &whiteBrush);
                        g.DrawString(item.subtitle.c_str(), -1, &subFont,
                            Gdiplus::PointF(rowBox.X + 56.0f, subY), &mutedBrush);
                    }

                    y += rowH;
                }
            }

            // Integrated Themed Context Menu Overlay (anchored next to the selected suggestion)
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

                Gdiplus::SolidBrush dimBr(Gdiplus::Color(70, 0, 0, 0));
                g.FillRectangle(&dimBr, 0, hdrH + 1, w, h - hdrH - 1);

                float mRad = std::min(10.0f, (float)std::max(6, config->corner_radius));
                Gdiplus::GraphicsPath mPath;
                addRoundedRect(mPath, (float)mX, (float)mY, (float)MENU_W, (float)mH, mRad);

                BYTE mR = (BYTE)std::min(255, (int)bgR + 12);
                BYTE mG = (BYTE)std::min(255, (int)bgG + 12);
                BYTE mB = (BYTE)std::min(255, (int)bgB + 14);
                Gdiplus::SolidBrush mBg(Gdiplus::Color(250, mR, mG, mB));
                g.FillPath(&mBg, &mPath);

                Gdiplus::Pen mBorder(Gdiplus::Color(110, acR, acG, acB), 1.2f);
                g.DrawPath(&mBorder, &mPath);

                for (int i = 0; i < (int)menu_items.size(); ++i) {
                    float iy = (float)(mY + 6 + i * MENU_ITEM_H);
                    if (i == menu_idx) {
                        Gdiplus::GraphicsPath hPath;
                        addRoundedRect(hPath, (float)(mX + 6), iy, (float)(MENU_W - 12), (float)(MENU_ITEM_H - 2), 6.0f);
                        Gdiplus::SolidBrush hBg(Gdiplus::Color(80, acR, acG, acB));
                        g.FillPath(&hBg, &hPath);
                    }
                    g.DrawString(menu_items[i].label.c_str(), -1, &menuFont,
                        Gdiplus::PointF((float)(mX + 16), iy + 6.0f), &whiteBrush);
                }
            }
        }

        BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
    }

    int hitTestRow(POINT pt) const {
        for (const auto& rr : row_rects) {
            if (PtInRect(&rr.rc, pt)) return rr.result_idx;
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
        answer_scroll = ratio * answer_max_scroll;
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
                self->answer_scroll = std::clamp(
                    self->answer_scroll - (delta > 0 ? 48.0f : -48.0f),
                    0.0f, self->answer_max_scroll
                );
                InvalidateRect(h, nullptr, FALSE);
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
                if (std::abs(self->current_height - self->target_height) > 0.8f) {
                    self->current_height += (self->target_height - self->current_height) * 0.35f;
                    self->resizeToCurrentHeight();
                    changed = true;
                } else if (self->current_height != self->target_height) {
                    self->current_height = self->target_height;
                    self->resizeToCurrentHeight();
                    changed = true;
                }
                float targetAlpha = (float)self->config->opacity;
                if (self->current_alpha < targetAlpha) {
                    self->current_alpha = std::min(targetAlpha, self->current_alpha + 40.0f);
                    SetLayeredWindowAttributes(h, RGB(1, 0, 1), (BYTE)self->current_alpha, LWA_COLORKEY | LWA_ALPHA);
                    changed = true;
                }
                if (changed) InvalidateRect(h, nullptr, FALSE);
            } else if (wp == TIMER_CARET) {
                self->caret_visible = !self->caret_visible;
                InvalidateRect(h, nullptr, FALSE);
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
                        self->answer_title = L"Copied latest reply!  (Enter: send next, Esc: close)";
                    }
                    ShellUtils::copyTextToClipboard(h, extractLatestReply(bodyCopy));
                    InvalidateRect(h, nullptr, FALSE);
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
                }
                return 0;
            }

            if (wp == VK_DOWN || wp == VK_NEXT) {
                if (ansOpen) {
                    float step = (wp == VK_NEXT) ? 180.0f : 38.0f;
                    self->answer_scroll = std::clamp(self->answer_scroll + step, 0.0f, self->answer_max_scroll);
                    InvalidateRect(h, nullptr, FALSE);
                } else if (!self->results.empty()) {
                    self->selected_idx = (self->selected_idx + 1) % (int)self->results.size();
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            if (wp == VK_UP || wp == VK_PRIOR) {
                if (ansOpen) {
                    float step = (wp == VK_PRIOR) ? 180.0f : 38.0f;
                    self->answer_scroll = std::clamp(self->answer_scroll - step, 0.0f, self->answer_max_scroll);
                    InvalidateRect(h, nullptr, FALSE);
                } else if (!self->results.empty()) {
                    self->selected_idx = (self->selected_idx - 1 + (int)self->results.size()) % (int)self->results.size();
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
                    {
                        std::lock_guard<std::mutex> lock(self->answer_mtx);
                        self->answer_open = false;
                        self->answer_scroll = 0.0f;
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
