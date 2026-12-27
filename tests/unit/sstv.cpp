/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The receiver of SSTV pictures: one drawn here is sent in each mode, with
 * noise and by a clock that is off, and compared with what comes out. With
 * two names: the picture received (PPM), and the audio at 48 kHz for the
 * RT-950's emulator.
 */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "protocols/SSTV/Sstv.h"

static int failed;
#define CHECK(x)                                   \
    do {                                           \
        if (!(x)) {                                \
            printf("line %d: %s\n", __LINE__, #x); \
            failed++;                              \
        }                                          \
    } while (0)

static std::mt19937 rng(1);
static struct sstv rx;
static uint16_t shown[SSTV_WIDTH * SSTV_ROWS];

struct Colour {
    double r, g, b;
};

/** The picture, u and v from 0 to 1: a sky, a sun, hills and bars */
static Colour scene(double u, double v)
{
    if (v < 0.08)
        return (int)(u * 24) % 2 ? Colour{ 235, 235, 235 } :
                                   Colour{ 20, 20, 20 };
    if (hypot((u - 0.72) * 1.25, v - 0.33) < 0.12)
        return { 255, 214, 60 };
    if (v > 0.86) {
        static const Colour bars[] = { { 255, 255, 255 }, { 255, 255, 0 },
                                       { 0, 255, 255 },   { 0, 255, 0 },
                                       { 255, 0, 255 },   { 255, 0, 0 },
                                       { 0, 0, 255 },     { 0, 0, 0 } };
        return bars[(int)(u * 8) & 7];
    }
    if (v > 0.72 + 0.07 * sin(u * 5))
        return { 30, 95 + 40 * sin(u * 9), 45 };
    if (v > 0.62 + 0.12 * sin(u * 7 + 2))
        return { 70, 110, 130 };
    return { 70 + 150 * v, 120 + 130 * v, 235 };
}

struct Sender {
    double rate, clock, phase = 0, due = 0;
    std::vector<float> out = {};
    void tone(double ms, double hz)
    {
        for (due += ms * rate / 1000 * clock; due >= 1; due -= 1) {
            phase += 2 * M_PI * hz / rate;
            out.push_back((float)sin(phase));
        }
    }
    template <class F>
    void scan(double ms, int width, F f)
    {
        for (int x = 0; x < width; x++) {
            const double v = f((x + 0.5) / width);
            tone(ms / width, 1500 + 800 * fmin(fmax(v, 0), 255) / 255);
        }
    }
};

static double luma(Colour c)
{
    return 0.299 * c.r + 0.587 * c.g + 0.114 * c.b;
}

static void send(Sender &s, int code)
{
    s.tone(300, 1900);
    s.tone(10, 1200);
    s.tone(300, 1900);
    s.tone(30, 1200);
    for (int i = 0; i < 7; i++)
        s.tone(30, code >> i & 1 ? 1100 : 1300);
    s.tone(30, __builtin_popcount(code) & 1 ? 1100 : 1300);
    s.tone(30, 1200);

    const auto red = [](Colour c) { return c.r; };
    const auto green = [](Colour c) { return c.g; };
    const auto blue = [](Colour c) { return c.b; };
    const auto dr = [](Colour c) { return 128 + (c.r - luma(c)) / 1.402; };
    const auto db = [](Colour c) { return 128 + (c.b - luma(c)) / 1.772; };
    const auto part = [&](double ms, int w, double v, auto f) {
        s.scan(ms, w, [&](double u) { return f(scene(u, v)); });
    };
    if (code == 44 || code == 40) {
        const double c = code == 44 ? 146.432 : 73.216;
        for (int y = 0; y < 256; y++) {
            const double v = (y + 0.5) / 256;
            s.tone(4.862, 1200);
            s.tone(0.572, 1500);
            part(c, 320, v, green);
            s.tone(0.572, 1500);
            part(c, 320, v, blue);
            s.tone(0.572, 1500);
            part(c, 320, v, red);
            s.tone(0.572, 1500);
        }
    } else if (code == 60 || code == 56 || code == 76) {
        const double c = code == 60 ? 138.24 : code == 56 ? 88.064 : 345.6;
        s.tone(9, 1200);
        for (int y = 0; y < 256; y++) {
            const double v = (y + 0.5) / 256;
            s.tone(1.5, 1500);
            part(c, 320, v, green);
            s.tone(1.5, 1500);
            part(c, 320, v, blue);
            s.tone(9, 1200);
            s.tone(1.5, 1500);
            part(c, 320, v, red);
        }
    } else if (code == 8 || code == 12) {
        for (int y = 0; y < 240; y++) {
            const double v = (y + 0.5) / 240;
            s.tone(9, 1200);
            s.tone(3, 1500);
            part(code == 8 ? 88 : 138, 320, v, luma);
            if (code == 12 || !(y & 1)) {
                s.tone(4.5, 1500);
                s.tone(1.5, 1900);
                part(code == 8 ? 44 : 69, 320, v, dr);
            }
            if (code == 12 || y & 1) {
                s.tone(4.5, 2300);
                s.tone(1.5, 1900);
                part(code == 8 ? 44 : 69, 320, v, db);
            }
        }
    } else {
        const struct {
            int code, w, h;
            double part;
        } pd[] = { { 93, 320, 256, 91.52 },  { 99, 320, 256, 170.24 },
                   { 95, 640, 496, 121.6 },  { 98, 512, 400, 195.584 },
                   { 96, 640, 496, 183.04 }, { 97, 640, 496, 244.48 },
                   { 94, 800, 616, 228.8 } };
        for (const auto &m : pd)
            for (int y = 0; m.code == code && y < m.h; y += 2) {
                const double v = (y + 0.5) / m.h, v2 = (y + 1.5) / m.h;
                s.tone(20, 1200);
                s.tone(2.08, 1500);
                part(m.part, m.w, v, luma);
                part(m.part, m.w, v, dr);
                part(m.part, m.w, v, db);
                part(m.part, m.w, v2, luma);
            }
    }
}

static std::vector<float> make(int code, double clock, float noise)
{
    Sender s{ SSTV_RATE, clock };
    std::normal_distribution<float> n(0, 1);
    for (int i = 0; i < SSTV_RATE / 2; i++)
        s.out.push_back(0);
    send(s, code);
    for (int i = 0; i < SSTV_RATE; i++)
        s.out.push_back(0);
    for (float &v : s.out)
        v = v * 8000 + n(rng) * noise;
    return s.out;
}

/** @return the mean error of a colour, 0 to 255 */
static double compare()
{
    double sum = 0;
    for (int y = 0; y < rx.rows; y++)
        for (int x = 0; x < SSTV_WIDTH; x++) {
            const Colour c = scene((x + 0.5) / SSTV_WIDTH, (y + 0.5) / rx.rows);
            const uint16_t p = shown[y * SSTV_WIDTH + x];
            sum += fabs((p >> 11) * 8.2 - c.r)
                 + fabs((p >> 5 & 63) * 4.05 - c.g)
                 + fabs((p & 31) * 8.2 - c.b);
        }
    return sum / (3.0 * SSTV_WIDTH * rx.rows);
}

static void receive(const std::vector<float> &a)
{
    sstv_init(&rx, shown);
    for (float v : a)
        sstv_sample(&rx, v);
}

int main(int argc, char **argv)
{
    static const struct {
        int code;
        const char *name;
    } all[] = { { 44, "Martin 1" },  { 40, "Martin 2" },   { 60, "Scottie 1" },
                { 56, "Scottie 2" }, { 76, "Scottie DX" }, { 8, "Robot 36" },
                { 12, "Robot 72" },  { 93, "PD 50" },      { 99, "PD 90" },
                { 95, "PD 120" },    { 98, "PD 160" },     { 96, "PD 180" },
                { 97, "PD 240" },    { 94, "PD 290" } };
    for (const auto &m : all) {
        double e[3];
        int i = 0;
        for (const auto &[clock, noise] : { std::pair<double, float>{ 1, 0 },
                                            { 1.0003, 800 },
                                            { 0.9995, 2500 } }) {
            receive(make(m.code, clock, noise));
            CHECK(rx.name && !strcmp(rx.name, m.name) && !rx.broken
                  && rx.row == rx.rows && rx.state == SSTV_WAITING);
            e[i] = compare();
            CHECK(e[i] < (i == 2 ? 42 : 16));
            i++;
        }
        printf("%-10s %3d rows, off by %4.1f %4.1f %4.1f\n", m.name, rx.rows,
               e[0], e[1], e[2]);
        if (argc > 1 && m.code == atoi(argv[1])) {
            receive(make(m.code, 1.0003, 800));
            FILE *f = fopen(argv[2], "wb");
            fprintf(f, "P6 %d %d 255\n", SSTV_WIDTH, SSTV_ROWS);
            for (uint16_t p : shown) {
                fputc(p >> 11 << 3, f);
                fputc((p >> 5 & 63) << 2, f);
                fputc((p & 31) << 3, f);
            }
            fclose(f);
            if (argc > 3) {
                Sender s{ 48000, 1.0001 };
                s.out.assign(24000, 0);
                send(s, m.code);
                s.out.resize(s.out.size() + 48000, 0);
                f = fopen(argv[3], "wb");
                for (float v : s.out) {
                    const int16_t x = (int16_t)(v * 600);
                    fwrite(&x, 2, 1, f);
                }
                fclose(f);
            }
        }
    }

    /* One that stops, and one after it */
    auto a = make(8, 1, 100);
    a.resize(a.size() / 3);
    std::normal_distribution<float> n(0, 3000);
    for (int i = 0; i < SSTV_RATE * 6; i++)
        a.push_back(n(rng));
    receive(a);
    CHECK(rx.broken && rx.row > 50 && rx.row < 90 && rx.state == SSTV_WAITING);
    for (float v : make(12, 1, 100))
        sstv_sample(&rx, v);
    CHECK(!rx.broken && rx.row == 180 && compare() < 16);

    /* Noise is no picture */
    a.clear();
    for (int i = 0; i < SSTV_RATE * 300; i++)
        a.push_back(n(rng));
    receive(a);
    CHECK(rx.name == nullptr);
    puts(failed ? "FAILED" : "passed");
    return failed != 0;
}
