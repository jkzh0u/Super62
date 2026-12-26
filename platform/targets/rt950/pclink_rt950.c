/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The link to the console on a computer, jkzhou.ca/projects/c62/listen: the
 * C62's (platform/targets/c62/pclink_c62.h has the packets, the fields and
 * the commands), over the programming cable or Bluetooth. What differs, as
 * this radio has little RAM and shares its cable's socket with speaker
 * microphones:
 *
 * It says nothing until asked, and for ACTIVE_MS after each command. "@h",
 * which does nothing else, keeps it going. Of two consoles the cable's wins.
 *
 * Info has "radio=rt950", which the C62 does not send, "fw" the version,
 * "bd" the rate of the port and "sc" the CRC of the screen's list, once all
 * of it was sent. "txa" is missing: a computer doesn't make it transmit.
 *
 * Status in FM has "hf" while something else than the channel is heard: B or
 * C of Dual-Watch, on either receiver, or a weather or APRS frequency.
 *
 * The screen goes in packets of its own type, PCLINK_PATCH: a piece of the
 * display list that has changed (core/graphics.h; the items for a scaled
 * screen are drawn by core/graphics_scaled.c).
 *   0  u16  CRC-16 of the whole list, as the packet's
 *   2  u16  length of the whole list
 *   4  u16  where the piece goes
 *   6  ...  the piece, at most PATCH_BYTES
 * The computer has the frame when the CRC of its copy is right.
 *
 * "@k" knows more keys: left, right, and kl and kr, the knob a step to the
 * left and right.
 *
 * Over Bluetooth there is no sound: the module takes 280 characters a second
 * at 9600 baud, its rate from power on, and 1600 at 115200. More than that
 * at a time and it loses some, so they go in bursts. "@b 115200" asks for
 * the faster rate: the answer is an info packet with the new "bd", then the
 * port changes and is quiet until a command arrives. The computer sets the
 * module's side. If none arrives the port goes back, and characters that
 * make no sense make it try the other rate: the module keeps its own when
 * the computer goes away.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "interfaces/delays.h"
#include "interfaces/keyboard.h"
#include "core/bcast.h"
#include "core/chlist.h"
#include "core/graphics_scaled.h"
#include "core/settings.h"
#include "core/state.h"
#include "core/ui.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"
#include "protocols/DMR/DmrStatus.h"
#include "protocols/DPMR/DpmrCoding.h"
#include "protocols/DPMR/DpmrStatus.h"
#include "protocols/DV/DvStatus.h"
#include "protocols/NXDN/NxdnStatus.h"
#include "protocols/P25/P25Status.h"
#ifdef CONFIG_TETRA
#include "protocols/TETRA/TetraStatus.h"
#include "protocols/TETRA/TetraIds.h"
#endif
#include "../c62/pclink_c62.h"
#include "hwconfig.h"

/* The tone as the menus and the FM screen name it (ui_menu.c) */
extern void _ui_toneName(char *buf, size_t len, uint8_t index, bool dcs,
                         bool inv);

#define ACTIVE_MS 6000
#define CABLE_BAUD 115200
#define BT_SLOW 9600
#define BT_FAST 115200
/* Without a command at a new rate, back to the old one */
#define BT_CONFIRM_MS 3000
#define BT_SWAP_MS 300
#define BT_SWAP_BAD 3

#define PCLINK_PATCH 7
#define PATCH_BYTES 160
#define PATCH_BLOCKS ((GFX_DL_MAX + PATCH_BYTES - 1) / PATCH_BYTES)
#define SCREEN_CHECK_MS 100

#define HEADER_SIZE 4
#define PAYLOAD_MAX 640

/* One packet at a time, built here and sent from here */
static uint8_t packet[HEADER_SIZE + PAYLOAD_MAX + 2];

static struct {
    char text[48];
    uint8_t length;
    bool bad;
} line[SERIAL_PORTS];

static bool active;
static enum rt950Serial port; /* The console's, while active */
static long long lastCommand;
static uint32_t commands;

static struct {
    bool on;
    bool wanted; /* The other rate, once the answer is out */
    bool unsure; /* A new rate, and no command at it yet */
    uint32_t baud;
    long long changed;
    uint8_t bad; /* Characters that make no sense since the last command */
    bool burst;  /* One is on its way */
    long long next;
} bt;

static struct {
    long long status, statusCheck, info, settings, screen;
    uint32_t statusHash, settingsHash;
    bool infoNow, settingsNow;
} due;

static struct {
    uint16_t sent[PATCH_BLOCKS]; /* Hashes; 0: not sent */
    uint16_t length, crc;
    uint32_t seq;
    bool known;    /* length and crc are those of frame seq */
    bool complete; /* and all of it was sent */
    uint16_t lengthSent;
} screen;

static uint16_t crc16(const uint8_t *data, size_t len)
{
    /* CRC-16/CCITT-FALSE, four bits at a time */
    static const uint16_t table[16] = {
        0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50A5, 0x60C6, 0x70E7,
        0x8108, 0x9129, 0xA14A, 0xB16B, 0xC18C, 0xD1AD, 0xE1CE, 0xF1EF
    };
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc = (uint16_t)((crc << 4) ^ table[(crc >> 12) ^ (data[i] >> 4)]);
        crc = (uint16_t)((crc << 4) ^ table[(crc >> 12) ^ (data[i] & 15)]);
    }
    return crc;
}

