#pragma once
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <vector>
#include <functional>
#include <atomic>
#include <mutex>
#include <unordered_map>
#include <thread>
#include <cmath>
#include "config.h"

namespace HttpUtils {

    inline std::wstring sanitizeApiKey(const std::wstring& raw) {
        std::wstring clean;
        clean.reserve(raw.size());
        for (wchar_t c : raw) {
            if (c >= 33 && c <= 126 && c != L'"' && c != L'\'') {
                clean.push_back(c);
            }
        }
        return clean;
    }

    inline std::wstring describeWinHttpError(DWORD err, const wchar_t* stage) {
        if (err == 12007) return L"DNS failed (12007) - cannot resolve API host.";
        if (err == 12002) return L"Connection timed out (12002) at " + std::wstring(stage) + L".";
        if (err == 12029) return L"Cannot connect (12029) - check firewall, VPN, or internet.";
        if (err == 12175) return L"TLS/SSL error (12175) - check system date/time or VPN.";
        return L"Network error " + std::to_wstring(err) + L" at " + std::wstring(stage) + L".";
    }

    // Live server-returned rate-limit headers (Groq sends these on every 200 and 429 response)
    struct RateLimitHeaders {
        int limit_requests = -1;     // x-ratelimit-limit-requests (RPD)
        int remaining_requests = -1; // x-ratelimit-remaining-requests (RPD remaining)
        int reset_requests_sec = -1; // x-ratelimit-reset-requests
        int limit_tokens = -1;       // x-ratelimit-limit-tokens (TPM)
        int remaining_tokens = -1;   // x-ratelimit-remaining-tokens (TPM remaining)
        int reset_tokens_sec = -1;   // x-ratelimit-reset-tokens
        int retry_after_sec = 0;     // retry-after (on 429)

        bool any() const {
            return limit_requests >= 0 || remaining_requests >= 0 ||
                   limit_tokens >= 0 || remaining_tokens >= 0 || retry_after_sec > 0;
        }
    };

    namespace detail {
        // Explicit WinHTTP option constants for compatibility across all Windows SDK / MinGW versions
        static constexpr DWORD kOptionRedirectPolicy      = 88;         // WINHTTP_OPTION_REDIRECT_POLICY
        static constexpr DWORD kRedirectPolicyNever       = 0;          // WINHTTP_OPTION_REDIRECT_POLICY_NEVER
        static constexpr DWORD kOptionDecompression       = 118;        // WINHTTP_OPTION_DECOMPRESSION
        static constexpr DWORD kDecompFlagAll             = 0x00000003; // GZIP (0x1) | DEFLATE (0x2)
        static constexpr DWORD kOptionEnableHttpProtocol  = 133;        // WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL
        static constexpr DWORD kProtoHttp2                = 0x00000001; // WINHTTP_PROTOCOL_FLAG_HTTP2
        static constexpr DWORD kProtoHttp3                = 0x00000002; // WINHTTP_PROTOCOL_FLAG_HTTP3
        static constexpr DWORD kOptionIpv6FastFallback    = 140;        // WINHTTP_OPTION_IPV6_FAST_FALLBACK
        static constexpr DWORD kOptionHttp2KeepAlive      = 164;        // WINHTTP_OPTION_HTTP2_KEEPALIVE
        static constexpr DWORD kTls12                     = 0x00000800;
        static constexpr DWORD kTls13                     = 0x00002000;

        inline void enableFastestHttpProtocol(HINTERNET handle) {
            // Try HTTP/3 (QUIC) + HTTP/2 first; fall back to HTTP/2 on older Windows 10 builds
            DWORD proto = kProtoHttp2 | kProtoHttp3;
            if (!WinHttpSetOption(handle, kOptionEnableHttpProtocol, &proto, sizeof(proto))) {
                proto = kProtoHttp2;
                WinHttpSetOption(handle, kOptionEnableHttpProtocol, &proto, sizeof(proto));
            }
        }

