/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "hwconfig.h"
#include "interfaces/radio.h"
#include "core/state.h"
#include "core/roger_beep.h"
#include "core/fast_copy.h"
#include "core/spectrum.h"
#include "core/scan_look.h"
#include "core/vox.h"
#include "core/ui.h"
#include "core/bcast.h"
#include "core/dtmf.h"
#ifdef CONFIG_FM_DATA
#include "core/fm_data.h"
#endif
#ifdef CONFIG_REMOTE_AUDIO
#include "interfaces/remote_audio.h"
#endif
#include "core/replay.h"
#ifdef CONFIG_SSTV_TX
#include "core/sstv_tx.h"
#endif
#include "interfaces/audio.h"
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include <string.h>
#include "rtx/OpMode_FM.hpp"
#include "rtx/rtx.h"

#if defined(PLATFORM_TTWRPLUS)
#include "drivers/baseband/AT1846S.h"
#endif

/**
 * \internal
 * On MD-UV3x0 radios the volume knob does not regulate the amplitude of the
 * analog signal towards the audio amplifier but it rather serves to provide a
 * digital value to be fed into the HR_C6000 lineout DAC gain. We thus have to
 * provide the helper function below to keep the real volume level consistent
 * with the knob position.
 */
#if defined(PLATFORM_TTWRPLUS)
void _setVolume()
{
    static uint8_t oldVolume = 0xFF;
    uint8_t volume = platform_getVolumeLevel();

    if(volume == oldVolume)
        return;

    // AT1846S volume control is 4 bit
    AT1846S::instance().setRxAudioGain(volume / 16, volume / 16);
    oldVolume = volume;
}
#endif

OpMode_FM::OpMode_FM() : rfSqlOpen(false), sqlOpen(false), enterRx(true)
{
}

OpMode_FM::~OpMode_FM()
{
}

void OpMode_FM::enable()
{
    // When starting, close squelch and prepare for entering in RX mode.
    rfSqlOpen = false;
    sqlOpen   = false;
    enterRx   = true;
}

/*
 * The receive audio path (rxAudioPath) is held while the channel is heard
 * or, with CONFIG_BCAST_FM, while the broadcast radio plays: sqlOpen only
 * tells the channel's squelch.
 */
static bool audioOpen;
#ifdef CONFIG_REMOTE_AUDIO
static bool remoteTx; // This transmission is the computer's
#endif
#ifdef CONFIG_DTMF
/* The DTMF key being sent, 0 for none */
static char dtmfSending;
#endif
#ifdef CONFIG_SSTV_TX
static bool sstvOnAir; // This transmission is a picture
#endif
/* The transceiver's own audio on (the path turns it on when opened) */
static bool afOn;

#ifdef CONFIG_SIDES
/* The second receiver (radio_secondRssi()) */
static bool secondRf;   // Its signal is above the squelch
static bool secondOpen; // It is heard
static rssi_t secondLevel = -127;

static void secondUpdate(const rtxStatus_t *status)
{
    const rssi_t squelch = -127 + (status->second.sqlLevel * 66) / 15;
    rssi_t rssi;
    if((status->opStatus != RX) || !radio_secondRssi(&rssi))
    {
        secondRf = secondOpen = false;
        secondLevel = -127;
        return;
    }
    secondLevel = (rssi * 3 + secondLevel) / 4;
    if(!secondRf && (secondLevel > (squelch + 1))) secondRf = true;
    if(secondRf && (secondLevel < (squelch - 1))) secondRf = false;
    secondOpen = status->second.rxToneEn ? radio_secondTone() : secondRf;
}

bool rtx_secondOpen(rssi_t *rssi)
{
    if(rssi != nullptr)
        *rssi = secondLevel;
    return secondOpen;
}
#endif

#ifdef CONFIG_VOX
static bool voxKeyed;       // VOX has the transmitter keyed
static bool voxMonitoring;  // The microphone is kept captured
static bool voxWaitQuiet;   // After VOX_MAX_MS: not again until quiet
static long long voxLoud;   // Last time the microphone was loud enough
static long long voxStart;  // When VOX keyed up
static long long lastRxOpen; // Last time the squelch was open

