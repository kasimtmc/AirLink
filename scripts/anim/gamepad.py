# "Gamepad": the phone held sideways as a DualSense; its left stick steers the car in the game on
# the computer and ✕ buzzes in the hands; then the game sets the light bar (the touchpad's frame),
# the microphone listens, and the painting of the game shows faintly behind the controls.
# python3 scripts/anim/gamepad.py
from common import *

DUR = 10.0
LIGHT_BLUE = "#7fb4f0"  # the light bar's blue, stronger than the sketch's shading
T = {
    "en": dict(title="Gamepad", aria="The phone held sideways is a game controller: its stick steers the car on the computer, a button buzzes in the hands, and the game colours its light bar",
               caps=("The stick steers, ✕ buzzes in your hands", "The game sets the light bar; the mic listens")),
    "tr": dict(title="Oyun kumandası", aria="Yan tutulan telefon bir oyun kumandasıdır: çubuğu bilgisayardaki arabayı yönlendirir, düğme ellerde titreşir, oyun ışık çubuğunu renklendirir",
               caps=("Çubuk yönlendirir, ✕ elinizde titreşir", "Işık çubuğunun rengini oyun seçer; mikrofon dinler")),
}

# The phone, sideways, in front: its body and its screen.
BX, BY, BW, BH = 44, 232, 392, 176
SX, SY, SW, SH = 70, 246, 340, 148
LS, RS = (178, 356), (302, 356)   # the sticks
FACE = (360, 300)                 # the face buttons' centre
MIC = (240, 372)
PAD = (186, 258, 108, 58)         # the touchpad: x, y, w, h
CROSS = (FACE[0], FACE[1] + 22)


def stick(cx, cy, cls=""):
    return f'''<circle cx="{cx}" cy="{cy}" r="24" fill="{LILAC}" stroke="{INK}" stroke-width="2.4"/>
  <g class="{cls}"><circle cx="{cx}" cy="{cy}" r="15" fill="#fff" stroke="{INK}" stroke-width="2.6"/><circle cx="{cx}" cy="{cy}" r="9" fill="none" stroke="{GUIDE}" stroke-width="2"/></g>'''


def face_buttons():
    cx, cy = FACE
    d = 22
    tri = f'<path d="M{cx-5} {cy-d+4} L{cx} {cy-d-5} L{cx+5} {cy-d+4} Z" fill="none" stroke="{INK}" stroke-width="2" stroke-linejoin="round"/>'
    circ = f'<circle cx="{cx+d}" cy="{cy}" r="5" fill="none" stroke="{INK}" stroke-width="2"/>'
    x = f'<path d="M{cx-4.5} {cy+d-4.5} L{cx+4.5} {cy+d+4.5} M{cx+4.5} {cy+d-4.5} L{cx-4.5} {cy+d+4.5}" stroke="{INK}" stroke-width="2.2" stroke-linecap="round"/>'
    sq = f'<rect x="{cx-d-4.5}" y="{cy-4.5}" width="9" height="9" rx="1" fill="none" stroke="{INK}" stroke-width="2"/>'
    btn = lambda bx, by, cls="": f'<circle class="{cls}" cx="{bx}" cy="{by}" r="11" fill="#fff" stroke="{INK}" stroke-width="2.4"/>'
    return (btn(cx, cy - d) + btn(cx + d, cy) + btn(cx, cy + d, "xBtn") + btn(cx - d, cy) + tri + circ + x + sq)


def dpad(cx, cy):
    arm = lambda dx, dy: f'<rect x="{cx+dx-9}" y="{cy+dy-9}" width="18" height="18" rx="4" fill="#fff" stroke="{INK}" stroke-width="2.2"/>'
    tri = lambda dx, dy, r: f'<path transform="translate({cx+dx} {cy+dy}) rotate({r})" d="M-3 2 L0 -3 L3 2 Z" fill="{SOFT}"/>'
    return arm(0, -19) + arm(19, 0) + arm(0, 19) + arm(-19, 0) + tri(0, -19, 0) + tri(19, 0, 90) + tri(0, 19, 180) + tri(-19, 0, 270)


def thumb(tx, ty, ang, cls=""):
    """A thumb whose tip is at tx, ty, coming in at `ang` degrees (0 = from straight below)."""
    return f'''<g class="{cls}"><g transform="translate({tx} {ty}) rotate({ang})">
  <path d="M-15 6 Q-16 -14 0 -15 Q16 -14 15 6 L18 90 L-18 90 Z" fill="#fff" stroke="{INK}" stroke-width="3" stroke-linejoin="round"/>
  <path d="M-8 -6 Q0 -10 8 -6" stroke="{LILAC}" stroke-width="5" fill="none" stroke-linecap="round"/>
  <path d="M-6 8 L6 8" stroke="{GUIDE}" stroke-width="2" stroke-linecap="round"/>
</g></g>'''


