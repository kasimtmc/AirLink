// Linux and Windows.

#include "platform.hpp"
#include "clipboard_watch.hpp"

#include "i18n.hpp"

#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <deque>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <sstream>
#include <fcntl.h>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>  // (before windows.h)
#include <ws2tcpip.h>
#include <windows.h>
#include <appmodel.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#endif

#if defined(__linux__)
#include <spawn.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace airlink::platform {

std::optional<Config> config() {
    return Config{};  // the core's defaults: per-user data dir, Downloads/AirLink, hostname
}

namespace {
// Runs a program without a shell, not waited on.
void spawn(std::vector<std::string> argv) {
#if defined(__linux__)
    std::vector<char*> args;
    for (auto& a : argv) args.push_back(a.data());
    args.push_back(nullptr);
    pid_t pid = 0;
    if (posix_spawnp(&pid, args[0], nullptr, nullptr, args.data(), environ) != 0) return log(std::string("cannot run ") + argv[0]);
    std::thread([pid] { waitpid(pid, nullptr, 0); }).detach();
#else
    (void)argv;
#endif
}
}  // namespace

void openUrl(const std::string& url) { openFile(url); }

std::string systemLanguage() {
#if defined(_WIN32)
    // (a primary language id: LANG_TURKISH is 0x1F)
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_TURKISH ? "tr" : "en";
#else
    for (const char* name : {"LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"})
        if (const char* v = std::getenv(name); v && *v && std::string_view(v) != "C" && std::string_view(v) != "POSIX") return v;
    return {};
#endif
}

void openFile(const std::string& path) {
    if (path.empty()) return;
#if defined(__linux__)
    spawn({"xdg-open", path});
#elif defined(_WIN32)
    std::wstring wide = std::filesystem::path(std::u8string(path.begin(), path.end())).wstring();
    ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#endif
}

void showInFolder(const std::string& path) {
    if (path.empty()) return;
    const std::filesystem::path file(std::u8string(path.begin(), path.end()));
#if defined(__linux__)
    // The file manager selects it (Dolphin, Nautilus: org.freedesktop.FileManager1), else the folder opens.
    std::error_code ec;
    if (std::filesystem::exists(file, ec)) {
        std::string uri = "file://";
        for (unsigned char c : path) {
            if (std::isalnum(c) || std::strchr("/-._~", c)) uri += char(c);
            else { char hex[4]; std::snprintf(hex, sizeof hex, "%%%02X", c); uri += hex; }
        }
        spawn({"gdbus", "call", "--session", "--dest", "org.freedesktop.FileManager1", "--object-path",
               "/org/freedesktop/FileManager1", "--method", "org.freedesktop.FileManager1.ShowItems", "['" + uri + "']", ""});
        return;
    }
    std::u8string parent = file.parent_path().u8string();
    openFolder(std::string(parent.begin(), parent.end()));  // (the file is gone: its folder)
#elif defined(_WIN32)
    std::wstring args = L"/select,\"" + file.wstring() + L"\"";
    ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
#endif
}

bool shareWithApps(const std::string&) { return false; }

bool fileExists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::exists(std::filesystem::path(std::u8string(path.begin(), path.end())), ec);
}

std::pair<std::string, std::string> takeSentOriginal(const std::string&) { return {}; }

void openFolder(const std::string& path) {
    if (path.empty()) return;
    const auto utf8 = std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size());
    const std::filesystem::path folder(utf8);
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (error) return log("cannot open folder: " + error.message());
#if defined(__linux__)
    pid_t pid = 0;
    const char* args[] = {"xdg-open", path.c_str(), nullptr};
    if (posix_spawnp(&pid, "xdg-open", nullptr, nullptr, const_cast<char* const*>(args), environ) != 0) {
        log("cannot open folder: xdg-open failed");
        return;
    }
    std::thread([pid] { waitpid(pid, nullptr, 0); }).detach();
#elif defined(_WIN32)
    std::wstring wide = folder.wstring();
    if (reinterpret_cast<std::intptr_t>(ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
        log("cannot open folder: ShellExecuteW failed");
#endif
}

#if defined(__linux__)

namespace {

bool have(const char* program) {
    std::string cmd = std::string("command -v ") + program + " >/dev/null 2>&1";
    return std::system(cmd.c_str()) == 0;
}

std::vector<std::string> runPicker() {
    // KDE's own dialog on KDE, GTK's elsewhere. (The XDG portal's FileChooser would serve
    // sandboxed builds too; this is enough for the desktop build.)
    std::string cmd;
    const char* desktop = std::getenv("XDG_CURRENT_DESKTOP");
    bool kde = desktop && std::string(desktop).find("KDE") != std::string::npos;
    std::string title = tr("AirLink: dosya gönder");  // (no quote in it: it goes in '…' below)
    if ((kde || !have("zenity")) && have("kdialog"))
        cmd = "kdialog --title '" + title + "' --getopenfilename --multiple --separate-output \"$HOME\" 2>/dev/null";
    else if (have("zenity"))
        cmd = "zenity --file-selection --multiple --separator='\n' --title='" + title + "' 2>/dev/null";
    if (cmd.empty()) return {};

    std::vector<std::string> paths;
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return paths;
    std::string line;
    char buf[4096];
    while (std::fgets(buf, sizeof buf, pipe)) {
        line += buf;
        if (!line.empty() && line.back() == '\n') {
            line.pop_back();
            if (!line.empty()) paths.push_back(line);
            line.clear();
        }
    }
    if (!line.empty()) paths.push_back(line);
    pclose(pipe);
    return paths;
}

}  // namespace

void pickFiles(std::function<void(std::vector<std::string>)> done) {
    std::thread([done = std::move(done)] { done(runPicker()); }).detach();
}

#elif defined(_WIN32)

namespace {

std::string toUtf8(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(size_t(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

}  // namespace

void pickFiles(std::function<void(std::vector<std::string>)> done) {
    // The system's file dialog, on a thread of its own (COM's single-threaded apartment).
    std::string titleText = tr("AirLink: dosya gönder");
    std::wstring title = std::filesystem::path(std::u8string(titleText.begin(), titleText.end())).wstring();
    std::thread([done = std::move(done), title] {
        std::vector<std::string> paths;
        if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
            IFileOpenDialog* dialog = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
                DWORD options = 0;
                dialog->GetOptions(&options);
                dialog->SetOptions(options | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM);
                dialog->SetTitle(title.c_str());
                IShellItemArray* items = nullptr;
                if (SUCCEEDED(dialog->Show(nullptr)) && SUCCEEDED(dialog->GetResults(&items))) {
                    DWORD count = 0;
                    items->GetCount(&count);
                    for (DWORD i = 0; i < count; ++i) {
                        IShellItem* item = nullptr;
                        if (FAILED(items->GetItemAt(i, &item))) continue;
                        PWSTR path = nullptr;
                        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                            paths.push_back(toUtf8(path));
                            CoTaskMemFree(path);
                        }
                        item->Release();
                    }
                    items->Release();
                }
                dialog->Release();
            }
            CoUninitialize();
        }
        done(std::move(paths));
    }).detach();
}

#else

void pickFiles(std::function<void(std::vector<std::string>)> done) { done({}); }

#endif

// ---- Launches from a file manager: one instance, later launches hand it their files --------

namespace {

std::mutex shareMutex;
std::function<void(std::vector<std::string>)> shareHandler;
std::vector<std::string> sharedEarly;  // before the handler was set

// A panel widget's click (`airlink --panel X Y`), for takePanelRequest.
std::optional<std::pair<int, int>> panelRequest;
bool backgroundLaunch = false;  // `--background`: started at login
std::vector<std::pair<std::string, std::string>> phoneAppRequests;  // `--phone-app COMPONENT LABEL`
constexpr std::string_view kAppLine = "\x1f" "app ";  // + component, a tab, the label
// `--paste-here FOLDER` (a file manager's "AirLink'ten yapıştır") and `--paste-text` (its shortcut):
// a folder to paste in, or "" for the text that came last, typed where the focus is.
std::vector<std::string> pasteRequests;
constexpr std::string_view kPasteLine = "\x1f" "paste ";  // + the folder (none: the text)

bool hasArg(int argc, char** argv, std::string_view arg) {
    for (int i = 1; i < argc; ++i)
        if (std::string_view(argv[i]) == arg) return true;
    return false;
}
constexpr std::string_view kPanelLine = "\x1fpanel ";  // a line no file path starts with

std::optional<std::pair<int, int>> panelArgs(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) != "--panel") continue;
        if (i + 2 >= argc) return std::pair{0, 0};
        return std::pair{std::atoi(argv[i + 1]), std::atoi(argv[i + 2])};
    }
    return std::nullopt;
}

std::optional<std::pair<std::string, std::string>> phoneAppArgs(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string_view(argv[i]) == "--phone-app") return std::pair{std::string(argv[i + 1]), std::string(i + 2 < argc ? argv[i + 2] : "")};
    return std::nullopt;
}

std::vector<std::string> filesFromArgs(int argc, char** argv);  // (below)

std::optional<std::string> pasteArgs(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        std::string_view a = argv[i];
        if (a == "--paste-text") return std::string();
        if (a == "--copy-files") {
            // (Ctrl+Alt+C's: no folder is that) With files after it: those, not the selection.
            std::string request = "\x1e" "copy";
            for (const auto& f : filesFromArgs(argc, argv)) request += "\t" + f;
            return request;
        }
        if (a != "--paste-here" || i + 1 >= argc) continue;
#if defined(_WIN32)
        // (argv is in the ANSI code page: the folder's name comes from the wide command line)
        int n = 0;
        std::string dir;
        if (LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &n)) {
            if (i + 1 < n) dir = toUtf8(wide[i + 1]);
            LocalFree(wide);
        }
#else
        std::string dir = argv[i + 1];
        if (dir.starts_with("file://")) {  // (Nautilus' folder shown: a URI, %-escaped)
            std::string plain;
            for (size_t k = 7; k < dir.size(); ++k) {
                if (dir[k] == '%' && k + 2 < dir.size() && std::isxdigit((unsigned char)dir[k + 1]) && std::isxdigit((unsigned char)dir[k + 2])) {
                    plain += char(std::stoi(dir.substr(k + 1, 2), nullptr, 16));
                    k += 2;
                } else plain += dir[k];
            }
            dir = plain;
        }
#endif
        // Explorer gives a drive's root as "C:\" and its quote then comes along: `C:"`
        while (dir.size() > 1 && (dir.back() == '"' || dir.back() == ' ')) dir.pop_back();
        if (dir.size() == 2 && dir[1] == ':') dir += '\\';  // (a drive's root: "C:" alone is its current folder)
        std::error_code ec;
        auto absolute = std::filesystem::absolute(std::filesystem::path(std::u8string(dir.begin(), dir.end())), ec);
        if (ec || !std::filesystem::is_directory(absolute, ec)) return std::nullopt;
        std::u8string utf8 = absolute.u8string();
        return std::string(utf8.begin(), utf8.end());
    }
    return std::nullopt;
}

void deliverPaste(std::string dir) {
    std::lock_guard lock(shareMutex);
    pasteRequests.push_back(std::move(dir));
}

void deliverPhoneApp(std::string line) {
    auto tab = line.find('\t');
    std::lock_guard lock(shareMutex);
    phoneAppRequests.emplace_back(line.substr(0, tab), tab == std::string::npos ? std::string() : line.substr(tab + 1));
}

void deliverPanel(std::pair<int, int> at) {
    std::lock_guard lock(shareMutex);
    panelRequest = at;
}

void deliverShared(std::vector<std::string> paths) {
    if (paths.empty()) return;
    std::function<void(std::vector<std::string>)> handler;
    {
        std::lock_guard lock(shareMutex);
        if (!shareHandler) {
            sharedEarly.insert(sharedEarly.end(), paths.begin(), paths.end());
            return;
        }
        handler = shareHandler;
    }
    handler(std::move(paths));
}

