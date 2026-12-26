/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SI4732_H
#define SI4732_H

#include <stdbool.h>
#include <stdint.h>
#include "peripherals/gpio.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Skyworks SI4732 broadcast receiver: FM, and AM from long to short wave, on
 * I2C. As its programming guide (AN332) has it.
 */

struct SI4732 {
    struct gpioPin scl, sda; /**< Open drain, pulled up on the board */
    struct gpioPin reset;    /**< Low: in reset */
};

struct si4732Signal {
    bool station; /**< One is received here, by the chip's own judgement */
    uint8_t rssi; /**< dBuV */
    uint8_t snr;  /**< dB */
};

/**
 * Take the chip out of reset and start it. Takes about 0.6 s, for its
 * crystal.
 *
 * @param am: for AM, else for FM.
 * @return false if it does not answer: it is in reset again.
 */
bool SI4732_start(const struct SI4732 *dev, bool am);

/** Back into reset */
void SI4732_stop(const struct SI4732 *dev);

/**
 * Tune, in the mode it was started in.
 *
 * @param hz: 64 to 108 MHz for FM, 150 kHz to 30 MHz for AM.
 */
void SI4732_tune(const struct SI4732 *dev, bool am, uint32_t hz);

void SI4732_mute(const struct SI4732 *dev, bool mute);

/** @return false if the chip does not answer */
bool SI4732_signal(const struct SI4732 *dev, bool am, struct si4732Signal *s);

/**
 * The chip's part number, 32 for an SI4732, or 0. Starts and stops it if it
 * is in reset.
 */
uint8_t SI4732_part(const struct SI4732 *dev);

#ifdef __cplusplus
}
#endif

#endif /* SI4732_H */
