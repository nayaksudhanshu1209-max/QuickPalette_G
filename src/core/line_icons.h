#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <string>
#include <algorithm>
#include <cwctype>
#include <cmath>

namespace LineIcons {

    enum class IconKind {
        Search,
        Gear,
        Sparkles,
        Chat,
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
        ArrowRight
    };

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

        if (ext == L".txt" || ext == L".md" || ext == L".pdf" || ext == L".doc" || ext == L".docx" ||
            ext == L".rtf" || ext == L".log" || ext == L".ini" || ext == L".cfg" || ext == L".csv" ||
            ext == L".xlsx" || ext == L".xls" || ext == L".pptx" || ext == L".epub")
            return IconKind::FileText;

        if (ext == L".exe" || ext == L".msi" || ext == L".lnk")
            return IconKind::App;

        return IconKind::File;
    }

    inline IconKind resolve(const std::wstring& category,
                            const std::wstring& badge,
                            const std::wstring& title,
                            const std::wstring& shell_path) {
        std::wstring cat = toLow(category);
        std::wstring bdg = toLow(badge);
        std::wstring t   = toLow(title);

        if (cat == L"recent chats" || bdg == L"chat") return IconKind::Chat;
        if (cat == L"quick answer" || bdg.find(L'?') != std::wstring::npos) return IconKind::Sparkles;
        if (cat == L"calculator" || bdg == L"=") return IconKind::Calculator;
        if (cat == L"power plans" || bdg == L"pwr") return IconKind::Battery;
        if (cat == L"web" || bdg == L"web") return IconKind::Browser;
        if (cat == L"files" || bdg == L"file") return resolveForFilePath(shell_path, title);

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
            if (hasAny(t, { L"lock", L"sign out" })) return IconKind::Lock;
            if (hasAny(t, { L"shutdown", L"shut down", L"restart", L"sleep", L"hibernate", L"quit", L"exit" })) return IconKind::Power;
            if (hasAny(t, { L"refresh", L"reload", L"reindex" })) return IconKind::Refresh;
            if (hasAny(t, { L"command prompt", L"cmd", L"powershell", L"terminal" })) return IconKind::Terminal;
            if (hasAny(t, { L"notepad", L"note" })) return IconKind::FileText;
            if (hasAny(t, { L"task manager", L"control" })) return IconKind::Sliders;
            return IconKind::Command;
        }

        // Apps & general suggestions
        if (hasAny(t, { L"calculator", L"calc" })) return IconKind::Calculator;
        if (hasAny(t, { L"calendar" })) return IconKind::Calendar;
        if (hasAny(t, { L"clock", L"alarm", L"timer" })) return IconKind::Clock;
        if (hasAny(t, { L"explorer", L"files", L"folder" })) return IconKind::Folder;
        if (hasAny(t, { L"settings", L"control panel", L"device manager", L"task manager", L"registry" })) return IconKind::Sliders;
        if (hasAny(t, { L"visual studio", L"vscode", L"code", L"git", L"sublime", L"cursor", L"android studio", L"cmake" })) return IconKind::Code;
        if (hasAny(t, { L"terminal", L"powershell", L"command prompt", L"cmd", L"bash", L"wsl" })) return IconKind::Terminal;
        if (hasAny(t, { L"chrome", L"edge", L"firefox", L"brave", L"opera", L"browser", L"vivaldi", L"arc" })) return IconKind::Browser;
        if (hasAny(t, { L"dolby", L"audio", L"spotify", L"music", L"sound", L"audacity" })) return IconKind::Audio;
        if (hasAny(t, { L"media player", L"vlc", L"mpv", L"video", L"movies", L"camera", L"obs", L"premiere", L"davinci" })) return IconKind::Video;
        if (hasAny(t, { L"photo", L"paint", L"gallery", L"snip", L"photoshop", L"gimp", L"figma" })) return IconKind::Image;
        if (hasAny(t, { L"notepad", L"word", L"onenote", L"notes", L"acrobat", L"pdf", L"reader", L"obsidian" })) return IconKind::FileText;
        if (hasAny(t, { L"security", L"defender", L"firewall", L"policy", L"bitlocker", L"vpn" })) return IconKind::Lock;
        if (hasAny(t, { L"winrar", L"7-zip", L"7z", L"zip" })) return IconKind::Archive;

        return IconKind::App;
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
        }
    }

} // namespace LineIcons
