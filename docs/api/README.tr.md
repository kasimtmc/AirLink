# AirLink API

AirLink, telefonunuzu ve bilgisayarlarınızı yerel ağda birbirine bağlar. Yerel API'si, aynı cihazdaki başka uygulamaların bu bağlantıyı kullanmasını sağlar:
- eşleşmiş cihazları listelemek;
- onlara dosya göndermek ve aktarımları izlemek;
- eşleşmiş bir cihazın dosyalarını, fotoğraflarını, videolarını ve müziğini gezmek;
- bu dosyaları almak ya da indirmeden çalmak.

API Linux, Windows ve Android'de aynıdır: her satırda bir nesne olmak üzere JSON istekleri ve yanıtları. Bu sayfa API sürüm **5**'i anlatır.

*[English](README.md)*

## Hızlı başlangıç

Linux'ta, AirLink açıkken:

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

print(call(1, "hello", {"name": "Uygulamam", "scopes": ["basic"]}))
print(call(2, "devices"))
```

İlk `hello` isteği `"state": "asking"` yanıtını verir ve AirLink kullanıcıya sorar. Kullanıcı izin verince `devices` eşleşmiş cihazları listeler.

## Bağlanma

| Platform | Nereye | Notlar |
|---|---|---|
| Linux | Unix soketi `$XDG_RUNTIME_DIR/airlink-api.sock` (yoksa `/tmp/airlink-api-<uid>.sock`) | Yalnızca kullanıcının kendi programları açabilir (izinler 0600). |
| Windows | Named pipe `\\.\pipe\airlink-api-<kullanıcı adı>` | Yalnızca kullanıcının kendi programları; başka bilgisayarlardan bağlanılamaz. |
| Android | `ContentResolver.call(Uri.parse("content://com.plyg.airlink.api"), "request", <istek satırı>, null)` | Her çağrıda bir istek; aşağıya bakın. |

Adres yalnızca AirLink çalışırken vardır. Bağlanamıyorsanız AirLink çalışmıyordur.

### Android'de

```kotlin
val uri = Uri.parse("content://com.plyg.airlink.api")

fun call(line: String): String? =  // bir iş parçacığında: yanıtı bekler
    context.contentResolver.call(uri, "request", line, null)?.getString("response")

