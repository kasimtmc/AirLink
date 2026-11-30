# "Notifications, battery, find my phone": a notification on the phone moves to the computer's
# corner and is answered there; then the phone's battery runs low and the computer says so, and
# "Find my phone" makes the phone ring.
# python3 scripts/anim/alerts.py
from common import *

DUR = 10.0
T = {
    "en": dict(title="Notifications, battery, find my phone", aria="A phone notification shows on the computer and is answered there; the computer warns when the phone's battery is low, and Find my phone makes it ring",
               caps=("Your phone's notifications, answered on the computer", "Low battery, and a phone that rings when you look for it"),
               who="Alex", msg="Lunch at 1?", reply="Reply", typed="Sure!", sent="Sent",
               low="Phone battery low", left="20% left", find="Find my phone", dev="Phone", pcts=("80%", "60%", "40%", "20%")),
    "tr": dict(title="Bildirimler, pil ve telefonu bul", aria="Telefon bildirimi bilgisayarda görünür ve oradan yanıtlanır; telefonun pili azalınca bilgisayar haber verir, Telefonu bul onu çaldırır",
               caps=("Telefonun bildirimleri, bilgisayardan yanıtlanır", "Pil azalınca haber, aranınca çalan telefon"),
               who="Alex", msg="Öğlen yemeğe?", reply="Yanıtla", typed="Olur!", sent="Gönderildi",
               low="Telefonun pili azaldı", left="%20 kaldı", find="Telefonu bul", dev="Telefon", pcts=("%80", "%60", "%40", "%20")),
}

FIND = 7.6          # "Find my phone" clicked (seconds of the loop)
RING = (7.9, 9.6)   # the phone rings


def chat_icon(s=1.0):
    return f'<g transform="scale({s})"><path d="M-8 -6 Q-8 -8 -6 -8 L6 -8 Q8 -8 8 -6 L8 3 Q8 5 6 5 L-2 5 L-6 9 L-5 5 L-6 5 Q-8 5 -8 3 Z" fill="{BLUE}" stroke="{INK}" stroke-width="1.8" stroke-linejoin="round"/></g>'


def battery(x, y, w, h, sw, fill_cls="", fill=GREEN):
    """A battery lying down, its level a bar that `fill_cls` can shrink (from its left edge)."""
    return f'''<g>
  <rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{h*0.22:.1f}" fill="#fff" stroke="{INK}" stroke-width="{sw}"/>
  <rect x="{x+w}" y="{y+h*0.3:.1f}" width="{h*0.18:.1f}" height="{h*0.4:.1f}" rx="1.5" fill="{INK}"/>
  <rect class="{fill_cls}" x="{x+sw*1.4:.1f}" y="{y+sw*1.4:.1f}" width="{w-sw*2.8:.1f}" height="{h-sw*2.8:.1f}" rx="{h*0.12:.1f}" fill="{fill}" style="transform-origin: {x+sw*1.4:.1f}px 0px"/>
</g>'''


def bell(s=1.0):
    return f'<g transform="scale({s})" stroke="{INK}" stroke-width="2" stroke-linejoin="round"><path d="M-9 6 Q-6 3 -6 -2 Q-6 -10 0 -10 Q6 -10 6 -2 Q6 3 9 6 Z" fill="{YELLOW}"/><path d="M-3 8 Q0 11 3 8" fill="none" stroke-linecap="round"/></g>'


