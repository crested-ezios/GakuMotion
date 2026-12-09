#include "contact_track.hpp"
#if defined(PR18_ANALYTIC)
#include "GkFootGrounding.hpp"
#else
#include "GkOzzTwoBoneIk.hpp"
#include "GkSoleIk.hpp"
#endif
#include <iomanip>
#include <iostream>
#include <limits>
#include <vector>

namespace {
using namespace GakuMotion;
using namespace pr18_track;
constexpr float NA = std::numeric_limits<float>::quiet_NaN();

void Output(Scenario scenario, int frame, int side, const Foot& source,
    float support, const char* slide, float floorLift, const char* action,
    bool writes, bool clamped, float hips, const Foot& result)
{
    const float before = source.valid ? Clearance(source) : NA;
    const float after = result.valid ? Clearance(result) : NA;
    const auto ankleDelta = result.ankle - source.ankle;
    const auto rotation = (result.rotation * source.rotation.Inverse()).Normalized();
    const float xyz = std::sqrt(rotation.x * rotation.x + rotation.y * rotation.y + rotation.z * rotation.z);
    const float angle = std::atan2(xyz, std::abs(rotation.w)) * (360.f / 3.14159265358979323846f);
    std::cout << scenario.name << ',' << frame << ',' << side << ',' << source.valid << ','
        << support << ',' << slide << ',' << floorLift << ',' << action << ',' << writes << ','
        << clamped << ',' << hips << ',' << before << ',' << after << ',' << ankleDelta.x << ','
        << ankleDelta.y << ',' << ankleDelta.z << ',' << angle << '\n';
}

#if defined(PR18_ANALYTIC)
void Run(Scenario scenario)
{
    using namespace foot_grounding;
    std::array<Geometry, 2> geometry{};
    for (int side = 0; side < 2; ++side) {
        auto& ground = geometry[side];
        ground.valid = true;
        ground.upper = Upper(side);
        ground.lower = Lower(side);
        ground.footUp = ground.toeUp = {0.f, 1.f, 0.f};
        ground.footForward = {0.f, 0.f, 1.f};
        ground.toePoint = Points[2] - ToeBase;
        ground.footPatches = Patches;
    }
    Settings settings;
    settings.maxHipsDropM = 0.f;
    State state;
    const auto identity = Quaternion::Identity();
    for (int frame = 0; frame < FrameCount; ++frame) {
        std::array<Foot, 2> source;
        std::array<LegPose, 2> poses;
        for (int side = 0; side < 2; ++side) {
            source[side] = Sample(scenario.kind, static_cast<float>(frame), side);
            const auto& foot = source[side];
            poses[side] = {foot.hip, foot.knee, foot.ankle, foot.toe,
                identity, identity, foot.rotation, foot.toeRotation, foot.valid, false};
        }
        const auto result = Solve(geometry, poses, Floor, Time(static_cast<float>(frame)), frame == 0, settings, state);
        for (int side = 0; side < 2; ++side) {
            const auto& solved = result.legs[side];
            auto after = source[side];
            if (result.feet[side].valid) {
                after.ankle = solved.pose.ankle;
                after.toe = solved.pose.toe;
                after.rotation = solved.pose.foot;
                after.toeRotation = solved.pose.toes;
            }
            Output(scenario, frame, side, source[side], result.feet[side].weight, "NA", NA,
                solved.write ? "solved" : "no_correction", solved.write,
                solved.reachClamped, result.hipsDelta, after);
        }
    }
}
#else
SoleFootPose ToSolePose(const Foot& foot)
{
    return {foot.valid, foot.hip, foot.knee, foot.ankle, foot.toe, foot.rotation};
}

void Run(Scenario scenario)
{
    using namespace foot_ik;
    SoleMeasurementSettings calibration;
    calibration.enabled = true;
    calibration.planeCalibrated = calibration.shoeCalibrated = scenario.calibrated;
    for (int side = 0; side < 2; ++side) {
        calibration.points[side] = Points;
        for (const auto& patch : Patches)
            calibration.floorPoints[side].insert(calibration.floorPoints[side].end(), patch.begin(), patch.end());
        calibration.floorPoints[side].push_back(Points[2]);
    }
    std::array<ContactFrame, FrameCount> frames;
    const auto measurement = [&](float frame, int side) {
        return MeasureSole(ToSolePose(Sample(scenario.kind, frame, side)), calibration, side);
    };
    for (int frame = 0; frame < FrameCount; ++frame)
        for (int side = 0; side < 2; ++side)
            frames[frame][side] = SampleContact(measurement(static_cast<float>(frame), side));
    const auto plan = BuildContactPlan(frames, Rate, calibration.planeNormal);
    const Settings settings{true, true, true};
    const auto identity = Quaternion::Identity();
    std::array<std::vector<float>, 2> blocked;
    constexpr int Subdivision = 2;
    constexpr float GuardSeconds = .5f / (Rate * Subdivision);
    for (int step = 0; step <= (FrameCount - 1) * Subdivision; ++step) {
        const float frame = static_cast<float>(step) / Subdivision;
        const float time = Time(frame);
        for (int side = 0; side < 2; ++side) {
            const auto original = measurement(frame, side);
            const auto contact = EvaluateContacts(plan, side, time);
            const auto target = PlanTarget(settings, calibration, original, contact);
            if (target.actionable && !CanReachTarget(SolveOzzTwoBone, original.pose, identity,
                identity, target.ankle, calibration.planeNormal, original.floorMinimumDistanceM))
                blocked[side].push_back(time);
        }
    }
    for (int frame = 0; frame < FrameCount; ++frame) {
        const auto inputFrame = static_cast<float>(frame);
        const float time = Time(inputFrame);
        for (int side = 0; side < 2; ++side) {
            const auto source = Sample(scenario.kind, inputFrame, side);
            const auto original = measurement(inputFrame, side);
            const auto classified = EvaluateContacts(plan, side, time);
            auto gated = classified;
            const float gain = ReachWeight(blocked[side], time, GuardSeconds);
            gated.supportWeight *= gain;
            gated.floorWeight *= gain;
            gated.floorLiftM *= gain;
            const auto target = PlanTarget(settings, calibration, original, gated);
            auto after = source;
            Quaternion hipCorrection, kneeCorrection;
            bool reached = false;
            const char* action = target.status;
            bool writes = false;
            if (gain == 0.f && (classified.supportWeight > 0.f || classified.floorLiftM > 0.f))
                action = "reach_release";
            if (target.actionable) {
                if (SolveLeg(SolveOzzTwoBone, original.pose, identity, identity, target.ankle,
                    hipCorrection, kneeCorrection, reached)) {
                    const auto shin = hipCorrection * kneeCorrection;
                    const auto knee = source.hip + hipCorrection.Rotate(source.knee - source.hip);
                    after.ankle = knee + shin.Rotate(source.ankle - source.knee);
                    after.toe = source.toe + (after.ankle - source.ankle);
                    const auto clearance = Clearance(after);
                    const char* rejection = AnkleReadbackRejection(source.ankle, after.ankle, target.ankle,
                        calibration.planeNormal, original.floorMinimumDistanceM);
                    if (rejection) {
                        action = rejection;
                    } else if (!WithinRotation(shin, identity, .96592583f)) {
                        action = "foot_compensation_unavailable";
                    } else if (clearance < (std::min)(0.f, original.floorMinimumDistanceM) - .001f) {
                        action = "sole_increases_penetration";
                    } else {
                        action = "solved";
                        writes = true;
                    }
                    if (!writes) after = source;
                } else {
                    action = "ik_unavailable_or_joint_limit";
                }
            }
            Output(scenario, frame, side, source, classified.supportWeight,
                classified.sliding ? "1" : "0", classified.floorLiftM, action,
                writes, false, 0.f, after);
        }
    }
}
#endif
}

int main()
{
    std::cout << std::fixed << std::setprecision(6)
        << "scenario,frame,side,valid,support_weight,sliding,floor_intent_m,action,write,"
           "clamped,hips_delta_m,clearance_before_m,clearance_after_m,ankle_dx_m,ankle_dy_m,"
           "ankle_dz_m,foot_angle_delta_deg\n";
    for (const auto scenario : Scenarios) Run(scenario);
}
