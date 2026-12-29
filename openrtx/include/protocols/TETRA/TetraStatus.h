/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_TETRA_STATUS_H
#define OPENRTX_TETRA_STATUS_H

#include <stdbool.h>
#include <stdint.h>
#include "protocols/TETRA/TetraCalls.h"
#include "protocols/TETRA/TetraHunt.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Neighbour cells kept for the field test screen */
#define TETRA_STATUS_NEIGHBOURS 7
/** Carriers of the last signal measurement kept, strongest first */
#define TETRA_STATUS_MEASURED 6
/** roamState without cell tracking */
#define TETRA_STATUS_NO_ROAM 0xff
/** Cells of the last hunt kept (TetraHunt.h) */
#define TETRA_STATUS_NETS 12
/** huntPercent when no hunt runs */
#define TETRA_STATUS_NO_HUNT 0xff

/** How the last hunt ended (tetraStatusHunt.result) */
enum tetraStatusHuntResult {
    TETRA_STATUS_HUNT_NONE,    /**< None yet, or one runs */
    TETRA_STATUS_HUNT_CELL,    /**< Found a cell, stays on it */
    TETRA_STATUS_HUNT_NETS,    /**< Listed networks, on the strongest */
    TETRA_STATUS_HUNT_NOTHING, /**< Nothing found, back where it began */
    TETRA_STATUS_HUNT_STOPPED, /**< Stopped, back where it began */
};

/** What a hunt is doing, and how the last one ended, for its screen */
struct tetraStatusHunt {
    uint8_t phase;       /**< enum tetraHuntPhase (TetraHunt.h) */
    uint8_t tryIndex;    /**< Trying: the carrier tuned, from 0 */
    uint8_t tries;       /**< Carriers to try: the peaks found */
    uint32_t hz;         /**< Measured or tuned now */
    uint32_t lo, hi;     /**< The span swept, Hz */
    uint8_t result;      /**< enum tetraStatusHuntResult */
    uint32_t resultHz;   /**< Where it ended */
    uint16_t resultMcc;  /**< The network there, 0 unknown */
    uint16_t resultMnc;
    uint8_t resultNets;  /**< Networks listed */
};

/** A neighbour cell broadcast by the serving cell */
struct tetraStatusNeighbour {
    uint32_t freq;    /**< Downlink frequency, Hz, 0 if not known */
    uint16_t carrier; /**< Main carrier number */
    uint16_t la;      /**< Location area, 0xffff if the same as the cell's */
    uint8_t load;     /**< Cell load: 0 unknown, 1 low .. 3 high */
    bool other;       /**< Belongs to another network */
};

/** A network found by the hunt, strongest first */
/** A cell a hunt found */
struct tetraStatusNet {
    uint16_t mcc;
    uint16_t mnc;
    uint32_t freq; /**< Its main carrier (else the one that locked), Hz */
    int16_t rssi;  /**< dBm */
    uint16_t la;   /**< Location area, 0 unknown */
};

/** A carrier measured by cell tracking */
struct tetraStatusMeasured {
    uint32_t freq; /**< Hz */
    int16_t rssi;  /**< dBm */
};

/*
 * What the TETRA receive mode has decoded, for the UI. Written by the rtx
 * thread, read with tetra_getStatus().
 */
/** Call priority of an emergency call (pre-emptive priority 4, emergency),
 * as sent in its setup */
#define TETRA_PRIORITY_EMERGENCY 15

struct tetraStatus {
    bool sync;             /**< Locked to a TMO downlink or a DMO channel */
    bool dmo;              /**< Direct mode: the cell is not valid */
    uint8_t relay;         /**< DMO: enum tetra_dmo_comm, 0 = no relay */
    uint16_t relayAddr;    /**< DMO: repeater or gateway address */
    uint32_t dmoMni;       /**< DMO: MCC << 14 | MNC, 0 if unknown */
    bool cell;             /**< Fields below up to dlFreq are valid */
    uint16_t cellEvents;   /**< Cell broadcasts heard, counts up (wraps): a
                                change says the fields are of the cell now
                                tuned */
    uint16_t mcc;          /**< Mobile country code */
    uint16_t mnc;          /**< Mobile network code */
    uint8_t colourCode;    /**< Colour code */
    bool sysinfo;          /**< la and dlFreq are valid */
    uint16_t la;           /**< Location area */
    uint32_t dlFreq;       /**< Main carrier downlink frequency, Hz */
    bool airEncryption;    /**< Cell uses air interface encryption */

