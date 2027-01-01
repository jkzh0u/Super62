/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "rtx/rtx.h"
#include <stdio.h>
#include <string.h>
#ifdef __ZEPHYR__
#include <zephyr/kernel.h>
#endif
#include "core/replay.h"
#include "core/state.h"
#ifdef CONFIG_DMR_RESTORE
#include "core/lows_restore.h"
#endif
#include "interfaces/audio.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "protocols/DMR/DmrSpeech.h"
#include "protocols/DPMR/DpmrLink.h"
#include "protocols/DPMR/DpmrStatus.h"
#include "protocols/DPMR/DpmrVoice.h"
#include "rtx/OpMode_DMR.hpp"
#include "rtx/OpMode_DPMR.hpp"
#ifdef CONFIG_DPMR_TX
#include "protocols/DMR/DmrMod.h"
#include "protocols/DMR/DmrTxVoice.h"
#include "protocols/DPMR/DpmrTx.h"
#include "protocols/M17/DSP.hpp"
#include "protocols/NXDN/NxdnTx.h"
#ifdef CONFIG_ROGER_BEEP
#include "core/roger_beep.h"
#endif
#endif
#ifdef CONFIG_CHLIST
#include "core/chlist.h"
#include "core/keyring.h"
#ifdef PLATFORM_C62
#include "c62_keys.h"
#endif
#endif
#ifdef CONFIG_YSF
#include "protocols/YSF/YsfDemod.h"
#endif
#ifdef CONFIG_TETRA_LOG
#include "protocols/TETRA/TetraLog.h"
#endif

/* 30 ms per half buffer, as DMR's */
#define HALF_SAMPLES 1440

/* Samples dropped after starting: the receiver and audio path settle */
#define SETTLE_SAMPLES (NXDN_DEMOD_IN_RATE / 10)

/* Signal summary in the log this often, ms */
#define LOG_SIGNAL_MS 10000

/* The receive log is the TETRA one: dPMR's lines start with "dpmr" */
#ifdef CONFIG_TETRA_LOG
#define RLOG(...) tetraLog_printf(getTick(), __VA_ARGS__)
#else
#define RLOG(...) \
    do {          \
    } while (0)
#endif

/*
 * Large state: static, one mode runs at a time. The sample buffer is DMR's
 * (OpMode_DMR.cpp, the same size), the receiver in the memory of the D-STAR
 * and YSF ones (OpMode_DV.cpp), which clear it when they start, as this does
 */
extern int16_t dmrBaseband[2 * HALF_SAMPLES];
#ifdef CONFIG_DMR_RESTORE
static struct lowsRestore lows;
#endif
#define baseband dmrBaseband
#ifdef CONFIG_YSF
union dvReceivers;
extern union dvReceivers dvReceiver;
static_assert(sizeof(struct dpmrLink) <= sizeof(struct ysfDemod),
              "dPMR's receiver in YSF's memory");
static struct dpmrLink &receiver =
    *reinterpret_cast<struct dpmrLink *>(&dvReceiver);
#elif defined(CONFIG_DMR_SECTION)
static struct dpmrLink receiver __attribute__((section(CONFIG_DMR_SECTION)));
#else
static struct dpmrLink receiver;
#endif

static struct dpmrVoice voice;
static enum dpmrKeyState keyState; /* Of the call on */
static uint32_t rxHz;
#ifdef CONFIG_TETRA_LOG
static long long lastSignalLog;
#endif

/** The IDs and channel code of a call, for the log */
static const char *callText(const struct dpmrCall *c)
{
    static char text[64];
    char to[DPMR_ID_TEXT] = "?", from[DPMR_ID_TEXT] = "?", code[12] = "";
    if (c->calledKnown)
        dpmr_idText(c->called, to);
    if (c->ownKnown)
        dpmr_idText(c->own, from);
    if (c->codeKnown)
        snprintf(code, sizeof(code), ", code %u", c->code);
    snprintf(text, sizeof(text), "to %s from %s%s", to, from, code);
    return text;
}

