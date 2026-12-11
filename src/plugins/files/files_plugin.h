#pragma once
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include "../../core/plugin_api.h"
#include "../../core/config.h"

namespace fs = std::filesystem;

class FilesPlugin : public IPlugin {
    static constexpr size_t kMaxIndexedFiles = 15000;
    static constexpr int    kMaxScanDepth    = 6;

    struct FileEntry {
        std::wstring name;
        std::wstring path;
        bool is_dir = false;
    };

    struct SharedState {
        std::mutex mtx;
        std::vector<FileEntry> files;
        std::atomic<bool> alive{ true };
        std::atomic<uint64_t> latest_gen{ 0 };
    };

    std::shared_ptr<SharedState> state_ = std::make_shared<SharedState>();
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

    // Fast single-syscall-per-folder Win32 scanner (skips hidden, system & reparse-point junction loops)
    static void scanDirectoryFast(const std::wstring& dir, int depth,
                                  const std::shared_ptr<SharedState>& st, uint64_t myGen,
                                  std::vector<FileEntry>& scanned) {
        if (depth > kMaxScanDepth || scanned.size() >= kMaxIndexedFiles) return;
        if (!st->alive.load(std::memory_order_acquire) ||
            st->latest_gen.load(std::memory_order_acquire) != myGen) {
            return;
        }

        std::wstring base = dir;
        while (!base.empty() && (base.back() == L'\\' || base.back() == L'/')) base.pop_back();
        if (base.empty()) return;

        std::wstring pattern = base + L"\\*";
        WIN32_FIND_DATAW ffd{};
        HANDLE hFind = FindFirstFileExW(
            pattern.c_str(), FindExInfoBasic, &ffd,
            FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH
        );
        if (hFind == INVALID_HANDLE_VALUE) return;

        std::vector<std::wstring> subDirs;
        do {
            if (!st->alive.load(std::memory_order_acquire) ||
                st->latest_gen.load(std::memory_order_acquire) != myGen) {
                break;
            }
            const wchar_t* fname = ffd.cFileName;
            if ((fname[0] == L'.' && fname[1] == L'\0') ||
                (fname[0] == L'.' && fname[1] == L'.' && fname[2] == L'\0')) {
                continue;
            }
            if (ffd.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) {
                continue;
            }

            bool isDir = (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            bool isReparse = (ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
            std::wstring fullPath = base + L"\\" + fname;

            scanned.push_back({ fname, fullPath, isDir });
            if (scanned.size() >= kMaxIndexedFiles) break;

            if (isDir && !isReparse && depth < kMaxScanDepth) {
                subDirs.push_back(std::move(fullPath));
            }
        } while (FindNextFileW(hFind, &ffd));

        FindClose(hFind);

        for (const auto& sub : subDirs) {
            if (scanned.size() >= kMaxIndexedFiles) break;
            scanDirectoryFast(sub, depth + 1, st, myGen, scanned);
        }
    }

public:
    ~FilesPlugin() override {
        state_->alive.store(false, std::memory_order_release);
    }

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

                    std::wstring fname = it->path().filename().wstring();
                    if (prefix.empty() || toLower(fname).rfind(prefix, 0) == 0) {
                        bool isDir = it->is_directory(ec);

                        SearchResult r;
                        r.id = L"path:" + fullPath;
                        r.title = fname;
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
        std::lock_guard<std::mutex> lock(state_->mtx);

        // Score all indexed files and pick the true top 15 by score
        std::vector<std::pair<int, size_t>> ranked;
        ranked.reserve(64);
        for (size_t i = 0; i < state_->files.size(); ++i) {
            int sc = q.empty() ? 30 : fuzzyScore(q, state_->files[i].name);
            if (sc > 0) {
                ranked.push_back({ sc, i });
                if (q.empty() && ranked.size() >= 15) break;
            }
        }

        size_t take = std::min<size_t>(15, ranked.size());
        if (ranked.size() > take) {
            std::partial_sort(ranked.begin(), ranked.begin() + static_cast<ptrdiff_t>(take), ranked.end(),
                [](const auto& a, const auto& b) { return a.first > b.first; });
        }

        for (size_t k = 0; k < take; ++k) {
            const auto& f = state_->files[ranked[k].second];
            SearchResult r;
            r.id = L"file:" + f.path;
            r.title = f.name;
            r.subtitle = f.path;
            r.category = L"Files";
            r.badge = f.is_dir ? L"DIR" : L"FILE";
            r.shell_path = f.path;
            r.score = ranked[k].first + 100;
            r.accent = f.is_dir ? RGB(251, 191, 36) : RGB(56, 189, 248);
            std::wstring p = f.path;
            r.on_execute = [p]() {
                ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            };
            out.push_back(std::move(r));
        }
    }

private:
    void triggerIndex(DWORD delayMs) {
        if (!cfg_) return;
        auto folders = cfg_->search_folders;
        auto st = state_;
        uint64_t myGen = st->latest_gen.fetch_add(1, std::memory_order_acq_rel) + 1;

        std::thread([st, folders, delayMs, myGen]() {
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

            std::vector<FileEntry> scanned;
            scanned.reserve(1024);
            for (const auto& dir : folders) {
                if (scanned.size() >= kMaxIndexedFiles) break;
                scanDirectoryFast(dir, 0, st, myGen, scanned);
            }

            if (!st->alive.load(std::memory_order_acquire) ||
                st->latest_gen.load(std::memory_order_acquire) != myGen) {
                return;
            }
            std::lock_guard<std::mutex> lock(st->mtx);
            st->files = std::move(scanned);
        }).detach();
    }
};
