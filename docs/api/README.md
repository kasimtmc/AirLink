# AirLink API

AirLink connects your phone and computers on the local network. Its local API lets other apps on the same device use that connection:
- list the paired devices;
- send them files and follow the transfers;
- browse a paired device's files, photos, videos and music;
- fetch those files, or play them without downloading.

The API is the same on Linux, Windows and Android: JSON requests and answers, one object per line. This page covers API version **5**.

*[Türkçe](README.tr.md)*

## Quick start

On Linux, with AirLink running:

```python
import json, os, socket

s = socket.socket(socket.AF_UNIX)
s.connect(os.environ["XDG_RUNTIME_DIR"] + "/airlink-api.sock")
f = s.makefile("rwb")

def call(id, method, params={}):
    f.write((json.dumps({"id": id, "method": method, "params": params}) + "\n").encode())
    f.flush()
    while True:
        line = json.loads(f.readline())
        if line.get("id") == id:
            return line

print(call(1, "hello", {"name": "My App", "scopes": ["basic"]}))
print(call(2, "devices"))
```

The first `hello` answers `"state": "asking"` and AirLink asks the user. When the user allows it, `devices` lists the paired devices.

## Connecting

| Platform | Where | Notes |
|---|---|---|
| Linux | Unix socket `$XDG_RUNTIME_DIR/airlink-api.sock` (else `/tmp/airlink-api-<uid>.sock`) | Only the user's own programs can open it (mode 0600). |
| Windows | Named pipe `\\.\pipe\airlink-api-<user name>` | Only the user's own programs; no connections from other computers. |
| Android | `ContentResolver.call(Uri.parse("content://com.plyg.airlink.api"), "request", <request line>, null)` | One request per call; see below. |

The address exists only while AirLink runs. If you can't connect, AirLink isn't running.

### On Android

```kotlin
val uri = Uri.parse("content://com.plyg.airlink.api")

fun call(line: String): String? =  // on a worker thread: it waits for the answer
    context.contentResolver.call(uri, "request", line, null)?.getString("response")

val answer = call("""{"id":1,"method":"hello","params":{"name":"My App","scopes":["basic"]}}""")
```

- Declare the provider in your manifest so that Android 11 and later let your app see it:
  `<queries><provider android:authorities="com.plyg.airlink.api" /></queries>`
- `call` returns a Bundle; its `"response"` is the answer line. If AirLink isn't installed, `call` throws `IllegalArgumentException` (an unknown provider).
- The call blocks until the answer comes, at most 25 seconds. Never make it on the UI thread.
- Events aren't pushed. Ask for them in a loop on a worker thread:
  - Send `{"id": …, "method": "events", "params": {"wait_ms": 20000}}`.
  - It returns `"result": [<event>, …]`: everything since your last call. It waits up to `wait_ms` for at least one.
  - Up to 1000 events are kept for your app.
- AirLink doesn't need to be on screen: its background service answers.

## Lines

- **Request:** `{"id": <any JSON value>, "method": "<name>", "params": {…}}`. `params` may be left out.
- **Answer:** `{"id": <the same>, "result": …}` or `{"id": <the same>, "error": {"code": "<code>"}}`. Answers can come in any order; match them by `id`.
- **Event:** `{"event": "<name>", …}`, with no `id`. Desktop connections get events after `subscribe`; `access` and `files.got` events always come.

## Access

AirLink asks the user before an app can use it.

- **plyGround's own apps** (Gallery, File Manager, Player) need no permission.
  - On Android, they are the apps signed with AirLink's key.
  - On a computer, AirLink recognizes them by their program name (`gallery`, `sergi`, `raf`, `player`, optionally with a `plyground-` prefix).
- **Every other app** can use the API only if both of these are true:
  1. The user turned on **Settings → Other apps → Let other apps use AirLink**. It is off by default. While it is off, every request answers `apps_disabled`.
  2. The user allowed that app. AirLink asks the first time the app needs something, with **Allow** and **Decline**, in its window, its tray panel and a notification.

