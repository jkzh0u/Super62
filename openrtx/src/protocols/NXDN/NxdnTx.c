/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <string.h>
#include "protocols/DMR/DmrTx.h"
#include "protocols/NXDN/NxdnTx.h"

/* LICHs of a conventional call from a mobile (direction inbound) */
#define LICH_HEADER \
    ((NXDN_RFCT_RDCH << 6) | (NXDN_FCT_SACCH_NS << 4) | (NXDN_STEAL_FACCH << 2))
#define LICH_VOICE \
    ((NXDN_RFCT_RDCH << 6) | (NXDN_FCT_SACCH_SS << 4) | (NXDN_STEAL_NONE << 2))
#define LICH_FACCH \
    ((NXDN_RFCT_RDCH << 6) | (NXDN_FCT_SACCH_SS << 4) | (NXDN_STEAL_FACCH << 2))

/** A VCALL or TX_REL message, 10 bytes, as the receiver reads them */
static void message(uint8_t type, const struct nxdnTxCall *c, uint8_t msg[10])
{
    memset(msg, 0, 10);
    msg[0] = type;
    /* Call type: group conference (1) or individual (4); the voice call
     * option (TS 1-A 6.5.13): half duplex, transmission mode 0 for 4800
     * bit/s, 2 for 9600 with the half rate vocoder. TX_REL has none */
    msg[2] = c->group ? 0x20 : 0x80;
    if (type == NXDN_MSG_VCALL && c->rate96)
        msg[2] |= 2;
    msg[3] = (uint8_t)(c->src >> 8);
    msg[4] = (uint8_t)c->src;
    msg[5] = (uint8_t)(c->dst >> 8);
    msg[6] = (uint8_t)c->dst;
}

/** A SACCH: structure, RAN, and 18 bits of msg's (part 0 to 3), or none */
static void sacch(uint8_t structure, uint8_t ran, const uint8_t *msg,
                  unsigned part, uint8_t out[4])
{
    memset(out, 0, 4);
    out[0] = (uint8_t)((structure << 6) | (ran & 0x3f));
    if (msg == NULL)
        return;
    for (unsigned i = 0; i < 18; i++) {
        unsigned o = 18 * part + i, p = 8 + i;
        if ((msg[o / 8] >> (7 - o % 8)) & 1)
            out[p / 8] |= (uint8_t)(0x80 >> (p % 8));
    }
}

/** The SACCH of a superframe's part: its quarter of the VCALL */
static void quarter(const struct nxdnTxCall *c, const uint8_t vcall[10],
                    unsigned part, uint8_t out[4])
{
    static const uint8_t sr[4] = { NXDN_SR_1_4, NXDN_SR_2_4, NXDN_SR_3_4,
                                   NXDN_SR_4_4 };
    sacch(sr[part & 3], c->ran, vcall, part & 3, out);
}

/** A frame with a message in both FACCH1 */
static void facchFrame(uint8_t bits[384], uint8_t lich, const uint8_t s[4],
                       const uint8_t msg[10])
{
    memset(bits, 0, 384);
    nxdn_putFsw(bits);
    nxdn_putLich(bits, lich);
    nxdn_putSacch(bits, s);
    nxdn_putFacch1(bits, NXDN_PAYLOAD_AT, msg);
    nxdn_putFacch1(bits, NXDN_PAYLOAD_AT + NXDN_FACCH1_BITS, msg);
    nxdn_scramble(bits);
}

/** One outside the superframes, an IDLE message in its SACCH (as MMDVMHost
 * sends them) */
static void singleFrame(uint8_t bits[384], uint8_t ran, const uint8_t msg[10])
{
    static const uint8_t idle[3] = { NXDN_MSG_IDLE, 0, 0 };
    uint8_t s[4];
    sacch(NXDN_SR_SINGLE, ran, idle, 0, s);
    facchFrame(bits, LICH_HEADER, s, msg);
}

void nxdnTx_headerFrame(uint8_t bits[384], const struct nxdnTxCall *c)
{
    uint8_t msg[10];
    message(NXDN_MSG_VCALL, c, msg);
    singleFrame(bits, c->ran, msg);
}

void nxdnTx_endFrame(uint8_t bits[384], const struct nxdnTxCall *c)
{
    uint8_t msg[10];
    message(NXDN_MSG_TX_REL, c, msg);
    singleFrame(bits, c->ran, msg);
}

void nxdnTx_facchFrame(uint8_t bits[384], const struct nxdnTxCall *c,
                       unsigned part)
{
    uint8_t msg[10], s[4];
    message(NXDN_MSG_VCALL, c, msg);
    quarter(c, msg, part, s);
    facchFrame(bits, LICH_FACCH, s, msg);
}

