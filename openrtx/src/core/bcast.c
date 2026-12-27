/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/bcast.h"
#include "interfaces/radio.h"

#ifdef CONFIG_BCAST_FM

#ifdef CONFIG_BCAST_AM
const struct bcastBand bcastBands[BCAST_BANDS] = {
    { "FM", BCAST_MIN_HZ, BCAST_MAX_HZ, BCAST_STEP_HZ, false, 0 },
    /* Medium wave: the Americas, then the rest of the world with long wave */
    { "AM 10k", 530000, 1710000, 10000, true, 0 },
    { "AM 9k", 153000, 1602000, 9000, true, 0 },
    { "Short wave", 2300000, 26100000, 5000, true, 0 },
#ifdef CONFIG_BCAST_SSB
    { "LSB", 500000, 30000000, 100, true, -1 },
    { "USB", 500000, 30000000, 100, true, 1 },
#endif
};

uint8_t bcast_bands(void)
{
#ifdef CONFIG_BCAST_SSB
    if (!radio_bcastSsb())
        return BCAST_BAND_LSB;
#endif
    return BCAST_BANDS;
}

static volatile uint8_t bandNow;

void bcast_setBand(uint8_t band)
{
    bandNow = (band < bcast_bands()) ? band : 0;
}

uint8_t bcast_band(void)
{
    return bandNow;
}

uint32_t bcast_clamp(uint32_t hz)
{
    const struct bcastBand *b = &bcastBands[bandNow];
    if (hz <= b->lo)
        return b->lo;
    if (hz >= b->hi)
        return b->hi;
    /* AM stations are not all on the grid: to 1 kHz */
    const uint32_t grid = b->side ? 10 : b->am ? 1000 : b->step;
    return b->lo + (hz - b->lo + grid / 2) / grid * grid;
}

uint32_t bcast_step(uint32_t hz, int dir)
{
    const struct bcastBand *b = &bcastBands[bandNow];
    if (hz < b->lo || hz > b->hi)
        return b->lo;
    /* Off the grid: to the next of its steps */
    const uint32_t off = (hz - b->lo) % b->step;
    if (dir > 0) {
        hz += b->step - off;
        return (hz > b->hi) ? b->lo : hz;
    }
    const uint32_t down = (off != 0) ? off : b->step;
    return (hz < b->lo + down) ? b->hi : hz - down;
}
#endif

/* Asked by the UI */
static volatile bool requested;
static volatile uint32_t wantHz;
static volatile int8_t seekDir;  /* 0: no seek asked */
static volatile uint8_t tuneSeq; /* Changes on each tune or seek asked */

/* The rtx thread's state */
static bool powered;
static bool muted;
static uint8_t doneSeq;
static uint32_t seekFrom;
static long long since; /* Last retune while seeking, last poll */
static struct bcastStatus status;

void bcast_start(uint32_t hz)
{
    wantHz = bcast_clamp(hz);
    seekDir = 0;
    tuneSeq++;
    requested = true;
}

void bcast_tune(uint32_t hz)
{
    wantHz = bcast_clamp(hz);
    seekDir = 0;
    tuneSeq++;
}

void bcast_seek(int dir)
{
    seekDir = (dir > 0) ? 1 : -1;
    tuneSeq++;
}

void bcast_stop(void)
{
    requested = false;
}

void bcast_halt(void)
{
    requested = false;
    if (powered) {
        radio_bcastPower(0);
        powered = false;
    }
    status.state = BCAST_OFF;
}

bool bcast_requested(void)
{
    return requested;
}

bool bcast_playing(void)
{
    return requested && powered && !muted;
}

void bcast_get(struct bcastStatus *out)
{
    *out = status;
    if (!requested)
        out->state = BCAST_OFF;
}

static void prepare(void)
{
#ifdef CONFIG_BCAST_SSB
    static int8_t last;
    const int8_t side = bcastBands[bandNow].side;
    radio_bcastSide(side);
    /* The chip's patch takes a few seconds, all of them in the next call */
    if (side != 0 && (last == 0 || !powered))
        status.state = BCAST_STARTING;
    last = side;
#endif
}

static void setMute(bool mute)
{
    if (mute != muted) {
        radio_bcastMute(mute);
        muted = mute;
    }
}

/** A station here: strong enough, clean enough, and on its frequency */
static bool isStation(void)
{
    bool railed;
    radio_bcastSignal(&status.rssi, &status.snr, &railed);
    return !railed && status.rssi >= BCAST_SEEK_RSSI
        && status.snr >= BCAST_SEEK_SNR;
}

bool bcast_update(bool channelOpen, bool transmitting, long long now)
{
    if (!requested) {
        if (powered) {
            radio_bcastPower(0);
            powered = false;
            status.state = BCAST_OFF;
        }
        return false;
    }

    if (!powered) {
        /* About 0.3 s the first time: the chip's start-up */
        status.hz = wantHz;
        prepare();
        radio_bcastPower(status.hz);
        powered = true;
        muted = false;
        doneSeq = tuneSeq;
        status.state = BCAST_PLAYING;
        since = now;
    }

    /* A new tune or seek from the UI */
    if (doneSeq != tuneSeq) {
        doneSeq = tuneSeq;
        if (seekDir != 0) {
            status.state = BCAST_SEEKING;
            seekFrom = status.hz;
            status.hz = bcast_step(status.hz, seekDir);
        } else {
            status.hz = wantHz;
        }
        prepare();
        radio_bcastTune(status.hz);
        if (seekDir == 0)
            status.state = BCAST_PLAYING;
        since = now;
    }

    if (status.state == BCAST_SEEKING && now - since >= BCAST_SEEK_SETTLE_MS) {
        if (isStation() || status.hz == seekFrom) {
            /* Found, or round the whole band */
            status.state = BCAST_PLAYING;
            seekDir = 0;
            wantHz = status.hz;
        } else {
            status.hz = bcast_step(status.hz, seekDir);
            radio_bcastTune(status.hz);
        }
        since = now;
    } else if (status.state == BCAST_PLAYING && now - since >= BCAST_POLL_MS) {
        isStation();
        since = now;
    }

    /* The channel comes first; nothing while seeking */
    status.channelBusy = channelOpen || transmitting;
    setMute(status.channelBusy || status.state == BCAST_SEEKING);
    return !status.channelBusy;
}

#endif /* CONFIG_BCAST_FM */
