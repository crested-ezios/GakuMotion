// SPDX-License-Identifier: MIT
#pragma once
#include "GakuPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GAKU_MOTION_CAMERA_RENDER_OBSERVER_SERVICE "gakumotion.camera-render-observer/v1"
#define GAKU_MOTION_CAMERA_OBSERVER_VERSION 1u

enum GakuMotionCameraEvent {
    GAKU_MOTION_CAMERA_TRANSFORM_WRITTEN = 0u,
    GAKU_MOTION_CAMERA_LENS_WRITTEN = 1u,
    GAKU_MOTION_CAMERA_BEGIN_RENDER = 2u,
};

typedef void (*GakuMotionCameraObserverFn)(void* user, uint32_t kind, void* object);

// Render observers use managed camera identities and are called on the Unity
// main thread after BeginCameraRendering, while the handoff is held.
typedef struct GakuMotionCameraObserverV1 {
    uint32_t abiVersion, structSize;
    uint32_t (*nativeAbi)();
    GakuStatus (*subscribe)(GakuMotionCameraObserverFn callback, void* user);
    GakuStatus (*unsubscribe)(GakuMotionCameraObserverFn callback, void* user);
    GakuStatus (*setTargets)(void* user, void* transform, void* camera);
} GakuMotionCameraObserverV1;

#ifdef __cplusplus
}
#endif
