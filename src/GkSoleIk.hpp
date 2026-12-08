#pragma once

#include "GkSoleContact.hpp"

#include <cmath>

namespace GakuMotion::foot_ik
{
	struct Settings
	{
		bool enabled{false}, allowHorizontal{true}, allowFloorLift{false};
		bool operator==(const Settings&) const = default;
	};

	struct Target
	{
		const char* window{"outside_contact"};
		const char* status{"outside_contact"};
		float weight{}, supportWeight{}, floorWeight{};
		int pointIndex{-1};
		Vector3 ankle;
		bool actionable{false};
	};

	inline Target PlanTarget(const Settings& settings, const SoleMeasurementSettings& calibration,
		const SoleFootMeasurement& foot, const ContactAtTime& contact) noexcept
	{
		Target target;
		if (!settings.enabled || !calibration.enabled || !calibration.shoeCalibrated ||
			!calibration.planeCalibrated || !calibration.IsValid() || !foot.valid)
		{
			target.status = "disabled_or_uncalibrated";
			return target;
		}
		if (contact.sliding && (!contact.liftBeforeSlide || !settings.allowFloorLift || contact.floorLiftM <= 0.f))
		{
			target.window = "slide";
			target.status = "authored_travel";
			return target;
		}
		target.supportWeight = settings.allowHorizontal && !contact.sliding ? contact.supportWeight : 0.f;
		target.floorWeight = settings.allowFloorLift ? contact.floorWeight : 0.f;
		target.weight = (std::max)(target.supportWeight, target.floorWeight);
		if (target.weight <= 0.f) return target;
		target.window = target.supportWeight > 0.f ? "support" : "floor";

		const Vector3 normal = calibration.planeNormal;
		Vector3 tangent;
		if (target.supportWeight > 0.f && contact.pointIndex < 3)
		{
			target.pointIndex = contact.pointIndex;
			const Vector3 error = contact.anchor - foot.points[contact.pointIndex].world;
			tangent = error - sole::Scale(normal, sole::Dot(normal, error));
			const float length = std::sqrt(sole::Dot(tangent, tangent));
			if (!std::isfinite(length) || length > .090f)
			{
				target.status = "anchor_out_of_range";
				return target;
			}
			const float limit = .035f;
			if (length > 0.f)
				tangent = sole::Scale(tangent, target.supportWeight * limit * std::tanh(length / limit) / length);
		}

		const float lift = settings.allowFloorLift ? contact.floorLiftM : 0.f;
		const auto delta = tangent + sole::Scale(normal, lift);
		target.ankle = foot.pose.ankle + delta;
		target.actionable = sole::Finite(target.ankle) && sole::Dot(delta, delta) > 1e-8f;
		target.status = target.actionable ? "target_ready" : "no_correction";
		return target;
	}

	struct Trace
	{
		Target target;
		const char* status{"off"};
		const char* readbackRejection{nullptr};
		bool applied{false}, reached{false};
	};

	using SolveFn = bool (*)(const SoleFootPose&, const Quaternion&, const Quaternion&, const Vector3&, const Vector3&,
		Quaternion&, Quaternion&, bool&) noexcept;

	inline bool WithinRotation(const Quaternion& a, const Quaternion& b, float halfAngleCos) noexcept
	{
		return std::abs(Quaternion::Dot(a.Normalized(), b.Normalized())) >= halfAngleCos;
	}

	inline bool SolveLeg(SolveFn solver, const SoleFootPose& pose, const Quaternion& hipWorld,
		const Quaternion& kneeWorld, const Vector3& target, Quaternion& hipCorrection,
		Quaternion& kneeCorrection, bool& reached) noexcept
	{
		const auto identity = Quaternion::Identity();
		const auto leg = pose.ankle - pose.hip;
		const float lengthSquared = sole::Dot(leg, leg);
		if (!solver || lengthSquared < 1e-6f) return false;
		const auto bend = pose.knee - pose.hip;
		const auto pole = bend - sole::Scale(leg, sole::Dot(bend, leg) / lengthSquared);
		return solver(pose, hipWorld, kneeWorld, target, pole, hipCorrection, kneeCorrection, reached) &&
			sole::ValidRotation(hipCorrection) && sole::ValidRotation(kneeCorrection) &&
			WithinRotation(hipCorrection, identity, .98480775f) &&
			WithinRotation(kneeCorrection, identity, .98480775f);
	}

	inline const char* AnkleReadbackRejection(const Vector3& before, const Vector3& after,
		const Vector3& target, const Vector3& planeNormal, float beforeHeight) noexcept
	{
		const auto length = [](const Vector3& v) { return std::sqrt(sole::Dot(v, v)); };
		const float originalError = length(target - before);
		const float residual = length(target - after);
		const float travel = length(after - before);
		if (!(std::isfinite(residual) && residual <= (std::min)(.008f, originalError * .75f)))
			return "ankle_target_missed";
		if (!(std::isfinite(travel) && travel <= originalError + .008f))
			return "ankle_travel_exceeded";
		if (!(beforeHeight + sole::Dot(planeNormal, after - before) >= (std::min)(0.f, beforeHeight) - .001f))
			return "ankle_increases_penetration";
		return nullptr;
	}

	inline bool CanReachTarget(SolveFn solver, const SoleFootPose& pose, const Quaternion& hipWorld,
		const Quaternion& kneeWorld, const Vector3& target, const Vector3& planeNormal,
		float beforeHeight) noexcept
	{
		Quaternion hipCorrection, kneeCorrection;
		bool reached = false;
		if (!SolveLeg(solver, pose, hipWorld, kneeWorld, target, hipCorrection, kneeCorrection, reached)) return false;
		const auto hipDelta = hipWorld * hipCorrection * hipWorld.Inverse();
		const auto shinWorld = hipDelta * kneeWorld * kneeCorrection;
		const auto movedKnee = pose.hip + hipDelta.Rotate(pose.knee - pose.hip);
		const auto movedAnkle = movedKnee + (shinWorld * kneeWorld.Inverse()).Rotate(pose.ankle - pose.knee);
		return WithinRotation(shinWorld, kneeWorld, .96592583f) &&
			!AnkleReadbackRejection(pose.ankle, movedAnkle, target, planeNormal, beforeHeight);
	}

	// Fall back to the authored leg smoothly around an unreachable pose. Use
	// continuous source time so the fade survives seeks and reverse playback.
	inline float ReachWeight(std::span<const float> blocked, float time, float guardSeconds) noexcept
	{
		if (blocked.empty()) return 1.f;
		auto next = std::lower_bound(blocked.begin(), blocked.end(), time);
		float distance = next != blocked.end() ? *next - time : .10f + guardSeconds;
		if (next != blocked.begin()) distance = (std::min)(distance, time - *std::prev(next));
		const float t = std::clamp((distance - guardSeconds) / .080f, 0.f, 1.f);
		return t * t * t * (t * (t * 6.f - 15.f) + 10.f);
	}
}
