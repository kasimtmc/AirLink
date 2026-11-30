# "Tray panel": the computer drawn closer; a click on AirLink's tray icon slides its panel up:
# the phone and its battery, what is playing (play, pause), then its tabs one after another.
# python3 scripts/anim/tray.py
from common import *

DUR = 10.0
T = {
    "en": dict(title="Tray panel", aria="A click on AirLink's tray icon opens a panel with the phone and its battery, the music playing, and tabs for notifications, messages, calls, contacts and drives",
               caps=("One click on the tray icon", "Everything from the phone, a tab each"), dev="Phone", on="Connected", bat="82%",
               song="Morning Light", artist="The Paper Boats",
               tabs=("Notifications", "Messages", "Calls", "Contacts", "Drives")),
    "tr": dict(title="Tepsi paneli", aria="AirLink'in tepsi simgesine tıklamak telefonu ve pilini, çalan müziği, bildirim, mesaj, arama, kişi ve sürücü sekmelerini gösteren paneli açar",
               caps=("Tepsi simgesine tek tık", "Telefondaki her şey, her biri bir sekmede"), dev="Telefon", on="Bağlı", bat="%82",
               song="Sabah Işığı", artist="Kâğıt Kayıklar",
               tabs=("Bildirimler", "Mesajlar", "Aramalar", "Kişiler", "Sürücüler")),
}
S, TX, TY = 1.45, -275, -11.3   # the computer drawn closer: its own coordinates scaled up
SW = 1.4                         # strokes inside the screen (scaled up with it)


def kf(name, k, steps):
    """Keyframes from (seconds into scene k, css) steps; the first holds from 0%, the last to 100%."""
    out = []
    for i, (s, css) in enumerate(steps):
        sel = pct(k, 2, s, DUR)
        if i == 0:
            sel = "0%, " + sel
        if i == len(steps) - 1:
            sel += ", 100%"
        out.append(f"{sel} {{ {css} }}")
    return f"@keyframes {name} {{ " + " ".join(out) + " }"


def task_y(x):
    """The top of the taskbar at x (it follows the turned screen's bottom edge)."""
    return 206 - (x - 377) * 0.0397


def taskbar(tray_icon):
    yl, yr = task_y(376), task_y(630)
    items = "".join(f'<rect x="{x}" y="{task_y(x) + 3.5:.1f}" width="9" height="9" rx="2" fill="{c}" stroke="{INK}" stroke-width="1.1"/>'
                    for x, c in ((386, INK), (400, BLUE), (413, YELLOW), (426, GREEN)))
    wx = 584
    wifi = f'<path d="M{wx-4} {task_y(wx)+7:.1f} Q{wx} {task_y(wx)+3:.1f} {wx+4} {task_y(wx)+7:.1f} M{wx-2} {task_y(wx)+9:.1f} Q{wx} {task_y(wx)+7.5:.1f} {wx+2} {task_y(wx)+9:.1f}" stroke="{INK}" stroke-width="1.1" fill="none" stroke-linecap="round"/>'
    return f'''<path d="M372 {yl:.1f} L632 {yr:.1f} L632 230 L372 230 Z" fill="#fff" stroke="{INK}" stroke-width="{SW}"/>
  {items}{tray_icon}{wifi}
  {text(608, task_y(608) + 10.5, "10:42", 6, True, anchor="middle")}'''


def airlink_icon(cx, cy, r=5.2):
    """AirLink's tray icon: a blue round with two linked rings."""
    return f'''<g><circle cx="{cx}" cy="{cy:.1f}" r="{r}" fill="{BLUE}" stroke="{INK}" stroke-width="1.2"/>
  <circle cx="{cx-1.6}" cy="{cy:.1f}" r="2.2" fill="none" stroke="{INK}" stroke-width="1"/><circle cx="{cx+1.6}" cy="{cy:.1f}" r="2.2" fill="none" stroke="{INK}" stroke-width="1"/></g>'''


# Tab glyphs, centred at 0, 0 (about 9 across).
def g_bell():
    return f'<path d="M-3.5 2 L-3.5 -1 Q-3.5 -4.5 0 -4.5 Q3.5 -4.5 3.5 -1 L3.5 2 L4.5 3 L-4.5 3 Z M-1.2 3.6 Q0 5.2 1.2 3.6" fill="{YELLOW}" stroke="{INK}" stroke-width="1" stroke-linejoin="round"/>'


