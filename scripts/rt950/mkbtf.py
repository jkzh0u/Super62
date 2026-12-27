#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Make the update file (.BTF) that the RT-950 Pro's bootloader takes, from a
# firmware image. Usage: mkbtf.py IMAGE.bin OUT.BTF [--ssb-from RADTEL.BTF]
# [--channels LIST] [--satellites TLE.txt]
#
# The file is the image's first 1 KB as it is, a 1 KB block with the key the
# rest is encrypted with (all zeros: it is not), then the image from 1 KB on,
# filled up with 0xFF to a whole number of KB.
#
# --ssb-from takes the patch that single sideband needs out of an update file
# of Radtel's that you have, and puts it after the image. It is Radtel's and
# the chip maker's: such a file is for your own radio, not to be passed on.
# --channels puts a channel list after that: a text file of entries or a CSV
# file of CHIRP's (scripts/chlist.py). The radio shows its channels and zones
# along with those saved on it.
# --satellites puts orbits of satellites after those: a file of two-line
# element sets (scripts/rt950/satellites.py). The radio shows their passes.
# --image OUT.bin writes the image with it too, for the emulator.

import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import chlist  # noqa: E402
sys.path.insert(0, str(Path(__file__).resolve().parent))
import satellites  # noqa: E402

BASE = 0x08003000
END = 0x080F0000
TAG = b"RT-950      "
KB = 1024


def decrypt(btf):
    """The image in an update file of Radtel's."""
    key = btf[KB : KB + 16]

    def turned(v, n):
        return (v << n | v >> (8 - n)) & 0xFF

    # The key 8 times over, each time its first half a bit more to the left
    # and its second half a bit more to the right
    stream = [
        turned(key[i], r if i < 8 else (8 - r) % 8) for r in range(8) for i in range(16)
    ]
    out = bytearray(btf)
    last = (len(btf) + KB - 1) // KB * KB - KB  # The last KB is as it is
    for i in range(2 * KB, last):
        k = stream[i % 128]
        if out[i] not in (0, 0xFF, k, k ^ 0xFF):
            out[i] ^= k
    return bytes(out[:KB] + out[2 * KB :])


def find_patch(image):
    """The SI4732's patch: a long run of records of 8 bytes, each starting
    with 0x15 (a new block) or 0x16 (more of it)."""
    best = (0, 0)
    for lane in range(8):
        n = 0
        for at in range(lane, len(image) - 7, 8):
            if image[at] in (0x15, 0x16):
                n += 1
                if n > best[1]:
                    best = (at + 8 - 8 * n, n)
            else:
                n = 0
    at, n = best
    while n and image[at] != 0x15:
        at, n = at + 8, n - 1
    if not 500 <= n <= 4096:
        sys.exit("no sideband patch in that file")
    return image[at : at + 8 * n]


def patch_block(patch):
    total = 0
    for (word,) in struct.iter_unpack("<I", patch):
        total = ((total << 1 | total >> 31) + word) & 0xFFFFFFFF
    return b"SI4732SB" + struct.pack("<II", len(patch), total) + patch


def main():
    p = argparse.ArgumentParser()
    p.add_argument("bin")
    p.add_argument("btf")
    p.add_argument("--ssb-from", metavar="RADTEL.BTF")
    p.add_argument("--channels", metavar="LIST")
    p.add_argument("--satellites", metavar="TLE.txt")
    p.add_argument("--image", metavar="OUT.bin")
    args = p.parse_args()
    with open(args.bin, "rb") as f:
        image = f.read()
    image += b"\xff" * (-len(image) % KB)
    if args.ssb_from:
        with open(args.ssb_from, "rb") as f:
            image += patch_block(find_patch(decrypt(f.read())))
        image += b"\xff" * (-len(image) % KB)
    if args.channels:
        try:
            image += chlist.load(args.channels)
        except (chlist.ListError, OSError) as e:
            sys.exit("the channel list: %s" % e)
        image += b"\xff" * (-len(image) % KB)
    if args.satellites:
        try:
            image += satellites.load(args.satellites)
        except (satellites.SatError, OSError) as e:
            sys.exit("the satellites: %s" % e)
        image += b"\xff" * (-len(image) % KB)
    if len(image) > END - BASE:
        sys.exit("the image is %d bytes, more than fits" % len(image))
    for at in (0x3E0, 0x7E0):
        if image[at : at + len(TAG)] != TAG:
            sys.exit("no radio name at 0x%x of the image" % at)
    stack = int.from_bytes(image[0:4], "little")
    entry = int.from_bytes(image[4:8], "little")
    if not 0x20000000 < stack <= 0x20018000 or not BASE < entry < END:
        sys.exit("the image does not start with a vector table for this radio")
    with open(args.btf, "wb") as f:
        f.write(image[:KB] + bytes(KB) + image[KB:])
    if args.image:
        with open(args.image, "wb") as f:
            f.write(image)


if __name__ == "__main__":
    main()
