#if defined(PR18_ANALYTIC)
#include "GkFootGrounding.hpp"
#else
#include "GkOzzTwoBoneIk.hpp"
#include "GkSoleMeasurement.hpp"
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
using namespace GakuMotion;

float Length(const Vector3& v) { return std::sqrt(sole::Dot(v, v)); }
Vector3 Reject(const Vector3& vector, const Vector3& axis)
{
    return vector - sole::Scale(axis, sole::Dot(vector, axis) / sole::Dot(axis, axis));
}

struct Sample {
    const char* name;
    Vector3 knee, ankle, target, sceneOrigin;
    bool straight{}, outside{};
};

bool Run(const Sample& sample)
{
    const auto world = Quaternion::FromEulerDegreesXYZ(18.f, 35.f, -22.f).Normalized();
    const auto hipRotation = (world * Quaternion::FromEulerDegreesXYZ(15.f, -35.f, 10.f)).Normalized();
    const auto kneeRotation = (world * Quaternion::FromEulerDegreesXYZ(-78.f, 50.f, 34.f)).Normalized();
    const auto place = [&](const Vector3& offset) { return sample.sceneOrigin + world.Rotate(offset); };
    const Vector3 hip = place({});
    const Vector3 knee = place(sample.knee);
    const Vector3 ankle = place(sample.ankle);
    const Vector3 target = place(sample.target);
    const Vector3 pole = Reject(knee - hip, ankle - hip);
    Vector3 solvedKnee = knee, solvedAnkle = ankle;
    Quaternion solvedHip = hipRotation, solvedShin = kneeRotation;
    bool solved = false, limited = false;
#if defined(PR18_ANALYTIC)
    using namespace foot_grounding;
    const auto identity = Quaternion::Identity();
    const LegPose base{hip, knee, ankle, ankle, hipRotation, kneeRotation, world, identity, true, false};
    Geometry geometry;
    geometry.valid = true;
    geometry.upper = Length(knee - hip);
    geometry.lower = Length(ankle - knee);
    geometry.footForward = {0.f, 0.f, 1.f};
    const FootTarget desired{target, world, identity, (std::min)(hip.y, target.y) - 2.f};
    const auto result = SolveLeg(geometry, base, desired, 0.f, 1.f);
    solved = result.write;
    limited = result.reachClamped;
    solvedHip = result.pose.thigh;
    solvedShin = result.pose.shin;
#else
    SoleFootPose pose{};
    pose.valid = true;
    pose.hip = hip;
    pose.knee = knee;
    pose.ankle = ankle;
    Quaternion hipCorrection, kneeCorrection;
    bool reached = false;
    solved = foot_ik::SolveOzzTwoBone(pose, hipRotation, kneeRotation, target, pole,
        hipCorrection, kneeCorrection, reached);
    limited = solved && !reached;
    solvedHip = hipRotation * hipCorrection;
    solvedShin = solvedHip * hipRotation.Inverse() * kneeRotation * kneeCorrection;
#endif
    if (solved) {
        solvedKnee = hip + solvedHip.Rotate(hipRotation.Inverse().Rotate(knee - hip));
        solvedAnkle = solvedKnee + solvedShin.Rotate(kneeRotation.Inverse().Rotate(ankle - knee));
    }
    const float error = Length(solvedAnkle - target);
    const float upperError = std::abs(Length(solvedKnee - hip) - Length(knee - hip));
    const float lowerError = std::abs(Length(solvedAnkle - solvedKnee) - Length(ankle - knee));
    const bool kneeSameSide = sole::Dot(Reject(solvedKnee - hip, target - hip),
        Reject(pole, target - hip)) > 0.f;
    bool expectedResult = solved && limited == sample.outside;
#if !defined(PR18_ANALYTIC)
    if (sample.straight) expectedResult = !solved;
#endif
    const bool precise = sample.outside || (sample.straight && !solved) ||
        (error <= .0005f && (sample.straight || kneeSameSide));
    const bool pass = expectedResult && precise && upperError <= .00002f && lowerError <= .00002f &&
        sole::ValidRotation(solvedHip) && sole::ValidRotation(solvedShin);
    std::printf("%s,%d,%d,%.5f,%.5f,%.5f,%d,%s\n",
        sample.name, solved, limited, error * 1000.f, upperError * 1000.f, lowerError * 1000.f,
        kneeSameSide, pass ? "pass" : "fail");
    return pass;
}
}

int main()
{
    const Sample samples[]{
        {"rotated_bent", {.12f, -.44f, .18f}, {.19f, -.73f, .02f},
            {.24f, -.62f, .18f}, {20.f, 40.f, -30.f}},
        {"opposite_bend", {-.14f, -.38f, -.1f}, {-.08f, -.68f, -.02f},
            {-.12f, -.60f, -.15f}, {}},
        {"near_extended_tangent", {.06f, -.40f, 0.f}, {0.f, -.80f, 0.f},
            {0.f, -.80f, .005f}, {20.f, 40.f, -30.f}},
        {"outside_reach", {.12f, -.44f, .18f}, {.19f, -.73f, .02f},
            {1.f, -.90f, .10f}, {}, false, true},
        {"straight_chain", {0.f, -.40f, 0.f}, {0.f, -.80f, 0.f},
            {.15f, -.65f, .10f}, {}, true, false},
    };
    std::puts("case,solved,limited,ankle_error_mm,upper_length_error_mm,lower_length_error_mm,knee_same_side,result");
    bool passed = true;
    for (const auto& sample : samples) passed = Run(sample) && passed;
    return passed ? 0 : 1;
}
