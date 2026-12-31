/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * PC link (pclink_c62.h): the speaker's sound as IMA ADPCM, and a status line
 * of what is being received, framed for the log sender to put between the
 * TETRA log's lines.
 *
 * Status fields, all modes:
 *   t   uptime, ms           m    mode: F, D, M (M17), T, N
 *   f   receive frequency    r    RSSI, dBm
 *   ch  channel name         cn   its number within its mode (not in T
 *                                 mode: the cell may have changed)
 * In T mode f is the carrier received and ch the list's channel on it, as
 * the radio follows the network away from the memory channel.
 *   rx  1 while receiving a call (FM, M17: the squelch open)
 *   tx  1 while transmitting
 *   ad  audio samples dropped since boot (buffer full)
 *   bc  1 while broadcast FM plays: its sound is not sent, silence is
 * T mode: sync, mcc, mnc, netn (the network's name), la, lan (its name),
 *   call, g (group call), enc,
 *   alarm, voice, cid (call id), dst, dstn, src, srcn, prio (of dst).
 * D mode: lock, cc, call, slot, g, enc, dst, dstn, src, srcn.
 * N mode: lock, ran, call, g, enc, emg, dst, src. N and P mode: srch
 *   (roaming: looking for the strongest control channel); roamed to
 *   another site's control channel, f and ch are that one's and cn is
 *   left out.
 * M17: src, dst (callsigns) while a call is received.
 * sl and dec: the SIG and DEC bars as the radio shows them (S-level 0 to
 * 11, decoding 0 to 255), in T, D and N mode.
 *
 * Info fields, once a second (PCLINK_INFO):
 *   bat  battery, %
 * T mode: dl, dln (the cell and its name, as the screen names it), la,
 *   mcc, mnc, cc (colour code), load, aenc (air encryption), srch (looking
 *   for a better cell), hunt, hunta (a hunt for a cell on unknown
 *   frequencies: percent done, 1 for any network), roam (enum
 *   tetraRoamState), fol (followed carrier),
 *   mv (ms since the last move), pdl, pdln (the cell before), pe (phase
 *   error, %), cfo (carrier offset, Hz), ovr, rsy (overruns, resyncs),
 *   nb (neighbours: freq:la:load:name, separated by |; la 65535 = the
 *   same), ms and msa (carriers measured: freq:rssi:name, and how long ago,
 *   ms), nt (network time hh:mm:ss, then L local or U UTC), sds, sdss,
 *   sdsn, sdsa (the last SDS: text, sender, name, ms ago), flt (filter
 *   chosen), hold, holdn (talkgroup held).
 * D and N mode: se (symbol error, %), inv (polarity inverted), good, bad
 *   (bursts or frames).
 * Numbers are decimal; names have tabs and other control characters
 * replaced by spaces.
 */

#include <zephyr/kernel.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "core/fm_width.h"
#include "core/state.h"
#include "rtx/rtx.h"
#include "core/chlist.h"
#include "core/utils.h"
#ifdef C62_PCLINK_CMD
#include "core/ui.h"
#include "ui/ui_default.h"
#endif
#ifdef CONFIG_TETRA
#include "protocols/TETRA/TetraStatus.h"
#include "protocols/TETRA/TetraIds.h"
#endif
#ifdef CONFIG_DMR_RX
#include "protocols/DMR/DmrStatus.h"
#endif
#ifdef CONFIG_NXDN_RX
#include "protocols/NXDN/NxdnStatus.h"
#endif
#ifdef CONFIG_P25_RX
#include "protocols/P25/P25Status.h"
#endif
#if defined(CONFIG_DSTAR) || defined(CONFIG_YSF)
#include "protocols/DV/DvStatus.h"
#endif
#ifdef CONFIG_DPMR
#include "protocols/DPMR/DpmrStatus.h"
#include "protocols/DPMR/DpmrCoding.h"
#endif
#include "pclink_c62.h"
#include "core/graphics.h"
#include "hwconfig.h"
#ifdef CONFIG_BCAST_FM
#include "core/bcast.h"
#endif

/* The tone as the menus and the FM screen name it (ui_menu.c) */
extern void _ui_toneName(char *buf, size_t len, uint8_t index, bool dcs,
                         bool inv);

static const uint8_t magic[4] = { 0xDA, 0xA5, 0xBE, 0xC3 };
#define HEADER_SIZE 4

/* About a second of speaker samples: the log sender is the lowest priority
 * thread and may wait while the receiver works */
#define RING_SAMPLES 8192
/* The status goes when it changes, at most this often */
#define STATUS_PERIOD_MS 250
/* and at least this often */
#define STATUS_REFRESH_MS 1000
/* A shorter block is sent once the speaker has been quiet this long */
#define FLUSH_MS 60
/* A longer pause than this starts the receiver's playback over */
#define RESTART_MS 200

#define STATUS_MAX 640
#define INFO_MAX 900
#define INFO_PERIOD_MS 1000
#define PACKET_MAX (HEADER_SIZE + INFO_MAX + 2)
/* The settings' text (pclink_settings_c62.c), looked at this often */
#define SETTINGS_MAX INFO_MAX
#define SETTINGS_PERIOD_MS 1000
/* On the wire: the magic, then 7 bits a byte */
#define WIRE_MAX (4 + (PACKET_MAX * 8 + 6) / 7)

/* Samples from the audio worker to the log sender: one writer, one reader */
static int16_t ring[RING_SAMPLES] __attribute__((section(".psram_section")));
static uint32_t ringHead; /* Written by the audio worker */
static uint32_t ringTail; /* Written by the log sender */
static uint32_t ringDropped;

/* The packet being built, and as it goes on the wire. PSRAM (not zeroed):
 * written before it is read */
static uint8_t packet[PACKET_MAX] __attribute__((section(".psram_section")));
static uint8_t wire[WIRE_MAX] __attribute__((section(".psram_section")));
static size_t wireLen;
static size_t wireSent;
/* The last status sent, without its time, to send it again only changed */
static char lastText[STATUS_MAX] __attribute__((section(".psram_section")));
static size_t lastTextLen;

static uint16_t audioSeq;
static int16_t adpcmPred;
static int8_t adpcmIndex;
static uint32_t lastHead;
static long long headMoved;
static long long lastAudio = -RESTART_MS - 1;
static long long lastStatus;
static long long lastCheck;
static long long lastInfo;
#ifdef C62_PCLINK_CMD
static long long lastSettings;
static volatile bool settingsWanted = true;
static char settingsSent[SETTINGS_MAX]
    __attribute__((section(".psram_section")));
static size_t settingsSentLen;
#endif

/* Status snapshots: too big for the sender's stack */
#ifdef CONFIG_TETRA
static struct tetraStatus tetra __attribute__((section(".psram_section")));
#endif
#ifdef CONFIG_DMR_RX
static struct dmrStatus dmr __attribute__((section(".psram_section")));
#endif
#ifdef CONFIG_NXDN_RX
static struct nxdnStatus nxdn __attribute__((section(".psram_section")));
#endif
#ifdef CONFIG_P25_RX
static struct p25Status p25 __attribute__((section(".psram_section")));
#endif
#ifdef CONFIG_DPMR
static struct dpmrStatus dpmr __attribute__((section(".psram_section")));
#endif

void pclink_pushSample(int16_t sample)
{
#ifdef CONFIG_BCAST_FM
    /*
     * The broadcast radio goes to the speaker without the codec, which
     * then hears only its idle input: silence rather than that noise
     */
    if (bcast_playing())
        sample = 0;
#endif
    uint32_t head = ringHead;
    uint32_t tail = __atomic_load_n(&ringTail, __ATOMIC_ACQUIRE);
    if (head - tail >= RING_SAMPLES) {
        ringDropped++;
        return;
    }
    ring[head % RING_SAMPLES] = sample;
    __atomic_store_n(&ringHead, head + 1, __ATOMIC_RELEASE);
}

/* IMA ADPCM, as the browser decodes it */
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
static const int8_t indexTable[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

static uint8_t adpcmEncode(int16_t sample)
{
    int32_t step = stepTable[adpcmIndex];
    int32_t diff = sample - adpcmPred;
    uint8_t code = 0;
    if (diff < 0) {
        code = 8;
        diff = -diff;
    }
    /* The decoder's reconstruction, followed exactly */
    int32_t delta = step >> 3;
    if (diff >= step) {
        code |= 4;
        diff -= step;
        delta += step;
    }
    if (diff >= step >> 1) {
        code |= 2;
        diff -= step >> 1;
        delta += step >> 1;
    }
    if (diff >= step >> 2) {
        code |= 1;
        delta += step >> 2;
    }
    int32_t pred = adpcmPred + ((code & 8) ? -delta : delta);
    if (pred > 32767)
        pred = 32767;
    if (pred < -32768)
        pred = -32768;
    adpcmPred = (int16_t)pred;
    int idx = adpcmIndex + indexTable[code & 7];
    adpcmIndex = (int8_t)((idx < 0) ? 0 : (idx > 88) ? 88 : idx);
    return code;
}

/* CRC-16/CCITT-FALSE, as the baseband dump */
static uint16_t crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++)
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) :
                                   (uint16_t)(crc << 1);
    }
    return crc;
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