/**
 * VOX, on each update: keys up when the microphone is loud enough, not while
 * receiving or just after, and unkeys after the hang time without speech or
 * after VOX_MAX_MS.
 *
 * @return true while VOX wants the transmitter keyed.
 */
static bool voxUpdate(const rtxStatus_t *status, bool sqlOpen)
{
    uint8_t level = state.settings.voxLevel;
    long long now = getTick();
    bool on = (level != 0) && (status->txDisable == 0);

    if(on != voxMonitoring)
    {
        audio_setMicMonitor(on);
        voxMonitoring = on;
    }
    if(!on)
    {
        voxKeyed = false;
        voxWaitQuiet = false;
        return false;
    }

    if(sqlOpen)
        lastRxOpen = now;

    #ifdef CONFIG_VOX_TAP
    // Only from the main screen: not while something is being set
    if(!voxKeyed && (!ui_voxAllowed() || status->am || platform_getPttStatus()))
        return false;
    const int8_t heardMic = platform_voxLoud(level, voxKeyed);
    if(heardMic < 0 && !voxKeyed)
        return false; // Not known now: after the speaker was on
    bool loud = heardMic > 0;
    #else
    bool loud = platform_getMicLevel() >= vox_threshold(level);
    #endif
    if(voxKeyed)
    {
        if(loud)
            voxLoud = now;
        if((now - voxLoud) > (long long) vox_hangMs(state.settings.voxDelay))
            voxKeyed = false;
        else if((now - voxStart) > VOX_MAX_MS)
        {
            voxKeyed = false;
            voxWaitQuiet = true;
        }
        return voxKeyed;
    }

    if(voxWaitQuiet)
    {
        if(!loud)
            voxWaitQuiet = false;
        return false;
    }

    if(loud && (status->opStatus == RX) && !sqlOpen
       && ((now - lastRxOpen) > VOX_RX_GUARD_MS))
    {
        voxKeyed = true;
        voxLoud = now;
        voxStart = now;
    }
    return voxKeyed;
}
#endif

/* The squelch the busy lockout goes by when it is open (level 0, also while
 * Monitor is held): level 4, the default, as for the tone scan */
#define LOCKOUT_SQL 4
/* After tuning, until the signal strength is believed: two readings */
#define LOCKOUT_SETTLE_MS 60

/** For the busy lockout: a carrier over the squelch, tones not looked at */
static bool carrierBusy(const rtxStatus_t *status)
{
    uint8_t level = (status->sqlLevel != 0) ? status->sqlLevel : LOCKOUT_SQL;
    return (status->opStatus == RX)
        && (rtx_getRssi() > -127 + (level * 66) / 15 + 1);
}

void OpMode_FM::disable()
{
    // Clean shutdown.
    platform_ledOff(GREEN);
    platform_ledOff(RED);
    #ifdef CONFIG_FAST_COPY
    fastCopy_halt();
    #endif
    #ifdef CONFIG_FM_DATA
    fmData_stop();
    #endif
    audioPath_release(rxAudioPath);
    audioPath_release(txAudioPath);
    audioOpen = false;
    afOn      = false;
    #ifdef CONFIG_REPLAY
    #ifdef CONFIG_REPLAY_COMPACT
    fmData_record(false);
    #else
    audio_setRxRecord(false);
    #endif
    #endif
    #ifdef CONFIG_BCAST_FM
    bcast_halt();
    #endif
    #if defined(CONFIG_FM_VSC_TAP)
    fmData_speech(false);
    #elif defined(CONFIG_FM_VSC)
    audio_setVsc(false);
    #endif
    #ifdef CONFIG_FM_SCRAMBLER
    radio_setScrambler(0);
    #endif
    radio_disableRtx();
    #ifdef CONFIG_SSTV_TX
    sstvTx_stop("Stopped");
    sstvOnAir = false;
    #endif
    #ifdef CONFIG_SIDES
    secondRf = secondOpen = false;
    #endif
    rfSqlOpen = false;
    sqlOpen   = false;
    enterRx   = false;
    #ifdef CONFIG_VOX
    if(voxMonitoring)
        audio_setMicMonitor(false);
    voxMonitoring = false;
    voxKeyed = false;
    #endif
}

