/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/* ui/ui_places.h: nearby channels and satellite passes */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui/ui_places.h"
#include "hwconfig.h"

#if defined(CONFIG_NEARBY) || defined(CONFIG_SATELLITES)

#include "core/chlist.h"
#include "core/memch.h"
#include "core/places.h"
#include "core/satpass.h"
#include "core/satstore.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include "protocols/AFSK/Aprs.h"
#include "ui/ui_tall.h"

static const color_t green = { 60, 255, 120, 255 };
static const color_t muted = { 150, 150, 150, 255 };
static const color_t amber = { 255, 191, 0, 255 };

static const char *const points[8] = { "N", "NE", "E", "SE",
                                       "S", "SW", "W", "NW" };

static const char *compass(unsigned deg)
{
    return points[(deg + 22) / 45 % 8];
}

/* ---- Where the radio is, and the time ---- */

static struct place lastPlace;
static bool havePlace;

/** A fix now: a position the GPS has just given, with the GPS on */
static bool fixNow(void)
{
    const gps_t *g = &state.gps_data;
    return g->fix_quality != 0 && g->fix_quality != 6
        && (g->latitude != 0 || g->longitude != 0);
}

void places_track(void)
{
    if (fixNow()) {
        lastPlace.lat = state.gps_data.latitude;
        lastPlace.lon = state.gps_data.longitude;
        havePlace = true;
    }
}

/** @return false without any position; *live: it is the fix now. */
static bool here(struct place *p, bool *live)
{
    places_track();
    *p = lastPlace;
    if (live != NULL)
        *live = state.settings.gps_enabled && fixNow();
    return havePlace;
}

static const char *noPosition(void)
{
    return state.settings.gps_enabled
               ? "Waiting for the GPS to see the sky."
               : "Turn the GPS on in Settings > GPS.";
}

/** UTC seconds since 1970, 0 while the clock is not set */
static uint32_t utcNow(void)
{
    const datetime_t t = state.time;
    if (t.year == 0 || t.month < 1 || t.month > 12)
        return 0;
    /* Days from the civil date (Howard Hinnant) */
    const int y = 2000 + t.year - (t.month <= 2);
    const int era = y / 400;
    const int yoe = y - era * 400;
    const int mp = t.month > 2 ? t.month - 3 : t.month + 9;
    const int doy = (153 * mp + 2) / 5 + t.date - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const uint32_t days = (uint32_t)(era * 146097 + doe - 719468);
    return days * 86400u + (uint32_t)t.hour * 3600u
         + (uint32_t)t.minute * 60u + (uint32_t)t.second;
}

#ifdef CONFIG_SATELLITES
/** A time of day where the clock's time zone is: "14:32" */
static void clockText(char *buf, size_t len, double utc)
{
    const uint32_t local = (uint32_t)(utc + 30.0
                                      + state.settings.utc_timezone * 1800);
    snprintf(buf, len, "%02lu:%02lu",
             (unsigned long)(local % 86400 / 3600),
             (unsigned long)(local % 3600 / 60));
}

#define SAT_STEPS 150 /* Positions worked out in one status event */
#define TRACK_POINTS 24
#define MOVED 200000 /* Millionths of a degree: passes worked out again */

struct satsState {
    uint8_t block[SATS_BLOCK_MAX] __attribute__((aligned(8)));
    struct satPass pass[SATS_MAX];
    struct sgp4 prop; /* Of satellite propFor */
    struct satRecord rec;
    struct satSearch search;
    struct satPlace at;
    struct satLook look;
    struct place placeUsed;
    uint32_t tuned;    /* The downlink listened on */
    uint32_t done;     /* Bit n: pass[n] is worked out */
    uint32_t workedAt; /* UTC */
    uint32_t tickAt;
    double newest, oldest; /* Epochs */
    float rangeRate;
    uint8_t order[SATS_MAX]; /* Soonest first */
    int8_t track[TRACK_POINTS][2];
    uint8_t count, sel, work, propFor, channel, nTrack;
    bool searching, listening, lookOk, live, placed, trackValid;
};
#endif

