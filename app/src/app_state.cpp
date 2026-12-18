#include "app_state.hpp"
#include "clipboard_watch.hpp"
#include "update_state.hpp"

#include <airlink.h>

#include <algorithm>
#include <charconv>
#include <atomic>
#include <chrono>
#include <cmath>
#include <ctime>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <sys/stat.h>
#include <mutex>
#include <thread>

#include "cloud_state.hpp"
#include "i18n.hpp"
#include "json.hpp"
#include "media_info.hpp"
#include "platform.hpp"

#if !defined(__ANDROID__)
namespace kompoz::platform {
std::vector<uint8_t> encodePng(int width, int height, const uint8_t* rgba);  // (Kompoz's image codec)
}
#endif

namespace airlink {

static int64_t nowMillis();

// A received file's name as it was sent: the core saves "a (1).jpg" when "a.jpg" is taken.
static std::string sentName(const std::string& name, const std::set<std::string>& wanted) {
    if (wanted.count(name)) return name;
    auto dot = name.rfind('.');
    std::string stem = dot == std::string::npos ? name : name.substr(0, dot);
    std::string ext = dot == std::string::npos ? std::string() : name.substr(dot);
    auto open = stem.rfind(" (");
    if (open != std::string::npos && stem.ends_with(")") &&
        std::all_of(stem.begin() + long(open) + 2, stem.end() - 1, [](char c) { return c >= '0' && c <= '9'; })) {
        std::string plain = stem.substr(0, open) + ext;
        if (wanted.count(plain)) return plain;
    }
    return name;
}

// ASCII letters in lower case (for sorting names as a file manager does).
static std::string lowerText(std::string text) {
    for (auto& c : text)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return text;
}

using kompoz::MutableState;
using kompoz::mutableStateOf;

namespace {

std::string takeString(char* s) {
    if (!s) return {};
    std::string out(s);
    airlink_free_string(s);
    return out;
}

std::string cleanError(std::string e) {
    if (e == "cancelled") return tr("İptal edildi");
    if (e == "cancelled by the other device") return tr("Karşı cihaz iptal etti");
    if (e.find("declined") != std::string::npos) return tr("Karşı taraf reddetti");
    if (e.find("offline") != std::string::npos) return tr("Cihaz çevrimdışı");
    if (e.find("not paired") != std::string::npos) return tr("Cihaz eşleşmemiş");
    return e;
}

std::optional<uint16_t> parseAdbPort(const std::string& text) {
    if (text.empty()) return 0;
    unsigned port = 0;
    auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), port);
    if (error != std::errc() || end != text.data() + text.size() || port == 0 || port > 65535) return std::nullopt;
    return static_cast<uint16_t>(port);
}

enum class OpKind { StartPairing, ConfirmPairing, SendFiles, SendClipboard, SendReply, ScreenStart, AdbPair, AdbTest, AdbHelper, DesktopShare, SmsWrite, Connect };

std::string base64Encode(const std::vector<uint8_t>& in) {
    static const char* chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    for (size_t i = 0; i < in.size(); i += 3) {
        uint32_t n = uint32_t(in[i]) << 16 | (i + 1 < in.size() ? uint32_t(in[i + 1]) << 8 : 0) | (i + 2 < in.size() ? in[i + 2] : 0);
        out += chars[n >> 18 & 63];
        out += chars[n >> 12 & 63];
        out += i + 1 < in.size() ? chars[n >> 6 & 63] : '=';
        out += i + 2 < in.size() ? chars[n & 63] : '=';
    }
    return out;
}

// Paths as UTF-8 text both ways (a Windows path's narrow string is the ANSI code page's).
// The API's version for plyGround's apps: Android's AirLinkApi.VERSION and the desktop API's
// "status" (4: phones among the devices, the desktop API).
constexpr int kApiVersion = 5;
constexpr uint64_t kAppPromptBit = uint64_t(1) << 60;  // (an app's access question, not the core's request)

std::filesystem::path u8path(const std::string& text) { return std::filesystem::path(std::u8string(text.begin(), text.end())); }
std::string u8str(const std::filesystem::path& path) {
    auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

// A file's kind, size and time (unix seconds); false if it can't be read.
bool statOf(const std::filesystem::path& path, bool& dir, int64_t& size, int64_t& mtime) {
#if defined(_WIN32)
    std::error_code ec;
    auto st = std::filesystem::status(path, ec);
    if (ec) return false;
    dir = std::filesystem::is_directory(st);
    size = dir ? 0 : int64_t(std::filesystem::file_size(path, ec));
    if (ec) size = 0;
    auto t = std::filesystem::last_write_time(path, ec);
    mtime = ec ? 0 : std::chrono::duration_cast<std::chrono::seconds>(std::chrono::file_clock::to_sys(t).time_since_epoch()).count();
    return true;
#else
    struct stat st {};
    if (::stat(path.c_str(), &st) != 0) return false;
    dir = S_ISDIR(st.st_mode);
    size = int64_t(st.st_size);
    mtime = int64_t(st.st_mtime);
    return true;
#endif
}

// 1: a picture, 2: a video (by its name's extension), 0: neither.
int mediaKind(const std::string& name) {
    auto dot = name.rfind('.');
    if (dot == std::string::npos) return 0;
    std::string ext = name.substr(dot + 1);
    for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    static const std::set<std::string> pictures = {"jpg", "jpeg", "png", "webp", "gif", "bmp", "heic", "heif", "avif"};
    static const std::set<std::string> videos = {"mp4", "mkv", "webm", "mov", "avi", "m4v", "3gp"};
    return pictures.count(ext) ? 1 : videos.count(ext) ? 2 : 0;
}

std::vector<uint8_t> base64(const std::string& in) {
    static const std::string chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<uint8_t> out;
    uint32_t buf = 0;
    int bits = 0;
    for (char c : in) {
        size_t v = chars.find(c);
        if (v == std::string::npos) continue;  // '=', newlines
        buf = (buf << 6) | uint32_t(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(uint8_t(buf >> bits));
        }
    }
    return out;
}

}  // namespace

struct App::Impl {
    AirlinkNode* node = nullptr;
    bool startAttempted = false;

    MutableState<bool> ready = mutableStateOf(false);
    MutableState<bool> sharingPaused = mutableStateOf(false);
    MutableState<bool> recentError = mutableStateOf(false);
    int recentErrorUntilTick = 0;
    MutableState<std::string> startError = mutableStateOf(std::string());
    MutableState<DeviceInfo> me = mutableStateOf(DeviceInfo{});
    MutableState<std::vector<Peer>> peers = mutableStateOf(std::vector<Peer>{});
    MutableState<std::vector<Transfer>> transfers = mutableStateOf(std::vector<Transfer>{});
    MutableState<std::vector<Prompt>> prompts = mutableStateOf(std::vector<Prompt>{});
    MutableState<std::optional<OutgoingPairing>> outgoing = mutableStateOf(std::optional<OutgoingPairing>{});
    MutableState<std::vector<std::string>> share = mutableStateOf(std::vector<std::string>{});
    MutableState<std::vector<PhoneNotification>> phoneNotifications = mutableStateOf(std::vector<PhoneNotification>{});
    MutableState<bool> notificationAccess = mutableStateOf(false);
    MutableState<bool> batteryRestricted = mutableStateOf(false);
    MutableState<std::vector<PhoneBattery>> phoneBatteries = mutableStateOf(std::vector<PhoneBattery>{});
    MutableState<std::vector<SmsThread>> smsThreads = mutableStateOf(std::vector<SmsThread>{});
    MutableState<std::optional<SmsThread>> smsOpen = mutableStateOf(std::optional<SmsThread>{});
    MutableState<std::vector<SmsMessage>> smsMessages = mutableStateOf(std::vector<SmsMessage>{});
    MutableState<std::string> smsError = mutableStateOf(std::string());
    MutableState<bool> smsLoading = mutableStateOf(false);
    MutableState<bool> smsAccess = mutableStateOf(false);
    MutableState<std::vector<ContactMatch>> contactResults = mutableStateOf(std::vector<ContactMatch>{});
    std::string contactQuery;  // answers to older searches are dropped
    MutableState<std::vector<ContactMatch>> phoneContacts = mutableStateOf(std::vector<ContactMatch>{});
    MutableState<bool> phoneContactsLoading = mutableStateOf(false);
    MutableState<bool> phoneContactsHasMore = mutableStateOf(false);
    MutableState<std::string> phoneContactsError = mutableStateOf(std::string());
    std::string phoneContactsQuery;
    std::string phoneContactsPeer;
    int phoneContactsOffset = 0;
    MutableState<std::optional<IncomingCall>> incomingCall = mutableStateOf(std::optional<IncomingCall>{});
    MutableState<std::vector<CallEntry>> callLog = mutableStateOf(std::vector<CallEntry>{});
    MutableState<bool> callLogLoading = mutableStateOf(false);
    MutableState<bool> callLogHasMore = mutableStateOf(false);
    int callLogOffset = 0;
    std::string callLogPeer;
    MutableState<std::string> callsError = mutableStateOf(std::string());
    MutableState<bool> callAccess = mutableStateOf(false);
    MutableState<std::optional<ActiveCall>> activeCall = mutableStateOf(std::optional<ActiveCall>{});
    bool callAudioSupported = platform::canBridgeCallAudio();
    bool mediaAudioSupported = platform::canPlayMediaAudio();
    std::string callAudioPeer;
    std::string callAudioAutoPeer;
    std::string callAudioOnAnswer;  // this call only: bridge its audio once it is answered
    bool callAudioAutoAttempted = false;
    MutableState<bool> phoneAudioAutoConnect = mutableStateOf(false);
    MutableState<bool> phoneCallAudioEnabled = mutableStateOf(false);
    std::string phoneCallAudioPeer;
    MutableState<std::string> callAudioMessage = mutableStateOf(std::string());
    int nextBluetoothRouteTick = 0;
    MutableState<std::string> screenPeer = mutableStateOf(std::string());
    MutableState<bool> mediaAudioEnabled = mutableStateOf(false);
    MutableState<std::string> mediaAudioMessage = mutableStateOf(std::string());
    MutableState<std::string> mediaAudioTarget = mutableStateOf(std::string());
    std::string mediaAudioPeer;
    std::string playerBluetoothPeer;
    std::string playerBluetoothName;
    std::string playerBluetoothReportedStatus;
    std::chrono::steady_clock::time_point playerBluetoothExpires;
    MutableState<bool> screenShareAudio = mutableStateOf(false);
    MutableState<bool> pauseScreenAudioDuringMusic = mutableStateOf(true);
    std::string desktopAudioRecipient;
    std::string screenStopPeer;
    MutableState<std::string> screenStatus = mutableStateOf(std::string());
    MutableState<kompoz::ImageBitmap> screenFrame = mutableStateOf(kompoz::ImageBitmap());
    MutableState<bool> screenControl = mutableStateOf(false);
    MutableState<std::string> desktopPeer = mutableStateOf(std::string());
    MutableState<std::string> desktopStatus = mutableStateOf(std::string());
    MutableState<kompoz::ImageBitmap> desktopFrame = mutableStateOf(kompoz::ImageBitmap());
    MutableState<std::optional<DesktopRequest>> desktopRequest = mutableStateOf(std::optional<DesktopRequest>{});
    MutableState<std::string> desktopViewer = mutableStateOf(std::string());
    MutableState<bool> flingOn = mutableStateOf(false);
    MutableState<bool> flingMedia = mutableStateOf(false);
    std::string lastComputer;  // the computer last sent to or controlled: a fling's target
    MutableState<PhoneNetworkInfo> phoneNet = mutableStateOf(PhoneNetworkInfo{});
    bool phoneNetPolling = false;
    int64_t phoneNetPolled = 0;
    MutableState<JoinNetworkInfo> joinNet = mutableStateOf(JoinNetworkInfo{});
    std::mutex joinedMutex;
    std::optional<std::pair<std::string, std::string>> joined;  // (gateway, error), from joinWifi's thread
    MutableState<bool> advancedReady = mutableStateOf(false);
    MutableState<std::string> advancedStatus = mutableStateOf(std::string());
    MutableState<std::string> advancedPort = mutableStateOf(std::string());
    MutableState<std::vector<PhoneApp>> phoneApps = mutableStateOf(std::vector<PhoneApp>{});
    MutableState<bool> phoneAppsLoading = mutableStateOf(false);
    struct Wheel {
        double x = 0, y = 0, h = 0, v = 0;
    };
    std::map<int, Wheel> wheels;  // per app session: the turns not sent yet
    Wheel screenWheel;
    bool screenWheelPending = false;
    int nextScreenWheelTick = 0;
    std::string appsListing;                          // the listing whose parts are arriving
    std::map<int, std::vector<PhoneApp>> appsParts;   // its parts so far
    MutableState<std::vector<AppWindow>> appWindows = mutableStateOf(std::vector<AppWindow>{});
    int nextSession = 1;
    // Apps a shortcut asked for (`--phone-app`), opened once the phone is online.
    std::vector<std::pair<std::string, std::string>> pendingApps;
    int64_t pendingSince = 0;
    std::map<std::string, AirlinkH264Decoder*> videoDecoders;

    kompoz::ImageBitmap decodeMedia(const std::string& stream, const uint8_t* data, size_t len) {
        if (len >= 4 && std::equal(data, data + 4, "ALH1")) {
            auto& decoder = videoDecoders[stream];
            if (!decoder) decoder = airlink_h264_decoder_new();
            uint8_t* pixels = nullptr;
            size_t bytes = 0;
            int width = 0, height = 0;
            if (decoder && airlink_h264_decode(decoder, data, len, &pixels, &bytes, &width, &height)) {
                std::vector<uint8_t> rgba(pixels, pixels + bytes);
                airlink_free_bytes(pixels, bytes);
                return kompoz::ImageBitmap::fromPixels(width, height, std::move(rgba));
            }
            return {};
        }
        return kompoz::decodeToImageBitmap(std::vector<uint8_t>(data, data + len));
    }

    void removeDecoder(const std::string& stream) {
        auto it = videoDecoders.find(stream);
        if (it == videoDecoders.end()) return;
        airlink_h264_decoder_free(it->second);
        videoDecoders.erase(it);
    }

    void updateWindow(int session, const std::function<void(AppWindow&)>& change) {
        appWindows.update([&](std::vector<AppWindow>& list) {
            for (AppWindow& w : list)
                if (w.session == session) change(w);
        });
    }

    void removeWindow(int session) {
        removeDecoder("app:" + std::to_string(session));
        appWindows.update([&](std::vector<AppWindow>& list) { std::erase_if(list, [&](const AppWindow& w) { return w.session == session; }); });
    }

    std::string adbDir() const {
        auto cfg = platform::config();
        return (cfg && !cfg->dataDir.empty() ? cfg->dataDir : std::string(".")) + "/adb";
    }
    int smsRefreshAt = -1;  // a tick to ask the open conversation again (a sent SMS is recorded late)

    std::vector<std::string> notices;
    std::vector<std::string> incomingClipboard;
    MutableState<std::vector<ClipboardItem>> clipboardHistory = mutableStateOf(std::vector<ClipboardItem>{});
    MutableState<PhoneMedia> phoneMedia = mutableStateOf(PhoneMedia{});
    MutableState<int> receivedCount = mutableStateOf(0);
    // The Files tab's list, newest first, in <data dir>/file-history.json.
    MutableState<std::vector<FileRecord>> fileHistory = mutableStateOf(std::vector<FileRecord>{});
    int64_t nextFileId = 1;
    MutableState<int> filesOnDisk = mutableStateOf(0);  // bumped as AirLink deletes one: the cards look at the disk again
    std::string fileHistoryPath() const {
        auto dir = me.peek().dataDir;
        return dir.empty() ? std::string() : dir + "/file-history.json";
    }
    void loadFileHistory() {
        std::string path = fileHistoryPath();
        if (path.empty()) return;
        std::ifstream in(std::filesystem::path(std::u8string(path.begin(), path.end())));
        if (!in) return;
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        json::Value parsed = json::Value::parse(text);
        std::vector<FileRecord> list;
        for (const auto& f : parsed.array())
            list.push_back(FileRecord{.id = nextFileId++, .peerId = f["peer_id"].str(), .peerName = f["peer_name"].str(),
                                      .path = f["path"].str(), .size = f["size"].i64(), .time = f["time"].i64(),
                                      .incoming = f["incoming"].boolean(), .displayName = f["name"].str()});
        fileHistory.set(std::move(list));
    }
    void saveFileHistory() {
        std::string path = fileHistoryPath();
        if (path.empty()) return;
        std::string out = "[";
        for (const FileRecord& f : fileHistory.peek()) {
            if (out.size() > 1) out += ",\n";
            out += "{\"peer_id\":" + json::quote(f.peerId) + ",\"peer_name\":" + json::quote(f.peerName) +
                   ",\"path\":" + json::quote(f.path) + ",\"size\":" + std::to_string(f.size) +
                   ",\"time\":" + std::to_string(f.time) + ",\"incoming\":" + (f.incoming ? "true" : "false") +
                   (f.displayName.empty() ? std::string() : ",\"name\":" + json::quote(f.displayName)) + "}";
        }
        out += "]\n";
        auto file = std::filesystem::path(std::u8string(path.begin(), path.end()));
        auto temp = file;
        temp += ".tmp";
        { std::ofstream(temp, std::ios::binary) << out; }
        std::error_code ec;
        std::filesystem::rename(temp, file, ec);
    }
    void recordFiles(const std::string& peerId, const std::vector<std::string>& paths, bool incoming) {
        if (paths.empty()) return;
        int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        std::string name = peerNameOf(peerId);
        fileHistory.update([&](std::vector<FileRecord>& list) {
            for (const std::string& p : paths) {
                std::error_code ec;
                auto fs = std::filesystem::path(std::u8string(p.begin(), p.end()));
                int64_t size = std::filesystem::is_regular_file(fs, ec) ? int64_t(std::filesystem::file_size(fs, ec)) : 0;
                FileRecord record{.id = nextFileId++, .peerId = peerId, .peerName = name, .path = p, .size = size, .time = now,
                                  .incoming = incoming};
                // A copy made for sending (Android): the original is what the list keeps; the copy goes.
                if (!incoming) {
                    auto [uri, original] = platform::takeSentOriginal(p);
                    if (!uri.empty()) record.path = uri, record.displayName = original;
                }
                list.insert(list.begin(), record);
            }
            if (list.size() > 500) list.resize(500);
        });
        saveFileHistory();
    }
    MutableState<App::PanelRequest> panelRequest = mutableStateOf(App::PanelRequest{});
    std::string lastClipboard;   // this device's clipboard as last seen or set
    std::string lastIncomingText;  // the text another device sent last (for --paste-text)
    bool lastIncomingSecret = false;
    int pasteTextAsked = 0;
    int64_t pasteTextAt = 0;  // when the shortcut last pasted (its own Ctrl+V must not ask again)
    // The files that came last (their top items, for --paste-here), and when.
    std::vector<std::string> lastReceivedTops;
    int64_t lastReceivedAt = 0;
    std::mutex pasteMutex;
    std::vector<std::string> pasteNotices;  // (under pasteMutex) from a paste's copying thread
    bool lastClipboardSensitive = false;
    MutableState<bool> passwordPrivacy = mutableStateOf(true);
    MutableState<bool> filesGrid = mutableStateOf(false);
    MutableState<bool> clipboardAutoSend = mutableStateOf(true);
    // A computer: the paired phone's files and gallery as shown, their small pictures, and the
    // files asked of it (their offer taken without asking, opened as they come when wanted).
    MutableState<PhoneDir> phoneDirState = mutableStateOf(PhoneDir{});
    // A phone as the computer's touchpad / presenter / gamepad: on the computer the phones allowed
    // this run and the one asking; on the phone the computer it drives and how it goes.
    std::vector<std::pair<std::string, std::string>> readWaiting;  // (a phone) sms.mark_read, until AirLink may write SMS
    bool smsWriteAsked = false;
    bool smsReadToldOnce = false;
    std::set<std::string> remoteAllowed;
    std::set<std::string> remoteFailed;  // (its gamepad's error said once)
    MutableState<std::optional<DesktopRequest>> remoteAsk = mutableStateOf(std::optional<DesktopRequest>());
    MutableState<std::string> remotePeerState = mutableStateOf(std::string());
    MutableState<std::string> remoteStatusState = mutableStateOf(std::string());
    MutableState<std::string> remoteGamepadErrorState = mutableStateOf(std::string());
    MutableState<int64_t> gamepadLightState = mutableStateOf(int64_t(-1));
    MutableState<GameTheme> gameThemeState = mutableStateOf(GameTheme{});
    std::string gameNow;  // (a computer) the game last told to the phones, as JSON
    MutableState<bool> gamepadMicState = mutableStateOf(false);
    MutableState<bool> gamepadDndState = mutableStateOf(false);
    MutableState<bool> gamepadArtState = mutableStateOf(true);
    MutableState<bool> micMuteLightState = mutableStateOf(false);
    std::atomic<float> micLevelNow{0.f};  // (from the microphone's thread)
    MutableState<float> micLevelState = mutableStateOf(0.f);
    bool virtualMicOn = false;  // (a computer) the DualSense's source made
    MutableState<bool> fullGamepadState = mutableStateOf(false);
    MutableState<bool> gamepadRuleCurrentState = mutableStateOf(true);
    MutableState<std::string> gamepadRuleState = mutableStateOf(std::string());
    std::atomic<int> gamepadRuleDone{0};  // (from the installer's thread) 1 went, 2 didn't
    MutableState<std::map<int64_t, kompoz::ImageBitmap>> smsPictures = mutableStateOf(std::map<int64_t, kompoz::ImageBitmap>{});
    std::set<int64_t> smsPicturesAsked;
    MutableState<std::map<std::string, kompoz::ImageBitmap>> phoneThumbs = mutableStateOf(std::map<std::string, kompoz::ImageBitmap>{});
    std::set<std::string> phoneThumbsAsked;
    MutableState<std::vector<GalleryItem>> gallery = mutableStateOf(std::vector<GalleryItem>{});
    MutableState<int> galleryTotalState = mutableStateOf(-1);
    MutableState<bool> galleryLoadingState = mutableStateOf(false);
    MutableState<std::string> galleryErrorState = mutableStateOf(std::string());
    MutableState<std::map<int64_t, kompoz::ImageBitmap>> galleryThumbs = mutableStateOf(std::map<int64_t, kompoz::ImageBitmap>{});
    std::set<int64_t> galleryAsked;
    struct Pull {
        std::string peerId;
        std::set<std::string> names;  // the files' (or folders') names
        bool open = false;
        std::string dest;  // a folder sync's: the folder they go to (replacing what is there)
        bool relay = false;  // a paste's from another device: dest is a folder they wait in, to go on
    };
    // A paste from one device to another: fetched to `temp`, sent to `to`'s `dir`; a cut's then
    // deleted on `from` once `to` says they are in.
    struct Relay {
        std::string from, to, dir, temp;
        std::vector<std::string> paths;
        bool cut = false, sent = false;
        bool clip = false;  // Ctrl+Alt+V's: when they are here, put on the clipboard and pasted
    };
    std::vector<Relay> relays;
    // Ctrl+Alt+C: the files copied here last, which paired devices may then get (also unshared,
    // and outside the home folder); and the files another computer copied last.
    std::set<std::string> offeredFiles;
    struct RemoteClip {
        std::string peerId;
        std::vector<std::string> paths;
        int64_t at = 0;
    };
    RemoteClip remoteClip;
    int64_t lastIncomingAt = 0;  // when lastIncomingText came
    std::mutex copiedMutex;
    std::vector<std::vector<std::string>> copied;  // (under copiedMutex) Ctrl+Alt+C's results
    MutableState<DeviceClip> deviceClipState = mutableStateOf(DeviceClip{});
    int relayCount = 0;
    std::vector<Pull> pulls;
    std::vector<std::vector<std::string>> pickedUploads;  // (under pickedMutex) for the folder shown
    // Folder syncs: the pairs, what each side had at the last sync that went through (by path in
    // the folder: local size and time, the phone's), and the sync going on (one at a time).
    MutableState<std::vector<SyncPair>> syncPairsState = mutableStateOf(std::vector<SyncPair>{});
    struct Seen {
        int64_t localSize = 0, localTime = 0, phoneSize = 0, phoneTime = 0;
    };
    std::map<std::string, std::map<std::string, Seen>> syncSeen;
    struct SyncAction {
        enum Kind { Upload, Download, DeletePhone, DeleteLocal, RenamePhone } kind = Upload;
        std::string dir;  // the folder in the pair ("" its top), for transfers
        std::vector<std::string> rels;
        std::string newName;  // RenamePhone's
    };
    struct SyncRun {
        std::string pairId, phone;
        int phase = 0;  // 0: the phone's files asked, 1: acting, 2: the phone's files asked again
        std::deque<SyncAction> queue;
        bool uploading = false;
        std::string waitDir;  // the phone folder whose files.changed ends an upload
        int64_t startedAt = 0;
        std::string problem;  // told when it ends
    };
    std::optional<SyncRun> syncRun;
    int64_t syncCheckedAt = 0;
    std::map<std::string, int64_t> syncNextTry;  // a pair's next sync: a minute on, five after a problem
    // A phone: files a computer is sending into one of its folders (`files.upload`), moved there
    // as they come.
    struct Upload {
        std::string dir;
        std::set<std::string> names;
        bool replace = false;  // (a folder sync's: the file there is replaced, nothing said)
    };
    std::map<std::string, std::vector<Upload>> uploads;
    // Offers of paired devices held a moment for their files.upload (then asked as usual).
    struct HeldOffer {
        std::string from;
        std::vector<std::string> tops;
        int64_t until = 0;
        Prompt prompt;
    };
    std::vector<HeldOffer> heldOffers;
    bool uploadExpected(const std::string& from, const std::vector<std::string>& tops) const {
        auto up = uploads.find(from);
        if (up == uploads.end() || tops.empty()) return false;
        return std::all_of(tops.begin(), tops.end(), [&](const std::string& top) {
            return std::any_of(up->second.begin(), up->second.end(), [&](const Upload& u) { return u.names.count(top) > 0; });
        });
    }
    // Held offers: taken once expected, asked once their time is up.
    void releaseHeldOffers() {
        int64_t now = nowMillis();
        for (auto it = heldOffers.begin(); it != heldOffers.end();) {
            if (uploadExpected(it->from, it->tops)) {
                if (node) airlink_respond(node, it->prompt.requestId, true);
            } else if (now >= it->until) {
                askOffer(it->prompt);
            } else {
                ++it;
                continue;
            }
            it = heldOffers.erase(it);
        }
    }
    MutableState<bool> filesAccessState = mutableStateOf(false);
    // A computer: whether paired devices may browse its home folder and its pictures and videos.
    MutableState<bool> shareFilesState = mutableStateOf(false);
    MutableState<bool> otherAppsState = mutableStateOf(false);
    MutableState<std::vector<ApiAppEntry>> apiAppsState = mutableStateOf(std::vector<ApiAppEntry>{});
    // AirLink's global shortcuts as they are now (by id; "" none), read from the system at start.
    MutableState<std::map<std::string, std::string>> shortcutsState = mutableStateOf(std::map<std::string, std::string>{});
    // Files and Gallery: the device chosen, and the one shown (the first other while it is offline).
    MutableState<std::string> filesPeerChosen = mutableStateOf(std::string());
    MutableState<std::string> filesPeerShown = mutableStateOf(std::string());
    // A computer sharing its gallery: each asker's list (made again on its first page), and the
    // small pictures made on a worker thread, sent from the tick.
    std::map<std::string, std::vector<GalleryItem>> mediaLists;
    struct ThumbTask {
        std::string peerId, kind, key, path;
        int size = 256;      // (the longest side, at most)
        bool cover = false;  // (a song's: its embedded picture)
        std::function<std::string()> make;  // (other work: the answer's body it makes)
    };
    struct ThumbWork {
        std::mutex mutex;
        std::deque<ThumbTask> todo;
        std::vector<ThumbTask> done;  // (key: the answer's body)
        bool running = false;
    };
    std::shared_ptr<ThumbWork> thumbWork = std::make_shared<ThumbWork>();
    // A computer: the phone's battery said here (low, full), and the session locked as the phone
    // goes (gone from the network for `proximityDelay` seconds).
    MutableState<bool> batteryAlerts = mutableStateOf(true);
    MutableState<bool> proximityLock = mutableStateOf(false);
    MutableState<int> proximityDelay = mutableStateOf(60);
    struct BatteryAlert {
        int low = 0;        // the last low level warned of (20, 10), 0: none since charging
        bool full = false;  // full said since it was last unplugged
    };
    std::map<std::string, BatteryAlert> batteryAlerted;
    bool proximityArmed = false;  // a phone was here since the lock (or since it was turned on)
    int64_t phoneGoneAt = 0;
    MutableState<bool> passwordPending = mutableStateOf(false);
    std::string pendingPassword;  // waiting for the user's yes (password privacy)
    std::string settingPath(const char* name) const {
        auto dir = me.peek().dataDir;
        return dir.empty() ? std::string() : dir + "/" + name;
    }
    void sendToTrusted(const std::string& text, bool sensitive) {
        for (const Peer& p : peers.peek()) {
            if (!p.paired || !p.online || !p.autoAccept || !deviceFlag(p.id, "clipboard")) continue;
            track(airlink_send_clipboard_marked(node, p.id.c_str(), text.c_str(), sensitive), OpKind::SendClipboard);
            rememberClipboard(p.id, text, false, sensitive);
        }
    }
    bool clipboardSeen = false;  // the first reading is the clipboard AirLink found, not a copy
    bool trusts(const std::string& peerId) const {
        const auto& list = peers.peek();
        return std::any_of(list.begin(), list.end(), [&](const Peer& p) { return p.id == peerId && p.paired && p.autoAccept; });
    }
    int64_t nextClipboardId = 1;
    void rememberClipboard(const std::string& peerId, const std::string& text, bool incoming, bool sensitive = false) {
        int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        clipboardHistory.update([&](std::vector<ClipboardItem>& list) {
            list.insert(list.begin(), ClipboardItem{.id = nextClipboardId++, .peerId = peerId, .text = text,
                                                    .time = now, .incoming = incoming, .sensitive = sensitive});
            if (list.size() > 100) list.resize(100);
        });
    }
    std::map<uint64_t, OpKind> ops;
    int ticks = 0;

    // Filled by the platform's file picker on any thread, applied in pump().
    std::mutex pickedMutex;
    std::vector<std::pair<std::string, std::vector<std::string>>> picked;
    std::vector<std::string> shared;  // from platform::setShareHandler, any thread
    std::vector<std::string> onlinePaired;  // for sends from any thread (under pickedMutex)

    ~Impl() {
        if (virtualMicOn) platform::virtualMicStop();
        for (auto& [_, decoder] : videoDecoders) airlink_h264_decoder_free(decoder);
        if (node) airlink_stop(node);
    }

    void start() {
        platform::startClipboardWatch();  // (Wayland: copies seen without the window's focus too)
        startAttempted = true;
        auto cfg = *platform::config();
        if (!cfg.dataDir.empty()) {
            std::ifstream saved(cfg.dataDir + "/adb/connect-port");
            std::string port;
            if (std::getline(saved, port) && parseAdbPort(port)) advancedPort.set(port);
            std::ifstream target(cfg.dataDir + "/fling-target");
            std::getline(target, lastComputer);
#if defined(__ANDROID__)
            std::ifstream audioAuto(cfg.dataDir + "/audio-auto-connect");
            bool enabled = false;
            if (audioAuto >> enabled) phoneAudioAutoConnect.set(enabled);
            std::ifstream pauseAudio(cfg.dataDir + "/pause-screen-audio-during-music");
            if (pauseAudio >> enabled) pauseScreenAudioDuringMusic.set(enabled);
            platform::setPauseScreenAudioDuringMusic(pauseScreenAudioDuringMusic.peek());
#endif
        }
        flingOn.set(platform::flingEnabled());
        flingMedia.set(platform::flingMediaAccess());
        std::string json = "{";
        auto field = [&](const char* key, const std::string& value) {
            if (value.empty()) return;
            if (json.size() > 1) json += ",";
            json += json::quote(key) + ":" + json::quote(value);
        };
        field("data_dir", cfg.dataDir);
        field("download_dir", cfg.downloadDir);
        field("fallback_name", cfg.fallbackName);
        json += "}";
        char* err = nullptr;
        node = airlink_start(json.c_str(), &err);
        if (!node) {
            std::string message = takeString(err);
            startError.set(message);
            platform::log("core start failed: " + message);
            return;
        }
        auto info = json::Value::parse(takeString(airlink_info(node)));
        me.set(DeviceInfo{.id = info["id"].str(),
                          .name = info["name"].str(),
                          .platform = info["platform"].str(),
                          .port = int(info["port"].i64()),
                          .downloadDir = info["download_dir"].str(),
                          .dataDir = info["data_dir"].str()});
        loadLanguageSetting(settingPath("language"));
        loadFileHistory();
        loadAliases();
        loadDeviceSettings();
        loadSyncs();
        // A phone set up for advanced mode: its shell helper watches the clipboard, which Android
        // keeps from an app in the background.
        // (set up before this version: the saved port says so)
        auto adb = std::filesystem::path(cfg.dataDir) / "adb";
        if (std::filesystem::exists(adb / "ready") || std::filesystem::exists(adb / "connect-port")) platform::watchClipboardInBackground();
        Drives::get().attach(node, me.peek().downloadDir, me.peek().dataDir);
        Updates::get().attach(node, me.peek().dataDir);
        if (auto path = settingPath("clipboard-auto-send"); !path.empty()) {
            std::ifstream in(path);
            int on = 1;
            if (in >> on) clipboardAutoSend.set(on != 0);
        }
        if (auto path = settingPath("files-layout"); !path.empty()) {
            std::string saved;
            if (std::ifstream in(path); in >> saved) filesGrid.set(saved == "grid");
        }
        if (auto path = settingPath("gamepad-art"); !path.empty()) {
            int on = 1;
            if (std::ifstream in(path); in >> on) gamepadArtState.set(on != 0);
        }
        if (auto path = settingPath("gamepad-dnd"); !path.empty()) {
            int on = 0;
            if (std::ifstream in(path); in >> on) gamepadDndState.set(on != 0);
        }
        if (auto path = settingPath("relay"); !path.empty()) {
            std::error_code ec;
            std::filesystem::remove_all(u8path(path), ec);  // (pastes between devices left halfway)
        }
        loadShortcuts();
        if (auto path = settingPath("share-files"); !path.empty()) {
            int on = 0;
            if (std::ifstream in(path); in >> on) shareFilesState.set(on != 0);
        }
        if (auto path = settingPath("battery-alerts"); !path.empty()) {
            int on = 1;
            if (std::ifstream in(path); in >> on) batteryAlerts.set(on != 0);
        }
        if (auto path = settingPath("proximity-lock"); !path.empty()) {
            int on = 0, delay = 60;
            if (std::ifstream in(path); in >> on) {
                proximityLock.set(on != 0);
                if (in >> delay && delay >= 10) proximityDelay.set(delay);
            }
        }
        if (auto path = settingPath("api-other-apps"); !path.empty()) {
            int on = 0;
            if (std::ifstream in(path); in >> on) otherAppsState.set(on != 0);
        }
        loadApiApps();
        if (auto path = settingPath("password-privacy"); !path.empty()) {
            std::ifstream in(path);
            int on = 1;
            if (in >> on) passwordPrivacy.set(on != 0);
        }
        refreshPeers();
        startError.set({});
        recentError.set(false);
        ready.set(true);
        platform::nodeStarted(node);
    }

