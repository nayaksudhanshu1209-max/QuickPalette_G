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
#include <winhttp.h>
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

// ==================== OFFLINE WHISPER.CPP (0 MB IDLE) + PHONETIC MATCHER + HYBRID UIA & OCR ====================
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

    // ==================== WHISPER.CPP DISCOVERY, WAV ENCODER & LOCALHOST WINHTTP ====================
    struct WhisperFiles {
        std::wstring voice_dir;
        std::wstring server_exe;
        std::wstring cli_exe;
        std::wstring model_bin;
        std::wstring model_name;

        bool hasServer() const { return !server_exe.empty() && !model_bin.empty(); }
        bool hasCli()    const { return !cli_exe.empty() && !model_bin.empty(); }
        bool valid()     const { return hasServer() || hasCli(); }
    };

    static WhisperFiles discoverWhisperFiles() {
        WhisperFiles wf;
        std::filesystem::path vdir = std::filesystem::path(AppConfig::getExeDir()) / L"voice";
        std::error_code ec;
        if (!std::filesystem::exists(vdir, ec)) return wf;
        wf.voice_dir = vdir.wstring();

        int bestModelRank = -1;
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
                if (fn == L"whisper-server.exe" || fn == L"server.exe") {
                    if (wf.server_exe.empty() || fn == L"whisper-server.exe") wf.server_exe = ep.wstring();
                } else if (fn == L"whisper-cli.exe" || fn == L"main.exe") {
                    if (wf.cli_exe.empty() || fn == L"whisper-cli.exe") wf.cli_exe = ep.wstring();
                } else if (fn.size() > 4 && fn.substr(fn.size() - 4) == L".bin") {
                    // Ignore Silero VAD models when choosing the main Whisper ASR model
                    if (fn.find(L"silero") != std::wstring::npos || fn.find(L"vad") != std::wstring::npos) continue;
                    int rank = 10;
                    if (fn.find(L"ggml") != std::wstring::npos) rank += 20;
                    if (fn.find(L".en") != std::wstring::npos) rank += 15;
                    if (fn.find(L"q5_1") != std::wstring::npos || fn.find(L"q5_0") != std::wstring::npos) rank += 12;
                    else if (fn.find(L"q8_0") != std::wstring::npos) rank += 10;
                    if (fn.find(L"base") != std::wstring::npos) rank += 8;
                    else if (fn.find(L"small") != std::wstring::npos) rank += 7;
                    else if (fn.find(L"tiny") != std::wstring::npos) rank += 6;
                    else if (fn.find(L"turbo") != std::wstring::npos) rank += 9;
                    if (rank > bestModelRank) {
                        bestModelRank = rank;
                        wf.model_bin = ep.wstring();
                        wf.model_name = ep.filename().wstring();
                    }
                }
            }
        };
        scanDir(vdir, 0, scanDir);
        return wf;
    }

    static std::vector<uint8_t> buildWav16kMono(const int16_t* samples, size_t sampleCount) {
        const uint32_t dataBytes = static_cast<uint32_t>(sampleCount * sizeof(int16_t));
        const uint32_t riffSize  = 36u + dataBytes;
        std::vector<uint8_t> wav(44 + dataBytes);

        auto putU16 = [&](size_t off, uint16_t v) {
            wav[off]     = static_cast<uint8_t>(v & 0xFFu);
            wav[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        };
        auto putU32 = [&](size_t off, uint32_t v) {
            wav[off]     = static_cast<uint8_t>(v & 0xFFu);
            wav[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
            wav[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
            wav[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
        };

        memcpy(wav.data() + 0,  "RIFF", 4);
        putU32(4, riffSize);
        memcpy(wav.data() + 8,  "WAVE", 4);
        memcpy(wav.data() + 12, "fmt ", 4);
        putU32(16, 16u);        // PCM fmt chunk size
        putU16(20, 1u);         // PCM format
        putU16(22, 1u);         // Mono
        putU32(24, 16000u);     // Sample rate
        putU32(28, 32000u);     // Byte rate
        putU16(32, 2u);         // Block align
        putU16(34, 16u);        // Bits per sample
        memcpy(wav.data() + 36, "data", 4);
        putU32(40, dataBytes);
        if (dataBytes > 0 && samples) {
            memcpy(wav.data() + 44, samples, dataBytes);
        }
        return wav;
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

    // Strips Whisper non-speech tokens like [BLANK_AUDIO], (music), [inaudible], etc.
    static std::wstring stripWhisperArtifacts(const std::wstring& raw) {
        std::wstring out;
        out.reserve(raw.size());
        int sqDepth = 0, paDepth = 0;
        for (wchar_t c : raw) {
            if (c == L'[') { sqDepth++; continue; }
            if (c == L']') { if (sqDepth > 0) sqDepth--; continue; }
            if (c == L'(') { paDepth++; continue; }
            if (c == L')') { if (paDepth > 0) paDepth--; continue; }
            if (sqDepth == 0 && paDepth == 0) out.push_back(c);
        }
        std::wstring trimmed = AppConfig::trim(out);
        std::wstring low = toLowerW(trimmed);
        // Filter classic single-phrase Whisper silence hallucinations
        if (low == L"thank you" || low == L"thanks for watching" || low == L"you" || low == L"bye" ||
            low == L"thank you." || low == L"thanks." || low == L"subtitles by") {
            return L"";
        }
        return trimmed;
    }

    // ==================== PHONETIC + FUZZY MATCHER (TURNS NEAR-MISSES INTO EXACT CLICKS) ====================
    static std::wstring phoneticWordKey(const std::wstring& word) {
        if (word.empty()) return L"";
        std::wstring s;
        for (wchar_t c : word) {
            if (iswalnum(c)) s.push_back(static_cast<wchar_t>(towlower(c)));
        }
        if (s.empty()) return L"";
        // Keep pure short numbers verbatim ("1", "2", "404")
        bool allDig = true;
        for (wchar_t c : s) if (!iswdigit(c)) { allDig = false; break; }
        if (allDig) return s;

        // Normalize common English digraphs & silent prefixes
        if (s.rfind(L"kn", 0) == 0 || s.rfind(L"gn", 0) == 0 || s.rfind(L"pn", 0) == 0) s.erase(0, 1);
        else if (s.rfind(L"wr", 0) == 0) s.erase(0, 1);
        else if (s.rfind(L"wh", 0) == 0) s.erase(1, 1);

        std::wstring mapped;
        mapped.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            wchar_t c = s[i];
            wchar_t n = (i + 1 < s.size()) ? s[i + 1] : L'\0';
            if (c == L'p' && n == L'h') { mapped.push_back(L'f'); i++; continue; }
            if (c == L'c' && n == L'k') { mapped.push_back(L'k'); i++; continue; }
            if (c == L't' && n == L'h') { mapped.push_back(L't'); i++; continue; }
            if (c == L's' && n == L'h') { mapped.push_back(L's'); i++; continue; }
            if (c == L'c' && n == L'h') { mapped.push_back(L'k'); i++; continue; }
            if (c == L'g' && n == L'h') { if (i == 0) mapped.push_back(L'g'); i++; continue; }
            if (c == L'n' && n == L'g') { mapped.push_back(L'n'); i++; continue; }

            switch (c) {
            case L'c': case L'q': mapped.push_back((n == L'e' || n == L'i' || n == L'y') ? L's' : L'k'); break;
            case L'x': mapped += L"ks"; break;
            case L'z': mapped.push_back(L's'); break;
            case L'v': mapped.push_back(L'f'); break;
            case L'j': mapped.push_back(L'g'); break;
            case L'd': mapped.push_back(L't'); break;
            case L'p': mapped.push_back(L'b'); break;
            case L'y': mapped.push_back(L'i'); break;
            case L'h': case L'w':
                break;
            default:
                mapped.push_back(c);
                break;
            }
        }

        // Keep leading vowel only if original word started with a vowel; drop interior vowels & consecutive dupes
        auto isVowel = [](wchar_t ch) {
            return ch == L'a' || ch == L'e' || ch == L'i' || ch == L'o' || ch == L'u';
        };
        bool origStartsVowel = !s.empty() && isVowel(s[0]);
        std::wstring key;
        key.reserve(mapped.size());
        for (size_t i = 0; i < mapped.size(); ++i) {
            wchar_t c = mapped[i];
            if (isVowel(c) && !(i == 0 && origStartsVowel)) continue;
            if (!key.empty() && key.back() == c) continue;
            key.push_back(c);
        }
        return key;
    }

    static std::wstring phoneticPhraseKey(const std::wstring& phrase) {
        auto words = splitWords(phrase);
        std::wstring joined;
        for (const auto& w : words) {
            std::wstring wk = phoneticWordKey(w);
            for (wchar_t ch : wk) {
                if (!joined.empty() && joined.back() == ch) continue;
                joined.push_back(ch);
            }
        }
        return joined;
    }

    static int combinedVoiceMatchScore(const std::wstring& queryNorm, const std::wstring& targetNorm) {
        if (queryNorm.empty() || targetNorm.empty()) return 0;
        if (queryNorm == targetNorm) return 1000;

        int best = fuzzyScore(queryNorm, targetNorm);

        // Phonetic match handles "set things" -> "settings", "get hub" -> "github", "knew tab" -> "new tab", "claws" -> "close"
        std::wstring pq = phoneticPhraseKey(queryNorm);
        std::wstring pt = phoneticPhraseKey(targetNorm);
        if (!pq.empty() && !pt.empty()) {
            if (pq == pt && pq.size() >= 2) {
                best = std::max(best, 780);
            } else if (pq.size() >= 4 && pt.size() >= 4) {
                int d = editDistance(pq, pt);
                if (d == 1) best = std::max(best, 580);
            }
        }
        return best;
    }

    // Dynamic winmm.dll 16 kHz mono PCM microphone capture (zero CMakeLists.txt link edits!)
    class WaveMicRecorder {
        using FnWaveInOpen   = MMRESULT(WINAPI*)(LPHWAVEIN, UINT, LPCWAVEFORMATEX, DWORD_PTR, DWORD_PTR, DWORD);
        using FnWaveInPrep   = MMRESULT(WINAPI*)(HWAVEIN, LPWAVEHDR, UINT);
        using FnWaveInAdd    = MMRESULT(WINAPI*)(HWAVEIN, LPWAVEHDR, UINT);
        using FnWaveInStart  = MMRESULT(WINAPI*)(HWAVEIN);
        using FnWaveInStop   = MMRESULT(WINAPI*)(HWAVEIN);
        using FnWaveInReset  = MMRESULT(WINAPI*)(HWAVEIN);
        using FnWaveInUnprep = MMRESULT(WINAPI*)(HWAVEIN, LPWAVEHDR, UINT);
        using FnWaveInClose  = MMRESULT(WINAPI*)(HWAVEIN);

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

    // ==================== ADAPTIVE RMS VAD SEGMENTER (FOR CHAINED HOLD-RIGHT-CTRL) ====================
    class EnergyVadSegmenter {
        static constexpr size_t kPreRollMax = 4800;    // 300 ms pre-roll @ 16 kHz
        static constexpr size_t kMaxUtterance = 128000;// 8.0 s safety cap
        static constexpr int    kSilenceFramesEnd = 5; // ~500 ms trailing silence ends chained utterance

        std::mutex mtx_;
        std::vector<int16_t> pre_roll_;
        std::vector<int16_t> cur_utt_;
        bool in_speech_ = false;
        int speech_frames_ = 0;
        int silent_frames_ = 0;
        float noise_rms_ = 160.0f;

    public:
        void reset() {
            std::lock_guard<std::mutex> lk(mtx_);
            pre_roll_.clear();
            cur_utt_.clear();
            in_speech_ = false;
            speech_frames_ = 0;
            silent_frames_ = 0;
            noise_rms_ = 160.0f;
        }

        // Returns non-empty PCM clip when a chained mid-hold utterance finishes via trailing silence
        std::vector<int16_t> pushChunk(const int16_t* samples, size_t count) {
            std::vector<int16_t> finished;
            if (!samples || count == 0) return finished;

            double sumSq = 0.0;
            int peak = 0;
            for (size_t i = 0; i < count; ++i) {
                int v = static_cast<int>(samples[i]);
                int av = v < 0 ? -v : v;
                if (av > peak) peak = av;
                sumSq += static_cast<double>(v) * static_cast<double>(v);
            }
            float rms = static_cast<float>(std::sqrt(sumSq / static_cast<double>(count)));

            std::lock_guard<std::mutex> lk(mtx_);
            float thresh = std::max(360.0f, noise_rms_ * 2.5f);
            bool isSpeech = (rms >= thresh) || (peak >= 1650 && rms >= 240.0f);

            if (!in_speech_) {
                if (isSpeech) {
                    in_speech_ = true;
                    speech_frames_ = 1;
                    silent_frames_ = 0;
                    cur_utt_.clear();
                    cur_utt_.insert(cur_utt_.end(), pre_roll_.begin(), pre_roll_.end());
                    cur_utt_.insert(cur_utt_.end(), samples, samples + count);
                } else {
                    noise_rms_ = noise_rms_ * 0.90f + std::min(rms, 600.0f) * 0.10f;
                    pre_roll_.insert(pre_roll_.end(), samples, samples + count);
                    if (pre_roll_.size() > kPreRollMax) {
                        pre_roll_.erase(pre_roll_.begin(), pre_roll_.begin() + (pre_roll_.size() - kPreRollMax));
                    }
                }
            } else {
                cur_utt_.insert(cur_utt_.end(), samples, samples + count);
                if (isSpeech) {
                    speech_frames_++;
                    silent_frames_ = 0;
                } else {
                    silent_frames_++;
                }

                if ((silent_frames_ >= kSilenceFramesEnd && speech_frames_ >= 2) || cur_utt_.size() >= kMaxUtterance) {
                    finished.swap(cur_utt_);
                    in_speech_ = false;
                    speech_frames_ = 0;
                    silent_frames_ = 0;
                    pre_roll_.clear();
                }
            }
            return finished;
        }

        // Instant flush when user releases Right Ctrl (0 ms VAD wait for single commands!)
        std::vector<int16_t> flushOnRelease() {
            std::lock_guard<std::mutex> lk(mtx_);
            std::vector<int16_t> out;
            if (in_speech_ && speech_frames_ >= 1 && cur_utt_.size() >= 2400) {
                out.swap(cur_utt_);
            }
            in_speech_ = false;
            speech_frames_ = 0;
            silent_frames_ = 0;
            pre_roll_.clear();
            cur_utt_.clear();
            return out;
        }
    };

    // ==================== LOCALHOST WINHTTP CLIENT FOR WHISPER-SERVER.EXE ====================
    static bool whisperServerHealthCheck(INTERNET_PORT port) {
        HINTERNET hSess = WinHttpOpen(L"QuickPaletteWhisper/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSess) return false;
        WinHttpSetTimeouts(hSess, 250, 250, 250, 250);
        HINTERNET hConn = WinHttpConnect(hSess, L"127.0.0.1", port, 0);
        bool ok = false;
        if (hConn) {
            HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", L"/health", nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
            if (hReq) {
                if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                    WinHttpReceiveResponse(hReq, nullptr)) {
                    DWORD sc = 0, sz = sizeof(sc);
                    if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                            WINHTTP_HEADER_NAME_BY_INDEX, &sc, &sz, WINHTTP_NO_HEADER_INDEX)) {
                        ok = (sc == 200 || sc == 404); // Any HTTP response from whisper-server means socket is listening
                    }
                }
                WinHttpCloseHandle(hReq);
            }
            WinHttpCloseHandle(hConn);
        }
        WinHttpCloseHandle(hSess);
        return ok;
    }

    static std::string buildWhisperMultipartBody(const std::vector<uint8_t>& wavBytes,
                                                 const std::string& promptUtf8,
                                                 const std::string& boundary) {
        std::string body;
        body.reserve(wavBytes.size() + promptUtf8.size() + 1024);

        auto addField = [&](const char* name, const std::string& val) {
            body += "--" + boundary + "\r\n";
            body += "Content-Disposition: form-data; name=\"" + std::string(name) + "\"\r\n\r\n";
            body += val + "\r\n";
        };

        body += "--" + boundary + "\r\n";
        body += "Content-Disposition: form-data; name=\"file\"; filename=\"clip.wav\"\r\n";
        body += "Content-Type: audio/wav\r\n\r\n";
        body.append(reinterpret_cast<const char*>(wavBytes.data()), wavBytes.size());
        body += "\r\n";

        addField("language", "en");
        addField("temperature", "0.0");
        addField("temperature_inc", "0.0");
        addField("no_speech_thold", "0.6");
        addField("response_format", "json");
        if (!promptUtf8.empty()) {
            addField("prompt", promptUtf8);
        }

        body += "--" + boundary + "--\r\n";
        return body;
    }

    static bool postWavToWhisperServer(INTERNET_PORT port,
                                       const std::vector<uint8_t>& wavBytes,
                                       const std::string& promptUtf8,
                                       std::string& outTextUtf8) {
        outTextUtf8.clear();
        const std::string boundary = "----QuickPaletteWhisperBoundary9f8e7d";
        std::string body = buildWhisperMultipartBody(wavBytes, promptUtf8, boundary);

        HINTERNET hSess = WinHttpOpen(L"QuickPaletteWhisper/1.0", WINHTTP_ACCESS_TYPE_NO_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSess) return false;
        WinHttpSetTimeouts(hSess, 2000, 2000, 5000, 15000);

        bool ok = false;
        HINTERNET hConn = WinHttpConnect(hSess, L"127.0.0.1", port, 0);
        if (hConn) {
            HINTERNET hReq = WinHttpOpenRequest(hConn, L"POST", L"/inference", nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
            if (hReq) {
                std::wstring hdr = L"Content-Type: multipart/form-data; boundary=" + AppConfig::fromUtf8(boundary) + L"\r\n";
                if (WinHttpSendRequest(hReq, hdr.c_str(), static_cast<DWORD>(hdr.size()),
                                       body.data(), static_cast<DWORD>(body.size()),
                                       static_cast<DWORD>(body.size()), 0) &&
                    WinHttpReceiveResponse(hReq, nullptr)) {
                    DWORD sc = 0, sz = sizeof(sc);
                    WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                        WINHTTP_HEADER_NAME_BY_INDEX, &sc, &sz, WINHTTP_NO_HEADER_INDEX);
                    std::string resp;
                    DWORD avail = 0;
                    while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                        size_t oldSz = resp.size();
                        resp.resize(oldSz + avail);
                        DWORD got = 0;
                        if (WinHttpReadData(hReq, resp.data() + oldSz, avail, &got)) {
                            resp.resize(oldSz + got);
                        } else {
                            resp.resize(oldSz);
                            break;
                        }
                    }
                    if (sc == 200 && !resp.empty()) {
                        outTextUtf8 = extractJsonTextField(resp);
                        ok = true;
                    }
                }
                WinHttpCloseHandle(hReq);
            }
            WinHttpCloseHandle(hConn);
        }
        WinHttpCloseHandle(hSess);
        return ok;
    }

    // Fallback one-shot CLI transcription if user placed whisper-cli.exe without whisper-server.exe
    static bool runWhisperCliFallback(const WhisperFiles& wf,
                                      const std::vector<uint8_t>& wavBytes,
                                      const std::string& promptUtf8,
                                      std::string& outTextUtf8) {
        outTextUtf8.clear();
        if (!wf.hasCli() || wavBytes.empty()) return false;

        wchar_t tmpDir[MAX_PATH]{};
        if (!GetTempPathW(MAX_PATH, tmpDir)) return false;
        std::wstring wavPath = std::wstring(tmpDir) + L"qp_voice_" + std::to_wstring(GetTickCount64()) + L".wav";
        {
            std::ofstream f(std::filesystem::path(wavPath), std::ios::binary | std::ios::trunc);
            if (!f.is_open()) return false;
            f.write(reinterpret_cast<const char*>(wavBytes.data()), static_cast<std::streamsize>(wavBytes.size()));
        }

        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;
        HANDLE hOutR = nullptr, hOutW = nullptr;
        if (!CreatePipe(&hOutR, &hOutW, &sa, 16384)) {
            DeleteFileW(wavPath.c_str());
            return false;
        }
        SetHandleInformation(hOutR, HANDLE_FLAG_INHERIT, 0);

        unsigned int threads = std::clamp(std::thread::hardware_concurrency(), 2u, 4u);
        std::wstring cmd = L"\"" + wf.cli_exe + L"\" -m \"" + wf.model_bin + L"\" -f \"" + wavPath +
                           L"\" -l en -t " + std::to_wstring(threads) + L" -nt -np -nc -sns";
        if (!promptUtf8.empty()) {
            std::wstring pw = AppConfig::fromUtf8(promptUtf8);
            for (auto& ch : pw) if (ch == L'"') ch = L' ';
            cmd += L" --prompt \"" + pw + L"\"";
        }

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdOutput = hOutW;
        si.hStdError  = nullptr;

        PROCESS_INFORMATION pi{};
        BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE,
            CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, wf.voice_dir.c_str(), &si, &pi);
        CloseHandle(hOutW);

        std::string rawOut;
        if (ok) {
            CloseHandle(pi.hThread);
            char buf[1024];
            DWORD got = 0;
            while (ReadFile(hOutR, buf, sizeof(buf), &got, nullptr) && got > 0) {
                rawOut.append(buf, got);
            }
            WaitForSingleObject(pi.hProcess, 4000);
            CloseHandle(pi.hProcess);
        }
        CloseHandle(hOutR);
        DeleteFileW(wavPath.c_str());

        if (!ok) return false;
        outTextUtf8 = rawOut;
        return true;
    }

    // ==================== TRANSCRIPT COMMAND ROUTER (WHISPER.CPP -> CORE / APPS / FILES / SCREEN) ====================
    static std::wstring normalizeTranscriptText(const std::wstring& raw) {
        return sanitizeSpokenPhrase(stripWhisperArtifacts(raw), 10);
    }

    static int parseSpokenDigit1To9(const std::wstring& norm) {
        std::wstring t = norm;
        if (t.rfind(L"click ", 0) == 0) t = AppConfig::trim(t.substr(6));
        if (t == L"1" || t == L"one" || t == L"won") return 0;
        if (t == L"2" || t == L"two" || t == L"to" || t == L"too") return 1;
        if (t == L"3" || t == L"three" || t == L"tree") return 2;
        if (t == L"4" || t == L"four" || t == L"for") return 3;
        if (t == L"5" || t == L"five") return 4;
        if (t == L"6" || t == L"six") return 5;
        if (t == L"7" || t == L"seven") return 6;
        if (t == L"8" || t == L"eight" || t == L"ate") return 7;
        if (t == L"9" || t == L"nine") return 8;
        return -1;
    }

    static int matchBestScreenGroup(const std::vector<ScreenTargetGroup>& groups,
                                    const std::wstring& queryNorm,
                                    int minScore) {
        if (queryNorm.empty() || groups.empty()) return -1;
        int bestIdx = -1;
        int bestScore = minScore - 1;
        for (size_t i = 0; i < groups.size(); ++i) {
            int sc = combinedVoiceMatchScore(queryNorm, groups[i].spoken_phrase);
            if (sc > bestScore) {
                bestScore = sc;
                bestIdx = static_cast<int>(i);
            }
        }
        return bestIdx;
    }

    static int matchBestCatalogEntry(const std::vector<IndexedEntry>& entries,
                                     const std::wstring& queryNorm,
                                     int minScore) {
        if (queryNorm.empty() || entries.empty()) return -1;
        int bestIdx = -1;
        int bestScore = minScore - 1;
        for (size_t i = 0; i < entries.size(); ++i) {
            int sc = combinedVoiceMatchScore(queryNorm, entries[i].spoken);
            if (sc > bestScore) {
                bestScore = sc;
                bestIdx = static_cast<int>(i);
            }
        }
        return bestIdx;
    }

    static std::string buildWhisperScreenPrompt(const std::vector<ScreenTargetGroup>& groups) {
        std::string out;
        for (size_t i = 0; i < groups.size() && out.size() < 220; ++i) {
            const std::wstring& lbl = groups[i].display_label.empty() ? groups[i].spoken_phrase : groups[i].display_label;
            if (lbl.size() < 2 || lbl.size() > 26) continue;
            std::string u = AppConfig::toUtf8(lbl);
            if (!out.empty()) out += ", ";
            out += u;
        }
        return out;
    }

    // ==================== SAPI 5.4 FALLBACK + WHISPER.CPP 0 MB IDLE MANAGER ====================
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
        if (FAILED(hr) || !outReco) { outErr = L"SAPI recognizer unavailable."; return false; }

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

    // ==================== WHISPER-SERVER.EXE CHILD LIFECYCLE (0 MB IDLE + JOB-OBJECT SAFE) ====================
    HANDLE whisper_job_ = nullptr;
    HANDLE whisper_proc_ = nullptr;
    INTERNET_PORT whisper_port_ = 18741;
    std::atomic<bool> whisper_ready_{ false };
    std::mutex utt_mtx_;
    std::deque<std::vector<int16_t>> utt_queue_;
    HANDLE h_utt_evt_ = nullptr;
    WaveMicRecorder mic_;
    EnergyVadSegmenter vad_;

    void ensureJobObject() {
        if (whisper_job_) return;
        whisper_job_ = CreateJobObjectW(nullptr, nullptr);
        if (whisper_job_) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
            jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(whisper_job_, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
        }
    }

    bool isWhisperServerAlive() const {
        if (!whisper_proc_) return false;
        DWORD code = 0;
        return GetExitCodeProcess(whisper_proc_, &code) && code == STILL_ACTIVE;
    }

    void stopWhisperServer() {
        whisper_ready_.store(false, std::memory_order_relaxed);
        if (whisper_proc_) {
            TerminateProcess(whisper_proc_, 0);
            WaitForSingleObject(whisper_proc_, 500);
            CloseHandle(whisper_proc_);
            whisper_proc_ = nullptr;
        }
    }

    bool spawnWhisperServerAsync(const WhisperFiles& wf) {
        if (isWhisperServerAlive()) return true;
        stopWhisperServer();
        if (!wf.hasServer()) return false;

        ensureJobObject();
        unsigned int threads = std::clamp(std::thread::hardware_concurrency(), 2u, 4u);

        auto trySpawn = [&](bool fullFlags) -> bool {
            std::wstring cmd = L"\"" + wf.server_exe + L"\" -m \"" + wf.model_bin +
                               L"\" --host 127.0.0.1 --port " + std::to_wstring(whisper_port_) +
                               L" -l en -t " + std::to_wstring(threads);
            if (fullFlags) {
                cmd += L" --no-timestamps -nc -sns -fa";
            }

            STARTUPINFOW si{};
            si.cb = sizeof(si);
            si.dwFlags = STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_HIDE;

            PROCESS_INFORMATION pi{};
            BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, wf.voice_dir.c_str(), &si, &pi);
            if (!ok) return false;
            CloseHandle(pi.hThread);
            if (whisper_job_) AssignProcessToJobObject(whisper_job_, pi.hProcess);
            whisper_proc_ = pi.hProcess;
            return true;
        };

        if (!trySpawn(true)) {
            if (!trySpawn(false)) return false;
        }
        whisper_ready_.store(false, std::memory_order_relaxed);
        return true;
    }

    bool waitWhisperServerReady(const WhisperFiles& wf, DWORD timeoutMs) {
        if (whisper_ready_.load(std::memory_order_relaxed) && isWhisperServerAlive()) return true;
        if (!isWhisperServerAlive()) {
            // If full-flag launch exited immediately (older whisper-server build), retry with minimal flags!
            if (!wf.hasServer()) return false;
            unsigned int threads = std::clamp(std::thread::hardware_concurrency(), 2u, 4u);
            std::wstring cmd = L"\"" + wf.server_exe + L"\" -m \"" + wf.model_bin +
                               L"\" --host 127.0.0.1 --port " + std::to_wstring(whisper_port_) +
                               L" -l en -t " + std::to_wstring(threads);
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            si.dwFlags = STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_HIDE;
            PROCESS_INFORMATION pi{};
            if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                    CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, wf.voice_dir.c_str(), &si, &pi)) {
                CloseHandle(pi.hThread);
                if (whisper_job_) AssignProcessToJobObject(whisper_job_, pi.hProcess);
                whisper_proc_ = pi.hProcess;
            } else {
                return false;
            }
        }

        ULONGLONG deadline = GetTickCount64() + timeoutMs;
        while (GetTickCount64() < deadline && isWhisperServerAlive()) {
            if (whisperServerHealthCheck(whisper_port_)) {
                whisper_ready_.store(true, std::memory_order_relaxed);
                return true;
            }
            Sleep(35);
        }
        return false;
    }

    void workerLoop() {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        rebuildAppAndFileCatalogs();

        WhisperFiles wf = discoverWhisperFiles();
        bool useWhisper = wf.valid();

        ISpRecognizer* reco = nullptr;
        ISpRecoContext* ctx = nullptr;
        ISpRecoGrammar* gramCore = nullptr;
        ISpRecoGrammar* gramFiles = nullptr;
        ISpRecoGrammar* gramScreen = nullptr;
        LANGID langId = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
        HANDLE hSapiEvt = nullptr;
        std::wstring initErr;
        bool sapiOk = false;

        if (!useWhisper) {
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
                if (!useWhisper && sapiOk) updateDynamicScreenGrammar(gramScreen, curScreenGroups, false, true);
                overlay_.postPill(host_hwnd_, ui_msg_,
                    L"Say 1-" + std::to_wstring(std::min<size_t>(disambigHits.size(), 9)) +
                    L" for \"" + grp.display_label + L"\"", true, true);
            }
        };

        auto dispatchWhisperTranscript = [&](const std::wstring& rawText) {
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
                int idx = matchBestScreenGroup(curScreenGroups, AppConfig::trim(norm.substr(13)), 400);
                if (idx >= 0) performScreenHit(static_cast<size_t>(idx), ActionKind::ScreenDoubleClick);
                return;
            }
            if (norm.rfind(L"right click ", 0) == 0) {
                int idx = matchBestScreenGroup(curScreenGroups, AppConfig::trim(norm.substr(12)), 400);
                if (idx >= 0) performScreenHit(static_cast<size_t>(idx), ActionKind::ScreenRightClick);
                return;
            }
            if (norm.rfind(L"click ", 0) == 0) {
                int idx = matchBestScreenGroup(curScreenGroups, AppConfig::trim(norm.substr(6)), 380);
                if (idx >= 0) performScreenHit(static_cast<size_t>(idx), ActionKind::ScreenClick);
                return;
            }

            // 5. "open <target>" (checks live screen first, then installed apps) / "launch <app>"
            if (norm.rfind(L"open ", 0) == 0 || norm.rfind(L"launch ", 0) == 0) {
                bool isOpen = (norm.rfind(L"open ", 0) == 0);
                std::wstring tgt = AppConfig::trim(norm.substr(isOpen ? 5 : 7));
                if (isOpen) {
                    int sIdx = matchBestScreenGroup(curScreenGroups, tgt, 500);
                    if (sIdx >= 0) {
                        performScreenHit(static_cast<size_t>(sIdx), ActionKind::ScreenOpen);
                        return;
                    }
                }
                std::wstring disp, act;
                {
                    std::lock_guard<std::mutex> lk(catalog_mtx_);
                    int aIdx = matchBestCatalogEntry(app_catalog_, tgt, 440);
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
                int sIdx = matchBestScreenGroup(curScreenGroups, norm, 500);
                if (sIdx >= 0) {
                    performScreenHit(static_cast<size_t>(sIdx), ActionKind::ScreenClick);
                } else {
                    overlay_.postPill(host_hwnd_, ui_msg_, L"Heard: \"" + norm + L"\"", true, true);
                }
            }
        };

        auto transcribeAndDispatchPcm = [&](const std::vector<int16_t>& pcm, bool showListeningAfter) {
            if (pcm.size() < 2400) return; // < 150ms noise burst
            overlay_.postPill(host_hwnd_, ui_msg_, L"Transcribing...", true, false);
            std::vector<uint8_t> wav = buildWav16kMono(pcm.data(), pcm.size());
            std::string prompt = buildWhisperScreenPrompt(curScreenGroups);
            std::string textUtf8;
            bool ok = false;
            if (wf.hasServer()) {
                if (waitWhisperServerReady(wf, 5000)) {
                    ok = postWavToWhisperServer(whisper_port_, wav, prompt, textUtf8);
                }
            } else if (wf.hasCli()) {
                ok = runWhisperCliFallback(wf, wav, prompt, textUtf8);
            }

            if (ok && !textUtf8.empty()) {
                dispatchWhisperTranscript(AppConfig::fromUtf8(textUtf8));
            } else if (showListeningAfter && hold_active_.load(std::memory_order_relaxed)) {
                std::wstring readyMsg = curScreenGroups.empty()
                    ? L"Listening..."
                    : (L"Listening (" + std::to_wstring(curScreenGroups.size()) + L" targets)");
                overlay_.postPill(host_hwnd_, ui_msg_, readyMsg, true, true);
            }
        };

        auto performScreenScanAndCommit = [&](const wchar_t* pillPrefix) {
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

            if (!useWhisper && sapiOk) {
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
            if (h_utt_evt_) waits[nWaits++] = h_utt_evt_;
            if (!useWhisper && sapiOk && hSapiEvt) waits[nWaits++] = hSapiEvt;

            DWORD waitMs = INFINITE;
            if (sessionActive && watchScreenRefresh) waitMs = 140;
            else if (useWhisper && !sessionActive && isWhisperServerAlive()) waitMs = 1000;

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
                    wf = discoverWhisperFiles();
                    bool nowWhisper = wf.valid();
                    if (nowWhisper != useWhisper) {
                        stopWhisperServer();
                        useWhisper = nowWhisper;
                        if (!useWhisper && !sapiOk) {
                            sapiOk = initSapiOnWorker(reco, ctx, gramCore, gramFiles, gramScreen, langId, hSapiEvt, initErr);
                        }
                    }
                    if (!useWhisper && sapiOk) {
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

                    if (useWhisper) {
                        // Start 16 kHz mic capture IMMEDIATELY + spawn whisper-server.exe in parallel (0 clipped syllables!)
                        vad_.reset();
                        {
                            std::lock_guard<std::mutex> lk(utt_mtx_);
                            utt_queue_.clear();
                        }
                        if (wf.hasServer()) spawnWhisperServerAsync(wf);
                        mic_.start([this](const int16_t* s, size_t n) {
                            auto finished = vad_.pushChunk(s, n);
                            if (!finished.empty()) {
                                {
                                    std::lock_guard<std::mutex> lk(utt_mtx_);
                                    utt_queue_.push_back(std::move(finished));
                                }
                                if (h_utt_evt_) SetEvent(h_utt_evt_);
                            }
                        });
                        performScreenScanAndCommit(L"Scanning screen...");
                    } else {
                        if (!sapiOk) {
                            overlay_.postPill(host_hwnd_, ui_msg_, initErr.empty() ? L"Voice unavailable" : initErr, true, false);
                            continue;
                        }
                        reco->SetRecoState(SPRST_ACTIVE);
                        performScreenScanAndCommit(L"Scanning screen...");
                    }
                } else if (cmd == kCmdEndHold) {
                    sessionActive = false;
                    watchScreenRefresh = false;
                    sawChangeWaitingSettle = false;
                    cancel_scan_flag_.store(true, std::memory_order_relaxed);

                    if (useWhisper) {
                        mic_.stop();
                        // Instant flush on Right-Ctrl release (0 ms VAD wait for single Hold-Speak-Release commands!)
                        std::vector<int16_t> tail = vad_.flushOnRelease();
                        std::deque<std::vector<int16_t>> pending;
                        {
                            std::lock_guard<std::mutex> lk(utt_mtx_);
                            pending.swap(utt_queue_);
                            if (h_utt_evt_) ResetEvent(h_utt_evt_);
                        }
                        if (!tail.empty()) pending.push_back(std::move(tail));
                        for (const auto& utt : pending) {
                            transcribeAndDispatchPcm(utt, false);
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

            // 2a. Handle completed mid-hold chained utterances while Right Ctrl stays held
            if (useWhisper && sessionActive && hold_active_.load(std::memory_order_relaxed)) {
                std::deque<std::vector<int16_t>> readyUtts;
                {
                    std::lock_guard<std::mutex> lk(utt_mtx_);
                    readyUtts.swap(utt_queue_);
                    if (h_utt_evt_) ResetEvent(h_utt_evt_);
                }
                for (const auto& utt : readyUtts) {
                    if (!hold_active_.load(std::memory_order_relaxed)) break;
                    transcribeAndDispatchPcm(utt, true);
                }
            }

            // 2b. Handle SAPI fallback recognition events when whisper.cpp isn't placed in voice\ yet
            if (!useWhisper && sapiOk && hSapiEvt && sessionActive) {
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

            // 3. Event-driven post-action screen refresh watcher -> automatic re-OCR without releasing Right Ctrl!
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
                                performScreenScanAndCommit(L"Re-scanning screen...");
                            }
                        }
                    }
                }
            }

            // 4. 0 MB Idle Auto-Unload: terminate whisper-server.exe cleanly after idle timeout!
            if (useWhisper && !sessionActive && isWhisperServerAlive() && lastReleaseTick > 0) {
                ULONGLONG idleLimitMs = static_cast<ULONGLONG>(cfg_ ? std::clamp(cfg_->voice_worker_idle_sec, 15, 300) : 60) * 1000ULL;
                if ((GetTickCount64() - lastReleaseTick) >= idleLimitMs) {
                    stopWhisperServer();
                    lastReleaseTick = 0;
                }
            }
        }

        mic_.stop();
        stopWhisperServer();
        if (whisper_job_) { CloseHandle(whisper_job_); whisper_job_ = nullptr; }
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

    // Kept for backward compatibility with main.cpp --voice-worker check (whisper-server.exe runs directly as its own process)
    static int runVoiceWorkerProcess() {
        return 0;
    }

    static std::wstring getDetectedEngineSummary() {
        WhisperFiles wf = discoverWhisperFiles();
        if (wf.hasServer()) {
            return L"Engine: whisper.cpp server (" + wf.model_name + L", 0 MB idle). Hold Right Ctrl -> speak screen text, 'open <app>', or 'open file <name>'.";
        }
        if (wf.hasCli()) {
            return L"Engine: whisper.cpp CLI (" + wf.model_name + L", 0 MB idle). Hold Right Ctrl -> speak screen text, 'open <app>', or 'open file <name>'.";
        }
        return L"Engine: Windows SAPI fallback. For whisper.cpp (0 MB idle), put whisper-server.exe (+ DLLs) & a ggml-*.bin model in voice\\ next to .exe.";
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
        h_utt_evt_  = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        worker_ = std::thread([this]() { workerLoop(); });
    }

    void shutdown() {
        hold_active_.store(false, std::memory_order_relaxed);
        cancel_scan_flag_.store(true, std::memory_order_relaxed);
        if (h_stop_evt_) SetEvent(h_stop_evt_);
        if (worker_.joinable()) worker_.join();
        if (h_stop_evt_) { CloseHandle(h_stop_evt_); h_stop_evt_ = nullptr; }
        if (h_cmd_evt_) { CloseHandle(h_cmd_evt_); h_cmd_evt_ = nullptr; }
        if (h_utt_evt_) { CloseHandle(h_utt_evt_); h_utt_evt_ = nullptr; }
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
