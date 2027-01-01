#ifndef _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#define _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "win_ocr.h"
#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <mutex>

#if defined(_MSC_VER) && __has_include(<winrt/Windows.Media.Ocr.h>)
#define QP_HAS_CPPWINRT_OCR 1
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#pragma comment(lib, "runtimeobject.lib")
#else
#define QP_HAS_CPPWINRT_OCR 0
#endif

namespace WinOcr {

namespace {

std::wstring trimWide(const std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t\r\n");
    if (a == std::wstring::npos) return L"";
    size_t b = s.find_last_not_of(L" \t\r\n");
    return s.substr(a, b - a + 1);
}

#if QP_HAS_CPPWINRT_OCR
struct ScopedWinRtMta {
    bool initialized = false;
    ScopedWinRtMta() {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            initialized = true;
        } catch (const winrt::hresult_error&) {
            // Apartment already initialized on this thread (e.g. STA/MTA) — safe to reuse
            initialized = false;
        }
    }
    ~ScopedWinRtMta() {
        if (initialized) {
            winrt::uninit_apartment();
        }
    }
};

winrt::Windows::Media::Ocr::OcrEngine createBestEngine() {
    using namespace winrt::Windows::Media::Ocr;
    OcrEngine engine = OcrEngine::TryCreateFromUserProfileLanguages();
    if (engine) return engine;
    auto langs = OcrEngine::AvailableRecognizerLanguages();
    if (langs && langs.Size() > 0) {
        return OcrEngine::TryCreateFromLanguage(langs.GetAt(0));
    }
    return nullptr;
}
#endif

} // namespace

bool isAvailable() {
#if QP_HAS_CPPWINRT_OCR
    static std::once_flag s_once;
    static bool s_avail = false;
    std::call_once(s_once, []() {
        try {
            ScopedWinRtMta apt;
            auto engine = createBestEngine();
            s_avail = static_cast<bool>(engine);
        } catch (...) {
            s_avail = false;
        }
    });
    return s_avail;
#else
    return false;
#endif
}

bool runOcrSync(const std::wstring& imagePath,
                std::wstring& outText,
                std::wstring& outErr,
                const std::atomic<bool>* cancelFlag) {
    outText.clear();
    outErr.clear();

    auto isCancelled = [&]() -> bool {
        return cancelFlag && cancelFlag->load(std::memory_order_relaxed);
    };
    if (isCancelled()) {
        outErr = L"Cancelled";
        return false;
    }

#if QP_HAS_CPPWINRT_OCR
    if (imagePath.empty()) {
        outErr = L"Empty image path";
        return false;
    }
    std::error_code ec;
    std::filesystem::path absP = std::filesystem::absolute(std::filesystem::path(imagePath), ec);
    if (ec || !std::filesystem::is_regular_file(absP, ec)) {
        outErr = L"Image file not found";
        return false;
    }

    try {
        ScopedWinRtMta apt;
        auto engine = createBestEngine();
        if (!engine) {
            outErr = L"Windows OCR language pack not installed";
            return false;
        }
        if (isCancelled()) { outErr = L"Cancelled"; return false; }

        auto file = winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(winrt::hstring(absP.wstring())).get();
        if (isCancelled()) { outErr = L"Cancelled"; return false; }

        auto stream = file.OpenAsync(winrt::Windows::Storage::FileAccessMode::Read).get();
        if (isCancelled()) { stream.Close(); outErr = L"Cancelled"; return false; }

        auto decoder = winrt::Windows::Graphics::Imaging::BitmapDecoder::CreateAsync(stream).get();
        if (isCancelled()) { stream.Close(); outErr = L"Cancelled"; return false; }

        uint32_t maxDim = winrt::Windows::Media::Ocr::OcrEngine::MaxImageDimension();
        if (maxDim == 0) maxDim = 2600u;
        uint32_t pw = decoder.PixelWidth();
        uint32_t ph = decoder.PixelHeight();

        winrt::Windows::Graphics::Imaging::SoftwareBitmap bitmap{ nullptr };
        if (pw > maxDim || ph > maxDim) {
            winrt::Windows::Graphics::Imaging::BitmapTransform transform;
            double scale = static_cast<double>(maxDim) / static_cast<double>((std::max)(pw, ph));
            transform.ScaledWidth((std::max)(1u, static_cast<uint32_t>(pw * scale)));
            transform.ScaledHeight((std::max)(1u, static_cast<uint32_t>(ph * scale)));
            bitmap = decoder.GetSoftwareBitmapAsync(
                winrt::Windows::Graphics::Imaging::BitmapPixelFormat::Bgra8,
                winrt::Windows::Graphics::Imaging::BitmapAlphaMode::Premultiplied,
                transform,
                winrt::Windows::Graphics::Imaging::ExifOrientationMode::RespectExifOrientation,
                winrt::Windows::Graphics::Imaging::ColorManagementMode::DoNotColorManage
            ).get();
        } else {
            bitmap = decoder.GetSoftwareBitmapAsync().get();
        }
        stream.Close();

        if (!bitmap) {
            outErr = L"Failed to decode image for Windows OCR";
            return false;
        }
        if (isCancelled()) { bitmap.Close(); outErr = L"Cancelled"; return false; }

        auto result = engine.RecognizeAsync(bitmap).get();
        bitmap.Close();

        if (isCancelled()) { outErr = L"Cancelled"; return false; }

        std::wstring combined;
        if (result) {
            auto lines = result.Lines();
            for (uint32_t i = 0; i < lines.Size(); ++i) {
                std::wstring lineTxt = trimWide(std::wstring(lines.GetAt(i).Text().c_str()));
                if (lineTxt.empty()) continue;
                if (!combined.empty()) combined.push_back(L'\n');
                combined += lineTxt;
            }
            if (combined.empty()) {
                combined = trimWide(std::wstring(result.Text().c_str()));
            }
        }

        outText = trimWide(combined);
        if (outText.empty()) {
            outErr = L"No text detected (Win OCR)";
            return false;
        }
        return true;
    } catch (const winrt::hresult_error& ex) {
        std::wstring msg(ex.message().c_str());
        outErr = msg.empty() ? L"Windows OCR failed" : (L"Win OCR: " + trimWide(msg));
        return false;
    } catch (...) {
        outErr = L"Windows OCR error";
        return false;
    }
#else
    (void)imagePath;
    outErr = L"Windows OCR requires MSVC Windows 10/11 SDK";
    return false;
#endif
}

} // namespace WinOcr
