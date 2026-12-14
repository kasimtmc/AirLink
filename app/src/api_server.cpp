// The desktop API for plyGround's apps (Raf): a local socket (Linux) or named pipe (Windows) of
// this user's, where each line is a JSON request and each answer or event a JSON line back. App
// answers them in its pump (platform::takeApiRequests / apiReply); see docs/desktop-api.md.

#include "platform.hpp"
#include "json.hpp"

#include <chrono>
#include <condition_variable>
#include <deque>

#include <atomic>
#include <cctype>
#include <cstdlib>
#include <algorithm>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <future>
#include <random>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <cerrno>
#include <fstream>
#include <climits>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <cstring>
#endif

namespace airlink::platform {

namespace {

std::mutex requestsMutex;
std::vector<ApiRequest> requests;
std::mutex appsMutex;
std::map<uint64_t, ApiApp> apps;  // by connection

void appIs(uint64_t connection, ApiApp app) {
    std::lock_guard lock(appsMutex);
    apps[connection] = std::move(app);
}

// plyGround's own programs on a computer, by name (a program of the user's can't be told apart
// any better: it could do as much as the user anyway).
bool plygroundProgram(std::string name) {
    for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (name.ends_with(".exe")) name.resize(name.size() - 4);
    if (name.starts_with("plyground-")) name = name.substr(10);
    return name == "sergi" || name == "gallery" || name == "raf" || name == "player";
}
std::string baseName(const std::string& path) {
    size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}
std::atomic<uint64_t> nextConnection{1};

void heard(uint64_t connection, std::string line) {
    std::lock_guard lock(requestsMutex);
    requests.push_back(ApiRequest{.connection = connection, .line = std::move(line), .closed = false});
}
void closed(uint64_t connection) {
    {
        std::lock_guard lock(appsMutex);
        apps.erase(connection);
    }
    std::lock_guard lock(requestsMutex);
    requests.push_back(ApiRequest{.connection = connection, .line = {}, .closed = true});
}

// Splits what came into lines (a request a line); the rest waits for more.
void lines(uint64_t connection, std::string& pending, const char* data, size_t size) {
    pending.append(data, size);
    size_t start = 0;
    for (size_t end; (end = pending.find('\n', start)) != std::string::npos; start = end + 1) {
        std::string line = pending.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) heard(connection, std::move(line));
    }
    pending.erase(0, start);
    if (pending.size() > (1 << 20)) pending.clear();  // (a line a megabyte long isn't a request)
}

#if defined(_WIN32)

struct Client {
    HANDLE pipe;
    std::mutex writing;
};
std::mutex clientsMutex;
std::map<uint64_t, std::shared_ptr<Client>> clients;

std::string utf8Of(const wchar_t* text) {
    int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n > 0 ? n - 1 : 0), '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), n, nullptr, nullptr);
    return out;
}

// The program at the pipe's other end.
ApiApp pipeApp(HANDLE pipe) {
    ULONG pid = 0;
    if (!GetNamedPipeClientProcessId(pipe, &pid)) return {};
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    wchar_t path[32768];
    DWORD size = 32768;
    bool ok = QueryFullProcessImageNameW(process, 0, path, &size);
    CloseHandle(process);
    if (!ok) return {};
    std::string exe = utf8Of(path), name = baseName(exe);
    return ApiApp{.id = exe, .name = name.ends_with(".exe") ? name.substr(0, name.size() - 4) : name, .plyground = plygroundProgram(name)};
}

std::wstring pipeName() {
    wchar_t name[256];
    DWORD size = 256;
    std::wstring user = GetUserNameW(name, &size) ? std::wstring(name) : L"user";
    return L"\\\\.\\pipe\\airlink-api-" + user;
}

