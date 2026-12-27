/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>
#include "hwconfig.h"
#include "core/cps.h"
#include "core/fast_copy.h"
#include "core/fast_copy_sweep.h"
#ifdef CONFIG_DMR_RX
#include "core/fast_copy_cc.h"
#endif
#ifdef CONFIG_CHLIST
#include "core/chlist.h"
#endif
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
static volatile uint32_t forHz; /* DMR, P25: where a sweep starts, 0: none */
static volatile uint32_t forLo, forHi; /* Where to look; 0, 0: not said */
static volatile bool forAll;
static volatile uint32_t toneHz; /* A tone scan there, 0: a fast copy */
static volatile uint8_t toneSql;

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
static bool dwell;    /* The sweep first listens where the radio is tuned */
static uint32_t lastFound; /* The last DMR search's result, read first next */
static long long lastLog;
static struct fcSweep sweep;
/* All frequencies: the pieces, the one searched, and times through them all */
static struct fcSpan spans[FCSWEEP_SPANS];
static uint8_t nSpans, span;
static uint16_t spanPass;
static bool spanBegun; /* The known frequencies are read */

/* Tone scan: the time the scanner needs for a reading (the UV-K5 waits 210
 * ms between two), and to give the signal strength; none in the last: again
 * from scratch */
#define TONE_READ_MS 210
#define TONE_RSSI_MS 50
#define TONE_REARM_MS 2000
static struct toneScan tones;
static long long armedAt;

void fastCopy_start(uint8_t mode)
{
    fastCopy_startAt(mode, 0);
}

void fastCopy_startAt(uint8_t mode, uint32_t hz)
{
    forMode = mode;
    forHz = ((mode == OPMODE_DMR) || (mode == OPMODE_P25)) ? hz : 0;
    toneHz = 0;
    uint8_t s = (uint8_t)(session + 1);
    session = (s == 0) ? 1 : s;
    requested = true;
}

void fastCopy_setRange(uint32_t lo, uint32_t hi, bool all)
{
    forLo = lo;
    forHi = hi;
    forAll = all;
}

void fastCopy_startTone(uint32_t hz, uint8_t sqlLevel)
{
    toneHz = hz;
    toneSql = sqlLevel;
    uint8_t s = (uint8_t)(session + 1);
    session = (s == 0) ? 1 : s;
    requested = true;
}

