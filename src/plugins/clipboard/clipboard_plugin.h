#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <mutex>
#include <fstream>
#include <filesystem>
#include <ctime>
#include <cstdint>
#include <algorithm>
#include "../../core/plugin_api.h"
#include "../../core/config.h"
#include "../../core/shell_utils.h"

class ClipboardPlugin : public IPlugin {
    static constexpr size_t kMaxClipChars = 32768; // Cap single clip at 32K chars to keep RAM minimal

    struct ClipEntry {
        uint64_t id = 0;
        int64_t timestamp = 0;
        std::wstring text;
    };

    AppContext* ctx_ = nullptr;
    std::mutex mtx_;
    std::vector<ClipEntry> clips_;
    std::wstring last_self_copy_;
    uint64_t next_id_ = 1;

    static std::filesystem::path getStorePath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"clipboard_history.dat";
    }

    static std::wstring makePreviewLine(const std::wstring& raw) {
        std::wstring out;
        out.reserve(std::min<size_t>(raw.size(), 90));
        bool lastSp = false;
        for (wchar_t c : raw) {
            if (c == L'\r' || c == L'\n' || c == L'\t') c = L' ';
            if (c == L' ') {
                if (!out.empty() && !lastSp) out.push_back(L' ');
                lastSp = true;
            } else if (c >= 32) {
                out.push_back(c);
                lastSp = false;
            }
            if (out.size() >= 76) {
                out += L"...";
                break;
            }
        }
        return AppConfig::trim(out);
    }

    static std::wstring formatMeta(const ClipEntry& e) {
        int64_t now = (int64_t)std::time(nullptr);
        int64_t diff = std::max<int64_t>(0, now - e.timestamp);
        std::wstring age;
        if (diff < 60) age = L"Just now";
        else if (diff < 3600) age = std::to_wstring(diff / 60) + L"m ago";
        else if (diff < 86400) age = std::to_wstring(diff / 3600) + L"h ago";
        else age = std::to_wstring(diff / 86400) + L"d ago";

        return age + L" \u00B7 " + std::to_wstring(e.text.size()) + L" chars";
    }

    template <typename T>
    static void writePod(std::ofstream& f, const T& v) {
        f.write(reinterpret_cast<const char*>(&v), sizeof(T));
    }

    template <typename T>
    static bool readPod(std::ifstream& f, T& v) {
        return static_cast<bool>(f.read(reinterpret_cast<char*>(&v), sizeof(T)));
    }

    void saveLocked() {
        if (!ctx_ || !ctx_->config || !ctx_->config->clipboard_persist) return;
        std::ofstream f(getStorePath(), std::ios::binary | std::ios::trunc);
        if (!f.is_open()) return;

        const char magic[4] = { 'Q', 'P', 'B', '1' };
        f.write(magic, 4);

        uint32_t count = static_cast<uint32_t>(clips_.size());
        writePod(f, count);
        for (const auto& c : clips_) {
            writePod(f, c.id);
            writePod(f, c.timestamp);
            std::string utf8 = AppConfig::toUtf8(c.text);
            uint32_t len = static_cast<uint32_t>(utf8.size());
            writePod(f, len);
            if (len > 0) f.write(utf8.data(), len);
        }
    }

    void loadFromDisk() {
        std::lock_guard<std::mutex> lock(mtx_);
        clips_.clear();
        if (!ctx_ || !ctx_->config || !ctx_->config->clipboard_persist) return;

        std::ifstream f(getStorePath(), std::ios::binary);
        if (!f.is_open()) return;

        char magic[4]{};
        if (!f.read(magic, 4) || magic[0] != 'Q' || magic[1] != 'P' || magic[2] != 'B' || magic[3] != '1')
            return;

        uint32_t count = 0;
        if (!readPod(f, count) || count > 200) return;

        for (uint32_t i = 0; i < count; ++i) {
            ClipEntry e;
            uint32_t len = 0;
            if (!readPod(f, e.id) || !readPod(f, e.timestamp) || !readPod(f, len) || len > 512 * 1024) break;
            std::string utf8(len, '\0');
            if (len > 0 && !f.read(utf8.data(), len)) break;
            e.text = AppConfig::fromUtf8(utf8);
            if (!e.text.empty()) {
                next_id_ = std::max(next_id_, e.id + 1);
                clips_.push_back(std::move(e));
            }
        }

        size_t maxItems = static_cast<size_t>(std::clamp(ctx_->config->clipboard_max_items, 5, 100));
        if (clips_.size() > maxItems) clips_.resize(maxItems);
    }

    void pasteClip(uint64_t clipId) {
        std::wstring textToPaste;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            for (const auto& c : clips_) {
                if (c.id == clipId) {
                    textToPaste = c.text;
                    break;
                }
            }
            if (textToPaste.empty()) return;
            last_self_copy_ = textToPaste;
        }

        if (ctx_ && ctx_->main_hwnd) {
            ShellUtils::copyTextToClipboard(ctx_->main_hwnd, textToPaste);
        }
        ShellUtils::sendPasteAsync(80);
    }

    void deleteClip(uint64_t clipId) {
        {
            std::lock_guard<std::mutex> lock(mtx_);
            clips_.erase(
                std::remove_if(clips_.begin(), clips_.end(),
                    [clipId](const ClipEntry& c) { return c.id == clipId; }),
                clips_.end()
            );
            saveLocked();
        }
        if (ctx_ && ctx_->refresh_results) ctx_->refresh_results();
    }

