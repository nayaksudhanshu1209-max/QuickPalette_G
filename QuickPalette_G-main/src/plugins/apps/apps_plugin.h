#pragma once
#include <windows.h>
#include <shlobj.h>
#include <propkey.h>
#include <propsys.h>
#include <thread>
#include <mutex>
#include <vector>
#include "../../core/plugin_api.h"

class AppsPlugin : public IPlugin {
    struct AppEntry {
        std::wstring name;
        std::wstring aumid;
        std::wstring shell_path;
    };

    std::vector<AppEntry> apps_;
    std::mutex mtx_;

public:
    std::wstring name() const override { return L"Apps"; }

    void init(AppContext&) override {
        triggerIndex(2500);
    }

    void onConfigReload(AppContext&) override {
        triggerIndex(50);
    }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        if (trigger == L"app" || trigger == L"a") {
            return ChipInfo{ L"app", L"Apps", RGB(56, 189, 248) };
        }
        return std::nullopt;
    }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (active_chip.has_value() && active_chip->trigger != L"app") return;

        std::wstring q = toLower(text);
        std::lock_guard<std::mutex> lock(mtx_);
        for (const auto& app : apps_) {
            int sc = q.empty() ? 50 : fuzzyScore(q, app.name);
            if (sc > 0) {
                SearchResult r;
                r.id = L"app:" + app.aumid;
                r.title = app.name;
                r.subtitle = L"";
                r.category = L"Apps";
                r.badge = L"APP";
                r.shell_path = app.shell_path;
                std::wstring launchTarget = L"shell:AppsFolder\\" + app.aumid;
                r.dock_action = launchTarget;
                r.score = sc + 200;
                r.accent = RGB(56, 189, 248);
                r.on_execute = [launchTarget]() {
                    ShellExecuteW(nullptr, L"open", L"explorer.exe", launchTarget.c_str(), nullptr, SW_SHOWNORMAL);
                };
                out.push_back(std::move(r));
            }
        }
    }

private:
    void triggerIndex(DWORD delayMs) {
        std::thread([this, delayMs]() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            if (delayMs > 0) Sleep(delayMs);
            indexApps();
        }).detach();
    }

    void indexApps() {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        std::vector<AppEntry> loaded;

        IShellItem* pFolder = nullptr;
        if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&pFolder)))) {
            IEnumShellItems* pEnum = nullptr;
            if (SUCCEEDED(pFolder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&pEnum)))) {
                IShellItem* pItem = nullptr;
                while (pEnum->Next(1, &pItem, nullptr) == S_OK) {
                    PWSTR pszName = nullptr;
                    PWSTR pszAumid = nullptr;
                    PWSTR pszParse = nullptr;

                    pItem->GetDisplayName(SIGDN_NORMALDISPLAY, &pszName);
                    IShellItem2* pItem2 = nullptr;
                    if (SUCCEEDED(pItem->QueryInterface(IID_PPV_ARGS(&pItem2)))) {
                        pItem2->GetString(PKEY_AppUserModel_ID, &pszAumid);
                        pItem2->Release();
                    }
                    pItem->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &pszParse);

                    if (pszName && pszAumid) {
                        AppEntry e;
                        e.name = pszName;
                        e.aumid = pszAumid;
                        // Ensure UWP / Windows prebuilt apps always use a valid shell:AppsFolder\ parsing path
                        std::wstring parsed = pszParse ? std::wstring(pszParse) : L"";
                        bool isFileOnDisk = (!parsed.empty() && GetFileAttributesW(parsed.c_str()) != INVALID_FILE_ATTRIBUTES);
                        e.shell_path = isFileOnDisk ? parsed : (L"shell:AppsFolder\\" + e.aumid);
                        loaded.push_back(std::move(e));
                    }

                    if (pszName) CoTaskMemFree(pszName);
                    if (pszAumid) CoTaskMemFree(pszAumid);
                    if (pszParse) CoTaskMemFree(pszParse);
                    pItem->Release();
                }
                pEnum->Release();
            }
            pFolder->Release();
        }
        CoUninitialize();

        std::lock_guard<std::mutex> lock(mtx_);
        apps_ = std::move(loaded);
    }
};