    // ---- This device's files, asked by a paired one (a phone's shared storage; a computer's
    // home folder, when its user shares it) ----
    // A path from a paired device, if it is in the shared storage (nothing of AirLink's own is reachable).
    static std::optional<std::filesystem::path> inStorage(const std::string& path) {
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::path root = fs::weakly_canonical(u8path(platform::storageRoot()), ec);
        if (root.empty()) return std::nullopt;
        fs::path full = path.empty() ? root : fs::weakly_canonical(u8path(path), ec);
        if (ec) return std::nullopt;
        fs::path rel = full.lexically_relative(root);
        if (rel.empty() || (rel.begin() != rel.end() && *rel.begin() == "..")) return std::nullopt;
        return full;
    }

    void serveFiles(const std::string& peerId, const std::string& kind, const json::Value& body) {
        namespace fs = std::filesystem;
        // (an asker's "req" comes back in the answer: how the API pairs them, API 4)
        std::string req = body["req"].isNull() ? std::string() : ",\"req\":" + body["req"].dump();
        auto answer = [&](const char* k, std::string json) {
            if (!req.empty() && json.ends_with("}")) json.insert(json.size() - 1, req);
            if (node) airlink_send_message(node, peerId.c_str(), k, json.c_str());
        };
        auto failed = [&](const std::string& path, const std::string& error) {
            answer(kind == "files.list" ? "files.listing" : "files.error",
                   "{\"path\":" + json::quote(path) + ",\"error\":" + json::quote(error) + "}");
        };
        std::error_code ec;
#if !defined(__ANDROID__)
        // What Ctrl+Alt+C copied here goes to whoever asks for it (and only that), shared or not.
        if (kind == "files.get" && !body["paths"].array().empty() &&
            std::all_of(body["paths"].array().begin(), body["paths"].array().end(), [&](const json::Value& p) { return offeredFiles.count(p.str()) > 0; })) {
            std::string list = "[";
            for (const auto& p : body["paths"].array())
                if (fs::exists(u8path(p.str()), ec)) list += (list.size() > 1 ? "," : "") + json::quote(p.str());
            if (list.size() == 1) return failed({}, "not_found");
            track(airlink_send_files(node, peerId.c_str(), (list + "]").c_str()), OpKind::SendFiles);
            return;
        }
#endif
#if defined(__ANDROID__)
        if (!platform::filesAccessGranted()) return failed(body["path"].str(), "no_permission");
#else
        if (!shareFilesState.peek()) return failed(body["path"].str(), "not_shared");
#endif
        if (kind == "files.read") {
            // A piece of a file (API 5's files.read and files.stream): at most 512 KiB, base64.
            std::string path = body["path"].str();
            auto full = inStorage(path);
            bool isDir = false;
            int64_t size = 0, mtime = 0;
            if (!full || !statOf(*full, isDir, size, mtime)) return failed(path, "not_found");
            if (isDir) return failed(path, "is_a_folder");
            int64_t offset = std::max<int64_t>(0, body["offset"].i64());
            int64_t length = std::clamp<int64_t>(body["length"].i64(), 0, 512 * 1024);
            std::vector<uint8_t> bytes;
            if (length > 0 && offset < size) {
                std::ifstream in(*full, std::ios::binary);
                in.seekg(offset);
                bytes.resize(size_t(std::min(length, size - offset)));
                in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()));
                bytes.resize(size_t(std::max<std::streamsize>(0, in.gcount())));
                if (bytes.empty()) return failed(path, "read_failed");
            }
            return answer("files.data", "{\"path\":" + json::quote(path) + ",\"offset\":" + std::to_string(offset) +
                                            ",\"size\":" + std::to_string(size) + ",\"data\":" + json::quote(base64Encode(bytes)) + "}");
        }
        if (kind == "files.list") {
            auto dir = inStorage(body["path"].str());
            if (!dir || !fs::is_directory(*dir, ec)) return failed(body["path"].str(), "not_found");
            std::string out = "{\"path\":" + json::quote(u8str(*dir)) + ",\"root\":" +
                              json::quote(u8str(fs::weakly_canonical(u8path(platform::storageRoot()), ec))) + ",\"entries\":[";
            bool first = true;
            for (const auto& d : fs::directory_iterator(*dir, fs::directory_options::skip_permission_denied, ec)) {
                bool isDir = false;
                int64_t size = 0, mtime = 0;
                if (!statOf(d.path(), isDir, size, mtime)) continue;
                out += std::string(first ? "" : ",") + "{\"name\":" + json::quote(u8str(d.path().filename())) +
                       ",\"dir\":" + (isDir ? "true" : "false") + ",\"size\":" + std::to_string(isDir ? 0 : size) +
                       ",\"mtime\":" + std::to_string(mtime) + "}";
                first = false;
            }
            answer("files.listing", out + "]}");
        } else if (kind == "files.get") {
            std::vector<std::string> paths;
            for (const auto& p : body["paths"].array())
                if (auto full = inStorage(p.str()); full && fs::exists(*full, ec)) paths.push_back(u8str(*full));
            if (paths.empty()) return failed({}, "not_found");
            std::string list = "[";
            for (const auto& p : paths) list += (list.size() > 1 ? "," : "") + json::quote(p);
            std::string asked = body["transfer_id"].str();  // (the asker's id for it, API 4)
            if (!asked.empty() && asked.size() <= 64)
                track(airlink_send_files_as(node, peerId.c_str(), (list + "]").c_str(), asked.c_str()), OpKind::SendFiles);
            else track(airlink_send_files(node, peerId.c_str(), (list + "]").c_str()), OpKind::SendFiles);
        } else if (kind == "files.delete") {
            std::string parent;
            for (const auto& p : body["paths"].array()) {
                auto full = inStorage(p.str());
                if (!full || *full == fs::weakly_canonical(u8path(platform::storageRoot()), ec)) continue;
                parent = u8str(full->parent_path());
                fs::remove_all(*full, ec);
                platform::filesReceived({u8str(*full)});  // (gone from the media store too)
                if (ec) return failed(p.str(), ec.message());
            }
            answer("files.changed", "{\"path\":" + json::quote(parent) + "}");
        } else if (kind == "files.rename" || kind == "files.mkdir") {
            std::string name = body["name"].str();
            if (name.empty() || name == "." || name == ".." || name.find_first_of("/\\") != std::string::npos) return failed(name, "bad_name");
            auto at = inStorage(body["path"].str());
            if (!at) return failed(body["path"].str(), "not_found");
            fs::path dir = kind == "files.mkdir" ? *at : at->parent_path();
            if (fs::exists(dir / u8path(name), ec)) return failed(name, "exists");
            if (kind == "files.mkdir") fs::create_directory(dir / u8path(name), ec);
            else fs::rename(*at, dir / u8path(name), ec);
            if (ec) return failed(name, ec.message());
            if (kind == "files.rename") platform::filesReceived({u8str(*at), u8str(dir / u8path(name))});
            answer("files.changed", "{\"path\":" + json::quote(u8str(dir)) + "}");
        } else if (kind == "files.copy" || kind == "files.move") {
            // A paste on this device: the paths into `dir` (a name taken gets " (2)" …).
            auto dest = inStorage(body["dir"].str());
            if (!dest || !fs::is_directory(*dest, ec)) return failed(body["dir"].str(), "not_found");
            fs::path root = fs::weakly_canonical(u8path(platform::storageRoot()), ec);
            std::set<std::string> changed{u8str(*dest)};
            for (const auto& p : body["paths"].array()) {
                auto from = inStorage(p.str());
                if (!from || *from == root || !fs::exists(*from, ec)) continue;
                fs::path inside = dest->lexically_relative(*from);
                if (!inside.empty() && *inside.begin() != "..") return failed(p.str(), "into_itself");
                fs::path to = *dest / from->filename();
                if (to == *from && kind == "files.move") continue;
                std::string stem = u8str(from->filename().stem()), ext = u8str(from->filename().extension());
                if (fs::is_directory(*from, ec)) stem = u8str(from->filename()), ext.clear();
                for (int n = 2; fs::exists(to, ec); ++n) to = *dest / u8path(stem + " (" + std::to_string(n) + ")" + ext);
                ec.clear();
                if (kind == "files.move") {
                    fs::rename(*from, to, ec);
                    if (ec) {  // (another file system: copied, then gone)
                        ec.clear();
                        fs::copy(*from, to, fs::copy_options::recursive, ec);
                        if (!ec) fs::remove_all(*from, ec);
                    }
                    changed.insert(u8str(from->parent_path()));
                } else {
                    fs::copy(*from, to, fs::copy_options::recursive, ec);
                }
                platform::filesReceived(kind == "files.move" ? std::vector{u8str(*from), u8str(to)} : std::vector{u8str(to)});
                if (ec) return failed(p.str(), ec.message());
            }
            for (const auto& d : changed) answer("files.changed", "{\"path\":" + json::quote(d) + "}");
        } else if (kind == "files.upload") {
            auto dir = inStorage(body["dir"].str());
            if (dir && body["mkdir"].boolean()) fs::create_directories(*dir, ec);
            if (!dir || !fs::is_directory(*dir, ec)) return failed(body["dir"].str(), "not_found");
            Upload u{.dir = u8str(*dir), .replace = body["replace"].boolean()};
            for (const auto& n : body["names"].array()) u.names.insert(n.str());
            uploads[peerId].push_back(std::move(u));
            releaseHeldOffers();
        } else if (kind == "files.tree") {
            // Every file under a folder (a folder sync's view of it): its path in it, size, time.
            auto dir = inStorage(body["path"].str());
            std::string tag = json::quote(body["tag"].str());
            if (!dir || !fs::is_directory(*dir, ec))
                return answer("files.tree", "{\"tag\":" + tag + ",\"error\":\"not_found\"}");
            std::string out = "{\"tag\":" + tag + ",\"path\":" + json::quote(u8str(*dir)) + ",\"files\":[";
            size_t count = 0;
            for (auto it = fs::recursive_directory_iterator(*dir, fs::directory_options::skip_permission_denied, ec);
                 it != fs::recursive_directory_iterator(); it.increment(ec)) {
                if (ec) break;
                bool isDir = false;
                int64_t size = 0, mtime = 0;
                if (!statOf(it->path(), isDir, size, mtime) || isDir) continue;
                if (++count > 8000) return answer("files.tree", "{\"tag\":" + tag + ",\"error\":\"too_many\"}");
                out += std::string(count > 1 ? "," : "") + "{\"rel\":" + json::quote(u8str(it->path().lexically_relative(*dir).generic_u8string())) +
                       ",\"size\":" + std::to_string(size) + ",\"mtime\":" + std::to_string(mtime) + "}";
            }
            answer("files.tree", out + "]}");
        }
    }

#if !defined(__ANDROID__)
    // A small picture of a picture file (PNG, base64), made on a worker thread: answered from the tick.
    void queueThumb(const std::string& peerId, const char* kind, const std::string& key, const std::string& path, int size = 256,
                    bool cover = false) {
        queueWork(ThumbTask{.peerId = peerId, .kind = kind, .key = key, .path = path, .size = size, .cover = cover});
    }
    void queueWork(ThumbTask next) {
        auto work = thumbWork;
        std::lock_guard lock(work->mutex);
        if (work->todo.size() > 400) return;
        work->todo.push_back(std::move(next));
        if (work->running) return;
        work->running = true;
        std::thread([work] {
            for (;;) {
                ThumbTask task;
                {
                    std::lock_guard lock(work->mutex);
                    if (work->todo.empty()) {
                        work->running = false;
                        return;
                    }
                    task = std::move(work->todo.front());
                    work->todo.pop_front();
                }
                if (task.make) {
                    std::string made = task.make();
                    std::lock_guard lock(work->mutex);
                    task.key = std::move(made);
                    work->done.push_back(std::move(task));
                    continue;
                }
                std::string png = makeThumb(task.path, task.size, task.cover);
                std::lock_guard lock(work->mutex);
                task.key = "{" + task.key + ",\"jpeg\":" + json::quote(png) + "}";
                work->done.push_back(std::move(task));
            }
        }).detach();
    }

    // This computer's music (its music folder) for API 5's media.list: by artist, album and track.
    struct Song {
        int64_t id = 0, size = 0, date = 0;
        std::string name, path;
        media::AudioTags tags;
    };
    struct Songs {
        std::mutex mutex;
        std::map<std::string, std::vector<Song>> lists;  // by asking device
        std::map<std::string, std::pair<int64_t, media::AudioTags>> tags;  // by path: (mtime, tags)
    };
    std::shared_ptr<Songs> songs = std::make_shared<Songs>();

    static std::vector<Song> scanSongs(Songs& cache) {
        namespace fs = std::filesystem;
        std::vector<Song> out;
        for (const auto& folder : platform::mediaFolders(true)) {
            std::error_code ec;
            for (auto it = fs::recursive_directory_iterator(u8path(folder), fs::directory_options::skip_permission_denied, ec);
                 !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
                std::string name = u8str(it->path().filename());
                std::error_code ec2;
                if (name.starts_with(".")) {
                    if (it->is_directory(ec2)) it.disable_recursion_pending();
                    continue;
                }
                bool isDir = false;
                int64_t size = 0, mtime = 0;
                if (!media::isAudio(name) || !statOf(it->path(), isDir, size, mtime) || isDir) continue;
                Song song{.id = int64_t(std::hash<std::string>{}(u8str(it->path())) & 0x3fffffffffffffULL), .size = size, .date = mtime * 1000,
                          .name = name, .path = u8str(it->path())};
                {
                    std::lock_guard lock(cache.mutex);
                    if (auto c = cache.tags.find(song.path); c != cache.tags.end() && c->second.first == mtime) song.tags = c->second.second;
                    else mtime = -mtime - 1;  // (to read)
                }
                if (mtime < 0) {
                    media::readAudio(song.path, song.tags);
                    std::lock_guard lock(cache.mutex);
                    cache.tags[song.path] = {-(mtime + 1), song.tags};
                }
                if (song.tags.title.empty()) song.tags.title = u8str(it->path().stem());
                out.push_back(std::move(song));
                if (out.size() >= 50000) break;
            }
        }
        auto key = [](const Song& s) { return std::tuple(lowerText(s.tags.artist), lowerText(s.tags.album), s.tags.track, lowerText(s.tags.title)); };
        std::sort(out.begin(), out.end(), [&](const Song& a, const Song& b) { return key(a) < key(b); });
        return out;
    }

    // API 5's media.list and media.thumb (answered as media.page and media.picture; an error as files.error).
    void serveMediaApi(const std::string& peerId, const std::string& kind, const json::Value& body, const std::string& req) {
        auto answer = [&](const char* k, std::string json) {
            json.insert(json.size() - 1, req);
            if (node) airlink_send_message(node, peerId.c_str(), k, json.c_str());
        };
        bool audio = body["kind"].str() == "audio";
        if (kind == "media.thumb") {
            int64_t id = body["id"].i64();
            int size = int(std::clamp<int64_t>(body["size"].i64(256), 32, 1024));
            std::string key = "\"id\":" + std::to_string(id) + req;
            if (audio) {
                std::string path;
                {
                    std::lock_guard lock(songs->mutex);
                    for (const Song& s : songs->lists[peerId])
                        if (s.id == id) path = s.path;
                }
                if (!path.empty()) return queueThumb(peerId, "media.picture", key, path, size, true);
            } else {
                for (const GalleryItem& g : mediaLists[peerId])
                    if (g.id == id && !g.video) return queueThumb(peerId, "media.picture", key, g.path, size);
            }
            return answer("files.error", "{\"path\":\"\",\"error\":\"no_thumb\"}");
        }
        int64_t offset = std::max<int64_t>(0, body["offset"].i64());
        if (audio) {  // (on the worker: a first look reads every song's tags)
            ThumbTask task{.peerId = peerId, .kind = "media.page"};
            task.make = [cache = songs, peerId, offset, req] {
                std::vector<Song> list;
                {
                    std::lock_guard lock(cache->mutex);
                    if (offset > 0) list = cache->lists[peerId];
                }
                if (offset == 0 || list.empty()) {
                    list = scanSongs(*cache);
                    std::lock_guard lock(cache->mutex);
                    cache->lists[peerId] = list;
                }
                std::string out = "{\"offset\":" + std::to_string(offset) + ",\"total\":" + std::to_string(list.size()) + ",\"items\":[";
                for (size_t i = size_t(offset); i < list.size() && i < size_t(offset) + 120; ++i) {
                    const Song& s = list[i];
                    out += std::string(i > size_t(offset) ? "," : "") + "{\"id\":" + std::to_string(s.id) + ",\"name\":" + json::quote(s.name) +
                           ",\"path\":" + json::quote(s.path) + ",\"size\":" + std::to_string(s.size) + ",\"date\":" + std::to_string(s.date) +
                           ",\"title\":" + json::quote(s.tags.title) + ",\"artist\":" + json::quote(s.tags.artist) +
                           ",\"album\":" + json::quote(s.tags.album) + ",\"track\":" + std::to_string(s.tags.track) +
                           ",\"duration\":" + std::to_string(s.tags.durationMs) + "}";
                }
                return out + "]" + req + "}";
            };
            return queueWork(std::move(task));
        }
        auto& list = mediaLists[peerId];
        if (offset == 0 || list.empty()) list = scanMedia();
        std::string out = "{\"offset\":" + std::to_string(offset) + ",\"total\":" + std::to_string(list.size()) + ",\"items\":[";
        for (size_t i = size_t(offset); i < list.size() && i < size_t(offset) + 120; ++i) {
            const GalleryItem& g = list[i];
            int width = 0, height = 0;
            if (!g.video) media::imageSize(g.path, width, height);
            out += std::string(i > size_t(offset) ? "," : "") + "{\"id\":" + std::to_string(g.id) + ",\"name\":" + json::quote(g.name) +
                   ",\"path\":" + json::quote(g.path) + ",\"album\":" + json::quote(g.album) + ",\"size\":" + std::to_string(g.size) +
                   ",\"date\":" + std::to_string(g.date) + ",\"video\":" + (g.video ? "true" : "false") + ",\"width\":" +
                   std::to_string(width) + ",\"height\":" + std::to_string(height) + ",\"duration\":0}";
        }
        answer("media.page", out + "]}");
    }

    // This computer's gallery (its pictures and videos folders), and small pictures of it and of
    // its files, for a paired device.
    void serveMedia(const std::string& peerId, const std::string& kind, const json::Value& body) {
        auto answer = [&](const char* k, const std::string& json) {
            if (node) airlink_send_message(node, peerId.c_str(), k, json.c_str());
        };
        std::string req = body["req"].isNull() ? std::string() : ",\"req\":" + body["req"].dump();
        if (!shareFilesState.peek()) {
            if (kind == "gallery.list") answer("gallery.page", "{\"offset\":0,\"error\":\"not_shared\"}");
            if (!req.empty()) answer("files.error", "{\"path\":\"\",\"error\":\"not_shared\"" + req + "}");
            return;
        }
        if (kind == "media.list" || kind == "media.thumb") return serveMediaApi(peerId, kind, body, req);
        if (kind == "files.thumb_request") {
            std::string path = body["path"].str();
            if (auto full = inStorage(path); full && mediaKind(u8str(full->filename())) == 1)
                queueThumb(peerId, "files.thumb", "\"path\":" + json::quote(path), u8str(*full));
            return;
        }
        auto& list = mediaLists[peerId];
        if (kind == "gallery.thumb_request") {
            int64_t id = body["id"].i64();
            for (const GalleryItem& g : list)
                if (g.id == id && !g.video) queueThumb(peerId, "gallery.thumb", "\"id\":" + std::to_string(id), g.path);
            return;
        }
        int64_t offset = std::max<int64_t>(0, body["offset"].i64());
        if (offset == 0 || list.empty()) list = scanMedia();
        std::string out = "{\"offset\":" + std::to_string(offset) + ",\"total\":" + std::to_string(list.size()) + ",\"items\":[";
        for (size_t i = size_t(offset); i < list.size() && i < size_t(offset) + 120; ++i) {
            const GalleryItem& g = list[i];
            out += std::string(i > size_t(offset) ? "," : "") + "{\"id\":" + std::to_string(g.id) + ",\"name\":" + json::quote(g.name) +
                   ",\"path\":" + json::quote(g.path) + ",\"album\":" + json::quote(g.album) + ",\"size\":" + std::to_string(g.size) +
                   ",\"date\":" + std::to_string(g.date) + ",\"duration\":0,\"video\":" + (g.video ? "true" : "false") + "}";
        }
        answer("gallery.page", out + "]}");
    }

    static std::vector<GalleryItem> scanMedia() {
        namespace fs = std::filesystem;
        std::vector<GalleryItem> out;
        std::set<std::string> seen;
        for (const auto& folder : platform::mediaFolders()) {
            std::error_code ec;
            for (auto it = fs::recursive_directory_iterator(u8path(folder), fs::directory_options::skip_permission_denied, ec);
                 !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
                std::string name = u8str(it->path().filename());
                std::error_code ec2;
                if (name.starts_with(".")) {
                    if (it->is_directory(ec2)) it.disable_recursion_pending();
                    continue;
                }
                int media = mediaKind(name);
                bool isDir = false;
                int64_t size = 0, mtime = 0;
                if (!media || !statOf(it->path(), isDir, size, mtime) || isDir) continue;
                std::string path = u8str(it->path());
                if (!seen.insert(path).second) continue;
                out.push_back(GalleryItem{.id = int64_t(std::hash<std::string>{}(path) & 0x3fffffffffffffULL), .name = name, .path = path,
                                          .album = u8str(it->path().parent_path().filename()), .size = size, .date = mtime * 1000,
                                          .video = media == 2});
                if (out.size() >= 50000) break;
            }
        }
        std::sort(out.begin(), out.end(), [](const GalleryItem& a, const GalleryItem& b) { return a.date > b.date; });
        return out;
    }

    static std::string makeThumb(const std::string& path, int side = 256, bool cover = false) {
        std::vector<uint8_t> bytes;
        if (cover) {
            media::AudioTags tags;
            if (!media::readAudio(path, tags, &bytes) || bytes.empty()) return {};
        } else {
            std::ifstream in(u8path(path), std::ios::binary | std::ios::ate);
            if (!in) return {};
            auto size = int64_t(in.tellg());
            if (size <= 0 || size > 80'000'000) return {};
            bytes.assign(size_t(size), 0);
            in.seekg(0);
            if (!in.read(reinterpret_cast<char*>(bytes.data()), size)) return {};
        }
        auto image = kompoz::decodeToImageBitmap(bytes);
        if (image.empty()) return {};
        int sample = 1;
        while (std::max(image.width(), image.height()) / (sample * 2) >= side) sample *= 2;
        if (sample > 1) image = kompoz::scaleDown(image, sample);
        const uint8_t* rgba = image.pixels();
        if (!rgba) return {};
        return base64Encode(kompoz::platform::encodePng(image.width(), image.height(), rgba));
    }
