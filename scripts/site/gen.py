# AirLink's website: writes site/index.html and site/tr/index.html.
# python3 -I scripts/site/gen.py site
import html, sys
root = sys.argv[1]
E = html.escape

FEATURES = {
"en": [
 ("files", "Files and transfers", "Send files and folders between any two devices.", ["transfers"], [
   "Drag files onto a device, use the phone's share sheet, or <b>Send with AirLink</b> in Explorer's, Dolphin's or GNOME Files' menu.",
   "In the tray panel, <b>Ctrl+V</b> sends what you copied to the chosen device.",
   "Cancel from either side; a trusted device's files are saved without asking.",
   "<b>Transfers</b> keeps the history, as a list or a grid with thumbnails."]),
 ("phonefiles", "Phone files and gallery", "The phone's storage on the computer, as in a file manager.", ["files", "gallery"], [
   "Browse folders with thumbnails; open a file on the computer with a click.",
   "Download, upload by dragging, rename, delete, make folders; select several at once.",
   "The gallery shows photos and videos newest first; open one or download a selection."]),
 ("sync", "Folder sync", "A computer folder and a phone folder kept the same, both ways.", [], [
   "Press sync on a folder in <b>Files</b> and choose one on the computer.",
   "While the phone is connected, changes go across every minute.",
   "Deleted files go to the trash; a file changed on both sides keeps its older copy as a \"conflict\".",
   "If one side suddenly looks empty, nothing is deleted on the other."]),
 ("remote", "Remote and gamepad", "The phone as the computer's touchpad, presenter or DualSense.", ["remote-gamepad", "remote-touchpad", "remote-presenter"], [
   "<b>Touchpad</b>: pointer, tap to click, two fingers to scroll or right-click, tap and hold to drag; keys under it.",
   "<b>Presenter</b>: next and previous, start, blank and end, with a timer.",
   "<b>Gamepad</b> laid out as a DualSense, with the phone's motion sensor, the touchpad and rumble. On Linux games see a real DualSense (Steam included), its light bar glowing round the touchpad; on Windows a DualShock 4 through ViGEmBus.",
   "The phone's <b>microphone</b> as the controller's, and a <b>painting</b> in the colours of the game being played; Do Not Disturb while you play."]),
 ("messages", "Messages", "SMS and photo messages on the computer.", ["messages"], [
   "Read conversations, write messages, pick recipients from your contacts.",
   "MMS pictures in the conversation, full size with a click.",
   "Read on the computer, read on the phone: the badge and the phone's notification go."]),
 ("calls", "Calls", "Answer and handle calls from the computer.", ["phone"], [
   "Answer, decline, or decline with a message.",
   "Hold, mute, the keypad, speaker, Bluetooth or earpiece, the volume; a small call screen in the tray panel.",
   "Talk from a Linux PC over Bluetooth; the call log, contacts and a dialer."]),
 ("phone", "Notifications and battery", "The phone's notifications, battery and more on the computer.", ["settings"], [
   "Notifications appear on the computer; dismiss or reply from there.",
   "Battery on the phone's card, with alerts at 20% and 10% and when it's full.",
   "<b>Find my phone</b> rings it even in silent mode; <b>lock when the phone leaves</b>.",
   "What's playing on the phone, with play, pause, next and previous."]),
 ("screen", "Screen and apps", "The phone on the computer, and the computer on the phone.", ["apps"], [
   "The phone's screen in a window, with touch, Back, Home, Recents and sound.",
   "Phone apps each in a window of their own (advanced mode), with mouse and keyboard; as shortcuts on the desktop.",
   "The computer's screen on the phone, with touch as the mouse; the computer asks first."]),
 ("cloud", "Cloud drives", "OneDrive, Dropbox and Google Drive on Linux and Windows.", ["cloud"], [
   "Each account in its own tab: browse, search, download, upload, organize, send to a device.",
   "<b>Mount</b> a drive in Dolphin, GNOME Files or Explorer; files are fetched only when opened.",
   "Sign-in in your browser, kept in the system keyring; files go straight between you and the provider."]),
 ("tray", "Tray panel and more", "Everything at a glance from the tray.", ["tray"], [
   "Devices and their actions, the phone's media, and tabs for notifications, messages, calls, contacts and drives.",
   "A shared clipboard with history; copied passwords ask first.",
   "Updates itself; English or Turkish; your own names for devices."]),
],
"tr": [
 ("files", "Dosyalar ve aktarımlar", "İki cihaz arasında dosya ve klasör gönderin.", ["transfers"], [
   "Dosyaları bir cihazın üzerine sürükleyin, telefonun paylaşım menüsünü ya da Explorer, Dolphin veya GNOME Dosyalar'daki <b>AirLink ile gönder</b>'i kullanın.",
   "Tepsi panelinde <b>Ctrl+V</b> kopyaladığınızı seçili cihaza gönderir.",
   "İki taraftan da iptal edilebilir; güvenilir cihazın dosyaları sorulmadan kaydedilir.",
   "<b>Aktarımlar</b> geçmişi tutar; liste ya da küçük resimli ızgara."]),
 ("phonefiles", "Telefon dosyaları ve galeri", "Telefonun depolaması bilgisayarda, bir dosya yöneticisindeki gibi.", ["files", "gallery"], [
   "Klasörlerde küçük resimlerle gezinin; bir dosyayı tıklayınca bilgisayarda açılır.",
   "İndirme, sürükleyerek yükleme, yeniden adlandırma, silme, yeni klasör; birden çok seçim.",
   "Galeri fotoğraf ve videoları en yeniden başlayarak gösterir; biri açılır ya da seçilenler indirilir."]),
 ("sync", "Klasör eşitleme", "Bir bilgisayar klasörü ile bir telefon klasörü, iki yönde aynı.", [], [
   "<b>Dosyalar</b>'da bir klasörde eşitle'ye basın ve bilgisayarda bir klasör seçin.",
   "Telefon bağlıyken değişiklikler dakikada bir karşıya geçer.",
   "Silinenler çöp kutusuna gider; iki tarafta değişen dosyanın eskisi \"çakışma\" adıyla kalır.",
   "Bir taraf birden boş görünürse öteki tarafta hiçbir şey silinmez."]),
 ("remote", "Kumanda ve oyun kumandası", "Telefon bilgisayarın dokunmatik yüzeyi, sunum kumandası ya da DualSense'i olur.", ["remote-gamepad", "remote-touchpad", "remote-presenter"], [
   "<b>Dokunmatik yüzey</b>: imleç, dokun-tıkla, iki parmakla kaydırma ya da sağ tık, dokun ve tut ile sürükleme; altında tuşlar.",
   "<b>Sunum</b>: sonraki ve önceki, başlat, karart ve bitir, bir de süre.",
   "<b>Oyun kumandası</b> DualSense düzeninde; telefonun hareket sensörü, dokunmatik yüzey ve titreşimle. Linux'ta oyunlar onu gerçek bir DualSense olarak görür (Steam dahil), ışık çubuğu dokunmatik yüzeyin çevresinde yanar; Windows'ta ViGEmBus ile DualShock 4.",
   "Telefonun <b>mikrofonu</b> kumandanın mikrofonu olur, arka plana oynanan oyunun renklerinde bir <b>grafiti</b> çizilir; oynarken Rahatsız Etmeyin."]),
 ("messages", "Mesajlar", "SMS ve fotoğraflı mesajlar bilgisayarda.", ["messages"], [
   "Konuşmaları okuyun, mesaj yazın, alıcıyı kişilerinizden seçin.",
   "MMS resimleri konuşmada; tıklayınca büyük hali.",
   "Bilgisayarda okunan telefonda da okunur: rozet ve telefondaki bildirim kalkar."]),
 ("calls", "Aramalar", "Aramaları bilgisayardan yanıtlayın ve yönetin.", ["phone"], [
   "Yanıtlayın, reddedin ya da mesajla reddedin.",
   "Bekletme, sessiz, tuş takımı, hoparlör, Bluetooth ya da ahize, ses düzeyi; tepsi panelinde küçük bir arama ekranı.",
   "Linux bilgisayardan Bluetooth ile konuşun; arama kaydı, rehber ve tuş takımı."]),
 ("phone", "Bildirimler ve pil", "Telefonun bildirimleri, pili ve fazlası bilgisayarda.", ["settings"], [
   "Bildirimler bilgisayarda görünür; oradan kapatın ya da yanıtlayın.",
   "Pil telefonun kartında; %20'de, %10'da ve dolunca uyarı.",
   "<b>Telefonu bul</b> sessiz kipte bile çaldırır; <b>telefon uzaklaşınca kilitle</b>.",
   "Telefonda çalan medya; çal, duraklat, sonraki ve önceki."]),
 ("screen", "Ekran ve uygulamalar", "Telefon bilgisayarda, bilgisayar telefonda.", ["apps"], [
   "Telefonun ekranı bir pencerede; dokunma, Geri, Ana ekran, Son uygulamalar ve ses.",
   "Telefon uygulamaları kendi pencerelerinde (gelişmiş mod), fare ve klavyeyle; masaüstünde kısayol olarak.",
   "Bilgisayarın ekranı telefonda, dokunma fare olur; bilgisayar önce sorar."]),
 ("cloud", "Bulut sürücüleri", "Linux ve Windows'ta OneDrive, Dropbox ve Google Drive.", ["cloud"], [
   "Her hesap kendi sekmesinde: gezinme, arama, indirme, yükleme, düzenleme, cihaza gönderme.",
   "Sürücüyü Dolphin'e, GNOME Dosyalar'a ya da Explorer'a <b>bağlayın</b>; dosyalar yalnızca açılınca iner.",
   "Giriş tarayıcıda, anahtar zincirinde saklanır; dosyalar sizinle sağlayıcı arasında doğrudan gider."]),
 ("tray", "Tepsi paneli ve diğerleri", "Her şey tepsiden bir bakışta.", ["tray"], [
   "Cihazlar ve eylemleri, telefonun medyası; bildirimler, mesajlar, aramalar, rehber ve sürücüler için sekmeler.",
   "Geçmişli ortak pano; kopyalanan şifreler önce sorar.",
   "Kendini günceller; Türkçe ya da İngilizce; cihazlara kendi verdiğiniz adlar."]),
],
}

