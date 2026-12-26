# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later

#
# CMake configuration file for the Retevis C62 OpenRTX target
#
cmake_minimum_required(VERSION 3.20.0)

zephyr_compile_definitions(PSRAM_CHIP_SIZE=4) # 4MBytes PSRAM!

target_sources(app
  PRIVATE
    ${OPENRTX_ROOT}/platform/mcu/CSK6011B/drivers/delays.c

    ${OPENRTX_ROOT}/platform/drivers/GPIO/gpio_zephyr.c
    ${OPENRTX_ROOT}/platform/drivers/GPIO/gpio_bk4819.c
    ${OPENRTX_ROOT}/platform/drivers/SPI/spi_zephyr.c
    ${OPENRTX_ROOT}/platform/drivers/SPI/spi_zephyr_bus.c
    ${OPENRTX_ROOT}/platform/drivers/I2C/i2c_bitbang.c

    ${OPENRTX_ROOT}/platform/drivers/baseband/BK4819.c
    ${OPENRTX_ROOT}/platform/drivers/baseband/BK1080.c

    ${OPENRTX_ROOT}/platform/drivers/NVM/nvmem_c62.c
    ${OPENRTX_ROOT}/platform/drivers/NVM/eeep.c
    ${OPENRTX_ROOT}/platform/drivers/NVM/flash_zephyr.c

    ${OPENRTX_ROOT}/platform/drivers/display/display_c62.c
    ${OPENRTX_ROOT}/platform/drivers/baseband/radio_C62.cpp
    ${OPENRTX_ROOT}/platform/drivers/keyboard/keyboard_c62.c
    ${OPENRTX_ROOT}/platform/drivers/audio/audio_c62.c
    ${OPENRTX_ROOT}/platform/drivers/audio/csk6_codec.c

    ${OPENRTX_ROOT}/platform/targets/c62/platform.c
    ${OPENRTX_ROOT}/platform/targets/c62/hwconfig.c
    ${OPENRTX_ROOT}/platform/targets/c62/dsp.c
    ${OPENRTX_ROOT}/platform/targets/c62/lsf.c
    ${OPENRTX_ROOT}/platform/targets/c62/selftest_c62.c
)

#
# Experimental RX options, set with e.g.
#   west build -b c62 -d build_c62 . -- -DC62_BASEBAND_DUMP_BAUD=2000000
# CMake caches them in the build directory: pass them again with a new value
# or use a fresh build directory to change them.
#
# C62_WIDE_RX: widest BK4819 RX channel filter in M17 mode (REG_43 0x7e28).
# C62_BASEBAND_DUMP: stream the raw 48 kHz RX audio over the console UART,
#   muting the log. See platform/drivers/audio/baseband_dump_c62.h and
#   scripts/c62_bbdump.py.
# C62_REG43_SWEEP: in M17 RX, cycle REG_43 through test values, each for
#   C62_REG43_SWEEP_MS. Use it with the dump to measure each setting.
#
option(C62_WIDE_RX "Widest BK4819 RX filter in M17 mode" ON)
option(C62_BASEBAND_DUMP "Stream raw RX baseband over UART" OFF)
# C62_REMOTE: remote control over the programming cable, for automated tests
#   (scripts/c62_remote.py). The cable's TX line is the PTT pad, which
#   becomes UART RX: PTT does not work in these builds.
option(C62_REMOTE "Remote control over the programming cable (no PTT)" OFF)
# The C62 programming cables top out at 115200 baud (11.5 kB/s), far below
# the 96 kB/s of a 48 kHz s16 stream: use burst mode there. Streaming needs
# at least 1500000 baud for s16 or 921600 for 12-bit samples.
set(C62_BASEBAND_DUMP_BAUD 115200 CACHE STRING "Baseband dump baud rate")
set(C62_BASEBAND_DUMP_FORMAT 1 CACHE STRING
    "Baseband dump sample format: 1 = s16, 2 = 12-bit packed")
option(C62_BASEBAND_DUMP_BURST
       "Fill 1 MiB of PSRAM, send it, repeat (gapless at any baud rate)" ON)
# C62_BASEBAND_DUMP_TRIGGER: in burst mode, record round and round and send
#   a burst only when the NXDN receiver locks: a few seconds from before the
#   lock and after it. For catching short transmissions.
option(C62_BASEBAND_DUMP_TRIGGER "Baseband dump on an NXDN lock" OFF)
# C62_P25_CAPTURE: with the trigger, P25 mode on a control channel tunes to
#   the voice channel of a clear Phase 2 grant and records it (one burst,
#   then back), for developing the Phase 2 receiver.
option(C62_P25_CAPTURE "Record Phase 2 voice channels (dump trigger)" OFF)
option(C62_REG43_SWEEP "Cycle REG_43 test values in M17 RX" OFF)
# C62_RX_EXTRA: frequencies from 660 to 1000 MHz accepted too, for receive
#   tests (700/800 MHz trunking). The BK4819 is specified for 840-1300 MHz
#   above its UHF range and the radio's front end is filtered for 400-480
#   MHz: weak at best, 660-840 may not tune at all. The radio driver never
#   transmits above 600 MHz. On the radio (2026-12-06) the spectrum goes
#   flat from ~574 MHz up, 700/800 MHz included: nothing received.
# C62_SELFTEST: Menu > Self test (parts, live levels, keys, chip registers),
#   for the bench; off in releases.
option(C62_SELFTEST "Menu > Self test (bench)" OFF)
if(C62_SELFTEST)
  target_compile_definitions(app PRIVATE C62_SELFTEST)
endif()
# C62_MIC_TEST: Menu > Mic test (the microphone level, for checking the
#   input gain on the bench); off in releases. Needs VOX (the mic monitor).
option(C62_MIC_TEST "Menu > Mic test (bench)" OFF)
if(C62_MIC_TEST)
  target_compile_definitions(app PRIVATE C62_MIC_TEST)
endif()

option(C62_RX_EXTRA "Receive 660-1000 MHz too (test)" OFF)
if(C62_RX_EXTRA)
  target_compile_definitions(app PRIVATE CONFIG_RX_EXTRA_MIN_HZ=660000000
                                         CONFIG_RX_EXTRA_MAX_HZ=1000000000)
