/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Main screens of FM (CONFIG_UI_FM_SCREEN) and of DMR receive
 * (CONFIG_DMR_RX), drawn like the TETRA ones: the station large, what is
 * heard above it, and a meter of labelled bars at the bottom. For colour
 * screens of 128 lines or more.
 */

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ui/ui_default.h"
#include "ui/ui_small.h"
#include "core/heard.h"
#include "ui/utils.h"
#include "ui/ui_strings.h"
#ifdef CONFIG_UI_TALL
#include "ui/ui_tall.h"
#endif

#if defined(CONFIG_UI_FM_SCREEN) || defined(CONFIG_DMR_RX)

#include "core/utils.h"
#include "core/airband.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/cps_io.h"
#include "rtx/rtx.h"
#include "interfaces/audio.h"
#include "core/bcast.h"
#include "core/dtmf.h"
#include "core/tx_band.h"
#include "core/replay.h"
#include "core/pictures.h"
#ifdef CONFIG_SSTV_TX
#include "core/sstv_tx.h"
#endif
#ifdef CONFIG_FAST_COPY
#include "core/fast_copy.h"
#include "core/fast_copy_ids.h"
/* In ui.c: a digital copy reading on the frequency it found */
extern bool _ui_fastCopyReading(uint32_t *hz, uint8_t *mode);
extern bool _ui_fastCopyTrying(uint8_t *n, uint8_t *of);
#endif
#ifdef CONFIG_SPECTRUM
#include "core/spectrum.h"
#endif
#ifdef CONFIG_CHLIST
#include "core/chlist.h"
#include "core/keyring.h"
#endif
#ifdef CONFIG_DMR_RX
#include "protocols/DMR/DmrStatus.h"
#ifdef CONFIG_DMR_TX
#include "protocols/DMR/DmrTx.h"
#endif
#ifdef CONFIG_NXDN_TX
#include "protocols/NXDN/NxdnTx.h"
#endif
#ifdef CONFIG_DPMR_TX
#include "protocols/DPMR/DpmrTx.h"
#endif
#ifdef CONFIG_P25_TX
#include "protocols/P25/P25Tx.h"
#endif
#if defined(CONFIG_DSTAR) || defined(CONFIG_YSF)
#include "protocols/DV/DvStatus.h"
#endif
#ifdef CONFIG_DPMR
#include "protocols/DPMR/DpmrStatus.h"
#include "protocols/DPMR/DpmrCoding.h"
#endif
#ifdef CONFIG_P25_RX
#include "protocols/P25/P25Status.h"
#endif
#ifdef CONFIG_NXDN_RX
#include "protocols/NXDN/NxdnStatus.h"
#endif
#endif
#ifdef UI_CALL_HISTORY
#include "protocols/TETRA/TetraCallStore.h"
#endif

/* Colours, as on the TETRA screens */
static const color_t mdGroup = { 90, 200, 255, 255 };  /* Sky blue */
static const color_t mdPlace = { 110, 220, 110, 255 }; /* Green */
static const color_t mdVoice = { 60, 255, 120, 255 };  /* Bright green */
static const color_t mdTalk = { 255, 191, 0, 255 };    /* Amber */
static const color_t mdMuted = { 150, 150, 150, 255 }; /* Grey */
static const color_t mdWarn = { 255, 150, 30, 255 };   /* Orange */
static const color_t mdTx = { 240, 60, 50, 255 };      /* Red */
static const color_t mdTrack = { 45, 45, 45, 255 };
static const color_t mdGood = { 60, 230, 90, 255 };
static const color_t mdFair = { 250, 200, 40, 255 };
static const color_t mdPoor = { 240, 60, 50, 255 };
#ifdef CONFIG_UI_STATUS_BAR
/* Not all in blue: blue is a group call; the last caller lavender, the
 * talkgroup itself white, details (tones, M17 destination) light yellow */
static const color_t mdHeard = { 200, 150, 255, 255 };   /* Lavender */
static const color_t mdPrivate = { 200, 150, 255, 255 }; /* Lavender */
static const color_t mdCalled = { 255, 255, 255, 255 };  /* White */
static const color_t mdDetail = { 255, 230, 140, 255 };  /* Light yellow */
#else
#define mdHeard mdGroup
#define mdPrivate mdGroup
#define mdCalled mdGroup
#define mdDetail mdGroup
#endif

void _ui_powerText(char *buf, size_t len, uint32_t mW, const char *unit)
{
#ifdef CONFIG_POWER_LEVELS
    (void)unit;
    snprintf(buf, len, "%s",
             (mW >= 4000) ? "High" : (mW >= 2000) ? "Mid" : "Low");
#else
    if (mW % 1000 == 0)
        snprintf(buf, len, "%lu%s", (unsigned long)(mW / 1000), unit);
    else
        snprintf(buf, len, "%lu.%lu%s", (unsigned long)(mW / 1000),
                 (unsigned long)(mW % 1000 / 100), unit);
#endif
}

/** Traffic light colour of a reading */
static color_t _ui_mdTraffic(unsigned value, unsigned good, unsigned fair)
{
    if (value >= good)
        return mdGood;
    if (value >= fair)
        return mdFair;
    return mdPoor;
}

/**
 * Width of a text in pixels, measured a few letters at a time:
 * gfx_getTextWidth() stops counting at the screen width.
 */
static uint16_t _ui_mdTextWidth(fontSize_t font, const char *text)
{
    char part[5];
    uint16_t width = 0;
    size_t len = strlen(text);

    for (size_t i = 0; i < len; i += sizeof(part) - 1) {
        snprintf(part, sizeof(part), "%s", text + i);
        width += gfx_getTextWidth(font, part);
    }
    return width;
}

bool ui_left = true;
const char *ui_bigNum = NULL;
bool ui_headerShown = false;
bool ui_headerHeld = false;

/**
 * The channel number, small and white in a grey chip, its middle level
 * with a big line's (pos: that line's left end and baseline).
 *
 * @return the width it takes, with the gap after it.
 */
uint16_t _ui_numChip(point_t pos, fontSize_t big, const char *num)
{
    /* Small and grey, on the big line's baseline */
    static const color_t numGrey = { 115, 115, 120, 255 };
    (void)big;
    gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, numGrey, "%s", num);
    return _ui_mdTextWidth(FONT_SIZE_6PT, num) + 4;
}

/** Shorten a text, in place, until it fits in width pixels */
static void _ui_mdFit(char *text, fontSize_t font, uint16_t width)
{
    size_t n = strlen(text);

    while (n > 0 && _ui_mdTextWidth(font, text) > width)
        text[--n] = '\0';
}

/**
 * A large line, centred: an optional prefix in its colour, then the text,
 * in the largest font up to the given one that fits the screen, less a
 * margin on each side (for a symbol).
 */
/* Columns a shrunken large line is drawn in, to look bold (_ui_mdBigLine) */
#define BIG_BOLD_WIDTH 2

static void _ui_mdBigLine(point_t pos, fontSize_t largest, uint16_t margin,
                          const char *prefix, color_t cp, const char *text,
                          color_t ct)
{
    static const fontSize_t fonts[] = { FONT_SIZE_16PT, FONT_SIZE_12PT,
                                        FONT_SIZE_10PT, FONT_SIZE_8PT };
    uint16_t room = CONFIG_SCREEN_WIDTH - 2 * (layout.horizontal_pad + margin);
    fontSize_t font = FONT_SIZE_8PT;
    uint16_t wp = 0, wt = 0;
    char fitted[40];
    /* From the left: the room is the screen less the chip */
    const char *num = ui_bigNum;
    ui_bigNum = NULL;
    uint16_t chip = 0;
    if (ui_left) {
        room = CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad;
        if (num != NULL)
            chip = _ui_mdTextWidth(FONT_SIZE_6PT, num) + 4;
        room -= chip;
    }

    /*
     * A text that does not fit the largest font takes a smaller one, drawn
     * a few times a pixel apart: as heavy as the largest (the fonts have no
     * bold), a pixel wider
     */
    uint16_t bold = 0;
    snprintf(fitted, sizeof(fitted), "%s", text);
    for (size_t i = 0; i < sizeof(fonts) / sizeof(fonts[0]); i++) {
        if (fonts[i] > largest)
            continue;
        font = fonts[i];
        bold = (font < largest) ? BIG_BOLD_WIDTH - 1 : 0;
        wp = (prefix != NULL) ? _ui_mdTextWidth(font, prefix) : 0;
        wt = _ui_mdTextWidth(font, fitted) + bold;
        if (wp + wt <= room)
            break;
    }
    if (wp + wt > room) {
        _ui_mdFit(fitted, font, room - wp - bold);
        wt = _ui_mdTextWidth(font, fitted) + bold;
    }

    int x = ((int)CONFIG_SCREEN_WIDTH - wp - wt) / 2;
    pos.x = (uint16_t)(x < 0 ? 0 : x);
    if (ui_left) {
        pos.x = layout.horizontal_pad;
        if (num != NULL)
            pos.x += _ui_numChip(pos, font, num);
    }
    if (prefix != NULL)
        gfx_print(pos, font, TEXT_ALIGN_LEFT, cp, "%s", prefix);
    pos.x += wp;
    gfx_print(pos, font, TEXT_ALIGN_LEFT, ct, "%s", fitted);
    if (bold) {
        /* Two columns, two rows: strokes about as thick as the largest font's */
        point_t at = pos;
        for (uint16_t dy = 0; dy <= 1; dy++) {
            for (uint16_t dx = 0; dx < BIG_BOLD_WIDTH; dx++) {
                if (dx == 0 && dy == 0)
                    continue;
                at.x = (uint16_t)(pos.x + dx);
                at.y = (uint16_t)(pos.y + dy);
                gfx_print(at, font, TEXT_ALIGN_LEFT, ct, "%s", fitted);
            }
        }
    }
}

/** Pieces of a line of text, each in its colour */
struct mdPiece {
    char text[24];
    color_t color;
};

/** Print pieces centred on a line, two spaces apart */
static void _ui_mdPieces(point_t pos, fontSize_t font, const struct mdPiece *p,
                         size_t n)
{
    uint16_t gap = _ui_mdTextWidth(font, "  ");
    uint16_t total = 0;

    for (size_t i = 0; i < n; i++)
        total += _ui_mdTextWidth(font, p[i].text) + ((i > 0) ? gap : 0);

    int x = ((int)CONFIG_SCREEN_WIDTH - total) / 2;
    pos.x = (uint16_t)(x < 0 ? 0 : x);
    if (ui_left)
        pos.x = layout.horizontal_pad;
    for (size_t i = 0; i < n; i++) {
        if (i > 0)
            pos.x += gap;
        gfx_print(pos, font, TEXT_ALIGN_LEFT, p[i].color, "%s", p[i].text);
        pos.x += _ui_mdTextWidth(font, p[i].text);
    }
}

#if defined(CONFIG_DMR_RX) || defined(CONFIG_NXDN_RX)
/**
 * The DMR, NXDN and P25 "last heard" line, too wide for the screen (a long
 * name): "ago" goes first, then the mode, then the colour code, RAN or NAC;
 * the caller stays.
 *
 * @param mode: the first piece is the mode, which may go.
 * @return the pieces left.
 */
static size_t _ui_mdFitHeard(struct mdPiece *p, size_t n, bool mode)
{
    for (int step = 0; step < 3; step++) {
        uint16_t gap = _ui_mdTextWidth(FONT_SIZE_6PT, "  ");
        uint16_t total = 0;
        for (size_t i = 0; i < n; i++)
            total += _ui_mdTextWidth(FONT_SIZE_6PT, p[i].text)
                   + ((i > 0) ? gap : 0);
        if (total <= CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad)
            break;
        if (step == 0) {
            for (size_t i = 0; i < n; i++) {
                char *ago = strstr(p[i].text, " ago");
                if (ago != NULL)
                    *ago = '\0';
            }
        } else if (step == 1 && n > 1 && mode) {
            memmove(&p[0], &p[1], (n - 1) * sizeof(p[0]));
            n--;
        } else if (step == 2 && n > 1
                   && (strncmp(p[n - 1].text, "CC", 2) == 0
                       || strncmp(p[n - 1].text, "Tier", 4) == 0
                       || strncmp(p[n - 1].text, "RAN", 3) == 0
                       || strncmp(p[n - 1].text, "NAC", 3) == 0)) {
            n--;
        }
    }
    return n;
}
#endif

/** Text in the top bar, left, in the small font of the battery figure */
static void _ui_mdTopText(const char *label, const char *text, color_t color)
{
    point_t pos = { layout.horizontal_pad, (uint16_t)(layout.top_pos.y - 2) };
    char buf[32];

    snprintf(buf, sizeof(buf), "%s%s", label, text);
#ifdef CONFIG_UI_STATUS_BAR
    (void)pos;
    _ui_frameNote(buf,
                  (color.r != 255) || (color.g != 255) || (color.b != 255));
    return;
#endif
    gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color, "%s", buf);
}

/**
 * One labelled bar of the meter: the label on the left, then a track
 * filled to value / max.
 */
#ifndef CONFIG_UI_STATUS_BAR
static void _ui_mdBar(point_t pos, uint16_t width, uint16_t height,
                      uint16_t labelWidth, const char *label, unsigned value,
                      unsigned max, color_t color)
{
    point_t text = { pos.x, (uint16_t)(pos.y + height) };
    point_t bar = { (uint16_t)(pos.x + labelWidth), pos.y };
    uint16_t barWidth = width - labelWidth;

    gfx_print(text, FONT_SIZE_5PT, TEXT_ALIGN_LEFT, mdMuted, "%s", label);
    gfx_drawRect(bar, barWidth, height, mdTrack, true);
    if (value > max)
        value = max;
    if (value != 0)
        gfx_drawRect(bar, (uint16_t)(barWidth * value / max), height, color,
                     true);
}

/** Where the meter goes: as the S-meter of the other modes */
static void _ui_mdMeterArea(point_t *pos, uint16_t *width, uint16_t *height)
{
    *width = CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad;
    *height = layout.bottom_h;
    pos->x = layout.horizontal_pad;
    pos->y = CONFIG_SCREEN_HEIGHT - *height - layout.bottom_pad;
}
#endif

/*
 * The microphone's level for its bar, in decibels as a recording meter:
 * speech sits far below full scale (peaks of 1500 to 5000 of 32767 logged,
 * -27 to -16 dB), and on a straight scale the bar barely moved. Empty at
 * MIC_BAR_FLOOR_DB, full at MIC_BAR_TOP_DB below full scale: normal speech
 * fills it about half to nine tenths.
 */
#define MIC_BAR_FLOOR_DB 44.0f
#define MIC_BAR_TOP_DB 14.0f

static unsigned _ui_micBar(void)
{
    unsigned level = platform_getMicLevel(); /* Peak / 128, 0 to 255 */
    if (level == 0)
        return 0;
    float db = 20.0f * log10f((float)level / 255.0f);
    float bar = (db + MIC_BAR_FLOOR_DB) / (MIC_BAR_FLOOR_DB - MIC_BAR_TOP_DB)
              * 255.0f;
    return (bar <= 0.0f) ? 0 : (bar >= 255.0f) ? 255 : (unsigned)bar;
}

/**
 * The meter: a thin volume bar, then two readings.
 *
 * @param mark: on the first reading, a tick at this value (0: none).
 */
static void _ui_mdMeter(const char *l1, unsigned v1, unsigned max1, color_t c1,
                        unsigned mark, const char *l2, unsigned v2,
                        unsigned max2, color_t c2)
{
#ifdef CONFIG_UI_STATUS_BAR
    /*
     * No meter: the signal goes to the bars of the status bar, coloured by
     * the decoding quality; the squelch level and the microphone to the
     * middle of the footer
     */
    (void)c1;
    (void)c2;
    (void)mark;
    if (strcmp(l1, "SIG") == 0) {
        unsigned slevel = (max1 == 11) ? v1 : v1 * 11 / max1;
        enum uiDecode d = (strcmp(l2, "DEC") == 0) ? _ui_frameDecode(v2) :
                                                     UI_DECODE_PLAIN;
        _ui_frameSignal(slevel, d);
    }
    if (strcmp(l2, "SQL") == 0) {
        char t[12];
        snprintf(t, sizeof(t), "SQL %u", v2);
        _ui_frameCentre(t);
    }
    if (strcmp(l2, "MIC") == 0 && rtx_getCurrentStatus().opStatus == TX)
        _ui_frameMic(v2 * 255 / max2);
    return;
#else
    point_t pos;
    uint16_t width, height;
    const uint16_t gap = 3;

    _ui_mdMeterArea(&pos, &width, &height);
    uint16_t label = gfx_getTextWidth(FONT_SIZE_5PT, "VOL") + 4;
#ifdef CONFIG_VOLUME_NOT_READ
    /* The knob sets the volume in hardware: nothing to show */
    uint16_t bar = (height - gap) / 2;
#else
    uint16_t vol = height / 8;
    uint16_t bar = (height - vol - 2 * gap) / 2;

    _ui_mdBar(pos, width, vol, label, "VOL", last_state.volume, 255, mdMuted);
    pos.y += vol + gap;
#endif
    _ui_mdBar(pos, width, bar, label, l1, v1, max1, c1);
    if (mark > 0 && mark <= max1) {
        uint16_t x = pos.x + label + (width - label - 1) * mark / max1;
        point_t top = { x, (uint16_t)(pos.y - 1) };
        point_t bottom = { x, (uint16_t)(pos.y + bar) };
        gfx_drawLine(top, bottom, yellow_fab413);
        top.x++;
        bottom.x++;
        gfx_drawLine(top, bottom, yellow_fab413);
    }
    pos.y += bar + gap;
    _ui_mdBar(pos, width, bar, label, l2, v2, max2, c2);
#endif
}

/** A frequency as text, MHz with 5 decimals */
static void _ui_mdFreq(char *buf, size_t len, uint32_t hz)
{
    snprintf(buf, len, "%lu.%05lu", (unsigned long)(hz / 1000000),
             (unsigned long)(hz % 1000000 / 10));
}

#ifdef CONFIG_UI_STATUS_BAR
/**
 * Where a call is heard, under who talks: its frequency, as a scan stops on
 * one that is on no other screen then, and the channel in memory mode.
 */
static const char *_ui_mdCardWhere(char *buf, size_t len, uint32_t hz,
                                   bool memory)
{
#ifdef CONFIG_UI_TALL
    /* Only of a call followed to another frequency: no room for more */
    (void)memory;
    buf[0] = '\0';
    if (hz == last_state.channel.rx_frequency)
        return NULL;
    _ui_mdFreq(buf, len, hz);
    return buf;
#else
    char freq[16];
    _ui_mdFreq(freq, sizeof(freq), hz);
    if (memory)
        snprintf(buf, len, "%s  %.16s", freq, last_state.channel.name);
    else
        snprintf(buf, len, "%s", freq);
    return buf;
#endif
}
#endif

/**
 * A frequency on the big line as on a Motorola: MHz with 3 decimals in the
 * big font, the last 2 (10 Hz) smaller after them, all centred.
 */
static void _ui_mdBigFreq(point_t pos, uint32_t hz, color_t color)
{
    char big[12], small[4];
    snprintf(big, sizeof(big), "%lu.%03lu", (unsigned long)(hz / 1000000),
             (unsigned long)(hz % 1000000 / 1000));
    snprintf(small, sizeof(small), "%02lu", (unsigned long)(hz % 1000 / 10));

    uint16_t wb = _ui_mdTextWidth(FONT_SIZE_16PT, big);
    uint16_t ws = _ui_mdTextWidth(FONT_SIZE_10PT, small);
    int x = ((int)CONFIG_SCREEN_WIDTH - wb - ws - 2) / 2;
    pos.x = (uint16_t)(x < 0 ? 0 : x);
    if (ui_left)
        pos.x = layout.horizontal_pad;
    gfx_print(pos, FONT_SIZE_16PT, TEXT_ALIGN_LEFT, color, "%s", big);
    pos.x += wb + 2;
    gfx_print(pos, FONT_SIZE_10PT, TEXT_ALIGN_LEFT, color, "%s", small);
}

/**
 * The line below the big one, centred. When it ends with a frequency (MHz
 * with 5 decimals, "Ch 3  146.52000"), its last 2 digits are smaller, as on
 * the big line in VFO mode.
 */
bool _ui_channelJustChanged(void)
{
    static freq_t lastHz;
    static long long changedAt = -10000;
    freq_t hz = last_state.channel.rx_frequency;
    if (hz != lastHz) {
        lastHz = hz;
        changedAt = getTick();
    }
    return getTick() - changedAt < 1000;
}

uint32_t _ui_tunedHz(uint32_t tunedHz)
{
    if (tunedHz == 0 || _ui_channelJustChanged())
        return last_state.channel.rx_frequency;
    return tunedHz;
}

/* Returns where the text ends, x */
#ifdef CONFIG_UI_STATUS_BAR
uint16_t _ui_freqTailLine(point_t pos, fontSize_t font, color_t color,
                          const char *text)
#else
static uint16_t _ui_freqTailLine(point_t pos, fontSize_t font, color_t color,
                                 const char *text)
#endif
{
    const fontSize_t tail = (font > FONT_SIZE_5PT) ? (fontSize_t)(font - 1) :
                                                     font;
    bool centre = (pos.x == 0);
    if (centre && ui_left) {
        centre = false;
        pos.x = layout.horizontal_pad;
    }
    size_t n = strlen(text);
    bool freq = (n >= 9) && (text[n - 6] == '.');
    for (size_t i = n - 5; freq && i < n; i++)
        freq = (text[i] >= '0') && (text[i] <= '9');
    if (!freq) {
        gfx_print(pos, font, centre ? TEXT_ALIGN_CENTER : TEXT_ALIGN_LEFT,
                  color, "%s", text);
        uint16_t w = _ui_mdTextWidth(font, text);
        return centre ? (uint16_t)((CONFIG_SCREEN_WIDTH + w) / 2)
                      : (uint16_t)(pos.x + w);
    }

    char head[64];
    snprintf(head, sizeof(head), "%.*s", (int)(n - 2), text);
    uint16_t wh = _ui_mdTextWidth(font, head);
    uint16_t wt = _ui_mdTextWidth(tail, text + n - 2);
    if (centre) {
        int x = ((int)CONFIG_SCREEN_WIDTH - wh - wt - 1) / 2;
        pos.x = (uint16_t)(x < 0 ? 0 : x);
    }
    gfx_print(pos, font, TEXT_ALIGN_LEFT, color, "%s", head);
    pos.x += wh + 1;
    gfx_print(pos, tail, TEXT_ALIGN_LEFT, color, "%s", text + n - 2);
    return (uint16_t)(pos.x + wt);
}

static void _ui_mdSmallLine(point_t pos, color_t color, const char *text)
{
    pos.x = 0;
    _ui_freqTailLine(pos, layout.line4_font, color, text);
}

#ifdef CONFIG_SCAN
/** What is gone through, and a bar with how far: under the line at small */
static void _ui_mdRangeBar(point_t small, uint32_t lo, uint32_t hi,
                           uint16_t from, uint16_t len, const char *right)
{
    static const color_t track = { 70, 70, 76, 255 };
    const uint16_t pad = layout.horizontal_pad;
    point_t pos = { pad, (uint16_t)(small.y + 14) };
    point_t bar = { pad, (uint16_t)(small.y + 18) };
    char a[12], b[12];

    _ui_shortMhz(a, sizeof(a), lo);
    _ui_shortMhz(b, sizeof(b), hi);
    gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdMuted, "%s-%s%s", a, b,
              (right != NULL) ? "" : " MHz");
    if (right != NULL)
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, mdMuted, "%s", right);
    gfx_drawRect(bar, CONFIG_SCREEN_WIDTH - 2 * pad, 3, track, true);
    bar.x += from;
    if (len > 0)
        gfx_drawRect(bar, len, 3, yellow_fab413, true);
}

/** The VFO scan, in place of the detail line: its range, and a bar with where
 * in it the frequency above is */
static void _ui_mdScanRange(const ui_state_t *ui_state, point_t small)
{
    const uint16_t w = CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad;
    uint32_t lo = ui_state->scan_lo, hi = ui_state->scan_hi;
    uint32_t hz = last_state.channel.rx_frequency;

    if (hi <= lo)
        return;
    hz = (hz < lo) ? lo : (hz > hi) ? hi : hz;
    _ui_mdRangeBar(small, lo, hi,
                   (uint16_t)((uint64_t)(hz - lo) * (w - 4) / (hi - lo)), 4,
                   NULL);
}
#endif

/**
 * The line under the big one with nothing else to say: a channel's
 * frequency (its name is the big line), or the VFO's step.
 */
/**
 * The detail line under the frequency on an idle main screen: what the
 * channel sends and how, on the left; the signal in dBm on the right.
 */
static void _ui_mdDetail(const ui_state_t *ui_state, point_t small,
                         bool memory)
{
#ifdef CONFIG_SCAN
    if (ui_state->scan_on && !memory) {
        _ui_mdScanRange(ui_state, small);
        return;
    }
#else
    (void)ui_state;
#endif
    char t[40];
    const channel_t *ch = &last_state.channel;
    point_t pos = { layout.horizontal_pad, (uint16_t)(small.y + 13) };
    t[0] = 0;
    switch (ch->mode) {
    case OPMODE_FM:
        if (ch->am) {
            /* Line 1 says AM, receive only */
        } else if (ch->rx_only) {
            snprintf(t, sizeof(t), "RX only");
        } else if (ch->tx_frequency != ch->rx_frequency) {
            char f[16];
            _ui_mdFreq(f, sizeof(f), ch->tx_frequency);
            snprintf(t, sizeof(t), "TX %s", f);
        } else {
            snprintf(t, sizeof(t), "Simplex");
        }
        break;
#ifdef CONFIG_DMR_RX
    case OPMODE_DMR: {
#ifdef CONFIG_DMR_TX
        /* What is sent: Settings > DMR > TX timeslot (the channel's own is
         * never set); the timeslot received is on the filter line */
        unsigned ts = last_state.settings.dmrTxSlot ? 2 : 1;
        if (ch->rx_only)
            snprintf(t, sizeof(t), "RX only");
        else
            snprintf(t, sizeof(t), "TX TS%u  TG %lu  ID %lu", ts,
                     (unsigned long)dmrTx_talkgroup(last_state.settings.dmrTxTg),
                     (unsigned long)dmrTx_radioId(last_state.settings.dmrTxId));
#else
        snprintf(t, sizeof(t), "RX only");
#endif
        break;
    }
#endif
#ifdef CONFIG_NXDN_RX
    case OPMODE_NXDN:
#ifdef CONFIG_NXDN_TX
        if (ch->rx_only)
            snprintf(t, sizeof(t), "RX only");
        else
            snprintf(t, sizeof(t), "RAN %u  TG %u  ID %u",
                     nxdnTx_ran(last_state.settings.nxdnTxRan),
                     nxdnTx_talkgroup(last_state.settings.nxdnTxTg),
                     nxdnTx_unitId(last_state.settings.nxdnTxId));
#else
        snprintf(t, sizeof(t), "RX only");
#endif
        break;
#endif
#ifdef CONFIG_P25_RX
    case OPMODE_P25: {
#ifdef CONFIG_P25_TX
        uint16_t tg = p25Tx_talkgroup(last_state.settings.p25TxTg);
        uint32_t id = p25Tx_radioId(last_state.settings.p25TxId);
        bool tx = !ch->rx_only;
#ifdef CONFIG_CHLIST
        if (memory) {
            uint16_t ltg;
            uint32_t lid;
            if (chlist_p25ChannelTx(ch->name, ch->rx_frequency, &ltg, &lid)) {
                if (ltg) tg = ltg;
                if (lid) id = lid;
            }
        }
#endif
        if (tx)
            snprintf(t, sizeof(t), "TG %u  ID %lu", tg, (unsigned long)id);
        else
            snprintf(t, sizeof(t), "RX only");
#else
        snprintf(t, sizeof(t), "RX only");
#endif
        break;
    }
#endif
#ifdef CONFIG_DPMR
    case OPMODE_DPMR:
#ifdef CONFIG_DPMR_TX
        if (!ch->rx_only) {
            uint32_t to = dpmrTx_called(last_state.settings.dpmrTxTo);
            char id[DPMR_ID_TEXT];
            dpmr_idText(to, id);
            snprintf(t, sizeof(t), "CC %u  %s %s",
                     dpmrTx_code(last_state.settings.dpmrTxCode,
                                 ch->tx_frequency, to),
                     dpmr_idIsGroup(to) ? "TG" : "To", id);
            break;
        }
#endif
        snprintf(t, sizeof(t), "RX only");
        break;
#endif
    default:
        if (last_state.settings.callsign[0])
            snprintf(t, sizeof(t), "Call %.9s", last_state.settings.callsign);
        break;
    }
    (void)memory;
    if (t[0])
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdMuted, "%s", t);
}

#ifdef CONFIG_CHLIST
/** Does a privacy key apply to the channel in use (list index ch)? */
static bool _ui_mdKeyed(int ch)
{
    static int lastCh = -2;
    static uint8_t lastMode = 0xff;
    static bool keyed;
    uint8_t mode = last_state.channel.mode;
    static long long checked;
    long long now = getTick();
    /* Looked up again now and then: the list may be edited on the radio */
    if (ch == lastCh && mode == lastMode && now - checked < 1000)
        return keyed;
    checked = now;
    lastCh = ch;
    lastMode = mode;
    keyed = false;
    /* The VFO: only keys for every channel */
    size_t ci = (ch >= 0) ? (size_t)ch : CHLIST_KEY_EVERY;
    uint8_t proto = (mode == OPMODE_DMR)  ? KEYRING_PROTO_DMR :
                    (mode == OPMODE_NXDN) ? KEYRING_PROTO_NXDN :
                    (mode == OPMODE_DPMR) ? KEYRING_PROTO_DPMR :
                                            KEYRING_PROTO_P25;
    if (mode == OPMODE_DMR) {
        uint8_t k[5], id;
        if (ch >= 0 && chlist_dmrKey((size_t)ch, k, &id))
            return keyed = true;
    }
    for (unsigned id = 0; id < 256 && !keyed; id++) {
        uint8_t alg, key[32];
        if (chlist_key(ci, proto, (uint8_t)id, &alg, key))
            keyed = true;
    }
    return keyed;
}
#endif

#ifdef CONFIG_UI_STATUS_BAR
/** The first line of an NXDN or dPMR transmission's card. Their keys are only
 * for receiving, speech goes out in the clear: on a keyed channel it says so */
static void _ui_mdClearTx(struct uiCallCard *card, bool memory)
{
    card->label = "TRANSMITTING";
    card->labelColor = mdTx;
#ifdef CONFIG_CHLIST
    if (memory
        && _ui_mdKeyed(state_listChannel(last_state.channel.mode))) {
        card->label = "TX NOT SCRAMBLED";
        card->labelColor = mdWarn;
    }
#else
    (void)memory;
#endif
}
#endif

/** "3/12": the channel's place among all the channels of the zone. In a
 * zone, channel_index is the place in it (ui.c _ui_fsm_loadChannel), so a
 * zone holding the same name and frequency in several modes counts right. */
static bool _ui_mdZonePlace(char *buf, size_t len)
{
    if (last_state.ui_screen != MAIN_MEM || !last_state.bank_enabled)
        return false;
    static int lastBank = -1;
    static uint16_t total;
    if ((int)last_state.bank != lastBank) {
        lastBank = last_state.bank;
        bankHdr_t bank = { 0 };
        total = (cps_readBankHeader(&bank, last_state.bank) == 0)
                    ? bank.ch_count
                    : 0;
    }
    uint16_t place = (uint16_t)(last_state.channel_index + 1);
    if (total == 0 || place > total)
        return false;
    snprintf(buf, len, "%u/%u", place, total);
    return true;
}

static void _ui_mdIdleSmall(point_t pos, bool memory, const char *freq)
{
    char text[24];
    if (memory) {
        _ui_mdSmallLine(pos, mdMuted, freq);
        uint16_t x = layout.horizontal_pad +
                     _ui_mdTextWidth(layout.line4_font, freq) + 5;
        /* The mode's code */
        text[0] = 0;
        if (last_state.channel.mode == OPMODE_DMR) {
            /* The code in use (the list channel's CC(n), or Settings >
             * DMR's), not the channel record's, which a list channel
             * leaves at 0 */
#ifdef CONFIG_DMR_TX
            snprintf(text, sizeof(text), "CC%u",
                     dmrTx_colourCode(last_state.settings.dmrTxCc));
#else
            snprintf(text, sizeof(text), "CC%u",
                     last_state.channel.dmr.rxColorCode);
#endif
        }
#ifdef CONFIG_CHLIST
        else if (last_state.channel.mode == OPMODE_P25) {
            uint16_t nac;
            if (chlist_p25ChannelNac(last_state.channel.name,
                                     last_state.channel.rx_frequency, &nac))
                snprintf(text, sizeof(text), "NAC %03X", nac);
        }
#endif
        if (text[0]) {
            gfx_print((point_t){ x, pos.y }, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
                      mdMuted, "%s", text);
            x += _ui_mdTextWidth(FONT_SIZE_6PT, text) + 5;
        }
        return;
    }
    uint32_t step = freq_steps[last_state.step_index];
    {
        char k[12];

        freq_stepKhz(k, sizeof(k), step);
        snprintf(text, sizeof(text), "Step %sk", k);
    }
    _ui_mdSmallLine(pos, mdMuted, text);
}

/**
 * The scan line: which way, then where. In a zone its name and the place in
 * it ("Scan up  Home 3/5"), else the channel ("Scan up  Ch 3"); stopped on
 * a signal, its S level too ("Paused  S7  Home 3/5").
 */
static void _ui_mdScanLine(const ui_state_t *ui_state, bool memory,
                           char *text, size_t len)
{
#ifdef CONFIG_SCAN
    const char *what = ui_state->scan_stopped   ? "Paused" :
                       (ui_state->scan_dir > 0) ? "Scan up" :
                                                  "Scan down";
    char level[8] = "";
    uint8_t sl = rssiToSlevel(last_state.rssi);
    if (ui_state->scan_stopped && sl > 0)
        snprintf(level, sizeof(level), " S%u", sl);
    if (!memory) {
        snprintf(text, len, "%s%s", what, level);
        return;
    }
#ifdef CONFIG_CHLIST
    const char *z = last_state.bank_enabled
                        ? chlist_zoneName(last_state.bank)
                        : NULL;
    char place[12];
    if (z != NULL && _ui_mdZonePlace(place, sizeof(place))) {
        char zone[9]; /* The line has room for 8 of its characters */
        snprintf(zone, sizeof(zone), "%s", z);
        snprintf(text, len, "%s%s  %s %s", what, level, zone, place);
        return;
    }
#endif
    snprintf(text, len, "%s%s  Ch %u", what, level,
             last_state.channel_number);
#else
    (void)ui_state;
    (void)memory;
    (void)text;
    (void)len;
#endif
}

/** Big and small line positions, a little apart on a 128-line screen */
static void _ui_mdLines(point_t *big, point_t *small)
{
    *big = layout.line3_pos;
    *small = layout.line4_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    big->y -= 6;
    small->y -= 3;
#endif
}

