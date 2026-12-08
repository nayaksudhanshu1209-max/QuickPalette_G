#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <array>
#include <list>
#include <unordered_map>
#include <fstream>
#include <filesystem>
#include <mutex>
#include <algorithm>
#include <cwctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include "config.h"

namespace LineIcons {

    enum class IconKind {
        // Core UI & Generic Icons
        Search,
        Gear,
        Sparkles,
        Chat,
        Clipboard,
        Copy,
        Check,
        Calculator,
        App,
        Folder,
        File,
        FileText,
        Code,
        Image,
        Video,
        Audio,
        Archive,
        Terminal,
        Browser,
        Clock,
        Calendar,
        Sliders,
        Lock,
        Power,
        Battery,
        Refresh,
        Command,
        ArrowRight,
        // Hand-Crafted Brand Line Icons
        BrandEdge,
        BrandChrome,
        BrandFirefox,
        BrandBrave,
        BrandVSCode,
        BrandVisualStudio,
        BrandSpotify,
        BrandDiscord,
        BrandWhatsApp,
        BrandTelegram,
        BrandVLC,
        BrandSteam,
        BrandOBS,
        BrandGitHub,
        BrandWord,
        BrandExcel,
        BrandPowerPoint,
        BrandNotepad,
        BrandNotion,
        BrandObsidian
    };

    inline bool isBrandIcon(IconKind k) {
        return static_cast<int>(k) >= static_cast<int>(IconKind::BrandEdge);
    }

    inline std::wstring toLow(std::wstring s) {
        for (auto& c : s) c = (wchar_t)towlower(c);
        return s;
    }

    inline bool hasAny(const std::wstring& hay, std::initializer_list<const wchar_t*> needles) {
        for (const wchar_t* n : needles) {
            if (hay.find(n) != std::wstring::npos) return true;
        }
        return false;
    }

    inline void addRoundBox(Gdiplus::GraphicsPath& p, float x, float y, float w, float h, float r) {
        float d = std::min(r * 2.0f, std::min(w, h));
        if (d <= 0.5f) {
            p.AddRectangle(Gdiplus::RectF(x, y, w, h));
            return;
        }
        p.AddArc(x, y, d, d, 180, 90);
        p.AddArc(x + w - d, y, d, d, 270, 90);
        p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
        p.AddArc(x, y + h - d, d, d, 90, 90);
        p.CloseFigure();
    }

    inline IconKind resolveForFilePath(const std::wstring& path, const std::wstring& title) {
        if (!path.empty()) {
            DWORD attrs = GetFileAttributesW(path.c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
                return IconKind::Folder;
            }
        }

        std::wstring ref = !path.empty() ? toLow(path) : toLow(title);
        size_t dot = ref.find_last_of(L'.');
        size_t slash = ref.find_last_of(L"\\/");
        if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) {
            return IconKind::File;
        }
        std::wstring ext = ref.substr(dot);

        if (ext == L".png" || ext == L".jpg" || ext == L".jpeg" || ext == L".gif" ||
            ext == L".webp" || ext == L".bmp" || ext == L".svg" || ext == L".ico" || ext == L".heic")
            return IconKind::Image;

        if (ext == L".mp4" || ext == L".mkv" || ext == L".avi" || ext == L".mov" ||
            ext == L".webm" || ext == L".wmv" || ext == L".m4v" || ext == L".flv")
            return IconKind::Video;

        if (ext == L".mp3" || ext == L".wav" || ext == L".flac" || ext == L".ogg" ||
            ext == L".m4a" || ext == L".aac" || ext == L".wma" || ext == L".opus")
            return IconKind::Audio;

        if (ext == L".zip" || ext == L".rar" || ext == L".7z" || ext == L".tar" ||
            ext == L".gz" || ext == L".xz" || ext == L".cab" || ext == L".iso")
            return IconKind::Archive;

        if (ext == L".cpp" || ext == L".c" || ext == L".h" || ext == L".hpp" || ext == L".cs" ||
            ext == L".py" || ext == L".js" || ext == L".ts" || ext == L".jsx" || ext == L".tsx" ||
            ext == L".rs" || ext == L".go" || ext == L".java" || ext == L".kt" || ext == L".html" ||
            ext == L".css" || ext == L".json" || ext == L".xml" || ext == L".yaml" || ext == L".yml" ||
            ext == L".toml" || ext == L".cmake" || ext == L".sh" || ext == L".bat" || ext == L".ps1" ||
            ext == L".sql" || ext == L".php")
            return IconKind::Code;

        if (ext == L".doc" || ext == L".docx") return IconKind::BrandWord;
        if (ext == L".xls" || ext == L".xlsx" || ext == L".csv") return IconKind::BrandExcel;
        if (ext == L".ppt" || ext == L".pptx") return IconKind::BrandPowerPoint;

        if (ext == L".txt" || ext == L".md" || ext == L".pdf" || ext == L".rtf" ||
            ext == L".log" || ext == L".ini" || ext == L".cfg" || ext == L".epub")
            return IconKind::FileText;

        if (ext == L".exe" || ext == L".msi" || ext == L".lnk")
            return IconKind::App;

