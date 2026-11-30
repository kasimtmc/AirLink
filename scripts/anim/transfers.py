# "Files and transfers": a file dragged onto the phone's card on the computer goes to the phone;
# then, in the tray panel, Ctrl+V sends what was copied.
# python3 scripts/anim/transfers.py
from common import *

DUR = 10.0
T = {
    "en": dict(title="Files and transfers", aria="A file dragged onto the phone's card goes to the phone; Ctrl+V in the tray panel sends what was copied",
               caps=("Drag onto a device", "Ctrl+V in the tray panel"), app="AirLink", dev="Phone", sending="Sending… 62%",
               got="From your computer", f1="report.pdf · 2.1 MB", f2="screenshot.png · 640 KB", tray="Devices"),
    "tr": dict(title="Dosyalar ve aktarımlar", aria="Telefonun kartına sürüklenen dosya telefona gider; tepsi panelinde Ctrl+V kopyalananı gönderir",
               caps=("Bir cihazın üstüne sürükleyin", "Tepsi panelinde Ctrl+V"), app="AirLink", dev="Telefon", sending="Gönderiliyor… %62",
               got="Bilgisayarınızdan", f1="rapor.pdf · 2.1 MB", f2="ekran.png · 640 KB", tray="Cihazlar"),
}


def phone_note(y, title, line, cls):
    """A notification sliding down on the phone's screen."""
    return f'''<g class="{cls}">
  <rect x="163" y="{y}" width="104" height="34" rx="7" fill="#fff" stroke="{INK}" stroke-width="2"/>
  {check(176, y + 17, 7)}
  {text(187, y + 14, title, 7.6, True)}
  {text(187, y + 26, line, 6.8, color=SOFT)}
</g>'''


