# AirLink's feature animations, drawn as a hand sketch: navy ink, white fills, light blue and
# lavender shading, faint construction lines; the computer back in the room, the phone in front.
# Each animation is an SVG with CSS keyframes (no script), 760 wide, in English and Turkish.
#
# A scene-based animation: `frame()` takes the body and its own CSS; `scenes(n, dur)` gives the
# classes .s0 .. .s{n-1} visible each in its turn (and the captions .c0 .. under the title).
import os
from PIL import ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
INK, BLUE, DEEP, LILAC, GUIDE, GREEN, RED, SOFT = "#24357a", "#c2e1fb", "#a9d3f7", "#dfe3f6", "#b9c3e6", "#5fc777", "#f28b82", "#4b5ba3"
ORANGE, YELLOW = "#f6ae5b", "#ffd86b"

_bold = ImageFont.truetype("/usr/share/fonts/noto/NotoSans-Bold.ttf", 40)
_reg = ImageFont.truetype("/usr/share/fonts/noto/NotoSans-Regular.ttf", 40)


def text_width(s, size, bold=False):
    """A text's width in px at this font size (Noto Sans, as drawn)."""
    return (_bold if bold else _reg).getlength(s) * size / 40


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def text(x, y, s, size=12, bold=False, color=INK, anchor="start", extra=""):
    w = ' font-weight="700"' if bold else ""
    a = f' text-anchor="{anchor}"' if anchor != "start" else ""
    return f'<text class="t" x="{x:.1f}" y="{y:.1f}" font-size="{size}"{w}{a} fill="{color}"{extra}>{esc(s)}</text>'


# ---- Things ----------------------------------------------------------------------------------

def photo(x, y, w, h, sw=2.5):
    """A photo: sky, two hills, the sun."""
    return f'''<g>
  <rect x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" rx="{h*0.12:.1f}" fill="{BLUE}" stroke="{INK}" stroke-width="{sw}"/>
  <path d="M{x:.1f} {y+h*0.78:.1f} L{x+w*0.32:.1f} {y+h*0.42:.1f} L{x+w*0.55:.1f} {y+h*0.66:.1f} L{x+w*0.72:.1f} {y+h*0.5:.1f} L{x+w:.1f} {y+h*0.8:.1f} L{x+w:.1f} {y+h*0.88:.1f} Q{x+w:.1f} {y+h:.1f} {x+w*0.88:.1f} {y+h:.1f} L{x+w*0.12:.1f} {y+h:.1f} Q{x:.1f} {y+h:.1f} {x:.1f} {y+h*0.88:.1f} Z" fill="#fff" stroke="{INK}" stroke-width="{sw}" stroke-linejoin="round"/>
  <circle cx="{x+w*0.78:.1f}" cy="{y+h*0.26:.1f}" r="{h*0.11:.1f}" fill="#fff" stroke="{INK}" stroke-width="{sw*0.8:.1f}"/>
</g>'''


def doc(x, y, w, h, sw=2.5, tag=RED):
    """A document with a folded corner and lines."""
    f = w * 0.3
    lines = "".join(f'<line x1="{x+w*0.18:.1f}" y1="{y+h*k:.1f}" x2="{x+w*0.82:.1f}" y2="{y+h*k:.1f}" stroke="{GUIDE}" stroke-width="{sw*0.8:.1f}" stroke-linecap="round"/>' for k in (0.45, 0.6, 0.75))
    return f'''<g>
  <path d="M{x:.1f} {y+h*0.1:.1f} Q{x:.1f} {y:.1f} {x+w*0.1:.1f} {y:.1f} L{x+w-f:.1f} {y:.1f} L{x+w:.1f} {y+f:.1f} L{x+w:.1f} {y+h*0.9:.1f} Q{x+w:.1f} {y+h:.1f} {x+w*0.9:.1f} {y+h:.1f} L{x+w*0.1:.1f} {y+h:.1f} Q{x:.1f} {y+h:.1f} {x:.1f} {y+h*0.9:.1f} Z" fill="#fff" stroke="{INK}" stroke-width="{sw}" stroke-linejoin="round"/>
  <path d="M{x+w-f:.1f} {y:.1f} L{x+w-f:.1f} {y+f:.1f} L{x+w:.1f} {y+f:.1f}" fill="{LILAC}" stroke="{INK}" stroke-width="{sw}" stroke-linejoin="round"/>
  {lines}
  <rect x="{x+w*0.18:.1f}" y="{y+h*0.18:.1f}" width="{w*0.3:.1f}" height="{h*0.14:.1f}" rx="2" fill="{tag}" stroke="{INK}" stroke-width="{sw*0.6:.1f}"/>
</g>'''


