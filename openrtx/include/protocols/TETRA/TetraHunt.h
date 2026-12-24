/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_TETRA_HUNT_H
#define OPENRTX_TETRA_HUNT_H

#include <stdbool.h>
#include <stddef.h>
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
 * - TETRA_HUNT_RANGE: as ANY, in a range the user typed and nowhere else,
 *   inside the TETRA bands or not (tetraHunt_startRange()).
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
/** Peaks kept to try, strongest first: around a frequency, and of all
 * the bands (strong carriers that are not TETRA took all 12 in Toronto,
 * 2026-12-19: TTC's main carriers were never tried) */
#define TETRA_HUNT_MAX_CANDIDATES 20
#define TETRA_HUNT_AROUND_CANDIDATES 12
/** Cells listed (one network has several) */
#define TETRA_HUNT_MAX_NETS 12
/** Frequencies to pass over (they did not lock in a recent hunt) */
#define TETRA_HUNT_MAX_SKIP 24
/** A peak this close to one passed over is that one, Hz */
#define TETRA_HUNT_SKIP_HZ 25000u
/** Peaks must be at least this strong, dBm */
#define TETRA_HUNT_MIN_DBM (-100)
/** ... and this far above the average of the grid, dB */
#define TETRA_HUNT_PROMINENCE_DB 6
/** Peaks this close are one carrier: the stronger is kept, Hz */
#define TETRA_HUNT_MIN_SPACING_HZ 50000u
/** Refinement: this many raster steps either side of a peak */
#define TETRA_HUNT_REFINE_STEPS 3
/** A tuned carrier gets this long to lock (on the air: 0.6 to 2.6 s), ms */
#define TETRA_HUNT_LOCK_MS 3000
/** No lock there: then 6.25 kHz below and above, this long each, ms. The
 * peak of a carrier's level is flat over its 25 kHz, and the middle taken
 * lands a raster step off (423.39375 for 423.38750, 2026-12-19): further
 * than the demodulator pulls in (2.25 kHz). */
#define TETRA_HUNT_ALT_LOCK_MS 1800
/** A carrier's whole time, for the progress, ms */
#define TETRA_HUNT_CAND_MS (TETRA_HUNT_LOCK_MS + 2 * TETRA_HUNT_ALT_LOCK_MS)
/** ... and, locked, this long in all to name its network, ms */
#define TETRA_HUNT_TRY_MS 8000
/** A lock this soon after a tune is not taken, ms */
#define TETRA_HUNT_SETTLE_MS 300
/** Span choices of the AROUND hunt, Hz either side of the centre */
#define TETRA_HUNT_SPAN_5 5000000u
#define TETRA_HUNT_SPAN_2 2000000u
#define TETRA_HUNT_SPAN_10 10000000u
/** What the receiver tunes (RX_WIDE_MIN_HZ, RX_WIDE_MAX_HZ of tx_band.h),
 * the limits of a typed range, Hz */
#define TETRA_HUNT_RX_MIN_HZ 18000000u
#define TETRA_HUNT_RX_MAX_HZ 600000000u
/** The narrowest range: a carrier and quiet channels either side, for the
 * average its peak must stand above, Hz */
#define TETRA_HUNT_MIN_RANGE_HZ 100000u
/** A range this narrow tries every peak, also those that did not lock in a
 * recent hunt (tetraHunt_skip()): it has places for them, Hz */
#define TETRA_HUNT_SKIP_MIN_RANGE_HZ 5000000u
/** The width of all the TETRA bands together, Hz */
#define TETRA_HUNT_BANDS_HZ 60000000u
/** One grid measurement, for the estimate: all the bands (2400 points) took
 * 33 s on the radio (2026-12-19), ms */
#define TETRA_HUNT_POINT_MS 14

