<p align="center">
  <img src="AirLink_assets/icons/Square150x150Logo.png" width="96" alt="">
</p>
<h1 align="center">AirLink</h1>
<p align="center">
  <b>Your Linux, Windows and Android devices, linked on your own network.</b><br>
  No account, no cloud: devices find each other, pair once with a six-digit code, and talk directly over an encrypted connection.
</p>
<p align="center">
  <a href="https://github.com/kasimtmc/AirLink/releases/latest"><img src="https://img.shields.io/github/v/release/kasimtmc/AirLink?label=download&color=4f46e5" alt="Download"></a>
  <img src="https://img.shields.io/badge/platforms-Linux%20%C2%B7%20Windows%20%C2%B7%20Android-555" alt="Linux, Windows, Android">
  <a href="https://plyground.org/airlink/"><img src="https://img.shields.io/badge/website-plyground.org%2Fairlink-555" alt="Website"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-Sustainable%20Use%201.0-555" alt="License"></a>
</p>
<p align="center"><b>English</b> · <a href="README.tr.md">Türkçe</a></p>
<p align="center">
  <sub>Also from me: <b>Sergi</b>, a photo and video gallery. It plays almost any video, edits photos and videos, and has on-device AI tools (background and object removal, enhance, search by what is in a photo), beautify, layers, watermarks and collages. Works together with AirLink. Android first; Linux and Windows to follow.</sub><br>
  <a href="https://github.com/kasimtmc/Sergi"><img src="https://img.shields.io/badge/GitHub-kasimtmc%2FSergi-181717?logo=github" alt="Sergi on GitHub"></a>
</p>
<!--
<p align="center">
  <a href="https://github.com/kasimtmc/KompozR"><img src="https://raw.githubusercontent.com/kasimtmc/KompozR/main/docs/badges/kompozr-badge-animated.svg" alt="Powered by KompozR · Written in Rust"></a>
</p>
-->

<table align="center"><tr><td align="center"><img src="AirLink_assets/framed/devices.png" width="440" alt="AirLink's Devices tab"></td><td align="center"><a href="AirLink_assets/video/panel-send.mp4"><img src="AirLink_assets/video/panel-send.webp" width="440" alt="Files sent from the tray panel, with the progress under the device"></a><br><sub>Sending from the tray panel (<a href="AirLink_assets/video/panel-send.mp4">video</a>)</sub></td></tr></table>

<details>
<summary><b>Take a look at the other screenshots</b></summary>
<br>
<table>
<tr><td align="center"><a href="AirLink_assets/framed/transfers.png"><img src="AirLink_assets/framed/transfers.png" width="240" alt="Transfers"></a><br><sub>Transfers</sub></td><td align="center"><a href="AirLink_assets/framed/files.png"><img src="AirLink_assets/framed/files.png" width="240" alt="Phone files"></a><br><sub>Phone files</sub></td><td align="center"><a href="AirLink_assets/framed/gallery.webp"><img src="AirLink_assets/framed/gallery.webp" width="240" alt="Gallery"></a><br><sub>Gallery</sub></td></tr>
<tr><td align="center"><a href="AirLink_assets/framed/messages.png"><img src="AirLink_assets/framed/messages.png" width="240" alt="Messages"></a><br><sub>Messages</sub></td><td align="center"><a href="AirLink_assets/framed/calls.png"><img src="AirLink_assets/framed/calls.png" width="240" alt="Calls"></a><br><sub>Calls</sub></td><td align="center"><a href="AirLink_assets/framed/apps.png"><img src="AirLink_assets/framed/apps.png" width="240" alt="Phone apps"></a><br><sub>Phone apps</sub></td></tr>
<tr><td align="center"><a href="AirLink_assets/framed/cloud.png"><img src="AirLink_assets/framed/cloud.png" width="240" alt="Cloud drives"></a><br><sub>Cloud drives</sub></td><td align="center"><a href="AirLink_assets/framed/clipboard.png"><img src="AirLink_assets/framed/clipboard.png" width="240" alt="Clipboard"></a><br><sub>Clipboard</sub></td><td align="center"><a href="AirLink_assets/framed/settings.png"><img src="AirLink_assets/framed/settings.png" width="240" alt="Settings"></a><br><sub>Settings</sub></td></tr>
<tr><td align="center"><a href="AirLink_assets/framed/tray.png"><img src="AirLink_assets/framed/tray.png" width="240" alt="Tray panel"></a><br><sub>Tray panel</sub></td><td align="center"><a href="AirLink_assets/framed/touchpad.png"><img src="AirLink_assets/framed/touchpad.png" width="150" alt="Touchpad"></a><br><sub>Touchpad</sub></td><td align="center"><a href="AirLink_assets/framed/presenter.png"><img src="AirLink_assets/framed/presenter.png" width="150" alt="Presenter"></a><br><sub>Presenter</sub></td></tr>
<tr><td colspan="3" align="center"><a href="AirLink_assets/framed/gamepad.webp"><img src="AirLink_assets/framed/gamepad.webp" width="740" alt="Gamepad"></a><br><sub>Gamepad</sub></td></tr>
<tr><td colspan="3" align="center"><a href="AirLink_assets/framed/desktop.webp"><img src="AirLink_assets/framed/desktop.webp" width="740" alt="AirLink and its tray panel on a KDE desktop"></a><br><sub>The window and the tray panel</sub></td></tr>
<tr><td colspan="3" align="center"><img src="AirLink_assets/framed/tray-notifications.png" width="175" alt="Tray panel: notifications"> <img src="AirLink_assets/framed/tray-messages.png" width="175" alt="Tray panel: messages"> <img src="AirLink_assets/framed/tray-calls.png" width="175" alt="Tray panel: calls"> <img src="AirLink_assets/framed/tray-contacts.png" width="175" alt="Tray panel: contacts"><br><sub>The tray panel's tabs: notifications, messages, calls, contacts</sub></td></tr>
</table>
</details>

