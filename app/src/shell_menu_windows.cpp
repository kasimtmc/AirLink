// airlink_shell.dll: AirLink's entries in Windows 11's new right-click menu (which shows only
// packaged apps' IExplorerCommand handlers; the classic menu keeps the registry's verbs).
//   "AirLink ile gönder": on files and folders, runs `airlink.exe --send <paths…>`.
//   "AirLink'ten yapıştır": on a folder or a folder's empty space, runs `airlink.exe --paste-here <folder>`.
// Explorer loads it through the sparse package's COM server (app/packaging/windows/shell).
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <atomic>
#include <cstring>
#include <new>
#include <string>
#include <vector>

namespace {

// {6B1F2D8A-4C3E-4F0B-9A71-3E5D2C8B1A01} and {…02}: the same in AppxManifest.xml.
constexpr CLSID kSendClsid = {0x6b1f2d8a, 0x4c3e, 0x4f0b, {0x9a, 0x71, 0x3e, 0x5d, 0x2c, 0x8b, 0x1a, 0x01}};
constexpr CLSID kPasteClsid = {0x6b1f2d8a, 0x4c3e, 0x4f0b, {0x9a, 0x71, 0x3e, 0x5d, 0x2c, 0x8b, 0x1a, 0x02}};

HMODULE module = nullptr;
std::atomic<long> objects{0}, locks{0};

std::wstring moduleDir() {
    wchar_t path[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(module, path, DWORD(std::size(path)));
    std::wstring dir(path, n);
    return dir.substr(0, dir.find_last_of(L'\\'));
}

bool turkish() { return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_TURKISH; }

wchar_t* coString(const std::wstring& s) {
    auto* out = static_cast<wchar_t*>(CoTaskMemAlloc((s.size() + 1) * sizeof(wchar_t)));
    if (out) std::memcpy(out, s.c_str(), (s.size() + 1) * sizeof(wchar_t));
    return out;
}

// A command line's argument, quoted as CommandLineToArgvW reads it back.
std::wstring quoted(const std::wstring& arg) {
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, L'\\');
    return out + L"\"";
}

std::vector<std::wstring> pathsOf(IShellItemArray* items) {
    std::vector<std::wstring> paths;
    DWORD count = 0;
    if (!items || FAILED(items->GetCount(&count))) return paths;
    for (DWORD i = 0; i < count; ++i) {
        IShellItem* item = nullptr;
        if (FAILED(items->GetItemAt(i, &item))) continue;
        wchar_t* path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
            paths.emplace_back(path);
            CoTaskMemFree(path);
        }
        item->Release();
    }
    return paths;
}

// airlink.exe: in the install folder, the one above this DLL's (shell\\, the package's root).
std::wstring appDir() {
    std::wstring dir = moduleDir();
    if (GetFileAttributesW((dir + L"\\airlink.exe").c_str()) == INVALID_FILE_ATTRIBUTES) dir = dir.substr(0, dir.find_last_of(L'\\'));
    return dir;
}

