#include <windows.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <ole2.h>
#include <vector>
#include <memory>
#include <string>
#include "core/config.h"
#include "core/ui_window.h"
#include "plugins/register_plugins.h"

static constexpr int HOTKEY_ID = 1;
static constexpr UINT WM_TRAYICON       = WM_APP + 1;
static constexpr UINT WM_REBIND_HOTKEY  = WM_APP + 2;
static constexpr UINT WM_TOGGLE_PALETTE = WM_APP + 3;
static constexpr UINT WM_SYNC_HOOKS     = WM_APP + 6;
static constexpr UINT WM_TOGGLE_FILES   = WM_APP + 12;
static constexpr UINT_PTR TIMER_TOPMOST = 99;
static constexpr int IDI_APP_ICON = 101;
static constexpr WORD VK_MASK_DUMMY = 0xE8;

static AppConfig g_config;
static PaletteWindow g_palette;
static std::vector<std::unique_ptr<IPlugin>> g_plugins;
static NOTIFYICONDATAW g_nid{};
static HWND g_hostHwnd = nullptr;
static HHOOK g_winHook = nullptr;
static bool g_winDown = false;
static bool g_winOtherKey = false;
static DWORD g_winVk = 0;
static bool g_suppressFUp = false;
static bool g_winFRepeat = false;
static bool g_topmostTimerOn = false;

static void sendWinChordMask() {
    INPUT mask[2]{};
    mask[0].type = INPUT_KEYBOARD;
    mask[0].ki.wVk = VK_MASK_DUMMY;
    mask[1].type = INPUT_KEYBOARD;
    mask[1].ki.wVk = VK_MASK_DUMMY;
    mask[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, mask, sizeof(INPUT));
}

static bool isSettingsHwnd(HWND h) {
    if (!h) return false;
    wchar_t cls[64]{};
    GetClassNameW(h, cls, 64);
    if (wcscmp(cls, L"QuickPaletteModernSettingsClass") == 0) return true;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    return (pid == GetCurrentProcessId() && wcscmp(cls, L"#32770") == 0);
}

static void syncTopmostTimer() {
    if (!g_hostHwnd) return;
    if (g_palette.is_visible && !g_topmostTimerOn) {
        SetTimer(g_hostHwnd, TIMER_TOPMOST, 650, nullptr);
        g_topmostTimerOn = true;
    } else if (!g_palette.is_visible && g_topmostTimerOn) {
        KillTimer(g_hostHwnd, TIMER_TOPMOST);
        g_topmostTimerOn = false;
    }
}