void nxdnTx_voiceFrame(uint8_t bits[384], const struct nxdnTxCall *c,
                       unsigned part, const uint8_t *vch)
{
    uint8_t msg[10], s[4];
    message(NXDN_MSG_VCALL, c, msg);
    memset(bits, 0, 384);
    nxdn_putFsw(bits);
    nxdn_putLich(bits, LICH_VOICE);
    quarter(c, msg, part, s);
    nxdn_putSacch(bits, s);
    memcpy(&bits[NXDN_PAYLOAD_AT], vch, NXDN_TX_VOICE_FRAMES * NXDN_VCH_BITS);
    nxdn_scramble(bits);
}

void nxdnTx_silence(uint8_t *vch)
{
    /* DMR's silence frame: the same AMBE+2 frame, laid out the same way */
    uint8_t three[216];
    dmrTx_silence(three);
    for (unsigned i = 0; i < NXDN_TX_VOICE_FRAMES; i++)
        memcpy(&vch[i * NXDN_VCH_BITS], three, NXDN_VCH_BITS);
}

/** Bytes of dibits into bits, one per byte */
static void putBytes(uint8_t *bits, const uint8_t *bytes, unsigned n)
{
    for (unsigned i = 0; i < 8 * n; i++)
        bits[i] = (uint8_t)((bytes[i / 8] >> (7 - i % 8)) & 1);
}

void nxdnTx_idle(uint8_t bits[NXDN_TX_PAD_BITS])
{
    static const uint8_t idle = 0x5F; /* +3 +3 -3 -3 */
    for (unsigned i = 0; i < NXDN_TX_PAD_BITS / 8; i++)
        putBytes(&bits[8 * i], &idle, 1);
}

void nxdnTx_preamble(uint8_t bits[NXDN_TX_PAD_BITS])
{
    static const uint8_t preamble[3] = { 0x57, 0x75, 0xFD };
    nxdnTx_idle(bits);
    putBytes(&bits[NXDN_TX_PAD_BITS - 24], preamble, 3);
}

#define PI_F 3.14159265f
#define ALPHA 0.2f

/** Root raised cosine pulse at t symbols */
static float rrc(float t)
{
    const float a = ALPHA;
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

/*
 * The transmit pulse (NXDN TS 1-A 3.4): the root raised cosine H(f) times
 * P(f) = sin(pi f T) / (pi f T), the spectrum of a symbol held for its
 * period; in time, the root raised cosine averaged over one symbol. The
 * receivers take it through H(f) times the inverse sinc (MMDVM, dsd-neo):
 * together a raised cosine, no intersymbol interference. Without P(f),
 * their inverse sinc lifts the band edge by up to 6 dB.
 */
#define PULSE_STEPS 32

static float pulse(float t)
{
    float sum = 0;
    for (int k = 0; k < PULSE_STEPS; k++)
        sum += rrc(t - 0.5f + ((float)k + 0.5f) / PULSE_STEPS);
    return sum / PULSE_STEPS;
}

void nxdnMod_init(struct nxdnMod *m, float outer, bool rate96)
{
    memset(m, 0, sizeof(*m));
    m->sps = rate96 ? NXDN_MOD_SPS / 2 : NXDN_MOD_SPS;
    const int taps = 8 * m->sps + 1;
    /* A sustained symbol's deviation: its mean over a symbol, what any
     * receive filter passes (the pulse is not Nyquist: its samples a
     * symbol apart sum to about 2% more) */
    float dc = 0;
    for (int i = 0; i < taps; i++) {
        m->h[i] = pulse((float)(i - taps / 2) / m->sps);
        dc += m->h[i];
    }
    m->gain = outer / (3.0f * dc / m->sps);
}

/** A dibit to its symbol: 01 +3, 00 +1, 10 -1, 11 -3 */
static int8_t symbol(uint8_t hi, uint8_t lo)
{
    int8_t v = lo ? 3 : 1;
    return hi ? (int8_t)-v : v;
}

void nxdnMod_period(struct nxdnMod *m, const uint8_t *bits, int16_t *out)
{
    int8_t s[8 + 2 * NXDN_MOD_SYMBOLS];
    const int sps = m->sps, taps = 8 * sps + 1;
    const int symbols = NXDN_MOD_SAMPLES / sps;

    memcpy(s, m->hist, 8);
    for (int k = 0; k < symbols; k++)
        s[8 + k] = symbol(bits[2 * k] & 1, bits[2 * k + 1] & 1);
    memcpy(m->hist, &s[symbols], 8);

    /* Symbols as impulses every sps samples through the filter, 4 symbols
     * late (the filter's half length) */
    for (int n = 0; n < NXDN_MOD_SAMPLES; n++) {
        int x = n + taps - 1;
        float y = 0;
        for (int i = x % sps; i < taps; i += sps)
            y += m->h[i] * (float)s[(x - i) / sps];
        y *= m->gain;
        out[n] = (int16_t)(y > 32767.0f  ? 32767 :
                           y < -32768.0f ? -32768 :
                                           (int)y);
    }
}
