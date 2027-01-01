#include <windows.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <ole2.h>
#include <vector>
#include <memory>
#include <string>
#include "core/config.h"
#include "core/http_utils.h"
#include "core/ui_window.h"
#include "plugins/register_plugins.h"

static constexpr int HOTKEY_ID       = 1;
static constexpr int HOTKEY_AI_ID    = 2;
static constexpr int HOTKEY_FILES_ID = 3;
static constexpr int HOTKEY_SNIP_ID  = 4;
static constexpr UINT WM_TRAYICON       = WM_APP + 1;
static constexpr UINT WM_REBIND_HOTKEY  = WM_APP + 2;
static constexpr UINT WM_TOGGLE_PALETTE = WM_APP + 3;
static constexpr UINT WM_SYNC_HOOKS     = WM_APP + 6;
static constexpr UINT WM_TOGGLE_AI      = WM_APP + 8;
static constexpr UINT WM_TOGGLE_FILES   = WM_APP + 12;
static constexpr UINT WM_HIDE_ALL       = WM_APP + 13;
static constexpr UINT WM_SNIP_TO_AI     = WM_APP + 14;
static constexpr UINT_PTR TIMER_TOPMOST = 99;
static constexpr int IDI_APP_ICON = 101;
static constexpr WORD VK_MASK_DUMMY = 0xE8;

static AppConfig g_config;
static PaletteWindow g_palette;
static PaletteWindow g_aiWin;
static std::vector<std::unique_ptr<IPlugin>> g_plugins;
static NOTIFYICONDATAW g_nid{};
static HWND g_hostHwnd = nullptr;
static HHOOK g_winHook = nullptr;
static bool g_winDown = false;
static bool g_winOtherKey = false;
static DWORD g_winVk = 0;
static bool g_suppressCUp = false;
static bool g_winCRepeat = false;
static bool g_suppressFUp = false;
static bool g_winFRepeat = false;
static bool g_topmostTimerOn = false;
static bool g_regHotAi = false;
static bool g_regHotFiles = false;
static bool g_regHotSnip  = false;
static bool g_suppressSnipUp = false;
static bool g_winSnipRepeat  = false;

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

static bool isAnyWindowVisible() {
    return g_palette.is_visible || g_aiWin.is_visible;
}

static void syncTopmostTimer() {
    if (!g_hostHwnd) return;
    bool need = isAnyWindowVisible();
    if (need && !g_topmostTimerOn) {
        SetTimer(g_hostHwnd, TIMER_TOPMOST, 650, nullptr);
        g_topmostTimerOn = true;
    } else if (!need && g_topmostTimerOn) {
        KillTimer(g_hostHwnd, TIMER_TOPMOST);
        g_topmostTimerOn = false;
    }
}