endif()
# C62_TETRA: TETRA TMO downlink and DMO receive mode ("T" under key 5), decoded with
#   libtetra, which west fetches to modules/lib/libtetra.
option(C62_TETRA "TETRA receive mode" ON)
# C62_TETRA_IF_DC_FILTER: keep the BK4819 RX IF DC filter on in T mode (the
#   flat audio mode bypasses it). OFF to compare.
option(C62_TETRA_IF_DC_FILTER "BK4819 RX IF DC filter in TETRA mode" ON)
# C62_TETRA_SPEECH: play clear TETRA speech with OpenACELP, which west
#   fetches to modules/lib/openacelp.
option(C62_TETRA_SPEECH "TETRA speech with OpenACELP" ON)
# C62_TETRA_FOLLOW: follow calls to the traffic carriers of a trunked cell
#   (openrtx/include/protocols/TETRA/TetraFollow.h). OFF to stay on the
#   tuned main carrier.
option(C62_TETRA_FOLLOW "TETRA call following" ON)
# C62_TETRA_ROAM: move to the best cell of the network as the radio moves
#   (openrtx/include/protocols/TETRA/TetraRoam.h), and search the network's
#   carriers when the signal is lost. OFF to stay on the tuned frequency.
option(C62_TETRA_ROAM "TETRA cell tracking" ON)
# C62_TETRA_LOG: a text line for each thing the TETRA receiver decodes or
#   decides (lock, cell, calls, retunes, cell moves) on the console UART,
#   at 115200 baud, and the last C62_TETRA_LOG_HISTORY bytes of them kept in
#   PSRAM, sent with side key + 0. See openrtx/include/protocols/TETRA/
#   TetraLog.h and scripts/c62_log.py. It uses the same UART as
#   C62_BASEBAND_DUMP: build with one or the other.
option(C62_TETRA_LOG "TETRA receive log over UART" ON)
# C62_PCLINK: send what the speaker plays (8 kHz IMA ADPCM) and what is being
#   received (mode, talkgroup, names...) to a computer over the programming
#   cable, between the TETRA log's lines, for a page in the browser
#   (platform/targets/c62/pclink_c62.h). Needs C62_TETRA_LOG, which sends it.
#   The computer can change the mode too: its commands come in on the PTT
#   pad, which stays the PTT while the button is pressed.
option(C62_PCLINK "Speaker audio and call status to a PC over the cable" ON)
# C62_PCLINK_DEBUG: a debug console on the PC link: "@d <command>" lines,
#   answered in the log (platform/targets/c62/pclink_debug_c62.c,
#   scripts/c62_console.py). Adds the Kconfig options of
#   platform/mcu/CSK6011B/debug.conf for the thread list (CPU and stack use).
option(C62_PCLINK_DEBUG "Debug console over the cable (PC link)" OFF)
set(C62_TETRA_LOG_HISTORY 262144 CACHE STRING
    "TETRA log kept in PSRAM, bytes")
# C62_DMR: DMR receive mode ("D" after T under key 5): who calls whom on each
#   timeslot, from the link control (openrtx/include/protocols/DMR/
#   DmrLink.h). Receive only. Its log lines go to the TETRA log
#   (C62_TETRA_LOG).
option(C62_DMR "DMR receive mode" ON)
# C62_DMR_VOICE: play DMR speech, AMBE+2, decoded by mbelib-neo
#   (lib/mbelib-neo, DmrSpeech.h). On by default, and in the release
#   binaries since 0.4.1: executables built from it may be covered by patents
#   (lib/mbelib-neo/README.OpenRTX). Needs C62_DMR.
option(C62_DMR_VOICE "DMR speech, with mbelib-neo (see lib/mbelib-neo)" ON)
# C62_DMR_TX: DMR transmit test. PTT in D mode sends a call (header,
#   voice superframes, terminator), the microphone's speech encoded by
#   mbelib-neo with C62_DMR_VOICE, else silence, to C62_DMR_TX_TG from
#   C62_DMR_TX_SRC on colour code 1, carrier on throughout, at the channel's
#   power (OpMode_DMR.cpp), on any frequency: staying within your licence
#   is up to you. Needs C62_DMR. On by default.
option(C62_DMR_TX "DMR transmit test" ON)
# C62_DMR_TX_TDMA_DIRECT: DMR transmit sends the TDMA direct mode syncs,
#   timeslot 2 when Settings > DMR > Timeslot is TS2, else 1, for radios
#   whose channel is set to dual capacity direct mode. Off (default): the
#   mobile station sync, which has no timeslot: what radios on an ordinary
#   simplex channel decode (an R7 on simplex did not decode the TDMA direct
#   syncs). Needs C62_DMR_TX.
option(C62_DMR_TX_TDMA_DIRECT "DMR transmit in timeslot 1 or 2" OFF)
# C62_DMR_TX_PULSED: DMR transmit keyed as a DMR radio's own timeslot: the
#   power amplifier (the BK4819's PA pins, REG_33) is switched on shortly
#   before each 27.5 ms burst and off shortly after it, by a thread timed
#   from the audio stream's buffer boundaries (platform/drivers/baseband/
#   txpulse_c62.c), and the modulation is silent in between: the other
#   timeslot stays free and the amplifier works half the time, as in a
#   DMR radio. Off: the carrier stays on for the whole call (the
#   modulator fills the rest of each 60 ms period). ON by default since
#   2026-12-20 (an R7 decodes it, bursts seen on an SDR waterfall); OFF
#   keeps the solid carrier. The log shows the switch times at the end of
#   a call.
#   Needs C62_DMR_TX; NXDN, P25, D-STAR, YSF and M17 are not changed.
option(C62_DMR_TX_PULSED "DMR transmit keyed per timeslot" ON)
# Pulsed transmit's timing, us: OFFSET moves both switches (+ later), for
#   the delay of the path from the DAC to the antenna that the audio path
#   does not report; GUARD is the lead before the first symbol and the lag
#   after the last (the slot has 1250 us of guard each side).
set(C62_DMR_TX_PULSE_OFFSET_US 0 CACHE STRING
    "Pulsed DMR transmit: both switches later by this, us (can be negative)")
set(C62_DMR_TX_PULSE_GUARD_US 1000 CACHE STRING
    "Pulsed DMR transmit: on this long before the burst, off this long after")
# C62_DMR_TX_RAMP: soft edges on pulsed DMR transmit (needs
#   C62_DMR_TX_PULSED). ON by default since 2026-12-20: on an SDR waterfall
#   1000 us in 10 steps showed no streaks beside the bursts, and an R7 still
#   decoded it cleanly; 500 us in 4 steps was worse than none. The power amplifier's bias (the BK4819's REG_36,
#   bits 15:8) is stepped along a raised cosine through the guard before the
#   first symbol and after the last, instead of the amplifier going on and
#   off in one step, which spreads sideways as thin streaks on a waterfall
#   (platform/drivers/baseband/txpulse_c62.c). The log shows the steps at the
#   end of a call.
option(C62_DMR_TX_RAMP "Pulsed DMR transmit with soft edges" ON)
set(C62_DMR_TX_RAMP_US 1000 CACHE STRING
    "Soft edges: the ramp's length, us (up to the guard)")
