#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shellapi.h>
#include <ole2.h>
#include <string>

namespace ShellUtils {

    // Enable Dark Glassy Blur (Win10 + Win11)
    inline void enableGlassEffect(HWND hwnd) {
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
        int corner = 2; // DWMWCP_ROUND (Win11)
        DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));

        struct ACCENT_POLICY { int AccentState; int AccentFlags; int GradientColor; int AnimationId; };
        struct WINDOWCOMPOSITIONATTRIBDATA { int Attrib; PVOID pvData; SIZE_T cbData; };
        using pSetWCA = BOOL(WINAPI*)(HWND, WINDOWCOMPOSITIONATTRIBDATA*);

        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (user32) {
            auto fn = reinterpret_cast<pSetWCA>(GetProcAddress(user32, "SetWindowCompositionAttribute"));
            if (fn) {
                // ACCENT_ENABLE_BLURBEHIND (3) stays silky smooth on 4GB RAM / low-end GPUs
                ACCENT_POLICY policy{ 3, 2, (int)0xCC16161C, 0 };
                WINDOWCOMPOSITIONATTRIBDATA data{ 19 /*WCA_ACCENT_POLICY*/, &policy, sizeof(policy) };
                fn(hwnd, &data);
            }
        }
    }

    // Configure Run at Windows Startup (uses --silent so boot is never hung)
    inline void setRunAtStartup(bool enable) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
            if (enable) {
                wchar_t exe[MAX_PATH]{};
                GetModuleFileNameW(nullptr, exe, MAX_PATH);
                std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --silent";
                RegSetValueExW(hKey, L"QuickPalette", 0, REG_SZ,
                    reinterpret_cast<const BYTE*>(cmd.c_str()),
                    (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
            } else {
                RegDeleteValueW(hKey, L"QuickPalette");
            }
            RegCloseKey(hKey);
        }
    }

    // Native Windows 10/11 Shell Context Menu + "Hide from suggestions"
    // Returns true if user clicked "Hide from suggestions"
    inline bool showContextMenu(HWND hwnd, const std::wstring& shellPath, POINT pt) {
        const UINT HIDE_CMD_ID = 9999;
        HMENU hMenu = CreatePopupMenu();
        if (!hMenu) return false;

        IContextMenu* pCtx = nullptr;
        PIDLIST_ABSOLUTE pidl = nullptr;
        IShellFolder* pParent = nullptr;
        PCUITEMID_CHILD pidlChild = nullptr;

        if (!shellPath.empty() && SUCCEEDED(SHParseDisplayName(shellPath.c_str(), nullptr, &pidl, 0, nullptr))) {
            if (SUCCEEDED(SHBindToParent(pidl, IID_PPV_ARGS(&pParent), &pidlChild))) {
                pParent->GetUIObjectOf(hwnd, 1, &pidlChild, IID_IContextMenu, nullptr, (void**)&pCtx);
                if (pCtx) {
                    pCtx->QueryContextMenu(hMenu, 0, 1, 9000, CMF_NORMAL);
                    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
                }
            }
        }

        AppendMenuW(hMenu, MF_STRING, HIDE_CMD_ID, L"Hide from QuickPalette");

        UINT cmd = TrackPopupMenuEx(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, hwnd, nullptr);
        bool didHide = false;

        if (cmd == HIDE_CMD_ID) {
            didHide = true;
        } else if (cmd >= 1 && cmd <= 9000 && pCtx) {
            CMINVOKECOMMANDINFOEX ici{};
            ici.cbSize = sizeof(ici);
            ici.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
            ici.hwnd = hwnd;
            ici.lpVerb = MAKEINTRESOURCEA(cmd - 1);
            ici.lpVerbW = MAKEINTRESOURCEW(cmd - 1);
            ici.nShow = SW_SHOWNORMAL;
            ici.ptInvoke = pt;
            pCtx->InvokeCommand(reinterpret_cast<LPCMINVOKECOMMANDINFO>(&ici));
        }

        if (pCtx) pCtx->Release();
        if (pParent) pParent->Release();
        if (pidl) CoTaskMemFree(pidl);
        DestroyMenu(hMenu);
        return didHide;
    }

    // Minimal IDropSource for OLE Drag-and-Drop (creates shortcuts when dragged to Desktop)
    class SimpleDropSource : public IDropSource {
        LONG ref_ = 1;
    public:
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
            if (riid == IID_IUnknown || riid == IID_IDropSource) {
                *ppv = static_cast<IDropSource*>(this);
                AddRef();
                return S_OK;
            }
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&ref_); }
        ULONG STDMETHODCALLTYPE Release() override {
            ULONG r = InterlockedDecrement(&ref_);
            if (r == 0) delete this;
            return r;
        }
        HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL esc, DWORD keyState) override {
            if (esc) return DRAGDROP_S_CANCEL;
            if (!(keyState & MK_LBUTTON)) return DRAGDROP_S_DROP;
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override {
            return DRAGDROP_S_USEDEFAULTCURSORS;
        }
    };

    inline void startShellDrag(HWND hwnd, const std::wstring& shellPath) {
        if (shellPath.empty()) return;
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (FAILED(SHParseDisplayName(shellPath.c_str(), nullptr, &pidl, 0, nullptr))) return;

        IShellFolder* pParent = nullptr;
        PCUITEMID_CHILD pidlChild = nullptr;
        if (SUCCEEDED(SHBindToParent(pidl, IID_PPV_ARGS(&pParent), &pidlChild))) {
            IDataObject* pDataObj = nullptr;
            if (SUCCEEDED(pParent->GetUIObjectOf(hwnd, 1, &pidlChild, IID_IDataObject, nullptr, (void**)&pDataObj))) {
                auto* src = new SimpleDropSource();
                DWORD effect = 0;
                DoDragDrop(pDataObj, src, DROPEFFECT_LINK | DROPEFFECT_COPY, &effect);
                src->Release();
                pDataObj->Release();
            }
            pParent->Release();
        }
        CoTaskMemFree(pidl);
    }

    inline std::wstring urlEncode(const std::wstring& value) {
        std::string utf8 = AppConfig::toUtf8(value);
        std::wstring out;
        const wchar_t* hex = L"0123456789ABCDEF";
        for (unsigned char c : utf8) {
            if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
                out.push_back((wchar_t)c);
            } else if (c == ' ') {
                out.push_back(L'+');
            } else {
                out.push_back(L'%');
                out.push_back(hex[c >> 4]);
                out.push_back(hex[c & 15]);
            }
        }
        return out;
    }
}
