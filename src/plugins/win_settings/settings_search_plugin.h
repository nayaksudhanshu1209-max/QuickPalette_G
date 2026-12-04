#pragma once
#include <windows.h>
#include <shellapi.h>
#include <vector>
#include "../../core/plugin_api.h"

class WinSettingsPlugin : public IPlugin {
    struct SettingItem {
        std::wstring title;
        std::wstring uri;
    };

    std::vector<SettingItem> items_ = {
        {L"Display Settings",        L"ms-settings:display"},
        {L"Wi-Fi & Network",         L"ms-settings:network-wifi"},
        {L"Bluetooth & Devices",     L"ms-settings:bluetooth"},
        {L"Sound & Volume",          L"ms-settings:sound"},
        {L"Power & Battery",         L"ms-settings:powersleep"},
        {L"Storage Sense",           L"ms-settings:storagesense"},
        {L"Startup Apps",            L"ms-settings:startupapps"},
        {L"Installed Apps",          L"ms-settings:appsfeatures"},
        {L"Windows Update",          L"ms-settings:windowsupdate"},
        {L"Personalization & Theme", L"ms-settings:personalization"},
        {L"Default Apps",            L"ms-settings:defaultapps"},
        {L"Date & Time",             L"ms-settings:dateandtime"},
        {L"Night Light",             L"ms-settings:nightlight"},
        {L"Privacy & Security",      L"ms-settings:privacy"},
        {L"About PC & Specs",        L"ms-settings:about"}
    };

public:
    std::wstring name() const override { return L"Windows Settings"; }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (active_chip.has_value() || text.empty()) return;
        std::wstring q = toLower(text);

        for (const auto& s : items_) {
            int sc = fuzzyScore(q, s.title);
            if (sc > 0) {
                SearchResult r;
                r.id = L"winset:" + s.uri;
                r.title = s.title;
                r.subtitle = L"Windows Settings (" + s.uri + L")";
                r.category = L"Settings";
                r.badge = L"SET";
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
