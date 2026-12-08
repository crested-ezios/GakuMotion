#pragma once

#include "GkLiveEquipment.hpp"
#include <limits>

static void TestLiveEquipment()
{
    BeginTest("Live equipment overrides preserve native fields and reject incompatible jobs");
    namespace Equipment = GakuMotion::live_equipment;
    using Equipment::Kind;

    Equipment::AnimationSlot slot{};
    slot.jobType = Equipment::LaserJob;
    slot.flags = Equipment::LookAt;
    slot.lookBlend = 0.75f;
    slot.valueInt = {0x12101302, 13, 12500, 60};
    slot.bpmTime = 2.5f;
    slot.yaw = 1.25f;
    Equipment::Override intensity{};
    intensity.fields = GAKU_LIVE_FIXTURE_INTENSITY;
    intensity.intensity = 0.5f;
    Check(Equipment::Validate(intensity, Kind::Laser) && Equipment::Apply(slot, Kind::Laser, {}, intensity) &&
          slot.intensity == 0.5f && slot.flags == (Equipment::LookAt | Equipment::Intensity) && slot.lookBlend == 0.75f &&
          slot.bpmTime == 2.5f && slot.yaw == 1.25f, "intensity preserves timeline look-at and BPM");

    Equipment::Override aim{};
    aim.fields = GAKU_LIVE_FIXTURE_PAN_TILT | GAKU_LIVE_FIXTURE_ROLL | GAKU_LIVE_FIXTURE_BEAM_COUNT;
    aim.panDegrees = 45;
    aim.tiltDegrees = 90;
    aim.rollDegrees = 180;
    aim.beamCount = 7;
    Check(Equipment::Validate(aim, Kind::Laser) && Equipment::Apply(slot, Kind::Laser, {45, -90, -90}, aim) &&
          slot.yaw == 1 && slot.pitch == 0 && slot.roll == 0.25f && slot.valueInt[0] == 0x12071302 &&
          slot.lookBlend == 0 && !(slot.flags & Equipment::LookAt), "manual aim replaces look-at and masks just the count bits");
    Check(!Equipment::Validate(aim, Kind::Wash), "wash excludes native controls for pivots and laser geometry");
    intensity.intensity = std::numeric_limits<float>::quiet_NaN();
    Check(!Equipment::Validate(intensity, Kind::Laser), "non-finite parameters are rejected");
    slot.jobType = 13;
    Check(!Equipment::Apply(slot, Kind::Laser, {}, aim) && slot.jobType == 13 && slot.yaw == 1,
        "a different native device job is unmodified");
    slot = {};
    Check(Equipment::Apply(slot, Kind::Laser, {}, aim) && slot.jobType == Equipment::LaserJob &&
          slot.intensity == 0 && (slot.flags & Equipment::Intensity), "an idle fixture receives a native job and starts dark");
}