        // Thread-safe persistent session & connection pool so TLS 1.3 + HTTP/2/3 sockets stay warm
        class SessionPool {
            std::mutex mtx_;
            HINTERNET sessions_[2] = { nullptr, nullptr };
            std::unordered_map<std::wstring, HINTERNET> connects_[2];
            std::atomic<int> preferredMode_{ 0 }; // 0 = direct (fast, avoids WPAD hangs), 1 = system auto-proxy

            HINTERNET getSessionLocked(int mode) {
                if (sessions_[mode]) return sessions_[mode];

                const DWORD accessType = (mode == 0)
                    ? WINHTTP_ACCESS_TYPE_NO_PROXY
                    : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY;

                HINTERNET hSession = WinHttpOpen(L"QuickPalette/1.0", accessType,
                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
                if (!hSession) return nullptr;

                // Happy Eyeballs IPv4 fallback so broken IPv6 routes don't cause 12002 timeouts
                BOOL fastFallback = TRUE;
                WinHttpSetOption(hSession, kOptionIpv6FastFallback, &fastFallback, sizeof(fastFallback));

                // Enforce TLS 1.3 + TLS 1.2 only (no legacy TLS 1.0/1.1)
                DWORD prot = kTls12 | kTls13;
                if (!WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &prot, sizeof(prot))) {
                    prot = kTls12;
                    WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &prot, sizeof(prot));
                }

                // Negotiate HTTP/3 (QUIC) + HTTP/2 with 15s keep-alive pings to preserve warm sockets
                enableFastestHttpProtocol(hSession);
                DWORD keepAliveMs = 15000;
                WinHttpSetOption(hSession, kOptionHttp2KeepAlive, &keepAliveMs, sizeof(keepAliveMs));

                // Never follow redirects automatically so API keys / Bearer tokens cannot leak or downgrade
                DWORD redirectPolicy = kRedirectPolicyNever;
                WinHttpSetOption(hSession, kOptionRedirectPolicy, &redirectPolicy, sizeof(redirectPolicy));

                sessions_[mode] = hSession;
                return hSession;
            }

        public:
            static SessionPool& instance() {
                static SessionPool pool;
                return pool;
            }

            ~SessionPool() {
                std::lock_guard<std::mutex> lock(mtx_);
                for (int m = 0; m < 2; ++m) {
                    for (auto& kv : connects_[m]) {
                        if (kv.second) WinHttpCloseHandle(kv.second);
                    }
                    connects_[m].clear();
                    if (sessions_[m]) {
                        WinHttpCloseHandle(sessions_[m]);
                        sessions_[m] = nullptr;
                    }
                }
            }

            int preferredMode() const {
                return preferredMode_.load(std::memory_order_relaxed);
            }

            void setPreferredMode(int mode) {
                preferredMode_.store(mode, std::memory_order_relaxed);
            }

            HINTERNET getConnect(int mode, const std::wstring& host, DWORD& outErr, const wchar_t*& outStage) {
                std::lock_guard<std::mutex> lock(mtx_);
                HINTERNET hSession = getSessionLocked(mode);
                if (!hSession) {
                    outErr = GetLastError();
                    outStage = L"Open";
                    return nullptr;
                }
                auto it = connects_[mode].find(host);
                if (it != connects_[mode].end() && it->second) {
                    return it->second;
                }
                HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
                if (!hConnect) {
                    outErr = GetLastError();
                    outStage = L"Connect";
                    return nullptr;
                }
                connects_[mode][host] = hConnect;
                return hConnect;
            }
        };

        // Parses Go-style duration headers (e.g. "12s", "1m5s", "500ms", "3.5s") used by Groq rate-limit headers
        inline int parseDurationSeconds(const std::wstring& val) {
            if (val.empty()) return 0;
            double totalSec = 0.0;
            size_t i = 0;
            while (i < val.size()) {
                while (i < val.size() && (val[i] == L' ' || val[i] == L'\t')) ++i;
                size_t numStart = i;
                while (i < val.size() && ((val[i] >= L'0' && val[i] <= L'9') || val[i] == L'.')) ++i;
                if (i == numStart) { ++i; continue; }
                double num = _wtof(val.substr(numStart, i - numStart).c_str());
                size_t unitStart = i;
                while (i < val.size() && ((val[i] >= L'a' && val[i] <= L'z') || (val[i] >= L'A' && val[i] <= L'Z'))) ++i;
                std::wstring unit = val.substr(unitStart, i - unitStart);
                if (unit == L"ms") totalSec += num / 1000.0;
                else if (unit == L"m") totalSec += num * 60.0;
                else if (unit == L"h") totalSec += num * 3600.0;
                else totalSec += num; // "s" or bare seconds
            }
            if (totalSec <= 0.0) return 0;
            return static_cast<int>(std::ceil(totalSec));
        }