static void reassertTopmostAll() {
    if (!isAnyWindowVisible()) return;
    HWND fg = GetForegroundWindow();
    if (isSettingsHwnd(fg)) return;

    auto isOurs = [](HWND w) {
        return w && (w == g_palette.hwnd || w == g_aiWin.hwnd);
    };

    std::vector<HWND> oursOrder;
    bool foreignAbove = false;
    int visibleTargetCount = (g_palette.is_visible ? 1 : 0) + (g_aiWin.is_visible ? 1 : 0);

    for (HWND cur = GetTopWindow(nullptr); cur && (int)oursOrder.size() < visibleTargetCount; cur = GetWindow(cur, GW_HWNDNEXT)) {
        if (!IsWindowVisible(cur)) continue;
        if (isOurs(cur)) {
            oursOrder.push_back(cur);
        } else if (oursOrder.empty()) {
            RECT wr{};
            if (GetWindowRect(cur, &wr) && (wr.right - wr.left) > 2 && (wr.bottom - wr.top) > 2) {
                foreignAbove = true;
            }
        }
    }

    if (!foreignAbove) return;
    for (auto it = oursOrder.rbegin(); it != oursOrder.rend(); ++it) {
        SetWindowPos(*it, HWND_TOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
}

// Optional low-level keyboard hook used ONLY when:
//   (a) User enables solo Windows-key tap in Settings (open_with_win_key == true), OR
//   (b) Windows reserved Win+C / Win+F so RegisterHotKey() could not bind them.
// Privacy guarantee: inspects only VK_LWIN, VK_RWIN, and fallback 'C'/'F' chords;
// never records, buffers, logs, or transmits any keystroke data.
static LRESULT CALLBACK lowLevelKeyboardProc(int nCode, WPARAM wp, LPARAM lp) {
    if (nCode == HC_ACTION) {
        const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
        if (!(kb->flags & LLKHF_INJECTED)) {
            bool isDown = (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN);
            bool isUp   = (wp == WM_KEYUP   || wp == WM_SYSKEYUP);
            DWORD vk = kb->vkCode;

            // 1. Suppress key-up for fallback-intercepted Win+C / Win+F chords
            if (isUp && vk == 'C' && g_suppressCUp) {
                g_suppressCUp = false;
                g_winCRepeat = false;
                return 1;
            }
            if (isUp && vk == 'F' && g_suppressFUp) {
                g_suppressFUp = false;
                g_winFRepeat = false;
                return 1;
            }
            if (isUp && vk == 'C' && g_suppressSnipUp) {
                g_suppressSnipUp = false;
                g_winSnipRepeat = false;
                return 1;
            }

            // 2. Fallback Win+C / Win+Shift+C / Win+F interception ONLY if RegisterHotKey() was blocked by the OS
            if (isDown && ((!g_regHotAi && vk == 'C') || (!g_regHotSnip && vk == 'C') || (!g_regHotFiles && vk == 'F'))) {
                bool ctrlDown  = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                bool altDown   = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
                bool shiftDown = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                bool winHeld   = ((GetAsyncKeyState(VK_LWIN) & 0x8000) != 0) ||
                                 ((GetAsyncKeyState(VK_RWIN) & 0x8000) != 0);
                if (winHeld && !ctrlDown && !altDown && shiftDown && vk == 'C' && !g_regHotSnip) {
                    g_winOtherKey = true;
                    sendWinChordMask();
                    if (!g_winSnipRepeat && g_hostHwnd) {
                        g_winSnipRepeat = true;
                        g_suppressSnipUp = true;
                        PostMessageW(g_hostHwnd, WM_SNIP_TO_AI, 0, 0);
                    }
                    return 1;
                }
                if (winHeld && !ctrlDown && !altDown && !shiftDown) {
                    g_winOtherKey = true;
                    sendWinChordMask();
                    if (vk == 'C' && !g_regHotAi) {
                        if (!g_winCRepeat && g_hostHwnd) {
                            g_winCRepeat = true;
                            g_suppressCUp = true;
                            PostMessageW(g_hostHwnd, WM_TOGGLE_AI, 0, 0);
                        }
                        return 1;
                    }
                    if (vk == 'F' && !g_regHotFiles) {
                        if (!g_winFRepeat && g_hostHwnd) {
                            g_winFRepeat = true;
                            g_suppressFUp = true;
                            PostMessageW(g_hostHwnd, WM_TOGGLE_FILES, 0, 0);
                        }
                        return 1;
                    }
                }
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
    // Only install WH_KEYBOARD_LL when solo Windows-key tap is enabled or OS blocked RegisterHotKey for Win+C / Win+F
    bool needHook = g_config.open_with_win_key || !g_regHotAi || !g_regHotFiles || !g_regHotSnip;
    if (needHook && !g_winHook) {
        g_winDown = false;
        g_winOtherKey = false;
        g_winVk = 0;
        g_winHook = SetWindowsHookExW(WH_KEYBOARD_LL, lowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
    } else if (!needHook && g_winHook) {
        UnhookWindowsHookEx(g_winHook);
        g_winHook = nullptr;
        g_winDown = false;
        g_winOtherKey = false;
        g_winVk = 0;
        g_suppressCUp = g_winCRepeat = g_suppressFUp = g_winFRepeat = g_suppressSnipUp = g_winSnipRepeat = false;
    }
    syncTopmostTimer();
}

static void registerConfiguredHotkey(HWND hostHwnd) {
    UnregisterHotKey(hostHwnd, HOTKEY_ID);
    UnregisterHotKey(hostHwnd, HOTKEY_AI_ID);
    UnregisterHotKey(hostHwnd, HOTKEY_FILES_ID);
    UnregisterHotKey(hostHwnd, HOTKEY_SNIP_ID);

    UINT mods = 0, vk = 0;
    if (g_config.parseHotkey(mods, vk)) {
        RegisterHotKey(hostHwnd, HOTKEY_ID, mods | MOD_NOREPEAT, vk);
    }
    // Prefer standard RegisterHotKey() for Win+C and Win+F before falling back to WH_KEYBOARD_LL
    g_regHotAi    = (RegisterHotKey(hostHwnd, HOTKEY_AI_ID,    MOD_WIN | MOD_NOREPEAT, 'C') != FALSE);
    g_regHotFiles = (RegisterHotKey(hostHwnd, HOTKEY_FILES_ID, MOD_WIN | MOD_NOREPEAT, 'F') != FALSE);
    g_regHotSnip  = (RegisterHotKey(hostHwnd, HOTKEY_SNIP_ID,  MOD_WIN | MOD_SHIFT | MOD_NOREPEAT, 'C') != FALSE);
    syncHooks();

    std::wstring modeTag = AppConfig::isInstalledMode() ? L"" : L" [Portable]";
    std::wstring tip = g_config.open_with_win_key
        ? (L"QuickPalette" + modeTag + L" (Win/" + g_config.hotkey + L" | Win+C AI Chat | Win+F Files)")
        : (L"QuickPalette" + modeTag + L" (" + g_config.hotkey + L" | Win+C AI Chat | Win+F Files)");
    wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
    if (g_nid.hWnd) {
        Shell_NotifyIconW(NIM_MODIFY, &g_nid);
    }
}

static void refreshAllVisibleWindows() {
    if (g_palette.is_visible) g_palette.updateQuery();
    if (g_aiWin.is_visible)   g_aiWin.updateQuery();
}

static void reloadConfigAcrossAllWindows() {
    g_config.load();
    ShellUtils::setRunAtStartup(g_config.run_at_startup);
    g_palette.rebuildDockActions();
    g_palette.applyAppearance();
    g_aiWin.applyAppearance();
    for (auto& p : g_plugins) p->onConfigReload(g_palette.ctx);
    refreshAllVisibleWindows();
    syncHooks();
}

static void wireCrossWindowRouting() {
    g_palette.sibling_hwnds_ = { g_aiWin.hwnd };
    g_aiWin.sibling_hwnds_   = { g_palette.hwnd };

    auto openAi = []() {
        if (g_palette.is_visible) g_palette.hide(false);
        if (!g_aiWin.is_visible) g_aiWin.show();
        else { SetForegroundWindow(g_aiWin.hwnd); SetFocus(g_aiWin.hwnd); g_aiWin.ensureTopmost(); }
        syncHooks();
    };
    auto sendImgToAi = [](const std::wstring& path) {
        g_aiWin.attachImageToAiFromExternal(path);
        syncHooks();
    };
    auto openSettings = []() {
        // Always hide topmost AI & Palette windows first so Settings opens cleanly in front
        if (g_aiWin.is_visible) g_aiWin.hide(g_aiWin.isAnswerOpen());
        if (g_palette.is_visible) g_palette.hide(false);
        g_palette.openSettingsDirectly();
        syncHooks();
    };

    auto snipToAi = []() {
        if (g_hostHwnd) PostMessageW(g_hostHwnd, WM_SNIP_TO_AI, 0, 0);
    };
    for (PaletteWindow* w : { &g_palette, &g_aiWin }) {
        w->on_open_ai_window   = openAi;
        w->on_send_image_to_ai = sendImgToAi;
        w->on_open_settings    = openSettings;
        w->on_reload_all       = reloadConfigAcrossAllWindows;
        w->on_refresh_all      = refreshAllVisibleWindows;
        w->on_snip_to_ai       = snipToAi;
    }

    g_palette.ctx.show_answer_card = [](const std::wstring& title, const std::wstring& body) {
        if (g_palette.is_visible && g_palette.active_chip.has_value() &&
            g_palette.active_chip->trigger == L"?" && !g_aiWin.is_visible) {
            g_palette.receiveAnswerCard(title, body);
        } else {
            g_aiWin.receiveAnswerCard(title, body);
        }
    };
    g_palette.ctx.hide_palette    = []() {
        if (g_hostHwnd) PostMessageW(g_hostHwnd, WM_HIDE_ALL, 0, 0);
    };
    g_palette.ctx.attach_ai_image = sendImgToAi;
    g_palette.ctx.refresh_results = refreshAllVisibleWindows;
    g_palette.ctx.reload_config   = reloadConfigAcrossAllWindows;
    g_palette.ctx.activate_chip   = [](const std::wstring& trig) {
        if (trig == L"?") {
            g_palette.hide(false);
            if (!g_aiWin.is_visible) g_aiWin.show();
            else { SetForegroundWindow(g_aiWin.hwnd); SetFocus(g_aiWin.hwnd); g_aiWin.ensureTopmost(); }
            syncHooks();
        } else {
            g_palette.activateChipInternal(trig);
        }
    };
}

static LRESULT CALLBACK hostWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CLOSE) {
        // Allows Inno Setup CloseApplications to close QuickPalette gracefully on upgrade/uninstall
        PostQuitMessage(0);
        return 0;
    }
    if (msg == WM_TIMER && wp == TIMER_TOPMOST) {
        reassertTopmostAll();
        return 0;
    }
    if ((msg == WM_HOTKEY && wp == HOTKEY_ID) || msg == WM_TOGGLE_PALETTE) {
        if (g_aiWin.is_visible && !g_palette.is_visible) {
            g_aiWin.hide(g_aiWin.isAnswerOpen());
        }
        g_palette.toggle();
        syncHooks();
        return 0;
    }
    if ((msg == WM_HOTKEY && wp == HOTKEY_AI_ID) || msg == WM_TOGGLE_AI) {
        if (g_palette.is_visible) {
            g_palette.hide(false);
            if (!g_aiWin.is_visible) g_aiWin.show();
            else { SetForegroundWindow(g_aiWin.hwnd); SetFocus(g_aiWin.hwnd); g_aiWin.ensureTopmost(); }
        } else {
            g_aiWin.toggleFromShortcut();
        }
        syncHooks();
        return 0;
    }
    if ((msg == WM_HOTKEY && wp == HOTKEY_FILES_ID) || msg == WM_TOGGLE_FILES) {
        if (g_aiWin.is_visible) g_aiWin.hide(g_aiWin.isAnswerOpen());
        g_palette.toggleDirectChip(L"f");
        syncHooks();
        return 0;
    }
    if ((msg == WM_HOTKEY && wp == HOTKEY_SNIP_ID) || msg == WM_SNIP_TO_AI) {
        if (g_palette.is_visible) g_palette.hide(false);
        g_aiWin.captureSnipToAi();
        syncHooks();
        return 0;
    }
    if (msg == WM_HIDE_ALL) {
        if (g_aiWin.is_visible) g_aiWin.hide(false);
        if (g_palette.is_visible) g_palette.hide(false);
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
            AppendMenuW(menu, MF_STRING, 4, L"Open AI Chat (Win+C)");
            AppendMenuW(menu, MF_STRING, 8, L"Snip Region to AI (Win+Shift+C)");
            AppendMenuW(menu, MF_STRING, 5, L"Open File Search (Win+F)");
            AppendMenuW(menu, MF_STRING, 6, L"Settings (Ctrl+,)");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            std::wstring cfgLabel = AppConfig::isInstalledMode()
                ? L"Open config.ini (Installed)"
                : L"Open config.ini (Portable)";
            AppendMenuW(menu, MF_STRING, 2, cfgLabel.c_str());
            AppendMenuW(menu, MF_STRING, 7, L"Open Data Folder");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, 3, L"Exit");
            SetForegroundWindow(h);
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, h, nullptr);
            DestroyMenu(menu);
            if (cmd == 1) { if (g_aiWin.is_visible) g_aiWin.hide(g_aiWin.isAnswerOpen()); g_palette.show(); syncHooks(); }
            else if (cmd == 4) { if (g_palette.is_visible) g_palette.hide(false); g_aiWin.show(); syncHooks(); }
            else if (cmd == 8) { if (g_palette.is_visible) g_palette.hide(false); g_aiWin.captureSnipToAi(); syncHooks(); }
            else if (cmd == 5) { if (g_aiWin.is_visible) g_aiWin.hide(g_aiWin.isAnswerOpen()); g_palette.showDirectChip(L"f"); syncHooks(); }
            else if (cmd == 6) { if (g_aiWin.is_visible) g_aiWin.hide(g_aiWin.isAnswerOpen()); if (g_palette.is_visible) g_palette.hide(false); g_palette.openSettingsDirectly(); syncHooks(); }
            else if (cmd == 2) ShellExecuteW(nullptr, L"open", L"notepad.exe", g_config.ini_path.c_str(), nullptr, SW_SHOWNORMAL);
            else if (cmd == 7) ShellExecuteW(nullptr, L"open", AppConfig::getDataDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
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
    g_config.run_at_startup = ShellUtils::isRunAtStartupEnabled();
    ShellUtils::cleanupStaleTempImages(24);
    registerAllPlugins(g_plugins);

    WNDCLASSW wc{};
    wc.lpfnWndProc = hostWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"QuickPaletteHostClass";
    RegisterClassW(&wc);
    HWND hostHwnd = CreateWindowExW(0, wc.lpszClassName, L"QuickPalette", 0, 0, 0, 0, 0, nullptr, nullptr, hInst, nullptr);
    g_hostHwnd = hostHwnd;

    // Create 2 independent windows (Palette + NVIDIA AI) sharing plugins once
    g_palette.create(hInst, &g_config, &g_plugins, PaletteWindow::WindowRole::Palette, true);
    g_aiWin.create(hInst, &g_config, &g_plugins, PaletteWindow::WindowRole::Ai, false);
    wireCrossWindowRouting();

    registerConfiguredHotkey(hostHwnd);

    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hostHwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP_ICON));
    std::wstring modeTag = AppConfig::isInstalledMode() ? L"" : L" [Portable]";
    std::wstring tip = g_config.open_with_win_key
        ? (L"QuickPalette" + modeTag + L" (Win/" + g_config.hotkey + L" | Win+C AI Chat | Win+F Files)")
        : (L"QuickPalette" + modeTag + L" (" + g_config.hotkey + L" | Win+C AI Chat | Win+F Files)");
    wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_ADD, &g_nid);

    bool silent = (cmdLine && wcsstr(cmdLine, L"--silent") != nullptr);
    if (!silent) g_palette.show();

    MSG msg{};
    BOOL msgResult = 0;
    while ((msgResult = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (msgResult == -1) {
        const DWORD err = GetLastError();
        wchar_t errBuf[128]{};
        swprintf_s(errBuf, L"QuickPalette: GetMessageW failed (Win32 error %lu)\n", err);
        OutputDebugStringW(errBuf);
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
    UnregisterHotKey(hostHwnd, HOTKEY_AI_ID);
    UnregisterHotKey(hostHwnd, HOTKEY_FILES_ID);
    UnregisterHotKey(hostHwnd, HOTKEY_SNIP_ID);

    // Flush any pending debounced frecency/OCR mode changes cleanly on exit
    g_palette.flushDebouncedConfigSave();
    g_aiWin.flushDebouncedConfigSave();

    // 1. Destroy UI windows first so timers & UI OCR workers stop cleanly
    if (g_aiWin.hwnd && IsWindow(g_aiWin.hwnd)) DestroyWindow(g_aiWin.hwnd);
    if (g_palette.hwnd && IsWindow(g_palette.hwnd)) DestroyWindow(g_palette.hwnd);
    if (hostHwnd && IsWindow(hostHwnd)) DestroyWindow(hostHwnd);

    // 2. Cancel & wait for all plugin background workers BEFORE destroying plugins/config/WinHTTP
    for (auto& p : g_plugins) {
        if (p) p->shutdown();
    }
    g_plugins.clear();

    // 3. Release shared WinHTTP sessions cleanly after all workers have exited
    HttpUtils::shutdownSharedSessions();

    Gdiplus::GdiplusShutdown(gdiToken);
    OleUninitialize();
    CloseHandle(hMutex);
    return (msgResult == -1) ? 1 : 0;
}