void fastCopy_getTone(struct toneScanResult *out)
{
    *out = tones.r;
    /* Not begun yet: the last scan's */
    if (!requested || running != session) {
        memset(out, 0, sizeof(*out));
        out->rssi = -127;
    }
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

/** All frequencies: the piece `span` next. It follows the known frequencies,
 * wherever they are, then each piece the one before */
static void spanStart(long long now)
{
    if (nSpans == 0)
        return;
    fcSweep_initPass(&sweep, forHz, spans[span].lo, spans[span].hi, spanPass,
                     now);
    FCLOG("fastcopy: %lu to %lu Hz", (unsigned long)spans[span].lo,
          (unsigned long)spans[span].hi);
}

/** After a call of the sweep: on to the next piece when one is over */
static void spanNext(long long now)
{
    if (nSpans == 0 || sweep.phase == FCSWEEP_DONE)
        return;
    if (!spanBegun) {
        spanBegun = (sweep.phase == FCSWEEP_COARSE);
        if (spanBegun)
            spanStart(now);
        return;
    }
    if (sweep.passes == spanPass)
        return;
    if (++span == nSpans) {
        span = 0;
        spanPass++;
    }
    spanStart(now);
}

/** How far a search has got, percent */
static uint8_t donePercent(void)
{
    uint8_t p = fcSweep_percent(&sweep);
    if (nSpans == 0 || (sweep.phase == FCSWEEP_LIST && !sweep.hot))
        return p;
    uint32_t done = 0, all = 0;
    for (uint8_t k = 0; k < nSpans; k++) {
        uint32_t khz = (spans[k].hi - spans[k].lo) / 1000u;
        all += khz;
        if (k < span)
            done += khz;
        else if (k == span)
            done += khz / 100u * p;
    }
    return (uint8_t)(done / (all / 100u + 1u));
}

/** Search by signal strength, in the band of forHz, from it on */
static void sweepStart(long long now)
{
    const hwInfo_t *hw = platform_getHwInfo();
    uint32_t lo = (uint32_t)hw->uhf_minFreq * 1000000u;
    uint32_t hi = (uint32_t)hw->uhf_maxFreq * 1000000u;
    if (forHz < (uint32_t)hw->vhf_maxFreq * 1000000u) {
        lo = (uint32_t)hw->vhf_minFreq * 1000000u;
        hi = (uint32_t)hw->vhf_maxFreq * 1000000u;
    }
    nSpans = 0;
    if (forHi != 0) {
        lo = forLo;
        hi = forHi;
    }
    if (forAll && forHi != 0) {
        const struct fcSpan bands[2] = {
            { (uint32_t)hw->vhf_minFreq * 1000000u,
              (uint32_t)hw->vhf_maxFreq * 1000000u },
            { (uint32_t)hw->uhf_minFreq * 1000000u,
              (uint32_t)hw->uhf_maxFreq * 1000000u },
        };
        nSpans = fcSpans_all(spans, forHz, lo, hi, bands);
        span = 0;
        spanPass = 0;
    }
    sweeping = true;
    /* Tuned outside the range: its edge is no place to listen first, a radio
     * close by is heard there too, far off its frequency */
    dwell = (forHz >= lo) && (forHz <= hi);
    radio_sweepPriority(true);
    lastLog = now;
    fcSweep_init(&sweep, forHz, lo, hi, now);
    /* The frequencies a radio near this one is most likely on: the last
     * one found, the list's DMR channels, then its other channels */
    if (lastFound != 0)
        fcSweep_addKnown(&sweep, lastFound);
    if (dwell)
        fcSweep_addKnown(&sweep, forHz);
#ifdef CONFIG_CHLIST
    for (int pass = 0; pass < 2; pass++) {
        size_t n = chlist_channelCount();
        for (size_t i = 0; i < n; i++) {
            struct chlistChannel c;
            if (!chlist_channel(i, &c))
                continue;
            if ((pass == 0) == (c.mode == OPMODE_DMR))
                fcSweep_addKnown(&sweep, c.rxHz);
        }
    }
#endif
    spanBegun = (sweep.nList == 0);
    if (spanBegun)
        spanStart(now);
    fcSweep_startList(&sweep, now);
    FCLOG("fastcopy: %u known frequencies first", (unsigned)sweep.nList);
    result.sweepHz = sweep.start;
    result.lo = lo;
    result.hi = hi;
    result.timedOut = false;
    FCLOG("fastcopy: sweep %lu to %lu from %lu Hz", (unsigned long)lo,
          (unsigned long)hi, (unsigned long)sweep.start);
}

#ifdef CONFIG_DMR_RX
/* The colour code read once the frequency is found: the rtx thread votes,
 * the UI reads the packed result (fcCc_pack()) with its frequency */
static volatile uint32_t readHz; /* Set by the UI, 0 for none */
static struct fcCc ccReader;
static uint32_t ccHz;            /* The frequency the votes are of */
static bool ccFlip;
static volatile uint32_t ccWord, ccWordHz;

void fastCopy_readAt(uint32_t hz)
{
    readHz = hz;
}

static void ccPublish(void)
{
    struct fcCcResult r;
    fcCc_result(&ccReader, &r);
    uint32_t w = fcCc_pack(&r);
    if (w == ccWord)
        return;
    ccWord = w;
    FCLOG("fastcopy: CC %u, %u votes, %u for others%s%s", (unsigned)r.cc,
          (unsigned)r.votes, (unsigned)r.others,
          r.flipped ? ", polarity flipped" : "",
          r.confirmed ? ", confirmed" : "");
}

void fastCopy_dmrBurst(uint32_t hz, const struct dmrBurst *b)
{
    if (hz == 0 || hz != readHz)
        return;
    if (hz != ccHz) {
        ccWordHz = 0;
        ccWord = 0;
        fcCc_reset(&ccReader);
        ccHz = hz;
        ccFlip = false;
        ccWordHz = hz;
    }
    fcCc_burst(&ccReader, b);
    struct fcCcResult r;
    fcCc_result(&ccReader, &r);
    if (r.confirmed && r.flipped)
        ccFlip = true;
    ccPublish();
}

bool fastCopy_dmrFlip(void)
{
    if (!ccFlip)
        return false;
    ccFlip = false;
    fcCc_flipped(&ccReader);
    ccPublish();
    return true;
}

bool fastCopy_dmrCc(uint32_t hz, struct fcCcResult *out)
{
    uint32_t h = ccWordHz;
    uint32_t w = ccWord;
    if (hz == 0 || h != hz || ccWordHz != h) {
        memset(out, 0, sizeof(*out));
        return false;
    }
    fcCc_unpack(w, out);
    return true;
}
#else
void fastCopy_readAt(uint32_t hz)
{
    (void)hz;
}
#endif

static uint32_t absDiff(uint32_t a, uint32_t b)
{
    return (a > b) ? a - b : b - a;
}

void fastCopy_halt(void)
{
    if (running == 0)
        return;
    radio_fastCopyStop();
    radio_sweepPriority(false);
    running = 0;
    result.state = FAST_COPY_OFF;
}

/** A tone scan's turn: the signal strength, and a reading when it is due */
static void toneRun(long long now)
{
    if (running != session) {
        radio_sweepPriority(false);
        toneScan_init(&tones, toneSql, now);
        radio_toneScanStart(toneHz);
        armedAt = now;
        running = session;
        FCLOG("tonescan: %lu Hz, squelch %d dBm", (unsigned long)toneHz,
              (int)tones.squelch);
        return;
    }
    /* Right after arming, the receiver has just been turned on again */
    if (toneScan_done(&tones) || now - armedAt < TONE_RSSI_MS)
        return;

    bool arm = toneScan_rssi(&tones, radio_getRssi(), now);
    uint16_t ctcss = 0;
    uint32_t cw = 0;
    bool dcs = false;
    if (!arm && now - armedAt >= TONE_READ_MS) {
        arm = radio_toneScanRead(&ctcss, &dcs, &cw);
        if (arm) {
            FCLOG("tonescan: ctcss %u, dcs %s%06lx, rssi %d", (unsigned)ctcss,
                  dcs ? "" : "none ", (unsigned long)cw, (int)tones.r.rssi);
            toneScan_reading(&tones, ctcss, dcs, cw);
        }
    }
    if (toneScan_done(&tones)) {
        FCLOG("tonescan: done, %d, tone %u, code %u", (int)tones.r.phase,
              (unsigned)tones.r.tone, (unsigned)tones.r.index);
        return;
    }
    if (arm || now - armedAt >= TONE_REARM_MS) {
        radio_toneScanArm(toneHz);
        armedAt = now;
    }
}

bool fastCopy_run(long long now)
{
    if (!requested) {
        if (running != 0) {
            radio_fastCopyStop();
            radio_sweepPriority(false);
            running = 0;
            result.state = FAST_COPY_OFF;
        }
        return false;
    }

    if (toneHz != 0) {
        toneRun(now);
        return true;
    }

    if (running != session) {
        running = session;
        memset(&result, 0, sizeof(result));
        result.bestRssi = -200;
        result.state = FAST_COPY_FREQ;
        result.mode = forMode;
        hits = 0;
        lastHz = 0;
        since = now;
        radio_sweepPriority(false);
        radio_fastCopyStart();
        sweeping = false;
        /* DMR: the sweep at once; P25 after the counter (below) */
        if ((forHz != 0) && (forMode == OPMODE_DMR))
            sweepStart(now);
        return true;
    }

    switch (result.state) {
        case FAST_COPY_FREQ: {
            uint32_t hz;
            if (sweeping && dwell) {
                /*
                 * First where this radio is tuned, the other one most often
                 * there or near: two DMR frames without retuning, then the
                 * fine sweep around it if it is heard
                 */
                dwell = false;
                rssi_t m = -200, low = 0, first = 0;
                unsigned reads = 0;
                long long t0 = getTick();
                do {
                    rssi_t r = radio_fastCopySweepRssi(sweep.start, true);
                    if (reads == 0)
                        first = low = r; /* Read right after the retune */
                    if (r > m)
                        m = r;
                    if (r < low)
                        low = r;
                    reads++;
                } while (getTick() - t0 < FAST_COPY_DWELL_MS);
                FCLOG("fastcopy: %d dBm where tuned, %lu Hz (%u reads, "
                      "first %d, lowest %d)", (int)m,
                      (unsigned long)sweep.start, reads, (int)first, (int)low);
                result.bestRssi = m;
                result.bestHz = sweep.start;
                if (m >= FCSWEEP_MIN_RSSI) {
                    result.fine = true;
                    sweep.best = m;
                    sweep.bestHz = sweep.start;
                    fcSweep_startFine(&sweep, getTick());
                }
                break;
            }
            if (sweeping) {
                /*
                 * Each group over and over until its time is up: each step
                 * read every few ms, so inside every burst. Read once a call
                 * (the rtx thread sleeps 10 ms or more between), a step
                 * could fall in the gaps every time and be passed by. Groups
                 * back to back, up to FAST_COPY_SWEEP_CALL_MS a call: the
                 * time between calls is lost to the search.
                 */
                long long c0 = getTick();
                bool done = false;
                for (;;) {
                    long long t0 = getTick();
                    unsigned rounds = 0;
                    fcSweep_beginCall(&sweep, t0);
                    do {
                        for (int k = 0; k < sweep.n; k++)
                            fcSweep_read(&sweep, k,
                                         radio_fastCopySweepRssi(sweep.hz[k],
                                                                 sweep.wide));
                        rounds++;
                    } while (getTick() - sweep.since < FCSWEEP_GROUP_MS);
                    now = getTick();
                    /* Once: how long a round of the group takes */
                    if (now - since < 300)
                        FCLOG("fastcopy: %d steps, %u rounds in %d ms",
                              (int)sweep.n, rounds, (int)(now - t0));
                    /* A group with a signal in it: each step's strength, to
                     * see how far either side of a radio it is heard (how
                     * wide the coarse steps could be) */
                    {
                        rssi_t gm = -200;
                        for (int k = 0; k < sweep.n; k++)
                            if (sweep.max[k] > gm)
                                gm = sweep.max[k];
                        if (gm >= FCSWEEP_MIN_RSSI) {
                            /* kHz:dBm of each step above the noise */
                            char line[160];
                            size_t l = 0;
                            for (int k = 0; k < sweep.n && l < 140; k++) {
                                if (sweep.max[k] < -95)
                                    continue;
                                int w = snprintf(line + l, sizeof(line) - l,
                                                 " %lu:%d",
                                                 (unsigned long)(sweep.hz[k]
                                                                 / 1000u),
                                                 (int)sweep.max[k]);
                                if (w > 0)
                                    l += (size_t)w;
                            }
                            line[(l < sizeof(line)) ? l : sizeof(line) - 1] =
                                '\0';
                            FCLOG("fastcopy: heard%s", line);
                        }
                    }
                    enum fcSweepPhase was = sweep.phase;
                    uint32_t stayed = sweep.hz[0];
                    rssi_t heard = sweep.max[0];
                    done = fcSweep_endCall(&sweep, now);
                    spanNext(now);
                    if (was == FCSWEEP_VERIFY || was == FCSWEEP_FINE)
                        FCLOG("fastcopy: stayed on %lu Hz: %d dBm%s",
                              (unsigned long)stayed, (int)heard,
                              (was == FCSWEEP_FINE) ? " (narrow)" : "");
                    if (was != FCSWEEP_FINE && sweep.phase == FCSWEEP_FINE)
                        FCLOG("fastcopy: closer look at %lu Hz (strongest "
                              "%d dBm at %lu Hz, floor %d)",
                              (unsigned long)(sweep.fineLo
                                              + FCSWEEP_FINE_SPAN_HZ),
                              (int)sweep.best, (unsigned long)sweep.bestHz,
                              (int)sweep.floor);
                    if (was == FCSWEEP_FINE && sweep.phase != FCSWEEP_FINE)
                        FCLOG("fastcopy: closer look peak %d dBm%s",
                              (int)sweep.finePeak,
                              (sweep.phase == FCSWEEP_DONE) ? ", taken" :
                                                              ", going on");
                    if (done || (getTick() - c0 + FCSWEEP_GROUP_MS
                                 > FAST_COPY_SWEEP_CALL_MS))
                        break;
                }
                /* Once a second: where it is, the strongest heard */
                if (now - lastLog >= 1000) {
                    lastLog = now;
                    FCLOG("fastcopy: %s at %lu Hz, best %d dBm at %lu Hz, "
                          "floor %d, pass %u, %u steps a group, looked at %u",
                          (sweep.phase == FCSWEEP_FINE) ? "fine" :
                          (sweep.phase == FCSWEEP_LIST) ? "known" : "coarse",
                          (unsigned long)sweep.hz[0], (int)sweep.best,
                          (unsigned long)sweep.bestHz, (int)sweep.floor,
                          (unsigned)sweep.passes, (unsigned)sweep.groupN,
                          (unsigned)sweep.nProbed);
                }
                result.timedOut = (nSpans != 0) ? spanPass > 0 :
                                                  sweep.passes > 0;
                if (sweep.n > 0 && !sweep.hot)
                    result.sweepHz = sweep.hz[0];
                result.fine = (sweep.phase == FCSWEEP_FINE)
                           || (sweep.phase == FCSWEEP_DONE);
                result.known = (sweep.phase == FCSWEEP_LIST) && !sweep.hot;
                if (sweep.best > result.bestRssi || result.bestHz == 0) {
                    result.bestRssi = sweep.best;
                    result.bestHz = sweep.bestHz;
                }
                result.percent = donePercent();
                if (done) {
                    FCLOG("fastcopy: found %lu Hz after %d ms, pass %u",
                          (unsigned long)sweep.found, (int)(now - since),
                          (unsigned)sweep.passes);
#ifdef CONFIG_TETRA_LOG
                    rssi_t up[FAST_COPY_SETTLE_N];
                    radio_fastCopySettle(sweep.found, up);
                    FCLOG("fastcopy: settles %d %d %d %d %d dBm (300 us "
                          "apart)", (int)up[0], (int)up[1], (int)up[2],
                          (int)up[3], (int)up[4]);
#endif
                    lastFound = sweep.found;
                    result.hz = sweep.found;
                    result.sweepHz = 0;
                    result.state = FAST_COPY_FOUND;
                    radio_fastCopyStop();
                    radio_sweepPriority(false);
                }
                break;
            }
            /* P25 and no frequency yet: maybe Phase 2, sweep */
            if ((forHz != 0) && (result.mode == OPMODE_P25)
                && (now - since >= FAST_COPY_P25_COUNT_MS)) {
                sweepStart(now);
                break;
            }
            if (!radio_fastCopyFreq(&hz)) {
                result.timedOut = (now - since) > FAST_COPY_FREQ_TIMEOUT_MS;
                break;
            }
            /* Not where it is looked for: another transmitter (4FSK is read
             * up to 2 kHz off) */
            if (forHi != 0 && (hz + FCSWEEP_SLACK_HZ < forLo
                               || hz > forHi + FCSWEEP_SLACK_HZ)) {
                result.timedOut = (now - since) > FAST_COPY_FREQ_TIMEOUT_MS;
                hits = 0;
                lastHz = 0;
                radio_fastCopyStart();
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