std::vector<std::string> filesFromArgs(int argc, char** argv) {
    std::vector<std::string> args;
#if defined(_WIN32)
    // argv is in the ANSI code page: names outside it (Turkish ones, say) would be lost.
    (void)argc, (void)argv;
    int n = 0;
    if (LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &n)) {
        for (int i = 1; i < n; ++i) args.push_back(toUtf8(wide[i]));
        LocalFree(wide);
    }
#else
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
#endif
    std::vector<std::string> files;
    int skip = 0;
    for (std::string arg : args) {
        if (skip > 0 && skip--) continue;
        if (arg == "--phone-app") {
            skip = 2;  // (its component and label)
            continue;
        }
        if (arg == "--send" || arg == "--paste-text" || arg == "--copy-files") continue;
        if (arg == "--paste-here") {
            skip = 1;  // (its folder)
            continue;
        }
        if (arg.starts_with("file://")) arg = arg.substr(7);  // (%U from some file managers)
        if (arg.starts_with("--")) continue;
        std::error_code ec;
        auto absolute = std::filesystem::absolute(std::filesystem::path(std::u8string(arg.begin(), arg.end())), ec);
        if (!ec && std::filesystem::exists(absolute, ec)) {
            std::u8string utf8 = absolute.u8string();
            files.emplace_back(utf8.begin(), utf8.end());
        }
    }
    return files;
}

}  // namespace

#if defined(__linux__)

namespace {

// $XDG_RUNTIME_DIR, or inside a Flatpak its app folder there: the sandbox's own runtime folder is
// new for every `flatpak run`, the app folder is shared by its instances and seen by the host.
std::string runtimeDir() {
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    if (!runtime || !*runtime) return {};
    std::string dir = runtime;
    if (const char* app = std::getenv("FLATPAK_ID"); app && *app) {
        dir += std::string("/app/") + app;
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
    }
    return dir;
}

std::string socketPath() {
    if (const char* own = std::getenv("AIRLINK_SOCKET"); own && *own) return own;  // tests
    if (std::string runtime = runtimeDir(); !runtime.empty()) return runtime + "/airlink.sock";
    return "/tmp/airlink-" + std::to_string(getuid()) + ".sock";
}

// What starts this AirLink from the host's side: an AppImage's own file (this binary is inside
// its mount, a new folder each run), else this binary. Empty inside a Flatpak (`flatpak run`).
std::string hostBinary() {
    if (std::getenv("FLATPAK_ID")) return {};
    if (const char* image = std::getenv("APPIMAGE"); image && *image) return image;
    std::error_code ec;
    auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::string() : exe.string();
}

// The released panel widget starts AirLink with the binary named here
// (~/.local/state/airlink/launcher); a Flatpak's widget finds it through flatpak itself.
void recordLauncher() {
    std::string bin = hostBinary();
    if (bin.empty() || std::getenv("KOMPOZ_HEADLESS")) return;
    const char* state = std::getenv("XDG_STATE_HOME");
    const char* home = std::getenv("HOME");
    std::filesystem::path dir = state && *state ? std::filesystem::path(state) : std::filesystem::path(home ? home : "") / ".local/state";
    dir /= "airlink";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::ofstream(dir / "launcher", std::ios::trunc) << bin << "\n";
}

sockaddr_un address(const std::string& path) {
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    std::strncpy(a.sun_path, path.c_str(), sizeof a.sun_path - 1);
    return a;
}

// Hands `files` (one per line) to a running instance. False if none runs.
bool forward(const std::vector<std::string>& files) {
    if (socketPath().size() >= sizeof(sockaddr_un{}.sun_path)) return false;
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    sockaddr_un a = address(socketPath());
    if (connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
        close(fd);
        return false;
    }
    std::string message;
    for (const auto& f : files) message += f + "\n";
    for (size_t done = 0; done < message.size();) {
        ssize_t n = write(fd, message.data() + done, message.size() - done);
        if (n <= 0) break;
        done += size_t(n);
    }
    close(fd);
    return true;
}

// Serves later launches: each connection brings files, a line each.
void serve() {
    std::string path = socketPath();
    if (path.size() >= sizeof(sockaddr_un{}.sun_path)) return;  // too long for a socket address
    unlink(path.c_str());  // a stale one (forward() found nobody listening)
    int server = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (server < 0) return;
    sockaddr_un a = address(path);
    if (bind(server, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || listen(server, 4) != 0) {
        close(server);
        return;
    }
    chmod(path.c_str(), 0600);
    std::thread([server] {
        while (true) {
            int client = accept4(server, nullptr, nullptr, SOCK_CLOEXEC);
            if (client < 0) continue;
            std::string data;
            char buf[4096];
            ssize_t n;
            while ((n = read(client, buf, sizeof buf)) > 0) data.append(buf, size_t(n));
            close(client);
            std::vector<std::string> files;
            size_t start = 0;
            for (size_t end; (end = data.find('\n', start)) != std::string::npos; start = end + 1) {
                std::string line = data.substr(start, end - start);
                if (line.starts_with(kPanelLine)) {
                    int x = 0, y = 0;
                    std::sscanf(line.c_str() + kPanelLine.size(), "%d %d", &x, &y);
                    deliverPanel({x, y});
                } else if (line.starts_with(kAppLine)) {
                    deliverPhoneApp(line.substr(kAppLine.size()));
                } else if (line.starts_with(kPasteLine)) {
                    deliverPaste(line.substr(kPasteLine.size()));
                } else if (!line.empty()) files.push_back(line);
            }
            deliverShared(std::move(files));
        }
    }).detach();
}

}  // namespace

void handleLaunch(int argc, char** argv) {
    backgroundLaunch = hasArg(argc, argv, "--background");
    std::vector<std::string> files = filesFromArgs(argc, argv);
    auto panel = panelArgs(argc, argv);
    auto phoneApp = phoneAppArgs(argc, argv);
    auto paste = pasteArgs(argc, argv);
    if (paste && paste->starts_with("\x1e" "copy")) files.clear();  // (--copy-files': copied, not sent)
    // A shortcut's app opens in its own window, without AirLink's; so does a paste.
    if (phoneApp || paste) backgroundLaunch = true;
    // Scripted (headless) runs stay apart from a real instance unless a test names a socket.
    if (std::getenv("KOMPOZ_HEADLESS") && !std::getenv("AIRLINK_SOCKET")) return deliverShared(std::move(files));
    // One instance: a second one would run the same device identity twice.
    std::vector<std::string> lines = files;
    if (panel) lines.push_back(std::string(kPanelLine) + std::to_string(panel->first) + " " + std::to_string(panel->second));
    if (phoneApp) lines.push_back(std::string(kAppLine) + phoneApp->first + "\t" + phoneApp->second);
    if (paste) lines.push_back(std::string(kPasteLine) + *paste);
    if (forward(lines)) {
        if (lines.empty()) std::fprintf(stderr, "AirLink is already running.\n");
        std::exit(0);
    }
    serve();
    serveApi();  // (plyGround's apps: docs/desktop-api.md)
    recordLauncher();
    if (startAtLogin()) setStartAtLogin(true);  // (kept pointing at this binary)
    if (panel) deliverPanel(*panel);
    if (phoneApp) deliverPhoneApp(phoneApp->first + "\t" + phoneApp->second);
    if (paste) deliverPaste(*paste);
    deliverShared(std::move(files));
}

#elif defined(_WIN32)

namespace {

std::wstring userName() {
    wchar_t name[256];
    DWORD size = 256;
    return GetUserNameW(name, &size) ? std::wstring(name) : L"user";
}

std::wstring pipeName() { return L"\\\\.\\pipe\\airlink-" + userName(); }

// Hands `files` (one per line) to a running instance. False if none listens.
bool forward(const std::vector<std::string>& files) {
    std::wstring name = pipeName();
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int tries = 0; tries < 20; ++tries) {
        pipe = CreateFileW(name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) break;
        if (GetLastError() != ERROR_PIPE_BUSY) return false;
        WaitNamedPipeW(name.c_str(), 200);
    }
    if (pipe == INVALID_HANDLE_VALUE) return false;
    std::string message;
    for (const auto& f : files) message += f + "\n";
    DWORD written = 0;
    WriteFile(pipe, message.data(), DWORD(message.size()), &written, nullptr);
    CloseHandle(pipe);
    return true;
}

void serve() {
    std::thread([] {
        std::wstring name = pipeName();
        bool first = true;
        while (true) {
            // Inbound only; the default security lets only this user (and admins) write to it.
            HANDLE pipe = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_INBOUND | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                                           PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, PIPE_UNLIMITED_INSTANCES, 0,
                                           64 * 1024, 0, nullptr);
            if (pipe == INVALID_HANDLE_VALUE) return;
            first = false;
            if (ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED) {
                std::string data;
                char buf[4096];
                DWORD n = 0;
                while (ReadFile(pipe, buf, sizeof buf, &n, nullptr) && n > 0) data.append(buf, n);
                std::vector<std::string> files;
                size_t start = 0;
                for (size_t end; (end = data.find('\n', start)) != std::string::npos; start = end + 1) {
                    std::string line = data.substr(start, end - start);
                    if (line.starts_with(kAppLine)) deliverPhoneApp(line.substr(kAppLine.size()));
                    else if (line.starts_with(kPasteLine)) deliverPaste(line.substr(kPasteLine.size()));
                    else if (!line.empty()) files.push_back(line);
                }
                deliverShared(std::move(files));
            }
            DisconnectNamedPipe(pipe);
            CloseHandle(pipe);
        }
    }).detach();
}

// ---- Explorer: "AirLink ile gönder" on files and folders, and AirLink in "Send to" ----------

void setRegistryString(HKEY root, const std::wstring& key, const wchar_t* name, const std::wstring& value) {
    HKEY h;
    if (RegCreateKeyExW(root, key.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &h, nullptr) != ERROR_SUCCESS) return;
    RegSetValueExW(h, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()), DWORD((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(h);
}

std::wstring sendToShortcut() {
    PWSTR folder = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_SendTo, 0, nullptr, &folder))) path = std::wstring(folder) + L"\\AirLink.lnk";
    CoTaskMemFree(folder);
    return path;
}

// Per user (HKCU, the user's own Send To folder): no administrator needed. Kept up to date with
// where this .exe is, every start.
void registerShell() {
    std::string labelText = tr("AirLink ile gönder");
    std::wstring label = std::filesystem::path(std::u8string(labelText.begin(), labelText.end())).wstring();
    wchar_t exe[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return;
    std::wstring command = L"\"" + std::wstring(exe) + L"\" --send \"%1\"";
    for (const wchar_t* type : {L"*", L"Directory"}) {
        std::wstring key = std::wstring(L"Software\\Classes\\") + type + L"\\shell\\AirLink";
        setRegistryString(HKEY_CURRENT_USER, key, nullptr, label);
        setRegistryString(HKEY_CURRENT_USER, key, L"Icon", std::wstring(exe) + L",0");
        setRegistryString(HKEY_CURRENT_USER, key + L"\\command", nullptr, command);
    }
    // "AirLink'ten yapıştır": on a folder's or the desktop's empty space (%V: the folder shown) and
    // on a folder.
    std::string pasteText = tr("AirLink'ten yapıştır");
    std::wstring pasteLabel = std::filesystem::path(std::u8string(pasteText.begin(), pasteText.end())).wstring();
    for (auto [type, arg] : {std::pair{L"Directory\\Background", L"%V"}, std::pair{L"DesktopBackground", L"%V"}, std::pair{L"Directory", L"%1"}}) {
        std::wstring key = std::wstring(L"Software\\Classes\\") + type + L"\\shell\\AirLinkPaste";
        setRegistryString(HKEY_CURRENT_USER, key, nullptr, pasteLabel);
        setRegistryString(HKEY_CURRENT_USER, key, L"Icon", std::wstring(exe) + L",0");
        setRegistryString(HKEY_CURRENT_USER, key + L"\\command", nullptr, L"\"" + std::wstring(exe) + L"\" --paste-here \"" + arg + L"\"");
    }
    // Send To gives all the selected files to one launch.
    std::wstring link = sendToShortcut();
    if (link.empty() || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return;
    IShellLinkW* shell = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell)))) {
        shell->SetPath(exe);
        shell->SetArguments(L"--send");
        shell->SetDescription(label.c_str());
        IPersistFile* file = nullptr;
        if (SUCCEEDED(shell->QueryInterface(IID_PPV_ARGS(&file)))) {
            file->Save(link.c_str(), TRUE);
            file->Release();
        }
        shell->Release();
    }
    CoUninitialize();
}

