#include <windows.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <ole2.h>
#include <vector>
#include <memory>
#include "core/config.h"
#include "core/ui_window.h"
#include "plugins/register_plugins.h"

static constexpr int HOTKEY_ID = 1;
static constexpr UINT WM_TRAYICON           = WM_APP + 1;
static constexpr UINT WM_REBIND_HOTKEY      = WM_APP + 2;
static constexpr UINT WM_TOGGLE_PALETTE     = WM_APP + 3;
static constexpr UINT WM_NOFOCUS_KEY        = WM_APP + 4;
static constexpr UINT WM_NOFOCUS_DISMISS    = WM_APP + 5;
static constexpr UINT WM_SYNC_NOFOCUS_HOOKS = WM_APP + 6;
static constexpr UINT WM_SHOW_PALETTE       = WM_APP + 7;
static constexpr int IDI_APP_ICON = 101;
static constexpr WORD VK_MASK_DUMMY = 0xE8;

static AppConfig g_config;
static std::unique_ptr<PaletteWindow> g_palette;
static std::vector<std::unique_ptr<IPlugin>> g_plugins;
static NOTIFYICONDATAW g_nid{};
static HICON g_trayIcon = nullptr;
static HWND g_hostHwnd = nullptr;
static UINT g_msgTaskbarCreated = 0;
static HHOOK g_winHook = nullptr;
static HHOOK g_mouseHook = nullptr;
static bool g_winDown = false;
static bool g_winOtherKey = false;
static DWORD g_winVk = 0;
static ULONGLONG g_winDownTick = 0;

static void resetWinKeyState() {
    g_winDown = false;
    g_winOtherKey = false;
    g_winVk = 0;
    g_winDownTick = 0;
}

static void updateTrayTooltip() {
    std::wstring tip = g_config.open_with_win_key
        ? (L"QuickPalette (Win / " + g_config.hotkey + L")")
        : (L"QuickPalette (" + g_config.hotkey + L")");
    wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
    if (g_nid.hWnd) {
        Shell_NotifyIconW(NIM_MODIFY, &g_nid);
    }
}

static void addTrayIcon(HWND hostHwnd) {
    if (!hostHwnd) return;
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hostHwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = g_trayIcon;
    std::wstring tip = g_config.open_with_win_key
        ? (L"QuickPalette (Win / " + g_config.hotkey + L")")
        : (L"QuickPalette (" + g_config.hotkey + L")");
    wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_ADD, &g_nid);
}

static LRESULT CALLBACK lowLevelKeyboardProc(int nCode, WPARAM wp, LPARAM lp) {
    if (nCode == HC_ACTION) {
        const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
        if (!(kb->flags & LLKHF_INJECTED)) {
            bool isDown = (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN);
            bool isUp   = (wp == WM_KEYUP   || wp == WM_SYSKEYUP);

            // 1. Intercept navigation keys while the no-focus Clipboard panel is open
            if (g_palette && g_palette->isNoFocusClipboardActive()) {
                bool ctrlDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                bool altDown  = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
                DWORD vk = kb->vkCode;
                bool isNavKey = (vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT ||
                                 vk == VK_RETURN || vk == VK_ESCAPE || vk == VK_DELETE || vk == VK_TAB);
                if (isNavKey && !ctrlDown && !altDown) {
                    if (isDown && g_hostHwnd) {
                        PostMessageW(g_hostHwnd, WM_NOFOCUS_KEY, static_cast<WPARAM>(vk), 0);
                    }
                    return 1; // Keep target window caret untouched
                }
            }

            // 2. Solo Windows key tap opens/toggles QuickPalette (chords pass through to Windows)
            if (g_config.open_with_win_key) {
                bool isWin = (kb->vkCode == VK_LWIN || kb->vkCode == VK_RWIN);
                if (isWin) {
                    if (isDown) {
                        ULONGLONG now = GetTickCount64();
                        bool isRepeat = g_winDown && (kb->vkCode == g_winVk) &&
                            ((now - g_winDownTick) < 3000) &&
                            ((GetAsyncKeyState(static_cast<int>(kb->vkCode)) & 0x8000) != 0);
                        if (!isRepeat) {
                            g_winDown = true;
                            g_winOtherKey = false;
                            g_winVk = kb->vkCode;
                            g_winDownTick = now;
                        }
                    } else if (isUp) {
                        bool soloTap = g_winDown && !g_winOtherKey && (kb->vkCode == g_winVk);
                        resetWinKeyState();

                        if (soloTap && g_hostHwnd) {
                            INPUT mask[2]{};
                            mask[0].type = INPUT_KEYBOARD;
                            mask[0].ki.wVk = VK_MASK_DUMMY;
                            mask[1].type = INPUT_KEYBOARD;
                            mask[1].ki.wVk = VK_MASK_DUMMY;
                            mask[1].ki.dwFlags = KEYEVENTF_KEYUP;
                            SendInput(2, mask, sizeof(INPUT));

                            PostMessageW(g_hostHwnd, WM_TOGGLE_PALETTE, 0, 0);
                        }
                    }
                } else if (g_winDown && isDown) {
                    g_winOtherKey = true;
                }
            }
        }
    }
    return CallNextHookEx(g_winHook, nCode, wp, lp);
}

