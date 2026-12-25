/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/AFSK/Aprs.h"
#include <math.h>
#include <string.h>

#define BAUD 1200.0f
#define MARK 1200.0f
#define SPACE 2200.0f

void aprs_init(struct aprs *a)
{
    memset(a, 0, sizeof(*a));
    afsk_init(&a->tones, MARK, SPACE, AFSK_RATE / 1200);
    for (int i = 0; i < APRS_SLICERS; i++)
        afskClock_init(&a->slicer[i].clock, BAUD);
}

/* ---- Reading what a station says ---- */

/** A whole number in fixed digits. @return -1 if there is none */
static int32_t number(const char *s, unsigned digits)
{
    int32_t v = 0;
    for (unsigned i = 0; i < digits; i++) {
        if (s[i] < '0' || s[i] > '9')
            return -1;
        v = v * 10 + s[i] - '0';
    }
    return v;
}

/** Printable text, its ends without spaces */
static void copyText(char *to, size_t size, const char *s, size_t n)
{
    size_t k = 0;
    while (n > 0 && (*s == ' ' || *s == '/')) {
        s++;
        n--;
    }
    for (size_t i = 0; i < n && k + 1 < size; i++)
        if (s[i] >= ' ' && s[i] <= '~')
            to[k++] = s[i];
    while (k > 0 && to[k - 1] == ' ')
        k--;
    to[k] = '\0';
}

static uint16_t knots(int32_t v)
{
    return (uint16_t)((v * 1852 + 500) / 1000);
}

/** Weather after a position: tTTT is in degrees Fahrenheit */
static void weather(const char *s, size_t n, struct aprsPacket *p)
{
    p->kind = APRS_WEATHER;
    for (size_t i = 0; i + 3 < n; i++) {
        if (s[i] != 't')
            continue;
        const bool below = s[i + 1] == '-';
        const int32_t f = below ? -number(s + i + 2, 2) : number(s + i + 1, 3);
        if (below ? f == 1 : f < 0)
            continue;
        p->celsius = (int16_t)lroundf((float)(f - 32) / 1.8f);
        p->measured = true;
        return;
    }
}

/** What follows a position and its symbol */
static void comment(const char *s, size_t n, struct aprsPacket *p)
{
    /* CCC/SSS: course and speed, or the wind of a weather station */
    if (n >= 7 && s[3] == '/' && number(s, 3) >= 0 && number(s + 4, 3) >= 0) {
        p->course = (uint16_t)(number(s, 3) % 360);
        p->moving = p->symbol[1] != '_';
        /* Knots, but miles an hour for wind */
        p->speed = p->moving ?
                       knots(number(s + 4, 3)) :
                       (uint16_t)((number(s + 4, 3) * 1609 + 500) / 1000);
        s += 7;
        n -= 7;
    }
    if (p->symbol[1] == '_')
        weather(s, n, p);
    else
        copyText(p->text, sizeof(p->text), s, n);
}

/** DDMM.hhN/DDDMM.hhW$. Digits left out for privacy are spaces. */
static bool plain(const char *s, struct aprsPacket *p)
{
    char d[18];
    memcpy(d, s, sizeof(d));
    for (size_t i = 0; i < sizeof(d); i++)
        if (d[i] == ' ')
            d[i] = '0';
    const int32_t latD = number(d, 2), latM = number(d + 2, 2),
                  latH = number(d + 5, 2);
    const int32_t lonD = number(d + 9, 3), lonM = number(d + 12, 2),
                  lonH = number(d + 15, 2);
    if (latD < 0 || latM < 0 || latH < 0 || lonD < 0 || lonM < 0 || lonH < 0
        || d[4] != '.' || d[14] != '.' || latD > 90 || lonD > 180)
        return false;
    if ((s[7] != 'N' && s[7] != 'S') || (s[17] != 'E' && s[17] != 'W'))
        return false;
    /* A hundredth of a minute is 10000 / 60 millionths */
    p->latitude = latD * 1000000 + (latM * 100 + latH) * 500 / 3;
    p->longitude = lonD * 1000000 + (lonM * 100 + lonH) * 500 / 3;
    if (s[7] == 'S')
        p->latitude = -p->latitude;
    if (s[17] == 'W')
        p->longitude = -p->longitude;
    p->symbol[0] = s[8];
    p->symbol[1] = s[18];
    p->located = true;
    return true;
}

static bool base91(const char *s, uint32_t *v)
{
    *v = 0;
    for (int i = 0; i < 4; i++) {
        if (s[i] < '!' || s[i] > '{')
            return false;
        *v = *v * 91 + (uint32_t)(s[i] - '!');
    }
    return true;
}