enum tetraHuntMode {
    TETRA_HUNT_AROUND, /**< Around a centre frequency, first cell that locks */
    TETRA_HUNT_ANY,    /**< All the TETRA bands, every network listed */
    TETRA_HUNT_RANGE,  /**< A typed range, every network listed */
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
/** A cell found: its network, location area and main carrier */
struct tetraHuntNet {
    uint16_t mcc;
    uint16_t mnc;
    uint32_t freq; /**< Hz */
    int16_t rssi;  /**< dBm */
    uint16_t la;   /**< Location area, 0 unknown */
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
    bool sawLock;        /**< The carrier tried has locked */
    uint8_t alt;         /**< Tried at: 0 the peak, 1 below, 2 above */
    uint32_t mainHz;     /**< The main carrier the cell tried names, 0 */
    uint16_t mainLa;     /**< ... and its location area */
    uint8_t maxCand;     /**< Peaks kept, for the mode */
    uint32_t skip[TETRA_HUNT_MAX_SKIP]; /**< Passed over */
    uint8_t nSkip;
    uint32_t failed[TETRA_HUNT_MAX_CANDIDATES]; /**< Tried, no lock */
    uint8_t nFailed;
    long long candStart; /**< When the candidate's first tune was */
    long long now;       /**< Of the last tick, for the progress */

