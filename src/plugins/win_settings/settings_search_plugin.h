#pragma once
#include "../../core/plugin_api.h"
#include "../../core/config.h"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objbase.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

class SettingsSearchPlugin : public IPlugin {
public:
    ~SettingsSearchPlugin() override {
        if (state_) state_->stop.store(true);
    }

    std::wstring name() const override { return L"SettingsSearch"; }

    void init(AppContext& ctx) override {
        ctx_ = &ctx;
        state_ = std::make_shared<SharedState>();
        buildStaticCatalog();
        startAllTasksEnumeration();
    }

    void onConfigReload(AppContext& ctx) override {
        ctx_ = &ctx;
        if (state_ && !state_->enum_running.load()) {
            startAllTasksEnumeration();
        }
    }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        std::wstring low = toLower(trigger);
        if (low == L"set" || low == L"settings") {
            return ChipInfo{ L"set", L"Settings", RGB(59, 130, 246) };
        }
        return std::nullopt;
    }

    void query(
        const std::wstring& text,
        const std::optional<ChipInfo>& active_chip,
        std::vector<SearchResult>& out_results
    ) override {
        bool isSetChip = active_chip && active_chip->trigger == L"set";
        if (active_chip && !isSetChip) return;

        std::wstring qLow = toLower(text);
        if (!isSetChip && qLow.size() < 2) return;

        // 1. Static catalog (Modern ms-settings + core .msc/.cpl tools)
        scoreEntries(static_entries_, qLow, isSetChip, 0, out_results);

        // 2. Dynamically enumerated Windows All Tasks (Control Panel / Admin)
        if (state_) {
            std::vector<SettingEntry> dynamicCopy;
            {
                std::lock_guard<std::mutex> lk(state_->mu);
                dynamicCopy = state_->dynamic_entries;
            }
            scoreEntries(dynamicCopy, qLow, isSetChip, -25, out_results);
        }
    }

