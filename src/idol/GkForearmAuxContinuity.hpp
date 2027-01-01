#pragma once

#include <algorithm>
#include <cmath>
#include "GkAuxChannelModel.hpp"
#include "GkMotionData.hpp"
#include <array>
#include <limits>
#include <vector>

namespace GakuMotion::aux_model
{
	// The fitted upper-arm channels use a rotation vector. At a half turn the
	// shortest quaternion changes hemisphere and the vector reverses direction.
	// Both representatives are already outside the fitted radii (140/148 deg)
	// past 150 degrees. Blend their bounded predictions only in that band.
	inline float BlendUpperArmHalfTurn(const AuxChannelModel& channel, const Quaternion& canonical,
	                                   float boundedAngle) noexcept
	{
		constexpr float limit = 0.2588190451f; // cos(150 degrees / 2)
		if (channel.kind != AuxModelKind::kPolySurrogate ||
		    (channel.sourceHid != 13 && channel.sourceHid != 14) || canonical.w >= limit)
			return boundedAngle;

		const Quaternion opposite(-canonical.x, -canonical.y, -canonical.z, -canonical.w);
		const float other = std::clamp(EvaluateAuxAngleDeg(channel, opposite), -180.f, 180.f);
		// Canonical w >= 0. Smoothstep from weight 0 to 1/2 at the seam.
		// Use the signed local angles: wrapping their difference would create
		// another branch cut whenever the two predictions differ by 180 deg.
		const float t = 0.5f * (1.f - canonical.w / limit);
		const float blend = t * t * (3.f - 2.f * t);
		return (1.f - blend) * boundedAngle + blend * other;
	}

	inline bool IsForearmBendSupport(const AuxChannelModel& channel) noexcept
	{
		return channel.kind == AuxModelKind::kTwistExact && channel.sourceAxis == 1 &&
			(channel.sourceHid == 15 || channel.sourceHid == 16);
	}

	inline bool IsWristTwistSupport(const AuxChannelModel& channel) noexcept
	{
		return channel.kind == AuxModelKind::kTwistExact && channel.sourceAxis == 0 &&
			(channel.sourceHid == 17 || channel.sourceHid == 18);
	}

	inline bool IsAuxTwistContinuityChannel(const AuxChannelModel& channel) noexcept
	{
		return IsForearmBendSupport(channel) || IsWristTwistSupport(channel);
	}

	// Fractional twist is not periodic: +180 and -180 describe the same hand
	// but not the same helper. Resolve the turn from authored keys, never the
	// last displayed frame (which depends on playback direction and seeks).
	struct WristTwistTrack
	{
		std::vector<float> phase;
		float pitch{};
		static constexpr float missing = std::numeric_limits<float>::quiet_NaN();

		void Build(const MotionClip& clip, int handHid, Quaternion rest, float localPitch = 0.f)
		{
			phase.clear();
			pitch = localPitch;
			// Anchor the turn AFTER local X edits. Otherwise returning the
			// unedited track to zero can switch branches mid-rotation.
			const float offset = std::isfinite(pitch) ? std::fmod(pitch, 360.f) : 0.f;
			const size_t count = clip.bone_count;
			if (!count || clip.bones.size() != count || clip.total_frames > clip.bone_rotations.size() / count)
				return;
			size_t hand = count, arm = count;
			for (size_t i = 0; i < count; ++i)
			{
				if (clip.bones[i].humanoid_id == handHid) hand = i;
				if (clip.bones[i].humanoid_id == handHid - 2) arm = i;
			}
			if (hand == count || (!clip.IsLocalDeltaStream() && arm == count)) return;

			phase.reserve(clip.total_frames);
			float previous = offset;
			for (size_t f = 0; f < clip.total_frames; ++f)
			{
				const auto* row = clip.bone_rotations.data() + f * count;
				Quaternion q = row[hand];
				if (!clip.IsLocalDeltaStream()) q = row[arm].Inverse() * (q * rest);
				const float projection = q.x * q.x + q.w * q.w;
				if (!(projection > 0.01f) || !std::isfinite(projection))
				{
					phase.push_back(missing);
					previous = offset;
					continue;
				}
				// atan2 of the double angle is invariant under q -> -q.
				const float principal = 57.2957795f * std::atan2(2.f * q.x * q.w, q.w * q.w - q.x * q.x);
				float lifted = previous + std::remainder(principal + offset - previous, 360.f);
				// Re-anchor at neutral after a complete revolution. The helper
				// has already converged to the principal branch here.
				if (std::fabs(lifted) >= 360.f) lifted = std::remainder(lifted, 360.f);
				phase.push_back(lifted);
				previous = lifted;
			}
		}