/**
 * While scanning: the scan line (_ui_mdScanLine) for the line below the big
 * one, in yellow, at small; in VFO mode its range under it.
 *
 * @return false when not scanning.
 */
static bool _ui_mdScanText(const ui_state_t *ui_state, point_t small,
                           bool memory, char *text, size_t len)
{
#ifdef CONFIG_SCAN
    if (!ui_state->scan_on)
        return false;
    _ui_mdScanLine(ui_state, memory, text, len);
    if (!memory)
        _ui_mdScanRange(ui_state, small);
    return true;
#else
    (void)ui_state;
    (void)memory;
    (void)text;
    (void)len;
    return false;
#endif
}

#ifdef UI_SMALL
static void _ui_mdAge(char *buf, size_t len, long long ms);
static bool _ui_mdZonePlace(char *buf, size_t len);
#ifdef CONFIG_CHLIST
static bool _ui_mdKeyed(int ch);
#endif

/** Where the main screen is: VFO, Ch 7, or the zone and place in it */
void _ui_smPlace(struct smallMain *m, char *buf, size_t len, bool memory)
{
    m->placeColour = mdMuted;
    m->place = buf;
    snprintf(buf, len, "VFO");
    if (!memory)
        return;
    snprintf(buf, len, "Ch %u", last_state.channel_number);
#ifdef CONFIG_CHLIST
    if (_ui_mdKeyed(state_listChannel(last_state.channel.mode)))
        _ui_frameKeyed(); /* A padlock on the status bar, by the mode */
    char at[12];
    const char *zone = last_state.bank_enabled
                           ? chlist_zoneName(last_state.bank) : NULL;
    if (zone != NULL && _ui_mdZonePlace(at, sizeof(at))) {
        snprintf(buf, len, "%.16s %s", zone, at);
        m->placeColour = mdGroup;
    }
#endif
}

/** While scanning: what, and in VFO mode the range, for the second block */
static bool _ui_smScan(const ui_state_t *ui_state, struct smallMain *m,
                       char *buf, size_t len, bool memory)
{
#ifdef CONFIG_SCAN
    if (!ui_state->scan_on)
        return false;
    _ui_mdScanLine(ui_state, memory, buf, len);
    m->note = buf;
    m->noteColour = yellow_fab413;
    if (!memory) {
        m->lo = ui_state->scan_lo;
        m->hi = ui_state->scan_hi;
    }
    return true;
#else
    (void)ui_state;
    (void)m;
    (void)buf;
    (void)len;
    (void)memory;
    return false;
#endif
}
#endif

#ifdef CONFIG_UI_FM_SCREEN

/** Tone index as text, e.g. 67.0 */
static void _ui_mdTone(char *buf, size_t len, uint8_t index)
{
    uint16_t tone = ctcss_tone[(index < CTCSS_FREQ_NUM) ? index : 0];
    snprintf(buf, len, "%u.%u", tone / 10, tone % 10);
}

#define FM_PIECES 5

/**
 * The FM settings in effect, small, on line 1: channel width, tones,
 * repeater shift and power.
 */
static size_t _ui_fmPieces(const channel_t *ch, struct mdPiece *p)
{
    size_t n = 0;
    char t[10], r[10];

    snprintf(p[n].text, sizeof(p[n].text), "%s",
             ch->am ? "AM" : (ch->bandwidth == BW_12_5) ? "12.5k" : "25k");
    p[n++].color = mdMuted;

    _ui_toneName(t, sizeof(t), ch->fm.txTone, ch->txDcs, ch->txDcsInv);
    _ui_toneName(r, sizeof(r), ch->fm.rxTone, ch->rxDcs, ch->rxDcsInv);
    bool same = (ch->fm.txTone == ch->fm.rxTone) && (ch->txDcs == ch->rxDcs)
             && (!ch->txDcs || ch->txDcsInv == ch->rxDcsInv);
    if (ch->fm.txToneEn && ch->fm.rxToneEn && same)
        snprintf(p[n].text, sizeof(p[n].text), "%s%s", ch->txDcs ? "" : "TSQ ",
                 t);
    else if (ch->fm.txToneEn && ch->fm.rxToneEn)
        snprintf(p[n].text, sizeof(p[n].text), "T%s R%s", t, r);
    else if (ch->fm.txToneEn)
        snprintf(p[n].text, sizeof(p[n].text), "T %s", t);
    else if (ch->fm.rxToneEn)
        snprintf(p[n].text, sizeof(p[n].text), "R %s", r);
    else
        p[n].text[0] = '\0';
    if (p[n].text[0] != '\0')
        p[n++].color = mdDetail;

    /* Repeater shift, in MHz, or kHz under 1 MHz */
    int32_t shift = (int32_t)(ch->tx_frequency - ch->rx_frequency);
    if (shift != 0) {
        int32_t a = (shift < 0) ? -shift : shift;
        char sign = (shift < 0) ? '-' : '+';
        if (a >= 1000000)
            snprintf(p[n].text, sizeof(p[n].text), "%c%ld.%ldM", sign,
                     (long)(a / 1000000), (long)(a % 1000000 / 100000));
        else
            snprintf(p[n].text, sizeof(p[n].text), "%c%ldk", sign,
                     (long)(a / 1000));
        p[n++].color = yellow_fab413;
    }

    uint32_t mw = ch->power;
    if (ch->rx_only || ch->am)
        snprintf(p[n].text, sizeof(p[n].text), "RX only");
    else
        _ui_powerText(p[n].text, sizeof(p[n].text), mw, "W");
    p[n++].color = mdMuted;
    return n;
}

#ifdef CONFIG_SCAN
uint8_t _ui_dwSides(const state_t *s)
{
    if (!s->settings.dwEnabled || (s->settings.dwFreq == 0))
        return 1;
    return ((s->settings.dwEnabled > 1) && (s->settings.twFreq != 0)) ? 3 : 2;
}

uint32_t _ui_dwFreq(const state_t *s, uint8_t side)
{
    return (side == 1) ? s->settings.dwFreq
         : (side == 2) ? s->settings.twFreq
                       : 0;
}
#endif

#ifdef CONFIG_WEATHER
#ifdef CONFIG_FM_DATA
#include "core/fm_data.h"
static void _ui_mdAge(char *buf, size_t len, long long ms);
#endif
/** Menu > Weather (_ui_weatherTick() in ui.c) */
#ifdef CONFIG_FM_DATA
/** An alert, in the place of the channels: what, where, for how long */
static void _ui_weatherAlert(const struct sameAlert *a)
{
    const int width = TALL_RIGHT - TALL_LEFT;
    const char *event = same_event(a->event);
    char t[28];

    tall_block(134, 159, false);
    gfxFull_text(TALL_LEFT, 151, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                 same_origin(a));
    snprintf(t, sizeof(t), "%02u:%02u UTC", a->hour, a->minute);
    gfxFull_text(TALL_RIGHT, 151, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted, t);

    snprintf(t, sizeof(t), "%s", event != NULL ? event : a->event);
    const enum fullFont f = tall_largest(t, FULL_16PT, width);
    tall_fit(t, f, width);
    gfxFull_text(TALL_LEFT, 180, f, TEXT_ALIGN_LEFT,
                 same_isTest(a->event) ? color_white : mdWarn, t);

    if (a->minutes < 120)
        snprintf(t, sizeof(t), "For %u min", a->minutes);
    else
        snprintf(t, sizeof(t), "For %u h", (a->minutes + 30) / 60);
    gfxFull_text(TALL_LEFT, 199, FULL_9PT, TEXT_ALIGN_LEFT, color_white, t);
    if (a->unsure)
        gfxFull_text(TALL_RIGHT, 199, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted,
                     "Heard once");

    /* Nine places for the areas, the last one for how many more */
    for (uint8_t i = 0; i < a->areas && i < 9; i++) {
        if (i == 8 && a->areas > 9)
            snprintf(t, sizeof(t), "+ %u more", a->areas - i);
        else
            same_area(t, sizeof(t), a, i);
        gfxFull_text(TALL_LEFT + i % 3 * 76, 222 + i / 3 * 18, FULL_9PT,
                     TEXT_ALIGN_LEFT, color_white, t);
    }
    gfxFull_text(TALL_LEFT, 286, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                 "*  Clear it");
}

/* ---- Menu > APRS ---- */

/** Where the station chosen is in the list, 0 if it is not there */
uint8_t _ui_aprsIndex(const ui_state_t *ui_state)
{
    struct aprsPacket p;
    if (ui_state->aprs_call[0] != '\0')
        for (uint8_t i = 0; fmData_station(i, &p, NULL); i++)
            if (strcmp(p.call, ui_state->aprs_call) == 0)
                return i;
    return 0;
}

/** Its distance and direction. @return false if either place is unknown. */
static bool _ui_aprsWhere(char *buf, size_t len, const struct aprsPacket *p)
{
    static const char points[8][3] = { "N", "NE", "E", "SE",
                                       "S", "SW", "W", "NW" };
    const gps_t *g = &last_state.gps_data;
    if (!p->located || !last_state.settings.gps_enabled || g->fix_quality == 0)
        return false;
    uint16_t deg;
    const uint32_t m = aprs_distance(g->latitude, g->longitude, p->latitude,
                                     p->longitude, &deg);
    const char *point = points[(deg + 22) / 45 % 8];
    if (m < 1000)
        snprintf(buf, len, "%lu m %s", (unsigned long)m, point);
    else if (m < 100000)
        snprintf(buf, len, "%lu.%lu km %s", (unsigned long)(m / 1000),
                 (unsigned long)(m % 1000 / 100), point);
    else
        snprintf(buf, len, "%lu km %s", (unsigned long)(m / 1000), point);
    return true;
}

/** What it is, in a word or two */
static const char *_ui_aprsWhat(const struct aprsPacket *p)
{
    const char *name = p->located ? aprs_symbol(p->symbol) : NULL;
    return p->kind == APRS_MESSAGE    ? "Message"
           : p->kind == APRS_WEATHER  ? "Weather"
           : name != NULL             ? name
           : p->kind == APRS_OBJECT   ? "Object"
           : p->kind == APRS_STATUS   ? "Status"
           : p->kind == APRS_POSITION ? "Position"
                                      : "Other data";
}

void _ui_drawAprsList(ui_state_t *ui_state)
{
    const uint8_t n = fmData_stations();
    const uint8_t on = _ui_aprsIndex(ui_state);
    const uint8_t rows = TALL_ROWS(60);
    const uint8_t first = on < rows ? 0 : (uint8_t)(on - rows + 1);
    const uint32_t hz = aprs_hz(last_state.settings.aprsArea);
    char t[24];

    gfx_clearScreen();
    _ui_frameMode("APRS");
    _ui_frameKeys(n > 0 ? "Details" : NULL, "Back");

    snprintf(t, sizeof(t), "%lu.%03lu MHz", (unsigned long)(hz / 1000000),
             (unsigned long)(hz % 1000000 / 1000));
    gfxFull_text(TALL_LEFT, 48, FULL_10PT, TEXT_ALIGN_LEFT, color_white, t);
    gfxFull_text(TALL_RIGHT, 48, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted,
                 ui_state->aprs_sound ? "#  Speaker on" : "#  Speaker off");
    if (n == 0) {
        gfxFull_text(TALL_LEFT, 92, FULL_10PT, TEXT_ALIGN_LEFT, color_white,
                     "Listening");
        gfxFull_text(TALL_LEFT, 116, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                     "Stations show up as they send.");
        gfxFull_text(TALL_LEFT, 134, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                     "Left, right: other frequencies.");
    }
    for (uint8_t i = 0; i < rows; i++) {
        struct aprsPacket p;
        uint32_t age;
        char where[20], sub[96];
        if (!fmData_station((uint8_t)(first + i), &p, &age))
            break;
        const char *what = _ui_aprsWhat(&p);
        if (p.kind == APRS_MESSAGE)
            snprintf(sub, sizeof(sub), "To %s: %s", p.to, p.text);
        else if (p.kind == APRS_WEATHER && p.measured)
            snprintf(sub, sizeof(sub), "Weather  %d C", p.celsius);
        else if (!p.located || p.kind == APRS_STATUS)
            snprintf(sub, sizeof(sub), "%s", p.text);
        else if (_ui_aprsWhere(where, sizeof(where), &p))
            snprintf(sub, sizeof(sub), "%s  %s", what, where);
        else
            snprintf(sub, sizeof(sub), "%s  %s", what, p.text);
        tall_fit(sub, FULL_8PT, TALL_RIGHT - TALL_LEFT - 8);
        _ui_mdAge(t, sizeof(t), (long long)age * 1000);
        const struct tallRow row = {
            .left = p.call, .leftColour = color_white,
            .right = t,     .rightColour = mdMuted,
            .sub = sub,     .subColour = mdMuted,
        };
        tall_row(60 + i * TALL_ROW_H, first + i == on, &row);
    }
    _ui_frameDraw(ui_state);
}

/** Degrees and the hemisphere, from millionths */
static void _ui_aprsDegrees(char *buf, size_t len, int32_t v, char plus,
                            char minus)
{
    const unsigned long a = (unsigned long)(v < 0 ? -v : v);
    snprintf(buf, len, "%lu.%04lu %c", a / 1000000, a % 1000000 / 100,
             v < 0 ? minus : plus);
}

void _ui_drawAprsDetail(ui_state_t *ui_state)
{
    struct aprsPacket p;
    uint32_t age;
    char t[40], lat[16], lon[16];

    gfx_clearScreen();
    _ui_frameMode("APRS");
    _ui_frameKeys(NULL, "Back");
    if (!fmData_station(_ui_aprsIndex(ui_state), &p, &age)) {
        _ui_frameDraw(ui_state);
        return;
    }

    tall_block(29, 86, false);
    gfxFull_text(TALL_LEFT, 46, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                 _ui_aprsWhat(&p));
    _ui_mdAge(t, sizeof(t), (long long)age * 1000);
    gfxFull_text(TALL_RIGHT, 46, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted, t);
    gfxFull_text(TALL_LEFT, 79,
                 tall_largest(p.call, FULL_18PT, TALL_RIGHT - TALL_LEFT),
                 TEXT_ALIGN_LEFT, color_white, p.call);
    if (p.via[0] != '\0')
        snprintf(t, sizeof(t), "via %s", p.via);
    else
        snprintf(t, sizeof(t), "heard directly");
    gfxFull_text(TALL_LEFT, 104, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted, t);

    int y = 119;
    if (p.located) {
        char where[20] = "-", speed[16] = "-", third[16] = "-";
        char away[12] = "Away";
        const bool far = _ui_aprsWhere(where, sizeof(where), &p);
        char *point = strrchr(where, ' ');
        if (far && point != NULL) {
            /* The direction by the label: both don't fit below it */
            snprintf(away, sizeof(away), "Away %.2s", point + 1);
            *point = '\0';
        }
        const bool wind = p.kind == APRS_WEATHER;
        if (p.moving || wind)
            snprintf(speed, sizeof(speed), "%u km/h", p.speed);
        if (p.moving && p.speed > 0)
            snprintf(third, sizeof(third), "%u deg", p.course);
        if (p.measured)
            snprintf(third, sizeof(third), "%d C", p.celsius);
        const struct tallDetail details[] = {
            { away, where, far ? color_white : mdMuted },
            { wind ? "Wind" : "Speed", speed,
              p.moving || wind ? color_white : mdMuted },
            { wind ? "Outside" : "Heading", third,
              third[0] != '-' || p.measured ? color_white : mdMuted },
        };
        tall_details(y, details, 3);
        y += TALL_DETAILS_H(1) + 22;
        _ui_aprsDegrees(lat, sizeof(lat), p.latitude, 'N', 'S');
        _ui_aprsDegrees(lon, sizeof(lon), p.longitude, 'E', 'W');
        gfxFull_text(TALL_LEFT, y, FULL_9PT, TEXT_ALIGN_LEFT, mdMuted, lat);
        gfxFull_text(TALL_RIGHT, y, FULL_9PT, TEXT_ALIGN_RIGHT, mdMuted, lon);
        y += 6;
    }
    if (p.kind == APRS_MESSAGE)
        snprintf(t, sizeof(t), "To %s", p.to);
    else
        snprintf(t, sizeof(t), "It says");
    if (p.text[0] != '\0') {
        tall_section(y + 18, mdMuted, t);
        tall_wrap(y + 40, FULL_10PT, 20, color_white, p.text);
    }
    _ui_frameDraw(ui_state);
}

/* ---- Menu > Pagers ---- */

/** Where the message chosen is in the list, 0 if it is not there */
uint8_t _ui_pagerIndex(const ui_state_t *ui_state)
{
    struct pocsagPage p;
    uint16_t id;
    if (ui_state->pager_id != 0)
        for (uint8_t i = 0; fmData_page(i, &p, NULL, &id); i++)
            if (id == ui_state->pager_id)
                return i;
    return 0;
}

/** The frequency listened to */
uint32_t _ui_pagerHz(const ui_state_t *ui_state)
{
    return ui_state->pager_here ? last_state.channel.rx_frequency : PAGER_HZ;
}

void _ui_drawPagerList(ui_state_t *ui_state)
{
    const uint8_t on = _ui_pagerIndex(ui_state);
    const uint8_t rows = TALL_ROWS(60);
    const uint8_t first = on < rows ? 0 : (uint8_t)(on - rows + 1);
    const uint32_t hz = _ui_pagerHz(ui_state);
    struct pocsagPage p;
    uint32_t age;
    char t[24], sub[POCSAG_TEXT];
    const bool any = fmData_page(0, &p, NULL, NULL);

    gfx_clearScreen();
    _ui_frameMode("Pagers");
    _ui_frameKeys(any ? "Read" : NULL, "Back");

    snprintf(t, sizeof(t), "%lu.%04lu", (unsigned long)(hz / 1000000),
             (unsigned long)(hz % 1000000 / 100));
    gfxFull_text(TALL_LEFT, 48, FULL_10PT, TEXT_ALIGN_LEFT,
                 fmData_paging() ? mdVoice : color_white, t);
    gfxFull_text(TALL_RIGHT, 48, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted,
                 ui_state->pager_sound ? "#  Speaker on" : "#  Speaker off");
    if (!any) {
        gfxFull_text(TALL_LEFT, 92, FULL_10PT, TEXT_ALIGN_LEFT, color_white,
                     fmData_paging() ? "Receiving" : "Listening");
        gfxFull_text(TALL_LEFT, 116, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                     ui_state->pager_here
                         ? "On the main screen's frequency."
                         : "The amateur pager channel.");
        gfxFull_text(TALL_LEFT, 134, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                     ui_state->pager_here ? "Left, right: amateur pagers."
                                          : "Left, right: main frequency.");
    }
    for (uint8_t i = 0; i < rows; i++) {
        char address[12];
        if (!fmData_page((uint8_t)(first + i), &p, &age, NULL))
            break;
        snprintf(address, sizeof(address), "%lu", (unsigned long)p.address);
        snprintf(sub, sizeof(sub), "%s",
                 p.kind == POCSAG_TONE ? "Beep only" : p.text);
        tall_fit(sub, FULL_8PT, TALL_RIGHT - TALL_LEFT - 8);
        _ui_mdAge(t, sizeof(t), (long long)age * 1000);
        const struct tallRow row = {
            .left = address, .leftColour = color_white,
            .right = t,      .rightColour = mdMuted,
            .sub = sub,      .subColour = mdMuted,
        };
        tall_row(60 + i * TALL_ROW_H, first + i == on, &row);
    }
    _ui_frameDraw(ui_state);
}

void _ui_drawPagerDetail(ui_state_t *ui_state)
{
    struct pocsagPage p;
    uint32_t age;
    char t[40];

    gfx_clearScreen();
    _ui_frameMode("Pagers");
    _ui_frameKeys(NULL, "Back");
    if (!fmData_page(_ui_pagerIndex(ui_state), &p, &age, NULL)) {
        _ui_frameDraw(ui_state);
        return;
    }

    tall_block(29, 86, false);
    gfxFull_text(TALL_LEFT, 46, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted, "To pager");
    _ui_mdAge(t, sizeof(t), (long long)age * 1000);
    gfxFull_text(TALL_RIGHT, 46, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted, t);
    snprintf(t, sizeof(t), "%lu", (unsigned long)p.address);
    gfxFull_text(TALL_LEFT, 79, FULL_18PT, TEXT_ALIGN_LEFT, color_white, t);
    snprintf(t, sizeof(t), "%u baud  Function %u", p.baud, p.function + 1);
    gfxFull_text(TALL_LEFT, 104, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted, t);

    if (p.kind == POCSAG_TONE) {
        gfxFull_text(TALL_LEFT, 142, FULL_10PT, TEXT_ALIGN_LEFT, color_white,
                     "Beep only");
    } else {
        tall_section(137, mdMuted,
                     p.kind == POCSAG_NUMBER ? "Number" : "Message");
        tall_wrap(159, FULL_10PT, 20, color_white, p.text);
        if (p.cut)
            gfxFull_text(TALL_LEFT, 285, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                         "Parts of it were not received.");
    }
    _ui_frameDraw(ui_state);
}

#ifdef CONFIG_ACARS
/* ---- Menu > Aircraft ---- */

/* The text of a message, on its own page: from here, lines this far apart */
#define ACARS_TEXT_Y 176
#define ACARS_PITCH  18

/** Where the message chosen is in the list, 0 if it is not there */
uint8_t _ui_acarsIndex(const ui_state_t *ui_state)
{
    struct acarsNote n;
    if (ui_state->acars_id != 0)
        for (uint8_t i = 0; fmData_aircraft(i, &n, NULL, 0, NULL, 0); i++)
            if (n.id == ui_state->acars_id)
                return i;
    return 0;
}

/** The frequency listened to */
uint32_t _ui_acarsHz(const ui_state_t *ui_state)
{
    return ui_state->acars_at >= ACARS_PRESETS
               ? last_state.channel.rx_frequency
               : acars_hz(ui_state->acars_at);
}

/**
 * The text in lines: each line break as sent, long ones broken between words.
 *
 * @param from: the first line drawn; -1 to only count.
 * @return how many there are.
 */
static uint8_t _ui_acarsWrap(uint8_t index, int from)
{
    struct acarsNote n;
    char line[48];
    unsigned at = 0, count = 0;
    int y = ACARS_TEXT_Y;

    while (fmData_aircraft(index, &n, NULL, at, line, sizeof(line))
           && line[0] != '\0') {
        size_t fit = 0, space = 0;
        const size_t len = strlen(line);
        for (size_t i = 1; i <= len && line[i - 1] != '\n'; i++) {
            const char next = line[i];
            line[i] = '\0';
            const bool wide =
                gfxFull_width(FULL_9PT, line) > TALL_RIGHT - TALL_LEFT;
            line[i] = next;
            if (wide)
                break;
            fit = i;
            if (next == ' ')
                space = i;
        }
        /* The rest of this line, its break included */
        size_t take = fit;
        if (line[fit] == '\n') {
            take++;
        } else if (fit < len && space != 0) {
            fit = space;
            take = space + 1;
        }
        line[fit] = '\0';
        if (from >= 0 && (int)count >= from && y < TALL_FOOT_Y - 3) {
            gfxFull_text(TALL_LEFT, y, FULL_9PT, TEXT_ALIGN_LEFT,
                         color_white, line);
            y += ACARS_PITCH;
        }
        count++;
        if (take == 0 || count == 255)
            break;
        at += take;
    }
    return (uint8_t)count;
}

/** @return the text's lines; in `shown` how many the page takes */
uint8_t _ui_acarsLines(const ui_state_t *ui_state, uint8_t *shown)
{
    *shown = (TALL_FOOT_Y - 4 - ACARS_TEXT_Y) / ACARS_PITCH + 1;
    return _ui_acarsWrap(_ui_acarsIndex(ui_state), -1);
}

void _ui_drawAircraftList(ui_state_t *ui_state)
{
    const uint8_t on = _ui_acarsIndex(ui_state);
    const uint8_t rows = TALL_ROWS(76);
    const uint8_t first = on < rows ? 0 : (uint8_t)(on - rows + 1);
    const uint32_t hz = _ui_acarsHz(ui_state);
    struct acarsNote n;
    uint32_t age;
    char t[32], sub[64], text[40];
    const bool any = fmData_aircraft(0, &n, NULL, 0, NULL, 0);

    gfx_clearScreen();
    _ui_frameMode("Aircraft");
    _ui_frameKeys(any ? "Read" : NULL, "Back");

    snprintf(t, sizeof(t), "%lu.%03lu", (unsigned long)(hz / 1000000),
             (unsigned long)(hz % 1000000 / 1000));
    gfxFull_text(TALL_LEFT, 48, FULL_10PT, TEXT_ALIGN_LEFT,
                 fmData_acarsReceiving() ? mdVoice : color_white, t);
    gfxFull_text(TALL_RIGHT, 48, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted,
                 ui_state->acars_sound ? "#  Speaker on" : "#  Speaker off");
    gfxFull_text(TALL_LEFT, 66, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                 acars_where(ui_state->acars_at));
    gfxFull_text(TALL_RIGHT, 66, FULL_8PT, TEXT_ALIGN_RIGHT,
                 ui_state->acars_scan ? color_white : mdMuted,
                 ui_state->acars_scan ? "*  Scanning" : "*  Scan");
    if (!any) {
        gfxFull_text(TALL_LEFT, 108, FULL_10PT, TEXT_ALIGN_LEFT, color_white,
                     fmData_acarsReceiving() ? "Receiving" : "Listening");
        tall_wrap(132, FULL_8PT, 18, mdMuted,
                  "Messages between airliners and the ground.");
        tall_wrap(176, FULL_8PT, 18, mdMuted,
                  "Left, right: other frequencies.");
    }
    for (uint8_t i = 0; i < rows; i++) {
        if (!fmData_aircraft((uint8_t)(first + i), &n, &age, 0, text,
                             sizeof(text)))
            break;
        for (char *c = text; *c != '\0'; c++)
            if (*c == '\n')
                *c = ' ';
        const char *says = acars_meaning(n.label);
        snprintf(sub, sizeof(sub), "%s%s%s", n.flight,
                 n.flight[0] != '\0' ? "  " : "",
                 text[0] != '\0' ? text : says != NULL ? says : "No text");
        tall_fit(sub, FULL_8PT, TALL_RIGHT - TALL_LEFT - 8);
        char when[8];
        _ui_mdAge(when, sizeof(when), (long long)age * 1000);
        if (n.count > 1)
            snprintf(t, sizeof(t), "x%u  %s  %s", n.count, n.label, when);
        else
            snprintf(t, sizeof(t), "%s  %s", n.label, when);
        const struct tallRow row = {
            .left = n.reg, .leftColour = color_white,
            .right = t,    .rightColour = mdMuted,
            .sub = sub,    .subColour = mdMuted,
        };
        tall_row(76 + i * TALL_ROW_H, first + i == on, &row);
    }
    _ui_frameDraw(ui_state);
}

void _ui_drawAircraftDetail(ui_state_t *ui_state)
{
    const uint8_t on = _ui_acarsIndex(ui_state);
    struct acarsNote n;
    uint32_t age;
    char t[40];

    gfx_clearScreen();
    _ui_frameMode("Aircraft");
    _ui_frameKeys(NULL, "Back");
    if (!fmData_aircraft(on, &n, &age, 0, NULL, 0)) {
        _ui_frameDraw(ui_state);
        return;
    }
    const bool down = n.block >= '0' && n.block <= '9';

    tall_block(29, 108, false);
    gfxFull_text(TALL_LEFT, 46, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                 down ? "From the aircraft" : "To the aircraft");
    _ui_mdAge(t, sizeof(t), (long long)age * 1000);
    gfxFull_text(TALL_RIGHT, 46, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted, t);
    gfxFull_text(TALL_LEFT, 77, FULL_18PT, TEXT_ALIGN_LEFT, color_white,
                 n.reg);
    gfxFull_text(TALL_RIGHT, 77, FULL_12PT, TEXT_ALIGN_RIGHT, color_white,
                 n.flight);

    const char *says = acars_meaning(n.label);
    snprintf(t, sizeof(t), "%s  %s", n.label,
             says != NULL ? says : "Label");
    gfxFull_text(TALL_LEFT, 99, FULL_8PT, TEXT_ALIGN_LEFT, color_white, t);
    if (n.count > 1)
        snprintf(t, sizeof(t), "Block %c, heard %u times", n.block, n.count);
    else
        snprintf(t, sizeof(t), "Block %c", n.block);
    gfxFull_text(TALL_LEFT, 116, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted, t);
    snprintf(t, sizeof(t), "%lu.%03lu MHz", (unsigned long)(n.hz / 1000000),
             (unsigned long)(n.hz % 1000000 / 1000));
    gfxFull_text(TALL_LEFT, 132, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted, t);
    snprintf(t, sizeof(t), "%d dBm", n.rssi);
    gfxFull_text(TALL_RIGHT, 132, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted, t);

    if (n.length == 0) {
        gfxFull_text(TALL_LEFT, ACARS_TEXT_Y - 12, FULL_10PT, TEXT_ALIGN_LEFT,
                     mdMuted, "No text");
    } else {
        tall_section(155, mdMuted, n.more ? "Text, more to come" : "Text");
        _ui_acarsWrap(on, ui_state->acars_line);
        uint8_t shown;
        const uint8_t lines = _ui_acarsLines(ui_state, &shown);
        if (lines > shown) {
            /* How far down it is scrolled */
            const int top = ACARS_TEXT_Y - 12, high = TALL_FOOT_Y - 6 - top;
            tall_box(TALL_W - 4, top + high * ui_state->acars_line / lines, 2,
                     high * shown / lines, 1, mdMuted);
        }
    }
    _ui_frameDraw(ui_state);
}
#endif

#ifdef CONFIG_FM_SSTV
/* ---- Menu > Pictures ---- */

#define PICTURE_Y 58

uint32_t _ui_sstvHz(const ui_state_t *ui_state)
{
    return ui_state->sstv_at == 0   ? last_state.channel.rx_frequency
           : ui_state->sstv_at == 1 ? 145800000
                                    : 144500000;
}

static void _ui_paintPicture(void)
{
    const struct sstv *s = fmData_sstv();
    if (s == NULL)
        return;
    for (int y = 0; y < s->rows; y++)
        gfxFull_pixels(0, PICTURE_Y + y, SSTV_WIDTH,
                       &s->picture[y * SSTV_WIDTH]);
}

#ifdef CONFIG_REPLAY_SAVED
/** When something was saved, in local time */
static void _ui_savedDate(char *t, size_t len, datetime_t when)
{
    if (when.month == 0) {
        snprintf(t, len, "saved");
        return;
    }
    const datetime_t w =
        utcToLocalTime(when, last_state.settings.utc_timezone);
    snprintf(t, len, "%d/%d %02d:%02d", w.month, w.date, w.hour, w.minute);
}
#endif

#ifdef CONFIG_SAVED_PICTURES
/* The one viewed */
static uint8_t viewSlot, viewRows;
#ifdef CONFIG_SSTV_TX
static uint8_t viewMode; /* Being sent */
#endif

static void _ui_paintSaved(void)
{
    uint16_t line[SSTV_WIDTH];
    int y = gfxFull_bandTop() - PICTURE_Y;
    for (int end = y + GFX_BAND_ROWS; y < end && y < viewRows; y++)
        if (y >= 0 && pictures_row(viewSlot, y, line))
            gfxFull_pixels(0, PICTURE_Y + y, SSTV_WIDTH, line);
}

/* What a key just did, or what was done (ui.c) */
extern const char *keyNoteText;
extern long long keyNoteUntil;

/** What was just done, or else `text`, above the key hints */
static void _ui_pictureNote(const char *text, int y)
{
    const bool note = keyNoteText != NULL && getTick() < keyNoteUntil;
    gfxFull_text(TALL_LEFT, y, FULL_8PT, TEXT_ALIGN_LEFT,
                 note ? yellow_fab413 : mdMuted, note ? keyNoteText : text);
}

/** Pictures > Saved: the newest first, or one of them */
void _ui_drawSavedPictures(ui_state_t *ui_state)
{
    const uint8_t total = pictures_count();
    if (ui_state->menu_selected >= total)
        ui_state->menu_selected = (total > 0) ? total - 1 : 0;
    const uint8_t on = ui_state->menu_selected;
    const bool view = state.ui_screen == PICTURE_VIEW;
    struct pictureInfo info;
    char t[24];

    gfx_clearScreen();
    if (view && pictures_info(on, &info)) {
        _ui_frameMode(info.mode);
        viewSlot = info.slot;
        viewRows = info.rows;
        gfxFull_paint(PICTURE_Y, info.rows, _ui_paintSaved);
        _ui_savedDate(t, sizeof(t), info.when);
        _ui_pictureNote(t, 270);
        snprintf(t, sizeof(t), "%u / %u", on + 1, total);
        gfxFull_text(TALL_RIGHT, 270, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted, t);
    } else {
        _ui_frameMode("Saved");
        if (total == 0)
            tall_wrap(60, FULL_9PT, 20, mdMuted,
                      "Pictures you save are kept here.");
        int y = TALL_BAR_H + 6;
        for (uint8_t i = 0; i < total && pictures_info(i, &info);
             i++, y += TALL_ROW_H) {
            _ui_savedDate(t, sizeof(t), info.when);
            const struct tallRow row = {
                .left = info.mode, .leftColour = color_white,
                .right = t, .rightColour = mdMuted,
                .sub = info.broken ? "Signal lost" : "Complete",
                .subColour = mdMuted,
            };
            tall_row(y, i == on, &row);
        }
        snprintf(t, sizeof(t), "%u of %u used", total, PICTURES_MAX);
        _ui_pictureNote(t, TALL_FOOT_Y - 6);
    }
#ifdef CONFIG_SSTV_TX
    _ui_frameKeys(total == 0 ? NULL : view ? "Send" : "View", "Back");
#else
    _ui_frameKeys((view || total == 0) ? NULL : "View", "Back");
#endif
    if (total > 0)
        _ui_frameCentre("Hold * Delete");
    _ui_frameDraw(ui_state);
}
#endif