    bool call;             /**< A call is set up or traffic is flowing */
    bool callGroup;        /**< Group call */
    bool callKindKnown;    /**< callGroup was told by the call's setup: a call
                                joined later may be either */
    bool callEncrypted;    /**< Call or its traffic is encrypted */
    bool voice;            /**< Traffic seen in the last second */
    uint16_t callId;       /**< Call identifier */
    uint32_t callDst;      /**< Called (group) SSI, 0 if unknown */
    uint32_t talker;       /**< Talking party SSI, 0 if unknown */
    uint32_t lastTalker;   /**< Last known talker of the call, 0 if none */
    uint32_t followHz;     /**< Followed traffic carrier, 0 on the main one */
    bool callAlarm;        /**< The call is to or from an alarm talkgroup, or
                                an emergency call */
    bool callEmergency;    /**< The network set the call up with emergency
                                priority (TETRA_PRIORITY_EMERGENCY) */
    long long txStart;     /**< Tick the current transmission started */

    uint32_t tunedHz;      /**< Main carrier received, Hz, 0 if not set */
    long long cellChanged; /**< Tick the radio last moved to another cell */
    uint16_t prevLa;       /**< Location area before the last move */
    uint32_t prevDlFreq;   /**< Main carrier before the last move, Hz */
    bool searching;        /**< Looking for a cell on other frequencies */

    struct tetraCalls recent; /**< Recent calls, newest first */

    uint32_t sdsSrc;          /**< Sender of the last SDS, 0 if none */
    char sds[64];             /**< Last SDS text or status, ASCII */
    long long sdsTime;        /**< Tick of the last SDS */

    uint16_t phaseErr;        /**< Demodulator RMS phase error, % of pi/4 */
    uint16_t overruns;        /**< Sample blocks lost: the radio was too slow */
    uint16_t resyncs;         /**< Burst synchronisation restarts */
    int16_t carrierHz;        /**< Carrier offset estimate */

    /* Field test */
    uint8_t load;        /**< Serving cell load: 0 unknown, 1 low .. 3 high */
    uint8_t nNeighbours; /**< Neighbour cells broadcast */
    struct tetraStatusNeighbour neighbour[TETRA_STATUS_NEIGHBOURS];
    bool time;           /**< Network time known */
    bool timeLocal;      /**< Local time, else UTC */
    uint32_t timeOfDay;  /**< Network time at timeTick, s since midnight */
    uint16_t timeYear;   /**< Network date at timeTick: the year */
    uint16_t timeDay;    /**< and the day of the year, 0 for 1 January */
    long long timeTick;  /**< Tick the network time was received */
    uint8_t roamState;   /**< enum tetraRoamState, TETRA_STATUS_NO_ROAM */
    uint8_t nMeasured;   /**< Carriers of the last measurement */
    struct tetraStatusMeasured measured[TETRA_STATUS_MEASURED];
    long long measuredTime; /**< Tick of the last measurement */
    uint8_t huntPercent; /**< Hunt for a cell, 0 to 100, TETRA_STATUS_NO_HUNT
                              when none runs */
    bool huntAny;        /**< ... for any network (else around a frequency) */
    bool huntRange;      /**< ... in the range typed (huntAny too) */
    uint8_t nNets;       /**< Cells of the last hunt */
    struct tetraStatusNet net[TETRA_STATUS_NETS];
    long long netsTime;  /**< Tick the list was made */
    struct tetraStatusHunt hunt; /**< The hunt's steps and result */
};

/**
 * Copy the current TETRA status.
 *
 * @param out: destination.
 */
void tetra_getStatus(struct tetraStatus *out);

