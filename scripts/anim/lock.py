# "Lock when the phone leaves": the phone is carried away, the link fades, a short countdown, and
# the computer locks; the phone comes back and it unlocks.
# python3 scripts/anim/lock.py
from common import *

DUR = 10.0
T = {
    "en": dict(title="Lock when the phone leaves", aria="When the phone is carried away the computer counts down and locks; when it comes back it unlocks",
               caps=("Walk away and it locks", "Come back and it unlocks"), dev="Phone", near="nearby", away="away",
               locking="Locking in", locked="Locked", app="Ruminote"),
    "tr": dict(title="Telefon uzaklaşınca kilitle", aria="Telefon uzaklaşınca bilgisayar geri sayar ve kilitlenir; telefon dönünce kilit açılır",
               caps=("Uzaklaşınca kilitlenir", "Dönünce kilit açılır"), dev="Telefon", near="yakında", away="uzakta",
               locking="Kilitleniyor", locked="Kilitli", app="Ruminote"),
}

LEAVE = (0.6, 1.9)     # the phone is carried out
COUNT = 2.0            # 3, 2, 1 from here
LOCK = 3.5             # the screen dims, the padlock
BACK = (5.3, 6.4)      # the phone comes back
OPEN = 6.7             # the padlock opens
CLEAR = 7.3            # the screen clears


def padlock(cx, cy, s=1.0):
    """A padlock centred at cx, cy; its shackle (class shackle) can lift."""
    return f'''<g transform="translate({cx} {cy}) scale({s})">
  <path class="shackle" d="M-7 -2 L-7 -9 Q-7 -16 0 -16 Q7 -16 7 -9 L7 -2" fill="none" stroke="{INK}" stroke-width="3.2" stroke-linecap="round"/>
  <rect x="-11" y="-3" width="22" height="17" rx="3.5" fill="{YELLOW}" stroke="{INK}" stroke-width="2.4"/>
  <circle cx="0" cy="4" r="2.2" fill="{INK}"/><path d="M0 5 L0 9" stroke="{INK}" stroke-width="2" stroke-linecap="round"/>
</g>'''


