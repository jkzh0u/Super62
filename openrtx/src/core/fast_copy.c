/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "hwconfig.h"
#include "core/cps.h"
#include "core/fast_copy.h"
#include "core/fast_copy_sweep.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#ifdef CONFIG_TETRA_LOG
#include "protocols/TETRA/TetraLog.h"
#define FCLOG(...) tetraLog_printf(getTick(), __VA_ARGS__)
#else
#define FCLOG(...) \
    do {           \
    } while (0)
#endif

#ifdef CONFIG_FAST_COPY

/* Asked by the UI: a new session number each start */
static volatile bool requested;
static volatile uint8_t session;
static volatile uint8_t forMode;
static volatile uint32_t forHz; /* DMR: where the sweep starts, 0: none */

/* The rtx thread's state */
static uint8_t running; /* Session being run, 0 for none */
static long long since; /* Start of the current stage */
static uint32_t lastHz;
static uint32_t sumHz;  /* Of the readings counted as the same */
static uint8_t hits;
static uint16_t lastTone;
static uint8_t toneHits;
static struct fastCopyResult result;
static bool sweeping; /* DMR: searching by signal strength */
static struct fcSweep sweep;

void fastCopy_start(uint8_t mode)
{
    fastCopy_startAt(mode, 0);
}

void fastCopy_startAt(uint8_t mode, uint32_t hz)
{
    forMode = mode;
    forHz = (mode == OPMODE_DMR) ? hz : 0;
    uint8_t s = (uint8_t)(session + 1);
    session = (s == 0) ? 1 : s;
    requested = true;
}

void fastCopy_stop(void)
{
    requested = false;
}

bool fastCopy_requested(void)
{
    return requested;
}

void fastCopy_get(struct fastCopyResult *out)
{
    *out = result;
    if (!requested)
        out->state = FAST_COPY_OFF;
}

static uint32_t absDiff(uint32_t a, uint32_t b)
{
    return (a > b) ? a - b : b - a;
}

bool fastCopy_run(long long now)
{
    if (!requested) {
        if (running != 0) {
            radio_fastCopyStop();
            running = 0;
            result.state = FAST_COPY_OFF;
        }
        return false;
    }

    if (running != session) {
        running = session;
        memset(&result, 0, sizeof(result));
        result.state = FAST_COPY_FREQ;
        result.mode = forMode;
        hits = 0;
        lastHz = 0;
        since = now;
        radio_fastCopyStart();
        sweeping = (forHz != 0);
        if (sweeping) {
            /* The band the radio is on */
            const hwInfo_t *hw = platform_getHwInfo();
            uint32_t lo = (uint32_t)hw->uhf_minFreq * 1000000u;
            uint32_t hi = (uint32_t)hw->uhf_maxFreq * 1000000u;
            if (forHz < (uint32_t)hw->vhf_maxFreq * 1000000u) {
                lo = (uint32_t)hw->vhf_minFreq * 1000000u;
                hi = (uint32_t)hw->vhf_maxFreq * 1000000u;
            }
            fcSweep_init(&sweep, forHz, lo, hi, now);
            result.sweepHz = sweep.start;
            FCLOG("fastcopy: DMR sweep %lu to %lu from %lu Hz",
                  (unsigned long)lo, (unsigned long)hi,
                  (unsigned long)sweep.start);
        }
        return true;
    }

    switch (result.state) {
        case FAST_COPY_FREQ: {
            uint32_t hz;
            if (sweeping) {
                long long t0 = getTick();
                (void)t0;
                for (int k = 0; k < sweep.n; k++)
                    fcSweep_read(&sweep, k,
                                 radio_fastCopySweepRssi(sweep.hz[k],
                                                         sweep.wide));
                /* Once: how long a group takes to read (FCSWEEP_GROUP) */
                if (now - since < 100)
                    FCLOG("fastcopy: %d steps read in %d ms", (int)sweep.n,
                          (int)(getTick() - t0));
                enum fcSweepPhase was = sweep.phase;
                bool done = fcSweep_endCall(&sweep, now);
                if (was == FCSWEEP_COARSE && sweep.phase == FCSWEEP_FINE)
                    FCLOG("fastcopy: strongest %d dBm at %lu Hz",
                          (int)sweep.best, (unsigned long)sweep.bestHz);
                result.timedOut = sweep.passes > 0;
                if (sweep.n > 0)
                    result.sweepHz = sweep.hz[0];
                if (done) {
                    FCLOG("fastcopy: found %lu Hz", (unsigned long)sweep.found);
                    result.hz = sweep.found;
                    result.sweepHz = 0;
                    result.state = FAST_COPY_FOUND;
                    radio_fastCopyStop();
                }
                break;
            }
            if (!radio_fastCopyFreq(&hz)) {
                result.timedOut = (now - since) > FAST_COPY_FREQ_TIMEOUT_MS;
                break;
            }
            /* The same frequency several times in a row: not noise. The
             * digital modes' 4FSK wobbles by kHz: wider, and the mean */
            uint32_t same = (result.mode != OPMODE_FM) ?
                                FAST_COPY_SAME_DIGITAL_HZ :
                                FAST_COPY_SAME_HZ;
            if (hz != 0 && absDiff(hz, lastHz) < same) {
                hits++;
                sumHz += hz;
            } else {
                hits = 0;
                sumHz = hz;
            }
            lastHz = hz;
            if (hits + 1 < FAST_COPY_FREQ_HITS) {
                radio_fastCopyStart();
                break;
            }
            result.hz = (result.mode != OPMODE_FM) ? sumHz / (hits + 1u) : hz;
            /* Digital modes: no tone to read */
            if (result.mode != OPMODE_FM) {
                result.state = FAST_COPY_FOUND;
                radio_fastCopyStop();
                break;
            }
            result.state = FAST_COPY_TONE;
            since = now;
            toneHits = 0;
            lastTone = 0;
            radio_fastCopyTone(hz);
            break;
        }

        case FAST_COPY_TONE: {
            uint16_t tone;
            if (radio_fastCopyToneResult(&tone)) {
                /* A DCS codeword passed its check; a CTCSS tone must read
                 * the same twice */
                bool dcs = (tone & RTX_TONE_DCS) != 0;
                uint16_t d = (tone > lastTone) ? tone - lastTone :
                                                 lastTone - tone;
                if (!dcs && lastTone != 0 && d <= 20)
                    toneHits++;
                lastTone = tone;
                if (dcs || toneHits >= 1) {
                    result.toneFound = true;
                    result.tone = tone;
                    result.state = FAST_COPY_FOUND;
                    radio_fastCopyStop();
                    break;
                }
                radio_fastCopyTone(result.hz);
            }
            if (now - since > FAST_COPY_TONE_MS) {
                /* No tone: a plain carrier */
                result.state = FAST_COPY_FOUND;
                radio_fastCopyStop();
            }
            break;
        }

        default:
            break;
    }

    return true;
}

#endif /* CONFIG_FAST_COPY */