// A hidden PowerShell's command, waited for (a package's registration: Windows' PackageManager is
// WinRT, which this MinGW build has no projection of).
DWORD runPowerShell(const std::wstring& script) {
    std::wstring line = L"powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"" + script + L"\"";
    STARTUPINFOW si{.cb = sizeof(STARTUPINFOW)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return DWORD(-1);
    WaitForSingleObject(pi.hProcess, 120000);
    DWORD code = DWORD(-1);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}

// Windows 11's new right-click menu: airlink_shell.dll's commands, which it shows only for a
// package's. The sparse package (shell\AppxManifest.xml, or shell\airlink-shell.msix when signed)
// gives the install folder that identity. Registered again when AirLink's folder or version
// changes (a PowerShell run, on a thread: seconds); where it can't be (unsigned without Developer
// Mode, Windows 10), the classic menu's entries stay the only ones.
void registerShellPackage() {
    wchar_t exe[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return;
    std::wstring dir(exe);
    dir.resize(dir.find_last_of(L'\\'));
    std::wstring manifest = dir + L"\\shell\\AppxManifest.xml", msix = dir + L"\\shell\\airlink-shell.msix";
    bool signedPackage = GetFileAttributesW(msix.c_str()) != INVALID_FILE_ATTRIBUTES;
    if (!signedPackage && GetFileAttributesW(manifest.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    if (GetFileAttributesW((dir + L"\\airlink_shell.dll").c_str()) == INVALID_FILE_ATTRIBUTES) return;
    OSVERSIONINFOEXW version{.dwOSVersionInfoSize = sizeof(version), .dwBuildNumber = 22000};
    if (!VerifyVersionInfoW(&version, VER_BUILDNUMBER, VerSetConditionMask(0, VER_BUILDNUMBER, VER_GREATER_EQUAL))) return;
    std::wstring stamp = dir + L"|" AIRLINK_VERSION;
    wchar_t done[1024];
    DWORD size = sizeof(done);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\AirLink", L"ShellPackage", RRF_RT_REG_SZ, nullptr, done, &size) == ERROR_SUCCESS && stamp == done)
        return;
    std::thread([dir, manifest, msix, signedPackage, stamp] {
        // ('' in PowerShell's single quotes: a quote)
        auto q = [](std::wstring s) {
            for (size_t i = 0; (i = s.find(L'\'', i)) != std::wstring::npos; i += 2) s.insert(i, 1, L'\'');
            return L"'" + s + L"'";
        };
        std::wstring remove = L"$ErrorActionPreference='Stop'; Get-AppxPackage com.plyg.AirLink.Shell | Remove-AppxPackage; ";
        std::wstring add = L"Add-AppxPackage -Path " + q(msix) + L" -ExternalLocation " + q(dir) + L" -ForceUpdateFromAnyVersion";
        std::wstring registerUnsigned = L"Add-AppxPackage -Register " + q(manifest) + L" -ExternalLocation " + q(dir) + L" -ForceUpdateFromAnyVersion";
        // The signed package, where its certificate is trusted (the installer asks); else the
        // manifest unsigned, which Windows takes in Developer Mode only.
        bool done = signedPackage && runPowerShell(remove + add) == 0;
        if (!done && GetFileAttributesW(manifest.c_str()) != INVALID_FILE_ATTRIBUTES) done = runPowerShell(remove + registerUnsigned) == 0;
        if (done) setRegistryString(HKEY_CURRENT_USER, L"Software\\AirLink", L"ShellPackage", stamp);
    }).detach();
}

void unregisterShell() {
    runPowerShell(L"Get-AppxPackage com.plyg.AirLink.Shell | Remove-AppxPackage");
    RegDeleteKeyValueW(HKEY_CURRENT_USER, L"Software\\AirLink", L"ShellPackage");
    for (const wchar_t* type : {L"*", L"Directory"})
        RegDeleteTreeW(HKEY_CURRENT_USER, (std::wstring(L"Software\\Classes\\") + type + L"\\shell\\AirLink").c_str());
    for (const wchar_t* type : {L"Directory\\Background", L"DesktopBackground", L"Directory"})
        RegDeleteTreeW(HKEY_CURRENT_USER, (std::wstring(L"Software\\Classes\\") + type + L"\\shell\\AirLinkPaste").c_str());
    if (std::wstring link = sendToShortcut(); !link.empty()) DeleteFileW(link.c_str());
}

}  // namespace

namespace {

// AirLink's global shortcuts: registered on a thread of their own (RegisterHotKey's are the
// thread's), which also hears them. Changed by a message to it.
struct HotkeyChange {
    int id = 0;
    UINT mods = 0, vk = 0;  // vk 0: none
    bool ok = false;
    HANDLE done = nullptr;
};
std::atomic<DWORD> hotkeyThread{0};
constexpr UINT kHotkeyChange = WM_APP + 1;

void startHotkeys() {
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::thread([ready] {
        MSG msg;
        PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // (its queue, before anyone posts)
        hotkeyThread = GetCurrentThreadId();
        SetEvent(ready);
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_HOTKEY && msg.wParam == 1) deliverPaste("");
            if (msg.message == WM_HOTKEY && msg.wParam == 2) deliverPaste("\x1e" "copy");
            if (msg.message != kHotkeyChange) continue;
            auto* change = reinterpret_cast<HotkeyChange*>(msg.lParam);
            UnregisterHotKey(nullptr, change->id);
            change->ok = change->vk == 0 || RegisterHotKey(nullptr, change->id, change->mods | MOD_NOREPEAT, change->vk);
            SetEvent(change->done);
        }
    }).detach();
    WaitForSingleObject(ready, 2000);
    CloseHandle(ready);
}

}  // namespace

void handleLaunch(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "--unregister") {
            unregisterShell();
            setStartAtLogin(false);
            std::exit(0);
        }
    backgroundLaunch = hasArg(argc, argv, "--background");
    std::vector<std::string> files = filesFromArgs(argc, argv);
    auto phoneApp = phoneAppArgs(argc, argv);
    auto paste = pasteArgs(argc, argv);
    if (paste && paste->starts_with("\x1e" "copy")) files.clear();  // (--copy-files': copied, not sent)
    if (phoneApp || paste) backgroundLaunch = true;  // (its own window, without AirLink's)
    if (std::getenv("KOMPOZ_HEADLESS")) return deliverShared(std::move(files));
    std::vector<std::string> lines = files;
    if (phoneApp) lines.push_back(std::string(kAppLine) + phoneApp->first + "\t" + phoneApp->second);
    if (paste) lines.push_back(std::string(kPasteLine) + *paste);
    // One instance. Explorer starts one process per selected file at once: the first takes the
    // mutex and serves; the others wait for its pipe and hand it their file.
    CreateMutexW(nullptr, TRUE, (L"Local\\AirLink-" + userName()).c_str());
    bool another = GetLastError() == ERROR_ALREADY_EXISTS;
    if (std::getenv("AIRLINK_DIAG_LOG"))
        std::fprintf(stderr, "airlink: existing instance: %s\n", another ? "yes" : "no");
    for (int tries = 0; another && tries < 30; ++tries) {
        if (forward(lines)) std::exit(0);
        Sleep(100);
    }
    if (another) std::exit(0);  // it never answered; don't run the same identity twice
    serve();
    serveApi();  // (plyGround's apps: docs/desktop-api.md)
    registerShell();
    registerShellPackage();
    startHotkeys();  // (the app sets their keys: setShortcutKeys)
    if (startAtLogin()) setStartAtLogin(true);  // (kept pointing at this .exe)
    if (phoneApp) deliverPhoneApp(phoneApp->first + "\t" + phoneApp->second);
    if (paste) deliverPaste(*paste);
    deliverShared(std::move(files));
}

#else

void handleLaunch(int argc, char** argv) { deliverShared(filesFromArgs(argc, argv)); }

#endif

bool launchedAtLogin() { return backgroundLaunch; }

#if defined(__linux__)

namespace {
// ~/.config/autostart/dev.airlink.AirLink.desktop (XDG autostart; KDE, GNOME and the others).
std::filesystem::path autostartFile() {
    // (a Flatpak's XDG_CONFIG_HOME is its own, under ~/.var/app: the host's autostart is ~/.config's)
    const char* config = std::getenv("FLATPAK_ID") ? nullptr : std::getenv("XDG_CONFIG_HOME");
    std::filesystem::path dir = config && *config ? std::filesystem::path(config)
                                                  : std::filesystem::path(std::getenv("HOME") ? std::getenv("HOME") : "") / ".config";
    return dir / "autostart" / "dev.airlink.AirLink.desktop";
}
}  // namespace

bool canStartAtLogin() { return !std::getenv("KOMPOZ_HEADLESS"); }

bool startAtLogin() {
    std::error_code ec;
    return std::filesystem::exists(autostartFile(), ec);
}

void setStartAtLogin(bool on) {
    std::error_code ec;
    auto file = autostartFile();
    if (!on) {
        std::filesystem::remove(file, ec);
        return;
    }
    // Inside a Flatpak this binary's path is the sandbox's: the host starts it through flatpak.
    std::string command;
    if (const char* app = std::getenv("FLATPAK_ID"); app && *app) {
        command = std::string("flatpak run ") + app;
    } else {
        std::string exe = hostBinary();
        if (exe.empty()) return log("autostart: cannot find this binary");
        command = "\"" + exe + "\"";
    }
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::trunc);
    out << "[Desktop Entry]\n"
           "Type=Application\n"
           "Name=AirLink\n"
           "Comment=Cihazlar arası bağlantı\n"
           "Exec=" << command << " --background\n"
           "Icon=airlink\n"
           "Terminal=false\n"
           "X-GNOME-Autostart-enabled=true\n"
           "X-KDE-autostart-after=panel\n";
}

#elif defined(_WIN32)

namespace {
constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

// The packaged install starts through its execution alias, which gives it the package's identity
// (a path into WindowsApps would not); the plain .exe by its own path.
std::wstring loginCommand() {
    UINT32 length = 0;
    bool packaged = GetCurrentPackageFullName(&length, nullptr) != APPMODEL_ERROR_NO_PACKAGE;
    if (packaged) {
        PWSTR apps = nullptr;
        std::wstring alias;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &apps)))
            alias = std::wstring(apps) + L"\\Microsoft\\WindowsApps\\airlink-pkg.exe";
        CoTaskMemFree(apps);
        if (!alias.empty()) return L"\"" + alias + L"\" --background";
    }
    wchar_t exe[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return {};
    return L"\"" + std::wstring(exe) + L"\" --background";
}
}  // namespace

bool canStartAtLogin() { return !std::getenv("KOMPOZ_HEADLESS"); }

bool startAtLogin() {
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, L"AirLink", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

void setStartAtLogin(bool on) {
    HKEY h;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &h, nullptr) != ERROR_SUCCESS) return;
    if (std::wstring command = on ? loginCommand() : std::wstring(); !command.empty())
        RegSetValueExW(h, L"AirLink", 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()), DWORD((command.size() + 1) * sizeof(wchar_t)));
    else
        RegDeleteValueW(h, L"AirLink");
    RegCloseKey(h);
}

#else

bool canStartAtLogin() { return false; }
bool startAtLogin() { return false; }
void setStartAtLogin(bool) {}

#endif

void setShareHandler(std::function<void(std::vector<std::string>)> handler) {
    std::vector<std::string> early;
    {
        std::lock_guard lock(shareMutex);
        shareHandler = std::move(handler);
        early.swap(sharedEarly);
    }
    if (!early.empty()) shareHandler(std::move(early));
}

#if defined(__linux__)
namespace {
std::string statusPath() {
    std::string runtime = runtimeDir();
    return runtime.empty() ? std::string() : runtime + "/airlink.status";
}
}  // namespace