#ifdef CONFIG_SSTV_TX
/** A saved picture on its way out, or about to be */
void _ui_drawSendPicture(ui_state_t *ui_state, const char *why)
{
    const bool sending = sstvTx_sending();
    const char *done = sstvTx_result();
    const uint8_t mode = sending ? viewMode : ui_state->sstv_mode;
    const uint32_t hz = last_state.channel.tx_frequency;
    const uint32_t s = (sstvTx_ms(mode) + 500) / 1000;
    char t[32];

    viewMode = mode;
    gfx_clearScreen();
    _ui_frameMode("Send picture");
    snprintf(t, sizeof(t), "%lu.%04lu MHz", (unsigned long)(hz / 1000000),
             (unsigned long)(hz % 1000000 / 100));
    gfxFull_text(TALL_LEFT, 48, FULL_10PT, TEXT_ALIGN_LEFT,
                 sending ? mdTx : color_white, t);
    gfxFull_text(TALL_RIGHT, 48, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted,
                 "FM");
    gfxFull_paint(PICTURE_Y, viewRows, _ui_paintSaved);

    if (sending) {
        const uint8_t p = sstvTx_percent();
        snprintf(t, sizeof(t), "Sending %s", sstvTx_name(mode));
        gfxFull_text(TALL_LEFT, 270, FULL_9PT, TEXT_ALIGN_LEFT, mdTx, t);
        snprintf(t, sizeof(t), "%u%%", p);
        gfxFull_text(TALL_RIGHT, 270, FULL_9PT, TEXT_ALIGN_RIGHT, mdMuted, t);
        tall_box(TALL_LEFT, 282, TALL_W - 2 * TALL_LEFT, 4, 1, tallRule);
        if (p != 0)
            tall_box(TALL_LEFT, 282, (TALL_W - 2 * TALL_LEFT) * p / 100, 4, 1,
                     mdTx);
    } else {
        snprintf(t, sizeof(t), "< %s >", sstvTx_name(mode));
        gfxFull_text(TALL_LEFT, 270, FULL_9PT, TEXT_ALIGN_LEFT, color_white, t);
        if (s < 60)
            snprintf(t, sizeof(t), "%lu s", (unsigned long)s);
        else
            snprintf(t, sizeof(t), "%lu:%02lu min", (unsigned long)(s / 60),
                     (unsigned long)(s % 60));
        gfxFull_text(TALL_RIGHT, 270, FULL_9PT, TEXT_ALIGN_RIGHT, mdMuted, t);
        gfxFull_text(TALL_LEFT, 288, FULL_8PT, TEXT_ALIGN_LEFT,
                     why != NULL ? yellow_fab413 : mdMuted,
                     why != NULL    ? why
                     : done != NULL ? done
                                    : "Needs a licence. PTT stops it.");
    }
    _ui_frameKeys((sending || why != NULL) ? NULL : "Send",
                  sending ? "Stop" : "Back");
    _ui_frameDraw(ui_state);
}
#endif

void _ui_drawPictures(ui_state_t *ui_state)
{
    static const char *const places[SSTV_PLACES] = { "Main frequency",
                                                     "Space station",
                                                     "Europe" };
    const struct sstv *s = fmData_sstv();
    const uint32_t hz = _ui_sstvHz(ui_state);
    char t[40];

    gfx_clearScreen();
    _ui_frameMode("Pictures");
    snprintf(t, sizeof(t), "%lu.%04lu", (unsigned long)(hz / 1000000),
             (unsigned long)(hz % 1000000 / 100));
    gfxFull_text(TALL_LEFT, 48, FULL_10PT, TEXT_ALIGN_LEFT, color_white, t);
    gfxFull_text(TALL_RIGHT, 48, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted,
                 ui_state->sstv_sound ? "#  Speaker on" : "#  Speaker off");

#ifdef CONFIG_SAVED_PICTURES
    const bool whole = s != NULL && s->name != NULL && s->row != 0
                    && s->state != SSTV_RECEIVING;
    _ui_frameKeys(whole ? "Save" : NULL, "Back");
    _ui_frameCentre("* Saved");
#else
    _ui_frameKeys(NULL, "Back");
#endif

    if (!platform_extraRam()) {
        tall_wrap(92, FULL_10PT, 20, mdMuted,
                  "A picture needs the extra memory. Turn it on in "
                  "Settings > Extra memory.");
        _ui_frameDraw(ui_state);
        return;
    }

    const bool any = s != NULL && s->name != NULL;
    const bool now = any && s->state == SSTV_RECEIVING;
    if (any) {
        gfxFull_paint(PICTURE_Y, SSTV_ROWS, _ui_paintPicture);
    } else {
        gfxFull_text(TALL_LEFT, 92, FULL_10PT, TEXT_ALIGN_LEFT, color_white,
                     s != NULL && s->state == SSTV_HEADER ? "Receiving"
                                                          : "Listening");
        tall_wrap(116, FULL_8PT, 18, mdMuted,
                  "A picture is drawn here as it comes in. One that has begun "
                  "already is not shown.");
        tall_wrap(180, FULL_8PT, 18, mdMuted, "Left, right: other frequencies.");
    }

    if (any)
        gfxFull_text(TALL_LEFT, 270, FULL_9PT, TEXT_ALIGN_LEFT, color_white,
                     s->name);
    if (now)
        snprintf(t, sizeof(t), "%u%%",
                 s->rows ? (unsigned)s->row * 100 / s->rows : 0u);
    else
        snprintf(t, sizeof(t), "%s",
                 !any ? "" : s->broken ? "Signal lost" : "Complete");
    gfxFull_text(TALL_RIGHT, 270, FULL_9PT, TEXT_ALIGN_RIGHT,
                 now ? mdVoice : mdMuted, t);
    snprintf(t, sizeof(t), "%s", places[ui_state->sstv_at % SSTV_PLACES]);
#ifdef CONFIG_SAVED_PICTURES
    _ui_pictureNote(t, 288);
#else
    gfxFull_text(TALL_LEFT, 288, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted, t);
#endif
    _ui_frameDraw(ui_state);
}
#endif
#endif

void _ui_drawWeather(ui_state_t *ui_state)
{
    const bool finding = ui_state->weather_finding;
    const bool rx = !finding && rtx_rxSquelchOpen();
    const uint8_t on = ui_state->weather_ch;
    const int16_t rssi = ui_state->weather_rssi[on];
#ifdef CONFIG_FM_DATA
    const bool quiet = ui_state->weather_quiet;
#else
    const bool quiet = false;
#endif
    char t[12];

    gfx_clearScreen();
    _ui_frameMode("Weather");
    _ui_frameKeys("Find", "Back");
    if (finding)
        _ui_framePill(UI_PILL_SCAN);

    tall_block(29, 101, false);
    tall_block(134, 159, false);
    snprintf(t, sizeof(t), "Channel %u", on + 1);
    gfxFull_text(TALL_LEFT, 46, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted, t);
    gfxFull_text(TALL_RIGHT, 46, FULL_8PT, TEXT_ALIGN_RIGHT,
                 finding ? yellow_fab413 : rx ? mdVoice : mdMuted,
                 finding ? "Finding"
                 : quiet ? "Alerts only"
                 : rx    ? "Receiving"
                         : "Nothing heard");
    tall_freq(6, 95, FULL_24PT, weather_hz(on),
              finding ? mdMuted : rx ? mdVoice : color_white);
    tall_edge(29, 101, rssi, last_state.settings.sqlLevel,
              rx ? mdVoice : mdMuted, rssi != 0);
    tall_reading(121, rssi, rx ? mdVoice : mdMuted, rssi != 0);

#ifdef CONFIG_FM_DATA
    struct sameAlert alert;
    if (!finding && fmData_alert(&alert, NULL)) {
        _ui_weatherAlert(&alert);
        _ui_frameDraw(ui_state);
        return;
    }
#endif
    /* All of them, and how strong each was when last looked at */
    for (uint8_t i = 0; i < WEATHER_CHANNELS; i++) {
        const int y = 156 + i * 22;
        const int16_t level = ui_state->weather_rssi[i];
        snprintf(t, sizeof(t), "%u", i + 1);
        gfxFull_text(TALL_LEFT, y, FULL_9PT, TEXT_ALIGN_LEFT, mdMuted, t);
        snprintf(t, sizeof(t), "%lu.%03lu",
                 (unsigned long)(weather_hz(i) / 1000000),
                 (unsigned long)(weather_hz(i) % 1000000 / 1000));
        gfxFull_text(32, y, FULL_9PT, TEXT_ALIGN_LEFT,
                     i != on ? mdMuted : rx ? mdVoice : color_white, t);
        if (level == 0)
            continue;
        const int w = level <= -127 ? 0 : level > -57 ? 70 : level + 127;
        tall_box(120, y - 9, w, 8, 1, i == on && rx ? mdVoice : mdMuted);
        tall_sLevel(t, sizeof(t), level);
        gfxFull_text(TALL_RIGHT, y, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted, t);
    }
    _ui_frameDraw(ui_state);
}
#endif

#ifdef CONFIG_UI_TALL
void _ui_tallPieces(int y, const channel_t *ch, const color_t *colour)
{
    struct mdPiece p[FM_PIECES];
    size_t n = _ui_fmPieces(ch, p);
    int x = TALL_LEFT;
    for (size_t i = 0; i < n; i++) {
        /* Settings, not something happening: no colour. The width and the
         * power, always first and last, are grey */
        const color_t c = colour != NULL ? *colour
                        : (i == 0 || i + 1 == n) ? mdMuted
                                                 : color_white;
        gfxFull_text(x, y, FULL_8PT, TEXT_ALIGN_LEFT, c, p[i].text);
        x += gfxFull_width(FULL_8PT, p[i].text) + 10;
    }
}

/** The step as text */
static void _ui_tallStep(char *text, size_t len)
{
    char k[12];
    freq_stepKhz(k, sizeof(k), freq_steps[last_state.step_index]);
    /* 12.50 is 12.5 */
    size_t n = strlen(k);
    if (strchr(k, '.') != NULL && n > 0 && k[n - 1] == '0')
        k[n - 1] = '\0';
    snprintf(text, len, "%sk", k);
}

/** What a frequency is received as: the kind of station for AM */
static const char *_ui_kindName(uint32_t hz, bool am)
{
    if (!am)
        return "FM";
    return (hz >= 108000000 && hz < 137000000) ? "Airband" : "AM";
}

const char *_ui_zoneText(uint8_t side)
{
#ifdef CONFIG_CHLIST
    if (chlist_zoneCount() == 0)
        return NULL;
    int zone = last_state.bank_enabled ? last_state.bank : -1;
#ifdef CONFIG_SIDES
    if (side != 0)
        zone = last_state.settings.sideZone[side - 1] - 1;
#endif
    const char *name = zone >= 0 ? chlist_zoneName((size_t)zone) : NULL;
    return name != NULL ? name : "All channels";
#else
    return NULL;
#endif
}

/** What scanning does now. The channel is on the screen already. */
static void _ui_tallScanText(const ui_state_t *ui_state, char *text,
                             size_t len)
{
    snprintf(text, len, "%s",
             ui_state->scan_stopped   ? "Paused"
             : ui_state->scan_dir > 0 ? "Scan up"
                                      : "Scan down");
}

static void _ui_mdDuration(char *buf, size_t len, long long ms);

/** A block's texts, kept until it is drawn */
struct tallFmText {
    char tone[24], shift[12], step[16], power[12], squelch[8];
};

/**
 * What an FM or AM channel is set to. A frequency tuned by hand has all of
 * it; a channel only what is in use.
 */
static void _ui_tallFmLines(struct tallSide *s, struct tallFmText *b,
                            const channel_t *ch, bool named, bool three)
{
    char t[10], r[10];
    const char *toneLabel = "Tone";

    _ui_toneName(t, sizeof(t), ch->fm.txTone, ch->txDcs, ch->txDcsInv);
    _ui_toneName(r, sizeof(r), ch->fm.rxTone, ch->rxDcs, ch->rxDcsInv);
    const bool sends = ch->fm.txToneEn && !ch->am;
    const bool needs = ch->fm.rxToneEn && !ch->am;
    snprintf(b->tone, sizeof(b->tone), "Off");
    if (sends && needs) {
        if (strcmp(t, r) == 0)
            snprintf(b->tone, sizeof(b->tone), "%s", t);
        else
            snprintf(b->tone, sizeof(b->tone), "%s/%s", t, r);
    } else if (sends) {
        toneLabel = "TX";
        snprintf(b->tone, sizeof(b->tone), "%s", t);
    } else if (needs) {
        toneLabel = "RX";
        snprintf(b->tone, sizeof(b->tone), "%s", r);
    }

    const int32_t d = (int32_t)(ch->tx_frequency - ch->rx_frequency);
    const unsigned long a = (unsigned long)(d < 0 ? -d : d);
    snprintf(b->shift, sizeof(b->shift), "None");
    if (a >= 1000000 && a % 1000000 < 100000)
        snprintf(b->shift, sizeof(b->shift), "%c%luM", d < 0 ? '-' : '+',
                 a / 1000000);
    else if (a >= 1000000)
        snprintf(b->shift, sizeof(b->shift), "%c%lu.%luM", d < 0 ? '-' : '+',
                 a / 1000000, a % 1000000 / 100000);
    else if (a != 0)
        snprintf(b->shift, sizeof(b->shift), "%c%luk", d < 0 ? '-' : '+',
                 a / 1000);
    _ui_tallStep(b->step, sizeof(b->step));
    if (ch->rx_only || ch->am || !txBand_rated(ch->tx_frequency))
        snprintf(b->power, sizeof(b->power), "RX only");
    else
        _ui_powerText(b->power, sizeof(b->power), ch->power, " W");
    snprintf(b->squelch, sizeof(b->squelch), "SQ %u",
             last_state.settings.sqlLevel);

    const struct tallDetail width = {
        "", ch->am ? "AM" : ch->bandwidth == BW_12_5 ? "12.5k" : "25k",
        mdMuted
    };
    struct tallDetail *p = s->line[0];
    if (!ch->am && (!named || sends || needs))
        *p++ = (struct tallDetail){ three ? "" : toneLabel, b->tone,
                                    sends || needs ? color_white : mdMuted };
    if (!ch->am && (!named || a != 0))
        *p++ = (struct tallDetail){ three ? "" : "Shift", b->shift,
                                    a != 0 ? color_white : mdMuted };
    /* The one line of three blocks has the most of it */
    if (three && !named) {
        s->line[0][0].label = "Tone";
        s->line[0][1].label = "Shift";
    }
    if (three)
        *p++ = width;
    else if (!named || p == s->line[0])
        *p++ = (struct tallDetail){ "Step", b->step, color_white };
    s->line[1][0] = width;
    s->line[1][1] = (struct tallDetail){ "", b->power, mdMuted };
    s->line[1][2] = (struct tallDetail){ "", b->squelch, mdMuted };
}

/**
 * The main screen of FM on a tall screen (ui/ui_tall.h): the frequencies
 * listened to, each in its block with its kind and what it is set to.
 *
 * @param txMs: how long it has transmitted, below 0 if it does not.
 */
static void _ui_drawFmTall(const ui_state_t *ui_state, bool memory, bool rx,
                           uint32_t txHz, long long txMs)
{
    static const char *const letters[] = { "A", "B", "C" };
    const bool tx = txMs >= 0;
    const uint8_t sides = ui_state->scan_on ? 1 : _ui_dwSides(&last_state);
    /* The one to use, and the one tuned now: 0 A, 1 B, 2 C */
    const uint8_t use = last_state.dwSide % sides;
    /* The one on the second receiver, at the same time */
    uint8_t also = 0xff;
    bool alsoRx = false;
    rssi_t alsoRssi = -127;
#ifdef CONFIG_SIDES
    if (sides > 1 && !tx) {
        also = last_state.sideSecond;
        alsoRx = rtx_secondOpen(&alsoRssi) && also != SIDE_NONE;
    }
#endif
#ifdef CONFIG_SIDES
    const uint8_t tuned = last_state.sideTuned % sides;
#else
    const uint8_t tuned =
        tx                        ? use
        : last_state.watchHz == 0 ? 0
                                  : (uint8_t)((use + ui_state->dw.other)
                                              % sides);
#endif
    int y = 29;

    for (uint8_t side = 0; side < sides; side++) {
        channel_t ch = last_state.channel;
        const bool here = side == tuned || side == also;
        const bool hears = side == also ? alsoRx : here && rx;
        const bool sends = side == tuned && tx;
        const color_t live = sends ? mdTx : hears ? mdVoice : color_white;
        bool named = memory;
        struct tallFmText texts;
        char where[12] = "VFO", state[24] = "Listening";
        unsigned number = last_state.channel_number;
        if (side != 0) {
#ifdef CONFIG_SIDES
            ch = ui_sides.ch[side - 1];
            number = ui_sides.number[side - 1];
            named = number != 0;
#else
            /* B and C have no tone and no shift, the rest is A's
             * (threads.c) */
            ch.rx_frequency = _ui_dwFreq(&last_state, side);
            ch.tx_frequency = ch.rx_frequency;
            ch.fm.rxToneEn = 0;
            ch.fm.txToneEn = 0;
            named = false;
#endif
        }
        if (named)
            snprintf(where, sizeof(where), "Ch %u", number);
        struct tallSide s = {
            .letter = letters[side],
            .picked = side == use,
            .outlined = side == use && (sides > 1 || tx),
            .mode = _ui_kindName(ch.rx_frequency, ch.am),
            .where = where,
            .state = here ? state : NULL,
            .stateColour = sends || hears ? live : mdMuted,
            .name = named ? ch.name : NULL,
            .hz = sends ? txHz : ch.rx_frequency,
            .colour = live,
            .rssi = side == also ? alsoRssi : last_state.rssi,
            .squelch = last_state.settings.sqlLevel,
            .meterColour = sends || hears ? live : mdMuted,
            .signal = here,
            .level = sends ? (int)_ui_micBar() : -1,
        };
#ifdef CONFIG_VOX_TAP
        if (side == use && last_state.settings.voxLevel != 0 && !ch.am
            && !platform_micPlugged())
            snprintf(state, sizeof(state), "VOX ready");
#endif
        if (sends) {
            char d[12];
            _ui_mdDuration(d, sizeof(d), txMs);
            snprintf(state, sizeof(state), "Sending %s", d);
        } else if (hears) {
#ifdef CONFIG_FM_VSC_TAP
            const bool muted = side == use && fmData_waitsForSpeech();
#else
            const bool muted = false;
#endif
            snprintf(state, sizeof(state), muted ? "No speech" : "Receiving");
        } else if (ui_state->scan_on) {
            _ui_tallScanText(ui_state, state, sizeof(state));
            s.stateColour = yellow_fab413;
        }
#ifdef CONFIG_MORSE_ID
        /* The call sign, where it says that it listens */
        char id[MORSE_ID_MAX];
        if (here && !sends && !ui_state->scan_on
            && fmData_callSign(ch.rx_frequency, id))
            snprintf(state, sizeof(state), "ID %s", id);
#endif
        _ui_tallFmLines(&s, &texts, &ch, s.name != NULL, sides > 2);
        if (named) {
            s.zone = _ui_zoneText(side);
            s.zoneKeys = side == use && !tx && !ui_state->scan_on;
        }
        y = tall_side(y, (enum tallShare)(sides - 1), &s);
    }
    tall_heard(y);
}
#endif

#ifdef UI_SMALL
/** Tone, shift and step of a channel */
static void _ui_smFmDetails(struct smallDetail d[3], const channel_t *ch,
                            char tone[24], char shift[12], char step[16])
{
    char t[10], r[10], k[12];

    _ui_toneName(t, sizeof(t), ch->fm.txTone, ch->txDcs, ch->txDcsInv);
    _ui_toneName(r, sizeof(r), ch->fm.rxTone, ch->rxDcs, ch->rxDcsInv);
    const bool sends = ch->fm.txToneEn && !ch->am;
    const bool needs = ch->fm.rxToneEn && !ch->am;
    snprintf(tone, 24, "Off");
    if (sends && needs && strcmp(t, r) != 0)
        snprintf(tone, 24, "%s/%s", t, r);
    else if (sends || needs)
        snprintf(tone, 24, "%s", sends ? t : r);
    d[0].label = (sends && !needs) ? "TX tone" :
                 (needs && !sends) ? "RX tone" : "Tone";
    d[0].value = tone;
    d[0].colour = (sends || needs) ? color_white : mdMuted;

    const int32_t by = (int32_t)(ch->tx_frequency - ch->rx_frequency);
    const unsigned long a = (unsigned long)(by < 0 ? -by : by);
    if (ch->rx_only || ch->am)
        snprintf(shift, 12, "RX only");
    else if (a >= 1000000)
        snprintf(shift, 12, "%c%lu.%luM", by < 0 ? '-' : '+', a / 1000000,
                 a % 1000000 / 100000);
    else if (a != 0)
        snprintf(shift, 12, "%c%luk", by < 0 ? '-' : '+', a / 1000);
    else
        shift[0] = '\0'; /* Simplex: nothing to say */
    d[1].label = ""; /* Its sign tells what it is */
    d[1].value = shift;
    d[1].colour = (a != 0 && !ch->rx_only && !ch->am) ? color_white : mdMuted;

    freq_stepKhz(k, sizeof(k), freq_steps[last_state.step_index]);
    size_t n = strlen(k);
    if (strchr(k, '.') != NULL && k[n - 1] == '0')
        k[n - 1] = '\0'; /* 12.50 is 12.5 */
    snprintf(step, 16, "%sk", k);
    d[2].label = "Step";
    d[2].value = step;
    d[2].colour = color_white;
}

/** The main screen of FM, not transmitting (ui/ui_small.h) */
static void _ui_drawFmSmall(const ui_state_t *ui_state, bool memory, bool rx)
{
    const channel_t *ch = &last_state.channel;
    char place[32], doing[20], tone[24], shift[12], step[16], note[32];
    struct smallMain m = { .badge = "A", .thin = true, .hz = ch->rx_frequency,
                           .colour = rx ? mdVoice : color_white,
                           .doingColour = rx ? mdVoice : mdMuted };

    if (rx)
        snprintf(doing, sizeof(doing), "S%u", rssiToSlevel(last_state.rssi));
    /* Nothing when idle: the status tag says so */
    m.doing = rx ? doing : NULL;
    m.name = memory ? ch->name : NULL;
    _ui_smPlace(&m, place, sizeof(place), memory);
    _ui_smFmDetails(m.detail, ch, tone, shift, step);

#ifdef CONFIG_SCAN
    if (last_state.settings.dwEnabled && (last_state.settings.dwFreq != 0)
        && !ui_state->scan_on) {
        /* A, the channel, and B, the watch frequency: the one picked, which
         * transmits, has the outline and the filled badge */
        const bool onB = (last_state.watchHz != 0);
        const bool useB = (last_state.dwSide != 0);
        const struct smallSide a = {
            .badge = "A", .badgeColour = yellow_fab413, .picked = !useB,
            .place = place, .doing = onB ? NULL : m.doing,
            .doingColour = m.doingColour, .name = m.name, .hz = m.hz,
            .colour = onB ? color_white : m.colour,
        };
        const struct smallSide b = {
            .badge = "B", .badgeColour = mdGroup, .picked = useB,
            .place = "Watch", .doing = onB ? m.doing : NULL,
            .doingColour = m.doingColour, .hz = last_state.settings.dwFreq,
            .colour = onB ? m.colour : color_white,
        };
        channel_t used = *ch;
        if (useB) {
            /* B has no tone and no shift (threads.c) */
            used.tx_frequency = used.rx_frequency;
            used.fm.rxToneEn = used.fm.txToneEn = 0;
        }
        _ui_smFmDetails(m.detail, &used, tone, shift, step);
        small_side(18, &a);
        small_side(58, &b);
        small_line(99, m.detail);
        return;
    }
#endif
    /* Receiving, a scan stands still: the details are the channel's */
    if (!rx)
        _ui_smScan(ui_state, &m, note, sizeof(note), memory);

    m.section = "Last heard";
    char who[2][24], level[2][8], ago[2][16];
    struct smallHeard rows[2];
    for (uint8_t i = 0; i < 2; i++) {
        const struct heardEntry *e = heard_get(i);
        if (e == NULL)
            break;
        if (e->name[0] != '\0')
            snprintf(who[i], sizeof(who[i]), "%s", e->name);
        else
            _ui_mdFreq(who[i], sizeof(who[i]), e->hz);
        snprintf(level[i], sizeof(level[i]), "S%u", rssiToSlevel(e->rssi));
        _ui_mdAge(ago[i], sizeof(ago[i]), getTick() - e->when);
        rows[i] = (struct smallHeard){ who[i], color_white, level[i], mdMuted,
                                       ago[i] };
        m.nHeard++;
    }
    m.heard = rows;
    small_main(&m);
}
#endif

/** Those of the channel in use, on the first line */
static void _ui_drawFmInfo(void)
{
    struct mdPiece p[FM_PIECES];
    size_t n = _ui_fmPieces(&last_state.channel, p);
    point_t pos = layout.line1_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    pos.y += 2;
#endif
    if (ui_headerShown)
        pos.y += 10; /* Under the header (_ui_mdHeaderStd) */
    _ui_mdPieces(pos, FONT_SIZE_6PT, p, n);
}

/**
 * FM main screen: the settings in effect, then the channel name (memory
 * mode) or the frequency (VFO) large, green while receiving and red while
 * transmitting, and below it the frequency or channel; the meter shows the
 * signal against the squelch level, and the microphone when transmitting.
 */
static void _ui_mdDuration(char *buf, size_t len, long long ms);
static void _ui_mdHeaderStd(bool memory, const char *filter, point_t *l1,
                            point_t *big, point_t *small);

void _ui_drawFmMain(ui_state_t *ui_state, bool memory)
{
    const channel_t *ch = &last_state.channel;
    rtxStatus_t rtx = rtx_getCurrentStatus();
    /* PTT, or VOX */
    bool tx = (rtx.opStatus == TX);
    bool rx = !tx && rtx_rxSquelchOpen();
    color_t color = tx ? mdTx : (rx ? mdVoice : color_white);
    point_t big, small;
    char text[40], freq[16];

#ifdef CONFIG_UI_TALL
    static bool sent;
    static long long since;
    if (tx && !sent)
        since = getTick();
    sent = tx;
    (void)big;
    (void)small;
    (void)color;
    (void)freq;
    (void)text;
    (void)ch;
    _ui_drawFmTall(ui_state, memory, rx, rtx.txFrequency,
                   tx ? getTick() - since : -1);
    return;
#elif defined(CONFIG_UI_STATUS_BAR)
    /* Transmitting: the same card as DMR's, with how long */
    {
        static bool wasTx;
        static long long txSince;
        long long now = getTick();
        if (tx && !wasTx)
            txSince = now;
        wasTx = tx;
        if (tx) {
            char dst[24], place[40], d[16], tone[16] = "";
            _ui_mdFreq(dst, sizeof(dst), ch->tx_frequency);
            if (ch->fm.txToneEn) {
                char t[8];
                _ui_mdTone(t, sizeof(t), ch->fm.txTone);
                snprintf(tone, sizeof(tone), "  CTC %s", t);
            }
            if (memory)
                snprintf(place, sizeof(place), "%s%s", dst, tone);
            else
                snprintf(place, sizeof(place), "%s%s",
                         (ch->bandwidth == BW_12_5) ? "12.5k" : "25k", tone);
            _ui_mdDuration(d, sizeof(d), now - txSince);
            struct uiCallCard card = {
                .label = "TRANSMITTING",
                .labelColor = mdTx,
                .state = d,
                .stateColor = mdTx,
                .dst = dst,
                .dstColor = mdTx,
                .name = memory ? ch->name : NULL,
                .src = (last_state.settings.callsign[0] != '\0')
                           ? last_state.settings.callsign
                           : "this radio",
                .place = place,
            };
            _ui_drawCallCard(&card);
            _ui_mdMeter("PWR", ch->power / 100, 50, mdTx, 0, "MIC",
                        _ui_micBar(), 255, mdTx);
            return;
        }
    }
#endif

#ifdef UI_SMALL
    if (last_state.settings.voxLevel != 0)
        _ui_frameNote("VOX", true);
#ifdef CONFIG_SCAN
    if (last_state.settings.dwEnabled && (last_state.settings.dwFreq != 0))
        _ui_frameNote((last_state.settings.voxLevel != 0) ? "VOX DW" : "DW",
                      true);
#endif
    (void)color;
    (void)text;
    (void)freq;
    (void)small;
    _ui_drawFmSmall(ui_state, memory, rx);
    goto meter;
#endif
    _ui_mdLines(&big, &small);
    bool dwScreen = false;
#ifdef CONFIG_SCAN
    dwScreen = last_state.settings.dwEnabled
               && (last_state.settings.dwFreq != 0) && !ui_state->scan_on;
#endif
    if (!dwScreen) {
        _ui_mdHeaderStd(memory, NULL, NULL, &big, &small);
        _ui_drawFmInfo();
    }
    /* VOX on: top left, where line 1 has no room for it */
    point_t flag = { layout.horizontal_pad, layout.top_pos.y };
    (void)flag;
#ifdef CONFIG_VOX
    if (last_state.settings.voxLevel != 0) {
#ifdef CONFIG_UI_STATUS_BAR
        _ui_frameNote("VOX", true);
#else
        gfx_print(flag, layout.top_font, TEXT_ALIGN_LEFT, yellow_fab413,
                  "VOX ");
#endif
        flag.x += _ui_mdTextWidth(layout.top_font, "VOX ");
    }
#endif
#if defined(CONFIG_SCAN) && defined(CONFIG_UI_STATUS_BAR)
    /* Dual-Watch on */
    if (last_state.settings.dwEnabled && (last_state.settings.dwFreq != 0)) {
        bool vox = false;
#ifdef CONFIG_VOX
        vox = (last_state.settings.voxLevel != 0);
#endif
        _ui_frameNote(vox ? "VOX DW" : "DW", true);
    }
#endif

#ifdef CONFIG_SCAN
    /*
     * Dual-Watch on: A (the channel) on top, B (Watch freq) below, each a
     * medium line; the side tuned now green while receiving, red while
     * transmitting, the other grey; the main side (TX, picked with * and #)
     * has its letter in yellow
     */
    if (last_state.settings.dwEnabled && (last_state.settings.dwFreq != 0)
        && !ui_state->scan_on) {
        bool onB = (last_state.watchHz != 0);
        color_t live = tx ? mdTx : (rx ? mdVoice : color_white);
        color_t info = { 120, 150, 210, 255 };
        int16_t top = layout.top_pos.y + 6;
        int16_t bottom = big.y + (small.y - big.y) + 14;
        int16_t half = (bottom - top) / 2;
        for (int side = 0; side < 2; side++) {
            bool isB = (side == 1);
            bool main = (isB == (last_state.dwSide != 0));
            bool tuned = (isB == onB);
            int16_t y0 = top + side * half;
            char f[24], line[32], tone[12];

            /* Info line: letter, width, tone, the channel's name */
            point_t at = { (uint16_t)(layout.horizontal_pad + 2),
                           (uint16_t)(y0 + 9) };
            gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
                      main ? yellow_fab413 : info, isB ? "B" : "A");
            at.x += 12;
            tone[0] = '\0';
            if (!isB && ch->fm.txToneEn) {
                char t[8];
                _ui_mdTone(t, sizeof(t), ch->fm.txTone);
                snprintf(tone, sizeof(tone), "CTC %s", t);
            }
            /* A channel: its name is the big line, its frequency here */
            char hz[16] = "";
            if (!isB && memory)
                _ui_mdFreq(hz, sizeof(hz), ch->rx_frequency);
            snprintf(line, sizeof(line), "%s %s %s",
                     (isB ? airBand_watchAm(last_state.settings.dwFreq,
                                            ch->rx_frequency, ch->am)
                          : ch->am) ? "AM" :
                     (ch->bandwidth == BW_12_5) ? "N" : "W", tone, hz);
            gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, info, "%s", line);

            /* MAIN: the side that transmits */
            if (main) {
                uint16_t w = _ui_mdTextWidth(FONT_SIZE_6PT, "MAIN") + 6;
                point_t box = { (uint16_t)(CONFIG_SCREEN_WIDTH
                                           - layout.horizontal_pad - w - 2),
                                (uint16_t)(y0 + 1) };
                gfx_drawRect(box, w, 10, yellow_fab413, true);
                point_t t = { (uint16_t)(box.x + 3), (uint16_t)(y0 + 9) };
                gfx_print(t, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color_black,
                          "MAIN");
            }

            /* The frequency, large, left */
            _ui_mdFreq(f, sizeof(f), isB ? last_state.settings.dwFreq
                                         : ch->rx_frequency);
            point_t fp = { (uint16_t)(layout.horizontal_pad + 7),
                           (uint16_t)(y0 + half - 8) };
            color_t fc = tuned ? live : color_white;
            if (!isB && memory) {
                /* As the main screen: the number small, then the name */
                char num[8];
                snprintf(num, sizeof(num), "%u", last_state.channel_number);
                fp.x += _ui_numChip(fp, FONT_SIZE_12PT, num);
                char name[24];
                snprintf(name, sizeof(name), "%s", ch->name);
                _ui_mdFit(name, FONT_SIZE_12PT,
                          CONFIG_SCREEN_WIDTH - layout.horizontal_pad - fp.x);
                gfx_print(fp, FONT_SIZE_12PT, TEXT_ALIGN_LEFT, fc, "%s", name);
            } else {
                gfx_print(fp, FONT_SIZE_12PT, TEXT_ALIGN_LEFT, fc, "%s", f);
            }
            /* Tuned here now: a mark left of the frequency */
            if (tuned && (rx || tx)) {
                point_t m = { (uint16_t)(layout.horizontal_pad + 1),
                              (uint16_t)(fp.y - 10) };
                gfx_drawRect(m, 4, 10, live, true);
            }
        }
        /* A line between the two */
        point_t l0 = { (uint16_t)layout.horizontal_pad,
                       (uint16_t)(top + half - 1) };
        point_t l1 = { (uint16_t)(CONFIG_SCREEN_WIDTH - layout.horizontal_pad),
                       (uint16_t)(top + half - 1) };
        gfx_drawLine(l0, l1, color_grey);
        goto meter;
    }
#endif
    _ui_mdFreq(freq, sizeof(freq), tx ? ch->tx_frequency : ch->rx_frequency);
    if (memory) {
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, color, ch->name, color);
        snprintf(text, sizeof(text), "%s", freq);
    } else {
        _ui_mdBigFreq(big, tx ? ch->tx_frequency : ch->rx_frequency, color);
        if (ch->tx_frequency != ch->rx_frequency) {
            char other[16];
            _ui_mdFreq(other, sizeof(other),
                       tx ? ch->rx_frequency : ch->tx_frequency);
            snprintf(text, sizeof(text), "%s %s", tx ? "RX" : "TX", other);
        } else {
            uint32_t step = freq_steps[last_state.step_index];
            {
                char k[12];

                freq_stepKhz(k, sizeof(k), step);
                snprintf(text, sizeof(text), "Step %sk", k);
            }
        }
    }
    /* What the radio is doing, in place of the line below the station */
    if (tx && memory)
        snprintf(text, sizeof(text), "TX %s", freq);
    else if (tx)
        snprintf(text, sizeof(text), "Transmitting");
#ifdef CONFIG_DTMF
    /* DTMF keys sent in this transmission, the last ones that fit */
    if (tx && dtmf_sent()[0] != '\0') {
        const char *keys = dtmf_sent();
        size_t n = strlen(keys);
        snprintf(text, sizeof(text), "DTMF %s",
                 (n > 10) ? keys + n - 10 : keys);
    }
#endif
    else if (rx)
        snprintf(text, sizeof(text), "Receiving  S%u",
                 rssiToSlevel(last_state.rssi));
    color_t smallColor = tx ? mdTx : (rx ? mdVoice : mdMuted);
#ifdef CONFIG_SCAN
    if (!tx && !rx && ui_state->scan_on) {
        _ui_mdScanLine(ui_state, memory, text, sizeof(text));
        smallColor = yellow_fab413;
    }
    /* Dual-Watch stopped on its frequency: heard, or answered, there */
    if ((last_state.watchHz != 0) && (ui_state->dw.phase == DW_HOLD)) {
        char w[16];
        _ui_mdFreq(w, sizeof(w), last_state.watchHz);
        snprintf(text, sizeof(text), "Watch %s", w);
        smallColor = tx ? mdTx : mdVoice;
    }
