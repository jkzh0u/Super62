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
#define AM_CHANNEL_FILTER 0x3102
#define RX_VOLUME 0x4000
#define RX_HARD_MUTE 0x4001

#define CTS 0x80 /* Of the status byte: ready for a command */
#define ERR 0x40

/* ---- I2C, about 100 kHz ---- */

static void half(void)
{
    delayUs(4);
}

static void start(const struct SI4732 *d)
{
    gpioPin_set(&d->sda);
    gpioPin_set(&d->scl);
    half();
    gpioPin_clear(&d->sda);
    half();
    gpioPin_clear(&d->scl);
}

static void stop(const struct SI4732 *d)
{
    gpioPin_clear(&d->sda);
    half();
    gpioPin_set(&d->scl);
    half();
    gpioPin_set(&d->sda);
    half();
}

/** One bit each way */
static bool bit(const struct SI4732 *d, bool out)
{
    if (out)
        gpioPin_set(&d->sda);
    else
        gpioPin_clear(&d->sda);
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

bool SI4732_start(const struct SI4732 *dev, bool am)
{
    uint8_t status;
    /* On its crystal, sound on its analog outputs */
    const uint8_t up[] = { POWER_UP, (uint8_t)(0x10 | (am ? 1 : 0)), 0x05 };

    gpioPin_set(&dev->scl);
    gpioPin_set(&dev->sda);
    gpioPin_setMode(&dev->scl, OPEN_DRAIN);
    gpioPin_setMode(&dev->sda, OPEN_DRAIN);
    gpioPin_clear(&dev->reset);
    sleepFor(0, 10);
    gpioPin_set(&dev->reset);
    sleepFor(0, 10);
    if (!command(dev, up, sizeof(up), &status, 1)) {
        SI4732_stop(dev);
        return false;
    }
    sleepFor(0, 500); /* Its crystal settles */
    setProperty(dev, RX_VOLUME, 50); /* Of 63; the knob comes after it */
    if (am)
        setProperty(dev, AM_CHANNEL_FILTER, 1); /* 4 kHz */
    return true;
}

void SI4732_stop(const struct SI4732 *dev)
{
    gpioPin_clear(&dev->reset);
}

void SI4732_tune(const struct SI4732 *dev, bool am, uint32_t hz)
{
    /* FM in 10 kHz, AM in 1 kHz; the antenna's capacitor by itself, but 1
     * for short wave */
    const uint16_t f = (uint16_t)(am ? hz / 1000 : hz / 10000);
    const uint8_t cmd[] = { (uint8_t)(TUNE_FREQ + (am ? FOR_AM : 0)), 0,
                            (uint8_t)(f >> 8), (uint8_t)f, 0,
                            (am && hz >= 2300000) ? 1 : 0 };
    uint8_t status;
    command(dev, cmd, am ? 6 : 5, &status, 1);
}

void SI4732_mute(const struct SI4732 *dev, bool mute)
{
    setProperty(dev, RX_HARD_MUTE, mute ? 3 : 0);
}

bool SI4732_signal(const struct SI4732 *dev, bool am, struct si4732Signal *s)
{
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
    if (off && !SI4732_start(dev, false))
        return 0;
    if (!command(dev, cmd, 1, a, sizeof(a)))
        a[1] = 0;
    if (off)
        SI4732_stop(dev);
    return a[1];
}
