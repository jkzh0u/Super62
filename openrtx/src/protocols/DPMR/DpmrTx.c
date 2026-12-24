/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "protocols/DPMR/DpmrTx.h"

/* Place values of an ID's seven characters (490 table A.1) */
static const uint32_t places[7] = { 1464100, 146410, 14641, 1331, 121, 11, 1 };
#define DIGITS 7
#define NUMBERS 10000000u
#define WILD_MAX 4           /* * at an ID's end (490 A.3.3.2) */
#define ALL_CALL 0xF833A6u   /* ******* (490 table A.4) */
#define ALL_PREFIX 0xF8339Cu /* 0****** */

/* dPMR446: 446.0 to 446.2 MHz, twice 16 channels of 6.25 kHz */
#define DPMR446_FIRST 446000000u
#define DPMR446_END 446200000u
#define STEP 6250u

/** Seven characters, digits and * (10), to an ID */
static uint32_t dial(const uint8_t digit[DIGITS])
{
    uint32_t id = 0;
    for (unsigned i = 0; i < DIGITS; i++)
        id += digit[i] * places[i];
    return id;
}

/** A dialled number, its last digits replaced by wild * */
static uint32_t dialNumber(uint32_t number, unsigned wild)
{
    uint8_t digit[DIGITS];
    for (unsigned i = DIGITS; i-- > 0;) {
        digit[i] = (DIGITS - i <= wild) ? 10 : (uint8_t)(number % 10);
        number /= 10;
    }
    return dial(digit);
}

uint32_t dpmrTx_fromNumber(uint32_t number)
{
    /* 0000000 and n000000 are no radio's (490 A.3.3.4) */
    if (number >= NUMBERS || number % 1000000u == 0)
        return 0;
    return dialNumber(number, 0);
}

static int hexDigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

uint32_t dpmrTx_parseId(const char *text, bool called)
{
    size_t len = strlen(text);
    uint32_t number = 0;
    unsigned wild = 0;

    if (text[0] == '#') {
        uint32_t id = 0;
        if (len != 7)
            return 0;
        for (unsigned i = 1; i < 7; i++) {
            int h = hexDigit(text[i]);
            if (h < 0)
                return 0;
            id = (id << 4) | (uint32_t)h;
        }
        return id;
    }
    if (len == 0 || len > DIGITS)
        return 0;
    for (size_t i = 0; i < len; i++) {
        if (text[i] == '*') {
            wild++;
        } else if (text[i] < '0' || text[i] > '9' || wild != 0) {
            return 0;
        }
        number = number * 10 + ((wild != 0) ? 0 : (uint32_t)(text[i] - '0'));
    }
    if (wild == 0)
        return dpmrTx_fromNumber(number);
    if (!called)
        return 0;
    if (wild <= WILD_MAX)
        return dialNumber(number, wild);
    if (len != DIGITS || wild < DIGITS - 1)
        return 0;
    return (wild == DIGITS) ? ALL_CALL
                            : ALL_PREFIX + (uint32_t)(text[0] - '0');
}

/** An ID's number and the * at its end; false if it is not of digits with
 * up to four of them */
static bool split(uint32_t id, uint32_t *number, unsigned *wild)
{
    char text[DPMR_ID_TEXT];
    dpmr_idText(id, text);
    *number = 0;
    *wild = 0;
    if (text[0] == '#')
        return false;
    for (unsigned i = 0; i < DIGITS; i++) {
        bool star = text[i] == '*';
        if (star)
            (*wild)++;
        else if (*wild != 0)
            return false;
        *number = *number * 10 + (star ? 0 : (uint32_t)(text[i] - '0'));
    }
    return *wild <= WILD_MAX;
}

bool dpmrTx_isIsf(uint32_t id)
{
    uint32_t number;
    unsigned wild;
    return (id & 0xFFFFu) == 0xFFFFu && (id >> 16) != 0
        && !split(id, &number, &wild);
}

uint8_t dpmrTx_autoCode(uint32_t txHz, uint32_t called)
{
    if (txHz >= DPMR446_FIRST && txHz < DPMR446_END) {
        unsigned n = (txHz - DPMR446_FIRST) % 100000u / STEP;
        return (uint8_t)(dpmrTx_isIsf(called) ? n + 1 : n + 48);
    }
    return (uint8_t)(txHz % 400000u / STEP);
}

