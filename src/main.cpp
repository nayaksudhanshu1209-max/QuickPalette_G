#include <windows.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <ole2.h>
#include <vector>
#include <memory>
#include "core/config.h"
#include "core/ui_window.h"
#include "core/voice_engine.h"
#include "plugins/register_plugins.h"

static constexpr int HOTKEY_ID = 1;
static constexpr UINT WM_TRAYICON           = WM_APP + 1;
static constexpr UINT WM_REBIND_HOTKEY      = WM_APP + 2;
static constexpr UINT WM_TOGGLE_PALETTE     = WM_APP + 3;
static constexpr UINT WM_NOFOCUS_KEY        = WM_APP + 4;
static constexpr UINT WM_NOFOCUS_DISMISS    = WM_APP + 5;
static constexpr UINT WM_SYNC_NOFOCUS_HOOKS = WM_APP + 6;
static constexpr UINT WM_NOFOCUS_WHEEL      = WM_APP + 7;
static constexpr UINT WM_TOGGLE_AI          = WM_APP + 8;
static constexpr UINT WM_TOGGLE_CLIPBOARD   = WM_APP + 9;
static constexpr UINT WM_TOGGLE_FILES       = WM_APP + 12;
static constexpr UINT WM_VOICE_CTRL_DOWN    = WM_APP + 13;
static constexpr UINT WM_VOICE_CTRL_CANCEL  = WM_APP + 14;
static constexpr UINT WM_VOICE_CTRL_UP      = WM_APP + 15;
static constexpr UINT WM_VOICE_OVERLAY      = WM_APP + 16;
static constexpr UINT WM_VOICE_EXEC_CORE    = WM_APP + 17;
static constexpr UINT_PTR TIMER_TOPMOST     = 99;
static constexpr UINT_PTR TIMER_VOICE_HOLD  = 100;
static constexpr int IDI_APP_ICON = 101;
static constexpr WORD VK_MASK_DUMMY = 0xE8;

static AppConfig g_config;
static PaletteWindow g_palette;
static PaletteWindow g_aiWin;
static PaletteWindow g_cbWin;
static std::vector<std::unique_ptr<IPlugin>> g_plugins;
static NOTIFYICONDATAW g_nid{};
static HWND g_hostHwnd = nullptr;
static HHOOK g_winHook = nullptr;
static HHOOK g_mouseHook = nullptr;
static bool g_winDown = false;
static bool g_winOtherKey = false;
static DWORD g_winVk = 0;
static bool g_suppressCUp = false;
static bool g_suppressVUp = false;
static bool g_winCRepeat = false;
static bool g_winVRepeat = false;
static bool g_suppressFUp = false;
static bool g_winFRepeat = false;
static bool g_topmostTimerOn = false;
static VoiceCommandEngine g_voice;
static bool g_ctrlDown = false;
static bool g_ctrlChorded = false;
static bool g_ctrlHoldActive = false;
static DWORD g_ctrlVk = 0;
static bool g_voiceHoldTimerOn = false;

static void sendVirtualCtrlKeyUp(DWORD vk) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = static_cast<WORD>(vk);
    in.ki.dwFlags = KEYEVENTF_KEYUP | ((vk == VK_RCONTROL) ? KEYEVENTF_EXTENDEDKEY : 0);
    SendInput(1, &in, sizeof(INPUT));
}

static void switchWindowsPowerPlanByVoice(const std::wstring& planKey) {
    static constexpr GUID kBalanced = { 0x381B4222, 0xF694, 0x41F0, { 0x96, 0x85, 0xFF, 0x5B, 0xB2, 0x60, 0xDF, 0x2E } };
    static constexpr GUID kHighPerf = { 0x8C5E7FDA, 0xE8BF, 0x4A96, { 0x9A, 0x85, 0xA6, 0xE2, 0x3A, 0x8C, 0x63, 0x5C } };
    static constexpr GUID kSaver    = { 0xA1841308, 0x3541, 0x4FAB, { 0xBC, 0x81, 0xF7, 0x15, 0x56, 0xF2, 0x0B, 0x4A } };
    const GUID* target = &kBalanced;
    if (planKey == L"high") target = &kHighPerf;
    else if (planKey == L"saver") target = &kSaver;
    using FnPowerSetActive = DWORD(WINAPI*)(HKEY, const GUID*);
    if (HMODULE mod = LoadLibraryW(L"powrprof.dll")) {
        if (auto fn = reinterpret_cast<FnPowerSetActive>(GetProcAddress(mod, "PowerSetActiveScheme"))) {
            fn(nullptr, target);
        }
    }
}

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
    return g_palette.is_visible || g_aiWin.is_visible || g_cbWin.is_visible;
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

