/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The C62's radio driver on a BK4819 that only keeps its registers: the
 * transmit deviation (REG_40) of each mode.
 */

#include <catch2/catch_test_macros.hpp>
#include <string.h>
#include "drivers/baseband/BK4819.h"
#include "interfaces/platform.h"

static uint16_t regs[128];
static uint8_t cmd;
static bool haveCmd;

static int transfer(const struct spiDevice *, const void *tx, void *rx,
                    const size_t size)
{
    uint8_t reg = cmd & 0x7f;
    if (!haveCmd) {
        cmd = *(const uint8_t *)tx;
        haveCmd = true;
    } else if (tx != NULL && size == 2) {
        const uint8_t *b = (const uint8_t *)tx;
        regs[reg] = (uint16_t)((b[0] << 8) | b[1]);
    } else if (rx != NULL && size == 2) {
        ((uint8_t *)rx)[0] = (uint8_t)(regs[reg] >> 8);
        ((uint8_t *)rx)[1] = (uint8_t)regs[reg];
    }
    return 0;
}

static int pinMode(const struct gpioDev *, const uint8_t, const uint16_t)
{
    return 0;
}

static void pin(const struct gpioDev *, const uint8_t)
{
    haveCmd = false;
}

static const struct gpioApi api = { pinMode, pin, pin, NULL };
static const struct gpioDev c62_bk4819_gpio = { &api, NULL };
static const struct spiDevice spi = { transfer, NULL, NULL };
static const struct BK4819 c62_bk4819 = { &spi, { &c62_bk4819_gpio, 0 } };

#include "../../platform/drivers/baseband/radio_C62.cpp"

static const hwInfo_t hw = [] {
    hwInfo_t h;
    memset(&h, 0, sizeof(h));
    h.uhf_band = 1;
    h.uhf_minFreq = 400;
    h.uhf_maxFreq = 480;
    return h;
}();

extern "C" {
const hwInfo_t *platform_getHwInfo()
{
    return &hw;
}
void delayUs(unsigned int)
{
}
void delayMs(unsigned int)
{
}
void audio_c62TxMute(bool)
{
}
}

#define DEVIATION (regs[BK4819_REG_40] & 0x1fff)

TEST_CASE("C62 transmit deviation: YSF's and P25's own, the others' unchanged",
          "[c62][radio]")
{
    static const enum opmode modes[] = { OPMODE_M17,  OPMODE_DMR,
                                         OPMODE_NXDN, OPMODE_P25,
                                         OPMODE_YSF,  OPMODE_DSTAR,
                                         OPMODE_DPMR };
    static rtxStatus_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.rxFrequency = cfg.txFrequency = 439125000;
    cfg.txPower = 1000;
    bk4819_init(&c62_bk4819);
    /* The bits next to the field are not to change */
    regs[BK4819_REG_40] |= 0x2000;
    const uint16_t fm = regs[BK4819_REG_40];
    radio_init(&cfg);

    /* Each after each, also straight from YSF still transmitting */
    for (enum opmode from : modes)
        for (enum opmode to : modes) {
            INFO("mode " << int(from) << " to " << int(to));
            radio_setOpmode(from);
            radio_enableTx();
            REQUIRE(radioStatus == TX);
            radio_setOpmode(to);
            radio_enableTx();
            REQUIRE(radioStatus == TX);
            REQUIRE(DEVIATION == ((to == OPMODE_YSF) ? 0x160d :
                                  (to == OPMODE_P25) ? 0x15c5 : 0x1582));
            REQUIRE((regs[BK4819_REG_40] & 0xe000) == (fm & 0xe000));
            /* The transmission over: back at once, and in receive */
            radio_disableRtx();
            REQUIRE(DEVIATION == 0x1582);
            radio_enableRx();
            REQUIRE(DEVIATION == 0x1582);
            radio_setOpmode(OPMODE_FM);
            REQUIRE(regs[BK4819_REG_40] == fm);
            radio_enableTx();
            REQUIRE(radioStatus == TX);
            REQUIRE(regs[BK4819_REG_40] == fm);
            radio_disableRtx();
        }
}

