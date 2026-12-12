#pragma once

#include "GkSleeveGeometryProfile.hpp"

#include <atomic>
#include <compare>
#include <limits>
#include <map>

namespace GakuMotion::SleeveVolume
{
	namespace AutoRecipeDetail
	{
		constexpr std::array<std::string_view, 6> kArmRoles{
			"Arm", "Arm_H", "Arm_Roll_H", "ForeArm", "ForeArm_H", "ForeArm_Roll_H"
		};
		constexpr size_t kElbowSupportRole = 4;
		constexpr uint32_t kMissingBone = UINT32_MAX;

		struct Point
		{
			double x{}, y{}, z{};
			Point operator+(const Point& b) const { return {x + b.x, y + b.y, z + b.z}; }
			Point operator-(const Point& b) const { return {x - b.x, y - b.y, z - b.z}; }
			Point operator*(double s) const { return {x * s, y * s, z * s}; }
			double Dot(const Point& b) const { return x * b.x + y * b.y + z * b.z; }
			Point Cross(const Point& b) const { return {y*b.z - z*b.y, z*b.x - x*b.z, x*b.y - y*b.x}; }
			bool Normalize()
			{
				const double length = std::sqrt(Dot(*this));
				if (!(length > 1e-8) || !std::isfinite(length)) return false;
				*this = *this * (1. / length);
				return true;
			}
		};

		struct Mesh
		{
			std::span<const std::string> names;
			std::span<const float> points, weights, bind;
			std::span<const uint32_t> slots;
			size_t Vertices() const { return points.size() / 3; }

			uint32_t Bone(std::string_view name) const
			{
				const auto it = std::find(names.begin(), names.end(), name);
				return it == names.end() ? kMissingBone : static_cast<uint32_t>(it - names.begin());
			}

			bool Valid() const
			{
				return !names.empty() && names.size() <= GeometryDetail::kMaxBones &&
					!points.empty() && points.size() % 3 == 0 && Vertices() <= GeometryDetail::kMaxVertices &&
					bind.size() == 16 * names.size() && slots.size() == 4 * Vertices() &&
					weights.size() == slots.size() &&
					std::all_of(slots.begin(), slots.end(), [&](auto slot) { return slot < names.size(); }) &&
					std::all_of(weights.begin(), weights.end(), [](float w) { return std::isfinite(w) && w >= 0.f && w <= 1.f; });
			}

			bool RestOrigin(std::string_view name, Point& p) const
			{
				const uint32_t i = Bone(name);
				if (i == kMissingBone) return false;
				const auto* m = bind.data() + 16 * i;
				const Point a{m[0], m[4], m[8]}, b{m[1], m[5], m[9]}, c{m[2], m[6], m[10]};
				const Point t{-m[3], -m[7], -m[11]};
				const double det = a.Dot(b.Cross(c));
				if (!(std::abs(det) > 1e-8) || !std::isfinite(det)) return false;
				p = {t.Dot(b.Cross(c)) / det, t.Dot(c.Cross(a)) / det, t.Dot(a.Cross(b)) / det};
				return true;
			}
		};

		struct Chart
		{
			Point elbow, axial, up, normal;
			double scale{};
			std::array<uint32_t, kArmRoles.size()> bones{};

			bool SetUp(const Mesh& mesh, std::string_view side)
			{
				Point shoulder, spine, hips, left, right;
				const std::string prefix(side);
				if (!mesh.RestOrigin(prefix + "ForeArm", elbow) ||
					!mesh.RestOrigin(prefix + "Arm", shoulder) ||
					!mesh.RestOrigin("Spine2", spine) ||
					(!mesh.RestOrigin("Hips", hips) && !mesh.RestOrigin("Spine", hips)) ||
					!mesh.RestOrigin("LeftArm", left) || !mesh.RestOrigin("RightArm", right))
					return false;
				axial = elbow - shoulder;
				scale = std::sqrt(axial.Dot(axial));
				Point torso = spine - hips;
				Point across = right - left;
				if (!axial.Normalize() || !torso.Normalize() || !across.Normalize()) return false;
				Point front = across.Cross(torso);
				if (!front.Normalize()) return false;
				up = torso - axial * torso.Dot(axial);
				if (!up.Normalize()) return false;
				normal = front - axial * front.Dot(axial) - up * front.Dot(up);
				if (!normal.Normalize()) return false;
				for (size_t i = 0; i < kArmRoles.size(); ++i)
					bones[i] = mesh.Bone(prefix + std::string(kArmRoles[i]));
				return bones[kElbowSupportRole] != kMissingBone;
			}

			Point Map(const Mesh& mesh, size_t v) const
			{
				const Point p{mesh.points[3 * v], mesh.points[3 * v + 1], mesh.points[3 * v + 2]};
				const auto d = p - elbow;
				return {d.Dot(axial) / scale, d.Dot(up) / scale, d.Dot(normal) / scale};
			}