void publishStatus(const std::string& status, const std::string& tooltip, int received) {
    static const std::string path = statusPath();
    if (path.empty()) return;
    static bool cleanup = (std::atexit([] { std::remove(statusPath().c_str()); }), true);
    (void)cleanup;
    std::string temp = path + ".tmp";
    if (FILE* f = std::fopen(temp.c_str(), "w")) {
        std::fprintf(f, "%s\n%s\n%d\n", status.c_str(), tooltip.c_str(), received);
        std::fclose(f);
        std::rename(temp.c_str(), path.c_str());
    }
}
#else
void publishStatus(const std::string&, const std::string&, int) {}
#endif

std::optional<std::pair<int, int>> takePanelRequest() {
    std::lock_guard lock(shareMutex);
    return std::exchange(panelRequest, std::nullopt);
}

std::vector<std::pair<std::string, std::string>> takePhoneAppRequests() {
    std::lock_guard lock(shareMutex);
    return std::exchange(phoneAppRequests, {});
}

// ---- AirLink's global shortcuts ---------------------------------------------------------------

namespace {

// "Ctrl+Alt+V" → its modifiers and key: Ctrl, Alt, Shift and one of A–Z, 0–9, F1–F12, Space,
// Delete, Home, End, PageUp, PageDown, Left, Right, Up, Down.
struct Combo {
    bool ctrl = false, alt = false, shift = false;
    std::string key;
};
std::optional<Combo> parseCombo(const std::string& text) {
    Combo c;
    size_t start = 0;
    while (start <= text.size()) {
        size_t plus = text.find('+', start);
        std::string part = text.substr(start, plus == std::string::npos ? std::string::npos : plus - start);
        if (part == "Ctrl") c.ctrl = true;
        else if (part == "Alt") c.alt = true;
        else if (part == "Shift") c.shift = true;
        else if (!part.empty() && c.key.empty()) c.key = part;
        else return std::nullopt;
        if (plus == std::string::npos) break;
        start = plus + 1;
    }
    if (c.key.empty()) return std::nullopt;
    return c;
}

#if defined(_WIN32)
UINT windowsKey(const std::string& k) {
    if (k.size() == 1 && ((k[0] >= 'A' && k[0] <= 'Z') || (k[0] >= '0' && k[0] <= '9'))) return UINT(k[0]);
    if (k.size() >= 2 && k[0] == 'F' && std::isdigit((unsigned char)k[1])) {
        int n = std::atoi(k.c_str() + 1);
        if (n >= 1 && n <= 12) return UINT(VK_F1 + n - 1);
    }
    static const std::map<std::string, UINT> named = {{"Space", VK_SPACE}, {"Delete", VK_DELETE}, {"Home", VK_HOME},
        {"End", VK_END}, {"PageUp", VK_PRIOR}, {"PageDown", VK_NEXT}, {"Left", VK_LEFT}, {"Right", VK_RIGHT},
        {"Up", VK_UP}, {"Down", VK_DOWN}};
    auto it = named.find(k);
    return it == named.end() ? 0 : it->second;
}
std::mutex shortcutMutex;
std::map<std::string, std::string> windowsShortcuts;  // what each is now (set by the app)
#elif defined(__linux__)
std::string gdbusOutput(const std::vector<std::string>& argv);  // (below)
// Qt's key codes (kglobalaccel's): the key, with its modifiers' bits.
constexpr int kQtShift = 0x02000000, kQtCtrl = 0x04000000, kQtAlt = 0x08000000, kQtMeta = 0x10000000;
const std::vector<std::pair<std::string, int>>& qtNamed() {
    static const std::vector<std::pair<std::string, int>> named = {{"Space", 0x20}, {"Delete", 0x01000007}, {"Home", 0x01000010},
        {"End", 0x01000011}, {"Left", 0x01000012}, {"Up", 0x01000013}, {"Right", 0x01000014}, {"Down", 0x01000015},
        {"PageUp", 0x01000016}, {"PageDown", 0x01000017}};
    return named;
}
int qtKey(const std::string& k) {
    if (k.size() == 1 && ((k[0] >= 'A' && k[0] <= 'Z') || (k[0] >= '0' && k[0] <= '9'))) return k[0];
    if (k.size() >= 2 && k[0] == 'F' && std::isdigit((unsigned char)k[1])) {
        int n = std::atoi(k.c_str() + 1);
        if (n >= 1 && n <= 35) return 0x01000030 + n - 1;
    }
    for (const auto& [name, code] : qtNamed())
        if (name == k) return code;
    return 0;
}
std::string qtName(int code) {
    int key = code & 0x01ffffff;
    std::string name;
    if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) name = std::string(1, char(key));
    else if (key >= 0x01000030 && key <= 0x01000052) name = "F" + std::to_string(key - 0x01000030 + 1);
    else
        for (const auto& [n, c] : qtNamed())
            if (c == key) name = n;
    if (name.empty()) return "?";
    std::string mods = std::string(code & kQtCtrl ? "Ctrl+" : "") + (code & kQtAlt ? "Alt+" : "") + (code & kQtShift ? "Shift+" : "") +
                       (code & kQtMeta ? "Meta+" : "");
    return mods + name;
}
const char* kKdeComponent = "dev.airlink.AirLink.paste.desktop";
// kglobalaccel's action id for one of AirLink's: [component, action, the names shown].
std::string kdeActionId(const std::string& id) {
    if (id == "paste-text") return std::string("['") + kKdeComponent + "','pasteText','AirLink','" + tr("Son gelen metni yapıştır") + "']";
    if (id == "copy-files") return std::string("['") + kKdeComponent + "','copyFiles','AirLink','" + tr("Seçili dosyaları kopyala") + "']";
    return {};
}
std::vector<std::string> kga(const std::string& method) {
    return {"gdbus", "call", "--session", "--dest", "org.kde.kglobalaccel", "--object-path", "/kglobalaccel", "--method",
            "org.kde.KGlobalAccel." + method};
}
// The first key code in gdbus' print of an a(ai) ("([([201326678, 0, 0, 0],)],)"): 0 if none.
int firstCode(const std::string& printed) {
    size_t at = printed.find("([");
    while (at != std::string::npos) {
        size_t start = at + 2;
        if (start < printed.size() && (std::isdigit((unsigned char)printed[start]) || printed[start] == '-')) return std::atoi(printed.c_str() + start);
        at = printed.find("([", start);
    }
    return 0;
}
// The desktop file Plasma runs the shortcut from (also when the desktop integration wasn't installed).
void ensureKdeDesktopFile() {
    const char* home = std::getenv("HOME");
    const char* xdg = std::getenv("XDG_DATA_HOME");
    std::string data = xdg && *xdg ? xdg : home ? std::string(home) + "/.local/share" : "";
    if (data.empty()) return;
    std::string path = data + "/kglobalaccel/" + kKdeComponent;
    std::error_code ec;
    if (std::ifstream in(path); in) {  // (kept: install.sh's, or one written before; made again without copyFiles)
        std::string all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (all.find("copyFiles") != std::string::npos) return;
    }
    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) return;
    std::string bin(exe, size_t(n));
    if (const char* image = std::getenv("APPIMAGE")) bin = image;
    std::filesystem::create_directories(data + "/kglobalaccel", ec);
    std::ofstream(path) << "[Desktop Entry]\nType=Application\nName=AirLink\nIcon=airlink\nExec=\"" << bin
                        << "\"\nNoDisplay=true\nActions=pasteText;copyFiles\n\n[Desktop Action pasteText]\nName=Paste the text that came last\n"
                        << "Name[tr]=Son gelen metni yapıştır\nExec=\"" << bin << "\" --paste-text\nX-KDE-Shortcuts=Ctrl+Alt+V\n\n"
                        << "[Desktop Action copyFiles]\nName=Copy the selected files\nName[tr]=Seçili dosyaları kopyala\nExec=\"" << bin
                        << "\" --copy-files\nX-KDE-Shortcuts=Ctrl+Alt+C\n";
}
#endif

}  // namespace

std::string shortcutBackend() {
#if defined(_WIN32)
    return "app";
#elif defined(__linux__)
    static const bool kde = gdbusOutput(kga("allMainComponents")).find("(") != std::string::npos;
    return kde ? "kde" : "";
#else
    return "";
#endif
}

std::string shortcutKeys(const std::string& id) {
#if defined(_WIN32)
    std::lock_guard lock(shortcutMutex);
    auto it = windowsShortcuts.find(id);
    return it == windowsShortcuts.end() ? std::string() : it->second;
#elif defined(__linux__)
    std::string action = kdeActionId(id);
    if (action.empty() || shortcutBackend() != "kde") return {};
    int code = firstCode(gdbusOutput([&] { auto a = kga("shortcutKeys"); a.push_back(action); return a; }()));
    return code ? qtName(code) : std::string();
#else
    (void)id;
    return {};
#endif
}

