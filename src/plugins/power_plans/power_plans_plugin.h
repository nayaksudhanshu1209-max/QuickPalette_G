#pragma once
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <vector>
#include "../../core/plugin_api.h"

class PowerPlansPlugin : public IPlugin {
    struct PlanDef {
        std::wstring id;
        std::wstring title;
        std::wstring guid;
        COLORREF accent;
        bool ensure_duplicate;
    };

    static const std::vector<PlanDef>& plans() {
        static const std::vector<PlanDef> kPlans = {
            { L"pwr:saver",    L"Power Saver",          L"a1841308-3541-4fab-bc81-f71556f20b4a", RGB(52, 211, 153),  false },
            { L"pwr:balanced", L"Balanced",             L"381b4222-f694-41f0-9685-ff5bb260df2e", RGB(56, 189, 248),  false },
            { L"pwr:high",     L"High Performance",     L"8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c", RGB(251, 191, 36),  false },
            { L"pwr:ultimate", L"Ultimate Performance", L"e9a42b02-d5df-448d-aa00-03f14749eb61", RGB(248, 113, 113), true  }
        };
        return kPlans;
    }

    // Native locale-independent power plan switch via powrprof.dll (<1 ms, zero shell spawn)
    static void activatePowerPlan(const std::wstring& guidStr, bool ensureDuplicate) {
        std::wstring braced = L"{" + guidStr + L"}";
        GUID schemeGuid{};
        if (SUCCEEDED(CLSIDFromString(braced.c_str(), &schemeGuid))) {
            using pPowerSetActiveScheme  = DWORD(WINAPI*)(HKEY, const GUID*);
            using pPowerDuplicateScheme  = DWORD(WINAPI*)(HKEY, const GUID*, GUID**);

            if (HMODULE hMod = LoadLibraryW(L"powrprof.dll")) {
                auto fnSet = reinterpret_cast<pPowerSetActiveScheme>(GetProcAddress(hMod, "PowerSetActiveScheme"));
                auto fnDup = reinterpret_cast<pPowerDuplicateScheme>(GetProcAddress(hMod, "PowerDuplicateScheme"));
                if (fnSet) {
                    DWORD rc = fnSet(nullptr, &schemeGuid);
                    if (rc != ERROR_SUCCESS && ensureDuplicate && fnDup) {
                        GUID* newGuid = nullptr;
                        if (fnDup(nullptr, &schemeGuid, &newGuid) == ERROR_SUCCESS && newGuid) {
                            rc = fnSet(nullptr, newGuid);
                            LocalFree(newGuid);
                        }
                    }
                    FreeLibrary(hMod);
                    if (rc == ERROR_SUCCESS) return;
                } else {
                    FreeLibrary(hMod);
                }
            }
        }

        // Safe fallback
        std::wstring args = L"/setactive " + guidStr;
        ShellExecuteW(nullptr, L"open", L"powercfg.exe", args.c_str(), nullptr, SW_HIDE);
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

        std::wstring q = toLower(text);
        for (const auto& p : plans()) {
            int sc = q.empty() ? 200 : fuzzyScore(q, p.title + L" power plan");
            if (sc > 0) {
                SearchResult r;
                r.id = p.id;
                r.title = p.title;
                r.subtitle = L"";
                r.category = L"Power Plans";
                r.badge = L"PWR";
                r.score = sc + 180;
                r.accent = p.accent;

                std::wstring guid = p.guid;
                bool dup = p.ensure_duplicate;
                r.on_execute = [guid, dup]() {
                    activatePowerPlan(guid, dup);
                };
                out.push_back(std::move(r));
            }
        }
    }
};
