#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""The block of satellite orbits mkbtf.py --satellites puts after the image
(openrtx/include/core/satpass.h), from a file of two-line element sets:

    NAME
    1 ...
    2 ...

A name line may be followed, after the element lines, by up to two lines
saying what to listen to, in place of those of FREQUENCIES below:

    FM downlink_MHz [uplink_MHz [tone_Hz]]

Lines starting with # are comments. "-" for no downlink.
"""

import calendar
import struct
import sys
import zlib

MAX_SATS = 24
NAME_LEN = 16
MODE_FM = 1

# FM satellites' frequencies, by NORAD number: (downlink, uplink, tone) in
# MHz and Hz, 0 for none. As amsat.org's "FM Satellites" page of 17 December
# 2026 lists them (amsat.org/live-fm-satellites), 145.800 the space station's
# voice channel. They come and go, some on a schedule only: check before
# relying on one.
FREQUENCIES = {
    25544: [(437.800, 145.990, 67.0), (145.800, 0, 0)],  # ISS
    27607: [(436.795, 145.850, 67.0)],  # SO-50 (74.4 Hz arms it)
    43017: [(145.960, 435.250, 67.0)],  # AO-91 (not in eclipse)
    61781: [(435.400, 145.850, 67.0)],  # AO-123
    67291: [(436.950, 145.920, 67.0)],  # RS95S
    101101: [(436.888, 145.925, 0)],  # UNNE-1B
    # TEVEL2-1 to 9
    **{n: [(436.400, 145.970, 0)]
       for n in (63213, 63214, 63215, 63217, 63218, 63219, 63237, 63238,
                 63239)},
}


class SatError(Exception):
    pass


def catalog_number(field):
    """A catalogue number, also in Alpha-5 (A1101 is 101101)."""
    field = field.strip()
    letters = "ABCDEFGHJKLMNPQRSTUVWXYZ"
    if field and field[0] in letters:
        return (letters.index(field[0]) + 10) * 10000 + int(field[1:])
    return int(field)


def checksum_ok(line):
    total = sum(int(c) if c.isdigit() else c == "-" for c in line[:68])
    return len(line) >= 69 and line[68].isdigit() \
        and total % 10 == int(line[68])


def exponent(field):
    """"-12345-3" is -0.12345e-3."""
    field = field.strip()
    if not field:
        return 0.0
    sign = -1.0 if field[0] == "-" else 1.0
    field = field.lstrip("+-")
    mantissa, power = field[:-2], field[-2:]
    return sign * float("0." + mantissa.strip()) * 10 ** int(power)


def elements(l1, l2, where):
    if not checksum_ok(l1) or not checksum_ok(l2):
        raise SatError("%s: wrong checksum" % where)
    try:
        number = catalog_number(l1[2:7])
        if catalog_number(l2[2:7]) != number:
            raise SatError("%s: the lines are of two satellites" % where)
        year = int(l1[18:20])
        year += 2000 if year < 57 else 1900
        day = float(l1[20:32])
        epoch = calendar.timegm((year, 1, 1, 0, 0, 0)) + (day - 1) * 86400
        return number, dict(
            epoch=epoch,
            mean_motion=float(l2[52:63]),
            incl=float(l2[8:16]),
            raan=float(l2[17:25]),
            ecc=float("0." + l2[26:33].strip()),
            argp=float(l2[34:42]),
            ma=float(l2[43:51]),
            bstar=exponent(l1[53:61]),
        )
    except ValueError:
        raise SatError("%s: a number that can't be read" % where)


def parse(text):
    """[(name, number, elements, [(down Hz, up Hz, tone 0.1 Hz)])]"""
    out = []
    name, l1 = "", None
    for at, line in enumerate(text.splitlines(), 1):
        line = line.rstrip()
        where = "line %d" % at
        if not line or line.startswith("#"):
            continue
        if line.startswith("1 ") and len(line) >= 64:
            l1 = line
        elif line.startswith("2 ") and len(line) >= 63 and l1:
            number, el = elements(l1, line, where)
            if el["mean_motion"] <= 1440 / 225:
                print("left out: %s: a high orbit (225 minutes or more)"
                      % (name or number))
            else:
                out.append([name or str(number), number, el, None])
            name, l1 = "", None
        elif line.split()[0] == "FM":
            if not out:
                raise SatError("%s: FM before any orbit" % where)
            words = line.split()[1:]
            try:
                down = 0 if words[0] == "-" else round(float(words[0]) * 1e6)
                up = round(float(words[1]) * 1e6) if len(words) > 1 \
                    and words[1] != "-" else 0
                tone = round(float(words[2]) * 10) if len(words) > 2 else 0
            except (IndexError, ValueError):
                raise SatError("%s: FM downlink [uplink [tone]]" % where)
            if out[-1][3] is None:
                out[-1][3] = []
            if len(out[-1][3]) == 2:
                raise SatError("%s: two frequencies at most" % where)
            out[-1][3].append((down, up, tone))
        else:
            name = line.strip()
            if name.startswith("0 "):
                name = name[2:]
    for sat in out:
        if sat[3] is None:
            sat[3] = [(round(d * 1e6), round(u * 1e6), round(t * 10))
                      for d, u, t in FREQUENCIES.get(sat[1], [])]
    if not out:
        raise SatError("no orbits in it")
    if len(out) > MAX_SATS:
        raise SatError("%d satellites, %d at most" % (len(out), MAX_SATS))
    return [tuple(s) for s in out]


def build(sats):
    records = b""
    for name, number, el, channels in sats:
        records += struct.pack(
            "<16sIIddffffff", name.encode("ascii", "replace")[:NAME_LEN - 1],
            number, 0, el["epoch"], el["mean_motion"], el["incl"], el["raan"],
            el["ecc"], el["argp"], el["ma"], el["bstar"])
        for down, up, tone in (list(channels) + [(0, 0, 0)] * 2)[:2]:
            records += struct.pack("<IIHBB", down, up, tone,
                                   MODE_FM if down or up else 0, 0)
    return struct.pack("<4sHHIIII", b"SATS", 1, len(sats), 24 + len(records),
                       zlib.crc32(records) & 0xFFFFFFFF, 0, 0) + records


def load(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return build(parse(f.read()))


if __name__ == "__main__":
    # The block alone, for tests/unit/satpass.cpp
    if len(sys.argv) != 3:
        sys.exit("usage: satellites.py TLE.txt OUT.bin")
    with open(sys.argv[2], "wb") as f:
        f.write(load(sys.argv[1]))
