# AirLink durumu

[English](status.md) · **Türkçe**

| Faz | Kapsam | Durum |
|---|---|---|
| 1 | Keşif, güvenli eşleştirme, şifreli QUIC bağlantısı, dosya aktarımı, pano | ✅ |
| 2 | Bildirimler, SMS, kişiler, aramalar | ✅ |
| 3 | Telefon ekranı ve telefon uygulamaları bilgisayarda | ✅ (Android → PC) |
| 4 | Bilgisayarı telefondan kontrol, telefonu iterek aktarım, Bluetooth ile arama sesi | ⏳ (bilgisayar kontrolü ve telefonu iterek aktarım tamam; Linux arama sesi denendi, Windows arama sesi bekliyor) |
| 5 | Arayüz iyileştirmeleri | ⏳ |

Linux, Windows ve Android gerçek cihazlarda denendi; Windows'la otomatik keşif ve dosya aktarımı da buna dahil. Android uygulaması Kotlin ile yazıldı.

Telefon uygulamaları ve ekran paylaşımı H.264 ile akar (Android'de MediaCodec, bilgisayarda OpenH264); gerekirse JPEG'e döner.
