#pragma once
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <vector>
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

    inline HINTERNET getSharedSession() {
        static std::mutex s_mtx;
        static HINTERNET s_session = nullptr;
        std::lock_guard<std::mutex> lock(s_mtx);
        if (!s_session) {
            // Avoid Windows WPAD auto-proxy discovery hangs (12002) when no explicit proxy/PAC is configured!
            DWORD accessType = hasExplicitSystemProxy()
                ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
                : WINHTTP_ACCESS_TYPE_NO_PROXY;

            s_session = WinHttpOpen(
                L"QuickPalette/2.0",
                accessType,
                WINHTTP_NO_PROXY_NAME,
                WINHTTP_NO_PROXY_BYPASS,
                0
            );
            if (!s_session) {
                s_session = WinHttpOpen(
                    L"QuickPalette/2.0",
                    WINHTTP_ACCESS_TYPE_NO_PROXY,
                    WINHTTP_NO_PROXY_NAME,
                    WINHTTP_NO_PROXY_BYPASS,
                    0
                );
            }
            if (s_session) {
                // Use TLS 1.2 + TLS 1.3 (fallback safely to TLS 1.2 if OS rejects TLS 1.3 flag)
                DWORD tlsFlags = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
                tlsFlags |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
                if (!WinHttpSetOption(s_session, WINHTTP_OPTION_SECURE_PROTOCOLS, &tlsFlags, sizeof(tlsFlags))) {
                    tlsFlags = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
                    WinHttpSetOption(s_session, WINHTTP_OPTION_SECURE_PROTOCOLS, &tlsFlags, sizeof(tlsFlags));
                }
#else
                WinHttpSetOption(s_session, WINHTTP_OPTION_SECURE_PROTOCOLS, &tlsFlags, sizeof(tlsFlags));
#endif
                // Intentionally keep HTTP/1.1 (do NOT enable WINHTTP_PROTOCOL_FLAG_HTTP2):
                // WinHTTP synchronous HTTP/2 + SSE text/event-stream stalls on Cloudflare (Groq) & Google Front End (Gemini).
                DWORD maxConns = 8;
                WinHttpSetOption(s_session, WINHTTP_OPTION_MAX_CONNS_PER_SERVER, &maxConns, sizeof(maxConns));
            }
        }
        return s_session;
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

    // No-op: avoids sending 404/405 HEAD / requests that stall/poison pooled sockets on Cloudflare & GFE
    inline void prewarmUrl(const std::wstring&) {}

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
        outBody.clear();
        outStatus = 0;
        outErr.clear();

        HINTERNET hSess = getSharedSession();
        if (!hSess) {
            outErr = formatWinHttpError(L"WinHttpOpen", GetLastError(), host);
            return false;
        }

        HINTERNET hConn = WinHttpConnect(hSess, host.c_str(), port, 0);
        if (!hConn) {
            outErr = formatWinHttpError(L"WinHttpConnect", GetLastError(), host);
            return false;
        }

        DWORD reqFlags = secure ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hReq = WinHttpOpenRequest(
            hConn, method.c_str(), path.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, reqFlags
        );
        if (!hReq) {
            outErr = formatWinHttpError(L"WinHttpOpenRequest", GetLastError(), host);
            WinHttpCloseHandle(hConn);
            return false;
        }

        // Fresh TCP/TLS connection per request prevents stale CGNAT / CDN keep-alive 12002 hangs
        DWORD disableKeepAlive = WINHTTP_DISABLE_KEEP_ALIVE;
        WinHttpSetOption(hReq, WINHTTP_OPTION_DISABLE_FEATURE, &disableKeepAlive, sizeof(disableKeepAlive));

        int recvMs = (std::max)(15, timeoutSec) * 1000;
        int sendMs = (std::max)(20000, recvMs);
        WinHttpSetTimeouts(hReq, 15000, 15000, sendMs, recvMs);

#ifdef WINHTTP_OPTION_DECOMPRESSION
        DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
        WinHttpSetOption(hReq, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));
