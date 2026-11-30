# AirLink's "fling to send" animation, drawn as the reference sketch: navy ink, white fills, light
# blue and lavender shading, faint construction lines. The computer stands back in perspective;
# the phone, in front, is pushed toward it: one photo, then three files chosen together.
# python3 scripts/anim/fling.py (writes AirLink_Assets/anim/ and site/img/)
import os
from PIL import ImageFont
out = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
_bold = ImageFont.truetype("/usr/share/fonts/noto/NotoSans-Bold.ttf", 21)
_reg = ImageFont.truetype("/usr/share/fonts/noto/NotoSans-Regular.ttf", 19)
def width(title, line):
    """A notification's width: its longer line (at 10.5 / 9.5 px) and the check before it."""
    return max(_bold.getlength(title) / 2, _reg.getlength(line) / 2) + 46

INK, BLUE, LILAC, GUIDE, GREEN = "#24357a", "#c2e1fb", "#dfe3f6", "#b9c3e6", "#5fc777"
T = {
 "en": dict(title="Fling to send", one="One photo", many="Several files at once",
            got1="Received from your phone", f1="photo.jpg · 3.4 MB",
            got3="3 files received from your phone", f3="photos and a PDF · 9.1 MB",
            aria="Pushing the phone toward the computer sends a photo, then three chosen files"),
 "tr": dict(title="Fırlatarak gönder", one="Tek fotoğraf", many="Birkaç dosya birden",
            got1="Telefonunuzdan alındı", f1="fotograf.jpg · 3.4 MB",
            got3="Telefonunuzdan 3 dosya alındı", f3="fotoğraflar ve bir PDF · 9.1 MB",
            aria="Telefonu bilgisayara doğru itmek önce bir fotoğrafı, sonra seçilen üç dosyayı gönderir"),
}

def photo(x, y, w, h, sw=2.5):
    """A photo: sky, two hills, the sun (in the sketch's colors)."""
    return f'''<g>
  <rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{h*0.12:.1f}" fill="{BLUE}" stroke="{INK}" stroke-width="{sw}"/>
  <path d="M{x} {y+h*0.78:.1f} L{x+w*0.32:.1f} {y+h*0.42:.1f} L{x+w*0.55:.1f} {y+h*0.66:.1f} L{x+w*0.72:.1f} {y+h*0.5:.1f} L{x+w} {y+h*0.8:.1f} L{x+w} {y+h*0.88:.1f} Q{x+w} {y+h} {x+w*0.88:.1f} {y+h} L{x+w*0.12:.1f} {y+h} Q{x} {y+h} {x} {y+h*0.88:.1f} Z" fill="#fff" stroke="{INK}" stroke-width="{sw}" stroke-linejoin="round"/>
  <circle cx="{x+w*0.78:.1f}" cy="{y+h*0.26:.1f}" r="{h*0.11:.1f}" fill="#fff" stroke="{INK}" stroke-width="{sw*0.8:.1f}"/>
</g>'''

def doc(x, y, w, h, sw=2.5):
    """A document with a folded corner and lines."""
    f = w * 0.3
    lines = "".join(f'<line x1="{x+w*0.18:.1f}" y1="{y+h*k:.1f}" x2="{x+w*0.82:.1f}" y2="{y+h*k:.1f}" stroke="{GUIDE}" stroke-width="{sw*0.8:.1f}" stroke-linecap="round"/>' for k in (0.45, 0.6, 0.75))
    return f'''<g>
  <path d="M{x} {y+h*0.1:.1f} Q{x} {y} {x+w*0.1:.1f} {y} L{x+w-f:.1f} {y} L{x+w} {y+f:.1f} L{x+w} {y+h*0.9:.1f} Q{x+w} {y+h} {x+w*0.9:.1f} {y+h} L{x+w*0.1:.1f} {y+h} Q{x} {y+h} {x} {y+h*0.9:.1f} Z" fill="#fff" stroke="{INK}" stroke-width="{sw}" stroke-linejoin="round"/>
  <path d="M{x+w-f:.1f} {y} L{x+w-f:.1f} {y+f:.1f} L{x+w} {y+f:.1f}" fill="{LILAC}" stroke="{INK}" stroke-width="{sw}" stroke-linejoin="round"/>
  {lines}
  <rect x="{x+w*0.18:.1f}" y="{y+h*0.18:.1f}" width="{w*0.3:.1f}" height="{h*0.14:.1f}" rx="2" fill="#f28b82" stroke="{INK}" stroke-width="{sw*0.6:.1f}"/>
</g>'''

