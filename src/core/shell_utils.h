#pragma once
#include <windows.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <ole2.h>
#include <string>
#include <filesystem>
#include <thread>
#include <chrono>

namespace ShellUtils {

    inline bool isLightColor(COLORREF c) {
        double luma = 0.299 * GetRValue(c) + 0.587 * GetGValue(c) + 0.114 * GetBValue(c);
        return luma > 150.0;
    }

    inline bool isRealFilePath(const std::wstring& path) {
        if (path.empty()) return false;
        DWORD attrs = GetFileAttributesW(path.c_str());
        return attrs != INVALID_FILE_ATTRIBUTES;
    }

    inline bool isDirectoryPath(const std::wstring& path) {
        if (path.empty()) return false;
        DWORD attrs = GetFileAttributesW(path.c_str());
        return (attrs != INVALID_FILE_ATTRIBUTES) && ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0);
    }

    // Disables rectangular DWM backdrop/shadow so UpdateLayeredWindow renders razor-sharp smooth rounded corners
    inline void preparePerPixelLayeredWindow(HWND hwnd) {
        int corner = 1; // DWMWCP_DONOTROUND (we render true anti-aliased alpha corners ourselves)
        DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));

        int policy = DWMNCRP_DISABLED;
        DwmSetWindowAttribute(hwnd, DWMWA_NCRENDERING_POLICY, &policy, sizeof(policy));

        struct ACCENT_POLICY { int AccentState; int AccentFlags; int GradientColor; int AnimationId; };
        struct WINDOWCOMPOSITIONATTRIBDATA { int Attrib; PVOID pvData; SIZE_T cbData; };
        using pSetWCA = BOOL(WINAPI*)(HWND, WINDOWCOMPOSITIONATTRIBDATA*);

        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (user32) {
            auto fn = reinterpret_cast<pSetWCA>(GetProcAddress(user32, "SetWindowCompositionAttribute"));
            if (fn) {
                ACCENT_POLICY acc{ 0 /*ACCENT_DISABLED*/, 0, 0, 0 };
                WINDOWCOMPOSITIONATTRIBDATA data{ 19 /*WCA_ACCENT_POLICY*/, &acc, sizeof(acc) };
                fn(hwnd, &data);
            }
        }
        SetWindowRgn(hwnd, nullptr, FALSE);
    }

    inline void enableGlassEffect(HWND hwnd, bool /*enableBlur*/, int /*cornerRadius*/, COLORREF /*bgColor*/ = RGB(22, 22, 28)) {
        preparePerPixelLayeredWindow(hwnd);
    }

    inline void applyRoundedRegion(HWND hwnd, int w, int h, int radius, bool redraw = false) {
        if (radius > 0) {
            HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, radius * 2, radius * 2);
            SetWindowRgn(hwnd, rgn, redraw ? TRUE : FALSE);
        } else {
            SetWindowRgn(hwnd, nullptr, redraw ? TRUE : FALSE);
        }
    }

    inline void clearRoundedRegion(HWND hwnd) {
        SetWindowRgn(hwnd, nullptr, FALSE);
    }

    // Native Windows 11 file picker for custom app icon images (PNG/JPG/ICO/BMP)
    inline std::wstring pickImageFileDialog(HWND owner) {
        std::wstring result;
        IFileOpenDialog* pDlg = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pDlg))) && pDlg) {
            COMDLG_FILTERSPEC filters[] = {
                { L"Image Files (*.png;*.jpg;*.jpeg;*.ico;*.bmp;*.webp)", L"*.png;*.jpg;*.jpeg;*.ico;*.bmp;*.webp" },
                { L"All Files (*.*)", L"*.*" }
            };
            pDlg->SetFileTypes(2, filters);
            pDlg->SetTitle(L"Choose an Image to Convert into a Line Icon");
            if (SUCCEEDED(pDlg->Show(owner))) {
                IShellItem* pItem = nullptr;
                if (SUCCEEDED(pDlg->GetResult(&pItem)) && pItem) {
                    PWSTR pszPath = nullptr;
                    if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszPath)) && pszPath) {
                        result = pszPath;
                        CoTaskMemFree(pszPath);
                    }
                    pItem->Release();
                }
            }
            pDlg->Release();
        }
        return result;
    }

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

    inline void copyTextToClipboard(HWND hwnd, const std::wstring& text) {
        if (text.empty()) return;
        if (OpenClipboard(hwnd)) {
            EmptyClipboard();
            HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
            if (hMem) {
                memcpy(GlobalLock(hMem), text.c_str(), (text.size() + 1) * sizeof(wchar_t));
                GlobalUnlock(hMem);
                SetClipboardData(CF_UNICODETEXT, hMem);
            }
            CloseClipboard();
        }
    }

    // Sends Ctrl+V asynchronously after palette hides so focus returns to the target window
    inline void sendPasteAsync(int delayMs = 75) {
        std::thread([delayMs]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(delayMs));
            INPUT inputs[4]{};
            inputs[0].type = INPUT_KEYBOARD;
            inputs[0].ki.wVk = VK_CONTROL;
            inputs[1].type = INPUT_KEYBOARD;
            inputs[1].ki.wVk = 'V';
            inputs[2].type = INPUT_KEYBOARD;
            inputs[2].ki.wVk = 'V';
            inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
            inputs[3].type = INPUT_KEYBOARD;
            inputs[3].ki.wVk = VK_CONTROL;
            inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
            SendInput(4, inputs, sizeof(INPUT));
        }).detach();
    }

    // Launches UWP shell:AppsFolder\..., ms-settings:, URLs, folders, executables, or shell commands
    inline void launchActionString(const std::wstring& raw) {
        std::wstring cmd = AppConfig::trim(raw);
        if (cmd.empty()) return;

        std::wstring low = cmd;
        for (auto& c : low) c = (wchar_t)towlower(c);

        if (low.rfind(L"shell:", 0) == 0) {
            ShellExecuteW(nullptr, L"open", L"explorer.exe", cmd.c_str(), nullptr, SW_SHOWNORMAL);
            return;
        }
        if (low.rfind(L"ms-settings:", 0) == 0 || low.rfind(L"ms-screenclip:", 0) == 0 ||
            cmd.find(L"://") != std::wstring::npos || isRealFilePath(cmd)) {
            ShellExecuteW(nullptr, L"open", cmd.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return;
        }

        std::wstring file, args;
        if (cmd.front() == L'"') {
            size_t endQ = cmd.find(L'"', 1);
            if (endQ != std::wstring::npos) {
                file = cmd.substr(1, endQ - 1);
                args = AppConfig::trim(cmd.substr(endQ + 1));
            } else {
                file = cmd;
            }
        } else {
            size_t sp = cmd.find(L' ');
            if (sp != std::wstring::npos) {
                file = cmd.substr(0, sp);
                args = AppConfig::trim(cmd.substr(sp + 1));
            } else {
                file = cmd;
            }
        }
        ShellExecuteW(nullptr, L"open", file.c_str(), args.empty() ? nullptr : args.c_str(), nullptr, SW_SHOWNORMAL);
    }

    inline void openFileLocation(const std::wstring& path) {
        if (!isRealFilePath(path)) return;
        std::wstring args = L"/select,\"" + path + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    }

    inline void openWithDialog(const std::wstring& path) {
        if (!isRealFilePath(path) || isDirectoryPath(path)) return;
        std::wstring args = L"shell32.dll,OpenAs_RunDLL " + path;
        ShellExecuteW(nullptr, L"open", L"rundll32.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    }

    inline void showFileProperties(HWND hwnd, const std::wstring& path) {
        if (!isRealFilePath(path)) return;
        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.hwnd = hwnd;
        sei.lpVerb = L"properties";
        sei.lpFile = path.c_str();
        sei.nShow = SW_SHOW;
        sei.fMask = SEE_MASK_INVOKEIDLIST;
        ShellExecuteExW(&sei);
    }

    inline void deleteToRecycleBin(HWND hwnd, const std::wstring& path) {
        if (!isRealFilePath(path)) return;
        std::wstring dblNull = path;
        dblNull.push_back(L'\0');
        SHFILEOPSTRUCTW op{};
        op.hwnd = hwnd;
        op.wFunc = FO_DELETE;
        op.pFrom = dblNull.c_str();
        op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
        SHFileOperationW(&op);
    }

    inline bool renamePath(const std::wstring& oldPath, const std::wstring& newName) {
        if (!isRealFilePath(oldPath) || newName.empty()) return false;
        std::error_code ec;
        std::filesystem::path p(oldPath);
        std::filesystem::path target = p.parent_path() / newName;
        std::filesystem::rename(p, target, ec);
        return !ec;
    }

    inline void runAsAdmin(const std::wstring& path) {
        if (!isRealFilePath(path)) return;
        ShellExecuteW(nullptr, L"runas", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }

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
