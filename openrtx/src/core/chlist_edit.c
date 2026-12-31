/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "hwconfig.h"
#include "core/chlist.h"
#include "core/chlist_edit.h"
#ifdef CONFIG_CHEDITS
#include "core/chedits.h"
#endif

/*
 * The editor's model and the image writer. The writer makes the bytes
 * scripts/chlist.py makes (build()): strings are shared and in order of
 * first use, extensions follow in the same chain. Header fields that need
 * what follows them (sizes, CRCs) come from a first pass that writes
 * nothing, so the image is streamed out in one go, without a buffer of its
 * own.
 */

#define CHANNEL_SIZE 20
#define FILTER_SIZE 4
#define ID_SIZE 12
#define LA_SIZE 8
#define RANGE_SIZE 20
#define DMR_HEADER_SIZE 20
#define DMR_SIZE 8
#define DMR_KEY_SIZE 8
#define TGF_HEADER_SIZE 16
#define KEYS_HEADER_SIZE 16
#define KEYS_SIZE 40
#define ZONE_HEADER_SIZE 16
#define ZONE_SIZE 8
#define SCAN_HEADER_SIZE 16
#define SCAN_SIZE 4
#define HEADER_SIZE 32
#define VERSION 2

/* Names kept apart from the list's (typed ones) */
#define POOL_SIZE 8192
/* Different strings an image can hold, written */
#define MAX_STRINGS 2048

#ifdef CONFIG_CHLIST_EDIT_SECTION
#define IN_PSRAM __attribute__((section(CONFIG_CHLIST_EDIT_SECTION)))
#else
#define IN_PSRAM
#endif

struct dmrKey {
    uint16_t channel;
    uint8_t keyId;
    uint8_t key[5];
};

struct keyRec {
    uint16_t channel; /* CHLIST_KEY_EVERY for all */
    uint8_t proto, alg, keyId, keyLen;
    uint8_t key[32];
};

static struct cheChannel chans[CHE_MAX_CHANNELS] IN_PSRAM;
static struct keyRec keys[CHE_MAX_KEYS] IN_PSRAM;
static struct dmrKey dmrKeys[CHE_MAX_DMR_KEYS] IN_PSRAM;
static const char *zoneNames[CHE_MAX_ZONES] IN_PSRAM;
struct contact {
    uint32_t key;
    const char *name;
};
static struct contact contacts[CHE_MAX_CONTACTS] IN_PSRAM;
/* A TETRA name: its SSI, priority and kind as the image has them (chlist.h) */
struct tetraName {
    uint32_t word;
    const char *name;
    uint32_t filters;
};
#define SSI_MASK 0xffffffu
#define SSI_ISSI (1u << 28)
static struct tetraName tetra[CHE_MAX_TETRA] IN_PSRAM;
/* The writer's offsets of the contacts' names in the extension's strings */
static uint32_t contactOff[CHE_MAX_CONTACTS] IN_PSRAM;
static char pool[POOL_SIZE] IN_PSRAM;
/* The writer's index of the strings it has given offsets to */
static const char *strP[MAX_STRINGS] IN_PSRAM;
static uint16_t strOff[MAX_STRINGS] IN_PSRAM;
static uint16_t strHash[MAX_STRINGS] IN_PSRAM;

static size_t nChans, nKeys, nDmrKeys, nZones, nContacts, nTetra, poolUsed;
/* The TETRA names are in the model, else too many: the list's are written */
static bool tetraHeld;
static bool opened, edited;

/* ---- the model ------------------------------------------------------- */

static void clearAll(void)
{
    nChans = nKeys = nDmrKeys = nZones = nContacts = nTetra = poolUsed = 0;
    tetraHeld = false;
    opened = false;
    edited = false;
}