#endif
    _ui_mdSmallLine(small, smallColor, text);
    if (!tx && !rx)
        _ui_mdDetail(ui_state, small, memory);

#if defined(CONFIG_SCAN) || defined(UI_SMALL)
meter:
#endif
    /* Signal, with the squelch level as a tick; the squelch opens at
     * -127 + level * 66 / 15 dBm (OpMode_FM) */
    uint8_t sql = last_state.settings.sqlLevel;
    unsigned slevel = rssiToSlevel(last_state.rssi);
    unsigned mark = (sql == 0) ? 0 :
                                 rssiToSlevel((rssi_t)(-127 + sql * 66 / 15));
    if (tx)
        _ui_mdMeter("SIG", slevel, 11, _ui_mdTraffic(slevel, 7, 4), mark, "MIC",
                    _ui_micBar(), 255, mdTx);
    else
        _ui_mdMeter("SIG", slevel, 11,
                    rx ? mdVoice : _ui_mdTraffic(slevel, 7, 4), mark, "SQL",
                    sql, 15, yellow_fab413);
}

#ifdef CONFIG_M17
/**
 * M17 main screen, laid out as the FM one: the settings in effect (CAN,
 * destination, power), then large the frequency or channel name, or while
 * receiving the caller's callsign in green, red while transmitting; below
 * it who the call is to, the relay or reflector and the text sent with it.
 * The meter shows the signal, and the microphone when transmitting.
 */
void _ui_drawM17Main(ui_state_t *ui_state, bool memory)
{
    const channel_t *ch = &last_state.channel;
    rtxStatus_t rtx = rtx_getCurrentStatus();
    bool tx = (rtx.opStatus == TX);
    bool call = !tx && rtx.lsfOk;
    point_t big, small;
    char text[64], freq[16];
    const char *dst = (strnlen(rtx.destination_address, 10) == 0) ?
                          currentLanguage->broadcast :
                          rtx.destination_address;

#ifdef CONFIG_UI_STATUS_BAR
    /* Transmitting: the other modes' card, with how long */
    static bool wasTx;
    static long long txSince;
    long long txNow = getTick();
    if (tx && !wasTx)
        txSince = txNow;
    wasTx = tx;
    if (tx) {
        char place[40], d[16];
        _ui_mdFreq(freq, sizeof(freq), ch->tx_frequency);
        snprintf(place, sizeof(place), "CAN %u  %.16s",
                 last_state.settings.m17_can, memory ? ch->name : freq);
        _ui_mdDuration(d, sizeof(d), txNow - txSince);
        struct uiCallCard card = {
            .label = "TRANSMITTING",
            .labelColor = mdTx,
            .state = d,
            .stateColor = mdTx,
            .dst = dst,
            .dstColor = mdTx,
            .name = NULL,
            .src = (last_state.settings.callsign[0] != '\0')
                       ? last_state.settings.callsign
                       : "no callsign",
            .place = place,
        };
        _ui_drawCallCard(&card);
        _ui_mdMeter("PWR", ch->power / 100, 50, mdTx, 0, "MIC", _ui_micBar(),
                    255, mdTx);
        return;
    }
#endif

    _ui_mdLines(&big, &small);

    /* Line 1: the mode, CAN, destination, power */
    struct mdPiece p[4];
    size_t n = 0;
#ifndef CONFIG_UI_STATUS_BAR
    /* The mode: on the status bar when there is one */
    snprintf(p[n].text, sizeof(p[n].text), "M17");
    p[n++].color = color_white;
#endif
    snprintf(p[n].text, sizeof(p[n].text), "CAN %u",
             last_state.settings.m17_can);
    p[n++].color = mdMuted;
    snprintf(p[n].text, sizeof(p[n].text), "to %s", dst);
    p[n++].color = mdDetail;
    uint32_t mw = ch->power;
    if (ch->rx_only)
        snprintf(p[n].text, sizeof(p[n].text), "RX only");
    else
        _ui_powerText(p[n].text, sizeof(p[n].text), mw, "W");
    p[n++].color = mdMuted;
    point_t l1 = layout.line1_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    l1.y += 2;
#endif
    _ui_mdPieces(l1, FONT_SIZE_6PT, p, n);

    _ui_mdFreq(freq, sizeof(freq), tx ? ch->tx_frequency : ch->rx_frequency);
    color_t smallColor = mdMuted;

    if (ui_state->edit_mode) {
        /* # : the destination being typed */
        snprintf(text, sizeof(text), "%s_", ui_state->new_callsign);
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, "To ", mdMuted, text,
                      yellow_fab413);
        snprintf(text, sizeof(text), "green sets, red cancels");
    } else if (call) {
#ifdef CONFIG_UI_STATUS_BAR
        _ui_framePill(UI_PILL_CALL);
#endif
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, mdVoice, rtx.M17_src,
                      mdVoice);
        smallColor = mdVoice;
        if (rtx.M17_meta_text[0] != '\0') {
            /* The text sent with the call, scrolling */
            char msg[22];
            scrollTextPeek(rtx.M17_meta_text, msg, sizeof(msg),
                           ui_state->m17_meta_text_scroll_position);
            long long now = getTick();
            if (now - ui_state->m17_meta_text_last_scroll_tick >= 150) {
                scrollTextAdvance(rtx.M17_meta_text, sizeof(msg),
                                  &ui_state->m17_meta_text_scroll_position);
                ui_state->m17_meta_text_last_scroll_tick = now;
            }
            snprintf(text, sizeof(text), "%s", msg);
            smallColor = mdDetail;
        } else if (rtx.M17_link[0] != '\0') {
            snprintf(text, sizeof(text), "to %s via %s", rtx.M17_dst,
                     rtx.M17_link);
        } else if (rtx.M17_refl[0] != '\0') {
            snprintf(text, sizeof(text), "to %s  %s", rtx.M17_dst,
                     rtx.M17_refl);
        } else {
            snprintf(text, sizeof(text), "to %s  S%u", rtx.M17_dst,
                     rssiToSlevel(last_state.rssi));
        }
    } else {
        if (rtx.M17_meta_text[0] == '\0')
            ui_state->m17_meta_text_scroll_position = 0;
        color_t color = tx ? mdTx : color_white;
        if (memory) {
            _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, color, ch->name, color);
            snprintf(text, sizeof(text), "Ch %u  %s", last_state.channel_number,
                     freq);
        } else {
            _ui_mdBigFreq(big, tx ? ch->tx_frequency : ch->rx_frequency, color);
            uint32_t step = freq_steps[last_state.step_index];
            {
                char k[12];

                freq_stepKhz(k, sizeof(k), step);
                snprintf(text, sizeof(text), "VFO  step %sk", k);
            }
        }
        if (tx) {
            snprintf(text, sizeof(text), "TX to %s", dst);
            smallColor = mdTx;
        }
    }
    if (!tx && !call && _ui_mdScanText(ui_state, small, memory, text, sizeof(text)))
        smallColor = yellow_fab413;
    char fitted[64];
    snprintf(fitted, sizeof(fitted), "%s", text);
    _ui_mdFit(fitted, layout.line4_font,
              CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad);
    _ui_mdSmallLine(small, smallColor, fitted);
#ifdef CONFIG_UI_STATUS_BAR
    if (call && !tx && !ui_state->edit_mode) {
        char where[40];
        point_t at = { layout.horizontal_pad,
                       (uint16_t)(small.y + gfx_getFontHeight(FONT_SIZE_8PT)
                                  + 1) };
        _ui_mdCardWhere(where, sizeof(where), ch->rx_frequency, memory);
        _ui_mdFit(where, FONT_SIZE_6PT,
                  CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad);
        _ui_freqTailLine(at, FONT_SIZE_6PT, mdMuted, where);
    }
#endif

    unsigned slevel = rssiToSlevel(last_state.rssi);
    _ui_mdMeter("SIG", slevel, 11, call ? mdVoice : _ui_mdTraffic(slevel, 7, 4),
                0, "MIC", tx ? _ui_micBar() : 0, 255, tx ? mdTx : mdMuted);
}
#endif

#ifdef CONFIG_FAST_COPY
/**
 * Fast copy: what it is doing, and what it found. A screen of its own, from
 * a long * in FM and the digital modes it reads (_ui_fastCopyMode()).
 */
/**
 * What a digital copy has read so far on hz, in mode (also for ui.c, on
 * green).
 */
void _ui_fastCopyReadIds(uint32_t hz, uint8_t mode, struct fastCopyIds *ids)
{
    memset(ids, 0, sizeof(*ids));
    switch (mode) {
#ifdef CONFIG_DMR_RX
        case OPMODE_DMR: {
            static struct dmrStatus st UI_SCRATCH(dmr1);
            dmr_getStatus(&st);
            fastCopyIds_dmr(&st, hz, ids);
            /* The colour code voted over several bursts, not the last */
            struct fcCcResult cc;
            fastCopy_dmrCc(hz, &cc);
            fastCopyIds_dmrVotes(ids, &cc);
            break;
        }
#endif
#ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN: {
            static struct nxdnStatus st UI_SCRATCH(nxdn);
            nxdn_getStatus(&st);
            fastCopyIds_nxdn(&st, hz, ids);
            break;
        }
#endif
#ifdef CONFIG_P25_RX
        case OPMODE_P25: {
            static struct p25Status st UI_SCRATCH(p25);
            p25_getStatus(&st);
            fastCopyIds_p25(&st, hz, ids);
            break;
        }
#endif
#ifdef CONFIG_FAST_COPY_ALL
        case OPMODE_DSTAR:
        case OPMODE_YSF: {
            struct dvStatus st;
            dv_getStatus(&st);
            if (st.mode == mode)
                fastCopyIds_dv(&st, hz, ids);
            break;
        }
        case OPMODE_DPMR: {
            static struct dpmrStatus st UI_SCRATCH(dpmr);
            dpmr_getStatus(&st);
            fastCopyIds_dpmr(&st, hz, ids);
            break;
        }
#endif
        default:
            break;
    }
}

#ifndef CONFIG_UI_TALL
/**
 * A digital copy reading on the frequency found: the colour code, RAN or
 * NAC, the call and the talking radio, as they come.
 */
static void _ui_drawFastCopyReading(uint32_t hz, uint8_t mode, point_t l1,
                                    point_t big, point_t small)
{
    struct fastCopyIds ids;
    char code[32], from[32], freq[16];
    const char *name = (mode == OPMODE_NXDN) ? "NXDN" :
                       (mode == OPMODE_P25)  ? "P25" :
                                               "DMR";

    _ui_fastCopyReadIds(hz, mode, &ids);

    /* The first line: the code, then the call */
    int n;
    if (!ids.codeKnown && ids.codeHeard)
        /* DMR: a colour code heard, not confirmed yet */
        n = snprintf(code, sizeof(code), "CC %u?", ids.code);
    else if (!ids.codeKnown)
        n = snprintf(code, sizeof(code), ids.dstKnown ? "%s" : "%s, reading",
                     name);
    else if (mode == OPMODE_P25)
        n = snprintf(code, sizeof(code), "NAC %03X", ids.code);
    else if (mode == OPMODE_NXDN)
        n = snprintf(code, sizeof(code), "RAN %u", ids.code);
    else
        n = snprintf(code, sizeof(code), "CC %u", ids.code);
    if (ids.dstKnown && (n > 0) && ((size_t)n < sizeof(code)))
        snprintf(code + n, sizeof(code) - n, "  %s %lu",
                 ids.group ? "TG" : "to", (unsigned long)ids.dst);
    gfx_print(l1, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              ids.codeKnown ? mdGroup : mdMuted, "%s", code);

    _ui_mdFreq(freq, sizeof(freq), hz);
    _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, mdVoice, freq, mdVoice);

    if (mode == OPMODE_DMR && !ids.codeKnown
        && (ids.codeHeard || ids.srcKnown))
        /* Green now would keep the frequency, not the colour code */
        snprintf(from, sizeof(from), "CC not sure yet, wait");
    else if (ids.srcKnown)
        snprintf(from, sizeof(from), "ID %lu, green keeps",
                 (unsigned long)ids.src);
    else
        snprintf(from, sizeof(from), "wait for voice, green keeps");
    gfx_print(small, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, mdMuted, "%s", from);

    /* The bottom line: the signal, and whether it decodes (or the other
     * channels being tried) */
    char diag[48];
    int d = snprintf(diag, sizeof(diag), "%d dBm", (int)last_state.rssi);
    uint8_t tryN, tryOf;
    bool trying = _ui_fastCopyTrying(&tryN, &tryOf);
#ifdef CONFIG_DMR_RX
    if (mode == OPMODE_DMR && d > 0 && (size_t)d < sizeof(diag)) {
        static struct dmrStatus ds UI_SCRATCH(dmr2);
        dmr_getStatus(&ds);
        if (ds.tunedHz != hz || !ds.locked)
            snprintf(diag + d, sizeof(diag) - d, ", no sync");
        else {
            const struct dmrStatusCall *c = dmr_shownCall(&ds, getTick());
            const char *who = (ds.sync == DMR_SYNC_BS)    ? "repeater" :
                              (ds.sync == DMR_SYNC_TDMA1) ? "direct TS1" :
                              (ds.sync == DMR_SYNC_TDMA2) ? "direct TS2" :
                                                            "radio";
            int e = snprintf(diag + d, sizeof(diag) - d, ", %s", who);
            if (ds.sync == DMR_SYNC_BS && c != NULL && c->call.slot != 0
                && e > 0)
                snprintf(diag + d + e, sizeof(diag) - d - e, " TS%u",
                         c->call.slot);
        }
    }
#endif
    if (trying) {
        size_t l = strlen(diag);
        snprintf(diag + l, sizeof(diag) - l, " (%u/%u)", tryN, tryOf);
    }
    gfx_print(layout.bottom_pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER,
              ids.codeKnown ? mdGroup : mdMuted, "%s", diag);
}
#endif

#ifdef CONFIG_UI_TALL
/* What the keys do with what was found */
#define FAST_COPY_LINE1 "Copy: use it in the VFO"
#define FAST_COPY_LINE2 "*: also save it as a channel"

/** What a mode's channel is told apart by, as in "Wait for the ..." */
static const char *_ui_codeName(uint8_t mode)
{
    switch (mode) {
        case OPMODE_NXDN:
            return "RAN";
        case OPMODE_P25:
            return "NAC";
        case OPMODE_DPMR:
            return "channel code";
        default:
            return "colour code";
    }
}

/** What fast copy is doing, over the frequency in large, in a block of its
 * own; the caller adds the bar or the signal below */
static void _ui_fastCopyHead(const char *state, color_t stateColour,
                             const char *right, const char *word, uint32_t hz,
                             color_t colour)
{
    tall_block(30, 116, false);
    gfxFull_text(TALL_LEFT, 50, FULL_9PT, TEXT_ALIGN_LEFT, stateColour, state);
    gfxFull_text(TALL_RIGHT, 50, FULL_9PT, TEXT_ALIGN_RIGHT, mdMuted, right);
    if (word != NULL)
        gfxFull_text(TALL_LEFT, 98, FULL_24PT, TEXT_ALIGN_LEFT, colour, word);
    else
        tall_freq(6, 98, FULL_24PT, hz, colour);
}

/** The two lines above the footer */
static void _ui_fastCopyHelp(const char *line1, const char *line2)
{
    tall_rule(TALL_NOTE_Y);
    gfxFull_text(TALL_LEFT, TALL_NOTE_Y + 18, FULL_8PT, TEXT_ALIGN_LEFT,
                 mdMuted, line1);
    gfxFull_text(TALL_LEFT, TALL_NOTE_Y + 36, FULL_8PT, TEXT_ALIGN_LEFT,
                 mdMuted, line2);
}

/** Something read from the other radio: the next row of the block below */
static void _ui_fastCopyRow(unsigned *row, const char *name, const char *value,
                            color_t colour)
{
    char t[24];
    if (value[0] == '\0' || *row >= 4)
        return;
    const int y = 171 + 23 * (int)(*row)++;
    snprintf(t, sizeof(t), "%s", value);
    gfxFull_text(TALL_LEFT, y, FULL_9PT, TEXT_ALIGN_LEFT, mdMuted, name);
    tall_fit(t, FULL_10PT, TALL_RIGHT - TALL_LEFT - 12
                               - gfxFull_width(FULL_9PT, name));
    gfxFull_text(TALL_RIGHT, y, FULL_10PT, TEXT_ALIGN_RIGHT, colour, t);
}

/** Reading the code and the call on the frequency found */
static void _ui_fastCopyTallRead(uint32_t hz, uint8_t mode)
{
    struct fastCopyIds ids;
    char t[24], note[32];
    uint8_t tryN, tryOf;
    unsigned row = 0;

    _ui_fastCopyReadIds(hz, mode, &ids);
    /* Copied now, only the frequency would be kept. D-STAR and YSF have
     * nothing else to keep */
    const bool dv = mode == OPMODE_DSTAR || mode == OPMODE_YSF;
    const bool wait = dv ? !ids.locked && ids.from[0] == '\0' : !ids.codeKnown;

    snprintf(t, sizeof(t), "%d dBm", (int)last_state.rssi);
    _ui_fastCopyHead(wait ? "Found, reading" : "Found",
                     wait ? yellow_fab413 : mdVoice, t, NULL, hz, mdVoice);
    tall_edge(30, 116, last_state.rssi, 0, mdVoice, true);
    tall_reading(137, last_state.rssi, mdVoice, true);

    tall_block(150, 98, false);
    if (ids.codeKnown || ids.codeHeard) {
        if (mode == OPMODE_P25)
            snprintf(t, sizeof(t), "%03X", ids.code);
        else
            snprintf(t, sizeof(t), "%u%s", ids.code,
                     ids.codeKnown ? "" : "?");
        _ui_fastCopyRow(&row, mode == OPMODE_DMR    ? "Colour code" :
                              mode == OPMODE_DPMR   ? "Channel code" :
                                                      _ui_codeName(mode),
                        t, ids.codeKnown ? mdGroup : mdMuted);
    }
    /* Numbers, or as the mode writes them */
    if (ids.dstKnown && ids.to[0] == '\0') {
        snprintf(t, sizeof(t), "%lu", (unsigned long)ids.dst);
        _ui_fastCopyRow(&row, ids.group ? "Talkgroup" : "To", t, color_white);
    }
    if (ids.srcKnown && ids.from[0] == '\0') {
        snprintf(t, sizeof(t), "%lu", (unsigned long)ids.src);
        _ui_fastCopyRow(&row, "From", t, color_white);
    }
    _ui_fastCopyRow(&row, "From", ids.from, color_white);
    _ui_fastCopyRow(&row, "To", ids.to, color_white);
    _ui_fastCopyRow(&row, "Via", ids.via, color_white);
    if (_ui_fastCopyTrying(&tryN, &tryOf)) {
        snprintf(t, sizeof(t), "%u of %u", tryN, tryOf);
        _ui_fastCopyRow(&row, "Trying next to it", t, mdMuted);
    }
    if (row == 0)
        gfxFull_text(TALL_LEFT, 171, FULL_9PT, TEXT_ALIGN_LEFT, mdMuted,
                     "Keep the other radio keyed");

    snprintf(note, sizeof(note), "Wait for the %s, or",
             dv ? "signal" : _ui_codeName(mode));
    tall_footer("Copy", "Cancel");
    _ui_fastCopyHelp(wait ? note : FAST_COPY_LINE1,
                     wait ? "copy the frequency alone" : FAST_COPY_LINE2);
}

/** Searching by signal strength for the other radio */
static void _ui_fastCopyTallSweep(const struct fastCopyResult *r)
{
    char t[24];
    const bool none = r->timedOut && !r->fine;

    snprintf(t, sizeof(t), "%u%%", r->percent);
    _ui_fastCopyHead(r->fine  ? "Narrowing down" :
                     r->known ? "Your channels first" :
                     none     ? "Nothing heard yet" :
                                "Searching",
                     none ? mdTx : yellow_fab413, t, NULL, r->sweepHz,
                     color_white);
    tall_progress(112, r->percent, yellow_fab413);
    _ui_shortMhz(t, sizeof(t), r->lo);
    gfxFull_text(TALL_LEFT, 138, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted, t);
    _ui_shortMhz(t, sizeof(t), r->hi);
    gfxFull_text(TALL_RIGHT, 138, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted, t);

    tall_block(150, 98, false);
    tall_section(169, mdMuted, "Strongest so far");
    if (r->bestRssi > -200) {
        /* One this strong is close by */
        const color_t c = (r->bestRssi >= -70) ? mdGroup : mdMuted;
        tall_freq(6, 203, FULL_16PT, r->bestHz, c);
        snprintf(t, sizeof(t), "%d dBm", (int)r->bestRssi);
        gfxFull_text(TALL_RIGHT, 203, FULL_9PT, TEXT_ALIGN_RIGHT, c, t);
        tall_edge(150, 98, r->bestRssi, 0, c, true);
        tall_reading(239, r->bestRssi, c, true);
    }
    tall_footer(NULL, "Stop");
    _ui_fastCopyHelp("Hold the other radio close", "and keep it transmitting");
}

void _ui_drawFastCopy(ui_state_t *ui_state)
{
    struct fastCopyResult r;
    char t[32] = "";
    unsigned row = 0;

    fastCopy_get(&r);
    const bool found = r.state == FAST_COPY_FOUND;
    gfx_clearScreen();
#ifdef CONFIG_DMR_RX
    uint32_t readHz;
    uint8_t readMode;
    const bool reading = _ui_fastCopyReading(&readHz, &readMode);
    snprintf(t, sizeof(t), "%s fast copy",
             _ui_frameModeName(reading ? readMode : r.mode));
    tall_title(color_white, t);
    if (reading) {
        _ui_fastCopyTallRead(readHz, readMode);
        return;
    }
#else
    tall_title(color_white, "Fast copy");
#endif
    if (r.state == FAST_COPY_FREQ && r.sweepHz != 0) {
        _ui_fastCopyTallSweep(&r);
        return;
    }
    tall_footer(found ? "Copy" : NULL, found ? "Cancel" : "Stop");

    if (r.state == FAST_COPY_FREQ || r.state == FAST_COPY_OFF) {
        snprintf(t, sizeof(t), "Any frequency");
#ifdef CONFIG_SCAN
        if (ui_state->range.copy && ui_state->range.row == RS_START) {
            /* Only a frequency in the range chosen is taken */
            char a[12], b[12];
            _ui_shortMhz(a, sizeof(a), ui_state->range.lo);
            _ui_shortMhz(b, sizeof(b), ui_state->range.hi);
            snprintf(t, sizeof(t), "Only %s-%s MHz", a, b);
        }
#else
        (void)ui_state;
#endif
        _ui_fastCopyHead(r.timedOut ? "Nothing heard yet" : "Ready",
                         r.timedOut ? mdTx : yellow_fab413, "", "Listening",
                         0, color_white);
        gfxFull_text(TALL_LEFT, 130, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted, t);
        _ui_fastCopyHelp("Hold the other radio close", "and transmit with it");
        return;
    }

    _ui_fastCopyHead(found ? "Found" : "Found, reading the tone",
                     found ? mdVoice : yellow_fab413, "", NULL,
                     fastCopy_channel(r.hz), found ? mdVoice : color_white);
    tall_block(150, 98, false);
    if (!found) {
        gfxFull_text(TALL_LEFT, 171, FULL_9PT, TEXT_ALIGN_LEFT, mdMuted,
                     "Keep the other radio keyed");
        return;
    }
    if (!r.toneFound)
        _ui_fastCopyRow(&row, "Tone", "None", mdMuted);
    else if (r.tone & RTX_TONE_DCS) {
        snprintf(t, sizeof(t), "D%03o%c", r.tone & 0x1ff,
                 (r.tone & RTX_TONE_DCS_INV) ? 'I' : 'N');
        _ui_fastCopyRow(&row, "DCS code", t, mdGroup);
    } else {
        snprintf(t, sizeof(t), "%u.%u Hz", r.tone / 10, r.tone % 10);
        _ui_fastCopyRow(&row, "CTCSS tone", t, mdGroup);
    }
    _ui_fastCopyHelp(FAST_COPY_LINE1, FAST_COPY_LINE2);
}
#else
void _ui_drawFastCopy(ui_state_t *ui_state)
{
#ifndef CONFIG_SCAN
    (void)ui_state;
#endif
    struct fastCopyResult r;
    point_t big, small;
    char text[24], freq[16];
    uint32_t readHz;
    uint8_t readMode;

    fastCopy_get(&r);
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              "Fast copy");
    _ui_mdLines(&big, &small);
    point_t l1 = layout.line1_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    l1.y += 2;
#endif

    if (_ui_fastCopyReading(&readHz, &readMode)) {
        _ui_drawFastCopyReading(readHz, readMode, l1, big, small);
        return;
    }

    if (r.state == FAST_COPY_FREQ || r.state == FAST_COPY_OFF) {
        /*
         * Laid out as the VFO scan. DMR, and P25 after a while: searching
         * for the other radio's signal; else the counter listens
         */
        bool sweep = (r.state == FAST_COPY_FREQ) && (r.sweepHz != 0);
        const uint16_t pad = layout.horizontal_pad;
        l1.x = small.x = pad;
#if CONFIG_SCREEN_HEIGHT > 127
        /* Up, for the lines under the range */
        l1.y -= 16;
        big.y -= 16;
        small.y -= 16;
#endif
        gfx_print(l1, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdMuted,
                  sweep ? "Keep the other radio keyed" :
                          "Key the other radio nearby");
        if (sweep)
            _ui_mdBigFreq(big, r.sweepHz, color_white);
        else
            _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, color_white,
                          "Listening", color_white);
        const char *what = (sweep && r.fine)  ? "Narrowing down" :
                           (sweep && r.known) ? "Your channels first" :
                           r.timedOut         ? "Nothing heard yet" :
                                                "Searching";
        if (sweep || r.timedOut)
            _ui_mdSmallLine(small, r.timedOut && !r.fine ? mdTx
                                                         : yellow_fab413,
                            what);
        if (sweep) {
            char done[8];
            snprintf(done, sizeof(done), "%u%%", r.percent);
            uint16_t w = CONFIG_SCREEN_WIDTH - 2 * pad;
            _ui_mdRangeBar(small, r.lo, r.hi, 0,
                           (uint16_t)(w * r.percent / 100u), done);
            if (r.bestRssi > -200) {
                /* The strongest heard so far, MHz to 1 kHz */
                point_t at = { pad, (uint16_t)(small.y + 31) };
                gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
                          (r.bestRssi >= -70) ? mdGroup : mdMuted,
                          "Best %lu.%03lu  %d dBm",
                          (unsigned long)(r.bestHz / 1000000u),
                          (unsigned long)((r.bestHz / 1000u) % 1000u),
                          (int)r.bestRssi);
            }
        }
#ifdef CONFIG_SCAN
        else if (ui_state->range.copy && ui_state->range.row == RS_START) {
            /* Only a frequency in the range chosen is taken */
            char a[12], b[12];
            point_t at = { pad, (uint16_t)(small.y + 14) };
            _ui_shortMhz(a, sizeof(a), ui_state->range.lo);
            _ui_shortMhz(b, sizeof(b), ui_state->range.hi);
            gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdMuted,
                      "Only %s-%s MHz", a, b);
        }
#endif
#ifdef CONFIG_UI_STATUS_BAR
        _ui_drawFooter(NULL, "Stop");
#endif
        return;
    }

    _ui_mdFreq(freq, sizeof(freq), fastCopy_channel(r.hz));

    if (r.state == FAST_COPY_TONE) {
        gfx_print(l1, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, mdMuted,
                  "frequency found");
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, color_white, freq,
                      color_white);
        gfx_print(small, layout.line4_font, TEXT_ALIGN_CENTER, mdMuted,
                  "reading the tone...");
        return;
    }

    /* A digital mode: the copy is for its VFO, no tone */
    const char *digital = (r.mode == OPMODE_DMR)  ? "DMR" :
                          (r.mode == OPMODE_NXDN) ? "NXDN" :
                          (r.mode == OPMODE_P25)  ? "P25" :
                                                    NULL;
    if (digital != NULL)
        snprintf(text, sizeof(text), "%s", digital);
    else if (!r.toneFound)
        snprintf(text, sizeof(text), "no tone");
    else if (r.tone & RTX_TONE_DCS)
        snprintf(text, sizeof(text), "DCS D%03o%c", r.tone & 0x1ff,
                 (r.tone & RTX_TONE_DCS_INV) ? 'I' : 'N');
    else
        snprintf(text, sizeof(text), "CTCSS %u.%u", r.tone / 10, r.tone % 10);
    gfx_print(l1, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              (r.toneFound || digital != NULL) ? mdGroup : mdMuted, "%s", text);
    _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, mdVoice, freq, mdVoice);
    gfx_print(small, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, mdMuted,
              "green copies, red cancels");
}
#endif

#ifndef CONFIG_UI_TALL /* That one is in ui_menu.c */
/* In ui_menu.c */
extern void _ui_drawToneScanSet(uint8_t sel, const char *tone);

/**
 * FM tone scan, laid out as the VFO scan and the fast copy: a short line, the
 * big one (the frequency, then the tone found), what it is doing in yellow
 * and how far it is.
 */
void _ui_drawToneScan(ui_state_t *ui_state)
{
    static const color_t track = { 70, 70, 76, 255 };
    const struct toneScanResult *r = &ui_state->tone_scan_res;
    const uint16_t pad = layout.horizontal_pad;
    const uint16_t w = CONFIG_SCREEN_WIDTH - 2 * pad;
    const char *top = "", *green = NULL, *red = "Back";
    char tone[16] = "", what[32] = "", freq[16];
    color_t whatColor = mdMuted;
    point_t l1 = layout.line1_pos, big, small;

    gfx_clearScreen();

    if (r->phase == TONE_SCAN_CTCSS) {
        uint16_t t = ctcss_tone[r->index % CTCSS_FREQ_NUM];
        top = "CTCSS tone found";
        snprintf(tone, sizeof(tone), "%u.%u Hz", t / 10, t % 10);
        snprintf(what, sizeof(what), "Measured %u.%u Hz", r->tone / 10,
                 r->tone % 10);
    } else if (r->phase == TONE_SCAN_DCS) {
        uint16_t code = dcs_code[r->index % DCS_CODE_NUM];
        int alias = toneScan_dcsAlias(code);
        top = "DCS code found";
        snprintf(tone, sizeof(tone), "D%03oN", code);
        if (alias >= 0)
            snprintf(what, sizeof(what), "Same as D%03oI", (unsigned)alias);
    }

    if (ui_state->tone_scan_choose) {
        _ui_drawToneScanSet(ui_state->tone_scan_sel, tone);
#ifdef CONFIG_UI_STATUS_BAR
        _ui_drawFooter("Set", "Back");
#endif
        return;
    }

    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              "Tone scan");
    _ui_mdLines(&big, &small);
    l1.x = small.x = pad;
#if CONFIG_SCREEN_HEIGHT > 127
    l1.y -= 14;
    big.y -= 16;
    small.y -= 16;
#endif

    const char *digits = ui_state->tone_scan_digits;
    if (digits[0] != '\0') {
        gfx_print(l1, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdMuted,
                  "Listen on, MHz");
        snprintf(tone, sizeof(tone), (strlen(digits) > 3) ? "%.3s.%s_"
                                                          : "%.3s%s_",
                 digits, (strlen(digits) > 3) ? digits + 3 : "");
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, yellow_fab413, tone,
                      yellow_fab413);
        gfx_print(small, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdMuted,
                  "Up or down deletes a digit");
#ifdef CONFIG_UI_STATUS_BAR
        _ui_drawFooter("Listen", "Cancel");
#endif
        return;
    }

    if (ui_state->tone_scan_why != NULL) {
        _ui_mdSmallLine(big, color_white, ui_state->tone_scan_why);
#ifdef CONFIG_UI_STATUS_BAR
        _ui_drawFooter(NULL, red);
#endif
        return;
    }

    bool searching = false;
    color_t bigColor = color_white;
    switch (r->phase) {
        case TONE_SCAN_WAITING:
        case TONE_SCAN_LISTENING:
            searching = true;
            top = "Type or step a frequency";
            snprintf(what, sizeof(what), "%s",
                     (r->phase == TONE_SCAN_WAITING) ? "Waiting for a signal"
                                                     : "Reading the tone");
            whatColor = yellow_fab413;
            red = "Stop";
            break;
        case TONE_SCAN_CTCSS:
        case TONE_SCAN_DCS:
            bigColor = mdVoice;
            green = "Use";
            break;
        case TONE_SCAN_ODD:
            top = "Measured";
            snprintf(tone, sizeof(tone), "%u.%u Hz", r->tone / 10,
                     r->tone % 10);
            snprintf(what, sizeof(what), "Not a standard tone");
            green = "Again";
            break;
        case TONE_SCAN_NO_TONE:
            top = "A signal, but";
            snprintf(tone, sizeof(tone), "No tone");
            snprintf(what, sizeof(what), "Carrier squelch");
            green = "Again";
            break;
        default:
            top = "Nothing heard for a minute";
            snprintf(tone, sizeof(tone), "No signal");
            green = "Again";
            break;
    }

    if (ui_state->tone_scan_note != NULL)
        top = ui_state->tone_scan_note;
    gfx_print(l1, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
              (ui_state->tone_scan_note != NULL) ? yellow_fab413 : mdMuted,
              "%s", top);
    if (searching)
        _ui_mdBigFreq(big, ui_state->tone_scan_hz, color_white);
    else
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, bigColor, tone, bigColor);
    if (what[0] != '\0')
        _ui_mdSmallLine(small, whatColor, what);

    /* The signal and how far, or where the result is from */
    point_t at = { pad, (uint16_t)(small.y + 14) };
    if (!searching) {
        _ui_mdFreq(freq, sizeof(freq), ui_state->tone_scan_hz);
        _ui_freqTailLine(at, FONT_SIZE_6PT, mdMuted, freq);
    } else if (r->phase == TONE_SCAN_LISTENING) {
        point_t bar = { pad, (uint16_t)(small.y + 18) };
        uint16_t len = (uint16_t)(w * r->percent / 100u);
        gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdMuted, "%d dBm",
                  (int)r->rssi);
        gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, mdMuted, "%u%%",
                  r->percent);
        gfx_drawRect(bar, w, 3, track, true);
        if (len > 0)
            gfx_drawRect(bar, len, 3, yellow_fab413, true);
    }
#ifdef CONFIG_UI_STATUS_BAR
    _ui_drawFooter(green, red);
#else
    (void)green;
    (void)red;
#endif
}
#endif

#endif

#ifdef CONFIG_SPECTRUM
/* Distance between the points of the spectrum view at each zoom, Hz: the
 * view is SPECTRUM_BINS of them wide */
static const uint32_t spectrumSteps[SPECTRUM_ZOOMS] = {
    2500, 5000, 6250, 12500, 25000, 50000, 100000, 250000,
};

