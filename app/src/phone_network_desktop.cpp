// Joining a phone's own Wi-Fi network (its local-only hotspot) from a computer, when the two share
// no network: platform.hpp's canJoinWifi / joinWifi / leaveWifi. The profile is AirLink's own
// ("AirLink <name>"), never joined again by itself; the next join or leaveWifi removes it, and the
// computer then goes back to its own networks. Linux: NetworkManager (nmcli); Windows: the WLAN API.

#include "platform.hpp"

#include <chrono>
#include <functional>
#include <string_view>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <wlanapi.h>
#elif defined(__linux__)
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace airlink::platform {
namespace {

constexpr const char* kProfilePrefix = "AirLink ";
using namespace std::chrono_literals;

#if defined(__linux__)

// Runs `argv`; its output (stdout and stderr) and exit status (-1: not run).
std::pair<int, std::string> run(const std::vector<std::string>& argv) {
    std::vector<std::string> copy = argv;
    std::vector<char*> args;
    for (auto& a : copy) args.push_back(a.data());
    args.push_back(nullptr);
    int out[2];
    if (pipe2(out, O_CLOEXEC) != 0) return {-1, {}};
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, out[1], 1);
    posix_spawn_file_actions_adddup2(&actions, out[1], 2);
    posix_spawn_file_actions_addclose(&actions, out[0]);
    pid_t pid = 0;
    // (LC_ALL=C: messages and fields in nmcli's own words, not the desktop's language)
    std::vector<std::string> env{"LC_ALL=C"};
    for (char** e = environ; *e; ++e)
        if (std::string_view(*e).rfind("LC_ALL=", 0) != 0) env.emplace_back(*e);
    std::vector<char*> envp;
    for (auto& e : env) envp.push_back(e.data());
    envp.push_back(nullptr);
    bool spawned = posix_spawnp(&pid, args[0], &actions, nullptr, args.data(), envp.data()) == 0;
    posix_spawn_file_actions_destroy(&actions);
    close(out[1]);
    std::string text;
    char buf[512];
    ssize_t n;
    while ((n = read(out[0], buf, sizeof buf)) > 0) text.append(buf, size_t(n));
    close(out[0]);
    if (!spawned) return {-1, {}};
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return {-1, text};
    return {WIFEXITED(status) ? WEXITSTATUS(status) : -1, text};
}

std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        if (end > at) out.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    return out;
}

// nmcli's terse fields: split on ':' not escaped as "\:".
std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> out(1);
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '\\' && i + 1 < line.size()) out.back() += line[++i];
        else if (line[i] == ':') out.emplace_back();
        else out.back() += line[i];
    }
    return out;
}

std::string wifiDevice() {
    auto [status, out] = run({"nmcli", "-t", "-f", "DEVICE,TYPE", "device"});
    if (status != 0) return {};
    for (const auto& line : lines(out)) {
        auto f = fields(line);
        if (f.size() >= 2 && f[1] == "wifi") return f[0];
    }
    return {};
}

void removeProfiles() {
    auto [status, out] = run({"nmcli", "-t", "-f", "NAME,UUID", "connection", "show"});
    if (status != 0) return;
    for (const auto& line : lines(out)) {
        auto f = fields(line);
        if (f.size() >= 2 && f[0].rfind(kProfilePrefix, 0) == 0) run({"nmcli", "connection", "delete", "uuid", f[1]});
    }
}

std::string lastLine(const std::string& text) {
    auto all = lines(text);
    std::string line = all.empty() ? std::string() : all.back();
    if (line.rfind("Error: ", 0) == 0) line = line.substr(7);
    return line;
}

#elif defined(_WIN32)

std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}

std::wstring xmlEscape(const std::wstring& s) {
    std::wstring out;
    for (wchar_t c : s) {
        switch (c) {
            case L'&': out += L"&amp;"; break;
            case L'<': out += L"&lt;"; break;
            case L'>': out += L"&gt;"; break;
            case L'"': out += L"&quot;"; break;
            case L'\'': out += L"&apos;"; break;
            default: out += c;
        }
    }
    return out;
}

std::string hexSsid(const std::string& ssid) {
    static const char* digits = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : ssid) {
        out += digits[c >> 4];
        out += digits[c & 15];
    }
    return out;
}

