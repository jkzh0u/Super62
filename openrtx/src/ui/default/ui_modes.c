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
#include "ui/utils.h"
#include "ui/ui_strings.h"

#if defined(CONFIG_UI_FM_SCREEN) || defined(CONFIG_DMR_RX)

#include "core/utils.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
#include "interfaces/audio.h"
#include "core/bcast.h"
#include "core/dtmf.h"
#include "core/replay.h"
#ifdef CONFIG_FAST_COPY
#include "core/fast_copy.h"
#endif
#ifdef CONFIG_SPECTRUM
#include "core/spectrum.h"
#endif
#ifdef CONFIG_DMR_RX
#include "protocols/DMR/DmrStatus.h"
#ifdef CONFIG_CHLIST
#include "core/chlist.h"
#endif
#ifdef CONFIG_DMR_TX
#include "protocols/DMR/DmrTx.h"
#endif
#ifdef CONFIG_NXDN_TX
#include "protocols/NXDN/NxdnTx.h"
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
    for (size_t i = 0; i < n; i++) {
        if (i > 0)
            pos.x += gap;
        gfx_print(pos, font, TEXT_ALIGN_LEFT, p[i].color, "%s", p[i].text);
        pos.x += _ui_mdTextWidth(font, p[i].text);
    }
}

#if defined(CONFIG_DMR_RX) || defined(CONFIG_NXDN_RX)
/**
 * The DMR and NXDN "last heard" line, too wide for the screen (a long
 * name): "ago" goes first, then the mode, then the colour code or RAN; the
 * caller stays.
 *
 * @return the pieces left.
 */
static size_t _ui_mdFitHeard(struct mdPiece *p, size_t n)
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
        } else if (step == 1 && n > 1) {
            memmove(&p[0], &p[1], (n - 1) * sizeof(p[0]));
            n--;
        } else if (step == 2 && n > 1
                   && (strncmp(p[n - 1].text, "CC", 2) == 0
                       || strncmp(p[n - 1].text, "RAN", 3) == 0)) {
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
    gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color, "%s", buf);
}

/**
 * One labelled bar of the meter: the label on the left, then a track
 * filled to value / max.
 */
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
}

/** A frequency as text, MHz with 5 decimals */
static void _ui_mdFreq(char *buf, size_t len, uint32_t hz)
{
    snprintf(buf, len, "%lu.%05lu", (unsigned long)(hz / 1000000),
             (unsigned long)(hz % 1000000 / 10));
}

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
    gfx_print(pos, FONT_SIZE_16PT, TEXT_ALIGN_LEFT, color, "%s", big);
    pos.x += wb + 2;
    gfx_print(pos, FONT_SIZE_10PT, TEXT_ALIGN_LEFT, color, "%s", small);
}

/**
 * The line below the big one, centred. When it ends with a frequency (MHz
 * with 5 decimals, "Ch 3  146.52000"), its last 2 digits are smaller, as on
 * the big line in VFO mode.
 */
static void _ui_mdSmallLine(point_t pos, color_t color, const char *text)
{
    const fontSize_t font = layout.line4_font;
    const fontSize_t tail = FONT_SIZE_6PT;
    size_t n = strlen(text);
    bool freq = (n >= 9) && (text[n - 6] == '.');
    for (size_t i = n - 5; freq && i < n; i++)
        freq = (text[i] >= '0') && (text[i] <= '9');
    if (!freq) {
        gfx_print(pos, font, TEXT_ALIGN_CENTER, color, "%s", text);
        return;
    }

    char head[64];
    snprintf(head, sizeof(head), "%.*s", (int)(n - 2), text);
    uint16_t wh = _ui_mdTextWidth(font, head);
    uint16_t wt = _ui_mdTextWidth(tail, text + n - 2);
    int x = ((int)CONFIG_SCREEN_WIDTH - wh - wt - 1) / 2;
    pos.x = (uint16_t)(x < 0 ? 0 : x);
    gfx_print(pos, font, TEXT_ALIGN_LEFT, color, "%s", head);
    pos.x += wh + 1;
    gfx_print(pos, tail, TEXT_ALIGN_LEFT, color, "%s", text + n - 2);
}

/**
 * While scanning: "Scan up  Ch 3" (memory mode) for the line below the big
 * one, in yellow.
 *
 * @return false when not scanning.
 */
