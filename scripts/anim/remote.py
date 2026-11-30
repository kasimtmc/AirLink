# "Touchpad and presenter": the phone's screen as a touchpad, the pointer on the computer drawing
# the finger's curve and a tap clicking; then the presenter, its Next flipping the slide.
# python3 scripts/anim/remote.py
import math
from common import *

DUR = 10.0
T = {
    "en": dict(title="Touchpad and presenter", aria="A finger drawing on the phone moves the computer's pointer and a tap clicks; in presenter mode Next turns the slide while the timer runs",
               caps=("The pointer follows your finger", "Presenter: next slide, timer running"),
               pad="Touchpad", next="Next", prev="Previous", slide="Slide", files="Photos"),
    "tr": dict(title="Dokunmatik yüzey ve sunum", aria="Telefonda çizen parmak bilgisayarın imlecini oynatır, dokunmak tıklar; sunum modunda Sonraki slaytı çevirir, süre işler",
               caps=("İmleç parmağınızı izler", "Sunum: sonraki slayt, süre işliyor"),
               pad="Dokunmatik yüzey", next="Sonraki", prev="Önceki", slide="Slayt", files="Fotoğraflar"),
}

# The finger's curve on the phone (a cubic), and how the touchpad maps onto the screen.
CURVE = ((180, 376), (282, 362), (150, 282), (240, 270))
to_screen = lambda x, y: (402 + (x - 164) * 2.0, 106 + (y - 250) * 0.72)


def bez(p, u):
    a, b, c, d = p
    m = 1 - u
    return tuple(m**3 * a[i] + 3 * m * m * u * b[i] + 3 * m * u * u * c[i] + u**3 * d[i] for i in (0, 1))


def even_points(p, n):
    """n+1 points along the cubic at equal arc lengths."""
    dense = [bez(p, i / 400) for i in range(401)]
    acc = [0.0]
    for a, b in zip(dense, dense[1:]):
        acc.append(acc[-1] + math.dist(a, b))
    out, j = [], 0
    for k in range(n + 1):
        goal = acc[-1] * k / n
        while j < 400 and acc[j + 1] < goal:
            j += 1
        out.append(dense[min(j + 1, 400)] if k else dense[0])
    return out


def path_d(p, f=lambda x, y: (x, y)):
    q = [f(*pt) for pt in p]
    return f"M{q[0][0]:.1f} {q[0][1]:.1f} C" + " ".join(f"{x:.1f} {y:.1f}" for x, y in q[1:])


