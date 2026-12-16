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
static constexpr UINT WM_NOFOCUS_WHEEL      = WM_APP + 7;
static constexpr int IDI_APP_ICON = 101;
static constexpr WORD VK_MASK_DUMMY = 0xE8;

static AppConfig g_config;
static PaletteWindow g_palette;
static std::vector<std::unique_ptr<IPlugin>> g_plugins;
static NOTIFYICONDATAW g_nid{};
static HWND g_hostHwnd = nullptr;
static HHOOK g_winHook = nullptr;
static HHOOK g_mouseHook = nullptr;
static bool g_winDown = false;
static bool g_winOtherKey = false;
static DWORD g_winVk = 0;

static LRESULT CALLBACK lowLevelKeyboardProc(int nCode, WPARAM wp, LPARAM lp) {
    if (nCode == HC_ACTION) {
        const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
        if (!(kb->flags & LLKHF_INJECTED)) {
            bool isDown = (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN);
            bool isUp   = (wp == WM_KEYUP   || wp == WM_SYSKEYUP);

            // 1. Intercept navigation keys while the no-focus Clipboard panel is open
            if (g_palette.isNoFocusClipboardActive()) {
                bool ctrlDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                bool altDown  = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
                DWORD vk = kb->vkCode;
                bool isNavKey = (vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT ||
                                 vk == VK_PRIOR || vk == VK_NEXT ||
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
                        bool isRepeat = g_winDown && (kb->vkCode == g_winVk) &&
                            ((GetAsyncKeyState(static_cast<int>(kb->vkCode)) & 0x8000) != 0);
                        if (!isRepeat) {
                            g_winDown = true;
                            g_winOtherKey = false;
                            g_winVk = kb->vkCode;
                        }
                    } else if (isUp) {
                        bool soloTap = g_winDown && !g_winOtherKey && (kb->vkCode == g_winVk);
                        g_winDown = false;
                        g_winOtherKey = false;
                        g_winVk = 0;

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
    if (nCode == HC_ACTION && g_palette.isNoFocusClipboardActive()) {
        const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lp);
        RECT wr{};
        bool hasRect = (g_palette.hwnd && GetWindowRect(g_palette.hwnd, &wr));
        if (wp == WM_MOUSEWHEEL && hasRect && PtInRect(&wr, ms->pt) && g_hostHwnd) {
            short delta = static_cast<short>(HIWORD(ms->mouseData));
            PostMessageW(g_hostHwnd, WM_NOFOCUS_WHEEL, static_cast<WPARAM>(delta), 0);
            return 1; // Scroll QuickPalette clipboard list without scrolling the background app
        }
        if (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN) {
            if (hasRect && !PtInRect(&wr, ms->pt) && g_hostHwnd) {
                PostMessageW(g_hostHwnd, WM_NOFOCUS_DISMISS, 0, 0);
            }
        }
    }
    return CallNextHookEx(g_mouseHook, nCode, wp, lp);
}

static void syncHooks() {
    bool noFocusCb = g_palette.isNoFocusClipboardActive();
    bool needKb = g_config.open_with_win_key || noFocusCb;

    if (needKb) {
        if (!g_winHook) {
            g_winDown = false;
            g_winOtherKey = false;
            g_winVk = 0;
            g_winHook = SetWindowsHookExW(WH_KEYBOARD_LL, lowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
        }
    } else if (g_winHook) {
        UnhookWindowsHookEx(g_winHook);
        g_winHook = nullptr;
        g_winDown = false;
        g_winOtherKey = false;
        g_winVk = 0;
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

    std::wstring tip = g_config.open_with_win_key
        ? (L"QuickPalette (Win / " + g_config.hotkey + L")")
        : (L"QuickPalette (" + g_config.hotkey + L")");
    wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
    if (g_nid.hWnd) {
        Shell_NotifyIconW(NIM_MODIFY, &g_nid);
    }
}

static LRESULT CALLBACK hostWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if ((msg == WM_HOTKEY && wp == HOTKEY_ID) || msg == WM_TOGGLE_PALETTE) {
        g_palette.toggle();
        syncHooks();
        return 0;
    }
    if (msg == WM_NOFOCUS_KEY) {
        g_palette.handleNoFocusKey(wp);
        syncHooks();
        return 0;
    }
    if (msg == WM_NOFOCUS_WHEEL) {
        g_palette.handleNoFocusWheel(static_cast<int>(static_cast<short>(wp)));
        return 0;
    }
    if (msg == WM_NOFOCUS_DISMISS) {
        if (g_palette.isNoFocusClipboardActive()) {
            g_palette.hide(false);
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
    if (msg == WM_TRAYICON) {
        if (lp == WM_LBUTTONUP) {
            g_palette.toggle();
            syncHooks();
        } else if (lp == WM_RBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, 1, L"Open QuickPalette");
            AppendMenuW(menu, MF_STRING, 2, L"Open config.ini");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, 3, L"Exit");
            SetForegroundWindow(h);
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, h, nullptr);
            DestroyMenu(menu);
            if (cmd == 1) { g_palette.show(); syncHooks(); }
            else if (cmd == 2) ShellExecuteW(nullptr, L"open", L"notepad.exe", g_config.ini_path.c_str(), nullptr, SW_SHOWNORMAL);
            else if (cmd == 3) PostQuitMessage(0);
        }
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR cmdLine, int) {
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"QuickPaletteSingleInstanceMutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;

    OleInitialize(nullptr);
    Gdiplus::GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    Gdiplus::GdiplusStartup(&gdiToken, &gdiInput, nullptr);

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

    g_palette.create(hInst, &g_config, &g_plugins);
    registerConfiguredHotkey(hostHwnd);

    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hostHwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP_ICON));
    std::wstring tip = g_config.open_with_win_key
        ? (L"QuickPalette (Win / " + g_config.hotkey + L")")
        : (L"QuickPalette (" + g_config.hotkey + L")");
    wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_ADD, &g_nid);

    bool silent = (cmdLine && wcsstr(cmdLine, L"--silent") != nullptr);
    if (!silent) g_palette.show();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_mouseHook) {
        UnhookWindowsHookEx(g_mouseHook);
        g_mouseHook = nullptr;
    }
    if (g_winHook) {
        UnhookWindowsHookEx(g_winHook);
        g_winHook = nullptr;
    }
    RemoveClipboardFormatListener(hostHwnd);
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    UnregisterHotKey(hostHwnd, HOTKEY_ID);
    Gdiplus::GdiplusShutdown(gdiToken);
    OleUninitialize();
    CloseHandle(hMutex);
    return 0;
}
