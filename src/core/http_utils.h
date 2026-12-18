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
#include <cwctype>
#include "config.h"

namespace HttpUtils {

    struct HttpsUrlParts {
        std::wstring host;
        std::wstring base_path; // Normalized path without trailing slash (e.g. "/api/v1", "/v1beta", or "")
    };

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

    // Parses and validates a cloud HTTPS Base URL (strictly HTTPS; rejects local http:// & loopback hosts)
    inline bool parseHttpsUrl(const std::wstring& rawUrl, HttpsUrlParts& out, std::wstring* outErr = nullptr) {
        out = HttpsUrlParts{};
        std::wstring u = AppConfig::trim(rawUrl);
        if (u.empty()) {
            if (outErr) *outErr = L"Base URL is empty.";
            return false;
        }

        std::wstring low = u;
        for (auto& c : low) c = static_cast<wchar_t>(towlower(c));

        if (low.rfind(L"http://", 0) == 0) {
            if (outErr) *outErr = L"Only cloud HTTPS endpoints are supported (use https://...).";
            return false;
        }
        if (low.rfind(L"https://", 0) == 0) {
            u = u.substr(8);
        } else if (u.find(L"://") != std::wstring::npos) {
            if (outErr) *outErr = L"Unsupported URL scheme (use https://...).";
            return false;
        }

        // Strip query/fragment if pasted accidentally
        size_t qPos = u.find_first_of(L"?#");
        if (qPos != std::wstring::npos) u = u.substr(0, qPos);

        size_t slash = u.find(L'/');
        std::wstring hostPart = (slash == std::wstring::npos) ? u : u.substr(0, slash);
        std::wstring pathPart = (slash == std::wstring::npos) ? L"" : u.substr(slash);

        // Strip optional :443 port suffix; reject non-standard custom/local ports
        size_t colon = hostPart.find(L':');
        if (colon != std::wstring::npos) {
            std::wstring portStr = hostPart.substr(colon + 1);
            if (portStr != L"443") {
                if (outErr) *outErr = L"Only standard HTTPS port 443 cloud endpoints are supported.";
                return false;
            }
            hostPart = hostPart.substr(0, colon);
        }

        hostPart = AppConfig::trim(hostPart);
        if (hostPart.empty() || hostPart.find(L' ') != std::wstring::npos) {
            if (outErr) *outErr = L"Invalid hostname in Base URL.";
            return false;
        }

        std::wstring hostLow = hostPart;
        for (auto& c : hostLow) c = static_cast<wchar_t>(towlower(c));
        if (hostLow == L"localhost" || hostLow == L"127.0.0.1" || hostLow == L"0.0.0.0" ||
            hostLow == L"::1" || hostLow == L"[::1]" || hostLow.rfind(L"127.", 0) == 0) {
            if (outErr) *outErr = L"Localhost endpoints are not supported; enter a cloud HTTPS provider URL.";
            return false;
        }

        while (!pathPart.empty() && pathPart.back() == L'/') pathPart.pop_back();

        // Gracefully strip accidentally pasted endpoint suffixes so both base URLs and full URLs work
        std::wstring pathLow = pathPart;
        for (auto& c : pathLow) c = static_cast<wchar_t>(towlower(c));
        static const wchar_t* kTrailingSuffixes[] = { L"/chat/completions", L"/models" };
        for (const wchar_t* suf : kTrailingSuffixes) {
            size_t slen = wcslen(suf);
            if (pathLow.size() >= slen && pathLow.compare(pathLow.size() - slen, slen, suf) == 0) {
                pathPart.erase(pathPart.size() - slen);
                while (!pathPart.empty() && pathPart.back() == L'/') pathPart.pop_back();
                break;
            }
        }

        out.host = hostPart;
        out.base_path = pathPart;
        return true;
    }

    inline std::wstring joinPath(const std::wstring& basePath, const std::wstring& suffix) {
        std::wstring b = basePath;
        while (!b.empty() && b.back() == L'/') b.pop_back();
        if (suffix.empty()) return b.empty() ? L"/" : b;
        if (suffix.front() == L'/') return b + suffix;
        return b + L"/" + suffix;
    }

    inline std::wstring describeWinHttpError(DWORD err, const wchar_t* stage) {
        if (err == 12007) return L"DNS failed (12007) - cannot resolve API host.";
        if (err == 12002) return L"Connection timed out (12002) at " + std::wstring(stage) + L".";
        if (err == 12029) return L"Cannot connect (12029) - check firewall, VPN, or internet.";
        if (err == 12175) return L"TLS/SSL error (12175) - check system date/time or VPN.";
        return L"Network error " + std::to_wstring(err) + L" at " + std::wstring(stage) + L".";
    }

