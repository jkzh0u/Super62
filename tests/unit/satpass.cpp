/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Orbits and passes (core/sgp4.h, core/satpass.h): against two of the
 * verification cases published with Vallado et al., "Revisiting Spacetrack
 * Report #3" (AIAA 2006-6753; SGP4-VER.TLE, tcppver.out, WGS-72), against passes
 * found with Python's skyfield for scripts/rt950/satellites_example.txt, and
 * the block scripts/rt950/satellites.py makes of that file (SATS_IMAGE).
 */

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include "core/satpass.h"

struct Vector {
    double t; /* Minutes from the epoch */
    double r[3], v[3];
};

static void check(const struct sgp4Elements &e, const Vector *v, size_t n)
{
    struct sgp4 s;
    REQUIRE(sgp4_init(&s, &e));
    for (size_t i = 0; i < n; i++) {
        float r[3], vel[3];
        REQUIRE(sgp4_at(&s, v[i].t, r, vel));
        for (int k = 0; k < 3; k++) {
            CHECK(std::fabs(r[k] - v[i].r[k]) < 0.1);      /* km */
            CHECK(std::fabs(vel[k] - v[i].v[k]) < 0.0002); /* km/s */
        }
    }
}

TEST_CASE("SGP4 near earth verification cases", "[sat]")
{
    static const Vector v00005[] = {
        { 0,
          { 7022.465293, -1400.082968, 0.039952 },
          { 1.893841015, 6.405893759, 4.534807250 } },
        { 360,
          { -7154.031202, -3783.176825, -3536.194123 },
          { 4.741887409, -4.151817765, -2.093935425 } },
        { 4320,
          { -9060.473736, 4658.709525, 813.686732 },
          { -2.232832783, -4.110453490, -3.157345433 } },
    };
    static const Vector v06251[] = {
        { 0,
          { 3988.310227, 5498.966572, 0.900559 },
          { -3.290032738, 2.357652820, 6.496623475 } },
        { 1440,
          { -2777.146823, -5663.160317, -2462.548891 },
          { 4.915493146, 0.123328992, -5.896495091 } },
        { 2880,
          { 1159.278029, 5056.601755, 4353.494186 },
          { -5.968060341, -2.314790406, 4.230722669 } },
    };
    const struct sgp4Elements e00005 = {
        962131819.733568, 10.82419157,  34.2682f, 348.7242f,
        0.1859667f,       331.7664f,    19.3264f, 2.8098e-05f
    };
    const struct sgp4Elements e06251 = {
        1151264803.980096, 15.56387291, 58.0579f,  54.0425f,
        0.0030035f,        139.1568f,   221.1854f, 1.2808e-04f
    };
    check(e00005, v00005, 3);
    check(e06251, v06251, 3);
}

static std::vector<uint8_t> block()
{
    std::vector<uint8_t> b;
    FILE *f = std::fopen(SATS_IMAGE, "rb");
    REQUIRE(f != nullptr);
    int c;
    while ((c = std::fgetc(f)) != EOF)
        b.push_back((uint8_t)c);
    std::fclose(f);
    return b;
}

TEST_CASE("The block of orbits is read, a damaged one is not", "[sat]")
{
    std::vector<uint8_t> b = block();
    REQUIRE(sats_check(b.data(), b.size()) == 4);
    struct satRecord r;
    sats_get(b.data(), 0, &r);
    CHECK(std::strcmp(r.name, "EXAMPLE STATION") == 0);
    CHECK(r.number == 90001);
    CHECK(sats_check(b.data(), b.size() - 1) == 0);
    b[b.size() - 3] ^= 1;
    CHECK(sats_check(b.data(), b.size()) == 0);
}

/* The first pass that has not ended at now, as the screen finds it */
static struct satPass next(const std::vector<uint8_t> &b, unsigned i,
                           double lat, double lon, double now)
{
    struct satRecord r;
    sats_get(b.data(), i, &r);
    struct sgp4 s;
    REQUIRE(sgp4_init(&s, &r.el));
    struct satPlace p;
    satPlace_set(&p, (int32_t)(lat * 1e6), (int32_t)(lon * 1e6), 0);
    struct satSearch q;
    satpass_start(&q, now);
    int calls = 0;
    while (!satpass_step(&q, &s, &r.el, &p, 50))
        REQUIRE(++calls < 1000);
    return q.pass;
}

TEST_CASE("Passes agree with skyfield", "[sat]")
{
    const std::vector<uint8_t> b = block();
    const double now = 1798416000; /* 2026-12-28 00:00 UTC */

    /* Sydney: the station, hours from now */
    struct satPass p = next(b, 0, -33.87, 151.21, now);
    CHECK(std::fabs(p.aos - (now + 9137)) <= 3);
    CHECK(std::fabs(p.los - (now + 9708)) <= 3);
    CHECK(std::fabs(p.maxElevation - 14.9) < 0.3);

    /* Longyearbyen: a polar pass going on already */
    p = next(b, 3, 78.22, 15.65, now);
    CHECK(p.aos <= now);
    CHECK(std::fabs(p.los - (now + 833)) <= 3);
    CHECK(std::fabs(p.maxElevation - 31.9) < 0.3);

    /* and an orbit inclined too little to be seen from there */
    p = next(b, 0, 78.22, 15.65, now);
    CHECK(p.aos == 0);
    CHECK(p.los == now + 3600); /* When to look again */
}

TEST_CASE("Doppler is up while it comes closer", "[sat]")
{
    CHECK(satpass_downlink(437800000, -7.0f) > 437800000);
    CHECK(satpass_downlink(437800000, 7.0f) < 437800000);
    CHECK(satpass_uplink(145990000, -7.0f) < 145990000);
    CHECK(satpass_downlink(437800000, 0.0f) == 437800000);
}
