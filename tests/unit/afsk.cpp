/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The receivers of weather alerts (SAME) and APRS: audio made here, with
 * noise, tones of different strength and damage, and random frames.
 */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "protocols/AFSK/Aprs.h"
#include "protocols/AFSK/Same.h"

static int failed;
#define CHECK(x)                                           \
    do {                                                   \
        if (!(x)) {                                        \
            printf("line %d: %s\n", __LINE__, #x);         \
            failed++;                                      \
        }                                                  \
    } while (0)

static std::mt19937 rng(1);
using Audio = std::vector<float>;

struct Fsk {
    Audio out;
    double phase = 0, due = 0;
    void bit(bool mark, double baud, double m, double s, float weak = 1)
    {
        for (due += AFSK_RATE / baud; due >= 1; due -= 1) {
            phase += 2 * M_PI * (mark ? m : s) / AFSK_RATE;
            out.push_back((float)sin(phase) * (mark ? 1 : weak));
        }
    }
    void quiet(double seconds)
    {
        out.insert(out.end(), (size_t)(seconds * AFSK_RATE), 0.0f);
    }
};

static void burst(Fsk &f, const std::string &text)
{
    const std::string all = std::string(16, '\xAB') + text;
    for (unsigned char c : all)
        for (int i = 0; i < 8; i++)
            f.bit(c >> i & 1, 520.8333, 2083.333, 1562.5);
}

static Audio noisy(const Audio &a, float sigma)
{
    std::normal_distribution<float> n(0, sigma);
    Audio b(a);
    for (float &v : b)
        v = (v + n(rng)) * 3000;
    return b;
}

static const char HEADER[] = "ZCZC-WXR-TOR-048113-048000+0045-3592150-KFWD/NWS-";

static int alerts(const Audio &a, sameAlert *last, int *ends = nullptr)
{
    static struct same s;
    same_init(&s);
    int n = 0;
    sameAlert got;
    for (float v : a) {
        const sameResult r = same_sample(&s, v, &got);
        if (r == SAME_ALERT) {
            *last = got;
            n++;
        }
        if (r == SAME_END && ends != nullptr)
            (*ends)++;
    }
    return n;
}

static void testSame()
{
    sameAlert a;
    int ends = 0;
    Fsk f;
    f.quiet(0.3);
    for (int i = 0; i < 3; i++, f.quiet(1))
        burst(f, HEADER);
    f.quiet(4);
    for (int i = 0; i < 3; i++, f.quiet(1))
        burst(f, "NNNN");
    f.quiet(4);
    CHECK(alerts(noisy(f.out, 0.3f), &a, &ends) == 1 && ends == 1);
    CHECK(!strcmp(a.event, "TOR") && !strcmp(a.origin, "WXR") && !a.unsure);
    CHECK(a.areas == 2 && a.area[0] == 48113 && a.minutes == 45);
    CHECK(a.day == 359 && a.hour == 21 && a.minute == 50);
    CHECK(!strcmp(a.station, "KFWD/NWS"));
    char t[16];
    same_area(t, sizeof(t), &a, 0);
    CHECK(!strcmp(t, "TX 113"));
    same_area(t, sizeof(t), &a, 1);
    CHECK(!strcmp(t, "All TX"));

    /* A test without speech, twice: each part a second after the other */
    Fsk q;
    for (int i = 0; i < 12; i++, q.quiet(1))
        burst(q, i / 3 % 2 ? "NNNN" : HEADER);
    ends = 0;
    CHECK(alerts(noisy(q.out, 0.2f), &a, &ends) == 2 && ends == 2);

    /* A different character wrong in each: two of three have it right */
    Fsk g;
    for (int i = 0; i < 3; i++, g.quiet(1)) {
        std::string h(HEADER);
        h[14 + 2 * (size_t)i] = '9';
        burst(g, h);
    }
    g.quiet(4);
    CHECK(alerts(noisy(g.out, 0.1f), &a) == 1 && a.area[0] == 48113);

    /* Heard once */
    Fsk h;
    burst(h, HEADER);
    h.quiet(4);
    CHECK(alerts(noisy(h.out, 0.1f), &a) == 1 && a.unsure);

    /* All the areas there can be */
    Fsk l;
    std::string longest = "ZCZC-CIV-CEM";
    for (int i = 0; i < SAME_AREAS; i++)
        longest += "-012086";
    longest += "+0600-0010000-WXYZ/TV -";
    for (int i = 0; i < 2; i++, l.quiet(1))
        burst(l, longest);
    l.quiet(4);
    CHECK(alerts(noisy(l.out, 0.1f), &a) == 1 && a.areas == SAME_AREAS);

    /* Nothing in noise */
    CHECK(alerts(noisy(Audio(AFSK_RATE * 120, 0.0f), 1), &a) == 0);
    for (int i = 0; i < 200000; i++) {
        std::string r(HEADER);
        for (int k = (int)(rng() % 4); k >= 0; k--)
            r[rng() % r.size()] = (char)(rng() % 95 + 32);
        r.resize(rng() % (r.size() + 1));
        same_parse(r.c_str(), r.size(), &a);
    }
}

static std::string address(std::string call, int number, bool last, bool sent)
{
    call.resize(6, ' ');
    for (char &c : call)
        c = (char)(c << 1);
    return call + (char)(0x60 | number << 1 | (last ? 1 : 0) | (sent ? 0x80 : 0));
}

static std::string frame(const std::string &to, const std::string &info)
{
    return address(to, 0, false, false) + address("N0CALL", 9, false, false)
         + address("WIDE1", 1, true, true) + "\x03\xF0" + info;
}

static void packet(Fsk &f, const std::string &data, float weak)
{
    uint16_t crc = 0xFFFF;
    for (unsigned char c : data)
        for (int i = 0; i < 8; i++) {
            const bool x = (crc ^ c >> i) & 1;
            crc = (uint16_t)(crc >> 1 ^ (x ? 0x8408 : 0));
        }
    crc = (uint16_t)~crc;
    const std::string all = data + (char)(crc & 255) + (char)(crc >> 8);
    static bool level;
    auto put = [&](bool bit) {
        level ^= !bit;
        f.bit(level, 1200, 1200, 2200, weak);
    };
    auto flags = [&](int n) {
        while (n--)
            for (int i = 0; i < 8; i++)
                put(0x7E >> i & 1);
    };
    flags(30);
    int ones = 0;
    for (unsigned char c : all)
        for (int i = 0; i < 8; i++) {
            const bool b = c >> i & 1;
            put(b);
            ones = b ? ones + 1 : 0;
            if (ones == 5) {
                put(false);
                ones = 0;
            }
        }
    flags(2);
}

static int packets(const Audio &a, aprsPacket *p)
{
    static struct aprs s;
    aprs_init(&s);
    int n = 0;
    for (float v : a)
        n += aprs_sample(&s, v, p);
    return n;
}

static bool near(int32_t a, int32_t b)
{
    return abs(a - b) < 40;
}

static void testAprs()
{
    aprsPacket p;
    const std::string plain = "!4903.50N/07201.75W>088/036Hi there";
    for (float weak : { 0.4f, 0.7f, 1.0f, 1.8f }) {
        Fsk f;
        for (int i = 0; i < 10; i++, f.quiet(0.4))
            packet(f, frame("APRS", plain), weak);
        const int n = packets(noisy(f.out, 0.15f), &p);
        printf("high tone x %.1f: %d of 10\n", weak, n);
        CHECK(n >= 9);
    }
    CHECK(!strcmp(p.call, "N0CALL-9") && !strcmp(p.via, "WIDE1-1"));
    CHECK(near(p.latitude, 49058333) && near(p.longitude, -72029166));
    CHECK(p.moving && p.course == 88 && p.speed == 67);
    CHECK(!strcmp(p.text, "Hi there") && !strcmp(aprs_symbol(p.symbol), "Car"));

    auto parse = [&](const std::string &to, const std::string &info) {
        const std::string f = frame(to, info);
        return aprs_parse((const uint8_t *)f.data(), f.size(), &p);
    };
    /* The examples of the protocol reference, chapters 9 and 10 */
    CHECK(parse("APRS", "=/5L!!<*e7>7P["));
    CHECK(near(p.latitude, 49500000) && near(p.longitude, -72750000));
    CHECK(p.course == 88 && p.speed == 67);
    CHECK(parse("S32U6T", "`(_fn\"Oj/"));
    CHECK(near(p.latitude, 33427333) && near(p.longitude, -12129000));
    CHECK(p.speed == 37 && p.course == 251);
    CHECK(parse("APRS", ":WU2Z     :Testing{003") && p.kind == APRS_MESSAGE);
    CHECK(!strcmp(p.to, "WU2Z") && !strcmp(p.text, "Testing"));
    CHECK(parse("APRS", "@092345z4903.50N/07201.75W_220/004g005t-07"));
    CHECK(p.kind == APRS_WEATHER && p.measured && p.celsius == -22);
    CHECK(parse("APRS", "}AB1CD-7>APRS,TCPIP:>On the air"));
    CHECK(!strcmp(p.call, "AB1CD-7") && !strcmp(p.text, "On the air"));

    uint16_t bearing;
    const uint32_t d =
        aprs_distance(51507400, -127800, 48856600, 2352200, &bearing);
    CHECK(d > 342000 && d < 345000 && bearing == 148);
    CHECK(aprs_distance(0, 179999000, 0, -179999000, &bearing) < 230
          && bearing == 90);

    CHECK(packets(noisy(Audio(AFSK_RATE * 120, 0.0f), 1), &p) == 0);
    /* Whatever is in a frame */
    for (int i = 0; i < 300000; i++) {
        std::string f = frame("S32U6T", plain);
        const size_t kinds = strlen("!=/@`';):>}T");
        f[23] = "!=/@`';):>}T"[rng() % kinds];
        for (int k = (int)(rng() % 12); k > 0; k--)
            f[rng() % f.size()] = (char)rng();
        f.resize(rng() % (f.size() + 1));
        std::vector<uint8_t> exact(f.begin(), f.end());
        if (aprs_parse(exact.data(), exact.size(), &p))
            CHECK(memchr(p.text, 0, sizeof(p.text)) && strlen(p.call) < 10);
    }
}

int main()
{
    testSame();
    testAprs();
    puts(failed ? "FAILED" : "passed");
    return failed != 0;
}
