/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "core/chlist.h"
#include "hwconfig.h"
#ifdef CONFIG_MEMZONE
#include "core/memzone.h"
#endif

#define CHANNEL_SIZE 20
#define FILTER_SIZE 4
#define ID_SIZE 12
#define LA_SIZE 8
#define RANGE_SIZE 20
#define DMR_HEADER_SIZE 20
#define DMR_VERSION 2
#define DMR_SIZE 8
#define DMR_KEY_SIZE 8
#define TGF_HEADER_SIZE 16
#define TGF_VERSION 1
#define TGF_SIZE 8
/* A talkgroup in every filter, as TF_EVERY in scripts/chlist.py */
#define TGF_EVERY 0x7ffffffeu
#define KEYS_HEADER_SIZE 16
/* KEYS v2 (0.7.0): 40-byte records, a key of up to 32 bytes (TETRA TEA,
 * AES-256). v1 (0.6.0 and before): 12-byte records, a 5-byte key; still
 * read, so a list made before keeps its keys and the zones after them. */
#define KEYS_VERSION 2
#define KEYS_SIZE 40
#define KEYS_KEY_BYTES 32
#define KEYS_V1_SIZE 12
#define ZONE_HEADER_SIZE 16
#define ZONE_VERSION 1
#define ZONE_SIZE 8

/* The image in use, NULL if none */
static const uint8_t *img;
static uint32_t strOffset;
static uint16_t nChannels, nFilters, nIds, nLas, nRanges;
static uint32_t channelsAt, filtersAt, idsAt, lasAt, rangesAt;
static const uint8_t *dmrImg;  /* The DMR contacts extension, NULL if none */
static uint16_t nDmr, nDmrKeys;
static const uint8_t *tgfImg;  /* The talkgroup filters, NULL if none */
static uint16_t nTgf;
static const uint8_t *keysImg; /* The privacy keys, NULL if none */
static uint16_t nKeys;
static uint8_t keysRec;        /* KEYS_SIZE, or KEYS_V1_SIZE for a v1 list */
static const uint8_t *zoneImg; /* The zones, NULL if none */
static uint16_t nZones, nZoneIdx;
#ifdef CONFIG_CHLIST_PLACES
#define PLACE_HEADER_SIZE 16
#define PLACE_SIZE 12
static const uint8_t *placeImg; /* The places, NULL if none */
static uint16_t nPlaces;
#endif

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

uint32_t chlist_crc32(const void *data, size_t len)
{
    const uint8_t *p = data;
    uint32_t crc = 0xffffffffu;

    while (len--) {
        crc ^= *p++;
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }

    return ~crc;
}

/** A string reference of a candidate image: inside the string table */
static bool strOk(uint32_t strAt, uint32_t size, uint32_t ref)
{
    return ref < size - strAt;
}

/**
 * A range's name format: exactly one %u, with optional flags 0 or -, and a
 * width of up to two digits; %% allowed.
 */
static bool formatOk(const char *f)
{
    unsigned conversions = 0;

    while (*f != '\0') {
        if (*f++ != '%')
            continue;
        if (*f == '%') {
            f++;
            continue;
        }
        while (*f == '0' || *f == '-')
            f++;
        for (int d = 0; d < 2 && *f >= '0' && *f <= '9'; d++)
            f++;
        if (*f != 'u')
            return false;
        f++;
        conversions++;
    }

    return conversions == 1;
}

/**
 * Use the DMR contacts extension after the image, if a valid one is there.
 *
 * @param ext: where it would start.
 * @param room: bytes readable from ext.
 */
static void openDmr(const uint8_t *ext, size_t room)
{
    dmrImg = NULL;
    nDmr = nDmrKeys = 0;
    if (room < DMR_HEADER_SIZE || memcmp(ext, "DMRC", 4) != 0
        || rd16(ext + 4) != DMR_VERSION)
        return;

    uint16_t n = rd16(ext + 6);
    uint16_t nk = rd16(ext + 16);
    uint32_t size = rd32(ext + 8);
    uint32_t strAt = DMR_HEADER_SIZE + (uint32_t)n * DMR_SIZE
                   + (uint32_t)nk * DMR_KEY_SIZE;
    if (size > room || strAt >= size || ext[size - 1] != '\0')
        return;
    if (chlist_crc32(ext + DMR_HEADER_SIZE, size - DMR_HEADER_SIZE)
        != rd32(ext + 12))
        return;
    for (unsigned i = 0; i < n; i++) {
        if (!strOk(strAt, size, rd32(ext + DMR_HEADER_SIZE + i * DMR_SIZE + 4)))
            return;
    }

    dmrImg = ext;
    nDmr = n;
    nDmrKeys = nk;
}

