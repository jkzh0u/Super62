/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/AFSK/Same.h"
#include <stdio.h>
#include <string.h>

#define BAUD 520.83f
#define MARK 2083.3f
#define SPACE 1562.5f

/* The bursts are a second apart: no more of them after this */
#define QUIET (AFSK_RATE * 5 / 2)

void same_init(struct same *s)
{
    memset(s, 0, sizeof(*s));
    afsk_init(&s->tones, MARK, SPACE, AFSK_WINDOW);
    afskClock_init(&s->clock, BAUD);
}

/* ---- Reading a header ---- */

static bool number(const char *text, unsigned digits, uint32_t *value)
{
    *value = 0;
    for (unsigned i = 0; i < digits; i++) {
        if (text[i] < '0' || text[i] > '9')
            return false;
        *value = *value * 10 + (uint32_t)(text[i] - '0');
    }
    return true;
}

static bool code(const char *text, char *to)
{
    for (unsigned i = 0; i < 3; i++) {
        if (!(text[i] >= 'A' && text[i] <= 'Z')
            && !(text[i] >= '0' && text[i] <= '9'))
            return false;
        to[i] = text[i];
    }
    to[3] = '\0';
    return true;
}

bool same_parse(const char *text, size_t length, struct sameAlert *a)
{
    uint32_t v;

    memset(a, 0, sizeof(*a));
    if (length < 42 || memcmp(text, "ZCZC-", 5) != 0 || text[8] != '-'
        || !code(text + 5, a->origin) || !code(text + 9, a->event))
        return false;

    size_t at = 12;
    while (at + 7 <= length && text[at] == '-') {
        if (a->areas == SAME_AREAS || !number(text + at + 1, 6, &v))
            return false;
        a->area[a->areas++] = v;
        at += 7;
    }
    /* +TTTT-JJJHHMM-LLLLLLLL- */
    if (a->areas == 0 || at + 23 != length || text[at] != '+'
        || text[at + 5] != '-' || text[at + 13] != '-' || text[at + 22] != '-')
        return false;
    if (!number(text + at + 1, 4, &v) || v % 100 > 59)
        return false;
    a->minutes = (uint16_t)(v / 100 * 60 + v % 100);
    if (!number(text + at + 6, 7, &v))
        return false;
    a->day = (uint16_t)(v / 10000);
    a->hour = (uint8_t)(v / 100 % 100);
    a->minute = (uint8_t)(v % 100);
    if (a->day < 1 || a->day > 366 || a->hour > 23 || a->minute > 59)
        return false;
    memcpy(a->station, text + at + 14, 8);
    for (int i = 7; i >= 0 && a->station[i] == ' '; i--)
        a->station[i] = '\0';
    return true;
}

/* ---- The three bursts ---- */

/** What most of the bursts say, into the first. @return its length */
static size_t vote(struct same *s)
{
    if (s->bursts < 3)
        return s->length[0];
    /* The length two of them have, or the first's */
    size_t length = s->length[0];
    if (s->length[1] == s->length[2])
        length = s->length[1];
    for (size_t i = 0; i < length; i++) {
        const char b = s->text[1][i];
        if (i < s->length[1] && i < s->length[2] && b == s->text[2][i])
            s->text[0][i] = b;
        else if (i >= s->length[0])
            s->text[0][i] = '?';
    }
    return length;
}

static bool isEnd(const struct same *s, uint8_t burst)
{
    return s->length[burst] == 4 && memcmp(s->text[burst], "NNNN", 4) == 0;
}

/** A burst has ended, or none comes any more (`last`) */
static enum sameResult judge(struct same *s, bool last, struct sameAlert *alert)
{
    if (s->bursts == 0)
        return SAME_NONE;
    if (isEnd(s, (uint8_t)(s->bursts - 1)))
        return SAME_END;

