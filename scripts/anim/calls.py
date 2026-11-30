# "Calls": the phone rings and a call card pops up on the computer, where Answer is clicked; then
# the call goes on through the computer's speaker and microphone, with a compact call view.
# python3 scripts/anim/calls.py
from common import *

DUR = 10.0
T = {
    "en": dict(title="Calls", aria="The phone rings and the call is answered on the computer; the conversation goes through the computer's speaker and microphone",
               caps=("Answer on the computer", "Talk through its speaker and mic"),
               who="Deniz", incoming="Incoming call", answer="Answer", decline="Decline"),
    "tr": dict(title="Aramalar", aria="Telefon çalar ve arama bilgisayardan yanıtlanır; konuşma bilgisayarın hoparlörü ve mikrofonundan sürer",
               caps=("Bilgisayardan yanıtlayın", "Hoparlörü ve mikrofonuyla konuşun"),
               who="Deniz", incoming="Gelen arama", answer="Yanıtla", decline="Reddet"),
}

RING = (0.4, 3.0)    # the phone rings (seconds of the loop)
ANSWER = 3.0         # Answer clicked
CALL = 3.4           # in the call from here


def handset(s=1.0, rot=0, color=INK):
    """A telephone handset centred at 0,0, about 14 wide at s=1."""
    return f'<path transform="rotate({rot}) scale({s})" d="M-7 1 Q-7 -4 0 -4 Q7 -4 7 1 L7 3 L3.5 3 L3.5 0 Q0 -1 -3.5 0 L-3.5 3 L-7 3 Z" fill="{color}" stroke="{color}" stroke-width="1" stroke-linejoin="round"/>'


def mic(s=1.0):
    return f'<g transform="scale({s})" stroke="{INK}" stroke-width="1.6" fill="none" stroke-linecap="round"><rect x="-2.5" y="-6" width="5" height="8" rx="2.5" fill="#fff"/><path d="M-4.5 -0.5 Q-4.5 4 0 4 Q4.5 4 4.5 -0.5 M0 4 L0 6.5"/></g>'


def speaker(s=1.0):
    return f'<g transform="scale({s})" stroke="{INK}" stroke-width="1.5" fill="none" stroke-linecap="round" stroke-linejoin="round"><path d="M-6 -2 L-3.5 -2 L0 -5 L0 5 L-3.5 2 L-6 2 Z" fill="#fff"/><path d="M2.5 -2.5 Q4.5 0 2.5 2.5 M4.5 -4.5 Q8 0 4.5 4.5"/></g>'


def round_btn(cx, cy, r, fill, icon):
    return f'<g><circle cx="{cx}" cy="{cy}" r="{r}" fill="{fill}" stroke="{INK}" stroke-width="1.8"/><g transform="translate({cx} {cy})">{icon}</g></g>'


def eq(x, y, n, gap, w, h, prefix):
    """Sound bars, each bouncing on its own (class eqN), bottom at y."""
    return "".join(f'<rect class="{prefix} eq{i % 5}" x="{x + i * gap:.1f}" y="{y - h:.1f}" width="{w}" height="{h}" rx="{w/2}" fill="{DEEP}" stroke="{INK}" stroke-width="1.2" style="transform-origin: {x + i * gap + w/2:.1f}px {y:.1f}px"/>' for i in range(n))