/** Frame the payload already in packet + HEADER_SIZE, and encode it */
static void frame(uint8_t type, size_t n)
{
    packet[0] = type;
    packet[1] = PCLINK_VERSION;
    put16(packet + 2, (uint16_t)n);
    put16(packet + HEADER_SIZE + n, crc16(packet, HEADER_SIZE + n));
    size_t len = HEADER_SIZE + n + 2;

    memcpy(wire, magic, sizeof(magic));
    size_t w = sizeof(magic);
    uint32_t acc = 0;
    unsigned int bits = 0;
    for (size_t i = 0; i < len; i++) {
        acc |= (uint32_t)packet[i] << bits;
        bits += 8;
        while (bits >= 7) {
            wire[w++] = (uint8_t)(0x80 | (acc & 0x7F));
            acc >>= 7;
            bits -= 7;
        }
    }
    if (bits > 0)
        wire[w++] = (uint8_t)(0x80 | (acc & 0x7F));
    wireLen = w;
    wireSent = 0;
}

static void audioPacket(uint32_t count, long long now)
{
    uint8_t *p = packet + HEADER_SIZE;
    uint8_t flags = 0;
    if (now - lastAudio > RESTART_MS) {
        flags |= PCLINK_AUDIO_RESTART;
        adpcmPred = 0;
        adpcmIndex = 0;
    }
    put16(p, audioSeq++);
    put16(p + 2, (uint16_t)count);
    put16(p + 4, (uint16_t)adpcmPred);
    p[6] = (uint8_t)adpcmIndex;
    p[7] = flags;
    uint8_t *out = p + 8;
    uint32_t tail = ringTail;
    for (uint32_t i = 0; i < count; i++) {
        uint8_t code = adpcmEncode(ring[(tail + i) % RING_SAMPLES]);
        if (i & 1)
            out[i / 2] |= (uint8_t)(code << 4);
        else
            out[i / 2] = code;
    }
    __atomic_store_n(&ringTail, tail + count, __ATOMIC_RELEASE);
    lastAudio = now;
    frame(PCLINK_AUDIO, 8 + (count + 1) / 2);
}

/* The status or info text, field by field */
static char *statusText;
static size_t statusLen;
static size_t statusCap;