uint32_t _ui_spectrumStep(uint8_t zoom)
{
    return spectrumSteps[(zoom < SPECTRUM_ZOOMS) ? zoom : SPECTRUM_ZOOM_START];
}

int _ui_spectrumPeak(const struct spectrumSweep *s)
{
    int best = -1;

    if (s->count == 0)
        return -1;
    for (int i = 0; i < SPECTRUM_BINS; i++) {
        if (s->rssi[i] == SPECTRUM_NONE)
            continue;
        if (best < 0 || s->rssi[i] > s->rssi[best])
            best = i;
    }
    return best;
}

/** A distance in Hz as text: 12.5k, 1M, 2.5M */
static void _ui_specHz(char *buf, size_t len, uint32_t hz)
{
    if (hz >= 1000000 && hz % 1000000 == 0)
        snprintf(buf, len, "%luM", (unsigned long)(hz / 1000000));
    else if (hz >= 1000000)
        snprintf(buf, len, "%lu.%luM", (unsigned long)(hz / 1000000),
                 (unsigned long)(hz % 1000000 / 100000));
    else if (hz % 1000 == 0)
        snprintf(buf, len, "%luk", (unsigned long)(hz / 1000));
    else if (hz % 100 == 0)
        snprintf(buf, len, "%lu.%luk", (unsigned long)(hz / 1000),
                 (unsigned long)(hz % 1000 / 100));
    else
        snprintf(buf, len, "%lu.%02luk", (unsigned long)(hz / 1000),
                 (unsigned long)(hz % 1000 / 10));
}

/*
 * The graph's scale follows the noise: its bottom a little above the
 * sweep's middle reading (most points are noise), its top SPEC_RANGE above.
 * Noise then draws nothing, and a signal stands out whatever the floor.
 */
#define SPEC_ABOVE 6   /* dB over the middle reading where the scale starts */
#define SPEC_RANGE 40  /* dB from the bottom of the scale to its top */
#define SPEC_LOWEST (-130)

/** @return the bottom of the scale for a sweep, dBm */
static int _ui_specFloor(const struct spectrumSweep *s)
{
    /* The middle reading: a count of each dBm value, -160 to -1 */
    static uint8_t hist[160];
    int n = 0;
    memset(hist, 0, sizeof(hist));
    for (int i = 0; i < SPECTRUM_BINS; i++) {
        int v = s->rssi[i];
        if (v == SPECTRUM_NONE)
            continue;
        if (v < -160)
            v = -160;
        if (v > -1)
            v = -1;
        hist[v + 160]++;
        n++;
    }
    if (n == 0)
        return SPEC_LOWEST;
    int seen = 0;
    for (int k = 0; k < 160; k++) {
        seen += hist[k];
        if (2 * seen >= n) {
            int f = k - 160 + SPEC_ABOVE;
            return (f < SPEC_LOWEST) ? SPEC_LOWEST : f;
        }
    }
    return SPEC_LOWEST;
}

/*
 * Waterfall under the bars: the last sweeps of the view, the newest on top,
 * two pixel rows each, the signal as a colour (0: nothing, 1 to 15 from the
 * bottom to the top of that sweep's scale). A new view starts it again.
 */
#ifdef CONFIG_UI_TALL
#define SPEC_WF_ROWS 34 /* Two rows each (_ui_drawSpectrumTall) */
#else
#define SPEC_WF_ROWS 14
#endif
#define SPEC_WF_ROW_PX 2
static uint8_t specWf[SPEC_WF_ROWS][SPECTRUM_BINS] UI_SCRATCH(spectrum);
static uint8_t specWfRows; /* Rows filled */
static uint8_t specWfHead; /* The newest row */
static uint32_t specWfCount, specWfCenter, specWfStep;

/** The spectrum view opens: what was in the waterfall is gone */
void _ui_specWfClear(void)
{
    specWfRows = 0;
}

/** A sweep not seen yet goes on top of the waterfall */
static void _ui_specWfAdd(const struct spectrumSweep *s)
{
    if (s->count == 0)
        return;
    if ((s->center != specWfCenter) || (s->step != specWfStep)) {
        specWfRows = 0;
        specWfCenter = s->center;
        specWfStep = s->step;
    } else if (s->count == specWfCount) {
        return;
    }
    specWfCount = s->count;
    specWfHead = (uint8_t)((specWfHead + 1) % SPEC_WF_ROWS);
    int floor = _ui_specFloor(s);
    for (int i = 0; i < SPECTRUM_BINS; i++) {
        int v = s->rssi[i];
        uint8_t l = 0;
        if (v != SPECTRUM_NONE && v > floor) {
            int x = (v - floor) * 15 / SPEC_RANGE + 1;
            l = (uint8_t)((x > 15) ? 15 : x);
        }
        specWf[specWfHead][i] = l;
    }
    if (specWfRows < SPEC_WF_ROWS)
        specWfRows++;
}

/** Colour of a waterfall level: blue, light blue, cyan, green, yellow, red.
 * Noise draws nothing (0), so even the lowest level is bright enough to see */
static color_t _ui_specWfColor(uint8_t l)
{
    static const color_t ramp[] = {
        { 20, 40, 150, 255 }, { 0, 90, 230, 255 }, { 0, 200, 220, 255 },
        { 40, 220, 60, 255 }, { 250, 220, 0, 255 }, { 255, 40, 20, 255 },
    };
    /* Level 1 to 15 along the ramp, 5 segments of 3 levels */
    unsigned pos = (unsigned)(l - 1) * 100 / 14 * 5; /* 0 to 500 */
    unsigned k = pos / 100, f = pos % 100;
    if (k >= 5)
        return ramp[5];
    color_t a = ramp[k], b = ramp[k + 1], c;
    c.r = (uint8_t)(a.r + ((int)b.r - a.r) * (int)f / 100);
    c.g = (uint8_t)(a.g + ((int)b.g - a.g) * (int)f / 100);
    c.b = (uint8_t)(a.b + ((int)b.b - a.b) * (int)f / 100);
    c.alpha = 255;
    return c;
}

#ifdef CONFIG_UI_TALL
/* The graph and the waterfall, three pixels a point */
#define TS_BAR (TALL_W / SPECTRUM_BINS)
#define TS_MARK 53   /* The marker's arrow */
#define TS_TOP 62
#define TS_BOTTOM 144
#define TS_WF 166
#define TS_WF_PX 2
#define TS_WF_END (TS_WF + SPEC_WF_ROWS * TS_WF_PX)
#define TS_BELOW 10  /* The bars start this much lower: the noise shows */

static struct {
    const struct spectrumSweep *s;
    int marker;
    rssi_t sql;
    bool still; /* Listening: the last sweep, greyed */
} ts;

uint32_t _ui_spectrumMarkerHz(const ui_state_t *ui_state)
{
    return spectrum_binHz(ui_state->spec_center,
                          _ui_spectrumStep(ui_state->spec_zoom),
                          ui_state->spec_marker);
}

static void _ui_tallSpecPaint(void)
{
    const int h = TS_BOTTOM - TS_TOP;
    const int mx = ts.marker * TS_BAR;

    for (int i = 0; i < 5; i++)
        gfxFull_fill(mx + 1 - (4 - i), TS_MARK + i, 2 * (4 - i) + 1, 1,
                     yellow_fab413);
    gfxFull_fill(mx + 1, TS_TOP, 1, h, mdGroup);
    gfxFull_fill(0, TS_BOTTOM, TALL_W, 1, mdMuted);
    if (ts.s == NULL)
        return;

    const int floor = _ui_specFloor(ts.s) - TS_BELOW;
    const int range = SPEC_RANGE + TS_BELOW;
    for (int i = 0; i < SPECTRUM_BINS; i++) {
        int v = ts.s->rssi[i];
        if (v == SPECTRUM_NONE || v <= floor)
            continue;
        int b = (v > floor + range) ? h : (v - floor) * h / range;
        gfxFull_fill(i * TS_BAR, TS_BOTTOM - b, TS_BAR - 1, b,
                     (i == ts.marker)  ? yellow_fab413 :
                     ts.still          ? mdMuted :
                     (v > (int)ts.sql) ? mdVoice :
                                         mdGroup);
    }
    for (int r = 0; r < specWfRows; r++) {
        const uint8_t *row =
            specWf[(specWfHead + SPEC_WF_ROWS - r) % SPEC_WF_ROWS];
        const int y = TS_WF + r * TS_WF_PX;
        gfxFull_fill(0, y, TALL_W, TS_WF_PX, tallBlock);
        for (int i = 0; i < SPECTRUM_BINS; i++)
            if (row[i] != 0)
                gfxFull_fill(i * TS_BAR, y, TS_BAR, TS_WF_PX,
                             _ui_specWfColor(row[i]));
    }
}

/** _ui_drawSpectrum() for a tall screen (ui/ui_tall.h) */
static void _ui_drawSpectrumTall(ui_state_t *ui_state,
                                 const struct spectrumSweep *s)
{
    const uint32_t step = _ui_spectrumStep(ui_state->spec_zoom);
    const char *typed = ui_state->spec_digits;
    const bool current = (s->count > 0) && (s->center == ui_state->spec_center)
                      && (s->step == step);
    const bool listen = ui_state->spec_listen;
    const bool heard = listen && rtx_rxSquelchOpen();
    const int peak = current ? _ui_spectrumPeak(s) : -1;
    char text[40], stepText[12], width[12];

    if (current && !listen)
        _ui_specWfAdd(s);

    /* What is measured, and how much of the band */
    if (typed[0] != '\0') {
        snprintf(text, sizeof(text), "%.3s%s%s", typed,
                 strlen(typed) > 3 ? "." : "",
                 strlen(typed) > 3 ? typed + 3 : "");
        gfxFull_text(TALL_LEFT, 46, FULL_10PT, TEXT_ALIGN_LEFT, yellow_fab413,
                     text);
        gfxFull_text(TALL_RIGHT, 46, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted,
                     "MHz first");
    } else {
        if (listen) {
            gfxFull_text(TALL_LEFT, 46, FULL_8PT, TEXT_ALIGN_LEFT,
                         heard ? mdVoice : color_white,
                         heard ? "Receiving" : "Listening");
        } else if (peak >= 0) {
            int low = 0;
            for (int i = 0; i < SPECTRUM_BINS; i++)
                if (s->rssi[i] != SPECTRUM_NONE && s->rssi[i] < low)
                    low = s->rssi[i];
            snprintf(text, sizeof(text), "%d to %d dBm", low,
                     (int)s->rssi[peak]);
            gfxFull_text(TALL_LEFT, 46, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                         text);
        } else {
            gfxFull_text(TALL_LEFT, 46, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                         "Sweeping");
        }
        _ui_specHz(stepText, sizeof(stepText), step);
        _ui_specHz(width, sizeof(width), step * SPECTRUM_BINS);
        snprintf(text, sizeof(text), "%s / %s", width, stepText);
        gfxFull_text(TALL_RIGHT, 46, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted, text);
    }

    ts.s = current ? s : NULL;
    ts.marker = ui_state->spec_marker;
    ts.sql = -127 + (last_state.settings.sqlLevel * 66) / 15;
    ts.still = listen;
    gfxFull_paint(TS_MARK, TS_WF_END - TS_MARK, _ui_tallSpecPaint);

    const uint32_t half = step * (SPECTRUM_BINS / 2);
    const uint32_t at[] = { ui_state->spec_center - half, ui_state->spec_center,
                            ui_state->spec_center + half };
    static const int atX[] = { 4, TALL_W / 2, TALL_W - 4 };
    static const textAlign_t atSide[] = { TEXT_ALIGN_LEFT, TEXT_ALIGN_CENTER,
                                          TEXT_ALIGN_RIGHT };
    for (int i = 0; i < 3; i++) {
        snprintf(text, sizeof(text), "%lu.%03lu",
                 (unsigned long)(at[i] / 1000000),
                 (unsigned long)(at[i] % 1000000 / 1000));
        gfxFull_text(atX[i], 160, FULL_8PT, atSide[i],
                     i == 1 ? mdGroup : mdMuted, text);
    }

    /* The marker, and the strongest signal */
    const uint32_t hz = _ui_spectrumMarkerHz(ui_state);
    gfxFull_text(TALL_LEFT, 256, FULL_8PT, TEXT_ALIGN_LEFT, yellow_fab413,
                 "Marker");
    tall_freq(66, 257, FULL_12PT, hz, heard ? mdVoice : color_white);
    const int level = listen ? last_state.rssi
                    : current ? s->rssi[ui_state->spec_marker]
                              : SPECTRUM_NONE;
    if (level != SPECTRUM_NONE) {
        snprintf(text, sizeof(text), "%d", level);
        gfxFull_text(TALL_RIGHT, 256, FULL_8PT, TEXT_ALIGN_RIGHT,
                     heard ? mdVoice : color_white, text);
    }
    gfxFull_text(TALL_LEFT, 280, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                 "Strongest");
    if (peak >= 0) {
        _ui_mdFreq(width, sizeof(width),
                   spectrum_binHz(s->center, s->step, peak));
        gfxFull_text(86, 280, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted, width);
        snprintf(text, sizeof(text), "%d", (int)s->rssi[peak]);
        gfxFull_text(TALL_RIGHT, 280, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted,
                     text);
    }

    _ui_framePill(listen ? (heard ? UI_PILL_RX : UI_PILL_IDLE) : UI_PILL_SCAN);
    _ui_frameMode("Spectrum");
    if (typed[0] != '\0') {
        _ui_frameKeys("Go", "Clear");
    } else {
        _ui_frameKeys("Tune", "Back");
        _ui_frameCentre(listen ? "Side: sweep" : "Side: listen");
    }
    _ui_frameDraw(ui_state);
}
#endif

/**
 * Spectrum view: the frequency in the middle and the width above, a bar
 * for each point, the edges below and the strongest signal at the bottom.
 * From side key + 0 in FM.
 */
void _ui_drawSpectrum(ui_state_t *ui_state)
{
    static struct spectrumSweep s;
    uint32_t step = _ui_spectrumStep(ui_state->spec_zoom);
    char text[32], freq[16], width[12];

    spectrum_get(&s);
    gfx_clearScreen();
#ifdef CONFIG_UI_TALL
    (void)step;
    (void)text;
    (void)freq;
    (void)width;
    _ui_drawSpectrumTall(ui_state, &s);
    return;
#endif

#ifdef CONFIG_UI_STATUS_BAR
    /*
     * Under the status bar, above the footer: the same, a little shorter.
     * Rows: frequency, width, graph, edges, the strongest signal
     */
    const uint16_t yFreq = 28, yWidth = 36, top = 40, bottom = 66;
    const uint16_t yEdges = 103, yPeak = 113;
#else
    const uint16_t yFreq = 11, yWidth = 20, top = 24, bottom = 70;
    const uint16_t yEdges = 110, yPeak = 124;
#endif
    /* The waterfall, between the bars and the edges */
    const uint16_t wfTop = (uint16_t)(bottom + 2);

    /* The view asked for: the frequency in the middle, then its width; or
     * the frequency being typed */
    point_t pos = { 0, yFreq };
    const char *typed = ui_state->spec_digits;
    if (typed[0] != '\0') {
        char t[16];
        size_t n = strlen(typed), k = 0;
        for (size_t i = 0; i < n && k + 1 < sizeof(t); i++) {
            if (i == 3)
                t[k++] = '.';
            t[k++] = typed[i];
        }
        t[k] = '\0';
        gfx_print(pos, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, yellow_fab413, "%s",
                  t);
    } else {
        _ui_mdFreq(freq, sizeof(freq), ui_state->spec_center);
#ifdef CONFIG_UI_STATUS_BAR
        _ui_freqTailLine(pos, FONT_SIZE_8PT, color_white, freq);
#else
        gfx_print(pos, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_white, "%s",
                  freq);
#endif
    }
    _ui_specHz(text, sizeof(text), step);
    _ui_specHz(width, sizeof(width), step * SPECTRUM_BINS);
    pos.y = yWidth;
    if (typed[0] != '\0')
        gfx_print(pos, FONT_SIZE_5PT, TEXT_ALIGN_CENTER, mdMuted,
                  "MHz first, green goes there");
    else
        gfx_print(pos, FONT_SIZE_5PT, TEXT_ALIGN_CENTER, mdMuted,
                  "%s wide  step %s", width, text);

    /* The graph, two pixels a point */
    const uint16_t barW = CONFIG_SCREEN_WIDTH / SPECTRUM_BINS;
    const uint16_t left = (CONFIG_SCREEN_WIDTH - barW * SPECTRUM_BINS) / 2;
    int peak = _ui_spectrumPeak(&s);
    rssi_t sql = -127 + (last_state.settings.sqlLevel * 66) / 15;
    bool current = (s.count > 0) && (s.center == ui_state->spec_center)
                && (s.step == step);

    for (uint16_t y = top; y < bottom; y += 15) {
        point_t a = { left, y };
        point_t b = { (uint16_t)(CONFIG_SCREEN_WIDTH - left - 1), y };
        gfx_drawLine(a, b, mdTrack);
    }
    point_t ca = { (uint16_t)(left + barW * (SPECTRUM_BINS / 2)), top };
    for (uint16_t y = top; y < bottom; y += 4) {
        point_t a = { ca.x, y };
        point_t b = { ca.x, (uint16_t)(y + 1) };
        gfx_drawLine(a, b, yellow_fab413);
    }

    int floor = current ? _ui_specFloor(&s) : SPEC_LOWEST;
    for (int i = 0; current && i < SPECTRUM_BINS; i++) {
        int16_t v = s.rssi[i];
        if (v == SPECTRUM_NONE || v <= floor)
            continue;
        if (v > floor + SPEC_RANGE)
            v = (int16_t)(floor + SPEC_RANGE);
        uint16_t h = (uint16_t)((v - floor) * (bottom - top) / SPEC_RANGE);
        if (h == 0)
            continue;
        color_t c = (i == peak)       ? color_white :
                    (s.rssi[i] > sql) ? mdVoice :
                                        mdGroup;
        point_t bar = { (uint16_t)(left + barW * i), (uint16_t)(bottom - h) };
        gfx_drawRect(bar, barW, h, c, true);
    }
    point_t base = { left, bottom };
    gfx_drawRect(base, (uint16_t)(barW * SPECTRUM_BINS), 1, mdMuted, true);

    /* The waterfall: this view's sweeps, the newest on top */
    if (current)
        _ui_specWfAdd(&s);
    for (uint8_t r = 0; current && r < specWfRows; r++) {
        const uint8_t *row =
            specWf[(specWfHead + SPEC_WF_ROWS - r) % SPEC_WF_ROWS];
        point_t px = { left, (uint16_t)(wfTop + r * SPEC_WF_ROW_PX) };
        if (px.y + SPEC_WF_ROW_PX > yEdges - 7)
            break;
        for (int i = 0; i < SPECTRUM_BINS; i++, px.x += barW) {
            if (row[i] == 0)
                continue;
            gfx_drawRect(px, barW, SPEC_WF_ROW_PX, _ui_specWfColor(row[i]),
                         true);
        }
    }

    /* The edges */
    uint32_t half = step * (SPECTRUM_BINS / 2);
    uint32_t lo = ui_state->spec_center - half;
    uint32_t hi = ui_state->spec_center + half;
    pos.y = yEdges;
    pos.x = 1;
    gfx_print(pos, FONT_SIZE_5PT, TEXT_ALIGN_LEFT, mdMuted, "%lu.%03lu",
              (unsigned long)(lo / 1000000),
              (unsigned long)(lo % 1000000 / 1000));
    pos.x = 0;
    gfx_print(pos, FONT_SIZE_5PT, TEXT_ALIGN_RIGHT, mdMuted, "%lu.%03lu",
              (unsigned long)(hi / 1000000),
              (unsigned long)(hi % 1000000 / 1000));

    /* The strongest signal, which green tunes to */
    pos.x = 0;
    pos.y = yPeak;
#ifdef CONFIG_UI_STATUS_BAR
    bool sweeping = !current || peak < 0;
    _ui_framePill(sweeping ? UI_PILL_SCAN : UI_PILL_IDLE);
    _ui_frameMode("Spectrum");
    if (typed[0] != '\0')
        _ui_frameKeys("Go", "Clear");
    else
        _ui_frameKeys(sweeping ? NULL : "Tune to peak", "Back");
    _ui_frameDraw(ui_state);
#endif
    if (!current || peak < 0) {
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, mdMuted,
                  "sweeping...");
        return;
    }
    _ui_mdFreq(freq, sizeof(freq), spectrum_binHz(s.center, s.step, peak));
    bool strong = s.rssi[peak] > sql;
    gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, strong ? mdVoice : mdMuted,
              "%s  %d dBm", freq, (int)s.rssi[peak]);
}
#endif

#ifdef CONFIG_BCAST_FM
#if defined(CONFIG_UI_TALL) && defined(CONFIG_BCAST_AM)
/**
 * The broadcast radio on a tall screen: the band, the station large, its
 * signal, and the stations saved. From Menu > Broadcast.
 */
void _ui_drawBcast(ui_state_t *ui_state)
{
    struct bcastStatus st;
    char t[40];
    const bool typing = ui_state->bcast_digits[0] != '\0';
    const uint8_t band = last_state.settings.bcastBand % BCAST_BANDS;
    const bool am = bcastBands[band].am;
    const settings_t *set = &last_state.settings;
    const uint32_t unit = am ? 1000 : 100000;
#ifdef CONFIG_BCAST_SSB
    const bool ssb = bcastBands[band].side != 0;
#else
    const bool ssb = false;
#endif

    bcast_get(&st);
    gfx_clearScreen();
    _ui_frameMode("Broadcast");
    if (last_state.channel.mode != OPMODE_FM) {
        gfxFull_text(TALL_LEFT, 90, FULL_12PT, TEXT_ALIGN_LEFT, mdMuted,
                     "Works in FM mode");
        gfxFull_text(TALL_LEFT, 114, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                     "Hold 5 to change the mode");
        _ui_frameKeys(NULL, "Back");
        _ui_frameDraw(ui_state);
        return;
    }
    _ui_frameKeys(typing ? "Go" : "Band", typing ? "Clear" : "Back");
    if (st.state == BCAST_SEEKING)
        _ui_framePill(UI_PILL_SCAN);

    const uint32_t hz = (st.state != BCAST_OFF) ? st.hz
#ifdef CONFIG_BCAST_SSB
                      : ssb ? set->bcastSsbHz[band - BCAST_BAND_LSB]
#endif
                      : am ? set->bcastKhz[band - 1] * unit
                           : set->bcastFreq * unit;
    const long long now = getTick();

    tall_block(29, 104, false);
    tall_block(137, 105, false);

    /* The band; what is going on */
    tall_bold(TALL_LEFT, 46, FULL_9PT, color_white, bcastBands[band].name);
    if (typing)
        snprintf(t, sizeof(t), "Go to %s_", ui_state->bcast_digits);
    else if (ui_state->bcast_note != NULL
             && now - ui_state->bcast_note_tick < 1500)
        snprintf(t, sizeof(t), "%s", ui_state->bcast_note);
    else
        snprintf(t, sizeof(t), "%s", st.state == BCAST_SEEKING ? "Seeking"
                                     : st.state == BCAST_STARTING ? "Starting"
                                     : st.channelBusy ? "Muted" : "Playing");
    gfxFull_text(TALL_RIGHT, 46, FULL_8PT, TEXT_ALIGN_RIGHT,
                 (typing || st.state == BCAST_SEEKING) ? yellow_fab413
                                                       : mdMuted, t);

    /* The station */
    const color_t c = (st.state == BCAST_SEEKING || st.channelBusy
                       || st.state == BCAST_STARTING)
                          ? mdMuted : color_white;
    if (am)
        snprintf(t, sizeof(t), "%lu", (unsigned long)(hz / 1000));
    else
        snprintf(t, sizeof(t), "%lu.%lu", (unsigned long)(hz / 1000000),
                 (unsigned long)(hz % 1000000 / 100000));
    if (ssb) {
        tall_freq(6, 95, FULL_24PT, hz, c);
    } else {
        gfxFull_text(6, 95, FULL_24PT, TEXT_ALIGN_LEFT, c, t);
        gfxFull_text(14 + gfxFull_width(FULL_24PT, t), 95, FULL_12PT,
                     TEXT_ALIGN_LEFT, c, am ? "kHz" : "MHz");
    }

    /* Its signal: 57 dBuV fills the block's edge; beside it the SNR */
    const int level = st.rssi > 57 ? 57 : st.rssi;
    tall_edge(29, 104, -127 + level, 0, st.snr >= 5 ? mdVoice : mdMuted, true);
    snprintf(t, sizeof(t), "%u dB", st.snr);
    gfxFull_text(TALL_RIGHT, 124, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted, t);

    /* The channel heard over it, else the stations saved */
    if (st.channelBusy) {
        const bool tx = rtx_getCurrentStatus().opStatus == TX;
        gfxFull_text(TALL_LEFT, 157, FULL_9PT, TEXT_ALIGN_LEFT,
                     tx ? mdTx : mdVoice,
                     tx ? "Transmitting on FM" : "Hearing the FM channel");
    } else {
        gfxFull_text(TALL_LEFT, 157, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                     "Saved stations");
        gfxFull_text(TALL_RIGHT, 157, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted,
                     "hold 1 to 9");
    }
    for (int i = 0; i < BCAST_PRESETS; i++) {
        const int x = TALL_LEFT + (i % 3) * 76, y = 182 + (i / 3) * 26;
        const uint16_t saved =
#ifdef CONFIG_BCAST_SSB
            ssb ? (uint16_t)(set->bcastSsbPreset[i] / 1000) :
#endif
            am ? set->bcastAmPreset[i] : set->bcastPreset[i];
        const bool here = saved != 0 && saved == hz / unit;
        snprintf(t, sizeof(t), "%d", i + 1);
        gfxFull_text(x, y, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted, t);
        if (saved == 0)
            snprintf(t, sizeof(t), "-");
        else if (am)
            snprintf(t, sizeof(t), "%u", saved);
        else
            snprintf(t, sizeof(t), "%u.%u", saved / 10, saved % 10);
        gfxFull_text(x + 14, y, FULL_9PT, TEXT_ALIGN_LEFT,
                     here ? mdVoice
                     : saved ? color_white : mdMuted, t);
    }
    gfxFull_text(TALL_LEFT, 266, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                 ssb ? "Knob 100 Hz, up, down 1 kHz"
                     : "Knob tunes, left and right seek");
    gfxFull_text(TALL_LEFT, 284, FULL_8PT, TEXT_ALIGN_LEFT, mdMuted,
                 "* and # go through the saved");
    _ui_frameDraw(ui_state);
}
#else
/**
 * Broadcast FM radio: the station large, what is happening below it, and
 * its signal. From Menu > FM radio.
 */
void _ui_drawBcast(ui_state_t *ui_state)
{
    struct bcastStatus st;
    point_t big, small;
    char text[32];

    bcast_get(&st);
    gfx_clearScreen();
#ifdef CONFIG_UI_STATUS_BAR
    /* Named on the status bar, drawn at the end */
    _ui_frameMode("FM radio");
    _ui_frameKeys((ui_state->bcast_digits[0] != '\0') ? "Go" : NULL,
                  (ui_state->bcast_digits[0] != '\0') ? "Clear" : "Back");
#else
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              "FM radio");
#endif
    _ui_mdLines(&big, &small);
    point_t l1 = layout.line1_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    l1.y += 2;
#endif

    if (last_state.channel.mode != OPMODE_FM) {
        _ui_mdBigLine(big, FONT_SIZE_12PT, 0, NULL, mdMuted, "FM mode only",
                      mdMuted);
        gfx_print(small, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, mdMuted,
                  "side key + 5 changes mode");
#ifdef CONFIG_UI_STATUS_BAR
        _ui_frameDraw(ui_state);
#endif
        return;
    }

    uint32_t hz = (st.state != BCAST_OFF) ?
                      st.hz :
                      (uint32_t)last_state.settings.bcastFreq * 100000u;
    uint16_t unit = (uint16_t)(hz / 100000u);

    /* The saved station this is */
    int preset = -1;
    for (int i = 0; i < BCAST_PRESETS; i++) {
        if (last_state.settings.bcastPreset[i] == unit) {
            preset = i;
            break;
        }
    }
#ifndef CONFIG_UI_STATUS_BAR
    if (preset >= 0) {
        point_t p = { layout.horizontal_pad, layout.top_pos.y };
        gfx_print(p, layout.top_font, TEXT_ALIGN_LEFT, yellow_fab413, "%d",
                  preset + 1);
    }
#endif

    /*
     * From the left, as the other main screens: line 1 what is going on
     * (typing, a message, seeking, the preset), the frequency large with
     * MHz smaller after it, below it the channel heard or how to seek
     */
    const uint16_t pad = layout.horizontal_pad;
    point_t at = { pad, l1.y };
    long long now = getTick();
    if (ui_state->bcast_digits[0] != '\0') {
        gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, yellow_fab413,
                  "Go to %s_", ui_state->bcast_digits);
    } else if (ui_state->bcast_note != NULL
               && now - ui_state->bcast_note_tick < 1500) {
        gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, yellow_fab413, "%s",
                  ui_state->bcast_note);
    } else if (st.state == BCAST_SEEKING) {
        gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, yellow_fab413,
                  "Seeking...");
    } else if (preset >= 0) {
        gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, yellow_fab413,
                  "Preset %d", preset + 1);
    } else {
        gfx_print(at, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdMuted,
                  "Broadcast FM");
    }

    color_t c = (st.state == BCAST_SEEKING || st.channelBusy) ? mdMuted :
                                                                color_white;
    snprintf(text, sizeof(text), "%u.%u", unit / 10, unit % 10);
    point_t b = { pad, big.y };
    gfx_print(b, FONT_SIZE_16PT, TEXT_ALIGN_LEFT, c, "%s", text);
    b.x += _ui_mdTextWidth(FONT_SIZE_16PT, text) + 3;
    gfx_print(b, FONT_SIZE_10PT, TEXT_ALIGN_LEFT, c, "MHz");

    point_t sm = { pad, small.y };
    if (st.channelBusy) {
        /* The channel heard over it: the radio is muted for it */
        bool tx = rtx_getCurrentStatus().opStatus == TX;
        char line[40];
        snprintf(line, sizeof(line), "%s %s", tx ? "TX" : "RX",
                 last_state.channel.name);
        _ui_mdFit(line, layout.line4_font, CONFIG_SCREEN_WIDTH - 2 * pad);
        gfx_print(sm, layout.line4_font, TEXT_ALIGN_LEFT, tx ? mdTx : mdVoice,
                  "%s", line);
    } else {
        gfx_print(sm, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdMuted,
                  "Hold ^v seek   Hold 1-9 save");
    }

    unsigned rssi = st.rssi;
    _ui_mdMeter("SIG", rssi, 80, _ui_mdTraffic(rssi, 40, 20), 0, "SNR", st.snr,
                15, mdGroup);
#ifdef CONFIG_UI_STATUS_BAR
    if (st.state == BCAST_SEEKING)
        _ui_framePill(UI_PILL_SCAN);
    char snr[12];
    snprintf(snr, sizeof(snr), "SNR %u", st.snr);
    _ui_frameCentre(snr);
    _ui_frameDraw(ui_state);
#endif
}
#endif
#endif

/**
 * Instant replay playing: an amber banner over the top bar, with which
 * transmission (1 the last) of how many, and how far into it.
 */
/* P2 with nothing kept: say so on the banner until then (ms) */
long long replayNothingUntil;
/* A programmable key's result, on the same banner until then (ms) */
const char *keyNoteText;
long long keyNoteUntil;
/* The banner's background: near white, black text on it */
static const color_t noteBanner = { 235, 235, 235, 255 };

void _ui_drawReplay(void)
{
#ifdef CONFIG_REPLAY
    struct replayStatus r;

    replay_get(&r);
    const bool playing = r.playing;
#else
    const bool playing = false;
#endif
    if (!playing && keyNoteText != NULL && getTick() < keyNoteUntil) {
        uint16_t h = layout.top_h;
        point_t origin = { 0, 0 };
        gfx_drawRect(origin, CONFIG_SCREEN_WIDTH, h, noteBanner, true);
        point_t pos = { 0, (uint16_t)(layout.top_pos.y) };
        /* A long one smaller, not cut at the edge */
        fontSize_t font = layout.top_font;
        if (_ui_mdTextWidth(font, keyNoteText) > CONFIG_SCREEN_WIDTH - 2)
            font = FONT_SIZE_6PT;
        gfx_print(pos, font, TEXT_ALIGN_CENTER, color_black, "%s",
                  keyNoteText);
        return;
    }
#ifdef CONFIG_REPLAY
    if (!r.playing && getTick() < replayNothingUntil) {
        uint16_t h = layout.top_h;
        point_t origin = { 0, 0 };
        gfx_drawRect(origin, CONFIG_SCREEN_WIDTH, h, noteBanner, true);
        point_t pos = { 0, (uint16_t)(layout.top_pos.y) };
        gfx_print(pos, layout.top_font, TEXT_ALIGN_CENTER, color_black,
#ifdef CONFIG_REPLAY_COMPACT
                  !replay_possible() ? "Needs the extra memory" :
#endif
                                       "Nothing to replay yet");
        return;
    }
    if (!r.playing)
        return;

    uint16_t h = layout.top_h;
    point_t origin = { 0, 0 };
    gfx_drawRect(origin, CONFIG_SCREEN_WIDTH, h, yellow_fab413, true);
    point_t pos = { 0, (uint16_t)(layout.top_pos.y) };
#ifdef CONFIG_REPLAY_SAVED
    if (r.index >= REPLAY_SAVED(0)) {
        gfx_print(pos, layout.top_font, TEXT_ALIGN_CENTER, color_black,
                  "Saved call  %us/%us", r.played, r.length);
        return;
    }
#endif
    gfx_print(pos, layout.top_font, TEXT_ALIGN_CENTER, color_black,
              "Replay %u/%u  %us/%us", r.index, r.count, r.played, r.length);
#endif
}

#endif /* CONFIG_UI_FM_SCREEN */

/** Length of a time as m:ss, or "now" */
static void _ui_mdDuration(char *buf, size_t len, long long ms)
{
    const long s = (long)(ms / 1000);
    snprintf(buf, len, "%ld:%02ld", s / 60, s % 60);
}

#ifdef CONFIG_DMR_RX

/** How long ago, short: 12s, 4m, 2h */
static void _ui_mdAge(char *buf, size_t len, long long ms)
{
    const long s = (long)(ms / 1000);
    if (s < 60)
        snprintf(buf, len, "%lds", s);
    else if (s < 3600)
        snprintf(buf, len, "%ldm", s / 60);
    else
        snprintf(buf, len, "%ldh", s / 3600);
}

#if defined(CONFIG_UI_TALL) && defined(CONFIG_DMR_RX)
/*
 * What the digital modes' main screens on a tall screen (ui/ui_tall.h) have
 * in common: the channel, its details, and the calls heard last. DMR, NXDN,
 * P25, D-STAR, YSF and dPMR.
 */

/** A call heard, for the list */
struct tallCall {
    char dst[24];
    char src[24];
    bool encrypted;
    long long last;
};
#define TALL_CALLS 7 /**< As many as fit with the keys' guide off */

