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
- FM transmit (below), with CTCSS and DCS, the repeater's shift, DTMF, 1750 Hz,
  roger beep, talk permit and a time limit. Digital modes only receive.
- VOX, in FM (Settings > Transmit): sends when you talk. Only from the main
  screen, not while scanning, nor for 1.5 seconds after the speaker was on, nor
  with anything plugged in at the side, which may be the programming cable
- The shortcuts grid (hold the upper side key), the spectrum, scan, tone scan
  and fast copy, in every mode but TETRA; * there saves what it found as a channel
- Menu > Tools has them in one place, with the TETRA finder and the tests. Before a
  scan or a fast copy: from where to where, or everything (18 to 600 MHz). The last
  4 frequencies a scan stopped on are in Scan > Found
- The scan looks at the signal strength of about 80 MHz in 7 seconds (DMR: 17)
  and receives only where there is a signal
- TETRA direct mode with the extra memory: calls, repeaters, gateways and text
  messages, found by itself on the frequency. Not transmitting
- Calls are heard again from memory (Menu > Replay), and gone when the radio is
  turned off: they are not saved
- Settings > Transmit > Busy lockout: no transmitting while the channel is busy
- The voice scrambler (the radio chips' own frequency inversion), and a voice
  squelch: the speaker stays off until the received audio sounds like speech
- Programming: up to 200 channels saved on the radio, and memory mode and scan
  with them
- TETRA receive: calls in clear speech, who is calling, messages, talkgroup
  activity, the cell finder and the field test. It tunes out what is left of the
  carrier's offset, up to 4 kHz (TETRA > Settings > Freq. correct), in TETRA
  only
- DMR receive: who is calling and which talkgroup, the timeslot,
  colour code and kind of station, the calls heard last, talkgroup hold, and
  fast copy. TETRA and DMR share their memory: one runs at a time.
- With the extra memory on (below): the sound of DMR calls, and NXDN, P25,
  D-STAR, YSF and dPMR receive with who is calling and their speech
- Menu > Replay, with the extra memory on: the last calls heard, up to eight,
  to hear again. Only those of the mode in use: about 25 seconds of FM or
  TETRA, 17 of NXDN, P25 or YSF, and 25 to 100 of the others. A custom key can
  play the last one.
- The main screen has each frequency in a block with its kind (FM, Airband,
  DMR...) and, below the channel's name, what it is set to: tone, shift, step,
  width, power, squelch and zone; in DMR and TETRA the colour code, timeslot or
  load
- Dual and Triple-Watch: A, B and C each have a frequency or a saved channel
  with its own tone, shift and zone. \* and # pick the one the keys change
  (Settings > Scan > Watch turns it on).
  One from 64 to 300 MHz and one above are heard at the same time, each on its
  own BK4829; two in the same range take turns.
- Zones: left and right go through them in memory mode. Menu > Zones makes them
  and picks their channels, up to 32; a channel's page in Menu > Programming has
  its zones too.
- A channel list in the update file (below): its channels and zones are there
  along with those saved on the radio
- A frequency tuned into the airband (108 to 137 MHz) is AM by itself
- The time on the status bar. The radio has no clock that runs while it is off:
  after it is switched on, the GPS runs until it has the time, 5 minutes at
  most (Settings > GPS > GPS Set Time turns that off, and has the time zone).
  Settings > Time & Date sets it by hand.
- A guide to the keys at the bottom of the main screen, which follows Custom
  Keys. A key's name is amber if it is to be held.
  Settings > Display turns it off, or makes it one row, for more of what was
  heard last.
- Broadcast radio through the SI4732: FM, AM and short wave, with presets and
  seek
- Single sideband, 0.5 to 30 MHz, as the bands LSB and USB in Menu > Broadcast,
  with a personal update file (below)
- Weather: the seven weather channels of the US and Canada; it opens on the
  strongest. Alerts (SAME) are shown with their areas and how long they hold;
  \# keeps the speaker off until one comes, \* clears it
- Menu > Tools > Fox hunt: to find a transmitter on the main screen's
  frequency. The signal as an S level and in dBm, the peak (MENU resets it) and
  a graph of the last 28 seconds. \* gives the receiver less gain for when you
  are close (two steps; how many dB is not known), \# a tone that rises with the
  signal in place of the speaker, and up and down move 5 kHz to either side.
  Nothing is transmitted from this screen, PTT included.
- Morse ID: a repeater's call sign sent as Morse tones (400 to 1200 Hz, 10 to
  30 words a minute) is read from the FM audio and shown for a minute on the
  main screen and the fox hunt. It only shows what is shaped like a call sign,
  or a word sent twice, and can be turned off (Settings > Sound > Morse ID).
