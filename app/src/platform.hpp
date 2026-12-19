#pragma once

// What differs between the desktop and Android builds.

#include <functional>
#include <map>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace airlink::platform {

struct Config {
    std::string dataDir;       // empty: the core's per-user default
    std::string downloadDir;   // empty: Downloads/AirLink
    std::string fallbackName;  // used when no device name was saved before
};

// The start configuration, once the platform knows it (on Android the activity tells it).
std::optional<Config> config();

// Lets the user choose files to send. `done` gets local paths (empty if cancelled); it may be
// called on any thread.
void pickFiles(std::function<void(std::vector<std::string>)> done);

// Open a local folder in the platform file manager (used by the desktop tray).
void openFolder(const std::string& path);

// Copies URIs that aren't local files (Android's content://) to local files; `done` gets their
// paths, maybe on another thread.
void stageUris(const std::vector<std::string>& uris, std::function<void(std::vector<std::string>)> done);

// Handles the command line (desktop): `airlink --send FILE...` or `airlink FILE...` from a file
// manager's menu. If AirLink already runs, the files go to it and this process exits; otherwise
// they are kept for the share handler and this instance serves later launches.
void handleLaunch(int argc, char** argv);
// Starting by itself: when the user logs in (an autostart entry on Linux, the Run key on Windows;
// such a start, `--background`, keeps the window hidden in the tray), or on Android when the phone
// has started and after AirLink was updated (its service, on by default).
bool canStartAtLogin();
bool startAtLogin();
void setStartAtLogin(bool on);
bool launchedAtLogin();

// Files handed to the app from outside (a file manager's menu, Android's share sheet, the command
// line). Files that came before a handler was set are given to it at once. May be called on any thread.
void setShareHandler(std::function<void(std::vector<std::string>)> handler);
// `airlink --panel X Y` (the Plasma panel widget's click, at that screen point): the tray panel
// asked for there, taken once by the app's loop. Linux desktops only; none elsewhere.
std::optional<std::pair<int, int>> takePanelRequest();
// `airlink --phone-app COMPONENT LABEL` (a phone app's shortcut): the apps to open, each in its
// own window, taken once by the app's loop (component, label). Computers only.
std::vector<std::pair<std::string, std::string>> takePhoneAppRequests();
// `airlink --paste-here FOLDER` / `--paste-text` (a file manager's "AirLink'ten yapıştır", its
// shortcut): the folders to paste in, "" for the text that came last. Computers only.
std::vector<std::string> takePasteRequests();
// Waits (a while at most) until Ctrl, Alt, Shift and the Windows key are let go (Windows; elsewhere
// it can't be seen, and it waits a moment).
void waitKeysReleased();
// Puts text on the system clipboard at once, from any thread (Windows; false elsewhere, where the
// window's clipboard or the Wayland watch does it). `secret`: kept off clipboard histories.
bool setClipboardNow(const std::string& text, bool secret);
// The system clipboard's files (a file manager's copy; none for anything else), and a number that
// changes with each copy (Windows' sequence, the Wayland watch's serial; 0 where neither is seen).
std::vector<std::string> clipboardFiles();
uint64_t clipboardSerial();
// Files put on the clipboard as a file manager's copy does (Explorer, Dolphin, Nautilus paste
// them): false where it can't.
bool setClipboardFiles(const std::vector<std::string>& paths);
// AirLink's global shortcuts (id "paste-text": --paste-text's), keys as "Ctrl+Alt+V" ("": none).
// Where they are kept: "app" (AirLink registers them, Windows: the app gives them at each start),
// "kde" (Plasma's global shortcuts keep them), "" (not set from AirLink here).
std::string shortcutBackend();
// The keys one has now, as the system has them.
std::string shortcutKeys(const std::string& id);
// Gives it these keys: "" done, else why not ("taken": another app or shortcut has them,
// "bad_keys", "unsupported").
std::string setShortcutKeys(const std::string& id, const std::string& keys);
// A phone app's shortcut that starts it that way: in the applications menu (Linux: a .desktop
// entry; Windows: the Start menu), or on the desktop. Empty when made, else why not.
bool canMakeAppShortcuts();
std::string makePhoneAppShortcut(const std::string& label, const std::string& component, const std::string& iconPng, bool onDesktop);
// What the tray icon shows (starting, connected, nodevices, paused, error), its tooltip and how many
// times something was received (the widget blinks as it changes), for the Plasma panel widget:
// $XDG_RUNTIME_DIR/airlink.status (in a Flatpak $XDG_RUNTIME_DIR/app/<id>/), gone as AirLink ends. Linux only.
void publishStatus(const std::string& status, const std::string& tooltip, int received);

