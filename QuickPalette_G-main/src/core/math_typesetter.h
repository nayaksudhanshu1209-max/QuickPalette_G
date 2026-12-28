#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <string>
#include <vector>
#include <memory>
#include <unordered_map>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <cwchar>

namespace QpMath {

    enum class FontRole : uint8_t {
        Upright = 0,   // Numbers, operators, \text, \mathrm, units, chemistry, functions
        Italic,        // Single-letter math variables (V, T, P, x, y, F)
        Bold,          // \mathbf, \textbf, bold headings
        BoldItalic,    // \boldsymbol, \bm
        Symbol         // Large operators, Greek, math symbols (Cambria Math)
    };

    // Cached HFONT pool keyed by (px_rounded, role) for fast, crisp ClearType rendering
    class MathFontPool {
        struct Key {
            int px;
            uint8_t role;
            bool operator==(const Key& o) const { return px == o.px && role == o.role; }
        };
        struct KeyHash {
            size_t operator()(const Key& k) const { return (static_cast<size_t>(k.px) << 4) ^ k.role; }
        };
        std::unordered_map<Key, HFONT, KeyHash> cache_;
        std::unordered_map<Key, TEXTMETRICW, KeyHash> metrics_;

        static HFONT createFont(int px, FontRole role) {
            int weight = (role == FontRole::Bold || role == FontRole::BoldItalic) ? FW_BOLD : FW_NORMAL;
            BOOL ital  = (role == FontRole::Italic || role == FontRole::BoldItalic) ? TRUE : FALSE;
            // Use Cambria for text/numbers/variables/bold (clean tight metrics); Cambria Math ONLY for extended symbols!
            const wchar_t* face = (role == FontRole::Symbol) ? L"Cambria Math" : L"Cambria";
            return CreateFontW(
                -px, 0, 0, 0, weight, ital, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face
            );
        }

    public:
        ~MathFontPool() { destroy(); }

        void destroy() {
            for (auto& kv : cache_) {
                if (kv.second) DeleteObject(kv.second);
            }
            cache_.clear();
            metrics_.clear();
        }

        HFONT get(float pxF, FontRole role) {
            int px = (std::max)(8, static_cast<int>(std::round(pxF)));
            Key k{ px, static_cast<uint8_t>(role) };
            auto it = cache_.find(k);
            if (it != cache_.end()) return it->second;
            HFONT f = createFont(px, role);
            cache_[k] = f;
            return f;
        }

        TEXTMETRICW getMetrics(HDC hdc, float pxF, FontRole role) {
            int px = (std::max)(8, static_cast<int>(std::round(pxF)));
            Key k{ px, static_cast<uint8_t>(role) };
            auto it = metrics_.find(k);
            if (it != metrics_.end()) return it->second;
            HFONT f = get(pxF, role);
            TEXTMETRICW tm{};
            if (hdc && f) {
                HGDIOBJ old = SelectObject(hdc, f);
                GetTextMetricsW(hdc, &tm);
                SelectObject(hdc, old);
            }
            metrics_[k] = tm;
            return tm;
        }

        float measureW(HDC hdc, float pxF, FontRole role, const std::wstring& txt) {
            if (txt.empty() || !hdc) return 0.0f;
            HFONT f = get(pxF, role);
            HGDIOBJ old = SelectObject(hdc, f);
            SIZE sz{};
            GetTextExtentPoint32W(hdc, txt.c_str(), static_cast<int>(txt.size()), &sz);
            SelectObject(hdc, old);
            return static_cast<float>(sz.cx);
        }
    };

    // ==================== FLATTENED 2D DRAW COMMANDS (FAST RENDER & HIT-TEST) ====================
    struct TextDrawCmd {
        float x = 0.0f;         // Relative to MathBox origin (0, 0)
        float baseline_y = 0.0f;// Baseline Y relative to MathBox top (0)
        float w = 0.0f;
        float px = 14.0f;
        FontRole role = FontRole::Upright;
        std::wstring text;
    };

    struct VectorDrawCmd {
        enum class Kind : uint8_t {
            Line = 0,       // Horizontal / vertical / diagonal stroke (fraction bar, overbar, cancel, arrow shaft)
            Radical,        // Vector radical tick + roof: (x, y, w, h) where roof sits at y, hook at x..x+x2
            DelimParenL,    // Stretched (
            DelimParenR,    // Stretched )
            DelimBracketL,  // Stretched [
            DelimBracketR,  // Stretched ]
            DelimBraceL,    // Stretched {
            DelimBraceR,    // Stretched }
            DelimBar,       // Stretched |
            DelimDoubleBar, // Stretched ||
            DelimAngleL,    // Stretched <
            DelimAngleR,    // Stretched >
            ArrowRight,     // Stretched -> at (x, y) width w
            ArrowLeft,      // Stretched <- at (x, y) width w
            ArrowEquilib,   // Stretched <=> harpoons at (x, y) width w
            BoxRect,        // \boxed{...} rounded rectangle (x, y, w, h)
            Hat,            // Vector circumflex ^ over (x..x+w, y)
            Tilde           // Vector ~ over (x..x+w, y)
        };
        Kind kind = Kind::Line;
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
        float extra = 0.0f;  // stroke thickness (px)
        float extra2 = 0.0f; // radical hook width (px)
    };

    struct MathBox {
        float width = 0.0f;
        float ascent = 0.0f;   // Distance from top (y=0) down to math baseline
        float descent = 0.0f;  // Distance from math baseline down to bottom
        std::vector<TextDrawCmd> texts;
        std::vector<VectorDrawCmd> vectors;

        float height() const { return ascent + descent; }

        void shift(float dx, float dy) {
            for (auto& t : texts)   { t.x += dx; t.baseline_y += dy; }
            for (auto& v : vectors) { v.x += dx; v.y += dy; }
        }

        void appendFrom(const MathBox& o, float dx, float dy) {
            texts.reserve(texts.size() + o.texts.size());
            for (auto t : o.texts) { t.x += dx; t.baseline_y += dy; texts.push_back(std::move(t)); }
            vectors.reserve(vectors.size() + o.vectors.size());
            for (auto v : o.vectors) { v.x += dx; v.y += dy; vectors.push_back(std::move(v)); }
        }

        void scaleAll(float s) {
            if (s <= 0.05f || std::abs(s - 1.0f) < 0.005f) return;
            width *= s;
            ascent *= s;
            descent *= s;
            for (auto& t : texts) {
                t.x *= s;
                t.baseline_y *= s;
                t.w *= s;
                t.px = (std::max)(8.0f, t.px * s);
            }
            for (auto& v : vectors) {
                v.x *= s;
                v.y *= s;
                v.w *= s;
                v.h *= s;
                v.extra *= s;
                v.extra2 *= s;
            }
        }
    };

    // ==================== 2D MATH / PHYSICS / CHEMISTRY AST ====================
    namespace Detail {

        struct Node {
            enum class Kind : uint8_t {
                Row = 0,        // Horizontal sequence of children
                Atom,           // Single styled text/symbol atom
                Space,          // Explicit horizontal kern (extra = em units)
                Frac,           // children[0]=num, children[1]=den; flag_bool = drawBar (false for \binom)
                Sqrt,           // children[0]=radicand, children[1]=optional index
                Scripts,        // children[0]=base, children[1]=sub (nullable), children[2]=sup (nullable); flag_bool = limitsAboveBelow
                Delim,          // children[0]=inner; text=leftDelim, text2=rightDelim
                Accent,         // children[0]=inner; text=accent kind (vec, hat, bar, overline, underline, tilde, dot, ddot, cancel, boxed)
                OverUnder,      // children[0]=base, children[1]=over (nullable), children[2]=under (nullable)
                ExtArrow,       // text=arrowKind ("->", "<-", "<=>"), children[0]=above (nullable), children[1]=below (nullable)
                Grid            // Matrix / cases / aligned: grid_rows; text=envName
            };
            Kind kind = Kind::Row;
            std::wstring text;
            std::wstring text2;
            FontRole role = FontRole::Upright;
            float space_em = 0.0f;
            bool flag_bool = true;
            bool is_big_op = false;
            bool is_bin_op = false;
            bool is_rel_op = false;
            bool force_upright = false;
            std::vector<std::unique_ptr<Node>> children;
            std::vector<std::vector<std::unique_ptr<Node>>> grid_rows;
        };

        inline std::unique_ptr<Node> makeNode(Node::Kind k) {
            auto n = std::make_unique<Node>();
            n->kind = k;
            return n;
        }

        inline std::unique_ptr<Node> makeAtom(const std::wstring& txt, FontRole r = FontRole::Upright,
                                              bool bin = false, bool rel = false, bool bigOp = false) {
            auto n = makeNode(Node::Kind::Atom);
            n->text = txt;
            n->role = r;
            n->is_bin_op = bin;
            n->is_rel_op = rel;
            n->is_big_op = bigOp;
            return n;
        }

        inline std::unique_ptr<Node> makeSpace(float em) {
            auto n = makeNode(Node::Kind::Space);
            n->space_em = em;
            return n;
        }

        inline std::wstring trimW(const std::wstring& s) {
            size_t a = s.find_first_not_of(L" \t\r\n");
            if (a == std::wstring::npos) return L"";
            size_t b = s.find_last_not_of(L" \t\r\n");
            return s.substr(a, b - a + 1);
        }