set(C62_DMR_TX_RAMP_STEPS 10 CACHE STRING
    "Soft edges: bias levels in a ramp (up to 10)")
# C62_NXDN: NXDN48 and NXDN96 receive mode ("N" after D under key 5),
#   conventional: who calls whom and the RAN (openrtx/include/protocols/NXDN/NxdnLink.h),
#   and the speech with C62_DMR_VOICE (the same AMBE+2 decoder). On a
#   NEXEDGE Type-C control channel it follows the voice calls to their
#   traffic channels (NxdnTrunk.h). Receive only. Needs C62_DMR.
option(C62_NXDN "NXDN receive mode" ON)
# C62_NXDN_TX: NXDN48 transmit test. PTT in N mode, on a channel that
#   transmits (or VFO), sends a conventional group call: header, voice
#   frames, TX_REL, to the talkgroup, from the unit ID and on the RAN of
#   Settings > NXDN; the speech as DMR's (C62_DMR_VOICE), else silence. Not
#   on a trunked control channel. Needs C62_NXDN and C62_DMR_TX. On by
#   default; staying within your licence is up to you.
option(C62_NXDN_TX "NXDN transmit test" ON)
# C62_P25: P25 Phase 1 receive mode ("P" after N under key 5): C4FM, who
#   calls whom and the NAC (openrtx/include/protocols/P25/P25Link.h), the
#   speech with C62_DMR_VOICE (mbelib-neo's IMBE decoder). On a trunked
#   control channel it follows the voice calls to their channels
#   (P25Trunk.h), Phase 2 (TDMA, H-DQPSK, AMBE+2 half rate) ones too
#   (P25P2.h). Receive only. Needs C62_DMR.
option(C62_P25 "P25 Phase 1 receive mode" ON)
# C62_P25_TX: P25 Phase 1 transmit test. PTT in P mode, on a channel that
#   transmits (or VFO), sends a conventional group call: header, LDU1 and
#   LDU2 in turn, a terminator, in C4FM, to C62_P25_TX_TG from C62_P25_TX_SRC
#   on the NAC heard on the channel, else C62_P25_TX_NAC; the speech in IMBE
#   with C62_DMR_VOICE (mbelib-neo's encoder), else silence. Not on a trunked
#   control channel, nor while following a call. Needs C62_P25 and
#   C62_DMR_TX. On by default, in the releases after 0.4.1, not yet tested
#   on air; staying within your licence is up to you.
option(C62_P25_TX "P25 transmit test" ON)
set(C62_P25_TX_TG 1 CACHE STRING "P25 transmit test: talkgroup called")
set(C62_P25_TX_SRC 1 CACHE STRING "P25 transmit test: this radio's ID")
set(C62_P25_TX_NAC 0x293 CACHE STRING
    "P25 transmit test: NAC when none is heard on the channel")
# C62_P25_ROAM: on a trunked system, move to a stronger control channel
#   (another site, or another control channel of the site) as TETRA moves
#   between cells (TetraRoam.h): the ones the system announces, then the
#   P25 channels of the list when the one tuned is lost.
option(C62_P25_ROAM "P25 roaming between control channels" ON)
# C62_NXDN_ROAM: on a trunked NXDN system, move to a stronger control channel
#   (another site) as TETRA moves between cells (TetraRoam.h): the control
#   channels of the list (NXDN_CHANNEL ... CC in scripts/chlist.py); a
#   search for the strongest when one is first heard, and on long 0.
option(C62_NXDN_ROAM "NXDN roaming between control channels" ON)
# C62_DV: D-STAR and Yaesu System Fusion receive modes (S and Y on the
#   mode key): who calls whom (D-STAR's header, repeaters and slow data
#   message; YSF's callsigns and DG-ID), and the speech with C62_DMR_VOICE:
#   D-STAR's AMBE and YSF's V/D mode 2 (DN) AMBE+2, decoded by mbelib-neo.
#   YSF voice full rate (VW) is named but not played. Receive only. Needs
#   C62_DMR.
option(C62_DV "D-STAR and YSF receive modes" ON)
# C62_DV_TX: D-STAR and YSF transmit. PTT in S mode, on a channel that
#   transmits (or VFO), sends a direct (simplex) call: header, voice frames
#   with the message "Super62" and the header in the slow data, the end
#   pattern; from Settings > M17's callsign to CQCQCQ. In Y mode a V/D mode
#   2 (DN) call to ALL, DG-ID 0, from the same callsign. The speech with
#   C62_DMR_VOICE (mbelib-neo's AMBE and AMBE+2 encoders), else silence.
#   Needs C62_DV and C62_DMR_TX. On by default, not yet tested on air;
#   staying within your licence is up to you.
option(C62_DV_TX "D-STAR and YSF transmit" ON)
# C62_DPMR: dPMR receive mode (R on the mode key), conventional: dPMR446,
#   Mode 1 and Mode 2 (openrtx/include/protocols/DPMR/DpmrLink.h). Who calls
#   whom and the channel code, and the speech with C62_DMR_VOICE (the AMBE+2
#   vocoder only), also scrambled with a key from the channel list. No Mode 3
#   trunking, no data. Needs C62_DMR.
option(C62_DPMR "dPMR receive mode" ON)
# C62_DPMR_TX: dPMR transmit. PTT in R mode, on a channel that transmits (or
#   VFO), sends a conventional call (dPMR446, Mode 1; Mode 2 to a repeater
#   when the transmit frequency is another one): header, superframes, end
#   frame, to the called ID, from the own ID and on the channel code of
#   Settings > dPMR or the channel; the speech as DMR's (C62_DMR_VOICE),
#   else silence, never scrambled. Needs C62_DPMR and C62_DMR_TX. On by
#   default, not yet tested on air; staying within your licence is up to
#   you.
option(C62_DPMR_TX "dPMR transmit" ON)
set(C62_DMR_TX_SRC 1 CACHE STRING "DMR transmit test: this radio's ID")
set(C62_DMR_TX_TG 1 CACHE STRING "DMR transmit test: talkgroup called")
set(C62_REG43_SWEEP_MS 1400 CACHE STRING "REG_43 sweep dwell time, ms")
# C62_CHANNELS: also build the channel list image build_c62/zephyr/
#   channels.bin from this list, to flash at 0x2c0000 next to the firmware.
#   The firmware reads whichever image is flashed there: one firmware for
#   every list. Format: platform/drivers/CPS/cps_io_builtin.c and
#   openrtx/include/protocols/TETRA/TetraIds.h; scripts/chlist.py builds
#   images without CMake. Relative to the OpenRTX directory, e.g.
#   scripts/c62/channels/ttc_tetra.h. Empty: no image built.
set(C62_CHANNELS "" CACHE STRING "Channel list to build channels.bin from")

