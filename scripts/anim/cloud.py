# "Cloud drives": three clouds in the room; mounting one makes it a drive in the computer's file
# manager; then a file opened from it comes down from the cloud and opens.
# python3 scripts/anim/cloud.py
from common import *

DUR = 10.0
T = {
    "en": dict(title="Cloud drives", aria="Three cloud drives: mounting one adds it to the computer's file manager, and a file opened from it is downloaded from the cloud and opens",
               caps=("Mount a drive, it shows up in your files", "Open a file, it comes down from the cloud"),
               files_win="Files", panel="Cloud drives", mount="Mount",
               side=("Desktop", "Documents", "Downloads"), clouds=("Work", "Photos", "Backup"),
               items=("budget.xlsx", "report.pdf", "logo.png", "minutes.docx"), opened="report.pdf"),
    "tr": dict(title="Bulut sürücüleri", aria="Üç bulut sürücüsü: biri bağlanınca bilgisayarın dosya yöneticisinde belirir, içinden açılan dosya buluttan indirilip açılır",
               caps=("Sürücüyü bağlayın, dosyalarda görünsün", "Bir dosyayı açın, buluttan insin"),
               files_win="Dosyalar", panel="Bulut sürücüleri", mount="Bağla",
               side=("Masaüstü", "Belgeler", "İndirilenler"), clouds=("İş", "Fotoğraflar", "Yedek"),
               items=("bütçe.xlsx", "rapor.pdf", "logo.png", "tutanak.docx"), opened="rapor.pdf"),
}
p = lambda k, s: pct(k, 2, s, DUR)
TINTS = (BLUE, LILAC, "#fde3c0")
CLOUDS = ((122, 168, 104), (262, 146, 84), (176, 282, 112))  # cx, cy, w


def anim(name, frames, ease="linear", origin=None):
    """A class `name` animated through `frames`: (scene, seconds, css) in order."""
    parts = []
    for i, (k, s, css) in enumerate(frames):
        q = p(k, s)
        if i == 0:
            q = "0%, " + q
        if i == len(frames) - 1:
            q += ", 100%"
        parts.append(f"{q} {{ {css} }}")
    o = f" transform-origin: {origin};" if origin else ""
    return f"@keyframes {name} {{ {' '.join(parts)} }}\n  .{name} {{ animation: {name} {DUR}s {ease} infinite;{o} }}"


def appear(name, k, a, b=None, dy=0):
    off = f" transform: translate(0px, {dy}px);" if dy else ""
    on = " transform: translate(0px, 0px);" if dy else ""
    f = [(k, a, "opacity: 0;" + off), (k, a + 0.25, "opacity: 1;" + on)]
    if b is not None:
        f += [(k, b, "opacity: 1;"), (k, b + 0.25, "opacity: 0;")]
    return anim(name, f, "ease-out")


def tr(dx, dy, s=1):
    return f"transform: translate({dx}px, {dy}px) scale({s});"


def mini_cloud(cx, cy, w, fill):
    return cloud(cx, cy, w, 1.2, fill)


def arrow_down(cx, cy, r):
    """A download arrow in a circle."""
    return f'''<g><circle cx="{cx}" cy="{cy}" r="{r}" fill="#fff" stroke="{INK}" stroke-width="1.6"/>
  <path d="M{cx} {cy - r*0.5:.1f} L{cx} {cy + r*0.45:.1f} M{cx - r*0.4:.1f} {cy + r*0.05:.1f} L{cx} {cy + r*0.45:.1f} L{cx + r*0.4:.1f} {cy + r*0.05:.1f}" fill="none" stroke="{INK}" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/></g>'''


