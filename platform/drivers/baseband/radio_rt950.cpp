/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Radio of the Radtel RT-950 Pro: two BK4829s, one for 64 to 300 MHz and one
 * for the bands above and below, each with its own receive path.
 *
 * Receive only. radio_enableTx() does nothing: the amplifier's drive, the
 * calibration and the filters have not been worked out on a radio.
 *
 * The register values that differ from the BK4819's are those that Radtel's
 * firmware writes.
 */

#include "hwconfig.h"
#include "interfaces/radio.h"
#include "interfaces/delays.h"
#include "drivers/baseband/BK4819.h"
#include "drivers/baseband/SI4732.h"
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

/* About 50 ns: the BK4829 takes up to 8 MHz */
static inline void busWait(void)
{
    __asm__ volatile("nop\n nop\n nop\n nop\n nop\n nop");
#if CPU_HZ > 120000000
    __asm__ volatile("nop\n nop\n nop\n nop\n nop\n nop");
#endif
}

static int busTransfer(const struct spiDevice *dev, const void *txBuf,
                       void *rxBuf, const size_t size)
{
    (void)dev;
    const uint8_t *tx = static_cast<const uint8_t *>(txBuf);
    uint8_t *rx = static_cast<uint8_t *>(rxBuf);

    if (tx == nullptr)
        gpioDev_setMode(&GpioE, SDA_PIN, INPUT_PULL_UP);
    for (size_t i = 0; i < size; i++) {
        uint8_t in = 0;
        for (int bit = 7; bit >= 0; bit--) {
            if (tx != nullptr)
                BUS->scr = (tx[i] >> bit & 1) ? SDA : SDA << 16;
            busWait();
            BUS->scr = SCK;
            busWait();
            in = (uint8_t)(in << 1 | ((BUS->idt & SDA) ? 1 : 0));
            BUS->scr = SCK << 16;
        }
        if (rx != nullptr)
            rx[i] = in;
    }
    if (tx == nullptr)
        gpioDev_setMode(&GpioE, SDA_PIN, OUTPUT);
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

static void tune(const struct BK4819 *dev, uint32_t hz)
{
    uint32_t steps = (hz + 5) / 10;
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
    BK4819_writeReg(dev, REG(0x31), (value & ~1u) | (am ? 1 : 0));
    BK4819_writeReg(dev, REG(0x42), am ? 0x6f5c : 0x6b5a);
    BK4819_writeReg(dev, REG(0x2a), am ? 0x7434 : 0x7400);
    BK4819_writeReg(dev, REG(0x2b), am ? 0x0500 : 0x0000);
}

static void setBandwidth(const struct BK4819 *dev, bool wide)
{
    BK4819_writeReg(dev, REG(0x43), wide ? 0x3028 : 0x4008);
}

/** Make a frequency's chip the one receiving, on its path */
static void select(uint32_t hz)
{
    const struct BK4819 *next = chipFor(hz);
    if (next != chip) {
        BK4819_SetAF(chip, 0);
        BK4819_writeReg(chip, REG(0x30), POWER_OFF);
        chip = next;
    }
    setPath(hz);
}

static void setRxTone(uint16_t tone)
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

/* ---- interfaces/radio.h ---- */

void radio_init(const rtxStatus_t *rtxState)
{
    config = rtxState;
    radioStatus = OFF;
}

void radio_terminate()
{
    radio_disableRtx();
}

void radio_setOpmode(const enum opmode mode)
{
    opmode = mode; /* From the next radio_enableRx() */
}

bool radio_checkRxDigitalSquelch()
{
#ifdef CONFIG_DCS
    /* Either polarity, as on the C62 */
    if (config->rxToneEn && (config->rxTone & RTX_TONE_DCS))
        return (BK4819_readReg(chip, 0x0c)
                & (BK4819_FLAG_CDCSS_PCR | BK4819_FLAG_CDCSS_PNR))
            != 0;
#endif
    return bk4819_get_ctcss(chip) != 0;
}

static bool nowAm;  /* What the demodulator is set to */
static bool nowRaw; /* For a digital mode: the discriminator as it is */
static bool nowAf;  /* Its audio is wanted, whichever chip receives */

/* TETRA's 18 kHz of symbol rate needs the widest filter, and none of the
 * audio filters after the discriminator */
#define RAW_REG43 0x7e28
#define RAW_REG2B 0x0700
#define RAW_AF 9

void radio_enableAfOutput()
{
    nowAf = true;
    /* The demodulator's audio, FM or AM, or before the audio filters */
    BK4819_SetAF(chip, nowRaw ? RAW_AF : 1);
}

void radio_disableAfOutput()
{
    nowAf = false;
    BK4819_SetAF(chip, 0);
}

void radio_enableRx()
{
    select(config->rxFrequency);
    nowRaw = opmode != OPMODE_FM && opmode != OPMODE_NONE;
    nowAm = config->am && !nowRaw;
    setDemodulator(chip, nowAm);
    if (nowRaw) {
        BK4819_writeReg(chip, REG(0x2b), RAW_REG2B);
        if (opmode == OPMODE_TETRA)
            BK4819_writeReg(chip, REG(0x43), RAW_REG43);
        else
            setBandwidth(chip, true); /* A 12.5 kHz channel, with room */
        /* This chip may just have been picked, or the output opened first */
        BK4819_SetAF(chip, RAW_AF);
    } else {
        BK4819_SetAF(chip, nowAf ? 1 : 0);
        setBandwidth(chip, config->bandwidth == BW_25);
    }
    if (config->rxToneEn && !nowRaw)
        setRxTone(config->rxTone);
    tune(chip, config->rxFrequency);
    radioStatus = RX;
}

void radio_enableTx()
{
    /* See the top of this file */
}

void radio_disableRtx()
{
    BK4819_SetAF(chip, 0);
    bk4819_disable_ctdcss(chip);
    BK4819_writeReg(chip, REG(0x30), POWER_OFF);
    pathsOff();
    gpioPin_clear(&relayHf);
    radioStatus = OFF;
}

void radio_updateConfiguration()
{
    if (radioStatus != RX)
        return;
    /* TETRA goes to another carrier and back within a timeslot */
    if (nowRaw && opmode == OPMODE_TETRA
        && chipFor(config->rxFrequency) == chip) {
        tune(chip, config->rxFrequency);
        return;
    }
    radio_enableRx();
}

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
static bool bcastAm;

/** Start it for the frequency's mode, if it is not in it */
static void bcastMode(uint32_t hz, bool start)
{
    const bool am = hz < 64000000;
    if (!start && am == bcastAm)
        return;
    bcastAm = am;
    for (const auto &pin : siInput) {
        if (am)
            gpioPin_set(&pin);
        else
            gpioPin_clear(&pin);
    }
    SI4732_start(&rt950_si4732, am);
}

void radio_bcastPower(uint32_t hz)
{
    if (hz == 0) {
        SI4732_stop(&rt950_si4732);
        for (const auto &pin : siInput)
            gpioPin_clear(&pin);
        return;
    }
    bcastMode(hz, true);
    SI4732_tune(&rt950_si4732, bcastAm, hz);
}

void radio_bcastTune(uint32_t hz)
{
    bcastMode(hz, false);
    SI4732_tune(&rt950_si4732, bcastAm, hz);
}

void radio_bcastMute(bool mute)
{
    SI4732_mute(&rt950_si4732, mute);
}

void radio_bcastSignal(uint8_t *rssi, uint8_t *snr, bool *railed)
{
    struct si4732Signal s;
    SI4732_signal(&rt950_si4732, bcastAm, &s);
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

#ifdef CONFIG_FAST_COPY
static uint16_t toneReg51; /* REG_51 before a tone was looked for */
static const struct BK4819 *toneChip;
static uint32_t sweepTuned;
static int8_t sweepWide = -1;

static void clearToneReg()
{
    if (toneChip != chip) {
        toneReg51 = BK4819_readReg(chip, 0x51);
        toneChip = chip;
    }
    BK4819_writeReg(chip, REG(0x51), 0);
}

static void countersOff()
{
    BK4819_writeReg(&rt950_vhf, REG(0x32), FREQ_SCAN_OFF);
    BK4819_writeReg(&rt950_uhf, REG(0x32), FREQ_SCAN_OFF);
}

void radio_fastCopyStart()
{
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
        toneChip = nullptr;
    }
    /* Both chips were receiving: only the channel's goes on */
    BK4819_writeReg(&rt950_vhf, REG(0x30), POWER_OFF);
    BK4819_writeReg(&rt950_uhf, REG(0x30), POWER_OFF);
    pathsOff();
}
#endif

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
}
