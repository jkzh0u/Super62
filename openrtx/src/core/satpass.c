/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/satpass.h"
#include "core/chlist.h"

#include <math.h>
#include <string.h>

#define DEGF 0.017453292519943f
#define C_KMS 299792.458f
#define EARTH_RATE 7.2921150e-5f /* rad/s */

unsigned sats_check(const void *block, size_t room)
{
    struct satsHeader h;
    if (block == NULL || room < sizeof(h))
        return 0;
    memcpy(&h, block, sizeof(h));
    if (memcmp(h.magic, "SATS", 4) != 0 || h.version != SATS_VERSION
        || h.count == 0 || h.count > SATS_MAX
        || h.size != sizeof(h) + h.count * sizeof(struct satRecord)
        || h.size > room
        || chlist_crc32((const uint8_t *)block + sizeof(h), h.size - sizeof(h))
               != h.crc)
        return 0;
    return h.count;
}

void sats_get(const void *block, unsigned i, struct satRecord *out)
{
    memcpy(out,
           (const uint8_t *)block + sizeof(struct satsHeader)
               + i * sizeof(*out),
           sizeof(*out));
    out->name[SAT_NAME_LEN - 1] = '\0';
}

double sats_newest(const void *block)
{
    struct satsHeader h;
    memcpy(&h, block, sizeof(h));
    double newest = 0;
    for (unsigned i = 0; i < h.count; i++) {
        struct satRecord r;
        sats_get(block, i, &r);
        if (r.el.epoch > newest)
            newest = r.el.epoch;
    }
    return newest;
}

void satPlace_set(struct satPlace *p, int32_t lat, int32_t lon,
                  int32_t altitude_m)
{
    const float phi = (float)lat * (DEGF * 1e-6f);
    const float lam = (float)lon * (DEGF * 1e-6f);
    const float e2 = 0.00669437999f, a = 6378.137f;
    const float h = (float)altitude_m * 0.001f;
    p->sinLat = sinf(phi);
    p->cosLat = cosf(phi);
    p->sinLon = sinf(lam);
    p->cosLon = cosf(lam);
    const float n = a / sqrtf(1.0f - e2 * p->sinLat * p->sinLat);
    p->ecef[0] = (n + h) * p->cosLat * p->cosLon;
    p->ecef[1] = (n + h) * p->cosLat * p->sinLon;
    p->ecef[2] = (n * (1.0f - e2) + h) * p->sinLat;
}

/** Greenwich's sidereal angle, rad; UT1 is taken to be UTC */
static float gmst(double t)
{
    const double d = (t - 946728000.0) / 86400.0; /* From J2000 */
    double deg = 280.46061837 + 360.98564736629 * d;
    deg -= 360.0 * floor(deg / 360.0);
    return (float)deg * DEGF;
}

bool satpass_look(const struct sgp4 *s, const struct sgp4Elements *e,
                  const struct satPlace *p, double unixTime,
                  struct satLook *out)
{
    float r[3], v[3];
    if (!sgp4_at(s, (unixTime - e->epoch) / 60.0, r, v))
        return false;

    /* TEME to turning with the Earth */
    const float th = gmst(unixTime);
    const float c = cosf(th), sn = sinf(th);
    const float x = c * r[0] + sn * r[1], y = -sn * r[0] + c * r[1];
    const float vx = c * v[0] + sn * v[1] + EARTH_RATE * y;
    const float vy = -sn * v[0] + c * v[1] - EARTH_RATE * x;

    const float dx = x - p->ecef[0], dy = y - p->ecef[1];
    const float dz = r[2] - p->ecef[2];
    const float east = -p->sinLon * dx + p->cosLon * dy;
    const float north = -p->sinLat * (p->cosLon * dx + p->sinLon * dy)
                      + p->cosLat * dz;
    const float up = p->cosLat * (p->cosLon * dx + p->sinLon * dy)
                   + p->sinLat * dz;
    const float range = sqrtf(dx * dx + dy * dy + dz * dz);
    float az = atan2f(east, north) / DEGF;
    if (az < 0)
        az += 360.0f;
    out->azimuth = az;
    out->elevation = asinf(up / range) / DEGF;
    out->range = range;
    out->rangeRate = (dx * vx + dy * vy + dz * v[2]) / range;
    return true;
}

