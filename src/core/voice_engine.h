#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <sapi.h>
#include <uiautomation.h>
#include <shellapi.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include <array>
#include <map>
#include <unordered_map>
#include <set>
#include <mutex>
#include <thread>
#include <atomic>
#include <functional>
#include <algorithm>
#include <filesystem>
#include <cwctype>
#include <cmath>
#include <cstdint>
#include "config.h"
#include "shell_utils.h"

#if defined(__has_include)
  #if __has_include(<windows.media.ocr.h>) && __has_include(<windows.graphics.imaging.h>) && __has_include(<windows.storage.streams.h>) && __has_include(<roapi.h>) && __has_include(<robuffer.h>)
    #define QP_HAS_WINRT_OCR 1
    #include <roapi.h>
    #include <robuffer.h>
    #include <winstring.h>
    #include <windows.foundation.h>
    #include <windows.foundation.collections.h>
    #include <windows.storage.streams.h>
    #include <windows.graphics.imaging.h>
    #include <windows.media.ocr.h>
  #endif
#endif
#ifndef QP_HAS_WINRT_OCR
  #define QP_HAS_WINRT_OCR 0
#endif

// ==================== OFFLINE SAPI 5.4 + HYBRID UIA & WINDOWS.MEDIA.OCR VOICE ENGINE ====================
class VoiceCommandEngine {
public:
    struct HostCallbacks {
        std::function<void()> open_palette;
        std::function<void()> close_palette;
        std::function<void()> open_clipboard;
        std::function<void()> open_files;
        std::function<void()> open_ai;
        std::function<void()> open_settings;
        std::function<void()> refresh_index;
        std::function<void(const std::wstring&)> set_power_plan;
        std::function<void(const std::wstring&)> launch_action;
    };

    enum class ActionKind : uint32_t {
        None = 0,
        CoreCmd = 1,
        AppLaunch = 2,
        FileLaunch = 3,
        ScreenClick = 4,
        ScreenOpen = 5,
        ScreenDoubleClick = 6,
        ScreenRightClick = 7,
        DisambigChoice = 8,
        DisambigCancel = 9
    };

    struct ScreenHit {
        RECT rc{};
        std::wstring display_label;
        bool from_uia = false;
        bool double_click_on_open = false;
    };

    struct ScreenTargetGroup {
        std::wstring spoken_phrase;
        std::wstring display_label;
        std::vector<ScreenHit> hits;
    };

    struct IndexedEntry {
        std::wstring spoken;
        std::wstring display;
        std::wstring path_or_action;
        bool is_dir = false;
        int64_t sort_key = 0;
    };

    // Inline COM CLSIDs so MSVC & MinGW link cleanly without needing sapi.lib in CMakeLists.txt
    static constexpr GUID kClsidSpInprocRecognizer    = { 0x41B89B6B, 0x9399, 0x11D2, { 0x96, 0x23, 0x00, 0xC0, 0x4F, 0x8E, 0xE6, 0x28 } };
    static constexpr GUID kClsidSpObjectTokenCategory = { 0xA910187F, 0x0C7A, 0x45AC, { 0x92, 0xCC, 0x59, 0xED, 0xAF, 0xB7, 0x7B, 0x53 } };
    static constexpr GUID kClsidSpObjectToken         = { 0xEF411752, 0x3736, 0x4CB4, { 0x9C, 0x8C, 0x8E, 0xF4, 0xCC, 0xB5, 0x8E, 0xFE } };
    static constexpr GUID kClsidCUIAutomation         = { 0xFF48DBA4, 0x60EF, 0x4201, { 0xAA, 0x87, 0x54, 0x10, 0x3E, 0xEF, 0x59, 0x4E } };

    static constexpr int THUMB_W = 64;
    static constexpr int THUMB_H = 36;
    static constexpr int THUMB_PIXELS = THUMB_W * THUMB_H;

    // Bit-packs (ActionKind << 24) | index into a SAPI SPPROPERTYINFO::ulId
    static constexpr uint32_t packPropId(ActionKind kind, uint32_t idx) {
        return (static_cast<uint32_t>(kind) << 24) | (idx & 0x00FFFFFFu);
    }
    static constexpr ActionKind unpackKind(uint32_t propId) {
        return static_cast<ActionKind>((propId >> 24) & 0xFFu);
    }
    static constexpr uint32_t unpackIndex(uint32_t propId) {
        return propId & 0x00FFFFFFu;
    }

    // ==================== SYMBOL & TEXT NORMALIZATION FOR SAPI CFG ====================
    static std::wstring toLowerW(std::wstring s) {
        for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
        return s;
    }

    static std::wstring sanitizeSpokenPhrase(const std::wstring& raw, int maxWords = 4) {
        std::wstring expanded;
        expanded.reserve(raw.size() + 16);

        for (size_t i = 0; i < raw.size(); ++i) {
            wchar_t c = raw[i];
            if (c == L'+' && i + 1 < raw.size() && raw[i + 1] == L'+') {
                expanded += L" plus plus ";
                i++;
                continue;
            }
            switch (c) {
            case L'+': expanded += L" plus "; break;
            case L'&': expanded += L" and "; break;
            case L'%': expanded += L" percent "; break;
            case L'@': expanded += L" at "; break;
            case L'#': expanded += L" hash "; break;
            case L'$': expanded += L" dollar "; break;
            case L'=': expanded += L" equals "; break;
            case L'?': expanded += L" question "; break;
            case L'*': expanded += L" star "; break;
            case L'<': expanded += L" less than "; break;
            case L'>': expanded += L" greater than "; break;
            case L'\u00D7': case L'\u2715': case L'\u2716': expanded += L" close "; break;
            case L'\u2190': case L'\u2B05': expanded += L" back "; break;
            case L'\u2192': case L'\u27A1': expanded += L" next "; break;
            case L'\u2191': case L'\u2B06': expanded += L" up "; break;
            case L'\u2193': case L'\u2B07': expanded += L" down "; break;
            case L'\u2699': expanded += L" settings "; break;
            case L'\u2630': case L'\u2261': expanded += L" menu "; break;
            case L'\u22EE': case L'\u22EF': expanded += L" more "; break;
            case L'\u2713': case L'\u2714': expanded += L" check "; break;
            case L'\u21BB': case L'\u21BA': case L'\u27F3': expanded += L" refresh "; break;
            case L'\u25B6': case L'\u25BA': expanded += L" play "; break;
            case L'\u23F8': expanded += L" pause "; break;
            case L'\u23F9': expanded += L" stop "; break;
            case L'\u2605': case L'\u2606': expanded += L" star "; break;
            case L'_': case L'-': case L'\u2013': case L'\u2014': case L'/': case L'\\': case L'.': case L':': case L'|':
                expanded.push_back(L' ');
                break;
            default:
                if (iswalnum(c) || c == L' ') {
                    expanded.push_back(static_cast<wchar_t>(towlower(c)));
                } else {
                    expanded.push_back(L' ');
                }
                break;
            }
        }

        // Collapse spaces, split words, drop overly long hex hashes / gibberish, cap word count
        std::vector<std::wstring> words;
        size_t i = 0, n = expanded.size();
        while (i < n && (int)words.size() < maxWords) {
            while (i < n && expanded[i] == L' ') i++;
            size_t st = i;
            while (i < n && expanded[i] != L' ') i++;
            if (i > st) {
                std::wstring w = expanded.substr(st, i - st);
                if (w.size() > 22) continue; // Skip unpronounceable long tokens
                bool allDigits = true;
                for (wchar_t ch : w) if (!iswdigit(ch)) { allDigits = false; break; }
                if (allDigits && w.size() > 4) continue; // Skip timestamps/IDs like 20260714
                words.push_back(std::move(w));
            }
        }
        if (words.empty()) return L"";

        std::wstring out;
        for (size_t k = 0; k < words.size(); ++k) {
            if (k > 0) out.push_back(L' ');
            out += words[k];
        }
        if (out.size() > 42) return L"";
        return out;
    }

    // Returns 1..N speakable aliases for raw screen text (adds extra natural synonyms for standalone symbols/signs)
    static std::vector<std::wstring> buildScreenSpokenAliases(const std::wstring& rawText) {
        std::wstring tr = AppConfig::trim(rawText);
        if (tr.empty()) return {};

        std::vector<std::wstring> out;
        auto pushUniq = [&](const std::wstring& p) {
            if (p.empty()) return;
            for (const auto& ex : out) if (ex == p) return;
            out.push_back(p);
        };

        // Standalone UI symbols & signs
        if (tr == L"+") { pushUniq(L"plus"); pushUniq(L"add"); return out; }
        if (tr == L"-" || tr == L"\u2212" || tr == L"\u2013") { pushUniq(L"minus"); pushUniq(L"minimize"); return out; }
        if (tr == L"\u00D7" || tr == L"\u2715" || tr == L"\u2716" || tr == L"x" || tr == L"X") {
            pushUniq(L"close"); pushUniq(L"cross");
            if (tr == L"x" || tr == L"X") pushUniq(L"x");
            return out;
        }
        if (tr == L"=") { pushUniq(L"equals"); return out; }
        if (tr == L"?") { pushUniq(L"question"); pushUniq(L"help"); return out; }
        if (tr == L"!") { pushUniq(L"exclamation"); return out; }
        if (tr == L"@") { pushUniq(L"at"); return out; }
        if (tr == L"#") { pushUniq(L"hash"); return out; }
        if (tr == L"%") { pushUniq(L"percent"); return out; }
        if (tr == L"$") { pushUniq(L"dollar"); return out; }
        if (tr == L"&") { pushUniq(L"and"); return out; }
        if (tr == L"/") { pushUniq(L"slash"); return out; }
        if (tr == L"\\") { pushUniq(L"backslash"); return out; }
        if (tr == L"*" || tr == L"\u2605" || tr == L"\u2606") { pushUniq(L"star"); return out; }
        if (tr == L"<" || tr == L"\u2039" || tr == L"\u2190" || tr == L"\u2B05") { pushUniq(L"back"); pushUniq(L"left"); return out; }
        if (tr == L">" || tr == L"\u203A" || tr == L"\u2192" || tr == L"\u27A1") { pushUniq(L"next"); pushUniq(L"right"); return out; }
        if (tr == L"\u2191" || tr == L"\u2B06" || tr == L"\u25B2") { pushUniq(L"up"); return out; }
        if (tr == L"\u2193" || tr == L"\u2B07" || tr == L"\u25BC") { pushUniq(L"down"); return out; }
        if (tr == L"\u2699") { pushUniq(L"settings"); return out; }
        if (tr == L"\u2630" || tr == L"\u2261") { pushUniq(L"menu"); return out; }
        if (tr == L"\u22EE" || tr == L"\u22EF" || tr == L"...") { pushUniq(L"more"); return out; }
        if (tr == L"\u2713" || tr == L"\u2714") { pushUniq(L"check"); return out; }
        if (tr == L"\u21BB" || tr == L"\u21BA" || tr == L"\u27F3") { pushUniq(L"refresh"); return out; }

        // Strip trailing accelerator hints or shortcut suffixes like "Copy (Ctrl+C)" -> "Copy"
        std::wstring clean = tr;
        size_t paren = clean.find(L'(');
        if (paren != std::wstring::npos && paren >= 2) {
            clean = AppConfig::trim(clean.substr(0, paren));
        }

        std::wstring norm = sanitizeSpokenPhrase(clean, 3);
        if (norm.size() >= 2) {
            pushUniq(norm);
        }
        return out;
    }