/**
 * Use the talkgroup filters after the DMR extension, if valid ones are
 * there.
 *
 * @param ext: where they would start.
 * @param room: bytes readable from ext.
 */
static void openTgf(const uint8_t *ext, size_t room)
{
    tgfImg = NULL;
    nTgf = 0;
    if (room < TGF_HEADER_SIZE || memcmp(ext, "TGFM", 4) != 0
        || rd16(ext + 4) != TGF_VERSION)
        return;
    uint16_t n = rd16(ext + 6);
    uint32_t size = rd32(ext + 8);
    if (size > room || size != TGF_HEADER_SIZE + (uint32_t)n * TGF_SIZE)
        return;
    if (chlist_crc32(ext + TGF_HEADER_SIZE, size - TGF_HEADER_SIZE)
        != rd32(ext + 12))
        return;
    tgfImg = ext;
    nTgf = n;
}

/**
 * Use the privacy keys after the talkgroup filters, if valid ones are there.
 *
 * @param ext: where they would start.
 * @param room: bytes readable from ext.
 */
static void openKeys(const uint8_t *ext, size_t room)
{
    keysImg = NULL;
    nKeys = 0;
    if (room < KEYS_HEADER_SIZE || memcmp(ext, "KEYS", 4) != 0)
        return;
    uint16_t ver = rd16(ext + 4);
    uint8_t rec = (ver == KEYS_VERSION) ? KEYS_SIZE
                : (ver == 1)            ? KEYS_V1_SIZE
                                        : 0;
    if (rec == 0)
        return;
    uint16_t n = rd16(ext + 6);
    uint32_t size = rd32(ext + 8);
    if (size > room || size != KEYS_HEADER_SIZE + (uint32_t)n * rec)
        return;
    if (chlist_crc32(ext + KEYS_HEADER_SIZE, size - KEYS_HEADER_SIZE)
        != rd32(ext + 12))
        return;
    keysImg = ext;
    nKeys = n;
    keysRec = rec;
}

/**
 * Use the zones after the privacy keys, if valid ones are there.
 *
 * @param ext: where they would start.
 * @param room: bytes readable from ext.
 */
static void openZones(const uint8_t *ext, size_t room)
{
    zoneImg = NULL;
    nZones = nZoneIdx = 0;
    if (room < ZONE_HEADER_SIZE || memcmp(ext, "ZONE", 4) != 0
        || rd16(ext + 4) != ZONE_VERSION)
        return;
    uint16_t n = rd16(ext + 6);
    uint32_t size = rd32(ext + 8);
    if (size > room || size < ZONE_HEADER_SIZE + (uint32_t)n * ZONE_SIZE
        || ext[size - 1] != '\0')
        return;
    if (chlist_crc32(ext + ZONE_HEADER_SIZE, size - ZONE_HEADER_SIZE)
        != rd32(ext + 12))
        return;
    /* Channel indexes after the records, names after them */
    uint32_t total = 0;
    for (unsigned i = 0; i < n; i++) {
        const uint8_t *r = ext + ZONE_HEADER_SIZE + i * ZONE_SIZE;
        if (rd16(r + 4) != total)
            return;
        total += rd16(r + 6);
    }
    uint32_t namesAt = ZONE_HEADER_SIZE + (uint32_t)n * ZONE_SIZE + 2 * total;
    if (namesAt >= size)
        return;
    for (unsigned i = 0; i < n; i++) {
        uint32_t ref = rd32(ext + ZONE_HEADER_SIZE + i * ZONE_SIZE);
        if (namesAt + ref >= size)
            return;
    }
    zoneImg = ext;
    nZones = n;
    nZoneIdx = (uint16_t)total;
}