def make(lang, titled):
    t = T[lang]
    p = lambda k, s: pct(k, 2, s, DUR)
    css = scenes(2, DUR) + f'''
  @keyframes drag {{ 0%, {p(0, 0.6)} {{ transform: translate(0px, 0px); }} {p(0, 2.0)}, 100% {{ transform: translate(118px, -6px); }} }}
  @keyframes dropped {{ 0%, {p(0, 2.0)} {{ opacity: 1; }} {p(0, 2.3)}, 100% {{ opacity: 0; }} }}
  @keyframes cardLit {{ 0%, {p(0, 1.7)} {{ fill: #fff; }} {p(0, 1.9)}, {p(0, 3.6)} {{ fill: {BLUE}; }} {p(0, 3.9)}, 100% {{ fill: #fff; }} }}
  @keyframes progress {{ 0%, {p(0, 2.2)} {{ transform: scaleX(0); }} {p(0, 3.6)}, 100% {{ transform: scaleX(1); }} }}
  @keyframes progressBox {{ 0%, {p(0, 2.1)} {{ opacity: 0; }} {p(0, 2.3)}, {p(0, 3.7)} {{ opacity: 1; }} {p(0, 3.9)}, 100% {{ opacity: 0; }} }}
  @keyframes noteA {{ 0%, {p(0, 3.6)} {{ opacity: 0; transform: translate(0px, -12px); }} {p(0, 3.9)}, {p(0, 4.7)} {{ opacity: 1; transform: translate(0px, 0px); }} {p(0, 4.95)}, 100% {{ opacity: 0; }} }}
  @keyframes keys {{ 0%, {p(1, 0.5)} {{ opacity: 0; transform: translate(0px, 6px); }} {p(1, 0.8)}, {p(1, 1.9)} {{ opacity: 1; transform: translate(0px, 0px); }} {p(1, 2.2)}, 100% {{ opacity: 0; }} }}
  @keyframes keyV {{ 0%, {p(1, 1.1)} {{ transform: translate(0px, 0px); }} {p(1, 1.2)}, {p(1, 1.4)} {{ transform: translate(0px, 3px); }} {p(1, 1.5)}, 100% {{ transform: translate(0px, 0px); }} }}
  @keyframes clip {{ 0%, {p(1, 1.4)} {{ opacity: 0; transform: translate(0px, 0px) scale(1); }} {p(1, 1.5)} {{ opacity: 1; transform: translate(0px, 0px) scale(1); }}
                    {p(1, 2.6)} {{ opacity: 1; transform: translate(-383px, 168px) scale(1.6); }} {p(1, 2.8)}, 100% {{ opacity: 0; transform: translate(-383px, 168px) scale(1.6); }} }}
  @keyframes noteB {{ 0%, {p(1, 2.7)} {{ opacity: 0; transform: translate(0px, -12px); }} {p(1, 3.0)}, {p(1, 4.7)} {{ opacity: 1; transform: translate(0px, 0px); }} {p(1, 4.95)}, 100% {{ opacity: 0; }} }}
  .drag {{ animation: drag {DUR}s cubic-bezier(.45,0,.3,1) infinite; }}
  .dropped {{ animation: dropped {DUR}s linear infinite; }}
  .card {{ animation: cardLit {DUR}s linear infinite; }}
  .bar {{ animation: progress {DUR}s ease-in-out infinite; transform-origin: 484px 189px; }}
  .barBox {{ animation: progressBox {DUR}s linear infinite; }}
  .noteA {{ animation: noteA {DUR}s ease-out infinite; }}
  .keys {{ animation: keys {DUR}s ease-out infinite; }}
  .keyV {{ animation: keyV {DUR}s linear infinite; }}
  .clip {{ animation: clip {DUR}s cubic-bezier(.4,0,.3,1) infinite; transform-origin: 598px 140px; }}
  .noteB {{ animation: noteB {DUR}s ease-out infinite; }}'''

    # Scene 1: a window with the devices; a PDF on the desktop dragged onto the phone's card.
    s1 = f'''<g class="s0">
    {window(470, 108, 140, 92, t["app"])}
    <rect class="card" x="480" y="130" width="120" height="40" rx="7" fill="#fff" stroke="{INK}" stroke-width="2"/>
    <rect x="489" y="138" width="14" height="24" rx="3" fill="#fff" stroke="{INK}" stroke-width="1.8"/>
    {text(510, 149, t["dev"], 8.5, True)}
    {bar(510, 154, 50, 5, LILAC, 1)}
    <g class="barBox">{text(484, 183, t["sending"], 7, color=SOFT)}
      <rect x="484" y="186" width="112" height="6" rx="3" fill="#fff" stroke="{INK}" stroke-width="1.2"/>
      <rect class="bar" x="484" y="186" width="112" height="6" rx="3" fill="{GREEN}"/></g>
    <g class="dropped"><g class="drag">{doc(392, 128, 30, 38, 1.8)}{pointer(414, 152, 0.8)}</g></g>
  </g>'''
    # Scene 2: the tray panel at the bottom right, Ctrl+V, the screenshot on its way to the phone.
    keycap = lambda x, w, s: f'<rect x="{x}" y="0" width="{w}" height="18" rx="4" fill="#fff" stroke="{INK}" stroke-width="1.8"/>{text(x + w / 2, 12.5, s, 8, True, anchor="middle")}'
    s2 = f'''<g class="s1">
    <rect x="530" y="104" width="86" height="96" rx="7" fill="#fff" stroke="{INK}" stroke-width="2"/>
    {text(538, 117, t["tray"], 7.5, True)}
    <rect x="537" y="123" width="72" height="22" rx="5" fill="{BLUE}" stroke="{INK}" stroke-width="1.6"/>
    <rect x="542" y="127" width="8" height="14" rx="2" fill="#fff" stroke="{INK}" stroke-width="1.2"/>
    {text(555, 137, t["dev"], 7, True)}
    {bar(537, 152, 60, 7, LILAC, 1.2)}{bar(537, 164, 46, 7, LILAC, 1.2)}
    <g class="keys" transform="translate(0 0)"><g transform="translate(410 150)">{keycap(0, 34, "Ctrl")}{text(40, 13, "+", 10, True)}<g class="keyV">{keycap(50, 22, "V")}</g></g></g>
  </g>'''
    body = f'''{floor()}
{laptop(s1 + s2)}
{phone(phone_note(250, t["got"], t["f1"], "noteA") + phone_note(250, t["got"], t["f2"], "noteB") +
       bar(170, 300, 90, 10, BLUE) + bar(170, 318, 60, 10, "#fff") + bar(170, 336, 76, 10, "#fff"))}
<g class="s1"><g class="clip">{photo(586, 130, 24, 20, 1.6)}</g></g>'''
    return frame(t, body, css, DUR, titled, t["caps"])


write("transfers", make)