static void field(const char *key, const char *fmt, ...)
{
    if (statusLen + 2 >= statusCap)
        return;
    int n = snprintf(statusText + statusLen, statusCap - statusLen,
                     "%s%s=", statusLen ? "\t" : "", key);
    if (n < 0 || statusLen + (size_t)n >= statusCap)
        return;
    statusLen += (size_t)n;
    va_list ap;
    va_start(ap, fmt);
    n = vsnprintf(statusText + statusLen, statusCap - statusLen, fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    size_t end = statusLen + (size_t)n;
    if (end >= statusCap)
        end = statusCap - 1;
    /* Names: no tabs or control characters in a value */
    for (size_t i = statusLen; i < end; i++)
        if ((unsigned char)statusText[i] < 0x20
            || (unsigned char)statusText[i] > 0x7E)
            statusText[i] = ' ';
    statusLen = end;
}

static void name(const char *key, const char *value)
{
    if (value != NULL && value[0] != '\0')
        field(key, "%s", value);
}

#ifdef CONFIG_TETRA
/**
 * The list's TETRA channel on a frequency, as the screen names the cell.
 * The list only (read-only flash), not the FM channels saved on the radio.
 */
static bool tetraChannelName(uint32_t freq, char *buf, size_t len)
{
    struct chlistChannel ch;
    for (size_t i = 0; chlist_channel(i, &ch); i++) {
        if (ch.mode == OPMODE_TETRA && ch.rxHz == freq && ch.name != NULL) {
            snprintf(buf, len, "%s", ch.name);
            return true;
        }
    }
    return false;
}
#endif

#if defined(CONFIG_NXDN_ROAM) || defined(CONFIG_P25_ROAM)
/** The list's channel of a mode on a frequency: a site roamed to */
static bool roamedName(uint8_t mode, uint32_t freq, char *buf, size_t len)
{
    struct chlistChannel ch;
    for (size_t i = 0; chlist_channel(i, &ch); i++) {
        if (ch.mode == mode && ch.rxHz == freq && ch.name != NULL) {
            snprintf(buf, len, "%s", ch.name);
            return true;
        }
    }
    return false;
}
#endif

/** DMR and NXDN's DEC bar, as the screen: full at 12% symbol error, empty
 * at 40% */
static __attribute__((unused)) unsigned decLevel(bool locked,
                                                 unsigned symbolError)
{
    if (!locked || symbolError >= 40)
        return 0;
    return symbolError <= 12 ? 255 : (40 - symbolError) * 255 / 28;
}

#ifdef CONFIG_TETRA
/* The neighbour and measurement lists, built before they go in a field */
static char list[320] __attribute__((section(".psram_section")));

/** A name in a list: no separators in it */
static void listName(char *at, size_t len, const char *name)
{
    snprintf(at, len, "%s", name ? name : "");
    for (; *at; at++)
        if (*at == '|' || *at == ':')
            *at = ' ';
}

/**
 * Name of a cell, as the screen names it: its location area's, else the
 * list's one channel on its carrier without the carrier number, else the
 * network's name and "LA n", else "LA n".
 */
static void cellName(uint16_t mcc, uint16_t mnc, uint16_t la,
                      uint32_t dlFreq, char *buf, size_t len)
{
    const char *laName = tetraIds_laName(la);
    if (laName != NULL) {
        snprintf(buf, len, "%s", laName);
        return;
    }
    struct chlistChannel ch;
    unsigned matches = 0;
    for (size_t i = 0; chlist_channel(i, &ch); i++) {
        if (ch.mode != OPMODE_TETRA || ch.rxHz != dlFreq || ch.name == NULL)
            continue;
        if (matches++ == 0)
            snprintf(buf, len, "%s", ch.name);
    }
    if (matches == 1) {
        size_t n = strlen(buf);
        if (n > 2 && buf[n - 2] == ' ' && buf[n - 1] >= '0'
            && buf[n - 1] <= '9')
            buf[n - 2] = '\0';
        return;
    }
    const char *network = tetraIds_mncName(mcc, mnc);
    if (network != NULL)
        snprintf(buf, len, "%s LA %u", network, la);
    else
        snprintf(buf, len, "LA %u", la);
}
#endif

/** The slower facts, once a second */
static void infoPacket(long long now)
{
    statusText = (char *)packet + HEADER_SIZE;
    statusLen = 0;
    statusCap = INFO_MAX;

    field("bat", "%u", state.charge);
#ifdef C62_PCLINK_CMD
    {
        static const char letters[] = "?FDMTNPSYR";
        uint8_t modes[10];
        char ctl[sizeof(modes) + 1];
        uint8_t n = ui_modesBuiltIn(modes, sizeof(modes));
        for (uint8_t i = 0; i < n; i++)
            ctl[i] = modes[i] < sizeof(letters) - 1 ? letters[modes[i]] : '?';
        ctl[n] = '\0';
        field("ctl", "%s", ctl);
        field("cmds", "%lu", (unsigned long)pclink_commandCount());
#ifdef C62_PCLINK_DEBUG
        /* "@d" debug commands are taken */
        field("dbg", "1");
#endif
        /* Modes the computer's microphone can transmit in */
#ifdef CONFIG_DMR_TX_VOICE
        field("txa", "FD");
#else
        field("txa", "F");
#endif
    }
#endif
    switch (state.channel.mode) {
#ifdef CONFIG_TETRA
        case OPMODE_TETRA: {
            char cell[CPS_STR_SIZE + 1];
            tetra_getStatus(&tetra);
            if (tetra.sysinfo) {
                field("dl", "%lu", (unsigned long)tetra.dlFreq);
                cellName(tetra.cell ? tetra.mcc : 0, tetra.cell ? tetra.mnc : 0,
                         tetra.la, tetra.dlFreq, cell, sizeof(cell));
                field("dln", "%s", cell);
                field("la", "%u", tetra.la);
            }
            if (tetra.cell) {
                field("mcc", "%u", tetra.mcc);
                field("mnc", "%u", tetra.mnc);
                field("cc", "%u", tetra.colourCode);
            }
            field("load", "%u", tetra.load);
            field("aenc", "%d", tetra.airEncryption);
            field("srch", "%d", tetra.searching);
            /* Hunting for a cell on unknown frequencies: how far, and
             * whether for any network */
            if (tetra.searching && tetra.huntPercent <= 100) {
                field("hunt", "%u", tetra.huntPercent);
                /* 0 nearby, 1 all bands, 2 the range typed */
                field("hunta", "%d", tetra.huntRange ? 2 : tetra.huntAny);
            }
            field("roam", "%u", tetra.roamState);
            if (tetra.followHz)
                field("fol", "%lu", (unsigned long)tetra.followHz);
            if (tetra.cellChanged != 0) {
                field("mv", "%lu", (unsigned long)(now - tetra.cellChanged));
                if (tetra.prevDlFreq != 0) {
                    field("pdl", "%lu", (unsigned long)tetra.prevDlFreq);
                    cellName(0, 0, tetra.prevLa, tetra.prevDlFreq, cell,
                             sizeof(cell));
                    field("pdln", "%s", cell);
                }
            }
            field("pe", "%u", tetra.phaseErr);
            field("cfo", "%d", tetra.carrierHz);
            field("ovr", "%u", tetra.overruns);
            field("rsy", "%u", tetra.resyncs);

            size_t n = 0;
            for (uint8_t i = 0; i < tetra.nNeighbours && n < sizeof(list) - 48;
                 i++) {
                const struct tetraStatusNeighbour *nb = &tetra.neighbour[i];
                char nm[CPS_STR_SIZE + 1] = "";
                if (!tetraChannelName(nb->freq, nm, sizeof(nm)))
                    nm[0] = '\0';
                n += (size_t)snprintf(list + n, sizeof(list) - n,
                                      "%s%lu:%u:%u:", n ? "|" : "",
                                      (unsigned long)nb->freq, nb->la,
                                      nb->load);
                listName(list + n, sizeof(list) - n, nm);
                n += strlen(list + n);
            }
            if (n)
                field("nb", "%s", list);

            n = 0;
            for (uint8_t i = 0; i < tetra.nMeasured && n < sizeof(list) - 48;
                 i++) {
                const struct tetraStatusMeasured *m = &tetra.measured[i];
                char nm[CPS_STR_SIZE + 1] = "";
                if (!tetraChannelName(m->freq, nm, sizeof(nm)))
                    nm[0] = '\0';
                n += (size_t)snprintf(list + n, sizeof(list) - n,
                                      "%s%lu:%d:", n ? "|" : "",
                                      (unsigned long)m->freq, m->rssi);
                listName(list + n, sizeof(list) - n, nm);
                n += strlen(list + n);
            }
            if (n) {
                field("ms", "%s", list);
                field("msa", "%lu", (unsigned long)(now - tetra.measuredTime));
            }

            uint16_t year, day;
            uint32_t sec;
            bool local;
            if (tetraStatus_timeNow(&year, &day, &sec, &local))
                field("nt", "%02lu:%02lu:%02lu%c",
                      (unsigned long)(sec / 3600 % 24),
                      (unsigned long)(sec / 60 % 60), (unsigned long)(sec % 60),
                      local ? 'L' : 'U');

            if (tetra.sdsSrc != 0) {
                /* The whole text, as the radio's message list keeps it
                 * (127 letters), not line 1's 63 */
                struct tetraMessage msg;
                if (tetraStatus_messageCount() > 0
                    && tetraStatus_message(0, &msg)) {
                    field("sds", "%s", msg.text);
                    field("sdsd", "%lu", (unsigned long)msg.dst);
                } else {
                    field("sds", "%s", tetra.sds);
                }
                field("sdss", "%lu", (unsigned long)tetra.sdsSrc);
                if (tetraIds_nameOf(tetra.sdsSrc, cell, sizeof(cell)))
                    field("sdsn", "%s", cell);
                field("sdsa", "%lu", (unsigned long)(now - tetra.sdsTime));
            }
            if (tetraIds_filterCount() > 1) {
                name("flt", tetraIds_filterName(tetraIds_selectedFilter()));
                field("flti", "%u", (unsigned)tetraIds_selectedFilter());
            }
            uint32_t held = tetraIds_held();
            if (held != 0) {
                field("hold", "%lu", (unsigned long)held);
                if (tetraIds_nameOf(held, cell, sizeof(cell)))
                    field("holdn", "%s", cell);
            }
            break;
        }
#endif
#ifdef CONFIG_DMR_RX
        case OPMODE_DMR:
            dmr_getStatus(&dmr);
            field("se", "%u", dmr.symbolError);
            field("inv", "%d", dmr.inverted);
            field("good", "%lu", (unsigned long)dmr.goodBursts);
            field("bad", "%lu", (unsigned long)dmr.badBursts);
            if (dmrStatus_hold() != 0)
                field("hold", "%lu", (unsigned long)dmrStatus_hold());
            break;
#endif
#ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN:
            nxdn_getStatus(&nxdn);
            field("se", "%u", nxdn.symbolError);
            field("inv", "%d", nxdn.inverted);
            field("good", "%lu", (unsigned long)nxdn.goodFrames);
            field("bad", "%lu", (unsigned long)nxdn.badFrames);
            if (nxdnStatus_hold() != 0)
                field("hold", "%lu", (unsigned long)nxdnStatus_hold());
            break;
#endif
#ifdef CONFIG_P25_RX
        case OPMODE_P25:
            p25_getStatus(&p25);
            field("se", "%u", p25.symbolError);
            field("inv", "%d", p25.inverted);
            field("good", "%lu", (unsigned long)p25.goodFrames);
            field("bad", "%lu", (unsigned long)p25.badFrames);
            if (p25Status_hold() != 0)
                field("hold", "%lu", (unsigned long)p25Status_hold());
            break;
#endif
#ifdef CONFIG_DPMR
        case OPMODE_DPMR:
            dpmr_getStatus(&dpmr);
            field("se", "%u", dpmr.symbolError);
            field("inv", "%d", dpmr.inverted);
            field("good", "%lu", (unsigned long)dpmr.goodFrames);
            field("bad", "%lu", (unsigned long)dpmr.badFrames);
            break;
#endif
        default:
            break;
    }
    lastInfo = now;
    frame(PCLINK_INFO, statusLen);
}

/**
 * Build the status; send it if it changed since the last one (its time
 * aside), or if the last one is old.
 *
 * @return whether a packet is ready.
 */
static bool statusPacket(long long now)
{
    statusText = (char *)packet + HEADER_SIZE;
    statusLen = 0;
    statusCap = STATUS_MAX;

    uint8_t mode = state.channel.mode;
    rtxStatus_t rtx = rtx_getCurrentStatus();
    static const char modes[] = "?FDMTNPSYR";
    char nameBuf[CPS_STR_SIZE + 1];
    memcpy(nameBuf, state.channel.name, CPS_STR_SIZE);
    nameBuf[CPS_STR_SIZE] = '\0';

    uint32_t freq = state.channel.rx_frequency;
    bool memory = true;
#ifdef CONFIG_TETRA
    if (mode == OPMODE_TETRA) {
        tetra_getStatus(&tetra);
        if (tetra.tunedHz != 0 && tetra.tunedHz != freq) {
            freq = tetra.tunedHz;
            memory = false;
            if (!tetraChannelName(freq, nameBuf, sizeof(nameBuf)))
                nameBuf[0] = '\0';
        }
    }
#endif
    /* Trunked, roamed to another site's control channel: its channel, as
     * the screen names it, with no channel number */
    uint32_t roamedHz = 0;
#if defined(CONFIG_NXDN_RX) && defined(CONFIG_NXDN_ROAM)
    if (mode == OPMODE_NXDN) {
        nxdn_getStatus(&nxdn);
        if (nxdn.control)
            roamedHz = nxdn.tunedHz;
    }
#endif
#if defined(CONFIG_P25_RX) && defined(CONFIG_P25_ROAM)
    if (mode == OPMODE_P25) {
        p25_getStatus(&p25);
        if (p25.control)
            roamedHz = p25.tunedHz;
    }
#endif
#if defined(CONFIG_NXDN_ROAM) || defined(CONFIG_P25_ROAM)
    if (roamedHz != 0 && roamedHz != freq) {
        freq = roamedHz;
        memory = false;
        roamedName(mode, freq, nameBuf, sizeof(nameBuf));
    }
#else
    (void)roamedHz;
#endif

    field("t", "%lu", (unsigned long)now);
    field("m", "%c", mode < sizeof(modes) - 1 ? modes[mode] : '?');
    field("f", "%lu", (unsigned long)freq);
    field("r", "%d", (int)rtx_getRssi());
    name("ch", nameBuf);
    if (memory)
        field("cn", "%u", (unsigned)state.channel_number);
    field("tx", "%d", rtx.opStatus == TX);
    /* PTT held where the radio may not transmit: NO TX on the screen */
    if (rtx.opStatus != TX && platform_getPttStatus()
        && (state.channel.rx_only || state.txDisable || state.txTimedOut
            || state.settings.txOff || state.txBusy
            || (mode == OPMODE_FM && state.channel.am)
#if defined(CONFIG_DPMR) && !defined(CONFIG_DPMR_TX)
            || mode == OPMODE_DPMR /* TX not built */
#endif
            ))
        field("ntx", "1");
    /* ... for the busy lockout: BUSY there */
    if (state.txBusy)
        field("bsy", "1");
#ifdef CONFIG_BCAST_FM
    /* Broadcast FM playing: its sound is not sent (pclink_pushSample()) */
    if (bcast_playing())
        field("bc", "1");
#endif
    field("ad", "%lu", (unsigned long)ringDropped);
    /* Memory mode or VFO, for the page's copy of the screen */
    field("vm", "%d", state.settings.memChannel != 0);
    /* FM: AM receive */
    if (state.channel.mode == OPMODE_FM && state.channel.am)
        field("am", "1");
#ifdef CONFIG_REPLAY
    /* Red's short action (enum p2Key), for the footer */
    field("rd", "%d", settings_redShort(&state.settings));
#endif
#ifdef CONFIG_CHLIST
    /* Memory mode in a zone: its name */
    if (state.bank_enabled && chlist_zoneName(state.bank) != NULL)
        name("zn", chlist_zoneName(state.bank));
    else if (chlist_zoneCount() > 0)
        name("zn", "-");
    if (ui_zonePlaceShown[0] != '\0')
        name("zp", ui_zonePlaceShown);
#endif
    field("key", "%d", ui_keyedShown ? 1 : 0);

    /* What the FM and M17 screens show on line 1 (_ui_drawFmInfo()) */
    if (mode == OPMODE_FM || mode == OPMODE_M17) {
        const channel_t *ch = &state.channel;
        field("bw", "%u", (fmWidth_filter(ch) == BW_12_5) ? 125u : 250u);
        field("pw", "%lu", (unsigned long)ch->power);
        field("ro", "%d", ch->rx_only);
        field("txf", "%lu", (unsigned long)ch->tx_frequency);
        field("st", "%lu", (unsigned long)freq_steps[state.step_index]);
        if (mode == OPMODE_FM) {
            char tone[12];
            field("tte", "%d", ch->fm.txToneEn);
            field("rte", "%d", ch->fm.rxToneEn);
            _ui_toneName(tone, sizeof(tone), ch->fm.txTone, ch->txDcs,
                         ch->txDcsInv);
            field("tt", "%s", tone);
            _ui_toneName(tone, sizeof(tone), ch->fm.rxTone, ch->rxDcs,
                         ch->rxDcsInv);
            field("rt", "%s", tone);
            field("tdcs", "%d", ch->txDcs);
#ifdef CONFIG_SCAN
            /* Dual-Watch stopped on its frequency (heard there): only
             * then may the radio answer on it (threads.c) */
            if (state.watchHz != 0 && state.watchTxOk)
                field("wf", "%lu", (unsigned long)state.watchHz);
            /* B the main side (Dual-Watch A/B), and tuned to it now */
            if (state.dwOnB)
                field("dwb", "%u", state.watchHz != 0 ? 2u : 1u);
#endif
        }
    }

    switch (mode) {
#ifdef CONFIG_TETRA
        case OPMODE_TETRA: {
            char buf[40];
            field("rx", "%d", tetra.call);
            field("sync", "%d", tetra.sync);
            field("sl", "%u", rssiToSlevel(rtx_getRssi()));
            /* As the screen: full at 10% phase error, empty at 45% */
            field("dec", "%u",
                  (tetra.sync && tetra.phaseErr < 45) ?
                      (tetra.phaseErr <= 10 ?
                           255 :
                           (45 - tetra.phaseErr) * 255 / 35) :
                      0);
            if (tetra.cell) {
                field("mcc", "%u", tetra.mcc);
                field("mnc", "%u", tetra.mnc);
                name("netn", tetraIds_mncName(tetra.mcc, tetra.mnc));
            }
#ifdef CONFIG_TETRA_AFC
            /* The frequency correction in use, and whether it is
             * measuring (the screen's detail line) */
            {
                bool working = false;
                long hz = (long)tetra_afcHz(&working);
                if (state.settings.tetraAfcOff)
                    field("afc", "off");
                else
                    field("afc", "%ld", hz);
                field("afw", "%d", working ? 1 : 0);
            }
#endif
            field("tfa", "%d", state.settings.tetraFreqAlways != 0);
            field("tch", "%d", state.settings.tetraCellHide);
            if (tetra.sysinfo) {
                field("la", "%u", tetra.la);
                name("lan", tetraIds_laName(tetra.la));
            }
            field("call", "%d", tetra.call);
            if (!tetra.call)
                break;
            field("g", "%d", tetra.callGroup);
            field("gk", "%d", tetra.callKindKnown);
            field("enc", "%d", tetra.callEncrypted);
            field("alarm", "%d", tetra.callAlarm);
            field("emg", "%d", tetra.callEmergency);
            field("voice", "%d", tetra.voice);
            if (tetra.voice && tetra.txStart != 0)
                field("va", "%lu", (unsigned long)(now - tetra.txStart));
            field("cid", "%u", tetra.callId);
            if (tetra.callDst) {
                field("dst", "%lu", (unsigned long)tetra.callDst);
                if (tetraIds_nameOf(tetra.callDst, buf, sizeof(buf)))
                    name("dstn", buf);
                field("prio", "%u", tetraIds_priority(tetra.callDst));
            }
            /* Between transmissions: who talked last */
            uint32_t src = tetra.talker ? tetra.talker : tetra.lastTalker;
            if (src) {
                field("src", "%lu", (unsigned long)src);
                if (tetraIds_nameOf(src, buf, sizeof(buf)))
                    name("srcn", buf);
            }
            break;
        }
#endif
#ifdef CONFIG_DMR_RX
        case OPMODE_DMR: {
            dmr_getStatus(&dmr);
            const struct dmrStatusCall *c = dmr_shownCall(&dmr, now);
            bool on = c != NULL && c->active;
            field("rx", "%d", on);
            field("lock", "%d", dmr.locked);
            field("sl", "%u", rssiToSlevel(rtx_getRssi()));
            field("dec", "%u", decLevel(dmr.locked, dmr.symbolError));
            if (dmr.ccKnown)
                field("cc", "%u", dmr.colourCode);
            field("call", "%d", on);
            field("bs", "%d", dmr.sync == DMR_SYNC_BS);
            field("t3", "%d", dmr.tier3);
            field("ts1", "%d", dmr.slot[1].active);
            field("ts2", "%d", dmr.slot[2].active);
            /* The call on the screen: still on, or just ended */
            if (c == NULL)
                break;
            field("shw", "1");
            field("ca", "%lu", (unsigned long)(now - c->start));
            field("slot", "%u", c->call.slot);
            field("ccc", "%u", c->call.colourCode);
            field("late", "%d", c->call.lateEntry);
            field("enc", "%d", c->call.encrypted);
            field("emg", "%d",
                  c->call.ids && (c->call.options & DMR_OPT_EMERGENCY));
            if (c->call.ids) {
                field("g", "%d", c->call.group);
                field("dst", "%lu", (unsigned long)c->call.dst);
                name("dstn", chlist_dmrName(c->call.dst));
                field("src", "%lu", (unsigned long)c->call.src);
                name("srcn", chlist_dmrName(c->call.src));
                /* Talker alias, sent by the talking radio */
                name("ta", dmr.alias[c->call.slot <= 2 ? c->call.slot : 0]);
            }
            break;
        }
#endif
#ifdef CONFIG_NXDN_RX
        case OPMODE_NXDN: {
            nxdn_getStatus(&nxdn);
            const struct nxdnStatusCall *c = nxdn_shownCall(&nxdn, now);
            bool on = c != NULL && c->active;
            /* NXDN96: the mode's name */
            if (state.nxdn96)
                field("n96", "1");
            field("ro", "%d", state.channel.rx_only);
            field("rx", "%d", on);
            field("lock", "%d", nxdn.locked);
            field("sl", "%u", rssiToSlevel(rtx_getRssi()));
            field("dec", "%u", decLevel(nxdn.locked, nxdn.symbolError));
            if (nxdn.ranKnown)
                field("ran", "%u", nxdn.ran);
            /* Trunked: on the control channel, or following a call */
            if (nxdn.control)
                field("cch", "1");
            /* Roaming: looking for the strongest control channel */
            if (nxdn.searching)
                field("srch", "1");
            if (nxdn.followHz != 0)
                field("fol", "%lu", (unsigned long)nxdn.followHz);
            if (nxdn.location != 0)
                field("loc", "%06lx", (unsigned long)nxdn.location);
            field("call", "%d", on);
            if (c == NULL)
                break;
            field("shw", "1");
            field("ca", "%lu", (unsigned long)(now - c->start));
            field("late", "%d", c->call.lateEntry);
            if (c->call.ranKnown)
                field("cran", "%u", c->call.ran);
            field("enc", "%d", c->call.cipher != 0);
            field("emg", "%d", c->call.emergency);
            if (c->call.ids) {
                field("g", "%d", c->call.group);
                field("dst", "%u", c->call.dst);
                name("dstn", chlist_nxdnName(c->call.dst));
                field("src", "%u", c->call.src);
                name("srcn", chlist_nxdnName(c->call.src));
            }
            break;
        }
#endif
#ifdef CONFIG_P25_RX
        case OPMODE_P25: {
            p25_getStatus(&p25);
            const struct p25StatusCall *c = p25_shownCall(&p25, now);
            bool on = c != NULL && c->active;
            field("rx", "%d", on);
            field("lock", "%d", p25.locked);
            field("sl", "%u", rssiToSlevel(rtx_getRssi()));
            field("dec", "%u", decLevel(p25.locked, p25.symbolError));
            if (p25.nacKnown)
                field("nac", "%03x", p25.nac);
            /* Trunked: on the control channel, or following a call */
            if (p25.control)
                field("cch", "1");
            /* Roaming: looking for the strongest control channel */
            if (p25.searching)
                field("srch", "1");
            if (p25.followHz != 0)
                field("fol", "%lu", (unsigned long)p25.followHz);
            /* ... on a Phase 2 channel: its slot, 1 or 2 */
            if (p25.followHz != 0 && p25.followTdma)
                field("fts", "%u", p25.followSlot + 1u);
            if (p25.siteKnown)
                field("site", "%03x-%u-%u", p25.sysid, p25.rfss, p25.site);
            if (p25.tdmaSite)
                field("ph2", "1");
            if (p25.netKnown)
                field("wacn", "%05lx", (unsigned long)p25.wacn);
            /* Phase 2 call granted, not followed */
            const struct p25TdmaCall *t = p25_shownTdma(&p25, now);
            if (t != NULL) {
                field("p2g", "%d", t->grant.group);
                field("p2dst", "%lu", (unsigned long)t->grant.dst);
                field("p2src", "%lu", (unsigned long)t->grant.src);
                field("p2f", "%lu", (unsigned long)t->hz);
                field("p2s", "%u", t->slot + 1);
                const char *p2Name = NULL;
                if (t->grant.group)
                    chlist_p25Talkgroup(t->grant.dst, &p2Name, NULL, NULL,
                                        NULL);
                name("p2n", p2Name);
            }
            field("call", "%d", on);
            if (c == NULL)
                break;
            field("shw", "1");
            field("ca", "%lu", (unsigned long)(now - c->start));
            field("late", "%d", c->call.lateEntry);
            field("cnac", "%03x", c->call.nac);
            field("enc", "%d", c->call.encKnown && c->call.encrypted);
            if (c->call.encKnown && c->call.encrypted)
                field("alg", "%02x", c->call.algId);
            field("emg", "%d", c->call.emergency);
            if (c->call.ids || c->call.dstKnown) {
                field("g", "%d", c->call.group);
                field("dst", "%lu", (unsigned long)c->call.dst);
                const char *tgName = NULL;
                if (c->call.group)
                    chlist_p25Talkgroup(c->call.dst, &tgName, NULL, NULL, NULL);
                name("dstn", tgName);
            }
            if (c->call.ids)
                field("src", "%lu", (unsigned long)c->call.src);
            break;
        }
#endif
#if defined(CONFIG_DSTAR) || defined(CONFIG_YSF)
        case OPMODE_DSTAR:
        case OPMODE_YSF: {
            static struct dvStatus dv;
            dv_getStatus(&dv);
            const struct dvCall *c = dv_shownCall(&dv, now);
            bool on = c != NULL && c->active;
            field("rx", "%d", on);
            field("lock", "%d", dv.locked);
            field("sl", "%u", rssiToSlevel(rtx_getRssi()));
            field("dec", "%u", dv.locked ? 255u : 0u);
            field("call", "%d", on);
#ifdef CONFIG_DV_TX
            if (mode == OPMODE_DSTAR && rtx.opStatus == TX) {
                /* Transmitting: the repeater and who it is for */
                char rpt[9], ur[9];
                state_dstarRoute(rpt, ur);
                name("trpt", rpt);
                name("tur", ur);
            }
#endif
            if (c == NULL)
                break;
            field("shw", "1");
            field("ca", "%lu", (unsigned long)(now - c->start));
            field("late", "%d", c->late);
            /* Callsigns, as names: the page shows them as it shows a
             * talker alias */
            name("dstn", c->dst);
            name("ta", c->src);
            name("via", c->rpt1);
            name("msg", c->text);
            if (mode == OPMODE_YSF)
                field("dg", "%u", c->dgid);
            break;
        }
#endif
#ifdef CONFIG_DPMR
        case OPMODE_DPMR: {
            dpmr_getStatus(&dpmr);
            const struct dpmrStatusCall *c = dpmr_shownCall(&dpmr, now);
            bool on = c != NULL && c->active;
            char id[DPMR_ID_TEXT], text[DPMR_ID_TEXT + 4];
#ifdef CONFIG_DPMR_TX
            field("ro", "%d", state.channel.rx_only);
            if (state.channel.tx_frequency != freq)
                field("txf", "%lu", (unsigned long)state.channel.tx_frequency);
#endif
            field("rx", "%d", on);
            field("lock", "%d", dpmr.locked);
            field("sl", "%u", rssiToSlevel(rtx_getRssi()));
            field("dec", "%u", decLevel(dpmr.locked, dpmr.symbolError));
            field("call", "%d", on);
            if (c == NULL)
                break;
            field("shw", "1");
            field("ca", "%lu", (unsigned long)(now - c->start));
            field("late", "%d", c->call.late);
            if (c->call.codeKnown)
                field("pcc", "%u", c->call.code);
            field("emg", "%d", c->call.emergency);
            field("enc", "%d", c->call.scrambled && dpmr_silentText(c) != NULL);
            name("msg", dpmr_silentText(c));
            /* The IDs as the screen shows them, with wild cards: names on
             * the page */
            if (c->call.calledKnown) {
                bool group = dpmr_idIsGroup(c->call.called);
                field("g", "%d", group);
                dpmr_idText(c->call.called, id);
                snprintf(text, sizeof(text), "%s %s", group ? "TG" : "To", id);
                name("dstn", text);
            }
            if (c->call.ownKnown) {
                dpmr_idText(c->call.own, id);
                snprintf(text, sizeof(text), "ID %s", id);
                name("ta", text);
            }
            break;
        }
#endif
        case OPMODE_M17: {
            bool on = rtx_rxSquelchOpen();
            field("rx", "%d", on);
            {
                char dst[11];
                memcpy(dst, rtx.destination_address, 10);
                dst[10] = '\0';
                name("m17d", dst);
            }
            if (on && rtx.lsfOk) {
                char text[sizeof(rtx.M17_meta_text) + 1];
                memcpy(text, rtx.M17_meta_text, sizeof(rtx.M17_meta_text));
                text[sizeof(rtx.M17_meta_text)] = '\0';
                name("mt", text);
                memcpy(text, rtx.M17_link, 10);
                text[10] = '\0';
                name("lk", text);
                memcpy(text, rtx.M17_refl, 10);
                text[10] = '\0';
                name("rf", text);
            }
            if (on && rtx.lsfOk) {
                char call[11];
                memcpy(call, rtx.M17_src, 10);
                call[10] = '\0';
                name("src", call);
                memcpy(call, rtx.M17_dst, 10);
                call[10] = '\0';
                name("dst", call);
            }
            break;
        }
        default:
            field("rx", "%d", rtx_rxSquelchOpen());
            break;
    }

    /* The time is the first field: compare what follows it */
    const char *rest = memchr(statusText, '\t', statusLen);
    size_t restLen = rest ? statusLen - (size_t)(rest - statusText) : 0;
    if (rest != NULL && restLen == lastTextLen
        && memcmp(rest, lastText, restLen) == 0
        && now - lastStatus < STATUS_REFRESH_MS)
        return false;
    if (rest != NULL) {
        memcpy(lastText, rest, restLen);
        lastTextLen = restLen;
    }
    lastStatus = now;
    frame(PCLINK_STATUS, statusLen);
    return true;
}

#ifdef C62_PCLINK_CMD
void pclink_settingsRequest(void)
{
    settingsWanted = true;
}

/**
 * The settings packet when asked for, or when the settings changed (in the
 * menus or from the computer).
 *
 * @return true if one is ready to send.
 */
static bool settingsPacket(long long now)
{
    if (!settingsWanted && now - lastSettings < SETTINGS_PERIOD_MS)
        return false;
    lastSettings = now;
    char *text = (char *)packet + HEADER_SIZE;
    size_t n = pclink_settingsText(text, SETTINGS_MAX);
    if (!settingsWanted && n == settingsSentLen
        && !memcmp(text, settingsSent, n))
        return false;
    settingsWanted = false;
    memcpy(settingsSent, text, n);
    settingsSentLen = n;
    frame(PCLINK_SETTINGS, n);
    return true;
}
#endif

/*
 * The screen, row by row: a row goes when its hash differs from the one
 * sent (rows drawn half way are sent again once finished, by the same
 * test). Runs of one colour, the colours in a palette of the packet's own.
 */
#define SCREEN_W CONFIG_SCREEN_WIDTH
#define SCREEN_H CONFIG_SCREEN_HEIGHT
/* Bytes of rows a packet: about 45 ms of the line, so the speech's packets
 * are never held up long */
#define SCREEN_BUDGET 400
#define SCREEN_PAYLOAD_MAX (PACKET_MAX - HEADER_SIZE - 2)
#define SCREEN_CHECK_MS 100
#define SCREEN_FULL_MS 15000
static uint32_t rowHash[SCREEN_H];
static bool rowSent[SCREEN_H];
static volatile bool screenAll = true;
static bool screenMore; /* The last packet left changed rows */
static long long lastScreenCheck;
static long long lastScreenFull;
/* Rows as wide runs (row, then length - 1 and colour index pairs) */
static uint8_t screenRuns[SCREEN_PAYLOAD_MAX]
    __attribute__((section(".psram_section")));

static volatile bool drawAll = true; /* Send the drawing list again */

void pclink_screenRefresh(void)
{
    screenAll = true;
    drawAll = true;
}

static uint32_t screenRowHash(const uint16_t *px)
{
    uint32_t h = 2166136261u;
    for (int x = 0; x < SCREEN_W; x++) {
        h = (h ^ (px[x] & 0xff)) * 16777619u;
        h = (h ^ (px[x] >> 8)) * 16777619u;
    }
    return h;
}

static bool pixelPacket(long long now)
{
    const uint16_t *fb = gfx_framebufferRgb565();
    if (fb == NULL)
        return false;
    if (screenAll || now - lastScreenFull >= SCREEN_FULL_MS) {
        screenAll = false;
        lastScreenFull = now;
        memset(rowSent, 0, sizeof(rowSent));
        screenMore = true;
    }
    if (!screenMore && now - lastScreenCheck < SCREEN_CHECK_MS)
        return false;
    lastScreenCheck = now;
    /* Only a frame on the display, not one being drawn (rows cleared, not
     * drawn yet, flickered on the page) */
    uint32_t seq = gfx_frameSeq();
    if (seq & 1) {
        screenMore = true;
        return false;
    }
    screenMore = false;

    static uint16_t pal[255];    /* Static: the log sender's stack is small */
    unsigned npal = 0;
    size_t used = 0;             /* In screenRuns */
    size_t narrow = 0, wide = 0; /* Bytes of the rows, each way */
    unsigned rows = 0;

    for (int r = 0; r < SCREEN_H; r++) {
        const uint16_t *px = fb + r * SCREEN_W;
        uint32_t h = screenRowHash(px);
        if (rowSent[r] && rowHash[r] == h)
            continue;

        unsigned npalBefore = npal;
        size_t at = used, nb = 1, wb = 1;
        bool fits = (at + 1 < sizeof(screenRuns));
        if (fits)
            screenRuns[at++] = (uint8_t)r;
        for (int x = 0; fits && x < SCREEN_W;) {
            uint16_t c = px[x];
            int len = 1;
            while (x + len < SCREEN_W && px[x + len] == c && len < 256)
                len++;
            unsigned idx = 0;
            while (idx < npal && pal[idx] != c)
                idx++;
            if (idx == npal) {
                if (npal == 255) {
                    fits = false;
                    break;
                }
                pal[npal++] = c;
            }
            if (at + 2 > sizeof(screenRuns)) {
                fits = false;
                break;
            }
            screenRuns[at++] = (uint8_t)(len - 1);
            screenRuns[at++] = (uint8_t)idx;
            nb += (size_t)(len + 15) / 16;
            wb += 2;
            x += len;
        }
        size_t rowsBytes = (npal <= 16) ? narrow + nb : wide + wb;
        size_t total = 4 + 2 * npal + rowsBytes;
        size_t budget = (rows == 0) ? SCREEN_PAYLOAD_MAX : SCREEN_BUDGET;
        if (!fits || total > budget) {
            npal = npalBefore;
            screenMore = true;
            break;
        }
        used = at;
        narrow += nb;
        wide += wb;
        rowHash[r] = h;
        rowSent[r] = true;
        rows++;
    }
    if (rows == 0)
        return false;
    /* Drawing began while the rows were read: not sent, read again */
    if (gfx_frameSeq() != seq) {
        for (size_t i = 0; i < used;) {
            rowSent[screenRuns[i++]] = false;
            for (int x = 0; x < SCREEN_W; i += 2)
                x += screenRuns[i] + 1;
        }
        screenMore = true;
        return false;
    }

    bool isWide = (npal > 16);
    uint8_t *p = packet + HEADER_SIZE;
    size_t n = 0;
    p[n++] = isWide ? 1 : 0;
    p[n++] = (uint8_t)SCREEN_W;
    p[n++] = (uint8_t)SCREEN_H;
    p[n++] = (uint8_t)npal;
    for (unsigned i = 0; i < npal; i++) {
        put16(p + n, pal[i]);
        n += 2;
    }
    for (size_t i = 0; i < used;) {
        p[n++] = screenRuns[i++]; /* The row */
        for (int x = 0; x < SCREEN_W;) {
            int len = screenRuns[i++] + 1;
            uint8_t idx = screenRuns[i++];
            x += len;
            if (isWide) {
                p[n++] = (uint8_t)(len - 1);
                p[n++] = idx;
                continue;
            }
            while (len > 0) {
                int chunk = (len > 16) ? 16 : len;
                p[n++] = (uint8_t)((idx << 4) | (chunk - 1));
                len -= chunk;
            }
        }
    }
    frame(PCLINK_SCREEN, n);
    return true;
}

/*
 * The screen as its drawing calls (gfx_displayList()): sharper and smaller
 * than its pixels, drawn on the computer at any size. A frame's list goes
 * in parts; again when it changes, every SCREEN_FULL_MS and on "@v". A
 * frame the list can't tell (too much drawn pixel by pixel) goes as pixels.
 */
#define DRAW_CHUNK 400
static uint8_t drawStage[GFX_DL_MAX] __attribute__((section(".psram_section")));
static size_t drawLen;
static size_t drawSent;
static uint16_t drawFrame;
static uint8_t drawParts, drawPart;
static bool drawSending;
static uint32_t drawHash;
static bool drawHashValid;
static bool drawWasPixels;
static long long lastDrawCheck;
static long long lastDrawFull;

static void drawNextPart(void)
{
    uint8_t *p = packet + HEADER_SIZE;
    size_t n = drawLen - drawSent;
    if (n > DRAW_CHUNK)
        n = DRAW_CHUNK;
    put16(p, drawFrame);
    p[2] = drawPart;
    p[3] = drawParts;
    memcpy(p + 4, drawStage + drawSent, n);
    drawSent += n;
    drawPart++;
    if (drawPart >= drawParts)
        drawSending = false;
    frame(PCLINK_DRAW, 4 + n);
}

static bool screenPacket(long long now)
{
    if (drawSending) {
        drawNextPart();
        return true;
    }
    bool forced = drawAll || now - lastDrawFull >= SCREEN_FULL_MS;
    if (!forced && now - lastDrawCheck < SCREEN_CHECK_MS) {
        /* Pixels still to send of a frame the list couldn't tell */
        return drawWasPixels ? pixelPacket(now) : false;
    }
    lastDrawCheck = now;

    uint32_t seq;
    int n = gfx_displayList(drawStage, sizeof(drawStage), &seq);
    if (n == GFX_DL_BUSY)
        return false;
    if (n == GFX_DL_NONE) {
        if (!drawWasPixels)
            screenAll = true; /* Every row: the page drew the list */
        drawWasPixels = true;
        drawHashValid = false;
        drawAll = false;
        return pixelPacket(now);
    }
    drawWasPixels = false;

    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++)
        h = (h ^ drawStage[i]) * 16777619u;
    if (!forced && drawHashValid && h == drawHash)
        return false;
    drawHash = h;
    drawHashValid = true;
    drawAll = false;
    if (forced)
        lastDrawFull = now;

    drawLen = (size_t)n;
    drawSent = 0;
    drawFrame++;
    drawPart = 0;
    drawParts = (uint8_t)((drawLen + DRAW_CHUNK - 1) / DRAW_CHUNK);
    if (drawParts == 0)
        drawParts = 1;
    drawSending = true;
    drawNextPart();
    return true;
}

