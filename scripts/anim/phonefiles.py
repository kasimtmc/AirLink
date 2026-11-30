# "Phone files and gallery": on the computer, the phone's files in a window; photos chosen there
# come down to the desktop; then a file dropped into the window goes up to the phone.
# python3 scripts/anim/phonefiles.py
from common import *

DUR = 10.0
T = {
    "en": dict(title="Phone files and gallery", aria="The phone's folders and photos in a window on the computer: chosen photos are downloaded to the desktop, and a file dropped into the window is uploaded to the phone",
               caps=("Browse the phone, download photos", "Drop a file to upload it to the phone"), win="Files", phone="Phone",
               cam="Camera", docs="Documents", dl="Download", up="Uploading…",
               files=("notes.txt", "invoice.pdf", "recipe.pdf"), new="slides.pdf"),
    "tr": dict(title="Telefon dosyaları ve galeri", aria="Telefonun klasörleri ve fotoğrafları bilgisayarda bir pencerede: seçilen fotoğraflar masaüstüne indirilir, pencereye bırakılan dosya telefona yüklenir",
               caps=("Telefona göz atın, fotoğrafları indirin", "Bir dosyayı bırakın, telefona yüklensin"), win="Dosyalar", phone="Telefon",
               cam="Kamera", docs="Belgeler", dl="İndir", up="Yükleniyor…",
               files=("notlar.txt", "fatura.pdf", "tarif.pdf"), new="sunum.pdf"),
}
p = lambda k, s: pct(k, 2, s, DUR)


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
    """Fades in at a (sliding dy px into place), out at b."""
    off = f" transform: translate(0px, {dy}px);" if dy else ""
    on = " transform: translate(0px, 0px);" if dy else ""
    f = [(k, a, "opacity: 0;" + off), (k, a + 0.25, "opacity: 1;" + on)]
    if b is not None:
        f += [(k, b, "opacity: 1;"), (k, b + 0.25, "opacity: 0;")]
    return anim(name, f, "ease-out")


def tr(dx, dy, s=1):
    return f"transform: translate({dx}px, {dy}px) scale({s});"


# Scene 1's window: x 446..614, y 106..202; photos 2 rows of 4.
PX = (456, 494, 532, 570)
PY = (140, 167)


