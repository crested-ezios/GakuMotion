#include "GkOzzTwoBoneIk.hpp"

#include "GkSoleMeasurement.hpp"
#include "ozz/animation/runtime/ik_two_bone_job.h"
#include "ozz/base/maths/simd_quaternion.h"

namespace GakuMotion::foot_ik
{
	namespace
	{
		Vector3 Cross(const Vector3& a, const Vector3& b) noexcept
		{
			return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
		}

		bool TryNormalize(Vector3& value) noexcept
		{
			const float squaredLength = sole::Dot(value, value);
			if (!std::isfinite(squaredLength) || squaredLength < 1e-8f) return false;
			value = sole::Scale(value, 1.f / std::sqrt(squaredLength));
			return true;
		}

		ozz::math::SimdFloat4 ToSimd(const Vector3& value)
		{
			return ozz::math::simd_float4::Load(value.x, value.y, value.z, 0.f);
		}

		ozz::math::Float4x4 RigidMatrix(const Vector3& position, const Quaternion& rotation)
		{
			return ozz::math::Float4x4::FromAffine(ToSimd(position),
				ozz::math::simd_float4::Load(rotation.x, rotation.y, rotation.z, rotation.w),
				ozz::math::simd_float4::one());
		}

		Quaternion ToQuaternion(const ozz::math::SimdQuaternion& value)
		{
			float components[4];
			ozz::math::StorePtrU(value.xyzw, components);
			return {components[0], components[1], components[2], components[3]};
		}
	}

	bool SolveOzzTwoBone(const SoleFootPose& pose, const Quaternion& hipRotation,
		const Quaternion& kneeRotation, const Vector3& target, const Vector3& pole,
		Quaternion& hipCorrection, Quaternion& kneeCorrection, bool& reached) noexcept
	{
		hipCorrection = Quaternion::Identity();
		kneeCorrection = Quaternion::Identity();
		reached = false;
		if (!pose.valid || !sole::ValidRotation(hipRotation) || !sole::ValidRotation(kneeRotation) ||
			!sole::Finite(pose.hip) || !sole::Finite(pose.knee) || !sole::Finite(pose.ankle) || !sole::Finite(target))
			return false;

		const Vector3 midPosition = pose.knee - pose.hip;
		const Vector3 endPosition = pose.ankle - pose.hip;
		const Vector3 relativeTarget = target - pose.hip;
		Vector3 upperDirection = midPosition;
		Vector3 lowerDirection = pose.ankle - pose.knee;
		Vector3 poleDirection = pole;
		Vector3 targetDirection = relativeTarget;
		if (!TryNormalize(upperDirection) || !TryNormalize(lowerDirection) ||
			!TryNormalize(poleDirection) || !TryNormalize(targetDirection))
			return false;

		// Positive hinge rotation opens the original bend. Skip chains without
		// a stable bend plane or whose pole is nearly aligned with the target.
		Vector3 openAxis = Cross(lowerDirection, upperDirection);
		const Vector3 poleNormal = Cross(targetDirection, poleDirection);
		if (sole::Dot(openAxis, openAxis) < 1e-4f || sole::Dot(poleNormal, poleNormal) < 1e-4f ||
			!TryNormalize(openAxis))
			return false;

		const Quaternion hipUnit = hipRotation.Normalized();
		const Quaternion kneeUnit = kneeRotation.Normalized();
		const Vector3 midAxis = kneeUnit.Inverse().Rotate(openAxis);
		// Keep all IK matrices in the same rigid frame, translated to the hip
		// to retain precision when the Unity scene is far from its origin.
		const auto startJoint = RigidMatrix({}, hipUnit);
		const auto midJoint = RigidMatrix(midPosition, kneeUnit);
		const auto endJoint = RigidMatrix(endPosition, Quaternion::Identity());

		ozz::math::SimdQuaternion startCorrection, midCorrection;
		bool targetReached = false;
		ozz::animation::IKTwoBoneJob job;
		job.start_joint = &startJoint;
		job.mid_joint = &midJoint;
		job.end_joint = &endJoint;
		job.target = ToSimd(relativeTarget);
		job.mid_axis = ToSimd(midAxis);
		job.pole_vector = ToSimd(poleDirection);
		// Preserve the source's extension. A fixed 95% soft zone can pull
		// an already-extended ankle back even for a tiny tangent correction.
		const auto length = [](const Vector3& v) { return std::sqrt(sole::Dot(v, v)); };
		const float extension = length(endPosition) / (length(midPosition) + length(pose.ankle - pose.knee));
		job.soften = std::clamp(extension + .005f, .95f, .999f);
		job.start_joint_correction = &startCorrection;
		job.mid_joint_correction = &midCorrection;
		job.reached = &targetReached;
		if (!job.Run()) return false;

		const auto start = ToQuaternion(startCorrection);
		const auto mid = ToQuaternion(midCorrection);
		if (!sole::ValidRotation(start) || !sole::ValidRotation(mid)) return false;
		hipCorrection = start.Normalized();
		kneeCorrection = mid.Normalized();
		reached = targetReached;
		return true;
	}
}
