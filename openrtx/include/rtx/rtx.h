/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RTX_H
#define RTX_H

#include "core/datatypes.h"
#include <stdint.h>
#include "core/cps.h"
#include <pthread.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    uint8_t opMode;         /**< Operating mode (FM, DMR, ...) */

    uint8_t bandwidth : 2,  /**< Channel bandwidth             */
            txDisable : 1,  /**< Disable TX operation          */
            scan      : 1,  /**< Scan enabled                  */
            opStatus  : 2,  /**< Operating status (OFF, ...)   */
            am        : 1,  /**< FM mode: AM demodulation      */
            _padding  : 1;  /**< Padding to 8 bits             */

    freq_t rxFrequency;     /**< RX frequency, in Hz           */
    freq_t txFrequency;     /**< TX frequency, in Hz           */

    uint32_t txPower;       /**< TX power, in mW               */
    uint8_t  sqlLevel;      /**< Squelch opening level         */

    uint16_t rxToneEn : 1,  /**< RX CTC/DCS tone enable        */
             rxTone   : 15; /**< RX CTC/DCS tone               */

    uint16_t txToneEn : 1,  /**< TX CTC/DCS tone enable        */
             txTone   : 15; /**< TX CTC/DCS tone               */

    bool     toneEn;

#ifdef CONFIG_SIDES
    /** FM: what the second receiver is on, 0 Hz for nothing */
    struct {
        freq_t  hz;
        uint8_t bandwidth;
        uint8_t sqlLevel;
        bool    am;
        uint16_t rxToneEn : 1,
                 rxTone   : 15;
    } second;
#endif

#ifdef CONFIG_FOX_HUNT
    uint8_t fox; /**< Fox hunt: see state_t */
#endif

    uint8_t  can      : 4,  /**< M17 Channel Access Number     */
             canRxEn  : 1,  /**< M17 Check CAN on RX           */
             _unused  : 3;

    char     source_address[10];       /**< M17 call source address    */
    char     destination_address[10];  /**< M17 call routing address   */
    bool     invertRxPhase;            /**< M17 RX phase inversion     */
    bool     lsfOk;                    /**  M17 LSF is valid           */
    char     M17_dst[10];              /**  M17 LSF destination        */
    char     M17_src[10];              /**  M17 LSF source             */
    char     M17_link[10];             /**  M17 LSF traffic originator */
    char     M17_refl[10];             /**  M17 LSF reflector module   */
    char     M17_meta_text[53];        /**< M17 Meta Text              */
}
rtxStatus_t;

/**
 * \enum bandwidth Enumeration type defining the current rtx bandwidth.
 */
enum bandwidth
{
    BW_12_5 = 0,    /**< 12.5kHz bandwidth */
    BW_25   = 1     /**< 25kHz bandwidth   */
};

/**
 * \enum opmode Enumeration type defining the current rtx operating mode.
 */
enum opmode
{
    OPMODE_NONE = 0,        /**< No opMode selected */
    OPMODE_FM   = 1,        /**< Analog FM          */
    OPMODE_DMR  = 2,        /**< DMR                */
    OPMODE_M17  = 3,        /**< M17                */
    OPMODE_TETRA = 4,       /**< TETRA (receive)    */
    OPMODE_NXDN = 5,        /**< NXDN48 and NXDN96  */
    OPMODE_P25  = 6,        /**< P25 Phase 1 (receive) */
    OPMODE_DSTAR = 7,       /**< D-STAR (receive)   */
    OPMODE_YSF  = 8,        /**< Yaesu System Fusion (receive) */
    OPMODE_DPMR = 9         /**< dPMR               */
};

/**
 * \enum opstatus Enumeration type defining the current rtx operating status.
 */
enum opstatus
{
    OFF = 0,        /**< OFF          */
    RX  = 1,        /**< Receiving    */
    TX  = 2         /**< Transmitting */
};


/** Whether a mode needs the extra memory where there
 * is one (CONFIG_EXTRA_RAM, platform_extraRam()) */
static inline bool rtx_needsExtraRam(uint8_t mode)
{
#if defined(CONFIG_M17) && defined(PLATFORM_RT950)
    if (mode == OPMODE_M17)
        return true; /* Codec2 alone is 40 kB */
#endif
    return mode == OPMODE_NXDN || mode == OPMODE_P25 || mode == OPMODE_DSTAR
        || mode == OPMODE_YSF || mode == OPMODE_DPMR;
}

/**
 * Initialise rtx stage.
 * @param m: pointer to the mutex protecting the shared configuration data
 * structure.
 */
void rtx_init(pthread_mutex_t *m);

/**
 * Shut down rtx stage
 */
void rtx_terminate();

/**
 * Post a new RTX configuration on the internal message queue. Data structure
 * \b must be protected by the same mutex whose pointer has been passed as a
 * parameter to rtx_init(). This driver only copies its content into the internal
 * data structure, eventual garbage collection has to be performed by caller.
 * @param cfg: pointer to a structure containing the new RTX configuration.
 */
void rtx_configure(const rtxStatus_t *cfg);

/**
 * Obtain a copy of the RTX driver's internal status data structure.
 * @return copy of the RTX driver's internal status data structure.
 */
rtxStatus_t rtx_getCurrentStatus();

/**
 * \brief Transmit Off (Settings) or the TX timeout: no transmitting now.
 * Called by the modes on every pass, it also times the transmission and
 * sets state.txTimedOut when PTT is held past Transmit > TX timeout.
 *
 * @param transmitting: the mode is transmitting now.
 * @return true if the mode must not transmit.
 */
bool rtx_txBlocked(bool transmitting);

/**
 * \brief Transmit > Busy lockout (core/busy_lockout.h), called by the modes
 * that transmit on every pass in which they are not blocked otherwise. Sets
 * state.txBusy while PTT is refused.
 *
 * @param keyed: PTT or VOX asks for a transmission allowed here.
 * @param transmitting: the mode is transmitting now.
 * @param busy: the channel is in use.
 * @return true if the mode must not transmit.
 */
bool rtx_busyLockout(bool keyed, bool transmitting, bool busy);

/**
 * High-level code is in charge of calling this function periodically, since it
 * contains all the RTX management functionalities.
 */
void rtx_task();

/**
 * Get current RSSI in dBm.
 * @return RSSI value in dBm.
 */
rssi_t rtx_getRssi();

/**
 * Get current status of the RX squelch. This function is thread-safe and can
 * be called also from threads other than the one running the RTX task.
 * @return true if RX squelch is open.
 */
bool rtx_rxSquelchOpen();

#ifdef CONFIG_SIDES
/**
 * The second receiver.
 * @param rssi: its RSSI, dBm; may be NULL.
 * @return true if its squelch is open.
 */
bool rtx_secondOpen(rssi_t *rssi);
#endif

#ifdef __cplusplus
}
#endif

#endif /* RTX_H */
