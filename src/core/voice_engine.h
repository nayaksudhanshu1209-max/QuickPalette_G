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
#include <mmsystem.h>
#include <deque>
#include "plugin_api.h"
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
                Gdiplus::Font font(&fam, 13.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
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

    // ==================== 0 MB IDLE SHERPA-ONNX WORKER IPC & DYNAMIC WINMM MIC ====================
    static constexpr uint8_t kIpcBegin    = 1;
    static constexpr uint8_t kIpcAudio    = 2;
    static constexpr uint8_t kIpcEnd      = 3;
    static constexpr uint8_t kIpcHotwords = 4;
    static constexpr uint8_t kIpcShutdown = 5;
    static constexpr uint8_t kIpcReady    = 10;
    static constexpr uint8_t kIpcPartial  = 11;
    static constexpr uint8_t kIpcFinal    = 12;
    static constexpr uint8_t kIpcError    = 13;

    static bool writeAllPipe(HANDLE hPipe, const void* data, DWORD bytes) {
        const uint8_t* ptr = static_cast<const uint8_t*>(data);
        DWORD total = 0;
        while (total < bytes) {
            DWORD written = 0;
            if (!WriteFile(hPipe, ptr + total, bytes - total, &written, nullptr) || written == 0) {
                return false;
            }
            total += written;
        }
        return true;
    }

    static bool readAllPipe(HANDLE hPipe, void* data, DWORD bytes) {
        uint8_t* ptr = static_cast<uint8_t*>(data);
        DWORD total = 0;
        while (total < bytes) {
            DWORD got = 0;
            if (!ReadFile(hPipe, ptr + total, bytes - total, &got, nullptr) || got == 0) {
                return false;
            }
            total += got;
        }
        return true;
    }

    static bool sendIpcFrame(HANDLE hPipe, uint8_t type, const void* payload, uint32_t len) {
        if (!hPipe || hPipe == INVALID_HANDLE_VALUE) return false;
        uint8_t hdr[5];
        hdr[0] = type;
        hdr[1] = static_cast<uint8_t>(len & 0xFFu);
        hdr[2] = static_cast<uint8_t>((len >> 8) & 0xFFu);
        hdr[3] = static_cast<uint8_t>((len >> 16) & 0xFFu);
        hdr[4] = static_cast<uint8_t>((len >> 24) & 0xFFu);
        if (!writeAllPipe(hPipe, hdr, 5)) return false;
        if (len > 0 && payload) {
            if (!writeAllPipe(hPipe, payload, len)) return false;
        }
        return true;
    }

    static bool recvIpcFrame(HANDLE hPipe, uint8_t& outType, std::vector<uint8_t>& outPayload) {
        if (!hPipe || hPipe == INVALID_HANDLE_VALUE) return false;
        uint8_t hdr[5]{};
        if (!readAllPipe(hPipe, hdr, 5)) return false;
        outType = hdr[0];
        uint32_t len = static_cast<uint32_t>(hdr[1]) |
                       (static_cast<uint32_t>(hdr[2]) << 8) |
                       (static_cast<uint32_t>(hdr[3]) << 16) |
                       (static_cast<uint32_t>(hdr[4]) << 24);
        if (len > 4 * 1024 * 1024) return false;
        outPayload.resize(len);
        if (len > 0) {
            if (!readAllPipe(hPipe, outPayload.data(), len)) return false;
        }
        return true;
    }

    static std::string extractJsonTextField(const std::string& json) {
        size_t pos = json.find("\"text\"");
        if (pos == std::string::npos) return "";
        pos = json.find(':', pos + 6);
        if (pos == std::string::npos) return "";
        pos = json.find('"', pos + 1);
        if (pos == std::string::npos) return "";
        pos++;
        std::string out;
        while (pos < json.size()) {
            char c = json[pos++];
            if (c == '"') break;
            if (c == '\\' && pos < json.size()) {
                char e = json[pos++];
                if (e == 'n' || e == 'r' || e == 't') out.push_back(' ');
                else out.push_back(e);
            } else {
                out.push_back(c);
            }
        }
        return out;
    }

    struct SherpaModelFiles {
        std::wstring voice_dir;
        std::wstring dll_path;
        std::string encoder;
        std::string decoder;
        std::string joiner;
        std::string tokens;
        std::string bpe_vocab;

        bool valid() const {
            return !dll_path.empty() && !encoder.empty() && !decoder.empty() && !joiner.empty() && !tokens.empty();
        }
    };

    static SherpaModelFiles discoverSherpaModelFiles() {
        SherpaModelFiles m;
        std::filesystem::path vdir = std::filesystem::path(AppConfig::getExeDir()) / L"voice";
        std::error_code ec;
        if (!std::filesystem::exists(vdir, ec)) return m;

        std::filesystem::path dll = vdir / L"sherpa-onnx-c-api.dll";
        if (!std::filesystem::exists(dll, ec)) return m;
        m.voice_dir = vdir.wstring();
        m.dll_path = dll.wstring();

        std::wstring bestEnc, bestDec, bestJoin, bestTok, bestBpe;
        bool encInt8 = false, decInt8 = false, joinInt8 = false;

        auto scanDir = [&](const std::filesystem::path& cur, int depth, auto& selfRef) -> void {
            if (depth > 2) return;
            std::error_code iec;
            for (const auto& entry : std::filesystem::directory_iterator(cur, std::filesystem::directory_options::skip_permission_denied, iec)) {
                auto ep = entry.path();
                if (entry.is_directory(iec)) {
                    if (depth < 2) selfRef(ep, depth + 1, selfRef);
                    continue;
                }
                if (!entry.is_regular_file(iec)) continue;
                std::wstring fn = toLowerW(ep.filename().wstring());
                if (fn == L"tokens.txt" && bestTok.empty()) {
                    bestTok = ep.wstring();
                } else if (fn == L"bpe.vocab" && bestBpe.empty()) {
                    bestBpe = ep.wstring();
                } else if (fn.size() > 5 && fn.substr(fn.size() - 5) == L".onnx") {
                    bool isInt8 = (fn.find(L"int8") != std::wstring::npos);
                    if (fn.rfind(L"encoder", 0) == 0 && (bestEnc.empty() || (isInt8 && !encInt8))) {
                        bestEnc = ep.wstring(); encInt8 = isInt8;
                    } else if (fn.rfind(L"decoder", 0) == 0 && (bestDec.empty() || (isInt8 && !decInt8))) {
                        bestDec = ep.wstring(); decInt8 = isInt8;
                    } else if (fn.rfind(L"joiner", 0) == 0 && (bestJoin.empty() || (isInt8 && !joinInt8))) {
                        bestJoin = ep.wstring(); joinInt8 = isInt8;
                    }
                }
            }
        };
        scanDir(vdir, 0, scanDir);

        m.encoder   = AppConfig::toUtf8(bestEnc);
        m.decoder   = AppConfig::toUtf8(bestDec);
        m.joiner    = AppConfig::toUtf8(bestJoin);
        m.tokens    = AppConfig::toUtf8(bestTok);
        m.bpe_vocab = AppConfig::toUtf8(bestBpe);
        return m;
    }

    // Dynamic winmm.dll 16 kHz mono PCM microphone capture (zero CMakeLists.txt link edits!)
    class WaveMicRecorder {
        using FnWaveInOpen  = MMRESULT(WINAPI*)(LPHWAVEIN, UINT, LPCWAVEFORMATEX, DWORD_PTR, DWORD_PTR, DWORD);
        using FnWaveInPrep  = MMRESULT(WINAPI*)(HWAVEIN, LPWAVEHDR, UINT);
        using FnWaveInAdd   = MMRESULT(WINAPI*)(HWAVEIN, LPWAVEHDR, UINT);
        using FnWaveInStart = MMRESULT(WINAPI*)(HWAVEIN);
        using FnWaveInStop  = MMRESULT(WINAPI*)(HWAVEIN);
        using FnWaveInReset = MMRESULT(WINAPI*)(HWAVEIN);
        using FnWaveInUnprep= MMRESULT(WINAPI*)(HWAVEIN, LPWAVEHDR, UINT);
        using FnWaveInClose = MMRESULT(WINAPI*)(HWAVEIN);

        static constexpr int kBufCount = 6;
        static constexpr int kSamplesPerBuf = 1600; // 100 ms @ 16 kHz

        HMODULE winmm_ = nullptr;
        FnWaveInOpen   pOpen_   = nullptr;
        FnWaveInPrep   pPrep_   = nullptr;
        FnWaveInAdd    pAdd_    = nullptr;
        FnWaveInStart  pStart_  = nullptr;
        FnWaveInStop   pStop_   = nullptr;
        FnWaveInReset  pReset_  = nullptr;
        FnWaveInUnprep pUnprep_ = nullptr;
        FnWaveInClose  pClose_  = nullptr;

        HWAVEIN hwi_ = nullptr;
        WAVEHDR hdrs_[kBufCount]{};
        std::vector<int16_t> bufs_[kBufCount];
        std::atomic<bool> active_{ false };
        std::function<void(const int16_t*, size_t)> cb_;

        bool ensureLoaded() {
            if (pOpen_) return true;
            winmm_ = LoadLibraryW(L"winmm.dll");
            if (!winmm_) return false;
            pOpen_   = reinterpret_cast<FnWaveInOpen>(GetProcAddress(winmm_, "waveInOpen"));
            pPrep_   = reinterpret_cast<FnWaveInPrep>(GetProcAddress(winmm_, "waveInPrepareHeader"));
            pAdd_    = reinterpret_cast<FnWaveInAdd>(GetProcAddress(winmm_, "waveInAddBuffer"));
            pStart_  = reinterpret_cast<FnWaveInStart>(GetProcAddress(winmm_, "waveInStart"));
            pStop_   = reinterpret_cast<FnWaveInStop>(GetProcAddress(winmm_, "waveInStop"));
            pReset_  = reinterpret_cast<FnWaveInReset>(GetProcAddress(winmm_, "waveInReset"));
            pUnprep_ = reinterpret_cast<FnWaveInUnprep>(GetProcAddress(winmm_, "waveInUnprepareHeader"));
            pClose_  = reinterpret_cast<FnWaveInClose>(GetProcAddress(winmm_, "waveInClose"));
            return (pOpen_ && pPrep_ && pAdd_ && pStart_ && pStop_ && pReset_ && pUnprep_ && pClose_);
        }

        static void CALLBACK waveInProc(HWAVEIN hwi, UINT uMsg, DWORD_PTR dwInstance, DWORD_PTR dwParam1, DWORD_PTR) {
            if (uMsg != WIM_DATA) return;
            auto* self = reinterpret_cast<WaveMicRecorder*>(dwInstance);
            auto* hdr = reinterpret_cast<WAVEHDR*>(dwParam1);
            if (!self || !hdr) return;
            if (self->active_.load(std::memory_order_relaxed)) {
                if (hdr->dwBytesRecorded >= 2 && self->cb_) {
                    self->cb_(reinterpret_cast<const int16_t*>(hdr->lpData), hdr->dwBytesRecorded / sizeof(int16_t));
                }
                if (self->active_.load(std::memory_order_relaxed) && self->pAdd_) {
                    self->pAdd_(hwi, hdr, sizeof(WAVEHDR));
                }
            }
        }

    public:
        ~WaveMicRecorder() { stop(); }

        bool start(std::function<void(const int16_t*, size_t)> onSamples) {
            stop();
            if (!ensureLoaded()) return false;
            cb_ = std::move(onSamples);

            WAVEFORMATEX wfx{};
            wfx.wFormatTag = WAVE_FORMAT_PCM;
            wfx.nChannels = 1;
            wfx.nSamplesPerSec = 16000;
            wfx.wBitsPerSample = 16;
            wfx.nBlockAlign = 2;
            wfx.nAvgBytesPerSec = 32000;

            if (pOpen_(&hwi_, WAVE_MAPPER, &wfx,
                       reinterpret_cast<DWORD_PTR>(waveInProc),
                       reinterpret_cast<DWORD_PTR>(this),
                       CALLBACK_FUNCTION) != MMSYSERR_NOERROR || !hwi_) {
                hwi_ = nullptr;
                return false;
            }

            active_.store(true, std::memory_order_relaxed);
            for (int i = 0; i < kBufCount; ++i) {
                bufs_[i].assign(kSamplesPerBuf, 0);
                memset(&hdrs_[i], 0, sizeof(WAVEHDR));
                hdrs_[i].lpData = reinterpret_cast<LPSTR>(bufs_[i].data());
                hdrs_[i].dwBufferLength = static_cast<DWORD>(kSamplesPerBuf * sizeof(int16_t));
                pPrep_(hwi_, &hdrs_[i], sizeof(WAVEHDR));
                pAdd_(hwi_, &hdrs_[i], sizeof(WAVEHDR));
            }
            if (pStart_(hwi_) != MMSYSERR_NOERROR) {
                stop();
                return false;
            }
            return true;
        }

        void stop() {
            active_.store(false, std::memory_order_relaxed);
            if (!hwi_) return;
            if (pReset_) pReset_(hwi_);
            for (int i = 0; i < kBufCount; ++i) {
                if (pUnprep_ && (hdrs_[i].dwFlags & WHDR_PREPARED)) {
                    pUnprep_(hwi_, &hdrs_[i], sizeof(WAVEHDR));
                }
                bufs_[i].clear();
                bufs_[i].shrink_to_fit();
            }
            if (pClose_) pClose_(hwi_);
            hwi_ = nullptr;
            cb_ = nullptr;
        }
    };

    // ==================== ABI-SAFE SHERPA-ONNX C-API STRUCTS (v1.11 / v1.12+) ====================
    struct SherpaFeatCfg {
        int32_t sample_rate;
        int32_t feature_dim;
    };
    struct SherpaTransducerCfg {
        const char* encoder;
        const char* decoder;
        const char* joiner;
    };
    struct SherpaParaformerCfg {
        const char* encoder;
        const char* decoder;
    };
    struct SherpaZipformer2CtcCfg {
        const char* model;
    };
    struct SherpaNemoCtcCfg {
        const char* model;
    };
    struct SherpaToneCtcCfg {
        const char* model;
    };
    struct SherpaCtcFstCfg {
        const char* graph;
        int32_t max_active;
    };
    struct SherpaHrCfg {
        const char* dict_dir;
        const char* lexicon;
        const char* rule_fsts;
    };

    struct SherpaOnlineModelCfgV12 {
        SherpaTransducerCfg transducer;
        SherpaParaformerCfg paraformer;
        SherpaZipformer2CtcCfg zipformer2_ctc;
        const char* tokens;
        int32_t num_threads;
        const char* provider;
        int32_t debug;
        const char* model_type;
        const char* modeling_unit;
        const char* bpe_vocab;
        const char* tokens_buf;
        int32_t tokens_buf_size;
        SherpaNemoCtcCfg nemo_ctc;
        SherpaToneCtcCfg t_one_ctc;
    };
    struct SherpaOnlineRecognizerCfgV12 {
        SherpaFeatCfg feat_config;
        SherpaOnlineModelCfgV12 model_config;
        const char* decoding_method;
        int32_t max_active_paths;
        int32_t enable_endpoint;
        float rule1_min_trailing_silence;
        float rule2_min_trailing_silence;
        float rule3_min_utterance_length;
        const char* hotwords_file;
        float hotwords_score;
        SherpaCtcFstCfg ctc_fst_decoder_config;
        const char* rule_fsts;
        const char* rule_fars;
        float blank_penalty;
        const char* hotwords_buf;
        int32_t hotwords_buf_size;
        SherpaHrCfg hr;
        uint8_t zero_tail_pad[256]; // Future-proof zero tail if newer DLL reads extra trailing optional fields
    };

    struct SherpaOnlineModelCfgV11 {
        SherpaTransducerCfg transducer;
        SherpaParaformerCfg paraformer;
        SherpaZipformer2CtcCfg zipformer2_ctc;
        const char* tokens;
        int32_t num_threads;
        const char* provider;
        int32_t debug;
        const char* model_type;
        const char* modeling_unit;
        const char* bpe_vocab;
        const char* tokens_buf;
        int32_t tokens_buf_size;
        SherpaNemoCtcCfg nemo_ctc;
    };
    struct SherpaOnlineRecognizerCfgV11 {
        SherpaFeatCfg feat_config;
        SherpaOnlineModelCfgV11 model_config;
        const char* decoding_method;
        int32_t max_active_paths;
        int32_t enable_endpoint;
        float rule1_min_trailing_silence;
        float rule2_min_trailing_silence;
        float rule3_min_utterance_length;
        const char* hotwords_file;
        float hotwords_score;
        SherpaCtcFstCfg ctc_fst_decoder_config;
        const char* rule_fsts;
        const char* rule_fars;
        float blank_penalty;
        const char* hotwords_buf;
        int32_t hotwords_buf_size;
        SherpaHrCfg hr;
        uint8_t zero_tail_pad[256];
    };

    struct SherpaOnlineResultLegacy {
        const char* text;
        const char* tokens;
        const char* const* tokens_arr;
        float* timestamps;
        int32_t count;
        const char* json;
    };

public:
    // ==================== STANDALONE 0 MB IDLE WORKER ENTRY POINT (`--voice-worker`) ====================
    static int runVoiceWorkerProcess() {
        HANDLE hIn  = GetStdHandle(STD_INPUT_HANDLE);
        HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
        if (!hIn || !hOut || hIn == INVALID_HANDLE_VALUE || hOut == INVALID_HANDLE_VALUE) {
            return 1;
        }

        auto failWorker = [&](const std::string& msg) -> int {
            sendIpcFrame(hOut, kIpcError, msg.data(), static_cast<uint32_t>(msg.size()));
            return 1;
        };

        SherpaModelFiles mf = discoverSherpaModelFiles();
        if (!mf.valid()) {
            return failWorker("Missing sherpa-onnx-c-api.dll or Zipformer ONNX model files in voice\\ folder.");
        }

        // Pin DLL search order strictly to voice\ so Windows' built-in onnxruntime.dll can never clash!
        SetDllDirectoryW(mf.voice_dir.c_str());
        HMODULE dll = LoadLibraryExW(mf.dll_path.c_str(), nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!dll) dll = LoadLibraryW(mf.dll_path.c_str());
        if (!dll) {
            return failWorker("Failed to load voice\\sherpa-onnx-c-api.dll (check onnxruntime.dll in voice\\).");
        }

        using FnGetVer          = const char* (*)();
        using FnCreateReco      = void* (*)(const void*);
        using FnDestroyReco     = void (*)(void*);
        using FnCreateStream    = void* (*)(const void*);
        using FnCreateStreamHw  = void* (*)(const void*, const char*);
        using FnDestroyStream   = void (*)(void*);
        using FnAcceptWave      = void (*)(void*, int32_t, const float*, int32_t);
        using FnInputFinished   = void (*)(void*);
        using FnIsReady         = int32_t (*)(const void*, void*);
        using FnDecode          = void (*)(const void*, void*);
        using FnGetResJson      = const char* (*)(const void*, void*);
        using FnDestroyResJson  = void (*)(const char*);
        using FnGetRes          = const SherpaOnlineResultLegacy* (*)(const void*, void*);
        using FnDestroyRes      = void (*)(const SherpaOnlineResultLegacy*);
        using FnIsEndpoint      = int32_t (*)(const void*, void*);
        using FnReset           = void (*)(const void*, void*);

        auto pGetVer         = reinterpret_cast<FnGetVer>(GetProcAddress(dll, "SherpaOnnxGetVersionStr"));
        auto pCreateReco     = reinterpret_cast<FnCreateReco>(GetProcAddress(dll, "SherpaOnnxCreateOnlineRecognizer"));
        auto pDestroyReco    = reinterpret_cast<FnDestroyReco>(GetProcAddress(dll, "SherpaOnnxDestroyOnlineRecognizer"));
        auto pCreateStream   = reinterpret_cast<FnCreateStream>(GetProcAddress(dll, "SherpaOnnxCreateOnlineStream"));
        auto pCreateStreamHw = reinterpret_cast<FnCreateStreamHw>(GetProcAddress(dll, "SherpaOnnxCreateOnlineStreamWithHotwords"));
        auto pDestroyStream  = reinterpret_cast<FnDestroyStream>(GetProcAddress(dll, "SherpaOnnxDestroyOnlineStream"));
        auto pAcceptWave     = reinterpret_cast<FnAcceptWave>(GetProcAddress(dll, "SherpaOnnxOnlineStreamAcceptWaveform"));
        auto pInputFinished  = reinterpret_cast<FnInputFinished>(GetProcAddress(dll, "SherpaOnnxOnlineStreamInputFinished"));
        auto pIsReady        = reinterpret_cast<FnIsReady>(GetProcAddress(dll, "SherpaOnnxIsOnlineStreamReady"));
        auto pDecode         = reinterpret_cast<FnDecode>(GetProcAddress(dll, "SherpaOnnxDecodeOnlineStream"));
        auto pGetResJson     = reinterpret_cast<FnGetResJson>(GetProcAddress(dll, "SherpaOnnxGetOnlineStreamResultAsJson"));
        auto pDestroyResJson = reinterpret_cast<FnDestroyResJson>(GetProcAddress(dll, "SherpaOnnxDestroyOnlineStreamResultJson"));
        auto pGetRes         = reinterpret_cast<FnGetRes>(GetProcAddress(dll, "SherpaOnnxGetOnlineStreamResult"));
        auto pDestroyRes     = reinterpret_cast<FnDestroyRes>(GetProcAddress(dll, "SherpaOnnxDestroyOnlineStreamResult"));
        auto pIsEndpoint     = reinterpret_cast<FnIsEndpoint>(GetProcAddress(dll, "SherpaOnnxOnlineStreamIsEndpoint"));
        auto pReset          = reinterpret_cast<FnReset>(GetProcAddress(dll, "SherpaOnnxOnlineStreamReset"));

        if (!pCreateReco || !pDestroyReco || !pCreateStream || !pDestroyStream ||
            !pAcceptWave || !pIsReady || !pDecode || (!pGetResJson && !pGetRes)) {
            return failWorker("Incompatible sherpa-onnx-c-api.dll exports.");
        }

        // Check DLL version to match OnlineModelConfig layout (v1.12+ includes t_one_ctc)
        std::string verStr = pGetVer ? std::string(pGetVer()) : "1.12.0";
        bool useV12 = true;
        {
            int maj = 1, min = 12;
            if (sscanf_s(verStr.c_str(), "%d.%d", &maj, &min) >= 2) {
                useV12 = (maj > 1) || (maj == 1 && min >= 12);
            }
        }

        const bool canHotwords = !mf.bpe_vocab.empty() && (pCreateStreamHw != nullptr);
        const char* decMethod = canHotwords ? "modified_beam_search" : "greedy_search";

        void* reco = nullptr;
        auto tryCreateV12 = [&]() -> void* {
            SherpaOnlineRecognizerCfgV12 c{};
            c.feat_config.sample_rate = 16000;
            c.feat_config.feature_dim = 80;
            c.model_config.transducer.encoder = mf.encoder.c_str();
            c.model_config.transducer.decoder = mf.decoder.c_str();
            c.model_config.transducer.joiner  = mf.joiner.c_str();
            c.model_config.tokens = mf.tokens.c_str();
            c.model_config.num_threads = 2;
            c.model_config.provider = "cpu";
            c.model_config.debug = 0;
            c.model_config.modeling_unit = canHotwords ? "bpe" : "";
            c.model_config.bpe_vocab = canHotwords ? mf.bpe_vocab.c_str() : "";
            c.decoding_method = decMethod;
            c.max_active_paths = 4;
            c.enable_endpoint = 1;
            c.rule1_min_trailing_silence = 1.2f;
            c.rule2_min_trailing_silence = 0.50f;
            c.rule3_min_utterance_length = 12.0f;
            c.hotwords_score = 1.8f;
            return pCreateReco(&c);
        };
        auto tryCreateV11 = [&]() -> void* {
            SherpaOnlineRecognizerCfgV11 c{};
            c.feat_config.sample_rate = 16000;
            c.feat_config.feature_dim = 80;
            c.model_config.transducer.encoder = mf.encoder.c_str();
            c.model_config.transducer.decoder = mf.decoder.c_str();
            c.model_config.transducer.joiner  = mf.joiner.c_str();
            c.model_config.tokens = mf.tokens.c_str();
            c.model_config.num_threads = 2;
            c.model_config.provider = "cpu";
            c.model_config.debug = 0;
            c.model_config.modeling_unit = canHotwords ? "bpe" : "";
            c.model_config.bpe_vocab = canHotwords ? mf.bpe_vocab.c_str() : "";
            c.decoding_method = decMethod;
            c.max_active_paths = 4;
            c.enable_endpoint = 1;
            c.rule1_min_trailing_silence = 1.2f;
            c.rule2_min_trailing_silence = 0.50f;
            c.rule3_min_utterance_length = 12.0f;
            c.hotwords_score = 1.8f;
            return pCreateReco(&c);
        };

        reco = useV12 ? tryCreateV12() : tryCreateV11();
        if (!reco) reco = useV12 ? tryCreateV11() : tryCreateV12();
        if (!reco) {
            return failWorker("Failed to initialize Sherpa-ONNX recognizer (check model files in voice\\).");
        }

        std::string readyMsg = "sherpa-onnx " + verStr;
        sendIpcFrame(hOut, kIpcReady, readyMsg.data(), static_cast<uint32_t>(readyMsg.size()));

        auto getStreamText = [&](void* stream) -> std::string {
            if (!stream) return "";
            if (pGetResJson && pDestroyResJson) {
                const char* js = pGetResJson(reco, stream);
                if (!js) return "";
                std::string txt = extractJsonTextField(js);
                pDestroyResJson(js);
                return txt;
            }
            if (pGetRes && pDestroyRes) {
                const auto* r = pGetRes(reco, stream);
                if (!r) return "";
                std::string txt = r->text ? std::string(r->text) : "";
                pDestroyRes(r);
                return txt;
            }
            return "";
        };

        void* stream = nullptr;
        std::string lastPartial;
        std::vector<float> floatBuf;
        std::vector<uint8_t> payload;
        uint8_t msgType = 0;

        auto openFreshStream = [&](const std::string& hw) {
            if (stream) { pDestroyStream(stream); stream = nullptr; }
            if (canHotwords && !hw.empty()) {
                stream = pCreateStreamHw(reco, hw.c_str());
            }
            if (!stream) stream = pCreateStream(reco);
            lastPartial.clear();
        };

        while (recvIpcFrame(hIn, msgType, payload)) {
            if (msgType == kIpcShutdown) {
                break;
            } else if (msgType == kIpcBegin || msgType == kIpcHotwords) {
                std::string hw(reinterpret_cast<const char*>(payload.data()), payload.size());
                openFreshStream(hw);
            } else if (msgType == kIpcAudio) {
                if (!stream) openFreshStream("");
                if (stream && payload.size() >= 2) {
                    size_t nSamp = payload.size() / 2;
                    floatBuf.resize(nSamp);
                    const int16_t* s16 = reinterpret_cast<const int16_t*>(payload.data());
                    constexpr float kInv = 1.0f / 32768.0f;
                    for (size_t i = 0; i < nSamp; ++i) floatBuf[i] = static_cast<float>(s16[i]) * kInv;

                    pAcceptWave(stream, 16000, floatBuf.data(), static_cast<int32_t>(nSamp));
                    while (pIsReady(reco, stream)) {
                        pDecode(reco, stream);
                    }

                    std::string txt = getStreamText(stream);
                    // Trim whitespace
                    size_t a = txt.find_first_not_of(" \t\r\n");
                    size_t b = txt.find_last_not_of(" \t\r\n");
                    txt = (a == std::string::npos) ? "" : txt.substr(a, b - a + 1);

                    bool isEnd = pIsEndpoint && (pIsEndpoint(reco, stream) != 0);
                    if (isEnd) {
                        if (!txt.empty()) {
                            sendIpcFrame(hOut, kIpcFinal, txt.data(), static_cast<uint32_t>(txt.size()));
                        }
                        if (pReset) pReset(reco, stream);
                        lastPartial.clear();
                    } else if (!txt.empty() && txt != lastPartial) {
                        lastPartial = txt;
                        sendIpcFrame(hOut, kIpcPartial, txt.data(), static_cast<uint32_t>(txt.size()));
                    }
                }
            } else if (msgType == kIpcEnd) {
                if (stream) {
                    // Flush 0.45s tail silence so quick Hold-Speak-Release commands decode cleanly with 0 ms VAD wait
                    std::vector<float> tail(7200, 0.0f);
                    pAcceptWave(stream, 16000, tail.data(), static_cast<int32_t>(tail.size()));
                    if (pInputFinished) pInputFinished(stream);
                    while (pIsReady(reco, stream)) {
                        pDecode(reco, stream);
                    }
                    std::string txt = getStreamText(stream);
                    size_t a = txt.find_first_not_of(" \t\r\n");
                    size_t b = txt.find_last_not_of(" \t\r\n");
                    txt = (a == std::string::npos) ? "" : txt.substr(a, b - a + 1);
                    if (!txt.empty()) {
                        sendIpcFrame(hOut, kIpcFinal, txt.data(), static_cast<uint32_t>(txt.size()));
                    }
                    // Destroy stream immediately after Ctrl release so feature memory never accumulates!
                    pDestroyStream(stream);
                    stream = nullptr;
                    lastPartial.clear();
                }
            }
        }

        if (stream) pDestroyStream(stream);
        pDestroyReco(reco);
        ExitProcess(0); // Immediately returns 100% of ONNX Runtime arenas & DLL mappings to Windows!
    }

private:
    // ==================== TRANSCRIPT COMMAND ROUTER (SHERPA-ONNX -> CORE / APPS / FILES / SCREEN) ====================
    static std::wstring normalizeTranscriptText(const std::wstring& raw) {
        std::wstring s = sanitizeSpokenPhrase(raw, 10);
        return s;
    }

    static int parseSpokenDigit1To9(const std::wstring& norm) {
        std::wstring t = norm;
        if (t.rfind(L"click ", 0) == 0) t = AppConfig::trim(t.substr(6));
        if (t == L"1" || t == L"one" || t == L"won") return 0;
        if (t == L"2" || t == L"two" || t == L"to" || t == L"too") return 1;
        if (t == L"3" || t == L"three") return 2;
        if (t == L"4" || t == L"four" || t == L"for") return 3;
        if (t == L"5" || t == L"five") return 4;
        if (t == L"6" || t == L"six") return 5;
        if (t == L"7" || t == L"seven") return 6;
        if (t == L"8" || t == L"eight") return 7;
        if (t == L"9" || t == L"nine") return 8;
        return -1;
    }

    static int matchBestScreenGroup(const std::vector<ScreenTargetGroup>& groups,
                                    const std::wstring& queryNorm,
                                    int minFuzzyScore) {
        if (queryNorm.empty() || groups.empty()) return -1;
        // 1. Exact spoken match
        for (size_t i = 0; i < groups.size(); ++i) {
            if (groups[i].spoken_phrase == queryNorm) return static_cast<int>(i);
        }
        // 2. Fuzzy match (handles minor STT slips gracefully)
        int bestIdx = -1;
        int bestScore = minFuzzyScore - 1;
        for (size_t i = 0; i < groups.size(); ++i) {
            int sc = fuzzyScore(queryNorm, groups[i].spoken_phrase);
            if (sc > bestScore) {
                bestScore = sc;
                bestIdx = static_cast<int>(i);
            }
        }
        return bestIdx;
    }

    static int matchBestCatalogEntry(const std::vector<IndexedEntry>& entries,
                                     const std::wstring& queryNorm,
                                     int minFuzzyScore) {
        if (queryNorm.empty() || entries.empty()) return -1;
        for (size_t i = 0; i < entries.size(); ++i) {
            if (entries[i].spoken == queryNorm) return static_cast<int>(i);
        }
        int bestIdx = -1;
        int bestScore = minFuzzyScore - 1;
        for (size_t i = 0; i < entries.size(); ++i) {
            int sc = fuzzyScore(queryNorm, entries[i].spoken);
            if (sc > bestScore) {
                bestScore = sc;
                bestIdx = static_cast<int>(i);
            }
        }
        return bestIdx;
    }

    static std::string buildHotwordsPayload(const std::vector<ScreenTargetGroup>& groups) {
        std::string out;
        size_t cap = std::min<size_t>(groups.size(), 60);
        for (size_t i = 0; i < cap; ++i) {
            if (groups[i].spoken_phrase.size() < 2) continue;
            std::string u = AppConfig::toUtf8(groups[i].spoken_phrase);
            for (char& c : u) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
            out += u + "\n";
        }
        return out;
    }

    // ==================== SAPI 5.4 FALLBACK + SHERPA-ONNX 0 MB IDLE HOST LOOP ====================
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
                                if (swscanf_s(langHex, L"%x", &lid) == 1 && lid > 0) outLangId = static_cast<LANGID>(lid);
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

        {
            ISpObjectTokenCategory* audCat = nullptr;
            if (SUCCEEDED(CoCreateInstance(kClsidSpObjectTokenCategory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&audCat))) && audCat) {
                if (SUCCEEDED(audCat->SetId(SPCAT_AUDIOIN, FALSE))) {
                    LPWSTR audId = nullptr;
                    if (SUCCEEDED(audCat->GetDefaultTokenId(&audId)) && audId) {
                        ISpObjectToken* audTok = nullptr;
                        if (SUCCEEDED(CoCreateInstance(kClsidSpObjectToken, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&audTok))) && audTok) {
                            if (SUCCEEDED(audTok->SetId(nullptr, audId, FALSE))) outReco->SetInput(audTok, TRUE);
                            audTok->Release();
                        }
                        CoTaskMemFree(audId);
                    }
                }
                audCat->Release();
            }
        }

        outReco->SetRecoState(SPRST_INACTIVE);
        hr = outReco->CreateRecoContext(&outCtx);
        if (FAILED(hr) || !outCtx) { outErr = L"No Windows Speech Recognizer pack installed."; return false; }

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
                { L"open palette", 1 }, { L"show palette", 1 }, { L"close palette", 2 }, { L"hide palette", 2 },
                { L"open clipboard", 3 }, { L"show clipboard", 3 }, { L"open file search", 4 }, { L"find files", 4 },
                { L"ask ai", 5 }, { L"open ai", 5 }, { L"open settings", 6 },
                { L"lock computer", 7 }, { L"sleep computer", 8 }, { L"hibernate computer", 9 },
                { L"refresh index", 10 }, { L"power plan balanced", 11 },
                { L"power plan high performance", 12 }, { L"power plan power saver", 13 }
            };
            for (const auto& c : kCore) addPhraseToRule(gram, hCore, c.phrase, ActionKind::CoreCmd, c.id);
        }
        SPSTATEHANDLE hApps = nullptr;
        if (SUCCEEDED(gram->GetRule(L"apps", 2, SPRAF_TopLevel | SPRAF_Active | SPRAF_Dynamic, TRUE, &hApps)) && hApps) {
            gram->ClearRule(hApps);
            std::lock_guard<std::mutex> lk(catalog_mtx_);
            for (uint32_t i = 0; i < static_cast<uint32_t>(app_catalog_.size()); ++i) {
                addPhraseToRule(gram, hApps, L"open " + app_catalog_[i].spoken, ActionKind::AppLaunch, i);
                addPhraseToRule(gram, hApps, L"launch " + app_catalog_[i].spoken, ActionKind::AppLaunch, i);
            }
        }
        gram->Commit(0);
        gram->SetRuleState(nullptr, nullptr, SPRS_ACTIVE);
    }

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
                static const wchar_t* kNums[9] = { L"one", L"two", L"three", L"four", L"five", L"six", L"seven", L"eight", L"nine" };
                for (uint32_t i = 0; i < 9; ++i) {
                    addPhraseToRule(gram, hScreen, kNums[i], ActionKind::DisambigChoice, i);
                    addPhraseToRule(gram, hScreen, std::wstring(L"click ") + kNums[i], ActionKind::DisambigChoice, i);
                }
                addPhraseToRule(gram, hScreen, L"cancel", ActionKind::DisambigCancel, 0);
            } else {
                for (uint32_t i = 0; i < static_cast<uint32_t>(groups.size()); ++i) {
                    const std::wstring& sp = groups[i].spoken_phrase;
                    if (sp.empty()) continue;
                    if (bareClickEnabled) addPhraseToRule(gram, hScreen, sp, ActionKind::ScreenClick, i);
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

    // ==================== SHERPA-ONNX CHILD WORKER LIFECYCLE (0 MB IDLE!) ====================
    HANDLE child_proc_ = nullptr;
    HANDLE child_stdin_w_ = nullptr;
    HANDLE child_stdout_r_ = nullptr;
    std::thread child_reader_thread_;
    std::atomic<bool> child_ready_{ false };
    std::atomic<bool> child_alive_{ false };
    std::mutex child_io_mtx_;
    std::mutex audio_q_mtx_;
    std::deque<std::vector<uint8_t>> pending_pcm_;
    std::mutex transcript_mtx_;
    std::deque<std::pair<bool, std::wstring>> transcript_q_; // (isFinal, text)
    HANDLE h_transcript_evt_ = nullptr;
    WaveMicRecorder mic_;

    void shutdownSherpaWorker() {
        child_ready_.store(false, std::memory_order_relaxed);
        child_alive_.store(false, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lk(child_io_mtx_);
            if (child_stdin_w_) {
                sendIpcFrame(child_stdin_w_, kIpcShutdown, nullptr, 0);
                CloseHandle(child_stdin_w_);
                child_stdin_w_ = nullptr;
            }
        }
        if (child_proc_) {
            if (WaitForSingleObject(child_proc_, 600) == WAIT_TIMEOUT) {
                TerminateProcess(child_proc_, 0);
            }
            CloseHandle(child_proc_);
            child_proc_ = nullptr;
        }
        if (child_stdout_r_) {
            CloseHandle(child_stdout_r_);
            child_stdout_r_ = nullptr;
        }
        if (child_reader_thread_.joinable()) {
            child_reader_thread_.join();
        }
        {
            std::lock_guard<std::mutex> lk(audio_q_mtx_);
            pending_pcm_.clear();
        }
    }

    bool ensureSherpaWorkerRunning() {
        if (child_alive_.load(std::memory_order_relaxed) && child_proc_) {
            DWORD code = 0;
            if (GetExitCodeProcess(child_proc_, &code) && code == STILL_ACTIVE) return true;
        }
        shutdownSherpaWorker();

        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;

        HANDLE hInR = nullptr, hInW = nullptr, hOutR = nullptr, hOutW = nullptr;
        if (!CreatePipe(&hInR, &hInW, &sa, 65536) || !CreatePipe(&hOutR, &hOutW, &sa, 16384)) {
            if (hInR) CloseHandle(hInR);
            if (hInW) CloseHandle(hInW);
            if (hOutR) CloseHandle(hOutR);
            if (hOutW) CloseHandle(hOutW);
            return false;
        }
        SetHandleInformation(hInW, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(hOutR, HANDLE_FLAG_INHERIT, 0);

        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        std::wstring cmdLine = std::wstring(L"\"") + exePath + L"\" --voice-worker";

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdInput  = hInR;
        si.hStdOutput = hOutW;
        si.hStdError  = hOutW;

        PROCESS_INFORMATION pi{};
        BOOL ok = CreateProcessW(nullptr, cmdLine.data(), nullptr, nullptr, TRUE,
            CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &si, &pi);

        CloseHandle(hInR);
        CloseHandle(hOutW);

        if (!ok) {
            CloseHandle(hInW);
            CloseHandle(hOutR);
            return false;
        }
        CloseHandle(pi.hThread);

        child_proc_ = pi.hProcess;
        child_stdin_w_ = hInW;
        child_stdout_r_ = hOutR;
        child_ready_.store(false, std::memory_order_relaxed);
        child_alive_.store(true, std::memory_order_relaxed);

        child_reader_thread_ = std::thread([this]() {
            uint8_t type = 0;
            std::vector<uint8_t> payload;
            while (child_alive_.load(std::memory_order_relaxed) && recvIpcFrame(child_stdout_r_, type, payload)) {
                std::string utf8(reinterpret_cast<const char*>(payload.data()), payload.size());
                std::wstring wtxt = AppConfig::fromUtf8(utf8);
                if (type == kIpcReady) {
                    child_ready_.store(true, std::memory_order_relaxed);
                    flushPendingAudioToWorker();
                    if (h_transcript_evt_) SetEvent(h_transcript_evt_);
                } else if (type == kIpcPartial || type == kIpcFinal) {
                    {
                        std::lock_guard<std::mutex> lk(transcript_mtx_);
                        transcript_q_.push_back({ type == kIpcFinal, std::move(wtxt) });
                    }
                    if (h_transcript_evt_) SetEvent(h_transcript_evt_);
                } else if (type == kIpcError) {
                    overlay_.postPill(host_hwnd_, ui_msg_, L"Voice: " + wtxt, true, false);
                    break;
                }
            }
            child_alive_.store(false, std::memory_order_relaxed);
            child_ready_.store(false, std::memory_order_relaxed);
        });
        return true;
    }

    void flushPendingAudioToWorker() {
        if (!child_ready_.load(std::memory_order_relaxed)) return;
        std::deque<std::vector<uint8_t>> batch;
        {
            std::lock_guard<std::mutex> lk(audio_q_mtx_);
            batch.swap(pending_pcm_);
        }
        std::lock_guard<std::mutex> ioLk(child_io_mtx_);
        if (!child_stdin_w_) return;
        for (const auto& chunk : batch) {
            if (!sendIpcFrame(child_stdin_w_, kIpcAudio, chunk.data(), static_cast<uint32_t>(chunk.size()))) break;
        }
    }

    void pushMicAudio(const int16_t* samples, size_t count) {
        if (!samples || count == 0) return;
        const size_t bytes = count * sizeof(int16_t);
        if (child_ready_.load(std::memory_order_relaxed)) {
            flushPendingAudioToWorker();
            std::lock_guard<std::mutex> ioLk(child_io_mtx_);
            if (child_stdin_w_) {
                sendIpcFrame(child_stdin_w_, kIpcAudio, samples, static_cast<uint32_t>(bytes));
            }
            return;
        }
        // Worker still warming up (~250-450ms cold start) -> buffer PCM so ZERO first syllables are clipped!
        std::lock_guard<std::mutex> lk(audio_q_mtx_);
        if (pending_pcm_.size() < 40) { // Cap at 4s buffer
            std::vector<uint8_t> buf(bytes);
            memcpy(buf.data(), samples, bytes);
            pending_pcm_.push_back(std::move(buf));
        }
    }

    // Main host control loop (automatically uses 0 MB Idle Sherpa-ONNX if voice\ exists, else SAPI 5.4 fallback!)
    void workerLoop() {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        rebuildAppAndFileCatalogs();

        // Check if Sherpa-ONNX DLL + Zipformer model exist in voice\ (zero DLLs loaded in main .exe!)
        bool useSherpa = discoverSherpaModelFiles().valid();

        // Lazy SAPI fallback handles (only initialized if voice\ Sherpa-ONNX isn't present)
        ISpRecognizer* reco = nullptr;
        ISpRecoContext* ctx = nullptr;
        ISpRecoGrammar* gramCore = nullptr;
        ISpRecoGrammar* gramFiles = nullptr;
        ISpRecoGrammar* gramScreen = nullptr;
        LANGID langId = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
        HANDLE hSapiEvt = nullptr;
        std::wstring initErr;
        bool sapiOk = false;

        if (!useSherpa) {
            sapiOk = initSapiOnWorker(reco, ctx, gramCore, gramFiles, gramScreen, langId, hSapiEvt, initErr);
            if (sapiOk) {
                buildStaticCoreAndAppsGrammar(gramCore);
                buildStaticFilesGrammar(gramFiles);
            }
        }

        bool sessionActive = false;
        ULONGLONG lastReleaseTick = 0;
        std::vector<ScreenTargetGroup> curScreenGroups;
        std::array<uint8_t, THUMB_PIXELS> lastThumb{};
        HWND lastScannedHwnd = nullptr;
        std::wstring lastScannedTitle;

        bool disambigActive = false;
        ActionKind disambigKind = ActionKind::ScreenClick;
        std::vector<ScreenHit> disambigHits;

        bool watchScreenRefresh = false;
        bool sawChangeWaitingSettle = false;
        ULONGLONG watchStartTick = 0;
        ULONGLONG lastPollTick = 0;
        ULONGLONG changeDetectedTick = 0;
        std::array<uint8_t, THUMB_PIXELS> settleThumb{};

        auto triggerActionResult = [&](bool didScreenAction) {
            if (didScreenAction && hold_active_.load(std::memory_order_relaxed)) {
                watchScreenRefresh = true;
                sawChangeWaitingSettle = false;
                watchStartTick = GetTickCount64();
                lastPollTick = watchStartTick;
            }
        };

        auto performScreenHit = [&](size_t idx, ActionKind kind) {
            if (idx >= curScreenGroups.size()) return;
            const auto& grp = curScreenGroups[idx];
            if (grp.hits.size() == 1 || (cfg_ && !cfg_->voice_show_badges)) {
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
                triggerActionResult(true);
            } else if (grp.hits.size() > 1) {
                disambigActive = true;
                disambigKind = kind;
                disambigHits = grp.hits;
                overlay_.postBadges(host_hwnd_, ui_msg_, disambigHits, true);
                if (!useSherpa && sapiOk) updateDynamicScreenGrammar(gramScreen, curScreenGroups, false, true);
                overlay_.postPill(host_hwnd_, ui_msg_,
                    L"Say 1-" + std::to_wstring(std::min<size_t>(disambigHits.size(), 9)) +
                    L" for \"" + grp.display_label + L"\"", true, true);
            }
        };

        auto dispatchSherpaTranscript = [&](const std::wstring& rawText) {
            std::wstring norm = normalizeTranscriptText(rawText);
            if (norm.empty()) return;

            // 1. Disambiguation number selection ("one".."nine" or "cancel")
            if (disambigActive) {
                if (norm == L"cancel" || norm == L"stop") {
                    disambigActive = false;
                    disambigHits.clear();
                    overlay_.postBadges(host_hwnd_, ui_msg_, {}, false);
                    overlay_.postPill(host_hwnd_, ui_msg_, L"Listening...", true, true);
                    return;
                }
                int numIdx = parseSpokenDigit1To9(norm);
                if (numIdx >= 0 && static_cast<size_t>(numIdx) < disambigHits.size()) {
                    ScreenHit chosen = disambigHits[static_cast<size_t>(numIdx)];
                    ActionKind chosenKind = disambigKind;
                    disambigActive = false;
                    disambigHits.clear();
                    overlay_.postBadges(host_hwnd_, ui_msg_, {}, false);
                    executeHitClick(chosen, chosenKind);
                    overlay_.postPill(host_hwnd_, ui_msg_, L"Clicked: " + chosen.display_label, true, false);
                    triggerActionResult(true);
                }
                return;
            }

            // 2. Indexed Files — STRICTLY ONLY when user says "open file <name>"
            if (norm.rfind(L"open file ", 0) == 0) {
                std::wstring fname = AppConfig::trim(norm.substr(10));
                std::wstring disp, path;
                {
                    std::lock_guard<std::mutex> lk(catalog_mtx_);
                    int fIdx = matchBestCatalogEntry(file_catalog_, fname, 420);
                    if (fIdx >= 0) {
                        disp = file_catalog_[static_cast<size_t>(fIdx)].display;
                        path = file_catalog_[static_cast<size_t>(fIdx)].path_or_action;
                    }
                }
                if (!path.empty()) {
                    overlay_.postPill(host_hwnd_, ui_msg_, L"Opening file: " + disp, true, false);
                    ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    triggerActionResult(true);
                } else {
                    overlay_.postPill(host_hwnd_, ui_msg_, L"File not found: " + fname, true, true);
                }
                return;
            }

            // 3. Built-in QuickPalette & System Power Commands
            struct CoreMap { const wchar_t* phrase; uint32_t id; };
            static const CoreMap kCores[] = {
                { L"open palette", 1 }, { L"show palette", 1 }, { L"close palette", 2 }, { L"hide palette", 2 },
                { L"open clipboard", 3 }, { L"show clipboard", 3 }, { L"open file search", 4 }, { L"find files", 4 },
                { L"ask ai", 5 }, { L"open ai", 5 }, { L"open settings", 6 },
                { L"lock computer", 7 }, { L"sleep computer", 8 }, { L"hibernate computer", 9 },
                { L"refresh index", 10 }, { L"power plan balanced", 11 },
                { L"power plan high performance", 12 }, { L"power plan power saver", 13 }
            };
            for (const auto& c : kCores) {
                if (norm == c.phrase) {
                    overlay_.postPill(host_hwnd_, ui_msg_, L"Command: " + norm, true, false);
                    if (host_hwnd_) PostMessageW(host_hwnd_, exec_msg_, static_cast<WPARAM>(ActionKind::CoreCmd), static_cast<LPARAM>(c.id));
                    triggerActionResult(c.id != 7 && c.id != 8 && c.id != 9);
                    return;
                }
            }

            // 4. Explicit screen click verbs ("double click", "right click", "click")
            if (norm.rfind(L"double click ", 0) == 0) {
                int idx = matchBestScreenGroup(curScreenGroups, AppConfig::trim(norm.substr(13)), 420);
                if (idx >= 0) performScreenHit(static_cast<size_t>(idx), ActionKind::ScreenDoubleClick);
                return;
            }
            if (norm.rfind(L"right click ", 0) == 0) {
                int idx = matchBestScreenGroup(curScreenGroups, AppConfig::trim(norm.substr(12)), 420);
                if (idx >= 0) performScreenHit(static_cast<size_t>(idx), ActionKind::ScreenRightClick);
                return;
            }
            if (norm.rfind(L"click ", 0) == 0) {
                int idx = matchBestScreenGroup(curScreenGroups, AppConfig::trim(norm.substr(6)), 400);
                if (idx >= 0) performScreenHit(static_cast<size_t>(idx), ActionKind::ScreenClick);
                return;
            }

            // 5. "open <target>" (checks live screen first, then installed apps) / "launch <app>"
            if (norm.rfind(L"open ", 0) == 0 || norm.rfind(L"launch ", 0) == 0) {
                bool isOpen = (norm.rfind(L"open ", 0) == 0);
                std::wstring tgt = AppConfig::trim(norm.substr(isOpen ? 5 : 7));
                if (isOpen) {
                    int sIdx = matchBestScreenGroup(curScreenGroups, tgt, 520);
                    if (sIdx >= 0) {
                        performScreenHit(static_cast<size_t>(sIdx), ActionKind::ScreenOpen);
                        return;
                    }
                }
                std::wstring disp, act;
                {
                    std::lock_guard<std::mutex> lk(catalog_mtx_);
                    int aIdx = matchBestCatalogEntry(app_catalog_, tgt, 460);
                    if (aIdx >= 0) {
                        disp = app_catalog_[static_cast<size_t>(aIdx)].display;
                        act = app_catalog_[static_cast<size_t>(aIdx)].path_or_action;
                    }
                }
                if (!act.empty()) {
                    overlay_.postPill(host_hwnd_, ui_msg_, L"Opening: " + disp, true, false);
                    ShellUtils::launchActionString(act);
                    triggerActionResult(true);
                }
                return;
            }

            // 6. Immediate bare-word screen click ("<text>" directly without saying "click"!)
            if (!cfg_ || cfg_->voice_bare_click) {
                int sIdx = matchBestScreenGroup(curScreenGroups, norm, 520);
                if (sIdx >= 0) {
                    performScreenHit(static_cast<size_t>(sIdx), ActionKind::ScreenClick);
                }
            }
        };

        auto performScreenScanAndCommit = [&](const wchar_t* pillPrefix, bool pushHotwords) {
            if (!cfg_) return;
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

            if (useSherpa) {
                if (pushHotwords && child_alive_.load(std::memory_order_relaxed)) {
                    std::string hw = buildHotwordsPayload(curScreenGroups);
                    std::lock_guard<std::mutex> ioLk(child_io_mtx_);
                    if (child_stdin_w_) sendIpcFrame(child_stdin_w_, kIpcHotwords, hw.data(), static_cast<uint32_t>(hw.size()));
                }
            } else if (sapiOk) {
                updateDynamicScreenGrammar(gramScreen, curScreenGroups, cfg_->voice_bare_click, false);
            }

            std::wstring readyMsg = curScreenGroups.empty()
                ? L"Listening..."
                : (L"Listening (" + std::to_wstring(curScreenGroups.size()) + L" targets)");
            overlay_.postPill(host_hwnd_, ui_msg_, readyMsg, true, true);
        };

        while (true) {
            HANDLE waits[4];
            DWORD nWaits = 0;
            waits[nWaits++] = h_stop_evt_;
            waits[nWaits++] = h_cmd_evt_;
            if (h_transcript_evt_) waits[nWaits++] = h_transcript_evt_;
            if (!useSherpa && sapiOk && hSapiEvt) waits[nWaits++] = hSapiEvt;

            DWORD waitMs = INFINITE;
            if (sessionActive && watchScreenRefresh) waitMs = 140;
            else if (useSherpa && !sessionActive && child_alive_.load(std::memory_order_relaxed)) waitMs = 1000;

            DWORD wr = WaitForMultipleObjects(nWaits, waits, FALSE, waitMs);
            if (wr == WAIT_OBJECT_0) break;

            // 1. Host control commands (BeginHold / EndHold / Reload)
            if (wr == WAIT_OBJECT_0 + 1) {
                int cmd = 0;
                {
                    std::lock_guard<std::mutex> lk(cmd_mtx_);
                    cmd = pending_cmd_;
                    pending_cmd_ = 0;
                    ResetEvent(h_cmd_evt_);
                }
                if (cmd == kCmdReload) {
                    rebuildAppAndFileCatalogs();
                    bool nowSherpa = discoverSherpaModelFiles().valid();
                    if (nowSherpa != useSherpa) {
                        useSherpa = nowSherpa;
                        if (!useSherpa && !sapiOk) {
                            sapiOk = initSapiOnWorker(reco, ctx, gramCore, gramFiles, gramScreen, langId, hSapiEvt, initErr);
                        }
                    }
                    if (!useSherpa && sapiOk) {
                        buildStaticCoreAndAppsGrammar(gramCore);
                        buildStaticFilesGrammar(gramFiles);
                    }
                } else if (cmd == kCmdBeginHold) {
                    sessionActive = true;
                    watchScreenRefresh = false;
                    sawChangeWaitingSettle = false;
                    disambigActive = false;
                    disambigHits.clear();
                    cancel_scan_flag_.store(false, std::memory_order_relaxed);
                    lastReleaseTick = 0;

                    if (useSherpa) {
                        // Start 16 kHz mic capture IMMEDIATELY so zero first syllables are lost while worker spawns!
                        {
                            std::lock_guard<std::mutex> lk(audio_q_mtx_);
                            pending_pcm_.clear();
                        }
                        {
                            std::lock_guard<std::mutex> lk(transcript_mtx_);
                            transcript_q_.clear();
                        }
                        mic_.start([this](const int16_t* s, size_t n) { pushMicAudio(s, n); });
                        if (ensureSherpaWorkerRunning()) {
                            performScreenScanAndCommit(L"Scanning screen...", false);
                            std::string hw = buildHotwordsPayload(curScreenGroups);
                            std::lock_guard<std::mutex> ioLk(child_io_mtx_);
                            if (child_stdin_w_) sendIpcFrame(child_stdin_w_, kIpcBegin, hw.data(), static_cast<uint32_t>(hw.size()));
                            flushPendingAudioToWorker();
                        } else {
                            mic_.stop();
                            overlay_.postPill(host_hwnd_, ui_msg_, L"Voice worker failed to start", true, false);
                        }
                    } else {
                        if (!sapiOk) {
                            overlay_.postPill(host_hwnd_, ui_msg_, initErr.empty() ? L"Voice unavailable" : initErr, true, false);
                            continue;
                        }
                        reco->SetRecoState(SPRST_ACTIVE);
                        performScreenScanAndCommit(L"Scanning screen...", false);
                    }
                } else if (cmd == kCmdEndHold) {
                    sessionActive = false;
                    watchScreenRefresh = false;
                    sawChangeWaitingSettle = false;
                    cancel_scan_flag_.store(true, std::memory_order_relaxed);

                    if (useSherpa) {
                        mic_.stop();
                        flushPendingAudioToWorker();
                        {
                            std::lock_guard<std::mutex> ioLk(child_io_mtx_);
                            if (child_stdin_w_) sendIpcFrame(child_stdin_w_, kIpcEnd, nullptr, 0);
                        }
                        // Briefly wait (up to 350ms) for tail flush final utterance so single Hold-Speak-Release clicks execute!
                        ULONGLONG waitEnd = GetTickCount64() + 350ULL;
                        while (GetTickCount64() < waitEnd && child_alive_.load(std::memory_order_relaxed)) {
                            std::pair<bool, std::wstring> item;
                            bool gotFinal = false;
                            {
                                std::lock_guard<std::mutex> lk(transcript_mtx_);
                                while (!transcript_q_.empty()) {
                                    item = std::move(transcript_q_.front());
                                    transcript_q_.pop_front();
                                    if (item.first) { gotFinal = true; break; }
                                }
                            }
                            if (gotFinal) {
                                dispatchSherpaTranscript(item.second);
                                break;
                            }
                            Sleep(15);
                        }
                        lastReleaseTick = GetTickCount64();
                    } else if (sapiOk && reco) {
                        reco->SetRecoState(SPRST_INACTIVE);
                        clearDynamicScreenGrammar(gramScreen);
                    }

                    disambigActive = false;
                    disambigHits.clear();
                    curScreenGroups.clear();
                    curScreenGroups.shrink_to_fit();
                    overlay_.postBadges(host_hwnd_, ui_msg_, {}, false);
                    overlay_.postPill(host_hwnd_, ui_msg_, L"", false, false);
                }
            }

            // 2a. Handle live Sherpa-ONNX partial & final transcripts while Ctrl is held
            if (useSherpa && sessionActive && hold_active_.load(std::memory_order_relaxed)) {
                std::deque<std::pair<bool, std::wstring>> items;
                {
                    std::lock_guard<std::mutex> lk(transcript_mtx_);
                    items.swap(transcript_q_);
                    if (h_transcript_evt_) ResetEvent(h_transcript_evt_);
                }
                for (const auto& [isFinal, txt] : items) {
                    if (isFinal) {
                        dispatchSherpaTranscript(txt);
                    } else if (!txt.empty() && !disambigActive) {
                        overlay_.postPill(host_hwnd_, ui_msg_, L"\"" + txt + L"\"", true, true);
                    }
                }
            }

            // 2b. Handle SAPI fallback recognition events when Sherpa-ONNX isn't installed
            if (!useSherpa && sapiOk && hSapiEvt && sessionActive) {
                SPEVENT ev{};
                while (ctx && ctx->GetEvents(1, &ev, nullptr) == S_OK) {
                    if (ev.eEventId == SPEI_RECOGNITION && ev.lParam && hold_active_.load(std::memory_order_relaxed)) {
                        ISpRecoResult* res = reinterpret_cast<ISpRecoResult*>(ev.lParam);
                        SPPHRASE* phrase = nullptr;
                        if (SUCCEEDED(res->GetPhrase(&phrase)) && phrase) {
                            float conf = phrase->Rule.SREngineConfidence;
                            float minConf = cfg_ ? std::clamp(cfg_->voice_min_confidence, 30, 95) / 100.0f : 0.62f;
                            if (phrase->pProperties) {
                                uint32_t propId = phrase->pProperties->ulId;
                                ActionKind kind = unpackKind(propId);
                                uint32_t idx = unpackIndex(propId);
                                float reqConf = (kind == ActionKind::CoreCmd && (idx == 7 || idx == 8 || idx == 9)) ? std::max(minConf, 0.80f) : minConf;
                                if (conf >= reqConf || phrase->Rule.Confidence == SP_HIGH_CONFIDENCE) {
                                    if (kind == ActionKind::DisambigCancel && disambigActive) {
                                        disambigActive = false; disambigHits.clear();
                                        overlay_.postBadges(host_hwnd_, ui_msg_, {}, false);
                                        updateDynamicScreenGrammar(gramScreen, curScreenGroups, cfg_->voice_bare_click, false);
                                        overlay_.postPill(host_hwnd_, ui_msg_, L"Listening...", true, true);
                                    } else if (kind == ActionKind::DisambigChoice && disambigActive && idx < disambigHits.size()) {
                                        ScreenHit chosen = disambigHits[idx];
                                        ActionKind ck = disambigKind;
                                        disambigActive = false; disambigHits.clear();
                                        overlay_.postBadges(host_hwnd_, ui_msg_, {}, false);
                                        updateDynamicScreenGrammar(gramScreen, curScreenGroups, cfg_->voice_bare_click, false);
                                        executeHitClick(chosen, ck);
                                        overlay_.postPill(host_hwnd_, ui_msg_, L"Clicked: " + chosen.display_label, true, false);
                                        triggerActionResult(true);
                                    } else if (kind == ActionKind::ScreenClick || kind == ActionKind::ScreenOpen ||
                                               kind == ActionKind::ScreenDoubleClick || kind == ActionKind::ScreenRightClick) {
                                        performScreenHit(idx, kind);
                                    } else if (kind == ActionKind::CoreCmd) {
                                        overlay_.postPill(host_hwnd_, ui_msg_, L"Command executed", true, false);
                                        if (host_hwnd_) PostMessageW(host_hwnd_, exec_msg_, static_cast<WPARAM>(ActionKind::CoreCmd), static_cast<LPARAM>(idx));
                                        triggerActionResult(idx != 7 && idx != 8 && idx != 9);
                                    } else if (kind == ActionKind::AppLaunch) {
                                        std::wstring disp, act;
                                        { std::lock_guard<std::mutex> lk(catalog_mtx_); if (idx < app_catalog_.size()) { disp = app_catalog_[idx].display; act = app_catalog_[idx].path_or_action; } }
                                        if (!act.empty()) { overlay_.postPill(host_hwnd_, ui_msg_, L"Opening: " + disp, true, false); ShellUtils::launchActionString(act); triggerActionResult(true); }
                                    } else if (kind == ActionKind::FileLaunch) {
                                        std::wstring disp, path;
                                        { std::lock_guard<std::mutex> lk(catalog_mtx_); if (idx < file_catalog_.size()) { disp = file_catalog_[idx].display; path = file_catalog_[idx].path_or_action; } }
                                        if (!path.empty()) { overlay_.postPill(host_hwnd_, ui_msg_, L"Opening file: " + disp, true, false); ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL); triggerActionResult(true); }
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
                    watchScreenRefresh = false;
                    sawChangeWaitingSettle = false;
                    overlay_.postPill(host_hwnd_, ui_msg_,
                        L"Listening (" + std::to_wstring(curScreenGroups.size()) + L" targets)", true, true);
                } else if ((now - watchStartTick) >= 240ULL && (now - lastPollTick) >= 150ULL) {
                    lastPollTick = now;
                    HWND curFg = GetForegroundWindow();
                    CaptureFrame probe = captureActiveSurface(curFg, false);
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
                                settleThumb = probe.thumb;
                                changeDetectedTick = now;
                            } else if ((now - changeDetectedTick) >= 140ULL) {
                                watchScreenRefresh = false;
                                sawChangeWaitingSettle = false;
                                performScreenScanAndCommit(L"Re-scanning screen...", true);
                            }
                        }
                    }
                }
            }

            // 4. 0 MB Idle Auto-Unload: shut down Sherpa-ONNX worker process cleanly after idle timeout!
            if (useSherpa && !sessionActive && child_alive_.load(std::memory_order_relaxed) && lastReleaseTick > 0) {
                ULONGLONG idleLimitMs = static_cast<ULONGLONG>(cfg_ ? std::clamp(cfg_->voice_worker_idle_sec, 15, 300) : 60) * 1000ULL;
                if ((GetTickCount64() - lastReleaseTick) >= idleLimitMs) {
                    shutdownSherpaWorker();
                    lastReleaseTick = 0;
                }
            }
        }

        mic_.stop();
        shutdownSherpaWorker();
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
        h_transcript_evt_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        worker_ = std::thread([this]() { workerLoop(); });
    }

    void shutdown() {
        hold_active_.store(false, std::memory_order_relaxed);
        cancel_scan_flag_.store(true, std::memory_order_relaxed);
        if (h_stop_evt_) SetEvent(h_stop_evt_);
        if (worker_.joinable()) worker_.join();
        if (h_stop_evt_) { CloseHandle(h_stop_evt_); h_stop_evt_ = nullptr; }
        if (h_cmd_evt_) { CloseHandle(h_cmd_evt_); h_cmd_evt_ = nullptr; }
        if (h_transcript_evt_) { CloseHandle(h_transcript_evt_); h_transcript_evt_ = nullptr; }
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
                if (auto fn = reinterpret_cast<FnSuspend>(GetProcAddress(mod, "SetSuspendState"))) fn(FALSE, FALSE, FALSE);
            }
            break;
        }
        case 9: {
            using FnSuspend = BOOLEAN(WINAPI*)(BOOLEAN, BOOLEAN, BOOLEAN);
            bool ok = false;
            if (HMODULE mod = LoadLibraryW(L"powrprof.dll")) {
                if (auto fn = reinterpret_cast<FnSuspend>(GetProcAddress(mod, "SetSuspendState"))) ok = fn(TRUE, FALSE, FALSE) != FALSE;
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
