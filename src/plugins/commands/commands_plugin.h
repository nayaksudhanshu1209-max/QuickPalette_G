#pragma once
#include "../../core/plugin_api.h"
#include "../../core/config.h"
#include <windows.h>
#include <shellapi.h>
#include <powrprof.h>
#include <tlhelp32.h>
#include <cstring>
#include <cwchar>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#pragma comment(lib, "powrprof.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")

class CommandsPlugin : public IPlugin {
public:
    std::wstring name() const override { return L"Commands"; }

    void init(AppContext& ctx) override {
        ctx_ = &ctx;
        buildQuickActions();
    }

    void onConfigReload(AppContext& ctx) override {
        ctx_ = &ctx;
        invalidatePowerCache();
    }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        std::wstring low = toLower(trigger);
        if (low == L"pwr" || low == L"power") {
            return ChipInfo{ L"pwr", L"Power Plan", RGB(245, 158, 11) };
        }
        if (low == L"cmd" || low == L"sys") {
            return ChipInfo{ L"cmd", L"Commands", RGB(168, 85, 247) };
        }
        return std::nullopt;
    }

    void query(
        const std::wstring& text,
        const std::optional<ChipInfo>& active_chip,
        std::vector<SearchResult>& out_results
    ) override {
        bool isPwrChip = active_chip && active_chip->trigger == L"pwr";
        bool isCmdChip = active_chip && active_chip->trigger == L"cmd";
        if (active_chip && !isPwrChip && !isCmdChip) return;

        std::wstring qLow = toLower(text);
        if (!active_chip && qLow.empty()) return;

        // 1. Power Plans (always shown in pwr chip; searchable in root & cmd chip)
        if (isPwrChip || !active_chip || isCmdChip) {
            appendPowerPlans(qLow, isPwrChip, out_results);
            if (isPwrChip) return;
        }

        // 2. Inline System Quick Actions
        for (const auto& act : actions_) {
            int score = 0;
            if (isCmdChip && qLow.empty()) {
                score = 520;
            } else {
                score = matchWithSynonyms(qLow, act.title, act.synonyms);
                if (score <= 0) continue;
                // Keep fuzzy root noise low on single-character queries
                if (!isCmdChip && qLow.size() == 1 && score < 600) continue;
            }

            SearchResult r;
            r.id = act.id;
            r.title = act.title;
            r.subtitle = act.dynamic_subtitle ? act.dynamic_subtitle() : act.subtitle;
            r.category = L"Commands";
            r.badge = act.badge;
            r.dock_action = act.dock_action;
            r.accent = act.accent;
            r.score = isCmdChip ? (score + 100) : (score + act.priority_bonus);
            r.on_execute = act.on_execute;
            out_results.push_back(std::move(r));
        }
    }

