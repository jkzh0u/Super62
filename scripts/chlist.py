#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Build a channel list image, or show what one holds.

A channel list is a text file of entries, the format of
platform/drivers/CPS/cps_io_builtin.c and
openrtx/include/protocols/TETRA/TetraIds.h:

    CPS_CHANNEL("Name", frequency_hz, OPMODE_FM | OPMODE_M17 | OPMODE_TETRA
                                      | OPMODE_DMR | OPMODE_NXDN | OPMODE_P25)
    FM_CHANNEL("Name", rx_hz, tx_hz, width_hz, rx_tone, tx_tone)
    TETRA_FILTER(ID, "Name")
    TETRA_ID(ssi, "Name", TF(ID) | TF(OTHER))      # or 0, TF_EVERY; also
                                                   # | TF_ALARM, TF_SAVE,
                                                   # TF_PRIORITY(n), TF_ISSI
    TETRA_LA(la, "Name")
    TETRA_ID_RANGE(first, last, "Run %u", base, TF(ID))
    DMR_ID(id, "Name")                             # a DMR contact
    DMR_CHANNEL("Name", frequency_hz, "key")       # "" for no key; then
                                                   # CC(n) for its colour
                                                   # code, TS(n) its TX
                                                   # timeslot, TX(hz) for a
                                                   # repeater's input, RX_ONLY
                                                   # to not transmit
                                                   # CC / TRUNK, LCN(n): a
                                                   # Tier III system's
    NXDN_CHANNEL("Name", frequency_hz)             # NXDN48, receive only;
                                                   # then TX to transmit,
                                                   # TX(hz) for a repeater's
                                                   # input, or
                                                   # CC / TRUNK: a trunked
                                                   # control / traffic channel;
                                                   # NXDN96 for a 9600 bit/s
                                                   # one
    NXDN_ID(id, "Name")                            # an NXDN group or unit;
                                                   # then TF(ID) | ... for
                                                   # its filters
    P25_CHANNEL("Name", frequency_hz)              # P25 Phase 1, receive only;
                                                   # then TX to transmit, and
                                                   # tg, radio_id for its own;
                                                   # TX(hz) for a repeater's
                                                   # input, NAC(0x293) for
                                                   # its NAC
    DSTAR_CHANNEL("Name", frequency_hz)            # D-STAR, receive only;
                                                   # then TX to transmit, or
                                                   # TX(hz) for a repeater's
                                                   # input, RPT("VE3YYZ B")
                                                   # for its callsign and
                                                   # module
    YSF_CHANNEL("Name", frequency_hz)              # Yaesu System Fusion,
                                                   # receive only; then TX
                                                   # to transmit, or TX(hz)
                                                   # for a repeater's input
    M17_CHANNEL("Name", frequency_hz)              # M17, transmits too; then
                                                   # TX(hz) for a repeater's
                                                   # input, or RX_ONLY to
                                                   # inhibit transmit
    DPMR_CHANNEL("Name", frequency_hz)             # dPMR, receive only; then
                                                   # CC(n) for its channel
                                                   # code, TX to transmit or
                                                   # TX(hz) for a repeater's
                                                   # input, TO("123456*") for
                                                   # the ID it calls
    P25_TG(tg, "Name")                             # a P25 talkgroup; also
                                                   # P25_SKIP | P25_ENC |
                                                   # P25_PRIORITY(n) | TF(ID)
    KEY(NXDN, SCRAMBLER, key_id, key)              # a privacy key for every
    KEY(DMR, BP, 0, index, "Name")                 # channel, or the channels
    KEY(TETRA, TEA1, 0, 00112233445566778899)      # named ("GO*": every one
                                                   # whose name starts GO).
                                                   # TEA1/TEA2/TEA3 take a
                                                   # TETRA key of 20 hex
                                                   # digits (80 bits)
    KEY(DMR, HBP, 0, 0123456789, "Name")           # Hytera Basic Privacy,
                                                   # 10, 32 or 64 hex digits
    KEY(DPMR, SCRAMBLER, 0, key, "Name")           # dPMR's voice scrambler

with C comments. PLACE(latitude, longitude), in degrees, north and east
positive (PLACE(43.6426, -79.3871)), says where the channels after it are, up
to the next PLACE; PLACE() ends it. The radios that have it show the nearest
channels (Super950's Menu > Tools > Nearby); firmware without it ignores it.
CPS_CHANNEL channels are receive only, 25 kHz, without
tones. FM_CHANNEL is an FM channel with all its settings: tx_hz the
transmit frequency (0: receive only), width_hz 12500 or 25000, and the
tones: CTCSS in tenths of Hz (885 for 88.5 Hz), a DCS code as D023N
(normal) or D023I (inverted), or 0 for none.
TF_ISSI marks a TETRA_ID that is a radio (ISSI), not a talkgroup (GSSI):
the radio's contacts list the two apart.
TF_PRIORITY(n), n from 1 (lowest) to 15, gives a
talkgroup's calls priority over others; alarm talkgroups have 15 unless
given another. DMR_ID names a DMR radio ID or talkgroup: the DMR screens
show the name in place of the number. DMR_CHANNEL is a simplex DMR channel
that transmits; with a key (1 to 10 hex digits, fewer taken as the low
digits: "12345678" is 0012345678), its calls are encrypted and decrypted
with Motorola's Enhanced Privacy (RC4, key ID 1); RX_ONLY after the key
makes it receive only. CC(n), 0 to 15, after the key gives it a colour
code: received only (and sent) on it, in place of Settings > DMR's.
TS(n), 1 or 2, sets the timeslot sent on it (Settings > DMR > TX timeslot,
used with C62_DMR_TX_TDMA_DIRECT). RS(n), 1, 2 or BOTH, the timeslot heard
on it (Settings > DMR > Slot). CC or TRUNK after the key marks a DMR Tier III
system's control channel or one of its traffic channels (both receive only),
and LCN(n), 1 to 4094, beside either, its logical channel number: D mode
follows the system's grants to it. NXDN_CHANNEL is an NXDN48 channel, 12.5 kHz filter,
for N mode, receive only unless TX follows the frequency. CC after the
frequency marks a trunked system's control channel, TRUNK one of its
traffic channels (both receive only): N mode roams between the control
channels (to the strongest site, and long 0 searches), looks for the calls
on the traffic channels, and its scan passes over both. NXDN96 after the
frequency, alone or with one of the words above, marks a channel of
9600 bit/s (12.5 kHz) in place of NXDN48's 4800; firmware before it hears
nothing there, and does not transmit there even with TX. NXDN_ID names
an NXDN talkgroup or unit (1 to 65535), as DMR_ID does for DMR: kept with
the DMR names, apart from them (bit 24 set). P25_CHANNEL is a P25 Phase 1
channel (a conventional one, or a trunked system's control channel),
12.5 kHz filter, for P mode, receive only unless TX follows the frequency;
then a talkgroup (1 to 65535) and radio ID (1 to 16777215) are the ones
its transmissions use, in place of Settings > P25's. DSTAR_CHANNEL and YSF_CHANNEL
are D-STAR and Yaesu System Fusion channels, for S and Y mode, receive
only unless TX follows (firmware with C62_DV_TX); TX(hz) in its place sets a
separate transmit frequency, for a repeater's input. RPT("VE3YYZ B") on a
DSTAR_CHANNEL is the repeater its calls go through: the callsign, at most 7
characters, a space and the module, A to H; without it Settings > General >
D-STAR rptr. DPMR_CHANNEL is a dPMR channel (dPMR446,
or a conventional one of 6.25 kHz), for R mode, receive only unless TX follows
(firmware with C62_DPMR_TX; the others only receive there); CC(n), 0 to 63,
after the frequency is its channel code: received only on it, and sent, in
place of Settings > dPMR's. TX(hz) in TX's place sets a separate transmit
frequency, for a repeater's input. TO("...") with TX is the ID its calls go
to, in place of Settings > dPMR's: seven digits, up to four * at their end for
a talkgroup, "*******" for everyone, or "#" and the ID's six hex digits (dPMR446
radios with common ID addressing: "#FFFFFF", all of them). Firmware without R
mode stays silent on such a channel. P25_TG names a P25 talkgroup
(1 to 65535) for P mode's screens and log; its flags: P25_SKIP not
followed on a trunked system, P25_ENC known encrypted (as when its grants
say so), P25_PRIORITY(n) from 1 (lowest) to 15: a call to it is followed
from a call of a lower one when a Phase 2 voice channel announces it. With
Settings > P25 > Talkgroups: Listed, only the talkgroups listed (and not
skipped) are followed. Kept with the DMR names (bit 25 set). The
TETRA_FILTER filters serve N and P mode too: TF(ID) puts an NXDN or P25
talkgroup in one (# and * step through the filters on those screens), and
a filter none of a mode's talkgroups is in lets all its calls through. KEY gives the radio a privacy key to
play scrambled calls with: NXDN's scrambler (SCRAMBLER, key 1 to 32767, for
the key ID the calls send) or Motorola's DMR Basic Privacy (BP, key index 1
to 255; key ID 0, as BP sends none), or dPMR's scrambler (SCRAMBLER, key 1
to 32767, key ID 0, as it sends none). Without a name it serves every channel
of that mode and the VFO; with one, only the channels of that mode named so,
or, ending in *, every one whose name starts so (a whole trunked system, its
control and traffic channels), save those named exactly in another KEY. A
channel's own keys come before those for
every channel, and those before the firmware's (C62_KEYS). The
image
(openrtx/include/core/chlist.h) is flashed apart
from the firmware, so one firmware serves everyone:

    python3 scripts/chlist.py my_channels.h -o channels.bin
    python3 scripts/chlist.py --show channels.bin

Both radios' firmware reads the same lists and images. One without M17
(Super950) passes its M17 channels over.