    uint16_t wantMcc;    /**< AROUND: the network wanted, 0 for any */
    uint16_t wantMnc;
    uint32_t found;      /**< AROUND: the carrier that locked, else 0 */
    struct tetraHuntNet net[TETRA_HUNT_MAX_NETS]; /**< Cells */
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
 * Start a hunt of a range for any network. It measures from lo to hi, both
 * included (rounded inwards to the 6.25 kHz raster the carriers are on), and
 * neither measures nor tunes outside them.
 *
 * @param h: hunt.
 * @param lo, hi: the range, Hz, in either order; cut to what the receiver
 * tunes.
 */
void tetraHunt_startRange(struct tetraHunt *h, uint32_t lo, uint32_t hi);

/**
 * The range hunted for the limits typed (settings tetraHuntLo, tetraHuntHi).
 * Both: between them, whichever is the lower. One: span twice from it. None:
 * the span either side of the centre, in the centre's TETRA band if it is
 * in one. Cut to what the receiver tunes.
 *
 * @param from, to: the limits typed, Hz, 0 not set.
 * @param centre: the frequency tuned, Hz.
 * @param span: Hz either side of it.
 * @param lo, hi: the range, Hz.
 * @return false if it is narrower than TETRA_HUNT_MIN_RANGE_HZ.
 */
bool tetraHunt_range(uint32_t from, uint32_t to, uint32_t centre,
                     uint32_t span, uint32_t *lo, uint32_t *hi);

/**
 * How long a hunt of a width takes, seconds.
 *
 * @param width: Hz.
 * @param least: with no peak to try: the measurements alone.
 * @param most: about, with every place for a peak taken by a carrier that
 * is not TETRA.
 */
void tetraHunt_estimate(uint32_t width, unsigned *least, unsigned *most);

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

/**
 * The cell locked broadcast its main carrier: found and listed there, not
 * on the frequency tried (that can be a raster step off, or a secondary
 * carrier). Cleared at each tune.
 *
 * @param h: hunt.
 * @param hz: the main carrier, Hz.
 * @param la: its location area, 0 unknown.
 */
void tetraHunt_mainCarrier(struct tetraHunt *h, uint32_t hz, uint16_t la);

/**
 * Frequencies to pass over: they did not lock in a recent hunt
 * (tetraHunt_failed()), so their places go to weaker peaks.
 *
 * @param h: hunt, started (before the first tick).
 * @param freq: frequencies, Hz.
 * @param n: how many, at most TETRA_HUNT_MAX_SKIP are kept.
 */
void tetraHunt_skip(struct tetraHunt *h, const uint32_t *freq, unsigned n);

/**
 * A network known without a try: the cell the radio is locked to as the
 * hunt starts (the sweep may not take its carrier for a peak).
 *
 * @param h: hunt, started.
 * @param mcc, mnc: its network.
 * @param freq: its main carrier, Hz.
 * @param rssi: its level, dBm.
 * @param la: its location area, 0 unknown.
 */
void tetraHunt_addNet(struct tetraHunt *h, uint16_t mcc, uint16_t mnc,
                      uint32_t freq, int rssi, uint16_t la);

/** @return how far the hunt has got, 0 to 100. */
uint8_t tetraHunt_percent(const struct tetraHunt *h);

/**
 * @return the carrier the AROUND hunt locked on, Hz; 0 if none (or an ANY
 * hunt).
 */
uint32_t tetraHunt_found(const struct tetraHunt *h);

/** @return the TETRA frequency band (Hz) f is in, else false. */
bool tetraHunt_inBands(uint32_t f);

/** Cells the hunts found that are remembered (the finder's History) */
#define TETRA_HUNT_HISTORY 10

/** A cell a hunt found, remembered */
struct tetraHuntSeen {
    long long when; /**< Tick it was last found, ms */
    uint32_t freq;  /**< Its main carrier, Hz */
    uint16_t mcc;
    uint16_t mnc;
    uint16_t la;    /**< Location area, 0 unknown */
    int16_t rssi;   /**< dBm */
};

/** The cells the hunts found, newest first */
struct tetraHuntHistory {
    uint8_t n;
    struct tetraHuntSeen e[TETRA_HUNT_HISTORY];
};

/**
 * Remember a cell a hunt found: first in the list. One with the same
 * network, location area and frequency already there moves up (its level
 * and time are the new ones); when the list is full the oldest goes.
 *
 * @param h: the list, zeroed to start.
 * @param s: the cell.
 */
void tetraHunt_historyAdd(struct tetraHuntHistory *h,
                          const struct tetraHuntSeen *s);

/**
 * The country of a mobile country code (ITU-T E.212), for the screen.
 *
 * @param mcc: TETRA MCC.
 * @return a short name ("Canada", "UK"), or NULL if not in the table.
 */
const char *tetraHunt_country(uint16_t mcc);

/** Names longer than this are shown by their four-letter form */
#define TETRA_COUNTRY_SHORT_MAX 7

/**
 * The country of a network code for a small space: the name if it is
 * TETRA_COUNTRY_SHORT_MAX letters or fewer ("Canada", "UK"), else four
 * letters ("NETH", "PHIL").
 *
 * @param mcc: the mobile country code.
 * @return the name or its short form, or NULL if not in the table.
 */
const char *tetraHunt_countryShort(uint16_t mcc);

/* Bits of the hide byte of tetraHunt_cellText() (settings tetraCellHide) */
#define TETRA_CELL_HIDE_COUNTRY 0x01
#define TETRA_CELL_HIDE_NET     0x02
#define TETRA_CELL_HIDE_LA      0x04
#define TETRA_CELL_HIDE_ALL     0x07
/* Not a hide bit: the network is its code alone ("2013"), the country left
 * out, however the other bits stand. Ignored when the network is hidden. */
#define TETRA_CELL_NET_MNC      0x08

/**
 * The text of a cell for the cell line: country, network, location area,
 * each left out when its hide bit is set. "Canada 2013 LA 30"; the network
 * is the network code alone after a country shown, else "mcc-mnc"
 * ("302-2013 LA 30", "999-5 LA 3" for an unknown country). With
 * TETRA_CELL_NET_MNC the network is the network code alone and the country
 * is left out: "2013 LA 30". When all three are hidden the location area is
 * shown anyway. Always NUL terminated.
 *
 * @param mcc: the mobile country code.
 * @param mnc: the mobile network code.
 * @param la: the location area.
 * @param hide: TETRA_CELL_HIDE_* bits, and TETRA_CELL_NET_MNC.
 * @param buf: where to write the text.
 * @param len: size of buf.
 */
void tetraHunt_cellText(uint16_t mcc, uint16_t mnc, uint16_t la, uint8_t hide,
                        char *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_TETRA_HUNT_H */