if(C62_WIDE_RX)
  target_compile_definitions(app PRIVATE C62_WIDE_RX)
endif()
if(C62_REG43_SWEEP)
  target_compile_definitions(app PRIVATE C62_REG43_SWEEP
                             C62_REG43_SWEEP_MS=${C62_REG43_SWEEP_MS})
endif()
if(C62_REMOTE AND NOT C62_BASEBAND_DUMP)
  message(FATAL_ERROR "C62_REMOTE needs C62_BASEBAND_DUMP: its replies are "
                      "dump control packets")
endif()
if(C62_REMOTE)
  target_sources(app PRIVATE ${OPENRTX_ROOT}/platform/drivers/audio/c62_remote.c)
  target_compile_definitions(app PRIVATE C62_REMOTE)
endif()
if(C62_BASEBAND_DUMP)
  target_sources(app PRIVATE
    ${OPENRTX_ROOT}/platform/drivers/audio/baseband_dump_c62.c)
  target_compile_definitions(app PRIVATE C62_BASEBAND_DUMP
    C62_BASEBAND_DUMP_BAUD=${C62_BASEBAND_DUMP_BAUD}
    C62_BASEBAND_DUMP_FORMAT=${C62_BASEBAND_DUMP_FORMAT})
  if(C62_BASEBAND_DUMP_BURST)
    target_compile_definitions(app PRIVATE C62_BASEBAND_DUMP_BURST=1)
  else()
    target_compile_definitions(app PRIVATE C62_BASEBAND_DUMP_BURST=0)
  endif()
  if(C62_BASEBAND_DUMP_TRIGGER)
    target_compile_definitions(app PRIVATE C62_BASEBAND_DUMP_TRIGGER)
    if(C62_P25_CAPTURE)
      target_compile_definitions(app PRIVATE C62_P25_CAPTURE)
    endif()
  endif()
endif()
if(C62_TETRA)
  set(C62_LIBTETRA ${WEST_TOPDIR}/modules/lib/libtetra)
  if(NOT EXISTS ${C62_LIBTETRA}/CMakeLists.txt)
    message(FATAL_ERROR "libtetra not found in ${C62_LIBTETRA}: run "
                        "'west update --group-filter +csk6', or build with "
                        "-DC62_TETRA=OFF")
  endif()
  # Downlink receiver only: no uplink recognition or decoding, which would
  # cost CPU time while searching for a cell
  set(TETRA_UPLINK_DETECT OFF)
  set(TETRA_UPLINK_DECODE OFF)
  # TETRA decryption with a known key: TEA1/2/3 and TB5 in libtetra, the key
  # from the channel list (KEY(TETRA, TEA1, ...)) or C62_KEYS. Known key only,
  # no key recovery. On by default since 0.7.0, so a key in the channel list
  # works without a special build; C62_TETRA_CRYPTO=OFF leaves it out.
  option(C62_TETRA_CRYPTO "TETRA TEA decryption with a known key" ON)
  set(TETRA_ENABLE_CRYPTO ${C62_TETRA_CRYPTO} CACHE BOOL "" FORCE)
  add_subdirectory(${C62_LIBTETRA} ${CMAKE_BINARY_DIR}/libtetra)
  # Build it with the Zephyr compiler flags (CPU, FPU, ABI), without a link
  # dependency on zephyr_interface: libtetra may export its target
  target_compile_options(tetra PRIVATE
    $<TARGET_PROPERTY:zephyr_interface,INTERFACE_COMPILE_OPTIONS>)
  target_compile_definitions(tetra PRIVATE
    $<TARGET_PROPERTY:zephyr_interface,INTERFACE_COMPILE_DEFINITIONS>)
  target_include_directories(tetra PRIVATE
    $<TARGET_PROPERTY:zephyr_interface,INTERFACE_INCLUDE_DIRECTORIES>)
  target_include_directories(tetra SYSTEM PRIVATE
    $<TARGET_PROPERTY:zephyr_interface,INTERFACE_SYSTEM_INCLUDE_DIRECTORIES>)
  target_link_libraries(app PRIVATE tetra)
  target_sources(app PRIVATE
    ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraActivity.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraCalls.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraBurst.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraDemod.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraFilter.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraFocus.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraFollow.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraIds.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraHunt.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraRoam.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraStatus.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraConfig.c
    ${OPENRTX_ROOT}/openrtx/src/rtx/OpMode_TETRA.cpp)
  target_compile_definitions(app PRIVATE CONFIG_TETRA)
  if(C62_TETRA_IF_DC_FILTER)
    target_compile_definitions(app PRIVATE C62_TETRA_IF_DC_FILTER)
  endif()
  if(C62_TETRA_FOLLOW)
    target_compile_definitions(app PRIVATE CONFIG_TETRA_FOLLOW)
  endif()
  if(C62_TETRA_ROAM)
    target_compile_definitions(app PRIVATE CONFIG_TETRA_ROAM)
  endif()
  if(C62_TETRA_LOG)
    if(C62_BASEBAND_DUMP)
      message(FATAL_ERROR "C62_TETRA_LOG and C62_BASEBAND_DUMP both use the "
                          "console UART: build with -DC62_BASEBAND_DUMP=OFF "
                          "for the log or -DC62_TETRA_LOG=OFF for the dump")
    endif()
    target_sources(app PRIVATE
      ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraLog.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraLogEvents.c
      ${OPENRTX_ROOT}/platform/targets/c62/tetra_log_c62.c
      ${OPENRTX_ROOT}/platform/drivers/NVM/log_store_c62.c
      ${OPENRTX_ROOT}/openrtx/src/core/logstore.c)
    target_compile_definitions(app PRIVATE CONFIG_LOG_STORE CONFIG_TETRA_LOG
      C62_TETRA_LOG_HISTORY=${C62_TETRA_LOG_HISTORY})
    if(C62_PCLINK)
      target_sources(app PRIVATE
        ${OPENRTX_ROOT}/platform/targets/c62/pclink_c62.c)
      target_compile_definitions(app PRIVATE C62_PCLINK)
      # Commands from the computer on the PTT pad; C62_REMOTE has it already
      if(NOT C62_REMOTE)
        target_sources(app PRIVATE
          ${OPENRTX_ROOT}/platform/targets/c62/pclink_cmd_c62.c
          ${OPENRTX_ROOT}/platform/targets/c62/pclink_settings_c62.c
          ${OPENRTX_ROOT}/platform/targets/c62/pclink_tx_c62.c)
        target_compile_definitions(app PRIVATE C62_PCLINK_CMD
                                   CONFIG_REMOTE_AUDIO)
        if(C62_PCLINK_DEBUG)
          target_sources(app PRIVATE
            ${OPENRTX_ROOT}/platform/targets/c62/pclink_debug_c62.c)
          target_compile_definitions(app PRIVATE C62_PCLINK_DEBUG)
        endif()
      endif()
    endif()
  endif()

  if(C62_TETRA_SPEECH)
    set(C62_OPENACELP ${WEST_TOPDIR}/modules/lib/openacelp)
    if(NOT EXISTS ${C62_OPENACELP}/src/oa_tables_tetra.c)
      message(FATAL_ERROR "OpenACELP not found in ${C62_OPENACELP}: run "
                          "'west update --group-filter +csk6', or build with "
                          "-DC62_TETRA_SPEECH=OFF")
    endif()
    target_sources(app PRIVATE
      ${C62_OPENACELP}/src/oa_dsp.c
      ${C62_OPENACELP}/src/oa_bits.c
      ${C62_OPENACELP}/src/oa_dec.c
      ${C62_OPENACELP}/src/oa_tables_tetra.c)
    target_include_directories(app PRIVATE
      ${C62_OPENACELP}/include ${C62_OPENACELP}/src)
    target_compile_definitions(app PRIVATE CONFIG_TETRA_SPEECH)
    # Calls saved on the radio: the speech decoder plays them back
    target_sources(app PRIVATE
      ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraCallRec.c)
    target_compile_definitions(app PRIVATE CONFIG_TETRA_CALLREC)
  endif()
  target_sources(app PRIVATE
    ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraSpeech.c)