struct Wlan {
    HANDLE handle = nullptr;
    GUID iface{};
    bool ok = false;
    Wlan() {
        DWORD version = 0;
        if (WlanOpenHandle(2, nullptr, &version, &handle) != ERROR_SUCCESS) return;
        PWLAN_INTERFACE_INFO_LIST list = nullptr;
        if (WlanEnumInterfaces(handle, nullptr, &list) == ERROR_SUCCESS && list) {
            if (list->dwNumberOfItems > 0) {
                iface = list->InterfaceInfo[0].InterfaceGuid;
                ok = true;
            }
            WlanFreeMemory(list);
        }
    }
    ~Wlan() {
        if (handle) WlanCloseHandle(handle, nullptr);
    }
    void removeProfiles() {
        PWLAN_PROFILE_INFO_LIST profiles = nullptr;
        if (WlanGetProfileList(handle, &iface, nullptr, &profiles) != ERROR_SUCCESS || !profiles) return;
        std::wstring prefix = wide(kProfilePrefix);
        for (DWORD i = 0; i < profiles->dwNumberOfItems; ++i) {
            std::wstring name = profiles->ProfileInfo[i].strProfileName;
            if (name.rfind(prefix, 0) == 0) WlanDeleteProfile(handle, &iface, name.c_str(), nullptr);
        }
        WlanFreeMemory(profiles);
    }
};

// The adapter's IPv4 gateway ("" while it has none).
std::string gatewayOf(const GUID& iface) {
    wchar_t guid[64] = {};
    StringFromGUID2(iface, guid, 64);
    std::string name;
    for (wchar_t* c = guid; *c; ++c) name += char(*c);
    ULONG size = 16 * 1024;
    std::vector<unsigned char> buf(size);
    auto* list = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
    if (GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, nullptr, list, &size) == ERROR_BUFFER_OVERFLOW) {
        buf.resize(size);
        list = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
        if (GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, nullptr, list, &size) != NO_ERROR) return {};
    }
    for (auto* a = list; a; a = a->Next) {
        if (_stricmp(a->AdapterName, name.c_str()) != 0) continue;
        for (auto* g = a->FirstGatewayAddress; g; g = g->Next) {
            if (g->Address.lpSockaddr->sa_family != AF_INET) continue;
            char text[INET_ADDRSTRLEN] = {};
            auto* in = reinterpret_cast<sockaddr_in*>(g->Address.lpSockaddr);
            if (inet_ntop(AF_INET, &in->sin_addr, text, sizeof text) && std::string(text) != "0.0.0.0") return text;
        }
    }
    return {};
}

#endif

}  // namespace

// (the phone's side: Android only)
void startPhoneNetwork() {}
void stopPhoneNetwork() {}
PhoneNetwork phoneNetwork() { return {}; }

bool canJoinWifi() {
#if defined(__linux__)
    return !wifiDevice().empty();
#elif defined(_WIN32)
    return Wlan().ok;
#else
    return false;
#endif
}

