#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Speaks prompts.txt with a voice of Kokoro and codes it with Speex:
voiceprompts_speex.vpc, and the words' places in it, voicePromptWords.h.

Needs cc, espeak-ng, numpy, scipy and onnxruntime, and three files of Kokoro
82M v1.0 (Apache-2.0): the model in ONNX, a voice's .bin, and the config.json
with its vocabulary. What was spoken is kept in --cache, so that only words
that changed are spoken again."""

import argparse
import glob
import hashlib
import json
import os
import re
import struct
import subprocess
import tempfile

import numpy as np

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
MAGIC, VERSION = 0x5056, 0x3000
TOC = 600  # VOICE_PROMPTS_TOC_SIZE
SPOKEN = 24000  # Samples a second, of Kokoro
RATE = 8000
SPEED = 1.25
LEVEL = 3000  # RMS of the loud parts
LEAD = 0.005  # Seconds kept before the word; the player pauses after it
# Quality of the variable bit rate: digits and letters are heard all the time
QUALITY, QUALITY_OFTEN = 2, 4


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


class Voice:
    def __init__(self, a):
        import onnxruntime
        self.session = onnxruntime.InferenceSession(a.model)
        with open(a.config, encoding="utf-8") as f:
            self.vocab = json.load(f)["vocab"]
        self.style = np.fromfile(a.voice, "<f4").reshape(-1, 1, 256)
        self.cache = a.cache
        self.key = os.path.basename(a.voice) + str(SPEED)
        os.makedirs(a.cache, exist_ok=True)

    def phonemes(self, text):
        """As Kokoro's own scripts take them from espeak-ng"""
        ipa = subprocess.run(["espeak-ng", "-q", "--ipa=3", "--sep=", "-v",
                              "en-us", text], capture_output=True, text=True,
                             check=True).stdout.strip()
        ipa = ipa.replace("\n", " ").replace("\u200d", "").replace("_", "")
        for a, b in (("ʲ", "j"), ("r", "ɹ"), ("x", "k"), ("ɬ", "l")):
            ipa = ipa.replace(a, b)
        ipa = re.sub(r"(?<=nˈaɪn)ti(?!ː)", "di", ipa)
        return re.sub(r" z(?=[;:,.!?]| |$)", "z", ipa)

    def speak(self, text):
        name = hashlib.sha1((self.key + text).encode()).hexdigest()[:16]
        path = os.path.join(self.cache, name + ".npy")
        if not os.path.exists(path):
            ids = [self.vocab[c] for c in self.phonemes(text) + "."
                   if c in self.vocab]
            x = self.session.run(None, {
                "input_ids": np.array([[0] + ids + [0]]),
                "style": self.style[len(ids)],
                "speed": np.array([SPEED], np.float32)})[0]
            np.save(path, np.asarray(x, "f4").ravel())
        return np.load(path)


def prepare(x):
    """At 8 kHz, level, and without the silence around it"""
    from scipy.signal import resample_poly
    n = SPOKEN // 100
    power = np.sqrt((x[:len(x) // n * n].reshape(-1, n) ** 2).mean(1))
    loud = np.flatnonzero(power > power.max() * 0.03)
    x = x[max(0, loud[0] * n - int(LEAD * SPOKEN)):(loud[-1] + 1) * n]
    fade = np.linspace(0, 1, n // 2)
    x = np.concatenate((x[:n // 2] * fade, x[n // 2:-n // 2],
                        x[-n // 2:] * fade[::-1]))
    x = resample_poly(x, 1, SPOKEN // RATE, window=("kaiser", 8.0))
    x *= LEVEL / np.sqrt((power[power > power.max() * 0.25] ** 2).mean())
    return np.clip(np.round(x), -32000, 32000).astype("<i2")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--model", required=True, help="Kokoro's model, .onnx")
    p.add_argument("--voice", required=True, help="a voice, af_heart.bin")
    p.add_argument("--config", required=True, help="its config.json")
    p.add_argument("--cache", default=os.path.join(
        ROOT, "build_rt950", "prompts"))
    p.add_argument("--check", help="write what the decoder makes of it here")
    a = p.parse_args()
    parts = read(os.path.join(ROOT, "scripts", "rt950", "prompts.txt"))
    texts = [t for _, t in parts["prompts"] + parts["strings"]]
    often = {t for n, t in parts["prompts"] if len(n) == 1}

    # A word that is a prompt of its own already isn't stored twice
    words = []
    for word, text in sorted(parts["words"]):
        if text not in texts:
            texts.append(text)
        words.append((word, texts.index(text)))
    assert len(texts) < TOC

    voice = Voice(a)
    toc, data, seen, spoken = [], b"", {}, 0
    with tempfile.TemporaryDirectory() as tmp:
        coder = os.path.join(tmp, "coder")
        speex = os.path.join(ROOT, "lib", "speex")
        subprocess.run(["cc", "-O2", "-w", "-DHAVE_CONFIG_H", "-I" + speex,
                        os.path.join(ROOT, "scripts/rt950/mkprompts.c"),
                        *glob.glob(speex + "/*.c"), "-lm", "-o", coder],
                       check=True)
        check = open(a.check, "wb") if a.check else None
        for text in texts:
            toc.append(len(data))
            if not text:
                continue
            assert text not in seen, text + " is there twice"
            seen[text] = True
            x = prepare(voice.speak(text))
            spoken += len(x)
            heard = os.path.join(tmp, "check")
            data += subprocess.run(
                [coder, str(QUALITY_OFTEN if text in often else QUALITY)]
                + ([heard] if check else []), input=x.tobytes(),
                stdout=subprocess.PIPE, check=True).stdout
            if check:
                with open(heard, "rb") as f:
                    check.write(f.read())
    toc += [len(data)] * (TOC - len(toc))

    with open(os.path.join(ROOT, "voiceprompts_speex.vpc"), "wb") as f:
        f.write(struct.pack("<2I%dI" % TOC, MAGIC, VERSION, *toc) + data)
    with open(os.path.join(ROOT, "openrtx/include/core/voicePromptWords.h"),
              "w", encoding="utf-8") as f:
        f.write("""/* clang-format off */
/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* Written by scripts/rt950/mkprompts.py: the words that voiceprompts_speex.vpc
 * has, sorted, and their places in it. Included by voicePromptUtils.c only. */

""")
        for word, at in words:
            f.write('{ "%s", %d },\n' % (word, at))
    print("%d prompts, %d words, %.0f s, %d bytes" % (
        len(seen), len(words), spoken / RATE, 8 + 4 * TOC + len(data)))


if __name__ == "__main__":
    main()
