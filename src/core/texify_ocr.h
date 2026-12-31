#pragma once
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <string>
#include <vector>
#include <unordered_map>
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

    // Pinned immutable Hugging Face revision for Xenova/texify (never downloads from moving "main" branch!)
    static constexpr const wchar_t* kPinnedRevision = L"98b3e3d88921ae91525d116d8d79a8402e5b5e4e";
    static constexpr const wchar_t* kPinnedRepoHost = L"huggingface.co";
    static constexpr const wchar_t* kPinnedPathPrefix = L"/Xenova/texify/resolve/98b3e3d88921ae91525d116d8d79a8402e5b5e4e/";

    inline std::filesystem::path getModelDir() {
        return std::filesystem::path(AppConfig::getDataDir()) / L"models" / L"texify";
    }

    inline std::filesystem::path getHelperExePath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"qp_texify_ocr.exe";
    }

    inline std::filesystem::path getChecksumManifestPath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"texify_checksums.sha256";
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
        // Reject Windows PE ("MZ") and ELF ("\x7FELF") executables disguised as model/config data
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
        auto hasValidData = [&](const wchar_t* name, uintmax_t minBytes, uintmax_t maxBytes, bool expectJson) {
            auto p = dir / name;
            if (!std::filesystem::is_regular_file(p, ec) || ec) return false;
            auto sz = std::filesystem::file_size(p, ec);
            if (ec || sz < minBytes || sz > maxBytes) return false;
            return isExpectedFileType(p, expectJson);
        };
        return hasValidData(L"encoder_model.onnx", 1024u * 1024u, 512u * 1024u * 1024u, false) &&
               hasValidData(L"decoder_model_merged.onnx", 1024u * 1024u, 512u * 1024u * 1024u, false) &&
               hasValidData(L"tokenizer.json", 1024u, 32u * 1024u * 1024u, true) &&
               hasValidData(L"config.json", 64u, 1024u * 1024u, true);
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

    struct ManifestEntry {
        std::wstring sha256;
        std::wstring repo_rel_path; // Optional pinned repo relative path (column 3)
    };

    inline bool isSafeRepoRelPath(const std::wstring& rel) {
        if (rel.empty() || rel.size() > 160 || rel.front() == L'/' || rel.front() == L'\\') return false;
        if (rel.find(L"..") != std::wstring::npos || rel.find(L'\\') != std::wstring::npos) return false;
        for (wchar_t c : rel) {
            bool ok = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                      (c >= L'0' && c <= L'9') || c == L'.' || c == L'_' || c == L'-' || c == L'/';
            if (!ok) return false;
        }
        std::wstring low = AppConfig::lowerCopyW(rel);
        bool validExt = (low.size() > 5 && low.substr(low.size() - 5) == L".json") ||
                        (low.size() > 5 && low.substr(low.size() - 5) == L".onnx");
        return validExt;
    }

    // Loads independently maintained SHA-256 checksums bundled in texify_checksums.sha256 next to QuickPalette.exe.
    // Supports both:
    //   "<64-hex-sha256>  <local_filename>  <pinned_repo_rel_path>" (3-column, generated by CI)
    //   "<64-hex-sha256>  <local_filename>"                         (2-column legacy)
    inline std::unordered_map<std::wstring, ManifestEntry> loadChecksumManifest() {
        std::unordered_map<std::wstring, ManifestEntry> out;
        std::ifstream f(getChecksumManifestPath());
        if (!f.is_open()) return out;
        std::string line;
        while (std::getline(f, line)) {
            std::wstring w = AppConfig::trim(AppConfig::fromUtf8(line));
            if (w.empty() || w.front() == L'#') continue;
            size_t sp1 = w.find_first_of(L" \t");
            if (sp1 == std::wstring::npos) continue;
            std::wstring hash = extractSha256HexFromHeader(w.substr(0, sp1));
            std::wstring rest = AppConfig::trim(w.substr(sp1));
            if (hash.empty() || rest.empty()) continue;

            std::wstring fname, repoRel;
            size_t sp2 = rest.find_first_of(L" \t");
            if (sp2 != std::wstring::npos) {
                fname = rest.substr(0, sp2);
                repoRel = AppConfig::trim(rest.substr(sp2));
            } else {
                fname = rest;
            }
            if (!fname.empty() && fname.front() == L'*') fname.erase(0, 1);
            if (!repoRel.empty() && !isSafeRepoRelPath(repoRel)) repoRel.clear();
            if (!fname.empty()) {
                out[AppConfig::lowerCopyW(fname)] = { hash, repoRel };
            }
        }
        return out;
    }

    inline bool isAllowedHuggingFaceHost(const std::wstring& host) {
        std::wstring h = AppConfig::lowerCopyW(host);
        if (h == L"huggingface.co" || h == L"hf.co") return true;
        static const wchar_t* kSuffixes[] = { L".huggingface.co", L".hf.co" };
        for (const wchar_t* suf : kSuffixes) {
            size_t sLen = wcslen(suf);
            if (h.size() > sLen && h.compare(h.size() - sLen, sLen, suf) == 0) return true;
        }
        return false;
    }

    inline bool isAllowedPinnedDownloadUrl(const std::wstring& fullUrl) {
        HttpUtils::HttpsUrlParts parts;
        if (!HttpUtils::parseHttpsUrl(fullUrl, parts) || !parts.secure) return false;
        if (AppConfig::lowerCopyW(parts.host) != kPinnedRepoHost) return false;
        return parts.base_path.rfind(kPinnedPathPrefix, 0) == 0;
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

    // Streaming HTTPS-only pinned download with independent SHA-256 verification, size bounds,
    // file-type validation, non-PE check, and atomic MoveFileExW replacement.
    inline bool downloadUrlToFile(const std::wstring& fullUrl,
                                  const std::filesystem::path& dstPath,
                                  const std::function<void(uint64_t bytesDone, uint64_t bytesTotal)>& onProgress,
                                  const std::atomic<bool>* cancelFlag,
                                  std::wstring& outErr,
                                  DWORD& outStatus,
                                  const std::wstring& expectedPinnedSha256,
                                  uint64_t minBytes,
                                  uint64_t maxBytes,
                                  bool expectJson) {
        outErr.clear();
        outStatus = 0;

        auto isCancelled = [&]() -> bool {
            return cancelFlag && cancelFlag->load(std::memory_order_relaxed);
        };
        if (isCancelled()) { outErr = L"Cancelled"; return false; }

        if (!isAllowedPinnedDownloadUrl(fullUrl)) {
            outErr = L"Download URL blocked (must use pinned HTTPS Xenova/texify revision)";
            return false;
        }
        HttpUtils::HttpsUrlParts parts;
        HttpUtils::parseHttpsUrl(fullUrl, parts);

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

        // Verify final redirected URL remained HTTPS on an allowlisted Hugging Face CDN host
        wchar_t finalUrlBuf[2048]{};
        DWORD finalUrlSz = sizeof(finalUrlBuf);
        if (WinHttpQueryOption(hReq, WINHTTP_OPTION_URL, finalUrlBuf, &finalUrlSz)) {
            HttpUtils::HttpsUrlParts finalParts;
            if (!HttpUtils::parseHttpsUrl(finalUrlBuf, finalParts) || !finalParts.secure ||
                !isAllowedHuggingFaceHost(finalParts.host)) {
                outErr = L"Blocked redirect to unexpected host during model download";
                WinHttpCloseHandle(hReq);
                WinHttpCloseHandle(hConn);
                return false;
            }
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
            if (contentLen > maxBytes || (contentLen > 0 && contentLen < minBytes)) {
                outErr = L"Unexpected file size (" + std::to_wstring(contentLen) + L" bytes) for " + dstPath.filename().wstring();
                WinHttpCloseHandle(hReq);
                WinHttpCloseHandle(hConn);
                return false;
            }
        }

        // Require independently maintained SHA-256 from texify_checksums.sha256 (never trust ETag alone!)
        std::wstring expectedSha = extractSha256HexFromHeader(expectedPinnedSha256);
        if (expectedSha.empty()) {
            outErr = L"Missing independently pinned SHA-256 checksum in texify_checksums.sha256 for " + dstPath.filename().wstring();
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
        if (!sha.valid()) {
            out.close();
            std::filesystem::remove(tmpPath, ec);
            outErr = L"Windows CNG SHA-256 initialization failed";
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

            done += read;
            if (done > maxBytes) {
                return failAndClean(L"Downloaded file exceeded maximum allowed size");
            }
            if (!sha.update(buf.data(), read)) {
                return failAndClean(L"SHA-256 hashing error");
            }
            out.write(buf.data(), read);
            if (!out.good()) {
                return failAndClean(L"Disk write error");
            }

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
        if (done < minBytes || done > maxBytes || (contentLen > 0 && done != contentLen)) {
            std::filesystem::remove(tmpPath, ec);
            outErr = L"Incomplete or invalid file size (" + std::to_wstring(done) +
                     L" of " + std::to_wstring(contentLen) + L" bytes)";
            return false;
        }
        if (!isExpectedFileType(tmpPath, expectJson)) {
            std::filesystem::remove(tmpPath, ec);
            outErr = L"Rejected invalid or executable file content for " + dstPath.filename().wstring();
            return false;
        }

        std::wstring actualSha = sha.finalizeHex();
        if (actualSha.empty() || actualSha != expectedSha) {
            std::filesystem::remove(tmpPath, ec);
            outErr = L"SHA-256 checksum mismatch for " + dstPath.filename().wstring();
            return false;
        }

        if (onProgress) onProgress(done, contentLen > 0 ? contentLen : done);

        if (!MoveFileExW(tmpPath.c_str(), dstPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            std::filesystem::remove(tmpPath, ec);
            outErr = L"Failed to move verified model file into place (Win32 error " + std::to_wstring(GetLastError()) + L")";
            return false;
        }
        return true;
    }

    inline bool downloadModelFiles(const std::function<void(const std::wstring& statusText)>& onStatus,
                                   const std::atomic<bool>* cancelFlag,
                                   std::wstring& outErr) {
        outErr.clear();

        auto manifest = loadChecksumManifest();
        if (manifest.empty()) {
            outErr = L"Missing texify_checksums.sha256 next to QuickPalette.exe (required to verify pinned model integrity)";
            return false;
        }

        struct FileSpec {
            const wchar_t* local_name;
            const wchar_t* repo_rel_path;
            const wchar_t* label;
            uint64_t min_bytes;
            uint64_t max_bytes;
            bool expect_json;
        };
        static const FileSpec kFiles[] = {
            { L"config.json",               L"config.json",                              L"config.json",            64u,            1024u * 1024u,          true  },
            { L"preprocessor_config.json",  L"preprocessor_config.json",                 L"preprocessor_config.json", 32u,          1024u * 1024u,          true  },
            { L"tokenizer.json",            L"tokenizer.json",                           L"tokenizer.json",         1024u,          32u * 1024u * 1024u,    true  },
            { L"encoder_model.onnx",        L"onnx/encoder_model_quantized.onnx",        L"Texify encoder (q8)",    1024u * 1024u,  512u * 1024u * 1024u,   false },
            { L"decoder_model_merged.onnx", L"onnx/decoder_model_merged_quantized.onnx", L"Texify decoder (q8)",    1024u * 1024u,  512u * 1024u * 1024u,   false }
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

        const std::wstring baseUrl = std::wstring(L"https://") + kPinnedRepoHost + kPinnedPathPrefix;
        constexpr int totalFiles = static_cast<int>(sizeof(kFiles) / sizeof(kFiles[0]));

        for (int i = 0; i < totalFiles; ++i) {
            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
                outErr = L"Download cancelled";
                return false;
            }
            const auto& spec = kFiles[i];
            auto dst = dir / spec.local_name;

            std::wstring expectedSha;
            std::wstring repoRelPath = spec.repo_rel_path;
            auto itLocal = manifest.find(AppConfig::lowerCopyW(spec.local_name));
            if (itLocal != manifest.end()) {
                expectedSha = itLocal->second.sha256;
                if (!itLocal->second.repo_rel_path.empty()) repoRelPath = itLocal->second.repo_rel_path;
            } else {
                auto itRepo = manifest.find(AppConfig::lowerCopyW(spec.repo_rel_path));
                if (itRepo != manifest.end()) expectedSha = itRepo->second.sha256;
            }
            if (expectedSha.empty()) {
                outErr = L"Missing checksum entry for " + std::wstring(spec.local_name) + L" in texify_checksums.sha256";
                return false;
            }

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
            std::wstring url = baseUrl + repoRelPath;
            if (!downloadUrlToFile(url, dst, progCb, cancelFlag, outErr, sc,
                                   expectedSha, spec.min_bytes, spec.max_bytes, spec.expect_json)) {
                return false;
            }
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