// The core started: Android hooks its background notifications to it. `node` is an AirlinkNode*.
void nodeStarted(void* node);
// The names the user gave paired devices here, by id: Android's background notifications use them.
void setPeerAliases(const std::map<std::string, std::string>& aliases);

// ---- Phone notifications on the computer --------------------------------------------------

// Whether this device can share its notifications (Android), and whether the user allowed it
// (Settings > Notification access).
bool canShareNotifications();
bool notificationAccessGranted();
void openNotificationAccessSettings();

// What a paired computer asked of one of this phone's notifications: kind "notification.dismiss"
// or "notification.reply" (with `text`).
void notificationAction(const std::string& kind, const std::string& key, const std::string& text);

// Files (saved paths) or clipboard text that came from `from` while AirLink isn't in front: a
// notification of this device's (files: open, show in folder; Android also scans them for the
// gallery and, the app being away, puts the text on the clipboard itself).
// Notifications for the tray icon to show (Windows: notifyReceived's), since the last call.
std::vector<std::pair<std::string, std::string>> takeTrayNotifications();
void notifyReceived(const std::string& from, const std::vector<std::string>& files, const std::string& text,
                    bool secret = false);  // a password: not shown, kept off clipboard histories
// A copied password waits for the user's yes before going to trusted devices (password privacy):
// desktops ask in a notification too (Send / Don't); `answer` runs on any thread, maybe never.
void askSendPassword(std::function<void(bool)> answer);
// The clipboard's source marked it a password, as the platform tells it besides Kompoz's metadata
// (Windows: ExcludeClipboardContentFromMonitorProcessing; Android: EXTRA_IS_SENSITIVE).
bool clipboardMarkedSensitive();
// This computer's address on its network (the one its traffic leaves from; "" without one), for
// the pairing QR code.
std::string localAddress();
// `airlink://pair?…` links opened on this phone (its camera's QR reader), since the last call.
std::vector<std::string> takePairLinks();
// A file offer to accept or reject, asked in a notification too (Linux: Kabul et / Reddet buttons;
// Windows: the tray icon's notification, answered in the panel; Android asks in its own, through
// the prompt listener). `answer` runs on any thread, maybe never.
void askFileOffer(const std::string& title, const std::string& text, std::function<void(bool)> answer);
// The password question was answered (in the app): its notification goes (Android).
void passwordAnswered();
// The app's window has the focus (desktops): no notifications then.
void setAppForeground(bool foreground);

// A file transfer on its way to a paired device as a system notification, kept up to date:
// its progress (percent 0–100; -1: not known) and İptal; `ended`: its last word, without them.
// Linux: the desktop's notifications (KDE draws the progress); Android: the notification shade.
void showTransferProgress(const std::string& transferId, const std::string& title, const std::string& text, int percent, bool ended);
void hideTransferProgress(const std::string& transferId);
std::vector<std::string> takeCancelledTransfers();  // İptal pressed on these, since the last call

// Shows a notification of this computer's desktop (a phone's notification mirrored here).
void showDesktopNotification(const std::string& title, const std::string& body);
// Locks the computer's session (as Win+L or the desktop's lock). Desktops only.
void lockScreen();
// Moves a file or folder to the desktop's trash (Linux: gio's; Windows: the Recycle Bin). False: it stayed.
bool moveToTrash(const std::string& path);
// Linux: installs the udev rule that lets this user make a full DualSense (/dev/uhid), asking for
// the administrator's password (pkexec); `done` hears whether it went (on another thread).
void installGamepadRule(std::function<void(bool)> done);
// Whether the rule installed is this AirLink's (false: none, or an older one to update).
bool gamepadRuleCurrent();

// ---- SMS (a phone's, used from a paired computer) ------------------------------------------

