/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Menu > Tools > Fox hunt (CONFIG_FOX_HUNT), on a tall screen: for walking
 * towards a hidden transmitter on the main screen's frequency. The signal
 * very large, its peak, and how it went over the last half minute.
 *
 * The radio is tuned by _ui_weatherTick(), which keeps the channel as it is
 * and the transmitter off; leaving this screen puts all back.
 */

#include "hwconfig.h"

#ifdef CONFIG_FOX_HUNT
#include <stdio.h>
#include <string.h>
#include "core/fm_data.h"
#include "core/input.h"
#include "core/utils.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "ui/ui_tall.h"

/* A reading each 125 ms: the graph's 224 points are 28 s */
#define FOX_MS 125
#define FOX_POINTS 224
#define FOX_STEP_HZ 5000
#define FOX_STEPS 20  /* To either side */
#define FOX_GAINS 3   /* Full, less, least */
#define FOX_SETTLE 3  /* Readings not believed after retuning */
#define FOX_SPAN_DB 12 /* The graph's least: small changes show */

#define BLOCK_Y 29
#define BLOCK_H 150
#define GRAPH_Y 229
#define GRAPH_H 60

/* dBm + 160, the last one at the end. In the RAM of lists only the UI fills
 * in and reads at once */
static uint8_t points[FOX_POINTS] CONFIG_UI_SCRATCH_SECTION("fox");

static struct {
    long long at;
    int16_t rssi, peak;
    uint8_t len;   /* Points kept */
    uint8_t wait;
    int8_t steps;  /* Off frequency */
    uint8_t gain;
    bool sound, beeping;
    uint8_t lo, hi; /* The graph's ends, as points are */
} fox;

/** Start over: readings from before don't compare */
static void clear(bool graph)
{
    fox.peak = -160;
    fox.wait = FOX_SETTLE;
    if (graph)
        fox.len = 0;
}

void _ui_foxOpen(void)
{
    memset(&fox, 0, sizeof(fox));
    fox.rssi = -127;
    fox.peak = -160;
    fox.wait = FOX_SETTLE;
    state.ui_screen = FOX_HUNT;
    state.fox = 1; /* At once: nothing is sent from here */
}

uint32_t _ui_foxHz(void)
{
    uint32_t hz = state.channel.rx_frequency;
#ifdef CONFIG_SIDES
    if (state.dwSide != 0)
        hz = _ui_dwFreq(&state, state.dwSide);
#endif
    return hz + (uint32_t)(fox.steps * FOX_STEP_HZ);
}

bool _ui_foxTick(long long now, bool *sync_rtx)
{
    const bool here = state.ui_screen == FOX_HUNT;
    const bool mute = here && fox.sound;
    const uint8_t want = here ? (uint8_t)((1 + fox.gain) | mute << 7) : 0;
    if (state.fox != want) {
        state.fox = want;
        *sync_rtx = true;
    }
    if (!mute && fox.beeping) {
        platform_beepStop();
        fox.beeping = false;
    }
    if (!here || now - fox.at < FOX_MS)
        return false;
    fox.at = now;

    /* Not before the radio is there */
    if (!state.weather || state.watchHz != _ui_foxHz())
        fox.wait = FOX_SETTLE;
    if (fox.wait > 0) {
        fox.wait--;
        return false;
    }
    fox.rssi = (int16_t)rtx_getRssi();
    if (fox.rssi > fox.peak)
        fox.peak = fox.rssi;
    if (fox.len == FOX_POINTS)
        memmove(points, points + 1, --fox.len);
    points[fox.len++] = (uint8_t)(fox.rssi + 160); /* -160 to 95 */

    if (mute) {
        /* The pitch follows: 16 Hz a dB */
        int hz = 250 + (fox.rssi + 127) * 16;
        hz = hz < 250 ? 250 : hz;
        platform_beepStart((uint16_t)hz, false);
        fox.beeping = true;
    }
    return true;
}

void _ui_foxKey(const ui_state_t *ui_state, uint32_t keys)
{
    const kbd_msg_t msg = { .value = keys };
    if (msg.keys & (KEY_UP | KNOB_RIGHT | KEY_DOWN | KNOB_LEFT)) {
        const int to = fox.steps
                     + ((msg.keys & (KEY_UP | KNOB_RIGHT)) ? 1 : -1);
        if (to >= -FOX_STEPS && to <= FOX_STEPS) {
            fox.steps = (int8_t)to;
            clear(false);
        }
    } else if (msg.long_press) {
        return;
    } else if (msg.keys & KEY_ENTER) {
        fox.peak = fox.rssi;
    } else if (msg.keys & KEY_STAR) {
        fox.gain = (uint8_t)((fox.gain + 1) % FOX_GAINS);
        clear(true);
    } else if (msg.keys & KEY_HASH) {
        fox.sound = !fox.sound;
    } else if (msg.keys & KEY_ESC) {
        state.ui_screen = ui_state->last_main_state;
    }
}

/* ---- The screen ---- */

