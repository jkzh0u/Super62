/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef REPLAY_H
#define REPLAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/datetime.h"
#include "hwconfig.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Instant replay (CONFIG_REPLAY): the last REPLAY_SECONDS of what was
 * received, FM channel audio and the digital modes' speech, kept at
 * 8 kHz, and played again on request. A pause of REPLAY_GAP_MS starts a new
 * transmission, and so does another talker named by replay_setTag();
 * the last REPLAY_TRANSMISSIONS are kept, the oldest cut as the memory
 * fills up. Playback has the lowest audio priority: anything received
 * takes the speaker back.
 *
 * With CONFIG_REPLAY_SECTION the memory goes in that linker section (the
 * C62: PSRAM).
 */

#define REPLAY_RATE 8000
#define REPLAY_SECONDS 30
#define REPLAY_SAMPLES (REPLAY_RATE * REPLAY_SECONDS)
/** No sound for this long: the next sound is a new transmission, ms */
#define REPLAY_GAP_MS 700
#define REPLAY_TRANSMISSIONS 8
/** Shorter transmissions are not kept: a squelch tail, a click */
#define REPLAY_MIN_SAMPLES (REPLAY_RATE / 4)

/** What a transmission was, set by the mode receiving it (replay_setTag) */
struct replayTag {
    uint8_t mode;     /**< enum opmode; 0: not said */
    uint32_t hz;      /**< Frequency received */
    char channel[16]; /**< Channel name, empty in VFO mode; TETRA: the
                           location area's name */
    bool ids;         /**< DMR, NXDN, TETRA: src, dst and group known */
    bool group;       /**< DMR, NXDN, TETRA: group call */
    uint32_t src;     /**< DMR, NXDN, TETRA: who talked (TETRA: 0 unknown) */
    uint32_t dst;     /**< DMR, NXDN, TETRA: the group or radio called */
    char from[10];    /**< M17: the source callsign */
    char to[10];      /**< M17: the destination callsign */
};

/** A transmission kept */
struct replayInfo {
    struct replayTag tag;
    long long start;  /**< Tick it began */
    uint16_t seconds; /**< Its length, rounded up */
    bool whole;       /**< All of it still kept (the oldest is cut short) */
};

struct replayStatus {
    bool playing;
    uint8_t index;   /**< Transmission playing: 1 the last, 2 the one before */
    uint8_t count;   /**< Transmissions kept */
    uint16_t length; /**< Of the one playing, seconds */
    uint16_t played; /**< Of the one playing, seconds */
};

/**
 * Keep received audio (the rtx thread, the audio driver, the speech
 * threads). Audio of another mode than the last starts a new transmission,
 * which takes the tag set (replay_setTag()) only if it is of its mode.
 *
 * @param mode: the mode it is received in (enum opmode).
 * @param pcm: samples at REPLAY_RATE.
 * @param n: number of samples.
 */
void replay_record(uint8_t mode, const int16_t *pcm, size_t n);

/**
 * Play the last transmission; while one plays, the one before it (UI).
 */
void replay_play(void);

/**
 * Play a transmission (UI).
 *
 * @param index: 1 the last, 2 the one before...
 */
void replay_playIndex(uint8_t index);

/**
 * Say what is being received: the transmission being recorded, if one is,
 * and the next ones take this tag (the rtx thread).
 *
 * @param tag: the tag.
 */
void replay_setTag(const struct replayTag *tag);

/**
 * What a transmission kept was (UI).
 *
 * @param index: 1 the last, 2 the one before...
 * @param out: destination.
 * @return false if there is no such transmission.
 */
bool replay_info(uint8_t index, struct replayInfo *out);

#ifdef CONFIG_REPLAY_COMPACT
/*
 * For radios without the room for 30 seconds of samples (replay_compact.c):
 * the digital modes' speech is kept as it came, coded, and FM's and TETRA's
 * at 4 bits a sample, in memory the mode in use leaves free. So only the
 * calls of that mode are kept, and gone once another is chosen.
 */

/** FM's and TETRA's: this many samples each time (replay_record()) */
#define REPLAY_BLOCK 240