#endif

    // Received files a computer said were for one of this phone's folders: moved there (a name
    // taken gets " (2)" …, or is replaced for a folder sync). The paths as they are now; `quiet`:
    // all of them were a sync's (nothing to tell the user).
    std::vector<std::string> placeUpload(const std::string& peerId, std::vector<std::string> files, bool& quiet) {
        namespace fs = std::filesystem;
        quiet = false;
        auto it = uploads.find(peerId);
        if (it == uploads.end()) return files;
        std::error_code ec;
        fs::path base = u8path(me.peek().downloadDir);
        std::set<std::string> changed;
        // What came, by the item sent (a file, or a folder whose files these are): the upload it
        // was for and the name it has there.
        struct Placed {
            std::vector<Upload>::iterator up;
            std::string name;
        };
        std::map<std::string, Placed> tops;
        size_t synced = 0;
        for (auto& f : files) {
            fs::path from = u8path(f);
            fs::path rel = from.lexically_relative(base);
            if (rel.empty() || *rel.begin() == "..") rel = from.filename();
            bool single = std::distance(rel.begin(), rel.end()) == 1;
            std::string top = u8str(*rel.begin());
            auto up = std::find_if(it->second.begin(), it->second.end(), [&](const Upload& u) {
                return u.names.count(single ? sentName(top, u.names) : top) > 0;
            });
            if (up == it->second.end()) continue;
            if (single) top = sentName(top, up->names);
            auto placed = tops.find(top);
            if (placed == tops.end()) {
                std::string name = top;
                if (up->replace) {
                    fs::remove_all(u8path(up->dir) / u8path(name), ec);
                    ec.clear();
                } else {
                    bool folder = !single;
                    std::string stem = folder ? name : u8str(u8path(name).stem()), ext = folder ? "" : u8str(u8path(name).extension());
                    for (int n = 2; fs::exists(u8path(up->dir) / u8path(name), ec); ++n) name = stem + " (" + std::to_string(n) + ")" + ext;
                }
                placed = tops.emplace(top, Placed{up, name}).first;
            }
            fs::path to = u8path(up->dir) / u8path(placed->second.name);
            for (auto part = std::next(rel.begin()); part != rel.end(); ++part) to /= *part;
            fs::create_directories(to.parent_path(), ec);
            ec.clear();
            fs::rename(from, to, ec);
            if (ec) {  // (another file system: copied)
                ec.clear();
                fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
                if (!ec) fs::remove_all(from, ec);
            }
            // (a folder's emptied folders in the download folder go)
            for (fs::path dir = from.parent_path(); !single && dir != base && dir.has_relative_path(); dir = dir.parent_path()) {
                fs::path inside = dir.lexically_relative(base);
                if (inside.empty() || *inside.begin() == ".." || !fs::remove(dir, ec)) break;
            }
            ec.clear();
            if (fs::exists(to, ec)) {
                f = u8str(to);
                changed.insert(up->dir);
                if (up->replace) ++synced;
            }
        }
        // The items placed: no more expected (an upload with none left is done).
        for (auto& [top, placed] : tops) placed.up->names.erase(top);
        std::erase_if(it->second, [](const Upload& u) { return u.names.empty(); });
        for (const auto& dir : changed)
            if (node) airlink_send_message(node, peerId.c_str(), "files.changed", ("{\"path\":" + json::quote(dir) + "}").c_str());
        if (it->second.empty()) uploads.erase(it);
        quiet = synced > 0 && synced == files.size();
        return files;
    }

    // ---- A phone driving this computer ----
    void allowRemote(const std::string& peerId) {
        remoteAllowed.insert(peerId);
        airlink_remote_allow(peerId.c_str(), true);  // (its input then plays as it arrives)
        gameNow.clear();  // (told again, to this one too)
        remoteFailed.erase(peerId);
        auto available = json::Value::parse(takeString(airlink_remote_available()));
        airlink_send_message(node, peerId.c_str(), "remote.started",
                             ("{\"gamepad\":" + json::quote(available["gamepad"].str()) + "}").c_str());
    }
    // Phones gone offline: their virtual devices go too.
    void dropGoneRemotes() {
        const auto& list = peers.peek();
        for (auto it = remoteAllowed.begin(); it != remoteAllowed.end();) {
            bool online = std::any_of(list.begin(), list.end(), [&](const Peer& p) { return p.id == *it && p.online; });
            if (online) {
                ++it;
                continue;
            }
            airlink_remote_message(it->c_str(), "remote.stop", "{}");
            airlink_remote_allow(it->c_str(), false);
            it = remoteAllowed.erase(it);
        }
    }

    // ---- The phone's files (this is the computer) ----
    void askPhoneDir(const std::string& path) {
        syncFilesPeer();
        std::string phone = filesPeerShown.peek();
        phoneDirState.update([&](PhoneDir& d) {
            d.loading = !phone.empty();
            d.error = phone.empty() ? "no_phone" : "";
            if (path != d.path) {
                d.path = path;
                d.entries.clear();
            }
        });
        filesAsk("files.list", "{\"path\":" + json::quote(path) + "}");
    }

    // Files asked of the phone came: the ask is done (the first opened, when wanted; a folder
    // sync's moved to its folder). True: a sync's (nothing to tell).
    bool takePulled(const std::string& peerId, const std::vector<std::string>& files) {
        namespace fs = std::filesystem;
        fs::path base = u8path(me.peek().downloadDir);
        for (auto it = pulls.begin(); it != pulls.end(); ++it) {
            if (it->peerId != peerId) continue;
            // A file's place among what came: its path under the download folder (a folder's
            // files are in it), and the top of that as asked for (a name taken here got " (2)").
            auto placeOf = [&](const std::string& f) {
                fs::path rel = u8path(f).lexically_relative(base);
                if (rel.empty() || *rel.begin() == "..") rel = u8path(f).filename();
                std::string top = u8str(*rel.begin());
                if (std::distance(rel.begin(), rel.end()) == 1) {
                    top = sentName(top, it->names);
                    rel = u8path(top);
                }
                return std::make_pair(top, rel);
            };
            bool ours = std::any_of(files.begin(), files.end(), [&](const std::string& f) { return it->names.count(placeOf(f).first) > 0; });
            if (!ours) continue;
            bool sync = !it->dest.empty() && !it->relay;
            bool relay = it->relay;
            if (!it->dest.empty()) {
                std::error_code ec;
                for (const auto& f : files) {
                    fs::path from = u8path(f), to = u8path(it->dest) / placeOf(f).second;
                    ec.clear();
                    fs::create_directories(to.parent_path(), ec);
                    fs::rename(from, to, ec);
                    if (ec) {
                        ec.clear();
                        fs::copy(from, to, fs::copy_options::overwrite_existing, ec);
                        if (!ec) fs::remove(from, ec);
                    }
                    // (a folder's emptied folders here go)
                    for (fs::path up = from.parent_path(); up != base && up.has_relative_path() && !base.empty() &&
                                                           !up.lexically_relative(base).empty() && *up.lexically_relative(base).begin() != "..";
                         up = up.parent_path())
                        if (!fs::remove(up, ec)) break;
                }
            } else if (it->open && !files.empty()) {
                platform::openFile(files.front());
            }
            std::string temp = it->dest;
            pulls.erase(it);
            if (sync) syncStep();
            if (relay) relayFetched(temp);
            return sync || relay;
        }
        return false;
    }

    // A paste's files came from where they were: on to the folder they were pasted in.
    void relayFetched(const std::string& temp) {
        namespace fs = std::filesystem;
        for (Relay& r : relays) {
            if (r.temp != temp || r.sent) continue;
            std::vector<std::string> files;
            std::string names = "[";
            std::error_code ec;
            for (const auto& d : fs::directory_iterator(u8path(temp), ec)) {
                files.push_back(u8str(d.path()));
                names += (names.size() > 1 ? "," : "") + json::quote(u8str(d.path().filename()));
            }
            if (files.empty() || !node) return;
            if (r.clip) {  // (Ctrl+Alt+V's: on the clipboard, then pasted where the focus is)
                relays.erase(relays.begin() + (&r - relays.data()));
                notices.push_back(trf("{} öğe yapıştırılıyor…", files.size()));
                std::thread([files] {
                    if (!std::getenv("KOMPOZ_HEADLESS")) platform::setClipboardFiles(files);
                    pressCtrl("v");
                }).detach();
                return;
            }
            if (r.to.empty()) {  // (pasted in a folder of this computer's)
                std::vector<std::string> paths = r.paths;
                std::string from = r.from, dir = r.dir;
                bool cut = r.cut;
                int count = 0;
                for (const auto& f : files) count += placeInto(u8path(f), u8path(dir), true) ? 1 : 0;
                fs::remove_all(u8path(temp), ec);
                relays.erase(relays.begin() + (&r - relays.data()));
                if (cut && count > 0) {
                    std::string list = "[";
                    for (const auto& p : paths) list += (list.size() > 1 ? "," : "") + json::quote(p);
                    airlink_send_message(node, from.c_str(), "files.delete", ("{\"paths\":" + list + "]}").c_str());
                }
                notices.push_back(count > 0 ? tr("Yapıştırıldı") : tr("Yapıştırılamadı"));
                return;
            }
            r.sent = true;
            airlink_send_message(node, r.to.c_str(), "files.upload", ("{\"dir\":" + json::quote(r.dir) + ",\"names\":" + names + "]}").c_str());
            std::string list = "[";
            for (const auto& f : files) list += (list.size() > 1 ? "," : "") + json::quote(f);
            track(airlink_send_files(node, r.to.c_str(), (list + "]").c_str()), OpKind::SendFiles);
            return;
        }
    }
    // `from` (a file or folder) into `dir`, a name taken there getting " (2)" …; moved or copied.
    static bool placeInto(const std::filesystem::path& from, const std::filesystem::path& dir, bool move) {
        namespace fs = std::filesystem;
        std::error_code ec;
        std::string stem = u8str(from.filename().stem()), ext = u8str(from.filename().extension());
        if (fs::is_directory(from, ec)) stem = u8str(from.filename()), ext.clear();
        fs::path to = dir / from.filename();
        for (int n = 2; fs::exists(to, ec); ++n) to = dir / u8path(stem + " (" + std::to_string(n) + ")" + ext);
        ec.clear();
        if (move) {
            fs::rename(from, to, ec);
            if (!ec) return true;
            ec.clear();
        }
        fs::copy(from, to, fs::copy_options::recursive, ec);
        if (ec) return false;
        if (move) fs::remove_all(from, ec);
        return true;
    }
    // Files that came (saved paths): their top items under the download folder, for a paste.
    void rememberReceived(const std::vector<std::string>& files) {
        namespace fs = std::filesystem;
        fs::path base = u8path(me.peek().downloadDir);
        std::vector<std::string> tops;
        for (const auto& f : files) {
            fs::path rel = u8path(f).lexically_relative(base);
            std::string top = rel.empty() || *rel.begin() == ".." ? f : u8str(base / *rel.begin());
            if (std::find(tops.begin(), tops.end(), top) == tops.end()) tops.push_back(top);
        }
        if (tops.empty()) return;
        lastReceivedTops = std::move(tops);
        lastReceivedAt = nowMillis();
    }
    // "AirLink'ten yapıştır" in a folder of this computer's: the files copied or cut in AirLink's
    // Files (fetched from their device), or else the files that came last, whichever is newer.
    void pasteHere(const std::string& dir) {
        namespace fs = std::filesystem;
        DeviceClip clip = deviceClipState.peek();
        if (!clip.paths.empty() && clip.at >= lastReceivedAt) {
            bool online = std::any_of(peers.peek().begin(), peers.peek().end(), [&](const Peer& p) { return p.id == clip.peerId && p.online; });
            std::string data = me.peek().dataDir;
            if (!online || !node || data.empty()) {
                notices.push_back(tr("Kopyalanan dosyaların cihazı bağlı değil"));
                platform::notifyReceived("AirLink", {}, tr("Kopyalanan dosyaların cihazı bağlı değil"));
                return;
            }
            std::string list = "[";
            for (const auto& p : clip.paths) list += (list.size() > 1 ? "," : "") + json::quote(p);
            std::string temp = data + "/relay/" + std::to_string(nowMillis()) + "-" + std::to_string(++relayCount);
            Pull pull{.peerId = clip.peerId, .dest = temp, .relay = true};
            for (const auto& p : clip.paths) pull.names.insert(p.substr(p.find_last_of("/\\") + 1));
            pulls.push_back(std::move(pull));
            relays.push_back(Relay{.from = clip.peerId, .to = "", .dir = dir, .temp = temp, .paths = clip.paths, .cut = clip.cut});
            airlink_send_message(node, clip.peerId.c_str(), "files.get", (("{\"paths\":" + list) + "]}").c_str());
            notices.push_back(trf("{} öğe yapıştırılıyor…", clip.paths.size()));
            if (clip.cut) deviceClipState.set(DeviceClip{});
            return;
        }
        std::vector<std::string> tops;
        std::error_code ec;
        for (const auto& t : lastReceivedTops)
            if (fs::exists(u8path(t), ec)) tops.push_back(t);
        if (tops.empty()) {
            notices.push_back(tr("Yapıştırılacak bir şey yok"));
            platform::notifyReceived("AirLink", {}, tr("Yapıştırılacak bir şey yok: AirLink'te dosya kopyalayın ya da bir dosya alın"));
            return;
        }
        // (copied apart: a large file mustn't hold the window)
        std::thread([this, tops, dir] {
            int count = 0;
            for (const auto& t : tops) count += placeInto(u8path(t), u8path(dir), false) ? 1 : 0;
            std::lock_guard lock(pasteMutex);
            pasteNotices.push_back(count > 0 ? trf("{} öğe yapıştırıldı", count) : tr("Yapıştırılamadı"));
        }).detach();
    }

    // AirLink's global shortcuts: given to the system at start where AirLink keeps them (Windows:
    // the keys chosen, else the default), else read from where the system keeps them (Plasma).
    void loadShortcuts() {
        std::string backend = platform::shortcutBackend();
        if (backend.empty()) return;
        std::map<std::string, std::string> now;
        for (const auto& [id, fallback] : shortcutDefaults()) {
            if (backend == "app") {
                std::string keys = fallback;
                if (std::ifstream in(settingPath(("shortcut-" + id).c_str())); in) std::getline(in, keys);
                platform::setShortcutKeys(id, keys);
            } else if (auto marker = settingPath(("shortcut-given-" + id).c_str()); !marker.empty() && !std::filesystem::exists(marker)) {
                // Plasma keeps them; given once (the default, unless it has keys for it already),
                // then left to the user.
                std::string keys = platform::shortcutKeys(id);
                if (platform::setShortcutKeys(id, keys.empty() ? fallback : keys).empty()) std::ofstream(marker) << 1;
            }
            now[id] = platform::shortcutKeys(id);
        }
        shortcutsState.set(now);
    }
    static std::vector<std::pair<std::string, std::string>> shortcutDefaults() {
        return {{"paste-text", "Ctrl+Alt+V"}, {"copy-files", "Ctrl+Alt+C"}};
    }

    // Ctrl and a key pressed where the focus is (a virtual keyboard's), once the shortcut's own
    // keys are let go. On a thread of its own: it waits.
    static void pressCtrl(const char* key) {
        if (std::getenv("KOMPOZ_HEADLESS")) return;  // (a scripted run's: no keys pressed on the desktop)
        // (the virtual keyboard: made at the first press, then kept; a moment for the system to take it in)
        if (char* e = airlink_remote_message("airlink-paste", "remote.key", "{\"key\":\"\",\"down\":false}")) airlink_free_string(e);
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        platform::waitKeysReleased();
        std::string body = std::string("{\"key\":\"") + key + "\",\"modifiers\":[\"Control\"]}";
        if (char* e = airlink_remote_message("airlink-paste", "remote.key", body.c_str())) airlink_free_string(e);
    }

    // Ctrl+Alt+C: the file manager's selection copied (its Ctrl+C), then told to paired computers.
    void copySelectedFiles() {
        std::thread([this] {
            uint64_t before = platform::clipboardSerial();
            pressCtrl("c");
            std::vector<std::string> files;
            for (int i = 0; i < 40; ++i) {  // (up to 2 s for the file manager's copy)
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                if (platform::clipboardSerial() != before) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                    files = platform::clipboardFiles();
                    break;
                }
            }
            std::lock_guard lock(copiedMutex);
            copied.push_back(std::move(files));
        }).detach();
    }
    void announceCopied(const std::vector<std::string>& files) {
        if (files.empty()) {
            notices.push_back(tr("Kopyalanacak dosya yok: dosya yöneticisinde dosyaları seçip yeniden deneyin"));
            platform::notifyReceived("AirLink", {}, tr("Kopyalanacak dosya yok: dosya yöneticisinde dosyaları seçip yeniden deneyin"));
            return;
        }
        offeredFiles = std::set<std::string>(files.begin(), files.end());
        std::string list = "[";
        for (const auto& f : files) list += (list.size() > 1 ? "," : "") + json::quote(f);
        std::string body = "{\"paths\":" + list + "]}";
        int told = 0;
        for (const Peer& p : peers.peek())
            if (p.paired && p.online && p.platform != "android" && node) {
                airlink_send_message(node, p.id.c_str(), "files.clip", body.c_str());
                ++told;
            }
        auto keys = shortcutsState.peek().find("paste-text");
        std::string paste = keys == shortcutsState.peek().end() || keys->second.empty() ? std::string("Ctrl+Alt+V") : keys->second;
        std::string text = told ? trf("{} öğe kopyalandı: başka bir bilgisayarda {} ile yapıştırın", files.size(), paste)
                                : tr("Kopyalandı, ama bağlı başka bir bilgisayar yok");
        notices.push_back(text);
        platform::notifyReceived("AirLink", {}, text);
    }
    // Ctrl+Alt+V with another computer's copy the newest: its files fetched, then pasted.
    bool pasteRemoteClip() {
        if (remoteClip.paths.empty() || remoteClip.at < lastIncomingAt || !node) return false;
        bool online = std::any_of(peers.peek().begin(), peers.peek().end(), [&](const Peer& p) { return p.id == remoteClip.peerId && p.online; });
        std::string data = me.peek().dataDir;
        if (!online || data.empty()) {
            notices.push_back(tr("Kopyalanan dosyaların cihazı bağlı değil"));
            platform::notifyReceived("AirLink", {}, tr("Kopyalanan dosyaların cihazı bağlı değil"));
            return true;
        }
        {  // (the ones pasted before stay while a clipboard may hold them: a day)
            namespace fs = std::filesystem;
            std::error_code ec;
            auto old = fs::file_time_type::clock::now() - std::chrono::hours(24);
            for (const auto& d : fs::directory_iterator(u8path(data + "/relay"), ec))
                if (d.last_write_time(ec) < old && !ec) fs::remove_all(d.path(), ec);
        }
        std::string list = "[";
        for (const auto& p : remoteClip.paths) list += (list.size() > 1 ? "," : "") + json::quote(p);
        std::string temp = data + "/relay/" + std::to_string(nowMillis()) + "-" + std::to_string(++relayCount);
        Pull pull{.peerId = remoteClip.peerId, .dest = temp, .relay = true};
        for (const auto& p : remoteClip.paths) pull.names.insert(p.substr(p.find_last_of("/\\") + 1));
        pulls.push_back(std::move(pull));
        relays.push_back(Relay{.from = remoteClip.peerId, .dir = "", .temp = temp, .paths = remoteClip.paths, .clip = true});
        airlink_send_message(node, remoteClip.peerId.c_str(), "files.get", ("{\"paths\":" + list + "]}").c_str());
        notices.push_back(trf("{} öğe alınıyor…", remoteClip.paths.size()));
        return true;
    }

    // A device said a folder changed: a paste sent there is in (its copy here goes; a cut's
    // files are deleted where they were).
    void relayLanded(const std::string& peerId, const std::string& dir) {
        namespace fs = std::filesystem;
        for (auto it = relays.begin(); it != relays.end(); ++it) {
            if (!it->sent || it->to != peerId || it->dir != dir) continue;
            if (it->cut && node) {
                std::string list = "[";
                for (const auto& p : it->paths) list += (list.size() > 1 ? "," : "") + json::quote(p);
                airlink_send_message(node, it->from.c_str(), "files.delete", ("{\"paths\":" + list + "]}").c_str());
            }
            std::error_code ec;
            fs::remove_all(u8path(it->temp), ec);
            notices.push_back(tr("Yapıştırıldı"));
            relays.erase(it);
            return;
        }
    }

    // ---- Folder syncs (this is the computer) ----
    struct LocalFile {
        int64_t size = 0, time = 0;  // time: unix seconds
    };
    static bool syncSkipped(const std::string& name) {
        return name.starts_with(".airlink") || name.starts_with(".~") || name.starts_with("~$") || name.ends_with(".part") ||
               name.ends_with(".crdownload") || name == "desktop.ini" || name == ".DS_Store";
    }
    static std::map<std::string, LocalFile> localTree(const std::string& root) {
        namespace fs = std::filesystem;
        std::map<std::string, LocalFile> out;
        std::error_code ec;
        fs::path base = fs::path(std::u8string(root.begin(), root.end()));
        for (auto it = fs::recursive_directory_iterator(base, fs::directory_options::skip_permission_denied, ec);
             it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (ec) break;
            if (!it->is_regular_file(ec) || syncSkipped(it->path().filename().string())) continue;
            auto u8 = it->path().lexically_relative(base).generic_u8string();
#if defined(__ANDROID__)
            int64_t seconds = 0;  // (a phone syncs no folder of its own)
#else
            auto when = std::chrono::clock_cast<std::chrono::system_clock>(it->last_write_time(ec));
            int64_t seconds = std::chrono::duration_cast<std::chrono::seconds>(when.time_since_epoch()).count();
#endif
            out[std::string(u8.begin(), u8.end())] = LocalFile{int64_t(it->file_size(ec)), seconds};
        }
        return out;
    }
    static std::string relDir(const std::string& rel) {
        auto slash = rel.rfind('/');
        return slash == std::string::npos ? std::string() : rel.substr(0, slash);
    }
    static std::string relName(const std::string& rel) {
        auto slash = rel.rfind('/');
        return slash == std::string::npos ? rel : rel.substr(slash + 1);
    }
    static std::string joinPath(const std::string& a, const std::string& b) { return b.empty() ? a : a + "/" + b; }
    // "foto (çakışma 2026-11-29 14.05).jpg"
    static std::string conflictName(const std::string& name) {
        std::time_t t = std::time(nullptr);
        std::tm local{};
#if defined(_WIN32)
        localtime_s(&local, &t);
#else
        localtime_r(&t, &local);
#endif
        char when[32];
        std::strftime(when, sizeof when, "%Y-%m-%d %H.%M", &local);
        auto dot = name.rfind('.');
        std::string stem = dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
        std::string ext = dot == std::string::npos || dot == 0 ? std::string() : name.substr(dot);
        return stem + " (" + tr("çakışma") + " " + when + ")" + ext;
    }
    const SyncPair* syncPair(const std::string& id) const {
        for (const auto& p : syncPairsState.peek())
            if (p.id == id) return &p;
        return nullptr;
    }
    void setSyncPair(const std::string& id, const std::function<void(SyncPair&)>& change) {
        syncPairsState.update([&](std::vector<SyncPair>& list) {
            for (auto& p : list)
                if (p.id == id) change(p);
        });
    }

    void loadSyncs() {
        std::string path = settingPath("folder-sync.json");
        if (path.empty()) return;
        std::ifstream in(std::filesystem::path(std::u8string(path.begin(), path.end())));
        if (!in) return;
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        json::Value parsed = json::Value::parse(text);
        std::vector<SyncPair> pairs;
        for (const auto& p : parsed["pairs"].array()) {
            pairs.push_back(SyncPair{.id = p["id"].str(), .local = p["local"].str(), .phone = p["phone"].str(), .last = p["last"].i64()});
            auto& seen = syncSeen[p["id"].str()];
            for (const auto& f : p["seen"].array()) {
                const auto& v = f.array();
                if (v.size() == 5) seen[v[0].str()] = Seen{v[1].i64(), v[2].i64(), v[3].i64(), v[4].i64()};
            }
        }
        syncPairsState.set(std::move(pairs));
    }
    void saveSyncs() {
        std::string path = settingPath("folder-sync.json");
        if (path.empty()) return;
        std::string out = "{\"pairs\":[";
        bool firstPair = true;
        for (const auto& p : syncPairsState.peek()) {
            out += std::string(firstPair ? "" : ",") + "{\"id\":" + json::quote(p.id) + ",\"local\":" + json::quote(p.local) +
                   ",\"phone\":" + json::quote(p.phone) + ",\"last\":" + std::to_string(p.last) + ",\"seen\":[";
            firstPair = false;
            bool first = true;
            for (const auto& [rel, f] : syncSeen[p.id]) {
                out += std::string(first ? "" : ",") + "[" + json::quote(rel) + "," + std::to_string(f.localSize) + "," +
                       std::to_string(f.localTime) + "," + std::to_string(f.phoneSize) + "," + std::to_string(f.phoneTime) + "]";
                first = false;
            }
            out += "]}";
        }
        out += "]}\n";
        auto file = std::filesystem::path(std::u8string(path.begin(), path.end()));
        auto tmp = file;
        tmp += ".tmp";
        { std::ofstream(tmp, std::ios::binary | std::ios::trunc) << out; }
        std::error_code ec;
        std::filesystem::rename(tmp, file, ec);
    }

    // Starts a pair's sync (the phone's files asked first).
    void startSync(const std::string& id) {
        const SyncPair* pair = syncPair(id);
        std::string phone = smsPhone();
        if (!pair || phone.empty() || syncRun) return;
        syncRun = SyncRun{.pairId = id, .phone = phone, .startedAt = nowMillis()};
        setSyncPair(id, [](SyncPair& p) { p.busy = true; });
        airlink_send_message(node, phone.c_str(), "files.tree",
                             ("{\"path\":" + json::quote(pair->phone) + ",\"tag\":" + json::quote(id) + "}").c_str());
    }

    void endSync(const std::string& problem) {
        if (!syncRun) return;
        std::string id = syncRun->pairId;
        std::string told = problem.empty() ? syncRun->problem : problem;
        syncRun.reset();
        syncNextTry[id] = nowMillis() + (told.empty() ? 60 : 300) * 1000;
        setSyncPair(id, [&](SyncPair& p) {
            p.busy = false;
            p.status = told;
            if (told.empty()) p.last = nowMillis();
        });
        saveSyncs();
    }

    // The phone's files of the pair being synced: what to do (phase 0), or what both sides have now (phase 2).
    void syncTreeCame(const json::Value& body) {
        if (!syncRun || body["tag"].str() != syncRun->pairId) return;
        const SyncPair* pair = syncPair(syncRun->pairId);
        if (!pair) return endSync({});
        std::string error = body["error"].str();
        if (!error.empty())
            return endSync(error == "no_permission" ? tr("Telefonda dosya izni yok")
                           : error == "too_many"    ? tr("Telefondaki klasörde çok fazla dosya var (8000'den çok)")
                                                    : tr("Telefondaki klasör bulunamadı"));
        std::map<std::string, LocalFile> phoneFiles;
        for (const auto& f : body["files"].array()) {
            std::string rel = f["rel"].str();
            if (!syncSkipped(relName(rel))) phoneFiles[rel] = LocalFile{f["size"].i64(), f["mtime"].i64()};
        }
        std::error_code ec;
        if (!std::filesystem::is_directory(std::filesystem::path(std::u8string(pair->local.begin(), pair->local.end())), ec))
            return endSync(tr("Bilgisayardaki klasör bulunamadı"));
        auto local = localTree(pair->local);
        auto& seen = syncSeen[pair->id];
        if (syncRun->phase == 2) {
            // Both sides as they are now: the next sync compares with this.
            seen.clear();
            for (const auto& [rel, l] : local)
                if (auto p = phoneFiles.find(rel); p != phoneFiles.end() && p->second.size == l.size)
                    seen[rel] = Seen{l.size, l.time, p->second.size, p->second.time};
            return endSync({});
        }
        // What changed on each side since the last sync, and what to do about it.
        bool phoneEmptied = phoneFiles.empty() && !seen.empty(), localEmptied = local.empty() && !seen.empty();
        std::map<std::string, std::vector<std::string>> uploads, downloads;
        std::vector<std::string> deletePhone, deleteLocal;
        std::vector<std::pair<std::string, std::string>> renamePhone;  // (rel, new name)
        std::set<std::string> all;
        for (const auto& [rel, _] : local) all.insert(rel);
        for (const auto& [rel, _] : phoneFiles) all.insert(rel);
        for (const auto& [rel, _] : seen) all.insert(rel);
        for (const auto& rel : all) {
            auto l = local.find(rel);
            auto p = phoneFiles.find(rel);
            auto was = seen.find(rel);
            bool hasL = l != local.end(), hasP = p != phoneFiles.end(), had = was != seen.end();
            bool lChanged = hasL && (!had || l->second.size != was->second.localSize || l->second.time != was->second.localTime);
            bool pChanged = hasP && (!had || p->second.size != was->second.phoneSize || p->second.time != was->second.phoneTime);
            if (hasL && hasP) {
                if (!had && l->second.size == p->second.size) continue;  // (the same file, found on both: kept as it is)
                if (!lChanged && !pChanged) continue;
                if (lChanged && !pChanged) uploads[relDir(rel)].push_back(rel);
                else if (!lChanged && pChanged) downloads[relDir(rel)].push_back(rel);
                else if (l->second.time >= p->second.time) {
                    // Changed on both: the newer goes over, the other kept beside it.
                    renamePhone.push_back({rel, conflictName(relName(rel))});
                    uploads[relDir(rel)].push_back(rel);
                } else {
                    auto from = std::filesystem::path(std::u8string(pair->local.begin(), pair->local.end())) / std::filesystem::path(std::u8string(rel.begin(), rel.end()));
                    std::string name = conflictName(relName(rel));
                    std::filesystem::rename(from, from.parent_path() / std::filesystem::path(std::u8string(name.begin(), name.end())), ec);
                    downloads[relDir(rel)].push_back(rel);
                }
            } else if (hasL) {
                if (had && !lChanged) {
                    if (!phoneEmptied) deleteLocal.push_back(rel);  // gone from the phone
                } else {
                    uploads[relDir(rel)].push_back(rel);
                }
            } else if (hasP) {
                if (had && !pChanged) {
                    if (!localEmptied) deletePhone.push_back(rel);  // gone from here
                } else {
                    downloads[relDir(rel)].push_back(rel);
                }
            }
        }
        if (phoneEmptied || localEmptied)
            syncRun->problem = phoneEmptied ? tr("Telefondaki klasör boş göründü; bilgisayarda hiçbir şey silinmedi")
                                            : tr("Bilgisayardaki klasör boş göründü; telefonda hiçbir şey silinmedi");
        auto& q = syncRun->queue;
        for (const auto& [rel, name] : renamePhone) q.push_back(SyncAction{.kind = SyncAction::RenamePhone, .rels = {rel}, .newName = name});
        for (auto& [dir, rels] : uploads) q.push_back(SyncAction{.kind = SyncAction::Upload, .dir = dir, .rels = rels});
        for (auto& [dir, rels] : downloads) q.push_back(SyncAction{.kind = SyncAction::Download, .dir = dir, .rels = rels});
        if (!deletePhone.empty()) q.push_back(SyncAction{.kind = SyncAction::DeletePhone, .rels = deletePhone});
        if (!deleteLocal.empty()) q.push_back(SyncAction{.kind = SyncAction::DeleteLocal, .rels = deleteLocal});
        syncRun->phase = 1;
        syncStep();
    }

    // The next thing of the sync going on; with nothing left, the phone's files once more.
    void syncStep() {
        if (!syncRun || syncRun->phase != 1) return;
        const SyncPair* pair = syncPair(syncRun->pairId);
        if (!pair) return endSync({});
        const std::string& phone = syncRun->phone;
        if (syncRun->queue.empty()) {
            syncRun->phase = 2;
            airlink_send_message(node, phone.c_str(), "files.tree",
                                 ("{\"path\":" + json::quote(pair->phone) + ",\"tag\":" + json::quote(pair->id) + "}").c_str());
            return;
        }
        SyncAction a = syncRun->queue.front();
        syncRun->queue.pop_front();
        auto localPath = [&](const std::string& rel) {
            return (std::filesystem::path(std::u8string(pair->local.begin(), pair->local.end())) / std::filesystem::path(std::u8string(rel.begin(), rel.end()))).u8string();
        };
        auto list = [&](const std::vector<std::string>& items) {
            std::string out = "[";
            for (const auto& i : items) out += (out.size() > 1 ? "," : "") + json::quote(i);
            return out + "]";
        };
        switch (a.kind) {
            case SyncAction::Upload: {
                std::vector<std::string> names, paths;
                for (const auto& rel : a.rels) {
                    names.push_back(relName(rel));
                    auto u8 = localPath(rel);
                    paths.push_back(std::string(u8.begin(), u8.end()));
                }
                std::string dir = joinPath(pair->phone, a.dir);
                airlink_send_message(node, phone.c_str(), "files.upload",
                                     ("{\"dir\":" + json::quote(dir) + ",\"names\":" + list(names) + ",\"replace\":true,\"mkdir\":true}").c_str());
                syncRun->uploading = true;
                syncRun->waitDir = dir;
                track(airlink_send_files(node, phone.c_str(), list(paths).c_str()), OpKind::SendFiles);
                return;
            }
            case SyncAction::Download: {
                Pull pull{.peerId = phone};
                std::vector<std::string> paths;
                for (const auto& rel : a.rels) {
                    pull.names.insert(relName(rel));
                    paths.push_back(joinPath(pair->phone, rel));
                }
                auto dest = localPath(a.dir);
                pull.dest = std::string(dest.begin(), dest.end());
                pulls.push_back(std::move(pull));
                airlink_send_message(node, phone.c_str(), "files.get", ("{\"paths\":" + list(paths) + "}").c_str());
                return;
            }
            case SyncAction::RenamePhone:
                airlink_send_message(node, phone.c_str(), "files.rename",
                                     ("{\"path\":" + json::quote(joinPath(pair->phone, a.rels.front())) + ",\"name\":" + json::quote(a.newName) + "}").c_str());
                break;
            case SyncAction::DeletePhone: {
                std::vector<std::string> paths;
                for (const auto& rel : a.rels) paths.push_back(joinPath(pair->phone, rel));
                airlink_send_message(node, phone.c_str(), "files.delete", ("{\"paths\":" + list(paths) + "}").c_str());
                break;
            }
            case SyncAction::DeleteLocal:
                for (const auto& rel : a.rels) {
                    auto u8 = localPath(rel);
                    if (!platform::moveToTrash(std::string(u8.begin(), u8.end())))
                        syncRun->problem = tr("Bazı dosyalar çöp kutusuna taşınamadı");
                }
                break;
        }
        syncStep();
    }

    // Now and then: a pair not synced for a minute is, while the phone is online; a sync stuck for
    // a quarter of an hour gives up.
    void syncTick() {
#if !defined(__ANDROID__)
        int64_t now = nowMillis();
        if (syncRun) {
            if (now - syncRun->startedAt > 15 * 60 * 1000) endSync(tr("Eşitleme zaman aşımına uğradı"));
            return;
        }
        if (now - syncCheckedAt < 5000 || smsPhone().empty()) return;
        syncCheckedAt = now;
        for (const auto& p : syncPairsState.peek())
            if (now >= syncNextTry[p.id]) return startSync(p.id);
#endif
    }

    // Says on the computer when a phone's battery runs low (20%, then 10%) or is full while charging.
    void alertBattery(const std::string& peerId, int level, bool charging) {
#if defined(__ANDROID__)
        (void)peerId, (void)level, (void)charging;
#else
        if (level < 0) return;
        bool first = !batteryAlerted.count(peerId);
        BatteryAlert& a = batteryAlerted[peerId];
        if (first) a.full = charging && level >= 100;  // (found full on the charger: nothing to say)
        if (!deviceFlag(peerId, "battery_alerts")) return;
        std::string name = peerNameOf(peerId);
        if (charging) {
            a.low = 0;
            if (level >= 100 && !a.full) {
                a.full = true;
                platform::showDesktopNotification(trf("{}: pil doldu", name), tr("Telefonu şarjdan çıkarabilirsiniz."));
            }
            return;
        }
        a.full = false;
        if (level <= 10 && a.low != 10) {
            a.low = 10;
            platform::showDesktopNotification(trf("{}: pil %{}", name, level), tr("Pil çok azaldı; telefonu şarj edin."));
        } else if (level <= 20 && a.low == 0) {
            a.low = 20;
            platform::showDesktopNotification(trf("{}: pil %{}", name, level), tr("Pil azalıyor; telefonu şarj edin."));
        }
#endif
    }

    // Locks the computer once no paired phone has been online for the chosen time (one was, since
    // the last lock).
    void checkProximity() {
#if !defined(__ANDROID__)
        // The phones the computer locks for (each one's setting, else Settings').
        const auto& list = peers.peek();
        auto watched = [&](const Peer& p) { return p.paired && p.platform == "android" && deviceFlag(p.id, "proximity_lock"); };
        if (sharingPaused.peek() || std::none_of(list.begin(), list.end(), watched)) {
            phoneGoneAt = 0;
            return;
        }
        bool here = std::any_of(list.begin(), list.end(), [&](const Peer& p) { return watched(p) && p.online; });
        int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (here) {
            proximityArmed = true;
            phoneGoneAt = 0;
        } else if (proximityArmed) {
            if (phoneGoneAt == 0) phoneGoneAt = now;
            else if (now - phoneGoneAt >= int64_t(proximityDelay.peek()) * 1000) {
                proximityArmed = false;
                phoneGoneAt = 0;
                platform::log("the phone went: locking the session");
                platform::lockScreen();
            }
        }
#endif
    }

    // The user's own settings for paired devices (device-settings.json): only those set for a
    // device; the rest follow Settings'.
    std::map<std::string, std::map<std::string, bool>> deviceOverrides;
    MutableState<int> deviceSettingsChanges = mutableStateOf(0);
    bool defaultFlag(const std::string& key) const {
        if (key == "clipboard") return clipboardAutoSend.peek();
        if (key == "battery_alerts") return batteryAlerts.peek();
        if (key == "proximity_lock") return proximityLock.peek();
        if (key == "audio_auto_connect") return phoneAudioAutoConnect.peek();
        if (key == "call_audio") return phoneCallAudioEnabled.peek();
        if (key == "screen_audio") return screenShareAudio.peek();
        if (key == "pause_screen_audio") return pauseScreenAudioDuringMusic.peek();
        if (key == "media_audio") return mediaAudioEnabled.peek();
        if (key == "fling") return flingOn.peek();
        return true;  // advanced
    }
    bool deviceFlag(const std::string& peerId, const std::string& key) const {
        if (auto d = deviceOverrides.find(peerId); d != deviceOverrides.end())
            if (auto v = d->second.find(key); v != d->second.end()) return v->second;
        return defaultFlag(key);
    }
    void loadDeviceSettings() {
        std::string path = settingPath("device-settings.json");
        if (path.empty()) return;
        std::ifstream in(std::filesystem::path(std::u8string(path.begin(), path.end())));
        if (!in) return;
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        json::Value parsed = json::Value::parse(text);  // (kept: see loadAliases)
        for (const auto& d : parsed.array()) {
            auto& flags = deviceOverrides[d["id"].str()];
            for (const auto& [key, value] : d["settings"].members()) flags[key] = value.boolean();
        }
    }
    void saveDeviceSettings() {
        std::string path = settingPath("device-settings.json");
        if (path.empty()) return;
        std::string out = "[";
        for (const auto& [id, flags] : deviceOverrides) {
            if (flags.empty()) continue;
            if (out.size() > 1) out += ",\n";
            out += "{\"id\":" + json::quote(id) + ",\"settings\":{";
            bool first = true;
            for (const auto& [key, on] : flags) {
                out += (first ? "" : ",") + json::quote(key) + ":" + (on ? "true" : "false");
                first = false;
            }
            out += "}}";
        }
        out += "]\n";
        std::ofstream(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary | std::ios::trunc) << out;
    }

    // Fling detection runs only while a computer that takes flings is online.
    bool flingListening = false;
    void updateFlingListening() {
#if defined(__ANDROID__)
        bool on = !flingTarget().empty();
        if (on != flingListening) {
            flingListening = on;
            platform::setFlingActive(on);
        }
#endif
        publishApi();
    }

    // What plyGround's apps read (AirLinkApi's provider; the desktop API's "devices"): the fling
    // target, then one line per paired device (id, name, platform, online, takes flings),
    // tab-separated; phones too (API 4). Told when it changes.
    std::string apiState;
    void publishApi() {
        auto clean = [](std::string s) {
            for (char& c : s)
                if (c == '\t' || c == '\n' || c == '\r') c = ' ';
            return s;
        };
        std::string out = flingTarget() + "\n";
        for (const Peer& p : peers.peek())
            if (p.paired)
                out += clean(p.id) + "\t" + clean(peerNameOf(p.id)) + "\t" + clean(p.platform) + "\t" +
                       (p.online ? "1" : "0") + "\t" + (deviceFlag(p.id, "fling") ? "1" : "0") + "\n";
        if (out == apiState) return;
        apiState = out;
        platform::setApiState(out);
        apiEvent("{\"event\":\"devices\",\"devices\":" + apiDevices() + "}");
    }

    // ---- The desktop API (platform::serveApi; docs/desktop-api.md) ----
    // Clients that asked for events ("subscribe"), and every transfer's last row (kept a minute
    // after it ended, as Android's /transfers keeps them).
    std::set<uint64_t> apiSubscribers;
    struct ApiRow {
        std::string json;
        int64_t endedAt = 0;  // (steady ms; 0 while it runs)
    };
    std::map<std::string, ApiRow> apiRows;
    static int64_t steadyMs() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void apiEvent(const std::string& line) {
        for (uint64_t c : apiSubscribers) platform::apiReply(c, line);
    }
    std::string apiDevices() const {
        std::string out = "[";
        for (const Peer& p : peers.peek()) {
            if (!p.paired) continue;
            if (out.size() > 1) out += ",";
            out += "{\"id\":" + json::quote(p.id) + ",\"name\":" + json::quote(peerNameOf(p.id)) + ",\"platform\":" + json::quote(p.platform) +
                   ",\"online\":" + (p.online ? "true" : "false") + ",\"takes_fling\":" + (deviceFlag(p.id, "fling") ? "true" : "false") + "}";
        }
        return out + "]";
    }
    // A transfer row as publishApiTransfers tells it (tab-separated): kept, and told to subscribers.
    void apiTransferTold(const std::string& row) {
        std::vector<std::string> f;
        for (size_t at = 0;;) {
            size_t tab = row.find('\t', at);
            f.push_back(row.substr(at, tab == std::string::npos ? std::string::npos : tab - at));
            if (tab == std::string::npos) break;
            at = tab + 1;
        }
        if (f.size() < 11) return;
        std::string json = "{\"id\":" + json::quote(f[0]) + ",\"device_id\":" + json::quote(f[1]) + ",\"name\":" + json::quote(f[2]) +
                           ",\"files_done\":" + f[3] + ",\"files_total\":" + f[4] + ",\"bytes_done\":" + f[5] + ",\"bytes_total\":" + f[6] +
                           ",\"state\":" + json::quote(f[7]) + ",\"error\":" + json::quote(f[8]) + ",\"direction\":" + json::quote(f[9]) +
                           ",\"origin\":" + json::quote(f[10]) + "}";
        bool ended = f[7] == "done" || f[7] == "failed" || f[7] == "cancelled";
        apiRows[f[0]] = ApiRow{.json = json, .endedAt = ended ? steadyMs() : 0};
        apiEvent("{\"event\":\"transfer\",\"transfer\":" + json + "}");
    }
    std::string apiTransferList() {
        int64_t now = steadyMs();
        std::string out = "[";
        for (auto it = apiRows.begin(); it != apiRows.end();) {
            if (it->second.endedAt && now - it->second.endedAt > 60000) {
                it = apiRows.erase(it);
                continue;
            }
            if (out.size() > 1) out += ",";
            out += it->second.json;
            ++it;
        }
        return out + "]";
    }
    // One request: {"id": …, "method": …, "params": {…}} → {"id": …, "result": …} or
    // {"id": …, "error": {"code": …}}. Sending is App::apiSendFiles (as Android's SEND_TO_DEVICE).
    // ---- Other apps: what they may use (the user's answer, asked the first time) ----
    std::map<uint64_t, platform::ApiApp> apiConnApps;  // by connection: who (its hello's name, if it said one)
    uint64_t apiNextAppPrompt = 1;

    static std::string scopeOf(const std::string& method) {
        if (method == "hello" || method == "status" || method == "unsubscribe") return {};
        if (method.starts_with("files.") || method.starts_with("media.")) return "files";
        return "basic";
    }
    void loadApiApps() {
        std::vector<ApiAppEntry> list;
        if (auto path = settingPath("api-apps.json"); !path.empty()) {
            std::ifstream in(path);
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            for (const auto& a : json::Value::parse(text).array()) {
                ApiAppEntry e{.id = a["id"].str(), .name = a["name"].str(), .denied = a["denied"].boolean()};
                for (const auto& s : a["scopes"].array()) e.scopes.push_back(s.str());
                if (!e.id.empty()) list.push_back(std::move(e));
            }
        }
        apiAppsState.set(std::move(list));
    }
    void saveApiApps() {
        std::string out = "[";
        for (const auto& e : apiAppsState.peek()) {
            std::string scopes = "[";
            for (const auto& s : e.scopes) scopes += (scopes.size() > 1 ? "," : "") + json::quote(s);
            out += (out.size() > 1 ? ",\n" : "\n") + std::string("{\"id\":") + json::quote(e.id) + ",\"name\":" + json::quote(e.name) +
                   ",\"scopes\":" + scopes + "],\"denied\":" + (e.denied ? "true" : "false") + "}";
        }
        if (auto path = settingPath("api-apps.json"); !path.empty()) std::ofstream(path) << out << "\n]\n";
    }
    // "" if the app may use `scopes` now; else why not (asking the user if nobody has yet).
    std::string apiAccess(const platform::ApiApp& who, std::vector<std::string> scopes) {
        if (who.plyground) return {};
        if (!otherAppsState.peek()) return "apps_disabled";
        if (who.id.empty()) return "not_allowed";
        const auto& list = apiAppsState.peek();
        auto e = std::find_if(list.begin(), list.end(), [&](const ApiAppEntry& a) { return a.id == who.id; });
        if (e != list.end() && e->denied) return "denied";
        if (e != list.end()) std::erase_if(scopes, [&](const std::string& s) { return std::count(e->scopes.begin(), e->scopes.end(), s) > 0; });
        if (scopes.empty()) return {};
        askApp(who, scopes);
        return "asking";
    }
    void askApp(const platform::ApiApp& who, const std::vector<std::string>& scopes) {
        for (const Prompt& p : prompts.peek())
            if (p.isApp && p.appId == who.id) {
                bool more = std::any_of(scopes.begin(), scopes.end(), [&](const std::string& s) { return !std::count(p.scopes.begin(), p.scopes.end(), s); });
                if (!more) return;
                uint64_t id = p.requestId;
                std::vector<std::string> all = p.scopes;  // (before p goes)
                removePrompt(id);
                platform::cancelAppAccess(id);
                for (const auto& s : scopes)
                    if (!std::count(all.begin(), all.end(), s)) all.push_back(s);
                return askApp(who, all);
            }
        Prompt p{.requestId = kAppPromptBit | apiNextAppPrompt++, .peerName = who.name.empty() ? who.id : who.name, .isApp = true,
                 .appId = who.id, .scopes = scopes};
        std::sort(p.scopes.begin(), p.scopes.end());  // ("basic" before "files")
        uint64_t id = p.requestId;
        std::string title = trf("{} AirLink'i kullanmak istiyor", p.peerName), text = appScopesText(p.scopes);
        prompts.update([&](std::vector<Prompt>& list) { list.push_back(std::move(p)); });
        platform::askAppAccess(id, title, text, [id](bool accept) {
            std::lock_guard lock(offerAnswersMutex());
            offerAnswers().emplace_back(id, accept);
        });
    }
    // The user's answer: kept, and told to the app's connections ("access" event).
    void answerApp(uint64_t requestId, bool allow) {
        auto p = std::find_if(prompts.peek().begin(), prompts.peek().end(), [&](const Prompt& q) { return q.requestId == requestId; });
        if (p == prompts.peek().end()) return;
        Prompt prompt = *p;
        removePrompt(requestId);
        platform::cancelAppAccess(requestId);
        std::vector<std::string> granted;
        apiAppsState.update([&](std::vector<ApiAppEntry>& list) {
            auto e = std::find_if(list.begin(), list.end(), [&](const ApiAppEntry& a) { return a.id == prompt.appId; });
            if (e == list.end()) e = list.insert(list.end(), ApiAppEntry{.id = prompt.appId});
            e->name = prompt.peerName;
            if (allow) {
                e->denied = false;
                for (const auto& s : prompt.scopes)
                    if (!std::count(e->scopes.begin(), e->scopes.end(), s)) e->scopes.push_back(s);
            } else if (e->scopes.empty()) e->denied = true;  // (asked for more and refused: what it had stays)
            granted = e->scopes;
        });
        saveApiApps();
        std::string list = "[";
        for (const auto& s : granted) list += (list.size() > 1 ? "," : "") + json::quote(s);
        std::string event = "{\"event\":\"access\",\"granted\":" + list + "],\"denied\":" + (allow ? "false" : "true") + "}";
        for (const auto& [connection, who] : apiConnApps)
            if (who.id == prompt.appId) platform::apiReply(connection, event);
    }
    static std::string appScopesText(const std::vector<std::string>& scopes) {
        std::string out;
        for (const auto& s : scopes) {
            if (!out.empty()) out += "\n";
            out += s == "files" ? tr("Eşleşmiş cihazların dosyalarını, fotoğraflarını ve müziklerini görmek, almak, değiştirmek ve silmek")
                                : tr("Cihazlarınızı görmek, onlara dosya göndermek ve aktarımları izlemek");
        }
        return out;
    }

    void apiRequest(const App& app, uint64_t connection, const std::string& line) {
        json::Value request = json::Value::parse(line);
        std::string id = request["id"].isNull() ? "null" : request["id"].dump();
        std::string method = request["method"].str();
        const json::Value& params = request["params"];
        auto result = [&](const std::string& value) { platform::apiReply(connection, "{\"id\":" + id + ",\"result\":" + value + "}"); };
        auto error = [&](const std::string& code) {
            platform::apiReply(connection, "{\"id\":" + id + ",\"error\":{\"code\":" + json::quote(code) + "}}");
        };
        if (method.empty()) return error("bad_request");
        // Who asks: plyGround's apps may do everything; another app what the user allowed it.
        platform::ApiApp who = platform::apiAppOf(connection);
        if (auto known = apiConnApps.find(connection); known != apiConnApps.end() && !known->second.name.empty()) who.name = known->second.name;
        if (method == "hello") {
            std::string name = params["name"].str();
            if (!name.empty() && name.size() <= 80) who.name = name;
            apiConnApps[connection] = who;
            std::vector<std::string> wanted;
            for (const auto& s : params["scopes"].array())
                if ((s.str() == "basic" || s.str() == "files") && !std::count(wanted.begin(), wanted.end(), s.str())) wanted.push_back(s.str());
            if (wanted.empty()) wanted.push_back("basic");
            std::string why = apiAccess(who, wanted);
            std::vector<std::string> granted = who.plyground ? std::vector<std::string>{"basic", "files"} : std::vector<std::string>{};
            if (!who.plyground)
                for (const auto& e : apiAppsState.peek())
                    if (e.id == who.id && !e.denied) granted = e.scopes;
            std::string list = "[";
            for (const auto& s : granted) list += (list.size() > 1 ? "," : "") + json::quote(s);
            std::string state = why.empty() ? "granted" : why == "apps_disabled" ? "disabled" : why;
            return result("{\"api_version\":" + std::to_string(kApiVersion) + ",\"app\":" + json::quote(who.name) + ",\"plyground\":" +
                          (who.plyground ? "true" : "false") + ",\"state\":" + json::quote(state) + ",\"granted\":" + list + "]}");
        }
        apiConnApps.try_emplace(connection, who);
        if (std::string scope = scopeOf(method); !scope.empty())
            if (std::string why = apiAccess(who, {scope}); !why.empty()) return error(why);
        if (method == "status") {
            DeviceInfo self = me.peek();
            return result("{\"api_version\":" + std::to_string(kApiVersion) + ",\"ready\":" + (node ? "true" : "false") +
                          ",\"device_id\":" + json::quote(self.id) + ",\"name\":" + json::quote(self.name) +
                          ",\"platform\":" + json::quote(self.platform) + ",\"fling_target\":" + json::quote(flingTarget()) + "}");
        }
        if (!node) return error("not_ready");
        if (method == "devices") return result(apiDevices());
        if (method == "transfers") return result(apiTransferList());
        if (method == "subscribe") {
            apiSubscribers.insert(connection);
            return result("{}");
        }
        if (method == "unsubscribe") {
            apiSubscribers.erase(connection);
            return result("{}");
        }
        if (method == "send") {
            std::vector<std::string> paths;
            for (const auto& p : params["paths"].array())
                if (!p.str().empty()) paths.push_back(p.str());
            namespace fs = std::filesystem;
            for (const auto& p : paths) {
                std::error_code ec;
                if (!fs::path(u8path(p)).is_absolute() || !fs::exists(u8path(p), ec)) return error("read_failed");
            }
            std::string sent = app.apiSendFiles(params["device"].str(), paths, false);
            if (sent.starts_with("error:")) return error(sent.substr(6));
            return result("{\"transfer_id\":" + json::quote(sent.substr(0, sent.find('\n'))) + "}");
        }
        if (method == "cancel") {
            std::string transfer = params["transfer_id"].str();
            if (transfer.empty()) return error("bad_request");
            airlink_cancel_transfer(node, transfer.c_str());
            return result("{}");
        }
        if (method == "received") {
            std::string out = "[";
            for (const auto& r : apiReceived) out += (out.size() > 1 ? "," : "") + r;
            return result(out + "]");
        }
        if (method.starts_with("files.") || method.starts_with("media.")) return apiFiles(app, connection, id, method, params);
        error("unknown_method");
    }

    // ---- The API's files of another device (files.*: asked of it, answered when it answers) ----
    struct ApiAsk {
        uint64_t connection = 0;
        std::string id;      // the request's (as JSON)
        std::string peer;
        std::string method;  // the API's
        std::string path;    // files.thumb's (its answer carries the path, not the req)
        int64_t at = 0;
    };
    std::map<int64_t, ApiAsk> apiAsks;  // by req
    int64_t apiNextReq = 1;
    // A files.get's: where its files go, and its transfer.
    struct ApiPull {
        std::string peer, dest, transferId;
        std::set<std::string> names;
        uint64_t connection = 0;
    };
    std::vector<ApiPull> apiPulls;
    std::set<std::string> apiPulled;  // their transfers (told with origin "api")
    std::deque<std::string> apiReceived;  // the last files that came ("received" events' bodies)

    // Files that came from a device (not a files.get's, not a folder sync's): told as "received".
    void apiTellReceived(const std::string& transferId, const std::string& peerId, const std::vector<std::string>& files) {
        std::string paths = "[";
        for (const auto& f : files) paths += (paths.size() > 1 ? "," : "") + json::quote(f);
        std::string body = "{\"transfer_id\":" + json::quote(transferId) + ",\"device_id\":" + json::quote(peerId) +
                           ",\"paths\":" + paths + "],\"at\":" + std::to_string(nowMillis()) + "}";
        apiReceived.push_back(body);
        while (apiReceived.size() > 50) apiReceived.pop_front();
        apiEvent("{\"event\":\"received\"," + body.substr(1));
    }

    static std::string randomId() {
        static const char* hex = "0123456789abcdef";
        std::random_device random;
        std::string out;
        for (int i = 0; i < 16; ++i) out += hex[random() % 16];
        return out;
    }

    void apiFiles(const App& app, uint64_t connection, const std::string& id, const std::string& method, const json::Value& params) {
        namespace fs = std::filesystem;
        auto result = [&](const std::string& value) { platform::apiReply(connection, "{\"id\":" + id + ",\"result\":" + value + "}"); };
        auto error = [&](const std::string& code) {
            platform::apiReply(connection, "{\"id\":" + id + ",\"error\":{\"code\":" + json::quote(code) + "}}");
        };
        std::string peer = params["device"].str();
        auto p = std::find_if(peers.peek().begin(), peers.peek().end(), [&](const Peer& p) { return p.id == peer && p.paired; });
        if (p == peers.peek().end()) return error("not_paired");
        if (!p->online) return error("device_offline");
        auto strings = [](const json::Value& list) {
            std::string out = "[";
            for (const auto& v : list.array()) out += (out.size() > 1 ? "," : "") + json::quote(v.str());
            return out + "]";
        };
        auto ask = [&](const char* kind, std::string body, const std::string& path = {}) {
            int64_t req = apiNextReq++;
            apiAsks[req] = ApiAsk{.connection = connection, .id = id, .peer = peer, .method = method, .path = path, .at = steadyMs()};
            body.insert(body.size() - 1, std::string(body.size() > 2 ? "," : "") + "\"req\":" + std::to_string(req));
            airlink_send_message(node, peer.c_str(), kind, body.c_str());
        };
        if (method == "files.list") return ask("files.list", "{\"path\":" + json::quote(params["path"].str()) + "}");
        if (method == "media.list") {
            std::string kind = params["kind"].str().empty() ? "visual" : params["kind"].str();
            if (kind != "visual" && kind != "audio") return error("bad_request");
            return ask("media.list", "{\"kind\":" + json::quote(kind) + ",\"offset\":" + std::to_string(std::max<int64_t>(0, params["offset"].i64())) + "}");
        }
        if (method == "media.thumb") {
            std::string kind = params["kind"].str().empty() ? "visual" : params["kind"].str();
            if ((kind != "visual" && kind != "audio") || params["id"].isNull()) return error("bad_request");
            return ask("media.thumb", "{\"kind\":" + json::quote(kind) + ",\"id\":" + std::to_string(params["id"].i64()) +
                                          ",\"size\":" + std::to_string(std::clamp<int64_t>(params["size"].i64(256), 32, 1024)) + "}");
        }
        if (method == "files.read") {
            std::string path = params["path"].str();
            if (path.empty()) return error("bad_request");
            return ask("files.read", "{\"path\":" + json::quote(path) + ",\"offset\":" + std::to_string(std::max<int64_t>(0, params["offset"].i64())) +
                                         ",\"length\":" + std::to_string(std::clamp<int64_t>(params["length"].i64(512 * 1024), 0, 512 * 1024)) + "}");
        }
        if (method == "files.stream") {  // (its size first: a file that isn't there is told now)
            std::string path = params["path"].str();
            if (path.empty()) return error("bad_request");
            return ask("files.read", "{\"path\":" + json::quote(path) + ",\"offset\":0,\"length\":0}", path);
        }
        if (method == "files.thumb") {
            std::string path = params["path"].str();
            if (path.empty()) return error("bad_request");
            if (mediaKind(u8str(u8path(path).filename())) != 1) return error("not_a_picture");  // (never answered)
            return ask("files.thumb_request", "{\"path\":" + json::quote(path) + "}", path);
        }
        if (method == "files.delete") return ask("files.delete", "{\"paths\":" + strings(params["paths"]) + "}");
        if (method == "files.rename" || method == "files.mkdir")
            return ask(method.c_str(), "{\"path\":" + json::quote(params["path"].str()) + ",\"name\":" + json::quote(params["name"].str()) + "}");
        if (method == "files.copy" || method == "files.move")
            return ask(method.c_str(), "{\"paths\":" + strings(params["paths"]) + ",\"dir\":" + json::quote(params["dir"].str()) + "}");
        if (method == "files.get") {
            // Into `dest`, a folder of this device's: its transfer's id is told at once.
            std::string dest = params["dest"].str();
            std::error_code ec;
            if (dest.empty() || !u8path(dest).is_absolute()) return error("bad_request");
            fs::create_directories(u8path(dest), ec);
            if (!fs::is_directory(u8path(dest), ec)) return error("write_failed");
            ApiPull pull{.peer = peer, .dest = dest, .transferId = randomId(), .connection = connection};
            for (const auto& v : params["paths"].array()) pull.names.insert(u8str(u8path(v.str()).filename()));
            if (pull.names.empty()) return error("bad_request");
            std::string transfer = pull.transferId;
            apiPulled.insert(transfer);
            apiPulls.push_back(std::move(pull));
            ask("files.get", "{\"paths\":" + strings(params["paths"]) + ",\"transfer_id\":" + json::quote(transfer) + "}");
            apiAsks.rbegin()->second.method = "files.get:" + transfer;  // (answered now; an error later fails the transfer)
            return result("{\"transfer_id\":" + json::quote(transfer) + "}");
        }
        if (method == "files.upload") {
            // This device's files (paths) into the other's folder `dir`; its transfer's id told.
            std::vector<std::string> paths;
            std::string names = "[";
            for (const auto& v : params["paths"].array()) {
                std::error_code ec;
                if (!u8path(v.str()).is_absolute() || !fs::exists(u8path(v.str()), ec)) return error("read_failed");
                paths.push_back(v.str());
                names += (names.size() > 1 ? "," : "") + json::quote(u8str(u8path(v.str()).filename()));
            }
            if (paths.empty() || params["dir"].str().empty()) return error("bad_request");
            airlink_send_message(node, peer.c_str(), "files.upload",
                                 ("{\"dir\":" + json::quote(params["dir"].str()) + ",\"names\":" + names + "]}").c_str());
            std::string sent = app.apiSendFiles(peer, paths, false);
            if (sent.starts_with("error:")) return error(sent.substr(6));
            return result("{\"transfer_id\":" + json::quote(sent.substr(0, sent.find('\n'))) + "}");
        }
        error("unknown_method");
    }

    // Another device's answer: the API's when its req (or, for a small picture, its path) says so.
    bool apiFilesAnswer(const std::string& peerId, const std::string& kind, const json::Value& body) {
        auto it = apiAsks.end();
        if (kind == "files.thumb") {
            for (auto a = apiAsks.begin(); a != apiAsks.end(); ++a)
                if (a->second.peer == peerId && a->second.method == "files.thumb" && a->second.path == body["path"].str()) it = a;
        } else if (!body["req"].isNull()) {
            it = apiAsks.find(body["req"].i64());
            if (it != apiAsks.end() && it->second.peer != peerId) it = apiAsks.end();
        }
        if (it == apiAsks.end()) return false;
        ApiAsk a = it->second;
        apiAsks.erase(it);
        std::string error = body["error"].str();
        if (a.method.starts_with("files.get:")) {  // (only an error answers a files.get)
            std::string transfer = a.method.substr(10);
            std::erase_if(apiPulls, [&](const ApiPull& p) { return p.transferId == transfer; });
            apiTransferTold(transfer + "\t" + peerId + "\t\t0\t0\t0\t0\tfailed\t" + (error.empty() ? "failed" : error) + "\tincoming\tapi");
            return true;
        }
        if (!error.empty()) {
            platform::apiReply(a.connection, "{\"id\":" + a.id + ",\"error\":{\"code\":" + json::quote(error) + "}}");
            return true;
        }
        std::string value;
        if (kind == "files.data" && a.method == "files.stream") {
            std::string url = platform::apiStreamUrl(peerId, a.path, u8str(u8path(a.path).filename()), body["size"].i64());
            if (url.empty()) {
                platform::apiReply(a.connection, "{\"id\":" + a.id + ",\"error\":{\"code\":\"failed\"}}");
                return true;
            }
            value = "{\"url\":" + json::quote(url) + ",\"size\":" + std::to_string(body["size"].i64()) + "}";
        } else if (kind == "files.data") {
            value = "{\"path\":" + json::quote(body["path"].str()) + ",\"offset\":" + std::to_string(body["offset"].i64()) +
                    ",\"size\":" + std::to_string(body["size"].i64()) + ",\"data\":" + json::quote(body["data"].str()) + "}";
        } else if (kind == "media.page") {
            value = "{\"offset\":" + std::to_string(body["offset"].i64()) + ",\"total\":" + std::to_string(body["total"].i64()) +
                    ",\"items\":" + body["items"].dump() + "}";
        } else if (kind == "media.picture") {
            if (body["jpeg"].str().empty()) {
                platform::apiReply(a.connection, "{\"id\":" + a.id + ",\"error\":{\"code\":\"no_thumb\"}}");
                return true;
            }
            value = "{\"id\":" + std::to_string(body["id"].i64()) + ",\"image\":" + json::quote(body["jpeg"].str()) + "}";
        } else if (kind == "files.listing") {
            value = "{\"path\":" + json::quote(body["path"].str()) + ",\"root\":" + json::quote(body["root"].str()) + ",\"entries\":" +
                    body["entries"].dump() + "}";
        } else if (kind == "files.thumb") {
            value = "{\"path\":" + json::quote(body["path"].str()) + ",\"image\":" + json::quote(body["jpeg"].str()) + "}";
        } else {
            value = "{\"changed\":" + json::quote(body["path"].str()) + "}";
        }
        platform::apiReply(a.connection, "{\"id\":" + a.id + ",\"result\":" + value + "}");
        return true;
    }

    // Asks unanswered for 20 seconds (a device gone, or one too old to say req) end in "timeout".
    void apiAsksExpire() {
        int64_t now = steadyMs();
        for (auto it = apiAsks.begin(); it != apiAsks.end();) {
            if (now - it->second.at < 20000 || it->second.method.starts_with("files.get:")) {
                ++it;
                continue;
            }
            platform::apiReply(it->second.connection, "{\"id\":" + it->second.id + ",\"error\":{\"code\":\"timeout\"}}");
            it = apiAsks.erase(it);
        }
    }

    // Files that came: a files.get's go on to its folder (a name taken there gets " (2)" …), told
    // as "files.got". True if they were one's.
    bool apiTakePulled(const std::string& peerId, const std::string& transferId, const std::vector<std::string>& files) {
        namespace fs = std::filesystem;
        auto it = std::find_if(apiPulls.begin(), apiPulls.end(), [&](const ApiPull& p) { return p.peer == peerId && p.transferId == transferId; });
        fs::path base = u8path(me.peek().downloadDir);
        if (it == apiPulls.end())  // (a device that didn't take the id: by the names it sent)
            it = std::find_if(apiPulls.begin(), apiPulls.end(), [&](const ApiPull& p) {
                return p.peer == peerId && std::any_of(files.begin(), files.end(), [&](const std::string& f) {
                           fs::path rel = u8path(f).lexically_relative(base);
                           return !rel.empty() && *rel.begin() != ".." && p.names.count(u8str(*rel.begin())) > 0;
                       });
            });
        if (it == apiPulls.end()) return false;
        std::map<std::string, std::string> tops;  // as they came: as they are in dest
        std::set<std::string> placed;
        std::error_code ec;
        for (const auto& f : files) {
            fs::path rel = u8path(f).lexically_relative(base);
            if (rel.empty() || *rel.begin() == "..") rel = u8path(f).filename();
            std::string top = u8str(*rel.begin());
            auto& to = tops[top];
            if (to.empty()) {
                fs::path first = u8path(top);
                std::string stem = u8str(first.stem()), ext = u8str(first.extension());
                if (std::distance(rel.begin(), rel.end()) > 1) stem = top, ext.clear();
                to = top;
                for (int n = 2; fs::exists(u8path(it->dest) / u8path(to), ec); ++n) to = stem + " (" + std::to_string(n) + ")" + ext;
            }
            fs::path rest;
            for (auto part = std::next(rel.begin()); part != rel.end(); ++part) rest /= *part;
            fs::path target = rest.empty() ? u8path(it->dest) / u8path(to) : u8path(it->dest) / u8path(to) / rest;
            fs::create_directories(target.parent_path(), ec);
            ec.clear();
            fs::rename(u8path(f), target, ec);
            if (ec) {
                ec.clear();
                fs::copy(u8path(f), target, fs::copy_options::overwrite_existing, ec);
                if (!ec) fs::remove(u8path(f), ec);
            }
            // (where it is: in dest, or still where it came if it couldn't go there, e.g. no access)
            placed.insert(fs::exists(target, ec) ? u8str(u8path(it->dest) / u8path(to)) : u8str(base / *rel.begin()));
            for (fs::path up = u8path(f).parent_path(); up != base && !up.lexically_relative(base).empty() &&
                                                         *up.lexically_relative(base).begin() != "..";
                 up = up.parent_path())
                if (!fs::remove(up, ec)) break;  // (a folder's emptied folders here go)
        }
        platform::filesReceived({placed.begin(), placed.end()});
        std::string paths = "[";
        for (const auto& p : placed) paths += (paths.size() > 1 ? "," : "") + json::quote(p);
        platform::apiReply(it->connection, "{\"event\":\"files.got\",\"transfer_id\":" + json::quote(it->transferId) + ",\"device_id\":" +
                                               json::quote(peerId) + ",\"paths\":" + paths + "]}");
        apiPulls.erase(it);
        return true;
    }

    // Transfers for plyGround's apps (AirLinkApi's /transfers), told as they change, at most four
    // times a second while they run: one tab-separated row each (id, device, the file going now,
    // files done, files, bytes done, bytes, state, error, direction, origin). The sends those apps
    // started (origin "api") are followed file by file; the rest (AirLink's own sends and incoming
    // files, origin "airlink") by bytes and file count.
    struct ApiTransfer {
        std::string device;
        std::vector<std::pair<std::string, int64_t>> files;  // (name, size), in the order sent
        std::string told;
        int64_t toldAt = 0;
    };
    std::map<std::string, ApiTransfer> apiTransfers;
    std::set<std::string> apiStarted;  // every send an app started (its row stays "api" once it ended)
    std::map<std::string, std::pair<std::string, int64_t>> otherTransfersTold;  // id: (row, when)
    void publishApiTransfers() {
        int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        auto clean = [](std::string s) {
            for (char& c : s)
                if (c == '\t' || c == '\n' || c == '\r') c = ' ';
            return s;
        };
        for (auto it = apiTransfers.begin(); it != apiTransfers.end();) {
            const std::string& id = it->first;
            ApiTransfer& a = it->second;
            int64_t sizes = 0;
            for (const auto& f : a.files) sizes += f.second;
            int64_t done = 0, total = sizes;
            std::string state = "queued", error;
            const auto& list = transfers.peek();
            auto t = std::find_if(list.begin(), list.end(), [&](const Transfer& t) { return t.id == id; });
            if (t != list.end()) {
                if (t->total > 0) total = t->total;
                done = t->done;
                if (t->completed) {
                    state = "done";
                    done = total;
                } else if (!t->error.empty()) {
                    state = t->error == tr("İptal edildi") ? "cancelled" : "failed";
                    error = t->error;
                } else if (!t->waiting) {
                    state = "running";
                }
            }
            // The file going now, and how many are done: where the bytes sent fall among the files.
            int64_t at = total > 0 && sizes > 0 ? int64_t(double(done) * double(sizes) / double(total)) : 0;
            size_t filesDone = 0;
            int64_t end = 0;
            for (const auto& f : a.files) {
                end += f.second;
                if (at < end) break;
                ++filesDone;
            }
            if (state == "done") filesDone = a.files.size();
            std::string name = a.files.empty() ? std::string() : a.files[std::min(filesDone, a.files.size() - 1)].first;
            bool ended = state == "done" || state == "failed" || state == "cancelled";
            std::string row = clean(id) + "\t" + clean(a.device) + "\t" + clean(name) + "\t" + std::to_string(filesDone) + "\t" +
                              std::to_string(a.files.size()) + "\t" + std::to_string(done) + "\t" + std::to_string(total) + "\t" +
                              state + "\t" + clean(error) + "\toutgoing\tapi";
            if (row != a.told && (ended || now - a.toldAt >= 250)) {
                platform::setApiTransfer(row);
                apiTransferTold(row);
                a.told = row;
                a.toldAt = now;
            }
            if (ended && row == a.told) it = apiTransfers.erase(it);  // (AirLinkApi keeps its row a minute)
            else ++it;
        }
        for (const Transfer& t : transfers.peek()) {
            if (apiStarted.count(t.id)) continue;
            auto& [told, toldAt] = otherTransfersTold[t.id];
            std::string state = t.completed ? "done"
                              : !t.error.empty() ? (t.error == tr("İptal edildi") ? "cancelled" : "failed")
                              : t.waiting ? "queued" : "running";
            bool ended = !t.active();
            std::string row = clean(t.id) + "\t" + clean(t.peerId) + "\t\t" + std::to_string(t.completed ? t.fileCount : 0) + "\t" +
                              std::to_string(t.fileCount) + "\t" + std::to_string(t.completed ? t.total : t.done) + "\t" +
                              std::to_string(t.total) + "\t" + state + "\t" + clean(t.error) + "\t" +
                              (t.incoming ? "incoming" : "outgoing") + "\t" + (apiPulled.count(t.id) ? "api" : "airlink");
            if (row != told && (ended || now - toldAt >= 250)) {
                platform::setApiTransfer(row);
                apiTransferTold(row);
                told = row;
                toldAt = now;
            }
        }
    }

    // A plyGround app's "Send to computer" (AirLinkApi): the computer it names, else the fling
    // target; "" with `error` set when it can't take files now.
    std::string apiTarget(const std::string& deviceId, std::string& error) const {
        if (deviceId.empty()) {
            std::string target = flingTarget();
            if (target.empty()) error = "no_device";
            return target;
        }
        for (const Peer& p : peers.peek())
            if (p.id == deviceId && p.paired) {  // (phones too, API 4)
                if (!p.online) {
                    error = "device_offline";
                    return {};
                }
                return p.id;
            }
        error = "not_paired";
        return {};
    }

    // A phone's audio settings follow the computer its audio goes to (its own settings, else Settings').
    std::string audioSettingsFor;
    void applyAudioSettings() {
#if defined(__ANDROID__)
        std::string target = mediaAudioTarget.peek().empty() ? computerTarget() : mediaAudioTarget.peek();
        if (target.empty() || target == audioSettingsFor) return;
        audioSettingsFor = target;
        const auto d = deviceOverrides.find(target);
        if (d == deviceOverrides.end()) return;  // (nothing of its own: as they are)
        App app = App::get();
        auto own = [&](const char* key, bool& value) {
            auto v = d->second.find(key);
            if (v == d->second.end()) return false;
            value = v->second;
            return true;
        };
        bool v = false;
        if (own("audio_auto_connect", v)) phoneAudioAutoConnect.set(v);
        if (own("call_audio", v) && v != phoneCallAudioEnabled.peek()) v ? app.startCallAudio() : app.stopCallAudio();
        if (own("media_audio", v) && v != mediaAudioEnabled.peek()) {
            const auto& list = peers.peek();
            bool bluetooth = std::any_of(list.begin(), list.end(), [&](const Peer& p) {
                return p.id == target && p.online && (p.platform == "linux" || p.platform == "windows");
            });
            if (!v || bluetooth) app.setMediaAudioEnabled(v);
        }
#endif
    }

    // Files going to a paired device as a system notification (platform::showTransferProgress):
    // shown once a transfer has run 1.5 s, kept up to date as its percent changes, its last word
    // as it ends; İptal on it cancels the transfer.
    struct TransferNote {
        int64_t seenAt = 0;
        int percent = -2;
        bool shown = false, ended = false;
    };
    std::map<std::string, TransferNote> transferNotes;
    void updateTransferNotes() {
        for (const std::string& id : platform::takeCancelledTransfers())
            if (node) airlink_cancel_transfer(node, id.c_str());
        int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        const auto& list = transfers.peek();
        for (const Transfer& t : list) {
            if (t.incoming) continue;
            TransferNote& n = transferNotes[t.id];
            if (n.seenAt == 0) n.seenAt = now;
            std::string title = trf("{} cihazına gönderiliyor", peerNameOf(t.peerId));
            if (t.active()) {
                if (!n.shown && now - n.seenAt < 1500) continue;
                int percent = t.waiting || t.total <= 0 ? -1 : int(t.fraction() * 100.f);
                if (n.shown && percent == n.percent) continue;
                std::string files = t.fileCount == 1 ? tr("1 dosya") : trf("{} dosya", t.fileCount);
                std::string text = t.waiting ? tr("Karşı cihazın onayı bekleniyor")
                                             : files + " · " + humanSize(t.done) + " / " + humanSize(t.total) + " · %" + std::to_string(percent);
                platform::showTransferProgress(t.id, title, text, percent, false);
                n.shown = true;
                n.percent = percent;
            } else if (n.shown && !n.ended) {
                n.ended = true;
                if (t.completed) {
                    platform::showTransferProgress(t.id, trf("{} cihazına gönderildi", peerNameOf(t.peerId)),
                                                   t.fileCount == 1 ? tr("1 dosya") : trf("{} dosya", t.fileCount), 100, true);
                } else if (t.error == tr("İptal edildi")) {
                    platform::hideTransferProgress(t.id);  // (the user cancelled it: nothing to say)
                } else {
                    platform::showTransferProgress(t.id, trf("{} cihazına gönderilemedi", peerNameOf(t.peerId)), t.error, -1, true);
                }
            }
        }
        // Transfers gone from the list (cleared): their notifications too.
        for (auto it = transferNotes.begin(); it != transferNotes.end();) {
            bool present = std::any_of(list.begin(), list.end(), [&](const Transfer& t) { return t.id == it->first; });
            if (present) {
                ++it;
                continue;
            }
            if (it->second.shown && !it->second.ended) platform::hideTransferProgress(it->first);
            it = transferNotes.erase(it);
        }
    }

    // Names the user gave paired devices here, by id.
    std::map<std::string, std::string> aliases;
    void loadAliases() {
        std::string path = settingPath("device-names.json");
        if (path.empty()) return;
        std::ifstream in(std::filesystem::path(std::u8string(path.begin(), path.end())));
        if (!in) return;
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        // (the parsed value kept: a range-for over parse(...).array() would read a destroyed temporary)
        json::Value parsed = json::Value::parse(text);
        for (const auto& a : parsed.array()) aliases[a["id"].str()] = a["name"].str();
        platform::setPeerAliases(aliases);
    }
    void saveAliases() {
        std::string path = settingPath("device-names.json");
        if (path.empty()) return;
        std::string out = "[";
        for (const auto& [id, name] : aliases) {
            if (out.size() > 1) out += ",\n";
            out += "{\"id\":" + json::quote(id) + ",\"name\":" + json::quote(name) + "}";
        }
        out += "]\n";
        std::ofstream(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary | std::ios::trunc) << out;
    }

    void refreshPeers() {
        // Keep the parsed value in a variable: a range-for over parse(...).array() would iterate
        // the array of a temporary already destroyed (C++20 doesn't extend its lifetime).
        json::Value parsed = json::Value::parse(takeString(airlink_peers(node)));
        std::vector<Peer> list;
        for (const auto& p : parsed.array())
            list.push_back(Peer{.id = p["id"].str(),
                                .name = aliases.count(p["id"].str()) ? aliases[p["id"].str()] : p["name"].str(),
                                .deviceName = p["name"].str(),
                                .platform = p["platform"].str(),
                                .paired = p["paired"].boolean(),
                                .online = p["online"].boolean(),
                                .autoAccept = p["auto_accept"].boolean()});
        std::vector<std::string> wasOnline;
        {
            std::lock_guard lock(pickedMutex);
            wasOnline.swap(onlinePaired);
            for (const Peer& p : list)
                if (p.paired && p.online) onlinePaired.push_back(p.id);
        }
        // A phone that just came online: its battery (it tells the changes itself afterwards).
        for (const Peer& p : list)
            if (p.paired && p.online && p.platform == "android" && std::find(wasOnline.begin(), wasOnline.end(), p.id) == wasOnline.end())
                airlink_send_message(node, p.id.c_str(), "phone.battery_request", "{}");
        // An offline phone's battery is old news; its ringing too.
        auto gone = [&](const PhoneBattery& b) {
            return std::none_of(list.begin(), list.end(), [&](const Peer& p) { return p.id == b.peerId && p.online; });
        };
        if (auto batteries = phoneBatteries.peek(); std::any_of(batteries.begin(), batteries.end(), gone))
            phoneBatteries.update([&](std::vector<PhoneBattery>& all) { std::erase_if(all, gone); });
        auto online = [&](const std::string& id) {
            return std::any_of(list.begin(), list.end(), [&](const Peer& p) { return p.id == id && p.paired && p.online; });
        };
        if (!desktopViewer.peek().empty() && !online(desktopViewer.peek())) {
            airlink_desktop_stop(node, desktopViewer.peek().c_str(), "viewer_lost");
            desktopViewer.set({});
            screenShareAudio.set(false);
            stopDesktopAudio();
        }
        if (!callAudioAutoPeer.empty() && !online(callAudioAutoPeer)) {
            callAudioAutoPeer.clear();
            callAudioAutoAttempted = false;
            platform::stopCallAudio();
            callAudioPeer.clear();
        }
#if defined(__ANDROID__)
        for (const auto& previous : peers.peek())
            if (previous.paired && previous.online && !online(previous.id))
                platform::stopPhoneScreenForPeer(previous.id);
        if (!mediaAudioPeer.empty() && !online(mediaAudioPeer)) {
            if (std::none_of(list.begin(), list.end(), [&](const Peer& p) {
                    return p.id == mediaAudioPeer && p.paired;
                })) {
                App::get().setMediaAudioEnabled(false);
            } else {
                mediaAudioMessage.set(tr("Bilgisayarın bağlanması bekleniyor"));
            }
        }
        if (!phoneCallAudioPeer.empty() && !online(phoneCallAudioPeer)) {
            phoneCallAudioPeer.clear();
            phoneCallAudioEnabled.set(false);
        }
#endif
        peers.set(std::move(list));
        updateFlingListening();
        applyAudioSettings();
    }

    void updateTransfer(const std::string& id, const std::string& peerId, bool incoming,
                        const std::function<void(Transfer&)>& change) {
        transfers.update([&](std::vector<Transfer>& list) {
            auto it = std::find_if(list.begin(), list.end(), [&](const Transfer& t) { return t.id == id; });
            if (it == list.end()) {
                list.insert(list.begin(), Transfer{.id = id, .peerId = peerId, .incoming = incoming});
                it = list.begin();
            }
            change(*it);
        });
    }

    void markRecentError() {
        recentError.set(true);
        recentErrorUntilTick = ticks + 600;  // 30 seconds at the 50 ms pump interval
    }

    // A file offer to answer: in the app (its dialog, the tray panel) and a notification of the
    // system's (whose answer comes back on its own thread: done in pump).
    static std::mutex& offerAnswersMutex() {
        static std::mutex m;
        return m;
    }
    static std::vector<std::pair<uint64_t, bool>>& offerAnswers() {  // (under offerAnswersMutex)
        static std::vector<std::pair<uint64_t, bool>> list;
        return list;
    }
    void askOffer(Prompt p) {
        uint64_t id = p.requestId;
        std::string title = trf("{} dosya göndermek istiyor", p.peerName);
        std::string text = p.files.size() == 1 ? p.files[0].path + " · " + humanSize(p.totalSize)
                                               : trf("{} dosya, toplam {}", p.files.size(), humanSize(p.totalSize));
        prompts.update([&](std::vector<Prompt>& list) { list.push_back(std::move(p)); });
        platform::askFileOffer(title, text, [id](bool accept) {
            std::lock_guard lock(offerAnswersMutex());
            offerAnswers().emplace_back(id, accept);
        });
    }

    void removePrompt(uint64_t requestId) {
        prompts.update([&](std::vector<Prompt>& list) {
            std::erase_if(list, [&](const Prompt& p) { return p.requestId == requestId; });
        });
    }

    void handle(const json::Value& e) {
        if (Drives::get().handle(e)) return;
        if (Updates::get().handle(e)) return;
        std::string kind = e["event"].str();
        if (kind == "peer_discovered" || kind == "peer_lost") {
            refreshPeers();
        } else if (kind == "pairing_request") {
            prompts.update([&](std::vector<Prompt>& list) {
                list.push_back(Prompt{.requestId = e["request_id"].u64(),
                                      .isPairing = true,
                                      .peerName = peerNameOf(e["peer"]["id"].str(), e["peer"]["name"].str()),
                                      .code = e["code"].str()});
            });
        } else if (kind == "file_offer") {
            // Files this computer asked the phone for: taken without asking.
            std::string from = e["peer"]["id"].str();
            for (const ApiPull& pull : apiPulls) {  // (and those a plyGround app asked for)
                if (pull.peer != from) continue;
                bool all = !e["files"].array().empty();
                for (const auto& f : e["files"].array()) {
                    std::string top = f["path"].str();
                    all = all && pull.names.count(top.substr(0, top.find('/')));
                }
                if (all) {
                    airlink_respond(node, e["request_id"].u64(), true);
                    return;
                }
            }
            for (const Pull& pull : pulls) {
                if (pull.peerId != from) continue;
                bool all = true;
                for (const auto& f : e["files"].array()) {
                    std::string top = f["path"].str();
                    top = top.substr(0, top.find('/'));
                    all = all && pull.names.count(top);
                }
                if (all) {
                    airlink_respond(node, e["request_id"].u64(), true);
                    return;
                }
            }
            // Files a device said it would put in one of the folders this one shares (files.upload):
            // taken without asking. That word may come just after the offer: an offer of a
            // paired device waits a little for it before it is asked.
            std::vector<std::string> tops;
            for (const auto& f : e["files"].array()) {
                std::string top = f["path"].str();
                tops.push_back(top.substr(0, top.find('/')));
            }
            if (uploadExpected(from, tops)) {
                airlink_respond(node, e["request_id"].u64(), true);
                return;
            }
            Prompt p{.requestId = e["request_id"].u64(), .peerName = peerNameOf(e["peer"]["id"].str(), e["peer"]["name"].str()), .totalSize = e["total_size"].i64()};
            for (const auto& f : e["files"].array()) p.files.push_back({f["path"].str(), f["size"].i64()});
            bool paired = std::any_of(peers.peek().begin(), peers.peek().end(), [&](const Peer& q) { return q.id == from && q.paired; });
            if (paired && !tops.empty()) heldOffers.push_back(HeldOffer{.from = from, .tops = tops, .until = nowMillis() + 3000, .prompt = std::move(p)});
            else askOffer(std::move(p));
        } else if (kind == "request_answered") {
            removePrompt(e["request_id"].u64());  // answered elsewhere (a notification's button)
        } else if (kind == "request_cancelled") {
            uint64_t id = e["request_id"].u64();
            bool open = std::any_of(prompts.peek().begin(), prompts.peek().end(),
                                    [&](const Prompt& p) { return p.requestId == id; });
            removePrompt(id);
            std::erase_if(heldOffers, [&](const HeldOffer& h) { return h.prompt.requestId == id; });
            if (open) notices.push_back(tr("İstek karşı taraftan iptal edildi"));
        } else if (kind == "pairing_completed") {
            refreshPeers();
            if (e["success"].boolean()) notices.push_back(trf("{} ile eşleşildi", peerNameOf(e["peer"]["id"].str(), e["peer"]["name"].str())));
        } else if (kind == "transfer_pending") {
            updateTransfer(e["transfer_id"].str(), e["peer_id"].str(), false, [&](Transfer& t) {
                t.waiting = true;
                t.total = e["bytes_total"].i64();
                t.fileCount = int(e["file_count"].i64());
            });
        } else if (kind == "transfer_progress") {
            updateTransfer(e["transfer_id"].str(), e["peer_id"].str(), e["direction"].str() == "incoming", [&](Transfer& t) {
                t.waiting = false;
                t.done = e["bytes_done"].i64();
                t.total = e["bytes_total"].i64();
            });
        } else if (kind == "transfer_completed") {
            bool incoming = e["direction"].str() == "incoming";
            std::vector<std::string> files;
            for (const auto& f : e["files"].array()) files.push_back(f.str());
            bool quiet = false;  // (a folder sync's files: nothing said, nothing in the history)
            if (incoming) files = placeUpload(e["peer_id"].str(), std::move(files), quiet);
            if (incoming && !quiet) quiet = apiTakePulled(e["peer_id"].str(), e["transfer_id"].str(), files);
#if !defined(__ANDROID__)
            if (incoming && !quiet) quiet = takePulled(e["peer_id"].str(), files);
            else if (!incoming) quiet = syncRun && syncRun->uploading && e["peer_id"].str() == syncRun->phone;
#endif
            updateTransfer(e["transfer_id"].str(), e["peer_id"].str(), incoming, [&](Transfer& t) {
                t.completed = true;
                t.waiting = false;
                t.done = t.total;
                t.fileCount = int(files.size());
            });
            if (incoming) platform::filesReceived(files);  // (quiet ones too: an upload's, a sync's)
            if (quiet) return;
            if (incoming) {
                rememberReceived(files);
                apiTellReceived(e["transfer_id"].str(), e["peer_id"].str(), files);
            }
            notices.push_back(incoming ? trf("{} dosya alındı", files.size()) : trf("{} dosya gönderildi", files.size()));
            recordFiles(e["peer_id"].str(), files, incoming);
            if (incoming) {
                platform::notifyReceived(peerNameOf(e["peer_id"].str()), files, {});
                receivedCount.set(receivedCount.peek() + 1);
            }
        } else if (kind == "transfer_failed") {
            if (syncRun && e["peer_id"].str() == syncRun->phone) endSync(trf("Aktarım başarısız: {}", cleanError(e["error"].str())));
            markRecentError();
            updateTransfer(e["transfer_id"].str(), e["peer_id"].str(), e["direction"].str() == "incoming", [&](Transfer& t) {
                t.waiting = false;
                t.error = cleanError(e["error"].str());
            });
        } else if (kind == "media_started") {
            if (e["name"].str() == "screen" && e["peer_id"].str() == screenPeer.peek()) screenStatus.set("live");
        } else if (kind == "media_stopped") {
            std::string name = e["name"].str();
            removeDecoder(name);
            if (name == "screen_audio" && e["peer_id"].str() == screenPeer.peek()) platform::stopMediaAudio();
            if (name == "mic_gamepad" && virtualMicOn) {
                platform::virtualMicStop();
                virtualMicOn = false;
            }
            if (name == "desktop_audio" && e["peer_id"].str() == desktopPeer.peek()) platform::stopMediaAudio();
            if (name == "screen" && e["peer_id"].str() == screenPeer.peek()) closeScreen();
            if (name == "desktop" && e["peer_id"].str() == desktopPeer.peek()) closeDesktop();
        } else if (kind == "desktop_started") {
            desktopViewer.set(e["peer_id"].str());
            updateDesktopAudio();
            notices.push_back(trf("Ekran {} ile paylaşılıyor", peerNameOf(e["peer_id"].str())));
        } else if (kind == "desktop_stopped") {
            if (desktopViewer.peek() == e["peer_id"].str()) {
                desktopViewer.set({});
                screenShareAudio.set(false);
                stopDesktopAudio();
            }
            std::string error = e["error"].str();
            if (!error.empty()) notices.push_back(trf("Ekran paylaşılamadı: {}", error));
        } else if (kind == "app_message") {
            handleAppMessage(e["peer"], e["kind"].str(), e["body"]);
        } else if (kind == "clipboard_received") {
            bool secret = e["sensitive"].boolean();
            incomingClipboard.push_back(e["text"].str());
            lastIncomingText = e["text"].str();
            lastIncomingSecret = secret;
            lastIncomingAt = nowMillis();
            // (now, not when the screen takes it: a phone in the background puts it on the
            // clipboard itself, and its helper's watch must not send it back)
            lastClipboard = e["text"].str();
            lastClipboardSensitive = secret;
            rememberClipboard(e["peer"]["id"].str(), e["text"].str(), true, secret);
            notices.push_back(secret ? trf("{} bir şifre gönderdi", peerNameOf(e["peer"]["id"].str(), e["peer"]["name"].str())) : trf("{} panosunu paylaştı", peerNameOf(e["peer"]["id"].str(), e["peer"]["name"].str())));
            platform::notifyReceived(peerNameOf(e["peer"]["id"].str(), e["peer"]["name"].str()), {}, e["text"].str(), secret);
            receivedCount.set(receivedCount.peek() + 1);
        } else if (kind == "pairing_code") {
            if (auto it = ops.find(e["op"].u64()); it != ops.end() && it->second == OpKind::Connect) joinNet.set(JoinNetworkInfo{.state = 3});
            ops.erase(e["op"].u64());
            outgoing.set(OutgoingPairing{.pairing = e["pairing"].u64(), .peerName = peerNameOf(e["peer"]["id"].str(), e["peer"]["name"].str()), .code = e["code"].str()});
        } else if (kind == "op_result") {
            uint64_t op = e["op"].u64();
            auto it = ops.find(op);
            if (it == ops.end()) return;
            OpKind what = it->second;
            ops.erase(it);
            bool ok = e["ok"].boolean();
            if (!ok) markRecentError();
            std::string err = cleanError(e["error"].str());
            switch (what) {
                case OpKind::StartPairing:
                    if (!ok) notices.push_back(trf("Eşleşme başlatılamadı: {}", err));
                    break;
                case OpKind::Connect:
                    joinNet.set(ok ? JoinNetworkInfo{.state = 3} : JoinNetworkInfo{.state = 4, .error = trf("Telefona ulaşılamadı: {}", err)});
                    if (ok) notices.push_back(trf("{} bağlandı", peerNameOf(e["value"]["peer"].str(), "")));
                    refreshPeers();
                    break;
                case OpKind::ConfirmPairing:
                    outgoing.set(std::nullopt);
                    if (!ok) notices.push_back(trf("Eşleşme başarısız: {}", err));
                    else if (!e["value"].boolean()) notices.push_back(tr("Eşleşme reddedildi"));
                    refreshPeers();
                    break;
                case OpKind::SendFiles:
                    break;  // shown by the transfer's own events
                case OpKind::SendClipboard:
                    notices.push_back(ok ? tr("Pano gönderildi") : trf("Pano gönderilemedi: {}", err));
                    break;
                case OpKind::ScreenStart:
                    if (!ok) {
                        closeScreen();
                        notices.push_back(trf("Ekran açılamadı: {}", err));
                    }
                    break;
                case OpKind::AdbPair:
                    if (ok) {
                        advancedStatus.set(tr("Eşleşildi, kabuk yetkisi deneniyor…"));
                        auto port = parseAdbPort(advancedPort.peek());
                        track(airlink_adb_shell_port(node, adbDir().c_str(), "id", port.value_or(0)), OpKind::AdbTest);
                    } else {
                        advancedStatus.set(trf("Eşleşme olmadı: {}", err));
                        platform::advancedSetupResult(false, err);
                    }
                    break;
                case OpKind::AdbTest: {
                    std::string out = e["value"].str();
                    bool shell = ok && out.find("uid=2000") != std::string::npos;
                    advancedReady.set(shell);
                    if (shell) {
                        std::ofstream(std::filesystem::path(platform::config()->dataDir) / "adb" / "ready") << 1;
                        platform::watchClipboardInBackground();
                    }
                    advancedStatus.set(shell ? trf("Hazır: kabuk yetkisiyle çalışıyor ({})", out.substr(0, out.find(' ')))
                                             : ok ? trf("Beklenmeyen yanıt: {}", out) : trf("Bağlanılamadı: {}", err));
                    platform::advancedSetupResult(shell, shell ? tr("Gelişmiş mod hazır") : (ok ? out : err));
                    break;
                }
                case OpKind::AdbHelper:
                    platform::helperStarted(ok, err);
                    break;
                case OpKind::DesktopShare:
                    break;  // shown by desktop_started / desktop_stopped
                case OpKind::SmsWrite: {
                    // AirLink may write the SMS store now: the conversations read wait no more.
                    if (ok && platform::config()) std::ofstream(std::filesystem::path(platform::config()->dataDir) / "adb" / "sms-write") << 1;
                    auto waiting = std::exchange(readWaiting, {});
                    for (auto& [peer, body] : waiting) platform::smsRequest(peer, "sms.mark_read", body);
                    break;
                }
                case OpKind::SendReply:
                    notices.push_back(ok ? tr("Yanıt gönderildi") : trf("Yanıt gönderilemedi: {}", err));
                    break;
            }
        }
    }

    // What a computer asks of this phone (answered by the platform: SmsBridge, CallBridge).
    static bool isPhoneRequest(const std::string& kind) {
        static const char* const kinds[] = {"sms.threads_request", "sms.thread_request", "sms.send", "contacts.search", "contacts.list",
                                            "calls.log_request", "call.answer", "call.reject", "call.dial", "call.hangup",
                                            "call.hold", "call.mute", "call.route", "call.volume", "call.status_request", "call.dtmf",
                                            "media.state_request", "media.control",
                                            "phone.battery_request", "phone.find", "phone.find_stop",
                                            "screen.start", "screen.stop", "screen.input",
                                            "apps.list", "apps.open", "apps.close", "apps.input",
                                            "files.thumb_request", "gallery.list", "gallery.thumb_request", "sms.part_request",
                                            "media.list", "media.thumb"};
        return std::find(std::begin(kinds), std::end(kinds), kind) != std::end(kinds);
    }

    void handleAppMessage(const json::Value& peer, const std::string& kind, const json::Value& body) {
        std::string peerId = peer["id"].str();
        if (kind == "notification.posted") {
            PhoneNotification n{.peerId = peerId,
                                .key = body["key"].str(),
                                .app = body["app"].str(),
                                .title = body["title"].str(),
                                .text = body["text"].str(),
                                .time = body["time"].i64(),
                                .canReply = body["can_reply"].boolean()};
            bool fresh = true;
            phoneNotifications.update([&](std::vector<PhoneNotification>& list) {
                auto same = [&](const PhoneNotification& o) { return o.peerId == n.peerId && o.key == n.key; };
                fresh = std::none_of(list.begin(), list.end(), same);
                std::erase_if(list, same);
                list.insert(list.begin(), n);
                if (list.size() > 100) list.resize(100);
            });
            // An update of one already shown (a progress bar, a typing message) doesn't pop up again.
            if (fresh) platform::showDesktopNotification(n.app.empty() ? n.title : n.app + ": " + n.title, n.text);
        } else if (kind == "notification.removed") {
            std::string key = body["key"].str();
            phoneNotifications.update([&](std::vector<PhoneNotification>& list) {
                std::erase_if(list, [&](const PhoneNotification& o) { return o.peerId == peerId && o.key == key; });
            });
        } else if (kind == "notification.dismiss" || kind == "notification.reply") {
            platform::notificationAction(kind, body["key"].str(), body["text"].str());
        } else if (kind == "desktop.start") {
            // A paired device asks for this computer's screen: the user decides.
            if (!airlink_desktop_supported()) {
                sendDesktop(peerId, "desktop.stopped", "{\"reason\":\"unsupported\"}");
            } else if (desktopViewer.peek() == peerId) {
                track(airlink_desktop_start(node, peerId.c_str(), body.dump().c_str()), OpKind::DesktopShare);
            } else if (trusts(peerId)) {
                desktopRequest.set(DesktopRequest{.peerId = peerId, .peerName = peerNameOf(peerId, peer["name"].str()), .options = body.dump()});
                App::get().answerDesktop(true);  // a trusted device: no question
            } else {
                desktopRequest.set(DesktopRequest{.peerId = peerId, .peerName = peerNameOf(peerId, peer["name"].str()), .options = body.dump()});
                platform::showDesktopNotification(trf("{} bu bilgisayarı kontrol etmek istiyor", peerNameOf(peerId, peer["name"].str())), tr("AirLink'te onaylayın"));
            }
        } else if (kind == "desktop.stop") {
            if (auto r = desktopRequest.peek(); r && r->peerId == peerId) desktopRequest.set(std::nullopt);
            airlink_desktop_stop(node, peerId.c_str(), "viewer");
        } else if (kind == "desktop.input") {
            airlink_desktop_input(node, peerId.c_str(), body.dump().c_str());
        } else if (kind == "desktop.started") {
            if (peerId == desktopPeer.peek()) desktopStatus.set("live");
        } else if (kind == "desktop.stopped") {
            if (peerId != desktopPeer.peek()) return;
            std::string why = body["reason"].str();
            if (why != "viewer") notices.push_back(stopReason(why));
            closeDesktop();
        } else if (kind == "sms.mark_read") {
#if defined(__ANDROID__)
            // Only the default SMS app may mark messages read, unless AirLink is given WRITE_SMS:
            // advanced mode's shell does it once (appops), then the store takes AirLink's marks.
            auto cfg = platform::config();
            auto port = parseAdbPort(advancedPort.peek());
            bool granted = cfg && std::filesystem::exists(std::filesystem::path(cfg->dataDir) / "adb" / "sms-write");
            if (granted || !port || smsWriteAsked) {
                platform::smsRequest(peerId, kind, body.dump());
            } else {
                smsWriteAsked = true;
                readWaiting.emplace_back(peerId, body.dump());
                track(airlink_adb_shell_port(node, adbDir().c_str(), "appops set com.plyg.airlink WRITE_SMS allow", *port), OpKind::SmsWrite);
            }
#endif
        } else if (kind == "sms.marked") {
            if (!body["ok"].boolean() && !smsReadToldOnce) {
                smsReadToldOnce = true;
                notices.push_back(tr("Telefonda okundu olarak işaretlenemedi: bunun için telefonda gelişmiş modu açın"));
            }
        } else if (kind == "remote.start") {
#if !defined(__ANDROID__)
            // A phone wants to drive this computer: a trusted one may, another asks first.
            if (trusts(peerId) || remoteAllowed.count(peerId)) allowRemote(peerId);
            else {
                remoteAsk.set(DesktopRequest{.peerId = peerId, .peerName = peerNameOf(peerId, peer["name"].str())});
                platform::showDesktopNotification(trf("{} bu bilgisayarı kumanda olarak kullanmak istiyor", peerNameOf(peerId, peer["name"].str())),
                                                  tr("AirLink'te onaylayın"));
            }
#endif
        } else if (kind.starts_with("remote.") && kind != "remote.started" && kind != "remote.stopped" && kind != "remote.error" ||
                   kind.starts_with("gamepad.") && kind != "gamepad.rumble" && kind != "gamepad.light" && kind != "gamepad.mute_light" && kind != "gamepad.theme") {
#if !defined(__ANDROID__)
            if (!remoteAllowed.count(peerId)) return;
            if (kind == "remote.stop") {
                remoteAllowed.erase(peerId);
                airlink_remote_allow(peerId.c_str(), false);
            }
            if (char* err = airlink_remote_message(peerId.c_str(), kind.c_str(), body.dump().c_str())) {
                std::string error = takeString(err);
                if (remoteFailed.insert(peerId).second)
                    airlink_send_message(node, peerId.c_str(), "remote.error", ("{\"error\":" + json::quote(error) + "}").c_str());
            }
#endif
        } else if (kind == "remote.started") {
            if (peerId != remotePeerState.peek()) return;
            remoteStatusState.set("live");
            remoteGamepadErrorState.set(body["gamepad"].str());
        } else if (kind == "remote.stopped") {
            if (peerId != remotePeerState.peek()) return;
            remoteStatusState.set(body["reason"].str() == "declined" ? "denied" : "stopped");
        } else if (kind == "remote.error") {
            if (peerId == remotePeerState.peek()) remoteGamepadErrorState.set(body["error"].str());
        } else if (kind == "gamepad.theme") {
            if (peerId != remotePeerState.peek()) return;
            GameTheme t{.app = body["app"].i64(), .name = body["name"].str(), .seed = gameThemeState.peek().seed};
            auto hexes = [](const json::Value& list) {
                std::vector<uint32_t> out;
                for (const auto& c : list.array()) {
                    std::string hex = c.str();
                    if (hex.size() == 7 && hex[0] == '#') out.push_back(uint32_t(std::stoul(hex.substr(1), nullptr, 16)));
                }
                return out;
            };
            t.colors = hexes(body["colors"]);
            t.grid = hexes(body["grid"]);
            const auto& mood = body["mood"];
            if (!mood.isNull()) {
                t.mood = true;
                t.warm = float(mood["warm"].num());
                t.sat = float(mood["sat"].num());
                t.contrast = float(mood["contrast"].num());
                t.angle = float(mood["angle"].num());
            }
            gameThemeState.set(std::move(t));
        } else if (kind == "gamepad.mute_light") {
            if (peerId == remotePeerState.peek()) micMuteLightState.set(body["on"].boolean());
        } else if (kind == "gamepad.light") {
            if (peerId == remotePeerState.peek())
                gamepadLightState.set((body["r"].i64() << 16) | (body["g"].i64() << 8) | body["b"].i64());
        } else if (kind == "gamepad.rumble") {
            if (peerId == remotePeerState.peek()) platform::vibrate(int(body["strong"].i64()), int(body["weak"].i64()));
        } else if (kind == "files.clip") {
#if !defined(__ANDROID__)
            // Another computer's Ctrl+Alt+C: Ctrl+Alt+V here pastes them.
            RemoteClip clip{.peerId = peerId, .at = nowMillis()};
            for (const auto& p : body["paths"].array()) clip.paths.push_back(p.str());
            if (!clip.paths.empty()) {
                remoteClip = std::move(clip);
                notices.push_back(trf("{}: {} öğe kopyalandı", peerNameOf(peerId), remoteClip.paths.size()));
            }
#endif
        } else if (kind == "files.list" || kind == "files.get" || kind == "files.delete" || kind == "files.rename" ||
                   kind == "files.copy" || kind == "files.move" || kind == "files.read" ||
                   kind == "files.mkdir" || kind == "files.upload" || kind == "files.tree") {
#if defined(__ANDROID__)
            serveFiles(peerId, kind, body);  // a computer asks this phone
#else
            if (kind == "files.tree") syncTreeCame(body);  // the phone's files, for a folder sync
            else serveFiles(peerId, kind, body);  // another device asks this computer (folder syncs are a phone's)
#endif
        } else if ((kind == "files.listing" || kind == "files.thumb" || kind == "files.changed" || kind == "files.error" ||
                    kind == "files.data" || kind == "media.page" || kind == "media.picture") &&
                   apiFilesAnswer(peerId, kind, body)) {
            return;
        } else if (kind == "files.listing") {
            if (peerId != filesPeerShown.peek()) return;
            phoneDirState.update([&](PhoneDir& d) {
                if (!d.path.empty() && d.path != body["path"].str() && body["error"].str().empty()) return;
                d.loading = false;
                d.error = body["error"].str();
                if (!d.error.empty()) return;
                d.path = body["path"].str();
                d.root = body["root"].str();
                d.entries.clear();
                for (const auto& e : body["entries"].array())
                    d.entries.push_back(PhoneEntry{.name = e["name"].str(), .path = d.path + "/" + e["name"].str(), .dir = e["dir"].boolean(),
                                                   .size = e["size"].i64(), .mtime = e["mtime"].i64()});
                std::sort(d.entries.begin(), d.entries.end(), [](const PhoneEntry& a, const PhoneEntry& b) {
                    if (a.dir != b.dir) return a.dir;
                    return lowerText(a.name) < lowerText(b.name);
                });
            });
        } else if (kind == "files.thumb") {
            std::string jpeg = body["jpeg"].str();
            if (!jpeg.empty() && peerId == filesPeerShown.peek()) {
                auto picture = kompoz::decodeToImageBitmap(base64(jpeg));
                phoneThumbs.update([&](std::map<std::string, kompoz::ImageBitmap>& m) { m[body["path"].str()] = picture; });
            }
        } else if (kind == "files.changed") {
            if (syncRun && syncRun->uploading && body["path"].str() == syncRun->waitDir) {
                syncRun->uploading = false;
                syncStep();
            }
            relayLanded(peerId, body["path"].str());
            if (peerId == filesPeerShown.peek() && body["path"].str() == phoneDirState.peek().path) askPhoneDir(phoneDirState.peek().path);
        } else if (kind == "files.error") {
            std::string error = body["error"].str();
            bool shown = peerId == filesPeerShown.peek();
            if (shown) phoneDirState.update([&](PhoneDir& d) { d.loading = false; });
            if (error == "no_permission" || error == "not_shared") {
                if (shown) phoneDirState.update([&](PhoneDir& d) { d.error = error; });
            } else if (error == "exists") notices.push_back(trf("Bu adla bir öğe zaten var: {}", body["path"].str()));
            else if (error == "bad_name") notices.push_back(tr("Bu ad kullanılamaz"));
            else if (error == "into_itself") notices.push_back(tr("Bir klasör kendi içine yapıştırılamaz"));
            else notices.push_back(trf("{} üzerinde yapılamadı: {}", peerNameOf(peerId, peerId), error));
        } else if (kind == "gallery.page") {
            if (peerId != filesPeerShown.peek()) return;
            galleryLoadingState.set(false);
            galleryErrorState.set(body["error"].str());
            if (!body["error"].str().empty()) return;
            int64_t offset = body["offset"].i64();
            galleryTotalState.set(int(body["total"].i64()));
            gallery.update([&](std::vector<GalleryItem>& list) {
                if (offset == 0) list.clear();
                if (int64_t(list.size()) != offset) return;  // (a page asked twice)
                for (const auto& g : body["items"].array())
                    list.push_back(GalleryItem{.id = g["id"].i64(), .name = g["name"].str(), .path = g["path"].str(), .album = g["album"].str(),
                                               .size = g["size"].i64(), .date = g["date"].i64(), .duration = g["duration"].i64(),
                                               .video = g["video"].boolean()});
            });
        } else if (kind == "gallery.thumb") {
            std::string jpeg = body["jpeg"].str();
            if (!jpeg.empty() && peerId == filesPeerShown.peek()) {
                auto picture = kompoz::decodeToImageBitmap(base64(jpeg));
                galleryThumbs.update([&](std::map<int64_t, kompoz::ImageBitmap>& m) { m[body["id"].i64()] = picture; });
            }
#if !defined(__ANDROID__)
        } else if (kind == "gallery.list" || kind == "files.thumb_request" || kind == "gallery.thumb_request" || kind == "media.list" ||
                   kind == "media.thumb") {
            serveMedia(peerId, kind, body);  // another device browses this computer
#endif
        } else if (isPhoneRequest(kind)) {
#if defined(__ANDROID__)
            if (kind == "screen.start") {
                // The viewer's own settings for the screen's audio.
                platform::setScreenShareAudio(deviceFlag(peerId, "screen_audio"));
                platform::setPauseScreenAudioDuringMusic(deviceFlag(peerId, "pause_screen_audio"));
            }
            if (kind.starts_with("apps.") && !deviceFlag(peerId, "advanced")) {
                // Advanced mode is off for this computer: its apps don't open.
                if (kind == "apps.open")
                    airlink_send_message(node, peerId.c_str(), "apps.event",
                                         ("{\"session\":" + std::to_string(body["session"].i64()) +
                                          ",\"event\":\"error\",\"message\":" + json::quote(tr("Telefonda bu bilgisayar için gelişmiş mod kapalı")) + "}").c_str());
                return;
            }
#endif
            platform::smsRequest(peerId, kind, body.dump());  // this phone answers
        } else if (kind == "sms.threads") {
            std::vector<SmsThread> list;
            for (const auto& t : body["threads"].array())
                list.push_back(SmsThread{.threadId = t["thread_id"].i64(), .address = t["address"].str(), .name = t["name"].str(),
                                         .snippet = t["snippet"].str(), .date = t["date"].i64(), .unread = int(t["unread"].i64())});
            smsThreads.set(std::move(list));
            smsLoading.set(false);
            smsError.set({});
        } else if (kind == "sms.messages") {
            auto open = smsOpen.peek();
            if (!open || open->threadId != body["thread_id"].i64()) return;
            std::vector<SmsMessage> list;
            for (const auto& m : body["messages"].array()) {
                SmsMessage msg{.id = m["id"].i64(), .body = m["body"].str(), .date = m["date"].i64(),
                               .outgoing = m["outgoing"].boolean(), .failed = m["failed"].boolean()};
                for (const auto& p : m["pictures"].array()) msg.pictures.push_back(p["part"].i64());
                list.push_back(std::move(msg));
            }
            smsMessages.set(std::move(list));
            smsLoading.set(false);
        } else if (kind == "sms.part") {
            std::string jpeg = body["jpeg"].str();
            int64_t part = body["part"].i64();
            if (jpeg.empty()) {
                if (body["full"].boolean()) notices.push_back(tr("Fotoğraf telefondan alınamadı"));
            } else if (body["full"].boolean()) {
                // Opened as a file of its own (a temporary one, replaced when opened again).
                auto bytes = base64(jpeg);
                std::error_code ec;
                auto path = std::filesystem::temp_directory_path(ec) / ("airlink-mms-" + std::to_string(part) + ".jpg");
                std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
                platform::openFile(path.string());
            } else {
                auto picture = kompoz::decodeToImageBitmap(base64(jpeg));
                smsPictures.update([&](std::map<int64_t, kompoz::ImageBitmap>& m) { m[part] = picture; });
            }
        } else if (kind == "sms.sent") {
            if (!body["ok"].boolean()) notices.push_back(trf("SMS gönderilemedi: {}", body["error"].str()));
            smsRefreshAt = ticks + 30;  // ~1.5 s: the phone records it in the conversation meanwhile
        } else if (kind == "sms.received") {
            auto open = smsOpen.peek();
            if (open && (open->threadId == body["thread_id"].i64() || open->address == body["address"].str())) smsRefreshAt = ticks + 4;
            else if (!smsThreads.peek().empty()) smsRefreshAt = ticks + 4;
        } else if (kind == "apps.list_result") {
            // In numbered parts, in any order: the list is shown when all of a listing's are here.
            std::string list = body["list"].str();
            if (list != appsListing) {
                appsListing = list;
                appsParts.clear();
            }
            int parts = int(body["parts"].i64()), part = int(body["part"].i64());
            std::vector<PhoneApp> got;
            for (const auto& a : body["apps"].array()) {
                std::vector<uint8_t> png = base64(a["icon"].str());
                got.push_back(PhoneApp{.label = a["label"].str(), .component = a["component"].str(),
                                       .icon = kompoz::decodeToImageBitmap(png), .iconPng = std::string(png.begin(), png.end())});
            }
            appsParts[part] = std::move(got);
            if (int(appsParts.size()) == parts) {
                std::vector<PhoneApp> all;
                for (auto& [i, p] : appsParts) all.insert(all.end(), p.begin(), p.end());
                phoneApps.set(std::move(all));
                phoneAppsLoading.set(false);
                appsParts.clear();
            }
        } else if (kind == "apps.event") {
            int session = int(body["session"].i64());
            std::string ev = body["event"].str();
            if (ev == "opened") updateWindow(session, [](AppWindow& w) { w.status = "live"; });
            else if (ev == "closed") removeWindow(session);
            else if (ev == "error") {
                std::string message = body["message"].str();
                notices.push_back(message.empty() ? tr("Uygulama açılamadı") : message);
                removeWindow(session);
            }
        } else if (kind == "screen.started") {
            if (peerId == screenPeer.peek()) screenStatus.set("live");
        } else if (kind == "player.audio") {
#if (defined(__linux__) || defined(_WIN32)) && !defined(__ANDROID__)
            if (peer["platform"].str() != "android") return;
            if (body["playing"].boolean()) {
                if (!playerBluetoothPeer.empty() && playerBluetoothPeer != peerId &&
                    std::chrono::steady_clock::now() < playerBluetoothExpires) return;
                playerBluetoothPeer = peerId;
                playerBluetoothName = peerNameOf(peerId, peer["name"].str());
                playerBluetoothExpires = std::chrono::steady_clock::now() + std::chrono::seconds(8);
            } else if (playerBluetoothPeer == peerId) {
                playerBluetoothPeer.clear();
            }
#endif
        } else if (kind == "phone.battery" || kind == "phone.find_state") {
            phoneBatteries.update([&](std::vector<PhoneBattery>& list) {
                auto it = std::find_if(list.begin(), list.end(), [&](const PhoneBattery& b) { return b.peerId == peerId; });
                if (it == list.end()) it = list.insert(list.end(), PhoneBattery{.peerId = peerId});
                if (kind == "phone.battery") {
                    it->level = int(body["level"].i64());
                    it->charging = body["charging"].boolean();
                } else {
                    it->ringing = body["ringing"].boolean();
                }
            });
            if (kind == "phone.battery") alertBattery(peerId, int(body["level"].i64()), body["charging"].boolean());
        } else if (kind == "media.state") {
            PhoneMedia m{.peerId = peerId, .active = body["active"].boolean(), .app = body["app"].str(), .title = body["title"].str(),
                         .artist = body["artist"].str(), .album = body["album"].str(), .playing = body["playing"].boolean(),
                         .position = body["position"].i64(), .positionAt = body["position_at"].i64(), .duration = body["duration"].i64(),
                         .canNext = body["can_next"].boolean(), .canPrevious = body["can_previous"].boolean()};
            std::string art = body["art"].str();
            auto previous = phoneMedia.peek();
            if (!art.empty()) m.art = kompoz::decodeToImageBitmap(base64(art));
            else if (previous.peerId == peerId && previous.title == m.title && previous.artist == m.artist) m.art = previous.art;
            phoneMedia.set(std::move(m));
        } else if (kind == "player.audio.status") {
#if defined(__ANDROID__)
            if (peerId == mediaAudioPeer) App::get().setPlayerAudioStatus(body["status"].str());
#endif
        } else if (kind == "screen.stopped") {
            bool locallyClosed = peerId == screenStopPeer;
            if (peerId != screenPeer.peek() && !locallyClosed) return;
            screenStopPeer.clear();
            std::string why = body["reason"].str();
            if (why == "declined") notices.push_back(tr("Ekran paylaşımı telefonda reddedildi"));
            else if (why == "user") notices.push_back(tr("Ekran paylaşımı telefonda durduruldu"));
            else if (why == "busy") notices.push_back(tr("Telefon başka bir paylaşım isteğiyle meşgul"));
            closeScreen();
        } else if (kind == "call.ringing") {
            IncomingCall call{.peerId = peerId, .number = body["number"].str(), .name = body["name"].str()};
            incomingCall.set(call);
            platform::showDesktopNotification("📞 " + trf("{} arıyor", call.title()), peerNameOf(peerId, peer["name"].str()));
        } else if (kind == "call.status") {
            std::string state = body["state"].str();
            if (state == "ended" || state == "ringing" || state.empty()) {
                if (state == "ended") { activeCall.set(std::nullopt); callAudioAutoAttempted = false; callAudioOnAnswer.clear(); }
                return;
            }
            ActiveCall c{.peerId = peerId, .number = body["number"].str(), .name = body["name"].str(), .state = state,
                         .held = body["held"].boolean(), .canHold = body["can_hold"].boolean(), .muted = body["muted"].boolean(),
                         .route = body["route"].str(), .volume = int(body["volume"].i64()), .volumeMax = int(body["volume_max"].i64()),
                         .since = body["since"].i64(), .fullControl = body["full_control"].boolean()};
            for (const auto& r : body["routes"].array()) c.routes.push_back(r.str());
            if (auto prev = activeCall.peek(); prev && c.since == 0) c.since = prev->since;
            if (c.since == 0) c.since = int64_t(std::time(nullptr)) * 1000;
            activeCall.set(c);
            incomingCall.set(std::nullopt);
            if (state == "active" && callAudioOnAnswer == peerId && callAudioSupported) {
                callAudioOnAnswer.clear();
                callAudioAutoAttempted = true;
                App::get().startCallAudio();
            } else if (state == "active" && callAudioAutoPeer == peerId &&
                !callAudioAutoAttempted && callAudioSupported) {
                callAudioAutoAttempted = true;
                App::get().startCallAudio();
            }
        } else if (kind == "call.audio_share") {
#if !defined(__ANDROID__)
            if (body["on"].boolean()) {
                const bool once = body["once"].boolean();
                if (!once && callAudioAutoPeer != peerId) {
                    callAudioAutoPeer = peerId;
                    callAudioAutoAttempted = false;
                }
                if (auto c = activeCall.peek(); c && c->peerId == peerId && c->state == "active" &&
                    callAudioSupported && callAudioPeer != peerId && (once || !callAudioAutoAttempted)) {
                    if (!once) callAudioAutoAttempted = true;
                    App::get().startCallAudio();
                }
            } else {
                if (callAudioAutoPeer == peerId) {
                    callAudioAutoPeer.clear();
                    callAudioAutoAttempted = false;
                }
                if (callAudioPeer == peerId) App::get().stopCallAudio();
            }
#endif
        } else if (kind == "call.state") {
            incomingCall.set(std::nullopt);  // answered or hung up
            if (body["state"].str() == "idle") {  // the log has a new entry
                activeCall.set(std::nullopt);
                callAudioAutoAttempted = false;
                callLogStale = true;
                smsRefreshAt = ticks + 20;
            }
        } else if (kind == "calls.log") {
            if (peerId != callLogPeer || int(body["offset"].i64()) != callLogOffset) return;
            std::vector<CallEntry> list;
            for (const auto& c : body["calls"].array())
                list.push_back(CallEntry{.number = c["number"].str(), .name = c["name"].str(), .type = c["type"].str(),
                                         .date = c["date"].i64(), .duration = c["duration"].i64()});
            callLog.update([&](std::vector<CallEntry>& all) { all.insert(all.end(), list.begin(), list.end()); });
            callLogOffset = int(body["next_offset"].i64());
            callLogHasMore.set(body["has_more"].boolean());
            callLogLoading.set(false);
            callsError.set({});
        } else if (kind == "calls.error") {
            callLogLoading.set(false);
            callLogHasMore.set(false);
            callsError.set(body["error"].str() == "no_permission" ? tr("Telefonda AirLink'e arama izinleri verilmemiş. Telefondaki AirLink'ten izin verin.")
                                                                  : body["error"].str());
        } else if (kind == "call.dial_result") {
            if (body["ok"].boolean()) notices.push_back(trf("{} telefondan aranıyor", body["number"].str()));
            else notices.push_back(body["error"].str() == "no_permission" ? tr("Telefonda arama izni yok") : tr("Aranamadı"));
        } else if (kind == "contacts.results") {
            if (body["query"].str() != contactQuery) return;
            std::vector<ContactMatch> list;
            for (const auto& c : body["contacts"].array())
                list.push_back(ContactMatch{.name = c["name"].str(), .number = c["number"].str(), .label = c["label"].str()});
            contactResults.set(std::move(list));
        } else if (kind == "contacts.page") {
            if (peerId != phoneContactsPeer || body["query"].str() != phoneContactsQuery ||
                int(body["offset"].i64()) != phoneContactsOffset) return;
            phoneContactsLoading.set(false);
            if (body["error"].str() == "no_permission") {
                phoneContactsError.set(tr("Telefonda AirLink'e rehber izni verilmemiş."));
                phoneContactsHasMore.set(false);
                return;
            }
            phoneContactsError.set({});
            std::vector<ContactMatch> page;
            for (const auto& c : body["contacts"].array())
                page.push_back(ContactMatch{.name = c["name"].str(), .number = c["number"].str(), .label = c["label"].str()});
            phoneContacts.update([&](std::vector<ContactMatch>& list) { list.insert(list.end(), page.begin(), page.end()); });
            phoneContactsOffset = int(body["next_offset"].i64());
            phoneContactsHasMore.set(body["has_more"].boolean());
        } else if (kind == "sms.error") {
            smsLoading.set(false);
            smsError.set(body["error"].str() == "no_permission" ? tr("Telefonda AirLink'e SMS izni verilmemiş. Telefondaki AirLink'ten izin verin.")
                                                               : body["error"].str());
        }
    }

    std::string smsPhone() const {
        for (const Peer& p : peers.peek())
            if (p.paired && p.online && p.platform == "android") return p.id;
        return {};
    }

    // Files and Gallery: the devices they can show (online and paired; phones first), and the one
    // shown: the one chosen while it is online, else the first. Another one: what was shown goes.
    std::vector<Peer> fileDevices() const {
        std::vector<Peer> out;
        for (const Peer& p : peers.peek())
            if (p.paired && p.online) out.push_back(p);
        std::stable_sort(out.begin(), out.end(), [](const Peer& a, const Peer& b) {
            return (a.platform == "android") > (b.platform == "android");
        });
        return out;
    }
    void syncFilesPeer() {
        auto list = fileDevices();
        std::string now;
        for (const Peer& p : list)
            if (p.id == filesPeerChosen.peek()) now = p.id;
        if (now.empty() && !list.empty()) now = list.front().id;
        if (now == filesPeerShown.peek()) return;
        filesPeerShown.set(now);
        phoneDirState.set(PhoneDir{});
        phoneThumbs.set({});
        phoneThumbsAsked.clear();
        gallery.set({});
        galleryTotalState.set(-1);
        galleryLoadingState.set(false);
        galleryErrorState.set({});
        galleryThumbs.set({});
        galleryAsked.clear();
    }
    void filesAsk(const char* kind, const std::string& body) {
        syncFilesPeer();
        const std::string& peer = filesPeerShown.peek();
        if (node && !peer.empty()) airlink_send_message(node, peer.c_str(), kind, body.c_str());
    }

    // A request to the phone used for SMS and calls.
    void phoneAsk(const char* kind, const std::string& body) {
        std::string phone = smsPhone();
        if (node && !phone.empty()) airlink_send_message(node, phone.c_str(), kind, body.c_str());
    }

    void smsAsk(const char* kind, const std::string& body) {
        if (smsPhone().empty()) return;
        smsLoading.set(true);
        phoneAsk(kind, body);
    }

    void stopDesktopAudio() {
        platform::stopDesktopAudioCapture();
        if (node && !desktopAudioRecipient.empty())
            airlink_media_stop(node, desktopAudioRecipient.c_str(), "desktop_audio");
        desktopAudioRecipient.clear();
    }

    void updateDesktopAudio() {
        const std::string target = screenShareAudio.peek() ? desktopViewer.peek() : std::string();
        if (target == desktopAudioRecipient) return;
        stopDesktopAudio();
        if (!target.empty()) {
            desktopAudioRecipient = target;
            platform::startDesktopAudioCapture();
        }
    }

    void closeDesktop() {
#if defined(__ANDROID__)
        if (!desktopPeer.peek().empty()) platform::stopMediaAudio();
#endif
        removeDecoder("desktop");
        desktopPeer.set({});
        desktopStatus.set({});
        desktopFrame.set(kompoz::ImageBitmap());
    }

    static std::string stopReason(const std::string& why) {
        if (why == "declined") return tr("Bilgisayarda reddedildi");
        if (why == "user") return tr("Bilgisayarda durduruldu");
        if (why == "replaced") return tr("Başka bir cihaz bilgisayarı kontrol etmeye başladı");
        if (why == "unsupported") return tr("Bu bilgisayar ekranını paylaşamıyor");
        if (why == "failed") return tr("Ekran paylaşılamadı");
        return tr("Bilgisayar ekranı kapandı");
    }

    void closeScreen() {
#if !defined(__ANDROID__)
        if (!screenPeer.peek().empty()) platform::stopMediaAudio();
#endif
        platform::stopMediaAudio();
        removeDecoder("screen");
        screenWheel = {};
        screenWheelPending = false;
        screenPeer.set({});
        screenStatus.set({});
        screenFrame.set(kompoz::ImageBitmap());
    }

    bool callLogStale = false;  // asked again on the next refresh

    void requestCallLog() {
        callLogPeer = smsPhone();
        callLogOffset = 0;
        callLog.set({});
        callLogHasMore.set(false);
        callsError.set({});
        callLogLoading.set(!callLogPeer.empty());
        if (node && !callLogPeer.empty())
            airlink_send_message(node, callLogPeer.c_str(), "calls.log_request", "{\"offset\":0}");
    }

    void loadMoreCallLog() {
        if (!node || callLogPeer.empty() || callLogLoading.peek() || !callLogHasMore.peek()) return;
        callLogLoading.set(true);
        std::string body = "{\"offset\":" + std::to_string(callLogOffset) + "}";
        airlink_send_message(node, callLogPeer.c_str(), "calls.log_request", body.c_str());
    }

    void smsRefresh() {
        if (callLogStale && !callLog.peek().empty()) {
            callLogStale = false;
            requestCallLog();
        }
        if (auto open = smsOpen.peek()) smsAsk("sms.thread_request", "{\"thread_id\":" + std::to_string(open->threadId) + "}");
        smsAsk("sms.threads_request", "{}");
    }

    // A computer this phone used: kept (data dir) as the fling's target.
    void noteComputer(const std::string& id) {
        for (const Peer& p : peers.peek())
            if (p.id == id && p.platform != "android" && lastComputer != id) {
                lastComputer = id;
                if (auto cfg = platform::config(); cfg && !cfg->dataDir.empty()) std::ofstream(cfg->dataDir + "/fling-target") << id;
            }
    }

    // The computer a phone sends to: the last one used if it is online, else the only online one
    // (`fling`: only those that take flings).
    std::string computerTarget(bool fling = false) const {
        std::vector<std::string> online;
        for (const Peer& p : peers.peek())
            if (p.paired && p.online && p.platform != "android" && (!fling || deviceFlag(p.id, "fling"))) {
                if (p.id == lastComputer) return p.id;
                online.push_back(p.id);
            }
        return online.size() == 1 ? online.front() : std::string();
    }
    std::string flingTarget() const { return computerTarget(true); }

    // A device's name as the user named it here (else its own; else what the event says, else the
    // start of its id).
    std::string peerNameOf(const std::string& id, const std::string& told = {}) const {
        if (auto a = aliases.find(id); a != aliases.end()) return a->second;
        for (const Peer& p : peers.peek())
            if (p.id == id) return p.name;
        return told.empty() ? id.substr(0, 8) : told;
    }

    void sendDesktop(const std::string& peerId, const char* kind, const char* body) {
        if (node) airlink_send_message(node, peerId.c_str(), kind, body);
    }

    void track(uint64_t op, OpKind kind) {
        if (op) ops[op] = kind;
    }
};