TEXT = {
"en": dict(lang="en", title="AirLink: your devices, linked on your own network",
  desc="AirLink links your Linux, Windows and Android devices on your own network: files, clipboard, notifications, SMS, calls, the phone's screen and files, a gamepad, and your cloud drives.",
  h1="Your Linux, Windows and Android devices, linked on your own network.",
  lead="No account and no cloud of ours: devices find each other on your network, pair once with a six-digit code, and talk to each other directly over an encrypted connection.",
  download="Download", source="Source on GitHub", hero_alt="AirLink's Devices tab",
  fling_h="Fling to send", fling_p="Push the phone toward the computer, and what's on its screen goes there: the photo or video open in the gallery, the files you shared to AirLink, or the clipboard's text.",
  fling_alt="Pushing the phone toward the computer sends the photo on its screen",
  feat_h="What it does", feat_p="Pick a feature.",
  dl_h="Download", dl_p="Free. Every build is on the GitHub releases page.",
  dl=[("Linux", "AppImage, .deb, Flatpak, tar.gz, and a KDE Plasma panel widget."), ("Windows", "Per-user installer or a portable zip; Windows 10 1709 and later."), ("Android", "APK for Android 7.0 and later, 64-bit ARM.")],
  dl_btn="Get it",
  priv_h="Private by design", priv_p="There is no AirLink account and no AirLink server. Devices talk to each other directly, over QUIC with mutual TLS, after you compare a code on both screens once. When you connect a cloud drive, you sign in to its provider in your browser, and AirLink talks to the provider directly from your computer. See the <a href=\"privacy.html\">privacy policy</a> for exactly what is used and where it is kept.",
  nav=[("https://github.com/kasimtmc/AirLink","GitHub")], legal=[("privacy.html","Privacy"),("terms.html","Terms")],
  langs='<span class="lang"><a href="tr/" hreflang="tr" lang="tr">TR</a><span aria-current="true">EN</span></span>',
  alt_link='<link rel="alternate" hreflang="tr" href="https://plyground.org/airlink/tr/">',
  base="", footer='Copyright 2026 AirLink is made by Kasım Atmaca. Questions and problems: <a href="https://github.com/kasimtmc/AirLink/issues">GitHub issues</a>.',
  verify=True),
"tr": dict(lang="tr", title="AirLink: cihazlarınız, kendi ağınızda birbirine bağlı",
  desc="AirLink, Linux, Windows ve Android cihazlarınızı kendi ağınızda birbirine bağlar: dosyalar, pano, bildirimler, SMS, aramalar, telefonun ekranı ve dosyaları, oyun kumandası ve bulut sürücüleriniz.",
  h1="Linux, Windows ve Android cihazlarınız, kendi ağınızda birbirine bağlı.",
  lead="Hesap yok, bizim bir bulutumuz yok: cihazlar ağınızda birbirini bulur, altı haneli bir kodla bir kez eşleşir ve şifreli bir bağlantıyla doğrudan konuşur.",
  download="İndir", source="GitHub'da kaynak kodu", hero_alt="AirLink'in Cihazlar sekmesi",
  fling_h="Fırlatarak gönder", fling_p="Telefonu bilgisayara doğru itin, ekranındaki oraya gitsin: galeride açık fotoğraf ya da video, AirLink'e paylaştığınız dosyalar ya da panodaki metin.",
  fling_alt="Telefonu bilgisayara doğru itmek ekranındaki fotoğrafı gönderir",
  feat_h="Neler yapar", feat_p="Bir özellik seçin.",
  dl_h="İndirme", dl_p="Ücretsiz. Bütün derlemeler GitHub'daki sürümler sayfasında.",
  dl=[("Linux", "AppImage, .deb, Flatpak, tar.gz ve KDE Plasma panel bileşeni."), ("Windows", "Kullanıcıya özel kurulum ya da taşınabilir zip; Windows 10 1709 ve sonrası."), ("Android", "Android 7.0 ve sonrası için APK, 64 bit ARM.")],
  dl_btn="İndir",
  priv_h="Gizlilik baştan", priv_p="AirLink hesabı da AirLink sunucusu da yok. Cihazlar, iki ekrandaki kodu bir kez karşılaştırdıktan sonra birbiriyle QUIC ve karşılıklı TLS üzerinden doğrudan konuşur. Bir bulut sürücüsü bağladığınızda sağlayıcısına tarayıcınızda giriş yaparsınız ve AirLink sağlayıcıyla bilgisayarınızdan doğrudan konuşur. Neyin kullanıldığı ve nerede tutulduğu için <a href=\"privacy.html\">gizlilik politikasına</a> bakın.",
  nav=[("https://github.com/kasimtmc/AirLink","GitHub")], legal=[("privacy.html","Gizlilik"),("terms.html","Koşullar")],
  langs='<span class="lang"><span aria-current="true">TR</span><a href="../" hreflang="en" lang="en">EN</a></span>',
  alt_link='<link rel="alternate" hreflang="en" href="https://plyground.org/airlink/">',
  base="../", footer='Telif hakkı 2026. AirLink\'i Kasım Atmaca geliştiriyor. Sorular ve sorunlar: <a href="https://github.com/kasimtmc/AirLink/issues">GitHub issues</a>.',
  verify=False),
}

