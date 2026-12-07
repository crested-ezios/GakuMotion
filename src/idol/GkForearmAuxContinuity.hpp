#pragma once

#include <algorithm>
#include <cmath>
#include "GkAuxChannelModel.hpp"

namespace GakuMotion::aux_model
{
	inline bool IsForearmBendSupport(const AuxChannelModel& channel) noexcept
	{
		return channel.kind == AuxModelKind::kTwistExact && channel.sourceAxis == 1 &&
			(channel.sourceHid == 15 || channel.sourceHid == 16);
	}

	inline float EvaluateForearmBendSupport(const AuxChannelModel& channel, Quaternion rotation) noexcept
	{
		const float normSquared = Quaternion::Dot(rotation, rotation);
		if (!std::isfinite(normSquared) || normSquared < 1e-8f) return channel.twistOffset;

		const float axial = rotation.y;
		const float projected = std::hypot(axial, rotation.w);
		const float confidence = projected / std::sqrt(normSquared);
		const auto smooth = [](float x)
		{
			x = std::clamp(x, 0.0f, 1.0f);
			return x * x * (3.0f - 2.0f * x);
		};
		// A pure half turn away from the hinge axis has no well-defined twist.
		// Avoid amplifying the tiny projection into a large auxiliary bend.
		const float axisWeight = smooth((confidence - 0.10f) / 0.25f);
		if (axisWeight == 0.0f) return channel.twistOffset;

		// The two branches represent the same orientation at the antipode.
		// Bring both to the same value with zero slope at the seam, preserving
		// the fitted curve for reliable twists through 150 degrees. No pose
		// history is needed, so seek, reverse playback and stepping agree.
		const float magnitude = 114.591559f * std::atan2(std::fabs(axial), std::fabs(rotation.w));
		const float edgeWeight = smooth((180.0f - magnitude) / 30.0f);
		const float signedAngle = std::signbit(axial) == std::signbit(rotation.w) ? magnitude : -magnitude;
		return channel.twistOffset + channel.coefficient * signedAngle * edgeWeight * axisWeight;
	}
}
