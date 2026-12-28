#!/usr/bin/env python3
# Generates src/user/display/Fonts.h: the anti-aliased fonts of the screen, from Poppins Bold.
#
#   usage: python3 tools/display/generate_fonts.py <Poppins-Bold.ttf> [output (default src/user/display/Fonts.h)]
#
# The font is Poppins Bold (SIL Open Font License 1.1, https://github.com/google/fonts/tree/main/ofl/poppins). The TTF file is
# not part of the repository: download it from
#   https://github.com/google/fonts/raw/main/ofl/poppins/Poppins-Bold.ttf
# Needs Python 3 with Pillow (with FreeType).
#
# Each glyph is a mask of 4 bits per pixel (16 levels of opacity, as the icons of tools/display/icons_raw.h): 0 = background, 15 = full color,
# 2 pixels per byte, the first pixel of a byte in the high bits, the pixels row after row. The glyphs are drawn 8 times larger,
# reduced by the mean of 8 x 8 pixels, then the opacity is rounded to 16 levels. The sizes are those of the pixel
# fonts the screen first had, reduced to 88 % to leave room inside the progress arc (the height of the ink of a digit: 41 px large,
# 26 px small; of the "l" of the units: 22 px; of the capitals of the tags: 13 px; of the capitals of "ERR": 26 and 40 px).
# The structure is the one of Adafruit GFX (GFXfont / GFXglyph); DisplayText.cpp reads the masks itself (the library draws 1 bit fonts).
#
# The codes of the characters are the ones of the previous fonts (see the comments of the tables): the glyphs start at '0'.
import sys
from PIL import Image, ImageDraw, ImageFont

SS = 8             # the glyphs are drawn SS times larger, then reduced
LEVELS = 16        # 4 bits per pixel
TAG_TRACKING = 0.62  # px taken off the advance of every letter of the tags (the letters of Poppins Bold are a bit wide here)

DIGIT_CELL_SMALL = 23   # the cells of Layout.h: no digit may go beyond its cell
DIGIT_CELL_LARGE = 34


class Face:
    """Poppins Bold at the pixel size that gives an ink height to a reference character, or at the size em (px)."""

    def __init__(self, path, reference="", target_height=0, em=0):
        self.path = path
        lo, hi = 8, 1200
        if em:
            lo = hi = em * SS
        while lo < hi:   # the smallest size (in 1/SS px) whose ink is target_height px high
            mid = (lo + hi) // 2
            box = ImageFont.truetype(path, mid).getbbox(reference, anchor="ls")
            if box[3] - box[1] < target_height * SS:
                lo = mid + 1
            else:
                hi = mid
        self.size = lo
        self.font = ImageFont.truetype(path, lo)

    def advance(self, ch):
        return self.font.getlength(ch) / SS


class Glyph:
    def __init__(self, levels, width, height, advance, x_offset, y_offset):
        self.levels = levels          # width * height values 0..15, row after row
        self.width, self.height = width, height
        self.advance = advance
        self.x_offset, self.y_offset = x_offset, y_offset


def reduce_to_levels(big, width, height):
    """The picture drawn SS times larger -> the levels 0..15 of width x height pixels."""
    small = big.resize((width, height), Image.BOX)
    return [int(round(v / 255 * (LEVELS - 1))) for v in small.getdata()]


