/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <hwconfig.h>
#include <tetra/tetra.h>
#include "interfaces/audio.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "protocols/TETRA/TetraBurst.h"
#include "protocols/TETRA/TetraDemod.h"
#include "protocols/TETRA/TetraFilter.h"
#include "protocols/TETRA/TetraFollow.h"
#include "protocols/TETRA/TetraConfig.h"
#include "protocols/TETRA/TetraIds.h"
#include "protocols/TETRA/TetraLog.h"
#include "protocols/TETRA/TetraLogEvents.h"
#include "protocols/TETRA/TetraRestore.h"
#include "protocols/TETRA/TetraRoam.h"
#include "protocols/TETRA/TetraHunt.h"
#include "protocols/TETRA/TetraSpeech.h"
#include "protocols/TETRA/TetraStatus.h"
#include "rtx/OpMode_TETRA.hpp"
#if TETRA_ENABLE_CRYPTO
#include "core/keyring.h"
#endif
#if defined(CONFIG_TETRA_AFC) || defined(CONFIG_TETRA_RESTORE)
#include "core/state.h"
#endif

/* 30 ms per half buffer: room for libtetra's per-slot decoding */
#ifdef CONFIG_TETRA_HALF_SAMPLES
#define HALF_SAMPLES CONFIG_TETRA_HALF_SAMPLES
#else
#define HALF_SAMPLES 1440
#endif

/* On another carrier to read its signal strength: settling, then readings
 * this far apart, ms */
#define ROAM_SETTLE_MS 8
#define ROAM_READINGS 3
#define ROAM_READING_MS 3

/* Hunt for a cell (TetraHunt.h): a carrier's signal is read after this
 * settling time, the strongest of this many readings this far apart, ms */
#define HUNT_SETTLE_MS 5
#define HUNT_READINGS 2
#define HUNT_READING_MS 2
/* Measurements are taken for this long, then decoding gets its turn, ms */
#define HUNT_BATCH_MS 40
/* No cell for this long (ms): hunt by itself, unless it ended less than
 * HUNT_RETRY_MS ago */
#define HUNT_AUTO_MS 15000
#define HUNT_RETRY_MS 60000

/* Signal summary in the log this often, ms */
#define LOG_SIGNAL_MS 10000

#ifdef CONFIG_TETRA_LOG
#define TLOG(...) tetraLog_printf(getTick(), __VA_ARGS__)
#else
#define TLOG(...) \
    do {          \
    } while (0)
#endif

/* Samples dropped after starting or retuning: 0.5 s; most of it goes to
 * measuring the resting level where that is needed (TetraRestore.h) */
#ifdef CONFIG_TETRA_RESTORE
#define SETTLE_SAMPLES (TETRA_DEMOD_IN_RATE / 20)
#else
#define SETTLE_SAMPLES (TETRA_DEMOD_IN_RATE / 2)
#endif

/* Large state: static, there is only one TETRA mode. With
 * CONFIG_MODE_SECTION in the same RAM as another mode's: reset() sets it up
 * at every start */
#ifdef CONFIG_MODE_SECTION
#define MODE_RAM CONFIG_MODE_SECTION("tetra")
#else
#define MODE_RAM
#endif
static int16_t baseband[2 * HALF_SAMPLES] MODE_RAM;
static int8_t soft[TETRA_BURST_SOFT_MAX(HALF_SAMPLES)] MODE_RAM;
static struct tetraDemod demod MODE_RAM;
static struct tetra_tmo_rx tmo MODE_RAM;
#if TETRA_ENABLE_CRYPTO
/*
 * The base key for a cell, from the descrambler keyring (C62_KEYS). Known
 * key only, no key recovery: one TETRA TEA key is held, returned for every
 * cell, and libtetra derives the per-cell ECK with TB5. Decrypting traffic
 * you are not authorised to is the operator's responsibility (README).
 */
/* A TETRA TEA key entry to the libtetra key request, or false to skip it. */
static bool tetraUseKey(const struct keyringEntry *e,
                        enum tetra_tea_algorithm *algorithm,
                        uint8_t ck[TETRA_TEA_KEY_BYTES])
{
    if (e == NULL || e->proto != KEYRING_PROTO_TETRA
        || e->keyLen != TETRA_TEA_KEY_BYTES)
        return false;
    switch (e->alg) {
        case KEYRING_ALG_TEA1: *algorithm = TETRA_TEA1; break;
        case KEYRING_ALG_TEA2: *algorithm = TETRA_TEA2; break;
        case KEYRING_ALG_TEA3: *algorithm = TETRA_TEA3; break;
        default: return false;
    }
    memcpy(ck, e->key, TETRA_TEA_KEY_BYTES);
    return true;
}

static bool tetraKeyProvider(void *user,
                             const struct tetra_tmo_key_request *request,
                             enum tetra_tea_algorithm *algorithm,
                             uint8_t ck[TETRA_TEA_KEY_BYTES])
{
    (void)user;
    (void)request;
    /* A TEA key from the channel list (KEY, the channel's own or for every
     * channel) wins: it can be
     * changed by regenerating the list, no reflash. TETRA carries no key ID,
     * so the list and the keyring both use ID 0. */
    if (tetraUseKey(keyring_find(KEYRING_PROTO_TETRA, 0,
                                 state_listChannel(OPMODE_TETRA)),
                    algorithm, ck))
        return true;
    /* Otherwise any TETRA key compiled into the keyring. */
    for (size_t i = 0; i < keyring_count(); i++) {
        if (tetraUseKey(keyring_at(i), algorithm, ck))
            return true;
    }
    return false;
}
#endif

/*
 * The direct mode receiver: 30 kB, in PSRAM on the C62 (NOLOAD: cleared in
 * resetDmo()). Internal RAM is the DMR/NXDN speech decoder's stack; DMO
 * runs only while trunked mode is not locked
 */
#ifdef PLATFORM_C62
#define DMO_SECTION __attribute__((section(".psram_section")))
#elif defined(CONFIG_TETRA_DMO_EXTRA)
#define DMO_SECTION CONFIG_TETRA_DMO_EXTRA /* The RT-950 Pro's extra memory */
#else
#define DMO_SECTION
#endif
#ifndef CONFIG_TETRA_NO_DMO
static struct tetraBurst burst DMO_SECTION;
static struct tetra_dmo_rx dmo DMO_SECTION;
#ifdef CONFIG_TETRA_RESTORE
/* Clear bursts before, and when there were some more */
static uint32_t burstsSeen DMO_SECTION;
static long long burstsAt DMO_SECTION;
#endif
#endif

/** @return true if there is the memory for direct mode */
static bool dmoPossible()
{
#ifdef CONFIG_TETRA_NO_DMO
    return false;
#elif defined(CONFIG_TETRA_DMO_EXTRA)
    return platform_extraRam();
#else
    return true;
#endif
}

/** @return true while a direct mode signal decodes. */
static bool dmoLocked()
{
#ifdef CONFIG_TETRA_NO_DMO
    return false;
#else
    return dmoPossible() && tetra_dmo_locked(&dmo);
#endif
}

#ifdef CONFIG_TETRA_RESTORE
#define CONFIG_TETRA_BURST_GAIN TETRA_RESTORE_BURST_GAIN
/* Phase error of direct mode's bursts, %, when they are one */
#define DMO_ERROR_MIN 4
#define DMO_ERROR_MAX 38
#endif
#ifndef CONFIG_TETRA_BURST_GAIN
#define CONFIG_TETRA_BURST_GAIN 1.9e-5f
#endif

/*
 * Trunked (TMO) and direct mode (DMO) are told apart by what decodes: both
 * receivers run until one of them is locked, then only that one does.
 * libtetra tells the two signals apart by their system code. Once nothing
 * has passed its CRC for this long, the other receiver runs again too: the
 * channel may have changed over. (sp5wwp's c62/tetra, 2026-12-02.)
 */
#define MODE_HOLD_MS 2000
static long long tmoLastCrc, dmoLastCrc;
static uint32_t dmoCrc;
static bool tmoRuns, dmoRuns;
static volatile uint32_t updateMax; /* Longest processing of a block, ms */
static struct tetraFollow follower;
static struct tetraFilter filter;
static uint8_t filterSelection; // tetraIds_selection() applied to filter
static struct tetraRoam roam;
static uint8_t searchRequests;  // tetraStatus_searchRequests() handled
static uint8_t skipRequests;    // tetraStatus_skipRequests() handled
static uint8_t slots;           // Timeslots libtetra decodes
static rtxStatus_t *rtxCfg;     // Receiver configuration, set by update()
static long long lastGoodBlock; // Last block that passed its CRC

/*
 * Receiver watchdog. Once (2026-12-02) the baseband from the DSP went flat
 * during a followed call, the stream still running: the demodulator took
 * the still input for a perfect signal on one symbol (0% phase error, the
 * offset at pi/4), never re-acquired, and no cell decoded for 21 minutes of
 * retunes until the radio was turned off. A flat input for FLAT_RESTART_MS,
 * or nothing decoded for SILENT_RESTART_MS on a signal above SILENT_RSSI,
 * restarts the sample stream and the receiver; the next time with no
 * decode in between, the radio's receiver too.
 *
 * "Nothing decoded" counts from the last CRC, or from the user tuning: not
 * from the receiver restarts of cell tracking, which retunes every few
 * seconds while lost (2026-12-02, the second time: 60 s never came).
 */
#define FLAT_SPAN 8 /* Sample range of a block taken as flat */
#define FLAT_RESTART_MS 2000
#define SILENT_RESTART_MS 60000
#define SILENT_RSSI -95
static long long flatSince;     // First flat block of a run, 0 if none
static long long lastRestart;   // Last restart by the watchdog
static long long lastDecode;    // Last CRC, or the user tuning
static unsigned restartsSilent; // Watchdog restarts since the last CRC
/* Since the last signal log line: the largest sample, and samples near
 * full scale (clipped before or in the codec) */
#define CLIP_LEVEL 32000
static int32_t inPeak;
static uint32_t inClipped, inSamples;
#ifdef CONFIG_TETRA_RESTORE
/* The same over each second, for the test screen */
static int32_t secPeak, secSum;
static uint32_t secClipped, secSamples;
static uint8_t lastPeak, lastClip;
static uint8_t quietSeconds;
#define SMALL_SWING 8000 /* Peak to peak: well under a third of the range */
static int32_t secLo = INT16_MAX, secHi = INT16_MIN;

#ifdef CONFIG_TETRA_RESTORE
#define PROBE_SETTLE 24000 /* Samples */
#define PROBE_MEASURE 48000
static struct tetraProbe probe;
static volatile uint8_t probeAsked; /* 1: run, 2: clear */
static uint32_t probeSeen, probeLow, probeHigh;
static int64_t probeSum;

void tetra_probeStart(bool run)
{
    probeAsked = run ? 1 : 2;
}

