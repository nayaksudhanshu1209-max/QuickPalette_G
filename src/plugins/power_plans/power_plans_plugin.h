#pragma once
#include <windows.h>
#include <shellapi.h>
#include <vector>
#include "../../core/plugin_api.h"

class PowerPlansPlugin : public IPlugin {
    struct PlanDef {
        std::wstring id;
        std::wstring title;
        std::wstring subtitle;
        std::wstring guid;
        COLORREF accent;
        bool ensure_duplicate; // Ultimate Performance may need unlocking first
    };

    std::vector<PlanDef> plans_ = {
        {
            L"pwr:saver",
            L"Power Saver",
            L"Switch Windows power plan to Power Saver",
            L"a1841308-3541-4fab-bc81-f71556f20b4a",
            RGB(52, 211, 153),
            false
        },
        {
            L"pwr:balanced",
            L"Balanced",
            L"Switch Windows power plan to Balanced",
            L"381b4222-f694-41f0-9685-ff5bb260df2e",
            RGB(56, 189, 248),
            false
        },
        {
            L"pwr:high",
            L"High Performance",
            L"Switch Windows power plan to High Performance",
            L"8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c",
            RGB(251, 191, 36),
            false
        },
        {
            L"pwr:ultimate",
            L"Ultimate Performance",
            L"Switch Windows power plan to Ultimate Performance",
            L"e9a42b02-d5df-448d-aa00-03f14749eb61",
            RGB(248, 113, 113),
            true
        }
    };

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
        for (const auto& p : plans_) {
            int sc = q.empty() ? 200 : fuzzyScore(q, p.title + L" power plan");
            if (sc > 0) {
                SearchResult r;
                r.id = p.id;
                r.title = p.title;
                r.subtitle = p.subtitle;
                r.category = L"Power Plans";
                r.badge = L"PWR";
                r.score = sc + 180;
                r.accent = p.accent;

                std::wstring guid = p.guid;
                bool dup = p.ensure_duplicate;
                r.on_execute = [guid, dup]() {
                    if (dup) {
                        // Try activating directly; if Ultimate Performance isn't unlocked yet, duplicate and activate it
                        std::wstring cmd = L"/c powercfg /setactive " + guid +
                            L" || (for /f \"tokens=4\" %i in ('powercfg -duplicatescheme " + guid +
                            L"') do powercfg /setactive %i)";
                        ShellExecuteW(nullptr, L"open", L"cmd.exe", cmd.c_str(), nullptr, SW_HIDE);
                    } else {
                        std::wstring args = L"/setactive " + guid;
                        ShellExecuteW(nullptr, L"open", L"powercfg.exe", args.c_str(), nullptr, SW_HIDE);
                    }
                };
                out.push_back(std::move(r));
            }
        }
    }
};
