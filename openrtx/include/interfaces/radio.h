/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RADIO_H
#define RADIO_H

#include "hwconfig.h"
#include <stdbool.h>
#include <stdint.h>
#include "rtx/rtx.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * This file provides a common interface for the platform-dependent low-level
 * rtx driver. Top level application code normally does not have to call directly
 * the API functions provided here, since all the transceiver managment, comprised
 * the handling of digital protocols is done by the 'rtx' module.
 *
 * The radio functionalities are controlled by means of an rtxStatus_t data
 * structure containing all the parameters required to define a given operating
 * configuration for the RF stage such as TX and RX frequencies, ...
 * The data structure is internally accessed by each of the API functions and is
 * guaranteed that the access is performed in read only mode.
 */

/**
 * Initialise low-level radio transceiver.
 *
 * @param rtxState: pointer to an rtxStatus_t structure used to describe the
 * operating configuration of the radio module.
 */
void radio_init(const rtxStatus_t *rtxState);

/**
 * Shut down low-level radio transceiver.
 */
void radio_terminate();

/**
 * Set current operating mode.
 *
 * @param mode: new operating mode.
 */
void radio_setOpmode(const enum opmode mode);

/**
 * Check if digital squelch is opened, that is if a CTC/DCS code is being
 * detected.
 *
 * @return true if RX digital squelch is enabled and if the configured CTC/DCS
 * code is present alongside the carrier.
 */
bool radio_checkRxDigitalSquelch();

/**
 * Enable AF output towards the speakers.
 */
void radio_enableAfOutput();

/**
 * Disable AF output towards the speakers.
 */
void radio_disableAfOutput();

/**
 * Enable the RX stage.
 */
void radio_enableRx();

/**
 * Enable the TX stage.
 */
void radio_enableTx();

#ifdef CONFIG_DMR_TX_PULSED
/**
 * Key the power amplifier on or off while the transmitter stays on (the
 * synthesizer locked), for pulsed DMR transmit. Does nothing unless the
 * radio is transmitting. Called from the pulse thread (txpulse_c62.c).
 *
 * @param on: amplifier on, else off.
 */
void radio_txPa(bool on);

#ifdef CONFIG_DMR_TX_RAMP
/** The amplifier bias at full power (the BK4819's REG_36, bits 15:8) */
#define RADIO_PA_BIAS_FULL 0xdf

/**
 * Set the amplifier's bias, for soft edges on pulsed DMR transmit
 * (C62_DMR_TX_RAMP). Does nothing unless the radio is transmitting. The
 * bias is back at RADIO_PA_BIAS_FULL when the radio stops transmitting.
 *
 * @param level: 0 to RADIO_PA_BIAS_FULL.
 */
void radio_txPaBias(uint8_t level);
#endif
#endif

/**
 * Disable both the RX and TX stages, as long as transmission of CTC/DCS code
 * and digital squelch.
 */
void radio_disableRtx();

/**
 * Update configuration of the radio module to match the one currently described
 * by the rtxStatus_t configuration data structure.
 * This function has to be called whenever the configuration data structure has
 * been updated, to ensure all the operating parameters of the radio driver are
 * correctly configured.
 */
void radio_updateConfiguration();

/**
 * Set a fine offset of the receive frequency, added to the configured one,
 * for an automatic frequency correction. Applied at once when receiving.
 * Implemented only by radios with CONFIG_TETRA_AFC.
 *
 * @param hz: offset in Hz.
 */
void radio_setRxOffset(int32_t hz);

/**
 * Get the current RSSI level in dBm.
 *
 * @return RSSI level in dBm.
 */
rssi_t radio_getRssi();

#ifdef CONFIG_FAST_COPY
/**
 * Fast copy (core/fast_copy.h): start measuring the frequency of a strong
 * transmitter next to the radio, with the receive front end off so that
 * only one that close gets through. While receiving.
 */
void radio_fastCopyStart();

/**
 * @param hz: the frequency measured, Hz.
 * @return true when a measurement is ready; the scanner then stops until
 * radio_fastCopyStart() again.
 */
bool radio_fastCopyFreq(uint32_t *hz);

