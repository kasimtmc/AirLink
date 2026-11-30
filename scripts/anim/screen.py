# "Screen and apps": the phone's screen in a window on the computer, where a click opens an app
# on the phone; then an app pops out into its own window and its shortcut lands on the desktop.
# python3 scripts/anim/screen.py
from common import *

DUR = 10.0
T = {
    "en": dict(title="Screen and apps", aria="The phone's screen shown on the computer: a click there opens an app on the phone; an app pops out into its own window with a desktop shortcut",
               caps=("Your phone's screen on the computer", "Apps in windows of their own"), notes="Ruminote", chat="Chat",
               hi="See you at six?", ok="Sure!"),
    "tr": dict(title="Ekran ve uygulamalar", aria="Telefonun ekranı bilgisayarda: oradaki bir tıklama telefonda uygulamayı açar; bir uygulama kendi penceresine çıkar ve masaüstüne kısayolu düşer",
               caps=("Telefonunuzun ekranı bilgisayarda", "Uygulamalar kendi pencerelerinde"), notes="Ruminote", chat="Sohbet",
               hi="Altıda görüşelim mi?", ok="Olur!"),
}
COLORS = (BLUE, ORANGE, GREEN, YELLOW, RED, LILAC)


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


def icon(x, y, s, color, sw):
    """An app icon: a coloured rounded square with a little white mark."""
    return (f'<rect x="{x:.1f}" y="{y:.1f}" width="{s:.1f}" height="{s:.1f}" rx="{s*0.28:.1f}" fill="{color}" stroke="{INK}" stroke-width="{sw}"/>'
            f'<circle cx="{x+s/2:.1f}" cy="{y+s/2:.1f}" r="{s*0.18:.1f}" fill="#fff" stroke="{INK}" stroke-width="{sw*0.6:.1f}"/>')


