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
- Settings, and the frequency in use, kept when switched off

Not there yet:

- **Transmit.** PTT does nothing and the power amplifiers are never switched
  on, although the settings still list power, offset and TX tones.
- TETRA, DMR and the other digital modes
- Channels: the menu is there, but no list can be loaded yet
- Broadcast FM and short wave (the SI4732), GPS, Bluetooth

## Keys

| Key | Does |
|---|---|
| MENU | green |
| BACK, V/M | red |
| A, B, C | the C62's P1 |
| Upper side key | shortcuts, while held |
| Lower side key | the C62's P2 |
| Knob, arrows | tune, move |

## Build

    make -C platform/targets/rt950 -j

Needs `arm-none-eabi-gcc` with newlib, and python3. The result is
`build_rt950/super950.BTF`, for the radio's own update mode, and
`super950.bin`, the same image without the update file's header (it starts at
0x08003000).

    scripts/c62/ui_render.sh -r screens

draws the screens on a computer.

## How it fits together

- `platform/mcu/AT32F403A`: start-up and a small preemptive kernel with the
  part of pthread.h that OpenRTX uses
- `platform/targets/rt950`, and the files named `rt950` or `at32` in
  `platform/drivers`: this radio
- `openrtx/src/core/graphics_scaled.c`: the screens. The UI is laid out at 160
  x 213 with the C62's fonts, and drawn half as large again with fonts made
  for it (`scripts/generate_scaled_fonts.py`). A frame buffer would not fit in
  96 KB of memory, so the drawing calls are kept and drawn in bands.

In the radio's flash, only 0x0C8000 to 0x0DFFFF is written. The calibration
(0x00F000), the bootloader's fonts and the update area are left alone.

## Sources and licence

GPL-3.0-or-later, as OpenRTX. Pins and register values were taken as facts
from Ferrite's description of the radio and of Radtel's firmware. No code of
Ferrite is in here: its licence (PolyForm Noncommercial) can't be combined with
the GPL in one firmware.
