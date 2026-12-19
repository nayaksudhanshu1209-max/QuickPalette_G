#pragma once
#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <algorithm>
#include "../../core/plugin_api.h"
#include "../../core/config.h"

class WinSettingsPlugin : public IPlugin {
    struct SettingEntry {
        const wchar_t* title;
        const wchar_t* keywords;
        const wchar_t* uri;
    };

    AppContext* ctx_ = nullptr;

    static const std::vector<SettingEntry>& entries() {
        static const std::vector<SettingEntry> kEntries = {
            // System
            { L"Windows Settings",            L"system settings preferences control",               L"ms-settings:" },
            { L"Display Settings",            L"screen monitor resolution refresh rate scale hdr",  L"ms-settings:display" },
            { L"Night Light",                 L"blue light warm screen color display",              L"ms-settings:nightlight" },
            { L"Sound Settings",              L"audio volume speakers headphones microphone output",L"ms-settings:sound" },
            { L"Volume Mixer",                L"app volume audio mixer sound",                      L"ms-settings:apps-volume" },
            { L"Notifications",               L"alerts banners focus assist do not disturb",        L"ms-settings:notifications" },
            { L"Power & Battery",             L"sleep screen timeout battery saver power mode",     L"ms-settings:powersleep" },
            { L"Battery Usage",               L"battery health power drain",                        L"ms-settings:batterysaver" },
            { L"Storage Settings",            L"disk space cleanup temporary files drives",         L"ms-settings:storagesense" },
            { L"Multitasking",                L"snap windows virtual desktops alt tab",             L"ms-settings:multitasking" },
            { L"Clipboard Settings",          L"clipboard history sync paste",                      L"ms-settings:clipboard" },
            { L"Remote Desktop",              L"rdp remote connection",                             L"ms-settings:remotedesktop" },
            { L"About PC",                    L"system info specs ram cpu windows version rename",  L"ms-settings:about" },
            { L"Troubleshoot",                L"fix problems diagnostics repair",                   L"ms-settings:troubleshoot" },
            { L"Recovery",                    L"reset pc advanced startup safe mode",               L"ms-settings:recovery" },

            // Bluetooth & Devices
            { L"Bluetooth & Devices",         L"pair earbuds headphones wireless devices",          L"ms-settings:bluetooth" },
            { L"Printers & Scanners",         L"print scanner fax devices",                         L"ms-settings:printers" },
            { L"Mouse Settings",              L"cursor pointer speed scroll wheel",                 L"ms-settings:mousetouchpad" },
            { L"Touchpad Settings",           L"trackpad gestures tap scroll",                      L"ms-settings:devices-touchpad" },
            { L"Typing & Keyboard",           L"autocorrect spellcheck text suggestions",           L"ms-settings:typing" },
            { L"USB Settings",                L"usb devices notifications",                         L"ms-settings:usb" },

            // Network & Internet
            { L"Network & Internet",          L"internet connection status adapter",                L"ms-settings:network-status" },
            { L"Wi-Fi Settings",              L"wifi wireless network ssid hotspot",                L"ms-settings:network-wifi" },
            { L"Ethernet Settings",           L"lan wired cable network",                           L"ms-settings:network-ethernet" },
            { L"VPN Settings",                L"virtual private network vpn",                       L"ms-settings:network-vpn" },
            { L"Proxy Settings",              L"proxy server manual automatic",                     L"ms-settings:network-proxy" },
            { L"Airplane Mode",               L"flight mode wireless off",                          L"ms-settings:network-airplanemode" },
            { L"Mobile Hotspot",              L"share internet tethering hotspot",                  L"ms-settings:network-mobilehotspot" },
            { L"Data Usage",                  L"bandwidth network usage stats",                     L"ms-settings:datausage" },

            // Personalization
            { L"Personalization",             L"appearance wallpaper theme look",                   L"ms-settings:personalization" },
            { L"Background & Wallpaper",      L"desktop wallpaper picture slideshow",               L"ms-settings:personalization-background" },
            { L"Colors & Dark Mode",          L"dark mode light theme accent transparency",         L"ms-settings:colors" },
            { L"Themes",                      L"windows theme cursor sound pack",                   L"ms-settings:themes" },
            { L"Lock Screen",                 L"lockscreen spotlight screensaver",                  L"ms-settings:lockscreen" },
            { L"Start Menu Settings",         L"start menu folders pins recommendations",           L"ms-settings:personalization-start" },
            { L"Taskbar Settings",            L"taskbar alignment tray icons auto hide",            L"ms-settings:taskbar" },
            { L"Fonts",                       L"installed fonts typography",                        L"ms-settings:fonts" },

            // Apps
            { L"Installed Apps",              L"uninstall programs apps and features remove",       L"ms-settings:appsfeatures" },
            { L"Default Apps",                L"file associations default browser pdf player",      L"ms-settings:defaultapps" },
            { L"Startup Apps",                L"boot startup programs autostart",                   L"ms-settings:startupapps" },
            { L"Optional Features",           L"windows features wsl openssh",                      L"ms-settings:optionalfeatures" },

            // Accounts
            { L"Your Account",                L"microsoft account profile user",                    L"ms-settings:yourinfo" },
            { L"Sign-in Options",             L"pin password windows hello fingerprint face",       L"ms-settings:signinoptions" },
            { L"Email & Accounts",            L"mail accounts login",                               L"ms-settings:emailandaccounts" },

            // Time & Language
            { L"Date & Time",                 L"clock timezone sync time format",                   L"ms-settings:dateandtime" },
            { L"Language & Region",           L"keyboard layout display language locale",           L"ms-settings:regionlanguage" },
            { L"Speech Settings",             L"voice recognition speech microphone tts",           L"ms-settings:speech" },

            // Gaming & Accessibility
            { L"Game Mode",                   L"gaming performance xbox fps",                       L"ms-settings:gaming-gamemode" },
            { L"Accessibility",               L"ease of access narrator magnifier high contrast",   L"ms-settings:easeofaccess" },

            // Privacy & Security
            { L"Privacy & Security",          L"permissions privacy telemetry",                     L"ms-settings:privacy" },
            { L"Windows Security",            L"defender antivirus firewall virus threat",          L"ms-settings:windowsdefender" },
            { L"Camera Privacy",              L"webcam camera permissions",                         L"ms-settings:privacy-webcam" },
            { L"Microphone Privacy",          L"mic audio permissions voice",                       L"ms-settings:privacy-microphone" },
            { L"Location Privacy",            L"gps location permissions",                          L"ms-settings:privacy-location" },
            { L"For Developers",              L"developer mode sideload powershell terminal",       L"ms-settings:developers" },

            // Windows Update
            { L"Windows Update",              L"check for updates patches security",                L"ms-settings:windowsupdate" },
            { L"Update History",              L"installed updates changelog",                       L"ms-settings:windowsupdate-history" },

            // Classic Windows Admin Shortcuts
            { L"Control Panel",               L"classic control panel settings",                    L"control.exe" },
            { L"Device Manager",              L"drivers hardware devices devmgmt",                  L"devmgmt.msc" },
            { L"Disk Management",             L"partitions format drives diskmgmt",                 L"diskmgmt.msc" },
            { L"Services",                    L"windows background services services.msc",          L"services.msc" },
            { L"Environment Variables",       L"path sysdm system variables env",                   L"rundll32.exe sysdm.cpl,EditEnvironmentVariables" },
            { L"Network Connections",         L"adapters ethernet wifi ncpa.cpl",                   L"ncpa.cpl" },
            { L"Programs and Features",       L"classic uninstall appwiz.cpl",                      L"appwiz.cpl" }
        };
        return kEntries;
    }