        return IconKind::File;
    }

    // Resolves brand line icon (when allowBrand=true) or generic vector line icon
    inline IconKind resolve(const std::wstring& category,
                            const std::wstring& badge,
                            const std::wstring& title,
                            const std::wstring& shell_path,
                            bool allowBrand = true) {
        std::wstring cat = toLow(category);
        std::wstring bdg = toLow(badge);
        std::wstring t   = toLow(title);
        std::wstring sp  = toLow(shell_path);

        if (cat == L"clipboard" || bdg == L"cb") return IconKind::Clipboard;
        if (cat == L"recent chats" || bdg == L"chat") return IconKind::Chat;
        if (cat == L"quick answer" || bdg.find(L'?') != std::wstring::npos) return IconKind::Sparkles;
        if (cat == L"calculator" || bdg == L"=") return IconKind::Calculator;
        if (cat == L"power plans" || bdg == L"pwr") return IconKind::Battery;
        if (cat == L"web" || bdg == L"web") return IconKind::Browser;
        if (cat == L"files" || bdg == L"file") {
            IconKind fk = resolveForFilePath(shell_path, title);
            if (!allowBrand && isBrandIcon(fk)) return IconKind::FileText;
            return fk;
        }

        if (cat == L"settings" || bdg == L"set") {
            if (hasAny(t, { L"power", L"battery", L"sleep" })) return IconKind::Battery;
            if (hasAny(t, { L"sound", L"audio", L"volume", L"mic" })) return IconKind::Audio;
            if (hasAny(t, { L"security", L"privacy", L"lock", L"firewall", L"defender", L"password" })) return IconKind::Lock;
            if (hasAny(t, { L"time", L"clock", L"date" })) return IconKind::Clock;
            if (hasAny(t, { L"network", L"wi-fi", L"wifi", L"ethernet", L"proxy", L"vpn" })) return IconKind::Browser;
            if (hasAny(t, { L"update", L"recovery", L"reset" })) return IconKind::Refresh;
            return IconKind::Sliders;
        }

        if (cat == L"commands" || bdg == L"cmd" || bdg == L"cfg") {
            if (bdg == L"cfg" || hasAny(t, { L"quickpalette settings", L"settings" })) return IconKind::Gear;
            if (hasAny(t, { L"clipboard" })) return IconKind::Clipboard;
            if (hasAny(t, { L"ask ai", L"ask" })) return IconKind::Sparkles;
            if (hasAny(t, { L"lock", L"sign out" })) return IconKind::Lock;
            if (hasAny(t, { L"shutdown", L"shut down", L"restart", L"sleep", L"hibernate", L"quit", L"exit" })) return IconKind::Power;
            if (hasAny(t, { L"refresh", L"reload", L"reindex" })) return IconKind::Refresh;
            if (hasAny(t, { L"command prompt", L"cmd", L"powershell", L"terminal", L"wt.exe" })) return IconKind::Terminal;
            if (hasAny(t, { L"notepad", L"note" })) return allowBrand ? IconKind::BrandNotepad : IconKind::FileText;
            if (hasAny(t, { L"task manager", L"control" })) return IconKind::Sliders;
            return IconKind::Command;
        }

        // Brand Vector Pack matching (checks both title and executable/shell path)
        if (allowBrand) {
            std::wstring combined = t + L" " + sp;
            if (hasAny(combined, { L"microsoft edge", L"msedge", L"edge" }) && !hasAny(t, { L"knowledge", L"ledge" }))
                return IconKind::BrandEdge;
            if (hasAny(combined, { L"google chrome", L"chrome.exe", L"chromium" }) || t == L"chrome")
                return IconKind::BrandChrome;
            if (hasAny(combined, { L"firefox", L"zen browser", L"librewolf" }))
                return IconKind::BrandFirefox;
            if (hasAny(combined, { L"brave" }))
                return IconKind::BrandBrave;
            if (hasAny(combined, { L"visual studio code", L"vscode", L"code.exe" }))
                return IconKind::BrandVSCode;
            if (hasAny(combined, { L"visual studio", L"devenv.exe" }))
                return IconKind::BrandVisualStudio;
            if (hasAny(combined, { L"spotify" }))
                return IconKind::BrandSpotify;
            if (hasAny(combined, { L"discord" }))
                return IconKind::BrandDiscord;
            if (hasAny(combined, { L"whatsapp" }))
                return IconKind::BrandWhatsApp;
            if (hasAny(combined, { L"telegram" }))
                return IconKind::BrandTelegram;
            if (hasAny(combined, { L"vlc" }))
                return IconKind::BrandVLC;
            if (hasAny(combined, { L"steam" }))
                return IconKind::BrandSteam;
            if (hasAny(combined, { L"obs studio", L"obs64", L"obs32" }))
                return IconKind::BrandOBS;
            if (hasAny(combined, { L"github" }))
                return IconKind::BrandGitHub;
            if (hasAny(combined, { L"microsoft word", L"winword" }) || t == L"word")
                return IconKind::BrandWord;
            if (hasAny(combined, { L"microsoft excel", L"excel.exe" }) || t == L"excel")
                return IconKind::BrandExcel;
            if (hasAny(combined, { L"powerpoint", L"powerpnt" }))
                return IconKind::BrandPowerPoint;
            if (hasAny(combined, { L"notepad" }))
                return IconKind::BrandNotepad;
            if (hasAny(combined, { L"notion" }))
                return IconKind::BrandNotion;
            if (hasAny(combined, { L"obsidian" }))
                return IconKind::BrandObsidian;
        }

        // Generic category/app icons
        if (hasAny(t, { L"calculator", L"calc" })) return IconKind::Calculator;
        if (hasAny(t, { L"calendar" })) return IconKind::Calendar;
        if (hasAny(t, { L"clock", L"alarm", L"timer" })) return IconKind::Clock;
        if (hasAny(t, { L"explorer", L"files", L"folder" })) return IconKind::Folder;
        if (hasAny(t, { L"settings", L"control panel", L"device manager", L"task manager", L"registry" })) return IconKind::Sliders;
        if (hasAny(t, { L"git", L"sublime", L"cursor", L"android studio", L"cmake", L"code", L"ide" })) return IconKind::Code;
        if (hasAny(t, { L"terminal", L"powershell", L"command prompt", L"cmd", L"bash", L"wsl", L"wt.exe" })) return IconKind::Terminal;
        if (hasAny(t, { L"chrome", L"edge", L"firefox", L"brave", L"opera", L"browser", L"vivaldi", L"arc" })) return IconKind::Browser;
        if (hasAny(t, { L"dolby", L"audio", L"music", L"sound", L"audacity", L"spotify" })) return IconKind::Audio;
        if (hasAny(t, { L"media player", L"vlc", L"mpv", L"video", L"movies", L"camera", L"obs", L"premiere", L"davinci" })) return IconKind::Video;
        if (hasAny(t, { L"photo", L"paint", L"gallery", L"snip", L"photoshop", L"gimp", L"figma" })) return IconKind::Image;
        if (hasAny(t, { L"notepad", L"word", L"onenote", L"notes", L"acrobat", L"pdf", L"reader", L"obsidian" })) return IconKind::FileText;
        if (hasAny(t, { L"security", L"defender", L"firewall", L"policy", L"bitlocker", L"vpn" })) return IconKind::Lock;
        if (hasAny(t, { L"winrar", L"7-zip", L"7z", L"zip" })) return IconKind::Archive;

        return IconKind::App;
    }

    inline IconKind resolveForDockAction(const std::wstring& label, const std::wstring& action) {
        std::wstring act = toLow(action);
        if (act == L"internal:ask")       return IconKind::Sparkles;
        if (act == L"internal:clipboard") return IconKind::Clipboard;
        if (act == L"internal:settings")  return IconKind::Gear;
        if (act == L"internal:lock")      return IconKind::Lock;
        if (act == L"internal:quit")      return IconKind::Power;
        if (act.find(L"://") != std::wstring::npos) return IconKind::Browser;
        return resolve(L"Apps", L"APP", label, action, true);
    }

    inline std::wstring friendlyTypeLabel(const std::wstring& category, const std::wstring& badge) {
        std::wstring cat = toLow(category);
        if (cat == L"apps") return L"App";
        if (cat == L"files") return L"File";
        if (cat == L"settings") return L"Setting";
        if (cat == L"commands") return L"Command";
        if (cat == L"power plans") return L"Power";
        if (cat == L"web") return L"Web";
        if (cat == L"calculator") return L"Calc";
        if (cat == L"quick answer") return L"Ask AI";
        if (cat == L"recent chats") return L"";
        if (cat == L"clipboard") return L"Clip";
        return category.empty() ? badge : category;
    }

    // Draws a crisp vector line icon inside [x, y, size, size] using a 16x16 coordinate grid
    inline void draw(Gdiplus::Graphics& g, IconKind kind, float x, float y, float size,
                     const Gdiplus::Color& color, float strokePx = 1.45f) {
        const float s = size / 16.0f;
        auto px = [&](float v) { return x + v * s; };
        auto py = [&](float v) { return y + v * s; };

        Gdiplus::Pen pen(color, std::max(1.1f, strokePx * (size / 16.0f)));
        pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        Gdiplus::SolidBrush dotBr(color);

        switch (kind) {
        case IconKind::Search:
            g.DrawEllipse(&pen, px(2.0f), py(2.0f), 9.2f * s, 9.2f * s);
            g.DrawLine(&pen, px(10.0f), py(10.0f), px(14.0f), py(14.0f));
            break;

        case IconKind::Gear: {
            g.DrawEllipse(&pen, px(5.4f), py(5.4f), 5.2f * s, 5.2f * s);
            g.DrawEllipse(&pen, px(3.0f), py(3.0f), 10.0f * s, 10.0f * s);
            for (int k = 0; k < 8; ++k) {
                float a = k * 0.78539816f;
                float c = std::cos(a), sn = std::sin(a);
                g.DrawLine(&pen, px(8.0f + c * 5.0f), py(8.0f + sn * 5.0f),
                                 px(8.0f + c * 6.8f), py(8.0f + sn * 6.8f));
            }
            break;
        }
        case IconKind::Sparkles: {
            Gdiplus::PointF star[8] = {
                { px(8.0f),  py(1.5f) }, { px(9.6f),  py(6.4f) },
                { px(14.5f), py(8.0f) }, { px(9.6f),  py(9.6f) },
                { px(8.0f),  py(14.5f)}, { px(6.4f),  py(9.6f) },
                { px(1.5f),  py(8.0f) }, { px(6.4f),  py(6.4f) }
            };
            g.DrawPolygon(&pen, star, 8);
            g.DrawLine(&pen, px(13.0f), py(2.0f), px(13.0f), py(4.0f));
            g.DrawLine(&pen, px(12.0f), py(3.0f), px(14.0f), py(3.0f));
            break;
        }
        case IconKind::Chat: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(1.8f), py(2.2f), 12.4f * s, 9.2f * s, 3.0f * s);
            g.DrawPath(&pen, &p);
            Gdiplus::PointF tail[3] = {
                { px(4.5f), py(11.4f) }, { px(3.2f), py(14.2f) }, { px(7.2f), py(11.4f) }
            };
            g.DrawLines(&pen, tail, 3);
            g.DrawLine(&pen, px(5.0f), py(5.8f), px(11.0f), py(5.8f));
            g.DrawLine(&pen, px(5.0f), py(8.4f), px(9.0f),  py(8.4f));
            break;
        }
        case IconKind::Clipboard: {
            Gdiplus::GraphicsPath board;
            addRoundBox(board, px(3.0f), py(3.2f), 10.0f * s, 11.2f * s, 1.8f * s);
            g.DrawPath(&pen, &board);
            Gdiplus::GraphicsPath clip;
            addRoundBox(clip, px(5.4f), py(1.6f), 5.2f * s, 2.8f * s, 1.0f * s);
            g.DrawPath(&pen, &clip);
            g.DrawLine(&pen, px(5.5f), py(7.4f),  px(10.5f), py(7.4f));
            g.DrawLine(&pen, px(5.5f), py(10.2f), px(9.5f),  py(10.2f));
            break;
        }
        case IconKind::Copy: {
            Gdiplus::GraphicsPath front;
            addRoundBox(front, px(5.2f), py(5.2f), 8.6f * s, 8.8f * s, 1.6f * s);
            g.DrawPath(&pen, &front);
            Gdiplus::PointF back[4] = {
                { px(10.6f), py(5.0f) }, { px(10.6f), py(2.4f) },
                { px(2.4f),  py(2.4f) }, { px(2.4f),  py(10.8f) }
            };
            g.DrawLines(&pen, back, 4);
            g.DrawLine(&pen, px(2.4f), py(10.8f), px(5.0f), py(10.8f));
            break;
        }
        case IconKind::Check: {
            Gdiplus::PointF chk[3] = {
                { px(3.0f), py(8.4f) }, { px(6.4f), py(11.8f) }, { px(13.2f), py(4.4f) }
            };
            g.DrawLines(&pen, chk, 3);
            break;
        }
        case IconKind::Calculator: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(2.8f), py(1.5f), 10.4f * s, 13.0f * s, 2.0f * s);
            g.DrawPath(&pen, &p);
            g.DrawLine(&pen, px(5.0f), py(4.6f), px(11.0f), py(4.6f));
            float r = 0.85f * s;
            for (int row = 0; row < 3; ++row) {
                for (int col = 0; col < 3; ++col) {
                    g.FillEllipse(&dotBr, px(5.0f + col * 2.6f) - r, py(7.6f + row * 2.3f) - r, r * 2, r * 2);
                }
            }
            break;
        }
        case IconKind::App: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(2.0f), py(2.2f), 12.0f * s, 11.6f * s, 2.2f * s);
            g.DrawPath(&pen, &p);
            g.DrawLine(&pen, px(2.2f), py(5.8f), px(13.8f), py(5.8f));
            float r = 0.7f * s;
            g.FillEllipse(&dotBr, px(4.4f) - r, py(4.0f) - r, r * 2, r * 2);
            g.FillEllipse(&dotBr, px(6.8f) - r, py(4.0f) - r, r * 2, r * 2);
            break;
        }
        case IconKind::Folder: {
            Gdiplus::PointF pts[7] = {
                { px(1.8f),  py(4.2f) }, { px(1.8f),  py(13.0f) },
                { px(14.2f), py(13.0f)}, { px(14.2f), py(5.2f) },
                { px(7.6f),  py(5.2f) }, { px(6.1f),  py(3.2f) },
                { px(1.8f),  py(3.2f) }
            };
            g.DrawPolygon(&pen, pts, 7);
            break;
        }
        case IconKind::File: {
            Gdiplus::PointF pts[5] = {
                { px(3.4f),  py(1.8f) }, { px(9.6f),  py(1.8f) },
                { px(12.8f), py(5.0f) }, { px(12.8f), py(14.2f) },
                { px(3.4f),  py(14.2f)}
            };
            g.DrawPolygon(&pen, pts, 5);
            Gdiplus::PointF fold[3] = {
                { px(9.4f), py(2.0f) }, { px(9.4f), py(5.2f) }, { px(12.6f), py(5.2f) }
            };
            g.DrawLines(&pen, fold, 3);
            break;
        }
        case IconKind::FileText: {
            draw(g, IconKind::File, x, y, size, color, strokePx);
            g.DrawLine(&pen, px(5.6f), py(8.2f),  px(10.6f), py(8.2f));
            g.DrawLine(&pen, px(5.6f), py(10.8f), px(9.2f),  py(10.8f));
            break;
        }
        case IconKind::Code: {
            Gdiplus::PointF lt[3] = { { px(5.4f), py(4.5f) }, { px(2.0f), py(8.0f) }, { px(5.4f), py(11.5f) } };
            Gdiplus::PointF gt[3] = { { px(10.6f), py(4.5f) }, { px(14.0f), py(8.0f) }, { px(10.6f), py(11.5f) } };
            g.DrawLines(&pen, lt, 3);
            g.DrawLines(&pen, gt, 3);
            g.DrawLine(&pen, px(9.0f), py(3.4f), px(7.0f), py(12.6f));
            break;
        }
        case IconKind::Image: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(2.0f), py(2.5f), 12.0f * s, 11.0f * s, 2.0f * s);
            g.DrawPath(&pen, &p);
            g.DrawEllipse(&pen, px(4.6f), py(4.8f), 2.2f * s, 2.2f * s);
            Gdiplus::PointF mnt[4] = {
                { px(2.8f), py(12.4f) }, { px(6.4f), py(8.6f) },
                { px(9.2f), py(11.0f) }, { px(11.6f), py(8.2f) }
            };
            g.DrawLines(&pen, mnt, 4);
            break;
        }
        case IconKind::Video: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(1.8f), py(2.8f), 12.4f * s, 10.4f * s, 2.2f * s);
            g.DrawPath(&pen, &p);
            Gdiplus::PointF tri[3] = {
                { px(6.5f), py(5.6f) }, { px(10.8f), py(8.0f) }, { px(6.5f), py(10.4f) }
            };
            g.DrawPolygon(&pen, tri, 3);
            break;
        }
        case IconKind::Audio: {
            g.DrawLine(&pen, px(6.2f), py(11.5f), px(6.2f), py(3.6f));
            g.DrawLine(&pen, px(12.8f), py(10.4f), px(12.8f), py(2.6f));
            g.DrawLine(&pen, px(6.2f), py(3.6f), px(12.8f), py(2.6f));
            g.DrawEllipse(&pen, px(3.0f), py(10.2f), 3.2f * s, 2.8f * s);
            g.DrawEllipse(&pen, px(9.6f), py(9.2f),  3.2f * s, 2.8f * s);
            break;
        }
        case IconKind::Archive: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(2.2f), py(2.6f), 11.6f * s, 10.8f * s, 1.8f * s);
            g.DrawPath(&pen, &p);
            g.DrawLine(&pen, px(2.2f), py(6.0f), px(13.8f), py(6.0f));
            g.DrawLine(&pen, px(6.5f), py(9.2f), px(9.5f),  py(9.2f));
            break;
        }
        case IconKind::Terminal: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(1.8f), py(2.4f), 12.4f * s, 11.2f * s, 2.0f * s);
            g.DrawPath(&pen, &p);
            Gdiplus::PointF chev[3] = { { px(4.6f), py(5.8f) }, { px(7.2f), py(8.0f) }, { px(4.6f), py(10.2f) } };
            g.DrawLines(&pen, chev, 3);
            g.DrawLine(&pen, px(8.4f), py(10.4f), px(11.4f), py(10.4f));
            break;
        }
        case IconKind::Browser: {
            g.DrawEllipse(&pen, px(2.0f), py(2.0f), 12.0f * s, 12.0f * s);
            g.DrawEllipse(&pen, px(5.2f), py(2.0f), 5.6f * s,  12.0f * s);
            g.DrawLine(&pen, px(2.4f), py(8.0f), px(13.6f), py(8.0f));
            break;
        }
        case IconKind::Clock: {
            g.DrawEllipse(&pen, px(2.0f), py(2.0f), 12.0f * s, 12.0f * s);
            Gdiplus::PointF hands[3] = { { px(8.0f), py(4.6f) }, { px(8.0f), py(8.2f) }, { px(10.8f), py(9.6f) } };
            g.DrawLines(&pen, hands, 3);
            break;
        }
        case IconKind::Calendar: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(2.2f), py(3.2f), 11.6f * s, 10.6f * s, 2.0f * s);
            g.DrawPath(&pen, &p);
            g.DrawLine(&pen, px(5.4f), py(1.8f), px(5.4f), py(4.4f));
            g.DrawLine(&pen, px(10.6f), py(1.8f), px(10.6f), py(4.4f));
            g.DrawLine(&pen, px(2.4f), py(6.8f), px(13.6f), py(6.8f));
            break;
        }
        case IconKind::Sliders: {
            g.DrawLine(&pen, px(2.0f), py(4.6f),  px(14.0f), py(4.6f));
            g.DrawLine(&pen, px(2.0f), py(8.0f),  px(14.0f), py(8.0f));
            g.DrawLine(&pen, px(2.0f), py(11.4f), px(14.0f), py(11.4f));
            g.DrawEllipse(&pen, px(4.2f), py(3.2f),  2.8f * s, 2.8f * s);
            g.DrawEllipse(&pen, px(9.2f), py(6.6f),  2.8f * s, 2.8f * s);
            g.DrawEllipse(&pen, px(5.4f), py(10.0f), 2.8f * s, 2.8f * s);
            break;
        }
        case IconKind::Lock: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(3.0f), py(7.2f), 10.0f * s, 6.8f * s, 1.8f * s);
            g.DrawPath(&pen, &p);
            g.DrawArc(&pen, px(5.0f), py(2.2f), 6.0f * s, 8.0f * s, 180, 180);
            g.DrawLine(&pen, px(5.0f), py(6.0f), px(5.0f), py(7.2f));
            g.DrawLine(&pen, px(11.0f), py(6.0f), px(11.0f), py(7.2f));
            break;
        }
        case IconKind::Power: {
            g.DrawArc(&pen, px(2.6f), py(3.0f), 10.8f * s, 10.8f * s, -55, 290);
            g.DrawLine(&pen, px(8.0f), py(1.8f), px(8.0f), py(7.6f));
            break;
        }
        case IconKind::Battery: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(1.6f), py(4.2f), 11.4f * s, 7.6f * s, 1.8f * s);
            g.DrawPath(&pen, &p);
            g.DrawLine(&pen, px(14.4f), py(6.5f), px(14.4f), py(9.5f));
            g.DrawLine(&pen, px(4.6f), py(6.6f), px(4.6f), py(9.4f));
            g.DrawLine(&pen, px(7.3f), py(6.6f), px(7.3f), py(9.4f));
            break;
        }
        case IconKind::Refresh: {
            g.DrawArc(&pen, px(2.4f), py(2.4f), 11.2f * s, 11.2f * s, -30, 300);
            Gdiplus::PointF arr[3] = { { px(11.4f), py(2.2f) }, { px(13.6f), py(4.8f) }, { px(10.6f), py(5.4f) } };
            g.DrawLines(&pen, arr, 3);
            break;
        }
        case IconKind::Command: {
            Gdiplus::PointF bolt[4] = {
                { px(9.2f), py(1.8f) }, { px(3.8f), py(8.6f) },
                { px(8.4f), py(8.6f) }, { px(6.8f), py(14.2f) }
            };
            g.DrawLines(&pen, bolt, 4);
            g.DrawLine(&pen, px(6.8f), py(14.2f), px(12.2f), py(7.4f));
            g.DrawLine(&pen, px(12.2f), py(7.4f), px(7.6f), py(7.4f));
            break;
        }
        case IconKind::ArrowRight: {
            g.DrawLine(&pen, px(2.5f), py(8.0f), px(13.2f), py(8.0f));
            Gdiplus::PointF tip[3] = { { px(9.2f), py(4.0f) }, { px(13.4f), py(8.0f) }, { px(9.2f), py(12.0f) } };
            g.DrawLines(&pen, tip, 3);
            break;
        }

        // ==================== BRAND LINE ICONS ====================
        case IconKind::BrandEdge: {
            // Minimalist Edge wave swirl
            g.DrawArc(&pen, px(2.0f), py(2.0f), 12.0f * s, 12.0f * s, 125, 235);
            g.DrawArc(&pen, px(4.6f), py(5.4f), 9.4f * s, 7.4f * s, 320, 210);
            g.DrawArc(&pen, px(5.6f), py(5.6f), 4.8f * s, 4.8f * s, 150, 220);
            break;
        }
        case IconKind::BrandChrome: {
            g.DrawEllipse(&pen, px(2.0f), py(2.0f), 12.0f * s, 12.0f * s);
            g.DrawEllipse(&pen, px(5.6f), py(5.6f), 4.8f * s, 4.8f * s);
            g.DrawLine(&pen, px(8.0f),  py(5.6f),  px(13.4f), py(5.6f));
            g.DrawLine(&pen, px(5.9f),  py(9.2f),  px(3.2f),  py(4.6f));
            g.DrawLine(&pen, px(10.1f), py(9.2f),  px(7.4f),  py(13.8f));
            break;
        }
        case IconKind::BrandFirefox: {
            g.DrawArc(&pen, px(2.0f), py(2.2f), 12.0f * s, 11.8f * s, -45, 295);
            g.DrawEllipse(&pen, px(5.4f), py(5.8f), 5.2f * s, 5.2f * s);
            Gdiplus::PointF ear[3] = { { px(9.8f), py(2.2f) }, { px(12.8f), py(3.4f) }, { px(11.4f), py(5.6f) } };
            g.DrawLines(&pen, ear, 3);
            break;
        }
        case IconKind::BrandBrave: {
            Gdiplus::PointF shield[6] = {
                { px(8.0f),  py(1.8f) }, { px(13.4f), py(4.0f) },
                { px(12.4f), py(10.6f)}, { px(8.0f),  py(14.2f) },
                { px(3.6f),  py(10.6f)}, { px(2.6f),  py(4.0f) }
            };
            g.DrawPolygon(&pen, shield, 6);
            Gdiplus::PointF nose[3] = { { px(6.2f), py(7.2f) }, { px(8.0f), py(10.0f) }, { px(9.8f), py(7.2f) } };
            g.DrawLines(&pen, nose, 3);
            break;
        }
        case IconKind::BrandVSCode: {
            Gdiplus::PointF ribbon[6] = {
                { px(2.4f),  py(5.6f) }, { px(11.2f), py(13.4f) },
                { px(13.8f), py(12.0f)}, { px(13.8f), py(4.0f) },
                { px(11.2f), py(2.6f) }, { px(2.4f),  py(10.4f) }
            };
            g.DrawLines(&pen, ribbon, 6);
            g.DrawLine(&pen, px(11.2f), py(2.6f), px(11.2f), py(13.4f));
            break;
        }
        case IconKind::BrandVisualStudio: {
            Gdiplus::PointF loop[5] = {
                { px(2.4f),  py(5.0f) }, { px(11.6f), py(13.2f) },
                { px(13.8f), py(11.6f)}, { px(13.8f), py(4.4f) },
                { px(11.6f), py(2.8f) }
            };
            g.DrawLines(&pen, loop, 5);
            g.DrawLine(&pen, px(11.6f), py(2.8f), px(2.4f), py(11.0f));
            g.DrawLine(&pen, px(2.4f), py(5.0f), px(2.4f), py(11.0f));
            break;
        }
        case IconKind::BrandSpotify: {
            g.DrawEllipse(&pen, px(2.0f), py(2.0f), 12.0f * s, 12.0f * s);
            g.DrawArc(&pen, px(4.2f), py(5.0f), 7.6f * s, 4.4f * s, 210, 120);
            g.DrawArc(&pen, px(4.8f), py(7.4f), 6.4f * s, 3.6f * s, 210, 120);
            g.DrawArc(&pen, px(5.4f), py(9.6f), 5.2f * s, 3.0f * s, 210, 120);
            break;
        }
        case IconKind::BrandDiscord: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(2.0f), py(3.6f), 12.0f * s, 8.8f * s, 3.4f * s);
            g.DrawPath(&pen, &p);
            float r = 1.05f * s;
            g.FillEllipse(&dotBr, px(5.8f) - r, py(8.2f) - r, r * 2, r * 2);
            g.FillEllipse(&dotBr, px(10.2f) - r, py(8.2f) - r, r * 2, r * 2);
            g.DrawLine(&pen, px(5.2f), py(12.4f), px(6.4f), py(10.8f));
            g.DrawLine(&pen, px(10.8f), py(12.4f), px(9.6f), py(10.8f));
            break;
        }
        case IconKind::BrandWhatsApp: {
            g.DrawArc(&pen, px(2.2f), py(2.0f), 11.6f * s, 11.6f * s, -50, 290);
            Gdiplus::PointF tail[3] = { { px(3.2f), py(10.8f) }, { px(2.2f), py(14.0f) }, { px(5.4f), py(12.8f) } };
            g.DrawLines(&pen, tail, 3);
            g.DrawArc(&pen, px(5.4f), py(5.4f), 5.2f * s, 5.2f * s, 25, 130);
            break;
        }
        case IconKind::BrandTelegram: {
            Gdiplus::PointF plane[4] = {
                { px(14.0f), py(2.4f) }, { px(2.0f), py(7.4f) },
                { px(6.8f),  py(9.2f) }, { px(14.0f), py(2.4f) }
            };
            g.DrawPolygon(&pen, plane, 4);
            Gdiplus::PointF wing[3] = {
                { px(6.8f), py(9.2f) }, { px(11.6f), py(13.4f) }, { px(14.0f), py(2.4f) }
            };
            g.DrawLines(&pen, wing, 3);
            break;
        }
        case IconKind::BrandVLC: {
            Gdiplus::PointF cone[4] = {
                { px(6.8f),  py(2.2f) }, { px(9.2f),  py(2.2f) },
                { px(12.0f), py(12.8f)}, { px(4.0f),  py(12.8f) }
            };
            g.DrawPolygon(&pen, cone, 4);
            g.DrawLine(&pen, px(2.2f), py(13.4f), px(13.8f), py(13.4f));
            g.DrawLine(&pen, px(5.6f), py(6.6f),  px(10.4f), py(6.6f));
            g.DrawLine(&pen, px(4.8f), py(9.8f),  px(11.2f), py(9.8f));
            break;
        }
        case IconKind::BrandSteam: {
            g.DrawEllipse(&pen, px(2.0f), py(2.0f), 12.0f * s, 12.0f * s);
            g.DrawEllipse(&pen, px(8.4f), py(4.6f), 3.4f * s,  3.4f * s);
            g.DrawEllipse(&pen, px(5.0f), py(9.0f), 2.8f * s,  2.8f * s);
            g.DrawLine(&pen, px(2.4f), py(8.6f), px(5.4f), py(10.0f));
            g.DrawLine(&pen, px(7.6f), py(9.6f), px(9.2f), py(7.6f));
            break;
        }
        case IconKind::BrandOBS: {
            g.DrawEllipse(&pen, px(2.0f), py(2.0f), 12.0f * s, 12.0f * s);
            g.DrawArc(&pen, px(5.6f), py(3.2f), 4.8f * s, 4.8f * s, 180, 210);
            g.DrawArc(&pen, px(3.4f), py(7.6f), 4.8f * s, 4.8f * s, 60, 210);
            g.DrawArc(&pen, px(7.8f), py(7.6f), 4.8f * s, 4.8f * s, 300, 210);
            break;
        }
        case IconKind::BrandGitHub: {
            g.DrawArc(&pen, px(2.2f), py(2.2f), 11.6f * s, 11.6f * s, 130, 280);
            Gdiplus::PointF ears[5] = {
                { px(4.6f), py(5.8f) }, { px(5.0f), py(3.8f) },
                { px(8.0f), py(4.8f) }, { px(11.0f), py(3.8f) },
                { px(11.4f), py(5.8f) }
            };
            g.DrawLines(&pen, ears, 5);
            g.DrawArc(&pen, px(4.8f), py(7.8f), 6.4f * s, 5.8f * s, 180, 180);
            break;
        }
        case IconKind::BrandWord: {
            draw(g, IconKind::File, x, y, size, color, strokePx);
            Gdiplus::PointF wPts[5] = {
                { px(5.2f), py(7.4f) }, { px(6.2f), py(11.6f) },
                { px(7.8f), py(8.8f) }, { px(9.4f), py(11.6f) },
                { px(10.4f), py(7.4f) }
            };
            g.DrawLines(&pen, wPts, 5);
            break;
        }
        case IconKind::BrandExcel: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(2.4f), py(2.4f), 11.2f * s, 11.2f * s, 2.0f * s);
            g.DrawPath(&pen, &p);
            g.DrawLine(&pen, px(5.4f), py(5.4f), px(10.6f), py(10.6f));
            g.DrawLine(&pen, px(10.6f), py(5.4f), px(5.4f), py(10.6f));
            break;
        }
        case IconKind::BrandPowerPoint: {
            g.DrawEllipse(&pen, px(2.2f), py(2.2f), 11.6f * s, 11.6f * s);
            g.DrawLine(&pen, px(8.0f), py(2.4f), px(8.0f), py(8.0f));
            g.DrawLine(&pen, px(8.0f), py(8.0f), px(13.6f), py(8.0f));
            break;
        }
        case IconKind::BrandNotepad: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(2.8f), py(2.8f), 10.4f * s, 11.4f * s, 1.8f * s);
            g.DrawPath(&pen, &p);
            g.DrawLine(&pen, px(5.4f), py(1.6f), px(5.4f), py(3.8f));
            g.DrawLine(&pen, px(8.0f), py(1.6f), px(8.0f), py(3.8f));
            g.DrawLine(&pen, px(10.6f), py(1.6f), px(10.6f), py(3.8f));
            g.DrawLine(&pen, px(5.2f), py(7.2f), px(10.8f), py(7.2f));
            g.DrawLine(&pen, px(5.2f), py(10.2f), px(9.2f), py(10.2f));
            break;
        }
        case IconKind::BrandNotion: {
            Gdiplus::GraphicsPath p;
            addRoundBox(p, px(2.4f), py(2.2f), 11.2f * s, 11.6f * s, 1.8f * s);
            g.DrawPath(&pen, &p);
            Gdiplus::PointF nPts[4] = {
                { px(5.6f), py(11.2f) }, { px(5.6f), py(5.2f) },
                { px(10.4f), py(11.2f)}, { px(10.4f), py(5.2f) }
            };
            g.DrawLines(&pen, nPts, 4);
            break;
        }
        case IconKind::BrandObsidian: {
            Gdiplus::PointF gem[6] = {
                { px(8.0f),  py(1.8f) }, { px(13.0f), py(5.6f) },
                { px(11.6f), py(12.8f)}, { px(8.0f),  py(14.4f) },
                { px(4.0f),  py(11.4f)}, { px(3.4f),  py(5.4f) }
            };
            g.DrawPolygon(&pen, gem, 6);
            g.DrawLine(&pen, px(8.0f), py(1.8f), px(7.4f), py(14.0f));
            g.DrawLine(&pen, px(3.6f), py(5.6f), px(12.6f), py(5.8f));
            break;
        }
        }
    }

    // ==================== PERSISTENT LAZY AUTO LINE-ART ICON CACHE ====================
    // Zero startup scan. Extracts & converts an app icon ONCE when first displayed,
    // saves a tiny 1 KB 32x32 alpha mask in icon_cache/, and keeps <= 64 masks in RAM.
    struct CachedAppInfo {
        std::wstring key;
        std::wstring title;
        std::wstring shell_path;
        int preset = 0; // 0: Crisp Outline, 1: Bold Contour, 2: Fine Detail, 3: Silhouette, 4: Generic
    };

    class AppIconCache {
        static constexpr int kMaskSize = 32;
        static constexpr size_t kMaxRamEntries = 64;

        struct MaskEntry {
            int preset = 0;
            bool valid = false;
            std::array<uint8_t, kMaskSize * kMaskSize> alpha{};
        };

        std::mutex mtx_;
        std::list<std::wstring> lru_order_;
        std::unordered_map<std::wstring, std::pair<MaskEntry, std::list<std::wstring>::iterator>> ram_cache_;
        std::unordered_map<std::wstring, CachedAppInfo> index_;
        bool index_loaded_ = false;

        static std::filesystem::path getCacheDir() {
            return std::filesystem::path(AppConfig::getExeDir()) / L"icon_cache";
        }

        static std::wstring hashKey(const std::wstring& s) {
            uint64_t h = 14695981039346656037ULL;
            for (wchar_t c : s) {
                wchar_t lc = (wchar_t)towlower(c);
                h ^= static_cast<uint64_t>(lc & 0xFF);
                h *= 1099511628211ULL;
                h ^= static_cast<uint64_t>((lc >> 8) & 0xFF);
                h *= 1099511628211ULL;
            }
            wchar_t buf[20]{};
            swprintf_s(buf, L"%016llx", (unsigned long long)h);
            return buf;
        }

        void loadIndexLocked() {
            if (index_loaded_) return;
            index_loaded_ = true;
            std::ifstream f(getCacheDir() / L"index.txt");
            if (!f.is_open()) return;
            std::string lineUtf8;
            while (std::getline(f, lineUtf8)) {
                std::wstring line = AppConfig::trim(AppConfig::fromUtf8(lineUtf8));
                if (line.empty()) continue;
                size_t p1 = line.find(L'|');
                size_t p2 = (p1 != std::wstring::npos) ? line.find(L'|', p1 + 1) : std::wstring::npos;
                size_t p3 = (p2 != std::wstring::npos) ? line.find(L'|', p2 + 1) : std::wstring::npos;
                if (p1 == std::wstring::npos || p2 == std::wstring::npos || p3 == std::wstring::npos) continue;
                CachedAppInfo info;
                info.key = line.substr(0, p1);
                info.preset = std::clamp(_wtoi(line.substr(p1 + 1, p2 - p1 - 1).c_str()), 0, 4);
                info.title = line.substr(p2 + 1, p3 - p2 - 1);
                info.shell_path = line.substr(p3 + 1);
                if (!info.key.empty()) index_[info.key] = std::move(info);
            }
        }

        void saveIndexLocked() {
            std::error_code ec;
            std::filesystem::create_directories(getCacheDir(), ec);
            std::ofstream f(getCacheDir() / L"index.txt", std::ios::trunc);
            if (!f.is_open()) return;
            for (const auto& [k, info] : index_) {
                f << AppConfig::toUtf8(info.key) << "|"
                  << info.preset << "|"
                  << AppConfig::toUtf8(info.title) << "|"
                  << AppConfig::toUtf8(info.shell_path) << "\n";
            }
        }

        void putRamLocked(const std::wstring& key, const MaskEntry& entry) {
            auto it = ram_cache_.find(key);
            if (it != ram_cache_.end()) {
                lru_order_.erase(it->second.second);
                lru_order_.push_front(key);
                it->second = { entry, lru_order_.begin() };
                return;
            }
            if (ram_cache_.size() >= kMaxRamEntries && !lru_order_.empty()) {
                ram_cache_.erase(lru_order_.back());
                lru_order_.pop_back();
            }
            lru_order_.push_front(key);
            ram_cache_[key] = { entry, lru_order_.begin() };
        }

        static bool loadMaskFromDisk(const std::wstring& key, int expectedPreset, MaskEntry& out) {
            std::ifstream f(getCacheDir() / (key + L".mask"), std::ios::binary);
            if (!f.is_open()) return false;
            char hdr[4]{};
            if (!f.read(hdr, 4) || hdr[0] != 'Q' || hdr[1] != 'P' || hdr[2] != 'M') return false;
            if (static_cast<int>(static_cast<unsigned char>(hdr[3])) != expectedPreset) return false;
            if (!f.read(reinterpret_cast<char*>(out.alpha.data()), out.alpha.size())) return false;
            out.preset = expectedPreset;
            out.valid = true;
            return true;
        }

        static void saveMaskToDisk(const std::wstring& key, const MaskEntry& entry) {
            std::error_code ec;
            std::filesystem::create_directories(getCacheDir(), ec);
            std::ofstream f(getCacheDir() / (key + L".mask"), std::ios::binary | std::ios::trunc);
            if (!f.is_open()) return;
            char hdr[4] = { 'Q', 'P', 'M', static_cast<char>(entry.preset & 0xFF) };
            f.write(hdr, 4);
            f.write(reinterpret_cast<const char*>(entry.alpha.data()), entry.alpha.size());
        }

        static bool extract32x32Bgra(const std::wstring& shellPath, std::array<uint8_t, kMaskSize * kMaskSize * 4>& bgra) {
            if (shellPath.empty()) return false;
            HBITMAP hBmp = nullptr;

            // Primary: IShellItemImageFactory (works for .exe, .lnk, and UWP shell:AppsFolder\...)
            IShellItemImageFactory* pFactory = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(shellPath.c_str(), nullptr, IID_PPV_ARGS(&pFactory))) && pFactory) {
                SIZE sz{ kMaskSize, kMaskSize };
                HRESULT hr = pFactory->GetImage(sz, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &hBmp);
                if (FAILED(hr) || !hBmp) {
                    pFactory->GetImage(sz, SIIGBF_ICONONLY, &hBmp);
                }
                pFactory->Release();
            }

            // Fallback: SHGetFileInfoW for plain executables/files
            HICON hIcon = nullptr;
            if (!hBmp) {
                SHFILEINFOW sfi{};
                if (SHGetFileInfoW(shellPath.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON) && sfi.hIcon) {
                    hIcon = sfi.hIcon;
                }
            }

            if (!hBmp && !hIcon) return false;

            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = kMaskSize;
            bmi.bmiHeader.biHeight = -kMaskSize; // Top-down
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;

            void* pBits = nullptr;
            HDC screenDC = GetDC(nullptr);
            HDC memDC = CreateCompatibleDC(screenDC);
            HBITMAP dib = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &pBits, nullptr, 0);
            bool ok = false;

            if (dib && pBits) {
                HGDIOBJ old = SelectObject(memDC, dib);
                memset(pBits, 0, kMaskSize * kMaskSize * 4);

                if (hBmp) {
                    // Draw scaled to 32x32 via GDI+ preserving alpha channel
                    Gdiplus::Bitmap srcBmp(hBmp, nullptr);
                    if (srcBmp.GetLastStatus() == Gdiplus::Ok) {
                        Gdiplus::Graphics g(memDC);
                        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                        g.DrawImage(&srcBmp, 0, 0, kMaskSize, kMaskSize);
                        ok = true;
                    }
                } else if (hIcon) {
                    DrawIconEx(memDC, 0, 0, hIcon, kMaskSize, kMaskSize, 0, nullptr, DI_NORMAL);
                    ok = true;
                }

                if (ok) {
                    memcpy(bgra.data(), pBits, bgra.size());
                }
                SelectObject(memDC, old);
            }

            if (dib) DeleteObject(dib);
            if (memDC) DeleteDC(memDC);
            if (screenDC) ReleaseDC(nullptr, screenDC);
            if (hBmp) DeleteObject(hBmp);
            if (hIcon) DestroyIcon(hIcon);
            return ok;
        }

        // Converts 32x32 BGRA icon into a crisp 32x32 monochrome line-art / silhouette alpha mask
        static bool buildMaskFromBgra(const std::array<uint8_t, kMaskSize * kMaskSize * 4>& bgra,
                                      int preset, MaskEntry& out) {
            constexpr int N = kMaskSize;
            float lum[N][N]{};
            float alp[N][N]{};
            int nonZeroAlpha = 0;

            for (int y = 0; y < N; ++y) {
                for (int x = 0; x < N; ++x) {
                    int idx = (y * N + x) * 4;
                    float b = bgra[idx + 0] / 255.0f;
                    float g = bgra[idx + 1] / 255.0f;
                    float r = bgra[idx + 2] / 255.0f;
                    float a = bgra[idx + 3] / 255.0f;
                    if (a > 0.05f) nonZeroAlpha++;
                    alp[y][x] = a;
                    lum[y][x] = (0.299f * r + 0.587f * g + 0.114f * b) * a;
                }
            }
            if (nonZeroAlpha < 8) return false;

            out.preset = preset;
            out.valid = true;

            if (preset == 3) {
                // Preset 3: Clean Monochrome Silhouette
                for (int y = 0; y < N; ++y) {
                    for (int x = 0; x < N; ++x) {
                        float v = alp[y][x] * (0.65f + 0.35f * lum[y][x]);
                        out.alpha[y * N + x] = static_cast<uint8_t>(std::clamp(v * 255.0f, 0.0f, 255.0f));
                    }
                }
                return true;
            }

            // Presets 0 (Crisp), 1 (Bold), 2 (Fine Detail): Sobel edge detection on both alpha & luminance
            float edge[N][N]{};
            float maxE = 0.001f;
            float lumWeight = (preset == 2) ? 1.15f : ((preset == 1) ? 0.70f : 0.85f);
            float alpWeight = (preset == 2) ? 0.85f : 1.15f;

            for (int y = 1; y < N - 1; ++y) {
                for (int x = 1; x < N - 1; ++x) {
                    float gxL = -lum[y-1][x-1] + lum[y-1][x+1] - 2.0f*lum[y][x-1] + 2.0f*lum[y][x+1] - lum[y+1][x-1] + lum[y+1][x+1];
                    float gyL = -lum[y-1][x-1] - 2.0f*lum[y-1][x] - lum[y-1][x+1] + lum[y+1][x-1] + 2.0f*lum[y+1][x] + lum[y+1][x+1];
                    float gxA = -alp[y-1][x-1] + alp[y-1][x+1] - 2.0f*alp[y][x-1] + 2.0f*alp[y][x+1] - alp[y+1][x-1] + alp[y+1][x+1];
                    float gyA = -alp[y-1][x-1] - 2.0f*alp[y-1][x] - alp[y-1][x+1] + alp[y+1][x-1] + 2.0f*alp[y+1][x] + alp[y+1][x+1];

                    float eL = std::sqrt(gxL * gxL + gyL * gyL) * lumWeight;
                    float eA = std::sqrt(gxA * gxA + gyA * gyA) * alpWeight;
                    float e = std::max(eL, eA);
                    edge[y][x] = e;
                    if (e > maxE) maxE = e;
                }
            }

            float thresh = (preset == 1) ? 0.14f : ((preset == 2) ? 0.16f : 0.22f);
            float gain   = (preset == 1) ? 2.4f  : ((preset == 2) ? 2.0f  : 1.9f);

            float norm[N][N]{};
            for (int y = 0; y < N; ++y) {
                for (int x = 0; x < N; ++x) {
                    float v = edge[y][x] / maxE;
                    if (v < thresh) norm[y][x] = 0.0f;
                    else norm[y][x] = std::clamp((v - thresh) * gain, 0.0f, 1.0f);
                }
            }

            // Slight dilation for Bold Contour (Preset 1)
            if (preset == 1) {
                float dil[N][N]{};
                for (int y = 1; y < N - 1; ++y) {
                    for (int x = 1; x < N - 1; ++x) {
                        float m = norm[y][x];
                        m = std::max(m, norm[y-1][x] * 0.65f);
                        m = std::max(m, norm[y+1][x] * 0.65f);
                        m = std::max(m, norm[y][x-1] * 0.65f);
                        m = std::max(m, norm[y][x+1] * 0.65f);
                        dil[y][x] = std::clamp(m, 0.0f, 1.0f);
                    }
                }
                memcpy(norm, dil, sizeof(norm));
            }

            for (int y = 0; y < N; ++y) {
                for (int x = 0; x < N; ++x) {
                    out.alpha[y * N + x] = static_cast<uint8_t>(std::round(norm[y][x] * 255.0f));
                }
            }
            return true;
        }

    public:
        static AppIconCache& instance() {
            static AppIconCache inst;
            return inst;
        }

        static const wchar_t* presetName(int preset) {
            switch (preset) {
            case 0: return L"Crisp Outline";
            case 1: return L"Bold Contour";
            case 2: return L"Fine Detail";
            case 3: return L"Monochrome Silhouette";
            case 4: return L"Generic Vector Icon";
            default: return L"Crisp Outline";
            }
        }

        std::wstring makeAppKey(const std::wstring& shellPath, const std::wstring& title) const {
            return hashKey(!shellPath.empty() ? shellPath : title);
        }

        // Draws cached auto line-art mask tinted to `color`. Returns false if Generic (preset 4) or extraction failed.
        bool drawAutoIcon(Gdiplus::Graphics& g,
                          const std::wstring& title,
                          const std::wstring& shellPath,
                          int preset,
                          float x, float y, float size,
                          const Gdiplus::Color& color) {
            if (shellPath.empty() || preset == 4) return false;
            std::wstring key = makeAppKey(shellPath, title);

            MaskEntry entry;
            bool found = false;
            {
                std::lock_guard<std::mutex> lock(mtx_);
                loadIndexLocked();
                auto it = ram_cache_.find(key);
                if (it != ram_cache_.end() && it->second.first.preset == preset) {
                    entry = it->second.first;
                    lru_order_.erase(it->second.second);
                    lru_order_.push_front(key);
                    it->second.second = lru_order_.begin();
                    found = true;
                }
            }

            if (!found) {
                if (!loadMaskFromDisk(key, preset, entry)) {
                    std::array<uint8_t, kMaskSize * kMaskSize * 4> bgra{};
                    if (!extract32x32Bgra(shellPath, bgra) || !buildMaskFromBgra(bgra, preset, entry)) {
                        entry.valid = false;
                        entry.preset = preset;
                    } else {
                        saveMaskToDisk(key, entry);
                    }
                }
                std::lock_guard<std::mutex> lock(mtx_);
                loadIndexLocked();
                putRamLocked(key, entry);
                if (entry.valid) {
                    auto& rec = index_[key];
                    bool changed = (rec.key != key || rec.preset != preset || rec.title != title || rec.shell_path != shellPath);
                    rec = { key, title, shellPath, preset };
                    if (changed) saveIndexLocked();
                }
            }

            if (!entry.valid) return false;

            // Tint 32x32 mask into a stack buffer (4 KB, zero heap alloc) and draw smoothly
            alignas(4) uint8_t pixels[kMaskSize * kMaskSize * 4];
            const uint8_t cr = color.GetR();
            const uint8_t cg = color.GetG();
            const uint8_t cb = color.GetB();
            const uint8_t ca = color.GetA();

            for (int i = 0; i < kMaskSize * kMaskSize; ++i) {
                uint8_t a = static_cast<uint8_t>((entry.alpha[i] * ca) / 255);
                pixels[i * 4 + 0] = cb;
                pixels[i * 4 + 1] = cg;
                pixels[i * 4 + 2] = cr;
                pixels[i * 4 + 3] = a;
            }

            Gdiplus::Bitmap bmp(kMaskSize, kMaskSize, kMaskSize * 4, PixelFormat32bppARGB, pixels);
            auto prevInterp = g.GetInterpolationMode();
            g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            g.DrawImage(&bmp, Gdiplus::RectF(x, y, size, size));
            g.SetInterpolationMode(prevInterp);
            return true;
        }

        // Regenerates one specific app's cached icon with a new preset (called from Settings -> Icons -> Retry)
        bool retryAppIcon(const std::wstring& title, const std::wstring& shellPath, int newPreset) {
            std::wstring key = makeAppKey(shellPath, title);
            std::error_code ec;
            std::filesystem::remove(getCacheDir() / (key + L".mask"), ec);

            MaskEntry entry;
            entry.preset = newPreset;
            if (newPreset != 4 && !shellPath.empty()) {
                std::array<uint8_t, kMaskSize * kMaskSize * 4> bgra{};
                if (extract32x32Bgra(shellPath, bgra) && buildMaskFromBgra(bgra, newPreset, entry)) {
                    saveMaskToDisk(key, entry);
                }
            }

            std::lock_guard<std::mutex> lock(mtx_);
            loadIndexLocked();
            putRamLocked(key, entry);
            index_[key] = { key, title, shellPath, newPreset };
            saveIndexLocked();
            return entry.valid || newPreset == 4;
        }

        std::vector<CachedAppInfo> listCachedApps() {
            std::lock_guard<std::mutex> lock(mtx_);
            loadIndexLocked();
            std::vector<CachedAppInfo> out;
            out.reserve(index_.size());
            for (const auto& [k, info] : index_) {
                out.push_back(info);
            }
            std::sort(out.begin(), out.end(), [](const CachedAppInfo& a, const CachedAppInfo& b) {
                return toLow(a.title) < toLow(b.title);
            });
            return out;
        }

        void clearAll() {
            std::lock_guard<std::mutex> lock(mtx_);
            ram_cache_.clear();
            lru_order_.clear();
            index_.clear();
            std::error_code ec;
            std::filesystem::remove_all(getCacheDir(), ec);
        }
    };

    // Unified icon renderer used across Palette rows and Settings previews
    inline void drawForItem(Gdiplus::Graphics& g,
                            const AppConfig& cfg,
                            const std::wstring& category,
                            const std::wstring& badge,
                            const std::wstring& title,
                            const std::wstring& shellPath,
                            float x, float y, float size,
                            const Gdiplus::Color& color,
                            float strokePx = 1.45f) {
        if (cfg.icon_mode == 3) return; // Hidden (Text Only)

        bool isApp = (toLow(category) == L"apps");
        IconKind brandOrGen = resolve(category, badge, title, shellPath, cfg.icon_mode == 0);

        if (cfg.icon_mode == 1) {
            // Generic Vector Line Icons only
            draw(g, resolve(category, badge, title, shellPath, false), x, y, size, color, strokePx);
            return;
        }

        if (isApp && !shellPath.empty()) {
            std::wstring key = AppIconCache::instance().makeAppKey(shellPath, title);
            auto it = cfg.icon_presets.find(key);
            bool hasCustomPreset = (it != cfg.icon_presets.end());

            if (cfg.icon_mode == 2) {
                // Monochrome Silhouette mode for all apps
                int preset = hasCustomPreset ? it->second : 3;
                if (AppIconCache::instance().drawAutoIcon(g, title, shellPath, preset, x, y, size, color))
                    return;
            } else {
                // Mode 0: Brand Pack + Auto Line-Art Fallback
                if (hasCustomPreset) {
                    if (it->second == 4) {
                        draw(g, resolve(category, badge, title, shellPath, false), x, y, size, color, strokePx);
                        return;
                    }
                    if (AppIconCache::instance().drawAutoIcon(g, title, shellPath, it->second, x, y, size, color))
                        return;
                } else if (isBrandIcon(brandOrGen)) {
                    draw(g, brandOrGen, x, y, size, color, strokePx);
                    return;
                } else {
                    if (AppIconCache::instance().drawAutoIcon(g, title, shellPath, 0, x, y, size, color))
                        return;
                }
            }
        }

        draw(g, brandOrGen, x, y, size, color, strokePx);
    }

} // namespace LineIcons
