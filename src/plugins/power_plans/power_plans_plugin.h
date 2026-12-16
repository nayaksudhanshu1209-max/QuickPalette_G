#pragma once
#include <windows.h>
#include <shellapi.h>
#include <vector>
#include <string>
#include <algorithm>
#include "../../core/plugin_api.h"

class PowerPlansPlugin : public IPlugin {
    struct PlanDef {
        std::wstring id;
        std::wstring title;
        std::wstring guid_str;
        GUID guid;
        COLORREF accent;
        bool allow_create_once;
    };

    struct ExistingScheme {
        GUID guid{};
        std::wstring name;
    };

    static GUID makeGuid(DWORD d1, WORD d2, WORD d3,
                         BYTE b0, BYTE b1, BYTE b2, BYTE b3, BYTE b4, BYTE b5, BYTE b6, BYTE b7) {
        return GUID{ d1, d2, d3, { b0, b1, b2, b3, b4, b5, b6, b7 } };
    }

    static bool guidsEqual(const GUID& a, const GUID& b) {
        return memcmp(&a, &b, sizeof(GUID)) == 0;
    }

    std::vector<PlanDef> plans_ = {
        { L"pwr:saver",    L"Power Saver",          L"a1841308-3541-4fab-bc81-f71556f20b4a",
          makeGuid(0xa1841308, 0x3541, 0x4fab, 0xbc, 0x81, 0xf7, 0x15, 0x56, 0xf2, 0x0b, 0x4a), RGB(52, 211, 153),  false },
        { L"pwr:balanced", L"Balanced",             L"381b4222-f694-41f0-9685-ff5bb260df2e",
          makeGuid(0x381b4222, 0xf694, 0x41f0, 0x96, 0x85, 0xff, 0x5b, 0xb2, 0x60, 0xdf, 0x2e), RGB(56, 189, 248),  false },
        { L"pwr:high",     L"High Performance",     L"8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c",
          makeGuid(0x8c5e7fda, 0xe8bf, 0x4a96, 0x9a, 0x85, 0xa6, 0xe2, 0x3a, 0x8c, 0x63, 0x5c), RGB(251, 191, 36),  false },
        { L"pwr:ultimate", L"Ultimate Performance", L"e9a42b02-d5df-448d-aa00-03f14749eb61",
          makeGuid(0xe9a42b02, 0xd5df, 0x448d, 0xaa, 0x00, 0x03, 0xf1, 0x47, 0x49, 0xeb, 0x61), RGB(248, 113, 113), true  }
    };

    // Dynamic powrprof.dll bindings (zero extra link dependencies)
    using FnPowerEnumerate = DWORD(WINAPI*)(HKEY, const GUID*, const GUID*, ULONG, ULONG, UCHAR*, DWORD*);
    using FnPowerReadFriendlyName = DWORD(WINAPI*)(HKEY, const GUID*, const GUID*, const GUID*, UCHAR*, DWORD*);
    using FnPowerGetActiveScheme = DWORD(WINAPI*)(HKEY, GUID**);
    using FnPowerSetActiveScheme = DWORD(WINAPI*)(HKEY, const GUID*);

    static HMODULE getPowrProf() {
        static HMODULE mod = LoadLibraryW(L"powrprof.dll");
        return mod;
    }

    static std::vector<ExistingScheme> listExistingSchemes() {
        std::vector<ExistingScheme> out;
        HMODULE mod = getPowrProf();
        if (!mod) return out;

        auto pEnum = reinterpret_cast<FnPowerEnumerate>(GetProcAddress(mod, "PowerEnumerate"));
        auto pReadName = reinterpret_cast<FnPowerReadFriendlyName>(GetProcAddress(mod, "PowerReadFriendlyName"));
        if (!pEnum || !pReadName) return out;

        constexpr ULONG kAccessScheme = 16; // ACCESS_SCHEME
        for (ULONG idx = 0; idx < 128; ++idx) {
            GUID g{};
            DWORD sz = sizeof(g);
            DWORD rc = pEnum(nullptr, nullptr, nullptr, kAccessScheme, idx, reinterpret_cast<UCHAR*>(&g), &sz);
            if (rc == ERROR_NO_MORE_ITEMS) break;
            if (rc != ERROR_SUCCESS) continue;

            std::wstring friendly;
            DWORD nameSz = 0;
            if (pReadName(nullptr, &g, nullptr, nullptr, nullptr, &nameSz) == ERROR_SUCCESS && nameSz >= sizeof(wchar_t)) {
                std::vector<wchar_t> buf(nameSz / sizeof(wchar_t) + 1, L'\0');
                if (pReadName(nullptr, &g, nullptr, nullptr, reinterpret_cast<UCHAR*>(buf.data()), &nameSz) == ERROR_SUCCESS) {
                    friendly = buf.data();
                }
            }
            out.push_back({ g, std::move(friendly) });
        }
        return out;
    }

