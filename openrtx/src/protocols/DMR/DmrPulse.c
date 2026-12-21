/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <math.h>
#include <string.h>
#include "protocols/DMR/DmrPulse.h"

/** Samples at 48 kHz to microseconds, rounded */
static int32_t samplesToUs(int32_t n)
{
    return (n * 1000 + 24) / 48;
}

void dmrPulse_times(struct dmrPulseTimes *t, int32_t offsetUs,
                    uint32_t guardUs)
{
    if (guardUs > DMR_PULSE_GUARD_MAX_US)
        guardUs = DMR_PULSE_GUARD_MAX_US;
    int32_t g = (int32_t)guardUs;
    t->onUs = samplesToUs(DMR_PULSE_FIRST_EDGE_SAMPLE) - g + offsetUs;
    t->offUs = samplesToUs(DMR_PULSE_FIRST_EDGE_SAMPLE
                           + DMR_PULSE_BURST_SAMPLES)
             + g + offsetUs;
}

void dmrPulseStats_reset(struct dmrPulseStats *s)
{
    memset(s, 0, sizeof(*s));
}

void dmrPulseStats_add(struct dmrPulseStats *s, int on, int32_t relUs,
                       uint32_t lateUs, uint32_t durUs)
{
    uint32_t *n = on ? &s->ons : &s->offs;
    int32_t *lo = on ? &s->onMin : &s->offMin;
    int32_t *hi = on ? &s->onMax : &s->offMax;
    if (*n == 0 || relUs < *lo)
        *lo = relUs;
    if (*n == 0 || relUs > *hi)
        *hi = relUs;
    (*n)++;
    s->switches++;
    if (lateUs > DMR_PULSE_LATE_US)
        s->late++;
    if (lateUs > s->lateMax)
        s->lateMax = lateUs;
    if (durUs > s->durMax)
        s->durMax = durUs;
}

void dmrPulseStats_addBias(struct dmrPulseStats *s, uint32_t lateUs,
                           uint32_t durUs)
{
    s->biases++;
    if (lateUs > DMR_PULSE_LATE_US)
        s->biasLate++;
    if (durUs > s->biasDurMax)
        s->biasDurMax = durUs;
}

uint8_t dmrPulse_rampLevel(unsigned k, unsigned n, uint8_t full)
{
    if (n == 0 || k >= n)
        return (k == 0 && n == 0) ? 0 : full;
    float x = 0.5f * (1.0f - cosf(3.14159265f * (float)k / (float)n));
    return (uint8_t)(x * (float)full + 0.5f);
}

unsigned dmrPulse_events(struct dmrPulseEvent *ev, const struct dmrPulseTimes *t,
                         uint32_t rampUs, unsigned steps, uint32_t guardUs,
                         uint8_t full)
{
    unsigned n = 0;

    if (steps > DMR_PULSE_RAMP_MAX_STEPS)
        steps = DMR_PULSE_RAMP_MAX_STEPS;
    if (rampUs > guardUs)
        rampUs = guardUs;
    if (steps == 0 || rampUs == 0) {
        ev[n++] = (struct dmrPulseEvent){ t->onUs, DMR_PULSE_PA_ON, 0 };
        ev[n++] = (struct dmrPulseEvent){ t->offUs, DMR_PULSE_PA_OFF, 0 };
        return n;
    }

    ev[n++] = (struct dmrPulseEvent){ t->onUs - DMR_PULSE_RAMP_PRE_US,
                                      DMR_PULSE_BIAS, 0 };
    ev[n++] = (struct dmrPulseEvent){ t->onUs, DMR_PULSE_PA_ON, 0 };
    for (unsigned k = 1; k <= steps; k++)
        ev[n++] = (struct dmrPulseEvent){
            t->onUs + (int32_t)(rampUs * k / steps), DMR_PULSE_BIAS,
            dmrPulse_rampLevel(k, steps, full)
        };
    for (unsigned k = 1; k <= steps; k++)
        ev[n++] = (struct dmrPulseEvent){
            t->offUs - (int32_t)rampUs + (int32_t)(rampUs * k / steps),
            DMR_PULSE_BIAS, dmrPulse_rampLevel(steps - k, steps, full)
        };
    ev[n++] = (struct dmrPulseEvent){ t->offUs, DMR_PULSE_PA_OFF, 0 };
    return n;
}
