/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <interfaces/nvmem.h>

#include <hwconfig.h>
#include <interfaces/nvmem.h>
#include <interfaces/radio.h>
#include <interfaces/delays.h>
#include <core/utils.h>

#include <algorithm>
#include <string>

#include "drivers/baseband/BK4819.h"
#include "drivers/baseband/pa_curve_c62.h"
#include "core/am_agc.h"
#include "core/tx_band.h"
#ifdef CONFIG_BCAST_FM
#include "drivers/I2C/i2c_bitbang.h"
#endif
#include "radioUtils.h"
#ifdef C62_BASEBAND_DUMP
#include "../audio/baseband_dump_c62.h"
#endif

#include <zephyr/drivers/pwm.h>
#include <zephyr/kernel.h>

/**
 * Set the TX power with the APC voltage, a 1 kHz PWM on pin A03
 *
 * @param permille: duty cycle, 0 to 1000 (pa_curve_c62.h)
 */
static void set_tx_power(uint32_t permille)
{
    uint32_t period_us = 1000; // 1kHz PWM frequency
    uint32_t pulse_us = permille;

    int ret = pwm_set_dt(&pwm_rf_apc, PWM_USEC(period_us), PWM_USEC(pulse_us));

    if (ret < 0) {
        printk("Failed to set TX power PWM: %d\n", ret);
    }
}

static const rtxStatus_t
    *config; // Pointer to data structure with radio configuration

static enum opstatus radioStatus; // Current operating status
static enum opmode radioMode;     // Current operating mode
static bool rxVhf;                // RX on the VHF LNA, else UHF

/*
 * Fine RX tuning offset, Hz, added to the channel frequency: for tests and
 * a frequency correction loop. See c62_setRxOffset().
 */
static volatile int32_t rxOffset;

/**
 * @return true if the frequency is received through the VHF LNA.
 */
static bool vhfLna(uint32_t freq)
{
    return freq < 174000000;
}

/*
 * BK4819 REG_43 for M17 RX, written whole (see the V3 register list):
 *   <14:12> RF filter bandwidth, 7 = 4.5 kHz (the widest)
 *   <11:9>  RF filter bandwidth used when the signal is weak, same table.
 *           Leaving it narrower than <14:12> makes the chip narrow the
 *           channel filter at low SNR, so set it to the same value.
 *   <8:6>   AF TX LPF2, TX only
 *   <5:4>   BW mode: 0 = 12.5 kHz, 1 = 6.25 kHz, 2 = 25 kHz. <5> doubles
 *           the RF filter bandwidths and the IF (REG_3D).
 *   <3>     undocumented, 1 in every known firmware
 *   <2>     +6 dB after FM demodulation
 *
 * 0x7808: 4.5 kHz / weak 3.75 kHz, 12.5 kHz mode (M17 default)
 * 0x7828: 4.5 kHz / weak 3.75 kHz, 25 kHz mode (doubled)
 * 0x7e28: 4.5 kHz / weak 4.5 kHz,  25 kHz mode (widest documented setting)
 */
#ifdef C62_WIDE_RX
#define C62_M17_RX_REG43 0x7e28
#else
#define C62_M17_RX_REG43 0x7808
#endif

/* Read by the baseband dump: the REG_43 value currently in use for RX */
/* audio_c62.c: the speaker amplifier kept off while transmitting */
extern "C" void audio_c62TxMute(bool on);

extern "C" {
volatile uint16_t c62_rx_reg43 = C62_M17_RX_REG43;
}

#ifdef C62_REG43_SWEEP
/*
 * Cycle REG_43 through these values in M17 RX, C62_REG43_SWEEP_MS each, to
 * measure them with a fixed test signal. Each dump packet carries the value
 * in use. The last three have undocumented bits set. The sweep clock only
 * runs while the dump records, so with the default dwell one 10.4 s burst
 * covers all seven values.
 */
static const uint16_t reg43Sweep[] = {
    0x7808, // M17 default, 12.5 kHz
    0x7828, // 25 kHz, weak-signal filter 3.75 kHz
    0x7e28, // 25 kHz, weak-signal filter 4.5 kHz
    0x7e2c, // as above, +6 dB after demodulation
    0x7e38, // BW mode 3 (undocumented)
    0x7e20, // bit 3 cleared (undocumented)
    0xfe28, // bit 15 set (undocumented)
};
#ifndef C62_REG43_SWEEP_MS
#define C62_REG43_SWEEP_MS 1400
#endif
static size_t reg43SweepIndex;
static int64_t reg43SweepLast;    // Uptime at the previous check
static int64_t reg43SweepElapsed; // Recorded time on the current value
static bool reg43SweepStarted;
#endif

#define C62_FLAT_REG40 0x1582 // REG_40<12:0>, TX deviation: see m17Fields

/*
 * C62 BK4819 fields for M17, on top of bk4819_setFlatAudio(): RX and TX
 * values, and the bits that keep their FM value in TX. M17 RX uses AF bypass,
 * REG_47 bit 1 and RX gain2 0x3f, see
 * https://wiki.m17foundation.org/index.php?title=A36Plus
 * The FM values are saved when entering M17 and restored when leaving.
 */
static const struct {
    bk4819_reg_t reg;
    uint16_t mask;
    uint16_t rx;
    uint16_t tx;
    uint16_t txFm;
} m17Fields[] = {
    // TX deviation on, raw value 0x582 (not Hz) for the TX DAC gain in
    // hwconfig.h; YSF and P25 transmit with their own (txDeviation())
    { BK4819_REG_40, 0x1fff, C62_FLAT_REG40, C62_FLAT_REG40, 0x0000 },
    // TX: 4.5 kHz RF / 3.75 kHz weak-signal filter, 12.5 kHz channel.
    // RX: overwritten with c62_rx_reg43 by applyM17Fields()
    { BK4819_REG_43, 0x7ffc, 0x7808, 0x7808, 0x0000 },
    { BK4819_REG_47, 0x0002, 0x0002, 0x0000, 0x0002 }, // Bit 1
    // RX gain1 -6 dB, RX gain2 0x3f
    { BK4819_REG_48, 0x0ff0, 0x07f0, 0x0400, 0x03f0 },
    { BK4819_REG_7D, 0x001f, 0x0000, 0x0000, 0x0000 }, // Minimum mic gain
    { BK4819_REG_7E, 0x8000, 0x0000, 0x8000, 0x0000 }, // AGC fix mode in TX
};