int che_open(void)
{
    if (opened)
        return 0;

    clearAll();
    memset(chans, 0, sizeof(chans));

    size_t n = chlist_channelCount();
    if (n > CHE_MAX_CHANNELS || chlist_keyCount() > CHE_MAX_KEYS
        || chlist_dmrKeyCount() > CHE_MAX_DMR_KEYS
        || chlist_zoneCount() > CHE_MAX_ZONES
        || chlist_dmrCount() > CHE_MAX_CONTACTS)
        return -1;

    for (size_t i = 0; i < n; i++) {
        struct chlistChannel c;
        if (!chlist_channel(i, &c))
            return -1;
        struct cheChannel *m = &chans[i];
        m->rxHz = c.rxHz;
        m->txHz = c.txHz;
        m->name = c.name;
        m->mode = c.mode;
        m->bandwidth = c.bandwidth;
        m->flags = c.flags;
        m->rxTone = c.rxTone;
        m->txTone = c.txTone;
        m->toneFlags = (uint8_t)c.toneFlags;
        m->spare = c.spare;
        m->zones[0] = m->zones[1] = 0;
        m->scanList = chlist_scanList(i);
        m->scanFlags = chlist_skip(i) ? CHLIST_SCAN_SKIP : 0;
#ifdef CONFIG_CHEDITS
        uint8_t bw = m->bandwidth, rt, tt, tf;
        if (m->mode == 1 /* OPMODE_FM */
            && chedits_peek((uint16_t)i, m->rxHz, &bw, &rt, &tt, &tf)) {
            m->bandwidth = (uint8_t)((m->bandwidth & ~3) | bw);
            m->rxTone = rt;
            m->txTone = tt;
            m->toneFlags = tf;
            edited = true;
        }
#endif
    }
    nChans = n;

    size_t zc = chlist_zoneCount();
    for (size_t z = 0; z < zc; z++) {
        zoneNames[z] = chlist_zoneName(z);
        size_t zs = chlist_zoneSize(z);
        for (size_t k = 0; k < zs; k++) {
            int c = chlist_zoneChannel(z, k);
            if (c >= 0 && (size_t)c < n)
                chans[c].zones[z >> 5] |= 1u << (z & 31);
        }
    }
    nZones = zc;

    for (size_t i = 0; i < chlist_keyCount(); i++) {
        struct keyRec *k = &keys[nKeys];
        if (chlist_keyAt(i, &k->channel, &k->proto, &k->alg, &k->keyId,
                         &k->keyLen, k->key))
            nKeys++;
    }
    for (size_t i = 0; i < chlist_dmrKeyCount(); i++) {
        struct dmrKey *k = &dmrKeys[nDmrKeys];
        if (chlist_dmrKeyAt(i, &k->channel, &k->keyId, k->key))
            nDmrKeys++;
    }

    for (size_t i = 0; i < chlist_dmrCount(); i++) {
        struct contact *c = &contacts[nContacts];
        if (chlist_nameAt(i, &c->key, &c->name))
            nContacts++;
    }

    tetraHeld = chlist_idCount() <= CHE_MAX_TETRA;
    for (size_t i = 0; tetraHeld && i < chlist_idCount(); i++) {
        struct chlistId d;
        if (!chlist_id(i, &d))
            break;
        tetra[nTetra].word = d.ssi | ((uint32_t)d.priority << 24)
                           | (d.issi ? SSI_ISSI : 0);
        tetra[nTetra].name = d.name;
        tetra[nTetra].filters = d.filters;
        nTetra++;
    }

    opened = true;
    return 0;
}

bool che_isOpen(void)
{
    return opened;
}

bool che_dirty(void)
{
    return opened && edited;
}

void che_discard(void)
{
    clearAll();
    che_open();
}

size_t che_count(void)
{
    return nChans;
}

const struct cheChannel *che_get(size_t i)
{
    return (i < nChans) ? &chans[i] : NULL;
}

struct cheChannel *che_edit(size_t i)
{
    if (i >= nChans)
        return NULL;
    edited = true;
    return &chans[i];
}

/** Keep a string in the pool: the pointer, NULL if the pool is full */
static const char *keep(const char *s, size_t max)
{
    size_t len = strnlen(s, max);

    if (poolUsed + len + 1 > POOL_SIZE)
        return NULL;
    char *p = pool + poolUsed;
    memcpy(p, s, len);
    p[len] = '\0';
    poolUsed += len + 1;
    return p;
}

int che_setName(size_t i, const char *name)
{
    if (i >= nChans)
        return -1;
    const char *p = keep(name, CHE_NAME_MAX);
    if (p == NULL)
        return -2;
    chans[i].name = p;
    edited = true;
    return 0;
}

int che_insert(size_t at, const struct cheChannel *like)
{
    if (nChans >= CHE_MAX_CHANNELS || at > nChans)
        return -1;
    const char *name = keep(like->name != NULL ? like->name : "", CHE_NAME_MAX);
    if (name == NULL)
        return -2;

    struct cheChannel copy = *like; /* like may point into chans */

    memmove(&chans[at + 1], &chans[at], (nChans - at) * sizeof(chans[0]));
    chans[at] = copy;
    chans[at].name = name;
    nChans++;
    /* The channels after it moved up: so did their keys */
    for (size_t k = 0; k < nKeys; k++)
        if (keys[k].channel != CHLIST_KEY_EVERY && keys[k].channel >= at)
            keys[k].channel++;
    for (size_t k = 0; k < nDmrKeys; k++)
        if (dmrKeys[k].channel >= at)
            dmrKeys[k].channel++;
    edited = true;
    return (int)at;
}

int che_delete(size_t i)
{
    if (i >= nChans)
        return -1;
    memmove(&chans[i], &chans[i + 1], (nChans - i - 1) * sizeof(chans[0]));
    nChans--;

    size_t w = 0;
    for (size_t k = 0; k < nKeys; k++) {
        if (keys[k].channel == i)
            continue;
        keys[w] = keys[k];
        if (keys[w].channel != CHLIST_KEY_EVERY && keys[w].channel > i)
            keys[w].channel--;
        w++;
    }
    nKeys = w;
    w = 0;
    for (size_t k = 0; k < nDmrKeys; k++) {
        if (dmrKeys[k].channel == i)
            continue;
        dmrKeys[w] = dmrKeys[k];
        if (dmrKeys[w].channel > i)
            dmrKeys[w].channel--;
        w++;
    }
    nDmrKeys = w;
    edited = true;
    return 0;
}

