#pragma once

#include "GkSoleMeasurement.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace pr18_track {
using GakuMotion::Quaternion;
using GakuMotion::Vector3;
inline constexpr int FrameCount = 100;
inline constexpr float Rate = 30.f;
inline constexpr float Floor = 0.f;
inline const Vector3 ToeBase{0.f, -.065f, .103f};
inline const std::array<Vector3, 3> Points{{{0.f, -.10f, -.06f},
    {0.f, -.10f, .04f}, {0.f, -.10f, .12f}}};
inline const std::array<std::array<Vector3, 4>, 2> Patches{{
    {{{-.025f, -.10f, -.06f}, {.025f, -.10f, -.06f},
        {-.025f, -.10f, -.03f}, {.025f, -.10f, -.03f}}},
    {{{-.025f, -.10f, .03f}, {.025f, -.10f, .03f},
        {-.025f, -.10f, .07f}, {.025f, -.10f, .07f}}}
}};

enum class Kind { Cycle, ToeRoll, HeelRoll, MissingCalibration, NearExtension };
struct Scenario { Kind kind; std::string_view name; bool calibrated; };
inline constexpr std::array Scenarios{
    Scenario{Kind::Cycle, "cycle", true},
    Scenario{Kind::ToeRoll, "toe_roll", true},
    Scenario{Kind::HeelRoll, "heel_roll", true},
    Scenario{Kind::MissingCalibration, "uncalibrated", false},
    Scenario{Kind::NearExtension, "near_extension", true},
};

struct Foot {
    Vector3 hip, knee, ankle, toe;
    Quaternion rotation{Quaternion::Identity()}, toeRotation{Quaternion::Identity()};
    bool valid{true};
};

inline float Upper(int side) { return .412f + .021f * static_cast<float>(side); }
inline float Lower(int side) { return .387f - .0079f * static_cast<float>(side); }
inline float Time(float frame) { return frame / Rate; }

inline Foot Sample(Kind kind, float frame, int side)
{
    Foot result;
    float x = side == 0 ? -.13f : .13f;
    float height = .008f;
    float bend = .08f;
    if (kind == Kind::Cycle) {
        if (side == 0) {
            x += .006f * std::sin(frame * .19f);
            height = frame >= 6.f && frame <= 82.f ? .008f : .11f;
            height -= .011f * (std::max)(0.f, 1.f - std::abs(frame - 26.f));
        } else {
            x += .014f * std::clamp(frame - 45.f, 0.f, 30.f);
            const bool ground = (frame >= 9.f && frame <= 31.f) || (frame >= 44.f && frame <= 85.f);
            height = ground ? .005f : .15f;
            result.valid = !(frame >= 90.f && frame <= 93.f);
        }
    }
    if (kind == Kind::NearExtension) bend = .001f;
    result.ankle = {x, .10f + height, 0.f};
    if (side == 0 && (kind == Kind::ToeRoll || kind == Kind::HeelRoll)) {
        const bool toe = kind == Kind::ToeRoll;
        const Vector3 pivot = Points[toe ? 2 : 0];
        const float angle = (toe ? 1.f : -1.f) * std::clamp(frame - 25.f, 0.f, 30.f);
        result.rotation = Quaternion::FromEulerDegreesXYZ(angle, 0.f, 0.f).Normalized();
        result.ankle = Vector3{x + pivot.x, .003f, pivot.z} - result.rotation.Rotate(pivot);
    }
    result.toeRotation = result.rotation;
    result.toe = result.ankle + result.rotation.Rotate(ToeBase);
    result.knee = result.ankle + Vector3{0.f, std::sqrt(Lower(side) * Lower(side) - bend * bend), bend};
    result.hip = result.knee + Vector3{0.f, std::sqrt(Upper(side) * Upper(side) - bend * bend), -bend};
    return result;
}

inline float Clearance(const Foot& foot)
{
    float height = (foot.toe + foot.toeRotation.Rotate(Points[2] - ToeBase)).y - Floor;
    for (const auto& patch : Patches)
        for (const auto& point : patch)
            height = (std::min)(height, (foot.ankle + foot.rotation.Rotate(point)).y - Floor);
    return height;
}
}
