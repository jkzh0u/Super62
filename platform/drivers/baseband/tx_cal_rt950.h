/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TX_CAL_RT950_H
#define TX_CAL_RT950_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * What the RT-950 Pro's factory measured on each radio, kept in the sector at
 * 0x00F000 of its SPI flash, and whether it may transmit on a frequency. It
 * is only ever read. Nothing here has a value of its own to fall back on: a
 * radio whose sector makes no sense does not transmit.
 */

#define TX_CAL_BASE 0x00F000u

enum txLevel { TX_HIGH, TX_MID, TX_LOW };

enum txRefusal {
    TX_ALLOWED,
    TX_OUT_OF_BAND, /**< Not a band this firmware transmits in */
    TX_EMERGENCY,   /**< A distress frequency */
    TX_NOT_ENABLED, /**< Outside what the factory opened on this radio */
    TX_NO_CAL,      /**< The sector is blank or makes no sense there */
};

struct txCal {
    uint8_t drive;   /**< Of the amplifier, 1 to 254 (DAC channel 2) */
    uint8_t ctcss;   /**< Level of a CTCSS tone, 0 to 127 */
    uint8_t dcs;     /**< Level of a DCS code, 0 to 127 */
    enum txLevel level; /**< The level it is for: 1.25 m is always low */
};

/** Read `len` bytes of the SPI flash. @return false if it failed. */
typedef bool (*txCalRead)(uint32_t address, void *data, size_t len);

/** Bands this firmware transmits in, whatever the radio's calibration says */
bool txCal_inBand(uint32_t hz);

/** The level nearest to a power, mW */
enum txLevel txCal_level(uint32_t mW);

/**
 * May the radio transmit there, and with what?
 *
 * @param out: filled in when it may.
 */
enum txRefusal txCal_get(txCalRead read, uint32_t hz, enum txLevel level,
                         struct txCal *out);

/** The factory's correction of the crystal; 0 if there is none */
int16_t txCal_trim(txCalRead read);

/** A frequency in the chips' steps of 10 Hz, corrected */
uint32_t txCal_steps(uint32_t hz, int16_t trim);

#ifdef __cplusplus
}
#endif

#endif /* TX_CAL_RT950_H */
