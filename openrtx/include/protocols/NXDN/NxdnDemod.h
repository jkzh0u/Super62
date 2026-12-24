/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_NXDN_DEMOD_H
#define OPENRTX_NXDN_DEMOD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * NXDN physical layer receiver: 4FSK from the 48 kHz output of an FM
 * discriminator (the radio's flat RX audio), cut into frames of 192 symbols.
 * Two rates, set by the user as the sync word is the same in both:
 *  - NXDN48 (6.25 kHz channels): 2400 symbols/s, 80 ms frames, outer
 *    symbols +-1050 Hz
 *  - NXDN96 (12.5 kHz channels): 4800 symbols/s, 40 ms frames, +-2400 Hz
 *
 *  1. two samples averaged into one: 24 kHz, 10 samples per symbol (NXDN96
 *     5, its frames then sampled between them where the timing says)
 *  2. the receive filter of NXDN TS 1-A: root raised cosine (alpha 0.2)
 *     times the inverse sinc, for transmitters' root raised cosine times
 *     the sinc
 *  3. synchronisation: the frame sync word (FSW), 10 symbols at the start of
 *     every frame (-3 +1 -3 +3 -3 -3 +3 +3 -1 +3); its best fit gives the
 *     symbol timing, the DC offset and the deviation, and its sign the
 *     discriminator's polarity
 *  4. frames: 192 symbols from the FSW, one after the other; a frame
 *     without its FSW found is cut where it should be, up to 320 ms
 *     (NXDN_DEMOD_MISSED). The DC offset found on the FSW is tracked across the
 *     frame's symbols, as it wanders within 80 ms on the C62
 *
 * dPMR (protocols/DPMR/) has the same modulation and frame length as NXDN48
 * but other sync words, and one only every second frame: a struct
 * nxdnSyncWords describes it (nxdnDemod_setSync()), NXDN's being the default.
 *
 * A frame is handed over as 384 bits, two per symbol as DMR's (the first
 * bit the sign: dibit 01 is +3, 00 +1, 10 -1, 11 -3), with each bit's
 * reliability, still scrambled (NxdnLink.h descrambles).
 */

#define NXDN_DEMOD_IN_RATE 48000
#define NXDN_DEMOD_DECIMATION 2
#define NXDN_DEMOD_SPS 10 /* NXDN48; NXDN96 half */
#define NXDN_DEMOD_RRC_TAPS 81 /* +-4 symbols */
#define NXDN_DEMOD_RING 4096   /* Filtered samples kept, power of two */
#define NXDN_DEMOD_MISSED 4    /* Frames without FSW before the lock goes,
                                  NXDN48; NXDN96 twice as many */

#define NXDN_FRAME_SYMBOLS 192
#define NXDN_FRAME_BITS 384
#define NXDN_FSW_SYMBOLS 10
#define NXDN_DEMOD_SYNC_MAX 24 /**< Longest sync word, symbols */

/** Transmission rate; zero is the older, NXDN48 only, behaviour */
enum nxdnRate {
    NXDN_RATE_48 = 0, /**< 4800 bit/s, 6.25 kHz */
    NXDN_RATE_96 = 1, /**< 9600 bit/s, 12.5 kHz */
};

/**
 * The sync words of a signal, their symbols in units of the outer level
 * (+-1, +-1/3)
 */
struct nxdnSyncWords {
    const float *frame;    /**< At the start of a frame */
    uint8_t frameSymbols;  /**< Its length */
    uint8_t every;         /**< One each this many frames (NXDN 1, dPMR 2) */
    const float *header;   /**< Before a call's header; NULL if none. Looked
                                for until a frame of the lock decoded */
    uint8_t headerSymbols; /**< Its length */
    uint8_t headerLength;  /**< The header's symbols, its sync included, up
                                to NXDN_FRAME_SYMBOLS */
};