endif()

# FM channels saved on the radio, after the channel list's (core/memch.h,
# stored by platform/drivers/NVM/nvmem_c62.c)
target_compile_definitions(app PRIVATE CONFIG_MEMCH)

# What is changed of a memory channel in the settings kept (core/chedits.h)
# printf without floats: __wrap_printf() in platform.c (6.7 kB of flash)
zephyr_ld_options(-Wl,--wrap=printf)

target_sources(app PRIVATE ${OPENRTX_ROOT}/openrtx/src/core/chedits.c)
target_compile_definitions(app PRIVATE CONFIG_CHEDITS)
# Channels the scan passes over (core/scan_skip.h)
target_sources(app PRIVATE ${OPENRTX_ROOT}/openrtx/src/core/scan_skip.c)
# The scan's quick look at many channels (core/scan_look.h)
target_sources(app PRIVATE ${OPENRTX_ROOT}/openrtx/src/core/scan_look.c)

# FM fast copy (CONFIG_FAST_COPY in hwconfig.h)
target_sources(app PRIVATE ${OPENRTX_ROOT}/openrtx/src/core/fast_copy.c)
target_sources(app PRIVATE ${OPENRTX_ROOT}/openrtx/src/core/tone_scan.c)
target_sources(app PRIVATE ${OPENRTX_ROOT}/openrtx/src/core/spectrum.c)
target_sources(app PRIVATE ${OPENRTX_ROOT}/openrtx/src/core/bcast.c)
target_sources(app PRIVATE ${OPENRTX_ROOT}/openrtx/src/core/replay.c)
target_sources(app PRIVATE ${OPENRTX_ROOT}/openrtx/src/core/vsc.c)
target_sources(app PRIVATE ${OPENRTX_ROOT}/openrtx/src/core/dtmf.c)
target_sources(app PRIVATE ${OPENRTX_ROOT}/openrtx/src/core/startup_sound.c)