			size_t Role(uint32_t bone) const
			{
				return static_cast<size_t>(std::find(bones.begin(), bones.end(), bone) - bones.begin());
			}
		};

		struct MaterialKey
		{
			std::array<int64_t, 3> position;
			std::array<std::pair<std::string_view, float>, 4> influences{};
			auto operator<=>(const MaterialKey&) const = default;
		};

		inline MaterialKey MakeKey(const Mesh& mesh, size_t vertex, const Point& p,
			std::span<const std::string> canonicalNames)
		{
			MaterialKey key{{std::llround(p.x * 1e10), std::llround(p.y * 1e10), std::llround(p.z * 1e10)}};
			for (size_t j = 0; j < 4; ++j)
			{
				const size_t i = 4 * vertex + j;
				if (mesh.weights[i] > 0.f)
					key.influences[j] = {canonicalNames[mesh.slots[i]], mesh.weights[i]};
			}
			std::sort(key.influences.begin(), key.influences.end());
			return key;
		}

		struct NearestPoint
		{
			std::array<uint32_t, 3> vertices{};
			std::array<double, 3> weights{};
			double distanceSquared = (std::numeric_limits<double>::infinity)();
			size_t tieBreak = SIZE_MAX;

			void Consider(const Point& p, const std::array<Point, 3>& triangle,
				const std::array<uint32_t, 3>& ids, const std::array<double, 3>& bary, size_t rank)
			{
				const Point surface = triangle[0] * bary[0] + triangle[1] * bary[1] + triangle[2] * bary[2];
				const auto delta = surface - p;
				const auto sq = delta.Dot(delta);
				if (sq < distanceSquared || (sq == distanceSquared && rank < tieBreak))
				{
					vertices = ids;
					weights = bary;
					distanceSquared = sq;
					tieBreak = rank;
				}
			}
		};

		inline NearestPoint FindNearest(const Point& p, std::span<const std::array<uint32_t, 3>> faces,
			std::span<const Point> positions)
		{
			NearestPoint closest;
			for (size_t f = 0; f < faces.size(); ++f)
			{
				const auto ids = faces[f];
				const std::array<Point, 3> triangle{positions[ids[0]], positions[ids[1]], positions[ids[2]]};
				const Point y = triangle[1] - triangle[0], z = triangle[2] - triangle[0], d = p - triangle[0];
				const double yy = y.Dot(y), zz = z.Dot(z), yz = y.Dot(z), py = d.Dot(y), pz = d.Dot(z);
				const double denominator = yy * zz - yz * yz;
				if (denominator > 1e-16)
				{
					const double q = (zz * py - yz * pz) / denominator;
					const double r = (yy * pz - yz * py) / denominator;
					if (q >= 0. && r >= 0. && 1. - q - r >= 0.)
						closest.Consider(p, triangle, ids, {1. - q - r, q, r}, f);
				}
				const std::array<std::pair<size_t, size_t>, 3> edges{{{0,1},{0,2},{1,2}}};
				for (size_t edge = 0; edge < edges.size(); ++edge)
				{
					const auto [a, b] = edges[edge];
					const auto v = triangle[b] - triangle[a];
					const auto s = std::clamp((p - triangle[a]).Dot(v) / (std::max)(v.Dot(v), 1e-16), 0., 1.);
					std::array<double, 3> bary{};
					bary[a] = 1. - s;
					bary[b] = s;
					closest.Consider(p, triangle, ids, bary, (edge + 1) * faces.size() + f);
				}
			}
			return closest;
		}

		struct Drive
		{
			uint32_t side{}, donor{}, axis{};
			float station{};
		};

		struct Field
		{
			std::vector<Point> points;
			std::vector<std::array<uint32_t, 3>> faces;
			std::map<MaterialKey, uint32_t> exact;
			std::array<std::vector<double>, kArmRoles.size()> votes;
			std::vector<double> twist;
			size_t categories{};
			double support{};
		};