App App::get() {
    static App app = [] {
        auto impl = std::make_shared<Impl>();
        std::weak_ptr<Impl> weak = impl;
        platform::setShareHandler([weak](std::vector<std::string> paths) {
            if (auto s = weak.lock()) {
                std::lock_guard lock(s->pickedMutex);
                s->shared.insert(s->shared.end(), paths.begin(), paths.end());
            }
        });
        return App(impl);
    }();
    return app;
}

static int64_t nowMillis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

void App::pump() const {
    Impl& s = *impl_;
    if (auto at = platform::takePanelRequest()) {
        int serial = s.panelRequest.peek().serial + 1;
        s.panelRequest.set(PanelRequest{.serial = serial, .x = at->first, .y = at->second});
    }
#if defined(__ANDROID__)
    platform::serveApi();  // (once; the desktop's starts with the single-instance socket)
#endif
    for (auto& r : platform::takeApiRequests()) {
        if (r.closed) s.apiSubscribers.erase(r.connection), s.apiConnApps.erase(r.connection);
        else s.apiRequest(*this, r.connection, r.line);
    }
    s.apiAsksExpire();
    for (auto& dir : platform::takePasteRequests()) {
        if (dir.starts_with("\x1e" "copy\t")) {  // (`airlink --copy-files FILE…`: those)
            std::vector<std::string> files;
            for (size_t at = 6; at <= dir.size();) {
                size_t tab = dir.find('\t', at);
                files.push_back(dir.substr(at, tab == std::string::npos ? std::string::npos : tab - at));
                if (tab == std::string::npos) break;
                at = tab + 1;
            }
            s.announceCopied(files);
        } else if (dir == "\x1e" "copy") s.copySelectedFiles();
        else if (dir.empty()) {
            if (!s.pasteRemoteClip()) ++s.pasteTextAsked;
        }
        else s.pasteHere(dir);
    }
    // The phone's own network while it opens or is open (Android tells its state when asked).
    if (s.phoneNetPolling && nowMillis() - s.phoneNetPolled > 300) {
        s.phoneNetPolled = nowMillis();
        platform::PhoneNetwork n = platform::phoneNetwork();
        PhoneNetworkInfo info{.state = int(n.state), .ssid = n.ssid, .password = n.password};
        if (n.state == platform::PhoneNetwork::Failed) {
            info.error = n.error == "permission" ? tr("Yakındaki Wi-Fi cihazları izni verilmedi.")
                       : n.error == "location" ? tr("Konum izni verilmedi ya da konum kapalı.")
                       : n.error == "tethering" ? tr("Telefonun kendi hotspot'u açık; önce onu kapatın.")
                       : n.error == "disallowed" ? tr("Bu telefonda hotspot açmaya izin verilmiyor.")
                       : n.error == "channel" ? tr("Uygun bir Wi-Fi kanalı bulunamadı.")
                       : n.error == "busy" ? tr("Ağ zaten açılıyor; biraz bekleyin.")
                       : tr("Telefon ağı açamadı.");
            s.phoneNetPolling = false;
        }
        if (n.state == platform::PhoneNetwork::Open) {
            auto escape = [](const std::string& v) {
                std::string out;
                for (char c : v) {
                    if (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"') out += '\\';
                    out += c;
                }
                return out;
            };
            info.qr = "WIFI:T:WPA;S:" + escape(n.ssid) + ";P:" + escape(n.password) + ";;";
        }
        if (n.state == platform::PhoneNetwork::Closed) s.phoneNetPolling = false;
        if (s.phoneNet.peek() != info) s.phoneNet.set(info);
    }
    // A computer joined (or failed to join) a phone's network: AirLink on the phone is at its gateway.
    {
        std::optional<std::pair<std::string, std::string>> joined;
        {
            std::lock_guard lock(s.joinedMutex);
            joined = std::exchange(s.joined, std::nullopt);
        }
        if (joined) {
            if (joined->first.empty() || !s.node) {
                s.joinNet.set(JoinNetworkInfo{.state = 4, .error = trf("Ağa katılınamadı: {}", joined->second)});
            } else {
                s.joinNet.set(JoinNetworkInfo{.state = 2});
                s.track(airlink_connect_address(s.node, joined->first.c_str()), OpKind::Connect);
            }
        }
    }
    // A computer's pairing QR code read on this phone: paired by its address (the code compared
    // on both, as for any pairing).
    if (s.node && s.ready.peek())
        for (const auto& link : platform::takePairLinks()) {
            auto at = link.find("a=");
            if (link.rfind("airlink://pair?", 0) != 0 || at == std::string::npos) continue;
            std::string address = link.substr(at + 2, link.find('&', at) == std::string::npos ? std::string::npos : link.find('&', at) - at - 2);
            if (!address.empty()) s.track(airlink_start_pairing_address(s.node, address.c_str()), OpKind::StartPairing);
        }
    {  // (a notification's Kabul et / Reddet; an offer answered meanwhile, or cancelled, is gone)
        std::vector<std::pair<uint64_t, bool>> answers;
        {
            std::lock_guard lock(Impl::offerAnswersMutex());
            answers = std::exchange(Impl::offerAnswers(), {});
        }
        for (auto [id, accept] : answers)
            if (std::any_of(s.prompts.peek().begin(), s.prompts.peek().end(), [&](const Prompt& p) { return p.requestId == id; })) {
                if (id & kAppPromptBit) {
                    s.answerApp(id, accept);
                    continue;
                }
                if (s.node) airlink_respond(s.node, id, accept);
                s.removePrompt(id);
            }
    }
    {
        std::lock_guard lock(s.pasteMutex);
        for (auto& n : std::exchange(s.pasteNotices, {})) s.notices.push_back(std::move(n));
    }
    std::vector<std::vector<std::string>> copied;
    {
        std::lock_guard lock(s.copiedMutex);
        copied = std::exchange(s.copied, {});
    }
    for (const auto& files : copied) s.announceCopied(files);
    if (!s.node) {
        if (!s.startAttempted && platform::config()) s.start();
        return;
    }
    while (char* raw = airlink_poll_event(s.node)) s.handle(json::Value::parse(takeString(raw)));
    s.checkProximity();
    s.syncTick();
#if defined(__ANDROID__)
    s.micLevelState.set(s.micLevelNow.load());
#else
    if (s.virtualMicOn && s.remoteAllowed.empty()) {
        platform::virtualMicStop();
        s.virtualMicOn = false;
    }
#endif
    if (int done = s.gamepadRuleDone.exchange(0)) {
        s.gamepadRuleState.set(done == 1 ? std::string() : tr("Kural kurulamadı"));
        s.fullGamepadState.set(json::Value::parse(takeString(airlink_remote_available()))["full"].boolean());
        s.gamepadRuleCurrentState.set(platform::gamepadRuleCurrent());
    }
#if !defined(__ANDROID__)
    if (!s.remoteAllowed.empty()) {
        // A phone's microphone, as the DualSense's.
        for (const auto& peer : s.remoteAllowed) {
            uint8_t* data = nullptr;
            size_t len = 0;
            if (airlink_media_take(s.node, peer.c_str(), "mic_gamepad", &data, &len)) {
                if (data && len % 2 == 0) {
                    platform::virtualMicWrite(std::vector<uint8_t>(data, data + len));
                    s.virtualMicOn = true;
                }
                airlink_free_bytes(data, len);
            }
        }
        // The game played here, for their gamepads' backgrounds: as it changes.
        if (s.ticks % 100 == 0 || s.gameNow.empty()) {
            std::string now = takeString(airlink_game_now());
            if (now != s.gameNow) {
                s.gameNow = now;
                for (const auto& peer : s.remoteAllowed) airlink_send_message(s.node, peer.c_str(), "gamepad.theme", now.c_str());
            }
        }
        json::Value out = json::Value::parse(takeString(airlink_remote_poll()));
        for (const auto& m : out.array())
            airlink_send_message(s.node, m["peer"].str().c_str(), m["kind"].str().c_str(), m["body"].dump().c_str());
        if (s.ticks % 40 == 0) s.dropGoneRemotes();
    }
#endif
    Drives::get().pump();
    Updates::get().pump();
    s.updateTransferNotes();
    s.publishApiTransfers();
    for (auto& request : platform::takePhoneAppRequests()) {
        if (s.pendingApps.empty()) s.pendingSince = nowMillis();
        s.pendingApps.push_back(std::move(request));
    }
    if (!s.pendingApps.empty()) {
        if (!s.smsPhone().empty()) {
            for (auto& [component, label] : std::exchange(s.pendingApps, {}))
                openPhoneApp(PhoneApp{.label = label.empty() ? component.substr(0, component.find('/')) : label, .component = component});
        } else if (nowMillis() - s.pendingSince > 30000) {
            // (the phone didn't come: said once, and AirLink's window shown to see why)
            s.pendingApps.clear();
            s.notices.push_back(tr("Telefon bağlı değil: uygulama açılamadı"));
#if !defined(__ANDROID__)
            kompoz::setAppWindowVisible(true);
#endif
        }
    }

    std::vector<std::vector<std::string>> uploads;
    std::vector<std::pair<std::string, std::vector<std::string>>> picked;
    std::vector<std::string> shared;
    {
        std::lock_guard lock(s.pickedMutex);
        uploads.swap(s.pickedUploads);
        picked.swap(s.picked);
        shared.swap(s.shared);
    }
    if (!shared.empty())
        s.share.update([&](std::vector<std::string>& list) { list.insert(list.end(), shared.begin(), shared.end()); });
    for (auto& [peer, paths] : picked)
        if (!paths.empty()) sendFiles(peer, paths);
    for (auto& paths : uploads)
        if (!paths.empty()) uploadToPhone(paths);
    s.syncFilesPeer();  // (the device shown went offline, or one came)
    if (!s.heldOffers.empty()) s.releaseHeldOffers();
    {
        std::vector<Impl::ThumbTask> thumbs;
        {
            std::lock_guard lock(s.thumbWork->mutex);
            thumbs.swap(s.thumbWork->done);
        }
        for (const auto& t : thumbs)
            if (s.node) airlink_send_message(s.node, t.peerId.c_str(), t.kind.c_str(), t.key.c_str());
    }
    // Reachability changes without an event (a paired device's connection drops), and the user may
    // have granted notification access in Settings meanwhile: look now and then.
    if (++s.ticks >= s.recentErrorUntilTick && s.recentError.peek()) s.recentError.set(false);
    if (s.ticks % 40 == 0) {
        s.refreshPeers();
        s.notificationAccess.set(platform::notificationAccessGranted());
        s.filesAccessState.set(platform::filesAccessGranted());
#if !defined(__ANDROID__)
        s.fullGamepadState.set(json::Value::parse(takeString(airlink_remote_available()))["full"].boolean());
        s.gamepadRuleCurrentState.set(platform::gamepadRuleCurrent());
#endif
        s.batteryRestricted.set(platform::batteryRestricted());
        s.smsAccess.set(platform::smsAccessGranted());
        s.callAccess.set(platform::callAccessGranted());
        s.screenControl.set(platform::screenControlEnabled());
        s.flingMedia.set(platform::flingMediaAccess());
    }
    if (!s.callAudioPeer.empty()) {
        auto call = s.activeCall.peek();
        if (!call || call->peerId != s.callAudioPeer) {
            platform::stopCallAudio();
            s.callAudioPeer.clear();
        } else if (platform::callAudioPhase() == platform::CallAudioPhase::Error) {
            s.callAudioPeer.clear();
        } else if (platform::callAudioPhase() == platform::CallAudioPhase::WaitingForRoute &&
                   call->route != "bluetooth" && s.ticks >= s.nextBluetoothRouteTick) {
            sendTo(s.callAudioPeer, "call.route", "{\"route\":\"bluetooth\"}");
            s.nextBluetoothRouteTick = s.ticks + 40;
        }
    }
#if (defined(__linux__) || defined(_WIN32)) && !defined(__ANDROID__)
    if (!s.playerBluetoothPeer.empty() &&
        std::chrono::steady_clock::now() >= s.playerBluetoothExpires) {
        s.playerBluetoothPeer.clear();
    }
    const bool playerCanConnect = !s.playerBluetoothPeer.empty() && s.callAudioPeer.empty();
    platform::setPlayerBluetoothPhone(playerCanConnect ? s.playerBluetoothName : std::string());
    if (s.playerBluetoothPeer.empty()) s.playerBluetoothReportedStatus.clear();
    else {
        auto status = playerCanConnect ? platform::playerBluetoothStatus() : tr("Görüşme bitince medya devam edecek");
        if (status != s.playerBluetoothReportedStatus) {
            s.playerBluetoothReportedStatus = status;
            sendTo(s.playerBluetoothPeer, "player.audio.status", "{\"status\":" + json::quote(status) + "}");
        }
    }
#endif
    if (s.ticks % 10 == 0) s.callAudioMessage.set(platform::callAudioStatus());
    // The wheel turns since the last pump, one message per window.
    for (auto& [session, w] : s.wheels) {
        char buf[160];
        std::snprintf(buf, sizeof buf, "{\"session\":%d,\"cmd\":\"scroll\",\"x\":%.4f,\"y\":%.4f,\"v\":%.2f,\"h\":%.2f}", session,
                      w.x, w.y, w.v, w.h);
        s.phoneAsk("apps.input", buf);
    }
    s.wheels.clear();
    // Accessibility gestures are short swipes. Group wheel ticks until the previous gesture
    // finishes, so rapid wheel events do not cancel each other on Android.
    if (s.screenWheelPending && s.ticks >= s.nextScreenWheelTick) {
        auto w = s.screenWheel;
        s.screenWheel = {};
        s.screenWheelPending = false;
        s.nextScreenWheelTick = s.ticks + 4;  // 200 ms at the 50 ms pump interval
        double dx = std::clamp(w.h * 0.12, -0.42, 0.42);
        double dy = std::clamp(w.v * 0.12, -0.42, 0.42);
        double cx = std::clamp(w.x, 0.05 + std::abs(dx) / 2, 0.95 - std::abs(dx) / 2);
        double cy = std::clamp(w.y, 0.05 + std::abs(dy) / 2, 0.95 - std::abs(dy) / 2);
        char buf[192];
        std::snprintf(buf, sizeof buf, "{\"type\":\"swipe\",\"x\":%.4f,\"y\":%.4f,\"x2\":%.4f,\"y2\":%.4f,\"ms\":130}",
                      cx + dx / 2, cy + dy / 2, cx - dx / 2, cy - dy / 2);
        screenInput(buf);
    }
    // Open phone apps' newest frames.
    if (!s.appWindows.peek().empty()) {
        std::string phone = s.smsPhone();
        for (const AppWindow& w : s.appWindows.peek()) {
            uint8_t* data = nullptr;
            size_t len = 0;
            if (phone.empty()) continue;
            std::string name = "app:" + std::to_string(w.session);
            if (airlink_media_take(s.node, phone.c_str(), name.c_str(), &data, &len)) {
                kompoz::ImageBitmap frame = s.decodeMedia(name, data, len);
                airlink_free_bytes(data, len);
                if (!frame.empty()) s.updateWindow(w.session, [&](AppWindow& x) { x.frame = frame; x.status = "live"; });
            }
        }
    }
    // The shared screen's newest frame.
    if (const std::string& from = s.screenPeer.peek(); !from.empty()) {
        uint8_t* data = nullptr;
        size_t len = 0;
        if (airlink_media_take(s.node, from.c_str(), "screen", &data, &len)) {
            kompoz::ImageBitmap frame = s.decodeMedia("screen", data, len);
            airlink_free_bytes(data, len);
            if (!frame.empty()) {
                s.screenFrame.set(frame);
                s.screenStatus.set("live");
            }
        }
    }
    auto playSharedAudio = [&](const std::string& from, const char* stream) {
        if (from.empty()) return;
        uint8_t* data = nullptr;
        size_t len = 0;
        if (airlink_media_take(s.node, from.c_str(), stream, &data, &len)) {
            if (data && len <= 19200 && len % 2 == 0)
                platform::playMediaAudio(std::vector<uint8_t>(data, data + len));
            airlink_free_bytes(data, len);
        }
    };
#if defined(__ANDROID__)
    if (s.desktopStatus.peek() == "live") playSharedAudio(s.desktopPeer.peek(), "desktop_audio");
#else
    if (s.screenStatus.peek() == "live") playSharedAudio(s.screenPeer.peek(), "screen_audio");
    if (!s.desktopAudioRecipient.empty()) {
        if (platform::desktopAudioCaptureFailed()) {
            setScreenShareAudio(false);
            s.notices.push_back(tr("Bilgisayarın ses çıkışı yakalanamadı"));
        } else if (auto pcm = platform::takeDesktopAudio(); !pcm.empty()) {
            sendMedia(s.desktopAudioRecipient, "desktop_audio", pcm);
        }
    }
#endif
    // A computer's screen (this phone is the viewer).
    if (const std::string& from = s.desktopPeer.peek(); !from.empty()) {
        uint8_t* data = nullptr;
        size_t len = 0;
        if (airlink_media_take(s.node, from.c_str(), "desktop", &data, &len)) {
            kompoz::ImageBitmap frame = s.decodeMedia("desktop", data, len);
            airlink_free_bytes(data, len);
            if (!frame.empty()) {
                s.desktopFrame.set(frame);
                s.desktopStatus.set("live");
            }
        }
    }
    if (s.smsRefreshAt >= 0 && s.ticks >= s.smsRefreshAt) {
        s.smsRefreshAt = -1;
        s.smsRefresh();
    }
}

bool App::ready() const { return impl_->ready.get(); }
bool App::sharingPaused() const { return impl_->sharingPaused.get(); }
bool App::recentError() const { return impl_->recentError.get(); }
std::string App::startError() const { return impl_->startError.get(); }
DeviceInfo App::me() const { return impl_->me.get(); }
std::vector<Peer> App::peers() const { return impl_->peers.get(); }

std::vector<Peer> App::pairedPeers() const {
    std::vector<Peer> out;
    for (const Peer& p : impl_->peers.get())
        if (p.paired) out.push_back(p);
    return out;
}

std::vector<Peer> App::nearbyPeers() const {
    std::vector<Peer> out;
    for (const Peer& p : impl_->peers.get())
        if (!p.paired && p.online) out.push_back(p);
    return out;
}

std::vector<Transfer> App::transfers() const { return impl_->transfers.get(); }

std::optional<Prompt> App::prompt() const {
    const auto& list = impl_->prompts.get();
    if (list.empty()) return std::nullopt;
    return list.front();
}

std::optional<OutgoingPairing> App::outgoing() const { return impl_->outgoing.get(); }
std::vector<std::string> App::share() const { return impl_->share.get(); }
std::vector<PhoneNotification> App::phoneNotifications() const { return impl_->phoneNotifications.get(); }
bool App::canShareNotifications() const { return platform::canShareNotifications(); }
bool App::notificationAccess() const { return impl_->notificationAccess.get(); }
bool App::batteryRestricted() const { return impl_->batteryRestricted.get(); }

void App::dismissPhoneNotification(const PhoneNotification& n) const {
    std::string body = "{\"key\":" + json::quote(n.key) + "}";
    airlink_send_message(impl_->node, n.peerId.c_str(), "notification.dismiss", body.c_str());
    impl_->phoneNotifications.update([&](std::vector<PhoneNotification>& list) {
        std::erase_if(list, [&](const PhoneNotification& o) { return o.peerId == n.peerId && o.key == n.key; });
    });
}

void App::replyPhoneNotification(const PhoneNotification& n, const std::string& text) const {
    if (text.empty()) return;
    std::string body = "{\"key\":" + json::quote(n.key) + ",\"text\":" + json::quote(text) + "}";
    impl_->track(airlink_send_message(impl_->node, n.peerId.c_str(), "notification.reply", body.c_str()), OpKind::SendReply);
}

void App::openNotificationAccessSettings() const { platform::openNotificationAccessSettings(); }

void App::broadcast(const std::string& kind, const std::string& bodyJson) const {
    if (!impl_->node) return;
    std::vector<std::string> targets;
    {
        std::lock_guard lock(impl_->pickedMutex);
        targets = impl_->onlinePaired;
    }
    for (const std::string& id : targets) airlink_send_message(impl_->node, id.c_str(), kind.c_str(), bodyJson.c_str());
    platform::log("broadcast " + kind + " to " + std::to_string(targets.size()) + " devices");
}

void App::sendTo(const std::string& peerId, const std::string& kind, const std::string& bodyJson) const {
    if (impl_->node) airlink_send_message(impl_->node, peerId.c_str(), kind.c_str(), bodyJson.c_str());
}

std::string App::smsPhone() const {
    for (const Peer& p : impl_->peers.get())
        if (p.paired && p.online && p.platform == "android") return p.id;
    return {};
}
std::vector<SmsThread> App::smsThreads() const { return impl_->smsThreads.get(); }
std::optional<SmsThread> App::smsOpenThread() const { return impl_->smsOpen.get(); }
std::vector<SmsMessage> App::smsMessages() const { return impl_->smsMessages.get(); }
std::string App::smsError() const { return impl_->smsError.get(); }
bool App::smsLoading() const { return impl_->smsLoading.get(); }
bool App::canShareSms() const { return platform::canShareSms(); }
bool App::smsAccess() const { return impl_->smsAccess.get(); }

void App::requestSmsThreads() const { impl_->smsAsk("sms.threads_request", "{}"); }

void App::openSmsThread(const SmsThread& thread) const {
    impl_->smsOpen.set(thread);
    // Read here: its badge goes, and the phone marks it read too.
    if (thread.unread > 0) {
        impl_->smsThreads.update([&](std::vector<SmsThread>& list) {
            for (auto& t : list)
                if (t.threadId == thread.threadId) t.unread = 0;
        });
        impl_->phoneAsk("sms.mark_read", "{\"thread_id\":" + std::to_string(thread.threadId) + ",\"address\":" + json::quote(thread.address) +
                                             ",\"name\":" + json::quote(thread.name) + "}");
    }
    impl_->smsMessages.set({});
    impl_->smsAsk("sms.thread_request", "{\"thread_id\":" + std::to_string(thread.threadId) + "}");
}

void App::closeSmsThread() const {
    impl_->smsOpen.set(std::nullopt);
    impl_->smsMessages.set({});
}

void App::sendSms(const std::string& address, const std::string& text) const {
    if (address.empty() || text.empty()) return;
    impl_->smsAsk("sms.send", "{\"address\":" + json::quote(address) + ",\"text\":" + json::quote(text) + "}");
    // Shown at once; the phone's own record replaces it when the conversation is asked again.
    impl_->smsMessages.update([&](std::vector<SmsMessage>& list) {
        list.push_back(SmsMessage{.id = -1, .body = text, .date = int64_t(std::time(nullptr)) * 1000, .outgoing = true});
    });
}

void App::requestSmsAccess() const { platform::requestSmsAccess(); }

std::vector<ContactMatch> App::contactResults() const { return impl_->contactResults.get(); }
std::vector<ContactMatch> App::phoneContacts() const { return impl_->phoneContacts.get(); }
bool App::phoneContactsLoading() const { return impl_->phoneContactsLoading.get(); }
bool App::phoneContactsHasMore() const { return impl_->phoneContactsHasMore.get(); }
std::string App::phoneContactsError() const { return impl_->phoneContactsError.get(); }

std::optional<IncomingCall> App::incomingCall() const { return impl_->incomingCall.get(); }
std::vector<CallEntry> App::callLog() const { return impl_->callLog.get(); }
bool App::callLogLoading() const { return impl_->callLogLoading.get(); }
bool App::callLogHasMore() const { return impl_->callLogHasMore.get(); }
std::string App::callsError() const { return impl_->callsError.get(); }
bool App::canShareCalls() const { return platform::canShareCalls(); }
bool App::callAccess() const { return impl_->callAccess.get(); }
void App::requestCallAccess() const { platform::requestCallAccess(); }
void App::requestCallLog() const { impl_->requestCallLog(); }
void App::loadMoreCallLog() const { impl_->loadMoreCallLog(); }

void App::requestContacts(const std::string& query) const {
    impl_->phoneContactsQuery = query;
    impl_->phoneContactsPeer = impl_->smsPhone();
    impl_->phoneContactsOffset = 0;
    impl_->phoneContacts.set({});
    impl_->phoneContactsHasMore.set(false);
    impl_->phoneContactsError.set({});
    impl_->phoneContactsLoading.set(!impl_->phoneContactsPeer.empty());
    if (!impl_->phoneContactsPeer.empty()) {
        std::string body = "{\"query\":" + json::quote(query) + ",\"offset\":0}";
        sendTo(impl_->phoneContactsPeer, "contacts.list", body);
    }
}

void App::loadMoreContacts() const {
    if (impl_->phoneContactsPeer.empty() || impl_->phoneContactsLoading.peek() || !impl_->phoneContactsHasMore.peek()) return;
    impl_->phoneContactsLoading.set(true);
    std::string body = "{\"query\":" + json::quote(impl_->phoneContactsQuery) +
                       ",\"offset\":" + std::to_string(impl_->phoneContactsOffset) + "}";
    sendTo(impl_->phoneContactsPeer, "contacts.list", body);
}

void App::answerCall() const {
    if (auto call = impl_->incomingCall.peek()) sendTo(call->peerId, "call.answer", "{}");
    impl_->incomingCall.set(std::nullopt);
}

void App::answerCallOnComputer() const {
    if (auto c = impl_->incomingCall.peek()) impl_->callAudioOnAnswer = c->peerId;
    answerCall();
}

void App::rejectCall() const {
    if (auto call = impl_->incomingCall.peek()) sendTo(call->peerId, "call.reject", "{}");
    impl_->incomingCall.set(std::nullopt);
}

void App::dismissCall() const { impl_->incomingCall.set(std::nullopt); }

std::optional<ActiveCall> App::activeCall() const { return impl_->activeCall.get(); }

std::string App::screenPeer() const { return impl_->screenPeer.get(); }
std::string App::screenStatus() const { return impl_->screenStatus.get(); }
kompoz::ImageBitmap App::screenFrame() const { return impl_->screenFrame.get(); }
bool App::canShareScreen() const { return platform::canShareScreen(); }
bool App::screenControl() const { return impl_->screenControl.get(); }
void App::openScreenControlSettings() const { platform::openScreenControlSettings(); }

std::string App::desktopPeer() const { return impl_->desktopPeer.get(); }
std::string App::desktopStatus() const { return impl_->desktopStatus.get(); }
kompoz::ImageBitmap App::desktopFrame() const { return impl_->desktopFrame.get(); }
std::optional<DesktopRequest> App::desktopRequest() const { return impl_->desktopRequest.get(); }
std::string App::desktopViewer() const { return impl_->desktopViewer.get(); }
bool App::canShareDesktop() const { return airlink_desktop_supported(); }

bool App::screenShareAudio() const { return impl_->screenShareAudio.get(); }

bool App::pauseScreenAudioDuringMusic() const {
    return impl_->pauseScreenAudioDuringMusic.get();
}

void App::setPauseScreenAudioDuringMusic(bool on) const {
    impl_->pauseScreenAudioDuringMusic.set(on);
    if (auto cfg = platform::config(); cfg && !cfg->dataDir.empty())
        std::ofstream(cfg->dataDir + "/pause-screen-audio-during-music") << on;
    platform::setPauseScreenAudioDuringMusic(on);
}

void App::screenShareAudioFailed() const {
    impl_->screenShareAudio.set(false);
    impl_->notices.push_back(tr("Ekran paylaşımı için medya sesi alınamadı"));
}

void App::setScreenShareAudio(bool on) const {
    impl_->screenShareAudio.set(on);
#if defined(__ANDROID__)
    platform::setScreenShareAudio(on);
#else
    impl_->updateDesktopAudio();
#endif
}

void App::startDesktop(const std::string& peerId) const {
    if (!impl_->node || peerId.empty()) return;
    impl_->closeDesktop();
    impl_->noteComputer(peerId);
    impl_->desktopPeer.set(peerId);
    impl_->desktopStatus.set("asking");
    // Sized for a phone: its screen is about this wide; fewer frames keep it smooth on Wi-Fi.
    sendTo(peerId, "desktop.start", "{\"max_width\":1600,\"fps\":15}");
}

void App::stopDesktop() const {
    std::string peer = impl_->desktopPeer.peek();
    if (!peer.empty()) sendTo(peer, "desktop.stop", "{}");
    impl_->closeDesktop();
}

void App::desktopInput(const std::string& bodyJson) const {
    std::string peer = impl_->desktopPeer.peek();
    if (!peer.empty() && !bodyJson.empty()) sendTo(peer, "desktop.input", bodyJson);
}

void App::answerDesktop(bool accept) const {
    auto request = impl_->desktopRequest.peek();
    impl_->desktopRequest.set(std::nullopt);
    if (!request || !impl_->node) return;
    if (!accept) return impl_->sendDesktop(request->peerId, "desktop.stopped", "{\"reason\":\"declined\"}");
    impl_->track(airlink_desktop_start(impl_->node, request->peerId.c_str(), request->options.c_str()), OpKind::DesktopShare);
}

void App::endDesktopShare() const {
    setScreenShareAudio(false);
    if (impl_->node) airlink_desktop_stop(impl_->node, nullptr, "user");
    impl_->desktopViewer.set({});
}

bool App::canFling() const { return platform::canFling(); }
bool App::flingEnabled() const { return impl_->flingOn.get(); }
bool App::flingMediaAccess() const { return impl_->flingMedia.get(); }
void App::requestFlingMediaAccess() const { platform::requestFlingMediaAccess(); }

std::string App::flingTarget() const {
    impl_->peers.get();  // subscribes: the target changes as devices come and go
    return impl_->flingTarget();
}

void App::setFlingEnabled(bool on) const {
    platform::setFlingEnabled(on);
    impl_->flingOn.set(on);
    impl_->updateFlingListening();
}

bool App::fling(const std::string& clipboardText) const {
    std::string target = impl_->flingTarget();
    if (target.empty()) {
        impl_->notices.push_back(tr("Fırlatma için çevrimiçi bir bilgisayar yok"));
        return false;
    }
    std::string name = impl_->peerNameOf(target);
    if (auto files = impl_->share.peek(); !files.empty()) {
        impl_->share.set({});
        sendFiles(target, files);
        impl_->notices.push_back(trf("{} dosya {} cihazına fırlatıldı", files.size(), name));
        return true;
    } else if (!clipboardText.empty()) {
        sendClipboard(target, clipboardText);
        return true;
    } else {
        impl_->notices.push_back(tr("Gönderilecek bir şey yok: dosya paylaşın ya da metin kopyalayın"));
        return false;
    }
}

std::string App::flingPendingShare() const {
    auto files = impl_->share.peek();
    if (files.empty()) return {};
    impl_->share.set({});
    return flingFiles(files);
}

std::string App::flingFiles(const std::vector<std::string>& paths) const {
    std::string target = impl_->flingTarget();
    if (target.empty()) return tr("Fırlatma için çevrimiçi bir bilgisayar yok");
    if (paths.empty()) return tr("Gönderilecek dosya okunamadı");
    sendFiles(target, paths);
    std::string message = trf("{} dosya {} cihazına fırlatıldı", paths.size(), impl_->peerNameOf(target));
    impl_->notices.push_back(message);
    return message;
}

std::string App::flingText(const std::string& text) const {
    std::string target = impl_->flingTarget();
    if (target.empty()) return tr("Fırlatma için çevrimiçi bir bilgisayar yok");
    if (text.empty()) return {};
    sendClipboard(target, text);
    return trf("Metin {} cihazının panosuna gönderildi", impl_->peerNameOf(target));
}

std::string App::apiCheck(const std::string& deviceId) const {
    std::string error;
    impl_->apiTarget(deviceId, error);
    return error;
}

std::string App::apiSendFiles(const std::string& deviceId, const std::vector<std::string>& paths, bool fromFling) const {
    std::string error;
    std::string target = impl_->apiTarget(deviceId, error);
    if (target.empty()) return "error:" + error;
    if (paths.empty()) return "error:read_failed";
    static const char* hex = "0123456789abcdef";
    std::random_device random;
    std::string transferId;
    for (int i = 0; i < 16; ++i) transferId += hex[random() % 16];
    Impl::ApiTransfer followed{.device = target};
    std::string list = "[";
    // The files as the core sends them (collect_files): a folder's files by name, depth first,
    // under the folder's own name; links and special files left out.
    std::function<void(const std::filesystem::path&, const std::string&)> walk =
        [&](const std::filesystem::path& dir, const std::string& rel) {
            std::error_code ec;
            std::vector<std::filesystem::directory_entry> entries;
            for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) entries.push_back(*it);
            std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.path().filename() < b.path().filename(); });
            for (const auto& e : entries) {
                auto u = e.path().filename().u8string();
                std::string child = rel + "/" + std::string(u.begin(), u.end());
                if (e.is_symlink(ec)) continue;
                if (e.is_directory(ec)) walk(e.path(), child);
                else if (e.is_regular_file(ec)) followed.files.emplace_back(child, int64_t(e.file_size(ec)));
            }
        };
    for (const auto& p : paths) {
        list += (list.size() > 1 ? "," : "") + json::quote(p);
        std::error_code ec;
        auto path = std::filesystem::path(std::u8string(p.begin(), p.end()));
        auto u = path.filename().u8string();
        std::string name(u.begin(), u.end());
        if (std::filesystem::is_directory(path, ec)) {
            walk(path, name);
            continue;
        }
        auto size = std::filesystem::file_size(path, ec);
        followed.files.emplace_back(name, ec ? 0 : int64_t(size));
    }
    list += "]";
    impl_->noteComputer(target);
    impl_->apiTransfers[transferId] = std::move(followed);
    impl_->apiStarted.insert(transferId);
    impl_->track(airlink_send_files_as(impl_->node, target.c_str(), list.c_str(), transferId.c_str()), OpKind::SendFiles);
    std::string note;
    if (fromFling) {
        note = trf("{} dosya {} cihazına fırlatıldı", paths.size(), impl_->peerNameOf(target));
        impl_->notices.push_back(note);
    }
    return transferId + "\n" + note;
}

