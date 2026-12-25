<!--
 - SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 -
 - SPDX-License-Identifier: GPL-3.0-or-later
-->

# Super950: this firmware on the Radtel RT-950 Pro

**Not yet run on a radio.** Everything below was seen in simulation only (the
RT-950 Pro emulator of the Super950 repository). Back up the radio's flash
before trying it.

It is Super62 with another radio underneath: the same menus, screens and
settings code, with drivers for this radio beside those of the C62.

## What it does

- FM receive, with CTCSS and DCS, step, squelch and the channel knob
- The shortcuts grid (hold the upper side key), the spectrum, scan, tone scan
  and fast copy
- Programming: up to 200 channels saved on the radio, and memory mode and scan
  with them
- Dual and triple watch: the channel or VFO and one or two more frequencies
  (Settings > Scan > Watch; * picks A, # B and C)
- TETRA receive: calls in clear speech, who is calling, messages, talkgroup
  activity, the cell finder and the field test
- DMR receive, without sound: who is calling and which talkgroup, the timeslot,
  colour code and kind of station, the calls heard last, talkgroup hold, and
  fast copy. TETRA and DMR share their memory: one runs at a time.
- The main screen says what the channel is set to: tone, shift, step, width,
  power and squelch; in DMR and TETRA the colour code, timeslot or load
- Broadcast radio through the SI4732: FM, AM and short wave, with presets and
  seek
- Weather: the seven weather channels of the US and Canada; it opens on the
  strongest. No alerts yet
- Custom keys: what A/B/C, the lower side key and V/M do, pressed and held
- GPS: position, locator, height, speed, time and satellites
- The self test: the radio's chips, live readings, keys and registers
- The stations heard last, on the main screen (until it is switched off)
- Settings, and the frequency in use, kept when switched off

Not there yet:

- **Transmit.** PTT does nothing and the power amplifiers are never switched
  on, although the settings still list power, offset and TX tones. Settings
  and menus this radio doesn't have yet are greyed out and marked "later".
- The sound of DMR calls
- M17 and the other digital modes, and TETRA's direct mode, saved calls and
  automatic frequency correction
- Loading a channel list from a computer
- Weather alerts, APRS, single sideband, Bluetooth

Only a radio can show whether these work:

- TETRA: whether the receiver chip's audio is clean enough to decode, and how
  the speech sounds. The chip's audio pin also feeds the speaker amplifier.
- DMR: whether the receiver chip's audio decodes. The filter in front of it is
  chosen from simulation.
- The processor's load and the battery use at 240 MHz
- The broadcast receiver's antenna and audio path, and the GPS

## Keys

| Key | Does |
|---|---|
| MENU | green |
| BACK, V/M | red |
| A/B/C | the C62's P1: picks A, B or C; held, Dual-Watch on and off |
| Upper side key | shortcuts, while held |
| Lower side key | the C62's P2: monitor while held |
| Knob, arrows | tune, move |

Settings > Custom Keys changes A/B/C, the lower side key and V/M.

In the spectrum the knob, left and right move the marker, up and down the view,
\* and # zoom, A/B/C puts the marker on the strongest signal, the lower side key
listens to it and MENU tunes to it.

## Build

    make -C platform/targets/rt950 -j

Needs `arm-none-eabi-gcc` with newlib, and python3. The result is
`build_rt950/super950.BTF`, for the radio's own update mode, and
`super950.bin`, the same image without the update file's header (it starts at
0x08003000). `TETRA=0` leaves TETRA out and runs the processor at 120 MHz.

    scripts/c62/ui_render.sh -r screens

draws the screens on a computer.

## How it fits together

- `platform/mcu/AT32F403A`: start-up and a small preemptive kernel with the
  part of pthread.h that OpenRTX uses
- `platform/targets/rt950`, and the files named `rt950` or `at32` in
  `platform/drivers`: this radio
- `openrtx/src/core/graphics_scaled.c`: the screens. The UI is laid out at 160
  x 213 and drawn half as large again; it uses Super62's own font in the next
  sizes up (`scripts/generate_scaled_fonts.py`). A frame buffer would not fit in
  96 KB of memory, so the drawing calls are kept and drawn in bands.
- `openrtx/src/ui/default/ui_tall.c`: the main screen, menus, pickers, shortcuts
  and spectrum as laid out for this screen, in its own pixels

In the radio's flash, only 0x0C8000 to 0x0DFFFF is written. The calibration
(0x00F000), the bootloader's fonts and the update area are left alone.

## Sources and licence

GPL-3.0-or-later, as OpenRTX. The TETRA receiver and speech decoder built in are
GPL-3.0 too; TETRA's decryption code, which is AGPL, is not built. Pins and register values were taken as facts
from Ferrite's description of the radio and of Radtel's firmware. No code of
Ferrite is in here: its licence (PolyForm Noncommercial) can't be combined with
the GPL in one firmware.
