<!--
 - SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 -
 - SPDX-License-Identifier: GPL-3.0-or-later
-->

<!--
 - Made by scripts/c62/sync_readme.py from scripts/c62/README.md: edit that
 - file, then run the script.
-->

> Super62: a fork of [OpenRTX](https://github.com/OpenRTX/OpenRTX) for the
> Retevis C62. The README of OpenRTX itself is [README.md](../README.md); this one is
> [scripts/c62/README.md](../scripts/c62/README.md).

# Super62: firmware for the Retevis C62

**Super62** is firmware for the Retevis C62: a fork of
[OpenRTX](https://github.com/OpenRTX/OpenRTX) with a TETRA receiver, built
on SP5WWP's C62 work. The name is after Super 35, the film format that gets
more out of the same frame. The illustrated guides
are on **[jkzhou.ca/projects/c62](https://jkzhou.ca/projects/c62)**: the [manual](https://jkzhou.ca/projects/c62/manual) with every
screen, a [flashing guide](https://jkzhou.ca/projects/c62/flashing) and how to
[write a channel list](https://jkzhou.ca/projects/c62/channels).
Ready-made firmware is in the [releases](https://github.com/jkzh0u/Super62/releases).
This firmware:

- receives **FM** and **M17**, and **TETRA** downlinks ("T" mode): it decodes
  calls, plays clear speech, shows short messages, follows calls to other
  carriers and moves between cells of the network by itself (section 5);
- has an **FM** screen showing width, tones, repeater shift and power, with
  a signal meter marking the squelch level, and an FM settings page
  (section 10);
- receives **DMR** ("D" mode): who calls whom on each timeslot, the
  colour code, names from your channel list. DMR voice and DMR transmit
  are in the releases since 0.4.1 (section 11);
- receives **NXDN** ("N" mode; NXDN48, and NXDN96, new and not yet
  tested on air): conventional calls with the RAN and
  names, and calls followed on NEXEDGE trunked systems, roaming between
  their sites. Its voice uses the same codec as DMR, and it can transmit
  too (section 12);
- receives **P25** ("P" mode): Phase 1 conventional channels and trunked
  systems, following calls to their voice channels, Phase 2 (TDMA) ones
  too, with talkgroup names, priorities and roaming between sites. Its
  speech decoder comes with DMR's, so it is in the releases since 0.4.1
  (section 13). It can transmit too;
- receives **D-STAR** ("S" mode) and **Yaesu System Fusion** ("Y" mode):
  callsigns, the repeater, the D-STAR message and the YSF DG-ID, with the
  speech (section 14);
- receives **dPMR** ("R" mode): the dPMR446 licence-free radios of Europe
  and conventional Mode 1 and Mode 2 channels, with the IDs, the channel
  code and the speech (section 16). It can transmit clear speech too. Not
  yet tested on air;
- talks to a **browser console** over the programming cable: live audio,
  calls, the radio's screen and keys, its settings, and talking from the
  computer's microphone in FM (section 15);
- reads a **channel list** you flash next to the firmware, with FM channels
  complete with tones and repeater shift, TETRA **talkgroup names** and
  **filters** chosen on the radio (section 6): one
  firmware for everyone, each with their own list. An example list and a
  full one for the Toronto Transit Commission network are included;
- **saves its settings** and the channel in use a few seconds after a
  change;
- keeps the last 30 s received in every mode for **instant replay** (**P2**)
  and a **call history** (**0**);
- in T mode, has a **calls list** of the calls heard and **saved** on the
  radio, a **last heard** line, **talk time**, a talkgroup **hold**,
  **priorities**, **alarm** alerts and a decoding quality meter, and plays
  one call at a time;
- can stream the raw receiver audio over the programming cable (section 3);
- builds with Docker (section 1), and its screens can be previewed on a
  computer (section 7).

T mode is receive only. D, N, P, S, Y and R modes transmit too (sections 11
to 14 and 16); N, P, S and Y transmit was checked with
an SDR; R transmit is not yet tested on air.

## Quick start

1. **Get a USB programming cable** with a 2-pin Kenwood plug, and install
   [`cskburn`](https://github.com/LISTENAI/cskburn/releases)
   ([FLASHING.md](../scripts/c62/FLASHING.md), or the illustrated
   [flashing guide](https://jkzhou.ca/projects/c62/flashing)).
2. **Back up your radio's flash** before anything else (FLASHING.md). It holds
   calibration unique to your radio, and is the only way back to the stock
   firmware.
3. **Get the firmware**: download it from the
   [releases](https://github.com/jkzh0u/Super62/releases), or build it with
   Docker (section 1). It is the same for everyone.
4. **Write your channel list**: copy
   [`channels/example.h`](../scripts/c62/channels/example.h), put in your channels and
   talkgroups, and build its image with
   `python3 scripts/chlist.py my_channels.h -o channels.bin` (section 6).
   [`channels/ttc_tetra.h`](../scripts/c62/channels/ttc_tetra.h) is a full example for
   Toronto, and [write a channel list](https://jkzhou.ca/projects/c62/channels) walks through it.
5. **Flash** the firmware, the DSP image and your list (FLASHING.md). For a
   first flash, follow [FIRST_FLASH.md](../scripts/c62/FIRST_FLASH.md), which turns the
   features on in stages.
   At power on the radio plays the four rising notes of a MOTOTRBO radio,
   once the start screen lights up.
6. **Watch the log** with `scripts/c62_log.py` over the same cable
   (section 5, Receive log) to see what the receiver does.

Later, a new list only needs step 4 and flashing `channels.bin`; settings
you change on the radio are kept across power off.

## Quick reference: buttons

The C62's keys have no ESC or Enter labels. This README uses OpenRTX's
names for them. The [manual](https://jkzhou.ca/projects/c62/manual) shows each screen, and the
menus are also on the website.

| On the radio | Name here |
|---|---|
| Green key, top left | **Enter** (also opens the menu) |
| Red key, top right | **ESC** (back, cancel) |
| Round key between them | **Up** / **Down** |
| **P1** / **P2** | F1 / F2 |
| Button on the side, below the PTT | **side key** |

This follows the order the keypad driver reads the keys in, and is not
yet confirmed on a radio: if a key does something else, the checklist in
FIRST_FLASH.md (stage 4) is where to note it.

On the main screen, in any mode:

| Button | Does |
|---|---|
| **Green** (Enter) | Open the menu. The **Channels** entry lists the channels of your channel list |
| **Red** (ESC) | Its short action, Settings > Custom Keys > Red short: by default switch between VFO mode (a frequency) and memory mode (the channel list). T mode: a call heard is stopped and a notice closed first |
| Long **Red** | Its long action, Red long: by default Scan, in T mode the search for the best signal (as long **0**) |
| **Up** / **Down** (round key) | VFO: step the frequency. Memory: next / previous channel of the same mode, round from the last to the first |
| **0** | FM, M17, D: the call history (section 10, Instant replay and call history). T: the calls list (below). In memory mode, after a first digit, it is a digit |
| **1** to **9** | VFO: type a frequency, on the big line; it tunes after the 7th digit, **Enter** tunes early. Memory: type a channel number, see below. Both act when the key is let go |
| Long **1** to **9** | VFO and memory: the side key shortcut of that number, without the side key, and nothing typed. Long **9** also unlocks the keypad |
| Long **\*** | FM, D, N, P: fast copy, read the frequency (and tone, or colour code, RAN or NAC and talkgroup) of a radio keyed next to this one. Asks where to look first, **green** starts (section 10) |
| Long **0** | Memory mode: scan the channels. VFO mode: asks from where to where first, **green** starts (section 10) |
| **P1** | Torch (the white LED on top) on / off, on any screen, even with the display asleep. Settings > Custom Keys gives P1 a short and a long press, each any of the key actions below |
| **P2** | Instant replay of the last transmission received, in any mode; again while it plays, the one before; held, stop (section 10) |
| Side key + number | Shortcut, see below |

The keypad is lit while the screen is, and goes dark with it.

In memory mode a short press of a number types a channel number, shown
large in amber, and acts when you let go, so that holding the key does only
its shortcut. **Enter** jumps to the channel, **ESC** cancels, and after
2 s without a key, or at four digits, it jumps by itself. Any other key
drops the number. In T mode **0** on its own still opens the recent calls;
it is a digit once a number is started (for channel 10, 20...).

Shortcuts: hold the **side key** and press a number. Long-press the side key
on its own to latch shortcut mode, so the numbers work without holding it;
press it again to unlatch. In memory mode a long press of the number on its
own does the same, without the side key.

| Side key + | Does |
|---|---|
| **5** | Change mode: FM, M17, T (TETRA), D (DMR), N (NXDN), P (P25), S (D-STAR), Y (YSF), R (dPMR) |
| **1** / **2** / **3** | FM: CTCSS off, encode, decode or both / tone down / tone up. D: the colour code received, any or one (1, the one heard last, else the one sent) / colour code sent down (2) / up (3). R: the channel code received, any or the one heard last (1) |
| **4** | FM: bandwidth 12.5 or 25 kHz. D: the RX timeslot, as **#** |
| **6** | Transmit power |
| **7** / **8** | Brightness down / up |
| **9** | Lock or unlock the keypad |
| **0** | FM: the spectrum view (section 10). Other modes: send the TETRA log kept by the radio over the cable (see 5, Receive log) |

In T mode, on the main screen:

| Button | Short press | Long press |
|---|---|---|
| **#** | Next talkgroup filter, or release a held talkgroup | Hold the current call's talkgroup, or the last one heard. Again to release |
| **\*** | Previous talkgroup filter, or release a held talkgroup | Line 1: switch between the last call heard and the signal figures |
| **0** | The calls list, heard and saved | Search the known carriers for the best signal |

**0** opens the calls list: the calls heard since power on and the calls
saved on the radio (Saved calls below), as one list, newest first. A saved
call heard since power on is one row with its call. Each row has the
talkgroup by name (alarms in red, a lock before encrypted calls) and, for a
saved call, its length in green; below it how long ago (or the date and
time, for older saved calls) and who talked. **Up** / **Down** to scroll,
**Enter** to see the selected call in detail: who talked, how many times it
was heard, when, and whether it is saved. **ESC** or **0** goes back.

| In the detail | Does |
|---|---|
| **Green** | A saved call: play it (the top line shows how far), on the one playing stop. A call not saved: hold its talkgroup |
| **#** | Hold its talkgroup, back to the main screen |
| Hold **green**, twice | Delete the recording (the top line asks for the second hold) |
| **ESC** | Stop playing, or back to the list |

A short press of **#**, **\*** or **0** acts when you let go of the key, so
that holding it does only the long press.

In D mode, on the main screen:

| Button | Does |
|---|---|
| **#** | RX timeslot: both, TS1 only, TS2 only. Only calls that carry a timeslot are filtered (repeaters, dual capacity direct mode); an ordinary simplex call has none and is always heard. The TX timeslot is in Settings > DMR |
| **\*** | Show only the colour code being heard, or any colour code again |
| **0** | The call history (section 10) |

The filters show in yellow in the top left while they hide calls.

In N and P mode, on the main screen:

| Button | Does |
|---|---|
| **#** / **\*** | Next / previous talkgroup filter, of those holding talkgroups of the mode (section 6, Talkgroups) |
| Long **#** | N mode: tune to the strongest channel of the group (the list's channels whose names start with the same letters, such as "GO"; in VFO mode the N channels within 3 MHz) |
| **Red** | Leave the call and skip its talkgroup until it stops. P mode with no call: close the notice of a Phase 2 call not followed |
| Long **0** | On a trunked control channel: search the sites for the strongest. Elsewhere: scan |
| Long **\*** | Fast copy (section 10) |
| **0** | The call history (section 10) |

A bench tool, only in builds with `-DC62_MIC_TEST=ON` (not in releases):
**Menu** > **Tools** > **Mic test** shows the microphone level while you talk: a bar,
the held peak (**Enter** clears it) and a verdict (too quiet, good, loud).
The orange tick is where M17's gain runs out (about 7%): above it M17 is
rounded off by a soft limiter. DMR, D-STAR, YSF, NXDN and P25 have their own
level control.

**Menu** > **Tools** > **TETRA test** shows what the receiver knows, like the service
screen of a TETRA radio. **Up** / **Down** to scroll, **Enter** to search
for the best signal (as long **0**), **ESC** to go back:

- the lock and phase error, signal in dBm, carrier offset, resyncs and
  samples lost (orange when any were lost);
- the cell: network and its country (from the MCC), colour code, location
  area with its name, main carrier, load, air encryption;
- the frequency tuned, if not the main carrier, and a call's carrier while
  following it;
- what cell tracking is doing (on the cell, checking neighbours, measuring
  all, trying a carrier, waiting);
- the network's clock time;
- the neighbour cells the cell broadcasts, with their location areas;
- the strongest carriers of the last measurement by cell tracking, with
  their levels and how long ago; the cell received is green with a `*`.

## Prebuilt firmware

The [releases](https://github.com/jkzh0u/Super62/releases) of this fork
have the firmware ready to flash, downloadable without a GitHub account:
`super62.bin` (`zephyr.bin` up to 0.1.0), `dsp_firmware.bin`, the channel
list images of
`channels/example.h` and `channels/ttc_tetra.h`, and their SHA-256 sums.
Flash them as in section 2, or with the
[flashing guide](https://jkzhou.ca/projects/c62/flashing). Your own channel
list is built and flashed apart (section 6). The releases since 0.4.1 have DMR, NXDN and P25 voice and DMR and NXDN
transmit (sections 11 and 12); P25 transmit is in from 0.5.0 (section 13).
Transmit works in the rated bands, 137 to 174 and 400 to 480 MHz: staying
within your licence is up to you.
DMR transmit uses radio ID 1 until you set Settings > DMR > Radio ID.

Every push also builds the firmware in GitHub Actions (the "Build C62"
workflow, with the Docker image below and the default options): the
`openrtx-c62` artifact of its run, which needs a GitHub account to
download.

## 1. Build with Docker

You only need Docker and git. The image holds the toolchain (Zephyr SDK
0.16.8, `west`, CMake, Ninja). Your source tree stays on your disk and is
mounted into the container. ListenAI's `lisa` tool is not needed.

The C62 builds against ListenAI's Zephyr 3.4 fork. `west` puts it, and the
CSK6 modules, next to the Super62 checkout, so make a folder to hold both:

```bash
mkdir c62-ws && cd c62-ws
git clone -b c62/stable https://github.com/jkzh0u/Super62.git

# Build the image once (5-10 minutes, ~2 GB), and again after an update
# that changes scripts/c62
docker build -t openrtx-c62 Super62/scripts/c62

# Build the firmware. The first run downloads the Zephyr fork (~1.5 min).
docker run --rm -it --user "$(id -u):$(id -g)" \
    -v "$PWD":/work openrtx-c62
```

The outputs are:

| File | Flash at |
|---|---|
| `Super62/build_c62/zephyr/zephyr.bin` | `0x000000` |
| `Super62/build_c62/zephyr/dsp_firmware.bin` (downloaded, hash-checked) | `0x100000` |
| `Super62/build_c62/zephyr/channels.bin`, with `-DC62_CHANNELS=` (section 6) | `0x2c0000` |

Run the same `docker run` command after each code change. The build is
incremental.

**Build options** go after the image name, for example:

```bash
docker run --rm -it --user "$(id -u):$(id -g)" \
    -v "$PWD":/work openrtx-c62 c62-build -DC62_REG43_SWEEP=ON
```

| Option | Default | Effect |
|---|---|---|
| `C62_WIDE_RX` | `ON` | M17-mode RX uses BK4819 `REG_43 = 0x7e28`, the widest documented filter (see section 4) |
| `C62_BASEBAND_DUMP` | `OFF` | Send raw 48 kHz RX audio over the UART. The console log is muted after audio starts. Needs `C62_TETRA_LOG=OFF` (section 3) |
| `C62_BASEBAND_DUMP_BAUD` | `115200` | UART baud rate during the dump |
| `C62_BASEBAND_DUMP_BURST` | `ON` | Record 1 MiB (10.4 s) to PSRAM, send it, repeat |
| `C62_BASEBAND_DUMP_FORMAT` | `1` | `1` = 16-bit samples, `2` = 12-bit packed (13.9 s per burst) |
| `C62_TETRA` | `ON` | TETRA receive mode "T" (section 5), with libtetra |
| `C62_TETRA_SPEECH` | `ON` | Play clear TETRA speech, with OpenACELP (section 5) |
| `C62_TETRA_FOLLOW` | `ON` | Follow TETRA calls to the other carriers of a cell (section 5) |
| `C62_TETRA_ROAM` | `ON` | Move to the best TETRA cell as the radio moves, search when the signal is lost (section 5) |
| `C62_TETRA_LOG` | `ON` | TETRA receive log over the UART, and the last lines kept in PSRAM (section 5, Receive log) |
| `C62_TETRA_LOG_HISTORY` | `262144` | Bytes of log kept in PSRAM |
| `C62_PCLINK` | `ON` | Send what the speaker plays (8 kHz ADPCM) and what is being received (mode, talkgroup, names) to a computer over the programming cable, between the log lines, for the browser page jkzhou.ca/projects/c62/listen (`platform/targets/c62/pclink_c62.h`). Needs `C62_TETRA_LOG`; `scripts/c62_log.py` leaves its packets out |
| `C62_DMR` | `ON` | DMR receive mode "D" (section 11) |
| `C62_DMR_VOICE` | `ON` | Play DMR speech, with mbelib-neo. In the releases since 0.4.1; AMBE+2 is patented (section 11) |
| `C62_DMR_TX` | `ON` | DMR transmit: PTT in D mode calls a talkgroup, simplex. Add `C62_DMR_VOICE=ON`, or it sends silence (section 11) |
| `C62_DMR_TX_SRC` | `1` | With `C62_DMR_TX`: the radio ID sent until one is set in the menu |
| `C62_DMR_TX_TG` | `1` | With `C62_DMR_TX`: the talkgroup called until one is set in the menu |
| `C62_DMR_TX_TDMA_DIRECT` | `OFF` | `ON`: DMR transmit uses the TDMA direct mode sync of Settings > DMR > TX timeslot, for radios whose channel is set to dual capacity direct mode. `OFF`: the ordinary simplex sync, no timeslot, which radios on a simplex channel decode (a Motorola R7 on simplex did not decode the TDMA direct syncs) |
| `C62_DMR_TX_PULSED` | `ON` | With `C62_DMR_TX`: key the power amplifier only during the burst (a DMR radio's own timeslot), not for the whole call. Bursts seen on an SDR waterfall (2026-12-20); the log shows the switch times |
| `C62_DMR_TX_PULSE_OFFSET_US` | `0` | With `C62_DMR_TX_PULSED`: both switches later by this many microseconds (negative: earlier) |
| `C62_DMR_TX_PULSE_GUARD_US` | `1000` | With `C62_DMR_TX_PULSED`: amplifier on this long before the burst and off this long after it |
| `C62_DMR_TX_RAMP` | `ON` | With `C62_DMR_TX_PULSED`: soft burst edges, the amplifier's bias stepped along a raised cosine through the guards instead of one hard step (no streaks beside each burst on an SDR waterfall; an R7 decodes it) |
| `C62_DMR_TX_RAMP_US` | `1000` | With `C62_DMR_TX_RAMP`: the ramp's length in microseconds (up to the guard) |
| `C62_DMR_TX_RAMP_STEPS` | `10` | With `C62_DMR_TX_RAMP`: bias levels in a ramp (up to 10) |
| `C62_NXDN` | `ON` | NXDN receive mode "N" (section 12). Needs `C62_DMR` |
| `C62_NXDN_TX` | `ON` | NXDN transmit: PTT in N mode calls a talkgroup. Needs `C62_DMR_TX`; add `C62_DMR_VOICE=ON`, or it sends silence (section 12) |
| `C62_NXDN_ROAM` | `ON` | On a trunked NXDN system, move to a stronger site's control channel (section 12) |
| `C62_P25` | `ON` | P25 receive mode "P", Phase 1 and Phase 2 (section 13). Needs `C62_DMR`; speech with `C62_DMR_VOICE` |
| `C62_P25_ROAM` | `ON` | On a trunked P25 system, move to a stronger control channel (section 13) |
| `C62_P25_TX` | `ON` | P25 transmit: PTT in P mode calls a talkgroup, conventional. Needs `C62_DMR_TX`; add `C62_DMR_VOICE=ON`, or it sends silence (section 13) |
| `C62_P25_TX_TG` | `1` | With `C62_P25_TX`: the talkgroup called until Settings > P25 > Talkgroup is set |
| `C62_P25_TX_SRC` | `1` | With `C62_P25_TX`: the radio ID sent until Settings > P25 > Radio ID is set |
| `C62_P25_TX_NAC` | `0x293` | With `C62_P25_TX`: the NAC sent when none is heard on the channel |
| `C62_DV` | `ON` | D-STAR and YSF receive modes "S" and "Y" (section 14). Needs `C62_DMR`; speech with `C62_DMR_VOICE` |
| `C62_DV_TX` | `ON` | D-STAR and YSF transmit (section 14). Needs `C62_DV` and `C62_DMR_TX` |
| `C62_DPMR` | `ON` | dPMR receive mode "R" (section 16). Needs `C62_DMR`; speech with `C62_DMR_VOICE` |
| `C62_DPMR_TX` | `ON` | dPMR transmit: PTT in R mode calls an ID or talkgroup, clear speech only. Needs `C62_DPMR` and `C62_DMR_TX`; add `C62_DMR_VOICE=ON`, or it sends silence (section 16) |
| `C62_CHANNELS` | empty | Also build the channel list image `channels.bin` from this list (section 6). The firmware itself holds no channels |
| `C62_REMOTE` | `OFF` | Remote control over the programming cable, for automated tests (section 8). PTT does not work in these builds |
| `C62_REG43_SWEEP` | `OFF` | Cycle `REG_43` through 7 test values in M17 RX |
| `C62_REG43_SWEEP_MS` | `1400` | Recorded time per sweep value (one burst covers all 7 values) |

CMake remembers options in `build_c62`. To drop one, pass it again with its
default value or delete `Super62/build_c62`.

Notes:

- Windows: run this from a WSL2 shell, with the folder inside WSL.
- Apple silicon: the image builds natively for arm64.
- Without Docker: the same steps are in `build.sh`. Install the Zephyr SDK
  0.16.8 `arm-zephyr-eabi` toolchain, `west`, `cmake`, `ninja`, `gperf`,
  `dtc` and `meson`, then follow the script.

## 2. Flash

**[FLASHING.md](../scripts/c62/FLASHING.md) has the full steps for macOS, Linux and
Windows**: installing `cskburn`, finding the cable's port, burn mode, the
backup, flashing and what to do when it fails. For a first flash, follow it
and then [FIRST_FLASH.md](../scripts/c62/FIRST_FLASH.md), which turns the features on in
stages.

In short: use [`cskburn`](https://github.com/LISTENAI/cskburn/releases)
over a programming cable with a Kenwood plug. To enter burn mode: radio
off, hold the lower side key, power on, release the key. The screen stays
dark. Don't press the main PTT while flashing: it shares the boot ROM's
UART RX line. The radio leaves burn mode after each command, so enter it
again before each one. The commands, with your port in place of
`/dev/ttyUSB0` (`/dev/cu.…` on a Mac, `COM3` or similar on Windows):

```bash
# Once, before anything else: back up your radio's own flash (it is per-unit)
cskburn -s /dev/ttyUSB0 -C 6 -b 115200 -v --read 0x0:0x400000:backup.bin

cskburn -s /dev/ttyUSB0 -C 6 -b 115200 -v --verify-all \
    0x100000 Super62/build_c62/zephyr/dsp_firmware.bin \
    0x000000 Super62/build_c62/zephyr/zephyr.bin

# Your channel list, once and whenever it changes (section 6)
cskburn -s /dev/ttyUSB0 -C 6 -b 115200 -v --verify-all 0x2c0000 channels.bin
```

### Self test

A bench tool, only in builds with `-DC62_SELFTEST=ON` (not in releases):
**Menu** > **Tools** > **Self test** checks each part of the
radio. It only reads: it changes no setting and does not transmit. Four
pages, **#** and **\*** go from one to the next:

| Page | Shows |
|---|---|
| Parts | Each part, green if it works, red if not: Radio chip (the BK4819 answers), FM chip (the BK1080's ID is 1080), PSRAM (written and read back), DSP (started), Audio (running), Battery (between 6.0 and 8.8 V), Ch list (channels and names, or `none`), Memories, Saved calls. **Green** checks again, **Up** / **Down** scroll |
| Live | Signal (dBm), battery voltage and charge, microphone level (talk into it), PTT, time since power on |
| Keys | Each key lights up green once pressed, the last one amber, with `long` for a long press. PTT and the side key included. Here every key is only shown: hold **#** or **\*** to change page, hold **red** to leave |
| Registers | The radio chip's 128 registers, live, two a line; **Up** / **Down** scroll |

**Red** leaves (held on the keys page). A red part says where to look:
no channel list is `none` in white, not an error.

## 3. Capture the RX baseband

The dump is off by default, as it shares the cable with the TETRA receive
log: build with `-DC62_BASEBAND_DUMP=ON -DC62_TETRA_LOG=OFF` to use it.
A build folder made before keeps its own setting; if the build then stops
saying both use the console UART, add `-DC62_BASEBAND_DUMP=OFF` once.

The dump uses the UART TX line on the Kenwood connector, which is the line
your programming cable receives on. Put the radio in **M17 mode** on the
wanted frequency. M17 mode applies the flat audio path: AF bypass, no
emphasis, no DC filters and the wide `REG_43`. Then:

```bash
pip install pyserial
python3 Super62/scripts/c62_bbdump.py -p /dev/ttyUSB0 -t 200 -o tetra
```

A 115200-baud cable moves about 11.5 kB/s, and 48 kHz 16-bit audio is
96 kB/s, so the radio works in bursts. It records 10.4 s without gaps into
PSRAM, then takes about 91 s to send them. Recording starts again once the
burst is sent. `-t 200` gets about two bursts. Each burst becomes its own
file set:

- `tetra_burst001.wav`: 48 kHz mono 16-bit, for listening, sox or Audacity.
- `tetra_burst001.f32`: float32 in [-1, 1), for a GNU Radio *File Source*
  (float, 48 kHz).
- `tetra_burst001.csv`: per 5 ms packet, the sample index, `REG_43` value,
  RSSI (dBm) and flags.

The summary line reports peak and RMS level and a count of clipped samples.
**Check that clipping is 0 on a real TETRA signal.** Its discriminator output
swings much further than the ±2 kHz test tones. If it clips, lower the BK4819
RX gain (`REG_48`, in `m17Fields` in `radio_C62.cpp`) or `C62_ADC_RX_GAIN_*`
in `hwconfig.h`.

Use `--raw capture.bin` to also keep the raw bytes, and `-i capture.bin` to
parse them again later. Stray bytes from the boot log or the DSP are skipped
by resynchronising on the packet header and checking a CRC. The packet format
is documented in `platform/drivers/audio/baseband_dump_c62.h`.

With a faster USB-UART adapter (CH340, FT232R, CP2102N), build with
`-DC62_BASEBAND_DUMP_BURST=OFF -DC62_BASEBAND_DUMP_BAUD=1500000` for a
continuous stream. Pass the same `-b` to the script. 921600 baud is enough
with `-DC62_BASEBAND_DUMP_FORMAT=2`.

## 4. RX bandwidth (BK4819 REG_43)

From the BK4819 V3 register list:

| Bits | Field |
|---|---|
| `<14:12>` | RF (channel) filter bandwidth: 1.7, 2.0, 2.5, 3.0, 3.75, 4.0, 4.25, 4.5 kHz |
| `<11:9>` | Same filter, used instead when the signal is **weak** |
| `<8:6>` | AF TX LPF2 (TX only) |
| `<5:4>` | BW mode: 0 = 12.5 kHz, 1 = 6.25 kHz, 2 = 25 kHz. Bit 5 doubles the filter bandwidth and the IF |
| `<3>` | Undocumented, set in every known firmware |
| `<2>` | +6 dB after the FM demodulator |

The measured `0x7828` (25 kHz mode) left `<11:9>` at 3.75 kHz. The chip then
narrows the channel filter on weak signals, which is when a wide-band digital
signal can least afford it. `C62_WIDE_RX` uses `0x7e28` (4.5 kHz × 2 in both
cases), the widest documented setting. Above that are only undocumented bits.
`C62_REG43_SWEEP` measures them with your multitone setup. Each burst then
holds 1.4 s each of `7808 7828 7e28 7e2c 7e38 7e20 fe28`. Split them with
`c62_bbdump.py ... --split-reg43` and skip about 50 ms at each value change.

## 5. TETRA mode

Hold the **side key** and press **5** to change the mode: FM, M17, T. Or
pick a TETRA channel of the channel list (section 6), which starts T mode
by itself. In **T** mode the radio receives a TETRA TMO downlink (a base
station, pi/4-DQPSK) and decodes it on the radio with
[libtetra](https://github.com/sp5wwp/libtetra). It is receive only: PTT does
nothing. Tune to the base station's downlink frequency as usual, or to any
cell of the network: cell tracking finds the best one.

TETRA direct mode (DMO) is received too, and recognised by itself: both
receivers run until one of them decodes, and the radio changes over about
two seconds after the signal does. Direct calls and calls through a type 1
repeater or a gateway are shown with the repeater's or gateway's address.
DMO comes in single bursts, each from a radio with its own timing and
frequency; `openrtx/src/protocols/TETRA/TetraBurst.c` demodulates them one
by one. `tests/platform/c62_dmo_host.c` runs it on a capture.

The main screen shows, in VFO and memory mode alike:

| State | Line 1 | Large | Small, grey |
|---|---|---|---|
| No signal | Last call heard, or demodulator figures | `T searching`, or `T scanning` while looking for another cell | The channel being tried, else the frequency |
| Locked to a cell | Last SDS for 30 s: its sender by name in white, then its text scrolling in yellow; else last call heard, or demodulator figures | `T <location>` | Frequency received, after `Ch <n>` in memory mode; `enc` on the right if the cell encrypts |

The station is drawn in the largest font that fits. During a call the
screen shows instead, from the top:

1. The called group or radio, large.
2. The talking party, or `unknown` in grey.
3. The location.
4. A loudspeaker and the length of this transmission, e.g. `0:12`, or
   `Idle`, or a lock and `Encrypted`.

Talkgroups and radios show by name when the channel list names them
(section 6), the location as a named location area, else the channel of the
list on this cell's main carrier, else `LA <n>`. Colours: talkgroups sky
blue, locations white beside a green radio mast, the talk time amber, idle
and figures grey, warnings orange. For 5 s after the radio moves to another
cell, an arrow points to the new location in bright green, e.g.
`→ Z7 StClair W`, and the grey line
says where the radio came from, e.g. `from Z6 Downsview`. The green LED is
on while the radio is locked to a cell.

One call at a time: when several calls are active on the cell, the radio
plays and shows the first one, through the pauses between its
transmissions, until it has been silent for 2 s. Then another call can take
over. An alarm call takes over at once. Every call still goes to the recent
calls. A call also wakes the screen and keeps it on until it ends.

The meter at the bottom has two labelled bars (no volume bar: the C62's
knob sets the volume in hardware, out of the firmware's sight): `SIG` the
signal strength (S0 to S9+20) and `DEC` the
decoding quality, full at 10% phase error or better and empty at 45%,
where decoding fails. `SIG` and `DEC` are green when good, yellow when
fair and red when poor: from S7 and S4 for the signal, up to 21% and 32%
phase error for decoding. A call stays on screen for 10 s after its
last activity unless its release is decoded. During a call to or from an
alarm talkgroup the screen turns red, and three beeps sound once. The same
goes for a call the network marks as an emergency, on any talkgroup the
filter lets through: its label is `EMERGENCY`.

The top bar shows the talkgroup filter, `TG All` in white or another filter
in yellow (section 6), or `Hold <name>` in yellow while a talkgroup is held:
a temporary filter that lets only its calls through. The buttons are in
the quick reference at the top of this file.

Speech starts 150 ms after the first traffic slot: TETRA leaves a gap of
113 ms in every multiframe (frame 18), which the buffer must cover. A
talking party shows as `unknown` (a called group as a dash) when the
network has not sent that identity since the radio started listening,
typically because the call was set up before.

The demodulator figures on line 1, e.g. `e11% -234Hz o0 r1`:

- `e`: RMS phase error in % of pi/4. About 13 to 17% on a strong, clean
  signal once the frequency correction has settled (measured on a C62
  with a signal generator); decoding fails above about 45%.
- the carrier offset in Hz.
- `o`: overruns, blocks of samples lost because the radio could not keep
  up. This should stay at 0: if it counts up, the radio is short of CPU
  time, and speech will break up.
- `r`: restarts of the burst synchronisation: at start, after an overrun,
  or after the demodulator followed a jump in the signal's timing. A
  replayed recording causes one at every loop.

How it works: the BK4819 runs the same flat, wide receive path as M17
(`REG_43 = 0x7e28`, AF bypass). The 48 kHz discriminator output goes to
`openrtx/src/protocols/TETRA/TetraDemod.c`: integrate-and-dump over each
symbol, a timing loop for the sample clock offset, a running fit of gain
and carrier offset, and a 9-tap equalizer seeded with taps measured on the
C62 (`CONFIG_TETRA_EQ_INIT` in `hwconfig.h`). Its soft bits go to libtetra.

Speech: clear (not encrypted) speech is played on the speaker. libtetra
decodes each traffic slot into two speech frames, and
[OpenACELP](https://github.com/sp5wwp/OpenACELP) decodes them into 8 kHz
audio, with its built-in TETRA codebooks (EN 300 395-2). The speaker is
released after one second without speech. `-DC62_TETRA_SPEECH=OFF` builds
without it.

The baseband dump keeps working in T mode, to capture what the radio
receives.

### Call following

A cell often has several carriers: the main one, which you tune to, carries
the control channel, and calls get traffic channels that may be on another
carrier. With call following the radio goes with the call: when a speech
call is given a channel on another carrier, it retunes there and decodes
only the call's timeslots, then comes back to the main carrier when the
call is released, stays silent for 10 s, turns out to be encrypted, or the
radio loses the signal. Line 3 of the call screen then shows the carrier
in small grey text after the location, e.g. `Malvern 423.5875`.

- libtetra tracks the channel allocations and asks to retune. The radio
  decides which calls to follow, in
  `openrtx/include/protocols/TETRA/TetraFollow.h`.
- It follows one call at a time, the first clear speech call it sees,
  including calls that stay on the main carrier. Encrypted and data calls
  are not followed.
- A call that started on another carrier while it was following one is
  joined late: when the radio is back on the main carrier with nothing to
  play, it goes to a call still going on elsewhere that the talkgroup
  filter lets through, once per call. The log shows `follow: join call`.
  Late join in the TETRA settings turns this off.
- **Priorities** come from the channel list: `TF_PRIORITY(n)` gives a
  talkgroup's calls priority n, from 1 (lowest) to 15. Alarm talkgroups
  have 15 unless given another, and so do calls with the network's
  emergency priority; other calls have none (0). A call's priority is the
  higher of its talkgroup's and its talking radio's.
  - On the main carrier a call of higher priority takes over from the call
    heard, the speaker switching to its timeslot at once. An equal or lower
    one waits.
  - After a call of priority n, the radio stays on the main carrier for
    10 s before following a call of lower priority elsewhere: a
    conversation goes on as separate calls a few seconds apart, whose start
    the radio could not see from another carrier. Calls of priority n or
    more may leave; calls on the main carrier are still heard meanwhile.
  - A late join takes the call of highest priority.
  - The log shows `follow: priority N call C takes over`. On the TTC
    recording of 2026-11-19, with Transit Control at priority 5, the radio
    stays home through a Transit Control conversation it used to miss half
    of, then joins the Davisville Yard call on the second carrier.
- All carriers of a cell share the TDMA timing, so the radio keeps its slot
  timing across the retune instead of synchronising again. A secondary
  carrier may carry no synchronisation bursts at all.
- The carrier frequencies come from the cell's broadcast, or from the
  allocation itself when it names another band or offset (extended carrier
  numbering). They keep your tuning offset from the main carrier. The radio
  does not follow if it is more than 12.5 kHz from the main carrier.
- With transmission trunking, where each transmission gets a new channel
  through the control channel, the radio comes back after the 10 s of
  silence and may miss the start of the next transmission.
- `-DC62_TETRA_FOLLOW=OFF` builds without it: the radio stays on the tuned
  carrier.

### Cell tracking

A TETRA network is many cells, each a base station with its own main
carrier: the surface sites, and the subway zones fed by radiating cable
along the tunnels. Each cell broadcasts the carriers of its neighbours. With
cell tracking the radio moves between cells by itself, like a TETRA radio
does:

- While locked, if the cell gets weak (its signal averaged over about 2 s
  below -88 dBm, a few dB before decoding suffers), it measures each
  neighbour every 3 s, retuning for about 5 ms, and moves to one that is at
  least 6 dB stronger twice in a row. Not during a call.
- When the cell is about to be lost (below -91 dBm, or locked but nothing
  decoded for a second), it measures every second, during a call too, and
  moves at the first measurement that finds a stronger neighbour, or at
  once to one the last measurement found. A lock lost while measuring makes
  it take the strongest neighbour.
- The neighbours add up: a cell names a few at a time (a TTC site 11 or
  more), and they are forgotten on a move to another cell.
- A move to another cell restarts the receiver and forgets the calls of
  the last cell, whose call numbers and carriers mean other things on the
  new one.
- Locked on a secondary carrier of a cell (a search can find one: the
  channel list holds them), it moves to the cell's main carrier, where
  calls are set up.
- When the signal is lost for 2.5 s, it measures the neighbours and every
  TETRA channel of the channel list, then tries the strongest in turn,
  2.5 s each, until one locks. The screen shows `T scanning` meanwhile,
  and below it the channel being tried.
- A long **0** searches for the best signal straight away, without
  waiting for the cell to get weak or the lock to be lost: it measures the
  neighbours, every TETRA channel of the channel list and the cell itself,
  then moves to the strongest, unless the cell received is within 3 dB of
  it. If the strongest does not lock, the next ones are tried, as when the
  lock is lost. The line under the station shows `scanning` meanwhile;
  measuring takes about 30 ms per carrier, and may click in a call.
- The grey frequency shows the cell received. The talkgroup filter and the
  hold stay as they are.

A move costs about a second of silence while the radio synchronises to the
new cell. Replayed on a TTC recording (section 9), riding away from a site
it moves while still locked; a site lost at once (a tunnel) costs about
1.5 s. The thresholds come from a simulation of the C62's receiver: they
need checking on the radio, with logs of moves.
`-DC62_TETRA_ROAM=OFF` builds without it.

To check what the radio would do on a network without flashing, replay a
baseband dump through the same demodulator, libtetra and follower with
`tests/platform/tetra_trace.c` (build instructions in the file):

```bash
./tetra_trace tetra_burst001.wav
```

It prints the cell, every call control event with its channel allocation,
libtetra's retune requests with the radio's answer, and each retune the
radio would make (lines starting with `>>`). A recording holds a single
carrier, so it shows the decisions, not what the radio would hear
afterwards. Use `-n` for recordings not made with a C62.


### Hunt

Cell tracking only knows the carriers of the channel list and the ones a
cell announces. In another area, with a different set of sites, none of
them may be there. The hunt sweeps a range of frequencies instead, like a
TETRA radio does on a cold power on:

- It reads the signal every 25 kHz, takes the strongest peaks, reads again
  around each on the 6.25 kHz raster a carrier sits on (offsets 0, +-6.25
  and +12.5 kHz), then tunes to them in turn and waits for a lock and the
  cell's network codes (MCC and MNC).
- **Auto find** (Settings > TETRA, on at first): when no cell has been found
  for 15 s, the radio hunts by itself, +-5 MHz around the frequency it was on
  (**Find span**: +-2, +-5 or +-10 MHz; the finder's typed range plays no
  part in it), and stays on the first cell of the
  network it had last (any cell at a cold power on). If nothing is found it
  goes back, and waits a minute before it tries again. Off: only the keys
  hunt.
- **Scan all bands:** sweeps all the TETRA bands the radio receives (380-400,
  410-430 and 450-470 MHz; not the 800 MHz ones) and lists every network
  found, strongest first, with its MCC-MNC and carrier, then goes to the
  strongest one.
- **TETRA finder:** **Menu** > **Tools** > **TETRA finder**, from any mode, or pick it
  as the action of P1, P2 or red, short or long (Settings > Custom Keys).
  Its rows: **Find nearby cell** (this network's cells around the
  frequency), **Scan range** (any network between **From** and **To**),
  **Scan all bands** (every TETRA band, any network), **History**, **Auto
  find**. A grey line at the bottom says what the selected row does. Red goes
  back. Started from another mode, a hunt changes to T mode and the radio
  stays in it; in a zone without a TETRA channel, or with TETRA mode turned
  off (Settings > General), the grey line says why it can't.
- **Scan range:** on **From** and **To** type the frequency in MHz, `412`
  then green for 412.00000 (Up/Down erases, red leaves it as it was, `0`
  goes back to Auto). It hunts exactly between them, the lower first
  whichever way round they are, inside the TETRA bands or not: 18 to
  600 MHz, at least 0.1 MHz apart. It lists every network found, as Scan all
  bands does. The grey line says how long it takes: the sweep alone (about 1 s
  for 1.8 MHz) to about the longest, when it has up to 20 strong carriers to
  try. With both on Auto it hunts Find span either side of the frequency; with
  one set, twice the span from it. A range of 5 MHz or less tries every
  carrier again, also those passed over (below).
- **History** lists the cells the hunts found since power on, newest first
  (up to 10; a cell found again moves to the top): network and country
  (`302-2013 Canada`), location area, frequency and how long ago. Green
  tunes one (not while a hunt runs). Kept in memory only.
- **Hunt screen:** green on Find nearby cell, Scan range or Scan all bands
  starts it and opens its screen: what it is doing (`Sweeping`, `Checking peaks`,
  `Trying 2 of 6`), the frequency, the span and a bar. At the end it says
  the network found (`302-2013`), `3 networks`, `Nothing found` or
  `Stopped`, then lists the cells found, each on its main carrier
  (`LA 28  422.68750  -89`; with several networks `2013 LA28 ...`), and
  **Hunt again**:
  Up/Down picks one, green tunes it. Under the result, the country of the
  network (from its MCC). Green or red during a hunt stops it; the screen
  then says `Stopped` and lists the cells found so far. After the end, red
  goes back to the finder. A carrier that doesn't lock is
  also tried 6.25 kHz below and above, and passed over by the hunts of
  the next 30 minutes, so that weaker peaks get their turn. A hunt of all
  networks started on a cell comes back to it at the end. The main screen also shows `hunting`
  and how far it has got.

### TETRA settings

**Menu** > **Settings** > **TETRA** switches parts of T mode on and off.
Select a line, press **green**, then **Up** turns it on and **Down** off;
**green** again or **red** to finish. Like the other settings they are
saved a few seconds after a change, and all but Save calls are on at
first.

| Setting | On | Off |
|---|---|---|
| Follow calls | Follows a call to the carrier the network moves it to (Call following above) | Stays on the main carrier: calls on other carriers are shown but not heard |
| Late join | When a call ends, joins a call still going on on another carrier, which started while the first one played (Call following above) | Only calls whose start it sees while free are followed |
| Cell tracking | Moves between cells by itself (Cell tracking above) | Stays on the channel you picked. A long **0** still searches once |
| Alarm beep | An alarm or emergency call beeps three times and turns the screen red | Red screen only |
| Keep filter | Starts with the talkgroup filter you last picked | Starts at `TG All` |
| Last call | Line 1 shows the last call heard and how long ago, e.g. `Transit Control 25s ago` | Line 1 stays empty (short messages still show there, long **\*** still shows the signal figures) |
| Save calls | Which calls heard are kept on the radio (Saved calls below): All, Marked (talkgroups marked `TF_SAVE` in the channel list), or Filter (the talkgroups the talkgroup filter lets through). Alarm calls are kept in all three. **Up** / **Down** step through them | Off (at first): calls are not kept; the instant replay (**P2**) still works |
| Freq. correct | The bottom line shows the correction in use on the right, `AFC +120` (Hz), green while it is measuring (blocks decoding), grey when it holds, `AFC off` when turned off. Tunes itself so the signal decodes best: the C62 decodes best about 1.6 kHz off the channel frequency, plus its crystal error. Found within about 20 s of decoding and kept across channel changes. Remembered at power off, so the radio starts corrected even on a weak signal. If a strong signal stops decoding for 8 s, it goes back to the remembered correction, then to none, and searches again | Tunes exactly to the channel frequency |
| Show freq | The bottom line starts with the frequency in memory mode too | The frequency in VFO mode only, the network in memory mode (at first) |
| Auto find | Hunts by itself for a cell on unknown frequencies when none was found for 15 s (Hunt above) | Only the keys hunt |
| Find span | How far Find nearby cell and Auto find reach either side of the frequency: +-5, +-2 or +-10 MHz (a range of your own: Scan range in the TETRA finder) | |
| Cell country | The cell line of a cell without a name in the channel list starts with the country, `Canada 2013 LA 30` | The country is left out: `302-2013 LA 30` |
| Cell network | A three-way choice. Auto: the network code is shown, `Canada 2013 LA 30` (with the country turned off the whole code, `302-2013 LA 30`). MNC only: the network code alone as the main text, the country left out, `2013 LA 30` (turn Cell LA off for just `2013`). Off: the network code is left out, `Canada LA 30`. **Up** / **Down** step through them | Auto (at first) |
| Cell LA | The location area is shown, `Canada 2013 LA 30` | The location area is left out: `Canada 2013`. With all three off, the location area is shown anyway |

Follow calls and Cell tracking only do something in a firmware built with
them, which is the default (`C62_TETRA_FOLLOW`, `C62_TETRA_ROAM`).

### Saved calls

With **Settings** > **TETRA** > Save calls on, the calls heard with
speech are kept on the radio: all of them, those to talkgroups marked
`TF_SAVE` in the channel list (Marked), or those the talkgroup filter lets
through (Filter). Keeping only the ones you care about makes the room last
much longer. They are in the calls list (**0** in T mode, or **Menu** >
**Saved calls**) with the calls heard since power on: the length in green,
the date and time (the network's time, which TTC sends; for calls today, how
long ago, like `5 min ago`) and who talked first. **Enter** on one, then
**green** plays it; hold **green** twice to delete it.

A call received meanwhile does not stop the playback: it is decoded, logged and shown as usual, without its sound; the sound comes back once the playback ends. The same goes for the instant replay (**P2**). An alarm call is the exception: it stops the playback and is heard at once.

The speech is kept as it arrives, still coded, about 38 kB a minute, and
decoded again when played, so it sounds as it did live. A call is held in
memory while it lasts (up to 3 minutes: the rest of a longer one is not
kept) and written to flash after it ends, in a 704 kB area after the
channel list (about 18 minutes of calls); when it is full the oldest calls
make room. Calls under a second, and encrypted calls (no speech to keep),
are not saved. A call that starts while the one before is still being
written is not saved either.

The channel list image can be at most 64 kB (about 2000 channels): the
rest of its old area holds the saved calls.

### Messages

**Menu** > **Messages** lists the last 20 short messages (SDS) heard, text
and status alike, newest first: the sender by name and how long ago, then
the start of the text. **Green** shows one in full: from, to, when, how
many times it came (`x3`: the same text from the same sender within 30 s
counts once), and the text, up to 127 characters, wrapped. **Up** /
**Down** go through them, **red** goes back. Kept until the radio is
turned off.

### Activity

**Menu** > **Activity** shows which talkgroups and radios were called since
the radio was turned on, the busiest first: the name, the talk time
(how long someone was talking), the number of calls, and how long ago it
was last heard, or `talking now`. Every call heard counts, whatever the
filter, and the call played as well as the others on the cell.

**Green** shows one: talk time, calls and transmissions, when last heard,
and a bar for each of the last 24 hours, the oldest on the left, the
current hour in amber. **Up** / **Down** go through them, **red** goes
back. The 32 busiest are kept, until the radio is turned off.

### Receive log

The radio writes a line for each thing the TETRA receiver decodes or
decides on the programming cable, at 115200 baud, so you can watch call
following and cell tracking on a real network. It also keeps the last
256 kB of lines, an hour or several depending on how busy the network is,
so you can ride with nothing connected and read them afterwards. A raw baseband dump needs bursts or a fast adapter;
the log is about 100 bytes a second at most.

```bash
pip install pyserial
python3 Super62/scripts/c62_log.py -p /dev/ttyUSB0 -o ride.log
```

The script prints each line and appends it to the file, after the
computer's clock time. On the radio, **side key + 0** sends the kept lines,
between `--- stored log` and `--- end of stored log` (256 kB take about
25 s). The log is also kept in flash (64 kB, written every 30 s, not while
transmitting), so it survives turning the radio off: **side key + 0** first
sends the earlier sessions, between `--- previous sessions` and `--- end of
previous sessions`, each starting `--- session, boot N ---`. Up to the last
30 s before a power off can be missing. The per-second `dmr 1s:` lines are
not kept in flash. Any serial terminal at 115200 baud works too, and so does a phone
with a USB OTG serial app.

Each line starts with the seconds since power on. A real log, from a
recording of the TTC's Malvern site (scripts/c62_decode_capture.py and
`tetra_trace -L`), with the TTC channel list, Transit Control at
priority 5:

```
     0.810  sync locked
     0.810  cell 302-2013 LA 30 CC 30, main carrier 939 = 423.48750
     0.870  call 24 setup to G 101011 (Transit Control) from 6053, carrier 939 = 423.48750 slots 4
     1.970  network time 2026-11-19 16:30:02 local
     1.970  neighbours: 422.46250, 422.46250, 422.32500
     2.340  sds from 5398 to 319083: data (protocol 2, coding 16): 00 a0 a8 fd 4e 30
    42.240  call 28 setup to G 101011 (Transit Control) from 6301, carrier 939 = 423.48750 slots 4
    42.560  voice call 28 from 6301
    44.110  call 29 setup to G 100004 (Davisville Yard) from 1215646, carrier 943 = 423.58750 slots 1
    44.110  retune: call 29 to carrier 943 = 423.58750 slots 0x1: declined
    49.810  call 28 release to G 101011 (Transit Control), carrier 939 = 423.48750 slots 4
    51.440  call 30 setup to G 101011 (Transit Control) from 40106, carrier 939 = 423.48750 slots 4
   100.870  call 31 release to G 101011 (Transit Control), carrier 939 = 423.48750 slots 4
   110.870  follow: join call 29 on carrier 943 >> 423.58750 slots 0x1
   110.900  sync locked
   115.260  call 29 release to G 100004 (Davisville Yard) from 3523, carrier 943 = 423.58750 slots 1
   115.260  follow: back to the main carrier >> 423.48750
   115.320  sync locked
```

The Davisville Yard call on the second carrier is declined while Transit
Control talks, then joined 10 s after the conversation ends. Lines the
recording cannot give, as they need the radio's own signal readings, look
like this:

```
    40.100  roam: weak cell (-97 dBm), measuring 2 neighbours
    40.160  roam: measured 2: 422.68750 -88, 422.46250 -101
    46.200  roam: move to a stronger neighbour >> 422.68750 (-88 dBm)
    50.000  signal -85 dBm on 422.68750, locked, phase error 14%, offset -12 Hz, correction +1590 Hz, crc ok 1234, reacquired 1, realigned 0
```

- `sync`, `cell`, `neighbours`, `network time`: the lock and the cell. A
  cell or neighbour line comes again only when it changes (the cell
  broadcasts its neighbours a few at a time, so that line changes often);
  the network time every 10 minutes, to match the log to a clock.
- `call`: every call control event, with the talkgroup and radio names of
  the channel list, the allocated carrier and timeslots, and `filtered
  out` for calls the talkgroup filter holds back. `voice call` marks the
  start of each transmission heard, `sds` a short message or status: its
  text, or `data (protocol, coding): bytes` for a message that is not
  printable text (the TTC sends many).
- `retune`: libtetra asking to follow a call to another carrier or back,
  and the radio's answer (`>>` where it tuned, or `declined` / `filtered
  out`; a decline is logged once per call, though libtetra asks again on
  every block). `follow:` is the radio moving on its own: joining a call
  late, a priority call taking over, going back (silence, encryption, a
  filter change).
- `roam:`: cell tracking and the long **0** search: what was measured,
  the moves and tries, and `staying on` when the cell received is best.
- `filter`, `start on`, `samples lost`, and every 10 s `signal`: signal
  strength, frequency, lock, decoding quality, and three counts since the
  receiver started: `crc ok` downlink blocks that passed the CRC (it should
  climb while locked), `reacquired` demodulator restarts and `realigned`
  slot grid moves (both should stay low). `correction` is the fine tuning
  the frequency correction applies (TETRA settings).
- `--- N lines not sent` if the cable could not keep up; those lines are
  still in the kept log.

The kept lines are lost at power off. Zephyr and the DSP print on the same
line, mostly at boot. `-DC62_TETRA_LOG=OFF` builds without the log, and
`-DC62_TETRA_LOG_HISTORY=` sets how many bytes are kept.

## 6. Channels and settings

### Saved settings

The radio saves the menu settings (brightness, squelch, timers and so on)
and the channel in use 5 s after you last changed one, or 1 s after you
leave the Settings menu, and starts with them. The C62 notices power off
too late for a reliable flash write, so it does not wait for it: turning
off sooner loses that change. At power on, settings out of range (left by
another firmware) go back to safe values. The channel comes back in VFO mode: a memory channel you were on
returns as its frequency and mode, so T mode on a TETRA cell starts
receiving again by itself. In T mode it is the cell the radio was last
locked to that comes back, not the channel picked before cell tracking
moved: switched off on a ride, it starts on the last station's cell. A
frequency kept that is a channel of another mode (T mode on GMRS 1) is
replaced by the first channel of the mode. The talkgroup filter comes back too, unless
Keep filter is off (TETRA settings); a held talkgroup does not.

The first start uses the defaults: VFO mode on 430.000 MHz, M17. Settings
are kept in an emulated EEPROM in the first 16 kB of the flash area at
`0x2b0000`, which the stock firmware leaves empty; the calibration at
`0x3b0000` is never written. Only what changed is written, and the writes
are spread over that area. Settings saved by sp5wwp's C62 firmware are
read too: the TETRA settings it does not have start on.

### Settings menu

Menu > Settings is grouped:

| Page | What is on it |
|---|---|
| General | Callsign, D-STAR repeater, D-STAR to, Boot message (the station on the start screen, up to 16 characters), Step, Mode change, Low battery (a beep and a note at that charge, 0 off), the modes on/off |
| Display | Brightness, contrast, timers, Keypad light (Auto: dims with the screen; Full; Off) |
| Sound | Speaker boost, Boot sound, Key beep, Talk permit, Roger beep, Scrambler, Voice squelch, Voice, Phonetic |
| Custom Keys | Key map (what each key does on the main screen), P1 short, P1 long, P2 short, P2 long, Macro latch, Auto lock (seconds without a key before the keys lock, 0 off) |
| Transmit | Transmit (On, or Off: no transmitting in any mode), Offset (opens a list of the standard repeater shifts: none, 100 kHz for 10 m, 600 kHz for 2 m, 1.6 MHz for 1.25 m, 1.7 MHz for 6 m, 5 MHz for 70 cm in the US, 7.6 MHz for 70 cm in Europe, or your own typed in; Direction picks + or -), Direction, Mic gain, Talk permit, Roger beep, VOX, VOX delay, TX timeout, Busy lockout |
| Scan | Resume, Modes, Scan from / to / step, Skipped channels, Dual-Watch, Watch freq |
| The modes | TETRA, M17, FM, DMR, NXDN, P25, dPMR |
| System | Time and date, GPS, Default settings |

Talk permit and Roger beep are on both Sound and Transmit. A setting with
more than three choices opens a list: Up/Down to move, green to pick, red
to leave it unchanged. Talk permit, Roger beep and Boot sound play the
choice under the cursor, quietly. Each page opens on the row it was left on.

- **Boot sound**: Motorola (the default), Arpeggio, Data burst, Three beeps,
  Beep, Off.
- **P1 short / long, P2 short / long, Red short / long**: each one of Replay (the instant
  replay), Monitor (hear everything while held: squelch open, and on FM
  whatever the receive tone), Reverse (listen on the
  transmit frequency while held), Scan, Dual-Watch on/off, Power
  (low/high), Key lock, Spectrum (FM), Tone scan (FM), Torch, TG hold (TETRA, DMR, NXDN
  and P25: hear only the talkgroup of the call, until pressed again; pink
  `Hold` in the header), DW A/B (the Dual-Watch side to transmit on), Step
  size (the next VFO step), Zones (the zone list, to pick one), Keep freq
  (Mode change on or off), Chan/VFO (VFO or memory mode), Skip in scan (scan
  passes over this channel, or not) or Nothing.
  Scan in T mode is the search for the best signal. New or reset
  settings: P1 short Zones, P1 long Torch, P2 short Replay, P2 long TG
  hold, Red short Chan/VFO, Red long Scan. In DMR, NXDN, P25, dPMR and T mode
  red stops a call heard before its own action. A short
  press acts when let go; Monitor or Reverse as a short press starts at
  once and leaves no long press. Torch and TG hold work on any screen, the
  others on the main screens.
- **TX timeout**: Off, 30 s, 1, 2, 3 or 5 min. The transmitter stops; let
  go of PTT to key up again. On a PTT transmission it also sounds the alarm
  (a VOX transmission stops without it).
- **Busy lockout**: Off (at first) or On: PTT, VOX or the computer's PTT on
  a busy channel does not transmit. While PTT is held a red band over the
  screen says `CHANNEL BUSY`, `Release PTT` (and `BUSY` at the top left),
  with a low beep if Key beep is on or the voice prompts are at Beep or
  above; the beep gives way to a call you are hearing. Let go
  and press again once it is clear; PTT held does not key up by itself, and
  a transmission under way is never cut. Busy is, in FM, a signal over the
  squelch, whatever its tone (a repeater's tail too; with the squelch Off,
  or Monitor held, as if it were at level 4); in M17, D-STAR, YSF and dPMR a
  signal of that mode; in DMR, NXDN and P25 a call, so you can answer while
  a repeater only holds its carrier.
- **Mic gain**: Normal, or -12 to +12 dB in 3 dB steps, for your voice in
  every mode, FM included. The digital modes even out your level by
  themselves: a higher setting sends you louder and denser, a lower one
  quieter. A receiver that evens out levels too (this firmware does) hides
  part of the change. In FM a higher setting lifts quiet speech; loud speech
  close to the microphone stays as it was. Turn it up if others hear you too
  quietly, down if you sound distorted.
- **Mode change**: Mode's own (each mode goes back to the VFO frequency it
  had) or Keep freq (the VFO stays on its frequency as you go through the
  modes, to find which one a signal is). Memory mode is not affected.

### Receive range

The radio receives from 18 to 600 MHz: the VFO, channels, scan and the
spectrum take any frequency there. It transmits only in its rated bands,
137 to 174 and 400 to 480 MHz: elsewhere PTT shows `NO TX` and nothing is
sent. The front end is filtered for those bands, so reception outside them
is weaker the further out; above about 574 MHz nothing is heard.

### Channel lists

Memory mode channels, and the names and filters of TETRA talkgroups, come
from a **channel list** flashed on its own at `0x2c0000`, next to the
firmware. The firmware holds none: everyone flashes the same firmware and
their own list, and changing the list does not need a new firmware.

A list is a text file, one entry per line. Start from
[`channels/example.h`](../scripts/c62/channels/example.h):

```c
CPS_CHANNEL("2m Simplex", 146550000, OPMODE_FM)
CPS_CHANNEL("TETRA Site 1", 390012500, OPMODE_TETRA)
```

with the name (ASCII, 12 characters show on screen), the frequency in Hz
and `OPMODE_FM`, `OPMODE_M17`, `OPMODE_TETRA`, `OPMODE_DMR` or
`OPMODE_NXDN`. These channels are receive only. `FM_CHANNEL` gives an FM
channel a transmit frequency, width and tones (section 10);
`M17_CHANNEL("Name", frequency_hz)` is an M17 channel, which transmits;
`TX(hz)` after the frequency is a repeater's input, `RX_ONLY` inhibits
transmit;
`DMR_CHANNEL`, `NXDN_CHANNEL`, `P25_CHANNEL` and `DPMR_CHANNEL` are in
sections 11, 12, 13 and 16.

Turn the list into an image and check it, with Python 3 and nothing else:

```bash
python3 Super62/scripts/chlist.py my_channels.h -o channels.bin
python3 Super62/scripts/chlist.py --show channels.bin
```

The script stops with the line number of anything it cannot read. Then
flash the image, radio in burn mode (FLASHING.md, step 4):

```bash
cskburn -s /dev/ttyUSB0 -C 6 -b 115200 -v --verify-all 0x2c0000 channels.bin
```

To flash it with the firmware, add `0x2c0000 channels.bin` to the firmware
command. A build with `-DC62_CHANNELS=my_channels.h` (relative to the
Super62 folder) also writes the image as `Super62/build_c62/zephyr/
channels.bin`.

At power on the radio checks the image (a CRC over all of it) and prints
`Channel list: N channels, N TETRA names` on the log line. With no list, or
a damaged one, it has no memory channels and shows TETRA numbers instead
of names; everything else works. To remove a list, flash an empty one: an
image built from an empty file.

In VFO mode press **ESC** for memory mode, then **Up** and **Down**, or
type the channel number (quick reference), and **ESC** again to return to
VFO mode. The **Channels** entry of the menu lists them too. Each channel
sets its own mode, so a TETRA channel starts T mode directly.

### Talkgroups

The same list can name TETRA talkgroups and radios, and sort them into
filters you choose on the radio:

```c
TETRA_FILTER(OPS, "Operations")
TETRA_FILTER(MAINT, "Maintenance")

TETRA_ID(1001, "Dispatch", TF(OPS) | TF_PRIORITY(5))
TETRA_ID(2001, "Maint Crew", TF(MAINT))
TETRA_ID(9999, "Emergency", TF_EVERY | TF_ALARM)
```

`TETRA_FILTER` defines a filter, in the order the radio steps through
them, up to 30. `TETRA_ID` gives an SSI (the decimal ID), a name of up to
23 characters (a call shows it large in place of the number; about 20
fit across the screen) and the filters it belongs to: `TF()` of each, `TF_EVERY` for
all of them, `0` for none, plus `TF_ALARM` for an alarm talkgroup, whose
calls turn the screen red and sound three beeps, and `TF_PRIORITY(n)`, n
from 1 (lowest) to 15, for a talkgroup that comes first (Call following,
priority talkgroups), and `TF_SAVE` for a talkgroup whose calls are saved
with Save calls set to Marked (Saved calls). The call
screen, last heard line, recent calls and short messages show the names
instead of numbers.

In T mode, **#** selects the next filter and **\*** the previous one. The
top bar shows it: `TG All` in white lets every call through, any other
filter is shown in yellow. A call gets through when its talkgroup, or for
a call between two radios either radio, is in the filter. Its voice, call
screen and call following go with it. A long **#** holds one talkgroup
instead, see the quick reference.

The same filters serve N and P mode: give an NXDN or P25 talkgroup its
filters as a TETRA one's (`NXDN_ID(100, "Dispatch", TF(OPS))`,
`P25_TG(1201, "Fire", TF(OPS))`, with any `P25_SKIP` or `P25_PRIORITY(n)`
joined by `|`). There **#** and **\*** step through the filters holding
talkgroups of that mode, and the top bar shows the one picked. A group
call to a talkgroup outside it is not shown, played or followed. A filter
with none of a mode's talkgroups lets all of that mode's calls through.
The filter picked is the same in every mode.

A range of identities can be named and filtered at once, for radios that
follow a numbering plan. Entries of their own still come first:

```c
TETRA_ID_RANGE(500001, 500999, "Unit %u", 500000, TF(OPS))
```

names 500123 `Unit 123`: the name has one `%u`, which gets the SSI minus the
base.

Location areas can be named too, once you know them (the cell screen shows
`LA <n>` until then):

```c
TETRA_LA(1, "Downtown")
```

A network can be named too, by its MCC and MNC, wherever those would
otherwise show as numbers (the network line before a cell is known, and the
cell line when its location area has none of its own):

```c
TETRA_MNC(302, 2013, "Transit TETRA")
```

### Example: Toronto Transit Commission

[`channels/ttc_tetra.h`](../scripts/c62/channels/ttc_tetra.h) is a full list for the TTC's
TETRA network (MCC 302, MNC 2013): the three carriers RadioReference lists
as control channels at each of its 10 surface sites, named after the site,
then the control channels of the 13 underground subway zones (`Z1 Kipling`
to `Z13 VMC`). Usually one carrier per surface site carries the control
channel and synchronisation: that is the one where the radio locks, and
line 2 then names the site, e.g. `T CN Tower`. The zones reuse four
frequencies, so underground the one you receive depends on where you are.
Any of them is a good start: cell tracking (section 5) moves the radio to
the best cell and follows it from zone to zone, and searches all these
channels when the signal is lost.

It names the 137 TTC talkgroups and radios RadioReference lists, every
train run (`Run 253`, from the pattern of the runs RadioReference lists:
100000 plus the run number, whose first digit is the line; Line 4 runs are
assumed to follow it), and defines these filters:

| Filter | Talkgroups |
|---|---|
| Riding | What to hear on a train: the line calls of every line, Transit Control and subway incidents. One press of # from `TG All` |
| Subway | Rail operations on every line: line calls, PA, towers, yards, stations, train runs, subway incidents |
| Line 1, 2, 4, 5, 6 | That line's calls, PA, tower, yards and trains |
| Control | Transit Control, Events, Incidents 1 to 3 |
| Surface | All of the surface section |
| Streetcar | Streetcar control and supervisors, Surface Ch. 5, the carhouses |
| Bus | Bus operations, the garages, Wheel-Trans, Control to Bus PA |
| Maintenance | Signals, wayside, track, structures, radio techs, janitors, PRESTO, fire prevention |
| Security | Transit Enforcement, Special Constables |

`Red Alarm` and `911 Announce` come through every filter, and are alarms.

## 7. Preview the screen

`scripts/c62/ui_render.sh` draws the main screen on your computer with the
firmware's own UI code, at the C62's 160x128, and writes PNG files: TETRA
searching, locked, a channel number being typed, the best signal search,
SDS, a call, a followed call and an encrypted call; FM idle, receiving,
on a repeater and transmitting; DMR listening, idle, calls and the recent
calls; the menus.
With `-c` it also draws memory mode for each channel of a list and uses
its talkgroup names; `-t` sets the group and talker of the example calls:

```bash
scripts/c62/ui_render.sh -c scripts/c62/channels/ttc_tetra.h -n 302-2013 \
    -t 101011-100112 out
```

It needs a C compiler and zlib, nothing from the radio. Radio state and
TETRA status are example values, set in `tests/platform/ui_render/ui_render.c`.

## 8. Remote control (test builds)

Build with `-DC62_REMOTE=ON` to drive the radio from a computer over the
same cable. The cable's host TX line reaches the radio on GPIOA_15, which is
both UART2 RXD and the PTT button: the firmware switches the pad to UART RX,
so **PTT does nothing in these builds**. Replies travel as control packets
of the baseband dump (magic `A5 5A C3 3D`) between its sample packets, so
the dump keeps working.

Remote control needs the baseband dump, which shares the console UART
with the TETRA receive log: build with `-DC62_REMOTE=ON
-DC62_BASEBAND_DUMP=ON -DC62_TETRA_LOG=OFF`.

```bash
python3 Super62/scripts/c62_remote.py -p /dev/ttyUSB0 ping "m t" "f 438275000" s
python3 Super62/scripts/c62_remote.py -p /dev/ttyUSB0 --watch 1000
```

| Command | Effect |
|---|---|
| `ping` | Replies `pong` |
| `s` | Status: mode, frequency, RSSI and, in T mode, the TETRA figures below |
| `dm` | TETRA direct mode status |
| `a <ms>` | Send the status every `<ms>` (0: off) |
| `f <hz>` / `m fm\|m17\|t` | Set the frequency / mode |
| `k <key> [l]` | Press a key (`l`: long press): `0`-`9 star hash enter esc up down left right moni f1` |
| `v <0-15>` | Volume |
| `p` / `p <name> <value>` | List / set the demodulator loop constants (`tetraDemodParams`) |
| `r [0\|1]` | Restart the TETRA receiver, starting the equalizer from the measured taps (1) or not (0) |
| `d 0\|1` | Stop / resume recording baseband samples |
| `afc [0\|1]` | Read / set the TETRA frequency correction (the menu setting, saved like it); the reply also gives the stored correction |
| `fo [hz]` | Read / set a fine RX tuning offset, added to the channel frequency |
| `rr <reg>` / `rw <reg> <value>` | Read / write a BK4819 register (the driver may overwrite it at the next mode or frequency change) |

In every mode the status starts with the uptime `t` (ms), mode `m`,
frequency `f`, `rssi`, `sv`, the number of settings saves since boot,
and `fo`, the fine receive offset applied (by the frequency correction or
`fo`).

Status fields in T mode: `e` phase error (% of pi/4), `cfo` carrier offset
(Hz), `clk` sample clock offset (ppm), `lk`/`sync` libtetra lock, `crc`
downlink blocks that passed the CRC, `ral` slot grid re-alignments, `rq`/`sl`
demodulator re-acquisitions / timing jumps, `rs`/`ov` resyncs / overruns,
`fr`/`bad` speech frames decoded / failing the CRC, `ots` traffic slots
ignored because speech follows another timeslot, `seed`, the centre
equalizer taps (x1000), and `spk`: speech frames played on the speaker,
then the times the speaker path was refused, the output stream did not
start, a burst ended for lack of an output buffer, the playback bursts
begun and the output streams started.

`scripts/c62_remote.py` also works as a Python module (`Remote`) for test
loops. For offline work, `tests/platform/c62_tetra_host.c` runs the same
demodulator and libtetra on a capture or on `scripts/c62_tetra_sim.py`
output.

## 9. Test the receiver on an SDR recording

Before a radio is at hand, a recording of the real network from an SDR
(an Airspy, say) shows how the C62's receiver would do there: whether it
locks, how well it decodes, which calls it would follow. It runs the same
demodulator, libtetra and call follower on a computer, behind an
approximation of the C62's receive filters.

1. **Record.** Stop any program using the SDR first (a trunking decoder
   holds it). With the Airspy tools (`brew install airspy`, or
   `sudo apt install airspy`), tune about 200 kHz beside the carrier, so
   the SDR's centre spike stays out of it, and record 16-bit I/Q for a
   minute or two while calls are going on:

   ```bash
   airspy_rx -f 423.0 -a 3000000 -t 2 -g 18 -r ttc.raw -n 360000000
   ```

   `-f` is the centre in MHz, `-a` the sample rate (an Airspy Mini has 3
   and 6 MHz, `airspy_info` lists them), `-t 2` 16-bit I/Q, `-g` the
   gain (raise it until the strongest carrier peaks around -10 dBFS),
   `-n` the number of samples (120 s at 3 MHz; 1.4 GB).
   The cell's other carriers in the same 2.5 MHz can be cut out of the
   same file later.

2. **Cut out the carrier** and turn it into what the C62 would hear
   (Python with numpy and scipy):

   ```bash
   python3 Super62/scripts/c62_airspy_iq.py ttc.raw ttc_250k.wav \
       --rate 3000000 --centre 423.0 --carrier 423.4875
   python3 Super62/scripts/c62_tetra_sim.py ttc_250k.wav ttc_c62.s16
   ```

   `c62_airspy_iq.py` reads the rate itself from a WAV recording.
   `c62_tetra_sim.py --esn0 15` adds noise, to try a weaker signal.

3. **Run the receiver.** Build the two tools as their files say
   (`tests/platform/c62_tetra_host.c`, `tests/platform/tetra_trace.c`),
   then:

   ```bash
   ./c62_tetra_host -e ttc_c62.s16    # decoding figures
   ./tetra_trace -n ttc_c62.wav       # cell, calls, call following
   ```

   `tetra_trace` reads a WAV: wrap the `.s16` file as 48 kHz mono 16-bit.
   `-e` and `-n` start the equalizer from scratch: the C62's measured
   taps fit the radio's filters, not the approximation, and make such
   recordings undecodable.

Or do all of it at once: `scripts/c62_decode_capture.py` measures every
TETRA carrier of a channel list inside the recording, and decodes each one
strong enough into a folder: the figures, the call trace, the clear speech
of each timeslot as 8 kHz WAV files, and a summary table.

```bash
python3 Super62/scripts/c62_decode_capture.py ttc.raw decoded \
    --rate 3000000 --centre 423.0 \
    --channels Super62/scripts/c62/channels/ttc_tetra.h
```

`c62_tetra_sim.py --esn0` adds noise to find where decoding fails. On
the TTC recording of 2026-11-19 (Malvern's main carrier), matched to
sp5wwp's measurement of a C62 at -92 dBm (2 to 4% bad speech frames):

| About, on a C62 | Decoding |
|---|---|
| -88 dBm or more | as without noise |
| -90 dBm | fine: under 1% bad speech frames, a few short messages lost |
| -92 dBm | a third of the calls and short messages lost, 3% bad frames |
| -93 dBm | half the calls lost, 11% bad frames |
| -94 dBm or less | lock lost |

These are estimates within a couple of dB: the C62's own receiver was
only simulated.

On a clean synthetic cell this gives about 100 blocks per second passing
the CRC, 8 to 9% phase error, and every speech frame good. A real network
will do worse: compare carriers and places rather than against that.

### Replaying a network

`scripts/c62_replay.py` runs the radio's own TETRA mode
(`OpMode_TETRA.cpp`, with call following, priorities, the talkgroup filter
and cell tracking) on every carrier of a recording at once, with real
retunes: tuned to another carrier, even for a 5 ms measurement, the radio
hears that carrier from that moment. Carriers get a level in C62 dBm (from
how far they stand above the noise) and can be faded to make the radio
move:

```bash
python3 Super62/scripts/c62_replay.py ttc.raw work --rate 3000000 \
    --centre 423.0 --channels Super62/scripts/c62/channels/ttc_tetra.h \
    --start 423.4875 --fade 423.4875:20:80:-30
```

It prints the radio's receive log, then the time spent on each carrier,
the lock and the speech heard there. `--fade MHz:t0:t1:dB` weakens a
carrier from t0 to t1 seconds, `--level MHz:dBm` sets one. The frequency
correction is off in the replay, and the speaker is not modelled.

On the TTC recording of 2026-11-19 (Malvern, LA 30, and Finch, LA 28):

| Scenario | Result |
|---|---|
| Standing still | stays on Malvern 1 for 120 s, 99% locked, every speech frame heard |
| Malvern fading 30 dB over a minute | moves to Finch 1 at -95 dBm, still locked, then follows Finch's calls to Finch 3 |
| Malvern gone within a second | on Finch 1 1.5 s later |

## 10. FM mode

FM is the analog mode, for repeaters, simplex, GMRS and so on.
The main screen shows, from the top:

- in a zone, the zone and the channel's place in it, in cyan;
- line 1, small: the channel width (12.5k or 25k), the tones (`TSQ 88.5`
  when both ways use the same tone, else `T` and `R` with each), the
  repeater shift in yellow (`+5.0M`, `-600k`), and the transmit power, or
  `RX only`;
- the channel name with its number small before it in memory mode, or the
  frequency in VFO mode, large: white when idle, **green** while the
  squelch is open, **red** while transmitting;
- below it the frequency, or in VFO mode the transmit frequency of a split
  channel or the tuning step; `Receiving S7` while a signal opens the
  squelch, `Transmitting` or the transmit frequency while transmitting;
- then `Simplex`, `TX 451.000` or `RX only`. The digital modes show what
  they send here: DMR `TS1  TG 9  ID 1234567`, NXDN `RAN 1  TG 1  ID 1`,
  P25 the talkgroup and ID, dPMR `CC 48  TG 000000*`, TETRA the network, colour code and cell load.
  A padlock by the mode on the top bar marks a channel with a privacy key.
  NXDN and dPMR keys are only for receiving: transmitting on such a channel
  shows `TX NOT SCRAMBLED`;
- the meter: **SIG** (signal in S units, with a
  yellow tick where the squelch opens) and **SQL** (squelch level), or
  **MIC** (microphone level) while transmitting.

**Menu** > **Settings** > **FM**: select a line, press **green**, then
**Up** / **Down** change it; **green** again or **red** to finish.

| Setting | Values |
|---|---|
| Squelch | Off, or the signal level that opens it, -123 to -61 dBm (the side key with **Up** / **Down** too) |
| Width | 12.5 kHz (narrow, most repeaters today), 25 kHz, or AM: the BK4819's AM demodulator, for the air band (118–137 MHz) and AM on the ham bands, receive only, no tones; the status bar says AM. Side+4 goes through the three. See AM and the air band below |
| Power | 1, 2.5 or 5 W. New channels and the VFO start at 5 W |
| Tone mode | None, Encode (send the tone), Decode (open only on the tone), Both |
| TX tone | The tone sent: Off, a CTCSS tone, 67.0 to 254.1 Hz, or a DCS code, D023N to D754N, then the inverted D023I to D754I. **Green** opens the list of them (below) |
| RX tone | The tone the squelch waits for, from the same list. A DCS code opens it whether it arrives normal or inverted |
| Tone scan | **Green** listens on the channel's frequency for the tone or code a station sends (Tone scan, below) |
| # in TX | What **#** sends while transmitting: DTMF # (at first) or 1750 Hz, for repeaters opened by a 1750 Hz tone burst. Saved |

**Menu** > **Settings** > **Radio** holds what applies to every mode that
transmits, and scan; **Settings** > **Repeater** the offset and its
direction:

| Setting | Values |
|---|---|
| Callsign | Your callsign, up to 9 characters, typed on the keypad as a text message. M17, D-STAR and YSF send it; empty sends `N0CALL` in D-STAR and YSF. Saved |
| D-STAR repeater | The repeater your D-STAR calls go through, as `VE3YYZ B`: its callsign, a space and its module letter (section 14). Empty: direct. A channel with its own `RPT(...)` uses that instead. Saved |
| D-STAR to | Who your D-STAR calls are for: a callsign, or a repeater command, such as `E` (echo), `U` (unlink) or `REF001CL` (link to reflector 1, module C), 8 characters at most. Empty: `CQCQCQ`, everyone. Saved |
| Speaker boost | 1 (at first), 2 or 3: louder at the speaker when full volume is not enough. 2 raises the codec's speaker gain 6 dB, 3 also doubles the audio (about +12 dB; loud parts clip). Every mode but broadcast FM, which goes to the speaker without the codec. Saved |
| P1 short, P1 long | What **P1** does pressed and held: any key action (Settings menu above). **TG hold**: in T mode, hold the talkgroup of the call heard or the last one, as long **#**, and again to release; the torch in the other modes. At first: torch, nothing. Saved |
| Talk permit | A tone in the radio's own speaker when you press PTT, telling you to talk, as on Motorola radios: Off (at first), Beep, Double, Motorola (Motorola's trunking talk permit: four 910 Hz bursts, getting longer), Triple (three short 1000 Hz beeps), Melody (four quick notes, G C G E) or Chime. Not transmitted; the transmitter keys up just after it, 0.1 to 0.2 s later. Saved |
| Roger beep | Tones sent when you let go of PTT, so others know you have finished: Off (at first), Classic (two rising tones), Single, Double, Chirp (three quick rising tones), Bloop (falling), Morse K (dah dit dah, "over"), Sweep (a rising whistle) or Moto MDC (the "brrrp" of a Motorola data burst). Saved |
| VOX | Transmit while you talk, without PTT: Off (at first), or 1 (needs a loud voice) to 10 (most sensitive). Saved. See VOX below |
| VOX delay | How long VOX keeps transmitting after you stop talking: 0.5, 1 (at first), 1.5, 2 or 3 s. Saved |
| Scrambler | FM voice scrambler: Off (at first) or code 1 to 10 (a list). Scrambles what you transmit and descrambles what you receive, in FM only (not AM, not in the other modes). Both radios need the same code. Saved. See Scrambler and voice squelch below. On Sound |
| Voice squelch | Off (at first) or On: in FM, a signal that opens the squelch is heard only while it sounds like speech. Saved. On Sound |
| Scan resume | What scan does after stopping on a signal: Carrier 2s (at first), 3s, 5s or 10s (goes on once the signal has been gone that long; if it comes back, the wait starts again), Time (goes on after 5 s, signal or not) or Stop (the scan ends there). Saved |
| Scan | This mode (at first) or All modes: a memory scan goes through the FM, M17, DMR and NXDN channels. In a zone the scan always goes through all the zone's channels, any mode but TETRA and trunked ones, and says the zone and how many at the start (`Scan Home: 4 ch`) |
| Scan from / Scan to | Range scan: the VFO scan goes between these two frequencies instead of the whole band (Band start / Band end at first). The screen that long **0** opens sets the same two. See Range scan below. Saved |
| Scan step | The step of the VFO scan: VFO step (at first, the step you tune with) or 1 to 100 kHz (3.125 kHz, the NXDN raster, and 8.33 kHz, the air band's, included). Saved |
| Dual-Watch | Off (at first) or On: in FM, listen to a second frequency (Watch freq) as well as the one in use. See Dual-Watch below. Saved |
| Watch freq | The frequency Dual-Watch looks at (Not set at first). Saved |
| M17 / TETRA / DMR / NXDN / P25 / D-STAR / YSF / dPMR mode | On (at first) or Off: a mode turned off is passed over by a long **5**, by scan with All modes and by the saved calls' * and #; turned off while in use, the radio moves to the next mode on. FM is always on |

**Green** on TX tone or RX tone first asks which kind: Off, CTCSS, DCS
(normal) or DCS inv (inverted). The kind in use shows its tone on the
right in amber, the others how many tones or codes they have. Picking Off
turns that direction's tone off at once; the others open a list of just
that kind's tones or codes, where the one in use says `in use`. Picking a
tone turns it on, so Tone mode follows.

| Key | On the kinds | In a list |
|---|---|---|
| **Up** / **Down** | One up or down | One up or down, round from the last to the first |
| Numbers | **1**, **2**, **3**: straight to the CTCSS, DCS or DCS inv list | Go to the first tone or code starting with the numbers: `8` `8` for 88.5, `1` `0` `3` for 103.5, `0` `2` `3` for D023. Forgotten after 2 s |
| **\*** / **#** | | The list of the kind before / after (CTCSS, DCS, DCS inv) |
| **Green** | Open the kind's list (Off: use it) | Use the one selected |
| **Red** | Back, without changing it | Back to the kinds |

Width, power and tones belong to the channel in use: in VFO mode they
stay with the VFO, on a memory channel they last until you leave it (the
channel list is read only). Squelch is a radio setting, saved.

FM channels with their settings come from the channel list, with
`FM_CHANNEL` (section 6):

```c
FM_CHANNEL("2m Calling", 146520000, 146520000, 25000, 0, 0)
FM_CHANNEL("70cm Rptr", 443150000, 448150000, 12500, 1035, 1035)
FM_CHANNEL("Marine 16", 156800000, 0, 25000, 0, 0)
FM_CHANNEL("YYZ Tower", 118700000, 0, AM, 0, 0)
```

with the name, the receive and the transmit frequency in Hz (a repeater's
input; 0 for receive only), the width in Hz, 12500 or 25000, or `AM`
for AM receive (air band; receive only, no tones), and the
receive and transmit tones: CTCSS in tenths of Hz (885 for 88.5 Hz), a
DCS code as `D023N` (normal) or `D023I` (inverted), or 0 for none. `chlist.py` checks the tones against the standard list and
`--show` prints the result. `CPS_CHANNEL(..., OPMODE_FM)` channels stay
receive only, 25 kHz, without tones.

### Editing the channel list on the radio (Programming)

The channel list you flashed can be changed on the radio itself.
**Menu** > **Programming** opens Channels, Zones and Contacts; **red** in
any of them goes back to Programming.

**Programming** > **Channels** lists the modes with their number of
channels (`DMR (3)`); **green** on one lists that mode's channels, with
their place in the list. **Green** on a channel offers Edit, Add (a
channel of the same mode after it), Delete (**green** twice) and Move up /
down (past the previous or next channel of the same mode). The form has
the channel's name, mode, RX and TX frequency, its mode's codes (colour
code, NXDN rate, NAC, talkgroup, the ID a dPMR channel calls), key, RX only (TX inhibit on an M17 channel, which transmits unless it is on) and Zones. On a number row, type
the digits straight away (`44600625` is 446.00625 MHz); **green** still
works. Zones opens a list of all zones with a tick box each: **green**
puts the channel in or takes it out, and a channel can be in several
zones.

**Programming** > **Zones** lists the zones with their number of channels,
then New zone. **Green** on a zone offers Rename, Channels (**green**
twice takes one out), Add channels and Delete (**green** twice; its
channels stay, in no zone).

**Programming** > **Contacts** lists the kinds of names: DMR, TETRA GSSI
(talkgroups), TETRA ISSI (radios), NXDN and P25. **Green** on a kind lists
its names, then New contact. **Green** on a contact opens its form: Name, ID
(type the digits straight away, 1 to 16777215), Type for a TETRA one
(**green** changes it between GSSI and ISSI) and Delete (**green** twice).
New contact adds one named New with the lowest free ID. NXDN and P25 names
can be renamed but not added, deleted or given another ID. A new TETRA
talkgroup is in no talkgroup filter; one already listed keeps its filters,
alarm and priority. The radio holds up to 1024 DMR, NXDN and P25 contacts,
768 TETRA ones, and 31 characters per typed name. In a list file, TETRA
names are talkgroups unless they are marked as radios:
`TETRA_ID(5398, "Dispatch", TF_ISSI)`.

All three end with Save list, Discard edits and Restore flashed list
(**green** twice). Save writes the edited list to flash and restarts the
radio (about 2 s); **red** with edits not saved asks first. The edited list
is kept apart from the flashed one, in two copies written in turn, so a
save cut short by a power loss leaves the one before. Flashing a different
`channels.bin` makes the radio use that one again and drops the edits
(the same file again keeps them); Restore flashed list drops them too.
TETRA talkgroup filters and ranges, and the NXDN and P25 talkgroup
filters, are kept as they are and cannot be edited on the radio. Width and tones
changed on Settings > FM are folded into the list at the next save.

### Tone scan

Finds the CTCSS tone or DCS code a station sends on the FM frequency you are
on, for a repeater or a group whose tone you do not know. Open it from
Settings > FM > Tone scan, or give it to P1, P2 or red (Settings > Custom
Keys, `Tone scan`). From a key during a channel scan, the scan ends on the
channel it is on.

- It listens on the carrier squelch, whatever RX tone the channel has, with
  the speaker off: `Waiting for a signal`, then `Listening` with a bar while
  a station transmits. With Squelch off it waits for a signal above -110 dBm.
- The result comes once several readings agree, about a second or two into
  a transmission: `100.0 Hz` (CTCSS) or `D023N` (DCS). A steady tone in no list is
  shown as measured (`105.3 Hz`, not a standard tone) and cannot be set.
  `No tone` after 8 s of signal: the station sends none. Nothing heard for a
  minute: `No signal`. The radio receives normally again as soon as
  the result shows.
- **Digits** type another frequency (`4` `6` `2` `7` is 462.7 MHz; **green**
  listens there, **red** cancels), and **Up** / **Down** go one step. That
  tunes the VFO, also when the tone scan was opened on a memory channel; in
  a zone the channel stays.
- **Green** on a result asks what to set: TX and RX, TX only or RX only, on
  the channel in use, as the tone picker does. With no result, green listens
  again. **Red** goes back without changing anything; PTT stops the scan,
  and then transmits.
- A DCS code sent inverted is, bit for bit, another code sent normal: `D047I`
  and `D023N` are the same signal. The scan always gives the normal one, with
  the other name under it.
- FM only, not AM, and with Dual-Watch on side A.

### Tools

**Menu** > **Tools** has the searches and measurements in one place, without
their keys:

| Item | What it does |
|---|---|
| FM / DMR / NXDN / P25 fast copy | Reads a radio keyed next to this one, in that mode (Fast copy, below) |
| FM tone scan | The tone or code on the channel (Tone scan, above) |
| Scan | The `Scan` screen (Range scan, below): a range, everything, or the saved channels, in the mode you pick. From a memory channel too |
| Spectrum | The spectrum view around the frequency |
| TETRA finder | Looks for cells and networks |
| TETRA test | What the TETRA receiver knows |

A tool of another mode changes to that mode's VFO first. In a zone, which
keeps to its channels, the ones that need the VFO say so instead.

### Fast copy

Hold **\*** in FM (VFO or memory mode) to copy another radio's channel
without a computer, as on the Quansheng UV-K5. A screen asks where to look
first, on what you chose last: **green** starts at once. Then key the other
radio right next to the C62. The screen says `listening`, then shows the frequency it
measured, rounded to the nearest channel (2.5 or 6.25 kHz steps), then
spends up to 3 s reading its CTCSS tone or DCS code. **Green** puts the
frequency and tone into the VFO (both ways, tone mode Both, or no tone),
**red** stops. From memory mode the copy goes to the VFO, and the radio
switches to VFO mode.

Where to look: `Read anywhere` (in FM and N at first) takes any frequency
the counter reads; `Read in range` only one between From and To, so another
transmitter close by does not get in the way. In D and P mode, where the
radio searches (below), the rows are `Search range` (at first the band you
are on) and `Search all`: 18 to 600 MHz without broadcast FM, the band you
are on first, then the other of the radio's two bands, then the rest. Each
shows about how long one round takes. From and To are typed as in Range
scan below, and kept until the radio is turned off.

The same long **\*** works in D, N and P mode. The radio listens in FM
while it measures the frequency, then tunes there in the mode and reads
what the other radio sends: the colour code (`CC 1`), RAN (`RAN 5`) or NAC
(`NAC 293`), then the talkgroup (`TG 3020`, or `to` and a radio ID for a
private call) and the talking radio's ID. The code comes at once; the
talkgroup and ID need the other radio to be talking, not just keyed.
**Green** keeps what was read and puts the frequency into that mode's
VFO:

- D: the colour code as the one shown and the one sent, and the talkgroup
  as the one called (not for a private call).
- N: the RAN as the one shown and the one sent, and the talkgroup as the
  one called.
- P: the frequency only; the NAC and talkgroup are shown.

**Red** goes back to the channel you were on. Calls hidden by your
filters (colour code, RAN, encrypted) are read too. A DMR radio on a
repeater's input carries no timeslot, so the slot is not read.

The frequency counter needs a steady carrier. NXDN and P25 Phase 1 are
steady; DMR sends bursts with gaps, which the counter reads wrong. So in D
mode the radio searches the band for the other radio's signal instead,
from the frequency it is on outwards (both ways), then narrows it down:
the screen shows the frequency being searched, and at the bottom how much
of the band is done and the strongest signal heard so far. It first reads the
frequencies of your channel list (DMR channels first) and the last one it
found, about a second, and takes one only if the signal there is strong
(-55 dBm or more, a radio right next to it). Keep the other radio keyed
until it is found: under a second when it is on the frequency you were on
or on a channel of your list, a few seconds when it is close, about 10 s
for the whole 400 to 480 MHz band and a minute for all frequencies
(calculated, not timed on the radio). While reading, the bottom line shows the signal, and whether
DMR is decoding (`direct TS1`, `repeater`) or not (`no sync`). If nothing
decodes in 0.7 s, the radio tries the channels next to the frequency found
in turn (the nearest 12.5 and 6.25 kHz channels, then 2.5 and 5 kHz either
side), shown as `(2/5)`, and stays on the first one that decodes. In P mode the radio first
reads the frequency as in N mode, which works for Phase 1; if that finds
nothing in 3 s (a Phase 2 radio, which also sends bursts) it searches as
in D mode.

It only hears a radio a metre or so away: the receiver's front end is off
while it measures. It reads the frequency the other radio transmits on, so
for a repeater it gives the input; set the receive frequency afterwards. A
DCS code may come out as its equivalent (D023I is the same signal as
D047N, and so on), which works the same.

### AM and the air band

Tune the VFO into the air band, 118 to 137 MHz, and it goes to AM; tune out
of it and it goes back to FM. If you pick FM there, it stays while you tune
within the band. Anywhere else (the UHF air band, ham bands) choose AM
yourself: Settings > FM > Width, or side+4. The status bar shows `AM`. AM
only receives: PTT shows `NO TX`. The squelch works as in FM. AM is kept
when the radio is off, and in channels you save.

For the 8.33 kHz channels in Europe set the step to 8.33 kHz (Settings >
General > Step, or Settings > Scan > Scan step for the scan). It follows the
exact raster: 118.000, 118.00833, 118.01667, 118.025. The radio shows the
real frequency, not the channel name pilots use (118.005 is 118.000 at 8.33
kHz, 118.010 is 118.00833, 118.015 is 118.01667). To scan the air band, set
Scan from 118 and Scan to 136.9917. Its receive filter in AM is the 25 kHz
one, so a strong station on the next 8.33 kHz channel can be heard too.

Dual-Watch's Watch freq is heard in AM when it is in the air band.

### Scan

Hold **0** to scan, in any mode but T. In memory mode it goes through the memory
channels, the list's FM channels and the saved ones (TETRA channels, and
NXDN channels marked `CC` or `TRUNK`, are skipped); in VFO mode, in
any mode that scans, a screen asks for the range first (Range scan below).
In VFO mode **0** must be the first key you press.

To leave a channel out, press **#** when a memory scan stops on it: the scan
goes on and passes over it from then on, after turning the radio off too.
The key action `Skip in scan` (Settings > Custom Keys) does the same on any
memory channel, and pressed again puts it back. Settings > Scan > Skipped
channels shows how many there are (48 at most); **green** there clears them
all.

A memory scan first only looks at the signal strength, at well over 100
channels a second (DMR channels about 20, as a DMR radio sends in bursts), so the
channel shown skips some. Where there is a signal it receives the channel,
and stops if the squelch opens: set the squelch above Off first, or it
stops on the first channel. While the broadcast FM radio plays it tries
about 10 channels a second instead. On a
channel with a receive tone it waits up to 0.6 s for the tone and goes on
if it does not come, so other users of the frequency do not stop it. Then
it goes on as **Settings** > **Radio** > Scan resume says. With Scan set
to All modes, a memory scan in FM, M17, D or N mode goes through the
channels of all four; on a digital channel it waits for a call to be
decoded.

In a zone the scan goes through all the zone's channels, whatever Scan is
set to: FM, M17, DMR, NXDN, P25, D-STAR, YSF and dPMR. The radio changes to
the mode of a channel with a signal by itself, and stops there on a call;
with nothing on, the channel shown changes to another mode about once a
second. Passed over are the channels skipped, those of a mode turned off,
and TETRA channels and the NXDN and P25 channels marked `CC` or `TRUNK`:
their carrier is always on, and the radio follows those systems by itself
(hold **0** on one to look for the strongest site). Where several modes
share one frequency, each is tried for about a second in turn, so a short
call in the last of them can be missed.

The line under the name or frequency shows `Scan up` or `Scan down` (with
the channel number in memory mode), `Receiving` on a signal, and `Paused`
while it waits to go on. **Up** / **Down** turn it that way and move on
at once, PTT talks on the channel it stopped on and ends the scan,
**green** while it waits on a signal ends it there, and any other key ends
it back on the channel where it started.

### Range scan

Hold **0** in VFO mode, or **Menu** > **Tools** > `Scan` from anywhere, for
the `Scan` screen. It is on what you chose last, so **green** starts the same scan again. The rows:

- `Scan range`: scan from From to To, round from one end to the other. At
  the right, about how long one round takes.
- `From` and `To`: type the frequency in MHz, three digits before the
  point: `4` `4` `6` is 446 MHz, `4` `4` `6` `0` `0` `6` `2` `5` is
  446.00625. **Green** takes it and goes on to the next row, **Up** or
  **Down** deletes a digit, **red** cancels. Typing on the first row starts
  with From. `0` is the band's edge.
- `Step`: **green**, then **Up** / **Down**: VFO step or 1 to 100 kHz.
- `Scan all`: 18 to 600 MHz, without broadcast FM (87.5 to 108 MHz).
- `Scan channels`, or `Scan zone` from a zone: the saved channels, as a long
  **0** in memory mode. A zone keeps to its channels: there the range and
  `Scan all` are refused.
- `Mode`: **green**, then **Up** / **Down**: the mode the range is scanned in.
- `On signal`: Carrier 2s, 3s, 5s or 10s (goes on that long after the signal
  ends), Time (after 5 s) or Stop. The same setting as Settings > Scan >
  Resume. Pick a longer one if the other station's answer gets missed.
- `Found`: the last 16 frequencies the VFO scan stopped on, newest first,
  each with its mode, the last call there (or how often the scan stopped)
  and how long ago. **Green** tunes the one selected in its mode, **red**
  goes back. The list is empty again after the radio is turned off.

A line in amber says why a range cannot be scanned: `Only 18 to 600 MHz`,
`To is below From`, `Less than one step`. The range can go over several
bands. If the frequency in use is outside it, the scan starts at From.
While it scans, the range is shown under `Scan up`, with a bar for where it
is.

The scan reads the signal strength of all the channels within 12.5 kHz at
once, and looks closer only where there is something, to stop on the right
one and not beside a strong station. Something wider than a channel, such
as television, is passed over. At 12.5 kHz steps that is about 1000 channels
a second: 137 to 174 MHz in 3 s, 400 to 480 MHz in 7 s, everything in about
45 s (calculated, not timed on the radio). In D mode it waits at each place
for a DMR radio's bursts, about 50 channels a second. While the broadcast
FM radio plays it is about 10 a second.

From, To and Step are **Settings** > **Radio** > Scan from, Scan to and
Scan step, and stay after the radio is turned off; `Scan all` is forgotten
then. In the settings, **green** on the row, then
- type it in full, without the point: `4` `6` `2` `5` `5` `0` `0` is
  462.5500 MHz, and `1` `4` `6` `5` `2` `0` `0` is 146.5200 (always seven
  digits). **0** alone clears it;
- or **Up** / **Down**: from Not set it takes the frequency in use, then
  moves one VFO step at a time.

Only one end set: from it to the end of its band (18 to 137, 137 to 174,
174 to 400, 400 to 480 or 480 to 600 MHz), or from the band's start to it.

### Dual-Watch

With **Settings** > **Radio** > Dual-Watch on and a Watch freq set, the
radio in FM listens to the channel or frequency in use and, every 2 s, takes
a quarter of a second to look at the Watch freq. If its squelch opens there,
the radio stays on it: you hear it, the line under the name shows
`Watch 462.5625` in green, and PTT answers on that frequency (no tone). Once
it has been quiet there for 2 s the radio goes back. `DW` shows in amber at
the top while Dual-Watch is on.

- It does not look while something is heard on the channel in use, nor
  while scanning, transmitting, in a menu or in a digital mode.
- The Watch freq is listened to with no tone squelch, at the squelch level
  in use.
- Each look mutes the channel in use for about a quarter of a second.
- The screen shows both: A (the channel or VFO) on top, B (the Watch freq)
  below. The side that transmits has a coloured box around it, the other is
  grey; the side receiving turns green. Short `*` transmits on A, short `#` on B (or the DW A/B key). With
  B picked in VFO mode, tuning and typed frequencies change B.
- Turned on with no Watch freq, B starts as A's frequency.

### VOX

With **Settings** > **Radio** > VOX on, the radio transmits when you talk
into it and stops after the VOX delay without speech. `VOX` shows in amber
at the top left of the FM screen, which turns red while it transmits.

- It does not key up while a signal is being received, nor in the 0.8 s
  after, so the speaker cannot set it off.
- Only on the main screens, as with PTT, and not on receive only channels.
- No talk permit tone (it would delay the start of what you say); the roger
  beep still plays.
- A VOX transmission stops after 3 minutes; it then waits for quiet before
  keying again.
- The microphone is sampled all the time while VOX is on, which uses a
  little more battery.

The first syllable is partly lost while it keys up, as on any VOX. The
levels are a first guess: if 5 keys up on background noise, or does not key
up on your voice, try a lower or higher one. The MIC bar shows the
microphone level while transmitting.

Transmitting needs a licence for the band and frequency you use.

### Scrambler and voice squelch

Two FM settings under **Settings** > **Radio** > **Sound**, both off at
first. Neither does anything in AM or in the other modes.

**Scrambler** turns on the BK4819's voice inverter: the audio spectrum is
mirrored around one of 10 frequencies (code 1: 2560 Hz, to code 10: 3446
Hz), in the microphone audio you transmit and in the audio you receive, so
the call is unintelligible to a radio without it. Pick the same code on both
radios. It is **not secure**: a radio with the same kind of inverter hears
the call at once, and the code is only one of 10. A call to a radio without
it sounds like a distorted whistle. Transmitting a scrambled call is subject
to your licence: many amateur bands do not allow obscuring the meaning of a
transmission, and using it is your responsibility, as is transmitting
itself. The roger beep and DTMF tones are sent while it is on and are
scrambled too.

**Voice squelch** (VSC, as on some Icom receivers) adds to the normal
squelch: when the signal is strong enough to open it, the audio is still
silent unless it sounds like speech, so carriers, data bursts, steady tones
and noise are not heard. It judges 20 ms blocks of the received audio: a few
of the last 160 ms must have a level, the level must move quickly from block
to block (syllables, pauses), and the zero crossing rate must be that of a
voice. The speaker stays on 0.4 s after speech, so words are not cut, and
the first 0.1 to 0.2 s of a call is lost while it decides. The thresholds
are a first guess made with synthetic audio: a very quiet voice may not open
it, and Off always gives back the normal squelch. The red/green LED and the
signal bar still follow the normal squelch.

### Instant replay and call history

The radio keeps the last 30 s of what it received, in every mode,
split into transmissions where there was a pause of 0.7 s or more; the
last 8 are kept, the oldest cut as the 30 s fill up. Bits under 0.25 s
(a squelch tail) are not kept.

**P2** on the main screen (or the FM radio) plays the last transmission;
**P2** again while it plays goes to the one before; holding **P2** stops.
An amber bar at the top says which one of how many (`Replay 2/3`) and how
far into it. Anything received meanwhile stops the replay and is heard
instead. FM is kept as heard; TETRA, DMR and M17 speech as decoded (DMR
only in builds with DMR voice). The broadcast FM radio is not kept.

**0** on the main screen in FM, M17 and D opens the **call history**: the
transmissions kept, newest first, each with its channel or frequency, and
who talked in DMR (names from the channel list) or M17. It is lost at
power off. T mode has its own calls list (section 5).

| Key | In the list | On a call |
|---|---|---|
| **Up** / **Down** | Scroll | The newer / older call |
| **\*** / **#** | The calls of another mode: FM, DMR, M17 | |
| **Green** | Play it and show it | Play it again |
| **Red** | Back (**0** too) | Back to the list |

**Menu** > **Saved calls** opens the same lists from any mode, and TETRA's
calls list, whose saved calls stay after power off.

### DTMF

While transmitting in FM, hold a key: **0** to **9**, **\*** and **#** send
their DTMF tones for as long as they are held, the microphone off
meanwhile, for repeater control, autopatch, IRLP or EchoLink nodes. The
keys sent show below the channel (`DTMF 123#`). With **Settings** > **FM** >
# in TX set to 1750 Hz, **#** sends the 1750 Hz tone burst instead, as it
did before.

### FM radio

**Menu** > **FM radio** plays broadcast FM, 87.5 to 108 MHz, on the C62's
second receiver chip (a BK1080, as in the UV-K5), on the station last
listened to. In FM mode only.

| Key | Does |
|---|---|
| **Up** / **Down** | 100 kHz up or down |
| Hold **Up** / **Down** | Seek the next station |
| Numbers | Type a frequency: `9` `8` `1` for 98.1, `1` `0` `1` `5` for 101.5; **green** takes fewer as whole MHz (`8` `8` green: 88.0) |
| Hold **1** to **9** | Save the station on that number; its number then shows at the top left |
| **\*** / **#** | The previous / next saved station |
| **Red** | Back (it stops playing) |

The FM channel keeps being received behind it: when someone talks there,
the radio goes quiet, the channel is heard (`RX` and its name in green),
and the radio comes back after. PTT transmits on the channel, as on the
main screen. Station and saved stations are kept with the settings.

The radio's audio reaches the speaker through the same path as the
channel's, with the transceiver's own audio off. If the first test gives
silence, that path is the first thing to look at (FIRST_FLASH.md).

### Spectrum view

Side key + **0** in FM shows the signal strength across a band, as the
UV-K5 spectrum mod does: 80 bars, several sweeps a second,
starting 1 MHz wide around the frequency in use. Bars above the squelch
level are green, the strongest is white, and the dotted line marks the
middle. Under the bars, a waterfall keeps the last 14 sweeps, the newest
on top, the signal as a colour from blue (weak) through green and yellow
to red (strong): a radio keyed now and then, or short bursts like DMR's,
show up there even when the bars have moved on. Moving or zooming starts
it again. The scale follows the noise: it starts a few dB above the middle
reading of each sweep, so noise stays black and any signal stands out.

| Key | Does |
|---|---|
| **Up** / **Down** | Move a quarter of the width up or down |
| **\*** / **#** | Zoom in / out: 200 kHz to 20 MHz wide (2.5 to 250 kHz between bars) |
| **0** to **9** | Type a frequency to look at, MHz first: `4627` is 462.7 MHz. **Green** goes there (8 digits go at once), **red** clears it |
| **Green** | Tune the VFO to the strongest signal, shown at the bottom |
| **Red** | Back |

Nothing is heard while it is open: the receiver is busy sweeping. Each
bar is the signal on one frequency, read with a 12.5 kHz filter, so at
wide zooms a narrow signal between two bars can be missed. The screen
stays on while the view is open.

Transmitting needs a licence for the band and frequency you use.

## 11. DMR mode

D mode is DMR (ETSI TS 102 361), the digital two-slot system of amateur
repeaters and many business and public service networks.

| | Release firmware | Your own build |
|---|---|---|
| Who calls whom, timeslot, colour code, names | Yes | Yes |
| Voice | Yes (0.4.1 and later) | On by default; `-DC62_DMR_VOICE=OFF` to leave it out |
| Transmit | Yes (0.4.1 and later) | On by default; `-DC62_DMR_TX=OFF` to leave it out |

DMR speech is coded with AMBE+2, which is patented. The releases since
0.4.1 carry its decoder and encoder (mbelib-neo, see
`lib/mbelib-neo/README.OpenRTX`): whether that is allowed where you live
is up to you. To build without it, add `-DC62_DMR_VOICE=OFF`
(section 1).

### Listening

Select D with a long **5** (or the side key + **5**), or put the
frequency in the channel list:

```c
CPS_CHANNEL("DMR Rptr", 443850000, OPMODE_DMR)
```

For a repeater, use its **output** frequency, the one it transmits on.
Talkgroups and radios show by name when the channel list names them:

```c
DMR_ID(3020, "Ontario")
DMR_ID(3021234, "Bob")
```

The main screen:

- **listening**, in grey: no DMR signal yet;
- when a repeater or radio is heard, line 1 shows the last call and how
  long ago (or `Repeater idle` / `Simplex`) and the colour code in green;
  the channel or frequency is large; below it, in VFO mode, each
  timeslot's state (`TS1 call`, `TS2 idle`);
- during a call: the talkgroup (`TG 3020`) or the radio called
  (`To 3027001`) large in blue, the talking radio's ID below it, then the
  timeslot, colour code and `late` if the call was joined after its start,
  and the time talking. `Encrypted` in orange for a call with privacy on,
  `Emergency` in red for an emergency call. A finished call stays 3 s;
- the meter: **SIG** and **DEC**, the decoding quality (green when
  clean, red when the symbols are hard to tell apart).

A call shows as soon as voice is heard and is named within half a second
from the link control in the voice, so calls joined late are named too.

| Key | Does |
|---|---|
| **#** | RX timeslot: both, TS1 only, TS2 only. Only calls that carry a timeslot are filtered (repeaters, dual capacity direct mode); an ordinary simplex call has none and is always heard. The TX timeslot is in Settings > DMR |
| **\*** | Show only the colour code being heard, or any colour code again |
| **0** | The call history (section 10) |

The filters show in yellow in the top left while they hide calls, and are
also in **Menu** > **Settings** > **DMR** as RX timeslot and RX colour
code (any, or 0 to 15). They are saved with the other settings. A radio
talking to another directly (simplex) has no timeslot and always shows.

Trunked systems (Capacity Plus, Connect Plus, Tier III) move calls
between frequencies: only the frequency tuned is received.

### Transmitting

The release and a default build have this. The radio then calls a
talkgroup, radio to radio (simplex, direct mode), not through a
repeater. It has been heard and decoded by a commercial DMR radio.

Set it up in **Menu** > **Settings** > **DMR**:

| Setting | Values |
|---|---|
| TX colour code | 0 to 15, the same as the radios you call (usually 1) |
| Talkgroup | The talkgroup called, typed with the number keys. Until set, `C62_DMR_TX_TG` (1) |
| Radio ID | Your DMR ID, typed with the number keys. Until set, `C62_DMR_TX_SRC` (1): set your own |
| Power | 1, 2.5 or 5 W |
| TX timeslot | TS1 or TS2. Sent only with the build option `C62_DMR_TX_TDMA_DIRECT` (off by default), for radios in dual capacity direct mode. Without it, transmit has no timeslot (ordinary simplex) and every radio on the frequency hears you |

Talk permit, roger beep and VOX are the ones of **Settings** > **Radio**
(section 10).

**Menu** > **Contacts** picks the talkgroup from your channel list
instead of typing it: in D mode it lists the `DMR_ID` names, in N mode
the `NXDN_ID` ones and in P mode the `P25_TG` talkgroups, each with its
number; `>` marks the one transmit calls now. **Green** on one makes it
the talkgroup of that mode's transmit (Settings > DMR, NXDN or P25 >
Talkgroup).

PTT transmits in D mode on the VFO or on a `DMR_CHANNEL` of the channel
list; `CPS_CHANNEL` channels, and a `DMR_CHANNEL` ending in `RX_ONLY`,
are receive only:

```c
DMR_CHANNEL("Simplex", 446100000, "", CC(1))
DMR_CHANNEL("Mall security", 461287500, "", RX_ONLY)
```

`CC(n)` (0 to 15) after the key gives a channel its colour code: going to
the channel sets both the receive and transmit colour code to it. Without
it, Settings > DMR's stay as they are. Firmware before 0.6.0 ignores it.

`RS(1)`, `RS(2)` or `RS(BOTH)` sets the timeslot the channel hears (Settings >
DMR > Slot; Menu > Programming > Channels > RX timeslot on the radio): going
to the channel sets it, and back in VFO mode the VFO's own colour code and
slot return, so a memory channel's colour code no longer filters the VFO.
It matters on a repeater, which keeps two calls on one frequency, one in
each slot. Without it, Settings > DMR's stays as it is.

`TS(1)` or `TS(2)` sets the timeslot the channel transmits in (Settings >
DMR > TX timeslot; Menu > Programming > Channels > TX timeslot on the radio). It
goes out only with the build option `C62_DMR_TX_TDMA_DIRECT`, to radios in
dual capacity direct mode. On ordinary simplex a DMR call carries no
timeslot, so every radio on the frequency hears it whatever their slot,
and the C62 hears theirs (it logs them as `simplex`).

A key as the third field (1 to 10 hex digits) makes the channel's calls
encrypted, and decrypts calls received on it, with Enhanced Privacy (key
ID 1). The radio transmits on any frequency you tune: staying within
your licence is up to you.

### Tier III trunking (receive only, untested on air)

The radio receives all three DMR tiers: Tier I (direct), Tier II
(conventional repeaters) and, on a Tier III trunked system, it follows the
clear voice calls. **The following is new and has only been tested with
hand-built messages, never on a real system.**

On a control channel (the screen says Trunked / Tier III), a group,
broadcast or private voice grant tunes the radio to the granted frequency
and timeslot. It goes back to the control channel when the system clears
the call (P_CLEAR), 3 s after the last voice, after 3 s with nothing there,
when the channel goes to another call, or on the red key (which also stops
that talkgroup being followed while its call goes on). A talkgroup held
limits following to it. The timeslot and colour code filters do not apply
to a followed call: the system chooses both. An encrypted call is left,
unless the control channel's list entry has a key that decrypts it
(Enhanced Privacy RC4, or Basic Privacy).

**The radio never transmits on a trunked system**: not on a channel marked
`CC` or `TRUNK`, not on a control channel it has heard, nor on a frequency
the system granted.

A grant names its channel by a **logical channel number** (LCN). Some
systems send the frequency with it, or announce it, and then there is
nothing to set up. Most send the number alone, so list the system's
channels with their numbers (from whoever runs it, or a public database;
the receive log names each number it has no frequency for):

```c
DMR_CHANNEL("Site 1 CC", 451000000, "", CC)
DMR_CHANNEL("Site 1 ch 5", 451012500, "", LCN(5), TRUNK)
DMR_CHANNEL("Site 1 ch 6", 451025000, "", LCN(6), TRUNK)
```

Give the `CC` line an `LCN` too if calls can be granted to its other
timeslot. With several sites, put each site's `CC` lines first and its
`TRUNK` lines after them: numbers are looked up in the control channel's
own site. The radio does not roam between sites or search for the control
channel: pick the channel yourself. Scan passes over `CC` and `TRUNK`
channels.

Not followed: MOTOTRBO Capacity Plus and Connect Plus and Hytera XPT (they
are not Tier III), data calls, duplex calls, and systems that protect their
control channel (restricted access) or encrypt its blocks.

### Zones

`ZONE("Name")` puts the channels after it in a zone, up to the next
`ZONE`; `ZONE()` ends one, and naming a zone again adds to it. In memory
mode a long press of up or down goes from all channels to each zone in
turn: short presses then stay inside the zone, and the top bar shows its
name and the channel's place in it (`GO 3/12`). The Zones key action (P1 at
first) opens the list of zones to pick one. In a zone on a trunked system
(NXDN or P25 channels marked `CC` or `TRUNK` with following on, or TETRA
with roaming on), short up and down do nothing: the radio picks the site.
A zone keeps to its channels: the VFO, fast copy and the spectrum view, which
would leave it, say so (`Cannot go to VFO in zone`), and red shows no `VFO`
at the bottom. Go to "No zone" first, with long up or down or the zone list.
Firmware before 0.6.0 ignores zones.

```c
ZONE("GO")
NXDN_CHANNEL("GO CN Tower", 160560000, CC)
NXDN_CHANNEL("GO1 Barrie", 160890000, TRUNK)
ZONE("OnQ")
NXDN_CHANNEL("OnQ Site", 422475000)
ZONE()
```

### Privacy keys

Scrambled calls play when the radio has their key. `KEY` lines in the
channel list give it keys for Motorola's DMR Basic Privacy, Hytera's DMR
Basic Privacy, the scrambler of NXDN and dPMR and TETRA air encryption
(TEA1, TEA2, TEA3):

```c
KEY(DMR, BP, 0, 7)                          /* every DMR channel, and the VFO */
KEY(DMR, BP, 0, 12, "Fire Dispatch")        /* only this channel */
KEY(DMR, HBP, 0, 0123456789, "Hytera DMR")  /* Hytera Basic Privacy, 40-bit */
KEY(NXDN, SCRAMBLER, 1, 1234)               /* NXDN key ID 1, every channel */
KEY(NXDN, SCRAMBLER, 1, 777, "GO*")         /* every channel named GO... */
KEY(NXDN, SCRAMBLER, 2, 4321, "GO1 Barrie") /* this one, key ID 2 too */
KEY(DPMR, SCRAMBLER, 0, 1234, "dPMR 1")     /* dPMR sends no key ID: 0 */
KEY(TETRA, TEA1, 0, 00112233445566778899)   /* TETRA TEA1, 80-bit key */
KEY(TETRA, TEA1, 0, short:a1b2c3d4)         /* TEA1 short key, 32 bits */
KEY(DMR, AES256, 2, 0123...def)             /* DMR AES-256, 64 hex */
KEY(P25, AES256, 1, 0123...def, "Home P25") /* P25 AES-256 */
```

The fields are the mode, the scheme, the key ID and the key:

| Scheme | Mode | Key ID | Key |
|---|---|---|---|
| `BP` | `DMR` | `0` (Basic Privacy sends no key ID) | The key index, 1 to 255 |
| `HBP` | `DMR` | `0` (Hytera Basic Privacy sends no key ID) | 10, 32 or 64 hex digits (40, 128 or 256 bits) |
| `SCRAMBLER` | `NXDN` | The key ID the calls send, 0 to 255 | 1 to 32767 |
| `SCRAMBLER` | `DPMR` | `0` (dPMR sends no key ID) | 1 to 32767 (section 16) |
| `TEA1`, `TEA2`, `TEA3` | `TETRA` | `0` (TETRA sends no key ID) | 20 hex digits (80 bits) |
| `TEA1` | `TETRA` | `0` | `short:` then 8 hex digits: a TEA1 short key (32 bits) |
| `AES256` | `DMR`, `P25` | The key ID the call sends, 0 to 255 | 64 hex digits (256 bits) |

The TETRA decryption is in every build since 0.7.0, so a TEA key works
straight from the channel list and changes with it, no reflash. TETRA
carries no key ID, so a TEA key serves every channel; decrypting traffic you are not authorised to is illegal in most
places, and on the air it is for your own TETRA on a ham band.

Without a name, a key serves every channel of that mode and the VFO.
With a name it serves only that channel; a name ending in `*` serves
every channel whose name starts that way, such as all the control and
traffic channels of a trunked system, so following a call keeps the
system's key. A channel's own key comes first, then the key for every
channel; a channel named exactly wins over a `*` name. A call whose key
the radio doesn't have stays silent (DMR, dPMR) or plays scrambled (NXDN), and
the receive log says so.

Keys change with the channel list: rebuild `channels.bin` and flash it,
no new firmware. `python3 scripts/chlist.py --show channels.bin` lists
them. Firmware built with `-DC62_KEYS=keys.txt` also has a list of its
own (format in `scripts/c62/channels/keys_example.txt`), used last.

These schemes hide speech from a casual listener; they are not
encryption, and the radio does not guess keys. Use keys you are entitled
to, for your own radios and systems. DMR Enhanced Privacy keys stay in
`DMR_CHANNEL` (above). DMR and P25 AES-256 calls are decrypted with a key
you hold (below); NXDN DES/AES calls are not decoded.

#### Hytera Basic Privacy (DMR)

`KEY(DMR, HBP, 0, key)` descrambles Hytera's Basic Privacy on receive and
scrambles your own transmissions with it. The key is 10, 32 or 64 hex
digits (40, 128 or 256 bits), the same you enter in the Hytera radio. It
is a repeating key pattern laid over the voice bits, not strong
encryption, and it is applied only to calls that carry Hytera's feature
ID (0x68) with the privacy flag; other calls on the channel play as they
are. Known key only: the radio does not guess keys. Written from the
published DSD-FME and DSD-neo decoders; confirm it against a Hytera
radio before relying on it.

#### AES-256 (DMR and P25)

`KEY(DMR, AES256, ...)` and `KEY(P25, AES256, ...)` encrypt your own
transmissions with a 256-bit AES key, and decrypt calls received that send
the same key ID. DMR uses DMRA AES-256 (algorithm 0x25) with the key ID and
message indicator in the PI header; P25 Phase 1 uses AES-256 (ALGID 0x84)
with them in the header and LDU2. Give the same 64-hex key and key ID to
both ends.

- A DMR call joined after its PI header stays silent until the next
  transmission.
- A P25 call joined late is heard from the next superframe (under half a
  second).
- P25 Phase 2 encrypted calls are not decrypted.
- With Settings > P25 set to hide encrypted calls, they stay hidden.
- P25 AES transmit in 0.10.0 and earlier was wrong: other radios could not
  decode it.

Use keys you are entitled to; staying within your licence is up to you.
This is unit-tested, not yet confirmed against other radios.

#### TETRA air encryption (TEA1, TEA2, TEA3)

A firmware built with `-DC62_KEYS=keys.txt` decrypts TETRA calls on the
network whose 80-bit key is in that file, so you can hear your own
amateur TETRA traffic. One key line per algorithm, in
`scripts/c62/channels/keys_example.txt`:

```
tetra tea1 0 00112233445566778899   # 20 hex digits = 80 bits
```

The id field is only a label; one TETRA key is used, for every cell, and
the radio derives each cell's traffic key from it (TB5). It is a known
key only: the radio never searches for a key, and TEA decryption is left
out of the firmware entirely unless `C62_KEYS` is set. Clear calls play
without any of this.

**Only on a network you are authorised to decrypt** — your own amateur
TETRA system, or one whose operator has given you the key. TETRA's main
real-world use is emergency-service and commercial networks, and
decrypting traffic you are not entitled to is illegal in most places.
That is on you, the same as staying within your licence when you
transmit.

##### TEA1 short keys

TEA1 is publicly documented to use only 32 bits of its 80-bit key
(Midnight Blue's TETRA:BURST disclosure, CVE-2022-24402): a tool such as
sq5bpf's TEAtime recovers that 32-bit value from captured traffic, not
the full 80-bit key. `KEY(TETRA, TEA1, 0, short:a1b2c3d4)` (`short:` then
exactly 8 hex digits) takes that value directly, in both the channel
list and `-DC62_KEYS` text (`tetra tea1 0 short:a1b2c3d4`); TEA2 and TEA3
do not share this weakness and have no short form. Unlike a full 80-bit
key, a short key skips the per-cell key derivation (TB5), so it only
decrypts the specific cell (main carrier, location area and colour code)
it was recovered from; a different cell needs its own recovered short
key, even on the same network. This still only *uses* an already-recovered
key faster — the radio does not search for or recover one.

### Receive log

The receive log (section 5, Receive log) gets a line for each DMR call
and a signal line every 10 s, starting with `dmr`:

```
dmr lock: base station
dmr TS1 CC1 call TG 3020 from 3021234
dmr TS1 call end TG 3020 from 3021234
dmr signal -84 dBm, locked, symbol error 9%, bursts 1532 ok 4 bad
```

`-DC62_DMR=OFF` builds the firmware without D mode.

## 12. NXDN mode

N mode is NXDN, used by Kenwood NEXEDGE and Icom IDAS business and rail
networks: NXDN48 (6.25 kHz, 4800 bps) and NXDN96 (12.5 kHz, 9600 bps).

| | Release firmware | Your own build |
|---|---|---|
| Who calls whom, RAN, names; trunked calls followed | Yes | Yes |
| Voice | Yes (0.4.1 and later) | On by default; `-DC62_DMR_VOICE=OFF` to leave it out |
| Transmit | Yes (0.4.1 and later); NXDN96 not tested on air | On by default; `-DC62_NXDN_TX=OFF` to leave it out |

Select N with a long **5**, or put the frequency in the channel list.
`NXDN_ID` names talkgroups and units:

```c
NXDN_CHANNEL("GO Lakeshore", 160830000)
NXDN_ID(100, "Dispatch")
NXDN_ID(200, "Yard", TF(OPS))   /* in the talkgroup filter OPS */
```

A signal does not say which rate it has, so the channel does. Add `NXDN96`
for a 9600 bps one, alone or with `CC` or `TRUNK`:

```c
NXDN_CHANNEL("Plant", 461125000, NXDN96)
NXDN_CHANNEL("Plant CC", 461225000, NXDN96, CC)
```

In VFO mode the rate is **Settings** > **NXDN** > **Rate**. The top bar
shows `NXDN96`, or `NXDN` for NXDN48. If a channel shows a strong signal
but nothing decodes, try the other rate. PTT transmits at the rate shown,
with the half rate vocoder (EHR); full rate (EFR) is not sent. NXDN96 is new
and **not tested on air** in either direction: it is built from the NXDN
standard, checked against its test frames and with made-up signals.

During a call the talkgroup or unit called is large, the talking unit
below it, then the RAN; `Encrypted` calls are named but not played, and
scrambled calls play with their key (section 11, Privacy keys). On a
NEXEDGE Type-C control channel (`NXDN CC` on line 1) the radio follows
each voice call to its traffic channel and comes back when it ends. The
traffic channels' numbers are learnt, not computed: put the system's
traffic frequencies in the list too (as `NXDN_CHANNEL`), near the control
channel. **Red** leaves a call and skips that talkgroup until it stops.

For a system with several sites, mark each site's control channels `CC`
and its traffic channels `TRUNK`, a site's `CC` lines first:

```c
NXDN_CHANNEL("OnQ CNT CC1", 422200000, CC)
NXDN_CHANNEL("OnQ CNT CC2", 422300000, CC)
NXDN_CHANNEL("OnQ CNT 1", 422206250, TRUNK)
NXDN_CHANNEL("OnQ BAR CC1", 422425000, CC)
NXDN_CHANNEL("OnQ BAR 1", 422225000, TRUNK)
```

Then a call is looked for only on its site's `TRUNK` channels, and the
radio roams: when the control channel it is on fades or is lost, it
measures the list's other `CC` channels and moves to the strongest that
decodes (it starts with a look once the first control channel is heard).
A long **0** on a control channel looks now instead of scanning; the top
bar shows `SCAN` and the screen `Searching sites` meanwhile, then the
name of the channel it moved to. Scanning passes over `CC` and `TRUNK`
channels (they are one system, not conversations), so a scan in N mode
goes through the conventional channels only, such as Metrolinx GO's, and
stops on the one with a call. With no channel marked, every N channel of
the list counts as a traffic channel, as before.

On a control channel the screen names the system under the frequency,
once the site's Location ID is heard: `Sys 16  Site 714` (the system code
and the site code, with `Cat 1` first if the category is not 0). Only
Type-C systems send it; a Type-D (IDAS) or conventional channel shows
nothing there.

**Menu** > **Settings** > **NXDN**:

| Setting | Values |
|---|---|
| Rate | NXDN48 (at first) or NXDN96: the VFO's. On a channel it holds until the channel is chosen again; change the channel's own in **Programming** > **Channels** |
| RAN | Any (at first), or 0 to 63: calls on other RANs are hidden |
| Follow calls | On (at first), or Off to stay on the control channel |
| Encrypted | Show (at first) or Hide |
| Save calls | Keep the calls heard (section 10) |

In your own build with transmit, PTT sends a group call to the talkgroup
set there (TX RAN, Talkgroup, Unit ID, Power), on the VFO or on an
`NXDN_CHANNEL` ending in `TX`; not on a control channel. Talk permit,
roger beep and VOX come from **Settings** > **Radio**.

```c
NXDN_CHANNEL("Home", 462700000, TX)
NXDN_CHANNEL("Home 96", 462725000, NXDN96, TX)
```

An `NXDN96` channel with `TX` stays receive only on firmware from before
NXDN96: that would send NXDN48 there. The radio sends clear speech only, at
both rates: a `SCRAMBLER` key is for calls it hears. NXDN96 takes a 12.5 kHz
channel, twice NXDN48's. Transmitting only where, how and as wide as your
licence allows is your responsibility.

The receive log has lines starting with `nxdn`. `-DC62_NXDN=OFF` builds the
firmware without N mode.

## 13. P25 mode

P mode is APCO P25, used by public safety, transit and utility networks:
Phase 1 (C4FM, 12.5 kHz, IMBE voice) on conventional channels and
trunked control channels, and Phase 2 (two-slot TDMA, AMBE+2 voice) on
the voice channels of trunked systems.

| | Release firmware | Your own build |
|---|---|---|
| Who calls whom, NAC, talkgroup names; trunked calls followed, Phase 1 and Phase 2 | Yes | Yes |
| Voice | Yes (0.4.1 and later) | On by default |
| Transmit | Yes (0.5.0 and later) | On by default (needs `C62_DMR_TX`; without `C62_DMR_VOICE` it sends silence) |

Select P with a long **5**, or put the frequency in the channel list.
`P25_TG` names talkgroups:

```c
P25_CHANNEL("GO P25 CC1", 410212500)
P25_TG(102, "GO Bus West")
P25_TG(301, "GO TS OPS 1", P25_ENC)           /* known encrypted */
P25_TG(114, "GO Emergency", P25_PRIORITY(15))
P25_TG(500, "Test", P25_SKIP)                 /* never followed */
P25_TG(250, "GO Lakeshore W", TF(RAIL))       /* in the filter RAIL */
```

On a conventional channel the screen shows the call: the talkgroup large,
the talking unit below it, then the NAC. On a trunked system's control
channel (`P25 trunked` on line 2, with `Ph2` when the site has Phase 2)
the radio follows each voice call to its channel and comes back when it
ends. The system announces its channel plan, so the voice channels need
not be in the list. A Phase 2 call shows `Ph2 TS1` or `TS2` and its
frequency on line 3. While following one, the radio also reads the
channel's own messages:
- the talker, updated mid-call;
- whether it is encrypted;
- the end of the call, after which it goes straight back to the control
  channel;
- a call of a higher priority (`P25_PRIORITY`, 1 lowest to 15 highest),
  which it moves to.

`Encrypted` calls are named but not played, and each talkgroup's state is
remembered. **Red** leaves a call and skips its talkgroup until it stops.

With Settings > P25 > Encrypted set to **Hide**, every clear call is still
followed and encrypted ones are not shown:

- A call granted as encrypted, or to a talkgroup marked `P25_ENC`, is not
  followed.
- Many grants, updates above all, do not say. The radio goes to the voice
  channel and shows nothing until that channel says the call is clear. An
  encrypted one is left at once and remembered (up to 16 talkgroups).
- Encryption is per call, so a remembered talkgroup is looked at again once
  its grants stop for 4 s, after 10 s on the control channel, or when
  granted as clear.
- On a Phase 2 channel speech is held until the channel says, and then
  played, not cut. At the start of a transmission it says first; on a call
  joined later this takes up to 360 ms, and that transmission is heard that
  much late. If nothing is said by then the call is played.
- Looking at a call takes the radio off the control channel for a moment.

When the control channel fades or is lost, the radio measures the
neighbour sites the system announces, then the list's other
`P25_CHANNEL`s, and moves to the strongest that decodes. It only roams
once a control channel has been heard, never off a conventional channel.
A long **0** on a control channel searches now; the top bar shows `SCAN`
and the screen `Searching sites` meanwhile, then `Roamed` with the
channel it moved to.

The C62 receives up to about 574 MHz, so 700 and 800 MHz P25 systems are
out of its reach: use an RTL-SDR for those.

**Menu** > **Settings** > **P25**:

| Setting | Values |
|---|---|
| Follow calls | On (at first), or Off to stay on the control channel |
| Encrypted | Show (at first) or Hide: encrypted calls are not shown, played or stayed on; every clear call still is |
| Talkgroups | All (at first), or Listed: only the talkgroups in your list (and not `P25_SKIP`) are followed |
| Talkgroup | The talkgroup transmit calls, 1 to 65535. The first start with this firmware copies the DMR Talkgroup (Settings > DMR) here if it is set and fits; separate from then on. Not set: `C62_P25_TX_TG` (1) |
| Radio ID | The ID transmit sends, 1 to 16777215. Copied from the DMR Radio ID the same way, then separate. Not set: `C62_P25_TX_SRC` (1) |
| Power | Transmit power, as in FM |
| Save calls | Keep the calls heard (section 10). Phase 2 calls only |

The receive log has lines starting with `p25`. `-DC62_P25=OFF` builds the
firmware without P mode.

### Transmitting P25

In releases from 0.5.0 and in your own builds by default (checked with an
SDR), PTT in P mode sends a conventional Phase 1 group call, simplex, on a channel
that transmits or in VFO:
- to the talkgroup and from the radio ID in **Settings > P25** (Talkgroup,
  Radio ID; type the number or step it with Up / Down). Until you set them
  it uses the build options `C62_P25_TX_TG` and `C62_P25_TX_SRC`, 1 if not
  set. A P25 channel saved from the menu keeps its talkgroup, and fast
  copy takes the talkgroup it hears. A `P25_CHANNEL` in the list can carry
  its own talkgroup and radio ID after `TX`, used on that channel in place
  of Settings > P25:

  ```c
  P25_CHANNEL("Home", 462700000, TX)                  /* Settings > P25 */
  P25_CHANNEL("Home 2", 462700000, TX, 1024, 55) /* TG, ID */
  P25_CHANNEL("Rptr", 453100000, TX(458100000), NAC(0x293), 1024, 55)
  ```
  `TX(hz)` in place of `TX` transmits on another frequency (a repeater's
  input); `NAC(0x...)` gives the channel its own NAC;
- on the channel's own NAC, else the NAC heard on the channel, else
  `C62_P25_TX_NAC` (`0x293`, the default NAC);
- your speech in IMBE, from the microphone or the browser console. Without
  `C62_DMR_VOICE` the call carries silence.

The screen shows `TRANSMITTING`, the talkgroup, the radio ID and the
microphone level. Letting go sends what you said, then the roger beep,
then ends the call. It does not transmit on a trunked control channel or
while following a call, and there is no encryption. P25 is allowed on the
amateur bands in many countries; transmitting anywhere else without a
licence is not. Staying within your licence is up to you.

## 14. D-STAR and YSF modes

Two more modes, after P on long **5**:

- **S, D-STAR** (ICOM's digital voice, GMSK at 4800 bit/s). A call shows
  who it is for (`CQCQCQ`, everyone) large, the caller's callsign with its
  suffix (`VE3XYZ/ID51`), the repeater it went through (`via VE3TWR B`),
  and on the top line the caller's 20 character message once it is in.
  Tuned in mid-call, the radio finds the frame timing from the data sync
  and reads the callsigns from the slow data the voice carries: it says
  `late`.
- **Y, Yaesu System Fusion** (C4FM, 4800 symbols/s). A call shows who it
  is for (usually `ALL`), the caller's callsign and the DG-ID. The speech
  of V/D mode 2 ("DN", what most Yaesu radios send) is played; voice full
  rate ("VW") calls are named but not played.

Both play their speech with `C62_DMR_VOICE` (mbelib-neo: D-STAR's AMBE
and YSF's AMBE+2, patented codecs as DMR's), show the last caller when
idle, and **red** silences a call until it ends. A channel list takes
them as `DSTAR_CHANNEL("Name", frequency_hz)` and
`YSF_CHANNEL("Name", frequency_hz)`, receive only; add `, TX` to transmit
on one. A `YSF_CHANNEL` may take `, TX(hz)` instead, for a repeater's input
frequency (as P25_CHANNEL's): `YSF_CHANNEL("Repeater", 438950000,
TX(431350000))` listens on 438.95 and transmits on 431.35. Without it a
channel is simplex. A `DSTAR_CHANNEL` takes `, TX(hz)` too, and
`, RPT("VE3YYZ B")`, the repeater to go through (it needs `TX` or `TX(hz)`):
`DSTAR_CHANNEL("VE3YYZ", 442050000, TX(447050000), RPT("VE3YYZ B"))`.
Menu > Programming > Channels adds them on the radio. The receive log has `dstar` and
`ysf` lines: each call, its end, and a signal summary every 10 s.
`-DC62_DV=OFF` builds without them.

**Transmit** (`C62_DV_TX`, on by default; checked with an SDR, except
through a repeater). PTT (or
VOX) in VFO, or on a channel with `TX`, sends a call from the callsign in
Settings > General (Callsign, the same one M17 sends):

- **S:** the header to `CQCQCQ` (or Settings > General > D-STAR to) through
  `DIRECT`, or through the channel's repeater, else the one in D-STAR
  repeater. RPT1 is the repeater, RPT2 its gateway (module `G`). With no
  module letter typed it is C below 300 MHz and B above. The slow data carries
  the message `Super62` and the header again (for a radio that tunes in
  late), then the end pattern. GMSK at +-1.2 kHz.
- **Y:** a V/D mode 2 ("DN") call to `ALL`, DG-ID 0. C4FM with its outer
  symbols at +-2.7 kHz, a figure not yet measured against a Yaesu radio.

The speech is the microphone's with `C62_DMR_VOICE` (mbelib-neo's AMBE
and AMBE+2 encoders), else silence; the roger beep and talk permit tone
as for DMR. If another radio shows the callsign but the speech is garbled,
the voice bit order is the suspect: send the log. Transmit works on any
frequency; staying within your licence is up to you.

## 15. Browser console

With the programming cable plugged in and the radio on (not in burn mode),
**[jkzhou.ca/projects/c62/listen](https://jkzhou.ca/projects/c62/listen)**
in Chrome or Edge connects to it over Web Serial: the speaker's audio
live, the calls and talkgroups heard, the radio's screen drawn sharp and
its keys, its settings, and the computer's microphone to talk in FM.
Nothing leaves the computer.

It comes over the cable between the receive log's lines
(`platform/targets/c62/pclink_c62.h`); `scripts/c62_log.py` leaves it out
of the log. `-DC62_PCLINK=OFF` builds the firmware without it.

## 16. dPMR mode

R mode is dPMR: digital voice in 6.25 kHz, used by the licence-free
dPMR446 radios of Europe (446.1 to 446.2 MHz) and by some business radios.
**Neither receive nor transmit is tested on air yet.** It is for
conventional voice: dPMR446, Mode 1 (direct) and Mode 2 (through a
repeater). Trunked Mode 3 and data are not in it.

Select R with a long **5**, or put the channel in the list, with `CC(n)`
to hear one channel code only (0 to 63):

```c
DPMR_CHANNEL("dPMR 1", 446103125)
DPMR_CHANNEL("Warehouse", 453003125, CC(31))
```

Such a channel is receive only (PTT shows `NO TX`) unless you add `TX`, below.
Firmware from before dPMR stays silent on it.

A call shows who is called large (`To 1234567`, or `TG 12345**` for a
group: a `*` stands for any digit, `*******` calls everyone), the caller
below it, then the channel code. An ID that cannot be dialled on a keypad
shows as `#` and its number in hexadecimal. Tuned in mid-call the radio says
`late` and has the IDs within a second. **Red** silences a call until it
ends. **0** lists the last 8 calls; they are not saved, and Fast copy does
not read dPMR.

**Channel code** in **Menu** > **Settings** > **dPMR** is Any (at first) or
0 to 63: calls on other codes are neither shown nor played. The **side key**
+ **1**, or **\***, switches between any and the code heard last. A channel's
own `CC(n)` is set when you choose the channel.

**Speech** is AMBE+2, the codec of DMR and NXDN48, with `C62_DMR_VOICE`.
Calls with another codec, which some makers use, show `No codec`.

**Scrambled calls** play only with the key you put in the channel list
(section 11, Privacy keys). Without it a call is silent and shows
`Scrambled`. With a key that does not turn it into speech it goes silent
within about a second and shows `Wrong key`. The radio does not look for
keys. **The scrambler was never checked on a real scrambled signal**: it is
not in the dPMR standard, and how it works comes only from two open
decoders, dsd-neo and DSD-FME. If you have such a radio and its key, a log
or recording of it would settle it.

### dPMR transmit

**Untested on air: no dPMR radio has heard it yet.** PTT (or VOX) in R mode
sends a call in clear AMBE+2 speech, in VFO mode or on a channel with `TX`.
The screen shows whom you call, your ID, the channel code and the time, as
in N mode. TX inhibit, the rated bands, the time limit, talk permit and the
roger beep work as there. It never sends scrambled: on a channel with a
scrambler key, too, your speech goes out in the clear.

**Menu** > **Settings** > **dPMR**:

| Row | At first | What it is |
|---|---|---|
| TX code | Auto | The channel code sent, 0 to 63. Auto takes the one the standard gives the frequency; the number is in brackets |
| Called ID | `000000*` | Whom you call: a radio's seven digits, or a talkgroup with `*` for its last digits |
| Own ID | `0000001` | Your radio's seven digits: give each radio its own |
| Power | | As in the other modes |

Type the digits straight away. On Called ID, **\*** changes the last digit
to `*`, then the last two, up to four, then `*******` (everyone), then
`#FFFFFF` (everyone, for dPMR446 radios that use one common ID instead of
numbers), then a radio's ID again.

In the channel list, `TX` makes a channel transmit, `TX(hz)` sends on a
repeater's input (Mode 2) and `TO("ID")` calls an ID of its own. `CC(n)` is
then the code sent, too:

```c
DPMR_CHANNEL("dPMR 1", 446103125, TX)
DPMR_CHANNEL("Yard", 453003125, CC(31), TX, TO("123456*"))
DPMR_CHANNEL("Yard Rptr", 453003125, CC(7), TX(458003125), TO("*******"))
```

Firmware without dPMR transmit keeps these channels receive only.

If another radio does not answer, check that it uses AMBE+2 (some makers
use another codec), then its channel code, then whether it uses numbers or
a common ID.

Staying within your licence is up to you. dPMR446 is licence-free only for
radios approved for it, with at most 0.5 W and a fixed antenna. **The C62 is
not one of them**, even on low power, so transmitting on those channels
with it is not covered.

The receive log has lines starting with `dpmr`. `-DC62_DPMR=OFF` builds the
firmware without R mode, `-DC62_DPMR_TX=OFF` with receive only.