A .csv file of CHIRP's is taken too, a row for each channel, with its
Frequency, Duplex and Offset. Mode: FM, NFM, AM, NAM (with their tones), DMR,
P25, NXDN, DV (D-STAR, RPT1CALL its repeater), DN (Yaesu System Fusion), and,
which CHIRP does not have, NXDN96, dPMR, M17 and TETRA. Other columns, none of
them CHIRP's, all optional:

    Zone        the zone the channel is in
    Latitude    where the channel is, degrees north, with Longitude, degrees
    Longitude   east (negative: south, west)
    TX          yes or no, whether it transmits. Empty: FM, NFM, DMR and M17
                do, as their entries in a text list; P25, NXDN, D-STAR, Yaesu
                and dPMR do not. AM and TETRA never, nor a row with Duplex off
    ColorCode   DMR's colour code, 0 to 15; dPMR's channel code, 0 to 63
    TimeSlot    DMR: the timeslot sent on, 1 or 2
    RxSlot      DMR: the timeslot heard, 1, 2 or Both
    NAC         P25, hex: 293
    Talkgroup   P25: the talkgroup sent to, with RadioID; dPMR: the ID called
    RadioID     P25: the radio ID sent, with Talkgroup

Talkgroup, RadioID and RPT1CALL count only on a row that transmits. The names
of talkgroups and radio IDs, privacy keys and trunked systems need a text list.
"""

import argparse
import ast
import csv
import io
import math
import re
import struct
import sys
import unicodedata
import zlib

VERSION = 2
READ_VERSIONS = (1, 2)  # 1: no priorities
HEADER_SIZE = 32
MAX_FILTERS = 30
OPMODES = {"OPMODE_FM": 1, "OPMODE_DMR": 2, "OPMODE_M17": 3,
           "OPMODE_TETRA": 4, "OPMODE_NXDN": 5, "OPMODE_P25": 6,
           "OPMODE_DSTAR": 7, "OPMODE_YSF": 8, "OPMODE_DPMR": 9}
MODE_NAMES = {v: k[7:] for k, v in OPMODES.items()}
BW_12_5 = 0
BW_25 = 1
TONE_ON = 0x80
# Tone flags byte of a channel (openrtx/include/core/chlist.h)
RX_DCS, TX_DCS, RX_DCS_INV, TX_DCS_INV = 0x01, 0x02, 0x04, 0x08
DCS = (0o23, 0o25, 0o26, 0o31, 0o32, 0o36, 0o43, 0o47, 0o51, 0o53, 0o54, 0o65,
       0o71, 0o72, 0o73, 0o74, 0o114, 0o115, 0o116, 0o122, 0o125, 0o131,
       0o132, 0o134, 0o143, 0o145, 0o152, 0o155, 0o156, 0o162, 0o165, 0o172,
       0o174, 0o205, 0o212, 0o223, 0o225, 0o226, 0o243, 0o244, 0o245, 0o246,
       0o251, 0o252, 0o255, 0o261, 0o263, 0o265, 0o266, 0o271, 0o274, 0o306,
       0o311, 0o315, 0o325, 0o331, 0o332, 0o343, 0o346, 0o351, 0o356, 0o364,
       0o365, 0o371, 0o411, 0o412, 0o413, 0o423, 0o431, 0o432, 0o445, 0o446,
       0o452, 0o454, 0o455, 0o462, 0o464, 0o465, 0o466, 0o503, 0o506, 0o516,
       0o523, 0o526, 0o532, 0o546, 0o565, 0o606, 0o612, 0o624, 0o627, 0o631,
       0o632, 0o654, 0o662, 0o664, 0o703, 0o712, 0o723, 0o731, 0o732, 0o734,
       0o743, 0o754)
# CTCSS tones, tenths of Hz: the index is what the image keeps
# (openrtx/src/core/cps.c)
CTCSS = (670, 693, 719, 744, 770, 797, 825, 854, 885, 915, 948, 974, 1000,
         1035, 1072, 1109, 1148, 1188, 1230, 1273, 1318, 1365, 1413, 1462,
         1514, 1567, 1598, 1622, 1655, 1679, 1713, 1738, 1773, 1799, 1835,
         1862, 1899, 1928, 1966, 1995, 2035, 2065, 2107, 2181, 2257, 2291,
         2336, 2418, 2503, 2541)
RX_ONLY = 0x01
CONTROL = 0x02  # NXDN_CHANNEL CC: a trunked system's control channel
TRAFFIC = 0x04  # NXDN_CHANNEL TRUNK: one of its traffic channels
NXDN96 = 0x08  # NXDN_CHANNEL NXDN96: 9600 bit/s, not NXDN48's 4800
# NXDN_CHANNEL NXDN96, TX: transmits. RX_ONLY stays set, for firmware that
# would send NXDN48 there
NXDN96_TX = 0x10
# DPMR_CHANNEL TX: transmits. RX_ONLY stays set, as every dPMR channel had it
# before
DPMR_TX = 0x10
TF_ALARM = 1
TF_SAVE = 0x80000000  # Calls saved with Save calls set to Marked
MAX_PRIORITY = 15
TF_ISSI = 16 << 32  # A radio, not a talkgroup: bit 28 of the SSI word
SSI_MASK = 0xFFFFFF  # SSIs are 24-bit: priority in bits 24-31
TF_EVERY = 0x7FFFFFFE
MACROS = ("CPS_CHANNEL", "FM_CHANNEL", "TETRA_FILTER", "TETRA_ID",
          "TETRA_LA", "TETRA_ID_RANGE", "DMR_ID", "DMR_CHANNEL",
          "NXDN_CHANNEL", "NXDN_ID", "P25_CHANNEL", "P25_TG", "KEY",
          "DSTAR_CHANNEL", "YSF_CHANNEL", "M17_CHANNEL", "DPMR_CHANNEL",
          "ZONE", "PLACE")
# Channel-making entries, one channel each, in list order (zones count them)
CHANNEL_MACROS = ("CPS_CHANNEL", "FM_CHANNEL", "DMR_CHANNEL", "NXDN_CHANNEL",
                  "P25_CHANNEL", "DSTAR_CHANNEL", "YSF_CHANNEL",
                  "M17_CHANNEL", "DPMR_CHANNEL")
# NXDN names sit with the DMR ones, marked in the ID's top byte
NXDN_NAME_FLAG = 1 << 24
# P25 talkgroups too: bit 25, then their flags above (core/chlist.h)
P25_NAME_FLAG = 1 << 25
P25_PRIO_SHIFT = 26
P25_SKIP = 1 << 30
P25_ENC = 1 << 31
# DMR contacts: an extension after the image (core/chlist.h)
DMR_MAGIC = b"DMRC"
DMR_VERSION = 2
DMR_HEADER_SIZE = 20
TGF_MAGIC = b"TGFM"
TGF_VERSION = 1
TGF_HEADER_SIZE = 16
DMR_KEY_ID = 1
# Privacy keys: an extension after the talkgroup filters (core/chlist.h)
KEYS_MAGIC = b"KEYS"
KEYS_VERSION = 2
KEYS_HEADER_SIZE = 16
KEY_EVERY = 0xFFFF
# Zones: an extension after the privacy keys (core/chlist.h)
ZONE_MAGIC = b"ZONE"
ZONE_VERSION = 1
ZONE_HEADER_SIZE = 16
MAX_ZONES = 64
# Places: an extension after the zones (core/chlist.h)
PLACE_MAGIC = b"PLAC"
PLACE_VERSION = 1
PLACE_HEADER_SIZE = 16
# enum keyringProto and enum keyringAlg (core/keyring.h)
KEY_PROTOS = {"DMR": 0, "NXDN": 1, "P25": 2, "TETRA": 3, "DPMR": 4}
KEY_PROTO_MODES = {"DMR": OPMODES["OPMODE_DMR"],
                   "NXDN": OPMODES["OPMODE_NXDN"],
                   "P25": OPMODES["OPMODE_P25"],
                   "TETRA": OPMODES["OPMODE_TETRA"],
                   "DPMR": OPMODES["OPMODE_DPMR"]}
# algorithm: (code, protocol or protocols it belongs to)
KEY_ALGS = {"SCRAMBLER": (1, ("NXDN", "DPMR")), "BP": (2, "DMR"),
            "TEA1": (4, "TETRA"), "TEA2": (5, "TETRA"), "TEA3": (6, "TETRA"),
            "AES256": (7, ("DMR", "P25")), "HBP": (8, "DMR")}
FORMAT_RE = re.compile(r"%(%|[0-]*\d{0,2}u|.?)")


class ListError(Exception):
    pass


def strip_comments(text):
    """Remove C comments and preprocessor lines, keeping string literals
    and line numbers."""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("\n" * text.count("\n", i, j))
            i = j
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        else:
            out.append(c)
            i += 1
    lines = "".join(out).split("\n")
    return "\n".join("" if l.lstrip().startswith("#") else l for l in lines)


def split_args(s):
    args, depth, cur, i = [], 0, [], 0
    while i < len(s):
        c = s[i]
        if c == '"':
            j = i + 1
            while j < len(s) and s[j] != '"':
                j += 2 if s[j] == "\\" else 1
            cur.append(s[i:j + 1])
            i = j + 1
            continue
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
        elif c == "," and depth == 0:
            args.append("".join(cur).strip())
            cur = []
            i += 1
            continue
        cur.append(c)
        i += 1
    args.append("".join(cur).strip())
    return args


def entries(text):
    """(line, macro, [args]) for each entry, read left to right; anything
    else than entries and whitespace is an error."""
    text = strip_comments(text)
    i, n = 0, len(text)
    while i < n:
        if text[i].isspace() or text[i] == ";":
            i += 1
            continue
        line = text.count("\n", 0, i) + 1
        m = re.match(r"[A-Za-z_]\w*", text[i:])
        if not m:
            raise ListError(f"line {line}: unexpected {text[i]!r}")
        name = m.group(0)
        j = i + m.end()
        while j < n and text[j].isspace():
            j += 1
        if name not in MACROS or j >= n or text[j] != "(":
            raise ListError(f"line {line}: unknown entry {name}")
        k, depth = j + 1, 1
        while k < n and depth:
            if text[k] == '"':
                k += 1
                while k < n and text[k] != '"':
                    k += 2 if text[k] == "\\" else 1
            elif text[k] == "(":
                depth += 1
            elif text[k] == ")":
                depth -= 1
            k += 1
        if depth:
            raise ListError(f"line {line}: {name}( is not closed")
        yield line, name, split_args(text[j + 1:k - 1])
        i = k


def string(arg, line):
    parts = re.findall(r'"((?:[^"\\]|\\.)*)"', arg)
    if not parts or re.sub(r'"(?:[^"\\]|\\.)*"', "", arg).strip():
        raise ListError(f"line {line}: expected a string, got {arg}")
    s = re.sub(r"\\(.)", lambda m: {"n": "\n", "t": "\t"}.get(
        m.group(1), m.group(1)), "".join(parts))
    try:
        return s.encode("ascii")
    except UnicodeEncodeError:
        raise ListError(f"line {line}: {s!r}: use ASCII characters only")


def number(arg, line, filters=None):
    """An integer expression: numbers, OPMODE_x, TF(x), TF_EVERY,
    TF_ALARM, TF_SAVE, TF_ISSI, TF_PRIORITY(n), with | + - * << and
    parentheses.
    TF_PRIORITY(n) gives n << 32, above the 32-bit filter mask."""
    def tf(m):
        if filters is None or m.group(1) not in filters:
            raise ListError(f"line {line}: unknown filter {m.group(1)}")
        return str(1 << filters[m.group(1)])

    def prio(m):
        n = int(m.group(1), 0)
        if not 1 <= n <= MAX_PRIORITY:
            raise ListError(f"line {line}: TF_PRIORITY({m.group(1)}): "
                            f"priority 1 to {MAX_PRIORITY}")
        return str(n << 32)

    expr = re.sub(r"\bTF_PRIORITY\s*\(\s*(\w+)\s*\)", prio, arg)
    if re.search(r"\bTF_PRIORITY\b", expr):
        raise ListError(f"line {line}: TF_PRIORITY needs a number, "
                        f"TF_PRIORITY(1) to TF_PRIORITY({MAX_PRIORITY})")
    expr = re.sub(r"\bTF\s*\(\s*([A-Za-z_]\w*)\s*\)", tf, expr)
    names = dict(OPMODES, TF_EVERY=TF_EVERY, TF_ALARM=TF_ALARM,
                 TF_SAVE=TF_SAVE, TF_ISSI=TF_ISSI)
    expr = re.sub(r"\b(\d+|0[xX][0-9a-fA-F]+)[uUlL]*\b", r"\1", expr)
    try:
        # Python would take what follows a # for a comment of its own
        tree = ast.parse(expr.replace("#", "?"), mode="eval")
    except SyntaxError:
        raise ListError(f"line {line}: cannot read {arg}")

    def ev(n):
        if isinstance(n, ast.Expression):
            return ev(n.body)
        if isinstance(n, ast.Constant) and isinstance(n.value, int):
            return n.value
        if isinstance(n, ast.Name) and n.id in names:
            return names[n.id]
        if isinstance(n, ast.BinOp):
            ops = {ast.BitOr: lambda a, b: a | b, ast.Add: lambda a, b: a + b,
                   ast.Sub: lambda a, b: a - b, ast.Mult: lambda a, b: a * b,
                   ast.LShift: lambda a, b: a << b}
            if type(n.op) in ops:
                return ops[type(n.op)](ev(n.left), ev(n.right))
        raise ListError(f"line {line}: cannot read {arg}")

    return ev(tree)


def p25_tg_flags(arg, line, filters):
    """A P25 talkgroup's flags: P25_SKIP, P25_ENC, P25_PRIORITY(n), TF(ID),
    TF_EVERY, joined with |, or 0. Returns the flags and the filter mask."""
    v = 0
    mask = 0
    for part in arg.split("|"):
        part = part.strip()
        if re.fullmatch(r"TF\s*\(\s*[A-Za-z_]\w*\s*\)|TF_EVERY", part):
            mask |= number(part, line, filters)
            continue
        m = re.fullmatch(r"P25_PRIORITY\s*\(\s*(\w+)\s*\)", part)
        if m:
            try:
                n = int(m.group(1), 0)
            except ValueError:
                n = 0
            if not 1 <= n <= MAX_PRIORITY:
                raise ListError(f"line {line}: {part}: priority 1 to "
                                f"{MAX_PRIORITY}")
            v |= n << P25_PRIO_SHIFT
        elif part == "P25_SKIP":
            v |= P25_SKIP
        elif part == "P25_ENC":
            v |= P25_ENC
        elif part != "0":
            raise ListError(f"line {line}: {part!r}: P25_SKIP, P25_ENC, "
                            f"P25_PRIORITY(n) or TF(filter)")
    return v, mask


def tone(arg, line):
    """A tone as the image keeps it: (byte, DCS, inverted). CTCSS in tenths
    of Hz, a DCS code as D023N or D023I, or 0 for none."""
    m = re.fullmatch(r"\s*D([0-7]{3})([NIni]?)\s*", arg)
    if m:
        code = int(m.group(1), 8)
        if code not in DCS:
            raise ListError(f"line {line}: {arg}: not a standard DCS code")
        return TONE_ON | DCS.index(code), True, m.group(2).upper() == "I"
    v = number(arg, line)
    if v == 0:
        return 0, False, False
    if v not in CTCSS:
        near = min(CTCSS, key=lambda t: abs(t - v))
        raise ListError(f"line {line}: {arg}: not a CTCSS tone (tenths of "
                        f"Hz; nearest {near // 10}.{near % 10} Hz is {near})")
    return TONE_ON | CTCSS.index(v), False, False


def ssi(arg, line):
    """An SSI: 24 bits, the image keeps a priority above them."""
    v = number(arg, line)
    if not 0 <= v <= SSI_MASK:
        raise ListError(f"line {line}: {arg}: an SSI is 0 to {SSI_MASK}")
    return v


DSTAR_CHARS = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"


def dstar_word(text, line):
    """A D-STAR repeater as chlist_dstarRpt() (core/chlist.h) reads it."""
    m = re.fullmatch(r"([A-Z0-9]{1,7}) +([A-H])", text.strip().upper())
    if not m:
        raise ListError(f"line {line}: D-STAR repeater {text!r}: a callsign "
                        "of at most 7 characters, a space and the module, "
                        "A to H")
    v = 0
    for c in m.group(1).ljust(7):
        v = v * 37 + DSTAR_CHARS.index(c)
    return v * 8 + ord(m.group(2)) - ord("A")


def dstar_text(word):
    """The text of dstar_word()."""
    v, call = word >> 3, ""
    for _ in range(7):
        v, d = divmod(v, 37)
        call = DSTAR_CHARS[d] + call
    return f"{call.strip()} {chr(ord('A') + (word & 7))}"


def dpmr_id(text, line):
    """A dPMR ID (ETSI TS 102 490 A.2.1.1.6, 8.1.1) as its 24 bits: up to
    seven digits, zeros put in front, up to four * at the end; "n******" or
    "*******", the All Calls; or # and six hex digits"""
    if re.fullmatch(r"#[0-9A-Fa-f]{6}", text) and int(text[1:], 16):
        return int(text[1:], 16)
    if text == "*******":
        return 0xF833A6
    if re.fullmatch(r"[0-9]\*{6}", text):
        return 0xF8339C + int(text[0])
    if re.fullmatch(r"[0-9]{0,7}\*{0,4}", text) and 1 <= len(text) <= 7 \
            and not re.fullmatch(r"0*|[0-9]0{6}", text):
        value = 0
        for i, c in enumerate(text.rjust(7, "0")):
            value = value * (11 if i > 2 else 10) \
                + (10 if c == "*" else int(c))
        return value
    raise ListError(f"line {line}: dPMR ID {text!r}: seven digits, up to four "
                    "* at their end, or # and six hex digits")