    static std::wstring sanitizeFileOrAppName(const std::wstring& raw, bool stripExtension) {
        std::wstring s = AppConfig::trim(raw);
        if (stripExtension) {
            size_t dot = s.rfind(L'.');
            if (dot != std::wstring::npos && dot > 0 && (s.size() - dot) <= 6) {
                s = s.substr(0, dot);
            }
        }
        // Strip parenthetical qualifiers like "(64-bit)" or "(User)"
        size_t paren = s.find(L'(');
        if (paren != std::wstring::npos && paren >= 2) {
            s = AppConfig::trim(s.substr(0, paren));
        }
        return sanitizeSpokenPhrase(s, 3);
    }

    static float computeThumbDiff(const std::array<uint8_t, THUMB_PIXELS>& a,
                                  const std::array<uint8_t, THUMB_PIXELS>& b) {
        uint64_t sum = 0;
        for (size_t i = 0; i < THUMB_PIXELS; ++i) {
            int d = static_cast<int>(a[i]) - static_cast<int>(b[i]);
            sum += static_cast<uint64_t>(d < 0 ? -d : d);
        }
        return static_cast<float>(sum) / static_cast<float>(THUMB_PIXELS);
    }

private:
    // ==================== MINIMAL LAYERED OVERLAY (STATUS PILL + DUPLICATE NUMBER BADGES) ====================
    class VoiceOverlay {
        HWND pill_hwnd_ = nullptr;
        HWND badges_hwnd_ = nullptr;
        AppConfig* cfg_ = nullptr;

        std::mutex mtx_;
        std::wstring pill_text_;
        bool pill_visible_ = false;
        bool pill_listening_ = false;
        std::vector<ScreenHit> badge_hits_;
        bool badges_visible_ = false;

        static LRESULT CALLBACK overlayProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
            if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
            if (msg == WM_ERASEBKGND) return 1;
            return DefWindowProcW(h, msg, wp, lp);
        }

        static void addRounded(Gdiplus::GraphicsPath& p, float x, float y, float w, float h, float r) {
            float d = std::min(r * 2.0f, std::min(w, h));
            if (d <= 1.0f) { p.AddRectangle(Gdiplus::RectF(x, y, w, h)); return; }
            p.AddArc(x, y, d, d, 180, 90);
            p.AddArc(x + w - d, y, d, d, 270, 90);
            p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
            p.AddArc(x, y + h - d, d, d, 90, 90);
            p.CloseFigure();
        }

