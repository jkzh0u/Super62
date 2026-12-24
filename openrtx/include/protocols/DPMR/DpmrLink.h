/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_DPMR_LINK_H
#define OPENRTX_DPMR_LINK_H

#include <stdbool.h>
#include <stdint.h>
#include "protocols/DPMR/DpmrCoding.h"
#include "protocols/NXDN/NxdnDemod.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * dPMR receiver, conventional voice (dPMR446, Mode 1, Mode 2): NXDN's
 * demodulator with dPMR's sync words, then the headers, the control channel
 * of the payload frames and the end frame (DpmrCoding.h).
 *
 * Joined late as it is from the start: a call opens on payload frames, FS2
 * then two frames, once their CRCs say that they are dPMR: both, or one if a
 * header was just heard or the pair before had one too. The first pair's
 * speech waits for it, so noise is never played. What a header said (IDs,
 * channel code) names the call it opens; without one the IDs come from the
 * control channels, 160 ms each.
 *
 * Not here: Mode 3's beacon channel, data, packet data (FS4).
 */

/** Payload frames with nothing right in them before a call has ended, its
 * end frame not heard: 320 ms */
#define DPMR_LINK_LOST_FRAMES 4

struct dpmrCall {
    bool calledKnown, ownKnown, codeKnown;
    uint32_t called; /**< Who it is to, 24 bits (dpmr_idText()) */
    uint32_t own;    /**< Who talks */
    uint8_t code;    /**< Channel code, 0 to 63 */
    uint8_t mode;    /**< DPMR_M_x */
    uint8_t version; /**< DPMR_V_x */
    uint8_t format;
    bool emergency;
    bool late;       /**< No header heard */
    bool scrambled;  /**< Version "manufacturer specific": what radios with
                          the 15-bit voice scrambler send, by dsd-neo and
                          DSD-FME; not in the standard */
    bool otherVocoder; /**< The speech is not AMBE+2 3600x2450 */
};

enum dpmrEventType {
    DPMR_EV_LOCK,   /**< Lock gained or lost */
    DPMR_EV_CALL,   /**< A call started, was named or changed, or ended */
    DPMR_EV_VOICE,  /**< Voice frames */
    DPMR_EV_HEADER, /**< A header, of any type */
};

enum dpmrCallWhat {
    DPMR_CALL_START,
    DPMR_CALL_UPDATE,
    DPMR_CALL_END,
};

struct dpmrEvent {
    enum dpmrEventType type;
    union {
        struct {
            bool locked;
        } lock;
        struct {
            enum dpmrCallWhat what;
            bool endHeard; /**< DPMR_CALL_END: by its end frame */
            struct dpmrCall call;
        } call;
        struct {
            const uint8_t *bits; /**< DPMR_TCH_FRAMES frames of 72 bits */
            const uint8_t *soft; /**< Each bit's reliability */
            bool scrambled;
            uint8_t pos; /**< First frame's place in the superframe (frame * 4,
                              0 to 12), where the scrambler's keystream is */
        } voice;
        struct {
            struct dpmrHeader header;
            int code; /**< Channel code, -1 if not read */
        } header;
    } u;
};

typedef void (*dpmrLinkEventFn)(void *user, const struct dpmrEvent *ev);

struct dpmrLink {
    struct nxdnDemod demod;
    bool locked;
    bool active; /**< A call is on */
    struct dpmrCall call;

    /* A header heard: names the call that follows it */
    bool headerKnown;
    struct dpmrHeader header;
    int headerCode;
    uint32_t headerAt; /**< Sample it ended at */

    /* The pair of payload frames: FS2's, then the one after it */
    bool pairSync;     /**< Its FS2 was found */
    bool firstOk;      /**< Its first frame's CRC passed */
    bool lastPairOk;   /**< One CRC at least of the pair before */
    uint16_t idHigh;   /**< Upper half of the ID of the first frame */
    uint8_t fn;        /**< Of the last frame */
    bool speech;       /**< The last frame read has speech in it */
    uint8_t lost;      /**< Frames in a row with nothing right */
    /* The first frame's speech, until the second says if it is a call */
    bool held;
    uint8_t heldBits[DPMR_TCH_FRAMES * DPMR_TCH_BITS];
    uint8_t heldSoft[DPMR_TCH_FRAMES * DPMR_TCH_BITS];

    /* The vocoder check: bit errors in the last frames' first code word */
    uint8_t c0[2 * DPMR_TCH_FRAMES];
    uint8_t c0At, c0Count;

    /* Statistics */
    uint32_t goodFrames, badFrames;
    float error; /**< Symbol error of the frames, smoothed */
    dpmrLinkEventFn onEvent;
    void *user;
};

/**
 * Initialise.
 *
 * @param l: receiver.
 * @param onEvent: called for each event, from dpmrLink_process().
 * @param user: passed to onEvent.
 */
void dpmrLink_init(struct dpmrLink *l, dpmrLinkEventFn onEvent, void *user);

/** Forget the signal (retune, gap in the samples): a call on ends */
void dpmrLink_reset(struct dpmrLink *l);

/**
 * Process discriminator samples.
 *
 * @param samples: 48 kHz samples.
 */
void dpmrLink_process(struct dpmrLink *l, const int16_t *samples, unsigned n);

/** Handle one frame: called by the demodulator */
void dpmrLink_frame(void *link, const struct nxdnFrame *f);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_DPMR_LINK_H */
