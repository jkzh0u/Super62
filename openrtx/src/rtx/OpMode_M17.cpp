/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#ifdef CONFIG_REPLAY
#include "core/replay.h"
#include "core/state.h"
/* The caller the call history has the stream tagged with */
static char taggedSrc[10];
#endif
#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/audio.h"
#include "interfaces/radio.h"
#include "protocols/M17/Datatypes.hpp"
#include "rtx/OpMode_M17.hpp"
#include "core/audio_codec.h"
#include <errno.h>
#include <cstring>
#include "core/gps.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#ifdef CONFIG_M17_CALLS
#include "protocols/M17/M17Calls.h"
#endif
#ifdef CONFIG_TETRA_LOG
#include "protocols/TETRA/TetraLog.h"
#endif
#ifdef CONFIG_VOX
#include "core/vox.h"
#endif
#ifdef CONFIG_ROGER_BEEP
#include "core/roger_beep.h"
#endif
#ifdef __ZEPHYR__
#include <zephyr/kernel.h>

/*
 * The rtx thread's priority while in M17 mode, as the other digital modes
 * (DMR_RX_PRIORITY, OpMode_DMR.cpp): above the Codec2 thread
 * (audio_codec.c, above the UI) and the UI. All OpenRTX threads run at the
 * lowest priority with no time slicing, so a screen redraw or a Codec2 frame
 * held the receiver back for longer than its 20 ms half buffer (samples lost,
 * lock lost) and the modulator for longer than its 40 ms half (the previous
 * half sent again: a garbled frame on air).
 */
#define M17_RTX_PRIORITY (K_LOWEST_APPLICATION_THREAD_PRIO - 2)
static int rtxPrio;
static bool rtxPrioRaised;
#endif

/*
 * Talk permit, roger beep and VOX, the general ones (Settings > Radio): the
 * talk permit in the speaker before a call keyed with PTT; the roger beep
 * sent as Codec2 tone frames once PTT is let go, the call ending after
 * them; VOX keys up on the microphone, not while an M17 signal is locked.
 */
#ifdef CONFIG_VOX
static struct voxState vox;
static bool voxMonitoring;
#endif
#ifndef CONFIG_NO_TX
/* A Codec2 3200 frame of silence (what the encoder gives for zeros) */
static const uint8_t M17_C2_SILENCE[8] = { 0x01, 0x00, 0x09, 0x43,
                                           0x9c, 0xe4, 0x21, 0x08 };
static bool txByPtt;
static bool txFinishing;
static unsigned txTail; /* Frames still to send once the tones are encoded */
static unsigned txFinishFrames; /* Stream frames left before giving up */

#endif /* CONFIG_NO_TX */

/** A log line for each encoder or decoder that stopped (the receive log is
 * the TETRA one, written by the rtx thread only) */
static void m17LogCodec(void)
{
#ifdef CONFIG_TETRA_LOG
    struct codecReport r;
    if(!codec_getReport(&r))
        return;
    const char *what = r.encoding ? "tx" : "rx";
    if(!r.started)
    {
        tetraLog_printf(getTick(), "m17 %s speech: Codec2 not started", what);
        return;
    }
    uint32_t mean = (r.frames > 0) ? r.totalUs / r.frames : 0;
    tetraLog_printf(getTick(),
                    "m17 %s speech: %u frames, %u us each, slowest %u us",
                    what, (unsigned)r.frames, (unsigned)mean,
                    (unsigned)r.worstUs);
#endif
}

#ifndef CONFIG_NO_TX
/** @return true while PTT or VOX keys the transmitter */
static bool m17Keyed(const rtxStatus_t *status, bool busy, bool transmitting)
{
    bool ptt = platform_getPttStatus();
    bool voice = false;
#ifdef CONFIG_VOX
    uint8_t level = (status->txDisable == 0) ? state.settings.voxLevel : 0;
    if ((level != 0) != voxMonitoring) {
        voxMonitoring = (level != 0);
        audio_setMicMonitor(voxMonitoring);
    }
    voice = vox_update(&vox, level, state.settings.voxDelay,
                       platform_getMicLevel(), busy, !transmitting, getTick());
#else
    (void)status;
    (void)busy;
#endif
    // Transmit Off, or the TX timeout run out (VOX: then not until quiet)
    if (rtx_txBlocked(transmitting)) {
#ifdef CONFIG_VOX
        if (vox.keyed) {
            vox.keyed = false;
            vox.waitQuiet = true;
        }
#endif
        return false;
    }
    // Busy lockout: decided as it is keyed, held until let go
    if (rtx_busyLockout((ptt || voice) && !status->txDisable, transmitting,
                        busy)) {
#ifdef CONFIG_VOX
        if (vox.keyed) {
            vox.keyed = false;
            vox.waitQuiet = true;
        }
#endif
        return false;
    }
    if (!transmitting && (ptt || voice))
        txByPtt = ptt;
    return ptt || voice;
}
#endif /* CONFIG_NO_TX */