/** A call started or was named: what it is, for the call history */
static void callSeen(const struct dpmrCall *c)
{
#ifdef CONFIG_REPLAY
    struct replayTag tag;
    memset(&tag, 0, sizeof(tag));
    tag.mode = OPMODE_DPMR;
    tag.hz = rxHz;
    strncpy(tag.channel, state.channel.name, sizeof(tag.channel) - 1);
    if (c->ownKnown)
        dpmr_idText(c->own, tag.from);
    if (c->calledKnown)
        dpmr_idText(c->called, tag.to);
    replay_setTag(&tag);
#else
    (void)c;
#endif
}

/** The scrambler key the user entered for the channel, 0 if none */
static uint16_t channelKey(void)
{
#ifdef CONFIG_CHLIST
    int ch = state_listChannel(OPMODE_DPMR);
    const struct keyringEntry *e = keyring_find(KEYRING_PROTO_DPMR, 0, ch);
    if (e != NULL && e->alg == KEYRING_ALG_NXDN_SCRAMBLER)
        return (uint16_t)(e->key[0] | ((uint16_t)e->key[1] << 8));
#endif
    return 0;
}

static void playVoice(const struct dpmrEvent *ev)
{
    if (!ev->u.voice.scrambled) {
        dmrSpeech_frames(ev->u.voice.bits, ev->u.voice.soft, DPMR_TCH_FRAMES);
        return;
    }
    uint16_t key = channelKey();
    enum dpmrKeyState k = dpmrVoice_scrambled(&voice, ev->u.voice.bits, key,
                                              ev->u.voice.pos);
    if (k != keyState) {
        keyState = k;
        dpmrStatus_setKey(k);
        RLOG("dpmr scrambled call: %s",
             (k == DPMR_KEY_OK)   ? "descrambled with the channel's key" :
             (k == DPMR_KEY_NONE) ? "no key for the channel, muted" :
                                    "no speech with the channel's key, muted");
    }
    if (k == DPMR_KEY_OK)
        dmrSpeech_framesScrambled(ev->u.voice.bits, ev->u.voice.soft,
                                  DPMR_TCH_FRAMES, key, ev->u.voice.pos);
}

static void onEvent(void *user, const struct dpmrEvent *ev)
{
    (void)user;
    /* False for a call stopped on the keypad or on another channel code */
    if (!dpmrStatus_onEvent(ev, getTick()))
        return;

    switch (ev->type) {
        case DPMR_EV_LOCK:
            RLOG("dpmr %s", ev->u.lock.locked ? "locked" : "lock lost");
            break;
        case DPMR_EV_HEADER:
            RLOG("dpmr header type %u, call info %u/%u, mode %u, version %u",
                 ev->u.header.header.type, ev->u.header.header.ciType,
                 ev->u.header.header.ci, ev->u.header.header.mode,
                 ev->u.header.header.version);
            break;
        case DPMR_EV_CALL: {
            const struct dpmrCall *c = &ev->u.call.call;
            if (ev->u.call.what == DPMR_CALL_END) {
                RLOG("dpmr call end %s (%s)", callText(c),
                     ev->u.call.endHeard ? "end heard" : "signal lost");
                break;
            }
            if (ev->u.call.what == DPMR_CALL_START)
                keyState = DPMR_KEY_UNUSED;
            RLOG("dpmr call %s%s, mode %u, version %u, format %u%s%s",
                 callText(c), c->late ? " (joined late)" : "", c->mode,
                 c->version, c->format, c->scrambled ? ", scrambled" : "",
                 c->otherVocoder ? ", not AMBE+2: muted" : "");
            callSeen(c);
            break;
        }
        case DPMR_EV_VOICE:
            playVoice(ev);
            break;
    }
}

#ifdef CONFIG_DPMR_TX
/*
 * Transmission (C62_DPMR_TX), as NXDN's (OpMode_NXDN.cpp): on PTT or VOX, a
 * conventional call to the called ID, from the own ID and on the channel
 * code of Settings > dPMR, or the channel's: a preamble, one header, voice
 * frames while keyed and until the speech said by then is sent and the roger
 * beep (whole superframes, TS 102 490 9.1), then the end frame, idle symbols
 * after it to push its last ones out of the modulator's filter; a talk
 * permit tone in the speaker first when keyed with PTT. NXDN48's modulator:
 * the same symbols, rate, deviation and pulse. The preamble and the header
 * give the encoder the 200 ms NXDN's do. Speech is sent in the clear.
 * Staying within your licence is up to you.
 */