        // ==================== CHEMISTRY (\ce{...}) & UNITS (\pu{...}) PREPROCESSOR ====================
        // Translates mhchem \ce{...} syntax into standard LaTeX so the 2D math typesetter renders
        // stoichiometry subscripts, ionic charges, isotopes, reaction arrows with conditions, and phases!
        inline std::wstring expandChemExpr(const std::wstring& rawIn) {
            std::wstring s = trimW(rawIn);
            std::wstring out;
            out.reserve(s.size() * 2);

            auto isElemFollow = [](wchar_t prev) -> bool {
                return iswalpha(prev) || prev == L')' || prev == L']' || prev == L'}';
            };

            size_t i = 0;
            const size_t n = s.size();
            while (i < n) {
                // 1. Reaction arrows with optional [above][below] conditions
                auto tryArrow = [&](const wchar_t* tok, const wchar_t* cmd) -> bool {
                    size_t tl = wcslen(tok);
                    if (s.compare(i, tl, tok) != 0) return false;
                    i += tl;
                    std::wstring above, below;
                    if (i < n && s[i] == L'[') {
                        size_t rb = s.find(L']', i + 1);
                        if (rb != std::wstring::npos) {
                            above = expandChemExpr(s.substr(i + 1, rb - i - 1));
                            i = rb + 1;
                            if (i < n && s[i] == L'[') {
                                size_t rb2 = s.find(L']', i + 1);
                                if (rb2 != std::wstring::npos) {
                                    below = expandChemExpr(s.substr(i + 1, rb2 - i - 1));
                                    i = rb2 + 1;
                                }
                            }
                        }
                    }
                    out += L" ";
                    out += cmd;
                    if (!below.empty()) out += L"[" + below + L"]";
                    out += L"{" + above + L"} ";
                    return true;
                };

                if (tryArrow(L"<=>", L"\\xrightleftharpoons")) continue;
                if (tryArrow(L"<->", L"\\xleftrightarrow")) continue;
                if (tryArrow(L"->",  L"\\xrightarrow")) continue;
                if (tryArrow(L"<-",  L"\\xleftarrow")) continue;

                // 2. Hydration dot '*' between species: CuSO4*5H2O
                if (s[i] == L'*') {
                    out += L"\\cdot ";
                    i++;
                    continue;
                }

                // 3. Explicit superscript ^2+, ^2-, ^{3+}
                if (s[i] == L'^') {
                    i++;
                    if (i < n && s[i] == L'{') {
                        int d = 1;
                        size_t st = ++i;
                        while (i < n && d > 0) {
                            if (s[i] == L'{') d++;
                            else if (s[i] == L'}') d--;
                            if (d > 0) i++;
                        }
                        std::wstring grp = s.substr(st, i - st);
                        if (i < n && s[i] == L'}') i++;
                        out += L"^{\\mathrm{" + grp + L"}}";
                    } else {
                        size_t st = i;
                        while (i < n && (iswdigit(s[i]) || s[i] == L'+' || s[i] == L'-')) i++;
                        if (i > st) out += L"^{\\mathrm{" + s.substr(st, i - st) + L"}}";
                        else out += L"\\uparrow ";
                    }
                    continue;
                }

                // 4. Explicit subscript _
                if (s[i] == L'_') {
                    i++;
                    if (i < n && s[i] == L'{') {
                        int d = 1;
                        size_t st = ++i;
                        while (i < n && d > 0) {
                            if (s[i] == L'{') d++;
                            else if (s[i] == L'}') d--;
                            if (d > 0) i++;
                        }
                        std::wstring grp = s.substr(st, i - st);
                        if (i < n && s[i] == L'}') i++;
                        out += L"_{\\mathrm{" + grp + L"}}";
                    } else if (i < n) {
                        out += L"_{\\mathrm{" + std::wstring(1, s[i++]) + L"}}";
                    }
                    continue;
                }

                // 5. Phase states (s), (l), (g), (aq)
                if (s[i] == L'(') {
                    size_t rp = s.find(L')', i + 1);
                    if (rp != std::wstring::npos && rp - i <= 4) {
                        std::wstring stStr = s.substr(i + 1, rp - i - 1);
                        if (stStr == L"s" || stStr == L"l" || stStr == L"g" || stStr == L"aq") {
                            out += L"\\text{(" + stStr + L")}";
                            i = rp + 1;
                            continue;
                        }
                    }
                }

                // 6. Gas / precipitate standalone markers: " v " or trailing " v"
                if (s[i] == L'v' && (i > 0 && s[i - 1] == L' ') && (i + 1 == n || s[i + 1] == L' ')) {
                    out += L"\\downarrow";
                    i++;
                    continue;
                }

                // 7. Trailing ion charge '+' or '-' immediately attached to an element/subscript (e.g. Na+, OH-, NH4+, Fe3+)
                if ((s[i] == L'+' || s[i] == L'-') && i > 0 && !iswspace(s[i - 1]) &&
                    (i + 1 == n || iswspace(s[i + 1]) || s[i + 1] == L')' || s[i + 1] == L']' || s[i + 1] == L',')) {
                    // Check if single digit right before +/- was part of charge vs subscript: e.g. Fe2+ -> Fe^{2+}
                    out += L"^{" + std::wstring(1, s[i]) + L"}";
                    i++;
                    continue;
                }

                // 8. Digits right after an element / closing bracket become automatic subscripts (H2O, SO4, Ca(OH)2)
                if (iswdigit(s[i]) && i > 0 && isElemFollow(s[i - 1])) {
                    size_t st = i;
                    while (i < n && iswdigit(s[i])) i++;
                    // If immediately followed by +/- at end of token (e.g. Fe3+, SO4^2- already handled), keep as subscript unless it's pure charge?
                    // Standard mhchem: "Fe3+" -> Fe^{3+}, "NH4+" -> NH_4^+, "O2-" -> O_2^-. Only treat 2+/3+/2-/3- after letters as charge if single digit + +/-?
                    // Better: keep digits as subscript (standard for NH4+, O2-, SO42- needs ^2-); user writes Fe^3+ or Fe^{3+}.
                    out += L"_{" + s.substr(st, i - st) + L"}";
                    continue;
                }

                // 9. Preserve LaTeX commands inside \ce{...} (e.g. \Delta, \text{...})
                if (s[i] == L'\\' && i + 1 < n) {
                    size_t st = i++;
                    if (iswalpha(s[i])) {
                        while (i < n && iswalpha(s[i])) i++;
                    } else {
                        i++;
                    }
                    out += s.substr(st, i - st);
                    continue;
                }

                // 10. Chemical element letters rendered upright via \mathrm{...}
                if (iswalpha(s[i])) {
                    size_t st = i;
                    while (i < n && iswalpha(s[i])) i++;
                    out += L"\\mathrm{" + s.substr(st, i - st) + L"}";
                    continue;
                }

                // 11. Spaces around binary + between reactants
                if (s[i] == L'+' || s[i] == L'=') {
                    out += L" " + std::wstring(1, s[i]) + L" ";
                    i++;
                    continue;
                }

                out.push_back(s[i++]);
            }
            return out;
        }

        // Physical units helper: \pu{8.314 J mol-1 K-1} or \pu{2.5e-4 M}
        inline std::wstring expandPhysicalUnits(const std::wstring& rawIn) {
            std::wstring s = trimW(rawIn);
            std::wstring out;
            size_t i = 0, n = s.size();
            while (i < n) {
                // Scientific notation: 1.5e-4 or 6.022E23
                if ((s[i] == L'e' || s[i] == L'E') && i > 0 && iswdigit(s[i - 1]) &&
                    i + 1 < n && (iswdigit(s[i + 1]) || s[i + 1] == L'+' || s[i + 1] == L'-')) {
                    i++;
                    size_t st = i;
                    if (s[i] == L'+' || s[i] == L'-') i++;
                    while (i < n && iswdigit(s[i])) i++;
                    out += L"\\times 10^{" + s.substr(st, i - st) + L"}";
                    continue;
                }
                // Negative or positive exponent attached to unit word: mol-1, K-1, s-2, m2
                if (iswalpha(s[i])) {
                    size_t st = i;
                    while (i < n && iswalpha(s[i])) i++;
                    out += L"\\mathrm{" + s.substr(st, i - st) + L"}";
                    if (i < n && (s[i] == L'-' || iswdigit(s[i]))) {
                        size_t es = i;
                        if (s[i] == L'-') i++;
                        size_t dStart = i;
                        while (i < n && iswdigit(s[i])) i++;
                        if (i > dStart) {
                            out += L"^{" + s.substr(es, i - es) + L"}";
                        } else {
                            i = es;
                        }
                    }
                    continue;
                }
                if (s[i] == L'*') { out += L"\\cdot "; i++; continue; }
                if (s[i] == L' ') {
                    while (i < n && s[i] == L' ') i++;
                    if (!out.empty() && i < n) out += L"\\,";
                    continue;
                }
                out.push_back(s[i++]);
            }
            return out;
        }

        // ==================== RECURSIVE-DESCENT LATEX PARSER ====================
        class LatexParser {
            std::wstring s_;
            size_t pos_ = 0;

            static const std::unordered_map<std::wstring, std::wstring>& symbolTable() {
                static const std::unordered_map<std::wstring, std::wstring> kMap = {
                    // Greek lowercase
                    {L"alpha", L"\u03B1"}, {L"beta", L"\u03B2"}, {L"gamma", L"\u03B3"}, {L"delta", L"\u03B4"},
                    {L"epsilon", L"\u03B5"}, {L"varepsilon", L"\u03B5"}, {L"zeta", L"\u03B6"}, {L"eta", L"\u03B7"},
                    {L"theta", L"\u03B8"}, {L"vartheta", L"\u03B8"}, {L"iota", L"\u03B9"}, {L"kappa", L"\u03BA"},
                    {L"lambda", L"\u03BB"}, {L"mu", L"\u03BC"}, {L"nu", L"\u03BD"}, {L"xi", L"\u03BE"},
                    {L"pi", L"\u03C0"}, {L"varpi", L"\u03C0"}, {L"rho", L"\u03C1"}, {L"varrho", L"\u03C1"},
                    {L"sigma", L"\u03C3"}, {L"varsigma", L"\u03C3"}, {L"tau", L"\u03C4"}, {L"upsilon", L"\u03C5"},
                    {L"phi", L"\u03C6"}, {L"varphi", L"\u03C6"}, {L"chi", L"\u03C7"}, {L"psi", L"\u03C8"},
                    {L"omega", L"\u03C9"},
                    // Greek uppercase
                    {L"Gamma", L"\u0393"}, {L"Delta", L"\u0394"}, {L"Theta", L"\u0398"}, {L"Lambda", L"\u039B"},
                    {L"Xi", L"\u039E"}, {L"Pi", L"\u03A0"}, {L"Sigma", L"\u03A3"}, {L"Upsilon", L"\u03A5"},
                    {L"Phi", L"\u03A6"}, {L"Psi", L"\u03A8"}, {L"Omega", L"\u03A9"},
                    // Operators & symbols
                    {L"times", L"\u00D7"}, {L"cdot", L"\u00B7"}, {L"cdotp", L"\u00B7"}, {L"bullet", L"\u2022"},
                    {L"div", L"\u00F7"}, {L"pm", L"\u00B1"}, {L"mp", L"\u2213"}, {L"ast", L"*"}, {L"star", L"\u2605"},
                    {L"oplus", L"\u2295"}, {L"otimes", L"\u2297"}, {L"odot", L"\u2299"}, {L"dagger", L"\u2020"},
                    {L"le", L"\u2264"}, {L"leq", L"\u2264"}, {L"leqslant", L"\u2264"},
                    {L"ge", L"\u2265"}, {L"geq", L"\u2265"}, {L"geqslant", L"\u2265"},
                    {L"ne", L"\u2260"}, {L"neq", L"\u2260"}, {L"ll", L"\u226A"}, {L"gg", L"\u226B"},
                    {L"approx", L"\u2248"}, {L"equiv", L"\u2261"}, {L"propto", L"\u221D"},
                    {L"sim", L"~"}, {L"simeq", L"\u2248"}, {L"cong", L"\u2245"}, {L"infty", L"\u221E"},
                    {L"partial", L"\u2202"}, {L"nabla", L"\u2207"}, {L"hbar", L"\u210F"}, {L"ell", L"\u2113"},
                    {L"Re", L"\u211C"}, {L"Im", L"\u2111"}, {L"aleph", L"\u2135"}, {L"wp", L"\u2118"},
                    {L"in", L"\u2208"}, {L"notin", L"\u2209"}, {L"ni", L"\u220B"},
                    {L"subset", L"\u2282"}, {L"supset", L"\u2283"}, {L"subseteq", L"\u2286"}, {L"supseteq", L"\u2287"},
                    {L"cup", L"\u222A"}, {L"cap", L"\u2229"}, {L"setminus", L"\\"},
                    {L"forall", L"\u2200"}, {L"exists", L"\u2203"}, {L"nexists", L"\u2204"},
                    {L"neg", L"\u00AC"}, {L"lnot", L"\u00AC"}, {L"land", L"\u2227"}, {L"lor", L"\u2228"},
                    {L"emptyset", L"\u2205"}, {L"varnothing", L"\u2205"},
                    {L"degree", L"\u00B0"}, {L"circ", L"\u00B0"}, {L"prime", L"'"}, {L"angstrom", L"\u00C5"},
                    {L"AA", L"\u00C5"}, {L"ohm", L"\u03A9"},
                    // Arrows & chemistry arrows
                    {L"to", L"\u2192"}, {L"gets", L"\u2190"}, {L"mapsto", L"\u21A6"},
                    {L"rightarrow", L"\u2192"}, {L"longrightarrow", L"\u2192"},
                    {L"leftarrow", L"\u2190"}, {L"longleftarrow", L"\u2190"},
                    {L"leftrightarrow", L"\u2194"}, {L"longleftrightarrow", L"\u2194"},
                    {L"uparrow", L"\u2191"}, {L"downarrow", L"\u2193"}, {L"updownarrow", L"\u2195"},
                    {L"rightleftharpoons", L"\u21CC"}, {L"leftrightharpoons", L"\u21CB"},
                    {L"Rightarrow", L"\u21D2"}, {L"Longrightarrow", L"\u21D2"}, {L"implies", L"\u21D2"},
                    {L"Leftarrow", L"\u21D0"}, {L"Longleftarrow", L"\u21D0"}, {L"impliedby", L"\u21D0"},
                    {L"Leftrightarrow", L"\u21D4"}, {L"Longleftrightarrow", L"\u21D4"}, {L"iff", L"\u21D4"},
                    // Geometry & dots
                    {L"therefore", L"\u2234"}, {L"because", L"\u2235"}, {L"angle", L"\u2220"},
                    {L"perp", L"\u22A5"}, {L"parallel", L"\u2225"}, {L"triangle", L"\u25B3"},
                    {L"langle", L"\u27E8"}, {L"rangle", L"\u27E9"},
                    {L"lfloor", L"\u230A"}, {L"rfloor", L"\u230B"},
                    {L"lceil", L"\u2308"}, {L"rceil", L"\u2309"},
                    {L"vert", L"|"}, {L"lvert", L"|"}, {L"rvert", L"|"},
                    {L"Vert", L"\u2016"}, {L"lVert", L"\u2016"}, {L"rVert", L"\u2016"},
                    {L"dots", L"\u2026"}, {L"ldots", L"\u2026"}, {L"cdots", L"\u22EF"},
                    {L"vdots", L"\u22EE"}, {L"ddots", L"\u22F1"}
                };
                return kMap;
            }