void tetra_getProbe(struct tetraProbe *out)
{
    *out = probe;
}

/** @return true while the probe has the samples */
static bool probeRun(const int16_t *data, size_t len)
{
    const uint8_t asked = probeAsked;
    probeAsked = 0;
    if (asked != 0 && !probe.running) {
        memset(&probe, 0, sizeof(probe));
        if (asked == 1) {
            probe.running = true;
            probeSeen = probeLow = probeHigh = 0;
            probeSum = 0;
            rt950_tetraProbe(1, probe.regs);
        }
    }
    if (!probe.running)
        return false;
    for (size_t i = 0; i < len; i++, probeSeen++) {
        if (probeSeen < PROBE_SETTLE)
            continue;
        probeLow += data[i] <= -CLIP_LEVEL;
        probeHigh += data[i] >= CLIP_LEVEL;
        probeSum += data[i];
    }
    if (probeSeen < PROBE_SETTLE + PROBE_MEASURE)
        return true;
    const uint32_t n = probeSeen - PROBE_SETTLE;
    probe.step[probe.done].low = (uint8_t)(probeLow * 100u / n);
    probe.step[probe.done].high = (uint8_t)(probeHigh * 100u / n);
    probe.step[probe.done].mean = (int8_t)(probeSum / (int32_t)n * 100 / 32768);
    probe.done++;
    probeSeen = probeLow = probeHigh = 0;
    probeSum = 0;
    probe.running = probe.done < TETRA_PROBE_STEPS;
    rt950_tetraProbe(probe.running ? probe.done + 1 : 0, probe.regs);
    return true;
}
#endif
static int8_t lastMean;
#endif
static bool cellMoved; // Cell tracking moved: restart the receiver
/* A hunt tuned a carrier to try, or went back: the demodulator from
 * scratch too. It ran on the sweep's retunes, and once (2026-12-19) sat
 * pinned (0% phase error, offset +2250 Hz) through every carrier tried,
 * TTC at -76 dBm among them. */
static bool demodRestart;

#ifdef CONFIG_TETRA_FOLLOW
static uint8_t callPriority(uint32_t dst, uint32_t src, uint8_t netPriority);
static void priorityTakeover(void);
#endif

#ifdef CONFIG_TETRA_LOG
static long long lastSignalLog; // Last signal line of the log

/** A frequency for a log line; two can be used in one line */
static const char *mhz(uint32_t hz)
{
    static char buf[2][16];
    static unsigned next;

    next = (next + 1) % 2;
    return tetraLog_freq(buf[next], sizeof(buf[next]), hz);
}
#endif

/**
 * Listen where the follower says, on the serving cell or a followed call's
 * carrier: retune and select the timeslots.
 */
static void tune()
{
    struct tetraFollowTarget t = tetraFollow_target(&follower);

    if (t.freq == 0 || rtxCfg == NULL)
        return;

    if (t.slots != slots) {
        tetra_tmo_set_slots(&tmo, t.slots);
        slots = t.slots;
    }

    if (t.freq != rtxCfg->rxFrequency) {
        rtxCfg->rxFrequency = t.freq;
        radio_updateConfiguration();
        tetraStatus_setFollow(t.away ? t.freq : 0);
    }
}

/**
 * @return true while receiving a followed call's carrier, which carries
 * only that call's timeslots.
 */
static bool following()
{
#ifdef CONFIG_TETRA_FOLLOW
    return tetraFollow_target(&follower).away;
#else
    return false;
#endif
}

/**
 * Talkgroup filter: let an event through to the status, the speaker and
 * the call follower?
 */
static bool filterEvent(const struct tetra_event *ev)
{
    tetraFilter_setTime(&filter, getTick());
    switch (ev->type) {
        case TETRA_EV_CALL: {
            const struct tetra_call *c = &ev->u.call;
            return tetraFilter_call(&filter, c->call_id, c->dst_ssi, c->src_ssi,
                                    c->what == TETRA_CALL_RELEASE);
        }

        case TETRA_EV_TRAFFIC:
            return tetraFilter_traffic(&filter, ev->u.traffic.call_id,
                                       ev->u.traffic.talker_ssi, following());

        case TETRA_EV_SDS:
            return tetraFilter_sds(&filter, ev->u.sds.src_ssi,
                                   ev->u.sds.dst_ssi);

        default:
            return true;
    }
}

#ifdef CONFIG_TETRA_ROAM
/**
 * The serving cell's neighbours, as the radio tunes them: their frequency
 * plus the radio's tuning offset from the serving cell.
 */
static void onNeighbours(const struct tetra_network *nw)
{
    const struct tetra_cell *cell = tetra_tmo_cell(&tmo);
    uint32_t freq[TETRA_ROAM_MAX_NEIGHBOURS];
    unsigned n = 0;

    if (cell == NULL || !cell->have_sysinfo)
        return;

    for (unsigned i = 0; i < nw->nneighbours && n < TETRA_ROAM_MAX_NEIGHBOURS;
         i++) {
        const struct tetra_neighbour *nb = &nw->neighbour[i];

        /* Same network only */
        if ((nb->mcc != 0xffff && nb->mcc != cell->mcc)
            || (nb->mnc != 0xffff && nb->mnc != cell->mnc))
            continue;
        freq[n++] = tetraFollow_carrierFreq(roam.serving, cell->dl_freq_hz,
                                            nb->dl_freq_hz);
    }

    tetraRoam_setNeighbours(&roam, freq, n);
}

/**
 * The strongest carriers of the last measurement.
 *
 * @param out: carriers, strongest first.
 * @param max: room in out.
 * @return number of carriers in out; *total: number measured.
 */
static unsigned roamStrongest(struct tetraStatusMeasured *out, unsigned max,
                              unsigned *total)
{
    bool taken[TETRA_ROAM_MAX_CANDIDATES] = { false };
    unsigned measured = 0, n = 0;

    for (unsigned i = 0; i < roam.nCand; i++) {
        if (roam.cand[i].rssi > -32768)
            measured++;
    }

    while (n < max && n < measured) {
        int best = -1;
        for (unsigned i = 0; i < roam.nCand; i++) {
            if (!taken[i] && roam.cand[i].rssi > -32768
                && (best < 0 || roam.cand[i].rssi > roam.cand[best].rssi))
                best = (int)i;
        }
        taken[best] = true;
        out[n].freq = roam.cand[best].freq;
        out[n].rssi = roam.cand[best].rssi;
        n++;
    }

    *total = measured;
    return n;
}

#ifdef CONFIG_TETRA_LOG
/** Shown in the log of a measurement */
#define LOG_MEASURED 4

/** The strongest carriers of the last measurement */
static void roamLogMeasured(const struct tetraStatusMeasured *m, unsigned n,
                            unsigned measured)
{
    char line[120];
    size_t len = 0;
    unsigned shown = 0;

    line[0] = '\0';
    for (; shown < n && shown < LOG_MEASURED; shown++) {
        int w = snprintf(line + len, sizeof(line) - len, "%s%s %d",
                         len ? ", " : "", mhz(m[shown].freq), m[shown].rssi);
        if (w < 0 || (size_t)w >= sizeof(line) - len)
            break;
        len += (size_t)w;
    }

    TLOG("roam: measured %u: %s%s", measured, line,
         measured > shown ? ", ..." : "");
}

/** Signal strength measured for a carrier, or 0 */
static int roamRssi(uint32_t freq)
{
    for (unsigned i = 0; i < roam.nCand; i++) {
        if (roam.cand[i].freq == freq && roam.cand[i].rssi > -32768)
            return roam.cand[i].rssi;
    }

    return 0;
}

/**
 * What cell tracking just did, from its state before and after a step.
 */
static void roamLog(enum tetraRoamState before, bool measuredAll,
                    const struct tetraRoamStep *s, int rssi)
{
    enum tetraRoamState after = roam.state;

    if ((before == TETRA_ROAM_CHECK || before == TETRA_ROAM_SWEEP)
        && after != before && !measuredAll)
        TLOG("roam: measuring stopped (%s)",
             before == TETRA_ROAM_SWEEP ? "lock back" : "call or no lock");

    if (after == TETRA_ROAM_CHECK && before != TETRA_ROAM_CHECK)
        TLOG("roam: weak cell (%d dBm), measuring %u neighbours", rssi,
             roam.nCand);
    if (after == TETRA_ROAM_SWEEP && before != TETRA_ROAM_SWEEP)
        TLOG("roam: no lock, measuring %u carriers", roam.nCand);

    if (s->action == TETRA_ROAM_TUNE) {
        int level = roamRssi(s->freq);
        if (before == TETRA_ROAM_CHECK)
            TLOG("roam: move to a stronger neighbour >> %s (%d dBm)",
                 mhz(s->freq), level);
        else
            TLOG("roam: try >> %s (%d dBm)", mhz(s->freq), level);
    }

    if (after == TETRA_ROAM_PAUSE && before != TETRA_ROAM_PAUSE)
        TLOG("roam: nothing above %d dBm, waiting", TETRA_ROAM_FLOOR_DBM);
    if (before == TETRA_ROAM_TRY && after == TETRA_ROAM_LOCKED)
        TLOG("roam: locked on %s", mhz(roam.serving));
    if (before == TETRA_ROAM_SWEEP && after == TETRA_ROAM_LOCKED && measuredAll)
        TLOG("roam: staying on %s", mhz(roam.serving));
}
#endif

/**
 * Move to another cell: what was known of the last one (its calls, the
 * talkgroup filter's view of them, the receiver's state) is dropped, since
 * call numbers and carriers mean other things there. The receiver restarts
 * at the next update.
 */
static void moveCell(uint32_t freq)
{
    tetraFollow_init(&follower, freq);
    /* The calls go, a talkgroup stopped on the keypad stays stopped */
    tetraFilter_newCell(&filter);
    filterSelection = tetraIds_selection();
    tetraFilter_select(&filter, tetraIds_selectedFilter());
    tetraStatus_setTuned(freq);
    cellMoved = true;
    tune();
}

/*
 * A carrier's level for roaming: the strongest of a few readings once the
 * receiver has settled. One early reading could catch the retune or a fade
 * (fades only read low) and rank a carrier that decodes below the floor.
 */
static int roamProbeLevel(void)
{
    delayMs(ROAM_SETTLE_MS);
    int level = radio_getRssi();
    for (int i = 1; i < ROAM_READINGS; i++) {
        delayMs(ROAM_READING_MS);
        int r = radio_getRssi();
        if (r > level)
            level = r;
    }
    return level;
}

/**
 * One step of cell tracking: measure another carrier for a few
 * milliseconds, or move to another cell and synchronise there.
 */
/* The zone the carriers to search were taken from (-1: all channels) */
static int32_t roamZone = -1;
/* The carriers were taken in VFO mode: none of the channel list */
static bool roamVfo;
static void roamInit(uint32_t home);