static bool _ui_mdScanText(const ui_state_t *ui_state, bool memory, char *text,
                           size_t len)
{
#ifdef CONFIG_SCAN
    if (!ui_state->scan_on)
        return false;
    const char *what = ui_state->scan_stopped   ? "Paused" :
                       (ui_state->scan_dir > 0) ? "Scan up" :
                                                  "Scan down";
    if (memory)
        snprintf(text, len, "%s  Ch %u", what, last_state.channel_number);
    else
        snprintf(text, len, "%s", what);
    return true;
#else
    (void)ui_state;
    (void)memory;
    (void)text;
    (void)len;
    return false;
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

#ifdef CONFIG_UI_FM_SCREEN

/** Tone index as text, e.g. 67.0 */
static void _ui_mdTone(char *buf, size_t len, uint8_t index)
{
    uint16_t tone = ctcss_tone[(index < CTCSS_FREQ_NUM) ? index : 0];
    snprintf(buf, len, "%u.%u", tone / 10, tone % 10);
}

/**
 * The FM settings in effect, small, on line 1: channel width, tones,
 * repeater shift and power.
 */
static void _ui_drawFmInfo(void)
{
    const channel_t *ch = &last_state.channel;
    struct mdPiece p[4];
    size_t n = 0;
    char t[10], r[10];

    snprintf(p[n].text, sizeof(p[n].text), "%s",
             (ch->bandwidth == BW_12_5) ? "12.5k" : "25k");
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
        p[n++].color = mdGroup;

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
    if (ch->rx_only)
        snprintf(p[n].text, sizeof(p[n].text), "RX only");
    else if (mw % 1000 == 0)
        snprintf(p[n].text, sizeof(p[n].text), "%luW",
                 (unsigned long)(mw / 1000));
    else
        snprintf(p[n].text, sizeof(p[n].text), "%lu.%luW",
                 (unsigned long)(mw / 1000), (unsigned long)(mw % 1000 / 100));
    p[n++].color = mdMuted;

    point_t pos = layout.line1_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    pos.y += 2;
#endif
    _ui_mdPieces(pos, FONT_SIZE_6PT, p, n);
}

/**
 * FM main screen: the settings in effect, then the channel name (memory
 * mode) or the frequency (VFO) large, green while receiving and red while
 * transmitting, and below it the frequency or channel; the meter shows the
 * signal against the squelch level, and the microphone when transmitting.
 */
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

    _ui_mdLines(&big, &small);
    _ui_drawFmInfo();
    /* VOX on: top left, where line 1 has no room for it */
    point_t flag = { layout.horizontal_pad, layout.top_pos.y };
    (void)flag;
#ifdef CONFIG_VOX
    if (last_state.settings.voxLevel != 0) {
        gfx_print(flag, layout.top_font, TEXT_ALIGN_LEFT, yellow_fab413,
                  "VOX ");
        flag.x += _ui_mdTextWidth(layout.top_font, "VOX ");
    }
#endif

    _ui_mdFreq(freq, sizeof(freq), tx ? ch->tx_frequency : ch->rx_frequency);
    if (memory) {
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, color, ch->name, color);
        snprintf(text, sizeof(text), "Ch %u  %s", last_state.channel_number,
                 freq);
    } else {
        _ui_mdBigFreq(big, tx ? ch->tx_frequency : ch->rx_frequency, color);
        if (ch->tx_frequency != ch->rx_frequency) {
            char other[16];
            _ui_mdFreq(other, sizeof(other),
                       tx ? ch->rx_frequency : ch->tx_frequency);
            snprintf(text, sizeof(text), "%s %s", tx ? "RX" : "TX", other);
        } else {
            uint32_t step = freq_steps[last_state.step_index];
            if (step % 1000 == 0)
                snprintf(text, sizeof(text), "VFO  step %luk",
                         (unsigned long)(step / 1000));
            else
                snprintf(text, sizeof(text), "VFO  step %lu.%02luk",
                         (unsigned long)(step / 1000),
                         (unsigned long)(step % 1000 / 10));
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
        const char *what = ui_state->scan_stopped   ? "Paused" :
                           (ui_state->scan_dir > 0) ? "Scan up" :
                                                      "Scan down";
        if (memory)
            snprintf(text, sizeof(text), "%s  Ch %u", what,
                     last_state.channel_number);
        else
            snprintf(text, sizeof(text), "%s", what);
        smallColor = yellow_fab413;
    }
#endif
    _ui_mdSmallLine(small, smallColor, text);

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

    _ui_mdLines(&big, &small);

    /* Line 1: the mode, CAN, destination, power */
    struct mdPiece p[4];
    size_t n = 0;
    snprintf(p[n].text, sizeof(p[n].text), "M17");
    p[n++].color = color_white;
    snprintf(p[n].text, sizeof(p[n].text), "CAN %u",
             last_state.settings.m17_can);
    p[n++].color = mdMuted;
    snprintf(p[n].text, sizeof(p[n].text), "to %s", dst);
    p[n++].color = mdGroup;
    uint32_t mw = ch->power;
    if (ch->rx_only)
        snprintf(p[n].text, sizeof(p[n].text), "RX only");
    else if (mw % 1000 == 0)
        snprintf(p[n].text, sizeof(p[n].text), "%luW",
                 (unsigned long)(mw / 1000));
    else
        snprintf(p[n].text, sizeof(p[n].text), "%lu.%luW",
                 (unsigned long)(mw / 1000), (unsigned long)(mw % 1000 / 100));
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
            smallColor = mdGroup;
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
            if (step % 1000 == 0)
                snprintf(text, sizeof(text), "VFO  step %luk",
                         (unsigned long)(step / 1000));
            else
                snprintf(text, sizeof(text), "VFO  step %lu.%02luk",
                         (unsigned long)(step / 1000),
                         (unsigned long)(step % 1000 / 10));
        }
        if (tx) {
            snprintf(text, sizeof(text), "TX to %s", dst);
            smallColor = mdTx;
        }
    }
    if (!tx && !call && _ui_mdScanText(ui_state, memory, text, sizeof(text)))
        smallColor = yellow_fab413;
    char fitted[64];
    snprintf(fitted, sizeof(fitted), "%s", text);
    _ui_mdFit(fitted, layout.line4_font,
              CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad);
    _ui_mdSmallLine(small, smallColor, fitted);

    unsigned slevel = rssiToSlevel(last_state.rssi);
    _ui_mdMeter("SIG", slevel, 11, call ? mdVoice : _ui_mdTraffic(slevel, 7, 4),
                0, "MIC", tx ? _ui_micBar() : 0, 255, tx ? mdTx : mdMuted);
}
#endif