val answer = call("""{"id":1,"method":"hello","params":{"name":"Uygulamam","scopes":["basic"]}}""")
```

- Android 11 ve sonrası sağlayıcıyı uygulamanıza göstersin diye manifest'e ekleyin:
  `<queries><provider android:authorities="com.plyg.airlink.api" /></queries>`
- `call` bir Bundle döndürür; içindeki `"response"` yanıt satırıdır. AirLink kurulu değilse `call` `IllegalArgumentException` fırlatır (bilinmeyen sağlayıcı).
- Çağrı yanıt gelene kadar, en çok 25 saniye bekler. Asla UI iş parçacığında çağırmayın.
- Olaylar kendiliğinden gelmez. Bir iş parçacığında döngüyle isteyin:
  - `{"id": …, "method": "events", "params": {"wait_ms": 20000}}` gönderin.
  - Yanıt `"result": [<olay>, …]` olur: son çağrınızdan beri gelen her şey. En az bir olay için `wait_ms` kadar bekler.
  - Uygulamanız için en çok 1000 olay saklanır.
- AirLink'in ekranda olması gerekmez; arka plan servisi yanıtlar.

## Satırlar

- **İstek:** `{"id": <herhangi bir JSON değeri>, "method": "<ad>", "params": {…}}`. `params` yazılmayabilir.
- **Yanıt:** `{"id": <aynısı>, "result": …}` ya da `{"id": <aynısı>, "error": {"code": "<kod>"}}`. Yanıtlar herhangi bir sırayla gelebilir; `id` ile eşleştirin.
- **Olay:** `{"event": "<ad>", …}`, `id` taşımaz. Masaüstü bağlantılarına olaylar `subscribe`'dan sonra gelir; `access` ve `files.got` her zaman gelir.

## Erişim

Bir uygulama AirLink'i kullanmadan önce AirLink kullanıcıya sorar.

- **plyGround'un kendi uygulamaları** (Galeri, Dosya Yöneticisi, Oynatıcı) izin gerektirmez.
  - Android'de bunlar AirLink'in anahtarıyla imzalanmış uygulamalardır.
  - Bilgisayarda AirLink onları program adlarından tanır (`gallery`, `sergi`, `raf`, `player`; başında `plyground-` olabilir).
- **Diğer her uygulama** API'yi ancak şu iki koşul birlikte sağlanırsa kullanabilir:
  1. Kullanıcı **Ayarlar → Diğer uygulamalar → Diğer uygulamalar AirLink'i kullanabilsin** anahtarını açmıştır. Bu anahtar varsayılan olarak kapalıdır; kapalıyken her istek `apps_disabled` yanıtını alır.
  2. Kullanıcı o uygulamaya izin vermiştir. Uygulama ilk kez bir şey istediğinde AirLink **İzin ver** ve **Reddet** düğmeleriyle sorar: penceresinde, tepsi panelinde ve bir bildirimde.

AirLink uygulamaları şuna göre ayırt eder:

| Platform | Uygulamayı ne tanımlar |
|---|---|
| Linux | Programın yolu ya da Flatpak kimliği |
| Windows | `.exe` dosyasının yolu |
| Android | Paket adı |

Kullanıcının yanıtı hatırlanır. Kullanıcı bir uygulamayı **Ayarlar → Diğer uygulamalar**'dan kaldırabilir; AirLink o zaman bir dahaki sefere yeniden sorar.

### Kapsamlar

| Kapsam | Yöntemler |
|---|---|
| `basic` | `devices`, `subscribe`, `send`, `transfers`, `cancel`, `received` |
| `files` | `files.*`, `media.*`: başka bir cihazın dosyalarını gezmek, almak, değiştirmek ve silmek; fotoğraflar, videolar, müzik; akış |

`hello`, `status`, `unsubscribe` ve `events` kapsam gerektirmez.

### hello

İşe `hello` ile başlayın. Uygulamanızın adını AirLink'in sorusunda gösterir ve istediğiniz kapsamları bildirir; böylece kullanıcıya bir kez sorulur:

```json
{"id": 1, "method": "hello", "params": {"name": "Uygulamam", "scopes": ["basic", "files"]}}
```

```json
{"id": 1, "result": {"api_version": 5, "app": "Uygulamam", "plyground": false, "state": "asking", "granted": []}}
```

`state` şunlardan biridir:

| Durum | Anlamı |
|---|---|
| `granted` | İstenen her şeye izin var. |
| `asking` | Kullanıcıya şu an soruluyor; yanıt verince bir `access` olayı gelir. |
| `denied` | Kullanıcı reddetti. Kullanıcı uygulamayı Ayarlar'dan kaldırana kadar bir daha sorulmaz. |
| `disabled` | "Diğer uygulamalar AirLink'i kullanabilsin" kapalı. |

`granted` şimdiye kadar izin verilen kapsamları listeler.

`hello`'yu atlarsanız, kapsam gerektiren ilk istek o kapsamı sorar ve `asking` yanıtını alır.

`access` olayı uygulamanızın her bağlantısına gönderilir:

```json
{"event": "access", "granted": ["basic", "files"], "denied": false}
```

Android'de bu olayı `events` ile okuyun.

## Yöntemler

### Cihazlar ve aktarımlar

| Yöntem | Kapsam | Parametreler | Sonuç |
|---|---|---|---|
| `status` | — | — | `{api_version, ready, device_id, name, platform, fling_target}` |
| `devices` | basic | — | `[{id, name, platform, online, takes_fling}]`: eşleşmiş her cihaz. `platform` `android`, `linux` ya da `windows` olur. |
| `subscribe` / `unsubscribe` | basic / — | — | `{}`. Bu bağlantıda `transfer`, `devices` ve `received` olaylarını başlatır ya da durdurur. Bağlantı kapanınca da dururlar. |
| `send` | basic | `device` (kimlik; son kullanılan bilgisayar için `""`), `paths` (bu cihazdaki mutlak dosya ya da klasör yolları) | `{transfer_id}`. Klasörün yapısı korunur. |
| `transfers` | basic | — | Aktarım satırları: sürenler ve son bir dakika içinde bitenler. |
| `cancel` | basic | `transfer_id` | `{}`. Listelenen her aktarımda çalışır, gelenlerde de. |
| `received` | basic | — | Son 50 gelen, en eskisi önce: `[{transfer_id, device_id, paths, at}]`. `at`, 1970'ten beri geçen milisaniyedir. |

**Aktarım satırları**

| Alan | Anlamı |
|---|---|
| `id`, `device_id` | Aktarım ve karşı cihaz. |
| `name` | O an gönderilen dosya. |
| `files_done`, `files_total`, `bytes_done`, `bytes_total` | İlerleme. |
| `state` | `queued`, `running`, `done`, `failed` ya da `cancelled`. Karşı cihazın kullanıcısının kabulünü bekleyen bir gönderim `queued` kalır. |
| `error` | Aktarım başarısız olduysa ya da iptal edildiyse bir metin, değilse `""`. |
| `direction` | `outgoing` ya da `incoming`. |
| `origin` | Bir uygulamanın başlattığı aktarımlar için `api`, diğerleri için `airlink`. |

### Başka bir cihazın dosyaları (kapsam `files`)

Bunların hepsi `device` alır. Yollar, `files.list`'in verdiği gibi, o cihazın kendi mutlak yollarıdır.

| Yöntem | Parametreler | Sonuç |
|---|---|---|
| `files.list` | `path` (kökü için `""`) | `{path, root, entries: [{name, dir, size, mtime}]}` |
| `files.thumb` | `path` (bir resim) | `{path, image}`: küçük bir resim, base64. |
| `files.mkdir` | `path` (üst klasör), `name` | `{changed}`: değişen klasör. |
| `files.rename` | `path`, `name` | `{changed}` |
| `files.delete` | `paths` | `{changed}` |
| `files.copy` / `files.move` | `paths`, `dir` (ikisi de o cihazda) | `{changed}` |
| `files.get` | `paths`, `dest` (bu cihazda mutlak bir klasör; yoksa oluşturulur) | Hemen `{transfer_id}`. Ardından `transfer` olayları, sonra son yollarla bir `files.got` olayı. |
| `files.upload` | `paths` (bu cihazda), `dir` (o cihazda) | `{transfer_id}` |
| `files.read` | `path`, `offset` (varsayılan 0), `length` (varsayılan ve en çok 524288) | `{path, offset, size, data}`. `data` base64'tür ve dosyanın sonunda daha kısa olur; `size` dosyanın tamamının boyutudur. |
| `files.stream` | `path` | `{url, size}`: "İndirmeden çalmak" bölümüne bakın. |

Nelere erişilebilir:
- Bir bilgisayar yalnızca **Ayarlar → Dosyalarımı eşleşmiş cihazlarla paylaş** açıkken yanıt verir (değilse `not_shared`). O zaman ev klasörü gezilebilir.
- Bir telefon, AirLink'in Tüm dosyalar izni varsa depolamasını paylaşır (değilse `no_permission`).

`files.get` üzerine notlar:
- `dest`'te adı alınmış bir dosya " (2)", " (3)" diye adlandırılır.
- `files.got` olayı `{transfer_id, device_id, paths}` biçimindedir.
- Android'de AirLink'in kendi klasörü dışına yazabilmesi için Tüm dosyalar izni gerekir. İzin yoksa dosyalar AirLink'in indirme klasöründe kalır; `paths` nerede olduklarını söyler.

### Fotoğraflar, videolar ve müzik (kapsam `files`)

Bunların hepsi `device` alır. `kind`, `visual` (fotoğraflar ve videolar; varsayılan) ya da `audio` (müzik) olur.

| Yöntem | Parametreler | Sonuç |
|---|---|---|
| `media.list` | `kind`, `offset` (varsayılan 0) | `{offset, total, items}`, sayfa başına 120 öğe. `offset` 0 listeyi yeniden tarar; sonraki sayfalar o taramanın devamıdır. |
| `media.thumb` | `kind`, `id`, `size` (32–1024, varsayılan 256) | `{id, image}`: base64 JPEG ya da PNG, uzun kenarı yaklaşık `size` piksel. `audio` için albüm kapağı. |

**Bir `visual` öğesi:** `{id, name, path, album, size, date, video, width, height, duration}`

- En yeni önce gelir.
- `album`, bulunduğu klasördür.
- `date`, çekildiği zamandır; 1970'ten beri ms (yoksa dosyanın değiştirilme zamanı).
- `width` ve `height`, EXIF döndürmesinden önceki saklanan boyutlardır.
- `duration`, bir videonun ms cinsinden süresidir.

**Bir `audio` öğesi:** `{id, name, path, size, date, title, artist, album, track, duration}`

- Sanatçıya, albüme, parça numarasına, sonra başlığa göre sıralanır.
- `duration` ms cinsindendir.
- Bilinmeyen değerler: `track` 0; `artist` ve `album` `""` olur.

Öğeler nereden gelir:

| | Telefon | Bilgisayar |
|---|---|---|
| Fotoğraflar ve videolar | Android'in medya deposu | Resimler ve Videolar klasörleri |
| Müzik | Android'in müzik saydıkları | Müzik klasörü |
| Şarkı etiketleri | Android'in medya deposu | MP3, FLAC, Ogg Vorbis/Opus, M4A ve WAV dosyalarından okunur |

Bilgisayarda:
- Videoların boyutu, süresi ve küçük resmi yoktur.
- Kapağı olmayan bir şarkı `no_thumb` yanıtını alır.

Bir öğenin `path`'ini almak için `files.get`'e, çalmak için `files.stream`'e verin.

### İndirmeden çalmak

`files.stream`, `http://127.0.0.1:<port>/<anahtar>/<ad>` gibi bir `url` döndürür. Bunu herhangi bir oynatıcıya sıradan bir adres gibi verin: ExoPlayer/Media3, GStreamer, FFmpeg, libVLC ya da bir web görünümünün `<audio>`/`<video>`'su.