void joinWifi(const std::string& ssid, const std::string& password,
              std::function<void(std::string gateway, std::string error)> done) {
    std::thread([ssid, password, done = std::move(done)] {
        auto finish = [&](std::string gateway, std::string error) {
            if (done) done(std::move(gateway), std::move(error));
        };
#if defined(__linux__)
        std::string device = wifiDevice();
        if (device.empty()) return finish("", "no Wi-Fi device (NetworkManager)");
        removeProfiles();
        // (a network opened a moment ago may not be in the last scan yet)
        run({"nmcli", "device", "wifi", "rescan", "ifname", device, "ssid", ssid});
        std::this_thread::sleep_for(3s);
        std::string name = kProfilePrefix + ssid;
        // (the password goes on nmcli's command line: it is the temporary network's, made up by
        // the phone for this connection, and the network has no internet)
        auto [status, out] = run({"nmcli", "--wait", "45", "device", "wifi", "connect", ssid, "password", password,
                                  "ifname", device, "name", name});
        if (status != 0) {
            removeProfiles();
            return finish("", lastLine(out));
        }
        run({"nmcli", "connection", "modify", "id", name, "connection.autoconnect", "no"});
        for (int i = 0; i < 30; ++i) {
            auto [s, gw] = run({"nmcli", "-g", "IP4.GATEWAY", "device", "show", device});
            auto all = lines(gw);
            if (s == 0 && !all.empty() && !all[0].empty()) return finish(all[0], "");
            std::this_thread::sleep_for(500ms);
        }
        finish("", "the network gave no address");
#elif defined(_WIN32)
        Wlan wlan;
        if (!wlan.ok) return finish("", "no Wi-Fi adapter");
        wlan.removeProfiles();
        WlanScan(wlan.handle, &wlan.iface, nullptr, nullptr, nullptr);
        // The network as the adapter sees it: its security (WPA2, or WPA3 only).
        bool found = false, wpa3 = false;
        for (int i = 0; i < 16 && !found; ++i) {
            std::this_thread::sleep_for(500ms);
            PWLAN_AVAILABLE_NETWORK_LIST networks = nullptr;
            if (WlanGetAvailableNetworkList(wlan.handle, &wlan.iface, 0, nullptr, &networks) != ERROR_SUCCESS || !networks) continue;
            for (DWORD n = 0; n < networks->dwNumberOfItems; ++n) {
                const auto& net = networks->Network[n];
                if (std::string(reinterpret_cast<const char*>(net.dot11Ssid.ucSSID), net.dot11Ssid.uSSIDLength) != ssid) continue;
                found = true;
                wpa3 = net.dot11DefaultAuthAlgorithm == DOT11_AUTH_ALGO_WPA3_SAE;
            }
            WlanFreeMemory(networks);
        }
        if (!found) return finish("", "network not found");
        std::wstring name = wide(kProfilePrefix + ssid);
        std::wstring xml = L"<?xml version=\"1.0\"?><WLANProfile xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\"><name>" +
                           xmlEscape(name) + L"</name><SSIDConfig><SSID><hex>" + wide(hexSsid(ssid)) +
                           L"</hex></SSID></SSIDConfig><connectionType>ESS</connectionType><connectionMode>manual</connectionMode>"
                           L"<MSM><security><authEncryption><authentication>" + std::wstring(wpa3 ? L"WPA3SAE" : L"WPA2PSK") +
                           L"</authentication><encryption>AES</encryption><useOneX>false</useOneX></authEncryption>"
                           L"<sharedKey><keyType>passPhrase</keyType><protected>false</protected><keyMaterial>" +
                           xmlEscape(wide(password)) + L"</keyMaterial></sharedKey></security></MSM></WLANProfile>";
        DWORD reason = 0;
        DWORD set = WlanSetProfile(wlan.handle, &wlan.iface, 0, xml.c_str(), nullptr, TRUE, nullptr, &reason);
        if (set != ERROR_SUCCESS) return finish("", "profile not accepted (" + std::to_string(set) + "/" + std::to_string(reason) + ")");
        WLAN_CONNECTION_PARAMETERS params{};
        params.wlanConnectionMode = wlan_connection_mode_profile;
        params.strProfile = name.c_str();
        params.dot11BssType = dot11_BSS_type_infrastructure;
        if (DWORD c = WlanConnect(wlan.handle, &wlan.iface, &params, nullptr); c != ERROR_SUCCESS) {
            wlan.removeProfiles();
            return finish("", "cannot connect (" + std::to_string(c) + ")");
        }
        for (int i = 0; i < 90; ++i) {  // (45 s: associating, then DHCP)
            std::this_thread::sleep_for(500ms);
            std::string gateway = gatewayOf(wlan.iface);
            if (!gateway.empty()) return finish(gateway, "");
        }
        wlan.removeProfiles();
        finish("", "the network gave no address (wrong password?)");
#else
        finish("", "not supported here");
#endif
    }).detach();
}

void leaveWifi() {
    std::thread([] {
#if defined(__linux__)
        removeProfiles();
#elif defined(_WIN32)
        Wlan wlan;
        if (!wlan.ok) return;
        WlanDisconnect(wlan.handle, &wlan.iface, nullptr);
        wlan.removeProfiles();
#endif
    }).detach();
}

}  // namespace airlink::platform
