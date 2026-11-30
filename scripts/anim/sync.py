# "Folder sync": a folder on the phone and one on the computer kept the same: a new photo on the
# phone crosses to the computer; then a file deleted on the computer goes from the phone too.
# python3 scripts/anim/sync.py
import math
from common import *

DUR = 10.0
T = {
    "en": dict(title="Folder sync", aria="A folder on the phone and one on the computer kept the same: a new photo on the phone appears on the computer, and a file deleted on the computer is deleted on the phone",
               caps=("A new file on the phone reaches the computer", "Deleted on the computer, gone from the phone"),
               folder="Projects", synced="Synced with Phone",
               files=("plan.pdf", "beach.jpg", "notes.txt"), new="sunset.jpg"),
    "tr": dict(title="Klasör eşitleme", aria="Telefondaki bir klasör ile bilgisayardaki bir klasör aynı tutulur: telefondaki yeni fotoğraf bilgisayarda belirir, bilgisayarda silinen dosya telefondan da silinir",
               caps=("Telefondaki yeni dosya bilgisayara ulaşır", "Bilgisayarda silinen, telefondan da silinir"),
               folder="Projeler", synced="Telefonla eşitli",
               files=("plan.pdf", "sahil.jpg", "notlar.txt"), new="günbatımı.jpg"),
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
    off = f" transform: translate(0px, {dy}px);" if dy else ""
    on = " transform: translate(0px, 0px);" if dy else ""
    f = [(k, a, "opacity: 0;" + off), (k, a + 0.25, "opacity: 1;" + on)]
    if b is not None:
        f += [(k, b, "opacity: 1;"), (k, b + 0.25, "opacity: 0;")]
    return anim(name, f, "ease-out")


def tr(dx, dy, s=1):
    return f"transform: translate({dx}px, {dy}px) scale({s});"


def sync_icon(cx, cy, r):
    """Two arrows chasing each other round a circle."""
    out = ""
    for a0 in (200, 20):
        a1 = a0 + 125
        pt = lambda a: (cx + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a)))
        (x0, y0), (x1, y1) = pt(a0), pt(a1)
        out += f'<path d="M{x0:.1f} {y0:.1f} A{r} {r} 0 0 1 {x1:.1f} {y1:.1f}" fill="none" stroke="{INK}" stroke-width="3.2" stroke-linecap="round"/>'
        # The arrowhead at the end, along the tangent.
        ta = math.radians(a1 + 90)
        tx, ty = math.cos(ta), math.sin(ta)
        nx, ny = -ty, tx
        hx, hy = x1 + tx * 6, y1 + ty * 6
        out += f'<path d="M{hx:.1f} {hy:.1f} L{x1 + nx * 5:.1f} {y1 + ny * 5:.1f} L{x1 - nx * 5:.1f} {y1 - ny * 5:.1f} Z" fill="{INK}" stroke="{INK}" stroke-width="1.5" stroke-linejoin="round"/>'
    return out


def trash(x, y):
    """A small trash can, its lid (class lid) apart; x, y its body's top left."""
    return f'''<g>
  <path d="M{x} {y} L{x+22} {y} L{x+19} {y+26} Q{x+19} {y+28} {x+17} {y+28} L{x+5} {y+28} Q{x+3} {y+28} {x+3} {y+26} Z" fill="#fff" stroke="{INK}" stroke-width="1.8" stroke-linejoin="round"/>
  <path d="M{x+8} {y+6} L{x+8.5} {y+22} M{x+14} {y+6} L{x+13.5} {y+22}" stroke="{GUIDE}" stroke-width="1.6" stroke-linecap="round"/>
  <g class="lid"><rect x="{x-3}" y="{y-5}" width="28" height="4" rx="2" fill="{LILAC}" stroke="{INK}" stroke-width="1.6"/>
    <path d="M{x+8} {y-5} L{x+8} {y-8} L{x+14} {y-8} L{x+14} {y-5}" fill="none" stroke="{INK}" stroke-width="1.6"/></g>
</g>'''


CX, CY = 322, 152  # the sync arrows


