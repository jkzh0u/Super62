/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_DPMR_H
#define OPMODE_DPMR_H

#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "rtx/OpMode.hpp"

/**
 * dPMR mode (dPMR446, Mode 1 and Mode 2, conventional): demodulates
 * the radio's flat FM discriminator output (4FSK, 2400 symbols/s, as NXDN48)
 * and decodes who calls whom (DpmrLink.h), for the UI (DpmrStatus.h), and
 * plays the speech when built with CONFIG_DMR_VOICE (AMBE+2, as NXDN's).
 * Scrambled speech only with the key entered for the channel (DpmrVoice.h).
 * Transmits clear AMBE+2 speech in the transmit build (C62_DPMR_TX).
 *
 * Needs a 48 kHz RX audio input and a radio driver that sets up a flat
 * receive path for OPMODE_DPMR, as for DMR.
 */
class OpMode_DPMR : public OpMode
{
public:
    OpMode_DPMR();
    ~OpMode_DPMR();

    virtual void enable() override;
    virtual void disable() override;
    virtual void update(rtxStatus_t *const status, const bool newCfg) override;

    virtual opmode getID() override
    {
        return OPMODE_DPMR;
    }

    virtual bool rxSquelchOpen() override
    {
        return false;
    }

private:
    void reset();
    void startSampling();
    void stopSampling();

    bool startRx;
    bool startTx;
    unsigned dataErrors; // Consecutive failed reads of the sample stream
    size_t settle;       // Samples still to drop after a start
    uint32_t freq;       // Frequency received, Hz
    pathId basebandPath;
    streamId basebandId;
};

#endif /* OPMODE_DPMR_H */