// Reads with overlapped I/O, so that answers can be written to the same pipe meanwhile.
void readClient(uint64_t id, std::shared_ptr<Client> client) {
    OVERLAPPED o{};
    o.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::string pending;
    char buf[4096];
    while (true) {
        ResetEvent(o.hEvent);
        DWORD n = 0;
        if (!ReadFile(client->pipe, buf, sizeof buf, &n, &o)) {
            if (GetLastError() != ERROR_IO_PENDING || !GetOverlappedResult(client->pipe, &o, &n, TRUE)) break;
        }
        if (n == 0) break;
        lines(id, pending, buf, n);
    }
    CloseHandle(o.hEvent);
    {
        std::lock_guard lock(clientsMutex);
        clients.erase(id);
    }
    {
        std::lock_guard lock(client->writing);
        DisconnectNamedPipe(client->pipe);
        CloseHandle(client->pipe);
        client->pipe = INVALID_HANDLE_VALUE;
    }
    closed(id);
}

#else

struct Client {
    int fd;
    std::mutex writing;
};
std::mutex clientsMutex;
std::map<uint64_t, std::shared_ptr<Client>> clients;

std::string socketPath() {
    if (const char* own = std::getenv("AIRLINK_SOCKET"); own && *own) return std::string(own) + "-api";  // tests
    if (const char* runtime = std::getenv("XDG_RUNTIME_DIR"); runtime && *runtime) return std::string(runtime) + "/airlink-api.sock";
    return "/tmp/airlink-api-" + std::to_string(getuid()) + ".sock";
}

// The program at the socket's other end (a Flatpak's id, else its executable).
ApiApp socketApp(int fd) {
    ucred cred{};
    socklen_t len = sizeof cred;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.pid <= 0) return {};
    std::string proc = "/proc/" + std::to_string(cred.pid);
    std::ifstream info(proc + "/root/.flatpak-info");
    for (std::string line; std::getline(info, line);)
        if (line.starts_with("name=")) {
            std::string id = line.substr(5);
            return ApiApp{.id = id, .name = id.substr(id.rfind('.') + 1), .plyground = id.starts_with("com.plyg.")};
        }
    char exe[PATH_MAX];
    ssize_t n = readlink((proc + "/exe").c_str(), exe, sizeof exe - 1);
    if (n <= 0) return {};
    std::string path(exe, size_t(n)), name = baseName(path);
    return ApiApp{.id = path, .name = name, .plyground = plygroundProgram(name)};
}

void readClient(uint64_t id, std::shared_ptr<Client> client) {
    std::string pending;
    char buf[4096];
    ssize_t n;
    while ((n = read(client->fd, buf, sizeof buf)) > 0) lines(id, pending, buf, size_t(n));
    {
        std::lock_guard lock(clientsMutex);
        clients.erase(id);
    }
    {
        std::lock_guard lock(client->writing);
        close(client->fd);
        client->fd = -1;
    }
    closed(id);
}

#endif

// Callers without a connection of their own (Android's provider, apiCall): one "connection"
// each, its answers waited for by request id, its events kept until asked for.
constexpr uint64_t kVirtual = uint64_t(1) << 62;
struct Virtual {
    std::mutex mutex;
    std::condition_variable changed;
    std::map<std::string, std::string> answers;  // by the request's id (as JSON)
    std::deque<std::string> events;
};
std::mutex virtualsMutex;
std::map<uint64_t, std::shared_ptr<Virtual>> virtuals;

std::shared_ptr<Virtual> virtualOf(uint64_t connection) {
    std::lock_guard lock(virtualsMutex);
    auto& v = virtuals[connection];
    if (!v) v = std::make_shared<Virtual>();
    return v;
}

}  // namespace

ApiApp apiAppOf(uint64_t connection) {
    std::lock_guard lock(appsMutex);
    auto it = apps.find(connection);
    return it == apps.end() ? ApiApp{} : it->second;
}