// A phone: paired computers may use its shared storage (all files access); the storage's root.
bool filesAccessGranted();
void requestFilesAccess();
std::string storageRoot();  // (a computer: its home folder)
// A computer: its pictures and videos folders, the gallery it shows paired devices.
std::vector<std::string> mediaFolders(bool music = false);
// A phone as a gamepad: held sideways, its motion sent to `peerId` (gamepad.motion), and the
// game's rumble felt (0–255 each; both 0: stops).
void setLandscape(bool on);
void startMotion(const std::string& peerId);
void stopMotion();
void vibrate(int strong, int weak);
// A press felt under the finger: 0 a tick (the d-pad), 1 a click (buttons), 2 a heavy click (the
// triggers), 3 a double click (a stick pressed). A phone only.
void haptic(int kind);
// A phone as a gamepad: its microphone to `peerId` (media stream "mic_gamepad"). False: no
// permission yet (asked for).
bool startMic(const std::string& peerId);
// A phone: Do Not Disturb while it is a gamepad (on: on unless the user has it already; off: back
// to what it was), whether AirLink may change it, and the system page that allows it.
void setDoNotDisturb(bool on);
bool doNotDisturbAllowed();
void openDoNotDisturbAccess();
void stopMic();
// A computer: the phone's microphone as a source named as the DualSense's (Linux: PipeWire);
// written to as its sound comes, gone with stop.
void virtualMicWrite(const std::vector<uint8_t>& pcm);
void virtualMicStop();
bool canShareSms();
bool smsAccessGranted();
void requestSmsAccess();
// A computer's "sms.*", "contacts.*", "call.*" or "calls.*" request to this phone (body: JSON);
// answered with App::sendTo.
void smsRequest(const std::string& peerId, const std::string& kind, const std::string& bodyJson);

// ---- Calls (a phone's, seen and handled from a paired computer) -----------------------------

bool canShareCalls();
bool callAccessGranted();
void requestCallAccess();

// ---- Screen sharing (a phone's screen on a paired computer) ---------------------------------

bool canShareScreen();
bool screenControlEnabled();  // the phone carries out a computer's touches (Accessibility on)
void openScreenControlSettings();

// OEMs may block the restart of a sticky foreground service after its process dies.
// Android: the battery saver may stop AirLink in the background (not exempt from its
// optimizations), and the system's question that lifts it. None on computers.
bool batteryRestricted();
void requestBatteryExemption();
bool needsBackgroundAutostartSettings();
void openBackgroundAutostartSettings();

// ---- Fling to send (phase 4B, Android): push the phone toward the computer -----------------

bool canFling();      // the phone has a linear acceleration sensor
bool flingEnabled();
void setFlingEnabled(bool on);
// A computer that takes flings is online: the motion sensors listen (none: left alone).
void setFlingActive(bool on);
// What plyGround's apps may read (Android: AirLinkApi): see App's publishApi.
void setApiState(const std::string& state);
// A send a plyGround app started, as it goes: one tab-separated row (App's publishApiTransfers).
void setApiTransfer(const std::string& row);
// Fling from another app: reading the photos, videos and songs (to find what is on screen).
bool flingMediaAccess();
void requestFlingMediaAccess();


// ---- Advanced mode (Android): the phone's own wireless debugging ----------------------------

bool canUseAdvancedMode();
// Opens Developer options and posts the notification the pairing code is typed into.
void startAdvancedSetup();
// The pairing's outcome, for that notification.
void advancedSetupResult(bool ok, const std::string& message);
// The command that starts the helper ran (or not).
void helperStarted(bool ok, const std::string& message);
// Android with advanced mode: the shell helper reads the clipboard in the background (AppStreams).
void watchClipboardInBackground();