def check(cx, cy, r):
    return f'<g><circle cx="{cx}" cy="{cy}" r="{r}" fill="{GREEN}" stroke="{INK}" stroke-width="2"/><path d="M{cx-r*0.45:.1f} {cy:.1f} l{r*0.35:.1f} {r*0.35:.1f} l{r*0.6:.1f} {-r*0.65:.1f}" stroke="#fff" stroke-width="2.4" fill="none" stroke-linecap="round" stroke-linejoin="round"/></g>'

def svg(lang, titled):
    t = T[lang]
    w1, w3 = width(t["got1"], t["f1"]), width(t["got3"], t["f3"])
    top = 0 if titled else 64
    title = f'''<text class="t" x="34" y="48" font-size="24" font-weight="700" fill="{INK}">{t["title"]}</text>
<g class="capA"><text class="t" x="34" y="76" font-size="15" fill="#4b5ba3">{t["one"]}</text></g>
<g class="capB"><text class="t" x="34" y="76" font-size="15" fill="#4b5ba3">{t["many"]}</text></g>''' if titled else ""
    return f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 {top} 760 {420-top}" width="760" height="{420-top}" role="img" aria-label="{t["aria"]}">
<style>
  .t {{ font-family: "Noto Sans", "Segoe UI", system-ui, sans-serif; }}
  .ink {{ fill: none; stroke: {INK}; stroke-width: 3.5; stroke-linecap: round; stroke-linejoin: round; }}
  @keyframes push {{
    0%, 8%, 20%, 58%, 70%, 100% {{ transform: translate(0px, 0px) scale(1) rotate(-9deg); }}
    11%, 61% {{ transform: translate(70px, -96px) scale(0.78) rotate(-3deg); }}
    13%, 63% {{ transform: translate(62px, -84px) scale(0.8) rotate(-4deg); }}
  }}
  @keyframes whoosh {{ 0%, 9% {{ opacity: 0; }} 10.5% {{ opacity: 1; }} 15%, 100% {{ opacity: 0; }} }}
  @keyframes contentA {{ 0%, 48% {{ opacity: 1; }} 50%, 100% {{ opacity: 0; }} }}
  @keyframes contentB {{ 0%, 49% {{ opacity: 0; }} 51%, 100% {{ opacity: 1; }} }}
  @keyframes fly {{
    0% {{ transform: translate(70px, -96px) scale(0.78) rotate(-3deg); opacity: 0; }}
    1% {{ transform: translate(70px, -96px) scale(0.78) rotate(-3deg); opacity: 1; }}
    11% {{ transform: translate(var(--dx), var(--dy)) scale(0.42) rotate(0deg); opacity: 1; }}
    13%, 100% {{ transform: translate(var(--dx), var(--dy)) scale(0.42) rotate(0deg); opacity: 0; }}
  }}
  @keyframes showA {{ 0%, 22% {{ opacity: 0; }} 24%, 45% {{ opacity: 1; }} 48%, 100% {{ opacity: 0; }} }}
  @keyframes showB {{ 0%, 73% {{ opacity: 0; }} 75%, 95% {{ opacity: 1; }} 98%, 100% {{ opacity: 0; }} }}
  @keyframes toastA {{ 0%, 24% {{ opacity: 0; transform: translate(0px, 10px); }} 27%, 45% {{ opacity: 1; transform: translate(0px, 0px); }} 48%, 100% {{ opacity: 0; }} }}
  @keyframes toastB {{ 0%, 76% {{ opacity: 0; transform: translate(0px, 10px); }} 79%, 95% {{ opacity: 1; transform: translate(0px, 0px); }} 98%, 100% {{ opacity: 0; }} }}
  .phone {{ animation: push 10s cubic-bezier(.3,.7,.3,1) infinite; transform-origin: 215px 330px; transform-box: view-box; }}
  .whooshA {{ animation: whoosh 10s linear infinite both; }}
  .whooshB {{ animation: whoosh 10s linear 5s infinite both; opacity: 0; }}
  .contentA, .capA {{ animation: contentA 10s linear infinite; }}
  .contentB, .capB {{ animation: contentB 10s linear infinite; }}
  .fly {{ animation: fly 10s cubic-bezier(.3,.75,.4,1) infinite both; transform-box: view-box; opacity: 0; }}
  .fly {{ transform-origin: 215px 330px; }}
  .fly.a {{ animation-delay: 1.05s; --dx: 283px; --dy: -159px; }}
  .fly.b1 {{ animation-delay: 6.05s; --dx: 226px; --dy: -163px; }}
  .fly.b2 {{ animation-delay: 6.25s; --dx: 275px; --dy: -163px; }}
  .fly.b3 {{ animation-delay: 6.45s; --dx: 359px; --dy: -190px; }}
  .showA {{ animation: showA 10s linear infinite; }}
  .showB {{ animation: showB 10s linear infinite; }}
  .toastA {{ animation: toastA 10s ease-out infinite; }}
  .toastB {{ animation: toastB 10s ease-out infinite; }}