size_t pclink_next(uint8_t *buf, size_t len)
{
    if (wireSent == wireLen) {
        long long now = getTick();
        uint32_t head = __atomic_load_n(&ringHead, __ATOMIC_ACQUIRE);
        uint32_t avail = head - ringTail;
        if (head != lastHead) {
            lastHead = head;
            headMoved = now;
        }
        if (avail >= PCLINK_AUDIO_SAMPLES)
            audioPacket(PCLINK_AUDIO_SAMPLES, now);
        else if (avail > 0 && now - headMoved >= FLUSH_MS)
            audioPacket(avail, now);
        else {
            /* The log sender starts early in the boot: the state and the
             * rtx are not there before the radio runs */
            bool running = state.devStatus == RUNNING;
            bool ready = false;
            if (running && now - lastCheck >= STATUS_PERIOD_MS) {
                lastCheck = now;
                ready = statusPacket(now);
            }
            if (!ready && running && now - lastInfo >= INFO_PERIOD_MS) {
                infoPacket(now);
                ready = true;
            }
#ifdef C62_PCLINK_CMD
            if (!ready && running)
                ready = settingsPacket(now);
#endif
            if (!ready && running)
                ready = screenPacket(now);
            if (!ready)
                return 0;
        }
    }
    size_t n = wireLen - wireSent;
    if (n > len)
        n = len;
    memcpy(buf, wire + wireSent, n);
    wireSent += n;
    return n;
}
