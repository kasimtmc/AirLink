# "Shared clipboard": text copied on the phone is pasted on the computer with Ctrl+V; then the
# clipboard history on the computer, where a copied password asks before it goes.
# python3 scripts/anim/clipboard.py
from common import *

DUR = 10.0
T = {
    "en": dict(title="Shared clipboard", aria="Text copied on the phone is pasted on the computer with Ctrl+V; in the clipboard history a copied password asks before it is sent",
               caps=("Copy on the phone, paste on the computer", "Clipboard history; passwords ask first"),
               l1="The new address:", sel="12 Linden Street", l3="See you there!", copy="Copy", notes="Ruminote",
               hist="Clipboard history", ask="Send?", yes="Yes", no="No", older="Hello from the train", got="From your computer"),
    "tr": dict(title="Ortak pano", aria="Telefonda kopyalanan metin bilgisayarda Ctrl+V ile yapıştırılır; pano geçmişinde kopyalanan parola gönderilmeden önce sorulur",
               caps=("Telefonda kopyalayın, bilgisayarda yapıştırın", "Pano geçmişi; parolalar önce sorulur"),
               l1="Yeni adres:", sel="Ihlamur Sok. No 12", l3="Orada görüşürüz!", copy="Kopyala", notes="Ruminote",
               hist="Pano geçmişi", ask="Gönderilsin mi?", yes="Evet", no="Hayır", older="Trenden selamlar", got="Bilgisayarınızdan"),
}
DOTS = "••••••••"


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


def clipboard(cx, cy, s=1.0):
    """A clipboard with a sheet's lines, centred at cx, cy, about 22 by 28 at s=1."""
    return f'''<g transform="translate({cx} {cy}) scale({s})">
  <rect x="-11" y="-13" width="22" height="28" rx="4" fill="{BLUE}" stroke="{INK}" stroke-width="2.2"/>
  <rect x="-7" y="-8" width="14" height="19" rx="1.5" fill="#fff" stroke="{INK}" stroke-width="1.4"/>
  <rect x="-5" y="-16" width="10" height="7" rx="2" fill="{LILAC}" stroke="{INK}" stroke-width="1.8"/>
  <path d="M-4 -2 L4 -2 M-4 2 L4 2 M-4 6 L1 6" stroke="{GUIDE}" stroke-width="1.6" stroke-linecap="round"/>
</g>'''


def lock(x, y, s=1.0):
    """A small padlock whose body's top left is at x, y."""
    return f'''<g transform="translate({x} {y}) scale({s})">
  <path d="M2 0 L2 -3 Q2 -7 5 -7 Q8 -7 8 -3 L8 0" fill="none" stroke="{INK}" stroke-width="1.5"/>
  <rect x="0" y="0" width="10" height="8" rx="1.5" fill="{YELLOW}" stroke="{INK}" stroke-width="1.4"/>
</g>'''


def keycap(x, w, s):
    return f'<rect x="{x}" y="0" width="{w}" height="18" rx="4" fill="#fff" stroke="{INK}" stroke-width="1.8"/>{text(x + w / 2, 12.5, s, 8, True, anchor="middle")}'


