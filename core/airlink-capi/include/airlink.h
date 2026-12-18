/*
 * AirLink C API: the Rust core (core/airlink-core) as a C library.
 *
 * Model
 *  - One AirlinkNode per process. All networking runs on the library's own threads.
 *  - Nothing blocks except airlink_start / airlink_stop. Slow operations return an
 *    operation id at once; their outcome arrives later as an event.
 *  - Events are JSON objects, read with airlink_poll_event (non-blocking, any thread;
 *    the app polls it from its UI loop). Each has an "event" field:
 *
 *      Node events (see airlink_core::Event):
 *        peer_discovered, peer_lost, pairing_request, pairing_completed, request_cancelled,
 *        file_offer, transfer_pending, transfer_progress, transfer_completed,
 *        transfer_failed, clipboard_received, app_message, media_started, media_stopped
 *      desktop_started, desktop_stopped: this computer's screen share (airlink_desktop_start)
 *      request_answered {"request_id","accepted"}: airlink_respond took an answer
 *      Operation results:
 *        {"event":"op_result","op":N,"ok":true,"value":...}
 *        {"event":"op_result","op":N,"ok":false,"error":"..."}
 *        {"event":"pairing_code","op":N,"pairing":P,"code":"123456","peer":{...}}
 *
 *  - Every char* returned by the library must be released with airlink_free_string.
 *  - Strings passed in are UTF-8, NUL-terminated, and only read during the call.
 */
#ifndef AIRLINK_H
#define AIRLINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AirlinkNode AirlinkNode;

/* Starts the node. config_json:
 *   {"data_dir": "...", "download_dir": "..." (both optional: the per-user data dir and
 *    Downloads/AirLink by default),
 *    "device_name": "..." (optional, renames), "fallback_name": "..." (optional, used
 *    only when no name was saved before, e.g. the phone's model)}
 * Returns NULL on failure and, if error_out is not NULL, sets *error_out to a message. */
AirlinkNode* airlink_start(const char* config_json, char** error_out);

/* Shuts down cleanly (peers are told at once) and frees the node. */
void airlink_stop(AirlinkNode* node);

/* Next pending event as JSON, or NULL when there is none. */
char* airlink_poll_event(AirlinkNode* node);

/* {"id","name","platform","port","download_dir"} */
char* airlink_info(AirlinkNode* node);

/* [{"id","name","platform","paired":bool,"online":bool}, ...] sorted by name. */
char* airlink_peers(AirlinkNode* node);

/* Answers a pairing_request or file_offer event. False if it is no longer pending. */
bool airlink_respond(AirlinkNode* node, uint64_t request_id, bool accept);

/* Hears, on the library's own thread and as they happen, the events that ask the user something
 * or take such a question back: pairing_request, file_offer, request_cancelled and
 * request_answered (the JSON is only valid during the call). For showing them while the app's UI
 * is not running (Android's notifications); they are still queued for airlink_poll_event too.
 * NULL removes it. */
typedef void (*airlink_prompt_fn)(void* ctx, const char* event_json);
void airlink_set_prompt_listener(AirlinkNode* node, airlink_prompt_fn listener, void* ctx);

/* Removes a paired device. */
bool airlink_forget(AirlinkNode* node, const char* peer_id);
/* Marks a paired device trusted ("auto_accept" in airlink_peers): its file offers are accepted
 * without a file_offer prompt. False if it is not paired. */
bool airlink_set_auto_accept(AirlinkNode* node, const char* peer_id, bool on);

/* Starts pairing with a discovered device. Result: a pairing_code event (show the code,
 * then call airlink_confirm_pairing) or a failed op_result. */
uint64_t airlink_start_pairing(AirlinkNode* node, const char* peer_id);

/* Starts pairing by numeric IP, optionally :port (default 47820), when mDNS is unavailable.
 * Result: pairing_code or a failed op_result. */
uint64_t airlink_start_pairing_address(AirlinkNode* node, const char* address);

