#pragma once
#include <windows.h>
#include <shellapi.h>
#include <vector>
#include "../../core/plugin_api.h"
#include "../../core/config.h"
#include "../../core/shell_utils.h"

class BangsPlugin : public IPlugin {
    AppConfig* cfg_ = nullptr;

    static bool isSafeWebScheme(const std::wstring& url) {
        std::wstring low = toLower(url);
        return (low.rfind(L"http://", 0) == 0 || low.rfind(L"https://", 0) == 0);
    }

    static std::wstring ensureHttpsUrl(const std::wstring& raw) {
        std::wstring s = AppConfig::trim(raw);
        if (s.empty()) return L"";
        if (isSafeWebScheme(s)) return s;
        if (s.find(L"://") != std::wstring::npos) return L""; // Reject non-web schemes
        return L"https://" + s;
    }

    static bool isWellKnownUrl(const std::wstring& s) {
        if (s.size() < 4 || s.find(L' ') != std::wstring::npos) return false;
        std::wstring low = toLower(s);
        if (low.rfind(L"http://", 0) == 0 && low.size() > 7) return true;
        if (low.rfind(L"https://", 0) == 0 && low.size() > 8) return true;
        if (low.find(L"://") != std::wstring::npos) return false;

        // Extract host portion before '/', '?', '#', or ':'
        size_t hostEnd = low.find_first_of(L"/?#:");
        std::wstring host = (hostEnd == std::wstring::npos) ? low : low.substr(0, hostEnd);
        if (host.size() < 4 || host.front() == L'.' || host.back() == L'.') return false;
        for (wchar_t c : host) {
            if (!fastIsAlnum(c) && c != L'.' && c != L'-') return false;
        }

        static const wchar_t* tlds[] = {
            L".com", L".org", L".net", L".in", L".io", L".dev", L".edu", L".gov", L".ai", L".co"
        };
        for (const wchar_t* t : tlds) {
            size_t tLen = wcslen(t);
            if (host.size() > tLen + 1 && host.compare(host.size() - tLen, tLen, t) == 0) {
                if (fastIsAlnum(host[host.size() - tLen - 1])) return true;
            }
        }
        return false;
    }

    static std::wstring extractHomepage(const std::wstring& url) {
        size_t schemePos = url.find(L"://");
        if (schemePos != std::wstring::npos) {
            if (!isSafeWebScheme(url)) return L"";
            size_t pathPos = url.find(L'/', schemePos + 3);
            if (pathPos != std::wstring::npos) return url.substr(0, pathPos + 1);
            return url + L"/";
        }
        size_t pathPos = url.find(L'/');
        if (pathPos != std::wstring::npos) return L"https://" + url.substr(0, pathPos + 1);
        return L"https://" + url + L"/";
    }

public:
    std::wstring name() const override { return L"Bangs & URLs"; }

    void init(AppContext& ctx) override { cfg_ = ctx.config; }
    void onConfigReload(AppContext& ctx) override { cfg_ = ctx.config; }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        if (!cfg_) return std::nullopt;
        std::wstring trigLow = toLower(trigger);
        for (const auto& b : cfg_->bangs) {
            if (toLower(b.trigger) == trigLow) {
                return ChipInfo{ b.trigger, b.label, b.color };
            }
        }
        return std::nullopt;
    }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (!cfg_) return;

        // 1. Active Bang Chip
        if (active_chip.has_value()) {
            std::wstring activeLow = toLower(active_chip->trigger);
            for (const auto& b : cfg_->bangs) {
                if (toLower(b.trigger) == activeLow) {
                    std::wstring trimmedQ = AppConfig::trim(text);
                    std::wstring homepage = extractHomepage(b.url_template);

                    SearchResult r;
                    r.id = L"bang:" + b.trigger;
                    r.subtitle = L"";
                    r.category = L"Web";
                    r.badge = L"WEB";
                    r.score = 1000;
                    r.accent = b.color;

                    if (trimmedQ.empty()) {
                        if (homepage.empty()) return;
                        r.title = L"Open " + b.label + L" Homepage";
                        r.dock_action = homepage;
                        r.on_execute = [homepage]() {
                            ShellExecuteW(nullptr, L"open", homepage.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                        };
                    } else {
                        std::wstring url = b.url_template;
                        std::wstring encoded = ShellUtils::urlEncode(trimmedQ);
                        size_t pos = url.find(L"{q}");
                        if (pos != std::wstring::npos) url.replace(pos, 3, encoded);
                        else url += encoded;
                        url = ensureHttpsUrl(url);
                        if (url.empty()) return;

                        r.title = L"Search " + b.label + L" for \"" + trimmedQ + L"\"";
                        r.dock_action = url;
                        r.on_execute = [url]() {
                            ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                        };
                    }

                    out.push_back(std::move(r));
                    return;
                }
            }
            return;
        }

        if (text.empty()) return;
        std::wstring low = toLower(text);

        // 2. Habit-learned URLs
        for (const auto& [domain, count] : cfg_->url_habits) {
            int sc = fuzzyScore(low, domain);
            if (sc > 0) {
                std::wstring url = ensureHttpsUrl(domain);
                if (url.empty()) continue;

                SearchResult r;
                r.id = L"habit:" + domain;
                r.title = domain;
                r.subtitle = L"";
                r.category = L"Web";
                r.badge = L"URL";
                r.dock_action = url;
                r.ghost_text = domain;
                r.score = sc + std::min(count * 25, 300);
                r.accent = RGB(52, 211, 153);
                std::wstring d = domain;
                r.on_execute = [this, d, url]() {
                    if (cfg_) {
                        cfg_->url_habits[d]++;
                        cfg_->pruneHabits();
                        cfg_->save();
                    }
                    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                };
                out.push_back(std::move(r));
            }
        }

        // 3. Direct well-known URL opener
        if (isWellKnownUrl(text)) {
            std::wstring url = ensureHttpsUrl(text);
            if (url.empty()) return;

            SearchResult r;
            r.id = L"url:" + low;
            r.title = L"Open " + text;
            r.subtitle = L"";
            r.category = L"Web";
            r.badge = L"URL";
            r.dock_action = url;
            r.score = 750;
            r.accent = RGB(52, 211, 153);
            r.on_execute = [this, url, low]() {
                if (cfg_) {
                    std::wstring key = low;
                    if (key.rfind(L"https://", 0) == 0) key = key.substr(8);
                    else if (key.rfind(L"http://", 0) == 0) key = key.substr(7);
                    while (!key.empty() && key.back() == L'/') key.pop_back();
                    if (!key.empty()) {
                        cfg_->url_habits[key]++;
                        cfg_->pruneHabits();
                        cfg_->save();
                    }
                }
                ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            };
            out.push_back(std::move(r));
        }
    }
};
