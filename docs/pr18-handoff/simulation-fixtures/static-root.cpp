#include "GkIdolController.hpp"
#include "contact_track.hpp"

#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numbers>

using namespace GakuMotion;

void GakuMotion::Log::Write(Level, const char*, ...) {}

namespace {

constexpr std::array<int, 9> BoneIds{20, 4, 0, 19, 1, 5, 2, 6, 3};
constexpr std::array<float, 3> RootY{0.f, .20f, -.02f};
constexpr float FrameRate = 30.f;
constexpr float ToleranceM = .000015f;
constexpr float NoExpectedValue = std::numeric_limits<float>::quiet_NaN();
enum class Calibration { Absent, Zero, Trim, DisabledTrim, MismatchedRig };

struct Scenario {
    const char* name;
    std::array<float, 2> depthM{.100f, .100f};
    float landingPitch = 0.f;
    unsigned version = 5;
    MotionClip::Format format = MotionClip::Format::kGkClip;
    bool secondGeometry = true;
    bool rightToeBound = true;
    Calibration calibration = Calibration::Absent;
    float expectedDevClearanceM = NoExpectedValue;
    float expectedPrClearanceM = NoExpectedValue;
};

constexpr std::array Scenarios{
    Scenario{.name = "flat_v3", .version = 3,
        .expectedDevClearanceM = -.005f, .expectedPrClearanceM = 0.f},
    Scenario{.name = "asymmetric", .depthM = {.130f, .080f},
        .expectedDevClearanceM = -.035f, .expectedPrClearanceM = 0.f},
    Scenario{.name = "thin_sole", .depthM = {.080f, .080f},
        .expectedDevClearanceM = .015f, .expectedPrClearanceM = 0.f},
    Scenario{.name = "forefoot_roll", .landingPitch = 18.f, .expectedDevClearanceM = -.0085402f, .expectedPrClearanceM = 0.f},
    Scenario{.name = "heel_roll", .landingPitch = -18.f, .expectedDevClearanceM = -.0186466f, .expectedPrClearanceM = 0.f},
    Scenario{.name = "one_geometry_missing", .secondGeometry = false,
        .expectedDevClearanceM = -.005f, .expectedPrClearanceM = -.035f},
    Scenario{.name = "legacy_world_v2", .version = 2, .format = MotionClip::Format::kGkWorldDump,
        .expectedDevClearanceM = -.005f, .expectedPrClearanceM = -.035f},
    Scenario{.name = "matched_zero_trim", .calibration = Calibration::Zero,
        .expectedDevClearanceM = -.005f, .expectedPrClearanceM = -.035f},
    Scenario{.name = "matched_plus_10_mm_trim", .calibration = Calibration::Trim,
        .expectedDevClearanceM = .005f, .expectedPrClearanceM = -.025f},
    Scenario{.name = "disabled_plus_10_mm_trim", .calibration = Calibration::DisabledTrim,
        .expectedDevClearanceM = -.005f, .expectedPrClearanceM = 0.f},
    Scenario{.name = "mismatched_rig", .calibration = Calibration::MismatchedRig,
        .expectedDevClearanceM = -.005f, .expectedPrClearanceM = 0.f},
    Scenario{.name = "missing_bone", .rightToeBound = false},
    Scenario{.name = "v1", .version = 1, .format = MotionClip::Format::kGkWorldDump},
};

std::array<Vector3, 21> SyntheticRig()
{
    std::array<Vector3, 21> offsets{};
    offsets[1] = {-.1f, -.1f, 0.f};
    offsets[2] = {.1f, -.1f, 0.f};
    offsets[3] = offsets[4] = {0.f, -.4f, 0.f};
    offsets[5] = offsets[6] = {0.f, -.4f, 0.f};
    offsets[19] = offsets[20] = pr18_track::ToeBase;
    return offsets;
}

MotionClip MakeClip(const Scenario& scenario)
{
    MotionClip clip;
    clip.format = scenario.format;
    clip.version = scenario.version;
    clip.fps = FrameRate;
    clip.total_frames = static_cast<unsigned>(RootY.size());
    clip.bone_count = static_cast<unsigned>(BoneIds.size());
    for (const int id : BoneIds) {
        BoneMeta bone{};
        bone.humanoid_id = id;
        clip.bones.push_back(bone);
    }
    for (size_t frame = 0; frame < RootY.size(); ++frame) {
        clip.root_positions.emplace_back(0.f, scenario.version >= 2 ? RootY[frame] : 0.f, 0.f);
        for (const int id : BoneIds) {
            const bool rollsOnLanding = id == 5 && frame + 1 == RootY.size();
            clip.bone_rotations.push_back(rollsOnLanding
                ? Quaternion::FromEulerDegreesXYZ(scenario.landingPitch, 0.f, 0.f)
                : Quaternion::Identity());
        }
    }
    return clip;
}

void ReadPosition(void* transform, float* buffer)
{
    const auto& value = *static_cast<Vector3*>(transform);
    buffer[0] = value.x;
    buffer[1] = value.y;
    buffer[2] = value.z;
}

void WritePosition(void* transform, float x, float y, float z)
{
    *static_cast<Vector3*>(transform) = {x, y, z};
}

// Independent clearance for this rig: hips and legs have identity rotation.
// Only the left ankle rolls, so a direct X-axis projection suffices.
float ShoeMinimumY(const Scenario& scenario, float worldRootY, size_t frame)
{
    const float ankleY = worldRootY - .90f;
    float low = std::numeric_limits<float>::infinity();
    for (size_t side = 0; side < scenario.depthM.size(); ++side) {
        const float pitch = side == 0 && frame + 1 == RootY.size() ? scenario.landingPitch : 0.f;
        const float radians = pitch * std::numbers::pi_v<float> / 180.f;
        const auto checkPoint = [&](float z) {
            const float pointY = ankleY - scenario.depthM[side] * std::cos(radians)
                - z * std::sin(radians);
            low = (std::min)(low, pointY);
        };
        for (const auto& patch : pr18_track::Patches)
            for (const auto& corner : patch)
                checkPoint(corner.z);
        checkPoint(pr18_track::Points[2].z);
    }
    return low;
}

bool Run(const Scenario& scenario)
{
    auto offsets = SyntheticRig();
    Vector3 actorPivot{0.f, 0.f, 0.f};
    Vector3 worldRoot{0.f, NoExpectedValue, 0.f};
    const auto clip = MakeClip(scenario);
    IdolController controller;
    controller.fnGetLocalPosition = ReadPosition;
    controller.fnSetWorldPosition = WritePosition;
    controller.rootHeightCalibrationEnabled = scenario.calibration != Calibration::DisabledTrim;
    auto& calibration = controller.rootHeightCalibration;
    calibration.enabled = scenario.calibration != Calibration::Absent;
    calibration.offset = scenario.calibration == Calibration::Zero ? 0.f : .010f;
    calibration.rigOffsets = offsets;
    if (scenario.calibration == Calibration::MismatchedRig)
        calibration.rigOffsets[5].y += .001f;

    auto& binding = controller.currentBinding;
    binding.actor = binding.actorTransform = &actorPivot;
    binding.rootTransform = &worldRoot;
    binding.bindPoseCaptured = true;
    binding.defensivelyMuted = true;
    binding.restActorRot = Quaternion::Identity();
    binding.restRootPos = {0.f, .73f, 0.f};
    binding.bindGroundLift = .031f;
    for (const int id : BoneIds)
        binding.boneTransforms.push_back(id == 20 && !scenario.rightToeBound ? nullptr : &offsets[id]);
    binding.restRotations.assign(BoneIds.size(), Quaternion::Identity());

#if defined(PR18_ANALYTIC)
    for (size_t side = 0; side < scenario.depthM.size(); ++side) {
        auto& geometry = binding.footGrounding.geometry[side];
        geometry.valid = side == 0 || scenario.secondGeometry;
        const float profileShift = .100f - scenario.depthM[side];
        geometry.toePoint = pr18_track::Points[2] - pr18_track::ToeBase;
        geometry.toePoint.y += profileShift;
        geometry.footPatches = pr18_track::Patches;
        for (auto& patch : geometry.footPatches)
            for (auto& corner : patch)
                corner.y += profileShift;
    }
#endif

    controller.UpdateClipGroundAnchor(binding, clip);
    std::array<float, RootY.size()> capturedRoot{};
    float minClearance = std::numeric_limits<float>::infinity();
    bool allFinite = true;
    for (size_t frame = 0; frame < RootY.size(); ++frame) {
        worldRoot.y = NoExpectedValue;
        controller.ApplyMotion(clip, static_cast<float>(frame) / FrameRate);
        capturedRoot[frame] = worldRoot.y;
        allFinite &= std::isfinite(worldRoot.y);
        minClearance = (std::min)(minClearance, ShoeMinimumY(scenario, worldRoot.y, frame));
    }

    const bool anchored = scenario.version >= 2 && scenario.rightToeBound;
    const float jump = capturedRoot[1] - capturedRoot[0];
    const float landing = capturedRoot[2] - capturedRoot[0];
    const float wantedJump = scenario.version >= 2 ? RootY[1] - RootY[0] : 0.f;
    const float wantedLanding = scenario.version >= 2 ? RootY[2] - RootY[0] : 0.f;
#if defined(PR18_ANALYTIC)
    const float expected = scenario.expectedPrClearanceM;
    const float markerGroundLift = binding.markerGroundLift;
#else
    const float expected = scenario.expectedDevClearanceM;
    const float markerGroundLift = NoExpectedValue;
#endif
    const bool pass = allFinite && binding.clipGroundAnchored == anchored
        && std::abs(jump - wantedJump) < ToleranceM
        && std::abs(landing - wantedLanding) < ToleranceM
        && (anchored || std::abs(capturedRoot[0] - .761f) < ToleranceM)
        && (!std::isfinite(expected) || std::abs(minClearance - expected) < ToleranceM);
    std::cout << scenario.name << ',' << binding.clipGroundAnchored << ','
        << 1000.f * binding.groundLift << ',' << 1000.f * markerGroundLift << ','
        << 1000.f * capturedRoot[0] << ',' << 1000.f * minClearance << ','
        << 1000.f * jump << ',' << 1000.f * landing << ',' << pass << '\n';
    return pass;
}

} // namespace

int main()
{
    std::cout << std::fixed << std::setprecision(4)
        << "scenario,anchor_valid,default_lift_mm,marker_lift_mm,first_root_mm,"
           "minimum_clearance_mm,jump_delta_mm,landing_delta_mm,assertions_pass\n";
    int failed = 0;
    for (const auto& scenario : Scenarios)
        failed += !Run(scenario);
    return failed == 0 ? 0 : 1;
}
