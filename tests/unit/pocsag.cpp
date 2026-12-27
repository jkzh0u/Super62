/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The receiver of pager messages: transmissions made here, at each speed,
 * either way up, off frequency, with noise and damage. With a file name, one
 * is written there as 48 kHz audio for the RT-950's emulator.
 */
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "core/lows_restore.h"
#include "protocols/POCSAG/Pocsag.h"

static int failed;
#define CHECK(x)                                   \
    do {                                           \
        if (!(x)) {                                \
            printf("line %d: %s\n", __LINE__, #x); \
            failed++;                              \
        }                                          \
    } while (0)

static std::mt19937 rng(1);
using Bits = std::vector<uint8_t>;

static uint32_t codeword(uint32_t data21)
{
    uint32_t r = data21 << 10;
    for (int i = 30; i >= 10; i--)
        if (r >> i & 1)
            r ^= 0x769u << (i - 10);
    const uint32_t w = (data21 << 10 | r) << 1;
    return w | (__builtin_popcount(w) & 1);
}

struct Page {
    uint32_t address;
    int function;
    std::string text;
    bool number;
};

static void put(Bits &b, uint32_t word)
{
    for (int i = 31; i >= 0; i--)
        b.push_back(word >> i & 1);
}

static Bits transmission(const std::vector<Page> &pages, int damage = 0)
{
    std::vector<uint32_t> words;
    for (const Page &p : pages) {
        while (words.size() % 16 / 2 != (p.address & 7))
            words.push_back(0x7A89C197);
        words.push_back(codeword(p.address >> 3 << 2 | p.function));
        Bits d;
        for (char c : p.text) {
            const char *set = "0123456789*U -)(";
            const int v = p.number ? (int)(strchr(set, c) - set) : c;
            for (int i = 0; i < (p.number ? 4 : 7); i++)
                d.push_back(v >> i & 1);
        }
        while (d.size() % 20)
            for (int i = 0; i < (p.number ? 4 : 1); i++)
                d.push_back(p.number ? 0xC >> i & 1 : 0);
        for (size_t i = 0; i < d.size(); i += 20) {
            uint32_t v = 1;
            for (int k = 0; k < 20; k++)
                v = v << 1 | d[i + k];
            words.push_back(codeword(v));
        }
    }
    do
        words.push_back(0x7A89C197);
    while (words.size() % 16);
    Bits b;
    for (int i = 0; i < 576; i++)
        b.push_back(!(i & 1));
    for (size_t i = 0; i < words.size(); i++) {
        if (i % 16 == 0)
            put(b, 0x7CD215D8);
        uint32_t w = words[i];
        for (int k = 0; k < damage; k++)
            w ^= 1u << (rng() % 16 + 16 * (k & 1));
        put(b, w);
    }
    return b;
}

/** 48 kHz: 4.5 kHz of deviation is `level`, smoothed as transmitters do */
static std::vector<float> audio(const Bits &b, double baud, float level,
                                float offset, float noise)
{
    /* An FM receiver's noise is in the highs */
    std::normal_distribution<float> white(0, 0.7071f);
    float before = 0;
    auto n = [&](std::mt19937 &g) {
        const float now = white(g), d = now - before;
        before = now;
        return d;
    };
    std::vector<float> out;
    float y = 0, z = 0;
    /* Before it noise with lows too, which the correction makes the louder */
    for (int i = 0; i < 24000; i++)
        out.push_back((n(rng) + white(rng)) * (noise > 0 ? 3000 : 0));
    for (double t = 0; t < (double)b.size(); t += baud / 48000) {
        y += ((b[(size_t)t] ? -level : level) - y) * 0.4f;
        z += (y - z) * 0.4f;
        out.push_back(z + offset + n(rng) * noise);
    }
    for (int i = 0; i < 24000; i++)
        out.push_back(n(rng) * (noise > 0 ? 3000 : 0));
    return out;
}

/** What the RT-950's board does to it: high-passes of 450 and 220 Hz */
static void board(std::vector<float> &a)
{
    const float P = 0.94278f, Q = 0.97161f;
    float x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    for (float &x : a) {
        const float y = (1 + P) / 2 * (x - x1) + P * y1;
        x1 = x;
        y1 = y;
        y2 = (1 + Q) / 2 * (y - x2) + Q * y2;
        x2 = y;
        x = y2;
    }
}

/** And the radio's correction */
static void correct(std::vector<float> &a)
{
    struct lowsRestore lows = {};
    for (size_t i = 0; i + 1440 <= a.size(); i += 1440) {
        int16_t s[1440];
        for (int k = 0; k < 1440; k++)
            s[k] = lowsRestore_clip(a[i + k]);
        const bool ok = lowsRestore_block(&lows, s, 1440);
        for (int k = 0; k < 1440; k++)
            a[i + k] = ok ? s[k] : 0;
    }
}

static std::vector<pocsagPage> receive(std::vector<float> a)
{
    board(a);
    correct(a);
    static struct pocsag p;
    std::vector<pocsagPage> got;
    pocsagPage page;
    pocsag_init(&p);
    for (size_t i = 0; i + 1 < a.size(); i += 2)
        if (pocsag_sample(&p, (a[i] + a[i + 1]) / 2, &page))
            got.push_back(page);
    return got;
}

static const std::vector<Page> pages = {
    { 1234567, 3, "Hello from the RT-950, this is a longer message: 73!",
      false },
    { 8, 0, "0123-456 789", true },
    { 2007664, 1, "", false },
    { 2007671, 3, "Club meeting tonight at 8 pm\x03", false },
};

static bool right(const std::vector<pocsagPage> &g, int baud)
{
    return g.size() == 4 && g[0].address == 1234567 && g[0].baud == baud
        && g[0].kind == POCSAG_LETTERS && pages[0].text == g[0].text
        && g[1].address == 8 && g[1].kind == POCSAG_NUMBER
        && pages[1].text == g[1].text && g[2].address == 2007664
        && g[2].function == 1 && g[2].kind == POCSAG_TONE
        && !strcmp(g[3].text, "Club meeting tonight at 8 pm") && !g[3].cut;
}

int main(int argc, char **argv)
{
    CHECK(codeword(0x7A89C197 >> 11) == 0x7A89C197);
    for (int i = 0; i < 20000; i++) {
        const uint32_t w = codeword(rng() & 0x1FFFFF);
        uint32_t v = w ^ (1u << rng() % 32) ^ (i & 1 ? 1u << rng() % 32 : 0);
        CHECK(pocsag_correct(&v) && v == w);
    }

    for (int baud : { 512, 1200, 2400 }) {
        for (float level : { 2400.0f, -2400.0f })
            CHECK(right(receive(audio(transmission(pages), baud, level, 0, 0)),
                        baud));
        CHECK(right(
            receive(audio(transmission(pages), baud * 1.001, 2400, 900, 1200)),
            baud));
        CHECK(right(receive(audio(transmission(pages, 2), baud, 2400, 0, 300)),
                    baud));
        const auto g =
            receive(audio(transmission(pages), baud, 2400, 300, 2400));
        CHECK(right(g, baud));
        for (const auto &p : g)
            printf("%d baud %u/%u %d %s%s\n", baud, (unsigned)p.address,
                   p.function, p.kind, p.text, p.cut ? " ..." : "");
    }

    /* A long one is cut; noise and damage make nothing up for long */
    const auto g =
        receive(audio(transmission({ { 99, 3, std::string(300, 'x'), false } }),
                      1200, 2400, 0, 0));
    CHECK(g.size() == 1 && g[0].cut && strlen(g[0].text) < POCSAG_TEXT
          && strlen(g[0].text) > 110);
    CHECK(receive(audio(Bits(1200 * 120, 0), 1200, 0, 0, 3000)).size() < 3);
    for (int i = 0; i < 60; i++)
        for (const auto &p :
             receive(audio(transmission(pages, 5 + i % 9), 2400, 2400, 0, 0)))
            CHECK(memchr(p.text, 0, sizeof(p.text)));

    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        for (const auto &[text, baud] :
             { std::pair<std::vector<Page>, int>{ pages, 1200 },
               { { { 1040, 3, "Storm warning for the coast until 21:00",
                     false } },
                 512 },
               { { { 200, 3, "Repeater DB0XYZ is back on the air", false } },
                 2400 } }) {
            auto a = audio(transmission(text), baud, 700, 0, 0);
            board(a);
            for (float v : a) {
                const int16_t s = (int16_t)v;
                fwrite(&s, 2, 1, f);
            }
        }
        fclose(f);
    }
    puts(failed ? "FAILED" : "passed");
    return failed != 0;
}
