#pragma once
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <functional>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <memory>
#include <thread>
#include <algorithm>
#include <iterator>
#include <cwctype>
#include <cstdint>

#pragma comment(lib, "winhttp.lib")

namespace HttpUtils {

    struct HttpsUrlParts {
        std::wstring host;
        std::wstring base_path;
        INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
        bool secure = true;
    };

    inline std::wstring sanitizeApiKey(const std::wstring& raw) {
        std::wstring s;
        s.reserve(raw.size());
        for (wchar_t c : raw) {
            if (c >= 0x21 && c <= 0x7E && c != L'"' && c != L'\'') {
                s.push_back(c);
            }
        }
        // Strip accidental "Bearer" prefix if pasted with auth header
        if (s.size() > 6) {
            std::wstring pfx = s.substr(0, 6);
            for (auto& ch : pfx) ch = static_cast<wchar_t>(towlower(ch));
            if (pfx == L"bearer") {
                s.erase(0, 6);
                while (!s.empty() && (s.front() == L':' || s.front() == L' ')) s.erase(0, 1);
            }
        }
        return s;
    }

    inline bool parseHttpsUrl(const std::wstring& url, HttpsUrlParts& out) {
        out = HttpsUrlParts{};
        std::wstring u = url;
        while (!u.empty() && iswspace(u.front())) u.erase(0, 1);
        while (!u.empty() && iswspace(u.back())) u.pop_back();
        if (u.empty()) return false;
        if (u.find(L"://") == std::wstring::npos) {
            u = L"https://" + u;
        }

        URL_COMPONENTSW uc{};
        uc.dwStructSize = sizeof(uc);
        wchar_t hostBuf[512]{};
        wchar_t pathBuf[2048]{};
        uc.lpszHostName = hostBuf;
        uc.dwHostNameLength = static_cast<DWORD>(std::size(hostBuf));
        uc.lpszUrlPath = pathBuf;
        uc.dwUrlPathLength = static_cast<DWORD>(std::size(pathBuf));

        if (!WinHttpCrackUrl(u.c_str(), static_cast<DWORD>(u.size()), 0, &uc)) {
            return false;
        }
        out.host.assign(uc.lpszHostName, uc.dwHostNameLength);
        out.base_path.assign(uc.lpszUrlPath, uc.dwUrlPathLength);
        out.secure = (uc.nScheme == INTERNET_SCHEME_HTTPS);
        out.port = uc.nPort ? uc.nPort : (out.secure ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT);
        while (!out.base_path.empty() && out.base_path.back() == L'/') {
            out.base_path.pop_back();
        }
        return !out.host.empty();
    }

    inline std::wstring joinPath(const std::wstring& base, const std::wstring& suffix) {
        std::wstring b = base;
        while (!b.empty() && b.back() == L'/') b.pop_back();
        std::wstring s = suffix;
        if (!s.empty() && s.front() != L'/') s.insert(s.begin(), L'/');
        std::wstring res = b + s;
        return res.empty() ? L"/" : res;
    }

