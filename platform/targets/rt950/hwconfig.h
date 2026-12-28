/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HWCONFIG_H
#define HWCONFIG_H

#include "drivers/baseband/BK4819.h"
#include "drivers/GPIO/gpio_at32.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Radtel RT-950 Pro. The UI is laid out on 160 x 213 and drawn at one and a
 * half times that, the 240 x 320 of the panel (core/graphics_scaled.h):
 * there is no room for a framebuffer in the 96 KB of RAM.
 */
#define CONFIG_SCREEN_WIDTH 160
#define CONFIG_SCREEN_HEIGHT 213
#define CONFIG_PIX_FMT_RGB565
#define CONFIG_GFX_SCALED
#define CONFIG_GFX_DISPLAY_LIST
#define GFX_DL_MAX 4096

#define CONFIG_SCREEN_BRIGHTNESS

/* The UI, as on the C62: see platform/targets/c62/hwconfig.h */
#define CONFIG_KEY_REPEAT
#define CONFIG_UI_MACRO_GRID
#define CONFIG_UI_FM_SCREEN
#define CONFIG_UI_STATUS_BAR
#define CONFIG_BATTERY_PERCENT_ICON
#define CONFIG_VOLUME_NOT_READ
#define CONFIG_SPLASH_NUMBER "950"
/* The start screen: a transit map with a split-flap sign */
#define CONFIG_BOOT_SPLASH_MAP
/* Screens laid out for the panel itself (ui/ui_tall.h) */
#define CONFIG_UI_TALL
/* Three levels of power, each radio's as its factory set them, not watts */
#define CONFIG_POWER_LEVELS
/* Only FM is transmitted */
#define CONFIG_FM_TX_ONLY
/* The radio's own bounds on it: radio_txMustStop() */
#define CONFIG_TX_GUARD
/* Transmit > Talk permit and Roger beep; DTMF and 1750 Hz with the keypad */
#define CONFIG_ROGER_BEEP
#define CONFIG_STARTUP_SOUND
/* Of decoded speech: FM goes from the chip to the amplifier directly */
#define CONFIG_SPK_BOOST
#define CONFIG_DTMF

/* FM */
#define CONFIG_DCS
#define CONFIG_FM_SCRAMBLER
/* Voice squelch: the received audio is judged in core/fm_data.c */
#define CONFIG_FM_VSC
#define CONFIG_FM_VSC_TAP
#define CONFIG_SCAN
#define CONFIG_TRIPLE_WATCH
#define CONFIG_SPECTRUM
#define CONFIG_FAST_COPY
/* In D-STAR, YSF and dPMR too, and * saves what it found as a channel */
#define CONFIG_FAST_COPY_ALL
/* The scan looks at the signal strength of many channels, and receives the
 * ones with a signal only (core/scan_look.h) */
#define CONFIG_SCAN_LOOK
/* The scan stays this much longer on a DMR signal for its call */
#define SCAN_DMR_LOCKED_MS 700
/* ... and in all, on a signal in D-STAR */
#define SCAN_DSTAR_MS 1600

/* The SI4732: broadcast FM, AM and short wave */
#define CONFIG_BCAST_FM
#define CONFIG_BCAST_AM
/* With a personal update file: radio_rt950.cpp */
#define CONFIG_BCAST_SSB

/* Menu > Weather: the weather channels of the US and Canada */
#define CONFIG_WEATHER
/* A frequency typed in the airband turns AM on */
#define CONFIG_AIRBAND_AM
/* Dual and Triple-Watch: B and C can be channels too, and one that the other
 * BK4829 receives is listened to all the time (radio_together()) */
#define CONFIG_SIDES
/* Its alerts, and Menu > APRS: data heard in FM (core/fm_data.h) */
#define CONFIG_FM_DATA
/* Call signs that repeaters send in Morse (protocols/Morse) */
#define CONFIG_MORSE_ID
/* Menu > Tools > Fox hunt (ui/default/ui_fox.c) */
#define CONFIG_FOX_HUNT
/* And Menu > Pictures: SSTV, with the extra memory */
#define CONFIG_FM_SSTV
/* And Menu > Aircraft: ACARS messages, received in AM */
#define CONFIG_ACARS
/* No saving of pictures (CONFIG_SAVED_PICTURES, and CONFIG_SSTV_TX to send
 * them) or of calls (CONFIG_REPLAY_SAVED): there is no room for them in the
 * SPI flash that Radtel's firmware does not use (rt950_flash.h) */

