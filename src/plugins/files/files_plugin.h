#pragma once
#include <windows.h>
#include <filesystem>
#include <thread>
#include <mutex>
#include <vector>
#include "../../core/plugin_api.h"
#include "../../core/config.h"

namespace fs = std::filesystem;

class FilesPlugin : public IPlugin {
    struct FileEntry {
        std::wstring name;
        std::wstring path;
    };

    std::vector<FileEntry> files_;
    std::mutex mtx_;
    AppConfig* cfg_ = nullptr;

public:
    std::wstring name() const override { return L"Files"; }

    void init(AppContext& ctx) override {
        cfg_ = ctx.config;
        triggerIndex(3500);
    }

    void onConfigReload(AppContext& ctx) override {
        cfg_ = ctx.config;
        triggerIndex(100);
    }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        if (trigger == L"f" || trigger == L"file") {
            return ChipInfo{ L"f", L"Files", RGB(251, 191, 36) };
        }
        return std::nullopt;
    }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (active_chip.has_value() && active_chip->trigger != L"f") return;
        if (text.size() < 2 && !active_chip.has_value()) return;

        std::wstring q = toLower(text);
        std::lock_guard<std::mutex> lock(mtx_);
        int hits = 0;
        for (const auto& f : files_) {
            int sc = q.empty() ? 30 : fuzzyScore(q, f.name);
            if (sc > 0) {
                SearchResult r;
                r.id = L"file:" + f.path;
                r.title = f.name;
                r.subtitle = f.path;
                r.category = L"Files";
                r.badge = L"FILE";
                r.shell_path = f.path;
                r.score = sc + 100;
                r.accent = RGB(251, 191, 36);
                std::wstring p = f.path;
                r.on_execute = [p]() {
                    ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                };
                out.push_back(std::move(r));
                if (++hits >= 12) break;
            }
        }
    }

private:
    void triggerIndex(DWORD delayMs) {
        auto folders = cfg_->search_folders;
        std::thread([this, folders, delayMs]() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            Sleep(delayMs);
            std::vector<FileEntry> scanned;
            for (const auto& dir : folders) {
                std::error_code ec;
                if (!fs::exists(dir, ec)) continue;
                for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
                     it != fs::recursive_directory_iterator(); it.increment(ec)) {
                    if (it.depth() > 2) { it.disable_recursion_pending(); continue; }
                    if (scanned.size() >= 4000) break;
                    scanned.push_back({ it->path().filename().wstring(), it->path().wstring() });
                }
            }
            std::lock_guard<std::mutex> lock(mtx_);
            files_ = std::move(scanned);
        }).detach();
    }
};
