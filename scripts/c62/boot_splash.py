#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""The boot splash's art (CONFIG_BOOT_SPLASH_MAP): a transit map with a
split-flap sign. Edit here, then run (needs Pillow):

    python3 scripts/c62/boot_splash.py

It writes openrtx/include/ui/boot_splash_art.h: the still background (the
routes, the sign's plate, the footer bar) run-length coded on a palette, and
the pixel font. boot_splash.h draws the flaps and the texts over it.
"""
import math
import os

from PIL import Image, ImageDraw

W, H = 160, 128
INK, PAPER, WHITE = (24, 26, 34), (248, 246, 240), (255, 255, 255)
RED, YEL, BLU = (214, 36, 44), (240, 184, 10), (40, 110, 200)
GRN, PUR = (20, 148, 80), (160, 40, 120)

# (points, colour, stations)
ROUTES = [
    ([(-9, 14), (12, 14), (20, 22), (20, 89), (28, 97), (169, 97)], YEL,
     [(20, 52), (153, 97)]),
    ([(10, -9), (10, 74), (32, 96), (32, 135)], BLU, [(10, 36)]),
    ([(-9, 104), (6, 104), (98, 12), (98, -9)], GRN, [(13, 97)]),
    ([(169, 12), (154, 12), (136, 30), (-9, 30)], PUR, [(155, 12)]),
    ([(169, 48), (153, 64), (153, 135)], RED, [(153, 80)]),
]
STROKE, STATION, RING = 2.5, 4, 1.4
PLATE, PLATE_ROUND, SHADOW = (34, 10, 142, 84), 8, (3, 4)
FOOTER = 14

# 5x7, a byte a column, bit 0 the top row
GLYPHS = {
    'A': '7E1111117E', 'B': '7F49494936', 'C': '3E41414122', 'D': '7F4141221C',
    'E': '7F49494941', 'F': '7F09090901', 'G': '3E4149497A', 'H': '7F0808087F',
    'I': '00417F4100', 'J': '2040413F01', 'K': '7F08142241', 'L': '7F40404040',
    'M': '7F020C027F', 'N': '7F0408107F', 'O': '3E4141413E', 'P': '7F09090906',
    'Q': '3E4151215E', 'R': '7F09192946', 'S': '4649494931', 'T': '01017F0101',
    'U': '3F4040403F', 'V': '1F2040201F', 'W': '3F4038403F', 'X': '6314081463',
    'Y': '0708700807', 'Z': '6151494543', '0': '3E5149453E', '1': '00427F4000',
    '2': '4261514946', '3': '2141454B31', '4': '1814127F10', '5': '2745454539',
    '6': '3C4A494930', '7': '0171090503', '8': '3649494936', '9': '064949291E',
    '.': '0060600000', '-': '0808080808', ' ': '0000000000', '/': '2010080402',
    '!': '00005F0000', '?': '0201510906', ':': '0036360000', ',': '0050300000',
    "'": '0005030000', '&': '3649552250', '+': '08083E0808', '#': '147F147F14',
    '@': '324979413E', '_': '4040404040', '(': '001C224100', ')': '0041221C00',
    '*': '14083E0814', '=': '1414141414',
}


def stroke(px, a, b, c):
    (x0, y0), (x1, y1) = a, b
    dx, dy, r = x1 - x0, y1 - y0, STROKE
    n = dx * dx + dy * dy
    for y in range(max(0, int(min(y0, y1) - r)), min(H, int(max(y0, y1) + r) + 1)):
        for x in range(max(0, int(min(x0, x1) - r)), min(W, int(max(x0, x1) + r) + 1)):
            t = max(0, min(1, ((x - x0) * dx + (y - y0) * dy) / n))
            if (x - x0 - t * dx) ** 2 + (y - y0 - t * dy) ** 2 <= r * r:
                px[x, y] = c


def background():
    im = Image.new('RGB', (W, H), PAPER)
    px, d = im.load(), ImageDraw.Draw(im)
    for points, colour, _ in ROUTES:
        for a, b in zip(points, points[1:]):
            stroke(px, a, b, colour)
    for _, colour, stations in ROUTES:
        ring = tuple(int(v * 0.72) for v in colour)
        for x, y in stations:
            for yy in range(y - STATION, y + STATION + 1):
                for xx in range(x - STATION, x + STATION + 1):
                    dist = math.hypot(xx - x, yy - y)
                    if dist <= STATION + .3 and 0 <= xx < W and 0 <= yy < H:
                        px[xx, yy] = WHITE if dist <= STATION - RING else ring
    x0, y0, x1, y1 = PLATE
    d.rounded_rectangle((x0 + SHADOW[0], y0 + SHADOW[1], x1 + SHADOW[0],
                         y1 + SHADOW[1]), PLATE_ROUND, fill=(202, 199, 190))
    d.rounded_rectangle(PLATE, PLATE_ROUND, fill=(20, 21, 24),
                        outline=(62, 66, 76), width=1)
    d.rectangle((0, H - FOOTER, W, H), fill=INK)
    return im


def main():
    im = background()
    palette, runs = [], []
    for colour in im.getdata():
        if colour not in palette:
            palette.append(colour)
        i = palette.index(colour)
        if runs and runs[-1][1] == i and runs[-1][0] < 255:
            runs[-1][0] += 1
        else:
            runs.append([1, i])

    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..',
                       'openrtx', 'include', 'ui', 'boot_splash_art.h')
    with open(out, 'w') as f:
        f.write('/*\n * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors\n *\n * SPDX-License-Identifier: GPL-3.0-or-later\n */\n\n'
                '/* Written by scripts/c62/boot_splash.py: edit that. */\n\n'
                '#ifndef BOOT_SPLASH_ART_H\n#define BOOT_SPLASH_ART_H\n\n'
                '#include <stdint.h>\n\n')
        f.write('static const uint8_t splash_palette[][3] = {\n')
        f.write(''.join('    { %d, %d, %d },\n' % c for c in palette))
        f.write('};\n\n/* Pairs: pixels, palette index; row by row */\n')
        f.write('static const uint8_t splash_runs[] = {\n')
        flat = [v for run in runs for v in run]
        for i in range(0, len(flat), 16):
            f.write('    %s,\n' % ', '.join(map(str, flat[i:i + 16])))
        f.write('};\n\nstatic const char splash_chars[] =\n    "%s";\n\n'
                % ''.join('\\"' if c == '"' else c for c in GLYPHS))
        f.write('static const uint8_t splash_glyphs[][5] = {\n')
        for c, g in GLYPHS.items():
            f.write('    { %s },\n' % ', '.join('0x%02X' % b
                                              for b in bytes.fromhex(g)))
        f.write('};\n\n#endif\n')
    print('%s: %d colours, %d bytes of runs' % (os.path.normpath(out),
                                               len(palette), len(flat)))


if __name__ == '__main__':
    main()