def dpmr_id_text(ident):
    """An ID as dialled, or # and its hex digits"""
    if 0xF8339C <= ident <= 0xF833A6:
        n = ident - 0xF8339C
        return ("*" if n == 10 else str(n)) + "******"
    text = ""
    rest = ident
    for _ in range(4):
        text = "0123456789*"[rest % 11] + text
        rest //= 11
    text = f"{rest:03}" + text
    if rest > 999 or not re.fullmatch(r"[0-9]+\**", text):
        return f"#{ident:06X}"
    return text


def parse(text):
    channels, filters, ids, las, ranges, dmr = [], {}, [], [], [], {}
    keys = []  # (channel index, key ID, key bytes)
    tgf = {}  # NXDN and P25 talkgroup filter masks, by key
    filter_names = []
    items = list(entries(text))

    for line, name, args in items:
        if name == "TETRA_FILTER":
            if len(args) != 2:
                raise ListError(f"line {line}: TETRA_FILTER(ID, \"Name\")")
            if args[0] in filters:
                raise ListError(f"line {line}: filter {args[0]} twice")
            if len(filters) == 30:
                # Bit 0 is TF_ALARM, bit 31 TF_SAVE
                raise ListError(f"line {line}: at most 30 filters")
            filters[args[0]] = len(filters) + 1
            filter_names.append(string(args[1], line))
    if len(filters) > MAX_FILTERS:
        raise ListError(f"{len(filters)} filters: at most {MAX_FILTERS}")

    for line, name, args in items:
        if name in ("KEY", "ZONE", "PLACE"):
            continue
        want = {"CPS_CHANNEL": 3, "FM_CHANNEL": 6, "TETRA_FILTER": 2,
                "TETRA_ID": 3, "TETRA_LA": 2, "TETRA_ID_RANGE": 5,
                "DMR_ID": 2, "DMR_CHANNEL": 3, "NXDN_CHANNEL": 2,
                "NXDN_ID": 2, "P25_CHANNEL": 2, "P25_TG": 2,
                "DSTAR_CHANNEL": 2, "YSF_CHANNEL": 2, "M17_CHANNEL": 2,
                "DPMR_CHANNEL": 2}[name]
        # DMR and NXDN channels: TX or RX_ONLY may follow
        tx_word = None
        p25_flags = 0
        tg_mask = 0
        if name == "P25_TG" and len(args) == want + 1:
            p25_flags, tg_mask = p25_tg_flags(args[-1], line, filters)
            args = args[:-1]
        if name == "NXDN_ID" and len(args) == want + 1:
            tg_mask = number(args[-1], line, filters)
            if tg_mask & ~TF_EVERY:
                raise ListError(f"line {line}: an NXDN talkgroup takes only "
                                f"filters, TF(ID) or TF_EVERY")
            args = args[:-1]
        # DMR channels: CC(n), the colour code, and TS(n), the timeslot
        # sent, may come after the key
        dmr_cc = None
        dmr_ts = 0
        dmr_rs = 0
        dmr_kid = None
        dmr_lcn = 0
        if name == "DMR_CHANNEL":
            rest = []
            for a in args[want:]:
                m = re.fullmatch(r"CC\((.+)\)", a.strip())
                t = re.fullmatch(r"TS\((.+)\)", a.strip())
                r = re.fullmatch(r"RS\((.+)\)", a.strip())
                k = re.fullmatch(r"KID\((.+)\)", a.strip())
                n = re.fullmatch(r"LCN\((.+)\)", a.strip())
                if n:
                    # A Tier III logical channel number
                    dmr_lcn = number(n.group(1), line)
                    if not 1 <= dmr_lcn <= 4094:
                        raise ListError(f"line {line}: logical channel "
                                        f"{dmr_lcn}: 1 to 4094")
                elif k:
                    # The number of the channel's own key
                    dmr_kid = number(k.group(1), line)
                    if not 0 <= dmr_kid <= 255:
                        raise ListError(f"line {line}: key ID {dmr_kid}: "
                                        "0 to 255")
                elif r:
                    # The slot heard: 1, 2 or BOTH; kept in rxTone's bits 5-6
                    v = r.group(1).strip().upper()
                    if v not in ("1", "2", "BOTH"):
                        raise ListError(f"line {line}: receive slot {v}: "
                                        "1, 2 or BOTH")
                    dmr_rs = 3 if v == "BOTH" else int(v)
                elif m:
                    dmr_cc = number(m.group(1), line)
                    if not 0 <= dmr_cc <= 15:
                        raise ListError(f"line {line}: colour code {dmr_cc}: "
                                        "0 to 15")
                elif t:
                    dmr_ts = number(t.group(1), line)
                    if dmr_ts not in (1, 2):
                        raise ListError(f"line {line}: timeslot {dmr_ts}: "
                                        "1 or 2")
                else:
                    rest.append(a)
            args = args[:want] + rest
        # NXDN channels: NXDN96 may come anywhere after the frequency
        nxdn96 = False
        if name == "NXDN_CHANNEL":
            rest = [a for a in args[want:] if a.strip() != "NXDN96"]
            nxdn96 = len(rest) < len(args[want:])
            args = args[:want] + rest
        # dPMR channels: CC(n), the channel code, TX or TX(hz) and TO("ID"),
        # each once, may come after the frequency
        dpmr = {}
        if name == "DPMR_CHANNEL":
            for a in args[want:]:
                m = re.fullmatch(r"(CC|TX|TO)(?:\((.+)\))?", a.strip())
                if not m or m.group(1) in dpmr \
                        or (m.group(2) is None and m.group(1) != "TX"):
                    raise ListError(f"line {line}: {a.strip()!r}: CC(n), TX "
                                    "or TX(hz) and TO(\"ID\") may follow a "
                                    "dPMR channel's frequency, once each")
                word, v = m.groups()
                if word == "CC":
                    dpmr[word] = number(v, line)
                    if not 0 <= dpmr[word] <= 63:
                        raise ListError(f"line {line}: channel code "
                                        f"{dpmr[word]}: 0 to 63")
                elif word == "TO":
                    dpmr[word] = dpmr_id(string(v, line).decode(), line)
                else:
                    dpmr[word] = 0 if v is None else number(v, line)
                    if v is not None and not 1 <= dpmr[word] < 1 << 32:
                        raise ListError(f"line {line}: bad frequency "
                                        f"{a.strip()}")
            if "TO" in dpmr and "TX" not in dpmr:
                raise ListError(f"line {line}: TO(\"ID\") needs TX")
            args = args[:want]
        # P25 channels: TX may follow, then the talkgroup and radio ID
        p25_tx = None
        p25_nac = None
        p25_txhz = 0
        dstar_rpt = 0
        if name in ("P25_CHANNEL", "DSTAR_CHANNEL", "YSF_CHANNEL",
                    "M17_CHANNEL", "DMR_CHANNEL", "NXDN_CHANNEL"):
            # NAC(0x293) (P25), RPT("...") (D-STAR) and TX(hz) may come anywhere
            # after the frequency
            rest = []
            for a in args[want:]:
                w = a.strip()
                m = re.fullmatch(r"NAC\((.+)\)", w) \
                    if name == "P25_CHANNEL" else None
                if m:
                    p25_nac = number(m.group(1), line)
                    if not 0 <= p25_nac <= 0xFFE:
                        raise ListError(f"line {line}: NAC {w}: 0x000 to "
                                        "0xFFE")
                    continue
                m = re.fullmatch(r"TX\((.+)\)", w)
                r = re.fullmatch(r"RPT\((.+)\)", w) \
                    if name == "DSTAR_CHANNEL" else None
                if r:
                    dstar_rpt = dstar_word(string(r.group(1), line).decode(),
                                           line)
                    continue
                if m:
                    p25_txhz = number(m.group(1), line)
                    if not 1 <= p25_txhz < 1 << 32:
                        raise ListError(f"line {line}: bad frequency {w}")
                    w = "TX"
                rest.append(w)
            args = args[:want] + rest
        if name == "P25_CHANNEL" and len(args) in (want + 1, want + 3):
            if args[want].strip() != "TX":
                raise ListError(f"line {line}: {args[want].strip()!r}: TX "
                                "or TX(hz)")
            p25_tg = p25_id = 0
            if len(args) == want + 3:
                p25_tg = number(args[want + 1], line)
                p25_id = number(args[want + 2], line)
                if not 1 <= p25_tg <= 65535:
                    raise ListError(f"line {line}: talkgroup {p25_tg}: 1 to "
                                    "65535")
                if not 1 <= p25_id < 1 << 24:
                    raise ListError(f"line {line}: radio ID {p25_id}: 1 to "
                                    "16777215")
            p25_tx = (p25_tg, p25_id)
            args = args[:want]
        if name in ("DMR_CHANNEL", "NXDN_CHANNEL", "DSTAR_CHANNEL",
                    "YSF_CHANNEL", "M17_CHANNEL") and len(args) == want + 1:
            tx_word = args[-1].strip()
            words = ("TX", "RX_ONLY", "CC", "TRUNK") \
                if name in ("DMR_CHANNEL", "NXDN_CHANNEL") \
                else ("TX", "RX_ONLY")
            if tx_word not in words:
                raise ListError(f"line {line}: {tx_word!r}: "
                                + ", ".join(words[:-1]) + " or " + words[-1])
            args = args[:-1]
        if len(args) != want:
            raise ListError(f"line {line}: {name} takes {want} arguments")
        if name == "CPS_CHANNEL":
            freq = number(args[1], line)
            mode = number(args[2], line)
            if mode not in MODE_NAMES:
                raise ListError(f"line {line}: unknown mode {args[2]}")
            if not 1 <= freq < 1 << 32:
                raise ListError(f"line {line}: bad frequency {args[1]}")
            channels.append((freq, freq, string(args[0], line), mode, BW_25,
                             RX_ONLY, 0, 0, 0, 0))
        elif name == "FM_CHANNEL":
            rx = number(args[1], line)
            tx = number(args[2], line)
            # AM: receive only, the AM demodulator (bit 1 of the width)
            am = args[3].strip().upper() == "AM"
            width = 25000 if am else number(args[3], line)
            if not 1 <= rx < 1 << 32:
                raise ListError(f"line {line}: bad frequency {args[1]}")
            if not 0 <= tx < 1 << 32:
                raise ListError(f"line {line}: bad frequency {args[2]}")
            if width not in (12500, 25000):
                raise ListError(f"line {line}: width {args[3]}: 12500 or "
                                f"25000")
            rxt, rxd, rxi = tone(args[4], line)
            txt, txd, txi = tone(args[5], line)
            tflags = ((RX_DCS if rxd else 0) | (TX_DCS if txd else 0)
                      | (RX_DCS_INV if rxi else 0) | (TX_DCS_INV if txi else 0))
            channels.append((rx, tx if tx else rx, string(args[0], line),
                             OPMODES["OPMODE_FM"],
                             (BW_25 | 2) if am else
                             BW_12_5 if width == 12500 else BW_25,
                             0 if tx and not am else RX_ONLY, rxt, txt,
                             tflags, 0))
        elif name == "TETRA_ID":
            v = number(args[2], line, filters)
            ids.append((ssi(args[0], line), string(args[1], line),
                        v & 0xFFFFFFFF, v >> 32))
        elif name == "TETRA_LA":
            las.append((number(args[0], line) & 0xFFFF,
                        string(args[1], line)))
        elif name == "TETRA_ID_RANGE":
            fmt = string(args[2], line)
            conv = FORMAT_RE.findall(fmt.decode())
            if [c for c in conv if c != "%"] != [c for c in conv
                                                  if c.endswith("u")] \
                    or sum(c.endswith("u") for c in conv) != 1:
                raise ListError(f"line {line}: the name needs exactly one "
                                "%u, e.g. \"Run %u\"")
            v = number(args[4], line, filters)
            ranges.append((ssi(args[0], line), ssi(args[1], line), fmt,
                           number(args[3], line), v & 0xFFFFFFFF, v >> 32))
        elif name == "DMR_CHANNEL":
            freq = number(args[1], line)
            if not 1 <= freq < 1 << 32:
                raise ListError(f"line {line}: bad frequency {args[1]}")
            key = string(args[2], line).decode()
            if key:
                if not re.fullmatch(r"[0-9A-Fa-f]{1,10}", key):
                    raise ListError(f"line {line}: key {key!r}: 1 to 10 hex "
                                    "digits")
                keys.append((len(channels),
                             DMR_KEY_ID if dmr_kid is None else dmr_kid,
                             int(key, 16).to_bytes(5, "big")))
            elif dmr_kid is not None:
                raise ListError(f"line {line}: KID(n) needs a key")
            # The colour code + 1 in rxTone, the timeslot sent in txTone; 0
            # for none (Settings > DMR's)
            # A trunked system's channels never transmit; the logical
            # channel number in the 2 spare bytes
            flags = {"RX_ONLY": RX_ONLY, "CC": RX_ONLY | CONTROL,
                     "TRUNK": RX_ONLY | TRAFFIC}.get(tx_word, 0)
            if dmr_lcn and not flags & (CONTROL | TRAFFIC):
                raise ListError(f"line {line}: LCN(n) needs CC or TRUNK")
            channels.append((freq, p25_txhz or freq, string(args[0], line),
                             OPMODES["OPMODE_DMR"], BW_12_5, flags,
                             (0 if dmr_cc is None else dmr_cc + 1)
                             | dmr_rs << 5, dmr_ts,
                             0, dmr_lcn))
        elif name == "NXDN_CHANNEL":
            freq = number(args[1], line)
            if not 1 <= freq < 1 << 32:
                raise ListError(f"line {line}: bad frequency {args[1]}")
            flags = {"TX": 0, "CC": RX_ONLY | CONTROL,
                     "TRUNK": RX_ONLY | TRAFFIC}.get(tx_word, RX_ONLY)
            if nxdn96:
                flags |= NXDN96
                if tx_word == "TX":
                    flags |= RX_ONLY | NXDN96_TX
            channels.append((freq, p25_txhz or freq, string(args[0], line),
                             OPMODES["OPMODE_NXDN"], BW_12_5, flags,
                             0, 0, 0, 0))
        elif name == "DPMR_CHANNEL":
            freq = number(args[1], line)
            if not 1 <= freq < 1 << 32:
                raise ListError(f"line {line}: bad frequency {args[1]}")
            # The channel code + 1 in rxTone, the ID called in the tone flags
            # and the 2 spare bytes, 0 for none (Settings > dPMR's)
            to = dpmr.get("TO", 0)
            channels.append((freq, dpmr.get("TX") or freq,
                             string(args[0], line),
                             OPMODES["OPMODE_DPMR"], BW_12_5,
                             RX_ONLY | (DPMR_TX if "TX" in dpmr else 0),
                             dpmr.get("CC", -1) + 1, 0, to & 0xFF, to >> 8))
        elif name in ("P25_CHANNEL", "DSTAR_CHANNEL", "YSF_CHANNEL",
                      "M17_CHANNEL"):
            freq = number(args[1], line)
            if not 1 <= freq < 1 << 32:
                raise ListError(f"line {line}: bad frequency {args[1]}")
            mode = {"P25_CHANNEL": "OPMODE_P25", "DSTAR_CHANNEL": "OPMODE_DSTAR",
                    "YSF_CHANNEL": "OPMODE_YSF",
                    "M17_CHANNEL": "OPMODE_M17"}[name]
            flags = 0 if (name != "P25_CHANNEL" and tx_word == "TX") \
                else RX_ONLY
            if name == "M17_CHANNEL" and tx_word != "RX_ONLY":
                flags = 0  # Transmits unless inhibited
            rxt = txt = tflags = ext = 0
            bw = BW_25 if name == "M17_CHANNEL" else BW_12_5
            if name == "P25_CHANNEL" and p25_nac is not None:
                # NAC + 1 (0: none) in the bandwidth byte's bits 1-7 and
                # the flags' bits 3-7
                v = p25_nac + 1
                bw |= (v & 0x7F) << 1
                flags |= (v >> 7) << 3
            if name == "P25_CHANNEL" and p25_tx is not None:
                # Transmits; its talkgroup in the tone bytes, its radio ID in
                # the tone flags and the 2 spare bytes (0: Settings > P25)
                flags &= ~RX_ONLY
                tg, ident = p25_tx
                rxt, txt = tg & 0xFF, tg >> 8
                tflags, ext = ident & 0xFF, ident >> 8
            if dstar_rpt:
                if flags & RX_ONLY:
                    raise ListError(f"line {line}: RPT(\"...\") needs TX")
                rxt, txt = dstar_rpt & 0xFF, dstar_rpt >> 8 & 0xFF
                tflags, ext = dstar_rpt >> 16 & 0xFF, dstar_rpt >> 24
            channels.append((freq, p25_txhz or freq, string(args[0], line),
                             OPMODES[mode], bw, flags, rxt, txt, tflags,
                             ext))
        elif name == "DMR_ID":
            ident = number(args[0], line)
            if not 1 <= ident < 1 << 24:
                raise ListError(f"line {line}: DMR ID {args[0]}: 1 to "
                                f"16777215")
            if ident in dmr:
                raise ListError(f"line {line}: DMR ID {ident} twice")
            dmr[ident] = string(args[1], line)
        elif name == "NXDN_ID":
            ident = number(args[0], line)
            if not 1 <= ident < 1 << 16:
                raise ListError(f"line {line}: NXDN ID {args[0]}: 1 to 65535")
            if ident | NXDN_NAME_FLAG in dmr:
                raise ListError(f"line {line}: NXDN ID {ident} twice")
            dmr[ident | NXDN_NAME_FLAG] = string(args[1], line)
            if tg_mask:
                tgf[ident | NXDN_NAME_FLAG] = tg_mask
        elif name == "P25_TG":
            ident = number(args[0], line)
            if not 1 <= ident < 1 << 16:
                raise ListError(f"line {line}: P25 talkgroup {args[0]}: 1 to "
                                f"65535")
            if any(k & (P25_NAME_FLAG | 0x00FFFFFF | NXDN_NAME_FLAG)
                   == ident | P25_NAME_FLAG for k in dmr):
                raise ListError(f"line {line}: P25 talkgroup {ident} twice")
            dmr[ident | P25_NAME_FLAG | p25_flags] = string(args[1], line)
            if tg_mask:
                tgf[ident | P25_NAME_FLAG] = tg_mask

    pkeys = privacy_keys([i for i in items if i[1] == "KEY"], channels)
    zones = parse_zones(items, len(channels))
    places = parse_places(items)
    return (channels, filter_names, ids, las, ranges,
            (dmr, keys, tgf, pkeys, zones, places))