if(C62_DMR)
  target_sources(app PRIVATE
    ${OPENRTX_ROOT}/openrtx/src/protocols/DMR/DmrFec.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/DMR/DmrDemod.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/DMR/DmrAlias.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/DMR/DmrLink.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/DMR/DmrStatus.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/DMR/DmrVoice.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/DMR/DmrSpeech.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/DMR/DmrCrypt.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/DMR/DmrTrunk.c
    ${OPENRTX_ROOT}/openrtx/src/protocols/NXDN/NxdnCrypt.c
    ${OPENRTX_ROOT}/openrtx/src/core/keyring.c
    ${OPENRTX_ROOT}/openrtx/src/rtx/OpMode_DMR.cpp)
  target_compile_definitions(app PRIVATE CONFIG_DMR_RX)
  if(C62_NXDN)
    target_sources(app PRIVATE
      ${OPENRTX_ROOT}/openrtx/src/protocols/NXDN/NxdnDemod.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/NXDN/NxdnCoding.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/NXDN/NxdnLink.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/NXDN/NxdnStatus.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/NXDN/NxdnTrunk.c
      ${OPENRTX_ROOT}/openrtx/src/rtx/OpMode_NXDN.cpp)
    target_compile_definitions(app PRIVATE CONFIG_NXDN_RX)
    if(C62_NXDN_ROAM)
      # TetraRoam.c once: with TETRA, or P25 roaming, it is there already
      if(NOT C62_TETRA AND NOT (C62_P25 AND C62_P25_ROAM))
        target_sources(app PRIVATE
          ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraRoam.c)
      endif()
      target_compile_definitions(app PRIVATE CONFIG_NXDN_ROAM)
    endif()
  endif()
  if(C62_P25)
    target_sources(app PRIVATE
      ${OPENRTX_ROOT}/openrtx/src/protocols/P25/P25Coding.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/P25/P25Demod.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/P25/P25Link.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/P25/P25P2.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/P25/P25Status.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/P25/P25Trunk.c
      ${OPENRTX_ROOT}/openrtx/src/rtx/OpMode_P25.cpp)
    target_compile_definitions(app PRIVATE CONFIG_P25_RX)
    if(C62_P25_ROAM)
      if(NOT C62_TETRA)
        target_sources(app PRIVATE
          ${OPENRTX_ROOT}/openrtx/src/protocols/TETRA/TetraRoam.c)
      endif()
      target_compile_definitions(app PRIVATE CONFIG_P25_ROAM)
    endif()
  endif()
  if(C62_DV)
    target_sources(app PRIVATE
      ${OPENRTX_ROOT}/openrtx/src/protocols/conv.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/DSTAR/DstarRx.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/YSF/YsfDemod.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/YSF/YsfLink.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/DV/DvStatus.c
      ${OPENRTX_ROOT}/openrtx/src/rtx/OpMode_DV.cpp)
    # YSF's FICH uses P25's Golay(24,12)
    if(NOT C62_P25)
      target_sources(app PRIVATE
        ${OPENRTX_ROOT}/openrtx/src/protocols/P25/P25Coding.c)
    endif()
    target_compile_definitions(app PRIVATE CONFIG_DSTAR CONFIG_YSF)
  endif()
  if(C62_DPMR)
    target_sources(app PRIVATE
      ${OPENRTX_ROOT}/openrtx/src/protocols/DPMR/DpmrCoding.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/DPMR/DpmrLink.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/DPMR/DpmrVoice.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/DPMR/DpmrStatus.c
      ${OPENRTX_ROOT}/openrtx/src/rtx/OpMode_DPMR.cpp)
    # NXDN's demodulator, with dPMR's sync words
    if(NOT C62_NXDN)
      target_sources(app PRIVATE
        ${OPENRTX_ROOT}/openrtx/src/protocols/NXDN/NxdnDemod.c)
    endif()
    # P25's Golay code
    if(NOT C62_P25 AND NOT C62_DV)
      target_sources(app PRIVATE
        ${OPENRTX_ROOT}/openrtx/src/protocols/P25/P25Coding.c)
    endif()
    target_compile_definitions(app PRIVATE CONFIG_DPMR)
  endif()
  if(C62_DMR_TX)
    target_sources(app PRIVATE
      ${OPENRTX_ROOT}/openrtx/src/protocols/DMR/DmrTx.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/DMR/DmrMod.c
      ${OPENRTX_ROOT}/openrtx/src/protocols/DMR/DmrTxVoice.c)
    if(C62_NXDN AND C62_NXDN_TX)
      target_sources(app PRIVATE
        ${OPENRTX_ROOT}/openrtx/src/protocols/NXDN/NxdnTx.c)
      target_compile_definitions(app PRIVATE CONFIG_NXDN_TX)
    endif()
    if(C62_DPMR AND C62_DPMR_TX)
      target_sources(app PRIVATE
        ${OPENRTX_ROOT}/openrtx/src/protocols/DPMR/DpmrTx.c)
      # NXDN48's modulator
      if(NOT C62_NXDN)
        target_sources(app PRIVATE
          ${OPENRTX_ROOT}/openrtx/src/protocols/NXDN/NxdnCoding.c)
      endif()
      if(NOT C62_NXDN OR NOT C62_NXDN_TX)
        target_sources(app PRIVATE
          ${OPENRTX_ROOT}/openrtx/src/protocols/NXDN/NxdnTx.c)
      endif()
      target_compile_definitions(app PRIVATE CONFIG_DPMR_TX)
    endif()
    if(C62_DV AND C62_DV_TX)
      target_sources(app PRIVATE
        ${OPENRTX_ROOT}/openrtx/src/protocols/DV/DvTx.c)
      target_compile_definitions(app PRIVATE CONFIG_DV_TX)
    endif()
    if(C62_P25 AND C62_P25_TX)
      target_sources(app PRIVATE
        ${OPENRTX_ROOT}/openrtx/src/protocols/P25/P25Mod.c
        ${OPENRTX_ROOT}/openrtx/src/protocols/P25/P25Crypt.c
        ${OPENRTX_ROOT}/openrtx/src/protocols/P25/P25Tx.c)
      target_compile_definitions(app PRIVATE CONFIG_P25_TX
        C62_P25_TX_TG=${C62_P25_TX_TG} C62_P25_TX_SRC=${C62_P25_TX_SRC}
        C62_P25_TX_NAC=${C62_P25_TX_NAC})
    endif()
    target_compile_definitions(app PRIVATE CONFIG_DMR_TX
      C62_DMR_TX_SRC=${C62_DMR_TX_SRC} C62_DMR_TX_TG=${C62_DMR_TX_TG})
    if(C62_DMR_TX_TDMA_DIRECT)
      target_compile_definitions(app PRIVATE C62_DMR_TX_TDMA_DIRECT=1)
    else()
      target_compile_definitions(app PRIVATE C62_DMR_TX_TDMA_DIRECT=0)
    endif()
    if(C62_DMR_TX_PULSED)
      target_sources(app PRIVATE
        ${OPENRTX_ROOT}/openrtx/src/protocols/DMR/DmrPulse.c
        ${OPENRTX_ROOT}/platform/drivers/baseband/txpulse_c62.c)
      target_compile_definitions(app PRIVATE CONFIG_DMR_TX_PULSED
        C62_DMR_TX_PULSE_OFFSET_US=${C62_DMR_TX_PULSE_OFFSET_US}
        C62_DMR_TX_PULSE_GUARD_US=${C62_DMR_TX_PULSE_GUARD_US})
      if(C62_DMR_TX_RAMP)
        target_compile_definitions(app PRIVATE CONFIG_DMR_TX_RAMP
          C62_DMR_TX_RAMP_US=${C62_DMR_TX_RAMP_US}
          C62_DMR_TX_RAMP_STEPS=${C62_DMR_TX_RAMP_STEPS})
      endif()
    endif()
  endif()
  if(C62_DMR_VOICE)
    # mbelib-neo's AMBE+2 decoder and the FFT it uses (lib/mbelib-neo/
    # README.OpenRTX): built for speed, its allocations and its large cache
    # in PSRAM
    set(MBELIB_NEO ${OPENRTX_ROOT}/lib/mbelib-neo)
    set(MBELIB_SOURCES
        ${MBELIB_NEO}/src/core/mbelib.c
        ${MBELIB_NEO}/src/core/mbe_voiced.c
        ${MBELIB_NEO}/src/core/mbe_pcm_convert.c
        ${MBELIB_NEO}/src/core/mbe_adaptive.c
        ${MBELIB_NEO}/src/core/mbe_subframe.c
        ${MBELIB_NEO}/src/core/mbe_unvoiced_fft.c
        ${MBELIB_NEO}/src/core/mbe_cpu.c
        ${MBELIB_NEO}/src/ambe/ambe3600x2450.c
        ${MBELIB_NEO}/src/ambe/ambe3600x2400.c
        ${MBELIB_NEO}/src/ambe/ambe_common.c
        ${MBELIB_NEO}/src/ecc/ecc.c
        ${MBELIB_NEO}/src/ecc/ecc_const.c
        ${MBELIB_NEO}/src/ecc/ecc_soft.c
        ${MBELIB_NEO}/src/ecc/ecc_soft_search.c
        ${MBELIB_NEO}/src/imbe/imbe7200x4400.c
        ${MBELIB_NEO}/pffft/src/pffft.c
        ${MBELIB_NEO}/pffft/src/pffft_common.c
        ${MBELIB_NEO}/openrtx_alloc.c
    )
    # With DMR transmit, its AMBE+2 encoder too: speech in the calls sent
    if(C62_DMR_TX)
      list(APPEND MBELIB_SOURCES
          ${MBELIB_NEO}/src/ambe/ambe3600x2450_enc.c
          ${MBELIB_NEO}/src/ambe/ambe3600x2400_enc.c
          ${MBELIB_NEO}/src/ambe/ambe_encoder.c
          ${MBELIB_NEO}/src/ambe/ambe_enc_search.c
          ${MBELIB_NEO}/src/core/mbe_encoder.c
          ${MBELIB_NEO}/src/core/mbe_speech_analysis.c
          ${MBELIB_NEO}/src/core/mbe_tone_detect.c
          ${MBELIB_NEO}/src/core/mbe_tone_fit.c)
      # With P25 transmit, the IMBE encoder too
      if(C62_P25 AND C62_P25_TX)
        list(APPEND MBELIB_SOURCES
            ${MBELIB_NEO}/src/imbe/imbe7200x4400_enc.c)
      endif()
    endif()
    # In single precision (openrtx_float.h): its doubles ran in software on
    # the single-precision FPU, 70% of the decoder's time. Not PFFFT, which
    # takes long double for its twiddles, once, and has no doubles to share
    set(MBELIB_DOUBLE_SOURCES
        ${MBELIB_NEO}/pffft/src/pffft.c
        ${MBELIB_NEO}/pffft/src/pffft_common.c
        ${MBELIB_NEO}/openrtx_alloc.c)
    set(MBELIB_FLOAT_SOURCES ${MBELIB_SOURCES})
    list(REMOVE_ITEM MBELIB_FLOAT_SOURCES ${MBELIB_DOUBLE_SOURCES})
    set_source_files_properties(${MBELIB_FLOAT_SOURCES} PROPERTIES
      COMPILE_OPTIONS
        "-include;${MBELIB_NEO}/openrtx_float.h;-fsingle-precision-constant")
    # A library of its own, so that its options apply to its sources only;
    # with the Zephyr compiler flags, as libtetra
    add_library(mbelib_neo STATIC ${MBELIB_SOURCES})
    target_compile_options(mbelib_neo PRIVATE
      $<TARGET_PROPERTY:zephyr_interface,INTERFACE_COMPILE_OPTIONS>
      -O2 -w -include ${MBELIB_NEO}/openrtx_alloc.h
      # Speed on the C62 (11 ms a frame before): fused multiply-adds, which
      # -std=c99 (ISO) leaves off, and sqrtf() as the FPU's instruction
      # rather than a call that sets errno; the last bits of rounding change
      -ffp-contract=fast -fno-math-errno)
    target_compile_definitions(mbelib_neo PRIVATE
      $<TARGET_PROPERTY:zephyr_interface,INTERFACE_COMPILE_DEFINITIONS>
      MBE_OPENRTX MBE_STATIC PFFFT_STATIC_DEFINE PFFFT_SIMD_DISABLE=1)
    target_include_directories(mbelib_neo PRIVATE
      $<TARGET_PROPERTY:zephyr_interface,INTERFACE_INCLUDE_DIRECTORIES>
      ${MBELIB_NEO}/include
      ${MBELIB_NEO}/src/internal
      ${MBELIB_NEO}/pffft/include
      ${MBELIB_NEO}/pffft/include/pffft
      ${MBELIB_NEO}/pffft/src)
    target_include_directories(mbelib_neo SYSTEM PRIVATE
      $<TARGET_PROPERTY:zephyr_interface,INTERFACE_SYSTEM_INCLUDE_DIRECTORIES>)
    target_link_libraries(app PRIVATE mbelib_neo)
    target_include_directories(app PRIVATE ${MBELIB_NEO}/include)
    target_compile_definitions(app PRIVATE MBE_STATIC)
    target_compile_definitions(app PRIVATE CONFIG_DMR_VOICE)
    if(C62_DMR_TX)
      target_compile_definitions(mbelib_neo PRIVATE MBE_OPENRTX_ENCODER)
      target_compile_definitions(app PRIVATE CONFIG_DMR_TX_VOICE)
      # Room for the IMBE encoder as well as the AMBE+2 one (37 kB each)
      if(C62_P25 AND C62_P25_TX)
        target_compile_definitions(mbelib_neo PRIVATE MBE_OPENRTX_ENCODER_P25)
      endif()
      # Room for D-STAR's AMBE encoder too
      if(C62_DV AND C62_DV_TX)
        target_compile_definitions(mbelib_neo PRIVATE MBE_OPENRTX_ENCODER_DV)
      endif()
    endif()
  endif()