#ifdef CONFIG_CHLIST_PLACES
/** Use the places after the zones extension at ext, if valid ones are there */
static void openPlaces(const uint8_t *ext, size_t room)
{
    placeImg = NULL;
    nPlaces = 0;
    /* Past the zones extension, which may hold no zone */
    if (room < ZONE_HEADER_SIZE || memcmp(ext, "ZONE", 4) != 0)
        return;
    uint32_t at = rd32(ext + 8);
    if (at < ZONE_HEADER_SIZE || at > room - 3)
        return;
    at = (at + 3u) & ~3u;
    ext += at;
    room -= at;
    if (room < PLACE_HEADER_SIZE || memcmp(ext, "PLAC", 4) != 0
        || rd16(ext + 4) != 1)
        return;
    uint16_t n = rd16(ext + 6);
    uint32_t size = rd32(ext + 8);
    if (size > room || size != PLACE_HEADER_SIZE + (uint32_t)n * PLACE_SIZE
        || chlist_crc32(ext + PLACE_HEADER_SIZE, size - PLACE_HEADER_SIZE)
               != rd32(ext + 12))
        return;
    placeImg = ext;
    nPlaces = n;
}
#endif

int chlist_open(const void *image, size_t maxSize)
{
    const uint8_t *p = image;

    chlist_close();
    if (p == NULL || maxSize < CHLIST_HEADER_SIZE)
        return -1;
    if (memcmp(p, "OCHL", 4) != 0)
        return -1;
    if (rd16(p + 4) < CHLIST_VERSION_MIN || rd16(p + 4) > CHLIST_VERSION
        || rd16(p + 6) != CHLIST_HEADER_SIZE)
        return -2;

    uint32_t size = rd32(p + 8);
    uint16_t nc = rd16(p + 16), nf = rd16(p + 18), ni = rd16(p + 20);
    uint16_t nl = rd16(p + 22), nr = rd16(p + 24);
    uint32_t strAt = rd32(p + 28);

    /* Records fill the space up to the strings, which end the image */
    uint32_t end = CHLIST_HEADER_SIZE + (uint32_t)nc * CHANNEL_SIZE
                 + (uint32_t)nf * FILTER_SIZE + (uint32_t)ni * ID_SIZE
                 + (uint32_t)nl * LA_SIZE + (uint32_t)nr * RANGE_SIZE;
    if (size > maxSize || nf > CHLIST_MAX_FILTERS || strAt != end
        || strAt >= size || p[size - 1] != '\0')
        return -3;

    if (chlist_crc32(p + CHLIST_HEADER_SIZE, size - CHLIST_HEADER_SIZE)
        != rd32(p + 12))
        return -4;

    /* Every name inside the string table, every range format safe */
    uint32_t at = CHLIST_HEADER_SIZE;
    for (unsigned i = 0; i < nc; i++, at += CHANNEL_SIZE) {
        if (!strOk(strAt, size, rd32(p + at + 8)))
            return -5;
    }
    for (unsigned i = 0; i < nf; i++, at += FILTER_SIZE) {
        if (!strOk(strAt, size, rd32(p + at)))
            return -5;
    }
    for (unsigned i = 0; i < ni; i++, at += ID_SIZE) {
        if (!strOk(strAt, size, rd32(p + at + 4)))
            return -5;
    }
    for (unsigned i = 0; i < nl; i++, at += LA_SIZE) {
        if (!strOk(strAt, size, rd32(p + at + 4)))
            return -5;
    }
    for (unsigned i = 0; i < nr; i++, at += RANGE_SIZE) {
        uint32_t ref = rd32(p + at + 8);
        if (!strOk(strAt, size, ref)
            || !formatOk((const char *)p + strAt + ref))
            return -5;
    }

    nChannels = nc;
    nFilters = nf;
    nIds = ni;
    nLas = nl;
    nRanges = nr;
    channelsAt = CHLIST_HEADER_SIZE;
    filtersAt = channelsAt + (uint32_t)nc * CHANNEL_SIZE;
    idsAt = filtersAt + (uint32_t)nf * FILTER_SIZE;
    lasAt = idsAt + (uint32_t)ni * ID_SIZE;
    rangesAt = lasAt + (uint32_t)nl * LA_SIZE;
    strOffset = strAt;
    img = p;

    uint32_t extAt = (size + 3u) & ~3u;
    if (extAt < maxSize)
        openDmr(p + extAt, maxSize - extAt);
    if (dmrImg != NULL) {
        /* The talkgroup filters follow the DMR extension */
        uint32_t tgfAt = extAt + ((rd32(dmrImg + 8) + 3u) & ~3u);
        if (tgfAt < maxSize)
            openTgf(p + tgfAt, maxSize - tgfAt);
        if (tgfImg != NULL) {
            /* The keys follow the talkgroup filters */
            uint32_t keysAt = tgfAt + ((rd32(tgfImg + 8) + 3u) & ~3u);
            if (keysAt < maxSize)
                openKeys(p + keysAt, maxSize - keysAt);
            if (keysImg != NULL) {
                /* The zones follow the keys */
                uint32_t zoneAt = keysAt + ((rd32(keysImg + 8) + 3u) & ~3u);
                if (zoneAt < maxSize) {
                    openZones(p + zoneAt, maxSize - zoneAt);
#ifdef CONFIG_CHLIST_PLACES
                    openPlaces(p + zoneAt, maxSize - zoneAt);
#endif
                }
            }
        }
    }

    return 0;
}