def degrees(arg, line, limit):
    """A latitude or longitude in degrees, as millionths."""
    a = arg.strip()
    if not re.fullmatch(r"[+-]?([0-9]+(\.[0-9]*)?|\.[0-9]+)", a) \
            or abs(float(a)) > limit:
        raise ListError(f"line {line}: {arg}: degrees, -{limit} to {limit}")
    return math.floor(float(a) * 1e6 + 0.5)


def parse_places(items):
    """PLACE(lat, lon) says where the channels after it are, up to the next
    PLACE; PLACE() ends it. Returns [(channel index, lat, lon)]."""
    out, current, at = [], None, 0
    for line, name, args in items:
        if name == "PLACE":
            if len(args) == 0 or (len(args) == 1 and args[0].strip() == ""):
                current = None
            elif len(args) == 2:
                current = (degrees(args[0], line, 90),
                           degrees(args[1], line, 180))
            else:
                raise ListError(f"line {line}: PLACE(latitude, longitude)")
        elif name in CHANNEL_MACROS:
            if current is not None:
                out.append((at, *current))
            at += 1
    return out


def parse_zones(items, count):
    """ZONE("Name") puts the channels after it in that zone, up to the next
    ZONE; ZONE() ends one. A name given again adds to that zone. Returns
    [(name bytes, [channel indexes])] in the order first named."""
    zones, order, current, at = {}, [], None, 0
    for line, name, args in items:
        if name == "ZONE":
            if len(args) == 0 or (len(args) == 1 and args[0].strip() == ""):
                current = None
                continue
            if len(args) != 1:
                raise ListError(f'line {line}: ZONE("Name")')
            z = string(args[0], line)
            if not z or len(z) > 15:
                raise ListError(f"line {line}: zone name of 1 to 15 bytes")
            if z not in zones:
                if len(zones) == MAX_ZONES:
                    raise ListError(f"line {line}: at most {MAX_ZONES} zones")
                zones[z] = []
                order.append(z)
            current = z
        elif name in CHANNEL_MACROS:
            if current is not None:
                zones[current].append(at)
            at += 1
    if at != count:
        raise ListError("zones: channel count mismatch")
    return [(z, zones[z]) for z in order if zones[z]]