/** The calls heard last, from a row down to the guide */
static void _ui_tallCalls(int y, struct tallCall *calls, unsigned n)
{
    const long long now = getTick();

    if (!tall_lastFits(y + TALL_LAST_FIRST))
        return;
    tall_section(y + TALL_LAST_TITLE, mdMuted, "Last calls");
    y += TALL_LAST_FIRST;
    if (n == 0)
        gfxFull_text(TALL_LEFT, y, FULL_8PT, TEXT_ALIGN_LEFT, tallOff,
                     "Nothing yet");
    for (unsigned i = 0; i < n && tall_lastFits(y); i++, y += TALL_LAST_H) {
        struct tallCall *c = &calls[i];
        char t[16];
        tall_fit(c->dst, FULL_8PT, 104);
        tall_text(TALL_LEFT, y, FULL_8PT, TEXT_ALIGN_LEFT, color_white, c->dst);
        if (c->encrypted)
            snprintf(c->src, sizeof(c->src), "encrypted");
        tall_fit(c->src, FULL_8PT, 72);
        gfxFull_text(118, y, FULL_8PT, TEXT_ALIGN_LEFT,
                     c->encrypted ? mdWarn : mdMuted, c->src);
        _ui_mdAge(t, sizeof(t), now - c->last);
        gfxFull_text(TALL_RIGHT, y, FULL_8PT, TEXT_ALIGN_RIGHT, mdMuted, t);
    }
}

/** The block of the one frequency a digital mode listens to */
static struct tallSide _ui_tallDigitalSide(bool named, uint32_t hz, float rssi,
                                           char *where, size_t len)
{
    /* TETRA is always alone, with no letter */
    const bool tetra = last_state.channel.mode == OPMODE_TETRA;
    if (last_state.ui_screen == MAIN_MEM)
        snprintf(where, len, "Ch %u", last_state.channel_number);
    else
        snprintf(where, len, "VFO");
    /* A talkgroup held: it has no place on the status bar */
    char held[16];
    if (_ui_heldText(held, sizeof(held)))
        snprintf(where, len, "%.*s", (int)len - 1, held);
    const struct tallSide s = {
        .letter = tetra ? NULL : "A",
        .picked = true,
        .mode = _ui_frameModeName(last_state.channel.mode),
        .where = where,
        .name = named ? last_state.channel.name : NULL,
        .hz = hz,
        .colour = color_white,
        .rssi = rssi,
        .meterColour = mdMuted,
        .signal = true,
        .level = -1,
    };
    return s;
}

int _ui_tallCallSide(const struct uiCallCard *c, bool named, uint32_t hz,
                     float rssi, bool active)
{
    char where[12], kind[24], place[24];
    struct tallSide s =
        _ui_tallDigitalSide(named, hz, rssi, where, sizeof(where));

    /* GROUP CALL is for a small screen */
    snprintf(kind, sizeof(kind), "%s", c->label != NULL ? c->label : "");
    if (!c->said && kind[0] != '\0')
        for (char *p = kind + 1; *p != '\0'; p++)
            if (*p >= 'A' && *p <= 'Z')
                *p = (char)(*p + 'a' - 'A');
    s.state = kind;
    s.stateColour = c->labelColor;

    const bool known = c->name != NULL && c->name[0] != '\0';
    if (!named) {
        s.name = known ? c->name : c->dst;
        s.whom = known ? c->dst : NULL;
    } else {
        s.whom = known ? c->name : c->dst;
    }
    s.colour = active ? mdVoice : color_white;
    s.who = c->src != NULL ? c->src : "Unknown caller";

    /* Its place, without the frequency: that is hz */
    snprintf(place, sizeof(place), "%s", c->place != NULL ? c->place : "");
    char *point = strchr(place, '.'), *gap = strstr(place, "  ");
    if (point != NULL && gap != NULL && gap < point)
        *gap = '\0';
    s.line[1][0] = (struct tallDetail){ "", place, color_white };
    s.right[1] = c->state;
    s.rightColour[1] = c->stateColor;
    s.meterColour = active ? mdVoice : mdMuted;
    return tall_side(29, TALL_ONE, &s);
}

/** A call, and below it what was heard before */
static void _ui_tallCall(const struct uiCallCard *c, bool memory, uint32_t hz,
                         float rssi, bool active, struct tallCall *calls,
                         unsigned n)
{
    _ui_tallCalls(_ui_tallCallSide(c, memory, hz, rssi, active), calls, n);
}

/**
 * A digital mode's whole main screen with no call: its channel, code (what
 * is let through amber, else what is heard), a talkgroup held, the rest.
 */
struct tallDigital {
    uint32_t hz;
    float rssi;
    bool locked;
    const char *heard;     /**< What is said then */
    const char *codeName;  /**< RAN, NAC, Colour... */
    const char *code;      /**< NULL: any */
    bool codeSet;          /**< Set, not only heard */
    uint32_t hold;         /**< Talkgroup held, 0 for none */
    const char *signal;    /**< What is on the channel, NULL for nothing */
    struct tallDetail last;
    const char *width;
};
static void _ui_tallDigitalIdle(ui_state_t *ui_state, bool memory,
                                const struct tallDigital *m,
                                struct tallCall *calls, unsigned n)
{
    char step[16], held[12] = "All", where[12], state[24];
    struct tallSide s = _ui_tallDigitalSide(memory, m->hz, m->rssi, where,
                                            sizeof(where));

    s.state = m->locked ? m->heard : "Listening";
    s.stateColour = m->locked ? mdVoice : mdMuted;
    s.meterColour = s.stateColour;
    if (ui_state->scan_on) {
        _ui_tallScanText(ui_state, state, sizeof(state));
        s.state = state;
        s.stateColour = yellow_fab413;
    }
    _ui_tallStep(step, sizeof(step));
    if (m->hold != 0) {
        snprintf(held, sizeof(held), "%lu", (unsigned long)m->hold);
        _ui_frameDropHeld();
    }
    struct tallDetail *p = s.line[0];
    *p++ = (struct tallDetail){ m->codeName,
                                m->code != NULL ? m->code : "Any",
                                m->codeSet        ? mdTalk
                                : m->code != NULL ? color_white
                                                  : mdMuted };
    *p++ = m->last;
    if (!memory)
        *p++ = (struct tallDetail){ "Step", step, color_white };
    p = s.line[1];
    *p++ = (struct tallDetail){ m->hold != 0 ? "Held" : "Calls", held,
                                m->hold != 0 ? mdTalk : mdMuted };
    if (m->signal != NULL)
        *p++ = (struct tallDetail){ "", m->signal, color_white };
    *p++ = (struct tallDetail){ "", m->width, mdMuted };
    if (memory) {
        s.zone = _ui_zoneText(0);
        s.zoneKeys = !ui_state->scan_on;
    }
    _ui_tallCalls(tall_side(29, TALL_ONE, &s), calls, n);
}
#endif

/**
 * A DMR ID or talkgroup as shown: its name from the channel list's DMR
 * contacts, else its number.
 */
static void _ui_mdId(char *buf, size_t len, uint32_t id)
{
    const char *name = NULL;
#ifdef CONFIG_CHLIST
    name = chlist_dmrName(id);
#endif
    if (name != NULL)
        snprintf(buf, len, "%s", name);
    else
        snprintf(buf, len, "%lu", (unsigned long)id);
}

/** The radio talking: its name from the list, else ID 3021234 */
static void _ui_mdSrc(char *buf, size_t len, uint32_t id)
{
    const char *name = NULL;
#ifdef CONFIG_CHLIST
    name = chlist_dmrName(id);
#endif
    if (name != NULL)
        snprintf(buf, len, "%s", name);
    else
        snprintf(buf, len, "ID %lu", (unsigned long)id);
}

/** Who a call is to: TG 3020, or the radio called */
static void _ui_mdCallDst(char *buf, size_t len, const struct dmrCall *c)
{
    char id[24];

    if (!c->ids) {
        snprintf(buf, len, "Voice");
        return;
    }
    _ui_mdId(id, sizeof(id), c->dst);
    snprintf(buf, len, "%s %s", c->group ? "TG" : "To", id);
}

/**
 * The talking radio's talker alias, if it sent one, in place of its ID or
 * list name; the list name is kept when it is the same text
 */
static void _ui_mdAlias(char *buf, size_t len, const struct dmrStatus *ds,
                        const struct dmrCall *c)
{
    const char *alias = ds->alias[(c->slot <= 2) ? c->slot : 0];

    if (alias[0] != '\0')
        snprintf(buf, len, "%s", alias);
}

/** The timeslot of a call as text */
static const char *_ui_mdSlotName(uint8_t slot)
{
    switch (slot) {
        case 1:
            return "TS1";
        case 2:
            return "TS2";
        default:
            return "Simplex";
    }
}

#ifdef CONFIG_UI_STATUS_BAR
/**
 * The state of a call on its card: the privacy in orange with a lock, else
 * how long it talks in amber with a speaker, else ended.
 */
static void _ui_mdCardState(struct uiCallCard *card, char *buf, size_t len,
                            const char *privacy, bool active, long long ms)
{
    if (privacy != NULL) {
        card->state = privacy;
        card->stateColor = mdWarn;
        card->lock = true;
    } else if (active) {
        _ui_mdDuration(buf, len, ms);
        card->state = buf;
        card->stateColor = mdTalk;
        card->speaker = true;
    } else {
        card->state = "Ended";
        card->stateColor = mdMuted;
    }
}

/** What a call is, on the first line of its card */
static const char *_ui_mdCardLabel(bool emergency, bool ids, bool group)
{
    if (emergency)
        return "EMERGENCY";
    if (!ids)
        return "VOICE";
    return group ? "GROUP CALL" : "PRIVATE CALL";
}
#endif

#endif /* CONFIG_DMR_RX */

/**
 * The header under the status bar on a mode's main screen: the mode and
 * the filter in use (amber) on the left, the zone of memory mode on the
 * right (cyan; "No zone" in grey when the list has zones). The filter is
 * cut to the room the zone leaves.
 */
bool ui_keyedShown;
char ui_zonePlaceShown[12];

void _ui_mdHeader(const char *mode, const char *filter)
{
    ui_keyedShown = false;
    ui_zonePlaceShown[0] = '\0';
    static const color_t zoneCyan = { 90, 200, 255, 255 };
    static const color_t filterAmber = { 245, 181, 36, 255 };
    static const color_t heldPink = { 255, 80, 170, 255 };
    bool held = ui_headerHeld;
    ui_headerHeld = false;
    ui_headerShown = false;
    point_t pos = { layout.horizontal_pad, (uint16_t)(layout.top_h + 10) };
    const uint16_t gap = 6;

    /* From the left: the zone (in one) and place, then the filter or hold;
     * a padlock on the right for a keyed channel */
#ifdef CONFIG_CHLIST
    if (last_state.ui_screen == MAIN_MEM && last_state.bank_enabled) {
        const char *z = chlist_zoneName(last_state.bank);
        if (z != NULL) {
            char zone[20];
            snprintf(zone, sizeof(zone), "%s", z);
            gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, zoneCyan, "%s",
                      zone);
            pos.x += _ui_mdTextWidth(FONT_SIZE_6PT, zone) + 4;
            char place[12];
            if (_ui_mdZonePlace(place, sizeof(place))) {
                snprintf(ui_zonePlaceShown, sizeof(ui_zonePlaceShown), "%s",
                         place);
                gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdMuted, "%s",
                          place);
                pos.x += _ui_mdTextWidth(FONT_SIZE_6PT, place);
            }
            pos.x += gap - 4;
            ui_headerShown = true;
        }
    }
    uint16_t right = CONFIG_SCREEN_WIDTH - layout.horizontal_pad;
    if (last_state.ui_screen == MAIN_MEM) {
        int ch = state_listChannel(last_state.channel.mode);
        ui_keyedShown = _ui_mdKeyed(ch);
        if (ui_keyedShown)
            _ui_frameKeyed(); /* On the status bar, by the mode */
    }
#else
    const uint16_t right = CONFIG_SCREEN_WIDTH - layout.horizontal_pad;
#endif
    if (mode != NULL && mode[0] != '\0') {
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdMuted, "%s", mode);
        pos.x += _ui_mdTextWidth(FONT_SIZE_6PT, mode) + gap;
        ui_headerShown = true;
    }
    if (filter == NULL || filter[0] == '\0' || pos.x >= right)
        return;
    char f[32];
    snprintf(f, sizeof(f), "%s", filter);
    _ui_mdFit(f, FONT_SIZE_6PT, right - pos.x);
    gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
              held ? heldPink : filterAmber, "%s", f);
    ui_headerShown = true;
}

/**
 * The header of a mode's idle main screen: the channel number in memory
 * mode, VFO otherwise, then the filter; and the body's lines moved down
 * under it.
 */
static void _ui_mdHeaderStd(bool memory, const char *filter, point_t *l1,
                            point_t *big, point_t *small)
{
    static char where[16];
    /* A held talkgroup takes the filter's place */
    char hold[24];
    if (_ui_heldText(hold, sizeof(hold))) {
        filter = hold;
        ui_headerHeld = true;
        _ui_frameDropHeld();
    }
    if (memory && ui_left) {
        /* The number in a chip by the name, not in the header */
        snprintf(where, sizeof(where), "%u", last_state.channel_number);
        ui_bigNum = where;
        _ui_mdHeader("", filter);
    } else {
        if (memory)
            snprintf(where, sizeof(where), "Ch %u",
                     last_state.channel_number);
        else
            where[0] = '\0'; /* The big frequency says it is the VFO */
        _ui_mdHeader(where, filter);
    }
    /* Nothing in the header: the body stays up, a little closer to line 1 */
    if (!ui_headerShown) {
        if (big != NULL)
            big->y -= 4;
        if (small != NULL)
            small->y -= 4;
        return;
    }
    if (l1 != NULL)
        l1->y += 10;
    if (big != NULL)
        big->y += 6;
    if (small != NULL)
        small->y += 6;
}

#ifdef CONFIG_DMR_RX
/** The DMR receive filters: "RX TS1", "RX TS1 CC3", "CC3"; empty with none */
static void _ui_dmrFilterText(char *text, size_t len)
{
    uint8_t slots = last_state.settings.dmrSlotFilter;
    uint8_t cc = last_state.settings.dmrColourCode;

    text[0] = '\0';
    if (slots != 0)
        snprintf(text, len, "RX TS%u", slots);
    if (cc != 0) {
        size_t n = strlen(text);
        snprintf(text + n, len - n, "%sCC%u", (n > 0) ? " " : "", cc - 1);
    }
}

/** The DMR meter: volume, signal and decoding quality */
/*
 * The DMR signal level: the strongest of the last half second. A DMR mobile
 * sends one timeslot in two, 30 ms on and 30 off, and each reading of the
 * level falls on one or the other: the meter jumped between full and empty.
 */
#define DMR_RSSI_HOLD_MS 500
#define DMR_RSSI_SAMPLES 16

static float _ui_dmrRssi(void)
{
    static float level[DMR_RSSI_SAMPLES];
    static long long at[DMR_RSSI_SAMPLES];
    static unsigned pos;
    long long now = getTick();

    level[pos] = last_state.rssi;
    at[pos] = now;
    pos = (pos + 1) % DMR_RSSI_SAMPLES;

    float max = last_state.rssi;
    for (unsigned i = 0; i < DMR_RSSI_SAMPLES; i++) {
        if (at[i] != 0 && (now - at[i]) <= DMR_RSSI_HOLD_MS && level[i] > max)
            max = level[i];
    }
    return max;
}

static void _ui_drawDmrMeter(const struct dmrStatus *ds)
{
    unsigned slevel = rssiToSlevel(_ui_dmrRssi());
    unsigned quality = 0;

    /* Full at 12% symbol error or better, empty at 40% */
    if (ds->locked && ds->symbolError < 40)
        quality = (ds->symbolError <= 12) ? 255 :
                                            (40 - ds->symbolError) * 255 / 28;
    _ui_mdMeter("SIG", slevel, 11, _ui_mdTraffic(slevel, 7, 4), 0, "DEC",
                quality, 255, _ui_mdTraffic(quality, 170, 90));
}

/**
 * DMR main screen. During a call: the talkgroup or radio called large, the
 * talking radio, the timeslot and colour code, and how long it has been
 * talking. Else: what each timeslot is doing, the channel or frequency
 * large, and below it the frequency and the colour code.
 */
#ifdef CONFIG_DMR_TX
/**
 * While transmitting: who is called, as whom, on what, encrypted or not,
 * and for how long; the power and the microphone below.
 *
 * @param memory: memory mode (the channel's name and key), else VFO.
 * @param since: tick the transmission began.
 */
static void _ui_drawDmrTx(bool memory, long long since)
{
    const channel_t *ch = &last_state.channel;
    char text[40], freq[16];
    point_t l1 = layout.line1_pos, l2 = layout.line2_pos;
    point_t l3 = layout.line3_pos, l4 = layout.line4_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    l1.y += 3;
    l2.y += 1;
    l3.y -= 1;
    l4.y -= 3;
#endif

    bool encrypted = false;
#ifdef CONFIG_CHLIST
    encrypted = _ui_mdKeyed(state_listChannel(OPMODE_DMR));
#endif

#ifdef CONFIG_UI_STATUS_BAR
    {
        /* As a call heard: who is called, as whom, on what, how long */
        uint32_t tg = dmrTx_talkgroup(last_state.settings.dmrTxTg);
        char dst[24], src[24], place[40], d[24];
        const char *name = NULL;
        snprintf(dst, sizeof(dst), "TG %lu", (unsigned long)tg);
#ifdef CONFIG_CHLIST
        name = chlist_dmrName(tg);
#endif
        _ui_mdId(src, sizeof(src), dmrTx_radioId(last_state.settings.dmrTxId));
        _ui_mdFreq(freq, sizeof(freq), ch->tx_frequency);
        snprintf(place, sizeof(place), "%.16s  CC %u", memory ? ch->name : freq,
                 dmrTx_colourCode(last_state.settings.dmrTxCc));
        _ui_mdDuration(d, sizeof(d), getTick() - since);
        struct uiCallCard card = {
            .label = encrypted ? "ENCRYPTED TX" : "TRANSMITTING",
            .labelColor = encrypted ? mdWarn : mdTx,
            .state = d,
            .stateColor = encrypted ? mdWarn : mdTx,
            .lock = encrypted,
            .dst = dst,
            .dstColor = mdTx,
            .name = name,
            .src = src,
            .place = place,
        };
        _ui_drawCallCard(&card);
        _ui_mdMeter("PWR", ch->power / 100, 50, mdTx, 0, "MIC", _ui_micBar(),
                    255, mdTx);
        (void)text;
        (void)l1;
        (void)l2;
        (void)l3;
        (void)l4;
        return;
    }
#endif

    /* Line 1: the talkgroup called, large */
    point_t sym = l1;
    sym.y -= (gfx_getFontHeight(FONT_SIZE_12PT)
              - gfx_getFontHeight(layout.line1_font))
           / 2;
    gfx_drawSymbol(sym, layout.line1_symbol_size, TEXT_ALIGN_LEFT, mdTx,
                   SYMBOL_CALL_MADE);
    char id[24];
    _ui_mdId(id, sizeof(id), dmrTx_talkgroup(last_state.settings.dmrTxTg));
    snprintf(text, sizeof(text), "TG %s", id);
    _ui_mdBigLine(l1, FONT_SIZE_12PT, gfx_getFontHeight(layout.line1_font) + 2,
                  NULL, mdTx, text, mdTx);

    /* Line 2: as whom */
    _ui_mdId(id, sizeof(id), dmrTx_radioId(last_state.settings.dmrTxId));
    gfx_print(l2, layout.line2_font, TEXT_ALIGN_CENTER, color_white, "from %s",
              id);

    /* Line 3: where: the channel, or the frequency, and the colour code */
    _ui_mdFreq(freq, sizeof(freq), ch->tx_frequency);
    char name[sizeof(ch->name) + 1];
    snprintf(name, sizeof(name), "%s", memory ? ch->name : freq);
    /* A long name is cut so that the colour code stays on the line */
    for (size_t len = strlen(name);; len--) {
        name[len] = '\0';
        snprintf(text, sizeof(text), "%s  CC %u", name,
                 dmrTx_colourCode(last_state.settings.dmrTxCc));
        if (len <= 1
            || _ui_mdTextWidth(layout.line3_font, text)
                   <= CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad)
            break;
    }
    gfx_print(l3, layout.line3_font, TEXT_ALIGN_CENTER, mdPlace, "%s", text);

    /* Line 4: transmitting, for how long, and the privacy */
    char d[24];
    _ui_mdDuration(d, sizeof(d), getTick() - since);
    if (encrypted) {
        gfx_drawSymbol(l4, layout.line4_symbol_size, TEXT_ALIGN_LEFT, mdWarn,
                       SYMBOL_LOCK);
        gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdWarn,
                  "Encrypted TX %s", d);
    } else {
        gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdTx,
                  "Transmitting %s", d);
    }

    /* The power set, of 5 W, and the microphone */
    _ui_mdMeter("PWR", ch->power / 100, 50, mdTx, 0, "MIC", _ui_micBar(), 255,
                mdTx);
}
#endif

#ifdef UI_SMALL
/** The DMR main screen with no call (ui/ui_small.h) */
static void _ui_drawDmrSmall(const ui_state_t *ui_state,
                             const struct dmrStatus *ds, bool memory)
{
    char place[32], note[32], code[8] = "Any", slot[8] = "Both";
    char held[12] = "All", who[24], from[24] = "", ago[16];
    const bool station = ds->locked && ds->sync == DMR_SYNC_BS;
    struct smallMain m = {
        .hz = _ui_tunedHz(ds->tunedHz), .colour = color_white,
        .name = memory ? last_state.channel.name : NULL,
        .doing = station      ? (ds->tier3 ? "Trunked" : "Repeater") :
                 ds->locked   ? "Radio heard" : NULL,
        .doingColour = ds->locked ? mdVoice : mdMuted,
        .section = "Last calls",
    };
    _ui_smPlace(&m, place, sizeof(place), memory);
    _ui_smScan(ui_state, &m, note, sizeof(note), memory);

    /* What lets only some calls through is amber */
    const uint8_t cc = last_state.settings.dmrColourCode;
    const uint8_t slots = last_state.settings.dmrSlotFilter;
    const uint32_t hold = dmrStatus_hold();
    const bool heardCc = ds->locked && ds->ccKnown;
    if (cc != 0)
        snprintf(code, sizeof(code), "%u", cc - 1);
    else if (heardCc)
        snprintf(code, sizeof(code), "%u", ds->colourCode);
    if (slots != 0)
        snprintf(slot, sizeof(slot), "TS%u", slots);
    if (hold != 0) {
        snprintf(held, sizeof(held), "%lu", (unsigned long)hold);
        _ui_frameDropHeld();
    }
    m.detail[0] = (struct smallDetail){
        "Colour", code, cc != 0 ? mdTalk : heardCc ? color_white : mdMuted };
    m.detail[1] = (struct smallDetail){ "Slot", slot,
                                        slots != 0 ? mdTalk : mdMuted };
    m.detail[2] = (struct smallDetail){ hold != 0 ? "Held" : "Calls", held,
                                        hold != 0 ? mdTalk : mdMuted };

    struct smallHeard row = { who, color_white, from, mdMuted, ago };
    if (ds->nRecent > 0) {
        const struct dmrStatusCall *r = &ds->recent[0];
        _ui_mdCallDst(who, sizeof(who), &r->call);
        if (r->call.encrypted) {
            snprintf(from, sizeof(from), "encrypted");
            row.middleColour = mdWarn;
        } else if (r->call.ids) {
            _ui_mdId(from, sizeof(from), r->call.src);
        }
        _ui_mdAge(ago, sizeof(ago), getTick() - r->last);
        m.heard = &row;
        m.nHeard = 1;
    }
    small_main(&m);
}
#endif

#ifdef CONFIG_UI_TALL
/** The DMR calls heard last, for the list */
static unsigned _ui_dmrTallCalls(const struct dmrStatus *ds,
                                 struct tallCall *out)
{
    unsigned n = 0;
    for (; n < ds->nRecent && n < TALL_CALLS; n++) {
        const struct dmrStatusCall *r = &ds->recent[n];
        _ui_mdCallDst(out[n].dst, sizeof(out[n].dst), &r->call);
        out[n].src[0] = '\0';
        if (r->call.ids)
            _ui_mdId(out[n].src, sizeof(out[n].src), r->call.src);
        out[n].encrypted = r->call.encrypted;
        out[n].last = r->last;
    }
    return n;
}

/** The main screen with no call on a tall screen (ui/ui_tall.h) */
static void _ui_dmrTallIdle(ui_state_t *ui_state, const struct dmrStatus *ds,
                            bool memory)
{
    /* What is let through is amber: a talkgroup held, one timeslot, one
     * colour code. The colour code is else the one heard. */
    char code[8] = "", slot[8] = "Both";
    const uint8_t cc = last_state.settings.dmrColourCode;
    const uint8_t slots = last_state.settings.dmrSlotFilter;
    if (cc != 0)
        snprintf(code, sizeof(code), "%u", cc - 1);
    else if (ds->locked && ds->ccKnown)
        snprintf(code, sizeof(code), "%u", ds->colourCode);
    if (slots != 0)
        snprintf(slot, sizeof(slot), "%u", slots);
    const struct tallDigital screen = {
        .hz = _ui_tunedHz(ds->tunedHz),
        .rssi = _ui_dmrRssi(),
        .locked = ds->locked,
        .heard = ds->sync == DMR_SYNC_BS ? "On a repeater" : "Radio heard",
        .codeName = "CC",
        .code = code[0] != '\0' ? code : NULL,
        .codeSet = cc != 0,
        .hold = dmrStatus_hold(),
        .signal = ds->locked && ds->tier3 ? "Trunked" : NULL,
        .last = { "Slot", slot, slots != 0 ? mdTalk : mdMuted },
        .width = "12.5k",
    };
    struct tallCall calls[TALL_CALLS];
    _ui_tallDigitalIdle(ui_state, memory, &screen, calls,
                        _ui_dmrTallCalls(ds, calls));
}
#endif

void _ui_drawDmrMain(ui_state_t *ui_state, bool memory)
{
    (void)ui_state;
    struct dmrStatus ds;
    long long now = getTick();
    char text[40], freq[16];

#ifdef CONFIG_DMR_TX
    /* Transmitting (PTT or VOX): what goes out, not what was heard */
    static bool wasTx;
    static long long txSince;
    bool tx = (rtx_getCurrentStatus().opStatus == TX);
    if (tx && !wasTx)
        txSince = now;
    wasTx = tx;
    if (tx) {
        _ui_drawDmrTx(memory, txSince);
        return;
    }
#endif

    dmr_getStatus(&ds);

    const struct dmrStatusCall *sc = dmr_shownCall(&ds, now);
    /* A call on screen: nothing on the status bar (the call card has its
     * own place and colour code); else the header has the zone */
    if (sc != NULL) {
        const struct dmrCall *c = &sc->call;
#ifdef CONFIG_UI_STATUS_BAR
        {
            bool emergency = c->ids && (c->options & DMR_OPT_EMERGENCY);
            char dst[24], src[32], place[40], state[24], where[40];
            const char *name = NULL;
            _ui_framePill(UI_PILL_CALL);
            if (c->ids) {
                snprintf(dst, sizeof(dst), "%s %lu", c->group ? "TG" : "To",
                         (unsigned long)c->dst);
#ifdef CONFIG_CHLIST
                name = chlist_dmrName(c->dst);
#endif
                _ui_mdId(src, sizeof(src), c->src);
                _ui_mdAlias(src, sizeof(src), &ds, c);
            } else {
                snprintf(dst, sizeof(dst), "Voice");
            }
            /* Tier I direct, II a conventional repeater, III trunked */
#ifdef CONFIG_UI_TALL /* The tier is on a line of its own there */
            snprintf(place, sizeof(place), "%s  CC %u%s",
                     _ui_mdSlotName(c->slot), c->colourCode,
                     c->lateEntry ? "  late" : "");
#else
            snprintf(place, sizeof(place), "%s  CC %u  %s%s",
                     _ui_mdSlotName(c->slot), c->colourCode,
                     (ds.sync != DMR_SYNC_BS) ? "Tier I"
                     : ds.tier3               ? "Tier III"
                                              : "Tier II",
                     c->lateEntry ? "  late" : "");
#endif
            struct uiCallCard card = {
                .label = _ui_mdCardLabel(emergency, c->ids, c->group),
                .labelColor = emergency ? mdTx :
                              c->group  ? mdGroup :
                                          mdPrivate,
                .dst = dst,
                .dstColor = emergency ? mdTx : mdCalled,
                .name = name,
                .src = c->ids ? src : NULL,
                .place = place,
                .where = _ui_mdCardWhere(where, sizeof(where),
                                         _ui_tunedHz(ds.tunedHz), memory),
            };
            _ui_mdCardState(&card, state, sizeof(state),
                            c->encrypted ? "Encrypted" : NULL, sc->active,
                            now - sc->start);
#ifdef CONFIG_UI_TALL
            struct tallCall calls[TALL_CALLS];
            _ui_tallCall(&card, memory, _ui_tunedHz(ds.tunedHz), _ui_dmrRssi(),
                         sc->active, calls, _ui_dmrTallCalls(&ds, calls));
#else
            _ui_drawCallCard(&card);
            _ui_drawDmrMeter(&ds);
#endif
            return;
        }
#endif
        point_t l1 = layout.line1_pos, l2 = layout.line2_pos;
        point_t l3 = layout.line3_pos, l4 = layout.line4_pos;
#if CONFIG_SCREEN_HEIGHT > 127
        l1.y += 3;
        l2.y += 1;
        l3.y -= 1;
        l4.y -= 3;
#endif
        bool emergency = c->ids && (c->options & DMR_OPT_EMERGENCY);
        color_t dstColor = emergency ? mdTx : mdGroup;

        point_t sym = l1;
        sym.y -= (gfx_getFontHeight(FONT_SIZE_12PT)
                  - gfx_getFontHeight(layout.line1_font))
               / 2;
        gfx_drawSymbol(sym, layout.line1_symbol_size, TEXT_ALIGN_LEFT, dstColor,
                       SYMBOL_CALL_RECEIVED);
        _ui_mdCallDst(text, sizeof(text), c);
        _ui_mdBigLine(l1, FONT_SIZE_12PT,
                      gfx_getFontHeight(layout.line1_font) + 2, NULL, dstColor,
                      text, dstColor);

        gfx_drawSymbol(l2, layout.line2_symbol_size, TEXT_ALIGN_LEFT,
                       color_white, SYMBOL_CALL_MADE);
        if (c->ids) {
            _ui_mdSrc(text, sizeof(text), c->src);
            _ui_mdAlias(text, sizeof(text), &ds, c);
            gfx_print(l2, layout.line2_font, TEXT_ALIGN_CENTER, color_white,
                      "%s", text);
        } else
            gfx_print(l2, layout.line2_font, TEXT_ALIGN_CENTER, mdMuted,
                      "unknown");

        snprintf(text, sizeof(text), "%s  CC %u%s", _ui_mdSlotName(c->slot),
                 c->colourCode, c->lateEntry ? "  late" : "");
        gfx_print(l3, layout.line3_font, TEXT_ALIGN_CENTER, mdPlace, "%s",
                  text);

        if (emergency) {
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdTx,
                      "Emergency");
        } else if (c->encrypted) {
            gfx_drawSymbol(l4, layout.line4_symbol_size, TEXT_ALIGN_LEFT,
                           mdWarn, SYMBOL_LOCK);
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdWarn,
                      "Encrypted");
        } else if (sc->active) {
            char d[24];
            _ui_mdDuration(d, sizeof(d), now - sc->start);
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdTalk,
                      "Voice %s", d);
        } else {
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdMuted,
                      "Ended");
        }
        _ui_drawDmrMeter(&ds);
        return;
    }

#ifdef CONFIG_UI_TALL
    _ui_dmrTallIdle(ui_state, &ds, memory);
    return;
#endif
#ifdef UI_SMALL
    _ui_drawDmrSmall(ui_state, &ds, memory);
    _ui_drawDmrMeter(&ds);
    return;
#endif

    /*
     * No call. Line 1: the last call heard, or the state of the signal, and
     * the colour code. Then the station large: the channel, or the
     * frequency in VFO mode; below it the channel's frequency, or what each
     * timeslot carries.
     */
    point_t big, small;
    point_t l1 = layout.line1_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    l1.y += 2;
#endif
    _ui_mdLines(&big, &small);

    /* The mode first, as the "D" of the large line was */
    struct mdPiece p[4];
    size_t n = 0;
    {
        char filt[24], mode[16];
        _ui_dmrFilterText(filt, sizeof(filt));
        /* The mode is on the status bar */
        static char num[8];
        if (memory && ui_left) {
            /* The number in a chip by the name */
            snprintf(num, sizeof(num), "%u", last_state.channel_number);
            ui_bigNum = num;
            mode[0] = '\0';
        } else if (memory)
            snprintf(mode, sizeof(mode), "Ch %u", last_state.channel_number);
        else
            mode[0] = '\0'; /* The big frequency says it is the VFO */
        if (_ui_heldText(filt, sizeof(filt))) {
            ui_headerHeld = true;
            _ui_frameDropHeld();
        }
        _ui_mdHeader(mode, filt);
    }
    /* The body lower, under the header: less black at the bottom */
    if (ui_headerShown) {
        l1.y += 10;
        big.y += 6;
        small.y += 6;
    } else {
        big.y -= 4;
        small.y -= 4;
    }
    if (ds.nRecent > 0) {
        /* Who was heard last: the caller, by name if a contact */
        char age[16];
        if (ds.recent[0].call.ids)
            _ui_mdId(p[n].text, sizeof(p[n].text), ds.recent[0].call.src);
        else
            _ui_mdCallDst(p[n].text, sizeof(p[n].text), &ds.recent[0].call);
        p[n++].color = mdHeard;
        _ui_mdAge(age, sizeof(age), now - ds.recent[0].last);
        snprintf(p[n].text, sizeof(p[n].text), "%s ago", age);
        p[n++].color = mdMuted;
    } else if (ds.locked) {
        snprintf(p[n].text, sizeof(p[n].text), "%s",
                 (ds.sync == DMR_SYNC_BS) ? "Repeater idle" : "Simplex");
        p[n++].color = mdMuted;
    } else {
        snprintf(p[n].text, sizeof(p[n].text), "No calls yet");
        p[n++].color = mdMuted;
    }
    if (ds.locked && ds.ccKnown) {
        snprintf(p[n].text, sizeof(p[n].text), "CC %u", ds.colourCode);
        p[n++].color = mdPlace;
    }
    if (ds.locked) {
        /* Tier I direct, II a conventional repeater, III trunked */
        snprintf(p[n].text, sizeof(p[n].text), "%s",
                 (ds.sync != DMR_SYNC_BS) ? "Tier I"
                 : ds.tier3               ? "Tier III"
                                          : "Tier II");
        p[n++].color = mdMuted;
    }
    n = _ui_mdFitHeard(p, n, true);
    _ui_mdPieces(l1, FONT_SIZE_6PT, p, n);

    uint32_t hz = _ui_tunedHz(ds.tunedHz);
    _ui_mdFreq(freq, sizeof(freq), hz);

    /*
     * As the FM screen: in memory mode the channel's name large and its
     * number and frequency below; in VFO mode the frequency large
     */
    if (memory)
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, color_white,
                      last_state.channel.name, color_white);
    else
        _ui_mdBigFreq(big, hz, color_white);

    if (_ui_mdScanText(ui_state, small, memory, text, sizeof(text))) {
        _ui_mdSmallLine(small, yellow_fab413, text);
    } else if (!ds.locked || ds.sync != DMR_SYNC_BS) {
        _ui_mdIdleSmall(small, memory, freq);
        _ui_mdDetail(ui_state, small, memory);
    } else {
        /* Each timeslot: amber with a call, grey idle */
        n = 0;
        for (uint8_t t = 1; t <= 2; t++) {
            snprintf(p[n].text, sizeof(p[n].text), "TS%u %s", t,
                     ds.slot[t].active ? "call" : "idle");
            p[n++].color = ds.slot[t].active ? mdTalk : mdMuted;
        }
        _ui_mdPieces(small, layout.line4_font, p, n);
    }
    /* A channel with a privacy key: the padlock is on the status bar, by
     * the mode (_ui_mdHeader) */

    _ui_drawDmrMeter(&ds);
}