		float Reference(float frame) const noexcept
		{
			if (phase.empty() || !std::isfinite(frame)) return missing;
			const float pos = std::clamp(frame, 0.f, static_cast<float>(phase.size() - 1));
			const size_t i = static_cast<size_t>(pos);
			const float a = phase[i];
			if (i + 1 == phase.size() || pos == static_cast<float>(i)) return a;
			const float b = phase[i + 1];
			if (!std::isfinite(a)) return b;
			if (!std::isfinite(b)) return a;
			return a + (pos - static_cast<float>(i)) * std::remainder(b - a, 360.f);
		}
	};

	using WristReferences = std::array<float, 2>;

	inline float EvaluateAuxTwistContinuity(const AuxChannelModel& channel, Quaternion rotation,
	                                        float reference = WristTwistTrack::missing) noexcept
	{
		const float normSquared = Quaternion::Dot(rotation, rotation);
		if (!std::isfinite(normSquared) || normSquared < 1e-8f) return channel.twistOffset;

		const float axial = (channel.sourceAxis == 0)
			                    ? rotation.x
			                    : ((channel.sourceAxis == 1) ? rotation.y : rotation.z);
		const float projected = std::hypot(axial, rotation.w);
		const float confidence = projected / std::sqrt(normSquared);
		const auto smooth = [](float x)
		{
			x = std::clamp(x, 0.0f, 1.0f);
			return x * x * (3.0f - 2.0f * x);
		};
		// A pure half turn away from the calibrated twist axis has no well-defined twist.
		// Avoid amplifying the tiny projection into a large auxiliary rotation.
		const float axisWeight = smooth((confidence - 0.10f) / 0.25f);
		if (axisWeight == 0.0f) return channel.twistOffset;

		const float magnitude = 114.591559f * std::atan2(std::fabs(axial), std::fabs(rotation.w));
		const float signedAngle = std::signbit(axial) == std::signbit(rotation.w) ? magnitude : -magnitude;
		if (IsWristTwistSupport(channel) && std::isfinite(reference))
		{
			// Read the actual post-override hand pose. Only the integer number of
			// turns comes from the track. Preserve the fitted slope across 180.
			const float residual = std::remainder(signedAngle - reference, 360.f);
			// World/quaternion overrides can be antipodal to the authored
			// rotation. Smooth only this ambiguous residual, not the hand turn.
			float twist = reference + residual * smooth((180.f - std::fabs(residual)) / 30.f);
			// At 240 degrees the largest adjacent twist is still under a
			// quarter-turn (0.3667 * 240 = 88). For complete revolutions return
			// to the neutral branch over the remaining arc, with continuous slope
			// and a bounded hand-helper speed (<1.51 degrees per input degree).
			constexpr float start = 240.f, span = 360.f - start, ease = 10.f;
			const float t = std::clamp(std::fabs(reference) - start, 0.f, span);
			const float travel = t < ease ? t * t / (2.f * ease) : t > span - ease
				? span - ease - (span - t) * (span - t) / (2.f * ease) : t - ease * .5f;
			twist -= std::copysign(360.f * travel / (span - ease), reference);
			return channel.twistOffset + channel.coefficient * twist * axisWeight;
		}
		// Without authored wrist keys (or for elbow bend), keep the original
		// stateless seam treatment. Isolated poses cannot identify a turn.
		const float edgeWeight = smooth((180.0f - magnitude) / 30.0f);
		return channel.twistOffset + channel.coefficient * signedAngle * edgeWeight * axisWeight;
	}

	inline float EvaluateForearmBendSupport(const AuxChannelModel& channel, Quaternion rotation) noexcept
	{
		return EvaluateAuxTwistContinuity(channel, rotation);
	}
}
