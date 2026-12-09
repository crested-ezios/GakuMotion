// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

// Binary contract shared with GakuStage.
inline constexpr char kGakuStageMotionInputService[] = "gakumotion.stage-input/v1";
inline constexpr uint32_t kGakuStageMotionInputVersion = 1;
inline constexpr char kGakuStageSceneOwnershipService[] = "gakustage.scene-ownership/v1";
inline constexpr uint32_t kGakuStageSceneOwnershipVersion = 1;

struct GakuStageMotionInput {
    uint64_t session;
    int32_t ownerScene;
    int32_t backgroundScene;
    bool photography; // A complete additive-background sample is available.
    // Transport can be available with no additive-background sample.
    bool hasMotion;
    bool playing;
    bool trackCamera;
    float playbackSeconds;
    float sourceSeconds;
    void* primaryActor; // Borrowed for the current Unity-thread call.
};

struct GakuStageMotionInputV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    // Unity thread only. If Stage requests background ownership, false means
    // Motion has not confirmed restoration. An empty sample can still be ready.
    bool (*read)(GakuStageMotionInput* output);
};

struct GakuStageSceneOwnershipV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    bool (*ownsPhotographyBackground)();
};

static_assert(std::is_trivially_copyable_v<GakuStageMotionInput>);
static_assert(sizeof(GakuStageMotionInput) == 40 && offsetof(GakuStageMotionInput, primaryActor) == 32);
static_assert(sizeof(GakuStageMotionInputV1) == 16 && sizeof(GakuStageSceneOwnershipV1) == 16);