void App::apiCancel(const std::string& transferId) const {
    if (impl_->node) airlink_cancel_transfer(impl_->node, transferId.c_str());
}

bool App::canUseAdvancedMode() const { return platform::canUseAdvancedMode(); }
bool App::advancedReady() const { return impl_->advancedReady.get(); }
std::string App::advancedStatus() const { return impl_->advancedStatus.get(); }
std::string App::advancedPort() const { return impl_->advancedPort.get(); }

void App::setAdvancedPort(const std::string& port) const {
    impl_->advancedPort.set(port);
    impl_->advancedReady.set(false);
    auto cfg = platform::config();
    if (!cfg || cfg->dataDir.empty()) return;
    std::filesystem::path path = std::filesystem::path(cfg->dataDir) / "adb" / "connect-port";
    if (port.empty()) {
        std::error_code error;
        std::filesystem::remove(path, error);
    } else if (parseAdbPort(port)) {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (!error) std::ofstream(path) << port;
    }
}

void App::startAdvancedSetup() const {
    impl_->advancedStatus.set(tr("Bildirimdeki alana eşleme kodunu yazın…"));
    platform::startAdvancedSetup();
}

void App::advancedPair(const std::string& code) const {
    if (!impl_->node) return;
    size_t colon = code.find(':');
    std::string pairingCode = code.substr(0, colon);
    std::string portText = colon == std::string::npos ? std::string() : code.substr(colon + 1);
    auto port = parseAdbPort(portText);
    if (!port || (colon != std::string::npos && *port == 0)) {
        impl_->advancedStatus.set(tr("Eşleme portu 1–65535 arasında olmalı"));
        return platform::advancedSetupResult(false, tr("Eşleme portu geçersiz"));
    }
    impl_->advancedStatus.set(tr("Eşleniyor…"));
    impl_->track(airlink_adb_pair_port(impl_->node, impl_->adbDir().c_str(), pairingCode.c_str(), *port), OpKind::AdbPair);
}