#if defined(CONFIG_NXDN_RX) || defined(CONFIG_P25_RX)
/**
 * The name of the memory channel a trunked follower roamed to, when it is
 * not the channel selected; the selected one's name otherwise. Looked up
 * once per frequency.
 */
static const char *_ui_trunkSiteName(uint32_t hz)
{
    static uint32_t cachedHz;
    static char cached[sizeof(last_state.channel.name)];
    channel_t ch;

    if (hz == 0 || hz == last_state.channel.rx_frequency)
        return last_state.channel.name;
    if (hz != cachedHz) {
        cachedHz = hz;
        cached[0] = '\0';
        for (uint16_t i = 0; cps_readChannel(&ch, i) == 0; i++) {
            if (ch.rx_frequency == hz) {
                snprintf(cached, sizeof(cached), "%s", ch.name);
                break;
            }
        }
    }
    return (cached[0] != '\0') ? cached : last_state.channel.name;
}
#endif

#ifdef CONFIG_NXDN_RX
/** Who an NXDN call is to: TG 100, or the unit called */
static void _ui_nxdnCallDst(char *buf, size_t len, const struct nxdnCall *c)
{
    const char *name = NULL;
#ifdef CONFIG_CHLIST
    if (c->ids)
        name = chlist_nxdnName(c->dst);
#endif
    if (!c->ids)
        snprintf(buf, len, "Voice");
    else if (name != NULL)
        snprintf(buf, len, "%s", name);
    else
        snprintf(buf, len, "%s %u", c->group ? "TG" : "To", c->dst);
}

/** An NXDN unit as shown: its name from the list (NXDN_ID), else ID n */
static void _ui_nxdnUnit(char *buf, size_t len, uint16_t id)
{
    const char *name = NULL;
#ifdef CONFIG_CHLIST
    name = chlist_nxdnName(id);
#endif
    if (name != NULL)
        snprintf(buf, len, "%s", name);
    else
        snprintf(buf, len, "ID %u", id);
}

static const char *_ui_nxdnCipher(uint8_t cipher)
{
    switch (cipher) {
        case NXDN_CIPHER_SCRAMBLER:
            return "Scrambled";
        case NXDN_CIPHER_DES:
            return "DES";
        case NXDN_CIPHER_AES:
            return "AES";
        default:
            return "Encrypted";
    }
}

/** The NXDN meter: volume, signal and decoding quality, as DMR's */
static void _ui_drawNxdnMeter(const struct nxdnStatus *ns)
{
    unsigned slevel = rssiToSlevel(last_state.rssi);
    unsigned quality = 0;

    if (ns->locked && ns->symbolError < 40)
        quality = (ns->symbolError <= 12) ? 255 :
                                            (40 - ns->symbolError) * 255 / 28;
    _ui_mdMeter("SIG", slevel, 11, _ui_mdTraffic(slevel, 7, 4), 0, "DEC",
                quality, 255, _ui_mdTraffic(quality, 170, 90));
}

/**
 * NXDN main screen, as DMR's. During a call: the group or unit called
 * large, the talking unit, the RAN (and the traffic channel of a call
 * followed from a control channel), and how long it has been talking.
 * Else: the last call heard ("NXDN CC" on a control channel), the channel
 * or frequency large, and below it the frequency.
 */
#ifdef CONFIG_NXDN_TX
/**
 * While transmitting: who is called, as whom, on what, for how long; the
 * power and the microphone below.
 *
 * @param memory: memory mode (the channel's name), else VFO.
 * @param since: tick the transmission began.
 */
static void _ui_drawNxdnTx(bool memory, long long since)
{
    const channel_t *ch = &last_state.channel;
    char text[40], freq[16], id[24];
    point_t l1 = layout.line1_pos, l2 = layout.line2_pos;
    point_t l3 = layout.line3_pos, l4 = layout.line4_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    l1.y += 3;
    l2.y += 1;
    l3.y -= 1;
    l4.y -= 3;
#endif

#ifdef CONFIG_UI_STATUS_BAR
    {
        /* As a call heard: who is called, as whom, on what, how long */
        uint16_t tg = nxdnTx_talkgroup(last_state.settings.nxdnTxTg);
        char dst[24], place[40], d[24];
        const char *name = NULL;
        snprintf(dst, sizeof(dst), "TG %u", tg);
#ifdef CONFIG_CHLIST
        name = chlist_nxdnName(tg);
#endif
        _ui_nxdnUnit(id, sizeof(id),
                     nxdnTx_unitId(last_state.settings.nxdnTxId));
        _ui_mdFreq(freq, sizeof(freq), ch->tx_frequency);
        snprintf(place, sizeof(place), "%.16s  RAN %u",
                 memory ? ch->name : freq,
                 nxdnTx_ran(last_state.settings.nxdnTxRan));
        _ui_mdDuration(d, sizeof(d), getTick() - since);
        struct uiCallCard card = {
            .state = d,
            .stateColor = mdTx,
            .dst = dst,
            .dstColor = mdTx,
            .name = name,
            .src = id,
            .place = place,
        };
        _ui_mdClearTx(&card, memory);
        _ui_drawCallCard(&card);
        _ui_mdMeter("PWR", ch->power / 100, 50, mdTx, 0, "MIC", _ui_micBar(),
                    255, mdTx);
        (void)text;
        (void)l1;
        (void)l2;
        (void)l3;
        (void)l4;
        return;
    }
#endif

    /* Line 1: the talkgroup called, large, by name if the list has it */
    point_t sym = l1;
    sym.y -= (gfx_getFontHeight(FONT_SIZE_12PT)
              - gfx_getFontHeight(layout.line1_font))
           / 2;
    gfx_drawSymbol(sym, layout.line1_symbol_size, TEXT_ALIGN_LEFT, mdTx,
                   SYMBOL_CALL_MADE);
    uint16_t tg = nxdnTx_talkgroup(last_state.settings.nxdnTxTg);
    const char *name = NULL;
#ifdef CONFIG_CHLIST
    name = chlist_nxdnName(tg);
#endif
    if (name != NULL)
        snprintf(text, sizeof(text), "%s", name);
    else
        snprintf(text, sizeof(text), "TG %u", tg);
    _ui_mdBigLine(l1, FONT_SIZE_12PT, gfx_getFontHeight(layout.line1_font) + 2,
                  NULL, mdTx, text, mdTx);

    /* Line 2: as whom */
    _ui_nxdnUnit(id, sizeof(id), nxdnTx_unitId(last_state.settings.nxdnTxId));
    gfx_print(l2, layout.line2_font, TEXT_ALIGN_CENTER, color_white, "from %s",
              id);

    /* Line 3: the channel, or the frequency, and the RAN; a long name cut */
    _ui_mdFreq(freq, sizeof(freq), ch->tx_frequency);
    char where[sizeof(ch->name) + 1];
    snprintf(where, sizeof(where), "%s", memory ? ch->name : freq);
    for (size_t len = strlen(where);; len--) {
        where[len] = '\0';
        snprintf(text, sizeof(text), "%s  RAN %u", where,
                 nxdnTx_ran(last_state.settings.nxdnTxRan));
        if (len <= 1
            || _ui_mdTextWidth(layout.line3_font, text)
                   <= CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad)
            break;
    }
    gfx_print(l3, layout.line3_font, TEXT_ALIGN_CENTER, mdPlace, "%s", text);

    /* Line 4: transmitting, for how long */
    char d[24];
    _ui_mdDuration(d, sizeof(d), getTick() - since);
    gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdTx, "Transmitting %s",
              d);

    _ui_mdMeter("PWR", ch->power / 100, 50, mdTx, 0, "MIC", _ui_micBar(), 255,
                mdTx);
}
#endif

/**
 * Under the small line, left: the system and site code of the Location ID a
 * trunked control channel sends ("Sys 16  Site 714", "Cat 1" first if the
 * category is not 0). Nothing until it is heard.
 *
 * @return true if drawn.
 */
static bool _ui_nxdnSite(point_t small, const struct nxdnStatus *ns)
{
    char loc[40];
    if (!ns->control
        || !nxdnStatus_locationText(loc, sizeof(loc), ns->location))
        return false;
    gfx_print((point_t){ layout.horizontal_pad, (uint16_t)(small.y + 13) },
              FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdPlace, "%s", loc);
    return true;
}

#ifdef CONFIG_UI_TALL
/** The calls heard last, for the list */
static unsigned _ui_nxdnTallCalls(const struct nxdnStatus *st,
                                  struct tallCall *out)
{
    unsigned n = 0;
    for (; n < st->nRecent && n < TALL_CALLS; n++) {
        const struct nxdnStatusCall *r = &st->recent[n];
        _ui_nxdnCallDst(out[n].dst, sizeof(out[n].dst), &r->call);
        out[n].src[0] = '\0';
        if (r->call.ids)
            _ui_nxdnUnit(out[n].src, sizeof(out[n].src), r->call.src);
        out[n].encrypted = r->call.ids && r->call.cipher != NXDN_CIPHER_NONE;
        out[n].last = r->last;
    }
    return n;
}
#endif

void _ui_drawNxdnMain(ui_state_t *ui_state, bool memory)
{
    (void)ui_state;
    struct nxdnStatus ns;
    long long now = getTick();
    char text[40], freq[16];

#ifdef CONFIG_NXDN_TX
    static bool wasTx;
    static long long txSince;
    bool tx = (rtx_getCurrentStatus().opStatus == TX);
    if (tx && !wasTx)
        txSince = now;
    wasTx = tx;
    if (tx) {
        _ui_drawNxdnTx(memory, txSince);
        return;
    }
#endif

    nxdn_getStatus(&ns);

    const struct nxdnStatusCall *sc = nxdn_shownCall(&ns, now);
    if (sc != NULL) {
        const struct nxdnCall *c = &sc->call;
#ifdef CONFIG_UI_STATUS_BAR
        {
            bool emergency = c->ids && c->emergency;
            char dst[24], src[32], place[40], state[24], where[40];
            const char *name = NULL;
            _ui_framePill(UI_PILL_CALL);
            if (c->ids) {
                snprintf(dst, sizeof(dst), "%s %u", c->group ? "TG" : "To",
                         c->dst);
#ifdef CONFIG_CHLIST
                name = chlist_nxdnName(c->dst);
#endif
                _ui_nxdnUnit(src, sizeof(src), c->src);
            } else {
                snprintf(dst, sizeof(dst), "Voice");
            }
            if (ns.followHz != 0 || c->ranKnown) {
                snprintf(place, sizeof(place), "RAN %u%s", c->ran,
                         c->lateEntry ? "  late" : "");
            } else {
                snprintf(place, sizeof(place), "NXDN%s",
                         c->lateEntry ? "  late" : "");
            }
            struct uiCallCard card = {
                .where = _ui_mdCardWhere(where, sizeof(where),
                                         (ns.followHz != 0)
                                             ? ns.followHz
                                             : _ui_tunedHz(ns.tunedHz),
                                         memory),
                .label = _ui_mdCardLabel(emergency, c->ids, c->group),
                .labelColor = emergency ? mdTx :
                              c->group  ? mdGroup :
                                          mdPrivate,
                .dst = dst,
                .dstColor = emergency ? mdTx : mdCalled,
                .name = name,
                .src = c->ids ? src : NULL,
                .place = place,
            };
            bool enc = c->ids && c->cipher != NXDN_CIPHER_NONE;
            _ui_mdCardState(&card, state, sizeof(state),
                            enc ? _ui_nxdnCipher(c->cipher) : NULL, sc->active,
                            now - sc->start);
#ifdef CONFIG_UI_TALL
            struct tallCall calls[TALL_CALLS];
            _ui_tallCall(&card, memory, _ui_tunedHz(ns.tunedHz),
                         last_state.rssi, sc->active, calls,
                         _ui_nxdnTallCalls(&ns, calls));
#else
            _ui_drawCallCard(&card);
            _ui_drawNxdnMeter(&ns);
#endif
            return;
        }
#endif
        point_t l1 = layout.line1_pos, l2 = layout.line2_pos;
        point_t l3 = layout.line3_pos, l4 = layout.line4_pos;
#if CONFIG_SCREEN_HEIGHT > 127
        l1.y += 3;
        l2.y += 1;
        l3.y -= 1;
        l4.y -= 3;
#endif
        bool emergency = c->ids && c->emergency;
        color_t dstColor = emergency ? mdTx : mdGroup;

        point_t sym = l1;
        sym.y -= (gfx_getFontHeight(FONT_SIZE_12PT)
                  - gfx_getFontHeight(layout.line1_font))
               / 2;
        gfx_drawSymbol(sym, layout.line1_symbol_size, TEXT_ALIGN_LEFT, dstColor,
                       SYMBOL_CALL_RECEIVED);
        _ui_nxdnCallDst(text, sizeof(text), c);
        _ui_mdBigLine(l1, FONT_SIZE_12PT,
                      gfx_getFontHeight(layout.line1_font) + 2, NULL, dstColor,
                      text, dstColor);

        gfx_drawSymbol(l2, layout.line2_symbol_size, TEXT_ALIGN_LEFT,
                       color_white, SYMBOL_CALL_MADE);
        if (c->ids) {
            _ui_nxdnUnit(text, sizeof(text), c->src);
            gfx_print(l2, layout.line2_font, TEXT_ALIGN_CENTER, color_white,
                      "%s", text);
        } else
            gfx_print(l2, layout.line2_font, TEXT_ALIGN_CENTER, mdMuted,
                      "unknown");

        if (ns.followHz != 0) {
            /* Followed from a control channel: the traffic channel */
            _ui_mdFreq(freq, sizeof(freq), ns.followHz);
            snprintf(text, sizeof(text), "RAN %u  %s", c->ran, freq);
        } else if (c->ranKnown)
            snprintf(text, sizeof(text), "NXDN  RAN %u%s", c->ran,
                     c->lateEntry ? "  late" : "");
        else
            snprintf(text, sizeof(text), "NXDN%s",
                     c->lateEntry ? "  late" : "");
        gfx_print(l3, layout.line3_font, TEXT_ALIGN_CENTER, mdPlace, "%s",
                  text);

        if (emergency) {
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdTx,
                      "Emergency");
        } else if (c->ids && c->cipher != NXDN_CIPHER_NONE) {
            gfx_drawSymbol(l4, layout.line4_symbol_size, TEXT_ALIGN_LEFT,
                           mdWarn, SYMBOL_LOCK);
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdWarn, "%s",
                      _ui_nxdnCipher(c->cipher));
        } else if (sc->active) {
            char d[24];
            _ui_mdDuration(d, sizeof(d), now - sc->start);
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdTalk,
                      "Voice %s", d);
        } else {
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdMuted,
                      "Ended");
        }
        _ui_drawNxdnMeter(&ns);
        return;
    }

#ifdef CONFIG_UI_TALL
    char code[8];
    const uint8_t ran = last_state.settings.nxdnRan;
    snprintf(code, sizeof(code), "%u", (ran != 0) ? ran - 1 : ns.ran);
    struct tallCall calls[TALL_CALLS];
    const struct tallDigital screen = {
        .hz = _ui_tunedHz(ns.tunedHz),
        .locked = ns.locked,
        .codeName = "RAN",
        .code = (ran != 0 || (ns.locked && ns.ranKnown)) ? code : NULL,
        .codeSet = ran != 0,
        .hold = nxdnStatus_hold(),
        .signal = ns.control ? "Trunked" : ns.locked ? "Direct" : NULL,
        .last = { "Rate", state.nxdn96 ? "9600" : "4800", color_white },
        .rssi = last_state.rssi,
        .heard = "Signal heard",
        .width = state.nxdn96 ? "12.5k" : "6.25k",
    };
    (void)text;
    _ui_tallDigitalIdle(ui_state, memory, &screen, calls,
                        _ui_nxdnTallCalls(&ns, calls));
#else
    /* No call: line 1 the mode, the last call heard and the RAN */
    point_t big, small;
    point_t l1 = layout.line1_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    l1.y += 2;
#endif
    _ui_mdLines(&big, &small);

    {
        char filt[32];
        _ui_tgFilterText(filt, sizeof(filt));
        _ui_mdHeaderStd(memory, filt, &l1, &big, &small);
    }
    struct mdPiece p[4];
    size_t n = 0;
    if (ns.control) {
        snprintf(p[n].text, sizeof(p[n].text), "Control");
        p[n++].color = mdMuted;
    }
    if (ns.nRecent > 0) {
        char age[16];
        if (ns.recent[0].call.ids)
            _ui_nxdnUnit(p[n].text, sizeof(p[n].text), ns.recent[0].call.src);
        else
            snprintf(p[n].text, sizeof(p[n].text), "Voice");
        p[n++].color = mdHeard;
        _ui_mdAge(age, sizeof(age), now - ns.recent[0].last);
        snprintf(p[n].text, sizeof(p[n].text), "%s ago", age);
        p[n++].color = mdMuted;
    } else if (ns.locked) {
        snprintf(p[n].text, sizeof(p[n].text), "Carrier");
        p[n++].color = mdMuted;
    } else {
        snprintf(p[n].text, sizeof(p[n].text), "No calls yet");
        p[n++].color = mdMuted;
    }
    if (ns.locked && ns.ranKnown) {
        snprintf(p[n].text, sizeof(p[n].text), "RAN %u", ns.ran);
        p[n++].color = mdPlace;
    }
    n = _ui_mdFitHeard(p, n, true);
    _ui_mdPieces(l1, FONT_SIZE_6PT, p, n);

    uint32_t hz = _ui_tunedHz(ns.tunedHz);
    _ui_mdFreq(freq, sizeof(freq), hz);

    /* Roamed to another site of the list: its channel's name */
    if (memory)
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, color_white,
                      ns.control ? _ui_trunkSiteName(hz) :
                                   last_state.channel.name,
                      color_white);
    else
        _ui_mdBigFreq(big, hz, color_white);

#ifdef CONFIG_UI_STATUS_BAR
    if (ns.searching)
        _ui_framePill(UI_PILL_SCAN);
#endif
    if (_ui_mdScanText(ui_state, small, memory, text, sizeof(text))) {
        _ui_mdSmallLine(small, yellow_fab413, text);
    } else if (ns.searching) {
        _ui_mdSmallLine(small, yellow_fab413, "Searching sites");
    } else if (memory && ns.control && hz != last_state.channel.rx_frequency) {
        snprintf(text, sizeof(text), "Roamed  %s", freq);
        _ui_mdSmallLine(small, mdMuted, text);
        _ui_nxdnSite(small, &ns);
    } else {
        _ui_mdIdleSmall(small, memory, freq);
        /* A control channel heard: its system and site, instead of the
         * "RX only" the channel would say */
        if (!_ui_nxdnSite(small, &ns))
            _ui_mdDetail(ui_state, small, memory);
    }

    _ui_drawNxdnMeter(&ns);
#endif
}
#endif /* CONFIG_NXDN_RX */

#ifdef CONFIG_P25_RX
/** Who a P25 call is to: the talkgroup's name from the list (P25_TG),
 *  TG 100, or the unit called */
static void _ui_p25CallDst(char *buf, size_t len, const struct p25Call *c)
{
    const char *name = NULL;
#ifdef CONFIG_CHLIST
    if ((c->ids || c->dstKnown) && c->group)
        chlist_p25Talkgroup(c->dst, &name, NULL, NULL, NULL);
#endif
    if (!c->ids && !c->dstKnown)
        snprintf(buf, len, "Voice");
    else if (name != NULL)
        snprintf(buf, len, "%s", name);
    else
        snprintf(buf, len, "%s %lu", c->group ? "TG" : "To",
                 (unsigned long)c->dst);
}

/** A P25 encryption algorithm as shown */
static const char *_ui_p25Alg(uint8_t alg)
{
    switch (alg) {
        case 0x81:
            return "DES";
        case 0x83:
            return "3DES";
        case 0x84:
            return "AES";
        case 0xAA:
            return "ADP";
        default:
            return "Encrypted";
    }
}

/* The Phase 2 call closed with red: its talkgroup and channel, kept while
 * it is granted again and again, forgotten once it is not shown */
static uint32_t p25ClosedDst, p25ClosedHz;

static bool _ui_p25TdmaClosed(const struct p25TdmaCall *t)
{
    return (t->grant.dst == p25ClosedDst) && (t->hz == p25ClosedHz);
}

/**
 * Red on the main screen with no call: close the Phase 2 call shown (granted,
 * not followed).
 *
 * @return true if one was closed.
 */
bool _ui_p25ClosePopup(void)
{
    struct p25Status ps;
    p25_getStatus(&ps);
    const struct p25TdmaCall *tdma = p25_shownTdma(&ps, getTick());
    if (tdma == NULL || _ui_p25TdmaClosed(tdma))
        return false;
    p25ClosedDst = tdma->grant.dst;
    p25ClosedHz = tdma->hz;
    return true;
}

/** The P25 meter: signal and decoding quality, as DMR's */
static void _ui_drawP25Meter(const struct p25Status *ps)
{
    unsigned slevel = rssiToSlevel(last_state.rssi);
    unsigned quality = 0;

    if (ps->locked && ps->symbolError < 40)
        quality = (ps->symbolError <= 12) ? 255 :
                                            (40 - ps->symbolError) * 255 / 28;
    _ui_mdMeter("SIG", slevel, 11, _ui_mdTraffic(slevel, 7, 4), 0, "DEC",
                quality, 255, _ui_mdTraffic(quality, 170, 90));
}

/**
 * P25 main screen, as NXDN's. During a call: the group or unit called
 * large, the talking unit, the NAC (and the voice channel of a call
 * followed from a control channel), and how long it has been talking.
 * Else: the last call heard ("P25 CC" on a control channel), the channel
 * or frequency large, and below it the frequency, or the Phase 2 call
 * granted last (not followed: its frequency and slot).
 */
#if defined(CONFIG_P25_TX) && defined(CONFIG_UI_STATUS_BAR)
/**
 * While transmitting (C62_P25_TX): who is called, as whom, on what, for how
 * long; the power and the microphone below.
 *
 * @param memory: memory mode (the channel's name), else VFO.
 * @param since: tick the transmission began.
 */
static void _ui_drawP25Tx(bool memory, long long since)
{
    const channel_t *ch = &last_state.channel;
    char dst[24], id[24], freq[16], place[40], d[24];
    const char *name = NULL;

    uint16_t tg = p25Tx_talkgroup(last_state.settings.p25TxTg);
    uint32_t src = p25Tx_radioId(last_state.settings.p25TxId);
#ifdef CONFIG_CHLIST
    /* A list channel's own, as OpMode_P25 sends them */
    if (memory) {
        uint16_t chTg;
        uint32_t chId;
        if (chlist_p25ChannelTx(ch->name, ch->rx_frequency, &chTg, &chId)) {
            tg = chTg;
            src = chId;
        }
    }
#endif
    snprintf(dst, sizeof(dst), "TG %u", (unsigned)tg);
#ifdef CONFIG_CHLIST
    chlist_p25Talkgroup(tg, &name, NULL, NULL, NULL);
#endif
    snprintf(id, sizeof(id), "ID %lu", (unsigned long)src);
    _ui_mdFreq(freq, sizeof(freq), ch->tx_frequency);
    snprintf(place, sizeof(place), "%.16s", memory ? ch->name : freq);
    _ui_mdDuration(d, sizeof(d), getTick() - since);
    struct uiCallCard card = {
        .label = "TRANSMITTING",
        .labelColor = mdTx,
        .state = d,
        .stateColor = mdTx,
        .dst = dst,
        .dstColor = mdTx,
        .name = name,
        .src = id,
        .place = place,
    };
    _ui_drawCallCard(&card);
    _ui_mdMeter("PWR", ch->power / 100, 50, mdTx, 0, "MIC", _ui_micBar(), 255,
                mdTx);
}
#endif

#ifdef CONFIG_UI_TALL
/** The calls heard last, for the list */
static unsigned _ui_p25TallCalls(const struct p25Status *st,
                                  struct tallCall *out)
{
    unsigned n = 0;
    for (; n < st->nRecent && n < TALL_CALLS; n++) {
        const struct p25StatusCall *r = &st->recent[n];
        _ui_p25CallDst(out[n].dst, sizeof(out[n].dst), &r->call);
        out[n].src[0] = '\0';
        if (r->call.ids && r->call.src != 0)
            snprintf(out[n].src, sizeof(out[n].src), "ID %lu",
                     (unsigned long)r->call.src);
        out[n].encrypted = r->call.encKnown && r->call.encrypted;
        out[n].last = r->last;
    }
    return n;
}
#endif

void _ui_drawP25Main(ui_state_t *ui_state, bool memory)
{
    struct p25Status ps;
    long long now = getTick();
    char text[40], freq[16];

#if defined(CONFIG_P25_TX) && defined(CONFIG_UI_STATUS_BAR)
    static bool wasTx;
    static long long txSince;
    bool tx = (rtx_getCurrentStatus().opStatus == TX);
    if (tx && !wasTx)
        txSince = now;
    wasTx = tx;
    if (tx) {
        (void)ui_state;
        _ui_drawP25Tx(memory, txSince);
        return;
    }
#endif

    p25_getStatus(&ps);

    const struct p25StatusCall *sc = p25_shownCall(&ps, now);
    if (sc != NULL) {
        const struct p25Call *c = &sc->call;
#ifdef CONFIG_UI_STATUS_BAR
        {
            bool known = c->ids || c->dstKnown;
            char dst[24], src[24], place[40], state[24], where[40];
            const char *name = NULL;
            _ui_framePill(UI_PILL_CALL);
            if (known) {
                snprintf(dst, sizeof(dst), "%s %lu", c->group ? "TG" : "To",
                         (unsigned long)c->dst);
#ifdef CONFIG_CHLIST
                if (c->group)
                    chlist_p25Talkgroup(c->dst, &name, NULL, NULL, NULL);
#endif
            } else {
                snprintf(dst, sizeof(dst), "Voice");
            }
            bool srcKnown = c->ids && c->src != 0;
            snprintf(src, sizeof(src), "ID %lu", (unsigned long)c->src);
            if (ps.followHz != 0 && ps.followTdma) {
                snprintf(place, sizeof(place), "Phase 2  TS%u",
                         ps.followSlot + 1u);
            } else {
                snprintf(place, sizeof(place), "NAC %03X%s", c->nac,
                         c->lateEntry ? "  late" : "");
            }
            struct uiCallCard card = {
                .where = _ui_mdCardWhere(where, sizeof(where),
                                         (ps.followHz != 0)
                                             ? ps.followHz
                                             : _ui_tunedHz(ps.tunedHz),
                                         memory),
                .label = _ui_mdCardLabel(c->emergency, known, c->group),
                .labelColor = c->emergency ? mdTx :
                              c->group     ? mdGroup :
                                             mdPrivate,
                .dst = dst,
                .dstColor = c->emergency ? mdTx : mdCalled,
                .name = name,
                .src = srcKnown ? src : NULL,
                .place = place,
            };
            bool enc = c->encKnown && c->encrypted;
            _ui_mdCardState(&card, state, sizeof(state),
                            enc ? _ui_p25Alg(c->algId) : NULL, sc->active,
                            now - sc->start);
#ifdef CONFIG_UI_TALL
            struct tallCall calls[TALL_CALLS];
            _ui_tallCall(&card, memory, _ui_tunedHz(ps.tunedHz),
                         last_state.rssi, sc->active, calls,
                         _ui_p25TallCalls(&ps, calls));
#else
            _ui_drawCallCard(&card);
            _ui_drawP25Meter(&ps);
#endif
            return;
        }
#endif
        point_t l1 = layout.line1_pos, l2 = layout.line2_pos;
        point_t l3 = layout.line3_pos, l4 = layout.line4_pos;
#if CONFIG_SCREEN_HEIGHT > 127
        l1.y += 3;
        l2.y += 1;
        l3.y -= 1;
        l4.y -= 3;
#endif
        bool emergency = c->emergency;
        color_t dstColor = emergency ? mdTx : mdGroup;

        point_t sym = l1;
        sym.y -= (gfx_getFontHeight(FONT_SIZE_12PT)
                  - gfx_getFontHeight(layout.line1_font))
               / 2;
        gfx_drawSymbol(sym, layout.line1_symbol_size, TEXT_ALIGN_LEFT, dstColor,
                       SYMBOL_CALL_RECEIVED);
        _ui_p25CallDst(text, sizeof(text), c);
        _ui_mdBigLine(l1, FONT_SIZE_12PT,
                      gfx_getFontHeight(layout.line1_font) + 2, NULL, dstColor,
                      text, dstColor);

        gfx_drawSymbol(l2, layout.line2_symbol_size, TEXT_ALIGN_LEFT,
                       color_white, SYMBOL_CALL_MADE);
        if (c->ids && c->src != 0)
            gfx_print(l2, layout.line2_font, TEXT_ALIGN_CENTER, color_white,
                      "ID %lu", (unsigned long)c->src);
        else
            gfx_print(l2, layout.line2_font, TEXT_ALIGN_CENTER, mdMuted,
                      "unknown");

        if (ps.followHz != 0 && ps.followTdma) {
            /* Followed to a Phase 2 channel: its slot */
            _ui_mdFreq(freq, sizeof(freq), ps.followHz);
            snprintf(text, sizeof(text), "Ph2 TS%u  %s", ps.followSlot + 1u,
                     freq);
        } else if (ps.followHz != 0) {
            /* Followed from a control channel: the voice channel */
            _ui_mdFreq(freq, sizeof(freq), ps.followHz);
            snprintf(text, sizeof(text), "NAC %03X  %s", c->nac, freq);
        } else
            snprintf(text, sizeof(text), "P25  NAC %03X%s", c->nac,
                     c->lateEntry ? "  late" : "");
        gfx_print(l3, layout.line3_font, TEXT_ALIGN_CENTER, mdPlace, "%s",
                  text);

        if (emergency) {
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdTx,
                      "Emergency");
        } else if (c->encKnown && c->encrypted) {
            gfx_drawSymbol(l4, layout.line4_symbol_size, TEXT_ALIGN_LEFT,
                           mdWarn, SYMBOL_LOCK);
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdWarn, "%s",
                      _ui_p25Alg(c->algId));
        } else if (sc->active) {
            char d[24];
            _ui_mdDuration(d, sizeof(d), now - sc->start);
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdTalk,
                      "Voice %s", d);
        } else {
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdMuted,
                      "Ended");
        }
        _ui_drawP25Meter(&ps);
        return;
    }

#ifdef CONFIG_UI_TALL
    char nac[8];
    snprintf(nac, sizeof(nac), "%03X", ps.nac);
    struct tallCall calls[TALL_CALLS];
    const struct tallDigital screen = {
        .hz = _ui_tunedHz(ps.tunedHz),
        .locked = ps.locked,
        .codeName = "NAC",
        .code = (ps.locked && ps.nacKnown) ? nac : NULL,
        .hold = p25Status_hold(),
        .signal = ps.control ? "Trunked" : ps.locked ? "Direct" : NULL,
        .last = { "Phase", ps.tdmaSite ? "1 and 2" : "1", color_white },
        .rssi = last_state.rssi,
        .heard = "Signal heard",
        .width = "12.5k",
    };
    (void)text;
    _ui_tallDigitalIdle(ui_state, memory, &screen, calls,
                        _ui_p25TallCalls(&ps, calls));
#else
    /*
     * No call. Line 1: the last call heard and how long ago, else what the
     * radio hears (no signal, a signal that is not P25, a control channel
     * with no calls yet)
     */
    point_t big, small;
    point_t l1 = layout.line1_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    l1.y += 2;
#endif
    _ui_mdLines(&big, &small);

    {
        char filt[32];
        _ui_tgFilterText(filt, sizeof(filt));
        _ui_mdHeaderStd(memory, filt, &l1, &big, &small);
    }
    struct mdPiece p[5];
    size_t n = 0;
    if (ps.nRecent > 0) {
        char age[16];
        _ui_p25CallDst(p[n].text, sizeof(p[n].text), &ps.recent[0].call);
        p[n++].color = mdHeard;
        _ui_mdAge(age, sizeof(age), now - ps.recent[0].last);
        snprintf(p[n].text, sizeof(p[n].text), "%s ago", age);
        p[n++].color = mdMuted;
    } else if (ps.locked) {
        snprintf(p[n].text, sizeof(p[n].text),
                 ps.control ? "Control channel" : "Carrier");
        p[n++].color = mdPlace;
        snprintf(p[n].text, sizeof(p[n].text), "no calls yet");
        p[n++].color = mdMuted;
    } else {
        snprintf(p[n].text, sizeof(p[n].text), "No calls yet");
        p[n++].color = mdMuted;
    }
    n = _ui_mdFitHeard(p, n, true);
    _ui_mdPieces(l1, FONT_SIZE_6PT, p, n);

    uint32_t hz = _ui_tunedHz(ps.tunedHz);
    _ui_mdFreq(freq, sizeof(freq), hz);

    /* Roamed to another site of the list: its channel's name */
    if (memory)
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, color_white,
                      ps.control ? _ui_trunkSiteName(hz) :
                                   last_state.channel.name,
                      color_white);
    else
        _ui_mdBigFreq(big, hz, color_white);

    /*
     * Below it: a Phase 2 call not followed, the channel (memory mode), the
     * site of a control channel, or the NAC of a carrier
     */
    const struct p25TdmaCall *tdma = p25_shownTdma(&ps, now);
    if (tdma == NULL) {
        p25ClosedDst = 0;
        p25ClosedHz = 0;
    } else if (_ui_p25TdmaClosed(tdma)) {
        tdma = NULL;
    }
#ifdef CONFIG_UI_STATUS_BAR
    if (ps.searching)
        _ui_framePill(UI_PILL_SCAN);