/** The large digit: its seven strokes, clockwise from the top, and the
 * middle one */
static void digit(int x, int y, unsigned n, color_t colour)
{
    static const uint8_t strokes[10] = { 0x3f, 0x06, 0x5b, 0x4f, 0x66,
                                         0x6d, 0x7d, 0x07, 0x7f, 0x6f };
    /* x, y, width, height */
    static const uint8_t at[7][4] = {
        { 6, 0, 45, 13 },  { 45, 6, 13, 40 }, { 45, 46, 13, 40 },
        { 6, 79, 45, 13 }, { 0, 46, 13, 40 }, { 0, 6, 13, 40 },
        { 6, 39, 45, 13 },
    };
    for (int i = 0; i < 7; i++)
        if (strokes[n] & (1 << i))
            gfxFull_rect(x + at[i][0], y + at[i][1], at[i][2], at[i][3],
                         colour);
}

static void paintGraph(void)
{
    const int span = fox.hi - fox.lo;
    const int x0 = TALL_W - TALL_LEFT - fox.len;
    for (int i = 0; i < fox.len; i++) {
        const int h = (points[i] - fox.lo) * (GRAPH_H - 2) / span;
        const int top = GRAPH_Y + GRAPH_H - 2 - h;
        gfxFull_fill(x0 + i, top, 1, h + 2, tallGreen);
    }
}

void _ui_drawFox(ui_state_t *ui_state)
{
    const color_t amber = yellow_fab413;
    /* With less gain, how much less the chip doesn't say */
    const char *unit = fox.gain == 0   ? "dBm"
                       : fox.gain == 1 ? "less gain"
                                       : "least gain";
    char t[32];

    gfx_clearScreen();
    _ui_frameMode("Fox hunt");
    _ui_frameKeys("Reset", "Back");

    tall_block(BLOCK_Y, BLOCK_H, false);
    int x = tall_freq(TALL_LEFT, 49, FULL_12PT, _ui_foxHz(), color_white);
    if (fox.steps != 0) {
        snprintf(t, sizeof(t), "%+d kHz", fox.steps * FOX_STEP_HZ / 1000);
        gfxFull_text(x + 8, 49, FULL_8PT, TEXT_ALIGN_LEFT, amber, t);
    }
    /* The S level large, what is over S9 beside it */
    unsigned s = rssiToSlevel(fox.rssi);
    s = s > 9 ? 9 : s;
    const color_t c = s > 0 ? color_white : tallMuted;
    gfxFull_text(TALL_LEFT + 2, 152, FULL_24PT, TEXT_ALIGN_LEFT, tallMuted,
                 "S");
    digit(40, 60, s, c);
    if (fox.rssi > -73) {
        snprintf(t, sizeof(t), "+%d", fox.rssi + 73);
        gfxFull_text(TALL_RIGHT, 88, FULL_24PT, TEXT_ALIGN_RIGHT, c, t);
    }
    snprintf(t, sizeof(t), "%d", fox.rssi);
    gfxFull_text(TALL_RIGHT, 128, FULL_24PT, TEXT_ALIGN_RIGHT,
                 fox.gain ? amber : c, t);
    gfxFull_text(TALL_RIGHT, 150, FULL_8PT, TEXT_ALIGN_RIGHT,
                 fox.gain ? amber : tallMuted, unit);
    tall_edge(BLOCK_Y, BLOCK_H, fox.rssi, 0, tallGreen, true);

    snprintf(t, sizeof(t), "Peak  %d", fox.peak);
    gfxFull_text(TALL_LEFT, 200, FULL_10PT, TEXT_ALIGN_LEFT, color_white, t);
#ifdef CONFIG_MORSE_ID
    /* Hidden transmitters often say who they are */
    char id[MORSE_ID_MAX];
    if (fmData_callSign(_ui_foxHz(), id)) {
        snprintf(t, sizeof(t), "ID %s", id);
        gfxFull_text(TALL_RIGHT, 200, FULL_10PT, TEXT_ALIGN_RIGHT, tallMuted,
                     t);
    }
#endif

    /* The graph between its own lowest and highest, or a span around them */
    int lo = 255, hi = 0;
    for (int i = 0; i < fox.len; i++) {
        lo = points[i] < lo ? points[i] : lo;
        hi = points[i] > hi ? points[i] : hi;
    }
    if (fox.len > 0) {
        /* What was read, not the graph's ends */
        snprintf(t, sizeof(t), "Last 28 s, %d to %d", lo - 160, hi - 160);
        tall_section(220, tallMuted, t);
        if (hi - lo < FOX_SPAN_DB) {
            /* Readings are well above 0 */
            lo = (lo + hi - FOX_SPAN_DB) / 2;
            hi = lo + FOX_SPAN_DB;
        }
        fox.lo = (uint8_t)lo;
        fox.hi = (uint8_t)hi;
        gfxFull_paint(GRAPH_Y, GRAPH_H, paintGraph);
    }
    _ui_frameCentre("*gain #sound");
    _ui_frameDraw(ui_state);
}
#endif