Nasıl çalışır:
- AirLink `GET` ve `HEAD` isteklerini bayt aralıklarıyla (`Range`, `206 Partial Content`) yanıtlar; böylece ileri sarma çalışır.
- `Content-Type` dosyanın adından belirlenir.
- AirLink dosyayı, oynatıcı istedikçe karşı cihazdan 512 KiB'lık parçalarla ve bir parça önden okur.

Bilinmesi gerekenler:
- Anahtar, adresin tek güvencesidir. Adresi paylaşmayın.
- Adres AirLink çalıştığı sürece geçerlidir. AirLink yeniden başlarsa yeniden isteyin.
- Android'de uygulamanız 127.0.0.1'e düz HTTP'ye izin vermelidir. `res/xml/network_security_config.xml` içinde:

  ```xml
  <network-security-config>
    <domain-config cleartextTrafficPermitted="true">
      <domain includeSubdomains="false">127.0.0.1</domain>
    </domain-config>
  </network-security-config>
  ```

- Karşı cihaz ilk parçayı veremezse yanıt `502` olur. Daha sonra verememesi yanıtı erken bitirir.

## Olaylar

| Olay | Alanlar | Ne zaman gelir |
|---|---|---|
| `transfer` | `transfer`: bir aktarım satırı | `subscribe`'dan sonra; bir aktarım sürerken saniyede en çok 4 kez |
| `devices` | `devices`: `devices`'ın döndürdüğü gibi | `subscribe`'dan sonra, eşleşmiş cihazlar değişince |
| `received` | `transfer_id`, `device_id`, `paths`, `at` | `subscribe`'dan sonra, dosya gelince (`files.get`'in getirdikleri hariç) |
| `files.got` | `transfer_id`, `device_id`, `paths` | her zaman, bir `files.get` bitince |
| `access` | `granted`, `denied` | her zaman, kullanıcı uygulamanız için yanıt verince |