private:
    enum class LaunchKind {
        UriOrExe,
        ShellParseName
    };

    struct SettingEntry {
        std::wstring id;
        std::wstring title;
        std::wstring subtitle;
        std::wstring synonyms;
        std::wstring target;
        std::wstring params;
        std::wstring badge;
        LaunchKind kind = LaunchKind::UriOrExe;
    };

    struct SharedState {
        std::mutex mu;
        std::vector<SettingEntry> dynamic_entries;
        std::unordered_set<std::wstring> static_titles_lower;
        std::atomic<bool> enum_running{ false };
        std::atomic<bool> stop{ false };
    };

    AppContext* ctx_ = nullptr;
    std::vector<SettingEntry> static_entries_;
    std::shared_ptr<SharedState> state_;

    static void executeShellParseName(const std::wstring& parseName) {
        PIDLIST_ABSOLUTE pidl = nullptr;
        HRESULT hr = SHParseDisplayName(parseName.c_str(), nullptr, &pidl, 0, nullptr);
        if (SUCCEEDED(hr) && pidl) {
            SHELLEXECUTEINFOW sei{};
            sei.cbSize = sizeof(sei);
            sei.fMask = SEE_MASK_IDLIST;
            sei.lpIDList = pidl;
            sei.nShow = SW_SHOWNORMAL;
            ShellExecuteExW(&sei);
            CoTaskMemFree(pidl);
        } else {
            ShellExecuteW(nullptr, L"open", parseName.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
    }

    static void executeEntry(const SettingEntry& e) {
        if (e.kind == LaunchKind::ShellParseName) {
            executeShellParseName(e.target);
        } else {
            ShellExecuteW(
                nullptr, L"open",
                e.target.c_str(),
                e.params.empty() ? nullptr : e.params.c_str(),
                nullptr, SW_SHOWNORMAL);
        }
    }

    static void scoreEntries(
        const std::vector<SettingEntry>& entries,
        const std::wstring& qLow,
        bool isSetChip,
        int baseAdjust,
        std::vector<SearchResult>& out
    ) {
        for (const auto& e : entries) {
            int score = 0;
            if (isSetChip && qLow.empty()) {
                score = 450 + baseAdjust;
            } else {
                score = matchWithSynonyms(qLow, e.title, e.synonyms);
                if (score <= 0) continue;
                // Keep weak fuzzy settings matches below exact/prefix App hits in root search
                if (!isSetChip && score < 260) continue;
                score += baseAdjust;
            }

            SearchResult r;
            r.id = e.id;
            r.title = e.title;
            r.subtitle = e.subtitle;
            r.category = L"Settings";
            r.badge = e.badge;
            r.dock_action = (e.kind == LaunchKind::UriOrExe && e.params.empty()) ? e.target : L"";
            r.accent = (e.badge == L"CTL") ? RGB(14, 165, 233) : RGB(59, 130, 246);
            r.score = isSetChip ? (score + 120) : (score - 15);
            SettingEntry copy = e;
            r.on_execute = [copy]() { executeEntry(copy); };
            out.push_back(std::move(r));
        }
    }

    // ==================== BACKGROUND ALL-TASKS ENUMERATOR ====================

    void startAllTasksEnumeration() {
        auto st = state_;
        if (!st) return;
        bool expected = false;
        if (!st->enum_running.compare_exchange_strong(expected, true)) return;

        std::thread([st]() {
            HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            bool shouldUninit = (hrCom == S_OK || hrCom == S_FALSE);

            std::vector<SettingEntry> discovered;
            std::unordered_set<std::wstring> seenLocal;
            {
                std::lock_guard<std::mutex> lk(st->mu);
                seenLocal = st->static_titles_lower;
            }

            PIDLIST_ABSOLUTE pidlFolder = nullptr;
            HRESULT hrParse = SHParseDisplayName(
                L"shell:::{ED7BA470-8E54-465E-825C-99712043E01C}",
                nullptr, &pidlFolder, 0, nullptr);

            if (SUCCEEDED(hrParse) && pidlFolder) {
                IShellFolder* pFolder = nullptr;
                if (SUCCEEDED(SHBindToObject(
                        nullptr, pidlFolder, nullptr,
                        IID_IShellFolder, reinterpret_cast<void**>(&pFolder))) && pFolder) {
                    IEnumIDList* pEnum = nullptr;
                    if (SUCCEEDED(pFolder->EnumObjects(
                            nullptr, SHCONTF_NONFOLDERS | SHCONTF_FOLDERS, &pEnum)) && pEnum) {
                        PITEMID_CHILD pidlChild = nullptr;
                        ULONG fetched = 0;
                        uint32_t seq = 0;

                        while (!st->stop.load() && pEnum->Next(1, &pidlChild, &fetched) == S_OK && fetched == 1) {
                            PIDLIST_ABSOLUTE fullPidl = ILCombine(pidlFolder, pidlChild);
                            CoTaskMemFree(pidlChild);
                            if (!fullPidl) continue;

                            PWSTR pszTitle = nullptr;
                            PWSTR pszParse = nullptr;
                            if (SUCCEEDED(SHGetNameFromIDList(fullPidl, SIGDN_NORMALDISPLAY, &pszTitle)) && pszTitle) {
                                if (SUCCEEDED(SHGetNameFromIDList(fullPidl, SIGDN_DESKTOPABSOLUTEPARSING, &pszParse)) && pszParse) {
                                    std::wstring title(pszTitle);
                                    std::wstring parsePath(pszParse);
                                    std::wstring key = toLower(title);

                                    if (!title.empty() && !parsePath.empty() && seenLocal.insert(key).second) {
                                        SettingEntry entry;
                                        entry.id = L"winset:task:" + std::to_wstring(++seq);
                                        entry.title = std::move(title);
                                        entry.subtitle = L"Control Panel \u00B7 Windows Task";
                                        entry.synonyms = L"control panel settings windows admin task " + key;
                                        entry.target = std::move(parsePath);
                                        entry.badge = L"CTL";
                                        entry.kind = LaunchKind::ShellParseName;
                                        discovered.push_back(std::move(entry));
                                    }
                                }
                            }
                            if (pszTitle) CoTaskMemFree(pszTitle);
                            if (pszParse) CoTaskMemFree(pszParse);
                            CoTaskMemFree(fullPidl);
                        }
                        pEnum->Release();
                    }
                    pFolder->Release();
                }
                CoTaskMemFree(pidlFolder);
            }

            if (!st->stop.load() && !discovered.empty()) {
                std::lock_guard<std::mutex> lk(st->mu);
                st->dynamic_entries = std::move(discovered);
            }

            if (shouldUninit) CoUninitialize();
            st->enum_running.store(false);
        }).detach();
    }

    // ==================== LAYER 1: MODERN SETTINGS + ADMIN TOOLS ====================

    void addUri(const wchar_t* id, const wchar_t* title, const wchar_t* group,
                const wchar_t* uri, const wchar_t* synonyms) {
        SettingEntry e;
        e.id = std::wstring(L"winset:") + id;
        e.title = title;
        e.subtitle = std::wstring(L"Windows Settings \u00B7 ") + group;
        e.synonyms = synonyms;
        e.target = uri;
        e.badge = L"SET";
        e.kind = LaunchKind::UriOrExe;
        state_->static_titles_lower.insert(toLower(e.title));
        static_entries_.push_back(std::move(e));
    }

    void addTool(const wchar_t* id, const wchar_t* title, const wchar_t* subtitle,
                 const wchar_t* target, const wchar_t* params, const wchar_t* synonyms) {
        SettingEntry e;
        e.id = std::wstring(L"winset:tool:") + id;
        e.title = title;
        e.subtitle = subtitle;
        e.synonyms = synonyms;
        e.target = target;
        e.params = params ? params : L"";
        e.badge = L"CTL";
        e.kind = LaunchKind::UriOrExe;
        state_->static_titles_lower.insert(toLower(e.title));
        static_entries_.push_back(std::move(e));
    }

    void buildStaticCatalog() {
        static_entries_.clear();
        state_->static_titles_lower.clear();
        static_entries_.reserve(180);

        // --- System ---
        addUri(L"home", L"Windows Settings", L"Home", L"ms-settings:", L"settings preferences control panel options");
        addUri(L"display", L"Display Settings", L"System", L"ms-settings:display", L"monitor resolution scale scaling brightness screen orientation layout");
        addUri(L"display_adv", L"Advanced Display (Refresh Rate)", L"System", L"ms-settings:display-advanced", L"refresh rate hz 60hz 120hz 144hz display info color depth");
        addUri(L"display_gfx", L"Graphics Settings (GPU Preference)", L"System", L"ms-settings:display-advancedgraphics", L"gpu graphics hardware acceleration high performance power saving game");
        addUri(L"nightlight", L"Night Light", L"System", L"ms-settings:nightlight", L"blue light filter warm screen eye care schedule");
        addUri(L"hdr", L"HDR & Color Profile", L"System", L"ms-settings:display-hdr", L"hdr high dynamic range auto hdr color management");
        addUri(L"sound", L"Sound Settings", L"System", L"ms-settings:sound", L"audio speaker headphones microphone output input volume");
        addUri(L"volmixer", L"Volume Mixer", L"System", L"ms-settings:apps-volume", L"app volume mixer sound per app audio devices");
        addUri(L"sound_dev", L"All Sound Devices", L"System", L"ms-settings:sound-devices", L"audio devices speakers mic enable disable properties");
        addUri(L"notifs", L"Notifications & Actions", L"System", L"ms-settings:notifications", L"alerts banners popups do not disturb toast");
        addUri(L"focus", L"Focus Assist / Do Not Disturb", L"System", L"ms-settings:quiethours", L"focus session dnd quiet hours mute notifications");
        addUri(L"power", L"Power & Battery", L"System", L"ms-settings:powersleep", L"sleep screen timeout battery saver power mode lid");
        addUri(L"battery_use", L"Battery Usage", L"System", L"ms-settings:batterysaver-usagedetails", L"battery drain app power consumption graph");
        addUri(L"battery_saver", L"Energy & Battery Saver", L"System", L"ms-settings:batterysaver-settings", L"low battery power saving threshold");
        addUri(L"storage", L"Storage Settings", L"System", L"ms-settings:storagesense", L"disk space cleanup temporary files free space drive");
        addUri(L"storage_sense", L"Storage Sense", L"System", L"ms-settings:storagepolicies", L"auto cleanup recycle bin temp files schedule");
        addUri(L"disks", L"Disks & Volumes", L"System", L"ms-settings:disksandvolumes", L"partitions format drive volume ssd hdd mount");
        addUri(L"save_locs", L"Where New Content Is Saved", L"System", L"ms-settings:savelocations", L"default save drive apps documents music videos");
        addUri(L"nearby", L"Nearby Sharing", L"System", L"ms-settings:crossdevice", L"share files wifi bluetooth quick share devices");
        addUri(L"multitask", L"Multitasking & Snap Windows", L"System", L"ms-settings:multitasking", L"snap layout alt tab virtual desktops title bar shake");
        addUri(L"activation", L"Activation (Windows License)", L"System", L"ms-settings:activation", L"product key license activate windows edition");
        addUri(L"troubleshoot", L"Troubleshoot Settings", L"System", L"ms-settings:troubleshoot", L"fix problems diagnostics repair audio network");
        addUri(L"recovery", L"Recovery & Reset This PC", L"System", L"ms-settings:recovery", L"reset pc factory restore advanced startup safe mode go back");
        addUri(L"project", L"Projecting to This PC", L"System", L"ms-settings:project", L"miracast wireless display cast screen");
        addUri(L"rdp", L"Remote Desktop", L"System", L"ms-settings:remotedesktop", L"rdp remote access connect pc");
        addUri(L"clipboard_set", L"Windows Clipboard Settings", L"System", L"ms-settings:clipboard", L"clipboard history sync across devices clear");
        addUri(L"about", L"About Your PC (System Specs)", L"System", L"ms-settings:about", L"specs cpu ram processor rename pc windows version bit");

        // --- Bluetooth & Devices ---
        addUri(L"bt", L"Bluetooth & Devices", L"Devices", L"ms-settings:bluetooth", L"pair headphones earbuds mouse keyboard speakers wireless bt");
        addUri(L"devices", L"Connected Devices", L"Devices", L"ms-settings:connecteddevices", L"hardware peripherals dongles audio controllers");
        addUri(L"printers", L"Printers & Scanners", L"Devices", L"ms-settings:printers", L"print queue scanner add printer default");
        addUri(L"phone", L"Mobile Devices / Phone Link", L"Devices", L"ms-settings:mobile-devices", L"android iphone link phone sms sync");
        addUri(L"cameras", L"Cameras", L"Devices", L"ms-settings:camera", L"webcam video camera settings brightness");
        addUri(L"mouse", L"Mouse Settings", L"Devices", L"ms-settings:mousetouchpad", L"cursor speed pointer scroll wheel primary button");
        addUri(L"touchpad", L"Touchpad Settings", L"Devices", L"ms-settings:devices-touchpad", L"trackpad gestures tap scroll sensitivity palm");
        addUri(L"typing", L"Typing & Autocorrect", L"Devices", L"ms-settings:typing", L"spell check text suggestions touch keyboard");
        addUri(L"pen", L"Pen & Windows Ink", L"Devices", L"ms-settings:pen", L"stylus handwriting surface pen");
        addUri(L"autoplay", L"AutoPlay Settings", L"Devices", L"ms-settings:autoplay", L"usb flash drive sd card removable media action");
        addUri(L"usb", L"USB Settings", L"Devices", L"ms-settings:usb", L"usb4 notifications battery saver connection");

        // --- Network & Internet ---
        addUri(L"net_status", L"Network & Internet", L"Network", L"ms-settings:network-status", L"internet connection status online offline diagnostics");
        addUri(L"wifi", L"Wi-Fi Settings", L"Network", L"ms-settings:network-wifi", L"wireless networks ssid password connect wifi");
        addUri(L"wifi_known", L"Manage Known Wi-Fi Networks", L"Network", L"ms-settings:network-wifisettings", L"saved wifi forget network password");
        addUri(L"ethernet", L"Ethernet Settings", L"Network", L"ms-settings:network-ethernet", L"lan wired cable ip address dns");
        addUri(L"vpn", L"VPN Settings", L"Network", L"ms-settings:network-vpn", L"virtual private network add vpn tunnel");
        addUri(L"hotspot", L"Mobile Hotspot", L"Network", L"ms-settings:network-mobilehotspot", L"share internet wifi hotspot tethering");
        addUri(L"airplane", L"Airplane Mode", L"Network", L"ms-settings:network-airplanemode", L"flight mode disable wireless radios");
        addUri(L"proxy", L"Proxy Settings", L"Network", L"ms-settings:network-proxy", L"manual proxy pac script http server");
        addUri(L"dialup", L"Dial-up / Broadband (PPPoE)", L"Network", L"ms-settings:network-dialup", L"pppoe broadband modem connection");
        addUri(L"data_usage", L"Data Usage", L"Network", L"ms-settings:datausage", L"bandwidth network traffic limit metered");
        addUri(L"net_adv", L"Advanced Network Settings", L"Network", L"ms-settings:network-advancedsettings", L"network adapters reset sharing firewall");

        // --- Personalization ---
        addUri(L"pers", L"Personalization", L"Personalization", L"ms-settings:personalization", L"appearance customize look feel");
        addUri(L"bg", L"Background & Wallpaper", L"Personalization", L"ms-settings:personalization-background", L"wallpaper picture slideshow spotlight desktop");
        addUri(L"colors", L"Colors (Dark / Light Mode & Accent)", L"Personalization", L"ms-settings:colors", L"dark mode light mode theme accent color transparency");
        addUri(L"themes", L"Themes & Desktop Icon Settings", L"Personalization", L"ms-settings:themes", L"theme sounds cursor desktop icons this pc");
        addUri(L"lockscreen", L"Lock Screen Settings", L"Personalization", L"ms-settings:lockscreen", L"lockscreen spotlight screen saver widgets");
        addUri(L"start", L"Start Menu Settings", L"Personalization", L"ms-settings:personalization-start", L"start layout pinned recommendations folders");
        addUri(L"taskbar", L"Taskbar Settings", L"Personalization", L"ms-settings:taskbar", L"taskbar alignment autohide widgets tray icons");
        addUri(L"fonts", L"Fonts Settings", L"Personalization", L"ms-settings:fonts", L"install font typeface family typography");
        addUri(L"lighting", L"Dynamic Lighting (RGB)", L"Personalization", L"ms-settings:personalization-lighting", L"rgb led keyboard mouse lighting");

        // --- Apps ---
        addUri(L"apps_list", L"Installed Apps (Uninstall Programs)", L"Apps", L"ms-settings:appsfeatures", L"uninstall remove programs apps software modify repair");
        addUri(L"def_apps", L"Default Apps", L"Apps", L"ms-settings:defaultapps", L"default browser pdf player file associations open with");
        addUri(L"startup_apps", L"Startup Apps", L"Apps", L"ms-settings:startupapps", L"boot programs launch at login disable startup");
        addUri(L"opt_feat", L"Optional Features", L"Apps", L"ms-settings:optionalfeatures", L"openssh wireless display windows features");
        addUri(L"app_alias", L"App Execution Aliases", L"Apps", L"ms-settings:appsforwebsites", L"command line python alias apps for websites");
        addUri(L"offline_maps", L"Offline Maps", L"Apps", L"ms-settings:maps", L"download maps navigation storage");
        addUri(L"video_play", L"Video Playback Settings", L"Apps", L"ms-settings:videoplayback", L"hdr streaming video battery quality");

        // --- Accounts ---
        addUri(L"accounts", L"Your Account & Info", L"Accounts", L"ms-settings:yourinfo", L"microsoft account local account profile picture");
        addUri(L"email_acc", L"Email & Accounts", L"Accounts", L"ms-settings:emailandaccounts", L"add account outlook google work");
        addUri(L"signin", L"Sign-in Options (PIN / Fingerprint / Password)", L"Accounts", L"ms-settings:signinoptions", L"windows hello pin password fingerprint face lock");
        addUri(L"family", L"Family & Other Users", L"Accounts", L"ms-settings:otherusers", L"add user account standard admin guest");
        addUri(L"work", L"Access Work or School", L"Accounts", L"ms-settings:workplace", L"azure ad domain school organization account");
        addUri(L"backup", L"Windows Backup & Sync", L"Accounts", L"ms-settings:backup", L"onedrive sync preferences remember apps");

        // --- Time & Language ---
        addUri(L"datetime", L"Date & Time", L"Time & Language", L"ms-settings:dateandtime", L"clock time zone sync ntp 24 hour");
        addUri(L"lang", L"Language & Region", L"Time & Language", L"ms-settings:regionlanguage", L"display language keyboard layout regional format india");
        addUri(L"region", L"Country & Regional Format", L"Time & Language", L"ms-settings:regionformatting", L"currency date format metric calendar");
        addUri(L"speech", L"Speech Settings", L"Time & Language", L"ms-settings:speech", L"voice recognition text to speech narrator");

        // --- Gaming ---
        addUri(L"gamebar", L"Game Bar", L"Gaming", L"ms-settings:gaming-gamebar", L"xbox game bar overlay record controller");
        addUri(L"captures", L"Captures (Screen Recording)", L"Gaming", L"ms-settings:gaming-gamedvr", L"record gameplay clips fps audio folder");
        addUri(L"gamemode", L"Game Mode", L"Gaming", L"ms-settings:gaming-gamemode", L"optimize gaming performance fps");

        // --- Accessibility ---
        addUri(L"text_size", L"Text Size", L"Accessibility", L"ms-settings:easeofaccess-display", L"font size bigger text readability");
        addUri(L"visual_fx", L"Visual Effects (Animations & Transparency)", L"Accessibility", L"ms-settings:easeofaccess-visualeffects", L"animations transparency scrollbars performance");
        addUri(L"pointer", L"Mouse Pointer & Touch", L"Accessibility", L"ms-settings:easeofaccess-mousepointer", L"cursor size color inverted");
        addUri(L"magnifier", L"Magnifier", L"Accessibility", L"ms-settings:easeofaccess-magnifier", L"zoom screen lens");
        addUri(L"color_flt", L"Color Filters", L"Accessibility", L"ms-settings:easeofaccess-colorfilter", L"grayscale colorblind inverted colors");
        addUri(L"contrast", L"Contrast Themes", L"Accessibility", L"ms-settings:easeofaccess-highcontrast", L"high contrast accessibility theme");
        addUri(L"narrator", L"Narrator", L"Accessibility", L"ms-settings:easeofaccess-narrator", L"screen reader voice");
        addUri(L"captions", L"Captions & Live Captions", L"Accessibility", L"ms-settings:easeofaccess-closedcaptioning", L"subtitles live captions audio");
        addUri(L"acc_audio", L"Mono Audio & Flash Alerts", L"Accessibility", L"ms-settings:easeofaccess-audio", L"mono sound visual alert hearing");
        addUri(L"acc_kb", L"Sticky Keys & On-Screen Keyboard", L"Accessibility", L"ms-settings:easeofaccess-keyboard", L"sticky filter toggle keys print screen snipping");

        // --- Privacy & Security ---
        addUri(L"winsec", L"Windows Security (Defender / Virus)", L"Privacy & Security", L"ms-settings:windowsdefender", L"antivirus defender firewall malware scan protection");
        addUri(L"finddev", L"Find My Device", L"Privacy & Security", L"ms-settings:findmydevice", L"locate lost laptop tracking");
        addUri(L"devmode", L"For Developers (Developer Mode / Sideload)", L"System", L"ms-settings:developers", L"developer mode terminal sudo end task powershell script");
        addUri(L"priv_gen", L"Privacy General", L"Privacy & Security", L"ms-settings:privacy-general", L"advertising id telemetry tracking");
        addUri(L"priv_diag", L"Diagnostics & Feedback", L"Privacy & Security", L"ms-settings:privacy-feedback", L"telemetry diagnostic data delete");
        addUri(L"priv_hist", L"Activity History", L"Privacy & Security", L"ms-settings:privacy-activityhistory", L"clear activity timeline history");
        addUri(L"priv_srch", L"Search Permissions & Indexing", L"Privacy & Security", L"ms-settings:search-permissions", L"safe search cloud content history");
        addUri(L"srch_win", L"Searching Windows (Indexer)", L"Privacy & Security", L"ms-settings:cortana-windowssearch", L"index files classic enhanced exclude folders");
        addUri(L"priv_loc", L"Location Permissions", L"Privacy & Security", L"ms-settings:privacy-location", L"gps location access apps");
        addUri(L"priv_cam", L"Camera Permissions", L"Privacy & Security", L"ms-settings:privacy-webcam", L"webcam privacy allow block apps");
        addUri(L"priv_mic", L"Microphone Permissions", L"Privacy & Security", L"ms-settings:privacy-microphone", L"mic privacy audio input allow block");
        addUri(L"priv_notif", L"Notification Permissions", L"Privacy & Security", L"ms-settings:privacy-notifications", L"app access notifications privacy");
        addUri(L"priv_file", L"File System Permissions", L"Privacy & Security", L"ms-settings:privacy-broadfilesystemaccess", L"folder file access permissions");
        addUri(L"priv_bg", L"Background Apps Privacy", L"Privacy & Security", L"ms-settings:privacy-backgroundapps", L"background execution battery privacy");

        // --- Windows Update ---
        addUri(L"winupd", L"Windows Update", L"Windows Update", L"ms-settings:windowsupdate", L"check for updates patches drivers upgrade");
        addUri(L"winupd_hist", L"Update History", L"Windows Update", L"ms-settings:windowsupdate-history", L"installed updates uninstall kb quality driver");
        addUri(L"winupd_adv", L"Windows Update Advanced Options", L"Windows Update", L"ms-settings:windowsupdate-options", L"pause updates active hours optional updates delivery");
        addUri(L"winupd_opt", L"Optional Updates (Drivers)", L"Windows Update", L"ms-settings:windowsupdate-optionalupdates", L"driver updates firmware optional");
        addUri(L"insider", L"Windows Insider Program", L"Windows Update", L"ms-settings:windowsinsider", L"beta dev canary preview builds");

        // --- Layer 1.5: Essential Control Panel & Administrative Tools (.msc / .cpl) ---
        addTool(L"ctrl", L"Control Panel", L"Windows Classic Control Panel", L"control.exe", L"", L"control panel classic settings");
        addTool(L"env", L"Edit the System Environment Variables", L"System Properties \u00B7 PATH & Variables", L"rundll32.exe", L"sysdm.cpl,EditEnvironmentVariables", L"environment variables path env system user");
        addTool(L"sysprop", L"View Advanced System Settings", L"System Properties (Performance, Virtual Memory)", L"SystemPropertiesAdvanced.exe", L"", L"advanced system settings virtual memory pagefile performance effects");
        addTool(L"devmgmt", L"Device Manager", L"Hardware Drivers & Devices (devmgmt.msc)", L"devmgmt.msc", L"", L"device manager drivers hardware usb gpu audio com ports");
        addTool(L"diskmgmt", L"Create and Format Hard Disk Partitions (Disk Management)", L"Disk Management (diskmgmt.msc)", L"diskmgmt.msc", L"", L"disk management partition format shrink extend drive letter");
        addTool(L"services", L"Services", L"Windows Background Services (services.msc)", L"services.msc", L"", L"services daemon startup automatic manual stop restart");
        addTool(L"eventvwr", L"Event Viewer", L"Windows System & Application Logs (eventvwr.msc)", L"eventvwr.msc", L"", L"event viewer crash logs bsod errors");
        addTool(L"taskschd", L"Task Scheduler", L"Scheduled Tasks & Triggers (taskschd.msc)", L"taskschd.msc", L"", L"task scheduler cron automated jobs startup");
        addTool(L"regedit", L"Registry Editor", L"Windows Registry (regedit.exe)", L"regedit.exe", L"", L"registry editor regedit hkey");
        addTool(L"ncpa", L"View Network Connections", L"Network Adapters (ncpa.cpl)", L"ncpa.cpl", L"", L"network connections adapters wifi ethernet ip dns properties");
        addTool(L"appwiz", L"Programs and Features (Classic Uninstall)", L"Control Panel \u00B7 Uninstall or Change a Program", L"appwiz.cpl", L"", L"programs and features uninstall classic remove software");
        addTool(L"winfeat", L"Turn Windows Features On or Off", L"OptionalFeatures.exe (WSL, Hyper-V, Sandbox)", L"optionalfeatures.exe", L"", L"windows features wsl hyper-v sandbox net framework");
        addTool(L"mmsys", L"Sound Control Panel (Classic)", L"Playback, Recording & Communications (mmsys.cpl)", L"mmsys.cpl", L"", L"sound control panel classic playback recording mic levels");
        addTool(L"powercfg_cpl", L"Edit Power Plan / Power Options", L"Control Panel \u00B7 Power Options (powercfg.cpl)", L"powercfg.cpl", L"", L"power options plan lid button advanced sleep");
        addTool(L"firewall", L"Windows Defender Firewall with Advanced Security", L"Inbound & Outbound Rules (wf.msc)", L"wf.msc", L"", L"firewall rules ports inbound outbound block allow");
        addTool(L"resmon", L"Resource Monitor", L"Live CPU, Disk, Network & Memory (resmon.exe)", L"resmon.exe", L"", L"resource monitor network disk cpu handles");
        addTool(L"perfmon", L"Performance Monitor", L"System Diagnostics & Counters (perfmon.msc)", L"perfmon.msc", L"", L"performance monitor counters diagnostics");
        addTool(L"msinfo", L"System Information", L"Full Hardware & BIOS Details (msinfo32.exe)", L"msinfo32.exe", L"", L"system information bios motherboard specs hardware msinfo32");
        addTool(L"dxdiag", L"DirectX Diagnostic Tool", L"GPU, Sound & DirectX Diagnostics (dxdiag.exe)", L"dxdiag.exe", L"", L"dxdiag directx gpu vram graphics diagnostics");
        addTool(L"cleanmgr", L"Disk Cleanup", L"Clean System & Windows Update Files (cleanmgr.exe)", L"cleanmgr.exe", L"", L"disk cleanup free space recycle bin windows old");
        addTool(L"msconfig", L"System Configuration (Boot & Services)", L"Safe Boot & Startup Config (msconfig.exe)", L"msconfig.exe", L"", L"msconfig safe mode boot timeout startup");
        addTool(L"credman", L"Credential Manager", L"Web & Windows Saved Passwords", L"control.exe", L"/name Microsoft.CredentialManager", L"credential manager passwords vault saved logins");
        addTool(L"inetcpl", L"Internet Options", L"Proxy, Certificates & Connections (inetcpl.cpl)", L"inetcpl.cpl", L"", L"internet options proxy certificates lan settings");
        addTool(L"mouse_cpl", L"Mouse Properties (Classic)", L"Pointer Options & Enhance Precision (main.cpl)", L"main.cpl", L"", L"mouse properties pointer acceleration precision");
        addTool(L"intl_cpl", L"Region Settings (Classic)", L"Formats & Administrative Locale (intl.cpl)", L"intl.cpl", L"", L"region locale utf8 beta administrative formats");
        addTool(L"compmgmt", L"Computer Management", L"Unified Admin Console (compmgmt.msc)", L"compmgmt.msc", L"", L"computer management users disks services event viewer");
        addTool(L"gpedit", L"Edit Group Policy", L"Local Group Policy Editor (gpedit.msc)", L"gpedit.msc", L"", L"group policy gpedit administrative templates");
        addTool(L"certmgr", L"Manage User Certificates", L"Certificate Manager (certmgr.msc)", L"certmgr.msc", L"", L"certificates ssl trust store certmgr");
    }
};
using WinSettingsPlugin = SettingsSearchPlugin;
