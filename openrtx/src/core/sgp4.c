/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/sgp4.h"

#include <math.h>
#include <string.h>

#define PI_D 3.14159265358979323846
#define TWOPI_D (2.0 * PI_D)
#define TWOPI_F 6.28318530718f
#define DEGF 0.017453292519943f

/* WGS-72 */
#define RE_KM 6378.135
#define XKE 0.07436691613317342 /* 60 / sqrt(RE_KM^3 / 398600.8) */
#define J2 0.001082616
#define J3 (-0.00000253881)
#define J4 (-0.00000165597)
#define J3OJ2 (J3 / J2)

static double wrap(double x)
{
    return x - TWOPI_D * floor(x / TWOPI_D);
}

static float wrapf(float x)
{
    return x - TWOPI_F * floorf(x / TWOPI_F);
}

/*
 * The setting up. Only what is multiplied by the time needs double: the mean
 * motion and the rates, each the mean motion and a small correction.
 */
bool sgp4_init(struct sgp4 *s, const struct sgp4Elements *e)
{
    memset(s, 0, sizeof(*s));
    if (!(e->meanMotion > 1440.0 / 225.0) || !(e->meanMotion < 20.0)
        || !(e->ecc >= 0.0f) || !(e->ecc < 0.9f))
        return false;

    const double nk = e->meanMotion * (TWOPI_D / 1440.0); /* rad a minute */
    const float j2 = (float)J2, j4 = (float)J4, j3oj2 = (float)J3OJ2;
    const float ecco = e->ecc;
    const float inclo = e->incl * DEGF;
    const float argpo = e->argp * DEGF;
    const float mo = e->meanAnomaly * DEGF;
    const float eccsq = ecco * ecco;
    const float omeosq = 1.0f - eccsq;
    const float rteosq = sqrtf(omeosq);
    const float cosio = cosf(inclo);
    const float sinio = sinf(inclo);
    const float cosio2 = cosio * cosio;

    /* Kozai's mean motion to Brouwer's */
    const float ak = powf((float)XKE / (float)nk, 2.0f / 3.0f);
    const float d1 = 0.75f * j2 * (3.0f * cosio2 - 1.0f)
                   / (rteosq * omeosq);
    float del = d1 / (ak * ak);
    const float adel = ak * (1.0f - del * del
                             - del * (1.0f / 3.0f + 134.0f * del * del / 81.0f));
    del = d1 / (adel * adel);
    const double no = nk - nk * (double)(del / (1.0f + del));
    const float n = (float)no;

    const float ao = powf((float)XKE / n, 2.0f / 3.0f);
    const float po = ao * omeosq;
    const float con42 = 1.0f - 5.0f * cosio2;
    const float con41 = -con42 - cosio2 - cosio2;
    const float posq = po * po;
    const float rp = ao * (1.0f - ecco);
    if (!(rp >= 1.0f))
        return false;

    s->simple = rp < 220.0f / (float)RE_KM + 1.0f;
    float sfour = 78.0f / (float)RE_KM + 1.0f;
    float qzms2t = (120.0f - 78.0f) / (float)RE_KM;
    const float perige = (rp - 1.0f) * (float)RE_KM;
    if (perige < 156.0f) {
        sfour = perige - 78.0f;
        if (perige < 98.0f)
            sfour = 20.0f;
        qzms2t = (120.0f - sfour) / (float)RE_KM;
        sfour = sfour / (float)RE_KM + 1.0f;
    }
    const float qzms24 = qzms2t * qzms2t * qzms2t * qzms2t;
    const float pinvsq = 1.0f / posq;
    const float tsi = 1.0f / (ao - sfour);
    const float eta = ao * ecco * tsi;
    const float etasq = eta * eta;
    const float eeta = ecco * eta;
    const float psisq = fabsf(1.0f - etasq);
    const float coef = qzms24 * tsi * tsi * tsi * tsi;
    const float coef1 = coef / (psisq * psisq * psisq * sqrtf(psisq));
    const float cc2 = coef1 * n
        * (ao * (1.0f + 1.5f * etasq + eeta * (4.0f + etasq))
           + 0.375f * j2 * tsi / psisq * con41
                 * (8.0f + 3.0f * etasq * (8.0f + etasq)));
    const float cc1 = e->bstar * cc2;
    float cc3 = 0.0f;
    if (ecco > 1.0e-4f)
        cc3 = -2.0f * coef * tsi * j3oj2 * n * sinio / ecco;
    const float x1mth2 = 1.0f - cosio2;
    s->cc4 = 2.0f * n * coef1 * ao * omeosq
        * (eta * (2.0f + 0.5f * etasq) + ecco * (0.5f + 2.0f * etasq)
           - j2 * tsi / (ao * psisq)
                 * (-3.0f * con41
                        * (1.0f - 2.0f * eeta + etasq * (1.5f - 0.5f * eeta))
                    + 0.75f * x1mth2 * (2.0f * etasq - eeta * (1.0f + etasq))
                          * cosf(2.0f * argpo)));
    s->cc5 = 2.0f * coef1 * ao * omeosq
        * (1.0f + 2.75f * (etasq + eeta) + eeta * etasq);
    const float cosio4 = cosio2 * cosio2;
    const float temp1 = 1.5f * j2 * pinvsq * n;
    const float temp2 = 0.5f * temp1 * j2 * pinvsq;
    const float temp3 = -0.46875f * j4 * pinvsq * pinvsq * n;
    s->mdot = no
            + (double)(0.5f * temp1 * rteosq * con41
                       + 0.0625f * temp2 * rteosq
                             * (13.0f - 78.0f * cosio2 + 137.0f * cosio4));
    s->argpdot = -0.5f * temp1 * con42
               + 0.0625f * temp2
                     * (7.0f - 114.0f * cosio2 + 395.0f * cosio4)
               + temp3 * (3.0f - 36.0f * cosio2 + 49.0f * cosio4);
    const float xhdot1 = -temp1 * cosio;
    s->nodedot = xhdot1
               + (0.5f * temp2 * (4.0f - 19.0f * cosio2)
                  + 2.0f * temp3 * (3.0f - 7.0f * cosio2))
                     * cosio;
    if (ecco > 1.0e-4f)
        s->xmcof = -2.0f / 3.0f * coef * e->bstar / eeta;
    const float lc = fabsf(cosio + 1.0f) > 1.5e-12f ? 1.0f + cosio : 1.5e-12f;
    const float delmo = 1.0f + eta * cosf(mo);

    s->mo = mo;
    s->argpo = argpo;
    s->nodeo = e->raan * DEGF;
    s->no = no;
    s->ecco = ecco;
    s->inclo = inclo;
    s->bstar = e->bstar;
    s->sinio = sinio;
    s->cosio = cosio;
    s->ao = ao;
    s->con41 = con41;
    s->x1mth2 = x1mth2;
    s->x7thm1 = 7.0f * cosio2 - 1.0f;
    s->nodecf = 3.5f * omeosq * xhdot1 * cc1;
    s->cc1 = cc1;
    s->t2cof = 1.5f * cc1;
    s->eta = eta;
    s->omgcof = e->bstar * cc3 * cosf(argpo);
    s->delmo = delmo * delmo * delmo;
    s->sinmao = sinf(mo);
    s->aycof = -0.5f * j3oj2 * sinio;
    s->xlcof = -0.25f * j3oj2 * sinio * (3.0f + 5.0f * cosio) / lc;

    if (!s->simple) {
        const float cc1sq = cc1 * cc1;
        const float d2 = 4.0f * ao * tsi * cc1sq;
        const float temp = d2 * tsi * cc1 / 3.0f;
        const float d3 = (17.0f * ao + sfour) * temp;
        const float d4 =
            0.5f * temp * ao * tsi * (221.0f * ao + 31.0f * sfour) * cc1;
        s->d2 = d2;
        s->d3 = d3;
        s->d4 = d4;
        s->t3cof = d2 + 2.0f * cc1sq;
        s->t4cof = 0.25f * (3.0f * d3 + cc1 * (12.0f * d2 + 10.0f * cc1sq));
        s->t5cof = 0.2f * (3.0f * d4 + 12.0f * cc1 * d3 + 6.0f * d2 * d2
                           + 15.0f * cc1sq * (2.0f * d2 + cc1sq));
    }
    return true;
}