private:
    struct PowerPlanInfo {
        GUID guid{};
        std::wstring guid_str;
        std::wstring name;
        bool is_active = false;
    };

    struct QuickAction {
        std::wstring id;
        std::wstring title;
        std::wstring subtitle;
        std::wstring synonyms;
        std::wstring badge;
        std::wstring dock_action;
        COLORREF accent = RGB(168, 85, 247);
        int priority_bonus = 20;
        std::function<std::wstring()> dynamic_subtitle;
        std::function<void()> on_execute;
    };

    AppContext* ctx_ = nullptr;
    std::vector<QuickAction> actions_;
    mutable std::vector<PowerPlanInfo> cached_plans_;
    mutable ULONGLONG cached_plans_ms_ = 0;

    void invalidatePowerCache() const {
        cached_plans_ms_ = 0;
    }

    static std::wstring guidToString(const GUID& g) {
        wchar_t buf[64]{};
        swprintf_s(buf, L"%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
            g.Data1, g.Data2, g.Data3,
            g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3],
            g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
        return buf;
    }

    static bool guidsEqual(const GUID& a, const GUID& b) {
        return std::memcmp(&a, &b, sizeof(GUID)) == 0;
    }

    void refreshPowerPlansIfNeeded() const {
        ULONGLONG now = GetTickCount64();
        if (cached_plans_ms_ != 0 && (now - cached_plans_ms_) < 2000) return;

        cached_plans_.clear();
        cached_plans_ms_ = now;

        GUID* pActive = nullptr;
        GUID activeGuid{};
        bool hasActive = false;
        if (PowerGetActiveScheme(nullptr, &pActive) == ERROR_SUCCESS && pActive) {
            activeGuid = *pActive;
            hasActive = true;
            LocalFree(pActive);
        }

        std::vector<PowerPlanInfo> rawPlans;
        for (ULONG idx = 0; idx < 64; ++idx) {
            GUID schemeGuid{};
            DWORD bufSize = sizeof(GUID);
            DWORD err = PowerEnumerate(
                nullptr, nullptr, nullptr, ACCESS_SCHEME, idx,
                reinterpret_cast<UCHAR*>(&schemeGuid), &bufSize);
            if (err != ERROR_SUCCESS) break;

            DWORD nameBytes = 0;
            std::wstring friendly;
            if (PowerReadFriendlyName(nullptr, &schemeGuid, nullptr, nullptr, nullptr, &nameBytes) == ERROR_SUCCESS
                && nameBytes >= sizeof(wchar_t)) {
                friendly.resize(nameBytes / sizeof(wchar_t), L'\0');
                if (PowerReadFriendlyName(nullptr, &schemeGuid, nullptr, nullptr,
                    reinterpret_cast<PUCHAR>(friendly.data()), &nameBytes) == ERROR_SUCCESS) {
                    while (!friendly.empty() && friendly.back() == L'\0') friendly.pop_back();
                } else {
                    friendly.clear();
                }
            }
            if (friendly.empty()) continue;

            // Remove Ultimate Performance switcher entries cleanly
            std::wstring lowName = toLower(friendly);
            if (lowName.find(L"ultimate performance") != std::wstring::npos) continue;

            PowerPlanInfo info;
            info.guid = schemeGuid;
            info.guid_str = guidToString(schemeGuid);
            info.name = std::move(friendly);
            info.is_active = hasActive && guidsEqual(schemeGuid, activeGuid);
            rawPlans.push_back(std::move(info));
        }

        // Deduplicate any duplicate scheme names left over from earlier runs, keeping the active GUID
        std::unordered_set<std::wstring> seenNames;
        for (const auto& p : rawPlans) {
            if (p.is_active) {
                std::wstring key = toLower(p.name);
                if (seenNames.insert(key).second) cached_plans_.push_back(p);
            }
        }
        for (const auto& p : rawPlans) {
            if (!p.is_active) {
                std::wstring key = toLower(p.name);
                if (seenNames.insert(key).second) cached_plans_.push_back(p);
            }
        }
    }

    void appendPowerPlans(const std::wstring& qLow, bool isPwrChip, std::vector<SearchResult>& out) const {
        refreshPowerPlansIfNeeded();
        for (const auto& plan : cached_plans_) {
            int score = 0;
            if (isPwrChip && qLow.empty()) {
                score = plan.is_active ? 920 : 880;
            } else {
                std::wstring syn = L"power plan scheme mode battery performance energy pwr " + plan.name;
                score = matchWithSynonyms(qLow, plan.name, syn);
                if (score <= 0) continue;
                if (!isPwrChip && qLow.size() < 2) continue;
            }

            GUID targetGuid = plan.guid;
            SearchResult r;
            r.id = L"pwr:" + plan.guid_str;
            r.title = plan.is_active ? (plan.name + L" (Active)") : plan.name;
            r.subtitle = plan.is_active ? L"Current Windows Power Plan" : L"Switch Windows Power Plan";
            r.category = L"Commands";
            r.badge = L"PWR";
            r.accent = RGB(245, 158, 11);
            r.score = isPwrChip ? (score + 120) : (score + 15);
            r.on_execute = [this, targetGuid]() {
                PowerSetActiveScheme(nullptr, &targetGuid);
                invalidatePowerCache();
            };
            out.push_back(std::move(r));
        }
    }

    // ==================== NATIVE WIN32 SYSTEM HELPERS ====================

    static bool enableShutdownPrivilege() {
        HANDLE hToken = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
            return false;
        }
        TOKEN_PRIVILEGES tkp{};
        bool ok = false;
        if (LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &tkp.Privileges[0].Luid)) {
            tkp.PrivilegeCount = 1;
            tkp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
            AdjustTokenPrivileges(hToken, FALSE, &tkp, 0, nullptr, nullptr);
            ok = (GetLastError() == ERROR_SUCCESS);
        }
        CloseHandle(hToken);
        return ok;
    }

    static bool isLightThemeActive() {
        DWORD val = 1;
        DWORD sz = sizeof(val);
        if (RegGetValueW(
                HKEY_CURRENT_USER,
                L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                L"AppsUseLightTheme",
                RRF_RT_REG_DWORD, nullptr, &val, &sz) == ERROR_SUCCESS) {
            return val != 0;
        }
        return false;
    }

    static void toggleDarkLightMode() {
        DWORD nextVal = isLightThemeActive() ? 0 : 1;
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(
                HKEY_CURRENT_USER,
                L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
            RegSetValueExW(hKey, L"AppsUseLightTheme", 0, REG_DWORD,
                reinterpret_cast<const BYTE*>(&nextVal), sizeof(nextVal));
            RegSetValueExW(hKey, L"SystemUsesLightTheme", 0, REG_DWORD,
                reinterpret_cast<const BYTE*>(&nextVal), sizeof(nextVal));
            RegCloseKey(hKey);
            SendMessageTimeoutW(
                HWND_BROADCAST, WM_SETTINGCHANGE, 0,
                reinterpret_cast<LPARAM>(L"ImmersiveColorSet"),
                SMTO_ABORTIFHUNG, 2000, nullptr);
        }
    }

    static BOOL CALLBACK findDefViewWorkerProc(HWND hwnd, LPARAM lParam) {
        HWND defView = FindWindowExW(hwnd, nullptr, L"SHELLDLL_DefView", nullptr);
        if (defView) {
            *reinterpret_cast<HWND*>(lParam) = defView;
            return FALSE;
        }
        return TRUE;
    }

    static void toggleDesktopIcons() {
        HWND defView = nullptr;
        HWND progman = FindWindowW(L"Progman", nullptr);
        if (progman) {
            defView = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
        }
        if (!defView) {
            EnumWindows(findDefViewWorkerProc, reinterpret_cast<LPARAM>(&defView));
        }
        if (defView) {
            SendMessageW(defView, WM_COMMAND, 0x7402, 0);
        }
    }

    static bool isTaskbarAutoHide() {
        APPBARDATA abd{};
        abd.cbSize = sizeof(APPBARDATA);
        UINT_PTR state = SHAppBarMessage(ABM_GETSTATE, &abd);
        return (state & ABS_AUTOHIDE) != 0;
    }

    static void toggleTaskbarAutoHide() {
        APPBARDATA abd{};
        abd.cbSize = sizeof(APPBARDATA);
        UINT_PTR state = SHAppBarMessage(ABM_GETSTATE, &abd);
        UINT_PTR nextState = (state & ABS_AUTOHIDE)
            ? (state & ~static_cast<UINT_PTR>(ABS_AUTOHIDE))
            : (state | ABS_AUTOHIDE);
        abd.lParam = static_cast<LPARAM>(nextState);
        SHAppBarMessage(ABM_SETSTATE, &abd);
    }

    static void restartWindowsExplorer() {
        std::thread([]() {
            HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
            if (snap != INVALID_HANDLE_VALUE) {
                PROCESSENTRY32W pe{};
                pe.dwSize = sizeof(pe);
                if (Process32FirstW(snap, &pe)) {
                    do {
                        if (_wcsicmp(pe.szExeFile, L"explorer.exe") == 0) {
                            HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
                            if (hProc) {
                                TerminateProcess(hProc, 1);
                                CloseHandle(hProc);
                            }
                        }
                    } while (Process32NextW(snap, &pe));
                }
                CloseHandle(snap);
            }
            // Wait briefly for Windows AutoRestartShell; launch manually only if needed
            Sleep(650);
            if (!FindWindowW(L"Shell_TrayWnd", nullptr)) {
                ShellExecuteW(nullptr, L"open", L"explorer.exe", nullptr, nullptr, SW_SHOWNORMAL);
            }
        }).detach();
    }

    static void clearSystemClipboard() {
        if (OpenClipboard(nullptr)) {
            EmptyClipboard();
            CloseClipboard();
        }
    }

    static std::wstring getUserTempDir() {
        wchar_t buf[MAX_PATH]{};
        DWORD len = GetTempPathW(MAX_PATH, buf);
        if (len > 0 && len < MAX_PATH) {
            std::wstring p(buf, len);
            while (p.size() > 3 && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
            return p;
        }
        return L"C:\\Windows\\Temp";
    }

    static std::wstring getWindowsSubDir(const wchar_t* sub) {
        wchar_t buf[MAX_PATH]{};
        UINT len = GetWindowsDirectoryW(buf, MAX_PATH);
        std::wstring base = (len > 0 && len < MAX_PATH) ? std::wstring(buf, len) : L"C:\\Windows";
        if (!base.empty() && base.back() != L'\\') base.push_back(L'\\');
        return base + sub;
    }

    // ==================== QUICK ACTIONS CATALOG ====================

    void buildQuickActions() {
        actions_.clear();

        auto add = [&](QuickAction qa) { actions_.push_back(std::move(qa)); };

        // 1. Power & Session
        add({
            L"cmd:lock", L"Lock PC", L"Lock Windows workstation immediately",
            L"lock screen computer workstation win l security",
            L"PWR", L"", RGB(245, 158, 11), 30, nullptr,
            []() { LockWorkStation(); }
        });
        add({
            L"cmd:sleep", L"Sleep PC", L"Put computer into low-power sleep mode",
            L"sleep suspend standby power nap",
            L"PWR", L"", RGB(245, 158, 11), 30, nullptr,
            []() {
                enableShutdownPrivilege();
                SetSuspendState(FALSE, FALSE, FALSE);
            }
        });
        add({
            L"cmd:hibernate", L"Hibernate PC", L"Save session to disk and power off",
            L"hibernate hibernation deep sleep suspend disk power",
            L"PWR", L"", RGB(245, 158, 11), 30, nullptr,
            []() {
                enableShutdownPrivilege();
                SetSuspendState(TRUE, FALSE, FALSE);
            }
        });
        add({
            L"cmd:monitor_off", L"Turn Off Monitor", L"Put display to sleep without locking",
            L"turn off monitor screen display sleep blank black",
            L"PWR", L"", RGB(245, 158, 11), 25, nullptr,
            []() {
                std::thread([]() {
                    Sleep(350);
                    SendMessageW(HWND_BROADCAST, WM_SYSCOMMAND, SC_MONITORPOWER, 2);
                }).detach();
            }
        });
        add({
            L"cmd:signout", L"Sign Out", L"Log off current Windows user session",
            L"sign out log off logout user session",
            L"PWR", L"", RGB(239, 68, 68), 20, nullptr,
            []() { ExitWindowsEx(EWX_LOGOFF, SHTDN_REASON_MAJOR_OTHER); }
        });
        add({
            L"cmd:restart", L"Restart PC", L"Reboot Windows immediately",
            L"restart reboot pc computer system power",
            L"PWR", L"", RGB(239, 68, 68), 20, nullptr,
            []() {
                enableShutdownPrivilege();
                ExitWindowsEx(EWX_REBOOT | EWX_FORCEIFHUNG, SHTDN_REASON_MAJOR_OTHER);
            }
        });
        add({
            L"cmd:shutdown", L"Shut Down PC", L"Power off Windows immediately",
            L"shut down shutdown power off turn off pc computer",
            L"PWR", L"", RGB(239, 68, 68), 20, nullptr,
            []() {
                enableShutdownPrivilege();
                ExitWindowsEx(EWX_SHUTDOWN | EWX_POWEROFF | EWX_FORCEIFHUNG, SHTDN_REASON_MAJOR_OTHER);
            }
        });

        // 2. Appearance & Desktop
        add({
            L"cmd:toggle_theme", L"Toggle Dark / Light Mode", L"Switch Windows dark and light appearance",
            L"dark mode light mode theme appearance color switch toggle",
            L"UI", L"", RGB(99, 102, 241), 30,
            []() -> std::wstring {
                return isLightThemeActive() ? L"Currently Light \u2014 Switch Windows to Dark Mode"
                                            : L"Currently Dark \u2014 Switch Windows to Light Mode";
            },
            []() { toggleDarkLightMode(); }
        });
        add({
            L"cmd:toggle_desktop_icons", L"Toggle Desktop Icons", L"Show or hide all icons on the desktop",
            L"toggle desktop icons hide show clean desktop",
            L"UI", L"", RGB(99, 102, 241), 25, nullptr,
            []() { toggleDesktopIcons(); }
        });
        add({
            L"cmd:toggle_taskbar_autohide", L"Toggle Taskbar Auto-Hide", L"Enable or disable automatic taskbar hiding",
            L"toggle taskbar auto hide autohide bar dock",
            L"UI", L"", RGB(99, 102, 241), 25,
            []() -> std::wstring {
                return isTaskbarAutoHide() ? L"Currently Auto-Hidden \u2014 Keep Taskbar Visible"
                                           : L"Currently Visible \u2014 Enable Taskbar Auto-Hide";
            },
            []() { toggleTaskbarAutoHide(); }
        });

        // 3. Windows & Shell
        add({
            L"cmd:restart_explorer", L"Restart Windows Explorer", L"Restart explorer.exe to fix frozen taskbar or shell",
            L"restart windows explorer taskbar shell freeze stuck fix",
            L"SYS", L"", RGB(168, 85, 247), 30, nullptr,
            []() { restartWindowsExplorer(); }
        });
        add({
            L"cmd:taskmgr", L"Open Task Manager", L"Launch Windows Task Manager (taskmgr.exe)",
            L"open task manager taskmgr processes cpu ram memory kill",
            L"SYS", L"taskmgr.exe", RGB(168, 85, 247), 30, nullptr,
            []() { ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL); }
        });

        // 4. Cleanup & Temp / Prefetch Folders
        add({
            L"cmd:clear_clipboard", L"Clear Clipboard", L"Empty current Windows system clipboard",
            L"clear clipboard empty wipe copy buffer",
            L"CB", L"", RGB(16, 185, 129), 25, nullptr,
            []() { clearSystemClipboard(); }
        });
        std::wstring userTemp = getUserTempDir();
        add({
            L"cmd:open_user_temp", L"Open Temp Folder (%TEMP%)", userTemp,
            L"open temp folder %temp% user temporary files cleanup cache",
            L"DIR", userTemp, RGB(234, 179, 8), 30, nullptr,
            [userTemp]() { ShellExecuteW(nullptr, L"open", userTemp.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
        });
        std::wstring winTemp = getWindowsSubDir(L"Temp");
        add({
            L"cmd:open_win_temp", L"Temp (Windows\\Temp)", winTemp,
            L"temp windows temp folder temporary files cleanup",
            L"DIR", winTemp, RGB(234, 179, 8), 25, nullptr,
            [winTemp]() { ShellExecuteW(nullptr, L"open", winTemp.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
        });
        std::wstring prefetchDir = getWindowsSubDir(L"Prefetch");
        add({
            L"cmd:open_prefetch", L"Prefetch (Windows\\Prefetch)", prefetchDir,
            L"prefetch windows prefetch folder cache cleanup",
            L"DIR", prefetchDir, RGB(234, 179, 8), 30, nullptr,
            [prefetchDir]() { ShellExecuteW(nullptr, L"open", prefetchDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
        });

        // 5. Bluetooth
        add({
            L"cmd:bluetooth_panel", L"Open Bluetooth Panel", L"Open Windows Bluetooth & devices settings",
            L"open bluetooth panel pair headphones earbuds devices bt",
            L"BT", L"ms-settings:bluetooth", RGB(59, 130, 246), 30, nullptr,
            []() { ShellExecuteW(nullptr, L"open", L"ms-settings:bluetooth", nullptr, nullptr, SW_SHOWNORMAL); }
        });

        // 6. QuickPalette Controls
        add({
            L"cmd:qp_settings", L"Open QuickPalette Settings", L"Open QuickPalette preferences and configuration",
            L"open quickpalette settings preferences config options",
            L"QP", L"", RGB(99, 179, 237), 35, nullptr,
            [this]() { if (ctx_ && ctx_->open_settings) ctx_->open_settings(); }
        });
        add({
            L"cmd:qp_reload", L"Reload Config & Re-index", L"Reload config.ini and refresh plugins and indexes",
            L"reload config reindex refresh quickpalette apps index",
            L"QP", L"", RGB(99, 179, 237), 30, nullptr,
            [this]() { if (ctx_ && ctx_->reload_config) ctx_->reload_config(); }
        });
        add({
            L"cmd:qp_clear_icons", L"Clear Icon Cache", L"Flush cached app icons and regenerate cleanly",
            L"clear icon cache flush reset icons refresh",
            L"QP", L"", RGB(99, 179, 237), 25, nullptr,
            [this]() { if (ctx_ && ctx_->clear_icon_cache) ctx_->clear_icon_cache(); }
        });
        add({
            L"cmd:qp_exit", L"Exit QuickPalette", L"Close QuickPalette completely",
            L"exit quit close terminate quickpalette",
            L"QP", L"", RGB(239, 68, 68), 30, nullptr,
            [this]() { if (ctx_ && ctx_->exit_app) ctx_->exit_app(); }
        });
    }
};
