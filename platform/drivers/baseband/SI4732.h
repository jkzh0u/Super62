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

/** What it receives; the last two need a patch of the chip's own firmware */
enum si4732Mode { SI4732_FM, SI4732_AM, SI4732_LSB, SI4732_USB };

/** That patch: records of 8 bytes, as the chip takes them. NULL if none. */
struct si4732Patch {
    const uint8_t *data;
    uint32_t len;
};

struct si4732Signal {
    bool station; /**< One is received here, by the chip's own judgement */
    uint8_t rssi; /**< dBuV */
    uint8_t snr;  /**< dB */
};

/**
 * Take the chip out of reset and start it. Takes about 0.6 s, for its
 * crystal, and for a sideband about 3 s, for the patch.
 *
 * @param patch: for a sideband only.
 * @return false if it does not answer: it is in reset again.
 */
bool SI4732_start(const struct SI4732 *dev, enum si4732Mode mode,
                  const struct si4732Patch *patch);

/** Back into reset */
void SI4732_stop(const struct SI4732 *dev);

/**
 * Tune, in the mode it was started in; from one sideband to the other needs
 * no start.
 *
 * @param hz: 64 to 108 MHz for FM, 150 kHz to 30 MHz for the others.
 */
void SI4732_tune(const struct SI4732 *dev, enum si4732Mode mode, uint32_t hz);

/** A sideband: move by this many Hz from where it was tuned, 16383 at most
 * either way, without a break in the sound. */
void SI4732_shift(const struct SI4732 *dev, int16_t hz);

void SI4732_mute(const struct SI4732 *dev, bool mute);

/** @return false if the chip does not answer */
bool SI4732_signal(const struct SI4732 *dev, enum si4732Mode mode,
                   struct si4732Signal *s);

/**
 * The chip's part number, 32 for an SI4732, or 0. Starts and stops it if it
 * is in reset.
 */
uint8_t SI4732_part(const struct SI4732 *dev);

#ifdef __cplusplus
}
#endif

#endif /* SI4732_H */