    static void launchEntry(const std::wstring& uri) {
        if (uri.rfind(L"rundll32.exe ", 0) == 0) {
            std::wstring args = uri.substr(13);
            ShellExecuteW(nullptr, L"open", L"rundll32.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
        } else {
            ShellExecuteW(nullptr, L"open", uri.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
    }

public:
    std::wstring name() const override { return L"Windows Settings"; }
    void init(AppContext& ctx) override { ctx_ = &ctx; }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (active_chip.has_value() || text.empty()) return;

        std::wstring q = toLower(AppConfig::trim(text));
        if (q.size() < 2) return;

        COLORREF acc = (ctx_ && ctx_->config) ? ctx_->config->accent_color : RGB(96, 165, 250);

        for (const auto& e : entries()) {
            int titleScore = fuzzyScore(q, e.title);
            int kwScore = fuzzyScore(q, e.keywords);
            int best = std::max(titleScore, kwScore > 0 ? (kwScore - 40) : 0);
            if (best <= 0) continue;

            SearchResult r;
            r.id = std::wstring(L"winset:") + e.uri;
            r.title = e.title;
            r.subtitle = L"Windows Settings";
            r.category = L"Settings";
            r.badge = L"SET";
            r.dock_action = e.uri;
            r.score = best + 60;
            r.accent = acc;
            std::wstring uriCopy = e.uri;
            r.on_execute = [uriCopy]() { launchEntry(uriCopy); };
            out.push_back(std::move(r));
        }
    }
};