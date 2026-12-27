/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/ACARS/Acars.h"
#include <string.h>

#define SOH 0x01
#define ETX_ODD 0x83 /* With their parity bits */
#define ETB_ODD 0x97
#define DEL 0x7f
/* SYN SYN SOH, the first of them in the low byte */
#define SYNC 0x011616u
/* Mode, registration, acknowledgement, label, block and STX */
#define HEADER 13
#define MAX_WRONG 2
#define SPB 4 /* Samples a bit */

void acars_init(struct acars *a)
{
    memset(a, 0, sizeof(*a));
    a->carrier[0] = 1.0f;
    a->until = SPB;
    a->gain = 0.12f;
}

bool acars_receiving(const struct acars *a)
{
    return a->length != 0;
}

/* CRC-16 of CCITT, the low bit first, from 0 */
static uint16_t crcByte(uint16_t crc, uint8_t byte)
{
    crc ^= byte;
    for (int i = 0; i < 8; i++)
        crc = (crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1;
    return crc;
}

static uint16_t crcOf(const uint8_t *data, unsigned n)
{
    uint16_t crc = 0;
    while (n--)
        crc = crcByte(crc, *data++);
    return crc;
}

/* What a wrong bit does to the check sum of `after` bytes more */
static uint16_t effect(unsigned bit, unsigned after)
{
    uint16_t crc = crcByte(0, (uint8_t)(1u << bit));
    while (after--)
        crc = crcByte(crc, 0);
    return crc;
}

/**
 * Check the frame of `n` bytes, its check sum among them, and put one or two
 * wrong bits right where parity says which bytes they are in.
 */
static bool check(uint8_t *f, unsigned n, uint8_t *fixed)
{
    const uint16_t rest = crcOf(f, n);
    uint16_t bad[MAX_WRONG];
    unsigned wrong = 0;

    for (unsigned i = 0; i + 2 < n; i++) {
        if (__builtin_parity(f[i]))
            continue;
        if (wrong == MAX_WRONG)
            return false;
        bad[wrong++] = (uint16_t)i;
    }
    *fixed = 0;
    if (rest == 0)
        return wrong == 0;
    if (wrong == 0) {
        /* One bit of the check sum itself */
        const uint16_t sent = (uint16_t)(f[n - 2] | f[n - 1] << 8);
        *fixed = 1;
        return __builtin_popcount(crcOf(f, n - 2) ^ sent) == 1;
    }
    for (unsigned b = 0; b < 8; b++) {
        const uint16_t e = effect(b, n - 1 - bad[0]);
        if (wrong == 1) {
            if (e != rest)
                continue;
        } else {
            unsigned c = 0;
            while (c < 8 && (e ^ effect(c, n - 1 - bad[1])) != rest)
                c++;
            if (c == 8)
                continue;
            f[bad[1]] ^= (uint8_t)(1u << c);
        }
        f[bad[0]] ^= (uint8_t)(1u << b);
        *fixed = (uint8_t)wrong;
        return true;
    }
    return false;
}

static bool printable(char c)
{
    return c >= ' ' && c < DEL;
}

static bool read(struct acars *a, unsigned n, struct acarsMessage *m)
{
    uint8_t *f = a->frame;
    uint8_t fixed;
    if (n < HEADER + 2 || !check(f, n, &fixed))
        return false;
    for (unsigned i = 0; i < n - 2; i++)
        f[i] &= 0x7f;

    memset(m, 0, sizeof(*m));
    m->fixed = fixed;
    m->mode = (char)f[0];
    unsigned skip = 1;
    while (skip < 7 && (f[skip] == '.' || f[skip] == ' '))
        skip++;
    for (unsigned i = skip; i < 8; i++)
        m->reg[i - skip] = printable((char)f[i]) ? (char)f[i] : '?';
    for (unsigned i = 0; i < 2; i++) {
        const char c = (char)f[9 + i];
        m->label[i] = c == DEL ? 'd' : printable(c) ? c : '?';
    }
    m->block = printable((char)f[11]) ? (char)f[11] : ' ';
    /* The last byte before the check sum: ETX or ETB */
    m->more = f[n - 3] == (ETB_ODD & 0x7f);
    for (unsigned i = HEADER; i + 3 < n && m->length < ACARS_TEXT - 1; i++) {
        const char c = (char)f[i];
        /* A line ends in CR LF, or in one of them */
        if (printable(c) || c == '\n')
            m->text[m->length++] = c;
        else if (c == '\r' && f[i + 1] != '\n')
            m->text[m->length++] = '\n';
    }
    return true;
}

/** A byte of a frame. @return true if it ended a message. */
static bool byte(struct acars *a, uint8_t b, struct acarsMessage *m)
{
    const unsigned n = a->length - 1; /* Before this one */
    a->frame[n] = b;
    a->length++;
    if (!__builtin_parity(b))
        a->wrong++;

    /* The end: ETX or ETB, then the check sum's two bytes */
    if (n >= HEADER - 1 + 2
        && (a->frame[n - 2] == ETX_ODD || a->frame[n - 2] == ETB_ODD)) {
        a->length = 0;
        return read(a, n + 1, m);
    }
    /* The end itself was not received: DEL after the check sum */
    if (b == DEL && n >= HEADER + 2
        && (a->frame[n - 3] & 0x7f) >= ' ' && read(a, n, m)) {
        a->length = 0;
        return true;
    }
    /* Noise: no point going on */
    if (a->wrong > MAX_WRONG + 3 || n + 1 >= ACARS_FRAME)
        a->length = 0;
    return false;
}

static bool bit(struct acars *a, unsigned value, struct acarsMessage *m)
{
    a->shift = a->shift >> 1 | (uint32_t)value << 31;
    const uint32_t last = a->shift >> 8;
    const unsigned off = (unsigned)__builtin_popcount(last ^ SYNC);
    /* Either way up. One wrong bit, but none within a frame */
    const bool direct = off <= (a->length ? 0u : 1u);
    const bool other = off >= (a->length ? 24u : 23u);
    if (direct || other) {
        a->inverted = other;
        a->length = 1;
        a->bits = 0;
        a->wrong = 0;
        return false;
    }
    if (a->length == 0 || ++a->bits < 8)
        return false;
    a->bits = 0;
    const uint8_t b = (uint8_t)(a->shift >> 24);
    return byte(a, a->inverted ? (uint8_t)~b : b, m);
}

bool acars_sample(struct acars *a, float sample, struct acarsMessage *msg)
{
    /* 1800 Hz is 16 samples for three turns */
    static const float turn[16] = {
        0.0f,       0.9238795f, 0.7071068f,  -0.3826834f,
        -1.0f,      -0.3826834f, 0.7071068f, 0.9238795f,
        0.0f,       -0.9238795f, -0.7071068f, 0.3826834f,
        1.0f,       0.3826834f, -0.7071068f, -0.9238795f,
    };
    /* A half sine two bits long */
    static const float shape[8] = { 0.1950903f, 0.5555702f, 0.8314696f,
                                    0.9807853f, 0.9807853f, 0.8314696f,
                                    0.5555702f, 0.1950903f };

    a->dc += (sample - a->dc) * (1.0f / 256);
    const float x = sample - a->dc;
    a->line[a->at][0] = x * turn[(a->mix + 12) & 15];
    a->line[a->at][1] = -x * turn[a->mix];
    a->mix = (a->mix + 1) & 15;
    a->at = (a->at + 1) & 7;
    float i = 0, q = 0;
    for (unsigned k = 0; k < 8; k++) {
        i += shape[k] * a->line[(a->at + k) & 7][0];
        q += shape[k] * a->line[(a->at + k) & 7][1];
    }

    /* Against a bit ago: changes sign half way between two bits' middles */
    const float *old = a->past[(a->out + 1) % 5];
    const float change = q * old[0] - i * old[1];
    const float before[2] = { a->past[a->out][0], a->past[a->out][1] };
    a->out = (a->out + 1) % 5;
    a->past[a->out][0] = i;
    a->past[a->out][1] = q;

    a->until -= 1.0f;
    if (a->steady < UINT16_MAX)
        a->steady++;
    if ((change > 0) != (a->last > 0)) {
        /* A long one tone is what comes before a message: the first change
         * after it sets the clock, the next ones only correct it */
        if (a->steady > 16 * SPB)
            a->gain = 0.9f;
        a->steady = 0;
        float off = a->until + change / (change - a->last) - SPB / 2.0f;
        if (off >= SPB / 2.0f)
            off -= SPB;
        if (off < -SPB / 2.0f)
            off += SPB;
        a->until -= off * a->gain;
        a->gain = a->gain * 0.75f < 0.12f ? 0.12f : a->gain * 0.75f;
    }
    a->last = change;
    if (a->until > 0)
        return false;

    /* The middle of a bit: between this sample and the one before */
    const float back = a->until < -1.0f ? 1.0f : -a->until;
    a->until += SPB;
    const float yi = i + (before[0] - i) * back;
    const float yq = q + (before[1] - q) * back;
    const float c = a->carrier[0], s = a->carrier[1];
    float re = yi * c + yq * s;
    float im = yq * c - yi * s;
    /* MSK turns by a quarter each bit */
    for (unsigned k = 0; k < a->quarter; k++) {
        const float t = re;
        re = im;
        im = -t;
    }
    a->quarter = (a->quarter + 1) & 3;

    const float size = (re < 0 ? -re : re) + (im < 0 ? -im : im);
    const float error = size > 0 ? (re < 0 ? -im : im) / size : 0;
    a->drift += error * 0.012f;
    if (a->drift > 0.2f)
        a->drift = 0.2f;
    if (a->drift < -0.2f)
        a->drift = -0.2f;
    const float step = a->drift + error * 0.2f;
    const float nc = c - s * step, ns = s + c * step;
    const float scale = 1.5f - 0.5f * (nc * nc + ns * ns);
    a->carrier[0] = nc * scale;
    a->carrier[1] = ns * scale;

    return bit(a, re > 0, msg);
}

uint8_t acars_flight(const struct acarsMessage *msg, char flight[7])
{
    flight[0] = '\0';
    if (msg->block < '0' || msg->block > '9' || msg->length < 10)
        return 0;
    /* Two of the airline, then the number */
    const char *f = msg->text + 4;
    bool number = false;
    for (int i = 0; i < 6; i++) {
        const bool digit = f[i] >= '0' && f[i] <= '9';
        if (!digit && !(f[i] >= 'A' && f[i] <= 'Z'))
            return 0;
        number = number || (digit && i >= 2);
    }
    if (!number)
        return 0;
    memcpy(flight, f, 6);
    flight[6] = '\0';
    return 10;
}