static void reassertTopmost() {
    if (!g_palette.is_visible || !g_palette.hwnd) return;
    HWND fg = GetForegroundWindow();
    if (isSettingsHwnd(fg)) return;

    for (HWND cur = GetTopWindow(nullptr); cur; cur = GetWindow(cur, GW_HWNDNEXT)) {
        if (!IsWindowVisible(cur)) continue;
        if (cur == g_palette.hwnd) return; // Already on top
        RECT wr{};
        if (GetWindowRect(cur, &wr) && (wr.right - wr.left) > 2 && (wr.bottom - wr.top) > 2) {
            SetWindowPos(g_palette.hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            return;
        }
    }
}

static LRESULT CALLBACK lowLevelKeyboardProc(int nCode, WPARAM wp, LPARAM lp) {
    if (nCode == HC_ACTION) {
        const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
        if (!(kb->flags & LLKHF_INJECTED)) {
            bool isDown = (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN);
            bool isUp   = (wp == WM_KEYUP   || wp == WM_SYSKEYUP);
            DWORD vk = kb->vkCode;
            bool ctrlDown  = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
            bool altDown   = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
            bool shiftDown = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
            bool winHeld   = ((GetAsyncKeyState(VK_LWIN) & 0x8000) != 0) ||
                             ((GetAsyncKeyState(VK_RWIN) & 0x8000) != 0);

            // 1. Suppress key-up for intercepted Win+F chord
            if (isUp && vk == 'F' && g_suppressFUp) {
                g_suppressFUp = false;
                g_winFRepeat = false;
                return 1;
            }

            // 2. Intercept Win+F (Direct File Search)
            if (isDown && winHeld && !ctrlDown && !altDown && !shiftDown && vk == 'F') {
                g_winOtherKey = true;
                sendWinChordMask();
                if (!g_winFRepeat && g_hostHwnd) {
                    g_winFRepeat = true;
                    g_suppressFUp = true;
                    PostMessageW(g_hostHwnd, WM_TOGGLE_FILES, 0, 0);
                }
                return 1; // Suppress Windows Feedback Hub (Win+F)
            }

            // 3. Track Windows key state (solo Win tap opens/toggles QuickPalette if enabled)
            bool isWin = (vk == VK_LWIN || vk == VK_RWIN);
            if (isWin) {
                if (isDown) {
                    bool isRepeat = g_winDown && (vk == g_winVk) &&
                        ((GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) != 0);
                    if (!isRepeat) {
                        g_winDown = true;
                        g_winOtherKey = false;
                        g_winVk = vk;
                    }
                } else if (isUp) {
                    bool soloTap = g_winDown && !g_winOtherKey && (vk == g_winVk);
                    g_winDown = false;
                    g_winOtherKey = false;
                    g_winVk = 0;

                    if (soloTap && g_config.open_with_win_key && g_hostHwnd) {
                        sendWinChordMask();
                        PostMessageW(g_hostHwnd, WM_TOGGLE_PALETTE, 0, 0);
                    }
                }
            } else if (g_winDown && isDown) {
                g_winOtherKey = true;
            }
        }
    }
    return CallNextHookEx(g_winHook, nCode, wp, lp);
}

static void syncHooks() {
    if (!g_winHook) {
        g_winDown = false;
        g_winOtherKey = false;
        g_winVk = 0;
        g_winHook = SetWindowsHookExW(WH_KEYBOARD_LL, lowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
    }
    syncTopmostTimer();
}

static void registerConfiguredHotkey(HWND hostHwnd) {
    UnregisterHotKey(hostHwnd, HOTKEY_ID);
    UINT mods = 0, vk = 0;
    if (g_config.parseHotkey(mods, vk)) {
        RegisterHotKey(hostHwnd, HOTKEY_ID, mods | MOD_NOREPEAT, vk);
    }
    syncHooks();

    std::wstring modeTag = AppConfig::isInstalledMode() ? L"" : L" [Portable]";
    std::wstring tip = g_config.open_with_win_key
        ? (L"QuickPalette" + modeTag + L" (Win/" + g_config.hotkey + L" | Win+F Files)")
        : (L"QuickPalette" + modeTag + L" (" + g_config.hotkey + L" | Win+F Files)");
    wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
    if (g_nid.hWnd) {
        Shell_NotifyIconW(NIM_MODIFY, &g_nid);
    }
}

static LRESULT CALLBACK hostWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CLOSE) {
        // Allows installers/upgraders (Inno Setup CloseApplications) to close QuickPalette gracefully
        PostQuitMessage(0);
        return 0;
    }
    if (msg == WM_TIMER && wp == TIMER_TOPMOST) {
        reassertTopmost();
        return 0;
    }
    if ((msg == WM_HOTKEY && wp == HOTKEY_ID) || msg == WM_TOGGLE_PALETTE) {
        g_palette.toggle();
        syncHooks();
        return 0;
    }
    if (msg == WM_TOGGLE_FILES) {
        g_palette.toggleDirectChip(L"f");
        syncHooks();
        return 0;
    }
    if (msg == WM_SYNC_HOOKS) {
        syncHooks();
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
            AppendMenuW(menu, MF_STRING, 4, L"Open File Search (Win+F)");
            AppendMenuW(menu, MF_STRING, 5, L"Settings (Ctrl+,)");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            std::wstring cfgLabel = AppConfig::isInstalledMode()
                ? L"Open config.ini (Installed)"
                : L"Open config.ini (Portable)";
            AppendMenuW(menu, MF_STRING, 2, cfgLabel.c_str());
            AppendMenuW(menu, MF_STRING, 6, L"Open Data Folder");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, 3, L"Exit");
            SetForegroundWindow(h);
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, h, nullptr);
            DestroyMenu(menu);
            if (cmd == 1) { g_palette.show(); syncHooks(); }
            else if (cmd == 4) { g_palette.showDirectChip(L"f"); syncHooks(); }
            else if (cmd == 5) { g_palette.openSettingsDirectly(); syncHooks(); }
            else if (cmd == 2) ShellExecuteW(nullptr, L"open", L"notepad.exe", g_config.ini_path.c_str(), nullptr, SW_SHOWNORMAL);
            else if (cmd == 6) ShellExecuteW(nullptr, L"open", AppConfig::getDataDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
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
    HWND hostHwnd = CreateWindowExW(0, wc.lpszClassName, L"QuickPalette", 0, 0, 0, 0, 0, nullptr, nullptr, hInst, nullptr);
    g_hostHwnd = hostHwnd;

    g_palette.create(hInst, &g_config, &g_plugins);
    registerConfiguredHotkey(hostHwnd);

    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hostHwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP_ICON));
    std::wstring modeTag = AppConfig::isInstalledMode() ? L"" : L" [Portable]";
    std::wstring tip = g_config.open_with_win_key
        ? (L"QuickPalette" + modeTag + L" (Win/" + g_config.hotkey + L" | Win+F Files)")
        : (L"QuickPalette" + modeTag + L" (" + g_config.hotkey + L" | Win+F Files)");
    wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_ADD, &g_nid);

    bool silent = (cmdLine && wcsstr(cmdLine, L"--silent") != nullptr);
    if (!silent) g_palette.show();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_topmostTimerOn) {
        KillTimer(hostHwnd, TIMER_TOPMOST);
        g_topmostTimerOn = false;
    }
    if (g_winHook) {
        UnhookWindowsHookEx(g_winHook);
        g_winHook = nullptr;
    }
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    UnregisterHotKey(hostHwnd, HOTKEY_ID);
    Gdiplus::GdiplusShutdown(gdiToken);
    OleUninitialize();
    CloseHandle(hMutex);
    return 0;
}