#ifdef PLATFORM_MOD17
#include "calibration/calibInfo_Mod17.h"
#include "interfaces/platform.h"

extern mod17Calib_t mod17CalData;
#endif

using namespace std;
using namespace M17;

OpMode_M17::OpMode_M17() : startRx(false), startTx(false), locked(false),
                           dataValid(false), extendedCall(false),
                           invertTxPhase(false), invertRxPhase(false)
{

}

OpMode_M17::~OpMode_M17()
{
    disable();
}

#ifdef CONFIG_DMR_RESTORE
static bool rxUpsideDown; // Kept from one time to the next
#endif

void OpMode_M17::enable()
{
    #ifdef CONFIG_DMR_RESTORE
    invertRxPhase = rxUpsideDown;
    #endif
    codec_init();
    #ifndef CONFIG_NO_TX
    modulator.init();
    #endif
    #ifdef CONFIG_M17_CALLS
    m17Calls_start();
    #endif
    demodulator.init();
    locked       = false;
    dataValid    = false;
    extendedCall = false;
    startRx      = true;
    startTx      = false;
#ifdef __ZEPHYR__
    if (!rtxPrioRaised) {
        rtxPrio = k_thread_priority_get(k_current_get());
        if (rtxPrio > M17_RTX_PRIORITY)
            k_thread_priority_set(k_current_get(), M17_RTX_PRIORITY);
        rtxPrioRaised = true;
    }
#endif
}

void OpMode_M17::disable()
{
    startRx = false;
    startTx = false;
    platform_ledOff(GREEN);
    platform_ledOff(RED);
    audioPath_release(rxAudioPath);
    audioPath_release(txAudioPath);
    codec_terminate();
    radio_disableRtx();
    #ifndef CONFIG_NO_TX
    modulator.terminate();
    #endif
    #ifdef CONFIG_M17_CALLS
    m17Calls_stop();
    #endif
    demodulator.terminate();
#ifdef CONFIG_VOX
    if(voxMonitoring)
        audio_setMicMonitor(false);
    voxMonitoring = false;
    vox.keyed = false;
#endif
#ifdef __ZEPHYR__
    if (rtxPrioRaised) {
        k_thread_priority_set(k_current_get(), rtxPrio);
        rtxPrioRaised = false;
    }
#endif
}

void OpMode_M17::update(rtxStatus_t *const status, const bool newCfg)
{
    (void) newCfg;
    m17LogCodec();
    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    //
    // Invert TX phase for all MDx models.
    // Invert RX phase for MD-3x0 VHF and MD-UV3x0 radios.
    //
    const hwInfo_t* hwinfo = platform_getHwInfo();
    invertTxPhase = true;
    if(hwinfo->vhf_band == 1)
        invertRxPhase = true;
    else
        invertRxPhase = false;
    #elif defined(PLATFORM_MOD17)
    //
    // Get phase inversion settings from calibration.
    //
    invertTxPhase = (mod17CalData.bb_tx_invert == 1) ? true : false;
    invertRxPhase = (mod17CalData.bb_rx_invert == 1) ? true : false;
    #elif defined(PLATFORM_CS7000) || defined(PLATFORM_CS7000P) \
        || defined(PLATFORM_C62)
    invertTxPhase = true;
    #elif defined(PLATFORM_DM1701)
    invertTxPhase = true;
    invertRxPhase = true;
    #endif

    // Main FSM logic
    switch(status->opStatus)
    {
        case OFF:
            offState(status);
            break;

        case RX:
            rxState(status);
            break;

        #ifndef CONFIG_NO_TX
        case TX:
            txState(status);
            break;
        #endif

        default:
            break;
    }

    // Led control logic
    switch(status->opStatus)
    {
        case RX:

            if(dataValid)
                platform_ledOn(GREEN);
            else
                platform_ledOff(GREEN);
            break;

        case TX:
            platform_ledOff(GREEN);
            platform_ledOn(RED);
            break;

        default:
            platform_ledOff(GREEN);
            platform_ledOff(RED);
            break;
    }
}

