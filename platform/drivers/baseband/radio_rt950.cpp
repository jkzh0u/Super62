/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Radio of the Radtel RT-950 Pro: two BK4829s, one for 64 to 300 MHz and one
 * for the bands above and below, each with its own receive path.
 *
 * Transmitting, FM only, follows what Radtel's firmware V0.30 does with the
 * same pins and registers. The order matters: the amplifier is only driven
 * once the chip has been seen to transmit on the right frequency, into the
 * right path, with the receiver's path off. See "Transmit" below.
 *
 * The register values that differ from the BK4819's are those that Radtel's
 * firmware writes.
 */

#include <errno.h>
#include "interfaces/audio.h"
#include <string.h>
#include "hwconfig.h"
#include "interfaces/radio.h"
#include "interfaces/delays.h"
#include "drivers/baseband/BK4819.h"
#include "drivers/baseband/SI4732.h"
#include "tx_cal_rt950.h"
#include "rt950_flash.h"
#ifdef CONFIG_SSTV_TX
#include "core/sstv_tx.h"
#endif
#include "interfaces/platform.h"
#include "core/state.h"
#include "peripherals/spi.h"
#include "at32f403a.h"
#include "core/cps.h"
#include "core/utils.h"
#include "radioUtils.h"

/* ---- The bus: clock on PE10, one data line on PE11 ---- */

#define BUS GPIO_PORT(4)
#define SCK (1u << 10)
#define SDA (1u << 11)
#define SDA_PIN 11

/*
 * Half a clock period, in microseconds. The chips answer slowly on this board:
 * a read's bit reaches the pin about 2.25 us after the clock edge, measured on
 * three radios by the Ferrite project, and a write needs about 1 us. Radtel's
 * firmware uses 5 us for both.
 */
#define BUS_WRITE_US 3
#define BUS_READ_US 3

/* Which clock edge a read's first bit follows: found at start-up. Unless the
 * chips say otherwise, as a build that received on a radio read it */
static bool readAfterFall = true;

/** One bit of the line, after half a period with the clock low */
static inline uint32_t busSample(void)
{
    BUS->scr = SCK << 16;
    delayUs(BUS_READ_US);
    return (BUS->idt & SDA) ? 1 : 0;
}

/*
 * Bytes out leave the clock high, so that a read that follows can take its
 * first bit before the next falling edge: the chip holds it either there or
 * one edge later, and readAfterFall says which. A read is always the whole of
 * a register, straight after its address.
 */
static int busTransfer(const struct spiDevice *dev, const void *txBuf,
                       void *rxBuf, const size_t size)
{
    (void)dev;
    const uint8_t *tx = static_cast<const uint8_t *>(txBuf);
    uint8_t *rx = static_cast<uint8_t *>(rxBuf);

    if (tx != nullptr) {
        gpioDev_setMode(&GpioE, SDA_PIN, OUTPUT);
        for (size_t i = 0; i < size; i++) {
            for (int bit = 7; bit >= 0; bit--) {
                BUS->scr = SCK << 16;
                BUS->scr = (tx[i] >> bit & 1) ? SDA : SDA << 16;
                delayUs(BUS_WRITE_US);
                BUS->scr = SCK;
                delayUs(BUS_WRITE_US);
            }
        }
        return 0;
    }

    gpioDev_setMode(&GpioE, SDA_PIN, INPUT_PULL_UP);
    delayUs(BUS_READ_US);
    uint32_t bits = (BUS->idt & SDA) ? 1 : 0;
    for (size_t k = 1; k <= size * 8; k++) {
        if (k == 1)
            delayUs(BUS_READ_US);
        bits = bits << 1 | busSample();
        if (k < size * 8) {
            BUS->scr = SCK;
            delayUs(BUS_READ_US);
        }
    }
    if (!readAfterFall)
        bits >>= 1;
    for (size_t i = 0; i < size && rx != nullptr; i++)
        rx[i] = (uint8_t)(bits >> (8 * (size - 1 - i)));
    return 0;
}

static pthread_mutex_t busMutex;
static const struct spiDevice bus = { busTransfer, nullptr, &busMutex };

const struct BK4819 rt950_vhf = { &bus, { &GpioE, 8 } };
const struct BK4819 rt950_uhf = { &bus, { &GpioE, 15 } };

/* ---- Receive paths ---- */

static const struct gpioPin pathVhf = { &GpioB, 0 };
static const struct gpioPin pathUhf = { &GpioE, 12 };
static const struct gpioPin pathHf = { &GpioE, 13 };
static const struct gpioPin relayHf = { &GpioC, 4 };

static const struct BK4819 *chipFor(uint32_t hz)
{
    return (hz >= 64000000 && hz < 300000000) ? &rt950_vhf : &rt950_uhf;
}

static void pathsOff()
{
    gpioPin_clear(&pathVhf);
    gpioPin_clear(&pathUhf);
    gpioPin_clear(&pathHf);
}

static void setPath(uint32_t hz)
{
    pathsOff();
    if (hz < 64000000) {
        gpioPin_set(&relayHf);
        gpioPin_set(&pathHf);
    } else {
        gpioPin_clear(&relayHf);
        gpioPin_set((hz < 300000000) ? &pathVhf : &pathUhf);
    }
}

/* ---- The chips ---- */

#define REG(n) static_cast<bk4819_reg_t>(n)

static const struct {
    uint8_t reg;
    uint16_t value;
} startValues[] = {
    /* Supplies on; AGC table */
    { 0x37, 0x9d1f }, { 0x13, 0x03df }, { 0x12, 0x03db }, { 0x11, 0x033a },
    { 0x10, 0x0318 }, { 0x14, 0x0210 }, { 0x49, 0x2ab2 }, { 0x7b, 0x73dc },
    /* Synthesizer and crystal */
    { 0x1c, 0x07c0 }, { 0x1d, 0xe555 }, { 0x1e, 0x4c58 }, { 0x1f, 0x865a },
    { 0x3e, 0x94c6 }, { 0x25, 0xc1ba }, { 0x3a, 0x9a7c }, { 0x19, 0x1041 },
    /* Audio: expander, compressor, filters */
    { 0x28, 0x0b40 }, { 0x29, 0xaa00 }, { 0x2c, 0x0022 }, { 0x2f, 0x9890 },
    { 0x53, 0x2028 }, { 0x7e, 0x303e }, { 0x46, 0x6050 }, { 0x4a, 0x5430 },
    { 0x4d, 0xa004 }, { 0x4e, 0x3815 }, { 0x4f, 0x3f3b }, { 0x77, 0xccef },
    { 0x7d, 0xe912 }, { 0x74, 0xdf22 }, { 0x44, 0x91c1 }, { 0x45, 0x3040 },
    { 0x75, 0xe61c }, { 0x54, 0x91c1 }, { 0x55, 0x3040 },
    /* Level of received audio */
    { 0x48, 0xb2bf },
    /* Audio output off, the rest of the register as it always is */
    { 0x47, 0x6042 },
};

#define POWER_OFF 0x0000
#define POWER_AF 0x0200
#define POWER_RX 0xbff1

#define FREQ_SCAN_OFF 0x8244
#define FREQ_SCAN_ON 0x8245

static const rtxStatus_t *config;
static enum opmode opmode;
static enum opstatus radioStatus;
static const struct BK4819 *chip = &rt950_vhf; /* The one receiving */

#ifdef CONFIG_BCAST_FM
static void bcastAntenna(bool sending);
#endif

static void chipInit(const struct BK4819 *dev)
{
    gpioPin_set(&dev->scn);
    gpioPin_setMode(&dev->scn, OUTPUT);
    BK4819_writeReg(dev, REG(0x00), 0x8000);
    BK4819_writeReg(dev, REG(0x00), 0x0000);
    for (const auto &v : startValues)
        BK4819_writeReg(dev, REG(v.reg), v.value);
    BK4819_writeReg(dev, REG(0x30), POWER_OFF);
}

static int16_t trim; /* The factory's correction of the crystal */

static void tune(const struct BK4819 *dev, uint32_t hz)
{
    uint32_t steps = txCal_steps(hz, trim);
    BK4819_writeReg(dev, REG(0x38), (uint16_t)steps);
    BK4819_writeReg(dev, REG(0x39), (uint16_t)(steps >> 16));
    BK4819_writeReg(dev, REG(0x37), 0x9f1f);
    /* Bit 15 going up calibrates the synthesizer */
    BK4819_writeReg(dev, REG(0x30), POWER_AF);
    delayUs(50);
    BK4819_writeReg(dev, REG(0x30), POWER_RX);
}

static void setDemodulator(const struct BK4819 *dev, bool am)
{
    uint16_t value = BK4819_readReg(dev, 0x31);
    BK4819_writeReg(dev, REG(0x31), (value & ~3u) | (am ? 1 : 0));
    BK4819_writeReg(dev, REG(0x42), am ? 0x6f5c : 0x6b5a);
    BK4819_writeReg(dev, REG(0x2a), am ? 0x7434 : 0x7400);
    BK4819_writeReg(dev, REG(0x2b), am ? 0x0500 : 0x0000);
}

static uint8_t scrambler; /* Its code, 0 off */

/** The voice scrambler as it is set; setDemodulator() leaves it off */
static void scramble(const struct BK4819 *dev)
{
    bk4819_set_scrambler(dev, scrambler);
}

/*
 * REG_7E bits 2:0: the filter that takes the DC out of the chip's IF, 6 as
 * stock and 0 off by the chip's documents. It may be what bends TETRA, which
 * has signal at the very centre; only TETRA's tries change it.
 */
#define IF_DC_USUAL 6
static uint8_t ifDc = IF_DC_USUAL;

#ifdef CONFIG_FOX_HUNT
/*
 * Less gain, for a transmitter close by: the AGC held at the table entry of
 * REG_13 (REG_7E bit 15), which gets a lower gain. How many dB that is isn't
 * known. Step 0 is startValues' again.
 */