/** Table, latitude, longitude (4 each), code, course and speed, type */
static bool compressed(const char *s, struct aprsPacket *p)
{
    uint32_t y, x;
    if (!base91(s + 1, &y) || !base91(s + 5, &x))
        return false;
    p->latitude = 90000000 - (int32_t)((uint64_t)y * 1000000 / 380926);
    p->longitude = (int32_t)((uint64_t)x * 1000000 / 190463) - 180000000;
    p->symbol[0] = s[0];
    p->symbol[1] = s[9];
    p->located = true;
    if (s[10] >= '!' && s[10] <= 'z' && s[11] >= '!'
        && ((s[12] - '!') & 0x18) != 0x10) {
        p->course = (uint16_t)((s[10] - '!') * 4);
        p->speed =
            (uint16_t)((powf(1.08f, (float)(s[11] - '!')) - 1.0f) * 1.852f
                       + 0.5f);
        p->moving = p->symbol[1] != '_';
    }
    return true;
}

/** A position in either form, and what is after it */
static bool position(const char *s, size_t n, struct aprsPacket *p)
{
    if (n >= 19 && s[0] >= '0' && s[0] <= '9') {
        if (!plain(s, p))
            return false;
        comment(s + 19, n - 19, p);
        return true;
    }
    if (n >= 13 && compressed(s, p)) {
        comment(s + 13, n - 13, p);
        return true;
    }
    return false;
}

/** Mic-E: half of the position is in the address it is sent to */
static bool micE(const char *to, const char *s, size_t n, struct aprsPacket *p)
{
    if (n < 9)
        return false;
    uint8_t digit[6];
    bool high[6];
    for (int i = 0; i < 6; i++) {
        const char c = to[i];
        high[i] = c >= 'P' && c <= 'Z';
        if (c >= '0' && c <= '9')
            digit[i] = (uint8_t)(c - '0');
        else if (c >= 'A' && c <= 'J')
            digit[i] = (uint8_t)(c - 'A');
        else if (c >= 'P' && c <= 'Y')
            digit[i] = (uint8_t)(c - 'P');
        else if (c == 'K' || c == 'L' || c == 'Z')
            digit[i] = 0;
        else
            return false;
    }
    int32_t degrees = (uint8_t)s[1] - 28 + (high[4] ? 100 : 0);
    if (degrees >= 180 && degrees <= 189)
        degrees -= 80;
    else if (degrees >= 190 && degrees <= 199)
        degrees -= 190;
    int32_t minutes = (uint8_t)s[2] - 28;
    if (minutes >= 60)
        minutes -= 60;
    const int32_t hundredths = (uint8_t)s[3] - 28;
    if (degrees < 0 || degrees > 179 || minutes < 0 || minutes > 59
        || hundredths < 0 || hundredths > 99)
        return false;
    const int32_t latM = (digit[2] * 10 + digit[3]) * 100 + digit[4] * 10
                       + digit[5];
    p->latitude = (digit[0] * 10 + digit[1]) * 1000000 + latM * 500 / 3;
    p->longitude = degrees * 1000000 + (minutes * 100 + hundredths) * 500 / 3;
    if (!high[3])
        p->latitude = -p->latitude;
    if (high[5])
        p->longitude = -p->longitude;
    p->located = true;

    const int32_t sp = (uint8_t)s[4] - 28, dc = (uint8_t)s[5] - 28,
                  se = (uint8_t)s[6] - 28;
    if (sp >= 0 && dc >= 0 && se >= 0) {
        int32_t speed = sp * 10 + dc / 10;
        int32_t course = dc % 10 * 100 + se;
        if (speed >= 800)
            speed -= 800;
        if (course >= 400)
            course -= 400;
        p->speed = knots(speed);
        p->course = (uint16_t)(course % 360);
        p->moving = true;
    }
    p->symbol[0] = s[8];
    p->symbol[1] = s[7];

    /* The kind of radio, then the height as xxx} */
    s += 9;
    n -= 9;
    if (n > 0 && strchr(">]`'", s[0]) != NULL) {
        s++;
        n--;
    }
    if (n >= 4 && s[3] == '}') {
        s += 4;
        n -= 4;
    }
    copyText(p->text, sizeof(p->text), s, n);
    return true;
}