def make(lang, titled):
    t = T[lang]
    P = lambda s: f"{100 * s / DUR:.3f}%"

    def vis(cls, a, b=DUR, f=0.25, dy=0, extra=""):
        end = (f"{P(b - f)} {{ opacity: 1; transform: translate(0px, 0px); }} {P(b)}, 100% {{ opacity: 0; transform: translate(0px, 0px); }}"
               if b < DUR else "100% { opacity: 1; transform: translate(0px, 0px); }")
        return (f"@keyframes {cls} {{ 0%, {P(a)} {{ opacity: 0; transform: translate(0px, {dy}px); }} {P(a + f)} {{ opacity: 1; transform: translate(0px, 0px); }} {end} }}\n"
                f"  .{cls} {{ animation: {cls} {DUR}s ease-out infinite; {extra}}}")

    frames = [f"0%, {P(RING[0])} {{ transform: translate(0px, 0px) rotate(0deg); }}"]
    s, k = RING[0] + 0.06, 0
    while s < RING[1] - 0.05:
        burst = (s - RING[0]) % 0.8 < 0.55
        a = (4 if k % 2 else -4) if burst else 0
        frames.append(f"{P(s)} {{ transform: translate({a * 0.6:.1f}px, 0px) rotate({a}deg); }}")
        s += 0.06; k += 1
    frames.append(f"{P(RING[1])}, 100% {{ transform: translate(0px, 0px) rotate(0deg); }}")
    rw = [f"0%, {P(RING[0])} {{ opacity: 0; transform: scale(0.8); }}"]
    s = RING[0]
    while s < RING[1] - 0.3:
        rw.append(f"{P(s + 0.05)} {{ opacity: 0; transform: scale(0.8); }} {P(s + 0.2)} {{ opacity: 1; transform: scale(1); }} {P(s + 0.75)} {{ opacity: 0; transform: scale(1.15); }}")
        s += 0.8
    rw.append("100% { opacity: 0; transform: scale(1.15); }")

    pc = "\n  ".join(vis(f"pc{i}", 5.0 + 0.4 * i if i else 0, 5.0 + 0.4 * (i + 1) if i < 3 else DUR, 0.02) for i in range(4))
    css = scenes(2, DUR) + "\n  " + "\n  ".join([
        vis("pNote", 0.4, 1.2, dy=-14),
        vis("toast1", 1.45, 4.75, dy=8),
        vis("replyBtn", 0, 2.25, 0.15),
        vis("field", 2.25, 3.3, 0.15),
        vis("sentRow", 3.35, DUR, 0.2),
        vis("lowToast", 6.7, DUR, dy=8),
        vis("bellIcon", RING[0], DUR, 0.2),
        pc,
    ]) + f'''
  @keyframes ghost {{ 0%, {P(1.0)} {{ opacity: 0; transform: translate(0px, 0px) scale(1); }} {P(1.05)} {{ opacity: 1; transform: translate(0px, 0px) scale(1); }}
                     {P(1.5)} {{ opacity: 1; transform: translate(332px, -114px) scale(0.75); }} {P(1.6)}, 100% {{ opacity: 0; transform: translate(332px, -114px) scale(0.75); }} }}
  @keyframes ptr1 {{ 0%, {P(1.4)} {{ transform: translate(430px, 200px) scale(1); }} {P(2.0)} {{ transform: translate(528px, 180px) scale(1); }}
                    {P(2.1)} {{ transform: translate(528px, 180px) scale(0.85); }} {P(2.2)} {{ transform: translate(528px, 180px) scale(1); }}
                    {P(2.9)} {{ transform: translate(528px, 180px) scale(1); }} {P(3.15)} {{ transform: translate(600px, 180px) scale(1); }}
                    {P(3.25)} {{ transform: translate(600px, 180px) scale(0.85); }} {P(3.35)}, 100% {{ transform: translate(600px, 180px) scale(1); }} }}
  @keyframes typing {{ 0%, {P(2.4)} {{ transform: scaleX(1); }} {P(2.9)}, 100% {{ transform: scaleX(0); }} }}
  @keyframes drain {{ 0%, {P(5.0)} {{ transform: scaleX(0.8); fill: {GREEN}; }} {P(5.75)} {{ transform: scaleX(0.45); fill: {GREEN}; }} {P(5.85)} {{ fill: {ORANGE}; }} {P(6.2)}, 100% {{ transform: scaleX(0.2); fill: {RED}; }} }}
  @keyframes ptr2 {{ 0%, {P(6.9)} {{ transform: translate(570px, 196px) scale(1); }} {P(FIND - 0.1)} {{ transform: translate(436px, 178px) scale(1); }}
                    {P(FIND)} {{ transform: translate(436px, 178px) scale(0.85); }} {P(FIND + 0.15)}, 100% {{ transform: translate(436px, 178px) scale(1); }} }}
  @keyframes findLit {{ 0%, {P(FIND - 0.05)} {{ fill: {BLUE}; }} {P(FIND)}, {P(RING[1])} {{ fill: {YELLOW}; }} {P(RING[1] + 0.2)}, 100% {{ fill: {BLUE}; }} }}
  @keyframes shake {{ {" ".join(frames)} }}
  @keyframes ringw {{ {" ".join(rw)} }}
  .ghost {{ animation: ghost {DUR}s cubic-bezier(.5,0,.4,1) infinite; transform-origin: 163px 250px; }}
  .ptr1 {{ animation: ptr1 {DUR}s cubic-bezier(.45,0,.3,1) infinite; }}
  .cover {{ animation: typing {DUR}s steps({len(t["typed"])}) infinite; transform-origin: {506 + text_width(t["typed"], 8) + 2:.1f}px 0px; }}
  .lvl {{ animation: drain {DUR}s linear infinite; }}
  .lvlS {{ animation: drain {DUR}s linear infinite; }}
  .ptr2 {{ animation: ptr2 {DUR}s cubic-bezier(.45,0,.3,1) infinite; }}
  .findBtn {{ animation: findLit {DUR}s linear infinite; }}
  .shake {{ animation: shake {DUR}s linear infinite; transform-origin: 215px 400px; }}
  .ringw {{ animation: ringw {DUR}s ease-out infinite; transform-origin: 215px 214px; }}'''

    # Scene 1 on the computer: the notification in the screen's corner, its Reply, the answer typed and sent.
    tx, ty, tw_, th = 486, 132, 132, 64
    s1 = f'''<g class="s0">
    {bar(392, 112, 70, 7, "#fff", 1.2)}{bar(392, 124, 50, 7, "#fff", 1.2)}
    <g class="toast1">
      <rect x="{tx}" y="{ty}" width="{tw_}" height="{th}" rx="8" fill="#fff" stroke="{INK}" stroke-width="2.2"/>
      <g transform="translate({tx + 14} {ty + 15})">{chat_icon(0.8)}</g>
      {text(tx + 27, ty + 14, t["who"], 9, True)}{text(tx + 27, ty + 26, t["msg"], 8, color=SOFT)}
      <g class="replyBtn"><rect x="{tx + 10}" y="{ty + 38}" width="{text_width(t["reply"], 8, True) + 20:.1f}" height="17" rx="8.5" fill="{BLUE}" stroke="{INK}" stroke-width="1.5"/>{text(tx + 20, ty + 50, t["reply"], 8, True)}</g>
      <g class="field"><rect x="{tx + 10}" y="{ty + 38}" width="92" height="17" rx="8.5" fill="#fff" stroke="{INK}" stroke-width="1.5"/>
        {text(tx + 20, ty + 50, t["typed"], 8)}<rect class="cover" x="{tx + 18}" y="{ty + 41}" width="{text_width(t["typed"], 8) + 4:.1f}" height="11" fill="#fff"/>
        <circle cx="{tx + 114}" cy="{ty + 46.5}" r="7.5" fill="{BLUE}" stroke="{INK}" stroke-width="1.4"/><path d="M{tx + 111} {ty + 46.5} L{tx + 117} {ty + 46.5} M{tx + 114.5} {ty + 43.5} L{tx + 117} {ty + 46.5} L{tx + 114.5} {ty + 49.5}" stroke="{INK}" stroke-width="1.4" fill="none" stroke-linecap="round" stroke-linejoin="round"/></g>
      <g class="sentRow">{check(tx + 18, ty + 46.5, 6.5)}{text(tx + 29, ty + 50, t["sent"], 8, True, color=SOFT)}</g>
    </g>
    <g class="ptr1">{pointer(0, 0, 0.8)}</g>
  </g>'''
    # Scene 2 on the computer: the phone's panel with its battery and Find my phone; the warning.
    fw = text_width(t["find"], 8, True) + 34
    lw = max(text_width(t["low"], 8.5, True), text_width(t["left"], 8)) + 34
    s2 = f'''<g class="s1">
    <rect x="390" y="108" width="{fw + 16:.1f}" height="92" rx="8" fill="#fff" stroke="{INK}" stroke-width="2.2"/>
    <rect x="400" y="118" width="9" height="15" rx="2" fill="#fff" stroke="{INK}" stroke-width="1.5"/>{text(415, 129, t["dev"], 8.5, True)}
    {battery(400, 142, 30, 13, 1.6, "lvlS")}{"".join(f'<g class="pc{i}">{text(436, 152.5, p, 8, True, color=SOFT)}</g>' for i, p in enumerate(t["pcts"]))}
    <rect class="findBtn" x="398" y="168" width="{fw:.1f}" height="20" rx="10" fill="{BLUE}" stroke="{INK}" stroke-width="1.6"/>
    <g transform="translate(411 178)">{bell(0.55)}</g>{text(422, 181.5, t["find"], 8, True)}
    <g class="lowToast">
      <rect x="{618 - lw:.1f}" y="112" width="{lw:.1f}" height="38" rx="8" fill="#fff" stroke="{INK}" stroke-width="2.2"/>
      {battery(618 - lw + 8, 125, 16, 10, 1.3, "", RED)}
      {text(618 - lw + 30, 127, t["low"], 8.5, True)}{text(618 - lw + 30, 140, t["left"], 8, color=SOFT)}
    </g>
    <g class="ptr2">{pointer(0, 0, 0.8)}</g>
  </g>'''

    # The phone: scene 1, the notification coming down (then off to the computer); scene 2, its battery.
    note = lambda cls: f'''<g class="{cls}">
      <rect x="163" y="250" width="104" height="34" rx="7" fill="#fff" stroke="{INK}" stroke-width="2"/>
      <g transform="translate(176 266)">{chat_icon(0.85)}</g>
      {text(188, 263, t["who"], 7.6, True)}{text(188, 276, t["msg"], 6.8, color=SOFT)}
    </g>'''
    p1 = f'''<g class="s0">{bar(170, 300, 90, 10, BLUE)}{bar(170, 318, 60, 10, "#fff")}{bar(170, 336, 76, 10, "#fff")}{note("pNote")}</g>'''
    p2 = f'''<g class="s1">
    {battery(183, 262, 58, 26, 2.4, "lvl")}
    {"".join(f'<g class="pc{i}">{text(215, 310, p, 13, True, anchor="middle")}</g>' for i, p in enumerate(t["pcts"]))}
    <g class="bellIcon"><g transform="translate(215 362)">{bell(1.6)}</g></g>
  </g>'''
    sound = f'''<g class="s1"><g class="ringw" stroke="{INK}" stroke-width="2.6" stroke-linecap="round" fill="none">
    {waves(215, 202, 9)}
    <path d="M128 250 L114 244 M126 268 L110 268 M128 286 L114 292"/><path d="M302 250 L316 244 M304 268 L320 268 M302 286 L316 292"/>
  </g></g>'''
    body = f'''{floor()}
{laptop(s1 + s2)}
{sound}
<g class="shake">{phone(p1 + p2)}</g>
<g class="s0"><g class="ghost">{note("")}</g></g>'''
    return frame(t, body, css, DUR, titled, t["caps"])


write("alerts", make)