            static bool isFunctionName(const std::wstring& cmd) {
                static const wchar_t* kFns[] = {
                    L"sin", L"cos", L"tan", L"cot", L"sec", L"csc",
                    L"arcsin", L"arccos", L"arctan", L"sinh", L"cosh", L"tanh", L"coth",
                    L"log", L"ln", L"lg", L"exp", L"max", L"min", L"arg", L"det",
                    L"dim", L"ker", L"deg", L"gcd", L"sup", L"inf", L"Pr", L"mod"
                };
                for (const wchar_t* f : kFns) if (cmd == f) return true;
                return false;
            }

            static bool isRelCmd(const std::wstring& cmd) {
                static const wchar_t* kRels[] = {
                    L"le", L"leq", L"leqslant", L"ge", L"geq", L"geqslant",
                    L"ne", L"neq", L"approx", L"equiv", L"propto", L"sim", L"simeq", L"cong",
                    L"ll", L"gg", L"in", L"notin", L"subset", L"supset", L"subseteq", L"supseteq",
                    L"to", L"gets", L"mapsto", L"rightarrow", L"longrightarrow", L"leftarrow",
                    L"longleftarrow", L"leftrightarrow", L"longleftrightarrow", L"rightleftharpoons",
                    L"Rightarrow", L"Longrightarrow", L"implies", L"Leftarrow", L"Longleftarrow",
                    L"Leftrightarrow", L"Longleftrightarrow", L"iff", L"perp", L"parallel"
                };
                for (const wchar_t* r : kRels) if (cmd == r) return true;
                return false;
            }

            static bool isBinCmd(const std::wstring& cmd) {
                static const wchar_t* kBins[] = {
                    L"times", L"cdot", L"div", L"pm", L"mp", L"ast", L"oplus", L"otimes", L"cup", L"cap", L"land", L"lor"
                };
                for (const wchar_t* b : kBins) if (cmd == b) return true;
                return false;
            }

            void skipSpaces() {
                while (pos_ < s_.size() && (s_[pos_] == L' ' || s_[pos_] == L'\t' || s_[pos_] == L'\r' || s_[pos_] == L'\n'))
                    pos_++;
            }

            std::wstring readRawBraced() {
                skipSpaces();
                if (pos_ >= s_.size()) return L"";
                if (s_[pos_] != L'{') {
                    if (s_[pos_] == L'\\' && pos_ + 1 < s_.size() && iswalpha(s_[pos_ + 1])) {
                        size_t st = pos_++;
                        while (pos_ < s_.size() && iswalpha(s_[pos_])) pos_++;
                        return s_.substr(st, pos_ - st);
                    }
                    return std::wstring(1, s_[pos_++]);
                }
                pos_++;
                int depth = 1;
                size_t st = pos_;
                while (pos_ < s_.size() && depth > 0) {
                    if (s_[pos_] == L'\\' && pos_ + 1 < s_.size()) { pos_ += 2; continue; }
                    if (s_[pos_] == L'{') depth++;
                    else if (s_[pos_] == L'}') depth--;
                    if (depth > 0) pos_++;
                }
                std::wstring out = s_.substr(st, pos_ - st);
                if (pos_ < s_.size() && s_[pos_] == L'}') pos_++;
                return out;
            }

            std::wstring readRawOptionalBracket() {
                skipSpaces();
                if (pos_ >= s_.size() || s_[pos_] != L'[') return L"";
                pos_++;
                int depth = 1;
                size_t st = pos_;
                while (pos_ < s_.size() && depth > 0) {
                    if (s_[pos_] == L'[') depth++;
                    else if (s_[pos_] == L']') depth--;
                    if (depth > 0) pos_++;
                }
                std::wstring out = s_.substr(st, pos_ - st);
                if (pos_ < s_.size() && s_[pos_] == L']') pos_++;
                return out;
            }

            std::wstring readDelimToken() {
                skipSpaces();
                if (pos_ >= s_.size()) return L".";
                wchar_t c = s_[pos_];
                if (c == L'\\') {
                    pos_++;
                    if (pos_ >= s_.size()) return L".";
                    if (!iswalpha(s_[pos_])) {
                        wchar_t e = s_[pos_++];
                        if (e == L'|') return L"||";
                        return std::wstring(1, e);
                    }
                    size_t st = pos_;
                    while (pos_ < s_.size() && iswalpha(s_[pos_])) pos_++;
                    std::wstring cmd = s_.substr(st, pos_ - st);
                    if (cmd == L"langle") return L"<";
                    if (cmd == L"rangle") return L">";
                    if (cmd == L"vert" || cmd == L"lvert" || cmd == L"rvert") return L"|";
                    if (cmd == L"Vert" || cmd == L"lVert" || cmd == L"rVert") return L"||";
                    if (cmd == L"lbrace") return L"{";
                    if (cmd == L"rbrace") return L"}";
                    if (cmd == L"lfloor") return L"\u230A";
                    if (cmd == L"rfloor") return L"\u230B";
                    if (cmd == L"lceil")  return L"\u2308";
                    if (cmd == L"rceil")  return L"\u2309";
                    return L".";
                }
                pos_++;
                return std::wstring(1, c);
            }

            std::unique_ptr<Node> parseSubExpr(const std::wstring& sub, bool textMode, bool boldMode) {
                LatexParser subP(sub);
                return subP.parseSequence(false, false, false, textMode, boldMode);
            }

            size_t findMatchingCloseDelim(size_t openPos, wchar_t closeC) const {
                int parenD = 0, brackD = 0, braceD = 0, leftD = 0, envD = 0;
                const size_t n = s_.size();
                for (size_t i = openPos + 1; i < n; ++i) {
                    wchar_t ch = s_[i];
                    if (ch == L'\\') {
                        if (i + 1 >= n) break;
                        wchar_t nx = s_[i + 1];
                        if (!iswalpha(nx)) {
                            if (nx == L'\\' && parenD == 0 && brackD == 0 && braceD == 0 && leftD == 0 && envD == 0) {
                                return std::wstring::npos;
                            }
                            i++;
                            continue;
                        }
                        size_t st = i + 1;
                        size_t en = st;
                        while (en < n && iswalpha(s_[en])) en++;
                        std::wstring cmd = s_.substr(st, en - st);
                        i = en - 1;
                        if (braceD == 0) {
                            if (cmd == L"left") leftD++;
                            else if (cmd == L"right") {
                                if (leftD == 0) return std::wstring::npos;
                                leftD--;
                            } else if (cmd == L"begin") envD++;
                            else if (cmd == L"end") {
                                if (envD == 0) return std::wstring::npos;
                                envD--;
                            }
                        }
                        continue;
                    }
                    if (ch == L'{') { braceD++; continue; }
                    if (ch == L'}') {
                        if (braceD == 0) return std::wstring::npos;
                        braceD--;
                        continue;
                    }
                    if (braceD > 0 || leftD > 0 || envD > 0) continue;
                    if (ch == L'&') return std::wstring::npos;

                    if (ch == closeC && parenD == 0 && brackD == 0) {
                        return i;
                    }
                    if (ch == L'(') parenD++;
                    else if (ch == L')') {
                        if (parenD == 0) return std::wstring::npos;
                        parenD--;
                    } else if (ch == L'[') brackD++;
                    else if (ch == L']') {
                        if (brackD == 0) return std::wstring::npos;
                        brackD--;
                    }
                }
                return std::wstring::npos;
            }

