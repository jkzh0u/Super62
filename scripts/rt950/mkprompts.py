#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Speaks prompts.txt with Flite's voice "slt" and codes it for the TETRA
speech decoder: voiceprompts_acelp.vpc, and the words' places in it,
voicePromptWords.h. Needs flite, numpy, and the decoder's sources,
which a build of the RT-950 fetches."""

import argparse
import glob
import os
import struct
import subprocess
import tempfile
import wave

import numpy as np

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
MAGIC, VERSION = 0x5056, 0x2000
TOC = 600  # VOICE_PROMPTS_TOC_SIZE
RATE = 8000
LEVEL = 2600  # RMS of the loud parts
LEAD, TAIL = 0.01, 0.05  # Seconds kept around the word


def read(path):
    parts, part = {}, None
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            if line.startswith("["):
                part = parts.setdefault(line.strip("[]"), [])
            else:
                name, _, text = line.partition("=")
                part.append((name.strip(), text.strip()))
    return parts


def speak(text, tmp):
    """Samples of a text at 8 kHz, without the silence around it."""
    if not text:
        return np.zeros(RATE * 6 // 100, dtype="<i2")
    path = os.path.join(tmp, "word.wav")
    subprocess.run(["flite", "-voice", "slt", "--setf",
                    "duration_stretch=0.92", "-t", text, "-o", path],
                   check=True)
    with wave.open(path) as w:
        assert w.getframerate() == 2 * RATE
        x = np.frombuffer(w.readframes(w.getnframes()), "<i2").astype(float)
    k = np.arange(-40, 41)
    x = np.convolve(x, np.sinc(k * 0.48) * 0.48 * np.hamming(81), "same")[::2]
    n = RATE // 100
    power = np.sqrt((x[:len(x) // n * n].reshape(-1, n) ** 2).mean(1))
    loud = np.flatnonzero(power > power.max() * 0.03)
    x = x[max(0, loud[0] * n - int(LEAD * RATE)):(loud[-1] + 1) * n]
    x = np.concatenate((x, np.zeros(int(TAIL * RATE))))
    x *= LEVEL / np.sqrt((power[power > power.max() * 0.25] ** 2).mean())
    return np.clip(x, -30000, 30000).astype("<i2")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--acelp", default=os.path.join(
        ROOT, "build_rt950", "tetra", "openacelp"))
    p.add_argument("--check", help="write what the decoder makes of it here")
    a = p.parse_args()
    parts = read(os.path.join(ROOT, "scripts", "rt950", "prompts.txt"))
    texts = [t for _, t in parts["prompts"] + parts["strings"]]

    # A word that is a prompt of its own already isn't stored twice
    words = []
    for word, text in sorted(parts["words"]):
        if text not in texts:
            texts.append(text)
        words.append((word, texts.index(text)))
    assert len(texts) < TOC

    toc, frames = [], b""
    with tempfile.TemporaryDirectory() as tmp:
        coder = os.path.join(tmp, "coder")
        subprocess.run(["cc", "-O2", "-w", "-I" + a.acelp + "/include",
                        "-I" + a.acelp + "/src",
                        os.path.join(ROOT, "scripts/rt950/mkprompts.c"),
                        *glob.glob(a.acelp + "/src/oa_*.c"), "-lm", "-o",
                        coder], check=True)
        check = open(a.check, "wb") if a.check else None
        for text in texts:
            toc.append(len(frames) // 18)
            heard = os.path.join(tmp, "check")
            frames += subprocess.run([coder] + ([heard] if check else []),
                                     input=speak(text, tmp).tobytes(),
                                     stdout=subprocess.PIPE, check=True).stdout
            if check:
                with open(heard, "rb") as f:
                    check.write(f.read())
    toc += [len(frames) // 18] * (TOC - len(toc))

    with open(os.path.join(ROOT, "voiceprompts_acelp.vpc"), "wb") as f:
        f.write(struct.pack("<2I%dI" % TOC, MAGIC, VERSION, *toc) + frames)
    with open(os.path.join(ROOT, "openrtx/include/core/voicePromptWords.h"),
              "w", encoding="utf-8") as f:
        f.write("""/* clang-format off */
/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* Written by scripts/rt950/mkprompts.py: the words that voiceprompts_acelp.vpc
 * has, sorted, and their places in it. Included by voicePromptUtils.c only. */

""")
        for word, at in words:
            f.write('{ "%s", %d },\n' % (word, at))
    print("%d prompts, %d words, %.0f s, %d bytes" % (
        len(texts), len(words), len(frames) / 18 * 0.03,
        8 + 4 * TOC + len(frames)))


if __name__ == "__main__":
    main()