std::string setShortcutKeys(const std::string& id, const std::string& keys) {
    std::optional<Combo> combo;
    if (!keys.empty() && !(combo = parseCombo(keys))) return "bad_keys";
#if defined(_WIN32)
    int hotkey = id == "paste-text" ? 1 : id == "copy-files" ? 2 : 0;
    if (!hotkey) return "unknown";
    UINT vk = combo ? windowsKey(combo->key) : 0;
    if (combo && vk == 0) return "bad_keys";
    DWORD thread = hotkeyThread;
    if (!thread) return "unsupported";
    HotkeyChange change{.id = hotkey, .vk = vk, .done = CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    if (combo) change.mods = (combo->ctrl ? MOD_CONTROL : 0) | (combo->alt ? MOD_ALT : 0) | (combo->shift ? MOD_SHIFT : 0);
    bool sent = PostThreadMessageW(thread, kHotkeyChange, 0, reinterpret_cast<LPARAM>(&change)) &&
                WaitForSingleObject(change.done, 3000) == WAIT_OBJECT_0;
    CloseHandle(change.done);
    if (!sent) return "unsupported";
    if (!change.ok) {
        std::lock_guard lock(shortcutMutex);
        windowsShortcuts[id] = "";
        return "taken";
    }
    std::lock_guard lock(shortcutMutex);
    windowsShortcuts[id] = keys;
    return {};
#elif defined(__linux__)
    std::string action = kdeActionId(id);
    if (action.empty()) return "unknown";
    if (shortcutBackend() != "kde") return "unsupported";
    int code = 0;
    if (combo) {
        int key = qtKey(combo->key);
        if (!key) return "bad_keys";
        code = key | (combo->ctrl ? kQtCtrl : 0) | (combo->alt ? kQtAlt : 0) | (combo->shift ? kQtShift : 0);
    }
    // (kglobalaccel lets two actions share keys: asked first; the keys this has already are its own)
    if (code && firstCode(gdbusOutput([&] { auto a = kga("shortcutKeys"); a.push_back(action); return a; }())) != code) {
        auto ask = kga("isGlobalShortcutAvailable");
        ask.push_back(std::to_string(code));
        ask.push_back(kKdeComponent);
        if (gdbusOutput(ask).find("false") != std::string::npos) return "taken";
    }
    ensureKdeDesktopFile();
    auto reg = kga("doRegister");
    reg.push_back(action);
    gdbusOutput(reg);
    auto set = kga("setShortcutKeys");
    set.push_back(action);
    set.push_back(code ? "[([" + std::to_string(code) + ",0,0,0],)]" : "@a(ai) []");
    set.push_back("6");  // (SetPresent and NoAutoloading: these keys now, not the ones kept)
    std::string printed = gdbusOutput(set);
    if (code && firstCode(printed) != code) return "taken";  // (another shortcut has them)
    return {};
#else
    (void)id, (void)combo;
    return "unsupported";
#endif
}

std::string localAddress() {
    // A UDP socket "connected" to an outside address sends nothing, but takes the address the
    // system would send from: this computer's on the network it is on.
#if defined(_WIN32)
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return {};
    SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    std::string result;
    if (s != INVALID_SOCKET) {
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(53);
        inet_pton(AF_INET, "192.0.2.1", &to.sin_addr);
        sockaddr_in me{};
        int len = sizeof(me);
        char text[INET_ADDRSTRLEN] = {};
        if (connect(s, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == 0 && getsockname(s, reinterpret_cast<sockaddr*>(&me), &len) == 0 &&
            inet_ntop(AF_INET, &me.sin_addr, text, sizeof(text)))
            result = text;
        closesocket(s);
    }
    WSACleanup();
    return result;
#elif defined(__linux__)
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return {};
    std::string result;
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(53);
    inet_pton(AF_INET, "192.0.2.1", &to.sin_addr);
    sockaddr_in me{};
    socklen_t len = sizeof(me);
    char text[INET_ADDRSTRLEN] = {};
    if (connect(s, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == 0 && getsockname(s, reinterpret_cast<sockaddr*>(&me), &len) == 0 &&
        inet_ntop(AF_INET, &me.sin_addr, text, sizeof(text)))
        result = text;
    close(s);
    return result;
#else
    return {};
#endif
}

std::vector<std::string> takePairLinks() { return {}; }

std::vector<std::string> takePasteRequests() {
    std::lock_guard lock(shareMutex);
    return std::exchange(pasteRequests, {});
}

bool setClipboardNow(const std::string& text, bool secret) {
#if defined(_WIN32)
    std::wstring wide = std::filesystem::path(std::u8string(text.begin(), text.end())).wstring();
    bool open = false;
    for (int i = 0; i < 20 && !(open = OpenClipboard(nullptr)); ++i) Sleep(25);  // (another app may hold it)
    if (!open) return false;
    EmptyClipboard();
    bool ok = false;
    if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (wide.size() + 1) * sizeof(wchar_t))) {
        std::memcpy(GlobalLock(mem), wide.c_str(), (wide.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(mem);
        ok = SetClipboardData(CF_UNICODETEXT, mem) != nullptr;
        if (!ok) GlobalFree(mem);
    }
    if (ok && secret) {
        UINT exclude = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
        if (HGLOBAL flag = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD))) {
            *static_cast<DWORD*>(GlobalLock(flag)) = 0;
            GlobalUnlock(flag);
            if (!SetClipboardData(exclude, flag)) GlobalFree(flag);
        }
    }
    CloseClipboard();
    return ok;
#else
    (void)text, (void)secret;
    return false;
#endif
}

std::vector<std::string> clipboardFiles() {
#if defined(_WIN32)
    std::vector<std::string> files;
    if (!IsClipboardFormatAvailable(CF_HDROP) || !OpenClipboard(nullptr)) return files;
    if (HANDLE data = GetClipboardData(CF_HDROP)) {
        auto drop = static_cast<HDROP>(GlobalLock(data));
        if (drop) {
            UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < count; ++i) {
                std::wstring name(DragQueryFileW(drop, i, nullptr, 0) + 1, L'\0');
                name.resize(DragQueryFileW(drop, i, name.data(), UINT(name.size())));
                files.push_back(toUtf8(name.c_str()));
            }
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return files;
#elif defined(__linux__)
    auto w = watchedClipboard();
    return w ? w->files : std::vector<std::string>{};
#else
    return {};
#endif
}

uint64_t clipboardSerial() {
#if defined(_WIN32)
    return GetClipboardSequenceNumber();
#elif defined(__linux__)
    auto w = watchedClipboard();
    return w ? w->serial : 0;
#else
    return 0;
#endif
}

bool setClipboardFiles(const std::vector<std::string>& paths) {
#if defined(_WIN32)
    if (paths.empty()) return false;
    // DROPFILES, then the paths (wide), each ended by a NUL, and one more NUL.
    std::wstring list;
    for (const auto& p : paths) list += std::filesystem::path(std::u8string(p.begin(), p.end())).wstring() + L'\0';
    list += L'\0';
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + list.size() * sizeof(wchar_t));
    if (!mem) return false;
    auto* drop = static_cast<DROPFILES*>(GlobalLock(mem));
    drop->pFiles = sizeof(DROPFILES);
    drop->fWide = TRUE;
    std::memcpy(reinterpret_cast<char*>(drop) + sizeof(DROPFILES), list.data(), list.size() * sizeof(wchar_t));
    GlobalUnlock(mem);
    bool open = false;
    for (int i = 0; i < 20 && !(open = OpenClipboard(nullptr)); ++i) Sleep(25);
    if (!open) {
        GlobalFree(mem);
        return false;
    }
    EmptyClipboard();
    bool ok = SetClipboardData(CF_HDROP, mem) != nullptr;
    if (!ok) GlobalFree(mem);
    // A copy, not a cut.
    if (HGLOBAL effect = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD))) {
        *static_cast<DWORD*>(GlobalLock(effect)) = DROPEFFECT_COPY;
        GlobalUnlock(effect);
        if (!SetClipboardData(RegisterClipboardFormatW(L"Preferred DropEffect"), effect)) GlobalFree(effect);
    }
    CloseClipboard();
    return ok;
#elif defined(__linux__)
    return writeClipboardFiles(paths);
#else
    (void)paths;
    return false;
#endif
}

void waitKeysReleased() {
#if defined(_WIN32)
    for (int i = 0; i < 60; ++i) {
        bool held = false;
        for (int key : {VK_CONTROL, VK_MENU, VK_SHIFT, VK_LWIN, VK_RWIN}) held |= (GetAsyncKeyState(key) & 0x8000) != 0;
        if (!held) return;
        Sleep(50);
    }
#else
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
#endif
}

void nodeStarted(void*) {}
void setPeerAliases(const std::map<std::string, std::string>&) {}
bool filesAccessGranted() { return false; }
void requestFilesAccess() {}
// A computer: its home folder, what paired devices may browse (when the user shares it).
std::string storageRoot() {
#if defined(_WIN32)
    const wchar_t* home = _wgetenv(L"USERPROFILE");
    if (!home) return {};
    auto text = std::filesystem::path(home).u8string();
    return std::string(text.begin(), text.end());
#else
    const char* home = std::getenv("HOME");
    return home ? home : "";
#endif
}

// A computer: its pictures and videos folders (a gallery for paired devices), or its music folder.
std::vector<std::string> mediaFolders(bool music) {
    std::vector<std::string> out;
    std::string home = storageRoot();
    if (home.empty()) return out;
#if defined(__linux__)
    std::vector<const char*> keys = music ? std::vector<const char*>{"XDG_MUSIC_DIR="} : std::vector<const char*>{"XDG_PICTURES_DIR=", "XDG_VIDEOS_DIR="};
    for (const char* key : keys) {
        std::string_view k(key);
        std::string found = home + (k.starts_with("XDG_PICTURES") ? "/Pictures" : k.starts_with("XDG_MUSIC") ? "/Music" : "/Videos");
        std::ifstream dirs(std::filesystem::path(home) / ".config/user-dirs.dirs");
        std::string line;
        while (std::getline(dirs, line)) {
            if (!line.starts_with(key)) continue;
            std::string value = line.substr(std::string_view(key).size());
            if (value.size() >= 2 && value.front() == '"') value = value.substr(1, value.size() - 2);
            if (value.starts_with("$HOME")) value = home + value.substr(5);
            if (value != home && value != home + "/") found = value;
        }
        out.push_back(found);
    }
#else
    if (music) out.push_back(home + "\\Music");
    else out.push_back(home + "\\Pictures"), out.push_back(home + "\\Videos");
#endif
    return out;
}
void setLandscape(bool) {}
void startMotion(const std::string&) {}
void stopMotion() {}
void vibrate(int, int) {}
void haptic(int) {}
bool startMic(const std::string&) { return false; }
void setDoNotDisturb(bool) {}
bool doNotDisturbAllowed() { return false; }
void openDoNotDisturbAccess() {}
void stopMic() {}

// ---- The phone's microphone as the DualSense's (Linux: a PipeWire pipe source) ----
namespace {
std::mutex micMutex;
int micFd = -1;
std::string micModule;  // pactl's module index
std::string micFifo;

// pactl's output (its first line), or "" when it failed.
std::string pactl(std::vector<std::string> args) {
#if defined(__linux__)
    args.insert(args.begin(), "pactl");
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    int out[2];
    if (pipe(out) != 0) return {};
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, out[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&actions, out[0]);
    pid_t pid = 0;
    bool spawned = posix_spawnp(&pid, "pactl", &actions, nullptr, argv.data(), environ) == 0;
    posix_spawn_file_actions_destroy(&actions);
    close(out[1]);
    std::string text;
    char buf[4096];
    ssize_t n;
    while (spawned && (n = read(out[0], buf, sizeof buf)) > 0) text.append(buf, size_t(n));
    close(out[0]);
    int status = -1;
    if (spawned) waitpid(pid, &status, 0);
    if (!spawned || !WIFEXITED(status) || WEXITSTATUS(status) != 0) return {};
    return text;
#else
    (void)args;
    return {};
#endif
}

const char* const micSource = "airlink_dualsense_mic";
}  // namespace

void virtualMicWrite(const std::vector<uint8_t>& pcm) {
#if defined(__linux__)
    std::lock_guard lock(micMutex);
    if (micFd < 0) {
        // One left by an AirLink that ended without taking it out goes first.
        for (std::string line; const auto& l : {pactl({"list", "short", "modules"})}) {
            std::istringstream lines(l);
            while (std::getline(lines, line))
                if (line.find(micSource) != std::string::npos) pactl({"unload-module", line.substr(0, line.find('\t'))});
        }
        const char* runtime = std::getenv("XDG_RUNTIME_DIR");
        micFifo = std::string(runtime ? runtime : "/tmp") + "/airlink-dualsense-mic";
        unlink(micFifo.c_str());
        if (mkfifo(micFifo.c_str(), 0600) != 0) return;
        std::string index = pactl({"load-module", "module-pipe-source", std::string("source_name=") + micSource, "file=" + micFifo,
                                   "format=s16le", "rate=48000", "channels=1",
                                   "source_properties=device.description='DualSense\\ Wireless\\ Controller' device.icon_name=input-gaming"});
        while (!index.empty() && (index.back() == '\n' || index.back() == ' ')) index.pop_back();
        if (index.empty()) {
            unlink(micFifo.c_str());
            return;
        }
        micModule = index;
        micFd = open(micFifo.c_str(), O_WRONLY | O_NONBLOCK);
        if (micFd < 0) return;
    }
    // (a full pipe: this piece is left out rather than the app waiting)
    ssize_t ignored = write(micFd, pcm.data(), pcm.size());
    (void)ignored;
#else
    (void)pcm;
#endif
}

void virtualMicStop() {
#if defined(__linux__)
    std::lock_guard lock(micMutex);
    if (micFd >= 0) close(micFd);
    micFd = -1;
    if (!micModule.empty()) pactl({"unload-module", micModule});
    micModule.clear();
    if (!micFifo.empty()) unlink(micFifo.c_str());
#endif
}

bool canShareSms() { return false; }
bool smsAccessGranted() { return false; }
void requestSmsAccess() {}
void smsRequest(const std::string&, const std::string&, const std::string&) {}

bool canShareCalls() { return false; }
bool callAccessGranted() { return false; }
void requestCallAccess() {}

bool canShareScreen() { return false; }
bool screenControlEnabled() { return false; }
void openScreenControlSettings() {}
bool batteryRestricted() { return false; }
void requestBatteryExemption() {}
bool needsBackgroundAutostartSettings() { return false; }
void openBackgroundAutostartSettings() {}

void stopPhoneScreenForPeer(const std::string&) {}
void setPauseScreenAudioDuringMusic(bool) {}
void openQrScanner() {}
void setScreenShareAudio(bool) {}
void chooseMediaAudioPlayers() {}
void chooseMediaAudioPlayers(const std::string&) {}
void setPlayerAudioTarget(const std::string&) {}

bool canUseAdvancedMode() { return false; }
bool canFling() { return false; }
bool flingEnabled() { return false; }
void setFlingEnabled(bool) {}
void setFlingActive(bool) {}
void setApiState(const std::string&) {}
void setApiTransfer(const std::string&) {}
bool flingMediaAccess() { return false; }
void requestFlingMediaAccess() {}
void startAdvancedSetup() {}
void advancedSetupResult(bool, const std::string&) {}
void helperStarted(bool, const std::string&) {}
void watchClipboardInBackground() {}