**Contents:** [Features](#features) · [Status](docs/releases/status.md) · [Download](#download) · [Building](#building) · [Command-line tool](#command-line-tool) · [License](#license)

## Features

Click a feature to see more. Everything works between your own devices on your network; nothing goes through a server of AirLink's (there is none).

<details open>
<summary><b>Fling to send</b>: push the phone toward the computer, and what's on its screen goes there</summary>
<br>
<p align="center"><img src="AirLink_assets/anim-toon/fling.svg" width="760" alt="Pushing the phone toward the computer sends the photo on its screen"></p>

A quick push of the phone, away from you and toward the computer, sends what you are looking at: the photo or video open in the gallery, the files you shared to AirLink, or the clipboard's text. It goes to the computer you used last, and the phone gives a short buzz. Turn it on in **Settings → Features**.
</details>

<details open>
<summary><b>Files and transfers</b>: send files and folders between any two devices</summary>
<br>
<p align="center"><img src="AirLink_assets/anim-toon/transfers.svg" width="760" alt="Dragging a file onto the phone's card sends it to the phone"></p>

- Drag files onto a device, use the phone's share sheet, or **Send with AirLink** in Explorer's, Dolphin's or GNOME Files' right-click menu.
- In the tray panel, **Ctrl+V** sends what you copied (files, or else text) to the chosen device; files can be dropped onto it too.
- A transfer under way can be cancelled from either device; nothing half-received is kept.
- A **trusted** device's files are saved without asking.
- **Transfers** keeps the history: search, open, show in the folder, send on, delete; as a list or a grid with thumbnails.

<img src="AirLink_assets/framed/transfers.png" width="760" alt="Transfers">
</details>

<details>
<summary><b>Phone files and gallery</b>: the phone's storage on the computer, as in a file manager</summary>
<br>
<p align="center"><img src="AirLink_assets/anim-toon/phonefiles.svg" width="760" alt="Downloading the phone's photos and uploading a file to it"></p>

- **Files** browses the phone's storage: folders, thumbnails of photos and videos, a list or a grid, hidden files on request.
- Click a file to open it on the computer (it is fetched first). Download, upload (a button or drag and drop), rename, delete and make folders; select several at once.
- **Gallery** shows the phone's photos and videos, newest first, with video lengths; open one or download a selection.
- The phone asks once for **All files access**.

<img src="AirLink_assets/framed/files.png" width="760" alt="Phone files">
<img src="AirLink_assets/framed/gallery.webp" width="760" alt="Gallery">
</details>

<details>
<summary><b>Folder sync</b>: a computer folder and a phone folder kept the same, both ways</summary>
<br>
<p align="center"><img src="AirLink_assets/anim-toon/sync.svg" width="760" alt="A folder kept the same on the phone and the computer"></p>

Open a folder in **Files** and press its sync button, then choose a folder on the computer. While the phone is connected, new, changed and deleted files go across every minute.

- What is deleted on the computer goes to the trash.
- A file changed on both sides keeps its older copy under a "conflict" name.
- If one side suddenly looks empty (a card removed, a permission gone), nothing is deleted on the other.
- Manage syncs in **Settings → Phone**: sync now, remove, and see how the last one went.
</details>

<details>
<summary><b>Remote: touchpad, presenter and gamepad</b>: the phone drives the computer</summary>
<br>
<p align="center"><img src="AirLink_assets/anim-toon/remote.svg" width="760" alt="The phone as a touchpad and a presenter"></p>
<p align="center"><img src="AirLink_assets/anim-toon/gamepad.svg" width="760" alt="The phone as a gamepad"></p>

**Remote** on a computer's card turns the phone into its:

- **Touchpad**: one finger moves the pointer, a tap clicks, two fingers scroll or right-click, tap and hold drags. Mouse buttons and keys (Esc, Tab, Enter, arrows, media and volume) under it.
- **Presenter**: large next and previous, start, blank and end, with a timer.
- **Gamepad**, laid out as a DualSense: sticks (a quick double press is L3/R3), d-pad, face buttons, L1/L2/R1/R2, Create, Options, the home button, the touchpad, the phone's motion sensor and the game's rumble; each press is felt with a light tap.
  - **On Linux it is a real DualSense** to games (Steam included): with a one-time udev rule (**Settings → Phone → Install**, or the .deb) the kernel's own DualSense driver runs it. The light bar colour a game sets glows round the touchpad on the phone; without one it breathes white.
  - **Microphone:** the phone's microphone is the controller's, a source named *DualSense Wireless Controller* on the computer (Linux, PipeWire). Its button shows how loud it hears, and turns orange when a game mutes it.
  - **A painting of the game:** the computer finds the Steam game being played and sends its cover's colours and mood (never the cover). The phone paints flames, waves, brush strokes, splashes or neon in them, as a custom controller skin. It can be turned off.
  - **Do Not Disturb** while the phone is a gamepad, if you turn it on in the phone's Settings.
  - On Windows it is a DualShock 4 through [ViGEmBus](https://github.com/nefarius/ViGEmBus) (sticks, buttons and triggers for now).

A trusted phone connects right away; another one asks on the computer first.

<table><tr>
<td><img src="AirLink_assets/framed/touchpad.png" width="220" alt="Touchpad"></td>
<td><img src="AirLink_assets/framed/presenter.png" width="220" alt="Presenter"></td>
</tr></table>
<img src="AirLink_assets/framed/gamepad.webp" width="760" alt="Gamepad">
</details>

<details>
<summary><b>Messages</b>: SMS and photo messages on the computer</summary>
<br>
<p align="center"><img src="AirLink_assets/anim-toon/messages.svg" width="760" alt="Reading and answering a message on the computer"></p>

- Read conversations, write new messages and pick recipients from your contacts.
- MMS pictures show in the conversation; click one to open it full size.
- Opening a conversation on the computer marks it read on the phone too and clears its notification there (with advanced mode, AirLink may write the read state).

<img src="AirLink_assets/framed/messages.png" width="760" alt="Messages">
</details>

<details>
<summary><b>Calls</b>: answer and handle calls from the computer</summary>
<br>
<p align="center"><img src="AirLink_assets/anim-toon/calls.svg" width="760" alt="Answering a call on the computer"></p>

- A ringing call shows on the computer: answer, decline, or decline with a message.
- During a call: hang up, hold, mute, the keypad, speaker, Bluetooth or earpiece, and the volume. The tray panel's calls tab turns into a small call screen.
- Talk from the computer: call audio goes over Bluetooth (HFP) to a paired Linux PC.
- The call log, contacts and a dialer.

<img src="AirLink_assets/framed/calls.png" width="760" alt="Calls">
</details>

<details>
<summary><b>Notifications, battery and find my phone</b></summary>
<br>
<p align="center"><img src="AirLink_assets/anim-toon/alerts.svg" width="760" alt="A notification answered on the computer, a battery alert and find my phone"></p>
<p align="center"><img src="AirLink_assets/anim-toon/lock.svg" width="760" alt="The computer locks when the phone leaves"></p>

- The phone's notifications appear on the computer; dismiss or reply to them from there.
- The phone's battery and charging state show on its card. The computer says when the battery drops below 20% and 10%, or is full on the charger.
- **Find my phone** rings it at full volume, even in silent mode.
- **Lock when the phone leaves**: the computer locks itself once the phone has been off its network for the time you choose.
- What's playing on the phone shows in the tray panel, with play, pause, next and previous.

<img src="AirLink_assets/framed/settings.png" width="760" alt="Settings: battery alerts, lock when the phone leaves, folder sync">
</details>

<details>
<summary><b>Phone screen and apps</b>: the phone on the computer, and the computer on the phone</summary>
<br>
<p align="center"><img src="AirLink_assets/anim-toon/screen.svg" width="760" alt="The phone's screen and an app in its own window on the computer"></p>

- The phone's screen in a window on the computer, with touch and swipe, Back, Home and Recents, and its sound.
- **Phone apps on the computer** (advanced mode): open any app from the phone's list in a window of its own, with mouse, keyboard and wheel, while the phone's own screen does something else. Right-click an app to add it to the computer's menu or desktop.
- **Control the computer from the phone**: the computer's screen on the phone, with touch as the mouse, keys and typing; the computer asks first.
- Streams use H.264, with JPEG as a fallback.

<img src="AirLink_assets/framed/apps.png" width="760" alt="Phone apps">
</details>

<details>
<summary><b>Cloud drives</b> (Linux and Windows): OneDrive, Dropbox and Google Drive</summary>
<br>
<p align="center"><img src="AirLink_assets/anim-toon/cloud.svg" width="760" alt="A cloud drive mounted and a file opened from it"></p>

- Each account in a tab of its own, with its provider's mark: browse, search, download, upload (files and folders, in parts), make folders, rename, delete, and send a file straight to a paired device.
- **Mount** shows a drive in Dolphin, GNOME Files or Explorer. Files are fetched only when opened, and the drive's own previews are used.
- Sign-in is in your browser and kept in the system keyring; files go between your computer and the provider directly.

<img src="AirLink_assets/framed/cloud.png" width="760" alt="Google Drive">
</details>

<details>
<summary><b>Tray panel, clipboard and more</b></summary>
<br>
<p align="center"><img src="AirLink_assets/anim-toon/tray.svg" width="760" alt="The tray panel"></p>
<p align="center"><img src="AirLink_assets/anim-toon/clipboard.svg" width="760" alt="The shared clipboard"></p>

- **Tray panel**: your devices and their actions, the phone's media, and tabs for notifications, messages, calls, contacts and each cloud drive. It stays open while you drag files onto it.
- **Clipboard**: what you copy goes to trusted devices (or only with the button); a history of it; copied passwords ask first and are hidden.
- **Updates**: AirLink finds a new version and updates itself.
- **Your names for devices**, trusted devices, starting at login, and English or Turkish, following the system.

<img src="AirLink_assets/framed/tray.png" width="760" alt="Tray panel">
</details>

Devices find each other with mDNS. You pair two devices once by comparing a 6-digit code shown on both screens; after that, all traffic goes over QUIC with mutual TLS.

## Download

Builds for Linux (AppImage, .deb, Flatpak, tar.gz), Windows (installer, portable zip) and Android (APK) are on the [Releases](https://github.com/kasimtmc/AirLink/releases) page.

**Windows 11's new right-click menu.** For **Send with AirLink** and **Paste from AirLink** to show in Windows 11's new menu, AirLink registers a small package signed with AirLink's own certificate (`CN=AirLink`, SHA-1 thumbprint `EFD7E178E14AB8275F8C3FB1553C53BD033464FD`; the public certificate is [`app/packaging/windows/shell/airlink-sign.cer`](app/packaging/windows/shell/airlink-sign.cer)). Windows installs such a package only when it trusts its certificate, so the installer asks first: if you say yes, it adds the certificate to the computer's **Trusted People** store, which needs administrator permission once. That store only lets packages signed with it install; it is not a root certificate and grants trust to nothing else. If you say no, nothing else changes: the entries stay in the classic menu (**Show more options**), and they show in the new menu too when Developer Mode is on. To decide again later, run the installer again; to take the trust back, remove "AirLink" from Trusted People in `certlm.msc`.

## Layout

```
core/airlink-core   Rust core library: protocol, discovery, pairing, transfers, messages, media streams
core/airlink-capi   C API over the core (include/airlink.h), used by the app
core/airlink-adb    Android wireless-debugging client for advanced mode (pairing, shell)
core/airlink-cloud  Cloud drives: OneDrive, Dropbox and Google Drive over their web APIs
core/airlink-mount  Cloud drives in the file manager: FUSE on Linux, the Cloud Files API on Windows
core/airlink-desktop  This computer's screen and input, shared with a phone
core/airlink-vinput Virtual mouse, keyboard and DualSense-like gamepad (uinput, SendInput, ViGEmBus)
core/airlink-cli    Command-line tool for development and testing
app/                The app: one C++20 code base for Linux, Windows and Android, with a Kompoz UI
app/android         Android Gradle project (Kotlin, package com.plyg.airlink), including the privileged helper
app/packaging       Desktop integration (menu entry, file manager menus)
docs/protocol.md    Wire protocol
```

The UI is built with [Kompoz](https://github.com/kasimtmc/kompoz), a Compose-style UI toolkit for C++. Once [KompozR](https://github.com/kasimtmc/KompozR), a declarative, cross-platform UI and application framework for Rust, is ready, the UI will move to Rust.

## Building

You need a Kompoz checkout next to AirLink at `../kompoz`. If it is somewhere else, pass `-DKOMPOZ_DIR=...`.

### Linux

Install the development packages for PipeWire and PulseAudio's simple API (`libpipewire-0.3-dev`, `libpulse-dev` on Debian-based systems), plus BlueZ, WirePlumber, `bluetoothctl` and `pactl` for call audio.

```bash
cmake -S app -B app/build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build app/build
```

```bash
./app/build/airlink
```

To add an application menu entry, "Open with" for any file, and "Send with AirLink" to the Dolphin and GNOME Files menus:

```bash
app/packaging/linux/install.sh
```

Run `install.sh --uninstall` to remove them again.

To start AirLink when you log in, turn on **Start at login** in Settings. It adds `~/.config/autostart/dev.airlink.AirLink.desktop`, which starts AirLink with `--background`: the window stays closed and AirLink waits in the tray.

#### KDE Plasma panel widget

On Plasma 6, `install.sh` also installs the AirLink panel widget (`app/packaging/linux/plasmoid`, id `dev.airlink.panel`) when `kpackagetool6` is available. It puts AirLink on the panel as an icon of its own: a click opens AirLink's tray panel under the icon (or starts AirLink), and the icon takes the tray icon's colors (blue starting, green connected, orange no devices, grey paused or not running, red error), read from `$XDG_RUNTIME_DIR/airlink.status` (for the Flatpak, `$XDG_RUNTIME_DIR/app/com.plyg.AirLink/airlink.status`).

The widget runs the binary `install.sh` was given (default `app/build/airlink`); pass another path to point it elsewhere, and run `install.sh` again after moving the build:

```bash
app/packaging/linux/install.sh /path/to/airlink
```

Then right-click the panel, choose **Add Widgets…** and drag **AirLink** onto it. If it isn't listed yet, restart the Plasma shell:

```bash
systemctl --user restart plasma-plasmashell
```

Releases include the widget as `AirLink-<version>.plasmoid`, for the AppImage, the tar.gz and the Flatpak. It finds AirLink itself: the binary AirLink last started from (it records its own path, an AppImage's file included, in `~/.local/state/airlink/launcher`), then `airlink` on the `PATH`, then the Flatpak. Start AirLink once before the first click. The .deb installs the widget for all users, so it needs no `.plasmoid`.

To package the widget for another machine with a fixed binary path instead (the path is filled in when it is packaged):

```bash
widget=$(mktemp -d) && cp -r app/packaging/linux/plasmoid/. "$widget" && \
  sed -i "s|@AIRLINK_BIN@|/path/to/airlink|" "$widget/contents/ui/main.qml" && \
  (cd "$widget" && python3 -m zipfile -c "$OLDPWD/AirLink.plasmoid" metadata.json contents) && rm -rf "$widget"
```

Install it with `kpackagetool6 --type Plasma/Applet --install AirLink.plasmoid` (`--upgrade` for a newer one), or in **Add Widgets… → Get New → Install Widget From Local File…**. `install.sh --uninstall` removes it, as does `kpackagetool6 --type Plasma/Applet --remove dev.airlink.panel`.

### Windows

Cross-compiled from Linux with MinGW-w64. The result is a single `.exe` that depends only on Windows' own DLLs.

```bash
rustup target add x86_64-pc-windows-gnu
```

```bash
cmake -S app -B app/build-windows -G Ninja -DCMAKE_TOOLCHAIN_FILE=../kompoz/cmake/mingw-w64-x86_64.cmake -DCMAKE_BUILD_TYPE=Release && cmake --build app/build-windows
```

Ship `airlink.exe` together with its `fonts/` and `licenses/` folders. For virtual machines and Remote Desktop sessions without Vulkan, run `python3 app/packaging/windows/package.py` to create `AirLink-Windows-ANGLE.zip` with ANGLE's Direct3D 11 libraries and license. If multicast discovery cannot cross the virtual network, use **Pair by IP address** in the Devices tab and enter the other device's IP and AirLink port. On first start, AirLink adds "Send with AirLink" to Explorer's right-click menu and to the "Send to" menu, for the current user only. **Start at login** in Settings adds AirLink to the current user's `Run` key with `--background`, so it starts in the tray; the packaged install starts through its `airlink-pkg` alias. `airlink.exe --unregister` removes the menus and the `Run` entry.

### Android

Requirements:

- NDK 29.0.14206865
- SDK CMake 4.1.2
- `cargo-ndk`
- the Rust target `aarch64-linux-android`

```bash
cd app/android && ./gradlew installDebug
```

The Android app ID is `com.plyg.airlink`. An older `dev.airlink.airlink` install has a separate app identity; pair devices again if its local data is unavailable.

Permissions are asked for on the phone, each from its own card in the app:

- notification access
- SMS and contacts
- phone
- accessibility, for touch on the shared screen
- running without battery restrictions, so AirLink stays reachable with the screen off

AirLink starts in the background when the phone has started and after it was updated; turn off **Start when the phone starts** in Settings to stop that.

#### Advanced mode

Opening phone apps on the computer needs more than an app is allowed to do: creating trusted virtual displays and injecting input. AirLink gets these rights from the phone's own **wireless debugging**, the same way tools like scrcpy do, but without a computer or a cable:

1. Enable *Developer options → Wireless debugging* on the phone.
2. In AirLink, start advanced mode and choose *Pair device with pairing code*.
3. Enter the code in AirLink's notification.

If AirLink cannot find the phone's own ADB mDNS service, enter the connection port shown on the
phone's *Wireless debugging* screen in AirLink's **Advanced mode → Wireless debugging port** field,
then tap **Test**. During a new pairing, the notification also accepts `123456:PORT`, using the
pairing port shown beside the six-digit code. The connection and pairing ports are different.

AirLink then starts a small helper as the shell user. The helper opens each app on a display of its own, streams its frames and injects your input. Only AirLink can talk to the helper, which checks a token on a local socket. The helper stops when AirLink does.

## API for other apps

Apps on the same device can use AirLink through its local API: list the paired devices, send files, browse another device's files, photos and music, and play them without downloading. plyGround's apps use it freely; any other app needs the user to turn on **Settings → Other apps** and to allow it. See [docs/api](docs/api/README.md) or [plyground.org/airlink/api.html](https://plyground.org/airlink/api.html).

## Command-line tool

Build it:

```bash
cargo build --release
```

Run a device. Clipboard sync is optional:

```bash
./target/release/airlink run --clipboard-sync
```

On another device, find devices on the network:

```bash
./target/release/airlink discover
```

Then pair with one of them:

```bash
./target/release/airlink pair "Device name"
```

Both devices show the same 6-digit code; confirm with `y` on each. After pairing you can send files and folders:

```bash
./target/release/airlink send "Device name" document.pdf folder/
```

Received files go to `~/Downloads/AirLink`. Run `airlink --help` for the other commands: `info`, `peers`, `clip`, `msg` and `forget`.

## Tests

```bash
cargo test
```

The end-to-end tests run real nodes over loopback and cover pairing, transfers, reconnects, app messages and media streams.

## License

AirLink's code is source-available under the [Sustainable Use License 1.0](LICENSE). It is not OSI open source because commercial redistribution is restricted:

- You may use and modify it for personal, noncommercial or your own internal business purposes.
- You may share original or modified copies free of charge for noncommercial purposes, with the license and modification notices.
- Commercial redistribution or offering AirLink to others as a paid product or service needs a separate written license from Kasim.
- Forks and pull requests are welcome; see [CONTRIBUTING.md](CONTRIBUTING.md). Forks must use their own name and branding; see [TRADEMARKS.md](TRADEMARKS.md).

Third-party components keep their own licenses (Kompoz: Apache 2.0, OpenH264 and ANGLE: BSD, Rust crates: mostly MIT/Apache 2.0). For permission beyond the community license, contact [Kasim](https://github.com/kasimtmc).
