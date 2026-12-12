#pragma once

#include "GkMotionData.hpp"

namespace GakuMotion
{
	struct SoleFootPose;

	namespace foot_ik
	{
		// Inputs are world-space positions, unit rotations and a knee pole
		// direction. Right-multiply the outputs onto the hip and knee locals.
		bool SolveOzzTwoBone(const SoleFootPose& pose, const Quaternion& hipRotation,
			const Quaternion& kneeRotation, const Vector3& target, const Vector3& pole,
			Quaternion& hipCorrection, Quaternion& kneeCorrection, bool& reached) noexcept;
	}
}