// Active ONLY while no-focus Clipboard panel is visible; unhooked immediately on close
static LRESULT CALLBACK lowLevelMouseProc(int nCode, WPARAM wp, LPARAM lp) {
    if (nCode == HC_ACTION && g_palette && g_palette->isNoFocusClipboardActive()) {
        if (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN) {
            const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lp);
            RECT wr{};
            if (g_palette->hwnd && GetWindowRect(g_palette->hwnd, &wr)) {
                if (!PtInRect(&wr, ms->pt) && g_hostHwnd) {
                    PostMessageW(g_hostHwnd, WM_NOFOCUS_DISMISS, 0, 0);
                }
            }
        }
    }
    return CallNextHookEx(g_mouseHook, nCode, wp, lp);
}

static void syncHooks() {
    bool noFocusCb = (g_palette && g_palette->isNoFocusClipboardActive());
    bool needKb = g_config.open_with_win_key || noFocusCb;

    if (needKb) {
        if (!g_winHook) {
            resetWinKeyState();
            g_winHook = SetWindowsHookExW(WH_KEYBOARD_LL, lowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
        }
    } else if (g_winHook) {
        UnhookWindowsHookEx(g_winHook);
        g_winHook = nullptr;
        resetWinKeyState();
    }

    if (noFocusCb) {
        if (!g_mouseHook) {
            g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, lowLevelMouseProc, GetModuleHandleW(nullptr), 0);
        }
    } else if (g_mouseHook) {
        UnhookWindowsHookEx(g_mouseHook);
        g_mouseHook = nullptr;
    }
}

static void registerConfiguredHotkey(HWND hostHwnd) {
    UnregisterHotKey(hostHwnd, HOTKEY_ID);
    UINT mods = 0, vk = 0;
    if (g_config.parseHotkey(mods, vk)) {
        RegisterHotKey(hostHwnd, HOTKEY_ID, mods | MOD_NOREPEAT, vk);
    }
    syncHooks();
    updateTrayTooltip();
}