void App::startHelper(const std::string& command) const {
    if (!impl_->node) return platform::helperStarted(false, "not started");
    auto port = parseAdbPort(impl_->advancedPort.peek());
    if (!port) return platform::helperStarted(false, tr("Kablosuz hata ayıklama portu geçersiz"));
    impl_->track(airlink_adb_shell_port(impl_->node, impl_->adbDir().c_str(), command.c_str(), *port), OpKind::AdbHelper);
}

std::vector<PhoneApp> App::phoneApps() const { return impl_->phoneApps.get(); }
bool App::phoneAppsLoading() const { return impl_->phoneAppsLoading.get(); }
std::vector<AppWindow> App::appWindows() const { return impl_->appWindows.get(); }

void App::requestPhoneApps() const {
    if (impl_->smsPhone().empty()) return;
    impl_->phoneAppsLoading.set(true);
    impl_->phoneAsk("apps.list", "{}");
}

void App::openPhoneApp(const PhoneApp& app) const {
    for (const AppWindow& w : impl_->appWindows.peek())
        if (w.component == app.component) return showAppWindow(w.session);
    int session = impl_->nextSession++;
    impl_->appWindows.update([&](std::vector<AppWindow>& list) {
        list.push_back(AppWindow{.session = session, .label = app.label, .component = app.component, .status = "starting"});
    });
    impl_->phoneAsk("apps.open", "{\"session\":" + std::to_string(session) + ",\"component\":" + json::quote(app.component) +
                                     ",\"width\":720,\"height\":1560,\"dpi\":320,\"fps\":24,\"quality\":70,\"codec\":\"h264\"}");
}

