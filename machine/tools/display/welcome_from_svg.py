#!/usr/bin/env python3
"""welcome_from_svg.py: draws the welcome picture (96 x 96, 16 levels of the icon color) from the vector cup tools/display/twemoji_hot_beverage.svg
and writes it in tools/display/icons_raw.h (the array ICON_WELCOME). Then run ./tools/display/compress_icons.sh and ./tools/display/render_screens.sh.

    python3 tools/display/welcome_from_svg.py

Needs Pillow and rsvg-convert (librsvg). The cup is the Twemoji "hot beverage" emoji (CC-BY 4.0, see the README), drawn in the
inks of the picture: the coffee 5, the rim, the handle and the saucer 10 (its side 7), the cup and the steam 15. It is drawn 8 times
bigger and averaged down: smooth edges, no jagged contour. It fills the picture, like the one it replaced (made on R3 from a PNG
with 4 levels).
"""
import os, re, subprocess, sys, tempfile
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
RAW = os.path.join(HERE, "icons_raw.h")
SVG = os.path.join(HERE, "twemoji_hot_beverage.svg")
SIZE = 96          # ICON_WELCOME_WIDTH / HEIGHT
SUPER = 8          # drawn this many times bigger

# the colors of the emoji -> the ink (levels 0..15 of the icon color) they get
LEVEL = {"#99AAB5": 7, "#CCD6DD": 10, "#F5F8FA": 15, "#8A4B38": 5, "#D99E82": 15}

def main():
    svg = open(SVG).read()
    for color, level in LEVEL.items():
        grey = "#%02X%02X%02X" % ((round(level / 15 * 255),) * 3)
        svg = re.sub(color, grey, svg, flags=re.I)

    side = SIZE * SUPER
    with tempfile.TemporaryDirectory() as tmp:
        svg_path, png_path = os.path.join(tmp, "cup.svg"), os.path.join(tmp, "cup.png")
        open(svg_path, "w").write(svg.replace("<svg ", '<svg width="%d" height="%d" ' % (side, side), 1))
        subprocess.run(["rsvg-convert", "-w", str(side), "-h", str(side), "-b", "black", svg_path, "-o", png_path], check=True)
        grey = Image.open(png_path).convert("L").resize((SIZE, SIZE), Image.BOX)

    levels = [round(v / 255 * 15) for v in grey.tobytes()]
    packed = [(levels[2 * i] << 4) | levels[2 * i + 1] for i in range(len(levels) // 2)]
    lines = "\n".join("  " + ", ".join("0x%02X" % b for b in packed[i:i + 12]) + "," for i in range(0, len(packed), 12))

    text = open(RAW).read()
    text, count = re.subn(r"(const uint8_t ICON_WELCOME\[\] PROGMEM = \{)(.*?)(\};)", lambda m: m.group(1) + "\n" + lines + "\n" + m.group(3), text, flags=re.S)
    if count != 1:
        sys.exit("ICON_WELCOME not found in icons_raw.h")
    open(RAW, "w").write(text)
    print("ICON_WELCOME written (%d x %d)" % (SIZE, SIZE))

main()
