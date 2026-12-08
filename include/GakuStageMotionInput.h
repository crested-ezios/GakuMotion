#pragma once
#include <cstdint>

// Borrowed Unity objects are valid only during the current Unity-thread call.
// The consumer must requery each frame and own any GC handles it retains.
inline constexpr char kGakuStageMotionInputService[] = "gakumotion.stage-input/v1";
inline constexpr uint32_t kGakuStageMotionInputVersion = 1;

struct GakuStageMotionInput {
    uint64_t session;
    int32_t ownerScene;
    int32_t backgroundScene;
    bool photography;
    bool hasMotion;
    bool playing;
    bool trackCamera;
    float playbackSeconds;
    float sourceSeconds;
    void* primaryActor;
};

struct GakuStageMotionInputV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    bool (*read)(GakuStageMotionInput* output);
};

inline constexpr char kGakuStageSceneOwnershipService[] = "gakustage.scene-ownership/v1";
struct GakuStageSceneOwnershipV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    bool (*ownsPhotographyBackground)();
};

inline constexpr char kGakuStageMotionRigService[] = "gakumotion.stage-rig/v1";

struct GakuStageRigPose {
    float position[3];
    float rotation[4];
};

// Motion owns the animation data and actor handles. The caller owns all
// placement and effects. These calls are available only on the Unity thread.
struct GakuStageMotionRigV1 {
    uint32_t abiVersion;
    uint32_t structSize;
    bool (*readBoneWorldPose)(void* actor, int32_t bone, GakuStageRigPose* output);
    bool (*readSourceHandAttachment)(void* actor, bool left, float seconds, GakuStageRigPose* output);
};
