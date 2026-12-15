#pragma once
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <vector>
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
        if (err == 12007) return L"DNS failed (12007) - cannot resolve generativelanguage.googleapis.com.";
        if (err == 12002) return L"Connection timed out (12002) at " + std::wstring(stage) + L".";
        if (err == 12029) return L"Cannot connect (12029) - check firewall, VPN, or internet.";
        if (err == 12175) return L"TLS/SSL error (12175) - check system date/time or VPN.";
        return L"Network error " + std::to_wstring(err) + L" at " + std::wstring(stage) + L".";
    }

    // Simple, native HTTPS request with IPv6 Fast Fallback (Happy Eyeballs)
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

        // Try direct connection first (avoids slow WPAD auto-proxy hangs), then system proxy if needed
        const DWORD accessModes[2] = { WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY };

        std::wstring winHeaders;
        for (const auto& h : headersUtf8) {
            winHeaders += AppConfig::fromUtf8(h) + L"\r\n";
        }

        outBody.clear();
        outStatus = 0;
        outErr.clear();

        DWORD lastErr = 0;
        const wchar_t* stage = L"Open";

        for (int attempt = 0; attempt < 2; ++attempt) {
            HINTERNET hSession = WinHttpOpen(L"QuickPalette/1.0", accessModes[attempt],
                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
            if (!hSession) {
                lastErr = GetLastError();
                stage = L"Open";
                continue;
            }

            // Enable Happy Eyeballs IPv4 fallback so broken IPv6 routes don't cause 12002 timeouts
            BOOL fastFallback = TRUE;
            WinHttpSetOption(hSession, kOptionIpv6FastFallback, &fastFallback, sizeof(fastFallback));

            DWORD prot = kTls12 | kTls13;
            if (!WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &prot, sizeof(prot))) {
                prot = kTls12;
                WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &prot, sizeof(prot));
            }
            WinHttpSetTimeouts(hSession, 5000, 8000, 15000, receiveTimeoutSec * 1000);

            bool ok = false;
            HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
            if (!hConnect) {
                lastErr = GetLastError();
                stage = L"Connect";
            } else {
                HINTERNET hRequest = WinHttpOpenRequest(hConnect, method.c_str(), path.c_str(),
                    nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
                if (!hRequest) {
                    lastErr = GetLastError();
                    stage = L"OpenRequest";
                } else {
                    LPVOID pBody = (method == L"POST" && !bodyUtf8.empty())
                        ? (LPVOID)bodyUtf8.data()
                        : WINHTTP_NO_REQUEST_DATA;
                    DWORD bodyLen = (method == L"POST") ? (DWORD)bodyUtf8.size() : 0;

                    if (!WinHttpSendRequest(hRequest, winHeaders.c_str(), (DWORD)-1L,
                            pBody, bodyLen, bodyLen, 0)) {
                        lastErr = GetLastError();
                        stage = L"SendRequest";
                    } else if (!WinHttpReceiveResponse(hRequest, nullptr)) {
                        lastErr = GetLastError();
                        stage = L"ReceiveResponse";
                    } else {
                        DWORD sz = sizeof(outStatus);
                        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &sz, WINHTTP_NO_HEADER_INDEX);

                        DWORD avail = 0;
                        while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                            std::string chunk(avail, '\0');
                            DWORD read = 0;
                            if (WinHttpReadData(hRequest, chunk.data(), avail, &read) && read > 0) {
                                outBody.append(chunk.data(), read);
                            }
                        }
                        ok = true;
                    }
                    WinHttpCloseHandle(hRequest);
                }
                WinHttpCloseHandle(hConnect);
            }
            WinHttpCloseHandle(hSession);
            if (ok) return true;
        }

        outErr = describeWinHttpError(lastErr, stage);
        return false;
    }

} // namespace HttpUtils