static uint16_t fmFields[ARRAY_SIZE(m17Fields)];

/*
 * REG_40's TX deviation field for YSF: C4FM's outer symbols are +-2700 Hz on
 * air, and its samples cannot be larger (YSF_MOD_OUTER_HZ, DvTx.h). Bits 11:0
 * are a logarithmic gain, 256 counts double the deviation, bit 12 turns it
 * on. Ultra62's HackRF measured 1965 Hz with the other modes' 0x582 and
 * 2547 Hz with 0x5f7, so 0x5f7 + 256 * log2(2700 / 2547) = 0x60d. If it
 * measures d Hz here, add
 * 256 * log2(2700 / d). An SDR recording of ours has the outer symbols where
 * the 2700 Hz samples had them with 0x582 (2026-12-24).
 */
#define REG40_DEVIATION_MASK 0x1fff
#define C62_YSF_TX_REG40 0x160d
/* P25: samples of 1500 Hz for 1800 (OpMode_P25.cpp), 256 * log2(1.2) more */
#define C62_P25_TX_REG40 0x15c5

static void setTxDeviation(uint16_t field)
{
    uint16_t value = BK4819_readReg(&c62_bk4819, BK4819_REG_40);
    BK4819_writeReg(&c62_bk4819, BK4819_REG_40,
                    (value & ~REG40_DEVIATION_MASK) | field);
}

/** The TX deviation field a mode transmits with */
static uint16_t txDeviation(enum opmode mode)
{
    return (mode == OPMODE_YSF) ? C62_YSF_TX_REG40 :
           (mode == OPMODE_P25) ? C62_P25_TX_REG40 :
                                  C62_FLAT_REG40;
}

/* TETRA receive: AF RX gain 2 (REG_48<9:4>), c62_setTetraRxGain() */
#define REG48_GAIN2_MASK 0x03f0
static volatile uint8_t tetraRxGain2 = 0x3f;

static void applyTetraRxGain(void)
{
    uint16_t value = BK4819_readReg(&c62_bk4819, BK4819_REG_48);
    BK4819_writeReg(&c62_bk4819, BK4819_REG_48,
                    (value & ~REG48_GAIN2_MASK)
                        | ((uint16_t)(tetraRxGain2 & 0x3f) << 4));
}

/**
 * Digital modes receive through the flat, wide M17 audio path: M17, and
 * TETRA, DMR, NXDN, P25, D-STAR, YSF and dPMR.
 */
static bool flatMode(enum opmode mode)
{
    return (mode == OPMODE_M17) || (mode == OPMODE_TETRA)
        || (mode == OPMODE_DMR) || (mode == OPMODE_NXDN)
        || (mode == OPMODE_P25) || (mode == OPMODE_DSTAR)
        || (mode == OPMODE_YSF) || (mode == OPMODE_DPMR);
}

/**
 * Apply the M17 audio settings for receiving or transmitting.
 *
 * @param transmit: true for TX, false for RX.
 */
static void applyM17Fields(bool transmit)
{
    bk4819_setFlatAudio(&c62_bk4819, true);

    for (size_t i = 0; i < ARRAY_SIZE(m17Fields); i++) {
        const auto &field = m17Fields[i];
        uint16_t value = BK4819_readReg(&c62_bk4819, field.reg) & ~field.mask;
        value |= transmit ? field.tx | (fmFields[i] & field.txFm) : field.rx;
        BK4819_writeReg(&c62_bk4819, field.reg, value);
    }

    if (transmit && txDeviation(radioMode) != C62_FLAT_REG40)
        setTxDeviation(txDeviation(radioMode));

    if (!transmit)
        BK4819_writeReg(&c62_bk4819, BK4819_REG_43, c62_rx_reg43);
    if (!transmit && radioMode == OPMODE_TETRA && tetraRxGain2 != 0x3f)
        applyTetraRxGain();

#ifdef C62_TETRA_IF_DC_FILTER
    /*
     * TETRA receive: re-enable the RX IF DC filter (REG_7E<2:0>, default
     * 0b110) that the flat audio mode bypasses. With it off, the IF DC
     * offset of this low-IF receiver reaches the demodulator as a tone at
     * the IF (16.9 kHz in 25 kHz mode), one-sided: it distorts the +3pi/4
     * symbols much more than the -3pi/4 ones. The wanted signal is centred
     * on the IF, so filtering DC at the IF input does not touch it.
     */
    if (!transmit && radioMode == OPMODE_TETRA) {
        uint16_t value = BK4819_readReg(&c62_bk4819, BK4819_REG_7E);
        BK4819_writeReg(&c62_bk4819, BK4819_REG_7E, (value & ~0x0007) | 0x0006);
    }
#endif
}

/* The BK4819 GPIOs to control the C62 LNA and PA */
enum {
    GPIO_VHF_RX_LNA = 0,
    GPIO_UHF_RX_LNA,
    GPIO_VHF_TX_PA,
    GPIO_UHF_TX_PA,
    GPIO_ALC_TX_LED
};

#ifdef CONFIG_FM_SCRAMBLER
/* The voice scrambler code asked for, and the one in the chip (0 off) */
static uint8_t scrWant, scrSet;

/**
 * The chip's voice scrambler to what is asked, in FM only (not AM, not any
 * other mode).
 *
 * @param force: write it even if the chip should have it already (a tone
 *               generator use overwrites REG_71).
 */
static void applyScrambler(bool force)
{
    bool fm = (radioMode == OPMODE_FM) && (config == NULL || !config->am);
    uint8_t want = fm ? scrWant : 0;
    if (want == scrSet && !(force && want != 0))
        return;
    bk4819_set_scrambler(&c62_bk4819, want);
    scrSet = want;
}