public:
    std::wstring name() const override { return L"Clipboard History"; }

    void init(AppContext& ctx) override {
        ctx_ = &ctx;
        loadFromDisk();
    }

    void onConfigReload(AppContext& ctx) override {
        ctx_ = &ctx;
        std::lock_guard<std::mutex> lock(mtx_);
        if (!ctx_->config->clipboard_persist) {
            std::error_code ec;
            std::filesystem::remove(getStorePath(), ec);
        } else {
            size_t maxItems = static_cast<size_t>(std::clamp(ctx_->config->clipboard_max_items, 5, 100));
            if (clips_.size() > maxItems) {
                clips_.resize(maxItems);
                saveLocked();
            }
        }
    }

    void onClipboardUpdate(HWND hwnd) override {
        if (!ctx_ || !ctx_->config || !ctx_->config->clipboard_enabled) return;
        if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return;

        std::wstring captured;
        if (OpenClipboard(hwnd)) {
            HANDLE hData = GetClipboardData(CF_UNICODETEXT);
            if (hData) {
                const wchar_t* psz = static_cast<const wchar_t*>(GlobalLock(hData));
                if (psz) {
                    size_t len = wcsnlen(psz, kMaxClipChars);
                    captured.assign(psz, len);
                    GlobalUnlock(hData);
                }
            }
            CloseClipboard();
        }

        if (AppConfig::trim(captured).empty()) return;

        std::lock_guard<std::mutex> lock(mtx_);
        if (!last_self_copy_.empty() && captured == last_self_copy_) {
            last_self_copy_.clear();
            return;
        }

        // Deduplicate: move existing identical clip to the top
        clips_.erase(
            std::remove_if(clips_.begin(), clips_.end(),
                [&](const ClipEntry& c) { return c.text == captured; }),
            clips_.end()
        );

        ClipEntry entry;
        entry.id = next_id_++;
        entry.timestamp = (int64_t)std::time(nullptr);
        entry.text = std::move(captured);
        clips_.insert(clips_.begin(), std::move(entry));

        size_t maxItems = static_cast<size_t>(std::clamp(ctx_->config->clipboard_max_items, 5, 100));
        if (clips_.size() > maxItems) clips_.resize(maxItems);

        saveLocked();
    }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        if (trigger == L"cb") {
            return ChipInfo{ L"cb", L"Clipboard", RGB(52, 211, 153) };
        }
        return std::nullopt;
    }

    void query(const std::wstring& text, const std::optional<ChipInfo>& active_chip,
               std::vector<SearchResult>& out) override {
        if (!ctx_ || !ctx_->config || !ctx_->config->clipboard_enabled) return;

        // Allow typing "clipboard" in normal search to jump straight into cb chip
        if (!active_chip.has_value()) {
            if (text.empty()) return;
            int sc = fuzzyScore(toLower(text), L"Clipboard History");
            if (sc > 0) {
                SearchResult r;
                r.id = L"cb:open";
                r.title = L"Clipboard History";
                r.subtitle = L"Type cb + Space to browse copied text";
                r.category = L"Commands";
                r.badge = L"CB";
                r.score = sc + 180;
                r.keep_open = true;
                r.accent = RGB(52, 211, 153);
                r.on_execute = [this]() {
                    if (ctx_ && ctx_->activate_chip) ctx_->activate_chip(L"cb");
                };
                out.push_back(std::move(r));
            }
            return;
        }

        if (active_chip->trigger != L"cb") return;

        std::vector<ClipEntry> snap;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            snap = clips_;
        }

        std::wstring q = toLower(AppConfig::trim(text));
        if (snap.empty()) {
            SearchResult r;
            r.id = L"cb:empty";
            r.title = L"Clipboard history is empty";
            r.subtitle = L"Copy any text and it will appear here automatically";
            r.category = L"Clipboard";
            r.badge = L"CB";
            r.score = 1000;
            r.keep_open = true;
            r.accent = RGB(52, 211, 153);
            out.push_back(std::move(r));
            return;
        }

        int rank = 2000;
        for (const auto& c : snap) {
            int sc = q.empty() ? rank-- : fuzzyScore(q, c.text);
            if (sc <= 0) continue;

            SearchResult r;
            r.id = L"cb:" + std::to_wstring(c.id);
            r.title = makePreviewLine(c.text);
            r.subtitle = formatMeta(c);
            r.category = L"Clipboard";
            r.badge = L"CB";
            r.score = sc;
            r.keep_open = false;
            r.accent = RGB(52, 211, 153);
            uint64_t cid = c.id;
            r.on_execute = [this, cid]() { pasteClip(cid); };
            r.on_delete  = [this, cid]() { deleteClip(cid); };
            out.push_back(std::move(r));
        }
    }
};