def g_chat():
    return f'<path d="M-4.5 -3.5 L4.5 -3.5 L4.5 2.5 L-1 2.5 L-3.5 4.8 L-3.5 2.5 L-4.5 2.5 Z" fill="{BLUE}" stroke="{INK}" stroke-width="1" stroke-linejoin="round"/>'


def g_call():
    return f'<path d="M-4 -4 L-1.6 -4 L-0.6 -1.4 L-2 -0.4 Q-0.8 1.8 0.8 2.6 L1.8 1.2 L4.2 2.2 L4.2 4.4 Q-4.6 4.6 -4 -4 Z" fill="{GREEN}" stroke="{INK}" stroke-width="1" stroke-linejoin="round"/>'


def g_person():
    return f'<circle cx="0" cy="-2" r="2.2" fill="{LILAC}" stroke="{INK}" stroke-width="1"/><path d="M-4 4.5 Q-4 0.6 0 0.6 Q4 0.6 4 4.5 Z" fill="{LILAC}" stroke="{INK}" stroke-width="1"/>'


def g_drive():
    return f'<rect x="-4.5" y="-3" width="9" height="6.5" rx="1.5" fill="{ORANGE}" stroke="{INK}" stroke-width="1"/><circle cx="2.2" cy="1.3" r="0.9" fill="{INK}"/>'


GLYPHS = (g_bell, g_chat, g_call, g_person, g_drive)
PX, PY, PW, PH = 492, 100, 128, 98   # the panel
TABX, TABY, TABW = PX + 4, 160, 24
SHIFT = -6                       # the panel kept clear of the screen's turned right edge


def panel(t, k, playing_cls):
    """The panel: the phone, the music, the tabs; tab contents shown by the classes tab{k}_{i}."""
    x0 = PX + 4
    w = PW - 8
    tabs = "".join(f'<g transform="translate({TABX + TABW * i + TABW / 2} {TABY + 7})">{g()}</g>' for i, g in enumerate(GLYPHS))
    contents = "".join(f'''<g class="tab{k}_{i}">{text(x0 + 2, 186, t["tabs"][i], 6.5, True)}
      {bar(x0 + 2, 189.5, (52, 70, 44, 60, 36)[i], 4, LILAC, 0.8)}</g>''' for i in range(5))
    bat = f'''<rect x="577" y="111" width="13" height="7" rx="1.5" fill="#fff" stroke="{INK}" stroke-width="1"/>
      <rect x="578.3" y="112.3" width="8.6" height="4.4" rx="0.8" fill="{GREEN}"/><rect x="590" y="113" width="1.6" height="3" fill="{INK}"/>'''
    return f'''<g transform="translate({SHIFT} 0)">
    <rect x="{PX}" y="{PY}" width="{PW}" height="{PH}" rx="6" fill="#fff" stroke="{INK}" stroke-width="{SW}"/>
    <rect x="{x0}" y="104" width="{w}" height="21" rx="5" fill="{BLUE}" stroke="{INK}" stroke-width="1.1"/>
    <rect x="{x0 + 5}" y="107.5" width="8" height="14" rx="2" fill="#fff" stroke="{INK}" stroke-width="1"/>
    {text(x0 + 18, 114.5, t["dev"], 7, True)}
    <circle cx="{x0 + 20}" cy="119.8" r="1.6" fill="{GREEN}"/>{text(x0 + 24, 121.8, t["on"], 5.5, color=SOFT)}
    {bat}{text(593.5, 117.5, t["bat"], 5.8, True)}
    <rect x="{x0}" y="128" width="{w}" height="28" rx="5" fill="#fff" stroke="{INK}" stroke-width="1.1"/>
    <rect x="{x0 + 4}" y="131.5" width="15" height="15" rx="3" fill="{ORANGE}" stroke="{INK}" stroke-width="1"/>
    <circle cx="{x0 + 11.5}" cy="139" r="3" fill="#fff" stroke="{INK}" stroke-width="0.9"/>
    {text(x0 + 23, 138, t["song"], 6.5, True)}
    {text(x0 + 23, 145.5, t["artist"], 5.3, color=SOFT)}
    <path d="M581 136 L581 142 M587 136 L582 139 L587 142 Z" stroke="{INK}" stroke-width="1" fill="{INK}" stroke-linejoin="round"/>
    <path d="M609 136 L609 142 M603 136 L608 139 L603 142 Z" stroke="{INK}" stroke-width="1" fill="{INK}" stroke-linejoin="round"/>
    <circle cx="595" cy="139" r="5.5" fill="{BLUE}" stroke="{INK}" stroke-width="1.1"/>
    <g class="{playing_cls}A"><path d="M593.4 136.4 L593.4 141.6 L597.8 139 Z" fill="{INK}" stroke="{INK}" stroke-width="0.8" stroke-linejoin="round"/></g>
    <g class="{playing_cls}B"><rect x="592.6" y="136.4" width="1.7" height="5.2" fill="{INK}"/><rect x="595.7" y="136.4" width="1.7" height="5.2" fill="{INK}"/></g>
    <rect x="{x0 + 4}" y="150" width="{w - 8}" height="2.6" rx="1.3" fill="{LILAC}"/>
    <rect class="{playing_cls}P" x="{x0 + 4}" y="150" width="{w - 8}" height="2.6" rx="1.3" fill="{INK}"/>
    <rect x="{x0}" y="{TABY}" width="{w}" height="14" rx="4" fill="{LILAC}" stroke="{INK}" stroke-width="1"/>
    <rect class="hl{k}" x="{TABX + 1}" y="{TABY + 1}" width="{TABW - 2}" height="12" rx="3.5" fill="#fff" stroke="{INK}" stroke-width="1.1"/>
    {tabs}
    {badge(TABX + TABW * 1.5 + 6, TABY + 2.5, 2, 3.4)}
    {contents}
  </g>'''