void chlist_close(void)
{
    img = NULL;
#ifdef CONFIG_CHLIST_PLACES
    placeImg = NULL;
    nPlaces = 0;
#endif
    nChannels = nFilters = nIds = nLas = nRanges = 0;
    dmrImg = NULL;
    nDmr = nDmrKeys = 0;
    tgfImg = NULL;
    nTgf = 0;
    keysImg = NULL;
    nKeys = 0;
    zoneImg = NULL;
    nZones = nZoneIdx = 0;
}

bool chlist_valid(void)
{
    return img != NULL;
}

static const char *str(uint32_t ref)
{
    return (const char *)img + strOffset + ref;
}

size_t chlist_channelCount(void)
{
    return nChannels;
}

size_t chlist_filterCount(void)
{
    return nFilters;
}

size_t chlist_idCount(void)
{
    return nIds;
}

size_t chlist_laCount(void)
{
    return nLas;
}

size_t chlist_rangeCount(void)
{
    return nRanges;
}

bool chlist_channel(size_t i, struct chlistChannel *out)
{
    if (i >= nChannels)
        return false;

    const uint8_t *r = img + channelsAt + i * CHANNEL_SIZE;
    out->rxHz = rd32(r);
    out->txHz = rd32(r + 4);
    out->name = str(rd32(r + 8));
    out->mode = r[12];
    out->bandwidth = r[13];
    out->flags = r[14];
    out->rxTone = r[15];
    out->txTone = r[16];
    out->toneFlags = r[17]; /* 0 in images from before DCS */
    out->spare = (uint16_t)(r[18] | (r[19] << 8)); /* 0 in older images */
    return true;
}

bool chlist_p25ChannelTx(const char *name, uint32_t hz, uint16_t *tg,
                         uint32_t *id)
{
    if (name == NULL || name[0] == '\0')
        return false;
    for (size_t i = 0; i < nChannels; i++) {
        struct chlistChannel c;
        if (!chlist_channel(i, &c) || c.mode != CHLIST_MODE_P25 || c.rxHz != hz
            || strncmp(c.name, name, CHLIST_NAME_CMP) != 0)
            continue;
        uint16_t t = (uint16_t)(c.rxTone | (c.txTone << 8));
        if (t == 0)
            return false;
        *tg = t;
        *id = (uint32_t)c.toneFlags | ((uint32_t)c.spare << 8);
        return true;
    }
    return false;
}

bool chlist_p25ChannelNac(const char *name, uint32_t hz, uint16_t *nac)
{
    if (name == NULL || name[0] == '\0')
        return false;
    for (size_t i = 0; i < nChannels; i++) {
        struct chlistChannel c;
        if (!chlist_channel(i, &c) || c.mode != CHLIST_MODE_P25 || c.rxHz != hz
            || strncmp(c.name, name, CHLIST_NAME_CMP) != 0)
            continue;
        uint16_t v = (uint16_t)((c.bandwidth >> 1) | ((c.flags >> 3) << 7));
        if (v == 0)
            return false;
        *nac = (uint16_t)(v - 1);
        return true;
    }
    return false;
}

const char *chlist_filterName(size_t i)
{
    if (i >= nFilters)
        return NULL;

    return str(rd32(img + filtersAt + i * FILTER_SIZE));
}