/** VFO mode: the frequency typed in is the one wanted (settings.memChannel
 * is 0 there, the channel + 1 in memory mode) */
static bool vfoMode(void)
{
    return state.settings.memChannel == 0;
}

/** The zone in use: memory mode in a zone, else -1 (UI_MEMORY zones) */
static int32_t zoneInUse(void)
{
    return (state.bank_enabled && state.settings.memChannel != 0)
         ? (int32_t)state.bank : -1;
}

/* A direct mode channel: DMO seen on this frequency. With no constant
 * carrier, quiet is not a lost cell: no search away from it, unless asked */
static uint32_t dmoFreq;
static long long searchAskedAt = -100000;

static void roamStep()
{
    /* The zone changed on the same frequency: its carriers to search */
    if (zoneInUse() != roamZone || vfoMode() != roamVfo)
        roamInit(roam.serving != 0 ? roam.serving
                 : (rtxCfg != NULL ? rtxCfg->rxFrequency : 0));

    /*
     * While following a call, the follower owns the tuning; the receiver is
     * locked elsewhere in the cell, not lost
     */
    if (tetraFollow_target(&follower).away || rtxCfg == NULL) {
        tetraRoam_hold(&roam, getTick());
        return;
    }

    struct tetraStatus ts;
    tetra_getStatus(&ts);
    bool busy = ts.call || follower.selected;
    bool decoding = getTick() - lastGoodBlock < TETRA_ROAM_DEAF_MS;
    enum tetraRoamState before = roam.state;

    /*
     * Locked to a secondary carrier (a search found it): move to the cell's
     * main carrier, where calls are set up and followed from
     */
    const struct tetra_cell *cell = tetra_tmo_cell(&tmo);
    if (ts.sync && cell != NULL && cell->have_sysinfo) {
        uint32_t main = cell->dl_freq_hz;
        int32_t off = (int32_t)(roam.serving - main);
        /* Or a raster step off it (a hunt's peak): a lock there does not
         * hold. Not while a call is followed: that carrier is the call's. */
        bool stepOff = off != 0 && off <= TETRA_FOLLOW_MAX_TUNING_HZ
                    && off >= -TETRA_FOLLOW_MAX_TUNING_HZ
                    && !tetraFollow_target(&follower).away;
        if (off > TETRA_FOLLOW_MAX_TUNING_HZ
            || off < -TETRA_FOLLOW_MAX_TUNING_HZ || stepOff) {
            struct tetraRoamStep m = tetraRoam_mainCarrier(&roam, main,
                                                           getTick());
            if (m.action == TETRA_ROAM_TUNE) {
                if (stepOff)
                    TLOG("roam: %+ld Hz off the main carrier >> %s",
                         (long)off, mhz(main));
                else
                    TLOG("roam: on a secondary carrier, to the main "
                         "carrier >> %s",
                         mhz(main));
                moveCell(m.freq);
                return;
            }
            /* Once per main carrier: it lost the lock right after a move */
            static uint32_t heldFor;
            if (tetraRoam_mainFailed(&roam, main, getTick())) {
                if (heldFor != main) {
                    heldFor = main;
                    TLOG("roam: main carrier %s did not hold, staying on "
                         "this one",
                         mhz(main));
                }
            } else {
                heldFor = 0;
            }
        }
    }

    /* Search for the best signal, asked for on the keypad */
    if (ts.sync && ts.dmo)
        dmoFreq = rtxCfg->rxFrequency;
    if (tetraStatus_searchRequests() != searchRequests) {
        searchRequests = tetraStatus_searchRequests();
        searchAskedAt = getTick();
        tetraRoam_search(&roam, getTick());
        TLOG("roam: search asked, measuring %u carriers", roam.nCand);
        before = roam.state;
    }

    /* On a direct mode channel only a search asked for moves the radio */
    if (dmoFreq != 0 && dmoFreq == rtxCfg->rxFrequency
        && getTick() - searchAskedAt > 15000) {
        tetraRoam_hold(&roam, getTick());
        tetraStatus_setSearching(false);
        return;
    }

    int rssi = radio_getRssi();
    bool measuring = roam.state == TETRA_ROAM_CHECK
                  || roam.state == TETRA_ROAM_SWEEP;
    bool measuredAll = measuring && roam.next >= roam.nCand;
    /* This step decides on the measurement: show it, all of it */
    if (measuredAll) {
        struct tetraStatusMeasured m[TETRA_STATUS_MEASURED];
        unsigned measured;
        unsigned n = roamStrongest(m, TETRA_STATUS_MEASURED, &measured);
        tetraStatus_setMeasured(m, n);
#ifdef CONFIG_TETRA_LOG
        roamLogMeasured(m, n, measured);
#endif
    }
    struct tetraRoamStep s = tetraRoam_tick(&roam, getTick(), ts.sync, decoding,
                                            busy, rssi);

    switch (s.action) {
        case TETRA_ROAM_PROBE: {
            uint32_t back = rtxCfg->rxFrequency;
            rtxCfg->rxFrequency = s.freq;
            radio_updateConfiguration();
            int level = roamProbeLevel();
            rtxCfg->rxFrequency = back;
            radio_updateConfiguration();
            tetraRoam_probed(&roam, s.freq, level);
            break;
        }

        case TETRA_ROAM_TUNE:
            moveCell(s.freq);
            break;

        default:
            break;
    }

#ifdef CONFIG_TETRA_LOG
    roamLog(before, measuredAll, &s, rssi);
#endif
    /* In VFO with no other carrier known, the search is only the frequency
     * typed in, waiting for a lock: searching, not scanning, unless asked
     * for on the keypad */
    tetraStatus_setSearching(tetraRoam_searching(&roam)
                             && (!roamVfo || roam.nNeighbours != 0
                                 || getTick() - searchAskedAt < 15000));
    tetraStatus_setRoamState((uint8_t)roam.state);
}

/**
 * Start tracking from the configured frequency, with the TETRA channels of
 * the channel list as the carriers to search.
 */
static void roamInit(uint32_t home)
{
    channel_t ch;

    tetraRoam_init(&roam, home, getTick());
    searchRequests = tetraStatus_searchRequests();
    /*
     * In VFO mode the frequency typed in stays: no carriers of the channel
     * list to go to, only the neighbours the cell there announces (a
     * network found in VFO is still followed from cell to cell)
     */
    roamVfo = vfoMode();
    if (roamVfo) {
        roamZone = zoneInUse();
        TLOG("roam: VFO, no channel list carriers");
        return;
    }
    /* In a zone, its TETRA channels only: the radio stays in the zone */
    roamZone = zoneInUse();
    if (roamZone >= 0) {
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, (uint16_t)roamZone);
        for (uint16_t j = 0; j < bank.ch_count; j++) {
            int32_t k = cps_readBankData((uint16_t)roamZone, j);
            if (k >= 0 && cps_readChannel(&ch, (uint16_t)k) == 0
                && ch.mode == OPMODE_TETRA)
                tetraRoam_addScan(&roam, ch.rx_frequency);
        }
        TLOG("roam: zone %ld, %u carriers to search", (long)roamZone,
             roam.nCand);
        return;
    }
    for (uint16_t i = 0; cps_readChannel(&ch, i) == 0; i++) {
        if (ch.mode == OPMODE_TETRA)
            tetraRoam_addScan(&roam, ch.rx_frequency);
    }
}

/*
 * Hunt for a cell on frequencies nothing is known about (TetraHunt.h): when
 * no cell has been found for HUNT_AUTO_MS (a cold power on in another
 * area), or when asked for on the keypad, around the frequency tuned, in a
 * range typed or in every TETRA band. The hunt owns the tuning meanwhile,
 * as a search does.
 */
static struct tetraHunt hunt;
static bool huntOn;
static bool huntAny;          /* The hunt is for any network */
static uint8_t huntMode;      /* enum tetraHuntMode */
static uint32_t huntHome;     /* Where it started, to go back to */
/* Peaks that did not lock, passed over by the hunts for a while: in
 * Toronto a dozen strong carriers that are not TETRA (410-413, 384, 421,
 * 453 MHz) otherwise take every place, TTC's main carriers weaker */
#define HUNT_DEAD_MS (30 * 60 * 1000LL)
static uint32_t deadHz[TETRA_HUNT_MAX_SKIP];
static long long deadAt[TETRA_HUNT_MAX_SKIP];

/** Remember the peaks the hunt tried that did not lock */
static void huntRememberDead(void)
{
    long long now = getTick();
    for (unsigned f = 0; f < hunt.nFailed; f++) {
        uint32_t hz = hunt.failed[f];
        int slot = -1;
        for (unsigned i = 0; i < TETRA_HUNT_MAX_SKIP; i++) {
            uint32_t d = (deadHz[i] > hz) ? deadHz[i] - hz : hz - deadHz[i];
            if (deadHz[i] != 0 && d < TETRA_HUNT_SKIP_HZ) {
                slot = (int)i;
                break;
            }
        }
        if (slot < 0) {
            /* An empty place, else the oldest */
            slot = 0;
            for (unsigned i = 0; i < TETRA_HUNT_MAX_SKIP; i++) {
                if (deadHz[i] == 0) {
                    slot = (int)i;
                    break;
                }
                if (deadAt[i] < deadAt[slot])
                    slot = (int)i;
            }
            deadHz[slot] = hz;
        }
        deadAt[slot] = now;
    }
    if (hunt.nFailed != 0)
        TLOG("hunt: %u peaks that are not TETRA passed over for 30 min",
             (unsigned)hunt.nFailed);
}
static bool huntBeganLocked;  /* ... locked to a cell there */
static long long huntTuned;   /* When the carrier tried was tuned */
static uint16_t huntCellSeq;  /* Cell broadcasts heard when it was tuned */
static bool huntSeqTaken;
static uint8_t huntNetsShown;
static long long lastSync;    /* Last time locked */
static long long huntEndedAt = -HUNT_RETRY_MS;
static uint8_t huntRequestsSeen;
static uint8_t netRequestsSeen;
static uint8_t huntStopsSeen;
static uint8_t cellRequestsSeen;
static uint16_t lastMcc, lastMnc; /* Network of the last cell locked */

/** A carrier's signal for the hunt: the strongest of a few readings */
static int huntProbeLevel(void)
{
    delayMs(HUNT_SETTLE_MS);
    int level = radio_getRssi();
    for (int i = 1; i < HUNT_READINGS; i++) {
        delayMs(HUNT_READING_MS);
        int r = radio_getRssi();
        if (r > level)
            level = r;
    }
    return level;
}

static void huntPublishNets(void)
{
    struct tetraStatusNet n[TETRA_STATUS_NETS];
    unsigned count = hunt.nNets < TETRA_STATUS_NETS ? hunt.nNets
                                                    : TETRA_STATUS_NETS;
    for (unsigned i = 0; i < count; i++) {
        n[i].mcc = hunt.net[i].mcc;
        n[i].mnc = hunt.net[i].mnc;
        n[i].freq = hunt.net[i].freq;
        n[i].rssi = hunt.net[i].rssi;
        n[i].la = hunt.net[i].la;
    }
    tetraStatus_setNets(n, count);
    huntNetsShown = hunt.nNets;
}