int che_move(size_t i, int dir)
{
    size_t j = (dir < 0) ? i - 1 : i + 1;

    if (che_swap(i, j) != 0)
        return -1;
    return (int)j;
}

int che_swap(size_t i, size_t j)
{
    if (i >= nChans || j >= nChans)
        return -1;
    if (i == j)
        return 0;
    struct cheChannel t = chans[i];
    chans[i] = chans[j];
    chans[j] = t;
    for (size_t k = 0; k < nKeys; k++) {
        if (keys[k].channel == i)
            keys[k].channel = (uint16_t)j;
        else if (keys[k].channel == j)
            keys[k].channel = (uint16_t)i;
    }
    for (size_t k = 0; k < nDmrKeys; k++) {
        if (dmrKeys[k].channel == i)
            dmrKeys[k].channel = (uint16_t)j;
        else if (dmrKeys[k].channel == j)
            dmrKeys[k].channel = (uint16_t)i;
    }
    edited = true;
    return 0;
}

int che_nac(const struct cheChannel *c)
{
    int v = (c->bandwidth >> 1) | ((c->flags >> 3) << 7);

    return v - 1;
}

void che_setNac(struct cheChannel *c, int nac)
{
    int v = (nac < 0) ? 0 : (nac > 0xffe) ? 0xfff : nac + 1;

    c->bandwidth = (uint8_t)((c->bandwidth & 1) | ((v & 0x7f) << 1));
    c->flags = (uint8_t)((c->flags & 7) | ((v >> 7) << 3));
    edited = true;
}

size_t che_zoneCount(void)
{
    return nZones;
}

const char *che_zoneName(size_t z)
{
    return (z < nZones) ? zoneNames[z] : NULL;
}

size_t che_zoneSize(size_t z)
{
    size_t n = 0;

    for (size_t i = 0; i < nChans; i++)
        if (che_inZone(i, z))
            n++;
    return n;
}

bool che_inZone(size_t channel, size_t z)
{
    if (channel >= nChans || z >= nZones)
        return false;
    return (chans[channel].zones[z >> 5] >> (z & 31)) & 1;
}

size_t che_zonesOf(size_t channel)
{
    size_t n = 0;

    for (size_t z = 0; z < nZones; z++)
        if (che_inZone(channel, z))
            n++;
    return n;
}

int che_zoneAdd(const char *name)
{
    if (nZones >= CHE_MAX_ZONES)
        return -1;
    const char *p = keep(name, CHE_ZONE_NAME_MAX);
    if (p == NULL)
        return -2;
    zoneNames[nZones] = p;
    edited = true;
    return (int)nZones++;
}

int che_zoneRename(size_t z, const char *name)
{
    if (z >= nZones)
        return -1;
    const char *p = keep(name, CHE_ZONE_NAME_MAX);
    if (p == NULL)
        return -2;
    zoneNames[z] = p;
    edited = true;
    return 0;
}

int che_zoneDelete(size_t z)
{
    if (z >= nZones)
        return -1;
    /* The zones above it move down one bit */
    for (size_t i = 0; i < nChans; i++) {
        uint64_t m = chans[i].zones[0] | ((uint64_t)chans[i].zones[1] << 32);
        uint64_t low = m & ((1ull << z) - 1);
        uint64_t high = (z + 1 < 64) ? (m >> (z + 1)) << z : 0;

        m = low | high;
        chans[i].zones[0] = (uint32_t)m;
        chans[i].zones[1] = (uint32_t)(m >> 32);
    }
    for (size_t k = z; k + 1 < nZones; k++)
        zoneNames[k] = zoneNames[k + 1];
    nZones--;
    edited = true;
    return 0;
}

int che_setZone(size_t channel, size_t z, bool in)
{
    if (channel >= nChans || z >= nZones)
        return -1;
    uint32_t bit = 1u << (z & 31);

    if (in)
        chans[channel].zones[z >> 5] |= bit;
    else
        chans[channel].zones[z >> 5] &= ~bit;
    edited = true;
    return 0;
}

static int findKey(size_t channel, uint8_t proto)
{
    for (size_t k = 0; k < nKeys; k++)
        if (keys[k].channel == channel && keys[k].proto == proto)
            return (int)k;
    return -1;
}

static int findDmrKey(size_t channel)
{
    for (size_t k = 0; k < nDmrKeys; k++)
        if (dmrKeys[k].channel == channel)
            return (int)k;
    return -1;
}