#ifdef CONFIG_FAST_COPY
/**
 * Fast copy: what it is doing, and what it found. A screen of its own, from
 * a long * in FM.
 */
void _ui_drawFastCopy(ui_state_t *ui_state)
{
    (void)ui_state;
    struct fastCopyResult r;
    point_t big, small;
    char text[24], freq[16];

    fastCopy_get(&r);
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              "Fast copy");
    _ui_mdLines(&big, &small);
    point_t l1 = layout.line1_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    l1.y += 2;
#endif

    if (r.state == FAST_COPY_FREQ || r.state == FAST_COPY_OFF) {
        gfx_print(l1, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, mdMuted,
                  "key the other radio nearby");
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, mdMuted, "listening",
                      mdMuted);
        if (r.timedOut)
            gfx_print(small, layout.line4_font, TEXT_ALIGN_CENTER, mdTx,
                      "nothing heard yet");
        else
            gfx_print(small, layout.line4_font, TEXT_ALIGN_CENTER, mdMuted,
                      "red to stop");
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

    if (!r.toneFound)
        snprintf(text, sizeof(text), "no tone");
    else if (r.tone & RTX_TONE_DCS)
        snprintf(text, sizeof(text), "DCS D%03o%c", r.tone & 0x1ff,
                 (r.tone & RTX_TONE_DCS_INV) ? 'I' : 'N');
    else
        snprintf(text, sizeof(text), "CTCSS %u.%u", r.tone / 10, r.tone % 10);
    gfx_print(l1, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              r.toneFound ? mdGroup : mdMuted, "%s", text);
    _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, mdVoice, freq, mdVoice);
    gfx_print(small, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, mdMuted,
              "green copies, red cancels");
}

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
 * Scale of the graph and the waterfall, tracked across sweeps so it holds
 * still: the noise floor (a low percentile of each sweep) drops fast and
 * rises slowly, the top jumps up to a new peak and sinks slowly. Levels
 * within SPEC_GATE of the floor are noise: the background in the waterfall.
 */
#define SPEC_SPAN 30 /* Least dB from the floor to the top */
#define SPEC_GATE 6  /* dB above the floor still drawn as background */
#define SPEC_LONE 6  /* dB above the gate a lone waterfall pixel needs */
#define SPEC_BASE 2  /* dB under the floor at the bottom of the graph */
#define SPEC_RISE 16 /* Floor rise and top fall: 1/n of the way a sweep */
#define SPEC_DROP 2  /* Floor drop: 1/n of the way a sweep */

static int32_t specFloor = -125 * 16;             /* dBm * 16 */
static int32_t specTop = (-125 + SPEC_SPAN) * 16; /* dBm * 16 */
static int16_t specBar[SPECTRUM_BINS];            /* Graph levels, dBm * 4 */

