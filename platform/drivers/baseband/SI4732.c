/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stddef.h>
#include "SI4732.h"
#include "interfaces/delays.h"

#define ADDRESS 0x11 /* With its SEN pin low */

/* Commands; those for AM are 0x20 above FM's */
#define POWER_UP 0x01
#define GET_REV 0x10
#define SET_PROPERTY 0x12
#define TUNE_FREQ 0x20
#define RSQ_STATUS 0x23
#define FOR_AM 0x20

/* Properties */
#define SSB_BFO 0x0100
#define SSB_MODE 0x0101
#define AM_CHANNEL_FILTER 0x3102
#define AM_AVC_MAX_GAIN 0x3103
#define AM_SOFT_MUTE_MAX_ATTENUATION 0x3302
#define RX_VOLUME 0x4000
#define RX_HARD_MUTE 0x4001

#define CTS 0x80 /* Of the status byte: ready for a command */
#define ERR 0x40

/* ---- I2C, about 100 kHz; faster for the patch, but never less than the 1.3 us
 * low that the chip wants ---- */

static uint8_t halfUs = 4;

static void half(void)
{
    delayUs(halfUs);
}

/*
 * The data line: driven low, or let go with the MCU's own pull-up, as the
 * Ferrite project's driver has it on this board. Open drain has no pull-up
 * here, and nothing says the board has one. The clock is the MCU's alone and
 * is driven both ways.
 */
static void data(const struct SI4732 *d, bool high)
{
    if (high) {
        gpioPin_setMode(&d->sda, INPUT_PULL_UP);
    } else {
        gpioPin_clear(&d->sda);
        gpioPin_setMode(&d->sda, OUTPUT);
    }
}

static void start(const struct SI4732 *d)
{
    data(d, true);
    gpioPin_set(&d->scl);
    half();
    data(d, false);
    half();
    gpioPin_clear(&d->scl);
}

static void stop(const struct SI4732 *d)
{
    data(d, false);
    half();
    gpioPin_set(&d->scl);
    half();
    data(d, true);
    half();
}

/** One bit each way */
static bool bit(const struct SI4732 *d, bool out)
{
    data(d, out);
    half();
    gpioPin_set(&d->scl);
    half();
    bool in = gpioPin_read(&d->sda);
    gpioPin_clear(&d->scl);
    return in;
}

/** @return true if it was acknowledged */
static bool put(const struct SI4732 *d, uint8_t byte)
{
    for (int i = 7; i >= 0; i--)
        bit(d, (byte >> i) & 1);
    return !bit(d, true);
}

static uint8_t get(const struct SI4732 *d, bool last)
{
    uint8_t byte = 0;
    for (int i = 0; i < 8; i++)
        byte = (uint8_t)(byte << 1 | (bit(d, true) ? 1 : 0));
    bit(d, last);
    return byte;
}

static bool readBytes(const struct SI4732 *d, uint8_t *buf, size_t n)
{
    start(d);
    bool ok = put(d, ADDRESS << 1 | 1);
    for (size_t i = 0; ok && i < n; i++)
        buf[i] = get(d, i + 1 == n);
    stop(d);
    return ok;
}

/* ---- Commands ---- */

/**
 * Send a command, wait until it is done and read its answer.
 *
 * @param n: bytes of the command.
 * @param len: bytes of the answer, the status first; at least 1.
 */
static bool command(const struct SI4732 *d, const uint8_t *cmd, size_t n,
                    uint8_t *answer, size_t len)
{
    start(d);
    bool ok = put(d, ADDRESS << 1);
    for (size_t i = 0; ok && i < n; i++)
        ok = put(d, cmd[i]);
    stop(d);
    if (!ok)
        return false;
    for (int tries = 0; tries < 100; tries++) {
        if (readBytes(d, answer, 1) && (answer[0] & CTS)) {
            if (answer[0] & ERR)
                return false;
            return len == 1 || readBytes(d, answer, len);
        }
        sleepFor(0, 1);
    }
    return false;
}

static bool setProperty(const struct SI4732 *d, uint16_t property,
                        uint16_t value)
{
    const uint8_t cmd[] = { SET_PROPERTY,          0,
                            (uint8_t)(property >> 8), (uint8_t)property,
                            (uint8_t)(value >> 8), (uint8_t)value };
    uint8_t status;
    bool ok = command(d, cmd, sizeof(cmd), &status, 1);
    sleepFor(0, 10); /* The guide's time for it to take effect */
    return ok;
}