void OpMode_M17::offState(rtxStatus_t *const status)
{
    radio_disableRtx();

    codec_stop(txAudioPath);
    audioPath_release(txAudioPath);

    #ifndef CONFIG_NO_TX
    // Transmit first: rxState() asks for both, so that a PTT let go before
    // this point goes back to receiving
    if(m17Keyed(status, false, false) && (status->txDisable == 0))
    {
        startTx = true;
        status->opStatus = TX;
        return;
    }
    #endif

    if(startRx)
    {
        status->opStatus = RX;
        return;
    }

    // Sleep for 30ms if there is nothing else to do in order to prevent the
    // rtx thread looping endlessly and locking up all the other tasks
    sleepFor(0, 30);
}

void OpMode_M17::rxState(rtxStatus_t *const status)
{
    if(startRx)
    {
        demodulator.startBasebandSampling();

        radio_enableRx();

        startRx = false;
    }

    bool newData = demodulator.update(invertRxPhase);
    bool lock    = demodulator.isLocked();

    // No samples (path closed, stream failed): update() returned at once.
    // Above the UI's priority, looping on it would hang the radio: wait,
    // and open the baseband stream again.
    if(demodulator.starved())
    {
        sleepFor(0, 10);
        demodulator.stopBasebandSampling();
        demodulator.startBasebandSampling();
    }

    // Reset frame decoder when transitioning from unlocked to locked state.
    if((lock == true) && (locked == false))
    {
        decoder.reset();
        locked = lock;
    }

    if(locked)
    {
        // Process new data
        if(newData)
        {
            auto& frame   = demodulator.getFrame();
            auto  type    = decoder.decodeFrame(frame);
            auto  lsf     = decoder.getLsf();
            status->lsfOk = lsf.valid();

            #ifdef CONFIG_DMR_RESTORE
            // Which way up this board gives the signal is not known: a stream
            // names its caller within six frames, or it is upside down
            static uint8_t unnamed;
            if(status->lsfOk)
                unnamed = 0;
            else if(++unnamed >= 10)
            {
                unnamed = 0;
                rxUpsideDown = !rxUpsideDown;
                decoder.reset();
            }
            invertRxPhase = rxUpsideDown;
            #endif

            if(status->lsfOk)
            {
                dataValid = true;

                // Retrieve stream source and destination data
                Callsign dst = lsf.getDestination();
                Callsign src = lsf.getSource();
                strncpy(status->M17_dst, dst, 10);
                
                // Copy source callsign (may be overridden for extended callsigns)
                strncpy(status->M17_src, src, 10);

                // Retrieve extended callsign data
                streamType_t streamType = lsf.getType();

                if(streamType.fields.encType == ENCRYPTION_NONE)
                {
                    meta_t& meta = lsf.metadata();

                    switch(streamType.fields.encSubType)
                    {
                        case META_EXTD_CALLSIGN:
                        {
                            extendedCall = true;
                            Callsign exCall1(meta.extended_call_sign.call1);
                            Callsign exCall2(meta.extended_call_sign.call2);

                            // The source callsign only contains the last link when
                            // receiving extended callsign data: store the first
                            // extended callsign in M17_src.
                            strncpy(status->M17_src,  exCall1, 10);
                            strncpy(status->M17_refl, exCall2, 10);
                            strncpy(status->M17_link, src, 10);
                            break;
                        }
                        case META_TEXT:
                        {
                            metaText.addBlock(meta);
                            const char* txt = metaText.getText();
                            if(txt != nullptr)
                                strncpy(status->M17_meta_text, txt, sizeof(status->M17_meta_text) - 1);
                            break;
                        }
                        default:
                            // M17_src already set above
                            break;
                    }
                }
                // M17_src already set above for non-encrypted streams

                #ifdef CONFIG_REPLAY
                // Who it is, for the call history: once a caller
                if(strncmp(taggedSrc, status->M17_src, sizeof(taggedSrc)) != 0)
                {
                    struct replayTag tag;
                    memset(&tag, 0, sizeof(tag));
                    tag.mode = OPMODE_M17;
                    tag.hz = status->rxFrequency;
                    strncpy(tag.channel, state.channel.name,
                            sizeof(tag.channel) - 1);
                    strncpy(tag.from, status->M17_src, sizeof(tag.from) - 1);
                    strncpy(tag.to, status->M17_dst, sizeof(tag.to) - 1);
                    replay_setTag(&tag);
                    strncpy(taggedSrc, status->M17_src, sizeof(taggedSrc));
                }
                #endif

                #ifdef CONFIG_M17_CALLS
                m17Calls_heard(status->M17_src, status->M17_dst,
                               extendedCall ? status->M17_link : "",
                               status->M17_meta_text, streamType.fields.CAN);
                #endif

                // Check CAN on RX, if enabled.
                // If check is disabled, force match to true.
                bool canMatch =  (streamType.fields.CAN == status->can)
                              || (status->canRxEn == false);

                // Check if the destination callsign of the incoming transmission
                // matches with ours
                #ifdef CONFIG_NO_TX
                // A radio that only listens has no callsign of its own to be
                // called by: it plays all it hears
                bool callMatch = true;
                #else
                bool callMatch = (Callsign(status->source_address) == dst)
                               || dst.isSpecial();
                #endif

                // Open audio path only if CAN and callsign match
                uint8_t pthSts = audioPath_getStatus(rxAudioPath);
                if((pthSts == PATH_CLOSED) && (canMatch == true) && (callMatch == true))
                {
                    rxAudioPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);
                    pthSts = audioPath_getStatus(rxAudioPath);
                }

                #ifdef CONFIG_REPLAY_COMPACT
                // Kept as it came, also while the speaker is taken
                if((type == FrameType::STREAM) && canMatch && callMatch)
                {
                    StreamFrame kept = decoder.getStreamFrame();
                    replay_frame(OPMODE_M17, REPLAY_CODEC2, kept.data());
                    replay_frame(OPMODE_M17, REPLAY_CODEC2, kept.data() + 8);
                }
                #endif

                // Extract audio data and sent it to codec
                if((type == FrameType::STREAM) && (pthSts == PATH_OPEN))
                {
                    // (re)start codec2 module if not already up
                    if(codec_running() == false)
                        codec_startDecode(rxAudioPath);

                    StreamFrame sf = decoder.getStreamFrame();
                    codec_pushFrame(sf.data(),     false);
                    codec_pushFrame(sf.data() + 8, false);
                }
            }
        }
    }

    locked = lock;

    #ifndef CONFIG_NO_TX
    if(m17Keyed(status, locked, false) && (status->txDisable == 0))
    {
        demodulator.stopBasebandSampling();
        locked = false;
        startRx = true;
        status->opStatus = OFF;
    }
    #endif

    // Force invalidation of LSF data as soon as lock is lost (for whatever cause)
    if(locked == false)
    {
        status->lsfOk = false;
        #ifdef CONFIG_REPLAY
        taggedSrc[0] = '\0';
        #endif
        dataValid     = false;
        extendedCall  = false;
        status->M17_meta_text[0] = '\0';
        status->M17_link[0] = '\0';
        status->M17_refl[0] = '\0';

        #ifdef CONFIG_M17_CALLS
        m17Calls_end();
        #endif
        metaText.reset();
        codec_stop(rxAudioPath);
        audioPath_release(rxAudioPath);
    }
}