static void setGain(const struct BK4819 *dev, uint8_t step)
{
    /* REG_13: LNA short, LNA, mixer and amplifier */
    static const uint16_t gains[] = { 0x03df, 0x035f, 0x0004 };
    static bool held;
    if (step == 0 && !held)
        return;
    held = step != 0;
    /* The other chip too: it may have been the one */
    static const struct BK4819 *const chips[] = { &rt950_vhf, &rt950_uhf };
    for (const struct BK4819 *chip : chips) {
        const uint8_t of = (chip == dev) ? step : 0;
        BK4819_writeReg(chip, REG(0x13), gains[of]);
        BK4819_writeReg(chip, REG(0x7e), (of ? 0xb038 : 0x3038) | ifDc);
    }
}
#endif

static void setBandwidth(const struct BK4819 *dev, bool wide)
{
    BK4819_writeReg(dev, REG(0x43), wide ? 0x3028 : 0x4008);
}

/* ---- The second receiver: the chip the first does not need ---- */

static struct {
    const struct BK4819 *chip; /* NULL: off */
    uint32_t hz;
    uint16_t tone; /* 0: none. Else as in rtxStatus_t, plus 1 */
    bool am, wide, audio;
    long long since;
} second;

static void secondOff()
{
    if (second.chip == nullptr)
        return;
    BK4819_SetAF(second.chip, 0);
    bk4819_disable_ctdcss(second.chip);
    BK4819_writeReg(second.chip, REG(0x30), POWER_OFF);
    gpioPin_clear(second.chip == &rt950_vhf ? &pathVhf : &pathUhf);
    second.chip = nullptr;
}

/** Make a frequency's chip the one receiving, on its path. Nothing else is
 * received until radio_enableRx() */
static void select(uint32_t hz)
{
    secondOff();
    const struct BK4819 *next = chipFor(hz);
    if (next != chip) {
        BK4819_SetAF(chip, 0);
        BK4819_writeReg(chip, REG(0x30), POWER_OFF);
        chip = next;
    }
    setPath(hz);
}

static void setRxTone(const struct BK4819 *chip, uint16_t tone)
{
#ifdef CONFIG_DCS
    if (tone & RTX_TONE_DCS) {
        /* As radio_C62.cpp: the code word's low then high 12 bits, and the
         * clock of 134.4 bit/s in REG_07 */
        uint32_t cw = dcsCodeWord(tone & 0x1ff, (tone & RTX_TONE_DCS_INV) != 0);
        BK4819_writeReg(chip, REG(0x51), BK4819_REG51_TX_CTCDSS_ENABLE);
        BK4819_writeReg(chip, REG(0x07), 2775);
        BK4819_writeReg(chip, REG(0x08), cw & 0xfff);
        BK4819_writeReg(chip, REG(0x08), 0x8000 | ((cw >> 12) & 0xfff));
        return;
    }
#endif
    bk4819_enable_rx_ctcss(chip, tone);
}

/** Both paths at once, and both chips: not with the relay at HF */
extern "C" bool radio_together(uint32_t a, uint32_t b)
{
    return a >= 64000000 && b >= 64000000 && chipFor(a) != chipFor(b);
}

/*
 * A digital mode wants the discriminator as it is: the noise gate (REG_28
 * bit 8) off, and the frequency correction (REG_73 bit 4) off, as other
 * firmware for these chips has it. Not tried on a radio; make TETRA_OLD_RX=1
 * leaves both as before.
 */
static void rawPath(const struct BK4819 *dev, bool raw)
{
#ifdef TETRA_OLD_RX
    raw = false;
#endif
    const uint16_t gate = BK4819_readReg(dev, 0x28);
    const uint16_t afc = BK4819_readReg(dev, 0x73);
    BK4819_writeReg(dev, REG(0x28), raw ? (gate & ~(1u << 8))
                                        : (gate | (1u << 8)));
    BK4819_writeReg(dev, REG(0x73), raw ? (afc | (1u << 4))
                                        : (afc & ~(1u << 4)));
}

#ifdef CONFIG_TETRA_RESTORE
#define GAIN2_USUAL 43
/* REG_48's second gain, that of the audio out */
static void setGain2(const struct BK4819 *dev, uint8_t gain);
#endif

/** After the first is on its frequency. What stays the same goes on without
 * a break */
static void secondStart()
{
    const auto &want = config->second;
    const uint16_t tone = want.rxToneEn ? want.rxTone + 1 : 0;
    const bool wide = want.bandwidth == BW_25;
    if (want.hz == 0 || !radio_together(want.hz, config->rxFrequency)) {
        secondOff();
        return;
    }
    if (second.chip != nullptr && second.hz == want.hz && second.am == want.am
        && second.wide == wide && second.tone == tone)
        return;
    secondOff();
    second = { chipFor(want.hz), want.hz, tone, want.am, wide, false,
               getTick() };
    setDemodulator(second.chip, want.am);
    /* The chip may have had a digital mode before */
    rawPath(second.chip, false);
#ifdef CONFIG_TETRA_RESTORE
    setGain2(second.chip, GAIN2_USUAL);
#endif
    if (!want.am)
        scramble(second.chip);
    setBandwidth(second.chip, wide);
    if (tone != 0)
        setRxTone(second.chip, want.rxTone);
    gpioPin_set(second.chip == &rt950_vhf ? &pathVhf : &pathUhf);
    tune(second.chip, want.hz);
}

bool radio_secondRssi(rssi_t *rssi)
{
    if (second.chip == nullptr)
        return false;
    /* Just tuned: not to be trusted yet */
    *rssi = (getTick() - second.since < 20) ? -127
                                            : bk4819_get_rssi(second.chip);
    return true;
}

static bool hearsTone(const struct BK4819 *dev, uint16_t tone)
{
#ifdef CONFIG_DCS
    /* Either polarity, as on the C62 */
    if (tone & RTX_TONE_DCS)
        return (BK4819_readReg(dev, 0x0c)
                & (BK4819_FLAG_CDCSS_PCR | BK4819_FLAG_CDCSS_PNR))
            != 0;
#endif
    return bk4819_get_ctcss(dev) != 0;
}

bool radio_secondTone()
{
    return second.chip != nullptr && second.tone != 0
        && hearsTone(second.chip, second.tone - 1);
}

void radio_secondAudio(bool on)
{
    if (second.chip == nullptr || second.audio == on)
        return;
    second.audio = on;
    BK4819_SetAF(second.chip, on ? 1 : 0);
}

/* ---- interfaces/radio.h ---- */

void radio_init(const rtxStatus_t *rtxState)
{
    config = rtxState;
    radioStatus = OFF;
}

void radio_terminate()
{
    radio_disableRtx();
    gpioPin_clear(&relayHf);
}

void radio_setOpmode(const enum opmode mode)
{
    opmode = mode; /* From the next radio_enableRx() */
}

bool radio_checkRxDigitalSquelch()
{
    return hearsTone(chip, config->rxToneEn ? config->rxTone : 0);
}

#ifdef CONFIG_TETRA_AFC
/* TETRA's correction of the carrier's offset (radio_setRxOffset()), Hz */
static int32_t rxOffset;
#endif

/** The correction for where the channel is tuned: in TETRA only, whatever
 * was left set */
#ifdef CONFIG_TETRA_RESTORE
static int32_t tetraShift(); /* The test screen's try, Hz */
#endif

static inline uint32_t correction()
{
#ifdef CONFIG_TETRA_RESTORE
    if (opmode == OPMODE_TETRA)
        return (uint32_t)(tetraShift()
#ifdef CONFIG_TETRA_AFC
                          + rxOffset
#endif
        );
#endif
#ifdef CONFIG_TETRA_AFC
    if (opmode == OPMODE_TETRA)
        return (uint32_t)rxOffset;
#endif
    return 0;
}

/* TETRA's 18 kHz of symbol rate needs the widest filter, and none of the
 * audio filters after the discriminator */
#define RAW_REG43 0x7e28
#define RAW_REG2B 0x0700
#define RAW_AF 9
/*
 * TETRA's. As Oliver, DL7OLG, sets them in his BK4829 TETRA receiver for this
 * radio: REG_43 0x5A20, REG_47 0x6C42 (AF mode 12). He undoes polarity, DC
 * offset and frequency response in software, as TetraRestore.h does.
 *
 * The way before, kept to go back to with make TETRA_OLD_RX=1: REG_43 0x7E28,
 * REG_47 0x6942 (AF mode 9, as the other digital modes), REG_2B 0x0700 as
 * now, and the same correction filters (TetraRestoreFilters.h: none was tuned
 * for one way or the other). It locked in simulation only.
 */
#ifdef TETRA_OLD_RX
#define TETRA_REG43 RAW_REG43
#define TETRA_AF RAW_AF
#else
#define TETRA_REG43 0x5a20
#define TETRA_AF 12
#endif

#ifdef CONFIG_TETRA_RESTORE
/*
 * What a real radio hands the demodulator is bent in a way no filter of ours
 * undoes, and why is not known. 3 on the test screen goes through these: the
 * receive filter (REG_43), the output (REG_47), the tuning and the IF's DC
 * filter (REG_7E). Two sets, made with make TETRA_SET=A or B:
 * A: the DC filter off or lighter. In a computer model, a notch at the
 *    centre of the IF bends TETRA about as much as the radio does.
 * B: REG_47 output 4, the mixer ahead of the chip's demodulators, tuned
 *    off so the channel sits at a low IF, to record and demodulate on a
 *    computer. n0p/ferrite (branch voice-priv) receives M17 on this radio
 *    that way, with REG_3D 0 and REG_43 0x3028 (facts only, not its code).
 *    The demodulator here can't lock on them.
 * C: what f4dvk/Sarsat_RT-950 (GPL-3.0-or-later) writes for the raw
 *    discriminator on this radio and we didn't: REG_3D (the IF) 0x2AAB,
 *    REG_43 0x7E2C, and in try 6 its flat REG_54 and REG_55. Its author
 *    decodes 9600 baud AIS that way.
 */
