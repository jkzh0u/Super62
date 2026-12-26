/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPENRTX_DMR_TRUNK_H
#define OPENRTX_DMR_TRUNK_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * DMR Tier III trunking (ETSI TS 102 361-4), receive only: the control
 * channel's control signalling blocks (CSBK, and MBC with absolute channel
 * parameters), and following a voice call from the control channel to the
 * frequency and timeslot it is granted, and back.
 *
 * A grant names its channel by a logical channel number. Its frequency is
 * the grant's own (appended absolute parameters, logical channel 0xFFF),
 * else the channel list's (DMR_CHANNEL(..., LCN(n), TRUNK)), else what the
 * system said it is earlier (an absolute grant, or a Chan_Freq broadcast).
 * No formula gives it otherwise.
 *
 * Standard feature set (FID 0) only: MOTOTRBO Capacity Plus and Connect
 * Plus and Hytera XPT are not Tier III and are not followed. A protected
 * CSBK, or one with another CRC mask (restricted access), is ignored.
 *
 * Opcodes and bit layouts: ETSI TS 102 361-4 (clause 7), checked against
 * the open source decoders DSD-neo (src/protocol/dmr/dmr_csbk.c,
 * dmr_abs_params.c, dmr_block.c) and DSD-FME; CRC masks: ETSI TS 102 361-1
 * B.3.12. No code taken from them.
 *
 * No hardware here: the DMR mode retunes as dmrTrunk_target() says.
 */

/** Listed channels of trunked systems (DMR_CHANNEL ... CC or TRUNK) */
#ifndef DMR_TRUNK_LISTED /* Fewer on a radio short of RAM */
#define DMR_TRUNK_LISTED 96
#endif
/** Logical channel frequencies the system itself said */
#ifndef DMR_TRUNK_LEARNT /* Fewer on a radio short of RAM */
#define DMR_TRUNK_LEARNT 32
#endif
/** Control channel frequencies heard, kept (never transmitted on) */
#define DMR_TRUNK_CC_KEPT 8
/** A control channel this recently heard: its grants are followed, ms */
#define DMR_TRUNK_CC_FRESH_MS 5000
/** No voice this long after tuning to a granted channel: back, ms */
#define DMR_TRUNK_ACQUIRE_MS 3000
/** No voice this long after the last: the call is over, ms */
#define DMR_TRUNK_HANG_MS 3000
/** A call left (encrypted, red key) is not followed again until its grants
 *  have stopped this long, ms */
#define DMR_TRUNK_SKIP_MS 4000
/** A grant with nothing there is not tried again for this long, ms */
#define DMR_TRUNK_EMPTY_MS 2000
/** Longest from an MBC header to its continuation, ms (two timeslots of
 *  one channel are 60 ms apart, and the receiver works in 30 ms blocks) */
#define DMR_TRUNK_MBC_MS 200

enum dmrTrunkMsgType {
    DMR_TRUNK_MSG_NONE,
    DMR_TRUNK_MSG_ALOHA,     /**< C_ALOHA: a control channel */
    DMR_TRUNK_MSG_BCAST,     /**< C_BCAST: a control channel */
    DMR_TRUNK_MSG_CHAN_FREQ, /**< C_BCAST Chan_Freq: lcn is on hz */
    DMR_TRUNK_MSG_GRANT,     /**< PV_GRANT, TV_GRANT or BTV_GRANT */
    DMR_TRUNK_MSG_CLEAR,     /**< P_CLEAR */
};

struct dmrTrunkMsg {
    enum dmrTrunkMsgType type;
    uint16_t lcn;   /**< Logical channel; 0 none */
    uint8_t slot;   /**< Grant: timeslot, 1 or 2 */
    bool group;     /**< Grant: group call. Clear: dst is a talkgroup */
    bool emergency;
    uint32_t dst;   /**< Talkgroup or radio */
    uint32_t src;
    uint32_t hz;    /**< Downlink of absolute parameters, 0 none */
    int8_t cc;      /**< Colour code of an absolute grant, -1 unknown */
};

/**
 * Decode a CSBK, its CRC and feature set checked.
 *
 * @param info: the burst's 12 bytes after FEC.
 * @param out: destination.
 * @return true if it is one of the messages above.
 */
bool dmrTrunk_parseCsbk(const uint8_t info[12], struct dmrTrunkMsg *out);

/**
 * Decode an MBC of one continuation block with absolute parameters: a
 * grant on logical channel 0xFFF, or C_BCAST Chan_Freq.
 *
 * @param header: the MBC header's 12 bytes.
 * @param cont: the continuation's 12 bytes.
 * @param out: destination.
 * @return true if both CRCs pass and it is one of those.
 */
bool dmrTrunk_parseMbc(const uint8_t header[12], const uint8_t cont[12],
                       struct dmrTrunkMsg *out);

enum dmrTrunkAction {
    DMR_TRUNK_STAY,
    DMR_TRUNK_FOLLOW, /**< Listen to dmrTrunk_target(), timeslot t->slot */
    DMR_TRUNK_RETURN, /**< Back to dmrTrunk_target(), the control channel */
};