/** What the hunt is doing, for its screen */
static void huntPublishStep(void)
{
    uint32_t hz = hunt.next;
    if (hunt.phase == TETRA_HUNT_TRY && hunt.trying < hunt.nCand)
        hz = hunt.cand[hunt.trying].freq;
    else if (hunt.phase == TETRA_HUNT_REFINE && hunt.refining < hunt.nCand)
        hz = hunt.cand[hunt.refining].freq;
    uint8_t last = hunt.nRanges ? (uint8_t)(hunt.nRanges - 1) : 0;
    tetraStatus_setHuntStep((uint8_t)hunt.phase, hunt.trying, hunt.nCand, hz,
                            hunt.lo[0], hunt.hi[last]);
}

/**
 * @param mode: enum tetraHuntMode.
 * @param from, to: RANGE: the limits typed, 0 not set.
 */
static void huntBegin(uint8_t mode, uint32_t from, uint32_t to)
{
    uint32_t centre = rtxCfg->rxFrequency;
    bool any = mode != TETRA_HUNT_AROUND;
    uint32_t lo = 0, hi = 0;

    huntHome = centre;
    huntAny = any;
    huntMode = mode;
    if (mode == TETRA_HUNT_RANGE) {
        tetraHunt_range(from, to, centre, tetraConfig_huntSpan(), &lo, &hi);
        tetraHunt_startRange(&hunt, lo, hi);
    } else {
        tetraHunt_start(&hunt, any ? TETRA_HUNT_ANY : TETRA_HUNT_AROUND,
                        any ? 0 : centre, tetraConfig_huntSpan(),
                        any ? 0 : lastMcc, any ? 0 : lastMnc);
    }

    /* Locked to a cell: its network is listed from the start, and a hunt
     * of all the networks comes back to it (it left LA 30 at -83 dBm for
     * LA 28 at -89, 2026-12-19) */
    struct tetraStatus ts;
    tetra_getStatus(&ts);
    huntBeganLocked = ts.sync && ts.cell && !ts.dmo && ts.mcc != 0;
    if (huntBeganLocked) {
        const struct tetra_cell *tc = tetra_tmo_cell(&tmo);
        uint32_t main = (tc != NULL && tc->have_sysinfo && tc->dl_freq_hz)
                      ? tc->dl_freq_hz : centre;
        /* A range: only a cell in it */
        if (mode != TETRA_HUNT_RANGE || (main >= lo && main <= hi))
            tetraHunt_addNet(&hunt, ts.mcc, ts.mnc, main, radio_getRssi(),
                             ts.sysinfo ? ts.la : 0);
    }

    /* Peaks that did not lock lately: passed over, their places to
     * weaker ones. A narrow range typed has places for all: tried again,
     * the user asked for just that. */
    uint32_t skip[TETRA_HUNT_MAX_SKIP];
    unsigned nSkip = 0;
    long long now = getTick();
    for (unsigned i = 0; i < TETRA_HUNT_MAX_SKIP; i++) {
        if (deadHz[i] != 0 && now - deadAt[i] < HUNT_DEAD_MS)
            skip[nSkip++] = deadHz[i];
    }
    if (mode != TETRA_HUNT_RANGE || hi - lo > TETRA_HUNT_SKIP_MIN_RANGE_HZ)
        tetraHunt_skip(&hunt, skip, nSkip);
    huntOn = true;
    huntTuned = 0;
    huntNetsShown = 0;
    if (any)
        tetraStatus_setNets(NULL, 0);
    tetraStatus_setHuntResult(TETRA_STATUS_HUNT_NONE, 0, 0, 0, 0);
    huntPublishStep();
    tetraStatus_setHunt(0, mode);
    tetraStatus_setSearching(true);
    if (mode == TETRA_HUNT_RANGE) {
        TLOG("hunt: any network, %lu to %lu kHz", (unsigned long)(lo / 1000),
             (unsigned long)(hi / 1000));
        return;
    }
    TLOG("hunt: %s, from %s, %u kHz either side%s",
         any ? "all TETRA bands" : "around the frequency", mhz(centre),
         (unsigned)(tetraConfig_huntSpan() / 1000),
         (!any && lastMcc != 0) ? ", this network only" : "");
}

/** The hunt ended: stay on what it found, or go back */
static void huntEnd(bool cancelled)
{
    uint32_t found = tetraHunt_found(&hunt);

    huntRememberDead();
    huntPublishNets();
    huntOn = false;
    huntEndedAt = getTick();
    tetraHunt_stop(&hunt);
    huntPublishStep();

    /* The result first: the screen shows it as the progress goes */
    uint8_t result = TETRA_STATUS_HUNT_NOTHING;
    uint32_t at = huntHome;
    uint16_t mcc = 0, mnc = 0;
    if (cancelled) {
        result = TETRA_STATUS_HUNT_STOPPED;
    } else if (found != 0) {
        result = TETRA_STATUS_HUNT_CELL;
        at = found;
        for (uint8_t i = 0; i < hunt.nNets; i++) {
            if (hunt.net[i].freq == found) {
                mcc = hunt.net[i].mcc;
                mnc = hunt.net[i].mnc;
            }
        }
    } else if (huntAny && hunt.nNets != 0) {
        result = TETRA_STATUS_HUNT_NETS;
        at = huntBeganLocked ? huntHome : hunt.net[0].freq;
        mcc = huntBeganLocked ? lastMcc : hunt.net[0].mcc;
        mnc = huntBeganLocked ? lastMnc : hunt.net[0].mnc;
    }
    tetraStatus_setHuntResult(result, at, mcc, mnc, hunt.nNets);
    tetraStatus_setHunt(TETRA_STATUS_NO_HUNT, huntMode);
    tetraStatus_setSearching(false);

    if (!cancelled && found != 0) {
        TLOG("hunt: found a cell on %s", mhz(found));
        roamInit(found);
        return;
    }
    if (!cancelled && huntAny && hunt.nNets != 0 && huntBeganLocked) {
        TLOG("hunt: %u networks, back to %s", hunt.nNets, mhz(huntHome));
        moveCell(huntHome);
        demodRestart = true;
        roamInit(huntHome);
        return;
    }
    if (!cancelled && huntAny && hunt.nNets != 0) {
        TLOG("hunt: %u networks, going to the strongest, %s", hunt.nNets,
             mhz(hunt.net[0].freq));
        moveCell(hunt.net[0].freq);
        demodRestart = true;
        roamInit(hunt.net[0].freq);
        return;
    }
    TLOG("hunt: %s, back to %s", cancelled ? "stopped" : "nothing found",
         mhz(huntHome));
    moveCell(huntHome);
    demodRestart = true;
    roamInit(huntHome);
}

/**
 * One step of the hunt, and the requests for it. Call periodically.
 *
 * @return true while the hunt owns the tuning: no cell tracking meanwhile.
 */
static bool huntPoll(void)
{
    struct tetraStatus ts;
    long long now = getTick();

    if (rtxCfg == NULL)
        return false;
    tetra_getStatus(&ts);
    if (ts.sync) {
        lastSync = now;
        if (ts.cell && !ts.dmo) {
            lastMcc = ts.mcc;
            lastMnc = ts.mnc;
        }
    }

    /* A network of the last hunt's list picked on the keypad */
    if (tetraStatus_netRequests() != netRequestsSeen) {
        netRequestsSeen = tetraStatus_netRequests();
        uint8_t i = tetraStatus_netRequested();
        if (!huntOn && i < ts.nNets) {
            TLOG("hunt: network %u of the list, %s", (unsigned)i + 1,
                 mhz(ts.net[i].freq));
            moveCell(ts.net[i].freq);
            demodRestart = true;
            roamInit(ts.net[i].freq);
            return true;
        }
    }

    /* A cell of the finder's History picked */
    if (tetraStatus_cellRequests() != cellRequestsSeen) {
        cellRequestsSeen = tetraStatus_cellRequests();
        uint32_t hz = tetraStatus_cellRequested();
        tetraStatus_cellTaken();
        if (!huntOn && hz != 0) {
            TLOG("hunt: history, %s", mhz(hz));
            moveCell(hz);
            demodRestart = true;
            roamInit(hz);
            return true;
        }
    }

    /* Stop (red or green on the hunt's screen): never starts one */
    if (tetraStatus_huntStopRequests() != huntStopsSeen) {
        huntStopsSeen = tetraStatus_huntStopRequests();
        if (huntOn) {
            huntEnd(true);
            return false;
        }
    }

    /* Asked for on the keypad: starts, or a second ask stops it */
    if (tetraStatus_huntRequests() != huntRequestsSeen) {
        huntRequestsSeen = tetraStatus_huntRequests();
        if (huntOn)
            huntEnd(true);
        else if (tetraStatus_huntPending()) {
            uint32_t from, to;
            uint8_t mode = tetraStatus_huntRequested(&from, &to);
            huntBegin(mode, from, to);
        }
        tetraStatus_huntTaken();
        return huntOn;
    }

    if (!huntOn) {
        /* By itself: a cold power on, or a new area, where nothing known
         * is heard */
        if (tetraConfig_huntAuto() && tetraConfig_roam() && !vfoMode()
            && !ts.sync
            && !ts.dmo && ts.tunedHz != 0
            && !tetraFollow_target(&follower).away
            && now - lastSync > HUNT_AUTO_MS
            && now - huntEndedAt > HUNT_RETRY_MS) {
            TLOG("hunt: no cell for %ld s", (long)((now - lastSync) / 1000));
            huntBegin(TETRA_HUNT_AROUND, 0, 0);
        }
        if (!huntOn)
            return false;
    }

    /* The red key (a search) stops it */
    if (tetraStatus_searchRequests() != searchRequests) {
        searchRequests = tetraStatus_searchRequests();
        huntEnd(true);
        return false;
    }

    /* A carrier tuned: its network codes count once a broadcast of the
     * cell now tuned has been heard (not of the one before) */
    bool cell = huntSeqTaken && ts.sync && ts.cellEvents != huntCellSeq;
    /* Its main carrier: found and listed there. Waited for a few seconds:
     * the frequency tried can be a raster step off, and a lock there does
     * not hold (422.69375 for 422.68750, 2026-12-19). */
    const struct tetra_cell *tc = tetra_tmo_cell(&tmo);
    if (cell && tc != NULL && tc->have_sysinfo && tc->dl_freq_hz != 0)
        tetraHunt_mainCarrier(&hunt, tc->dl_freq_hz, tc->location_area);
    else if (cell && now - huntTuned < 3000)
        cell = false;

    long long begin = now;
    for (;;) {
        struct tetraHuntStep s = tetraHunt_tick(&hunt, getTick(), ts.sync,
                                                cell, ts.mcc, ts.mnc,
                                                radio_getRssi());
        if (s.action == TETRA_HUNT_PROBE) {
            rtxCfg->rxFrequency = s.freq;
            radio_updateConfiguration();
            tetraHunt_probed(&hunt, s.freq, huntProbeLevel());
            if (getTick() - begin < HUNT_BATCH_MS)
                continue;
            /* Decoding's turn: the next update tunes back */
            break;
        }
        if (s.action == TETRA_HUNT_TUNE) {
            TLOG("hunt: try %s", mhz(s.freq));
            /* Cell broadcasts heard from now on are of this carrier: the
             * receiver restarts on it (moveCell, then resync) before it
             * decodes again. A lock can come within 0.8 s. */
            huntCellSeq = ts.cellEvents;
            huntSeqTaken = true;
            moveCell(s.freq);
            demodRestart = true;
            huntTuned = getTick();
            break;
        }
        if (s.action == TETRA_HUNT_DONE) {
            huntEnd(false);
            /* No cell tracking this update: the receiver still holds the
             * last try's cell until its restart, and took it for the new
             * one (to 423.48750 from 422.68750, 2026-12-19) */
            return true;
        }
        break;
    }

    if (hunt.nNets != huntNetsShown)
        huntPublishNets();
    huntPublishStep();
    tetraStatus_setHunt(tetraHunt_percent(&hunt), huntMode);
    /* Back where it was, unless a carrier is being tried */
    if (hunt.phase != TETRA_HUNT_TRY && rtxCfg->rxFrequency != huntHome)
        rtxCfg->rxFrequency = huntHome;
    return true;
}
#endif