</style>
<rect x="0" y="{top}" width="760" height="{420-top}" rx="24" fill="#ffffff"/>
{title}

<!-- faint construction lines: the floor's perspective, toward the computer -->
<g stroke="{GUIDE}" stroke-width="1.4" fill="none" opacity="0.7">
  <path d="M60 410 L430 250"/><path d="M700 410 L520 250"/><path d="M250 410 L455 250"/>
</g>

<!-- the computer, back in the room, a little turned -->
<g>
  <path d="M352 238 L650 226 L700 266 L300 282 Z" fill="{LILAC}" class="ink"/>
  <path d="M352 238 L650 226 L700 266 L300 282 Z" fill="none" stroke="{INK}" stroke-width="3.5" stroke-linejoin="round"/>
  <path d="M470 262 L560 258 L566 268 L466 272 Z" fill="#fff" stroke="{INK}" stroke-width="2.2" stroke-linejoin="round"/>
  <path d="M362 92 Q362 84 370 84 L630 74 Q638 74 638 82 L646 222 Q646 230 638 230 L366 240 Q358 240 358 232 Z" fill="#fff" class="ink"/>
  <path d="M376 100 L624 91 L630 214 L374 224 Z" fill="{BLUE}" stroke="{INK}" stroke-width="2.4" stroke-linejoin="round"/>
  <path d="M378 196 L629 186 L630 214 L374 224 Z" fill="#a9d3f7" opacity="0.6"/>
  <line x1="500" y1="96" x2="502" y2="219" stroke="#fff" stroke-width="1.4" opacity="0.7"/>
  <line x1="376" y1="160" x2="628" y2="150" stroke="#fff" stroke-width="1.4" opacity="0.7"/>
  <!-- what arrived -->
  <g class="showA">{photo(430, 112, 136, 92, 2.4)}</g>
  <g class="showB">{photo(398, 122, 62, 46, 2)}{photo(468, 118, 62, 46, 2)}{doc(540, 112, 44, 58, 2)}</g>
  <g class="toastA">
    <rect x="{622-w1:.0f}" y="172" width="{w1:.0f}" height="40" rx="9" fill="#fff" stroke="{INK}" stroke-width="2.4"/>
    {check(round(622-w1+18), 192, 9)}
    <text class="t" x="{622-w1+33:.0f}" y="189" font-size="10.5" font-weight="700" fill="{INK}">{t["got1"]}</text>
    <text class="t" x="{622-w1+33:.0f}" y="203" font-size="9.5" fill="#4b5ba3">{t["f1"]}</text>
  </g>
  <g class="toastB">
    <rect x="{622-w3:.0f}" y="172" width="{w3:.0f}" height="40" rx="9" fill="#fff" stroke="{INK}" stroke-width="2.4"/>
    {check(round(622-w3+18), 192, 9)}
    <text class="t" x="{622-w3+33:.0f}" y="189" font-size="10.5" font-weight="700" fill="{INK}">{t["got3"]}</text>
    <text class="t" x="{622-w3+33:.0f}" y="203" font-size="9.5" fill="#4b5ba3">{t["f3"]}</text>
  </g>
</g>

<!-- the push's whoosh -->
<g class="whooshA" stroke="{INK}" stroke-width="3" stroke-linecap="round" fill="none">
  <path d="M150 250 Q170 225 200 212"/><path d="M118 300 Q150 262 190 240"/><path d="M300 238 Q318 222 340 214"/>