def make(lang, titled):
    t = T[lang]
    P = lambda s: f"{100 * s / DUR:.3f}%"

    def vis(cls, a, b=DUR, f=0.25, extra=""):
        end = f"{P(b - f)} {{ opacity: 1; }} {P(b)}, 100% {{ opacity: 0; }}" if b < DUR else "100% { opacity: 1; }"
        return f"@keyframes {cls} {{ 0%, {P(a)} {{ opacity: 0; }} {P(a + f)} {{ opacity: 1; }} {end} }}\n  .{cls} {{ animation: {cls} {DUR}s linear infinite; {extra}}}"

    def hide(cls, a, b, f=0.3):
        """.cls visible, gone from a to b."""
        return f"@keyframes {cls} {{ 0%, {P(a)} {{ opacity: 1; }} {P(a + f)}, {P(b)} {{ opacity: 0; }} {P(b + f)}, 100% {{ opacity: 1; }} }}\n  .{cls} {{ animation: {cls} {DUR}s linear infinite; }}"

    out = "translate(70px, 250px) rotate(8deg)"
    css = scenes(2, DUR) + f'''
  @keyframes carry {{ 0%, {P(LEAVE[0])} {{ transform: translate(0px, 0px) rotate(0deg); }} {P(LEAVE[1])}, {P(BACK[0])} {{ transform: {out}; }} {P(BACK[1])}, 100% {{ transform: translate(0px, 0px) rotate(0deg); }} }}
  @keyframes pulse {{ 0% {{ opacity: 0.25; }} 100% {{ opacity: 1; }} }}
  @keyframes dim {{ 0%, {P(LOCK)} {{ opacity: 0; }} {P(LOCK + 0.4)}, {P(CLEAR)} {{ opacity: 1; }} {P(CLEAR + 0.4)}, 100% {{ opacity: 0; }} }}
  @keyframes lockIn {{ 0%, {P(LOCK + 0.2)} {{ opacity: 0; transform: scale(0.5); }} {P(LOCK + 0.45)} {{ opacity: 1; transform: scale(1.15); }} {P(LOCK + 0.6)}, {P(CLEAR)} {{ opacity: 1; transform: scale(1); }} {P(CLEAR + 0.3)}, 100% {{ opacity: 0; transform: scale(1); }} }}
  @keyframes lift {{ 0%, {P(OPEN)} {{ transform: translate(0px, 0px); }} {P(OPEN + 0.25)}, {P(CLEAR + 0.3)} {{ transform: translate(0px, -7px); }} {P(CLEAR + 0.35)}, 100% {{ transform: translate(0px, 0px); }} }}
  .carry {{ animation: carry {DUR}s cubic-bezier(.5,0,.3,1) infinite; }}
  .linkW {{ animation: pulse 0.7s ease-in-out infinite alternate; }}
  .dim {{ animation: dim {DUR}s linear infinite; }}
  .lock {{ animation: lockIn {DUR}s ease-out infinite; transform-origin: 502px 150px; }}
  .shackle {{ animation: lift {DUR}s ease-out infinite; transform-box: fill-box; }}
  {hide("wavesOn", LEAVE[0] + 0.2, BACK[1] - 0.1)}
  {hide("chipNear", LEAVE[0] + 0.7, BACK[1])}
  {vis("chipAway", LEAVE[0] + 0.7, BACK[1] + 0.3, 0.3)}
  {vis("count", COUNT, LOCK, 0.2)}
  {vis("n3", COUNT, COUNT + 0.5, 0.02)}
  {vis("n2", COUNT + 0.5, COUNT + 1.0, 0.02)}
  {vis("n1", COUNT + 1.0, LOCK, 0.02)}'''

    # The computer: a window at work, the phone's chip in the corner; the countdown; dimmed and locked.
    chip = lambda cls, dot, word: f'''<g class="{cls}">
    <rect x="388" y="104" width="{text_width(t["dev"] + " · " + word, 7.5, True) + 22:.1f}" height="16" rx="8" fill="#fff" stroke="{INK}" stroke-width="1.6"/>
    <circle cx="397" cy="112" r="3.5" fill="{dot}" stroke="{INK}" stroke-width="1"/>{text(404, 115, t["dev"] + " · " + word, 7.5, True)}
  </g>'''
    cw = max(text_width(t["locking"], 8.5, True), 40) + 24
    screen = f'''{window(400, 126, 160, 74, t["app"])}
    {bar(410, 148, 110, 6, LILAC, 1)}{bar(410, 160, 86, 6, LILAC, 1)}{bar(410, 172, 100, 6, LILAC, 1)}{bar(410, 184, 60, 6, LILAC, 1)}
    {chip("chipNear", GREEN, t["near"])}{chip("chipAway", RED, t["away"])}
    <g class="count">
      <rect x="{502 - cw / 2:.1f}" y="134" width="{cw:.1f}" height="58" rx="9" fill="#fff" stroke="{INK}" stroke-width="2.4"/>
      {text(502, 150, t["locking"], 8.5, True, color=SOFT, anchor="middle")}
      {"".join(f'<g class="n{n}">{text(502, 182, str(n), 26, True, anchor="middle")}</g>' for n in (3, 2, 1))}
    </g>
    <rect class="dim" x="360" y="80" width="290" height="160" fill="{INK}" opacity="0.6"/>
    <g class="dim"><rect x="360" y="80" width="290" height="160" fill="{INK}" opacity="0.6"/></g>
    <g class="lock">{padlock(502, 150, 1.25)}{text(502, 190, t["locked"], 9, True, color="#fff", anchor="middle")}</g>'''
    screen = screen.replace(f'<rect class="dim" x="360" y="80" width="290" height="160" fill="{INK}" opacity="0.6"/>\n', "")
    body = f'''{floor()}
{laptop(screen)}
<g class="carry">
  <g class="wavesOn"><g class="linkW">{waves(215, 204, 9)}</g></g>
  {phone(bar(170, 260, 90, 10, BLUE) + bar(170, 278, 60, 10, "#fff") + bar(170, 296, 76, 10, "#fff"))}
</g>'''
    return frame(t, body, css, DUR, titled, t["caps"])


write("lock", make)
