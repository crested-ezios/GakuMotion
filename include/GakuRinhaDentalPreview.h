#pragma once
#include "GakuPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GAKU_RINHA_DENTAL_PREVIEW_SERVICE "actor-replacement.rinha-dental-preview/v1"
#define GAKU_RINHA_DENTAL_PREVIEW_VERSION 1u
#define GAKU_RINHA_DENTAL_PREVIEW_MAX_WEIGHTS 64u

typedef struct GakuRinhaDentalTrack {
    uint32_t count;
    const char* const* names;
} GakuRinhaDentalTrack;

typedef struct GakuRinhaDentalPreviewService {
    uint32_t abiVersion;
    uint32_t structSize;
    /* Strings provided by the consumer are UTF-8. The returned descriptor and
       its strings remain valid until process exit. Call on Unity main thread. */
    const GakuRinhaDentalTrack* (*identify)(const char* face, const char* clipPath,
        uint32_t frames, float fps);
    /* A model pointer is borrowed only for this call. Successful values are
       final native percentages, in track order. The consumer owns restoration. */
    GakuStatus (*sample)(const GakuRinhaDentalTrack* track, void* model,
        double sourceSeconds, float mouthGain, float* percent, uint32_t count);
} GakuRinhaDentalPreviewService;

#ifdef __cplusplus
}
#endif