            std::unique_ptr<Node> parseAtom(bool textMode, bool boldMode, bool singleTokenArg = false) {
                skipSpaces();
                if (pos_ >= s_.size()) return nullptr;
                wchar_t c = s_[pos_];

                // Group { ... }
                if (c == L'{') {
                    pos_++;
                    auto grp = parseSequence(true, false, false, textMode, boldMode);
                    if (pos_ < s_.size() && s_[pos_] == L'}') pos_++;
                    return grp;
                }

                // LaTeX command
                if (c == L'\\') {
                    pos_++;
                    if (pos_ >= s_.size()) return nullptr;
                    if (!iswalpha(s_[pos_])) {
                        wchar_t esc = s_[pos_++];
                        if (esc == L',') return makeSpace(0.18f);
                        if (esc == L':' || esc == L'>') return makeSpace(0.24f);
                        if (esc == L';') return makeSpace(0.32f);
                        if (esc == L' ') return makeSpace(0.30f);
                        if (esc == L'!') return makeSpace(-0.10f);
                        if (esc == L'|') return makeAtom(L"\u2016", FontRole::Symbol);
                        if (esc == L'{' || esc == L'}' || esc == L'%' || esc == L'&' || esc == L'#' || esc == L'$' || esc == L'_') {
                            return makeAtom(std::wstring(1, esc), boldMode ? FontRole::Bold : FontRole::Upright);
                        }
                        return nullptr;
                    }
                    size_t st = pos_;
                    while (pos_ < s_.size() && iswalpha(s_[pos_])) pos_++;
                    std::wstring cmd = s_.substr(st, pos_ - st);

                    // 1. Fractions & Binomials
                    if (cmd == L"frac" || cmd == L"dfrac" || cmd == L"tfrac" || cmd == L"cfrac" ||
                        cmd == L"binom" || cmd == L"dbinom" || cmd == L"tbinom") {
                        auto num = parseArg(false, boldMode);
                        auto den = parseArg(false, boldMode);
                        auto f = makeNode(Node::Kind::Frac);
                        f->flag_bool = (cmd.find(L"frac") != std::wstring::npos);
                        f->children.push_back(num ? std::move(num) : makeNode(Node::Kind::Row));
                        f->children.push_back(den ? std::move(den) : makeNode(Node::Kind::Row));
                        if (!f->flag_bool) {
                            auto d = makeNode(Node::Kind::Delim);
                            d->text = L"("; d->text2 = L")";
                            d->children.push_back(std::move(f));
                            return d;
                        }
                        return f;
                    }

                    // 2. Square / nth Root
                    if (cmd == L"sqrt") {
                        std::wstring opt = readRawOptionalBracket();
                        auto rad = parseArg(false, boldMode);
                        auto sq = makeNode(Node::Kind::Sqrt);
                        sq->children.push_back(rad ? std::move(rad) : makeNode(Node::Kind::Row));
                        if (!opt.empty()) sq->children.push_back(parseSubExpr(opt, false, boldMode));
                        return sq;
                    }

                    // 3. Chemistry \ce{...} & Physical units \pu{...} / \si{...} / \SI{val}{unit}
                    if (cmd == L"ce") {
                        std::wstring expanded = expandChemExpr(readRawBraced());
                        return parseSubExpr(expanded, false, boldMode);
                    }
                    if (cmd == L"pu" || cmd == L"si") {
                        std::wstring expanded = expandPhysicalUnits(readRawBraced());
                        return parseSubExpr(expanded, false, boldMode);
                    }
                    if (cmd == L"SI") {
                        std::wstring val = readRawBraced();
                        std::wstring unit = expandPhysicalUnits(readRawBraced());
                        return parseSubExpr(val + L"\\," + unit, false, boldMode);
                    }

                    // 4. Stretchable \left ... \right delimiters
                    if (cmd == L"left") {
                        std::wstring ld = readDelimToken();
                        auto inner = parseSequence(false, true, false, false, boldMode);
                        std::wstring rd = L".";
                        if (pos_ + 6 <= s_.size() && s_.compare(pos_, 6, L"\\right") == 0) {
                            pos_ += 6;
                            rd = readDelimToken();
                        }
                        auto d = makeNode(Node::Kind::Delim);
                        d->text = ld;
                        d->text2 = rd;
                        d->children.push_back(std::move(inner));
                        return d;
                    }

                    // 5. Extensible labeled arrows (Chemistry & Physics): \xrightarrow[below]{above}
                    if (cmd == L"xrightarrow" || cmd == L"xleftarrow" || cmd == L"xrightleftharpoons" || cmd == L"xleftrightarrow") {
                        std::wstring below = readRawOptionalBracket();
                        std::wstring above = readRawBraced();
                        auto ea = makeNode(Node::Kind::ExtArrow);
                        if (cmd == L"xleftarrow") ea->text = L"<-";
                        else if (cmd == L"xrightleftharpoons") ea->text = L"<=>";
                        else if (cmd == L"xleftrightarrow") ea->text = L"<->";
                        else ea->text = L"->";
                        ea->children.push_back(above.empty() ? nullptr : parseSubExpr(above, false, boldMode));
                        ea->children.push_back(below.empty() ? nullptr : parseSubExpr(below, false, boldMode));
                        return ea;
                    }

                    // 6. \overset / \stackrel / \underset
                    if (cmd == L"overset" || cmd == L"stackrel" || cmd == L"underset") {
                        auto script = parseArg(false, boldMode);
                        auto base = parseArg(false, boldMode);
                        auto ou = makeNode(Node::Kind::OverUnder);
                        ou->children.push_back(base ? std::move(base) : makeNode(Node::Kind::Row));
                        if (cmd == L"underset") {
                            ou->children.push_back(nullptr);
                            ou->children.push_back(std::move(script));
                        } else {
                            ou->children.push_back(std::move(script));
                            ou->children.push_back(nullptr);
                        }
                        return ou;
                    }

                    // 7. Accents, vectors, overbars, cancel, boxed
                    if (cmd == L"vec" || cmd == L"overrightarrow" || cmd == L"overleftarrow" ||
                        cmd == L"hat" || cmd == L"widehat" || cmd == L"bar" || cmd == L"overline" ||
                        cmd == L"underline" || cmd == L"tilde" || cmd == L"widetilde" ||
                        cmd == L"dot" || cmd == L"ddot" || cmd == L"cancel" || cmd == L"bcancel" ||
                        cmd == L"xcancel" || cmd == L"boxed") {
                        auto inner = parseArg(false, boldMode);
                        auto ac = makeNode(Node::Kind::Accent);
                        ac->text = cmd;
                        ac->children.push_back(inner ? std::move(inner) : makeNode(Node::Kind::Row));
                        return ac;
                    }

                    // 8. Upright text / units / roman / bold / blackboard bold
                    if (cmd == L"text" || cmd == L"textrm" || cmd == L"textsf" || cmd == L"texttt" ||
                        cmd == L"mathrm" || cmd == L"mathsf" || cmd == L"mathtt" || cmd == L"mbox" ||
                        cmd == L"hbox" || cmd == L"operatorname" || cmd == L"rm") {
                        if (cmd == L"operatorname" && pos_ < s_.size() && s_[pos_] == L'*') pos_++;
                        std::wstring raw = readRawBraced();
                        if (cmd == L"text" || cmd == L"textrm" || cmd == L"mbox" || cmd == L"hbox") {
                            return makeAtom(raw, boldMode ? FontRole::Bold : FontRole::Upright);
                        }
                        return parseSubExpr(raw, true, boldMode);
                    }
                    if (cmd == L"textbf" || cmd == L"mathbf" || cmd == L"bf") {
                        return parseSubExpr(readRawBraced(), true, true);
                    }
                    if (cmd == L"boldsymbol" || cmd == L"bm" || cmd == L"pmb") {
                        return parseSubExpr(readRawBraced(), false, true);
                    }
                    if (cmd == L"mathit" || cmd == L"textit" || cmd == L"mathcal" || cmd == L"mathscr" || cmd == L"mathfrak") {
                        return parseSubExpr(readRawBraced(), false, boldMode);
                    }
                    if (cmd == L"mathbb") {
                        std::wstring g = readRawBraced();
                        if (g == L"R") return makeAtom(L"\u211D", FontRole::Symbol);
                        if (g == L"N") return makeAtom(L"\u2115", FontRole::Symbol);
                        if (g == L"Z") return makeAtom(L"\u2124", FontRole::Symbol);
                        if (g == L"Q") return makeAtom(L"\u211A", FontRole::Symbol);
                        if (g == L"C") return makeAtom(L"\u2102", FontRole::Symbol);
                        return makeAtom(g, FontRole::Bold);
                    }
                    if (cmd == L"textcolor" || cmd == L"colorbox") {
                        readRawBraced(); // color
                        return parseArg(textMode, boldMode);
                    }
                    if (cmd == L"color" || cmd == L"tag" || cmd == L"label" || cmd == L"ref" || cmd == L"eqref" ||
                        cmd == L"hspace" || cmd == L"vspace" || cmd == L"phantom" || cmd == L"hphantom" || cmd == L"vphantom") {
                        if ((cmd == L"hspace" || cmd == L"vspace") && pos_ < s_.size() && s_[pos_] == L'*') pos_++;
                        readRawBraced();
                        return nullptr;
                    }

                    // 9. Environments: aligned, align, align*, gathered, cases, pmatrix, bmatrix, vmatrix, Bmatrix, Vmatrix, matrix, array
                    if (cmd == L"begin") {
                        std::wstring env = readRawBraced();
                        skipSpaces();
                        if (pos_ < s_.size() && s_[pos_] == L'[') readRawOptionalBracket();
                        if (env == L"array" && pos_ < s_.size() && s_[pos_] == L'{') readRawBraced();

                        auto grid = makeNode(Node::Kind::Grid);
                        grid->text = env;
                        std::wstring endTok = L"\\end{" + env + L"}";

                        while (pos_ < s_.size()) {
                            skipSpaces();
                            if (s_.compare(pos_, endTok.size(), endTok) == 0) {
                                pos_ += endTok.size();
                                break;
                            }
                            std::vector<std::unique_ptr<Node>> rowCells;
                            while (pos_ < s_.size()) {
                                auto cell = parseSequence(false, false, true, false, boldMode);
                                rowCells.push_back(std::move(cell));
                                if (pos_ < s_.size() && s_[pos_] == L'&') {
                                    pos_++;
                                    continue;
                                }
                                if (pos_ + 1 < s_.size() && s_[pos_] == L'\\' && s_[pos_ + 1] == L'\\') {
                                    pos_ += 2;
                                    if (pos_ < s_.size() && s_[pos_] == L'*') pos_++;
                                    if (pos_ < s_.size() && s_[pos_] == L'[') readRawOptionalBracket();
                                    break;
                                }
                                break;
                            }
                            grid->grid_rows.push_back(std::move(rowCells));
                            skipSpaces();
                            if (s_.compare(pos_, endTok.size(), endTok) == 0) {
                                pos_ += endTok.size();
                                break;
                            }
                        }

                        // Wrap bracketed matrix / cases environments in stretching Delim automatically!
                        std::wstring ld, rd;
                        if (env == L"pmatrix") { ld = L"("; rd = L")"; }
                        else if (env == L"bmatrix") { ld = L"["; rd = L"]"; }
                        else if (env == L"Bmatrix") { ld = L"{"; rd = L"}"; }
                        else if (env == L"vmatrix") { ld = L"|"; rd = L"|"; }
                        else if (env == L"Vmatrix") { ld = L"||"; rd = L"||"; }
                        else if (env == L"cases" || env == L"dcases") { ld = L"{"; rd = L"."; }
                        if (!ld.empty()) {
                            auto d = makeNode(Node::Kind::Delim);
                            d->text = ld; d->text2 = rd;
                            d->children.push_back(std::move(grid));
                            return d;
                        }
                        return grid;
                    }

                    // 10. Big Operators (int, sum, prod, lim, etc.)
                    if (cmd == L"int")   return makeAtom(L"\u222B", FontRole::Symbol, false, false, true);
                    if (cmd == L"iint")  return makeAtom(L"\u222C", FontRole::Symbol, false, false, true);
                    if (cmd == L"iiint") return makeAtom(L"\u222D", FontRole::Symbol, false, false, true);
                    if (cmd == L"oint")  return makeAtom(L"\u222E", FontRole::Symbol, false, false, true);
                    if (cmd == L"sum")   return makeAtom(L"\u2211", FontRole::Symbol, false, false, true);
                    if (cmd == L"prod")  return makeAtom(L"\u220F", FontRole::Symbol, false, false, true);
                    if (cmd == L"bigcup") return makeAtom(L"\u22C3", FontRole::Symbol, false, false, true);
                    if (cmd == L"bigcap") return makeAtom(L"\u22C2", FontRole::Symbol, false, false, true);
                    if (cmd == L"lim")    return makeAtom(L"lim", FontRole::Upright, false, false, true);
                    if (cmd == L"limsup") return makeAtom(L"lim sup", FontRole::Upright, false, false, true);
                    if (cmd == L"liminf") return makeAtom(L"lim inf", FontRole::Upright, false, false, true);

                    // 11. Spaces & sizing/formatting no-ops
                    if (cmd == L"quad") return makeSpace(0.85f);
                    if (cmd == L"qquad") return makeSpace(1.50f);
                    if (cmd == L"enspace" || cmd == L"medspace") return makeSpace(0.32f);
                    if (cmd == L"thinspace") return makeSpace(0.18f);
                    if (cmd == L"thickspace") return makeSpace(0.38f);
                    if (cmd == L"big" || cmd == L"Big" || cmd == L"bigg" || cmd == L"Bigg" ||
                        cmd == L"bigl" || cmd == L"bigr" || cmd == L"bigm" ||
                        cmd == L"Bigl" || cmd == L"Bigr" || cmd == L"Bigm" ||
                        cmd == L"biggl" || cmd == L"biggr" || cmd == L"biggm" ||
                        cmd == L"Biggl" || cmd == L"Biggr" || cmd == L"Biggm" ||
                        cmd == L"middle" || cmd == L"displaystyle" || cmd == L"textstyle" ||
                        cmd == L"scriptstyle" || cmd == L"scriptscriptstyle" ||
                        cmd == L"limits" || cmd == L"nolimits" || cmd == L"nonumber" ||
                        cmd == L"notag" || cmd == L"strut" || cmd == L"allowbreak") {
                        return nullptr;
                    }

                    // 12. Named math functions (sin, cos, ln, log...)
                    if (isFunctionName(cmd)) {
                        return makeAtom(cmd, boldMode ? FontRole::Bold : FontRole::Upright);
                    }

                    // 13. Symbol table lookup
                    const auto& syms = symbolTable();
                    auto it = syms.find(cmd);
                    if (it != syms.end()) {
                        return makeAtom(it->second, FontRole::Symbol, isBinCmd(cmd), isRelCmd(cmd), false);
                    }

                    return makeAtom(cmd, boldMode ? FontRole::Bold : FontRole::Upright);
                }

                // Number token (0-9 and decimal points; strict single digit for unbraced TeX args like \frac12)
                if (iswdigit(c)) {
                    if (singleTokenArg) {
                        pos_++;
                        return makeAtom(std::wstring(1, c), boldMode ? FontRole::Bold : FontRole::Upright);
                    }
                    size_t st = pos_;
                    while (pos_ < s_.size() && (iswdigit(s_[pos_]) || (s_[pos_] == L'.' && pos_ + 1 < s_.size() && iswdigit(s_[pos_ + 1])))) {
                        pos_++;
                    }
                    return makeAtom(s_.substr(st, pos_ - st), boldMode ? FontRole::Bold : FontRole::Upright);
                }

                // Word/variable token (strict single char for unbraced TeX args like \frac ab)
                if (iswalpha(c)) {
                    if (singleTokenArg) {
                        pos_++;
                        FontRole r = textMode
                            ? (boldMode ? FontRole::Bold : FontRole::Upright)
                            : (boldMode ? FontRole::BoldItalic : FontRole::Italic);
                        return makeAtom(std::wstring(1, c), r);
                    }
                    if (textMode) {
                        size_t st = pos_;
                        while (pos_ < s_.size() && (iswalpha(s_[pos_]) || s_[pos_] == L' ')) pos_++;
                        return makeAtom(s_.substr(st, pos_ - st), boldMode ? FontRole::Bold : FontRole::Upright);
                    }
                    // Single letter = math italic variable (V, T, P, x, n, R)
                    pos_++;
                    return makeAtom(std::wstring(1, c), boldMode ? FontRole::BoldItalic : FontRole::Italic);
                }

                // Auto-size balanced plain (...) and [...] around tall fractions/radicals/matrices
                if (!textMode && !singleTokenArg && (c == L'(' || c == L'[')) {
                    wchar_t closeC = (c == L'(') ? L')' : L']';
                    size_t closeIdx = findMatchingCloseDelim(pos_, closeC);
                    if (closeIdx != std::wstring::npos) {
                        std::wstring innerStr = s_.substr(pos_ + 1, closeIdx - pos_ - 1);
                        pos_ = closeIdx + 1;
                        auto d = makeNode(Node::Kind::Delim);
                        d->text  = std::wstring(1, c);
                        d->text2 = std::wstring(1, closeC);
                        d->children.push_back(parseSubExpr(innerStr, false, boldMode));
                        return d;
                    }
                }

                // ASCII operators & punctuation
                pos_++;
                if (c == L'-') return makeAtom(L"\u2212", FontRole::Symbol, true, false, false);
                if (c == L'+') return makeAtom(L"+", FontRole::Upright, true, false, false);
                if (c == L'=') return makeAtom(L"=", FontRole::Upright, false, true, false);
                if (c == L'<' || c == L'>') return makeAtom(std::wstring(1, c), FontRole::Upright, false, true, false);
                return makeAtom(std::wstring(1, c), boldMode ? FontRole::Bold : FontRole::Upright);
            }