struct nxdnFrame {
    uint8_t bits[NXDN_FRAME_BITS]; /**< One bit per byte, FSW first */
    uint8_t soft[NXDN_FRAME_BITS]; /**< Each bit's reliability, 0 to 255 */
    bool syncFound;  /**< Its FSW was found (else cut by the flywheel) */
    float syncScore; /**< FSW correlation, 0 to 1 */
    float level;     /**< Outer symbol level, in input units */
    float dc;        /**< DC offset of the discriminator, input units */
    float error;     /**< RMS distance of the symbols from the ideal, as a
                          fraction of the outer level */
    uint32_t index;  /**< Frame count since the lock */
    uint8_t part;    /**< Frames since the last one that starts with the sync
                          word (always 0 but for dPMR) */
    bool header;     /**< Not a frame but a header, headerLength symbols: may
                          come without a lock */
    bool inverted;   /**< Found with its sign inverted */
};

typedef void (*nxdnDemodFrameFn)(void *user, const struct nxdnFrame *f);

/** A sync word to fit: its symbols, their mean and variance */
struct nxdnSyncFit {
    const float *u;
    uint8_t n;
    float mean, var;
};

struct nxdnDemod {
    uint8_t rate; /**< enum nxdnRate, kept through a reset */
    const struct nxdnSyncWords *words; /**< Kept through a reset */
    struct nxdnSyncFit sync, headerSync;

    /* Decimation and filter */
    float pending; /**< First sample of a pair */
    bool havePending;
    float in[2 * NXDN_DEMOD_RRC_TAPS];
    unsigned inPos;
    float ring[NXDN_DEMOD_RING];
    uint32_t n; /**< Filtered samples so far */

    /* Sync search */
    bool locked;
    bool candidate;
    uint32_t candidateEnd;
    float peakLevel; /**< Best fitted level around the expected FSW */
    float peakScore;
    float peakDc;
    uint32_t peakAt;

    /* Frame timing, once locked */
    bool trusted;    /**< Set by the link layer: a frame of this lock decoded */
    uint32_t syncAt; /**< Centre of the last FSW symbol of the next frame */
    bool syncFound;
    bool decided;    /**< Whether this frame's FSW was found is known */
    float syncScore;
    unsigned missed;
    uint32_t frames;
    float level, dc;
    float frac;             /**< NXDN96: the symbols' centres this much of a
                                 sample after syncAt, -0.5 to 0.5 */
    uint8_t part;           /**< Of the next frame (struct nxdnFrame) */
    bool inverted;          /**< The FSW was found with its sign inverted */
    bool polarityKnown;     /**< A frame decoded: inverted is the receiver's
                                 polarity, and the search keeps to it */

    /* The header sync word's best fit so far */
    float headerLevel, headerDc, headerScore; /**< Level 0: none */
    uint32_t headerAt;      /**< Centre of its last symbol */
    bool headerInverted;

    struct nxdnFrame frame; /**< The one being handed over (off the stack) */
    nxdnDemodFrameFn onFrame;
    void *user;
};

/**
 * Initialise.
 *
 * @param d: demodulator.
 * @param onFrame: called for each frame, from nxdnDemod_process().
 * @param user: passed to onFrame.
 */
void nxdnDemod_init(struct nxdnDemod *d, nxdnDemodFrameFn onFrame, void *user);

/**
 * Forget the signal (retune, gap in the samples); the polarity, once a
 * frame decoded, is kept: it is the receiver's.
 */
void nxdnDemod_reset(struct nxdnDemod *d);

/**
 * Set the transmission rate received (NXDN48 after nxdnDemod_init()), and
 * forget the signal.
 */
void nxdnDemod_setRate(struct nxdnDemod *d, enum nxdnRate rate);

/**
 * Set the sync words looked for (NXDN's after nxdnDemod_init()), and forget
 * the signal. At NXDN_RATE_48 only.
 *
 * @param words: kept, not copied.
 */
void nxdnDemod_setSync(struct nxdnDemod *d, const struct nxdnSyncWords *words);

/**
 * Process discriminator samples.
 *
 * @param d: demodulator.
 * @param samples: 48 kHz samples.
 * @param n: number of samples.
 */
void nxdnDemod_process(struct nxdnDemod *d, const int16_t *samples, unsigned n);

/**
 * @return true while locked to a signal's frames.
 */
bool nxdnDemod_locked(const struct nxdnDemod *d);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_NXDN_DEMOD_H */