/* Connects to the device at a numeric IP, optionally :port, as after joining a phone's own Wi-Fi
 * network: a paired device is just reached (op_result, value {"peer", "paired": true}); another
 * gets a pairing_code event, as airlink_start_pairing_address. */
uint64_t airlink_connect_address(AirlinkNode* node, const char* address);

/* Sends the local decision for a pairing_code. Result: op_result, value = true when both
 * sides accepted. */
uint64_t airlink_confirm_pairing(AirlinkNode* node, uint64_t pairing, bool accept);

/* paths_json: ["/path/a", "/path/dir", ...]. Result: op_result (value = transfer id);
 * progress comes as transfer_* events. */
uint64_t airlink_send_files(AirlinkNode* node, const char* peer_id, const char* paths_json);
/* As airlink_send_files, under the transfer id the caller chose (unique, e.g. 16 random hex
   digits): the caller can follow it from its first event. */
uint64_t airlink_send_files_as(AirlinkNode* node, const char* peer_id, const char* paths_json,
                               const char* transfer_id);
/* Cancels a running transfer, sending or receiving. It ends with transfer_failed here (error
 * "cancelled") and on the other device ("cancelled by the other device"); unfinished files are
 * not kept. False if no transfer with that id is running. */
bool airlink_cancel_transfer(AirlinkNode* node, const char* transfer_id);

/* Result: op_result. */
uint64_t airlink_send_clipboard(AirlinkNode* node, const char* peer_id, const char* text);
/* As airlink_send_clipboard, `sensitive` marking a password: the receiver's clipboard_received
 * has "sensitive": true (it hides the text and keeps it only briefly). */
uint64_t airlink_send_clipboard_marked(AirlinkNode* node, const char* peer_id, const char* text, bool sensitive);

/* An app message to a paired device (see docs/protocol.md, app_message): `kind` names it
 * ("notification.posted"...), body_json is any JSON value. Result: op_result. The other side gets
 * an app_message event {"peer", "kind", "body"}. */
uint64_t airlink_send_message(AirlinkNode* node, const char* peer_id, const char* kind, const char* body_json);

/* Media: binary frames (JPEG or ALH1-prefixed independent H.264 access units) on a stream `name`. Sending
 * returns at once; a frame not yet written when the next is sent is dropped (the latest wins).
 * The receiver hears media_started / media_stopped {"peer_id","name"} events and takes the newest
 * frame with airlink_media_take (false: none new since the last take; free it with
 * airlink_free_bytes). */
bool airlink_media_send(AirlinkNode* node, const char* peer_id, const char* name, const uint8_t* data, size_t len);
void airlink_media_stop(AirlinkNode* node, const char* peer_id, const char* name);
bool airlink_media_take(AirlinkNode* node, const char* peer_id, const char* name, uint8_t** data, size_t* len);
void airlink_free_bytes(uint8_t* data, size_t len);

/* Sharing this computer's screen with a paired device (phase 4; Linux and Windows).
 * The device asks with a "desktop.start" app message; the app decides (a prompt, a trusted
 * device) and calls airlink_desktop_start. Frames go on the media stream "desktop" as ALH1
 * H.264 key frames; the device's "desktop.input" messages are played with airlink_desktop_input.
 * Linux asks the desktop once (xdg-desktop-portal RemoteDesktop); the grant is kept in the data
 * dir. One device at a time: a new start ends the previous share (reason "replaced").
 *   airlink_desktop_start: options_json {"max_width":1280,"fps":12} (NULL: defaults).
 *     Result: op_result (value = true when sharing), then the events
 *     {"event":"desktop_started","peer_id","width","height"} or
 *     {"event":"desktop_stopped","peer_id","reason","error"}; the device hears desktop.started
 *     / desktop.stopped.
 *   airlink_desktop_stop: peer_id NULL stops any share; reason NULL is "computer". */
bool airlink_desktop_supported(void);
uint64_t airlink_desktop_start(AirlinkNode* node, const char* peer_id, const char* options_json);
void airlink_desktop_stop(AirlinkNode* node, const char* peer_id, const char* reason);
bool airlink_desktop_input(AirlinkNode* node, const char* peer_id, const char* body_json);