def make(lang, titled):
    t = T[lang]
    # ---- Scene 1: the file manager (left) and AirLink's cloud drives (right).
    side = "".join(f'{folder(392, y, 11, 9, 1.1)}{text(407, y + 8, n, 7)}' for n, y in zip(t["side"], (124, 141, 158)))
    rows = ""
    for i, (n, fill) in enumerate(zip(t["clouds"], TINTS)):
        y = 122 + i * 19
        rows += f'{mini_cloud(521, y + 7, 15, fill)}{text(533, y + 10, n, 7, i == 0)}'
    mw = text_width(t["mount"], 7.5, True) + 16
    mx = 611 - mw
    s1 = f'''<g class="s0">
    {window(386, 104, 112, 104, t["files_win"])}
    {side}
    <g class="newEntry"><rect class="entryLit" x="389" y="172" width="106" height="16" rx="4" fill="{BLUE}"/>
      {mini_cloud(397.5, 180.5, 13, BLUE)}{text(407, 183, t["clouds"][0], 7, True)}</g>
    {window(503, 104, 113, 104, t["panel"])}
    <rect class="sel" x="508" y="120" width="103" height="17" rx="4" fill="{BLUE}" stroke="{INK}" stroke-width="1.2"/>
    {rows}
    <g class="mounted">{check(603, 129, 4.5)}</g>
    <rect class="mbtn" x="{mx:.1f}" y="188" width="{mw:.1f}" height="13" rx="6.5" fill="#fff" stroke="{INK}" stroke-width="1.6"/>
    {text(mx + mw / 2, 197.5, t["mount"], 7.5, True, anchor="middle")}
    <g class="ptr1">{pointer(590, 160, 0.8)}</g>
  </g>'''

    # ---- Scene 2: the Work drive open; a file double-clicked comes down and opens.
    xs = (398, 452, 506, 560)
    items = ""
    for i, (n, x) in enumerate(zip(t["items"], xs)):
        ic = photo(x, 136, 26, 20, 1.5) if n.endswith(".png") else doc(x + 2, 130, 22, 28, 1.5, tag=[GREEN, RED, RED, SOFT][i])
        items += f'{ic}{text(x + 13, 172, n, 6.5, anchor="middle")}'
        if i != 1:
            items += f'<g>{mini_cloud(x + 24, 158, 11, "#fff")}</g>'
    viewer = f'''<g class="viewer">
    {window(432, 110, 172, 98, t["opened"])}
    <rect x="442" y="130" width="70" height="9" rx="2" fill="{RED}" stroke="{INK}" stroke-width="1.2"/>
    {bar(442, 146, 150, 5, LILAC, 1)}{bar(442, 156, 128, 5, LILAC, 1)}{bar(442, 166, 140, 5, LILAC, 1)}
    <g stroke="{INK}" stroke-width="1.2">
      <rect x="446" y="182" width="12" height="18" fill="{BLUE}"/><rect x="462" y="176" width="12" height="24" fill="{DEEP}"/><rect x="478" y="186" width="12" height="14" fill="{BLUE}"/>
    </g>
    {bar(504, 180, 88, 5, LILAC, 1)}{bar(504, 190, 70, 5, LILAC, 1)}
  </g>'''
    s2 = f'''<g class="s1">
    {window(388, 104, 226, 104, "")}
    {mini_cloud(398, 111, 13, BLUE)}{text(408, 114.5, t["clouds"][0], 7.5, True)}
    <rect class="pick" x="450" y="126" width="30" height="52" rx="4" fill="{BLUE}" opacity="0"/>
    {items}
    <g class="dlCloud">{mini_cloud(476, 158, 11, "#fff")}</g>
    <g class="dl">{arrow_down(476, 158, 6.5)}</g>
    <g class="dlBar"><rect x="452" y="178" width="26" height="4" rx="2" fill="#fff" stroke="{INK}" stroke-width="1"/>
      <rect class="dlFill" x="452" y="178" width="26" height="4" rx="2" fill="{GREEN}"/></g>
    <g class="dlOk">{check(476, 158, 5.5)}</g>
    {viewer}
    <g class="ptr2">{pointer(560, 196, 0.8)}</g>
  </g>'''

    # ---- The clouds in the room, a line from the Work cloud to the computer.
    clouds = ""
    for (cx, cy, w), n, fill in zip(CLOUDS, t["clouds"], TINTS):
        clouds += f'{cloud(cx, cy, w, 2.6, fill)}{text(cx, cy + w * 0.2, n, 11, True, anchor="middle")}'
    c0 = CLOUDS[0]
    link = f'''<path class="link" d="M{c0[0] + 46} {c0[1] + 10} Q290 210 384 182" fill="none" stroke="{INK}" stroke-width="2.2" stroke-dasharray="4 6" stroke-linecap="round"/>'''
    flyer = f'<g class="s1"><g class="fly">{doc(c0[0] - 9, c0[1] - 10, 18, 23, 1.8)}</g></g>'

    ptr1 = [(0, 0.3, tr(0, 0)), (0, 0.9, tr(-50, -32)), (0, 1.0, tr(-50, -32, 0.85)), (0, 1.1, tr(-50, -32)),
            (0, 1.7, tr(mx + mw / 2 - 590, 35)), (0, 1.8, tr(mx + mw / 2 - 590, 35, 0.85)), (0, 1.9, tr(mx + mw / 2 - 590, 35)),
            (0, 2.6, tr(mx + mw / 2 - 590, 35)), (0, 3.2, tr(-170, 20))]
    ptr2 = [(1, 0.3, tr(0, 0)), (1, 0.9, tr(-92, -44)), (1, 0.97, tr(-92, -44, 0.85)), (1, 1.04, tr(-92, -44)),
            (1, 1.11, tr(-92, -44, 0.85)), (1, 1.18, tr(-92, -44)), (1, 1.6, tr(30, 2))]
    fdx, fdy = 465 - c0[0], 146 - c0[1]
    css = scenes(2, DUR) + "\n  " + "\n  ".join([
        anim("ptr1", ptr1, "cubic-bezier(.45,0,.3,1)", "590px 160px"),
        appear("sel", 0, 0.95),
        anim("mbtn", [(0, 1.75, "fill: #fff;"), (0, 1.85, f"fill: {BLUE};"), (0, 2.4, f"fill: {BLUE};"), (0, 2.6, "fill: #fff;")]),
        appear("newEntry", 0, 2.1, dy=-5),
        anim("entryLit", [(0, 2.1, f"fill: {BLUE};"), (0, 4.0, f"fill: {BLUE};"), (0, 4.4, "fill: rgba(255,255,255,0);")]),
        appear("mounted", 0, 2.3),
        anim("link", [(0, 1.9, "opacity: 0; stroke-dashoffset: 0;"), (0, 2.1, "opacity: 1;"), (1, 0, "opacity: 1; stroke-dashoffset: -100;"),
                      (1, 4.9, "opacity: 1; stroke-dashoffset: -350;"), (1, 5.0, "opacity: 0;")]),
        anim("cmark", [(0, 2.3, "opacity: 0;"), (0, 2.55, "opacity: 1;")]),
        anim("ptr2", ptr2, "cubic-bezier(.45,0,.3,1)", "560px 196px"),
        anim("pick", [(1, 0.9, "opacity: 0;"), (1, 1.0, "opacity: 1;"), (1, 2.8, "opacity: 1;"), (1, 2.9, "opacity: 0;")]),
        anim("dlCloud", [(1, 1.1, "opacity: 1;"), (1, 1.2, "opacity: 0;")]),
        anim("dl", [(1, 1.1, "opacity: 0;"), (1, 1.2, "opacity: 1;"), (1, 2.5, "opacity: 1;"), (1, 2.6, "opacity: 0;")]),
        anim("dlBar", [(1, 1.1, "opacity: 0;"), (1, 1.2, "opacity: 1;"), (1, 2.5, "opacity: 1;"), (1, 2.6, "opacity: 0;")]),
        anim("dlFill", [(1, 1.2, "transform: scaleX(0);"), (1, 2.5, "transform: scaleX(1);")], "ease-in-out", "452px 180px"),
        appear("dlOk", 1, 2.5),
        anim("fly", [(1, 1.2, "opacity: 0;" + tr(0, 0)), (1, 1.3, "opacity: 1;" + tr(0, 0)), (1, 1.8, "opacity: 1;" + tr(270 - c0[0], 206 - c0[1], 0.9)), (1, 2.3, "opacity: 1;" + tr(fdx, fdy, 0.75)),
                     (1, 2.45, "opacity: 0;" + tr(fdx, fdy, 0.75))], "ease-in-out", f"{c0[0]}px {c0[1]}px"),
        anim("viewer", [(1, 2.9, "opacity: 0; transform: scale(0.2);"), (1, 3.3, "opacity: 1; transform: scale(1);")], "cubic-bezier(.3,1.3,.5,1)", "465px 146px"),
    ])

    body = f'''{floor()}
{laptop(s1 + s2)}
{link}
{clouds}
<g class="cmark">{check(CLOUDS[0][0] + 40, CLOUDS[0][1] - 22, 8)}</g>
{flyer}'''
    return frame(t, body, css, DUR, titled, t["caps"])


write("cloud", make)