// Re-asserts HWND_TOPMOST above external windows (including fullscreen borderless/taskbar)
// while preserving relative Z-order among our 3 windows and never covering Settings/File dialogs
static void reassertTopmostAll() {
    if (!isAnyWindowVisible()) return;
    HWND fg = GetForegroundWindow();
    if (isSettingsHwnd(fg)) return;

    auto isOurs = [](HWND w) {
        return w && (w == g_palette.hwnd || w == g_aiWin.hwnd || w == g_cbWin.hwnd);
    };

    // Walk top-down to capture current relative order of our visible windows and check if any foreign window is above them
    std::vector<HWND> oursOrder;
    bool foreignAbove = false;
    int visibleTargetCount = (g_palette.is_visible ? 1 : 0) + (g_aiWin.is_visible ? 1 : 0) + (g_cbWin.is_visible ? 1 : 0);

    for (HWND cur = GetTopWindow(nullptr); cur && (int)oursOrder.size() < visibleTargetCount; cur = GetWindow(cur, GW_HWNDNEXT)) {
        if (!IsWindowVisible(cur)) continue;
        if (isOurs(cur)) {
            oursOrder.push_back(cur);
        } else if (oursOrder.empty()) {
            // Check if a real foreign visible window sits above our highest window
            RECT wr{};
            if (GetWindowRect(cur, &wr) && (wr.right - wr.left) > 2 && (wr.bottom - wr.top) > 2) {
                foreignAbove = true;
            }
        }
    }

    if (!foreignAbove) return;
    // Raise back-to-front so our own relative Z-order among Palette/AI/Clipboard stays untouched
    for (auto it = oursOrder.rbegin(); it != oursOrder.rend(); ++it) {
        SetWindowPos(*it, HWND_TOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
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

            // 1. Suppress key-up for intercepted Win+C / Win+V / Win+F chords
            if (isUp && vk == 'C' && g_suppressCUp) {
                g_suppressCUp = false;
                g_winCRepeat = false;
                return 1;
            }
            if (isUp && vk == 'V' && g_suppressVUp) {
                g_suppressVUp = false;
                g_winVRepeat = false;
                return 1;
            }
            if (isUp && vk == 'F' && g_suppressFUp) {
                g_suppressFUp = false;
                g_winFRepeat = false;
                return 1;
            }

            // 2. Intercept Win+C (standalone AI), Win+V (standalone Clipboard at cursor), Win+F (direct File Search)
            if (isDown && winHeld && !ctrlDown && !altDown && !shiftDown && (vk == 'C' || vk == 'V' || vk == 'F')) {
                g_winOtherKey = true;
                sendWinChordMask();
                if (vk == 'C') {
                    if (!g_winCRepeat && g_hostHwnd) {
                        g_winCRepeat = true;
                        g_suppressCUp = true;
                        PostMessageW(g_hostHwnd, WM_TOGGLE_AI, 0, 0);
                    }
                    return 1; // Suppress Windows Copilot / Win+C
                }
                if (vk == 'V') {
                    if (!g_winVRepeat && g_hostHwnd) {
                        g_winVRepeat = true;
                        g_suppressVUp = true;
                        PostMessageW(g_hostHwnd, WM_TOGGLE_CLIPBOARD, 0, 0);
                    }
                    return 1; // Suppress Windows native Clipboard History
                }
                if (vk == 'F') {
                    if (!g_winFRepeat && g_hostHwnd) {
                        g_winFRepeat = true;
                        g_suppressFUp = true;
                        PostMessageW(g_hostHwnd, WM_TOGGLE_FILES, 0, 0);
                    }
                    return 1; // Suppress Windows Feedback Hub (Win+F)
                }
            }

            // 3. Intercept navigation keys for the standalone no-focus Clipboard window
            if (g_cbWin.isNoFocusClipboardActive() && !ctrlDown && !altDown) {
                HWND fg = GetForegroundWindow();
                bool otherQpFocused = (fg == g_palette.hwnd || fg == g_aiWin.hwnd || isSettingsHwnd(fg));
                if (!otherQpFocused) {
                    bool isNavKey = (vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT ||
                                     vk == VK_PRIOR || vk == VK_NEXT ||
                                     vk == VK_RETURN || vk == VK_ESCAPE || vk == VK_DELETE || vk == VK_TAB);
                    if (isNavKey) {
                        bool shouldIntercept = false;
                        if (!g_cbWin.isUserDragged()) {
                            // Unpinned Clipboard: arrow/Enter/Esc drive the popup immediately
                            shouldIntercept = true;
                        } else if (vk == VK_ESCAPE) {
                            // Pinned Clipboard after dragging: Esc still closes it cleanly
                            shouldIntercept = true;
                        } else if (g_cbWin.hwnd) {
                            // Pinned Clipboard: only hijack arrows/Enter/Delete when hovering directly over it
                            POINT mp{};
                            RECT wr{};
                            if (GetCursorPos(&mp) && GetWindowRect(g_cbWin.hwnd, &wr) && PtInRect(&wr, mp)) {
                                shouldIntercept = true;
                            }
                        }
                        if (shouldIntercept) {
                            if (isDown && g_hostHwnd) {
                                PostMessageW(g_hostHwnd, WM_NOFOCUS_KEY, static_cast<WPARAM>(vk), 0);
                            }
                            return 1; // Keep target window caret untouched
                        }
                    }
                }
            }

            // 3b. Push-to-Talk Hold-Ctrl Voice Mode (zero conflict with Ctrl+C/V/Space/Scroll)
            bool isCtrlKey = (vk == VK_LCONTROL || vk == VK_RCONTROL);
            if (isCtrlKey) {
                if (isDown) {
                    if (g_ctrlHoldActive && vk == g_ctrlVk) {
                        return 1; // Swallow Ctrl key-repeats while voice mode is active so clicks stay unmodified!
                    }
                    if (!g_ctrlDown && g_config.voice_enabled && !altDown && !shiftDown && !winHeld) {
                        g_ctrlDown = true;
                        g_ctrlChorded = false;
                        g_ctrlVk = vk;
                        if (g_hostHwnd) PostMessageW(g_hostHwnd, WM_VOICE_CTRL_DOWN, 0, 0);
                    }
                } else if (isUp && g_ctrlDown && vk == g_ctrlVk) {
                    bool wasVoiceActive = g_ctrlHoldActive;
                    g_ctrlDown = false;
                    g_ctrlChorded = false;
                    g_ctrlHoldActive = false;
                    g_ctrlVk = 0;
                    if (g_hostHwnd) PostMessageW(g_hostHwnd, WM_VOICE_CTRL_UP, 0, 0);
                    if (wasVoiceActive) {
                        return 1; // Synthetic KEYUP was already sent when voice session started
                    }
                }
            } else if (g_ctrlDown && isDown) {
                // Any Ctrl+<other key> chord immediately cancels pending voice hold (keeps Ctrl+C/V/Space 100% normal)
                if (!g_ctrlHoldActive && !g_ctrlChorded) {
                    g_ctrlChorded = true;
                    if (g_hostHwnd) PostMessageW(g_hostHwnd, WM_VOICE_CTRL_CANCEL, 0, 0);
                }
            }

            // 4. Track Windows key state (solo Win tap opens/toggles main Palette if enabled)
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

// Active while no-focus Clipboard is visible OR while a Ctrl-hold threshold is pending (cancels on Ctrl+Click/Scroll)
static LRESULT CALLBACK lowLevelMouseProc(int nCode, WPARAM wp, LPARAM lp) {
    if (nCode == HC_ACTION && g_ctrlDown && !g_ctrlHoldActive && !g_ctrlChorded) {
        if (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN || wp == WM_MOUSEWHEEL) {
            g_ctrlChorded = true;
            if (g_hostHwnd) PostMessageW(g_hostHwnd, WM_VOICE_CTRL_CANCEL, 0, 0);
        }
    }
    if (nCode == HC_ACTION && g_cbWin.isNoFocusClipboardActive()) {
        const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lp);
        RECT wr{};
        bool hasRect = (g_cbWin.hwnd && GetWindowRect(g_cbWin.hwnd, &wr));
        if (wp == WM_MOUSEWHEEL && hasRect && PtInRect(&wr, ms->pt) && g_hostHwnd) {
            short delta = static_cast<short>(HIWORD(ms->mouseData));
            PostMessageW(g_hostHwnd, WM_NOFOCUS_WHEEL, static_cast<WPARAM>(delta), 0);
            return 1; // Scroll clipboard list without scrolling the background app
        }
        if ((wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN) && !g_cbWin.isUserDragged()) {
            // Only dismiss on outside click if Clipboard has NOT been dragged/pinned by user
            if (hasRect && !PtInRect(&wr, ms->pt) && g_hostHwnd) {
                PostMessageW(g_hostHwnd, WM_NOFOCUS_DISMISS, 0, 0);
            }
        }
    }
    return CallNextHookEx(g_mouseHook, nCode, wp, lp);
}

static void syncHooks() {
    // Keyboard hook stays active so Win+C (AI), Win+V (Clipboard), and Win+F (Files) always work cleanly
    if (!g_winHook) {
        g_winDown = false;
        g_winOtherKey = false;
        g_winVk = 0;
        g_winHook = SetWindowsHookExW(WH_KEYBOARD_LL, lowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
    }

    bool needMouseHook = g_cbWin.isNoFocusClipboardActive() || (g_ctrlDown && !g_ctrlHoldActive && g_voiceHoldTimerOn);
    if (needMouseHook) {
        if (!g_mouseHook) {
            g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, lowLevelMouseProc, GetModuleHandleW(nullptr), 0);
        }
    } else if (g_mouseHook) {
        UnhookWindowsHookEx(g_mouseHook);
        g_mouseHook = nullptr;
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

    std::wstring tip = g_config.open_with_win_key
        ? (L"QuickPalette (Win/" + g_config.hotkey + L" | Win+C AI | Win+V Clip | Win+F Files)")
        : (L"QuickPalette (" + g_config.hotkey + L" | Win+C AI | Win+V Clip | Win+F Files)");
    wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
    if (g_nid.hWnd) {
        Shell_NotifyIconW(NIM_MODIFY, &g_nid);
    }
}

static void refreshAllVisibleWindows() {
    if (g_palette.is_visible) g_palette.updateQuery();
    if (g_aiWin.is_visible)   g_aiWin.updateQuery();
    if (g_cbWin.is_visible)   g_cbWin.updateQuery();
}

static void reloadConfigAcrossAllWindows() {
    g_config.load();
    ShellUtils::setRunAtStartup(g_config.run_at_startup);
    g_palette.rebuildDockActions();
    g_palette.applyAppearance();
    g_aiWin.applyAppearance();
    g_cbWin.applyAppearance();
    for (auto& p : g_plugins) p->onConfigReload(g_palette.ctx);
    g_voice.onConfigReload();
    refreshAllVisibleWindows();
    syncHooks();
}

static void wireCrossWindowRouting() {
    g_palette.sibling_hwnds_ = { g_aiWin.hwnd, g_cbWin.hwnd };
    g_aiWin.sibling_hwnds_   = { g_palette.hwnd, g_cbWin.hwnd };
    g_cbWin.sibling_hwnds_   = { g_palette.hwnd, g_aiWin.hwnd };

    auto openAi = []() {
        if (!g_aiWin.is_visible) g_aiWin.show();
        else { SetForegroundWindow(g_aiWin.hwnd); SetFocus(g_aiWin.hwnd); g_aiWin.ensureTopmost(); }
        syncHooks();
    };
    auto openCb = []() {
        if (!g_cbWin.is_visible) g_cbWin.show();
        else g_cbWin.ensureTopmost();
        syncHooks();
    };
    auto sendImgToAi = [](const std::wstring& path) {
        g_aiWin.attachImageToAiFromExternal(path);
        syncHooks();
    };
    auto openSettings = []() {
        g_palette.openSettingsDirectly();
        syncHooks();
    };

    for (PaletteWindow* w : { &g_palette, &g_aiWin, &g_cbWin }) {
        w->on_open_ai_window   = openAi;
        w->on_open_cb_window   = openCb;
        w->on_send_image_to_ai = sendImgToAi;
        w->on_open_settings    = openSettings;
        w->on_reload_all       = reloadConfigAcrossAllWindows;
        w->on_refresh_all      = refreshAllVisibleWindows;
    }

    // Redirect shared plugin callbacks cleanly to their owning standalone window
    g_palette.ctx.show_answer_card = [](const std::wstring& title, const std::wstring& body) {
        g_aiWin.receiveAnswerCard(title, body);
    };
    g_palette.ctx.attach_ai_image = sendImgToAi;
    g_palette.ctx.refresh_results = refreshAllVisibleWindows;
    g_palette.ctx.reload_config   = reloadConfigAcrossAllWindows;
    g_palette.ctx.activate_chip   = [](const std::wstring& trig) {
        if (trig == L"?") {
            g_palette.hide(false);
            if (!g_aiWin.is_visible) g_aiWin.show();
            syncHooks();
        } else if (trig == L"cb") {
            g_palette.hide(false);
            if (!g_cbWin.is_visible) g_cbWin.show();
            syncHooks();
        } else {
            g_palette.activateChipInternal(trig);
        }
    };
}

static LRESULT CALLBACK hostWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TIMER && wp == TIMER_TOPMOST) {
        reassertTopmostAll();
        return 0;
    }
    if (msg == WM_TIMER && wp == TIMER_VOICE_HOLD) {
        KillTimer(h, TIMER_VOICE_HOLD);
        g_voiceHoldTimerOn = false;
        syncHooks();
        bool stillHeld = g_ctrlDown && !g_ctrlChorded && !g_ctrlHoldActive && g_config.voice_enabled &&
            ((GetAsyncKeyState(static_cast<int>(g_ctrlVk)) & 0x8000) != 0);
        if (stillHeld) {
            g_ctrlHoldActive = true;
            sendVirtualCtrlKeyUp(g_ctrlVk); // Release logical Ctrl so mid-hold voice clicks are pure clicks!
            g_voice.beginHoldSession();
        }
        return 0;
    }
    if (msg == WM_VOICE_CTRL_DOWN) {
        if (g_config.voice_enabled && g_ctrlDown && !g_ctrlChorded && !g_ctrlHoldActive) {
            UINT ms = static_cast<UINT>(std::clamp(g_config.voice_ctrl_hold_ms, 150, 900));
            SetTimer(h, TIMER_VOICE_HOLD, ms, nullptr);
            g_voiceHoldTimerOn = true;
            syncHooks();
        }
        return 0;
    }
    if (msg == WM_VOICE_CTRL_CANCEL) {
        if (g_voiceHoldTimerOn) {
            KillTimer(h, TIMER_VOICE_HOLD);
            g_voiceHoldTimerOn = false;
            syncHooks();
        }
        return 0;
    }
    if (msg == WM_VOICE_CTRL_UP) {
        if (g_voiceHoldTimerOn) {
            KillTimer(h, TIMER_VOICE_HOLD);
            g_voiceHoldTimerOn = false;
        }
        g_voice.endHoldSession();
        syncHooks();
        return 0;
    }
    if (msg == WM_VOICE_OVERLAY) {
        g_voice.handleOverlayUiMessage(wp);
        return 0;
    }
    if (msg == WM_VOICE_EXEC_CORE) {
        g_voice.handleCoreCommandOnUiThread(static_cast<uint32_t>(lp));
        syncHooks();
        return 0;
    }
    if ((msg == WM_HOTKEY && wp == HOTKEY_ID) || msg == WM_TOGGLE_PALETTE) {
        g_palette.toggle();
        syncHooks();
        return 0;
    }
    if (msg == WM_TOGGLE_AI) {
        g_aiWin.toggleFromShortcut();
        syncHooks();
        return 0;
    }
    if (msg == WM_TOGGLE_CLIPBOARD) {
        g_cbWin.toggleFromShortcut();
        syncHooks();
        return 0;
    }
    if (msg == WM_TOGGLE_FILES) {
        g_palette.toggleDirectChip(L"f");
        syncHooks();
        return 0;
    }
    if (msg == WM_NOFOCUS_KEY) {
        g_cbWin.handleNoFocusKey(wp);
        syncHooks();
        return 0;
    }
    if (msg == WM_NOFOCUS_WHEEL) {
        g_cbWin.handleNoFocusWheel(static_cast<int>(static_cast<short>(wp)));
        return 0;
    }
    if (msg == WM_NOFOCUS_DISMISS) {
        if (g_cbWin.isNoFocusClipboardActive() && !g_cbWin.isUserDragged()) {
            g_cbWin.hide(false);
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
            if (g_cbWin.is_visible && !g_cbWin.clip_viewer_open_) g_cbWin.updateQuery();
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
            AppendMenuW(menu, MF_STRING, 4, L"Open AI (Win+C)");
            AppendMenuW(menu, MF_STRING, 5, L"Open Clipboard (Win+V)");
            AppendMenuW(menu, MF_STRING, 6, L"Open File Search (Win+F)");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, 2, L"Open config.ini");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, 3, L"Exit");
            SetForegroundWindow(h);
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, h, nullptr);
            DestroyMenu(menu);
            if (cmd == 1) { g_palette.show(); syncHooks(); }
            else if (cmd == 4) { g_aiWin.show(); syncHooks(); }
            else if (cmd == 5) { g_cbWin.show(); syncHooks(); }
            else if (cmd == 6) { g_palette.showDirectChip(L"f"); syncHooks(); }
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

    // Create 3 fully independent windows (Palette, AI, Clipboard) sharing plugins once
    g_palette.create(hInst, &g_config, &g_plugins, PaletteWindow::WindowRole::Palette, true);
    g_aiWin.create(hInst, &g_config, &g_plugins, PaletteWindow::WindowRole::Ai, false);
    g_cbWin.create(hInst, &g_config, &g_plugins, PaletteWindow::WindowRole::Clipboard, false);
    wireCrossWindowRouting();

    VoiceCommandEngine::HostCallbacks vcb;
    vcb.open_palette   = []() { if (!g_palette.is_visible) g_palette.show(); else g_palette.ensureTopmost(); };
    vcb.close_palette  = []() { g_palette.hide(false); g_aiWin.hide(false); g_cbWin.hide(false); };
    vcb.open_clipboard = []() { if (!g_cbWin.is_visible) g_cbWin.show(); else g_cbWin.ensureTopmost(); };
    vcb.open_files     = []() { g_palette.showDirectChip(L"f"); };
    vcb.open_ai        = []() { if (!g_aiWin.is_visible) g_aiWin.show(); else { SetForegroundWindow(g_aiWin.hwnd); SetFocus(g_aiWin.hwnd); g_aiWin.ensureTopmost(); } };
    vcb.open_settings  = []() { g_palette.openSettingsDirectly(); };
    vcb.refresh_index  = []() { reloadConfigAcrossAllWindows(); };
    vcb.set_power_plan = [](const std::wstring& k) { switchWindowsPowerPlanByVoice(k); };
    vcb.launch_action  = [](const std::wstring& a) { ShellUtils::launchActionString(a); };
    g_voice.init(hInst, hostHwnd, &g_config, WM_VOICE_OVERLAY, WM_VOICE_EXEC_CORE, std::move(vcb));

    registerConfiguredHotkey(hostHwnd);

    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hostHwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP_ICON));
    std::wstring tip = g_config.open_with_win_key
        ? (L"QuickPalette (Win/" + g_config.hotkey + L" | Win+C AI | Win+V Clip | Win+F Files)")
        : (L"QuickPalette (" + g_config.hotkey + L" | Win+C AI | Win+V Clip | Win+F Files)");
    wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_ADD, &g_nid);

    bool silent = (cmdLine && wcsstr(cmdLine, L"--silent") != nullptr);
    if (!silent) g_palette.show();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_voiceHoldTimerOn) {
        KillTimer(hostHwnd, TIMER_VOICE_HOLD);
        g_voiceHoldTimerOn = false;
    }
    g_voice.shutdown();
    if (g_topmostTimerOn) {
        KillTimer(hostHwnd, TIMER_TOPMOST);
        g_topmostTimerOn = false;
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
static constexpr UINT WM_TOGGLE_AI          = WM_APP + 8;
static constexpr UINT WM_TOGGLE_CLIPBOARD   = WM_APP + 9;
static constexpr UINT WM_TOGGLE_FILES       = WM_APP + 12;
static constexpr UINT_PTR TIMER_TOPMOST     = 99;
static constexpr int IDI_APP_ICON = 101;
static constexpr WORD VK_MASK_DUMMY = 0xE8;

static AppConfig g_config;
static PaletteWindow g_palette;
static PaletteWindow g_aiWin;
static PaletteWindow g_cbWin;
static std::vector<std::unique_ptr<IPlugin>> g_plugins;
static NOTIFYICONDATAW g_nid{};
static HWND g_hostHwnd = nullptr;
static HHOOK g_winHook = nullptr;
static HHOOK g_mouseHook = nullptr;
static bool g_winDown = false;
static bool g_winOtherKey = false;
static DWORD g_winVk = 0;
static bool g_suppressCUp = false;
static bool g_suppressVUp = false;
static bool g_winCRepeat = false;
static bool g_winVRepeat = false;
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

static bool isAnyWindowVisible() {
    return g_palette.is_visible || g_aiWin.is_visible || g_cbWin.is_visible;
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

// Re-asserts HWND_TOPMOST above external windows (including fullscreen borderless/taskbar)
// while preserving relative Z-order among our 3 windows and never covering Settings/File dialogs
static void reassertTopmostAll() {
    if (!isAnyWindowVisible()) return;
    HWND fg = GetForegroundWindow();
    if (isSettingsHwnd(fg)) return;

    auto isOurs = [](HWND w) {
        return w && (w == g_palette.hwnd || w == g_aiWin.hwnd || w == g_cbWin.hwnd);
    };

    // Walk top-down to capture current relative order of our visible windows and check if any foreign window is above them
    std::vector<HWND> oursOrder;
    bool foreignAbove = false;
    int visibleTargetCount = (g_palette.is_visible ? 1 : 0) + (g_aiWin.is_visible ? 1 : 0) + (g_cbWin.is_visible ? 1 : 0);

    for (HWND cur = GetTopWindow(nullptr); cur && (int)oursOrder.size() < visibleTargetCount; cur = GetWindow(cur, GW_HWNDNEXT)) {
        if (!IsWindowVisible(cur)) continue;
        if (isOurs(cur)) {
            oursOrder.push_back(cur);
        } else if (oursOrder.empty()) {
            // Check if a real foreign visible window sits above our highest window
            RECT wr{};
            if (GetWindowRect(cur, &wr) && (wr.right - wr.left) > 2 && (wr.bottom - wr.top) > 2) {
                foreignAbove = true;
            }
        }
    }

    if (!foreignAbove) return;
    // Raise back-to-front so our own relative Z-order among Palette/AI/Clipboard stays untouched
    for (auto it = oursOrder.rbegin(); it != oursOrder.rend(); ++it) {
        SetWindowPos(*it, HWND_TOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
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

            // 1. Suppress key-up for intercepted Win+C / Win+V / Win+F chords
            if (isUp && vk == 'C' && g_suppressCUp) {
                g_suppressCUp = false;
                g_winCRepeat = false;
                return 1;
            }
            if (isUp && vk == 'V' && g_suppressVUp) {
                g_suppressVUp = false;
                g_winVRepeat = false;
                return 1;
            }
            if (isUp && vk == 'F' && g_suppressFUp) {
                g_suppressFUp = false;
                g_winFRepeat = false;
                return 1;
            }

            // 2. Intercept Win+C (standalone AI), Win+V (standalone Clipboard at cursor), Win+F (direct File Search)
            if (isDown && winHeld && !ctrlDown && !altDown && !shiftDown && (vk == 'C' || vk == 'V' || vk == 'F')) {
                g_winOtherKey = true;
                sendWinChordMask();
                if (vk == 'C') {
                    if (!g_winCRepeat && g_hostHwnd) {
                        g_winCRepeat = true;
                        g_suppressCUp = true;
                        PostMessageW(g_hostHwnd, WM_TOGGLE_AI, 0, 0);
                    }
                    return 1; // Suppress Windows Copilot / Win+C
                }
                if (vk == 'V') {
                    if (!g_winVRepeat && g_hostHwnd) {
                        g_winVRepeat = true;
                        g_suppressVUp = true;
                        PostMessageW(g_hostHwnd, WM_TOGGLE_CLIPBOARD, 0, 0);
                    }
                    return 1; // Suppress Windows native Clipboard History
                }
                if (vk == 'F') {
                    if (!g_winFRepeat && g_hostHwnd) {
                        g_winFRepeat = true;
                        g_suppressFUp = true;
                        PostMessageW(g_hostHwnd, WM_TOGGLE_FILES, 0, 0);
                    }
                    return 1; // Suppress Windows Feedback Hub (Win+F)
                }
            }

            // 3. Intercept navigation keys for the standalone no-focus Clipboard window
            if (g_cbWin.isNoFocusClipboardActive() && !ctrlDown && !altDown) {
                HWND fg = GetForegroundWindow();
                bool otherQpFocused = (fg == g_palette.hwnd || fg == g_aiWin.hwnd || isSettingsHwnd(fg));
                if (!otherQpFocused) {
                    bool isNavKey = (vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT ||
                                     vk == VK_PRIOR || vk == VK_NEXT ||
                                     vk == VK_RETURN || vk == VK_ESCAPE || vk == VK_DELETE || vk == VK_TAB);
                    if (isNavKey) {
                        bool shouldIntercept = false;
                        if (!g_cbWin.isUserDragged()) {
                            // Unpinned Clipboard: arrow/Enter/Esc drive the popup immediately
                            shouldIntercept = true;
                        } else if (vk == VK_ESCAPE) {
                            // Pinned Clipboard after dragging: Esc still closes it cleanly
                            shouldIntercept = true;
                        } else if (g_cbWin.hwnd) {
                            // Pinned Clipboard: only hijack arrows/Enter/Delete when hovering directly over it
                            POINT mp{};
                            RECT wr{};
                            if (GetCursorPos(&mp) && GetWindowRect(g_cbWin.hwnd, &wr) && PtInRect(&wr, mp)) {
                                shouldIntercept = true;
                            }
                        }
                        if (shouldIntercept) {
                            if (isDown && g_hostHwnd) {
                                PostMessageW(g_hostHwnd, WM_NOFOCUS_KEY, static_cast<WPARAM>(vk), 0);
                            }
                            return 1; // Keep target window caret untouched
                        }
                    }
                }
            }

            // 4. Track Windows key state (solo Win tap opens/toggles main Palette if enabled)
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

// Active ONLY while standalone no-focus Clipboard window is visible; unhooked immediately on close
static LRESULT CALLBACK lowLevelMouseProc(int nCode, WPARAM wp, LPARAM lp) {
    if (nCode == HC_ACTION && g_cbWin.isNoFocusClipboardActive()) {
        const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lp);
        RECT wr{};
        bool hasRect = (g_cbWin.hwnd && GetWindowRect(g_cbWin.hwnd, &wr));
        if (wp == WM_MOUSEWHEEL && hasRect && PtInRect(&wr, ms->pt) && g_hostHwnd) {
            short delta = static_cast<short>(HIWORD(ms->mouseData));
            PostMessageW(g_hostHwnd, WM_NOFOCUS_WHEEL, static_cast<WPARAM>(delta), 0);
            return 1; // Scroll clipboard list without scrolling the background app
        }
        if ((wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN) && !g_cbWin.isUserDragged()) {
            // Only dismiss on outside click if Clipboard has NOT been dragged/pinned by user
            if (hasRect && !PtInRect(&wr, ms->pt) && g_hostHwnd) {
                PostMessageW(g_hostHwnd, WM_NOFOCUS_DISMISS, 0, 0);
            }
        }
    }
    return CallNextHookEx(g_mouseHook, nCode, wp, lp);
}

static void syncHooks() {
    // Keyboard hook stays active so Win+C (AI), Win+V (Clipboard), and Win+F (Files) always work cleanly
    if (!g_winHook) {
        g_winDown = false;
        g_winOtherKey = false;
        g_winVk = 0;
        g_winHook = SetWindowsHookExW(WH_KEYBOARD_LL, lowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
    }

    bool noFocusCb = g_cbWin.isNoFocusClipboardActive();
    if (noFocusCb) {
        if (!g_mouseHook) {
            g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, lowLevelMouseProc, GetModuleHandleW(nullptr), 0);
        }
    } else if (g_mouseHook) {
        UnhookWindowsHookEx(g_mouseHook);
        g_mouseHook = nullptr;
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

    std::wstring tip = g_config.open_with_win_key
        ? (L"QuickPalette (Win/" + g_config.hotkey + L" | Win+C AI | Win+V Clip | Win+F Files)")
        : (L"QuickPalette (" + g_config.hotkey + L" | Win+C AI | Win+V Clip | Win+F Files)");
    wcsncpy_s(g_nid.szTip, tip.c_str(), _TRUNCATE);
    if (g_nid.hWnd) {
        Shell_NotifyIconW(NIM_MODIFY, &g_nid);
    }
}

static void refreshAllVisibleWindows() {
    if (g_palette.is_visible) g_palette.updateQuery();
    if (g_aiWin.is_visible)   g_aiWin.updateQuery();
    if (g_cbWin.is_visible)   g_cbWin.updateQuery();
}

static void reloadConfigAcrossAllWindows() {
    g_config.load();
    ShellUtils::setRunAtStartup(g_config.run_at_startup);
    g_palette.rebuildDockActions();
    g_palette.applyAppearance();
    g_aiWin.applyAppearance();
    g_cbWin.applyAppearance();
    for (auto& p : g_plugins) p->onConfigReload(g_palette.ctx);
    refreshAllVisibleWindows();
    syncHooks();
}

static void wireCrossWindowRouting() {
    g_palette.sibling_hwnds_ = { g_aiWin.hwnd, g_cbWin.hwnd };
    g_aiWin.sibling_hwnds_   = { g_palette.hwnd, g_cbWin.hwnd };
    g_cbWin.sibling_hwnds_   = { g_palette.hwnd, g_aiWin.hwnd };

    auto openAi = []() {
        if (!g_aiWin.is_visible) g_aiWin.show();
        else { SetForegroundWindow(g_aiWin.hwnd); SetFocus(g_aiWin.hwnd); g_aiWin.ensureTopmost(); }
        syncHooks();
    };
    auto openCb = []() {
        if (!g_cbWin.is_visible) g_cbWin.show();
        else g_cbWin.ensureTopmost();
        syncHooks();
    };
    auto sendImgToAi = [](const std::wstring& path) {
        g_aiWin.attachImageToAiFromExternal(path);
        syncHooks();
    };
    auto openSettings = []() {
        g_palette.openSettingsDirectly();
        syncHooks();
    };

    for (PaletteWindow* w : { &g_palette, &g_aiWin, &g_cbWin }) {
        w->on_open_ai_window   = openAi;
        w->on_open_cb_window   = openCb;
        w->on_send_image_to_ai = sendImgToAi;
        w->on_open_settings    = openSettings;
        w->on_reload_all       = reloadConfigAcrossAllWindows;
        w->on_refresh_all      = refreshAllVisibleWindows;
    }

    // Redirect shared plugin callbacks cleanly to their owning standalone window
    g_palette.ctx.show_answer_card = [](const std::wstring& title, const std::wstring& body) {
        g_aiWin.receiveAnswerCard(title, body);
    };
    g_palette.ctx.attach_ai_image = sendImgToAi;
    g_palette.ctx.refresh_results = refreshAllVisibleWindows;
    g_palette.ctx.reload_config   = reloadConfigAcrossAllWindows;
    g_palette.ctx.activate_chip   = [](const std::wstring& trig) {
        if (trig == L"?") {
            g_palette.hide(false);
            if (!g_aiWin.is_visible) g_aiWin.show();
            syncHooks();
        } else if (trig == L"cb") {
            g_palette.hide(false);
            if (!g_cbWin.is_visible) g_cbWin.show();
            syncHooks();
        } else {
            g_palette.activateChipInternal(trig);
        }
    };
}

static LRESULT CALLBACK hostWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TIMER && wp == TIMER_TOPMOST) {
        reassertTopmostAll();
        return 0;
    }
    if ((msg == WM_HOTKEY && wp == HOTKEY_ID) || msg == WM_TOGGLE_PALETTE) {
        g_palette.toggle();
        syncHooks();
        return 0;
    }
    if (msg == WM_TOGGLE_AI) {
        g_aiWin.toggleFromShortcut();
        syncHooks();
        return 0;
    }
    if (msg == WM_TOGGLE_CLIPBOARD) {
        g_cbWin.toggleFromShortcut();
        syncHooks();
        return 0;
    }
    if (msg == WM_TOGGLE_FILES) {
        g_palette.toggleDirectChip(L"f");
        syncHooks();
        return 0;
    }
    if (msg == WM_NOFOCUS_KEY) {
        g_cbWin.handleNoFocusKey(wp);
        syncHooks();
        return 0;
    }
    if (msg == WM_NOFOCUS_WHEEL) {
        g_cbWin.handleNoFocusWheel(static_cast<int>(static_cast<short>(wp)));
        return 0;
    }
    if (msg == WM_NOFOCUS_DISMISS) {
        if (g_cbWin.isNoFocusClipboardActive() && !g_cbWin.isUserDragged()) {
            g_cbWin.hide(false);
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
            if (g_cbWin.is_visible && !g_cbWin.clip_viewer_open_) g_cbWin.updateQuery();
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
            AppendMenuW(menu, MF_STRING, 4, L"Open AI (Win+C)");
            AppendMenuW(menu, MF_STRING, 5, L"Open Clipboard (Win+V)");
            AppendMenuW(menu, MF_STRING, 6, L"Open File Search (Win+F)");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, 2, L"Open config.ini");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, 3, L"Exit");
            SetForegroundWindow(h);
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, h, nullptr);
            DestroyMenu(menu);
            if (cmd == 1) { g_palette.show(); syncHooks(); }
            else if (cmd == 4) { g_aiWin.show(); syncHooks(); }
            else if (cmd == 5) { g_cbWin.show(); syncHooks(); }
            else if (cmd == 6) { g_palette.showDirectChip(L"f"); syncHooks(); }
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

    // Create 3 fully independent windows (Palette, AI, Clipboard) sharing plugins once
    g_palette.create(hInst, &g_config, &g_plugins, PaletteWindow::WindowRole::Palette, true);
    g_aiWin.create(hInst, &g_config, &g_plugins, PaletteWindow::WindowRole::Ai, false);
    g_cbWin.create(hInst, &g_config, &g_plugins, PaletteWindow::WindowRole::Clipboard, false);
    wireCrossWindowRouting();

    registerConfiguredHotkey(hostHwnd);

    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hostHwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP_ICON));
    std::wstring tip = g_config.open_with_win_key
        ? (L"QuickPalette (Win/" + g_config.hotkey + L" | Win+C AI | Win+V Clip | Win+F Files)")
        : (L"QuickPalette (" + g_config.hotkey + L" | Win+C AI | Win+V Clip | Win+F Files)");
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
