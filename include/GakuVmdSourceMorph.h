#pragma once
#include "GakuPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GAKU_VMD_SOURCE_MORPH_SERVICE "gakumotion.vmd-source-morph"
#define GAKU_VMD_SOURCE_MORPH_VERSION 1u
#define GAKU_VMD_SOURCE_MORPH_MAX_CHANNELS 32u

/* Names are exact UTF-8 identifiers in the sampled VMD source-channel stream.
   A provider declares its channels; this ABI assigns them no model semantics.
   Counts are 1..32, and mask bit N addresses element N in the corresponding array.
   Profile storage and strings are immutable and remain valid until process exit. */
typedef struct GakuVmdSourceMorphProfile {
    const char* faceName;
    const char* character;
    const char* dataSha256;
    uint32_t qualityGrade;
    const char* outputFamilyPrefix;
    uint32_t sourceCount;
    const char* const* sourceNames;
    uint32_t requiredSourceMask;
    uint32_t outputCount;
    const char* const* outputNames;
    uint32_t requiredOutputMask;
} GakuVmdSourceMorphProfile;

#define GAKU_VMD_MORPH_INVALID_SOURCE 0u
#define GAKU_VMD_MORPH_AUTHORED 1u
#define GAKU_VMD_MORPH_UNSUPPORTED 2u
#define GAKU_VMD_MORPH_MISSING_OUTPUT 3u
#define GAKU_VMD_MORPH_BASE 4u
#define GAKU_VMD_MORPH_BLEND 5u
#define GAKU_VMD_MORPH_GESTURE 6u
#define GAKU_VMD_MORPH_RESIDUAL 7u

typedef struct GakuVmdSourceMorphResult {
    uint32_t decision;
    uint32_t outputMask;
    float weights[GAKU_VMD_SOURCE_MORPH_MAX_CHANNELS];
} GakuVmdSourceMorphResult;

typedef struct GakuVmdSourceMorphService {
    uint32_t abiVersion;
    uint32_t structSize;
    void* context;
    const GakuVmdSourceMorphProfile* (*findFace)(void* context, const char* faceName);
    /* sourceValues has sourceCount entries, in profile order. Unbound channels
       have their presence bit clear; an omitted channel differs from zero.
       outputAvailableMask covers live model channels with unique names.
       GAKU_OK returns an explicit decision. Decisions BASE through RESIDUAL
       replace the entire outputFamilyPrefix with the indicated [0,1] weights.
       Other decisions retain current weights. Errors leave result untouched. */
    GakuStatus (*evaluate)(void* context, const GakuVmdSourceMorphProfile* profile,
        const float* sourceValues, uint32_t sourceCount, uint32_t sourcePresentMask,
        uint32_t outputAvailableMask, GakuVmdSourceMorphResult* result);
} GakuVmdSourceMorphService;

#ifdef __cplusplus
}
#endif