void radio_setScrambler(uint8_t code)
{
    scrWant = code;
    /* Applied by the next receive or transmit; at once if one is going */
    if (radioStatus != OFF)
        applyScrambler(false);
}
#endif

/* The receiver is set up for AM (bk4819_setAmReceive()) */
static bool amSet;

/* AM: the front end gain is ours (core/am_agc.h), stepped by every reading
 * of the signal strength in radio_getRssi(). Off while something else reads
 * the strength on other frequencies: those want the most gain */
static struct amAgc amAgc;
static bool amGainOn;

static void amGainStart(void)
{
    amAgc_start(&amAgc);
    bk4819_setRxGain(&c62_bk4819, amAgcGains[0].reg);
    amGainOn = true;
}

static void amGainStop(void)
{
    if (!amGainOn)
        return;
    amGainOn = false;
    bk4819_setRxGainAuto(&c62_bk4819);
}

/** The receiver for AM or not, as the configuration and the mode ask */
static void applyAm(void)
{
    bool want = (radioMode == OPMODE_FM) && (config != NULL) && config->am;
    if (!want)
        amGainStop();
    if (want == amSet)
        return;
    bk4819_setAmReceive(&c62_bk4819, want);
    amSet = want;
}

void radio_init(const rtxStatus_t *rtxState)
{
    config = rtxState;
    radioStatus = OFF;
    radioMode = OPMODE_FM;
    amSet = false; /* The chip starts in FM (reset) */
    amGainOn = false;
#ifdef CONFIG_FM_SCRAMBLER
    scrSet = 0; /* The chip starts with it off (reset) */
#endif

    BK4819_SetAF(&c62_bk4819, 0);

#ifdef CONFIG_BCAST_FM
    /* The BK1080's bit-banged bus, chip powered off until the FM radio */
    i2cBitbang_init(c62_bk1080.i2c);
    gpioPin_setMode(&c62_bk1080.pwr, OUTPUT);
    gpioPin_set(&c62_bk1080.pwr);
#endif

    gpioDev_setMode(&c62_bk4819_gpio, GPIO_VHF_RX_LNA, OUTPUT_ACTIVE_LOW);
    gpioDev_setMode(&c62_bk4819_gpio, GPIO_UHF_RX_LNA, OUTPUT_ACTIVE_LOW);
    gpioDev_setMode(&c62_bk4819_gpio, GPIO_VHF_TX_PA, OUTPUT);
    gpioDev_setMode(&c62_bk4819_gpio, GPIO_UHF_TX_PA, OUTPUT);
    gpioDev_setMode(&c62_bk4819_gpio, GPIO_ALC_TX_LED, OUTPUT);
}

void radio_terminate()
{
}

void radio_tuneVcxo(const int16_t vhfOffset, const int16_t uhfOffset)
{
    (void)vhfOffset;
    (void)uhfOffset;
}

void radio_setOpmode(const enum opmode mode)
{
    if (mode == radioMode)
        return;

    // The core calls this before disabling the old mode: unkey first
    radio_disableRtx();
    radio_disableAfOutput();

    if (flatMode(radioMode)) {
        for (size_t i = 0; i < ARRAY_SIZE(m17Fields); i++) {
            const auto &field = m17Fields[i];
            uint16_t value = BK4819_readReg(&c62_bk4819, field.reg);
            BK4819_writeReg(&c62_bk4819, field.reg,
                            (value & ~field.mask) | fmFields[i]);
        }
        bk4819_setFlatAudio(&c62_bk4819, false);
    }

    // Save the FM values; radio_enableRx/Tx() apply the M17 ones
    if (flatMode(mode)) {
        for (size_t i = 0; i < ARRAY_SIZE(m17Fields); i++) {
            const auto &field = m17Fields[i];
            fmFields[i] = BK4819_readReg(&c62_bk4819, field.reg) & field.mask;
        }
    }

    radioMode = mode;
    applyAm();
#ifdef CONFIG_FM_SCRAMBLER
    applyScrambler(false);
#endif
}

/**
 * Set the CTCSS/DCS generator and detector for a tone of the rtx
 * configuration: a CTCSS frequency in tenths of Hz, or a DCS code
 * (RTX_TONE_DCS, core/cps.h).
 *
 * @param tone: the tone.
 * @param transmit: for transmitting, else for receiving.
 */
static void setTone(uint16_t tone, bool transmit)
{
#ifdef CONFIG_DCS
    if (tone & RTX_TONE_DCS) {
        uint32_t cw = dcsCodeWord(tone & 0x1ff, (tone & RTX_TONE_DCS_INV) != 0);
        /*
         * CDCSS (mode bit 10 clear), 23-bit code (bit 11 clear), the codeword
         * as given (an inverted code is
         * already inverted), no auto bandwidth, TX gain 51; REG_07 2775 is
         * the 134.4 bit/s clock; REG_08 takes the codeword's low then
         * high 12 bits
         */
        BK4819_writeReg(&c62_bk4819, BK4819_REG_51,
                        BK4819_REG51_TX_CTCDSS_ENABLE | BITV(51, 0));
        BK4819_writeReg(&c62_bk4819, BK4819_REG_07, 2775);
        BK4819_writeReg(&c62_bk4819, BK4819_REG_08, cw & 0xfff);
        BK4819_writeReg(&c62_bk4819, BK4819_REG_08,
                        0x8000 | ((cw >> 12) & 0xfff));
        return;
    }
#endif
    if (transmit)
        bk4819_enable_tx_ctcss(&c62_bk4819, tone);
    else
        bk4819_enable_rx_ctcss(&c62_bk4819, tone);
}

bool radio_checkRxDigitalSquelch()
{
#ifdef CONFIG_DCS
    /*
     * DCS: the code programmed, received as it is (REG_0C bit 14) or
     * inverted (bit 15). Both open the squelch: the discriminator's
     * polarity decides which one a code arrives as.
     */
    if (config != NULL && config->rxToneEn && (config->rxTone & RTX_TONE_DCS))
        return (BK4819_readReg(&c62_bk4819, BK4819_REG_0C)
                & (BK4819_FLAG_CDCSS_PCR | BK4819_FLAG_CDCSS_PNR))
            != 0;
#endif
    return bk4819_get_ctcss(&c62_bk4819);
}

