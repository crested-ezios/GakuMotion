
#pragma once

#include "GkSleeveGeometryProfile.hpp"
#include "GkSleeveVolumeTrialMath.hpp"

#include <map>

namespace GakuMotion::SleeveVolume
{
	struct SleeveCorrectionRig
	{
		std::array<size_t, 3> joints{};
		std::array<Vec3, 2> sourceAxes{};
		Vec3 restWristAxis{};
		size_t helper{};
	};

	struct SleeveCorrectionDrive
	{
		uint32_t side;
		Recipe recipe;
	};

	struct SleeveCorrection
	{
		GeometryProfile geometry;
		std::vector<Vertex> original;
		std::vector<Matrix> binds;
		std::array<SleeveCorrectionRig, 2> arms;
		std::array<std::vector<float>, 2> upperWeights;
		std::vector<SleeveCorrectionDrive> drives;
		Kernel kernel;
	};

	inline bool PrepareSleeveCorrection(SleeveCorrection& result, std::span<const uint8_t> data)
	{
		const auto& mesh = result.geometry;
		if (data.size() < 16 || data.size() > 12 * 1024 * 1024 ||
			std::memcmp(data.data(), "GKSRCP01", 8) != 0) return false;
		AssetDetail::Reader recipe{data.subspan(8)};
		uint32_t vertexCount;
		std::vector<uint32_t> edgeSlots;
		if (!recipe.Value(vertexCount) || vertexCount != mesh.vertexCount ||
			!recipe.Array(edgeSlots, size_t(vertexCount) * 4) ||
			!recipe.Array(result.upperWeights[0], vertexCount) ||
			!recipe.Array(result.upperWeights[1], vertexCount)) return false;
		uint32_t driveCount;
		if (!recipe.Value(driveCount) || driveCount > 512 ||
			size_t(mesh.boneCount) + driveCount >= UINT16_MAX ||
			!AssetDetail::AllBelow(edgeSlots, size_t(mesh.boneCount) + driveCount)) return false;
		result.drives.resize(driveCount);
		for (auto& [side, drive] : result.drives)
			if (!recipe.Value(side) || side > 1 || !recipe.Value(drive.donor) || drive.donor >= mesh.boneCount ||
				!recipe.Value(drive.axis) || drive.axis > 2 || !recipe.Value(drive.station) ||
				(drive.station != .25f && drive.station != .50f && drive.station != .75f)) return false;
		if (!recipe.Done()) return false;

		result.binds.resize(mesh.boneCount);
		for (size_t i = 0; i < result.binds.size(); ++i)
			std::copy_n(mesh.bindPoses.begin() + i * 16, 12, result.binds[i].m.begin());
		std::array<Vec3, 2> bindElbows{};
		std::array<std::array<size_t, 6>, 2> coverageBones{};
		const std::array<std::string_view, 6> roles{
			"Arm", "ForeArm", "ForeArm_H", "Arm_H", "Arm_Roll_H", "ForeArm_Roll_H"
		};
		for (size_t side = 0; side < result.arms.size(); ++side)
		{
			const std::string prefix = side == 0 ? "Left" : "Right";
			const auto find = [&](std::string_view role) {
				return static_cast<size_t>(std::find(mesh.boneNames.begin(), mesh.boneNames.end(),
					prefix + std::string(role)) - mesh.boneNames.begin());
			};
			auto& arm = result.arms[side];
			arm.joints = {find("Arm"), find("ForeArm"), find("Hand")};
			arm.helper = find("ForeArm_H");
			if (arm.helper >= result.binds.size() ||
				std::any_of(arm.joints.begin(), arm.joints.end(), [&](size_t i) { return i >= result.binds.size(); }))
				return false;
			for (size_t role = 0; role < roles.size(); ++role)
				coverageBones[side][role] = find(roles[role]);
			const auto& upper = result.binds[arm.joints[0]];
			const auto& lower = result.binds[arm.joints[1]];
			const auto& hand = result.binds[arm.joints[2]];
			auto& elbow = bindElbows[side];
			Vec3 wrist{};
			if (!InverseSkinOffset(lower, Origin(lower) * -1.f, elbow) ||
				!InverseSkinOffset(hand, Origin(hand) * -1.f, wrist) ||
				!Axis({}, upper.Apply(elbow), arm.sourceAxes[0]) ||
				!Axis({}, lower.Apply(wrist), arm.sourceAxes[1]) ||
				!Axis(elbow, wrist, arm.restWristAxis)) return false;
		}
		for (const auto& [side, drive] : result.drives)
			if (drive.donor == result.arms[side].helper ||
				std::find(coverageBones[side].begin(), coverageBones[side].end(), drive.donor) ==
					coverageBones[side].end()) return false;

		std::vector<Vertex> edge(vertexCount);
		result.original.resize(vertexCount);
		// UV seams are welded for smoothing only when rest position and all
		// active skin influences match the reference armature's connectivity.
		std::map<std::array<uint32_t, 11>, uint32_t> weld;
		for (size_t i = 0; i < vertexCount; ++i)
		{
			auto& v = result.original[i];
			v.bind = {mesh.positions[3 * i], mesh.positions[3 * i + 1], mesh.positions[3 * i + 2]};
			float support = 0.f;
			for (size_t k = 0; k < 4; ++k)
			{
				v.slots[k] = static_cast<uint16_t>(mesh.originalSlots[4 * i + k]);
				v.weights[k] = mesh.weights[4 * i + k];
				if (v.weights[k] == 0.f) continue;
				const auto changed = edgeSlots[4 * i + k];
				if (changed != v.slots[k] &&
					(changed < mesh.boneCount || result.drives[changed - mesh.boneCount].recipe.donor != v.slots[k]))
					return false;
			}
			for (size_t side = 0; side < result.arms.size(); ++side)
			{
				float coverage = 0.f, helper = 0.f;
				for (size_t k = 0; k < 4; ++k)
				{
					if (std::find(coverageBones[side].begin(), coverageBones[side].end(), v.slots[k]) !=
						coverageBones[side].end()) coverage += v.weights[k];
					if (v.slots[k] == result.arms[side].helper) helper += v.weights[k];
				}
				const auto shift = v.bind - bindElbows[side];
				const float distance = std::sqrt(Dot(shift, shift));
				const float x = std::clamp((.075f - distance) / .040f, 0.f, 1.f);
				const float amount = x * x * (3.f - 2.f * x) * std::clamp((coverage - .80f) / .18f, 0.f, 1.f);
				v.volumeMask = (std::max)(v.volumeMask, amount);
				support = (std::max)(support, helper);
				const float transfer = result.upperWeights[side][i];
				if (transfer < 0.f || transfer > helper + 1.e-7f) return false;
			}
			v.smoothMask = v.volumeMask * (1.f - support * support * support);
			v.forearmAnchor = support >= 1.f - 1.e-7f;
			auto& e = edge[i];
			e = v;
			std::array<uint32_t, 11> key{
				std::bit_cast<uint32_t>(v.bind.x + 0.f), std::bit_cast<uint32_t>(v.bind.y + 0.f),
				std::bit_cast<uint32_t>(v.bind.z + 0.f)
			};
			std::array<std::pair<float, uint16_t>, 4> ordered{};
			for (size_t k = 0; k < 4; ++k)
				ordered[k] = {e.weights[k], static_cast<uint16_t>(edgeSlots[4 * i + k])};
			std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) {
				if (a.first != b.first) return a.first > b.first;
				return a.second < b.second;
			});
			for (size_t k = 0; k < 4; ++k)
			{
				e.weights[k] = ordered[k].first;
				e.slots[k] = ordered[k].second;
				if (e.weights[k] == 0.f) continue;
				key[3 + 2 * k] = e.slots[k];
				key[4 + 2 * k] = std::bit_cast<uint32_t>(e.weights[k]);
			}
			const auto [slot, inserted] = weld.try_emplace(key, static_cast<uint32_t>(weld.size()));
			e.weld = slot->second;
		}
		std::vector<Triangle> triangles;
		triangles.reserve(mesh.indices.size() / 3);
		for (size_t i = 0; i < mesh.indices.size(); i += 3)
		{
			const Triangle face{mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]};
			const auto a = edge[face[0]].weld, b = edge[face[1]].weld, c = edge[face[2]].weld;
			if (a != b && a != c && b != c) triangles.push_back(face);
		}
		return result.kernel.Prepare(edge, triangles);
	}

	inline bool PrepareSleeveCorrection(SleeveCorrection& result, const std::filesystem::path& recipePath)
	{
		std::ifstream file(recipePath, std::ios::binary | std::ios::ate);
		if (!file) return false;
		const auto bytes = file.tellg();
		if (bytes < 16 || bytes > 12 * 1024 * 1024) return false;
		std::vector<uint8_t> data(static_cast<size_t>(bytes));
		file.seekg(0);
		return file.read(reinterpret_cast<char*>(data.data()), bytes) && PrepareSleeveCorrection(result, std::span<const uint8_t>(data));
	}

	inline bool EvaluateSleeveCorrection(const SleeveCorrection& correction,
		std::span<const Matrix> posed, const std::array<float, 4>& phases, bool hasSource,
		std::vector<Vec3>& updated, size_t& changed, float& maxShift)
	{
		if (posed.size() != correction.binds.size()) return false;
		std::vector<Matrix> skin;
		skin.reserve(posed.size() + correction.drives.size());
		for (size_t i = 0; i < posed.size(); ++i)
			skin.push_back(Compose(posed[i], correction.binds[i]));
		std::array<std::array<Vec3, 2>, 2> pivot{}, axis{};
		std::array<std::array<float, 3>, 2> angles{};
		std::array<TwistTransfer, 2> transfer{};
		for (size_t side = 0; side < correction.arms.size(); ++side)
		{
			const auto& arm = correction.arms[side];
			const auto& joints = arm.joints;
			pivot[side] = {Origin(posed[joints[0]]), Origin(posed[joints[1]])};
			if (!Axis(pivot[side][0], pivot[side][1], axis[side][0]) ||
				!Axis(pivot[side][1], Origin(posed[joints[2]]), axis[side][1])) return false;
			const float upper = phases[2 * side], lower = phases[2 * side + 1];
			angles[side] = Edge3Angles(upper, lower);
			const auto& upperSkin = skin[joints[0]];
			const auto& lowerSkin = skin[joints[1]];
			if (!Detail::IsRigid(upperSkin) || !Detail::IsRigid(lowerSkin)) return false;
			const auto rotation = Detail::MatrixRotation(upperSkin).Conjugate()
				.Product(Detail::MatrixRotation(lowerSkin));
			const float projected = Dot(rotation.vector, arm.restWristAxis);
			const float magnitude = std::hypot(projected, rotation.scalar);
			const float degrees = 114.591559026f * std::atan2(std::abs(projected), std::abs(rotation.scalar));
			const float bend = std::acos(std::clamp(Dot(axis[side][0], axis[side][1]), -1.f, 1.f));
			// Fade when the arm is straight, follows the stock elbow hinge,
			// or axial extraction approaches its undefined/half-turn branch.
			// Valid deep bends keep
			// the original Blender transfer dose.
			const float strength = Ease(bend / .5235987756f) * Ease(degrees / 80.f) *
				Ease((magnitude - .10f) / .15f) * Ease((180.f - degrees) / 20.f);
			Vec3 carrierAxis{};
			if (!Axis(pivot[side][0], posed[joints[0]].Apply(arm.sourceAxes[0]), carrierAxis)) return false;
			const auto carrier = Compose(AxisRotation(pivot[side][0], carrierAxis, .8f * upper), upperSkin);
			transfer[side] = {arm.helper, carrier, correction.upperWeights[side], hasSource ? strength : 0.f};
		}
		for (const auto& [side, drive] : correction.drives)
		{
			const size_t segment = drive.axis == 0 ? 0 : 1;
			const auto spin = AxisRotation(pivot[side][segment], axis[side][segment],
				angles[side][drive.axis] * drive.station);
			skin.push_back(Compose(spin, skin[drive.donor]));
		}
		std::vector<Vec3> target, linear;
		if (!correction.kernel.Evaluate(skin, .125f, .0625f, target, linear)) return false;
		return ComposeCorrectedBind(correction.original, skin, target, transfer, updated, changed, maxShift);
	}
}
