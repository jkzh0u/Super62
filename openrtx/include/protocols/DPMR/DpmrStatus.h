/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_DPMR_STATUS_H
#define OPENRTX_DPMR_STATUS_H

#include <stdbool.h>
#include <stdint.h>
#include "protocols/DPMR/DpmrLink.h"
#include "protocols/DPMR/DpmrVoice.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * What the dPMR receive mode hears, for the UI and the PC link: the signal,
 * the call on, and the recent calls. Written by the rtx thread, read with
 * dpmr_getStatus().
 */

#define DPMR_STATUS_RECENT 8
/** A call is shown this long after it ended, ms */
#define DPMR_STATUS_HANG_MS 3000

struct dpmrStatusCall {
    struct dpmrCall call;
    enum dpmrKeyState key; /**< Of its speech, if scrambled */
    long long start;       /**< Tick the call started */
    long long last;        /**< Tick it was last heard, or ended */
    bool active;
};

struct dpmrStatus {
    bool locked;
    struct dpmrStatusCall current;
    struct dpmrStatusCall recent[DPMR_STATUS_RECENT]; /**< Newest first */
    uint8_t nRecent;
    bool recentStopped;   /**< The newest was stopped on the keypad: not shown
                             once more after it */
    uint16_t symbolError; /**< Symbol error, % of the outer level */
    bool inverted;
    uint32_t goodFrames;
    uint32_t badFrames;
    uint32_t tunedHz;
};

/** Copy the current status */
void dpmr_getStatus(struct dpmrStatus *out);

/**
 * @return the call to show: the one on, else the last one ended within
 * DPMR_STATUS_HANG_MS; NULL if none. Points into status.
 */
const struct dpmrStatusCall *dpmr_shownCall(const struct dpmrStatus *status,
                                            long long now);

/**
 * Why a call has no speech, for the screen: "Scrambled", "Wrong key",
 * "No codec", "Data"; NULL if it has.
 */
const char *dpmr_silentText(const struct dpmrStatusCall *c);

/**
 * Stop the call on (red during it): neither shown nor played until it ends.
 * A call that ended but is still shown is hidden.
 *
 * @return false if no call was on or shown.
 */
bool dpmrStatus_stopCall(long long now);

/**
 * The channel code received: calls on another are not shown or played.
 *
 * @param code: the code + 1; 0 for any.
 */
void dpmrStatus_setCode(uint8_t code);

/** @return the code received + 1, 0 for any */
uint8_t dpmrStatus_code(void);

/* For the dPMR mode */

/** Clear the status (new frequency, mode change); the recent calls stay */
void dpmrStatus_reset(uint32_t freq);

/**
 * Handle a receiver event.
 *
 * @return false for the events of a call hidden or stopped: not played.
 */
bool dpmrStatus_onEvent(const struct dpmrEvent *ev, long long now);

/** The state of the scrambled call's key */
void dpmrStatus_setKey(enum dpmrKeyState key);

/** Update the receiver's figures */
void dpmrStatus_setLink(const struct dpmrLink *l);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_DPMR_STATUS_H */
