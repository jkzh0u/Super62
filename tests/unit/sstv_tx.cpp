/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Sending a picture: its tones, made into audio and received again by our own
 * receiver, and what PTT does around it.
 */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "core/pictures.h"
#include "core/sstv_tx.h"

static int failed;
#define CHECK(x)                                   \
    do {                                           \
        if (!(x)) {                                \
            printf("line %d: %s\n", __LINE__, #x); \
            failed++;                              \
        }                                          \
    } while (0)

#define ROWS 180

/* A picture of blocks of colour and a ramp of grey */
static uint16_t pixel(int x, int y)
{
    static const uint16_t blocks[4] = { 0xF800, 0x07E0, 0x001F, 0xFFE0 };
    if (y < ROWS / 2)
        return blocks[x / 60];
    const int v = x * 31 / 239;
    return (uint16_t)(v << 11 | (v * 2) << 5 | v);
}

extern "C" bool pictures_row(uint8_t slot, unsigned y, uint16_t rgb[SSTV_WIDTH])
{
    for (int x = 0; x < SSTV_WIDTH; x++)
        rgb[x] = pixel(x, (int)y);
    return slot == 0 && y < ROWS;
}

static struct sstv rx;
static uint16_t shown[SSTV_WIDTH * SSTV_ROWS];

static void send(uint8_t mode, const char *name)
{
    sstv_init(&rx, shown);
    sstvTx_open();
    CHECK(sstvTx_start(0, ROWS, mode));
    double phase = 0;
    uint32_t samples = 0, us = 0;
    for (int i = 0; i < SSTV_RATE / 2; i++)
        sstv_sample(&rx, 0);
    while (sstvTx_sending()) {
        /* The interrupt each 50 us, the thread each 30 ms */
        const uint16_t hz = sstvTx_tone(us);
        if (us % 30000 == 0 || hz == 0)
            sstvTx_pump();
        us += 50;
        while (samples < (uint64_t)us * SSTV_RATE / 1000000) {
            phase += 2 * M_PI * hz / SSTV_RATE;
            sstv_sample(&rx, hz ? 8000 * (float)sin(phase) : 0);
            samples++;
        }
    }
    for (int i = 0; i < SSTV_RATE * 3; i++)
        sstv_sample(&rx, 0);
    CHECK(sstvTx_percent() == 100);
    CHECK(fabs((double)us / 1000 - sstvTx_ms(mode)) < 1);
    CHECK(rx.name != nullptr && rx.name[0] == name[0] && !rx.broken
          && rx.row == rx.rows);

    double sum = 0;
    for (int y = 0; y < rx.rows; y++)
        for (int x = 0; x < SSTV_WIDTH; x++) {
            const uint16_t a = shown[y * SSTV_WIDTH + x];
            const uint16_t b = pixel(x, y * ROWS / rx.rows);
            sum += abs((a >> 11) - (b >> 11)) * 8
                 + abs((a >> 5 & 63) - (b >> 5 & 63)) * 4
                 + abs((a & 31) - (b & 31)) * 8;
        }
    const double off = sum / (3.0 * SSTV_WIDTH * rx.rows);
    printf("%s: %d rows, off by %.1f of 255\n", name, rx.row, off);
    CHECK(off < 14);
    sstvTx_close();
}

int main()
{
    send(SSTV_TX_ROBOT36, "Robot 36");
    send(SSTV_TX_MARTIN1, "Martin 1");

    /* Not without the screen */
    CHECK(!sstvTx_start(0, ROWS, SSTV_TX_ROBOT36));
    CHECK(sstvTx_ptt(true));
    CHECK(!sstvTx_ptt(false));

    /* On it, PTT sends no voice, and stops a send */
    sstvTx_open();
    CHECK(!sstvTx_ptt(true));
    CHECK(!sstvTx_ptt(false));
    CHECK(sstvTx_start(0, ROWS, SSTV_TX_ROBOT36));
    CHECK(!sstvTx_ptt(true));
    CHECK(!sstvTx_sending());
    /* Held as the screen is left: still nothing, until let go */
    sstvTx_close();
    CHECK(!sstvTx_ptt(true));
    CHECK(!sstvTx_ptt(false));
    CHECK(sstvTx_ptt(true));

    puts(failed ? "FAILED" : "passed");
    return failed != 0;
}
