#pragma once
#include <windows.h>
#include <shellapi.h>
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
        bool is_dir = false;
    };

    std::vector<FileEntry> files_;
    std::mutex mtx_;
    AppConfig* cfg_ = nullptr;

    static bool isHiddenOrSystem(const std::wstring& path) {
        DWORD attrs = GetFileAttributesW(path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) return false;
        return (attrs & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0;
    }

    static std::wstring cleanPathInput(const std::wstring& raw) {
        std::wstring s = AppConfig::trim(raw);
        if (s.size() >= 2 && s.front() == L'"' && s.back() == L'"') {
            s = AppConfig::trim(s.substr(1, s.size() - 2));
        }
        if (s.find(L'%') != std::wstring::npos) {
            wchar_t buf[MAX_PATH * 2]{};
            DWORD n = ExpandEnvironmentStringsW(s.c_str(), buf, MAX_PATH * 2);
            if (n > 0 && n < MAX_PATH * 2) s = buf;
        }
        return s;
    }

    static bool looksLikePath(const std::wstring& s) {
        if (s.size() >= 3 && iswalpha(s[0]) && s[1] == L':' && (s[2] == L'\\' || s[2] == L'/'))
            return true;
        if (s.size() >= 2 && s[0] == L'\\' && s[1] == L'\\')
            return true;
        return false;
    }

public:
    std::wstring name() const override { return L"Files"; }

    void init(AppContext& ctx) override {
        cfg_ = ctx.config;
        triggerIndex(3500);
    }

    void onConfigReload(AppContext& ctx) override {
        cfg_ = ctx.config;
        triggerIndex(50);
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

        // 1. Direct File or Folder Path Handler (works anytime you type/paste a full path)
        std::wstring cleaned = cleanPathInput(text);
        if (looksLikePath(cleaned)) {
            std::error_code ec;
            fs::path p(cleaned);

            if (fs::exists(p, ec)) {
                bool isDir = fs::is_directory(p, ec);
                std::wstring fullPath = p.lexically_normal().wstring();
                std::wstring display = p.filename().wstring();
                if (display.empty()) display = fullPath;

                SearchResult r;
                r.id = L"path:" + fullPath;
                r.title = (isDir ? L"Open Folder: " : L"Open File: ") + display;
                r.subtitle = fullPath;
                r.category = L"Files";
                r.badge = isDir ? L"DIR" : L"FILE";
                r.shell_path = fullPath;
                r.score = 2000;
                r.accent = isDir ? RGB(251, 191, 36) : RGB(56, 189, 248);
                r.on_execute = [fullPath]() {
                    ShellExecuteW(nullptr, L"open", fullPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                };
                out.push_back(std::move(r));
                return;
            }

            // Partial path autocomplete
            fs::path parent = p.parent_path();
            std::wstring prefix = toLower(p.filename().wstring());
            if (!parent.empty() && fs::exists(parent, ec) && fs::is_directory(parent, ec)) {
                int hits = 0;
                for (auto it = fs::directory_iterator(parent, fs::directory_options::skip_permission_denied, ec);
                     it != fs::directory_iterator(); it.increment(ec)) {
                    std::wstring fullPath = it->path().wstring();
                    if (isHiddenOrSystem(fullPath)) continue;

                    std::wstring name = it->path().filename().wstring();
                    if (prefix.empty() || toLower(name).rfind(prefix, 0) == 0) {
                        bool isDir = it->is_directory(ec);

                        SearchResult r;
                        r.id = L"path:" + fullPath;
                        r.title = name;
                        r.subtitle = fullPath;
                        r.category = L"Files";
                        r.badge = isDir ? L"DIR" : L"FILE";
                        r.shell_path = fullPath;
                        r.ghost_text = fullPath;
                        r.score = 1800 - hits * 10;
                        r.accent = isDir ? RGB(251, 191, 36) : RGB(56, 189, 248);
                        r.on_execute = [fullPath]() {
                            ShellExecuteW(nullptr, L"open", fullPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                        };
                        out.push_back(std::move(r));
                        if (++hits >= 6) break;
                    }
                }
                if (hits > 0) return;
            }
        }

        // 2. Indexed Local File Search -> ONLY when the 'f ' chip is active
        if (!active_chip.has_value() || active_chip->trigger != L"f") return;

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
                r.badge = f.is_dir ? L"DIR" : L"FILE";
                r.shell_path = f.path;
                r.score = sc + 100;
                r.accent = f.is_dir ? RGB(251, 191, 36) : RGB(56, 189, 248);
                std::wstring p = f.path;
                r.on_execute = [p]() {
                    ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                };
                out.push_back(std::move(r));
                if (++hits >= 15) break;
            }
        }
    }

private:
    void triggerIndex(DWORD delayMs) {
        if (!cfg_) return;
        auto folders = cfg_->search_folders;
        std::thread([this, folders, delayMs]() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            if (delayMs > 0) Sleep(delayMs);
            std::vector<FileEntry> scanned;
            for (const auto& dir : folders) {
                std::error_code ec;
                if (!fs::exists(dir, ec)) continue;
                for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
                     it != fs::recursive_directory_iterator(); it.increment(ec)) {
                    std::wstring fullPath = it->path().wstring();
                    bool isDir = it->is_directory(ec);
                    if (isHiddenOrSystem(fullPath)) {
                        if (isDir) it.disable_recursion_pending();
                        continue;
                    }
                    if (it.depth() > 6) {
                        if (isDir) it.disable_recursion_pending();
                        continue;
                    }
                    if (scanned.size() >= 15000) break;
                    scanned.push_back({ it->path().filename().wstring(), fullPath, isDir });
                }
            }
            std::lock_guard<std::mutex> lock(mtx_);
            files_ = std::move(scanned);
        }).detach();
    }
};
