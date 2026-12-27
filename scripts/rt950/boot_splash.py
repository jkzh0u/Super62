#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""The art of the start screen for 240 x 320 (CONFIG_BOOT_SPLASH_MAP with
CONFIG_UI_TALL): the C62's transit map and split-flap sign, drawn again for
the larger screen. Edit here, then run (needs Pillow and the Ubuntu fonts):

    python3 scripts/rt950/boot_splash.py

It writes openrtx/include/ui/boot_splash_tall_art.h: the map, run-length coded
on a palette with an entry point every BAND rows, and the sign's characters.
boot_splash_tall.h draws the flaps and the texts over it.
"""
import os

from PIL import Image, ImageDraw, ImageFont

W, H, BAND, SS = 240, 320, 16, 4
COLOURS = 48
FONT = '/usr/share/fonts/truetype/ubuntu/Ubuntu-B.ttf'
INK, PAPER, WHITE = (24, 26, 34), (246, 246, 238), (255, 255, 255)
RED, YEL, BLU = (214, 36, 44), (240, 184, 10), (40, 110, 200)
GRN, PUR = (20, 148, 80), (160, 40, 120)

# (points, colour, stations)
ROUTES = [
    ([(250, 146), (196, 200), (196, 330)], RED, [(196, 275)]),
    ([(-10, 20), (40, 20), (62, 42), (62, 228), (84, 250), (250, 250)], YEL,
     [(222, 250)]),
    ([(28, -10), (28, 238), (52, 262), (52, 330)], BLU, [(28, 20)]),
    ([(-10, 274), (14, 274), (180, 108), (180, 46), (206, 20), (206, -10)],
     GRN, [(14, 274)]),
    ([(250, 26), (222, 26), (204, 44), (-10, 44)], PUR, [(120, 44)]),
]
STROKE, STATION, RING = 4, 7, 2.2
PLATE, PLATE_ROUND, SHADOW = (12, 62, 227, 221), 12, (4, 6)
FOOTER = 26

# (what is on them, width, height of a capital)
TILES = [('SUPERJKBZTFDA', 37, 34), ('9501234678', 52, 46)]

HEAD = """\
/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* Written by scripts/rt950/boot_splash.py: edit that. */

#ifndef BOOT_SPLASH_TALL_ART_H
#define BOOT_SPLASH_TALL_ART_H

"""


def bold(size):
    font = ImageFont.truetype(FONT, size)
    try:  # Where Ubuntu is one variable font, the file is its regular weight
        font.set_variation_by_name('Bold')
    except OSError:
        pass
    return font


def background():
    im = Image.new('RGB', (W * SS, H * SS), PAPER)
    d = ImageDraw.Draw(im)

    def disc(x, y, r, c):
        d.ellipse([(x - r) * SS, (y - r) * SS, (x + r) * SS, (y + r) * SS],
                  fill=c)

    for points, colour, _ in ROUTES:
        d.line([(x * SS, y * SS) for x, y in points], fill=colour,
               width=2 * STROKE * SS)
        for x, y in points:
            disc(x, y, STROKE, colour)
    for _, colour, stations in ROUTES:
        for x, y in stations:
            disc(x, y, STATION, tuple(int(v * 0.72) for v in colour))
            disc(x, y, STATION - RING, WHITE)
    x0, y0, x1, y1 = [v * SS for v in PLATE]
    dx, dy = [v * SS for v in SHADOW]
    d.rounded_rectangle((x0 + dx, y0 + dy, x1 + dx, y1 + dy),
                        PLATE_ROUND * SS, fill=(202, 199, 190))
    d.rounded_rectangle((x0, y0, x1, y1), PLATE_ROUND * SS, fill=(20, 21, 24),
                        outline=(62, 66, 76), width=SS)
    d.rectangle((0, (H - FOOTER) * SS, W * SS, H * SS), fill=INK)
    im = im.resize((W, H), Image.BOX)
    return im.quantize(COLOURS, dither=Image.Dither.NONE)


def glyph(char, width, cap):
    """Coverage from 0 to 15 of each row, the capital's height: a byte for each
    run of up to 16 alike pixels, (length - 1) << 4 | coverage"""
    size = 10
    while True:
        font = bold(size)
        box = font.getbbox('E')
        if box[3] - box[1] >= cap:
            break
        size += 1
    im = Image.new('L', (width, cap), 0)
    box = font.getbbox(char)
    top = font.getbbox('E')[1]
    ImageDraw.Draw(im).text(((width - box[2] + box[0]) / 2 - box[0], -top),
                            char, font=font, fill=255)
    px = [(v + 8) // 17 for v in im.tobytes()]
    rows = []
    for y in range(cap):
        row, x, out = px[y * width:(y + 1) * width], 0, []
        while x < width:
            n = 1
            while n < 16 and x + n < width and row[x + n] == row[x]:
                n += 1
            out.append((n - 1) << 4 | row[x])
            x += n
        rows.append(out)
    return rows


def table(values, fmt='%d'):
    return ''.join('    %s,\n' % ', '.join(fmt % v for v in values[i:i + 16])
                   for i in range(0, len(values), 16))


def main():
    im = background()
    palette = im.getpalette()
    used = max(im.tobytes()) + 1
    flat, starts, px = [], [], im.tobytes()
    for top in range(0, H, BAND):
        starts.append(len(flat))
        n, last = 0, None
        for v in px[top * W:(top + BAND) * W]:
            if v == last and n < 255:
                n += 1
                continue
            if last is not None:
                flat += [n, last]
            n, last = 1, v
        flat += [n, last]

    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..',
                       'openrtx', 'include', 'ui', 'boot_splash_tall_art.h')
    with open(out, 'w') as f:
        f.write(HEAD +
                '#include <stdint.h>\n\n#define SPLASH_ART_BAND %d\n\n' % BAND)
        f.write('static const uint8_t splash_palette[][3] = {\n')
        for i in range(used):
            f.write('    { %d, %d, %d },\n' % tuple(palette[3 * i:3 * i + 3]))
        f.write('};\n\n/* Pairs: pixels, palette index; row by row */\n'
                'static const uint8_t splash_runs[] = {\n%s};\n\n'
                '/* Where each band of rows starts in it */\n'
                'static const uint16_t splash_starts[] = {\n%s};\n'
                % (table(flat), table(starts)))
        size = 0
        for name, (chars, width, cap) in zip(('small', 'large'), TILES):
            data, rows = [], []
            for c in chars:
                of = []
                for row in glyph(c, width, cap):
                    of.append(len(data))
                    data += row
                rows.append(of)
            size += len(data) + 2 * len(chars) * cap
            f.write('\n#define SPLASH_%s_CAP %d\n' % (name.upper(), cap))
            f.write('static const char splash_%sChars[] = "%s";\n'
                    'static const uint8_t splash_%s[] = {\n%s};\n'
                    '/* Where each row of each character starts in it */\n'
                    'static const uint16_t splash_%sRows[][%d] = {\n'
                    % (name, chars, name, table(data, '0x%02X'), name, cap))
            for of in rows:
                f.write('    {\n%s    },\n'
                        % table(of).replace('    ', '        '))
            f.write('};\n')
        f.write('\n#endif\n')
    print('%s: %d colours, %d bytes of map, %d of characters'
          % (os.path.normpath(out), used, len(flat), size))


if __name__ == '__main__':
    main()