bool chlist_id(size_t i, struct chlistId *out)
{
    if (i >= nIds)
        return false;

    const uint8_t *r = img + idsAt + i * ID_SIZE;
    uint32_t ssi = rd32(r);
    out->ssi = ssi & 0xffffff;
    out->priority = (uint8_t)((ssi >> 24) & 15);
    out->issi = ((ssi >> 28) & 1) != 0;
    out->name = str(rd32(r + 4));
    out->filters = rd32(r + 8);
    return true;
}

bool chlist_la(size_t i, struct chlistLa *out)
{
    if (i >= nLas)
        return false;

    const uint8_t *r = img + lasAt + i * LA_SIZE;
    out->la = rd16(r);
    out->name = str(rd32(r + 4));
    return true;
}

bool chlist_range(size_t i, struct chlistRange *out)
{
    if (i >= nRanges)
        return false;

    const uint8_t *r = img + rangesAt + i * RANGE_SIZE;
    uint32_t first = rd32(r);
    out->first = first & 0xffffff;
    out->priority = (uint8_t)((first >> 24) & 15);
    out->last = rd32(r + 4) & 0xffffff;
    out->format = str(rd32(r + 8));
    out->base = rd32(r + 12);
    out->filters = rd32(r + 16);
    return true;
}

size_t chlist_dmrCount(void)
{
    return nDmr;
}

bool chlist_dmrContact(size_t i, uint32_t *id, const char **name)
{
    uint32_t strAt = DMR_HEADER_SIZE + (uint32_t)nDmr * DMR_SIZE
                   + (uint32_t)nDmrKeys * DMR_KEY_SIZE;
    /* The i-th DMR name: NXDN's (CHLIST_NXDN_NAME) share the table */
    for (size_t n = 0; n < nDmr; n++) {
        const uint8_t *r = dmrImg + DMR_HEADER_SIZE + n * DMR_SIZE;
        if ((rd32(r) & 0xff000000u) != 0)
            continue;
        if (i-- == 0) {
            *id = rd32(r) & 0xffffff;
            *name = (const char *)dmrImg + strAt + rd32(r + 4);
            return true;
        }
    }
    return false;
}

bool chlist_nameAt(size_t i, uint32_t *key, const char **name)
{
    uint32_t strAt = DMR_HEADER_SIZE + (uint32_t)nDmr * DMR_SIZE
                   + (uint32_t)nDmrKeys * DMR_KEY_SIZE;
    if (dmrImg == NULL || i >= nDmr)
        return false;
    const uint8_t *r = dmrImg + DMR_HEADER_SIZE + i * DMR_SIZE;
    *key = rd32(r);
    *name = (const char *)dmrImg + strAt + rd32(r + 4);
    return true;
}

bool chlist_dmrKey(size_t channel, uint8_t key[5], uint8_t *keyId)
{
    const uint8_t *keys = dmrImg + DMR_HEADER_SIZE + (uint32_t)nDmr * DMR_SIZE;
    for (unsigned i = 0; i < nDmrKeys; i++) {
        const uint8_t *r = keys + i * DMR_KEY_SIZE;
        if (rd16(r) == channel) {
            *keyId = r[2];
            memcpy(key, r + 3, 5);
            return true;
        }
    }
    return false;
}

/* The name of an entry of the names table: its ID, in its top byte 0 for
 * DMR, CHLIST_NXDN_NAME for NXDN */
static const char *nameOf(uint32_t key)
{
    uint32_t strAt = DMR_HEADER_SIZE + (uint32_t)nDmr * DMR_SIZE
                   + (uint32_t)nDmrKeys * DMR_KEY_SIZE;
    for (unsigned i = 0; i < nDmr; i++) {
        const uint8_t *r = dmrImg + DMR_HEADER_SIZE + i * DMR_SIZE;
        if (rd32(r) == key)
            return (const char *)dmrImg + strAt + rd32(r + 4);
    }
    return NULL;
}

const char *chlist_dmrName(uint32_t id)
{
    return nameOf(id & 0xffffff);
}

const char *chlist_nxdnName(uint32_t id)
{
    return nameOf((id & 0xffff) | CHLIST_NXDN_NAME);
}