#ifdef CONFIG_ROGER_BEEP
/**
 * Play a talk permit tone in the radio's own speaker, blocking until it
 * ends, before the transmitter keys up (the player shared by every mode).
 *
 * @param style: talk permit style, 0 for none.
 */
static void playTalkPermit(uint8_t style)
{
    talkPermit_playLocal(style);
}
#endif

void OpMode_FM::update(rtxStatus_t *const status, const bool newCfg)
{
    #if defined(CONFIG_FAST_COPY) || defined(CONFIG_SPECTRUM) \
        || defined(CONFIG_SCAN_LOOK)
    // Fast copy, the spectrum view or the scan has the radio: no reception, no
    // transmission
    static bool borrowed;
    bool borrow = false;
    #ifdef CONFIG_FAST_COPY
    borrow = fastCopy_run(getTick());
    #endif
    #ifdef CONFIG_SPECTRUM
    if(!borrow)
        borrow = spectrum_run();
    #endif
    bool look = false;
    static bool looked; // Borrowed last by the scan
    #ifdef CONFIG_SCAN_LOOK
    if(!borrow && (status->opStatus != TX))
        borrow = look = scanLook_run();
    #endif
    if(borrow)
    {
        #ifdef CONFIG_FM_DATA
        fmData_run(true);
        #endif
        if(audioOpen)
        {
            audioPath_release(rxAudioPath);
            audioOpen = false;
            afOn = false;
            #ifdef CONFIG_REPLAY
            #ifdef CONFIG_REPLAY_COMPACT
            fmData_record(false);
            #else
            audio_setRxRecord(false);
            #endif
            #endif
        }
        sqlOpen = false;
        if(!borrowed)
        {
            // Not left as the squelch had them
            platform_ledOff(GREEN);
            platform_ledOff(RED);
        }
        borrowed = true;
        looked = look;
        if(!look) // It has slept
            sleepFor(0u, 10u);
        return;
    }
    if(borrowed)
    {
        // Receive normally again, with the configuration's settings
        borrowed = false;
        radio_disableRtx();
        status->opStatus = OFF;
        enterRx = true;
        if(looked)
        {
            // The RSSI is read before anything goes by it (the squelch, the
            // busy lockout)
            rfSqlOpen = false;
            radio_enableRx();
            status->opStatus = RX;
            enterRx = false;
            sleepFor(0u, 30u);
            return;
        }
    }
    #endif

    #if defined(PLATFORM_TTWRPLUS)
    // Set output volume by changing the HR_C6000 DAC gain
    _setVolume();
    #endif

    #ifdef CONFIG_FM_SCRAMBLER
    // The voice scrambler's code, for receiving and transmitting
    radio_setScrambler(state.settings.fmScrambler);
    #endif
    #if defined(CONFIG_FM_VSC) && !defined(CONFIG_FM_VSC_TAP)
    // Voice squelch: the audio of an open squelch is heard only while it
    // sounds like speech. Off (or not receiving FM): all of it as before
    audio_setVsc((state.settings.fmVsc != 0) && (status->opStatus == RX)
                 && (status->am == 0));
    #endif

    // RX logic
    bool chanOpen = false;
    bool retuned = (status->opStatus != RX);
    if(status->opStatus == RX)
    {
        // RF squelch mechanism
        // This turns squelch (0 to 15) into RSSI (-127.0dbm to -61dbm)
        rssi_t squelch = -127 + (status->sqlLevel * 66) / 15;
        rssi_t rssi    = rtx_getRssi();

        // Provide a bit of hysteresis, only change state if the RSSI has
        // moved more than 1dBm on either side of the current squelch setting.
        if((rfSqlOpen == false) && (rssi > (squelch + 1))) rfSqlOpen = true;
        if((rfSqlOpen == true)  && (rssi < (squelch - 1))) rfSqlOpen = false;

        // Local flags for current RF and tone squelch status
        bool rfSql   = ((status->rxToneEn == 0) && (rfSqlOpen == true));
        bool toneSql = ((status->rxToneEn == 1) && radio_checkRxDigitalSquelch());
        chanOpen = rfSql || toneSql;
    }
    else if((status->opStatus == OFF) && enterRx)
    {
        radio_disableRtx();

        radio_enableRx();
        status->opStatus = RX;
        enterRx = false;
    }

    bool heard = chanOpen; // On either receiver
    #ifdef CONFIG_SIDES
    secondUpdate(status);
    heard = heard || secondOpen;
    #endif

    // The broadcast radio, muted while the channel is heard or keyed
    bool bcastPlay = false;
    #ifdef CONFIG_BCAST_FM
    bcastPlay = bcast_update(heard, status->opStatus == TX, getTick())
             && (status->opStatus == RX);
    #endif

    #ifdef CONFIG_FM_VSC_TAP
    // Voice squelch: the speaker stays off until speech is heard. Not with
    // the second receiver, whose audio is in the same place
    bool judged = (state.settings.fmVsc != 0) && chanOpen
                  && (status->opStatus == RX) && (status->am == 0);
    #ifdef CONFIG_SIDES
    judged = judged && !secondOpen;
    #endif
    #ifdef CONFIG_FOX_HUNT
    // A hidden transmitter need not talk
    judged = judged && (status->fox == 0);
    #endif
    const bool noSpeech = !fmData_speech(judged);
    #endif

    // Audio control
    if(status->opStatus == RX)
    {
        bool silent = false;
        #ifdef CONFIG_FM_DATA
        // Alerts and packets are received without the speaker too
        silent = fmData_silent();
        #endif
        #ifdef CONFIG_FM_VSC_TAP
        silent = silent || noSpeech;
        #endif
        #ifdef CONFIG_FOX_HUNT
        silent = silent || (status->fox & 0x80) != 0;
        #endif
        bool want = (heard && !silent) || bcastPlay;
        if(!audioOpen && want)
        {
            rxAudioPath = audioPath_request(SOURCE_RTX, SINK_SPK, PRIO_RX);
            if(rxAudioPath > 0)
            {
                audioOpen = true;
                afOn = true;
            }
        }

        if(audioOpen && !want)
        {
            audioPath_release(rxAudioPath);
            audioOpen = false;
            afOn = false;
        }

        #if defined(CONFIG_BCAST_FM) || defined(CONFIG_SIDES)
        // The transceiver's audio only for the channel: the broadcast radio
        // or the second receiver alone is heard through the same path. Without it the path is only
        // open for the channel, and the audio driver turns that audio on.
        if(audioOpen && (afOn != chanOpen))
        {
            if(chanOpen)
                radio_enableAfOutput();
            else
                radio_disableAfOutput();
            afOn = chanOpen;
        }
        #endif
        #ifdef CONFIG_SIDES
        // Both heard: together
        radio_secondAudio(audioOpen && secondOpen);
        #endif

        sqlOpen = chanOpen && (audioOpen || silent);
    }

    #ifdef CONFIG_REPLAY
    // Instant replay keeps what is heard of the channel
    #ifdef CONFIG_REPLAY_COMPACT
    // From the audio itself: not while the speaker has the replay
    struct replayStatus replay;
    replay_get(&replay);
    fmData_record(sqlOpen && (status->opStatus == RX) && !replay.playing
                  && !fmData_waitsForSpeech() && replay_possible()
    #ifdef CONFIG_FOX_HUNT
                  && (status->fox == 0) // Not off its frequency, nor tones
    #endif
                  );
    #else
    audio_setRxRecord(sqlOpen && (status->opStatus == RX));
    #endif
    /* What it is, for the call history: the channel or the frequency */
    static bool tagged;
    if(sqlOpen && (status->opStatus == RX) && !tagged)
    {
        struct replayTag tag;
        memset(&tag, 0, sizeof(tag));
        tag.mode = OPMODE_FM;
        tag.hz = status->rxFrequency;
        strncpy(tag.channel, state.channel.name, sizeof(tag.channel) - 1);
        replay_setTag(&tag);
    }
    tagged = sqlOpen && (status->opStatus == RX);
    #endif


    // TX logic: PTT, or VOX (not while something is heard: the speaker
    // would key it)
    bool ptt   = platform_getPttStatus();
    bool sstv  = false;
    #ifdef CONFIG_SSTV_TX
    // A picture keys the transmitter as PTT does; PTT stops it
    ptt = sstvTx_ptt(ptt);
    sstvTx_pump();
    sstv = sstvTx_sending();
    // Never a picture's carrier with voice after it, or the reverse
    if((status->opStatus == TX) && (sstv != sstvOnAir))
        sstv = false;
    #endif
    bool keyed = ptt || sstv;
    #ifdef CONFIG_VOX
    keyed = voxUpdate(status, sqlOpen || heard || bcastPlay) || ptt || sstv;
    #endif

    // Transmit Off or the TX timeout, read here too: a missed RTX sync
    // must not leave FM transmitting
    bool txBlocked = (status->txDisable != 0)
                     || rtx_txBlocked(status->opStatus == TX);
    // Busy lockout: a carrier over the squelch, whatever its tone. Just
    // tuned here (a scan or Dual-Watch ended by PTT), the signal strength is
    // the last frequency's: wait for this one's
    static long long tunedAt;
    if(newCfg || retuned)
        tunedAt = getTick();
    if(state.settings.busyLockout && (status->opStatus == RX)
       && (getTick() - tunedAt < LOCKOUT_SETTLE_MS))
        keyed = false;
    else if(rtx_busyLockout(keyed && !txBlocked, status->opStatus == TX,
                       carrierBusy(status)))
        txBlocked = true;
    #ifdef CONFIG_SSTV_TX
    // Refused or stopped by any of that: the picture is over, and is not
    // started again by itself
    if(sstv && txBlocked)
    {
        const char *why = nullptr;
        #ifdef CONFIG_TX_GUARD
        why = radio_txWhy();
        #endif
        sstvTx_stop((why != nullptr)     ? why
                    : state.txBusy       ? "Channel busy"
                    : state.txTimedOut   ? "Time limit"
                                         : "Can't send here");
        sstv = keyed = false;
    }
    #endif

    #ifdef CONFIG_VOX
    // Stopped by the TX timeout: not again until it is quiet
    if(txBlocked && voxKeyed)
    {
        voxKeyed = false;
        voxWaitQuiet = true;
    }
    #endif

    if(keyed && (status->opStatus != TX) && !txBlocked)
    {
        audioPath_release(rxAudioPath);
        audioOpen = false;
        afOn = false;
        sqlOpen = false;
        #ifdef CONFIG_FM_DATA
        // Ended now: ending it later would mute the transmitter's chip
        fmData_run(true);
        #endif
        radio_disableRtx();

        #ifdef CONFIG_ROGER_BEEP
        // Not for VOX: it would delay the start of what is said
        if(ptt)
            playTalkPermit(state.settings.talkPermit);
        #endif

        #ifdef CONFIG_REMOTE_AUDIO
        // A computer's PTT: its microphone, not the radio's
        remoteTx = remoteAudio_active();
        if(remoteTx)
        {
            txAudioPath = -1;
            remoteAudio_startTx();
        }
        else
        #endif
        txAudioPath = audioPath_request(SOURCE_MIC, SINK_RTX, PRIO_TX);
        radio_enableTx();

        #ifdef CONFIG_TX_GUARD
        if(radio_getStatus() != TX)
        {
            // The radio refused, or did not do as told: as after a timeout,
            // not again until PTT is let go
            state.txTimedOut = true;
            #ifdef CONFIG_SSTV_TX
            sstvTx_stop(radio_txWhy() != nullptr ? radio_txWhy()
                                                 : "Can't send here");
            #endif
            audioPath_release(txAudioPath);
            enterRx = true;
            status->opStatus = OFF;
            return;
        }
        #endif
        status->opStatus = TX;
        #ifdef CONFIG_SSTV_TX
        sstvOnAir = sstv;
        if(sstv)
            radio_sstvStart();
        #endif
        #ifdef CONFIG_DTMF
        dtmf_clear();
        dtmfSending = 0;
        #endif
    }

    #ifdef CONFIG_DTMF
    // A keypad key held while transmitting: its DTMF tones
    // or 1750 Hz (DTMF_KEY_1750)
    char sending = dtmf_current();
    #ifdef CONFIG_SSTV_TX
    if(sstvOnAir)
        sending = 0; // The generator has the picture
    #endif
    if(keyed && (status->opStatus == TX) && (sending != dtmfSending))
    {
        uint16_t low = 0, high = 0;
        dtmfSending = sending;
        if(dtmfSending != 0)
            dtmf_tones(dtmfSending, &low, &high);
        radio_setTxDtmf(low, high);
    }
    #endif

    // Let go, or the transmitter turned off while sending (Transmit > TX
    // timeout)
    if((!keyed || txBlocked) && (status->opStatus == TX))
    {
        #ifdef CONFIG_DTMF
        if(dtmfSending != 0)
        {
            radio_setTxDtmf(0, 0);
            dtmfSending = 0;
        }
        #endif

        #ifdef CONFIG_ROGER_BEEP
        bool beep = true;
        #ifdef CONFIG_SSTV_TX
        beep = !sstvOnAir;
        #endif
        if(beep)
            rogerBeep_play(state.settings.rogerBeep, radio_setTxTone);
        #endif
        #ifdef CONFIG_SSTV_TX
        sstvOnAir = false;
        #endif

        #ifdef CONFIG_REMOTE_AUDIO
        if(remoteTx)
        {
            remoteAudio_stopTx();
            remoteTx = false;
        }
        #endif
        audioPath_release(txAudioPath);
        radio_disableRtx();

        status->opStatus = OFF;
        enterRx = true;
        sqlOpen = false;  // Force squelch to be redetected.
    }

    // Led control logic
    switch(status->opStatus)
    {
        case RX:
            if(radio_checkRxDigitalSquelch())
            {
                platform_ledOn(GREEN);  // Red + green LEDs ("orange"): tone squelch open
                platform_ledOn(RED);
            }
            else if(rfSqlOpen || heard)
            {
                platform_ledOn(GREEN);  // Green LED only: RF squelch open
                platform_ledOff(RED);
            }
            else
            {
                platform_ledOff(GREEN);
                platform_ledOff(RED);
            }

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

    #ifdef CONFIG_MORSE_ID
    // The call sign a repeater sends, in what is heard of the channel (the
    // second receiver's audio is in the same place)
    bool morse = sqlOpen && (status->opStatus == RX) && (status->am == 0)
                 && !state.settings.morseIdOff;
    #ifdef CONFIG_SIDES
    morse = morse && !secondOpen;
    #endif
    #ifdef CONFIG_FOX_HUNT
    // Listening would turn the chip's audio on, into the fox hunt's tone
    morse = morse && ((status->fox & 0x80) == 0);
    #endif
    fmData_morse(morse, status->rxFrequency);
    #endif

    #ifdef CONFIG_FM_DATA
    // The receiver's audio for data; with it the update rate is the same
    if(fmData_run((status->opStatus != RX) || bcastPlay))
        return;
    #endif

    // Sleep thread for 30ms for 33Hz update rate
    sleepFor(0u, 30u);
}

bool OpMode_FM::rxSquelchOpen()
{
    return sqlOpen;
}
