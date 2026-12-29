#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Fetch the RT-950 Pro's TETRA recording over the programming cable.

    pip install pyserial
    python get_tetra_rec.py COM5          (Linux: /dev/ttyUSB0)

Then press 2 on the radio's Menu > Tools > TETRA test screen. Each recording is
saved as tetra-1.bin, tetra-2.bin and so on, until Ctrl+C. A recording is
raw audio of whatever was on the air: don't post it where others can get it.
"""

import os
import struct
import sys

HEADER = struct.Struct("<4sIIIi4HII")


def read_exactly(port, n):
    data = bytearray()
    while len(data) < n:
        block = port.read(min(4096, n - len(data)))
        if not block:
            sys.exit(f"The radio stopped after {len(data)} of {n} bytes. "
                     "Start this again and press 2 again.")
        data += block
        print(f"\r{len(data) * 100 // n}%", end="", flush=True)
    print()
    return bytes(data)


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    import serial

    with serial.Serial(sys.argv[1], 115200, timeout=3) as port:
        port.reset_input_buffer()
        while True:
            receive(port, sys.argv[2] if len(sys.argv) == 3 else next_name())


def next_name():
    n = 1
    while os.path.exists(f"tetra-{n}.bin"):
        n += 1
    return f"tetra-{n}.bin"


def receive(port, name):
    print(f"Waiting for {name}: press 2 on the radio's TETRA test screen. "
          "Ctrl+C to finish.")
    seen = b""
    while seen != b"TRC1":
        seen = (seen + port.read(1))[-4:]
    head = seen + read_exactly(port, HEADER.size - 4)
    _, samples, rate, freq, rssi, r43, r47, r2b, r48, gaps, total = \
        HEADER.unpack(head)
    if samples > 1_000_000:
        sys.exit("That is not a recording. Start again and press 2.")
    data = read_exactly(port, samples * 2)
    with open(name, "wb") as f:
        f.write(head + data)
    print(f"Saved {name}: {samples / rate:.1f} s at {freq / 1e6:.5f} MHz, "
          f"{rssi} dBm, {gaps} gaps")
    print(f"REG_43 {r43:04X}  REG_47 {r47:04X}  REG_2B {r2b:04X}  "
          f"REG_48 {r48:04X}")
    if sum(data) & 0xFFFFFFFF != total:
        print("WARNING: the data was damaged on the way. Press 2 again.")


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print()