/* For the TETRA mode */
struct tetra_event;

/**
 * Clear the status (new frequency, mode change).
 */
void tetraStatus_reset(void);

/**
 * libtetra event callback: updates the status. Pass it in the libtetra
 * receiver configuration.
 */
void tetraStatus_onEvent(void *user, const struct tetra_event *ev);

/**
 * Mark the burst synchronisation as lost, keeping the cell information.
 *
 * @param overrun: because samples were lost.
 */
void tetraStatus_lostSync(bool overrun);

/**
 * Update the demodulator figures.
 */
void tetraStatus_setDemod(unsigned phaseErr, int carrierHz);

/**
 * Set the main carrier being received, after the radio moved to another
 * cell.
 *
 * @param freq: frequency in Hz.
 */
void tetraStatus_setTuned(uint32_t freq);

/**
 * @param searching: true while looking for a cell on other frequencies.
 */
void tetraStatus_setSearching(bool searching);

/**
 * @param state: cell tracking state, enum tetraRoamState.
 */
void tetraStatus_setRoamState(uint8_t state);

/**
 * Set the result of a signal measurement of cell tracking.
 *
 * @param m: carriers measured, strongest first.
 * @param n: number of carriers, at most TETRA_STATUS_MEASURED are kept.
 */
void tetraStatus_setMeasured(const struct tetraStatusMeasured *m, unsigned n);

/**
 * Stop showing the current call, for example when a new filter excludes it.
 */
void tetraStatus_endCall(void);

/** Messages (SDS) kept, newest first */
#ifndef TETRA_MESSAGES_KEPT
#define TETRA_MESSAGES_KEPT 20
#endif

struct tetraMessage {
    uint32_t src;    /**< Sender SSI */
    uint32_t dst;    /**< Addressee: talkgroup or radio */
    long long time;  /**< Tick it was received */
    uint8_t repeats; /**< Times the same text came again soon after */
    char text[128];  /**< Text or "Status n", ASCII */
};

/** @return the number of messages kept. */
uint8_t tetraStatus_messageCount(void);

/**
 * @param n: 0 for the newest message.
 * @param out: the message.
 * @return false past the oldest.
 */
bool tetraStatus_message(uint8_t n, struct tetraMessage *out);

struct tetraActivityEntry;

/** @return the number of talkgroups and radios in the activity log. */
uint8_t tetraStatus_activityCount(void);

/**
 * Activity log since power on (TetraActivity.h).
 *
 * @param n: 0 for the busiest, by talk time.
 * @param out: its calls, talk time and talk time per hour.
 * @return false past the last.
 */
bool tetraStatus_activity(uint8_t n, struct tetraActivityEntry *out);

/**
 * The call heard now, without copying the whole status (for the call
 * recorder, on each speech frame).
 *
 * @param callId: call identifier.
 * @param dst: called group or SSI, 0 if unknown.
 * @param talker: talking party, 0 if unknown.
 * @param group: a group call.
 * @param la: location area of the cell.
 * @return false if no call is known.
 */
bool tetraStatus_callNow(uint16_t *callId, uint32_t *dst, uint32_t *talker,
                         bool *group, uint16_t *la);

/**
 * The network's date and time now.
 *
 * @param year: year.
 * @param day: day of the year, 0 for 1 January.
 * @param sec: seconds since midnight.
 * @param local: local time, else UTC.
 * @return false if the network has not sent the time.
 */
bool tetraStatus_timeNow(uint16_t *year, uint16_t *day, uint32_t *sec,
                         bool *local);

/**
 * Set the traffic carrier being followed.
 *
 * @param freq: carrier frequency in Hz, 0 when on the main carrier.
 */
void tetraStatus_setFollow(uint32_t freq);

/**
 * Ask the receiver to search for the best signal among the known carriers.
 * Called by the UI.
 */
void tetraStatus_requestSearch(void);

/**
 * @return a number that changes with every search request, for the
 * receiver to notice a new one.
 */
uint8_t tetraStatus_searchRequests(void);

