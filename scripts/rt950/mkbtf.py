#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Make the update file (.BTF) that the RT-950 Pro's bootloader takes, from a
# firmware image. Usage: mkbtf.py IMAGE.bin OUT.BTF
#
# The file is the image's first 1 KB as it is, a 1 KB block with the key the
# rest is encrypted with (all zeros: it is not), then the image from 1 KB on,
# filled up with 0xFF to a whole number of KB.

import sys

BASE = 0x08003000
END = 0x080F0000
TAG = b"RT-950      "


def main():
    if len(sys.argv) != 3:
        sys.exit("usage: mkbtf.py IMAGE.bin OUT.BTF")
    with open(sys.argv[1], "rb") as f:
        image = f.read()
    image += b"\xff" * (-len(image) % 1024)
    if len(image) > END - BASE:
        sys.exit("the image is %d bytes, more than fits" % len(image))
    for at in (0x3E0, 0x7E0):
        if image[at : at + len(TAG)] != TAG:
            sys.exit("no radio name at 0x%x of the image" % at)
    stack = int.from_bytes(image[0:4], "little")
    entry = int.from_bytes(image[4:8], "little")
    if not 0x20000000 < stack <= 0x20018000 or not BASE < entry < END:
        sys.exit("the image does not start with a vector table for this radio")
    with open(sys.argv[2], "wb") as f:
        f.write(image[:0x400] + bytes(0x400) + image[0x400:])


if __name__ == "__main__":
    main()