        void renderPillOnUiThread() {
            if (!pill_hwnd_) return;
            std::wstring txt;
            bool vis = false;
            bool listening = false;
            {
                std::lock_guard<std::mutex> lk(mtx_);
                txt = pill_text_;
                vis = pill_visible_;
                listening = pill_listening_;
            }
            if (!vis || txt.empty()) {
                ShowWindow(pill_hwnd_, SW_HIDE);
                return;
            }

            const int w = std::clamp(static_cast<int>(txt.size()) * 8 + 54, 150, 380);
            const int h = 34;

            HDC screenDC = GetDC(nullptr);
            HDC memDC = CreateCompatibleDC(screenDC);
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = w;
            bmi.bmiHeader.biHeight = -h;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            HBITMAP bmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!bmp || !bits) {
                DeleteDC(memDC);
                ReleaseDC(nullptr, screenDC);
                return;
            }
            HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, bmp);
            memset(bits, 0, static_cast<size_t>(w) * static_cast<size_t>(h) * 4);

            COLORREF bg = cfg_ ? cfg_->bg_color : RGB(22, 22, 28);
            COLORREF acc = cfg_ ? cfg_->accent_color : RGB(99, 179, 237);
            COLORREF fg = cfg_ ? cfg_->effectiveTextColor() : RGB(242, 244, 250);

            {
                Gdiplus::Bitmap canvas(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
                Gdiplus::Graphics g(&canvas);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

                Gdiplus::GraphicsPath path;
                addRounded(path, 1.0f, 1.0f, (float)w - 2.0f, (float)h - 2.0f, 16.0f);
                Gdiplus::SolidBrush bgBr(Gdiplus::Color(240, GetRValue(bg), GetGValue(bg), GetBValue(bg)));
                Gdiplus::Pen borderPen(Gdiplus::Color(180, GetRValue(acc), GetGValue(acc), GetBValue(acc)), 1.25f);
                g.FillPath(&bgBr, &path);
                g.DrawPath(&borderPen, &path);

                // Mic status dot (emerald when actively listening, accent when scanning/confirming)
                Gdiplus::SolidBrush dotBr(listening
                    ? Gdiplus::Color(255, 52, 211, 153)
                    : Gdiplus::Color(255, GetRValue(acc), GetGValue(acc), GetBValue(acc)));
                g.FillEllipse(&dotBr, 13.0f, 12.0f, 10.0f, 10.0f);

                Gdiplus::FontFamily fam(L"Segoe UI");
                Gdiplus::Font font(&fam, 13.0f, Gdiplus::FontStyleSemiBold, Gdiplus::UnitPixel);
                Gdiplus::SolidBrush txtBr(Gdiplus::Color(255, GetRValue(fg), GetGValue(fg), GetBValue(fg)));
                Gdiplus::StringFormat sf;
                sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
                g.DrawString(txt.c_str(), -1, &font, Gdiplus::RectF(30.0f, 0.0f, (float)w - 42.0f, (float)h), &sf, &txtBr);
            }

            // Position cleanly at top-center of active monitor work area
            POINT ptCur{};
            GetCursorPos(&ptCur);
            HMONITOR hMon = MonitorFromPoint(ptCur, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            RECT wa{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
            if (hMon && GetMonitorInfoW(hMon, &mi)) wa = mi.rcWork;

            int px = wa.left + ((wa.right - wa.left) - w) / 2;
            int py = wa.top + 14;

            POINT ptDst{ px, py };
            SIZE szWnd{ w, h };
            POINT ptSrc{ 0, 0 };
            BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            UpdateLayeredWindow(pill_hwnd_, screenDC, &ptDst, &szWnd, memDC, &ptSrc, 0, &bf, ULW_ALPHA);
            ShowWindow(pill_hwnd_, SW_SHOWNOACTIVATE);
            SetWindowPos(pill_hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

            SelectObject(memDC, oldBmp);
            DeleteObject(bmp);
            DeleteDC(memDC);
            ReleaseDC(nullptr, screenDC);
        }

        void renderBadgesOnUiThread() {
            if (!badges_hwnd_) return;
            std::vector<ScreenHit> hits;
            bool vis = false;
            {
                std::lock_guard<std::mutex> lk(mtx_);
                hits = badge_hits_;
                vis = badges_visible_;
            }
            if (!vis || hits.empty()) {
                ShowWindow(badges_hwnd_, SW_HIDE);
                return;
            }

            int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
            int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
            int vw = std::max(640, GetSystemMetrics(SM_CXVIRTUALSCREEN));
            int vh = std::max(480, GetSystemMetrics(SM_CYVIRTUALSCREEN));

            HDC screenDC = GetDC(nullptr);
            HDC memDC = CreateCompatibleDC(screenDC);
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = vw;
            bmi.bmiHeader.biHeight = -vh;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            HBITMAP bmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!bmp || !bits) {
                DeleteDC(memDC);
                ReleaseDC(nullptr, screenDC);
                return;
            }
            HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, bmp);
            memset(bits, 0, static_cast<size_t>(vw) * static_cast<size_t>(vh) * 4);

            COLORREF acc = cfg_ ? cfg_->accent_color : RGB(99, 179, 237);
            bool lightAcc = ShellUtils::isLightColor(acc);
            {
                Gdiplus::Bitmap canvas(vw, vh, vw * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
                Gdiplus::Graphics g(&canvas);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

                Gdiplus::FontFamily fam(L"Segoe UI");
                Gdiplus::Font font(&fam, 13.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                Gdiplus::StringFormat sf;
                sf.SetAlignment(Gdiplus::StringAlignmentCenter);
                sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);

                Gdiplus::SolidBrush fillBr(Gdiplus::Color(245, GetRValue(acc), GetGValue(acc), GetBValue(acc)));
                Gdiplus::Pen boxPen(Gdiplus::Color(210, GetRValue(acc), GetGValue(acc), GetBValue(acc)), 2.0f);
                Gdiplus::SolidBrush txtBr(lightAcc ? Gdiplus::Color(255, 16, 18, 24) : Gdiplus::Color(255, 250, 252, 255));

                for (size_t i = 0; i < hits.size() && i < 9; ++i) {
                    const RECT& r = hits[i].rc;
                    float rx = static_cast<float>(r.left - vx);
                    float ry = static_cast<float>(r.top - vy);
                    float rw = static_cast<float>(std::max<LONG>(16, r.right - r.left));
                    float rh = static_cast<float>(std::max<LONG>(16, r.bottom - r.top));

                    Gdiplus::GraphicsPath hl;
                    addRounded(hl, rx - 2.0f, ry - 2.0f, rw + 4.0f, rh + 4.0f, 5.0f);
                    g.DrawPath(&boxPen, &hl);

                    float bx = std::clamp(rx - 10.0f, 2.0f, (float)vw - 26.0f);
                    float by = std::clamp(ry - 10.0f, 2.0f, (float)vh - 26.0f);
                    Gdiplus::GraphicsPath bp;
                    addRounded(bp, bx, by, 22.0f, 22.0f, 11.0f);
                    g.FillPath(&fillBr, &bp);

                    std::wstring num = std::to_wstring(i + 1);
                    g.DrawString(num.c_str(), -1, &font, Gdiplus::RectF(bx, by, 22.0f, 22.0f), &sf, &txtBr);
                }
            }

            POINT ptDst{ vx, vy };
            SIZE szWnd{ vw, vh };
            POINT ptSrc{ 0, 0 };
            BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            UpdateLayeredWindow(badges_hwnd_, screenDC, &ptDst, &szWnd, memDC, &ptSrc, 0, &bf, ULW_ALPHA);
            ShowWindow(badges_hwnd_, SW_SHOWNOACTIVATE);
            SetWindowPos(badges_hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

            SelectObject(memDC, oldBmp);
            DeleteObject(bmp);
            DeleteDC(memDC);
            ReleaseDC(nullptr, screenDC);
        }

    public:
        void create(HINSTANCE hInst, AppConfig* cfg) {
            cfg_ = cfg;
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = overlayProc;
            wc.hInstance = hInst;
            wc.lpszClassName = L"QuickPaletteVoiceOverlayClass";
            RegisterClassExW(&wc);

            DWORD ex = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
            pill_hwnd_   = CreateWindowExW(ex, wc.lpszClassName, L"", WS_POPUP, 0, 0, 220, 34, nullptr, nullptr, hInst, nullptr);
            badges_hwnd_ = CreateWindowExW(ex, wc.lpszClassName, L"", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, hInst, nullptr);
        }

        void destroy() {
            if (pill_hwnd_) { DestroyWindow(pill_hwnd_); pill_hwnd_ = nullptr; }
            if (badges_hwnd_) { DestroyWindow(badges_hwnd_); badges_hwnd_ = nullptr; }
        }

        void postPill(HWND hostHwnd, UINT uiMsg, const std::wstring& txt, bool visible, bool listening) {
            {
                std::lock_guard<std::mutex> lk(mtx_);
                pill_text_ = txt;
                pill_visible_ = visible;
                pill_listening_ = listening;
            }
            if (hostHwnd) PostMessageW(hostHwnd, uiMsg, 0, 0);
        }

        void postBadges(HWND hostHwnd, UINT uiMsg, const std::vector<ScreenHit>& hits, bool visible) {
            {
                std::lock_guard<std::mutex> lk(mtx_);
                badge_hits_ = hits;
                badges_visible_ = visible;
            }
            if (hostHwnd) PostMessageW(hostHwnd, uiMsg, 1, 0);
        }

        void handleUiPaintMsg(WPARAM wp) {
            if (wp == 0) renderPillOnUiThread();
            else renderBadgesOnUiThread();
        }
    };

    // ==================== DYNAMIC WINRT LOADER FOR OFFLINE WINDOWS.MEDIA.OCR ====================
#if QP_HAS_WINRT_OCR
    struct WinRtApi {
        using FnRoInit = HRESULT(WINAPI*)(RO_INIT_TYPE);
        using FnRoUninit = void(WINAPI*)();
        using FnRoGetFactory = HRESULT(WINAPI*)(HSTRING, REFIID, void**);
        using FnWinCreateStrRef = HRESULT(WINAPI*)(PCWSTR, UINT32, HSTRING_HEADER*, HSTRING*);
        using FnWinGetStrBuf = PCWSTR(WINAPI*)(HSTRING, UINT32*);
        using FnWinDelStr = HRESULT(WINAPI*)(HSTRING);

        HMODULE mod = nullptr;
        FnRoInit roInit = nullptr;
        FnRoUninit roUninit = nullptr;
        FnRoGetFactory roGetFactory = nullptr;
        FnWinCreateStrRef createStrRef = nullptr;
        FnWinGetStrBuf getStrBuf = nullptr;
        FnWinDelStr delStr = nullptr;

        bool ensureLoaded() {
            if (roGetFactory) return true;
            mod = LoadLibraryW(L"combase.dll");
            if (!mod) return false;
            roInit       = reinterpret_cast<FnRoInit>(GetProcAddress(mod, "RoInitialize"));
            roUninit     = reinterpret_cast<FnRoUninit>(GetProcAddress(mod, "RoUninitialize"));
            roGetFactory = reinterpret_cast<FnRoGetFactory>(GetProcAddress(mod, "RoGetActivationFactory"));
            createStrRef = reinterpret_cast<FnWinCreateStrRef>(GetProcAddress(mod, "WindowsCreateStringReference"));
            getStrBuf    = reinterpret_cast<FnWinGetStrBuf>(GetProcAddress(mod, "WindowsGetStringRawBuffer"));
            delStr       = reinterpret_cast<FnWinDelStr>(GetProcAddress(mod, "WindowsDeleteString"));
            return (roInit && roGetFactory && createStrRef && getStrBuf && delStr);
        }
    };
#endif

    // ==================== CAPTURE & HYBRID SCREEN SCAN (UIA + OFFLINE OCR) ====================
    struct CaptureFrame {
        HWND target_hwnd = nullptr;
        std::wstring window_title;
        RECT capture_rc{};
        int w = 0;
        int h = 0;
        std::vector<uint8_t> bgra;
        std::array<uint8_t, THUMB_PIXELS> thumb{};
        bool valid = false;
    };

    static bool isDesktopOrShellWindow(HWND hwnd) {
        if (!hwnd) return true;
        wchar_t cls[64]{};
        GetClassNameW(hwnd, cls, 64);
        return (wcscmp(cls, L"Progman") == 0 ||
                wcscmp(cls, L"WorkerW") == 0 ||
                wcscmp(cls, L"Shell_TrayWnd") == 0);
    }

    static bool isExplorerListWindow(HWND hwnd) {
        if (!hwnd) return false;
        wchar_t cls[64]{};
        GetClassNameW(hwnd, cls, 64);
        return (wcscmp(cls, L"CabinetWClass") == 0 ||
                wcscmp(cls, L"ExploreWClass") == 0 ||
                wcscmp(cls, L"Progman") == 0 ||
                wcscmp(cls, L"WorkerW") == 0);
    }

    static CaptureFrame captureActiveSurface(HWND fgHwnd, bool keepFullBgra) {
        CaptureFrame f;
        f.target_hwnd = fgHwnd;
        if (fgHwnd) {
            wchar_t titleBuf[256]{};
            GetWindowTextW(fgHwnd, titleBuf, 256);
            f.window_title = titleBuf;
        }

        RECT rc{};
        bool useMonitor = isDesktopOrShellWindow(fgHwnd) || !fgHwnd || !GetWindowRect(fgHwnd, &rc) ||
                          (rc.right - rc.left) < 80 || (rc.bottom - rc.top) < 60;
        if (useMonitor) {
            POINT pt{};
            GetCursorPos(&pt);
            HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (hMon && GetMonitorInfoW(hMon, &mi)) rc = mi.rcMonitor;
            else rc = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        } else {
            // Clamp to virtual screen so off-screen margins aren't captured
            int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
            int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
            int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
            int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
            rc.left   = std::max<LONG>(rc.left, vx);
            rc.top    = std::max<LONG>(rc.top, vy);
            rc.right  = std::min<LONG>(rc.right, vx + vw);
            rc.bottom = std::min<LONG>(rc.bottom, vy + vh);
        }

        int w = static_cast<int>(rc.right - rc.left);
        int h = static_cast<int>(rc.bottom - rc.top);
        if (w <= 8 || h <= 8) return f;

        HDC screenDC = GetDC(nullptr);
        HDC memDC = CreateCompatibleDC(screenDC);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h; // top-down BGRA
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* rawBits = nullptr;
        HBITMAP hBmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &rawBits, nullptr, 0);
        if (!hBmp || !rawBits) {
            DeleteDC(memDC);
            ReleaseDC(nullptr, screenDC);
            return f;
        }
        HBITMAP oldBmp = (HBITMAP)SelectObject(memDC, hBmp);
        BitBlt(memDC, 0, 0, w, h, screenDC, rc.left, rc.top, SRCCOPY);
        GdiFlush();

        const uint8_t* px = static_cast<const uint8_t*>(rawBits);
        // Compute tiny 64x36 grayscale hash (~2.3 KB) for instant screen-change detection
        for (int ty = 0; ty < THUMB_H; ++ty) {
            int sy = (ty * h) / THUMB_H;
            const uint8_t* row = px + static_cast<size_t>(sy) * static_cast<size_t>(w) * 4;
            for (int tx = 0; tx < THUMB_W; ++tx) {
                int sx = (tx * w) / THUMB_W;
                const uint8_t* p = row + static_cast<size_t>(sx) * 4;
                // BGRA -> luma
                uint32_t luma = (static_cast<uint32_t>(p[2]) * 77 +
                                 static_cast<uint32_t>(p[1]) * 150 +
                                 static_cast<uint32_t>(p[0]) * 29) >> 8;
                f.thumb[static_cast<size_t>(ty) * THUMB_W + tx] = static_cast<uint8_t>(luma);
            }
        }

        if (keepFullBgra) {
            size_t totalBytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
            f.bgra.resize(totalBytes);
            memcpy(f.bgra.data(), rawBits, totalBytes);
        }

        SelectObject(memDC, oldBmp);
        DeleteObject(hBmp);
        DeleteDC(memDC);
        ReleaseDC(nullptr, screenDC);

        f.capture_rc = rc;
        f.w = w;
        f.h = h;
        f.valid = true;
        return f;
    }

    static bool rectsOverlapSignificantly(const RECT& a, const RECT& b) {
        int ix0 = std::max(a.left, b.left);
        int iy0 = std::max(a.top, b.top);
        int ix1 = std::min(a.right, b.right);
        int iy1 = std::min(a.bottom, b.bottom);
        if (ix1 <= ix0 || iy1 <= iy0) return false;
        int inter = (ix1 - ix0) * (iy1 - iy0);
        int minArea = std::max(1, std::min((int)((a.right - a.left) * (a.bottom - a.top)),
                                           (int)((b.right - b.left) * (b.bottom - b.top))));
        return (inter * 2 >= minArea);
    }

    static void addScreenCandidate(std::map<std::wstring, ScreenTargetGroup>& groups,
                                   const std::wstring& rawLabel,
                                   const RECT& rc,
                                   bool fromUia,
                                   bool dblOnOpen) {
        if (rc.right <= rc.left + 2 || rc.bottom <= rc.top + 2) return;
        auto aliases = buildScreenSpokenAliases(rawLabel);
        for (const auto& phrase : aliases) {
            if (phrase.empty()) continue;
            auto& grp = groups[phrase];
            if (grp.spoken_phrase.empty()) {
                grp.spoken_phrase = phrase;
                grp.display_label = AppConfig::trim(rawLabel);
            }
            // Deduplicate overlapping hit for the same spoken phrase
            bool dup = false;
            for (auto& existing : grp.hits) {
                if (rectsOverlapSignificantly(existing.rc, rc)) {
                    if (fromUia && !existing.from_uia) {
                        existing.rc = rc;
                        existing.from_uia = true;
                        existing.double_click_on_open = dblOnOpen;
                    }
                    dup = true;
                    break;
                }
            }
            if (!dup && grp.hits.size() < 9) {
                grp.hits.push_back({ rc, AppConfig::trim(rawLabel), fromUia, dblOnOpen });
            }
        }
    }

    // Pass 1: Windows UI Automation interactive control scan (catches icon-only buttons & symbols!)
    static void scanForegroundUia(HWND fgHwnd, const RECT& clipRc, std::map<std::wstring, ScreenTargetGroup>& groups) {
        if (!fgHwnd) return;
        IUIAutomation* uia = nullptr;
        if (FAILED(CoCreateInstance(kClsidCUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&uia))) || !uia) {
            return;
        }

        IUIAutomationElement* root = nullptr;
        if (SUCCEEDED(uia->ElementFromHandle(fgHwnd, &root)) && root) {
            static const long kControlTypes[] = {
                UIA_ButtonControlTypeId, UIA_HyperlinkControlTypeId, UIA_MenuItemControlTypeId,
                UIA_TabItemControlTypeId, UIA_ListItemControlTypeId, UIA_TreeItemControlTypeId,
                UIA_CheckBoxControlTypeId, UIA_RadioButtonControlTypeId, UIA_ComboBoxControlTypeId,
                UIA_SplitButtonControlTypeId, UIA_EditControlTypeId
            };
            std::vector<IUIAutomationCondition*> typeConds;
            for (long ct : kControlTypes) {
                VARIANT v{};
                v.vt = VT_I4;
                v.lVal = ct;
                IUIAutomationCondition* c = nullptr;
                if (SUCCEEDED(uia->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &c)) && c) {
                    typeConds.push_back(c);
                }
            }

            IUIAutomationCondition* orCond = nullptr;
            if (!typeConds.empty()) {
                uia->CreateOrConditionFromNativeArray(typeConds.data(), static_cast<int>(typeConds.size()), &orCond);
                for (auto* c : typeConds) c->Release();
            }

            IUIAutomationCondition* onScreenCond = nullptr;
            VARIANT vFalse{};
            vFalse.vt = VT_BOOL;
            vFalse.boolVal = VARIANT_FALSE;
            uia->CreatePropertyCondition(UIA_IsOffscreenPropertyId, vFalse, &onScreenCond);

            IUIAutomationCondition* finalCond = nullptr;
            if (orCond && onScreenCond) {
                uia->CreateAndCondition(orCond, onScreenCond, &finalCond);
            }
            if (orCond) orCond->Release();
            if (onScreenCond) onScreenCond->Release();

            IUIAutomationElementArray* elems = nullptr;
            if (finalCond && SUCCEEDED(root->FindAll(TreeScope_Descendants, finalCond, &elems)) && elems) {
                int len = 0;
                elems->get_Length(&len);
                int cap = std::min(len, 180);
                bool explorerLike = isExplorerListWindow(fgHwnd);

                for (int i = 0; i < cap; ++i) {
                    IUIAutomationElement* el = nullptr;
                    if (FAILED(elems->GetElement(i, &el)) || !el) continue;

                    RECT br{};
                    BSTR nameBstr = nullptr;
                    CONTROLTYPEID ctId = 0;
                    if (SUCCEEDED(el->get_CurrentBoundingRectangle(&br)) &&
                        SUCCEEDED(el->get_CurrentName(&nameBstr)) && nameBstr && nameBstr[0]) {
                        el->get_CurrentControlType(&ctId);
                        int bw = static_cast<int>(br.right - br.left);
                        int bh = static_cast<int>(br.bottom - br.top);
                        if (bw >= 6 && bh >= 6 && bw <= (clipRc.right - clipRc.left) + 8 &&
                            br.right > clipRc.left && br.left < clipRc.right &&
                            br.bottom > clipRc.top && br.top < clipRc.bottom) {
                            bool dbl = explorerLike && (ctId == UIA_ListItemControlTypeId);
                            addScreenCandidate(groups, std::wstring(nameBstr), br, true, dbl);
                        }
                    }
                    if (nameBstr) SysFreeString(nameBstr);
                    el->Release();
                }
                elems->Release();
            }
            if (finalCond) finalCond->Release();
            root->Release();
        }
        uia->Release();
    }

    // Pass 2: Windows Offline OCR (Windows.Media.Ocr via combase.dll — zero extra link libs, works on Win 10 & Win 11!)
    static void scanFrameOfflineOcr(const CaptureFrame& frame,
                                    const std::atomic<bool>& cancelFlag,
                                    std::map<std::wstring, ScreenTargetGroup>& groups) {
#if QP_HAS_WINRT_OCR
        if (!frame.valid || frame.bgra.empty() || frame.w <= 8 || frame.h <= 8) return;
        static WinRtApi rt;
        if (!rt.ensureLoaded()) return;

        auto makeHRef = [&](PCWSTR str, HSTRING_HEADER& hdr, HSTRING& hstr) -> bool {
            return SUCCEEDED(rt.createStrRef(str, static_cast<UINT32>(wcslen(str)), &hdr, &hstr));
        };

        // 1. Create OcrEngine from user profile languages (100% offline)
        HSTRING_HEADER ocrClsHdr{}; HSTRING ocrCls = nullptr;
        if (!makeHRef(RuntimeClass_Windows_Media_Ocr_OcrEngine, ocrClsHdr, ocrCls)) return;

        ABI::Windows::Media::Ocr::IOcrEngineStatics* ocrStatics = nullptr;
        if (FAILED(rt.roGetFactory(ocrCls, __uuidof(ABI::Windows::Media::Ocr::IOcrEngineStatics),
                                   reinterpret_cast<void**>(&ocrStatics))) || !ocrStatics) {
            return;
        }

        UINT32 maxDim = 2600;
        ocrStatics->get_MaxImageDimension(&maxDim);
        ABI::Windows::Media::Ocr::IOcrEngine* ocrEngine = nullptr;
        HRESULT hrEng = ocrStatics->TryCreateFromUserProfileLanguages(&ocrEngine);
        ocrStatics->Release();
        if (FAILED(hrEng) || !ocrEngine) return;

        // Downscale if monitor exceeds engine max dimension (e.g. 4K displays)
        int srcW = frame.w, srcH = frame.h;
        int ocrW = srcW, ocrH = srcH;
        float scaleX = 1.0f, scaleY = 1.0f;
        const uint8_t* pixelData = frame.bgra.data();
        std::vector<uint8_t> scaledBgra;
        if (srcW > (int)maxDim || srcH > (int)maxDim) {
            float sc = std::min((float)maxDim / (float)srcW, (float)maxDim / (float)srcH);
            ocrW = std::max(16, static_cast<int>(std::floor(srcW * sc)));
            ocrH = std::max(16, static_cast<int>(std::floor(srcH * sc)));
            scaleX = (float)srcW / (float)ocrW;
            scaleY = (float)srcH / (float)ocrH;
            scaledBgra.resize(static_cast<size_t>(ocrW) * static_cast<size_t>(ocrH) * 4);
            for (int y = 0; y < ocrH; ++y) {
                int sy = std::min(srcH - 1, static_cast<int>(y * scaleY));
                const uint8_t* sRow = frame.bgra.data() + static_cast<size_t>(sy) * srcW * 4;
                uint8_t* dRow = scaledBgra.data() + static_cast<size_t>(y) * ocrW * 4;
                for (int x = 0; x < ocrW; ++x) {
                    int sx = std::min(srcW - 1, static_cast<int>(x * scaleX));
                    memcpy(dRow + x * 4, sRow + sx * 4, 4);
                }
            }
            pixelData = scaledBgra.data();
        }

        // 2. Wrap BGRA bytes in Windows.Storage.Streams.Buffer -> SoftwareBitmap
        UINT32 byteCount = static_cast<UINT32>(ocrW) * static_cast<UINT32>(ocrH) * 4u;
        HSTRING_HEADER bufClsHdr{}; HSTRING bufCls = nullptr;
        ABI::Windows::Storage::Streams::IBufferFactory* bufFactory = nullptr;
        ABI::Windows::Storage::Streams::IBuffer* iBuf = nullptr;
        if (makeHRef(RuntimeClass_Windows_Storage_Streams_Buffer, bufClsHdr, bufCls) &&
            SUCCEEDED(rt.roGetFactory(bufCls, __uuidof(ABI::Windows::Storage::Streams::IBufferFactory),
                                      reinterpret_cast<void**>(&bufFactory))) && bufFactory) {
            if (SUCCEEDED(bufFactory->Create(byteCount, &iBuf)) && iBuf) {
                iBuf->put_Length(byteCount);
                ::Windows::Storage::Streams::IBufferByteAccess* byteAccess = nullptr;
                if (SUCCEEDED(iBuf->QueryInterface(__uuidof(::Windows::Storage::Streams::IBufferByteAccess),
                                                   reinterpret_cast<void**>(&byteAccess))) && byteAccess) {
                    byte* dstPtr = nullptr;
                    if (SUCCEEDED(byteAccess->Buffer(&dstPtr)) && dstPtr) {
                        memcpy(dstPtr, pixelData, byteCount);
                    }
                    byteAccess->Release();
                }
            }
            bufFactory->Release();
        }
        scaledBgra.clear();
        scaledBgra.shrink_to_fit();

        ABI::Windows::Graphics::Imaging::ISoftwareBitmap* softBmp = nullptr;
        if (iBuf) {
            HSTRING_HEADER sbClsHdr{}; HSTRING sbCls = nullptr;
            ABI::Windows::Graphics::Imaging::ISoftwareBitmapStatics* sbStatics = nullptr;
            if (makeHRef(RuntimeClass_Windows_Graphics_Imaging_SoftwareBitmap, sbClsHdr, sbCls) &&
                SUCCEEDED(rt.roGetFactory(sbCls, __uuidof(ABI::Windows::Graphics::Imaging::ISoftwareBitmapStatics),
                                          reinterpret_cast<void**>(&sbStatics))) && sbStatics) {
                sbStatics->CreateCopyWithAlphaFromBuffer(
                    iBuf,
                    ABI::Windows::Graphics::Imaging::BitmapPixelFormat_Bgra8,
                    ocrW, ocrH,
                    ABI::Windows::Graphics::Imaging::BitmapAlphaMode_Ignore,
                    &softBmp
                );
                sbStatics->Release();
            }
            iBuf->Release();
        }

        if (!softBmp) {
            ocrEngine->Release();
            return;
        }

        // 3. Run offline RecognizeAsync and wait on background MTA thread
        ABI::Windows::Foundation::IAsyncOperation<ABI::Windows::Media::Ocr::OcrResult*>* asyncOp = nullptr;
        if (SUCCEEDED(ocrEngine->RecognizeAsync(softBmp, &asyncOp)) && asyncOp) {
            ABI::Windows::Foundation::IAsyncInfo* asyncInfo = nullptr;
            if (SUCCEEDED(asyncOp->QueryInterface(__uuidof(ABI::Windows::Foundation::IAsyncInfo),
                                                  reinterpret_cast<void**>(&asyncInfo))) && asyncInfo) {
                AsyncStatus st = AsyncStatus::Started;
                ULONGLONG startTick = GetTickCount64();
                while ((GetTickCount64() - startTick) < 2400ULL) {
                    if (cancelFlag.load(std::memory_order_relaxed)) {
                        asyncInfo->Cancel();
                        break;
                    }
                    if (FAILED(asyncInfo->get_Status(&st)) || st != AsyncStatus::Started) break;
                    Sleep(6);
                }

                if (st == AsyncStatus::Completed) {
                    ABI::Windows::Media::Ocr::IOcrResult* ocrRes = nullptr;
                    if (SUCCEEDED(asyncOp->GetResults(&ocrRes)) && ocrRes) {
                        ABI::Windows::Foundation::Collections::IVectorView<ABI::Windows::Media::Ocr::OcrLine*>* lines = nullptr;
                        if (SUCCEEDED(ocrRes->get_Lines(&lines)) && lines) {
                            UINT32 lineCount = 0;
                            lines->get_Size(&lineCount);
                            bool explorerLike = isExplorerListWindow(frame.target_hwnd);

                            for (UINT32 li = 0; li < lineCount && li < 120; ++li) {
                                ABI::Windows::Media::Ocr::IOcrLine* line = nullptr;
                                if (FAILED(lines->GetAt(li, &line)) || !line) continue;

                                ABI::Windows::Foundation::Collections::IVectorView<ABI::Windows::Media::Ocr::OcrWord*>* words = nullptr;
                                if (SUCCEEDED(line->get_Words(&words)) && words) {
                                    UINT32 wc = 0;
                                    words->get_Size(&wc);

                                    std::wstring lineText;
                                    RECT lineRect{ INT_MAX, INT_MAX, INT_MIN, INT_MIN };
                                    int validWords = 0;

                                    for (UINT32 wi = 0; wi < wc && wi < 24; ++wi) {
                                        ABI::Windows::Media::Ocr::IOcrWord* word = nullptr;
                                        if (FAILED(words->GetAt(wi, &word)) || !word) continue;

                                        HSTRING wStr = nullptr;
                                        ABI::Windows::Foundation::Rect wr{};
                                        if (SUCCEEDED(word->get_Text(&wStr)) && wStr &&
                                            SUCCEEDED(word->get_BoundingRect(&wr))) {
                                            UINT32 wLen = 0;
                                            PCWSTR rawW = rt.getStrBuf(wStr, &wLen);
                                            if (rawW && wLen > 0) {
                                                std::wstring txt(rawW, wLen);
                                                RECT screenRc{
                                                    frame.capture_rc.left + static_cast<LONG>(std::floor(wr.X * scaleX)),
                                                    frame.capture_rc.top  + static_cast<LONG>(std::floor(wr.Y * scaleY)),
                                                    frame.capture_rc.left + static_cast<LONG>(std::ceil((wr.X + wr.Width) * scaleX)),
                                                    frame.capture_rc.top  + static_cast<LONG>(std::ceil((wr.Y + wr.Height) * scaleY))
                                                };
                                                // Add individual words & symbols/signs from short UI lines (skip huge paragraph lines)
                                                if (wc <= 6) {
                                                    addScreenCandidate(groups, txt, screenRc, false, explorerLike);
                                                }
                                                if (!lineText.empty()) lineText.push_back(L' ');
                                                lineText += txt;
                                                lineRect.left   = std::min(lineRect.left,   screenRc.left);
                                                lineRect.top    = std::min(lineRect.top,    screenRc.top);
                                                lineRect.right  = std::max(lineRect.right,  screenRc.right);
                                                lineRect.bottom = std::max(lineRect.bottom, screenRc.bottom);
                                                validWords++;
                                            }
                                            rt.delStr(wStr);
                                        }
                                        word->Release();
                                    }

                                    // Also add short 2..3 word button/menu phrases (e.g., "Sign In", "Save As")
                                    if (validWords >= 2 && validWords <= 3 && lineRect.right > lineRect.left) {
                                        addScreenCandidate(groups, lineText, lineRect, false, explorerLike);
                                    }
                                    words->Release();
                                }
                                line->Release();
                            }
                            lines->Release();
                        }
                        ocrRes->Release();
                    }
                }
                asyncInfo->Release();
            }
            asyncOp->Release();
        }

        // Immediately close & release SoftwareBitmap to keep RAM minimal
        ABI::Windows::Foundation::IClosable* closable = nullptr;
        if (SUCCEEDED(softBmp->QueryInterface(__uuidof(ABI::Windows::Foundation::IClosable),
                                              reinterpret_cast<void**>(&closable))) && closable) {
            closable->Close();
            closable->Release();
        }
        softBmp->Release();
        ocrEngine->Release();
#else
        (void)frame; (void)cancelFlag; (void)groups;
#endif
    }

    // Runs Capture + Pass 1 (UIA) + Pass 2 (Offline OCR) on an MTA thread so WinRT OCR + UIA are fast and COM-safe
    static void runHybridScreenScan(HWND fgHwnd,
                                    bool ocrEnabled,
                                    const std::atomic<bool>& cancelFlag,
                                    std::vector<ScreenTargetGroup>& outGroups,
                                    std::array<uint8_t, THUMB_PIXELS>& outThumb,
                                    HWND& outScannedHwnd,
                                    std::wstring& outScannedTitle) {
        outGroups.clear();
        outScannedHwnd = fgHwnd;
        outScannedTitle.clear();

        std::thread scanThread([&]() {
#if QP_HAS_WINRT_OCR
            static WinRtApi rt;
            bool roInited = false;
            if (rt.ensureLoaded() && SUCCEEDED(rt.roInit(RO_INIT_MULTITHREADED))) roInited = true;
            else CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#else
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif

            CaptureFrame frame = captureActiveSurface(fgHwnd, ocrEnabled);
            if (frame.valid) {
                outThumb = frame.thumb;
                outScannedHwnd = frame.target_hwnd;
                outScannedTitle = frame.window_title;

                std::map<std::wstring, ScreenTargetGroup> groups;
                scanForegroundUia(fgHwnd, frame.capture_rc, groups);
                if (ocrEnabled && !cancelFlag.load(std::memory_order_relaxed)) {
                    scanFrameOfflineOcr(frame, cancelFlag, groups);
                }

                // Free BGRA immediately before sorting/ranking
                frame.bgra.clear();
                frame.bgra.shrink_to_fit();

                // Rank UIA interactive controls first, then OCR labels, cap at 110 phrases for snap SAPI accuracy
                std::vector<ScreenTargetGroup> uiaList, ocrList;
                for (auto& [k, grp] : groups) {
                    if (grp.hits.empty()) continue;
                    // Sort duplicate hits top-to-bottom, left-to-right for intuitive 1..9 numbering
                    std::sort(grp.hits.begin(), grp.hits.end(), [](const ScreenHit& a, const ScreenHit& b) {
                        if (std::abs(a.rc.top - b.rc.top) > 14) return a.rc.top < b.rc.top;
                        return a.rc.left < b.rc.left;
                    });
                    bool hasUia = false;
                    for (const auto& h : grp.hits) if (h.from_uia) { hasUia = true; break; }
                    if (hasUia) uiaList.push_back(std::move(grp));
                    else ocrList.push_back(std::move(grp));
                }

                constexpr size_t kMaxScreenPhrases = 110;
                for (auto& g : uiaList) {
                    if (outGroups.size() >= kMaxScreenPhrases) break;
                    outGroups.push_back(std::move(g));
                }
                for (auto& g : ocrList) {
                    if (outGroups.size() >= kMaxScreenPhrases) break;
                    outGroups.push_back(std::move(g));
                }
            }

#if QP_HAS_WINRT_OCR
            if (roInited && rt.roUninit) rt.roUninit();
            else CoUninitialize();
#else
            CoUninitialize();
#endif
        });
        scanThread.join();
    }

    // ==================== SYNTHETIC UNMODIFIED MOUSE CLICK ====================
    static void synthesizeMouseClick(const RECT& rc, int clickMode) {
        // clickMode: 0 = left click, 1 = double click, 2 = right click
        int cx = (rc.left + rc.right) / 2;
        int cy = (rc.top + rc.bottom) / 2;
        SetCursorPos(cx, cy);
        Sleep(12);

        if (clickMode == 2) {
            INPUT in[2]{};
            in[0].type = INPUT_MOUSE; in[0].mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
            in[1].type = INPUT_MOUSE; in[1].mi.dwFlags = MOUSEEVENTF_RIGHTUP;
            SendInput(2, in, sizeof(INPUT));
        } else if (clickMode == 1) {
            INPUT in[4]{};
            in[0].type = INPUT_MOUSE; in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            in[1].type = INPUT_MOUSE; in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
            in[2].type = INPUT_MOUSE; in[2].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            in[3].type = INPUT_MOUSE; in[3].mi.dwFlags = MOUSEEVENTF_LEFTUP;
            SendInput(4, in, sizeof(INPUT));
        } else {
            INPUT in[2]{};
            in[0].type = INPUT_MOUSE; in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
            in[1].type = INPUT_MOUSE; in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
            SendInput(2, in, sizeof(INPUT));
        }
    }

    // ==================== APP & FILE INDEXING (SPEAKABLE CATALOGS) ====================
    void rebuildAppAndFileCatalogs() {
        std::vector<IndexedEntry> apps;
        std::vector<IndexedEntry> files;
        std::set<std::wstring> seenApps, seenFiles;

        auto addApp = [&](const std::wstring& rawName, const std::wstring& action, int64_t score) {
            std::wstring sp = sanitizeFileOrAppName(rawName, true);
            if (sp.size() < 2 || !seenApps.insert(sp).second) return;
            apps.push_back({ sp, rawName, action, false, score });
        };

        // 1. Built-in Windows apps & user Quick-Dock / Custom Commands
        addApp(L"Notepad",      L"notepad.exe", 100);
        addApp(L"Calculator",   L"calc.exe",    100);
        addApp(L"Terminal",     L"wt.exe",      100);
        addApp(L"Task Manager", L"taskmgr.exe", 100);
        addApp(L"Explorer",     L"explorer.exe",100);
        addApp(L"Paint",        L"mspaint.exe", 100);

        if (cfg_) {
            for (const auto& d : cfg_->dock_items) {
                addApp(d.label, d.action, 500);
            }
            for (const auto& c : cfg_->custom_commands) {
                addApp(c.name, c.command, 450);
            }
        }

        // 2. Installed Start Menu apps (.lnk)
        std::vector<std::filesystem::path> startDirs;
        wchar_t envBuf[MAX_PATH]{};
        if (GetEnvironmentVariableW(L"ProgramData", envBuf, MAX_PATH)) {
            startDirs.push_back(std::filesystem::path(envBuf) / L"Microsoft\\Windows\\Start Menu\\Programs");
        }
        if (GetEnvironmentVariableW(L"APPDATA", envBuf, MAX_PATH)) {
            startDirs.push_back(std::filesystem::path(envBuf) / L"Microsoft\\Windows\\Start Menu\\Programs");
        }
        for (const auto& dir : startDirs) {
            std::error_code ec;
            if (!std::filesystem::exists(dir, ec)) continue;
            for (auto it = std::filesystem::recursive_directory_iterator(dir, std::filesystem::directory_options::skip_permission_denied, ec);
                 !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
                if (apps.size() >= 180) break;
                if (!it->is_regular_file(ec)) continue;
                auto p = it->path();
                if (toLowerW(p.extension().wstring()) != L".lnk") continue;
                std::wstring stem = p.stem().wstring();
                std::wstring lowStem = toLowerW(stem);
                if (lowStem.find(L"uninstall") != std::wstring::npos ||
                    lowStem.find(L"readme") != std::wstring::npos ||
                    lowStem.find(L"help") != std::wstring::npos ||
                    lowStem.find(L"manual") != std::wstring::npos) continue;
                addApp(stem, p.wstring(), 50);
            }
        }

        // 3. Indexed files/folders from config->search_folders (ONLY matched via "open file <name>"!)
        if (cfg_) {
            std::vector<IndexedEntry> rawFiles;
            for (const auto& folder : cfg_->search_folders) {
                std::error_code ec;
                std::filesystem::path root(folder);
                if (!std::filesystem::exists(root, ec)) continue;

                auto scanDir = [&](const std::filesystem::path& cur, int depth, auto& selfRef) -> void {
                    if (depth > 2 || rawFiles.size() >= 800) return;
                    std::error_code iec;
                    for (const auto& entry : std::filesystem::directory_iterator(cur, std::filesystem::directory_options::skip_permission_denied, iec)) {
                        if (rawFiles.size() >= 800) break;
                        auto ep = entry.path();
                        std::wstring fname = ep.filename().wstring();
                        if (fname.empty() || fname[0] == L'.') continue;
                        bool isDir = entry.is_directory(iec);
                        std::wstring sp = sanitizeFileOrAppName(fname, !isDir);
                        if (sp.size() >= 2) {
                            auto ft = entry.last_write_time(iec);
                            int64_t ts = iec ? 0 : static_cast<int64_t>(ft.time_since_epoch().count());
                            rawFiles.push_back({ sp, fname, ep.wstring(), isDir, ts });
                        }
                        if (isDir && depth < 2) {
                            selfRef(ep, depth + 1, selfRef);
                        }
                    }
                };
                scanDir(root, 0, scanDir);
            }
            // Prioritize most recently modified files/folders and cap at 220 for crisp SAPI recognition
            std::sort(rawFiles.begin(), rawFiles.end(), [](const IndexedEntry& a, const IndexedEntry& b) {
                return a.sort_key > b.sort_key;
            });
            for (auto& rf : rawFiles) {
                if (files.size() >= 220) break;
                if (seenFiles.insert(rf.spoken).second) {
                    files.push_back(std::move(rf));
                }
            }
        }

        std::lock_guard<std::mutex> lk(catalog_mtx_);
        app_catalog_ = std::move(apps);
        file_catalog_ = std::move(files);
    }

    // ==================== SAPI 5.4 WORKER THREAD (3 SEPARATE GRAMMARS) ====================
    static constexpr ULONG kGramCoreApps = 1;
    static constexpr ULONG kGramFiles    = 2;
    static constexpr ULONG kGramScreen   = 3;

    static constexpr int kCmdBeginHold = 1;
    static constexpr int kCmdEndHold   = 2;
    static constexpr int kCmdReload    = 3;

    static bool addPhraseToRule(ISpRecoGrammar* gram, SPSTATEHANDLE hRule,
                                const std::wstring& phrase, ActionKind kind, uint32_t idx) {
        if (!gram || !hRule || phrase.empty()) return false;
        SPPROPERTYINFO prop{};
        prop.pszName = L"a";
        prop.ulId = packPropId(kind, idx);
        prop.vValue.vt = VT_I4;
        prop.vValue.lVal = static_cast<LONG>(idx);
        return SUCCEEDED(gram->AddWordTransition(hRule, nullptr, phrase.c_str(), L" ", SPWT_LEXICAL, 1.0f, &prop));
    }

    bool initSapiOnWorker(ISpRecognizer*& outReco,
                          ISpRecoContext*& outCtx,
                          ISpRecoGrammar*& outGramCore,
                          ISpRecoGrammar*& outGramFiles,
                          ISpRecoGrammar*& outGramScreen,
                          LANGID& outLangId,
                          HANDLE& outSapiEvent,
                          std::wstring& outErr) {
        outErr.clear();
        HRESULT hr = CoCreateInstance(kClsidSpInprocRecognizer, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&outReco));
        if (FAILED(hr) || !outReco) {
            outErr = L"SAPI recognizer unavailable.";
            return false;
        }

        // Bind default speech recognizer engine (with fallback to first enumerated token for Windows 11)
        outLangId = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
        {
            ISpObjectTokenCategory* recCat = nullptr;
            if (SUCCEEDED(CoCreateInstance(kClsidSpObjectTokenCategory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&recCat))) && recCat) {
                if (SUCCEEDED(recCat->SetId(SPCAT_RECOGNIZERS, FALSE))) {
                    ISpObjectToken* recTok = nullptr;
                    LPWSTR defId = nullptr;
                    if (SUCCEEDED(recCat->GetDefaultTokenId(&defId)) && defId) {
                        if (SUCCEEDED(CoCreateInstance(kClsidSpObjectToken, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&recTok))) && recTok) {
                            if (FAILED(recTok->SetId(nullptr, defId, FALSE))) { recTok->Release(); recTok = nullptr; }
                        }
                        CoTaskMemFree(defId);
                    }
                    if (!recTok) {
                        IEnumSpObjectTokens* en = nullptr;
                        if (SUCCEEDED(recCat->EnumTokens(nullptr, nullptr, &en)) && en) {
                            ULONG fetched = 0;
                            en->Next(1, &recTok, &fetched);
                            en->Release();
                        }
                    }
                    if (recTok) {
                        outReco->SetRecognizer(recTok);
                        ISpDataKey* attrs = nullptr;
                        if (SUCCEEDED(recTok->OpenKey(L"Attributes", &attrs)) && attrs) {
                            LPWSTR langHex = nullptr;
                            if (SUCCEEDED(attrs->GetStringValue(L"Language", &langHex)) && langHex) {
                                unsigned int lid = 0;
                                if (swscanf_s(langHex, L"%x", &lid) == 1 && lid > 0) {
                                    outLangId = static_cast<LANGID>(lid);
                                }
                                CoTaskMemFree(langHex);
                            }
                            attrs->Release();
                        }
                        recTok->Release();
                    }
                }
                recCat->Release();
            }
        }

        // Bind default microphone audio input token
        {
            ISpObjectTokenCategory* audCat = nullptr;
            if (SUCCEEDED(CoCreateInstance(kClsidSpObjectTokenCategory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&audCat))) && audCat) {
                if (SUCCEEDED(audCat->SetId(SPCAT_AUDIOIN, FALSE))) {
                    LPWSTR audId = nullptr;
                    if (SUCCEEDED(audCat->GetDefaultTokenId(&audId)) && audId) {
                        ISpObjectToken* audTok = nullptr;
                        if (SUCCEEDED(CoCreateInstance(kClsidSpObjectToken, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&audTok))) && audTok) {
                            if (SUCCEEDED(audTok->SetId(nullptr, audId, FALSE))) {
                                outReco->SetInput(audTok, TRUE);
                            }
                            audTok->Release();
                        }
                        CoTaskMemFree(audId);
                    }
                }
                audCat->Release();
            }
        }

        // Keep recognizer inactive until user actually holds Ctrl
        outReco->SetRecoState(SPRST_INACTIVE);

        hr = outReco->CreateRecoContext(&outCtx);
        if (FAILED(hr) || !outCtx) {
            outErr = L"No Windows Speech Recognizer pack installed.";
            return false;
        }

        const ULONGLONG interest = SPFEI(SPEI_RECOGNITION);
        outCtx->SetInterest(interest, interest);
        outCtx->SetNotifyWin32Event();
        outSapiEvent = outCtx->GetNotifyEventHandle();

        if (FAILED(outCtx->CreateGrammar(kGramCoreApps, &outGramCore)) ||
            FAILED(outCtx->CreateGrammar(kGramFiles, &outGramFiles)) ||
            FAILED(outCtx->CreateGrammar(kGramScreen, &outGramScreen))) {
            outErr = L"Failed to create SAPI grammars.";
            return false;
        }

        outGramCore->ResetGrammar(outLangId);
        outGramFiles->ResetGrammar(outLangId);
        outGramScreen->ResetGrammar(outLangId);
        return true;
    }

    void buildStaticCoreAndAppsGrammar(ISpRecoGrammar* gram) {
        if (!gram) return;
        SPSTATEHANDLE hCore = nullptr;
        if (SUCCEEDED(gram->GetRule(L"core", 1, SPRAF_TopLevel | SPRAF_Active | SPRAF_Dynamic, TRUE, &hCore)) && hCore) {
            gram->ClearRule(hCore);
            struct CoreDef { const wchar_t* phrase; uint32_t id; };
            static const CoreDef kCore[] = {
                { L"open palette",               1 },
                { L"show palette",               1 },
                { L"close palette",              2 },
                { L"hide palette",               2 },
                { L"open clipboard",             3 },
                { L"show clipboard",             3 },
                { L"open file search",           4 },
                { L"find files",                 4 },
                { L"ask ai",                     5 },
                { L"open ai",                    5 },
                { L"open settings",              6 },
                { L"lock computer",              7 },
                { L"sleep computer",             8 },
                { L"hibernate computer",         9 },
                { L"refresh index",             10 },
                { L"power plan balanced",       11 },
                { L"power plan high performance",12 },
                { L"power plan power saver",    13 }
            };
            for (const auto& c : kCore) {
                addPhraseToRule(gram, hCore, c.phrase, ActionKind::CoreCmd, c.id);
            }
        }

        SPSTATEHANDLE hApps = nullptr;
        if (SUCCEEDED(gram->GetRule(L"apps", 2, SPRAF_TopLevel | SPRAF_Active | SPRAF_Dynamic, TRUE, &hApps)) && hApps) {
            gram->ClearRule(hApps);
            std::lock_guard<std::mutex> lk(catalog_mtx_);
            for (uint32_t i = 0; i < static_cast<uint32_t>(app_catalog_.size()); ++i) {
                const auto& a = app_catalog_[i];
                addPhraseToRule(gram, hApps, L"open " + a.spoken, ActionKind::AppLaunch, i);
                addPhraseToRule(gram, hApps, L"launch " + a.spoken, ActionKind::AppLaunch, i);
            }
        }

        gram->Commit(0);
        gram->SetRuleState(nullptr, nullptr, SPRS_ACTIVE);
    }

    // Files grammar: STRICTLY ONLY "open file <name>" (never triggers on bare words or plain "open <name>")
    void buildStaticFilesGrammar(ISpRecoGrammar* gram) {
        if (!gram) return;
        SPSTATEHANDLE hFiles = nullptr;
        if (SUCCEEDED(gram->GetRule(L"files", 3, SPRAF_TopLevel | SPRAF_Active | SPRAF_Dynamic, TRUE, &hFiles)) && hFiles) {
            gram->ClearRule(hFiles);
            std::lock_guard<std::mutex> lk(catalog_mtx_);
            for (uint32_t i = 0; i < static_cast<uint32_t>(file_catalog_.size()); ++i) {
                addPhraseToRule(gram, hFiles, L"open file " + file_catalog_[i].spoken, ActionKind::FileLaunch, i);
            }
        }
        gram->Commit(0);
        gram->SetRuleState(nullptr, nullptr, SPRS_ACTIVE);
    }

    void updateDynamicScreenGrammar(ISpRecoGrammar* gram,
                                    const std::vector<ScreenTargetGroup>& groups,
                                    bool bareClickEnabled,
                                    bool disambigActive) {
        if (!gram) return;
        SPSTATEHANDLE hScreen = nullptr;
        if (SUCCEEDED(gram->GetRule(L"screen", 4, SPRAF_TopLevel | SPRAF_Active | SPRAF_Dynamic, TRUE, &hScreen)) && hScreen) {
            gram->ClearRule(hScreen);

            if (disambigActive) {
                static const wchar_t* kNums[9] = {
                    L"one", L"two", L"three", L"four", L"five", L"six", L"seven", L"eight", L"nine"
                };
                for (uint32_t i = 0; i < 9; ++i) {
                    addPhraseToRule(gram, hScreen, kNums[i], ActionKind::DisambigChoice, i);
                    addPhraseToRule(gram, hScreen, std::wstring(L"click ") + kNums[i], ActionKind::DisambigChoice, i);
                }
                addPhraseToRule(gram, hScreen, L"cancel", ActionKind::DisambigCancel, 0);
            } else {
                for (uint32_t i = 0; i < static_cast<uint32_t>(groups.size()); ++i) {
                    const std::wstring& sp = groups[i].spoken_phrase;
                    if (sp.empty()) continue;
                    // Bare-word clicking works IMMEDIATELY as soon as Ctrl is held!
                    if (bareClickEnabled) {
                        addPhraseToRule(gram, hScreen, sp, ActionKind::ScreenClick, i);
                    }
                    addPhraseToRule(gram, hScreen, L"click " + sp, ActionKind::ScreenClick, i);
                    addPhraseToRule(gram, hScreen, L"open " + sp, ActionKind::ScreenOpen, i);
                    addPhraseToRule(gram, hScreen, L"double click " + sp, ActionKind::ScreenDoubleClick, i);
                    addPhraseToRule(gram, hScreen, L"right click " + sp, ActionKind::ScreenRightClick, i);
                }
            }
        }
        gram->Commit(0);
        gram->SetRuleState(nullptr, nullptr, SPRS_ACTIVE);
    }

    void clearDynamicScreenGrammar(ISpRecoGrammar* gram) {
        if (!gram) return;
        SPSTATEHANDLE hScreen = nullptr;
        if (SUCCEEDED(gram->GetRule(L"screen", 4, SPRAF_TopLevel | SPRAF_Active | SPRAF_Dynamic, FALSE, &hScreen)) && hScreen) {
            gram->ClearRule(hScreen);
            gram->Commit(0);
        }
    }

    void executeHitClick(const ScreenHit& hit, ActionKind kind) {
        int clickMode = 0;
        if (kind == ActionKind::ScreenRightClick) clickMode = 2;
        else if (kind == ActionKind::ScreenDoubleClick) clickMode = 1;
        else if (kind == ActionKind::ScreenOpen && hit.double_click_on_open) clickMode = 1;
        synthesizeMouseClick(hit.rc, clickMode);
    }

    void workerLoop() {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

        ISpRecognizer* reco = nullptr;
        ISpRecoContext* ctx = nullptr;
        ISpRecoGrammar* gramCore = nullptr;
        ISpRecoGrammar* gramFiles = nullptr;
        ISpRecoGrammar* gramScreen = nullptr;
        LANGID langId = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
        HANDLE hSapiEvt = nullptr;
        std::wstring initErr;

        bool sapiOk = initSapiOnWorker(reco, ctx, gramCore, gramFiles, gramScreen, langId, hSapiEvt, initErr);
        if (sapiOk) {
            rebuildAppAndFileCatalogs();
            buildStaticCoreAndAppsGrammar(gramCore);
            buildStaticFilesGrammar(gramFiles);
        }
        {
            std::lock_guard<std::mutex> lk(state_mtx_);
            sapi_ready_ = sapiOk;
            sapi_error_ = initErr;
        }

        bool sessionActive = false;
        std::vector<ScreenTargetGroup> curScreenGroups;
        std::array<uint8_t, THUMB_PIXELS> lastThumb{};
        HWND lastScannedHwnd = nullptr;
        std::wstring lastScannedTitle;

        // Disambiguation state (when 2+ identical targets exist on screen)
        bool disambigActive = false;
        ActionKind disambigKind = ActionKind::ScreenClick;
        std::vector<ScreenHit> disambigHits;

        // Event-driven settle & auto re-OCR watcher while Ctrl remains held
        bool watchScreenRefresh = false;
        bool sawChangeWaitingSettle = false;
        ULONGLONG watchStartTick = 0;
        ULONGLONG lastPollTick = 0;
        ULONGLONG changeDetectedTick = 0;
        std::array<uint8_t, THUMB_PIXELS> settleThumb{};

        auto performScreenScanAndCommit = [&](const wchar_t* pillPrefix) {
            if (!cfg_ || !sapiOk) return;
            overlay_.postPill(host_hwnd_, ui_msg_, pillPrefix, true, false);
            HWND fg = GetForegroundWindow();
            runHybridScreenScan(fg, cfg_->voice_ocr_enabled, cancel_scan_flag_,
                                curScreenGroups, lastThumb, lastScannedHwnd, lastScannedTitle);
            if (!hold_active_.load(std::memory_order_relaxed)) {
                curScreenGroups.clear();
                return;
            }
            disambigActive = false;
            disambigHits.clear();
            overlay_.postBadges(host_hwnd_, ui_msg_, {}, false);
            updateDynamicScreenGrammar(gramScreen, curScreenGroups, cfg_->voice_bare_click, false);
            std::wstring readyMsg = curScreenGroups.empty()
                ? L"Listening..."
                : (L"Listening (" + std::to_wstring(curScreenGroups.size()) + L" targets)");
            overlay_.postPill(host_hwnd_, ui_msg_, readyMsg, true, true);
        };

        while (true) {
            HANDLE waits[3];
            DWORD nWaits = 0;
            waits[nWaits++] = h_stop_evt_;
            waits[nWaits++] = h_cmd_evt_;
            if (sapiOk && hSapiEvt) waits[nWaits++] = hSapiEvt;

            DWORD waitMs = (sessionActive && watchScreenRefresh) ? 140 : INFINITE;
            DWORD wr = WaitForMultipleObjects(nWaits, waits, FALSE, waitMs);
            if (wr == WAIT_OBJECT_0) break; // Shutdown

            // 1. Handle host control commands (BeginHold / EndHold / Reload)
            if (wr == WAIT_OBJECT_0 + 1) {
                int cmd = 0;
                {
                    std::lock_guard<std::mutex> lk(cmd_mtx_);
                    cmd = pending_cmd_;
                    pending_cmd_ = 0;
                    ResetEvent(h_cmd_evt_);
                }
                if (cmd == kCmdReload && sapiOk) {
                    rebuildAppAndFileCatalogs();
                    buildStaticCoreAndAppsGrammar(gramCore);
                    buildStaticFilesGrammar(gramFiles);
                } else if (cmd == kCmdBeginHold) {
                    if (!sapiOk) {
                        overlay_.postPill(host_hwnd_, ui_msg_, initErr.empty() ? L"Voice unavailable" : initErr, true, false);
                        continue;
                    }
                    sessionActive = true;
                    watchScreenRefresh = false;
                    sawChangeWaitingSettle = false;
                    disambigActive = false;
                    disambigHits.clear();
                    cancel_scan_flag_.store(false, std::memory_order_relaxed);

                    // Start SAPI recognizer immediately so voice commands are active with zero dead time
                    reco->SetRecoState(SPRST_ACTIVE);

                    // Scan foreground window (Hybrid UIA + Offline OCR) & hot-commit dynamic Screen grammar
                    performScreenScanAndCommit(L"Scanning screen...");
                } else if (cmd == kCmdEndHold) {
                    sessionActive = false;
                    watchScreenRefresh = false;
                    sawChangeWaitingSettle = false;
                    disambigActive = false;
                    disambigHits.clear();
                    cancel_scan_flag_.store(true, std::memory_order_relaxed);

                    if (sapiOk && reco) {
                        reco->SetRecoState(SPRST_INACTIVE);
                        clearDynamicScreenGrammar(gramScreen);
                    }
                    curScreenGroups.clear();
                    curScreenGroups.shrink_to_fit();
                    overlay_.postBadges(host_hwnd_, ui_msg_, {}, false);
                    overlay_.postPill(host_hwnd_, ui_msg_, L"", false, false);
                }
            }

            // 2. Handle SAPI speech recognition events while Ctrl is held
            if (sapiOk && hSapiEvt && (wr == WAIT_OBJECT_0 + 2 || sessionActive)) {
                SPEVENT ev{};
                while (ctx && ctx->GetEvents(1, &ev, nullptr) == S_OK) {
                    if (ev.eEventId == SPEI_RECOGNITION && ev.lParam && sessionActive && hold_active_.load(std::memory_order_relaxed)) {
                        ISpRecoResult* res = reinterpret_cast<ISpRecoResult*>(ev.lParam);
                        SPPHRASE* phrase = nullptr;
                        if (SUCCEEDED(res->GetPhrase(&phrase)) && phrase) {
                            float conf = phrase->Rule.SREngineConfidence;
                            float minConf = cfg_ ? std::clamp(cfg_->voice_min_confidence, 30, 95) / 100.0f : 0.62f;

                            if (phrase->pProperties) {
                                uint32_t propId = phrase->pProperties->ulId;
                                ActionKind kind = unpackKind(propId);
                                uint32_t idx = unpackIndex(propId);

                                // Extra confidence guard for destructive power actions
                                float reqConf = minConf;
                                if (kind == ActionKind::CoreCmd && (idx == 7 || idx == 8 || idx == 9)) {
                                    reqConf = std::max(reqConf, 0.80f);
                                }

                                if (conf >= reqConf || phrase->Rule.Confidence == SP_HIGH_CONFIDENCE) {
                                    bool didScreenAction = false;

                                    if (kind == ActionKind::DisambigCancel && disambigActive) {
                                        disambigActive = false;
                                        disambigHits.clear();
                                        overlay_.postBadges(host_hwnd_, ui_msg_, {}, false);
                                        updateDynamicScreenGrammar(gramScreen, curScreenGroups, cfg_->voice_bare_click, false);
                                        overlay_.postPill(host_hwnd_, ui_msg_, L"Listening...", true, true);
                                    } else if (kind == ActionKind::DisambigChoice && disambigActive && idx < disambigHits.size()) {
                                        ScreenHit chosen = disambigHits[idx];
                                        ActionKind chosenKind = disambigKind;
                                        disambigActive = false;
                                        disambigHits.clear();
                                        overlay_.postBadges(host_hwnd_, ui_msg_, {}, false);
                                        updateDynamicScreenGrammar(gramScreen, curScreenGroups, cfg_->voice_bare_click, false);

                                        executeHitClick(chosen, chosenKind);
                                        overlay_.postPill(host_hwnd_, ui_msg_, L"Clicked: " + chosen.display_label, true, false);
                                        didScreenAction = true;
                                    } else if ((kind == ActionKind::ScreenClick || kind == ActionKind::ScreenOpen ||
                                                kind == ActionKind::ScreenDoubleClick || kind == ActionKind::ScreenRightClick) &&
                                               idx < curScreenGroups.size()) {
                                        const auto& grp = curScreenGroups[idx];
                                        if (grp.hits.size() == 1 || (cfg_ && !cfg_->voice_show_badges)) {
                                            // Single match (or badges disabled -> pick nearest to cursor)
                                            size_t bestIdx = 0;
                                            if (grp.hits.size() > 1) {
                                                POINT mp{};
                                                GetCursorPos(&mp);
                                                double bestD = 1e18;
                                                for (size_t hi = 0; hi < grp.hits.size(); ++hi) {
                                                    double dx = ((grp.hits[hi].rc.left + grp.hits[hi].rc.right) * 0.5) - mp.x;
                                                    double dy = ((grp.hits[hi].rc.top + grp.hits[hi].rc.bottom) * 0.5) - mp.y;
                                                    double d = dx * dx + dy * dy;
                                                    if (d < bestD) { bestD = d; bestIdx = hi; }
                                                }
                                            }
                                            executeHitClick(grp.hits[bestIdx], kind);
                                            overlay_.postPill(host_hwnd_, ui_msg_, L"Clicked: " + grp.display_label, true, false);
                                            didScreenAction = true;
                                        } else if (grp.hits.size() > 1) {
                                            // Show crisp numbered badges 1..9 & switch dynamic grammar to number selection!
                                            disambigActive = true;
                                            disambigKind = kind;
                                            disambigHits = grp.hits;
                                            overlay_.postBadges(host_hwnd_, ui_msg_, disambigHits, true);
                                            updateDynamicScreenGrammar(gramScreen, curScreenGroups, false, true);
                                            overlay_.postPill(host_hwnd_, ui_msg_,
                                                L"Say 1-" + std::to_wstring(std::min<size_t>(disambigHits.size(), 9)) +
                                                L" for \"" + grp.display_label + L"\"", true, true);
                                        }
                                    } else if (kind == ActionKind::CoreCmd) {
                                        overlay_.postPill(host_hwnd_, ui_msg_, L"Command executed", true, false);
                                        if (host_hwnd_) PostMessageW(host_hwnd_, exec_msg_, static_cast<WPARAM>(ActionKind::CoreCmd), static_cast<LPARAM>(idx));
                                        didScreenAction = (idx != 7 && idx != 8 && idx != 9);
                                    } else if (kind == ActionKind::AppLaunch) {
                                        std::wstring disp, act;
                                        {
                                            std::lock_guard<std::mutex> lk(catalog_mtx_);
                                            if (idx < app_catalog_.size()) {
                                                disp = app_catalog_[idx].display;
                                                act = app_catalog_[idx].path_or_action;
                                            }
                                        }
                                        if (!act.empty()) {
                                            overlay_.postPill(host_hwnd_, ui_msg_, L"Opening: " + disp, true, false);
                                            ShellUtils::launchActionString(act);
                                            didScreenAction = true;
                                        }
                                    } else if (kind == ActionKind::FileLaunch) {
                                        std::wstring disp, path;
                                        {
                                            std::lock_guard<std::mutex> lk(catalog_mtx_);
                                            if (idx < file_catalog_.size()) {
                                                disp = file_catalog_[idx].display;
                                                path = file_catalog_[idx].path_or_action;
                                            }
                                        }
                                        if (!path.empty()) {
                                            overlay_.postPill(host_hwnd_, ui_msg_, L"Opening file: " + disp, true, false);
                                            ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                                            didScreenAction = true;
                                        }
                                    }

                                    // If user is STILL holding Ctrl after the action, watch for screen/window refresh -> auto re-OCR!
                                    if (didScreenAction && hold_active_.load(std::memory_order_relaxed)) {
                                        watchScreenRefresh = true;
                                        sawChangeWaitingSettle = false;
                                        watchStartTick = GetTickCount64();
                                        lastPollTick = watchStartTick;
                                    }
                                }
                            }
                            CoTaskMemFree(phrase);
                        }
                    }
                    if (ev.elParamType == SPET_LPARAM_IS_OBJECT && ev.lParam) {
                        reinterpret_cast<IUnknown*>(ev.lParam)->Release();
                    }
                }
            }

            // 3. Event-driven post-action screen refresh watcher -> automatic re-OCR without releasing Ctrl!
            if (sessionActive && watchScreenRefresh && !disambigActive && hold_active_.load(std::memory_order_relaxed)) {
                ULONGLONG now = GetTickCount64();
                if ((now - watchStartTick) > 3500ULL) {
                    // Timeout watching; screen didn't change further -> stay ready & listening
                    watchScreenRefresh = false;
                    sawChangeWaitingSettle = false;
                    overlay_.postPill(host_hwnd_, ui_msg_,
                        L"Listening (" + std::to_wstring(curScreenGroups.size()) + L" targets)", true, true);
                } else if ((now - watchStartTick) >= 240ULL && (now - lastPollTick) >= 150ULL) {
                    lastPollTick = now;
                    HWND curFg = GetForegroundWindow();
                    CaptureFrame probe = captureActiveSurface(curFg, false); // Tiny ~2KB thumbnail only!
                    if (probe.valid) {
                        bool winChanged = (probe.target_hwnd != lastScannedHwnd || probe.window_title != lastScannedTitle);
                        float diffFromPrev = computeThumbDiff(probe.thumb, lastThumb);

                        if (!sawChangeWaitingSettle) {
                            if (winChanged || diffFromPrev >= 4.5f) {
                                sawChangeWaitingSettle = true;
                                changeDetectedTick = now;
                                settleThumb = probe.thumb;
                                overlay_.postPill(host_hwnd_, ui_msg_, L"Screen changed...", true, false);
                            }
                        } else {
                            float settleDiff = computeThumbDiff(probe.thumb, settleThumb);
                            if (settleDiff >= 2.2f) {
                                // Still animating/loading; update settle snapshot
                                settleThumb = probe.thumb;
                                changeDetectedTick = now;
                            } else if ((now - changeDetectedTick) >= 140ULL) {
                                // Screen settled -> run ONE fresh Hybrid UIA + Offline OCR scan & hot-swap Grammar 3!
                                watchScreenRefresh = false;
                                sawChangeWaitingSettle = false;
                                performScreenScanAndCommit(L"Re-scanning screen...");
                            }
                        }
                    }
                }
            }
        }

        if (reco) reco->SetRecoState(SPRST_INACTIVE);
        if (gramScreen) gramScreen->Release();
        if (gramFiles) gramFiles->Release();
        if (gramCore) gramCore->Release();
        if (ctx) ctx->Release();
        if (reco) reco->Release();
        CoUninitialize();
    }

    AppConfig* cfg_ = nullptr;
    HWND host_hwnd_ = nullptr;
    UINT ui_msg_ = 0;
    UINT exec_msg_ = 0;
    HostCallbacks cbs_;
    VoiceOverlay overlay_;

    HANDLE h_stop_evt_ = nullptr;
    HANDLE h_cmd_evt_ = nullptr;
    std::thread worker_;
    std::mutex cmd_mtx_;
    int pending_cmd_ = 0;

    std::mutex catalog_mtx_;
    std::vector<IndexedEntry> app_catalog_;
    std::vector<IndexedEntry> file_catalog_;

    std::mutex state_mtx_;
    bool sapi_ready_ = false;
    std::wstring sapi_error_;

    std::atomic<bool> hold_active_{ false };
    std::atomic<bool> cancel_scan_flag_{ false };