def privacy_keys(items, channels):
    """The KEY entries: (channel index or KEY_EVERY, protocol, algorithm,
    key ID, 5 key bytes), a channel's own before those for every channel."""
    out, seen, named = [], set(), set()

    def is_pattern(args):
        return len(args) == 5 and string(args[4], 0).endswith(b"*")

    prefix_used = is_pattern

    # A channel named exactly wins over a name pattern (KEY "GO*" for a
    # system, another key for one of its channels)
    items = [i for i in items if not is_pattern(i[2])] + \
        [i for i in items if is_pattern(i[2])]
    for line, _, args in items:
        if len(args) not in (4, 5):
            raise ListError(f"line {line}: KEY(NXDN, SCRAMBLER, key_id, key) "
                            "or KEY(DMR, BP, 0, index), then a channel name")
        proto, alg = args[0].strip(), args[1].strip()
        if proto not in KEY_PROTOS:
            raise ListError(f"line {line}: KEY protocol {proto!r}: "
                            + " or ".join(KEY_PROTOS))
        if alg not in KEY_ALGS:
            raise ListError(f"line {line}: KEY algorithm {alg!r}: "
                            + " or ".join(KEY_ALGS))
        alg_code, alg_proto = KEY_ALGS[alg]
        allowed = (alg_proto,) if isinstance(alg_proto, str) else alg_proto
        if proto not in allowed:
            raise ListError(f"line {line}: {alg} is {' or '.join(allowed)}'s, "
                            f"not {proto}'s")
        key_id = number(args[2], line)
        if alg == "SCRAMBLER":
            value = number(args[3], line)
            if not 0 <= key_id <= 255:
                raise ListError(f"line {line}: key ID {args[2]}: 0 to 255")
            if proto == "DPMR" and key_id != 0:
                raise ListError(f"line {line}: dPMR's scrambler sends no key "
                                "ID: use 0")
            if not 1 <= value <= 32767:
                raise ListError(f"line {line}: scrambler key {args[3]}: 1 to "
                                "32767")
            key, keylen = struct.pack("<H8x", value), 2
        elif alg == "BP":
            value = number(args[3], line)
            if key_id != 0:
                raise ListError(f"line {line}: Basic Privacy sends no key ID: "
                                "use 0")
            if not 1 <= value <= 255:
                raise ListError(f"line {line}: Basic Privacy key {args[3]}: "
                                "1 to 255")
            key, keylen = struct.pack("<B9x", value), 1
        elif alg == "HBP":
            if key_id != 0:
                raise ListError(f"line {line}: Hytera Basic Privacy sends no "
                                "key ID: use 0")
            h = args[3].strip()
            if len(h) not in (10, 32, 64) or any(
                    c not in "0123456789abcdefABCDEF" for c in h):
                raise ListError(f"line {line}: Hytera Basic Privacy key "
                                f"{args[3]}: exactly 10, 32 or 64 hex digits "
                                "(40, 128 or 256 bits)")
            key, keylen = bytes.fromhex(h), len(h) // 2
        elif alg == "AES256":
            if not 0 <= key_id <= 255:
                raise ListError(f"line {line}: key ID {args[2]}: 0 to 255")
            h = args[3].strip()
            if len(h) != 64 or any(c not in "0123456789abcdefABCDEF"
                                   for c in h):
                raise ListError(f"line {line}: AES-256 key {args[3]}: "
                                "exactly 64 hex digits (256 bits)")
            key, keylen = bytes.fromhex(h), 32
        else:
            if not 0 <= key_id <= 255:
                raise ListError(f"line {line}: key ID {args[2]}: 0 to 255")
            h = args[3].strip()
            if len(h) != 20 or any(c not in "0123456789abcdefABCDEF"
                                   for c in h):
                raise ListError(f"line {line}: TETRA TEA key {args[3]}: "
                                "exactly 20 hex digits (80 bits)")
            key, keylen = bytes.fromhex(h), 10
        if len(args) == 5:
            pattern = string(args[4], line)
            mode = KEY_PROTO_MODES[proto]
            prefix = pattern.endswith(b"*")
            stem = pattern[:-1] if prefix else pattern
            targets = [i for i, c in enumerate(channels)
                       if c[3] == mode and (c[2].startswith(stem) if prefix
                                            else c[2] == stem)]
            if not targets:
                raise ListError(f"line {line}: no {proto} channel named "
                                f"{pattern.decode()!r}")
        else:
            targets = [KEY_EVERY]
        for t in targets:
            k = (t, KEY_PROTOS[proto], key_id)
            if prefix_used(args) and k in named:
                continue
            if k in seen:
                where = "every channel" if t == KEY_EVERY else \
                    f"channel {channels[t][2].decode()!r}"
                raise ListError(f"line {line}: a second {proto} key ID "
                                f"{key_id} for {where}")
            seen.add(k)
            if len(args) == 5 and not prefix_used(args):
                named.add(k)
            out.append((t, KEY_PROTOS[proto], alg_code, key_id, keylen,
                        key))
    if len(out) > 0xFFFF:
        raise ListError("too many keys")
    return out


