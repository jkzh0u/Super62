/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BUSY_LOCKOUT_H
#define BUSY_LOCKOUT_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Settings > Transmit > Busy lockout: PTT (or VOX, or the computer's PTT)
 * pressed while the channel is busy does not transmit. Decided once, as it
 * is pressed: a transmission is never cut, and PTT held stays refused until
 * let go, not keying up by itself the moment the channel clears.
 */

/** After a transmission, what the receiver says is old: not busy, ms */
#define BUSY_LOCKOUT_GUARD_MS 500

struct busyLockout {
    bool keyed;       /**< PTT or VOX was down at the last call */
    bool refused;     /**< ... and is refused until let go */
    bool sent;        /**< A transmission ended at lastTx */
    long long lastTx; /**< When it last transmitted, ms */
};

/**
 * On each pass of a mode.
 *
 * @param on: the setting.
 * @param keyed: PTT or VOX asks for a transmission allowed here.
 * @param transmitting: transmitting now.
 * @param busy: the channel is in use.
 * @param now: ms.
 * @return true if it must not transmit.
 */
static inline bool busyLockout_refuses(struct busyLockout *b, bool on,
                                       bool keyed, bool transmitting,
                                       bool busy, long long now)
{
    if (transmitting) {
        b->sent = true;
        b->lastTx = now;
    }
    if (!keyed) {
        b->keyed = false;
        b->refused = false;
    } else if (!b->keyed) {
        b->keyed = true;
        b->refused = on && busy && !transmitting
                  && !(b->sent && now - b->lastTx < BUSY_LOCKOUT_GUARD_MS);
    }
    return b->refused;
}

#ifdef __cplusplus
}
#endif

#endif /* BUSY_LOCKOUT_H */
