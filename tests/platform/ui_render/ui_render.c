/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * UI render tool: draws the main screen with the firmware's own code
 * (openrtx/src/ui/default/ui_main.c, core/graphics.c, its fonts and the
 * layout from ui.c) for a set of receiver states, and writes each frame as
 * a PNG. Radio state and TETRA status are stubbed with example values.
 * Previews UI changes without a radio.
 *
 * The display settings come from hwconfig.h next to this file (the C62's).
 * With CPS_BUILTIN_LIST set, as for platform/drivers/CPS/cps_io_builtin.c,
 * it also draws memory mode for every channel of that list, and with
 * TETRA_ID_LIST the names of known identities and the locked screen with
 * each of its talkgroup filters.
 *
 * Build and run with scripts/c62/ui_render.sh.
 *
 * Usage: ui_render [-n MCC-MNC] [-t GSSI-ISSI] [-s scale] output_dir
 *
 *     -n  network code shown for the example cell (default 235-78)
 *     -t  called group and talker of the example calls (default 9001-320026)
 *     -s  pixel scale of the PNG files (default 4)
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>
#include "hwconfig.h"
#include "ui/ui_default.h"
#include "core/heard.h"
#include "rtx/rtx.h"
#include "core/graphics.h"
#include "interfaces/display.h"
#include "interfaces/cps_io.h"
#include "protocols/TETRA/TetraActivity.h"
#include "protocols/TETRA/TetraCalls.h"
#include "protocols/TETRA/TetraHunt.h"
#include "protocols/TETRA/TetraIds.h"
#include "protocols/TETRA/TetraStatus.h"
#include "protocols/DMR/DmrStatus.h"
#include "protocols/NXDN/NxdnStatus.h"
#include "protocols/DPMR/DpmrStatus.h"
#include "protocols/P25/P25Status.h"
#include "protocols/DV/DvStatus.h"
#include "core/settings.h"
#include "core/fast_copy.h"
#include "core/fast_copy_cc.h"
#include "core/spectrum.h"
#include "core/bcast.h"
#include "core/dtmf.h"
#include "core/replay.h"
#include "protocols/TETRA/TetraCallRec.h"
#include "core/voicePrompts.h"
#include "core/voicePromptUtils.h"
#include "interfaces/platform.h"
#include "core/audio_path.h"
#include "core/audio_stream.h"

/* Defined in ui.c, which is not built here */
const color_t color_black = { 0, 0, 0, 255 };
const color_t color_grey = { 60, 60, 60, 255 };
const color_t color_white = { 255, 255, 255, 255 };
const color_t yellow_fab413 = { 250, 180, 19, 255 };
layout_t layout;
state_t last_state;

/* _ui_calculateLayout(), copied from ui.c by scripts/c62/ui_render.sh */
#include "ui_layout.inc"

/* Of state.c, not built here: no channel of a list, one repeater */
int state_listChannel(uint8_t mode)
{
    (void)mode;
    return -1;
}

uint8_t scanSkip_count(void)
{
    return 3;
}

void state_dstarRoute(char rpt[9], char ur[9])
{
    strcpy(rpt, last_state.settings.dstarRpt[0] ? "VE3TWR B" : "");
    strcpy(ur, "CQCQCQ  ");
}

/* The start screen the radio draws: the sprite file wins over the badge, as
 * in ui_drawSplashScreen() of ui.c */
#if __has_include("splash_image.h")
#include "splash_image.h"
#define LOCAL_SPLASH
#endif

/* The menu entries, copied from ui.c by scripts/c62/ui_render.sh */
#include "ui_items.inc"

void _ui_drawMainVFO(ui_state_t *ui_state);
void _ui_drawMainMEM(ui_state_t *ui_state);
void _ui_drawMainVFOInput(ui_state_t *ui_state);
void _ui_drawTetraRecent(ui_state_t *ui_state);
void _ui_drawTetraRecentDetail(ui_state_t *ui_state);
void _ui_drawTetraFieldTest(ui_state_t *ui_state);
void _ui_drawTetraFinder(ui_state_t *ui_state);
void _ui_drawTetraHunt(ui_state_t *ui_state);
void _ui_drawTetraHistory(ui_state_t *ui_state);
void _ui_drawFastCopy(ui_state_t *ui_state);
void _ui_drawRangeSetup(ui_state_t *ui_state);
void _ui_drawScanFound(ui_state_t *ui_state);
void _ui_drawToneScan(ui_state_t *ui_state);
void _ui_drawSpectrum(ui_state_t *ui_state);
void _ui_drawBcast(ui_state_t *ui_state);
void _ui_drawReplay(void);
void _ui_drawTetraMessages(ui_state_t *ui_state);
void _ui_drawTetraActivity(ui_state_t *ui_state);
void _ui_drawTetraActivityDetail(ui_state_t *ui_state);
void _ui_drawTetraMessage(ui_state_t *ui_state);
void _ui_drawSettingsMemory(ui_state_t *ui_state);
void _ui_drawChlist(ui_state_t *ui_state);
void _ui_drawDmrRecent(ui_state_t *ui_state);

/* Menus, ui_menu.c */
void _ui_drawMenuTop(ui_state_t *ui_state);
void _ui_drawMenuChannel(ui_state_t *ui_state);
void _ui_drawCallHistory(ui_state_t *ui_state);
void _ui_drawCallHistoryDetail(ui_state_t *ui_state);
void _ui_drawCallsMenu(ui_state_t *ui_state);
void _ui_drawMenuSettings(ui_state_t *ui_state);
void _ui_drawSettingsDisplay(ui_state_t *ui_state);
void _ui_drawSettingsRadio(ui_state_t *ui_state);
void _ui_drawSettingsP25(ui_state_t *ui_state);
void _ui_drawSettingsM17(ui_state_t *ui_state);
void _ui_drawSettingsFM(ui_state_t *ui_state);
void _ui_drawSettingsAccessibility(ui_state_t *ui_state);
void _ui_drawSettingsTetra(ui_state_t *ui_state);
void _ui_drawSettingsDmr(ui_state_t *ui_state);
void _ui_drawSettingsNxdn(ui_state_t *ui_state);
void _ui_drawSettingsDpmr(ui_state_t *ui_state);
void _ui_drawSettingsReset2Defaults(ui_state_t *ui_state);
void _ui_drawMenuInfo(ui_state_t *ui_state);
void _ui_drawMenuProgram(ui_state_t *ui_state);
void _ui_drawMenuTools(ui_state_t *ui_state);
#ifdef CONFIG_MIC_TEST
void _ui_drawMicTest(ui_state_t *ui_state);
#endif
void _ui_drawMenuAbout(ui_state_t *ui_state);
bool _ui_drawMacroMenu(ui_state_t *ui_state);

static struct tetraStatus tetra;
static const long long now = 100000;
static const char *outDir;
static char outPath[512];
static int scale = 4;

/* ---- Stubs for the radio ---- */

/* Defined elsewhere in the firmware, not built here */
state_t state;
bool macro_latched;
const uint32_t freq_steps[] = { 1000,  5000,  6250,  7500,  10000, 12500,
                                15000, 20000, 25000, 50000, 100000, 3125, 8333 };
const size_t n_freq_steps = sizeof(freq_steps) / sizeof(freq_steps[0]);

void freq_stepKhz(char *buf, size_t len, uint32_t st)
{
    if (st == 8333)
        snprintf(buf, len, "8.33");
    else if (st % 1000 == 0)
        snprintf(buf, len, "%lu", (unsigned long)(st / 1000));
    else if (st % 10 == 0)
        snprintf(buf, len, "%lu.%02lu", (unsigned long)(st / 1000),
                 (unsigned long)(st % 1000 / 10));
    else
        snprintf(buf, len, "%lu.%03lu", (unsigned long)(st / 1000),
                 (unsigned long)(st % 1000));
}

unsigned int getHeapSize()
{
    return 0;
}

unsigned int getCurrentFreeHeap()
{
    return 0;
}

const hwInfo_t *platform_getHwInfo()
{
    static const hwInfo_t info = { .name = "c62",
                                   .uhf_band = 1,
                                   .vhf_band = 1,
                                   .uhf_maxFreq = 480,
                                   .uhf_minFreq = 400,
                                   .vhf_maxFreq = 174,
                                   .vhf_minFreq = 137 };
    return &info;
}

/* No voice prompts */
void vp_flush()
{
}

void vp_play()
{
}

void vp_queuePrompt(const uint16_t prompt)
{
    (void)prompt;
}

void vp_queueStringTableEntry(const char *const *stringTableStringPtr)
{
    (void)stringTableStringPtr;
}

void vp_announceText(const char *text, const enum vpQueueFlags flags)
{
    (void)text;
    (void)flags;
}

void tetra_getStatus(struct tetraStatus *out)
{
    *out = tetra;
}

/* The finder's History shown on the next scenes */
static struct tetraHuntHistory huntHistory;

unsigned tetraStatus_history(struct tetraHuntSeen *out)
{
    memcpy(out, huntHistory.e, huntHistory.n * sizeof(huntHistory.e[0]));
    return huntHistory.n;
}

int32_t tetra_afcHz(bool *working)
{
    if (working != NULL)
        *working = true;
    return 120;
}

long long getTick()
{
    return now;
}

/* For roger_beep.c, which plays nothing here */
void delayMs(unsigned int mseconds)
{
    (void)mseconds;
}

void delayUs(unsigned int useconds)
{
    (void)useconds;
}

static bool pttStatus;
static struct fastCopyResult fastCopy;
/* A digital copy reading on the frequency it found (ui.c) */
static bool fastCopyReadOn;
static uint32_t fastCopyReadHz;
static uint8_t fastCopyReadMode;

/* The channels next to the one found, tried in turn (ui.c) */
static uint8_t fastCopyTryN, fastCopyTryOf;

bool _ui_fastCopyTrying(uint8_t *n, uint8_t *of)
{
    *n = fastCopyTryN;
    *of = fastCopyTryOf;
    return fastCopyTryOf > 1;
}

bool _ui_fastCopyReading(uint32_t *hz, uint8_t *mode)
{
    *hz = fastCopyReadHz;
    *mode = fastCopyReadMode;
    return fastCopyReadOn;
}

/* Saved channels: slot M1 holds a repeater, M2 a DMR channel */
bool memch_read(uint16_t slot, channel_t *ch)
{
    if (slot > 1)
        return false;
    memset(ch, 0, sizeof(*ch));
    ch->power = 5000;
    if (slot == 0) {
        ch->mode = OPMODE_FM;
        ch->rx_frequency = 443150000;
        ch->tx_frequency = 448150000;
        ch->fm.txToneEn = 1;
        ch->fm.txTone = 12;
        strcpy(ch->name, "Repeater");
    } else {
        ch->mode = OPMODE_DMR;
        ch->rx_frequency = 462700000;
        ch->tx_frequency = 462700000;
        strcpy(ch->name, "Site DMR");
    }
    return true;
}

bool memch_used(uint16_t slot)
{
    return slot <= 1;
}

uint16_t memch_count(void)
{
    return 2;
}

void fastCopy_get(struct fastCopyResult *out)
{
    *out = fastCopy;
}

/* The DMR colour code votes of a fast copy reading (core/fast_copy_cc.h) */
static struct fcCcResult fastCopyCc;

bool fastCopy_dmrCc(uint32_t hz, struct fcCcResult *out)
{
    (void)hz;
    *out = fastCopyCc;
    return true;
}

/* TETRA messages: a few, as on the network */
static uint8_t msgCount;

uint8_t tetraStatus_messageCount(void)
{
    return msgCount;
}

bool tetraStatus_message(uint8_t n, struct tetraMessage *out)
{
    static const struct tetraMessage msgs[3] = {
        { 6053, 101011, 0, 2,
          "Delay northbound at St Clair, trains holding "
          "at Eglinton, about 10 min. Shuttle buses "
          "requested" },
        { 40106, 100010, 0, 0, "Status 32769" },
        { 5217, 100004, 0, 0, "Yard move complete, track 4 clear" },
    };
    static const long long ago[3] = { 120000, 840000, 3900000 };
    if (n >= msgCount || n >= 3)
        return false;
    *out = msgs[n];
    out->time = now - ago[n];
    return true;
}

/* TETRA activity: a day on the TTC network, from the real log code, on a
 * clock of its own that has run for a day (the harness clock is at 100 s) */
#define ACT_NOW (100 * 3600000LL)
static struct tetraActivity activity;
static bool activityFilled;

static void activityCall(uint16_t id, uint32_t dst, long long start,
                         uint32_t ms)
{
    tetraActivity_note(&activity, TETRA_ACTIVITY_TALK, id, dst, true, start);
    for (uint32_t t = 10000; t < ms; t += 10000)
        tetraActivity_note(&activity, TETRA_ACTIVITY_SEEN, id, 0, false,
                           start + t);
    tetraActivity_note(&activity, TETRA_ACTIVITY_RELEASE, id, 0, false,
                       start + ms);
}

static void activityFill(void)
{
    const long long hour = 3600000LL;
    uint16_t id = 1;

    if (activityFilled)
        return;
    activityFilled = true;
    tetraActivity_init(&activity, ACT_NOW - 20 * hour);
    /* Line 1 busy all day, more at the rush hours */
    for (int h = 19; h >= 0; h--) {
        int calls = (h == 1 || h == 2 || h == 10 || h == 11) ? 9 : 3;
        for (int c = 0; c < calls; c++)
            activityCall(id++, 101011, ACT_NOW - h * hour - (c + 1) * 300000,
                         8000 + c * 2500);
    }
    for (int h = 6; h >= 0; h -= 2)
        activityCall(id++, 101162, ACT_NOW - h * hour - 900000, 25000);
    activityCall(id++, 101167, ACT_NOW - 3 * hour, 12000);
    activityCall(id++, 100010, ACT_NOW - 50 * 60000, 4000);
    /* Line 2 talking ACT_NOW */
    tetraActivity_note(&activity, TETRA_ACTIVITY_TALK, id, 101012, true,
                       ACT_NOW - 6000);
}

uint8_t tetraStatus_activityCount(void)
{
    activityFill();
    return activity.count;
}

bool tetraStatus_activity(uint8_t n, struct tetraActivityEntry *out)
{
    activityFill();
    if (!tetraActivity_get(&activity, n, ACT_NOW, out))
        return false;
    out->first += now - ACT_NOW;
    out->last += now - ACT_NOW;
    return true;
}

/* Self test: what a radio with no channel list and a dead FM chip shows */
size_t selftest_run(struct selftestItem *items, size_t max)
{
    static const struct selftestItem fake[] = {
        { "Radio chip", "answers", SELFTEST_PASS },
        { "FM chip", "ID ffff", SELFTEST_FAIL },
        { "PSRAM", "1 KB ok", SELFTEST_PASS },
        { "DSP", "started", SELFTEST_PASS },
        { "Audio", "running", SELFTEST_PASS },
        { "Battery", "7.82 V", SELFTEST_PASS },
        { "Ch list", "none", SELFTEST_INFO },
        { "Memories", "3 saved", SELFTEST_PASS },
        { "Saved calls", "12 saved", SELFTEST_PASS },
    };
    size_t n = sizeof(fake) / sizeof(fake[0]);
    if (n > max)
        n = max;
    memcpy(items, fake, n * sizeof(fake[0]));
    return n;
}

bool selftest_reg(uint16_t n, uint8_t *addr, uint16_t *value)
{
    if (n >= 0x80)
        return false;
    *addr = (uint8_t)n;
    if (value != NULL)
        *value = (uint16_t)(n * 0x0101u ^ 0x3b20u);
    return true;
}

void audio_setMicMonitor(bool on)
{
    (void)on;
}

/* The talk permit's own player (roger_beep.c): no audio here, the path
 * never opens */
pathId audioPath_request(enum AudioSource source, enum AudioSink sink,
                         enum AudioPriority prio)
{
    (void)source;
    (void)sink;
    (void)prio;
    return -1;
}

enum PathStatus audioPath_getStatus(const pathId id)
{
    (void)id;
    return PATH_CLOSED;
}

void audioPath_release(const pathId id)
{
    (void)id;
}

streamId audioStream_start(const pathId path, stream_sample_t *const buf,
                           const size_t length, const uint32_t sampleRate,
                           const uint8_t mode)
{
    (void)path;
    (void)buf;
    (void)length;
    (void)sampleRate;
    (void)mode;
    return -1;
}

void audioStream_stop(const streamId id)
{
    (void)id;
}

stream_sample_t *outputStream_getIdleBuffer(const streamId id)
{
    (void)id;
    return NULL;
}

bool outputStream_sync(const streamId id, const bool bufChanged)
{
    (void)id;
    (void)bufChanged;
    return false;
}

/* Saved TETRA calls: three, the middle one playing */
static uint16_t savedCount;
static bool savedPlaying;

uint16_t callStore_count(void)
{
    return savedCount;
}

bool callStore_info(uint16_t n, struct callStoreInfo *out)
{
    static const struct callStoreInfo calls[] = {
        { 54,
          101011,
          { 6053, 6120 },
          1500,
          30,
          2026,
          322,
          59460,
          CALLSTORE_GROUP | CALLSTORE_LOCAL_TIME },
        { 53,
          100004,
          { 5217 },
          620,
          30,
          2026,
          322,
          59345,
          CALLSTORE_GROUP | CALLSTORE_LOCAL_TIME },
        { 52, 101011, { 6053 }, 2410, 28, 0, 0, 0, CALLSTORE_GROUP },
        /* The other modes', for the call history: DMR, FM, M17 */
        { 51,
          3020,
          { 3021234 },
          150,
          0,
          2026,
          322,
          59000,
          CALLSTORE_GROUP | CALLSTORE_LOCAL_TIME
              | (OPMODE_DMR << CALLSTORE_MODE_SHIFT),
          462700000,
          "Home Channel" },
        { 50,
          462562500,
          { 0 },
          275,
          0,
          2026,
          322,
          58800,
          CALLSTORE_LOCAL_TIME | (OPMODE_FM << CALLSTORE_MODE_SHIFT) },
        { 49,
          0,
          { 2727984062u, 0 },
          90,
          0,
          0,
          0,
          0,
          OPMODE_M17 << CALLSTORE_MODE_SHIFT },
        { 48,
          146520000,
          { 0 },
          100,
          0,
          0,
          0,
          0,
          OPMODE_FM << CALLSTORE_MODE_SHIFT },
    };
    if (n >= savedCount || n >= sizeof(calls) / sizeof(calls[0]))
        return false;
    *out = calls[n];
    return true;
}

/* Saved calls: none recorded since power on; the network says Nov 19, 16:36 */
bool tetraCallRec_heardAt(uint32_t seq, long long *tick)
{
    (void)seq;
    (void)tick;
    return false;
}

bool tetraStatus_timeNow(uint16_t *year, uint16_t *day, uint32_t *sec,
                         bool *local)
{
    *year = 2026;
    *day = 322;
    *sec = 59760;
    *local = true;
    return true;
}

bool tetraCallRec_playing(uint32_t *seq, uint16_t *played, uint16_t *length)
{
    *seq = 53;
    *played = 7;
    *length = 18;
    return savedPlaying;
}

/* Instant replay and DTMF: what the screens show */
static struct replayStatus replay;
static const char *dtmfKeys = "";

void replay_get(struct replayStatus *out)
{
    *out = replay;
}

/* The call history's transmissions: a DMR call, an FM channel, a VFO */
bool replay_info(uint8_t index, struct replayInfo *out)
{
    memset(out, 0, sizeof(*out));
    switch (index) {
        case 1:
            out->tag.mode = OPMODE_DMR;
            out->tag.hz = 462700000;
            strcpy(out->tag.channel, "Home Channel");
            out->tag.ids = true;
            out->tag.group = true;
            out->tag.src = 3021234;
            out->tag.dst = 3020;
            out->start = now - 45000;
            out->seconds = 6;
            break;
        case 2:
            out->tag.mode = OPMODE_FM;
            out->tag.hz = 462562500;
            strcpy(out->tag.channel, "GMRS 1");
            out->start = now - 130000;
            out->seconds = 11;
            break;
        case 3:
            out->tag.mode = OPMODE_FM;
            out->tag.hz = 146520000;
            out->start = now - 600000;
            out->seconds = 4;
            break;
        case 4:
            out->tag.mode = OPMODE_TETRA;
            out->tag.hz = 423762500;
            strcpy(out->tag.channel, "Downtown");
            out->tag.ids = true;
            out->tag.group = true;
            out->tag.src = 2001;
            out->tag.dst = 1001;
            out->start = now - 200000;
            out->seconds = 9;
            break;
        case 5:
            out->tag.mode = OPMODE_TETRA;
            out->tag.hz = 423762500;
            out->tag.ids = true;
            out->tag.group = true;
            out->tag.dst = 9999;
            out->start = now - 400000;
            out->seconds = 3;
            break;
        default:
            return false;
    }
    out->whole = true;
    return true;
}

const char *dtmf_sent(void)
{
    return dtmfKeys;
}

/* Broadcast FM: what the screen shows */
static struct bcastStatus bcast;

void bcast_get(struct bcastStatus *out)
{
    *out = bcast;
}

static struct spectrumSweep sweep;

void spectrum_get(struct spectrumSweep *out)
{
    *out = sweep;
}

/**
 * A made up sweep: noise, a strong signal and a weak one, each spreading
 * over the points beside it.
 */
static void fakeSweep(uint32_t center, uint32_t step)
{
    static const int16_t skirt[] = { 0, -14, -26, -34 };
    static unsigned calls;

    memset(&sweep, 0, sizeof(sweep));
    sweep.center = center;
    sweep.step = step;
    sweep.count = 12;
    /* Noise as the C62 reads it: about -114 dBm, jumping a few dB from
     * point to point and sweep to sweep */
    calls++;
    for (int i = 0; i < SPECTRUM_BINS; i++)
        sweep.rssi[i] = (int16_t)(-118 + ((i * 37 + calls * 13) % 9));
    for (int k = -3; k <= 3; k++) {
        int a = 70 + k, b = 30 + k, d = (k < 0) ? -k : k;
        if (-68 + skirt[d] > sweep.rssi[a])
            sweep.rssi[a] = (int16_t)(-68 + skirt[d]);
        if (d < 2 && -104 + skirt[d] / 2 > sweep.rssi[b])
            sweep.rssi[b] = (int16_t)(-104 + skirt[d] / 2);
    }
}

static bool fmRxOpen;

bool platform_getPttStatus()
{
    return pttStatus;
}

/* The microphone level the next scenes read */
static uint8_t micLevelStub;

uint8_t platform_getMicLevel()
{
    return micLevelStub;
}

/* An M17 call shown on the next scenes */
static bool m17Call;

rtxStatus_t rtx_getCurrentStatus()
{
    rtxStatus_t s;
    memset(&s, 0, sizeof(s));
    if (m17Call) {
        s.lsfOk = true;
        strcpy(s.M17_src, "VA3XYZ");
        strcpy(s.M17_dst, "ALL");
        strcpy(s.M17_refl, "M17-CAN C");
    }
    s.opMode = last_state.channel.mode;
    /* A receive only NXDN or dPMR channel: PTT does nothing
     * (OpMode_NXDN.cpp, OpMode_DPMR.cpp) */
    s.opStatus = (pttStatus && !last_state.txBusy && ((last_state.channel.mode != OPMODE_NXDN
                                 && last_state.channel.mode != OPMODE_DPMR)
                      || !last_state.channel.rx_only)) ? TX :
                 (fmRxOpen ? RX : OFF);
    s.rxFrequency = last_state.channel.rx_frequency;
    s.txFrequency = last_state.channel.tx_frequency;
    return s;
}

bool rtx_rxSquelchOpen()
{
    return fmRxOpen;
}

/* The status bar's red key label asks whether speech still plays out */
bool tetraSpeech_playing(void)
{
    return false;
}

const uint16_t ctcss_tone[CTCSS_FREQ_NUM] = {
    670,  693,  719,  744,  770,  797,  825,  854,  885,  915,
    948,  974,  1000, 1035, 1072, 1109, 1148, 1188, 1230, 1273,
    1318, 1365, 1413, 1462, 1514, 1567, 1598, 1622, 1655, 1679,
    1713, 1738, 1773, 1799, 1835, 1862, 1899, 1928, 1966, 1995,
    2035, 2065, 2107, 2181, 2257, 2291, 2336, 2418, 2503, 2541,
};

/* As in core/cps.c */
const uint16_t dcs_code[DCS_CODE_NUM] = {
    0023, 0025, 0026, 0031, 0032, 0036, 0043, 0047, 0051, 0053, 0054, 0065,
    0071, 0072, 0073, 0074, 0114, 0115, 0116, 0122, 0125, 0131, 0132, 0134,
    0143, 0145, 0152, 0155, 0156, 0162, 0165, 0172, 0174, 0205, 0212, 0223,
    0225, 0226, 0243, 0244, 0245, 0246, 0251, 0252, 0255, 0261, 0263, 0265,
    0266, 0271, 0274, 0306, 0311, 0315, 0325, 0331, 0332, 0343, 0346, 0351,
    0356, 0364, 0365, 0371, 0411, 0412, 0413, 0423, 0431, 0432, 0445, 0446,
    0452, 0454, 0455, 0462, 0464, 0465, 0466, 0503, 0506, 0516, 0523, 0526,
    0532, 0546, 0565, 0606, 0612, 0624, 0627, 0631, 0632, 0654, 0662, 0664,
    0703, 0712, 0723, 0731, 0732, 0734, 0743, 0754
};

/* ---- Display: the frame buffer to a PNG file ---- */

void display_init()
{
}

void display_terminate()
{
}

void display_setContrast(uint8_t contrast)
{
    (void)contrast;
}

void display_setBacklightLevel(uint8_t level)
{
    (void)level;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}

static void pngChunk(FILE *f, const char *type, const uint8_t *data,
                     uint32_t len)
{
    uint8_t b[4];
    uLong crc = crc32(0, (const Bytef *)type, 4);

    put32(b, len);
    fwrite(b, 1, 4, f);
    fwrite(type, 1, 4, f);
    if (len != 0) {
        fwrite(data, 1, len, f);
        crc = crc32(crc, data, len);
    }
    put32(b, (uint32_t)crc);
    fwrite(b, 1, 4, f);
}

#ifdef CONFIG_GFX_SCALED
#include "core/graphics_scaled.h"
#define PNG_WIDTH GFX_SCALED_WIDTH
#define PNG_HEIGHT GFX_SCALED_HEIGHT
static uint16_t panel[GFX_SCALED_WIDTH * GFX_SCALED_HEIGHT];

void display_sendBand(uint16_t y, uint16_t rows, const uint16_t *pixels)
{
    memcpy(&panel[y * GFX_SCALED_WIDTH], pixels,
           rows * GFX_SCALED_WIDTH * sizeof(uint16_t));
}
#else
#define PNG_WIDTH CONFIG_SCREEN_WIDTH
#define PNG_HEIGHT CONFIG_SCREEN_HEIGHT
#endif

void display_render(void *fb)
{
    static const uint8_t signature[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    const uint16_t *px = fb;
    uint32_t w = PNG_WIDTH * scale;
    uint32_t h = PNG_HEIGHT * scale;
    size_t rowLen = 1 + 3 * (size_t)w;
    uint8_t *raw = malloc(rowLen * h);
    uLongf zlen = compressBound(rowLen * h);
    uint8_t *z = malloc(zlen);
    uint8_t ihdr[13];

    /* RGB565 to RGB888, each pixel scale x scale */
    for (uint32_t y = 0; y < h; y++) {
        uint8_t *row = raw + rowLen * y;
        row[0] = 0; /* no filter */
        for (uint32_t x = 0; x < w; x++) {
            uint16_t p = px[(y / scale) * PNG_WIDTH + x / scale];
            uint8_t r = (p >> 11) & 0x1f, g = (p >> 5) & 0x3f, b = p & 0x1f;
            row[1 + 3 * x] = (r << 3) | (r >> 2);
            row[2 + 3 * x] = (g << 2) | (g >> 4);
            row[3 + 3 * x] = (b << 3) | (b >> 2);
        }
    }
    compress2(z, &zlen, raw, rowLen * h, 9);

    FILE *f = fopen(outPath, "wb");
    if (f == NULL) {
        perror(outPath);
        exit(1);
    }
    put32(ihdr, w);
    put32(ihdr + 4, h);
    ihdr[8] = 8;  /* bits per sample */
    ihdr[9] = 2;  /* RGB */
    ihdr[10] = 0; /* deflate */
    ihdr[11] = 0; /* adaptive filtering */
    ihdr[12] = 0; /* no interlace */
    fwrite(signature, 1, 8, f);
    pngChunk(f, "IHDR", ihdr, 13);
    pngChunk(f, "IDAT", z, (uint32_t)zlen);
    pngChunk(f, "IEND", NULL, 0);
    fclose(f);
    free(raw);
    free(z);
}

void display_renderRows(uint8_t startRow, uint8_t endRow, void *fb)
{
    (void)startRow;
    (void)endRow;
    display_render(fb);
}

/* ---- Scenes ---- */

enum screen {
    SCREEN_VFO,
    SCREEN_MEM,
    SCREEN_RECENT,
    SCREEN_DETAIL,
    SCREEN_FIELD_TEST,
    SCREEN_FINDER,
    SCREEN_HUNT,
    SCREEN_HISTORY,
    SCREEN_FAST_COPY,
    SCREEN_RANGE,
    SCREEN_FOUND,
    SCREEN_SPECTRUM,
    SCREEN_BCAST,
    SCREEN_SAVED,
    SCREEN_MESSAGES,
    SCREEN_MESSAGE,
    SCREEN_VFO_INPUT,
    SCREEN_NONE,
    SCREEN_SPLASH,
    SCREEN_DMR_RECENT
};

/* Shown on the next VFO input scenes: digits typed, and their frequency */
static uint8_t inputDigits;
static uint32_t inputHz;

/* Shown on the next broadcast FM scenes */
static const char *bcastDigits = "";

/* FM scan shown on the next scenes: 0 off, 1 scanning, 2 paused */
static int scanShown;
static uint32_t scanLo = 137000000, scanHi = 174000000;
/* The screen before a VFO scan or a fast copy (struct rangeSetup) */
static struct rangeSetup rangeShown;
static struct scanFound foundShown;
static uint8_t foundSel;
static bool dwHold; /* Dual-Watch stopped on its frequency */
/* The spectrum view shown */
static uint32_t specCenter;
static uint8_t specZoom;
static const char *specTyped = "";

/* Memory channel number being typed, drawn on the next scene */
static uint16_t chEntry;
/* First line shown of a scrolling screen */
static uint8_t scroll;

#ifdef CONFIG_GFX_SCALED
/* The panel holds the picture: gfx_render() sent it what changed */
#define dumpList() display_render(panel)
#elif defined(CONFIG_GFX_DISPLAY_LIST)
/* Next to the picture: the frame's drawing list and its pixels (.dl, .raw;
 * a .dl of one 0xff byte when it couldn't be told as a list) */
static void dumpList(void)
{
    static uint8_t buf[GFX_DL_MAX];
    char path[sizeof(outPath) + 8];
    uint32_t seq;
    int n = gfx_displayList(buf, sizeof(buf), &seq);
    snprintf(path, sizeof(path), "%.*s.dl", (int)(strlen(outPath) - 4),
             outPath);
    FILE *f = fopen(path, "wb");
    if (f != NULL) {
        if (n >= 0)
            fwrite(buf, 1, (size_t)n, f);
        else
            fputc(0xff, f);
        fclose(f);
    }
    snprintf(path, sizeof(path), "%.*s.raw", (int)(strlen(outPath) - 4),
             outPath);
    f = fopen(path, "wb");
    if (f != NULL) {
        fwrite(gfx_framebufferRgb565(), 2,
               CONFIG_SCREEN_WIDTH * CONFIG_SCREEN_HEIGHT, f);
        fclose(f);
    }
}
#else
#define dumpList() ((void)0)
#endif

/* Dual-Watch: B the main side, in the scenes drawn */
static bool dwOnB;

/* TETRA finder: a limit being typed (TF_FROM, TF_TO), its digits, a note */
static uint8_t finderTyping;
static const char *finderDigits = "";
static const char *finderStatusNote;

/* In ui_modes.c: a key's result in words, on the top banner */
extern const char *keyNoteText;
extern long long keyNoteUntil;

static void draw(const char *name, enum screen screen)
{
    static ui_state_t ui;

    snprintf(outPath, sizeof(outPath), "%s/%s.png", outDir, name);
    memset(&ui, 0, sizeof(ui));
    ui.ch_entry = chEntry;
    ui.ch_entry_digits = (chEntry > 0) ? 1 : 0;
    ui.menu_selected = scroll;
    ui.scan_on = scanShown != 0;
    ui.scan_stopped = scanShown == 2;
    ui.scan_dir = 1;
    ui.scan_lo = scanLo;
    ui.scan_hi = scanHi;
    ui.range = rangeShown;
    ui.found = foundShown;
    if (screen == SCREEN_FOUND)
        ui.menu_selected = foundSel;
    ui.dw.phase = dwHold ? DW_HOLD : DW_IDLE;
    last_state.dwSide = dwOnB;
    ui.spec_center = specCenter;
#ifdef CONFIG_UI_TALL
    ui.spec_marker = SPECTRUM_BINS / 2;
#endif
    ui.spec_zoom = specZoom;
    strncpy(ui.spec_digits, specTyped, sizeof(ui.spec_digits) - 1);
    ui.tf_typing = finderTyping;
    strncpy(ui.tf_digits, finderDigits, sizeof(ui.tf_digits) - 1);
    ui.tf_status = finderStatusNote;
    if (screen == SCREEN_MEM)
        _ui_drawMainMEM(&ui);
    else if (screen == SCREEN_RECENT)
        _ui_drawTetraRecent(&ui);
    else if (screen == SCREEN_DETAIL)
        _ui_drawTetraRecentDetail(&ui);
    else if (screen == SCREEN_FIELD_TEST)
        _ui_drawTetraFieldTest(&ui);
    else if (screen == SCREEN_FINDER)
        _ui_drawTetraFinder(&ui);
    else if (screen == SCREEN_HUNT)
        _ui_drawTetraHunt(&ui);
    else if (screen == SCREEN_HISTORY)
        _ui_drawTetraHistory(&ui);
    else if (screen == SCREEN_FAST_COPY)
        _ui_drawFastCopy(&ui);
    else if (screen == SCREEN_RANGE)
        _ui_drawRangeSetup(&ui);
    else if (screen == SCREEN_FOUND)
        _ui_drawScanFound(&ui);
    else if (screen == SCREEN_SPECTRUM)
        _ui_drawSpectrum(&ui);
    else if (screen == SCREEN_MESSAGES) {
        ui.msg_sel = 1;
        _ui_drawTetraMessages(&ui);
    } else if (screen == SCREEN_MESSAGE) {
        ui.msg_sel = 0;
        _ui_drawTetraMessage(&ui);
    } else if (screen == SCREEN_SAVED) {
        /* The calls list, saved ones among them */
        ui.menu_selected = 1;
        _ui_drawTetraRecent(&ui);
    } else if (screen == SCREEN_VFO_INPUT) {
        ui.input_position = inputDigits;
        ui.new_rx_frequency = inputHz;
        _ui_drawMainVFOInput(&ui);
    } else if (screen == SCREEN_SPLASH) {
#ifdef LOCAL_SPLASH
        _ui_drawSplashImage();
#else
        _ui_drawSplash();
#endif
    } else if (screen == SCREEN_NONE) {
        /* Drawn by the caller */
    } else if (screen == SCREEN_BCAST) {
        strcpy(ui.bcast_digits, bcastDigits);
        _ui_drawBcast(&ui);
    } else if (screen == SCREEN_DMR_RECENT) {
        _ui_drawDmrRecent(&ui);
    } else
        _ui_drawMainVFO(&ui);
    if (replay.playing || keyNoteUntil != 0)
        _ui_drawReplay();
    gfx_render();
    dumpList();
    printf("%s\n", outPath);
}

static void scene(const char *name, bool memoryMode)
{
    /* Memory mode's number: its place in the list here, as an example */
    last_state.channel_number = last_state.channel_index + 1;
    draw(name, memoryMode ? SCREEN_MEM : SCREEN_VFO);
}

/** Memory mode in a zone with a key's note, which must fit the banner */
static void noteScene(const char *name, const char *text)
{
    /* Letter by letter: a long text is measured as if it wrapped. In the
     * small font, which _ui_drawReplay() takes for a long one */
    unsigned w = 0;
    for (const char *c = text; *c != '\0'; c++)
        w += gfx_getTextWidth(FONT_SIZE_6PT, (char[2]){ *c, '\0' });

    if (w > CONFIG_SCREEN_WIDTH)
        fprintf(stderr, "note too wide, %u px: %s\n", w, text);
    keyNoteText = text;
    keyNoteUntil = INT64_MAX;
    scene(name, true);
    keyNoteUntil = 0;
}

/** PTT held and refused by the busy lockout */
static void busyScene(const char *name, bool memoryMode)
{
    pttStatus = true;
    last_state.txBusy = true;
    scene(name, memoryMode);
    pttStatus = false;
    last_state.txBusy = false;
}

static void tetraScenes(unsigned mcc, unsigned mnc, uint32_t group,
                        uint32_t talker)
{
    uint32_t cellFreq = 392512500, prevFreq = 392612500;
    channel_t ch;

    strcpy(last_state.channel.name, "TETRA 392");
    last_state.channel_index = 4;

    /*
     * With a channel list, its first TETRA channel is the example cell, and
     * the next one of another station the cell before it
     */
    bool found = false;
    for (uint16_t i = 0; cps_readChannel(&ch, i) == 0; i++) {
        if (ch.mode != OPMODE_TETRA)
            continue;
        if (!found) {
            cellFreq = ch.rx_frequency;
            strcpy(last_state.channel.name, ch.name);
            last_state.channel_index = i;
            found = true;
        } else if (strncmp(ch.name, last_state.channel.name, 4) != 0) {
            prevFreq = ch.rx_frequency;
            break;
        }
    }

    last_state.channel.mode = OPMODE_TETRA;
    last_state.channel.rx_frequency = cellFreq;
    last_state.channel.tx_frequency = cellFreq;

    /* No signal: noise gives about 58% phase error */
    memset(&tetra, 0, sizeof(tetra));
    tetra.phaseErr = 63;
    tetra.carrierHz = -1180;
    tetra.resyncs = 1;
    last_state.rssi = -127;
    scene("tetra-1-searching", false);

    /* Hunting for a cell on unknown frequencies */
    tetra.searching = true;
    tetra.huntPercent = 43;
    tetra.huntAny = false;
    scene("tetra-1b-hunting", false);
    tetra.huntPercent = 78;
    tetra.huntAny = true;
    scene("tetra-1c-hunting-all", false);
    tetra.searching = false;
    tetra.huntPercent = TETRA_STATUS_NO_HUNT;

    /* Locked to a cell */
    last_state.rssi = -85;
    tetra.sync = true;
    tetra.cell = true;
    tetra.sysinfo = true;
    tetra.mcc = mcc;
    tetra.mnc = mnc;
    tetra.la = 1;
    tetra.dlFreq = cellFreq;
    tetra.phaseErr = 12;
    tetra.carrierHz = -234;
    scene("tetra-2-cell", false);
    /* Messages: none yet, the list, one in full */
    msgCount = 0;
    draw("tetra-17-messages-empty", SCREEN_MESSAGES);
    msgCount = 3;
    draw("tetra-17b-messages", SCREEN_MESSAGES);
    draw("tetra-17c-message", SCREEN_MESSAGE);
    msgCount = 0;

    /* Saved calls: none yet, three, one playing */
    savedCount = 0;
    draw("tetra-16-saved-empty", SCREEN_SAVED);
    savedCount = 3;
    draw("tetra-16b-saved", SCREEN_SAVED);
    savedPlaying = true;
    draw("tetra-16c-saved-playing", SCREEN_SAVED);
    savedPlaying = false;

    /* Instant replay over the TETRA screen */
    replay.playing = true;
    replay.index = 1;
    replay.count = 2;
    replay.length = 7;
    replay.played = 2;
    scene("tetra-2e-replay", false);
    replay.playing = false;
    scene("tetra-2b-cell-memory", true);

    /* A memory channel number being typed */
    chEntry = 12;
    scene("tetra-2c-channel-entry", true);
    chEntry = 0;

    /* Searching for the best signal (long 0), still on the cell */
    tetra.searching = true;
    scene("tetra-2d-best-signal", false);
    tetra.searching = false;

    /* Field test: neighbours, a measurement, network time; then scrolled */
    tetra.tunedHz = cellFreq;
    tetra.load = 1;
    tetra.resyncs = 2;
    tetra.time = true;
    tetra.timeLocal = true;
    tetra.timeOfDay = 8 * 3600 + 14 * 60 + 5;
    tetra.timeTick = now - 30000;
    tetra.roamState = 0;
    tetra.nNeighbours = 3;
    tetra.neighbour[0] = (struct tetraStatusNeighbour){ prevFreq, 3801, 2, 2,
                                                        false };
    tetra.neighbour[1] = (struct tetraStatusNeighbour){ cellFreq + 50000, 3805,
                                                        3, 1, false };
    tetra.neighbour[2] = (struct tetraStatusNeighbour){ 0, 1234, 0xffff, 0,
                                                        true };
    tetra.nMeasured = 3;
    tetra.measured[0] = (struct tetraStatusMeasured){ cellFreq, -84 };
    tetra.measured[1] = (struct tetraStatusMeasured){ prevFreq, -97 };
    tetra.measured[2] = (struct tetraStatusMeasured){ cellFreq + 50000, -109 };
    tetra.measuredTime = now - 12000;
    draw("tetra-15-field-test", SCREEN_FIELD_TEST);
    scroll = 7;
    draw("tetra-15a-field-test-middle", SCREEN_FIELD_TEST);
    scroll = 255;
    draw("tetra-15b-field-test-end", SCREEN_FIELD_TEST);
    /* The networks a hunt for any found */
    tetra.nNets = 3;
    tetra.net[0] = (struct tetraStatusNet){ 302, 1, cellFreq, -72 };
    tetra.net[1] = (struct tetraStatusNet){ 204, 16, 391012500, -88 };
    tetra.net[2] = (struct tetraStatusNet){ 262, 9, 462012500, -94 };
    tetra.netsTime = now - 8000;
    tetra.nNeighbours = 0;
    tetra.nMeasured = 0;
    scroll = TF_AUTO;
    draw("tetra-15c-finder", SCREEN_FINDER);
    scroll = 0;
    draw("tetra-15c1-finder-nearby", SCREEN_FINDER);
    scroll = TF_HISTORY;
    draw("tetra-15c2-finder-history", SCREEN_FINDER);
    /* The range: not set, set, one limit, too narrow, typed, refused */
    scroll = TF_NEARBY;
    draw("tetra-15c3-finder-top", SCREEN_FINDER);
    scroll = TF_RANGE;
    draw("tetra-15c3-finder-range-unset", SCREEN_FINDER);
    last_state.settings.tetraHuntLo = 412000000;
    draw("tetra-15c4-finder-range-from-only", SCREEN_FINDER);
    last_state.settings.tetraHuntHi = 424687500;
    draw("tetra-15c5-finder-range", SCREEN_FINDER);
    scroll = TF_TO;
    draw("tetra-15c6-finder-to", SCREEN_FINDER);
    finderTyping = TF_TO;
    finderDigits = "4236";
    draw("tetra-15c7-finder-typing", SCREEN_FINDER);
    finderTyping = 0;
    finderStatusNote = "Only 18 to 600 MHz";
    draw("tetra-15c8-finder-refused", SCREEN_FINDER);
    finderStatusNote = NULL;
    last_state.settings.tetraHuntHi = 560000000;
    scroll = TF_RANGE;
    draw("tetra-15cd-finder-range-wide", SCREEN_FINDER);
    last_state.settings.tetraHuntHi = 412050000;
    scroll = TF_RANGE;
    draw("tetra-15c9-finder-narrow", SCREEN_FINDER);
    last_state.settings.tetraHuntHi = 424687500;
    scroll = TF_ALL;
    draw("tetra-15ca-finder-all", SCREEN_FINDER);
    settings_setModeOff(&last_state.settings, OPMODE_TETRA, true);
    draw("tetra-15ce-finder-mode-off", SCREEN_FINDER);
    settings_setModeOff(&last_state.settings, OPMODE_TETRA, false);
    tetra.searching = true;
    tetra.huntAny = true;
    tetra.huntRange = true;
    tetra.huntPercent = 47;
    scroll = TF_RANGE;
    draw("tetra-15cb-finder-range-hunting", SCREEN_FINDER);
    tetra.hunt = (struct tetraStatusHunt){ 0 };
    tetra.hunt.lo = 412000000;
    tetra.hunt.hi = 424687500;
    tetra.hunt.phase = TETRA_HUNT_SWEEP;
    tetra.hunt.hz = 419375000;
    draw("tetra-15cc-hunt-range", SCREEN_HUNT);
    scene("tetra-1d-hunting-range", false);
    tetra.searching = false;
    tetra.huntRange = false;
    last_state.settings.tetraHuntLo = 0;
    last_state.settings.tetraHuntHi = 0;
    tetra.searching = true;
    tetra.huntAny = true;
    tetra.huntPercent = 62;
    scroll = TF_ALL;
    draw("tetra-15d-finder-hunting", SCREEN_FINDER);
    /* The hunt's own screen: each phase, then the endings */
    tetra.huntAny = false;
    tetra.hunt = (struct tetraStatusHunt){ 0 };
    tetra.hunt.lo = 415000000;
    tetra.hunt.hi = 425000000;
    tetra.hunt.phase = TETRA_HUNT_SWEEP;
    tetra.hunt.hz = 419375000;
    tetra.huntPercent = 31;
    draw("tetra-15e-hunt-sweep", SCREEN_HUNT);
    tetra.hunt.phase = TETRA_HUNT_TRY;
    tetra.hunt.tries = 6;
    tetra.hunt.tryIndex = 1;
    tetra.hunt.hz = 423387500;
    tetra.huntPercent = 84;
    draw("tetra-15f-hunt-trying", SCREEN_HUNT);
    tetra.huntAny = true;
    tetra.hunt.lo = 380000000;
    tetra.hunt.hi = 470000000;
    draw("tetra-15g-hunt-all-trying", SCREEN_HUNT);
    tetra.searching = false;
    tetra.huntPercent = TETRA_STATUS_NO_HUNT;
    tetra.huntAny = false;
    tetra.hunt.phase = TETRA_HUNT_IDLE;
    tetra.hunt.result = TETRA_STATUS_HUNT_CELL;
    tetra.hunt.resultHz = 423387500;
    tetra.hunt.resultMcc = 302;
    tetra.hunt.resultMnc = 2013;
    tetra.nNets = 1;
    tetra.net[0] = (struct tetraStatusNet){ 302, 2013, 422687500, -76, 28 };
    draw("tetra-15h-hunt-found", SCREEN_HUNT);
    tetra.huntAny = true;
    tetra.hunt.result = TETRA_STATUS_HUNT_NETS;
    tetra.hunt.resultNets = 3;
    /* One network's cells (Toronto), then three networks */
    tetra.nNets = 3;
    tetra.net[0] = (struct tetraStatusNet){ 302, 2013, 423487500, -83, 30 };
    tetra.net[1] = (struct tetraStatusNet){ 302, 2013, 422687500, -89, 28 };
    tetra.net[2] = (struct tetraStatusNet){ 302, 2013, 422462500, -95, 27 };
    scroll = 1;
    draw("tetra-15i-hunt-cells", SCREEN_HUNT);
    tetra.net[1] = (struct tetraStatusNet){ 204, 16, 391012500, -88, 4 };
    tetra.net[2] = (struct tetraStatusNet){ 262, 9, 462012500, -94, 0 };
    draw("tetra-15k-hunt-nets", SCREEN_HUNT);
    scroll = 0;
    tetra.huntAny = false;
    tetra.hunt.result = TETRA_STATUS_HUNT_NOTHING;
    tetra.hunt.resultHz = 420000000;
    tetra.hunt.resultMcc = 0;
    tetra.nNets = 0;
    draw("tetra-15j-hunt-nothing", SCREEN_HUNT);
    /* Stopped (red) with two cells found so far, then with none */
    tetra.hunt.result = TETRA_STATUS_HUNT_STOPPED;
    tetra.nNets = 2;
    tetra.net[0] = (struct tetraStatusNet){ 302, 2013, 423487500, -83, 30 };
    tetra.net[1] = (struct tetraStatusNet){ 302, 2013, 422687500, -89, 28 };
    draw("tetra-15l-hunt-stopped", SCREEN_HUNT);
    tetra.nNets = 0;
    draw("tetra-15m-hunt-stopped-none", SCREEN_HUNT);
    /* A long country name next to the result */
    tetra.hunt.result = TETRA_STATUS_HUNT_CELL;
    tetra.nNets = 1;
    tetra.net[0] = (struct tetraStatusNet){ 204, 16, 391012500, -88, 4 };
    draw("tetra-15n-hunt-found-long", SCREEN_HUNT);
    tetra.nNets = 0;
    /* The finder's History: empty, then newest first, then scrolled */
    huntHistory.n = 0;
    draw("tetra-15o-history-empty", SCREEN_HISTORY);
    {
        static const struct tetraHuntSeen h[] = {
            { 0, 422687500, 302, 2013, 28, -89 },
            { 0, 423487500, 302, 2013, 30, -83 },
            { 0, 391012500, 204, 16, 4, -88 },
            { 0, 462012500, 262, 9, 0, -94 },
            { 0, 392512500, 999, 1, 7, -101 },
        };
        static const long long ago[] = { 2000, 40000, 720000, 10800000,
                                         2 * 86400000LL };
        for (unsigned i = sizeof(h) / sizeof(h[0]); i-- > 0;) {
            struct tetraHuntSeen s = h[i];
            s.when = now - ago[i];
            tetraHunt_historyAdd(&huntHistory, &s);
        }
    }
    scroll = 0;
    draw("tetra-15p-history", SCREEN_HISTORY);
    scroll = 4;
    draw("tetra-15q-history-end", SCREEN_HISTORY);
    tetra.searching = true;
    tetra.huntPercent = 40;
    scroll = 1;
    draw("tetra-15r-history-hunting", SCREEN_HISTORY);
    tetra.searching = false;
    tetra.huntPercent = TETRA_STATUS_NO_HUNT;
    huntHistory.n = 0;
    tetra.hunt = (struct tetraStatusHunt){ 0 };
    tetra.searching = true;
    tetra.huntPercent = 62;
    tetra.searching = false;
    tetra.huntPercent = TETRA_STATUS_NO_HUNT;
    tetra.nNets = 0;
    scroll = 0;
    tetra.nNeighbours = 0;
    tetra.nMeasured = 0;
    tetra.time = false;
    tetra.roamState = 0xff;

    /* Last SDS text, from the example talker */
    tetra.sdsSrc = talker;
    strcpy(tetra.sds, "Test message from dispatch");
    tetra.sdsTime = now - 1000;
    scene("tetra-3-sds", false);
    tetra.sdsSrc = 0;

    /* Group call on the main carrier */
    tetra.call = true;
    tetra.callId = 8;
    tetra.callGroup = true;
    tetra.callDst = group;
    tetra.talker = talker;
    tetra.voice = true;
    tetra.txStart = now - 12000;
    scene("tetra-4-call", false);

    /* Call followed to another carrier */
    tetra.callId = 21;
    tetra.followHz = 392562500;
    scene("tetra-5-call-followed", false);

    /* Joined mid-call: the called party not heard yet, so neither group
     * nor private */
    tetra.followHz = 0;
    tetra.callId = 22;
    tetra.callDst = 0;
    tetra.callGroup = false;
    tetra.voice = true;
    scene("tetra-5b-call-unknown-party", false);
    tetra.callGroup = true;
    tetra.callDst = group;

    /* Encrypted call, talker not known */
    tetra.followHz = 0;
    tetra.callId = 30;
    tetra.talker = 0;
    tetra.voice = false;
    tetra.callEncrypted = true;
    scene("tetra-6-call-encrypted", false);

    /* Last heard on line 1, after the call */
    tetra.call = false;
    tetra.callEncrypted = false;
    tetraCalls_init(&tetra.recent);
    tetraCalls_note(&tetra.recent, 101011, 0, true, true, false,
                    now - 47 * 60000);
    tetraCalls_note(&tetra.recent, 100020, 100253, true, true, false,
                    now - 9 * 60000);
    tetraCalls_note(&tetra.recent, 100112, 0, false, true, false,
                    now - 4 * 60000);
    tetraCalls_note(&tetra.recent, 102716, 0, true, false, true,
                    now - 3 * 60000);
    tetraCalls_note(&tetra.recent, 60002, 0, true, true, false, now - 61000);
    tetraCalls_note(&tetra.recent, group, talker, true, true, false,
                    now - 14 * 60000);
    tetraCalls_note(&tetra.recent, group, 100253, true, true, false,
                    now - 95000);
    scene("tetra-7-last-heard", false);
    /* The cell's system info not heard yet: the network, by country */
    tetra.sysinfo = false;
    scene("tetra-7c-no-sysinfo", false);
    tetra.mcc = 302;
    tetra.mnc = 2013;
    tetra.colourCode = 28;
    scene("tetra-7d-no-sysinfo-canada", false);
    tetra.sysinfo = true;
    scene("tetra-7e-canada", false);
    /* The cell line without the network code, then without the country */
    last_state.settings.tetraCellHide = 0x02;
    scene("tetra-7f-canada-no-net", false);
    last_state.settings.tetraCellHide = 0x01;
    scene("tetra-7g-canada-no-country", false);
    /* The network as its code alone, with and without the location area */
    last_state.settings.tetraCellHide = 0x08;
    scene("tetra-7h-canada-mnc-only", false);
    last_state.settings.tetraCellHide = 0x0c;
    scene("tetra-7i-canada-mnc-only-no-la", false);
    last_state.settings.tetraCellHide = 0;
    tetra.mcc = mcc;
    tetra.mnc = mnc;
    tetra.colourCode = 0;
    /* A name too long for the line: it scrolls, the age held on the right */
    tetraCalls_note(&tetra.recent, 101011, 0, true, true, false, now - 32000);
    scene("tetra-7b-last-heard-long", false);
    draw("tetra-8-recent", SCREEN_RECENT);
    draw("tetra-8b-recent-detail", SCREEN_DETAIL);
    /* A saved call in detail: plays from here */
    scroll = 3;
    draw("tetra-8c-saved-detail", SCREEN_DETAIL);
    scroll = 0;

    /* Just moved to another cell */
    tetra.cellChanged = now - 1000;
    tetra.prevLa = 2;
    tetra.prevDlFreq = prevFreq;
    scene("tetra-12-moved", false);
    tetra.cellChanged = 0;

    /* A weak signal, still decoding; then decoding badly */
    last_state.rssi = -113;
    tetra.phaseErr = 26;
    scene("tetra-13-weak", false);
    last_state.rssi = -103;
    tetra.phaseErr = 38;
    scene("tetra-14-poor-decoding", false);
    last_state.rssi = -85;
    tetra.phaseErr = 12;

    /* Holding the last talkgroup heard */
    tetraIds_hold(group);
    scene("tetra-9-hold", false);
    tetraIds_release();

    /* An alarm call */
    tetra.call = true;
    tetra.callId = 40;
    tetra.callGroup = true;
    tetra.callDst = 60002;
    tetra.talker = 0;
    tetra.voice = true;
    tetra.txStart = now - 3000;
    tetra.callAlarm = true;
    scene("tetra-10-alarm", false);
    /* An emergency on an ordinary talkgroup, told by its priority */
    tetra.callDst = group;
    tetra.callEmergency = true;
    scene("tetra-10b-emergency", false);
    tetra.callEmergency = false;
    tetra.call = false;
    tetra.callAlarm = false;

    /* Lost: scanning the network's carriers */
    tetra.sync = false;
    tetra.searching = true;
    tetra.phaseErr = 61;
    tetra.carrierHz = -3020;
    scene("tetra-11-scanning", false);
    tetra.sync = true;
    tetra.searching = false;
    tetra.phaseErr = 12;
    tetra.carrierHz = -234;
}

/**
 * FM: idle, receiving, with tones and a repeater shift, transmitting.
 */
static void m17Scenes(void)
{
    channel_t saved = last_state.channel;

    last_state.channel.mode = OPMODE_M17;
    last_state.channel.rx_frequency = 433475000;
    last_state.channel.tx_frequency = 433475000;
    last_state.channel.power = 5000;
    last_state.rssi = -127;
    scene("m17-1-idle", false);
    last_state.rssi = -80;
    m17Call = true;
    fmRxOpen = true;
    scene("m17-2-call", false);
    busyScene("m17-busy", false);
    m17Call = false;
    fmRxOpen = false;
    last_state.rssi = -127;
    pttStatus = true;
    scene("m17-3-tx", false);
    pttStatus = false;
    last_state.channel = saved;
}

/** The screen before a VFO scan (long 0) and a fast copy (long *) */
static void rangeScenes(void)
{
    struct rangeSetup scan = { .row = RS_START, .lo = 137000000,
                               .hi = 174000000, .step = 12500,
                               .vfoStep = true, .ms = 2975, .allMs = 45120,
                               .mode = OPMODE_DMR };
    rangeShown = scan;
    draw("range-1-scan", SCREEN_RANGE);
    draw("range-9-found-none", SCREEN_FOUND);
    long long now = getTick();
    scanFound_stop(&foundShown, 146520000, OPMODE_FM, now - 7300000);
    scanFound_stop(&foundShown, 446006250, OPMODE_DMR, now - 400000);
    scanFound_stop(&foundShown, 145670000, OPMODE_DSTAR, now - 65000);
    scanFound_heard(&foundShown, 145670000, OPMODE_DSTAR, true,
                    "from VE3ABC/ID51", now - 65000);
    scanFound_stop(&foundShown, 462700000, OPMODE_DMR, now - 12000);
    scanFound_heard(&foundShown, 462700000, OPMODE_DMR, true,
                    "TG 16777215 from 16777215", now - 12000);
    draw("range-9b-found", SCREEN_FOUND);
    foundSel = 3;
    draw("range-9c-found-last", SCREEN_FOUND);
    rangeShown.row = RS_FOUND;
    draw("range-9d-found-row", SCREEN_RANGE);
    rangeShown.row = RS_CHANNELS;
    rangeShown.zone = "Home";
    draw("range-9e-zone-row", SCREEN_RANGE);
    rangeShown.row = rangeShown.typing = RS_MODE;
    draw("range-9f-mode-change", SCREEN_RANGE);
    rangeShown.typing = 0;
    rangeShown.zone = NULL;
    rangeShown.row = RS_RESUME;
    draw("range-9g-resume", SCREEN_RANGE);
    rangeShown.row = RS_START;
    rangeShown.lo = 446006250;
    rangeShown.hi = 446193750;
    rangeShown.step = 6250;
    rangeShown.vfoStep = false;
    rangeShown.ms = 22;
    draw("range-2-scan-digits", SCREEN_RANGE);
    rangeShown.row = RS_FROM;
    draw("range-3-from", SCREEN_RANGE);
    rangeShown.typing = RS_FROM;
    strcpy(rangeShown.digits, "4462");
    draw("range-4-typing", SCREEN_RANGE);
    rangeShown.row = RS_TO;
    rangeShown.typing = RS_TO;
    strcpy(rangeShown.digits, "446123456");
    draw("range-4b-typing-all", SCREEN_RANGE);
    rangeShown.typing = 0;
    rangeShown.refused = "Only 18 to 600 MHz";
    draw("range-5-refused", SCREEN_RANGE);
    rangeShown.refused = NULL;
    rangeShown.lo = 470000000;
    rangeShown.ms = 0;
    rangeShown.row = RS_START;
    rangeShown.wrong = "To is below From";
    draw("range-6-backward", SCREEN_RANGE);
    rangeShown = scan;
    rangeShown.row = RS_STEP;
    rangeShown.step = 3125;
    draw("range-7-step", SCREEN_RANGE);
    rangeShown.typing = RS_STEP;
    draw("range-7b-step-change", SCREEN_RANGE);
    rangeShown.typing = 0;
    rangeShown.row = RS_ALL;
    rangeShown.step = 1000;
    rangeShown.allMs = 6 * 60 * 1000;
    draw("range-8-all", SCREEN_RANGE);

    struct rangeSetup copy = { .copy = true, .sweeps = true, .row = RS_START,
                               .lo = 400000000, .hi = 480000000, .ms = 8443,
                               .allMs = 61375 };
    rangeShown = copy;
    draw("range-c1-copy-dmr", SCREEN_RANGE);
    rangeShown.row = RS_ALL;
    draw("range-c2-copy-dmr-all", SCREEN_RANGE);
    rangeShown.sweeps = false;
    rangeShown.ms = rangeShown.allMs = 0;
    draw("range-c3-copy-fm", SCREEN_RANGE);
    rangeShown.row = RS_START;
    draw("range-c4-copy-fm-range", SCREEN_RANGE);
    rangeShown.lo = 446006250;
    rangeShown.hi = 446193750;
    memset(&fastCopy, 0, sizeof(fastCopy));
    fastCopy.state = FAST_COPY_FREQ;
    draw("range-c5-copy-listening-range", SCREEN_FAST_COPY);
    memset(&rangeShown, 0, sizeof(rangeShown));
}

static void fmScenes(void)
{
    channel_t saved = last_state.channel;
    char savedName[sizeof(last_state.channel.name)];

    strcpy(savedName, last_state.channel.name);
    last_state.channel.mode = OPMODE_FM;
    last_state.channel.rx_frequency = 146520000;
    last_state.channel.tx_frequency = 146520000;
    last_state.channel.bandwidth = BW_25;
    last_state.channel.power = 5000;
    last_state.channel.fm.rxToneEn = 0;
    last_state.channel.fm.txToneEn = 0;
    strcpy(last_state.channel.name, "Calling 2m");
    last_state.channel_index = 2;
    last_state.settings.sqlLevel = 4;
    last_state.step_index = 5; /* 12.5 kHz, as at first start */
    last_state.rssi = -127;
    scene("fm-1-idle", false);
    /* The battery of the top bar in each style, full, half and low; the
     * signal bars off */
    last_state.settings.batteryStyle = BATTERY_PERCENT_IN_ICON;
    scene("battery-1-80", false);
    last_state.charge = 35;
    scene("battery-2-35", false);
    last_state.charge = 8;
    scene("battery-3-8", false);
    last_state.charge = 80;
    last_state.settings.batteryStyle = BATTERY_ICON;
    scene("battery-4-icon", false);
    last_state.settings.batteryStyle = BATTERY_PERCENT;
    scene("battery-5-percent", false);
    last_state.settings.batteryStyle = BATTERY_ICON_PERCENT;
    scene("fm-1b-idle-memory", true);
    /* Typing a frequency: 4 6 2 6 of 462.6625 */
    inputDigits = 4;
    inputHz = 462600000;
    draw("fm-1c-typing", SCREEN_VFO_INPUT);
    last_state.channel.rx_frequency = 462662500;
    last_state.channel.tx_frequency = 462662500;
    scene("fm-1d-gmrs", false);
    /* AM on the air band, receive only */
    last_state.channel.rx_frequency = 118700000;
    last_state.channel.tx_frequency = 118700000;
    last_state.channel.am = 1;
    scene("fm-1e-am", false);
    /* The air band's 8.33 kHz step */
    {
        uint8_t was = last_state.step_index;
        last_state.step_index = 12;
        last_state.channel.rx_frequency = 118016670;
        last_state.channel.tx_frequency = 118016670;
        scene("fm-1e-am-833", false);
        last_state.step_index = was;
    }
    /* PTT held on a busy channel, Busy lockout on */
    last_state.channel.am = 0;
    pttStatus = true;
    last_state.txBusy = true;
    last_state.channel.rx_frequency = 462662500;
    last_state.channel.tx_frequency = 462662500;
    scene("fm-1f-busy", false);
    scene("fm-1g-busy-memory", true);
    pttStatus = false;
    last_state.txBusy = false;
    last_state.channel.am = 0;
    last_state.channel.rx_frequency = 462662500;
    last_state.channel.tx_frequency = 462662500;
    /* Transmitting: the call card, as in DMR */
    pttStatus = true;
    scene("fm-1h-tx", false);
    scene("fm-1i-tx-memory", true);
    pttStatus = false;
    /* Dual-Watch: A the channel, B the watch frequency; then B picked */
    last_state.settings.dwEnabled = 1;
    last_state.settings.dwFreq = 462700000;
    scene("fm-1e-dual-watch", false);
    scene("fm-1f-dual-watch-memory", true);
    dwOnB = true;
    last_state.watchHz = 462700000;
    scene("fm-1g-dual-watch-b", false);
    dwOnB = false;
    last_state.watchHz = 0;
#ifdef CONFIG_UI_TALL
    last_state.settings.dwEnabled = 2;
    last_state.settings.twFreq = 446000000;
    scene("fm-1j-triple-watch", false);
#endif
    last_state.settings.dwEnabled = 0;
    last_state.settings.dwFreq = 0;
    last_state.channel.rx_frequency = 146520000;
    last_state.channel.tx_frequency = 146520000;

    last_state.rssi = -72;
    fmRxOpen = true;
    scene("fm-2-receiving", false);
#ifndef CONFIG_UI_TALL
    {
        long long t = getTick();
        heard_update(0, true, 462562500, "GMRS 1", -88, t - 75000);
        heard_update(0, false, 462562500, "GMRS 1", -127, t - 74000);
        heard_update(0, true, 146940000, "", -70, t - 9000);
        heard_update(0, false, 146940000, "", -127, t - 8000);
        fmRxOpen = false;
        scene("fm-2b-last-heard", false);
        fmRxOpen = true;
    }
#endif

    /* A repeater: shift and tones */
    last_state.channel.rx_frequency = 443150000;
    last_state.channel.tx_frequency = 448150000;
    last_state.channel.bandwidth = BW_12_5;
    last_state.channel.fm.txToneEn = 1;
    last_state.channel.fm.rxToneEn = 1;
    last_state.channel.fm.txTone = 0;
    last_state.channel.fm.rxTone = 0;
    last_state.channel.power = 1000;
    strcpy(last_state.channel.name, "Repeater");
    last_state.rssi = -101;
    scene("fm-3-repeater-memory", true);
    /* VOX on: VOX in amber on line 1, here the longest line 1 */
    last_state.settings.voxLevel = 5;
    scene("fm-9-vox-repeater", true);
    last_state.settings.voxLevel = 0;
    fmRxOpen = false;

    pttStatus = true;
    scene("fm-4-transmitting", true);
    pttStatus = false;

    /* DTMF sent while transmitting */
    pttStatus = true;
    dtmfKeys = "123#";
    scene("fm-4b-transmitting-dtmf", true);
    dtmfKeys = "";
    pttStatus = false;

    /* Instant replay of the second last transmission */
    replay.playing = true;
    replay.index = 2;
    replay.count = 3;
    replay.length = 12;
    replay.played = 4;
    scene("fm-12-replay", true);
    replay.playing = false;

    /* A DCS channel: D023N both ways */
    last_state.channel.rxDcs = 1;
    last_state.channel.txDcs = 1;
    last_state.channel.fm.txTone = 0;
    last_state.channel.fm.rxTone = 0;
    last_state.rssi = -127;
    strcpy(last_state.channel.name, "GMRS DCS");
    last_state.channel.rx_frequency = 462562500;
    last_state.channel.tx_frequency = 462562500;
    scene("fm-5-dcs-memory", true);
    last_state.channel.rxDcs = 0;
    last_state.channel.txDcs = 0;

    rangeScenes();

    /* Fast copy: listening, frequency found, found with a tone or code */
    memset(&fastCopy, 0, sizeof(fastCopy));
    fastCopy.state = FAST_COPY_FREQ;
    draw("fm-6-fast-copy-listening", SCREEN_FAST_COPY);
    fastCopy.state = FAST_COPY_TONE;
    fastCopy.hz = 446006180;
    draw("fm-6b-fast-copy-frequency", SCREEN_FAST_COPY);
    fastCopy.state = FAST_COPY_FOUND;
    fastCopy.toneFound = true;
    fastCopy.tone = 885;
    draw("fm-6c-fast-copy-ctcss", SCREEN_FAST_COPY);
    fastCopy.tone = RTX_TONE_DCS | 0023;
    draw("fm-6d-fast-copy-dcs", SCREEN_FAST_COPY);
    /* From NXDN: the frequency for its VFO, no tone */
    memset(&fastCopy, 0, sizeof(fastCopy));
    fastCopy.state = FAST_COPY_FOUND;
    fastCopy.hz = 160439800;
    fastCopy.mode = OPMODE_NXDN;
    draw("nxdn-7-fast-copy", SCREEN_FAST_COPY);
    memset(&fastCopy, 0, sizeof(fastCopy));

    /* Scan: going through the memory channels, then stopped on one */
    last_state.channel.rx_frequency = 146520000;
    last_state.channel.tx_frequency = 146520000;
    last_state.channel.fm.txToneEn = 0;
    last_state.channel.fm.rxToneEn = 0;
    last_state.channel.power = 5000;
    strcpy(last_state.channel.name, "Calling 2m");
    last_state.rssi = -124;
    scanShown = 1;
    scene("fm-7-scanning-memory", true);
    scene("fm-7b-scanning-vfo", false);
    /* A range with all its digits, and everything */
    scanLo = 146006250;
    scanHi = 146993750;
    scene("fm-7b2-scanning-range", false);
    scanLo = 18000000;
    scanHi = 600000000;
    scene("fm-7b3-scanning-everything", false);
    {
        uint8_t mode = last_state.channel.mode;
        const uint8_t digital[] = { OPMODE_DMR, OPMODE_NXDN, OPMODE_P25,
                                    OPMODE_M17, OPMODE_DSTAR, OPMODE_DPMR };
        for (unsigned k = 0; k < sizeof(digital); k++) {
            char name[40];
            last_state.channel.mode = digital[k];
            snprintf(name, sizeof(name), "scan-vfo-mode-%u", digital[k]);
            scene(name, false);
        }
        last_state.channel.mode = mode;
    }
    scanLo = 137000000;
    scanHi = 174000000;
    last_state.rssi = -72;
    fmRxOpen = true;
    scanShown = 2;
    scene("fm-7c-scan-stopped", true);
    fmRxOpen = false;
    last_state.rssi = -124;
    scene("fm-7d-scan-paused", true);
    scanShown = 0;

    /* In a zone: no VFO for red, and what the keys that would leave it say */
    last_state.bank_enabled = true;
    scene("zone-1-fm", true);
    noteScene("zone-2-note-vfo", "Cannot go to VFO in zone");
    noteScene("zone-2b-note-fast-copy", "Cannot fast copy in zone");
    noteScene("zone-2c-note-spectrum", "No spectrum view in zone");
    noteScene("zone-2d-note-scan", "Scan TTC Subway: 128 ch");
    noteScene("zone-2e-note-scan-none", "Nothing to scan in zone");
    last_state.settings.redShort = P2_ZONES + 1;
    scene("zone-3-red-zones", true);
    last_state.settings.redShort = P2_SPECTRUM + 1;
    scene("zone-3b-red-spectrum", true);
    last_state.settings.redShort = 0;
    scanShown = 1;
    scene("zone-4-scanning", true);
    scanShown = 0;
    last_state.bank_enabled = false;

    /* Dual-Watch on, then stopped on 462.5625 with a signal there */
    last_state.settings.dwEnabled = 1;
    last_state.settings.dwFreq = 462562500;
    scene("fm-7e-dual-watch", false);
    last_state.watchHz = 462562500;
    dwHold = true;
    fmRxOpen = true;
    last_state.rssi = -70;
    scene("fm-7f-dual-watch-heard", true);
    fmRxOpen = false;
    dwHold = false;
    last_state.watchHz = 0;
    last_state.settings.dwEnabled = 0;
    last_state.settings.dwFreq = 0;
    last_state.rssi = -124;

    /* Spectrum: 1 MHz around 146.520, then zoomed out, then the first
     * sweep not done yet */
    specCenter = 146520000;
    specZoom = SPECTRUM_ZOOM_START;
    /* Earlier sweeps for the waterfall: the strong signal steady, the weak
     * one keyed now and then, a short burst at the left */
    for (int k = 0; k < 24; k++) {
        static ui_state_t u;
        fakeSweep(specCenter, _ui_spectrumStep(specZoom));
        sweep.count = (uint32_t)(k + 1);
        if ((k / 4) % 2 == 0)
            for (int b = 28; b <= 32; b++)
                sweep.rssi[b] = (int16_t)(-118 + (b * 5 % 7));
        if (k >= 6 && k < 9)
            sweep.rssi[12] = -80;
        memset(&u, 0, sizeof(u));
        u.spec_center = specCenter;
#ifdef CONFIG_UI_TALL
        u.spec_marker = SPECTRUM_BINS / 2;
#endif
        u.spec_zoom = specZoom;
        _ui_drawSpectrum(&u);
    }
    fakeSweep(specCenter, _ui_spectrumStep(specZoom));
    sweep.count = 25;
    draw("fm-8-spectrum", SCREEN_SPECTRUM);
    specZoom = SPECTRUM_ZOOM_START + 2;
    fakeSweep(specCenter, _ui_spectrumStep(specZoom));
    draw("fm-8b-spectrum-wide", SCREEN_SPECTRUM);
    specZoom = SPECTRUM_ZOOM_START;
    fakeSweep(specCenter, _ui_spectrumStep(specZoom));
    sweep.count = 25;
    specTyped = "4627";
    draw("fm-8d-spectrum-typing", SCREEN_SPECTRUM);
    specTyped = "";
    memset(&sweep, 0, sizeof(sweep));
    draw("fm-8c-spectrum-sweeping", SCREEN_SPECTRUM);

    /* Broadcast FM: playing a saved station, seeking, typing, and the
     * channel heard instead */
    last_state.settings.bcastPreset[2] = 981;
    bcast.state = BCAST_PLAYING;
    bcast.hz = 98100000;
    bcast.rssi = 52;
    bcast.snr = 11;
    draw("fm-10-radio", SCREEN_BCAST);
    bcast.state = BCAST_SEEKING;
    bcast.hz = 101300000;
    bcast.rssi = 8;
    bcast.snr = 1;
    draw("fm-10b-radio-seeking", SCREEN_BCAST);
    bcast.state = BCAST_PLAYING;
    bcast.hz = 98100000;
    bcast.rssi = 52;
    bcast.snr = 11;
    bcastDigits = "10";
    draw("fm-10c-radio-typing", SCREEN_BCAST);
    bcastDigits = "";
    bcast.channelBusy = true;
    fmRxOpen = true;
    draw("fm-10d-radio-channel", SCREEN_BCAST);
    fmRxOpen = false;
    memset(&bcast, 0, sizeof(bcast));
    last_state.settings.bcastPreset[2] = 0;

    last_state.channel = saved;
    strcpy(last_state.channel.name, savedName);
    last_state.rssi = -85;
}

static void nxdnCallEvent(enum nxdnCallWhat what, uint16_t dst, uint16_t src,
                          uint8_t cipher, bool late, long long at)
{
    struct nxdnEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = NXDN_EV_CALL;
    ev.u.call.what = what;
    ev.u.call.call.ids = (dst != 0);
    ev.u.call.call.group = true;
    ev.u.call.call.dst = dst;
    ev.u.call.call.src = src;
    ev.u.call.call.cipher = cipher;
    ev.u.call.call.ranKnown = true;
    ev.u.call.call.ran = 0;
    ev.u.call.call.lateEntry = late;
    nxdnStatus_onEvent(&ev, at);
}

/** NXDN: listening, a carrier, a call, encrypted, after the calls */
static void nxdnScenes(void)
{
    channel_t saved = last_state.channel;
    char savedName[sizeof(last_state.channel.name)];
    struct nxdnEvent ev;
    struct nxdnLink link;

    strcpy(savedName, last_state.channel.name);
    last_state.channel.mode = OPMODE_NXDN;
    last_state.channel.rx_frequency = 161437500;
    last_state.channel.tx_frequency = 161437500;
    strcpy(last_state.channel.name, "GO14 LSW RTC");
    last_state.channel_index = 89;

    nxdnStatus_reset(161437500);
    last_state.rssi = -127;
    scene("nxdn-1-listening", false);

    memset(&ev, 0, sizeof(ev));
    ev.type = NXDN_EV_LOCK;
    ev.u.lock.locked = true;
    nxdnStatus_onEvent(&ev, now - 20000);
    memset(&link, 0, sizeof(link));
    link.error = 0.07f;
    link.goodFrames = 400;
    link.ranKnown = true;
    nxdnStatus_setLink(&link);
    last_state.rssi = -92;
    scene("nxdn-2-carrier-memory", true);

    nxdnCallEvent(NXDN_CALL_START, 240, 31415, NXDN_CIPHER_NONE, false,
                  now - 7000);
    scene("nxdn-3-call", true);
    busyScene("nxdn-busy", true);
    nxdnStatus_setHold(200);
    scene("nxdn-3c-call-held", true);
    nxdnStatus_setHold(0);
    scene("nxdn-3b-call-vfo", false);
    nxdnCallEvent(NXDN_CALL_END, 240, 31415, NXDN_CIPHER_NONE, false,
                  now - 6000);

    nxdnCallEvent(NXDN_CALL_START, 242, 2001, NXDN_CIPHER_AES, true,
                  now - 2000);
    scene("nxdn-4-encrypted", true);
    nxdnCallEvent(NXDN_CALL_END, 242, 2001, NXDN_CIPHER_AES, true, now - 45000);

    memset(&ev, 0, sizeof(ev));
    ev.type = NXDN_EV_LOCK;
    ev.u.lock.locked = false;
    nxdnStatus_onEvent(&ev, now - 40000);
    scene("nxdn-5-last-heard", true);

    /* Trunked: on OnQ's control channel, then a call followed from it */
    last_state.channel.rx_frequency = 422200000;
    last_state.channel.tx_frequency = 422200000;
    strcpy(last_state.channel.name, "OnQ CNT CC1");
    nxdnStatus_reset(422200000);
    memset(&ev, 0, sizeof(ev));
    ev.type = NXDN_EV_LOCK;
    ev.u.lock.locked = true;
    nxdnStatus_onEvent(&ev, now - 5000);
    link.ran = 1;
    nxdnStatus_setLink(&link);
    nxdnStatus_setTrunk(true, 422200000, 0, 0x0102CA);
    scene("nxdn-6-control", true);
    nxdnStatus_setSearching(true);
    scene("nxdn-6b-searching", true);
    nxdnStatus_setSearching(false);
    nxdnStatus_setTrunk(true, 422425000, 0, 0x0102CA);
    scene("nxdn-6c-roamed", true);
    nxdnStatus_setTrunk(true, 422200000, 0, 0);
    scene("nxdn-6d-no-location", true);
    nxdnStatus_setTrunk(true, 422200000, 0, (1u << 22) | (301u << 12) | 4095);
    scene("nxdn-6e-category", true);
    nxdnStatus_setTrunk(true, 422200000, 0, 0x0102CA);

    nxdnStatus_setTrunk(false, 422237500, 422237500, 0x0102CA);
    nxdnCallEvent(NXDN_CALL_START, 299, 1234, NXDN_CIPHER_NONE, false,
                  now - 3000);
    scene("nxdn-7-followed", true);
    nxdnCallEvent(NXDN_CALL_END, 299, 1234, NXDN_CIPHER_NONE, false,
                  now - 1000);

    /* NXDN96: the mode's name, transmitting; a receive only channel, NO TX
     * with PTT held */
    last_state.channel.rx_frequency = 461125000;
    last_state.channel.tx_frequency = 461125000;
    last_state.channel.rx_only = 0;
    strcpy(last_state.channel.name, "Plant 96");
    last_state.nxdn96 = true;
    nxdnStatus_reset(461125000);
    nxdnStatus_stopCall(now); /* The call before, still shown */
    scene("nxdn-9-96-listening", true);
    scene("nxdn-9b-96-vfo", false);
    pttStatus = true;
    scene("nxdn-9c-96-ptt", true);
    last_state.charge = 100;
    scene("nxdn-9e-96-ptt-full", true);
    last_state.charge = 80;
    last_state.channel.rx_only = 1;
    scene("nxdn-9f-96-rx-only-ptt", true);
    pttStatus = false;
    scene("nxdn-9g-96-rx-only", true);
    last_state.channel.rx_only = 0;
    memset(&ev, 0, sizeof(ev));
    ev.type = NXDN_EV_LOCK;
    ev.u.lock.locked = true;
    nxdnStatus_onEvent(&ev, now - 5000);
    nxdnStatus_setLink(&link);
    nxdnCallEvent(NXDN_CALL_START, 240, 31415, NXDN_CIPHER_NONE, false,
                  now - 3000);
    scene("nxdn-9d-96-call", true);
    nxdnCallEvent(NXDN_CALL_END, 240, 31415, NXDN_CIPHER_NONE, false,
                  now - 1000);
    last_state.nxdn96 = false;

    last_state.channel = saved;
    strcpy(last_state.channel.name, savedName);
    last_state.rssi = -85;
}

static void dpmrCallEvent(enum dpmrCallWhat what, uint32_t called,
                          uint32_t own, bool scrambled, bool late,
                          long long at)
{
    struct dpmrEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = DPMR_EV_CALL;
    ev.u.call.what = what;
    ev.u.call.call.calledKnown = true;
    ev.u.call.call.ownKnown = true;
    ev.u.call.call.codeKnown = true;
    ev.u.call.call.called = called;
    ev.u.call.call.own = own;
    ev.u.call.call.code = 31;
    ev.u.call.call.scrambled = scrambled;
    ev.u.call.call.late = late;
    dpmrStatus_onEvent(&ev, at);
}

/** dPMR: listening, a call to one radio, to a group, scrambled without and
 *  with a wrong key, the recent calls, PTT held */
static void dpmrScenes(void)
{
    const uint32_t one = 1806845, group = 1806892, other = 1806846;
    long long now = getTick();
    channel_t saved = last_state.channel;
    struct dpmrEvent ev;
    struct dpmrLink link;

    last_state.channel.mode = OPMODE_DPMR;
    last_state.channel.rx_frequency = 446103125;
    last_state.channel.tx_frequency = 446103125;
    last_state.channel.rx_only = 1;
    strcpy(last_state.channel.name, "dPMR 1");
    last_state.channel_index = 140;
    dpmrStatus_reset(446103125);
    last_state.rssi = -127;
    scene("dpmr-1-listening", false);
    pttStatus = true;
    scene("dpmr-1b-ptt", false);
    pttStatus = false;
    last_state.settings.dpmrCode = 32;
    scene("dpmr-1c-code-memory", true);
    last_state.settings.dpmrCode = 0;

    /* Not receive only: who is called, transmitting, with IDs of its own */
    last_state.channel.rx_only = 0;
    scene("dpmr-1d-tx-listening", false);
    scene("dpmr-1e-tx-memory", true);
    pttStatus = true;
    scene("dpmr-1f-transmitting", false);
    last_state.settings.dpmrTxTo = one;
    last_state.settings.dpmrTxId = other;
    last_state.settings.dpmrTxCode = 8;
    scene("dpmr-1g-transmitting-memory", true);
    pttStatus = false;
    last_state.settings.dpmrTxTo = 0xF833A6; /* All Call */
    scene("dpmr-1h-all-call", true);
    last_state.settings.dpmrTxTo = 0;
    last_state.settings.dpmrTxId = 0;
    last_state.settings.dpmrTxCode = 0;
    last_state.channel.rx_only = 1;

    last_state.rssi = -95;
    memset(&ev, 0, sizeof(ev));
    ev.type = DPMR_EV_LOCK;
    ev.u.lock.locked = true;
    dpmrStatus_onEvent(&ev, now - 60000);
    memset(&link, 0, sizeof(link));
    link.goodFrames = 50;
    link.error = 0.1f;
    dpmrStatus_setLink(&link);

    dpmrCallEvent(DPMR_CALL_START, other, one, false, false, now - 50000);
    scene("dpmr-2-call", true);
    busyScene("dpmr-busy", true);
    dpmrCallEvent(DPMR_CALL_END, other, one, false, false, now - 45000);
    dpmrCallEvent(DPMR_CALL_START, group, one, false, true, now - 30000);
    scene("dpmr-3-group-late", false);
    dpmrCallEvent(DPMR_CALL_END, group, one, false, true, now - 25000);
    scene("dpmr-4-last-heard", true);

    dpmrCallEvent(DPMR_CALL_START, group, other, true, false, now - 9000);
    dpmrStatus_setKey(DPMR_KEY_NONE);
    scene("dpmr-5-scrambled", true);
    dpmrStatus_setKey(DPMR_KEY_WRONG);
    scene("dpmr-5b-wrong-key", true);
    dpmrStatus_setKey(DPMR_KEY_OK);
    scene("dpmr-5c-descrambled", true);
    dpmrStatus_setKey(DPMR_KEY_NONE);
    dpmrCallEvent(DPMR_CALL_END, group, other, true, false, now - 5000);
    memset(&ev, 0, sizeof(ev));
    ev.type = DPMR_EV_CALL;
    ev.u.call.what = DPMR_CALL_START;
    ev.u.call.call.ownKnown = true;
    ev.u.call.call.own = 0xE00000; /* Not a number that can be dialled */
    ev.u.call.call.otherVocoder = true;
    dpmrStatus_onEvent(&ev, now - 2000);
    ev.u.call.what = DPMR_CALL_END;
    dpmrStatus_onEvent(&ev, now - 1000);
    draw("dpmr-6-recent", SCREEN_DMR_RECENT);

    last_state.channel = saved;
    last_state.rssi = -85;
}

static void p25CallEvent(enum p25CallWhat what, uint32_t dst, uint32_t src,
                         bool encrypted, bool emergency, long long at)
{
    struct p25Event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = P25_EV_CALL;
    ev.nac = 0x293;
    ev.u.call.what = what;
    ev.u.call.call.ids = true;
    ev.u.call.call.dstKnown = true;
    ev.u.call.call.group = true;
    ev.u.call.call.dst = dst;
    ev.u.call.call.src = src;
    ev.u.call.call.nac = 0x293;
    ev.u.call.call.encKnown = true;
    ev.u.call.call.encrypted = encrypted;
    ev.u.call.call.algId = encrypted ? 0x84 : P25_ALG_CLEAR;
    ev.u.call.call.emergency = emergency;
    p25Status_onEvent(&ev, at);
}

/** P25: listening, a carrier, a call, encrypted, a control channel with a
 *  Phase 2 grant, a call followed from it */
/* D-STAR and YSF: listening, a call through a repeater with its message,
 * a YSF call with its DG-ID */
static void dvScenes(void)
{
    long long now = getTick();
    char savedName[sizeof(last_state.channel.name)];
    struct dvStatus dv;

    strcpy(savedName, last_state.channel.name);
    last_state.channel.mode = OPMODE_DSTAR;
    last_state.channel.rx_frequency = 145670000;
    last_state.channel.tx_frequency = 145670000;
    strcpy(last_state.channel.name, "VE3TWR B");
    last_state.channel_index = 130;

    dvStatus_reset(OPMODE_DSTAR, 145670000);
    last_state.rssi = -127;
    scene("dstar-1-listening", false);

    memset(&dv, 0, sizeof(dv));
    dv.mode = OPMODE_DSTAR;
    dv.locked = true;
    dv.call.active = true;
    dv.call.start = now - 9000;
    dv.call.last = now;
    strcpy(dv.call.src, "VE3XYZ/ID51");
    strcpy(dv.call.dst, "CQCQCQ");
    strcpy(dv.call.rpt1, "VE3TWR B");
    strcpy(dv.call.rpt2, "VE3TWR G");
    strcpy(dv.call.text, "Sam in Toronto");
    dvStatus_set(&dv);
    last_state.rssi = -85;
    scene("dstar-2-call", true);
    busyScene("dstar-busy", true);

    dv.call.active = false;
    dv.call.last = now - 40000;
    dvStatus_set(&dv);
    scene("dstar-3-last-heard", false);

    last_state.channel.mode = OPMODE_YSF;
    last_state.channel.rx_frequency = 446500000;
    strcpy(last_state.channel.name, "YSF Simplex");
    memset(&dv, 0, sizeof(dv));
    dv.mode = OPMODE_YSF;
    dv.locked = true;
    dv.call.active = true;
    dv.call.start = now - 4000;
    dv.call.last = now;
    strcpy(dv.call.src, "VA3ABC");
    strcpy(dv.call.dst, "ALL");
    dv.call.dgid = 0;
    dvStatus_set(&dv);
    scene("ysf-1-call", true);

    /* Transmitting in Y, then in S (C62_DV_TX) */
    strcpy(last_state.settings.callsign, "VA3JKZ");
    pttStatus = true;
    scene("ysf-2-tx", true);
    last_state.channel.mode = OPMODE_DSTAR;
    strcpy(last_state.channel.name, "VE3TWR B");
    scene("dstar-4-tx", true);
    memcpy(last_state.settings.dstarRpt, "VE3TWR B", 8);
    scene("dstar-4b-tx-repeater", true);
    memset(last_state.settings.dstarRpt, 0, 8);
    pttStatus = false;

    dvStatus_reset(0, 0);
    last_state.channel.mode = OPMODE_FM;
    strcpy(last_state.channel.name, savedName);
}

static void p25Scenes(void)
{
    channel_t saved = last_state.channel;
    char savedName[sizeof(last_state.channel.name)];
    struct p25Event ev;
    static struct p25Link link;
    static struct p25Trunk trunk;

    strcpy(savedName, last_state.channel.name);
    last_state.channel.mode = OPMODE_P25;
    last_state.channel.rx_frequency = 155475000;
    last_state.channel.tx_frequency = 155475000;
    strcpy(last_state.channel.name, "P25 Simplex");
    last_state.channel_index = 120;

    p25Status_setFilter(false, true);
    p25Status_reset(155475000);
    last_state.rssi = -127;
    scene("p25-1-listening", false);

    memset(&ev, 0, sizeof(ev));
    ev.type = P25_EV_LOCK;
    ev.u.lock.locked = true;
    p25Status_onEvent(&ev, now - 20000);
    memset(&link, 0, sizeof(link));
    link.error = 0.06f;
    link.goodFrames = 300;
    link.nacKnown = true;
    link.nac = 0x293;
    p25Status_setLink(&link);
    last_state.rssi = -90;
    scene("p25-2-carrier-memory", true);

    p25CallEvent(P25_CALL_START, 1201, 1612345, false, false, now - 7000);
    scene("p25-3-call", true);
    busyScene("p25-busy", true);
    scene("p25-3b-call-vfo", false);
    draw("p25-3c-call-typing", SCREEN_VFO_INPUT);
    p25CallEvent(P25_CALL_END, 1201, 1612345, false, false, now - 6000);

    p25CallEvent(P25_CALL_START, 4001, 70012, true, false, now - 2000);
    scene("p25-4-encrypted", true);
    p25CallEvent(P25_CALL_END, 4001, 70012, true, false, now - 45000);

    memset(&ev, 0, sizeof(ev));
    ev.type = P25_EV_LOCK;
    ev.u.lock.locked = false;
    p25Status_onEvent(&ev, now - 40000);
    scene("p25-5-last-heard", true);

    /* Trunked: a control channel with Phase 2 voice channels */
    last_state.channel.rx_frequency = 851012500;
    last_state.channel.tx_frequency = 851012500;
    strcpy(last_state.channel.name, "Site CC");
    p25Status_reset(851012500);
    memset(&ev, 0, sizeof(ev));
    ev.type = P25_EV_LOCK;
    ev.u.lock.locked = true;
    p25Status_onEvent(&ev, now - 5000);
    p25Status_setLink(&link);
    memset(&trunk, 0, sizeof(trunk));
    trunk.ccHz = 851012500;
    trunk.ccSeen = true;
    trunk.siteKnown = true;
    trunk.sysid = 0x3A1;
    trunk.rfss = 1;
    trunk.site = 4;
    p25Status_setTrunk(&trunk, 851012500);
    scene("p25-6-control", false);
    /* Typing a frequency over it: 4 1 0 of 410.3125 */
    inputDigits = 3;
    inputHz = 410000000;
    draw("p25-6b-typing", SCREEN_VFO_INPUT);

    trunk.tdmaSite = true;
    trunk.tdma.grant.group = true;
    trunk.tdma.grant.dst = 2305;
    trunk.tdma.grant.src = 1700042;
    trunk.tdma.hz = 851262500;
    trunk.tdma.slot = 1;
    trunk.tdma.at = now - 500;
    p25Status_setTrunk(&trunk, 851012500);
    scene("p25-7-phase2-grant", true);

    trunk.tdma.at = 0;
    trunk.away = true;
    trunk.trafficHz = 851537500;
    p25Status_setTrunk(&trunk, 851537500);
    p25CallEvent(P25_CALL_START, 2001, 1612001, false, true, now - 3000);
    scene("p25-8-followed-emergency", true);
    p25CallEvent(P25_CALL_END, 2001, 1612001, false, true, now - 1000);

    trunk.trafficHz = 851262500;
    trunk.trafficTdma = true;
    trunk.trafficSlot = 1;
    p25Status_setTrunk(&trunk, 851262500);
    p25CallEvent(P25_CALL_START, 2305, 1700042, false, false, now - 4000);
    scene("p25-9-followed-phase2", true);
    p25CallEvent(P25_CALL_END, 2305, 1700042, false, false, now - 1000);
    trunk.trafficTdma = false;
    trunk.away = false;

    last_state.channel = saved;
    strcpy(last_state.channel.name, savedName);
    last_state.rssi = -85;
}

/** A DMR receiver event at a time */
static void dmrEvent(const struct dmrEvent *ev, long long at)
{
    dmrStatus_onEvent(ev, at);
}

static void dmrCallEvent(enum dmrCallWhat what, uint8_t slot, uint32_t dst,
                         uint32_t src, bool group, bool late, bool enc,
                         long long at)
{
    struct dmrEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = DMR_EV_CALL;
    ev.u.call.what = what;
    ev.u.call.call.slot = slot;
    ev.u.call.call.colourCode = 1;
    ev.u.call.call.ids = (dst != 0);
    ev.u.call.call.group = group;
    ev.u.call.call.dst = dst;
    ev.u.call.call.src = src;
    ev.u.call.call.lateEntry = late;
    ev.u.call.call.encrypted = enc;
    dmrEvent(&ev, at);
}

/**
 * DMR: listening, a repeater idle, a group call, a private call joined
 * late, encrypted, after the calls, and the recent calls.
 */
static void dmrScenes(void)
{
    channel_t saved = last_state.channel;
    char savedName[sizeof(last_state.channel.name)];
    struct dmrEvent ev;

    strcpy(savedName, last_state.channel.name);
    last_state.channel.mode = OPMODE_DMR;
    last_state.channel.rx_frequency = 443850000;
    last_state.channel.tx_frequency = 448850000;
    strcpy(last_state.channel.name, "DMR Rptr");
    last_state.channel_index = 6;

    dmrStatus_reset(443850000);
    last_state.rssi = -127;
    scene("dmr-1-listening", false);

    memset(&ev, 0, sizeof(ev));
    ev.type = DMR_EV_LOCK;
    ev.u.lock.locked = true;
    ev.u.lock.sync = DMR_SYNC_BS;
    dmrEvent(&ev, now - 20000);
    memset(&ev, 0, sizeof(ev));
    ev.type = DMR_EV_DATA;
    ev.u.data.slot = 1;
    ev.u.data.colourCode = 1;
    ev.u.data.dataType = DMR_DT_IDLE;
    dmrEvent(&ev, now - 100);
    dmrStatus_setDemod(0.08f, false, 1200, 3);
    last_state.rssi = -88;
    scene("dmr-2-idle", false);
    scene("dmr-2b-idle-memory", true);
    {
        /* Scanning with the radio's list of calls, the lines moved down */
        uint32_t lo = scanLo, hi = scanHi;
        int shown = scanShown;
        scanLo = 460000000;
        scanHi = 480000000;
        scanShown = 1;
        scene("dmr-2b2-scanning", false);
        scanLo = lo;
        scanHi = hi;
        scanShown = shown;
    }
    last_state.bank_enabled = true;
    scene("zone-1b-dmr", true);
    last_state.bank_enabled = false;
    /* A colour code filter: in the header */
    last_state.settings.dmrColourCode = 2;
    scene("dmr-2c-idle-memory-cc", true);
    last_state.settings.dmrColourCode = 0;

    dmrCallEvent(DMR_CALL_START, 1, 3020, 3021234, true, false, false,
                 now - 14000);
    scene("dmr-3-group-call", false);
    busyScene("dmr-busy", false);
    memset(&ev, 0, sizeof(ev));
    ev.type = DMR_EV_ALIAS;
    ev.u.alias.slot = 1;
    ev.u.alias.text = "VE3XYZ Sam";
    dmrEvent(&ev, now - 1000);
    scene("dmr-3b-talker-alias", false);
    dmrCallEvent(DMR_CALL_END, 1, 3020, 3021234, true, false, false,
                 now - 9000);

    dmrCallEvent(DMR_CALL_START, 2, 3027001, 3029999, false, true, false,
                 now - 5000);
    scene("dmr-4-private-late", true);
    dmrCallEvent(DMR_CALL_END, 2, 3027001, 3029999, false, true, false,
                 now - 4500);

    dmrCallEvent(DMR_CALL_START, 1, 91, 2345678, true, false, true, now - 2000);
    scene("dmr-5-encrypted", false);
    dmrCallEvent(DMR_CALL_END, 1, 91, 2345678, true, false, true, now - 61000);

    scene("dmr-6-last-heard", false);
    draw("dmr-7-recent", SCREEN_DMR_RECENT);

    /* Transmitting: the talkgroup called, as whom, where, for how long */
    pttStatus = true;
    scene("dmr-9-transmitting", true);
    scene("dmr-9b-transmitting-vfo", false);
    pttStatus = false;

    last_state.settings.dmrSlotFilter = 1;
    last_state.settings.dmrColourCode = 2;
    scene("dmr-8-filters", false);
    last_state.settings.dmrSlotFilter = 0;
    last_state.settings.dmrColourCode = 0;

    last_state.channel = saved;
    strcpy(last_state.channel.name, savedName);
    last_state.rssi = -85;
}

/* ---- Menus ---- */

typedef void (*menuDraw)(ui_state_t *ui_state);

static void menu(const char *name, menuDraw fn, uint8_t selected)
{
    static ui_state_t ui;

    snprintf(outPath, sizeof(outPath), "%s/%s.png", outDir, name);
    memset(&ui, 0, sizeof(ui));
    ui.menu_selected = selected;
    fn(&ui);
    gfx_render();
    dumpList();
    printf("%s\n", outPath);
}

/* The call history's pages, as historyModes in ui.c */
uint8_t _ui_historyNeighbour(uint8_t mode, int dir)
{
    static const uint8_t modes[] = { OPMODE_FM, OPMODE_M17, OPMODE_TETRA,
                                     OPMODE_DMR, OPMODE_NXDN };
    const int n = sizeof(modes) / sizeof(modes[0]);
    int m = 0;
    while (m < n && modes[m] != mode)
        m++;
    if (m == n)
        return modes[0];
    return modes[(m + n + dir) % n];
}

/** The calls pages, as TETRA's: FM's, two saved */
static void historyList(ui_state_t *ui_state)
{
    savedCount = 7;
    savedPlaying = false;
    _ui_callListMode(OPMODE_FM);
    _ui_drawTetraRecent(ui_state);
}

/** TETRA's, one playing, with the * and # pages in the title */
static void historyTetra(ui_state_t *ui_state)
{
    savedCount = 7;
    savedPlaying = false;
    _ui_callListMode(OPMODE_TETRA);
    _ui_drawTetraRecent(ui_state);
}

/** M17's: a call in detail */
static void historyM17(ui_state_t *ui_state)
{
    savedCount = 7;
    _ui_callListMode(OPMODE_M17);
    _ui_drawTetraRecentDetail(ui_state);
}

/** DMR's: the call in detail, deleting it */
static void historyDmrDelete(ui_state_t *ui_state)
{
    savedCount = 7;
    _ui_callListMode(OPMODE_DMR);
    ui_state->saved_delete_armed = true;
    _ui_drawTetraRecentDetail(ui_state);
}

/** No mode saving calls */
static void historyNone(ui_state_t *ui_state)
{
    _ui_callListMode(OPMODE_NONE);
    _ui_drawTetraRecent(ui_state);
}

/** FM's: a call in detail */
static void historyFmDetail(ui_state_t *ui_state)
{
    savedCount = 7;
    _ui_callListMode(OPMODE_FM);
    _ui_drawTetraRecentDetail(ui_state);
}

/** Menu > Saved calls */
static void callsMenu(ui_state_t *ui_state)
{
    savedCount = 7;
    _ui_drawCallsMenu(ui_state);
}

/** Menu > Channels, a mode picked: its channels */
static void channelsOfFm(ui_state_t *ui_state)
{
    ui_state->channel_mode = OPMODE_FM + 1;
    _ui_drawMenuChannel(ui_state);
}

static void activityList(ui_state_t *ui_state)
{
    ui_state->activity_sel = 1;
    _ui_drawTetraActivity(ui_state);
}

static void activityDetail(ui_state_t *ui_state)
{
    ui_state->activity_sel = 0;
    _ui_drawTetraActivityDetail(ui_state);
}

static void selfTestParts(ui_state_t *ui_state)
{
    ui_state->selftest_page = SELFTEST_PAGE_PARTS;
    ui_state->selftest_count = (uint8_t)selftest_run(ui_state->selftest_items,
                                                     SELFTEST_ITEMS);
    _ui_drawSelfTest(ui_state);
}

static void selfTestLive(ui_state_t *ui_state)
{
    ui_state->selftest_page = SELFTEST_PAGE_LIVE;
    _ui_drawSelfTest(ui_state);
}

static void selfTestKeys(ui_state_t *ui_state)
{
    ui_state->selftest_page = SELFTEST_PAGE_KEYS;
    ui_state->selftest_keys_seen = KEY_ENTER | KEY_UP | KEY_DOWN | KEY_1 | KEY_2
                                 | KEY_5 | KEY_9 | KEY_HASH | KEY_MONI;
    ui_state->selftest_keys_last = KEY_5;
    _ui_drawSelfTest(ui_state);
}

static void selfTestRegs(ui_state_t *ui_state)
{
    ui_state->selftest_page = SELFTEST_PAGE_REGS;
    ui_state->selftest_scroll = 3;
    _ui_drawSelfTest(ui_state);
}

#ifdef CONFIG_MEMCH_MENU
/** Menu > Channel edit after saving to slot M3 */
static void memorySaved(ui_state_t *ui_state)
{
    ui_state->mem_slot = 2;
    ui_state->mem_status = "Saved to M3";
    _ui_drawSettingsMemory(ui_state);
}

/** The actions of M1, a saved channel, Delete pressed once */
static void memoryActions(ui_state_t *ui_state)
{
    ui_state->mem_slot = 0;
    ui_state->mem_actions = true;
    ui_state->mem_action = 3;
    ui_state->mem_delete_armed = true;
    _ui_drawSettingsMemory(ui_state);
}

/** The form of M1, an FM repeater, on its TX tone */
static void memoryFormFm(ui_state_t *ui_state)
{
    ui_state->mem_slot = 0;
    ui_state->mem_form = true;
    memch_read(0, &ui_state->mem_ch);
    memset(&ui_state->mem_codes, 0, sizeof(ui_state->mem_codes));
    ui_state->mem_row = 7;
    _ui_drawSettingsMemory(ui_state);
}

/** The form of M2, a DMR channel, its talkgroup being typed */
static void memoryFormDmr(ui_state_t *ui_state)
{
    ui_state->mem_slot = 1;
    ui_state->mem_form = true;
    memch_read(1, &ui_state->mem_ch);
    ui_state->mem_codes.rx = 2;
    ui_state->mem_codes.tx = 2;
    ui_state->mem_codes.txTg = 0;
    ui_state->mem_row = 7;
    ui_state->mem_typing = MF_TX_TG;
    strcpy(ui_state->mem_digits, "3020");
    _ui_drawSettingsMemory(ui_state);
}

/** The form of M2 as an NXDN96 channel: its rate, and RX only as on any */
static void memoryFormNxdn96(ui_state_t *ui_state)
{
    ui_state->mem_slot = 1;
    ui_state->mem_form = true;
    memch_read(1, &ui_state->mem_ch);
    ui_state->mem_ch.mode = OPMODE_NXDN;
    ui_state->mem_codes.rx = MEMCH_NXDN96 | 6;
    ui_state->mem_codes.tx = 0;
    ui_state->mem_codes.txTg = 0;
    ui_state->mem_row = 5;
    _ui_drawSettingsMemory(ui_state);
}

/** The form of M2 as a dPMR channel that transmits: its codes, whom it calls */
static void memoryFormDpmr(ui_state_t *ui_state)
{
    ui_state->mem_slot = 1;
    ui_state->mem_form = true;
    memch_read(1, &ui_state->mem_ch);
    ui_state->mem_ch.mode = OPMODE_DPMR;
    ui_state->mem_ch.rx_only = 0;
    ui_state->mem_codes.rx = 6;
    ui_state->mem_codes.tx = 0;
    ui_state->mem_codes.txTg = 1806892;
    ui_state->mem_row = 7;
    _ui_drawSettingsMemory(ui_state);
}

/** The form of a new channel in M3, its RX frequency being typed */
static void memoryFormTyping(ui_state_t *ui_state)
{
    ui_state->mem_slot = 2;
    ui_state->mem_form = true;
    memch_read(0, &ui_state->mem_ch);
    ui_state->mem_ch.name[0] = '\0';
    ui_state->mem_row = 2;
    ui_state->mem_typing = MF_RX;
    strcpy(ui_state->mem_digits, "44600");
    _ui_drawSettingsMemory(ui_state);
}
#endif

/** Settings > Memory, typing the name of M1 */
/** TX tone picker, CTCSS list: 67.0 in use, 88.5 selected */
static void tonePickCtcss(ui_state_t *ui_state)
{
    ui_state->tone_pick_tx = true;
    ui_state->tone_pick_kind = TP_KIND_CTCSS;
    ui_state->tone_pick_list = true;
    ui_state->tone_pick_pos = (uint16_t)_ui_tonePickFind(TP_KIND_CTCSS, "88");
    _ui_drawTonePick(ui_state);
}

/** RX tone picker, DCS inverted list: D754I, the end of the list */
static void tonePickDcs(ui_state_t *ui_state)
{
    ui_state->tone_pick_tx = false;
    ui_state->tone_pick_kind = TP_KIND_DCS_INV;
    ui_state->tone_pick_list = true;
    ui_state->tone_pick_pos = _ui_tonePickCount() - 1;
    _ui_drawTonePick(ui_state);
}

/** TX tone picker: 0 2 typed in the DCS codes */
static void tonePickTyping(ui_state_t *ui_state)
{
    ui_state->tone_pick_tx = true;
    ui_state->tone_pick_kind = TP_KIND_DCS;
    ui_state->tone_pick_list = true;
    strcpy(ui_state->tone_pick_digits, "02");
    ui_state->tone_pick_pos = (uint16_t)_ui_tonePickFind(TP_KIND_DCS, "02");
    _ui_drawTonePick(ui_state);
}

/** TX tone picker first page, the kinds: CTCSS selected, 67.0 in use */
static void tonePickKinds(ui_state_t *ui_state)
{
    ui_state->tone_pick_tx = true;
    ui_state->tone_pick_kind = TP_KIND_CTCSS;
    ui_state->tone_pick_list = false;
    _ui_drawTonePick(ui_state);
}

/** Tone scan: a phase of it, on a GMRS channel */
static struct toneScanResult toneRes;
static const char *toneWhy;
static bool toneChoose;
static const char *toneDigits = "";
static void toneScanView(ui_state_t *ui_state)
{
    ui_state->tone_scan_hz = 462562500;
    ui_state->tone_scan_res = toneRes;
    ui_state->tone_scan_why = toneWhy;
    ui_state->tone_scan_choose = toneChoose;
    strcpy(ui_state->tone_scan_digits, toneDigits);
    _ui_drawToneScan(ui_state);
}

static void toneScanScenes(void)
{
    toneRes = (struct toneScanResult){ TONE_SCAN_WAITING, 0, 0, 0, -118 };
    menu("tone-scan-1-waiting", toneScanView, 0);
    toneDigits = "4627";
    menu("tone-scan-1b-typing", toneScanView, 0);
    toneDigits = "462712500";
    menu("tone-scan-1c-typed", toneScanView, 0);
    toneDigits = "";
    toneRes = (struct toneScanResult){ TONE_SCAN_LISTENING, 0, 0, 38, -87 };
    menu("tone-scan-2-listening", toneScanView, 0);
    toneRes = (struct toneScanResult){ TONE_SCAN_CTCSS, 12, 1003, 0, -87 };
    menu("tone-scan-3-ctcss", toneScanView, 0);
    toneChoose = true;
    menu("tone-scan-3b-choice", toneScanView, 0);
    toneChoose = false;
    toneRes = (struct toneScanResult){ TONE_SCAN_DCS, 0, 0, 0, -101 };
    menu("tone-scan-4-dcs", toneScanView, 0);
    toneRes = (struct toneScanResult){ TONE_SCAN_ODD, 0, 1053, 0, -87 };
    menu("tone-scan-5-odd", toneScanView, 0);
    toneRes = (struct toneScanResult){ TONE_SCAN_NO_TONE, 0, 0, 100, -87 };
    menu("tone-scan-6-no-tone", toneScanView, 0);
    toneRes = (struct toneScanResult){ TONE_SCAN_NO_SIGNAL, 0, 0, 0, -119 };
    menu("tone-scan-7-no-signal", toneScanView, 0);
    toneWhy = "Tone scan: FM only";
    menu("tone-scan-8-not-here", toneScanView, 0);
    toneWhy = NULL;
}

#ifdef CONFIG_MEMCH_MENU
static void memoryNaming(ui_state_t *ui_state)
{
    ui_state->mem_naming = true;
    strcpy(ui_state->new_name, "Home rpt");
    ui_state->input_position = 7;
    ui_state->last_keypress = 0;
    _ui_drawSettingsMemory(ui_state);
}
#endif


#ifdef CHE_RENDER_IMAGE
/*
 * Menu > Channel list on a list built by scripts/chlist.py (a copy of
 * tests/unit/chlist_keys_list.h: DMR, NXDN, TETRA and P25 channels, zones
 * and keys). The platform's flash functions are not there.
 */
#include <stdlib.h>
#include "core/chlist_edit.h"

bool che_isEdited(void)
{
    return true;
}

int che_save(void)
{
    return 0;
}

int che_restore(void)
{
    return 0;
}

void che_restart(void)
{
}

static void chlOpen(void)
{
    static uint8_t *image;

    if (image == NULL) {
        FILE *f = fopen(CHE_RENDER_IMAGE, "rb");
        size_t n;

        image = malloc(0x10000);
        n = f ? fread(image, 1, 0x10000, f) : 0;
        if (f)
            fclose(f);
        chlist_open(image, n);
        che_open();
    }
}

static void chlScene(ui_state_t *ui_state, uint8_t page, uint16_t sel)
{
    chlOpen();
    ui_state->chl.page = page;
    ui_state->chl.sel = sel;
    _ui_drawChlist(ui_state);
}

/** A page of the channels of a mode, on its n-th channel */
static void chlModeScene(ui_state_t *ui_state, uint8_t mode, uint16_t pos)
{
    int ch;

    chlOpen();
    ui_state->chl.mode = mode;
    ui_state->chl.pos = pos;
    ch = _ui_chlViewAt(CHL_LIST, mode, pos);
    chlScene(ui_state, CHL_LIST, (uint16_t)(ch < 0 ? 0 : ch));
}

static void chlModes(ui_state_t *ui_state)
{
    ui_state->chl.top = 3;
    chlScene(ui_state, CHL_MODES, 0);
}

/** The modes' last rows, the list's own actions */
static void chlModesActions(ui_state_t *ui_state)
{
    ui_state->chl.top = 10;
    ui_state->chl.armed = true;
    chlScene(ui_state, CHL_MODES, 0);
}

static void chlList(ui_state_t *ui_state)
{
    chlModeScene(ui_state, OPMODE_NXDN, 1);
}

static void chlListDirty(ui_state_t *ui_state)
{
    chlOpen();
    che_setName(1, "Fire Dispatch 2");
    chlModeScene(ui_state, OPMODE_DMR, 1);
}

static void chlActions(ui_state_t *ui_state)
{
    ui_state->chl.action = CHA_DELETE;
    ui_state->chl.armed = true;
    chlScene(ui_state, CHL_ACTIONS, 3);
}

static void chlFormFm(ui_state_t *ui_state)
{
    chlOpen();
    che_edit(0)->mode = OPMODE_FM;
    che_edit(0)->rxTone = 0x80 | 12;
    ui_state->chl.row = 4;
    chlScene(ui_state, CHL_FORM, 0);
}

static void chlFormDmr(ui_state_t *ui_state)
{
    ui_state->chl.row = 4;
    chlScene(ui_state, CHL_FORM, 1);
}

static void chlFormNxdn(ui_state_t *ui_state)
{
    ui_state->chl.row = 3;
    chlScene(ui_state, CHL_FORM, 3);
}

static void chlFormNxdn96(ui_state_t *ui_state)
{
    chlOpen();
    che_edit(4)->flags |= CHLIST_NXDN96;
    ui_state->chl.row = 4;
    chlScene(ui_state, CHL_FORM, 4);
}

static void chlFormDpmr(ui_state_t *ui_state)
{
    chlOpen();
    che_edit(4)->mode = OPMODE_DPMR;
    che_edit(4)->flags = CHLIST_RX_ONLY | CHLIST_DPMR_TX;
    che_edit(4)->rxTone = 8;
    che_edit(4)->toneFlags = 1806892 & 0xFF;
    che_edit(4)->spare = 1806892 >> 8;
    ui_state->chl.row = 5;
    chlScene(ui_state, CHL_FORM, 4);
}

static void chlFormP25Typing(ui_state_t *ui_state)
{
    ui_state->chl.row = 5;
    ui_state->chl.typing = CF_TG;
    strcpy(ui_state->chl.digits, "37270");
    chlScene(ui_state, CHL_FORM, 8);
}

static void chlFormTetra(ui_state_t *ui_state)
{
    ui_state->chl.row = 3;
    chlScene(ui_state, CHL_FORM, 7);
}

static void chlName(ui_state_t *ui_state)
{
    ui_state->chl.text = CT_NAME;
    strcpy(ui_state->chl.buf, "GO Barrie");
    ui_state->input_position = 8;
    ui_state->last_keypress = 0;
    chlScene(ui_state, CHL_TEXT, 3);
}

static void chlKeyText(ui_state_t *ui_state)
{
    ui_state->chl.text = CT_KEY;
    strcpy(ui_state->chl.buf,
           "0123456789abcdef0123456789abcdef0123456789abcdef01234");
    chlScene(ui_state, CHL_TEXT, 8);
}

/** A channel in two zones, the Zones row selected */
static void chlFormZones(ui_state_t *ui_state)
{
    chlOpen();
    che_setZone(2, 1, true);
    ui_state->chl.row = 9;
    chlScene(ui_state, CHL_FORM, 2);
}

static void chlZoneTick(ui_state_t *ui_state)
{
    chlOpen();
    che_zoneAdd("Toronto Transit");
    che_setZone(2, 1, true);
    ui_state->chl.tick = 1;
    chlScene(ui_state, CHL_ZTICK, 2);
}

static void chlZones(ui_state_t *ui_state)
{
    chlOpen();
    ui_state->chl.zone = 1;
    chlScene(ui_state, CHL_ZONES, 0);
}

/** New zone and the list's actions */
static void chlZonesActions(ui_state_t *ui_state)
{
    chlOpen();
    ui_state->chl.zone = (uint16_t)(che_zoneCount() + 1);
    chlScene(ui_state, CHL_ZONES, 0);
}

static void chlZoneActions(ui_state_t *ui_state)
{
    ui_state->chl.zone = 0;
    chlScene(ui_state, CHL_ZONE_ACTIONS, 0);
}

/** The channels in GO, one of them to be taken out */
static void chlZoneChannels(ui_state_t *ui_state)
{
    chlOpen();
    ui_state->chl.zone = 0;
    ui_state->chl.pos = 1;
    ui_state->chl.armed = true;
    ui_state->chl.status = "Green again: remove";
    chlScene(ui_state, CHL_ZCHAN, (uint16_t)_ui_chlViewAt(CHL_ZCHAN, 0, 1));
}

/** The channels that can be put in GO */
static void chlZoneAdd(ui_state_t *ui_state)
{
    chlOpen();
    ui_state->chl.zone = 0;
    ui_state->chl.pos = 2;
    chlScene(ui_state, CHL_ZADD, (uint16_t)_ui_chlViewAt(CHL_ZADD, 0, 2));
}

/** The list's one contact (NXDN Yard) and some DMR ones, as added */
static void chlContactsOpen(void)
{
    static bool done;

    chlOpen();
    if (!done) {
        done = true;
        che_contactInsert(91, "Worldwide");
        che_contactInsert(3020, "Ontario");
        che_contactInsert(31665, "Toronto Transit Commission");
        che_contactInsert(9, "Local");
        che_contactInsert(1234567, "Eric");
        che_tetraInsert(101012, false, "Wheel Trans");
        che_tetraInsert(101011, false, "Transit Control");
        che_tetraInsert(5398, true, "Dispatch");
    }
}

static void chlContactsScene(ui_state_t *ui_state, uint16_t sel)
{
    chlContactsOpen();
    ui_state->chl.ckind = CHE_CT_DMR;
    ui_state->chl.cpos = sel;
    chlScene(ui_state, CHL_CONTACTS, 0);
}

static void chlContacts(ui_state_t *ui_state)
{
    chlContactsScene(ui_state, 2);
}

/** New contact */
static void chlContactsNew(ui_state_t *ui_state)
{
    chlContactsOpen();
    chlContactsScene(ui_state, (uint16_t)che_contactKindCount(CHE_CT_DMR));
}

/** The kinds, then the list's actions */
static void chlContactKinds(ui_state_t *ui_state)
{
    chlContactsOpen();
    ui_state->chl.ctop = 1;
    chlScene(ui_state, CHL_KINDS, 0);
}

static void chlContactsGssi(ui_state_t *ui_state)
{
    chlContactsOpen();
    ui_state->chl.ckind = CHE_CT_GSSI;
    ui_state->chl.cpos = 0;
    chlScene(ui_state, CHL_CONTACTS, 0);
}

static void chlContactIssi(ui_state_t *ui_state)
{
    chlContactsOpen();
    ui_state->chl.row = 2;
    ui_state->chl.contact = (uint16_t)che_contactKindAt(CHE_CT_ISSI, 0);
    chlScene(ui_state, CHL_CONTACT, 0);
}

static void chlContactForm(ui_state_t *ui_state)
{
    chlContactsOpen();
    ui_state->chl.row = CC_ID;
    ui_state->chl.contact = 3;
    chlScene(ui_state, CHL_CONTACT, 0);
}

static void chlContactTyping(ui_state_t *ui_state)
{
    chlContactsOpen();
    ui_state->chl.row = CC_ID;
    ui_state->chl.contact = 3;
    ui_state->chl.typing = CC_ID + 1;
    strcpy(ui_state->chl.digits, "3166");
    chlScene(ui_state, CHL_CONTACT, 0);
}

static void chlContactDelete(ui_state_t *ui_state)
{
    chlContactsOpen();
    ui_state->chl.row = 2;
    ui_state->chl.armed = true;
    ui_state->chl.contact = 3;
    chlScene(ui_state, CHL_CONTACT, 0);
}

/** The NXDN name: renamed, not deleted or given another ID */
static void chlContactNxdn(ui_state_t *ui_state)
{
    chlContactsOpen();
    ui_state->chl.row = 0;
    ui_state->chl.contact = (uint16_t)che_contactFind(CHLIST_NXDN_NAME | 100);
    chlScene(ui_state, CHL_CONTACT, 0);
}

static void chlContactName(ui_state_t *ui_state)
{
    chlContactsOpen();
    ui_state->chl.text = CT_CONTACT;
    strcpy(ui_state->chl.buf, "Toronto Transit Commission");
    ui_state->chl.contact = 3;
    ui_state->input_position = 8;
    ui_state->last_keypress = 0;
    chlScene(ui_state, CHL_TEXT, 0);
}

#ifdef CONFIG_MIC_TEST
extern void _ui_micTestReset(void);

static void micQuiet(ui_state_t *ui_state)
{
    _ui_micTestReset();
    micLevelStub = 3;
    _ui_drawMicTest(ui_state);
}

static void micGood(ui_state_t *ui_state)
{
    _ui_micTestReset();
    micLevelStub = 14;
    _ui_drawMicTest(ui_state);
}

static void micLoud(ui_state_t *ui_state)
{
    _ui_micTestReset();
    micLevelStub = 90;
    _ui_drawMicTest(ui_state);
}
#endif

static void chlProgram(ui_state_t *ui_state)
{
    _ui_drawMenuProgram(ui_state);
}

static void chlExit(ui_state_t *ui_state)
{
    chlScene(ui_state, CHL_EXIT, 0);
}

static void chlSaving(ui_state_t *ui_state)
{
    chlScene(ui_state, CHL_SAVING, 0);
}

static void chlDone(ui_state_t *ui_state)
{
    chlScene(ui_state, CHL_DONE, 0);
}
#endif

/**
 * Side key shortcuts: ui.c covers the screen in black (_ui_drawDarkOverlay)
 * and draws them on top
 */
static void macroMenu(ui_state_t *ui_state)
{
    gfx_clearScreen();
    _ui_drawMacroMenu(ui_state);
}

/**
 * The menu and the settings pages, with the default settings (the values
 * after the first power on).
 */
void _ui_drawKeyMap(ui_state_t *ui_state);

/* As ui.c's, for the choices drawn here */
uint8_t _ui_radioChoiceNow(uint8_t item)
{
    /* Offset: 5 MHz, the fifth standard shift */
    return (item == R_OFFSET) ? 5 : 0;
}

/* As ui.c's: the standard shifts and the choice of your own */
const freq_t offset_presets[] = { 0, 100000, 600000, 1600000, 1700000,
                                  5000000, 7600000 };
const char *const offset_hints[] = { "simplex", "10 m", "2 m", "1.25 m",
                                     "6 m US", "70 cm US", "70 cm EU" };
const uint8_t n_offset_presets = 7;

uint8_t _ui_radioChoices(uint8_t item)
{
    if (item == R_MIC_GAIN)
        return 2 * MIC_GAIN_MAX + 1;
    return (item == R_OFFSET) ? (uint8_t)(n_offset_presets + 1) : 6;
}

const uint16_t tx_timeouts[] = { 30, 60, 120, 180, 300 };
const uint8_t n_tx_timeouts = 5;

/* Transmit > Offset's list open, 7.6 MHz under the cursor */
static void pickerOffset(ui_state_t *ui)
{
    uint8_t row = 0;
    while (row < 30 && _ui_radioItemAt(SETTINGS_RADIO, row) != R_OFFSET)
        row++;
    ui->menu_selected = row;
    ui->picker = true;
    ui->picker_sel = 6;
    _ui_drawSettingsRadio(ui);
}

/* Transmit > Mic gain's list open */
static void pickerMicGain(ui_state_t *ui)
{
    uint8_t row = 0;
    while (row < 30 && _ui_radioItemAt(SETTINGS_RADIO, row) != R_MIC_GAIN)
        row++;
    ui->menu_selected = row;
    ui->picker = true;
    ui->picker_sel = 6;
    _ui_drawSettingsRadio(ui);
}

/* Sound > Boot sound's picker open, Arpeggio under the cursor */
#ifdef CONFIG_STARTUP_SOUND
static void pickerBootSound(ui_state_t *ui)
{
    /* The row of the boot sound in the Sound group */
    uint8_t row = 0;
    while (row < 30 && _ui_radioItemAt(SETTINGS_RADIO, row) != R_BOOT_SOUND)
        row++;
    ui->menu_selected = row;
    ui->picker = true;
    ui->picker_sel = 1;
    _ui_drawSettingsRadio(ui);
}
#endif

static void menuScenes(void)
{
    state.settings = default_settings;
    last_state.settings = default_settings;
    state.channel = last_state.channel;
    last_state.v_bat = 7600;
    state.step_index = last_state.step_index = 5; /* 12.5 kHz, as at start */

    menu("menu-01-top", _ui_drawMenuTop, 0);
    menu("menu-01b-channels", _ui_drawMenuChannel, 0);
    menu("history-1-fm", historyList, 0);
    menu("history-2-fm-detail", historyFmDetail, 0);
    menu("history-4-tetra", historyTetra, 0);
    menu("history-5-m17-detail", historyM17, 0);
    menu("history-6-dmr-delete", historyDmrDelete, 0);
    menu("history-7-none", historyNone, 0);
    _ui_callListMode(OPMODE_TETRA);
    menu("history-3-saved-calls", callsMenu, 0);
    menu("menu-01c-channels-analog", channelsOfFm, 0);
    menu("menu-02-tools", _ui_drawMenuTools, 0);
    menu("menu-02b-tools-end", _ui_drawMenuTools, TL_NUM - 1);
    menu("menu-03-settings", _ui_drawMenuSettings, 0);
    menu("menu-04-display", _ui_drawSettingsDisplay, 0);
    /* The display dimmed after 15 s, the dim timer selected */
    last_state.settings.dimTimer = TIMER_15S;
    menu("menu-04b-display-dim", _ui_drawSettingsDisplay, D_DIM_TIMER);
    last_state.settings.dimTimer = TIMER_OFF;
    menu("menu-05-radio", _ui_drawSettingsRadio, 0);
#ifdef CONFIG_DMR_RX
    /* The modes' rows, DMR turned off and selected */
    last_state.settings.modesOff = 1u << OPMODE_DMR;
    menu("menu-05b-radio-modes", _ui_drawSettingsRadio, R_MODE_DMR - 2);
    last_state.settings.modesOff = 0;
#endif
#ifdef CONFIG_SCAN
    /* Range scan from 462.5500 to 462.7250, Dual-Watch on 146.5200 */
    last_state.settings.scanRangeLo = 462550000;
    last_state.settings.scanRangeHi = 462725000;
    last_state.settings.scanRangeStep = 12; /* 3.125 kHz */
    last_state.settings.dwEnabled = 1;
    last_state.settings.dwFreq = 146520000;
    menu("menu-05c-radio-scan", _ui_drawSettingsRadio, R_SCAN_LO - 2);
    last_state.settings.scanRangeLo = 0;
    last_state.settings.scanRangeHi = 0;
    last_state.settings.scanRangeStep = 0;
    last_state.settings.dwEnabled = 0;
    last_state.settings.dwFreq = 0;
#endif
    /* The settings groups, a choice picker and the key map */
    {
        extern uint8_t _ui_radioGroup;
        static const char *groupNames[] = { "general", "sound", "keys",
                                            "transmit", "scan" };
        for (uint8_t g = 0; g < RG_COUNT; g++) {
            char n[40];
            _ui_radioGroup = g;
            snprintf(n, sizeof(n), "menu-08-%u-%s", g, groupNames[g]);
            menu(n, _ui_drawSettingsRadio, 0);
        }
        _ui_radioGroup = RG_SOUND;
#ifdef CONFIG_STARTUP_SOUND
        menu("menu-08p-boot-sound-picker", pickerBootSound, 1);
#endif
        _ui_radioGroup = RG_TRANSMIT;
        menu("menu-08o-offset-picker", pickerOffset, 1);
        menu("menu-08g-mic-gain", pickerMicGain, 1);
        _ui_radioGroup = RG_KEYS;
        menu("menu-08k-key-map", _ui_drawKeyMap, 0);
        _ui_radioGroup = RG_GENERAL;
    }
    menu("menu-06-m17", _ui_drawSettingsM17, 0);
    /* FM settings on a repeater channel with a tone */
    channel_t before = last_state.channel;
    last_state.channel.mode = OPMODE_FM;
    last_state.channel.bandwidth = BW_12_5;
    last_state.channel.power = 2500;
    last_state.channel.fm.txToneEn = 1;
    last_state.channel.fm.rxToneEn = 0;
    menu("menu-07-fm", _ui_drawSettingsFM, 0);
    menu("menu-07b-fm-end", _ui_drawSettingsFM, settings_fm_num - 1);
    menu("menu-07p-p25", _ui_drawSettingsP25, 0);
    /* Long names and values: the value goes smaller, they never overlap */
    last_state.settings.rogerBeep = 8;
    last_state.settings.talkPermit = 1;
    menu("menu-07h-fm-roger", _ui_drawSettingsFM, 7);
    last_state.settings.rogerBeep = 0;
    last_state.settings.talkPermit = 0;
    last_state.channel.rxDcs = 1;
    last_state.channel.rxDcsInv = 1;
    last_state.channel.fm.rxTone = 103;
    last_state.channel.fm.rxToneEn = 1;
    menu("menu-07c-fm-dcs", _ui_drawSettingsFM, 5);
    menu("menu-07g2-tone-pick-kinds", tonePickKinds, 0);
    menu("menu-07h-tone-pick", tonePickCtcss, 0);
    menu("menu-07i-tone-pick-dcs", tonePickDcs, 0);
    menu("menu-07j-tone-pick-typing", tonePickTyping, 0);
    menu("menu-07k-fm-tone-scan", _ui_drawSettingsFM, FM_TONE_SCAN);
    toneScanScenes();
    last_state.channel = before;
    menu("menu-08-accessibility", _ui_drawSettingsAccessibility, 0);
    menu("menu-08b-tetra", _ui_drawSettingsTetra, 0);
    /* The last rows: the list scrolls; the cell line parts, one hidden */
    last_state.settings.tetraCellHide = 0x02;
    menu("menu-08c-tetra-cell-rows", _ui_drawSettingsTetra, 12);
    last_state.settings.tetraCellHide = 0;
    last_state.settings.tetraCellHide = 0x08;
    menu("menu-08d-tetra-cell-mnc", _ui_drawSettingsTetra, 12);
    last_state.settings.tetraCellHide = 0;
#ifdef CONFIG_MEMCH_MENU
    menu("menu-07e-memory", _ui_drawSettingsMemory, 0);
    menu("menu-07f-memory-save", memorySaved, 1);
    menu("menu-07f2-memory-actions", memoryActions, 0);
    menu("menu-07f3-memory-form-fm", memoryFormFm, 0);
    menu("menu-07f4-memory-form-dmr", memoryFormDmr, 0);
    menu("menu-07f4b-memory-form-nxdn96", memoryFormNxdn96, 0);
    menu("menu-07f4c-memory-form-dpmr", memoryFormDpmr, 0);
    menu("menu-07f5-memory-form-typing", memoryFormTyping, 0);
    menu("menu-07g-memory-name", memoryNaming, 0);
#endif
#ifdef CHE_RENDER_IMAGE
    menu("menu-07m0-chlist-modes", chlModes, 0);
    menu("menu-07m1-chlist-modes-actions", chlModesActions, 0);
    menu("menu-07m-chlist", chlList, 0);
    menu("menu-07m2-chlist-edited", chlListDirty, 0);
    menu("menu-07m3-chlist-actions", chlActions, 0);
    menu("menu-07m4-chlist-form-fm", chlFormFm, 0);
    menu("menu-07m5-chlist-form-dmr", chlFormDmr, 0);
    menu("menu-07m6-chlist-form-nxdn", chlFormNxdn, 0);
    menu("menu-07m6b-chlist-form-nxdn96", chlFormNxdn96, 0);
    menu("menu-07m6c-chlist-form-dpmr", chlFormDpmr, 0);
    menu("menu-07m7-chlist-form-p25", chlFormP25Typing, 0);
    menu("menu-07m8-chlist-form-tetra", chlFormTetra, 0);
    menu("menu-07m9-chlist-name", chlName, 0);
    menu("menu-07ma-chlist-key", chlKeyText, 0);
    menu("menu-07mg-chlist-form-zones", chlFormZones, 0);
    menu("menu-07mh-chlist-zone-tick", chlZoneTick, 0);
    menu("menu-07mb-chlist-zones", chlZones, 0);
    menu("menu-07mi-chlist-zones-actions", chlZonesActions, 0);
    menu("menu-07mc-chlist-zone-actions", chlZoneActions, 0);
    menu("menu-07mj-chlist-zone-channels", chlZoneChannels, 0);
    menu("menu-07mk-chlist-zone-add", chlZoneAdd, 0);
    menu("menu-07ml-program", chlProgram, 1);
#ifdef CONFIG_MIC_TEST
    menu("menu-14a-mic-quiet", micQuiet, 0);
    menu("menu-14b-mic-good", micGood, 0);
    menu("menu-14c-mic-loud", micLoud, 0);
#endif
    menu("menu-07mm-chlist-contacts", chlContacts, 0);
    menu("menu-07mn-chlist-contacts-new", chlContactsNew, 0);
    menu("menu-07mt-chlist-contact-kinds", chlContactKinds, 0);
    menu("menu-07mu-chlist-contacts-gssi", chlContactsGssi, 0);
    menu("menu-07mv-chlist-contact-issi", chlContactIssi, 0);
    menu("menu-07mo-chlist-contact", chlContactForm, 0);
    menu("menu-07mp-chlist-contact-typing", chlContactTyping, 0);
    menu("menu-07mq-chlist-contact-delete", chlContactDelete, 0);
    menu("menu-07mr-chlist-contact-nxdn", chlContactNxdn, 0);
    menu("menu-07ms-chlist-contact-name", chlContactName, 0);
    menu("menu-07md-chlist-exit", chlExit, 0);
    menu("menu-07me-chlist-saving", chlSaving, 0);
    menu("menu-07mf-chlist-done", chlDone, 0);
#endif
    menu("menu-08c-dmr", _ui_drawSettingsDmr, 0);
    menu("menu-08d-nxdn", _ui_drawSettingsNxdn, 0);
    last_state.nxdn96 = true;
    menu("menu-08e-nxdn96", _ui_drawSettingsNxdn, 0);
    last_state.nxdn96 = false;
    menu("menu-08f-dpmr", _ui_drawSettingsDpmr, 0);
    last_state.settings.dpmrCode = 32;
    last_state.settings.dpmrTxTo = 1806892;
    menu("menu-08f2-dpmr-code", _ui_drawSettingsDpmr, 2);
    last_state.settings.dpmrTxTo = 0;
    last_state.settings.dpmrCode = 0;
    menu("menu-09-reset", _ui_drawSettingsReset2Defaults, 0);
    menu("menu-09m-activity", activityList, 0);
    menu("menu-09n-activity-detail", activityDetail, 0);
    menu("menu-10-info", _ui_drawMenuInfo, 0);
    menu("menu-10b-selftest-parts", selfTestParts, 0);
    menu("menu-10c-selftest-live", selfTestLive, 0);
    menu("menu-10d-selftest-keys", selfTestKeys, 0);
    menu("menu-10e-selftest-regs", selfTestRegs, 0);
    menu("menu-11-about", _ui_drawMenuAbout, 0);
    menu("menu-12-shortcuts", macroMenu, 0);

    /* The same in FM, where the tone, width and squelch keys work */
    channel_t saved = last_state.channel;
    last_state.channel.mode = OPMODE_FM;
    last_state.channel.bandwidth = BW_12_5;
    last_state.channel.power = 5000;
    last_state.channel.fm.txToneEn = 1;
    last_state.channel.fm.rxToneEn = 1;
    last_state.channel.fm.txTone = 0; /* the only tone of this file */
    menu("menu-12b-shortcuts-fm", macroMenu, 0);

    /* D-STAR: the mode name and, with transmit, the power */
    last_state.channel.mode = OPMODE_DSTAR;
    menu("menu-12c-shortcuts-dstar", macroMenu, 0);
    /* DMR: the colour code sent on 2-/+3, the timeslot on 4 */
    last_state.channel.mode = OPMODE_DMR;
    last_state.settings.dmrTxCc = 4;
    menu("menu-12d-shortcuts-dmr", macroMenu, 0);
    last_state.settings.dmrTxCc = 0;
    last_state.channel = saved;
}

/**
 * The locked screen with each talkgroup filter of the list selected, as #
 * steps through them.
 */
static void filterScenes(void)
{
    char name[64];

    tetra.call = false;
    for (size_t i = 0; i < tetraIds_filterCount(); i++) {
        int n = snprintf(name, sizeof(name), "filter%02zu-", i);
        for (const char *c = tetraIds_filterName(i); *c != '\0' && n < 60; c++)
            name[n++] = (*c == ' ' || *c == '/') ? '_' : *c;
        name[n] = '\0';
        scene(name, false);
        tetraIds_stepFilter(1);
    }
}

#ifdef CPS_BUILTIN_LIST
/**
 * Memory mode on every channel of the built-in list, as it shows right
 * after selecting the channel: TETRA still searching for the cell.
 */
static void channelScenes(void)
{
    channel_t ch;
    char name[64];

    memset(&tetra, 0, sizeof(tetra));
    last_state.rssi = -127;

    for (uint16_t i = 0; cps_readChannel(&ch, i) == 0; i++) {
        last_state.channel = ch;
        last_state.channel_index = i;

        /* File name from the channel name, e.g. ch001-CN_Tower_1 */
        int n = snprintf(name, sizeof(name), "ch%03u-", i + 1);
        for (const char *c = ch.name; *c != '\0' && n < 60; c++)
            name[n++] = (*c == ' ' || *c == '/') ? '_' : *c;
        name[n] = '\0';
        scene(name, true);
    }
}
#endif

/**
 * Fast copy from a digital mode, reading on the frequency found: nothing
 * yet, then the code, talkgroup and talking radio
 */
static void fastCopyReadScenes(void)
{
    /* DMR: searching the band for the other radio, then still nothing */
    memset(&fastCopy, 0, sizeof(fastCopy));
    fastCopyReadOn = false;
    fastCopy.state = FAST_COPY_FREQ;
    fastCopy.mode = OPMODE_DMR;
    fastCopy.sweepHz = 452375000;
    fastCopy.lo = 400000000;
    fastCopy.hi = 480000000;
    fastCopy.bestRssi = -104;
    fastCopy.bestHz = 459025000;
    fastCopy.percent = 37;
    draw("dmr-8-fast-copy-search", SCREEN_FAST_COPY);
    fastCopy.timedOut = true;
    draw("dmr-8b-fast-copy-search-none", SCREEN_FAST_COPY);
    fastCopy.timedOut = false;
    fastCopy.fine = true;
    fastCopy.bestRssi = -38;
    fastCopy.bestHz = 462700000;
    fastCopy.percent = 100;
    fastCopy.sweepHz = 462690000;
    draw("dmr-8c-fast-copy-narrowing", SCREEN_FAST_COPY);

    memset(&fastCopy, 0, sizeof(fastCopy));
    fastCopyReadOn = true;

    fastCopyReadMode = OPMODE_DMR;
    fastCopyReadHz = 446081250;
    dmrStatus_reset(fastCopyReadHz);
    fastCopyTryN = 2;
    fastCopyTryOf = 5;
    draw("dmr-9-fast-copy-reading", SCREEN_FAST_COPY);
    fastCopyTryOf = 0;
    dmrCallEvent(DMR_CALL_START, 1, 3020, 3021234, true, false, false,
                 now - 1000);
    /* Two votes for CC 1: not sure yet */
    fastCopyCc = (struct fcCcResult){ true, false, 1, 2, 0, false };
    draw("dmr-9c-fast-copy-cc-unsure", SCREEN_FAST_COPY);
    fastCopyCc = (struct fcCcResult){ true, true, 1, 5, 0, false };
    draw("dmr-9b-fast-copy-read", SCREEN_FAST_COPY);
    memset(&fastCopyCc, 0, sizeof(fastCopyCc));
    dmrCallEvent(DMR_CALL_END, 1, 3020, 3021234, true, false, false, now);

    fastCopyReadMode = OPMODE_NXDN;
    fastCopyReadHz = 160440000;
    nxdnStatus_reset(fastCopyReadHz);
    nxdnCallEvent(NXDN_CALL_START, 100, 625, NXDN_CIPHER_NONE, false,
                  now - 1000);
    draw("nxdn-8-fast-copy-read", SCREEN_FAST_COPY);
    nxdnCallEvent(NXDN_CALL_END, 100, 625, NXDN_CIPHER_NONE, false, now);

    fastCopyReadMode = OPMODE_P25;
    fastCopyReadHz = 410212500;
    p25Status_reset(fastCopyReadHz);
    p25CallEvent(P25_CALL_START, 102, 1612345, false, false, now - 1000);
    draw("p25-10-fast-copy-read", SCREEN_FAST_COPY);
    p25CallEvent(P25_CALL_END, 102, 1612345, false, false, now);

    fastCopyReadOn = false;
}

#ifdef CHE_RENDER_IMAGE
/** An NXDN list channel with a scrambler key: listening (a padlock), and
 *  transmitting, in the clear. After menuScenes(): it opens a channel list */
static void keyedTxScenes(void)
{
    channel_t saved = last_state.channel;

    chlOpen();
    last_state.channel.mode = OPMODE_NXDN;
    last_state.channel.rx_frequency = 422475000;
    last_state.channel.tx_frequency = 422475000;
    last_state.channel.rx_only = 0;
    strcpy(last_state.channel.name, "OnQ Site");
    scene("nxdn-10-keyed", true);
    pttStatus = true;
    scene("nxdn-10b-keyed-transmitting", true);
    pttStatus = false;
    last_state.channel = saved;
}
#endif

int main(int argc, char *argv[])
{
    unsigned mcc = 235, mnc = 78;
    unsigned long group = 9001, talker = 320026;
    int opt;

    while ((opt = getopt(argc, argv, "n:s:t:")) != -1) {
        switch (opt) {
            case 'n':
                if (sscanf(optarg, "%u-%u", &mcc, &mnc) != 2) {
                    fprintf(stderr, "-n: expected MCC-MNC, e.g. 235-78\n");
                    return 2;
                }
                break;
            case 't':
                if (sscanf(optarg, "%lu-%lu", &group, &talker) != 2) {
                    fprintf(stderr,
                            "-t: expected GSSI-ISSI, e.g. 9001-320026\n");
                    return 2;
                }
                break;
            case 's':
                scale = atoi(optarg);
                if (scale < 1 || scale > 16) {
                    fprintf(stderr, "-s: scale from 1 to 16\n");
                    return 2;
                }
                break;
            default:
                fprintf(stderr,
                        "usage: %s [-n MCC-MNC] [-t GSSI-ISSI] [-s scale] "
                        "output_dir\n",
                        argv[0]);
                return 2;
        }
    }
    if (optind != argc - 1) {
        fprintf(stderr,
                "usage: %s [-n MCC-MNC] [-t GSSI-ISSI] [-s scale] "
                "output_dir\n",
                argv[0]);
        return 2;
    }
    outDir = argv[optind];

    gfx_init();
    _ui_calculateLayout(&layout);

    /* Default settings: battery as a percentage */
    memset(&last_state, 0, sizeof(last_state));
    last_state.charge = 80;
    last_state.volume = 180;
    last_state.settings.showBatteryIcon = false;

    draw("boot-1-splash", SCREEN_SPLASH);
    tetraScenes(mcc, mnc, (uint32_t)group, (uint32_t)talker);
    fmScenes();
    m17Scenes();
    dmrScenes();
    nxdnScenes();
    dpmrScenes();
    p25Scenes();
    dvScenes();
    fastCopyReadScenes();
    menuScenes();
#ifdef CHE_RENDER_IMAGE
    keyedTxScenes();
#endif
    if (tetraIds_filterCount() > 1)
        filterScenes();
#ifdef CPS_BUILTIN_LIST
    channelScenes();
#endif
    return 0;
}