def make(lang, titled):
    t = T[lang]
    P = lambda s: f"{100 * s / DUR:.3f}%"

    def vis(cls, a, b=DUR, f=0.25, extra=""):
        end = f"{P(b - f)} {{ opacity: 1; }} {P(b)}, 100% {{ opacity: 0; }}" if b < DUR else "100% { opacity: 1; }"
        return f"@keyframes {cls} {{ 0%, {P(a)} {{ opacity: 0; }} {P(a + f)} {{ opacity: 1; }} {end} }}\n  .{cls} {{ animation: {cls} {DUR}s linear infinite; {extra}}}"

    # The phone's wiggle while it rings: bursts of shakes, a short rest between.
    wig = ["0%", P(RING[0])]
    frames = [f"0%, {P(RING[0])} {{ transform: rotate(0deg); }}"]
    s, k = RING[0] + 0.07, 0
    while s < RING[1] - 0.05:
        burst = (s - RING[0]) % 1.0 < 0.6
        frames.append(f"{P(s)} {{ transform: rotate({(3 if k % 2 else -3) if burst else 0}deg); }}")
        s += 0.07; k += 1
    frames.append(f"{P(RING[1])}, 100% {{ transform: rotate(0deg); }}")
    ringwaves = [f"0%, {P(RING[0])} {{ opacity: 0; transform: scale(0.8); }}"]
    s = RING[0]
    while s < RING[1] - 0.3:
        ringwaves.append(f"{P(s + 0.05)} {{ opacity: 0; transform: scale(0.8); }} {P(s + 0.25)} {{ opacity: 1; transform: scale(1); }} {P(s + 0.9)} {{ opacity: 0; transform: scale(1.15); }}")
        s += 1.0
    ringwaves.append("100% { opacity: 0; transform: scale(1.15); }")

    timer = "\n  ".join(vis(f"tm{i}", CALL + i, CALL + i + 1 if i < 5 else DUR, 0.02) for i in range(6))
    css = scenes(2, DUR) + f'''
  @keyframes wiggle {{ {" ".join(frames)} }}
  @keyframes ringw {{ {" ".join(ringwaves)} }}
  @keyframes card {{ 0%, {P(0.5)} {{ opacity: 0; transform: scale(0.7); }} {P(0.75)} {{ opacity: 1; transform: scale(1.04); }} {P(0.9)}, {P(ANSWER + 0.25)} {{ opacity: 1; transform: scale(1); }} {P(ANSWER + 0.45)}, 100% {{ opacity: 0; transform: scale(0.9); }} }}
  @keyframes ptr {{ 0%, {P(1.5)} {{ transform: translate(410px, 215px) scale(1); }} {P(2.7)} {{ transform: translate(470px, 172px) scale(1); }}
                   {P(ANSWER - 0.1)} {{ transform: translate(470px, 172px) scale(1); }} {P(ANSWER)} {{ transform: translate(470px, 172px) scale(0.85); }} {P(ANSWER + 0.15)}, 100% {{ transform: translate(470px, 172px) scale(1); }} }}
  @keyframes press {{ 0%, {P(ANSWER - 0.05)} {{ fill: {GREEN}; }} {P(ANSWER)}, {P(ANSWER + 0.3)} {{ fill: #fff; }} {P(ANSWER + 0.35)}, 100% {{ fill: {GREEN}; }} }}
  @keyframes bounce {{ 0% {{ transform: scaleY(0.3); }} 100% {{ transform: scaleY(1); }} }}
  @keyframes flowUp {{ 0% {{ stroke-dashoffset: 20; }} 100% {{ stroke-dashoffset: 0; }} }}
  @keyframes flowDown {{ 0% {{ stroke-dashoffset: 0; }} 100% {{ stroke-dashoffset: 20; }} }}
  .phoneRing {{ animation: wiggle {DUR}s linear infinite; transform-origin: 215px 330px; }}
  .ringw {{ animation: ringw {DUR}s ease-out infinite; transform-origin: 215px 214px; }}
  .card {{ animation: card {DUR}s ease-out infinite; transform-origin: 512px 153px; }}
  .ptr {{ animation: ptr {DUR}s cubic-bezier(.45,0,.3,1) infinite; }}
  .ansBtn {{ animation: press {DUR}s linear infinite; }}
  {vis("ringScr", 0, CALL)}
  {vis("inCall", CALL, DUR - 0.05)}
  {timer}
  .eq0 {{ animation: bounce 0.5s ease-in-out infinite alternate; }}
  .eq1 {{ animation: bounce 0.5s ease-in-out -0.2s infinite alternate; }}
  .eq2 {{ animation: bounce 0.5s ease-in-out -0.35s infinite alternate; }}
  .eq3 {{ animation: bounce 0.5s ease-in-out -0.1s infinite alternate; }}
  .eq4 {{ animation: bounce 0.5s ease-in-out -0.42s infinite alternate; }}
  .flowUp {{ animation: flowUp 0.5s linear infinite; }}
  .flowDown {{ animation: flowDown 0.5s linear infinite; }}'''

    times = "".join(f'<g class="tm{i}">{{}}</g>' for i in range(6))
    clock = lambda x, y, size, anchor="start": "".join(f'<g class="tm{i}">{text(x, y, f"00:0{i + 1}", size, color=SOFT, anchor=anchor)}</g>' for i in range(6))

    # On the computer: the incoming call card (scene 1), then the compact call view.
    bw = 70
    card = f'''<g class="card">
    <rect x="428" y="108" width="168" height="90" rx="8" fill="#fff" stroke="{INK}" stroke-width="2.4"/>
    <circle cx="452" cy="133" r="12" fill="{LILAC}" stroke="{INK}" stroke-width="1.8"/>
    {text(472, 131, t["who"], 11, True)}{text(472, 145, t["incoming"], 8, color=SOFT)}
    <rect class="ansBtn" x="437" y="161" width="{bw}" height="24" rx="12" fill="{GREEN}" stroke="{INK}" stroke-width="1.8"/>
    <g transform="translate(450 173)">{handset(0.8, -25)}</g>{text(460, 176.5, t["answer"], 8.5, True)}
    <rect x="517" y="161" width="{bw}" height="24" rx="12" fill="{RED}" stroke="{INK}" stroke-width="1.8"/>
    <g transform="translate(530 173)">{handset(0.8, 155)}</g>{text(540, 176.5, t["decline"], 8.5, True)}
    <g class="ptr">{pointer(0, 0, 0.8)}</g>
  </g>'''
    view = f'''<g class="inCall">
    <rect x="446" y="110" width="132" height="86" rx="8" fill="#fff" stroke="{INK}" stroke-width="2.4"/>
    <circle cx="466" cy="131" r="10" fill="{LILAC}" stroke="{INK}" stroke-width="1.8"/>
    {text(482, 130, t["who"], 10, True)}{clock(482, 142, 8)}
    {eq(462, 164, 9, 11, 5, 14, "")}
    {round_btn(482, 181, 9, LILAC, mic(0.9))}{round_btn(512, 181, 9, LILAC, speaker(0.9))}{round_btn(542, 181, 9, RED, handset(0.8, 155))}
  </g>'''
    screen = card + view

    # On the phone: ringing, then in the call.
    ring_scr = f'''<g class="ringScr">
    <circle cx="215" cy="282" r="18" fill="#fff" stroke="{INK}" stroke-width="2.2"/>
    {text(215, 318, t["who"], 12, True, anchor="middle")}{text(215, 332, t["incoming"], 8.5, color=SOFT, anchor="middle")}
    {round_btn(186, 382, 13, GREEN, handset(1, -25))}{round_btn(244, 382, 13, RED, handset(1, 155))}
  </g>'''
    call_scr = f'''<g class="inCall">
    <circle cx="215" cy="276" r="16" fill="#fff" stroke="{INK}" stroke-width="2.2"/>
    {text(215, 310, t["who"], 12, True, anchor="middle")}{clock(215, 324, 9, "middle")}
    {eq(181, 356, 7, 11, 5, 16, "")}
    {round_btn(185, 390, 11, "#fff", mic(1))}{round_btn(215, 390, 11, "#fff", speaker(1))}{round_btn(245, 390, 11, RED, handset(0.9, 155))}
  </g>'''
    flow = f'''<g class="s1" fill="none" stroke-linecap="round">
    <path class="flowUp" d="M292 226 Q330 190 368 178" stroke="{INK}" stroke-width="3" stroke-dasharray="3 7"/>
    <path class="flowDown" d="M296 244 Q336 214 368 204" stroke="{SOFT}" stroke-width="3" stroke-dasharray="3 7"/>
  </g>'''
    body = f'''{floor()}
{laptop(screen)}
{flow}
<g class="ringw">{waves(215, 204, 9)}</g>
<g class="phoneRing">{phone(ring_scr + call_scr)}</g>'''
    return frame(t, body, css, DUR, titled, t["caps"])


write("calls", make)