/** @param to: the address it was sent to, 6 characters */
static bool information(const char *to, const char *s, size_t n,
                        struct aprsPacket *p)
{
    if (n == 0)
        return false;
    p->kind = APRS_POSITION;
    switch (s[0]) {
        case '!':
        case '=':
            if (position(s + 1, n - 1, p))
                return true;
            break;
        case '/':
        case '@': /* With the time, 7 characters */
            if (n > 8 && position(s + 8, n - 8, p))
                return true;
            break;
        case '`':
        case '\'':
            if (micE(to, s, n, p))
                return true;
            break;
        case ';': /* Name (9), alive or not, time */
            if (n > 18 && position(s + 18, n - 18, p)) {
                copyText(p->call, sizeof(p->call), s + 1, 9);
                if (p->kind == APRS_POSITION)
                    p->kind = APRS_OBJECT;
                return true;
            }
            break;
        case ')': { /* Name of 3 to 9, alive or not */
            size_t end = 4;
            while (end < n && end < 10 && s[end] != '!' && s[end] != '_')
                end++;
            if (end + 1 < n && position(s + end + 1, n - end - 1, p)) {
                copyText(p->call, sizeof(p->call), s + 1, end - 1);
                p->kind = APRS_OBJECT;
                return true;
            }
            break;
        }
        case ':': /* Addressee (9), the text, its number after { */
            if (n < 11 || s[10] != ':')
                break;
            p->kind = APRS_MESSAGE;
            copyText(p->to, sizeof(p->to), s + 1, 9);
            s += 11;
            n -= 11;
            for (size_t i = 0; i < n; i++)
                if (s[i] == '{')
                    n = i;
            copyText(p->text, sizeof(p->text), s, n);
            return true;
        case '>':
            p->kind = APRS_STATUS;
            if (n > 8 && s[7] == 'z' && number(s + 1, 6) >= 0) {
                s += 7;
                n -= 7;
            }
            copyText(p->text, sizeof(p->text), s + 1, n - 1);
            return true;
        default:
            break;
    }
    p->kind = APRS_OTHER;
    p->located = false;
    copyText(p->text, sizeof(p->text), s, n);
    return true;
}

/** An address as text, with its number. @return false for an odd one. */
static bool address(const uint8_t *a, char *text)
{
    size_t n = 0;
    for (int i = 0; i < 6; i++) {
        const char c = (char)(a[i] >> 1);
        if (c == ' ')
            continue;
        if (!(c >= '0' && c <= '9') && !(c >= 'A' && c <= 'Z'))
            return false;
        text[n++] = c;
    }
    const uint8_t number = a[6] >> 1 & 15;
    if (number != 0) {
        text[n++] = '-';
        if (number > 9)
            text[n++] = '1';
        text[n++] = (char)('0' + number % 10);
    }
    text[n] = '\0';
    return n > 0;
}

/** Relayed from elsewhere: CALL>TO,PATH:what it said */
static bool relayed(const char *s, size_t n, struct aprsPacket *p)
{
    char to[6] = { ' ', ' ', ' ', ' ', ' ', ' ' };
    size_t call = 0;
    while (call < n && s[call] != '>')
        call++;
    if (call == 0 || call > 9 || call == n)
        return false;
    size_t colon = call;
    while (colon < n && s[colon] != ':')
        colon++;
    if (colon == n)
        return false;
    for (size_t i = 0; i < 6; i++) {
        const char c = s[call + 1 + i];
        if (call + 1 + i >= colon || c == ',' || c == '-')
            break;
        to[i] = c;
    }
    copyText(p->via, sizeof(p->via), p->call, strlen(p->call));
    copyText(p->call, sizeof(p->call), s, call);
    return information(to, s + colon + 1, n - colon - 1, p);
}

bool aprs_parse(const uint8_t *frame, size_t length, struct aprsPacket *p)
{
    memset(p, 0, sizeof(*p));
    size_t end = 14;
    while (end <= length && !(frame[end - 1] & 1))
        end += 7;
    /* UI frames, without a protocol above them */
    if (end > 70 || end + 2 >= length || (frame[end] & 0xEF) != 0x03
        || frame[end + 1] != 0xF0 || !address(frame + 7, p->call))
        return false;
    /* The last digipeater that has sent it on */
    for (size_t i = 14; i < end; i += 7)
        if (frame[i + 6] & 0x80)
            address(frame + i, p->via);

    char to[6];
    for (int i = 0; i < 6; i++)
        to[i] = (char)(frame[i] >> 1);
    const char *s = (const char *)frame + end + 2;
    const size_t n = length - end - 2;
    if (s[0] == '}')
        return relayed(s + 1, n - 1, p);
    return information(to, s, n, p);
}

/* ---- Out of the audio ---- */

static uint16_t checksum(const uint8_t *data, size_t length)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < length; i++) {
        crc ^= data[i];
        for (int k = 0; k < 8; k++)
            crc = (uint16_t)((crc & 1) ? crc >> 1 ^ 0x8408 : crc >> 1);
    }
    return (uint16_t)~crc;
}

