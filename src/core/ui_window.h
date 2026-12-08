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
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <functional>
#include <unordered_map>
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
        float pill_w = 0.0f;
        int level = 0; // Heading level 1..4 or list nest px
        std::wstring label;
        std::wstring raw_code; // Full code snippet for Copy button / Ctrl+Shift+C
        std::vector<LayoutLine> lines;
        std::vector<float> col_widths;
        std::vector<TableRowLayout> table_rows;
    };

    struct CodeCopyHit {
        std::wstring code;
        RECT rc{}; // Relative to chat viewport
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
            faceName.clear();
        }

        void ensure(float basePx, const std::wstring& face) {
            std::wstring fName = face.empty() ? L"Segoe UI" : face;
            if (regular && std::abs(basePx - baseSize) < 0.1f && faceName == fName) return;
            destroy();
            baseSize = basePx;
            faceName = fName;
            regular    = makeFont(basePx, FW_NORMAL, false, false, false, faceName.c_str());
            bold       = makeFont(basePx, FW_SEMIBOLD, false, false, false, faceName.c_str());
            italic     = makeFont(basePx, FW_NORMAL, true,  false, false, faceName.c_str());
            boldItalic = makeFont(basePx, FW_SEMIBOLD, true, false, false, faceName.c_str());
            strike     = makeFont(basePx, FW_NORMAL, false, false, true,  faceName.c_str());
            link       = makeFont(basePx, FW_NORMAL, false, true,  false, faceName.c_str());
            code       = makeFont(std::max(11.0f, basePx - 1.0f), FW_NORMAL, false, false, false, L"Consolas");
            h1         = makeFont(basePx + 4.5f, FW_SEMIBOLD, false, false, false, faceName.c_str());
            h2         = makeFont(basePx + 2.5f, FW_SEMIBOLD, false, false, false, faceName.c_str());
            h3         = makeFont(basePx + 1.0f, FW_SEMIBOLD, false, false, false, faceName.c_str());
            smallBold  = makeFont(std::max(10.5f, basePx - 2.5f), FW_SEMIBOLD, false, false, false, faceName.c_str());
            promptBold = makeFont(basePx + 1.5f, FW_SEMIBOLD, false, false, false, faceName.c_str());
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
        std::wstring cached_face;
        int cached_chat_style = -1;
        int cached_spacing = -1;
        float total_height = 0.0f;
        float last_turn_y = 0.0f;
        uint64_t version = 1;
        GdiFontSet fonts;
        std::vector<LayoutBlock> blocks;
        mutable std::vector<CodeCopyHit> code_copy_hits;
        std::wstring latest_code_block;

        void invalidate() {
            source_body.clear();
            cached_width = 0.0f;
            cached_chat_style = -1;
            cached_spacing = -1;
            blocks.clear();
            code_copy_hits.clear();
            latest_code_block.clear();
            total_height = 0.0f;
            last_turn_y = 0.0f;
            version++;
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
            latest_code_block.clear();
            total_height = 0.0f;
            last_turn_y = 0.0f;
            version++;

            fonts.ensure(baseFontPx, fName);
            float spMult = spacingFactor(lineSpacingMode);

            struct RawTurn { int kind; std::wstring text; };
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
                    if (tIdx > 0) curY += 16.0f;
                    last_turn_y = curY;

                    LayoutBlock blk;
                    blk.kind = BlockKind::UserTurn;
                    blk.y = curY;

                    auto uLines = splitLines(turn.text);
                    float yOff = 0.0f;
                    float maxLineW = 0.0f;

                    if (chatStyle == 0) {
                        float maxTextW = std::max(100.0f, width * 0.78f - 28.0f);
                        for (const auto& uln : uLines) {
                            std::vector<InlineSpan> sp = { { uln, false, false, false, false, false } };
                            auto wrapped = wrapRichSpans(hdc, fonts, sp, maxTextW, 0, false, false, nullptr, 0.0f, spMult);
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
                    } else if (chatStyle == 1) {
                        float maxTextW = std::max(100.0f, width - 20.0f);
                        float promptLineH = (baseFontPx + 1.5f) * (spMult * 0.95f);
                        for (const auto& uln : uLines) {
                            std::vector<InlineSpan> sp = { { uln, true, false, false, false, false } };
                            auto wrapped = wrapRichSpans(hdc, fonts, sp, maxTextW, 0, true, false,
                                fonts.promptBold, promptLineH, spMult);
                            for (auto& wl : wrapped) {
                                wl.y = yOff;
                                yOff += wl.h;
                                blk.lines.push_back(std::move(wl));
                            }
                        }
                        blk.h = yOff + 6.0f;
                    } else {
                        float maxTextW = std::max(100.0f, width - 16.0f);
                        for (const auto& uln : uLines) {
                            std::vector<InlineSpan> sp = { { uln, true, false, false, false, false } };
                            auto wrapped = wrapRichSpans(hdc, fonts, sp, maxTextW, 0, true, false, nullptr, 0.0f, spMult);
                            for (auto& wl : wrapped) {
                                wl.y = yOff;
                                yOff += wl.h;
                                blk.lines.push_back(std::move(wl));
                            }
                        }
                        blk.h = yOff + 4.0f;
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
                        auto wrapped = wrapRichSpans(hdc, fonts, sp, std::max(80.0f, width - 16.0f), 0, false, false, nullptr, 0.0f, spMult);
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

                    if (trimmed.rfind(L"```", 0) == 0) {
                        std::wstring lang = AppConfig::trim(trimmed.substr(3));
                        std::vector<std::wstring> codeLines;
                        std::wstring joinedCode;
                        i++;
                        while (i < rawLines.size()) {
                            if (AppConfig::trim(rawLines[i]).rfind(L"```", 0) == 0) {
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
                        curY += blk.h + 10.0f;
                        blocks.push_back(std::move(blk));
                        continue;
                    }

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
                                float maxCellH = fonts.baseSize * spMult;

                                for (size_t cIdx = 0; cIdx < numCols; ++cIdx) {
                                    std::wstring cellTxt = (cIdx < rawRows[rIdx].size()) ? rawRows[rIdx][cIdx] : L"";
                                    auto sp = parseInline(cellTxt);
                                    tr.cells[cIdx] = wrapRichSpans(hdc, fonts, sp,
                                        std::max(32.0f, blk.col_widths[cIdx] - 16.0f), 0, tr.is_header, false, nullptr, 0.0f, spMult);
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
                            blk.lines = wrapRichSpans(hdc, fonts, parseInline(hTxt), width, lvl, true, false, nullptr, 0.0f, spMult);
                            float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                            blk.h = textH + (lvl == 1 ? 6.0f : 3.0f);
                            curY += blk.h + 4.0f;
                            blocks.push_back(std::move(blk));
                            i++;
                            continue;
                        }
                    }

                    if (trimmed[0] == L'>') {
                        std::wstring qTxt = AppConfig::trim(trimmed.substr(1));
                        LayoutBlock blk;
                        blk.kind = BlockKind::Blockquote;
                        blk.y = curY;
                        blk.indent = 16.0f;
                        blk.lines = wrapRichSpans(hdc, fonts, parseInline(qTxt),
                            std::max(80.0f, width - blk.indent - 8.0f), 0, false, true, nullptr, 0.0f, spMult);
                        float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                        blk.h = textH + 6.0f;
                        curY += blk.h + 5.0f;
                        blocks.push_back(std::move(blk));
                        i++;
                        continue;
                    }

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
                            std::max(80.0f, width - blk.indent), 0, false, false, nullptr, 0.0f, spMult);
                        float textH = blk.lines.empty() ? 0.0f : (blk.lines.back().y + blk.lines.back().h);
                        blk.h = textH;
                        curY += blk.h + 4.0f;
                        blocks.push_back(std::move(blk));
                        i++;
                        continue;
                    }

                    LayoutBlock blk;
                    blk.kind = BlockKind::Paragraph;
                    blk.y = curY;
                    blk.lines = wrapRichSpans(hdc, fonts, parseInline(line), width, 0, false, false, nullptr, 0.0f, spMult);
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
                      const AppConfig& cfg, const std::wstring& copiedCodeSnippet) const {

            code_copy_hits.clear();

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
                        if (cfg.chat_style == 0) {
                            float px = std::max(2.0f, fW - blk.pill_w - 2.0f);
                            Gdiplus::GraphicsPath uPath;
                            addRoundedPath(uPath, px, by, blk.pill_w, blk.h, 11.0f);
                            Gdiplus::SolidBrush uBg(toGdipColor(pillFillCol, 255));
                            g.FillPath(&uBg, &uPath);
                            Gdiplus::Pen uPen(Gdiplus::Color(95, acR, acG, acB), 1.0f);
                            g.DrawPath(&uPen, &uPath);
                        } else if (cfg.chat_style == 1) {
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
                            Gdiplus::Pen hLine(Gdiplus::Color(strokeAlpha, light ? 0 : 255, light ? 0 : 255, light ? 0 : 255), 1.0f);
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
            }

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

            auto drawLines = [&](const std::vector<LayoutLine>& lines, float baseX, float baseY,
                                 int headingLevel, bool forceBold, COLORREF defaultCol, HFONT overrideFont = nullptr) {
                for (const auto& ln : lines) {
                    float ly = baseY + ln.y;
                    if (ly + ln.h < -4.0f || ly > fH + 4.0f) continue;
                    for (const auto& seg : ln.segs) {
                        HFONT f = overrideFont ? overrideFont : fonts.pickFont(seg, headingLevel, forceBold);
                        if (seg.code) {
                            drawTxt(f, colCodeTxt, baseX + seg.x + 4.0f, ly + 1.5f, seg.text);
                        } else {
                            COLORREF c = seg.link ? softAccCol : defaultCol;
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
                    if (cfg.chat_style == 0) {
                        float px = std::max(2.0f, fW - blk.pill_w - 2.0f);
                        drawLines(blk.lines, px + 14.0f, by + 8.0f, 0, false, colUserPillTxt);
                    } else if (cfg.chat_style == 1) {
                        drawLines(blk.lines, 14.0f, by + 3.0f, 0, true, softAccCol, fonts.promptBold);
                    } else {
                        drawLines(blk.lines, 4.0f, by + 2.0f, 0, true, softAccCol);
                    }
                    break;

                case BlockKind::InfoNote:
                    drawLines(blk.lines, 2.0f, by + 4.0f, 0, false, mutCol);
                    break;

                case BlockKind::Heading:
                    drawLines(blk.lines, 0.0f, by, blk.level, true, (blk.level <= 2) ? softAccCol : fgCol);
                    break;

                case BlockKind::Paragraph:
                    drawLines(blk.lines, 0.0f, by, 0, false, fgCol);
                    break;

                case BlockKind::ListItem:
                    drawTxt(fonts.bold, softAccCol, static_cast<float>(blk.level) + 2.0f, by + 1.0f, blk.label);
                    drawLines(blk.lines, blk.indent, by, 0, false, fgCol);
                    break;

                case BlockKind::Blockquote:
                    drawLines(blk.lines, blk.indent, by + 3.0f, 0, false, mutCol);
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
                            const AppConfig& cfg, const std::wstring& copiedCodeSnippet) {
            if (reqW <= 0 || reqH <= 0) return;

            COLORREF effTxt = cfg.effectiveTextColor();
            if (dc && bmp && bits && w == reqW && h == reqH &&
                layoutVer == layout.version &&
                std::abs(scrollY - curScroll) < 0.25f &&
                bg == cfg.bg_color && acc == cfg.accent_color && txt == effTxt &&
                style == cfg.chat_style && codeStyle == cfg.chat_code_style &&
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

            layout.drawToDC(dc, reqW, reqH, curScroll, cfg, copiedCodeSnippet);
            GdiFlush();
            size_t totalPx = static_cast<size_t>(reqW) * static_cast<size_t>(reqH);
            for (size_t i = 0; i < totalPx; ++i) {
                bits[i] |= 0xFF000000u; // Restore opaque alpha after ClearType GDI TextOutW
            }

            layoutVer = layout.version;
            scrollY = curScroll;
            bg = cfg.bg_color;
            acc = cfg.accent_color;
            txt = effTxt;
            style = cfg.chat_style;
            codeStyle = cfg.chat_code_style;
            copiedSnip = copiedCodeSnippet;
        }
    };
} // namespace QpMarkdown

class PaletteWindow {
public:
    static constexpr int RECENT_HDR_H = 24;
    static constexpr int DOCK_H = 44;
    static constexpr int MAX_INPUT_LINES = 4;
    static constexpr int MENU_ITEM_H = 34;
    static constexpr int MENU_W = 232;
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

    struct DockAction {
        std::wstring label;
        std::wstring action;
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
    std::wstring copied_code_snippet;
    mutable std::mutex answer_mtx;
    QpMarkdown::DocumentLayout md_layout;
    QpMarkdown::ViewportCache chat_cache;
    float answer_scroll = 0.0f;
    float target_scroll = 0.0f;
    float answer_max_scroll = 0.0f;
    float answer_content_h = 0.0f;
    bool answer_auto_scroll = true;
    RECT answer_scroll_track{};
    bool dragging_scrollbar = false;

    // 32-bit premultiplied ARGB layered backbuffer (atomic move/resize/render)
    HDC win_buf_dc = nullptr;
    HBITMAP win_buf_bmp = nullptr;
    HBITMAP win_buf_old = nullptr;
    void* win_buf_bits = nullptr;
    int win_buf_w = 0;
    int win_buf_h = 0;

    // Deterministic per-character width cache (eliminates typing/deletion horizontal wiggle)
    HDC meas_dc_ = nullptr;
    HFONT meas_font_ = nullptr;
    int meas_font_sz_ = 0;
    std::wstring meas_font_face_;
    std::unordered_map<wchar_t, float> char_width_cache_;

    int current_header_h = 56;
    float current_height = 56.0f;
    float target_height = 56.0f;
    float current_alpha = 0.0f;
    float sel_pill_y = 0.0f;
    bool sel_pill_init = false;
    bool caret_visible = true;
    bool is_visible = false;
    bool dragging_candidate = false;
    POINT drag_start_pt{};
    int drag_item_idx = -1;

    struct RowRect {
        int result_idx;
        RECT rc;
    };
    struct CatHeader {
        float y;
        std::wstring label;
    };
    std::vector<RowRect> row_rects;
    RECT gear_rect{};

    ~PaletteWindow() {
        destroyBackbuffer();
        destroyCharMeasure();
    }

    bool create(HINSTANCE hInst, AppConfig* cfg, std::vector<std::unique_ptr<IPlugin>>* plugList) {
        config = cfg;
        plugins = plugList;
        current_header_h = config->header_height;
        rebuildDockActions();

        int initialH = computeCollapsedHeight();
        current_height = (float)initialH;
        target_height = (float)initialH;

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"QuickPaletteWindowClass";
        RegisterClassExW(&wc);

        int x = 0, y = 0;
        computeAnchoredTopLeft(initialH, x, y);

        hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
            wc.lpszClassName, L"QuickPalette",
            WS_POPUP,
            x, y, config->win_width, initialH,
            nullptr, nullptr, hInst, this
        );
        if (!hwnd) return false;

        ShellUtils::preparePerPixelLayeredWindow(hwnd);

        ctx.config = config;
        ctx.main_hwnd = hwnd;
        ctx.plugins = plugins;
        ctx.hide_palette = [this]() { hide(); };
        ctx.reload_config = [this]() {
            config->load();
            ShellUtils::setRunAtStartup(config->run_at_startup);
            rebuildDockActions();
            applyAppearance();
            for (auto& p : *plugins) p->onConfigReload(ctx);
            updateQuery();
        };
        ctx.refresh_results = [this]() { updateQuery(); };
        ctx.activate_chip = [this](const std::wstring& trig) {
            for (auto& p : *plugins) {
                if (auto ch = p->matchChip(trig)) {
                    active_chip = ch;
                    input_text.clear();
                    caret_pos = sel_anchor = 0;
                    updateQuery();
                    return;
                }
            }
        };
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
        applyAppearance();
        return true;
    }

    void applyAppearance() {
        ShellUtils::preparePerPixelLayeredWindow(hwnd);
        char_width_cache_.clear();
        md_layout.invalidate();
        chat_cache.invalidate();
        if (is_visible) {
            current_alpha = (float)config->opacity;
            presentLayered();
        }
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
        copied_code_snippet.clear();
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
        int initialH = computeCollapsedHeight();
        current_height = (float)initialH;
        target_height = (float)initialH;
        bool useFade = config->animations && config->anim_fade;
        current_alpha = useFade ? 12.0f : (float)config->opacity;

        ShellUtils::preparePerPixelLayeredWindow(hwnd);

        is_visible = true;
        caret_visible = true;
        presentLayered();

        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);

        SetTimer(hwnd, TIMER_ANIM, 16, nullptr);
        if (config->caret_blink) {
            SetTimer(hwnd, TIMER_CARET, 530, nullptr);
        } else {
            KillTimer(hwnd, TIMER_CARET);
        }
    }

    void hide() {
        is_visible = false;
        menu_open = false;
        rename_mode = false;
        dragging_scrollbar = false;
        sel_pill_init = false;
        copied_code_snippet.clear();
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
            if (!config->animations || !config->anim_height) {
                current_height = target_height;
            }
            presentLayered();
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

                    std::wstring url = tmpl;
                    std::wstring encoded = ShellUtils::urlEncode(trimmed);
                    size_t pos = url.find(L"{q}");
                    if (pos != std::wstring::npos) url.replace(pos, 3, encoded);
                    else url += encoded;
                    if (url.find(L"://") == std::wstring::npos) url = L"https://" + url;

                    SearchResult r;
                    r.id = L"fallback:web";
                    r.title = L"Search " + label + L" for \"" + trimmed + L"\"";
                    r.subtitle = L"";
                    r.category = L"Web";
                    r.badge = L"WEB";
                    r.dock_action = url;
                    r.score = 1;
                    r.accent = accent;
                    r.on_execute = [url]() {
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
        // Always default to index 0 (top-most in Top mode, bottom-most in Bottom mode)
        selected_idx = 0;
        recalcTargetHeight();
        presentLayered();
    }

private:
    float animLerpFactor(float baseRate) const {
        float speedScale = 0.55f + (std::clamp(config->anim_speed, 1, 10) - 1) * 0.16f;
        return std::clamp(baseRate * speedScale, 0.12f, 0.92f);
    }

    int padOuter() const {
        if (!config) return 12;
        if (config->padding_mode == 0) return 8;
        if (config->padding_mode == 2) return 18;
        return 12;
    }

    int effectiveRowStep() const {
        if (!config) return 48;
        return config->row_height + std::clamp(config->row_gap, 0, 8);
    }

    bool isChatMode() const {
        return active_chip.has_value() && active_chip->trigger == L"?";
    }

    bool isInputAtBottom() const {
        if (!config) return false;
        if (isChatMode()) return config->ai_input_pos == 1;
        return config->search_box_pos == 1;
    }

    bool isQuickDockVisible() const {
        return config && config->launcher_style == 1 && !active_chip.has_value() && !rename_mode && !answer_open;
    }

    bool isRecentChatsMode() const {
        return !results.empty() && results[0].category == L"Recent Chats";
    }

    int computeCollapsedHeight() const {
        int h = current_header_h;
        if (isQuickDockVisible()) h += DOCK_H + 8;
        return h;
    }

    // 0% offset sits flush at top-most (Top mode) or bottom-most (Bottom mode) of the screen
    void computeAnchoredTopLeft(int winH, int& outX, int& outY) const {
        int sx = GetSystemMetrics(SM_CXSCREEN);
        int sy = GetSystemMetrics(SM_CYSCREEN);
        outX = (sx - config->win_width) / 2;
        int pct = std::clamp(config->y_offset_percent, 0, 45);
        int offsetPx = (sy * pct) / 100;
        if (isInputAtBottom()) {
            int bottomEdge = sy - offsetPx;
            outY = std::clamp(bottomEdge - winH, 0, std::max(0, sy - winH));
        } else {
            outY = std::clamp(offsetPx, 0, std::max(0, sy - winH));
        }
    }

    // ==================== DETERMINISTIC CHAR MEASUREMENT (ZERO WIGGLE) ====================
    void destroyCharMeasure() {
        if (meas_font_) { DeleteObject(meas_font_); meas_font_ = nullptr; }
        if (meas_dc_) { DeleteDC(meas_dc_); meas_dc_ = nullptr; }
        meas_font_sz_ = 0;
        meas_font_face_.clear();
        char_width_cache_.clear();
    }

    void ensureCharMeasure() {
        std::wstring face = (config && !config->font_family.empty()) ? config->font_family : L"Segoe UI";
        int sz = config ? config->font_size : 16;
        if (meas_dc_ && meas_font_ && meas_font_sz_ == sz && meas_font_face_ == face) return;

        destroyCharMeasure();
        HDC screen = GetDC(nullptr);
        meas_dc_ = CreateCompatibleDC(screen);
        ReleaseDC(nullptr, screen);

        meas_font_ = CreateFontW(
            -sz, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face.c_str()
        );
        meas_font_sz_ = sz;
        meas_font_face_ = face;
        char_width_cache_.clear();
    }

    float getCharAdvance(wchar_t ch) {
        if (ch == L'\r' || ch == L'\n') return 0.0f;
        ensureCharMeasure();
        if (ch == L'\t') return getCharAdvance(L' ') * 4.0f;

        auto it = char_width_cache_.find(ch);
        if (it != char_width_cache_.end()) return it->second;

        HGDIOBJ old = SelectObject(meas_dc_, meas_font_);
        SIZE sz{};
        GetTextExtentPoint32W(meas_dc_, &ch, 1, &sz);
        SelectObject(meas_dc_, old);

        float w = std::max(1.0f, static_cast<float>(sz.cx));
        char_width_cache_[ch] = w;
        return w;
    }

    float measureDeterministic(const std::wstring& s) {
        float total = 0.0f;
        for (wchar_t c : s) total += getCharAdvance(c);
        return total;
    }

    // ==================== 32-BIT LAYERED BACKBUFFER ====================
    void destroyBackbuffer() {
        if (win_buf_dc) {
            if (win_buf_old) SelectObject(win_buf_dc, win_buf_old);
            if (win_buf_bmp) DeleteObject(win_buf_bmp);
            DeleteDC(win_buf_dc);
        }
        win_buf_dc = nullptr;
        win_buf_bmp = nullptr;
        win_buf_old = nullptr;
        win_buf_bits = nullptr;
        win_buf_w = win_buf_h = 0;
    }

    bool ensureBackbuffer(int w, int h) {
        if (win_buf_dc && win_buf_bmp && win_buf_bits && win_buf_w == w && win_buf_h == h) {
            return true;
        }
        destroyBackbuffer();
        HDC screenDC = GetDC(nullptr);
        win_buf_dc = CreateCompatibleDC(screenDC);
        ReleaseDC(nullptr, screenDC);

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h; // Top-down
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        win_buf_bmp = CreateDIBSection(win_buf_dc, &bmi, DIB_RGB_COLORS, &win_buf_bits, nullptr, 0);
        if (!win_buf_bmp || !win_buf_bits) {
            destroyBackbuffer();
            return false;
        }
        win_buf_old = (HBITMAP)SelectObject(win_buf_dc, win_buf_bmp);
        win_buf_w = w;
        win_buf_h = h;
        return true;
    }

    // Atomic per-pixel alpha render + move + resize via UpdateLayeredWindow (zero jitter, smooth corners)
    void presentLayered() {
        if (!hwnd || !is_visible) return;

        int w = config->win_width;
        int h = std::max(config->header_height, (int)std::round(current_height));
        if (w <= 0 || h <= 0) return;
        if (!ensureBackbuffer(w, h)) return;

        renderToBackbuffer(w, h);

        int x = 0, y = 0;
        computeAnchoredTopLeft(h, x, y);

        POINT ptDst{ x, y };
        SIZE szWnd{ w, h };
        POINT ptSrc{ 0, 0 };
        BLENDFUNCTION bf{};
        bf.BlendOp = AC_SRC_OVER;
        bf.BlendFlags = 0;
        bf.SourceConstantAlpha = static_cast<BYTE>(std::clamp((int)std::round(current_alpha), 0, 255));
        bf.AlphaFormat = AC_SRC_ALPHA;

        HDC screenDC = GetDC(nullptr);
        UpdateLayeredWindow(hwnd, screenDC, &ptDst, &szWnd, win_buf_dc, &ptSrc, 0, &bf, ULW_ALPHA);
        ReleaseDC(nullptr, screenDC);
    }

    void executeDockAction(const std::wstring& actionStr) {
        std::wstring low = toLower(AppConfig::trim(actionStr));
        if (low == L"internal:ask") {
            if (ctx.activate_chip) ctx.activate_chip(L"?");
            return;
        }
        if (low == L"internal:clipboard") {
            if (ctx.activate_chip) ctx.activate_chip(L"cb");
            return;
        }
        if (low == L"internal:settings") {
            openSettingsDirectly();
            return;
        }
        if (low == L"internal:lock") {
            hide();
            LockWorkStation();
            return;
        }
        if (low == L"internal:quit") {
            PostQuitMessage(0);
            return;
        }
        hide();
        ShellUtils::launchActionString(actionStr);
    }

    void rebuildDockActions() {
        dock_actions.clear();
        if (!config) return;
        for (const auto& item : config->dock_items) {
            DockAction da;
            da.label = item.label;
            da.action = item.action;
            da.icon = LineIcons::resolveForDockAction(item.label, item.action);
            std::wstring actCopy = item.action;
            da.fn = [this, actCopy]() { executeDockAction(actCopy); };
            dock_actions.push_back(std::move(da));
        }
        if (dock_selected_idx >= (int)dock_actions.size()) dock_selected_idx = 0;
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

    static std::wstring cleanDockLabel(const std::wstring& title) {
        std::wstring lbl = AppConfig::trim(title);
        if (lbl.rfind(L"Open ", 0) == 0 && lbl.size() > 5) lbl = lbl.substr(5);
        if (lbl.size() > 9 && lbl.substr(lbl.size() - 9) == L" Homepage") {
            lbl = lbl.substr(0, lbl.size() - 9);
        }
        if (lbl.size() > 24) lbl = lbl.substr(0, 22) + L"..";
        return lbl;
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
        bool isClip = (item.category == L"Clipboard");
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
        } else if (isClip) {
            menu_items.push_back({ L"Paste Now", [this, item]() {
                hide();
                if (item.on_execute) item.on_execute();
            } });
            if (item.on_delete) {
                auto delFn = item.on_delete;
                menu_items.push_back({ L"Remove Clip", [this, delFn]() {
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

        // Pin / Unpin any app, file, folder, website, URL, setting, or command to Quick-Dock
        std::wstring dockAct = !item.dock_action.empty() ? item.dock_action : item.shell_path;
        if (dockAct.empty()) {
            if (item.id == L"internal:settings_gui") dockAct = L"internal:settings";
            else if (item.id == L"cb:open") dockAct = L"internal:clipboard";
            else if (item.id == L"qa:ask") dockAct = L"internal:ask";
        }
        if (!isHist && !isClip && !isCalc && !dockAct.empty()) {
            bool pinned = config->hasDockAction(dockAct);
            std::wstring lbl = cleanDockLabel(item.title);
            menu_items.push_back({ pinned ? L"Remove from Quick-Dock" : L"Add to Quick-Dock", [this, lbl, dockAct]() {
                config->toggleDockItem(lbl, dockAct);
                config->save();
                rebuildDockActions();
                menu_open = false;
                recalcTargetHeight();
                presentLayered();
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

        if (!isHist && !isClip && !item.id.empty() && item.id != L"calc:result" &&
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
        presentLayered();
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

    // Bottom Search mode flips ranking so index 0 (best match / newest clip) sits at the bottom-most row
    void computeLayoutMetrics(int winH, int& outHdrTopY, float& outDockY,
                              std::vector<float>& outRowYs, std::vector<CatHeader>& outCatHeaders) const {
        outRowYs.clear();
        outCatHeaders.clear();
        bool bottomBox = isInputAtBottom();
        bool dockVis = isQuickDockVisible();
        bool dockAbove = (config->dock_position == 1);
        bool grouped = config->categorize_results || isRecentChatsMode();
        int step = effectiveRowStep();
        int n = (int)results.size();
        outRowYs.assign(n, 0.0f);

        if (bottomBox) {
            outHdrTopY = std::max(0, winH - current_header_h);
            float bottomCursor = (float)outHdrTopY - 8.0f;

            if (dockVis && !dockAbove) {
                outDockY = bottomCursor - 34.0f;
                bottomCursor = outDockY - 8.0f;
            } else {
                outDockY = 10.0f;
            }

            // Walk upward from index 0 (bottom-most, best match) to index n-1 (top-most)
            for (int i = 0; i < n; ++i) {
                bottomCursor -= (float)step;
                outRowYs[i] = bottomCursor;
                if (grouped && (i == n - 1 || results[i].category != results[i + 1].category)) {
                    bottomCursor -= (float)RECENT_HDR_H;
                    outCatHeaders.push_back({ bottomCursor + 4.0f, results[i].category });
                }
            }
            if (dockVis && dockAbove) {
                outDockY = std::max(10.0f, bottomCursor - (float)DOCK_H + 6.0f);
            }
        } else {
            outHdrTopY = 0;
            float y = (float)current_header_h + 8.0f;
            if (dockVis && dockAbove) {
                outDockY = y;
                y += (float)(DOCK_H + 4);
            } else {
                outDockY = y;
            }

            std::wstring lastCat;
            for (int i = 0; i < n; ++i) {
                if (grouped && results[i].category != lastCat) {
                    outCatHeaders.push_back({ y + 3.0f, results[i].category });
                    y += (float)RECENT_HDR_H;
                    lastCat = results[i].category;
                }
                outRowYs[i] = y;
                y += (float)step;
            }

            if (dockVis && !dockAbove) {
                outDockY = (n == 0) ? ((float)current_header_h + 10.0f) : (y + 4.0f);
            }
        }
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
            int maxBodyH = std::clamp((sy * std::clamp(config->chat_max_height_pct, 35, 80)) / 100, 180, 620);

            float contentW = std::max(160.0f, (float)config->win_width - (float)(padOuter() * 2 + 24));
            float baseFontPx = std::max(12.0f, (float)config->font_size - 2.0f);

            HDC hdc = GetDC(hwnd);
            if (hdc) {
                md_layout.ensureBuilt(hdc, bodyCopy, contentW, baseFontPx,
                    config->font_family, config->chat_style, config->chat_line_spacing);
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
                if (!config->animations || !config->anim_scroll) answer_scroll = target_scroll;
            }

            target_height = (float)(current_header_h + viewH + 22);
            if (!config->animations || !config->anim_height) {
                current_height = target_height;
            }
            return;
        }

        int h = current_header_h;
        bool dockVis = isQuickDockVisible();
        if (dockVis) h += DOCK_H + 8;

        if (!results.empty()) {
            h += (dockVis ? 6 : 14);
            bool grouped = config->categorize_results || isRecentChatsMode();
            int step = effectiveRowStep();
            std::wstring lastCat;
            for (const auto& r : results) {
                if (grouped && r.category != lastCat) {
                    h += RECENT_HDR_H;
                    lastCat = r.category;
                }
                h += step;
            }
            h += 10;
        }

        if (menu_open && !menu_items.empty()) {
            int menuH = (int)menu_items.size() * MENU_ITEM_H + 12;
            int minH = current_header_h + menuH + 16;
            if (h < minH) h = minH;
        }

        target_height = (float)h;
        if (!config->animations || !config->anim_height) {
            current_height = target_height;
        }
    }

    struct WrappedLine {
        std::wstring text;
        size_t start_idx;
    };

    std::vector<WrappedLine> wrapInputLines(const std::wstring& text, float maxW) {
        std::vector<WrappedLine> lines;
        if (text.empty()) {
            lines.push_back({ L"", 0 });
            return lines;
        }

        if (text.find(L'\n') == std::wstring::npos && text.find(L'\r') == std::wstring::npos &&
            measureDeterministic(text) <= maxW) {
            lines.push_back({ text, 0 });
            return lines;
        }

        std::wstring cur;
        float curW = 0.0f;
        size_t lineStart = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            wchar_t c = text[i];
            if (c == L'\r') continue;
            if (c == L'\n') {
                lines.push_back({ cur, lineStart });
                cur.clear();
                curW = 0.0f;
                lineStart = i + 1;
                continue;
            }
            float cw = getCharAdvance(c);
            cur.push_back(c);
            curW += cw;
            if (cur.size() > 1 && curW > maxW) {
                size_t brk = cur.find_last_of(L" \\/", cur.size() - 2);
                if (brk != std::wstring::npos && brk > 0) {
                    lines.push_back({ cur.substr(0, brk + 1), lineStart });
                    lineStart += (brk + 1);
                    cur = cur.substr(brk + 1);
                    curW = measureDeterministic(cur);
                } else {
                    cur.pop_back();
                    lines.push_back({ cur, lineStart });
                    lineStart = i;
                    cur.assign(1, c);
                    curW = cw;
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

        bool hasChip = active_chip.has_value();
        bool showSearch = config->show_search_icon && !(hasChip && config->chip_replaces_search_icon);
        float cursorX = showSearch ? 50.0f : (float)(padOuter() + 10);

        if (hasChip) {
            cursorX += measureDeterministic(active_chip->label) + 32.0f;
        }

        float rightReserve = (answer_open && config->chat_show_model) ? 168.0f : (config->show_settings_icon ? 52.0f : 20.0f);
        float availW = std::max(100.0f, (float)config->win_width - cursorX - rightReserve);

        auto lines = wrapInputLines(input_text, availW);
        if (lines.size() > 1) {
            float lineH = (float)config->font_size * 1.4f;
            return config->header_height + (int)std::ceil((lines.size() - 1) * lineH);
        }
        return config->header_height;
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

        if (isQuickDockVisible() && input_text.empty() && results.empty()) {
            if (dock_selected_idx >= 0 && dock_selected_idx < (int)dock_actions.size()) {
                auto fn = dock_actions[dock_selected_idx].fn;
                if (fn) fn();
            }
            return;
        }

        if (isChatMode()) {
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

    void drawStandardCaret(Gdiplus::Graphics& g, float cx, float cy, float lineH, BYTE acR, BYTE acG, BYTE acB) const {
        if (!caret_visible || menu_open) return;
        Gdiplus::Color cCol(255, acR, acG, acB);
        if (config->caret_style == 0 || config->caret_style == 4) {
            Gdiplus::Pen pen(cCol, 1.8f);
            g.DrawLine(&pen, cx, cy + 1.0f, cx, cy + lineH * 0.88f);
        } else if (config->caret_style == 1) {
            Gdiplus::SolidBrush br(cCol);
            g.FillRectangle(&br, cx, cy + 1.0f, 3.0f, lineH * 0.88f);
        } else if (config->caret_style == 2) {
            Gdiplus::Pen pen(cCol, 2.0f);
            g.DrawLine(&pen, cx, cy + lineH * 0.92f, cx + 8.0f, cy + lineH * 0.92f);
        } else {
            Gdiplus::SolidBrush br(Gdiplus::Color(90, acR, acG, acB));
            g.FillRectangle(&br, cx, cy + 1.0f, 8.5f, lineH * 0.88f);
            Gdiplus::Pen pen(cCol, 1.4f);
            g.DrawLine(&pen, cx, cy + 1.0f, cx, cy + lineH * 0.88f);
        }
    }

    void drawTitleWithMatch(Gdiplus::Graphics& g, const Gdiplus::Font& font,
                            const std::wstring& title, float x, float y, float maxW, float boxH,
                            bool singleLine, bool isLight, COLORREF fgCol, COLORREF accCol) const {
        Gdiplus::StringFormat sf;
        sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        if (singleLine) sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        Gdiplus::SolidBrush normBr(QpMarkdown::toGdipColor(fgCol, 255));
        std::wstring qLow = toLower(AppConfig::trim(input_text));

        if (!config->highlight_matches || qLow.empty() || active_chip.has_value()) {
            g.DrawString(title.c_str(), -1, &font, Gdiplus::RectF(x, y, maxW, boxH), &sf, &normBr);
            return;
        }

        std::wstring tLow = toLower(title);
        size_t pos = tLow.find(qLow);
        if (pos == std::wstring::npos || pos + qLow.size() > title.size()) {
            g.DrawString(title.c_str(), -1, &font, Gdiplus::RectF(x, y, maxW, boxH), &sf, &normBr);
            return;
        }

        Gdiplus::StringFormat typFmt(Gdiplus::StringFormat::GenericTypographic());
        QpMarkdown::configureTypographicFormat(typFmt);
        if (singleLine) typFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        typFmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

        std::wstring pre = title.substr(0, pos);
        std::wstring hit = title.substr(pos, qLow.size());
        std::wstring suf = title.substr(pos + qLow.size());

        COLORREF hiCol = isLight ? QpMarkdown::blendColor(accCol, RGB(0, 0, 0), 45)
                                 : QpMarkdown::blendColor(accCol, RGB(255, 255, 255), 85);
        Gdiplus::SolidBrush hiBr(QpMarkdown::toGdipColor(hiCol, 255));

        auto measureRun = [&](const std::wstring& run) -> float {
            if (run.empty()) return 0.0f;
            Gdiplus::RectF b;
            g.MeasureString(run.c_str(), -1, &font, Gdiplus::PointF(0, 0), &typFmt, &b);
            return b.Width;
        };

        float cx = x;
        if (!pre.empty()) {
            float w1 = measureRun(pre);
            g.DrawString(pre.c_str(), -1, &font, Gdiplus::RectF(cx, y, maxW, boxH), &typFmt, &normBr);
            cx += w1;
        }
        if (!hit.empty() && cx < x + maxW - 4.0f) {
            float w2 = measureRun(hit);
            g.DrawString(hit.c_str(), -1, &font, Gdiplus::RectF(cx, y, std::max(10.0f, x + maxW - cx), boxH), &typFmt, &hiBr);
            cx += w2;
        }
        if (!suf.empty() && cx < x + maxW - 4.0f) {
            g.DrawString(suf.c_str(), -1, &font, Gdiplus::RectF(cx, y, std::max(10.0f, x + maxW - cx), boxH), &typFmt, &normBr);
        }
    }

    void renderToBackbuffer(int w, int h) {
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

        int pad = padOuter();
        int hdrH = current_header_h;
        int hdrTopY = 0;
        float dockY = 0.0f;
        std::vector<float> rowYs;
        std::vector<CatHeader> catHeaders;
        computeLayoutMetrics(h, hdrTopY, dockY, rowYs, catHeaders);

        RECT chatClipRc{ 0, 0, 0, 0 };
        if (isAns) {
            int clipX = pad + 8;
            int clipY = isInputAtBottom() ? 12 : (hdrH + 10);
            int clipW = std::max(140, w - (pad * 2 + 24));
            int clipH = std::max(24, h - hdrH - 22);
            chatClipRc = { clipX, clipY, clipX + clipW, clipY + clipH };

            float baseMdFont = std::max(12.0f, (float)config->font_size - 2.0f);
            md_layout.ensureBuilt(win_buf_dc, bCopy, (float)clipW, baseMdFont,
                config->font_family, config->chat_style, config->chat_line_spacing);
            answer_content_h = std::max(44.0f, md_layout.total_height);
            answer_max_scroll = std::max(0.0f, answer_content_h - (float)clipH);
            target_scroll = std::clamp(target_scroll, 0.0f, answer_max_scroll);
            answer_scroll = std::clamp(answer_scroll, 0.0f, answer_max_scroll);

            chat_cache.ensureRendered(win_buf_dc, md_layout, clipW, clipH,
                answer_scroll, *config, copied_code_snippet);
        }

        // Render directly into premultiplied 32-bit ARGB bitmap for glass-smooth anti-aliased corners
        {
            Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(win_buf_bits));
            Gdiplus::Graphics g(&canvas);
            g.Clear(Gdiplus::Color(0, 0, 0, 0));
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

            bool isLight = config->isLightTheme();
            COLORREF fgCol = config->effectiveTextColor();
            COLORREF mutCol = config->effectiveMutedColor();
            COLORREF softMutCol = isLight ? QpMarkdown::blendColor(mutCol, fgCol, 55)
                                          : QpMarkdown::blendColor(mutCol, fgCol, 70);
            COLORREF softAccCol = isLight ? QpMarkdown::blendColor(config->accent_color, RGB(0, 0, 0), 55)
                                          : QpMarkdown::blendColor(config->accent_color, RGB(255, 255, 255), 95);

            BYTE bgR = GetRValue(config->bg_color), bgG = GetGValue(config->bg_color), bgB = GetBValue(config->bg_color);
            BYTE acR = GetRValue(config->accent_color), acG = GetGValue(config->accent_color), acB = GetBValue(config->accent_color);

            float rad = std::min((float)config->corner_radius, (float)std::min(w, h) * 0.48f);

            Gdiplus::GraphicsPath bgPath;
            addRoundedRect(bgPath, 0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f, rad);
            Gdiplus::SolidBrush bgBrush(Gdiplus::Color(255, bgR, bgG, bgB));
            g.FillPath(&bgBrush, &bgPath);

            g.SetClip(&bgPath);

            std::wstring face = config->font_family.empty() ? L"Segoe UI" : config->font_family;
            Gdiplus::FontFamily reqFam(face.c_str());
            Gdiplus::FontFamily fallbackFam(L"Segoe UI");
            const Gdiplus::FontFamily* pFam = reqFam.IsAvailable() ? &reqFam : &fallbackFam;

            float fInput = (float)config->font_size;
            float fTitle = std::max(12.0f, fInput - 1.5f);
            float fSub   = std::max(10.5f, fInput - 4.0f);

            Gdiplus::Font inputFont(pFam, fInput, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font focusCharFont(pFam, fInput + 3.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font chipFont(pFam, std::max(11.0f, fInput - 3.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font titleFont(pFam, fTitle, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font subFont(pFam, fSub, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font metaFont(pFam, 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font catFont(pFam, 10.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font dockFont(pFam, 12.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font menuFont(pFam, 13.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

            Gdiplus::SolidBrush fgBrush(QpMarkdown::toGdipColor(fgCol, 255));
            Gdiplus::SolidBrush mutedBrush(QpMarkdown::toGdipColor(mutCol, 255));
            Gdiplus::SolidBrush softBrush(QpMarkdown::toGdipColor(softMutCol, 255));
            Gdiplus::SolidBrush ghostBrush(QpMarkdown::toGdipColor(mutCol, 155));
            Gdiplus::SolidBrush whiteBrush(Gdiplus::Color(255, 248, 250, 255));
            Gdiplus::SolidBrush focusCharBrush(Gdiplus::Color(255, acR, acG, acB));

            int baseHdrH = config->header_height;
            float hdrCenterY = (float)hdrTopY + baseHdrH * 0.5f;
            float textY = hdrCenterY - (fInput * 0.68f);

            bool hasChip = active_chip.has_value();
            bool showSearchIcon = config->show_search_icon && !(hasChip && config->chip_replaces_search_icon);
            float cursorX = showSearchIcon ? 50.0f : (float)(pad + 10);

            if (showSearchIcon) {
                LineIcons::draw(g, LineIcons::IconKind::Search, 20.0f, hdrCenterY - 9.0f, 18.0f,
                    Gdiplus::Color(235, acR, acG, acB), 1.7f);
            }

            gear_rect = { 0, 0, 0, 0 };
            float rightReserve = (float)(pad + 8);
            if (config->show_settings_icon) {
                gear_rect = { w - 44, (int)(hdrCenterY - 15), w - 14, (int)(hdrCenterY + 15) };
                LineIcons::draw(g, LineIcons::IconKind::Gear, (float)gear_rect.left + 7.0f, hdrCenterY - 8.5f, 17.0f,
                    QpMarkdown::toGdipColor(mutCol, 215), 1.45f);
                rightReserve = 52.0f;
            }

            if (isAns && config->chat_show_model && !tCopy.empty()) {
                Gdiplus::RectF tagBox;
                g.MeasureString(tCopy.c_str(), -1, &metaFont, Gdiplus::PointF(0, 0), &tagBox);
                float tagW = std::min(165.0f, tagBox.Width + 16.0f);
                float tagH = 22.0f;
                float anchorRight = config->show_settings_icon ? ((float)gear_rect.left - 8.0f) : ((float)w - (float)pad - 4.0f);
                float tagX = anchorRight - tagW;
                float tagY = hdrCenterY - tagH * 0.5f;

                Gdiplus::GraphicsPath tagPath;
                addRoundedRect(tagPath, tagX, tagY, tagW, tagH, 6.0f);
                Gdiplus::SolidBrush tagBg(Gdiplus::Color(18, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                g.FillPath(&tagBg, &tagPath);
                Gdiplus::Pen tagPen(Gdiplus::Color(35, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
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

            if (hasChip) {
                Gdiplus::RectF box;
                g.MeasureString(active_chip->label.c_str(), -1, &chipFont, Gdiplus::PointF(0, 0), &box);
                float chipW = box.Width + 20.0f;
                float chipH = 26.0f;
                float chipY = (float)hdrTopY + (baseHdrH - chipH) * 0.5f;

                BYTE cr = GetRValue(active_chip->color), cg = GetGValue(active_chip->color), cb = GetBValue(active_chip->color);
                Gdiplus::StringFormat cSf;
                cSf.SetAlignment(Gdiplus::StringAlignmentCenter);
                cSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);

                if (config->chip_style == 0) {
                    Gdiplus::GraphicsPath chipPath;
                    addRoundedRect(chipPath, cursorX, chipY, chipW, chipH, 8.0f);
                    Gdiplus::SolidBrush chipBg(Gdiplus::Color(230, cr, cg, cb));
                    g.FillPath(&chipBg, &chipPath);
                    g.DrawString(active_chip->label.c_str(), -1, &chipFont,
                        Gdiplus::RectF(cursorX, chipY, chipW, chipH), &cSf, &whiteBrush);
                } else if (config->chip_style == 1) {
                    Gdiplus::GraphicsPath chipPath;
                    addRoundedRect(chipPath, cursorX, chipY, chipW, chipH, 8.0f);
                    Gdiplus::SolidBrush chipBg(Gdiplus::Color(48, cr, cg, cb));
                    Gdiplus::Pen chipPen(Gdiplus::Color(115, cr, cg, cb), 1.0f);
                    g.FillPath(&chipBg, &chipPath);
                    g.DrawPath(&chipPen, &chipPath);
                    Gdiplus::SolidBrush cTxt(Gdiplus::Color(255, cr, cg, cb));
                    g.DrawString(active_chip->label.c_str(), -1, &chipFont,
                        Gdiplus::RectF(cursorX, chipY, chipW, chipH), &cSf, &cTxt);
                } else if (config->chip_style == 2) {
                    Gdiplus::GraphicsPath chipPath;
                    addRoundedRect(chipPath, cursorX, chipY, chipW, chipH, 8.0f);
                    Gdiplus::Pen chipPen(Gdiplus::Color(175, cr, cg, cb), 1.2f);
                    g.DrawPath(&chipPen, &chipPath);
                    Gdiplus::SolidBrush cTxt(Gdiplus::Color(255, cr, cg, cb));
                    g.DrawString(active_chip->label.c_str(), -1, &chipFont,
                        Gdiplus::RectF(cursorX, chipY, chipW, chipH), &cSf, &cTxt);
                } else {
                    Gdiplus::SolidBrush cTxt(Gdiplus::Color(255, cr, cg, cb));
                    g.DrawString(active_chip->label.c_str(), -1, &chipFont,
                        Gdiplus::RectF(cursorX, chipY, chipW, chipH), &cSf, &cTxt);
                }

                cursorX += chipW + 10.0f;
            }

            Gdiplus::StringFormat typFmt(Gdiplus::StringFormat::GenericTypographic());
            QpMarkdown::configureTypographicFormat(typFmt);
            float availW = std::max(100.0f, (float)w - cursorX - rightReserve);

            if (input_text.empty() && !hasChip) {
                if (config->show_placeholder) {
                    std::wstring ph = config->placeholder_text.empty()
                        ? L"Search or type ? to ask..."
                        : config->placeholder_text;
                    g.DrawString(ph.c_str(), -1, &inputFont,
                        Gdiplus::RectF(cursorX, textY, availW, fInput * 1.5f), &typFmt, &mutedBrush);
                }
                drawStandardCaret(g, cursorX, textY, fInput * 1.4f, acR, acG, acB);
            } else {
                float lineH = fInput * 1.4f;
                auto lines = wrapInputLines(input_text, availW);

                size_t sA = selStart(), sB = selEnd();
                bool focusCharActive = (config->caret_style == 4 && !hasSelection() && caret_pos > 0 && !menu_open);
                float caretDrawX = cursorX;
                float caretDrawY = textY;

                float curY = textY;
                for (size_t i = 0; i < lines.size(); ++i) {
                    const auto& ln = lines[i];
                    size_t lnStart = ln.start_idx;
                    size_t lnEnd = ln.start_idx + ln.text.size();

                    // Selection fill using deterministic character advances
                    if (sA != sB && sB > lnStart && sA < lnEnd) {
                        size_t hs = std::max(sA, lnStart) - lnStart;
                        size_t he = std::min(sB, lnEnd) - lnStart;
                        float x1 = cursorX + measureDeterministic(ln.text.substr(0, hs));
                        float x2 = cursorX + measureDeterministic(ln.text.substr(0, he));
                        Gdiplus::SolidBrush selFill(Gdiplus::Color(105, acR, acG, acB));
                        g.FillRectangle(&selFill, x1, curY, std::max(2.0f, x2 - x1), fInput * 1.32f);
                    }

                    // Draw each character at its exact deterministic advance X (ZERO horizontal wiggle)
                    float cx = cursorX;
                    for (size_t j = 0; j < ln.text.size(); ++j) {
                        size_t gIdx = lnStart + j;
                        wchar_t ch = ln.text[j];
                        float cw = getCharAdvance(ch);

                        if (gIdx == caret_pos) {
                            caretDrawX = cx;
                            caretDrawY = curY;
                        }

                        bool isFocusGlyph = (focusCharActive && gIdx == caret_pos - 1);
                        if (isFocusGlyph) {
                            if (ch == L' ') {
                                Gdiplus::SolidBrush spBr(Gdiplus::Color(185, acR, acG, acB));
                                g.FillRectangle(&spBr, cx + 0.5f, curY + fInput * 1.12f, std::max(5.0f, cw), 2.5f);
                            } else {
                                g.DrawString(&ch, 1, &focusCharFont,
                                    Gdiplus::PointF(cx - 0.5f, curY - 2.6f), &typFmt, &focusCharBrush);
                            }
                            cx += cw + 2.2f;
                        } else {
                            if (ch != L' ') {
                                g.DrawString(&ch, 1, &inputFont, Gdiplus::PointF(cx, curY), &typFmt, &fgBrush);
                            }
                            cx += cw;
                        }
                    }

                    if (caret_pos == lnEnd) {
                        caretDrawX = cx;
                        caretDrawY = curY;
                    }

                    if (i + 1 < lines.size()) curY += lineH;
                }

                if (input_text.empty() && hasChip && active_chip->trigger == L"?") {
                    if (config->show_placeholder) {
                        const wchar_t* ph = isAns ? L"Ask a follow-up..." : L"Type to start a new chat...";
                        g.DrawString(ph, -1, &inputFont,
                            Gdiplus::RectF(cursorX + 4.0f, textY, availW, lineH + 8.0f), &typFmt, &mutedBrush);
                    }
                } else if (!current_ghost.empty() && !isAns && lines.size() == 1 &&
                           caret_pos == input_text.size() && !hasSelection() && config->show_placeholder) {
                    float ghostW = measureDeterministic(current_ghost);
                    if ((caretDrawX - cursorX) + ghostW <= availW) {
                        g.DrawString(current_ghost.c_str(), -1, &inputFont,
                            Gdiplus::PointF(caretDrawX, textY), &typFmt, &ghostBrush);
                    }
                }

                if (!focusCharActive) {
                    drawStandardCaret(g, caretDrawX, caretDrawY, lineH, acR, acG, acB);
                }
            }

            // Divider between search box and body
            bool hasBody = isAns || isQuickDockVisible() || !results.empty();
            if (hasBody && config->header_divider > 0) {
                float divY = isInputAtBottom() ? (float)hdrTopY : (float)hdrH;
                float inset = (config->header_divider == 2) ? 0.0f : (float)(pad + 4);
                Gdiplus::Pen divPen(Gdiplus::Color(isLight ? 26 : 24,
                    isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                g.DrawLine(&divPen, inset, divY, (float)w - inset, divY);
            }

            row_rects.clear();
            answer_scroll_track = { 0, 0, 0, 0 };

            // Configurable Quick-Dock
            if (isQuickDockVisible()) {
                float dx = (float)(pad + 4);
                float chipH = 30.0f;
                bool keyboardOnDock = input_text.empty() && results.empty();

                for (int i = 0; i < (int)dock_actions.size(); ++i) {
                    auto& act = dock_actions[i];
                    bool iconOnly = (config->dock_style == 2);
                    float chipW = 34.0f;
                    if (!iconOnly) {
                        Gdiplus::RectF lblBox;
                        g.MeasureString(act.label.c_str(), -1, &dockFont, Gdiplus::PointF(0, 0), &lblBox);
                        chipW = std::round(lblBox.Width) + 38.0f;
                    }
                    if (dx + chipW > (float)w - (float)(pad + 4)) {
                        act.rc = { 0, 0, 0, 0 };
                        continue;
                    }
                    act.rc = { (LONG)dx, (LONG)dockY, (LONG)(dx + chipW), (LONG)(dockY + chipH) };

                    bool active = (keyboardOnDock && i == dock_selected_idx) || (i == dock_hover_idx);
                    if (config->dock_style != 1) {
                        Gdiplus::GraphicsPath cp;
                        addRoundedRect(cp, dx, dockY, chipW, chipH, 15.0f);
                        if (active) {
                            Gdiplus::SolidBrush cBg(Gdiplus::Color(55, acR, acG, acB));
                            Gdiplus::Pen cPen(Gdiplus::Color(115, acR, acG, acB), 1.0f);
                            g.FillPath(&cBg, &cp);
                            g.DrawPath(&cPen, &cp);
                        } else if (config->dock_style == 0) {
                            Gdiplus::SolidBrush cBg(Gdiplus::Color(14, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255));
                            Gdiplus::Pen cPen(Gdiplus::Color(28, isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                            g.FillPath(&cBg, &cp);
                            g.DrawPath(&cPen, &cp);
                        }
                    } else if (active) {
                        Gdiplus::SolidBrush barBr(Gdiplus::Color(220, acR, acG, acB));
                        g.FillRectangle(&barBr, dx + 6.0f, dockY + chipH - 2.0f, chipW - 12.0f, 2.0f);
                    }

                    Gdiplus::Color icCol = active
                        ? Gdiplus::Color(255, acR, acG, acB)
                        : QpMarkdown::toGdipColor(softMutCol, 225);

                    if (iconOnly) {
                        LineIcons::draw(g, act.icon, dx + (chipW - 15.0f) * 0.5f, dockY + 7.5f, 15.0f, icCol, 1.45f);
                    } else {
                        LineIcons::draw(g, act.icon, dx + 11.0f, dockY + 8.0f, 14.0f, icCol, 1.4f);
                        Gdiplus::StringFormat dSf;
                        dSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                        g.DrawString(act.label.c_str(), -1, &dockFont,
                            Gdiplus::RectF(dx + 29.0f, dockY, chipW - 34.0f, chipH), &dSf, &fgBrush);
                    }

                    dx += chipW + 8.0f;
                }
            }

            if (isAns) {
                if (config->chat_scrollbar_style != 2 && answer_max_scroll > 1.0f && answer_content_h > 1.0f) {
                    float trackX = (float)w - (float)pad - 2.0f;
                    float trackY = (float)chatClipRc.top;
                    float trackH = (float)(chatClipRc.bottom - chatClipRc.top);
                    answer_scroll_track = { (LONG)(trackX - 8.0f), (LONG)trackY, (LONG)(trackX + 10.0f), (LONG)(trackY + trackH) };

                    float thumbH = std::max(28.0f, trackH * (trackH / answer_content_h));
                    float ratio = std::clamp(answer_scroll / answer_max_scroll, 0.0f, 1.0f);
                    float thumbY = trackY + ratio * (trackH - thumbH);

                    int thumbAlpha = (config->chat_scrollbar_style == 1 && !dragging_scrollbar) ? 55 : (dragging_scrollbar ? 220 : 120);
                    Gdiplus::SolidBrush thumbBr(Gdiplus::Color(thumbAlpha, acR, acG, acB));
                    Gdiplus::GraphicsPath thumbPath;
                    addRoundedRect(thumbPath, trackX, thumbY, 4.0f, thumbH, 2.0f);
                    g.FillPath(&thumbBr, &thumbPath);
                }
            } else if (!results.empty() && !rowYs.empty()) {
                int rowH = config->row_height;
                float pillRadius = std::min((float)config->item_radius, (float)rowH * 0.45f);
                bool recentMode = isRecentChatsMode();

                for (const auto& ch : catHeaders) {
                    std::wstring catUpper = ch.label;
                    for (auto& c : catUpper) c = (wchar_t)towupper(c);
                    g.DrawString(catUpper.c_str(), -1, &catFont,
                        Gdiplus::PointF((float)(pad + 10), ch.y), &mutedBrush);
                }

                float targetPillY = rowYs[std::clamp(selected_idx, 0, (int)rowYs.size() - 1)];
                if (!sel_pill_init || !config->animations || !config->anim_selection) {
                    sel_pill_y = targetPillY;
                    sel_pill_init = true;
                }

                COLORREF pillTint = (recentMode || (hasChip && active_chip->trigger == L"?"))
                    ? RGB(167, 139, 250)
                    : config->accent_color;
                BYTE pr = GetRValue(pillTint), pg = GetGValue(pillTint), pb = GetBValue(pillTint);

                float rowLeft = (float)pad;
                float rowW = std::max(120.0f, (float)w - (float)(pad * 2));
                Gdiplus::RectF pillBox(rowLeft, sel_pill_y, rowW, (float)rowH);

                if (config->selection_style == 0) {
                    Gdiplus::GraphicsPath selPath;
                    addRoundedRect(selPath, pillBox.X, pillBox.Y, pillBox.Width, pillBox.Height, pillRadius);
                    Gdiplus::SolidBrush selBg(Gdiplus::Color(48, pr, pg, pb));
                    Gdiplus::Pen selBorder(Gdiplus::Color(95, pr, pg, pb), 1.0f);
                    g.FillPath(&selBg, &selPath);
                    g.DrawPath(&selBorder, &selPath);
                } else if (config->selection_style == 1) {
                    Gdiplus::GraphicsPath selPath;
                    addRoundedRect(selPath, pillBox.X, pillBox.Y, pillBox.Width, pillBox.Height, pillRadius);
                    Gdiplus::SolidBrush selBg(Gdiplus::Color(36, pr, pg, pb));
                    g.FillPath(&selBg, &selPath);
                } else if (config->selection_style == 2) {
                    Gdiplus::GraphicsPath selPath;
                    addRoundedRect(selPath, pillBox.X, pillBox.Y, pillBox.Width, pillBox.Height, pillRadius);
                    Gdiplus::Pen selPen(Gdiplus::Color(145, pr, pg, pb), 1.2f);
                    g.DrawPath(&selPen, &selPath);
                } else if (config->selection_style == 3) {
                    Gdiplus::GraphicsPath barPath;
                    addRoundedRect(barPath, pillBox.X + 2.0f, pillBox.Y + 6.0f, 3.5f, pillBox.Height - 12.0f, 1.7f);
                    Gdiplus::SolidBrush barBr(Gdiplus::Color(240, pr, pg, pb));
                    g.FillPath(&barBr, &barPath);
                }

                Gdiplus::StringFormat rightSf;
                rightSf.SetAlignment(Gdiplus::StringAlignmentFar);
                rightSf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                rightSf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

                float iconSz = (float)std::clamp(config->icon_size, 12, 22);
                bool showIcons = (config->icon_mode != 3);

                for (int i = 0; i < (int)results.size(); ++i) {
                    const auto& item = results[i];
                    Gdiplus::RectF rowBox(rowLeft, rowYs[i], rowW, (float)rowH);
                    row_rects.push_back({ i, { (LONG)rowBox.X, (LONG)rowBox.Y, (LONG)(rowBox.X + rowBox.Width), (LONG)(rowBox.Y + rowBox.Height) } });

                    bool sel = (i == selected_idx);
                    float leftCursor = rowBox.X + 12.0f;

                    if (config->show_quick_numbers && i < 9) {
                        std::wstring numStr = std::to_wstring(i + 1);
                        g.DrawString(numStr.c_str(), -1, &metaFont,
                            Gdiplus::RectF(leftCursor, rowBox.Y, 16.0f, rowBox.Height), &rightSf, &mutedBrush);
                        leftCursor += 20.0f;
                    }

                    if (showIcons) {
                        Gdiplus::Color icCol = (config->icon_tint == 1)
                            ? Gdiplus::Color(sel ? 255 : 210, acR, acG, acB)
                            : (sel ? QpMarkdown::toGdipColor(fgCol, 255) : QpMarkdown::toGdipColor(softMutCol, 210));
                        LineIcons::drawForItem(g, *config, item.category, item.badge, item.title, item.shell_path,
                            leftCursor, rowBox.Y + ((float)rowH - iconSz) * 0.5f, iconSz, icCol, 1.45f);
                        leftCursor += iconSz + 12.0f;
                    }

                    std::wstring rightText;
                    if (recentMode) {
                        rightText = item.subtitle;
                    } else if (config->show_type_labels) {
                        rightText = LineIcons::friendlyTypeLabel(item.category, item.badge);
                    }

                    float rightMargin = 12.0f;
                    if (sel && config->show_selection_arrow) {
                        LineIcons::draw(g, LineIcons::IconKind::ArrowRight,
                            rowBox.X + rowBox.Width - 26.0f, rowBox.Y + ((float)rowH - 13.0f) * 0.5f,
                            13.0f, Gdiplus::Color(225, pr, pg, pb), 1.5f);
                        rightMargin = 32.0f;
                    }

                    float rightLabelW = 0.0f;
                    if (!rightText.empty()) {
                        Gdiplus::RectF rBox;
                        g.MeasureString(rightText.c_str(), -1, &metaFont, Gdiplus::PointF(0, 0), &rBox);
                        rightLabelW = std::min(165.0f, rBox.Width + 8.0f);
                        g.DrawString(rightText.c_str(), -1, &metaFont,
                            Gdiplus::RectF(rowBox.X + rowBox.Width - rightMargin - rightLabelW, rowBox.Y,
                                rightLabelW, rowBox.Height),
                            &rightSf, sel ? &softBrush : &mutedBrush);
                    }

                    float textMaxW = std::max(70.0f, rowBox.X + rowBox.Width - leftCursor - rightMargin - rightLabelW - 10.0f);
                    bool showTwoLines = (!recentMode && config->show_subtitles && !item.subtitle.empty());
                    COLORREF rowFg = (sel && config->selection_style == 4) ? softAccCol : fgCol;

                    if (!showTwoLines) {
                        drawTitleWithMatch(g, titleFont, item.title, leftCursor, rowBox.Y, textMaxW, rowBox.Height,
                            true, isLight, rowFg, config->accent_color);
                    } else {
                        drawTitleWithMatch(g, titleFont, item.title, leftCursor, rowBox.Y + rowBox.Height * 0.08f,
                            textMaxW, fTitle * 1.38f, false, isLight, rowFg, config->accent_color);

                        Gdiplus::StringFormat subSf;
                        subSf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                        subSf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
                        g.DrawString(item.subtitle.c_str(), -1, &subFont,
                            Gdiplus::RectF(leftCursor, rowBox.Y + rowBox.Height * 0.53f, textMaxW, fSub * 1.38f),
                            &subSf, &mutedBrush);
                    }
                }
            }

            // Integrated Themed Context Menu Overlay
            if (menu_open && !menu_items.empty()) {
                int mH = (int)menu_items.size() * MENU_ITEM_H + 12;
                int mX = w - MENU_W - pad - 4;
                int mY = isInputAtBottom() ? std::max(8, hdrTopY - mH - 8) : (hdrH + 8);

                for (const auto& rr : row_rects) {
                    if (rr.result_idx == selected_idx) {
                        mY = rr.rc.top;
                        break;
                    }
                }
                mY = std::clamp(mY, 8, std::max(8, h - mH - 8));
                menu_box = { mX, mY, mX + MENU_W, mY + mH };

                Gdiplus::SolidBrush dimBr(Gdiplus::Color(60, 0, 0, 0));
                g.FillRectangle(&dimBr, 0, 0, w, h);

                float mRad = std::min(10.0f, (float)std::max(6, config->corner_radius - 2));
                Gdiplus::GraphicsPath mPath;
                addRoundedRect(mPath, (float)mX, (float)mY, (float)MENU_W, (float)mH, mRad);

                COLORREF mCol = isLight ? QpMarkdown::blendColor(config->bg_color, RGB(0, 0, 0), 18)
                                        : QpMarkdown::blendColor(config->bg_color, RGB(255, 255, 255), 18);
                Gdiplus::SolidBrush mBg(QpMarkdown::toGdipColor(mCol, 254));
                g.FillPath(&mBg, &mPath);

                Gdiplus::Pen mBorder(Gdiplus::Color(95, acR, acG, acB), 1.0f);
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
                        &mSf, &fgBrush);
                }
            }

            // Reset clip and draw crisp anti-aliased outer border on top
            g.ResetClip();
            if (config->border_style == 1) {
                Gdiplus::GraphicsPath bp;
                addRoundedRect(bp, 0.75f, 0.75f, (float)w - 1.5f, (float)h - 1.5f, rad);
                Gdiplus::Pen borderPen(Gdiplus::Color(isLight ? 45 : 62,
                    isLight ? 0 : 255, isLight ? 0 : 255, isLight ? 0 : 255), 1.0f);
                g.DrawPath(&borderPen, &bp);
            } else if (config->border_style == 2) {
                Gdiplus::GraphicsPath bp;
                addRoundedRect(bp, 0.85f, 0.85f, (float)w - 1.7f, (float)h - 1.7f, rad);
                Gdiplus::Pen borderPen(Gdiplus::Color(135, acR, acG, acB), 1.25f);
                g.DrawPath(&borderPen, &bp);
            }
        }

        // Composite ClearType chat cache onto the 32-bit canvas while preserving rounded-corner alpha
        if (isAns && chat_cache.bits && chatClipRc.left >= 0) {
            uint32_t* dstBase = static_cast<uint32_t*>(win_buf_bits);
            const uint32_t* srcBase = chat_cache.bits;
            int copyW = std::min<int>(chat_cache.w, w - static_cast<int>(chatClipRc.left));
            int copyH = std::min<int>(chat_cache.h, h - static_cast<int>(chatClipRc.top));
            for (int row = 0; row < copyH; ++row) {
                int dy = chatClipRc.top + row;
                if (dy < 0 || dy >= h) continue;
                uint32_t* dstRow = dstBase + dy * w + chatClipRc.left;
                const uint32_t* srcRow = srcBase + row * chat_cache.w;
                for (int col = 0; col < copyW; ++col) {
                    uint32_t da = dstRow[col] >> 24;
                    if (da == 255) {
                        dstRow[col] = srcRow[col];
                    } else if (da > 0) {
                        uint32_t s = srcRow[col];
                        uint32_t sr = (((s >> 16) & 0xFF) * da + 127) / 255;
                        uint32_t sg = (((s >> 8)  & 0xFF) * da + 127) / 255;
                        uint32_t sb = (( s        & 0xFF) * da + 127) / 255;
                        dstRow[col] = (da << 24) | (sr << 16) | (sg << 8) | sb;
                    }
                }
            }
        }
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

    int hitTestCodeCopy(POINT pt) const {
        bool isAns = false;
        {
            std::lock_guard<std::mutex> lock(answer_mtx);
            isAns = answer_open;
        }
        if (!isAns) return -1;

        int pad = padOuter();
        int clipX = pad + 8;
        int clipY = isInputAtBottom() ? 12 : (current_header_h + 10);
        POINT rel{ pt.x - clipX, pt.y - clipY };
        for (int i = 0; i < (int)md_layout.code_copy_hits.size(); ++i) {
            if (PtInRect(&md_layout.code_copy_hits[i].rc, rel)) return i;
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
        presentLayered();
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
                self->presentLayered();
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
                float step = (delta > 0 ? -78.0f : 78.0f);
                self->target_scroll = std::clamp(self->target_scroll + step, 0.0f, self->answer_max_scroll);
                if (!self->config->animations || !self->config->anim_scroll) {
                    self->answer_scroll = self->target_scroll;
                    self->presentLayered();
                }
            }
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(h, &ps);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;

        case WM_TIMER:
            if (wp == TIMER_ANIM) {
                bool changed = false;
                float prevH = self->current_height;

                if (self->config->animations && self->config->anim_height) {
                    float hRate = self->animLerpFactor(0.38f);
                    if (std::abs(self->current_height - self->target_height) > 0.6f) {
                        self->current_height += (self->target_height - self->current_height) * hRate;
                        changed = true;
                    } else if (self->current_height != self->target_height) {
                        self->current_height = self->target_height;
                        changed = true;
                    }
                } else if (self->current_height != self->target_height) {
                    self->current_height = self->target_height;
                    changed = true;
                }

                // Keep selection pill locked in screen space when expanding upward from the bottom
                if (self->sel_pill_init && self->isInputAtBottom() && self->current_height != prevH) {
                    self->sel_pill_y += (self->current_height - prevH);
                }

                float targetAlpha = (float)self->config->opacity;
                if (self->current_alpha < targetAlpha) {
                    if (self->config->animations && self->config->anim_fade) {
                        float aStep = 28.0f * self->animLerpFactor(1.4f);
                        self->current_alpha = std::min(targetAlpha, self->current_alpha + aStep);
                    } else {
                        self->current_alpha = targetAlpha;
                    }
                    changed = true;
                }

                if (std::abs(self->answer_scroll - self->target_scroll) > 0.4f) {
                    if (self->config->animations && self->config->anim_scroll) {
                        self->answer_scroll += (self->target_scroll - self->answer_scroll) * self->animLerpFactor(0.36f);
                    } else {
                        self->answer_scroll = self->target_scroll;
                    }
                    changed = true;
                } else if (self->answer_scroll != self->target_scroll) {
                    self->answer_scroll = self->target_scroll;
                    changed = true;
                }

                if (self->sel_pill_init && !self->results.empty() && !self->answer_open) {
                    int idx = std::clamp(self->selected_idx, 0, (int)self->results.size() - 1);
                    int hdrTop = 0; float dY = 0.0f;
                    std::vector<float> rYs;
                    std::vector<CatHeader> chs;
                    self->computeLayoutMetrics((int)std::round(self->current_height), hdrTop, dY, rYs, chs);
                    float desiredY = (idx < (int)rYs.size()) ? rYs[idx] : self->sel_pill_y;

                    if (std::abs(self->sel_pill_y - desiredY) > 0.4f) {
                        if (self->config->animations && self->config->anim_selection) {
                            self->sel_pill_y += (desiredY - self->sel_pill_y) * self->animLerpFactor(0.45f);
                        } else {
                            self->sel_pill_y = desiredY;
                        }
                        changed = true;
                    } else if (self->sel_pill_y != desiredY) {
                        self->sel_pill_y = desiredY;
                        changed = true;
                    }
                }

                if (changed) self->presentLayered();
            } else if (wp == TIMER_CARET) {
                bool focusCharActive = (self->config->caret_style == 4 && !self->hasSelection() && self->caret_pos > 0);
                if (self->config->caret_blink && !focusCharActive) {
                    self->caret_visible = !self->caret_visible;
                    self->presentLayered();
                }
            }
            return 0;

        case WM_KEYDOWN: {
            self->caret_visible = true;
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;

            bool ansOpen = false;
            {
                std::lock_guard<std::mutex> lock(self->answer_mtx);
                ansOpen = self->answer_open;
            }

            if (self->menu_open) {
                if (wp == VK_ESCAPE || wp == VK_LEFT) {
                    self->menu_open = false;
                    self->recalcTargetHeight();
                    self->presentLayered();
                    return 0;
                }
                if (wp == VK_DOWN) {
                    self->menu_idx = (self->menu_idx + 1) % (int)self->menu_items.size();
                    self->presentLayered();
                    return 0;
                }
                if (wp == VK_UP) {
                    self->menu_idx = (self->menu_idx - 1 + (int)self->menu_items.size()) % (int)self->menu_items.size();
                    self->presentLayered();
                    return 0;
                }
                if (wp == VK_RETURN || wp == VK_RIGHT) {
                    self->executeMenuAction();
                    return 0;
                }
                return 0;
            }

            // Ctrl+, opens Settings anytime (even when gear icon is hidden)
            if (ctrl && wp == VK_OEM_COMMA) {
                self->openSettingsDirectly();
                return 0;
            }

            // Alt+1..9 quick launch when enabled
            if (alt && self->config->show_quick_numbers && !ansOpen && !self->results.empty()) {
                int digit = -1;
                if (wp >= '1' && wp <= '9') digit = (int)(wp - '1');
                else if (wp >= VK_NUMPAD1 && wp <= VK_NUMPAD9) digit = (int)(wp - VK_NUMPAD1);
                if (digit >= 0 && digit < (int)self->results.size()) {
                    self->selected_idx = digit;
                    self->executeSelected();
                    return 0;
                }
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
                self->presentLayered();
                return 0;
            }
            if (ctrl && shift && wp == 'C') {
                if (ansOpen && !self->md_layout.latest_code_block.empty()) {
                    self->copied_code_snippet = self->md_layout.latest_code_block;
                    self->chat_cache.invalidate();
                    ShellUtils::copyTextToClipboard(h, self->copied_code_snippet);
                    self->presentLayered();
                }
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
                        if (self->config->chat_show_model) self->answer_title = L"Copied";
                    }
                    ShellUtils::copyTextToClipboard(h, extractLatestReply(bodyCopy));
                    self->presentLayered();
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

            if (self->isQuickDockVisible() && self->input_text.empty() && self->results.empty()) {
                int nDock = (int)self->dock_actions.size();
                if (nDock > 0 && wp == VK_LEFT) {
                    self->dock_selected_idx = (self->dock_selected_idx - 1 + nDock) % nDock;
                    self->presentLayered();
                    return 0;
                }
                if (nDock > 0 && wp == VK_RIGHT) {
                    self->dock_selected_idx = (self->dock_selected_idx + 1) % nDock;
                    self->presentLayered();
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
                self->presentLayered();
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
                self->presentLayered();
                return 0;
            }
            if (wp == VK_HOME) {
                self->caret_pos = 0;
                if (!shift) self->sel_anchor = 0;
                self->presentLayered();
                return 0;
            }
            if (wp == VK_END) {
                self->caret_pos = self->input_text.size();
                if (!shift) self->sel_anchor = self->caret_pos;
                self->presentLayered();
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

            if (wp == VK_DOWN || wp == VK_NEXT || wp == VK_UP || wp == VK_PRIOR) {
                bool isDown = (wp == VK_DOWN || wp == VK_NEXT);
                if (ansOpen) {
                    float mag = (wp == VK_NEXT || wp == VK_PRIOR) ? 200.0f : 56.0f;
                    self->target_scroll = std::clamp(self->target_scroll + (isDown ? mag : -mag), 0.0f, self->answer_max_scroll);
                    if (!self->config->animations || !self->config->anim_scroll) {
                        self->answer_scroll = self->target_scroll;
                        self->presentLayered();
                    }
                } else if (!self->results.empty()) {
                    // Respect flipped visual order when Search Box is at the bottom
                    int dir = isDown ? 1 : -1;
                    if (self->isInputAtBottom()) dir = -dir;
                    int n = (int)self->results.size();
                    self->selected_idx = (self->selected_idx + dir + n) % n;
                    if (!self->config->animations || !self->config->anim_selection) {
                        int hdrTop = 0; float dY = 0.0f; std::vector<float> rYs; std::vector<CatHeader> chs;
                        self->computeLayoutMetrics((int)std::round(self->current_height), hdrTop, dY, rYs, chs);
                        if (self->selected_idx < (int)rYs.size()) self->sel_pill_y = rYs[self->selected_idx];
                    }
                    self->presentLayered();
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
                    self->presentLayered();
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
                    self->copied_code_snippet.clear();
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
                    self->presentLayered();
                }
                return 0;
            }
            if (self->config->show_settings_icon && PtInRect(&self->gear_rect, pt)) {
                self->openSettingsDirectly();
                return 0;
            }

            int copyIdx = self->hitTestCodeCopy(pt);
            if (copyIdx >= 0 && copyIdx < (int)self->md_layout.code_copy_hits.size()) {
                self->copied_code_snippet = self->md_layout.code_copy_hits[copyIdx].code;
                self->chat_cache.invalidate();
                ShellUtils::copyTextToClipboard(h, self->copied_code_snippet);
                self->presentLayered();
                return 0;
            }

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
                self->presentLayered();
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
                    self->presentLayered();
                }
                return 0;
            }
            int dIdx = self->hitTestDock(pt);
            if (dIdx != self->dock_hover_idx) {
                self->dock_hover_idx = dIdx;
                self->presentLayered();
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
                self->presentLayered();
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
