#pragma once
#include <windows.h>
#include <shlobj.h>
#include <propkey.h>
#include <propsys.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <vector>
#include "../../core/plugin_api.h"

class AppsPlugin : public IPlugin {
    struct AppEntry {
        std::wstring name;
        std::wstring aumid;
        std::wstring shell_path;
    };

    struct SharedState {
        std::mutex mtx;
        std::vector<AppEntry> apps;
        std::atomic<bool> alive{ true };
        std::atomic<uint64_t> latest_gen{ 0 };
    };

    std::shared_ptr<SharedState> state_ = std::make_shared<SharedState>();

public:
    ~AppsPlugin() override {
        state_->alive.store(false, std::memory_order_release);
    }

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
        std::lock_guard<std::mutex> lock(state_->mtx);
        for (const auto& app : state_->apps) {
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
        auto st = state_;
        uint64_t myGen = st->latest_gen.fetch_add(1, std::memory_order_acq_rel) + 1;
        std::thread([st, delayMs, myGen]() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);

            DWORD waited = 0;
            while (waited < delayMs) {
                if (!st->alive.load(std::memory_order_acquire) ||
                    st->latest_gen.load(std::memory_order_acquire) != myGen) {
                    return;
                }
                DWORD step = std::min<DWORD>(100, delayMs - waited);
                Sleep(step);
                waited += step;
            }
            if (!st->alive.load(std::memory_order_acquire) ||
                st->latest_gen.load(std::memory_order_acquire) != myGen) {
                return;
            }

            indexApps(st, myGen);
        }).detach();
    }

    static void indexApps(const std::shared_ptr<SharedState>& st, uint64_t myGen) {
        HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        std::vector<AppEntry> loaded;
        std::unordered_set<std::wstring> seenAumids;

        IShellItem* pFolder = nullptr;
        if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&pFolder))) && pFolder) {
            IEnumShellItems* pEnum = nullptr;
            if (SUCCEEDED(pFolder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&pEnum))) && pEnum) {
                IShellItem* pItem = nullptr;
                while (pEnum->Next(1, &pItem, nullptr) == S_OK && pItem) {
                    if (!st->alive.load(std::memory_order_acquire) ||
                        st->latest_gen.load(std::memory_order_acquire) != myGen) {
                        pItem->Release();
                        break;
                    }

                    PWSTR pszName = nullptr;
                    PWSTR pszAumid = nullptr;
                    PWSTR pszParse = nullptr;

                    pItem->GetDisplayName(SIGDN_NORMALDISPLAY, &pszName);
                    IShellItem2* pItem2 = nullptr;
                    if (SUCCEEDED(pItem->QueryInterface(IID_PPV_ARGS(&pItem2))) && pItem2) {
                        pItem2->GetString(PKEY_AppUserModel_ID, &pszAumid);
                        pItem2->Release();
                    }
                    pItem->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &pszParse);

                    if (pszName && pszName[0] && pszAumid && pszAumid[0]) {
                        std::wstring aumidLow = toLower(pszAumid);
                        if (seenAumids.insert(aumidLow).second) {
                            AppEntry e;
                            e.name = pszName;
                            e.aumid = pszAumid;
                            std::wstring parsed = pszParse ? std::wstring(pszParse) : L"";
                            bool isFileOnDisk = (!parsed.empty() && GetFileAttributesW(parsed.c_str()) != INVALID_FILE_ATTRIBUTES);
                            e.shell_path = isFileOnDisk ? parsed : (L"shell:AppsFolder\\" + e.aumid);
                            loaded.push_back(std::move(e));
                        }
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
        if (SUCCEEDED(hrCom)) CoUninitialize();

        if (!st->alive.load(std::memory_order_acquire) ||
            st->latest_gen.load(std::memory_order_acquire) != myGen) {
            return;
        }
        std::lock_guard<std::mutex> lock(st->mtx);
        st->apps = std::move(loaded);
    }
};