/**
 * libtetra event callback: through the talkgroup filter to the status, then
 * the call follower.
 */
static void onEvent(void *user, const struct tetra_event *ev)
{
    bool passed = filterEvent(ev);

#ifdef CONFIG_TETRA_LOG
    tetraLogEvents_event(getTick(), ev, passed);
#endif
    if (!passed)
        return;

    tetraStatus_onEvent(user, ev);

#ifdef CONFIG_TETRA_ROAM
    if (ev->type == TETRA_EV_NETWORK)
        onNeighbours(ev->u.network);
#endif

#ifdef CONFIG_TETRA_FOLLOW
    switch (ev->type) {
        case TETRA_EV_CALL: {
            const struct tetra_call *c = &ev->u.call;
            struct tetraFollowCall fc;

            switch (c->what) {
                case TETRA_CALL_RELEASE:
                    fc.event = TETRA_FOLLOW_RELEASE;
                    break;
                case TETRA_CALL_TX_CEASED:
                    fc.event = TETRA_FOLLOW_CEASED;
                    break;
                default:
                    fc.event = TETRA_FOLLOW_UPDATE;
                    break;
            }
            fc.callId = c->call_id;
            fc.carrier = c->carrier;
            fc.slots = c->timeslots;
            fc.speech = c->circuit_type == 0;
            fc.encrypted = c->encrypted;
            fc.freq = 0;
            fc.mainFreq = 0;
            {
                /* The carrier's frequency, for a late join */
                const struct tetra_cell *cell = tetra_tmo_cell(&tmo);
                if (cell != NULL && cell->have_sysinfo && cell->band != 0
                    && c->carrier != 0xffff) {
                    fc.freq = tetra_carrier_hz(cell->band, c->carrier,
                                               cell->offset);
                    fc.mainFreq = cell->dl_freq_hz;
                }
            }
            fc.priority = callPriority(c->dst_ssi, c->src_ssi, c->priority);
            tetraFollow_call(&follower, &fc, getTick());
            priorityTakeover();
            tune();
            break;
        }

        case TETRA_EV_TRAFFIC:
            tetraFollow_traffic(&follower, ev->u.traffic.call_id,
                                ev->u.traffic.circuit_type == 0,
                                ev->u.traffic.encrypted, getTick());
            break;

        default:
            break;
    }
#endif
}

#ifdef CONFIG_TETRA_FOLLOW
/**
 * @return the priority of a call, 0 none to 15: the higher of its called
 * and calling parties' in the channel list (TF_PRIORITY(n), alarms 15), or
 * 15 with the network's emergency priority (pre-emptive priority 4).
 */
static uint8_t callPriority(uint32_t dst, uint32_t src, uint8_t netPriority)
{
    uint8_t p = tetraIds_priority(dst);
    uint8_t q = src != 0 ? tetraIds_priority(src) : 0;

    if (q > p)
        p = q;
    if (netPriority >= TETRA_PRIORITY_EMERGENCY)
        p = 15;
    return p;
}

/**
 * A priority call took over from the call heard: log it, and on the same
 * carrier make the speaker play its timeslot at once.
 */
static void priorityTakeover(void)
{
    if (!follower.preempted)
        return;
    follower.preempted = false;

    TLOG("follow: priority %u call %u takes over", follower.selectedPriority,
         follower.callId);
    uint8_t s = tetraFollow_target(&follower).away ? follower.slots :
                                                     follower.callSlots;
    for (uint8_t tn = 1; tn <= 4; tn++) {
        if (s == (1u << (tn - 1))) {
            tetraSpeech_follow(tn);
            break;
        }
    }
}

/** Late join of a call: the talkgroup filter must let it through */
static bool joinAllowed(uint16_t callId)
{
    return tetraFilter_passes(&filter, callId);
}

/**
 * libtetra retune callback: a call moved to another carrier of the cell, or
 * back to the main carrier. The follower decides; the radio retunes before
 * returning, as libtetra keeps decoding with the same slot timing.
 */
static bool onRetune(void *user, const struct tetra_retune *r)
{
    const struct tetra_cell *cell = tetra_tmo_cell(&tmo);
    struct tetraFollowRetune fr;

    (void)user;

    /* Calls the talkgroup filter holds back are not followed */
    if (r->reason == TETRA_RETUNE_CALL
        && !tetraFilter_passes(&filter, r->call_id)) {
        TLOG("retune: call %u to carrier %u: filtered out", r->call_id,
             r->carrier);
        return false;
    }

    /* Following switched off in the settings */
    if (r->reason == TETRA_RETUNE_CALL && !tetraConfig_follow()) {
        TLOG("retune: call %u to carrier %u: following off", r->call_id,
             r->carrier);
        return false;
    }

    fr.main = r->reason == TETRA_RETUNE_MAIN;
    fr.callId = r->call_id;
    fr.carrier = r->carrier;
    fr.freq = r->freq_hz;
    fr.mainFreq = (cell != NULL && cell->have_sysinfo) ? cell->dl_freq_hz : 0;
    fr.slots = r->timeslots;
    fr.priority = callPriority(r->dst_ssi, 0, 0);

    /*
     * libtetra asks again on every block that repeats the allocation: log a
     * decline once per call
     */
    static uint16_t lastDeclined = 0xffff;
    if (!tetraFollow_retune(&follower, &fr, getTick())) {
        static const char *const why[] = {
            "",
            "encrypted or not speech",
            "following another call",
            "away on another carrier",
            "carrier unknown",
            "held for a higher priority call",
        };
        unsigned reason = (unsigned)follower.declined;
        if (reason >= sizeof(why) / sizeof(why[0]))
            reason = 0;
        if (fr.main)
            TLOG("retune: main carrier: declined");
        else if (r->call_id != lastDeclined)
            TLOG("retune: call %u to carrier %u = %s slots 0x%x: declined, %s",
                 r->call_id, r->carrier, mhz(r->freq_hz), r->timeslots,
                 why[reason]);
        if (!fr.main)
            lastDeclined = r->call_id;
        return false;
    }
    lastDeclined = 0xffff;

    priorityTakeover();
    tune();
#ifdef CONFIG_TETRA_LOG
    struct tetraFollowTarget t = tetraFollow_target(&follower);
    if (fr.main)
        TLOG("retune: main carrier >> %s", mhz(t.freq));
    else
        TLOG("retune: call %u to carrier %u slots 0x%x >> %s%s", r->call_id,
             r->carrier, t.slots, mhz(t.freq), t.away ? "" : " (main)");
#endif
    return true;
}
#endif

/* Diagnostics and remote control (see TetraStatus.h) */
static uint32_t crcBase; /* CRC passes of earlier tmo contexts */
static uint32_t lastCrc; /* CRC passes the demodulator was told of */
#ifdef CONFIG_TETRA_AFC
/*
 * Automatic frequency correction: every AFC_PERIOD_MS, the mean carrier
 * offset measured by the demodulator while blocks decode moves the
 * receiver's fine tuning towards a zero reading. That reading is about
 * 0.15 of the real offset (the receive path removes most of the carrier's
 * DC), but it is monotonic and zero where the phase error is lowest; the
 * loop gain allows for it. The offset found is kept across retunes: it is
 * mostly the radio's own (crystal, filters).
 */
/*
 * Slow and small steps: on a C62 at -86 to -95 dBm the readings are noisy,
 * and with 2 s periods, a gain of 3 and steps of up to 300 Hz the
 * correction wandered by a kilohertz from one 10 s log line to the next,
 * once to -3000 Hz while decoding got worse
 */
/*
 * Measured on a C62 at -80 to -93 dBm (debug console): the mean of 4 s of
 * readings scatters by 113 Hz (about 600 Hz of real offset) with the
 * correction held, and the phase error is the same from -1000 to +1000 Hz.
 * With a 25 Hz deadband the loop stepped on that scatter and walked over a
 * kilohertz in three minutes. So it averages 8 s and moves only beyond 2
 * sigma (160 Hz of reading, about 850 Hz real): it corrects the radios that
 * are kilohertz off, and leaves alone what does not matter.
 */
#define AFC_PERIOD_MS 8000
#define AFC_GAIN 1.5f       /* Hz of correction per Hz of mean reading */
#define AFC_STEP_MAX 200    /* Hz per period */
#define AFC_MIN_READINGS 80 /* Blocks measured in a period, to steer */
#define AFC_DEADBAND 160    /* Hz of mean reading */
#define AFC_RANGE 4000 /* Hz, either way: the C62 decodes about 4 kHz off */
#define AFC_CRC_RECENT_MS 1000
/*
 * Readings are trusted below this phase error (% of pi/4): near the edges
 * of the band where the C62 decodes (above 30%), the offset reading can
 * have the wrong sign, and at 25 to 30% it is noisy on a weak signal
 */
#ifdef CONFIG_TETRA_RESTORE
/*
 * The restored audio's phase error is higher for the same signal, up to a
 * third at the levels where the readings still point the right way (host
 * simulation)
 */
