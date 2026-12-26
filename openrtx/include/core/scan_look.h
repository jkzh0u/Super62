/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The quick look of the channel scan (CONFIG_SCAN_LOOK): instead of setting
 * the whole receiver up on each channel, the rtx thread tunes through a
 * batch of them, reads the signal strength of each and stops at the first
 * with a signal. The UI then receives that channel the normal way, and the
 * squelch, the tone or a decoded call decide as before whether the scan
 * stops there. Signal strength needs no mode: FM and digital channels are
 * looked at alike, whichever mode is on.
 *
 * The VFO scan gives it a range instead of a batch (core/scan_sweep.h): the
 * rtx thread sweeps that on its own, round and round, until a signal or a
 * stop, with no waiting for the UI in between.
 */

#ifndef SCAN_LOOK_H
#define SCAN_LOOK_H

#include <stdbool.h>
#include <stdint.h>
#include "core/datatypes.h"
#include "core/scan_sweep.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Channels in a batch, at most */
#ifndef SCAN_LOOK_MAX
#define SCAN_LOOK_MAX 40
#endif
/** After the retune, before the first reading, us. The fast copy sweep and
 * the spectrum view read after 1500 us; twice that, for weak signals */
#define SCAN_LOOK_SETTLE_US 3000
/** Between two readings of a channel, us */
#define SCAN_LOOK_READ_US 1000
/** The strength comes up slowly after the retune (see scan_sweep.h): nothing
 * there only once it has had this long, ms */
#define SCAN_LOOK_RISE_MS 6
/** DMR: a radio sends bursts of 27.5 ms every 60 ms, so the channel is read
 * for longer than the gap between them (32.5 ms), ms */
#define SCAN_LOOK_TDMA_MS 36
/** About what one channel takes: retune (0.6 ms on the C62's bus), settling
 * and a reading, ms; the UI sizes the batches with it */
#define SCAN_LOOK_COST_MS 11

/** A channel to look at */
struct scanLookItem {
    uint32_t hz;  /**< Receive frequency, Hz */
    rssi_t open;  /**< A signal is one above this, dBm */
    bool wide;    /**< 25 kHz filter, else 12.5 kHz */
    bool tdma;    /**< Sent in bursts (DMR) */
};

enum scanLookVerdict {
    SCAN_LOOK_MORE,  /**< Read it again */
    SCAN_LOOK_EMPTY, /**< Nothing there: on to the next */
    SCAN_LOOK_BUSY,  /**< A signal: stop here */
};

/** The readings of one channel; all zero before the first */
struct scanLookReads {
    uint8_t n;
    uint8_t above; /**< Last readings in a row above the squelch */
};

/**
 * The next reading of a channel.
 *
 * @param r: its readings so far.
 * @param rssi: the reading, dBm.
 * @param ms: time since its first reading.
 * @param open: a signal is one above this, dBm.
 * @param tdma: sent in bursts.
 */
static inline enum scanLookVerdict
    scanLook_judge(struct scanLookReads *r, rssi_t rssi, uint32_t ms,
                   rssi_t open, bool tdma)
{
    if (r->n < UINT8_MAX)
        r->n++;
    r->above = (rssi > open) ? r->above + 1 : 0;

    /* Twice in a row: not a spike */
    if (r->above >= 2)
        return SCAN_LOOK_BUSY;

    if (tdma)
        return (ms >= SCAN_LOOK_TDMA_MS) ? SCAN_LOOK_EMPTY : SCAN_LOOK_MORE;

    if (ms < SCAN_LOOK_RISE_MS)
        return SCAN_LOOK_MORE;
    /* On the edge: rather received for a moment than missed */
    return (rssi >= open) ? SCAN_LOOK_BUSY : SCAN_LOOK_EMPTY;
}

/**
 * Look at these channels in turn (UI); a batch still going is dropped.
 *
 * @param n: how many, 1 to SCAN_LOOK_MAX.
 */
void scanLook_start(const struct scanLookItem *items, uint8_t n);

/**
 * Sweep a range until a station is found (UI): scanLook_result() then says
 * 0, and scanLook_sweepHit() where. In place of a batch or a sweep going.
 */
void scanLook_startSweep(const struct scanSweep *s);

/** @return the station the sweep stopped on, Hz (UI). */
uint32_t scanLook_sweepHit(void);

/** How strong it was there, dBm */
rssi_t scanLook_sweepLevel(void);

/** @return where the sweep is, Hz, one of its steps (UI). */
uint32_t scanLook_sweepAt(void);

/** Done looking: receive normally again (UI). */
void scanLook_stop(void);

/**
 * How the last batch went (UI).
 *
 * @param hit: the first channel with a signal, -1 for none.
 * @return false while it is still going.
 */
bool scanLook_result(int *hit);

/** @return true while the look has the receiver (rtx thread). */
bool scanLook_active(void);

/**
 * @return true while it looks and will go on: a new configuration of the
 * same mode can wait until it is over (rtx thread).
 */
bool scanLook_keeps(void);

/** The receiver is about to be set up on a channel, or in another mode, by
 * someone else (rtx thread): before that. */
void scanLook_retuned(void);

/**
 * Look for a while (rtx thread), in receive.
 *
 * @return false when not looking: receive normally.
 */
bool scanLook_run(void);

#ifdef __cplusplus
}
#endif

#endif /* SCAN_LOOK_H */
