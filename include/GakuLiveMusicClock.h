// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>
#include "GakuPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GAKU_SERVICE_LIVE_MUSIC_CLOCK "gakuaudio.live-music-clock/v1"
#define GAKU_LIVE_MUSIC_CLOCK_VERSION 1u

#define GAKU_LIVE_MUSIC_UNITY_TIMELINE 1u
#define GAKU_LIVE_MUSIC_CRI 2u

typedef struct GakuLiveMusicClockObservationV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    uint32_t source;
    uint32_t playing;
    uint64_t sourceId;        /* Opaque identity within the reported source kind. */
    double positionSeconds;  /* Music clip time, or CRI elapsed audio time. */
    double timelineSeconds;  /* Live master time for UNITY_TIMELINE, zero for CRI. */
} GakuLiveMusicClockObservationV1;

typedef struct GakuLiveMusicClockServiceV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    void* context;
    /* Synchronous and Unity main-thread only. Set abiVersion and structSize on
       output. GAKU_OK provides a current sample. GAKU_E_UNAVAILABLE means no
       supported active source could be sampled, including off the main thread. */
    GakuStatus (*observe)(void* context, GakuLiveMusicClockObservationV1* output);
    /* Same threading and output rules. The caller supplies the current CRI
       playback ID from its game binding. Time is elapsed within that playback,
       so add any cue seek offset maintained by the caller. */
    GakuStatus (*observeCriPlayback)(void* context, uint32_t playbackId,
        GakuLiveMusicClockObservationV1* output);
} GakuLiveMusicClockServiceV1;

#ifdef __cplusplus
}
#endif