/* The AF output on, and demodulating AM (for radio_updateConfiguration) */
static bool afOn, afAm;

void radio_enableAfOutput()
{
    afOn = true;
    afAm = false;
    if (flatMode(radioMode)) {
        BK4819_SetAF(&c62_bk4819, BK4819_AF_TYPE_BYPASS);
    } else {
        afAm = (config != NULL) && config->am;
        bk4819_set_modulation(&c62_bk4819, !afAm);
    }
}

void radio_disableAfOutput()
{
    afOn = false;
    BK4819_SetAF(&c62_bk4819, 0);
}

void radio_enableRx()
{
    if (radioStatus == TX)
        audio_c62TxMute(false);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_VHF_RX_LNA);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_UHF_RX_LNA);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_VHF_TX_PA);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_UHF_TX_PA);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_ALC_TX_LED);

    //Before enable RX path delay to allow hardware to settle
    delayMs(5);

    rxVhf = vhfLna(config->rxFrequency);
    if (rxVhf) {
        gpioDev_set(&c62_bk4819_gpio, GPIO_VHF_RX_LNA);
    } else {
        gpioDev_set(&c62_bk4819_gpio, GPIO_UHF_RX_LNA);
    }

    bk4819_set_freq(&c62_bk4819, config->rxFrequency + rxOffset);
    applyAm();

    if (flatMode(radioMode)) {
        applyM17Fields(false);
    } else {
        bk4819_SetFilterBandwidth(&c62_bk4819, config->bandwidth);
        if (config->rxToneEn)
            setTone(config->rxTone, false);
    }

#ifdef CONFIG_FM_SCRAMBLER
    applyScrambler(true);
#endif
    bk4819_rx_on(&c62_bk4819);
    if (amSet)
        amGainStart();
    radioStatus = RX;
}

void radio_enableTx()
{
    /* TETRA receives only; D-STAR and YSF in the transmit build */
    if (config->txDisable == 1 || radioMode == OPMODE_TETRA)
        return;
    /* AM receives only: the chip would send FM */
    if (radioMode == OPMODE_FM && config->am)
        return;
#ifndef CONFIG_DPMR_TX
    /* dPMR transmits only when built with it (C62_DPMR_TX) */
    if (radioMode == OPMODE_DPMR)
        return;
#endif
#ifndef CONFIG_DV_TX
    if (radioMode == OPMODE_DSTAR || radioMode == OPMODE_YSF)
        return;
#endif
#ifndef CONFIG_P25_TX
    /* P25 transmits only in the transmit test build (C62_P25_TX) */
    if (radioMode == OPMODE_P25)
        return;
#endif
#ifndef CONFIG_NXDN_TX
    /* NXDN transmits only in the transmit test build (C62_NXDN_TX) */
    if (radioMode == OPMODE_NXDN)
        return;
#endif
        /*
     * DMR transmits only in the transmit test build (C62_DMR_TX), whose mode
     * keys up only on the frequencies in C62_DMR_TX_BANDS (OpMode_DMR.cpp)
     */
#ifndef CONFIG_DMR_TX
    if (radioMode == OPMODE_DMR)
        return;
#endif

    gpioDev_clear(&c62_bk4819_gpio, GPIO_VHF_RX_LNA);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_UHF_RX_LNA);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_VHF_TX_PA);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_UHF_TX_PA);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_ALC_TX_LED);

    //Before enable TX path delay to allow hardware to settle
    delayMs(5);

    /* Only in the rated bands: receive goes wider (core/tx_band.h) */
    if (!txBand_rated(config->txFrequency))
        return;

    /* The speaker amplifier off before the transmitter keys up */
    audio_c62TxMute(true);

    bk4819_set_freq(&c62_bk4819, config->txFrequency);

    if (flatMode(radioMode))
        applyM17Fields(true);
    else if (config->txToneEn)
        setTone(config->txTone, true);

    if (config->txFrequency < 174000000) {
        gpioDev_set(&c62_bk4819_gpio, GPIO_VHF_TX_PA);
    } else {
        gpioDev_set(&c62_bk4819_gpio, GPIO_UHF_TX_PA);
    }

    gpioDev_set(&c62_bk4819_gpio, GPIO_ALC_TX_LED);

    // Each band's amplifier has its own curve, 5 W at most
    set_tx_power(paCurve_permille(config->txFrequency < 174000000,
                                  config->txPower));

#ifdef CONFIG_FM_SCRAMBLER
    applyScrambler(true);
#endif
    bk4819_tx_on(&c62_bk4819);
    radioStatus = TX;
}

#ifdef CONFIG_DMR_TX_PULSED
void radio_txPa(bool on)
{
    /* Never keys a transmitter that was not keyed (a switch after the end) */
    if (radioStatus != TX)
        return;

    /*
     * The PA's enable pins on the BK4819's GPIOs (REG_33), as radio_enableTx()
     * sets them: the synthesizer and the BK4819's own TX stage stay up.
     * The pin is read and written back (two bus transactions)
     */
    uint8_t pin = config->txFrequency < 174000000 ? GPIO_VHF_TX_PA
                                                  : GPIO_UHF_TX_PA;
    if (on)
        gpioDev_set(&c62_bk4819_gpio, pin);
    else
        gpioDev_clear(&c62_bk4819_gpio, pin);
}

#ifdef CONFIG_DMR_TX_RAMP
/* REG_36 as bk4819 init sets it, the bias in bits 15:8 */
#define PA_REG36_LOW 0xbf

void radio_txPaBias(uint8_t level)
{
    if (radioStatus != TX)
        return;
    BK4819_writeReg(&c62_bk4819, BK4819_REG_36,
                    (uint16_t)((level << 8) | PA_REG36_LOW));
}
#endif
#endif

