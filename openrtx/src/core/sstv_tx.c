/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/sstv_tx.h"

#ifdef CONFIG_SSTV_TX
#include <string.h>
#include "core/pictures.h"

/* The two rows: in the RAM of lists only the UI uses, none of them on the
 * screen a picture is sent from */
#ifdef CONFIG_UI_SCRATCH_SECTION
#define ROWS_RAM CONFIG_UI_SCRATCH_SECTION("sstvtx")
#else
#define ROWS_RAM
#endif

/* Calibration header: leader, break, leader, start, 7 bits, parity, stop */
#define LEADER_US 300000u
#define BREAK_US 10000u
#define BIT_US 30000u
#define HEADER_US (2 * LEADER_US + BREAK_US + 10 * BIT_US)

#define SYNC 1200
#define BLACK 1500

#define NO_ROW 0xFF

static const struct {
    char name[9];
    uint8_t vis;
    uint16_t lines;
    uint32_t line; /* us */
} modes[SSTV_TX_MODES] = {
    { "Robot 36", 8, 240, 150000 },
    { "Martin 1", 44, 256, 446446 },
};

static uint16_t rows[2][SSTV_WIDTH] ROWS_RAM;
/* Which row of the picture is in each */
static volatile uint8_t have[2];
static volatile bool open, sending, held;
static volatile uint32_t now; /* us, as the interrupt has got */
static const char *volatile result;
static uint8_t slot, height, mode;

const char *sstvTx_name(uint8_t m)
{
    return modes[m % SSTV_TX_MODES].name;
}

uint32_t sstvTx_ms(uint8_t m)
{
    m %= SSTV_TX_MODES;
    return (HEADER_US + modes[m].lines * modes[m].line) / 1000;
}

void sstvTx_open(void)
{
    sending = false;
    result = NULL;
    open = true;
}

void sstvTx_close(void)
{
    sending = false;
    open = false;
}

bool sstvTx_start(uint8_t s, uint8_t h, uint8_t m)
{
    if (!open || sending || h == 0 || h > SSTV_ROWS || m >= SSTV_TX_MODES)
        return false;
    slot = s;
    height = h;
    mode = m;
    now = 0;
    have[0] = have[1] = NO_ROW;
    result = NULL;
    sending = true;
    return true;
}

void sstvTx_stop(const char *why)
{
    if (!sending)
        return;
    sending = false;
    result = why;
}

bool sstvTx_sending(void)
{
    return sending;
}

const char *sstvTx_result(void)
{
    return result;
}

uint8_t sstvTx_percent(void)
{
    const uint32_t p = now / (sstvTx_ms(mode) * 10);
    return (uint8_t)(p > 100 ? 100 : p);
}

bool sstvTx_ptt(bool ptt)
{
    if (open && ptt)
        sstvTx_stop("Stopped");
    if (open)
        held = true;
    else if (!ptt)
        held = false;
    return ptt && !held;
}

/** The row of the picture that a line shows */
static unsigned rowOf(unsigned line)
{
    return line * height / modes[mode].lines;
}

static unsigned lineAt(uint32_t us)
{
    return (us < HEADER_US) ? 0 : (us - HEADER_US) / modes[mode].line;
}

void sstvTx_pump(void)
{
    if (!sending)
        return;
    if (now >= HEADER_US + modes[mode].lines * modes[mode].line) {
        sstvTx_stop("Sent");
        return;
    }
    /* This line's row and the next one: each has its place by its number's
     * last bit, so the one being sent is never written over */
    unsigned row = rowOf(lineAt(now));
    for (unsigned i = 0; i < 2 && row < height; i++, row++) {
        const unsigned at = row & 1;
        if (have[at] == row)
            continue;
        have[at] = NO_ROW;
        __sync_synchronize();
        if (!pictures_row(slot, row, rows[at])) {
            sstvTx_stop("Picture can't be read");
            return;
        }
        __sync_synchronize();
        have[at] = (uint8_t)row;
    }
}

/** The header's tone */
static uint16_t header(uint32_t us)
{
    if (us < LEADER_US)
        return 1900;
    if (us < LEADER_US + BREAK_US)
        return SYNC;
    if (us < 2 * LEADER_US + BREAK_US)
        return 1900;
    const unsigned bit = (us - 2 * LEADER_US - BREAK_US) / BIT_US;
    if (bit == 0 || bit == 9)
        return SYNC;
    const unsigned code = modes[mode].vis;
    /* Low first; the eighth makes the number of ones even */
    const unsigned one = (bit <= 7) ? code >> (bit - 1) & 1
                                    : __builtin_popcount(code) & 1;
    return one ? 1100 : 1300;
}

enum part { RED, GREEN, BLUE, LUMA, DIFF_RED, DIFF_BLUE };

/** A pixel's tone, `us` into `length` of one part of a line */
static uint16_t scan(const uint16_t *row, enum part part, uint32_t us,
                     uint32_t length)
{
    if (row == NULL)
        return BLACK;
    const uint16_t p = row[us * SSTV_WIDTH / length];
    const int r = (p >> 11) * 255 / 31, g = (p >> 5 & 63) * 255 / 63,
              b = (p & 31) * 255 / 31;
    const int y = (77 * r + 150 * g + 29 * b) >> 8;
    int v = 0;
    switch (part) {
        case RED:
            v = r;
            break;
        case GREEN:
            v = g;
            break;
        case BLUE:
            v = b;
            break;
        case LUMA:
            v = y;
            break;
        case DIFF_RED:
            v = 128 + (r - y) * 731 / 1024; /* / 1.402 */
            break;
        case DIFF_BLUE:
            v = 128 + (b - y) * 578 / 1024; /* / 1.772 */
            break;
    }
    v = (v < 0) ? 0 : (v > 255) ? 255 : v;
    return (uint16_t)(BLACK + v * 800 / 255);
}

uint16_t sstvTx_tone(uint32_t us)
{
    if (!sending)
        return 0;
    now = us;
    if (us < HEADER_US)
        return header(us);
    const unsigned line = lineAt(us);
    if (line >= modes[mode].lines)
        return 0;
    uint32_t t = (us - HEADER_US) % modes[mode].line;
    const unsigned want = rowOf(line);
    const uint16_t *row = (have[want & 1] == want) ? rows[want & 1] : NULL;

    if (mode == SSTV_TX_MARTIN1) {
        /* Sync, porch, then green, blue and red with a gap after each */
        if (t < 4862)
            return SYNC;
        if (t < 4862 + 572)
            return BLACK;
        t -= 4862 + 572;
        const unsigned n = t / (146432 + 572);
        t %= 146432 + 572;
        static const uint8_t order[3] = { GREEN, BLUE, RED };
        return (n > 2 || t >= 146432) ?
                   BLACK :
                   scan(row, (enum part)order[n], t, 146432);
    }

    /* Robot 36: sync, porch, brightness, then one colour difference, the
     * other on the next line */
    if (t < 9000)
        return SYNC;
    if (t < 12000)
        return BLACK;
    if (t < 100000)
        return scan(row, LUMA, t - 12000, 88000);
    if (t < 104500)
        return (line & 1) ? 2300 : BLACK;
    if (t < 106000)
        return 1900;
    return scan(row, (line & 1) ? DIFF_BLUE : DIFF_RED, t - 106000, 44000);
}
#endif