/** Follow a new sweep: the scale, and the graph (reset: a new view) */
static void _ui_specTrack(const int16_t *v, bool reset)
{
    int16_t sorted[SPECTRUM_BINS];
    int n = 0;

    for (int i = 0; i < SPECTRUM_BINS; i++) {
        if (v[i] == SPECTRUM_NONE)
            continue;
        int j = n++;
        for (; j > 0 && sorted[j - 1] > v[i]; j--)
            sorted[j] = sorted[j - 1];
        sorted[j] = v[i];
    }
    if (n == 0)
        return;

    int32_t f = sorted[n / 3] * 16;
    if (reset)
        specFloor = f;
    else
        specFloor += (f - specFloor)
                   / ((f < specFloor) ? SPEC_DROP : SPEC_RISE);

    int32_t t = sorted[n - 1] * 16;
    if (t < specFloor + SPEC_SPAN * 16)
        t = specFloor + SPEC_SPAN * 16;
    if (reset || t > specTop)
        specTop = t;
    else
        specTop += (t - specTop) / SPEC_RISE;

    /* The graph: up at once to a signal, otherwise halfway a sweep, which
     * also averages the noise into an even low field */
    int16_t gate = (int16_t)(specFloor / 16 + SPEC_GATE);
    for (int i = 0; i < SPECTRUM_BINS; i++) {
        int16_t x = (int16_t)(((v[i] == SPECTRUM_NONE) ? -160 : v[i]) * 4);
        if (reset || (v[i] > gate && x > specBar[i]))
            specBar[i] = x;
        else
            specBar[i] += (x - specBar[i]) / 2;
    }
}

/* Waterfall colours: the background (noise), then from the gate to the top
 * dark blue, blue, cyan, green, yellow, orange, red; white above the top */
static const color_t wfColours[16] = {
    { 0, 0, 0, 255 },       { 0, 0, 110, 255 },   { 0, 0, 170, 255 },
    { 0, 40, 230, 255 },    { 0, 110, 255, 255 }, { 0, 180, 255, 255 },
    { 0, 240, 240, 255 },   { 0, 255, 150, 255 }, { 0, 255, 60, 255 },
    { 170, 255, 0, 255 },   { 255, 220, 0, 255 }, { 255, 150, 0, 255 },
    { 255, 70, 0, 255 },    { 255, 0, 0, 255 },   { 255, 128, 128, 255 },
    { 255, 255, 255, 255 },
};

/**
 * Colours of a waterfall row. A level over the gate with nothing over it
 * beside it in frequency, nor in time on both sides (newer, older: the
 * sweeps either side, or NULL; each row holds the max of two sweeps, so a
 * lone spike is in two rows), is a noise spike unless SPEC_LONE stronger:
 * background.
 */
static void _ui_wfRow(const int16_t *newer, const int16_t *row,
                      const int16_t *older, uint8_t *out)
{
    int16_t gate = (int16_t)(specFloor / 16 + SPEC_GATE);
    int16_t span = (int16_t)(specTop / 16 - gate);

    for (int i = 0; i < SPECTRUM_BINS; i++) {
        int16_t v = row[i];
        out[i] = 0;
        if (v <= gate)
            continue;
        if (v < gate + SPEC_LONE && !(i > 0 && row[i - 1] > gate)
            && !(i < SPECTRUM_BINS - 1 && row[i + 1] > gate)
            && !((newer || older) && (!newer || newer[i] > gate)
                 && (!older || older[i] > gate)))
            continue;
        int k = 1 + (v - gate) * 13 / span;
        out[i] = (k > 15) ? 15 : (uint8_t)k;
    }
}

/**
 * Spectrum view: the cursor's frequency and signal above, a bar for each
 * point, the waterfall of the last sweeps (newest at the top), the edges
 * below, and a line at the cursor. From side key + 0 in FM.
 */