static uint32_t hash(const void *data, size_t len)
{
    const uint8_t *p = data;
    uint32_t h = 2166136261u;
    while (len-- > 0)
        h = (h ^ *p++) * 16777619u;
    return h;
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

/** Header and checksum around a payload. @return the packet's length */
static size_t frame(uint8_t *p, uint8_t type, size_t n)
{
    p[0] = type;
    p[1] = PCLINK_VERSION;
    put16(p + 2, (uint16_t)n);
    put16(p + HEADER_SIZE + n, crc16(p, HEADER_SIZE + n));
    return HEADER_SIZE + n + 2;
}

/** Send the payload already in the packet */
static bool send(uint8_t type, size_t n)
{
    rt950_serialSend(port, packet, frame(packet, type, n));
    return true;
}

/* ---- The sound ---- */

/* What the speaker plays, in packets: made as it comes, by the thread that
 * plays it, and sent by the port's handler */
#define SLOTS 4 /* 80 ms */
#define AUDIO_PAYLOAD (8 + PCLINK_AUDIO_SAMPLES / 2)
static uint8_t slots[SLOTS][HEADER_SIZE + AUDIO_PAYLOAD + 2];
static volatile uint8_t slotHead, slotTail;
static volatile bool audioOn;
static uint32_t audioDropped;

static const int16_t stepTable[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,
    19,    21,    23,    25,    28,    31,    34,    37,    41,    45,
    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,
    337,   371,   408,   449,   494,   544,   598,   658,   724,   796,
    876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,
    5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

static uint8_t adpcm(int16_t sample, int32_t *pred, int *index)
{
    static const int8_t move[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
    const int32_t step = stepTable[*index];
    int32_t diff = sample - *pred, delta = step >> 3;
    uint8_t code = 0;
    if (diff < 0) {
        code = 8;
        diff = -diff;
    }
    for (int bit = 4, part = step; bit > 0; bit >>= 1, part >>= 1) {
        if (diff >= part) {
            code |= (uint8_t)bit;
            diff -= part;
            delta += part;
        }
    }
    const int32_t p = *pred + ((code & 8) ? -delta : delta);
    *pred = p > 32767 ? 32767 : p < -32768 ? -32768 : p;
    const int i = *index + move[code & 7];
    *index = i < 0 ? 0 : i > 88 ? 88 : i;
    return code;
}

void pclink_pushSample(int16_t sample)
{
    static int32_t pred;
    static int index;
    static uint16_t seq;
    static uint8_t count; /* In the slot being filled */
    static bool restart = true, fresh, full;
    static uint32_t last;

    if (!audioOn) {
        restart = true;
        return;
    }
    const uint32_t now = (uint32_t)getTick();
    if (restart || now - last > 200) {
        restart = false;
        pred = 0;
        index = 0;
        count = 0;
        fresh = true;
    }
    last = now;
    uint8_t *p = slots[slotHead % SLOTS] + HEADER_SIZE;
    if (count == 0) {
        full = (uint8_t)(slotHead - slotTail) >= SLOTS;
        if (!full) {
            put16(p, seq);
            put16(p + 2, PCLINK_AUDIO_SAMPLES);
            put16(p + 4, (uint16_t)pred);
            p[6] = (uint8_t)index;
            p[7] = fresh ? PCLINK_AUDIO_RESTART : 0;
        }
        fresh = false;
    }
    const uint8_t code = adpcm(sample, &pred, &index);
    if (full)
        audioDropped++;
    else if (count & 1)
        p[8 + count / 2] |= (uint8_t)(code << 4);
    else
        p[8 + count / 2] = code;
    if (++count == PCLINK_AUDIO_SAMPLES) {
        count = 0;
        seq++;
        if (!full) {
            frame(p - HEADER_SIZE, PCLINK_AUDIO, AUDIO_PAYLOAD);
            __asm__ volatile("" ::: "memory");
            slotHead++;
            rt950_serialWake();
        }
    }
}

const uint8_t *pclink_audioNext(size_t *len)
{
    if (!audioOn || slotHead == slotTail)
        return NULL;
    *len = sizeof(slots[0]);
    return slots[slotTail % SLOTS];
}

void pclink_audioSent(void)
{
    slotTail++;
}

/* ---- Status and info: fields as pclink_c62.c describes them ---- */

static size_t textLength;

/** newlib's integer-only printf: it takes less of the stack */
static void field(const char *key, const char *fmt, ...)
{
    char *text = (char *)packet + HEADER_SIZE;
    const size_t start = textLength, left = PAYLOAD_MAX - textLength;
    int n = sniprintf(text + start, left, "%s%s=", start ? "\t" : "", key);
    if (n < 0 || (size_t)n >= left)
        return;
    const size_t value = start + (size_t)n;
    va_list ap;
    va_start(ap, fmt);
    n = vsniprintf(text + value, PAYLOAD_MAX - value, fmt, ap);
    va_end(ap);
    /* All of a value or none of the field */
    if (n < 0 || (size_t)n >= PAYLOAD_MAX - value)
        return;
    textLength = value + (size_t)n;
    for (size_t i = value; i < textLength; i++)
        if (text[i] < 0x20 || text[i] > 0x7E)
            text[i] = ' ';
}

static void name(const char *key, const char *value)
{
    if (value != NULL && value[0] != '\0')
        field(key, "%s", value);
}

#ifdef CONFIG_TETRA
/** The list's TETRA channel on a frequency, as the screen names the cell */
static bool tetraChannelName(uint32_t freq, char *buf, size_t len)
{
    struct chlistChannel ch;
    for (size_t i = 0; chlist_channel(i, &ch); i++) {
        if (ch.mode == OPMODE_TETRA && ch.rxHz == freq && ch.name != NULL) {
            sniprintf(buf, len, "%s", ch.name);
            return true;
        }
    }
    buf[0] = '\0';
    return false;
}

static void idFields(const char *key, const char *nameKey, uint32_t id)
{
    char buf[40];
    if (id == 0)
        return;
    field(key, "%lu", (unsigned long)id);
    if (tetraIds_nameOf(id, buf, sizeof(buf)))
        name(nameKey, buf);
}

static void __attribute__((noinline)) tetraInfo(long long now)
{
    struct tetraStatus t;
    char buf[CPS_STR_SIZE + 1];
    tetra_getStatus(&t);
    if (t.sysinfo) {
        field("dl", "%lu", (unsigned long)t.dlFreq);
        const char *la = tetraIds_laName(t.la);
        if (la != NULL)
            field("dln", "%s", la);
        else if (tetraChannelName(t.dlFreq, buf, sizeof(buf)))
            field("dln", "%s", buf);
        else
            field("dln", "LA %u", t.la);
        field("la", "%u", t.la);
    }
    if (t.cell) {
        field("mcc", "%u", t.mcc);
        field("mnc", "%u", t.mnc);
        field("cc", "%u", t.colourCode);
    }
    field("load", "%u", t.load);
    field("aenc", "%d", t.airEncryption);
    field("srch", "%d", t.searching);
    if (t.searching && t.huntPercent <= 100) {
        field("hunt", "%u", t.huntPercent);
        field("hunta", "%d", t.huntRange ? 2 : t.huntAny);
    }
    field("roam", "%u", t.roamState);
    if (t.followHz)
        field("fol", "%lu", (unsigned long)t.followHz);
    if (t.cellChanged != 0)
        field("mv", "%lu", (unsigned long)(now - t.cellChanged));
    field("pe", "%u", t.phaseErr);
    field("cfo", "%d", t.carrierHz);
    field("ovr", "%u", t.overruns);
    field("rsy", "%u", t.resyncs);

    uint16_t year, day;
    uint32_t sec;
    bool local;
    if (tetraStatus_timeNow(&year, &day, &sec, &local))
        field("nt", "%02lu:%02lu:%02lu%c", (unsigned long)(sec / 3600 % 24),
              (unsigned long)(sec / 60 % 60), (unsigned long)(sec % 60),
              local ? 'L' : 'U');
    if (t.sdsSrc != 0) {
        field("sds", "%s", t.sds);
        idFields("sdss", "sdsn", t.sdsSrc);
        field("sdsa", "%lu", (unsigned long)(now - t.sdsTime));
    }
    if (tetraIds_filterCount() > 1) {
        name("flt", tetraIds_filterName(tetraIds_selectedFilter()));
        field("flti", "%u", (unsigned)tetraIds_selectedFilter());
    }
    idFields("hold", "holdn", tetraIds_held());

    /* The neighbours last: in what room is left, each whole or not at all.
     * No separators in a name. */
    char *text = (char *)packet + HEADER_SIZE;
    for (uint8_t i = 0; i < t.nNeighbours; i++) {
        const struct tetraStatusNeighbour *nb = &t.neighbour[i];
        if (!tetraChannelName(nb->freq, buf, sizeof(buf)))
            buf[0] = '\0';
        for (char *c = buf; *c != '\0'; c++)
            if (*c == '|' || *c == ':')
                *c = ' ';
        const size_t left = PAYLOAD_MAX - textLength;
        const int n = sniprintf(text + textLength, left, "%s%lu:%u:%u:%s",
                                i ? "|" : "\tnb=", (unsigned long)nb->freq,
                                nb->la, nb->load, buf);
        if (n < 0 || (size_t)n >= left)
            break;
        textLength += (size_t)n;
    }
}

static void __attribute__((noinline)) tetraFields(long long now)
{
    struct tetraStatus t;
    char buf[CPS_STR_SIZE + 1];
    tetra_getStatus(&t);
    /* The radio follows the network away from the memory channel */
    if (t.tunedHz != 0 && t.tunedHz != state.channel.rx_frequency) {
        field("f", "%lu", (unsigned long)t.tunedHz);
        if (tetraChannelName(t.tunedHz, buf, sizeof(buf)))
            name("ch", buf);
    } else {
        field("f", "%lu", (unsigned long)state.channel.rx_frequency);
        sniprintf(buf, sizeof(buf), "%.*s", CPS_STR_SIZE, state.channel.name);
        name("ch", buf);
        field("cn", "%u", (unsigned)state.channel_number);
    }
    field("rx", "%d", t.call);
    field("sync", "%d", t.sync);
    field("sl", "%u", rssiToSlevel(rtx_getRssi()));
    /* As the screen: full at 10% phase error, empty at 45% */
    field("dec", "%u",
          !t.sync || t.phaseErr >= 45 ? 0u :
          t.phaseErr <= 10            ? 255u :
                                        (45u - t.phaseErr) * 255 / 35);
    if (t.cell) {
        field("mcc", "%u", t.mcc);
        field("mnc", "%u", t.mnc);
    }
    field("tfa", "%d", state.settings.tetraFreqAlways != 0);
    field("tch", "%d", state.settings.tetraCellHide);
    if (t.sysinfo) {
        field("la", "%u", t.la);
        name("lan", tetraIds_laName(t.la));
    }
    field("call", "%d", t.call);
    if (!t.call)
        return;
    field("g", "%d", t.callGroup);
    field("gk", "%d", t.callKindKnown);
    field("enc", "%d", t.callEncrypted);
    field("alarm", "%d", t.callAlarm);
    field("voice", "%d", t.voice);
    if (t.voice && t.txStart != 0)
        field("va", "%lu", (unsigned long)(now - t.txStart));
    field("cid", "%u", t.callId);
    if (t.callDst) {
        idFields("dst", "dstn", t.callDst);
        field("prio", "%u", tetraIds_priority(t.callDst));
    }
    idFields("src", "srcn", t.talker ? t.talker : t.lastTalker);
}
#endif

/** DMR's DEC bar, as the screen: full at 12% symbol error, empty at 40% */
static unsigned decLevel(bool locked, unsigned symbolError)
{
    if (!locked || symbolError >= 40)
        return 0;
    return symbolError <= 12 ? 255 : (40 - symbolError) * 255 / 28;
}

static void __attribute__((noinline)) dmrFields(long long now)
{
    struct dmrStatus d;
    dmr_getStatus(&d);
    const struct dmrStatusCall *c = dmr_shownCall(&d, now);
    const bool on = c != NULL && c->active;
    field("rx", "%d", on);
    field("lock", "%d", d.locked);
    field("sl", "%u", rssiToSlevel(rtx_getRssi()));
    field("dec", "%u", decLevel(d.locked, d.symbolError));
    if (d.ccKnown)
        field("cc", "%u", d.colourCode);
    field("call", "%d", on);
    field("bs", "%d", d.sync == DMR_SYNC_BS);
    field("t3", "%d", d.tier3);
    field("ts1", "%d", d.slot[1].active);
    field("ts2", "%d", d.slot[2].active);
    if (c == NULL)
        return;
    field("shw", "1");
    field("ca", "%lu", (unsigned long)(now - c->start));
    field("slot", "%u", c->call.slot);
    field("ccc", "%u", c->call.colourCode);
    field("late", "%d", c->call.lateEntry);
    field("enc", "%d", c->call.encrypted);
    field("emg", "%d", c->call.ids && (c->call.options & DMR_OPT_EMERGENCY));
    if (!c->call.ids)
        return;
    field("g", "%d", c->call.group);
    field("dst", "%lu", (unsigned long)c->call.dst);
    name("dstn", chlist_dmrName(c->call.dst));
    field("src", "%lu", (unsigned long)c->call.src);
    name("srcn", chlist_dmrName(c->call.src));
    name("ta", d.alias[c->call.slot <= 2 ? c->call.slot : 0]);
}

/* The modes that need the extra memory (extra_ram_rt950.c) */

static void __attribute__((noinline)) nxdnFields(long long now)
{
    struct nxdnStatus n;
    nxdn_getStatus(&n);
    const struct nxdnStatusCall *c = nxdn_shownCall(&n, now);
    const bool on = c != NULL && c->active;
    if (state.nxdn96)
        field("n96", "1");
    field("rx", "%d", on);
    field("lock", "%d", n.locked);
    field("sl", "%u", rssiToSlevel(rtx_getRssi()));
    field("dec", "%u", decLevel(n.locked, n.symbolError));
    if (n.ranKnown)
        field("ran", "%u", n.ran);
    if (n.control)
        field("cch", "1");
    if (n.searching)
        field("srch", "1");
    if (n.followHz != 0)
        field("fol", "%lu", (unsigned long)n.followHz);
    if (n.location != 0)
        field("loc", "%06lx", (unsigned long)n.location);
    field("call", "%d", on);
    if (c == NULL)
        return;
    field("shw", "1");
    field("ca", "%lu", (unsigned long)(now - c->start));
    field("late", "%d", c->call.lateEntry);
    if (c->call.ranKnown)
        field("cran", "%u", c->call.ran);
    field("enc", "%d", c->call.cipher != 0);
    field("emg", "%d", c->call.emergency);
    if (!c->call.ids)
        return;
    field("g", "%d", c->call.group);
    field("dst", "%u", c->call.dst);
    name("dstn", chlist_nxdnName(c->call.dst));
    field("src", "%u", c->call.src);
    name("srcn", chlist_nxdnName(c->call.src));
}

static void __attribute__((noinline)) p25Fields(long long now)
{
    struct p25Status p;
    const char *group = NULL;
    p25_getStatus(&p);
    const struct p25StatusCall *c = p25_shownCall(&p, now);
    const bool on = c != NULL && c->active;
    field("rx", "%d", on);
    field("lock", "%d", p.locked);
    field("sl", "%u", rssiToSlevel(rtx_getRssi()));
    field("dec", "%u", decLevel(p.locked, p.symbolError));
    if (p.nacKnown)
        field("nac", "%03x", p.nac);
    if (p.control)
        field("cch", "1");
    if (p.searching)
        field("srch", "1");
    if (p.followHz != 0) {
        field("fol", "%lu", (unsigned long)p.followHz);
        if (p.followTdma)
            field("fts", "%u", p.followSlot + 1u);
    }
    if (p.siteKnown)
        field("site", "%03x-%u-%u", p.sysid, p.rfss, p.site);
    if (p.tdmaSite)
        field("ph2", "1");
    if (p.netKnown)
        field("wacn", "%05lx", (unsigned long)p.wacn);
    const struct p25TdmaCall *t = p25_shownTdma(&p, now);
    if (t != NULL) {
        field("p2g", "%d", t->grant.group);
        field("p2dst", "%lu", (unsigned long)t->grant.dst);
        field("p2src", "%lu", (unsigned long)t->grant.src);
        field("p2f", "%lu", (unsigned long)t->hz);
        field("p2s", "%u", t->slot + 1);
        if (t->grant.group)
            chlist_p25Talkgroup(t->grant.dst, &group, NULL, NULL, NULL);
        name("p2n", group);
    }
    field("call", "%d", on);
    if (c == NULL)
        return;
    field("shw", "1");
    field("ca", "%lu", (unsigned long)(now - c->start));
    field("late", "%d", c->call.lateEntry);
    field("cnac", "%03x", c->call.nac);
    const bool encrypted = c->call.encKnown && c->call.encrypted;
    field("enc", "%d", encrypted);
    if (encrypted)
        field("alg", "%02x", c->call.algId);
    field("emg", "%d", c->call.emergency);
    if (c->call.ids || c->call.dstKnown) {
        field("g", "%d", c->call.group);
        field("dst", "%lu", (unsigned long)c->call.dst);
        group = NULL;
        if (c->call.group)
            chlist_p25Talkgroup(c->call.dst, &group, NULL, NULL, NULL);
        name("dstn", group);
    }
    if (c->call.ids)
        field("src", "%lu", (unsigned long)c->call.src);
}

/** D-STAR and YSF: callsigns, which the page shows as names */
static void __attribute__((noinline)) dvFields(long long now)
{
    struct dvStatus d;
    dv_getStatus(&d);
    const struct dvCall *c = dv_shownCall(&d, now);
    const bool on = c != NULL && c->active;
    field("rx", "%d", on);
    field("lock", "%d", d.locked);
    field("sl", "%u", rssiToSlevel(rtx_getRssi()));
    field("dec", "%u", d.locked ? 255u : 0u);
    field("call", "%d", on);
    if (c == NULL)
        return;
    field("shw", "1");
    field("ca", "%lu", (unsigned long)(now - c->start));
    field("late", "%d", c->late);
    name("dstn", c->dst);
    name("ta", c->src);
    name("via", c->rpt1);
    name("msg", c->text);
    if (state.channel.mode == OPMODE_YSF)
        field("dg", "%u", c->dgid);
}

static void __attribute__((noinline)) dpmrFields(long long now)
{
    struct dpmrStatus d;
    char id[DPMR_ID_TEXT], text[DPMR_ID_TEXT + 4];
    dpmr_getStatus(&d);
    const struct dpmrStatusCall *c = dpmr_shownCall(&d, now);
    const bool on = c != NULL && c->active;
    field("rx", "%d", on);
    field("lock", "%d", d.locked);
    field("sl", "%u", rssiToSlevel(rtx_getRssi()));
    field("dec", "%u", decLevel(d.locked, d.symbolError));
    field("call", "%d", on);
    if (c == NULL)
        return;
    field("shw", "1");
    field("ca", "%lu", (unsigned long)(now - c->start));
    field("late", "%d", c->call.late);
    if (c->call.codeKnown)
        field("pcc", "%u", c->call.code);
    field("emg", "%d", c->call.emergency);
    field("enc", "%d", c->call.scrambled && dpmr_silentText(c) != NULL);
    name("msg", dpmr_silentText(c));
    if (c->call.calledKnown) {
        const bool group = dpmr_idIsGroup(c->call.called);
        field("g", "%d", group);
        dpmr_idText(c->call.called, id);
        sniprintf(text, sizeof(text), "%s %s", group ? "TG" : "To", id);
        name("dstn", text);
    }
    if (c->call.ownKnown) {
        dpmr_idText(c->call.own, id);
        sniprintf(text, sizeof(text), "ID %s", id);
        name("ta", text);
    }
}

/** How well the mode is heard: the page's network view */
static void quality(unsigned error, bool inverted, uint32_t good, uint32_t bad)
{
    field("se", "%u", error);
    field("inv", "%d", inverted);
    field("good", "%lu", (unsigned long)good);
    field("bad", "%lu", (unsigned long)bad);
}

static void hold(uint32_t id)
{
    if (id != 0)
        field("hold", "%lu", (unsigned long)id);
}

static void __attribute__((noinline)) dmrInfo(void)
{
    struct dmrStatus d;
    dmr_getStatus(&d);
    quality(d.symbolError, d.inverted, d.goodBursts, d.badBursts);
    hold(dmrStatus_hold());
}

static void __attribute__((noinline)) nxdnInfo(void)
{
    struct nxdnStatus n;
    nxdn_getStatus(&n);
    quality(n.symbolError, n.inverted, n.goodFrames, n.badFrames);
    hold(nxdnStatus_hold());
}

static void __attribute__((noinline)) p25Info(void)
{
    struct p25Status p;
    p25_getStatus(&p);
    quality(p.symbolError, p.inverted, p.goodFrames, p.badFrames);
    hold(p25Status_hold());
}

static void __attribute__((noinline)) dpmrInfo(void)
{
    struct dpmrStatus d;
    dpmr_getStatus(&d);
    quality(d.symbolError, d.inverted, d.goodFrames, d.badFrames);
}

/** The trunked site's control channel roamed to; 0 for none */
static uint32_t __attribute__((noinline)) roamedHz(uint8_t mode)
{
    if (mode == OPMODE_NXDN) {
        struct nxdnStatus n;
        nxdn_getStatus(&n);
        return n.control ? n.tunedHz : 0;
    }
    if (mode == OPMODE_P25) {
        struct p25Status p;
        p25_getStatus(&p);
        return p.control ? p.tunedHz : 0;
    }
    return 0;
}

/** What FM is heard on now, 0 for nothing: the channel, B or C, or weather */
static uint32_t __attribute__((noinline)) heardHz(void)
{
    if (rtx_rxSquelchOpen())
        return state.watchHz != 0 ? state.watchHz : state.channel.rx_frequency;
    return rtx_secondOpen(NULL) ? rtx_getCurrentStatus().second.hz : 0;
}

static void fmFields(void)
{
    const channel_t *ch = &state.channel;
    char tone[12];
    if (ch->am)
        field("am", "1");
    field("bw", "%u", ch->bandwidth == BW_12_5 ? 125u : 250u);
    field("pw", "%lu", (unsigned long)ch->power);
    field("ro", "%d", ch->rx_only);
    field("txf", "%lu", (unsigned long)ch->tx_frequency);
    field("st", "%lu", (unsigned long)freq_steps[state.step_index]);
    field("tte", "%d", ch->fm.txToneEn);
    field("rte", "%d", ch->fm.rxToneEn);
    _ui_toneName(tone, sizeof(tone), ch->fm.txTone, ch->txDcs, ch->txDcsInv);
    field("tt", "%s", tone);
    _ui_toneName(tone, sizeof(tone), ch->fm.rxTone, ch->rxDcs, ch->rxDcsInv);
    field("rt", "%s", tone);
    field("tdcs", "%d", ch->txDcs);
    if (state.watchHz != 0 && state.watchTxOk)
        field("wf", "%lu", (unsigned long)state.watchHz);
    if (state.dwSide != 0)
        field("dwb", "%u", state.watchHz != 0 ? 2u : 1u);
    const uint32_t heard = heardHz();
    field("rx", "%d", heard != 0);
    if (heard != 0 && heard != ch->rx_frequency)
        field("hf", "%lu", (unsigned long)heard);
}

static const char modeLetters[] = "?FDMTNPSYR"; /* By OPMODE_ value */

static char modeLetter(uint8_t mode)
{
    return mode < sizeof(modeLetters) - 1 ? modeLetters[mode] : '?';
}

/** Less often over Bluetooth, and more so at its slow rate */
static long long period(int cable, int fast, int slow)
{
    return port == SERIAL_CABLE ? cable : bt.baud == BT_FAST ? fast : slow;
}

static bool statusPacket(long long now)
{
    if (now - due.statusCheck < period(250, 700, 2500))
        return false;
    due.statusCheck = now;

    const uint8_t mode = state.channel.mode;
    textLength = 0;
    field("t", "%lu", (unsigned long)now);
    const size_t timeLength = textLength;
    field("m", "%c", modeLetter(mode));
    field("r", "%d", (int)rtx_getRssi());
    field("tx", "%d", rtx_getCurrentStatus().opStatus == TX);
    if (bcast_playing())
        field("bc", "1");
    field("ad", "%lu", (unsigned long)audioDropped);
    field("vm", "%d", state.settings.memChannel != 0);
#ifdef CONFIG_TETRA
    if (mode == OPMODE_TETRA)
        tetraFields(now);
    else
#endif
    {
        const uint32_t roamed = roamedHz(mode);
        if (roamed != 0 && roamed != state.channel.rx_frequency) {
            field("f", "%lu", (unsigned long)roamed);
        } else {
            char buf[CPS_STR_SIZE + 1];
            sniprintf(buf, sizeof(buf), "%.*s", CPS_STR_SIZE,
                      state.channel.name);
            field("f", "%lu", (unsigned long)state.channel.rx_frequency);
            name("ch", buf);
            field("cn", "%u", (unsigned)state.channel_number);
        }
        switch (mode) {
            case OPMODE_DMR:
                dmrFields(now);
                break;
            case OPMODE_NXDN:
                nxdnFields(now);
                break;
            case OPMODE_P25:
                p25Fields(now);
                break;
            case OPMODE_DSTAR:
            case OPMODE_YSF:
                dvFields(now);
                break;
            case OPMODE_DPMR:
                dpmrFields(now);
                break;
            default:
                fmFields();
                break;
        }
    }

    const char *text = (const char *)packet + HEADER_SIZE;
    const uint32_t h = hash(text + timeLength, textLength - timeLength);
    if (h == due.statusHash && now - due.status < period(1000, 3000, 8000))
        return false;
    due.statusHash = h;
    due.status = now;
    return send(PCLINK_STATUS, textLength);
}

static bool infoPacket(long long now)
{
    if (!due.infoNow && now - due.info < period(1000, 5000, 15000))
        return false;
    due.infoNow = false;
    due.info = now;

    textLength = 0;
    field("radio", "rt950");
    field("fw", "%s", GIT_VERSION);
    field("bd", "%lu",
          (unsigned long)(port == SERIAL_CABLE ? CABLE_BAUD :
                          bt.wanted            ? BT_FAST :
                                                 bt.baud));
    if (screen.complete)
        field("sc", "%u", screen.crc);
    field("bat", "%u", state.charge);
    uint8_t modes[10];
    char ctl[sizeof(modes) + 1];
    const uint8_t n = ui_modesBuiltIn(modes, sizeof(modes));
    for (uint8_t i = 0; i < n; i++)
        ctl[i] = modeLetter(modes[i]);
    ctl[n] = '\0';
    field("ctl", "%s", ctl);
    field("cmds", "%lu", (unsigned long)commands);
#ifdef CONFIG_TETRA
    if (state.channel.mode == OPMODE_TETRA)
        tetraInfo(now);
#endif
    switch (state.channel.mode) {
        case OPMODE_DMR:
            dmrInfo();
            break;
        case OPMODE_NXDN:
            nxdnInfo();
            break;
        case OPMODE_P25:
            p25Info();
            break;
        case OPMODE_DPMR:
            dpmrInfo();
            break;
        default:
            break;
    }
    return send(PCLINK_INFO, textLength);
}

void pclink_settingsRequest(void)
{
    due.settingsNow = true;
}

static bool settingsPacket(long long now)
{
    if (!due.settingsNow && now - due.settings < period(1000, 3000, 10000))
        return false;
    due.settings = now;
    char *text = (char *)packet + HEADER_SIZE;
    const size_t n = pclink_settingsText(text, PAYLOAD_MAX);
    const uint32_t h = hash(text, n);
    if (!due.settingsNow && h == due.settingsHash)
        return false;
    due.settingsNow = false;
    due.settingsHash = h;
    return send(PCLINK_SETTINGS, n);
}

/* ---- The screen ---- */

void pclink_screenRefresh(void)
{
    memset(screen.sent, 0, sizeof(screen.sent));
    screen.known = false;
}

static bool screenPacket(long long now)
{
    /* The next piece of a frame at once, a new frame only so often */
    if ((!screen.known || screen.complete)
        && now - due.screen < SCREEN_CHECK_MS)
        return false;
    size_t length;
    uint32_t seq;
    const uint8_t *list = gfxScaled_frame(&length, &seq);
    if (list == NULL || length == 0)
        return false;
    if (!screen.known || screen.seq != seq) {
        due.screen = now;
        screen.seq = seq;
        screen.length = (uint16_t)length;
        screen.crc = crc16(list, length);
        screen.known = true;
        screen.complete = false;
        /* The computer drops what is past the end of a shorter list */
        for (size_t b = (length + PATCH_BYTES - 1) / PATCH_BYTES;
             b < PATCH_BLOCKS; b++)
            screen.sent[b] = 0;
    }
    if (screen.complete)
        return false;

    for (size_t b = 0, at = 0; at < length; b++, at += PATCH_BYTES) {
        const size_t n = length - at < PATCH_BYTES ? length - at : PATCH_BYTES;
        const uint32_t h32 = hash(list + at, n);
        const uint16_t h = (uint16_t)((h32 ^ (h32 >> 16)) | 1);
        const bool last = at + n == length;
        /* The last piece also tells of a new length */
        if (screen.sent[b] == h && !(last && screen.lengthSent != length))
            continue;
        screen.sent[b] = h;
        if (last)
            screen.lengthSent = (uint16_t)length;
        uint8_t *p = packet + HEADER_SIZE;
        put16(p, screen.crc);
        put16(p + 2, screen.length);
        put16(p + 4, (uint16_t)at);
        memcpy(p + 6, list + at, n);
        return send(PCLINK_PATCH, 6 + n);
    }
    screen.complete = true;
    return false;
}

/* ---- Commands ---- */

/* A short press, and one past the long-press time (700 ms, input.h) */
#define KEY_SHORT_MS 150
#define KEY_LONG_MS 900

/** "@k name[+name...] [l]" */
static bool pressKeys(char *spec, bool longPress)
{
    static const struct {
        char name[6];
        uint32_t key;
    } names[] = {
        { "star", KEY_STAR }, { "hash", KEY_HASH }, { "green", KEY_ENTER },
        { "red", KEY_ESC },   { "up", KEY_UP },     { "down", KEY_DOWN },
        { "left", KEY_LEFT }, { "right", KEY_RIGHT }, { "side", KEY_MONI },
        { "p1", KEY_F1 },     { "p2", KEY_F2 },     { "0", KEY_0 },
        { "1", KEY_1 },       { "2", KEY_2 },       { "3", KEY_3 },
        { "4", KEY_4 },       { "5", KEY_5 },       { "6", KEY_6 },
        { "7", KEY_7 },       { "8", KEY_8 },       { "9", KEY_9 },
    };
    if (strcmp(spec, "kl") == 0 || strcmp(spec, "kr") == 0) {
        rt950_turnKnob(spec[1] == 'r' ? 1 : -1);
        return true;
    }
    uint32_t keys = 0;
    for (char *k = strtok(spec, "+"); k != NULL; k = strtok(NULL, "+")) {
        size_t i = 0;
        while (i < sizeof(names) / sizeof(names[0])
               && strcmp(k, names[i].name) != 0)
            i++;
        if (i == sizeof(names) / sizeof(names[0]))
            return false;
        keys |= names[i].key;
    }
    if (keys == 0)
        return false;
    rt950_pressKeys(keys, longPress ? KEY_LONG_MS : KEY_SHORT_MS);
    return true;
}

/** @return false if it is no command */
static bool execute(enum rt950Serial from, char *cmd)
{
    char *arg = cmd + 1;
    if (*arg == ' ')
        arg++;
    else if (*arg != '\0')
        return false;
    switch (cmd[0]) {
        case 'h':
            break;
        case 'm': {
            const char *at = *arg ? strchr(modeLetters + 1, *arg) : NULL;
            if (at != NULL && arg[1] == '\0'
                && ui_requestMode((uint8_t)(at - modeLetters)))
                commands++;
            break;
        }
        case 's': {
            char *value = strchr(arg, ' ');
            if (value != NULL) {
                *value++ = '\0';
                if (pclink_settingsSet(arg, value))
                    commands++;
            }
            /* Taken or not, the page sees the value the radio has */
            pclink_settingsRequest();
            break;
        }
        case 'k': {
            char *opt = strchr(arg, ' ');
            if (opt != NULL)
                *opt++ = '\0';
            if (pressKeys(arg, opt != NULL && opt[0] == 'l'))
                commands++;
            break;
        }
        case 'v':
            pclink_screenRefresh();
            commands++;
            break;
        case 'g':
            pclink_settingsRequest();
            commands++;
            break;
        case 'b':
            if (from == SERIAL_BLUETOOTH && atoi(arg) == BT_FAST) {
                due.infoNow = true; /* The answer */
                bt.wanted = bt.baud != BT_FAST;
            }
            break;
        case 'a': /* The C62's: a computer doesn't make this one transmit */
        case 'p':
            break;
        default:
            return false;
    }
    return true;
}

bool rt950_computerOn(void)
{
    return active;
}

static void activate(enum rt950Serial from)
{
    /* What was being sent is for another port, or old */
    audioOn = false;
    rt950_serialReset();
    port = from;
    active = true;
    slotTail = slotHead;
    memset(&due, 0, sizeof(due));
    due.infoNow = true;
    due.settingsNow = true;
    pclink_screenRefresh();
}

static void readPort(enum rt950Serial from, long long now)
{
    int c;
    while ((c = rt950_serialRead(from)) >= 0) {
        const uint8_t n = line[from].length;
        if (c == '\n' || c == '\r') {
            line[from].text[n] = '\0';
            if (!line[from].bad && n > 1 && line[from].text[0] == '@'
                && !(active && port == SERIAL_CABLE && from != port)
                && execute(from, line[from].text + 1)) {
                if (!active || port != from) {
                    /* Not what was asked for only: everything */
                    const bool answer = bt.wanted;
                    activate(from);
                    bt.wanted = answer;
                }
                lastCommand = now;
                if (from == SERIAL_CABLE)
                    rt950_plugIsComputer();
                if (from == SERIAL_BLUETOOTH) {
                    bt.unsure = false;
                    bt.bad = 0;
                }
            }
            line[from].length = 0;
            line[from].bad = false;
        } else if (c < 0x20 || c > 0x7E) {
            line[from].bad = true;
            if (from == SERIAL_BLUETOOTH && bt.bad < 255)
                bt.bad++;
        } else if (n < sizeof(line[from].text) - 1) {
            line[from].text[n] = (char)c;
            line[from].length++;
        } else {
            line[from].bad = true;
        }
    }
}

/* ---- Bluetooth ---- */

static void btRate(uint32_t baud, long long now)
{
    rt950_serialStart(SERIAL_BLUETOOTH, baud);
    bt.baud = baud;
    bt.changed = now;
    bt.bad = 0;
    bt.wanted = false;
}

static void bluetooth(long long now)
{
    if (state.settings.bluetooth != bt.on) {
        bt.on = state.settings.bluetooth;
        bt.unsure = false;
        if (bt.on) {
            btRate(BT_SLOW, now);
        } else {
            rt950_serialStop(SERIAL_BLUETOOTH);
            if (port == SERIAL_BLUETOOTH)
                active = false;
        }
    }
    if (!bt.on)
        return;
    if (bt.unsure && now - bt.changed > BT_CONFIRM_MS) {
        bt.unsure = false;
        btRate(BT_SLOW, now);
    }
    const bool live = active && port == SERIAL_BLUETOOTH && !bt.unsure;
    if (!live && bt.bad >= BT_SWAP_BAD && now - bt.changed > BT_SWAP_MS)
        btRate(bt.baud == BT_FAST ? BT_SLOW : BT_FAST, now);
}

/** @return whether the module can take another burst */
static bool btReady(long long now)
{
    if (bt.unsure || !rt950_serialIdle(SERIAL_BLUETOOTH))
        return false;
    if (bt.burst) {
        bt.burst = false;
        bt.next = now + (bt.baud == BT_FAST ? 100 : 50);
    }
    return now >= bt.next;
}

/* ---- Every 5 ms, by the main thread ---- */

void pclink_poll(void)
{
    static bool started;
    if (state.devStatus != RUNNING)
        return;
    const long long now = getTick();
    if (!started) {
        started = true;
        rt950_serialStart(SERIAL_CABLE, CABLE_BAUD);
    }
    bluetooth(now);
    for (int p = 0; p < SERIAL_PORTS; p++)
        readPort((enum rt950Serial)p, now);
    if (active && now - lastCommand > ACTIVE_MS)
        active = false;

    /* Bluetooth has no room for sound */
    audioOn = active && port == SERIAL_CABLE;
    rt950_tapPoll(audioOn);

    if (port == SERIAL_BLUETOOTH && !(bt.on && btReady(now)))
        return;
    if (!rt950_serialBusy()) {
        if (port == SERIAL_BLUETOOTH && bt.wanted && !due.infoNow) {
            /* The answer is out */
            btRate(BT_FAST, now);
            bt.unsure = true;
            return;
        }
        if (!active)
            return;
        if (!((due.infoNow && infoPacket(now)) || statusPacket(now)
              || infoPacket(now) || settingsPacket(now) || screenPacket(now)))
            return;
    }
    if (port == SERIAL_BLUETOOTH) {
        rt950_serialBurst(port, bt.baud == BT_FAST ? 160 : 20);
        bt.burst = true;
    }
}