		inline bool BuildField(const Asset& source, std::span<const float> upper, Field& field)
		{
			const Mesh mesh{source.boneNames, source.positions, source.weights, source.bindPoses, source.originalSlots};
			Chart chart;
			if (!mesh.Valid() || !chart.SetUp(mesh, "Right") || upper.size() != mesh.Vertices() ||
				source.indices.empty() || source.indices.size() % 3 != 0 || source.edgeSlots.size() != mesh.slots.size() ||
				source.recipes.size() > 128 || !AssetDetail::AllBelow(source.indices, mesh.Vertices()) ||
				!AssetDetail::AllBelow(source.edgeSlots, mesh.names.size() + source.recipes.size()))
				return false;
			for (const auto& r : source.recipes)
				if (r.donor >= mesh.names.size() || r.axis > 2 ||
					(r.station != .25f && r.station != .5f && r.station != .75f))
					return false;

			const auto vertices = mesh.Vertices();
			field.categories = source.recipes.size() + 1;
			for (auto& labelVotes : field.votes)
				labelVotes.resize(vertices * field.categories);
			field.points.reserve(vertices);
			field.twist.resize(vertices);
			std::vector<bool> arm(vertices), edited(vertices);
			for (uint32_t v = 0; v < vertices; ++v)
			{
				const auto p = chart.Map(mesh, v);
				if (!(std::abs(p.x) < 1e4 && std::abs(p.y) < 1e4 && std::abs(p.z) < 1e4)) return false;
				field.points.push_back(p);
				field.exact.try_emplace(MakeKey(mesh, v, p, mesh.names), v);
				double coverage = 0., donor = 0.;
				for (size_t j = 0; j < 4; ++j)
				{
					const auto i = 4 * v + j;
					if (mesh.weights[i] <= 0.f) continue;
					const auto role = chart.Role(mesh.slots[i]);
					const auto label = source.edgeSlots[i];
					edited[v] = edited[v] || label != mesh.slots[i];
					if (role >= kArmRoles.size()) continue;
					coverage += mesh.weights[i];
					if (role == kElbowSupportRole) donor += mesh.weights[i];
					const size_t category = label < mesh.names.size() ? 0 : label - mesh.names.size() + 1;
					field.votes[role][v * field.categories + category] += mesh.weights[i];
				}
				arm[v] = coverage > .5;
				if (!std::isfinite(upper[v]) || upper[v] < 0.f || upper[v] > donor + 1e-7) return false;
				field.twist[v] = donor > 0. ? upper[v] / donor : 0.;
			}
			std::vector<double> support;
			for (size_t f = 0; f < source.indices.size(); f += 3)
			{
				const std::array<uint32_t, 3> ids{source.indices[f], source.indices[f + 1], source.indices[f + 2]};
				if (!std::all_of(ids.begin(), ids.end(), [&](auto v) { return std::abs(field.points[v].x) < .48; }) ||
					!std::any_of(ids.begin(), ids.end(), [&](auto v) { return arm[v]; }))
					continue;
				field.faces.push_back(ids);
				if (std::any_of(ids.begin(), ids.end(), [&](auto v) { return edited[v]; }))
					for (size_t j = 0; j < 3; ++j)
					{
						const auto edge = field.points[ids[j]] - field.points[ids[(j + 1) % 3]];
						support.push_back(std::sqrt(edge.Dot(edge)));
					}
			}
			if (field.faces.empty() || support.empty()) return false;
			std::sort(support.begin(), support.end());
			field.support = (support[(support.size() - 1) / 2] + support[support.size() / 2]) * .5;
			return field.support > 0.;
		}

		template<class T>
		void Append(std::vector<uint8_t>& output, std::span<const T> values)
		{
			static_assert(std::endian::native == std::endian::little && std::is_trivially_copyable_v<T>);
			const auto bytes = std::as_bytes(values);
			if (bytes.empty()) return;
			const auto* start = reinterpret_cast<const uint8_t*>(bytes.data());
			output.insert(output.end(), start, start + bytes.size());
		}
	}

