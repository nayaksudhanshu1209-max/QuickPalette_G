#pragma once
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <vector>
#include <algorithm>
#include "config.h"

namespace HttpUtils {

    static constexpr size_t kMaxResponseBytes = 48u * 1024u * 1024u; // 48 MB cap (safe for multi-image Base64)
    static constexpr size_t kMaxRequestBytes  = 64u * 1024u * 1024u;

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

    inline std::wstring sanitizeHeaderLine(const std::string& rawUtf8) {
        std::wstring w = AppConfig::fromUtf8(rawUtf8);
        std::wstring out;
        out.reserve(w.size());
        for (wchar_t c : w) {
            if (c != L'\r' && c != L'\n' && c != L'\0') out.push_back(c);
        }
        return out;
    }

    inline std::wstring describeWinHttpError(DWORD err, const wchar_t* stage) {
        if (err == 12007) return L"DNS failed (12007) - cannot resolve API host.";
        if (err == 12002) return L"Connection timed out (12002) at " + std::wstring(stage) + L".";
        if (err == 12029) return L"Cannot connect (12029) - check firewall, VPN, or internet.";
        if (err == 12175) return L"TLS/SSL error (12175) - check system date/time or VPN.";
        if (err == ERROR_FILE_TOO_LARGE) return L"Response exceeded maximum allowed size.";
        return L"Network error " + std::to_wstring(err) + L" at " + std::wstring(stage) + L".";
    }

    // Native HTTPS request with IPv6 Fast Fallback, gzip/deflate decompression, redirect lock, and OOM guard
    inline bool httpsRequest(const std::wstring& method,
                             const std::wstring& host,
                             const std::wstring& path,
                             const std::vector<std::string>& headersUtf8,
                             const std::string& bodyUtf8,
                             int receiveTimeoutSec,
                             std::string& outBody,
                             DWORD& outStatus,
                             std::wstring& outErr) {
        static constexpr DWORD kOptionIpv6FastFallback = 140; // WINHTTP_OPTION_IPV6_FAST_FALLBACK
        static constexpr DWORD kTls12 = 0x00000800;
        static constexpr DWORD kTls13 = 0x00002000;

        outBody.clear();
        outStatus = 0;
        outErr.clear();

        if (bodyUtf8.size() > kMaxRequestBytes) {
            outErr = L"Request payload is too large.";
            return false;
        }

        // Direct connection first (avoids slow WPAD auto-proxy stalls); fallback to system proxy only on connect failures
        const DWORD accessModes[2] = { WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY };

        std::wstring winHeaders;
        for (const auto& hdr : headersUtf8) {
            std::wstring clean = sanitizeHeaderLine(hdr);
            if (!clean.empty()) {
                winHeaders += clean;
                winHeaders += L"\r\n";
            }
        }

        DWORD lastErr = 0;
        const wchar_t* stage = L"Open";
        int recvMs = std::clamp(receiveTimeoutSec, 5, 180) * 1000;

        for (int attempt = 0; attempt < 2; ++attempt) {
            outBody.clear();
            outStatus = 0;
            bool shouldTryProxyFallback = false;

            HINTERNET hSession = WinHttpOpen(L"QuickPalette/1.0", accessModes[attempt],
                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
            if (!hSession) {
                lastErr = GetLastError();
                stage = L"Open";
                continue;
            }

            BOOL fastFallback = TRUE;
            WinHttpSetOption(hSession, kOptionIpv6FastFallback, &fastFallback, sizeof(fastFallback));

            DWORD prot = kTls12 | kTls13;
            if (!WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &prot, sizeof(prot))) {
                prot = kTls12;
                WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &prot, sizeof(prot));
            }
#ifdef WINHTTP_OPTION_DECOMPRESSION
            DWORD decomp = WINHTTP_DECOMPRESSION_FLAG_ALL;
            WinHttpSetOption(hSession, WINHTTP_OPTION_DECOMPRESSION, &decomp, sizeof(decomp));
#endif
            WinHttpSetTimeouts(hSession, 5000, 8000, 15000, recvMs);

            bool ok = false;
            HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
            if (!hConnect) {
                lastErr = GetLastError();
                stage = L"Connect";
                shouldTryProxyFallback = true;
            } else {
                HINTERNET hRequest = WinHttpOpenRequest(hConnect, method.c_str(), path.c_str(),
                    nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
                if (!hRequest) {
                    lastErr = GetLastError();
                    stage = L"OpenRequest";
                } else {
                    // Never forward API keys across unexpected redirects
                    DWORD redirPolicy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
                    WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirPolicy, sizeof(redirPolicy));

                    LPCWSTR hdrPtr = winHeaders.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : winHeaders.c_str();
                    DWORD hdrLen   = winHeaders.empty() ? 0 : static_cast<DWORD>(winHeaders.size());
                    LPVOID pBody   = (method == L"POST" && !bodyUtf8.empty())
                        ? const_cast<char*>(bodyUtf8.data())
                        : WINHTTP_NO_REQUEST_DATA;
                    DWORD bodyLen  = (method == L"POST") ? static_cast<DWORD>(bodyUtf8.size()) : 0;

                    if (!WinHttpSendRequest(hRequest, hdrPtr, hdrLen, pBody, bodyLen, bodyLen, 0)) {
                        lastErr = GetLastError();
                        stage = L"SendRequest";
                        shouldTryProxyFallback = (lastErr == 12007 || lastErr == 12029 || lastErr == 12002);
                    } else if (!WinHttpReceiveResponse(hRequest, nullptr)) {
                        lastErr = GetLastError();
                        stage = L"ReceiveResponse";
                    } else {
                        DWORD sz = sizeof(outStatus);
                        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &sz, WINHTTP_NO_HEADER_INDEX);

                        bool readOk = true;
                        std::vector<char> chunkBuf;
                        for (;;) {
                            DWORD avail = 0;
                            if (!WinHttpQueryDataAvailable(hRequest, &avail)) {
                                lastErr = GetLastError();
                                stage = L"QueryData";
                                readOk = false;
                                break;
                            }
                            if (avail == 0) break;

                            DWORD toRead = std::min<DWORD>(avail, 64u * 1024u);
                            if (chunkBuf.size() < toRead) chunkBuf.resize(toRead);

                            DWORD bytesRead = 0;
                            if (!WinHttpReadData(hRequest, chunkBuf.data(), toRead, &bytesRead)) {
                                lastErr = GetLastError();
                                stage = L"ReadData";
                                readOk = false;
                                break;
                            }
                            if (bytesRead == 0) break;

                            if (outBody.size() + bytesRead > kMaxResponseBytes) {
                                lastErr = ERROR_FILE_TOO_LARGE;
                                stage = L"ReadData";
                                readOk = false;
                                break;
                            }
                            outBody.append(chunkBuf.data(), bytesRead);
                        }
                        ok = readOk;
                    }
                    WinHttpCloseHandle(hRequest);
                }
                WinHttpCloseHandle(hConnect);
            }
            WinHttpCloseHandle(hSession);
            if (ok) return true;
            if (!shouldTryProxyFallback) break;
        }

        outBody.clear();
        outErr = describeWinHttpError(lastErr, stage);
        return false;
    }

} // namespace HttpUtils