void _ui_drawSpectrum(ui_state_t *ui_state)
{
    static struct spectrumSweep s;
    uint32_t step = _ui_spectrumStep(ui_state->spec_zoom);
    uint32_t half = step * (SPECTRUM_BINS / 2);
    char freq[16], text[12];

    spectrum_get(&s);
    gfx_clearScreen();

    /* The cursor, and what the radio hears there */
    _ui_mdFreq(freq, sizeof(freq), ui_state->spec_cursor);
    point_t pos = { 1, 8 };
    gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color_white, "%s", freq);
    pos.x = 0;
    gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, mdMuted, "%d dBm",
              (int)last_state.rssi);
    /* The sweep waits: something heard at the cursor */
    if (spectrum_listening())
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, mdVoice, "RX");

    /* The graph, two pixels a point */
    const uint16_t top = 10, bottom = 50, wfTop = 56;
    const uint16_t barW = CONFIG_SCREEN_WIDTH / SPECTRUM_BINS;
    const uint16_t left = (CONFIG_SCREEN_WIDTH - barW * SPECTRUM_BINS) / 2;
    rssi_t sql = -127 + (last_state.settings.sqlLevel * 66) / 15;
    bool current = (s.count > 0) && (s.center == ui_state->spec_center)
                && (s.step == step);

    /* Follow each new sweep of this view once (the screen redraws more
     * often than it sweeps); a new view, or the view opened again (the
     * count starts over), starts the scale and graph over; the last bars
     * stay, moved to their frequencies, until a sweep of the new view
     * replaces them; none after a zoom */
    static uint32_t seen, seenCenter, seenStep;
    static bool have; /* Bars of a sweep since the view opened */
    if (s.count == 0)
        have = false;
    if (current && s.count != seen) {
        _ui_specTrack(s.rssi, s.center != seenCenter || s.step != seenStep
                                  || s.count < seen || s.count == 1);
        seen = s.count;
        seenCenter = s.center;
        seenStep = s.step;
        have = true;
    }
    int32_t moved = (int32_t)(seenCenter - ui_state->spec_center);
    bool bars = have && (seenStep == step) && (moved % (int32_t)step == 0);
    int32_t shift = moved / (int32_t)step; /* Bins, old to new */
    if (!bars) {
        point_t wait = { 0, (uint16_t)((top + bottom) / 2 + 3) };
        gfx_print(wait, FONT_SIZE_5PT, TEXT_ALIGN_CENTER, mdMuted,
                  "Scanning...");
    }

    /* The graph, from a little under the noise floor to the top */
    int32_t lo4 = (specFloor / 16 - SPEC_BASE) * 4;
    int32_t span4 = specTop / 4 - lo4;
    for (int i = 0; bars && i < SPECTRUM_BINS; i++) {
        int32_t x = i + shift;
        if (x < 0 || x >= SPECTRUM_BINS)
            continue;
        int32_t d = specBar[i] - lo4;
        if (d <= 0)
            continue;
        if (d > span4)
            d = span4;
        uint16_t h = (uint16_t)(d * (bottom - top) / span4);
        if (h == 0)
            continue;
        color_t c = (specBar[i] / 4 > sql) ? mdVoice : mdGroup;
        point_t bar = { (uint16_t)(left + barW * x), (uint16_t)(bottom - h) };
        gfx_drawRect(bar, barW, h, c, true);
    }

    /* The axis, a tick at each quarter */
    point_t base = { left, bottom };
    gfx_drawRect(base, (uint16_t)(barW * SPECTRUM_BINS), 1, mdMuted, true);
    for (int i = 0; i <= SPECTRUM_BINS; i += SPECTRUM_BINS / 4) {
        uint16_t x = left + barW * ((i < SPECTRUM_BINS) ? i : i - 1);
        point_t t = { x, (uint16_t)(bottom + 1) };
        gfx_drawRect(t, 1, (i == SPECTRUM_BINS / 2) ? 4 : 2, mdMuted, true);
    }

    /* The waterfall, a pixel a sweep, on the graph's scale; each row with
     * the sweeps either side of it to tell noise spikes from signals, and a
     * rectangle for each run of a colour (black is the background) to keep
     * the display list short */
    static int16_t rows[3][SPECTRUM_BINS];
    int16_t *newer = NULL, *row = rows[0], *older = rows[1];
    uint8_t colour[SPECTRUM_BINS];
    bool more = spectrum_waterfallRow(0, row);
    for (unsigned age = 0; more && age < SPECTRUM_WF_ROWS; age++) {
        more = spectrum_waterfallRow(age + 1, older);
        _ui_wfRow(newer, row, more ? older : NULL, colour);
        int run = 0;
        uint8_t runC = colour[0];
        for (int i = 1; i <= SPECTRUM_BINS; i++) {
            uint8_t c = (i < SPECTRUM_BINS) ? colour[i] : 0xff;
            if (c == runC)
                continue;
            if (runC != 0) {
                point_t r = { (uint16_t)(left + barW * run),
                              (uint16_t)(wfTop + age) };
                gfx_drawRect(r, (uint16_t)(barW * (i - run)), 1,
                             wfColours[runC], true);
            }
            run = i;
            runC = c;
        }
        int16_t *spare = newer ? newer : rows[2];
        newer = row;
        row = older;
        older = spare;
    }

    /* The cursor, through the graph and the waterfall */
    uint32_t cur =
        (ui_state->spec_cursor - (ui_state->spec_center - half) + step / 2)
        / step;
    if (cur >= SPECTRUM_BINS)
        cur = SPECTRUM_BINS - 1;
    point_t ca = { (uint16_t)(left + barW * cur), top };
    point_t cb = { ca.x, (uint16_t)(wfTop + SPECTRUM_WF_ROWS - 1) };
    gfx_drawLine(ca, cb, yellow_fab413);

    /* The first and last points, and the distance between the points */
    uint32_t fLo = spectrum_binHz(ui_state->spec_center, step, 0);
    uint32_t fHi = spectrum_binHz(ui_state->spec_center, step,
                                  SPECTRUM_BINS - 1);
    pos.y = 126;
    pos.x = 1;
    gfx_print(pos, FONT_SIZE_5PT, TEXT_ALIGN_LEFT, mdMuted, "%lu.%03lu",
              (unsigned long)(fLo / 1000000),
              (unsigned long)(fLo % 1000000 / 1000));
    pos.x = 0;
    gfx_print(pos, FONT_SIZE_5PT, TEXT_ALIGN_RIGHT, mdMuted, "%lu.%03lu",
              (unsigned long)(fHi / 1000000),
              (unsigned long)(fHi % 1000000 / 1000));
    _ui_specHz(text, sizeof(text), step);
    gfx_print(pos, FONT_SIZE_5PT, TEXT_ALIGN_CENTER, mdMuted, "%s", text);
}