            std::unique_ptr<Node> parseArg(bool textMode, bool boldMode) {
                while (pos_ < s_.size()) {
                    skipSpaces();
                    if (pos_ >= s_.size()) break;
                    if (s_[pos_] == L'{') {
                        pos_++;
                        auto r = parseSequence(true, false, false, textMode, boldMode);
                        if (pos_ < s_.size() && s_[pos_] == L'}') pos_++;
                        return r;
                    }
                    size_t prevPos = pos_;
                    auto atom = parseAtom(textMode, boldMode, true);
                    if (atom) return atom;
                    if (pos_ == prevPos) break;
                }
                return makeNode(Node::Kind::Row);
            }

            std::unique_ptr<Node> parseSequence(bool stopAtRBrace, bool stopAtRight, bool stopAtGridSep,
                                                bool textMode, bool boldMode) {
                auto row = makeNode(Node::Kind::Row);
                while (pos_ < s_.size()) {
                    if (textMode) {
                        if (stopAtRBrace && s_[pos_] == L'}') break;
                        if (s_[pos_] == L' ') {
                            while (pos_ < s_.size() && s_[pos_] == L' ') pos_++;
                            if (pos_ < s_.size() && (!stopAtRBrace || s_[pos_] != L'}')) {
                                row->children.push_back(makeSpace(0.28f));
                            }
                            continue;
                        }
                    } else {
                        skipSpaces();
                    }
                    if (pos_ >= s_.size()) break;
                    if (stopAtRBrace && s_[pos_] == L'}') break;
                    if (stopAtRight && pos_ + 6 <= s_.size() && s_.compare(pos_, 6, L"\\right") == 0 &&
                        (pos_ + 6 == s_.size() || !iswalpha(s_[pos_ + 6]))) break;
                    if (stopAtGridSep) {
                        if (s_[pos_] == L'&') break;
                        if (pos_ + 1 < s_.size() && s_[pos_] == L'\\' && s_[pos_ + 1] == L'\\') break;
                        if (pos_ + 4 <= s_.size() && s_.compare(pos_, 4, L"\\end") == 0 &&
                            (pos_ + 4 == s_.size() || !iswalpha(s_[pos_ + 4]))) break;
                    }

                    // Handle standalone ^ or _ (e.g. pre-scripts ^{235}_{92}U or attaching to previous atom)
                    if (s_[pos_] == L'^' || s_[pos_] == L'_') {
                        std::unique_ptr<Node> base;
                        if (!row->children.empty() && row->children.back()->kind != Node::Kind::Space) {
                            base = std::move(row->children.back());
                            row->children.pop_back();
                        } else {
                            base = makeAtom(L"", FontRole::Upright);
                        }
                        auto sc = attachScripts(std::move(base), textMode, boldMode);
                        row->children.push_back(std::move(sc));
                        continue;
                    }

                    // Handle prime apostrophes (f', y'') as superscript primes
                    if (!textMode && s_[pos_] == L'\'') {
                        std::wstring primes;
                        while (pos_ < s_.size() && s_[pos_] == L'\'') { primes.push_back(L'\u2032'); pos_++; }
                        if (!row->children.empty()) {
                            auto base = std::move(row->children.back());
                            row->children.pop_back();
                            auto sc = makeNode(Node::Kind::Scripts);
                            sc->flag_bool = false;
                            sc->children.push_back(std::move(base));
                            sc->children.push_back(nullptr);
                            sc->children.push_back(makeAtom(primes, FontRole::Symbol));
                            row->children.push_back(std::move(sc));
                        } else {
                            row->children.push_back(makeAtom(primes, FontRole::Symbol));
                        }
                        continue;
                    }

                    // Handle stray \\ outside environments as line break separator (ignored inside single line parse)
                    if (pos_ + 1 < s_.size() && s_[pos_] == L'\\' && s_[pos_ + 1] == L'\\') {
                        pos_ += 2;
                        if (pos_ < s_.size() && s_[pos_] == L'[') readRawOptionalBracket();
                        continue;
                    }

                    auto atom = parseAtom(textMode, boldMode);
                    if (!atom) continue;

                    // Attach any immediately following _ and/or ^ scripts directly onto this atom!
                    skipSpaces();
                    if (pos_ < s_.size() && (s_[pos_] == L'_' || s_[pos_] == L'^')) {
                        atom = attachScripts(std::move(atom), textMode, boldMode);
                    }
                    row->children.push_back(std::move(atom));
                }
                return row;
            }

            std::unique_ptr<Node> attachScripts(std::unique_ptr<Node> base, bool textMode, bool boldMode) {
                std::unique_ptr<Node> sub, sup;
                while (pos_ < s_.size()) {
                    skipSpaces();
                    if (pos_ < s_.size() && s_[pos_] == L'_' && !sub) {
                        pos_++;
                        sub = parseArg(textMode, boldMode);
                    } else if (pos_ < s_.size() && s_[pos_] == L'^' && !sup) {
                        pos_++;
                        sup = parseArg(textMode, boldMode);
                    } else {
                        break;
                    }
                }
                auto sc = makeNode(Node::Kind::Scripts);
                // Stack limits above/below for \sum, \prod, \lim, \bigcup, \bigcap (keep integrals side-scripted!)
                bool stackLimits = (base && base->kind == Node::Kind::Atom && base->is_big_op &&
                    base->text != L"\u222B" && base->text != L"\u222C" && base->text != L"\u222D" && base->text != L"\u222E");
                sc->flag_bool = stackLimits;
                sc->children.push_back(std::move(base));
                sc->children.push_back(std::move(sub));
                sc->children.push_back(std::move(sup));
                return sc;
            }

        public:
            explicit LatexParser(const std::wstring& s) : s_(s) {}

            std::unique_ptr<Node> parseRoot(bool boldMode = false) {
                return parseSequence(false, false, false, false, boldMode);
            }
        };

        // ==================== 2D BOX TYPESETTER ====================
        class Typesetter {
            HDC hdc_;
            MathFontPool& fonts_;

            float mathAxis(float px) {
                return px * 0.28f;
            }

            static bool hasVisualDescender(const std::wstring& s) {
                for (wchar_t c : s) {
                    if (c == L'g' || c == L'j' || c == L'p' || c == L'q' || c == L'y' ||
                        c == L',' || c == L';' || c == L'(' || c == L')' || c == L'[' || c == L']' ||
                        c == L'{' || c == L'}' || c == L'|' ||
                        c == 0x03B2 || c == 0x03B3 || c == 0x03B6 || c == 0x03B7 || c == 0x03BC ||
                        c == 0x03BE || c == 0x03C1 || c == 0x03C6 || c == 0x03C7 || c == 0x03C8) {
                        return true;
                    }
                }
                return false;
            }

            MathBox layoutAtom(const Node& n, float px, bool displayStyle) {
                MathBox box;
                const bool isIntegral = (n.text == L"\u222B" || n.text == L"\u222C" || n.text == L"\u222D" || n.text == L"\u222E");
                float usePx = (n.is_big_op && displayStyle)
                    ? (isIntegral ? px * 1.48f : (n.text.size() == 1 ? px * 1.35f : px))
                    : ((n.is_big_op && n.text.size() == 1) ? px * 1.15f : px);

                if (n.text.empty()) {
                    box.ascent = px * 0.72f;
                    box.descent = px * 0.20f;
                    return box;
                }

                TEXTMETRICW tm = fonts_.getMetrics(hdc_, usePx, n.role);
                float w = fonts_.measureW(hdc_, usePx, n.role, n.text);
                // Subtle italic overhang correction for Cambria italic variables
                float overhang = (n.role == FontRole::Italic || n.role == FontRole::BoldItalic) ? (usePx * 0.07f) : 0.0f;

                // IMPORTANT: Cambria Math's OS/2 tmAscent/tmDescent covers 3-story display operators (~3.5x em)!
                // Always clamp visual ascent/descent to true tight typographic bounds so boxes & fractions never bloat.
                float asc = 0.0f;
                float desc = 0.0f;
                if (n.is_big_op && n.text.size() == 1) {
                    asc  = isIntegral ? (usePx * 0.78f) : (usePx * 0.76f);
                    desc = isIntegral ? (usePx * 0.30f) : (usePx * 0.24f);
                } else {
                    float rawAsc  = (tm.tmAscent  > 0) ? static_cast<float>(tm.tmAscent)  : (usePx * 0.76f);
                    float rawDesc = (tm.tmDescent > 0) ? static_cast<float>(tm.tmDescent) : (usePx * 0.20f);
                    asc  = std::clamp(rawAsc,  usePx * 0.66f, usePx * 0.80f);
                    desc = std::clamp(rawDesc, usePx * 0.14f, usePx * 0.22f);
                    if (!hasVisualDescender(n.text)) {
                        desc = (std::min)(desc, usePx * 0.13f);
                    }
                }

                // Gently center tall single-glyph big operators (\int, \sum, \prod) on the math axis
                float baselineShift = 0.0f;
                if (n.is_big_op && n.text.size() == 1 && usePx > px * 1.05f) {
                    float curCenter = (asc - desc) * 0.5f;
                    float targetCenter = mathAxis(px);
                    baselineShift = std::clamp(curCenter - targetCenter, -px * 0.22f, px * 0.22f);
                }

                box.width = w + overhang;
                box.ascent = (std::max)(px * 0.60f, asc - baselineShift);
                box.descent = (std::max)(px * 0.12f, desc + baselineShift);
                box.texts.push_back({ 0.0f, box.ascent + baselineShift, w, usePx, n.role, n.text });
                return box;
            }