bool che_key(size_t channel, uint8_t proto, struct cheKey *out)
{
    int k = findKey(channel, proto);

    memset(out, 0, sizeof(*out));
    if (k >= 0) {
        out->proto = proto;
        out->alg = keys[k].alg;
        out->keyId = keys[k].keyId;
        out->keyLen = keys[k].keyLen;
        memcpy(out->key, keys[k].key, sizeof(out->key));
        return true;
    }
    if (proto == 0 /* DMR */ && (k = findDmrKey(channel)) >= 0) {
        out->proto = 0;
        out->alg = CHE_ALG_DMR_EP;
        out->keyId = dmrKeys[k].keyId;
        out->keyLen = 5;
        memcpy(out->key, dmrKeys[k].key, 5);
        return true;
    }
    return false;
}

void che_clearKey(size_t channel, uint8_t proto)
{
    int k = findKey(channel, proto);

    if (k >= 0) {
        memmove(&keys[k], &keys[k + 1], (nKeys - k - 1) * sizeof(keys[0]));
        nKeys--;
        edited = true;
    }
    if (proto == 0 && (k = findDmrKey(channel)) >= 0) {
        memmove(&dmrKeys[k], &dmrKeys[k + 1],
                (nDmrKeys - k - 1) * sizeof(dmrKeys[0]));
        nDmrKeys--;
        edited = true;
    }
}

int che_setKey(size_t channel, const struct cheKey *key)
{
    if (channel >= nChans)
        return -1;

    if (key->alg == CHE_ALG_DMR_EP) {
        if (nDmrKeys >= CHE_MAX_DMR_KEYS && findDmrKey(channel) < 0)
            return -2;
        che_clearKey(channel, key->proto);
        /* Kept in channel order, as chlist.py writes them */
        size_t at = 0;
        while (at < nDmrKeys && dmrKeys[at].channel < channel)
            at++;
        memmove(&dmrKeys[at + 1], &dmrKeys[at],
                (nDmrKeys - at) * sizeof(dmrKeys[0]));
        dmrKeys[at].channel = (uint16_t)channel;
        dmrKeys[at].keyId = key->keyId;
        memcpy(dmrKeys[at].key, key->key, 5);
        nDmrKeys++;
        edited = true;
        return 0;
    }

    int k = findKey(channel, key->proto);
    if (k < 0) {
        if (nKeys >= CHE_MAX_KEYS)
            return -2;
        if (key->proto == 0 && findDmrKey(channel) >= 0)
            che_clearKey(channel, 0);
        /* A channel's own keys come before those for every channel */
        k = (int)nKeys++;
    }
    keys[k].channel = (uint16_t)channel;
    keys[k].proto = key->proto;
    keys[k].alg = key->alg;
    keys[k].keyId = key->keyId;
    keys[k].keyLen = key->keyLen;
    memcpy(keys[k].key, key->key, 32);
    edited = true;
    return 0;
}

size_t che_contactCount(void)
{
    return nContacts;
}

/** The TETRA name of a contact's index, NULL if it is not one */
static struct tetraName *tetraAt(size_t i)
{
    if (i < CHE_TETRA_AT || i - CHE_TETRA_AT >= nTetra)
        return NULL;
    return &tetra[i - CHE_TETRA_AT];
}

bool che_contact(size_t i, uint32_t *key, const char **name)
{
    const struct tetraName *t = tetraAt(i);

    if (t != NULL) {
        if (key != NULL)
            *key = (t->word & SSI_MASK) | CHE_KEY_TETRA;
        if (name != NULL)
            *name = t->name;
        return true;
    }
    if (i >= nContacts)
        return false;
    if (key != NULL)
        *key = contacts[i].key;
    if (name != NULL)
        *name = contacts[i].name;
    return true;
}

bool che_contactIsDmr(uint32_t key)
{
    return key <= CHE_DMR_ID_MAX;
}

int che_contactFind(uint32_t key)
{
    for (size_t i = 0; i < nContacts; i++)
        if (contacts[i].key == key)
            return (int)i;
    return -1;
}

int che_contactKind(size_t i)
{
    const struct tetraName *t = tetraAt(i);

    if (t != NULL)
        return (t->word & SSI_ISSI) ? CHE_CT_ISSI : CHE_CT_GSSI;
    if (i >= nContacts)
        return -1;
    if (contacts[i].key & CHLIST_P25_NAME)
        return CHE_CT_P25;
    return (contacts[i].key & CHLIST_NXDN_NAME) ? CHE_CT_NXDN : CHE_CT_DMR;
}

/** Where the contacts that can be of a kind start, and how many they are */
static size_t kindRange(uint8_t kind, size_t *n)
{
    bool isTetra = (kind == CHE_CT_GSSI) || (kind == CHE_CT_ISSI);

    *n = isTetra ? nTetra : nContacts;
    return isTetra ? CHE_TETRA_AT : 0;
}

size_t che_contactKindCount(uint8_t kind)
{
    size_t n, count = 0;
    size_t at = kindRange(kind, &n);

    for (size_t i = 0; i < n; i++)
        if (che_contactKind(at + i) == kind)
            count++;
    return count;
}

int che_contactKindAt(uint8_t kind, size_t pos)
{
    size_t n;
    size_t at = kindRange(kind, &n);

    for (size_t i = 0; i < n; i++)
        if (che_contactKind(at + i) == kind && pos-- == 0)
            return (int)(at + i);
    return -1;
}