def build_dmr(dmr, keys, force=False):
    """The DMR contacts and keys extension; empty without either, unless
    forced (privacy keys follow it)."""
    if not dmr and not keys and not force:
        return b""
    strings, offsets, body = bytearray(), {}, bytearray()
    for ident in sorted(dmr):
        name = dmr[ident]
        if name not in offsets:
            offsets[name] = len(strings)
            strings.extend(name + b"\0")
        body += struct.pack("<II", ident, offsets[name])
    for channel, key_id, key in keys:
        body += struct.pack("<HB5s", channel, key_id, key)
    if not strings:
        strings += b"\0"
    rest = bytes(body) + bytes(strings)
    return struct.pack("<4sHHIIHH", DMR_MAGIC, DMR_VERSION, len(dmr),
                       DMR_HEADER_SIZE + len(rest),
                       zlib.crc32(rest) & 0xFFFFFFFF, len(keys), 0) + rest


def build_tgf(tgf, force=False):
    """The NXDN and P25 talkgroup filters extension; empty without any,
    unless forced (privacy keys follow it)."""
    if not tgf and not force:
        return b""
    body = b"".join(struct.pack("<II", k, tgf[k]) for k in sorted(tgf))
    return struct.pack("<4sHHII", TGF_MAGIC, TGF_VERSION, len(tgf),
                       TGF_HEADER_SIZE + len(body),
                       zlib.crc32(body) & 0xFFFFFFFF) + body


def build_keys(pkeys, force=False):
    """The privacy keys extension; empty without any, unless forced (zones
    follow it)."""
    if not pkeys and not force:
        return b""
    body = b"".join(struct.pack("<HBBBB32s2x", ch, proto, alg, kid, klen, key)
                    for ch, proto, alg, kid, klen, key in pkeys)
    return struct.pack("<4sHHII", KEYS_MAGIC, KEYS_VERSION, len(pkeys),
                       KEYS_HEADER_SIZE + len(body),
                       zlib.crc32(body) & 0xFFFFFFFF) + body