            MathBox layoutNode(const Node& n, float px, bool displayStyle, int depth) {
                switch (n.kind) {
                case Node::Kind::Space: {
                    MathBox b;
                    b.width = (std::max)(0.0f, n.space_em * px);
                    b.ascent = px * 0.70f;
                    b.descent = px * 0.20f;
                    return b;
                }

                case Node::Kind::Atom:
                    return layoutAtom(n, px, displayStyle);

                case Node::Kind::Row: {
                    std::vector<MathBox> kids;
                    kids.reserve(n.children.size());
                    std::vector<float> preSp(n.children.size(), 0.0f);
                    std::vector<float> postSp(n.children.size(), 0.0f);

                    for (size_t i = 0; i < n.children.size(); ++i) {
                        const Node& c = *n.children[i];
                        kids.push_back(layoutNode(c, px, displayStyle, depth));

                        if (c.kind == Node::Kind::Atom) {
                            if (c.is_rel_op) {
                                preSp[i] = px * 0.24f;
                                postSp[i] = px * 0.24f;
                            } else if (c.is_bin_op) {
                                bool unary = (i == 0);
                                if (!unary) {
                                    const Node& prev = *n.children[i - 1];
                                    if (prev.kind == Node::Kind::Atom &&
                                        (prev.is_bin_op || prev.is_rel_op || prev.text == L"(" || prev.text == L"[" || prev.text == L"," || prev.text == L"{")) {
                                        unary = true;
                                    }
                                }
                                if (!unary) {
                                    preSp[i] = px * 0.19f;
                                    postSp[i] = px * 0.19f;
                                }
                            } else if (c.text == L"," || c.text == L";") {
                                postSp[i] = px * 0.18f;
                            } else if (c.text == L":" && i + 1 < n.children.size()) {
                                postSp[i] = px * 0.20f;
                            } else if (c.role == FontRole::Upright && c.text.size() >= 2 && iswalpha(c.text[0])) {
                                // Function names like sin, cos, ln get thin spacing before (after operands) and after
                                if (i > 0) {
                                    const Node& prev = *n.children[i - 1];
                                    if (prev.kind != Node::Kind::Space &&
                                        !(prev.kind == Node::Kind::Atom && (prev.is_bin_op || prev.is_rel_op || prev.text == L"(" || prev.text == L"["))) {
                                        preSp[i] = px * 0.14f;
                                    }
                                }
                                postSp[i] = px * 0.14f;
                            }
                        } else if (c.kind == Node::Kind::ExtArrow) {
                            preSp[i] = px * 0.22f;
                            postSp[i] = px * 0.22f;
                        }
                    }

                    MathBox out;
                    out.ascent = px * 0.72f;
                    out.descent = px * 0.22f;
                    for (const auto& kb : kids) {
                        out.ascent = (std::max)(out.ascent, kb.ascent);
                        out.descent = (std::max)(out.descent, kb.descent);
                    }
                    float x = 0.0f;
                    for (size_t i = 0; i < kids.size(); ++i) {
                        if (i > 0) x += preSp[i];
                        float dy = out.ascent - kids[i].ascent;
                        out.appendFrom(kids[i], x, dy);
                        x += kids[i].width + postSp[i];
                    }
                    out.width = x;
                    return out;
                }

                case Node::Kind::Frac: {
                    float childPx = displayStyle ? (px * 0.90f) : (px * 0.78f);
                    childPx = (std::max)(9.5f, childPx);
                    MathBox numB = layoutNode(*n.children[0], childPx, false, depth + 1);
                    MathBox denB = layoutNode(*n.children[1], childPx, false, depth + 1);

                    float axis = mathAxis(px);
                    float padX = (std::max)(2.5f, px * 0.16f);
                    float barThick = (std::max)(1.0f, px * 0.065f);
                    float gapNum = (std::max)(1.5f, px * 0.10f);
                    float gapDen = (std::max)(1.8f, px * 0.12f);

                    float innerW = (std::max)(numB.width, denB.width);
                    float totalW = innerW + padX * 2.0f;

                    MathBox out;
                    out.width = totalW;
                    out.ascent = axis + barThick * 0.5f + gapNum + numB.height();
                    out.descent = (std::max)(0.0f, (barThick * 0.5f + gapDen + denB.height()) - axis);

                    float barY = out.ascent - axis;
                    float numX = (totalW - numB.width) * 0.5f;
                    float numTopY = barY - barThick * 0.5f - gapNum - numB.height();
                    out.appendFrom(numB, numX, numTopY);

                    if (n.flag_bool) {
                        out.vectors.push_back({ VectorDrawCmd::Kind::Line, 1.0f, barY, totalW - 2.0f, 0.0f, barThick });
                    }

                    float denX = (totalW - denB.width) * 0.5f;
                    float denTopY = barY + barThick * 0.5f + gapDen;
                    out.appendFrom(denB, denX, denTopY);
                    return out;
                }

                case Node::Kind::Sqrt: {
                    MathBox radB = layoutNode(*n.children[0], px, displayStyle, depth + 1);
                    float stroke = (std::max)(1.05f, px * 0.072f);
                    float topPad = (std::max)(2.2f, px * 0.15f);
                    float hookW = (std::max)(8.5f, px * 0.56f);
                    float innerLeftPad = 1.2f;
                    float rightPad = 2.2f;

                    MathBox idxB;
                    bool hasIdx = (n.children.size() > 1 && n.children[1]);
                    float leftExtra = 0.0f;
                    if (hasIdx) {
                        idxB = layoutNode(*n.children[1], (std::max)(8.5f, px * 0.62f), false, depth + 1);
                        leftExtra = (std::max)(0.0f, idxB.width - hookW * 0.45f);
                    }

                    MathBox out;
                    out.width = leftExtra + hookW + innerLeftPad + radB.width + rightPad;
                    out.ascent = radB.ascent + topPad + stroke;
                    out.descent = radB.descent + 1.0f;

                    if (hasIdx) {
                        float ix = leftExtra + hookW * 0.45f - idxB.width;
                        float iy = (std::max)(0.0f, out.height() * 0.42f - idxB.height());
                        out.appendFrom(idxB, (std::max)(0.0f, ix), iy);
                    }

                    out.vectors.push_back({
                        VectorDrawCmd::Kind::Radical,
                        leftExtra, 0.5f, hookW + innerLeftPad + radB.width + rightPad, out.height() - 1.2f, stroke, hookW
                    });
                    out.appendFrom(radB, leftExtra + hookW + innerLeftPad, topPad + stroke);
                    return out;
                }

                case Node::Kind::Scripts: {
                    MathBox baseB = layoutNode(*n.children[0], px, displayStyle, depth);
                    bool hasSub = (n.children.size() > 1 && n.children[1]);
                    bool hasSup = (n.children.size() > 2 && n.children[2]);
                    float scPx = (std::max)(8.5f, px * (depth == 0 ? 0.72f : 0.76f));

                    MathBox subB, supB;
                    if (hasSub) subB = layoutNode(*n.children[1], scPx, false, depth + 1);
                    if (hasSup) supB = layoutNode(*n.children[2], scPx, false, depth + 1);

                    // Display-mode limits above/below (\sum, \prod, \lim)
                    if (n.flag_bool && displayStyle) {
                        float maxW = baseB.width;
                        if (hasSub) maxW = (std::max)(maxW, subB.width);
                        if (hasSup) maxW = (std::max)(maxW, supB.width);
                        float gap = 2.0f;

                        MathBox out;
                        out.width = maxW + 2.0f;
                        out.ascent = baseB.ascent + (hasSup ? (supB.height() + gap) : 0.0f);
                        out.descent = baseB.descent + (hasSub ? (subB.height() + gap) : 0.0f);

                        if (hasSup) out.appendFrom(supB, (out.width - supB.width) * 0.5f, 0.0f);
                        float baseTop = hasSup ? (supB.height() + gap) : 0.0f;
                        out.appendFrom(baseB, (out.width - baseB.width) * 0.5f, baseTop);
                        if (hasSub) out.appendFrom(subB, (out.width - subB.width) * 0.5f, baseTop + baseB.height() + gap);
                        return out;
                    }

                    // Side-attached superscript & subscript (TV^{\gamma-1}, C_P, \int_{T_1}^{T_2}, \left(\frac{P_1}{P_2}\right)^{\frac{1}{\gamma}})
                    bool tallBase = (baseB.ascent > px * 0.92f || baseB.descent > px * 0.36f);
                    float supShiftUp = tallBase ? (std::max)(px * 0.44f, baseB.ascent - px * 0.22f) : (px * 0.42f);
                    float subShiftDn = tallBase ? (std::max)(px * 0.24f, baseB.descent + px * 0.04f) : (px * 0.22f);

                    // Prevent vertical overlap if both sup and sub exist (e.g. \int_{300}^{400} or X_a^b)
                    float supBottomAboveBase = supShiftUp - (hasSup ? supB.descent : 0.0f);
                    float subTopAboveBase    = (hasSub ? subB.ascent : 0.0f) - subShiftDn;
                    if (hasSup && hasSub && (supBottomAboveBase - subTopAboveBase) < 1.5f) {
                        float push = (1.5f - (supBottomAboveBase - subTopAboveBase)) * 0.5f;
                        supShiftUp += push;
                        subShiftDn += push;
                    }

                    float supAsc = hasSup ? (supShiftUp + supB.ascent) : 0.0f;
                    float subDesc = hasSub ? (subShiftDn + subB.descent) : 0.0f;

                    MathBox out;
                    out.ascent = (std::max)(baseB.ascent, supAsc);
                    out.descent = (std::max)(baseB.descent, subDesc);
                    float baseTopY = out.ascent - baseB.ascent;
                    out.appendFrom(baseB, 0.0f, baseTopY);

                    float scriptX = baseB.width + 0.8f;
                    float scMaxW = 0.0f;
                    if (hasSup) {
                        float supTopY = out.ascent - supShiftUp - supB.ascent;
                        out.appendFrom(supB, scriptX, supTopY);
                        scMaxW = (std::max)(scMaxW, supB.width);
                    }
                    if (hasSub) {
                        float subTopY = out.ascent + subShiftDn - subB.ascent;
                        out.appendFrom(subB, scriptX, subTopY);
                        scMaxW = (std::max)(scMaxW, subB.width);
                    }
                    out.width = scriptX + scMaxW + 0.8f;
                    return out;
                }

                case Node::Kind::Delim: {
                    MathBox innerB = layoutNode(*n.children[0], px, displayStyle, depth);
                    bool tall = (innerB.height() > px * 1.35f);

                    auto delimKind = [](const std::wstring& d, bool isLeft) -> VectorDrawCmd::Kind {
                        if (d == L"(") return VectorDrawCmd::Kind::DelimParenL;
                        if (d == L")") return VectorDrawCmd::Kind::DelimParenR;
                        if (d == L"[") return VectorDrawCmd::Kind::DelimBracketL;
                        if (d == L"]") return VectorDrawCmd::Kind::DelimBracketR;
                        if (d == L"{") return VectorDrawCmd::Kind::DelimBraceL;
                        if (d == L"}") return VectorDrawCmd::Kind::DelimBraceR;
                        if (d == L"|") return VectorDrawCmd::Kind::DelimBar;
                        if (d == L"||") return VectorDrawCmd::Kind::DelimDoubleBar;
                        if (d == L"<") return VectorDrawCmd::Kind::DelimAngleL;
                        if (d == L">") return VectorDrawCmd::Kind::DelimAngleR;
                        return isLeft ? VectorDrawCmd::Kind::DelimParenL : VectorDrawCmd::Kind::DelimParenR;
                    };
                    auto delimW = [&](const std::wstring& d) -> float {
                        if (d.empty() || d == L".") return 0.0f;
                        if (!tall) return fonts_.measureW(hdc_, px, FontRole::Upright, d == L"||" ? L"\u2016" : d) + 1.0f;
                        if (d == L"|") return 5.0f;
                        if (d == L"||") return 8.0f;
                        if (d == L"{" || d == L"}") return (std::min)(13.0f, 7.5f + innerB.height() * 0.07f);
                        return (std::min)(11.5f, 5.5f + innerB.height() * 0.07f);
                    };

                    float lw = delimW(n.text);
                    float rw = delimW(n.text2);
                    float pad = tall ? 2.0f : 0.5f;

                    MathBox out;
                    out.ascent = innerB.ascent + (tall ? 1.5f : 0.0f);
                    out.descent = innerB.descent + (tall ? 1.5f : 0.0f);
                    float x = 0.0f;

                    if (lw > 0.0f) {
                        if (tall) {
                            out.vectors.push_back({ delimKind(n.text, true), x, 0.5f, lw, out.height() - 1.0f, (std::max)(1.2f, px * 0.075f) });
                        } else {
                            std::wstring txt = (n.text == L"||") ? L"\u2016" : (n.text == L"<" ? L"\u27E8" : (n.text == L">" ? L"\u27E9" : n.text));
                            out.texts.push_back({ x, out.ascent, lw, px, FontRole::Upright, txt });
                        }
                        x += lw + pad;
                    }

                    out.appendFrom(innerB, x, out.ascent - innerB.ascent);
                    x += innerB.width;

                    if (rw > 0.0f) {
                        x += pad;
                        if (tall) {
                            out.vectors.push_back({ delimKind(n.text2, false), x, 0.5f, rw, out.height() - 1.0f, (std::max)(1.2f, px * 0.075f) });
                        } else {
                            std::wstring txt = (n.text2 == L"||") ? L"\u2016" : (n.text2 == L"<" ? L"\u27E8" : (n.text2 == L">" ? L"\u27E9" : n.text2));
                            out.texts.push_back({ x, out.ascent, rw, px, FontRole::Upright, txt });
                        }
                        x += rw;
                    }

                    out.width = x;
                    return out;
                }

                case Node::Kind::Accent: {
                    MathBox innerB = layoutNode(*n.children[0], px, displayStyle, depth);
                    float stroke = (std::max)(1.1f, px * 0.07f);
                    MathBox out;

                    if (n.text == L"boxed") {
                        float padX = 6.0f, padY = 4.0f;
                        out.width = innerB.width + padX * 2.0f;
                        out.ascent = innerB.ascent + padY;
                        out.descent = innerB.descent + padY;
                        out.appendFrom(innerB, padX, padY);
                        out.vectors.push_back({ VectorDrawCmd::Kind::BoxRect, 0.5f, 0.5f, out.width - 1.0f, out.height() - 1.0f, stroke });
                        return out;
                    }
                    if (n.text == L"cancel" || n.text == L"bcancel" || n.text == L"xcancel") {
                        out = innerB;
                        if (n.text == L"cancel" || n.text == L"xcancel") {
                            out.vectors.push_back({ VectorDrawCmd::Kind::Line, 0.0f, out.height() - 1.0f, out.width, -(out.height() - 2.0f), stroke });
                        }
                        if (n.text == L"bcancel" || n.text == L"xcancel") {
                            out.vectors.push_back({ VectorDrawCmd::Kind::Line, 0.0f, 1.0f, out.width, out.height() - 2.0f, stroke });
                        }
                        return out;
                    }
                    if (n.text == L"underline") {
                        out.width = innerB.width;
                        out.ascent = innerB.ascent;
                        out.descent = innerB.descent + 3.0f;
                        out.appendFrom(innerB, 0.0f, 0.0f);
                        out.vectors.push_back({ VectorDrawCmd::Kind::Line, 0.0f, out.height() - 1.5f, out.width, 0.0f, stroke });
                        return out;
                    }

                    float topH = (n.text == L"vec" || n.text == L"overrightarrow" || n.text == L"overleftarrow") ? 5.5f : 4.2f;
                    out.width = (std::max)(innerB.width, 8.0f);
                    out.ascent = innerB.ascent + topH;
                    out.descent = innerB.descent;
                    float ix = (out.width - innerB.width) * 0.5f;
                    out.appendFrom(innerB, ix, topH);

                    if (n.text == L"vec" || n.text == L"overrightarrow") {
                        out.vectors.push_back({ VectorDrawCmd::Kind::ArrowRight, 0.5f, topH * 0.5f, out.width - 1.0f, 0.0f, stroke });
                    } else if (n.text == L"overleftarrow") {
                        out.vectors.push_back({ VectorDrawCmd::Kind::ArrowLeft, 0.5f, topH * 0.5f, out.width - 1.0f, 0.0f, stroke });
                    } else if (n.text == L"hat" || n.text == L"widehat") {
                        out.vectors.push_back({ VectorDrawCmd::Kind::Hat, 1.0f, topH - 0.5f, out.width - 2.0f, topH - 1.0f, stroke });
                    } else if (n.text == L"tilde" || n.text == L"widetilde") {
                        out.vectors.push_back({ VectorDrawCmd::Kind::Tilde, 1.0f, topH * 0.55f, out.width - 2.0f, 2.5f, stroke });
                    } else if (n.text == L"dot" || n.text == L"ddot") {
                        std::wstring dots = (n.text == L"ddot") ? L"\u00B7\u00B7" : L"\u00B7";
                        float dw = fonts_.measureW(hdc_, px * 0.9f, FontRole::Bold, dots);
                        out.texts.push_back({ (out.width - dw) * 0.5f, topH + 3.0f, dw, px * 0.9f, FontRole::Bold, dots });
                    } else {
                        // bar / overline
                        out.vectors.push_back({ VectorDrawCmd::Kind::Line, 0.5f, topH * 0.5f, out.width - 1.0f, 0.0f, stroke });
                    }
                    return out;
                }

                case Node::Kind::OverUnder: {
                    MathBox baseB = layoutNode(*n.children[0], px, displayStyle, depth);
                    bool hasOver  = (n.children.size() > 1 && n.children[1]);
                    bool hasUnder = (n.children.size() > 2 && n.children[2]);
                    float scPx = (std::max)(8.5f, px * 0.68f);
                    MathBox overB, underB;
                    if (hasOver)  overB  = layoutNode(*n.children[1], scPx, false, depth + 1);
                    if (hasUnder) underB = layoutNode(*n.children[2], scPx, false, depth + 1);

                    float maxW = baseB.width;
                    if (hasOver)  maxW = (std::max)(maxW, overB.width);
                    if (hasUnder) maxW = (std::max)(maxW, underB.width);

                    MathBox out;
                    out.width = maxW;
                    out.ascent = baseB.ascent + (hasOver ? (overB.height() + 1.5f) : 0.0f);
                    out.descent = baseB.descent + (hasUnder ? (underB.height() + 1.5f) : 0.0f);
                    if (hasOver) out.appendFrom(overB, (maxW - overB.width) * 0.5f, 0.0f);
                    float by = hasOver ? (overB.height() + 1.5f) : 0.0f;
                    out.appendFrom(baseB, (maxW - baseB.width) * 0.5f, by);
                    if (hasUnder) out.appendFrom(underB, (maxW - underB.width) * 0.5f, by + baseB.height() + 1.5f);
                    return out;
                }

                case Node::Kind::ExtArrow: {
                    float scPx = (std::max)(8.5f, px * 0.68f);
                    bool hasAb = (n.children.size() > 0 && n.children[0]);
                    bool hasBl = (n.children.size() > 1 && n.children[1]);
                    MathBox abB, blB;
                    if (hasAb) abB = layoutNode(*n.children[0], scPx, false, depth + 1);
                    if (hasBl) blB = layoutNode(*n.children[1], scPx, false, depth + 1);

                    float minArrW = px * 1.45f;
                    float arrW = (std::max)(minArrW, (std::max)(hasAb ? abB.width : 0.0f, hasBl ? blB.width : 0.0f) + 12.0f);
                    float axis = mathAxis(px);
                    float gap = 3.0f;
                    float stroke = (std::max)(1.15f, px * 0.075f);

                    MathBox out;
                    out.width = arrW;
                    out.ascent = (std::max)(px * 0.72f, axis + gap + (hasAb ? abB.height() : 2.0f));
                    out.descent = (std::max)(px * 0.22f, (gap + (hasBl ? blB.height() : 2.0f)) - axis);

                    float arrY = out.ascent - axis;
                    if (hasAb) out.appendFrom(abB, (arrW - abB.width) * 0.5f, arrY - gap - abB.height());
                    VectorDrawCmd::Kind ak = VectorDrawCmd::Kind::ArrowRight;
                    if (n.text == L"<-") ak = VectorDrawCmd::Kind::ArrowLeft;
                    else if (n.text == L"<=>") ak = VectorDrawCmd::Kind::ArrowEquilib;
                    out.vectors.push_back({ ak, 1.0f, arrY, arrW - 2.0f, 0.0f, stroke });
                    if (hasBl) out.appendFrom(blB, (arrW - blB.width) * 0.5f, arrY + gap);
                    return out;
                }

                case Node::Kind::Grid: {
                    size_t numRows = n.grid_rows.size();
                    size_t numCols = 0;
                    for (const auto& r : n.grid_rows) numCols = (std::max)(numCols, r.size());
                    if (numRows == 0 || numCols == 0) return MathBox{};

                    std::vector<std::vector<MathBox>> cells(numRows);
                    std::vector<float> colW(numCols, 0.0f);
                    std::vector<float> rowAsc(numRows, px * 0.72f);
                    std::vector<float> rowDesc(numRows, px * 0.24f);

                    for (size_t r = 0; r < numRows; ++r) {
                        cells[r].resize(numCols);
                        for (size_t c = 0; c < n.grid_rows[r].size(); ++c) {
                            cells[r][c] = layoutNode(*n.grid_rows[r][c], px, displayStyle, depth);
                            colW[c] = (std::max)(colW[c], cells[r][c].width);
                            rowAsc[r] = (std::max)(rowAsc[r], cells[r][c].ascent);
                            rowDesc[r] = (std::max)(rowDesc[r], cells[r][c].descent);
                        }
                    }

                    bool isAlignEnv = (n.text == L"aligned" || n.text == L"align" || n.text == L"align*" || n.text == L"eqnarray");
                    bool isCasesEnv = (n.text == L"cases" || n.text == L"dcases");
                    float colGap = isAlignEnv ? 2.0f : (isCasesEnv ? 16.0f : 12.0f);
                    float rowGap = (std::max)(6.0f, px * 0.38f);

                    float totalW = 0.0f;
                    for (size_t c = 0; c < numCols; ++c) totalW += colW[c] + (c + 1 < numCols ? colGap : 0.0f);
                    float totalH = 0.0f;
                    for (size_t r = 0; r < numRows; ++r) totalH += rowAsc[r] + rowDesc[r] + (r + 1 < numRows ? rowGap : 0.0f);

                    MathBox out;
                    out.width = totalW;
                    out.ascent = totalH * 0.5f + mathAxis(px);
                    out.descent = totalH - out.ascent;

                    float y = 0.0f;
                    for (size_t r = 0; r < numRows; ++r) {
                        float x = 0.0f;
                        for (size_t c = 0; c < numCols; ++c) {
                            const MathBox& cb = cells[r][c];
                            float dx = x;
                            if (isAlignEnv) {
                                // Standard LaTeX align: even columns right-aligned, odd columns left-aligned!
                                dx = (c % 2 == 0) ? (x + colW[c] - cb.width) : x;
                            } else if (isCasesEnv) {
                                dx = x; // left-aligned
                            } else {
                                dx = x + (colW[c] - cb.width) * 0.5f; // centered matrix cell
                            }
                            out.appendFrom(cb, dx, y + (rowAsc[r] - cb.ascent));
                            x += colW[c] + colGap;
                        }
                        y += rowAsc[r] + rowDesc[r] + rowGap;
                    }
                    return out;
                }
                }
                return MathBox{};
            }