AirLink tells apps apart like this:

| Platform | What identifies the app |
|---|---|
| Linux | Its executable's path, or its Flatpak app id |
| Windows | Its `.exe` path |
| Android | Its package name |

The answer is remembered. The user can remove an app in **Settings → Other apps**; AirLink then asks it again the next time.

### Scopes

| Scope | Methods |
|---|---|
| `basic` | `devices`, `subscribe`, `send`, `transfers`, `cancel`, `received` |
| `files` | `files.*`, `media.*`: browsing, fetching, changing and deleting another device's files; photos, videos, music; streaming |

`hello`, `status`, `unsubscribe` and `events` need no scope.

### hello

Start with `hello`. It names your app in AirLink's question and lists the scopes you want, so the user is asked once:

```json
{"id": 1, "method": "hello", "params": {"name": "My App", "scopes": ["basic", "files"]}}
```

```json
{"id": 1, "result": {"api_version": 5, "app": "My App", "plyground": false, "state": "asking", "granted": []}}
```

`state` is one of:

| State | Meaning |
|---|---|
| `granted` | Everything asked for is allowed. |
| `asking` | The user is being asked now. An `access` event comes when they answer. |
| `denied` | The user declined. Nothing more is asked until they remove the app in Settings. |
| `disabled` | "Let other apps use AirLink" is off. |

`granted` lists the scopes allowed so far.

If you skip `hello`, the first request that needs a scope asks for that scope. It answers `asking`.

The `access` event is sent to every connection of your app:

```json
{"event": "access", "granted": ["basic", "files"], "denied": false}
```

On Android, read it from `events`.

## Methods

### Devices and transfers

| Method | Scope | Params | Result |
|---|---|---|---|
| `status` | — | — | `{api_version, ready, device_id, name, platform, fling_target}` |
| `devices` | basic | — | `[{id, name, platform, online, takes_fling}]`: every paired device. `platform` is `android`, `linux` or `windows`. |
| `subscribe` / `unsubscribe` | basic / — | — | `{}`. Starts or stops `transfer`, `devices` and `received` events on this connection. They also stop when the connection closes. |
| `send` | basic | `device` (an id; `""` for the last-used computer), `paths` (absolute files or folders on this device) | `{transfer_id}`. A folder keeps its structure. |
| `transfers` | basic | — | Transfer rows: the running ones, and the ended ones for a minute. |
| `cancel` | basic | `transfer_id` | `{}`. Works on any listed transfer, incoming ones too. |
| `received` | basic | — | The last 50 arrivals, oldest first: `[{transfer_id, device_id, paths, at}]`. `at` is milliseconds since 1970. |

**Transfer rows**

| Field | Meaning |
|---|---|
| `id`, `device_id` | The transfer and the other device. |
| `name` | The file being sent now. |
| `files_done`, `files_total`, `bytes_done`, `bytes_total` | Progress. |
| `state` | `queued`, `running`, `done`, `failed` or `cancelled`. A send waiting for the other device's user to accept stays `queued`. |
| `error` | A text when the transfer failed or was cancelled, else `""`. |
| `direction` | `outgoing` or `incoming`. |
| `origin` | `api` for transfers an app started, else `airlink`. |

### Another device's files (scope `files`)

Each of these takes `device`. Paths are the other device's own absolute paths, as `files.list` gives them.

