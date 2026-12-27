/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The receiver of aircraft messages (ACARS) and the list of them: blocks made
 * here, with noise, off frequency and damaged, and noise alone.
 */
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "protocols/ACARS/Acars.h"
#include "protocols/ACARS/AcarsList.h"

static int failed;
#define CHECK(x)                                   \
    do {                                           \
        if (!(x)) {                                \
            printf("line %d: %s\n", __LINE__, #x); \
            failed++;                              \
        }                                          \
    } while (0)

static std::mt19937 rng(1);

struct Block {
    std::string reg = ".G-EUUA", label = "H1", text;
    char id = '1';
    bool more = false;
};

static uint8_t odd(uint8_t c)
{
    return (uint8_t)(c | (__builtin_parity(c) ? 0 : 0x80));
}

static std::vector<uint8_t> frame(const Block &b)
{
    std::string body = "2" + b.reg + "\x15" + b.label + b.id;
    if (!b.text.empty())
        body += "\x02" + b.text;
    body += b.more ? '\x17' : '\x03';
    std::vector<uint8_t> f;
    for (char c : body)
        f.push_back(odd((uint8_t)c));
    uint16_t crc = 0;
    for (uint8_t c : f) {
        crc ^= c;
        for (int i = 0; i < 8; i++)
            crc = (crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1;
    }
    std::vector<uint8_t> all(16, 0xff);
    for (char c : std::string("+*\x16\x16\x01"))
        all.push_back(odd((uint8_t)c));
    all.insert(all.end(), f.begin(), f.end());
    all.push_back((uint8_t)crc);
    all.push_back((uint8_t)(crc >> 8));
    all.push_back(0x7f);
    return all;
}

struct Air {
    float noise = 0;       /* rms, of an amplitude of 500 */
    float tone = 0;        /* Hz off */
    float ppm = 0;         /* Of the bit clock */
    std::vector<int> flip; /* Bits of the frame */
    float amp = 500;
};

static void send(std::vector<float> &out, const Block &b, const Air &a)
{
    std::normal_distribution<float> n(0, 1);
    const std::vector<uint8_t> bytes = frame(b);
    const double rate = 2400 * (1 + a.ppm * 1e-6);
    const size_t len = (size_t)(bytes.size() * 8 / rate * ACARS_RATE);
    double phase = 0;
    for (int i = 0; i < 2000; i++)
        out.push_back(a.noise * n(rng));
    std::vector<int> bits;
    for (uint8_t c : bytes)
        for (int i = 0; i < 8; i++)
            bits.push_back(c >> i & 1);
    for (int i : a.flip)
        bits[i] ^= 1;
    for (size_t i = 0; i < len; i++) {
        const size_t k = (size_t)(i * rate / ACARS_RATE);
        const int before = k ? bits[k - 1] : 1;
        const double hz = (bits[k] == before ? 2400 : 1200) + a.tone;
        phase += 2 * M_PI * hz / ACARS_RATE;
        out.push_back((float)(a.amp * sin(phase)) + a.noise * n(rng));
    }
    for (int i = 0; i < 2000; i++)
        out.push_back(a.noise * n(rng));
}

static std::vector<acarsMessage> receive(const std::vector<float> &x)
{
    static struct acars a;
    acars_init(&a);
    std::vector<acarsMessage> got;
    acarsMessage m;
    for (float v : x)
        if (acars_sample(&a, v, &m))
            got.push_back(m);
    return got;
}

static std::string words(size_t n)
{
    std::string s = "M12AXY0345";
    while (s.size() < n)
        s += "ARRIVING GATE A12 ";
    return s.substr(0, n);
}

static void blocks()
{
    for (size_t n : { 0, 10, 11, 60, 220 }) {
        Block b;
        b.text = words(n);
        for (float tone : { -50.0f, 0.0f, 50.0f }) {
            Air a;
            a.noise = 60;
            a.tone = tone;
            a.ppm = tone * 4;
            std::vector<float> x;
            send(x, b, a);
            const auto got = receive(x);
            CHECK(got.size() == 1);
            if (got.size() != 1)
                continue;
            CHECK(std::string(got[0].reg) == "G-EUUA");
            CHECK(std::string(got[0].label) == "H1");
            CHECK(std::string(got[0].text) == b.text);
            char flight[7];
            CHECK(acars_flight(&got[0], flight) == (n >= 10 ? 10 : 0));
            if (n >= 10)
                CHECK(std::string(flight) == "XY0345");
        }
    }
}

static void damaged()
{
    Block b;
    b.text = words(60);
    /* A bit of the text, two of them, one of the check sum */
    const int at = 8 * (16 + 5 + 20);
    const int crc = 8 * ((int)frame(b).size() - 3);
    const std::vector<std::vector<int>> flips = { { at },
                                                  { at, at + 83 },
                                                  { crc + 3 } };
    for (const auto &f : flips) {
        Air a;
        a.flip = f;
        std::vector<float> x;
        send(x, b, a);
        const auto got = receive(x);
        CHECK(got.size() == 1 && got[0].fixed == f.size()
              && std::string(got[0].text) == b.text);
    }
    /* Three: given up */
    Air a;
    a.flip = { at, at + 83, at + 165 };
    std::vector<float> x;
    send(x, b, a);
    CHECK(receive(x).empty());
}

static void noise()
{
    std::normal_distribution<float> n(0, 300);
    std::vector<float> x(ACARS_RATE * 120);
    for (float &v : x)
        v = n(rng);
    CHECK(receive(x).empty());
}

static acarsMessage message(const char *reg, const char *text, char block,
                            bool more)
{
    acarsMessage m = {};
    strcpy(m.reg, reg);
    strcpy(m.label, "H1");
    m.block = block;
    m.more = more;
    m.length = (uint8_t)strlen(text);
    strcpy(m.text, text);
    return m;
}

static void list()
{
    alignas(8) static uint8_t memory[3456];
    struct acarsList *l = (struct acarsList *)memory;
    acarsList_init(l, sizeof(memory));
    const char *text;

    acarsMessage a = message("N1", "M01AAB0001FIRST PART ", '1', true);
    acarsMessage b = message("N2", "M02AAB0002OTHER", '1', false);
    acarsMessage c = message("N1", "M01BAB0001AND THE REST", '2', false);
    acarsList_add(l, &a, 131550000, -70, 10);
    acarsList_add(l, &b, 131550000, -70, 11);
    acarsList_add(l, &c, 131550000, -80, 12);
    CHECK(l->count == 2);
    const struct acarsNote *n = acarsList_get(l, 0, &text);
    CHECK(n && std::string(n->reg) == "N1" && !n->more
          && std::string(text) == "FIRST PART AND THE REST"
          && std::string(n->flight) == "AB0001" && n->rssi == -80);
    /* Its last block again, then the other one again */
    acarsList_add(l, &c, 131550000, -70, 13);
    acarsList_add(l, &b, 131550000, -70, 14);
    n = acarsList_get(l, 0, &text);
    CHECK(l->count == 2 && std::string(n->reg) == "N2" && n->count == 2);
    /* Both blocks sent again: counted once, not doubled */
    acarsList_add(l, &a, 131550000, -70, 15);
    acarsList_add(l, &c, 131550000, -70, 16);
    n = acarsList_get(l, 0, &text);
    CHECK(l->count == 2 && n->count == 2
          && std::string(text) == "FIRST PART AND THE REST");

    /* The oldest make way, and nothing is written past the end */
    for (int i = 0; i < 500; i++) {
        char reg[8], body[220];
        snprintf(reg, sizeof(reg), "R%d", i % 40);
        const int len = (int)(rng() % 200);
        for (int k = 0; k < len; k++)
            body[k] = (char)('A' + (i + k) % 26);
        body[len] = '\0';
        acarsMessage m = message(reg, body, 'A', i % 3 == 0);
        acarsList_add(l, &m, 131550000, -70, 100 + i);
        CHECK(l->used <= l->room);
        n = acarsList_get(l, 0, &text);
        CHECK(n && std::string(n->reg) == reg
              && strlen(text) == n->length);
        unsigned sum = 0;
        for (unsigned k = 0; (n = acarsList_get(l, k, &text)) != NULL; k++)
            sum += n->size;
        CHECK(sum == l->used);
    }
}

int main()
{
    blocks();
    damaged();
    noise();
    list();
    printf("%s\n", failed ? "FAILED" : "passed");
    return failed ? 1 : 0;
}