#define KEEP 0xffff /* REG_3D as the chip had it */
#define TETRA_TRIES 6
static const struct {
    uint16_t reg43;
    uint8_t af;
    int8_t kHz;
    uint8_t dc;
    uint16_t reg3d;
    bool flat;
} tetraTries[TETRA_TRIES] = {
#if defined(TETRA_SET_B)
    /* kHz below the channel is the low IF; flat here: REG_2B 0. Three
     * filters: another firmware's measurements of output 4 have REG_43
     * 0x3028 well down 7 kHz off the oscillator */
    { 0x3028, 4, -12, IF_DC_USUAL, 0x0000, false },
    { 0x3028, 4, -14, IF_DC_USUAL, 0x0000, false },
    { 0x5a20, 4, -12, IF_DC_USUAL, 0x0000, false },
    { 0x7e28, 4, -14, IF_DC_USUAL, 0x0000, false },
    { 0x7e28, 4, -12, IF_DC_USUAL, 0x0000, false },
    { 0x7e28, 4, -12, IF_DC_USUAL, 0x0000, true },
#elif defined(TETRA_SET_C)
    { 0x7e2c, RAW_AF, 0, IF_DC_USUAL, 0x2aab, false },
    { 0x7e2c, TETRA_AF, 0, IF_DC_USUAL, 0x2aab, false },
    { 0x7e2c, RAW_AF, 0, 0, 0x2aab, false },
    { 0x7e2c, RAW_AF, 0, IF_DC_USUAL, 0x0000, false },
    { TETRA_REG43, TETRA_AF, 0, IF_DC_USUAL, 0x2aab, false },
    { 0x7e2c, RAW_AF, 0, IF_DC_USUAL, 0x2aab, true },
#elif defined(TETRA_SET_D)
    /* REG_47 output 11, which Rosa's TETRA receiver cycles through with
     * the widest filter (facts only) and A to C never tried */
    { RAW_REG43, 11, 0, IF_DC_USUAL, KEEP, false },
    { TETRA_REG43, 11, 0, IF_DC_USUAL, KEEP, false },
    { 0x3028, 11, 0, IF_DC_USUAL, KEEP, false },
    { RAW_REG43, 11, 0, 0, KEEP, false },
    { RAW_REG43, 11, 0, IF_DC_USUAL, 0x2aab, false },
    { RAW_REG43, 11, 0, IF_DC_USUAL, KEEP, true },
#else
    { TETRA_REG43, TETRA_AF, 0, 0, KEEP, false },
    { TETRA_REG43, TETRA_AF, 0, 2, KEEP, false },
    { TETRA_REG43, TETRA_AF, 0, 4, KEEP, false },
    { 0x3028, TETRA_AF, 0, 0, KEEP, false },
    { RAW_REG43, TETRA_AF, 0, 0, KEEP, false },
    { TETRA_REG43, TETRA_AF, 0, IF_DC_USUAL, KEEP, false },
#endif
};

static volatile uint8_t tetraTryNow; /* Of tetraTries, the test screen's */

static uint8_t tetraOutput()
{
    return tetraTries[tetraTryNow].af;
}

static int32_t tetraShift()
{
    return tetraTries[tetraTryNow].kHz * 1000;
}

/* The try's IF and audio filters, and on leaving TETRA what was there */
static void tetraIf(const struct BK4819 *dev, bool on)
{
    static const uint8_t regs[3] = { 0x3d, 0x54, 0x55 };
    static uint16_t was[2][3];
    static bool saved[2];
    const int n = dev == &rt950_uhf;
    if (!saved[n]) {
        if (!on)
            return;
        for (int i = 0; i < 3; i++)
            was[n][i] = BK4819_readReg(dev, regs[i]);
        saved[n] = true;
    }
#ifdef TETRA_SET_B
    const bool flat = false; /* Its flat means REG_2B 0, written below */
#else
    const bool flat = on && tetraTries[tetraTryNow].flat;
#endif
    const uint16_t ifNow = tetraTries[tetraTryNow].reg3d;
    BK4819_writeReg(dev, REG(0x3d), on && ifNow != KEEP ? ifNow : was[n][0]);
    BK4819_writeReg(dev, REG(0x54), flat ? 0x9009 : was[n][1]);
    BK4819_writeReg(dev, REG(0x55), flat ? 0x3200 : was[n][2]);
}
#else
static uint8_t tetraOutput()
{
    return TETRA_AF;
}
#endif

#ifdef CONFIG_TETRA_RESTORE
/*
 * The level of received audio (REG_48). On a real radio, on the raw output
 * TETRA uses (AF 12 or 9), gain 1 (bits 11-10) and gain 2 (bits 9-4) made no
 * difference: the converter clipped a quarter of the time even 36 dB down.
 * The audio DAC's gain (bits 3-0, 15 the usual) does act: at 0 the clipping
 * went. So TETRA's ladder is of that gain, about 2 dB a count by the chip's
 * documents, not measured. It climbs it itself unless set on the test screen.
 */
#define TETRA_LEVELS 8
static const uint8_t tetraLevels[TETRA_LEVELS] = { 15, 13, 11, 9, 7, 5, 3, 1 };
static volatile uint8_t tetraStep;
static volatile bool tetraManual;
static volatile bool tetraChanged; /* The keys': for the radio's thread */

static void setGain(const struct BK4819 *dev, uint8_t gain2, uint8_t dac)
{
    const uint16_t value = BK4819_readReg(dev, 0x48);
    BK4819_writeReg(dev, REG(0x48),
                    (value & ~0x0fffu) | (gain2 << 4) | dac);
}

static void setGain2(const struct BK4819 *dev, uint8_t gain2)
{
    setGain(dev, gain2, 15);
}

static void tetraSetLevel(const struct BK4819 *dev)
{
    setGain(dev, GAIN2_USUAL, tetraLevels[tetraStep]);
}

/** A step less or more audio into the converter, unless set by hand.
 *  @return false at the end of the ladder or when set by hand */
extern "C" bool rt950_tetraAdjust(bool quieter)
{
    if (tetraManual || (quieter ? tetraStep >= TETRA_LEVELS - 1 : tetraStep == 0))
        return false;
    tetraStep = quieter ? tetraStep + 1 : tetraStep - 1;
    if (radioStatus == RX && opmode == OPMODE_TETRA)
        tetraSetLevel(chip);
    return true;
}

/* The next three are the keys': the radio's thread writes the chip */
extern "C" void rt950_tetraSetStep(int move)
{
    if (move == 0) {
        tetraManual = false;
    } else {
        const int step = tetraStep + move;
        tetraManual = true;
        if (step >= 0 && step < TETRA_LEVELS)
            tetraStep = (uint8_t)step;
    }
    tetraChanged = true;
}

extern "C" void rt950_tetraNextTry(void)
{
    tetraTryNow = (tetraTryNow + 1) % TETRA_TRIES;
    tetraChanged = true;
}

extern "C" bool rt950_tetraApply(void)
{
    if (!tetraChanged || radioStatus != RX || opmode != OPMODE_TETRA)
        return false;
    tetraChanged = false;
    radio_enableRx();
    return true;
}

/*
 * The test screen's probe: on a real radio the converter clipped whatever
 * the level was, so each step here takes one thing away (TetraStatus.h has
 * the names). Step 0 puts it all back. The radio's thread calls it.
 */
extern "C" void rt950_tetraProbe(uint8_t step, uint16_t regs[2])
{
    static uint16_t was48, was30;
    static uint8_t done;
    const struct BK4819 *other = chip == &rt950_uhf ? &rt950_vhf : &rt950_uhf;
    if (radioStatus != RX || opmode != OPMODE_TETRA)
        return;
    switch (done) { /* What the step before took away */
        case 3:
        case 4:
            BK4819_writeReg(chip, REG(0x48), was48);
            break;
        case 6:
            BK4819_writeReg(other, REG(0x30), was30);
            break;
        case 7:
            gpioDev_setMode(&GpioA, 4, ANALOG);
            break;
        case 8:
            rt950_amplifier(false, false);
            break;
        default:
            break;
    }
    if (done != 0)
        radio_enableRx();
    done = step;
    switch (step) {
        case 1:
            regs[0] = BK4819_readReg(chip, 0x47);
            regs[1] = BK4819_readReg(chip, 0x48);
            break;
        case 2:
            BK4819_SetAF(chip, 0);
            break;
        case 3:
            was48 = BK4819_readReg(chip, 0x48);
            BK4819_writeReg(chip, REG(0x48), was48 & ~0x000fu);
            break;
        case 4:
            was48 = BK4819_readReg(chip, 0x48);
            BK4819_writeReg(chip, REG(0x48), 0);
            break;
        case 5:
            BK4819_writeReg(chip, REG(0x30), POWER_OFF);
            break;
        case 6:
            was30 = BK4819_readReg(other, 0x30);
            BK4819_writeReg(other, REG(0x30), POWER_OFF);
            break;
        case 7:
            gpioDev_setMode(&GpioA, 4, INPUT);
            break;
        case 8:
            rt950_amplifier(true, false);
            break;
        default:
            break;
    }
}

extern "C" void rt950_tetraTry(uint8_t *number, uint16_t *filter,
                               uint8_t *output, int8_t *kHz, uint8_t *dc)
{
    *number = tetraTryNow + 1;
    *filter = tetraTries[tetraTryNow].reg43;
    *output = tetraTries[tetraTryNow].af;
    *kHz = tetraTries[tetraTryNow].kHz;
    *dc = tetraTries[tetraTryNow].dc;
}

extern "C" void rt950_tetraLevel(uint8_t *level, bool *manual)
{
    *level = tetraLevels[tetraStep];
    *manual = tetraManual;
}

extern "C" void rt950_tetraRegs(uint16_t regs[4])
{
    static const uint8_t which[4] = { 0x43, 0x47, 0x7E, 0x48 };
    for (int i = 0; i < 4; i++)
        regs[i] = BK4819_readReg(chip, which[i]);
}
#endif