#define AFC_ERROR_MAX 30
#else
#define AFC_ERROR_MAX 25
#endif
/*
 * Readings are taken only this many symbols after the demodulator
 * (re)acquired: it restarts its phase error average from zero, which then
 * takes about 3000 symbols to climb back. Before that a poor signal read
 * as good (0 to 20 %) and its carrier readings steered the loop: on a C62
 * re-acquiring every few seconds at -90 dBm the correction walked from
 * -380 to -1420 Hz in a minute, where a sweep found the best near -150.
 */
#define AFC_SETTLED_SYMBOLS 8192
/*
 * Nothing decoded this long: the correction may be wrong for this signal
 * (another cell, a jump). Go back to the stored one, or from the stored one
 * to none, and start again.
 */
#define AFC_LOST_MS 8000
/*
 * Only with a signal this strong (dBm): a wrong correction leaves most of a
 * strong signal in the receive filter, but a weak signal that does not
 * decode is just weak, and moving the tuning only makes it worse
 */
#define AFC_LOST_RSSI -90
/*
 * The correction found is stored in the settings, so that a radio turned on
 * with a signal too weak for the loop to steer (above AFC_ERROR_MAX) starts
 * corrected; only moves of this much are stored, to spare the flash.
 */
#define AFC_STORE_STEP 200
static int32_t afcOffset;
static float afcSum;
static uint32_t afcCount;
static long long afcStart;
static long long lastCrcTick;
static int32_t afcApplied;
static bool afcLoaded; /* Stored correction read, once per power on */
static volatile long long afcReadTick; /* Last reading taken (tetra_afcHz) */
/* tetra_setAfc(): a correction to take, from another thread */
static volatile int32_t afcSetValue;
static volatile bool afcSetRequest;

static int32_t afcStored(void)
{
    return state.settings.tetraAfcOffset;
}

/**
 * Store the correction in the settings when it has moved far enough; they
 * are saved to flash a few seconds later (CONFIG_NVM_SAVE_ON_CHANGE).
 */
static void afcStore(void)
{
    int32_t delta = afcOffset - afcStored();
    if (delta < AFC_STORE_STEP && delta > -AFC_STORE_STEP)
        return;
    pthread_mutex_lock(&state_mutex);
    state.settings.tetraAfcOffset = (int16_t)afcOffset;
    pthread_mutex_unlock(&state_mutex);
}

static bool afcEnabled(void)
{
    return state.settings.tetraAfcOff == 0;
}

/**
 * Apply an offset to the receiver, if it is not applied already.
 */
static void afcApply(int32_t offset)
{
    if (offset != afcApplied) {
        radio_setRxOffset(offset);
        afcApplied = offset;
    }
}

/**
 * Called after each block of samples.
 */
static void afcUpdate(void)
{
    if (!afcEnabled()) {
        afcApply(0);
        afcSum = 0;
        afcCount = 0;
        return;
    }
    if (afcSetRequest) {
        afcSetRequest = false;
        afcOffset = afcSetValue;
        afcSum = 0;
        afcCount = 0;
        afcStart = getTick();
    }
    afcApply(afcOffset); /* Turned on again */

    /* Measure only while blocks decode: never steer on noise */
    long long now = getTick();
    if (tetra_tmo_locked(&tmo) && (now - lastCrcTick) < AFC_CRC_RECENT_MS
        && demod.acquired && demod.symbols >= AFC_SETTLED_SYMBOLS
        && tetraDemod_phaseError(&demod) < AFC_ERROR_MAX) {
        afcSum += tetraDemod_carrierOffset(&demod);
        afcCount++;
        afcReadTick = now;
    }

    /*
     * Lost for long, maybe because the correction is wrong for this signal
     * (another cell, a jump): from no correction it can be found again
     */
    if ((now - lastCrcTick) > AFC_LOST_MS && rtx_getRssi() > AFC_LOST_RSSI) {
        int32_t stored = afcStored();
        int32_t next = (afcOffset != stored) ? stored : 0;
        if (next == afcOffset)
            return;
        afcOffset = next;
        afcApply(afcOffset);
        lastCrcTick = now; /* Give it the time to decode */
        afcSum = 0;
        afcCount = 0;
        afcStart = now;
        return;
    }
    if ((now - afcStart) < AFC_PERIOD_MS)
        return;
    afcStart = now;

    uint32_t count = afcCount;
    float mean = (count > 0) ? afcSum / count : 0;
    afcSum = 0;
    afcCount = 0;
    if (count < AFC_MIN_READINGS || fabsf(mean) <= AFC_DEADBAND)
        return;

    float step = AFC_GAIN * mean;
    if (step > AFC_STEP_MAX)
        step = AFC_STEP_MAX;
    else if (step < -AFC_STEP_MAX)
        step = -AFC_STEP_MAX;
    int32_t next = afcOffset + (int32_t)lrintf(step);
    if (next > AFC_RANGE)
        next = AFC_RANGE;
    else if (next < -AFC_RANGE)
        next = -AFC_RANGE;
    afcOffset = (next / 10) * 10; /* The BK4819 tunes in 10 Hz steps */
    afcApply(afcOffset);
    afcStore();
}
#endif
static volatile bool resetRequest;
static volatile bool eqSeed = true; /* Start from CONFIG_TETRA_EQ_INIT */

OpMode_TETRA::OpMode_TETRA()
    : startRx(false)
    , dataErrors(0)
    , settle(SETTLE_SAMPLES)
    , demodJumps(0)
    , homeFreq(0)
    , basebandPath(-1)
    , basebandId(-1)
{
}

OpMode_TETRA::~OpMode_TETRA()
{
    disable();
}

void OpMode_TETRA::initDemod()
{
    tetraDemod_init(&demod);
#if TETRA_DEMOD_CTX_SIZE < 1024
    tetraDemodParams.ctxSpan = 1;
#endif
#ifdef CONFIG_TETRA_EQ_INIT
    static const float eqInit[TETRA_DEMOD_EQ_TAPS] = CONFIG_TETRA_EQ_INIT;
    if (eqSeed)
        tetraDemod_setEqualizer(&demod, eqInit);
#endif
    demodJumps = 0;
}

/* The direct mode receiver from scratch */
void OpMode_TETRA::resetDmo()
{
    dmoLastCrc = getTick() - MODE_HOLD_MS;
    if (!dmoPossible())
        return;
#ifndef CONFIG_TETRA_NO_DMO
#ifdef CONFIG_TETRA_RESTORE
    burstsSeen = 0;
    burstsAt = 0;
#endif
    memset(&burst, 0, sizeof(burst));
    memset(&dmo, 0, sizeof(dmo));
#ifdef CONFIG_TETRA_EQ_INIT
    static const float eqInit[TETRA_BURST_EQ_TAPS] = CONFIG_TETRA_EQ_INIT;
    tetraBurst_init(&burst, CONFIG_TETRA_BURST_GAIN, eqSeed ? eqInit : NULL);
#else
    tetraBurst_init(&burst, CONFIG_TETRA_BURST_GAIN, NULL);
#endif

    struct tetra_rx_config cfg;
    memset(&cfg, 0, sizeof(cfg));
    /* Through the talkgroup filter, the log and the calls, as TMO's */
    cfg.cb = onEvent;
    cfg.promiscuous = true;
    tetra_dmo_init(&dmo, &cfg);
    dmoCrc = 0;
#endif
}

void OpMode_TETRA::reset()
{
    settle = SETTLE_SAMPLES;
#ifdef CONFIG_TETRA_RESTORE
    tetraRestore_start();
#endif
    initDemod();
    tmoRuns = dmoRuns = true;
    resetDmo();
    tetraFilter_init(&filter);
    skipRequests = tetraStatus_skipRequests();
    filterSelection = tetraIds_selection();
    tetraFilter_select(&filter, tetraIds_selectedFilter());
    tetraFollow_init(&follower, homeFreq);
    resync(false);
    crcBase = 0;
    lastCrc = 0;
    tetraStatus_reset();
    tetraStatus_setTuned(homeFreq);
#ifdef CONFIG_TETRA_ROAM
    roamInit(homeFreq);
    huntOn = false;
    lastSync = getTick();
    /* A hunt, or a cell, asked for from another mode waits for this start */
    huntRequestsSeen = tetraStatus_huntRequests();
    uint8_t shown = TETRA_HUNT_AROUND;
    if (tetraStatus_huntPending()) {
        uint32_t from, to;
        shown = tetraStatus_huntRequested(&from, &to);
        huntRequestsSeen--;
    }
    netRequestsSeen = tetraStatus_netRequests();
    huntStopsSeen = tetraStatus_huntStopRequests();
    cellRequestsSeen = tetraStatus_cellRequests();
    if (tetraStatus_cellPending())
        cellRequestsSeen--;
    tetraStatus_setHunt(TETRA_STATUS_NO_HUNT, shown);
#endif
#ifdef CONFIG_TETRA_LOG
    tetraLogEvents_reset();
    if (homeFreq != 0)
        TLOG("start on %s, filter %s", mhz(homeFreq),
             tetraIds_filterName(tetraIds_selectedFilter()));
    lastSignalLog = getTick();
#endif
}

/*
 * Restart libtetra's burst synchronisation. After a jump in the symbol
 * stream (samples lost, the demodulator re-acquiring) it would otherwise
 * keep decoding on the old slot grid for seconds before noticing.
 */
void OpMode_TETRA::resync(bool overrun)
{
    crcBase += tetra_tmo_crc_ok(&tmo);

    struct tetra_rx_config cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.cb = onEvent;
#ifdef CONFIG_TETRA_FOLLOW
    cfg.retune = onRetune;
#endif
    /* Every call: the talkgroup filter is applied to the events */
    cfg.promiscuous = true;
    tetra_tmo_init(&tmo, &cfg);
#if TETRA_ENABLE_CRYPTO
    tetra_tmo_set_key_provider(&tmo, tetraKeyProvider, NULL);
#endif
    tmoLastCrc = getTick() - MODE_HOLD_MS;
    slots = TETRA_FOLLOW_ALL_SLOTS;
    lastGoodBlock = getTick(); /* A new receiver: time to decode first */

    /* A new receiver knows nothing of the followed call: go home */
    tetraFollow_home(&follower);
    tetraStatus_lostSync(overrun);
    if (overrun)
        TLOG("samples lost: resync");
    tune();
}

#ifdef CONFIG_TETRA_ROAM
/*
 * T mode just started (power on, or switched to): once the first frequency
 * is known, search every known carrier for the best cell, as a long 0
 * does. Started on CN Tower, the radio heard a call there and stayed,
 * with stronger cells around (2026-12-07): it only moves on its own from a
 * weak or lost cell.
 */
static bool startSearch;
#endif