    const bool same = s->bursts == 2 && s->length[0] == s->length[1]
                   && memcmp(s->text[0], s->text[1], s->length[0]) == 0;
    if (same || s->bursts == 3) {
        if (same_parse(s->text[0], vote(s), alert))
            return SAME_ALERT;
    }
    if (!last)
        return SAME_NONE;
    /* Never two alike: one that is whole will have to do */
    for (uint8_t i = 0; i < s->bursts; i++) {
        if (same_parse(s->text[i], s->length[i], alert)) {
            alert->unsure = true;
            return SAME_ALERT;
        }
    }
    return SAME_NONE;
}

static enum sameResult burstEnd(struct same *s, struct sameAlert *alert)
{
    s->synced = false;
    s->bits = 0;
    s->quiet = 0;
    if (s->length[s->bursts] < 4)
        return SAME_NONE;
    /* The end of an alert may follow its header at once, or the next alert's
     * header that end */
    if (s->told == (isEnd(s, s->bursts) ? SAME_END : SAME_ALERT))
        return SAME_NONE;
    s->told = SAME_NONE;
    s->bursts++;
    const enum sameResult r = judge(s, s->bursts == 3, alert);
    if (r != SAME_NONE || s->bursts == 3) {
        s->told = r != SAME_NONE ? r : SAME_ALERT;
        s->bursts = 0;
    }
    return r;
}

/** @return true once the burst is over */
static bool character(struct same *s, char c)
{
    char *text = s->text[s->bursts];
    uint16_t *length = &s->length[s->bursts];

    if (*length == 0) {
        if (c == (0xAB & 0x7F))
            return false; /* Still the preamble */
        s->plus = false;
        s->dashes = 0;
        s->bad = 0;
        if (c != 'Z' && c != 'N') {
            s->synced = false;
            return false;
        }
    }
    if (c < ' ' || c > '~')
        s->bad++;
    text[(*length)++] = c;
    if (c == '+')
        s->plus = true;
    else if (c == '-' && s->plus)
        s->dashes++;
    return s->dashes == 3 || s->bad > 4 || *length == SAME_MAX
        || (*length == 4 && memcmp(text, "NNNN", 4) == 0);
}

enum sameResult same_sample(struct same *s, float sample,
                            struct sameAlert *alert)
{
    float mark, space;
    afsk_sample(&s->tones, sample, &mark, &space);
    const int bit = afskClock_sample(&s->clock, mark > space);

    if (!s->synced && (s->bursts > 0 || s->told != SAME_NONE)
        && ++s->quiet > QUIET) {
        const enum sameResult r = judge(s, true, alert);
        s->bursts = 0;
        s->told = SAME_NONE;
        s->quiet = 0;
        return r;
    }
    if (bit < 0)
        return SAME_NONE;

    /* The low bit of a character first */
    s->bits = (uint16_t)(s->bits >> 1 | bit << 15);
    if (!s->synced) {
        if (s->bits == 0xABAB) {
            s->synced = true;
            s->count = 0;
            s->length[s->bursts] = 0;
        }
        return SAME_NONE;
    }
    if (++s->count < 8)
        return SAME_NONE;
    s->count = 0;
    if (character(s, (char)(s->bits >> 8 & 0x7F)))
        return burstEnd(s, alert);
    return SAME_NONE;
}

/* ---- In words ---- */