uint8_t dpmrTx_code(uint8_t setting, uint32_t txHz, uint32_t called)
{
    if (setting == 0)
        return dpmrTx_autoCode(txHz, called);
    return (uint8_t)((setting - 1) % DPMR_CODES);
}

uint32_t dpmrTx_toNumber(uint32_t id)
{
    uint32_t number;
    unsigned wild;
    return split(id, &number, &wild) ? number : 0;
}

uint32_t dpmrTx_nextKind(uint32_t id)
{
    uint32_t number;
    unsigned wild;
    if (id == ALL_CALL)
        return DPMR_ID_ISF_ALL;
    if (!split(id, &number, &wild))
        return DPMR_TX_OWN_DEFAULT;
    if (wild == WILD_MAX)
        return ALL_CALL;
    return dialNumber(number, wild + 1);
}

uint32_t dpmrTx_stepId(uint32_t id, int step)
{
    uint32_t number, unit = 1;
    unsigned wild;
    if (!split(id, &number, &wild))
        return id;
    for (unsigned i = 0; i < wild; i++)
        unit *= 10;
    do {
        number = (number + ((step > 0) ? unit : NUMBERS - unit)) % NUMBERS;
    } while (wild == 0 && number % 1000000u == 0);
    return dialNumber(number, wild);
}

/*
 * The fields sent. Header type 0, the start of a call; mode 0, voice;
 * version 0, standard: clear speech of the standard vocoder; no call
 * information, reserved bits and slow data 0 (490 5.7 to 5.16, 9.1, 9.5).
 */
void dpmrTx_headerFrame(uint8_t bits[DPMR_FRAME_BITS],
                        const struct dpmrTxCall *c)
{
    struct dpmrHeader h;
    memset(&h, 0, sizeof(h));
    h.type = DPMR_HT_CALL;
    h.called = c->called & 0xFFFFFFu;
    h.own = c->own & 0xFFFFFFu;
    h.mode = DPMR_M_VOICE;
    h.version = DPMR_V_STANDARD;
    h.format = c->format;

    /* 490 6.1.6: 5F repeated */
    for (unsigned i = 0; i < DPMR_TX_PREAMBLE_BITS; i += 8)
        dpmr_putBits(0x5F, 8, &bits[i]);
    bits += DPMR_TX_PREAMBLE_BITS;
    dpmr_putBits(DPMR_FS1, DPMR_FS1_BITS, bits); /* 6.1.1 */
    bits += DPMR_FS1_BITS;
    dpmr_headerEncode(&h, bits);
    dpmr_putChannelCode(c->code, &bits[DPMR_HI_BITS]); /* 6.1.5 */
    memcpy(&bits[DPMR_HI_BITS + DPMR_SYNC_BITS], bits, DPMR_HI_BITS);
}

void dpmrTx_voiceFrame(uint8_t bits[DPMR_FRAME_BITS],
                       const struct dpmrTxCall *c, unsigned part,
                       const uint8_t *tch)
{
    struct dpmrCch cch;
    uint32_t id = (part < 2) ? c->called : c->own;
    memset(&cch, 0, sizeof(cch));
    cch.fn = (uint8_t)(part & 3);
    cch.id = (uint16_t)(((part & 1) ? id : id >> 12) & 0xFFFu);
    cch.mode = DPMR_M_VOICE;
    cch.version = DPMR_V_STANDARD;
    cch.format = c->format;

    /* 490 5.1: FS2 in the first and third frame, else the channel code */
    if (part & 1)
        dpmr_putChannelCode(c->code, bits);
    else
        dpmr_putBits(DPMR_FS2, DPMR_SYNC_BITS, bits);
    dpmr_cchEncode(&cch, &bits[DPMR_CCH_AT]);
    memcpy(&bits[DPMR_TCH_AT], tch, DPMR_TCH_FRAMES * DPMR_TCH_BITS);
}

void dpmrTx_endFrame(uint8_t bits[DPMR_TX_END_BITS])
{
    /* 490 5.12 to 5.15: a normal end, no reply asked, no wait, no status */
    struct dpmrEnd e;
    memset(&e, 0, sizeof(e));
    dpmr_putBits(DPMR_FS3, DPMR_SYNC_BITS, bits);
    dpmr_endEncode(&e, &bits[DPMR_SYNC_BITS]);
}
