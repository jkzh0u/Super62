#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# The Super62 start screen's badge: a pixel figure jumping with a C62 held
# up, in front of a Toronto skyline at night, in a rounded square. Drawn
# here at 36 x 36 and written as openrtx/include/ui/splash_badge.h (one
# palette index a pixel); the radio shows it at 2x (ui_main.c).
#
# Usage: scripts/c62/splash_badge.py [--show]
#   --show  also print the badge as text, a letter a colour

import os
import sys

N = 36

# name: (letter, r, g, b); index 0 is "nothing" (the screen's black)
PALETTE = [
    ("none",    ".", 0, 0, 0),
    ("rim",     "o", 110, 190, 255),  # Badge outline, waves, speed lines
    ("sky0",    "1", 8, 18, 52),      # Sky, darkest at the top
    ("sky1",    "2", 14, 34, 88),
    ("sky2",    "3", 24, 60, 136),
    ("glow",    "g", 40, 92, 178),    # The glow behind the figure
    ("city",    "c", 6, 12, 36),      # Buildings
    ("cityHi",  "d", 18, 32, 74),     # Lit edges of the buildings
    ("window",  "w", 120, 190, 255),
    ("skin",    "f", 240, 192, 150),
    ("hair",    "h", 44, 28, 22),
    ("shirt",   "s", 236, 242, 252),
    ("shade",   "t", 170, 188, 214),  # Shirt in shadow
    ("pants",   "p", 104, 116, 150),
    ("shoe",    "b", 230, 236, 246),
    ("radio",   "k", 16, 16, 20),
    ("lcd",     "l", 90, 200, 250),
    ("green",   "G", 60, 210, 90),
    ("red",     "R", 235, 60, 60),
    ("ant",     "a", 70, 70, 80),     # Antenna, knob
]
IDX = {p[0]: i for i, p in enumerate(PALETTE)}
BY_LETTER = {p[1]: i for i, p in enumerate(PALETTE)}

img = [[0] * N for _ in range(N)]


def put(x, y, name):
    if 0 <= x < N and 0 <= y < N and inside(x, y):
        img[y][x] = IDX[name]


def inside(x, y):
    """The rounded square, corners cut as a radius-4 arc"""
    r = 4
    cx = min(max(x, r), N - 1 - r)
    cy = min(max(y, r), N - 1 - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r + 1


# Sky in bands, with a soft glow behind the figure
for y in range(N):
    for x in range(N):
        if not inside(x, y):
            continue
        band = "sky0" if y < 11 else "sky1" if y < 19 else "sky2"
        if (x - 15) ** 2 + (y - 17) ** 2 <= 11 ** 2:
            band = "glow" if y >= 9 else "sky1"
        put(x, y, band)

# Stars
for x, y in [(4, 4), (9, 7), (25, 4), (31, 9), (6, 12), (21, 2), (33, 15)]:
    put(x, y, "window")

# Skyline: (left, width, top) of each building, in front of the glow
buildings = [(1, 4, 25), (5, 3, 22), (8, 5, 27), (13, 3, 24),
             (16, 4, 26), (20, 3, 21), (23, 4, 25), (31, 4, 23)]
for left, w, top in buildings:
    for x in range(left, left + w):
        for y in range(top, N):
            put(x, y, "city")
    for y in range(top, N):
        put(left, y, "cityHi")
    for y in range(top + 2, N - 3, 2):
        for x in range(left + 1, left + w - 1, 2):
            if (x * 7 + y * 3) % 5 < 2:
                put(x, y, "window")

# The tower: a thin shaft, the pod, the spire
TX = 28
for y in range(6, N):
    put(TX, y, "cityHi")
for y in range(14, N):
    put(TX - 1, y, "city")
    put(TX + 1, y, "city") if y > 24 else None
for x in range(TX - 2, TX + 3):
    put(x, 15, "cityHi")
    put(x, 16, "cityHi")
put(TX - 3, 16, "city")
put(TX + 3, 16, "city")
put(TX, 11, "window")
put(TX, 6, "window")  # Light at the top

# Ground
for x in range(N):
    for y in (N - 3, N - 2):
        put(x, y, "city")

# The figure, jumping, the radio held up in the right hand. The C62: a
# black body, the antenna on the left, the knob on the right, the blue
# screen, the green and red keys
FIGURE = """
...a.......
...a.......
...a....a..
...kkkkkkk.
...klllllk.
...klllllk.
...klllllk.
...kkkkkkk.
...kGkkkRk.
...kkkkkkk.
...kkkkkkk.
......ff...
......ff...
..hhhh.ff..
.hhhhhhff..
.hhffff.f..
.hfkfkf.f..
..fffff.f..
...ff.sss..
.sssssssts.
ff.ssssst..
f..ssssst..
...ssssss..
...pppppp..
..pp...pp..
.pp.....pp.
bb.......bb
"""
rows = [r for r in FIGURE.strip("\n").split("\n")]
FX, FY = 9, 3
for j, row in enumerate(rows):
    for i, ch in enumerate(row):
        if ch != ".":
            img[FY + j][FX + i] = BY_LETTER[ch]

# Radio waves either side of the antenna top, and speed lines behind
ax, ay = FX + 3, FY
for dx, dy in [(-2, 1), (-3, 2), (-3, 3), (-2, 4), (2, 1), (3, 2), (3, 3),
               (2, 4)]:
    put(ax + dx, ay + dy, "rim")
for x0, y0, n in [(3, 22, 4), (2, 25, 5), (4, 28, 3)]:
    for x in range(x0, x0 + n):
        put(x, y0, "rim")

# The outline: inside pixels next to the outside
edge = []
for y in range(N):
    for x in range(N):
        if inside(x, y) and any(not inside(x + dx, y + dy)
                                for dx, dy in ((1, 0), (-1, 0), (0, 1),
                                               (0, -1))):
            edge.append((x, y))
for x, y in edge:
    put(x, y, "rim")

if "--show" in sys.argv:
    for row in img:
        print("".join(PALETTE[v][1] for v in row))

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
out = os.path.join(root, "openrtx", "include", "ui", "splash_badge.h")
# The header's own licence lines, not this file's
# REUSE-IgnoreStart
with open(out, "w") as f:
    f.write("/*\n"
            " * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors\n"
            " *\n"
            " * SPDX-License-Identifier: GPL-3.0-or-later\n"
            # REUSE-IgnoreEnd
            " */\n\n"
            "/* Written by scripts/c62/splash_badge.py: edit that, not this */\n\n"
            "#ifndef SPLASH_BADGE_H\n#define SPLASH_BADGE_H\n\n"
            "#include <stdint.h>\n\n"
            f"#define SPLASH_BADGE_SIZE {N}\n\n"
            "/* Colours: r, g, b; index 0 is not drawn */\n"
            "static const uint8_t splashBadgePalette[][3] = {\n")
    for name, _, r, g, b in PALETTE:
        f.write(f"    {{ {r}, {g}, {b} }}, /* {name} */\n")
    f.write("};\n\n"
            "/* A palette index a pixel, row by row */\n"
            "static const uint8_t splashBadge[SPLASH_BADGE_SIZE]"
            "[SPLASH_BADGE_SIZE] = {\n")
    for row in img:
        f.write("    { " + ", ".join(str(v) for v in row) + " },\n")
    f.write("};\n\n#endif /* SPLASH_BADGE_H */\n")
print("wrote", os.path.normpath(out))
