#pragma once
#include <atomic>
#include <string>

namespace WinOcr {

    // Returns true if Windows built-in OCR (Windows.Media.Ocr) has at least one recognizer language installed.
    bool isAvailable();

    // Runs instant local plain-text OCR (<0.5s, ~15 MB RAM, zero model downloads) using Windows.Media.Ocr.
    // Must be called from a background worker thread (initializes MTA WinRT apartment cleanly).
    bool runOcrSync(const std::wstring& imagePath,
                    std::wstring& outText,
                    std::wstring& outErr,
                    const std::atomic<bool>* cancelFlag = nullptr);

} // namespace WinOcr