int che_contactKindPos(size_t i)
{
    int kind = che_contactKind(i);
    int pos = 0;
    size_t n;

    if (kind < 0)
        return -1;
    for (size_t k = kindRange((uint8_t)kind, &n); k < i; k++)
        if (che_contactKind(k) == kind)
            pos++;
    return pos;
}

bool che_tetraHas(uint32_t ssi)
{
    for (size_t i = 0; i < nTetra; i++)
        if ((tetra[i].word & SSI_MASK) == ssi)
            return true;
    return false;
}

int che_tetraInsert(uint32_t ssi, bool issi, const char *name)
{
    if (!tetraHeld || nTetra >= CHE_MAX_TETRA)
        return -1;
    if (ssi == 0 || ssi > SSI_MASK || che_tetraHas(ssi))
        return -3;
    const char *p = keep(name != NULL ? name : "", CHE_CONTACT_NAME_MAX);
    if (p == NULL)
        return -2;
    tetra[nTetra].word = ssi | (issi ? SSI_ISSI : 0);
    tetra[nTetra].name = p;
    tetra[nTetra].filters = 0;
    edited = true;
    return (int)(CHE_TETRA_AT + nTetra++);
}

int che_tetraSetIssi(size_t i, bool issi)
{
    struct tetraName *t = tetraAt(i);

    if (t == NULL)
        return -1;
    t->word = (t->word & ~SSI_ISSI) | (issi ? SSI_ISSI : 0);
    edited = true;
    return 0;
}

int che_contactSetName(size_t i, const char *name)
{
    struct tetraName *t = tetraAt(i);

    if (t == NULL && i >= nContacts)
        return -1;
    const char *p = keep(name, CHE_CONTACT_NAME_MAX);
    if (p == NULL)
        return -2;
    if (t != NULL)
        t->name = p;
    else
        contacts[i].name = p;
    edited = true;
    return 0;
}

/** Where a key goes in key order */
static size_t contactPlace(uint32_t key)
{
    size_t at = 0;

    while (at < nContacts && contacts[at].key < key)
        at++;
    return at;
}

int che_contactSetId(size_t i, uint32_t id)
{
    struct tetraName *t = tetraAt(i);

    if (t != NULL) {
        if (id == 0 || id > SSI_MASK)
            return -3;
        if (id != (t->word & SSI_MASK)) {
            if (che_tetraHas(id))
                return -3;
            t->word = (t->word & ~SSI_MASK) | id;
            edited = true;
        }
        return (int)i;
    }
    if (i >= nContacts)
        return -1;
    if (!che_contactIsDmr(contacts[i].key))
        return -2;
    if (id == 0 || id > CHE_DMR_ID_MAX)
        return -3;
    if (id == contacts[i].key)
        return (int)i;
    if (che_contactFind(id) >= 0)
        return -3;

    struct contact c = contacts[i];
    memmove(&contacts[i], &contacts[i + 1],
            (nContacts - i - 1) * sizeof(contacts[0]));
    nContacts--;
    c.key = id;
    size_t at = contactPlace(id);
    memmove(&contacts[at + 1], &contacts[at],
            (nContacts - at) * sizeof(contacts[0]));
    contacts[at] = c;
    nContacts++;
    edited = true;
    return (int)at;
}

int che_contactInsert(uint32_t id, const char *name)
{
    if (nContacts >= CHE_MAX_CONTACTS)
        return -1;
    if (id == 0 || id > CHE_DMR_ID_MAX || che_contactFind(id) >= 0)
        return -3;
    const char *p = keep(name != NULL ? name : "", CHE_CONTACT_NAME_MAX);
    if (p == NULL)
        return -2;

    size_t at = contactPlace(id);
    memmove(&contacts[at + 1], &contacts[at],
            (nContacts - at) * sizeof(contacts[0]));
    contacts[at].key = id;
    contacts[at].name = p;
    nContacts++;
    edited = true;
    return (int)at;
}

int che_contactDelete(size_t i)
{
    struct tetraName *t = tetraAt(i);

    if (t != NULL) {
        memmove(t, t + 1, (size_t)(&tetra[nTetra] - (t + 1)) * sizeof(*t));
        nTetra--;
        edited = true;
        return 0;
    }
    if (i >= nContacts)
        return -1;
    if (!che_contactIsDmr(contacts[i].key))
        return -2;
    memmove(&contacts[i], &contacts[i + 1],
            (nContacts - i - 1) * sizeof(contacts[0]));
    nContacts--;
    edited = true;
    return 0;
}

/* ---- the writer ------------------------------------------------------ */

struct gen {
    cheSink put;
    void *ctx;
    bool final;
    int err;
    uint32_t pos;
    uint32_t crc;
    bool crcOn;
    uint32_t nStr;
    uint32_t strLen;
    /* Size and CRC of what each section after its header came to, from the
     * first pass: OCHL, DMRC, KEYS, ZONE, SCNL (TGFM and MNCN are carried
     * over) */
    uint32_t size[5];
    uint32_t sum[5];
};

