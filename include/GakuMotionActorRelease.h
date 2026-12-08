#pragma once
#include "GakuPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GAKU_MOTION_ACTOR_RELEASE_SERVICE "gakumotion.actor-release/v1"
#define GAKU_MOTION_ACTOR_RELEASE_VERSION 1u

typedef struct GakuMotionActorReleaseServiceV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    /* Release secondary physics, body/face/gaze bindings, and track/slot
       ownership for a single actor identified by (sceneHandle, actorInstanceId)
       before the caller destroys or mutates that actor. Unity main thread only.
       Returns:
         GAKU_OK            - actor released cleanly (or was not bound).
         GAKU_E_INVALID_ARGUMENT - zero handle/instance or unknown flags.
         GAKU_E_CONFLICT    - motion is actively Playing or off Unity main thread.
         GAKU_E_INTERNAL    - restoration/physics release failed; abort mutation.
         GAKU_E_UNAVAILABLE - plugin not initialized or already shut down. */
    GakuStatus (*releaseActor)(int32_t sceneHandle, int32_t actorInstanceId, uint32_t flags);
} GakuMotionActorReleaseServiceV1;

#ifdef __cplusplus
}
#endif