extern void _ui_drawMenuListValue(
    ui_state_t *ui_state, uint8_t selected,
    int (*getCurrentEntry)(char *buf, uint8_t max_len, uint8_t index),
    int (*getCurrentValue)(char *buf, uint8_t max_len, uint8_t index));

/* Menu > Band scope: what the spectrum view shows, then Start */
static const char *specItems[] = { "Center", "Bandwidth", "Step", "Start" };
static const ui_state_t *specUi; /* Set by _ui_drawSpectrumMenu() */

static int _ui_specItem(char *buf, uint8_t len, uint8_t index)
{
    if (index >= 4)
        return -1;
    snprintf(buf, len, "%s", specItems[index]);
    return 0;
}

static int _ui_specValue(char *buf, uint8_t len, uint8_t index)
{
    const ui_state_t *ui = specUi;
    uint32_t place = 100000000; /* First digit typed: 100 MHz */
    uint8_t n = 0;

    switch (index) {
        case 0:
            if (!ui->edit_mode || ui->menu_selected != 0) {
                _ui_mdFreq(buf, len, ui->spec_center);
                return 0;
            }
            /* Being typed: the digits so far, _ for the rest */
            for (uint8_t i = 1; i <= FREQ_DIGITS; i++, place /= 10) {
                if (i == 4)
                    buf[n++] = '.';
                buf[n++] = (i <= ui->input_position) ?
                               (char)('0' + ui->new_rx_frequency / place % 10) :
                               '_';
            }
            buf[n] = '\0';
            return 0;
        case 1:
            _ui_specHz(buf, len,
                       _ui_spectrumStep(ui->spec_zoom) * SPECTRUM_BINS);
            return 0;
        case 2:
            _ui_specHz(buf, len, freq_steps[ui->spec_step_index]);
            return 0;
        case 3:
            snprintf(buf, len, "%s",
                     (last_state.channel.mode == OPMODE_FM) ? "" : "FM only");
            return 0;
    }
    return -1;
}

void _ui_drawSpectrumMenu(ui_state_t *ui_state)
{
    specUi = ui_state;
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              "Band scope");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_specItem,
                          _ui_specValue);
}
#endif

#ifdef CONFIG_BCAST_FM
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
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              "FM radio");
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
        return;
    }

    uint32_t hz = (st.state != BCAST_OFF) ?
                      st.hz :
                      (uint32_t)last_state.settings.bcastFreq * 100000u;
    uint16_t unit = (uint16_t)(hz / 100000u);

    /* The saved station this is, top left */
    for (int i = 0; i < BCAST_PRESETS; i++) {
        if (last_state.settings.bcastPreset[i] == unit) {
            point_t p = { layout.horizontal_pad, layout.top_pos.y };
            gfx_print(p, layout.top_font, TEXT_ALIGN_LEFT, yellow_fab413, "%d",
                      i + 1);
            break;
        }
    }

    snprintf(text, sizeof(text), "%u.%u MHz", unit / 10, unit % 10);
    color_t c = (st.state == BCAST_SEEKING || st.channelBusy) ? mdMuted :
                                                                color_white;
    _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, c, text, c);

    /* Line 1: typing, a message, or the state */
    long long now = getTick();
    if (ui_state->bcast_digits[0] != '\0') {
        gfx_print(l1, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, yellow_fab413,
                  "Go to %s_", ui_state->bcast_digits);
    } else if (ui_state->bcast_note != NULL
               && now - ui_state->bcast_note_tick < 1500) {
        gfx_print(l1, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, yellow_fab413, "%s",
                  ui_state->bcast_note);
    } else if (st.state == BCAST_SEEKING) {
        gfx_print(l1, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, yellow_fab413,
                  "seeking...");
    }

    /* Below: the channel, when it is heard instead */
    if (st.channelBusy) {
        bool tx = rtx_getCurrentStatus().opStatus == TX;
        gfx_print(small, layout.line4_font, TEXT_ALIGN_CENTER,
                  tx ? mdTx : mdVoice, "%s %s", tx ? "TX" : "RX",
                  last_state.channel.name);
    } else {
        gfx_print(small, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, mdMuted,
                  "hold ^v: seek   hold 1-9: save");
    }

    unsigned rssi = st.rssi;
    _ui_mdMeter("SIG", rssi, 80, _ui_mdTraffic(rssi, 40, 20), 0, "SNR", st.snr,
                15, mdGroup);
}
#endif

#ifdef CONFIG_REPLAY
/**
 * Instant replay playing: an amber banner over the top bar, with which
 * transmission (1 the last) of how many, and how far into it.
 */
