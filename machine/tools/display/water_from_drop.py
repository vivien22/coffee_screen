#!/usr/bin/env python3
"""ICON_WATER of tools/display/icons_raw.h, the water that fills the drop: the inside of ICON_DROP less a gap of GAP px all around, the
one between the outline and the mercury of the thermometer (asked by the user 2026-12-23).

    python3 tools/display/water_from_drop.py    prints the icon and its place in the drop: paste them in icons_raw.h and in Layout.h
                                                (DROP_WATER_X / Y), then run ./tools/display/compress_icons.sh

The outline is the contour of ICON_DROP at half its opacity, rebuilt at SS times the resolution. Standard library only.
"""
import os
import re

GAP = 2.7
SS = 8
WIDTH, HEIGHT = 31, 40   # ICON_DROP

source = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "icons_raw.h")).read()
data = source[source.index("ICON_DROP[]"):]
levels = [int(digit, 16) for byte in re.findall(r"0x([0-9A-F]{2})", data[:data.index("};")]) for digit in byte]


def level(x, y):
    return levels[y * WIDTH + x] if 0 <= x < WIDTH and 0 <= y < HEIGHT else 0


def opacity(x, y):
    """Between the middles of the pixels, in pixels"""
    x, y = x - 0.5, y - 0.5
    left, top = int(x // 1), int(y // 1)
    u, v = x - left, y - top
    return ((level(left, top) * (1 - u) + level(left + 1, top) * u) * (1 - v) +
            (level(left, top + 1) * (1 - u) + level(left + 1, top + 1) * u) * v)


line = {(x, y) for y in range(HEIGHT * SS) for x in range(WIDTH * SS) if opacity((x + 0.5) / SS, (y + 0.5) / SS) > 7.5}

# The inside: what is reached from a point of it without crossing the line, whose points next to it are its edge
inside, edge = {(15 * SS, 25 * SS)}, set()
todo = list(inside)
while todo:
    x, y = todo.pop()
    for point in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
        if point in line:
            edge.add(point)
        elif point not in inside:
            inside.add(point)
            todo.append(point)

reach = int(GAP * SS)
disc = [(dx, dy) for dy in range(-reach, reach + 1) for dx in range(-reach, reach + 1) if dx * dx + dy * dy <= (GAP * SS) ** 2]
for x, y in edge:
    inside.difference_update((x + dx, y + dy) for dx, dy in disc)

mask = [[0] * WIDTH for _ in range(HEIGHT)]
for x, y in inside:
    mask[y // SS][x // SS] += 1
mask = [[round(count * 15 / SS ** 2) for count in row] for row in mask]

rows = [y for y in range(HEIGHT) if any(mask[y])]
columns = [x for x in range(WIDTH) if any(row[x] for row in mask)]
pixels = [mask[y][x] for y in range(rows[0], rows[-1] + 1) for x in range(columns[0], columns[-1] + 1)]
pixels += [0] * (len(pixels) % 2)
data = ["0x%X%X" % pair for pair in zip(pixels[::2], pixels[1::2])]
print("// The water in the drop (tools/display/water_from_drop.py): the inside of the drop, %.1f px from its outline. Its place in the drop is\n"
      "// %d, %d (DROP_WATER_X / Y in Layout.h)" % (GAP, columns[0], rows[0]))
print("#define ICON_WATER_WIDTH %d\n#define ICON_WATER_HEIGHT %d" % (columns[-1] - columns[0] + 1, rows[-1] - rows[0] + 1))
print("const uint8_t ICON_WATER[] PROGMEM = {")
for i in range(0, len(data), 12):
    print("  " + ", ".join(data[i:i + 12]) + ",")
print("};")
