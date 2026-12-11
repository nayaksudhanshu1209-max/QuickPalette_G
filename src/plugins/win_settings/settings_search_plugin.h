#pragma once
#include <windows.h>
#include <shellapi.h>
#include <vector>
#include "../../core/plugin_api.h"

class WinSettingsPlugin : public IPlugin {
    struct SettingItem {
        std::wstring title;
        std::wstring uri;
        std::wstring synonyms;
    };

    static const std::vector<SettingItem>& items() {
        static const std::vector<SettingItem> kItems = {
            {L"Display Settings",        L"ms-settings:display",        L"screen monitor resolution brightness scale refresh rate"},
            {L"Wi-Fi & Network",         L"ms-settings:network-wifi",   L"wifi internet network wireless wlan ethernet hotspot connection settings"},
            {L"Bluetooth & Devices",     L"ms-settings:bluetooth",      L"bluetooth headphones earbuds mouse keyboard printer devices"},
            {L"Sound & Volume",          L"ms-settings:sound",          L"sound audio volume speaker microphone mic output input"},
            {L"Power & Battery",         L"ms-settings:powersleep",     L"power battery sleep screen timeout charging energy"},
            {L"Storage Sense",           L"ms-settings:storagesense",   L"storage disk space cleanup drive hdd ssd free space"},
            {L"Startup Apps",            L"ms-settings:startupapps",    L"startup boot autostart login apps"},
            {L"Installed Apps",          L"ms-settings:appsfeatures",   L"uninstall remove programs software apps features"},
            {L"Windows Update",          L"ms-settings:windowsupdate",  L"update patch upgrade security windows"},
            {L"Personalization & Theme", L"ms-settings:personalization",L"wallpaper background theme dark mode colors taskbar"},
            {L"Default Apps",            L"ms-settings:defaultapps",    L"default browser file association open with"},
            {L"Date & Time",             L"ms-settings:dateandtime",    L"clock time date timezone sync"},
            {L"Night Light",             L"ms-settings:nightlight",     L"blue light eye care warm screen night"},
            {L"Privacy & Security",      L"ms-settings:privacy",        L"privacy permissions camera mic location security defender"},
            {L"About PC & Specs",        L"ms-settings:about",          L"specs ram cpu processor system info version windows"}
        };
        return kItems;
    }

public:
    std::wstring name() const override { return L"Windows Settings"; }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (active_chip.has_value() || text.empty()) return;
        std::wstring q = toLower(text);

        for (const auto& s : items()) {
            int sc = matchWithSynonyms(q, s.title, s.synonyms);
            if (sc > 0) {
                SearchResult r;
                r.id = L"winset:" + s.uri;
                r.title = s.title;
                r.subtitle = L"";
                r.category = L"Settings";
                r.badge = L"SET";
                r.dock_action = s.uri;
                r.score = sc + 120;
                r.accent = RGB(148, 163, 184);
                std::wstring uri = s.uri;
                r.on_execute = [uri]() {
                    ShellExecuteW(nullptr, L"open", uri.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                };
                out.push_back(std::move(r));
            }
        }
    }
};
