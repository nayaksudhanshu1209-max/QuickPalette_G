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
#include <cwctype>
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
        auto p = getHelperExePath();
        if (!std::filesystem::is_regular_file(p, ec) || ec) return false;
        auto sz = std::filesystem::file_size(p, ec);
        return !ec && sz >= 32768u;
    }

    inline bool isFileNonExecutableData(const std::filesystem::path& p) {
        std::ifstream f(p, std::ios::binary);
        if (!f.is_open()) return false;
        unsigned char magic[4]{ 0, 0, 0, 0 };
        f.read(reinterpret_cast<char*>(magic), 4);
        if (f.gcount() < 2) return false;
        if (magic[0] == 'M' && magic[1] == 'Z') return false;
        if (f.gcount() >= 4 && magic[0] == 0x7F && magic[1] == 'E' && magic[2] == 'L' && magic[3] == 'F') return false;
        return true;
    }

    inline bool isExpectedFileType(const std::filesystem::path& p, bool expectJson) {
        if (!isFileNonExecutableData(p)) return false;
        if (!expectJson) return true;
        std::ifstream f(p, std::ios::binary);
        if (!f.is_open()) return false;
        char buf[64]{};
        f.read(buf, sizeof(buf));
        std::streamsize n = f.gcount();
        for (std::streamsize i = 0; i < n; ++i) {
            unsigned char c = static_cast<unsigned char>(buf[i]);
            if (i == 0 && n >= 3 && c == 0xEF && static_cast<unsigned char>(buf[1]) == 0xBB && static_cast<unsigned char>(buf[2]) == 0xBF) {
                i = 2;
                continue;
            }
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
            return (c == '{' || c == '[');
        }
        return false;
    }

    inline bool isModelInstalled() {
        std::error_code ec;
        auto dir = getModelDir();
        auto hasValidData = [&](const wchar_t* name, uintmax_t minBytes, bool expectJson) {
            auto p = dir / name;
            if (!std::filesystem::is_regular_file(p, ec) || ec) return false;
            auto sz = std::filesystem::file_size(p, ec);
            if (ec || sz < minBytes) return false;
            return isExpectedFileType(p, expectJson);
        };
        return hasValidData(L"encoder_model.onnx", 1024u * 1024u, false) &&
               hasValidData(L"decoder_model_merged.onnx", 1024u * 1024u, false) &&
               hasValidData(L"tokenizer.json", 1024u, true) &&
               hasValidData(L"config.json", 64u, true);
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

    inline std::wstring quoteWin32Arg(const std::wstring& arg) {
        std::wstring out;
        out.push_back(L'"');
        size_t bsCount = 0;
        for (wchar_t c : arg) {
            if (c == L'\\') {
                ++bsCount;
            } else if (c == L'"') {
                out.append(bsCount * 2 + 1, L'\\');
                out.push_back(L'"');
                bsCount = 0;
            } else {
                out.append(bsCount, L'\\');
                bsCount = 0;
                out.push_back(c);
            }
        }
        out.append(bsCount * 2, L'\\');
        out.push_back(L'"');
        return out;
    }

    inline bool isAllowedImagePath(const std::wstring& imagePath) {
        if (imagePath.empty()) return false;
        std::error_code ec;
        std::filesystem::path p(imagePath);
        if (!std::filesystem::is_regular_file(p, ec) || ec) return false;
        std::wstring ext = AppConfig::lowerCopyW(p.extension().wstring());
        return (ext == L".png" || ext == L".jpg" || ext == L".jpeg" ||
                ext == L".bmp" || ext == L".webp" || ext == L".gif" || ext == L".tif" || ext == L".tiff");
    }

    // Simple, reliable streaming HTTPS file download directly from Hugging Face (no external checksum manifest needed).
    inline bool downloadUrlToFile(const std::wstring& fullUrl,
                                  const std::filesystem::path& dstPath,
                                  const std::function<void(uint64_t bytesDone, uint64_t bytesTotal)>& onProgress,
                                  const std::atomic<bool>* cancelFlag,
                                  std::wstring& outErr,
                                  DWORD& outStatus,
                                  uint64_t minBytes,
                                  bool expectJson) {
        outErr.clear();
        outStatus = 0;

        auto isCancelled = [&]() -> bool {
            return cancelFlag && cancelFlag->load(std::memory_order_relaxed);
        };
        if (isCancelled()) { outErr = L"Cancelled"; return false; }

        HttpUtils::HttpsUrlParts parts;
        if (!HttpUtils::parseHttpsUrl(fullUrl, parts) || !parts.secure) {
            outErr = L"Download URL must use HTTPS";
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

        HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", parts.base_path.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!hReq) {
            outErr = HttpUtils::formatWinHttpError(L"WinHttpOpenRequest", GetLastError(), parts.host);
            WinHttpCloseHandle(hConn);
            return false;
        }

        DWORD redirPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
        WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redirPolicy, sizeof(redirPolicy));
        WinHttpSetTimeouts(hReq, 15000, 15000, 30000, 60000);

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
        std::filesystem::remove(tmpPath, ec);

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

        auto failAndClean = [&](const std::wstring& msg) -> bool {
            outErr = msg;
            out.close();
            std::filesystem::remove(tmpPath, ec);
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            return false;
        };

        while (!isCancelled()) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(hReq, &avail)) {
                return failAndClean(HttpUtils::formatWinHttpError(L"Read", GetLastError(), parts.host));
            }
            if (avail == 0) break;

            DWORD toRead = (std::min)(avail, static_cast<DWORD>(buf.size()));
            DWORD read = 0;
            if (!WinHttpReadData(hReq, buf.data(), toRead, &read)) {
                return failAndClean(HttpUtils::formatWinHttpError(L"Read", GetLastError(), parts.host));
            }
            if (read == 0) break;

            out.write(buf.data(), read);
            if (!out.good()) {
                return failAndClean(L"Disk write error");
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

        out.flush();
        out.close();
        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConn);

        if (isCancelled()) {
            std::filesystem::remove(tmpPath, ec);
            outErr = L"Download cancelled";
            return false;
        }
        if (done < minBytes || (contentLen > 0 && done != contentLen)) {
            std::filesystem::remove(tmpPath, ec);
            outErr = L"Incomplete download (" + std::to_wstring(done) +
                     L" of " + std::to_wstring(contentLen) + L" bytes)";
            return false;
        }
        if (!isExpectedFileType(tmpPath, expectJson)) {
            std::filesystem::remove(tmpPath, ec);
            outErr = L"Invalid file content for " + dstPath.filename().wstring();
            return false;
        }

        if (onProgress) onProgress(done, contentLen > 0 ? contentLen : done);

        if (!MoveFileExW(tmpPath.c_str(), dstPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            std::filesystem::remove(tmpPath, ec);
            outErr = L"Failed to save " + dstPath.filename().wstring();
            return false;
        }
        return true;
    }

    inline bool downloadModelFiles(const std::function<void(const std::wstring& statusText)>& onStatus,
                                   const std::atomic<bool>* cancelFlag,
                                   std::wstring& outErr) {
        outErr.clear();

        struct FileSpec {
            const wchar_t* local_name;
            const wchar_t* label;
            uint64_t min_bytes;
            bool expect_json;
            std::vector<const wchar_t*> urls;
        };

        const std::vector<FileSpec> kFiles = {
            {
                L"config.json", L"config.json", 64u, true,
                { L"https://huggingface.co/Xenova/texify/resolve/main/config.json" }
            },
            {
                L"preprocessor_config.json", L"preprocessor_config.json", 32u, true,
                { L"https://huggingface.co/Xenova/texify/resolve/main/preprocessor_config.json" }
            },
            {
                L"tokenizer.json", L"tokenizer.json", 1024u, true,
                { L"https://huggingface.co/Xenova/texify/resolve/main/tokenizer.json" }
            },
            {
                L"encoder_model.onnx", L"Texify encoder", 1024u * 1024u, false,
                {
                    L"https://huggingface.co/Xenova/texify/resolve/main/onnx/encoder_model_quantized.onnx",
                    L"https://huggingface.co/Xenova/texify/resolve/main/onnx/encoder_model_int8.onnx",
                    L"https://huggingface.co/Xenova/texify/resolve/main/onnx/encoder_model_uint8.onnx",
                    L"https://huggingface.co/Xenova/texify/resolve/main/onnx/encoder_model.onnx"
                }
            },
            {
                L"decoder_model_merged.onnx", L"Texify decoder", 1024u * 1024u, false,
                {
                    L"https://huggingface.co/Xenova/texify/resolve/main/onnx/decoder_model_merged_quantized.onnx",
                    L"https://huggingface.co/Xenova/texify/resolve/main/onnx/decoder_model_merged_int8.onnx",
                    L"https://huggingface.co/Xenova/texify/resolve/main/onnx/decoder_model_merged_uint8.onnx",
                    L"https://huggingface.co/Xenova/texify/resolve/main/onnx/decoder_model_merged.onnx"
                }
            }
        };

        auto dir = getModelDir();
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);

        // Clean up any stale .part files from prior interrupted downloads
        for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
            if (entry.is_regular_file(ec) && entry.path().extension() == L".part") {
                std::filesystem::remove(entry.path(), ec);
            }
        }

        const int totalFiles = static_cast<int>(kFiles.size());
        for (int i = 0; i < totalFiles; ++i) {
            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
                outErr = L"Download cancelled";
                return false;
            }
            const auto& spec = kFiles[static_cast<size_t>(i)];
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

            bool downloaded = false;
            for (const wchar_t* url : spec.urls) {
                DWORD sc = 0;
                if (downloadUrlToFile(url, dst, progCb, cancelFlag, outErr, sc, spec.min_bytes, spec.expect_json)) {
                    downloaded = true;
                    break;
                }
                if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) return false;
                // Only fall through to next filename candidate on 404/403
                if (sc != 404 && sc != 403) break;
            }
            if (!downloaded) return false;
        }
        return isModelInstalled();
    }

    // Spawns one-shot qp_texify_ocr.exe at BELOW_NORMAL_PRIORITY_CLASS (uses full physical CPU power when idle,
    // yields immediately to foreground UI frames -> zero PC lag, 0 MB idle RAM after exit).
    // Separates stdout (clean Markdown+LaTeX) from stderr (diagnostic errors) so ORT notices never pollute text.
    inline bool runOcrSync(const std::wstring& imagePath,
                           std::wstring& outText,
                           std::wstring& outErr,
                           const std::atomic<bool>* cancelFlag = nullptr,
                           int timeoutMs = 60000) {
        outText.clear();
        outErr.clear();

        if (!isHelperAvailable()) {
            outErr = L"qp_texify_ocr.exe not found next to QuickPalette.exe";
            return false;
        }
        if (!isModelInstalled()) {
            outErr = L"Texify model not downloaded yet (Settings -> NVIDIA AI -> Download Texify)";
            return false;
        }
        if (!isAllowedImagePath(imagePath)) {
            outErr = L"Invalid or unsupported image file for OCR";
            return false;
        }

        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;

        HANDLE hOutRead = nullptr, hOutWrite = nullptr;
        HANDLE hErrRead = nullptr, hErrWrite = nullptr;
        if (!CreatePipe(&hOutRead, &hOutWrite, &sa, 0)) {
            outErr = L"Failed to create OCR stdout pipe";
            return false;
        }
        if (!CreatePipe(&hErrRead, &hErrWrite, &sa, 0)) {
            CloseHandle(hOutRead);
            CloseHandle(hOutWrite);
            outErr = L"Failed to create OCR stderr pipe";
            return false;
        }
        SetHandleInformation(hOutRead, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(hErrRead, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdOutput = hOutWrite;
        si.hStdError  = hErrWrite;
        si.hStdInput  = GetStdHandle(STD_INPUT_HANDLE);

        PROCESS_INFORMATION pi{};
        std::wstring helperExe = getHelperExePath().wstring();
        std::wstring modelDir  = getModelDir().wstring();
        std::wstring cmdLine = quoteWin32Arg(helperExe) + L" --model-dir " + quoteWin32Arg(modelDir) +
                               L" --image " + quoteWin32Arg(imagePath) + L" --max-tokens 384";
        std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
        cmdBuf.push_back(L'\0');

        BOOL created = CreateProcessW(
            helperExe.c_str(), cmdBuf.data(), nullptr, nullptr, TRUE,
            CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,
            nullptr, AppConfig::getExeDir().c_str(), &si, &pi
        );
        CloseHandle(hOutWrite);
        CloseHandle(hErrWrite);

        if (!created) {
            CloseHandle(hOutRead);
            CloseHandle(hErrRead);
            outErr = L"Failed to start qp_texify_ocr.exe (err " + std::to_wstring(GetLastError()) + L")";
            return false;
        }

        std::string rawOut, rawErr;
        char buf[4096];
        auto drainPipe = [&](HANDLE hPipe, std::string& dst, size_t cap) -> bool {
            bool readAny = false;
            DWORD avail = 0;
            while (PeekNamedPipe(hPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                DWORD toRead = (std::min)(avail, static_cast<DWORD>(sizeof(buf)));
                DWORD got = 0;
                if (!ReadFile(hPipe, buf, toRead, &got, nullptr) || got == 0) break;
                if (dst.size() < cap) dst.append(buf, got);
                readAny = true;
            }
            return readAny;
        };

        const ULONGLONG deadline = GetTickCount64() + static_cast<ULONGLONG>((std::max)(10000, timeoutMs));
        bool timedOut = false;
        bool cancelled = false;

        while (true) {
            bool gotOut = drainPipe(hOutRead, rawOut, 262144u);
            bool gotErr = drainPipe(hErrRead, rawErr, 32768u);
            if (gotOut || gotErr) continue;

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

            DWORD waitRes = WaitForSingleObject(pi.hProcess, 15);
            if (waitRes == WAIT_OBJECT_0) {
                drainPipe(hOutRead, rawOut, 262144u);
                drainPipe(hErrRead, rawErr, 32768u);
                break;
            }
        }

        DWORD exitCode = 1;
        GetExitCodeProcess(pi.hProcess, &exitCode);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        CloseHandle(hOutRead);
        CloseHandle(hErrRead);

        if (cancelled) {
            outErr = L"Cancelled";
            return false;
        }
        if (timedOut) {
            outErr = L"OCR timed out";
            return false;
        }
        if (exitCode != 0) {
            std::wstring msg = AppConfig::trim(AppConfig::fromUtf8(rawErr.empty() ? rawOut : rawErr));
            outErr = msg.empty() ? (L"OCR exited with code " + std::to_wstring(exitCode)) : msg;
            return false;
        }

        outText = AppConfig::trim(AppConfig::fromUtf8(rawOut));
        if (outText.empty()) {
            outErr = L"No text detected in image";
            return false;
        }
        return true;
    }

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