std::string apiCall(const ApiApp& app, uint32_t caller, const std::string& line, int timeoutMs) {
    uint64_t connection = kVirtual | caller;
    appIs(connection, app);
    auto v = virtualOf(connection);
    json::Value request = json::Value::parse(line);
    std::string id = request["id"].isNull() ? "null" : request["id"].dump();
    auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    std::unique_lock lock(v->mutex);
    if (request["method"].str() == "events") {
        // (events since the last ask; waited for up to params.wait_ms, at most timeoutMs)
        int64_t wait = std::min<int64_t>(request["params"]["wait_ms"].i64(0), timeoutMs);
        v->changed.wait_until(lock, std::chrono::steady_clock::now() + std::chrono::milliseconds(wait), [&] { return !v->events.empty(); });
        std::string out = "[";
        for (const auto& e : v->events) out += (out.size() > 1 ? "," : "") + e;
        v->events.clear();
        return "{\"id\":" + id + ",\"result\":" + out + "]}";
    }
    v->answers.erase(id);
    lock.unlock();
    heard(connection, line);
    lock.lock();
    if (!v->changed.wait_until(lock, until, [&] { return v->answers.count(id) > 0; }))
        return "{\"id\":" + id + ",\"error\":{\"code\":\"timeout\"}}";
    std::string answer = std::move(v->answers[id]);
    v->answers.erase(id);
    return answer;
}

void serveApi() {
    static std::once_flag once;
    bool first = false;
    std::call_once(once, [&] { first = true; });
    if (!first) return;
#if defined(__ANDROID__)
    // (no socket: Android keeps apps from each other's sockets; plyGround's apps come through
    // AirLinkApi's provider, apiCall)
#elif defined(_WIN32)
    std::thread([] {
        std::wstring name = pipeName();
        bool first = true;
        while (true) {
            // This user's only (the default security), never from another computer.
            HANDLE pipe = CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                                           PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, PIPE_UNLIMITED_INSTANCES,
                                           64 * 1024, 64 * 1024, 0, nullptr);
            if (pipe == INVALID_HANDLE_VALUE) return;
            first = false;
            OVERLAPPED o{};
            o.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            bool connected = ConnectNamedPipe(pipe, &o) != 0;
            if (!connected) {
                DWORD error = GetLastError(), n = 0;
                connected = error == ERROR_PIPE_CONNECTED || (error == ERROR_IO_PENDING && GetOverlappedResult(pipe, &o, &n, TRUE));
            }
            CloseHandle(o.hEvent);
            if (!connected) {
                CloseHandle(pipe);
                continue;
            }
            uint64_t id = nextConnection++;
            appIs(id, pipeApp(pipe));
            auto client = std::make_shared<Client>();
            client->pipe = pipe;
            {
                std::lock_guard lock(clientsMutex);
                clients[id] = client;
            }
            std::thread(readClient, id, client).detach();
        }
    }).detach();
#else
    int server = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (server < 0) return;
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    std::string path = socketPath();
    if (path.size() >= sizeof(sockaddr_un{}.sun_path)) {
        close(server);
        return;
    }
    unlink(path.c_str());  // (one AirLink a user: the single-instance socket saw to that)
    std::strncpy(a.sun_path, path.c_str(), sizeof a.sun_path - 1);
    mode_t was = umask(0177);  // (made 0600, never readable by others even for a moment)
    bool bound = bind(server, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0;
    umask(was);
    if (!bound || listen(server, 8) != 0) {
        close(server);
        return;
    }
    std::thread([server] {
        while (true) {
            int fd = accept4(server, nullptr, nullptr, SOCK_CLOEXEC);
            if (fd < 0) {
                if (errno == EBADF || errno == EINVAL) return;
                continue;
            }

            uint64_t id = nextConnection++;
            appIs(id, socketApp(fd));
            auto client = std::make_shared<Client>();
            client->fd = fd;
            {
                std::lock_guard lock(clientsMutex);
                clients[id] = client;
            }
            std::thread(readClient, id, client).detach();
        }
    }).detach();
#endif
}

std::vector<ApiRequest> takeApiRequests() {
    std::lock_guard lock(requestsMutex);
    return std::exchange(requests, {});
}