// Linux HFP Hands-Free audio bridge. Only active for an explicit call and user action.
enum class CallAudioPhase { Off, Connecting, WaitingForRoute, Active, Error };
bool canBridgeCallAudio();
void startCallAudio(const std::string& phoneName);
void stopCallAudio();
CallAudioPhase callAudioPhase();
std::string callAudioStatus();
// PCM media playback is separate from the HFP call path.
bool canPlayMediaAudio();
void playMediaAudio(const std::vector<uint8_t>& pcm);
void stopMediaAudio();
// Android is the source of phone media audio; these control its local projection.
void startDesktopAudioCapture();
void stopDesktopAudioCapture();
std::vector<uint8_t> takeDesktopAudio();
bool desktopAudioCaptureFailed();
void stopPhoneScreenForPeer(const std::string& peerId);
void setPauseScreenAudioDuringMusic(bool enabled);
// The desktop API (api_server.cpp, docs/desktop-api.md): a JSON request a line from a local
// client, or that client gone (`closed`); answers and events go back with apiReply, a line each.
struct ApiRequest {
    uint64_t connection = 0;
    std::string line;
    bool closed = false;
};
void serveApi();
std::vector<ApiRequest> takeApiRequests();
void apiReply(uint64_t connection, const std::string& line);
// A request from a caller without a connection (Android: AirLinkApi's provider, `caller` its
// uid): its answer, waited for up to `timeoutMs`. Method "events" gives what came since.
// Who is on a connection: an app's executable (a computer) or package (Android); `plyground`
// for plyGround's own apps (Android: signed with AirLink's key; a computer: by its program's name).
struct ApiApp {
    std::string id;    // its executable's path, Flatpak id or package name ("" if not known)
    std::string name;  // what the user is shown (until its hello names it)
    bool plyground = false;
};
ApiApp apiAppOf(uint64_t connection);
// An app asking to use AirLink: a notification with İzin ver / Reddet (a computer's, or Android's
// AirLinkService's); `answer` from it (on any thread). cancelAppAccess takes it away (answered elsewhere).
void askAppAccess(uint64_t id, const std::string& title, const std::string& text, std::function<void(bool)> answer);
void cancelAppAccess(uint64_t id);
std::string apiCall(const ApiApp& app, uint32_t caller, const std::string& line, int timeoutMs);
// files.stream (API 5): an http://127.0.0.1 address that serves another device's file (`size`
// bytes; byte ranges too) while AirLink runs, read from it with files.read as a player asks.
std::string apiStreamUrl(const std::string& device, const std::string& path, const std::string& name, int64_t size);
// ---- Without a network in common: the phone's own Wi-Fi network, joined by a computer ----
// Android: the phone's local-only hotspot (a WPA2/WPA3 network whose name and password Android
// makes up, without internet), opened for a computer to join and closed again; desktops: nothing.
struct PhoneNetwork {
    enum State { Closed, Opening, Open, Failed } state = Closed;
    std::string ssid, password;
    std::string error;  // when Failed: permission, location, tethering, disallowed, channel, busy, generic
};
void startPhoneNetwork();
void stopPhoneNetwork();
PhoneNetwork phoneNetwork();
// Desktops: this computer can join a Wi-Fi network itself (Linux: NetworkManager with a Wi-Fi
// device; Windows: a wireless adapter). Android: false.
bool canJoinWifi();
// Joins the Wi-Fi network `ssid` with `password`, a profile of AirLink's own that is not joined
// again by itself (an earlier one goes); `done` on another thread: the network's gateway (the
// phone), or "" and the error.
void joinWifi(const std::string& ssid, const std::string& password,
              std::function<void(std::string gateway, std::string error)> done);
// Leaves that network again and forgets its profile (the computer goes back to its own networks).
void leaveWifi();
// Android: the phone's QR reader (or its camera), for a computer's pairing QR code.
void openQrScanner();
void setScreenShareAudio(bool enabled);
void chooseMediaAudioPlayers();
void chooseMediaAudioPlayers(const std::string& peerId);  // that computer's own choice
void setPlayerAudioTarget(const std::string& peerId);
void setPlayerBluetoothPhone(const std::string& phoneName);
std::string playerBluetoothStatus();

// A file of the Files tab: opened with its app, shown in the file manager (selected where the
// platform can), or handed to another app (Android's share sheet; desktops: false).
void openFile(const std::string& path);
// The system's language as a code ("tr", "en", "tr-TR"…; empty: unknown), for the UI's default.
std::string systemLanguage();
// A web page in the default browser (a cloud drive's sign-in).
void openUrl(const std::string& url);

// ---- Updates (update_state.hpp) -------------------------------------------------------------
// How this copy was installed, for its update: appimage, deb, tar, flatpak (Linux),
// windows-installer, windows-zip, android; "store" for one a store updates (Google Play): it never
// looks for releases; "" for one that doesn't update itself (a build from the source tree).
std::string updateKind();
// Puts the downloaded release files in place of this copy (blocking: may wait for a password);
// empty when done, else why not. With updateRestarts, a new AirLink starts as this one ends.
std::string applyUpdate(const std::string& kind, const std::vector<std::string>& files);
bool updateRestarts(const std::string& kind);
void notifyUpdate(const std::string& version);  // a desktop notification (the app may be in the tray)
// A Files-tab path (a file, or on Android a content:// URI) that is still there.
bool fileExists(const std::string& path);
// A sent file that was a copy made for sending (Android's shares and picks): its original
// ("uri" and "name", empty if it wasn't one), and the copy deleted.
std::pair<std::string, std::string> takeSentOriginal(const std::string& path);
void showInFolder(const std::string& path);
bool shareWithApps(const std::string& path);

// A line in the platform's log (Android's logcat, stderr on the desktop).
void log(const std::string& line);

// Files or folders that came, changed or went in the shared storage (Android's media store learns of
// them: the gallery and file apps see them; gone ones leave it). Nothing on the desktop.
void filesReceived(const std::vector<std::string>& paths);

}  // namespace airlink::platform