        public:
            Typesetter(HDC hdc, MathFontPool& fonts) : hdc_(hdc), fonts_(fonts) {}

            static bool hasTopLevelLineBreak(const std::wstring& s) {
                int braceDepth = 0;
                int envDepth = 0;
                for (size_t i = 0; i < s.size(); ++i) {
                    if (s[i] == L'\\' && s.compare(i, 6, L"\\begin") == 0) { envDepth++; i += 5; continue; }
                    if (s[i] == L'\\' && s.compare(i, 4, L"\\end") == 0)   { if (envDepth > 0) envDepth--; i += 3; continue; }
                    if (s[i] == L'\\' && i + 1 < s.size() && s[i + 1] == L'\\') {
                        if (braceDepth == 0 && envDepth == 0) return true;
                        i++;
                        continue;
                    }
                    if (s[i] == L'{') braceDepth++;
                    else if (s[i] == L'}' && braceDepth > 0) braceDepth--;
                }
                return false;
            }

            MathBox typeset(const std::wstring& latex, float px, bool displayStyle, bool boldMode, float maxWidth) {
                std::wstring normalized = latex;
                // If display math uses bare "\\" line breaks or "&" alignment outside \begin{aligned}, wrap automatically!
                if (displayStyle && hasTopLevelLineBreak(normalized)) {
                    normalized = L"\\begin{aligned}" + normalized + L"\\end{aligned}";
                }
                LatexParser parser(normalized);
                auto ast = parser.parseRoot(boldMode);
                if (!ast) return MathBox{};
                MathBox box = layoutNode(*ast, px, displayStyle, 0);
                if (maxWidth > 20.0f && box.width > maxWidth) {
                    float s = std::clamp(maxWidth / box.width, 0.52f, 1.0f);
                    box.scaleAll(s);
                }
                return box;
            }
        };

    } // namespace Detail