#ifdef CONFIG_NEARBY
#define NEAR_MAX 32

struct nearState {
    struct {
        uint32_t metres;
        uint16_t index; /* In the channel list */
        uint16_t bearing;
    } row[NEAR_MAX];
    long long at; /* Last worked out, ms */
    int32_t sel;  /* The channel picked, its place in the list, -1 none */
    uint8_t n;
    bool live, placed, any; /* any: some channel has a position */
};
#endif

#define PLACES_MAGIC_SATS 0x53415453u
#define PLACES_MAGIC_NEAR 0x4e454152u

static struct {
    uint32_t magic;
    union {
#ifdef CONFIG_SATELLITES
        struct satsState sats;
#endif
#ifdef CONFIG_NEARBY
        struct nearState near;
#endif
    } u;
} scratch UI_SCRATCH(places);

/* Within what other screens' scratch uses already, so no more RAM */
_Static_assert(sizeof(scratch) <= 3840, "more than the call history's");

/* ---- Nearby channels ---- */

#ifdef CONFIG_NEARBY
static void nearAdd(struct nearState *s, size_t index, int32_t lat,
                    int32_t lon, const struct place *me)
{
    uint16_t deg = 0;
    const uint32_t m = aprs_distance(me->lat, me->lon, lat, lon, &deg);
    size_t i = s->n;
    while (i > 0 && m < s->row[i - 1].metres)
        i--;
    if (i >= NEAR_MAX)
        return;
    if (s->n < NEAR_MAX)
        s->n++;
    memmove(&s->row[i + 1], &s->row[i],
            (s->n - 1 - i) * sizeof(s->row[0]));
    s->row[i].metres = m;
    s->row[i].index = (uint16_t)index;
    s->row[i].bearing = deg;
}

static void nearWork(struct nearState *s)
{
    struct place me;
    s->placed = here(&me, &s->live);
    s->n = 0;
    s->any = false;
    s->at = getTick();
    size_t channel;
    int32_t lat, lon;
    for (size_t i = 0; chlist_placeAt(i, &channel, &lat, &lon); i++) {
        s->any = true;
        channel_t ch;
        /* One in a mode this radio has not has no frequency */
        if (s->placed && cps_readChannel(&ch, (uint16_t)channel) == 0
            && ch.rx_frequency != 0)
            nearAdd(s, channel, lat, lon, &me);
    }
    size_t index = chlist_channelCount();
    for (uint16_t slot = 0; slot < MEMCH_SLOTS; slot++) {
        channel_t ch;
        struct place p;
        if (!memch_read(slot, &ch))
            continue;
        if (places_get(slot, ch.rx_frequency, &p)) {
            s->any = true;
            if (s->placed)
                nearAdd(s, index, p.lat, p.lon, &me);
        }
        index++;
    }
}

/** The row of the channel picked, the first if it is gone */
static uint8_t nearRow(const struct nearState *s)
{
    for (uint8_t i = 0; i < s->n; i++)
        if (s->row[i].index == s->sel)
            return i;
    return 0;
}

static struct nearState *nearState(void)
{
    struct nearState *s = &scratch.u.near;
    if (scratch.magic != PLACES_MAGIC_NEAR) {
        memset(&scratch, 0, sizeof(scratch));
        scratch.magic = PLACES_MAGIC_NEAR;
        s->sel = -1;
        nearWork(s);
    } else if (getTick() - s->at >= 2000) {
        nearWork(s);
    }
    return s;
}

void nearby_open(void)
{
    scratch.magic = 0;
    nearState();
    state.ui_screen = NEARBY;
}