/* P2 with nothing kept: say so on the banner until then (ms) */
long long replayNothingUntil;

void _ui_drawReplay(void)
{
    struct replayStatus r;

    replay_get(&r);
    if (!r.playing && getTick() < replayNothingUntil) {
        uint16_t h = layout.top_h;
        point_t origin = { 0, 0 };
        gfx_drawRect(origin, CONFIG_SCREEN_WIDTH, h, mdMuted, true);
        point_t pos = { 0, (uint16_t)(layout.top_pos.y) };
        gfx_print(pos, layout.top_font, TEXT_ALIGN_CENTER, color_black,
                  "Nothing to replay yet");
        return;
    }
    if (!r.playing)
        return;

    uint16_t h = layout.top_h;
    point_t origin = { 0, 0 };
    gfx_drawRect(origin, CONFIG_SCREEN_WIDTH, h, yellow_fab413, true);
    point_t pos = { 0, (uint16_t)(layout.top_pos.y) };
    gfx_print(pos, layout.top_font, TEXT_ALIGN_CENTER, color_black,
              "Replay %u/%u  %us/%us", r.index, r.count, r.played, r.length);
}
#endif

#endif /* CONFIG_UI_FM_SCREEN */

#ifdef CONFIG_DMR_RX

/** Length of a time as m:ss, or "now" */
static void _ui_mdDuration(char *buf, size_t len, long long ms)
{
    long long s = ms / 1000;
    snprintf(buf, len, "%lld:%02lld", s / 60, s % 60);
}

/** How long ago, short: 12s, 4m, 2h */
static void _ui_mdAge(char *buf, size_t len, long long ms)
{
    long long s = ms / 1000;
    if (s < 60)
        snprintf(buf, len, "%llds", s);
    else if (s < 3600)
        snprintf(buf, len, "%lldm", s / 60);
    else
        snprintf(buf, len, "%lldh", s / 3600);
}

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

/** The DMR filters, in the top bar, yellow while they hide calls */
static void _ui_drawDmrTop(void)
{
    char text[24] = "";
    uint8_t slots = last_state.settings.dmrSlotFilter;
    uint8_t cc = last_state.settings.dmrColourCode;

    if (slots == 0 && cc == 0)
        return;
    if (slots != 0)
        snprintf(text, sizeof(text), "TS%u", slots);
    if (cc != 0) {
        size_t n = strlen(text);
        snprintf(text + n, sizeof(text) - n, "%sCC%u", (n > 0) ? " " : "",
                 cc - 1);
    }
    _ui_mdTopText("", text, yellow_fab413);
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
    uint8_t key[5], keyId;
    encrypted = memory && chlist_dmrKey(last_state.channel_index, key, &keyId);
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
    _ui_drawDmrTop();

    const struct dmrStatusCall *sc = dmr_shownCall(&ds, now);
    if (sc != NULL) {
        const struct dmrCall *c = &sc->call;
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
            _ui_mdId(text, sizeof(text), c->src);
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
    snprintf(p[n].text, sizeof(p[n].text), "DMR");
    p[n++].color = mdMuted;
    if (ds.nRecent > 0) {
        /* Who was heard last: the caller, by name if a contact */
        char age[16];
        if (ds.recent[0].call.ids)
            _ui_mdId(p[n].text, sizeof(p[n].text), ds.recent[0].call.src);
        else
            _ui_mdCallDst(p[n].text, sizeof(p[n].text), &ds.recent[0].call);
        p[n++].color = mdGroup;
        _ui_mdAge(age, sizeof(age), now - ds.recent[0].last);
        snprintf(p[n].text, sizeof(p[n].text), "%s ago", age);
        p[n++].color = mdMuted;
    } else if (ds.locked) {
        snprintf(p[n].text, sizeof(p[n].text), "%s",
                 (ds.sync == DMR_SYNC_BS) ? "Repeater idle" : "Simplex");
        p[n++].color = mdMuted;
    }
    if (ds.locked && ds.ccKnown) {
        snprintf(p[n].text, sizeof(p[n].text), "CC %u", ds.colourCode);
        p[n++].color = mdPlace;
    }
    n = _ui_mdFitHeard(p, n);
    _ui_mdPieces(l1, FONT_SIZE_6PT, p, n);

    uint32_t hz = (ds.tunedHz != 0) ? ds.tunedHz :
                                      last_state.channel.rx_frequency;
    _ui_mdFreq(freq, sizeof(freq), hz);

    /*
     * As the FM screen: in memory mode the channel's name large and its
     * number and frequency below, with a lock when it has a privacy key; in
     * VFO mode the frequency large
     */
    if (memory)
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, color_white,
                      last_state.channel.name, color_white);
    else
        _ui_mdBigFreq(big, hz, color_white);

    if (_ui_mdScanText(ui_state, memory, text, sizeof(text))) {
        _ui_mdSmallLine(small, yellow_fab413, text);
    } else if (memory) {
        snprintf(text, sizeof(text), "Ch %u  %s", last_state.channel_number,
                 freq);
        _ui_mdSmallLine(small, mdMuted, text);
#ifdef CONFIG_CHLIST
        uint8_t key[5], keyId;
        if (chlist_dmrKey(last_state.channel_index, key, &keyId))
            gfx_drawSymbol(small, layout.line4_symbol_size, TEXT_ALIGN_LEFT,
                           mdWarn, SYMBOL_LOCK);
#endif
    } else if (!ds.locked) {
        gfx_print(small, layout.line4_font, TEXT_ALIGN_CENTER, mdMuted,
                  "listening");
    } else if (ds.sync == DMR_SYNC_BS) {
        /* Each timeslot: amber with a call, grey idle */
        n = 0;
        for (uint8_t t = 1; t <= 2; t++) {
            snprintf(p[n].text, sizeof(p[n].text), "TS%u %s", t,
                     ds.slot[t].active ? "call" : "idle");
            p[n++].color = ds.slot[t].active ? mdTalk : mdMuted;
        }
        _ui_mdPieces(small, layout.line4_font, p, n);
    }

    _ui_drawDmrMeter(&ds);
}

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

    /* No call: line 1 the mode, the last call heard and the RAN */
    point_t big, small;
    point_t l1 = layout.line1_pos;