## Hata kodları

| Kod | Anlamı |
|---|---|
| `bad_request` | Eksik ya da boş bir parametre, ya da istek olmayan bir satır. |
| `unknown_method` | Böyle bir yöntem yok. |
| `not_ready` | AirLink henüz açılıyor. |
| `apps_disabled` | "Diğer uygulamalar AirLink'i kullanabilsin" kapalı. |
| `asking` | Kullanıcıya şu an soruluyor. `access` olayını bekleyin. |
| `denied` | Kullanıcı uygulamanızı reddetti. |
| `not_allowed` | AirLink hangi uygulama olduğunuzu anlayamadı. |
| `not_paired`, `device_offline`, `no_device` | O cihaz şu an kullanılamıyor. |
| `read_failed` | Bu cihazdaki bir yol mutlak değil ya da yok. |
| `write_failed` | `dest` oluşturulamıyor. |
| `timeout` | Karşı cihaz 20 saniyede yanıt vermedi: ayrıldı ya da AirLink'i o yöntem için fazla eski. Android'de çağrının kendi 25 saniyesinin dolduğu anlamına da gelebilir. |
| `no_thumb` | O öğenin resmi yok. |
| `is_a_folder` | Bir klasörde `files.read` / `files.stream`. |
| `not_found`, `not_shared`, `no_permission`, `exists`, `bad_name`, `into_itself` | Karşı cihazın kendi yanıtı. |

