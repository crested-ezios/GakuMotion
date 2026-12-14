// SPDX-License-Identifier: MIT
//
// GakuLoader Public Plugin SDK
// See the applicable MIT license notice.

#ifndef GAKU_SHADOW_PASS_H
#define GAKU_SHADOW_PASS_H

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

/* Shared observer/bypass service for VL.Rendering.DrawActorShadowPass::AddRenderPasses.
   Plugins observe or request pass bypass without acquiring competing exclusive MinHooks.
   ABI v2 adds `bypassed` to `onAfterAddRenderPasses` and guarantees unconditional LIFO
   after-cleanup for observers whose `onBeforeAddRenderPasses` ran (even when bypassed). */
#define GAKU_SERVICE_SHADOW_PASS "gakuloader.shadow-pass"
#define GAKU_SHADOW_PASS_VERSION 2u

typedef struct GakuShadowPassCallbacksV2 {
    uint32_t abiVersion; /* GAKU_SHADOW_PASS_VERSION */
    uint32_t structSize; /* sizeof(GakuShadowPassCallbacksV2) */
    void* userData;
    /* Invoked on the render/main thread before forwarding to the original AddRenderPasses.
       `outBypass` is shared across all observers in the pass (initialized to 0 before the
       first observer); once an observer sets `*outBypass = 1`, subsequent before-observers
       observe `*outBypass != 0` and may skip mutating render data. */
    void (GAKU_CALL *onBeforeAddRenderPasses)(
        void* userData,
        void* passSelf,
        void* renderer,
        void* renderingData,
        uint8_t* outBypass);
    /* Invoked unconditionally in reverse registration order for every observer whose
       onBeforeAddRenderPasses ran (even when `bypassed != 0`), so any observer that mutated
       `renderingData` or camera anchors restores them with the exact same `renderingData`. */
    void (GAKU_CALL *onAfterAddRenderPasses)(
        void* userData,
        void* passSelf,
        void* renderer,
        void* renderingData,
        uint8_t bypassed);
} GakuShadowPassCallbacksV2;

typedef struct GakuShadowPassServiceV2 {
    uint32_t abiVersion; /* GAKU_SHADOW_PASS_VERSION */
    uint32_t structSize; /* sizeof(GakuShadowPassServiceV2) */
    void* context;
    /* Registers callbacks for the plugin represented by `context`. */
    GakuStatus (GAKU_CALL *registerObserver)(
        void* context,
        const GakuShadowPassCallbacksV2* callbacks);
    GakuStatus (GAKU_CALL *unregisterObserver)(void* context);
} GakuShadowPassServiceV2;

#ifdef __cplusplus
}
#endif

#endif