#ifndef CONFIG_NO_TX
void OpMode_M17::txState(rtxStatus_t *const status)
{
    frame_t m17Frame;

    if(startTx)
    {
        startTx = false;
        txFinishing = false;
        txTail = 0;
        txFinishFrames = 0;
#ifdef CONFIG_ROGER_BEEP
        /* Not for VOX: it would delay the start of what is said */
        if(txByPtt)
            talkPermit_playLocal(state.settings.talkPermit);
#endif

        LinkSetupFrame lsf;

        lsf.clear();
        lsf.setSource(status->source_address);

        Callsign dst(status->destination_address);
        if(!dst.isEmpty())
            lsf.setDestination(dst);

        streamType_t type = {};
        type.fields.dataMode = DATAMODE_STREAM;     // Stream
        type.fields.dataType = DATATYPE_VOICE;      // Voice data
        type.fields.CAN      = status->can;             // Channel access number

        lsf.setType(type);

        if(strlen(state.settings.M17_meta_text) > 0) {
            metaText.setText(state.settings.M17_meta_text);
            metaText.getNextBlock(lsf.metadata());
        }

        if(state.settings.gps_enabled) {
            lsf.setGnssData(&state.gps_data, GNSS_STATION_HANDHELD);
            gpsTimer = 0;
        }

        encoder.reset();
        encoder.encodeLsf(lsf, m17Frame);

        txAudioPath = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX);
        codec_startEncode(txAudioPath);
        radio_enableTx();

        modulator.invertPhase(invertTxPhase);
        modulator.start();
        modulator.sendPreamble();
        modulator.sendFrame(m17Frame);
    }
    payload_t dataFrame;
    bool      lastFrame = false;

    // Wait until there are 16 bytes of compressed speech, then send them.
    // No encoder (Codec2 could not start: out of memory, or it stopped):
    // silence, not what the stack held
    if(codec_popFrame(dataFrame.data(), true) < 0)
        memcpy(dataFrame.data(), M17_C2_SILENCE, 8);
    if(codec_popFrame(dataFrame.data() + 8, true) < 0)
        memcpy(dataFrame.data() + 8, M17_C2_SILENCE, 8);

    // Let go (or VOX quiet): the roger beep goes out, then the call ends
    if(!txFinishing && !m17Keyed(status, false, true))
    {
        txFinishing = true;
#ifdef CONFIG_ROGER_BEEP
        uint16_t tones[ROGER_BEEP_MAX_FRAMES];
        size_t n = rogerBeep_frames(state.settings.rogerBeep, tones,
                                    ROGER_BEEP_MAX_FRAMES);
        if(n > 0)
        {
            codec_sendTones(tones, n);
            // The tone frames encoded last are still queued: two more
            txTail = 2;
            // Each stream frame takes two codec frames: never wait longer
            // than the tones need, whatever the encoder does
            txFinishFrames = n / 2 + 4;
        }
#endif
    }
    if(txFinishing)
    {
        bool done = true;
#ifdef CONFIG_ROGER_BEEP
        if(txFinishFrames > 0)
            txFinishFrames--;
        if(txFinishFrames == 0)
            done = true;
        else if(!codec_tonesDone())
            done = false;
        else if(txTail > 0)
        {
            txTail--;
            done = false;
        }
#endif
        if(done)
        {
            lastFrame = true;
            startRx   = true;
            status->opStatus = OFF;
        }
    }

    encoder.encodeStreamFrame(dataFrame, m17Frame, lastFrame);
    modulator.sendFrame(m17Frame);

    // After encoding a stream frame the encoder advances its LICH counter.
    // When it wraps back to zero a new superframe begins and the encoder
    // will accept an updated LSF.  Schedule the next meta-text block or
    // GPS update at this boundary so the new data is transmitted during
    // the upcoming superframe.
    if(encoder.superframeBoundary())
    {
        if(strlen(state.settings.M17_meta_text) > 0) {
            auto lsf = encoder.getCurrentLsf();
            metaText.getNextBlock(lsf.metadata());
            encoder.updateLsfData(lsf);
        }

        if(state.settings.gps_enabled) {
            gpsTimer++;

            if(gpsTimer >= GPS_UPDATE_TICKS) {
                auto lsf = encoder.getCurrentLsf();
                lsf.setGnssData(&state.gps_data, GNSS_STATION_HANDHELD);
                encoder.updateLsfData(lsf);
                gpsTimer = 0;
            }
        }
    }

    if(lastFrame)
    {
        encoder.encodeEotFrame(m17Frame);
        modulator.sendFrame(m17Frame);
        modulator.stop();
    }
}

#endif /* CONFIG_NO_TX */

bool OpMode_M17::compareCallsigns(const std::string& localCs,
                                  const std::string& incomingCs)
{
    if((incomingCs == "ALL") || (incomingCs == "INFO") || (incomingCs == "ECHO"))
        return true;

    std::string truncatedLocal(localCs);
    std::string truncatedIncoming(incomingCs);

    int slashPos = localCs.find_first_of('/');
    if(slashPos <= 2)
        truncatedLocal = localCs.substr(slashPos + 1);

    slashPos = incomingCs.find_first_of('/');
    if(slashPos <= 2)
        truncatedIncoming = incomingCs.substr(slashPos + 1);

    if(truncatedLocal == truncatedIncoming)
        return true;

    return false;
}