#define TX_FINISH_MAX_MS 3000
/* Outer deviation as M17's 2400 Hz is reached (OpMode_DMR.cpp), scaled */
#define M17_RRC_GAIN 23000.0f
#define M17_OUTER_HZ 2400.0f

/* DMR's transmit buffer (OpMode_DMR.cpp): two periods of 40 ms fit */
extern int16_t dmrTxBuffer[2 * DMR_MOD_PERIOD_SAMPLES];
static_assert(NXDN_MOD_SAMPLES <= DMR_MOD_PERIOD_SAMPLES,
              "NXDN's modulator periods in DMR's transmit buffer");
static_assert(DPMR_FRAME_BITS == 2 * NXDN_TX_PAD_BITS
                  && DPMR_TX_END_BITS <= NXDN_TX_PAD_BITS,
              "a frame is two of the modulator's periods, the end one");
/* Periods of 40 ms before the first voice frame */
static_assert(DPMR_TX_LEAD + 2 == NXDN_TX_LEAD_48 + 2 * NXDN_TX_HEADERS,
              "speech first taken as late as in NXDN mode");

enum txStep {
    TX_LEAD,   /* Preamble */
    TX_HEADER,
    TX_VOICE,
    TX_ENDING, /* The end frame next */
    TX_TAIL,   /* A period of idle symbols next */
    TX_OVER,
};

static struct nxdnMod txMod;
static struct dpmrTxCall txCall;
static uint8_t txFrame[DPMR_FRAME_BITS];
static uint8_t txTch[DPMR_TCH_FRAMES * DPMR_TCH_BITS];
static enum txStep txStep;
static bool txSecond;     /* The second half of txFrame is sent next */
static unsigned txLead;   /* Preamble periods sent */
static unsigned txVoice;  /* Voice frames built */
static unsigned txSilent; /* Those sent with silence */
static bool txFinishing;  /* Let go: the rest of the speech going out */
static long long txFinishStart;
static long long txStart;
static pathId txPath = -1;
static streamId txStream = -1;
static stream_sample_t *txIdle;
static bool txByPtt; /* Keyed with PTT, not VOX */

/**
 * @return true while PTT or VOX keys the transmitter (VOX: not while a dPMR
 * signal is heard).
 */
static bool txKeyed(const rtxStatus_t *rtx)
{
    /* Transmit Off, or the TX timeout run out */
    if (rtx_txBlocked(rtx->opStatus == TX)) {
#ifdef CONFIG_VOX
        dmrTxVoxBlocked();
#endif
        return false;
    }
    bool ptt = platform_getPttStatus();
    bool vox = false;
#ifdef CONFIG_VOX
#ifdef PLATFORM_RT950
    /* While sending, the receiver's memory is the sender's */
    vox = dmrTxVox(rtx, rtx->opStatus != TX && (receiver.locked));
#else
    vox = dmrTxVox(rtx, receiver.locked);
#endif
#endif
    /* Busy lockout: decided as it is keyed, held until let go */
    if (rtx_busyLockout((ptt || vox) && !rtx->txDisable, rtx->opStatus == TX,
                        receiver.locked)) {
#ifdef CONFIG_VOX
        dmrTxVoxBlocked();
#endif
        return false;
    }
    if ((rtx->opStatus != TX) && (ptt || vox))
        txByPtt = ptt;
    return ptt || vox;
}

/** @return true if PTT or VOX asks for a transmission allowed here. */
static bool txWanted(const rtxStatus_t *rtx)
{
    return txKeyed(rtx) && !rtx->txDisable;
}

