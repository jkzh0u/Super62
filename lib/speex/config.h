/*
 * Speex for the voice prompts, narrowband only: the decoder on the radio, in
 * fixed point and in memory that the caller gives; the coder on a computer
 * (scripts/rt950/mkprompts.c).
 */
#ifndef SPEEX_CONFIG_H
#define SPEEX_CONFIG_H

#define VAR_ARRAYS
#define DISABLE_WIDEBAND
#define EXPORT

#ifdef __arm__
#define FIXED_POINT
#define DISABLE_ENCODER
#define DISABLE_VBR
#define OS_SUPPORT_CUSTOM
#else
#define FLOATING_POINT
#endif

#endif