</g>
<g class="whooshB" stroke="{INK}" stroke-width="3" stroke-linecap="round" fill="none">
  <path d="M150 250 Q170 225 200 212"/><path d="M118 300 Q150 262 190 240"/><path d="M300 238 Q318 222 340 214"/>
</g>

<!-- the phone in front, held, pushed toward the computer -->
<g class="phone">
  <path d="M146 236 Q146 214 168 214 L262 214 Q284 214 284 236 L284 454 Q284 476 262 476 L168 476 Q146 476 146 454 Z" fill="#fff" class="ink"/>
  <path d="M158 246 Q158 232 172 232 L258 232 Q272 232 272 246 L272 450 Q272 464 258 464 L172 464 Q158 464 158 450 Z" fill="{LILAC}" stroke="{INK}" stroke-width="2.4"/>
  <path d="M190 222 L240 222" class="ink" stroke-width="3"/>
  <path d="M272 250 L272 448" stroke="{BLUE}" stroke-width="7" opacity="0.8"/>
  <g class="contentA">{photo(168, 256, 94, 84, 2.6)}
    <rect x="168" y="352" width="94" height="10" rx="5" fill="{BLUE}" stroke="{INK}" stroke-width="2"/>
    <rect x="168" y="370" width="60" height="10" rx="5" fill="#fff" stroke="{INK}" stroke-width="2"/></g>
  <g class="contentB">
    {photo(164, 258, 44, 40, 2)}{check(204, 260, 7)}
    {photo(214, 258, 44, 40, 2)}{check(254, 260, 7)}
    {doc(166, 308, 40, 50, 2)}{check(204, 310, 7)}
    <rect x="214" y="308" width="44" height="40" rx="5" fill="#fff" stroke="{GUIDE}" stroke-width="2" stroke-dasharray="4 4"/>
    <rect x="166" y="368" width="92" height="14" rx="7" fill="{GREEN}" stroke="{INK}" stroke-width="2"/>
  </g>
  <!-- the hand behind it: four fingertips round its left edge, the thumb up its right (as a phone is held) -->
  <rect x="122" y="286" width="34" height="28" rx="14" fill="#fff" class="ink" stroke-width="3"/><path d="M131 294 Q128 300 131 306" stroke="{LILAC}" stroke-width="5" fill="none" stroke-linecap="round"/><rect x="122" y="320" width="34" height="28" rx="14" fill="#fff" class="ink" stroke-width="3"/><path d="M131 328 Q128 334 131 340" stroke="{LILAC}" stroke-width="5" fill="none" stroke-linecap="round"/><rect x="122" y="354" width="34" height="28" rx="14" fill="#fff" class="ink" stroke-width="3"/><path d="M131 362 Q128 368 131 374" stroke="{LILAC}" stroke-width="5" fill="none" stroke-linecap="round"/><rect x="122" y="388" width="34" height="28" rx="14" fill="#fff" class="ink" stroke-width="3"/><path d="M131 396 Q128 402 131 408" stroke="{LILAC}" stroke-width="5" fill="none" stroke-linecap="round"/>
  <path d="M282 268 Q290 246 306 250 Q318 256 316 286 Q312 330 313 366 Q314 398 292 410 L284 410 Z" fill="#fff" class="ink" stroke-width="3"/>
  <path d="M312 300 Q309 340 311 372 Q311 390 302 400" stroke="{BLUE}" stroke-width="7" fill="none" stroke-linecap="round" opacity="0.9"/>
  <path d="M291 262 Q298 254 306 258" stroke="{LILAC}" stroke-width="5" fill="none" stroke-linecap="round"/>
</g>

<!-- on their way into the screen -->
<g class="fly a">{photo(168, 256, 94, 84, 2.6)}</g>
<g class="fly b1">{photo(164, 258, 44, 40, 2)}</g>
<g class="fly b2">{photo(214, 258, 44, 40, 2)}</g>
<g class="fly b3">{doc(166, 308, 40, 50, 2)}</g>
</svg>
'''

if __name__ == "__main__":
  for lang in ("en", "tr"):
    suffix = "" if lang == "en" else ".tr"
    open(f"{out}/AirLink_Assets/anim/fling{suffix}.svg", "w").write(svg(lang, True))
    open(f"{out}/site/img/fling{suffix}.svg", "w").write(svg(lang, False))
