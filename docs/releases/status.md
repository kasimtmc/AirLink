# AirLink status

**English** · [Türkçe](status.tr.md)

| Phase | Scope | State |
|---|---|---|
| 1 | Discovery, secure pairing, encrypted QUIC connection, file transfer, clipboard | ✅ |
| 2 | Notifications, SMS, contacts, calls | ✅ |
| 3 | Phone screen and phone apps on the computer | ✅ (Android → PC) |
| 4 | Controlling the PC from the phone, motion transfer by pushing the phone, call audio over Bluetooth | ⏳ (PC control and motion transfer done; Linux call audio tested, Windows call audio pending) |
| 5 | UI improvements | ⏳ |

Linux, Windows and Android are tested on real devices, including automatic discovery and file transfer with Windows. The Android app is written in Kotlin.

Phone apps and screen sharing stream H.264 (Android MediaCodec, OpenH264 on the computer) and fall back to JPEG.
