#pragma once
#include <cstddef>
#include <cstdint>

// Independent x64 ABI view of gakustage.service/v1. Unused slots are opaque.
inline constexpr uint32_t kGakuStageApiVersion = 1;
inline constexpr int GAKU_STAGE_SOURCE_NATIVE_LIVE = 1;
inline constexpr int GAKU_STAGE_STATUS_LOADED = 1, GAKU_STAGE_STATUS_LOADING = 2;
struct GakuStageStatusSnapshot {
    uint32_t apiVersion;
    int32_t sourceKind, mountStatus;
    bool enabled;
    std::byte otherSettings[35];
    char activeStageId[128];
    std::byte asset[160];
};
struct GakuStageServiceV1 {
    uint32_t apiVersion, structSize;
    uintptr_t commands[3];
    bool (*GetStatus)(GakuStageStatusSnapshot*);
    uintptr_t reserved;
};
static_assert(sizeof(GakuStageStatusSnapshot)==336 && offsetof(GakuStageStatusSnapshot,activeStageId)==48);
static_assert(sizeof(GakuStageServiceV1)==48 && offsetof(GakuStageServiceV1,GetStatus)==32);
