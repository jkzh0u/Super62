/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "core/cps.h"
#include "core/tone_scan.h"
#include "core/utils.h"

/* No CTCSS tone is outside this, tenths of Hz: noise */
#define TONE_MIN 550
#define TONE_MAX 2800

static uint16_t apart(uint16_t a, uint16_t b)
{
    return (a > b) ? a - b : b - a;
}

int toneScan_ctcssIndex(uint16_t tone)
{
    int best = 0;
    for (int i = 1; i < CTCSS_FREQ_NUM; i++) {
        if (apart(ctcss_tone[i], tone) < apart(ctcss_tone[best], tone))
            best = i;
    }
    uint32_t off = apart(ctcss_tone[best], tone);
    return (off * 1000u <= (uint32_t)ctcss_tone[best] * TONE_SCAN_TOLERANCE) ?
               best :
               -1;
}

int toneScan_dcsAlias(uint16_t code)
{
    /* Normal codes are looked for first, so the inverted one's normal name
     * comes back */
    bool inv = false;
    int other = dcsDecode(dcsCodeWord(code, true), &inv);
    return inv ? -1 : other;
}

void toneScan_init(struct toneScan *t, uint8_t sqlLevel, long long now)
{
    memset(t, 0, sizeof(*t));
    if (sqlLevel == 0)
        sqlLevel = 4;
    /* As OpMode_FM's carrier squelch */
    t->squelch = -127 + (sqlLevel * 66) / 15;
    t->r.phase = TONE_SCAN_WAITING;
    t->r.rssi = -127;
    t->since = now;
}

bool toneScan_rssi(struct toneScan *t, rssi_t rssi, long long now)
{
    if (toneScan_done(t))
        return false;

    t->r.rssi = rssi;
    if (!t->open && rssi > t->squelch + 1)
        t->open = true;
    else if (t->open && rssi < t->squelch - 1)
        t->open = false;
    if (t->open)
        t->heard = now;

    if (t->r.phase == TONE_SCAN_WAITING) {
        if (t->open) {
            t->r.phase = TONE_SCAN_LISTENING;
            t->r.percent = 0;
            t->votes = 0;
            t->since = now;
            return true;
        }
        if (now - t->since >= TONE_SCAN_WAIT_MS)
            t->r.phase = TONE_SCAN_NO_SIGNAL;
        return false;
    }

    if (!t->open && now - t->heard >= TONE_SCAN_FADE_MS) {
        t->r.phase = TONE_SCAN_WAITING;
        t->since = now;
        return false;
    }
    long long on = now - t->since;
    if (on >= TONE_SCAN_LISTEN_MS && t->open)
        t->r.phase = TONE_SCAN_NO_TONE;
    t->r.percent = (on >= TONE_SCAN_LISTEN_MS) ?
                       100 :
                       (uint8_t)(on * 100 / TONE_SCAN_LISTEN_MS);
    return false;
}

/** The newest reading, a code: enough of the same? */
static void decideDcs(struct toneScan *t, uint16_t v)
{
    int same = 0;
    for (int i = 0; i < t->votes; i++)
        same += (t->vote[i] == v);
    if (same < TONE_SCAN_AGREE_DCS)
        return;
    for (int i = 0; i < DCS_CODE_NUM; i++) {
        if (dcs_code[i] == (v & 0x1ff)) {
            t->r.index = (uint8_t)i;
            t->r.phase = TONE_SCAN_DCS;
            return;
        }
    }
}

/** The newest reading, a tone: enough of the same? */
static void decideCtcss(struct toneScan *t, uint16_t v)
{
    int idx = toneScan_ctcssIndex(v);
    int same = 0, near = 0;
    uint32_t sameSum = 0, nearSum = 0;
    for (int i = 0; i < t->votes; i++) {
        uint16_t o = t->vote[i];
        if (o & RTX_TONE_DCS)
            continue;
        if (idx >= 0 && toneScan_ctcssIndex(o) == idx) {
            same++;
            sameSum += o;
        }
        if ((uint32_t)apart(o, v) * 1000u <= (uint32_t)v * TONE_SCAN_SPREAD) {
            near++;
            nearSum += o;
        }
    }
    if (same >= TONE_SCAN_AGREE_CTCSS) {
        t->r.tone = (uint16_t)((sameSum + same / 2) / same);
        t->r.index = (uint8_t)idx;
        t->r.phase = TONE_SCAN_CTCSS;
    } else if (near >= TONE_SCAN_AGREE_CTCSS) {
        /* The mean may still be a standard tone, at its edge */
        t->r.tone = (uint16_t)((nearSum + near / 2) / near);
        idx = toneScan_ctcssIndex(t->r.tone);
        t->r.index = (idx < 0) ? 0 : (uint8_t)idx;
        t->r.phase = (idx < 0) ? TONE_SCAN_ODD : TONE_SCAN_CTCSS;
    }
}

void toneScan_reading(struct toneScan *t, uint16_t ctcss, bool dcsValid,
                      uint32_t codeword)
{
    if (t->r.phase != TONE_SCAN_LISTENING || !t->open)
        return;

    /* A codeword that is a code's says more than a tone read beside it */
    uint16_t v = 0;
    if (dcsValid) {
        bool inv = false;
        int code = dcsDecode(codeword, &inv);
        if (code >= 0)
            v = (uint16_t)(RTX_TONE_DCS | code);
    }
    if (v == 0) {
        if (ctcss < TONE_MIN || ctcss > TONE_MAX)
            return;
        v = ctcss;
    }

    if (t->votes == TONE_SCAN_READINGS)
        memmove(t->vote, t->vote + 1,
                (TONE_SCAN_READINGS - 1) * sizeof(t->vote[0]));
    else
        t->votes++;
    t->vote[t->votes - 1] = v;

    if (v & RTX_TONE_DCS)
        decideDcs(t, v);
    else
        decideCtcss(t, v);
}
