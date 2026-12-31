#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <ole2.h>
#include <gdiplus.h>
#include <wincrypt.h>
#include <uiautomation.h>
#include <string>
#include <vector>
#include <fstream>
#include <filesystem>
#include <thread>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "config.h"

namespace ShellUtils {

    inline bool isLightColor(COLORREF c) {
        double luma = 0.299 * GetRValue(c) + 0.587 * GetGValue(c) + 0.114 * GetBValue(c);
        return luma > 150.0;
    }

    inline bool isRealFilePath(const std::wstring& path) {
        if (path.empty()) return false;
        DWORD attrs = GetFileAttributesW(path.c_str());
        return attrs != INVALID_FILE_ATTRIBUTES;
    }

    inline bool isDirectoryPath(const std::wstring& path) {
        if (path.empty()) return false;
        DWORD attrs = GetFileAttributesW(path.c_str());
        return (attrs != INVALID_FILE_ATTRIBUTES) && ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0);
    }

    inline void preparePerPixelLayeredWindow(HWND hwnd) {
        int corner = 1; // DWMWCP_DONOTROUND
        DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));

        int policy = DWMNCRP_DISABLED;
        DwmSetWindowAttribute(hwnd, DWMWA_NCRENDERING_POLICY, &policy, sizeof(policy));

        struct ACCENT_POLICY { int AccentState; int AccentFlags; int GradientColor; int AnimationId; };
        struct WINDOWCOMPOSITIONATTRIBDATA { int Attrib; PVOID pvData; SIZE_T cbData; };
        using pSetWCA = BOOL(WINAPI*)(HWND, WINDOWCOMPOSITIONATTRIBDATA*);

        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (user32) {
            auto fn = reinterpret_cast<pSetWCA>(GetProcAddress(user32, "SetWindowCompositionAttribute"));
            if (fn) {
                ACCENT_POLICY acc{ 0, 0, 0, 0 };
                WINDOWCOMPOSITIONATTRIBDATA data{ 19, &acc, sizeof(acc) };
                fn(hwnd, &data);
            }
        }
        SetWindowRgn(hwnd, nullptr, FALSE);
    }

    inline void enableGlassEffect(HWND hwnd, bool /*enableBlur*/, int /*cornerRadius*/, COLORREF /*bgColor*/ = RGB(22, 22, 28)) {
        preparePerPixelLayeredWindow(hwnd);
    }

    inline void applyRoundedRegion(HWND hwnd, int w, int h, int radius, bool redraw = false) {
        if (radius > 0) {
            HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, radius * 2, radius * 2);
            SetWindowRgn(hwnd, rgn, redraw ? TRUE : FALSE);
        } else {
            SetWindowRgn(hwnd, nullptr, redraw ? TRUE : FALSE);
        }
    }

    inline void clearRoundedRegion(HWND hwnd) {
        SetWindowRgn(hwnd, nullptr, FALSE);
    }

    // ==================== BASE64 & IMAGE HELPERS ====================
    inline std::string base64Encode(const uint8_t* data, size_t len) {
        if (!data || len == 0) return {};
        DWORD outLen = 0;
        if (!CryptBinaryToStringA(data, static_cast<DWORD>(len),
                CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &outLen) || outLen == 0)
            return {};
        std::string out(outLen, '\0');
        if (!CryptBinaryToStringA(data, static_cast<DWORD>(len),
                CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, out.data(), &outLen))
            return {};
        while (!out.empty() && (out.back() == '\0' || out.back() == '\r' || out.back() == '\n'))
            out.pop_back();
        return out;
    }

    inline bool base64Decode(const std::string& b64, std::vector<uint8_t>& out) {
        out.clear();
        if (b64.empty()) return false;
        DWORD outLen = 0;
        if (!CryptStringToBinaryA(b64.c_str(), static_cast<DWORD>(b64.size()),
                CRYPT_STRING_BASE64, nullptr, &outLen, nullptr, nullptr) || outLen == 0)
            return false;
        out.resize(outLen);
        if (!CryptStringToBinaryA(b64.c_str(), static_cast<DWORD>(b64.size()),
                CRYPT_STRING_BASE64, out.data(), &outLen, nullptr, nullptr)) {
            out.clear();
            return false;
        }
        out.resize(outLen);
        return true;
    }

    inline bool getImageEncoderClsid(const wchar_t* mimeType, CLSID& outClsid) {
        UINT num = 0, size = 0;
        if (Gdiplus::GetImageEncodersSize(&num, &size) != Gdiplus::Ok || size == 0) return false;
        std::vector<uint8_t> buf(size);
        auto* pInfo = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
        if (Gdiplus::GetImageEncoders(num, size, pInfo) != Gdiplus::Ok) return false;
        for (UINT i = 0; i < num; ++i) {
            if (pInfo[i].MimeType && wcscmp(pInfo[i].MimeType, mimeType) == 0) {
                outClsid = pInfo[i].Clsid;
                return true;
            }
        }
        return false;
    }

    inline uint64_t computeBitmapVisualHash(Gdiplus::Bitmap& bmp) {
        uint64_t h = 14695981039346656037ULL;
        UINT w = bmp.GetWidth();
        UINT hh = bmp.GetHeight();
        auto mix = [&](uint64_t v) {
            h ^= v;
            h *= 1099511628211ULL;
        };
        mix(w);
        mix(hh);
        if (w == 0 || hh == 0) return h;

        const UINT grid = 12;
        for (UINT gy = 0; gy < grid; ++gy) {
            UINT py = (gy * hh) / grid;
            for (UINT gx = 0; gx < grid; ++gx) {
                UINT px = (gx * w) / grid;
                Gdiplus::Color c;
                if (bmp.GetPixel(px, py, &c) == Gdiplus::Ok) {
                    mix(static_cast<uint64_t>(c.GetValue()));
                }
            }
        }
        return h;
    }

    inline bool hasClipboardImage() {
        static UINT cfPng = RegisterClipboardFormatW(L"PNG");
        return IsClipboardFormatAvailable(CF_DIB) ||
               IsClipboardFormatAvailable(CF_DIBV5) ||
               IsClipboardFormatAvailable(CF_BITMAP) ||
               (cfPng != 0 && IsClipboardFormatAvailable(cfPng));
    }

    // Captures full-resolution image from Windows clipboard and saves lossless PNG to outPngPath
    inline bool captureClipboardImageToPng(HWND hwnd, const std::wstring& outPngPath,
                                           int& outW, int& outH, uint64_t& outHash) {
        outW = outH = 0;
        outHash = 0;
        if (!hasClipboardImage()) return false;

        static UINT cfPng = RegisterClipboardFormatW(L"PNG");
        std::vector<uint8_t> rawPng;
        std::unique_ptr<Gdiplus::Bitmap> bmp;

        if (!OpenClipboard(hwnd)) return false;

        if (cfPng != 0 && IsClipboardFormatAvailable(cfPng)) {
            HANDLE hPng = GetClipboardData(cfPng);
            if (hPng) {
                SIZE_T sz = GlobalSize(hPng);
                const void* ptr = GlobalLock(hPng);
                if (ptr && sz > 16 && sz <= 50 * 1024 * 1024) {
                    rawPng.assign(static_cast<const uint8_t*>(ptr), static_cast<const uint8_t*>(ptr) + sz);
                }
                if (ptr) GlobalUnlock(hPng);
            }
        }

        if (rawPng.empty() && IsClipboardFormatAvailable(CF_DIB)) {
            HANDLE hDib = GetClipboardData(CF_DIB);
            if (hDib) {
                const auto* bih = static_cast<const BITMAPINFOHEADER*>(GlobalLock(hDib));
                if (bih && bih->biWidth > 0 && bih->biHeight != 0) {
                    size_t paletteBytes = 0;
                    if (bih->biBitCount <= 8) {
                        DWORD colors = bih->biClrUsed ? bih->biClrUsed : (1u << bih->biBitCount);
                        paletteBytes = colors * sizeof(RGBQUAD);
                    } else if (bih->biCompression == BI_BITFIELDS && bih->biSize == sizeof(BITMAPINFOHEADER)) {
                        paletteBytes = 3 * sizeof(DWORD);
                    }
                    const uint8_t* bits = reinterpret_cast<const uint8_t*>(bih) + bih->biSize + paletteBytes;
                    bmp.reset(Gdiplus::Bitmap::FromBITMAPINFO(reinterpret_cast<const BITMAPINFO*>(bih), const_cast<uint8_t*>(bits)));
                    if (bmp && bmp->GetLastStatus() != Gdiplus::Ok) bmp.reset();
                }
                if (bih) GlobalUnlock(hDib);
            }
        }

        if (rawPng.empty() && !bmp && IsClipboardFormatAvailable(CF_BITMAP)) {
            HBITMAP hBmp = static_cast<HBITMAP>(GetClipboardData(CF_BITMAP));
            if (hBmp) {
                bmp.reset(Gdiplus::Bitmap::FromHBITMAP(hBmp, nullptr));
                if (bmp && bmp->GetLastStatus() != Gdiplus::Ok) bmp.reset();
            }
        }

        CloseClipboard();

        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(outPngPath).parent_path(), ec);

        if (!rawPng.empty()) {
            std::ofstream f(std::filesystem::path(outPngPath), std::ios::binary | std::ios::trunc);
            if (!f.is_open()) return false;
            f.write(reinterpret_cast<const char*>(rawPng.data()), static_cast<std::streamsize>(rawPng.size()));
            f.close();

            Gdiplus::Bitmap checkBmp(outPngPath.c_str());
            if (checkBmp.GetLastStatus() != Gdiplus::Ok || checkBmp.GetWidth() == 0 || checkBmp.GetHeight() == 0) {
                std::filesystem::remove(std::filesystem::path(outPngPath), ec);
                return false;
            }
            outW = static_cast<int>(checkBmp.GetWidth());
            outH = static_cast<int>(checkBmp.GetHeight());
            outHash = computeBitmapVisualHash(checkBmp);
            return true;
        }

        if (!bmp || bmp->GetWidth() == 0 || bmp->GetHeight() == 0) return false;

        CLSID pngClsid{};
        if (!getImageEncoderClsid(L"image/png", pngClsid)) return false;

        outW = static_cast<int>(bmp->GetWidth());
        outH = static_cast<int>(bmp->GetHeight());
        outHash = computeBitmapVisualHash(*bmp);
        return (bmp->Save(outPngPath.c_str(), &pngClsid, nullptr) == Gdiplus::Ok);
    }

    // Loads full-resolution image from disk back onto Windows clipboard (CF_DIB + PNG)
    inline bool copyImageFileToClipboard(HWND hwnd, const std::wstring& imgPath, uint64_t* outHash = nullptr) {
        if (!isRealFilePath(imgPath)) return false;

        Gdiplus::Bitmap srcBmp(imgPath.c_str());
        if (srcBmp.GetLastStatus() != Gdiplus::Ok || srcBmp.GetWidth() == 0 || srcBmp.GetHeight() == 0)
            return false;

        int w = static_cast<int>(srcBmp.GetWidth());
        int h = static_cast<int>(srcBmp.GetHeight());
        if (outHash) *outHash = computeBitmapVisualHash(srcBmp);

        // Lock 32bpp ARGB and pack into a standard bottom-up 32bpp CF_DIB
        Gdiplus::Rect lockRc(0, 0, w, h);
        Gdiplus::BitmapData bd{};
        if (srcBmp.LockBits(&lockRc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok)
            return false;

        size_t rowBytes = static_cast<size_t>(w) * 4;
        size_t imgBytes = rowBytes * static_cast<size_t>(h);
        size_t dibBytes = sizeof(BITMAPINFOHEADER) + imgBytes;

        HGLOBAL hDib = GlobalAlloc(GMEM_MOVEABLE, dibBytes);
        if (!hDib) {
            srcBmp.UnlockBits(&bd);
            return false;
        }

        uint8_t* dibPtr = static_cast<uint8_t*>(GlobalLock(hDib));
        BITMAPINFOHEADER* bih = reinterpret_cast<BITMAPINFOHEADER*>(dibPtr);
        memset(bih, 0, sizeof(BITMAPINFOHEADER));
        bih->biSize = sizeof(BITMAPINFOHEADER);
        bih->biWidth = w;
        bih->biHeight = h; // Positive = standard bottom-up DIB for maximum app compatibility
        bih->biPlanes = 1;
        bih->biBitCount = 32;
        bih->biCompression = BI_RGB;
        bih->biSizeImage = static_cast<DWORD>(imgBytes);

        uint8_t* dstBits = dibPtr + sizeof(BITMAPINFOHEADER);
        const uint8_t* srcBase = static_cast<const uint8_t*>(bd.Scan0);
        for (int y = 0; y < h; ++y) {
            const uint8_t* sRow = (bd.Stride >= 0)
                ? (srcBase + static_cast<size_t>(y) * static_cast<size_t>(bd.Stride))
                : (srcBase + static_cast<size_t>(h - 1 - y) * static_cast<size_t>(-bd.Stride));
            uint8_t* dRow = dstBits + static_cast<size_t>(h - 1 - y) * rowBytes;
            memcpy(dRow, sRow, rowBytes);
        }
        GlobalUnlock(hDib);
        srcBmp.UnlockBits(&bd);

        // Also provide native PNG stream if source file is PNG (preserves transparency in browsers/Discord/etc.)
        HGLOBAL hPng = nullptr;
        std::wstring low = imgPath;
        for (auto& c : low) c = (wchar_t)towlower(c);
        if (low.size() > 4 && low.substr(low.size() - 4) == L".png") {
            std::ifstream pf(std::filesystem::path(imgPath), std::ios::binary | std::ios::ate);
            if (pf.is_open()) {
                auto fsz = pf.tellg();
                if (fsz > 0 && fsz <= 50 * 1024 * 1024) {
                    pf.seekg(0);
                    hPng = GlobalAlloc(GMEM_MOVEABLE, static_cast<SIZE_T>(fsz));
                    if (hPng) {
                        pf.read(static_cast<char*>(GlobalLock(hPng)), fsz);
                        GlobalUnlock(hPng);
                    }
                }
            }
        }

        if (!OpenClipboard(hwnd)) {
            GlobalFree(hDib);
            if (hPng) GlobalFree(hPng);
            return false;
        }
        EmptyClipboard();
        if (!SetClipboardData(CF_DIB, hDib)) GlobalFree(hDib);
        if (hPng) {
            static UINT cfPng = RegisterClipboardFormatW(L"PNG");
            if (cfPng == 0 || !SetClipboardData(cfPng, hPng)) GlobalFree(hPng);
        }
        CloseClipboard();
        return true;
    }

    // Prepares an image for NVIDIA NIM vision upload (downscales only if larger than maxDim, saves compact JPEG/PNG)
    inline bool prepareImageForAi(const std::wstring& srcPath, const std::wstring& dstPath, int maxDim = 1600) {
        if (!isRealFilePath(srcPath)) return false;
        Gdiplus::Bitmap src(srcPath.c_str());
        if (src.GetLastStatus() != Gdiplus::Ok || src.GetWidth() == 0 || src.GetHeight() == 0)
            return false;

        int sw = static_cast<int>(src.GetWidth());
        int sh = static_cast<int>(src.GetHeight());
        int dw = sw, dh = sh;
        if (sw > maxDim || sh > maxDim) {
            double scale = static_cast<double>(maxDim) / static_cast<double>(std::max(sw, sh));
            dw = std::max(1, static_cast<int>(std::round(sw * scale)));
            dh = std::max(1, static_cast<int>(std::round(sh * scale)));
        }

        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(dstPath).parent_path(), ec);

        Gdiplus::Bitmap outBmp(dw, dh, PixelFormat24bppRGB);
        {
            Gdiplus::Graphics g(&outBmp);
            g.Clear(Gdiplus::Color(255, 255, 255, 255));
            g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            g.DrawImage(&src, 0, 0, dw, dh);
        }

        CLSID jpgClsid{};
        if (!getImageEncoderClsid(L"image/jpeg", jpgClsid)) return false;

        ULONG quality = 88;
        Gdiplus::EncoderParameters eps{};
        eps.Count = 1;
        eps.Parameter[0].Guid = Gdiplus::EncoderQuality;
        eps.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
        eps.Parameter[0].NumberOfValues = 1;
        eps.Parameter[0].Value = &quality;

        return (outBmp.Save(dstPath.c_str(), &jpgClsid, &eps) == Gdiplus::Ok);
    }

    // Native Windows file picker for a single image (App Icon Studio)
    inline std::wstring pickImageFileDialog(HWND owner) {
        std::wstring result;
        IFileOpenDialog* pDlg = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pDlg))) && pDlg) {
            COMDLG_FILTERSPEC filters[] = {
                { L"Image Files (*.png;*.jpg;*.jpeg;*.ico;*.bmp;*.webp)", L"*.png;*.jpg;*.jpeg;*.ico;*.bmp;*.webp" },
                { L"All Files (*.*)", L"*.*" }
            };
            pDlg->SetFileTypes(2, filters);
            pDlg->SetTitle(L"Choose an Image");
            if (SUCCEEDED(pDlg->Show(owner))) {
                IShellItem* pItem = nullptr;
                if (SUCCEEDED(pDlg->GetResult(&pItem)) && pItem) {
                    PWSTR pszPath = nullptr;
                    if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszPath)) && pszPath) {
                        result = pszPath;
                        CoTaskMemFree(pszPath);
                    }
                    pItem->Release();
                }
            }
            pDlg->Release();
        }
        return result;
    }

    // Native Windows multi-image file picker (for attaching up to 5 images in AI Ask)
    inline std::vector<std::wstring> pickImageFilesDialog(HWND owner, size_t maxFiles = 5) {
        std::vector<std::wstring> out;
        IFileOpenDialog* pDlg = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pDlg))) && pDlg) {
            DWORD opts = 0;
            if (SUCCEEDED(pDlg->GetOptions(&opts))) {
                pDlg->SetOptions(opts | FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST);
            }
            COMDLG_FILTERSPEC filters[] = {
                { L"Image Files (*.png;*.jpg;*.jpeg;*.bmp;*.webp)", L"*.png;*.jpg;*.jpeg;*.bmp;*.webp" },
                { L"All Files (*.*)", L"*.*" }
            };
            pDlg->SetFileTypes(2, filters);
            pDlg->SetTitle(L"Attach Images (Max 5)");
            if (SUCCEEDED(pDlg->Show(owner))) {
                IShellItemArray* pArr = nullptr;
                if (SUCCEEDED(pDlg->GetResults(&pArr)) && pArr) {
                    DWORD cnt = 0;
                    pArr->GetCount(&cnt);
                    for (DWORD i = 0; i < cnt && out.size() < maxFiles; ++i) {
                        IShellItem* pItem = nullptr;
                        if (SUCCEEDED(pArr->GetItemAt(i, &pItem)) && pItem) {
                            PWSTR pszPath = nullptr;
                            if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszPath)) && pszPath) {
                                out.push_back(pszPath);
                                CoTaskMemFree(pszPath);
                            }
                            pItem->Release();
                        }
                    }
                    pArr->Release();
                }
            }
            pDlg->Release();
        }
        return out;
    }

    // Detects whether targetHwnd currently has an editable text input focused (Win32 + modern browsers/editors)
    inline bool isTextInputFocused(HWND targetHwnd) {
        if (!targetHwnd || !IsWindow(targetHwnd)) return false;

        // Ignore Desktop / Shell / Taskbar
        wchar_t cls[64]{};
        if (GetClassNameW(targetHwnd, cls, 64)) {
            if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 ||
                wcscmp(cls, L"Shell_TrayWnd") == 0 || wcscmp(cls, L"QuickPaletteWindowClass") == 0) {
                return false;
            }
        }

        // Fast path (~5 us): native Win32 caret check (Notepad, Explorer address bar, Win32 Edit/RichEdit)
        DWORD tid = GetWindowThreadProcessId(targetHwnd, nullptr);
        GUITHREADINFO guiInfo{};
        guiInfo.cbSize = sizeof(guiInfo);
        if (tid != 0 && GetGUIThreadInfo(tid, &guiInfo)) {
            if (guiInfo.hwndCaret != nullptr || (guiInfo.flags & GUI_CARETBLINKING)) {
                return true;
            }
        }

        // Modern app fallback (Chrome, Edge, VS Code, Electron, Discord, Word): lightweight COM UIAutomation
        static const CLSID kClsidCUIAutomation =
            { 0xff48dba4, 0x60ef, 0x4201, { 0xaa, 0x87, 0x54, 0x10, 0x3e, 0xef, 0x59, 0x4e } };
        static const IID kIidIUIAutomation =
            { 0x30cbe57d, 0xd9d0, 0x452a, { 0xab, 0x13, 0x7a, 0xc5, 0xac, 0x48, 0x25, 0xee } };

        static IUIAutomation* s_uia = nullptr;
        static bool s_uiaTried = false;
        if (!s_uiaTried) {
            s_uiaTried = true;
            CoCreateInstance(kClsidCUIAutomation, nullptr, CLSCTX_INPROC_SERVER, kIidIUIAutomation, reinterpret_cast<void**>(&s_uia));
        }
        if (!s_uia) return false;

        IUIAutomationElement* pFocus = nullptr;
        if (FAILED(s_uia->GetFocusedElement(&pFocus)) || !pFocus) return false;

        bool editable = false;
        CONTROLTYPEID ct = 0;
        if (SUCCEEDED(pFocus->get_CurrentControlType(&ct))) {
            auto checkWritableValue = [&]() -> int {
                // Returns: 1 = writable, 0 = read-only, -1 = no ValuePattern
                IUnknown* pUnk = nullptr;
                if (SUCCEEDED(pFocus->GetCurrentPattern(UIA_ValuePatternId, &pUnk)) && pUnk) {
                    IUIAutomationValuePattern* pVal = nullptr;
                    int res = -1;
                    if (SUCCEEDED(pUnk->QueryInterface(__uuidof(IUIAutomationValuePattern), reinterpret_cast<void**>(&pVal))) && pVal) {
                        BOOL ro = FALSE;
                        if (SUCCEEDED(pVal->get_CurrentIsReadOnly(&ro))) {
                            res = ro ? 0 : 1;
                        }
                        pVal->Release();
                    }
                    pUnk->Release();
                    return res;
                }
                return -1;
            };

            if (ct == UIA_EditControlTypeId) {
                int vw = checkWritableValue();
                editable = (vw != 0);
            } else if (ct == UIA_ComboBoxControlTypeId) {
                editable = (checkWritableValue() == 1);
            } else if (ct == UIA_DocumentControlTypeId) {
                if (checkWritableValue() == 1) {
                    editable = true;
                } else {
                    IUnknown* pUnk = nullptr;
                    if (SUCCEEDED(pFocus->GetCurrentPattern(UIA_TextEditPatternId, &pUnk)) && pUnk) {
                        editable = true;
                        pUnk->Release();
                    }
                }
            }
        }

        pFocus->Release();
        return editable;
    }

    inline bool isRunAtStartupEnabled() {
        HKEY hKey = nullptr;
        bool present = false;
        if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_QUERY_VALUE, &hKey) == ERROR_SUCCESS) {
            DWORD type = 0, cb = 0;
            if (RegQueryValueExW(hKey, L"QuickPalette", nullptr, &type, nullptr, &cb) == ERROR_SUCCESS &&
                type == REG_SZ && cb > sizeof(wchar_t)) {
                present = true;
            }
            RegCloseKey(hKey);
        }
        return present;
    }

    inline void setRunAtStartup(bool enable) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
            if (enable) {
                wchar_t exe[MAX_PATH]{};
                DWORD len = GetModuleFileNameW(nullptr, exe, MAX_PATH);
                if (len > 0 && len < MAX_PATH) {
                    std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --silent";
                    // Avoid redundant registry writes if already identical (prevents duplicate installer/app churn)
                    wchar_t existing[MAX_PATH + 64]{};
                    DWORD type = 0, cb = sizeof(existing);
                    bool same = (RegQueryValueExW(hKey, L"QuickPalette", nullptr, &type,
                        reinterpret_cast<BYTE*>(existing), &cb) == ERROR_SUCCESS &&
                        type == REG_SZ && cmd == existing);
                    if (!same) {
                        RegSetValueExW(hKey, L"QuickPalette", 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(cmd.c_str()),
                            (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
                    }
                }
            } else {
                RegDeleteValueW(hKey, L"QuickPalette");
            }
            RegCloseKey(hKey);
        }
    }

    // Safely launches a user-configured custom command directly (NO hidden cmd.exe /c start!)
    // Validates paths/URIs, blocks shell metacharacter injection, and properly quotes arguments.
    inline bool launchSafeCustomCommand(const std::wstring& raw) {
        std::wstring cmd = AppConfig::trim(raw);
        if (cmd.empty()) return false;

        // Reject shell command-chaining / redirection characters to prevent command injection
        if (cmd.find_first_of(L"&|;<>`^\r\n") != std::wstring::npos) {
            return false;
        }

        std::wstring low = cmd;
        for (auto& c : low) c = (wchar_t)towlower(c);

        // Allow safe URI schemes & shell: folders directly via ShellExecuteExW
        if (low.rfind(L"https://", 0) == 0 || low.rfind(L"http://", 0) == 0 ||
            low.rfind(L"ms-settings:", 0) == 0 || low.rfind(L"ms-screenclip:", 0) == 0 ||
            low.rfind(L"mailto:", 0) == 0) {
            SHELLEXECUTEINFOW sei{};
            sei.cbSize = sizeof(sei);
            sei.lpVerb = L"open";
            sei.lpFile = cmd.c_str();
            sei.nShow = SW_SHOWNORMAL;
            return ShellExecuteExW(&sei) != FALSE;
        }
        if (low.rfind(L"shell:", 0) == 0) {
            SHELLEXECUTEINFOW sei{};
            sei.cbSize = sizeof(sei);
            sei.lpVerb = L"open";
            sei.lpFile = L"explorer.exe";
            sei.lpParameters = cmd.c_str();
            sei.nShow = SW_SHOWNORMAL;
            return ShellExecuteExW(&sei) != FALSE;
        }

        // If the entire string is an existing file or folder path, launch directly
        if (isRealFilePath(cmd)) {
            SHELLEXECUTEINFOW sei{};
            sei.cbSize = sizeof(sei);
            sei.lpVerb = L"open";
            sei.lpFile = cmd.c_str();
            sei.nShow = SW_SHOWNORMAL;
            return ShellExecuteExW(&sei) != FALSE;
        }

        // Parse executable target + optional arguments safely
        std::wstring target, args;
        if (cmd.front() == L'"') {
            size_t endQ = cmd.find(L'"', 1);
            if (endQ == std::wstring::npos) return false;
            target = cmd.substr(1, endQ - 1);
            args = AppConfig::trim(cmd.substr(endQ + 1));
        } else {
            size_t sp = cmd.find(L' ');
            if (sp != std::wstring::npos) {
                target = cmd.substr(0, sp);
                args = AppConfig::trim(cmd.substr(sp + 1));
            } else {
                target = cmd;
            }
        }
        if (target.empty()) return false;

        // Resolve executable path (either explicit path or via SearchPathW on PATH for known binaries)
        std::wstring resolvedExe;
        if (isRealFilePath(target) && !isDirectoryPath(target)) {
            resolvedExe = target;
        } else if (target.find(L'\\') == std::wstring::npos && target.find(L'/') == std::wstring::npos) {
            wchar_t foundBuf[MAX_PATH]{};
            DWORD n = SearchPathW(nullptr, target.c_str(), L".exe", MAX_PATH, foundBuf, nullptr);
            if (n > 0 && n < MAX_PATH) resolvedExe.assign(foundBuf, n);
        }

        // Launch .exe directly with CreateProcessW (no cmd.exe wrapper, properly quoted executable)
        if (!resolvedExe.empty()) {
            std::wstring extLow = resolvedExe;
            for (auto& c : extLow) c = (wchar_t)towlower(c);
            if (extLow.size() > 4 && extLow.substr(extLow.size() - 4) == L".exe") {
                std::wstring fullCmd = L"\"" + resolvedExe + L"\"";
                if (!args.empty()) {
                    fullCmd.push_back(L' ');
                    fullCmd += args;
                }
                std::vector<wchar_t> mutableCmd(fullCmd.begin(), fullCmd.end());
                mutableCmd.push_back(L'\0');
                STARTUPINFOW si{};
                si.cb = sizeof(si);
                PROCESS_INFORMATION pi{};
                if (CreateProcessW(resolvedExe.c_str(), mutableCmd.data(), nullptr, nullptr, FALSE,
                                   0, nullptr, nullptr, &si, &pi)) {
                    CloseHandle(pi.hThread);
                    CloseHandle(pi.hProcess);
                    return true;
                }
            }
        }

        // Fallback to direct ShellExecuteExW only for existing files/folders (never invoking cmd.exe)
        if (!isRealFilePath(target)) return false;
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.lpVerb = L"open";
        sei.lpFile = target.c_str();
        sei.lpParameters = args.empty() ? nullptr : args.c_str();
        sei.nShow = SW_SHOWNORMAL;
        return ShellExecuteExW(&sei) != FALSE;
    }

    inline void copyTextToClipboard(HWND hwnd, const std::wstring& text) {
        if (text.empty()) return;
        if (OpenClipboard(hwnd)) {
            EmptyClipboard();
            HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
            if (hMem) {
                memcpy(GlobalLock(hMem), text.c_str(), (text.size() + 1) * sizeof(wchar_t));
                GlobalUnlock(hMem);
                SetClipboardData(CF_UNICODETEXT, hMem);
            }
            CloseClipboard();
        }
    }

    inline void sendPasteAsync(int delayMs = 75) {
        std::thread([delayMs]() {
            if (delayMs > 0) std::this_thread::sleep_for(std::chrono::milliseconds(delayMs));
            INPUT inputs[4]{};
            inputs[0].type = INPUT_KEYBOARD;
            inputs[0].ki.wVk = VK_CONTROL;
            inputs[1].type = INPUT_KEYBOARD;
            inputs[1].ki.wVk = 'V';
            inputs[2].type = INPUT_KEYBOARD;
            inputs[2].ki.wVk = 'V';
            inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
            inputs[3].type = INPUT_KEYBOARD;
            inputs[3].ki.wVk = VK_CONTROL;
            inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
            SendInput(4, inputs, sizeof(INPUT));
        }).detach();
    }

    inline void launchActionString(const std::wstring& raw) {
        std::wstring cmd = AppConfig::trim(raw);
        if (cmd.empty()) return;

        std::wstring low = cmd;
        for (auto& c : low) c = (wchar_t)towlower(c);

        if (low.rfind(L"shell:", 0) == 0) {
            ShellExecuteW(nullptr, L"open", L"explorer.exe", cmd.c_str(), nullptr, SW_SHOWNORMAL);
            return;
        }
        if (low.rfind(L"ms-settings:", 0) == 0 || low.rfind(L"ms-screenclip:", 0) == 0 ||
            cmd.find(L"://") != std::wstring::npos || isRealFilePath(cmd)) {
            ShellExecuteW(nullptr, L"open", cmd.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return;
        }

        std::wstring file, args;
        if (cmd.front() == L'"') {
            size_t endQ = cmd.find(L'"', 1);
            if (endQ != std::wstring::npos) {
                file = cmd.substr(1, endQ - 1);
                args = AppConfig::trim(cmd.substr(endQ + 1));
            } else {
                file = cmd;
            }
        } else {
            size_t sp = cmd.find(L' ');
            if (sp != std::wstring::npos) {
                file = cmd.substr(0, sp);
                args = AppConfig::trim(cmd.substr(sp + 1));
            } else {
                file = cmd;
            }
        }
        ShellExecuteW(nullptr, L"open", file.c_str(), args.empty() ? nullptr : args.c_str(), nullptr, SW_SHOWNORMAL);
    }

    inline void openFileLocation(const std::wstring& path) {
        if (!isRealFilePath(path)) return;
        std::wstring args = L"/select,\"" + path + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    }

    inline void openWithDialog(const std::wstring& path) {
        if (!isRealFilePath(path) || isDirectoryPath(path)) return;
        std::wstring args = L"shell32.dll,OpenAs_RunDLL " + path;
        ShellExecuteW(nullptr, L"open", L"rundll32.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    }

    inline void showFileProperties(HWND hwnd, const std::wstring& path) {
        if (!isRealFilePath(path)) return;
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.hwnd = hwnd;
        sei.lpVerb = L"properties";
        sei.lpFile = path.c_str();
        sei.nShow = SW_SHOW;
        sei.fMask = SEE_MASK_INVOKEIDLIST;
        ShellExecuteExW(&sei);
    }

    inline void deleteToRecycleBin(HWND hwnd, const std::wstring& path) {
        if (!isRealFilePath(path)) return;
        std::wstring dblNull = path;
        dblNull.push_back(L'\0');
        SHFILEOPSTRUCTW op{};
        op.hwnd = hwnd;
        op.wFunc = FO_DELETE;
        op.pFrom = dblNull.c_str();
        op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
        SHFileOperationW(&op);
    }

    inline bool renamePath(const std::wstring& oldPath, const std::wstring& newName) {
        if (!isRealFilePath(oldPath) || newName.empty()) return false;
        std::error_code ec;
        std::filesystem::path p(oldPath);
        std::filesystem::path target = p.parent_path() / newName;
        std::filesystem::rename(p, target, ec);
        return !ec;
    }

    inline void runAsAdmin(const std::wstring& path) {
        if (!isRealFilePath(path)) return;
        ShellExecuteW(nullptr, L"runas", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }

    inline bool showContextMenu(HWND hwnd, const std::wstring& shellPath, POINT pt) {
        const UINT HIDE_CMD_ID = 9999;
        HMENU hMenu = CreatePopupMenu();
        if (!hMenu) return false;

        IContextMenu* pCtx = nullptr;
        PIDLIST_ABSOLUTE pidl = nullptr;
        IShellFolder* pParent = nullptr;
        PCUITEMID_CHILD pidlChild = nullptr;

        if (!shellPath.empty() && SUCCEEDED(SHParseDisplayName(shellPath.c_str(), nullptr, &pidl, 0, nullptr))) {
            if (SUCCEEDED(SHBindToParent(pidl, IID_PPV_ARGS(&pParent), &pidlChild))) {
                pParent->GetUIObjectOf(hwnd, 1, &pidlChild, IID_IContextMenu, nullptr, (void**)&pCtx);
                if (pCtx) {
                    pCtx->QueryContextMenu(hMenu, 0, 1, 9000, CMF_NORMAL);
                    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
                }
            }
        }

        AppendMenuW(hMenu, MF_STRING, HIDE_CMD_ID, L"Hide from QuickPalette");

        UINT cmd = TrackPopupMenuEx(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, hwnd, nullptr);
        bool didHide = false;

        if (cmd == HIDE_CMD_ID) {
            didHide = true;
        } else if (cmd >= 1 && cmd <= 9000 && pCtx) {
            CMINVOKECOMMANDINFOEX ici{};
            ici.cbSize = sizeof(ici);
            ici.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
            ici.hwnd = hwnd;
            ici.lpVerb = MAKEINTRESOURCEA(cmd - 1);
            ici.lpVerbW = MAKEINTRESOURCEW(cmd - 1);
            ici.nShow = SW_SHOWNORMAL;
            ici.ptInvoke = pt;
            pCtx->InvokeCommand(reinterpret_cast<LPCMINVOKECOMMANDINFO>(&ici));
        }

        if (pCtx) pCtx->Release();
        if (pParent) pParent->Release();
        if (pidl) CoTaskMemFree(pidl);
        DestroyMenu(hMenu);
        return didHide;
    }

    class SimpleDropSource : public IDropSource {
        LONG ref_ = 1;
    public:
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
            if (riid == IID_IUnknown || riid == IID_IDropSource) {
                *ppv = static_cast<IDropSource*>(this);
                AddRef();
                return S_OK;
            }
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref_); }
        ULONG STDMETHODCALLTYPE Release() override {
            ULONG r = InterlockedDecrement(&ref_);
            if (r == 0) delete this;
            return r;
        }
        HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL esc, DWORD keyState) override {
            if (esc) return DRAGDROP_S_CANCEL;
            if (!(keyState & MK_LBUTTON)) return DRAGDROP_S_DROP;
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override {
            return DRAGDROP_S_USEDEFAULTCURSORS;
        }
    };

    inline void startShellDrag(HWND hwnd, const std::wstring& shellPath) {
        if (shellPath.empty()) return;
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (FAILED(SHParseDisplayName(shellPath.c_str(), nullptr, &pidl, 0, nullptr))) return;

        IShellFolder* pParent = nullptr;
        PCUITEMID_CHILD pidlChild = nullptr;
        if (SUCCEEDED(SHBindToParent(pidl, IID_PPV_ARGS(&pParent), &pidlChild))) {
            IDataObject* pDataObj = nullptr;
            if (SUCCEEDED(pParent->GetUIObjectOf(hwnd, 1, &pidlChild, IID_IDataObject, nullptr, (void**)&pDataObj))) {
                auto* src = new SimpleDropSource();
                DWORD effect = 0;
                DoDragDrop(pDataObj, src, DROPEFFECT_LINK | DROPEFFECT_COPY, &effect);
                src->Release();
                pDataObj->Release();
            }
            pParent->Release();
        }
        CoTaskMemFree(pidl);
    }

    inline std::wstring urlEncode(const std::wstring& value) {
        std::string utf8 = AppConfig::toUtf8(value);
        std::wstring out;
        const wchar_t* hex = L"0123456789ABCDEF";
        for (unsigned char c : utf8) {
            if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
                out.push_back((wchar_t)c);
            } else if (c == ' ') {
                out.push_back(L'+');
            } else {
                out.push_back(L'%');
                out.push_back(hex[c >> 4]);
                out.push_back(hex[c & 15]);
            }
        }
        return out;
    }
}