void radio_disableRtx()
{
    amGainStop();
#ifdef CONFIG_DMR_TX_RAMP
    /* The bias a ramp left low back to full, for any other transmit */
    BK4819_writeReg(&c62_bk4819, BK4819_REG_36,
                    (uint16_t)((RADIO_PA_BIAS_FULL << 8) | PA_REG36_LOW));
#endif
    bk4819_disable_ctdcss(&c62_bk4819);

    gpioDev_clear(&c62_bk4819_gpio, GPIO_VHF_RX_LNA);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_UHF_RX_LNA);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_VHF_TX_PA);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_UHF_TX_PA);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_ALC_TX_LED);

    bk4819_rtx_off(&c62_bk4819);
    /* YSF's and P25's transmit deviation are for their transmissions only */
    if (radioStatus == TX && flatMode(radioMode)
        && txDeviation(radioMode) != C62_FLAT_REG40)
        setTxDeviation(C62_FLAT_REG40);
    /* After a transmission: the speaker back once the PA is off */
    if (radioStatus == TX)
        audio_c62TxMute(false);
    radioStatus = OFF;
}

void radio_updateConfiguration()
{
    /* AM switched on or off while the audio is on */
    if (afOn && !flatMode(radioMode) && config->am != afAm) {
        afAm = config->am;
        bk4819_set_modulation(&c62_bk4819, !afAm);
    }

    /*
     * TETRA receive: the frequency is the only setting that matters (fixed
     * flat audio path, no tones), and call following retunes it within a
     * timeslot (14.17 ms). On the same LNA, set the synthesizer alone,
     * without the LNA switching and settling delay of radio_enableRx().
     */
    if (radioStatus == RX && radioMode == OPMODE_TETRA
        && vhfLna(config->rxFrequency) == rxVhf) {
        bk4819_set_freq(&c62_bk4819, config->rxFrequency + rxOffset);
        return;
    }

    /*
     * Update VCO frequency and tuning parameters if current operating status
     * is different from OFF.
     * This is done by calling again the corresponding functions, which is safe
     * to do and avoids code duplication.
     */
    if (radioStatus == RX)
        radio_enableRx();
    if (radioStatus == TX)
        radio_enableTx();
}

rssi_t radio_getRssi()
{
#ifdef C62_REG43_SWEEP
    /* Called by the rtx thread in RX, so it can own the BK4819 here */
    if (flatMode(radioMode) && radioStatus == RX) {
        int64_t now = k_uptime_get();
        bool recording = true;
#ifdef C62_BASEBAND_DUMP
        recording = baseband_dump_recording();
#endif
        if (reg43SweepStarted && recording)
            reg43SweepElapsed += now - reg43SweepLast;
        reg43SweepLast = now;
        if (!reg43SweepStarted || reg43SweepElapsed >= C62_REG43_SWEEP_MS) {
            if (reg43SweepStarted)
                reg43SweepIndex = (reg43SweepIndex + 1)
                                % ARRAY_SIZE(reg43Sweep);
            reg43SweepStarted = true;
            reg43SweepElapsed = 0;
            c62_rx_reg43 = reg43Sweep[reg43SweepIndex];
            BK4819_writeReg(&c62_bk4819, BK4819_REG_43, c62_rx_reg43);
        }
    }
#endif
    rssi_t rssi = bk4819_get_rssi(&c62_bk4819);
    if (amGainOn && radioStatus == RX) {
        uint8_t was = amAgc.at;
        rssi = amAgc_step(&amAgc, rssi, getTick());
        if (amAgc.at != was)
            bk4819_setRxGain(&c62_bk4819, amAgcGains[amAgc.at].reg);
    }
    return rssi;
}

#if defined(CONFIG_FAST_COPY) || defined(CONFIG_SCAN_LOOK)
#ifdef __ZEPHYR__
/* As the digital receivers' (DMR_RX_PRIORITY) */
#define SWEEP_PRIORITY (K_LOWEST_APPLICATION_THREAD_PRIO - 2)
#endif

void radio_sweepPriority(bool raise)
{
#ifdef __ZEPHYR__
    static bool raised;
    static int before;

    if (raise == raised)
        return;
    raised = raise;
    if (raise) {
        before = k_thread_priority_get(k_current_get());
        if (before > SWEEP_PRIORITY)
            k_thread_priority_set(k_current_get(), SWEEP_PRIORITY);
    } else {
        k_thread_priority_set(k_current_get(), before);
    }
#else
    (void)raise;
#endif
}

/* REG_39 as a sweep last wrote it, -1 not known (bk4819_sweepFreq()) */
static int32_t sweepHigh = -1;
#endif

#ifdef CONFIG_FAST_COPY
/*
 * Fast copy, with the BK4819's frequency scanner (REG_32, result in REG_0D
 * and REG_0E, in 10 Hz units) and its CTCSS/DCS scanner (REG_68 to 6A), as
 * the Quansheng UV-K5 uses them.
 */
#define FREQ_SCAN_ON ((290u << 1) | 1u) /* Scan time 0.2 s */
#define FREQ_SCAN_OFF (290u << 1)

/* The sweep's channel filter (1 wide, 0 narrow), -1 until it reads */
static int8_t sweepWidth = -1;
static uint32_t sweepTuned; /* Where the sweep has the receiver, Hz */
static bool sweepVhf; /* The LNA the sweep reads with */

/*
 * REG_51 as it was before a tone was looked for (which clears it): its low
 * bits are the CTCSS transmit gain, which bk4819_enable_tx_ctcss() leaves as
 * it finds it, so left at 0 the tone sent afterwards would be missing.
 */
static uint16_t toneReg51;
static bool toneReg51Kept;

static void clearToneReg()
{
    if (!toneReg51Kept) {
        toneReg51 = BK4819_readReg(&c62_bk4819, BK4819_REG_51);
        toneReg51Kept = true;
    }
    BK4819_writeReg(&c62_bk4819, BK4819_REG_51, 0);
}