/** Take a bit. @return true when a frame ended whole. */
static bool sliceBit(struct aprsSlicer *s, uint8_t level)
{
    /* No change of tone is a 1 */
    const uint8_t bit = level == s->level;
    s->level = level;
    s->bits = (uint8_t)(s->bits >> 1 | bit << 7);

    if (s->bits == 0x7E) {
        /* A flag: 7 bits of it are in the byte being put together */
        const bool whole = s->inside && s->count == 7 && s->length >= 18;
        s->inside = true;
        s->count = 0;
        s->ones = 0;
        const uint16_t length = s->length;
        s->length = 0;
        if (!whole)
            return false;
        const uint16_t crc = (uint16_t)(s->frame[length - 2]
                                        | s->frame[length - 1] << 8);
        if (checksum(s->frame, length - 2u) != crc)
            return false;
        s->length = length;
        return true;
    }
    if (!s->inside)
        return false;
    if (bit) {
        if (++s->ones > 6) {
            s->inside = false; /* Never in a frame */
            return false;
        }
    } else {
        const bool stuffed = s->ones == 5;
        s->ones = 0;
        if (stuffed)
            return false;
    }
    s->byte = (uint8_t)(s->byte >> 1 | bit << 7);
    if (++s->count == 8) {
        s->count = 0;
        if (s->length == APRS_FRAME)
            s->inside = false;
        else
            s->frame[s->length++] = s->byte;
    }
    return false;
}

bool aprs_sample(struct aprs *a, float sample, struct aprsPacket *p)
{
    /* The high tone arrives weaker or stronger than the low one: stations
     * differ, and so do the filters on the way */
    static const float gain[APRS_SLICERS] = { 0.6f, 1.2f, 2.4f };
    float mark, space;
    bool found = false;

    a->now++;
    afsk_sample(&a->tones, sample, &mark, &space);
    for (int i = 0; i < APRS_SLICERS; i++) {
        struct aprsSlicer *s = &a->slicer[i];
        const int bit = afskClock_sample(&s->clock, mark > space * gain[i]);
        if (bit < 0 || !sliceBit(s, (uint8_t)bit))
            continue;
        const size_t length = s->length - 2u;
        const uint16_t crc = (uint16_t)(s->frame[length]
                                        | s->frame[length + 1] << 8);
        s->length = 0;
        /* The other slicers have it at about the same time */
        if (a->any && crc == a->lastCrc && a->now - a->lastAt < AFSK_RATE / 4)
            continue;
        a->any = true;
        a->lastCrc = crc;
        a->lastAt = a->now;
        found = aprs_parse(s->frame, length, p) || found;
    }
    return found;
}

/* ---- In words ---- */

const char *aprs_symbol(const char symbol[2])
{
    static const struct {
        char code;
        const char *name;
    } names[] = {
        { '!', "Police" },     { '#', "Digipeater" }, { '$', "Telephone" },
        { '&', "Gateway" },    { '\'', "Aircraft" },  { '-', "House" },
        { '<', "Motorcycle" }, { '>', "Car" },        { 'O', "Balloon" },
        { 'R', "Camper" },     { 'S', "Shuttle" },    { 'U', "Bus" },
        { 'X', "Helicopter" }, { 'Y', "Sailboat" },   { '[', "On foot" },
        { '^', "Aircraft" },   { '_', "Weather" },    { 'a', "Ambulance" },
        { 'b', "Bicycle" },    { 'f', "Fire truck" }, { 'j', "Jeep" },
        { 'k', "Truck" },      { 'r', "Repeater" },   { 's', "Boat" },
        { 'u', "Lorry" },      { 'v', "Van" },        { 'y', "House" },
    };
    /* The other table draws most of them differently */
    if (symbol[0] != '/' && strchr("#&>_ks", symbol[1]) == NULL)
        return NULL;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (names[i].code == symbol[1])
            return names[i].name;
    return NULL;
}

uint32_t aprs_distance(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2,
                       uint16_t *bearing)
{
    const float RAD = 3.14159265f / 180e6f;
    const float a = (float)lat1 * RAD, b = (float)lat2 * RAD;
    /* From the whole numbers: close places would be lost in a float */
    const float dy = (float)(lat2 - lat1) * RAD;
    int64_t turn = (int64_t)lon2 - lon1;
    if (turn > 180000000)
        turn -= 360000000;
    else if (turn < -180000000)
        turn += 360000000;
    const float dx = (float)turn * RAD;

    const float sy = sinf(dy / 2), sx = sinf(dx / 2);
    float h = sy * sy + cosf(a) * cosf(b) * sx * sx;
    if (h > 1.0f)
        h = 1.0f;
    if (bearing != NULL) {
        /* sin(b) cos(a) - cos(b) sin(a) is sin(dy): kept exact */
        const float y = sinf(dx) * cosf(b);
        const float x = sinf(dy) + 2 * sinf(a) * cosf(b) * sx * sx;
        int d = (int)lroundf(atan2f(y, x) * 180.0f / 3.14159265f);
        *bearing = (uint16_t)((d + 360) % 360);
    }
    return (uint32_t)(2 * 6371000.0f * asinf(sqrtf(h)));
}
