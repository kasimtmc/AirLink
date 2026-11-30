# The same animations in a cartoon style: a warm beige ground, thick dark outlines, flat bright
# colours. Written apart from the sketches:
#   AirLink_Assets/anim-toon/<name>(.tr).svg and site/img/toon/<name>(.tr).svg
# python3 scripts/anim/toon.py [name ...]
import importlib, os, re, sys
import common

OUT = "#2a1f3d"
MAP = {  # the sketch's palette → the cartoon's
    "#24357a": OUT, "#c2e1fb": "#8fdcd5", "#a9d3f7": "#5cc9c0", "#dfe3f6": "#ffd6a5", "#b9c3e6": "#d8c3a5",
    "#5fc777": "#4dbb5f", "#f28b82": "#ef5b4c", "#4b5ba3": "#7a4e6e", "#a9d3f7": "#5cc9c0", "#7fb4f0": "#3fb6e8",
}
GROUND, CREAM = "#efe6da", "#fffaf0"

NAMES = ["fling", "transfers", "phonefiles", "sync", "remote", "gamepad", "messages", "calls", "alerts", "lock", "screen", "cloud", "clipboard", "tray"]


def recolour(svg):
    svg = svg.replace('rx="24" fill="#ffffff"', f'rx="24" fill="{GROUND}"')
    for a, b in MAP.items():
        svg = re.sub(re.escape(a), b, svg, flags=re.I)
    svg = re.sub(r'(fill[:=]\s*"?)(#fff(?:fff)?)\b', lambda m: m.group(1) + CREAM, svg, flags=re.I)
    svg = svg.replace(f'rx="24" fill="{CREAM}"', f'rx="24" fill="{GROUND}"')
    # Thicker outlines, as a cartoon's.
    svg = re.sub(r'stroke-width="([\d.]+)"', lambda m: f'stroke-width="{float(m.group(1)) * 1.3:.2f}"', svg)
    svg = re.sub(r'stroke-width:\s*([\d.]+)', lambda m: f'stroke-width: {float(m.group(1)) * 1.3:.2f}', svg)
    return svg


# ---- Making them ----------------------------------------------------------------------------

def make_toon(name, lang, titled, make):
    svg = recolour(make(lang, titled))
    return svg


def main(names):
    made = {}
    common.write = lambda name, make: made.__setitem__(name, make)  # (collect, don't write the sketches)
    here = os.path.dirname(os.path.abspath(__file__))
    sys.path.insert(0, here)
    os.makedirs(f"{common.ROOT}/AirLink_Assets/anim-toon", exist_ok=True)
    os.makedirs(f"{common.ROOT}/site/img/toon", exist_ok=True)
    for name in names:
        module = importlib.import_module(name)
        if name == "fling":
            made[name] = module.svg
    for name in names:
        for lang in ("en", "tr"):
            sfx = "" if lang == "en" else ".tr"
            open(f"{common.ROOT}/AirLink_Assets/anim-toon/{name}{sfx}.svg", "w").write(make_toon(name, lang, True, made[name]))
            open(f"{common.ROOT}/site/img/toon/{name}{sfx}.svg", "w").write(make_toon(name, lang, False, made[name]))
    print("made", ", ".join(names))


if __name__ == "__main__":
    main(sys.argv[1:] or NAMES)
