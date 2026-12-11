#pragma once
#include <windows.h>
#include <cmath>
#include <sstream>
#include <iomanip>
#include "../../core/plugin_api.h"
#include "../../core/shell_utils.h"

class CalcPlugin : public IPlugin {
    struct Parser {
        static constexpr int kMaxDepth = 64;
        const wchar_t* s = nullptr;
        bool ok = true;
        int depth = 0;

        void skip() { while (*s == L' ' || *s == L'\t') s++; }

        double parseExpr() {
            if (++depth > kMaxDepth) { ok = false; return 0.0; }
            double v = parseTerm();
            while (ok) {
                skip();
                if (*s == L'+') { s++; v += parseTerm(); }
                else if (*s == L'-') { s++; v -= parseTerm(); }
                else break;
            }
            --depth;
            return v;
        }

        double parseTerm() {
            double v = parsePow();
            while (ok) {
                skip();
                if (*s == L'*') { s++; v *= parsePow(); }
                else if (*s == L'/') {
                    s++;
                    double d = parsePow();
                    if (d == 0.0) { ok = false; return 0.0; }
                    v /= d;
                } else break;
            }
            return v;
        }

        double parsePow() {
            if (++depth > kMaxDepth) { ok = false; return 0.0; }
            double v = parseFactor();
            skip();
            if (*s == L'^') {
                s++;
                double expVal = parsePow();
                v = std::pow(v, expVal);
                if (!std::isfinite(v)) ok = false;
            }
            --depth;
            return v;
        }

        double parseFactor() {
            if (++depth > kMaxDepth) { ok = false; return 0.0; }
            skip();
            double v = 0.0;
            if (*s == L'(') {
                s++;
                v = parseExpr();
                skip();
                if (*s == L')') s++; else ok = false;
            } else if (*s == L'-') {
                s++;
                v = -parseFactor();
            } else if (*s == L'+') {
                s++;
                v = parseFactor();
            } else if ((*s >= L'0' && *s <= L'9') || *s == L'.') {
                wchar_t* end = nullptr;
                v = wcstod(s, &end);
                if (end == s || !std::isfinite(v)) ok = false;
                else s = end;
            } else {
                ok = false;
            }
            --depth;
            return v;
        }
    };

public:
    std::wstring name() const override { return L"Calculator"; }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (active_chip.has_value() || text.size() < 2) return;
        bool hasOp = text.find_first_of(L"+-*/^()") != std::wstring::npos;
        if (!hasOp) return;

        Parser p{ text.c_str(), true, 0 };
        double res = p.parseExpr();
        p.skip();
        if (!p.ok || *p.s != L'\0' || !std::isfinite(res)) return;
        if (std::fabs(res) < 1e-12) res = 0.0; // Normalize -0.0

        std::wostringstream oss;
        if (std::fabs(res) < 9e15 && std::fabs(res - std::round(res)) < 1e-9) {
            oss << static_cast<long long>(std::llround(res));
        } else {
            oss << std::setprecision(10) << res;
        }
        std::wstring ans = oss.str();

        SearchResult r;
        r.id = L"calc:result";
        r.title = L"= " + ans;
        r.subtitle = L"Press Enter to copy result to clipboard";
        r.category = L"Calculator";
        r.badge = L" = ";
        r.score = 1500;
        r.accent = RGB(167, 139, 250);
        r.on_execute = [ans]() {
            ShellUtils::copyTextToClipboard(nullptr, ans);
        };
        out.push_back(std::move(r));
    }
};
