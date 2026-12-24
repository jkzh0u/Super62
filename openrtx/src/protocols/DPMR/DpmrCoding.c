/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>
#include "protocols/DPMR/DpmrCoding.h"

/* Hamming words of a block: CCH, header information */
#define CCH_WORDS 6
#define HI_WORDS 10
#define END_WORDS 3
#define WORD 12

#define CCH_INFO 41
#define HI_INFO 72
#define END_INFO 17

/* The channel codes, 658 table 6.1: the low bit of each symbol is 1 */
static const uint32_t codes[DPMR_CODES] = {
    0x575F77, 0x577577, 0x57DD75, 0x57F775, 0x55577D, 0x557D7D, 0x55D57F,
    0x55FF7F, 0x5F555F, 0x5F7F5F, 0x5FD75D, 0x5FFD5D, 0x5D5D55, 0x5D7755,
    0x5DDF57, 0x5DF557, 0x775DD7, 0x7777D7, 0x77DFD5, 0x77F5D5, 0x7555DD,
    0x757FDD, 0x75D7DF, 0x75FDDF, 0x7F57FF, 0x7F7DFF, 0x7FD5FD, 0x7FFFFD,
    0x7D5FF5, 0x7D75F5, 0x7DDDF7, 0x7DF7F7, 0xD755F7, 0xD77FF7, 0xD7D7F5,
    0xD7FDF5, 0xD55DFD, 0xD577FD, 0xD5DFFF, 0xD5F5FF, 0xDF5FDF, 0xDF75DF,
    0xDFDDDD, 0xDFF7DD, 0xDD57D5, 0xDD7DD5, 0xDDD5D7, 0xDDFFD7, 0xF75757,
    0xF77D57, 0xF7D555, 0xF7FF55, 0xF55F5D, 0xF5755D, 0xF5DD5F, 0xF5F75F,
    0xFF5D7F, 0xFF777F, 0xFFDF7D, 0xFFF57D, 0xFD5575, 0xFD7F75, 0xFDD777,
    0xFDFD77,
};

/* Place values of an ID's seven characters (table A.1) */
static const uint32_t places[7] = { 1464100, 146410, 14641, 1331, 121, 11, 1 };
#define ID_DIALLED_MAX 0xDF6767u /* 999**** */
#define ID_ALL_PREFIX 0xF8339Cu  /* 0******; the next nine 1 to 9 */
#define ID_ALL 0xF833A6u         /* ******* */

/* One run of the whitening sequence, continued through the state */
static void whiten(uint8_t *bits, unsigned n, unsigned *state)
{
    unsigned s = *state;
    for (unsigned i = 0; i < n; i++) {
        bits[i] ^= (uint8_t)(s & 1);
        s = (s >> 1) | (((s ^ (s >> 4)) & 1) << 8);
    }
    *state = s;
}

void dpmr_whiten(uint8_t *bits, unsigned n)
{
    unsigned state = 0x1FF;
    whiten(bits, n, &state);
}

static unsigned crc(const uint8_t *bits, unsigned n, unsigned poly,
                    unsigned width)
{
    unsigned r = 0, mask = (1u << width) - 1;
    for (unsigned i = 0; i < n; i++) {
        unsigned fb = ((r >> (width - 1)) ^ bits[i]) & 1;
        r = (r << 1) & mask;
        if (fb)
            r ^= poly;
    }
    return r;
}

uint8_t dpmr_crc7(const uint8_t *bits, unsigned n)
{
    return (uint8_t)crc(bits, n, 0x09, 7);
}

uint8_t dpmr_crc8(const uint8_t *bits, unsigned n)
{
    return (uint8_t)crc(bits, n, 0x07, 8);
}

uint16_t dpmr_hammingEncode(uint8_t data)
{
    /* Parity of each data bit, first bit first (table 7.1) */
    static const uint8_t parity[8] = { 0xE, 0x7, 0xA, 0x5,
                                       0xB, 0xC, 0x6, 0x3 };
    unsigned p = 0;
    for (unsigned i = 0; i < 8; i++)
        if (data & (0x80 >> i))
            p ^= parity[i];
    return (uint16_t)((data << 4) | p);
}

/** The byte whose word is closest to the received one, weighed by how sure
 * each bit is */
static uint8_t hammingDecode(const uint8_t *bits, const uint8_t *soft)
{
    int metric[WORD];
    for (unsigned i = 0; i < WORD; i++) {
        /* One at least, so that a bit always counts */
        int m = (soft != NULL) ? soft[i] + 1 : 256;
        metric[i] = bits[i] ? m : -m;
    }
    int best = 0;
    uint8_t data = 0;
    for (unsigned d = 0; d < 256; d++) {
        uint16_t w = dpmr_hammingEncode((uint8_t)d);
        int sum = 0;
        for (unsigned i = 0; i < WORD; i++)
            sum += ((w >> (WORD - 1 - i)) & 1) ? metric[i] : -metric[i];
        if (d == 0 || sum > best) {
            best = sum;
            data = (uint8_t)d;
        }
    }
    return data;
}