void log(const std::string& line) { std::fprintf(stderr, "airlink: %s\n", line.c_str()); }

// ---- Phone notifications: the computer only shows them ---------------------------------------

bool canShareNotifications() { return false; }
bool notificationAccessGranted() { return false; }
void openNotificationAccessSettings() {}
void notificationAction(const std::string&, const std::string&, const std::string&) {}

namespace {
std::atomic<bool> appForeground{true};
}  // namespace

void setAppForeground(bool foreground) { appForeground = foreground; }

namespace {
// Windows: notifications waiting for the tray icon to show them (takeTrayNotifications).
std::mutex trayNotificationsMutex;
std::vector<std::pair<std::string, std::string>> trayNotifications;

// A notification's title and text for what came from `from`.
std::pair<std::string, std::string> receivedText(const std::string& from, const std::vector<std::string>& files,
                                                 const std::string& text, bool secret) {
    if (!files.empty()) {
        auto name = [](const std::string& p) { auto s = p.find_last_of("/\\"); return s == std::string::npos ? p : p.substr(s + 1); };
        std::string title = files.size() == 1 ? trf("{} bir dosya gönderdi", from) : trf("{} {} dosya gönderdi", from, files.size());
        std::string body = files.size() > 1 ? trf("{} ve {} dosya daha", name(files[0]), files.size() - 1) : name(files[0]);
        return {title, body};
    }
    if (secret) return {trf("{} bir şifre gönderdi", from), tr("Panoya kondu (gizli)")};
    return {trf("{} panosunu paylaştı", from), text.size() > 240 ? text.substr(0, 240) + "…" : text};
}
}  // namespace

std::vector<std::pair<std::string, std::string>> takeTrayNotifications() {
    std::lock_guard lock(trayNotificationsMutex);
    return std::exchange(trayNotifications, {});
}

void notifyReceived(const std::string& from, const std::vector<std::string>& files, const std::string& text, bool secret) {
    if (appForeground) return;
    auto [title, body] = receivedText(from, files, text, secret);
#if defined(__linux__)
    std::string first = files.empty() ? std::string() : files[0];
    // notify-send waits for the user's choice and prints it: open the file or its folder.
    std::string openLabel = tr("Aç"), folderLabel = tr("Klasörde göster");
    std::thread([title, body, first, openLabel, folderLabel] {
        std::vector<std::string> argv = {"notify-send", "--app-name=AirLink", "--icon=airlink", title, body};
        if (!first.empty()) {
            argv.push_back("--action=open=" + openLabel);
            argv.push_back("--action=folder=" + folderLabel);
        }
        std::vector<char*> args;
        for (auto& a : argv) args.push_back(a.data());
        args.push_back(nullptr);
        int out[2];
        if (pipe(out) != 0) return;
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, out[1], 1);
        posix_spawn_file_actions_addclose(&actions, out[0]);
        pid_t pid = 0;
        bool spawned = posix_spawnp(&pid, "notify-send", &actions, nullptr, args.data(), environ) == 0;
        posix_spawn_file_actions_destroy(&actions);
        close(out[1]);
        std::string chosen;
        char buf[64];
        ssize_t n;
        while ((n = read(out[0], buf, sizeof buf)) > 0) chosen.append(buf, size_t(n));
        close(out[0]);
        if (spawned) waitpid(pid, nullptr, 0);
        if (chosen.starts_with("open")) openFile(first);
        else if (chosen.starts_with("folder")) showInFolder(first);
    }).detach();
#else
    // Windows: the tray icon shows it (a toast on Windows 10 and 11).
    std::lock_guard lock(trayNotificationsMutex);
    trayNotifications.emplace_back(std::move(title), std::move(body));
#endif
}

void passwordAnswered() {}  // (notify-send's question stays until it is closed; answering it again does nothing)

bool clipboardMarkedSensitive() {
#if defined(_WIN32)
    static const UINT exclude = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    return exclude && IsClipboardFormatAvailable(exclude);
#else
    return false;  // (Linux: Kompoz's ClipMetadata.isSensitive)
#endif
}

#if defined(__linux__)
namespace {
// A notification with two buttons (notify-send waits and prints the one pressed): `answer(true)`
// for "yes", `answer(false)` for "no"; nothing when it is closed. On a thread of its own.
void askInNotification(const std::string& title, const std::string& text, const std::string& yes, const std::string& no,
                       std::function<void(bool)> answer) {
    std::vector<std::string> argv = {"notify-send", "--app-name=AirLink", "--icon=airlink", "--urgency=normal",
                                     "--action=yes=" + yes, "--action=no=" + no, title, text};
    std::thread([answer = std::move(answer), argv]() mutable {
        std::vector<char*> args;
        for (auto& a : argv) args.push_back(a.data());
        args.push_back(nullptr);
        int out[2];
        if (pipe(out) != 0) return;
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, out[1], 1);
        posix_spawn_file_actions_addclose(&actions, out[0]);
        pid_t pid = 0;
        bool spawned = posix_spawnp(&pid, "notify-send", &actions, nullptr, args.data(), environ) == 0;
        posix_spawn_file_actions_destroy(&actions);
        close(out[1]);
        std::string chosen;
        char buf[32];
        ssize_t n;
        while ((n = read(out[0], buf, sizeof buf)) > 0) chosen.append(buf, size_t(n));
        close(out[0]);
        if (spawned) waitpid(pid, nullptr, 0);
        if (chosen.starts_with("yes")) answer(true);
        else if (chosen.starts_with("no")) answer(false);
    }).detach();
}
}  // namespace
#endif

void askSendPassword(std::function<void(bool)> answer) {
#if defined(__linux__)
    askInNotification(tr("Panoda şifre var"), tr("Güvenilir cihazlarınıza gönderilsin mi?"), tr("Gönder"), tr("Gönderme"), std::move(answer));
#else
    (void)answer;  // the app's own dialog asks
#endif
}

void askFileOffer(const std::string& title, const std::string& text, std::function<void(bool)> answer) {
#if defined(__linux__)
    askInNotification(title, text, tr("Kabul et"), tr("Reddet"), std::move(answer));
#elif defined(_WIN32)
    // (the tray icon's notifications have no buttons: answered in the panel or the window)
    (void)answer;
    std::lock_guard lock(trayNotificationsMutex);
    trayNotifications.emplace_back(title, text + "\n" + tr("Kabul etmek için AirLink simgesine tıklayın."));
#else
    (void)title, (void)text, (void)answer;
#endif
}

void askAppAccess(uint64_t, const std::string& title, const std::string& text, std::function<void(bool)> answer) {
#if defined(__linux__)
    askInNotification(title, text, tr("İzin ver"), tr("Reddet"), std::move(answer));
#elif defined(_WIN32)
    (void)answer;
    std::lock_guard lock(trayNotificationsMutex);
    trayNotifications.emplace_back(title, tr("Yanıt vermek için AirLink simgesine tıklayın."));
    (void)text;
#else
    (void)title, (void)text, (void)answer;
#endif
}
void cancelAppAccess(uint64_t) {}  // (a notification's answer for a question gone is ignored)

void showDesktopNotification(const std::string& title, const std::string& body) {
#if defined(__linux__)
    // The desktop's own notifications (freedesktop.org), through notify-send: no shell, so the
    // phone's text is passed as it is.
    std::string t = title, b = body;
    std::thread([t, b] {
        pid_t pid = 0;
        const char* args[] = {"notify-send", "--app-name=AirLink", "--icon=airlink", t.c_str(), b.c_str(), nullptr};
        if (posix_spawnp(&pid, "notify-send", nullptr, nullptr, const_cast<char* const*>(args), environ) == 0)
            waitpid(pid, nullptr, 0);
    }).detach();
#elif defined(_WIN32)
    std::lock_guard lock(trayNotificationsMutex);  // (the tray icon shows them: a toast)
    trayNotifications.emplace_back(title, body);
#else
    (void)title, (void)body;
#endif
}

bool moveToTrash(const std::string& path) {
#if defined(__linux__)
    pid_t pid = 0;
    int status = -1;
    const char* args[] = {"gio", "trash", "--", path.c_str(), nullptr};
    if (posix_spawnp(&pid, "gio", nullptr, nullptr, const_cast<char* const*>(args), environ) != 0) return false;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#elif defined(_WIN32)
    std::wstring from = std::filesystem::path(std::u8string(path.begin(), path.end())).wstring();
    from.push_back(L'\0');  // (a list ended by two NULs)
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    return SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted;
#else
    (void)path;
    return false;
#endif
}

// The gamepad's udev rule (app/packaging/linux/udev/70-airlink-gamepad.rules says the same, with
// more words): /dev/uhid and the controller's hidraw for the user, its touchpad's resolution.
static const char* const gamepadRule[] = {
        "# AirLink: the phone as a full DualSense (light bar, motors). v2",
        "KERNEL==\"uhid\", TAG+=\"uaccess\"",
        "KERNEL==\"hidraw*\", KERNELS==\"*054C:0CE6*\", TAG+=\"uaccess\"",
        "# Its touchpad as a pad about 16 cm wide, so a finger on the phone moves the pointer well (AirLink's controllers' addresses start 02:a1:71).",
        "SUBSYSTEM==\"input\", KERNEL==\"event*\", ATTRS{name}==\"*DualSense Wireless Controller Touchpad\", ATTRS{uniq}==\"02:a1:71:*\", ENV{EVDEV_ABS_00}=\"::12\", ENV{EVDEV_ABS_01}=\"::12\", ENV{EVDEV_ABS_35}=\"::12\", ENV{EVDEV_ABS_36}=\"::12\"",
};
static const char* const gamepadRulePath = "/etc/udev/rules.d/70-airlink-gamepad.rules";

bool gamepadRuleCurrent() {
#if defined(__linux__)
    std::ifstream in(gamepadRulePath);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    for (const char* line : gamepadRule)
        if (text.find(line) == std::string::npos) return false;
    return true;
#else
    return true;
#endif
}

void installGamepadRule(std::function<void(bool)> done) {
#if defined(__linux__)
    std::thread([done] {
        // printf '%s\n' 'line' 'line' … > the file, each line single-quoted for the shell.
        std::string script = "printf '%s\\n'";
        for (const char* line : gamepadRule) {
            std::string quoted = "'";
            for (const char* c = line; *c; ++c) quoted += *c == '\'' ? std::string("'\\''") : std::string(1, *c);
            script += " " + quoted + "'";
        }
        script += std::string(" > ") + gamepadRulePath +
                  " && udevadm control --reload-rules && udevadm trigger --action=change --name-match=uhid"
                  " && udevadm trigger --action=change --subsystem-match=input";
        const char* args[] = {"pkexec", "/bin/sh", "-c", script.c_str(), nullptr};
        pid_t pid = 0;
        int status = -1;
        bool ok = posix_spawnp(&pid, "pkexec", nullptr, nullptr, const_cast<char* const*>(args), environ) == 0 &&
                  waitpid(pid, &status, 0) > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
        if (ok) std::this_thread::sleep_for(std::chrono::milliseconds(500));  // (the access list set)
        done(ok);
    }).detach();
#else
    done(false);
#endif
}

void lockScreen() {
#if defined(__linux__)
    // The session's own lock (logind tells the desktop's locker); else the desktop's screensaver.
    std::thread([] {
        auto run = [](std::vector<const char*> args) {
            args.push_back(nullptr);
            pid_t pid = 0;
            int status = -1;
            if (posix_spawnp(&pid, args[0], nullptr, nullptr, const_cast<char* const*>(args.data()), environ) != 0) return false;
            waitpid(pid, &status, 0);
            return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        };
        if (const char* id = std::getenv("XDG_SESSION_ID"); id && *id && run({"loginctl", "lock-session", id})) return;
        if (run({"loginctl", "lock-session"})) return;
        if (run({"dbus-send", "--session", "--dest=org.freedesktop.ScreenSaver", "--type=method_call", "/org/freedesktop/ScreenSaver",
                 "org.freedesktop.ScreenSaver.Lock"}))
            return;
        run({"xdg-screensaver", "lock"});
    }).detach();
#elif defined(_WIN32)
    LockWorkStation();
#endif
}

