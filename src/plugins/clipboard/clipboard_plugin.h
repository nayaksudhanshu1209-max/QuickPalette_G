#pragma once
#include "../../core/plugin_api.h"
#include "../../core/config.h"
#include <windows.h>
#include <gdiplus.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class ClipboardPlugin : public IPlugin {
public:
    std::wstring name() const override { return L"Clipboard"; }

    void init(AppContext& ctx) override {
        ctx_ = &ctx;
        base_dir_ = resolveExeDir();
        images_dir_ = base_dir_ + L"\\clipboard_images";
        data_file_ = base_dir_ + L"\\clipboard.dat";

        if (isPersistEnabled()) {
            loadFromDisk();
        }
        enforceMaxItemsLockedAndSave(false);
    }

    void onConfigReload(AppContext& ctx) override {
        ctx_ = &ctx;
        std::lock_guard<std::mutex> lk(mu_);

        if (!isPersistEnabled()) {
            // Keep in-memory clips, remove disk persistence files if persistence was disabled
            std::error_code ec;
            std::filesystem::remove(data_file_, ec);
        } else if (!std::filesystem::exists(data_file_) && !entries_.empty()) {
            // Settings "Clear Clips" removed clipboard.dat externally: clear unpinned items
            clearUnpinnedLocked();
            saveToDiskLocked();
        }

        trimToMaxLocked();
        if (isPersistEnabled()) {
            saveToDiskLocked();
        }
    }

    void clearHistory(bool includePinned = false) {
        std::lock_guard<std::mutex> lk(mu_);
        if (includePinned) {
            for (const auto& e : entries_) {
                if (e.is_image && !e.image_path.empty()) {
                    std::error_code ec;
                    std::filesystem::remove(e.image_path, ec);
                }
            }
            entries_.clear();
            std::error_code ec;
            std::filesystem::remove(data_file_, ec);
        } else {
            clearUnpinnedLocked();
            if (isPersistEnabled()) {
                saveToDiskLocked();
            }
        }
        if (ctx_ && ctx_->refresh_results) ctx_->refresh_results();
    }

    void clearAll() {
        clearHistory(false);
    }

    void onClipboardUpdate(HWND hwnd) override {
        (void)hwnd;
        if (!isEnabled()) return;

        DWORD seq = GetClipboardSequenceNumber();
        if (self_writing_.load()) return;
        if (seq != 0 && seq == last_self_seq_.load()) return;
        if (seq != 0 && seq == last_seen_seq_.load()) return;
        last_seen_seq_.store(seq);

        if (!OpenClipboard(nullptr)) return;

        bool captured = false;

        // 1. Prefer Unicode text if present
        if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
            HANDLE hData = GetClipboardData(CF_UNICODETEXT);
            if (hData) {
                const wchar_t* raw = static_cast<const wchar_t*>(GlobalLock(hData));
                if (raw) {
                    std::wstring text(raw);
                    GlobalUnlock(hData);
                    if (!isOnlyWhitespace(text)) {
                        // Cap extremely large single text entries at 512 KB of chars
                        if (text.size() > 524288) text.resize(524288);
                        CloseClipboard();
                        addTextEntry(std::move(text));
                        captured = true;
                    }
                }
            }
        }

        // 2. Otherwise capture full-resolution bitmap / screenshot as lossless PNG
        if (!captured && (IsClipboardFormatAvailable(CF_BITMAP) || IsClipboardFormatAvailable(CF_DIB))) {
            HBITMAP hBmp = static_cast<HBITMAP>(GetClipboardData(CF_BITMAP));
            if (hBmp) {
                Gdiplus::Bitmap bmp(hBmp, nullptr);
                if (bmp.GetLastStatus() == Gdiplus::Ok && bmp.GetWidth() > 0 && bmp.GetHeight() > 0) {
                    int w = static_cast<int>(bmp.GetWidth());
                    int h = static_cast<int>(bmp.GetHeight());
                    uint64_t hash = computeImageHash(bmp);
                    std::wstring outPath = makeNewImagePath();
                    bool saved = saveBitmapAsPng(bmp, outPath);
                    CloseClipboard();
                    if (saved) {
                        addImageEntry(outPath, w, h, hash);
                    }
                    captured = true;
                }
            }
        }

        if (!captured) {
            CloseClipboard();
        }
    }

    std::optional<SearchResult> getRecentClip(int maxAgeSeconds) override {
        if (!isEnabled() || maxAgeSeconds <= 0) return std::nullopt;

        std::lock_guard<std::mutex> lk(mu_);
        if (entries_.empty()) return std::nullopt;

        // Pick the most recently copied item overall (pinned or unpinned)
        const ClipEntry* newest = nullptr;
        for (const auto& e : entries_) {
            if (!newest || e.timestamp > newest->timestamp) newest = &e;
        }
        if (!newest) return std::nullopt;

        int64_t now = currentUnixSec();
        if (now - newest->timestamp > maxAgeSeconds) return std::nullopt;

        SearchResult r = buildSearchResult(*newest, 640);
        r.category = L"Other";
        r.subtitle = L"Recent Clip (" + formatAge(now - newest->timestamp) + L") \u00B7 Enter to paste";
        return r;
    }

    std::optional<ChipInfo> matchChip(const std::wstring& trigger) const override {
        std::wstring low = toLower(trigger);
        if (low == L"cb" || low == L"clip" || low == L"clipboard") {
            return ChipInfo{ L"cb", L"Clipboard", RGB(16, 185, 129) };
        }
        return std::nullopt;
    }

    void query(
        const std::wstring& text,
        const std::optional<ChipInfo>& active_chip,
        std::vector<SearchResult>& out_results
    ) override {
        if (!active_chip || active_chip->trigger != L"cb") return;

        std::lock_guard<std::mutex> lk(mu_);
        if (entries_.empty()) {
            SearchResult emptyRow;
            emptyRow.id = L"cb:empty";
            emptyRow.title = isEnabled() ? L"Clipboard history is empty" : L"Clipboard history is disabled";
            emptyRow.subtitle = isEnabled()
                ? L"Copy text or take a screenshot \u2014 press Ctrl+P on any clip to pin"
                : L"Enable Clipboard History in Settings \u2192 AI & Clipboard";
            emptyRow.category = L"Clipboard";
            emptyRow.badge = L"CB";
            emptyRow.accent = RGB(16, 185, 129);
            emptyRow.score = 1;
            emptyRow.keep_open = true;
            emptyRow.on_execute = []() {};
            out_results.push_back(std::move(emptyRow));
            return;
        }

        std::wstring qLow = toLower(text);
        int pinnedRank = 0;
        int unpinnedRank = 0;

        // Emit ALL matching clips (unrestricted by max_results; ui_window.h scrolls the viewport)
        for (const auto& entry : entries_) {
            int score = 0;
            if (qLow.empty()) {
                if (entry.pinned) {
                    score = 20000 - pinnedRank++;
                } else {
                    score = 10000 - unpinnedRank++;
                }
            } else {
                int m = 0;
                if (entry.is_image) {
                    std::wstring searchable = L"image screenshot picture png " +
                        std::to_wstring(entry.img_w) + L"x" + std::to_wstring(entry.img_h) +
                        (entry.pinned ? L" pinned pin" : L"");
                    m = fuzzyScore(qLow, searchable);
                } else {
                    std::wstring previewPool = entry.text.size() > 1024 ? entry.text.substr(0, 1024) : entry.text;
                    m = fuzzyScore(qLow, previewPool);
                    if (m == 0 && entry.text.size() > 1024) {
                        std::wstring fullLow = toLower(entry.text);
                        if (fullLow.find(qLow) != std::wstring::npos) m = 240;
                    }
                    if (m == 0 && entry.pinned && (qLow == L"pin" || qLow == L"pinned")) {
                        m = 300;
                    }
                }
                if (m <= 0) continue;
                score = entry.pinned ? (15000 + m) : (5000 + m);
            }

            out_results.push_back(buildSearchResult(entry, score));
        }
    }

