/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PCLINK_C62_H
#define PCLINK_C62_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * PC link: what the radio plays and what it is receiving, sent to a computer
 * over the programming cable, the console UART's TX line, between the TETRA
 * log's lines (tetra_log_c62.c sends both). A page in the browser reads it
 * with Web Serial: jkzhou.ca/projects/c62/listen.
 *
 * The DSP core writes its own debug text to the same UART, byte by byte,
 * into the middle of whatever else is being sent. All that text is ASCII,
 * so every byte of the link has its top bit set: the receiver takes the
 * bytes from 0x80 up as the link and the others as text, and the two can
 * mix freely.
 *
 * On the wire: the magic DA A5 BE C3, then the packet below with its bits
 * carried 7 to a byte (0x80 | 7 bits, least significant bits first).
 * The packet, little endian:
 *   0   u8    type: PCLINK_AUDIO or PCLINK_STATUS
 *   1   u8    version (2)
 *   2   u16   payload length n
 *   4   n     payload
 *   4+n u16   CRC-16/CCITT-FALSE over bytes 0 to 3+n
 *
 * Audio payload: u16 sequence number, u16 sample count (at most
 * PCLINK_AUDIO_SAMPLES), i16 ADPCM predictor and u8 step index before the
 * first sample, u8 flags (PCLINK_AUDIO_RESTART), then the samples as 4-bit
 * IMA ADPCM, two to a byte, the first in the low nibble. 8 kHz: what goes to
 * the speaker, before the volume.
 *
 * Status payload: ASCII "key=value" fields separated by tabs, when it
 * changes (at most four times a second) and once a second; info payload,
 * the same, once a second: see pclink_c62.c.
 *
 * Commands, computer to radio (C62_PCLINK_CMD, pclink_cmd_c62.c): ASCII
 * lines ending in LF, starting with "@". The info's "ctl" field lists the
 * modes built in when the radio takes them, and "cmds" counts the ones
 * taken.
 *   @m <F|M|T|D|N>   change mode (FM, M17, TETRA, DMR, NXDN), as the mode
 *                    key would; not while transmitting
 *   @s <key> <value> change a setting, as the menus would, saved like one
 *                    (keys and ranges: pclink_settings_c62.c)
 *   @g               send the settings packet now
 *   @v               send the whole screen again
 *   @p <1|0>         the computer's PTT: down, up (FM: its audio is sent)
 *   @a <base64>      20 ms of the computer's microphone for the
 *                    transmitter: i16 predictor, u8 step index, then 4-bit
 *                    IMA ADPCM, two samples a byte; the PTT drops by itself
 *                    0.5 s after the last one (pclink_tx_c62.c)
 *   @k <keys> [l]    press keys as if by hand, together when joined with
 *                    "+" (side+0), held long with l: 0-9 star hash green
 *                    red up down side p1 p2
 *   @d <command>     debug console (C62_PCLINK_DEBUG, pclink_debug_c62.c):
 *                    the answers are log lines starting "dbg "; "@d help"
 *                    lists the commands
 *
 * Settings payload (PCLINK_SETTINGS): "key=value" fields separated by tabs,
 * every setting built in; when asked for and when they change.
 *
 * Screen payload (PCLINK_SCREEN): the rows of the screen that changed,
 * after the speech and the texts, a few hundred bytes at a time:
 *   u8 flags (bit 0: wide runs), u8 width, u8 height, u8 palette size p,
 *   p u16 RGB565 colours, then rows: u8 row, then runs covering the row:
 *   narrow, 1 byte (colour index << 4 | length - 1, lengths 1 to 16);
 *   wide, u8 length - 1, u8 colour index.
 * Every row again every 15 s, and on "@v".
 *
 * Drawing payload (PCLINK_DRAW), sent instead of the screen packets while a
 * frame can be told as drawing calls: u16 frame, u8 part, u8 parts, then
 * that part of the frame's display list (core/graphics.h,
 * gfx_displayList()). Again when it changes, every 15 s and on "@v".
 */

#define PCLINK_AUDIO 1
#define PCLINK_STATUS 2
/** Slower facts (cell, neighbours, field test, SDS), once a second */
#define PCLINK_INFO 3
/** The radio's settings, when asked for and when they change */
#define PCLINK_SETTINGS 4
/** Rows of the screen that changed (pclink_c62.c, screenPacket()) */
#define PCLINK_SCREEN 5
/** The screen as drawing calls, a frame in parts (pclink_c62.c) */
#define PCLINK_DRAW 6
/* 7: pieces of the RT-950 Pro's screen, platform/targets/rt950/pclink_rt950.c */
#define PCLINK_VERSION 2
#define PCLINK_RATE 8000
#define PCLINK_AUDIO_SAMPLES 160
/** The audio restarts here after a pause: the receiver starts over */
#define PCLINK_AUDIO_RESTART 0x01

/**
 * Hand over one speaker sample at 8 kHz. Called by the audio worker only;
 * never blocks (a full buffer drops the sample).
 */
void pclink_pushSample(int16_t sample);

/**
 * The next bytes of the link to send, between log chunks: the rest of the
 * packet being sent, else a new one if one is due. Called by the log sender
 * only.
 *
 * @param buf: where to put them.
 * @param len: at most this many.
 * @return how many, 0 if nothing is due.
 */
size_t pclink_next(uint8_t *buf, size_t len);

/**
 * Start watching the PTT pad, which also carries the commands: call once
 * the PTT pin is set up.
 */
void pclink_padInit(void);

/**
 * @return true while the PTT pad is the PTT input; false while it takes
 * commands, the line high: the PTT is not pressed.
 */
bool pclink_pttPadIsGpio(void);

/**
 * @return the PTT button as the pad watcher reads it: pressed only when the
 * pad is held low, never a character going past on the cable.
 */
bool pclink_pttDown(void);

/**
 * Carry out the commands received. Called by the command thread only
 * (pclink_cmd_c62.c).
 */
void pclink_cmdPoll(void);

/** @return how many commands were carried out */
uint32_t pclink_commandCount(void);

/** Start the feeder of the computer's audio to the transmitter */
void pclink_txInit(void);

/** The computer's PTT: down or up */
void pclink_txKey(bool on);

/** Samples of the computer's microphone at 8 kHz, to transmit */
void pclink_txAudio(const int16_t *samples, size_t n);

/**
 * @return true while the computer's PTT is down and its audio keeps coming
 * (in a mode that transmits it).
 */
bool pclink_remotePtt(void);

/** Send the whole screen again (every row), as soon as the link is free */
void pclink_screenRefresh(void);

/** Send the settings packet as soon as the link is free */
void pclink_settingsRequest(void);

/**
 * The settings as "key=value" fields separated by tabs.
 *
 * @param buf: written here, not terminated.
 * @param cap: at most this many bytes.
 * @return how many.
 */
size_t pclink_settingsText(char *buf, size_t cap);

/**
 * Change a setting, as the menus would.
 *
 * @param key: its key.
 * @param value: the new value, as text.
 * @return false for an unknown key or a value out of range.
 */
bool pclink_settingsSet(const char *key, const char *value);

#ifdef C62_PCLINK_DEBUG
/** Carry out a debug command (the text after "@d "). Command thread only */
void pclink_debugCommand(char *cmd);

/** The automatic status, when due. Command thread only */
void pclink_debugTick(void);

/**
 * Next bytes of the debug answers. Log sender only.
 *
 * @return how many were written to buf, 0 if none.
 */
size_t pclink_debugNext(uint8_t *buf, size_t len);
#endif

#ifdef __cplusplus
}
#endif

#endif /* PCLINK_C62_H */
