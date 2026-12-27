/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FM_DATA_H
#define FM_DATA_H

#include <stdbool.h>
#include <stdint.h>
#include "protocols/AFSK/Aprs.h"
#include "protocols/Morse/Morse.h"
#include "protocols/AFSK/Same.h"
#include "protocols/ACARS/AcarsList.h"
#include "protocols/POCSAG/Pocsag.h"
#include "protocols/SSTV/Sstv.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Data heard in FM (CONFIG_FM_DATA), and aircraft's messages in AM
 * (CONFIG_ACARS): weather alerts, APRS, pagers or pictures,
 * out of the audio that also goes to the speaker. A screen asks for one of them while it
 * is open; OpMode_FM has the receiver, on the rtx thread. The same audio is
 * what is kept to be played again.
 */
enum fmData {
    FM_DATA_NONE,
    FM_DATA_SAME,
    FM_DATA_APRS,
    FM_DATA_PAGER,
    FM_DATA_SSTV,
    FM_DATA_ACARS, /**< Aircraft, received in AM (CONFIG_ACARS) */
};

/* ---- For the UI ---- */

/** What to receive from now on */
void fmData_want(enum fmData kind);

/**
 * Keep the speaker off: APRS's packets, pagers, pictures, or a weather channel until an alert.
 * From an alert to its end it plays all the same.
 */
void fmData_setQuiet(bool quiet);

/** @return a number that changes with each alert, packet, message and end of
 * alert */
uint32_t fmData_news(void);

/**
 * The last weather alert, for as long as it holds.
 *
 * @param age: seconds since it was heard; may be NULL.
 * @return false if there is none.
 */
bool fmData_alert(struct sameAlert *alert, uint32_t *age);

/** Seen: don't show it any more, and be quiet again */
void fmData_dismiss(void);

#define FM_DATA_STATIONS 24

/**
 * An APRS station heard, the last one first.
 *
 * @param index: from 0.
 * @param age: seconds since; may be NULL.
 * @return false if there are no more.
 */
bool fmData_station(uint8_t index, struct aprsPacket *packet, uint32_t *age);

/** @return how many there are */
uint8_t fmData_stations(void);

#define FM_DATA_PAGES 24

/**
 * A pager message heard, the last one first. One that is sent again is there
 * once. They make way for APRS's stations, and those for them.
 *
 * @param index: from 0.
 * @param age: seconds since; may be NULL.
 * @param id: a number of its own, above 0; may be NULL.
 * @return false if there are no more.
 */
bool fmData_page(uint8_t index, struct pocsagPage *page, uint32_t *age,
                 uint16_t *id);

/** @return true while a transmission to pagers comes in */
bool fmData_paging(void);

#ifdef CONFIG_ACARS
/** @return true if what is wanted comes in AM */
bool fmData_wantsAm(void);

/**
 * An aircraft's message heard, the last one first. They make way for APRS's
 * stations and pager messages, and those for them.
 *
 * @param index: from 0.
 * @param note: all but the text.
 * @param age: seconds since; may be NULL.
 * @param from: where in the text to copy from, up to size - 1 of it.
 * @return false if there are no more.
 */
bool fmData_aircraft(uint8_t index, struct acarsNote *note, uint32_t *age,
                     size_t from, char *text, size_t size);

/** @return true while a message comes in */
bool fmData_acarsReceiving(void);
#endif

/**
 * The picture coming in, or the last one (CONFIG_FM_SSTV). It is in the memory
 * of the calls kept to be played again: they are gone once pictures are
 * wanted, and the picture once they aren't.
 *
 * @return NULL if there is no memory for it, or not yet.
 */
const struct sstv *fmData_sstv(void);

/* ---- For OpMode_FM ---- */

/** Take the audio, if data is wanted. @param off: something else needs it.
 * @return true after waiting for the next of it, about 30 ms. */
bool fmData_run(bool off);

/** @return whether it has the audio now */
bool fmData_running(void);

/**
 * The buffer it has the audio in, for another who takes the ADC while this
 * does not (audio_rt950.c).
 * @return FM_DATA_BUFFER samples.
 */
#define FM_DATA_BUFFER 2880
int16_t *fmData_buffer(void);

/** Keep what is heard to play it again (core/replay.h), from now on or not */
void fmData_record(bool on);

/**
 * The voice squelch (CONFIG_FM_VSC_TAP): what is received is judged from now
 * on (core/vsc.h), or not.
 *
 * @return true if it may be heard: speech, or not judged.
 */
bool fmData_speech(bool on);

/** @return true if a signal is received whose speech has not come yet */
bool fmData_waitsForSpeech(void);

/**
 * Call signs sent in Morse (CONFIG_MORSE_ID), read from the audio while the
 * FM mode says it is a channel's. To be called before fmData_run().
 *
 * @param on: listen.
 * @param hz: the frequency the audio is from.
 */
void fmData_morse(bool on, uint32_t hz);

/**
 * The call sign heard on a frequency in the last minute.
 *
 * @param id: MORSE_ID_MAX bytes.
 * @return false if there is none.
 */
bool fmData_callSign(uint32_t hz, char *id);

/** Another mode takes over the memory */
void fmData_stop(void);

/** @return true if the speaker is to stay off */
bool fmData_silent(void);

#ifdef __cplusplus
}
#endif

#endif /* FM_DATA_H */