/** A frame of a voice coder, 20 ms of speech */
enum replayKind {
    REPLAY_SILENCE, /**< A frame too garbled to be heard */
    REPLAY_AMBE,    /**< AMBE+2's 49 bits: DMR, NXDN, YSF, dPMR, P25 */
    REPLAY_DSTAR,   /**< D-STAR's AMBE, 49 bits */
    REPLAY_IMBE,    /**< P25's, 88 bits */
};
#define REPLAY_FRAME_BYTES 11 /**< The longest, IMBE's */

/**
 * The radio's: memory a mode leaves free for as long as it is in use.
 *
 * @return NULL if there is none.
 */
void *platform_replayMemory(uint8_t mode, size_t *size);

/** Another mode takes over: forget all (rtx thread, before its enable()) */
void replay_setMode(uint8_t mode);

/** @return false if what is received can't be kept in this mode (UI) */
bool replay_possible(void);

/** Keep a frame (the thread that decodes). */
void replay_frame(uint8_t mode, enum replayKind kind, const uint8_t *bytes);

/* For the thread that decodes the AMBE and IMBE modes: it plays them too */

/** @return true if a transmission is to be played */
bool replay_asked(void);

/** Begin to play it. @return false if it is not there any more */
bool replay_begin(void);

/** Its next frame. @return false at its end, or once stopped or replaced */
bool replay_next(enum replayKind *kind, uint8_t bytes[REPLAY_FRAME_BYTES]);

/** The speaker is free again */
void replay_end(void);

#ifdef CONFIG_REPLAY_SAVED
/*
 * Calls saved as the user asks, in flash that the radio gives: they stay over
 * other modes and switching off. A call is written a little at a time, and one
 * still coming in as long as it does, so that it may be longer than what is
 * kept in memory.
 */
#define REPLAY_STORE_SECTOR 4096u
#define REPLAY_STORE_SECTORS 80u
/** To play the saved call n (0 the newest): replay_playIndex() with this */
#define REPLAY_SAVED(n) ((uint8_t)(0x80 + (n)))

enum replaySave {
    REPLAY_SAVE_STARTED, /**< Being written; nothing finished yet */
    REPLAY_SAVE_BUSY,    /**< Another is being written */
    REPLAY_SAVE_DONE,
    REPLAY_SAVE_CUT,    /**< Its beginning: no room for all, or lost */
    REPLAY_SAVE_FULL,   /**< No room: nothing saved */
    REPLAY_SAVE_FAILED, /**< Not kept any more, or the flash's fault */
};

struct replaySaved {
    struct replayTag tag;
    datetime_t when;  /**< When it was saved, UTC; month 0: not known */
    uint16_t seconds; /**< Its length, rounded up */
    bool playable;    /**< In the mode in use */
};

/** Begin to save a call kept, 1 the last (UI) */
enum replaySave replay_save(uint8_t index, const datetime_t *when);

/**
 * Write some more of the call being saved (the UI's loop, often): at most a
 * sector's erasing or 1 kB.
 *
 * @return REPLAY_SAVE_STARTED but when it ends, once.
 */
enum replaySave replay_saveStep(void);

/** @return seconds written of the call being saved, 0 if none is (UI) */
uint16_t replay_saving(void);

/** @return seconds of the mode in use that there is room for (UI) */
uint32_t replay_savedRoom(void);

/** @return how many are saved (UI) */
uint8_t replay_savedCount(void);

/** A saved call, 0 the newest. @return false if there is none (UI) */
bool replay_savedInfo(uint8_t n, struct replaySaved *out);

/** Delete it (UI) */
bool replay_savedDelete(uint8_t n);

/* The radio's: from the start of that flash */
bool replayStore_read(uint32_t at, void *data, size_t len);
bool replayStore_write(uint32_t at, const void *data, size_t len);
bool replayStore_erase(unsigned sector);
#endif
#endif

/** Stop playing (UI). */
void replay_stop(void);

/** Copy the state (UI). */
void replay_get(struct replayStatus *out);

#ifdef __cplusplus
}
#endif

#endif /* REPLAY_H */