void radio_fastCopyStart()
{
    /*
     * Front end on, both bands: with it off (as on the UV-K5), the C62 did
     * not hear a UV-K5 on high power right next to it. Readings of noise
     * jump around and never agree three times in a row (fast_copy.c)
     */
    gpioDev_set(&c62_bk4819_gpio, GPIO_VHF_RX_LNA);
    gpioDev_set(&c62_bk4819_gpio, GPIO_UHF_RX_LNA);
    /*
     * Coming from a digital mode the receiver is off (the mode change shut
     * it down): the counter then reads noise and the RSSI sits at its floor.
     * From FM it is already on.
     */
    if (radioStatus != RX) {
        /* The whole receive path, as for receiving: one LNA, the filter */
        radio_enableRx();
        gpioDev_set(&c62_bk4819_gpio, GPIO_VHF_RX_LNA);
        gpioDev_set(&c62_bk4819_gpio, GPIO_UHF_RX_LNA);
    }
    amGainStop();
    sweepWidth = -1;
    sweepTuned = 0;
    BK4819_SetAF(&c62_bk4819, 0);
    BK4819_writeReg(&c62_bk4819, BK4819_REG_32, FREQ_SCAN_OFF);
    BK4819_writeReg(&c62_bk4819, BK4819_REG_32, FREQ_SCAN_ON);
}

#ifdef CONFIG_TETRA_LOG
#include "protocols/TETRA/TetraLog.h"
#define FCLOG(...) tetraLog_printf(getTick(), __VA_ARGS__)
#else
#define FCLOG(...) \
    do {           \
    } while (0)
#endif

bool radio_fastCopyFreq(uint32_t *hz)
{
    static long long lastNote;
    static uint32_t polls;
    uint16_t high = BK4819_readReg(&c62_bk4819, BK4819_REG_0D);
    if (high & 0x8000) {
        /* Still scanning: say so once a second, with the signal strength,
         * to tell a scan that never ends from one that finds nothing */
        long long now = getTick();
        polls++;
        if (now - lastNote >= 1000) {
            lastNote = now;
            FCLOG("fastcopy: scanning, rssi %d, %u polls",
                  (int)bk4819_get_rssi(&c62_bk4819), (unsigned)polls);
        }
        return false;
    }

    uint16_t low = BK4819_readReg(&c62_bk4819, BK4819_REG_0E);
    *hz = ((((uint32_t)high & 0x7ff) << 16) | low) * 10;
    FCLOG("fastcopy: reading %u Hz, rssi %d, after %u polls", (unsigned)*hz,
          (int)bk4819_get_rssi(&c62_bk4819), (unsigned)polls);
    polls = 0;
    BK4819_writeReg(&c62_bk4819, BK4819_REG_32, FREQ_SCAN_OFF);
    return true;
}

void radio_fastCopyTone(uint32_t hz)
{
    BK4819_writeReg(&c62_bk4819, BK4819_REG_32, FREQ_SCAN_OFF);
    bk4819_set_freq(&c62_bk4819, hz);
    /* CTCSS/DCS generator off, detectors on: they report what they hear */
    clearToneReg();
    bk4819_rx_on(&c62_bk4819);
}

void radio_toneScanStart(uint32_t hz)
{
    if (radioStatus != RX)
        radio_enableRx();
    BK4819_SetAF(&c62_bk4819, 0);
    BK4819_writeReg(&c62_bk4819, BK4819_REG_32, FREQ_SCAN_OFF);
    bool vhf = vhfLna(hz);
    gpioDev_clear(&c62_bk4819_gpio, vhf ? GPIO_UHF_RX_LNA : GPIO_VHF_RX_LNA);
    gpioDev_set(&c62_bk4819_gpio, vhf ? GPIO_VHF_RX_LNA : GPIO_UHF_RX_LNA);
    radio_toneScanArm(hz);
}

void radio_toneScanArm(uint32_t hz)
{
#ifdef CONFIG_FM_SCRAMBLER
    /* The tone as it is sent; radio_enableRx() turns it on again */
    if (scrSet != 0) {
        bk4819_set_scrambler(&c62_bk4819, 0);
        scrSet = 0;
    }
#endif
    /* As the UV-K5's scanner: the receiver off between two readings, so the
     * next one is a new measurement */
    BK4819_writeReg(&c62_bk4819, BK4819_REG_30, 0);
    clearToneReg();
    bk4819_set_freq(&c62_bk4819, hz + rxOffset); /* Receiving again */
}

bool radio_toneScanRead(uint16_t *ctcss, bool *dcs, uint32_t *codeword)
{
    uint16_t high = BK4819_readReg(&c62_bk4819, BK4819_REG_69);
    uint16_t ctc = BK4819_readReg(&c62_bk4819, BK4819_REG_68);

    *ctcss = 0;
    *codeword = 0;
    *dcs = (high & 0x8000) == 0;
    if (*dcs) {
        uint16_t low = BK4819_readReg(&c62_bk4819, BK4819_REG_6A);
        *codeword = (((uint32_t)high & 0xfff) << 12) | (low & 0xfff);
    }
    /* Units of 0.04843 Hz, as REG_07 of bk4819_enable_rx_ctcss() */
    if ((ctc & 0x8000) == 0)
        *ctcss = (uint16_t)(((uint32_t)(ctc & 0x1fff) * 4843 + 5000) / 10000);
    return *dcs || *ctcss != 0;
}

bool radio_fastCopyToneResult(uint16_t *tone)
{
    uint16_t high = BK4819_readReg(&c62_bk4819, BK4819_REG_69);
    if ((high & 0x8000) == 0) {
        uint16_t low = BK4819_readReg(&c62_bk4819, BK4819_REG_6A);
        uint32_t cw = (((uint32_t)high & 0xfff) << 12) | (low & 0xfff);
        bool inv = false;
        int code = dcsDecode(cw, &inv);
        if (code < 0)
            return false;
        *tone = (uint16_t)(RTX_TONE_DCS | (inv ? RTX_TONE_DCS_INV : 0) | code);
        return true;
    }

    uint16_t ctc = BK4819_readReg(&c62_bk4819, BK4819_REG_68);
    if ((ctc & 0x8000) == 0) {
        /* Tenths of Hz */
        *tone = (uint16_t)(((uint32_t)(ctc & 0x1fff) * 4843) / 10000);
        return true;
    }
    return false;
}

