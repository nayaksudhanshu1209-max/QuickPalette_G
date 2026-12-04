#pragma once
#include <windows.h>
#include <shellapi.h>
#include <vector>
#include "../../core/plugin_api.h"
#include "../../core/config.h"
#include "../../core/shell_utils.h"

class BangsPlugin : public IPlugin {
    AppConfig* cfg_ = nullptr;

    static bool isWellKnownUrl(const std::wstring& s) {
        if (s.find(L' ') != std::wstring::npos) return false;
        std::wstring low = toLower(s);
        if (low.rfind(L"http://", 0) == 0 || low.rfind(L"https://", 0) == 0) return true;
        static const wchar_t* tlds[] = {
            L".com", L".org", L".net", L".in", L".io", L".dev", L".edu", L".gov", L".ai", L".co"
        };
        for (auto* t : tlds) {
            size_t pos = low.find(t);
            if (pos != std::wstring::npos && pos > 1) return true;
        }
        return false;
    }

    // Extracts the root homepage (e.g. "https://www.youtube.com/results?search_query=" -> "https://www.youtube.com/")
    static std::wstring extractHomepage(const std::wstring& url) {
        size_t schemePos = url.find(L"://");
        if (schemePos != std::wstring::npos) {
            size_t pathPos = url.find(L'/', schemePos + 3);
            if (pathPos != std::wstring::npos) {
                return url.substr(0, pathPos + 1);
            }
            return url + L"/";
        }
        size_t pathPos = url.find(L'/');
        if (pathPos != std::wstring::npos) {
            return L"https://" + url.substr(0, pathPos + 1);
        }
        return L"https://" + url + L"/";
    }

public:
    std::wstring name() const override { return L"Bangs & URLs"; }

    void init(AppContext& ctx) override { cfg_ = ctx.config; }
    void onConfigReload(AppContext& ctx) override { cfg_ = ctx.config; }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        if (!cfg_) return std::nullopt;
        for (const auto& b : cfg_->bangs) {
            if (toLower(b.trigger) == trigger) {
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
            for (const auto& b : cfg_->bangs) {
                if (b.trigger == active_chip->trigger) {
                    std::wstring trimmedQ = AppConfig::trim(text);
                    std::wstring homepage = extractHomepage(b.url_template);

                    SearchResult r;
                    r.id = L"bang:" + b.trigger;
                    r.category = L"Web";
                    r.badge = L"WEB";
                    r.score = 1000;
                    r.accent = b.color;

                    if (trimmedQ.empty()) {
                        r.title = L"Open " + b.label + L" Homepage";
                        r.subtitle = homepage;
                        r.on_execute = [homepage]() {
                            ShellExecuteW(nullptr, L"open", homepage.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                        };
                    } else {
                        r.title = L"Search " + b.label + L" for \"" + trimmedQ + L"\"";
                        r.subtitle = b.url_template;
                        std::wstring tmpl = b.url_template;
                        r.on_execute = [tmpl, trimmedQ]() {
                            std::wstring url = tmpl;
                            std::wstring encoded = ShellUtils::urlEncode(trimmedQ);
                            size_t pos = url.find(L"{q}");
                            if (pos != std::wstring::npos) {
                                url.replace(pos, 3, encoded);
                            } else {
                                url += encoded;
                            }
                            if (url.find(L"://") == std::wstring::npos) {
                                url = L"https://" + url;
                            }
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

        // 2. Habit-learned URLs (suggests & ghost-completes domains you open often)
        for (const auto& [domain, count] : cfg_->url_habits) {
            int sc = fuzzyScore(low, domain);
            if (sc > 0) {
                SearchResult r;
                r.id = L"habit:" + domain;
                r.title = domain;
                r.subtitle = L"Open learned URL (visited " + std::to_wstring(count) + L"x)";
                r.category = L"Web";
                r.badge = L"URL";
                r.ghost_text = domain;
                r.score = sc + std::min(count * 25, 300);
                r.accent = RGB(52, 211, 153);
                std::wstring d = domain;
                r.on_execute = [this, d]() {
                    cfg_->url_habits[d]++;
                    cfg_->save();
                    std::wstring url = (d.rfind(L"http", 0) == 0) ? d : (L"https://" + d);
                    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                };
                out.push_back(std::move(r));
            }
        }

        // 3. Direct well-known URL opener + learns habit on Enter
        if (isWellKnownUrl(text)) {
            SearchResult r;
            r.id = L"url:" + low;
            r.title = L"Open " + text;
            r.subtitle = L"Launch in default browser (learns your habit)";
            r.category = L"Web";
            r.badge = L"URL";
            r.score = 750;
            r.accent = RGB(52, 211, 153);
            std::wstring raw = text;
            r.on_execute = [this, raw, low]() {
                std::wstring key = low;
                if (key.rfind(L"https://", 0) == 0) key = key.substr(8);
                else if (key.rfind(L"http://", 0) == 0) key = key.substr(7);
                cfg_->url_habits[key]++;
                cfg_->save();
                std::wstring url = (low.rfind(L"http", 0) == 0) ? raw : (L"https://" + raw);
                ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            };
            out.push_back(std::move(r));
        }
    }
};