struct dmrTrunkChannel {
    uint32_t hz;
    uint16_t lcn;  /**< 0: not given */
    uint8_t site;  /**< Which run of CC and TRUNK lines, 0 none */
    bool control;
};

struct dmrTrunk {
    /* The frequency tuned, a control channel if heard or listed as one */
    uint32_t ccHz;
    long long ccAt; /**< When last heard as one */
    bool ccSeen;    /**< C_ALOHA or C_BCAST heard here */
    bool ccListed;  /**< The list marks it CC */
    /* The call followed */
    bool away;
    bool voice;     /**< Heard there */
    bool group;
    uint8_t slot;
    int8_t cc;      /**< Its colour code if the grant said, else -1 */
    uint16_t lcn;
    uint32_t trafficHz;
    uint32_t dst;
    uint32_t src;
    long long tunedAt;
    long long lastVoice;
    const char *why; /**< Why it came back, for the log */
    /* Calls not to follow */
    bool skipOn;
    uint32_t skipDst;
    long long skipLast;
    bool emptyOn;
    uint32_t emptyDst;
    long long emptyUntil;
    /* Of the last grant whose channel has no frequency, for the log */
    uint16_t unknownLcn;
    /* MBC headers waiting for their continuation, by timeslot - 1 */
    bool mbcOn[2];
    long long mbcAt[2];
    uint8_t mbc[2][12];
    /* Kept by dmrTrunk_init() */
    uint8_t nListed;
    uint8_t nLearnt;
    uint8_t nCc;
    uint8_t site;   /**< Of the list, while it is read */
    bool inCcs;
    struct dmrTrunkChannel listed[DMR_TRUNK_LISTED];
    struct {
        uint16_t lcn;
        uint32_t hz;
    } learnt[DMR_TRUNK_LEARNT];
    uint32_t ccKept[DMR_TRUNK_CC_KEPT];
};

/** Forget everything (at first use: PSRAM is not zeroed at boot) */
void dmrTrunk_clear(struct dmrTrunk *t);

/**
 * A new frequency is tuned (not by the follower): no call, the list to be
 * read again. What the system said of its channels is kept only if the
 * frequency is the same as before.
 */
void dmrTrunk_init(struct dmrTrunk *t, uint32_t hz);

/**
 * A DMR channel of the list marked CC or TRUNK, in list order: a run of CC
 * lines and the TRUNK lines after it are one site, and logical channel
 * numbers are looked up in the control channel's site.
 *
 * @param t: follower.
 * @param hz: its frequency.
 * @param lcn: its logical channel number, 0 none.
 * @param control: marked CC.
 */
void dmrTrunk_addChannel(struct dmrTrunk *t, uint32_t hz, uint16_t lcn,
                         bool control);

/** @return the frequency of a logical channel, 0 if not known */
uint32_t dmrTrunk_lcnHz(const struct dmrTrunk *t, uint16_t lcn);

/**
 * A data burst of a base station: a CSBK, or a part of an MBC.
 *
 * @param t: follower.
 * @param slot: timeslot it came in, 1 or 2.
 * @param dataType: the slot type's data type.
 * @param info: its 12 bytes, NULL if the FEC failed.
 * @param now: ms.
 * @param out: destination.
 * @return true if a message is complete.
 */
bool dmrTrunk_burst(struct dmrTrunk *t, uint8_t slot, uint8_t dataType,
                    const uint8_t *info, long long now,
                    struct dmrTrunkMsg *out);

/**
 * @param t: follower.
 * @param m: the message.
 * @param slot: timeslot it came in.
 * @param hold: talkgroup held, 0 none.
 * @param now: ms.
 */
enum dmrTrunkAction dmrTrunk_message(struct dmrTrunk *t,
                                     const struct dmrTrunkMsg *m,
                                     uint8_t slot, uint32_t hold,
                                     long long now);

/**
 * A voice burst on the traffic channel.
 *
 * @param playable: not encrypted, or decrypted with the user's key.
 */
enum dmrTrunkAction dmrTrunk_voice(struct dmrTrunk *t, uint8_t slot,
                                   bool playable, long long now);

/** A link control names the call of a timeslot on the traffic channel */
enum dmrTrunkAction dmrTrunk_call(struct dmrTrunk *t, uint8_t slot, bool group,
                                  uint32_t dst, long long now);

/** Time passing: nothing there, the call over, another talkgroup held */
enum dmrTrunkAction dmrTrunk_tick(struct dmrTrunk *t, uint32_t hold,
                                  long long now);

/** Leave the call followed (red key), and not follow it again */
enum dmrTrunkAction dmrTrunk_leave(struct dmrTrunk *t, long long now);

/** @return the frequency to listen on */
uint32_t dmrTrunk_target(const struct dmrTrunk *t);

/**
 * @return true if hz belongs to a trunked system (heard, listed, or said by
 * one), or a call is being followed: never transmitted on.
 */
bool dmrTrunk_txRefused(const struct dmrTrunk *t, uint32_t hz);

#ifdef __cplusplus
}
#endif

#endif /* OPENRTX_DMR_TRUNK_H */