bool chlist_p25Talkgroup(uint32_t tg, const char **name, uint8_t *priority,
                         bool *skip, bool *encrypted)
{
    uint32_t strAt = DMR_HEADER_SIZE + (uint32_t)nDmr * DMR_SIZE
                   + (uint32_t)nDmrKeys * DMR_KEY_SIZE;
    uint32_t key = (tg & 0xffffff) | CHLIST_P25_NAME;
    for (unsigned i = 0; i < nDmr; i++) {
        const uint8_t *r = dmrImg + DMR_HEADER_SIZE + i * DMR_SIZE;
        uint32_t v = rd32(r);
        if ((v & 0x03ffffffu) != key)
            continue;
        if (name != NULL)
            *name = (const char *)dmrImg + strAt + rd32(r + 4);
        if (priority != NULL)
            *priority = (uint8_t)((v >> CHLIST_P25_PRIO_SHIFT) & 15);
        if (skip != NULL)
            *skip = (v & CHLIST_P25_SKIP) != 0;
        if (encrypted != NULL)
            *encrypted = (v & CHLIST_P25_ENC) != 0;
        return true;
    }
    return false;
}

/* The filter mask of a talkgroup filters entry, by its key: the ID and its
 * mode's bit, as in the DMR extension */
static uint32_t tgFilters(uint32_t key)
{
    for (unsigned i = 0; i < nTgf; i++) {
        const uint8_t *r = tgfImg + TGF_HEADER_SIZE + i * TGF_SIZE;
        if (rd32(r) == key)
            return rd32(r + 4);
    }
    return 0;
}

uint32_t chlist_nxdnFilters(uint32_t id)
{
    return tgFilters((id & 0xffff) | CHLIST_NXDN_NAME);
}

uint32_t chlist_p25Filters(uint32_t tg)
{
    return tgFilters((tg & 0xffff) | CHLIST_P25_NAME);
}

bool chlist_tgPasses(uint32_t mode, uint32_t id, size_t filter)
{
    if (filter == 0 || filter > CHLIST_MAX_FILTERS)
        return true;
    /* A filter none of the mode's talkgroups is in does not apply to it */
    if (!chlist_filterUsed(mode, filter))
        return true;
    return (tgFilters((id & 0xffff) | mode) & (1u << filter)) != 0;
}

bool chlist_filterUsed(uint32_t mode, size_t filter)
{
    if (filter == 0 || filter > CHLIST_MAX_FILTERS)
        return false;
    for (unsigned i = 0; i < nTgf; i++) {
        const uint8_t *r = tgfImg + TGF_HEADER_SIZE + i * TGF_SIZE;
        uint32_t mask = rd32(r + 4);
        /* In every filter (TF_EVERY): that does not make a filter the
         * mode's, else the other modes' filters would all be */
        if ((mask & TGF_EVERY) == TGF_EVERY)
            continue;
        if ((rd32(r) & 0xff000000u) == mode && (mask & (1u << filter)) != 0)
            return true;
    }
    return false;
}

size_t chlist_keyCount(void)
{
    return nKeys;
}

bool chlist_channelKey(size_t channel, uint8_t proto, uint8_t *alg,
                       uint8_t *keyId, uint8_t key[32])
{
    /* Pass 0: the channel's own keys; pass 1: those for every channel */
    for (int pass = 0; pass < 2; pass++) {
        uint16_t want = (pass == 0) ? (uint16_t)channel : CHLIST_KEY_EVERY;
        if (pass == 0 && channel >= CHLIST_KEY_EVERY)
            continue;
        for (unsigned i = 0; i < nKeys; i++) {
            const uint8_t *r = keysImg + KEYS_HEADER_SIZE + i * keysRec;
            if (rd16(r) == want && r[2] == proto) {
                *alg = r[3];
                *keyId = r[4];
                memset(key, 0, KEYS_KEY_BYTES);
                memcpy(key, r + 6, (keysRec == KEYS_SIZE) ? KEYS_KEY_BYTES : 5);
                return true;
            }
        }
    }
    return false;
}

bool chlist_key(size_t channel, uint8_t proto, uint8_t keyId, uint8_t *alg,
                uint8_t key[32])
{
    /* Pass 0: the channel's own keys; pass 1: those for every channel */
    for (int pass = 0; pass < 2; pass++) {
        uint16_t want = (pass == 0) ? (uint16_t)channel : CHLIST_KEY_EVERY;
        if (pass == 0 && channel >= CHLIST_KEY_EVERY)
            continue;
        for (unsigned i = 0; i < nKeys; i++) {
            const uint8_t *r = keysImg + KEYS_HEADER_SIZE + i * keysRec;
            if (rd16(r) == want && r[2] == proto && r[4] == keyId) {
                *alg = r[3];
                memset(key, 0, KEYS_KEY_BYTES);
                memcpy(key, r + 6, (keysRec == KEYS_SIZE) ? KEYS_KEY_BYTES : 5);
                return true;
            }
        }
    }
    return false;
}