static bool nowAm;  /* What the demodulator is set to */
static bool nowRaw; /* For a digital mode: the discriminator as it is */
static bool nowAf;  /* Its audio is wanted, whichever chip receives */


static uint8_t rawAf()
{
    return opmode == OPMODE_TETRA ? tetraOutput() : RAW_AF;
}

void radio_enableAfOutput()
{
    nowAf = true;
    /* The demodulator's audio, FM or AM, or before the audio filters */
    BK4819_SetAF(chip, nowRaw ? rawAf() : 1);
}

void radio_disableAfOutput()
{
    nowAf = false;
    BK4819_SetAF(chip, 0);
}

void radio_enableRx()
{
    /* Its chip may be the second receiver's: swapped, that starts again */
    const bool keep = second.chip != nullptr
                   && chipFor(config->rxFrequency) == chip
                   && config->rxFrequency >= 64000000
                   && radioStatus == RX && opmode == OPMODE_FM;
    if (!keep)
        select(config->rxFrequency);
    nowRaw = opmode != OPMODE_FM && opmode != OPMODE_NONE;
    nowAm = config->am && !nowRaw;
    setDemodulator(chip, nowAm);
    rawPath(chip, nowRaw);
#ifdef CONFIG_TETRA_RESTORE
    ifDc = opmode == OPMODE_TETRA ? tetraTries[tetraTryNow].dc : IF_DC_USUAL;
    BK4819_writeReg(chip, REG(0x7e),
                    (BK4819_readReg(chip, 0x7e) & ~7u) | ifDc);
    tetraIf(chip, opmode == OPMODE_TETRA);
    if (opmode == OPMODE_TETRA)
        tetraSetLevel(chip);
    else
        setGain2(chip, GAIN2_USUAL);
#endif
    if (!nowAm && !nowRaw)
        scramble(chip);
    if (nowRaw) {
        BK4819_writeReg(chip, REG(0x2b), RAW_REG2B);
#ifdef TETRA_SET_B
        if (opmode == OPMODE_TETRA && tetraTries[tetraTryNow].flat)
            BK4819_writeReg(chip, REG(0x2b), 0);
#endif
        if (opmode == OPMODE_TETRA)
#ifdef CONFIG_TETRA_RESTORE
            BK4819_writeReg(chip, REG(0x43), tetraTries[tetraTryNow].reg43);
#else
            BK4819_writeReg(chip, REG(0x43), TETRA_REG43);
#endif
        else
            setBandwidth(chip, true); /* A 12.5 kHz channel, with room */
        /* This chip may just have been picked, or the output opened first */
        BK4819_SetAF(chip, rawAf());
#ifdef CONFIG_DMR_RX_LOW
        /* DMR as Rosa 1.48d sets it: the narrow IF filter, and less audio
         * into the converter (REG_48 bits 3-0 at 8, not 15: on the tester's
         * radio TETRA clipped there). A test build, make DMR_RX_LOW=1 */
        if (opmode == OPMODE_DMR) {
            BK4819_writeReg(chip, REG(0x43), 0x4008);
            BK4819_writeReg(chip, REG(0x48), 0xb1a8);
        }
#endif
    } else {
        BK4819_SetAF(chip, nowAf ? 1 : 0);
        setBandwidth(chip, config->bandwidth == BW_25);
    }
    if (config->rxToneEn && !nowRaw)
        setRxTone(chip, config->rxTone);
#ifdef CONFIG_FOX_HUNT
    setGain(chip, config->fox ? (config->fox & 0x7f) - 1 : 0);
#endif
    tune(chip, config->rxFrequency + correction());
    radioStatus = RX;
    if (!nowRaw)
        secondStart();
}

/* ---- Transmit ---- */

static const struct gpioPin sendVhf = { &GpioB, 1 };
static const struct gpioPin sendUhf = { &GpioE, 7 };
static const struct gpioPin sendHf = { &GpioE, 14 };
/* High: the microphones; low: the receivers' audio, to repeat it */
static const struct gpioPin micSource = { &GpioA, 15 };
/* High: the microphone plugged in at the side; low: the radio's own */
static const struct gpioPin micPlugged = { &GpioE, 1 };

/* The amplifier's drive, 0 to 255: DAC channel 2 on PA5. A single store, for
 * the interrupt as well */
static inline void drive(uint8_t level)
{
    DAC_D2DTH8R = level;
}

static void sendPathsOff()
{
    gpioPin_clear(&sendVhf);
    gpioPin_clear(&sendUhf);
    gpioPin_clear(&sendHf);
}

/*
 * Bounds that hold whatever the settings and the rest of the firmware do.
 * The time at each level counts as heat, high power whole, and leaves again
 * at half the pace: 5 minutes of high power at most, 20 of low, then a rest
 * until half of it is gone.
 */
#define HEAT_MAX_MS 300000
/* The least battery to key up or go on with, by power: High and Mid stop
 * sooner, as Rosa does (GPL-3.0-or-later, src/drivers/tx_supply.inc,
 * POWER_VERY_LOW_END_RAW and POWER_CRITICAL_RAW), whose users reported the
 * radio shutting down on High */
#define BATTERY_MIN_MV 6200
#define BATTERY_MIN_MID_MV 6460
#define BATTERY_MIN_HIGH_MV 6750
#define BATTERY_MAX_MV 9010
#define BATTERY_LOW_MS 500
/* The rtx thread has to be heard from while the amplifier is driven; the
 * longest it is busy, with the beep at the end, is under a second */
#define SILENCE_MAX_MS 2000

static volatile bool driven;       /* The amplifier is, or may be */
static volatile uint16_t silentMs; /* Since the rtx thread last said so */
static volatile bool cutOff;       /* The interrupt had to stop it */
static enum txLevel level;
static const char *why; /* The last time it did not transmit, or stopped */

/** Every ms, from the tick's interrupt: the last resort */
extern "C" void rt950_txTick(void)
{
    if (!driven || ++silentMs < SILENCE_MAX_MS)
        return;
    drive(0);
    sendPathsOff();
    driven = false;
    cutOff = true;
}

bool radio_txMustStop()
{
    static long long last;
    static long long lowSince;
    static uint32_t heat;
    static bool resting;

    const long long now = getTick();
    const uint32_t ms = (now - last > 1000) ? 1000 : (uint32_t)(now - last);
    last = now;
    silentMs = 0;

    if (radioStatus == TX) {
        heat += (level == TX_HIGH) ? ms : (level == TX_MID) ? ms / 2 : ms / 4;
        if (heat >= HEAT_MAX_MS)
            resting = true;
    } else {
        heat = (heat > ms / 2) ? heat - ms / 2 : 0;
        if (heat < HEAT_MAX_MS / 2)
            resting = false;
    }

    /* It sags while transmitting: for a moment is no reason to stop */
    const uint16_t mV = platform_getVbat();
    /* Before keying up, the power that is asked for */
    const enum txLevel asked =
        (radioStatus == TX) ? level : txCal_level(config->txPower);
    const uint16_t least = (asked == TX_HIGH) ? BATTERY_MIN_HIGH_MV
                         : (asked == TX_MID)  ? BATTERY_MIN_MID_MV
                                              : BATTERY_MIN_MV;
    if (mV >= least && mV <= BATTERY_MAX_MV)
        lowSince = 0;
    else if (lowSince == 0)
        lowSince = now;

    if (resting || cutOff) {
        why = resting ? "Cooling down" : "Stopped";
        return true;
    }
    if (lowSince != 0
        && (radioStatus != TX || now - lowSince >= BATTERY_LOW_MS)) {
        why = (mV > BATTERY_MAX_MV) ? "Supply too high" : "Battery too low";
        return true;
    }
    return false;
}

const char *radio_txWhy()
{
    return why;
}

static bool calRead(uint32_t address, void *data, size_t len)
{
    return rt950Flash_ops.read(nullptr, address, data, len) == 0;
}

/** What modulates it: the settings' microphone gain, in steps of 3 dB */
static void setMicrophone(const struct BK4819 *dev)
{
    /* REG_7D's gain goes by halves of a dB up to 63; REG_2C's, by about one,
     * takes the rest */
    int gain = 0x3a + 6 * state.settings.micGain;
    int more = 0;
    if (gain > 0x3f) {
        more = (gain - 0x3f) / 2;
        gain = 0x3f;
    }
    if (gain < 0)
        gain = 0;
    if (more > 8)
        more = 8;
    BK4819_writeReg(dev, REG(0x7d), 0xe900 | (uint16_t)gain);
    BK4819_writeReg(dev, REG(0x2c), (uint16_t)(0x22 + more));
}

static void setTxTone(const struct txCal &cal)
{
    if (!config->txToneEn) {
        BK4819_writeReg(chip, REG(0x51), 0);
        return;
    }
#ifdef CONFIG_DCS
    if (config->txTone & RTX_TONE_DCS) {
        /* Always the code word itself: REG_51 bit 13 sets the polarity, and
         * it is clear for an inverted code */
        const uint32_t cw = dcsCodeWord(config->txTone & 0x1ff, false);
        const bool inverted = (config->txTone & RTX_TONE_DCS_INV) != 0;
        BK4819_writeReg(chip, REG(0x51),
                        (inverted ? 0x8000 : 0xa000) | cal.dcs);
        BK4819_writeReg(chip, REG(0x07), 2775);
        BK4819_writeReg(chip, REG(0x08), cw & 0xfff);
        BK4819_writeReg(chip, REG(0x08), 0x8000 | ((cw >> 12) & 0xfff));
        return;
    }
#endif
    BK4819_writeReg(chip, REG(0x51), 0x9000 | cal.ctcss);
    bk4819_enable_tx_ctcss(chip, config->txTone);
}

#define POWER_TX_MIC 0xc1fe
#define POWER_TX_TONES 0xc3fa
#define DEVIATION 0x050a       /* REG_40's low 12 bits, for speech */
#define DEVIATION_TONES 0x043c /* The same for the tone generators */

