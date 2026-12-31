#pragma once
#include <windows.h>
#include <shellapi.h>
#include <vector>
#include "../../core/plugin_api.h"
#include "../../core/config.h"
#include "../../core/shell_utils.h"

class CommandsPlugin : public IPlugin {
    AppContext* ctx_ = nullptr;
    AppConfig* cfg_ = nullptr;

    struct BuiltinCmd {
        std::wstring id;
        std::wstring title;
        std::wstring sub;
        std::wstring synonyms;
        std::wstring dock_action;
        std::function<void()> fn;
    };

    std::vector<BuiltinCmd> builtins_;

    using FnSetSuspendState = BOOLEAN(WINAPI*)(BOOLEAN bHibernate, BOOLEAN bForce, BOOLEAN bWakeupEventsDisabled);

    static bool invokePowerSuspend(bool hibernate) {
        HMODULE mod = LoadLibraryW(L"powrprof.dll");
        if (mod) {
            auto pSuspend = reinterpret_cast<FnSetSuspendState>(GetProcAddress(mod, "SetSuspendState"));
            if (pSuspend) {
                return pSuspend(hibernate ? TRUE : FALSE, FALSE, FALSE) != FALSE;
            }
        }
        return false;
    }

public:
    std::wstring name() const override { return L"Commands"; }

    void init(AppContext& ctx) override {
        ctx_ = &ctx;
        cfg_ = ctx.config;
        builtins_ = {
            {L"cmd:refresh",   L"Refresh Index (Apps & Files)", L"Rescan installed apps and custom folders", L"refresh reload reindex rescan update index", L"",
                [this]() { if (ctx_ && ctx_->reload_config) ctx_->reload_config(); }},
            {L"cmd:snip",      L"Take Screenshot",    L"Open Windows Snip & Sketch capture overlay",  L"snip capture screenshot screenclip grab", L"ms-screenclip:",
                []() { ShellExecuteW(nullptr, L"open", L"ms-screenclip:", nullptr, nullptr, SW_SHOWNORMAL); }},
            {L"cmd:taskmgr",   L"Task Manager",       L"View running apps, CPU & RAM usage",          L"taskmgr processes cpu ram memory kill freeze", L"taskmgr.exe",
                []() { ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL); }},
            {L"cmd:lock",      L"Lock PC",            L"Lock Windows session immediately",            L"lock screen signout secure", L"internal:lock",
                []() { LockWorkStation(); }},
            {L"cmd:sleep",     L"Sleep PC",           L"Put computer to sleep (S3 / Modern Standby)", L"sleep suspend standby", L"internal:sleep",
                []() {
                    invokePowerSuspend(false);
                }},
            {L"cmd:hibernate", L"Hibernate PC",       L"Save session to disk and power off Windows",  L"hibernate hiber s4 deep sleep", L"internal:hibernate",
                []() {
                    if (!invokePowerSuspend(true)) {
                        ShellExecuteW(nullptr, L"open", L"shutdown.exe", L"/h", nullptr, SW_HIDE);
                    }
                }},
            {L"cmd:restart",   L"Restart PC",         L"Reboot Windows",                              L"restart reboot reset", L"shutdown.exe /r /t 0",
                []() { ShellExecuteW(nullptr, L"open", L"shutdown.exe", L"/r /t 0", nullptr, SW_HIDE); }},
            {L"cmd:shutdown",  L"Shutdown PC",        L"Power off computer",                          L"shutdown poweroff turn off", L"shutdown.exe /s /t 0",
                []() { ShellExecuteW(nullptr, L"open", L"shutdown.exe", L"/s /t 0", nullptr, SW_HIDE); }},
            {L"cmd:bin",       L"Empty Recycle Bin",  L"Permanently empty Recycle Bin",               L"trash bin delete clean garbage", L"",
                []() { SHEmptyRecycleBinW(nullptr, nullptr, SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI); }},
            {L"cmd:quit",      L"Quit QuickPalette",  L"Exit QuickPalette completely",                L"quit exit close stop", L"internal:quit",
                []() { PostQuitMessage(0); }}
        };
    }

    void onConfigReload(AppContext& ctx) override {
        ctx_ = &ctx;
        cfg_ = ctx.config;
    }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (active_chip.has_value() || text.empty()) return;
        std::wstring q = toLower(text);

        for (const auto& c : builtins_) {
            int sc = matchWithSynonyms(q, c.title, c.synonyms);
            if (sc > 0) {
                SearchResult r;
                r.id = c.id;
                r.title = c.title;
                r.subtitle = L"";
                r.category = L"Commands";
                r.badge = L"CMD";
                r.dock_action = c.dock_action;
                r.score = sc + 150;
                r.accent = RGB(248, 113, 113);
                r.on_execute = c.fn;
                out.push_back(std::move(r));
            }
        }

        if (!cfg_) return;
        for (const auto& uc : cfg_->custom_commands) {
            int sc = fuzzyScore(q, uc.name);
            if (sc > 0) {
                SearchResult r;
                r.id = L"ucmd:" + uc.name;
                r.title = uc.name;
                r.subtitle = L"Custom command: " + uc.command;
                r.category = L"Commands";
                r.badge = L"CMD";
                r.dock_action = uc.command;
                r.score = sc + 160;
                r.accent = RGB(251, 146, 60);
                std::wstring cmd = uc.command;
                std::wstring cmdName = uc.name;
                r.on_execute = [cmd, cmdName]() {
                    std::wstring err;
                    if (!ShellUtils::launchSafeCustomCommand(cmd, &err) && !err.empty()) {
                        MessageBoxW(nullptr, err.c_str(), (L"QuickPalette - " + cmdName).c_str(), MB_OK | MB_ICONWARNING | MB_TOPMOST);
                    }
                };
                out.push_back(std::move(r));
            }
        }
    }
};