static LRESULT CALLBACK hostWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_msgTaskbarCreated != 0 && msg == g_msgTaskbarCreated) {
        addTrayIcon(h);
        return 0;
    }
    if ((msg == WM_HOTKEY && wp == HOTKEY_ID) || msg == WM_TOGGLE_PALETTE) {
        if (g_palette) g_palette->toggle();
        syncHooks();
        return 0;
    }
    if (msg == WM_SHOW_PALETTE) {
        if (g_palette) g_palette->show();
        syncHooks();
        return 0;
    }
    if (msg == WM_NOFOCUS_KEY) {
        if (g_palette) g_palette->handleNoFocusKey(wp);
        syncHooks();
        return 0;
    }
    if (msg == WM_NOFOCUS_DISMISS) {
        if (g_palette && g_palette->isNoFocusClipboardActive()) {
            g_palette->hide(false);
            syncHooks();
        }
        return 0;
    }
    if (msg == WM_SYNC_NOFOCUS_HOOKS) {
        syncHooks();
        return 0;
    }
    if (msg == WM_CLIPBOARDUPDATE) {
        if (g_config.clipboard_enabled) {
            for (auto& p : g_plugins) p->onClipboardUpdate(h);
        }
        return 0;
    }
    if (msg == WM_REBIND_HOTKEY) {
        registerConfiguredHotkey(h);
        return 0;
    }
    if (msg == WM_ENDSESSION && wp == TRUE) {
        PostQuitMessage(0);
        return 0;
    }
    if (msg == WM_TRAYICON) {
        if (lp == WM_LBUTTONUP) {
            if (g_palette) g_palette->toggle();
            syncHooks();
        } else if (lp == WM_RBUTTONUP) {
            POINT pt{};
            GetCursorPos(&pt);
            HMENU menu = CreatePopupMenu();
            if (menu) {
                AppendMenuW(menu, MF_STRING, 1, L"Open QuickPalette");
                AppendMenuW(menu, MF_STRING, 2, L"Open config.ini");
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, 3, L"Exit");
                SetForegroundWindow(h);
                int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, h, nullptr);
                PostMessageW(h, WM_NULL, 0, 0);
                DestroyMenu(menu);
                if (cmd == 1) {
                    if (g_palette) g_palette->show();
                    syncHooks();
                } else if (cmd == 2) {
                    std::wstring quoted = L"\"" + g_config.ini_path + L"\"";
                    ShellExecuteW(nullptr, L"open", L"notepad.exe", quoted.c_str(), nullptr, SW_SHOWNORMAL);
                } else if (cmd == 3) {
                    PostQuitMessage(0);
                }
            }
        }
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR cmdLine, int) {
    bool silent = (cmdLine && wcsstr(cmdLine, L"--silent") != nullptr);

    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\QuickPaletteSingleInstanceMutex");
    if (!hMutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (!silent) {
            if (HWND existing = FindWindowW(L"QuickPaletteHostClass", nullptr)) {
                PostMessageW(existing, WM_SHOW_PALETTE, 0, 0);
            }
        }
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    OleInitialize(nullptr);
    Gdiplus::GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    if (Gdiplus::GdiplusStartup(&gdiToken, &gdiInput, nullptr) != Gdiplus::Ok) {
        OleUninitialize();
        CloseHandle(hMutex);
        return 1;
    }

    g_msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    g_config.load();
    registerAllPlugins(g_plugins);

    WNDCLASSW wc{};
    wc.lpfnWndProc = hostWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"QuickPaletteHostClass";
    RegisterClassW(&wc);
    HWND hostHwnd = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, nullptr, nullptr, hInst, nullptr);
    g_hostHwnd = hostHwnd;

    AddClipboardFormatListener(hostHwnd);

    g_trayIcon = static_cast<HICON>(LoadImageW(
        hInst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR
    ));
    if (!g_trayIcon) {
        g_trayIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP_ICON));
    }

    g_palette = std::make_unique<PaletteWindow>();
    g_palette->create(hInst, &g_config, &g_plugins);
    registerConfiguredHotkey(hostHwnd);
    addTrayIcon(hostHwnd);

    if (!silent) {
        g_palette->show();
        syncHooks();
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    // Teardown order: hooks -> tray/hotkey -> UI & plugins -> GDI+ -> OLE -> mutex
    if (g_mouseHook) {
        UnhookWindowsHookEx(g_mouseHook);
        g_mouseHook = nullptr;
    }
    if (g_winHook) {
        UnhookWindowsHookEx(g_winHook);
        g_winHook = nullptr;
    }
    if (hostHwnd) {
        RemoveClipboardFormatListener(hostHwnd);
        UnregisterHotKey(hostHwnd, HOTKEY_ID);
    }
    if (g_nid.hWnd) {
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        g_nid.hWnd = nullptr;
    }
    if (g_trayIcon) {
        DestroyIcon(g_trayIcon);
        g_trayIcon = nullptr;
    }
    if (g_palette && g_palette->hwnd && IsWindow(g_palette->hwnd)) {
        DestroyWindow(g_palette->hwnd);
    }
    g_plugins.clear();
    g_palette.reset();

    Gdiplus::GdiplusShutdown(gdiToken);
    OleUninitialize();
    CloseHandle(hMutex);
    return 0;
}