        inline std::wstring queryCustomHeader(HINTERNET hRequest, const wchar_t* headerName) {
            wchar_t buf[128]{};
            DWORD sz = sizeof(buf) - sizeof(wchar_t);
            if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CUSTOM, headerName, buf, &sz, WINHTTP_NO_HEADER_INDEX)) {
                return std::wstring(buf, sz / sizeof(wchar_t));
            }
            return L"";
        }

        inline int parseIntHeader(const std::wstring& s) {
            std::wstring t = AppConfig::trim(s);
            if (t.empty()) return -1;
            bool anyDig = false;
            int val = 0;
            for (wchar_t c : t) {
                if (c >= L'0' && c <= L'9') {
                    anyDig = true;
                    val = val * 10 + (c - L'0');
                } else {
                    break;
                }
            }
            return anyDig ? val : -1;
        }

        inline void queryRateLimitHeaders(HINTERNET hRequest, RateLimitHeaders& out) {
            out = RateLimitHeaders{};
            out.limit_requests     = parseIntHeader(queryCustomHeader(hRequest, L"x-ratelimit-limit-requests"));
            out.remaining_requests = parseIntHeader(queryCustomHeader(hRequest, L"x-ratelimit-remaining-requests"));
            out.reset_requests_sec = parseDurationSeconds(queryCustomHeader(hRequest, L"x-ratelimit-reset-requests"));
            out.limit_tokens       = parseIntHeader(queryCustomHeader(hRequest, L"x-ratelimit-limit-tokens"));
            out.remaining_tokens   = parseIntHeader(queryCustomHeader(hRequest, L"x-ratelimit-remaining-tokens"));
            out.reset_tokens_sec   = parseDurationSeconds(queryCustomHeader(hRequest, L"x-ratelimit-reset-tokens"));

            DWORD retrySec = 0;
            DWORD sz = sizeof(retrySec);
            if (WinHttpQueryHeaders(hRequest,
                    WINHTTP_QUERY_RETRY_AFTER | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX, &retrySec, &sz, WINHTTP_NO_HEADER_INDEX) && retrySec > 0) {
                out.retry_after_sec = static_cast<int>(retrySec);
            }
        }

        inline int queryRetryAfterSeconds(HINTERNET hRequest, const RateLimitHeaders* rl = nullptr) {
            if (rl && rl->retry_after_sec > 0) return rl->retry_after_sec;
            DWORD retrySec = 0;
            DWORD sz = sizeof(retrySec);
            if (WinHttpQueryHeaders(hRequest,
                    WINHTTP_QUERY_RETRY_AFTER | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX, &retrySec, &sz, WINHTTP_NO_HEADER_INDEX) && retrySec > 0) {
                return static_cast<int>(retrySec);
            }
            int tokReset = rl ? rl->reset_tokens_sec : parseDurationSeconds(queryCustomHeader(hRequest, L"x-ratelimit-reset-tokens"));
            int reqReset = rl ? rl->reset_requests_sec : parseDurationSeconds(queryCustomHeader(hRequest, L"x-ratelimit-reset-requests"));
            if (tokReset > 0 && reqReset > 0) return (tokReset < reqReset) ? tokReset : reqReset;
            return (tokReset > 0) ? tokReset : reqReset;
        }

        inline bool executeHttpsInternal(const std::wstring& method,
                                         const std::wstring& host,
                                         const std::wstring& path,
                                         const std::vector<std::string>& headersUtf8,
                                         const std::string& bodyUtf8,
                                         int receiveTimeoutSec,
                                         bool enableCompression,
                                         const std::function<bool(const char*, size_t)>& streamCallback,
                                         std::string& outBody,
                                         DWORD& outStatus,
                                         int& outRetryAfterSec,
                                         std::wstring& outErr,
                                         const std::atomic<bool>* cancelFlag = nullptr,
                                         RateLimitHeaders* outRateHeaders = nullptr) {
            std::wstring winHeaders;
            for (const auto& h : headersUtf8) {
                winHeaders += AppConfig::fromUtf8(h) + L"\r\n";
            }

            outBody.clear();
            outStatus = 0;
            outRetryAfterSec = 0;
            outErr.clear();

            auto& pool = SessionPool::instance();
            const int pref = pool.preferredMode();
            const int other = 1 - pref;
            // Try preferred mode first, retry once on stale keep-alive reset, then try alternate proxy mode
            const int attemptModes[3] = { pref, pref, other };

            DWORD lastErr = 0;
            const wchar_t* stage = L"Open";

            for (int attempt = 0; attempt < 3; ++attempt) {
                if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
                    outErr = L"Request cancelled.";
                    return false;
                }

                // Skip redundant same-mode retry unless the prior error was a stale/reset keep-alive socket
                if (attempt == 1 && lastErr != 12030 && lastErr != 12152) {
                    continue;
                }
                // If TLS connection succeeded and upstream model timed out during response/stream read,
                // don't double the wait by retrying the same stalled endpoint on the alternate proxy mode
                if (attempt == 2 && lastErr == 12002 &&
                    (wcscmp(stage, L"ReceiveResponse") == 0 || wcscmp(stage, L"ReadData") == 0)) {
                    break;
                }

                const int mode = attemptModes[attempt];
                HINTERNET hConnect = pool.getConnect(mode, host, lastErr, stage);
                if (!hConnect) continue;

                HINTERNET hRequest = WinHttpOpenRequest(hConnect, method.c_str(), path.c_str(),
                    nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
                if (!hRequest) {
                    lastErr = GetLastError();
                    stage = L"OpenRequest";
                    continue;
                }

                enableFastestHttpProtocol(hRequest);

                DWORD redirectPolicy = kRedirectPolicyNever;
                WinHttpSetOption(hRequest, kOptionRedirectPolicy, &redirectPolicy, sizeof(redirectPolicy));

                // Enable gzip/deflate for buffered responses; leave off for SSE so chunks flush immediately
                if (enableCompression) {
                    DWORD decomp = kDecompFlagAll;
                    WinHttpSetOption(hRequest, kOptionDecompression, &decomp, sizeof(decomp));
                }

                WinHttpSetTimeouts(hRequest, 4000, 6000, 15000, receiveTimeoutSec * 1000);

                LPCWSTR hdrPtr = winHeaders.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : winHeaders.c_str();
                DWORD hdrLen = winHeaders.empty() ? 0 : static_cast<DWORD>(-1L);
                LPVOID pBody = (method == L"POST" && !bodyUtf8.empty())
                    ? const_cast<char*>(bodyUtf8.data())
                    : WINHTTP_NO_REQUEST_DATA;
                DWORD bodyLen = (method == L"POST") ? static_cast<DWORD>(bodyUtf8.size()) : 0;

                bool ok = false;
                bool streamedAnyBytes = false;

                if (!WinHttpSendRequest(hRequest, hdrPtr, hdrLen, pBody, bodyLen, bodyLen, 0)) {
                    lastErr = GetLastError();
                    stage = L"SendRequest";
                } else if (!WinHttpReceiveResponse(hRequest, nullptr)) {
                    lastErr = GetLastError();
                    stage = L"ReceiveResponse";
                } else {
                    DWORD sz = sizeof(outStatus);
                    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &sz, WINHTTP_NO_HEADER_INDEX);

                    RateLimitHeaders rl{};
                    if (outRateHeaders || outStatus == 429 || outStatus == 503) {
                        queryRateLimitHeaders(hRequest, rl);
                        if (outRateHeaders) *outRateHeaders = rl;
                    }
                    if (outStatus == 429 || outStatus == 503) {
                        outRetryAfterSec = queryRetryAfterSeconds(hRequest, &rl);
                    }

                    if (streamCallback && outStatus == 200) {
                        char buf[4096];
                        DWORD read = 0;
                        bool readFailed = false;
                        while (true) {
                            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
                                break;
                            }
                            if (!WinHttpReadData(hRequest, buf, sizeof(buf), &read)) {
                                lastErr = GetLastError();
                                stage = L"ReadData";
                                readFailed = true;
                                break;
                            }
                            if (read == 0) break;
                            streamedAnyBytes = true;
                            if (!streamCallback(buf, static_cast<size_t>(read))) {
                                break;
                            }
                        }
                        ok = !readFailed || streamedAnyBytes;
                    } else {
                        char buf[8192];
                        DWORD read = 0;
                        while (WinHttpReadData(hRequest, buf, sizeof(buf), &read) && read > 0) {
                            outBody.append(buf, read);
                            if (streamCallback && outBody.size() >= 65536) break; // Cap error body size
                        }
                        ok = true;
                    }
                }

                WinHttpCloseHandle(hRequest);

                if (ok) {
                    pool.setPreferredMode(mode);
                    return true;
                }
                if (streamedAnyBytes) {
                    // Do not silently retry after partial tokens were already emitted
                    return true;
                }
            }

            outErr = describeWinHttpError(lastErr, stage);
            return false;
        }
    } // namespace detail

    // Per-host background DNS + TCP/QUIC + TLS 1.3 connection pre-warmer (no API key sent, zero quota cost)
    inline void prewarmHost(const std::wstring& host) {
        if (host.empty()) return;
        static std::mutex warmMtx;
        static std::unordered_map<std::wstring, ULONGLONG> lastWarmByHost;

        const ULONGLONG now = GetTickCount64();
        {
            std::lock_guard<std::mutex> lock(warmMtx);
            auto it = lastWarmByHost.find(host);
            if (it != lastWarmByHost.end() && (now - it->second) < 45000ULL) {
                return;
            }
            lastWarmByHost[host] = now;
        }

        std::thread([host]() {
            std::string discardBody;
            DWORD discardStatus = 0;
            int discardRetry = 0;
            std::wstring discardErr;
            detail::executeHttpsInternal(
                L"HEAD", host, L"/", {}, {}, 3, false, nullptr,
                discardBody, discardStatus, discardRetry, discardErr, nullptr
            );
        }).detach();
    }

    // Backwards-compatible buffered HTTPS request (now with HTTP/3+HTTP/2, pooling, gzip, TLS 1.3)
    inline bool httpsRequest(const std::wstring& method,
                             const std::wstring& host,
                             const std::wstring& path,
                             const std::vector<std::string>& headersUtf8,
                             const std::string& bodyUtf8,
                             int receiveTimeoutSec,
                             std::string& outBody,
                             DWORD& outStatus,
                             std::wstring& outErr) {
        int discardRetry = 0;
        return detail::executeHttpsInternal(
            method, host, path, headersUtf8, bodyUtf8, receiveTimeoutSec,
            true, nullptr, outBody, outStatus, discardRetry, outErr, nullptr
        );
    }

    // Streaming HTTPS request for SSE (Gemini & Groq) with instant chunk delivery
    inline bool httpsStreamRequest(const std::wstring& method,
                                   const std::wstring& host,
                                   const std::wstring& path,
                                   const std::vector<std::string>& headersUtf8,
                                   const std::string& bodyUtf8,
                                   int receiveTimeoutSec,
                                   const std::function<bool(const char*, size_t)>& onChunk,
                                   std::string& outErrorBody,
                                   DWORD& outStatus,
                                   int& outRetryAfterSec,
                                   std::wstring& outErr,
                                   const std::atomic<bool>* cancelFlag = nullptr,
                                   RateLimitHeaders* outRateHeaders = nullptr) {
        return detail::executeHttpsInternal(
            method, host, path, headersUtf8, bodyUtf8, receiveTimeoutSec,
            false, onChunk, outErrorBody, outStatus, outRetryAfterSec, outErr, cancelFlag, outRateHeaders
        );
    }

} // namespace HttpUtils
