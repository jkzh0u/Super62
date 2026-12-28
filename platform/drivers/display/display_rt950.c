/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * ST7789 of the Radtel RT-950 Pro, 240 x 320, on an 8 bit parallel bus: the
 * data on PD8 to PD15. The other pins of port D are keys: only the bus's own
 * bits are ever written.
 */

#include "interfaces/display.h"
#include "interfaces/delays.h"
#include "core/graphics_scaled.h"
#include "drivers/GPIO/gpio_at32.h"
#include "at32f403a.h"

#define PORT GPIO_PORT(3)
#define WR (1u << 0)
#define CS (1u << 1)
#define RST (1u << 2)
#define DC (1u << 3)

static inline void wait(uint32_t turns)
{
    while (turns-- > 0)
        __asm__ volatile("nop");
}

/*
 * One byte, a whole bus cycle of its own: D/C, CS low, WR low, the byte, WR
 * high, CS high, each step read back and waited for, in about a microsecond.
 * This is the cycle of the only build that has shown a picture on a real
 * radio (a tester's). Faster ones, CS held over a whole transfer, left the
 * screen dark: which of the differences did it is not known. The waits are
 * turns of wait()'s loop at 240 MHz.
 */
static void put(uint32_t dc, uint8_t byte)
{
    PORT->scr = dc ? DC : DC << 16;
    PORT->scr = CS << 16;
    (void)PORT->odt;
    wait(4);
    PORT->scr = WR << 16;
    (void)PORT->odt;
    wait(12);
    PORT->scr = ((uint32_t)byte << 8) | ((uint32_t)(uint8_t)~byte << 24);
    (void)PORT->odt;
    wait(20);
    PORT->scr = WR; /* The panel reads the byte as WR goes high */
    (void)PORT->odt;
    wait(24);
    PORT->scr = CS;
}

static void command(uint8_t cmd, const uint8_t *args, size_t n)
{
    put(0, cmd);
    while (n-- > 0)
        put(1, *args++);
}

static void window(uint16_t y, uint16_t rows)
{
    const uint8_t cols[] = { 0, 0, (GFX_SCALED_WIDTH - 1) >> 8,
                             (GFX_SCALED_WIDTH - 1) & 0xff };
    uint16_t end = (uint16_t)(y + rows - 1);
    const uint8_t range[] = { (uint8_t)(y >> 8), (uint8_t)y,
                              (uint8_t)(end >> 8), (uint8_t)end };
    command(0x2A, cols, sizeof(cols));
    command(0x2B, range, sizeof(range));
}

void display_sendBand(uint16_t y, uint16_t rows, const uint16_t *pixels)
{
    window(y, rows);
    put(0, 0x2C);
    for (size_t n = (size_t)rows * GFX_SCALED_WIDTH; n > 0; n--) {
        put(1, *pixels >> 8);
        put(1, *pixels++ & 0xff);
    }
}

/*
 * The panel's start-up as Radtel's firmware V0.30 sends it: command, number of
 * bytes, bytes. Sleep out; porches, gate and supply voltages; the two gamma
 * curves; which way is up (0x36), 16 bits a pixel, inverted colours. A radio
 * stayed dark without the voltage and gamma settings.
 */
static const uint8_t startup[] = {
    0x11, 0,
    0xB2, 5, 0x05, 0x05, 0x00, 0x33, 0x33,
    0xB7, 1, 0x35,
    0xC0, 1, 0x2C,
    0xC2, 1, 0x01,
    0xC3, 1, 0x0F,
    0xC4, 1, 0x20,
    0xC6, 1, 0x11,
    0xD0, 2, 0xA4, 0xA1,
    0xE8, 1, 0x03,
    0xE9, 3, 0x09, 0x09, 0x08,
    0xBB, 1, 0x3F,
    0xE0, 14, 0xD0, 0x05, 0x09, 0x09, 0x08, 0x14, 0x28, 0x33, 0x3F, 0x07,
              0x13, 0x14, 0x28, 0x30,
    0xE1, 14, 0xD0, 0x05, 0x09, 0x09, 0x08, 0x03, 0x24, 0x32, 0x32, 0x3B,
              0x14, 0x13, 0x28, 0x2F,
    0x36, 1, 0xC0,
    0x3A, 1, 0x05,
    0x21, 0,
};

void display_init()
{
    /* Dark until the first frame is there */
    gpioDev_setMode(&GpioC, 6, ALTERNATE);
    gpioDev_setMode(&GpioB, 3, ALTERNATE);
    TMR8->div = 119; /* 1 MHz */
    TMR8->pr = 999;
    TMR8->c1dt = 0;
    TMR8->cm1 = 6u << 4;
    TMR8->cctrl = 1u;
    TMR8->brk = 1u << 15;
    TMR8->swevt = 1;
    TMR8->ctrl1 = 1;
    TMR2->div = 119;
    TMR2->pr = 999;
    TMR2->c2dt = 0;
    TMR2->cm1 = 6u << 12;
    TMR2->cctrl = 1u << 4;
    TMR2->swevt = 1;
    TMR2->ctrl1 = 1;

    PORT->scr = WR | CS | RST | DC;
    for (uint8_t pin = 0; pin < 16; pin++) {
        if (pin < 4 || pin > 7)
            gpioDev_setMode(&GpioD, pin, OUTPUT);
    }

    PORT->scr = RST << 16;
    delayMs(10);
    PORT->scr = RST;
    delayMs(120);
    for (size_t i = 0; i < sizeof(startup);) {
        const uint8_t cmd = startup[i++], n = startup[i++];
        command(cmd, &startup[i], n);
        i += n;
        if (cmd == 0x11)
            delayMs(120); /* Out of sleep */
    }

    command(0x29, NULL, 0); /* On */
    delayMs(20);

    window(0, GFX_SCALED_HEIGHT);
    put(0, 0x2C);
    for (size_t n = 2u * GFX_SCALED_WIDTH * GFX_SCALED_HEIGHT; n > 0; n--)
        put(1, 0);
    gfxScaled_invalidate();
    /* Lit from here: a radio whose screen stays unlit did not get this far,
     * one that glows black got here and its panel ignored what it was sent */
    display_setBacklightLevel(50);
}

void display_terminate()
{
    display_setBacklightLevel(0);
    command(0x28, NULL, 0);
}

/* graphics.c sends bands (display_sendBand()), not a framebuffer */
void display_renderRows(uint8_t startRow, uint8_t endRow, void *fb)
{
    (void)startRow;
    (void)endRow;
    (void)fb;
}

void display_render(void *fb)
{
    (void)fb;
}

void display_setContrast(uint8_t contrast)
{
    (void)contrast;
}

void display_setBacklightLevel(uint8_t level)
{
    if (level > 100)
        level = 100;
    TMR8->c1dt = level * 10u;
    /* The keys' light with the screen's, dimmer */
    TMR2->c2dt = level * 5u;
}
