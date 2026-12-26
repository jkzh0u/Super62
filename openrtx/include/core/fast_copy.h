/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FAST_COPY_H
#define FAST_COPY_H

#include <stdbool.h>
#include <stdint.h>
#include "core/datatypes.h"
#include "core/tone_scan.h"

#ifdef __cplusplus
extern "C" {
#endif

/** DMR: the sweep first listens this long where the radio is tuned, ms */
#define FAST_COPY_DWELL_MS 130
/** DMR search: groups read back to back in one rtx call, up to this long, ms.
 * The rtx thread sleeps and the others run between calls, about 100 ms:
 * one group a call left the search waiting more than reading. Four groups
 * of about 60 ms; the keys wait that long at most */
#define FAST_COPY_SWEEP_CALL_MS 280

/*
 * Fast copy (CONFIG_FAST_COPY): read the frequency, and the CTCSS tone or
 * DCS code, of another radio transmitting next to this one, to copy them
 * into the VFO, as the Quansheng UV-K5's frequency scan does. The UI starts
 * and stops it; the FM mode runs it on the rtx thread with the radio's
 * frequency and tone scanners (radio.h, radio_fastCopy...()).
 *
 * The frequency reading works on any signal, so DMR, NXDN and P25 use it
 * too: the UI receives in FM while it measures, and the result goes into
 * the digital mode's VFO. Those have no tone to look for.
 */

/** No stable frequency within this time: given up, ms */
#define FAST_COPY_FREQ_TIMEOUT_MS 30000
/** Time to look for a tone once the frequency is known, ms */
#define FAST_COPY_TONE_MS 3000
/** Frequency readings within this of the last one count as the same, Hz */
#define FAST_COPY_SAME_HZ 1000
/**
 * The same for the digital modes: their 4FSK moves the carrier by up to
 * +-2 kHz from one reading to the next, so the readings are far apart and
 * the frequency taken is their mean, Hz
 */
#define FAST_COPY_SAME_DIGITAL_HZ 4500
/** Readings in a row that agree before the frequency is taken */
#define FAST_COPY_FREQ_HITS 3
/**
 * P25: the counter first, as Phase 1 (continuous C4FM) reads fine with it;
 * no frequency in this time, the radio may be Phase 2 (TDMA bursts, which
 * fool the counter as DMR's do): the sweep then, ms
 */
#define FAST_COPY_P25_COUNT_MS 3000

enum fastCopyState {
    FAST_COPY_OFF,   /**< Not running */
    FAST_COPY_FREQ,  /**< Measuring the frequency */
    FAST_COPY_TONE,  /**< Frequency known, looking for a tone */
    FAST_COPY_FOUND, /**< Done: hz, and the tone if one was found */
};

struct fastCopyResult {
    enum fastCopyState state;
    uint32_t hz;      /**< Frequency measured, Hz */
    bool toneFound;   /**< A tone was found */
    uint16_t tone;    /**< In the rtx encoding: CTCSS in tenths of Hz, or a
                          DCS code with RTX_TONE_DCS (core/cps.h) */
    bool timedOut;    /**< FAST_COPY_FREQ: nothing found for a long time */
    uint8_t mode;     /**< Mode the copy is for (rtx.h OPMODE_...): FM looks
                          for a tone, the others do not */
    uint32_t sweepHz; /**< DMR: the frequency being searched, Hz
                           (core/fast_copy_sweep.h), 0 if none */
    /* DMR search: the strongest signal heard so far, and how far along */
    rssi_t bestRssi;  /**< dBm, -200 before any reading */
    uint32_t bestHz;
    uint8_t percent;  /**< Of the band searched this pass, 0 to 100 */
    bool fine;        /**< Narrowing down on bestHz */
    uint32_t lo, hi;  /**< What is searched, Hz */
    bool known;       /**< Reading the channel list's frequencies first */
};

/**
 * A measured frequency on the nearest channel: of the 2.5 kHz and 6.25 kHz
 * grids, the one it is closer to (446.00625 is on the 6.25 kHz grid,
 * 146.520 on both).
 *
 * @param hz: frequency measured, Hz.
 * @return the channel frequency, Hz.
 */
static inline uint32_t fastCopy_channel(uint32_t hz)
{
    uint32_t a = ((hz + 1250) / 2500) * 2500;
    uint32_t b = ((hz + 3125) / 6250) * 6250;
    uint32_t ea = (a > hz) ? a - hz : hz - a;
    uint32_t eb = (b > hz) ? b - hz : hz - b;
    return (eb < ea) ? b : a;
}

/**
 * Start reading a nearby radio (UI).
 *
 * @param mode: the mode the copy is for (OPMODE_FM, _DMR, _NXDN, _P25):
 * only FM looks for a tone once the frequency is known.
 */
void fastCopy_start(uint8_t mode);

/**
 * As fastCopy_start(), for DMR: its bursts fool the frequency counter, so
 * the radio is found by sweeping the band for its signal, from hz on
 * (core/fast_copy_sweep.h). P25: the counter for FAST_COPY_P25_COUNT_MS,
 * then the sweep (a Phase 2 radio).
 *
 * @param mode: the mode the copy is for.
 * @param hz: where to start sweeping (the radio's frequency), Hz.
 */
void fastCopy_startAt(uint8_t mode, uint32_t hz);

/**
 * Where to look, for the next fastCopy_start() or _startAt() (UI). The search
 * by signal strength goes through it; the counter (FM, NXDN) hears the
 * strongest signal wherever it is, and takes it only if it is in there.
 *
 * @param lo, hi: Hz; 0, 0 as before one was set: the band searched is the
 * one of the radio's frequency, and the counter takes anything.
 * @param all: all the radio receives, lo to hi: its bands first, without
 * broadcast FM.
 */
void fastCopy_setRange(uint32_t lo, uint32_t hi, bool all);

/**
 * FM tone scan (UI): the tone or code a station sends on a known frequency,
 * on the carrier squelch whatever the channel's tone squelch is. The rtx
 * thread runs it as it does a fast copy; fastCopy_stop() ends it.
 *
 * @param hz: the frequency, Hz.
 * @param sqlLevel: the squelch setting (settings.sqlLevel).
 */
void fastCopy_startTone(uint32_t hz, uint8_t sqlLevel);

/** Copy the tone scan's progress and result (UI). */
void fastCopy_getTone(struct toneScanResult *out);

/** Stop, and give the radio back to normal reception (UI). */
void fastCopy_stop(void);

/** @return true between fastCopy_start() and fastCopy_stop(). */
bool fastCopy_requested(void);

/** Copy the progress and result (UI). */
void fastCopy_get(struct fastCopyResult *out);

/**
 * For the FM mode, on each update: runs the measurement while one is
 * asked for.
 *
 * @param now: current tick, ms.
 * @return true while fast copy has the radio: the mode does nothing else,
 * and receives again normally once it returns false.
 */
bool fastCopy_run(long long now);

/**
 * For the FM mode, when it is left (another mode, power off) with fast copy
 * or the tone scan still on: the scanners off.
 */
void fastCopy_halt(void);

/*
 * DMR, once the frequency is found: the colour code read from the bursts
 * (core/fast_copy_cc.h), voted over several, only on the frequency the UI
 * reads at.
 */
struct dmrBurst;
struct fcCcResult;

/**
 * The UI reads the codes on hz (0: none): the bursts received there vote.
 *
 * @param hz: the frequency read, Hz.
 */
void fastCopy_readAt(uint32_t hz);

/**
 * For the DMR mode: each burst demodulated (rtx thread).
 *
 * @param hz: the frequency received, Hz.
 * @param b: the burst.
 */
void fastCopy_dmrBurst(uint32_t hz, const struct dmrBurst *b);

/**
 * For the DMR mode, after the bursts of a block: true once when the colour
 * code was confirmed with the polarity flipped. The mode then flips its
 * receiver's (the votes follow).
 */
bool fastCopy_dmrFlip(void);

/**
 * The colour code read on hz so far (UI).
 *
 * @param hz: the frequency read, Hz.
 * @param out: the votes; all false if none on hz.
 * @return true if out is of hz.
 */
bool fastCopy_dmrCc(uint32_t hz, struct fcCcResult *out);

#ifdef __cplusplus
}
#endif

#endif /* FAST_COPY_H */