/**
 * Ask the receiver to hunt for a cell on frequencies nothing is known about
 * (TetraHunt.h). Called by the UI. Asked right after a change to T mode, it
 * starts once the receiver runs.
 *
 * @param mode: enum tetraHuntMode: around the frequency tuned, every TETRA
 * band, or a range.
 * @param from, to: the range's limits as typed, Hz, 0 not set
 * (tetraHunt_range()).
 */
void tetraStatus_requestHunt(uint8_t mode, uint32_t from, uint32_t to);

/**
 * @return a number that changes with every hunt request.
 */
uint8_t tetraStatus_huntRequests(void);

/**
 * The last hunt asked for.
 *
 * @param from, to: the range's limits, as asked for.
 * @return enum tetraHuntMode.
 */
uint8_t tetraStatus_huntRequested(uint32_t *from, uint32_t *to);

/**
 * @return whether the last hunt asked for has neither started nor been
 * stopped (tetraStatus_requestHuntStop()) and is recent: the receiver may
 * have been starting.
 */
bool tetraStatus_huntPending(void);

/** The receiver has seen to the last hunt asked for. */
void tetraStatus_huntTaken(void);

/**
 * Ask the receiver to go to a network of the last hunt's list. Called by
 * the UI.
 *
 * @param index: place in the list, from 0.
 */
void tetraStatus_requestNet(uint8_t index);

/** @return a number that changes with every request of a network. */
uint8_t tetraStatus_netRequests(void);

/** @return the place of the last network requested. */
uint8_t tetraStatus_netRequested(void);

/**
 * Ask the receiver to stop the hunt running, or the one asked for that has
 * not started yet (none: nothing).
 * Called by the UI.
 */
void tetraStatus_requestHuntStop(void);

/** @return a number that changes with every request to stop a hunt. */
uint8_t tetraStatus_huntStopRequests(void);

/**
 * Ask the receiver to go to a cell found before (the finder's History),
 * as to a network of the hunt's list. Called by the UI.
 *
 * @param hz: its main carrier.
 */
void tetraStatus_requestCell(uint32_t hz);

/** @return a number that changes with every request of a cell. */
uint8_t tetraStatus_cellRequests(void);

/** @return the frequency of the last cell requested, Hz. */
uint32_t tetraStatus_cellRequested(void);

/** @return whether the last cell asked for has not been seen to
 * (tetraStatus_cellTaken()) and is recent, as tetraStatus_huntPending(). */
bool tetraStatus_cellPending(void);

/** The receiver has seen to the last cell asked for. */
void tetraStatus_cellTaken(void);

/**
 * The cells the hunts found since power on (each list handed to
 * tetraStatus_setNets goes in), newest first.
 *
 * @param out: TETRA_HUNT_HISTORY places.
 * @return how many there are.
 */
unsigned tetraStatus_history(struct tetraHuntSeen *out);

/**
 * The progress of a hunt, for the UI.
 *
 * @param percent: 0 to 100, or TETRA_STATUS_NO_HUNT when it ended.
 * @param mode: enum tetraHuntMode.
 */
void tetraStatus_setHunt(uint8_t percent, uint8_t mode);

/**
 * What a hunt is doing, for its screen.
 *
 * @param phase: enum tetraHuntPhase.
 * @param tryIndex: trying: the carrier tuned, from 0.
 * @param tries: carriers to try.
 * @param hz: measured or tuned now.
 * @param lo, hi: the span swept, Hz.
 */
void tetraStatus_setHuntStep(uint8_t phase, uint8_t tryIndex, uint8_t tries,
                             uint32_t hz, uint32_t lo, uint32_t hi);

/**
 * How a hunt ended (TETRA_STATUS_HUNT_NONE as it starts).
 *
 * @param result: enum tetraStatusHuntResult.
 * @param hz: where it ended.
 * @param mcc, mnc: the network there, 0 unknown.
 * @param nets: networks listed.
 */
void tetraStatus_setHuntResult(uint8_t result, uint32_t hz, uint16_t mcc,
                               uint16_t mnc, uint8_t nets);