	// The authored reference is shared by every outfit. The target only needs its
	// ordered live geometry and bind palette. A recipe contains no song or actor IDs.
	inline bool CompileSleeveRecipe(const Asset& reference, std::span<const float> referenceUpper,
		const GeometryProfile& target, std::vector<uint8_t>& output, std::string& error)
	{
		using namespace AutoRecipeDetail;
		const auto fail = [&](const char* why) { error = why; return false; };
		Field field;
		if (!BuildField(reference, referenceUpper, field))
			return fail("authored sleeve reference is invalid");
		const Mesh mesh{target.boneNames, target.positions, target.weights, target.bindPoses, target.originalSlots};
		if (!mesh.Valid() || mesh.Vertices() != target.vertexCount || mesh.names.size() != target.boneCount)
			return fail("target sleeve geometry or weights are invalid");

		std::vector<uint32_t> adjusted(target.originalSlots);
		std::array<std::vector<float>, 2> upper{
			std::vector<float>(mesh.Vertices()), std::vector<float>(mesh.Vertices())
		};
		std::vector<Drive> drives;
		std::vector<double> vote(field.categories);
		bool changed = false;
		for (const uint32_t side : {1u, 0u})
		{
			const std::string prefix = side == 1 ? "Right" : "Left";
			Chart chart;
			if (!chart.SetUp(mesh, prefix) || mesh.Bone(prefix + "Hand") == kMissingBone)
				return fail("target arm or torso bind chart is unavailable");
			std::vector<std::string> canonicalNames(mesh.names.begin(), mesh.names.end());
			if (side == 0)
				for (auto& name : canonicalNames)
					if (name.starts_with("Left")) name.replace(0, 4, "Right");
			std::vector<uint32_t> remap(field.categories, kMissingBone);
			for (size_t i = 0; i < reference.recipes.size(); ++i)
			{
				const auto& r = reference.recipes[i];
				const auto& sourceBone = reference.boneNames[r.donor];
				if (!sourceBone.starts_with("Right")) continue;
				const auto donor = mesh.Bone(prefix + sourceBone.substr(5));
				if (donor == kMissingBone) continue;
				remap[1 + i] = static_cast<uint32_t>(mesh.names.size() + drives.size());
				drives.push_back({side, donor, r.axis, r.station});
			}
			for (size_t v = 0; v < mesh.Vertices(); ++v)
			{
				std::array<size_t, 4> roles{};
				float donor = 0.f;
				bool affectsArm = false;
				for (size_t j = 0; j < 4; ++j)
				{
					const size_t slot = 4 * v + j;
					roles[j] = mesh.weights[slot] > 0.f ? chart.Role(mesh.slots[slot]) : kArmRoles.size();
					affectsArm = affectsArm || roles[j] < kArmRoles.size();
					if (roles[j] == kElbowSupportRole)
						donor += mesh.weights[slot];
				}
				if (!affectsArm) continue;
				const Point p = chart.Map(mesh, v);
				if (!(std::abs(p.x) < 1e4 && std::abs(p.y) < 1e4 && std::abs(p.z) < 1e4))
					return fail("target arm chart produced nonfinite or out-of-range coordinates");
				if (std::abs(p.x) >= .48) continue;
				const auto matched = field.exact.find(MakeKey(mesh, v, p, canonicalNames));
				const auto nearest = matched == field.exact.end() ? FindNearest(p, field.faces, field.points)
					: NearestPoint{{matched->second, matched->second, matched->second}, {1., 0., 0.}, 0., 0};
				double transfer = 0.;
				for (size_t j = 0; j < 3; ++j)
					transfer += nearest.weights[j] * field.twist[nearest.vertices[j]];
				upper[side][v] = static_cast<float>(donor * transfer);
				changed = changed || upper[side][v] > 0.f;
				if (nearest.distanceSquared > field.support * field.support) continue;
				for (size_t j = 0; j < 4; ++j)
				{
					const auto role = roles[j];
					if (role >= kArmRoles.size()) continue;
					double total = 0.;
					for (size_t category = 0; category < vote.size(); ++category)
					{
						vote[category] = 0.;
						for (size_t a = 0; a < 3; ++a)
							vote[category] += nearest.weights[a] * field.votes[role][nearest.vertices[a] * vote.size() + category];
						total += vote[category];
					}
					const auto strongest = std::max_element(vote.begin(), vote.end());
					const auto station = remap[strongest - vote.begin()];
					if (station != kMissingBone && *strongest > .5 * total)
					{
						adjusted[4 * v + j] = station;
						changed = true;
					}
				}
			}
		}
		if (!changed) return fail("no compatible sleeve influence field was found");

		std::vector<uint8_t> result{'G','K','S','R','C','P','0','1'};
		Append(result, std::span<const uint32_t>(&target.vertexCount, 1));
		Append(result, std::span<const uint32_t>(adjusted));
		for (const auto& weights : upper)
			Append(result, std::span<const float>(weights));
		const auto count = static_cast<uint32_t>(drives.size());
		Append(result, std::span<const uint32_t>(&count, 1));
		for (const auto& drive : drives)
		{
			const std::array<uint32_t, 3> key{drive.side, drive.donor, drive.axis};
			Append(result, std::span<const uint32_t>(key));
			Append(result, std::span<const float>(&drive.station, 1));
		}
		output = std::move(result);
		error.clear();
		return true;
	}

	inline bool WriteSleeveRecipeCache(const std::filesystem::path& path,
		std::span<const uint8_t> payload, std::string& error)
	{
		std::error_code status;
		if (!path.parent_path().empty())
			std::filesystem::create_directories(path.parent_path(), status);
		if (status)
		{
			error = "cannot create sleeve recipe cache directory: " + status.message();
			return false;
		}
		static std::atomic<uint64_t> sequence{};
		auto staging = path;
		staging += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(++sequence) + L".tmp";
		std::ofstream file(staging, std::ios::binary | std::ios::trunc);
		file.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
		file.close();
		if (!file || !MoveFileExW(staging.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
		{
			error = "cannot publish sleeve recipe cache";
			std::filesystem::remove(staging, status);
			return false;
		}
		error.clear();
		return true;
	}
}
