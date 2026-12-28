#pragma once
#include <windows.h>
#include <cmath>
#include <sstream>
#include <iomanip>
#include "../../core/plugin_api.h"

class CalcPlugin : public IPlugin {
    struct Parser {
        const wchar_t* s;
        bool ok = true;
        void skip() { while (*s == L' ') s++; }
        double parseExpr() {
            double v = parseTerm();
            while (ok) {
                skip();
                if (*s == L'+') { s++; v += parseTerm(); }
                else if (*s == L'-') { s++; v -= parseTerm(); }
                else break;
            }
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
                    if (d == 0.0) { ok = false; return 0; }
                    v /= d;
                } else break;
            }
            return v;
        }
        double parsePow() {
            double v = parseFactor();
            skip();
            if (*s == L'^') { s++; v = std::pow(v, parsePow()); }
            return v;
        }
        double parseFactor() {
            skip();
            if (*s == L'(') {
                s++;
                double v = parseExpr();
                skip();
                if (*s == L')') s++; else ok = false;
                return v;
            }
            if (*s == L'-') { s++; return -parseFactor(); }
            if (*s == L'+') { s++; return parseFactor(); }
            wchar_t* end = nullptr;
            double v = wcstod(s, &end);
            if (end == s) { ok = false; return 0; }
            s = end;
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

        Parser p{ text.c_str(), true };
        double res = p.parseExpr();
        p.skip();
        if (!p.ok || *p.s != L'\0' || !std::isfinite(res)) return;

        std::wostringstream oss;
        if (std::fabs(res - std::round(res)) < 1e-9) oss << (long long)std::llround(res);
        else oss << std::setprecision(8) << res;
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
            if (OpenClipboard(nullptr)) {
                EmptyClipboard();
                HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, (ans.size() + 1) * sizeof(wchar_t));
                if (hMem) {
                    memcpy(GlobalLock(hMem), ans.c_str(), (ans.size() + 1) * sizeof(wchar_t));
                    GlobalUnlock(hMem);
                    SetClipboardData(CF_UNICODETEXT, hMem);
                }
                CloseClipboard();
            }
        };
        out.push_back(std::move(r));
    }
};