static uint16_t rxReg51; /* REG_51 as the receiver had it */

static void setDeviation(uint16_t value)
{
    BK4819_writeReg(chip, REG(0x40),
                    (BK4819_readReg(chip, 0x40) & 0xf000) | value);
}

#ifdef CONFIG_DMR_TX
/*
 * Sending DMR: our own modulator's samples, from the DAC into the chip's
 * microphone input with its audio processing off. The settings are those
 * another firmware for this radio (n0p's) was decoded with by a hotspot; not
 * tried on a radio here.
 */
static const uint8_t dataRegs[] = { 0x47, 0x2b, 0x2f, 0x7e, 0x4b, 0x43, 0x40,
                                    0x7d, 0x19, 0x48 };
#ifdef CONFIG_DMR_TX_SYNTH
/*
 * Live voice: the radio's own microphone is left free for the speech encoder,
 * and our modulator drives the carrier through the chip's registers instead of
 * the DAC. The digital sub-tone generator sends a code of all ones, a constant,
 * and REG_40, its deviation, then sets how far that moves the carrier: at the
 * exponent used, (256 + m) x 22.567 Hz for a mantissa m. So the synthesiser is
 * tuned 8666 Hz below the channel and m = 128 is on it. The method is another
 * firmware's (Hiram, on this radio, for its own voice mode); not tried for DMR
 * on a radio, and the step is its nominal one, uncalibrated here.
 */
#define SYNTH_BELOW 8666 /* Hz */
#define SYNTH_CENTRE 128
#define SYNTH_REG40 0x3800
static void micChip(bool on);
#endif
static uint16_t dataWas[sizeof(dataRegs)];
static bool dataSending;

static void regBits(uint8_t reg, uint16_t clear, uint16_t set)
{
    BK4819_writeReg(chip, REG(reg),
                    (BK4819_readReg(chip, (bk4819_reg_t)reg) & ~clear) | set);
}

#ifdef CONFIG_DMR_TX_ROSA
/* The sending chip, and the other as the microphone's converter, as Rosa
 * 1.48d sets them (its src/drivers/m17_rf_hw.c, GPL-3.0-or-later) */
static void dataSet(void)
{
    BK4819_writeReg(chip, REG(0x43), 0x4008);
    BK4819_writeReg(chip, REG(0x47), 0x6043);
    BK4819_writeReg(chip, REG(0x48), 0xb2bf);
    regBits(0x19, 0, 1u << 15);
    regBits(0x2b, 0, 0x0007);
    regBits(0x2f, 0x00e0, 0);
    regBits(0x40, 0x0fff, 0x04d2); /* Deviation */
    regBits(0x7d, 0x807f, 0x007f);
    BK4819_writeReg(chip, REG(0x51), 0);
    BK4819_writeReg(chip, REG(0x59), 0);
}

static const uint8_t micRegs[] = { 0x47, 0x48, 0x7d, 0x50, 0x2b, 0x19, 0x37,
                                   0x70 };
static uint16_t micWas[sizeof(micRegs)];
static const struct BK4819 *micOpen;

/** Its receiver, synthesizer and amplifier stay off: audio to PA2 alone */
static void micChip(bool on)
{
    if (!on) {
        if (micOpen == nullptr)
            return;
        BK4819_writeReg(micOpen, REG(0x30), POWER_OFF);
        for (unsigned i = 0; i < sizeof(micRegs); i++)
            BK4819_writeReg(micOpen, REG(micRegs[i]), micWas[i]);
        micOpen = nullptr;
        return;
    }
    micOpen = (chip == &rt950_vhf) ? &rt950_uhf : &rt950_vhf;
    for (unsigned i = 0; i < sizeof(micRegs); i++)
        micWas[i] = BK4819_readReg(micOpen, (bk4819_reg_t)micRegs[i]);
    BK4819_writeReg(micOpen, REG(0x37), 0x9f1f);
    BK4819_writeReg(micOpen, REG(0x47), 0x6142);
    BK4819_writeReg(micOpen, REG(0x48), 0xb1a8);
    BK4819_writeReg(micOpen, REG(0x7d), (micWas[2] & ~63u) | 44);
    BK4819_writeReg(micOpen, REG(0x50), 0x3b18);
    BK4819_writeReg(micOpen, REG(0x2b), micWas[4] | 7u);
    BK4819_writeReg(micOpen, REG(0x19), micWas[5] | 0x8000u);
    BK4819_writeReg(micOpen, REG(0x70), 0);
    BK4819_writeReg(micOpen, REG(0x30), 0x0306);
}
#else
static void dataSet(void)
{
    BK4819_writeReg(chip, REG(0x47), 0x6143); /* No transmit filters */
    regBits(0x2b, 0x0007, 0x0004);
    regBits(0x2f, 0x00e0, 0);      /* No soft limiter */
    regBits(0x7e, 0x0038, 0);
    regBits(0x4b, 0, 1u << 5);
    BK4819_writeReg(chip, REG(0x43), 0x5a20);
    regBits(0x40, 0x0fff, 0x05f9); /* Deviation */
    regBits(0x7d, 0x007f, 0x007f); /* Full gain, no level control */
    regBits(0x19, 0, 1u << 15);
    BK4819_writeReg(chip, REG(0x51), 0); /* No sub-tone */
}
#endif

static void dataEnd(void)
{
    if (!dataSending)
        return;
    for (unsigned i = 0; i < sizeof(dataRegs); i++)
        BK4819_writeReg(chip, REG(dataRegs[i]), dataWas[i]);
    dataSending = false;
#ifdef CONFIG_DMR_TX_SYNTH
    micChip(false);
#else
#ifdef CONFIG_DMR_TX_ROSA
    micChip(false);
#endif
    rt950_dataLine(false);
#endif
}
#endif

#ifdef CONFIG_DMR_TX_SYNTH
/** The chip that does not transmit takes the microphone to the converter */
static void micChip(bool on)
{
    static const uint8_t regs[] = { 0x47, 0x7d, 0x48, 0x2c, 0x2b };
    static uint16_t was[sizeof(regs)];
    static const struct BK4819 *mic;
    if (!on) {
        if (mic == nullptr)
            return;
        BK4819_writeReg(mic, REG(0x30), POWER_OFF);
        for (unsigned i = 0; i < sizeof(regs); i++)
            BK4819_writeReg(mic, REG(regs[i]), was[i]);
        mic = nullptr;
        return;
    }
    mic = (chip == &rt950_vhf) ? &rt950_uhf : &rt950_vhf;
    for (unsigned i = 0; i < sizeof(regs); i++)
        was[i] = BK4819_readReg(mic, (bk4819_reg_t)regs[i]);
    BK4819_writeReg(mic, REG(0x47), 0x6142);
    BK4819_writeReg(mic, REG(0x7d), 0xe91f);
    BK4819_writeReg(mic, REG(0x48), 0xb092);
    BK4819_writeReg(mic, REG(0x2c), 0x003f);
    BK4819_writeReg(mic, REG(0x2b), 0);
    BK4819_writeReg(mic, REG(0x30), 0x0206);
}

static void synthSet(void)
{
    BK4819_writeReg(chip, REG(0x70), 0);
    BK4819_writeReg(chip, REG(0x07), 0x0ad7);
    BK4819_writeReg(chip, REG(0x08), 0x0fff);
    BK4819_writeReg(chip, REG(0x08), 0x87ff);
    BK4819_writeReg(chip, REG(0x51), 0xa040);
    BK4819_writeReg(chip, REG(0x40), SYNTH_REG40 | SYNTH_CENTRE);
}
#endif

/** Set a frequency's chip to transmit there. @return true if it does */
static bool keyChip(const struct txCal &cal)
{
#ifdef CONFIG_DMR_TX_SYNTH
    const uint16_t power = dataSending ? POWER_TX_TONES : POWER_TX_MIC;
    const uint32_t steps = txCal_steps(
        config->txFrequency - (dataSending ? SYNTH_BELOW : 0), trim);
#else
    const uint16_t power = POWER_TX_MIC;
    const uint32_t steps = txCal_steps(config->txFrequency, trim);
#endif
    const bool wide = config->bandwidth == BW_25;
    uint16_t filter = wide ? 0x3028 : 0x4008;

    rxReg51 = BK4819_readReg(chip, 0x51);
    BK4819_writeReg(chip, REG(0x37), 0x9d1f);
    BK4819_writeReg(chip, REG(0x30), POWER_OFF);
    delayUs(50);
#ifdef CONFIG_DMR_TX
    if (dataSending)
        for (unsigned i = 0; i < sizeof(dataRegs); i++)
            dataWas[i] = BK4819_readReg(chip, (bk4819_reg_t)dataRegs[i]);
#endif
    BK4819_writeReg(chip, REG(0x36), 0); /* Its own amplifier off */
    BK4819_writeReg(chip, REG(0x70), 0); /* No tones */
    BK4819_writeReg(chip, REG(0x47), 0x6142);
    BK4819_writeReg(chip, REG(0x38), (uint16_t)steps);
    BK4819_writeReg(chip, REG(0x39), (uint16_t)(steps >> 16));
    BK4819_writeReg(chip, REG(0x43), filter);
    setTxTone(cal);
    BK4819_writeReg(chip, REG(0x2b), 0); /* All of the audio filters */
    setMicrophone(chip);
    setDeviation(DEVIATION);
    scramble(chip);
    BK4819_writeReg(chip, REG(0x50), 0x3b18);
#ifdef CONFIG_DMR_TX
    if (dataSending) {
        bk4819_set_scrambler(chip, 0);
#ifdef CONFIG_DMR_TX_SYNTH
        synthSet();
#else
        dataSet();
#ifdef CONFIG_DMR_TX_ROSA
        filter = 0x4008;
#else
        filter = 0x5a20;
#endif
#endif
    }
#endif

    /* Bit 15 going up calibrates the synthesizer */
    BK4819_writeReg(chip, REG(0x30), wide ? POWER_AF : POWER_OFF);
    delayUs(50);
    BK4819_writeReg(chip, REG(0x30), power);

    if (BK4819_readReg(chip, 0x30) != power
        || BK4819_readReg(chip, 0x38) != (uint16_t)steps
        || BK4819_readReg(chip, 0x39) != (uint16_t)(steps >> 16)
        || BK4819_readReg(chip, 0x43) != filter)
        return false;
    const uint16_t bias = (cal.level == TX_HIGH) ? 0x7f : 0x57;
    BK4819_writeReg(chip, REG(0x36), bias);
    return BK4819_readReg(chip, 0x36) == bias;
}