    namespace detail {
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
            std::atomic<int> preferredMode_{ 0 };

            HINTERNET getSessionLocked(int mode) {
                if (sessions_[mode]) return sessions_[mode];

                const DWORD accessType = (mode == 0)
                    ? WINHTTP_ACCESS_TYPE_NO_PROXY
                    : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY;

                HINTERNET hSession = WinHttpOpen(L"QuickPalette/1.0", accessType,
                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
                if (!hSession) return nullptr;

                BOOL fastFallback = TRUE;
                WinHttpSetOption(hSession, kOptionIpv6FastFallback, &fastFallback, sizeof(fastFallback));

                DWORD secProtocols = kTls12 | kTls13;
                if (!WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &secProtocols, sizeof(secProtocols))) {
                    secProtocols = kTls12;
                    WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &secProtocols, sizeof(secProtocols));
                }

                enableFastestHttpProtocol(hSession);

                DWORD maxConns = 6;
                WinHttpSetOption(hSession, WINHTTP_OPTION_MAX_CONNS_PER_SERVER, &maxConns, sizeof(maxConns));

                DWORD keepAliveMs = 30000;
                WinHttpSetOption(hSession, kOptionHttp2KeepAlive, &keepAliveMs, sizeof(keepAliveMs));

                sessions_[mode] = hSession;
                return hSession;
            }

        public:
            static SessionPool& instance() {
                static SessionPool* inst = new SessionPool();
                return *inst;
            }

            int preferredMode() const { return preferredMode_.load(std::memory_order_relaxed); }
            void setPreferredMode(int mode) { preferredMode_.store(mode, std::memory_order_relaxed); }

            HINTERNET getConnect(int mode, const std::wstring& host, DWORD& outErr, const wchar_t*& outStage) {
                std::lock_guard<std::mutex> lock(mtx_);
                HINTERNET hSession = getSessionLocked(mode);
                if (!hSession) {
                    outErr = GetLastError();
                    outStage = L"Open";
                    return nullptr;
                }
                auto& map = connects_[mode];
                auto it = map.find(host);
                if (it != map.end() && it->second) {
                    return it->second;
                }
                HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
                if (!hConnect) {
                    outErr = GetLastError();
                    outStage = L"Connect";
                    return nullptr;
                }
                map[host] = hConnect;
                return hConnect;
            }
        };

        inline int queryRetryAfterSeconds(HINTERNET hRequest) {
            DWORD retrySec = 0;
            DWORD sz = sizeof(retrySec);
            if (WinHttpQueryHeaders(hRequest,
                    WINHTTP_QUERY_RETRY_AFTER | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX, &retrySec, &sz, WINHTTP_NO_HEADER_INDEX) && retrySec > 0) {
                return static_cast<int>(retrySec);
            }
            return 0;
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
                                         const std::atomic<bool>* cancelFlag = nullptr) {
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
            const int attemptModes[3] = { pref, pref, other };

            DWORD lastErr = 0;
            const wchar_t* stage = L"Open";

            for (int attempt = 0; attempt < 3; ++attempt) {
                if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
                    outErr = L"Request cancelled.";
                    return false;
                }

                if (attempt == 1 && lastErr != 12030 && lastErr != 12152) {
                    continue;
                }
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

                    if (outStatus == 429 || outStatus == 503) {
                        outRetryAfterSec = queryRetryAfterSeconds(hRequest);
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
                            if (streamCallback && outBody.size() >= 65536) break;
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
                    return true;
                }
            }

            outErr = describeWinHttpError(lastErr, stage);
            return false;
        }
    } // namespace detail

    // Per-host background DNS + TCP/QUIC + TLS 1.3 connection pre-warmer (no API key sent)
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

    inline void prewarmUrl(const std::wstring& baseUrl) {
        HttpsUrlParts parts;
        if (parseHttpsUrl(baseUrl, parts)) {
            prewarmHost(parts.host);
        }
    }

    // Buffered HTTPS request (HTTP/3 + HTTP/2, pooling, gzip, TLS 1.3)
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

    // Streaming HTTPS request for SSE with instant chunk delivery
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
                                   const std::atomic<bool>* cancelFlag = nullptr) {
        return detail::executeHttpsInternal(
            method, host, path, headersUtf8, bodyUtf8, receiveTimeoutSec,
            false, onChunk, outErrorBody, outStatus, outRetryAfterSec, outErr, cancelFlag
        );
    }

} // namespace HttpUtils
