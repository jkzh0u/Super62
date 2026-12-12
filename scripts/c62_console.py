#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Debug console for the C62 over the programming cable (C62_PCLINK_DEBUG).

Shows the radio's log as c62_log.py does, and takes commands at a prompt:
a line is sent as a debug command ("help" becomes "@d help"); a line
starting with "@" goes as it is, for the PC link's own commands (@k red,
@m T, @s tafc 0 ...). The answers are log lines starting "dbg ".
Everything shown is also appended to a file.

    pip install pyserial
    python3 scripts/c62_console.py -p /dev/cu.usbserial-110
    python3 scripts/c62_console.py -p /dev/cu.usbserial-110 -c th -c t

With -c the commands are sent one after the other, the answers shown for
--wait seconds, then it stops. Quit the prompt with Ctrl+D or "quit".

The cable's TX line is the PTT pad: while the PTT is held, commands are not
heard.
"""

import argparse
import datetime
import os
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from c62_log import ANSI, serial, strip_link, wanted  # noqa: E402

try:
    import readline  # noqa: F401  (history and editing for input())
except ImportError:
    readline = None


def reader(port, out, args, stop):
    """Print the radio's lines until stop is set."""
    partial = b""
    while not stop.is_set():
        try:
            data = port.read(port.in_waiting or 1)
        except serial.SerialException as e:
            print(f"\nserial port: {e}", file=sys.stderr)
            stop.set()
            return
        partial += strip_link(data)
        *lines, partial = partial.split(b"\n")
        for raw in lines:
            text = ANSI.sub("", raw.rstrip(b"\r").decode("ascii", "replace"))
            if not wanted(text):
                continue
            if args.quiet and " dbg " not in text and "<err>" not in text:
                continue
            stamp = datetime.datetime.now().strftime("%H:%M:%S")
            line = f"{stamp}  {text}"
            if readline is not None and not args.command:
                # Above the prompt, and the prompt again with what was typed
                buf = readline.get_line_buffer()
                sys.stdout.write(f"\r\x1b[K{line}\n> {buf}")
                sys.stdout.flush()
            else:
                print(line, flush=True)
            out.write(line + "\n")
        out.flush()


def send(port, text):
    """Send one command line. The radio takes "@..." lines only."""
    text = text.strip()
    if not text:
        return
    if not text.startswith("@"):
        text = "@d " + text
    port.write(text.encode("ascii", "replace") + b"\n")
    port.flush()


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("-p", "--port", required=True,
                    help="serial port, e.g. /dev/cu.usbserial-110 or COM3")
    ap.add_argument("-b", "--baud", type=int, default=115200,
                    help="baud rate (default 115200)")
    ap.add_argument("-o", "--output",
                    help="file to append to (default "
                         "c62_console_YYYYMMDD_HHMMSS.log)")
    ap.add_argument("-q", "--quiet", action="store_true",
                    help="show only the answers and errors, not the log "
                         "(the file gets only those too)")
    ap.add_argument("-c", "--command", action="append",
                    help="send this command and stop after --wait seconds "
                         "(can be given more than once)")
    ap.add_argument("--wait", type=float, default=3.0,
                    help="seconds to show the answers with -c (default 3)")
    args = ap.parse_args()

    name = args.output or datetime.datetime.now().strftime(
        "c62_console_%Y%m%d_%H%M%S.log")

    with serial.Serial(args.port, args.baud, timeout=0.2) as port, \
            open(name, "a", encoding="utf-8") as out:
        print(f"{args.port} at {args.baud} baud, saving to {name}",
              file=sys.stderr)
        stop = threading.Event()
        t = threading.Thread(target=reader, args=(port, out, args, stop),
                             daemon=True)
        t.start()
        # The radio takes commands once the line has been idle a moment
        time.sleep(0.3)

        try:
            if args.command:
                for c in args.command:
                    send(port, c)
                    time.sleep(0.3)
                time.sleep(args.wait)
            else:
                print('Type "help" for the commands, Ctrl+D to quit',
                      file=sys.stderr)
                while not stop.is_set():
                    try:
                        line = input("> ")
                    except EOFError:
                        break
                    if line.strip() in ("quit", "exit"):
                        break
                    send(port, line)
        except KeyboardInterrupt:
            pass
        stop.set()
        t.join(timeout=1)
        print(f"\nSaved to {name}", file=sys.stderr)


if __name__ == "__main__":
    main()