bool App::canMakeAppShortcuts() const { return platform::canMakeAppShortcuts(); }

void App::makeAppShortcut(const PhoneApp& app, bool onDesktop) const {
    std::string error = platform::makePhoneAppShortcut(app.label, app.component, app.iconPng, onDesktop);
    impl_->notices.push_back(!error.empty()        ? trf("Kısayol oluşturulamadı: {}", error)
                             : onDesktop           ? trf("{} masaüstüne eklendi", app.label)
                                                   : trf("{} uygulama menüsüne eklendi", app.label));
}

void App::closeAppWindow(int session) const {
    impl_->phoneAsk("apps.close", "{\"session\":" + std::to_string(session) + "}");
    impl_->removeWindow(session);
}

void App::showAppWindow(int session) const {
    impl_->updateWindow(session, [](AppWindow& w) { ++w.frontRequests; });
}

void App::appWheel(int session, double x, double y, double h, double v) const {
    Impl::Wheel& w = impl_->wheels[session];
    w.x = x;
    w.y = y;
    w.h += h;
    w.v += v;
}

void App::appInput(int session, const std::string& bodyJson) const {
    if (bodyJson.empty()) return;
    // {"cmd":...} + the session
    std::string body = "{\"session\":" + std::to_string(session) + "," + bodyJson.substr(1);
    impl_->phoneAsk("apps.input", body);
}

void App::advancedTest() const {
    if (!impl_->node) return;
    auto port = parseAdbPort(impl_->advancedPort.peek());
    if (!port) return impl_->advancedStatus.set(tr("Kablosuz hata ayıklama portu 1–65535 arasında olmalı"));
    impl_->advancedStatus.set(tr("Kablosuz hata ayıklamaya bağlanılıyor…"));
    impl_->track(airlink_adb_shell_port(impl_->node, impl_->adbDir().c_str(), "id", *port), OpKind::AdbTest);
}

void App::startScreen(const std::string& peerId) const {
    if (!impl_->node) return;
    impl_->screenStopPeer.clear();
    impl_->screenPeer.set(peerId);
    impl_->screenStatus.set("asking");
    impl_->screenFrame.set(kompoz::ImageBitmap());
    const std::string body = R"({"quality":60,"codec":"h264"})";
    impl_->track(airlink_send_message(impl_->node, peerId.c_str(), "screen.start", body.c_str()),
                 OpKind::ScreenStart);
}

bool App::audioAutoConnect() const { return impl_->phoneAudioAutoConnect.get(); }

void App::setAudioAutoConnect(bool on) const {
#if defined(__ANDROID__)
    auto& s = *impl_;
    s.phoneAudioAutoConnect.set(on);
    if (auto cfg = platform::config(); cfg && !cfg->dataDir.empty())
        std::ofstream(cfg->dataDir + "/audio-auto-connect") << on;
    if (s.phoneCallAudioEnabled.peek() && !s.phoneCallAudioPeer.empty())
        sendTo(s.phoneCallAudioPeer, "call.audio_share", on ? R"({"on":true})" : R"({"on":false})");
#else
    (void)on;
#endif
}

void App::shareCurrentCallAudio() const {
#if defined(__ANDROID__)
    if (impl_->phoneCallAudioEnabled.peek() && !impl_->phoneCallAudioPeer.empty())
        sendTo(impl_->phoneCallAudioPeer, "call.audio_share", R"({"on":true,"once":true})");
#endif
}

void App::setPlayerAudioStatus(const std::string& status) const {
    if (impl_->mediaAudioEnabled.peek()) impl_->mediaAudioMessage.set(status);
}

bool App::mediaAudioEnabled() const { return impl_->mediaAudioEnabled.get(); }
std::string App::mediaAudioStatus() const { return impl_->mediaAudioMessage.get(); }
std::string App::mediaAudioTarget() const { return impl_->mediaAudioTarget.get(); }
void App::setMediaAudioTarget(const std::string& peerId) const {
    if (impl_->mediaAudioEnabled.peek()) setMediaAudioEnabled(false);
#if defined(__ANDROID__)
    if (impl_->phoneCallAudioEnabled.peek()) stopCallAudio();
#endif
    impl_->mediaAudioTarget.set(peerId);
    impl_->audioSettingsFor.clear();
    impl_->applyAudioSettings();
}
void App::chooseMediaAudioPlayers() const { platform::chooseMediaAudioPlayers(); }
bool App::canPlayMediaAudio() const { return impl_->mediaAudioSupported; }

void App::setMediaAudioEnabled(bool on) const {
#if defined(__ANDROID__)
    const std::string peer = on ? (impl_->mediaAudioTarget.peek().empty() ? impl_->computerTarget() : impl_->mediaAudioTarget.peek())
                                : impl_->mediaAudioPeer;
    if (on) {
        const auto& peers = impl_->peers.peek();
        if (std::none_of(peers.begin(), peers.end(), [&](const Peer& p) {
                return p.id == peer && p.paired && p.online && (p.platform == "linux" || p.platform == "windows");
            })) {
            impl_->notices.push_back(tr("Bluetooth oynatıcı sesi için çevrimiçi Linux veya Windows bilgisayarı seçin"));
            return;
        }
    }
    impl_->mediaAudioEnabled.set(on);
    impl_->mediaAudioPeer = on ? peer : std::string();
    impl_->mediaAudioMessage.set(on ? tr("Seçili oynatıcıların oynatması bekleniyor") : "");
    platform::setPlayerAudioTarget(impl_->mediaAudioPeer);
#else
    (void)on;
#endif
}

void App::stopScreen() const {
    std::string peer = impl_->screenPeer.peek();
    if (!peer.empty()) {
        impl_->screenStopPeer = peer;
        sendTo(peer, "screen.stop", "{}");
    }
    impl_->closeScreen();
}

void App::screenInput(const std::string& bodyJson) const {
    platform::log("screen input: " + (bodyJson.empty() ? std::string("(outside the image)") : bodyJson));
    std::string peer = impl_->screenPeer.peek();
    if (!peer.empty() && !bodyJson.empty()) sendTo(peer, "screen.input", bodyJson);
}

void App::screenWheel(double x, double y, double h, double v) const {
    if (impl_->screenPeer.peek().empty()) return;
    auto& w = impl_->screenWheel;
    w.x = x;
    w.y = y;
    w.h += h;
    w.v += v;
    impl_->screenWheelPending = true;
}

void App::sendMedia(const std::string& peerId, const std::string& name, const std::vector<uint8_t>& frame) const {
    if (impl_->node) airlink_media_send(impl_->node, peerId.c_str(), name.c_str(), frame.data(), frame.size());
}

void App::stopMedia(const std::string& peerId, const std::string& name) const {
    if (impl_->node) airlink_media_stop(impl_->node, peerId.c_str(), name.c_str());
}

void App::callControl(const std::string& kind, const std::string& bodyJson) const {
    if (auto call = impl_->activeCall.peek()) sendTo(call->peerId, kind, bodyJson);
}

bool App::canBridgeCallAudio() const { return impl_->callAudioSupported; }
bool App::callAudioOn() const {
#if defined(__ANDROID__)
    return impl_->phoneCallAudioEnabled.get();
#else
    return !impl_->callAudioPeer.empty();
#endif
}
std::string App::callAudioStatus() const { return impl_->callAudioMessage.get(); }

void App::startCallAudio() const {
#if defined(__ANDROID__)
    const std::string peer = impl_->mediaAudioTarget.peek().empty() ? impl_->computerTarget() : impl_->mediaAudioTarget.peek();
    if (peer.empty()) return;
    impl_->phoneCallAudioEnabled.set(true);
    impl_->phoneCallAudioPeer = peer;
    if (impl_->phoneAudioAutoConnect.peek())
        sendTo(peer, "call.audio_share", R"({"on":true})");
    return;
#endif
    auto call = impl_->activeCall.peek();
    if (!impl_->callAudioSupported || !call) return;
    impl_->callAudioPeer = call->peerId;
    impl_->nextBluetoothRouteTick = impl_->ticks;
    platform::startCallAudio(impl_->peerNameOf(call->peerId));
    impl_->callAudioMessage.set(tr("Bluetooth telefona bağlanıyor"));
}

void App::stopCallAudio() const {
#if defined(__ANDROID__)
    impl_->phoneCallAudioEnabled.set(false);
    const std::string peer = std::exchange(impl_->phoneCallAudioPeer, {});
    if (!peer.empty()) sendTo(peer, "call.audio_share", "{\"on\":false}");
    return;
#endif
    platform::stopCallAudio();
    impl_->callAudioPeer.clear();
    if (auto call = impl_->activeCall.peek()) {
        const bool earpiece = std::find(call->routes.begin(), call->routes.end(), "earpiece") != call->routes.end();
        callControl("call.route", earpiece ? "{\"route\":\"earpiece\"}" : "{\"route\":\"speaker\"}");
    }
}

void App::dial(const std::string& number) const {
    if (number.empty()) return;
    impl_->phoneAsk("call.dial", "{\"number\":" + json::quote(number) + "}");
}

void App::searchContacts(const std::string& query) const {
    impl_->contactQuery = query;
    if (query.empty()) return impl_->contactResults.set({});
    std::string phone = impl_->smsPhone();
    if (!impl_->node || phone.empty()) return;
    std::string body = "{\"query\":" + json::quote(query) + "}";
    airlink_send_message(impl_->node, phone.c_str(), "contacts.search", body.c_str());
}

void App::shareTo(const std::string& peerId) const {
    auto paths = impl_->share.peek();
    impl_->share.set({});
    if (!paths.empty()) sendFiles(peerId, paths);
}

void App::cancelShare() const { impl_->share.set({}); }

std::string App::peerName(const std::string& id) const {
    for (const Peer& p : impl_->peers.get())
        if (p.id == id) return p.name;
    return id.substr(0, 8);
}

std::vector<std::string> App::takeNotices() const { return std::exchange(impl_->notices, {}); }
std::vector<std::string> App::takeIncomingClipboard() const {
    auto list = std::exchange(impl_->incomingClipboard, {});
    if (!list.empty()) impl_->lastClipboard = list.back();  // set here: not to be sent back
    return list;
}

bool App::incomingClipboardSecret() const { return impl_->lastClipboardSensitive; }

std::optional<std::string> App::takePasteText() const {
    auto& s = *impl_;
    if (s.pasteTextAsked == 0) return std::nullopt;
    s.pasteTextAsked = 0;
    // (the shortcut's own Ctrl+V, with its Alt still held, may come back as the shortcut)
    if (nowMillis() - s.pasteTextAt < 1500) return std::nullopt;
    if (s.lastIncomingText.empty()) {
        s.notices.push_back(tr("Yapıştırılacak bir şey yok"));
        return std::nullopt;
    }
    s.pasteTextAt = nowMillis();
    s.lastClipboard = s.lastIncomingText;  // (not to be sent back)
    s.lastClipboardSensitive = s.lastIncomingSecret;
    return s.lastIncomingText;
}

void App::pasteKeys(const std::string& text) const {
    bool secret = impl_->lastIncomingSecret;
    std::thread([text, secret] {
        // (Windows: the window's clipboard may think it holds this already, having been given it
        // when it came, and leave the clipboard as another app since set it)
        platform::setClipboardNow(text, secret);
        Impl::pressCtrl("v");
    }).detach();
}

void App::syncClipboard(const std::string& text, bool sensitive) const {
    auto& s = *impl_;
    if (!s.node || text.empty() || text == s.lastClipboard) return;
    s.lastClipboard = text;
    s.lastClipboardSensitive = sensitive;
    // The first reading is what was there already, not a copy: not sent. A password still asks: on
    // Android the clipboard is read only with the app in front, so a fresh copy can be the first.
    bool first = !std::exchange(s.clipboardSeen, true);
    // (off: copies stay here; the Pano buttons and the panel's Ctrl+V still send them)
    // (each trusted device's own setting, else Settings')
    auto takes = [&](const Peer& p) { return p.paired && p.online && p.autoAccept && s.deviceFlag(p.id, "clipboard"); };
    if (std::none_of(s.peers.peek().begin(), s.peers.peek().end(), takes)) return;
    if (first && !(sensitive && s.passwordPrivacy.peek())) return;
    if (sensitive && s.passwordPrivacy.peek()) {
        // A password: to the trusted devices only after a yes.
        bool anyTrusted = std::any_of(s.peers.peek().begin(), s.peers.peek().end(), takes);
        if (!anyTrusted) return;
        s.pendingPassword = text;
        s.passwordPending.set(true);
        platform::askSendPassword([](bool send) { App::get().answerPasswordSend(send); });
        return;
    }
    s.sendToTrusted(text, sensitive);
}

