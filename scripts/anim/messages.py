# "Messages": an SMS arrives on the phone; on the computer the conversation has a badge, and opening
# it there clears the badge and the phone's notification; then a reply typed on the computer is sent
# and shows on the phone too.
# python3 scripts/anim/messages.py
from common import *

DUR = 10.0
T = {
    "en": dict(title="Messages", aria="An SMS arrives on the phone and is read on the computer, which clears it on the phone too; a reply typed on the computer shows on the phone",
               caps=("Read on the computer, read everywhere", "Reply from the keyboard"), app="Messages",
               who="Deniz", other="Alex", msg="Are you home?", reply="On my way!", sms="SMS"),
    "tr": dict(title="Mesajlar", aria="Telefona gelen SMS bilgisayarda okunur ve telefonda da okundu olur; bilgisayarda yazılan yanıt telefonda da görünür",
               caps=("Bilgisayarda okuyun, her yerde okunsun", "Klavyeden yanıtlayın"), app="Mesajlar",
               who="Deniz", other="Alex", msg="Evde misin?", reply="Yoldayım!", sms="SMS"),
}


def chat_icon(s=1.0):
    """A speech bubble centred at 0,0, about 16 wide at s=1."""
    return f'<g transform="scale({s})"><path d="M-8 -6 Q-8 -8 -6 -8 L6 -8 Q8 -8 8 -6 L8 3 Q8 5 6 5 L-2 5 L-6 9 L-5 5 L-6 5 Q-8 5 -8 3 Z" fill="{BLUE}" stroke="{INK}" stroke-width="1.8" stroke-linejoin="round"/></g>'


def bubble(x, y, s, size, fill, right=False):
    """A message bubble: its left edge at x (or its right edge, if `right`)."""
    w = text_width(s, size) + size * 1.6
    h = size * 2.1
    if right:
        x -= w
    return f'<g><rect x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" rx="{h/2:.1f}" fill="{fill}" stroke="{INK}" stroke-width="{size*0.2:.1f}"/>{text(x + size * 0.8, y + h * 0.7, s, size)}</g>'