/** @return false if the chip did not take all of it */
static bool sendPatch(const struct SI4732 *d, const struct si4732Patch *patch)
{
    uint8_t status;
    bool ok = patch->data != NULL && patch->len != 0;
    halfUs = 3;
    for (uint32_t at = 0; ok && at + 8 <= patch->len; at += 8) {
        ok = command(d, patch->data + at, 8, &status, 1);
        /* The screen and the keys need some time too */
        if (at % 32 == 24)
            sleepFor(0, 1);
    }
    halfUs = 4;
    return ok;
}

bool SI4732_start(const struct SI4732 *dev, enum si4732Mode mode,
                  const struct si4732Patch *patch)
{
    uint8_t status;
    const bool sideband = mode >= SI4732_LSB;
    /* On its crystal, sound on its analog outputs, a patch to follow or not */
    const uint8_t up[] = { POWER_UP,
                           (uint8_t)(0x10 | (sideband ? 0x20 : 0)
                                     | (mode != SI4732_FM ? 1 : 0)),
                           0x05 };

    gpioPin_set(&dev->scl);
    gpioPin_setMode(&dev->scl, OUTPUT);
    data(dev, true);
    gpioPin_clear(&dev->reset);
    gpioPin_setMode(&dev->reset, OUTPUT);
    sleepFor(0, 10);
    gpioPin_set(&dev->reset);
    sleepFor(0, 10);
    if (!command(dev, up, sizeof(up), &status, 1)
        || (sideband && !sendPatch(dev, patch))) {
        SI4732_stop(dev);
        return false;
    }
    sleepFor(0, 500); /* Its crystal settles */
    setProperty(dev, RX_VOLUME, 50); /* Of 63; the knob comes after it */
    if (mode == SI4732_AM)
        setProperty(dev, AM_CHANNEL_FILTER, 1); /* 4 kHz */
    if (sideband) {
        /* 3 kHz of sound, all below it; its volume control on, its
         * frequency control off */
        setProperty(dev, SSB_MODE, 0x9012);
        setProperty(dev, AM_AVC_MAX_GAIN, 0x7800);
        /* Speech has pauses: not muted in them */
        setProperty(dev, AM_SOFT_MUTE_MAX_ATTENUATION, 0);
    }
    return true;
}

void SI4732_stop(const struct SI4732 *dev)
{
    gpioPin_clear(&dev->reset);
}

void SI4732_tune(const struct SI4732 *dev, enum si4732Mode mode, uint32_t hz)
{
    const bool am = mode != SI4732_FM;
    const uint8_t side = (mode == SI4732_LSB) ? 0x40
                       : (mode == SI4732_USB) ? 0x80 : 0;
    /* FM in 10 kHz, AM in 1 kHz; the antenna's capacitor by itself, but 1
     * for short wave */
    const uint16_t f = (uint16_t)(am ? hz / 1000 : hz / 10000);
    const uint8_t cmd[] = { (uint8_t)(TUNE_FREQ + (am ? FOR_AM : 0)), side,
                            (uint8_t)(f >> 8), (uint8_t)f, 0,
                            (am && hz >= 2300000) ? 1 : 0 };
    uint8_t status;
    command(dev, cmd, am ? 6 : 5, &status, 1);
}

void SI4732_shift(const struct SI4732 *dev, int16_t hz)
{
    /* It hears that much below where it is tuned */
    setProperty(dev, SSB_BFO, (uint16_t)-hz);
}

void SI4732_mute(const struct SI4732 *dev, bool mute)
{
    setProperty(dev, RX_HARD_MUTE, mute ? 3 : 0);
}

bool SI4732_signal(const struct SI4732 *dev, enum si4732Mode mode,
                   struct si4732Signal *s)
{
    const bool am = mode != SI4732_FM;
    const uint8_t cmd[] = { (uint8_t)(RSQ_STATUS + (am ? FOR_AM : 0)), 1 };
    uint8_t a[6] = { 0 };
    bool ok = command(dev, cmd, sizeof(cmd), a, sizeof(a));
    s->station = ok && (a[2] & 1);
    s->rssi = ok ? a[4] : 0;
    s->snr = ok ? a[5] : 0;
    return ok;
}

uint8_t SI4732_part(const struct SI4732 *dev)
{
    const uint8_t cmd[] = { GET_REV };
    uint8_t a[2] = { 0 };
    const bool off = !gpioPin_read(&dev->reset);
    if (off && !SI4732_start(dev, SI4732_FM, NULL))
        return 0;
    if (!command(dev, cmd, 1, a, sizeof(a)))
        a[1] = 0;
    if (off)
        SI4732_stop(dev);
    return a[1];
}
