#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Print the TETRA correction filter for the RT-950 Pro's board alone.

The parts between a receiver chip's audio pin and the converter, from a
published RF schematic of the radio: 100 nF, 1 k, 47 nF to ground, then 2k2 to
a net both chips share. The idle chip's branch loads it, its output taken as of
no impedance. The table goes first in TetraRestoreFilters.h: 41 taps at 48 kHz
that undo this, oldest sample first. The two high-passes are undone elsewhere.
"""

import cmath
import math

TAPS, N = 41, 5440


def par(a, b):
    return a * b / (a + b)


def response(f):
    s = 2j * math.pi * max(f, 1)
    series = 1 / (s * 100e-9) + 1000
    shunt = 1 / (s * 47e-9)
    other = 2200 + par(shunt, series)
    load = par(shunt, 2200 + other)
    return load / (load + series) * other / (2200 + other)


ref = response(1000)
G = []
for k in range(N // 2 + 1):
    f = k * 48000 / N
    h = response(f) / ref
    db = min(-20 * math.log10(abs(h)), 12)
    if f > 12000:
        db -= (f - 12000) / 100
    phase = -cmath.phase(response(f)) if k else 0
    G.append(cmath.rect(10 ** (db / 20), phase))
out = []
for i in range(-(TAPS // 2), TAPS // 2 + 1):
    v = G[0].real + 2 * sum(
        (G[k] * cmath.exp(2j * math.pi * k * i / N)).real for k in range(1, N // 2)
    )
    out.append(v / N * (0.54 + 0.46 * math.cos(2 * math.pi * i / (TAPS + 1))))
for i in range(0, TAPS, 6):
    print("        " + " ".join(f"{v:.6f}f," for v in out[::-1][i:i + 6]))