def make(lang, titled):
    t = T[lang]
    p = lambda k, s: pct(k, 2, s, DUR)

    def show(cls, k, a, b=None, dy=0, ease="ease-out"):
        """.cls appears at a s into scene k (sliding from dy px) and goes at b (or stays)."""
        out = f"{p(k, b)} {{ opacity: 1; transform: translate(0px, 0px); }} {p(k, b + 0.25)}, 100% {{ opacity: 0; transform: translate(0px, 0px); }}" if b is not None else "100% { opacity: 1; transform: translate(0px, 0px); }"
        return (f"@keyframes {cls} {{ 0%, {p(k, a)} {{ opacity: 0; transform: translate(0px, {dy}px); }} {p(k, a + 0.25)} {{ opacity: 1; transform: translate(0px, 0px); }} {out} }}\n"
                f"  .{cls} {{ animation: {cls} {DUR}s {ease} infinite; }}")

    tw = text_width(t["reply"], 7.5)
    css = scenes(2, DUR) + "\n  " + "\n  ".join([
        show("pNote", 0, 0.5, 2.3, -14),
        show("cBadge", 0, 0.7, 2.1),
        show("conv", 0, 2.1),
        show("rowLit", 0, 2.0),
        show("typed", 1, 0.3, 2.0),
        show("sent", 1, 2.1, None, 6),
        show("pSent", 1, 2.6, None, 6),
        show("tick", 0, 2.3, None),
    ]) + f'''
  @keyframes ptr1 {{ 0%, {p(0, 0.9)} {{ transform: translate(590px, 196px) scale(1); }} {p(0, 1.85)} {{ transform: translate(436px, 132px) scale(1); }}
                    {p(0, 1.95)} {{ transform: translate(436px, 132px) scale(0.85); }} {p(0, 2.1)}, 100% {{ transform: translate(436px, 132px) scale(1); }} }}
  @keyframes ptr2 {{ 0%, {p(1, 0.8)} {{ transform: translate(560px, 150px) scale(1); }} {p(1, 1.75)} {{ transform: translate(598px, 189px) scale(1); }}
                    {p(1, 1.9)} {{ transform: translate(598px, 189px) scale(0.85); }} {p(1, 2.05)}, 100% {{ transform: translate(598px, 189px) scale(1); }} }}
  @keyframes type {{ 0%, {p(1, 0.4)} {{ transform: scaleX(1); }} {p(1, 1.5)}, 100% {{ transform: scaleX(0); }} }}
  @keyframes ping {{ 0%, {p(0, 0.5)} {{ opacity: 0; transform: scale(0.6); }} {p(0, 0.7)} {{ opacity: 1; transform: scale(1.25); }} {p(0, 0.9)}, {p(0, 2.1)} {{ opacity: 1; transform: scale(1); }} {p(0, 2.3)}, 100% {{ opacity: 0; transform: scale(1); }} }}
  .ptr1 {{ animation: ptr1 {DUR}s cubic-bezier(.45,0,.3,1) infinite; }}
  .ptr2 {{ animation: ptr2 {DUR}s cubic-bezier(.45,0,.3,1) infinite; }}
  .cover {{ animation: type {DUR}s steps({len(t["reply"])}) infinite; transform-origin: {478 + tw + 2:.1f}px 191px; }}
  .pBadge {{ animation: ping {DUR}s ease-out infinite; transform-origin: 264px 250px; }}'''

    # The messages window on the computer: the list of conversations on the left, the open one on the right.
    X, Y, W, H = 392, 106, 222, 98
    win = f'''{window(X, Y, W, H, t["app"])}
    <path d="M466 120 L466 204" stroke="{INK}" stroke-width="1.4"/>
    <rect class="rowLit" x="396" y="123" width="66" height="20" rx="4" fill="{BLUE}"/>
    <circle cx="405" cy="133" r="5.5" fill="{LILAC}" stroke="{INK}" stroke-width="1.4"/>{text(414, 131, t["who"], 7.5, True)}{bar(414, 134, 30, 4, LILAC, 0.8)}
    <g class="cBadge">{badge(456, 133, 1, 5.5)}</g>
    <circle cx="405" cy="157" r="5.5" fill="{LILAC}" stroke="{INK}" stroke-width="1.4"/>{text(414, 155, t["other"], 7.5, True)}{bar(414, 158, 24, 4, LILAC, 0.8)}
    {bar(398, 176, 60, 4, LILAC, 0.8)}{bar(398, 186, 44, 4, LILAC, 0.8)}'''
    conv_head = f'''{text(476, 131, t["who"], 8, True)}<path d="M470 136 L614 136" stroke="{GUIDE}" stroke-width="1"/>
    {bubble(476, 141, t["msg"], 7.5, LILAC)}'''
    inp = f'''<rect x="474" y="183" width="114" height="15" rx="7.5" fill="#fff" stroke="{INK}" stroke-width="1.4"/>
    <circle cx="600" cy="190.5" r="7" fill="{BLUE}" stroke="{INK}" stroke-width="1.4"/><path d="M597 190.5 L603 190.5 M600.5 187.5 L603 190.5 L600.5 193.5" stroke="{INK}" stroke-width="1.4" fill="none" stroke-linecap="round" stroke-linejoin="round"/>'''
    s1 = f'''<g class="s0">{win}
    <g class="conv">{conv_head}</g>
    <g class="ptr1">{pointer(0, 0, 0.8)}</g>
  </g>'''
    s2 = f'''<g class="s1">{win.replace('class="rowLit" ', '').replace('<g class="cBadge">', '<g opacity="0">')}
    {conv_head}
    {inp}
    <g class="typed">{text(480, 194, t["reply"], 7.5)}<rect class="cover" x="478" y="185" width="{tw + 4:.1f}" height="11" fill="#fff"/></g>
    <g class="sent">{bubble(606, 160, t["reply"], 7.5, BLUE, right=True)}</g>
    <g class="ptr2">{pointer(0, 0, 0.8)}</g>
  </g>'''

    # The phone: scene 1, its home with the SMS coming down; scene 2, the conversation.
    p1 = f'''<g class="s0">
    {bar(170, 300, 90, 10, BLUE)}{bar(170, 318, 60, 10, "#fff")}{bar(170, 336, 76, 10, "#fff")}
    <g class="pNote">
      <rect x="163" y="250" width="104" height="34" rx="7" fill="#fff" stroke="{INK}" stroke-width="2"/>
      <g transform="translate(176 266)">{chat_icon(0.85)}</g>
      {text(188, 263, t["who"], 7.6, True)}{text(250, 263, t["sms"], 6, color=SOFT)}
      {text(188, 276, t["msg"], 6.8, color=SOFT)}
      <g class="pBadge">{badge(264, 250, 1, 6)}</g>
    </g>
  </g>'''
    p2 = f'''<g class="s1">
    <rect x="158" y="232" width="114" height="26" fill="#fff"/><path d="M158 258 L272 258" stroke="{INK}" stroke-width="1.6"/>
    <circle cx="176" cy="245" r="6.5" fill="{LILAC}" stroke="{INK}" stroke-width="1.5"/>{text(188, 249, t["who"], 9, True)}
    {bubble(164, 268, t["msg"], 8.5, "#fff")}
    <g class="pSent">{bubble(266, 296, t["reply"], 8.5, BLUE, right=True)}</g>
  </g>'''
    body = f'''{floor()}
{laptop(s1 + s2)}
{phone(p1 + p2)}'''
    return frame(t, body, css, DUR, titled, t["caps"])


write("messages", make)
