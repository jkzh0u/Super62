/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/keyboard.h"
#include "interfaces/delays.h"
#include "hwconfig.h"

/*
 * The keypad: rows driven low in turn on PC0 to PC3, and one that is always
 * at ground; columns on PD7 to PD4. The C62 has fewer keys: green is MENU
 * and red is BACK. V/M does what red does on the main screen, A/B/C is the
 * C62's P1. Of the side keys the upper is the C62's side key and the lower
 * its P2.
 */
static const uint32_t groundRow[4] = { KEY_1, KEY_4, KEY_7, KEY_STAR };
static const uint32_t matrix[4][4] = {
    { KEY_ENTER, KEY_F1, KEY_ESC, KEY_ESC },
    { KEY_3, KEY_6, KEY_9, KEY_HASH },
    { KEY_2, KEY_5, KEY_8, KEY_0 },
    { KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT },
};

static const struct gpioPin side1 = { &GpioE, 5 };
static const struct gpioPin side2 = { &GpioA, 12 };

/* From the computer (pclink_rt950.c): keys held until a tick, and turns */
static volatile uint32_t remoteKeys;
static volatile long long remoteUntil;
static volatile int remoteTurns;

void rt950_pressKeys(uint32_t keys, uint32_t ms)
{
    remoteKeys = 0;
    remoteUntil = getTick() + ms;
    remoteKeys = keys;
}

bool rt950_keysRemote(void)
{
    /* A second past the press: it may wait to be handled */
    return remoteUntil != 0 && getTick() < remoteUntil + 1000;
}

void rt950_turnKnob(int turns)
{
    remoteTurns = turns;
}

void kbd_init()
{
    for (uint8_t i = 0; i < 4; i++) {
        gpioDev_set(&GpioC, i);
        gpioDev_setMode(&GpioC, i, OPEN_DRAIN);
        gpioDev_setMode(&GpioD, 4 + i, INPUT_PULL_UP);
    }
    gpioPin_setMode(&side1, INPUT_PULL_UP);
    gpioPin_setMode(&side2, INPUT_PULL_UP);
}

void kbd_terminate()
{
}

/* The columns that are low, column 0 (PD7) in bit 0 */
static uint8_t columns(void)
{
    uint8_t low = 0;
    /* The pull-ups are weak: 3 us left a key in the row driven before */
    delayUs(20);
    for (uint8_t c = 0; c < 4; c++)
        low |= gpioDev_read(&GpioD, 7 - c) ? 0 : (1u << c);
    return low;
}

keyboard_t kbd_getKeys()
{
    keyboard_t keys = 0;

    /* With no row driven only the ground row's keys pull a column low; they
     * hide the others in their column */
    uint8_t ground = columns();
    for (uint8_t c = 0; c < 4; c++) {
        if (ground & (1u << c))
            keys |= groundRow[c];
    }
    for (uint8_t r = 0; r < 4; r++) {
        gpioDev_clear(&GpioC, r);
        uint8_t low = columns() & (uint8_t)~ground;
        gpioDev_set(&GpioC, r);
        for (uint8_t c = 0; c < 4; c++) {
            if (low & (1u << c))
                keys |= matrix[r][c];
        }
    }

    if (!gpioPin_read(&side1))
        keys |= KEY_MONI;
    if (!gpioPin_read(&side2))
        keys |= KEY_F2;

    if (remoteKeys != 0) {
        if (getTick() < remoteUntil)
            keys |= remoteKeys;
        else
            remoteKeys = 0;
    }

    /* A detent of the knob is a key pressed for one scan, then released */
    static int turns;
    static bool shown;
    turns += rt950_knobTurns() + remoteTurns;
    remoteTurns = 0;
    if (shown) {
        shown = false;
    } else if (turns != 0) {
        keys |= (turns > 0) ? KNOB_RIGHT : KNOB_LEFT;
        turns += (turns > 0) ? -1 : 1;
        shown = true;
    }
    return keys;
}