#ifdef CONFIG_SSTV_TX
/*
 * A picture's tones: TMR3 sets the generator's frequency every 50 us, where
 * it changes. The bus is shared with the rest of the firmware: the interrupt
 * stays off it while a chip is selected, and tries again next time.
 */
#define SSTV_TICK_US 50

static uint32_t sstvTicks;
static uint16_t sstvWord;

static void sstvHalt()
{
    TMR3->iden = 0;
    TMR3->ctrl1 = 0;
    NVIC_ICER(0) = 1u << TMR3_IRQ;
}

extern "C" void TMR3_Handler(void)
{
    TMR3->ists = 0;
#ifdef CONFIG_DMR_TX_SYNTH
    if (synth.on) {
        synthTick();
        return;
    }
#endif
    const uint16_t hz = sstvTx_tone(++sstvTicks * SSTV_TICK_US);
    if (hz == 0 || !driven) {
        sstvHalt();
        return;
    }
    const uint16_t word = bk4819_toneWord(hz);
    if (word == sstvWord || (BUS->odt & CHIP_SELECTS) != CHIP_SELECTS)
        return;
    sstvWord = word;
    const uint8_t data[3] = { 0x71, (uint8_t)(word >> 8), (uint8_t)word };
    gpioPin_clear(&chip->scn);
    delayUs(1);
    busTransfer(nullptr, data, nullptr, sizeof(data));
    delayUs(1);
    gpioPin_set(&chip->scn);
}
#endif

#if defined(CONFIG_DMR_TX_SYNTH) || defined(CONFIG_SSTV_TX)
#define TMR3_IRQ 29
#define CHIP_SELECTS ((1u << 8) | (1u << 15))
#endif

#ifdef CONFIG_DMR_TX_SYNTH
/*
 * The modulator's stream: OpMode_DMR's 48 kHz samples, in Hz from the
 * channel, written to REG_40 14400 times a second (three to a symbol) by
 * TMR3. The chips' bus is shared: a write is left out while a chip is
 * selected by someone else.
 */
#define SYNTH_RATE 14400
#define SYNTH_HALF_CYCLES 100 /* 0.42 us at 240 MHz */
#define SYNTH_STEPS_PER_HZ 2904 /* 65536 / 22.567 */

static struct {
    struct streamCtx *ctx;
    uint32_t pos3; /* In thirds of a sample */
    volatile uint32_t halves;
    uint32_t seen;
    volatile bool on;
} synth;

static inline __attribute__((always_inline)) void synthWait(void)
{
    volatile uint32_t *const cycles = (volatile uint32_t *)0xE0001004;
    const uint32_t from = *cycles;
    while (*cycles - from < SYNTH_HALF_CYCLES) {
    }
}

__attribute__((optimize("O2"), section(".text.fast"))) static void
synthTick(void)
{
    const size_t size = synth.ctx->bufSize, half = size / 2;
    const size_t at = synth.pos3 / 3;
    const int frac = (int)(synth.pos3 % 3);
    const int32_t a = synth.ctx->buffer[at];
    const int32_t b = synth.ctx->buffer[(at + 1) % size];
    const int32_t hz = (a * (3 - frac) + b * frac) / 3;
    synth.pos3 = (synth.pos3 + 48000 * 3 / SYNTH_RATE) % (3 * size);
    if ((synth.pos3 / 3 < half) != (at < half))
        synth.halves++;

    if (!driven || (BUS->odt & CHIP_SELECTS) != CHIP_SELECTS)
        return;
    int32_t m = SYNTH_CENTRE + ((hz * SYNTH_STEPS_PER_HZ + 32768) >> 16);
    m = (m < 0) ? 0 : (m > 255) ? 255 : m;
    const uint32_t word = (0x40u << 16) | SYNTH_REG40 | (uint32_t)m;

    gpioPin_clear(&chip->scn);
    gpioDev_setMode(&GpioE, SDA_PIN, OUTPUT);
    for (int bit = 23; bit >= 0; bit--) {
        BUS->scr = SCK << 16;
        BUS->scr = (word >> bit & 1) ? SDA : SDA << 16;
        synthWait();
        BUS->scr = SCK;
        synthWait();
    }
    gpioPin_set(&chip->scn);
}

static void synthHalt(void)
{
    if (!synth.on)
        return;
    TMR3->iden = 0;
    TMR3->ctrl1 = 0;
    NVIC_ICER(0) = 1u << TMR3_IRQ;
    synth.on = false;
}

static int synthStart(const uint8_t instance, const void *cfg,
                      struct streamCtx *ctx)
{
    (void)instance;
    (void)cfg;
    if (ctx->running || ctx->bufMode != BUF_CIRC_DOUBLE
        || ctx->sampleRate != 48000)
        return -EINVAL;
    ctx->running = 1;
    synth.ctx = ctx;
    synth.pos3 = 0;
    synth.halves = 0;
    synth.seen = 0;
    synth.on = true;
    /* The cycle counter, for the clock's half periods */
    *(volatile uint32_t *)0xE000EDFC |= 1u << 24;
    *(volatile uint32_t *)0xE0001000 |= 1;
    CRM_APB1EN |= 1u << 1;
    TMR3->ctrl1 = 0;
    TMR3->div = 0;
    TMR3->pr = TIMER_HZ / SYNTH_RATE - 1;
    TMR3->swevt = 1;
    TMR3->ists = 0;
    TMR3->iden = 1;
    NVIC_ISER(0) = 1u << TMR3_IRQ;
    TMR3->ctrl1 = 1;
    return 0;
}

static int synthData(struct streamCtx *ctx, stream_sample_t **buf)
{
    /* The half not being read */
    const size_t half = ctx->bufSize / 2;
    *buf = ctx->buffer + ((synth.pos3 / 3 < half) ? half : 0);
    return (int)half;
}

static int synthSync(struct streamCtx *ctx, uint8_t dirty)
{
    (void)dirty;
    if (!ctx->running)
        return -1;
    while (synth.halves == synth.seen) {
        if (!synth.on)
            return -1;
        sleepFor(0, 1);
    }
    synth.seen = synth.halves;
    return 0;
}

static void synthStop(struct streamCtx *ctx)
{
    synthHalt();
    ctx->running = 0;
}

extern "C" const struct audioDriver synthDriver = {
    .start = synthStart,
    .data = synthData,
    .sync = synthSync,
    .stop = synthStop,
    .terminate = synthStop,
};

#ifndef CONFIG_SSTV_TX
extern "C" void TMR3_Handler(void)
{
    TMR3->ists = 0;
    synthTick();
}
#endif
#endif

/** From transmitting, or a failed attempt at it, to neither */
static void unkey()
{
#ifdef CONFIG_SSTV_TX
    sstvHalt();
#endif
    if (driven) {
        drive(0);
        sleepFor(0, 100); /* The amplifier's supply runs down */
    }
#ifdef CONFIG_DMR_TX_SYNTH
    synthHalt();
#endif
    BK4819_writeReg(chip, REG(0x36), 0);
    BK4819_writeReg(chip, REG(0x30), POWER_OFF);
    sendPathsOff();
    driven = false;
    BK4819_writeReg(chip, REG(0x70), 0);
    BK4819_writeReg(chip, REG(0x51), rxReg51);
    BK4819_SetAF(chip, 0);
#ifdef CONFIG_DMR_TX
    dataEnd();
#endif
    gpioPin_clear(&micPlugged);
    rt950_audioSending(false);
#ifdef CONFIG_BCAST_FM
    bcastAntenna(false);
#endif
    cutOff = false;
    radioStatus = OFF;
}

#if defined(CONFIG_M17) && !defined(CONFIG_M17_RX_ONLY)
extern "C" bool rt950_radioIsM17(void)
{
    return opmode == OPMODE_M17;
}
#endif