void OpMode_TETRA::enable()
{
    homeFreq = 0;
#ifdef CONFIG_TETRA_ROAM
    startSearch = true;
#endif
    platform_ledOff(GREEN); /* Lit only while speech plays (TetraSpeech.c) */
#ifdef CONFIG_TETRA_RESTORE
    if (!tetraRestore_found() && state.settings.tetraRxFilter != 0)
        tetraRestore_setFilter((uint8_t)(state.settings.tetraRxFilter - 1));
#endif
#ifdef CONFIG_TETRA_AFC
    /* The stored correction, once per power on */
    if (!afcLoaded) {
        int32_t stored = afcStored();
        if (stored > AFC_RANGE || stored < -AFC_RANGE)
            stored = 0;
        afcOffset = (stored / 10) * 10;
        afcLoaded = true;
    }
    /* Before receiving starts: no retune once it has settled */
    afcApply(afcEnabled() ? afcOffset : 0);
    afcSum = 0;
    afcCount = 0;
    afcStart = getTick();
    lastCrcTick = afcStart; /* Not "lost" before trying */
#endif
    reset();
    tetraSpeech_start();
    startRx = true;
}

void OpMode_TETRA::disable()
{
    startRx = false;
    stopSampling();
    tetraSpeech_stop();
    platform_ledOff(GREEN);
#ifdef CONFIG_TETRA_RECORD
    tetraRec_cancel();
#endif
#ifdef CONFIG_TETRA_AFC
    afcApply(0); /* The other modes tune where they are told */
#endif
    radio_disableRtx();
    platform_ledOff(GREEN);
    tetraStatus_reset();
}

void OpMode_TETRA::startSampling()
{
    basebandPath = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    basebandId = audioStream_start(basebandPath, baseband, 2 * HALF_SAMPLES,
                                   TETRA_DEMOD_IN_RATE,
                                   STREAM_INPUT | BUF_CIRC_DOUBLE);
}

void OpMode_TETRA::stopSampling()
{
    if (basebandId >= 0)
        audioStream_terminate(basebandId);
    if (basebandPath >= 0)
        audioPath_release(basebandPath);
    basebandId = -1;
    basebandPath = -1;
}

#ifdef CONFIG_TETRA_RESTORE
/*
 * The next correction of the receiver's highs, or the one that decodes kept
 * for the next start.
 */
void OpMode_TETRA::restoreSteer(size_t len, bool decoded)
{
    uint8_t error = tetraDemod_phaseError(&demod);
#ifndef CONFIG_TETRA_NO_DMO
    /* Direct mode's clear bursts are a signal in sight too */
    if (dmoPossible()) {
        const uint8_t bursts = tetraBurst_phaseError(&burst);
        if (burst.goodBursts >= burstsSeen + 4) {
            burstsSeen = burst.goodBursts;
            burstsAt = getTick();
        }
        if (burstsAt != 0 && getTick() - burstsAt < 400
            && bursts >= DMO_ERROR_MIN && bursts < DMO_ERROR_MAX)
            error = bursts;
    }
#endif
    if (tetraRestore_steer(len, decoded, error)) {
        resetDmo(); /* Its equalizer is another filter's */
        initDemod();
        if (!tetraFollow_target(&follower).away)
            resync(false);
        return;
    }
    const uint8_t keep = (uint8_t)(tetraRestore_filter() + 1);
    if (decoded && state.settings.tetraRxFilter != keep) {
        pthread_mutex_lock(&state_mutex);
        state.settings.tetraRxFilter = keep;
        pthread_mutex_unlock(&state_mutex);
    }
}
#endif

/*
 * Trunked mode: the continuous downlink.
 */
void OpMode_TETRA::receiveTmo(const int16_t *samples, size_t len)
{
    size_t n = tetraDemod_process(&demod, samples, len, soft);

    /*
     * The demodulator followed a timing jump or re-acquired: resync too.
     * Except away from the main carrier, which may have no synchronisation
     * bursts to lock to again: there libtetra keeps its slot timing,
     * searching a few bits either side of it, and if it does lose the lock
     * it asks to return to the main carrier.
     */
    uint32_t jumps = tetraDemod_reacquisitions(&demod);
    if (jumps != demodJumps) {
        demodJumps = jumps;
        if (!tetraFollow_target(&follower).away)
            resync(false);
    }

    tetra_tmo_push_soft(&tmo, soft, n);

    /* Blocks decode: the demodulator keeps its lock */
    uint32_t crc = crcBase + tetra_tmo_crc_ok(&tmo);
#ifdef CONFIG_TETRA_RESTORE
    restoreSteer(len, crc != lastCrc);
#endif
    if (crc != lastCrc) {
        lastCrc = crc;
        lastGoodBlock = getTick();
        tmoLastCrc = lastGoodBlock;
        lastDecode = lastGoodBlock;
        restartsSilent = 0;
        tetraDemod_signalOk(&demod);
#ifdef CONFIG_TETRA_AFC
        lastCrcTick = getTick();
#endif
    }
#ifdef CONFIG_TETRA_AFC
    afcUpdate();
#endif
}