endif()

# Channels and TETRA names come from the channel list image in flash
target_sources(app PRIVATE
  ${OPENRTX_ROOT}/openrtx/src/core/chlist.c
  ${OPENRTX_ROOT}/openrtx/src/core/aes.c
  ${OPENRTX_ROOT}/platform/drivers/CPS/cps_io_builtin.c)
target_compile_definitions(app PRIVATE CONFIG_CHLIST)

# Front panel programming: the channel list edited on the radio, kept in
# channel_edit_partition (core/chlist_edit.h)
target_sources(app PRIVATE
  ${OPENRTX_ROOT}/openrtx/src/core/chlist_edit.c
  ${OPENRTX_ROOT}/platform/drivers/NVM/chlist_store_c62.c)
target_compile_definitions(app PRIVATE CONFIG_CHLIST_EDIT)

if(C62_CHANNELS)
  get_filename_component(C62_CHANNELS_FILE ${C62_CHANNELS} ABSOLUTE
                         BASE_DIR ${OPENRTX_ROOT})
  if(NOT EXISTS ${C62_CHANNELS_FILE})
    message(FATAL_ERROR "C62_CHANNELS: ${C62_CHANNELS_FILE} not found")
  endif()
  set(C62_CHANNELS_BIN ${CMAKE_BINARY_DIR}/zephyr/channels.bin)
  # 0x10000: size of channel_list_partition in c62.dts
  add_custom_command(
    OUTPUT ${C62_CHANNELS_BIN}
    COMMAND ${PYTHON_EXECUTABLE} ${OPENRTX_ROOT}/scripts/chlist.py
            ${C62_CHANNELS_FILE} -o ${C62_CHANNELS_BIN} --max-size 0x10000
    DEPENDS ${C62_CHANNELS_FILE} ${OPENRTX_ROOT}/scripts/chlist.py
    COMMENT "Channel list image channels.bin")
  add_custom_target(c62_channels ALL DEPENDS ${C62_CHANNELS_BIN})
