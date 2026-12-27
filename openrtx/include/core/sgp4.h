/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * SGP4 for near-earth satellites (periods under 225 minutes), from Hoots and
 * Roehrich, Spacetrack Report No. 3, as revised by Vallado et al. (2006),
 * with the WGS-72 constants two-line elements are made with. What grows with
 * time is added up in double, the rest is float (the FPU is single
 * precision): good to some tens of metres of the double version.
 */

#ifndef SGP4_H
#define SGP4_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Orbit elements as a two-line set gives them; angles in degrees */
struct sgp4Elements {
    double epoch;      /**< UTC, seconds since 1970 */
    double meanMotion; /**< Revolutions a day */
    float incl;
    float raan;
    float ecc;
    float argp;
    float meanAnomaly;
    float bstar; /**< Drag, 1 / earth radii */
};

/** Set up by sgp4_init(); not for the caller to read */
struct sgp4 {
    double mdot, no; /* What grows fast: rad a minute */
    float mo, argpo, nodeo, argpdot, nodedot;
    float ecco, inclo, bstar, sinio, cosio, ao, con41, x1mth2, x7thm1;
    float nodecf, cc1, cc4, cc5, t2cof, t3cof, t4cof, t5cof, d2, d3, d4;
    float eta, omgcof, xmcof, delmo, sinmao, aycof, xlcof;
    bool simple; /**< Low perigee: fewer drag terms */
};

/**
 * @return false for elements this cannot do: a deep space orbit (period of
 * 225 minutes or more), or nonsense.
 */
bool sgp4_init(struct sgp4 *s, const struct sgp4Elements *e);

/**
 * Where the satellite is, TEME frame.
 *
 * @param tsince: minutes from the elements' epoch.
 * @param r: position, km.
 * @param v: velocity, km/s; NULL if not wanted.
 * @return false if the orbit has decayed or the elements no longer hold.
 */
bool sgp4_at(const struct sgp4 *s, double tsince, float r[3], float v[3]);

#ifdef __cplusplus
}
#endif

#endif /* SGP4_H */