    inline std::wstring utf8ToWide(const std::string& s) {
        if (s.empty()) return {};
        int sz = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
        if (sz <= 0) return {};
        std::wstring out(static_cast<size_t>(sz), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), sz);
        return out;
    }

    inline std::wstring formatWinHttpError(const wchar_t* step, DWORD err, const std::wstring& host = L"") {
        std::wstring hostTag = host.empty() ? L"" : (L" [" + host + L"]");
        if (err == ERROR_WINHTTP_TIMEOUT) {
            return std::wstring(L"Request timed out at ") + step + hostTag + L" (WinHTTP 12002)";
        }
        if (err == ERROR_WINHTTP_NAME_NOT_RESOLVED) {
            return std::wstring(L"Could not resolve ") + (host.empty() ? L"server" : host) + L" - check internet connection (12007)";
        }
        if (err == ERROR_WINHTTP_CANNOT_CONNECT) {
            return std::wstring(L"Unable to connect to ") + (host.empty() ? L"server" : host) + L" (12029)";
        }
        if (err == ERROR_WINHTTP_SECURE_FAILURE) {
            return std::wstring(L"TLS/SSL handshake failed") + hostTag + L" (12175)";
        }
        if (err == ERROR_WINHTTP_CONNECTION_ERROR) {
            return std::wstring(L"Connection dropped by server") + hostTag + L" (12030)";
        }
        return std::wstring(step) + hostTag + L" failed (WinHTTP " + std::to_wstring(err) + L")";
    }

    inline bool hasExplicitSystemProxy() {
        WINHTTP_CURRENT_USER_IE_PROXY_CONFIG ie{};
        bool hasProxy = false;
        if (WinHttpGetIEProxyConfigForCurrentUser(&ie)) {
            if ((ie.lpszProxy && ie.lpszProxy[0] != L'\0') ||
                (ie.lpszAutoConfigUrl && ie.lpszAutoConfigUrl[0] != L'\0')) {
                hasProxy = true;
            }
            if (ie.lpszAutoConfigUrl) GlobalFree(ie.lpszAutoConfigUrl);
            if (ie.lpszProxy) GlobalFree(ie.lpszProxy);
            if (ie.lpszProxyBypass) GlobalFree(ie.lpszProxyBypass);
        }
        return hasProxy;
    }

    inline std::wstring hostKeyLower(const std::wstring& host) {
        std::wstring k = host;
        for (auto& c : k) c = static_cast<wchar_t>(towlower(c));
        return k;
    }


    namespace Detail {
        inline std::mutex& tls12HostsMtx() {
            static std::mutex m;
            return m;
        }
        inline std::unordered_set<std::wstring>& tls12HostsSet() {
            static std::unordered_set<std::wstring> s;
            return s;
        }
        inline bool isHostTls12Only(const std::wstring& host) {
            std::lock_guard<std::mutex> lk(tls12HostsMtx());
            return tls12HostsSet().count(hostKeyLower(host)) > 0;
        }
        inline void markHostTls12Only(const std::wstring& host) {
            std::lock_guard<std::mutex> lk(tls12HostsMtx());
            tls12HostsSet().insert(hostKeyLower(host));
        }

        inline HINTERNET createSessionInternal(bool tls12Only) {
            // Avoid Windows WPAD auto-proxy discovery hangs (12002) when no explicit proxy/PAC is configured.
            DWORD accessType = hasExplicitSystemProxy()
                ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
                : WINHTTP_ACCESS_TYPE_NO_PROXY;

            // Standard desktop UA prevents Cloudflare bare-client WAF 403/1010 or tarpit delays on api.groq.com.
            const wchar_t* ua = L"QuickPalette/2.0 (Windows NT 10.0; Win64; x64)";
            HINTERNET s = WinHttpOpen(ua, accessType, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
            if (!s) {
                s = WinHttpOpen(ua, WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
            }
            if (!s) return nullptr;

            DWORD tlsFlags = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
            if (!tls12Only) {
                tlsFlags |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
                if (!WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &tlsFlags, sizeof(tlsFlags))) {
                    tlsFlags = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
                    WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &tlsFlags, sizeof(tlsFlags));
                }
            } else {
                WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &tlsFlags, sizeof(tlsFlags));
            }
#else
            (void)tls12Only;
            WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &tlsFlags, sizeof(tlsFlags));
