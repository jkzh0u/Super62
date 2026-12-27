/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "at32f403a.h"
#include "core/openrtx.h"
#include "kernel.h"

/** The bootloader hands over with its own clock set-up: start from HICK */
static void clockInit(void)
{
    CRM_CTRL |= 1u << 0; /* HICK, the internal 8 MHz */
    while (!(CRM_CTRL & (1u << 1)))
        ;
    CRM_CFG &= ~3u;
    while (CRM_CFG & (3u << 2))
        ;
    CRM_CTRL &= ~(1u << 24); /* PLL off */

    CRM_CTRL |= 1u << 16; /* HEXT, the 8 MHz crystal */
    while (!(CRM_CTRL & (1u << 17)))
        ;
    /* PLL: HEXT x 30 or x 15; both peripheral buses at 60 MHz, the ADC at a
     * quarter of that */
#if CPU_HZ == 240000000u
    CRM_CFG = 0xA0350000u | (5u << 8) | (5u << 11) | (1u << 14);
#else
    CRM_CFG = 0x80350000u | (4u << 8) | (4u << 11) | (1u << 14);
#endif
    CRM_CTRL |= 1u << 24;
    while (!(CRM_CTRL & (1u << 25)))
        ;
    /* Step the clock up in stages while it switches ("auto step") */
    CRM_MISC2 |= 3u << 4;
    CRM_CFG |= 2u;
    while ((CRM_CFG & (3u << 2)) != (2u << 2))
        ;
    CRM_MISC2 &= ~(3u << 4);
}

static void *openrtxThread(void *arg)
{
    openrtx_init();
    return openrtx_run(arg);
}

int main(void)
{
    clockInit();
    kernel_startTick();
    kernel_start(openrtxThread);
    return 0;
}

/* Where the bootloader looks for the radio's name */
static const char tag1[12] __attribute__((section(".tag1"), used)) =
    { 'R', 'T', '-', '9', '5', '0', ' ', ' ', ' ', ' ', ' ', ' ' };
static const char tag2[12] __attribute__((section(".tag2"), used)) =
    { 'R', 'T', '-', '9', '5', '0', ' ', ' ', ' ', ' ', ' ', ' ' };