void radio_enableTx()
{
    struct txCal cal;
    bool data = false;
#ifdef CONFIG_DMR_TX
    data = opmode == OPMODE_DMR;
#if defined(CONFIG_M17) && !defined(CONFIG_M17_RX_ONLY)
    data = data || opmode == OPMODE_M17;
#endif
#ifdef CONFIG_P25_TX /* The Makefile's DV_SEND */
    data = data || opmode == OPMODE_P25 || opmode == OPMODE_NXDN
        || opmode == OPMODE_YSF || opmode == OPMODE_DSTAR
        || opmode == OPMODE_DPMR;
#endif
#endif
    if ((!data && (opmode != OPMODE_FM || config->am)) || config->txDisable
        || radio_txMustStop())
        return;
    switch (txCal_get(calRead, config->txFrequency,
                      txCal_level(config->txPower), &cal)) {
        case TX_ALLOWED:
            why = nullptr;
            break;
        case TX_NO_CAL:
            why = "No calibration";
            return;
        case TX_EMERGENCY:
            why = "Distress channel";
            return;
        default:
            why = "Closed on this radio";
            return;
    }

    secondOff();
#ifdef CONFIG_BCAST_FM
    bcastAntenna(true);
#endif
    /* The speaker's amplifier takes the microphone's line */
    rt950_audioSending(true);
    gpioPin_set(&micSource);
    if (platform_plugPtt() && !data)
        gpioPin_set(&micPlugged);
    else
        gpioPin_clear(&micPlugged);
#ifdef CONFIG_DMR_TX
    if (data) {
        dataSending = true;
#ifndef CONFIG_DMR_TX_SYNTH
        rt950_dataLine(true);
#endif
    }
#endif

    /* The receiver off, its path too, and the relay at rest before there is
     * any power */
    drive(0);
    BK4819_writeReg(&rt950_vhf, REG(0x30), POWER_OFF);
    BK4819_writeReg(&rt950_uhf, REG(0x30), POWER_OFF);
    pathsOff();
    const uint32_t hz = config->txFrequency;
    const bool low = hz < 64000000;
    if (low)
        gpioPin_set(&relayHf);
    else
        gpioPin_clear(&relayHf);
    sleepFor(0, 10);
    chip = chipFor(hz);
    sendPathsOff();
    gpioPin_set(low                ? &sendHf
                : (hz < 300000000) ? &sendVhf
                                   : &sendUhf);

    if (!keyChip(cal)) {
        unkey();
        why = "Radio chip fault";
        return;
    }

#ifdef CONFIG_DMR_TX_SYNTH
    if (data)
        micChip(true);
#endif
#ifdef CONFIG_DMR_TX_ROSA
    if (data) {
        micChip(true);
        sleepFor(0, 42); /* It settles, as Rosa waits */
    }
#endif

    level = cal.level;
    radioStatus = TX;
    silentMs = 0;
    driven = true;
    /* The pin was held low until the first time (platform.c) */
    gpioDev_setMode(&GpioA, 5, ANALOG);
    for (unsigned i = 1; i <= 4; i++) {
        drive((uint8_t)(cal.drive * i / 4));
        sleepFor(0, 1);
    }
}

/** The end of a tone or code, so that receivers close without a crash */
static void sendTail()
{
    if (!config->txToneEn)
        return;
    uint16_t value = BK4819_readReg(chip, 0x52) & 0x1fff;
    const bool dcs = (config->txTone & RTX_TONE_DCS) != 0;
    /* DCS: 134.4 Hz; CTCSS: its phase shifted by 120 degrees */
    BK4819_writeReg(chip, REG(0x52), value | 0x8000 | (dcs ? 0 : 1u << 13));
    sleepFor(0, 200);
    BK4819_writeReg(chip, REG(0x52), value);
}

/** The microphone, or the tone generators in its place */
static void sendTones(bool on)
{
    /* The scrambler and the first generator share a frequency */
    if (on)
        bk4819_set_scrambler(chip, 0);
    else
        scramble(chip);
    setDeviation(on ? DEVIATION_TONES : DEVIATION);
    BK4819_writeReg(chip, REG(0x30), on ? POWER_TX_TONES : POWER_TX_MIC);
    BK4819_writeReg(chip, REG(0x47), 0x6142);
}

#ifdef CONFIG_SSTV_TX
void radio_sstvStart(void)
{
    if (radioStatus != TX)
        return;
    sstvTicks = 0;
    sstvWord = bk4819_toneWord(1900);
    BK4819_writeReg(chip, REG(0x71), sstvWord);
    sendTones(true);
    BK4819_writeReg(chip, REG(0x70), 0x9700); /* The first generator alone */

    CRM_APB1EN |= 1u << 1;
    TMR3->ctrl1 = 0;
    TMR3->div = TIMER_HZ / 1000000 - 1;
    TMR3->pr = SSTV_TICK_US - 1;
    TMR3->swevt = 1;
    TMR3->ists = 0;
    TMR3->iden = 1;
    NVIC_ISER(0) = 1u << TMR3_IRQ;
    TMR3->ctrl1 = 1;
}
#endif

#ifdef CONFIG_ROGER_BEEP
void radio_setTxTone(uint16_t hz)
{
    static bool on;
    if (radioStatus != TX) {
        on = false;
        return;
    }
    if (hz == 0) {
        BK4819_writeReg(chip, REG(0x70), 0);
        sendTones(false);
        on = false;
        return;
    }
    if (!on)
        sendTones(true);
    on = true;
    BK4819_writeReg(chip, REG(0x71), bk4819_toneWord(hz));
    BK4819_writeReg(chip, REG(0x70), 0x9700);
}
#endif

#ifdef CONFIG_DTMF
void radio_setTxDtmf(uint16_t low, uint16_t high)
{
    if (radioStatus != TX)
        return;
    if (low == 0) {
        BK4819_writeReg(chip, REG(0x70), 0);
        sendTones(false);
        return;
    }
    BK4819_writeReg(chip, REG(0x71), bk4819_toneWord(low));
    BK4819_writeReg(chip, REG(0x72), high ? bk4819_toneWord(high) : 0);
    sendTones(true);
    /* A pair, each at the level of 0x45, or 1750 Hz at a lone tone's */
    BK4819_writeReg(chip, REG(0x70), high ? 0xc5c5 : 0x9700);
}
#endif

void radio_setScrambler(uint8_t code)
{
    if (code == scrambler)
        return;
    scrambler = code;
    if (opmode != OPMODE_FM || radioStatus == OFF)
        return;
    if (!config->am || radioStatus == TX)
        scramble(chip);
    if (second.chip != nullptr && !second.am)
        scramble(second.chip);
}

uint8_t rt950_micLevel(void)
{
    /* Peak of what is sent, 15 bits */
    if (radioStatus != TX)
        return 0;
    const uint16_t peak = BK4819_readReg(chip, 0x64) >> 7;
    return (peak > 255) ? 255 : (uint8_t)peak;
}

void radio_disableRtx()
{
    if (radioStatus == TX) {
        if (!cutOff)
            sendTail();
        unkey();
    }
    secondOff();
    BK4819_SetAF(chip, 0);
    bk4819_disable_ctdcss(chip);
    BK4819_writeReg(chip, REG(0x30), POWER_OFF);
    pathsOff(); /* The relay stays: it is not to click at each key-up */
    radioStatus = OFF;
}

void radio_updateConfiguration()
{
    if (radioStatus != RX)
        return;
    /* TETRA goes to another carrier and back within a timeslot */
    if (nowRaw && opmode == OPMODE_TETRA
        && chipFor(config->rxFrequency) == chip) {
        tune(chip, config->rxFrequency + correction());
        return;
    }
    radio_enableRx();
}

#ifdef CONFIG_TETRA_AFC
/* The synthesizer's steps are 10 Hz. The audio goes on as on a retune */
void radio_setRxOffset(int32_t hz)
{
    rxOffset = hz;
    if (radioStatus == RX && opmode == OPMODE_TETRA)
        tune(chip, config->rxFrequency + correction());
}
#endif

rssi_t radio_getRssi()
{
    return bk4819_get_rssi(chip);
}

enum opstatus radio_getStatus()
{
    return radioStatus;
}

#ifdef CONFIG_BCAST_FM
extern "C" const struct SI4732 rt950_si4732 = { { &GpioB, 6 },
                                                { &GpioB, 7 },
                                                { &GpioA, 6 } };
/* Its antenna input: both low for FM, both high for AM */
static const struct gpioPin siInput[] = { { &GpioA, 7 }, { &GpioC, 5 } };
static enum si4732Mode bcastNow, bcastSide;
static bool bcastOn;
static bool bcastMuted;
/* A sideband: where the chip is tuned. The rest is a shift of its own, so
 * that tuning does not break the sound */
static uint32_t bcastAt;
#define BCAST_GRID 28000u

/* The chip's patch for single sideband: Radtel's, so not in this firmware. A
 * personal update file has it after the image (scripts/rt950/mkbtf.py). */
struct ssbHead {
    char magic[8];
    uint32_t len;
    uint32_t sum; /* Of its words */
};
#define PATCH_MAX 32768u

static struct si4732Patch ssbPatch(void)
{
    static struct si4732Patch found;
    static bool looked;
    if (looked)
        return found;
    looked = true;
    size_t room;
    const uint8_t *at = static_cast<const uint8_t *>(rt950_appended(&room));
    struct ssbHead head;
    if (room < sizeof(head) + PATCH_MAX)
        return found;
    memcpy(&head, at, sizeof(head));
    if (memcmp(head.magic, "SI4732SB", 8) != 0 || head.len == 0
        || head.len > PATCH_MAX || head.len % 8 != 0)
        return found;
    const uint32_t *w = reinterpret_cast<const uint32_t *>(at + sizeof(head));
    uint32_t sum = 0;
    for (uint32_t i = 0; i < head.len / 4; i++)
        sum = (sum << 1 | sum >> 31) + w[i];
    if (sum == head.sum)
        found = { reinterpret_cast<const uint8_t *>(w), head.len };
    return found;
}

bool radio_bcastSsb(void)
{
    return ssbPatch().data != nullptr;
}

void radio_bcastSide(int8_t side)
{
    bcastSide = (side < 0) ? SI4732_LSB : (side > 0) ? SI4732_USB : SI4732_FM;
}

/** Start it for what is wanted there, if it is not in it, and tune */
static void bcastTune(uint32_t hz, bool start)
{
    const enum si4732Mode mode = (hz >= 64000000)          ? SI4732_FM
                               : (bcastSide != SI4732_FM) ? bcastSide
                                                          : SI4732_AM;
    const bool sideband = mode >= SI4732_LSB;
    if (start || (mode != bcastNow && !(sideband && bcastNow >= SI4732_LSB))) {
        const struct si4732Patch patch = ssbPatch();
        for (const auto &pin : siInput) {
            if (mode != SI4732_FM)
                gpioPin_set(&pin);
            else
                gpioPin_clear(&pin);
        }
        SI4732_start(&rt950_si4732, mode, &patch);
        if (bcastMuted && !start)
            SI4732_mute(&rt950_si4732, true);
        bcastAt = 0;
    }
    if (!sideband) {
        SI4732_tune(&rt950_si4732, mode, hz);
    } else {
        const uint32_t at = (hz + BCAST_GRID / 2) / BCAST_GRID * BCAST_GRID;
        if (at != bcastAt || mode != bcastNow)
            SI4732_tune(&rt950_si4732, mode, at);
        bcastAt = at;
        SI4732_shift(&rt950_si4732, (int16_t)((int32_t)hz - (int32_t)at));
    }
    bcastNow = mode;
}