void apiReply(uint64_t connection, const std::string& line) {
    if (connection & kVirtual) {
        auto v = virtualOf(connection);
        json::Value message = json::Value::parse(line);
        std::lock_guard lock(v->mutex);
        bool answer = false;
        for (const auto& [key, value] : message.members()) answer = answer || key == "id";
        if (answer) v->answers[message["id"].isNull() ? "null" : message["id"].dump()] = line;
        else {
            v->events.push_back(line);
            if (v->events.size() > 1000) v->events.pop_front();  // (an app that never asks)
        }
        v->changed.notify_all();
        return;
    }
    std::shared_ptr<Client> client;
    {
        std::lock_guard lock(clientsMutex);
        auto it = clients.find(connection);
        if (it == clients.end()) return;
        client = it->second;
    }
    std::string out = line + "\n";
    std::lock_guard lock(client->writing);
#if defined(_WIN32)
    if (client->pipe == INVALID_HANDLE_VALUE) return;
    OVERLAPPED o{};
    o.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD n = 0;
    // (a client that stops reading is let go: AirLink's window doesn't wait on it)
    if (!WriteFile(client->pipe, out.data(), DWORD(out.size()), &n, &o) && GetLastError() == ERROR_IO_PENDING &&
        WaitForSingleObject(o.hEvent, 2000) != WAIT_OBJECT_0) {
        CancelIoEx(client->pipe, &o);
        GetOverlappedResult(client->pipe, &o, &n, TRUE);
        DisconnectNamedPipe(client->pipe);
    }
    CloseHandle(o.hEvent);
#else
    if (client->fd < 0) return;
    for (size_t done = 0; done < out.size();) {
        // A line longer than the socket's buffer (files.read's 512 KiB are ~700 KB of base64) goes as the
        // client reads it; a client that reads nothing for 2 s is let go (AirLink's window doesn't wait on it).
        ssize_t n = send(client->fd, out.data() + done, out.size() - done, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            pollfd p{.fd = client->fd, .events = POLLOUT};
            if (errno == EINTR || poll(&p, 1, 2000) > 0) continue;
        }
        if (n <= 0) {
            shutdown(client->fd, SHUT_RDWR);
            break;
        }
        done += size_t(n);
    }
#endif
}

// ---- files.stream: another device's file over HTTP on 127.0.0.1 (API 5) ----
// Each address has a long random part: only the app that asked for it knows it. A player's
// requests (byte ranges too) are read from the device with files.read, the API's own method
// (asked through apiCall, as a caller of its own), a chunk ahead.
namespace {

struct Stream {
    std::string device, path, name;
    int64_t size = 0;
    int64_t usedAt = 0;
};
std::mutex streamsMutex;
std::map<std::string, Stream> streams;  // by token
int streamPort = 0;
std::atomic<uint64_t> streamAsks{1};
constexpr uint32_t kStreamCaller = 0xfffffff0u;
constexpr int64_t kChunk = 512 * 1024;

#if defined(_WIN32)
using Sock = SOCKET;
constexpr Sock kNoSock = INVALID_SOCKET;
void closeSock(Sock s) { closesocket(s); }
constexpr int kSendFlags = 0;
#else
using Sock = int;
constexpr Sock kNoSock = -1;
void closeSock(Sock s) { close(s); }
constexpr int kSendFlags = MSG_NOSIGNAL;
#endif

int64_t steadyNow() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::vector<uint8_t> unbase64(const std::string& in) {
    static int8_t map[256];
    static std::once_flag once;
    std::call_once(once, [] {
        std::fill(std::begin(map), std::end(map), int8_t(-1));
        const char* chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i) map[uint8_t(chars[i])] = int8_t(i);
    });
    std::vector<uint8_t> out;
    out.reserve(in.size() * 3 / 4);
    uint32_t acc = 0;
    int bits = 0;
    for (char c : in) {
        int8_t v = map[uint8_t(c)];
        if (v < 0) continue;
        acc = acc << 6 | uint32_t(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(uint8_t(acc >> bits));
        }
    }
    return out;
}