/* Settling time after a retune before the signal strength is read, us */
#define FAST_COPY_SETTLE_US 1500

rssi_t radio_fastCopySweepRssi(uint32_t hz, bool wide)
{
    bool vhf = vhfLna(hz);
    if (sweepWidth < 0) {
        sweepHigh = -1;
        /*
         * First read since radio_fastCopyStart(): the counter off, and only
         * the LNA of the band read, as receiving and the spectrum view do.
         * The counter has both on; tuned with both, the C62 read noise
         * (-102 dBm at most) with a radio keyed next to it.
         */
        BK4819_writeReg(&c62_bk4819, BK4819_REG_32, FREQ_SCAN_OFF);
        gpioDev_clear(&c62_bk4819_gpio, vhf ? GPIO_UHF_RX_LNA : GPIO_VHF_RX_LNA);
        gpioDev_set(&c62_bk4819_gpio, vhf ? GPIO_VHF_RX_LNA : GPIO_UHF_RX_LNA);
        sweepVhf = vhf;
        sweepTuned = 0;
        delayMs(2);
    } else if (vhf != sweepVhf) {
        gpioDev_clear(&c62_bk4819_gpio, vhf ? GPIO_UHF_RX_LNA : GPIO_VHF_RX_LNA);
        gpioDev_set(&c62_bk4819_gpio, vhf ? GPIO_VHF_RX_LNA : GPIO_UHF_RX_LNA);
        sweepVhf = vhf;
    }
    if (sweepWidth != (int8_t)wide) {
        bk4819_SetFilterBandwidth(&c62_bk4819, wide ? BW_25 : BW_12_5);
        sweepWidth = (int8_t)wide;
        sweepTuned = 0;
    }
    /* Already there: read again without retuning, which would start the
     * strength measurement over */
    if (hz != sweepTuned) {
        bk4819_sweepFreq(&c62_bk4819, hz + rxOffset, &sweepHigh);
        delayUs(FAST_COPY_SETTLE_US);
        sweepTuned = hz;
    } else {
        delayUs(500);
    }
    return bk4819_get_rssi(&c62_bk4819);
}

void radio_fastCopySettle(uint32_t hz, rssi_t out[FAST_COPY_SETTLE_N])
{
    for (unsigned k = 0; k < FAST_COPY_SETTLE_N; k++) {
        out[k] = -200;
        for (unsigned n = 0; n < 8; n++) {
            /* From a frequency without it, each time */
            bk4819_sweepFreq(&c62_bk4819, hz + 1000000u, &sweepHigh);
            delayUs(1500);
            bk4819_sweepFreq(&c62_bk4819, hz + rxOffset, &sweepHigh);
            delayUs(300 * (k + 1));
            rssi_t r = bk4819_get_rssi(&c62_bk4819);
            if (r > out[k])
                out[k] = r;
        }
    }
    sweepTuned = 0;
}

void radio_fastCopyStop()
{
    BK4819_writeReg(&c62_bk4819, BK4819_REG_32, FREQ_SCAN_OFF);
    if (toneReg51Kept) {
        BK4819_writeReg(&c62_bk4819, BK4819_REG_51, toneReg51);
        toneReg51Kept = false;
    }
}
#endif

#ifdef CONFIG_BCAST_FM
/* Band 0 of the BK1080: 87.5 to 108 MHz */
#define BCAST_BAND 0

void radio_bcastPower(uint32_t hz)
{
    BK1080_Init(&c62_bk1080, hz, BCAST_BAND);
}

void radio_bcastTune(uint32_t hz)
{
    BK1080_SetFrequency(&c62_bk1080, hz, BCAST_BAND);
}

void radio_bcastMute(bool mute)
{
    BK1080_Mute(&c62_bk1080, mute);
}

void radio_bcastSignal(uint8_t *rssi, uint8_t *snr, bool *railed)
{
    uint16_t r10 = BK1080_ReadRegister(&c62_bk1080, BK1080_REG_10);
    uint16_t r07 = BK1080_ReadRegister(&c62_bk1080, BK1080_REG_07);
    *rssi = (uint8_t)BK1080_REG_10_GET_RSSI(r10);
    *snr = (uint8_t)BK1080_REG_07_GET_SNR(r07);
    *railed = (r10 & BK1080_REG_10_MASK_AFCRL) != 0;
}
#endif

#ifdef CONFIG_SPECTRUM
/*
 * Spectrum view: retune and read REG_67, as the UV-K5's spectrum mod does.
 * The RSSI needs a moment on the new frequency once the synthesizer has
 * locked.
 */
#define SPECTRUM_SETTLE_US 1500

static bool spectrumVhf; /* LNA in use for the spectrum */

void radio_spectrumStart()
{
    amGainStop();
    BK4819_SetAF(&c62_bk4819, 0);
    bk4819_disable_ctdcss(&c62_bk4819);
    bk4819_SetFilterBandwidth(&c62_bk4819, BW_12_5);
    spectrumVhf = rxVhf;
}

rssi_t radio_spectrumRssi(uint32_t hz)
{
    bool vhf = vhfLna(hz);
    if (vhf != spectrumVhf) {
        gpioDev_clear(&c62_bk4819_gpio,
                      vhf ? GPIO_UHF_RX_LNA : GPIO_VHF_RX_LNA);
        gpioDev_set(&c62_bk4819_gpio, vhf ? GPIO_VHF_RX_LNA : GPIO_UHF_RX_LNA);
        spectrumVhf = vhf;
    }
    bk4819_set_freq(&c62_bk4819, hz + rxOffset);
    delayUs(SPECTRUM_SETTLE_US);
    return bk4819_get_rssi(&c62_bk4819);
}

