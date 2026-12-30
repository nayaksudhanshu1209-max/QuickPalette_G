#pragma once
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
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

#pragma comment(lib, "bcrypt.lib")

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
        unsigned char magic[2]{ 0, 0 };
        f.read(reinterpret_cast<char*>(magic), 2);
        if (f.gcount() < 2) return false;
        // Reject Windows PE executables ("MZ") disguised as model/config data
        return !(magic[0] == 'M' && magic[1] == 'Z');
    }

    inline bool isModelInstalled() {
        std::error_code ec;
        auto dir = getModelDir();
        auto hasValidData = [&](const wchar_t* name, uintmax_t minBytes) {
            auto p = dir / name;
            return std::filesystem::is_regular_file(p, ec) && !ec &&
                   std::filesystem::file_size(p, ec) >= minBytes && !ec &&
                   isFileNonExecutableData(p);
        };
        return hasValidData(L"encoder_model.onnx", 1024u * 1024u) &&
               hasValidData(L"decoder_model_merged.onnx", 1024u * 1024u) &&
               hasValidData(L"tokenizer.json", 1024u) &&
               hasValidData(L"config.json", 64u);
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

    inline std::wstring extractSha256HexFromHeader(const std::wstring& raw) {
        std::wstring s = AppConfig::trim(raw);
        if (s.rfind(L"W/", 0) == 0) s.erase(0, 2);
        while (!s.empty() && (s.front() == L'"' || s.front() == L'\'')) s.erase(0, 1);
        while (!s.empty() && (s.back() == L'"' || s.back() == L'\'')) s.pop_back();
        if (s.size() != 64) return {};
        for (wchar_t& c : s) {
            c = static_cast<wchar_t>(towlower(c));
            bool isHex = (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f');
            if (!isHex) return {};
        }
        return s;
    }

    inline std::wstring queryHeaderString(HINTERNET hReq, const wchar_t* headerName) {
        wchar_t buf[256]{};
        DWORD sz = sizeof(buf);
        if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_CUSTOM, headerName, buf, &sz, WINHTTP_NO_HEADER_INDEX)) {
            return std::wstring(buf, sz / sizeof(wchar_t));
        }
        return {};
    }

    // Streaming CNG SHA-256 verifier (zero external dependencies)
    class StreamingSha256 {
        BCRYPT_ALG_HANDLE alg_ = nullptr;
        BCRYPT_HASH_HANDLE hash_ = nullptr;
        std::vector<BYTE> hash_obj_;
        bool ok_ = false;
    public:
        StreamingSha256() {
            if (BCryptOpenAlgorithmProvider(&alg_, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return;
            DWORD objLen = 0, cbData = 0;
            if (BCryptGetProperty(alg_, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cbData, 0) != 0 || objLen == 0) return;
            hash_obj_.resize(objLen);
            if (BCryptCreateHash(alg_, &hash_, hash_obj_.data(), objLen, nullptr, 0, 0) != 0) return;
            ok_ = true;
        }
        ~StreamingSha256() {
            if (hash_) BCryptDestroyHash(hash_);
            if (alg_) BCryptCloseAlgorithmProvider(alg_, 0);
        }
        bool valid() const { return ok_; }
        bool update(const void* data, size_t len) {
            if (!ok_) return false;
            if (len == 0) return true;
            if (BCryptHashData(hash_, reinterpret_cast<PUCHAR>(const_cast<void*>(data)), static_cast<ULONG>(len), 0) != 0) {
                ok_ = false;
                return false;
            }
            return true;
        }
        std::wstring finalizeHex() {
            if (!ok_) return {};
            BYTE digest[32]{};
            if (BCryptFinishHash(hash_, digest, sizeof(digest), 0) != 0) return {};
            static const wchar_t* kHex = L"0123456789abcdef";
            std::wstring out;
            out.reserve(64);
            for (BYTE b : digest) {
                out.push_back(kHex[b >> 4]);
                out.push_back(kHex[b & 0x0F]);
            }
            return out;
        }
    };

    // Quotes a Windows command-line argument safely (prevents embedded quotes/trailing backslash injection)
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

    // Streaming HTTPS-only file download with CNG SHA-256 verification (verifies Hugging Face X-Linked-Etag
    // / optional pinned SHA-256, Content-Length completeness, non-PE data check, and atomic .part cleanup).
    inline bool downloadUrlToFile(const std::wstring& fullUrl,
                                  const std::filesystem::path& dstPath,
                                  const std::function<void(uint64_t bytesDone, uint64_t bytesTotal)>& onProgress,
                                  const std::atomic<bool>* cancelFlag,
                                  std::wstring& outErr,
                                  DWORD& outStatus,
                                  bool requireSha256Header = false,
                                  const wchar_t* pinnedSha256Hex = nullptr) {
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

        // Follow HTTPS redirects only — block any downgrade from HTTPS to HTTP!
        DWORD redirPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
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

        // Extract expected SHA-256 from pinned hash or Hugging Face X-Linked-Etag / ETag LFS SHA-256 header
        std::wstring expectedSha;
        if (pinnedSha256Hex && pinnedSha256Hex[0] != L'\0') {
            expectedSha = extractSha256HexFromHeader(pinnedSha256Hex);
        }
        if (expectedSha.empty()) {
            expectedSha = extractSha256HexFromHeader(queryHeaderString(hReq, L"X-Linked-Etag"));
        }
        if (expectedSha.empty()) {
            expectedSha = extractSha256HexFromHeader(queryHeaderString(hReq, L"ETag"));
        }
        if (requireSha256Header && expectedSha.empty()) {
            outErr = L"Missing SHA-256 integrity header for ONNX model";
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            return false;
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

        StreamingSha256 sha;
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

            if (sha.valid()) sha.update(buf.data(), read);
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

        out.close();
        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConn);

        if (isCancelled()) {
            std::filesystem::remove(tmpPath, ec);
            outErr = L"Download cancelled";
            return false;
        }
        if (done == 0 || (contentLen > 0 && done != contentLen)) {
            std::filesystem::remove(tmpPath, ec);
            outErr = L"Incomplete download (received " + std::to_wstring(done) +
                     L" of " + std::to_wstring(contentLen) + L" bytes)";
            return false;
        }
        if (!isFileNonExecutableData(tmpPath)) {
            std::filesystem::remove(tmpPath, ec);
            outErr = L"Rejected unexpected executable payload in model download";
            return false;
        }
        if (!expectedSha.empty()) {
            std::wstring actualSha = sha.finalizeHex();
            if (actualSha.empty() || actualSha != expectedSha) {
                std::filesystem::remove(tmpPath, ec);
                outErr = L"SHA-256 verification failed for " + dstPath.filename().wstring();
                return false;
            }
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
            bool is_onnx_lfs;
        };
        static const FileSpec kFiles[] = {
            {
                L"config.json",
                L"https://huggingface.co/Xenova/texify/resolve/main/config.json",
                nullptr,
                L"config.json",
                false
            },
            {
                L"preprocessor_config.json",
                L"https://huggingface.co/Xenova/texify/resolve/main/preprocessor_config.json",
                nullptr,
                L"preprocessor_config.json",
                false
            },
            {
                L"tokenizer.json",
                L"https://huggingface.co/Xenova/texify/resolve/main/tokenizer.json",
                nullptr,
                L"tokenizer.json",
                false
            },
            {
                L"encoder_model.onnx",
                L"https://huggingface.co/Xenova/texify/resolve/main/onnx/encoder_model_int8.onnx",
                L"https://huggingface.co/Xenova/texify/resolve/main/onnx/encoder_model_quantized.onnx",
                L"Texify encoder (int8)",
                true
            },
            {
                L"decoder_model_merged.onnx",
                L"https://huggingface.co/Xenova/texify/resolve/main/onnx/decoder_model_merged_int8.onnx",
                L"https://huggingface.co/Xenova/texify/resolve/main/onnx/decoder_model_merged_quantized.onnx",
                L"Texify decoder (int8)",
                true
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
            bool ok = downloadUrlToFile(spec.primary_url, dst, progCb, cancelFlag, outErr, sc, spec.is_onnx_lfs);
            if (!ok && spec.fallback_url && (sc == 404 || sc == 403)) {
                ok = downloadUrlToFile(spec.fallback_url, dst, progCb, cancelFlag, outErr, sc, spec.is_onnx_lfs);
            }
            if (!ok) return false;
        }
        return isModelInstalled();
    }

    // Spawns one-shot qp_texify_ocr.exe (from the application directory only), reads UTF-8 Markdown+LaTeX from stdout,
    // and exits immediately -> 0 MB idle RAM.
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
        if (!isAllowedImagePath(imagePath)) {
            outErr = L"Invalid or unsupported image file for OCR";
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