def make(lang, titled):
    t = T[lang]
    p = lambda k, s: pct(k, 2, s, DUR)
    T0, T1, TAP = 0.7, 3.0, 3.5          # the stroke, then the tap (seconds into scene 1)
    pts = even_points(CURVE, 16)
    start, end = pts[0], pts[-1]

    def follow(name, f):
        steps = " ".join(f"{p(0, T0 + (T1 - T0) * k / 16)} {{ transform: translate({f(*q)[0]:.1f}px, {f(*q)[1]:.1f}px); }}" for k, q in enumerate(pts))
        a, b = f(*start), f(*end)
        return f"@keyframes {name} {{ 0% {{ transform: translate({a[0]:.1f}px, {a[1]:.1f}px); }} {steps} 100% {{ transform: translate({b[0]:.1f}px, {b[1]:.1f}px); }} }}"

    ident = lambda x, y: (x, y)
    TAPN = 1.5  # the tap on Next (seconds into scene 2)
    css = scenes(2, DUR) + f'''
  {follow("fingerGo", ident)}
  {follow("pointerGo", to_screen)}
  @keyframes trace {{ 0%, {p(0, T0)} {{ stroke-dashoffset: 100; }} {p(0, T1)}, 100% {{ stroke-dashoffset: 0; }} }}
  @keyframes press {{ 0%, {p(0, TAP - 0.15)} {{ transform: scale(1); }} {p(0, TAP)} {{ transform: scale(0.9); }} {p(0, TAP + 0.2)}, 100% {{ transform: scale(1); }} }}
  @keyframes ripple {{ 0%, {p(0, TAP)} {{ opacity: 0; transform: scale(0.3); }} {p(0, TAP + 0.05)} {{ opacity: 1; transform: scale(0.4); }} {p(0, TAP + 0.6)}, 100% {{ opacity: 0; transform: scale(1.6); }} }}
  @keyframes picked {{ 0%, {p(0, TAP)} {{ opacity: 0; }} {p(0, TAP + 0.1)}, 100% {{ opacity: 1; }} }}
  @keyframes fingerIn {{ 0%, {p(0, 0.2)} {{ opacity: 0; }} {p(0, 0.5)}, 100% {{ opacity: 1; }} }}
  @keyframes tapNext {{ 0%, {p(1, 0.5)} {{ opacity: 0; transform: translate(14px, 30px); }} {p(1, 1.1)} {{ opacity: 1; transform: translate(0px, 0px) scale(1); }}
                       {p(1, TAPN)} {{ transform: translate(0px, 0px) scale(0.92); }} {p(1, TAPN + 0.25)} {{ opacity: 1; transform: translate(0px, 0px) scale(1); }}
                       {p(1, 2.3)}, 100% {{ opacity: 0; transform: translate(14px, 30px); }} }}
  @keyframes btnLit {{ 0%, {p(1, TAPN - 0.05)} {{ fill: {BLUE}; }} {p(1, TAPN)}, {p(1, TAPN + 0.3)} {{ fill: {DEEP}; }} {p(1, TAPN + 0.5)}, 100% {{ fill: {BLUE}; }} }}
  @keyframes ripple2 {{ 0%, {p(1, TAPN)} {{ opacity: 0; transform: scale(0.3); }} {p(1, TAPN + 0.05)} {{ opacity: 1; transform: scale(0.4); }} {p(1, TAPN + 0.6)}, 100% {{ opacity: 0; transform: scale(1.6); }} }}
  @keyframes slideOut {{ 0%, {p(1, TAPN + 0.1)} {{ transform: translate(0px, 0px); }} {p(1, TAPN + 0.55)}, 100% {{ transform: translate(-250px, 0px); }} }}
  @keyframes slideIn {{ 0%, {p(1, TAPN + 0.1)} {{ transform: translate(250px, 0px); }} {p(1, TAPN + 0.55)}, 100% {{ transform: translate(0px, 0px); }} }}
  @keyframes num1 {{ 0%, {p(1, TAPN + 0.1)} {{ opacity: 1; }} {p(1, TAPN + 0.2)}, 100% {{ opacity: 0; }} }}
  @keyframes num2 {{ 0%, {p(1, TAPN + 0.1)} {{ opacity: 0; }} {p(1, TAPN + 0.2)}, 100% {{ opacity: 1; }} }}
  @keyframes grow {{ 0%, {p(1, TAPN + 0.5)} {{ transform: scaleY(0); }} {p(1, TAPN + 1.2)}, 100% {{ transform: scaleY(1); }} }}
  .fingerGo {{ animation: fingerGo {DUR}s linear infinite; }}
  .fingerIn {{ animation: fingerIn {DUR}s linear infinite; }}
  .pointerGo {{ animation: pointerGo {DUR}s linear infinite; }}
  .trace {{ stroke-dasharray: 100; animation: trace {DUR}s linear infinite; }}
  .press {{ animation: press {DUR}s ease-in-out infinite; transform-origin: {end[0]:.1f}px {end[1]:.1f}px; }}
  .ripple {{ animation: ripple {DUR}s ease-out infinite; transform-origin: {end[0]:.1f}px {end[1]:.1f}px; }}
  .rippleS {{ animation: ripple {DUR}s ease-out infinite; transform-origin: {to_screen(*end)[0]:.1f}px {to_screen(*end)[1]:.1f}px; }}
  .picked {{ animation: picked {DUR}s linear infinite; }}
  .tapNext {{ animation: tapNext {DUR}s ease-in-out infinite; transform-origin: 242px 388px; }}
  .btnLit {{ animation: btnLit {DUR}s linear infinite; }}
  .ripple2 {{ animation: ripple2 {DUR}s ease-out infinite; transform-origin: 242px 388px; }}
  .slideOut {{ animation: slideOut {DUR}s cubic-bezier(.5,0,.3,1) infinite; }}
  .slideIn {{ animation: slideIn {DUR}s cubic-bezier(.5,0,.3,1) infinite; }}
  .num1 {{ animation: num1 {DUR}s linear infinite; }}
  .num2 {{ animation: num2 {DUR}s linear infinite; }}
  .grow {{ animation: grow {DUR}s ease-out infinite; transform-origin: 0px 196px; }}'''
    # The presenter's timer: one number per second.
    for k in range(5):
        css += f'''
  @keyframes sec{k} {{ 0%, {p(1, k)} {{ opacity: 0; }} {p(1, k + 0.001)}, {p(1, k + 1)} {{ opacity: 1; }} {p(1, k + 1.001)}, 100% {{ opacity: 0; }} }}
  .sec{k} {{ animation: sec{k} {DUR}s step-end infinite; }}'''

    sx, sy = to_screen(*end)
    # Scene 1 on the computer: a desktop with a few icons; the pointer draws the curve and clicks
    # the folder at its end.
    s1_screen = f'''<g class="s0">
    <g opacity="0.9">{folder(sx - 16, sy - 10, 30, 22, 1.8)}{text(sx - 1, sy + 24, t["files"], 7, True, anchor="middle")}</g>
    <g opacity="0.9">{doc(sx + 36, sy - 12, 22, 28, 1.6)}{photo(sx + 32, sy + 26, 30, 22, 1.6)}</g>
    <rect class="picked" x="{sx - 22:.1f}" y="{sy - 15:.1f}" width="42" height="44" rx="6" fill="{DEEP}" opacity="0.5" stroke="{INK}" stroke-width="1.4" stroke-dasharray="3 2"/>
    <path class="trace" pathLength="100" d="{path_d(CURVE, to_screen)}" fill="none" stroke="{SOFT}" stroke-width="2" stroke-linecap="round" stroke-dasharray="100" opacity="0.6"/>
    <circle class="rippleS" cx="{sx:.1f}" cy="{sy:.1f}" r="12" fill="none" stroke="{INK}" stroke-width="2"/>
    <g class="pointerGo">{pointer(0, 0, 0.9)}</g>
  </g>'''
    slide = lambda x: f'<rect x="{x}" y="106" width="226" height="102" rx="3" fill="#fff" stroke="{INK}" stroke-width="2"/>'
    s2_screen = f'''<g class="s1">
    <rect x="370" y="88" width="270" height="140" fill="{INK}" opacity="0.85"/>
    <g class="slideOut">{slide(391)}{bar(404, 116, 120, 9, INK, 0)}{bar(404, 132, 80, 6, LILAC, 0)}{photo(470, 146, 70, 50, 1.8)}
      {bar(404, 150, 54, 6, LILAC, 0)}{bar(404, 162, 46, 6, LILAC, 0)}{bar(404, 174, 50, 6, LILAC, 0)}</g>
    <g class="slideIn">{slide(391)}{bar(404, 116, 100, 9, INK, 0)}
      <path d="M408 198 L600 198" stroke="{INK}" stroke-width="1.8"/>
      {"".join(f'<rect class="grow" x="{420 + i * 34}" y="{196 - h}" width="22" height="{h}" rx="2" fill="{c}" stroke="{INK}" stroke-width="1.6" style="animation-delay: {i * 0.12:.2f}s"/>' for i, (h, c) in enumerate(((30, BLUE), (48, DEEP), (40, BLUE), (62, ORANGE), (54, GREEN))))}</g>
  </g>'''

    # The phone: scene 1 a touchpad, scene 2 the presenter.
    pad = f'''<g class="s0">
    <rect x="163" y="244" width="104" height="190" rx="10" fill="#fff" stroke="{INK}" stroke-width="2"/>
    {text(215, 258, t["pad"], 7.5, True, SOFT, "middle")}
    <path class="trace" pathLength="100" d="{path_d(CURVE)}" fill="none" stroke="{DEEP}" stroke-width="5" stroke-linecap="round" stroke-dasharray="100"/>
    <circle class="ripple" cx="{end[0]:.1f}" cy="{end[1]:.1f}" r="13" fill="none" stroke="{INK}" stroke-width="2.4"/>
  </g>'''
    timer = "".join(f'<g class="sec{k}">{text(215, 268, f"12:0{4 + k}", 20, True, anchor="middle")}</g>' for k in range(5))
    pres = f'''<g class="s1">
    <rect x="163" y="244" width="104" height="190" rx="10" fill="#fff" stroke="{INK}" stroke-width="2"/>
    {timer}
    <g class="num1">{text(215, 284, f'{t["slide"]} 1 / 12', 8, color=SOFT, anchor="middle")}</g>
    <g class="num2">{text(215, 284, f'{t["slide"]} 2 / 12', 8, color=SOFT, anchor="middle")}</g>
    <rect x="170" y="292" width="90" height="28" rx="10" fill="#fff" stroke="{INK}" stroke-width="2"/>
    {text(219, 310, t["prev"], 9, True, anchor="middle")}
    <path d="M182 306 L178 306 M181 302 L177 306 L181 310" stroke="{INK}" stroke-width="2" fill="none" stroke-linecap="round" stroke-linejoin="round"/>
    <rect class="btnLit" x="170" y="328" width="90" height="74" rx="12" fill="{BLUE}" stroke="{INK}" stroke-width="2.4"/>
    {text(215, 356, t["next"], 13, True, anchor="middle")}
    <path d="M205 370 L223 370 M217 364 L223 370 L217 376" stroke="{INK}" stroke-width="2.6" fill="none" stroke-linecap="round" stroke-linejoin="round"/>
    <circle class="ripple2" cx="242" cy="388" r="16" fill="none" stroke="{INK}" stroke-width="2.4"/>
  </g>'''
    fingers = f'''<g class="s0"><g class="fingerIn"><g class="fingerGo"><g class="press">{finger(0, 0, 0.9)}</g></g></g></g>
<g class="s1"><g class="tapNext">{finger(242, 388, 0.9)}</g></g>'''
    # The press scales around the curve's end; inside fingerGo the finger is drawn at 0,0, so its
    # press is a small one around its own tip instead.
    fingers = fingers.replace('<g class="press">', '<g class="pressAt0">')
    css += f'''
  .pressAt0 {{ animation: press {DUR}s ease-in-out infinite; transform-box: fill-box; transform-origin: 30% 0%; }}'''

    body = f'''{floor()}
{laptop(s1_screen + s2_screen)}
{phone(pad + pres)}
{fingers}'''
    return frame(t, body, css, DUR, titled, t["caps"])


write("remote", make)