int nearby_key(kbd_msg_t msg)
{
    struct nearState *s = nearState();
    if (msg.long_press || msg.keys == 0)
        return PLACES_STAY;
    if (msg.keys & KEY_ESC)
        return PLACES_BACK;
    uint8_t row = nearRow(s);
    if (msg.keys & KEY_ENTER)
        return s->n > 0 ? (int)s->row[row].index : PLACES_STAY;
    if ((msg.keys & (KEY_UP | KNOB_LEFT)) && row > 0)
        row--;
    else if ((msg.keys & (KEY_DOWN | KNOB_RIGHT)) && row + 1 < s->n)
        row++;
    /* On the first it stays on whichever is nearest */
    s->sel = row == 0 ? -1 : s->row[row].index;
    return PLACES_STAY;
}

static void distanceText(char *buf, size_t len, uint32_t m)
{
    if (m < 1000)
        snprintf(buf, len, "%lu m", (unsigned long)m);
    else if (m < 100000)
        snprintf(buf, len, "%lu.%lu km", (unsigned long)(m / 1000),
                 (unsigned long)(m % 1000 / 100));
    else
        snprintf(buf, len, "%lu km", (unsigned long)(m / 1000));
}

void _ui_drawNearby(ui_state_t *ui_state)
{
    struct nearState *s = nearState();

    gfx_clearScreen();
    _ui_frameMode("Nearby");
    _ui_frameKeys(s->n > 0 ? "Use" : NULL, "Back");

    if (!s->any) {
        tall_wrap(60, FULL_10PT, 20, color_white,
                  "No channel has a position.");
        tall_wrap(104, FULL_9PT, 19, muted,
                  "Give positions in your channel list, or set a saved "
                  "channel's in Programming: Set position here.");
    } else if (!s->placed) {
        tall_wrap(60, FULL_10PT, 20, color_white, "No position yet.");
        tall_wrap(104, FULL_9PT, 19, muted,
                  noPosition());
    } else {
        gfxFull_text(TALL_LEFT, 46, FULL_8PT, TEXT_ALIGN_LEFT,
                     s->live ? muted : amber,
                     s->live ? "Nearest first" : "Last known position");
        const uint8_t on = nearRow(s);
        const uint8_t rows = TALL_ROWS(56);
        const uint8_t first = on < rows ? 0 : (uint8_t)(on - rows + 1);
        for (uint8_t i = 0; i < rows && first + i < s->n; i++) {
            const uint8_t k = (uint8_t)(first + i);
            channel_t ch;
            if (cps_readChannel(&ch, s->row[k].index) != 0)
                break;
            char far[16], sub[48];
            distanceText(far, sizeof(far), s->row[k].metres);
            snprintf(sub, sizeof(sub), "%s %u deg  %lu.%05lu  %s",
                     compass(s->row[k].bearing), s->row[k].bearing,
                     (unsigned long)(ch.rx_frequency / 1000000),
                     (unsigned long)(ch.rx_frequency % 1000000 / 10),
                     _ui_frameModeName(ch.mode));
            tall_fit(ch.name, FULL_10PT, 140);
            const struct tallRow row = {
                .left = ch.name, .leftColour = color_white,
                .right = far,    .rightColour = color_white,
                .sub = sub,      .subColour = muted,
            };
            tall_row(56 + i * TALL_ROW_H, k == on, &row);
        }
    }
    _ui_frameDraw(ui_state);
}
#endif

/* ---- Satellites ---- */

#ifdef CONFIG_SATELLITES
#define SATS (&scratch.u.sats)