void radio_spectrumStop()
{
    gpioDev_clear(&c62_bk4819_gpio, GPIO_VHF_RX_LNA);
    gpioDev_clear(&c62_bk4819_gpio, GPIO_UHF_RX_LNA);
}
#endif

#ifdef CONFIG_SCAN_LOOK
static bool lookVhf;      /* LNA in use for the look */
static int32_t lookReg43; /* Channel filter set, -1 not set */
static uint16_t lookFm43; /* REG_43 as reception has it */

/* REG_43 of the sweep's coarse look: the widest filter there is, +-9 kHz (see
 * C62_WIDE_RX above). The digital modes receive with it, TETRA's 25 kHz
 * carriers included, so on the C62 it is known to let that much through */
#define LOOK_REG43_COARSE 0x7e28

void radio_scanLookStart()
{
    if (radioStatus != RX)
        radio_enableRx();
    amGainStop();
    lookVhf = rxVhf;
    lookReg43 = -1;
    lookFm43 = BK4819_readReg(&c62_bk4819, BK4819_REG_43);
    sweepHigh = -1;
}

static void lookTune(uint32_t hz, uint16_t reg43)
{
    bool vhf = vhfLna(hz);
    if (vhf != lookVhf) {
        gpioDev_clear(&c62_bk4819_gpio,
                      vhf ? GPIO_UHF_RX_LNA : GPIO_VHF_RX_LNA);
        gpioDev_set(&c62_bk4819_gpio, vhf ? GPIO_VHF_RX_LNA : GPIO_UHF_RX_LNA);
        lookVhf = vhf;
        delayMs(2);
    }
    if (lookReg43 != reg43) {
        BK4819_writeReg(&c62_bk4819, BK4819_REG_43, reg43);
        lookReg43 = reg43;
    }
    bk4819_sweepFreq(&c62_bk4819, hz + rxOffset, &sweepHigh);
}

void radio_scanLookTune(uint32_t hz, bool wide)
{
    /* As bk4819_SetFilterBandwidth() */
    lookTune(hz, (uint16_t)((lookFm43 & ~0x30) | (wide ? 0x20 : 0)));
}

void radio_scanSweepTune(uint32_t hz, bool coarse)
{
    lookTune(hz, coarse ? LOOK_REG43_COARSE : (uint16_t)(lookFm43 & ~0x30));
}

void radio_scanLookDrop()
{
    /* radio_enableRx() sets the width only */
    BK4819_writeReg(&c62_bk4819, BK4819_REG_43, lookFm43);
}

void radio_scanLookStop()
{
    radio_scanLookDrop();
    if (radioStatus == RX)
        radio_enableRx();
}
#endif

void radio_setTxTone(uint16_t hz)
{
    if (radioStatus != TX)
        return;

    if (hz == 0) {
        BK4819_writeReg(&c62_bk4819, BK4819_REG_70, 0);
#ifdef CONFIG_FM_SCRAMBLER
        /* The tone had REG_71: the scrambler's frequency back */
        applyScrambler(true);
#endif
        return;
    }

    /* The tone generator, added to the modulation: REG_71 is the frequency
     * (bk4819_toneWord()), REG_70 its level */
    BK4819_writeReg(&c62_bk4819, BK4819_REG_71,
                    bk4819_toneWord(hz));
    BK4819_writeReg(&c62_bk4819, BK4819_REG_70,
                    BK4819_REG_70_MASK_ENABLE_TONE1
                        | (17u << BK4819_REG_70_SHIFT_TONE1_TUNING_GAIN));
}

#ifdef CONFIG_DTMF
void radio_setTxDtmf(uint16_t low, uint16_t high)
{
    if (radioStatus != TX)
        return;

    /* The microphone off by its ADC (REG_30 bit 2): REG_50's AF TX mute
     * silences the tone generators too (Ultra62's finding) */
    uint16_t power = BK4819_readReg(&c62_bk4819, BK4819_REG_30);

    if (low == 0) {
        BK4819_writeReg(&c62_bk4819, BK4819_REG_70, 0);
        BK4819_writeReg(&c62_bk4819, BK4819_REG_30,
                        power | BK4819_REG30_MIC_ADC_ENABLE);
#ifdef CONFIG_FM_SCRAMBLER
        applyScrambler(true);
#endif
        return;
    }

    BK4819_writeReg(&c62_bk4819, BK4819_REG_30,
                    power & ~BK4819_REG30_MIC_ADC_ENABLE);
    BK4819_writeReg(&c62_bk4819, BK4819_REG_50, 0x3B20);
    BK4819_writeReg(&c62_bk4819, BK4819_REG_71,
                    bk4819_toneWord(low));
    uint16_t tones = BK4819_REG_70_MASK_ENABLE_TONE1
                   | (83u << BK4819_REG_70_SHIFT_TONE1_TUNING_GAIN);
    if (high != 0) {
        BK4819_writeReg(&c62_bk4819, BK4819_REG_72, bk4819_toneWord(high));
        tones |= BK4819_REG_70_MASK_ENABLE_TONE2
               | (83u << BK4819_REG_70_SHIFT_TONE2_TUNING_GAIN);
    }
    BK4819_writeReg(&c62_bk4819, BK4819_REG_70, tones);
}
#endif

enum opstatus radio_getStatus()
{
    return radioStatus;
}

extern "C" void c62_setRxOffset(int32_t hz)
{
    rxOffset = hz;
    if (radioStatus == RX && config != NULL)
        bk4819_set_freq(&c62_bk4819, config->rxFrequency + hz);
}

extern "C" int32_t c62_getRxOffset(void)
{
    return rxOffset;
}

extern "C" void c62_setTetraRxGain(uint8_t gain2)
{
    tetraRxGain2 = gain2 > 0x3f ? 0x3f : gain2;
    if (radioStatus == RX && radioMode == OPMODE_TETRA)
        applyTetraRxGain();
}

extern "C" uint8_t c62_getTetraRxGain(void)
{
    return tetraRxGain2;
}

#ifdef CONFIG_TETRA_AFC
void radio_setRxOffset(int32_t hz)
{
    c62_setRxOffset(hz);
}
#endif