private:
    struct ClipEntry {
        uint64_t id = 0;
        int64_t timestamp = 0;
        bool is_image = false;
        bool pinned = false;
        int img_w = 0;
        int img_h = 0;
        uint64_t content_hash = 0;
        std::wstring text;
        std::wstring image_path;
    };

    AppContext* ctx_ = nullptr;
    std::wstring base_dir_;
    std::wstring images_dir_;
    std::wstring data_file_;

    mutable std::mutex mu_;
    std::vector<ClipEntry> entries_;
    uint64_t next_id_ = 1;

    std::atomic<bool> self_writing_{ false };
    std::atomic<DWORD> last_self_seq_{ 0 };
    std::atomic<DWORD> last_seen_seq_{ 0 };

    // ==================== CONFIG HELPERS ====================

    bool isEnabled() const {
        return (!ctx_ || !ctx_->config) ? true : ctx_->config->clipboard_enabled;
    }

    bool isPersistEnabled() const {
        return (!ctx_ || !ctx_->config) ? true : ctx_->config->clipboard_persist;
    }

    size_t maxUnpinnedItems() const {
        int lim = (!ctx_ || !ctx_->config) ? 50 : ctx_->config->clipboard_max_items;
        return static_cast<size_t>((std::max)(5, (std::min)(lim, 200)));
    }

    // ==================== UTILITIES ====================

    static std::wstring resolveExeDir() {
        wchar_t buf[MAX_PATH]{};
        DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
        std::wstring p(buf, len);
        size_t slash = p.find_last_of(L"\\/");
        return (slash != std::wstring::npos) ? p.substr(0, slash) : L".";
    }

    static int64_t currentUnixSec() {
        return std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
    }

    static bool isOnlyWhitespace(const std::wstring& s) {
        for (wchar_t c : s) {
            if (c != L' ' && c != L'\t' && c != L'\r' && c != L'\n') return false;
        }
        return true;
    }

    static uint64_t fnv1aHash(const void* data, size_t len) {
        const auto* bytes = static_cast<const uint8_t*>(data);
        uint64_t h = 14695981039346656037ULL;
        for (size_t i = 0; i < len; ++i) {
            h ^= bytes[i];
            h *= 1099511628211ULL;
        }
        return h;
    }

    static std::string utf8Encode(const std::wstring& ws) {
        if (ws.empty()) return {};
        int sz = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
        if (sz <= 0) return {};
        std::string out(static_cast<size_t>(sz), '\0');
        WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), sz, nullptr, nullptr);
        return out;
    }

    static std::wstring utf8Decode(const std::string& s) {
        if (s.empty()) return {};
        int sz = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        if (sz <= 0) return {};
        std::wstring out(static_cast<size_t>(sz), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), sz);
        return out;
    }

    static std::wstring singleLinePreview(const std::wstring& raw, size_t maxChars = 96) {
        std::wstring out;
        out.reserve((std::min)(raw.size(), maxChars + 4));
        bool lastSpace = true;
        for (wchar_t c : raw) {
            if (c == L'\r' || c == L'\n' || c == L'\t' || c == L' ') {
                if (!lastSpace) {
                    out.push_back(L' ');
                    lastSpace = true;
                }
            } else {
                out.push_back(c);
                lastSpace = false;
            }
            if (out.size() >= maxChars) {
                out += L"\u2026";
                break;
            }
        }
        while (!out.empty() && out.back() == L' ') out.pop_back();
        return out;
    }

    static std::wstring formatAge(int64_t diffSec) {
        if (diffSec < 5) return L"Just now";
        if (diffSec < 60) return std::to_wstring(diffSec) + L"s ago";
        if (diffSec < 3600) return std::to_wstring(diffSec / 60) + L"m ago";
        if (diffSec < 86400) return std::to_wstring(diffSec / 3600) + L"h ago";
        return std::to_wstring(diffSec / 86400) + L"d ago";
    }

    // ==================== GDI+ PNG & DIB HELPERS ====================

    static bool getPngEncoderClsid(CLSID* outClsid) {
        UINT num = 0, size = 0;
        Gdiplus::GetImageEncodersSize(&num, &size);
        if (size == 0) return false;
        std::vector<uint8_t> buf(size);
        auto* pInfo = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
        if (Gdiplus::GetImageEncoders(num, size, pInfo) != Gdiplus::Ok) return false;
        for (UINT i = 0; i < num; ++i) {
            if (pInfo[i].MimeType && wcscmp(pInfo[i].MimeType, L"image/png") == 0) {
                *outClsid = pInfo[i].Clsid;
                return true;
            }
        }
        return false;
    }

    static uint64_t computeImageHash(Gdiplus::Bitmap& bmp) {
        UINT w = bmp.GetWidth();
        UINT h = bmp.GetHeight();
        uint64_t acc = (static_cast<uint64_t>(w) << 32) ^ static_cast<uint64_t>(h);
        UINT stepX = (std::max)(1U, w / 16);
        UINT stepY = (std::max)(1U, h / 16);
        for (UINT y = 0; y < h; y += stepY) {
            for (UINT x = 0; x < w; x += stepX) {
                Gdiplus::Color c;
                if (bmp.GetPixel(static_cast<INT>(x), static_cast<INT>(y), &c) == Gdiplus::Ok) {
                    acc ^= static_cast<uint64_t>(c.GetValue());
                    acc *= 1099511628211ULL;
                }
            }
        }
        return acc;
    }

    std::wstring makeNewImagePath() {
        std::error_code ec;
        std::filesystem::create_directories(images_dir_, ec);
        uint64_t seq = static_cast<uint64_t>(currentUnixSec()) * 1000ULL + (next_id_ + 1);
        return images_dir_ + L"\\clip_" + std::to_wstring(seq) + L".png";
    }

    static bool saveBitmapAsPng(Gdiplus::Bitmap& bmp, const std::wstring& path) {
        CLSID pngClsid{};
        if (!getPngEncoderClsid(&pngClsid)) return false;
        return bmp.Save(path.c_str(), &pngClsid, nullptr) == Gdiplus::Ok;
    }

    // ==================== ENTRY MANAGEMENT ====================

    void sortEntriesLocked() {
        std::stable_sort(entries_.begin(), entries_.end(), [](const ClipEntry& a, const ClipEntry& b) {
            if (a.pinned != b.pinned) return a.pinned > b.pinned;
            return a.timestamp > b.timestamp;
        });
    }

    void trimToMaxLocked() {
        sortEntriesLocked();
        size_t maxUnpinned = maxUnpinnedItems();
        size_t unpinnedCount = 0;
        std::vector<ClipEntry> kept;
        kept.reserve(entries_.size());

        for (auto& e : entries_) {
            if (e.pinned) {
                kept.push_back(std::move(e));
            } else if (unpinnedCount < maxUnpinned) {
                unpinnedCount++;
                kept.push_back(std::move(e));
            } else {
                if (e.is_image && !e.image_path.empty()) {
                    std::error_code ec;
                    std::filesystem::remove(e.image_path, ec);
                }
            }
        }
        entries_ = std::move(kept);
    }

    void clearUnpinnedLocked() {
        std::vector<ClipEntry> kept;
        for (auto& e : entries_) {
            if (e.pinned) {
                kept.push_back(std::move(e));
            } else if (e.is_image && !e.image_path.empty()) {
                std::error_code ec;
                std::filesystem::remove(e.image_path, ec);
            }
        }
        entries_ = std::move(kept);
    }

    void enforceMaxItemsLockedAndSave(bool saveIfPersist) {
        std::lock_guard<std::mutex> lk(mu_);
        trimToMaxLocked();
        if (saveIfPersist && isPersistEnabled()) saveToDiskLocked();
    }

    void addTextEntry(std::wstring text) {
        uint64_t hash = fnv1aHash(text.data(), text.size() * sizeof(wchar_t));
        int64_t now = currentUnixSec();

        std::lock_guard<std::mutex> lk(mu_);
        for (auto& e : entries_) {
            if (!e.is_image && e.content_hash == hash && e.text == text) {
                e.timestamp = now;
                sortEntriesLocked();
                if (isPersistEnabled()) saveToDiskLocked();
                return;
            }
        }

        ClipEntry entry;
        entry.id = next_id_++;
        entry.timestamp = now;
        entry.is_image = false;
        entry.pinned = false;
        entry.content_hash = hash;
        entry.text = std::move(text);

        entries_.push_back(std::move(entry));
        trimToMaxLocked();
        if (isPersistEnabled()) saveToDiskLocked();
    }

    void addImageEntry(const std::wstring& path, int w, int h, uint64_t hash) {
        int64_t now = currentUnixSec();

        std::lock_guard<std::mutex> lk(mu_);
        for (auto& e : entries_) {
            if (e.is_image && e.content_hash == hash && e.img_w == w && e.img_h == h) {
                // Duplicate screenshot: remove new file and bump existing entry
                std::error_code ec;
                std::filesystem::remove(path, ec);
                e.timestamp = now;
                sortEntriesLocked();
                if (isPersistEnabled()) saveToDiskLocked();
                return;
            }
        }

        ClipEntry entry;
        entry.id = next_id_++;
        entry.timestamp = now;
        entry.is_image = true;
        entry.pinned = false;
        entry.img_w = w;
        entry.img_h = h;
        entry.content_hash = hash;
        entry.image_path = path;

        entries_.push_back(std::move(entry));
        trimToMaxLocked();
        if (isPersistEnabled()) saveToDiskLocked();
    }

    void togglePinById(uint64_t id) {
        {
            std::lock_guard<std::mutex> lk(mu_);
            for (auto& e : entries_) {
                if (e.id == id) {
                    e.pinned = !e.pinned;
                    break;
                }
            }
            trimToMaxLocked();
            if (isPersistEnabled()) saveToDiskLocked();
        }
        if (ctx_ && ctx_->refresh_results) ctx_->refresh_results();
    }

    void deleteById(uint64_t id) {
        {
            std::lock_guard<std::mutex> lk(mu_);
            for (auto it = entries_.begin(); it != entries_.end(); ++it) {
                if (it->id == id) {
                    if (it->is_image && !it->image_path.empty()) {
                        std::error_code ec;
                        std::filesystem::remove(it->image_path, ec);
                    }
                    entries_.erase(it);
                    break;
                }
            }
            if (isPersistEnabled()) saveToDiskLocked();
        }
        if (ctx_ && ctx_->refresh_results) ctx_->refresh_results();
    }

    // ==================== PASTE EXECUTION (NO-FOCUS AUTO-PASTE) ====================

    static void triggerCtrlVPasteAsync() {
        std::thread([]() {
            Sleep(85);
            // Release Shift / Alt / Win if still physically held from opening/confirming
            INPUT inputs[6]{};
            int n = 0;
            auto addKey = [&](WORD vk, DWORD flags) {
                inputs[n].type = INPUT_KEYBOARD;
                inputs[n].ki.wVk = vk;
                inputs[n].ki.dwFlags = flags;
                n++;
            };
            addKey(VK_CONTROL, 0);
            addKey('V', 0);
            addKey('V', KEYEVENTF_KEYUP);
            addKey(VK_CONTROL, KEYEVENTF_KEYUP);
            SendInput(static_cast<UINT>(n), inputs, sizeof(INPUT));
        }).detach();
    }

    void pasteTextEntry(const std::wstring& text) {
        self_writing_.store(true);
        if (OpenClipboard(nullptr)) {
            EmptyClipboard();
            size_t bytes = (text.size() + 1) * sizeof(wchar_t);
            HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (hMem) {
                void* dst = GlobalLock(hMem);
                if (dst) {
                    std::memcpy(dst, text.c_str(), bytes);
                    GlobalUnlock(hMem);
                    if (!SetClipboardData(CF_UNICODETEXT, hMem)) {
                        GlobalFree(hMem);
                    }
                } else {
                    GlobalFree(hMem);
                }
            }
            CloseClipboard();
            last_self_seq_.store(GetClipboardSequenceNumber());
        }
        self_writing_.store(false);
        triggerCtrlVPasteAsync();
    }

    void pasteImageEntry(const std::wstring& imagePath) {
        Gdiplus::Bitmap bmp(imagePath.c_str());
        if (bmp.GetLastStatus() != Gdiplus::Ok) return;

        INT w = static_cast<INT>(bmp.GetWidth());
        INT h = static_cast<INT>(bmp.GetHeight());
        if (w <= 0 || h <= 0) return;

        Gdiplus::Rect rect(0, 0, w, h);
        Gdiplus::BitmapData bd{};
        if (bmp.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) {
            return;
        }

        const size_t rowBytes = static_cast<size_t>(w) * 4;
        const size_t imgBytes = rowBytes * static_cast<size_t>(h);
        const size_t totalBytes = sizeof(BITMAPINFOHEADER) + imgBytes;

        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, totalBytes);
        if (!hMem) {
            bmp.UnlockBits(&bd);
            return;
        }

        uint8_t* dst = static_cast<uint8_t*>(GlobalLock(hMem));
        if (!dst) {
            GlobalFree(hMem);
            bmp.UnlockBits(&bd);
            return;
        }

        BITMAPINFOHEADER bih{};
        bih.biSize = sizeof(BITMAPINFOHEADER);
        bih.biWidth = w;
        bih.biHeight = h; // Positive height = standard bottom-up DIB for maximum app compatibility
        bih.biPlanes = 1;
        bih.biBitCount = 32;
        bih.biCompression = BI_RGB;
        bih.biSizeImage = static_cast<DWORD>(imgBytes);
        std::memcpy(dst, &bih, sizeof(bih));

        uint8_t* pixelDst = dst + sizeof(bih);
        const uint8_t* srcBase = static_cast<const uint8_t*>(bd.Scan0);
        for (INT y = 0; y < h; ++y) {
            const uint8_t* srcRow = srcBase + static_cast<ptrdiff_t>(y) * bd.Stride;
            uint8_t* dstRow = pixelDst + static_cast<size_t>(h - 1 - y) * rowBytes;
            std::memcpy(dstRow, srcRow, rowBytes);
        }

        GlobalUnlock(hMem);
        bmp.UnlockBits(&bd);

        self_writing_.store(true);
        if (OpenClipboard(nullptr)) {
            EmptyClipboard();
            if (!SetClipboardData(CF_DIB, hMem)) {
                GlobalFree(hMem);
            }
            CloseClipboard();
            last_self_seq_.store(GetClipboardSequenceNumber());
        } else {
            GlobalFree(hMem);
        }
        self_writing_.store(false);
        triggerCtrlVPasteAsync();
    }

    // ==================== SEARCH RESULT BUILDER ====================

    SearchResult buildSearchResult(const ClipEntry& e, int score) {
        int64_t now = currentUnixSec();
        SearchResult r;
        r.id = L"cb:" + std::to_wstring(e.id);
        r.category = L"Clipboard";
        r.badge = e.pinned ? L"PIN" : (e.is_image ? L"IMG" : L"CB");
        r.accent = e.pinned ? RGB(245, 158, 11) : RGB(16, 185, 129);
        r.score = score;
        r.is_pinned = e.pinned;
        r.keep_open = false;

        std::wstring age = formatAge(now > e.timestamp ? (now - e.timestamp) : 0);
        std::wstring pinTag = e.pinned ? L"Pinned \u00B7 " : L"";

        if (e.is_image) {
            r.title = (e.pinned ? L"\u2605 Image (" : L"Image (") +
                      std::to_wstring(e.img_w) + L"\u00D7" + std::to_wstring(e.img_h) + L")";
            r.subtitle = pinTag + L"PNG Screenshot \u00B7 " + age + L" \u00B7 Ctrl+P pin";
            r.preview_image_path = e.image_path;
            r.shell_path = e.image_path;

            std::wstring pathCopy = e.image_path;
            r.on_execute = [this, pathCopy]() { pasteImageEntry(pathCopy); };
        } else {
            std::wstring prev = singleLinePreview(e.text, 92);
            r.title = e.pinned ? (L"\u2605 " + prev) : prev;
            size_t lines = 1;
            for (wchar_t c : e.text) {
                if (c == L'\n') lines++;
            }
            std::wstring meta = std::to_wstring(e.text.size()) + L" chars";
            if (lines > 1) meta += L", " + std::to_wstring(lines) + L" lines";
            r.subtitle = pinTag + meta + L" \u00B7 " + age + L" \u00B7 Ctrl+P pin";

            std::wstring textCopy = e.text;
            r.on_execute = [this, textCopy]() { pasteTextEntry(textCopy); };
        }

        uint64_t entryId = e.id;
        r.on_pin = [this, entryId]() { togglePinById(entryId); };
        r.on_delete = [this, entryId]() { deleteById(entryId); };
        return r;
    }

    // ==================== PERSISTENCE (QPCB2) ====================

    static void writeU32(std::ofstream& f, uint32_t v) { f.write(reinterpret_cast<const char*>(&v), sizeof(v)); }
    static void writeU64(std::ofstream& f, uint64_t v) { f.write(reinterpret_cast<const char*>(&v), sizeof(v)); }
    static void writeI64(std::ofstream& f, int64_t v)  { f.write(reinterpret_cast<const char*>(&v), sizeof(v)); }
    static void writeI32(std::ofstream& f, int32_t v)  { f.write(reinterpret_cast<const char*>(&v), sizeof(v)); }
    static void writeU8(std::ofstream& f, uint8_t v)   { f.write(reinterpret_cast<const char*>(&v), sizeof(v)); }

    static void writeStr(std::ofstream& f, const std::wstring& ws) {
        std::string u8 = utf8Encode(ws);
        uint32_t len = static_cast<uint32_t>(u8.size());
        writeU32(f, len);
        if (len > 0) f.write(u8.data(), len);
    }

    static bool readU32(std::ifstream& f, uint32_t& v) { return static_cast<bool>(f.read(reinterpret_cast<char*>(&v), sizeof(v))); }
    static bool readU64(std::ifstream& f, uint64_t& v) { return static_cast<bool>(f.read(reinterpret_cast<char*>(&v), sizeof(v))); }
    static bool readI64(std::ifstream& f, int64_t& v)  { return static_cast<bool>(f.read(reinterpret_cast<char*>(&v), sizeof(v))); }
    static bool readI32(std::ifstream& f, int32_t& v)  { return static_cast<bool>(f.read(reinterpret_cast<char*>(&v), sizeof(v))); }
    static bool readU8(std::ifstream& f, uint8_t& v)   { return static_cast<bool>(f.read(reinterpret_cast<char*>(&v), sizeof(v))); }

    static bool readStr(std::ifstream& f, std::wstring& out) {
        uint32_t len = 0;
        if (!readU32(f, len) || len > 4 * 1024 * 1024) return false;
        std::string u8(len, '\0');
        if (len > 0 && !f.read(u8.data(), len)) return false;
        out = utf8Decode(u8);
        return true;
    }

    void saveToDiskLocked() const {
        std::wstring tmpPath = data_file_ + L".tmp";
        std::ofstream f(std::filesystem::path(tmpPath), std::ios::binary | std::ios::trunc);
        if (!f) return;

        const char magic[8] = { 'Q', 'P', 'C', 'B', '2', '\0', '\0', '\0' };
        f.write(magic, 8);
        writeU32(f, static_cast<uint32_t>(entries_.size()));

        for (const auto& e : entries_) {
            writeU64(f, e.id);
            writeI64(f, e.timestamp);
            writeU8(f, e.is_image ? 1 : 0);
            writeU8(f, e.pinned ? 1 : 0);
            writeI32(f, e.img_w);
            writeI32(f, e.img_h);
            writeU64(f, e.content_hash);
            writeStr(f, e.text);
            writeStr(f, e.image_path);
        }
        f.flush();
        f.close();

        MoveFileExW(tmpPath.c_str(), data_file_.c_str(), MOVEFILE_REPLACE_EXISTING);
    }

    void loadFromDisk() {
        std::lock_guard<std::mutex> lk(mu_);
        entries_.clear();

        std::ifstream f(std::filesystem::path(data_file_), std::ios::binary);
        if (!f) return;

        char magic[8]{};
        if (!f.read(magic, 8)) return;
        if (std::memcmp(magic, "QPCB2\0\0\0", 8) != 0) return;

        uint32_t count = 0;
        if (!readU32(f, count) || count > 500) return;

        uint64_t maxId = 0;
        for (uint32_t i = 0; i < count; ++i) {
            ClipEntry e;
            uint8_t isImg = 0, isPin = 0;
            if (!readU64(f, e.id) || !readI64(f, e.timestamp) ||
                !readU8(f, isImg) || !readU8(f, isPin) ||
                !readI32(f, e.img_w) || !readI32(f, e.img_h) ||
                !readU64(f, e.content_hash) ||
                !readStr(f, e.text) || !readStr(f, e.image_path)) {
                break;
            }
            e.is_image = (isImg != 0);
            e.pinned = (isPin != 0);
            if (e.is_image && !std::filesystem::exists(e.image_path)) continue;
            if (e.id > maxId) maxId = e.id;
            entries_.push_back(std::move(e));
        }

        next_id_ = maxId + 1;
        sortEntriesLocked();
    }
};