def grid(x0, y0, s, gx, gy, sw):
    """Six icons, two across, three down."""
    return "".join(icon(x0 + (i % 2) * gx, y0 + (i // 2) * gy, s, c, sw) for i, c in enumerate(COLORS))


def notes_app(x, y, w, h, head, title, size, sw):
    """A notes app: a yellow header with its name, then lines of writing."""
    lines = "".join(bar(x + w * 0.1, y + head + h * k, w * f, h * 0.045, "#fff" if j else BLUE, sw * 0.6)
                    for j, (k, f) in enumerate(((0.08, 0.6), (0.2, 0.8), (0.3, 0.7), (0.4, 0.78), (0.5, 0.5))))
    return f'''<g><rect x="{x}" y="{y}" width="{w}" height="{h}" fill="#fff"/>
  <rect x="{x}" y="{y}" width="{w}" height="{head}" fill="{YELLOW}" stroke="{INK}" stroke-width="{sw}"/>
  {text(x + w * 0.1, y + head * 0.68, title, size, True) if title else ""}{lines}</g>'''


def chat_app(x, y, w, h, head, title, size, sw, a="", b=""):
    """A chat app: a blue header, a bubble in, a bubble out."""
    bh = h * 0.16
    t1 = text(x + w * 0.12, y + head + h * 0.08 + bh * 0.64, a, size * 0.8) if a else ""
    t2 = text(x + w * 0.88, y + head + h * 0.32 + bh * 0.64, b, size * 0.8, anchor="end") if b else ""
    return f'''<g><rect x="{x}" y="{y}" width="{w}" height="{h}" fill="#fff"/>
  <rect x="{x}" y="{y}" width="{w}" height="{head}" fill="{BLUE}" stroke="{INK}" stroke-width="{sw}"/>
  {text(x + w * 0.1, y + head * 0.68, title, size, True) if title else ""}
  <rect x="{x + w*0.06:.1f}" y="{y + head + h*0.08:.1f}" width="{w*0.74:.1f}" height="{bh:.1f}" rx="{bh*0.4:.1f}" fill="{LILAC}" stroke="{INK}" stroke-width="{sw*0.7}"/>{t1}
  <rect x="{x + w*0.5:.1f}" y="{y + head + h*0.32:.1f}" width="{w*0.44:.1f}" height="{bh:.1f}" rx="{bh*0.4:.1f}" fill="{GREEN}" stroke="{INK}" stroke-width="{sw*0.7}"/>{t2}
  {bar(x + w*0.06, y + h - h*0.14, w*0.88, h*0.09, "#fff", sw*0.6)}</g>'''


# The phone's window on the computer, and its inside.
MX, MY, MW, MH = 396, 104, 52, 100
IN = (MX + 4, MY + 8, MW - 8, MH - 14)


def mirror(content):
    x, y, w, h = IN
    return f'''<rect x="{MX}" y="{MY}" width="{MW}" height="{MH}" rx="8" fill="#fff" stroke="{INK}" stroke-width="2.2"/>
  <rect x="{x}" y="{y}" width="{w}" height="{h}" rx="3" fill="{LILAC}" stroke="{INK}" stroke-width="1.4"/>
  <line x1="{MX+20}" y1="{MY+4.5}" x2="{MX+32}" y2="{MY+4.5}" stroke="{INK}" stroke-width="1.6" stroke-linecap="round"/>
  {content}'''


def make(lang, titled):
    t = T[lang]
    x, y, w, h = IN
    css = scenes(2, DUR) + "\n  " + "\n  ".join([
        kf("ptrA", 0, [(0.4, "transform: translate(0px, 0px);"), (1.6, "transform: translate(-88px, -40px);"), (4.0, "transform: translate(-88px, -40px);"), (4.6, "transform: translate(-40px, 10px);")]),
        kf("press", 0, [(1.75, "transform: scale(1);"), (1.85, "transform: scale(0.8);"), (2.0, "transform: scale(1);")]),
        kf("ring", 0, [(1.8, "opacity: 0; transform: scale(0.4);"), (1.9, "opacity: 1; transform: scale(0.6);"), (2.4, "opacity: 0; transform: scale(1.6);")]),
        kf("appM", 0, [(2.0, "opacity: 0; transform: scale(0.3);"), (2.3, "opacity: 1; transform: scale(1);")]),
        kf("appP", 0, [(2.3, "opacity: 0; transform: scale(0.3);"), (2.7, "opacity: 1; transform: scale(1);")]),
        kf("link", 0, [(1.9, "opacity: 0;"), (2.1, "opacity: 1;"), (2.6, "opacity: 0;")]),
        kf("ptrB", 1, [(0.3, "transform: translate(0px, 0px);"), (1.2, "transform: translate(-71px, -65px);"), (1.9, "transform: translate(-71px, -65px);"), (2.6, "transform: translate(-10px, 0px);")]),
        kf("pressB", 1, [(1.35, "transform: scale(1);"), (1.45, "transform: scale(0.8);"), (1.6, "transform: scale(1);")]),
        kf("grow", 1, [(1.5, "opacity: 0; transform: translate(-58px, 6px) scale(0.3);"), (1.6, "opacity: 1; transform: translate(-58px, 6px) scale(0.3);"), (2.2, "opacity: 1; transform: translate(0px, 0px) scale(1);")]),
        kf("leave", 1, [(1.6, "opacity: 1;"), (1.9, "opacity: 0;")]),
        kf("home", 1, [(1.7, "opacity: 0;"), (2.0, "opacity: 1;")]),
        kf("drop", 1, [(2.6, "opacity: 0; transform: translate(0px, -30px);"), (2.75, "opacity: 1; transform: translate(0px, -24px);"), (3.1, "opacity: 1; transform: translate(0px, 2px);"), (3.25, "opacity: 1; transform: translate(0px, 0px);")]),
    ]) + f'''
  .ptrA {{ animation: ptrA {DUR}s cubic-bezier(.45,0,.3,1) infinite; }}
  .press {{ animation: press {DUR}s linear infinite; transform-origin: 520px 190px; }}
  .ring {{ animation: ring {DUR}s ease-out infinite; transform-origin: {x + 32}px {y + 38}px; }}
  .appM {{ animation: appM {DUR}s ease-out infinite; transform-origin: {x + 32}px {y + 38}px; }}
  .appP {{ animation: appP {DUR}s ease-out infinite; transform-origin: 238px 311px; }}
  .link {{ animation: link {DUR}s linear infinite; }}
  .ptrB {{ animation: ptrB {DUR}s cubic-bezier(.45,0,.3,1) infinite; }}
  .pressB {{ animation: pressB {DUR}s linear infinite; transform-origin: 530px 176px; }}
  .grow {{ animation: grow {DUR}s cubic-bezier(.3,.7,.3,1) infinite; transform-origin: 462px 104px; }}
  .leave {{ animation: leave {DUR}s linear infinite; }}
  .home {{ animation: home {DUR}s linear infinite; }}
  .drop {{ animation: drop {DUR}s ease-in infinite; }}'''

    mgrid = grid(x + 5, y + 5, 14, 20, 26, 1.2)
    # Scene 1: the phone's screen on the computer; a click on the yellow icon opens Ruminote.
    s1 = f'''<g class="s0">
    {mirror(mgrid)}
    <circle class="ring" cx="{x + 32}" cy="{y + 38}" r="12" fill="none" stroke="{INK}" stroke-width="2"/>
    <g class="appM">{notes_app(x, y, w, h, 12, t["notes"], 6, 1.2)}</g>
    <rect x="{MX}" y="{MY}" width="{MW}" height="{MH}" rx="8" fill="none" stroke="{INK}" stroke-width="2.2"/>
    <g class="ptrA"><g class="press">{pointer(520, 190, 0.9)}</g></g>
  </g>'''
    # Scene 2: Chat on the phone's window; the pop-out button; Chat in its own window; a shortcut.
    pop = f'''<g><rect x="{MX + MW + 4}" y="{MY}" width="14" height="14" rx="3" fill="#fff" stroke="{INK}" stroke-width="1.6"/>
    <path d="M{MX+MW+8} {MY+10} L{MX+MW+14} {MY+4} M{MX+MW+10} {MY+4} L{MX+MW+14} {MY+4} L{MX+MW+14} {MY+8}" stroke="{INK}" stroke-width="1.5" fill="none" stroke-linecap="round" stroke-linejoin="round"/></g>'''
    s2 = f'''<g class="s1">
    {mirror(f'<g class="home">{mgrid}</g><g class="leave">{chat_app(x, y, w, h, 12, "", 6, 1.2)}</g>')}
    <rect x="{MX}" y="{MY}" width="{MW}" height="{MH}" rx="8" fill="none" stroke="{INK}" stroke-width="2.2"/>
    {pop}
    <g class="grow">{window(468, 104, 118, 84, t["chat"])}
      {chat_app(470, 119, 114, 67, 0, "", 7.5, 1.4, t["hi"], t["ok"])}</g>
    <g class="drop"><rect x="598" y="118" width="18" height="18" rx="5" fill="{BLUE}" stroke="{INK}" stroke-width="1.6"/><path d="M602 122 L612 122 Q613 122 613 123 L613 129 Q613 130 612 130 L606 130 L603 133 L603 130 Q602 130 602 129 Z" fill="#fff" stroke="{INK}" stroke-width="1.2" stroke-linejoin="round"/>{text(607, 146, t["chat"], 6.5, True, anchor="middle")}</g>
    <g class="ptrB"><g class="pressB">{pointer(530, 176, 0.9)}</g></g>
  </g>'''
    px, py, pw = PHONE_SCREEN[0], PHONE_SCREEN[1], PHONE_SCREEN[2]
    pgrid = grid(177, 250, 30, 46, 46, 2.2)
    phone_s1 = f'''<g class="s0">{pgrid}<g class="appP">{notes_app(px, py, pw, 200, 30, t["notes"], 12, 2.2)}</g></g>'''
    phone_s2 = f'<g class="s1">{pgrid}</g>'
    body = f'''{floor()}
{laptop(s1 + s2)}
<g class="s0"><g class="link">{waves(318, 236, 9)}</g></g>
{phone(phone_s1 + phone_s2)}'''
    return frame(t, body, css, DUR, titled, t["caps"])


write("screen", make)
