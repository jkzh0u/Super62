/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The speech of a DMR call sent from the RT-950 Pro (make DMR_TX=1): none
 * yet, every voice burst is silence. There is no live microphone while the
 * DAC modulates. Speech recorded beforehand would come from
 * dmrTxVoice_burst(), three AMBE+2 frames a burst.
 */

#include "protocols/DMR/DmrTxVoice.h"

bool dmrTxVoice_start(void)
{
    return false;
}

void dmrTxVoice_stop(void)
{
}

bool dmrTxVoice_burst(uint8_t *speech, const uint8_t *key,
                      const uint8_t *aesKey, uint32_t mi, unsigned pos,
                      uint8_t bp, const uint8_t *hbp, uint8_t hbpLen)
{
    (void)speech;
    (void)key;
    (void)aesKey;
    (void)mi;
    (void)pos;
    (void)bp;
    (void)hbp;
    (void)hbpLen;
    return false;
}

void dmrTxVoice_finish(const uint16_t *tones, size_t n)
{
    (void)tones;
    (void)n;
}

bool dmrTxVoice_drained(void)
{
    return true;
}

void dmrTxVoice_stats(uint32_t *frames, uint32_t *underruns,
                      uint32_t *encodeUs)
{
    *frames = *underruns = *encodeUs = 0;
}

void dmrTxVoice_micLevel(uint32_t *peak, uint32_t *rms, uint32_t *gain)
{
    *peak = *rms = *gain = 0;
}