void stageUris(const std::vector<std::string>&, std::function<void(std::vector<std::string>)> done) {
    done({});  // desktop drops come as paths
}

void filesReceived(const std::vector<std::string>&) {}

// ---- A phone app's shortcut (`airlink --phone-app COMPONENT LABEL`) ---------------------------

namespace {

// The package of "package/.Activity", made safe as a file name.
std::string shortcutId(const std::string& component) {
    std::string id = component.substr(0, component.find('/'));
    for (char& c : id)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.' && c != '-' && c != '_') c = '_';
    return id.empty() ? std::string("app") : id;
}

std::filesystem::path pathOf(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }

bool writeFile(const std::filesystem::path& path, const std::string& bytes) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << bytes;
    return bool(out);
}

}  // namespace

#if defined(__linux__)

namespace {

std::filesystem::path homeDir() {
    const char* home = std::getenv("HOME");
    return home ? std::filesystem::path(home) : std::filesystem::path("/tmp");
}

// The host's ~/.local/share (a Flatpak's XDG_DATA_HOME is its own, under ~/.var/app).
std::filesystem::path hostDataHome() {
    const char* data = std::getenv("FLATPAK_ID") ? nullptr : std::getenv("XDG_DATA_HOME");
    return data && *data ? std::filesystem::path(data) : homeDir() / ".local/share";
}

// The desktop folder (XDG_DESKTOP_DIR in user-dirs.dirs: "Masaüstü" in Turkish, and so on).
std::filesystem::path desktopDir() {
    std::ifstream dirs(homeDir() / ".config/user-dirs.dirs");
    std::string line;
    while (std::getline(dirs, line)) {
        if (!line.starts_with("XDG_DESKTOP_DIR=")) continue;
        std::string value = line.substr(16);
        if (value.size() >= 2 && value.front() == '"') value = value.substr(1, value.size() - 2);
        if (value.starts_with("$HOME")) return homeDir() / value.substr(value.size() > 5 && value[5] == '/' ? 6 : 5);
        return pathOf(value);
    }
    return homeDir() / "Desktop";
}

// One argument of a .desktop entry's Exec, quoted as its spec says.
std::string execArg(const std::string& arg) {
    std::string out = "\"";
    for (char c : arg) {
        if (c == '"' || c == '`' || c == '$' || c == '\\') out += '\\';
        if (c == '%') out += '%';
        out += c;
    }
    return out + "\"";
}

// A value on a .desktop line: no line breaks.
std::string entryValue(std::string text) {
    for (char& c : text)
        if (c == '\n' || c == '\r') c = ' ';
    return text;
}

}  // namespace

bool canMakeAppShortcuts() { return true; }

std::string makePhoneAppShortcut(const std::string& label, const std::string& component, const std::string& iconPng, bool onDesktop) {
    std::string id = shortcutId(component);
    auto applications = hostDataHome() / "applications";
    // (the icon next to the entries: a folder a Flatpak may write too)
    auto icon = applications / "airlink-icons" / (id + ".png");
    if (!iconPng.empty() && !writeFile(icon, iconPng)) return tr("Simge kaydedilemedi");
    std::string command;
    if (const char* flatpak = std::getenv("FLATPAK_ID")) command = std::string("flatpak run ") + flatpak;
    else if (std::string bin = hostBinary(); !bin.empty()) command = execArg(bin);
    else return tr("AirLink'in yeri bulunamadı");
    std::string entry = "[Desktop Entry]\n"
                        "Type=Application\n"
                        "Name=" + entryValue(label) + "\n"
                        "Comment=" + entryValue(trf("Telefondaki {}, AirLink ile kendi penceresinde", label)) + "\n"
                        "Exec=" + command + " --phone-app " + execArg(component) + " " + execArg(label) + "\n" +
                        (iconPng.empty() ? std::string("Icon=airlink\n") : "Icon=" + icon.string() + "\n") +
                        "Terminal=false\n"
                        "Categories=Utility;\n"
                        "X-AirLink-Component=" + entryValue(component) + "\n";
    auto file = (onDesktop ? desktopDir() : applications) / ("airlink-" + id + ".desktop");
    if (!writeFile(file, entry)) return trf("{} yazılamadı", file.string());
    // A desktop's launcher must be executable to be trusted (KDE, GNOME); the menu's are read as they are.
    std::error_code ec;
    std::filesystem::permissions(file, std::filesystem::perms::owner_exec | std::filesystem::perms::group_exec | std::filesystem::perms::others_exec,
                                 std::filesystem::perm_options::add, ec);
    if (!onDesktop) {
        // (the menus see a new entry at once where they watch the folder; update-desktop-database for the rest)
        std::thread([dir = applications.string()] {
            pid_t pid = 0;
            const char* args[] = {"update-desktop-database", dir.c_str(), nullptr};
            if (posix_spawnp(&pid, "update-desktop-database", nullptr, nullptr, const_cast<char* const*>(args), environ) == 0)
                waitpid(pid, nullptr, 0);
        }).detach();
    }
    return {};
}

#elif defined(_WIN32)

bool canMakeAppShortcuts() { return true; }

std::string makePhoneAppShortcut(const std::string& label, const std::string& component, const std::string& iconPng, bool onDesktop) {
    std::string id = shortcutId(component);
    // The icon as an .ico holding the PNG as it is (Vista and later read those).
    std::wstring icoPath;
    if (!iconPng.empty()) {
        PWSTR local = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
            auto ico = std::filesystem::path(local) / L"AirLink" / L"app-icons" / (pathOf(id).wstring() + L".ico");
            uint32_t size = uint32_t(iconPng.size());
            std::string bytes = {0, 0, 1, 0, 1, 0};                  // ICONDIR: an icon, one image
            bytes += std::string{0, 0, 0, 0, 1, 0, 32, 0};          // 256x256 (0), no palette, 1 plane, 32 bits
            for (int i = 0; i < 4; ++i) bytes += char((size >> (8 * i)) & 0xff);
            for (int i = 0; i < 4; ++i) bytes += char((22u >> (8 * i)) & 0xff);  // the image right after
            bytes += iconPng;
            if (writeFile(ico, bytes)) icoPath = ico.wstring();
        }
        CoTaskMemFree(local);
    }
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(onDesktop ? FOLDERID_Desktop : FOLDERID_Programs, 0, nullptr, &folder))) return tr("Klasör bulunamadı");
    std::wstring name = pathOf(label).wstring();
    for (wchar_t& c : name)
        if (wcschr(L"\\/:*?\"<>|", c)) c = L'_';
    std::filesystem::path link = std::filesystem::path(folder) / (onDesktop ? std::filesystem::path() : std::filesystem::path(L"AirLink")) / (name + L".lnk");
    CoTaskMemFree(folder);
    std::error_code ec;
    std::filesystem::create_directories(link.parent_path(), ec);
    wchar_t exe[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return tr("AirLink'in yeri bulunamadı");
    std::wstring args = L"--phone-app \"" + pathOf(component).wstring() + L"\" \"" + name + L"\"";
    bool initialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    bool saved = false;
    IShellLinkW* shell = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell)))) {
        shell->SetPath(exe);
        shell->SetArguments(args.c_str());
        shell->SetDescription(name.c_str());
        if (!icoPath.empty()) shell->SetIconLocation(icoPath.c_str(), 0);
        IPersistFile* file = nullptr;
        if (SUCCEEDED(shell->QueryInterface(IID_PPV_ARGS(&file)))) {
            saved = SUCCEEDED(file->Save(link.c_str(), TRUE));
            file->Release();
        }
        shell->Release();
    }
    if (initialized) CoUninitialize();
    return saved ? std::string() : tr("Kısayol kaydedilemedi");
}

#else

bool canMakeAppShortcuts() { return false; }
std::string makePhoneAppShortcut(const std::string&, const std::string&, const std::string&, bool) { return "unsupported"; }

#endif

// ---- Updates --------------------------------------------------------------------------------

void notifyUpdate(const std::string& version) {
    std::string title = trf("AirLink {} çıktı", version), body = tr("AirLink'in Ayarlar'ından güncelleyebilirsiniz.");
#if defined(_WIN32)
    std::lock_guard lock(trayNotificationsMutex);
    trayNotifications.emplace_back(title, body);
#else
    showDesktopNotification(title, body);
#endif
}

bool updateRestarts(const std::string& kind) { return kind != "flatpak" && !kind.empty(); }

#if defined(__linux__)

namespace {

// Runs a program and waits for it: its exit code (-1: it didn't start).
int runAndWait(const std::vector<std::string>& argv) {
    std::vector<char*> args;
    std::vector<std::string> copy = argv;
    for (auto& a : copy) args.push_back(a.data());
    args.push_back(nullptr);
    pid_t pid = 0;
    if (posix_spawnp(&pid, args[0], nullptr, nullptr, args.data(), environ) != 0) return -1;
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

bool hasProgram(const char* name) { return runAndWait({"sh", "-c", std::string("command -v ") + name + " >/dev/null"}) == 0; }

std::string thisBinary() {
    std::error_code ec;
    auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::string() : exe.string();
}

// Starts `bin` again (hidden in the tray) once this process has ended: a detached shell waits
// for this pid (one instance at a time: the new one would hand itself to this one otherwise).
void restartAs(const std::string& bin) {
    std::string script = "while kill -0 " + std::to_string(getpid()) + " 2>/dev/null; do sleep 0.2; done; exec \"$0\" --background";
    pid_t pid = 0;
    const char* args[] = {"setsid", "sh", "-c", script.c_str(), bin.c_str(), nullptr};
    posix_spawnp(&pid, "setsid", nullptr, nullptr, const_cast<char* const*>(args), environ);
}

// The Plasma panel widget, upgraded where it is installed for this user (or installed: it came
// with AirLink, the user may have removed it).
void upgradePlasmoid(const std::string& file) {
    if (file.empty() || !hasProgram("kpackagetool6")) return;
    bool installed = runAndWait({"kpackagetool6", "--type", "Plasma/Applet", "--show", "dev.airlink.panel"}) == 0;
    runAndWait({"kpackagetool6", "--type", "Plasma/Applet", installed ? "--upgrade" : "--install", file});
}

std::string fileEnding(const std::vector<std::string>& files, const std::string& end) {
    for (const auto& f : files)
        if (f.ends_with(end)) return f;
    return {};
}

}  // namespace

std::string updateKind() {
    if (std::getenv("FLATPAK_ID")) return "flatpak";
    if (const char* image = std::getenv("APPIMAGE"); image && *image) return "appimage";
    std::string bin = thisBinary();
    if (bin.starts_with("/opt/airlink/")) return "deb";
    auto dir = std::filesystem::path(bin).parent_path();
    std::error_code ec;
    // A build from the source tree (CMake's build folder): not replaced by a release.
    if (std::filesystem::exists(dir / "CMakeCache.txt", ec)) return {};
    // The release tar.gz: its packaging/ folder next to the binary.
    if (std::filesystem::exists(dir / "packaging" / "install.sh", ec)) return "tar";
    return {};
}

std::string applyUpdate(const std::string& kind, const std::vector<std::string>& files) {
    if (kind == "appimage") {
        std::string image = std::getenv("APPIMAGE") ? std::getenv("APPIMAGE") : "";
        std::string fresh = fileEnding(files, ".AppImage");
        if (image.empty() || fresh.empty()) return tr("AppImage bulunamadı");
        // Beside it first, then renamed over it (the running one keeps its open file).
        std::string next = image + ".new";
        std::error_code ec;
        std::filesystem::copy_file(fresh, next, std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) return trf("{} yazılamadı ({})", next, ec.message());
        std::filesystem::permissions(next, std::filesystem::perms::owner_all | std::filesystem::perms::group_read | std::filesystem::perms::group_exec |
                                               std::filesystem::perms::others_read | std::filesystem::perms::others_exec, ec);
        std::filesystem::rename(next, image, ec);
        if (ec) return trf("{} değiştirilemedi ({})", image, ec.message());
        upgradePlasmoid(fileEnding(files, ".plasmoid"));
        restartAs(image);
        return {};
    }
    if (kind == "deb") {
        std::string deb = fileEnding(files, ".deb");
        if (deb.empty()) return tr(".deb bulunamadı");
        if (!hasProgram("pkexec")) return tr("pkexec yok: .deb'i elle kurun");
        // apt-get resolves new dependencies; dpkg where there is no apt.
        int code = hasProgram("apt-get") ? runAndWait({"pkexec", "apt-get", "install", "-y", "--allow-downgrades", deb})
                                         : runAndWait({"pkexec", "dpkg", "-i", deb});
        if (code == 126 || code == 127) return tr("yetki verilmedi");
        if (code != 0) return trf("paket kurulamadı (çıkış kodu {})", code);
        restartAs("/usr/bin/airlink");
        return {};
    }
    if (kind == "tar") {
        std::string archive = fileEnding(files, ".tar.gz");
        std::string bin = thisBinary();
        auto dir = std::filesystem::path(bin).parent_path();
        if (archive.empty() || bin.empty()) return tr("arşiv bulunamadı");
        if (access(dir.c_str(), W_OK) != 0) return trf("{} klasörüne yazılamıyor", dir.string());
        auto unpacked = std::filesystem::path(archive).parent_path() / "unpacked";
        std::error_code ec;
        std::filesystem::create_directories(unpacked, ec);
        if (runAndWait({"tar", "-xzf", archive, "-C", unpacked.string(), "--strip-components=1"}) != 0) return tr("arşiv açılamadı");
        // Over the old files (a running binary is replaced, not written into: --remove-destination).
        if (runAndWait({"cp", "-a", "--remove-destination", (unpacked / ".").string(), dir.string()}) != 0) return trf("{} klasörüne kopyalanamadı", dir.string());
        // The menus, the file managers' entries and the Plasma widget, pointing at it as before.
        runAndWait({"sh", (dir / "packaging" / "install.sh").string(), bin});
        restartAs(bin);
        return {};
    }
    if (kind == "flatpak") {
        // Not replaced from inside its sandbox: the bundle goes to the software center (Discover,
        // GNOME Software), which installs it over this one.
        std::string bundle = fileEnding(files, ".flatpak");
        if (bundle.empty()) return tr(".flatpak bulunamadı");
        openFile(bundle);
        return {};
    }
    return tr("bu kurulum kendini güncelleyemiyor");
}

#elif defined(_WIN32)

namespace {
std::wstring wide(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())).wstring(); }