def build_zones(zones, force=False):
    """The zones extension; empty without any, unless forced (places follow
    it)."""
    if not zones and not force:
        return b""
    strings, recs, idx = bytearray(), bytearray(), bytearray()
    for name, chans in zones:
        recs += struct.pack("<IHH", len(strings), len(idx) // 2, len(chans))
        strings += name + b"\0"
        idx += b"".join(struct.pack("<H", c) for c in chans)
    body = bytes(recs) + bytes(idx) + bytes(strings)
    return struct.pack("<4sHHII", ZONE_MAGIC, ZONE_VERSION, len(zones),
                       ZONE_HEADER_SIZE + len(body),
                       zlib.crc32(body) & 0xFFFFFFFF) + body


def build_places(places):
    """The places extension; empty without any."""
    if not places:
        return b""
    body = b"".join(struct.pack("<HHii", c, 0, lat, lon)
                    for c, lat, lon in places)
    return struct.pack("<4sHHII", PLACE_MAGIC, PLACE_VERSION, len(places),
                       PLACE_HEADER_SIZE + len(body),
                       zlib.crc32(body) & 0xFFFFFFFF) + body


def build(lists):
    channels, filter_names, ids, las, ranges, \
        (dmr, keys, tgf, pkeys, zones, places) = lists
    strings, offsets = bytearray(), {}

    def ref(s):
        if s not in offsets:
            offsets[s] = len(strings)
            strings.extend(s + b"\0")
        return offsets[s]

    body = bytearray()
    for rx, tx, name, mode, bw, flags, rxt, txt, tflags, ext in channels:
        body += struct.pack("<IIIBBBBBBH", rx, tx, ref(name), mode, bw, flags,
                            rxt, txt, tflags, ext)
    for name in filter_names:
        body += struct.pack("<I", ref(name))
    for ident, name, mask, prio in ids:
        body += struct.pack("<III", ident | prio << 24, ref(name), mask)
    for la, name in las:
        body += struct.pack("<HxxI", la, ref(name))
    for first, last, fmt, base, mask, prio in ranges:
        body += struct.pack("<IIIII", first | prio << 24, last, ref(fmt),
                            base, mask)
    if not strings:
        strings += b"\0"

    str_at = HEADER_SIZE + len(body)
    rest = bytes(body) + bytes(strings)
    size = HEADER_SIZE + len(rest)
    header = struct.pack("<4sHHII6HI", b"OCHL", VERSION, HEADER_SIZE, size,
                         zlib.crc32(rest) & 0xFFFFFFFF, len(channels),
                         len(filter_names), len(ids), len(las), len(ranges),
                         0, str_at)
    image = header + rest
    place_ext = build_places(places)
    zone_ext = build_zones(zones, force=bool(place_ext))
    keys_ext = build_keys(pkeys, force=bool(zone_ext))
    # The zones follow the keys, which follow the talkgroup filters, which
    # follow the DMR extension: with a later one, the earlier ones are
    # there, empty if need be
    ext = build_dmr(dmr, keys, force=bool(keys_ext))
    if ext:
        image += b"\0" * (-len(image) % 4) + ext
        # The talkgroup filters follow the DMR extension, which holds the
        # talkgroups they name
        tgf_ext = build_tgf(tgf, force=bool(keys_ext))
        if tgf_ext:
            image += b"\0" * (-len(image) % 4) + tgf_ext
            if keys_ext:
                image += b"\0" * (-len(image) % 4) + keys_ext
                if zone_ext:
                    image += b"\0" * (-len(image) % 4) + zone_ext
                    if place_ext:
                        image += b"\0" * (-len(image) % 4) + place_ext
    return image


def show(data):
    if len(data) < HEADER_SIZE or data[:4] != b"OCHL":
        raise ListError("not a channel list image (no OCHL at the start)")
    (_, ver, hsize, size, crc, nc, nf, ni, nl, nr, _,
     str_at) = struct.unpack_from("<4sHHII6HI", data)
    if ver not in READ_VERSIONS or hsize != HEADER_SIZE:
        raise ListError(f"version {ver}, this script reads "
                        f"{', '.join(map(str, READ_VERSIONS))}")
    if zlib.crc32(data[HEADER_SIZE:size]) & 0xFFFFFFFF != crc:
        raise ListError("bad CRC: the image is damaged")

    def s(ref):
        end = data.index(b"\0", str_at + ref)
        return data[str_at + ref:end].decode("ascii")

    at = HEADER_SIZE
    print(f"{size} bytes: {nc} channels, {nf} filters, {ni} identities, "
          f"{nl} location areas, {nr} ranges")
    fnames = ["All"]
    channel_names = {}
    for i in range(nc):
        rx, tx, name, mode, bw, flags, rxt, txt, tflags, ext = \
            struct.unpack_from("<IIIBBBBBBH", data, at)
        channel_names[i] = s(name)
        at += 20
        extra = ""
        if mode == OPMODES["OPMODE_FM"]:
            def t(v, dcs, inv):
                if not v & TONE_ON:
                    return "-"
                if dcs and (v & 0x7F) < len(DCS):
                    return f"D{DCS[v & 0x7F]:03o}{'I' if inv else 'N'}"
                if (v & 0x7F) >= len(CTCSS):
                    return "-"
                c = CTCSS[v & 0x7F]
                return f"{c // 10}.{c % 10}"
            extra = (" AM" if bw & 2 else
                     f" {'12.5' if (bw & 1) == BW_12_5 else '25'} kHz")
            extra += (
                     f" tones {t(rxt, tflags & RX_DCS, tflags & RX_DCS_INV)}"
                     f"/{t(txt, tflags & TX_DCS, tflags & TX_DCS_INV)}")
            if flags & RX_ONLY:
                extra += " RX only"
            elif tx != rx:
                extra += f" TX {tx / 1e6:.5f}"
        elif mode in (OPMODES["OPMODE_DMR"], OPMODES["OPMODE_NXDN"],
                      OPMODES["OPMODE_P25"], OPMODES["OPMODE_DSTAR"],
                      OPMODES["OPMODE_YSF"], OPMODES["OPMODE_M17"],
                      OPMODES["OPMODE_DPMR"]):
            nxdn96 = mode == OPMODES["OPMODE_NXDN"] and flags & NXDN96
            rx_only = not flags & NXDN96_TX if nxdn96 else flags & RX_ONLY
            if mode == OPMODES["OPMODE_DPMR"]:
                rx_only = not flags & DPMR_TX
            extra = " RX only" if rx_only else " TX"
            if flags & CONTROL:
                extra += " control"
            if flags & TRAFFIC:
                extra += " traffic"
            if mode == OPMODES["OPMODE_DMR"] and ext:
                extra += f" LCN{ext}"
            if nxdn96:
                extra += " NXDN96"
            if mode == OPMODES["OPMODE_DMR"] and rxt & 0x1f:
                extra += f" CC{(rxt & 0x1f) - 1}"
            if mode == OPMODES["OPMODE_DPMR"] and rxt:
                extra += f" CC{rxt - 1}"
            if mode == OPMODES["OPMODE_DPMR"] and not rx_only:
                if tx != rx:
                    extra += f" TX {tx / 1e6:.5f}"
                if tflags or ext:
                    extra += f" to {dpmr_id_text(tflags | ext << 8)}"
            if mode == OPMODES["OPMODE_DMR"] and rxt >> 5 & 3:
                extra += " RS" + ("BOTH" if rxt >> 5 & 3 == 3
                                  else str(rxt >> 5 & 3))
            if mode == OPMODES["OPMODE_DMR"] and txt in (1, 2):
                extra += f" TS{txt}"
            if mode == OPMODES["OPMODE_P25"] and (rxt or txt):
                extra += f" TG {rxt | txt << 8} ID {tflags | ext << 8}"
            if mode == OPMODES["OPMODE_P25"]:
                v = (bw >> 1) | (flags >> 3) << 7
                if v:
                    extra += f" NAC {v - 1:03X}"
                if tx != rx:
                    extra += f" TX {tx / 1e6:.5f}"
            if mode == OPMODES["OPMODE_DSTAR"]:
                w = rxt | txt << 8 | tflags << 16 | ext << 24
                if w >> 3:
                    extra += f" RPT {dstar_text(w)}"
            if mode in (OPMODES["OPMODE_YSF"], OPMODES["OPMODE_DSTAR"],
                        OPMODES["OPMODE_M17"]) \
                    and tx != rx:
                extra += f" TX {tx / 1e6:.5f}"
        print(f"  {i + 1:3}. {s(name):16} {rx / 1e6:11.5f} "
              f"{MODE_NAMES.get(mode, mode)}{extra}")
    for i in range(nf):
        fnames.append(s(struct.unpack_from("<I", data, at)[0]))
        at += 4
    print("  filters: " + ", ".join(fnames))

    def masks(m, prio):
        names = [fnames[b] for b in range(1, min(len(fnames), 31))
                 if m >> b & 1]
        return ", ".join(names + (["alarm"] if m & 1 else [])
                         + (["save"] if m & TF_SAVE else [])
                         + (["radio"] if prio & 16 else [])
                         + ([f"priority {prio & 15}"] if prio & 15 else []))

    for _ in range(ni):
        ident, name, mask = struct.unpack_from("<III", data, at)
        at += 12
        print(f"  {ident & SSI_MASK:>9} {s(name):24} "
              f"{masks(mask, ident >> 24)}")
    for _ in range(nl):
        la, name = struct.unpack_from("<HxxI", data, at)
        at += 8
        print(f"  LA {la:<6} {s(name)}")
    for _ in range(nr):
        first, last, fmt, base, mask = struct.unpack_from("<IIIII", data, at)
        at += 20
        print(f"  {first & SSI_MASK}-{last} {s(fmt)!r} - {base}  "
              f"{masks(mask, first >> 24)}")

    ext = size + (-size % 4)
    if data[ext:ext + 4] == DMR_MAGIC:
        _, ver, n, esize, ecrc, nk, _ = struct.unpack_from("<4sHHIIHH", data,
                                                           ext)
        if ver != DMR_VERSION or zlib.crc32(
                data[ext + DMR_HEADER_SIZE:ext + esize]) & 0xFFFFFFFF != ecrc:
            print("  DMR contacts: damaged, not used")
            return
        names = ext + DMR_HEADER_SIZE + 8 * n + 8 * nk
        tgf_masks = {}
        tgf_at = ext + esize + (-esize % 4)
        if data[tgf_at:tgf_at + 4] == TGF_MAGIC:
            _, tver, tn, tsize, tcrc = struct.unpack_from("<4sHHII", data,
                                                          tgf_at)
            body = data[tgf_at + TGF_HEADER_SIZE:tgf_at + tsize]
            if tver == TGF_VERSION and zlib.crc32(body) & 0xFFFFFFFF == tcrc:
                for i in range(tn):
                    k, m = struct.unpack_from("<II", body, 8 * i)
                    tgf_masks[k] = m
            else:
                print("  talkgroup filters: damaged, not used")
            keys_at = tgf_at + tsize + (-tsize % 4)
            if data[keys_at:keys_at + 4] == KEYS_MAGIC:
                show_keys(data, keys_at, channel_names)
        for i in range(nk):
            channel, kid, key = struct.unpack_from(
                "<HB5s", data, ext + DMR_HEADER_SIZE + 8 * n + 8 * i)
            print(f"  channel {channel + 1}: Enhanced Privacy key "
                  f"{key.hex().upper()}, key ID {kid}")
        print(f"  DMR contacts: {n}")
        for i in range(n):
            ident, ref = struct.unpack_from("<II", data,
                                            ext + DMR_HEADER_SIZE + 8 * i)
            end = data.index(b"\0", names + ref)
            extra = ""
            if ident & P25_NAME_FLAG:
                prio = (ident >> P25_PRIO_SHIFT) & 15
                extra = "  P25" + (" skip" if ident & P25_SKIP else "") + \
                    (" encrypted" if ident & P25_ENC else "") + \
                    (f" priority {prio}" if prio else "")
            elif ident & NXDN_NAME_FLAG:
                extra = "  NXDN"
            key = ident & (0xFFFF | NXDN_NAME_FLAG | P25_NAME_FLAG)
            if key in tgf_masks:
                extra += "  " + masks(tgf_masks[key], 0)
            print(f"  {ident & SSI_MASK:>9} {data[names + ref:end].decode()}"
                  f"{extra}")


def show_keys(data, at, channel_names):
    _, ver, n, ksize, kcrc = struct.unpack_from("<4sHHII", data, at)
    body = data[at + KEYS_HEADER_SIZE:at + ksize]
    # v1 (0.6.0 and before): 12-byte records with a 5-byte key
    rec = {KEYS_VERSION: 40, 1: 12}.get(ver)
    if rec is None or zlib.crc32(body) & 0xFFFFFFFF != kcrc:
        print("  privacy keys: damaged, not used")
        return
    protos = {v: k for k, v in KEY_PROTOS.items()}
    algs = {v[0]: k for k, v in KEY_ALGS.items()}
    print(f"  privacy keys: {n}")
    for i in range(n):
        if rec == 40:
            ch, proto, alg, kid, klen, key = struct.unpack_from(
                "<HBBBB32s2x", body, 40 * i)
        else:
            ch, proto, alg, kid, key = struct.unpack_from(
                "<HBBBx5sx", body, 12 * i)
            klen = 5
        where = "every channel" if ch == KEY_EVERY else \
            f"channel {ch + 1} {channel_names.get(ch, '?')}"
        aname = algs.get(alg)
        if aname == "BP":
            value = key[0]
        elif aname and (aname.startswith("TEA")
                        or aname in ("AES256", "HBP")):
            value = key[:klen].hex()
        else:
            value = struct.unpack_from("<H", key)[0]
        print(f"    {where}: {protos.get(proto, proto)} "
              f"{algs.get(alg, alg)} key ID {kid}, key {value}")
    zat = at + ksize + (-ksize % 4)
    if data[zat:zat + 4] == ZONE_MAGIC:
        show_zones(data, zat, channel_names)


def show_zones(data, at, channel_names):
    _, ver, n, zsize, zcrc = struct.unpack_from("<4sHHII", data, at)
    body = data[at + ZONE_HEADER_SIZE:at + zsize]
    if ver != ZONE_VERSION or zlib.crc32(body) & 0xFFFFFFFF != zcrc:
        print("  zones: damaged, not used")
        return
    total = sum(struct.unpack_from("<IHH", body, 8 * i)[2] for i in range(n))
    names_at = 8 * n + 2 * total
    print(f"  zones: {n}")
    for i in range(n):
        ref, first, count = struct.unpack_from("<IHH", body, 8 * i)
        end = body.index(b"\0", names_at + ref)
        chans = [struct.unpack_from("<H", body, 8 * n + 2 * (first + j))[0]
                 for j in range(count)]
        print(f"    {body[names_at + ref:end].decode()}: " + ", ".join(
            f"{c + 1} {channel_names.get(c, '?')}" for c in chans))
    pat = at + zsize + (-zsize % 4)
    if data[pat:pat + 4] == PLACE_MAGIC:
        show_places(data, pat, channel_names)


def show_places(data, at, channel_names):
    _, ver, n, psize, pcrc = struct.unpack_from("<4sHHII", data, at)
    body = data[at + PLACE_HEADER_SIZE:at + psize]
    if ver != PLACE_VERSION or zlib.crc32(body) & 0xFFFFFFFF != pcrc:
        print("  places: damaged, not used")
        return
    print(f"  places: {n}")
    for i in range(n):
        c, _, lat, lon = struct.unpack_from("<HHii", body, 12 * i)
        print(f"    {c + 1} {channel_names.get(c, '?')}: {lat / 1e6:.6f}, "
              f"{lon / 1e6:.6f}")


class Left(Exception):
    """A CSV row that can't be taken, and why."""


# Mode values of a CSV row. CHIRP's own: FM, NFM, AM, NAM, DMR, P25, NXDN,
# DV (D-STAR) and DN (Yaesu System Fusion); the others it does not have
CSV_MODES = ("FM", "NFM", "AM", "NAM", "DMR", "P25", "NXDN", "NXDN96", "DV",
             "DN", "DPMR", "M17", "TETRA")
# The modes that transmit unless told not to, as their text entries do
CSV_SENDS = ("FM", "NFM", "DMR", "M17")


def csv_number(r, column, low, high, base=10):
    """An optional column's number, None if it is empty."""
    v = r.get(column, "")
    if not v:
        return None
    digits = "[0-9A-Fa-f]" if base == 16 else "[0-9]"
    if base == 16:
        v = re.sub(r"^0[xX]", "", v)
    if not re.fullmatch(digits + "{1,9}", v) \
            or not low <= int(v, base) <= high:
        span = f"{low:03X} to {high:03X}" if base == 16 else f"{low} to {high}"
        raise Left(f"{column} is {span}")
    return int(v, base)


def csv_digital(r, name, mode, rx, tx, send, notes):
    """The text entry of a digital mode's CSV row."""
    words = []
    if mode == "DMR":
        cc = csv_number(r, "ColorCode", 0, 15)
        ts = csv_number(r, "TimeSlot", 1, 2)
        rs = r.get("RxSlot", "").upper()
        if rs not in ("", "1", "2", "BOTH"):
            raise Left("RxSlot is 1, 2 or Both")
        words += [f"CC({cc})"] if cc is not None else []
        words += [f"TS({ts})"] if ts is not None else []
        words += [f"RS({rs})"] if rs else []
    elif mode == "P25":
        nac = csv_number(r, "NAC", 0, 0xFFE, 16)
        words += [f"NAC({nac})"] if nac is not None else []
    elif mode == "NXDN96":
        words.append("NXDN96")
    elif mode == "DPMR":
        cc = csv_number(r, "ColorCode", 0, 63)
        words += [f"CC({cc})"] if cc is not None else []
    if r.get("Talkgroup") and mode not in ("P25", "DPMR"):
        notes.append(f"{name}: Talkgroup is only for P25 and dPMR")

    if send:
        words.append(f"TX({tx})" if tx != rx else "TX")
        if mode == "P25":
            tg = csv_number(r, "Talkgroup", 1, 65535)
            ident = csv_number(r, "RadioID", 1, 0xFFFFFF)
            if (tg is None) != (ident is None):
                raise Left("P25 takes Talkgroup and RadioID together")
            words += [str(tg), str(ident)] if tg is not None else []
        elif mode == "DV" and r.get("RPT1CALL"):
            rpt = r["RPT1CALL"].upper()
            try:
                dstar_word(rpt, 0)
            except (ListError, ValueError):
                raise Left("RPT1CALL is a callsign, a space and the module, "
                           "A to H")
            words.append(f'RPT("{rpt}")')
        elif mode == "DPMR" and r.get("Talkgroup"):
            try:
                dpmr_id(r["Talkgroup"], 0)
            except ListError:
                raise Left("Talkgroup is not a dPMR ID")
            words.append(f'TO("{r["Talkgroup"]}")')
    elif mode in ("DMR", "M17"):
        words.append("RX_ONLY")

    tail = "".join(", " + w for w in words)
    if mode == "TETRA":
        return f'CPS_CHANNEL("{name}", {rx}, OPMODE_TETRA)'
    if mode == "DMR":
        return f'DMR_CHANNEL("{name}", {rx}, ""{tail})'
    macro = {"NXDN96": "NXDN", "DV": "DSTAR", "DN": "YSF"}.get(mode, mode)
    return f'{macro}_CHANNEL("{name}", {rx}{tail})'


def csv_entries(text):
    """The entries for a CSV file of CHIRP's, what was left out of it and
    what was not taken of the rows that were: [why, for each]."""
    def tenths(v):
        return str(round(float(v or 88.5) * 10))

    def dcs(code, polarity):
        code = f"{int(code or 23):03d}"
        return f"D{code}{'I' if polarity == 'R' else 'N'}"

    out, zone, left, notes = [], "", [], []
    place = ()
    rows = csv.DictReader(io.StringIO(text.lstrip("\ufeff")))
    if not {"Name", "Frequency"} <= set(rows.fieldnames or ()):
        raise ListError("not a CSV file of CHIRP's: no Name and Frequency")
    for row in rows:
        r = {k: (v or "").strip() for k, v in row.items()
             if k and isinstance(v, str)}
        if not r.get("Frequency"):
            continue
        name = unicodedata.normalize("NFKD", r["Name"])
        name = "".join(c for c in name if " " <= c <= "~" and c not in '"\\')
        name = name.strip()[:16].strip() or r["Frequency"].rstrip("0")
        mode = r.get("Mode", "FM").upper() or "FM"
        try:
            if mode not in CSV_MODES:
                raise KeyError(mode)
            rx = round(float(r["Frequency"]) * 1e6)
            offset = round(float(r.get("Offset") or 0) * 1e6)
            tx = {"": rx, "+": rx + offset, "-": rx - offset,
                  "split": offset, "off": 0}[r.get("Duplex", "")]
            if not 1 <= rx < 1 << 32 or not 0 <= tx < 1 << 32:
                raise ValueError
            # Whether it transmits: TX yes or no, else as the mode's entry
            word = r.get("TX", "").lower()
            if word not in ("", "yes", "no"):
                raise Left("TX is yes or no")
            send = word == "yes" or (not word and mode in CSV_SENDS)
            if word == "yes" and mode in ("AM", "NAM", "TETRA"):
                raise Left(f"{mode} is receive only")
            if word == "yes" and not tx:
                raise Left("TX yes with Duplex off")
            send = send and tx != 0
            if mode in ("FM", "NFM", "AM", "NAM"):
                # What it sends, and what it opens to
                sends, hears = {
                    "": ("", ""), "Tone": ("Tone", ""),
                    "TSQL": ("TSQL", "Tone"), "DTCS": ("DTCS", "Same"),
                    "Cross": tuple((r.get("CrossMode") or "->").split("->")),
                }[r.get("Tone", "")]
                polarity = r.get("DtcsPolarity") or "NN"
                tx_tone = {"": lambda: "0",
                           "Tone": lambda: tenths(r.get("rToneFreq")),
                           "TSQL": lambda: tenths(r.get("cToneFreq")),
                           "DTCS": lambda: dcs(r.get("DtcsCode"), polarity[0]),
                           }[sends]()
                rx_tone = {"": lambda: "0",
                           "Tone": lambda: tenths(r.get("cToneFreq")),
                           "DTCS": lambda: dcs(r.get("RxDtcsCode"),
                                               polarity[1]),
                           "Same": lambda: dcs(r.get("DtcsCode"), polarity[1]),
                           }[hears]()
                for t in (tx_tone, rx_tone):
                    tone(t, 0)
                width = {"FM": "25000", "NFM": "12500"}.get(mode, "AM")
                if width == "AM":
                    tx_tone, rx_tone = "0", "0"
                entry = (f'FM_CHANNEL("{name}", {rx}, {tx if send else 0}, '
                         f'{width}, {rx_tone}, {tx_tone})')
            else:
                entry = csv_digital(r, name, mode, rx, tx, send, notes)
        except Left as e:
            left.append(f"{name}: {e}")
            continue
        except KeyError as e:
            left.append(f"{name}: {e.args[0]} is not taken")
            continue
        except (ValueError, OverflowError, ListError):
            left.append(f"{name}: a number or tone in it is not taken")
            continue
        into = "".join(c for c in r.get("Zone", "")
                       if " " <= c <= "~" and c not in '"\\')[:15].strip()
        if into != zone:
            zone = into
            out.append(f'ZONE("{zone}")' if zone else "ZONE()")
        here = ()
        lat, lon = r.get("Latitude", ""), r.get("Longitude", "")
        if lat or lon:
            try:
                degrees(lat, 0, 90), degrees(lon, 0, 180)
                here = (lat, lon)
            except ListError:
                notes.append(f"{name}: Latitude and Longitude are degrees, "
                             "both of them")
        if here != place:
            place = here
            out.append(f"PLACE({', '.join(here)})")
        out.append(entry)
    return "\n".join(out) + "\n", left, notes


def load(path):
    """The image of a list: a text file of entries, a CSV file of CHIRP's, or
    an image already."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] == b"OCHL":
        return data
    text = data.decode("utf-8", "replace").lstrip("\ufeff")
    if path.lower().endswith(".csv"):
        text, left, notes = csv_entries(text)
        for why in left:
            print(f"left out: {why}", file=sys.stderr)
        for what in notes:
            print(f"not taken: {what}", file=sys.stderr)
    return build(parse(text))


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0],
                                 epilog=__doc__.split("\n\n", 1)[1],
                                 formatter_class=argparse.
                                 RawDescriptionHelpFormatter)
    ap.add_argument("list", nargs="?", help="channel list to build")
    ap.add_argument("-o", "--output", help="image to write")
    ap.add_argument("--show", metavar="IMAGE", help="show an image")
    ap.add_argument("--max-size", type=lambda v: int(v, 0), default=0x10000,
                    help="largest image that fits (default 0x10000, C62)")
    args = ap.parse_args()

    try:
        if args.show:
            with open(args.show, "rb") as f:
                show(f.read())
            return
        if not args.list or not args.output:
            ap.error("give a list and -o IMAGE, or --show IMAGE")
        image = load(args.list)
        if len(image) > args.max_size:
            raise ListError(f"image of {len(image)} bytes: at most "
                            f"{args.max_size}")
        with open(args.output, "wb") as f:
            f.write(image)
        print(f"{args.output}: {len(image)} bytes", file=sys.stderr)
    except (ListError, OSError) as e:
        sys.exit(f"chlist: {e}")


if __name__ == "__main__":
    main()
