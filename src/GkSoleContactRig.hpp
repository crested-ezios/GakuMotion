#pragma once

#include "GkSoleMeasurement.hpp"
#include <span>

namespace GakuMotion::foot_ik
{
	inline constexpr std::array LegHids{0, 1, 3, 5, 2, 4, 6};
	inline constexpr std::array LegParents{-1, 0, 1, 2, 0, 4, 5};

	struct ContactLegRotations
	{
		Quaternion hip, knee;
	};

	// Read-only rigid replay of the calibrated actor's authored leg motion.
	// Offsets are measured in metres in the actual parent rotation frame, so
	// uniformly scaled rigs preserve their live leg lengths.
	struct ContactRig
	{
		std::array<size_t, LegHids.size()> indices{};
		std::array<Vector3, LegHids.size()> offsets{};
		std::array<Quaternion, LegHids.size()> parentFrames{};
		Vector3 rootOrigin;
		Quaternion translationBasis, rotationBasis;
		bool localStream{};

		bool Predict(const Vector3& root, std::span<const Quaternion> rotations,
			std::array<SoleFootPose, 2>& feet, std::array<ContactLegRotations, 2>* legRotations = nullptr) const noexcept
		{
			if (!sole::Finite(root)) return false;
			std::array<Vector3, LegHids.size()> positions{};
			std::array<Quaternion, LegHids.size()> world{};
			positions[0] = rootOrigin + translationBasis.Rotate(root);
			for (size_t i = 0; i < indices.size(); ++i)
			{
				if (indices[i] >= rotations.size() || !sole::ValidRotation(rotations[indices[i]])) return false;
				const auto q = rotations[indices[i]].Normalized();
				const int parent = LegParents[i];
				if (parent >= 0) positions[i] = positions[parent] + world[parent].Rotate(offsets[i]);
				world[i] = (parent >= 0 && localStream ? world[parent] * parentFrames[i] : rotationBasis) * q;
			}
			for (int side = 0; side < 2; ++side)
			{
				const int first = 1 + 3 * side;
				// Shoe points are calibrated in the rigid foot frame. Source
				// toe animation is not needed to evaluate those points.
				feet[side] = {true, positions[first], positions[first + 1], positions[first + 2],
					positions[first + 2], world[first + 2].Normalized()};
				if (legRotations) (*legRotations)[side] = {world[first].Normalized(), world[first + 1].Normalized()};
			}
			return true;
		}
	};

	inline bool CanAnalyzeClip(const MotionClip& clip)
	{
		return clip.version >= 2 && clip.total_frames >= 3 && clip.total_frames <= 54000 &&
			clip.fps >= 12.f && clip.fps <= 240.f && clip.bone_count != 0 &&
			clip.root_positions.size() == clip.total_frames && clip.bones.size() == clip.bone_count &&
			clip.bone_rotations.size() == static_cast<size_t>(clip.total_frames) * clip.bone_count;
	}
}