    // ==================== PUBLIC ENTRYPOINTS ====================
    inline MathBox buildMathBox(HDC hdc, MathFontPool& fonts, const std::wstring& latex,
                                float fontPx, bool displayStyle, bool boldMode = false, float maxWidth = 0.0f) {
        Detail::Typesetter ts(hdc, fonts);
        return ts.typeset(latex, fontPx, displayStyle, boldMode, maxWidth);
    }

    // Pass 1 (GDI+): crisp anti-aliased fraction bars, radicals, tall brackets/parens/braces, vector arrows, boxed rects
    inline void drawMathVectors(Gdiplus::Graphics& g, const MathBox& box, float ox, float oy, COLORREF col) {
        if (box.vectors.empty()) return;
        Gdiplus::Color gc(255, GetRValue(col), GetGValue(col), GetBValue(col));

        for (const auto& v : box.vectors) {
            float x = ox + v.x;
            float y = oy + v.y;
            float stroke = (std::max)(1.0f, v.extra > 0.1f ? v.extra : 1.15f);
            Gdiplus::Pen pen(gc, stroke);
            pen.SetStartCap(Gdiplus::LineCapRound);
            pen.SetEndCap(Gdiplus::LineCapRound);
            pen.SetLineJoin(Gdiplus::LineJoinRound);

            switch (v.kind) {
            case VectorDrawCmd::Kind::Line:
                g.DrawLine(&pen, x, y, x + v.w, y + v.h);
                break;

            case VectorDrawCmd::Kind::Radical: {
                float hw = (std::max)(7.0f, v.extra2 > 1.0f ? v.extra2 : 8.5f);
                Gdiplus::PointF pts[5] = {
                    { x + 0.4f,          y + v.h * 0.58f },
                    { x + hw * 0.22f,    y + v.h * 0.52f },
                    { x + hw * 0.46f,    y + v.h * 0.94f },
                    { x + hw * 0.90f,    y + 0.8f },
                    { x + v.w - 0.5f,    y + 0.8f }
                };
                g.DrawLines(&pen, pts, 5);
                break;
            }

            case VectorDrawCmd::Kind::DelimParenL: {
                float rx = x + v.w * 0.85f;
                float lx = x + v.w * 0.20f;
                g.DrawBezier(&pen, rx, y, lx, y + v.h * 0.25f, lx, y + v.h * 0.75f, rx, y + v.h);
                break;
            }
            case VectorDrawCmd::Kind::DelimParenR: {
                float lx = x + v.w * 0.15f;
                float rx = x + v.w * 0.80f;
                g.DrawBezier(&pen, lx, y, rx, y + v.h * 0.25f, rx, y + v.h * 0.75f, lx, y + v.h);
                break;
            }
            case VectorDrawCmd::Kind::DelimBracketL: {
                float lx = x + v.w * 0.28f;
                float rx = x + v.w * 0.88f;
                Gdiplus::PointF pts[4] = { { rx, y }, { lx, y }, { lx, y + v.h }, { rx, y + v.h } };
                g.DrawLines(&pen, pts, 4);
                break;
            }
            case VectorDrawCmd::Kind::DelimBracketR: {
                float lx = x + v.w * 0.12f;
                float rx = x + v.w * 0.72f;
                Gdiplus::PointF pts[4] = { { lx, y }, { rx, y }, { rx, y + v.h }, { lx, y + v.h } };
                g.DrawLines(&pen, pts, 4);
                break;
            }
            case VectorDrawCmd::Kind::DelimBraceL: {
                float midY = y + v.h * 0.5f;
                float mx = x + v.w * 0.52f;
                float rx = x + v.w * 0.90f;
                float lx = x + v.w * 0.12f;
                g.DrawBezier(&pen, rx, y, mx, y, mx, midY - v.h * 0.08f, lx, midY);
                g.DrawBezier(&pen, lx, midY, mx, midY + v.h * 0.08f, mx, y + v.h, rx, y + v.h);
                break;
            }
            case VectorDrawCmd::Kind::DelimBraceR: {
                float midY = y + v.h * 0.5f;
                float mx = x + v.w * 0.48f;
                float lx = x + v.w * 0.10f;
                float rx = x + v.w * 0.88f;
                g.DrawBezier(&pen, lx, y, mx, y, mx, midY - v.h * 0.08f, rx, midY);
                g.DrawBezier(&pen, rx, midY, mx, midY + v.h * 0.08f, mx, y + v.h, lx, y + v.h);
                break;
            }
            case VectorDrawCmd::Kind::DelimBar:
                g.DrawLine(&pen, x + v.w * 0.5f, y, x + v.w * 0.5f, y + v.h);
                break;

            case VectorDrawCmd::Kind::DelimDoubleBar:
                g.DrawLine(&pen, x + v.w * 0.32f, y, x + v.w * 0.32f, y + v.h);
                g.DrawLine(&pen, x + v.w * 0.68f, y, x + v.w * 0.68f, y + v.h);
                break;

            case VectorDrawCmd::Kind::DelimAngleL: {
                Gdiplus::PointF pts[3] = { { x + v.w * 0.85f, y }, { x + v.w * 0.15f, y + v.h * 0.5f }, { x + v.w * 0.85f, y + v.h } };
                g.DrawLines(&pen, pts, 3);
                break;
            }
            case VectorDrawCmd::Kind::DelimAngleR: {
                Gdiplus::PointF pts[3] = { { x + v.w * 0.15f, y }, { x + v.w * 0.85f, y + v.h * 0.5f }, { x + v.w * 0.15f, y + v.h } };
                g.DrawLines(&pen, pts, 3);
                break;
            }
            case VectorDrawCmd::Kind::ArrowRight: {
                float x2 = x + v.w;
                float ah = (std::min)(4.2f, v.w * 0.32f);
                g.DrawLine(&pen, x, y, x2, y);
                g.DrawLine(&pen, x2 - ah, y - ah * 0.72f, x2, y);
                g.DrawLine(&pen, x2 - ah, y + ah * 0.72f, x2, y);
                break;
            }
            case VectorDrawCmd::Kind::ArrowLeft: {
                float x2 = x + v.w;
                float ah = (std::min)(4.2f, v.w * 0.32f);
                g.DrawLine(&pen, x, y, x2, y);
                g.DrawLine(&pen, x + ah, y - ah * 0.72f, x, y);
                g.DrawLine(&pen, x + ah, y + ah * 0.72f, x, y);
                break;
            }
            case VectorDrawCmd::Kind::ArrowEquilib: {
                float x2 = x + v.w;
                float ah = (std::min)(4.2f, v.w * 0.30f);
                float yTop = y - 1.8f;
                float yBot = y + 1.8f;
                g.DrawLine(&pen, x, yTop, x2, yTop);
                g.DrawLine(&pen, x2 - ah, yTop - ah * 0.65f, x2, yTop);
                g.DrawLine(&pen, x, yBot, x2, yBot);
                g.DrawLine(&pen, x + ah, yBot + ah * 0.65f, x, yBot);
                break;
            }
            case VectorDrawCmd::Kind::BoxRect:
                g.DrawRectangle(&pen, x, y, v.w, v.h);
                break;

            case VectorDrawCmd::Kind::Hat: {
                float midX = x + v.w * 0.5f;
                Gdiplus::PointF pts[3] = { { x, y }, { midX, y - v.h }, { x + v.w, y } };
                g.DrawLines(&pen, pts, 3);
                break;
            }
            case VectorDrawCmd::Kind::Tilde: {
                g.DrawBezier(&pen, x, y, x + v.w * 0.33f, y - v.h, x + v.w * 0.67f, y + v.h, x + v.w, y);
                break;
            }
            }
        }
    }

    // Pass 2 (GDI ClearType): exact baseline-aligned crisp math text atoms
    inline void drawMathTexts(HDC dc, MathFontPool& fonts, const MathBox& box,
                              float ox, float oy, COLORREF col, const RECT& clipRc) {
        if (box.texts.empty() || !dc) return;
        SetTextColor(dc, col);
        UINT prevAlign = SetTextAlign(dc, TA_LEFT | TA_BASELINE | TA_NOUPDATECP);
        for (const auto& t : box.texts) {
            if (t.text.empty()) continue;
            HFONT f = fonts.get(t.px, t.role);
            HGDIOBJ oldF = SelectObject(dc, f);
            ExtTextOutW(dc,
                static_cast<int>(std::round(ox + t.x)),
                static_cast<int>(std::round(oy + t.baseline_y)),
                ETO_CLIPPED, &clipRc,
                t.text.c_str(), static_cast<UINT>(t.text.size()), nullptr);
            SelectObject(dc, oldF);
        }
        SetTextAlign(dc, prevAlign);
    }

} // namespace QpMath