/**
 * The networks a hunt found.
 *
 * @param n: the networks, strongest first.
 * @param count: how many, at most TETRA_STATUS_NETS are kept.
 */
void tetraStatus_setNets(const struct tetraStatusNet *n, unsigned count);

/**
 * Ask the receiver to stop playing and showing the call on, until it ends.
 * Called by the UI (red during a call).
 */
void tetraStatus_requestSkip(void);

/**
 * @return a number that changes with every skip request.
 */
uint8_t tetraStatus_skipRequests(void);

/**
 * @return true while locked to a TMO downlink or a DMO channel.
 */
bool tetraStatus_sync(void);

/**
 * @return true while the call shown and played is to or from an alarm
 * talkgroup: its speech goes over anything playing.
 */
bool tetraStatus_alarmCall(void);

/**
 * @return the main carrier of the cell received while locked to it, Hz; 0
 * if not locked or not known.
 */
uint32_t tetraStatus_cellFreq(void);

/*
 * Receiver diagnostics, for test and remote control. Read without locking:
 * each field is consistent, the set is approximately so.
 */
struct tetraDiag {
    uint32_t crcOk;      /**< Downlink blocks that passed the CRC, total */
    uint32_t realigned;  /**< libtetra slot grid moves */
    bool locked;         /**< libtetra lock */
    uint32_t reacquired; /**< Demodulator re-acquisitions */
    uint32_t slips;      /**< Demodulator timing jumps followed */
    uint32_t symbols;    /**< Symbols since the last (re)acquisition */
    unsigned phaseErr;   /**< RMS phase error, % of pi/4 */
    int carrierHz;       /**< Carrier offset */
    int clockPpm;        /**< Sample clock offset */
    bool dmoLocked;      /**< libtetra DMO lock */
    uint32_t dmoBursts;  /**< DMO: bursts demodulated, noise included */
    uint32_t dmoGood;    /**< DMO: clear bursts */
    uint32_t updateMax;  /**< Longest processing of a 30 ms block, ms */
    bool eqSeed;         /**< Equalizer started from the measured taps */
    float eq[9];         /**< Equalizer taps */
    uint8_t inPeak;      /**< Input's last second: peak, % of full scale */
    uint8_t inClip;      /**< Its samples at full scale, % */
    int8_t inMean;       /**< Its mean, % of full scale */
};

/**
 * Copy the receiver diagnostics (TETRA mode only, defined by the opmode).
 */
void tetra_getDiag(struct tetraDiag *out);

/*
 * CONFIG_TETRA_RESTORE (the RT-950): the input probe. Each step takes one
 * thing away for a second and notes what the converter reads.
 */
#define TETRA_PROBE_STEPS 8

struct tetraProbe {
    uint8_t done;    /**< Steps measured, 0: never run */
    bool running;
    uint16_t regs[2]; /**< REG_47 and REG_48 as the chip reads them back */
    struct {
        uint8_t low, high; /**< % of samples at the bottom and top rail */
        int8_t mean;       /**< % of full scale from the middle */
    } step[TETRA_PROBE_STEPS];
};

/** Run the probe, or clear what it found if it has finished */
void tetra_probeStart(bool run);
void tetra_getProbe(struct tetraProbe *out);

/**
 * Restart the receiver from scratch at its next update.
 *
 * @param seedEqualizer: start the equalizer from the measured taps
 * (CONFIG_TETRA_EQ_INIT) rather than a pass-through.
 */
void tetra_requestReset(bool seedEqualizer);

/**
 * Set the frequency correction (CONFIG_TETRA_AFC), live and stored, for
 * the loop to go on from: to undo a correction learned wrong.
 *
 * @param hz: the correction, Hz.
 */
void tetra_setAfc(int32_t hz);

/**
 * The frequency correction in use (CONFIG_TETRA_AFC).
 *
 * @param working: set to whether the loop is measuring now (blocks decode
 * and readings are taken), to show it at work.
 * @return the correction applied to the receiver, Hz.
 */
int32_t tetra_afcHz(bool *working);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_TETRA_STATUS_H */