/** hz moved by the part k of itself, to 10 Hz */
static uint32_t shifted(uint32_t hz, float k)
{
    const int32_t shift = (int32_t)lroundf((float)hz * k);
    return (uint32_t)((int32_t)hz + shift + 5) / 10 * 10;
}

uint32_t satpass_downlink(uint32_t hz, float rangeRate)
{
    return shifted(hz, -rangeRate / C_KMS);
}

uint32_t satpass_uplink(uint32_t hz, float rangeRate)
{
    return shifted(hz, rangeRate / (C_KMS - rangeRate));
}

/* ---- The next pass ---- */

enum { P_FIRST, P_SEEK, P_PASS, P_DONE };

#define STEP_PASS 20.0 /* s, while up */
#define NONE_AGAIN 3600 /* s, after none was found */

void satpass_start(struct satSearch *q, double now)
{
    memset(q, 0, sizeof(*q));
    q->start = q->t = now;
    q->bestEl = -90.0f;
}

/** Degrees up, -90 where the orbit cannot be worked out */
static float elevation(const struct sgp4 *s, const struct sgp4Elements *e,
                       const struct satPlace *p, double t, int *budget)
{
    struct satLook look;
    --*budget;
    return satpass_look(s, e, p, t, &look) ? look.elevation : -90.0f;
}

/** The time it crosses the horizon between two on either side, to 1 s */
static double crossing(const struct sgp4 *s, const struct sgp4Elements *e,
                       const struct satPlace *p, double down, double up,
                       int *budget)
{
    while (fabs(up - down) > 1.0) {
        const double mid = (up + down) / 2;
        if (elevation(s, e, p, mid, budget) > 0)
            up = mid;
        else
            down = mid;
    }
    return up;
}

bool satpass_step(struct satSearch *q, const struct sgp4 *s,
                  const struct sgp4Elements *e, const struct satPlace *p,
                  int budget)
{
    while (budget > 0 && q->phase != P_DONE) {
        const float el = elevation(s, e, p, q->t, &budget);
        switch (q->phase) {
            case P_FIRST:
                if (el > 0) {
                    /* Going on: back to where it rose */
                    double t = q->t;
                    int n = 0;
                    do
                        t -= STEP_PASS;
                    while (elevation(s, e, p, t, &budget) > 0 && ++n < 400);
                    q->pass.aos =
                        crossing(s, e, p, t, t + STEP_PASS, &budget);
                    q->best = q->t;
                    q->bestEl = el;
                    q->phase = P_PASS;
                    q->t = q->pass.aos;
                    break;
                }
                q->phase = P_SEEK;
                q->best = q->t;
                /* fallthrough */
            case P_SEEK:
                if (el > 0) {
                    /* It rose since the last look */
                    q->pass.aos = crossing(s, e, p, q->best, q->t, &budget);
                    q->best = q->t;
                    q->bestEl = el;
                    q->phase = P_PASS;
                    q->t += STEP_PASS;
                    break;
                }
                /* Far below the horizon it is minutes away from it */
                q->best = q->t;
                q->t += el < -25.0f ? 180.0 : 60.0;
                if (q->t > q->start + SATPASS_AHEAD)
                    q->phase = P_DONE, q->pass.los = q->start + NONE_AGAIN;
                break;
            default: /* P_PASS */
                if (el > q->bestEl) {
                    q->bestEl = el;
                    q->best = q->t;
                }
                if (el > 0 || q->t <= q->start) {
                    q->t += STEP_PASS;
                    if (q->t - q->pass.aos > SATPASS_AHEAD) {
                        q->phase = P_DONE, q->pass.aos = 0;
                        q->pass.los = q->start + NONE_AGAIN;
                    }
                    break;
                }
                q->pass.los =
                    crossing(s, e, p, q->t, q->t - STEP_PASS, &budget);

                /* The top, to a degree or so */
                const double mid = q->best;
                for (int k = -9; k <= 9; k++) {
                    const float x = elevation(s, e, p, mid + 2.0 * k, &budget);
                    if (x > q->bestEl)
                        q->bestEl = x;
                }
                q->pass.maxElevation = q->bestEl;
                q->phase = P_DONE;
                break;
        }
    }
    return q->phase == P_DONE;
}