#if CONFIG_SCREEN_HEIGHT > 127
    l1.y += 2;
#endif
    _ui_mdLines(&big, &small);

    struct mdPiece p[4];
    size_t n = 0;
    snprintf(p[n].text, sizeof(p[n].text), ns.control ? "NXDN CC" : "NXDN");
    p[n++].color = mdMuted;
    if (ns.nRecent > 0) {
        char age[16];
        if (ns.recent[0].call.ids)
            _ui_nxdnUnit(p[n].text, sizeof(p[n].text), ns.recent[0].call.src);
        else
            snprintf(p[n].text, sizeof(p[n].text), "Voice");
        p[n++].color = mdGroup;
        _ui_mdAge(age, sizeof(age), now - ns.recent[0].last);
        snprintf(p[n].text, sizeof(p[n].text), "%s ago", age);
        p[n++].color = mdMuted;
    } else if (ns.locked) {
        snprintf(p[n].text, sizeof(p[n].text), "Carrier");
        p[n++].color = mdMuted;
    }
    if (ns.locked && ns.ranKnown) {
        snprintf(p[n].text, sizeof(p[n].text), "RAN %u", ns.ran);
        p[n++].color = mdPlace;
    }
    n = _ui_mdFitHeard(p, n);
    _ui_mdPieces(l1, FONT_SIZE_6PT, p, n);

    uint32_t hz = (ns.tunedHz != 0) ? ns.tunedHz :
                                      last_state.channel.rx_frequency;
    _ui_mdFreq(freq, sizeof(freq), hz);

    if (memory)
        _ui_mdBigLine(big, FONT_SIZE_16PT, 0, NULL, color_white,
                      last_state.channel.name, color_white);
    else
        _ui_mdBigFreq(big, hz, color_white);

    if (_ui_mdScanText(ui_state, memory, text, sizeof(text))) {
        _ui_mdSmallLine(small, yellow_fab413, text);
    } else if (memory) {
        snprintf(text, sizeof(text), "Ch %u  %s", last_state.channel_number,
                 freq);
        _ui_mdSmallLine(small, mdMuted, text);
    } else if (!ns.locked) {
        gfx_print(small, layout.line4_font, TEXT_ALIGN_CENTER, mdMuted,
                  "listening");
    }

    _ui_drawNxdnMeter(&ns);
}
#endif /* CONFIG_NXDN_RX */

/**
 * Recent DMR calls, newest first: who was called, the talking radio, the
 * timeslot and how long ago. Up and Down scroll.
 */
void _ui_drawDmrRecent(ui_state_t *ui_state)
{
    struct dmrStatus ds;
    long long now = getTick();

    dmr_getStatus(&ds);
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              "DMR calls");

    if (ds.nRecent == 0) {
        gfx_print(layout.line3_pos, layout.line3_font, TEXT_ALIGN_CENTER,
                  mdMuted, "None yet");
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
        if (pos.y + hs + 2 > CONFIG_SCREEN_HEIGHT)
            break;
        const struct dmrStatusCall *r = &ds.recent[i];
        char dst[24], age[16], line[40];

        _ui_mdCallDst(dst, sizeof(dst), &r->call);
        _ui_mdAge(age, sizeof(age), now - r->last);
        gfx_print(pos, FONT_SIZE_8PT, TEXT_ALIGN_LEFT,
                  r->call.encrypted ? mdWarn : mdGroup, "%s", dst);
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