/* PC5 joins the SI4732's AM input to the antenna: not while transmitting */
static void bcastAntenna(bool sending)
{
    if (!bcastOn || bcastNow == SI4732_FM)
        return;
    if (sending)
        gpioPin_clear(&siInput[1]);
    else
        gpioPin_set(&siInput[1]);
}

void radio_bcastPower(uint32_t hz)
{
    bcastOn = hz != 0;
    if (hz == 0) {
        SI4732_stop(&rt950_si4732);
        /* As Radtel's leaves them back on the other receivers */
        gpioPin_set(&siInput[0]);
        gpioPin_clear(&siInput[1]);
        return;
    }
    bcastTune(hz, true);
}

void radio_bcastTune(uint32_t hz)
{
    bcastTune(hz, false);
}

void radio_bcastMute(bool mute)
{
    bcastMuted = mute;
    SI4732_mute(&rt950_si4732, mute);
}

void radio_bcastSignal(uint8_t *rssi, uint8_t *snr, bool *railed)
{
    struct si4732Signal s;
    SI4732_signal(&rt950_si4732, bcastNow, &s);
    *rssi = s.rssi;
    *snr = s.snr;
    *railed = !s.station;
}
#endif

#ifdef CONFIG_SPECTRUM
/* From a retune to a signal strength that can be read, ms (at least 1) */
#define SETTLE_MS 2

void radio_spectrumStart()
{
    secondOff();
    BK4819_SetAF(chip, 0);
    bk4819_disable_ctdcss(chip);
}

rssi_t radio_spectrumRssi(uint32_t hz)
{
    select(hz);
    setBandwidth(chip, false);
    tune(chip, hz);
    /* Asleep, not spinning: the keys and the screen need the time */
    sleepFor(0, SETTLE_MS);
    return bk4819_get_rssi(chip);
}

void radio_spectrumStop()
{
    pathsOff();
}
#endif

#ifdef CONFIG_SCAN_LOOK
/* The channel filter set, 0 not known */
static uint16_t lookReg43;

void radio_scanLookStart()
{
    secondOff();
    BK4819_SetAF(chip, 0);
    bk4819_disable_ctdcss(chip);
    lookReg43 = 0;
}

static void lookTune(uint32_t hz, uint16_t reg43)
{
    if (chipFor(hz) != chip) {
        select(hz);
        lookReg43 = 0;
        delayMs(2);
    } else {
        /* HF and VHF have a path each to one chip */
        setPath(hz);
    }
    if (lookReg43 != reg43) {
        BK4819_writeReg(chip, REG(0x43), reg43);
        lookReg43 = reg43;
    }
    tune(chip, hz);
}

void radio_scanLookTune(uint32_t hz, bool wide)
{
    lookTune(hz, wide ? 0x3028 : 0x4008);
}

void radio_scanSweepTune(uint32_t hz, bool coarse)
{
    /* Coarse: the filter TETRA is received with */
    lookTune(hz, coarse ? RAW_REG43 : 0x4008);
}

void radio_scanLookDrop()
{
    /* radio_enableRx() sets all of it */
}

void radio_scanLookStop()
{
    if (radioStatus == RX)
        radio_enableRx();
}
#endif

#ifdef CONFIG_FAST_COPY
/* REG_51, 52 and 07 before a tone was looked for */
static uint16_t toneReg51, toneReg52, toneReg07;
static const struct BK4819 *toneChip;
static uint32_t sweepTuned;
static int8_t sweepWide = -1;

static void clearToneReg()
{
    if (toneChip != chip) {
        toneReg51 = BK4819_readReg(chip, 0x51);
        toneReg52 = BK4819_readReg(chip, 0x52);
        toneReg07 = BK4819_readReg(chip, 0x07);
        toneChip = chip;
    }
    /* The tone detectors set to look for whatever is there, as nicAI950's
     * firmware sets them */
    BK4819_writeReg(chip, REG(0x51), 0x1033);
    BK4819_writeReg(chip, REG(0x52), 0x149a);
    BK4819_writeReg(chip, REG(0x07), 0x0ad7);
}

static void countersOff()
{
    BK4819_writeReg(&rt950_vhf, REG(0x32), FREQ_SCAN_OFF);
    BK4819_writeReg(&rt950_uhf, REG(0x32), FREQ_SCAN_OFF);
}

void radio_fastCopyStart()
{
    secondOff();
    /* Each chip counts on its own path */
    BK4819_SetAF(chip, 0);
    gpioPin_clear(&relayHf);
    gpioPin_clear(&pathHf);
    gpioPin_set(&pathVhf);
    gpioPin_set(&pathUhf);
    tune(&rt950_vhf, 146000000);
    tune(&rt950_uhf, 440000000);
    countersOff();
    BK4819_writeReg(&rt950_vhf, REG(0x32), FREQ_SCAN_ON);
    BK4819_writeReg(&rt950_uhf, REG(0x32), FREQ_SCAN_ON);
    sweepWide = -1;
    sweepTuned = 0;
}

bool radio_fastCopyFreq(uint32_t *hz)
{
    /* Noise is counted too: the chip that hears the most has the radio */
    const struct BK4819 *best =
        (bk4819_get_rssi(&rt950_vhf) >= bk4819_get_rssi(&rt950_uhf)) ?
            &rt950_vhf :
            &rt950_uhf;
    uint16_t high = BK4819_readReg(best, 0x0d);
    if (high & 0x8000)
        return false;
    uint16_t low = BK4819_readReg(best, 0x0e);
    *hz = (((uint32_t)(high & 0x7ff) << 16) | low) * 10;
    countersOff();
    return true;
}

void radio_fastCopyTone(uint32_t hz)
{
    countersOff();
    select(hz);
    setDemodulator(chip, false);
    clearToneReg();
    tune(chip, hz);
}

bool radio_toneScanRead(uint16_t *ctcss, bool *dcs, uint32_t *codeword)
{
    uint16_t high = BK4819_readReg(chip, 0x69);
    uint16_t ctc = BK4819_readReg(chip, 0x68);

    *ctcss = 0;
    *codeword = 0;
    *dcs = (high & 0x8000) == 0;
    if (*dcs)
        *codeword = ((uint32_t)(high & 0xfff) << 12)
                  | (BK4819_readReg(chip, 0x6a) & 0xfff);
    /* Units of 0.04843 Hz */
    if ((ctc & 0x8000) == 0)
        *ctcss = (uint16_t)(((uint32_t)(ctc & 0x1fff) * 4843 + 5000) / 10000);
    return *dcs || *ctcss != 0;
}

bool radio_fastCopyToneResult(uint16_t *tone)
{
    bool dcs;
    uint16_t ctcss;
    uint32_t cw;
    if (!radio_toneScanRead(&ctcss, &dcs, &cw))
        return false;
    if (dcs) {
        bool inverted = false;
        int code = dcsDecode(cw, &inverted);
        if (code < 0)
            return false;
        *tone = (uint16_t)(RTX_TONE_DCS | (inverted ? RTX_TONE_DCS_INV : 0)
                           | code);
    } else {
        *tone = ctcss;
    }
    return true;
}

void radio_toneScanArm(uint32_t hz)
{
    BK4819_writeReg(chip, REG(0x30), POWER_OFF);
    clearToneReg();
    tune(chip, hz);
}

void radio_toneScanStart(uint32_t hz)
{
    BK4819_SetAF(chip, 0);
    countersOff();
    select(hz);
    setDemodulator(chip, false);
    radio_toneScanArm(hz);
}

rssi_t radio_fastCopySweepRssi(uint32_t hz, bool wide)
{
    if (sweepWide < 0)
        countersOff();
    if (hz != sweepTuned || sweepWide != (int8_t)wide) {
        select(hz);
        setBandwidth(chip, wide);
        tune(chip, hz);
        delayUs(1500);
        sweepTuned = hz;
        sweepWide = (int8_t)wide;
    } else {
        delayUs(500);
    }
    return bk4819_get_rssi(chip);
}

void radio_fastCopyStop()
{
    countersOff();
    if (toneChip != nullptr) {
        BK4819_writeReg(toneChip, REG(0x51), toneReg51);
        BK4819_writeReg(toneChip, REG(0x52), toneReg52);
        BK4819_writeReg(toneChip, REG(0x07), toneReg07);
        toneChip = nullptr;
    }
    /* Both chips were receiving: only the channel's goes on */
    BK4819_writeReg(&rt950_vhf, REG(0x30), POWER_OFF);
    BK4819_writeReg(&rt950_uhf, REG(0x30), POWER_OFF);
    pathsOff();
}
#endif

/* Register 0 holds the chip's number: read it with each edge in turn */
static void findReadEdge(void)
{
    for (int after = 1; after >= 0; after--) {
        readAfterFall = after != 0;
        if (BK4819_readReg(&rt950_vhf, 0x00) == 0x4829
            || BK4819_readReg(&rt950_uhf, 0x00) == 0x4829)
            return;
    }
    readAfterFall = true;
}

extern "C" void rt950_radioInit(void)
{
    pthread_mutex_init(&busMutex, nullptr);
    BUS->scr = SCK << 16;
    gpioDev_setMode(&GpioE, 10, OUTPUT);
    gpioDev_setMode(&GpioE, SDA_PIN, OUTPUT);
    /* Both deselected before either is spoken to: they share the bus */
    gpioPin_set(&rt950_vhf.scn);
    gpioPin_set(&rt950_uhf.scn);
    gpioPin_setMode(&rt950_vhf.scn, OUTPUT);
    gpioPin_setMode(&rt950_uhf.scn, OUTPUT);
    chipInit(&rt950_vhf);
    chipInit(&rt950_uhf);
    findReadEdge();
    trim = txCal_trim(calRead);
}
