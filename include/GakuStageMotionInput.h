// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

// Binary contract shared with GakuStage.
inline constexpr char kGakuStageMotionInputService[] = "gakumotion.stage-input/v1";
inline constexpr uint32_t kGakuStageMotionInputVersion = 1;
inline constexpr char kGakuStageMotionPoseService[] = "gakumotion.stage-pose/v1";
inline constexpr uint32_t kGakuStageMotionPoseVersion = 1;
inline constexpr char kGakuStageSceneOwnershipService[] = "gakustage.scene-ownership/v1";
inline constexpr uint32_t kGakuStageSceneOwnershipVersion = 1;

enum GakuStageMotionPlaybackState : uint32_t {
    GAKU_STAGE_MOTION_STOPPED = 0u,
    GAKU_STAGE_MOTION_PLAYING = 1u,
    GAKU_STAGE_MOTION_PAUSED = 2u,
    GAKU_STAGE_MOTION_PREVIEW = 3u,
};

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

struct GakuStageMotionPose {
    uint32_t abiVersion;
    uint32_t structSize;
    uint32_t playbackState;     /* GakuStageMotionPlaybackState */
    uint32_t drivingActorCount; /* Valid entries in drivingActors (0..8) */
    uint8_t ownsActorPose;      /* 1 while Motion is actively writing actor transforms */
    uint8_t hasMotion;
    uint8_t cameraOwned;
    uint8_t trackCamera;
    int32_t ownerScene;         /* Active Photography owner scene handle (0 if none) */
    void* drivingActors[8];     /* Borrowed Unity actor pointers for current main-thread call */
};

struct GakuStageMotionInputV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    // Unity thread only. If Stage requests background ownership, false means
    // Motion has not confirmed restoration. An empty sample can still be ready.
    bool (*read)(GakuStageMotionInput* output);
};

struct GakuStageMotionPoseV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    // Unity thread only. Reports authoritative Motion pose ownership & actively driven actors.
    bool (*read)(GakuStageMotionPose* output);
};

struct GakuStageSceneOwnershipV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    bool (*ownsPhotographyBackground)();
};

static_assert(std::is_trivially_copyable_v<GakuStageMotionInput>);
static_assert(sizeof(GakuStageMotionInput) == 40 && offsetof(GakuStageMotionInput, primaryActor) == 32);
static_assert(sizeof(GakuStageMotionInputV1) == 16 && sizeof(GakuStageSceneOwnershipV1) == 16);
static_assert(std::is_trivially_copyable_v<GakuStageMotionPose>);
static_assert(offsetof(GakuStageMotionPose, ownerScene) == 20);
static_assert(sizeof(void*) != 8 || sizeof(GakuStageMotionPose) == 88);
static_assert(sizeof(GakuStageMotionPoseV1) == 16);

inline constexpr char kGakuStagePlacementAnchorService[] = "gakustage.placement-anchor/v1";
inline constexpr uint32_t kGakuStagePlacementAnchorVersion = 1;

enum GakuStagePlacementAnchorMode : uint32_t {
    GAKU_STAGE_ANCHOR_NONE = 0u,
    GAKU_STAGE_ANCHOR_STAGE_MARK = 1u,
};

struct GakuStagePlacementAnchor {
    uint32_t abiVersion;    // kGakuStagePlacementAnchorVersion (1)
    uint32_t structSize;    // sizeof(GakuStagePlacementAnchor) (56)
    uint32_t mode;          // GakuStagePlacementAnchorMode
    int32_t ownerScene;     // Active Photography owner scene handle (0 if none)
    uint64_t stageRevision; // Monotonic revision bumped on state/anchor changes
    float position[3];      // Stage world anchor position
    float rotation[4];      // Stage world unit quaternion (x, y, z, w)
    uint8_t followStage;    // 1 = follow stage placement, 0 = photography placement
    uint8_t valid;          // 1 iff active finite STAGE_MARK anchor
    uint8_t reserved[2];
};

struct GakuStagePlacementAnchorV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    bool (*read)(GakuStagePlacementAnchor* output);
};

static_assert(std::is_trivially_copyable_v<GakuStagePlacementAnchor>);
static_assert(sizeof(GakuStagePlacementAnchor) == 56);
static_assert(offsetof(GakuStagePlacementAnchor, ownerScene) == 12);
static_assert(offsetof(GakuStagePlacementAnchor, stageRevision) == 16);
static_assert(offsetof(GakuStagePlacementAnchor, position) == 24);
static_assert(offsetof(GakuStagePlacementAnchor, rotation) == 36);
static_assert(offsetof(GakuStagePlacementAnchor, followStage) == 52);
static_assert(offsetof(GakuStagePlacementAnchor, valid) == 53);
static_assert(sizeof(GakuStagePlacementAnchorV1) == 16);
