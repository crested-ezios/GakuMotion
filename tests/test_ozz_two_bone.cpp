#include "GkOzzTwoBoneIk.hpp"
#include "GkSoleMeasurement.hpp"

#include <iostream>

using namespace GakuMotion;

namespace
{
	float Length(const Vector3& v)
	{
		return std::sqrt(sole::Dot(v, v));
	}

	struct SolvedChain { Vector3 knee, ankle; };

	SolvedChain ApplyCorrections(const SoleFootPose& pose, const Quaternion& hip, const Quaternion& knee,
		const Quaternion& hipCorrection, const Quaternion& kneeCorrection)
	{
		const auto newHip = hip * hipCorrection;
		const auto newKnee = newHip * hip.Inverse() * knee * kneeCorrection;
		const auto newKneePosition = pose.hip + newHip.Rotate(hip.Inverse().Rotate(pose.knee - pose.hip));
		return {newKneePosition, newKneePosition + newKnee.Rotate(knee.Inverse().Rotate(pose.ankle - pose.knee))};
	}
}

int main()
{
	int failures = 0;
	const auto check = [&](bool success, const char* name) {
		if (!success) { std::cerr << "FAIL: " << name << '\n'; ++failures; }
	};

	const Quaternion world = Quaternion::FromEulerDegreesXYZ(18.f, 35.f, -22.f).Normalized();
	const Quaternion hip = (world * Quaternion::FromEulerDegreesXYZ(15.f, -35.f, 10.f)).Normalized();
	const Quaternion knee = (world * Quaternion::FromEulerDegreesXYZ(-78.f, 50.f, 34.f)).Normalized();
	const Vector3 origin{20.f, 40.f, -30.f};
	const auto place = [&](Vector3 position) { return origin + world.Rotate(position); };
	SoleFootPose pose;
	pose.valid = true;
	pose.hip = place({0.f, 0.f, 0.f});
	pose.knee = place({.12f, -.44f, .18f});
	pose.ankle = place({.19f, -.73f, .02f});
	const auto target = place({.24f, -.62f, .18f});
	const auto pole = pose.knee - pose.hip;
	Quaternion hipCorrection, kneeCorrection;
	bool reached = false;
	check(foot_ik::SolveOzzTwoBone(pose, hip, knee, target, pole, hipCorrection, kneeCorrection, reached) && reached,
		"reach a world-space target from a rotated bent chain");
	const auto solved = ApplyCorrections(pose, hip, knee, hipCorrection, kneeCorrection);
	check(Length(solved.ankle - target) < .0005f, "local right-multiply corrections reach within 0.5 mm");
	const auto targetOffset = target - pose.hip;
	const auto project = [&](Vector3 direction) {
		return direction - sole::Scale(targetOffset, sole::Dot(targetOffset, direction) / sole::Dot(targetOffset, targetOffset));
	};
	const auto kneeProjection = project(solved.knee - pose.hip);
	const auto poleProjection = project(pole);
	check(sole::Dot(kneeProjection, poleProjection) > .99f * Length(kneeProjection) * Length(poleProjection),
		"retain the original knee side");

	const auto beyondReach = place({1.f, -.9f, .1f});
	check(foot_ik::SolveOzzTwoBone(pose, hip, knee, beyondReach, pole, hipCorrection, kneeCorrection, reached) && !reached,
		"report a softened unreachable target");
	check(sole::ValidRotation(hipCorrection) && sole::ValidRotation(kneeCorrection), "unreachable corrections stay finite");

	check(!foot_ik::SolveOzzTwoBone(pose, hip, knee, target, targetOffset, hipCorrection, kneeCorrection, reached) &&
		!reached && Quaternion::Dot(hipCorrection, Quaternion::Identity()) == 1.f &&
		Quaternion::Dot(kneeCorrection, Quaternion::Identity()) == 1.f, "reject an aligned pole and reset outputs");
	pose.knee = place({.060f, -.40f, 0.f});
	pose.ankle = place({0.f, -.80f, 0.f});
	const auto almostExtendedTarget = place({0.f, -.80f, .005f});
	check(foot_ik::SolveOzzTwoBone(pose, hip, knee, almostExtendedTarget, pose.knee - pose.hip,
		hipCorrection, kneeCorrection, reached) && reached &&
		Length(ApplyCorrections(pose, hip, knee, hipCorrection, kneeCorrection).ankle - almostExtendedTarget) < .0005f,
		"preserve the source extension through a small tangent correction");
	pose.ankle = pose.knee + (pose.knee - pose.hip);
	check(!foot_ik::SolveOzzTwoBone(pose, hip, knee, target, pole, hipCorrection, kneeCorrection, reached),
		"reject an unstable straight chain");
	if (!failures) std::cout << "ozz two-bone IK checks passed\n";
	return failures ? 1 : 0;
}