## Daha fazla örnek

### Windows (C#)

```csharp
using System.IO.Pipes;
using System.Text;

using var pipe = new NamedPipeClientStream(".", "airlink-api-" + Environment.UserName, PipeDirection.InOut);
pipe.Connect(2000);
var reader = new StreamReader(pipe, Encoding.UTF8);
var writer = new StreamWriter(pipe, new UTF8Encoding(false)) { AutoFlush = true };

writer.WriteLine("{\"id\":1,\"method\":\"hello\",\"params\":{\"name\":\"Uygulamam\",\"scopes\":[\"basic\"]}}");
Console.WriteLine(reader.ReadLine());
```

### Dosya gönderip izlemek (Python)

```python
call(1, "subscribe")
phone = next(d for d in call(2, "devices")["result"] if d["platform"] == "android" and d["online"])
transfer = call(3, "send", {"device": phone["id"], "paths": ["/home/ben/foto.jpg"]})["result"]["transfer_id"]
while True:
    event = json.loads(f.readline())
    if event.get("event") == "transfer" and event["transfer"]["id"] == transfer:
        print(event["transfer"]["state"], event["transfer"]["bytes_done"])
        if event["transfer"]["state"] in ("done", "failed", "cancelled"):
            break
```

### Telefondaki bir şarkıyı çalmak (Kotlin, Media3)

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

## Sürümler

`status` ve `hello`, `api_version` döndürür. Her sürüm bir öncekine yalnızca ekleme yapar; eski bir sürüm için yazılmış uygulama çalışmaya devam eder.

| Sürüm | Eklenenler |
|---|---|
| 5 | `media.list`, `media.thumb`, `files.read`, `files.stream`, `received`; diğer uygulamalar (`hello`, kapsamlar, `access` olayı) |
| 4 | Linux ve Windows'ta API; başka bir cihazın dosyaları (`files.*`); `devices`'ta telefonlar |
| 3 | Yalnızca Android: plyGround'un uygulamaları için `send`, `transfers`, `cancel`, `devices` |

Bu yöntemlerin dayandığı AirLink cihazları arasındaki mesajlar [protocol.md](../protocol.md)'de anlatılır.