public:
    ~VoiceCommandEngine() {
        shutdown();
    }

    void init(HINSTANCE hInst, HWND hostHwnd, AppConfig* cfg, UINT uiOverlayMsg, UINT execCoreMsg, HostCallbacks cbs) {
        cfg_ = cfg;
        host_hwnd_ = hostHwnd;
        ui_msg_ = uiOverlayMsg;
        exec_msg_ = execCoreMsg;
        cbs_ = std::move(cbs);

        overlay_.create(hInst, cfg_);
        h_stop_evt_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        h_cmd_evt_  = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        worker_ = std::thread([this]() { workerLoop(); });
    }

    void shutdown() {
        hold_active_.store(false, std::memory_order_relaxed);
        cancel_scan_flag_.store(true, std::memory_order_relaxed);
        if (h_stop_evt_) SetEvent(h_stop_evt_);
        if (worker_.joinable()) worker_.join();
        if (h_stop_evt_) { CloseHandle(h_stop_evt_); h_stop_evt_ = nullptr; }
        if (h_cmd_evt_) { CloseHandle(h_cmd_evt_); h_cmd_evt_ = nullptr; }
        overlay_.destroy();
    }

    void onConfigReload() {
        if (!h_cmd_evt_) return;
        std::lock_guard<std::mutex> lk(cmd_mtx_);
        pending_cmd_ = kCmdReload;
        SetEvent(h_cmd_evt_);
    }

    void beginHoldSession() {
        if (!cfg_ || !cfg_->voice_enabled || !h_cmd_evt_) return;
        hold_active_.store(true, std::memory_order_relaxed);
        cancel_scan_flag_.store(false, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lk(cmd_mtx_);
        pending_cmd_ = kCmdBeginHold;
        SetEvent(h_cmd_evt_);
    }

    void endHoldSession() {
        if (!h_cmd_evt_) return;
        hold_active_.store(false, std::memory_order_relaxed);
        cancel_scan_flag_.store(true, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lk(cmd_mtx_);
        pending_cmd_ = kCmdEndHold;
        SetEvent(h_cmd_evt_);
    }

    void handleOverlayUiMessage(WPARAM wp) {
        overlay_.handleUiPaintMsg(wp);
    }

    void handleCoreCommandOnUiThread(uint32_t coreId) {
        switch (coreId) {
        case 1: if (cbs_.open_palette) cbs_.open_palette(); break;
        case 2: if (cbs_.close_palette) cbs_.close_palette(); break;
        case 3: if (cbs_.open_clipboard) cbs_.open_clipboard(); break;
        case 4: if (cbs_.open_files) cbs_.open_files(); break;
        case 5: if (cbs_.open_ai) cbs_.open_ai(); break;
        case 6: if (cbs_.open_settings) cbs_.open_settings(); break;
        case 7: LockWorkStation(); break;
        case 8: {
            using FnSuspend = BOOLEAN(WINAPI*)(BOOLEAN, BOOLEAN, BOOLEAN);
            if (HMODULE mod = LoadLibraryW(L"powrprof.dll")) {
                if (auto fn = reinterpret_cast<FnSuspend>(GetProcAddress(mod, "SetSuspendState"))) {
                    fn(FALSE, FALSE, FALSE);
                }
            }
            break;
        }
        case 9: {
            using FnSuspend = BOOLEAN(WINAPI*)(BOOLEAN, BOOLEAN, BOOLEAN);
            bool ok = false;
            if (HMODULE mod = LoadLibraryW(L"powrprof.dll")) {
                if (auto fn = reinterpret_cast<FnSuspend>(GetProcAddress(mod, "SetSuspendState"))) {
                    ok = fn(TRUE, FALSE, FALSE) != FALSE;
                }
            }
            if (!ok) ShellExecuteW(nullptr, L"open", L"shutdown.exe", L"/h", nullptr, SW_HIDE);
            break;
        }
        case 10: if (cbs_.refresh_index) cbs_.refresh_index(); break;
        case 11: if (cbs_.set_power_plan) cbs_.set_power_plan(L"balanced"); break;
        case 12: if (cbs_.set_power_plan) cbs_.set_power_plan(L"high"); break;
        case 13: if (cbs_.set_power_plan) cbs_.set_power_plan(L"saver"); break;
        default: break;
        }
    }
};