#endif
            // Keep HTTP/1.1 Keep-Alive connection pool enabled (synchronous WinHTTP HTTP/2 stalls SSE).
            DWORD maxConns = 12;
            WinHttpSetOption(s, WINHTTP_OPTION_MAX_CONNS_PER_SERVER, &maxConns, sizeof(maxConns));
            return s;
        }
    } // namespace Detail

    inline HINTERNET getSharedSession(bool tls12Only = false) {
        static std::mutex s_mtx;
        static HINTERNET s_default = nullptr;
        static HINTERNET s_tls12 = nullptr;
        std::lock_guard<std::mutex> lock(s_mtx);
        if (tls12Only) {
            if (!s_tls12) s_tls12 = Detail::createSessionInternal(true);
            return s_tls12;
        }
        if (!s_default) s_default = Detail::createSessionInternal(false);
        return s_default;
    }

    inline void applyHeaders(HINTERNET hReq, const std::vector<std::string>& headers) {
        if (headers.empty()) return;
        std::wstring block;
        for (const auto& h : headers) {
            if (h.empty()) continue;
            block += utf8ToWide(h);
            block += L"\r\n";
        }
        if (!block.empty()) {
            WinHttpAddRequestHeaders(hReq, block.c_str(), static_cast<DWORD>(block.size()),
                WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
        }
    }

    inline int parseRetryAfterSeconds(HINTERNET hReq) {
        wchar_t buf[64]{};
        DWORD sz = sizeof(buf);
        if (!WinHttpQueryHeaders(hReq, WINHTTP_QUERY_RETRY_AFTER, WINHTTP_HEADER_NAME_BY_INDEX, buf, &sz, WINHTTP_NO_HEADER_INDEX)) {
            return 0;
        }
        int secs = _wtoi(buf);
        return (secs > 0 && secs <= 3600) ? secs : 0;
    }

    inline void prewarmUrl(const std::wstring&) {}

    namespace Detail {
        inline bool httpsRequestOnce(const std::wstring& method,
                                     const std::wstring& host,
                                     const std::wstring& path,
                                     const std::vector<std::string>& headers,
                                     const std::string& body,
                                     int timeoutSec,
                                     bool forceFreshConn,
                                     bool forceTls12,
                                     std::string& outBody,
                                     DWORD& outStatus,
                                     DWORD& outWinHttpErr,
                                     bool& outFailedBeforeRecv,
                                     std::wstring& outErr,
                                     INTERNET_PORT port,
                                     bool secure) {
            outBody.clear();
            outStatus = 0;
            outWinHttpErr = 0;
            outFailedBeforeRecv = false;
            outErr.clear();

            HINTERNET hSess = getSharedSession(forceTls12);
            if (!hSess) {
                outWinHttpErr = GetLastError();
                outFailedBeforeRecv = true;
                outErr = formatWinHttpError(L"WinHttpOpen", outWinHttpErr, host);
                return false;
            }

            HINTERNET hConn = WinHttpConnect(hSess, host.c_str(), port, 0);
            if (!hConn) {
                outWinHttpErr = GetLastError();
                outFailedBeforeRecv = true;
                outErr = formatWinHttpError(L"WinHttpConnect", outWinHttpErr, host);
                return false;
            }

            DWORD reqFlags = secure ? WINHTTP_FLAG_SECURE : 0;
            HINTERNET hReq = WinHttpOpenRequest(
                hConn, method.c_str(), path.c_str(), nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, reqFlags
            );
            if (!hReq) {
                outWinHttpErr = GetLastError();
                outFailedBeforeRecv = true;
                outErr = formatWinHttpError(L"WinHttpOpenRequest", outWinHttpErr, host);
                WinHttpCloseHandle(hConn);
                return false;
            }

            if (forceFreshConn) {
                DWORD disableKeepAlive = WINHTTP_DISABLE_KEEP_ALIVE;
                WinHttpSetOption(hReq, WINHTTP_OPTION_DISABLE_FEATURE, &disableKeepAlive, sizeof(disableKeepAlive));
            } else {
                WinHttpAddRequestHeaders(hReq, L"Connection: keep-alive\r\n", static_cast<DWORD>(-1L),
                    WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
            }

            int recvMs = (std::max)(5, timeoutSec) * 1000;
            int sendMs = (std::max)(12000, recvMs);
            WinHttpSetTimeouts(hReq, 4500, 4500, sendMs, recvMs);

#ifdef WINHTTP_OPTION_DECOMPRESSION
            DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
            WinHttpSetOption(hReq, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));
#endif

            applyHeaders(hReq, headers);

            LPVOID bodyPtr = body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data());
            DWORD bodyLen = static_cast<DWORD>(body.size());

            if (!WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, bodyPtr, bodyLen, bodyLen, 0)) {
                outWinHttpErr = GetLastError();
                outFailedBeforeRecv = true;
                outErr = formatWinHttpError(L"WinHttpSendRequest", outWinHttpErr, host);
                WinHttpCloseHandle(hReq);
                WinHttpCloseHandle(hConn);
                return false;
            }

            if (!WinHttpReceiveResponse(hReq, nullptr)) {
                outWinHttpErr = GetLastError();
                outFailedBeforeRecv = true;
                outErr = formatWinHttpError(L"WinHttpReceiveResponse", outWinHttpErr, host);
                WinHttpCloseHandle(hReq);
                WinHttpCloseHandle(hConn);
                return false;
            }

            DWORD statusSize = sizeof(outStatus);
            WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &statusSize, WINHTTP_NO_HEADER_INDEX);

            constexpr size_t kMaxResponseBytes = 12u * 1024u * 1024u;
            char buf[16384];
            while (outBody.size() < kMaxResponseBytes) {
                DWORD read = 0;
                if (!WinHttpReadData(hReq, buf, sizeof(buf), &read)) {
                    DWORD e = GetLastError();
                    if (outBody.empty()) {
                        outWinHttpErr = e;
                        outErr = formatWinHttpError(L"WinHttpReadData", e, host);
                        WinHttpCloseHandle(hReq);
                        WinHttpCloseHandle(hConn);
                        return false;
                    }
                    break;
                }
                if (read == 0) break;
                outBody.append(buf, read);
            }

            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            return true;
        }
    } // namespace Detail

    inline bool httpsRequest(const std::wstring& method,
                             const std::wstring& host,
                             const std::wstring& path,
                             const std::vector<std::string>& headers,
                             const std::string& body,
                             int timeoutSec,
                             std::string& outBody,
                             DWORD& outStatus,
                             std::wstring& outErr,
                             INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT,
                             bool secure = true) {
        bool useTls12 = Detail::isHostTls12Only(host);
        DWORD whErr = 0;
        bool failedBeforeRecv = false;
        if (Detail::httpsRequestOnce(method, host, path, headers, body, timeoutSec,
                false, useTls12, outBody, outStatus, whErr, failedBeforeRecv, outErr, port, secure)) {
            return true;
        }
        if (failedBeforeRecv &&
            (whErr == ERROR_WINHTTP_CONNECTION_ERROR || whErr == ERROR_WINHTTP_TIMEOUT || whErr == ERROR_WINHTTP_SECURE_FAILURE)) {
            bool retryTls12 = useTls12 || (whErr == ERROR_WINHTTP_SECURE_FAILURE) || (whErr == ERROR_WINHTTP_TIMEOUT);
            if (Detail::httpsRequestOnce(method, host, path, headers, body, timeoutSec,
                    true, retryTls12, outBody, outStatus, whErr, failedBeforeRecv, outErr, port, secure)) {
                if (retryTls12 && !useTls12) Detail::markHostTls12Only(host);
                return true;
            }
        }
        return false;
    }

    // Lightweight async HTTP/1.1 Keep-Alive TLS prewarm using the real authenticated /models path (throttled 25s/host).
    inline void prewarmProvider(const std::wstring& host, const std::wstring& modelsPath, const std::wstring& rawApiKey) {
        std::wstring key = sanitizeApiKey(rawApiKey);
        if (host.empty() || modelsPath.empty() || key.empty()) return;

        {
            static std::mutex s_mtx;
            static std::unordered_map<std::wstring, ULONGLONG> s_lastTick;
            std::wstring hk = hostKeyLower(host);
            ULONGLONG now = GetTickCount64();
            std::lock_guard<std::mutex> lk(s_mtx);
            auto it = s_lastTick.find(hk);
            if (it != s_lastTick.end() && (now - it->second) < 45000ULL) return;
            s_lastTick[hk] = now;
        }

        std::string keyUtf8;
        int sz = WideCharToMultiByte(CP_UTF8, 0, key.c_str(), static_cast<int>(key.size()), nullptr, 0, nullptr, nullptr);
        if (sz > 0) {
            keyUtf8.resize(static_cast<size_t>(sz));
            WideCharToMultiByte(CP_UTF8, 0, key.c_str(), static_cast<int>(key.size()), keyUtf8.data(), sz, nullptr, nullptr);
        }

        std::thread([host, modelsPath, keyUtf8]() {
            std::string body;
            DWORD status = 0;
            std::wstring err;
            std::vector<std::string> hdrs = { "Authorization: Bearer " + keyUtf8 };
            httpsRequest(L"GET", host, modelsPath, hdrs, "", 5, body, status, err);
        }).detach();
    }

    namespace Detail {
        enum class StreamPhase : uint8_t {
            Connecting = 0,     // DNS + TCP + TLS + HTTP POST upload (separate from server Text Wait)
            WaitingHeaders,     // Server received POST -> exact firstByteTimeoutSec clock ticks HERE
            WaitingFirstChunk,  // HTTP 200 OK headers arrived -> grace window for first SSE data: frame
            Streaming           // First data byte received -> full streamRecvMs
        };

        struct StreamWatchState {
            std::mutex mtx;
            std::condition_variable cv;
            HINTERNET req = nullptr;
            StreamPhase phase = StreamStreamPhase::Connecting;
            std::chrono::steady_clock::time_point deadline;
            bool finished = false;
            bool timed_out = false;
            StreamPhase timeout_phase = StreamStreamPhase::Connecting;
            bool cancelled = false;
        };

        inline bool httpsStreamRequestOnce(const std::wstring& method,
                                           const std::wstring& host,
                                           const std::wstring& path,
                                           const std::vector<std::string>& headers,
                                           const std::string& body,
                                           int timeoutSec,
                                           int firstByteTimeoutSec,
                                           bool forceFreshConn,
                                           bool forceTls12,
                                           const std::function<bool(const char*, size_t)>& onChunk,
                                           std::string& outErrorBody,
                                           DWORD& outStatus,
                                           int& outRetryAfterSec,
                                           DWORD& outWinHttpErr,
                                           bool& outFailedBeforeSend,
                                           bool& outReceivedHeaders,
                                           std::wstring& outErr,
                                           const std::atomic<bool>* cancelFlag,
                                           INTERNET_PORT port,
                                           bool secure) {
            outErrorBody.clear();
            outStatus = 0;
            outRetryAfterSec = 0;
            outWinHttpErr = 0;
            outFailedBeforeSend = false;
            outReceivedHeaders = false;
            outErr.clear();

            auto isCancelled = [&]() -> bool {
                return cancelFlag && cancelFlag->load(std::memory_order_relaxed);
            };
            if (isCancelled()) return false;

            HINTERNET hSess = getSharedSession(forceTls12);
            if (!hSess) {
                outWinHttpErr = GetLastError();
                outFailedBeforeSend = true;
                outErr = formatWinHttpError(L"WinHttpOpen", outWinHttpErr, host);
                return false;
            }

            HINTERNET hConn = WinHttpConnect(hSess, host.c_str(), port, 0);
            if (!hConn) {
                outWinHttpErr = GetLastError();
                outFailedBeforeSend = true;
                outErr = formatWinHttpError(L"WinHttpConnect", outWinHttpErr, host);
                return false;
            }

            DWORD reqFlags = secure ? WINHTTP_FLAG_SECURE : 0;
            HINTERNET hReq = WinHttpOpenRequest(
                hConn, method.c_str(), path.c_str(), nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, reqFlags
            );
            if (!hReq) {
                outWinHttpErr = GetLastError();
                outFailedBeforeSend = true;
                outErr = formatWinHttpError(L"WinHttpOpenRequest", outWinHttpErr, host);
                WinHttpCloseHandle(hConn);
                return false;
            }

            // Reuse HTTP/1.1 Keep-Alive sockets by default; only force a fresh socket on stale-connection retry.
            if (forceFreshConn) {
                DWORD disableKeepAlive = WINHTTP_DISABLE_KEEP_ALIVE;
                WinHttpSetOption(hReq, WINHTTP_OPTION_DISABLE_FEATURE, &disableKeepAlive, sizeof(disableKeepAlive));
            } else {
                WinHttpAddRequestHeaders(hReq, L"Connection: keep-alive\r\n", static_cast<DWORD>(-1L),
                    WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
            }

            const int streamRecvMs = (std::max)(15, timeoutSec) * 1000;
            const bool useFirstByteWatch = (firstByteTimeoutSec > 0);
            const int firstMs = useFirstByteWatch ? ((std::max)(1, firstByteTimeoutSec) * 1000) : streamRecvMs;
            const bool isLargeBody = (body.size() > 32768u);
            // Phase 1 (DNS/TCP/TLS/Upload): fast 4.5s cap on text so stalled TLS 1.3 immediately triggers TLS 1.2 recovery!
            const int connectCapMs = isLargeBody ? 10000 : 4500;
            const int sendCapMs = isLargeBody ? 15000 : 8000;
            // Once HTTP 200 OK SSE headers arrive, grant grace for the first data: chunk without killing live streams.
            const int firstChunkGraceMs = useFirstByteWatch ? (std::max)(firstMs * 2, 10000) : streamRecvMs;

            WinHttpSetTimeouts(hReq, connectCapMs, connectCapMs, sendCapMs, firstMs);

            // Request identity encoding so Cloudflare (Groq) & GFE (Gemini) flush SSE events immediately without gzip buffering
            std::vector<std::string> streamHeaders = headers;
            bool hasAcceptEnc = false;
            for (const auto& hdr : streamHeaders) {
                if (hdr.size() >= 15 && _strnicmp(hdr.c_str(), "Accept-Encoding", 15) == 0) {
                    hasAcceptEnc = true;
                    break;
                }
            }
            if (!hasAcceptEnc) {
                streamHeaders.push_back("Accept-Encoding: identity");
            }
            applyHeaders(hReq, streamHeaders);

            auto ws = std::make_shared<StreamWatchState>();
            ws->req = hReq;
            ws->deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(sendCapMs);

            std::thread watchdog;
            if (useFirstByteWatch) {
                watchdog = std::thread([ws, useFirstByteWatch, cancelFlag]() {
                    std::unique_lock<std::mutex> lk(ws->mtx);
                    while (!ws->finished) {
                        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
                            ws->cancelled = true;
                            HINTERNET toClose = ws->req;
                            ws->req = nullptr;
                            lk.unlock();
                            if (toClose) WinHttpCloseHandle(toClose);
                            return;
                        }
                        if (useFirstByteWatch && ws->phase != StreamPhase::Streaming &&
                            std::chrono::steady_clock::now() >= ws->deadline) {
                            ws->timed_out = true;
                            ws->timeout_phase = ws->phase;
                            HINTERNET toClose = ws->req;
                            ws->req = nullptr;
                            lk.unlock();
                            if (toClose) WinHttpCloseHandle(toClose);
                            return;
                        }
                        if (ws->phase == StreamPhase::Streaming && !cancelFlag) {
                            return;
                        }
                        ws->cv.wait_for(lk, std::chrono::milliseconds(30), [&]() { return ws->finished; });
                    }
                });
            }

            auto cleanup = [&]() {
                HINTERNET toClose = nullptr;
                {
                    std::lock_guard<std::mutex> lk(ws->mtx);
                    ws->finished = true;
                    toClose = ws->req;
                    ws->req = nullptr;
                }
                ws->cv.notify_all();
                if (watchdog.joinable()) watchdog.join();
                if (toClose) WinHttpCloseHandle(toClose);
                WinHttpCloseHandle(hConn);
            };

            auto transitionPhase = [&](StreamPhase p, int nextTimeoutMs) {
                std::lock_guard<std::mutex> lk(ws->mtx);
                if (ws->finished || ws->cancelled || ws->timed_out) return;
                ws->phase = p;
                if (useFirstByteWatch && p != StreamPhase::Streaming) {
                    ws->deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(nextTimeoutMs);
                }
                if (ws->req) {
                    DWORD optMs = static_cast<DWORD>(nextTimeoutMs);
                    WinHttpSetOption(ws->req, WINHTTP_OPTION_RECEIVE_TIMEOUT, &optMs, sizeof(optMs));
                }
            };

            auto finalizeFail = [&](const wchar_t* step, DWORD err, bool beforeSend) -> bool {
                cleanup();
                if (ws->cancelled || isCancelled()) {
                    outErr.clear();
                    return false;
                }
                if (ws->timed_out) {
                    outWinHttpErr = ERROR_WINHTTP_TIMEOUT;
                    if (ws->timeout_phase == StreamPhase::Connecting) {
                        outFailedBeforeSend = true;
                        outErr = formatWinHttpError(L"Connect/TLS", ERROR_WINHTTP_TIMEOUT, host);
                    } else if (ws->timeout_phase == StreamPhase::WaitingFirstChunk) {
                        outErr = formatWinHttpError(L"FirstChunk", ERROR_WINHTTP_TIMEOUT, host);
                    } else {
                        outErr = formatWinHttpError(L"FirstResponse", ERROR_WINHTTP_TIMEOUT, host);
                    }
                    return false;
                }
                outWinHttpErr = err;
                outFailedBeforeSend = beforeSend;
                outErr = formatWinHttpError(step, err, host);
                return false;
            };

            LPVOID bodyPtr = body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data());
            DWORD bodyLen = static_cast<DWORD>(body.size());

            // Phase 1: DNS + TCP + TLS + Upload POST body
            if (!WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, bodyPtr, bodyLen, bodyLen, 0)) {
                return finalizeFail(L"WinHttpSendRequest", GetLastError(), true);
            }
            if (isCancelled() || ws->timed_out) {
                return finalizeFail(L"WinHttpSendRequest", ERROR_WINHTTP_TIMEOUT, true);
            }

            // Phase 2: Request is now on the wire -> start the exact user-configured firstByteTimeoutSec clock!
            transitionPhase(StreamPhase::WaitingHeaders, firstMs);

            if (!WinHttpReceiveResponse(hReq, nullptr)) {
                return finalizeFail(L"WinHttpReceiveResponse", GetLastError(), false);
            }
            outReceivedHeaders = true;

            DWORD statusSize = sizeof(outStatus);
            WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &statusSize, WINHTTP_NO_HEADER_INDEX);
            outRetryAfterSec = parseRetryAfterSeconds(hReq);

            if (outStatus != 200) {
                transitionPhase(StreamPhase::Streaming, streamRecvMs);
            } else {
                // HTTP 200 OK headers arrived! Give the model grace to flush the first SSE data: frame.
                transitionPhase(StreamPhase::WaitingFirstChunk, firstChunkGraceMs);
            }

            // Phase 3: Direct WinHttpReadData returns immediately when chunked SSE bytes arrive (avoids QueryDataAvailable stalls).
            char buf[8192];
            bool receivedAny = false;
            while (!isCancelled()) {
                DWORD read = 0;
                if (!WinHttpReadData(hReq, buf, sizeof(buf), &read)) {
                    DWORD e = GetLastError();
                    if (!receivedAny && outStatus == 200) {
                        return finalizeFail(L"WinHttpReadData", e, false);
                    }
                    break;
                }
                if (read == 0) break;

                if (!receivedAny) {
                    receivedAny = true;
                    transitionPhase(StreamPhase::Streaming, streamRecvMs);
                }

                if (outStatus != 200) {
                    if (outErrorBody.size() < 65536) {
                        outErrorBody.append(buf, read);
                    }
                } else if (onChunk) {
                    if (!onChunk(buf, read)) break;
                }
            }

            cleanup();
            return !isCancelled() && !ws->cancelled && !(ws->timed_out && !receivedAny);
        }
    } // namespace Detail

    inline bool httpsStreamRequest(const std::wstring& method,
                                   const std::wstring& host,
                                   const std::wstring& path,
                                   const std::vector<std::string>& headers,
                                   const std::string& body,
                                   int timeoutSec,
                                   const std::function<bool(const char*, size_t)>& onChunk,
                                   std::string& outErrorBody,
                                   DWORD& outStatus,
                                   int& outRetryAfterSec,
                                   std::wstring& outErr,
                                   const std::atomic<bool>* cancelFlag = nullptr,
                                   INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT,
                                   bool secure = true,
                                   int firstByteTimeoutSec = 0,
                                   bool* outFailedBeforeSend = nullptr) {
        auto isCancelled = [&]() -> bool {
            return cancelFlag && cancelFlag->load(std::memory_order_relaxed);
        };

        bool useTls12 = Detail::isHostTls12Only(host);
        DWORD whErr = 0;
        bool failedBeforeSend = false;
        bool receivedHeaders = false;

        if (Detail::httpsStreamRequestOnce(
                method, host, path, headers, body, timeoutSec, firstByteTimeoutSec,
                false, useTls12, onChunk, outErrorBody, outStatus, outRetryAfterSec,
                whErr, failedBeforeSend, receivedHeaders, outErr, cancelFlag, port, secure)) {
            if (outFailedBeforeSend) *outFailedBeforeSend = false;
            return true;
        }
        if (isCancelled()) {
            if (outFailedBeforeSend) *outFailedBeforeSend = failedBeforeSend;
            return false;
        }

        // Transparent 1-shot recovery for:
        //  1) Stale keep-alive socket (12030 drop before headers) -> retry on fresh socket
        //  2) TLS 1.3 handshake failure (12175) or Connect/TLS stall -> retry on TLS 1.2 session + fresh socket
        bool shouldRetryFresh = !receivedHeaders && (
            whErr == ERROR_WINHTTP_CONNECTION_ERROR ||
            whErr == ERROR_WINHTTP_SECURE_FAILURE ||
            (failedBeforeSend && whErr == ERROR_WINHTTP_TIMEOUT)
        );
        if (!isCancelled() && shouldRetryFresh) {
            bool retryTls12 = useTls12 || (whErr == ERROR_WINHTTP_SECURE_FAILURE) ||
                              (failedBeforeSend && whErr == ERROR_WINHTTP_TIMEOUT);
            if (Detail::httpsStreamRequestOnce(
                    method, host, path, headers, body, timeoutSec, firstByteTimeoutSec,
                    true, retryTls12, onChunk, outErrorBody, outStatus, outRetryAfterSec,
                    whErr, failedBeforeSend, receivedHeaders, outErr, cancelFlag, port, secure)) {
                if (retryTls12 && !useTls12) Detail::markHostTls12Only(host);
                if (outFailedBeforeSend) *outFailedBeforeSend = false;
                return true;
            }
        }

        if (outFailedBeforeSend) *outFailedBeforeSend = failedBeforeSend;
        return false;
    }

} // namespace HttpUtils