| Method | Params | Result |
|---|---|---|
| `files.list` | `path` (`""` for its root) | `{path, root, entries: [{name, dir, size, mtime}]}` |
| `files.thumb` | `path` (a picture) | `{path, image}`: a small picture, base64. |
| `files.mkdir` | `path` (the parent folder), `name` | `{changed}`: the folder that changed. |
| `files.rename` | `path`, `name` | `{changed}` |
| `files.delete` | `paths` | `{changed}` |
| `files.copy` / `files.move` | `paths`, `dir` (both on that device) | `{changed}` |
| `files.get` | `paths`, `dest` (an absolute folder on this device; created if missing) | `{transfer_id}` at once. Then `transfer` events, then a `files.got` event with the final paths. |
| `files.upload` | `paths` (on this device), `dir` (on that device) | `{transfer_id}` |
| `files.read` | `path`, `offset` (default 0), `length` (default and at most 524288) | `{path, offset, size, data}`. `data` is base64 and shorter at the file's end; `size` is the whole file's size. |
| `files.stream` | `path` | `{url, size}`: see "Playing without downloading". |

What can be reached:
- A computer answers only while its **Settings → Share my files with paired devices** is on (else `not_shared`). Then its home folder can be browsed.
- A phone shares its storage when AirLink has All-files access (else `no_permission`).

Notes on `files.get`:
- A name that is taken in `dest` gets " (2)", " (3)" and so on.
- The `files.got` event is `{transfer_id, device_id, paths}`.
- On Android, AirLink needs All-files access to write outside its own folder. Without it, the files stay in AirLink's download folder, and `paths` says where they are.

### Photos, videos and music (scope `files`)

Each of these takes `device`. `kind` is `visual` (photos and videos; the default) or `audio` (music).

| Method | Params | Result |
|---|---|---|
| `media.list` | `kind`, `offset` (default 0) | `{offset, total, items}`, 120 items per page. `offset` 0 looks again; later pages page through that look. |
| `media.thumb` | `kind`, `id`, `size` (32–1024, default 256) | `{id, image}`: base64 JPEG or PNG, about `size` pixels on its longer side. For `audio`, the album cover. |

**A `visual` item:** `{id, name, path, album, size, date, video, width, height, duration}`

