/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/DV/DvTx.h"
#include <math.h>
#include <string.h>
#include "protocols/DSTAR/DstarRx.h"
#include "protocols/YSF/YsfLink.h"

#define PI_F 3.14159265f

/* ---- D-STAR ---- */

/* The AMBE silence frame every D-STAR radio sends, as sent */
const uint8_t dstarTx_silence[9] = { 0x9e, 0x8d, 0x32, 0x88, 0x26,
                                     0x1a, 0x3f, 0x61, 0xe8 };

/*
 * Slow data, as ircDDBGateway's encoder lays out a message and the header:
 * 10 blocks of 6 bytes a superframe (frames 1-2, 3-4 ... 19-20 after the
 * data sync), the message in the first 4 blocks of one superframe, the
 * header in the first 9 of the next (8 blocks of 0x55 and 5 bytes, then
 * 0x51 and its last byte), filler ('f') in the rest; then over again.
 */
#define TEXT_BLOCKS 4
#define SD_FILLER 0x66

static void pad(uint8_t *dst, const char *s, unsigned n)
{
    unsigned i = 0;
    for (; s != NULL && s[i] != '\0' && i < n; i++) {
        char c = s[i];
        dst[i] = (uint8_t)((c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c);
    }
    for (; i < n; i++)
        dst[i] = ' ';
}

void dstarTx_init(struct dstarTxCall *c, const char *my, const char *sfx,
                  const char *ur, const char *rpt1, const char *rpt2,
                  const char *text)
{
    memset(c, 0, sizeof(*c));
    bool direct = (rpt1 == NULL || rpt1[0] == '\0');
    /* Flag 1: 0x40 through a repeater, 0 direct */
    c->header[0] = direct ? 0x00 : 0x40;
    pad(&c->header[3], direct ? "DIRECT" : rpt2, 8);
    pad(&c->header[11], direct ? "DIRECT" : rpt1, 8);
    pad(&c->header[19], ur, 8);
    pad(&c->header[27], my, 8);
    pad(&c->header[35], sfx, 4);

    unsigned i = 0;
    for (; text != NULL && text[i] != '\0' && i < sizeof(c->text); i++)
        c->text[i] = text[i];
    for (; i < sizeof(c->text); i++)
        c->text[i] = ' ';
}

void dstarTx_callsign(const char *in, unsigned n, char out[9])
{
    unsigned len = 0;

    out[0] = '\0';
    while (n > 0 && *in == ' ') {
        in++;
        n--;
    }
    while (len < n && in[len] != '\0')
        len++;
    while (len > 0 && in[len - 1] == ' ')
        len--;
    if (len == 0)
        return;

    char module = ' ';
    if (len == 1) {
        /* A repeater's command, as E for echo: it goes in the last place */
        module = in[0];
        len = 0;
    } else if (len >= 3 && in[len - 2] == ' ') {
        module = in[len - 1];
        len -= 2;
        while (len > 0 && in[len - 1] == ' ')
            len--;
    }
    char call[8];
    for (unsigned i = 0; i < 8; i++)
        call[i] = (i < len) ? in[i] : '\0';
    pad((uint8_t *)out, call, 8);
    if (module != ' ')
        pad((uint8_t *)&out[7], &module, 1);
    out[8] = '\0';
}

static unsigned putMsb(uint8_t *bits, uint64_t pattern, unsigned n)
{
    for (unsigned i = 0; i < n; i++)
        bits[i] = (uint8_t)((pattern >> (n - 1 - i)) & 1);
    return n;
}

unsigned dstarTx_header(struct dstarTxCall *c, uint8_t *bits)
{
    unsigned n = 0;
    while (n < DSTAR_TX_PREAMBLE_BITS)
        n += putMsb(&bits[n], 0x5555555555555555ull, 64);
    n += putMsb(&bits[n], DSTAR_FRAME_SYNC, 24);
    /* Its CRC is set in c->header, which the slow data then repeats */
    dstar_encodeHeader(c->header, &bits[n]);
    return n + DSTAR_HEADER_BITS;
}

/**
 * The slow data block of superframe sf, block k (0 to 9), 6 bytes
 */
static void nextBlock(struct dstarTxCall *c, unsigned sf, unsigned k)
{
    memset(c->sd, SD_FILLER, sizeof(c->sd));
    if ((sf % 2) == 0) {
        if (k < TEXT_BLOCKS) {
            c->sd[0] = (uint8_t)(0x40 | k);
            memcpy(&c->sd[1], &c->text[5 * k], 5);
        }
        return;
    }
    unsigned at = 5 * k;
    if (at >= sizeof(c->header))
        return;
    unsigned n = sizeof(c->header) - at;
    if (n > 5)
        n = 5;
    c->sd[0] = (uint8_t)(0x50 | n); /* Header, n bytes */
    memcpy(&c->sd[1], &c->header[at], n);
}

void dstarTx_frame(struct dstarTxCall *c, const uint8_t *voice, uint8_t *bits)
{
    if (voice == NULL)
        voice = dstarTx_silence;
    for (unsigned k = 0; k < 9; k++)
        for (unsigned i = 0; i < 8; i++)
            bits[8 * k + i] = (voice[k] >> i) & 1;

    unsigned pos = c->frame % DSTAR_SUPERFRAME;
    unsigned sf = c->frame / DSTAR_SUPERFRAME;
    c->frame++;
    if (pos == 0) {
        putMsb(&bits[72], DSTAR_DATA_SYNC, 24);
        return;
    }
    unsigned half = (pos - 1) % 2;
    if (half == 0)
        nextBlock(c, sf, (pos - 1) / 2);
    for (unsigned k = 0; k < 3; k++) {
        uint8_t b = c->sd[3 * half + k] ^ dstar_scrambler[k];
        for (unsigned i = 0; i < 8; i++)
            bits[72 + 8 * k + i] = (b >> i) & 1;
    }
}

unsigned dstarTx_end(uint8_t *bits)
{
    putMsb(bits, DSTAR_END_SYNC, 48);
    putMsb(&bits[48], 0x5555, 16);
    return DSTAR_TX_END_BITS;
}

void gmskMod_init(struct gmskMod *m, float dev)
{
    float h[GMSK_MOD_TAPS];
    memset(m, 0, sizeof(*m));
    /* Gaussian, BT 0.5: sigma = sqrt(ln 2) / (2 pi BT) bits */
    const float sigma = 0.8326f / (2.0f * PI_F * 0.5f) * GMSK_MOD_SPS;
    float sum = 0;
    for (int i = 0; i < GMSK_MOD_TAPS; i++) {
        float t = (float)(i - GMSK_MOD_TAPS / 2);
        h[i] = expf(-t * t / (2.0f * sigma * sigma));
        sum += h[i];
    }
    /*
     * The input is each bit's level held for GMSK_MOD_SPS samples, so the
     * filter's taps over one bit add up: output sample p of bit k is the
     * sum over m of w[p][m] times bit k - m's level. Tap i of output
     * sample p falls on bit k - m with m = ceil((i - p) / SPS).
     */
    for (int p = 0; p < GMSK_MOD_SPS; p++)
        for (int i = 0; i < GMSK_MOD_TAPS; i++) {
            int m2 = (i - p + GMSK_MOD_SPS - 1) / GMSK_MOD_SPS;
            if (i < p)
                m2 = 0;
            m->w[p][m2] += h[i] / sum * dev;
        }
    /* Before the first bit, ones and zeros by turns (as the preamble) */
    for (int i = 0; i < GMSK_MOD_SPAN - 1; i++)
        m->hist[i] = (i % 2) ? -1 : 1;
}

void dstarMod_init(struct gmskMod *m, float perHz)
{
    /* Ones up (JARL D-STAR standard, Ap1.5) */
    gmskMod_init(m, perHz * DSTAR_DEV_HZ);
}

void gmskMod_bits(struct gmskMod *m, const uint8_t *bits, unsigned n,
                  int16_t *out)
{
    /* The levels of bit k - 1 ... k - SPAN + 1, newest first */
    int8_t *last = m->hist;

    for (unsigned k = 0; k < n; k++) {
        float l[GMSK_MOD_SPAN];
        l[0] = (bits[k] & 1) ? 1.0f : -1.0f;
        for (unsigned j = 1; j < GMSK_MOD_SPAN; j++)
            l[j] = (float)last[j - 1];
        for (unsigned p = 0; p < GMSK_MOD_SPS; p++) {
            float y = 0;
            for (unsigned j = 0; j < GMSK_MOD_SPAN; j++)
                y += m->w[p][j] * l[j];
            *out++ = (int16_t)(y > 32767.0f  ? 32767 :
                               y < -32768.0f ? -32768 :
                                               (int)y);
        }
        for (unsigned j = GMSK_MOD_SPAN - 2; j > 0; j--)
            last[j] = last[j - 1];
        last[0] = (int8_t)l[0];
    }
}

/* ---- YSF ---- */

static void pad10(char *dst, const char *s)
{
    pad((uint8_t *)dst, s, 10);
}

void ysfTx_init(struct ysfTxCall *c, const char *dest, const char *src,
                uint8_t dgid)
{
    memset(c, 0, sizeof(*c));
    pad10(c->dest, dest);
    pad10(c->src, src);
    c->dgid = (uint8_t)(dgid & 0x7f);
}

static void fich(const struct ysfTxCall *c, uint8_t fi, uint8_t fn,
                 uint8_t *bits)
{
    struct ysfFich f;
    memset(&f, 0, sizeof(f));
    f.fi = fi;
    f.cs = 2;
    f.cm = 0; /* Group */
    f.fn = fn;
    f.ft = 7;
    f.dt = YSF_DT_VD2;
    f.dgid = c->dgid;
    memset(bits, 0, YSF_TX_FRAME_BITS);
    ysf_encodeSync(bits);
    ysf_encodeFich(&f, bits);
}

static void headerOrEnd(const struct ysfTxCall *c, uint8_t fi, uint8_t *bits)
{
    uint8_t d[20];
    fich(c, fi, 0, bits);
    memcpy(d, c->dest, 10);
    memcpy(d + 10, c->src, 10);
    ysf_encodeData20(d, bits);
    /* CSD2: no downlink or uplink, spaces (as MMDVMHost's YSFControl) */
    memset(d, ' ', sizeof(d));
    ysf_encodeData20b(d, bits);
}

void ysfTx_header(const struct ysfTxCall *c, uint8_t *bits)
{
    headerOrEnd(c, YSF_FI_HEADER, bits);
}

void ysfTx_end(const struct ysfTxCall *c, uint8_t *bits)
{
    headerOrEnd(c, YSF_FI_END, bits);
}

void ysfTx_silence(uint8_t *ambe)
{
    /* An AMBE+2 tone frame at the lowest level (DmrTxVoice.c toneFrame()) */
    memset(ambe, 0, YSF_VD2_VOICE_BITS);
    for (int i = 0; i < 6; i++)
        ambe[i] = 1;
    for (int i = 0; i < 32; i++)
        ambe[12 + i] = (uint8_t)((7 >> (7 - (i % 8))) & 1);
}

void ysfTx_voiceFrame(struct ysfTxCall *c, const uint8_t *ambe, uint8_t *bits)
{
    uint8_t fn = (uint8_t)(c->fn % 8);
    c->fn = (fn + 1) % 8;
    fich(c, YSF_FI_COMMS, fn, bits);

    uint8_t d[10];
    if (fn == 0)
        memcpy(d, c->dest, 10);
    else if (fn == 1)
        memcpy(d, c->src, 10);
    else if (fn == 2 || fn == 3)
        memset(d, ' ', 10); /* Downlink, uplink: none */
    else
        memset(d, 0, 10);
    ysf_encodeVd2Data(d, bits);

    uint8_t quiet[YSF_VD2_VOICE_BITS];
    if (ambe == NULL)
        ysfTx_silence(quiet);
    for (unsigned k = 0; k < 5; k++)
        ysf_encodeVd2Voice(ambe ? &ambe[k * YSF_VD2_VOICE_BITS] : quiet, k,
                           bits);
}

static float rrc(float t)
{
    const float a = 0.2f;
    if (fabsf(t) < 1e-6f)
        return 1.0f - a + 4.0f * a / PI_F;
    if (fabsf(fabsf(t) - 1.0f / (4.0f * a)) < 1e-6f)
        return a / sqrtf(2.0f)
             * ((1.0f + 2.0f / PI_F) * sinf(PI_F / (4.0f * a))
                + (1.0f - 2.0f / PI_F) * cosf(PI_F / (4.0f * a)));
    return (sinf(PI_F * t * (1.0f - a))
            + 4.0f * a * t * cosf(PI_F * t * (1.0f + a)))
         / (PI_F * t * (1.0f - (4.0f * a * t) * (4.0f * a * t)));
}

void ysfMod_init(struct ysfMod *m, float outer)
{
    memset(m, 0, sizeof(*m));
    float dc = 0;
    for (int i = 0; i < YSF_MOD_TAPS; i++) {
        m->h[i] = rrc((float)(i - YSF_MOD_TAPS / 2) / YSF_MOD_SPS);
        if (i % YSF_MOD_SPS == 0)
            dc += m->h[i];
    }
    m->gain = outer / (3.0f * dc);
}

void ysfMod_period(struct ysfMod *m, const uint8_t *bits, int16_t *out)
{
    int8_t s[8 + YSF_MOD_SYMBOLS];

    memcpy(s, m->hist, 8);
    for (int k = 0; k < YSF_MOD_SYMBOLS; k++) {
        int8_t v = (bits[2 * k + 1] & 1) ? 3 : 1;
        s[8 + k] = (bits[2 * k] & 1) ? (int8_t)-v : v;
    }
    memcpy(m->hist, &s[YSF_MOD_SYMBOLS], 8);

    for (int n = 0; n < YSF_MOD_SAMPLES; n++) {
        int x = n + YSF_MOD_TAPS - 1;
        float y = 0;
        for (int i = x % YSF_MOD_SPS; i < YSF_MOD_TAPS; i += YSF_MOD_SPS)
            y += m->h[i] * (float)s[(x - i) / YSF_MOD_SPS];
        y *= m->gain;
        out[n] = (int16_t)(y > 32767.0f  ? 32767 :
                           y < -32768.0f ? -32768 :
                                           (int)y);
    }
}
