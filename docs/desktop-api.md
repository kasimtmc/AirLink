# AirLink's local API (API 5)

plyGround's apps (Sergi, Raf, Player) talk to the AirLink running on the same device with JSON requests
and answers, one object a line. On Linux and Windows that goes over a local socket. Android keeps
apps out of each other's sockets, so there each request is one call on AirLink's provider.

Android also keeps its earlier interface (the `com.plyg.airlink.api` provider and the
`SEND_TO_DEVICE` / `CANCEL_TRANSFER` activities: Gallery's `docs/airlink-contract.md`).
`api_version` is 5 on both.

One connection serves all three apps. Each kind of content has its own methods: devices and
transfers, another device's files (`files.*`), its photos, videos and music (`media.*`), and
what came in (`received`).

## Where

| Platform | Address | Who may connect |
|---|---|---|
| Linux | `$XDG_RUNTIME_DIR/airlink-api.sock` (else `/tmp/airlink-api-<uid>.sock`) | the user (the file is 0600) |
| Windows | named pipe `\\.\pipe\airlink-api-<user name>` | the user (default pipe security, no remote clients) |
| Android | `ContentResolver.call(Uri.parse("content://com.plyg.airlink.api"), "request", <request line>, null)` | apps holding `com.plyg.permission.AIRLINK_API`, i.e. signed with AirLink's key. Others get a SecurityException. |

The address exists only while AirLink runs. Not being able to connect means AirLink isn't running.

**On Android**

- The call returns a Bundle whose `"response"` is the answer line.
- The call blocks the calling thread until the answer comes, at most 25 s. Don't make it on the UI thread.
- Events aren't pushed. Call `{"id": …, "method": "events", "params": {"wait_ms": 20000}}` in a loop on a worker thread; it returns `result: [<event>, …]`, everything that came since the last call. It waits up to `wait_ms` for at least one event.
- Events are kept per app, up to 1000. `subscribe` decides whether `transfer`, `devices` and `received` events are kept; `files.got` is always kept.
- Before the core has started, the answer is `not_ready`.
- AirLink doesn't need to be on screen: its service answers in the background.

## Lines

- A request: `{"id": <any JSON>, "method": "<name>", "params": {…}}`. `params` may be left out.
- The answer, sooner or later and not necessarily in order: `{"id": <same>, "result": …}` or `{"id": <same>, "error": {"code": "<code>"}}`.
- An event (after `subscribe`, and `files.got` always): `{"event": "<name>", …}`, with no `id`.

### Error codes

| Code | Meaning |
|---|---|
| `bad_request` | Missing or empty parameter, or a line that isn't a request. |
| `unknown_method` | No such method. |
| `not_ready` | The core hasn't started yet. |
| `not_paired`, `device_offline`, `no_device` | The device can't be used now. |
| `read_failed` | A path isn't absolute or doesn't exist. |
| `write_failed` | `dest` can't be made. |
| `not_allowed` | Android only: the caller isn't one of plyGround's apps. |
| `timeout` (Android) | The call's own 25 s ran out. |
| `timeout` | The other device didn't answer in 20 s (it went away, or its AirLink is older than the method: API 4 for `files.*`, API 5 for `media.*`, `files.read` and `files.stream`). |
| `no_thumb` | `media.thumb`: that item has no picture (a video on a computer, a song without a cover). |
| `is_a_folder` | `files.read` / `files.stream` on a folder. |

The other device's own errors pass through unchanged: `not_found`, `not_shared` (a computer
with "share my files" off), `no_permission` (a phone without file access), `exists`,
`bad_name`, `into_itself`, or an OS message.

## Methods

| Method | Params | Result |
|---|---|---|
| `status` | — | `{api_version, ready, device_id, name, platform, fling_target}` |
| `devices` | — | `[{id, name, platform, online, takes_fling}]`: every paired device, phones too (see the note below). |
| `subscribe` / `unsubscribe` | — | `{}`. Events start or stop on this connection. They also stop when it closes. |
| `send` | `device` (id; `""` for the fling target), `paths` (absolute files or folders) | `{transfer_id}`. A folder keeps its relative paths. |
| `transfers` | — | Transfer rows: running ones, and ended ones for a minute. |
| `cancel` | `transfer_id` | `{}`. Works on any listed transfer, incoming ones too. |
| `received` | — | The last 50 arrivals, oldest first: `[{transfer_id, device_id, paths, at}]` (`at`: ms since 1970). The same as the `received` event. |

### Another device's files

All of these take `device`. Paths are the other device's absolute paths, as `files.list` gives them.

| Method | Params | Result |
|---|---|---|
| `files.list` | `path` (`""` for its root) | `{path, root, entries: [{name, dir, size, mtime}]}` |
| `files.thumb` | `path` (a picture) | `{path, image}`: a small picture, base64. Other files give `not_a_picture`. |
| `files.mkdir` | `path` (the folder), `name` | `{changed}`: the folder that changed. |
| `files.rename` | `path`, `name` | `{changed}` |
| `files.delete` | `paths` | `{changed}` |
| `files.copy` / `files.move` | `paths`, `dir` (both on that device) | `{changed}` |
| `files.get` | `paths`, `dest` (a folder here, absolute; made if missing) | `{transfer_id}` at once. Then `transfer` events, then `files.got`. |
| `files.upload` | `paths` (here), `dir` (there) | `{transfer_id}` |
| `files.read` | `path`, `offset` (default 0), `length` (default and at most 524288) | `{path, offset, size, data}`: `data` is base64 (fewer bytes at the end), `size` the whole file's. |
| `files.stream` | `path` | `{url, size}`: see below. |