static uint32_t getBits(const uint8_t *bits, unsigned n)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < n; i++)
        v = (v << 1) | (bits[i] & 1);
    return v;
}

void dpmr_putBits(uint64_t value, unsigned nbits, uint8_t *bits)
{
    for (unsigned i = 0; i < nbits; i++)
        bits[i] = (uint8_t)((value >> (nbits - 1 - i)) & 1);
}

/** Whitened, interleaved Hamming words to their data bits */
static void blockDecode(const uint8_t *bits, const uint8_t *soft,
                        unsigned words, uint8_t *info)
{
    uint8_t b[HI_WORDS * WORD], w[WORD], s[WORD];
    memcpy(b, bits, words * WORD);
    dpmr_whiten(b, words * WORD);
    for (unsigned k = 0; k < words; k++) {
        for (unsigned i = 0; i < WORD; i++) {
            w[i] = b[i * words + k];
            s[i] = (soft != NULL) ? soft[i * words + k] : 255;
        }
        dpmr_putBits(hammingDecode(w, s), 8, &info[8 * k]);
    }
}

static void blockEncode(const uint8_t *info, unsigned words, uint8_t *bits)
{
    uint8_t w[WORD];
    for (unsigned k = 0; k < words; k++) {
        dpmr_putBits(dpmr_hammingEncode((uint8_t)getBits(&info[8 * k], 8)),
                     WORD, w);
        for (unsigned i = 0; i < WORD; i++)
            bits[i * words + k] = w[i];
    }
    dpmr_whiten(bits, words * WORD);
}

bool dpmr_cchDecode(const uint8_t *bits, const uint8_t *soft,
                    struct dpmrCch *c)
{
    uint8_t info[8 * CCH_WORDS];
    blockDecode(bits, soft, CCH_WORDS, info);
    if (dpmr_crc7(info, CCH_INFO) != getBits(&info[CCH_INFO], 7))
        return false;
    c->fn = (uint8_t)getBits(&info[0], 2);
    c->id = (uint16_t)getBits(&info[2], 12);
    c->mode = (uint8_t)getBits(&info[14], 3);
    c->version = (uint8_t)getBits(&info[17], 2);
    c->format = (uint8_t)getBits(&info[19], 2);
    c->emergency = info[21] != 0;
    c->slow = getBits(&info[23], 18);
    return true;
}

void dpmr_cchEncode(const struct dpmrCch *c, uint8_t bits[DPMR_CCH_BITS])
{
    uint8_t info[8 * CCH_WORDS] = { 0 };
    dpmr_putBits(c->fn, 2, &info[0]);
    dpmr_putBits(c->id, 12, &info[2]);
    dpmr_putBits(c->mode, 3, &info[14]);
    dpmr_putBits(c->version, 2, &info[17]);
    dpmr_putBits(c->format, 2, &info[19]);
    info[21] = c->emergency ? 1 : 0;
    dpmr_putBits(c->slow, 18, &info[23]);
    dpmr_putBits(dpmr_crc7(info, CCH_INFO), 7, &info[CCH_INFO]);
    blockEncode(info, CCH_WORDS, bits);
}

bool dpmr_headerDecode(const uint8_t *bits, const uint8_t *soft,
                       struct dpmrHeader *h)
{
    uint8_t info[8 * HI_WORDS];
    blockDecode(bits, soft, HI_WORDS, info);
    if (dpmr_crc8(info, HI_INFO) != getBits(&info[HI_INFO], 8))
        return false;
    h->type = (uint8_t)getBits(&info[0], 4);
    h->called = getBits(&info[4], 24);
    h->own = getBits(&info[28], 24);
    h->mode = (uint8_t)getBits(&info[52], 3);
    h->version = (uint8_t)getBits(&info[55], 2);
    h->format = (uint8_t)getBits(&info[57], 2);
    h->reserved = (uint8_t)getBits(&info[59], 2);
    h->ciType = (uint8_t)getBits(&info[61], 3);
    h->ci = (uint8_t)getBits(&info[64], 8);
    return true;
}

