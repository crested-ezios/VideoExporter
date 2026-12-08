// SPDX-License-Identifier: MIT
//
// GakuLoader Public Plugin SDK
// See the applicable MIT license notice.

#ifndef GAKU_CAMERA_H
#define GAKU_CAMERA_H

#include "GakuPlugin.h"
#include <stdint.h>

#ifndef GAKU_CALL
#if defined(_WIN32) && !defined(_WIN64) && !defined(__x86_64__)
#define GAKU_CALL __cdecl
#else
#define GAKU_CALL
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define GAKU_SERVICE_CAMERA "gakuloader.camera"
#define GAKU_CAMERA_VERSION 1u

/* Camera-domain error extensions (base GakuStatus codes -1..-8 live in GakuPlugin.h).
   GAKU_E_CONFLICT (-5) remains reserved for active-owner / resource-mask conflicts. */
#define GAKU_E_CAMERA_WRONG_THREAD ((GakuStatus)-1001) /* Caller is not on the Unity main thread */
#define GAKU_E_CAMERA_STALE_LEASE  ((GakuStatus)-1002) /* Expired, revoked, or mismatched leaseId */
#define GAKU_E_CAMERA_PENDING_BUSY ((GakuStatus)-1003) /* Another handoff transaction is already pending */
#define GAKU_E_CAMERA_NO_PROVIDER  ((GakuStatus)-1004) /* Provider unavailable or lacks release callback */

typedef enum GakuCameraResourceFlags {
    GAKU_CAMERA_RES_NONE        = 0u,
    GAKU_CAMERA_RES_POSE        = 1u << 0, /* Transform world position & rotation */
    GAKU_CAMERA_RES_LENS        = 1u << 1, /* FOV, orthographic/size, near/far clip */
    GAKU_CAMERA_RES_FOCUS       = 1u << 2, /* DoF / VLDOF suppression or override */
    GAKU_CAMERA_RES_CINEMACHINE = 1u << 3, /* Cinemachine VCam / Brain suppression */
} GakuCameraResourceFlags;

typedef enum GakuCameraStateFlags {
    GAKU_CAMERA_STATE_ORTHOGRAPHIC = 1u << 0,
    GAKU_CAMERA_STATE_HAS_CLIP     = 1u << 1, /* nearClipPlane / farClipPlane valid */
} GakuCameraStateFlags;

/* Snapshot / write payload for a Unity Camera + Transform.
   Coordinate & unit conventions:
   - position[3]: Unity world-space left-handed meters (x, y, z; +Y up, +Z forward)
   - rotation[4]: Unity world-space unit quaternion (x, y, z, w)
   - fov: vertical field of view in degrees (1.0 .. 179.0)
   - orthographicSize: half-height in world meters (> 0) when GAKU_CAMERA_STATE_ORTHOGRAPHIC is set
   - nearClipPlane / farClipPlane: world clip distances in meters (> 0, far > near) when
     GAKU_CAMERA_STATE_HAS_CLIP is set; values <= 0 leave the clip plane unchanged on write */
typedef struct GakuCameraStateV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    float position[3];
    float rotation[4];
    float fov;
    float orthographicSize;
    float nearClipPlane;
    float farClipPlane;
    uint32_t stateFlags;    /* GakuCameraStateFlags */
    uint32_t reserved;
    uint32_t reserved2;     /* explicit tail padding to 8-byte alignment (64 bytes) */
} GakuCameraStateV1;

/* Low-level Unity camera access service.
   Read operations are open to any plugin on the Unity main thread and leave
   `outState` untouched on failure. `outputSize` must be >= sizeof(GakuCameraStateV1).
   Write operations enforce Authority Leases: passing leaseId=0 succeeds when
   no active Authority Lease owns the requested resources on `camera`, and
   returns GAKU_E_CONFLICT when an Authority Lease guards them. Non-zero
   `leaseId` must match the live active lease (else GAKU_E_CAMERA_STALE_LEASE). */
typedef struct GakuCameraServiceV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    void* context;
    uint32_t (GAKU_CALL *isReady)(void* context);
    GakuStatus (GAKU_CALL *getMainCamera)(void* context, void** outCamera);
    uint32_t (GAKU_CALL *isCameraAlive)(void* context, void* camera);
    GakuStatus (GAKU_CALL *getTransform)(void* context, void* camera, void** outTransform);
    GakuStatus (GAKU_CALL *readState)(void* context, void* camera, uint32_t outputSize,
                                      GakuCameraStateV1* outState);
    GakuStatus (GAKU_CALL *writeState)(void* context, void* camera, const GakuCameraStateV1* state,
                                       uint32_t resourceMask, uint64_t leaseId);
} GakuCameraServiceV1;

#ifdef __cplusplus
}
#endif

#endif /* GAKU_CAMERA_H */