**`files.stream`: playing without downloading**

- `url` is `http://127.0.0.1:<port>/<token>/<name>`. Give it to a player (ExoPlayer, Media3, GStreamer, FFmpeg, a browser's `<audio>`/`<video>`) as an ordinary address.
- It answers `GET` and `HEAD`, with byte ranges (`Range: bytes=…`, 206), so seeking works. `Content-Type` comes from the name.
- AirLink reads the file from the other device in 512 KiB pieces as the player asks, one piece ahead.
- The token is the only key: keep the address to yourself. It works while AirLink runs (the 512 last used are kept); ask again after AirLink restarts.
- On Android, the player's app must allow plain HTTP to 127.0.0.1 (a `network_security_config` with `<domain includeSubdomains="false">127.0.0.1</domain>` under `cleartextTrafficPermitted="true"`).
- A device that can't give a piece: the first one before the answer starts gives 502; a later one ends the answer early.

### Another device's photos, videos and music

All of these take `device`. `kind` is `visual` (photos and videos; the default) or `audio` (music).

| Method | Params | Result |
|---|---|---|
| `media.list` | `kind`, `offset` (default 0) | `{offset, total, items}`, 120 items a page. Ask with `offset` 0 first: that one looks again; later pages come from that look. |
| `media.thumb` | `kind`, `id` (from `media.list`), `size` (32–1024, default 256) | `{id, image}`: base64 JPEG or PNG, about `size` pixels on its longer side (a computer's can be up to twice that). For `audio`, the song's cover. |

A `visual` item: `{id, name, path, album, size, date, video, width, height, duration}`.

- `album` is the folder it is in; `date` is when it was taken (ms since 1970; else its file's time).
- `width` and `height` are as stored (before EXIF rotation). `duration` is a video's, in ms.
- Newest first.
- On a computer: its pictures and videos folders. `width`/`height` are 0 for HEIC and AVIF, and for videos; a video's `duration` is 0 and it has no `media.thumb`.

An `audio` item: `{id, name, path, size, date, title, artist, album, track, duration}`.

- Sorted by artist, album, track, then title. `duration` in ms; `track` 0 if unknown; `artist` and `album` `""` if unknown.
- On a phone: what MediaStore counts as music. On a computer: its music folder (`XDG_MUSIC_DIR`, else `~/Music`; Windows `%USERPROFILE%\Music`). Tags are read from MP3 (ID3v2/v1), FLAC, Ogg Vorbis/Opus, MP4/M4A and WAV; a file without a title gets its name.
- Covers: embedded pictures (MP3, FLAC, M4A on a computer); on a phone, Android's album art (Android 10 and later).

`path` is the device's own: give it to `files.get` to fetch the file, `files.stream` to play it.
A computer answers only when "Share my files with paired devices" is on (`not_shared`
otherwise); a phone needs All-files access (`no_permission`).

**`files.get` details**

- The files go into `dest`. A name that is taken there gets " (2)", " (3)" and so on.
- The `files.got` event carries `{transfer_id, device_id, paths}`: where each top-level item ended up.
- On Android, AirLink needs All-files access to write outside its own folder. Without it, an item stays in AirLink's download folder, and `paths` says so.
- Its transfer row has `origin` `api`.
- An error from the other device (for example `not_found`) ends the transfer as `failed`, with that code in `error`.

## Events

- `{"event": "transfer", "transfer": <row>}`: a transfer changed. While a transfer runs, this comes at most four times a second.
- `{"event": "devices", "devices": [...]}`: the paired devices changed.
- `{"event": "files.got", ...}`: see `files.get`.
- `{"event": "received", "transfer_id", "device_id", "paths", "at"}`: files came from a device and are in `paths` (what `files.get` fetched and folder syncs aren't told here).

### A transfer row

Its fields, in order:

- `id`, `device_id`, `name` (the file going now; `""` for AirLink's own transfers)
- `files_done`, `files_total`, `bytes_done`, `bytes_total`
- `state`: `queued`, `running`, `done`, `failed` or `cancelled`
- `error`: `""` unless the transfer failed or was cancelled (a text, not a code)
- `direction`: `outgoing` or `incoming`
- `origin`: `api` for what an app started, `airlink` for everything else

These are the same as Android's `/transfers` columns.

## Changes in API 5

- **New:** `media.list` and `media.thumb` (photos, videos, music; thumbnails at a size), `files.read` (a piece of a file), `files.stream` (an HTTP address that plays the file), `received` (method and event).
- Nothing else changed: API 4 requests work as they did.
- **For AirLink's own peers:** new messages `media.list` → `media.page`, `media.thumb` → `media.picture` and `files.read` → `files.data`, all with `req`; their errors come as `files.error`.

## Changes in API 4

- **Phones are in the device list.** `devices` (here and in Android's `/devices`) now lists paired phones too. Apps that send only to computers should filter on `platform != "android"`.
- **Phones can be targets.** `send` and Android's `SEND_TO_DEVICE` now accept a phone.
- **New: this API on all three platforms.** Sockets on the desktop; the provider's `call("request")` on Android. On the Android provider's queries and activities nothing else changed.
- **For AirLink's own peers:** `files.*` messages may carry `req`, which comes back in their answer. `files.get` may carry `transfer_id`, which the sender then uses.