/* Settings > Custom Keys: A/B/C (P1), the lower side key (P2) and V/M */
#define CONFIG_PROG_KEYS
#define CONFIG_P1_KEY

/* The GPS module on USART3 (gps_rt950.c) */
#define CONFIG_GPS
/* The time: no clock runs with the radio off, the GPS sets it after each
 * start (platform.c) */
#define CONFIG_RTC
#define CONFIG_GPS_CLOCK

/* The console on a computer, over the cable or Bluetooth (pclink_rt950.c),
 * and Settings > General > Bluetooth */
#define CONFIG_PCLINK_POLL
#define CONFIG_BLUETOOTH

/* Menu > Satellites: passes and Doppler (core/satpass.h), and Menu > Tools
 * > Nearby: the channels closest by; both with where channels and orbits are
 * kept (core/places.h, core/satstore.h) */
#define CONFIG_SATELLITES
#define CONFIG_NEARBY
#define CONFIG_PLACES
/* Positions of channel list channels (core/chlist.h, chlist_place()) */
#define CONFIG_CHLIST_PLACES

/* Menu > Self test (selftest_rt950.c) */
#define CONFIG_SELFTEST

/* DMR receive: who is calling; the speech with the extra memory */
#define CONFIG_DMR_RX
#define CONFIG_DMR_VOICE
/*
 * Built in, but only there on a radio with the extra memory turned on
 * (extra_ram_rt950.c): what is in these sections is in it.
 */
#define CONFIG_EXTRA_RAM
#define CONFIG_DMR_SECTION ".bss.extra"
#define CONFIG_NXDN_RX
#define CONFIG_NXDN_ROAM
#define CONFIG_P25_RX
#define CONFIG_P25_ROAM
#define CONFIG_DSTAR
#define CONFIG_YSF
#define CONFIG_DPMR
/* The calls heard played again, with the extra memory */
#define CONFIG_REPLAY
#define CONFIG_REPLAY_COMPACT
#define CONFIG_REPLAY_SECTION ".bss.extra"
#define CONFIG_REPLAY_PLAYER_SECTION ".bss.extra.player"
/* The board takes the lows off what is received */
#define CONFIG_DMR_RESTORE
/* One digital mode runs at a time: their receivers share the same RAM, and
 * so do lists only the UI fills in and reads at once (rt950.ld) */
#define CONFIG_MODE_SECTION(mode) \
    __attribute__((section(".bss.mode." mode)))
/* The talk permit tones, made just before they are played: FM's */
#define CONFIG_PERMIT_SECTION CONFIG_MODE_SECTION("fm")
#define CONFIG_PERMIT_SAMPLES 2100
#define CONFIG_UI_SCRATCH_SECTION(name) \
    __attribute__((section(".bss.scratch." name)))

#ifdef CONFIG_TETRA
/*
 * TETRA receive (make TETRA=0 leaves it out): Super62's receiver, less
 * what the RAM has no room for: no decryption, and direct mode only with the
 * extra memory.
 */
#define CONFIG_TETRA_SPEECH
#define CONFIG_TETRA_FOLLOW
#define CONFIG_TETRA_ROAM
#define CONFIG_TETRA_DMO_EXTRA __attribute__((section(".bss.extra")))
/* The board and the chip take the lows and highs off what is received */
#define CONFIG_TETRA_RESTORE
/* Tunes out what is left of the carrier's offset */
#define CONFIG_TETRA_AFC
#endif

/* Settings and channels saved on the radio */
#define CONFIG_MEMCH
#define CONFIG_MEMCH_MENU
#define TETRA_MESSAGES_KEPT 14 /* 152 bytes each */
#define CONFIG_MEMZONE /* Zones of them, made on the radio */
#define CONFIG_NVM_SAVE_ON_CHANGE
#define CONFIG_SETTINGS_NR_GAP

#define CONFIG_BAT_LIION
#define CONFIG_BAT_NCELLS 2

/* Transmitting without PTT, by the level the board measures itself */
#define CONFIG_VOX
#define CONFIG_VOX_TAP

/* Threads on stacks set aside at build time (core/threads.c) */
#define CONFIG_STATIC_STACKS

/*
 * The two BK4829s, on one bit-banged bus. They are close to the BK4819: its
 * driver works them. Each has its own bands (radio_rt950.cpp).
 */
extern const struct BK4819 rt950_vhf; /* 64 to 300 MHz */
extern const struct BK4819 rt950_uhf; /* From 300 MHz, and below 64 MHz */