void dpmr_headerEncode(const struct dpmrHeader *h, uint8_t bits[DPMR_HI_BITS])
{
    uint8_t info[8 * HI_WORDS];
    dpmr_putBits(h->type, 4, &info[0]);
    dpmr_putBits(h->called, 24, &info[4]);
    dpmr_putBits(h->own, 24, &info[28]);
    dpmr_putBits(h->mode, 3, &info[52]);
    dpmr_putBits(h->version, 2, &info[55]);
    dpmr_putBits(h->format, 2, &info[57]);
    dpmr_putBits(h->reserved, 2, &info[59]);
    dpmr_putBits(h->ciType, 3, &info[61]);
    dpmr_putBits(h->ci, 8, &info[64]);
    dpmr_putBits(dpmr_crc8(info, HI_INFO), 8, &info[HI_INFO]);
    blockEncode(info, HI_WORDS, bits);
}

/** One copy of the end information, its whitening undone: no interleaving */
static bool endCopy(const uint8_t *bits, const uint8_t *soft,
                    struct dpmrEnd *e)
{
    uint8_t info[8 * END_WORDS];
    for (unsigned k = 0; k < END_WORDS; k++)
        dpmr_putBits(hammingDecode(&bits[WORD * k],
                                   soft ? &soft[WORD * k] : NULL),
                     8, &info[8 * k]);
    if (dpmr_crc7(info, END_INFO) != getBits(&info[END_INFO], 7))
        return false;
    e->type = (uint8_t)getBits(&info[0], 2);
    e->arq = (uint8_t)getBits(&info[2], 2);
    e->wait = (uint8_t)getBits(&info[4], 4);
    e->status = (uint8_t)getBits(&info[8], 5);
    e->reserved = (uint8_t)getBits(&info[13], 4);
    return true;
}

bool dpmr_endDecode(const uint8_t *bits, const uint8_t *soft,
                    struct dpmrEnd *e)
{
    const unsigned half = DPMR_END_BITS / 2;
    const uint8_t *soft2 = soft ? &soft[half] : NULL;
    uint8_t b[DPMR_END_BITS];

    memcpy(b, bits, sizeof(b));
    dpmr_whiten(b, sizeof(b));
    if (endCopy(b, soft, e) || endCopy(&b[half], soft2, e))
        return true;
    memcpy(b, &bits[half], half);
    dpmr_whiten(b, half);
    return endCopy(b, soft2, e);
}

void dpmr_endEncode(const struct dpmrEnd *e, uint8_t bits[DPMR_END_BITS])
{
    uint8_t info[8 * END_WORDS];
    dpmr_putBits(e->type, 2, &info[0]);
    dpmr_putBits(e->arq, 2, &info[2]);
    dpmr_putBits(e->wait, 4, &info[4]);
    dpmr_putBits(e->status, 5, &info[8]);
    dpmr_putBits(e->reserved, 4, &info[13]);
    dpmr_putBits(dpmr_crc7(info, END_INFO), 7, &info[END_INFO]);
    for (unsigned k = 0; k < END_WORDS; k++)
        dpmr_putBits(dpmr_hammingEncode((uint8_t)getBits(&info[8 * k], 8)),
                     WORD, &bits[WORD * k]);
    /* 658 11.6: the scrambler starts over, the two are exact copies */
    dpmr_whiten(bits, DPMR_END_BITS / 2);
    memcpy(&bits[DPMR_END_BITS / 2], bits, DPMR_END_BITS / 2);
}

int dpmr_channelCode(const uint8_t *bits)
{
    /* Only the signs tell the codes apart, three of them at least */
    uint32_t v = getBits(bits, 24) | 0x555555u;
    for (unsigned c = 0; c < DPMR_CODES; c++) {
        uint32_t d = v ^ codes[c];
        if ((d & (d - 1)) == 0)
            return (int)c;
    }
    return -1;
}

void dpmr_putChannelCode(uint8_t code, uint8_t bits[24])
{
    dpmr_putBits(codes[code % DPMR_CODES], 24, bits);
}

void dpmr_idText(uint32_t id, char text[DPMR_ID_TEXT])
{
    id &= 0xFFFFFFu;
    if (id >= ID_ALL_PREFIX && id <= ID_ALL) {
        memset(text, '*', 7);
        if (id != ID_ALL)
            text[0] = (char)('0' + (id - ID_ALL_PREFIX));
        text[7] = '\0';
        return;
    }
    if (id > ID_DIALLED_MAX) {
        snprintf(text, DPMR_ID_TEXT, "#%06lX", (unsigned long)id);
        return;
    }
    for (unsigned i = 0; i < 7; i++) {
        uint32_t d = id / places[i];
        id -= d * places[i];
        text[i] = (d == 10) ? '*' : (char)('0' + d);
    }
    text[7] = '\0';
}

bool dpmr_idIsGroup(uint32_t id)
{
    char text[DPMR_ID_TEXT];
    dpmr_idText(id, text);
    return strchr(text, '*') != NULL;
}