- Newest first.
- `album` is the folder it's in.
- `date` is when it was taken, in ms since 1970 (else the file's modification time).
- `width` and `height` are the stored size, before EXIF rotation.
- `duration` is a video's length in ms.

**An `audio` item:** `{id, name, path, size, date, title, artist, album, track, duration}`

- Sorted by artist, album, track, then title.
- `duration` is in ms.
- Unknown values: `track` is 0; `artist` and `album` are `""`.

Where the items come from:

| | Phone | Computer |
|---|---|---|
| Photos and videos | Android's media store | Its Pictures and Videos folders |
| Music | What Android counts as music | Its Music folder |
| Song tags | Android's media store | Read from MP3, FLAC, Ogg Vorbis/Opus, M4A and WAV |

On a computer:
- A video has no size, length or thumbnail.
- A song with no cover answers `no_thumb`.

Give an item's `path` to `files.get` to fetch it, or to `files.stream` to play it.

### Playing without downloading

`files.stream` returns a `url` like `http://127.0.0.1:<port>/<token>/<name>`. Give it to any player as an ordinary address: ExoPlayer/Media3, GStreamer, FFmpeg, libVLC, or a web view's `<audio>`/`<video>`.

How it works:
- AirLink answers `GET` and `HEAD`, with byte ranges (`Range`, `206 Partial Content`), so seeking works.
- `Content-Type` comes from the file's name.
- AirLink reads the file from the other device in 512 KiB pieces as the player asks, one piece ahead.

Things to know:
- The token is the address's only key. Don't share the address.
- The address works while AirLink runs. Ask again after AirLink restarts.
- On Android, your app must allow plain HTTP to 127.0.0.1. In `res/xml/network_security_config.xml`:

  ```xml
  <network-security-config>
    <domain-config cleartextTrafficPermitted="true">
      <domain includeSubdomains="false">127.0.0.1</domain>
    </domain-config>
  </network-security-config>
  ```

- If the other device can't give the first piece, the answer is `502`. If it fails later, the answer ends early.

## Events

| Event | Fields | Comes |
|---|---|---|
| `transfer` | `transfer`: a transfer row | after `subscribe`; at most 4 times a second while a transfer runs |
| `devices` | `devices`: as `devices` returns | after `subscribe`, when the paired devices change |
| `received` | `transfer_id`, `device_id`, `paths`, `at` | after `subscribe`, when files arrive (not those of `files.get`) |
| `files.got` | `transfer_id`, `device_id`, `paths` | always, when a `files.get` finishes |
| `access` | `granted`, `denied` | always, when the user answers for your app |

## Error codes

| Code | Meaning |
|---|---|
| `bad_request` | A missing or empty parameter, or a line that isn't a request. |
| `unknown_method` | No such method. |
| `not_ready` | AirLink is still starting. |
| `apps_disabled` | "Let other apps use AirLink" is off. |
| `asking` | The user is being asked now. Wait for the `access` event. |
| `denied` | The user declined your app. |
| `not_allowed` | AirLink couldn't tell which app you are. |
| `not_paired`, `device_offline`, `no_device` | That device can't be used now. |
| `read_failed` | A path on this device isn't absolute or doesn't exist. |
| `write_failed` | `dest` can't be created. |
| `timeout` | The other device didn't answer within 20 s: it went away, or its AirLink is too old for the method. On Android it can also mean the call's own 25 s ran out. |
| `no_thumb` | That item has no picture. |
| `is_a_folder` | `files.read` / `files.stream` on a folder. |
| `not_found`, `not_shared`, `no_permission`, `exists`, `bad_name`, `into_itself` | The other device's own answer. |

## More examples

### Windows (C#)

```csharp
using System.IO.Pipes;
using System.Text;

using var pipe = new NamedPipeClientStream(".", "airlink-api-" + Environment.UserName, PipeDirection.InOut);
pipe.Connect(2000);
var reader = new StreamReader(pipe, Encoding.UTF8);
var writer = new StreamWriter(pipe, new UTF8Encoding(false)) { AutoFlush = true };

writer.WriteLine("{\"id\":1,\"method\":\"hello\",\"params\":{\"name\":\"My App\",\"scopes\":[\"basic\"]}}");
Console.WriteLine(reader.ReadLine());
```

### Sending a file and following it (Python)

```python
call(1, "subscribe")
phone = next(d for d in call(2, "devices")["result"] if d["platform"] == "android" and d["online"])
transfer = call(3, "send", {"device": phone["id"], "paths": ["/home/me/photo.jpg"]})["result"]["transfer_id"]
while True:
    event = json.loads(f.readline())
    if event.get("event") == "transfer" and event["transfer"]["id"] == transfer:
        print(event["transfer"]["state"], event["transfer"]["bytes_done"])
        if event["transfer"]["state"] in ("done", "failed", "cancelled"):
            break
```

### Playing a song from the phone (Kotlin, Media3)

```kotlin
val songs = JSONObject(call("""{"id":2,"method":"media.list","params":{"device":"$phoneId","kind":"audio"}}"""))
    .getJSONObject("result").getJSONArray("items")
val path = songs.getJSONObject(0).getString("path")
val url = JSONObject(call("""{"id":3,"method":"files.stream","params":{"device":"$phoneId","path":${JSONObject.quote(path)}}}"""))
    .getJSONObject("result").getString("url")
player.setMediaItem(MediaItem.fromUri(url))
player.prepare()
player.play()
```

## Versions

`status` and `hello` return `api_version`. Each version only adds to the one before, so an app written for an older version keeps working.

| Version | Added |
|---|---|
| 5 | `media.list`, `media.thumb`, `files.read`, `files.stream`, `received`; other apps (`hello`, scopes, the `access` event) |
| 4 | The API on Linux and Windows; another device's files (`files.*`); phones in `devices` |
| 3 | Android only: `send`, `transfers`, `cancel`, `devices` for plyGround's apps |

The messages between AirLink devices that these methods rely on are described in [protocol.md](../protocol.md).