def make(lang, titled):
    t = T[lang]
    names = t["files"]
    # Computer rows (y of row i) and phone rows.
    ry = lambda i: 136 + i * 17
    py = lambda i: 264 + i * 30
    ico = lambda i, x, y, s: photo(x, y + 2 * s, 14 * s, 10 * s, 1.2 * s + 0.2) if names[i].endswith(".jpg") else doc(x + s, y, 10 * s, 13 * s, 1.2 * s + 0.2, tag=[RED, RED, GREEN][i])

    def crow(i, y, name, bold=False, icon=None):
        ic = icon if icon is not None else ico(i, 428, y, 1)
        return f'{ic}{text(447, y + 10, name, 7.5, bold)}<line x1="426" y1="{y + 15.5}" x2="606" y2="{y + 15.5}" stroke="{LILAC}" stroke-width="1"/>'

    def prow(i, y, name, icon=None):
        ic = icon if icon is not None else ico(i, 166, y + 3, 1.45)
        return f'{ic}{text(189, y + 16, name, 8)}<line x1="164" y1="{y + 27}" x2="266" y2="{y + 27}" stroke="{GUIDE}" stroke-width="1"/>'

    newc = lambda y: photo(428, y + 2, 14, 10, 1.4)
    newp = lambda y: photo(166, y + 6, 20, 14.5, 1.6)

    dx_fly, dy_fly = 428 - 166, ry(3) + 2 - (py(3) + 6)
    ptr = [(1, 0.3, tr(0, 0)), (1, 0.6, tr(0, 0, 0.85)), (1, 1.6, tr(392 - 432, 196 - ry(2) - 8, 0.85)), (1, 1.75, tr(392 - 432, 196 - ry(2) - 8)), (1, 2.4, tr(150, 0))]
    drag = [(1, 0.6, "opacity: 1;" + tr(0, 0)), (1, 1.6, "opacity: 1;" + tr(395 - 428, 186 - ry(2), 0.8)), (1, 1.8, "opacity: 0;" + tr(395 - 428, 196 - ry(2), 0.4))]
    css = scenes(2, DUR) + "\n  " + "\n  ".join([
        "@keyframes spin { from { transform: rotate(0deg); } to { transform: rotate(360deg); } }",
        f".spin {{ animation: spin 2.5s linear infinite; transform-origin: {CX}px {CY}px; }}",
        # Scene 1: the new photo on the phone, flying over the arrows into the computer's folder.
        appear("pNew", 0, 0.6, dy=-6),
        anim("pLit", [(0, 0.6, f"fill: {BLUE};"), (0, 4.2, f"fill: {BLUE};"), (0, 4.5, "fill: rgba(255,255,255,0);")]),
        anim("fly", [(0, 1.3, "opacity: 0;" + tr(0, 0)), (0, 1.4, "opacity: 1;" + tr(0, 0)),
                     (0, 2.1, "opacity: 1;" + tr(CX - 176, CY - (py(3) + 13), 0.9)), (0, 2.8, "opacity: 1;" + tr(dx_fly, dy_fly, 0.7)),
                     (0, 2.9, "opacity: 0;" + tr(dx_fly, dy_fly, 0.7))], "ease-in-out", f"166px {py(3) + 6}px"),
        appear("cNew", 0, 2.8),
        anim("cLit", [(0, 2.8, f"fill: {BLUE};"), (0, 4.2, f"fill: {BLUE};"), (0, 4.5, "fill: rgba(255,255,255,0);")]),
        appear("okA", 0, 3.0),
        # Scene 2: the notes dragged to the trash; then gone from the phone as well.
        anim("ptr", ptr, "cubic-bezier(.45,0,.3,1)", "432px 178px"),
        anim("drag", drag, "cubic-bezier(.45,0,.3,1)", f"428px {ry(2)}px"),
        anim("lid", [(1, 1.6, tr(0, 0)), (1, 1.7, "transform: translate(-2px, -5px) rotate(-14deg);"), (1, 1.95, tr(0, 0))], "ease-out", "380px 180px"),
        anim("cGone", [(1, 0.6, "opacity: 1;"), (1, 0.8, "opacity: 0.35;"), (1, 1.6, "opacity: 0.35;"), (1, 1.8, "opacity: 0;")]),
        anim("cUp", [(1, 1.8, tr(0, 0)), (1, 2.1, tr(0, -17))], "ease-in-out"),
        anim("pStrike", [(1, 2.9, "opacity: 0; transform: scaleX(0);"), (1, 3.2, "opacity: 1; transform: scaleX(1);")], "ease-out", f"164px {py(2) + 13}px"),
        appear("pRed", 1, 2.8),
        anim("pGone", [(1, 3.4, "opacity: 1;"), (1, 3.7, "opacity: 0;")]),
        anim("pUp", [(1, 3.7, tr(0, 0)), (1, 4.0, tr(0, -30))], "ease-in-out"),
        anim("fast", [(1, 1.9, "opacity: 0;"), (1, 2.1, "opacity: 1;"), (1, 2.9, "opacity: 1;"), (1, 3.1, "opacity: 0;")]),
    ])

    head = f'''{window(420, 104, 194, 106, t["folder"])}
    {check(431, 125.5, 4.5)}{text(441, 129, t["synced"], 7, True, SOFT)}'''
    rows3 = lambda skip=None: "".join(crow(i, ry(i), n) for i, n in enumerate(names) if i != skip)
    s1 = f'''<g class="s0">{head}{rows3()}
    <g class="cNew"><rect class="cLit" x="423" y="{ry(3) - 1}" width="186" height="17" rx="4" fill="{BLUE}"/>{crow(0, ry(3), t["new"], True, newc(ry(3)))}<g class="okA">{check(600, ry(3) + 7.5, 5)}</g></g>
  </g>'''
    s2 = f'''<g class="s1">{head}{rows3(2)}
    <g class="cGone">{crow(2, ry(2), names[2])}</g>
    <g class="cUp">{crow(0, ry(3), t["new"], icon=newc(ry(3)))}</g>
    {trash(384, 178)}
    <g class="drag">{ico(2, 428, ry(2), 1)}</g>
    <g class="ptr">{pointer(432, 178, 0.8)}</g>
  </g>'''

    # The phone's folder.
    phead = f'{folder(166, 242, 14, 11, 1.4)}{text(185, 252, t["folder"], 9, True)}'
    prows = lambda skip=None: "".join(prow(i, py(i), n) for i, n in enumerate(names) if i != skip)
    ph1 = f'''<g class="s0">{phead}{prows()}
    <g class="pNew"><rect class="pLit" x="161" y="{py(3) + 1}" width="108" height="25" rx="6" fill="{BLUE}"/>{prow(0, py(3), t["new"], newp(py(3)))}<g class="okA">{check(258, py(3) + 13, 6)}</g></g></g>'''
    ph2 = f'''<g class="s1">{phead}{prows(2)}
    <g class="pGone"><rect class="pRed" x="161" y="{py(2) + 1}" width="108" height="25" rx="6" fill="#fde2df"/>{prow(2, py(2), names[2])}
      <path class="pStrike" d="M164 {py(2) + 13} L266 {py(2) + 13}" stroke="{RED}" stroke-width="2.4" stroke-linecap="round"/></g>
    <g class="pUp">{prow(0, py(3), t["new"], newp(py(3)))}</g></g>'''

    between = f'''<g stroke="{GUIDE}" stroke-width="2" stroke-dasharray="3 5" fill="none" stroke-linecap="round">
    <path d="M262 208 Q290 180 {CX - 22} {CY + 10}"/><path d="M{CX + 22} {CY - 8} Q345 140 370 140"/></g>
  <circle cx="{CX}" cy="{CY}" r="24" fill="#fff" stroke="{INK}" stroke-width="2.4"/>
  <g class="spin">{sync_icon(CX, CY, 13)}</g>
  <g class="s1"><g class="fast"><circle cx="{CX}" cy="{CY}" r="29" fill="none" stroke="{RED}" stroke-width="2.2" stroke-dasharray="4 5"/></g></g>'''
    fly = f'<g class="s0"><g class="fly">{newp(py(3))}</g></g>'

    body = f'''{floor()}
{laptop(s1 + s2)}
{phone(ph1 + ph2)}
{between}
{fly}'''
    return frame(t, body, css, DUR, titled, t["caps"])


write("sync", make)