endif()

# C62_KEYS: a plain-text descrambler keyring (core/keyring.h), compiled into
# the firmware and loaded when a digital mode starts. Personal and local, like
# the channel list; unset means an empty keyring (every call passes through).
if(C62_KEYS)
  get_filename_component(C62_KEYS_FILE ${C62_KEYS} ABSOLUTE
                         BASE_DIR ${OPENRTX_ROOT})
  if(NOT EXISTS ${C62_KEYS_FILE})
    message(FATAL_ERROR "C62_KEYS: ${C62_KEYS_FILE} not found")
  endif()
  file(READ ${C62_KEYS_FILE} C62_KEYS_CONTENT)
else()
  set(C62_KEYS_CONTENT "")
endif()
configure_file(${OPENRTX_ROOT}/platform/targets/c62/c62_keys_gen.cpp.in
               ${CMAKE_CURRENT_BINARY_DIR}/c62_keys_gen.cpp @ONLY)
target_sources(app PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/c62_keys_gen.cpp)

message(STATUS "C62: wide RX ${C62_WIDE_RX}, DMR ${C62_DMR} "
               "(voice ${C62_DMR_VOICE}, tx ${C62_DMR_TX}), NXDN ${C62_NXDN} "
               "(tx ${C62_NXDN_TX}), P25 ${C62_P25}, dPMR ${C62_DPMR} "
               "(tx ${C62_DPMR_TX}), "
               "TETRA ${C62_TETRA} "
               "(speech ${C62_TETRA_SPEECH}, follow ${C62_TETRA_FOLLOW}, "
               "roam ${C62_TETRA_ROAM}), REG_43 sweep ${C62_REG43_SWEEP}, "
               "baseband dump ${C62_BASEBAND_DUMP} "
               "(${C62_BASEBAND_DUMP_BAUD} baud, format "
               "${C62_BASEBAND_DUMP_FORMAT}, burst ${C62_BASEBAND_DUMP_BURST}), "
               "channels '${C62_CHANNELS}'")

add_subdirectory(services)
zephyr_library_link_libraries(lsf_client)
zephyr_linker_sources(DATA_SECTIONS lsf_service.ld)

target_include_directories(app
  PRIVATE
    ${OPENRTX_ROOT}/platform/targets/c62
)

target_compile_definitions(app PRIVATE PLATFORM_C62)

#
# DSP firmware, flashed separately at 0x100000 (dsp_firmware partition). The
# firmware does not boot without it, and it must match the audio code, so the
# build pins one image by hash: by default it is downloaded from OpenRTX's
# lsf-zephyr-sdk, or C62_DSP_FIRMWARE (CMake or environment variable) gives a
# local copy for offline builds. Either way it ends up next to zephyr.bin.
#
set(C62_DSP_FIRMWARE_URL
    "https://raw.githubusercontent.com/OpenRTX/lsf-zephyr-sdk/2ac605527dcde3e90c814bb4175546cc7fbd36da/resources/dsp_firmware.bin")
set(C62_DSP_FIRMWARE_SHA256
    "9579b617f048c646465118f6d0b9e1b765b4d7d811ff9c8649c5754fe45a8903")
set(C62_DSP_FIRMWARE_OUT ${CMAKE_BINARY_DIR}/zephyr/dsp_firmware.bin)

if(NOT DEFINED C62_DSP_FIRMWARE AND DEFINED ENV{C62_DSP_FIRMWARE})
  set(C62_DSP_FIRMWARE $ENV{C62_DSP_FIRMWARE})
endif()

# A relative path is from the OpenRTX root. Check the hash here, as a
# mismatch in file(DOWNLOAD) stops with CMake's own error.
if(C62_DSP_FIRMWARE)
  get_filename_component(c62_dsp_local "${C62_DSP_FIRMWARE}" ABSOLUTE
                         BASE_DIR "${OPENRTX_ROOT}")
  if(EXISTS "${c62_dsp_local}")
    file(SHA256 "${c62_dsp_local}" c62_dsp_local_sha256)
  endif()
  if(NOT "${c62_dsp_local_sha256}" STREQUAL "${C62_DSP_FIRMWARE_SHA256}")
    message(FATAL_ERROR "C62_DSP_FIRMWARE ${c62_dsp_local} is missing or is "
                        "not the pinned DSP firmware (sha256 "
                        "${C62_DSP_FIRMWARE_SHA256}).")
  endif()
  configure_file("${c62_dsp_local}" "${C62_DSP_FIRMWARE_OUT}" COPYONLY)
else()
  # Skipped when the file is already there with the expected hash. GitHub
  # refuses a download now and then: some more tries, further and further
  # apart. The hash is checked here, as a mismatch in file(DOWNLOAD) stops.
  foreach(c62_dsp_wait 0 5 15 30 60)
    set(c62_dsp_sha256 "")
    if(EXISTS "${C62_DSP_FIRMWARE_OUT}")
      file(SHA256 "${C62_DSP_FIRMWARE_OUT}" c62_dsp_sha256)
    endif()
    if("${c62_dsp_sha256}" STREQUAL "${C62_DSP_FIRMWARE_SHA256}")
      break()
    endif()
    if(c62_dsp_wait)
      message(STATUS "C62 DSP firmware: ${c62_dsp_message}, again in "
                     "${c62_dsp_wait} s")
      execute_process(COMMAND ${CMAKE_COMMAND} -E sleep ${c62_dsp_wait})
    endif()
    file(DOWNLOAD "${C62_DSP_FIRMWARE_URL}" "${C62_DSP_FIRMWARE_OUT}"
         TLS_VERIFY ON
         STATUS c62_dsp_status)
    list(GET c62_dsp_status 1 c62_dsp_message)
  endforeach()
  file(SHA256 "${C62_DSP_FIRMWARE_OUT}" c62_dsp_sha256)
  if(NOT "${c62_dsp_sha256}" STREQUAL "${C62_DSP_FIRMWARE_SHA256}")
    message(FATAL_ERROR "Could not get the C62 DSP firmware from "
                        "${C62_DSP_FIRMWARE_URL} (${c62_dsp_message}). Set "
                        "C62_DSP_FIRMWARE to a local copy with sha256 "
                        "${C62_DSP_FIRMWARE_SHA256}.")
  endif()
endif()

message(STATUS "C62 DSP firmware: ${C62_DSP_FIRMWARE_OUT}, flash at 0x100000")