std::string mimeOf(const std::string& name) {
    auto dot = name.rfind('.');
    std::string ext = dot == std::string::npos ? std::string() : name.substr(dot + 1);
    for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    static const std::map<std::string, std::string> types = {
        {"mp3", "audio/mpeg"}, {"flac", "audio/flac"}, {"ogg", "audio/ogg"}, {"oga", "audio/ogg"}, {"opus", "audio/ogg"},
        {"m4a", "audio/mp4"}, {"aac", "audio/aac"}, {"wav", "audio/wav"}, {"wma", "audio/x-ms-wma"},
        {"mp4", "video/mp4"}, {"m4v", "video/mp4"}, {"mkv", "video/x-matroska"}, {"webm", "video/webm"}, {"mov", "video/quicktime"},
        {"avi", "video/x-msvideo"}, {"3gp", "video/3gpp"}, {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"png", "image/png"},
        {"gif", "image/gif"}, {"webp", "image/webp"}, {"heic", "image/heic"}, {"pdf", "application/pdf"}, {"txt", "text/plain; charset=utf-8"}};
    auto it = types.find(ext);
    return it == types.end() ? "application/octet-stream" : it->second;
}

// `length` bytes of the file at `offset` (fewer at its end); false if the device can't give them.
bool readChunk(const Stream& s, int64_t offset, int64_t length, std::vector<uint8_t>& out) {
    std::string line = "{\"id\":\"s" + std::to_string(streamAsks++) + "\",\"method\":\"files.read\",\"params\":{\"device\":" +
                       json::quote(s.device) + ",\"path\":" + json::quote(s.path) + ",\"offset\":" + std::to_string(offset) +
                       ",\"length\":" + std::to_string(length) + "}}";
    static const ApiApp self{.id = "airlink", .name = "AirLink", .plyground = true};
    json::Value answer = json::Value::parse(apiCall(self, kStreamCaller, line, 30000));
    if (!answer["error"].isNull()) return false;
    out = unbase64(answer["result"]["data"].str());
    return true;
}

bool sendAll(Sock s, const char* data, size_t size) {
    while (size > 0) {
        auto n = send(s, data, int(std::min<size_t>(size, 1 << 20)), kSendFlags);
        if (n <= 0) return false;
        data += n;
        size -= size_t(n);
    }
    return true;
}

