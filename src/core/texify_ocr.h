#pragma once
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <functional>
#include <atomic>
#include <algorithm>
#include <cstdint>
#include "config.h"
#include "http_utils.h"

namespace TexifyOcr {

    inline std::filesystem::path getModelDir() {
        return std::filesystem::path(AppConfig::getDataDir()) / L"models" / L"texify";
    }

    inline std::filesystem::path getHelperExePath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"qp_texify_ocr.exe";
    }

    inline bool isHelperAvailable() {
        std::error_code ec;
        return std::filesystem::exists(getHelperExePath(), ec);
    }

    inline bool isModelInstalled() {
        std::error_code ec;
        auto dir = getModelDir();
        auto hasNonEmpty = [&](const wchar_t* name, uintmax_t minBytes) {
            auto p = dir / name;
            return std::filesystem::exists(p, ec) && !ec &&
                   std::filesystem::file_size(p, ec) >= minBytes && !ec;
        };
        return hasNonEmpty(L"encoder_model.onnx", 1024u * 1024u) &&
               hasNonEmpty(L"decoder_model_merged.onnx", 1024u * 1024u) &&
               hasNonEmpty(L"tokenizer.json", 1024u) &&
               hasNonEmpty(L"config.json", 64u);
    }

    inline bool isReady() {
        return isHelperAvailable() && isModelInstalled();
    }

    inline uint64_t getInstalledModelBytes() {
        std::error_code ec;
        auto dir = getModelDir();
        if (!std::filesystem::exists(dir, ec)) return 0;
        uint64_t total = 0;
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (entry.is_regular_file(ec)) {
                auto sz = entry.file_size(ec);
                if (!ec) total += static_cast<uint64_t>(sz);
            }
        }
        return total;
    }

    inline bool deleteModelFiles() {
        std::error_code ec;
        std::filesystem::remove_all(getModelDir(), ec);
        return !ec;
    }

    // Streaming HTTPS file download (follows Hugging Face 302 CDN redirects automatically via WinHTTP!)
    inline bool downloadUrlToFile(const std::wstring& fullUrl,
                                  const std::filesystem::path& dstPath,
                                  const std::function<void(uint64_t bytesDone, uint64_t bytesTotal)>& onProgress,
                                  const std::atomic<bool>* cancelFlag,
                                  std::wstring& outErr,
                                  DWORD& outStatus) {
        outErr.clear();
        outStatus = 0;

        auto isCancelled = [&]() -> bool {
            return cancelFlag && cancelFlag->load(std::memory_order_relaxed);
        };
        if (isCancelled()) { outErr = L"Cancelled"; return false; }

        HttpUtils::HttpsUrlParts parts;
        if (!HttpUtils::parseHttpsUrl(fullUrl, parts)) {
            outErr = L"Invalid download URL";
            return false;
        }

        HINTERNET hSess = HttpUtils::getSharedSession();
        if (!hSess) {
            outErr = HttpUtils::formatWinHttpError(L"WinHttpOpen", GetLastError(), parts.host);
            return false;
        }

        HINTERNET hConn = WinHttpConnect(hSess, parts.host.c_str(), parts.port, 0);
        if (!hConn) {
            outErr = HttpUtils::formatWinHttpError(L"WinHttpConnect", GetLastError(), parts.host);
            return false;
        }

        DWORD flags = parts.secure ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", parts.base_path.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!hReq) {
            outErr = HttpUtils::formatWinHttpError(L"WinHttpOpenRequest", GetLastError(), parts.host);
            WinHttpCloseHandle(hConn);
            return false;
        }

        DWORD redirPolicy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
        WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redirPolicy, sizeof(redirPolicy));
        WinHttpSetTimeouts(hReq, 15000, 15000, 30000, 45000);

        if (!WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(hReq, nullptr)) {
            outErr = HttpUtils::formatWinHttpError(L"Download", GetLastError(), parts.host);
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            return false;
        }

        DWORD statusSz = sizeof(outStatus);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &statusSz, WINHTTP_NO_HEADER_INDEX);
        if (outStatus != 200) {
            outErr = L"HTTP " + std::to_wstring(outStatus);
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            return false;
        }

        uint64_t contentLen = 0;
        wchar_t clBuf[64]{};
        DWORD clSz = sizeof(clBuf);
        if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                clBuf, &clSz, WINHTTP_NO_HEADER_INDEX)) {
            contentLen = static_cast<uint64_t>(_wcstoui64(clBuf, nullptr, 10));
        }

        std::error_code ec;
        if (dstPath.has_parent_path()) std::filesystem::create_directories(dstPath.parent_path(), ec);
        std::filesystem::path tmpPath = dstPath;
        tmpPath += L".part";

        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            outErr = L"Cannot write model file to disk";
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            return false;
        }

        std::vector<char> buf(65536);
        uint64_t done = 0;
        ULONGLONG lastCbTick = 0;

        while (!isCancelled()) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(hReq, &avail)) {
                outErr = HttpUtils::formatWinHttpError(L"Read", GetLastError(), parts.host);
                out.close();
                std::filesystem::remove(tmpPath, ec);
                WinHttpCloseHandle(hReq);
                WinHttpCloseHandle(hConn);
                return false;
            }
            if (avail == 0) break;

            DWORD toRead = (std::min)(avail, static_cast<DWORD>(buf.size()));
            DWORD read = 0;
            if (!WinHttpReadData(hReq, buf.data(), toRead, &read)) {
                outErr = HttpUtils::formatWinHttpError(L"Read", GetLastError(), parts.host);
                out.close();
                std::filesystem::remove(tmpPath, ec);
                WinHttpCloseHandle(hReq);
                WinHttpCloseHandle(hConn);
                return false;
            }
            if (read == 0) break;

            out.write(buf.data(), read);
            if (!out.good()) {
                outErr = L"Disk write error";
                out.close();
                std::filesystem::remove(tmpPath, ec);
                WinHttpCloseHandle(hReq);
                WinHttpCloseHandle(hConn);
                return false;
            }
            done += read;

            if (onProgress) {
                ULONGLONG now = GetTickCount64();
                if (lastCbTick == 0 || (now - lastCbTick) >= 120ULL) {
                    lastCbTick = now;
                    onProgress(done, contentLen);
                }
            }
        }

        out.close();
        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConn);

        if (isCancelled()) {
            std::filesystem::remove(tmpPath, ec);
            outErr = L"Download cancelled";
            return false;
        }

        if (onProgress) onProgress(done, contentLen > 0 ? contentLen : done);

        std::filesystem::remove(dstPath, ec);
        std::filesystem::rename(tmpPath, dstPath, ec);
        if (ec) {
            std::filesystem::copy_file(tmpPath, dstPath, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmpPath, ec);
            if (ec) {
                outErr = L"Failed to finalize model file";
                return false;
            }
        }
        return true;
    }

    inline bool downloadModelFiles(const std::function<void(const std::wstring& statusText)>& onStatus,
                                   const std::atomic<bool>* cancelFlag,
                                   std::wstring& outErr) {
        outErr.clear();
        struct FileSpec {
            const wchar_t* local_name;
            const wchar_t* primary_url;
            const wchar_t* fallback_url;
            const wchar_t* label;
        };
        static const FileSpec kFiles[] = {
            {
                L"config.json",
                L"https://huggingface.co/Xenova/texify/resolve/main/config.json",
                nullptr,
                L"config.json"
            },
            {
                L"preprocessor_config.json",
                L"https://huggingface.co/Xenova/texify/resolve/main/preprocessor_config.json",
                nullptr,
                L"preprocessor_config.json"
            },
            {
                L"tokenizer.json",
                L"https://huggingface.co/Xenova/texify/resolve/main/tokenizer.json",
                nullptr,
                L"tokenizer.json"
            },
            {
                L"encoder_model.onnx",
                L"https://huggingface.co/Xenova/texify/resolve/main/onnx/encoder_model_int8.onnx",
                L"https://huggingface.co/Xenova/texify/resolve/main/onnx/encoder_model_quantized.onnx",
                L"Texify encoder (int8)"
            },
            {
                L"decoder_model_merged.onnx",
                L"https://huggingface.co/Xenova/texify/resolve/main/onnx/decoder_model_merged_int8.onnx",
                L"https://huggingface.co/Xenova/texify/resolve/main/onnx/decoder_model_merged_quantized.onnx",
                L"Texify decoder (int8)"
            }
        };

        auto dir = getModelDir();
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);

        constexpr int totalFiles = static_cast<int>(sizeof(kFiles) / sizeof(kFiles[0]));
        for (int i = 0; i < totalFiles; ++i) {
            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
                outErr = L"Download cancelled";
                return false;
            }
            const auto& spec = kFiles[i];
            auto dst = dir / spec.local_name;

            auto progCb = [&](uint64_t done, uint64_t tot) {
                if (!onStatus) return;
                std::wstring msg = L"Downloading " + std::wstring(spec.label) + L" (" +
                    std::to_wstring(i + 1) + L"/" + std::to_wstring(totalFiles) + L")";
                if (tot >= 1024u * 1024u) {
                    int doneMb = static_cast<int>(done / (1024u * 1024u));
                    int totMb  = static_cast<int>(tot / (1024u * 1024u));
                    msg += L" - " + std::to_wstring(doneMb) + L"/" + std::to_wstring(totMb) + L" MB";
                } else if (done >= 1024u * 1024u) {
                    msg += L" - " + std::to_wstring(done / (1024u * 1024u)) + L" MB";
                }
                onStatus(msg);
            };

            if (onStatus) {
                onStatus(L"Downloading " + std::wstring(spec.label) + L" (" +
                         std::to_wstring(i + 1) + L"/" + std::to_wstring(totalFiles) + L")...");
            }

            DWORD sc = 0;
            bool ok = downloadUrlToFile(spec.primary_url, dst, progCb, cancelFlag, outErr, sc);
            if (!ok && spec.fallback_url && (sc == 404 || sc == 403)) {
                ok = downloadUrlToFile(spec.fallback_url, dst, progCb, cancelFlag, outErr, sc);
            }
            if (!ok) return false;
        }
        return isModelInstalled();
    }

    // Spawns one-shot qp_texify_ocr.exe, reads UTF-8 Markdown+LaTeX from stdout, and exits -> 0 MB idle RAM!
    inline bool runOcrSync(const std::wstring& imagePath,
                           std::wstring& outText,
                           std::wstring& outErr,
                           const std::atomic<bool>* cancelFlag = nullptr,
                           int timeoutMs = 45000) {
        outText.clear();
        outErr.clear();

        if (!isHelperAvailable()) {
            outErr = L"qp_texify_ocr.exe not found next to QuickPalette.exe";
            return false;
        }
        if (!isModelInstalled()) {
            outErr = L"Texify model not downloaded yet (Settings -> AI Providers -> Download Texify)";
            return false;
        }

        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;

        HANDLE hOutRead = nullptr, hOutWrite = nullptr;
        if (!CreatePipe(&hOutRead, &hOutWrite, &sa, 0)) {
            outErr = L"Failed to create OCR pipe";
            return false;
        }
        SetHandleInformation(hOutRead, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdOutput = hOutWrite;
        si.hStdError  = hOutWrite;
        si.hStdInput  = GetStdHandle(STD_INPUT_HANDLE);

        PROCESS_INFORMATION pi{};
        std::wstring helperExe = getHelperExePath().wstring();
        std::wstring modelDir  = getModelDir().wstring();
        std::wstring cmdLine = L"\"" + helperExe + L"\" --model-dir \"" + modelDir +
                               L"\" --image \"" + imagePath + L"\" --max-tokens 384";
        std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
        cmdBuf.push_back(L'\0');

        BOOL created = CreateProcessW(
            helperExe.c_str(), cmdBuf.data(), nullptr, nullptr, TRUE,
            CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,
            nullptr, AppConfig::getExeDir().c_str(), &si, &pi
        );
        CloseHandle(hOutWrite);

        if (!created) {
            CloseHandle(hOutRead);
            outErr = L"Failed to start qp_texify_ocr.exe (err " + std::to_wstring(GetLastError()) + L")";
            return false;
        }

        std::string rawOut;
        char buf[4096];
        const ULONGLONG deadline = GetTickCount64() + static_cast<ULONGLONG>((std::max)(5000, timeoutMs));
        bool timedOut = false;
        bool cancelled = false;

        while (true) {
            DWORD avail = 0;
            if (PeekNamedPipe(hOutRead, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                DWORD toRead = (std::min)(avail, static_cast<DWORD>(sizeof(buf)));
                DWORD got = 0;
                if (ReadFile(hOutRead, buf, toRead, &got, nullptr) && got > 0) {
                    if (rawOut.size() < 262144u) rawOut.append(buf, got);
                }
                continue;
            }

            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
                cancelled = true;
                TerminateProcess(pi.hProcess, 1);
                break;
            }
            if (GetTickCount64() >= deadline) {
                timedOut = true;
                TerminateProcess(pi.hProcess, 1);
                break;
            }

            DWORD waitRes = WaitForSingleObject(pi.hProcess, 25);
            if (waitRes == WAIT_OBJECT_0) {
                // Drain any remaining bytes from stdout after process exit
                while (PeekNamedPipe(hOutRead, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                    DWORD toRead = (std::min)(avail, static_cast<DWORD>(sizeof(buf)));
                    DWORD got = 0;
                    if (!ReadFile(hOutRead, buf, toRead, &got, nullptr) || got == 0) break;
                    if (rawOut.size() < 262144u) rawOut.append(buf, got);
                }
                break;
            }
        }

        DWORD exitCode = 1;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        CloseHandle(hOutRead);

        if (cancelled) {
            outErr = L"Cancelled";
            return false;
        }
        if (timedOut) {
            outErr = L"Texify OCR timed out";
            return false;
        }
        if (exitCode != 0) {
            std::wstring msg = AppConfig::trim(AppConfig::fromUtf8(rawOut));
            outErr = msg.empty() ? (L"Texify OCR exited with code " + std::to_wstring(exitCode)) : msg;
            return false;
        }

        outText = AppConfig::trim(AppConfig::fromUtf8(rawOut));
        return !outText.empty();
    }

    // Runs OCR sequentially across 1..3 attached images (each helper exits immediately -> 0 MB idle!)
    inline bool runOcrBatchSync(const std::vector<std::wstring>& imagePaths,
                                std::wstring& outCombinedText,
                                std::wstring& outErr,
                                const std::atomic<bool>* cancelFlag = nullptr) {
        outCombinedText.clear();
        outErr.clear();
        for (size_t i = 0; i < imagePaths.size(); ++i) {
            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
                outErr = L"Cancelled";
                return false;
            }
            std::wstring part, partErr;
            if (!runOcrSync(imagePaths[i], part, partErr, cancelFlag)) {
                if (outCombinedText.empty()) outErr = partErr;
                continue;
            }
            if (!part.empty()) {
                if (!outCombinedText.empty()) outCombinedText += L"\n\n";
                outCombinedText += part;
            }
        }
        return !outCombinedText.empty();
    }

} // namespace TexifyOcr