/* Decodes an ALH1 H.264 frame into RGBA. Decoder state is local to one stream; free it after
 * the stream ends. On success, pixels is width * height * 4 bytes and must be freed with
 * airlink_free_bytes. Returns false for invalid packets or frames without a picture. */
typedef struct AirlinkH264Decoder AirlinkH264Decoder;
AirlinkH264Decoder* airlink_h264_decoder_new(void);
bool airlink_h264_decode(AirlinkH264Decoder* decoder, const uint8_t* packet, size_t len,
                         uint8_t** pixels, size_t* pixels_len, int* width, int* height);
void airlink_h264_decoder_free(AirlinkH264Decoder* decoder);

/* Advanced mode (Android): the phone pairs with its own wireless debugging once (the six-digit
 * code of "Pair device with pairing code"), then runs shell commands as adbd's shell user. `dir`
 * keeps the key adbd trusts. Results: op_result (for shell, value = its standard output). */
uint64_t airlink_adb_pair(AirlinkNode* node, const char* dir, const char* code);
/* As airlink_adb_pair, using the port shown on the six-digit pairing screen.
 * A port of 0 uses mDNS discovery. */
uint64_t airlink_adb_pair_port(AirlinkNode* node, const char* dir, const char* code, uint16_t port);
uint64_t airlink_adb_shell(AirlinkNode* node, const char* dir, const char* command);
/* As airlink_adb_shell, using the TCP port shown on Android's Wireless debugging screen.
 * A port of 0 uses the normal mDNS discovery path. */
uint64_t airlink_adb_shell_port(AirlinkNode* node, const char* dir, const char* command, uint16_t port);

void airlink_free_string(char* s);

/* Cloud drives (Linux and Windows; on Android they do nothing and return 0 or an empty state).
 * Providers: "onedrive", "dropbox", "gdrive". An entry is
 *   {"id","name","folder":bool,"size","modified" (RFC 3339 or ""),"kind" (Google's document type or "")}
 * and its id is what the provider names it by (a Dropbox path); the root folder is "".
 * Every call but airlink_cloud_state and airlink_cloud_cancel returns an operation (0 if it could
 * not start) whose result comes as an op_result event. Besides:
 *   {"event":"cloud_auth","op":N,"url":"..."}: open this sign-in page in the browser.
 *   {"event":"cloud_progress","op":N,"done":B,"total":B}: a download's or an upload's bytes.
 * Sign-ins are kept in the system keyring, the accounts in <data_dir>/cloud/accounts.json. */

/* {"providers":[...] (those this build can sign in to), "accounts":[{"id","provider","name","email"}],
 *  "mountable":bool (drives can be mounted here: Linux with FUSE), "mounted":{"<account>":"<folder>"}} */
char* airlink_cloud_state(AirlinkNode* node);
/* Value: the account. Waits up to 5 minutes for the browser. */
uint64_t airlink_cloud_connect(AirlinkNode* node, const char* provider);
/* The app's language (English, else Turkish) for the page the browser shows after signing in and
 * the sign-in's errors. Not tied to a node. */
void airlink_cloud_set_english(bool english);
uint64_t airlink_cloud_disconnect(AirlinkNode* node, const char* account);
/* Value: [entry], folders first. */
uint64_t airlink_cloud_list(AirlinkNode* node, const char* account, const char* folder);
uint64_t airlink_cloud_search(AirlinkNode* node, const char* account, const char* query);
/* Value: {"used","total"} in bytes; total 0 when unknown. */
uint64_t airlink_cloud_quota(AirlinkNode* node, const char* account);
/* entry_json: an entry from a listing. Value: the downloaded file's path (in dir; a taken name
 * gets " (2)"). Google's documents come as Office files. */