def folder(x, y, w, h, sw=2.4, fill=BLUE):
    """A folder: its tab, then its body."""
    t = w * 0.38
    return f'''<g>
  <path d="M{x:.1f} {y+h*0.12:.1f} Q{x:.1f} {y:.1f} {x+w*0.08:.1f} {y:.1f} L{x+t:.1f} {y:.1f} L{x+t+w*0.1:.1f} {y+h*0.16:.1f} L{x+w*0.92:.1f} {y+h*0.16:.1f} Q{x+w:.1f} {y+h*0.16:.1f} {x+w:.1f} {y+h*0.26:.1f} L{x+w:.1f} {y+h*0.9:.1f} Q{x+w:.1f} {y+h:.1f} {x+w*0.9:.1f} {y+h:.1f} L{x+w*0.1:.1f} {y+h:.1f} Q{x:.1f} {y+h:.1f} {x:.1f} {y+h*0.9:.1f} Z" fill="{fill}" stroke="{INK}" stroke-width="{sw}" stroke-linejoin="round"/>
  <path d="M{x:.1f} {y+h*0.3:.1f} L{x+w:.1f} {y+h*0.3:.1f}" stroke="{INK}" stroke-width="{sw*0.7:.1f}" opacity="0.5"/>
</g>'''


def cloud(cx, cy, w, sw=2.6, fill="#fff"):
    """A cloud about w wide, centred."""
    h = w * 0.62
    x, y = cx - w / 2, cy - h / 2
    return f'<path d="M{x+w*0.2:.1f} {y+h:.1f} Q{x:.1f} {y+h:.1f} {x:.1f} {y+h*0.72:.1f} Q{x:.1f} {y+h*0.42:.1f} {x+w*0.24:.1f} {y+h*0.44:.1f} Q{x+w*0.3:.1f} {y:.1f} {x+w*0.56:.1f} {y+h*0.06:.1f} Q{x+w*0.78:.1f} {y+h*0.1:.1f} {x+w*0.8:.1f} {y+h*0.42:.1f} Q{x+w:.1f} {y+h*0.44:.1f} {x+w:.1f} {y+h*0.72:.1f} Q{x+w:.1f} {y+h:.1f} {x+w*0.78:.1f} {y+h:.1f} Z" fill="{fill}" stroke="{INK}" stroke-width="{sw}" stroke-linejoin="round"/>'


def check(cx, cy, r):
    """A green round tick."""
    return f'<g><circle cx="{cx:.1f}" cy="{cy:.1f}" r="{r}" fill="{GREEN}" stroke="{INK}" stroke-width="2"/><path d="M{cx-r*0.45:.1f} {cy:.1f} l{r*0.35:.1f} {r*0.35:.1f} l{r*0.6:.1f} {-r*0.65:.1f}" stroke="#fff" stroke-width="2.4" fill="none" stroke-linecap="round" stroke-linejoin="round"/></g>'


def badge(cx, cy, n, r=7):
    """A red count badge."""
    return f'<g><circle cx="{cx:.1f}" cy="{cy:.1f}" r="{r}" fill="{RED}" stroke="{INK}" stroke-width="1.6"/>{text(cx, cy + r * 0.45, str(n), size=r * 1.3, bold=True, color="#fff", anchor="middle")}</g>'


def bar(x, y, w, h=10, fill=BLUE, sw=2):
    """A rounded line (a line of text, a button, a progress bar's track)."""
    return f'<rect x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" rx="{h/2:.1f}" fill="{fill}" stroke="{INK}" stroke-width="{sw}"/>'


def toast(right, y, title, line, check_mark=True, icon=None):
    """A notification card whose right edge is at `right`: a tick (or `icon`, an SVG drawn
    centred at 0,0 about 18 wide), its title in bold and a line under it. Returns (svg, width)."""
    w = max(text_width(title, 10.5, True), text_width(line, 9.5)) + 46
    x = right - w
    mark = check(x + 18, y + 20, 9) if check_mark and icon is None else (f'<g transform="translate({x+18:.1f} {y+20:.1f})">{icon}</g>' if icon else "")
    return (f'''<g>
    <rect x="{x:.0f}" y="{y}" width="{w:.0f}" height="40" rx="9" fill="#fff" stroke="{INK}" stroke-width="2.4"/>
    {mark}
    {text(x + 33, y + 17, title, 10.5, True)}
    {text(x + 33, y + 31, line, 9.5, color=SOFT)}
  </g>''', w)


def pointer(x, y, s=1.0):
    """A mouse pointer whose tip is at x, y."""
    return f'<path transform="translate({x:.1f} {y:.1f}) scale({s})" d="M0 0 L0 20 L5 15.5 L8.5 23 L12 21.5 L8.6 14 L15 14 Z" fill="#fff" stroke="{INK}" stroke-width="1.8" stroke-linejoin="round"/>'