enum { S_IMAGE = 0, S_DMR, S_KEYS, S_ZONE, S_SCAN };

static uint32_t crcStep(uint32_t crc, const uint8_t *p, size_t len)
{
    while (len--) {
        crc ^= *p++;
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc;
}

static void emit(struct gen *g, const void *data, size_t len)
{
    if (g->err != 0)
        return;
    if (g->crcOn)
        g->crc = crcStep(g->crc, data, len);
    if (g->final && g->put != NULL) {
        if (g->put(g->ctx, data, len) != 0) {
            g->err = -2;
            return;
        }
    }
    g->pos += (uint32_t)len;
}

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

static void pad4(struct gen *g)
{
    static const uint8_t zero[4] = { 0, 0, 0, 0 };

    g->crcOn = false;
    if (g->pos & 3)
        emit(g, zero, 4 - (g->pos & 3));
}

/** Start a section's body: its CRC runs from here */
static void bodyBegin(struct gen *g)
{
    g->crc = 0xffffffffu;
    g->crcOn = true;
}

static void bodyEnd(struct gen *g, int sec, uint32_t start)
{
    g->crcOn = false;
    g->size[sec] = g->pos - start;
    g->sum[sec] = ~g->crc;
}

/** The offset of a string in the image's table, adding it if new */
static int32_t strRef(struct gen *g, const char *s)
{
    uint32_t h = 2166136261u;
    for (const char *p = s; *p != '\0'; p++)
        h = (h ^ (uint8_t)*p) * 16777619u;
    uint16_t h16 = (uint16_t)(h ^ (h >> 16));

    for (uint32_t i = 0; i < g->nStr; i++)
        if (strHash[i] == h16 && strcmp(strP[i], s) == 0)
            return strOff[i];
    if (g->nStr >= MAX_STRINGS || g->strLen + strlen(s) + 1 > 0xffff) {
        g->err = -3;
        return 0;
    }
    strP[g->nStr] = s;
    strOff[g->nStr] = (uint16_t)g->strLen;
    strHash[g->nStr] = h16;
    g->nStr++;
    g->strLen += (uint32_t)strlen(s) + 1;
    return strOff[g->nStr - 1];
}

static void genImage(struct gen *g)
{
    uint8_t b[HEADER_SIZE];
    size_t nf = chlist_filterCount(), ni = tetraHeld ? nTetra : chlist_idCount();
    size_t nl = chlist_laCount(), nr = chlist_rangeCount();

    g->nStr = 0;
    g->strLen = 0;

    uint32_t strAt = HEADER_SIZE + (uint32_t)nChans * CHANNEL_SIZE
                   + (uint32_t)nf * FILTER_SIZE + (uint32_t)ni * ID_SIZE
                   + (uint32_t)nl * LA_SIZE + (uint32_t)nr * RANGE_SIZE;

    memset(b, 0, sizeof(b));
    memcpy(b, "OCHL", 4);
    put16(b + 4, VERSION);
    put16(b + 6, HEADER_SIZE);
    put32(b + 8, g->size[S_IMAGE]);
    put32(b + 12, g->sum[S_IMAGE]);
    put16(b + 16, (uint32_t)nChans);
    put16(b + 18, (uint32_t)nf);
    put16(b + 20, (uint32_t)ni);
    put16(b + 22, (uint32_t)nl);
    put16(b + 24, (uint32_t)nr);
    put32(b + 28, strAt);
    emit(g, b, sizeof(b));
    bodyBegin(g);

    uint8_t r[CHANNEL_SIZE];
    for (size_t i = 0; i < nChans; i++) {
        const struct cheChannel *c = &chans[i];
        put32(r, c->rxHz);
        put32(r + 4, c->txHz);
        put32(r + 8, (uint32_t)strRef(g, c->name));
        r[12] = c->mode;
        r[13] = c->bandwidth;
        r[14] = c->flags;
        r[15] = c->rxTone;
        r[16] = c->txTone;
        r[17] = c->toneFlags;
        put16(r + 18, c->spare);
        emit(g, r, CHANNEL_SIZE);
    }
    for (size_t i = 0; i < nf; i++) {
        put32(r, (uint32_t)strRef(g, chlist_filterName(i)));
        emit(g, r, FILTER_SIZE);
    }
    for (size_t i = 0; i < ni; i++) {
        struct chlistId d;
        if (tetraHeld) {
            d.name = tetra[i].name;
            d.filters = tetra[i].filters;
            put32(r, tetra[i].word);
        } else {
            chlist_id(i, &d);
            put32(r, d.ssi | ((uint32_t)d.priority << 24)
                         | (d.issi ? SSI_ISSI : 0));
        }
        put32(r + 4, (uint32_t)strRef(g, d.name));
        put32(r + 8, d.filters);
        emit(g, r, ID_SIZE);
    }
    for (size_t i = 0; i < nl; i++) {
        struct chlistLa d;
        chlist_la(i, &d);
        put16(r, d.la);
        put16(r + 2, 0);
        put32(r + 4, (uint32_t)strRef(g, d.name));
        emit(g, r, LA_SIZE);
    }
    for (size_t i = 0; i < nr; i++) {
        struct chlistRange d;
        chlist_range(i, &d);
        put32(r, d.first | ((uint32_t)d.priority << 24));
        put32(r + 4, d.last);
        put32(r + 8, (uint32_t)strRef(g, d.format));
        put32(r + 12, d.base);
        put32(r + 16, d.filters);
        emit(g, r, RANGE_SIZE);
    }

    if (g->nStr == 0) {
        emit(g, "", 1);
    } else {
        for (uint32_t i = 0; i < g->nStr; i++)
            emit(g, strP[i], strlen(strP[i]) + 1);
    }
    bodyEnd(g, S_IMAGE, HEADER_SIZE);
    g->size[S_IMAGE] += HEADER_SIZE;
}

/**
 * The DMR extension: the contacts of the model (their names once each, in
 * order of first use, as chlist.py), the keys ours
 */
static void genDmr(struct gen *g)
{
    uint32_t strBytes = 0;
    uint8_t b[DMR_HEADER_SIZE];

    for (size_t i = 0; i < nContacts; i++) {
        size_t j;
        for (j = 0; j < i; j++)
            if (strcmp(contacts[j].name, contacts[i].name) == 0)
                break;
        if (j < i) {
            contactOff[i] = contactOff[j];
        } else {
            contactOff[i] = strBytes;
            strBytes += (uint32_t)strlen(contacts[i].name) + 1;
        }
    }

    memset(b, 0, sizeof(b));
    memcpy(b, "DMRC", 4);
    put16(b + 4, 2);
    put16(b + 6, (uint32_t)nContacts);
    put32(b + 8, g->size[S_DMR]);
    put32(b + 12, g->sum[S_DMR]);
    put16(b + 16, (uint32_t)nDmrKeys);
    emit(g, b, sizeof(b));
    uint32_t start = g->pos - DMR_HEADER_SIZE;
    bodyBegin(g);
    for (size_t i = 0; i < nContacts; i++) {
        uint8_t r[DMR_SIZE];
        put32(r, contacts[i].key);
        put32(r + 4, contactOff[i]);
        emit(g, r, sizeof(r));
    }
    for (size_t i = 0; i < nDmrKeys; i++) {
        uint8_t r[DMR_KEY_SIZE];
        put16(r, dmrKeys[i].channel);
        r[2] = dmrKeys[i].keyId;
        memcpy(r + 3, dmrKeys[i].key, 5);
        emit(g, r, sizeof(r));
    }
    if (nContacts == 0) {
        emit(g, "", 1);
    } else {
        for (size_t i = 0; i < nContacts; i++) {
            size_t j;
            for (j = 0; j < i; j++)
                if (contactOff[j] == contactOff[i])
                    break;
            if (j == i)
                emit(g, contacts[i].name, strlen(contacts[i].name) + 1);
        }
    }
    bodyEnd(g, S_DMR, start + DMR_HEADER_SIZE);
    g->size[S_DMR] += DMR_HEADER_SIZE;
}

static void genTgf(struct gen *g, bool force)
{
    const uint8_t *ext;
    size_t len;
    uint8_t b[TGF_HEADER_SIZE];

    (void)force;
    if (chlist_extension(1, &ext, &len)) {
        emit(g, ext, len);
        return;
    }
    memset(b, 0, sizeof(b));
    memcpy(b, "TGFM", 4);
    put16(b + 4, 1);
    put32(b + 8, TGF_HEADER_SIZE);
    emit(g, b, sizeof(b));
}

static void genKeys(struct gen *g)
{
    uint8_t b[KEYS_HEADER_SIZE];

    memset(b, 0, sizeof(b));
    memcpy(b, "KEYS", 4);
    put16(b + 4, 2);
    put16(b + 6, (uint32_t)nKeys);
    put32(b + 8, g->size[S_KEYS]);
    put32(b + 12, g->sum[S_KEYS]);
    emit(g, b, sizeof(b));
    uint32_t start = g->pos;
    bodyBegin(g);
    for (size_t i = 0; i < nKeys; i++) {
        uint8_t r[KEYS_SIZE];
        memset(r, 0, sizeof(r));
        put16(r, keys[i].channel);
        r[2] = keys[i].proto;
        r[3] = keys[i].alg;
        r[4] = keys[i].keyId;
        r[5] = keys[i].keyLen;
        memcpy(r + 6, keys[i].key, 32);
        emit(g, r, sizeof(r));
    }
    bodyEnd(g, S_KEYS, start);
    g->size[S_KEYS] += KEYS_HEADER_SIZE;
}

/** Zones with a channel in them, as chlist.py drops the empty ones */
static size_t liveZones(void)
{
    size_t n = 0;

    for (size_t z = 0; z < nZones; z++)
        if (che_zoneSize(z) > 0)
            n++;
    return n;
}

static void genZones(struct gen *g, size_t live)
{
    uint8_t b[ZONE_HEADER_SIZE];

    memset(b, 0, sizeof(b));
    memcpy(b, "ZONE", 4);
    put16(b + 4, 1);
    put16(b + 6, (uint32_t)live);
    put32(b + 8, g->size[S_ZONE]);
    put32(b + 12, g->sum[S_ZONE]);
    emit(g, b, sizeof(b));
    uint32_t start = g->pos;
    bodyBegin(g);

    uint8_t r[ZONE_SIZE];
    uint32_t nameAt = 0, first = 0;
    for (size_t z = 0; z < nZones; z++) {
        uint32_t cnt = (uint32_t)che_zoneSize(z);
        if (cnt == 0)
            continue;
        put32(r, nameAt);
        put16(r + 4, first);
        put16(r + 6, cnt);
        emit(g, r, sizeof(r));
        nameAt += (uint32_t)strlen(zoneNames[z]) + 1;
        first += cnt;
    }
    for (size_t z = 0; z < nZones; z++) {
        for (size_t i = 0; i < nChans; i++) {
            if (che_inZone(i, z)) {
                put16(r, (uint32_t)i);
                emit(g, r, 2);
            }
        }
    }
    for (size_t z = 0; z < nZones; z++) {
        if (che_zoneSize(z) > 0)
            emit(g, zoneNames[z], strlen(zoneNames[z]) + 1);
    }
    bodyEnd(g, S_ZONE, start);
    g->size[S_ZONE] += ZONE_HEADER_SIZE;
}

/** Channels with a scan list or SKIP */
static size_t scanEntries(void)
{
    size_t n = 0;

    for (size_t i = 0; i < nChans; i++)
        if (chans[i].scanList != 0 || chans[i].scanFlags != 0)
            n++;
    return n;
}

static void genScan(struct gen *g, size_t n)
{
    uint8_t b[SCAN_HEADER_SIZE];

    memset(b, 0, sizeof(b));
    memcpy(b, "SCNL", 4);
    put16(b + 4, 1);
    put16(b + 6, (uint32_t)n);
    put32(b + 8, g->size[S_SCAN]);
    put32(b + 12, g->sum[S_SCAN]);
    emit(g, b, sizeof(b));
    uint32_t start = g->pos;
    bodyBegin(g);
    for (size_t i = 0; i < nChans; i++) {
        if (chans[i].scanList == 0 && chans[i].scanFlags == 0)
            continue;
        uint8_t r[SCAN_SIZE];
        put16(r, (uint32_t)i);
        r[2] = chans[i].scanList;
        r[3] = chans[i].scanFlags;
        emit(g, r, sizeof(r));
    }
    bodyEnd(g, S_SCAN, start);
    g->size[S_SCAN] += SCAN_HEADER_SIZE;
}

/** The TETRA network names, carried over unchanged: not editable here */
static void genMnc(struct gen *g)
{
    const uint8_t *ext;
    size_t len;

    if (chlist_extension(2, &ext, &len))
        emit(g, ext, len);
}

static void genAll(struct gen *g)
{
    g->pos = 0;
    g->crcOn = false;

    size_t live = liveZones();
    const uint8_t *ext;
    size_t len;
    size_t scans = scanEntries();
    bool mncExt = chlist_extension(2, &ext, &len)
               && (ext[6] | (ext[7] << 8)) > 0;
    /* The scan lists follow the zones, which are then there if only empty;
     * the network names follow the scan lists the same way */
    bool scanExt = scans > 0 || mncExt;
    bool zoneExt = live > 0 || scanExt;
    bool keysExt = nKeys > 0 || zoneExt;
    bool dmrExt = nContacts > 0 || nDmrKeys > 0 || keysExt;
    bool tgfExt = chlist_extension(1, &ext, &len)
               && (ext[6] | (ext[7] << 8)) > 0;

    genImage(g);
    if (!dmrExt)
        return;
    pad4(g);
    genDmr(g);
    if (!(tgfExt || keysExt))
        return;
    pad4(g);
    genTgf(g, keysExt);
    if (!keysExt)
        return;
    pad4(g);
    genKeys(g);
    if (!zoneExt)
        return;
    pad4(g);
    genZones(g, live);
    if (!scanExt)
        return;
    pad4(g);
    genScan(g, scans);
    if (!mncExt)
        return;
    pad4(g);
    genMnc(g);
}

int che_write(cheSink sink, void *ctx)
{
    struct gen g;

    memset(&g, 0, sizeof(g));
    genAll(&g);
    if (g.err != 0)
        return g.err;
    if (g.pos > CHE_IMAGE_MAX)
        return -1;
    if (sink == NULL)
        return (int)g.pos;

    uint32_t total = g.pos;
    g.final = true;
    g.put = sink;
    g.ctx = ctx;
    genAll(&g);
    if (g.err != 0)
        return g.err;
    return (g.pos == total) ? (int)total : -2;
}