- APRS: the stations heard, where they are and how far, their messages and
  weather. Left and right pick the region's frequency, \# the speaker
- Pagers: messages of POCSAG at 512, 1200 and 2400 baud, the last 24. Left and
  right switch between the amateurs' frequency (439.9875 MHz) and the main
  screen's, \# the speaker. In many places only messages meant for everyone, or
  for you, may be read.
- Aircraft: ACARS, the short text messages between airliners and the ground,
  in AM on the air band (131.550 MHz and six other frequencies, or the main
  screen's). The list has registration, flight, label and the start of the
  text; OK reads one, with its line breaks. Left and right pick the frequency
  (older or newer while reading), \* scans them, \# the speaker. Received in
  simulation only; the decoder also reads a recording of real transmissions.
  In some places receiving messages not meant for you isn't allowed.
- Pictures (SSTV): Martin, Scottie, Robot and PD, drawn as they come in, on the
  main screen's frequency, the space station's (145.800 MHz) or 144.500 MHz.
  With the extra memory; the calls kept to replay make way for them, and a
  picture is gone once its screen is left: pictures are not saved.
- Custom keys: what A/B/C, the lower side key and V/M do, pressed and held
- GPS: position, locator, height, speed, time and satellites
- Menu > Tools > Nearby: with a position, the 32 channels closest by, with
  distance and direction; green goes to one. The positions come from the
  channel list ([below](#positions-of-channels)) and from channels saved on the
  radio: Programming > Edit > Set position here takes the GPS's, # on that row
  forgets it
- Menu > Satellites: the next pass of each satellite in the next 24 hours,
  soonest first, with a countdown and the highest elevation; green opens one,
  with its height, bearing and distance, a plot of the pass and the
  frequencies. Green there listens in FM, retuning for Doppler; left and right
  change between a satellite's two frequencies. That page never transmits
  ([below](#satellites))
- The self test: the radio's chips, live readings, keys and registers
- The stations heard last, on the main screen (until it is switched off)
- Spoken menus, only in a build with `VOICE=1` (210 KB of flash): Settings >
  Sound > Voice, 1 to 3. Menus, modes and frequencies are read out, over a call
  too. The words are `scripts/rt950/prompts.txt`, spoken by Kokoro and coded
  with Speex by `mkprompts.py`; a word that isn't in it is spelled. Not in a
  build without TETRA.
- The start screen is the transit map of the Super62 beta, drawn for this screen
  by `scripts/rt950/boot_splash.py`. Settings > General > Boot message is a
  station on it.
- Settings, and the frequency in use, kept when switched off

Not there yet:

- Transmitting in digital modes and APRS. Settings and
  menus this radio doesn't have yet are greyed out and marked "later".
- Bluetooth
- A crossband repeater. The board can feed a receiver's audio to the other
  chip's microphone input, but that needs the input's receive path on while the
  amplifier is driven, which the transmit code never does

Only a radio can show whether these work:

- **The scrambler and the voice squelch**: whether other radios' scramblers match,
  and whether real speech opens the squelch in time
- **VOX**: whether its levels fit the microphone
- **Sending pictures**: whether the generator's level and its steps from tone
  to tone give a clean picture on another receiver
- **Transmit**: power, deviation, the microphone's level, the tones, harmonics
  and heat
- TETRA: whether the receiver chip's audio is clean enough to decode, and how
  the speech sounds. The chip's audio pin also feeds the speaker amplifier.
- TETRA's frequency correction: how far off a radio is, and whether what the
  receiver reads of it is as in simulation
- DMR and the other digital modes: whether the receiver chip's audio decodes.
  The filter in front of them is chosen from simulation.
- Whether the raw signal is heard under the decoded speech: both reach the same
  amplifier
- Turning the extra memory on and off
- Weather alerts and APRS: the level of the chip's audio with the speaker off
- Fox hunt: how much the two gain steps take away, and whether the signal
  reading follows
- Morse ID: whether a real repeater's tone is read, over its speech too
- The processor's load and the battery use at 240 MHz
- Satellites: whether the squelch opens on a weak signal (the monitor key
  helps), and the retune for Doppler every 500 Hz as heard
- The broadcast receiver's antenna and audio path, sideband, and the GPS

## TETRA's audio level

The receiver chip's audio reaches the processor's converter on a pin that, on
a real radio, rests 39% below the middle of the range, so there is less room
below than above. The chip's usual level clipped it about a quarter of the
time and TETRA did not lock.

A probe on the radio (**7** on the TETRA test screen) showed that the chip's
two audio gains in REG_48 make no difference to the output TETRA uses, and
that its audio DAC gain (bits 3-0) does. TETRA therefore steps that down by
itself, from 15 to as low as 1, while the converter clips on a signal, and
back up when the swing is small. **Left** and **Right** on the test screen set
it by hand, **0** returns to automatic. Other modes keep 15.

In simulation, with the resting level as measured, TETRA locks and shows
calls over an eight-fold range of signal sizes. How large the signal really
is, and whether it locks on a radio, is still to be seen.

The probe takes one thing away at a time (the chip's audio, its level, each
chip, the DAC's pin) and lists how much of the signal sat at the bottom and
top of the converter's range in each case. **0** clears the list.

## Recording TETRA's raw input

To find out why a real signal does not decode. Builds before Dec 28, 2026 recorded over Radtel's fonts: don't
press **1** in those.

1. On a computer with Python: `pip install pyserial`.
2. Plug in the programming cable and close any other program that uses it. Run
   `python scripts/rt950/get_tetra_rec.py COM5` (your cable's port).
3. On the radio, in TETRA mode on the frequency, while there is a signal: Menu > Tools > TETRA test, press **2**.
   It records for half a second, then sends; in a few seconds the computer has `tetra-1.bin`: 0.45 seconds of raw
   samples, the frequency as tuned and the receiver chip's REG_43, 47, 7E and 48. **1** records without sending.

The script then waits for the next one (`tetra-2.bin`, and so on) until
Ctrl+C.

No setting tried so far locks, and no filter of ours undoes what a real radio
hands the demodulator. **3** on the test screen goes through six tries: wait 30
seconds on each, and record the ones that do not lock. There are three sets, each
its own build:

- **A** (`make`, or `TETRA_SET=A`): the IF's DC filter (REG_7E bits 2:0) off or
  lighter; try 6 is as before. In a computer model, a notch at the centre of
  the IF damages TETRA about as much as the radio does. That fit is partial, so
  this is a candidate, not a known cause.
- **B** (`make TETRA_SET=B`): the chip's output 4, the mixer ahead of its
  demodulators, tuned 12 to 14 kHz off so the channel sits at a low IF
  (REG_3D 0), with three widths of filter. Only to record: the demodulating would be
  done in software, and TETRA does not lock with this build.
  [n0p/ferrite](https://github.com/n0p/ferrite) receives M17 on this radio
  from that output.
  [PocketFox](https://github.com/lycanananas/PocketFox-RT950Pro) measured it
  at 28 MHz: it needs AFC off (as here), passes both sidebands, and its
  0x3028 filter is well down at 7 kHz, hence the wider ones. On a computer model of TETRA it decodes only if the
  audio path's fall with frequency can be undone, which depends on the noise
  of the real radio.
- **D** (`make TETRA_SET=D`): the chip's output 11 with three filter widths,
  from the settings Rosa (another RT-950 firmware with TETRA receive) cycles
  through. Not tried on a radio.
- **C** (`make TETRA_SET=C`): what
  [f4dvk/Sarsat_RT-950](https://github.com/f4dvk/Sarsat_RT-950) writes for the
  raw discriminator and we didn't (REG_3D, the IF, 0x2AAB; REG_43 0x7E2C; in
  try 6 its REG_54 and 55), with the DC filter and IF also varied. Its author
  decodes 9600 baud AIS that way; TETRA is wider and untried.

The test screen's row starts with the set and try, such as `A1`.

The file holds whatever was on the air: keep it private.

## Transmitting

**Not yet tried on a radio.** The first time: Settings > FM > Power on Low, a
dummy load on the antenna connector, a few seconds, and a second receiver
nearby. Whoever transmits needs the licence for it.

It transmits FM only, on 28 to 29.7, 50 to 54, 136 to 174, 220 to 225 and 400 to
480 MHz, and there only where the radio's own factory settings allow it. Never
within 25 kHz of 406.0 to 406.1 MHz, the distress beacons.

- The drive for Low, Mid and High is what the factory measured for this very
  radio, read from its flash (0x00F000), never written. If it is missing or
  makes no sense the radio does not transmit and says "No calibration".
- 220 to 225 MHz is always on Low.
- Order: receiver off, antenna relay, transmit path, chip, then the amplifier's
  drive in four steps. It ends the other way round, the drive first.
- PTT held while switching on does nothing until it is let go.
- The socket's PTT counts only with a speaker microphone in it, half a second
  after it was let go: the programming cable, in the same socket, could hold it.
- With a speaker microphone in, PE1 and the amplifier's PB8 stay high, as
  Radtel's firmware sets them.
- It stops by itself after 3 minutes (Settings > Transmit > TX timeout), when it
  has sent for long on High ("Cooling down"), and when the battery is below 6.2
  (Mid: 6.46, High: 6.75) or above 9 V. The higher limits for Mid and High are
  those of Rosa, a third-party firmware for this radio whose users reported it
  shutting down on High.
- If the part of the firmware that transmits hangs, an interrupt switches the
  amplifier off within 2 seconds.

`platform/drivers/baseband/tx_cal_rt950.c` decides whether and with what,
`radio_rt950.cpp` does it.

## Digital modes' receive

For a digital mode the chip's noise gate (REG_28 bit 8) and frequency
correction (REG_73 bit 4) are off. That follows other firmware for these chips
and has not been tried on a radio. `make TETRA_OLD_RX=1` leaves both on, with
TETRA's earlier filter and output.

## The speaker's audio in what is received

With the speaker playing decoded speech, its DAC shares the line the receiver
samples, going by other firmware's findings. `leak_cancel.h` tries to take what
was played back out with an adaptive filter, but it is off: in a simulated
TETRA call with no leak at all it cancelled part of the signal itself and
damaged the decoded speech. `make LEAK_CANCEL=1` builds it in, to work on once
the leak has been measured on a radio.

## M17 receive (a test build)

    make -C platform/targets/rt950 -j M17=1

adds the M17 mode, receive only. With `DMR_TX=1 TETRA=0` as well it also
sends (TETRA left out: no room in RAM for both), with the microphone taken as
for DMR below. It needs the extra
memory turned on (Codec2 alone takes 40 KB). Codec2 (LGPL-2.1) is fetched from
GitHub the first time. Seen working in simulation only, on a signal made with
this firmware's own encoder; the signal's polarity on a real radio is not
known.

## Sending the other digital modes (a test build)

    make -C platform/targets/rt950 -j M17=1 DMR_TX=1 TETRA=0

`DMR_TX=1` with `TETRA=0` also sends P25 Phase 1, NXDN, System Fusion, D-STAR
and dPMR (and M17 with `M17=1`), with the microphone and the way to the
transmitter that DMR below uses, and DMR's deviation setting. It needs the extra
memory. TETRA is left out for its RAM. In simulation each mode's signal decodes
with this firmware's own receiver, run on a computer for P25 (the emulator does
not receive P25) and in the emulator or on a computer for the rest. No level or
deviation has been measured on a radio: Low power into a dummy load.

## DMR sending (a test build)

    make -C platform/targets/rt950 -j DMR_TX=1

sends a group call with your voice, radio to radio, to the talkgroup and from
the ID of Settings > DMR. It needs the extra memory turned on, keeps every limit
of FM's transmit, and keys with PTT only. The builds handed out are made without
it. Nothing has been sent on a real radio.

The live microphone is done as in Rosa 1.48d, a third-party firmware for this
radio (GPL-3.0-or-later,
https://github.com/donttellmeimcute/dm32-web-cps-flasher). The processor's audio
output feeds the transmitting chip's microphone input with the DMR signal, and
the other chip, idle, takes the microphone to the processor. The two share a
line on the board, so what was sent is predicted with Rosa's measured response
and subtracted, then the speech is filtered, gated, levelled, encoded by our own
AMBE encoder and sent. `dmr_rosa_mic.c` is Rosa's code, cut down to DMR.

What differs from Rosa: the carrier stays on with filler between our slots
(Rosa keys the amplifier for each), the encoder is not OP25's, and Rosa's
receiver is not used. Its response was measured at 145.000 MHz only, and its
authors report shutdowns at high power: **use Low power**.

In simulation the ported mic code gives the same samples as Rosa's, and a call
on 430.000 MHz sends DMR sync patterns and takes a modelled echo back out. The
model uses Rosa's own measured response, so it shows the code lines up, not that
the echo cancels on a radio. The processor's load and how late speech leaves
have not been measured for this path.

`DMR_TX_PATH=reg` builds an earlier way instead, with the transmitting chip's
microphone off and its frequency set 14400 times a second (register 0x40);
`DMR_TX_PATH=dac` sends through the audio output with silence for speech. DMR
calls are not kept for replay in these builds: the send buffers take the room.

A radio has to show, in this order, into a dummy load:

1. the carrier and its spectrum look right, on VHF and on UHF;
2. a hotspot, then another radio, decodes a call;
3. the speech is clear, with none of the DMR signal left in it;
4. nothing shuts down or resets over a long call.

`make DMR_RX_LOW=1` is a receive test build: DMR with Rosa's narrow IF filter
(REG_43 0x4008) and audio level (REG_48 0xB1A8) instead of 0x3028 and 0xB2BF.
Neither setting has been tried on a radio here.

## The extra memory

The processor starts with 96 KB of memory and 256 KB of flash at full speed. A
setting inside it, which stays when the radio is off, makes that 224 KB and
128 KB. NXDN, P25, D-STAR, YSF, dPMR, the sound of DMR, and replay need the extra
128 KB; everything else works without, in the same firmware.

Only **Settings > Extra memory** changes it: it says what it does and wants 950
typed. The first start without it opens that page by itself, once; Back leaves
everything as it was. Neither flashing nor starting this firmware changes it. The radio restarts, and
the same page turns it off again.

**Not yet tried on a radio.** What can go wrong:

- That part of the flash can only be erased whole, so the page writes back what
  else was in it. It takes less than a tenth of a second. If the power fails in
  just that time, the memory stays at 96 KB and the processor's read protection
  is on. By the manual the radio still works, but turning the protection off
  later, with a programmer, erases the whole flash, the bootloader too.
- The page keeps the read protection as it found it, for that reason. It doesn't
  start with a low battery, or where part of the flash is locked.
- Other firmware sees the setting too: with it on, half as much of its code runs
  at full speed. Turn it off before going back to Radtel's.

`platform/targets/rt950/extra_ram_rt950.c` does it; `rt950.ld` says what is in
which memory.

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
0x08003000). `TETRA=0` leaves TETRA out, and `VOICE=1` puts the spoken menus
in.

    scripts/c62/ui_render.sh -r screens

draws the screens on a computer.

### A channel list

    python3 scripts/rt950/mkbtf.py build_rt950/super950.bin \
        super950-channels.BTF --channels my_channels.csv

puts a list in the update file: a text file of `scripts/chlist.py`, a CSV file
saved from CHIRP, or an image `chlist.py` made. They are Super62's lists: one
file serves both radios.
[`mixed_example.h`](../../../scripts/c62/channels/mixed_example.h) and
[`mixed_example.csv`](../../../scripts/c62/channels/mixed_example.csv) are
made-up examples with analog and digital channels.

A text list has everything: every mode's channels, zones, the names of
talkgroups and radios, TETRA filters and privacy keys. In a CSV file a row's
Mode is FM, NFM, AM, NAM, DMR, P25, NXDN, DV (D-STAR, its repeater in
RPT1CALL) or DN (Yaesu System Fusion), as CHIRP writes them, or NXDN96, dPMR,
M17 or TETRA. Extra columns, all optional: Zone, TX (yes or no), ColorCode,
TimeSlot, RxSlot, NAC, Talkgroup and RadioID; `scripts/chlist.py --help` says
what each takes. Without TX, FM, NFM, DMR and M17 rows may transmit and the
others not; a row with Duplex off never does.

#### Positions of channels

A CSV file takes two more columns, `Latitude` and `Longitude`, in degrees,
north and east positive (43.6426 and -79.3871); a row without both has no
position. A text list takes `PLACE(latitude, longitude)` before the channels
there, up to the next `PLACE`; `PLACE()` ends it. A list without positions
makes the same bytes as before, and Super62 reads one with them and ignores
them.

#### Satellites

    python3 scripts/rt950/mkbtf.py build_rt950/super950.bin \
        super950.BTF --satellites amateur.txt

puts the orbits of up to 24 satellites in the update file (with `--channels`
too if wanted). The file holds two-line element sets, each a name line and the
lines beginning 1 and 2, as celestrak.org gives them; `#` starts a comment.
After a set, up to two lines `FM downlink_MHz [uplink_MHz [tone_Hz]]` say what
to listen to ("-" for no downlink); without them
`scripts/rt950/satellites.py` knows the usual FM satellites by their number.
[`satellites_example.txt`](../../../scripts/rt950/satellites_example.txt) is a
made-up example: its satellites do not exist. Orbits of 225 minutes or more
are left out.

The radio keeps the orbits in its flash, so a later update file without any
still has them. They go stale: get new ones every week or two (the radio says
how old they are, in amber after 14 days). It needs the time and a position,
both from the GPS.

The orbits are worked out by our own SGP4, after Spacetrack Report No. 3 as
revised by Vallado et al. (2006). On a PC it agrees with that paper's
published verification output for its near-earth cases to within 50 m, and
for the made-up example at four places over two days its passes agree with
Python's skyfield within 1.5 s at rise and set and 0.2 degrees of highest
elevation. That says nothing about how old elements or the radio's clock are
off.

What is different on this radio:

- Only FM is transmitted. A digital channel's transmit settings are kept for
  Super62 and do nothing here
- No M17: its channels are passed over, and a zone of nothing else is not shown
- NXDN, P25, D-STAR, YSF and dPMR channels need the extra memory, as does the
  sound of DMR calls

Those a list has can't be changed on the radio; the ones saved there stay,
after them. Menu > Channels shows the first 255 of a kind, the main screen and
the zones have all.

### Single sideband

The broadcast receiver chip needs a patch of its own firmware for it. The patch
is not free software and is not in here, but in Radtel's update files. With one of
those that you have:

    python3 scripts/rt950/mkbtf.py build_rt950/super950.bin \
        super950-sideband.BTF --ssb-from RADTEL.BTF

makes an update file with both, for your own radio: don't pass it on. Without the
patch the LSB and USB bands are not offered.

They take about three seconds to start. The knob tunes 100 Hz, up and down 1 kHz
(held 10 kHz), left and right 10 Hz; or type the kHz.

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

In the radio's SPI flash, only 0x0C8000 to 0x0DFFFF is written: settings, saved
channels and the like, and TETRA's recording. The calibration (0x00F000), the
fonts, Radtel's own data from 0x15C000 up and the update area are left alone.

Builds before Dec 28, 2026 saved calls, pictures and recordings, only when
asked, to 0x160000 to 0x1FFFFF. Radtel's firmware keeps fonts there, and an
update does not put them back: only a copy of the flash made before does.

## Sources and licence

GPL-3.0-or-later, as OpenRTX. The TETRA receiver and speech decoder built in are
GPL-3.0 too; TETRA's decryption code, which is AGPL, is not built. The decoder of the other digital modes' speech is mbelib-neo
(GPL-2.0-or-later); such decoders may be covered by patents, see
`lib/mbelib-neo/README.OpenRTX`. Pins and register values were taken as facts
from Ferrite's description of the radio and of Radtel's firmware. No code of
Ferrite is in here: its licence (PolyForm Noncommercial) can't be combined with
the GPL in one firmware.