/**
 * Listen on a frequency for a CTCSS tone or DCS code.
 *
 * @param hz: frequency, Hz.
 */
void radio_fastCopyTone(uint32_t hz);

/**
 * @param tone: the tone found, in the rtx encoding (CTCSS in tenths of Hz,
 * or a DCS code with RTX_TONE_DCS, core/cps.h).
 * @return true if one was found since radio_fastCopyTone().
 */
bool radio_fastCopyToneResult(uint16_t *tone);

/**
 * FM tone scan (core/tone_scan.h): listen on a frequency with the audio, the
 * tone squelch and the voice scrambler off, and look for its CTCSS tone or
 * DCS code. radio_fastCopyStop() ends it.
 *
 * @param hz: frequency, Hz.
 */
void radio_toneScanStart(uint32_t hz);

/** Look again, from scratch, after a reading. */
void radio_toneScanArm(uint32_t hz);

/**
 * What the scanner has found since it was last armed.
 *
 * @param ctcss: a tone, tenths of Hz, 0 for none.
 * @param dcs: codeword is one.
 * @param codeword: a DCS codeword, 23 bits, from any bit on.
 * @return true if there is either.
 */
bool radio_toneScanRead(uint16_t *ctcss, bool *dcs, uint32_t *codeword);

/** Stop the scanners. Reception is set up again with radio_enableRx(). */
void radio_fastCopyStop();

/**
 * Fast copy of a DMR radio (core/fast_copy_sweep.h), after
 * radio_fastCopyStart(): tune the receiver there, the frequency counter
 * off, and read the signal strength once it has settled.
 *
 * @param hz: frequency, Hz.
 * @param wide: the 25 kHz channel filter, else 12.5 kHz.
 * @return the signal strength, dBm.
 */
rssi_t radio_fastCopySweepRssi(uint32_t hz, bool wide);

/** Readings of radio_fastCopySettle() */
#define FAST_COPY_SETTLE_N 5

/**
 * How fast the signal strength comes up after a retune, on a radio just found
 * (for the log: how short the sweep's settling time could be).
 *
 * @param hz: its frequency, Hz.
 * @param out: dBm read 300, 600, 900, 1200 and 1500 us after the retune, each
 * the strongest of several (DMR is sent in bursts).
 */
void radio_fastCopySettle(uint32_t hz, rssi_t out[FAST_COPY_SETTLE_N]);
#endif

#ifdef CONFIG_BCAST_FM
/**
 * Broadcast FM receiver (core/bcast.h), a chip of its own: power it on and
 * tune it, or power it off. Its audio reaches the speaker through the
 * radio's receive audio path, with the transceiver's own audio off.
 *
 * @param hz: frequency, Hz, or 0 to power off.
 */
void radio_bcastPower(uint32_t hz);

/** @param hz: frequency to tune, Hz. */
void radio_bcastTune(uint32_t hz);

#ifdef CONFIG_BCAST_SSB
/** Can it receive a single sideband? */
bool radio_bcastSsb(void);

/** What the next radio_bcastPower() and radio_bcastTune() are for.
 * @param side: -1 the lower sideband, 1 the upper one, 0 neither. */
void radio_bcastSide(int8_t side);
#endif

/** @param mute: true to mute the broadcast receiver's audio. */
void radio_bcastMute(bool mute);

/**
 * Signal of the broadcast station tuned.
 *
 * @param rssi: signal level, 0 to 255.
 * @param snr: signal to noise, 0 to 15.
 * @param railed: true if its frequency control is at a limit (not on a
 * station).
 */
void radio_bcastSignal(uint8_t *rssi, uint8_t *snr, bool *railed);
#endif

#ifdef CONFIG_DTMF
/**
 * Send a DTMF key's two tones while transmitting (core/dtmf.h), the
 * microphone muted meanwhile.
 *
 * @param low: row tone, Hz, or 0 to stop.
 * @param high: column tone, Hz, or 0 for the low tone alone (1750 Hz).
 */
void radio_setTxDtmf(uint16_t low, uint16_t high);
#endif

#ifdef CONFIG_SPECTRUM
/**
 * Spectrum view (core/spectrum.h): get ready to read the signal strength
 * across a band, audio off. While receiving.
 */