#endif

        applyHeaders(hReq, headers);

        LPVOID bodyPtr = body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data());
        DWORD bodyLen = static_cast<DWORD>(body.size());

        BOOL ok = WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, bodyPtr, bodyLen, bodyLen, 0);
        if (!ok) {
            outErr = formatWinHttpError(L"WinHttpSendRequest", GetLastError(), host);
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            return false;
        }

        if (!WinHttpReceiveResponse(hReq, nullptr)) {
            outErr = formatWinHttpError(L"WinHttpReceiveResponse", GetLastError(), host);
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
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(hReq, &avail)) {
                DWORD e = GetLastError();
                if (outBody.empty()) {
                    outErr = formatWinHttpError(L"WinHttpQueryDataAvailable", e, host);
                    WinHttpCloseHandle(hReq);
                    WinHttpCloseHandle(hConn);
                    return false;
                }
                break;
            }
            if (avail == 0) break;
            DWORD toRead = (std::min)(avail, static_cast<DWORD>(sizeof(buf)));
            DWORD read = 0;
            if (!WinHttpReadData(hReq, buf, toRead, &read)) {
                DWORD e = GetLastError();
                if (outBody.empty()) {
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
                                   int firstByteTimeoutSec = 0) {
        outErrorBody.clear();
        outStatus = 0;
        outRetryAfterSec = 0;
        outErr.clear();

        auto isCancelled = [&]() -> bool {
            return cancelFlag && cancelFlag->load(std::memory_order_relaxed);
        };
        if (isCancelled()) return false;

        HINTERNET hSess = getSharedSession();
        if (!hSess) {
            outErr = formatWinHttpError(L"WinHttpOpen", GetLastError(), host);
            return false;
        }

        HINTERNET hConn = WinHttpConnect(hSess, host.c_str(), port, 0);
        if (!hConn) {
            outErr = formatWinHttpError(L"WinHttpConnect", GetLastError(), host);
            return false;
        }

        DWORD reqFlags = secure ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hReq = WinHttpOpenRequest(
            hConn, method.c_str(), path.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, reqFlags
        );
        if (!hReq) {
            outErr = formatWinHttpError(L"WinHttpOpenRequest", GetLastError(), host);
            WinHttpCloseHandle(hConn);
            return false;
        }

        // Fresh HTTP/1.1 connection per stream eliminates stale CGNAT / Cloudflare keep-alive 12002 stalls
        DWORD disableKeepAlive = WINHTTP_DISABLE_KEEP_ALIVE;
        WinHttpSetOption(hReq, WINHTTP_OPTION_DISABLE_FEATURE, &disableKeepAlive, sizeof(disableKeepAlive));

        const int streamRecvMs = (std::max)(15, timeoutSec) * 1000;
        const bool useFirstByteWatch = (firstByteTimeoutSec > 0);
        const int firstMs = useFirstByteWatch ? ((std::max)(1, firstByteTimeoutSec) * 1000) : streamRecvMs;

        if (useFirstByteWatch) {
            WinHttpSetTimeouts(hReq, firstMs, firstMs, (std::max)(firstMs, 4000), firstMs);
        } else {
            WinHttpSetTimeouts(hReq, 15000, 15000, (std::max)(25000, streamRecvMs), streamRecvMs);
        }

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

        // Hard wall-clock watchdog for first-byte timeout & instant Stop-button cancellation
        // (Safely cancels blocked DNS/TLS/Send/Receive calls via thread-safe WinHttpCloseHandle)
        struct WatchState {
            std::mutex mtx;
            std::condition_variable cv;
            HINTERNET req = nullptr;
            bool got_first_byte = false;
            bool finished = false;
            bool timed_out = false;
            bool cancelled = false;
        };
        auto ws = std::make_shared<WatchState>();
        ws->req = hReq;

        std::thread watchdog;
        if (useFirstByteWatch || cancelFlag) {
            watchdog = std::thread([ws, useFirstByteWatch, firstMs, cancelFlag]() {
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(firstMs);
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
                    if (useFirstByteWatch && !ws->got_first_byte && std::chrono::steady_clock::now() >= deadline) {
                        ws->timed_out = true;
                        HINTERNET toClose = ws->req;
                        ws->req = nullptr;
                        lk.unlock();
                        if (toClose) WinHttpCloseHandle(toClose);
                        return;
                    }
                    if (ws->got_first_byte && !cancelFlag) {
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

        auto markFirstByteAndExtendTimeout = [&]() {
            std::lock_guard<std::mutex> lk(ws->mtx);
            if (!ws->got_first_byte) {
                ws->got_first_byte = true;
                if (useFirstByteWatch && ws->req) {
                    DWORD extMs = static_cast<DWORD>(streamRecvMs);
                    WinHttpSetOption(ws->req, WINHTTP_OPTION_RECEIVE_TIMEOUT, &extMs, sizeof(extMs));
                }
            }
        };

        auto finalizeFail = [&](const wchar_t* step, DWORD err) -> bool {
            cleanup();
            if (ws->cancelled || isCancelled()) {
                outErr.clear();
                return false;
            }
            if (ws->timed_out) {
                outErr = formatWinHttpError(L"FirstResponse", ERROR_WINHTTP_TIMEOUT, host);
                return false;
            }
            outErr = formatWinHttpError(step, err, host);
            return false;
        };

        LPVOID bodyPtr = body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data());
        DWORD bodyLen = static_cast<DWORD>(body.size());

        if (!WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, bodyPtr, bodyLen, bodyLen, 0)) {
            return finalizeFail(L"WinHttpSendRequest", GetLastError());
        }
        if (isCancelled() || ws->timed_out) {
            return finalizeFail(L"WinHttpSendRequest", ERROR_WINHTTP_TIMEOUT);
        }

        if (!WinHttpReceiveResponse(hReq, nullptr)) {
            return finalizeFail(L"WinHttpReceiveResponse", GetLastError());
        }

        DWORD statusSize = sizeof(outStatus);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &statusSize, WINHTTP_NO_HEADER_INDEX);
        outRetryAfterSec = parseRetryAfterSeconds(hReq);

        // Non-200 HTTP errors already arrived: mark first byte so we can read the error JSON body cleanly
        if (outStatus != 200) {
            markFirstByteAndExtendTimeout();
        }

        char buf[8192];
        bool receivedAny = false;
        while (!isCancelled()) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(hReq, &avail)) {
                DWORD e = GetLastError();
                if (!receivedAny && outStatus == 200) {
                    return finalizeFail(L"WinHttpQueryDataAvailable", e);
                }
                break;
            }
            if (avail == 0) break;

            DWORD toRead = (std::min)(avail, static_cast<DWORD>(sizeof(buf)));
            DWORD read = 0;
            if (!WinHttpReadData(hReq, buf, toRead, &read)) {
                DWORD e = GetLastError();
                if (!receivedAny && outStatus == 200) {
                    return finalizeFail(L"WinHttpReadData", e);
                }
                break;
            }
            if (read == 0) break;

            if (!receivedAny) {
                receivedAny = true;
                markFirstByteAndExtendTimeout();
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

} // namespace HttpUtils