uint8_t chlist_keyLen(size_t channel, uint8_t proto, uint8_t keyId)
{
    for (int pass = 0; pass < 2; pass++) {
        uint16_t want = (pass == 0) ? (uint16_t)channel : CHLIST_KEY_EVERY;
        if (pass == 0 && channel >= CHLIST_KEY_EVERY)
            continue;
        for (unsigned i = 0; i < nKeys; i++) {
            const uint8_t *r = keysImg + KEYS_HEADER_SIZE + i * keysRec;
            if (rd16(r) == want && r[2] == proto && r[4] == keyId)
                return (keysRec == KEYS_SIZE) ? r[5] : 5;
        }
    }
    return 0;
}

bool chlist_extension(unsigned which, const uint8_t **p, size_t *len)
{
    const uint8_t *ext = (which == 0) ? dmrImg : (which == 1) ? tgfImg : NULL;

    if (img == NULL || ext == NULL)
        return false;
    *p = ext;
    *len = rd32(ext + 8);
    return true;
}

size_t chlist_dmrKeyCount(void)
{
    return nDmrKeys;
}

bool chlist_dmrKeyAt(size_t i, uint16_t *channel, uint8_t *keyId,
                     uint8_t key[5])
{
    if (i >= nDmrKeys)
        return false;
    const uint8_t *r = dmrImg + DMR_HEADER_SIZE + (uint32_t)nDmr * DMR_SIZE
                     + i * DMR_KEY_SIZE;
    *channel = rd16(r);
    *keyId = r[2];
    memcpy(key, r + 3, 5);
    return true;
}

bool chlist_keyAt(size_t i, uint16_t *channel, uint8_t *proto, uint8_t *alg,
                  uint8_t *keyId, uint8_t *keyLen, uint8_t key[32])
{
    if (i >= nKeys)
        return false;
    const uint8_t *r = keysImg + KEYS_HEADER_SIZE + i * keysRec;
    *channel = rd16(r);
    *proto = r[2];
    *alg = r[3];
    *keyId = r[4];
    memset(key, 0, KEYS_KEY_BYTES);
    if (keysRec == KEYS_SIZE) {
        *keyLen = r[5];
        memcpy(key, r + 6, KEYS_KEY_BYTES);
    } else {
        /* v1: 5 bytes of key, its length by the algorithm */
        *keyLen = (r[3] == 1) ? 2 : (r[3] == 2) ? 1 : 5;
        memcpy(key, r + 6, 5);
    }
    return true;
}

int chlist_find(const char *name, size_t nameSize, uint8_t mode)
{
    if (name == NULL || nameSize == 0 || name[0] == '\0')
        return -1;
    /* The name may be a copy cut short to nameSize - 1 characters */
    size_t len = strnlen(name, nameSize);
    bool cut = (len >= nameSize - 1);
    for (size_t i = 0; i < nChannels; i++) {
        struct chlistChannel c;
        if (chlist_channel(i, &c) && c.mode == mode
            && strncmp(c.name, name, len) == 0 && (cut || c.name[len] == '\0'))
            return (int)i;
    }
    return -1;
}

/* A channel of a zone: its index, of the z-th zone of the image */
static uint16_t zoneMember(size_t z, size_t i)
{
    uint16_t first = rd16(zoneImg + ZONE_HEADER_SIZE + z * ZONE_SIZE + 4);
    return rd16(zoneImg + ZONE_HEADER_SIZE + (uint32_t)nZones * ZONE_SIZE
                + 2u * (first + i));
}

static size_t zoneMembers(size_t z)
{
    return rd16(zoneImg + ZONE_HEADER_SIZE + z * ZONE_SIZE + 6);
}

#ifdef CONFIG_M17
static bool zoneShows(size_t z, size_t i)
{
    (void)z;
    (void)i;
    return true;
}
#else
/* Without M17 its channels are passed over in zones, and a zone of nothing
 * else is not there */
#define M17_MODE 3 /* OPMODE_M17 in rtx.h */