void radio_spectrumStart();

/**
 * Tune to a frequency and read the signal strength there.
 *
 * @param hz: frequency, Hz.
 * @return the signal strength, dBm.
 */
rssi_t radio_spectrumRssi(uint32_t hz);

/** Done. Reception is set up again with radio_enableRx(). */
void radio_spectrumStop();
#endif

#if defined(CONFIG_FAST_COPY) || defined(CONFIG_SCAN_LOOK)
/**
 * While a sweep runs, the thread that calls this (rtx) before the others:
 * all of them have the lowest priority with no time slicing, so each settling
 * would else last until a screen redraw is over. The sweep sleeps most of the
 * time, and the UI draws then.
 *
 * @param raise: true to go first, false to be as before.
 */
void radio_sweepPriority(bool raise);
#endif

#ifdef CONFIG_SCAN_LOOK
/** Channel scan's quick look (core/scan_look.h): get ready to tune around. */
void radio_scanLookStart();

/**
 * Tune to a frequency to read its signal strength with radio_getRssi(),
 * which needs SCAN_LOOK_SETTLE_US to be right.
 *
 * @param hz: frequency, Hz.
 * @param wide: 25 kHz channel filter, else 12.5 kHz.
 */
void radio_scanLookTune(uint32_t hz, bool wide);

/**
 * The same for the VFO scan's sweep (core/scan_sweep.h).
 *
 * @param hz: frequency, Hz.
 * @param coarse: through the widest filter, for several steps at once; else
 * the 12.5 kHz one.
 */
void radio_scanSweepTune(uint32_t hz, bool coarse);

/** Done, the receiver about to be set up by someone else: only what that
 * would leave as the look had it is put back. */
void radio_scanLookDrop();

/** Done: receive again as configured. */
void radio_scanLookStop();
#endif

#ifdef CONFIG_FM_SCRAMBLER
/**
 * The voice scrambler (frequency inversion) of FM, transmitting and
 * receiving: applied by the next radio_enableRx() / radio_enableTx(), and at
 * once while receiving or transmitting. Off in every other mode and in AM.
 *
 * @param code: 0 off, else the scrambler code, 1 to FM_SCRAMBLER_CODES
 *              (core/fm_privacy.h).
 */
void radio_setScrambler(uint8_t code);
#endif

#ifdef CONFIG_ROGER_BEEP
/**
 * While transmitting, add a tone to the transmitted audio, for roger beeps
 * (core/roger_beep.h).
 *
 * @param hz: tone frequency, Hz; 0 turns the tone off.
 */
void radio_setTxTone(uint16_t hz);
#endif

#ifdef CONFIG_TX_GUARD
/**
 * Bounds of the radio's own on transmitting: how hot it may have become, its
 * battery. To be called on every pass, transmitting or not (rtx_txBlocked()).
 *
 * @return true if it may not transmit now, or must stop.
 */
bool radio_txMustStop();

/** Why it did not transmit the last time, or stopped, for the screen; NULL if
 * the radio had no part in it. */
const char *radio_txWhy();
#endif

#ifdef CONFIG_SIDES
/**
 * Whether two frequencies can be received at the same time, each on a
 * receiver of its own.
 */
bool radio_together(uint32_t a, uint32_t b);

/**
 * The second receiver, on rtxStatus_t's second while the first receives FM.
 * Set by radio_enableRx().
 *
 * @param rssi: its RSSI, dBm.
 * @return false if it is off.
 */
bool radio_secondRssi(rssi_t *rssi);

/** @return true if it hears its tone or code */
bool radio_secondTone();

/** Its audio, heard together with the first's */
void radio_secondAudio(bool on);
#endif

/**
 * Get the current operating status of the radio module.
 *
 * @return current operating status.
 */
enum opstatus radio_getStatus();

#ifdef CONFIG_SSTV_TX
/** While transmitting in FM: a picture's tones (core/sstv_tx.h) in place of
 * the microphone, until the transmitter stops */
void radio_sstvStart(void);
#endif

#ifdef __cplusplus
}
#endif

#endif /* RADIO_H */
