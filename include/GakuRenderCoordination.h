// SPDX-License-Identifier: MIT
//
// GakuLoader Public Plugin SDK
// See the applicable MIT license notice.

#ifndef GAKU_RENDER_COORDINATION_H
#define GAKU_RENDER_COORDINATION_H

#include "GakuCamera.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GAKU_SERVICE_RENDER_COORDINATION "gakuloader.render-coordination"
#define GAKU_RENDER_COORDINATION_VERSION 1u

/* Experimental contract (GakuLoader-API 0.1.0 Developer Preview).
   Coordinates camera roles, shared SRP camera/Cinemachine observation hooks,
   and finalized Base View snapshots across plugins without colliding detours. */

typedef enum GakuCameraRole {
    GAKU_CAMERA_ROLE_UNKNOWN           = 0u,
    GAKU_CAMERA_ROLE_NORMAL_MAIN       = 1u,
    GAKU_CAMERA_ROLE_XR_EYE_LEFT       = 2u,
    GAKU_CAMERA_ROLE_XR_EYE_RIGHT      = 3u,
    GAKU_CAMERA_ROLE_OFFSCREEN_CAPTURE = 4u,
    GAKU_CAMERA_ROLE_UI_OVERLAY        = 5u,
} GakuCameraRole;

typedef enum GakuRenderCoordCapabilityFlags {
    GAKU_RENDER_COORD_CAP_NONE                = 0u,
    GAKU_RENDER_COORD_CAP_CAMERA_ROLES        = 1u << 0, /* registerCameraRole / getCameraRole */
    GAKU_RENDER_COORD_CAP_CAMERA_EVENTS       = 1u << 1, /* BeginCameraRendering / EndCameraRendering multicast */
    GAKU_RENDER_COORD_CAP_PUSH_STATE          = 1u << 2, /* CinemachineBrain::PushStateToUnityCamera observer */
    GAKU_RENDER_COORD_CAP_EFFECTIVE_BASE_VIEW = 1u << 3, /* getEffectiveBaseView & PushState snapshot */
} GakuRenderCoordCapabilityFlags;

typedef struct GakuRenderCoordinationCallbacksV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    const char* observerId; /* Diagnostic identifier, copied immediately; may be NULL */
    void* userData;
    /* Unity main thread, deduplicated once per camera before Unity's original
       BeginCameraRendering runs. */
    void (GAKU_CALL *onBeginCameraPre)(void* userData, void* camera, uint32_t cameraRole);
    /* Unity main thread, deduplicated once per camera after Unity's original
       BeginCameraRendering and Base Camera Authority enforcement have run. */
    void (GAKU_CALL *onBeginCameraPost)(void* userData, void* camera, uint32_t cameraRole);
    /* Unity main thread, after Unity's original EndCameraRendering runs. */
    void (GAKU_CALL *onEndCameraPost)(void* userData, void* camera, uint32_t cameraRole);
    /* Unity main thread, inside CinemachineBrain::PushStateToUnityCamera after
       Base Camera Authority applies DesiredState and before the original
       PushStateToUnityCamera runs. `effectiveBaseView` is non-NULL when valid. */
    void (GAKU_CALL *onBeforePushCameraState)(void* userData, void* brain, void* cameraState,
                                              const GakuCameraStateV1* effectiveBaseView);
    /* Unity main thread, immediately after original PushStateToUnityCamera. */
    void (GAKU_CALL *onAfterPushCameraState)(void* userData, void* brain, void* outputCamera);
} GakuRenderCoordinationCallbacksV1;

typedef struct GakuRenderCoordinationServiceV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    void* context;
    uint32_t (GAKU_CALL *getCapabilities)(void* context);
    GakuStatus (GAKU_CALL *registerCameraRole)(void* context, void* camera, uint32_t cameraRole);
    GakuStatus (GAKU_CALL *unregisterCameraRole)(void* context, void* camera);
    uint32_t (GAKU_CALL *getCameraRole)(void* context, void* camera);
    GakuStatus (GAKU_CALL *registerObserver)(void* context,
                                           const GakuRenderCoordinationCallbacksV1* callbacks);
    GakuStatus (GAKU_CALL *unregisterObserver)(void* context);
    /* Must run on Unity main thread (else GAKU_E_CAMERA_WRONG_THREAD).
       Populates `outState` with the finalized Base View (Active Camera Authority
       DesiredState overlaid onto live camera state, or live camera state if unowned). */
    GakuStatus (GAKU_CALL *getEffectiveBaseView)(void* context, void* camera, uint32_t outputSize,
                                                GakuCameraStateV1* outState);
} GakuRenderCoordinationServiceV1;

#ifdef __cplusplus
}
#endif

#endif /* GAKU_RENDER_COORDINATION_H */