uint64_t airlink_cloud_download(AirlinkNode* node, const char* account, const char* entry_json, const char* dir);
/* Uploads a local file, or a folder with all it holds, into folder. Value: the new entry. */
/* A small JPEG/PNG of an image or a video entry, cached in dir. Value: its path, or null. */
uint64_t airlink_cloud_thumbnail(AirlinkNode* node, const char* account, const char* entry_json, const char* dir);
uint64_t airlink_cloud_upload(AirlinkNode* node, const char* account, const char* folder, const char* path);
uint64_t airlink_cloud_create_folder(AirlinkNode* node, const char* account, const char* parent, const char* name);
/* Value: the renamed entry (a Dropbox entry's id changes with its name). */
uint64_t airlink_cloud_rename(AirlinkNode* node, const char* account, const char* id, const char* name);
/* To the drive's recycle bin. */
uint64_t airlink_cloud_delete(AirlinkNode* node, const char* account, const char* id);
/* Mounts (mount true) or unmounts an account's drive as a folder the file manager shows, with a
 * place in its sidebar (Dolphin, GNOME Files). Value: the folder, or null. Mounted drives are
 * mounted again as AirLink starts, and unmounted as it stops. */
uint64_t airlink_cloud_mount(AirlinkNode* node, const char* account, bool mount);
/* Stops a running operation; its op_result fails with "cancelled". False if it is not running. */
bool airlink_cloud_cancel(AirlinkNode* node, uint64_t op);

#ifdef _WIN32
/* Windows: the paired phone's Bluetooth audio. Phones are matched by their Bluetooth name
 * (or the only paired one).
 *   airlink_win_call_audio_*: the PC as the phone's HFP hands-free unit during a call; needs
 *     the packaged install (restricted phoneLineTransportManagement capability). Phase:
 *     0 off, 1 connecting, 2 waiting for the phone's Bluetooth route, 3 active, 4 error;
 *     status_out (may be NULL) gets a message to free with airlink_free_string.
 *   airlink_win_player_bluetooth: the PC as an A2DP sink for the phone while phone is
 *     non-empty (NULL or "" closes it); its status is freed with airlink_free_string. */
bool airlink_win_call_audio_supported(void);
void airlink_win_call_audio_start(const char* phone);
void airlink_win_call_audio_stop(void);
int32_t airlink_win_call_audio_phase(char** status_out);
void airlink_win_player_bluetooth(const char* phone);
char* airlink_win_player_bluetooth_status(void);
#endif

/* Updates (GitHub releases of kasimtmc/AirLink). airlink_update_check's value: the latest release
 * when newer than this build, {"version","tag","notes","page","assets":[{"name","url","size"}]},
 * else null. airlink_update_download fetches one of its files into dir, checked against the
 * release's SHA256SUMS (sums: its URL, or ""): {"event":"update_progress","op","done","total"}
 * events; value: the file's path. */
uint64_t airlink_update_check(AirlinkNode* node);
uint64_t airlink_update_download(AirlinkNode* node, const char* url, const char* sums, const char* dir);

/* A paired phone as this computer's touchpad, presenter or gamepad (remote.* / gamepad.*
 * messages, passed on by the app for the phones it allows): NULL when played, else an error to
 * free (a gamepad couldn't be made: no /dev/uinput access, no ViGEmBus). */
char* airlink_remote_message(const char* peer_id, const char* kind, const char* body_json);
/* Whether a phone may drive this computer: its input is then played as it arrives, and the app
 * hears only its remote.stop and any input that failed (to be passed on as before). */
void airlink_remote_allow(const char* peer_id, bool allowed);
/* [{"peer","kind","body"}]: messages for the phones (a gamepad's rumble). */
char* airlink_remote_poll(void);
void airlink_remote_stop_all(void);
/* The game played here (Steam): {"app": id (0 none), "name", "colors": ["#rrggbb", ...]}. */
char* airlink_game_now(void);
/* {"pointer": bool, "gamepad": ""}: what can be made here ("gamepad" names what is missing). */
char* airlink_remote_available(void);

#ifdef __cplusplus
}
#endif

#endif /* AIRLINK_H */