def make(lang, titled):
    t = T[lang]
    bw = text_width(t["dl"], 7.5, True) + 14
    bx = 606 - bw
    # Scene 1 pointer: drawn at (600, 196), moved to photo 1, photo 3, then the button.
    ptr1 = [(0, 0.3, tr(0, 0)), (0, 0.9, tr(-126, -42)), (0, 1.0, tr(-126, -42, 0.85)), (0, 1.1, tr(-126, -42)),
            (0, 1.6, tr(-50, -42)), (0, 1.7, tr(-50, -42, 0.85)), (0, 1.8, tr(-50, -42)),
            (0, 2.4, tr(bx + bw / 2 - 600, -68)), (0, 2.5, tr(bx + bw / 2 - 600, -68, 0.85)), (0, 2.6, tr(bx + bw / 2 - 600, -68)),
            (0, 3.4, tr(bx + bw / 2 - 600, -68)), (0, 4.0, tr(10, -20))]
    # Scene 2 pointer: drawn at the desktop doc (402, 160), drags it into the window's list.
    ptr2 = [(1, 0.4, tr(0, 0)), (1, 0.6, tr(0, 0, 0.85)), (1, 1.8, tr(96, 36, 0.85)), (1, 2.0, tr(96, 36)), (1, 2.6, tr(170, -12))]
    drag = [(1, 0.6, tr(0, 0)), (1, 1.8, tr(96, 36)), (1, 1.95, "opacity: 1;" + tr(96, 36, 0.6)), (1, 2.05, "opacity: 0;" + tr(96, 36, 0.6))]
    css = scenes(2, DUR) + "\n  " + "\n  ".join([
        anim("ptr1", ptr1, "cubic-bezier(.45,0,.3,1)", "600px 196px"),
        appear("tick1", 0, 1.0), appear("tick3", 0, 1.7),
        anim("btn", [(0, 2.45, f"fill: #fff;"), (0, 2.55, f"fill: {BLUE};"), (0, 3.4, f"fill: {BLUE};"), (0, 3.6, "fill: #fff;")]),
        anim("fly1", [(0, 2.6, "opacity: 0;" + tr(0, 0)), (0, 2.7, "opacity: 1;" + tr(0, 0)), (0, 3.5, "opacity: 1;" + tr(-64, -12))], "cubic-bezier(.4,0,.3,1)"),
        anim("fly3", [(0, 2.75, "opacity: 0;" + tr(0, 0)), (0, 2.85, "opacity: 1;" + tr(0, 0)), (0, 3.65, "opacity: 1;" + tr(-140, 22))], "cubic-bezier(.4,0,.3,1)"),
        appear("got1", 0, 3.6), appear("got3", 0, 3.75),
        anim("ptr2", ptr2, "cubic-bezier(.45,0,.3,1)", "402px 160px"),
        anim("drag", drag, "cubic-bezier(.45,0,.3,1)", "402px 160px"),
        appear("newRow", 1, 2.0, dy=-4),
        anim("upBar", [(1, 2.1, "transform: scaleX(0);"), (1, 3.1, "transform: scaleX(1);")], "ease-in-out", "540px 203px"),
        appear("upDone", 1, 3.15),
        anim("upText", [(1, 2.0, "opacity: 0;"), (1, 2.1, "opacity: 1;"), (1, 3.1, "opacity: 1;"), (1, 3.2, "opacity: 0;")]),
        appear("phoneRow", 1, 3.4, dy=-6),
        anim("phoneLit", [(1, 3.4, f"fill: {BLUE};"), (1, 4.6, f"fill: {BLUE};"), (1, 4.9, "fill: #fff;")]),
    ])

    # ---- Scene 1: the phone's Camera folder; two photos chosen, downloaded to the desktop.
    photos = "".join(photo(x, y, 32, 22, 1.5) for y in PY for x in PX)
    s1 = f'''<g class="s0">
    {window(446, 104, 168, 106, t["win"] + " · " + t["phone"])}
    {folder(454, 123, 11, 9, 1.2)}
    {text(469, 131, t["phone"] + " › " + t["cam"], 7, True, SOFT)}
    <rect class="btn" x="{bx:.1f}" y="122" width="{bw:.1f}" height="12" rx="6" fill="#fff" stroke="{INK}" stroke-width="1.6"/>
    {text(bx + bw / 2, 131, t["dl"], 7.5, True, anchor="middle")}
    {photos}
    <rect x="{PX[0]-2}" y="{PY[0]-2}" width="36" height="26" rx="4" fill="none" stroke="{INK}" stroke-width="1.6" class="tick1"/>
    <rect x="{PX[2]-2}" y="{PY[0]-2}" width="36" height="26" rx="4" fill="none" stroke="{INK}" stroke-width="1.6" class="tick3"/>
    <g class="tick1">{check(PX[0] + 31, PY[0] + 2, 5.5)}</g>
    <g class="tick3">{check(PX[2] + 31, PY[0] + 2, 5.5)}</g>
    <g class="fly1"><g>{photo(PX[0], PY[0], 32, 22, 1.5)}</g></g>
    <g class="fly3"><g>{photo(PX[2], PY[0], 32, 22, 1.5)}</g></g>
    <g class="got1">{check(422, 150, 5)}</g>
    <g class="got3">{check(422, 184, 5)}</g>
    <g class="ptr1">{pointer(600, 196, 0.8)}</g>
  </g>'''

    # ---- Scene 2: the phone's Documents folder; a PDF from the desktop dropped in, uploaded.
    rows = ""
    for i, name in enumerate(t["files"]):
        y = 136 + i * 17
        rows += f'{doc(456, y, 10, 13, 1.2, tag=[GREEN, RED, ORANGE][i])}{text(472, y + 10, name, 7.5)}'
        rows += f'<line x1="454" y1="{y + 15.5}" x2="606" y2="{y + 15.5}" stroke="{LILAC}" stroke-width="1"/>'
    s2 = f'''<g class="s1">
    {window(446, 104, 168, 106, t["win"] + " · " + t["phone"])}
    {folder(454, 121, 11, 9, 1.2)}
    {text(469, 129, t["phone"] + " › " + t["docs"], 7, True, SOFT)}
    {rows}
    <g class="newRow">
      <rect x="450" y="187" width="160" height="19" rx="4" fill="{BLUE}" stroke="{INK}" stroke-width="1.2"/>
      {doc(456, 190, 10, 13, 1.2)}{text(472, 200, t["new"], 7.5, True)}
      <g class="upText">{text(604, 199, t["up"], 6.5, color=SOFT, anchor="end")}</g>
      <rect class="upBar" x="540" y="202" width="64" height="2" fill="{GREEN}"/>
      <g class="upDone">{check(600, 196.5, 5)}</g>
    </g>
    {doc(390, 140, 24, 30, 1.8)}
    {text(402, 182, t["new"], 6.5, anchor="middle")}
    <g class="drag">{doc(390, 140, 24, 30, 1.8)}</g>
    <g class="ptr2">{pointer(402, 160, 0.8)}</g>
  </g>'''

    # ---- The phone: its Camera, then its Documents (the new file arriving at the end).
    gallery = "".join(photo(166 + c * 52, 262 + r * 42, 46, 36, 1.8) for r in range(3) for c in range(2))
    ph1 = f'''<g class="s0">{folder(166, 242, 14, 11, 1.4)}{text(185, 252, t["cam"], 9, True)}{gallery}</g>'''
    prow = lambda y, name, tag, extra="": f'{doc(168, y + 3, 15, 19, 1.5, tag=tag)}{text(189, y + 16, name, 8)}{extra}'
    plist = "".join(f'<g>{prow(264 + i * 30, n, [GREEN, RED, ORANGE][i])}<line x1="164" y1="{291 + i * 30}" x2="266" y2="{291 + i * 30}" stroke="{GUIDE}" stroke-width="1"/></g>' for i, n in enumerate(t["files"]))
    ph2 = f'''<g class="s1">{folder(166, 242, 14, 11, 1.4)}{text(185, 252, t["docs"], 9, True)}{plist}
    <g class="phoneRow"><rect class="phoneLit" x="162" y="353" width="106" height="26" rx="6" fill="{BLUE}" stroke="{INK}" stroke-width="1.4"/>
      {prow(354, t["new"], RED)}{check(256, 366, 6)}</g></g>'''

    body = f'''{floor()}
{laptop(s1 + s2)}
{phone(ph1 + ph2)}'''
    return frame(t, body, css, DUR, titled, t["caps"])


write("phonefiles", make)