/** The newer of the update file's orbits and those kept, into s->block */
static void satsLoad(struct satsState *s)
{
    size_t room;
    const uint8_t *at = rt950_appended(&room);
    const struct satsHeader *file = NULL;
    /* Each thing appended starts on a whole KB */
    for (size_t off = 0; off + 1024 <= room; off += 1024) {
        if (memcmp(at + off, "SATS", 4) == 0
            && sats_check(at + off, room - off) != 0) {
            file = (const struct satsHeader *)(at + off);
            break;
        }
    }
    /* The update file's orbits are kept in the flash, so that a later update
     * without any still has them; unless those kept are newer */
    const bool kept = sats_load(s->block, sizeof(s->block)) != 0;
    if (file != NULL
        && (!kept || sats_newest(file) >= sats_newest(s->block))) {
        const bool same =
            kept && ((struct satsHeader *)s->block)->crc == file->crc;
        memcpy(s->block, file, file->size);
        if (!same)
            sats_store(s->block, file->size);
    }
    s->count = (uint8_t)sats_check(s->block, sizeof(s->block));
    s->newest = 0;
    s->oldest = 1e12;
    for (unsigned i = 0; i < s->count; i++) {
        struct satRecord r;
        sats_get(s->block, i, &r);
        s->order[i] = (uint8_t)i;
        if (r.el.epoch > s->newest)
            s->newest = r.el.epoch;
        if (r.el.epoch < s->oldest)
            s->oldest = r.el.epoch;
    }
}

static struct satsState *satsState(void)
{
    struct satsState *s = SATS;
    if (scratch.magic != PLACES_MAGIC_SATS) {
        memset(&scratch, 0, sizeof(scratch));
        scratch.magic = PLACES_MAGIC_SATS;
        s->propFor = 0xff;
        satsLoad(s);
    }
    return s;
}

/** Set up the orbit of satellite i; false if it cannot be done */
static bool satUse(struct satsState *s, uint8_t i)
{
    if (s->propFor == i)
        return true;
    sats_get(s->block, i, &s->rec);
    s->propFor = 0xff;
    if (!sgp4_init(&s->prop, &s->rec.el))
        return false;
    s->propFor = i;
    return true;
}

/** When satellite i rises, those without a pass last */
static double satsKey(const struct satsState *s, uint8_t i)
{
    return (s->done & (1u << i)) && s->pass[i].aos != 0 ? s->pass[i].aos
                                                       : 1e12;
}

static void satsSort(struct satsState *s)
{
    for (unsigned i = 1; i < s->count; i++) {
        const uint8_t v = s->order[i];
        const double key = satsKey(s, v);
        unsigned k = i;
        for (; k > 0 && satsKey(s, s->order[k - 1]) > key; k--)
            s->order[k] = s->order[k - 1];
        s->order[k] = v;
    }
}

/** The sky track of the selected satellite's pass, for the plot */
#define PLOT_R 46

static void plotPoint(float azimuth, float elevation, int *x, int *y)
{
    const float r = (90.0f - (elevation < 0 ? 0 : elevation)) * (PLOT_R / 90.0f);
    const float a = azimuth * 0.0174532925f;
    *x = (int)lroundf(r * sinf(a));
    *y = (int)lroundf(-r * cosf(a));
}

static void satTrack(struct satsState *s)
{
    const struct satPass *p = &s->pass[s->sel];
    s->nTrack = 0;
    s->trackValid = true;
    if (p->aos == 0 || !satUse(s, s->sel))
        return;
    for (int i = 0; i < TRACK_POINTS; i++) {
        struct satLook l;
        const double t =
            p->aos + (p->los - p->aos) * i / (TRACK_POINTS - 1);
        if (!satpass_look(&s->prop, &s->rec.el, &s->at, t, &l))
            return;
        int x, y;
        plotPoint(l.azimuth, l.elevation, &x, &y);
        s->track[s->nTrack][0] = (int8_t)x;
        s->track[s->nTrack][1] = (int8_t)y;
        s->nTrack++;
    }
}

