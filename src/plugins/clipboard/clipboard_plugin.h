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
    static constexpr size_t kMaxClipChars = 32768; // Cap single text clip at 32K chars to keep RAM minimal

    struct ClipEntry {
        uint64_t id = 0;
        int64_t timestamp = 0;
        bool is_image = false;
        int32_t img_w = 0;
        int32_t img_h = 0;
        uint64_t img_hash = 0;
        std::wstring text;     // Text clip body
        std::wstring img_path; // Full-resolution lossless PNG on disk
    };

    AppContext* ctx_ = nullptr;
    std::mutex mtx_;
    std::vector<ClipEntry> clips_;
    std::wstring last_self_copy_text_;
    uint64_t last_self_copy_img_hash_ = 0;
    uint64_t next_id_ = 1;

    static std::filesystem::path getStorePath() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"clipboard_history.dat";
    }

    static std::filesystem::path getImagesDir() {
        return std::filesystem::path(AppConfig::getExeDir()) / L"clipboard_images";
    }

    static void removeImageFileQuiet(const std::wstring& path) {
        if (path.empty()) return;
        std::error_code ec;
        std::filesystem::remove(std::filesystem::path(path), ec);
    }

    static std::wstring makePreviewLine(const std::wstring& raw, size_t maxLen = 74) {
        std::wstring out;
        out.reserve(std::min<size_t>(raw.size(), maxLen + 8));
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
            if (out.size() >= maxLen) {
                out += L"...";
                break;
            }
        }
        return AppConfig::trim(out);
    }

    static std::wstring formatAge(int64_t ts) {
        int64_t now = static_cast<int64_t>(std::time(nullptr));
        int64_t diff = std::max<int64_t>(0, now - ts);
        if (diff < 60) return L"Just now";
        if (diff < 3600) return std::to_wstring(diff / 60) + L"m ago";
        if (diff < 86400) return std::to_wstring(diff / 3600) + L"h ago";
        return std::to_wstring(diff / 86400) + L"d ago";
    }

    static std::wstring formatMeta(const ClipEntry& e) {
        std::wstring age = formatAge(e.timestamp);
        if (e.is_image) {
            return age + L" \u00B7 " + std::to_wstring(e.img_w) + L"\u00D7" + std::to_wstring(e.img_h) + L" PNG";
        }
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

    static void writeWStr(std::ofstream& f, const std::wstring& ws) {
        std::string utf8 = AppConfig::toUtf8(ws);
        uint32_t len = static_cast<uint32_t>(utf8.size());
        writePod(f, len);
        if (len > 0) f.write(utf8.data(), len);
    }

    static bool readWStr(std::ifstream& f, std::wstring& out, uint32_t maxBytes = 512 * 1024) {
        uint32_t len = 0;
        if (!readPod(f, len) || len > maxBytes) return false;
        std::string utf8(len, '\0');
        if (len > 0 && !f.read(utf8.data(), len)) return false;
        out = AppConfig::fromUtf8(utf8);
        return true;
    }

    void trimToMaxLocked() {
        if (!ctx_ || !ctx_->config) return;
        size_t maxItems = static_cast<size_t>(std::clamp(ctx_->config->clipboard_max_items, 5, 100));
        while (clips_.size() > maxItems) {
            if (clips_.back().is_image) removeImageFileQuiet(clips_.back().img_path);
            clips_.pop_back();
        }
    }

    void saveLocked() {
        if (!ctx_ || !ctx_->config || !ctx_->config->clipboard_persist) return;
        auto target = getStorePath();
        auto tmp = target;
        tmp += L".tmp";

        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f.is_open()) return;

        const char magic[4] = { 'Q', 'P', 'B', '2' };
        f.write(magic, 4);

        uint32_t count = static_cast<uint32_t>(clips_.size());
        writePod(f, count);
        for (const auto& c : clips_) {
            writePod(f, c.id);
            writePod(f, c.timestamp);
            uint8_t isImg = c.is_image ? 1 : 0;
            writePod(f, isImg);
            writePod(f, c.img_w);
            writePod(f, c.img_h);
            writePod(f, c.img_hash);
            writeWStr(f, c.is_image ? c.img_path : c.text);
        }

        f.flush();
        bool ok = f.good();
        f.close();
        if (ok) {
            if (!MoveFileExW(tmp.c_str(), target.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                DeleteFileW(tmp.c_str());
            }
        } else {
            DeleteFileW(tmp.c_str());
        }
    }

    void loadFromDisk() {
        std::lock_guard<std::mutex> lock(mtx_);
        clips_.clear();
        if (!ctx_ || !ctx_->config || !ctx_->config->clipboard_persist) return;

        std::ifstream f(getStorePath(), std::ios::binary);
        if (!f.is_open()) return;

        char magic[4]{};
        if (!f.read(magic, 4) || magic[0] != 'Q' || magic[1] != 'P' || magic[2] != 'B')
            return;

        bool isV1 = (magic[3] == '1');
        bool isV2 = (magic[3] == '2');
        if (!isV1 && !isV2) return;

        uint32_t count = 0;
        if (!readPod(f, count) || count > 200) return;

        for (uint32_t i = 0; i < count; ++i) {
            ClipEntry e;
            if (!readPod(f, e.id) || !readPod(f, e.timestamp)) break;
            if (isV1) {
                if (!readWStr(f, e.text)) break;
                if (!e.text.empty()) {
                    next_id_ = std::max(next_id_, e.id + 1);
                    clips_.push_back(std::move(e));
                }
            } else {
                uint8_t isImg = 0;
                std::wstring payload;
                if (!readPod(f, isImg) || !readPod(f, e.img_w) || !readPod(f, e.img_h) ||
                    !readPod(f, e.img_hash) || !readWStr(f, payload))
                    break;
                e.is_image = (isImg != 0);
                if (e.is_image) {
                    if (ShellUtils::isRealFilePath(payload)) {
                        e.img_path = std::move(payload);
                        next_id_ = std::max(next_id_, e.id + 1);
                        clips_.push_back(std::move(e));
                    }
                } else {
                    if (!payload.empty()) {
                        e.text = std::move(payload);
                        next_id_ = std::max(next_id_, e.id + 1);
                        clips_.push_back(std::move(e));
                    }
                }
            }
        }

        trimToMaxLocked();
    }

    void pasteClip(uint64_t clipId, int delayMs = 45) {
        ClipEntry chosen;
        bool found = false;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            for (const auto& c : clips_) {
                if (c.id == clipId) {
                    chosen = c;
                    found = true;
                    break;
                }
            }
            if (!found) return;
            if (chosen.is_image) {
                last_self_copy_img_hash_ = chosen.img_hash;
            } else {
                last_self_copy_text_ = chosen.text;
            }
        }

        HWND ownerHwnd = (ctx_ && ctx_->main_hwnd) ? ctx_->main_hwnd : nullptr;
        bool copiedOk = chosen.is_image
            ? ShellUtils::copyImageFileToClipboard(ownerHwnd, chosen.img_path)
            : ShellUtils::copyTextToClipboard(ownerHwnd, chosen.text);

        if (!copiedOk) {
            std::lock_guard<std::mutex> lock(mtx_);
            if (chosen.is_image) last_self_copy_img_hash_ = 0;
            else last_self_copy_text_.clear();
            return;
        }
        ShellUtils::sendPasteAsync(delayMs);
    }

    void deleteClip(uint64_t clipId) {
        {
            std::lock_guard<std::mutex> lock(mtx_);
            for (const auto& c : clips_) {
                if (c.id == clipId && c.is_image) removeImageFileQuiet(c.img_path);
            }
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
        if (!ctx_ || !ctx_->config) return;
        std::lock_guard<std::mutex> lock(mtx_);
        if (!ctx_->config->clipboard_persist) {
            std::error_code ec;
            std::filesystem::remove(getStorePath(), ec);
        } else {
            // Reload if user cleared history from Settings
            if (!ShellUtils::isRealFilePath(getStorePath().wstring()) && !clips_.empty()) {
                for (const auto& c : clips_) {
                    if (c.is_image) removeImageFileQuiet(c.img_path);
                }
                clips_.clear();
            } else {
                trimToMaxLocked();
                saveLocked();
            }
        }
    }

    void onClipboardUpdate(HWND hwnd) override {
        if (!ctx_ || !ctx_->config || !ctx_->config->clipboard_enabled) return;

        // 1. Check plain Unicode text first (prevents Word/Excel text copies with bitmap previews from saving as images)
        std::wstring capturedText;
        if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
            if (ShellUtils::openClipboardRetry(hwnd)) {
                HANDLE hData = GetClipboardData(CF_UNICODETEXT);
                if (hData) {
                    const wchar_t* psz = static_cast<const wchar_t*>(GlobalLock(hData));
                    if (psz) {
                        size_t len = wcsnlen(psz, kMaxClipChars);
                        capturedText.assign(psz, len);
                        GlobalUnlock(hData);
                    }
                }
                CloseClipboard();
            }
        }

        if (!AppConfig::trim(capturedText).empty()) {
            std::lock_guard<std::mutex> lock(mtx_);
            if (!last_self_copy_text_.empty() && capturedText == last_self_copy_text_) {
                last_self_copy_text_.clear();
                return;
            }

            clips_.erase(
                std::remove_if(clips_.begin(), clips_.end(),
                    [&](const ClipEntry& c) { return !c.is_image && c.text == capturedText; }),
                clips_.end()
            );

            ClipEntry entry;
            entry.id = next_id_++;
            entry.timestamp = static_cast<int64_t>(std::time(nullptr));
            entry.is_image = false;
            entry.text = std::move(capturedText);
            clips_.insert(clips_.begin(), std::move(entry));

            trimToMaxLocked();
            saveLocked();
            return;
        }

        // 2. Capture full-resolution lossless PNG image (screenshots, browser "Copy Image", Paint, etc.)
        if (ShellUtils::hasClipboardImage()) {
            uint64_t newId = 0;
            {
                std::lock_guard<std::mutex> lock(mtx_);
                newId = next_id_++;
            }

            std::wstring pngPath = (getImagesDir() / (L"cb_" + std::to_wstring(newId) + L".png")).wstring();
            int imgW = 0, imgH = 0;
            uint64_t imgHash = 0;
            if (!ShellUtils::captureClipboardImageToPng(hwnd, pngPath, imgW, imgH, imgHash)) {
                return;
            }

            std::lock_guard<std::mutex> lock(mtx_);
            if (last_self_copy_img_hash_ != 0 && imgHash == last_self_copy_img_hash_) {
                last_self_copy_img_hash_ = 0;
                removeImageFileQuiet(pngPath);
                return;
            }

            // Deduplicate identical images (keep newest timestamp, delete old file)
            for (const auto& c : clips_) {
                if (c.is_image && c.img_hash == imgHash && c.img_w == imgW && c.img_h == imgH) {
                    removeImageFileQuiet(c.img_path);
                }
            }
            clips_.erase(
                std::remove_if(clips_.begin(), clips_.end(),
                    [&](const ClipEntry& c) {
                        return c.is_image && c.img_hash == imgHash && c.img_w == imgW && c.img_h == imgH;
                    }),
                clips_.end()
            );

            ClipEntry entry;
            entry.id = newId;
            entry.timestamp = static_cast<int64_t>(std::time(nullptr));
            entry.is_image = true;
            entry.img_w = imgW;
            entry.img_h = imgH;
            entry.img_hash = imgHash;
            entry.img_path = std::move(pngPath);
            clips_.insert(clips_.begin(), std::move(entry));

            trimToMaxLocked();
            saveLocked();
        }
    }

    // Smart recent-paste suggestion (shown at top when opened from an active text box within 60 seconds)
    std::optional<SearchResult> getRecentClip(int maxAgeSeconds) override {
        if (!ctx_ || !ctx_->config || !ctx_->config->clipboard_enabled) return std::nullopt;

        ClipEntry newest;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (clips_.empty()) return std::nullopt;
            newest = clips_.front();
        }

        int64_t now = static_cast<int64_t>(std::time(nullptr));
        int64_t age = std::max<int64_t>(0, now - newest.timestamp);
        if (age > maxAgeSeconds) return std::nullopt;

        SearchResult r;
        r.id = L"cb:recent";
        r.category = L"Recent Copy";
        r.badge = newest.is_image ? L"IMG" : L"CB";
        r.score = 5000;
        r.keep_open = false;
        r.accent = RGB(52, 211, 153);

        if (newest.is_image) {
            if (!ShellUtils::isRealFilePath(newest.img_path)) return std::nullopt;
            r.title = L"Paste Image (" + std::to_wstring(newest.img_w) + L"\u00D7" + std::to_wstring(newest.img_h) + L")";
            r.subtitle = L"Copied " + std::to_wstring(age) + L"s ago \u00B7 Enter to paste";
            r.preview_image_path = newest.img_path;
            r.shell_path = newest.img_path;
        } else {
            r.title = L"Paste \"" + makePreviewLine(newest.text, 54) + L"\"";
            r.subtitle = L"Copied " + std::to_wstring(age) + L"s ago \u00B7 Enter to paste";
        }

        uint64_t cid = newest.id;
        r.on_execute = [this, cid]() { pasteClip(cid, 85); };
        return r;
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

        if (!active_chip.has_value()) {
            if (text.empty()) return;
            int sc = fuzzyScore(toLower(text), L"Clipboard History");
            if (sc > 0) {
                SearchResult r;
                r.id = L"cb:open";
                r.title = L"Clipboard History";
                r.subtitle = L"Type cb + Space to paste copied text & images";
                r.category = L"Commands";
                r.badge = L"CB";
                r.dock_action = L"internal:clipboard";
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
            r.subtitle = L"Copy any text or screenshot and it will appear here";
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
            int sc = 0;
            if (c.is_image) {
                if (!ShellUtils::isRealFilePath(c.img_path)) continue;
                std::wstring searchable = L"image screenshot png " + std::to_wstring(c.img_w) + L"x" + std::to_wstring(c.img_h);
                sc = q.empty() ? rank-- : fuzzyScore(q, searchable);
            } else {
                sc = q.empty() ? rank-- : fuzzyScore(q, c.text);
            }
            if (sc <= 0) continue;

            SearchResult r;
            r.id = L"cb:" + std::to_wstring(c.id);
            r.category = L"Clipboard";
            r.score = sc;
            r.keep_open = false;
            r.accent = RGB(52, 211, 153);

            if (c.is_image) {
                r.title = L"Image \u00B7 " + std::to_wstring(c.img_w) + L"\u00D7" + std::to_wstring(c.img_h);
                r.subtitle = formatMeta(c);
                r.badge = L"IMG";
                r.preview_image_path = c.img_path;
                r.shell_path = c.img_path;
            } else {
                r.title = makePreviewLine(c.text);
                r.subtitle = formatMeta(c);
                r.badge = L"CB";
            }

            uint64_t cid = c.id;
            r.on_execute = [this, cid]() { pasteClip(cid, 40); };
            r.on_delete  = [this, cid]() { deleteClip(cid); };
            out.push_back(std::move(r));
        }
    }
};