static const struct {
    char code[4];
    const char *name;
} events[] = {
    { "ADR", "Administrative message" },
    { "AVA", "Avalanche watch" },
    { "AVW", "Avalanche warning" },
    { "BLU", "Blue alert" },
    { "BZW", "Blizzard warning" },
    { "CAE", "Child abduction" },
    { "CDW", "Civil danger warning" },
    { "CEM", "Civil emergency" },
    { "CFA", "Coastal flood watch" },
    { "CFW", "Coastal flood warning" },
    { "DMO", "Practice warning" },
    { "DSW", "Dust storm warning" },
    { "EAN", "National emergency" },
    { "EQW", "Earthquake warning" },
    { "EVI", "Evacuate immediately" },
    { "EWW", "Extreme wind warning" },
    { "FFA", "Flash flood watch" },
    { "FFS", "Flash flood statement" },
    { "FFW", "Flash flood warning" },
    { "FLA", "Flood watch" },
    { "FLS", "Flood statement" },
    { "FLW", "Flood warning" },
    { "FRW", "Fire warning" },
    { "HLS", "Hurricane statement" },
    { "HMW", "Hazardous materials" },
    { "HUA", "Hurricane watch" },
    { "HUW", "Hurricane warning" },
    { "HWA", "High wind watch" },
    { "HWW", "High wind warning" },
    { "LAE", "Local emergency" },
    { "LEW", "Law enforcement" },
    { "MEP", "Missing person" },
    { "NIC", "National information" },
    { "NMN", "Network message" },
    { "NPT", "National test" },
    { "NUW", "Nuclear plant warning" },
    { "RHW", "Radiological hazard" },
    { "RMT", "Monthly test" },
    { "RWT", "Weekly test" },
    { "SMW", "Marine warning" },
    { "SPS", "Weather statement" },
    { "SPW", "Shelter in place" },
    { "SSA", "Storm surge watch" },
    { "SSW", "Storm surge warning" },
    { "SVA", "Thunderstorm watch" },
    { "SVR", "Thunderstorm warning" },
    { "SVS", "Severe weather" },
    { "TOA", "Tornado watch" },
    { "TOE", "911 outage" },
    { "TOR", "Tornado warning" },
    { "TRA", "Tropical storm watch" },
    { "TRW", "Tropical storm warning" },
    { "TSA", "Tsunami watch" },
    { "TSW", "Tsunami warning" },
    { "VOW", "Volcano warning" },
    { "WSA", "Winter storm watch" },
    { "WSW", "Winter storm warning" },
};

const char *same_event(const char *code)
{
    for (size_t i = 0; i < sizeof(events) / sizeof(events[0]); i++)
        if (memcmp(events[i].code, code, 3) == 0)
            return events[i].name;
    return NULL;
}

bool same_isTest(const char *code)
{
    return memcmp(code, "RWT", 3) == 0 || memcmp(code, "RMT", 3) == 0
        || memcmp(code, "NPT", 3) == 0 || memcmp(code, "DMO", 3) == 0;
}

/* Environment Canada's stations sign so; its areas are not US counties */
static bool isCanada(const struct sameAlert *a)
{
    return memcmp(a->station, "EC/", 3) == 0;
}

const char *same_origin(const struct sameAlert *a)
{
    if (memcmp(a->origin, "WXR", 3) == 0)
        return isCanada(a) ? "Environment Canada" : "Weather Service";
    if (memcmp(a->origin, "CIV", 3) == 0)
        return "Civil authorities";
    if (memcmp(a->origin, "PEP", 3) == 0)
        return "US government";
    if (memcmp(a->origin, "EAS", 3) == 0)
        return "Broadcaster";
    return a->origin;
}

/* By the federal numbers, 1 to 56; 60 and up are territories */
static const char states[57][3] = {
    "",   "AL", "AK", "",   "AZ", "AR", "CA", "",   "CO", "CT", "DE", "DC",
    "FL", "GA", "",   "HI", "ID", "IL", "IN", "IA", "KS", "KY", "LA", "ME",
    "MD", "MA", "MI", "MN", "MS", "MO", "MT", "NE", "NV", "NH", "NJ", "NM",
    "NY", "NC", "ND", "OH", "OK", "OR", "PA", "",   "RI", "SC", "SD", "TN",
    "TX", "UT", "VT", "VA", "",   "WA", "WV", "WI", "WY",
};

void same_area(char *text, size_t size, const struct sameAlert *a,
               uint8_t index)
{
    const uint32_t v = a->area[index];
    const unsigned state = v / 1000 % 100, county = v % 1000;
    const char *name = state < 57  ? states[state] :
                       state == 60 ? "AS" :
                       state == 66 ? "GU" :
                       state == 69 ? "MP" :
                       state == 72 ? "PR" :
                       state == 78 ? "VI" :
                                     "";
    if (v == 0)
        snprintf(text, size, "Everywhere");
    else if (isCanada(a) || name[0] == '\0')
        snprintf(text, size, "%06lu", (unsigned long)v);
    else if (county == 0)
        snprintf(text, size, "All %s", name);
    else
        snprintf(text, size, "%s %03u", name, county);
}
