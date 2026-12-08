#pragma once
#include "GkFootGrounding.hpp"
#include "GkMotionData.hpp"
#include <array>
#include <limits>

namespace GakuMotion
{
	struct ClipGroundLift
	{
		float markers{};
		float soles{};
	};

	// A single clip-wide translation, never a per-frame foot clamp: jumps survive.
	// Offsets are target Transform.localPosition values keyed by humanoid id.
	// The animated/bind hips translation and rotations are deliberately not inputs.
	inline bool ComputeClipGroundLift(const MotionClip& clip,
	                                  const std::array<Vector3, 21>& offsets,
	                                  const std::array<bool, 21>& present,
	                                  ClipGroundLift& lift,
	                                  const std::array<foot_grounding::Geometry, 2>& geometry = {})
	{
		lift = {};
		if (clip.version < 2 ||
			clip.total_frames == 0 || clip.root_positions.size() != clip.total_frames ||
			clip.bone_count != clip.bones.size() ||
			clip.bone_rotations.size() != size_t(clip.total_frames) * clip.bone_count)
			return false;
		std::array<int, 21> index;
		index.fill(-1);
		for (size_t i = 0; i < clip.bones.size(); ++i)
		{
			const int hid = clip.bones[i].humanoid_id;
			if (hid < 21) index[hid] = static_cast<int>(i);
		}
		constexpr int chain[] = {0, 1, 2, 3, 4, 5, 6, 19, 20};
		for (int hid : chain)
		{
			if (index[hid] < 0 || !present[hid]) return false;
			const auto& p = offsets[hid];
			if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return false;
			if (hid != 0 && p.x * p.x + p.y * p.y + p.z * p.z < 1e-10f) return false;
		}
		const bool hasSoles = clip.IsLocalDeltaStream() && geometry[0].valid && geometry[1].valid;
		float markerFloor = std::numeric_limits<float>::infinity();
		float soleFloor = std::numeric_limits<float>::infinity();
		for (size_t f = 0; f < clip.total_frames; ++f)
		{
			std::array<Quaternion, 21> world;
			std::array<Vector3, 21> pos;
			for (int hid : chain)
			{
				Quaternion local = clip.bone_rotations[f * clip.bone_count + index[hid]];
				float norm = Quaternion::Dot(local, local);
				if (!std::isfinite(norm) || norm < 1e-8f) return false;
				float inv = 1.0f / std::sqrt(norm);
				local = Quaternion(local.x * inv, local.y * inv, local.z * inv, local.w * inv);
				const int parent = GakumasParentHid(hid);
				world[hid] = (clip.format != MotionClip::Format::kGkClip || parent < 0)
					             ? local
					             : world[parent] * local;
				pos[hid] = parent < 0
					           ? clip.root_positions[f]
					           : pos[parent] + world[parent].Rotate(offsets[hid]);
				if (!std::isfinite(pos[hid].y)) return false;
				if (hid == 5 || hid == 6 || hid == 19 || hid == 20)
					markerFloor = std::min(markerFloor, pos[hid].y);
			}
			if (!hasSoles) continue;
			for (size_t side = 0; side < geometry.size(); ++side)
			{
				foot_grounding::LegPose leg;
				leg.ankle = pos[5 + side];
				leg.toe = pos[19 + side];
				leg.foot = world[5 + side];
				leg.toes = world[19 + side];
				soleFloor = std::min(soleFloor, foot_grounding::Measure(geometry[side], leg, 0.0f).Minimum());
			}
		}
		lift.markers = -markerFloor;
		lift.soles = std::isfinite(soleFloor) ? -soleFloor : lift.markers;
		return std::isfinite(lift.markers);
	}
} // namespace GakuMotion
