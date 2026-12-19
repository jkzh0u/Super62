/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_TETRA_HUNT_H
#define OPENRTX_TETRA_HUNT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * TETRA hunt: finds a cell on frequencies nothing is known about, the way a
 * dedicated TETRA radio does on a cold power-on or in a new area. Cell
 * tracking (TetraRoam.h) only knows the carriers of the channel list and the
 * neighbours a cell announces; the hunt sweeps a range of frequencies.
 *
 * - TETRA_HUNT_AROUND: a span either side of a centre frequency (the network
 *   was here, or the user's channel); stops at the first cell that locks,
 *   and of the network wanted when one is given (wantMcc, wantMnc).
 * - TETRA_HUNT_ANY: every TETRA band the radio receives; tries the strongest
 *   carriers and lists the networks found, each once, strongest first.
 *
 * It runs in steps, like the roaming: measure the signal on a grid of
 * frequencies (TETRA_HUNT_STEP_HZ, one measurement a PROBE), pick the peaks,
 * measure around each peak on the TETRA raster (a carrier is on a multiple
 * of 6.25 kHz: the offsets 0, +-6.25 and +12.5 kHz from a 25 kHz channel),
 * then tune to the strongest ones in turn (TUNE) and wait for a lock and the
 * cell's network codes. The caller measures, tunes and reports back.
 */

/** Signal grid step, Hz: the receiver's 25 kHz filter is one TETRA channel */
#define TETRA_HUNT_STEP_HZ 25000u
/** The raster a carrier is on, Hz */
#define TETRA_HUNT_RASTER_HZ 6250u
/** Peaks kept to try, strongest first */
#define TETRA_HUNT_MAX_CANDIDATES 12
/** Networks listed (any hunt) */
#define TETRA_HUNT_MAX_NETS 8
/** Peaks must be at least this strong, dBm */
#define TETRA_HUNT_MIN_DBM (-100)
/** ... and this far above the average of the grid, dB */
#define TETRA_HUNT_PROMINENCE_DB 6
/** Peaks this close are one carrier: the stronger is kept, Hz */
#define TETRA_HUNT_MIN_SPACING_HZ 50000u
/** Refinement: this many raster steps either side of a peak */
#define TETRA_HUNT_REFINE_STEPS 3
/** A tuned carrier gets this long to lock and name its network, ms */
#define TETRA_HUNT_TRY_MS 9000
/** The receiver needs this long after a tune before it can lock, ms */
#define TETRA_HUNT_SETTLE_MS 2500
/** Span choices of the AROUND hunt, Hz either side of the centre */
#define TETRA_HUNT_SPAN_5 5000000u
#define TETRA_HUNT_SPAN_2 2000000u
#define TETRA_HUNT_SPAN_10 10000000u

enum tetraHuntMode {
    TETRA_HUNT_AROUND, /**< Around a centre frequency, first cell that locks */
    TETRA_HUNT_ANY,    /**< All the TETRA bands, every network listed */
};

enum tetraHuntAction {
    TETRA_HUNT_NONE,  /**< Nothing to do now, call again */
    TETRA_HUNT_PROBE, /**< Measure freq, then report tetraHunt_probed() */
    TETRA_HUNT_TUNE,  /**< Move to freq and synchronise there */
    TETRA_HUNT_DONE,  /**< Finished: tetraHunt_found() and the list */
};

struct tetraHuntStep {
    enum tetraHuntAction action;
    uint32_t freq; /**< Hz */
};

/** A network found: its strongest carrier that locked */
struct tetraHuntNet {
    uint16_t mcc;
    uint16_t mnc;
    uint32_t freq; /**< Hz */
    int16_t rssi;  /**< dBm */
};

enum tetraHuntPhase {
    TETRA_HUNT_IDLE,
    TETRA_HUNT_SWEEP,  /**< Measuring the grid */
    TETRA_HUNT_REFINE, /**< Measuring around the peaks */
    TETRA_HUNT_TRY,    /**< Tuned to a peak, waiting for the lock */
    TETRA_HUNT_FINISHED,
};

#define TETRA_HUNT_RANGES 3
#define TETRA_HUNT_REFINE_POINTS (2 * TETRA_HUNT_REFINE_STEPS + 1)

struct tetraHuntCandidate {
    uint32_t freq;
    int16_t rssi;
};

struct tetraHunt {
    enum tetraHuntPhase phase;
    enum tetraHuntMode mode;

    /* The ranges to sweep, Hz, and where in them the grid has got */
    uint32_t lo[TETRA_HUNT_RANGES];
    uint32_t hi[TETRA_HUNT_RANGES];
    uint8_t nRanges;
    uint8_t range;
    uint32_t next;       /**< Next grid frequency of the range */
    uint32_t points;     /**< Grid points in all, for progress */
    uint32_t pointsDone;

    /* The last grid points, to find a peak: [0] is the oldest */
    int16_t win[3];
    uint32_t winFreq[3];
    uint8_t nWin;
    int32_t sum;         /**< Of all grid readings, for the average */
    uint32_t count;

    struct tetraHuntCandidate cand[TETRA_HUNT_MAX_CANDIDATES];
    uint8_t nCand;
    uint8_t refining;    /**< Candidate being refined */
    uint8_t refinePoint; /**< Next point of it */
    int16_t refineRssi[TETRA_HUNT_REFINE_POINTS];
    uint32_t refineFreq[TETRA_HUNT_REFINE_POINTS];

    uint8_t trying;      /**< Candidate tuned to */
    long long tuned;     /**< When */
    bool tunePending;    /**< The TUNE step has not been handed out */

    uint16_t wantMcc;    /**< AROUND: the network wanted, 0 for any */
    uint16_t wantMnc;
    uint32_t found;      /**< AROUND: the carrier that locked, else 0 */
    struct tetraHuntNet net[TETRA_HUNT_MAX_NETS];
    uint8_t nNets;
};

/**
 * Start a hunt.
 *
 * @param h: hunt.
 * @param mode: AROUND a centre, or ANY network.
 * @param centre: AROUND: the centre, Hz; 0 (or outside the TETRA bands)
 * hunts all the bands, as ANY.
 * @param span: AROUND: Hz either side of the centre.
 * @param wantMcc: AROUND: only a cell of this network ends the hunt, 0 for
 * any.
 * @param wantMnc: ... with this network code.
 */
void tetraHunt_start(struct tetraHunt *h, enum tetraHuntMode mode,
                     uint32_t centre, uint32_t span, uint16_t wantMcc,
                     uint16_t wantMnc);

/**
 * Next step. Call repeatedly: a PROBE is answered with tetraHunt_probed()
 * before the next call.
 *
 * @param h: hunt.
 * @param now: current time, ms.
 * @param locked: the receiver is locked to a cell.
 * @param cell: the cell's network codes are known.
 * @param mcc: mobile country code of the cell, when cell.
 * @param mnc: mobile network code of the cell, when cell.
 * @param rssi: signal of the carrier tuned, dBm.
 * @return what to do.
 */
struct tetraHuntStep tetraHunt_tick(struct tetraHunt *h, long long now,
                                    bool locked, bool cell, uint16_t mcc,
                                    uint16_t mnc, int rssi);

/**
 * The signal measured for a PROBE.
 *
 * @param h: hunt.
 * @param freq: the frequency measured, Hz.
 * @param rssi: signal, dBm.
 */
void tetraHunt_probed(struct tetraHunt *h, uint32_t freq, int rssi);

/**
 * Give up now (a key was pressed, or the lock came by itself).
 *
 * @param h: hunt.
 */
void tetraHunt_stop(struct tetraHunt *h);

/** @return true while the hunt runs. */
bool tetraHunt_active(const struct tetraHunt *h);

/** @return how far the hunt has got, 0 to 100. */
uint8_t tetraHunt_percent(const struct tetraHunt *h);

/**
 * @return the carrier the AROUND hunt locked on, Hz; 0 if none (or an ANY
 * hunt).
 */
uint32_t tetraHunt_found(const struct tetraHunt *h);

/** @return the TETRA frequency band (Hz) f is in, else false. */
bool tetraHunt_inBands(uint32_t f);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_TETRA_HUNT_H */
