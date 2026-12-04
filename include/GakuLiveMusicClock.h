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

#define GAKU_SERVICE_LIVE_MUSIC_SOURCE "gakuaudio.live-music-source/v1"
#define GAKU_LIVE_MUSIC_SOURCE_VERSION 1u
#define GAKU_LIVE_MUSIC_PCM_F32 1u
#define GAKU_LIVE_MUSIC_UNITYFS 2u

typedef struct GakuLiveMusicSourceV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    uint32_t format;
    uint32_t unityLoadType;
    uint32_t sampleRate;
    uint32_t channels;
    uint32_t sampleFrames;
    uint32_t loop;
    double timelineStartSeconds;
    double timelineEndSeconds;
    double clipStartSeconds; /* Clip-local time at timelineStartSeconds. */
    double clipRate;         /* Clip-local seconds per Live master second. */
    char clipNameUtf8[128];
} GakuLiveMusicSourceV1;

typedef GakuStatus (*GakuLiveMusicSourceReceiverV1)(void* userData,
    const GakuLiveMusicSourceV1* source, const void* bytes, uint32_t byteCount);

typedef struct GakuLiveMusicSourceServiceV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    void* context;
    /* Unity main thread only. Call once before starting capture. The receiver
       must copy anything it needs. Bytes are interleaved float PCM or the
       decoded source AssetBundle for a compressed/streamed AudioClip. */
    GakuStatus (*capture)(void* context, GakuLiveMusicSourceReceiverV1 receive,
        void* userData, char* error, uint32_t errorCapacity);
} GakuLiveMusicSourceServiceV1;

#ifdef __cplusplus
}
#endif