def finger(x, y, s=1.0):
    """A fingertip pressing at x, y (the finger coming from below right)."""
    return f'''<g transform="translate({x:.1f} {y:.1f}) scale({s})">
  <path d="M-11 4 Q-12 -12 0 -13 Q12 -12 11 4 L16 60 L-6 64 Z" fill="#fff" stroke="{INK}" stroke-width="3" stroke-linejoin="round"/>
  <path d="M-5 -6 Q0 -9 5 -6" stroke="{LILAC}" stroke-width="4" fill="none" stroke-linecap="round"/>
</g>'''


def waves(cx, cy, r=10, cls=""):
    """Wireless arcs going up from cx, cy."""
    return f'<g class="{cls}" stroke="{INK}" stroke-width="2.6" fill="none" stroke-linecap="round">' + "".join(
        f'<path d="M{cx-r*k:.1f} {cy-r*k*0.3:.1f} Q{cx:.1f} {cy-r*k*1.2:.1f} {cx+r*k:.1f} {cy-r*k*0.3:.1f}"/>' for k in (1, 1.8, 2.6)) + "</g>"


# ---- The room --------------------------------------------------------------------------------

def floor():
    """The floor's faint perspective lines, toward the computer."""
    return f'''<g stroke="{GUIDE}" stroke-width="1.4" fill="none" opacity="0.7">
  <path d="M60 410 L430 250"/><path d="M700 410 L520 250"/><path d="M250 410 L455 250"/>
</g>'''


# The laptop's screen (its inside): a slightly turned quad; content is drawn in a flat box over it
# from SCREEN = (x, y, w, h), which fits within the quad.
SCREEN = (380, 100, 244, 112)


def laptop(screen="", over=""):
    """The computer, back in the room, a little turned. `screen` is drawn on its screen (clipped
    to it), `over` above everything (a notification that may stick out)."""
    return f'''<g>
  <defs><clipPath id="scr"><path d="M376 100 L624 91 L630 214 L374 224 Z"/></clipPath></defs>
  <path d="M352 238 L650 226 L700 266 L300 282 Z" fill="{LILAC}" stroke="{INK}" stroke-width="3.5" stroke-linejoin="round"/>
  <path d="M470 262 L560 258 L566 268 L466 272 Z" fill="#fff" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>
  <path d="M362 92 Q362 84 370 84 L630 74 Q638 74 638 82 L646 222 Q646 230 638 230 L366 240 Q358 240 358 232 Z" fill="#fff" stroke="{INK}" stroke-width="3.5" stroke-linejoin="round"/>
  <path d="M376 100 L624 91 L630 214 L374 224 Z" fill="{BLUE}" stroke="{INK}" stroke-width="2.4" stroke-linejoin="round"/>
  <g clip-path="url(#scr)">
    <path d="M378 196 L629 186 L630 214 L374 224 Z" fill="{DEEP}" opacity="0.6"/>
    {screen}
  </g>
  <path d="M376 100 L624 91 L630 214 L374 224 Z" fill="none" stroke="{INK}" stroke-width="2.4" stroke-linejoin="round"/>
  {over}
</g>'''


def window(x, y, w, h, title="", sw=2.2):
    """An app window on the computer's screen: a title strip and a white body."""
    t = text(x + 8, y + 10.5, title, 7.5, True) if title else ""
    return f'''<g>
  <rect x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" rx="5" fill="#fff" stroke="{INK}" stroke-width="{sw}"/>
  <path d="M{x:.1f} {y+14:.1f} L{x+w:.1f} {y+14:.1f}" stroke="{INK}" stroke-width="{sw*0.7:.1f}"/>
  <circle cx="{x+w-9:.1f}" cy="{y+7:.1f}" r="2.4" fill="{RED}"/><circle cx="{x+w-17:.1f}" cy="{y+7:.1f}" r="2.4" fill="{LILAC}" stroke="{INK}" stroke-width="0.8"/>
  {t}
</g>'''


# The phone held in front (as in "fling to send"); its screen's inside is PHONE_SCREEN.
PHONE_SCREEN = (158, 232, 114, 232)  # x, y, w, h (its bottom below the frame while held)