/** A few steps of the passes still to be worked out */
static void satsWork(struct satsState *s, uint32_t now)
{
    struct place me;
    bool live;
    if (!here(&me, &live))
        return;
    s->live = live;
    if (!s->placed || labs(me.lat - s->placeUsed.lat) > MOVED
        || labs(me.lon - s->placeUsed.lon) > MOVED
        || now + 120 < s->workedAt) {
        s->placed = true;
        s->placeUsed = me;
        satPlace_set(&s->at, me.lat, me.lon, state.gps_data.altitude);
        s->done = 0;
        s->searching = false;
        s->trackValid = false;
    }
    s->workedAt = now;

    /* A pass over, or none found a while ago: look for the next */
    for (unsigned i = 0; i < s->count; i++)
        if ((s->done & (1u << i)) && s->pass[i].los < now) {
            s->done &= ~(1u << i);
            if (i == s->sel)
                s->trackValid = false;
        }

    if (!s->searching) {
        unsigned i = 0;
        while (i < s->count && (s->done & (1u << i)))
            i++;
        if (i == s->count)
            return;
        s->work = (uint8_t)i;
        if (!satUse(s, s->work)) {
            s->pass[i].aos = 0;
            s->pass[i].los = 1e12; /* Never */
            s->done |= 1u << i;
            satsSort(s);
            return;
        }
        satpass_start(&s->search, now);
        s->searching = true;
    }
    if (!satUse(s, s->work))
        return;
    if (satpass_step(&s->search, &s->prop, &s->rec.el, &s->at, SAT_STEPS)) {
        s->pass[s->work] = s->search.pass;
        s->done |= 1u << s->work;
        s->searching = false;
        satsSort(s);
    }
}

bool sats_tick(uint32_t *hz)
{
    struct satsState *s = satsState();
    const uint32_t now = utcNow();
    if (s->count == 0 || now == 0)
        return false;
    satsWork(s, now);

    if (state.ui_screen != SATELLITE_VIEW || !s->placed)
        return false;
    if (!s->trackValid && (s->done & (1u << s->sel)))
        satTrack(s);
    if (now != s->tickAt) {
        s->tickAt = now;
        s->lookOk = satUse(s, s->sel)
                 && satpass_look(&s->prop, &s->rec.el, &s->at, now, &s->look);
    }
    if (!s->listening || !s->lookOk)
        return false;
    sats_get(s->block, s->sel, &s->rec);
    const uint32_t down = s->rec.ch[s->channel].downHz;
    if (down == 0)
        return false;
    /* Each retune breaks the sound for a moment: FM does not mind 500 Hz */
    const uint32_t now_hz = satpass_downlink(down, s->look.rangeRate);
    if (labs((long)(now_hz - s->tuned)) >= 500)
        s->tuned = now_hz;
    *hz = s->tuned;
    return true;
}

void sats_open(void)
{
    scratch.magic = 0;
    struct satsState *s = satsState();
    if (s->count > 0)
        s->sel = 0xff; /* The soonest, once known */
    state.ui_screen = SATELLITES;
}

/** The satellite chosen in the list: the soonest until one is picked */
static uint8_t satRow(const struct satsState *s)
{
    for (uint8_t i = 0; i < s->count; i++)
        if (s->order[i] == s->sel)
            return i;
    return 0;
}