bool sgp4_at(const struct sgp4 *s, double tsince, float r[3], float v[3])
{
    const float t = (float)tsince;
    const float t2 = t * t;

    /* Secular: gravity and drag */
    const double xmdf = s->mo + s->mdot * tsince;
    float argpm = s->argpo + s->argpdot * t;
    const float nodem = s->nodeo + s->nodedot * t + s->nodecf * t2;
    double mm = xmdf;
    float tempa = 1.0f - s->cc1 * t;
    float tempe = s->bstar * s->cc4 * t;
    float templ = s->t2cof * t2;

    if (!s->simple) {
        const float xm = (float)wrap(xmdf);
        const float delmtemp = 1.0f + s->eta * cosf(xm);
        const float temp = s->omgcof * t
                         + s->xmcof
                               * (delmtemp * delmtemp * delmtemp - s->delmo);
        mm = xmdf + temp;
        argpm -= temp;
        const float t3 = t2 * t;
        const float t4 = t3 * t;
        tempa -= s->d2 * t2 + s->d3 * t3 + s->d4 * t4;
        tempe += s->bstar * s->cc5 * (sinf((float)wrap(mm)) - s->sinmao);
        templ += s->t3cof * t3 + t4 * (s->t4cof + t * s->t5cof);
    }

    const float am = s->ao * tempa * tempa;
    const float nm = (float)XKE / (am * sqrtf(am));
    float em = s->ecco - tempe;
    if (em >= 1.0f || em < -0.001f || !(am > 0.95f))
        return false;
    if (em < 1.0e-6f)
        em = 1.0e-6f;

    mm += s->no * (double)templ;
    const float node = wrapf(nodem);
    const float argp = wrapf(argpm);
    const float xlm = (float)wrap(mm + (double)(argpm + nodem));
    const float m = wrapf(xlm - argp - node);

    /* Long period */
    const float axnl = em * cosf(argp);
    float temp = 1.0f / (am * (1.0f - em * em));
    const float aynl = em * sinf(argp) + temp * s->aycof;
    const float xl = m + argp + node + temp * s->xlcof * axnl;

    /* Kepler's equation */
    const float u = wrapf(xl - node);
    float eo1 = u;
    float sineo1 = 0, coseo1 = 0;
    for (int i = 0; i < 10; i++) {
        sineo1 = sinf(eo1);
        coseo1 = cosf(eo1);
        float step = (u - aynl * coseo1 + axnl * sineo1 - eo1)
                   / (1.0f - coseo1 * axnl - sineo1 * aynl);
        if (fabsf(step) >= 0.95f)
            step = step > 0 ? 0.95f : -0.95f;
        eo1 += step;
        if (fabsf(step) < 2.0e-6f)
            break;
    }
    sineo1 = sinf(eo1);
    coseo1 = cosf(eo1);

    /* Short period */
    const float ecose = axnl * coseo1 + aynl * sineo1;
    const float esine = axnl * sineo1 - aynl * coseo1;
    const float el2 = axnl * axnl + aynl * aynl;
    const float pl = am * (1.0f - el2);
    if (!(pl > 0.0f))
        return false;
    const float rl = am * (1.0f - ecose);
    const float rdotl = sqrtf(am) * esine / rl;
    const float rvdotl = sqrtf(pl) / rl;
    const float betal = sqrtf(1.0f - el2);
    temp = esine / (1.0f + betal);
    const float sinu = am / rl * (sineo1 - aynl - axnl * temp);
    const float cosu = am / rl * (coseo1 - axnl + aynl * temp);
    const float sin2u = (cosu + cosu) * sinu;
    const float cos2u = 1.0f - 2.0f * sinu * sinu;
    temp = 1.0f / pl;
    const float temp1 = 0.5f * (float)J2 * temp;
    const float temp2 = temp1 * temp;

    const float mrt = rl * (1.0f - 1.5f * temp2 * betal * s->con41)
                    + 0.5f * temp1 * s->x1mth2 * cos2u;
    const float su = atan2f(sinu, cosu) - 0.25f * temp2 * s->x7thm1 * sin2u;
    const float xnode = node + 1.5f * temp2 * s->cosio * sin2u;
    const float xinc = s->inclo + 1.5f * temp2 * s->cosio * s->sinio * cos2u;
    const float mvt = rdotl
                    - nm * temp1 * s->x1mth2 * sin2u / (float)XKE;
    const float rvdot = rvdotl
                      + nm * temp1 * (s->x1mth2 * cos2u + 1.5f * s->con41)
                            / (float)XKE;
    if (mrt < 1.0f)
        return false;

    const float sinsu = sinf(su), cossu = cosf(su);
    const float snod = sinf(xnode), cnod = cosf(xnode);
    const float sini = sinf(xinc), cosi = cosf(xinc);
    const float xmx = -snod * cosi, xmy = cnod * cosi;
    const float ux[3] = { xmx * sinsu + cnod * cossu,
                          xmy * sinsu + snod * cossu, sini * sinsu };

    const float rkm = mrt * (float)RE_KM;
    for (int i = 0; i < 3; i++)
        r[i] = rkm * ux[i];
    if (v != NULL) {
        const float vx[3] = { xmx * cossu - cnod * sinsu,
                              xmy * cossu - snod * sinsu, sini * cossu };
        const float kms = (float)(RE_KM * XKE / 60.0);
        for (int i = 0; i < 3; i++)
            v[i] = (mvt * ux[i] + rvdot * vx[i]) * kms;
    }
    return true;
}