void run(const std::wstring& args) {
    std::wstring exe = appDir() + L"\\airlink.exe";
    std::wstring line = quoted(exe) + L" " + args;
    STARTUPINFOW si{.cb = sizeof(STARTUPINFOW)};
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, appDir().c_str(), &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

class Command final : public IExplorerCommand, public IObjectWithSite {
public:
    explicit Command(bool paste) : paste_(paste) { ++objects; }
    ~Command() {
        if (site_) site_->Release();
        --objects;
    }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IExplorerCommand) *out = static_cast<IExplorerCommand*>(this);
        else if (riid == IID_IObjectWithSite) *out = static_cast<IObjectWithSite*>(this);
        else {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        long left = --refs_;
        if (left == 0) delete this;
        return left;
    }

    // IExplorerCommand
    HRESULT STDMETHODCALLTYPE GetTitle(IShellItemArray*, LPWSTR* name) override {
        *name = coString(paste_ ? (turkish() ? L"AirLink'ten yapıştır" : L"Paste from AirLink")
                                : (turkish() ? L"AirLink ile gönder" : L"Send with AirLink"));
        return *name ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE GetIcon(IShellItemArray*, LPWSTR* icon) override {
        *icon = coString(appDir() + L"\\airlink.exe,0");
        return *icon ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE GetToolTip(IShellItemArray*, LPWSTR* tip) override {
        *tip = nullptr;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE GetCanonicalName(GUID* guid) override {
        *guid = paste_ ? kPasteClsid : kSendClsid;
        return S_OK;
    }
    // A folder's empty space gives no items: the folder is the window's (its site's view).
    std::vector<std::wstring> targets(IShellItemArray* items) {
        auto paths = pathsOf(items);
        if (!paths.empty() || !paste_ || !site_) return paths;
        IServiceProvider* services = nullptr;
        if (FAILED(site_->QueryInterface(IID_PPV_ARGS(&services)))) return paths;
        IShellBrowser* browser = nullptr;
        if (SUCCEEDED(services->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser)))) {
            IShellView* view = nullptr;
            if (SUCCEEDED(browser->QueryActiveShellView(&view))) {
                IFolderView* folderView = nullptr;
                if (SUCCEEDED(view->QueryInterface(IID_PPV_ARGS(&folderView)))) {
                    IShellItem* folder = nullptr;
                    if (SUCCEEDED(folderView->GetFolder(IID_PPV_ARGS(&folder)))) {
                        wchar_t* path = nullptr;
                        if (SUCCEEDED(folder->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                            paths.emplace_back(path);
                            CoTaskMemFree(path);
                        }
                        folder->Release();
                    }
                    folderView->Release();
                }
                view->Release();
            }
            browser->Release();
        }
        services->Release();
        return paths;
    }

    HRESULT STDMETHODCALLTYPE GetState(IShellItemArray* items, BOOL, EXPCMDSTATE* state) override {
        // (paste: one folder; send: something that is a file system path)
        auto paths = targets(items);
        // (a folder's empty space before the menu's site is set: shown, the folder found on Invoke)
        if (paste_ && paths.empty() && !items) {
            *state = ECS_ENABLED;
            return S_OK;
        }
        bool shown = paste_ ? paths.size() == 1 && (GetFileAttributesW(paths[0].c_str()) & FILE_ATTRIBUTE_DIRECTORY) &&
                                  GetFileAttributesW(paths[0].c_str()) != INVALID_FILE_ATTRIBUTES
                            : !paths.empty();
        *state = shown ? ECS_ENABLED : ECS_HIDDEN;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(IShellItemArray* items, IBindCtx*) override {
        auto paths = targets(items);
        if (paths.empty()) return S_OK;
        if (paste_) run(L"--paste-here " + quoted(paths[0]));
        else {
            std::wstring args = L"--send";
            for (const auto& p : paths) args += L" " + quoted(p);
            run(args);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFlags(EXPCMDFLAGS* flags) override {
        *flags = ECF_DEFAULT;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EnumSubCommands(IEnumExplorerCommand** out) override {
        *out = nullptr;
        return E_NOTIMPL;
    }

    // IObjectWithSite
    HRESULT STDMETHODCALLTYPE SetSite(IUnknown* site) override {
        if (site) site->AddRef();
        if (site_) site_->Release();
        site_ = site;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSite(REFIID riid, void** out) override {
        if (!site_) {
            *out = nullptr;
            return E_FAIL;
        }
        return site_->QueryInterface(riid, out);
    }

private:
    std::atomic<long> refs_{1};
    bool paste_;
    IUnknown* site_ = nullptr;
};

class Factory final : public IClassFactory {
public:
    explicit Factory(bool paste) : paste_(paste) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *out = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }  // (static: never freed)
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** out) override {
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* command = new (std::nothrow) Command(paste_);
        if (!command) return E_OUTOFMEMORY;
        HRESULT hr = command->QueryInterface(riid, out);
        command->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        lock ? ++locks : --locks;
        return S_OK;
    }

private:
    bool paste_;
};

Factory sendFactory(false), pasteFactory(true);

}  // namespace

extern "C" BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        module = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}

extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllGetClassObject(REFCLSID clsid, REFIID riid, void** out) {
    if (clsid == kSendClsid) return sendFactory.QueryInterface(riid, out);
    if (clsid == kPasteClsid) return pasteFactory.QueryInterface(riid, out);
    *out = nullptr;
    return CLASS_E_CLASSNOTAVAILABLE;
}

extern "C" __declspec(dllexport) HRESULT STDAPICALLTYPE DllCanUnloadNow() {
    return objects == 0 && locks == 0 ? S_OK : S_FALSE;
}
