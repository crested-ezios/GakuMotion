#pragma once
#include "GkMotionData.hpp"
#include <array>
#include <limits>

namespace GakuMotion
{
	inline constexpr float kDefaultFootSoleClearanceM = 0.090f;
	inline constexpr float kDefaultToeSoleClearanceM = 0.030f;

	// A single clip-wide translation, never a per-frame foot clamp: jumps survive.
	// Offsets are target Transform.localPosition values keyed by humanoid id.
	// The animated/bind hips translation and rotations are deliberately not inputs.
	inline bool ComputeClipGroundLift(const MotionClip& clip,
	                                  const std::array<Vector3, 21>& offsets,
	                                  const std::array<bool, 21>& present,
	                                  float& lift,
	                                  float footSoleClearanceM = 0.0f,
	                                  float toeSoleClearanceM = 0.0f)
	{
		lift = 0.0f;
		if (!std::isfinite(footSoleClearanceM) || footSoleClearanceM < 0.0f ||
			!std::isfinite(toeSoleClearanceM) || toeSoleClearanceM < 0.0f)
			return false;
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
		float floor = std::numeric_limits<float>::infinity();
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
				if (hid == 5 || hid == 6)
					floor = std::min(floor, pos[hid].y - footSoleClearanceM);
				else if (hid == 19 || hid == 20)
					floor = std::min(floor, pos[hid].y - toeSoleClearanceM);
			}
		}
		lift = -floor;
		return std::isfinite(lift);
	}

	// Compensates vertical root motion on MMD-source kGkClip tracks (root_scale ~ 0.080)
	// whose pre-baked root_positions reflect the longer/differently proportioned MMD source
	// skeleton (~0.847 m legs with ~5 deg thigh/shin tilt). Matches target lowest ankle height
	// to `s * srcLowestAnkleY` (where s = tgtLegLen / srcLegLen), eliminating stance crouch
	// heel drift while preserving jumps proportionally and anchoring via sole/toe clearances.
	inline bool ComputeSourceMatchedRootY(const MotionClip& clip,
	                                      const std::array<Vector3, 21>& offsets,
	                                      const std::array<bool, 21>& present,
	                                      std::vector<float>& outRootY,
	                                      float& lift,
	                                      float footSoleClearanceM = 0.0f,
	                                      float toeSoleClearanceM = 0.0f)
	{
		outRootY.clear();
		lift = 0.0f;
		if (!std::isfinite(footSoleClearanceM) || footSoleClearanceM < 0.0f ||
			!std::isfinite(toeSoleClearanceM) || toeSoleClearanceM < 0.0f)
			return false;
		if (clip.format != MotionClip::Format::kGkClip || clip.version < 2 ||
			std::fabs(clip.root_scale - 0.080f) > 0.001f ||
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

		auto vecLen = [](const Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); };
		const float len3 = vecLen(offsets[3]);
		const float len5 = vecLen(offsets[5]);
		const float len4 = vecLen(offsets[4]);
		const float len6 = vecLen(offsets[6]);
		// Require the Gakumas limb local-axis convention (Left along -X, Right along +X)
		// matching the aligned mmd_source_skeleton frame below.
		if (offsets[3].x >= -0.5f * len3 || offsets[5].x >= -0.5f * len5 ||
			offsets[4].x <= 0.5f * len4 || offsets[6].x <= 0.5f * len6)
			return false;
		const float tgtLegLen = 0.5f * (len3 + len5 + len4 + len6);
		if (!std::isfinite(tgtLegLen) || tgtLegLen <= 0.20f) return false;

		const float rs = clip.root_scale;
		const Vector3 srcHipToL{-1.1601006f * rs, -1.2341871f * rs, -0.43321398f * rs};
		const Vector3 srcHipToR{+1.1601006f * rs, -1.2341871f * rs, -0.43321398f * rs};
		const Vector3 srcThighL{-5.467764f * rs, -0.18090807f * rs, +0.47388095f * rs};
		const Vector3 srcThighR{+5.467764f * rs, +0.18090692f * rs, -0.47388098f * rs};
		const Vector3 srcShinL{-5.073365f * rs, -0.42782426f * rs, +0.08642784f * rs};
		const Vector3 srcShinR{+5.0733647f * rs, +0.42782518f * rs, -0.08642757f * rs};
		const float srcLegLen = 0.5f * (vecLen(srcThighL) + vecLen(srcShinL) + vecLen(srcThighR) + vecLen(srcShinR));
		if (!std::isfinite(srcLegLen) || srcLegLen <= 0.20f) return false;
		const float scale = tgtLegLen / srcLegLen;

		auto normQuat = [](const Quaternion& q, Quaternion& out) -> bool
		{
			const float n = Quaternion::Dot(q, q);
			if (!std::isfinite(n) || n < 1e-8f) return false;
			const float inv = 1.0f / std::sqrt(n);
			out = Quaternion(q.x * inv, q.y * inv, q.z * inv, q.w * inv);
			return true;
		};

		outRootY.resize(clip.total_frames);
		float floor = std::numeric_limits<float>::infinity();
		for (size_t f = 0; f < clip.total_frames; ++f)
		{
			const size_t base = f * clip.bone_count;
			Quaternion qH, qLT, qLK, qLF, qRT, qRK, qRF;
			if (!normQuat(clip.bone_rotations[base + index[0]], qH) ||
				!normQuat(clip.bone_rotations[base + index[1]], qLT) ||
				!normQuat(clip.bone_rotations[base + index[3]], qLK) ||
				!normQuat(clip.bone_rotations[base + index[5]], qLF) ||
				!normQuat(clip.bone_rotations[base + index[2]], qRT) ||
				!normQuat(clip.bone_rotations[base + index[4]], qRK) ||
				!normQuat(clip.bone_rotations[base + index[6]], qRF))
			{
				outRootY.clear();
				return false;
			}
			const Quaternion wLT = qH * qLT;
			const Quaternion wLK = wLT * qLK;
			const Quaternion wLF = wLK * qLF;
			const Quaternion wRT = qH * qRT;
			const Quaternion wRK = wRT * qRK;
			const Quaternion wRF = wRK * qRF;

			const float dSrcAnkL = qH.Rotate(srcHipToL).y + wLT.Rotate(srcThighL).y + wLK.Rotate(srcShinL).y;
			const float dSrcAnkR = qH.Rotate(srcHipToR).y + wRT.Rotate(srcThighR).y + wRK.Rotate(srcShinR).y;
			const float srcLowAnkY = clip.root_positions[f].y + (std::min)(dSrcAnkL, dSrcAnkR);

			const float dTgtAnkL = qH.Rotate(offsets[1]).y + wLT.Rotate(offsets[3]).y + wLK.Rotate(offsets[5]).y;
			const float dTgtAnkR = qH.Rotate(offsets[2]).y + wRT.Rotate(offsets[4]).y + wRK.Rotate(offsets[6]).y;
			const float tgtLowAnkY = (std::min)(dTgtAnkL, dTgtAnkR);

			const float hipY = scale * srcLowAnkY - tgtLowAnkY;
			if (!std::isfinite(hipY))
			{
				outRootY.clear();
				return false;
			}
			outRootY[f] = hipY;

			const float dTgtToeL = dTgtAnkL + wLF.Rotate(offsets[19]).y;
			const float dTgtToeR = dTgtAnkR + wRF.Rotate(offsets[20]).y;
			const float ankLow = hipY + tgtLowAnkY;
			const float toeLow = hipY + (std::min)(dTgtToeL, dTgtToeR);
			const float frameFloor = (std::min)(ankLow - footSoleClearanceM, toeLow - toeSoleClearanceM);
			if (!std::isfinite(frameFloor))
			{
				outRootY.clear();
				return false;
			}
			floor = (std::min)(floor, frameFloor);
		}
		lift = -floor;
		if (!std::isfinite(lift))
		{
			outRootY.clear();
			lift = 0.0f;
			return false;
		}
		return true;
	}
} // namespace GakuMotion