def phone(content="", hand=True):
    """The phone in front, upright, held: its screen shows `content` (drawn in PHONE_SCREEN)."""
    fingers = "".join(f'<rect x="122" y="{y}" width="34" height="28" rx="14" fill="#fff" stroke="{INK}" stroke-width="3"/><path d="M131 {y+8} Q128 {y+14} 131 {y+20}" stroke="{LILAC}" stroke-width="5" fill="none" stroke-linecap="round"/>' for y in (286, 320, 354, 388))
    h = f'''{fingers}
  <path d="M282 268 Q290 246 306 250 Q318 256 316 286 Q312 330 313 366 Q314 398 292 410 L284 410 Z" fill="#fff" stroke="{INK}" stroke-width="3" stroke-linejoin="round"/>
  <path d="M312 300 Q309 340 311 372 Q311 390 302 400" stroke="{BLUE}" stroke-width="7" fill="none" stroke-linecap="round" opacity="0.9"/>
  <path d="M291 262 Q298 254 306 258" stroke="{LILAC}" stroke-width="5" fill="none" stroke-linecap="round"/>''' if hand else ""
    return f'''<g>
  <defs><clipPath id="pscr"><path d="M158 246 Q158 232 172 232 L258 232 Q272 232 272 246 L272 450 Q272 464 258 464 L172 464 Q158 464 158 450 Z"/></clipPath></defs>
  <path d="M146 236 Q146 214 168 214 L262 214 Q284 214 284 236 L284 454 Q284 476 262 476 L168 476 Q146 476 146 454 Z" fill="#fff" stroke="{INK}" stroke-width="3.5" stroke-linejoin="round"/>
  <path d="M158 246 Q158 232 172 232 L258 232 Q272 232 272 246 L272 450 Q272 464 258 464 L172 464 Q158 464 158 450 Z" fill="{LILAC}" stroke="{INK}" stroke-width="2.4"/>
  <g clip-path="url(#pscr)">{content}</g>
  <path d="M190 222 L240 222" fill="none" stroke="{INK}" stroke-width="3" stroke-linecap="round"/>
  <path d="M272 250 L272 448" stroke="{BLUE}" stroke-width="7" opacity="0.8"/>
  {h}
</g>'''


# ---- Timing ----------------------------------------------------------------------------------

def scenes(n, dur, fade=0.35):
    """CSS: .s0 .. .s{n-1} each shown in turn for dur/n seconds (fading in and out over `fade`
    seconds), with the captions .c0 .. under the title. Scene k begins at k*dur/n seconds: its
    own animations use the same `dur` and an animation-delay, or keyframe percentages from
    `pct(k, n, t, dur)`."""
    if n == 1:
        return ".s0, .c0 { opacity: 1; }"
    f = 100 * fade / dur
    out = []
    for k in range(n):
        a, b = 100 * k / n, 100 * (k + 1) / n
        if k == 0:
            kf = f"0%, {b - f:.3f}% {{ opacity: 1; }} {b:.3f}%, 100% {{ opacity: 0; }}"
        else:
            kf = f"0%, {a:.3f}% {{ opacity: 0; }} {a + f:.3f}%, {b - f:.3f}% {{ opacity: 1; }} {b:.3f}%, 100% {{ opacity: 0; }}"
        out.append(f"@keyframes scene{k} {{ {kf} }}\n  .s{k}, .c{k} {{ animation: scene{k} {dur}s linear infinite; }}")
    return "\n  ".join(out)


def pct(k, n, t, dur):
    """The keyframe percentage of t seconds into scene k (of n, the whole loop `dur` s)."""
    return f"{100 * (k * dur / n + t) / dur:.3f}%"


def frame(t, body, css, dur, titled=True, captions=()):
    """The whole SVG: `t` is the language's texts (title, aria), `captions` one per scene."""
    top = 0 if titled else 64
    caps = "".join(f'<g class="c{k}">{text(34, 76, c, 15, color=SOFT)}</g>' for k, c in enumerate(captions))
    title = f'{text(34, 48, t["title"], 24, True)}\n{caps}' if titled else ""
    return f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 {top} 760 {420-top}" width="760" height="{420-top}" role="img" aria-label="{esc(t["aria"])}">
<style>
  .t {{ font-family: "Noto Sans", "Segoe UI", system-ui, sans-serif; }}
  .ink {{ fill: none; stroke: {INK}; stroke-width: 3.5; stroke-linecap: round; stroke-linejoin: round; }}
  * {{ transform-box: view-box; }}
  {css}
</style>
<rect x="0" y="{top}" width="760" height="{420-top}" rx="24" fill="#ffffff"/>
{title}
{body}
</svg>
'''


def write(name, make):
    """Writes AirLink_assets/anim/<name>(.tr).svg (with its title) and site/img/<name>(.tr).svg
    (without: the site has its own) from make(lang, titled)."""
    for lang in ("en", "tr"):
        sfx = "" if lang == "en" else ".tr"
        open(f"{ROOT}/AirLink_assets/anim/{name}{sfx}.svg", "w").write(make(lang, True))
        open(f"{ROOT}/site/img/{name}{sfx}.svg", "w").write(make(lang, False))