int sats_key(kbd_msg_t msg)
{
    struct satsState *s = satsState();
    if (msg.long_press || msg.keys == 0)
        return PLACES_STAY;

    if (state.ui_screen == SATELLITE_VIEW) {
        sats_get(s->block, s->sel, &s->rec);
        if (msg.keys & KEY_ESC) {
            s->listening = false;
            state.ui_screen = SATELLITES;
        } else if (msg.keys & KEY_ENTER) {
            if (s->rec.ch[s->channel].downHz != 0)
                s->listening = !s->listening;
        } else if (msg.keys
                   & (KEY_LEFT | KEY_RIGHT | KNOB_LEFT | KNOB_RIGHT)) {
            if (s->rec.ch[1 - s->channel].mode != SAT_MODE_NONE)
                s->channel = (uint8_t)(1 - s->channel);
        }
        return PLACES_STAY;
    }

    if (msg.keys & KEY_ESC)
        return PLACES_BACK;
    if (s->count == 0)
        return PLACES_STAY;
    uint8_t row = satRow(s);
    if (msg.keys & KEY_ENTER) {
        if (s->placed && utcNow() != 0) {
            s->sel = s->order[row];
            s->channel = 0;
            s->listening = false;
            s->trackValid = false;
            s->lookOk = false;
            s->tickAt = 0;
            state.ui_screen = SATELLITE_VIEW;
        }
    } else if ((msg.keys & (KEY_UP | KNOB_LEFT)) && row > 0) {
        s->sel = s->order[row - 1];
        if (row == 1)
            s->sel = 0xff;
    } else if ((msg.keys & (KEY_DOWN | KNOB_RIGHT)) && row + 1 < s->count) {
        s->sel = s->order[row + 1];
    }
    return PLACES_STAY;
}

/** "in 4 min", "in 3 h 05" */
static void untilText(char *buf, size_t len, uint32_t s)
{
    if (s < 3600)
        snprintf(buf, len, "in %lu min", (unsigned long)((s + 59) / 60));
    else
        snprintf(buf, len, "in %lu h %02lu", (unsigned long)(s / 3600),
                 (unsigned long)(s / 60 % 60));
}

/** How old an orbit is, amber past two weeks */
static void ageText(char *buf, size_t len, double epoch, uint32_t now,
                    color_t *colour)
{
    const long days = now > epoch ? (long)((now - epoch) / 86400.0) : 0;
    snprintf(buf, len, "%ld %s old", days, days == 1 ? "day" : "days");
    *colour = days > 14 ? amber : muted;
}

/** What is said instead of the passes; false if they can be shown */
static bool satsExplain(const struct satsState *s, uint32_t now)
{
    struct place me;
    const char *head, *text;
    if (s->count == 0) {
        head = "No orbits on this radio.";
        text = "Add them to the update file: mkbtf.py --satellites.";
    } else if (now == 0) {
        head = "Waiting for the time.";
        text = state.settings.gps_enabled
                   ? "The GPS sets the clock."
                   : "Turn the GPS on in Settings > GPS.";
    } else if (!here(&me, NULL)) {
        head = "No position yet.";
        text = noPosition();
    } else {
        return false;
    }
    tall_wrap(60, FULL_10PT, 20, color_white, head);
    tall_wrap(104, FULL_9PT, 19, muted, text);
    return true;
}

void _ui_drawSatellites(ui_state_t *ui_state)
{
    struct satsState *s = satsState();
    const uint32_t now = utcNow();
    char t[40], sub[40], a[20];

    gfx_clearScreen();
    _ui_frameMode("Satellites");
    _ui_frameKeys(s->placed && s->count > 0 ? "Open" : NULL, "Back");
    if (satsExplain(s, now)) {
        _ui_frameDraw(ui_state);
        return;
    }

    color_t c = muted;
    ageText(a, sizeof(a), s->oldest, now, &c);
    snprintf(t, sizeof(t), "Orbits %s", a);
    gfxFull_text(TALL_LEFT, 46, FULL_8PT, TEXT_ALIGN_LEFT, c, t);
    if (!s->live)
        gfxFull_text(TALL_RIGHT, 46, FULL_8PT, TEXT_ALIGN_RIGHT, amber,
                     "Last position");

    const uint8_t on = satRow(s);
    const uint8_t rows = TALL_ROWS(56);
    const uint8_t first = on < rows ? 0 : (uint8_t)(on - rows + 1);
    for (uint8_t i = 0; i < rows && first + i < s->count; i++) {
        const uint8_t n = s->order[first + i];
        const struct satPass *p = &s->pass[n];
        struct satRecord r;
        sats_get(s->block, n, &r);
        color_t rc = color_white;
        if (!(s->done & (1u << n))) {
            t[0] = '\0';
            snprintf(sub, sizeof(sub), "Working out...");
        } else if (p->aos == 0) {
            t[0] = '\0';
            snprintf(sub, sizeof(sub), "No pass in 24 h");
        } else {
            if (now >= p->aos) {
                snprintf(t, sizeof(t), "up now");
                rc = green;
            } else {
                untilText(t, sizeof(t), (uint32_t)(p->aos - now));
            }
            char when[8];
            clockText(when, sizeof(when), p->aos);
            snprintf(sub, sizeof(sub), "%s  max %d deg  %u min", when,
                     (int)lroundf(p->maxElevation),
                     (unsigned)((p->los - p->aos + 30) / 60));
        }
        const struct tallRow row = {
            .left = r.name, .leftColour = color_white,
            .right = t,     .rightColour = rc,
            .sub = sub,     .subColour = muted,
        };
        tall_row(56 + i * TALL_ROW_H, first + i == on, &row);
    }
    _ui_frameDraw(ui_state);
}