def make(lang, titled):
    t = T[lang]
    sw = text_width(t["sel"], 9.5)
    cw = text_width(t["copy"], 9, True) + 16
    css = scenes(2, DUR) + "\n  " + "\n  ".join([
        # Scene 1
        kf("selA", 0, [(0.3, "opacity: 0;"), (0.6, "opacity: 1;")]),
        kf("bubble", 0, [(0.6, "opacity: 0; transform: translate(0px, 4px);"), (0.85, "opacity: 1; transform: translate(0px, 0px);"), (1.6, "opacity: 1;"), (1.8, "opacity: 0;")]),
        kf("tap", 0, [(0.7, "opacity: 0; transform: translate(40px, 60px);"), (1.1, "opacity: 1; transform: translate(0px, 0px);"), (1.2, "opacity: 1; transform: translate(0px, 2px);"), (1.3, "opacity: 1; transform: translate(0px, 0px);"), (1.6, "opacity: 0; transform: translate(40px, 60px);")]),
        kf("fly", 0, [(1.5, "opacity: 0; transform: translate(0px, 0px) scale(1.3);"), (1.6, "opacity: 1; transform: translate(0px, 0px) scale(1.3);"),
                      (2.6, "opacity: 1; transform: translate(282px, -134px) scale(0.8);"), (2.8, "opacity: 0; transform: translate(282px, -134px) scale(0.8);")]),
        kf("keysA", 0, [(2.7, "opacity: 0; transform: translate(0px, 6px);"), (3.0, "opacity: 1; transform: translate(0px, 0px);"), (4.0, "opacity: 1;"), (4.3, "opacity: 0;")]),
        kf("keyVA", 0, [(3.2, "transform: translate(0px, 0px);"), (3.3, "transform: translate(0px, 3px);"), (3.5, "transform: translate(0px, 0px);")]),
        kf("paste", 0, [(3.3, "opacity: 0; transform: translate(-6px, 0px);"), (3.55, "opacity: 1; transform: translate(0px, 0px);")]),
        kf("pasteLit", 0, [(3.3, "opacity: 0;"), (3.4, "opacity: 1;"), (4.3, "opacity: 0;")]),
        kf("caret", 0, [(3.3, "transform: translate(0px, 0px);"), (3.55, f"transform: translate({text_width(t['sel'], 8):.1f}px, 0px);")]),
        # Scene 2
        kf("hist", 1, [(0.2, "opacity: 0; transform: translate(0px, 8px);"), (0.5, "opacity: 1; transform: translate(0px, 0px);")]),
        kf("newRow", 1, [(0.9, "opacity: 0; transform: translate(0px, -6px);"), (1.2, "opacity: 1; transform: translate(0px, 0px);")]),
        kf("askRow", 1, [(1.5, "opacity: 0;"), (1.8, "opacity: 1;"), (3.1, "opacity: 1;"), (3.3, "opacity: 0;")]),
        kf("ptrB", 1, [(1.8, "transform: translate(0px, 0px);"), (2.7, "transform: translate(-62px, -40px);"), (3.6, "transform: translate(-62px, -40px);"), (4.3, "transform: translate(-10px, 0px);")]),
        kf("pressB", 1, [(2.8, "transform: scale(1);"), (2.9, "transform: scale(0.8);"), (3.05, "transform: scale(1);")]),
        kf("yesLit", 1, [(2.85, f"fill: #fff;"), (2.95, f"fill: {GREEN};")]),
        kf("sent", 1, [(3.2, "opacity: 0; transform: scale(0.4);"), (3.45, "opacity: 1; transform: scale(1);")]),
        kf("flyB", 1, [(3.3, "opacity: 0; transform: translate(0px, 0px) scale(0.8);"), (3.4, "opacity: 1; transform: translate(0px, 0px) scale(0.8);"),
                       (4.1, "opacity: 1; transform: translate(-280px, 132px) scale(1.2);"), (4.25, "opacity: 0; transform: translate(-280px, 132px) scale(1.2);")]),
        kf("noteB", 1, [(4.1, "opacity: 0; transform: translate(0px, -12px);"), (4.35, "opacity: 1; transform: translate(0px, 0px);")]),
    ]) + f'''
  .selA {{ animation: selA {DUR}s linear infinite; }}
  .bubble {{ animation: bubble {DUR}s ease-out infinite; }}
  .tap {{ animation: tap {DUR}s cubic-bezier(.4,0,.3,1) infinite; }}
  .fly {{ animation: fly {DUR}s cubic-bezier(.4,0,.3,1) infinite; transform-origin: 215px 300px; }}
  .keysA {{ animation: keysA {DUR}s ease-out infinite; }}
  .keyVA {{ animation: keyVA {DUR}s linear infinite; }}
  .paste {{ animation: paste {DUR}s ease-out infinite; }}
  .pasteLit {{ animation: pasteLit {DUR}s linear infinite; }}
  .caret {{ animation: caret {DUR}s ease-out infinite; }}
  .hist {{ animation: hist {DUR}s ease-out infinite; }}
  .newRow {{ animation: newRow {DUR}s ease-out infinite; }}
  .askRow {{ animation: askRow {DUR}s linear infinite; }}
  .ptrB {{ animation: ptrB {DUR}s cubic-bezier(.45,0,.3,1) infinite; }}
  .pressB {{ animation: pressB {DUR}s linear infinite; transform-origin: 600px 188px; }}
  .yesLit {{ animation: yesLit {DUR}s linear infinite; }}
  .sent {{ animation: sent {DUR}s ease-out infinite; transform-origin: 580px 128px; }}
  .flyB {{ animation: flyB {DUR}s cubic-bezier(.4,0,.3,1) infinite; transform-origin: 495px 128px; }}
  .noteB {{ animation: noteB {DUR}s ease-out infinite; }}'''

    # Scene 1 on the computer: a notes window, where the copied text lands; Ctrl+V beside it.
    ty = 160
    s1 = f'''<g class="s0">
    {window(388, 106, 148, 88, t["notes"])}
    {bar(398, 130, 100, 6, LILAC, 1)}{bar(398, 142, 78, 6, LILAC, 1)}
    <rect class="pasteLit" x="396" y="{ty-9}" width="{text_width(t['sel'], 8) + 6:.1f}" height="12" rx="3" fill="{BLUE}"/>
    <g class="paste">{text(399, ty, t["sel"], 8, True)}</g>
    <g class="caret"><line x1="399" y1="{ty-8}" x2="399" y2="{ty+2}" stroke="{INK}" stroke-width="1.4"/></g>
    <g class="keysA"><g transform="translate(546 150)">{keycap(0, 30, "Ctrl")}{text(35, 13, "+", 10, True)}<g class="keyVA">{keycap(44, 20, "V")}</g></g></g>
  </g>'''
    # Scene 2 on the computer: the clipboard history; the password row, the question, Yes.
    rx, rw = 410, 180
    yw = text_width(t["yes"], 7.5, True) + 12
    nw = text_width(t["no"], 7.5, True) + 12
    bx = rx + rw - 6 - nw - 4 - yw
    s2 = f'''<g class="s1"><g class="hist">
    {window(402, 104, 196, 104, t["hist"])}
    <g class="newRow">
      <rect x="{rx}" y="123" width="{rw}" height="18" rx="4" fill="{LILAC}" stroke="{INK}" stroke-width="1.4"/>
      {lock(rx + 7, 129, 0.9)}
      {text(rx + 22, 136, DOTS, 9, True)}
      <g class="sent">{check(580, 132, 6)}</g>
    </g>
    <g class="askRow">
      <path d="M{rx+14} 141 L{rx+14} 151" stroke="{GUIDE}" stroke-width="1.4"/>
      {text(rx + 20, 155, t["ask"], 7.5, True)}
      <rect class="yesLit" x="{bx:.1f}" y="145" width="{yw:.1f}" height="14" rx="7" fill="#fff" stroke="{INK}" stroke-width="1.4"/>
      {text(bx + yw / 2, 155, t["yes"], 7.5, True, anchor="middle")}
      <rect x="{bx + yw + 4:.1f}" y="145" width="{nw:.1f}" height="14" rx="7" fill="#fff" stroke="{INK}" stroke-width="1.4"/>
      {text(bx + yw + 4 + nw / 2, 155, t["no"], 7.5, True, anchor="middle")}
    </g>
    <rect x="{rx}" y="164" width="{rw}" height="16" rx="4" fill="#fff" stroke="{INK}" stroke-width="1.2"/>
    {text(rx + 8, 175, t["sel"], 7.5)}
    <rect x="{rx}" y="184" width="{rw}" height="16" rx="4" fill="#fff" stroke="{INK}" stroke-width="1.2"/>
    {text(rx + 8, 195, t["older"], 7.5)}
    <g class="flyB">{clipboard(495, 128, 0.7)}</g>
  </g>
    <g class="ptrB"><g class="pressB">{pointer(600, 188, 0.9)}</g></g>
  </g>'''
    # The pointer lands on Yes: its tip at (bx + yw/2, 152).
    css = css.replace("translate(-62px, -40px)", f"translate({bx + yw * 0.35 - 600:.1f}px, -32px)")

    # On the phone: a message whose middle line is selected, with Copy over it.
    lx, ly = 170, 306
    phone1 = f'''<g class="s0">
    <rect x="158" y="232" width="114" height="26" fill="{BLUE}" stroke="{INK}" stroke-width="2"/>
    {text(168, 249, t["l1"], 9.5, True)}
    <rect x="164" y="{ly - 16}" width="102" height="46" rx="10" fill="#fff" stroke="{INK}" stroke-width="2"/>
    <rect class="selA" x="{lx - 2}" y="{ly - 8}" width="{sw + 4:.1f}" height="15" rx="2" fill="{DEEP}"/>
    {text(lx, ly + 3, t["sel"], 9.5, True)}
    {text(lx, ly + 21, t["l3"], 9.5)}
    <g class="bubble">
      <rect x="{lx + sw/2 - cw/2:.1f}" y="{ly - 42}" width="{cw:.1f}" height="20" rx="6" fill="{INK}"/>
      <path d="M{lx + sw/2 - 5:.1f} {ly - 23} L{lx + sw/2:.1f} {ly - 17} L{lx + sw/2 + 5:.1f} {ly - 23} Z" fill="{INK}"/>
      {text(lx + sw/2, ly - 28.5, t["copy"], 9, True, color="#fff", anchor="middle")}
    </g>
    {bar(168, 350, 70, 10, "#fff")}{bar(168, 368, 52, 10, "#fff")}
  </g>'''
    phone2 = f'''<g class="s1">
    {bar(170, 300, 90, 10, BLUE)}{bar(170, 318, 60, 10, "#fff")}{bar(170, 336, 76, 10, "#fff")}
    <g class="noteB">
      <rect x="163" y="250" width="104" height="34" rx="7" fill="#fff" stroke="{INK}" stroke-width="2"/>
      {clipboard(176, 267, 0.5)}
      {text(187, 264, t["got"], 7.6, True)}
      {text(187, 277, DOTS, 8, True, color=SOFT)}
    </g>
  </g>'''
    tapx = lx + sw / 2
    body = f'''{floor()}
{laptop(s1 + s2)}
{phone(phone1 + phone2)}
<g class="s0"><g class="tap">{finger(tapx + cw * 0.5 - 6, ly - 25, 0.5)}</g></g>
<g class="s0"><g class="fly">{clipboard(215, 300)}</g></g>'''
    return frame(t, body, css, DUR, titled, t["caps"])


write("clipboard", make)