#ifdef __cplusplus
extern "C" {
#endif

/* Start both */
void rt950_radioInit(void);

/* Keys turned since the last call: detents, clockwise positive */
int rt950_knobTurns(void);

/* The GPS: take what has arrived, every ms; characters since power on */
void rt950_gpsTick(void);
uint32_t rt950_gpsHeard(void);

/* The serial ports to a computer (serial_rt950.c) */
enum rt950Serial { SERIAL_CABLE, SERIAL_BLUETOOTH, SERIAL_PORTS };

/* A port on at a rate, or off. The Bluetooth module's power goes with it */
void rt950_serialStart(enum rt950Serial port, uint32_t baud);
void rt950_serialStop(enum rt950Serial port);

/* The next character received; 0 for a damaged one, -1 for none */
int rt950_serialRead(enum rt950Serial port);

/* Send a packet, which stays the caller's again once the port is not busy.
 * Seven bits at a time with the top bit set, after the link's magic
 * (pclink_c62.h). Over the cable at once, over Bluetooth in bursts */
void rt950_serialSend(enum rt950Serial port, const uint8_t *data, size_t len);
bool rt950_serialBusy(void);
/* Drop what is being sent */
void rt950_serialReset(void);

/* Bluetooth: go on sending, at most so many characters */
void rt950_serialBurst(enum rt950Serial port, size_t max);
/* @return true once they are all out on the line */
bool rt950_serialIdle(enum rt950Serial port);

/* The cable: there is sound to send. Its handler asks pclink_rt950.c for
 * the packets, in between the others */
void rt950_serialWake(void);
#define CABLE_BAUD 115200
/* The cable's port for another sender, polled, at any rate: the console
 * neither sends nor hears on it until it is back */
void rt950_cableLend(bool lent);
const uint8_t *pclink_audioNext(size_t *len);
void pclink_audioSent(void);

/* Keys pressed from the computer: held together for a time, or the knob
 * turned (clockwise positive) */
void rt950_pressKeys(uint32_t keys, uint32_t ms);
void rt950_turnKnob(int turns);
/* Keys from the computer are, or just were, down: they must not transmit */
bool rt950_keysRemote(void);

/* The FM audio received handed to pclink_pushSample() while wanted; call it
 * every few ms */
void rt950_tapPoll(bool wanted);

/* Transmitting: the interrupt that stops it if all else hangs, every ms; the
 * microphone's peak, 0 to 255; and the speaker kept off meanwhile */
void rt950_txTick(void);
uint8_t rt950_micLevel(void);
void rt950_audioSending(bool on);
/** A speaker microphone is in the side socket, or not */
void rt950_speakerMic(bool in);
/** DAC channel 1 to the transmitter's modulation, or back */
void rt950_dataLine(bool on);
/* PTT of what is plugged in at the side is pressed */
bool platform_plugPtt(void);
/* A computer is on that socket, not a microphone: no PTT from there any more */
void rt950_plugIsComputer(void);
/* A console is connected, over the cable or Bluetooth */
bool rt950_computerOn(void);

/* Speaker amplifier on for received audio or for a beep */
void rt950_amplifier(bool rx, bool beep);
bool rt950_amplifierOn(void);

/* TETRA's audio into the converter, turned down when it clips */
bool rt950_tetraQuieter(void);
uint8_t rt950_tetraGain(void);
void rt950_tetraRegs(uint16_t regs[4]);

/* A recording of TETRA's raw input (tetrarec_rt950.c) */
#define CONFIG_TETRA_RECORD 1
enum tetraRecState {
    REC_IDLE,
    REC_ERASING,
    REC_RECORDING,
    REC_SAVED,
    REC_SENDING,
    REC_SENT,
    REC_NONE, /* Nothing recorded to send */
    REC_FAILED,
};
void tetraRec_ask(uint8_t what); /* 1 record, 2 send */
void tetraRec_cancel(void);
enum tetraRecState tetraRec_state(uint8_t *percent);
/* For the receiver's loop: true while erasing or sending */
bool tetraRec_step(uint32_t freq, int32_t rssi);
/* A block of samples, or NULL for one lost: true while recording */
bool tetraRec_add(const int16_t *samples, size_t len);

/* Where the application ends in the flash, and what is after the image */
#define RT950_APP_END 0x080F0000u
const void *rt950_appended(size_t *room);

/* VOX: whether the microphone hears a voice loud enough for a level (core/
 * vox.h), -1 while that can't be told; and whether one is plugged in, which
 * VOX does not take */
int8_t platform_voxLoud(uint8_t level, bool keyed);
bool platform_micPlugged(void);

#ifdef __cplusplus
}
#endif

#endif /* HWCONFIG_H */