void serveStream(Sock s) {
    std::string request;
    char buf[4096];
    while (request.find("\r\n\r\n") == std::string::npos && request.size() < 16384) {
        auto n = recv(s, buf, sizeof buf, 0);
        if (n <= 0) return closeSock(s);
        request.append(buf, size_t(n));
    }
    auto reply = [&](const std::string& status, const std::string& headers = {}) {
        std::string out = "HTTP/1.1 " + status + "\r\nConnection: close\r\n" + headers + "\r\n";
        sendAll(s, out.data(), out.size());
    };
    std::string first = request.substr(0, request.find("\r\n"));
    bool head = first.starts_with("HEAD ");
    if (!head && !first.starts_with("GET ")) return reply("405 Method Not Allowed", "Content-Length: 0\r\n"), closeSock(s);
    size_t from = first.find(' ') + 2, to = first.find(' ', from);
    std::string target = first.substr(from, to == std::string::npos ? std::string::npos : to - from);
    std::string token = target.substr(0, target.find('/'));
    Stream stream;
    {
        std::lock_guard lock(streamsMutex);
        auto it = streams.find(token);
        if (it == streams.end()) return reply("404 Not Found", "Content-Length: 0\r\n"), closeSock(s);
        it->second.usedAt = steadyNow();
        stream = it->second;
    }
    int64_t start = 0, end = stream.size - 1;
    bool ranged = false;
    std::string lower = request;
    for (char& c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (size_t r = lower.find("\r\nrange:"); r != std::string::npos) {
        std::string value = lower.substr(r + 8, lower.find("\r\n", r + 8) - r - 8);
        size_t eq = value.find("bytes=");
        if (eq != std::string::npos) {
            std::string spec = value.substr(eq + 6);
            spec = spec.substr(0, spec.find(','));
            size_t dash = spec.find('-');
            std::string a = dash == std::string::npos ? spec : spec.substr(0, dash), b = dash == std::string::npos ? "" : spec.substr(dash + 1);
            auto trim = [](std::string& t) {
                while (!t.empty() && t.front() == ' ') t.erase(0, 1);
                while (!t.empty() && t.back() == ' ') t.pop_back();
            };
            trim(a), trim(b);
            if (a.empty() && !b.empty()) start = std::max<int64_t>(0, stream.size - std::atoll(b.c_str()));
            else {
                start = std::atoll(a.c_str());
                if (!b.empty()) end = std::min<int64_t>(end, std::atoll(b.c_str()));
            }
            ranged = true;
        }
    }
    if (stream.size > 0 && (start >= stream.size || start > end))
        return reply("416 Range Not Satisfiable", "Content-Range: bytes */" + std::to_string(stream.size) + "\r\nContent-Length: 0\r\n"), closeSock(s);
    int64_t length = stream.size > 0 ? end - start + 1 : 0;
    std::string headers = "Content-Type: " + mimeOf(stream.name) + "\r\nAccept-Ranges: bytes\r\nContent-Length: " + std::to_string(length) + "\r\n";
    if (ranged) headers += "Content-Range: bytes " + std::to_string(start) + "-" + std::to_string(end) + "/" + std::to_string(stream.size) + "\r\n";
    // (the first chunk before the headers: a device that can't give it is a 502, not a cut-off 200)
    std::vector<uint8_t> chunk;
    if (!head && length > 0 && !readChunk(stream, start, std::min(kChunk, length), chunk))
        return reply("502 Bad Gateway", "Content-Length: 0\r\n"), closeSock(s);
    reply(ranged ? "206 Partial Content" : "200 OK", headers);
    if (head || length == 0) return closeSock(s);
    int64_t at = start;
    while (true) {
        int64_t next = at + int64_t(chunk.size());
        std::future<bool> ahead;
        std::vector<uint8_t> nextChunk;
        bool more = !chunk.empty() && next <= end;
        if (more)
            ahead = std::async(std::launch::async, [&, next] { return readChunk(stream, next, std::min(kChunk, end - next + 1), nextChunk); });
        bool sent = chunk.empty() || sendAll(s, reinterpret_cast<const char*>(chunk.data()), chunk.size());
        if (!more) break;
        bool got = ahead.get();
        if (!sent || !got) break;
        at = next;
        chunk = std::move(nextChunk);
    }
    closeSock(s);
}

void listenStreams() {
#if defined(_WIN32)
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    Sock listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener == kNoSock) return;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    socklen_t len = sizeof address;
    if (bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 || listen(listener, 16) != 0 ||
        getsockname(listener, reinterpret_cast<sockaddr*>(&address), &len) != 0) {
        closeSock(listener);
        return;
    }
    streamPort = ntohs(address.sin_port);
    std::thread([listener] {
        while (true) {
            Sock client = accept(listener, nullptr, nullptr);
            if (client == kNoSock) continue;
            std::thread(serveStream, client).detach();
        }
    }).detach();
}

std::string urlPart(const std::string& text) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += char(c);
        else out += '%', out += hex[c >> 4], out += hex[c & 15];
    }
    return out;
}

}  // namespace

std::string apiStreamUrl(const std::string& device, const std::string& path, const std::string& name, int64_t size) {
    std::lock_guard lock(streamsMutex);
    if (!streamPort) listenStreams();
    if (!streamPort) return {};
    static const char* hex = "0123456789abcdef";
    std::random_device random;
    std::string token;
    for (int i = 0; i < 32; ++i) token += hex[random() % 16];
    if (streams.size() >= 512) {  // (the longest unused goes)
        auto oldest = std::min_element(streams.begin(), streams.end(), [](const auto& a, const auto& b) { return a.second.usedAt < b.second.usedAt; });
        streams.erase(oldest);
    }
    streams[token] = Stream{.device = device, .path = path, .name = name, .size = size, .usedAt = steadyNow()};
    return "http://127.0.0.1:" + std::to_string(streamPort) + "/" + token + "/" + urlPart(name);
}

}  // namespace airlink::platform