    static bool getActiveSchemeGuid(GUID& outGuid) {
        HMODULE mod = getPowrProf();
        if (!mod) return false;
        auto pGet = reinterpret_cast<FnPowerGetActiveScheme>(GetProcAddress(mod, "PowerGetActiveScheme"));
        if (!pGet) return false;
        GUID* ptr = nullptr;
        if (pGet(nullptr, &ptr) == ERROR_SUCCESS && ptr) {
            outGuid = *ptr;
            LocalFree(ptr);
            return true;
        }
        return false;
    }

    static bool setActiveSchemeGuid(const GUID& g) {
        HMODULE mod = getPowrProf();
        if (!mod) return false;
        auto pSet = reinterpret_cast<FnPowerSetActiveScheme>(GetProcAddress(mod, "PowerSetActiveScheme"));
        if (!pSet) return false;
        return pSet(nullptr, &g) == ERROR_SUCCESS;
    }

    static bool findMatchingExisting(const std::vector<ExistingScheme>& schemes,
                                     const PlanDef& target,
                                     GUID& outFound) {
        // 1. Exact GUID match first
        for (const auto& s : schemes) {
            if (guidsEqual(s.guid, target.guid)) {
                outFound = s.guid;
                return true;
            }
        }
        // 2. Exact friendly name match (case-insensitive) — catches previously duplicated Ultimate/High schemes!
        std::wstring targetLow = toLower(target.title);
        for (const auto& s : schemes) {
            if (toLower(s.name) == targetLow) {
                outFound = s.guid;
                return true;
            }
        }
        // 3. Substring match fallback (e.g. "Ultimate Performance (Copy)")
        for (const auto& s : schemes) {
            if (!s.name.empty() && toLower(s.name).find(targetLow) != std::wstring::npos) {
                outFound = s.guid;
                return true;
            }
        }
        return false;
    }

    static void activatePlan(const PlanDef& plan) {
        auto existing = listExistingSchemes();
        GUID matched{};
        if (findMatchingExisting(existing, plan, matched)) {
            if (setActiveSchemeGuid(matched)) return;
        }

        // Only if the scheme genuinely does NOT exist yet on this PC (e.g., first-time Ultimate Performance)
        if (plan.allow_create_once) {
            // Create ONCE via powercfg -duplicatescheme, then re-enumerate and activate the newly added scheme
            std::wstring cmd = L"/c powercfg -duplicatescheme " + plan.guid_str;
            SHELLEXECUTEINFOW sei{};
            sei.cbSize = sizeof(sei);
            sei.fMask = SEE_MASK_NOCLOSEPROCESS;
            sei.lpVerb = L"open";
            sei.lpFile = L"cmd.exe";
            sei.lpParameters = cmd.c_str();
            sei.nShow = SW_HIDE;
            if (ShellExecuteExW(&sei) && sei.hProcess) {
                WaitForSingleObject(sei.hProcess, 4000);
                CloseHandle(sei.hProcess);
            }
            auto refreshed = listExistingSchemes();
            if (findMatchingExisting(refreshed, plan, matched)) {
                setActiveSchemeGuid(matched);
            }
        } else {
            // Standard built-in plan fallback
            std::wstring args = L"/setactive " + plan.guid_str;
            ShellExecuteW(nullptr, L"open", L"powercfg.exe", args.c_str(), nullptr, SW_HIDE);
        }
    }

public:
    std::wstring name() const override { return L"Power Plans"; }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        if (trigger == L"pwr" || trigger == L"power") {
            return ChipInfo{ L"pwr", L"Power Plan", RGB(251, 191, 36) };
        }
        return std::nullopt;
    }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (active_chip.has_value() && active_chip->trigger != L"pwr") return;
        if (text.empty() && !active_chip.has_value()) return;

        GUID activeGuid{};
        bool hasActive = getActiveSchemeGuid(activeGuid);
        auto existing = listExistingSchemes();

        std::wstring q = toLower(text);
        for (const auto& p : plans_) {
            int sc = q.empty() ? 200 : fuzzyScore(q, p.title + L" power plan");
            if (sc > 0) {
                bool isCurrent = false;
                if (hasActive) {
                    if (guidsEqual(activeGuid, p.guid)) {
                        isCurrent = true;
                    } else {
                        std::wstring pLow = toLower(p.title);
                        for (const auto& ex : existing) {
                            if (guidsEqual(ex.guid, activeGuid) &&
                                toLower(ex.name).find(pLow) != std::wstring::npos) {
                                isCurrent = true;
                                break;
                            }
                        }
                    }
                }

                SearchResult r;
                r.id = p.id;
                r.title = p.title;
                r.subtitle = isCurrent ? L"Currently active" : L"";
                r.category = L"Power Plans";
                r.badge = L"PWR";
                r.score = sc + 180;
                r.accent = p.accent;

                PlanDef planCopy = p;
                r.on_execute = [planCopy]() { activatePlan(planCopy); };
                out.push_back(std::move(r));
            }
        }
    }
};