void OpMode_TETRA::update(rtxStatus_t *const rtx, const bool newCfg)
{
    switch (rtx->opStatus) {
        case OFF:
            radio_disableRtx();
            if (startRx) {
                rtx->opStatus = RX;
                return;
            }
            sleepFor(0, 30);
            return;

        case RX:
            break;

        default:
            /* Receive only */
            rtx->opStatus = OFF;
            startRx = true;
            return;
    }

    rtxCfg = rtx;
    if (startRx) {
        startSampling();
        radio_enableRx();
        startRx = false;
    }

    /*
     * A new frequency is a new cell: start from scratch. Other settings keep
     * the receiver. While following a call the radio has just been tuned
     * back to the main carrier: tune() below retunes it. The remote control
     * can also ask for a restart.
     */
    if ((newCfg || homeFreq == 0) && rtx->rxFrequency != homeFreq) {
        homeFreq = rtx->rxFrequency;
        resetRequest = false;
        lastDecode = getTick();
        restartsSilent = 0;
        reset();
#ifdef CONFIG_TETRA_ROAM
        if (startSearch && homeFreq != 0) {
            startSearch = false;
            tetraRoam_search(&roam, getTick());
            TLOG("roam: started, measuring %u carriers for the best cell",
                 roam.nCand);
        }
#endif
    } else if (resetRequest) {
        resetRequest = false;
        reset();
    }

    if (audioPath_getStatus(basebandPath) != PATH_OPEN) {
        sleepFor(0, 10);
        return;
    }

    /*
     * Wait for the next half buffer of samples. A failed read means we were
     * late and samples were lost: the symbol stream jumped, so resync, and
     * do not lose more by sleeping (unless the stream keeps failing).
     */
#ifdef CONFIG_TETRA_RECORD
    /* Erasing and sending take the loop: samples are lost meanwhile */
    if (tetraRec_step(rtxCfg->rxFrequency, rtx_getRssi())) {
        demodRestart = true;
        sleepFor(0, 1);
        return;
    }
#endif
    dataBlock_t block = inputStream_getData(basebandId);
#ifdef CONFIG_TETRA_RECORD
    /* Recording has no time left over for decoding */
    if (tetraRec_add(block.data, block.len)) {
        demodRestart = true;
        if (block.data == NULL)
            sleepFor(0, 1);
        return;
    }
#endif
    if (block.data == NULL) {
        if (dataErrors++ == 0) {
            resync(true);
            resetDmo();
        } else
            sleepFor(0, 10);
        return;
    }
    dataErrors = 0;

#ifdef CONFIG_TETRA_RESTORE
    if (probeRun(block.data, block.len)) {
        lastDecode = getTick(); /* Not a stuck receiver */
        if (!probe.running)
            demodRestart = true;
        return;
    }
#endif

    /* The watchdog: a flat input, or nothing decoded on a strong signal */
    {
        int16_t lo = INT16_MAX, hi = INT16_MIN;
        for (size_t i = 0; i < block.len; i++) {
            if (block.data[i] < lo)
                lo = block.data[i];
            if (block.data[i] > hi)
                hi = block.data[i];
#ifdef CONFIG_TETRA_RESTORE
            secLo = block.data[i] < secLo ? block.data[i] : secLo;
            secHi = block.data[i] > secHi ? block.data[i] : secHi;
#endif
            if (block.data[i] >= CLIP_LEVEL || block.data[i] <= -CLIP_LEVEL) {
                inClipped++;
#ifdef CONFIG_TETRA_RESTORE
                secClipped++;
#endif
            }
#ifdef CONFIG_TETRA_RESTORE
            secSum += block.data[i];
#endif
        }
#ifdef CONFIG_TETRA_RESTORE
        secSamples += block.len;
        secPeak = secPeak > hi ? secPeak : hi;
        secPeak = secPeak > -(int32_t)lo ? secPeak : -(int32_t)lo;
        if (secSamples >= TETRA_DEMOD_IN_RATE) {
            lastPeak = (uint8_t)(secPeak * 100 / 32768);
            lastClip = (uint8_t)((uint64_t)secClipped * 100 / secSamples);
            lastMean = (int8_t)(secSum / (int32_t)secSamples * 100 / 32768);
            /* 1% clipped with a signal there (noise alone is loud too):
             * turn the radio down and start again */
            const bool signal = radio_getRssi() > -100;
            if (lastClip >= 1 && signal && rt950_tetraAdjust(true)) {
                demodRestart = true;
                if (lastClip >= 10) /* Far too loud: two at once */
                    rt950_tetraAdjust(true);
            }
            /* And back up after 5 s of a small one */
            /* By its swing: the converter rests well off the
             * middle on a real radio, so the peak never gets small */
            quietSeconds = (signal && secHi - secLo < SMALL_SWING)
                               ? quietSeconds + 1
                               : 0;
            if (quietSeconds >= 5 && rt950_tetraAdjust(false)) {
                demodRestart = true;
                quietSeconds = 0;
            }
            secPeak = secSum = 0;
            secLo = INT16_MAX;
            secHi = INT16_MIN;
            secClipped = secSamples = 0;
        }
#endif
        inSamples += block.len;
        if (-(int32_t)lo > inPeak)
            inPeak = -(int32_t)lo;
        if (hi > inPeak)
            inPeak = hi;
        long long now = getTick();
        bool flat = (int32_t)hi - lo < FLAT_SPAN;
        if (!flat)
            flatSince = 0;
        else if (flatSince == 0)
            flatSince = now;
        bool stuck = flatSince != 0 && now - flatSince > FLAT_RESTART_MS;
        bool silent = now - lastDecode > SILENT_RESTART_MS
                   && now - lastRestart > SILENT_RESTART_MS
                   && rtx_getRssi() > SILENT_RSSI;
#ifdef CONFIG_TETRA_ROAM
        /* A hunt sweeps where nothing decodes: not a stuck receiver (a
         * restart ended a hunt of all the bands) */
        if (huntOn)
            silent = false;
#endif
        if (stuck || silent) {
            /* The second time without a decode between: the radio too */
            bool radioToo = restartsSilent > 0;
            TLOG("receiver: %s (input %d..%d, %d dBm), restarting the "
                 "samples%s",
                 stuck ? "input flat" : "nothing decoded for 60 s", lo, hi,
                 rtx_getRssi(), radioToo ? " and the radio" : "");
            stopSampling();
            if (radioToo) {
                radio_disableRtx();
                radio_enableRx();
            }
            startSampling();
            reset();
            flatSince = 0;
            lastRestart = now;
            restartsSilent++;
            return;
        }
    }

    /*
     * Drop what follows a start or a retune: the receiver and the audio
     * path settle, and the demodulator would take their transient for the
     * carrier offset and keep it.
     */
    if (settle > 0) {
        settle -= (block.len < settle) ? block.len : settle;
        return;
    }

    long long blockStart = getTick();
#ifdef CONFIG_TETRA_RESTORE
    if (!tetraRestore_process(block.data, block.len))
        return;
#endif
    /* On a followed call's carrier: trunked only */
    bool away = tetraFollow_target(&follower).away;
    bool runTmo = away || !dmoLocked()
               || blockStart - dmoLastCrc >= MODE_HOLD_MS;
    bool runDmo = !away
               && dmoPossible()
               && (!tetra_tmo_locked(&tmo)
                   || blockStart - tmoLastCrc >= MODE_HOLD_MS);

    if (runTmo) {
        receiveTmo(block.data, block.len);
    } else if (tmoRuns) {
        /* Its samples stop here: nothing it knows will hold */
        initDemod();
        resync(false);
    }
    tmoRuns = runTmo;

#ifdef CONFIG_TETRA_NO_DMO
    (void)runDmo;
#else
    if (runDmo) {
#ifdef CONFIG_TETRA_RESTORE
        tetraRestore_forBursts(block.data, block.len);
#endif
        size_t n = tetraBurst_process(&burst, block.data, block.len, soft);
        tetra_dmo_push_soft(&dmo, soft, n);
        if (tetra_dmo_crc_ok(&dmo) != dmoCrc) {
            dmoCrc = tetra_dmo_crc_ok(&dmo);
            dmoLastCrc = blockStart;
            lastGoodBlock = blockStart;
            lastDecode = blockStart;
            restartsSilent = 0;
            tetraBurst_signalOk(&burst);
        }
    } else if (dmoRuns) {
        resetDmo();
    }
    dmoRuns = runDmo;
#endif

    uint32_t took = (uint32_t)(getTick() - blockStart);
    if (took > updateMax)
        updateMax = took;

#ifdef CONFIG_TETRA_AFC
    if (dmoLocked()) {
        /* The stored correction (the radio's own) stays in DMO */
        lastCrcTick = blockStart;
        afcSum = 0;
        afcCount = 0;
        afcStart = blockStart;
    }
#endif

    /*
     * A new talkgroup filter chosen on the keypad: stop showing, and
     * following, a call it excludes
     */
    if (tetraIds_selection() != filterSelection) {
        struct tetraStatus ts;

        filterSelection = tetraIds_selection();
        tetraFilter_select(&filter, tetraIds_selectedFilter());
        if (tetraIds_held() != 0)
            TLOG("filter: hold %lu", (unsigned long)tetraIds_held());
        else
            TLOG("filter: %s", tetraIds_filterName(tetraIds_selectedFilter()));
        tetra_getStatus(&ts);
        if (ts.call && !tetraFilter_passes(&filter, ts.callId))
            tetraStatus_endCall();
#ifdef CONFIG_TETRA_FOLLOW
        if (follower.selected && !tetraFilter_passes(&filter, follower.callId))
            tetraFollow_drop(&follower);
#endif
    }

    /*
     * Red during a call: it is neither played nor shown until it ends, and
     * a carrier followed for it is left
     */
    if (tetraStatus_skipRequests() != skipRequests) {
        struct tetraStatus ts;

        skipRequests = tetraStatus_skipRequests();
        tetra_getStatus(&ts);
        /* What is queued goes too: the call may have ended, its speech not */
        tetraSpeech_drop();
        tetraFilter_setTime(&filter, getTick());
        if (ts.call) {
            tetraFilter_skip(&filter, ts.callId);
            tetraStatus_endCall();
            TLOG("call %u stopped on the keypad", ts.callId);
        }
#ifdef CONFIG_TETRA_FOLLOW
        if (follower.selected) {
            tetraFilter_skip(&filter, follower.callId);
            tetraFollow_drop(&follower);
        }
#endif
    }

#ifdef CONFIG_TETRA_FOLLOW
    /* Following switched off while on a call's carrier: back home */
    if (!tetraConfig_follow() && follower.selected)
        tetraFollow_drop(&follower);

    /*
     * The follower left the call's carrier on its own (silence, encryption):
     * libtetra still thinks it is there, so restart its synchronisation on
     * the main carrier. tune() selects all timeslots again.
     */
    if (tetraFollow_tick(&follower, getTick())) {
        tetra_tmo_resync(&tmo);
        TLOG("follow: back to the main carrier >> %s",
             mhz(tetraFollow_target(&follower).freq));
    }

    /*
     * Back on the main carrier with nothing to play: join a call still
     * going on on another carrier, whose allocation was seen while another
     * call was followed. libtetra did not tune there itself, so restart its
     * synchronisation: it finds the call by its timeslots. Not during a
     * cell search, which owns the tuning.
     */
    bool searching = false;
#ifdef CONFIG_TETRA_ROAM
    searching = tetraRoam_searching(&roam);
#endif
    if (tetraConfig_follow() && tetraConfig_join() && !searching
        && tetra_tmo_locked(&tmo)
        && tetraFollow_join(&follower, joinAllowed, getTick())) {
        struct tetraFollowTarget t = tetraFollow_target(&follower);
        tetra_tmo_resync(&tmo);
        TLOG("follow: join call %u on carrier %u >> %s slots 0x%x",
             follower.callId, follower.carrier, mhz(t.freq), t.slots);
    }
#endif
    /* Also undoes a configuration update that tuned back home meanwhile */
    tune();

#ifdef CONFIG_TETRA_ROAM
    /*
     * With cell tracking off, only a search asked for on the keypad runs,
     * until it ends
     */
    if (huntPoll())
        tetraRoam_hold(&roam, getTick());
    else if (tetraConfig_roam() || tetraRoam_searching(&roam)
        || tetraStatus_searchRequests() != searchRequests)
        roamStep();
    if (cellMoved) {
        cellMoved = false;
        resync(false);
    }
#ifdef CONFIG_TETRA_RESTORE
    if (rt950_tetraApply()) /* The test screen's keys */
        demodRestart = true;
#endif
    if (demodRestart) {
        demodRestart = false;
#ifdef CONFIG_TETRA_RESTORE
        tetraRestore_start();
#endif
        initDemod();
        settle = SETTLE_SAMPLES;
    }
#endif

#ifdef CONFIG_TETRA_LOG
    if (getTick() - lastSignalLog >= LOG_SIGNAL_MS) {
        lastSignalLog = getTick();
        struct tetraDiag d;
        tetra_getDiag(&d);
        int correction = 0;
#ifdef CONFIG_TETRA_AFC
        correction = afcApplied;
#endif
        /* Clipped samples, hundredths of a percent */
        uint32_t clip100 =
            inSamples ? (uint32_t)((uint64_t)inClipped * 10000 / inSamples) : 0;
        TLOG("signal %d dBm on %s, %s, phase error %u%%, offset %+d Hz, "
             "correction %+d Hz, crc ok %lu, reacquired %lu, realigned %lu",
             radio_getRssi(), mhz(rtxCfg->rxFrequency),
             tetraStatus_sync() ? "locked" : "no lock", d.phaseErr, d.carrierHz,
             correction, (unsigned long)d.crcOk, (unsigned long)d.reacquired,
             (unsigned long)d.realigned);
        /* Its own line: the signal line is near the log's line length */
        TLOG("input: peak %ld, clipped %lu.%02lu%%", (long)inPeak,
             (unsigned long)(clip100 / 100), (unsigned long)(clip100 % 100));
        inPeak = 0;
        inClipped = 0;
        inSamples = 0;
    }
#endif

#ifndef CONFIG_TETRA_NO_DMO
    if (dmoLocked())
        tetraStatus_setDemod(tetraBurst_phaseError(&burst),
                             tetraBurst_carrierOffset(&burst));
    else
#endif
        tetraStatus_setDemod(tetraDemod_phaseError(&demod),
                             tetraDemod_carrierOffset(&demod));

    if (tetraStatus_sync())
        platform_ledOn(GREEN);
    else
        platform_ledOff(GREEN);
}

void tetra_getDiag(struct tetraDiag *out)
{
    out->crcOk = crcBase + tetra_tmo_crc_ok(&tmo);
    out->realigned = tetra_tmo_realigned(&tmo, NULL);
    out->locked = tetra_tmo_locked(&tmo);
    out->reacquired = demod.reacquired;
    out->slips = demod.slips;
    out->symbols = demod.symbols;
    out->phaseErr = tetraDemod_phaseError(&demod);
    out->carrierHz = tetraDemod_carrierOffset(&demod);
    out->clockPpm = tetraDemod_clockOffset(&demod);
    out->dmoLocked = dmoLocked();
#ifdef CONFIG_TETRA_NO_DMO
    out->dmoBursts = 0;
    out->dmoGood = 0;
#else
    out->dmoBursts = dmoPossible() ? burst.bursts : 0;
    out->dmoGood = dmoPossible() ? burst.goodBursts : 0;
    if (out->dmoLocked) {
        out->phaseErr = tetraBurst_phaseError(&burst);
        out->carrierHz = tetraBurst_carrierOffset(&burst);
    }
#endif
    out->updateMax = updateMax;
    out->eqSeed = eqSeed;
#ifdef CONFIG_TETRA_RESTORE
    out->inPeak = lastPeak;
    out->inClip = lastClip;
    out->inMean = lastMean;
#else
    out->inPeak = 0;
    out->inClip = 0;
    out->inMean = 0;
#endif
    memcpy(out->eq, demod.eq, sizeof(out->eq));
}

void tetra_requestReset(bool seedEqualizer)
{
    eqSeed = seedEqualizer;
    resetRequest = true;
}

#ifdef CONFIG_TETRA_AFC
void tetra_setAfc(int32_t hz)
{
    if (hz > AFC_RANGE)
        hz = AFC_RANGE;
    else if (hz < -AFC_RANGE)
        hz = -AFC_RANGE;
    hz = (hz / 10) * 10;
    pthread_mutex_lock(&state_mutex);
    state.settings.tetraAfcOffset = (int16_t)hz;
    pthread_mutex_unlock(&state_mutex);
    afcSetValue = hz;
    afcSetRequest = true;
}

int32_t tetra_afcHz(bool *working)
{
    if (working != NULL)
        *working = afcEnabled() && afcReadTick != 0
                && (getTick() - afcReadTick) < 2000;
    return afcApplied;
}
#endif