def make(lang, titled):
    t = T[lang]
    big = f"translate({TX} {TY}) scale({S})"
    icx, icy = 570, task_y(570) + 8
    # Tab steps in scene 2: tab i is picked at STEP[i] seconds.
    STEP = (0.3, 1.2, 2.1, 3.0, 3.9)
    tabx = lambda i: TABX + TABW * i + TABW / 2 + SHIFT
    ptr_steps = []
    for i, s in enumerate(STEP):
        ptr_steps += [(s - 0.35 if i else 0.0, f"transform: translate({tabx(i) + 4 - 592:.1f}px, {TABY + 11 - 142.5:.1f}px);" if i else "transform: translate(0px, 0px);")]
        ptr_steps += [(s, f"transform: translate({tabx(i) + 4 - 592:.1f}px, {TABY + 11 - 142.5:.1f}px);")]
    # (scene 2's pointer starts at the play button, where scene 1 left it)
    hl = [(0.0, "transform: translate(0px, 0px);")]
    for i, s in enumerate(STEP[1:], 1):
        hl += [(s, f"transform: translate({TABW * (i - 1)}px, 0px);"), (s + 0.15, f"transform: translate({TABW * i}px, 0px);")]
    tabcss = []
    for i in range(5):
        a = STEP[i] + (0.1 if i else -10)
        b = STEP[i + 1] + 0.1 if i < 4 else 99
        steps = []
        if i:
            steps += [(a, "opacity: 0;"), (a + 0.12, "opacity: 1;")]
        else:
            steps += [(0.0, "opacity: 1;")]
        if i < 4:
            steps += [(b, "opacity: 1;"), (b + 0.05, "opacity: 0;")]
        tabcss.append(kf(f"tab1_{i}", 1, steps) + f"\n  .tab1_{i} {{ animation: tab1_{i} {DUR}s linear infinite; }}")
    css = scenes(2, DUR) + "\n  " + "\n  ".join([
        kf("ptrA", 0, [(0.3, "transform: translate(0px, 0px);"), (1.2, f"transform: translate({icx - 3 - 540}px, {icy + 1 - 160:.1f}px);"), (1.9, f"transform: translate({icx - 3 - 540}px, {icy + 1 - 160:.1f}px);"),
                       (2.8, "transform: translate(52px, -17.5px);")]),
        kf("prA", 0, [(1.25, "transform: scale(1);"), (1.32, "transform: scale(0.82);"), (1.45, "transform: scale(1);"),
                      (2.95, "transform: scale(1);"), (3.02, "transform: scale(0.82);"), (3.15, "transform: scale(1);")]),
        kf("ring", 0, [(1.3, "opacity: 0; transform: scale(0.5);"), (1.4, "opacity: 1; transform: scale(0.7);"), (1.9, "opacity: 0; transform: scale(1.8);")]),
        kf("slide", 0, [(1.4, "transform: translate(0px, 104px);"), (2.0, "transform: translate(0px, 0px);")]),
        kf("playA", 0, [(3.0, "opacity: 1;"), (3.05, "opacity: 0;")]),
        kf("playB", 0, [(3.0, "opacity: 0;"), (3.05, "opacity: 1;")]),
        kf("playP", 0, [(3.0, "transform: scaleX(0.32);"), (5.0, "transform: scaleX(0.5);")]),
        kf("hl1", 1, hl),
        kf("ptrB", 1, ptr_steps),
        kf("playP1", 1, [(0.0, "transform: scaleX(0.5);"), (5.0, "transform: scaleX(0.68);")]),
    ] + tabcss) + f'''
  .ptrA {{ animation: ptrA {DUR}s cubic-bezier(.45,0,.3,1) infinite; }}
  .prA {{ animation: prA {DUR}s linear infinite; transform-origin: 540px 160px; }}
  .ring {{ animation: ring {DUR}s ease-out infinite; transform-origin: {icx}px {icy:.1f}px; }}
  .slide {{ animation: slide {DUR}s cubic-bezier(.3,.7,.3,1) infinite; }}
  .play0A {{ animation: playA {DUR}s linear infinite; }}
  .play0B {{ animation: playB {DUR}s linear infinite; }}
  .play0P {{ animation: playP {DUR}s linear infinite; transform-origin: {PX+8+SHIFT}px 0px; }}
  .play1A {{ opacity: 0; }}
  .play1P {{ animation: playP1 {DUR}s linear infinite; transform-origin: {PX+8+SHIFT}px 0px; }}
  .tab0_1, .tab0_2, .tab0_3, .tab0_4 {{ opacity: 0; }}
  .hl1 {{ animation: hl1 {DUR}s cubic-bezier(.4,0,.3,1) infinite; }}
  .ptrB {{ animation: ptrB {DUR}s cubic-bezier(.45,0,.3,1) infinite; }}
  .prB {{ animation: prB {DUR}s linear infinite; transform-origin: 592px 142.5px; }}'''
    chain = []
    for s in STEP:
        chain += [(s - 0.06, "transform: scale(1);"), (s, "transform: scale(0.82);"), (s + 0.12, "transform: scale(1);")]
    css += "\n  " + kf("prB", 1, chain)

    tray = airlink_icon(icx, icy)
    border = f'<path d="M376 100 L624 91 L630 214 L374 224 Z" fill="none" stroke="{INK}" stroke-width="2.4" stroke-linejoin="round"/>'

    def screen(k):
        slide = "slide" if k == 0 else ""
        ring = f'<circle class="ring" cx="{icx}" cy="{icy:.1f}" r="8" fill="none" stroke="{INK}" stroke-width="1.4"/>' if k == 0 else ""
        lit = f'<circle cx="{icx}" cy="{icy:.1f}" r="7.5" fill="{LILAC}" stroke="{INK}" stroke-width="0.8"/>' if k == 1 else ""
        ptr = (f'<g class="ptrA"><g class="prA">{pointer(540, 160, 0.62)}</g></g>' if k == 0
               else f'<g class="ptrB"><g class="prB">{pointer(592, 142.5, 0.62)}</g></g>')
        return f'''<g class="s{k}">
    <g clip-path="url(#scr)">
      <g class="{slide}">{panel(t, k, f"play{k}")}</g>
      {taskbar(lit + tray)}
    </g>
    {ring}
    {ptr}
  </g>'''

    body = f'''{floor()}
<g transform="{big}">
  {laptop()}
  {screen(0)}{screen(1)}
  {border}
</g>'''
    return frame(t, body, css, DUR, titled, t["caps"])


write("tray", make)