# Each feature's cartoon animations (site/img/toon/), shown above its screenshots.
ANIMS = {"files": ["transfers"], "phonefiles": ["phonefiles"], "sync": ["sync"], "remote": ["remote", "gamepad"],
         "messages": ["messages"], "calls": ["calls"], "phone": ["alerts", "lock"], "screen": ["screen"],
         "cloud": ["cloud"], "tray": ["tray", "clipboard"]}

def page(l):
    t = TEXT[l]; b = t["base"]
    tabs, panels = [], []
    for i, (fid, name, line, imgs, bullets) in enumerate(FEATURES[l]):
        sel = "true" if i == 0 else "false"
        tabs.append(f'<button role="tab" id="tab-{fid}" aria-controls="panel-{fid}" aria-selected="{sel}" tabindex="{0 if i == 0 else -1}"><b>{E(name)}</b><span>{E(line)}</span></button>')
        shots = "".join(f'<img src="{b}img/{im}.webp" alt="{E(name)}" loading="lazy" class="{"tall" if im in ("remote-touchpad","remote-presenter") else ""}">' for im in imgs)
        shots_html = f'<div class="shots{" multi" if len(imgs) > 1 else ""}">{shots}</div>' if imgs else ""
        sfx = "" if l == "en" else ".tr"
        anims = "".join(f'<img src="{b}img/toon/{a}{sfx}.svg" alt="{E(name)}" loading="lazy" width="760" height="356">' for a in ANIMS.get(fid, []))
        shots_html = (f'<div class="anims">{anims}</div>' if anims else "") + shots_html
        items = "".join(f"<li>{x}</li>" for x in bullets)
        panels.append(f'<section role="tabpanel" id="panel-{fid}" aria-labelledby="tab-{fid}"{"" if i == 0 else " data-hidden"}><h3>{E(name)}</h3><ul>{items}</ul>{shots_html}</section>')
    nav = "".join(f'<a href="{h}">{E(n)}</a>' for h, n in t["nav"])
    legal = "".join(f'<a href="{h}">{E(n)}</a>' for h, n in t["legal"])
    dl = "".join(f'<div class="card dl"><h3>{E(n)}</h3><p class="muted">{E(d)}</p><a class="button small" href="https://github.com/kasimtmc/AirLink/releases/latest">{E(t["dl_btn"])}</a></div>' for n, d in t["dl"])
    verify = '<meta name="google-site-verification" content="EHUhyK-PRJKl9oYu0aVgtu7p2Ldi9YAgEZjDlaywebY">\n' if t["verify"] else ""
    return f'''<!doctype html>
<html lang="{t["lang"]}">
<head>
<meta charset="utf-8">
<script>if (location.hostname.endsWith('github.io')) location.replace('https://plyground.org/airlink' + location.pathname.replace(/^\\/AirLink/i, '') + location.search + location.hash);</script>
{verify}<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{E(t["title"])}</title>
<meta name="description" content="{E(t["desc"])}">
<link rel="icon" href="{b}airlink.svg">
<link rel="stylesheet" href="{b}style.css">
{t["alt_link"]}
</head>
<body class="home">
<header>
  <img src="{b}airlink.svg" alt="">
  <a href="./">AirLink</a>
  <nav>{nav}{t["langs"]}</nav>
</header>
<main>
  <section class="hero">
    <h1>{E(t["h1"])}</h1>
    <p class="muted lead">{E(t["lead"])}</p>
    <p class="actions"><a class="button" href="https://github.com/kasimtmc/AirLink/releases/latest">{E(t["download"])}</a><a class="button ghost" href="https://github.com/kasimtmc/AirLink">{E(t["source"])}</a></p>
    <img class="hero-shot" src="{b}img/devices.webp" alt="{E(t["hero_alt"])}">
  </section>

  <section class="fling">
    <h2>{E(t["fling_h"])}</h2>
    <p class="muted">{E(t["fling_p"])}</p>
    <img src="{b}img/toon/fling{"" if l == "en" else ".tr"}.svg" alt="{E(t["fling_alt"])}" width="760" height="356">
  </section>

  <section class="features">
    <h2>{E(t["feat_h"])}</h2>
    <p class="muted">{E(t["feat_p"])}</p>
    <div class="explorer">
      <div class="tabs" role="tablist" aria-label="{E(t["feat_h"])}">
        {"".join(tabs)}
      </div>
      <div class="panels">
        {"".join(panels)}
      </div>
    </div>
  </section>

  <section class="download" id="download">
    <h2>{E(t["dl_h"])}</h2>
    <p class="muted">{E(t["dl_p"])}</p>
    <div class="dl-grid">{dl}</div>
  </section>

  <section>
    <h2>{E(t["priv_h"])}</h2>
    <p>{t["priv_p"]}</p>
  </section>
</main>
<footer><nav class="legal">{legal}</nav><p>{t["footer"]}</p></footer>
<script>
// The feature explorer: one panel at a time (all of them without this script), the arrow keys
// moving between the tabs.
(function () {{
  var tabs = Array.prototype.slice.call(document.querySelectorAll('.tabs [role=tab]'));
  var panels = Array.prototype.slice.call(document.querySelectorAll('.panels [role=tabpanel]'));
  document.querySelector('.explorer').classList.add('js');
  function show(i, focus) {{
    tabs.forEach(function (t, j) {{
      t.setAttribute('aria-selected', j === i ? 'true' : 'false');
      t.tabIndex = j === i ? 0 : -1;
    }});
    panels.forEach(function (p, j) {{ p.hidden = j !== i; }});
    if (focus) tabs[i].focus();
    tabs[i].scrollIntoView({{ block: 'nearest', inline: 'nearest' }});
  }}
  tabs.forEach(function (t, i) {{
    t.addEventListener('click', function () {{ show(i, false); }});
    t.addEventListener('keydown', function (e) {{
      var n = tabs.length, k = e.key;
      if (k === 'ArrowDown' || k === 'ArrowRight') {{ e.preventDefault(); show((i + 1) % n, true); }}
      if (k === 'ArrowUp' || k === 'ArrowLeft') {{ e.preventDefault(); show((i + n - 1) % n, true); }}
    }});
  }});
  show(0, false);
}})();
</script>
<script src="{b}viewer.js" defer></script>
</body>
</html>
'''

open(f"{root}/index.html", "w").write(page("en"))
open(f"{root}/tr/index.html", "w").write(page("tr"))