static bool zoneShows(size_t z, size_t i)
{
    uint16_t c = zoneMember(z, i);
    return c >= nChannels
        || img[channelsAt + (uint32_t)c * CHANNEL_SIZE + 12] != M17_MODE;
}
#endif

static size_t shownIn(size_t z)
{
    size_t n = 0;
    for (size_t i = 0; i < zoneMembers(z); i++)
        n += zoneShows(z, i) ? 1 : 0;
    return n;
}

/* The image's zone that is shown as the z-th, -1 past the last */
static int imageZone(size_t z)
{
    if (img == NULL || zoneImg == NULL)
        return -1;
    for (size_t i = 0; i < nZones; i++)
        if (shownIn(i) != 0 && z-- == 0)
            return (int)i;
    return -1;
}

/* The list's zones */
static size_t imageZones(void)
{
    size_t n = 0;
    while (imageZone(n) >= 0)
        n++;
    return n;
}

static const char *imageZoneName(size_t z)
{
    const int at = imageZone(z);
    if (at < 0)
        return NULL;
    uint32_t namesAt = ZONE_HEADER_SIZE + (uint32_t)nZones * ZONE_SIZE
                     + 2u * nZoneIdx;
    return (const char *)zoneImg + namesAt
           + rd32(zoneImg + ZONE_HEADER_SIZE + (size_t)at * ZONE_SIZE);
}

static size_t imageZoneSize(size_t z)
{
    const int at = imageZone(z);
    return (at < 0) ? 0 : shownIn((size_t)at);
}

static int imageZoneChannel(size_t z, size_t i)
{
    const int at = imageZone(z);
    if (at < 0)
        return -1;
    for (size_t k = 0; k < zoneMembers((size_t)at); k++) {
        if (zoneShows((size_t)at, k) && i-- == 0) {
            uint16_t c = zoneMember((size_t)at, k);
            return (c < nChannels) ? c : -1;
        }
    }
    return -1;
}

/* Before them the radio's own (core/memzone.h), of its saved channels, which
 * come after the list's channels */
static size_t ownZones(void)
{
#ifdef CONFIG_MEMZONE
    return memzone_count();
#else
    return 0;
#endif
}

size_t chlist_zoneCount(void)
{
    return ownZones() + imageZones();
}

const char *chlist_zoneName(size_t z)
{
    const size_t own = ownZones();
#ifdef CONFIG_MEMZONE
    if (z < own)
        return memzone_name((uint8_t)z);
#endif
    return imageZoneName(z - own);
}

size_t chlist_zoneSize(size_t z)
{
    const size_t own = ownZones();
#ifdef CONFIG_MEMZONE
    if (z < own)
        return memzone_size((uint8_t)z);
#endif
    return imageZoneSize(z - own);
}

int chlist_zoneChannel(size_t z, size_t i)
{
    const size_t own = ownZones();
#ifdef CONFIG_MEMZONE
    if (z < own) {
        const int slot = (i < MEMCH_SLOTS) ? memzone_slot((uint8_t)z,
                                                          (uint16_t)i) : -1;
        if (slot < 0)
            return -1;
        int at = (int)chlist_channelCount();
        for (int s = 0; s < slot; s++)
            at += memch_used((uint16_t)s) ? 1 : 0;
        return at;
    }
#endif
    return imageZoneChannel(z - own, i);
}

#ifdef CONFIG_CHLIST_PLACES
size_t chlist_placeCount(void)
{
    return nPlaces;
}

bool chlist_placeAt(size_t i, size_t *channel, int32_t *lat, int32_t *lon)
{
    if (i >= nPlaces)
        return false;
    const uint8_t *r = placeImg + PLACE_HEADER_SIZE + i * PLACE_SIZE;
    *channel = rd16(r);
    *lat = (int32_t)rd32(r + 4);
    *lon = (int32_t)rd32(r + 8);
    return *channel < nChannels;
}

bool chlist_place(size_t channel, int32_t *lat, int32_t *lon)
{
    size_t lo = 0, hi = nPlaces;
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        size_t c;
        chlist_placeAt(mid, &c, lat, lon);
        if (c < channel)
            lo = mid + 1;
        else
            hi = mid;
    }
    size_t c;
    return chlist_placeAt(lo, &c, lat, lon) && c == channel;
}
#endif