std::wstring exePath() {
    wchar_t exe[MAX_PATH];
    return GetModuleFileNameW(nullptr, exe, MAX_PATH) ? std::wstring(exe) : std::wstring();
}

bool spawnDetached(std::wstring commandLine) {
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}
}  // namespace

std::string updateKind() {
    auto dir = std::filesystem::path(exePath()).parent_path();
    std::error_code ec;
    if (std::filesystem::exists(dir / L"uninstall.exe", ec)) return "windows-installer";
    if (std::filesystem::exists(dir / L"CMakeCache.txt", ec)) return {};
    return "windows-zip";
}

std::string applyUpdate(const std::string& kind, const std::vector<std::string>& files) {
    std::string file = files.empty() ? std::string() : files.front();
    if (file.empty()) return tr("dosya bulunamadı");
    if (kind == "windows-installer") {
        // Silent: it closes this AirLink, installs over it and starts the new one (installer.nsi).
        if (!spawnDetached(L"\"" + wide(file) + L"\" /S")) return tr("kurulum başlatılamadı");
        return {};
    }
    if (kind == "windows-zip") {
        // PowerShell waits for this process, unpacks the zip over its folder and starts it again.
        auto dir = std::filesystem::path(exePath()).parent_path();
        std::wstring ps = L"$p=" + std::to_wstring(GetCurrentProcessId()) + L"; while (Get-Process -Id $p -ErrorAction SilentlyContinue) { Start-Sleep -Milliseconds 200 }; "
                          L"$t=Join-Path $env:TEMP 'airlink-update'; Remove-Item -Recurse -Force $t -ErrorAction SilentlyContinue; "
                          L"Expand-Archive -Force -LiteralPath '" + wide(file) + L"' -DestinationPath $t; "
                          L"$s=(Get-ChildItem $t -Directory | Select-Object -First 1).FullName; if (-not $s) { $s=$t }; "
                          L"Copy-Item -Recurse -Force (Join-Path $s '*') '" + dir.wstring() + L"'; "
                          L"Start-Process -FilePath '" + (dir / L"airlink.exe").wstring() + L"' -ArgumentList '--background'";
        if (!spawnDetached(L"powershell -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -Command \"" + ps + L"\"")) return tr("güncelleme başlatılamadı");
        return {};
    }
    return tr("bu kurulum kendini güncelleyemiyor");
}

#else

std::string updateKind() { return {}; }
std::string applyUpdate(const std::string&, const std::vector<std::string>&) { return "unsupported"; }

#endif

// ---- File transfers' notifications (showTransferProgress) ----------------------------------

#if defined(__linux__)

namespace {

// org.freedesktop.Notifications through gdbus (glib's, on every desktop): Notify replacing the
// transfer's own notification each time, and its ActionInvoked signal watched for İptal.
struct TransferNote {
    uint32_t id = 0;
};
std::mutex transferNotesMutex;
std::map<std::string, TransferNote> transferNotes;  // by transfer
std::vector<std::string> cancelledTransfers;
bool transferMonitorStarted = false;

// A GVariant text string: in single quotes, with \ and ' escaped.
std::string variantText(const std::string& s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\\' || c == '\'') out += '\\';
        out += c;
    }
    return out + "'";
}

// Runs gdbus and gives what it printed.
std::string gdbusOutput(const std::vector<std::string>& argv) {
    std::vector<char*> args;
    std::vector<std::string> copy = argv;
    for (auto& a : copy) args.push_back(a.data());
    args.push_back(nullptr);
    int out[2];
    if (pipe2(out, O_CLOEXEC) != 0) return {};
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, out[1], 1);
    posix_spawn_file_actions_addclose(&actions, out[0]);
    pid_t pid = 0;
    bool spawned = posix_spawnp(&pid, "gdbus", &actions, nullptr, args.data(), environ) == 0;
    posix_spawn_file_actions_destroy(&actions);
    close(out[1]);
    std::string text;
    char buf[256];
    ssize_t n;
    while ((n = read(out[0], buf, sizeof buf)) > 0) text.append(buf, size_t(n));
    close(out[0]);
    if (spawned) waitpid(pid, nullptr, 0);
    return text;
}

// Watches ActionInvoked for the transfers' İptal, for AirLink's life.
void startTransferMonitor() {
    if (transferMonitorStarted) return;
    transferMonitorStarted = true;
    std::thread([] {
        const char* args[] = {"gdbus", "monitor", "--session", "--dest", "org.freedesktop.Notifications", "--object-path",
                              "/org/freedesktop/Notifications", nullptr};
        int out[2];
        if (pipe2(out, O_CLOEXEC) != 0) return;
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, out[1], 1);
        posix_spawn_file_actions_addclose(&actions, out[0]);
        pid_t pid = 0;
        bool spawned = posix_spawnp(&pid, "gdbus", &actions, nullptr, const_cast<char* const*>(args), environ) == 0;
        posix_spawn_file_actions_destroy(&actions);
        close(out[1]);
        if (!spawned) {
            close(out[0]);
            return;
        }
        std::string line;
        char c;
        while (read(out[0], &c, 1) == 1) {
            if (c != '\n') {
                line += c;
                continue;
            }
            // ".../Notifications: org.freedesktop.Notifications.ActionInvoked (uint32 42, 'cancel')"
            auto at = line.find("ActionInvoked (uint32 ");
            if (at != std::string::npos && line.find("'cancel'") != std::string::npos) {
                uint32_t id = uint32_t(std::strtoul(line.c_str() + at + 22, nullptr, 10));
                std::lock_guard lock(transferNotesMutex);
                for (const auto& [transfer, note] : transferNotes)
                    if (note.id == id) cancelledTransfers.push_back(transfer);
            }
            line.clear();
        }
        close(out[0]);
    }).detach();
}

// The notifications' calls, one after another on a thread of their own: each update replaces the
// notification the one before made (its id must be back first); updates waiting for the same
// transfer are merged into the latest.
struct NoteJob {
    std::string transfer;
    std::vector<std::string> notify;  // gdbus's arguments after the call's; empty: close it
};
std::mutex noteJobsMutex;
std::condition_variable noteJobsReady;
std::deque<NoteJob> noteJobs;
bool noteWorkerStarted = false;

void runNoteJob(const NoteJob& job) {
    uint32_t id = 0;
    {
        std::lock_guard lock(transferNotesMutex);
        if (auto it = transferNotes.find(job.transfer); it != transferNotes.end()) id = it->second.id;
    }
    std::vector<std::string> argv = {"gdbus", "call", "--session", "--dest", "org.freedesktop.Notifications",
                                     "--object-path", "/org/freedesktop/Notifications", "--method"};
    if (job.notify.empty()) {
        if (id == 0) return;
        argv.insert(argv.end(), {"org.freedesktop.Notifications.CloseNotification", std::to_string(id)});
        gdbusOutput(argv);
        return;
    }
    argv.insert(argv.end(), {"org.freedesktop.Notifications.Notify", "AirLink", std::to_string(id)});
    argv.insert(argv.end(), job.notify.begin(), job.notify.end());
    std::string reply = gdbusOutput(argv);  // "(uint32 42,)"
    auto at = reply.find("uint32 ");
    if (at == std::string::npos) return;
    std::lock_guard lock(transferNotesMutex);
    transferNotes[job.transfer].id = uint32_t(std::strtoul(reply.c_str() + at + 7, nullptr, 10));
}

void queueNoteJob(NoteJob job) {
    std::lock_guard lock(noteJobsMutex);
    if (!noteWorkerStarted) {
        noteWorkerStarted = true;
        std::thread([] {
            while (true) {
                NoteJob job;
                {
                    std::unique_lock lock(noteJobsMutex);
                    noteJobsReady.wait(lock, [] { return !noteJobs.empty(); });
                    job = std::move(noteJobs.front());
                    noteJobs.pop_front();
                }
                runNoteJob(job);
            }
        }).detach();
    }
    // (a waiting update of the same transfer: this one in its place)
    bool merged = false;
    for (NoteJob& waiting : noteJobs)
        if (waiting.transfer == job.transfer && !waiting.notify.empty() && !job.notify.empty()) {
            waiting = job;
            merged = true;
        }
    if (!merged) noteJobs.push_back(std::move(job));
    noteJobsReady.notify_one();
}

}  // namespace

void showTransferProgress(const std::string& transferId, const std::string& title, const std::string& text, int percent, bool ended) {
    {
        std::lock_guard lock(transferNotesMutex);
        transferNotes.try_emplace(transferId);
        startTransferMonitor();
    }
    std::string actions = ended ? "@as []" : "['cancel', " + variantText(tr("İptal")) + "]";
    std::string hints = "{'desktop-entry': <'airlink'>";
    if (!ended && percent >= 0) hints += ", 'value': <int32 " + std::to_string(percent) + ">";
    if (ended) hints += ", 'transient': <true>";
    hints += "}";
    queueNoteJob({transferId, {"airlink", variantText(title), variantText(text), actions, hints, ended ? "5000" : "0"}});
}

void hideTransferProgress(const std::string& transferId) {
    queueNoteJob({transferId, {}});
    // (forgotten after it is closed: its id is needed for that)
    std::thread([transferId] {
        std::this_thread::sleep_for(std::chrono::seconds(10));
        std::lock_guard lock(transferNotesMutex);
        transferNotes.erase(transferId);
    }).detach();
}

std::vector<std::string> takeCancelledTransfers() {
    std::lock_guard lock(transferNotesMutex);
    return std::exchange(cancelledTransfers, {});
}

#else

// Windows: the tray's balloons have no progress nor buttons; the panel shows it.
void showTransferProgress(const std::string&, const std::string&, const std::string&, int, bool) {}
void hideTransferProgress(const std::string&) {}
std::vector<std::string> takeCancelledTransfers() { return {}; }

#endif

}  // namespace airlink::platform