/** "145.80000" */
static void mhzText(char *buf, size_t len, uint32_t hz)
{
    snprintf(buf, len, "%lu.%05lu", (unsigned long)(hz / 1000000),
             (unsigned long)(hz % 1000000 / 10));
}

static void satPlot(const struct satsState *s)
{
    const int cx = 56, cy = 224;
    /* Drawn in the units of the 160 wide screen */
    const point_t centre = { (int16_t)(cx * 2 / 3), (int16_t)(cy * 2 / 3) };
    gfx_drawCircle(centre, PLOT_R * 2 / 3, tallRule);
    gfxFull_text(cx, cy - PLOT_R - 4, FULL_8PT, TEXT_ALIGN_CENTER, muted, "N");
    for (uint8_t i = 0; i < s->nTrack; i++)
        gfxFull_rect(cx + s->track[i][0] - 1, cy + s->track[i][1] - 1, 2, 2,
                     i == 0 ? green : muted);
    if (s->lookOk && s->look.elevation > 0) {
        int x, y;
        plotPoint(s->look.azimuth, s->look.elevation, &x, &y);
        gfxFull_rect(cx + x - 3, cy + y - 3, 6, 6, color_white);
    }
}

void _ui_drawSatellite(ui_state_t *ui_state)
{
    struct satsState *s = satsState();
    const uint32_t now = utcNow();
    struct satRecord r;
    sats_get(s->block, s->sel, &r);
    const struct satPass *p = &s->pass[s->sel];
    const bool known = (s->done & (1u << s->sel)) != 0;
    const bool up = known && p->aos != 0 && now >= p->aos && now <= p->los;
    const struct satChannel *ch = &r.ch[s->channel];
    char t[48], a[24];

    gfx_clearScreen();
    _ui_frameMode("Satellite");
    _ui_frameBare(); /* Its name heads it */
    _ui_frameKeys(ch->downHz == 0 ? NULL : s->listening ? "Stop" : "Listen",
                  "Back");

    gfxFull_text(TALL_LEFT, 48, FULL_10PT, TEXT_ALIGN_LEFT, color_white,
                 r.name);
    if (!known) {
        snprintf(t, sizeof(t), "...");
    } else if (p->aos == 0) {
        snprintf(t, sizeof(t), "No pass");
    } else {
        const uint32_t left = (uint32_t)(up ? p->los - now : p->aos - now);
        if (left < 3600)
            snprintf(t, sizeof(t), "%lu:%02lu", (unsigned long)(left / 60),
                     (unsigned long)(left % 60));
        else
            snprintf(t, sizeof(t), "%lu h %02lu",
                     (unsigned long)(left / 3600),
                     (unsigned long)(left / 60 % 60));
    }
    gfxFull_text(TALL_LEFT, 82, FULL_18PT, TEXT_ALIGN_LEFT,
                 up ? green : color_white, t);
    gfxFull_text(TALL_RIGHT, 82, FULL_8PT, TEXT_ALIGN_RIGHT, muted,
                 !known || p->aos == 0 ? "in 24 h"
                 : up                  ? "until it sets"
                                       : "until it rises");
    if (known && p->aos != 0) {
        char from[8], to[8];
        clockText(from, sizeof(from), p->aos);
        clockText(to, sizeof(to), p->los);
        snprintf(t, sizeof(t), "%s - %s, max %d deg", from, to,
                 (int)lroundf(p->maxElevation));
        gfxFull_text(TALL_LEFT, 102, FULL_8PT, TEXT_ALIGN_LEFT, muted, t);
    }

    char el[12] = "-", az[16] = "-", far[12] = "-";
    if (s->lookOk) {
        const int deg = (int)lroundf(s->look.azimuth) % 360;
        snprintf(el, sizeof(el), "%d deg", (int)lroundf(s->look.elevation));
        snprintf(az, sizeof(az), "%d %s", deg, compass((unsigned)deg));
        snprintf(far, sizeof(far), "%lu km", (unsigned long)s->look.range);
    }
    const color_t v = s->lookOk && s->look.elevation > 0 ? color_white : muted;
    /* Three readings, each under its name */
    const char *const reading[3][2] = {
        { "Height", el }, { "Bearing", az }, { "Away", far },
    };
    tall_block(110, 36, false);
    for (int i = 0; i < 3; i++) {
        const int rx = TALL_LEFT + 74 * i;
        gfxFull_text(rx, 124, FULL_7PT, TEXT_ALIGN_LEFT, muted, reading[i][0]);
        gfxFull_text(rx, 140, FULL_8PT, TEXT_ALIGN_LEFT, v, reading[i][1]);
    }

    satPlot(s);

    const int x = 120;
    if (ch->mode == SAT_MODE_NONE) {
        gfxFull_text(x, 186, FULL_8PT, TEXT_ALIGN_LEFT, muted,
                     "No frequencies");
    } else {
        const float rr = s->lookOk ? s->look.rangeRate : 0;
        if (ch->downHz != 0) {
            gfxFull_text(x, 172, FULL_8PT, TEXT_ALIGN_LEFT, muted, "Down");
            mhzText(t, sizeof(t), satpass_downlink(ch->downHz, rr));
            tall_text(x, 194, FULL_12PT_BOLD, TEXT_ALIGN_LEFT,
                      s->listening ? green : color_white, t);
        }
        if (ch->upHz != 0) {
            gfxFull_text(x, 222, FULL_8PT, TEXT_ALIGN_LEFT, muted, "Up");
            mhzText(t, sizeof(t), satpass_uplink(ch->upHz, rr));
            tall_text(x, 242, FULL_10PT, TEXT_ALIGN_LEFT, color_white, t);
        }
        if (ch->tone != 0) {
            snprintf(t, sizeof(t), "Tone %u.%u", ch->tone / 10,
                     ch->tone % 10);
            gfxFull_text(x, 262, FULL_8PT, TEXT_ALIGN_LEFT, muted, t);
        }
    }
    if (r.ch[1].mode != SAT_MODE_NONE && r.ch[0].mode != SAT_MODE_NONE) {
        snprintf(t, sizeof(t), "< %u of 2 >", s->channel + 1);
        gfxFull_text(TALL_RIGHT, 288, FULL_8PT, TEXT_ALIGN_RIGHT, muted, t);
    }
    color_t c = muted;
    ageText(a, sizeof(a), r.el.epoch, now, &c);
    snprintf(t, sizeof(t), "Orbit %s", a);
    gfxFull_text(TALL_LEFT, 288, FULL_8PT, TEXT_ALIGN_LEFT,
                 s->listening ? green : c, s->listening ? "Listening, FM" : t);
    _ui_frameDraw(ui_state);
}
#endif
#endif