/** Start a call: the transmitter on, the modulator's output stream open */
static bool txBegin(const rtxStatus_t *rtx)
{
    float dc = 0;
    for (size_t i = 0; i < M17::rrc_taps_48k.size(); i += DMR_MOD_SPS)
        dc += M17::rrc_taps_48k[i];
    float outer = 3.0f * M17_RRC_GAIN * dc
                * (NXDN_MOD_OUTER_48 / M17_OUTER_HZ);
#if defined(PLATFORM_C62)
    /* The modulator inverts, as for M17, DMR and NXDN */
    outer = -outer;
#elif defined(PLATFORM_RT950)
    /* As DMR's (OpMode_DMR.cpp): 6345 is 1944 Hz into audio_rt950.c */
    outer = 6345.0f * NXDN_MOD_OUTER_48 / 1944.0f;
#endif
    nxdnMod_init(&txMod, outer, false);

    txCall.called = dpmrTx_called(state.settings.dpmrTxTo);
    txCall.own = dpmrTx_own(state.settings.dpmrTxId);
    txCall.code = dpmrTx_code(state.settings.dpmrTxCode, rtx->txFrequency,
                              txCall.called);
    /* On another frequency than received: to a repeater (658 table 5.52) */
    txCall.format = (rtx->txFrequency == rtx->rxFrequency) ? DPMR_F_PEER
                                                           : DPMR_F_UPLINK;
    txStep = TX_LEAD;
    txSecond = false;
    txLead = 0;
    txVoice = 0;
    txSilent = 0;
    txFinishing = false;
    txStart = getTick();

    memset(dmrTxBuffer, 0, sizeof(dmrTxBuffer));
    bool speech = dmrTxVoice_start();
    (void)speech;
    radio_enableTx();
#ifdef PLATFORM_RT950
    /* Refused (a low battery, a band not allowed): no stream */
    if (radio_getStatus() != TX)
        return false;
#endif
    txPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if (txPath < 0)
        return false;
    txStream = audioStream_start(txPath, dmrTxBuffer, 2 * NXDN_MOD_SAMPLES,
                                 NXDN_MOD_RATE,
                                 STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (txStream < 0)
        return false;
    txIdle = outputStream_getIdleBuffer(txStream);
#ifdef CONFIG_TETRA_LOG
    char to[DPMR_ID_TEXT], from[DPMR_ID_TEXT];
    dpmr_idText(txCall.called, to);
    dpmr_idText(txCall.own, from);
    RLOG("dpmr tx on %lu.%05lu: to %s from %s, code %u, format %u, %s",
         (unsigned long)(rtx->txFrequency / 1000000),
         (unsigned long)(rtx->txFrequency % 1000000 / 10), to, from,
         txCall.code, txCall.format, speech ? "speech" : "silence");
#endif
    return true;
}

/** End the call: the stream, the transmitter */
static void txEnd(void)
{
    if (txStream >= 0)
        audioStream_stop(txStream);
    if (txPath >= 0)
        audioPath_release(txPath);
    txStream = -1;
    txPath = -1;
    radio_disableRtx();
    dmrTxVoice_stop();
#ifdef CONFIG_TETRA_LOG
    uint32_t frames, underruns, encodeUs;
    dmrTxVoice_stats(&frames, &underruns, &encodeUs);
    RLOG("dpmr tx off: %u voice frames, %lu ms; speech %lu frames, %u voice "
         "frames silent, encode up to %lu us",
         txVoice, (unsigned long)(getTick() - txStart), (unsigned long)frames,
         txSilent, (unsigned long)encodeUs);
#endif
}

/** The next voice frame, in txFrame */
static void txVoiceFrame(void)
{
    unsigned part = txVoice % 4;
    if (!dmrTxVoice_frames72(txTch)) {
        nxdnTx_silence(txTch); /* AMBE+2's, the same frames */
        txSilent++;
    }
    dpmrTx_voiceFrame(txFrame, &txCall, part, txTch);
    txVoice++;
    if ((part == 3) && txFinishing
        && (dmrTxVoice_drained()
            || (getTick() - txFinishStart > TX_FINISH_MAX_MS)))
        txStep = TX_ENDING;
}

/**
 * Send the next 40 ms period.
 *
 * @return false once the call is over.
 */
static bool txNext(const rtxStatus_t *rtx)
{
    const uint8_t *bits = txFrame;

    if (txSecond) {
        bits += NXDN_TX_PAD_BITS;
        txSecond = false;
    } else {
        /* Let go (or VOX quiet): the speech said by then and the roger beep
         * go out, then the call ends at the end of a superframe */
        if (!txFinishing && txStep >= TX_HEADER && !txKeyed(rtx)) {
#ifdef CONFIG_ROGER_BEEP
            static uint16_t tones[ROGER_BEEP_MAX_FRAMES];
            size_t n = rogerBeep_frames(state.settings.rogerBeep, tones,
                                        ROGER_BEEP_MAX_FRAMES);
            dmrTxVoice_finish(tones, n);
#else
            dmrTxVoice_finish(NULL, 0);
#endif
            txFinishing = true;
            txFinishStart = getTick();
        }
        switch (txStep) {
            case TX_LEAD: /* It also covers the transmitter coming up */
                nxdnTx_idle(txFrame);
                if (++txLead == DPMR_TX_LEAD)
                    txStep = TX_HEADER;
                break;
            case TX_HEADER:
                dpmrTx_headerFrame(txFrame, &txCall);
                txSecond = true;
                txStep = TX_VOICE;
                break;
            case TX_VOICE:
                txVoiceFrame();
                txSecond = true;
                break;
            case TX_ENDING: /* 20 ms, then idle symbols */
                nxdnTx_idle(txFrame);
                dpmrTx_endFrame(txFrame);
                txStep = TX_TAIL;
                break;
            case TX_TAIL:
                nxdnTx_idle(txFrame);
                txStep = TX_OVER;
                break;
            case TX_OVER:
                return false;
        }
    }
    nxdnMod_period(&txMod, bits, txIdle);
    outputStream_sync(txStream, true);
    txIdle = outputStream_getIdleBuffer(txStream);
    return true;
}
#endif

OpMode_DPMR::OpMode_DPMR()
    : startRx(false)
    , startTx(false)
    , dataErrors(0)
    , settle(SETTLE_SAMPLES)
    , freq(0)
    , basebandPath(-1)
    , basebandId(-1)
{
}

OpMode_DPMR::~OpMode_DPMR()
{
    disable();
}

void OpMode_DPMR::reset()
{
    settle = SETTLE_SAMPLES;
    dpmrLink_reset(&receiver);
    dpmrStatus_reset(freq);
    rxHz = freq;
#ifdef CONFIG_TETRA_LOG
    lastSignalLog = getTick();
    if (freq != 0)
        RLOG("dpmr start on %lu.%05lu", (unsigned long)(freq / 1000000),
             (unsigned long)(freq % 1000000 / 10));
#endif
}

#ifdef __ZEPHYR__
/* Above the speech decoder while receiving, as in DMR (OpMode_DMR.cpp) */
static int rxPrio;
static bool rxPrioRaised;
#endif

void OpMode_DPMR::enable()
{
    /* Its memory is D-STAR's and YSF's too: cleared at each start */
    dpmrLink_init(&receiver, onEvent, NULL);
    dpmrVoice_init(&voice);
#if defined(CONFIG_CHLIST) && defined(PLATFORM_C62)
    static bool keysLoaded;
    if (!keysLoaded)
        keyring_loadText(c62KeysText);
    keysLoaded = true;
#endif
    keyState = DPMR_KEY_UNUSED;
    freq = 0;
    reset();
    startRx = true;
    dmrSpeech_setMode(OPMODE_DPMR);
    dmrSpeech_start();
#ifdef __ZEPHYR__
    if (!rxPrioRaised) {
        rxPrio = k_thread_priority_get(k_current_get());
        k_thread_priority_set(k_current_get(), (rxPrio > DMR_RX_PRIORITY) ?
                                                   DMR_RX_PRIORITY :
                                                   rxPrio);
        rxPrioRaised = true;
    }
#endif
}

void OpMode_DPMR::disable()
{
    startRx = false;
    startTx = false;
#ifdef CONFIG_DPMR_TX
    /* The mode changed while transmitting: let the audio path go, or no
     * mode could transmit again */
    if (txStream >= 0 || txPath >= 0) {
        txEnd();
        platform_ledOff(RED);
    }
#endif
#ifdef __ZEPHYR__
    if (rxPrioRaised) {
        k_thread_priority_set(k_current_get(), rxPrio);
        rxPrioRaised = false;
    }
#endif
    dmrSpeech_stop();
    stopSampling();
    radio_disableRtx();
#if defined(CONFIG_DPMR_TX) && defined(CONFIG_VOX)
    dmrTxVoxOff();
#endif
    platform_ledOff(GREEN);
    dpmrStatus_reset(0);
}

void OpMode_DPMR::startSampling()
{
#ifdef CONFIG_DMR_RESTORE
    lows = {};
#endif
    basebandPath = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    basebandId = audioStream_start(basebandPath, baseband, 2 * HALF_SAMPLES,
                                   NXDN_DEMOD_IN_RATE,
                                   STREAM_INPUT | BUF_CIRC_DOUBLE);
}

void OpMode_DPMR::stopSampling()
{
    if (basebandId >= 0)
        audioStream_terminate(basebandId);
    if (basebandPath >= 0)
        audioPath_release(basebandPath);
    basebandId = -1;
    basebandPath = -1;
}

void OpMode_DPMR::update(rtxStatus_t *const rtx, const bool newCfg)
{
    (void)newCfg;

    switch (rtx->opStatus) {
        case OFF:
            radio_disableRtx();
#ifdef CONFIG_DPMR_TX
            if (txWanted(rtx)) {
                rtx->opStatus = TX;
                startTx = true;
                return;
            }
#endif
            if (startRx) {
                rtx->opStatus = RX;
                return;
            }
            sleepFor(0, 30);
            return;

        case RX:
#ifdef CONFIG_DPMR_TX
            if (txWanted(rtx)) {
                stopSampling();
                dpmrLink_reset(&receiver);
                rtx->opStatus = TX;
                startTx = true;
                return;
            }
#endif
            break;

#ifdef CONFIG_DPMR_TX
        case TX:
            if (startTx) {
                startTx = false;
#ifdef CONFIG_ROGER_BEEP
                /* Not for VOX: it would delay the start of what is said */
                if (txByPtt)
                    dmrTxTalkPermit(state.settings.talkPermit);
#endif
                platform_ledOn(RED);
#ifdef PLATFORM_RT950
                /* The speech encoder takes the decoder's memory */
                dmrSpeech_stop();
#endif
                if (!txBegin(rtx)) {
                    RLOG("dpmr tx: no output stream");
                    txEnd();
                    platform_ledOff(RED);
                    rtx->opStatus = OFF;
                    startRx = true;
#ifdef PLATFORM_RT950
                    enable();
                    sleepFor(0, 100);
#endif
                    return;
                }
            }
            if (!txNext(rtx)) {
                txEnd();
                platform_ledOff(RED);
                rtx->opStatus = OFF;
                startRx = true;
#ifdef PLATFORM_RT950
                /* Sending used the receiver's memory: from the start */
                enable();
#endif
            }
            return;
#endif

        default:
            /* Receive only */
            rtx->opStatus = OFF;
            startRx = true;
            return;
    }

    if (startRx) {
        startSampling();
        radio_enableRx();
        startRx = false;
    }

    /* A new frequency: a new signal */
    if (rtx->rxFrequency != freq) {
        freq = rtx->rxFrequency;
        reset();
    }

    if (audioPath_getStatus(basebandPath) != PATH_OPEN) {
        sleepFor(0, 10);
        return;
    }

    /* A failed read means samples were lost: the frames' timing jumped */
    dataBlock_t block = inputStream_getData(basebandId);
    if (block.data == NULL) {
        if (dataErrors++ == 0) {
            dpmrLink_reset(&receiver);
            RLOG("dpmr samples lost: resync");
        } else {
            sleepFor(0, 10);
        }
        return;
    }
    dataErrors = 0;

    if (settle > 0) {
        settle -= (block.len < settle) ? block.len : settle;
        return;
    }
#ifdef CONFIG_DMR_RESTORE
    if (!lowsRestore_block(&lows, block.data, block.len))
        return;
#endif

    dpmrLink_process(&receiver, block.data, (unsigned)block.len);
    dpmrStatus_setLink(&receiver);

    long long now = getTick();
#ifdef CONFIG_TETRA_LOG
    if (now - lastSignalLog >= LOG_SIGNAL_MS) {
        lastSignalLog = now;
        RLOG("dpmr signal %d dBm, %s, symbol error %u%%, frames %lu ok %lu "
             "bad%s",
             radio_getRssi(), receiver.locked ? "locked" : "no lock",
             (unsigned)((receiver.error < 1.0f ? receiver.error : 1.0f)
                        * 100.0f),
             (unsigned long)receiver.goodFrames,
             (unsigned long)receiver.badFrames,
             receiver.demod.inverted ? ", inverted" : "");
    }
#endif

    static struct dpmrStatus s;
    dpmr_getStatus(&s);
    if (dpmr_shownCall(&s, now) != NULL)
        platform_ledOn(GREEN);
    else
        platform_ledOff(GREEN);
}