def make(lang, titled):
    t = T[lang]
    p = lambda k, s: pct(k, 2, s, DUR)
    X = 3.7  # ✕ pressed (seconds into scene 1)
    # Steering: stick and car together, left, right, back to the middle.
    steer = [(0, 0), (0.5, 0), (1.0, -1), (1.6, -1), (2.3, 1), (2.9, 1), (3.3, 0)]
    kf = lambda f: " ".join(f"{p(0, s)} {{ transform: {f(v)}; }}" for s, v in steer) + f" 100% {{ transform: {f(0)}; }}"
    cols = [(0.4, LIGHT_BLUE), (1.6, ORANGE), (3.0, GREEN)]
    colkf = lambda prop: f"0% {{ {prop}: {LIGHT_BLUE}; }} " + " ".join(f"{p(1, s)}, {p(1, s + 1.0)} {{ {prop}: {c}; }}" for s, c in cols) + f" 100% {{ {prop}: {GREEN}; }}"
    css = scenes(2, DUR) + f'''
  @keyframes knob {{ 0% {{ transform: translate(0px, 0px); }} {kf(lambda v: f"translate({v * 10}px, 0px)")} }}
  @keyframes car {{ 0% {{ transform: translate(0px, 0px); }} {kf(lambda v: f"translate({v * 42}px, 0px) rotate({v * 8}deg)")} }}
  @keyframes road {{ from {{ stroke-dashoffset: 0; }} to {{ stroke-dashoffset: -28; }} }}
  @keyframes xPress {{ 0%, {p(0, X - 0.4)} {{ transform: translate(14px, 22px); }} {p(0, X)}, {p(0, X + 0.25)} {{ transform: translate(0px, 0px); }} {p(0, X + 0.6)}, 100% {{ transform: translate(14px, 22px); }} }}
  @keyframes xRing {{ 0%, {p(0, X)} {{ opacity: 0; transform: scale(0.8); }} {p(0, X + 0.05)} {{ opacity: 1; transform: scale(1); }} {p(0, X + 0.5)}, 100% {{ opacity: 0; transform: scale(1.9); }} }}
  @keyframes xLit {{ 0%, {p(0, X - 0.02)} {{ fill: #fff; }} {p(0, X)}, {p(0, X + 0.3)} {{ fill: {DEEP}; }} {p(0, X + 0.4)}, 100% {{ fill: #fff; }} }}
  @keyframes buzz {{ 0%, {p(0, X)} {{ opacity: 0; transform: translate(0px, 0px); }} {p(0, X + 0.05)} {{ opacity: 1; transform: translate(-2px, 0px); }}
                    {p(0, X + 0.15)} {{ transform: translate(2px, 0px); }} {p(0, X + 0.25)} {{ transform: translate(-2px, 0px); }} {p(0, X + 0.35)} {{ opacity: 1; transform: translate(2px, 0px); }}
                    {p(0, X + 0.6)}, 100% {{ opacity: 0; transform: translate(0px, 0px); }} }}
  @keyframes shake {{ 0%, {p(0, X)} {{ transform: translate(0px, 0px); }} {p(0, X + 0.07)} {{ transform: translate(-1.5px, 0.5px); }} {p(0, X + 0.14)} {{ transform: translate(1.5px, -0.5px); }}
                     {p(0, X + 0.21)} {{ transform: translate(-1.5px, 0px); }} {p(0, X + 0.28)} {{ transform: translate(1.5px, 0.5px); }} {p(0, X + 0.35)}, 100% {{ transform: translate(0px, 0px); }} }}
  @keyframes jump {{ 0%, {p(0, X)} {{ transform: translate(0px, 0px) scale(1); }} {p(0, X + 0.25)} {{ transform: translate(0px, -12px) scale(0.94); }} {p(0, X + 0.55)}, 100% {{ transform: translate(0px, 0px) scale(1); }} }}
  @keyframes light {{ {colkf("fill")} }}
  @keyframes lightS {{ {colkf("stroke")} }}
  @keyframes ring {{ 0% {{ opacity: 0.9; transform: scale(0.6); }} 100% {{ opacity: 0; transform: scale(2.4); }} }}
  @keyframes paint {{ 0%, {p(1, 0.2)} {{ opacity: 0; }} {p(1, 1.0)}, 100% {{ opacity: 0.5; }} }}
  .knob {{ animation: knob {DUR}s ease-in-out infinite; }}
  .car {{ animation: car {DUR}s ease-in-out infinite; transform-origin: 505px 196px; }}
  .lane {{ stroke-dasharray: 10 18; animation: road 0.5s linear infinite; }}
  .xBtn {{ animation: xLit {DUR}s linear infinite; }}
  .xRing {{ animation: xRing {DUR}s ease-out infinite; transform-origin: {CROSS[0]}px {CROSS[1]}px; }}
  .rThumb {{ animation: xPress {DUR}s ease-out infinite; }}
  .buzz {{ animation: buzz {DUR}s linear infinite; }}
  .shake {{ animation: shake {DUR}s linear infinite; }}
  .jump {{ animation: jump {DUR}s ease-out infinite; transform-origin: 505px 200px; }}
  .light {{ animation: light {DUR}s linear infinite; }}
  .lightS {{ animation: lightS {DUR}s linear infinite; }}
  .ring {{ animation: ring 1.1s ease-out infinite; transform-origin: {MIC[0]}px {MIC[1]}px; }}
  .ring2 {{ animation-delay: 0.37s; }} .ring3 {{ animation-delay: 0.74s; }}
  .paint {{ animation: paint {DUR}s linear infinite; }}'''

    # The game on the computer: sky, grass, a road into the distance with its lane running, the car.
    car = f'''<g class="car"><g class="jump">
    <ellipse cx="505" cy="206" rx="26" ry="4" fill="{INK}" opacity="0.25"/>
    <g class="s1"><ellipse class="light" cx="505" cy="205" rx="34" ry="7" fill="{LIGHT_BLUE}" opacity="0.8"/></g>
    <path d="M484 186 Q486 172 494 170 L516 170 Q524 172 526 186 Z" fill="{BLUE}" stroke="{INK}" stroke-width="2"/>
    <rect x="478" y="184" width="54" height="18" rx="5" fill="{RED}" stroke="{INK}" stroke-width="2.2"/>
    <rect x="482" y="200" width="9" height="7" rx="2" fill="{INK}"/><rect x="519" y="200" width="9" height="7" rx="2" fill="{INK}"/>
    <rect x="482" y="189" width="9" height="5" rx="2" fill="{YELLOW}" stroke="{INK}" stroke-width="1.2"/><rect x="519" y="189" width="9" height="5" rx="2" fill="{YELLOW}" stroke="{INK}" stroke-width="1.2"/>
    
  </g></g>'''
    game = f'''<rect x="370" y="80" width="270" height="150" fill="{BLUE}"/>
    <path d="M370 132 Q420 120 470 128 Q520 116 560 126 Q600 120 640 130 L640 230 L370 230 Z" fill="#d8efd0" stroke="{INK}" stroke-width="1.6"/>
    <path d="M498 128 L512 128 L604 230 L406 230 Z" fill="#fff" stroke="{INK}" stroke-width="2" stroke-linejoin="round"/>
    <path class="lane" d="M505 130 L505 230" stroke="{SOFT}" stroke-width="3"/>
    <circle cx="590" cy="108" r="7" fill="#fff" stroke="{INK}" stroke-width="1.6"/>
    <g class="s1"><rect class="light" x="388" y="102" width="74" height="14" rx="7" fill="{LIGHT_BLUE}"/>
      <rect x="388" y="102" width="74" height="14" rx="7" fill="none" stroke="{INK}" stroke-width="2"/></g>
    {car}'''

    # The phone sideways: the painting behind the controls, the light bar round the touchpad.
    px, py, pw, ph = PAD
    paint = f'''<g class="paint s1" fill="none" stroke-linecap="round" stroke-width="16">
    <path d="M60 300 Q120 250 170 290 T270 300" stroke="{ORANGE}"/>
    <path d="M200 400 Q240 330 300 360 T420 330" stroke="{GREEN}"/>
    <path d="M300 250 Q340 290 400 260" stroke="{RED}"/>
    <path d="M80 380 Q110 340 150 390" stroke="{DEEP}"/>
  </g>'''
    controls = f'''{paint}
  <rect class="lightS" x="{px - 4}" y="{py - 4}" width="{pw + 8}" height="{ph + 8}" rx="11" fill="none" stroke="{LIGHT_BLUE}" stroke-width="8" opacity="0.5"/>
  <rect class="lightS" x="{px - 1}" y="{py - 1}" width="{pw + 2}" height="{ph + 2}" rx="9" fill="none" stroke="{LIGHT_BLUE}" stroke-width="3.5"/>
  <rect x="{px}" y="{py}" width="{pw}" height="{ph}" rx="8" fill="#fff" stroke="{INK}" stroke-width="2.2"/>
  {dpad(118, 300)}
  {face_buttons()}
  <circle class="xRing" cx="{CROSS[0]}" cy="{CROSS[1]}" r="13" fill="none" stroke="{INK}" stroke-width="2.2"/>
  {stick(*LS, "knob")}
  {stick(*RS)}
  <g class="s1">
    <circle class="ring" cx="{MIC[0]}" cy="{MIC[1]}" r="13" fill="none" stroke="{GREEN}" stroke-width="3"/>
    <circle class="ring ring2" cx="{MIC[0]}" cy="{MIC[1]}" r="13" fill="none" stroke="{GREEN}" stroke-width="3"/>
    <circle class="ring ring3" cx="{MIC[0]}" cy="{MIC[1]}" r="13" fill="none" stroke="{GREEN}" stroke-width="3"/>
  </g>
  <circle cx="{MIC[0]}" cy="{MIC[1]}" r="10" fill="#fff" stroke="{INK}" stroke-width="2.2"/>
  <rect x="{MIC[0] - 2.5}" y="{MIC[1] - 6}" width="5" height="8" rx="2.5" fill="{INK}"/>
  <path d="M{MIC[0] - 5} {MIC[1] - 1} Q{MIC[0] - 5} {MIC[1] + 5} {MIC[0]} {MIC[1] + 5} Q{MIC[0] + 5} {MIC[1] + 5} {MIC[0] + 5} {MIC[1] - 1} M{MIC[0]} {MIC[1] + 5} L{MIC[0]} {MIC[1] + 7}" stroke="{INK}" stroke-width="1.5" fill="none"/>
  <rect x="160" y="262" width="12" height="6" rx="3" fill="#fff" stroke="{INK}" stroke-width="1.6"/>
  <rect x="308" y="262" width="12" height="6" rx="3" fill="#fff" stroke="{INK}" stroke-width="1.6"/>'''
    phone_side = f'''<g class="shake">
  <defs><clipPath id="gscr"><rect x="{SX}" y="{SY}" width="{SW}" height="{SH}" rx="14"/></clipPath></defs>
  <rect x="{BX}" y="{BY}" width="{BW}" height="{BH}" rx="28" fill="#fff" stroke="{INK}" stroke-width="3.5"/>
  <rect x="{SX}" y="{SY}" width="{SW}" height="{SH}" rx="14" fill="{LILAC}" stroke="{INK}" stroke-width="2.4"/>
  <g clip-path="url(#gscr)">{controls}</g>
  <path d="M{SX + 8} {SY + SH + 3} L{SX + SW - 8} {SY + SH + 3}" stroke="{BLUE}" stroke-width="5" opacity="0.8" stroke-linecap="round"/>
  <path d="M{BX + 12} 300 L{BX + 12} 340" stroke="{INK}" stroke-width="3" stroke-linecap="round"/>
  {thumb(LS[0], LS[1] + 2, -28, "knob")}
  {thumb(CROSS[0] + 9, CROSS[1] + 11, 22, "rThumb")}
</g>'''
    # Buzz lines round the phone when ✕ is pressed.
    zz = lambda x, y, vertical: (f'<path d="M{x} {y} l0 -8 m6 12 l0 -16 m6 12 l0 -8"/>' if not vertical else f'<path d="M{x} {y} l-8 0 m12 6 l-16 0 m12 6 l-8 0"/>')
    buzz = f'''<g class="buzz" stroke="{INK}" stroke-width="2.6" stroke-linecap="round" fill="none">
  <path d="M{BX - 10} 290 l-10 -4 M{BX - 12} 314 l-14 0 M{BX - 10} 338 l-10 4"/>
  <path d="M{BX + BW + 10} 290 l10 -4 M{BX + BW + 12} 314 l14 0 M{BX + BW + 10} 338 l10 4"/>
  <path d="M120 {BY - 10} l-4 -10 M140 {BY - 12} l0 -12 M160 {BY - 10} l4 -10"/>
  <path d="M320 {BY - 10} l-4 -10 M340 {BY - 12} l0 -12 M360 {BY - 10} l4 -10"/>
</g>'''

    body = f'''<g stroke="{GUIDE}" stroke-width="1.4" fill="none" opacity="0.7"><path d="M470 410 L560 262"/><path d="M740 400 L640 262"/></g>
<g transform="translate(232 36) scale(0.72)">{laptop(game)}</g>
{phone_side}
{buzz}'''
    return frame(t, body, css, DUR, titled, t["caps"])


write("gamepad", make)