bool App::batteryAlerts() const { return impl_->batteryAlerts.get(); }
void App::setBatteryAlerts(bool on) const {
    impl_->batteryAlerts.set(on);
    if (auto path = impl_->settingPath("battery-alerts"); !path.empty()) std::ofstream(path) << (on ? 1 : 0);
}
bool App::proximityLock() const { return impl_->proximityLock.get(); }
int App::proximityDelay() const { return impl_->proximityDelay.get(); }
void App::setProximityLock(bool on, int delaySeconds) const {
    auto& s = *impl_;
    s.proximityLock.set(on);
    s.proximityDelay.set(std::max(10, delaySeconds));
    s.proximityArmed = false;  // (armed again as a phone is seen)
    s.phoneGoneAt = 0;
    if (auto path = s.settingPath("proximity-lock"); !path.empty()) std::ofstream(path) << (on ? 1 : 0) << " " << s.proximityDelay.peek();
}
DeviceSettings App::deviceSettings(const std::string& peerId) const {
    auto& s = *impl_;
    s.deviceSettingsChanges.get();  // (read again as they change)
    return DeviceSettings{.clipboard = s.deviceFlag(peerId, "clipboard"),
                          .batteryAlerts = s.deviceFlag(peerId, "battery_alerts"),
                          .proximityLock = s.deviceFlag(peerId, "proximity_lock"),
                          .audioAutoConnect = s.deviceFlag(peerId, "audio_auto_connect"),
                          .callAudio = s.deviceFlag(peerId, "call_audio"),
                          .screenAudio = s.deviceFlag(peerId, "screen_audio"),
                          .pauseScreenAudio = s.deviceFlag(peerId, "pause_screen_audio"),
                          .mediaAudio = s.deviceFlag(peerId, "media_audio"),
                          .fling = s.deviceFlag(peerId, "fling"),
                          .advanced = s.deviceFlag(peerId, "advanced")};
}

void App::saveDeviceSettings(const std::string& peerId, const DeviceSettings& d) const {
    auto& s = *impl_;
    // Kept only where they differ from Settings': the rest go on following it.
    std::map<std::string, bool> flags;
    auto keep = [&](const char* key, bool on) {
        if (on != s.defaultFlag(key)) flags[key] = on;
    };
    keep("clipboard", d.clipboard);
    keep("battery_alerts", d.batteryAlerts);
    keep("proximity_lock", d.proximityLock);
    keep("audio_auto_connect", d.audioAutoConnect);
    keep("call_audio", d.callAudio);
    keep("screen_audio", d.screenAudio);
    keep("pause_screen_audio", d.pauseScreenAudio);
    keep("media_audio", d.mediaAudio);
    keep("fling", d.fling);
    keep("advanced", d.advanced);
    if (flags.empty()) s.deviceOverrides.erase(peerId);
    else s.deviceOverrides[peerId] = std::move(flags);
    s.saveDeviceSettings();
    s.deviceSettingsChanges.set(s.deviceSettingsChanges.peek() + 1);
    s.updateFlingListening();
    s.audioSettingsFor.clear();
    s.applyAudioSettings();
    s.checkProximity();
}

void App::chooseDevicePlayers(const std::string& peerId) const { platform::chooseMediaAudioPlayers(peerId); }

void App::dismissAllPhoneNotifications() const {
    for (const PhoneNotification& n : impl_->phoneNotifications.peek()) {
        std::string body = "{\"key\":" + json::quote(n.key) + "}";
        airlink_send_message(impl_->node, n.peerId.c_str(), "notification.dismiss", body.c_str());
    }
    impl_->phoneNotifications.set({});
}

bool App::clipboardAutoSend() const { return impl_->clipboardAutoSend.get(); }
void App::setClipboardAutoSend(bool on) const {
    impl_->clipboardAutoSend.set(on);
    if (auto path = impl_->settingPath("clipboard-auto-send"); !path.empty()) std::ofstream(path) << (on ? 1 : 0);
}
bool App::filesGrid() const { return impl_->filesGrid.get(); }
void App::setFilesGrid(bool grid) const {
    impl_->filesGrid.set(grid);
    if (auto path = impl_->settingPath("files-layout"); !path.empty()) std::ofstream(path) << (grid ? "grid" : "list");
}
bool App::passwordPrivacy() const { return impl_->passwordPrivacy.get(); }
void App::setPasswordPrivacy(bool on) const {
    impl_->passwordPrivacy.set(on);
    if (auto path = impl_->settingPath("password-privacy"); !path.empty()) std::ofstream(path) << (on ? 1 : 0);
}
bool App::passwordPending() const { return impl_->passwordPending.get(); }
void App::answerPasswordSend(bool send) const {
    auto& s = *impl_;
    if (!s.passwordPending.peek()) return;  // (answered already: the dialog or the notification)
    s.passwordPending.set(false);
    platform::passwordAnswered();
    std::string text = std::exchange(s.pendingPassword, {});
    if (send && !text.empty()) s.sendToTrusted(text, true);
}
void App::dropPasswords() const {
    impl_->clipboardHistory.update([](std::vector<ClipboardItem>& list) {
        std::erase_if(list, [](const ClipboardItem& item) { return item.sensitive; });
    });
}
void App::copiedClipboardItem(int64_t id) const {
    impl_->clipboardHistory.update([&](std::vector<ClipboardItem>& list) {
        std::erase_if(list, [&](const ClipboardItem& item) { return item.id == id && item.sensitive; });
    });
}

void App::setTrusted(const std::string& peerId, bool on) const {
    if (!impl_->node) return;
    if (airlink_set_auto_accept(impl_->node, peerId.c_str(), on)) impl_->refreshPeers();
}

void App::pair(const std::string& peerId) const {
    impl_->track(airlink_start_pairing(impl_->node, peerId.c_str()), OpKind::StartPairing);
}

void App::openQrScanner() const { platform::openQrScanner(); }

PhoneNetworkInfo App::phoneNetwork() const { return impl_->phoneNet.get(); }

void App::openPhoneNetwork() const {
    impl_->phoneNet.set(PhoneNetworkInfo{.state = 1});
    impl_->phoneNetPolling = true;
    impl_->phoneNetPolled = 0;
    platform::startPhoneNetwork();
}

void App::closePhoneNetwork() const {
    platform::stopPhoneNetwork();
    impl_->phoneNetPolling = true;  // (until it says closed)
    impl_->phoneNetPolled = 0;
    impl_->phoneNet.set(PhoneNetworkInfo{});
}

bool App::canJoinPhoneNetwork() const {
    static const bool can = platform::canJoinWifi();  // (asked once: a Wi-Fi adapter rarely comes or goes)
    return can;
}

JoinNetworkInfo App::joinNetwork() const { return impl_->joinNet.get(); }

void App::joinPhoneNetwork(const std::string& ssid, const std::string& password) const {
    if (ssid.empty()) return;
    impl_->joinNet.set(JoinNetworkInfo{.state = 1});
    std::weak_ptr<Impl> weak = impl_;
    platform::joinWifi(ssid, password, [weak](std::string gateway, std::string error) {
        if (auto s = weak.lock()) {
            std::lock_guard lock(s->joinedMutex);
            s->joined = std::make_pair(std::move(gateway), std::move(error));
        }
    });
}

void App::leavePhoneNetwork() const {
    platform::leaveWifi();
    impl_->joinNet.set(JoinNetworkInfo{});
}

std::string App::pairLink() const {
    std::string address = platform::localAddress();
    DeviceInfo me = impl_->me.peek();
    if (address.empty() || me.port == 0) return {};
    std::string name;
    for (unsigned char c : me.name) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') name += char(c);
        else {
            char hex[4];
            std::snprintf(hex, sizeof hex, "%%%02X", c);
            name += hex;
        }
    }
    return "airlink://pair?a=" + address + ":" + std::to_string(me.port) + "&n=" + name;
}

void App::pairAddress(const std::string& address) const {
    if (impl_->node && !address.empty())
        impl_->track(airlink_start_pairing_address(impl_->node, address.c_str()), OpKind::StartPairing);
}

void App::confirmOutgoing(bool accept) const {
    auto current = impl_->outgoing.peek();
    if (!current) return;
    impl_->track(airlink_confirm_pairing(impl_->node, current->pairing, accept), OpKind::ConfirmPairing);
    if (accept) {
        current->waitingForPeer = true;
        impl_->outgoing.set(current);
    } else {
        impl_->outgoing.set(std::nullopt);
    }
}

void App::notice(const std::string& text) const { impl_->notices.push_back(text); }

void App::respond(uint64_t requestId, bool accept) const {
    if (requestId & kAppPromptBit) return impl_->answerApp(requestId, accept);
    airlink_respond(impl_->node, requestId, accept);
    impl_->removePrompt(requestId);
}

void App::pickAndSend(const std::string& peerId) const {
    std::weak_ptr<Impl> weak = impl_;
    platform::pickFiles([weak, peerId](std::vector<std::string> paths) {
        if (auto s = weak.lock()) {
            std::lock_guard lock(s->pickedMutex);
            s->picked.emplace_back(peerId, std::move(paths));
        }
    });
}

void App::sendDropped(const std::string& peerId, const std::vector<std::string>& paths,
                      const std::vector<std::string>& uris) const {
    if (!paths.empty()) return sendFiles(peerId, paths);
    if (uris.empty()) {
        impl_->notices.push_back(tr("Bırakılan öğede dosya yok"));
        return;
    }
    std::weak_ptr<Impl> weak = impl_;
    platform::stageUris(uris, [weak, peerId](std::vector<std::string> staged) {
        if (auto s = weak.lock()) {
            std::lock_guard lock(s->pickedMutex);
            s->picked.emplace_back(peerId, std::move(staged));
        }
    });
}

void App::sendFiles(const std::string& peerId, const std::vector<std::string>& paths) const {
    impl_->noteComputer(peerId);
    std::string list = "[";
    for (const auto& p : paths) list += (list.size() > 1 ? "," : "") + json::quote(p);
    list += "]";
    impl_->track(airlink_send_files(impl_->node, peerId.c_str(), list.c_str()), OpKind::SendFiles);
}

void App::sendClipboard(const std::string& peerId, const std::string& text) const {
    impl_->noteComputer(peerId);
    if (text.empty()) {
        impl_->notices.push_back(tr("Pano boş"));
        return;
    }
    // Sent by hand: a password goes, marked so.
    bool secret = text == impl_->lastClipboard && impl_->lastClipboardSensitive;
    impl_->track(airlink_send_clipboard_marked(impl_->node, peerId.c_str(), text.c_str(), secret), OpKind::SendClipboard);
    impl_->rememberClipboard(peerId, text, false, secret);
}

void App::renamePeer(const std::string& peerId, const std::string& name) const {
    auto& s = *impl_;
    std::string own;
    for (const Peer& p : s.peers.peek())
        if (p.id == peerId) own = p.deviceName;
    if (name.empty() || name == own) s.aliases.erase(peerId);
    else s.aliases[peerId] = name;
    s.saveAliases();
    platform::setPeerAliases(s.aliases);
    if (s.node) s.refreshPeers();
}

std::vector<FileRecord> App::fileHistory() const {
    impl_->filesOnDisk.get();
    return impl_->fileHistory.get();
}
void App::forgetFileRecord(int64_t id) const {
    impl_->fileHistory.update([&](std::vector<FileRecord>& list) {
        std::erase_if(list, [&](const FileRecord& f) { return f.id == id; });
    });
    impl_->saveFileHistory();
}
bool App::deleteFile(int64_t id) const {
    for (const FileRecord& f : impl_->fileHistory.peek()) {
        if (f.id != id) continue;
        std::error_code ec;
        auto path = std::filesystem::path(std::u8string(f.path.begin(), f.path.end()));
        bool gone = !std::filesystem::exists(path, ec) || std::filesystem::remove_all(path, ec) > 0;
        if (!gone) {
            impl_->notices.push_back("Dosya silinemedi: " + ec.message());
            return false;
        }
        impl_->filesOnDisk.set(impl_->filesOnDisk.peek() + 1);  // (its card redrawn as deleted)
        return true;
    }
    return false;
}
void App::clearFileHistory() const {
    impl_->fileHistory.set({});
    impl_->saveFileHistory();
}
PhoneMedia App::phoneMedia() const { return impl_->phoneMedia.get(); }

PhoneBattery App::phoneBattery(const std::string& peerId) const {
    for (const PhoneBattery& b : impl_->phoneBatteries.get())
        if (b.peerId == peerId) return b;
    return PhoneBattery{.peerId = peerId};
}

void App::findPhone(const std::string& peerId, bool ring) const {
    if (impl_->node) airlink_send_message(impl_->node, peerId.c_str(), ring ? "phone.find" : "phone.find_stop", "{}");
}
int App::receivedCount() const { return impl_->receivedCount.get(); }
App::PanelRequest App::panelRequest() const { return impl_->panelRequest.get(); }
void App::requestPhoneMedia() const { impl_->phoneAsk("media.state_request", "{}"); }
void App::phoneMediaControl(const std::string& action) const {
    impl_->phoneAsk("media.control", "{\"action\":" + json::quote(action) + "}");
}
std::vector<ClipboardItem> App::clipboardHistory() const { return impl_->clipboardHistory.get(); }
void App::removeClipboardItem(int64_t id) const {
    impl_->clipboardHistory.update([&](std::vector<ClipboardItem>& list) {
        std::erase_if(list, [&](const ClipboardItem& item) { return item.id == id; });
    });
}
void App::clearClipboardHistory() const { impl_->clipboardHistory.set({}); }

void App::forget(const std::string& peerId) const {
    airlink_forget(impl_->node, peerId.c_str());
    impl_->refreshPeers();
}

void App::cancelTransfer(const std::string& transferId) const {
    if (!airlink_cancel_transfer(impl_->node, transferId.c_str())) impl_->notices.push_back(tr("Aktarım zaten bitmiş"));
}

void App::clearFinishedTransfers() const {
    impl_->transfers.update([](std::vector<Transfer>& list) { std::erase_if(list, [](const Transfer& t) { return !t.active(); }); });
}

void App::setSharingPaused(bool paused) const {
    Impl& s = *impl_;
    if (s.sharingPaused.peek() == paused && (paused || s.node)) return;
    if (paused) {
        // An in-flight operation no longer has a running node to report its result.
        if (!s.mediaAudioPeer.empty()) platform::setPlayerAudioTarget({});
        s.playerBluetoothPeer.clear();
        s.playerBluetoothReportedStatus.clear();
        platform::setPlayerBluetoothPhone({});
        s.mediaAudioPeer.clear();
        s.mediaAudioEnabled.set(false);
        s.mediaAudioMessage.set({});
        platform::stopMediaAudio();
        setScreenShareAudio(false);
        platform::stopCallAudio();
        s.callAudioPeer.clear();
        s.callAudioAutoPeer.clear();
        s.callAudioAutoAttempted = false;
        s.phoneCallAudioPeer.clear();
        s.phoneCallAudioEnabled.set(false);
        s.ready.set(false);
        s.sharingPaused.set(true);
        s.transfers.update([](std::vector<Transfer>& list) {
            for (Transfer& t : list)
                if (t.active()) t.error = tr("Paylaşım duraklatıldı");
        });
        s.prompts.set({});
        s.outgoing.set(std::nullopt);
        s.ops.clear();
        s.closeScreen();
        s.closeDesktop();
        s.desktopViewer.set({});
        s.appWindows.set({});
        s.phoneApps.set({});
        s.phoneAppsLoading.set(false);
        s.incomingCall.set(std::nullopt);
        s.activeCall.set(std::nullopt);
        s.smsLoading.set(false);
        s.phoneContactsLoading.set(false);
        s.callLogLoading.set(false);
        s.peers.update([](std::vector<Peer>& list) {
            for (Peer& p : list) p.online = false;
        });
        {
            std::lock_guard lock(s.pickedMutex);
            s.onlinePaired.clear();
        }
        AirlinkNode* node = std::exchange(s.node, nullptr);
        if (node) airlink_stop(node);
    } else {
        s.sharingPaused.set(false);
        s.start();
    }
}

std::string humanSize(int64_t bytes) {
    static const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    double v = double(bytes);
    int i = 0;
    while (v >= 1024 && i < 4) v /= 1024, ++i;
    char buf[32];
    if (i == 0) std::snprintf(buf, sizeof buf, "%lld B", (long long)bytes);
    else std::snprintf(buf, sizeof buf, "%.1f %s", v, units[i]);
    return buf;
}

// ---- The paired phone's files and gallery -----------------------------------------------------

kompoz::ImageBitmap App::smsPicture(int64_t part) const {
    auto& s = *impl_;
    const auto& pictures = s.smsPictures.get();
    if (auto it = pictures.find(part); it != pictures.end()) return it->second;
    if (s.smsPicturesAsked.insert(part).second) s.phoneAsk("sms.part_request", "{\"part\":" + std::to_string(part) + "}");
    return {};
}

void App::openSmsPicture(int64_t part) const {
    impl_->phoneAsk("sms.part_request", "{\"part\":" + std::to_string(part) + ",\"full\":true}");
}

std::optional<DesktopRequest> App::remoteRequest() const { return impl_->remoteAsk.get(); }

void App::answerRemote(bool allow) const {
    auto& s = *impl_;
    auto ask = s.remoteAsk.peek();
    s.remoteAsk.set(std::nullopt);
    if (!ask || !s.node) return;
    if (allow) s.allowRemote(ask->peerId);
    else airlink_send_message(s.node, ask->peerId.c_str(), "remote.stopped", "{\"reason\":\"declined\"}");
}

std::string App::remotePeer() const { return impl_->remotePeerState.get(); }
std::string App::remoteStatus() const { return impl_->remoteStatusState.get(); }
std::string App::remoteGamepadError() const { return impl_->remoteGamepadErrorState.get(); }
int64_t App::gamepadLight() const { return impl_->gamepadLightState.get(); }
GameTheme App::gameTheme() const { return impl_->gameThemeState.get(); }
bool App::fullGamepad() const { return impl_->fullGamepadState.get(); }
bool App::gamepadRuleCurrent() const { return impl_->gamepadRuleCurrentState.get(); }
std::string App::gamepadRuleStatus() const { return impl_->gamepadRuleState.get(); }
void App::installGamepadRule() const {
    impl_->gamepadRuleState.set(tr("Yönetici şifresi bekleniyor…"));
    std::weak_ptr<Impl> weak = impl_;
    platform::installGamepadRule([weak](bool ok) {
        if (auto s = weak.lock()) s->gamepadRuleDone = ok ? 1 : 2;
    });
}

void App::startRemote(const std::string& peerId) const {
    auto& s = *impl_;
    if (!s.node || peerId.empty()) return;
    s.remotePeerState.set(peerId);
    s.remoteStatusState.set("asking");
    s.gamepadLightState.set(-1);
    s.gameThemeState.set(GameTheme{.seed = nowMillis()});  // (no game known: a painting of its own this time)
    s.remoteGamepadErrorState.set({});
    airlink_send_message(s.node, peerId.c_str(), "remote.start", "{}");
}

void App::stopRemote() const {
    auto& s = *impl_;
    std::string peer = s.remotePeerState.peek();
    if (s.node && !peer.empty()) airlink_send_message(s.node, peer.c_str(), "remote.stop", "{}");
    setGamepadMode(false, false);
    s.remotePeerState.set({});
    s.remoteStatusState.set({});
}

void App::remoteSend(const std::string& kind, const std::string& bodyJson) const {
    auto& s = *impl_;
    std::string peer = s.remotePeerState.peek();
    if (s.node && !peer.empty() && s.remoteStatusState.peek() == "live")
        airlink_send_message(s.node, peer.c_str(), kind.c_str(), bodyJson.c_str());
}

void App::gamepadHaptic(int kind) const { platform::haptic(kind); }

bool App::gamepadMic() const { return impl_->gamepadMicState.get(); }
bool App::gamepadDnd() const { return impl_->gamepadDndState.get(); }
bool App::gamepadArtOn() const { return impl_->gamepadArtState.get(); }
void App::setGamepadArtOn(bool on) const {
    impl_->gamepadArtState.set(on);
    if (auto path = impl_->settingPath("gamepad-art"); !path.empty()) std::ofstream(path) << (on ? 1 : 0);
}

void App::setGamepadDnd(bool on) const {
    auto& s = *impl_;
    if (on && !platform::doNotDisturbAllowed()) {
        platform::openDoNotDisturbAccess();  // (switched on once allowed, by the user again)
        return;
    }
    s.gamepadDndState.set(on);
    if (auto path = s.settingPath("gamepad-dnd"); !path.empty()) std::ofstream(path) << (on ? 1 : 0);
}
float App::micLevel() const { return impl_->micLevelState.get(); }
bool App::micMuteLight() const { return impl_->micMuteLightState.get(); }

void App::setGamepadMic(bool on) const {
    auto& s = *impl_;
    std::string peer = s.remotePeerState.peek();
    if (on && !peer.empty()) {
        if (!platform::startMic(peer)) return;  // (asked for the permission: pressed again once given)
    } else {
        platform::stopMic();
        s.micLevelNow = 0.f;
    }
    s.gamepadMicState.set(on && !peer.empty());
}

void App::micSound(const std::string& peerId, const std::vector<uint8_t>& pcm) const {
    auto& s = *impl_;
    // How loud: the piece's RMS, quickly up and slowly down.
    double sum = 0;
    size_t n = pcm.size() / 2;
    for (size_t i = 0; i < n; ++i) {
        int16_t v = int16_t(pcm[2 * i] | (pcm[2 * i + 1] << 8));
        sum += double(v) * v;
    }
    float rms = n ? float(std::sqrt(sum / double(n)) / 32768.0) : 0.f;
    float level = std::min(1.f, rms * 6.f);
    float was = s.micLevelNow.load();
    s.micLevelNow = level > was ? level : was * 0.8f + level * 0.2f;
    if (s.node && !peerId.empty()) airlink_media_send(s.node, peerId.c_str(), "mic_gamepad", pcm.data(), pcm.size());
}

void App::setGamepadMode(bool on, bool motion) const {
    std::string peer = impl_->remotePeerState.peek();
    platform::setLandscape(on);
    if (impl_->gamepadDndState.peek() || !on) platform::setDoNotDisturb(on);  // (off: only what AirLink turned on is undone)
    if (on && motion && !peer.empty()) platform::startMotion(peer);
    else platform::stopMotion();
    if (!on) {
        platform::vibrate(0, 0);
        if (impl_->gamepadMicState.peek()) setGamepadMic(false);
    }
}

std::vector<SyncPair> App::syncPairs() const { return impl_->syncPairsState.get(); }

void App::addSyncPair(const std::string& localFolder, const std::string& phoneFolder) const {
    auto& s = *impl_;
    if (localFolder.empty() || phoneFolder.empty()) return;
    for (const auto& p : s.syncPairsState.peek())
        if (p.local == localFolder && p.phone == phoneFolder) return;
    std::string id = std::to_string(nowMillis());
    s.syncPairsState.update([&](std::vector<SyncPair>& list) { list.push_back(SyncPair{.id = id, .local = localFolder, .phone = phoneFolder}); });
    s.saveSyncs();
    s.notices.push_back(tr("Klasör eşitlemesi eklendi; ilk eşitleme başlıyor"));
    s.startSync(id);
}

void App::removeSyncPair(const std::string& id) const {
    auto& s = *impl_;
    if (s.syncRun && s.syncRun->pairId == id) s.syncRun.reset();
    s.syncPairsState.update([&](std::vector<SyncPair>& list) { std::erase_if(list, [&](const SyncPair& p) { return p.id == id; }); });
    s.syncSeen.erase(id);
    s.saveSyncs();
}

void App::syncNow(const std::string& id) const { impl_->startSync(id); }

PhoneDir App::phoneDir() const { return impl_->phoneDirState.get(); }
void App::openPhoneDir(const std::string& path) const { impl_->askPhoneDir(path); }
void App::refreshPhoneDir() const { impl_->askPhoneDir(impl_->phoneDirState.peek().path); }

kompoz::ImageBitmap App::phoneThumb(const std::string& path) const {
    auto& s = *impl_;
    const auto& thumbs = s.phoneThumbs.get();
    if (auto it = thumbs.find(path); it != thumbs.end()) return it->second;
    if (s.phoneThumbsAsked.insert(path).second) s.filesAsk("files.thumb_request", "{\"path\":" + json::quote(path) + "}");
    return {};
}

void App::downloadFromPhone(const std::vector<std::string>& paths, bool open) const {
    auto& s = *impl_;
    s.syncFilesPeer();
    std::string phone = s.filesPeerShown.peek();
    if (phone.empty() || paths.empty()) return;
    Impl::Pull pull{.peerId = phone, .open = open};
    std::string list = "[";
    for (const auto& p : paths) {
        pull.names.insert(std::filesystem::path(p).filename().string());
        list += (list.size() > 1 ? "," : "") + json::quote(p);
    }
    s.pulls.push_back(std::move(pull));
    if (s.pulls.size() > 20) s.pulls.erase(s.pulls.begin());
    s.filesAsk("files.get", "{\"paths\":" + list + "]}");
    s.notices.push_back(paths.size() == 1 ? tr("Alınıyor…") : trf("{} öğe alınıyor…", paths.size()));
}

void App::deletePhoneFiles(const std::vector<std::string>& paths) const {
    std::string list = "[";
    for (const auto& p : paths) list += (list.size() > 1 ? "," : "") + json::quote(p);
    impl_->filesAsk("files.delete", "{\"paths\":" + list + "]}");
}

void App::renamePhoneFile(const std::string& path, const std::string& name) const {
    impl_->filesAsk("files.rename", "{\"path\":" + json::quote(path) + ",\"name\":" + json::quote(name) + "}");
}

void App::makePhoneFolder(const std::string& name) const {
    impl_->filesAsk("files.mkdir", "{\"path\":" + json::quote(impl_->phoneDirState.peek().path) + ",\"name\":" + json::quote(name) + "}");
}

void App::pickAndUploadToPhone() const {
    std::weak_ptr<Impl> weak = impl_;
    platform::pickFiles([weak](std::vector<std::string> paths) {
        if (auto s = weak.lock()) {
            std::lock_guard lock(s->pickedMutex);
            s->pickedUploads.push_back(std::move(paths));
        }
    });
}

void App::uploadToPhone(const std::vector<std::string>& paths) const {
    auto& s = *impl_;
    s.syncFilesPeer();
    std::string phone = s.filesPeerShown.peek();
    std::string dir = s.phoneDirState.peek().path;
    if (phone.empty() || paths.empty() || dir.empty()) return;
    std::string names = "[";
    for (const auto& p : paths) names += (names.size() > 1 ? "," : "") + json::quote(std::filesystem::path(p).filename().string());
    s.filesAsk("files.upload", "{\"dir\":" + json::quote(dir) + ",\"names\":" + names + "]}");
    sendFiles(phone, paths);
}


std::vector<GalleryItem> App::galleryItems() const { return impl_->gallery.get(); }
int App::galleryTotal() const { return impl_->galleryTotalState.get(); }
bool App::galleryLoading() const { return impl_->galleryLoadingState.get(); }
std::string App::galleryError() const { return impl_->galleryErrorState.get(); }

void App::loadGallery(bool more) const {
    auto& s = *impl_;
    s.syncFilesPeer();
    if (s.filesPeerShown.peek().empty()) {
        s.galleryErrorState.set("no_phone");
        return;
    }
    if (more && (s.galleryLoadingState.peek() || int(s.gallery.peek().size()) >= s.galleryTotalState.peek())) return;
    s.galleryLoadingState.set(true);
    s.filesAsk("gallery.list", "{\"offset\":" + std::to_string(more ? s.gallery.peek().size() : 0) + "}");
}

kompoz::ImageBitmap App::galleryThumb(const GalleryItem& item) const {
    auto& s = *impl_;
    const auto& thumbs = s.galleryThumbs.get();
    if (auto it = thumbs.find(item.id); it != thumbs.end()) return it->second;
    if (s.galleryAsked.insert(item.id).second)
        s.filesAsk("gallery.thumb_request", "{\"id\":" + std::to_string(item.id) + ",\"video\":" + (item.video ? "true" : "false") + "}");
    return {};
}

bool App::filesAccess() const { return impl_->filesAccessState.get(); }

void App::copyDeviceFiles(const std::vector<std::string>& paths, bool cut) const {
    auto& s = *impl_;
    s.syncFilesPeer();
    if (paths.empty() || s.filesPeerShown.peek().empty()) return;
    s.deviceClipState.set(DeviceClip{.peerId = s.filesPeerShown.peek(), .paths = paths, .cut = cut, .at = nowMillis()});
    s.notices.push_back(cut ? trf("{} öğe kesildi: yapıştırmak için bir klasöre gidin", paths.size())
                            : trf("{} öğe kopyalandı: yapıştırmak için bir klasöre gidin", paths.size()));
}
DeviceClip App::deviceClip() const { return impl_->deviceClipState.get(); }
void App::clearDeviceClip() const { impl_->deviceClipState.set(DeviceClip{}); }

void App::pasteDeviceFiles() const {
    namespace fs = std::filesystem;
    auto& s = *impl_;
    s.syncFilesPeer();
    DeviceClip clip = s.deviceClipState.peek();
    std::string to = s.filesPeerShown.peek(), dir = s.phoneDirState.peek().path;
    if (clip.paths.empty() || to.empty() || dir.empty() || !s.node) return;
    bool online = std::any_of(s.peers.peek().begin(), s.peers.peek().end(), [&](const Peer& p) { return p.id == clip.peerId && p.online; });
    if (!online) {
        s.notices.push_back(tr("Kopyalanan dosyaların cihazı bağlı değil"));
        return;
    }
    std::string list = "[";
    for (const auto& p : clip.paths) list += (list.size() > 1 ? "," : "") + json::quote(p);
    list += "]";
    if (clip.peerId == to) {
        airlink_send_message(s.node, to.c_str(), clip.cut ? "files.move" : "files.copy",
                             ("{\"paths\":" + list + ",\"dir\":" + json::quote(dir) + "}").c_str());
    } else {
        std::string data = s.me.peek().dataDir;
        if (data.empty()) return;
        std::string temp = data + "/relay/" + std::to_string(nowMillis()) + "-" + std::to_string(++s.relayCount);
        Impl::Pull pull{.peerId = clip.peerId, .dest = temp, .relay = true};
        for (const auto& p : clip.paths) {
            std::string name = p.substr(p.find_last_of("/\\") + 1);
            pull.names.insert(name);
        }
        s.pulls.push_back(std::move(pull));
        s.relays.push_back(Impl::Relay{.from = clip.peerId, .to = to, .dir = dir, .temp = temp, .paths = clip.paths, .cut = clip.cut});
        airlink_send_message(s.node, clip.peerId.c_str(), "files.get", ("{\"paths\":" + list + "}").c_str());
        s.notices.push_back(trf("{} öğe yapıştırılıyor…", clip.paths.size()));
    }
    if (clip.cut) s.deviceClipState.set(DeviceClip{});
}

std::vector<Peer> App::fileDevices() const {
    impl_->peers.get();  // (read: a change shows)
    return impl_->fileDevices();
}
std::string App::filesPeer() const { return impl_->filesPeerShown.get(); }
void App::setFilesPeer(const std::string& peerId) const {
    impl_->filesPeerChosen.set(peerId);
    impl_->syncFilesPeer();
}
bool App::shareFiles() const { return impl_->shareFilesState.get(); }

bool App::canSetShortcuts() const { return !platform::shortcutBackend().empty(); }
std::string App::shortcutKeys(const std::string& id) const {
    auto map = impl_->shortcutsState.get();
    auto it = map.find(id);
    return it == map.end() ? std::string() : it->second;
}
std::string App::defaultShortcutKeys(const std::string& id) const {
    for (const auto& [i, keys] : Impl::shortcutDefaults())
        if (i == id) return keys;
    return {};
}
std::string App::setShortcut(const std::string& id, const std::string& keys) const {
    auto& s = *impl_;
    std::string error = platform::setShortcutKeys(id, keys);
    if (error.empty() && platform::shortcutBackend() == "app")
        if (auto path = s.settingPath(("shortcut-" + id).c_str()); !path.empty()) std::ofstream(path) << keys;
    std::string now = platform::shortcutKeys(id);
    s.shortcutsState.update([&](std::map<std::string, std::string>& map) { map[id] = now; });
    return error;
}
void App::setShareFiles(bool on) const {
    impl_->shareFilesState.set(on);
    if (!on) impl_->mediaLists.clear();
    if (auto path = impl_->settingPath("share-files"); !path.empty()) std::ofstream(path) << (on ? 1 : 0);
}
void App::requestFilesAccess() const { platform::requestFilesAccess(); }

bool App::otherApps() const { return impl_->otherAppsState.get(); }
void App::setOtherApps(bool on) const {
    impl_->otherAppsState.set(on);
    if (auto path = impl_->settingPath("api-other-apps"); !path.empty()) std::ofstream(path) << (on ? 1 : 0);
    if (!on)  // (questions waiting go: their apps hear apps_disabled next time)
        for (const Prompt& p : impl_->prompts.peek())
            if (p.isApp) {
                impl_->removePrompt(p.requestId);
                platform::cancelAppAccess(p.requestId);
            }
}
std::vector<ApiAppEntry> App::apiApps() const { return impl_->apiAppsState.get(); }
void App::forgetApiApp(const std::string& id) const {
    impl_->apiAppsState.update([&](std::vector<ApiAppEntry>& list) { std::erase_if(list, [&](const ApiAppEntry& e) { return e.id == id; }); });
    impl_->saveApiApps();
}

}  // namespace airlink
