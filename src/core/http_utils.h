#pragma once
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <vector>
#include <functional>
#include <atomic>
#include <mutex>
#include <thread>
#include <unordered_map>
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

    inline std::wstring formatWinHttpError(const wchar_t* step, DWORD err) {
        if (err == ERROR_WINHTTP_TIMEOUT) {
            return L"Request timed out (WinHTTP 12002)";
        }
        if (err == ERROR_WINHTTP_NAME_NOT_RESOLVED) {
            return L"Could not resolve api.groq.com — check internet connection (12007)";
        }
        if (err == ERROR_WINHTTP_CANNOT_CONNECT) {
            return L"Unable to connect to server (12029)";
        }
        if (err == ERROR_WINHTTP_SECURE_FAILURE) {
            return L"TLS/SSL handshake failed (12175)";
        }
        if (err == ERROR_WINHTTP_CONNECTION_ERROR) {
            return L"Connection dropped by server (12030)";
        }
        return std::wstring(step) + L" failed (WinHTTP " + std::to_wstring(err) + L")";
    }

    inline HINTERNET getSharedSession() {
        static std::mutex s_mtx;
        static HINTERNET s_session = nullptr;
        std::lock_guard<std::mutex> lock(s_mtx);
        if (!s_session) {
            s_session = WinHttpOpen(
                L"QuickPalette/2.0",
                WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                WINHTTP_NO_PROXY_NAME,
                WINHTTP_NO_PROXY_BYPASS,
                0
            );
            if (!s_session) {
                s_session = WinHttpOpen(
                    L"QuickPalette/2.0",
                    WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                    WINHTTP_NO_PROXY_NAME,
                    WINHTTP_NO_PROXY_BYPASS,
                    0
                );
            }
            if (s_session) {
                DWORD tlsFlags = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
                tlsFlags |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
                WinHttpSetOption(s_session, WINHTTP_OPTION_SECURE_PROTOCOLS, &tlsFlags, sizeof(tlsFlags));
#ifdef WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL
                DWORD http2 = WINHTTP_PROTOCOL_FLAG_HTTP2;
                WinHttpSetOption(s_session, WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL, &http2, sizeof(http2));
#endif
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

    inline void prewarmUrl(const std::wstring& url) {
        HttpsUrlParts parts;
        if (!parseHttpsUrl(url, parts)) return;

        static std::mutex s_warmMtx;
        static std::unordered_map<std::wstring, ULONGLONG> s_lastWarm;
        ULONGLONG now = GetTickCount64();
        {
            std::lock_guard<std::mutex> lock(s_warmMtx);
            auto it = s_lastWarm.find(parts.host);
            if (it != s_lastWarm.end() && (now - it->second) < 45000ULL) {
                return;
            }
            s_lastWarm[parts.host] = now;
        }

        std::thread([parts]() {
            HINTERNET hSess = getSharedSession();
            if (!hSess) return;
            HINTERNET hConn = WinHttpConnect(hSess, parts.host.c_str(), parts.port, 0);
            if (!hConn) return;
            DWORD flags = parts.secure ? WINHTTP_FLAG_SECURE : 0;
            HINTERNET hReq = WinHttpOpenRequest(hConn, L"HEAD", L"/", nullptr,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
            if (hReq) {
                WinHttpSetTimeouts(hReq, 3000, 3000, 3000, 3000);
                if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                        WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
                    WinHttpReceiveResponse(hReq, nullptr);
                }
                WinHttpCloseHandle(hReq);
            }
            WinHttpCloseHandle(hConn);
        }).detach();
    }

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
            outErr = formatWinHttpError(L"WinHttpOpen", GetLastError());
            return false;
        }

        HINTERNET hConn = WinHttpConnect(hSess, host.c_str(), port, 0);
        if (!hConn) {
            outErr = formatWinHttpError(L"WinHttpConnect", GetLastError());
            return false;
        }

        DWORD reqFlags = secure ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hReq = WinHttpOpenRequest(
            hConn, method.c_str(), path.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, reqFlags
        );
        if (!hReq) {
            outErr = formatWinHttpError(L"WinHttpOpenRequest", GetLastError());
            WinHttpCloseHandle(hConn);
            return false;
        }

        int tMs = (std::max)(3, timeoutSec) * 1000;
        WinHttpSetTimeouts(hReq, (std::min)(8000, tMs), (std::min)(10000, tMs), tMs, tMs);

#ifdef WINHTTP_OPTION_DECOMPRESSION
        DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
        WinHttpSetOption(hReq, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));
#endif

        applyHeaders(hReq, headers);

        LPVOID bodyPtr = body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data());
        DWORD bodyLen = static_cast<DWORD>(body.size());

        BOOL ok = WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, bodyPtr, bodyLen, bodyLen, 0);
        if (!ok) {
            outErr = formatWinHttpError(L"WinHttpSendRequest", GetLastError());
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            return false;
        }

        if (!WinHttpReceiveResponse(hReq, nullptr)) {
            outErr = formatWinHttpError(L"WinHttpReceiveResponse", GetLastError());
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
                    outErr = formatWinHttpError(L"WinHttpQueryDataAvailable", e);
                    WinHttpCloseHandle(hReq);
                    WinHttpCloseHandle(hConn);
                    return false;
                }
                break;
            }
            if (avail == 0) break;
            DWORD toRead = (std::min)<DWORD>(avail, static_cast<DWORD>(sizeof(buf)));
            DWORD read = 0;
            if (!WinHttpReadData(hReq, buf, toRead, &read)) {
                DWORD e = GetLastError();
                if (outBody.empty()) {
                    outErr = formatWinHttpError(L"WinHttpReadData", e);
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
                                   bool secure = true) {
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
            outErr = formatWinHttpError(L"WinHttpOpen", GetLastError());
            return false;
        }

        HINTERNET hConn = WinHttpConnect(hSess, host.c_str(), port, 0);
        if (!hConn) {
            outErr = formatWinHttpError(L"WinHttpConnect", GetLastError());
            return false;
        }

        DWORD reqFlags = secure ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hReq = WinHttpOpenRequest(
            hConn, method.c_str(), path.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, reqFlags
        );
        if (!hReq) {
            outErr = formatWinHttpError(L"WinHttpOpenRequest", GetLastError());
            WinHttpCloseHandle(hConn);
            return false;
        }

        int tMs = (std::max)(5, timeoutSec) * 1000;
        WinHttpSetTimeouts(hReq, (std::min)(8000, tMs), (std::min)(10000, tMs), tMs, tMs);

        applyHeaders(hReq, headers);

        LPVOID bodyPtr = body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data());
        DWORD bodyLen = static_cast<DWORD>(body.size());

        if (!WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, bodyPtr, bodyLen, bodyLen, 0)) {
            outErr = formatWinHttpError(L"WinHttpSendRequest", GetLastError());
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            return false;
        }
        if (isCancelled()) {
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            return false;
        }

        if (!WinHttpReceiveResponse(hReq, nullptr)) {
            outErr = formatWinHttpError(L"WinHttpReceiveResponse", GetLastError());
            WinHttpCloseHandle(hReq);
            WinHttpCloseHandle(hConn);
            return false;
        }

        DWORD statusSize = sizeof(outStatus);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &statusSize, WINHTTP_NO_HEADER_INDEX);
        outRetryAfterSec = parseRetryAfterSeconds(hReq);

        char buf[8192];
        bool receivedAny = false;
        while (!isCancelled()) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(hReq, &avail)) {
                DWORD e = GetLastError();
                if (!receivedAny && outStatus == 200) {
                    outErr = formatWinHttpError(L"WinHttpQueryDataAvailable", e);
                    WinHttpCloseHandle(hReq);
                    WinHttpCloseHandle(hConn);
                    return false;
                }
                break;
            }
            if (avail == 0) break;

            DWORD toRead = (std::min)<DWORD>(avail, static_cast<DWORD>(sizeof(buf)));
            DWORD read = 0;
            if (!WinHttpReadData(hReq, buf, toRead, &read)) {
                DWORD e = GetLastError();
                if (!receivedAny && outStatus == 200) {
                    outErr = formatWinHttpError(L"WinHttpReadData", e);
                    WinHttpCloseHandle(hReq);
                    WinHttpCloseHandle(hConn);
                    return false;
                }
                break;
            }
            if (read == 0) break;
            receivedAny = true;

            if (outStatus != 200) {
                if (outErrorBody.size() < 65536) {
                    outErrorBody.append(buf, read);
                }
            } else if (onChunk) {
                if (!onChunk(buf, read)) break;
            }
        }

        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConn);
        return !isCancelled();
    }

} // namespace HttpUtils