def glyph_from_font(face, ch, tracking=0.0):
    """The character ch of the face, in the smallest box of whole pixels around its ink."""
    left, top, right, bottom = face.font.getbbox(ch, anchor="ls")
    x0, y0 = left // SS, top // SS                       # whole pixels around the ink (floor)
    x1, y1 = -(-right // SS), -(-bottom // SS)          # (ceil)
    width, height = x1 - x0, y1 - y0
    big = Image.new("L", (width * SS, height * SS), 0)
    ImageDraw.Draw(big).text((-x0 * SS, -y0 * SS), ch, font=face.font, fill=255, anchor="ls")
    advance = int(round(face.advance(ch) - tracking))
    return Glyph(reduce_to_levels(big, width, height), width, height, advance, x0, y0)


def disc(diameter, box_width, box_height, x_offset, y_offset, advance):
    """A filled disc, in a box (the decimal point, the dot of the heater)."""
    big = Image.new("L", (box_width * SS, box_height * SS), 0)
    cx, cy = box_width * SS / 2, box_height * SS / 2
    r = diameter * SS / 2
    ImageDraw.Draw(big).ellipse((cx - r, cy - r, cx + r, cy + r), fill=255)
    return Glyph(reduce_to_levels(big, box_width, box_height), box_width, box_height, advance, x_offset, y_offset)


def ring(outer, inner, box, x_offset, y_offset, advance):
    """A ring (the degree sign), centered in a square box."""
    big = Image.new("L", (box * SS, box * SS), 0)
    c = box * SS / 2
    d = ImageDraw.Draw(big)
    d.ellipse((c - outer * SS / 2, c - outer * SS / 2, c + outer * SS / 2, c + outer * SS / 2), fill=255)
    d.ellipse((c - inner * SS / 2, c - inner * SS / 2, c + inner * SS / 2, c + inner * SS / 2), fill=0)
    return Glyph(reduce_to_levels(big, box, box), box, box, advance, x_offset, y_offset)


def bar(width, height, y_offset, advance):
    """A horizontal bar (the minus of a negative weight), its top y_offset above the baseline (negative), 1 px in."""
    return Glyph([LEVELS - 1] * (width * height), width, height, advance, 1, y_offset)


def crop_to_cell(g, cell):
    """A digit is drawn as a block of the width of its cell, centered by its advance (as DisplayText.cpp does, with the C division that
    rounds toward zero): the columns of ink that would go beyond the cell (1 or 2 columns at most: the digits of Poppins Bold are
    wider than the old ones) are cut, so that two digits never overlap and the block of a digit can be replaced alone."""
    left = g.x_offset + int((cell - g.advance) / 2)
    cut_left = max(0, -left)
    cut_right = max(0, left + g.width - cell)
    if cut_left or cut_right:
        rows = [g.levels[r * g.width:(r + 1) * g.width][cut_left:g.width - cut_right] for r in range(g.height)]
        g.levels = [v for row in rows for v in row]
        g.width -= cut_left + cut_right
        g.x_offset += cut_left
        sys.stderr.write("digit cell %d: cut %d + %d columns\n" % (cell, cut_left, cut_right))


def cut_tail(g, rows):
    """Keeps at most this many rows under the baseline (what is cut is the faint end of the tail of a "p"), and none for a letter without
    a tail (what is cut is the 1/8 px by which the foot of a round letter goes under the baseline)."""
    if g.y_offset + g.height <= 1:
        rows = 0
    g.height = min(g.height, rows - g.y_offset)
    g.levels = g.levels[:g.width * g.height]


def name_glyphs(face):
    """The characters of the short names of the profiles, at their ASCII codes from '0' to 'z' (the fonts start at '0': see glyphOf()
    of DisplayText.h); '@' is the space, ':' is the slash ('/' comes before '0'), the other codes between them have no glyph."""
    glyphs, names = [], []
    for code in range(0x30, 0x7B):
        ch = chr(code)
        if ch.isalnum():
            glyphs.append(glyph_from_font(face, ch))
            names.append("'%s'" % ch)
        elif ch == ":":
            glyphs.append(glyph_from_font(face, "/"))
            names.append("':' = slash")
        elif ch == "@":
            glyphs.append(Glyph([], 0, 0, int(round(face.advance(" "))), 0, 0))
            names.append("'@' = space")
        else:
            glyphs.append(Glyph([], 0, 0, 0, 0, 0))
            names.append("(none)")
    return glyphs, names


def pack(glyphs):
    """The masks of the glyphs: bytes of 2 pixels, every glyph starting on a byte."""
    data, offsets = [], []
    for g in glyphs:
        offsets.append(len(data))
        for i in range(0, len(g.levels), 2):
            pair = g.levels[i:i + 2] + [0] * (2 - len(g.levels[i:i + 2]))
            data.append((pair[0] << 4) | pair[1])
    return data, offsets


def write_font(out, name, first_code, glyphs, names, y_advance, comment):
    data, offsets = pack(glyphs)
    out.write("// %s\n" % comment)
    out.write("inline const uint8_t %sBitmaps[] PROGMEM = {\n" % name)
    for i in range(0, len(data), 12):
        out.write("  " + ", ".join("0x%02X" % b for b in data[i:i + 12]) + ",\n")
    out.write("};\n\n")
    out.write("inline const GFXglyph %sGlyphs[] PROGMEM = {\n" % name)
    for i, g in enumerate(glyphs):
        out.write("  { %d, %d, %d, %d, %d, %d }, // 0x%02X %s\n" %
                  (offsets[i], g.width, g.height, g.advance, g.x_offset, g.y_offset, first_code + i, names[i]))
    out.write("};\n\n")
    out.write("inline const GFXfont %s PROGMEM = {(uint8_t *)%sBitmaps, (GFXglyph *)%sGlyphs, 0x%02X, 0x%02X, %d};\n\n" %
              (name, name, name, first_code, first_code + len(glyphs) - 1, y_advance))


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    path = sys.argv[1]
    target = sys.argv[2] if len(sys.argv) > 2 else "src/user/display/Fonts.h"

    large = Face(path, "0", 41)
    small = Face(path, "0", 26)
    unit = Face(path, "l", 22)
    slash = Face(path, "/", 18)
    slash_large = Face(path, "/", 32)   # between two large digits
    tag = Face(path, "E", 13)
    err_small = Face(path, "E", 26)
    err_large = Face(path, "E", 40)
    name = Face(path, "0", 22)   # the short names of the profiles: a little smaller than the small digits, so that 6 or 7 letters fit
    top_name = Face(path, em=12)
    drop = Face(path, em=13)          # the level of the tank inside the drop...
    drop_100 = Face(path, em=10)      # ...and "100", three digits in the same place
    mini = Face(path, "0", 16)        # the pressure and temperature rows of an extraction (mockup validated by the user 2026-12-06)
    mini_unit = Face(path, "b", 12)   # their units, "bar" and "C"

    digits_large = [glyph_from_font(large, c) for c in "0123456789"]
    digits_small = [glyph_from_font(small, c) for c in "0123456789"]
    # The decimal point (code ':' after the digits): a disc that sits on the baseline, in the cell of the old one (6 px)
    point = disc(4.8, 5, 5, 0, -5, 5)
    for g in digits_large:
        crop_to_cell(g, DIGIT_CELL_LARGE)
    for g in digits_small:
        crop_to_cell(g, DIGIT_CELL_SMALL)

    # The minus of a negative weight (code ';'), at half the height of the digits; the large font has no point: its ':' is a copy. Its '<' is
    # the slash of the steps of a utility, "3/5"
    point_and_minus = [point, bar(11, 5, -15, 13)]
    large_extra = [disc(4.8, 5, 5, 0, -5, 5), bar(16, 7, -24, 18), glyph_from_font(slash_large, "/")]

    # Units: C l m s, then the degree sign and the dot of the heater (both centered on the cursor), then the slash of "ml/s"
    units = [glyph_from_font(unit, c) for c in "Clms"]
    units.append(ring(8, 4.4, 9, -4, -4, 9))        # '4' degree sign: ring of 2 px, 9 px wide, centered on the cursor
    units.append(disc(6.2, 7, 7, -3, -3, 7))          # '5' heater dot: disc of 7 px, centered on the cursor
    units.append(glyph_from_font(slash, "/"))       # '6' slash of "ml/s"
    units.append(glyph_from_font(unit, "g"))        # '7' g: the volume of an extraction weighed by the scale
    units.append(glyph_from_font(unit, "%"))        # '8' percent: the battery of the scale
    units += [glyph_from_font(unit, c) for c in "bar"]   # '9' ':' ';' = b a r: the pressure a profile holds, in the settings mode

    # Tags: the 17 letters of the words PRE WAIT LIMIT FLUSH CAL STEAM COOLDOWN (and N, M...)
    tag_letters = "PREWAITFLUSHMCO"
    tags = [glyph_from_font(tag, c, TAG_TRACKING) for c in tag_letters]

    errs = [glyph_from_font(err_small, c) for c in "ER"]
    errl = [glyph_from_font(err_large, c) for c in "ER"]

    # The words of the pre-infusion setting, "Off" and "Auto": the size of the small digits (on their baseline), only their 6 letters
    word_letters = "OfAuto"
    words = [glyph_from_font(small, c) for c in word_letters]

    # The short names of the profiles (asked by the user 2026-12-06: chosen with the encoder at rest), 22 px digits
    large_names, name_names = name_glyphs(name)
    # The same characters, small (12 px, validated by the user on a picture 2026-12-23): the name of the profile in use at the top of the main
    # screen, and the lines over a past coffee, with ';' = the '#' of its number. The tails are 3 rows at most: the next one belongs to the
    # row under the name (UNDER_NAME_Y in Layout.h). Without a tail nothing is under the baseline.
    top_names, top_name_names = name_glyphs(top_name)
    top_names[ord(";") - 0x30] = glyph_from_font(top_name, "#")
    top_name_names[ord(";") - 0x30] = "';' = #"
    levels = [glyph_from_font(drop, c) for c in "0123456789"] + [glyph_from_font(drop_100, c) for c in "10"]
    for g in levels:
        cut_tail(g, 0)   # (the foot of a round digit: the outline of the drop is close under it)
    for g in top_names:
        cut_tail(g, 3)

    # A pressure, "9.2 bar" in 16 px digits: over the graph of an extraction, on the steaming screen. The C is drawn by nothing (it was the one of
    # the small temperature row, removed on 2026-12-26).
    # '0'..'9', ':' = decimal point, ';' = minus, '<' = b, '=' = a, '>' = r, '?' = C, '@' = degree sign (centered on the cursor)
    minis = [glyph_from_font(mini, c) for c in "0123456789"]
    minis += [disc(3.4, 4, 4, 0, -4, 4), bar(8, 3, -9, 10)]
    minis += [glyph_from_font(mini_unit, c) for c in "barC"]
    minis.append(ring(6, 3.2, 7, -3, -3, 7))
    # 'A' = an empty strut of the height of the row: put first in a text, it makes putText() paint the background over the whole height
    # (a row drawn over the last one leaves nothing of a taller digit)
    minis.append(Glyph([0] * 18, 1, 18, 0, 0, -17))

    with open(target, "w", newline="\n") as out:
        out.write("// Auto-generated by tools/display/generate_fonts.py - do not edit.\n")
        out.write("// Poppins Bold (SIL Open Font License 1.1), anti-aliased: masks of 4 bits per pixel, 2 pixels per byte (the first pixel\n")
        out.write("// in the high bits, row after row), 0 = background ... 15 = full color, as the icons of Layout.h.\n")
        out.write("// The glyph tables are those of Adafruit GFX (offset of the mask in bytes, width, height, advance, xOffset, yOffset).\n")
        out.write("#pragma once\n#include <Adafruit_GFX.h>\n\n")
        write_font(out, "FontSmall", 0x30, digits_small + point_and_minus,
                   list("0123456789") + ["':' = decimal point (a disc on the baseline)", "';' = minus"],
                   small.size // SS, "Digits 0-9, small size (the ink of a digit is 26 px high), the decimal point and the minus")
        write_font(out, "FontLarge", 0x30, digits_large + large_extra, list("0123456789") + ["':' = point (not used)", "';' = minus", "'<' = slash"],
                   large.size // SS, "Digits 0-9, large size (41 px high), the minus and the slash")
        write_font(out, "FontUnit", 0x30, units,
                   ["'0' = C", "'1' = l", "'2' = m", "'3' = s", "'4' = degree sign, centered on the cursor",
                    "'5' = dot of the heater, centered on the cursor", "'6' = slash of \"ml/s\"", "'7' = g", "'8' = percent",
                    "'9' = b", "':' = a", "';' = r"],
                   unit.size // SS, "Units: C, l, m, s (the \"l\" is 22 px high), the degree sign, the dot of the heater, the slash, g, percent and the letters of \"bar\"")
        out.write('// Phase tag of the duration ("PRE", "WAIT", "FLUSH"...) and "PROFILE": 13 px capitals, only the 15 letters needed.\n')
        out.write("// The letters use the consecutive codes '0'..'>' instead of their ASCII codes, so the glyph table has 15 entries:\n")
        out.write('// \'0\'=P \'1\'=R \'2\'=E \'3\'=W \'4\'=A \'5\'=I \'6\'=T \'7\'=F \'8\'=L \'9\'=U \':\'=S \';\'=H \'<\'=M \'=\'=C \'>\'=O (mode letter in the drop: "4" = A,\n')
        out.write('// "<" = M; "=48" = CAL).   "PRE" = "012"   "WAIT" = "3456"   "FLUSH" = "789:;"   "LIMIT" = "85<56"   "PROFILE" = "01>7582"\n')
        out.write('// The advance of each letter is 0.62 px shorter than the one of the font, so that the words stay compact.\n')
        write_font(out, "FontTag", 0x30, tags, ["'%s'" % c for c in tag_letters], tag.size // SS,
                   "Tag letters")
        write_font(out, "FontErrorSmall", 0x30, errs, ["'0' = E", "'1' = R"], err_small.size // SS,
                   "\"ERR\" of a probe fault: 26 px capitals (E = '0', R = '1')")
        write_font(out, "FontErrorLarge", 0x30, errl, ["'0' = E", "'1' = R"], err_large.size // SS,
                   "\"ERR\" of a probe fault in the steaming mode: 40 px capitals (E = '0', R = '1')")
        out.write('// The words of the pre-infusion setting, at the size of the small digits: \'0\'=O \'1\'=f \'2\'=A \'3\'=u \'4\'=t \'5\'=o\n')
        out.write('// "Off" = "011"   "Auto" = "2345"\n')
        write_font(out, "FontWord", 0x30, words, ["'%s'" % c for c in word_letters], small.size // SS,
                   "Letters of \"Off\" and \"Auto\"")
        write_font(out, "FontName", 0x30, large_names, name_names, name.size // SS,
                   "The short names of the profiles: 0-9 A-Z a-z at their ASCII codes, '@' = space, 22 px digits")
        write_font(out, "FontMini", 0x30, minis,
                   list("0123456789") + ["':' = decimal point", "';' = minus", "'<' = b", "'=' = a", "'>' = r", "'?' = C",
                                         "'@' = degree sign, centered on the cursor", "'A' = strut (empty, the height of the row)"],
                   mini.size // SS, "The pressure and temperature rows of an extraction: 16 px digits, the point, the minus, b a r C and the degree sign")

        write_font(out, "FontDrop", 0x30, levels,
                   list("0123456789") + ["':' = the 1 of 100", "';' = the 0 of 100"], drop.size // SS,
                   "The level of the tank inside the drop: digits of 13 px; 100 is \":;;\", in 10 px")
        write_font(out, "FontTopName", 0x30, top_names, top_name_names, top_name.size // SS,
                   "The lines at the top of the screen: the codes of FontName and ';' = #, 12 px")

    # What the layout needs to know
    def width(glyphs, text, first=0x30):
        return sum(glyphs[ord(c) - first].advance for c in text)
    sys.stderr.write("written %s\n" % target)
    sys.stderr.write("tag widths (advance): PRE %d LIMIT %d WAIT %d FLUSH %d STEAM %d CAL %d\n" % (
        width(tags, "012"), width(tags, "85<56"), width(tags, "3456"), width(tags, "789:;"), width(tags, ":624<"), width(tags, "=48")))
    sys.stderr.write("ERR advance: small %d, large %d\n" % (width(errs, "011"), width(errl, "011")))
    sys.stderr.write("word widths (advance): Off %d Auto %d\n" % (width(words, "011"), width(words, "2345")))
    sys.stderr.write("name widths (advance): Ascaso %d Adaptive %d WWWWWWWW %d\n" % (
        width(large_names, "Ascaso"), width(large_names, "Adaptive"), width(large_names, "WWWWWWWW")))


main()