TEST_CASE("C62 AM receive: its AGC and demodulator, FM's back after it",
          "[c62][radio]")
{
    static rtxStatus_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.rxFrequency = cfg.txFrequency = 439125000;
    cfg.txPower = 1000;
    cfg.bandwidth = BW_25;
    memset(regs, 0, sizeof(regs));
    bk4819_init(&c62_bk4819);
    regs[BK4819_REG_73] = 0x4000; /* Bits of others: kept */
    radio_init(&cfg);
    radio_setOpmode(OPMODE_FM);
    radio_enableRx();
    radio_enableAfOutput();

    auto af = [] { return (regs[BK4819_REG_47] >> 8) & 0xf; };
    auto isFm = [&] {
        return regs[BK4819_REG_14] == 0x0019 && regs[BK4819_REG_49] == 0x2a38
            && regs[BK4819_REG_73] == 0x4000;
    };
    auto isAm = [&] {
        return regs[BK4819_REG_14] == 0 && regs[BK4819_REG_49] == 0x1920
            && regs[BK4819_REG_73] == 0x4010;
    };
    REQUIRE(isFm());
    REQUIRE(af() == BK4819_AF_TYPE_FM);

    for (int i = 0; i < 2; i++) {
        /* Switched while it is heard, then a mode change out of it */
        cfg.am = 1;
        radio_updateConfiguration();
        REQUIRE(isAm());
        REQUIRE(af() == BK4819_AF_TYPE_AM);
        REQUIRE((regs[BK4819_REG_43] & 0x30) == 0x20);
        /* No transmitting, whatever the caller thinks */
        radio_enableTx();
        REQUIRE(radioStatus == RX);
        if (i == 0) {
            cfg.am = 0;
            radio_updateConfiguration();
        } else {
            cfg.am = 0;
            radio_setOpmode(OPMODE_DMR);
            radio_enableRx();
        }
        REQUIRE(isFm());
    }
}

TEST_CASE("C62 scan look: tunes around, then receives as before",
          "[c62][radio]")
{
    static rtxStatus_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.rxFrequency = cfg.txFrequency = 439125000;
    cfg.bandwidth = BW_25;
    bk4819_init(&c62_bk4819);
    radio_init(&cfg);

    for (enum opmode mode : { OPMODE_FM, OPMODE_M17, OPMODE_DMR }) {
        INFO("mode " << int(mode));
        radio_setOpmode(mode);
        radio_enableRx();
        uint16_t before[128];
        memcpy(before, regs, sizeof(before));

        radio_scanLookStart();
        radio_scanLookTune(462562500, true);
        REQUIRE((((uint32_t)regs[BK4819_REG_39] << 16) | regs[BK4819_REG_38])
                == 46256250);
        REQUIRE((regs[BK4819_REG_43] & 0x30) == 0x20);
        /* The other band, a narrow channel */
        radio_scanLookTune(155000000, false);
        REQUIRE((regs[BK4819_REG_43] & 0x30) == 0x00);
        REQUIRE(lookVhf);

        radio_scanLookStop();
        REQUIRE(memcmp(before, regs, sizeof(before)) == 0);

        /* The VFO scan's sweep: the widest filter, then the narrow one, over
         * the 16 bits of REG_38 and to the other band */
        radio_scanLookStart();
        for (uint32_t hz : { 458740000u, 458752500u, 458765000u, 155000000u,
                             462562500u }) {
            for (bool coarse : { true, false }) {
                INFO("Hz " << hz << " coarse " << coarse);
                radio_scanSweepTune(hz, coarse);
                REQUIRE((((uint32_t)regs[BK4819_REG_39] << 16)
                         | regs[BK4819_REG_38]) == hz / 10);
                REQUIRE((regs[BK4819_REG_43] == 0x7e28) == coarse);
                REQUIRE(lookVhf == (hz < 200000000u));
            }
        }
        radio_scanSweepTune(462562500, true);
        radio_scanLookStop();
        REQUIRE(memcmp(before, regs, sizeof(before)) == 0);
        radio_disableRtx();
    }
}