#endif
    if (_ui_mdScanText(ui_state, small, memory, text, sizeof(text))) {
        _ui_mdSmallLine(small, yellow_fab413, text);
    } else if (ps.searching) {
        _ui_mdSmallLine(small, yellow_fab413, "Searching sites");
    } else if (tdma != NULL) {
        struct p25Call c = { 0 };
        c.ids = true;
        c.group = tdma->grant.group;
        c.dst = tdma->grant.dst;
        char dst[24];
        _ui_p25CallDst(dst, sizeof(dst), &c);
        snprintf(text, sizeof(text), "Ph2 %s  TS%u", dst, tdma->slot + 1u);
        _ui_mdFit(text, layout.line4_font,
                  CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad);
        _ui_mdSmallLine(small, mdWarn, text);
    } else if (memory && ps.control && hz != last_state.channel.rx_frequency) {
        snprintf(text, sizeof(text), "Roamed  %s", freq);
        _ui_mdSmallLine(small, mdMuted, text);
    } else if (ps.control && ps.siteKnown) {
        snprintf(text, sizeof(text), "Trunked  site %u%s", ps.site,
                 ps.tdmaSite ? "  Ph2" : "");
        _ui_mdSmallLine(small, mdMuted, text);
    } else if (ps.locked && ps.nacKnown && !memory) {
        snprintf(text, sizeof(text), "NAC %03X", ps.nac);
        _ui_mdSmallLine(small, mdMuted, text);
    } else {
        _ui_mdIdleSmall(small, memory, freq);
        _ui_mdDetail(ui_state, small, memory);
    }

    _ui_drawP25Meter(&ps);
#endif
}
#endif /* CONFIG_P25_RX */

#ifdef CONFIG_DPMR
/** The dPMR meter: signal and decoding quality, as NXDN's */
static void _ui_drawDpmrMeter(const struct dpmrStatus *ds)
{
    unsigned slevel = rssiToSlevel(last_state.rssi);
    unsigned quality = 0;

    if (ds->locked && ds->symbolError < 40)
        quality = (ds->symbolError <= 12) ? 255 :
                                            (40 - ds->symbolError) * 255 / 28;
    _ui_mdMeter("SIG", slevel, 11, _ui_mdTraffic(slevel, 7, 4), 0, "DEC",
                quality, 255, _ui_mdTraffic(quality, 170, 90));
}

/** Who a dPMR call is to: "TG 12345**" (its wild cards, or an All Call),
 *  "To 1234567", or "Voice" */
static void _ui_dpmrDst(char *buf, size_t len, const struct dpmrCall *c)
{
    char id[DPMR_ID_TEXT];

    if (!c->calledKnown) {
        snprintf(buf, len, "Voice");
        return;
    }
    dpmr_idText(c->called, id);
    snprintf(buf, len, "%s %s", dpmr_idIsGroup(c->called) ? "TG" : "To", id);
}

/** Who talks: "ID 1234567", or "unknown" */
static void _ui_dpmrSrc(char *buf, size_t len, const struct dpmrCall *c)
{
    char id[DPMR_ID_TEXT];

    if (!c->ownKnown) {
        snprintf(buf, len, "unknown");
        return;
    }
    dpmr_idText(c->own, id);
    snprintf(buf, len, "ID %s", id);
}

#ifdef CONFIG_DPMR_TX
/**
 * While transmitting, as NXDN's: who is called, as whom, on what, for how
 * long; the power and the microphone below.
 *
 * @param memory: memory mode (the channel's name), else VFO.
 * @param since: tick the transmission began.
 */
static void _ui_drawDpmrTx(bool memory, long long since)
{
    const channel_t *ch = &last_state.channel;
    uint32_t to = dpmrTx_called(last_state.settings.dpmrTxTo);
    unsigned code = dpmrTx_code(last_state.settings.dpmrTxCode,
                                ch->tx_frequency, to);
    char dst[24], id[DPMR_ID_TEXT], own[DPMR_ID_TEXT + 3];
    char freq[16], place[40], d[24];

    dpmr_idText(to, id);
    snprintf(dst, sizeof(dst), "%s %s", dpmr_idIsGroup(to) ? "TG" : "To", id);
    memcpy(own, "ID ", 3);
    dpmr_idText(dpmrTx_own(last_state.settings.dpmrTxId), &own[3]);
    _ui_mdFreq(freq, sizeof(freq), ch->tx_frequency);
    _ui_mdDuration(d, sizeof(d), getTick() - since);

#ifdef CONFIG_UI_STATUS_BAR
    snprintf(place, sizeof(place), "%.16s  CC %u", memory ? ch->name : freq,
             code);
    struct uiCallCard card = {
        .state = d,
        .stateColor = mdTx,
        .dst = dst,
        .dstColor = mdTx,
        .name = NULL,
        .src = own,
        .place = place,
    };
    _ui_mdClearTx(&card, memory);
    _ui_drawCallCard(&card);
#else
    _ui_mdBigLine(layout.line1_pos, FONT_SIZE_12PT,
                  gfx_getFontHeight(layout.line1_font) + 2, NULL, mdTx, dst,
                  mdTx);
    gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
              color_white, "from %s", own);
    snprintf(place, sizeof(place), "%.12s  CC %u", memory ? ch->name : freq,
             code);
    gfx_print(layout.line3_pos, layout.line3_font, TEXT_ALIGN_CENTER, mdPlace,
              "%s", place);
    gfx_print(layout.line4_pos, layout.line4_font, TEXT_ALIGN_CENTER, mdTx,
              "Transmitting %s", d);
#endif
    _ui_mdMeter("PWR", ch->power / 100, 50, mdTx, 0, "MIC", _ui_micBar(), 255,
                mdTx);
}
#endif

#ifdef CONFIG_UI_TALL
/** The calls heard last, for the list */
static unsigned _ui_dpmrTallCalls(const struct dpmrStatus *st,
                                  struct tallCall *out)
{
    unsigned n = 0;
    for (; n < st->nRecent && n < TALL_CALLS; n++) {
        const struct dpmrStatusCall *r = &st->recent[n];
        _ui_dpmrDst(out[n].dst, sizeof(out[n].dst), &r->call);
        out[n].src[0] = '\0';
        if (r->call.ownKnown)
            _ui_dpmrSrc(out[n].src, sizeof(out[n].src), &r->call);
        out[n].encrypted = r->call.scrambled;
        out[n].last = r->last;
    }
    return n;
}
#endif

/**
 * dPMR main screen, as NXDN's. During a call: who is called large, who
 * talks, the channel code, and how long it has been talking or why it is
 * not heard. Else: the last call heard, the channel or frequency large, and
 * below it the frequency.
 */
void _ui_drawDpmrMain(ui_state_t *ui_state, bool memory)
{
    struct dpmrStatus ds;
    long long now = getTick();
    char text[40], freq[16];

#ifdef CONFIG_DPMR_TX
    static bool wasTx;
    static long long txSince;
    bool tx = (rtx_getCurrentStatus().opStatus == TX);
    if (tx && !wasTx)
        txSince = now;
    wasTx = tx;
    if (tx) {
        _ui_drawDpmrTx(memory, txSince);
        return;
    }
#endif

    dpmr_getStatus(&ds);

    const struct dpmrStatusCall *sc = dpmr_shownCall(&ds, now);
    if (sc != NULL) {
        const struct dpmrCall *c = &sc->call;
        const char *silent = dpmr_silentText(sc);
        char dst[24], src[24], place[24];

        _ui_dpmrDst(dst, sizeof(dst), c);
        _ui_dpmrSrc(src, sizeof(src), c);
        if (c->codeKnown)
            snprintf(place, sizeof(place), "CC %u%s", c->code,
                     c->late ? "  late" : "");
        else
            snprintf(place, sizeof(place), "dPMR%s", c->late ? "  late" : "");
        bool group = c->calledKnown && dpmr_idIsGroup(c->called);
#ifdef CONFIG_UI_STATUS_BAR
        char state[24], where[40];
        _ui_framePill(UI_PILL_CALL);
        struct uiCallCard card = {
            .where = _ui_mdCardWhere(where, sizeof(where),
                                     _ui_tunedHz(ds.tunedHz), memory),
            .label = _ui_mdCardLabel(c->emergency, c->calledKnown, group),
            .labelColor = c->emergency ? mdTx : group ? mdGroup : mdPrivate,
            .dst = dst,
            .dstColor = c->emergency ? mdTx : mdCalled,
            .name = NULL,
            .src = c->ownKnown ? src : NULL,
            .place = place,
        };
        _ui_mdCardState(&card, state, sizeof(state), silent, sc->active,
                        now - sc->start);
        /* The lock is for a scrambled call, not data or another vocoder */
        card.lock = card.lock && c->scrambled;
#ifdef CONFIG_UI_TALL
        struct tallCall calls[TALL_CALLS];
        _ui_tallCall(&card, memory, _ui_tunedHz(ds.tunedHz), last_state.rssi,
                     sc->active, calls, _ui_dpmrTallCalls(&ds, calls));
#else
        _ui_drawCallCard(&card);
#endif
#else
        point_t l1 = layout.line1_pos, l2 = layout.line2_pos;
        point_t l3 = layout.line3_pos, l4 = layout.line4_pos;
        color_t color = c->emergency ? mdTx : group ? mdGroup : mdCalled;
        _ui_mdBigLine(l1, FONT_SIZE_12PT,
                      gfx_getFontHeight(layout.line1_font) + 2, NULL, color,
                      dst, color);
        gfx_print(l2, layout.line2_font, TEXT_ALIGN_CENTER,
                  c->ownKnown ? color_white : mdMuted, "%s", src);
        gfx_print(l3, layout.line3_font, TEXT_ALIGN_CENTER, mdPlace, "%s",
                  place);
        if (silent != NULL) {
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdWarn, "%s",
                      silent);
        } else if (sc->active) {
            char d[24];
            _ui_mdDuration(d, sizeof(d), now - sc->start);
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdTalk,
                      "Voice %s", d);
        } else {
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdMuted,
                      "Ended");
        }
#endif
#ifndef CONFIG_UI_TALL
        _ui_drawDpmrMeter(&ds);
#endif
        return;
    }

#ifdef CONFIG_UI_TALL
    char code[8];
    const uint8_t cc = last_state.settings.dpmrCode;
    snprintf(code, sizeof(code), "%u", (cc - 1) & 0x3f);
    struct tallCall calls[TALL_CALLS];
    const struct tallDigital screen = {
        .hz = _ui_tunedHz(ds.tunedHz),
        .locked = ds.locked,
        .codeName = "Colour",
        .code = (cc != 0) ? code : NULL,
        .codeSet = cc != 0,
        .signal = ds.locked ? "Direct" : NULL,
        .last = { "Rate", "4800", color_white },
        .rssi = last_state.rssi,
        .heard = "Signal heard",
        .width = "6.25k",
    };
    (void)text;
    (void)freq;
    _ui_tallDigitalIdle(ui_state, memory, &screen, calls,
                        _ui_dpmrTallCalls(&ds, calls));
#else
    /* No call: line 1 the mode and the last call heard */
    point_t big, small;
    point_t l1 = layout.line1_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    l1.y += 2;
#endif
    _ui_mdLines(&big, &small);

    {
        char filt[12] = "";
        if (last_state.settings.dpmrCode != 0)
            snprintf(filt, sizeof(filt), "CC %u",
                     (last_state.settings.dpmrCode - 1) & 0x3f);
        _ui_mdHeaderStd(memory, filt, &l1, &big, &small);
    }
    struct mdPiece p[3];
    size_t n = 0;
    if (ds.nRecent > 0) {
        char age[16];
        const struct dpmrCall *c = &ds.recent[0].call;
        if (c->ownKnown)
            _ui_dpmrSrc(p[n].text, sizeof(p[n].text), c);
        else
            snprintf(p[n].text, sizeof(p[n].text), "Voice");
        p[n++].color = mdHeard;
        _ui_mdAge(age, sizeof(age), now - ds.recent[0].last);
        snprintf(p[n].text, sizeof(p[n].text), "%s ago", age);
        p[n++].color = mdMuted;
    } else {
        snprintf(p[n].text, sizeof(p[n].text), "%s",
                 ds.locked ? "Carrier" : "No calls yet");
        p[n++].color = mdMuted;
    }
    n = _ui_mdFitHeard(p, n, true);
    _ui_mdPieces(l1, FONT_SIZE_6PT, p, n);

    uint32_t hz = last_state.channel.rx_frequency;
    _ui_mdFreq(freq, sizeof(freq), hz);
    if (memory)
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, color_white,
                      last_state.channel.name, color_white);
    else
        _ui_mdBigFreq(big, hz, color_white);

    if (_ui_mdScanText(ui_state, small, memory, text, sizeof(text))) {
        _ui_mdSmallLine(small, yellow_fab413, text);
    } else {
        _ui_mdIdleSmall(small, memory, freq);
        _ui_mdDetail(ui_state, small, memory);
    }

    _ui_drawDpmrMeter(&ds);
#endif
}
#endif /* CONFIG_DPMR */

#ifdef CONFIG_DPMR
/** A recent dPMR call's two lines, for the list below; both the code and why
 *  it was silent do not fit */
static color_t _ui_dpmrRecent(const struct dpmrStatusCall *r, char *dst,
                              size_t dstLen, char *line, size_t lineLen)
{
    const char *silent = dpmr_silentText(r);
    char src[DPMR_ID_TEXT] = "unknown", code[12] = "";

    _ui_dpmrDst(dst, dstLen, &r->call);
    if (r->call.ownKnown)
        dpmr_idText(r->call.own, src);
    if (r->call.codeKnown)
        snprintf(code, sizeof(code), "CC %u", r->call.code);
    snprintf(line, lineLen, "from %s  %s", src, silent ? silent : code);
    return (silent != NULL) ? mdWarn : mdCalled;
}
#endif


/**
 * Recent DMR calls (in R mode dPMR's), newest first: who was called, the
 * talking radio, the timeslot and how long ago. Up and Down scroll.
 */
void _ui_drawDmrRecent(ui_state_t *ui_state)
{
    struct dmrStatus ds;
    long long now = getTick();
    const char *title = "DMR calls";

    dmr_getStatus(&ds);
#ifdef CONFIG_DPMR
    struct dpmrStatus ps;
    const bool dpmr = (last_state.channel.mode == OPMODE_DPMR);
    if (dpmr) {
        dpmr_getStatus(&ps);
        ds.nRecent = ps.nRecent;
        title = "dPMR calls";
    }
#endif
    gfx_clearScreen();
#ifdef CONFIG_UI_STATUS_BAR
    /* The status bar names the list, the footer what red does */
    _ui_frameMode(title);
    _ui_frameKeys(NULL, "Back");
    const uint16_t bottom = UI_FOOTER_Y;
#else
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              "%s", title);
    const uint16_t bottom = CONFIG_SCREEN_HEIGHT;
#endif

#ifdef CONFIG_UI_TALL
    if (ds.nRecent == 0)
        tall_wrap(60, FULL_9PT, 20, mdMuted, "Calls heard come here");
    int y = TALL_BAR_H + 6;
    if (ui_state->menu_selected >= ds.nRecent)
        ui_state->menu_selected = (ds.nRecent > 0) ? ds.nRecent - 1 : 0;
    for (unsigned n = _ui_listFirst(ui_state->menu_selected, TALL_ROWS(y),
                                    ds.nRecent);
         n < ds.nRecent && y + TALL_ROW_H <= TALL_FOOT_Y;
         n++, y += TALL_ROW_H) {
        char dst[32], age[16], line[64];
        long long last;
        bool lock = false;
#ifdef CONFIG_DPMR
        if (dpmr) {
            _ui_dpmrRecent(&ps.recent[n], dst, sizeof(dst), line,
                           sizeof(line));
            last = ps.recent[n].last;
        } else
#endif
        {
            const struct dmrStatusCall *r = &ds.recent[n];
            char src[24] = "unknown";
            _ui_mdCallDst(dst, sizeof(dst), &r->call);
            if (r->call.ids)
                _ui_mdId(src, sizeof(src), r->call.src);
            snprintf(line, sizeof(line), "from %s   %s   CC %u", src,
                     _ui_mdSlotName(r->call.slot), r->call.colourCode);
            last = r->last;
            lock = r->call.encrypted;
        }
        _ui_mdAge(age, sizeof(age), now - last);
        tall_fit(line, FULL_8PT, TALL_RIGHT - TALL_LEFT - 8);
        const struct tallRow row = {
            .left = dst, .leftColour = color_white,
            .right = age, .rightColour = mdMuted,
            .sub = line, .subColour = mdMuted,
            .lock = lock,
        };
        tall_row(y, n == ui_state->menu_selected, &row);
    }
    _ui_frameDraw(ui_state);
    return;
#endif

    if (ds.nRecent == 0) {
        gfx_print(layout.line3_pos, layout.line3_font, TEXT_ALIGN_CENTER,
                  mdMuted, "None yet");
#ifdef CONFIG_UI_STATUS_BAR
        _ui_frameDraw(ui_state);
#endif
        return;
    }

    /* Two lines a call */
    uint16_t h = gfx_getFontHeight(FONT_SIZE_8PT);
    uint16_t hs = gfx_getFontHeight(FONT_SIZE_6PT);
    uint16_t row = h + hs + 6;
    uint16_t first = (ui_state->menu_selected < ds.nRecent) ?
                         ui_state->menu_selected :
                         ds.nRecent - 1;
    point_t pos = { layout.horizontal_pad, (uint16_t)(layout.top_h + h + 4) };

    for (uint8_t i = first; i < ds.nRecent; i++) {
        /* The row's second line must end above the bottom */
        if (pos.y + 2 * hs + 5 > bottom)
            break;
        char dst[24], age[16], line[56];
#ifdef CONFIG_DPMR
        if (dpmr) {
            color_t color = _ui_dpmrRecent(&ps.recent[i], dst, sizeof(dst),
                                           line, sizeof(line));
            _ui_mdAge(age, sizeof(age), now - ps.recent[i].last);
            gfx_print(pos, FONT_SIZE_8PT, TEXT_ALIGN_LEFT, color, "%s", dst);
            gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, mdMuted, "%s",
                      age);
            point_t second = { pos.x, (uint16_t)(pos.y + hs + 3) };
            gfx_print(second, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdMuted, "%s",
                      line);
            pos.y += row;
            continue;
        }
#endif
        const struct dmrStatusCall *r = &ds.recent[i];

        _ui_mdCallDst(dst, sizeof(dst), &r->call);
        _ui_mdAge(age, sizeof(age), now - r->last);
        gfx_print(pos, FONT_SIZE_8PT, TEXT_ALIGN_LEFT,
                  r->call.encrypted ? mdWarn : mdCalled, "%s", dst);
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, mdMuted, "%s", age);

        point_t sub = { pos.x, (uint16_t)(pos.y + hs + 3) };
        if (r->call.ids) {
            char src[24];
            _ui_mdId(src, sizeof(src), r->call.src);
            snprintf(line, sizeof(line), "from %s  %s", src,
                     _ui_mdSlotName(r->call.slot));
        } else
            snprintf(line, sizeof(line), "%s", _ui_mdSlotName(r->call.slot));
        gfx_print(sub, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, mdMuted, "%s", line);
        pos.y += row;
    }
#ifdef CONFIG_UI_STATUS_BAR
    _ui_frameDraw(ui_state);
#endif
}

#endif /* CONFIG_DMR_RX */

#endif /* CONFIG_UI_FM_SCREEN || CONFIG_DMR_RX */

#ifdef UI_CALL_HISTORY
/** @return the number of calls saved of a mode (Menu > Saved calls) */
int _ui_historyCount(uint8_t mode)
{
    struct callStoreInfo ci;
    int n = 0;
    for (uint16_t i = 0; callStore_info(i, &ci); i++)
        if (callStore_mode(&ci) == mode)
            n++;
    return n;
}
#endif /* UI_CALL_HISTORY */

#if defined(CONFIG_DSTAR) || defined(CONFIG_YSF)
/**
 * D-STAR and YSF main screen. During a call: who it is for (CQCQCQ, ALL)
 * large, who talks, the repeater (D-STAR) or DG-ID (YSF), and how long it
 * has talked; the D-STAR message below. Else: the mode, the last caller,
 * the channel or frequency large, and below it the frequency.
 */
#if defined(CONFIG_DV_TX) && defined(CONFIG_UI_STATUS_BAR)
/** S and Y transmitting: to whom (CQCQCQ, ALL), from the M17 callsign */
static void _ui_drawDvTx(bool memory, bool dstar, long long since)
{
    const channel_t *ch = &last_state.channel;
    char src[16], freq[16], place[40], d[24];
    char rpt[9] = "", ur[9] = "ALL";

    if (dstar)
        state_dstarRoute(rpt, ur);
    snprintf(src, sizeof(src), "%.10s",
             last_state.settings.callsign[0] ? last_state.settings.callsign :
                                               "N0CALL");
    _ui_mdFreq(freq, sizeof(freq), ch->tx_frequency);
    snprintf(place, sizeof(place), "%s  %.16s", dstar ? "D-STAR" : "YSF",
             memory ? ch->name : freq);
    if (rpt[0] != '\0')
        snprintf(place, sizeof(place), "via %s  %s", rpt, freq);
    _ui_mdDuration(d, sizeof(d), getTick() - since);
    struct uiCallCard card = {
        .label = "TRANSMITTING",
        .labelColor = mdTx,
        .state = d,
        .stateColor = mdTx,
        .dst = ur,
        .dstColor = mdTx,
        .name = NULL,
        .src = src,
        .place = place,
    };
    _ui_drawCallCard(&card);
    _ui_mdMeter("PWR", ch->power / 100, 50, mdTx, 0, "MIC", _ui_micBar(), 255,
                mdTx);
}
#endif

#ifdef CONFIG_UI_TALL
/** The last call heard, the only one kept, for the list */
static unsigned _ui_dvTallCalls(const struct dvStatus *dv,
                                struct tallCall *out)
{
    const struct dvCall *c = &dv->call;
    if (c->last == 0 || c->src[0] == '\0')
        return 0;
    snprintf(out->dst, sizeof(out->dst), "%s",
             (c->dst[0] != '\0') ? c->dst : "Voice");
    snprintf(out->src, sizeof(out->src), "%s", c->src);
    out->encrypted = false;
    out->last = c->last;
    return 1;
}
#endif

void _ui_drawDvMain(ui_state_t *ui_state, bool memory)
{
    struct dvStatus dv;
    long long now = getTick();
    char text[40], freq[16];
    bool dstar = (last_state.channel.mode == OPMODE_DSTAR);
#ifndef CONFIG_UI_TALL
    const char *name = dstar ? "D-STAR" : "YSF";
#endif

#if defined(CONFIG_DV_TX) && defined(CONFIG_UI_STATUS_BAR)
    static bool wasTx;
    static long long txSince;
    bool tx = (rtx_getCurrentStatus().opStatus == TX);
    if (tx && !wasTx)
        txSince = now;
    wasTx = tx;
    if (tx) {
        (void)ui_state;
        _ui_drawDvTx(memory, dstar, txSince);
        return;
    }
#endif

    dv_getStatus(&dv);
    unsigned slevel = rssiToSlevel(last_state.rssi);

    const struct dvCall *c = dv_shownCall(&dv, now);
    if (c != NULL) {
        char place[40], state[24];
        if (dstar && c->rpt1[0] != '\0')
            snprintf(place, sizeof(place), "via %s%s", c->rpt1,
                     c->late ? "  late" : "");
        else if (!dstar)
            snprintf(place, sizeof(place),
#ifdef CONFIG_UI_TALL /* The mode is above */
                     "DG-ID %u%s",
#else
                     "YSF  DG-ID %u%s",
#endif
                     c->dgid,
                     c->late ? "  late" : "");
        else
            snprintf(place, sizeof(place), "D-STAR%s",
                     c->late ? "  late" : "");
#ifdef CONFIG_UI_STATUS_BAR
        char where[40];
        _ui_framePill(UI_PILL_CALL);
        struct uiCallCard card = {
            .where = _ui_mdCardWhere(where, sizeof(where),
                                     _ui_tunedHz(dv.tunedHz), memory),
            .label = (c->text[0] != '\0') ? c->text : "VOICE",
            .said = (c->text[0] != '\0'),
            .labelColor = mdGroup,
            .dst = (c->dst[0] != '\0') ? c->dst : "Voice",
            .dstColor = mdCalled,
            .name = NULL,
            .src = (c->src[0] != '\0') ? c->src : NULL,
            .place = place,
        };
        _ui_mdCardState(&card, state, sizeof(state), NULL, c->active,
                        now - c->start);
#ifdef CONFIG_UI_TALL
        struct tallCall calls[TALL_CALLS];
        _ui_tallCall(&card, memory, _ui_tunedHz(dv.tunedHz), last_state.rssi,
                     c->active, calls, _ui_dvTallCalls(&dv, calls));
#else
        _ui_drawCallCard(&card);
#endif
#else
        point_t l1 = layout.line1_pos, l2 = layout.line2_pos;
        point_t l3 = layout.line3_pos, l4 = layout.line4_pos;
        _ui_mdBigLine(l1, FONT_SIZE_12PT,
                      gfx_getFontHeight(layout.line1_font) + 2, NULL, mdGroup,
                      (c->dst[0] != '\0') ? c->dst : "Voice", mdGroup);
        gfx_print(l2, layout.line2_font, TEXT_ALIGN_CENTER, color_white, "%s",
                  (c->src[0] != '\0') ? c->src : "unknown");
        gfx_print(l3, layout.line3_font, TEXT_ALIGN_CENTER, mdPlace, "%s",
                  place);
        if (c->active) {
            char d[24];
            _ui_mdDuration(d, sizeof(d), now - c->start);
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdTalk,
                      "Voice %s", d);
        } else {
            gfx_print(l4, layout.line4_font, TEXT_ALIGN_CENTER, mdMuted,
                      "Ended");
        }
        (void)state;
#endif
#ifndef CONFIG_UI_TALL
        _ui_mdMeter("SIG", slevel, 11, mdVoice, 0, "DEC", dv.locked ? 255 : 0,
                    255, dv.locked ? mdVoice : mdMuted);
#endif
        return;
    }

#ifdef CONFIG_UI_TALL
    char code[12] = "";
    if (dv.locked && dstar)
        snprintf(code, sizeof(code), "%s", dv.call.rpt1);
    else if (dv.locked)
        snprintf(code, sizeof(code), "%u", dv.call.dgid);
    struct tallCall calls[TALL_CALLS];
    const struct tallDigital screen = {
        .hz = _ui_tunedHz(dv.tunedHz),
        .locked = dv.locked,
        .codeName = dstar ? "Via" : "DG-ID",
        .code = (code[0] != '\0') ? code : NULL,
        .signal = dv.locked ? "Heard" : NULL,
        .last = { "Rate", dstar ? "4800" : "9600", color_white },
        .rssi = last_state.rssi,
        .heard = "Signal heard",
        .width = dstar ? "6.25k" : "12.5k",
    };
    (void)text;
    (void)freq;
    (void)slevel;
    _ui_tallDigitalIdle(ui_state, memory, &screen, calls,
                        _ui_dvTallCalls(&dv, calls));
#else
    /* No call: line 1 the mode and the last caller */
    point_t big, small;
    point_t l1 = layout.line1_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    l1.y += 2;
#endif
    _ui_mdLines(&big, &small);

    (void)name;
    _ui_mdHeaderStd(memory, NULL, &l1, &big, &small);
    struct mdPiece p[3];
    size_t n = 0;
    if (dv.call.src[0] != '\0' && dv.call.last != 0) {
        char age[16];
        snprintf(p[n].text, sizeof(p[n].text), "%s", dv.call.src);
        p[n++].color = mdHeard;
        _ui_mdAge(age, sizeof(age), now - dv.call.last);
        snprintf(p[n].text, sizeof(p[n].text), "%s ago", age);
        p[n++].color = mdMuted;
    } else if (dv.locked) {
        snprintf(p[n].text, sizeof(p[n].text), "Carrier");
        p[n++].color = mdMuted;
    }
    n = _ui_mdFitHeard(p, n, true);
    _ui_mdPieces(l1, FONT_SIZE_6PT, p, n);

    uint32_t hz = last_state.channel.rx_frequency;
    _ui_mdFreq(freq, sizeof(freq), hz);
    if (memory)
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, color_white,
                      last_state.channel.name, color_white);
    else
        _ui_mdBigFreq(big, hz, color_white);

    if (_ui_mdScanText(ui_state, small, memory, text, sizeof(text))) {
        _ui_mdSmallLine(small, yellow_fab413, text);
    } else {
        _ui_mdIdleSmall(small, memory, freq);
        _ui_mdDetail(ui_state, small, memory);
    }

    _ui_mdMeter("SIG", slevel, 11, _ui_mdTraffic(slevel, 7, 4), 0, "DEC",
                dv.locked ? 255 : 0, 255, dv.locked ? mdVoice : mdMuted);
#endif
}
#endif


#if defined(CONFIG_UI_TALL) && defined(CONFIG_REPLAY_COMPACT)
static const char *_ui_replayMode(uint8_t mode)
{
    switch (mode) {
        case OPMODE_FM:
            return "FM";
        case OPMODE_TETRA:
            return "TETRA";
        case OPMODE_M17:
            return "M17";
        case OPMODE_DMR:
            return "DMR";
        case OPMODE_NXDN:
            return "NXDN";
        case OPMODE_P25:
            return "P25";
        case OPMODE_DSTAR:
            return "D-STAR";
        case OPMODE_YSF:
            return "YSF";
        case OPMODE_DPMR:
            return "dPMR";
        default:
            return "";
    }
}

/** A transmission kept: who or where it was, and a line of details */
static void _ui_replayTexts(const struct replayInfo *info, char *who,
                            size_t whoLen, char *sub, size_t subLen)
{
    const struct replayTag *g = &info->tag;
    const char *mode = _ui_replayMode(g->mode);
    char from[24] = "";

    if (g->ids && g->dst != 0 && g->group) {
        char id[24];
        _ui_mdId(id, sizeof(id), g->dst);
        snprintf(who, whoLen, "TG %s", id);
    } else if (g->ids && g->dst != 0) {
        _ui_mdSrc(who, whoLen, g->dst);
    } else if (g->from[0] != '\0') {
        snprintf(who, whoLen, "%s", g->from);
    } else if (g->channel[0] != '\0') {
        snprintf(who, whoLen, "%.16s", g->channel);
    } else if (g->hz != 0) {
        _ui_mdFreq(who, whoLen, g->hz);
    } else {
        snprintf(who, whoLen, "%s", mode);
    }

    if (g->ids && g->src != 0)
        _ui_mdId(from, sizeof(from), g->src);
    const char *to = (strcmp(g->to, "ALL") == 0) ? "everyone" : g->to;
    snprintf(sub, subLen, "%s   %u s%s%s%s", mode, info->seconds,
             from[0] != '\0'    ? "   from "
             : g->to[0] != '\0' ? "   to "
                                : "",
             from[0] != '\0' ? from : to, info->whole ? "" : "   cut");
}

/** Menu > Replay: the calls kept, the last one first */
void _ui_drawReplayList(ui_state_t *ui_state)
{
    const long long now = getTick();
    struct replayStatus r;

    replay_get(&r);
#ifdef CONFIG_REPLAY_SAVED
    const uint8_t total = r.count + replay_savedCount();
#else
    const uint8_t total = r.count;
#endif
    if (ui_state->menu_selected >= total)
        ui_state->menu_selected = (total > 0) ? total - 1 : 0;
    const uint8_t on = ui_state->menu_selected;
    /* Below what was just heard, the saved ones */
    const uint8_t playing = !r.playing            ? UINT8_MAX
                          : r.index <= r.count    ? r.index - 1
                                                  : r.count + (r.index & 0x7F);

    gfx_clearScreen();
    _ui_frameMode("Replay");
#ifdef CONFIG_REPLAY_SAVED
    if (total > 0)
        _ui_frameCentre(on < r.count ? "* Save" : "Hold * Delete");
#endif
    _ui_frameKeys(total == 0      ? NULL
                  : playing == on ? "Stop"
                                  : "Play",
                  r.playing ? "Stop" : "Back");
    if (!replay_possible() && total == 0)
        tall_wrap(60, FULL_9PT, 20, mdMuted,
                  "Calls are kept in the extra memory. Turn it on in "
                  "Settings > Extra memory.");
    else if (total == 0)
        tall_wrap(60, FULL_9PT, 20, mdMuted,
                  "What you hear is kept here to play again, until you "
                  "change mode.");

    int y = TALL_BAR_H + 6;
    int end = TALL_FOOT_Y;
#ifdef CONFIG_REPLAY_SAVED
    /* Under the list: how much more can be saved, or what just happened */
    const uint16_t busy = replay_saving();
    const bool note = keyNoteText != NULL && now < keyNoteUntil;
    if (note || (total > 0 && replay_possible())) {
        char room[40];
        const char *text = room;
        const uint32_t s = replay_savedRoom();
        if (note)
            text = keyNoteText;
        else if (busy != 0)
            snprintf(room, sizeof(room), "Saving, %u s", busy - 1);
        else if (s == 0)
            text = "No room left to save";
        else if (s >= 600)
            snprintf(room, sizeof(room), "Room to save %lu min",
                     (unsigned long)(s / 60));
        else
            snprintf(room, sizeof(room), "Room to save %lu s",
                     (unsigned long)s);
        end -= 18;
        gfxFull_text(TALL_LEFT, TALL_FOOT_Y - 6, FULL_8PT, TEXT_ALIGN_LEFT,
                     (note || busy != 0) ? yellow_fab413 : mdMuted, text);
    }
#endif
    const unsigned rows = (unsigned)(end - y) / TALL_ROW_H;
    for (unsigned i = _ui_listFirst(on, rows, total);
         i < total && y + TALL_ROW_H <= end; i++, y += TALL_ROW_H) {
        const bool plays = playing == i;
        struct replayInfo info;
        char who[32], sub[72], t[16];
#ifdef CONFIG_REPLAY_SAVED
        struct replaySaved saved = { .playable = true };
        if (i >= r.count) {
            if (!replay_savedInfo((uint8_t)(i - r.count), &saved))
                break;
            info.tag = saved.tag;
            info.seconds = saved.seconds;
            info.whole = true;
        } else
#endif
        if (!replay_info((uint8_t)(i + 1), &info))
            break;
        _ui_replayTexts(&info, who, sizeof(who), sub, sizeof(sub));
        if (plays)
            snprintf(t, sizeof(t), "%u / %u s", r.played, r.length);
#ifdef CONFIG_REPLAY_SAVED
        else if (i >= r.count)
            _ui_savedDate(t, sizeof(t), saved.when);
#endif
        else
            _ui_mdAge(t, sizeof(t), now - info.start);
        tall_fit(who, FULL_10PT, 140);
        tall_fit(sub, FULL_8PT, TALL_RIGHT - TALL_LEFT - 8);
        const struct tallRow row = {
            .left = who,
#ifdef CONFIG_REPLAY_SAVED
            .leftColour = saved.playable ? color_white : mdMuted,
#else
            .leftColour = color_white,
#endif
            .right = t, .rightColour = plays ? mdTalk : mdMuted,
            .sub = sub, .subColour = mdMuted,
        };
        tall_row(y, i == on, &row);
    }
    _ui_frameDraw(ui_state);
}
#endif
