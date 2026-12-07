#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

namespace GakuMotion::SleeveVolume
{
	struct Vec3
	{
		float x{}, y{}, z{};

		Vec3 operator+(Vec3 v) const { return {x + v.x, y + v.y, z + v.z}; }
		Vec3 operator-(Vec3 v) const { return {x - v.x, y - v.y, z - v.z}; }
		Vec3 operator*(float n) const { return {x * n, y * n, z * n}; }
		Vec3& operator+=(Vec3 v) { return *this = *this + v; }
	};

	inline float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

	inline Vec3 Cross(Vec3 a, Vec3 b)
	{
		return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
	}

	inline bool IsFinite(Vec3 v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	struct Matrix
	{
		// Renderer-local affine, three rows of four elements.
		std::array<float, 12> m{};

		Vec3 Apply(Vec3 v) const
		{
			return {
				m[0] * v.x + m[1] * v.y + m[2] * v.z + m[3],
				m[4] * v.x + m[5] * v.y + m[6] * v.z + m[7],
				m[8] * v.x + m[9] * v.y + m[10] * v.z + m[11],
			};
		}
	};

	struct Vertex
	{
		Vec3 bind;
		std::array<uint16_t, 4> slots{};
		std::array<float, 4> weights{};
		uint32_t weld{};
		float volumeMask{}, smoothMask{};
		bool forearmAnchor{};
	};

	using Triangle = std::array<uint32_t, 3>;

	// Useful for writing a deformation back into the original four-slot mesh's
	// bind space. Pass original weights here if the target uses virtual leaves.
	inline Matrix LinearDeform(const Vertex& v, std::span<const Matrix> bones)
	{
		Matrix result;
		for (size_t i = 0; i < v.weights.size(); ++i)
		{
			if (v.weights[i] == 0.f) continue;
			for (size_t j = 0; j < result.m.size(); ++j)
				result.m[j] += v.weights[i] * bones[v.slots[i]].m[j];
		}
		return result;
	}

	namespace Detail
	{
		inline Vec3 Unit(Vec3 v)
		{
			const float s = Dot(v, v);
			return s > 1.e-20f ? v * (1.f / std::sqrt(s)) : Vec3{};
		}

		struct Quaternion
		{
			Vec3 vector;
			float scalar{};

			Quaternion operator*(float n) const { return {vector * n, scalar * n}; }

			Quaternion operator-(Quaternion q) const { return {vector - q.vector, scalar - q.scalar}; }

			Quaternion& operator+=(Quaternion q)
			{
				vector += q.vector;
				scalar += q.scalar;
				return *this;
			}

			float Inner(Quaternion q) const { return Dot(vector, q.vector) + scalar * q.scalar; }

			Quaternion Product(Quaternion q) const
			{
				return {
					q.vector * scalar + vector * q.scalar + Cross(vector, q.vector),
					scalar * q.scalar - Dot(vector, q.vector),
				};
			}

			Quaternion Conjugate() const { return {vector * -1.f, scalar}; }

			Vec3 Rotate(Vec3 value) const
			{
				const Vec3 bend = Cross(vector, value) * 2.f;
				return value + bend * scalar + Cross(vector, bend);
			}
		};

		inline Quaternion MatrixRotation(const Matrix& matrix)
		{
			const auto& m = matrix.m;
			const float trace = m[0] + m[5] + m[10];
			Quaternion q;
			if (trace > 0.f)
			{
				const float n = 2.f * std::sqrt(1.f + trace);
				q = {{(m[9] - m[6]) / n, (m[2] - m[8]) / n, (m[4] - m[1]) / n}, .25f * n};
			}
			else if (m[0] > m[5] && m[0] > m[10])
			{
				const float n = 2.f * std::sqrt(1.f + m[0] - m[5] - m[10]);
				q = {{.25f * n, (m[1] + m[4]) / n, (m[2] + m[8]) / n}, (m[9] - m[6]) / n};
			}
			else if (m[5] > m[10])
			{
				const float n = 2.f * std::sqrt(1.f + m[5] - m[0] - m[10]);
				q = {{(m[1] + m[4]) / n, .25f * n, (m[6] + m[9]) / n}, (m[2] - m[8]) / n};
			}
			else
			{
				const float n = 2.f * std::sqrt(1.f + m[10] - m[0] - m[5]);
				q = {{(m[2] + m[8]) / n, (m[6] + m[9]) / n, .25f * n}, (m[4] - m[1]) / n};
			}
			return q * (1.f / std::sqrt(q.Inner(q)));
		}

		struct DualQuaternion
		{
			Quaternion rotation;
			Quaternion translation;
		};

		inline DualQuaternion ToDual(const Matrix& matrix)
		{
			const Quaternion r = MatrixRotation(matrix);
			const auto& m = matrix.m;
			return {r, Quaternion{{m[3], m[7], m[11]}, 0.f}.Product(r) * .5f};
		}

		inline Vec3 VolumePoint(const Vertex& v, std::span<const DualQuaternion> palette, Vec3 fallback)
		{
			Quaternion r{}, t{};
			for (size_t i = 0; i < v.weights.size(); ++i)
			{
				if (v.weights[i] == 0.f) continue;
				const auto& q = palette[v.slots[i]];
				const float signedWeight = r.Inner(q.rotation) < 0.f ? -v.weights[i] : v.weights[i];
				r += q.rotation * signedWeight;
				t += q.translation * signedWeight;
			}
			const float norm = r.Inner(r);
			if (!(norm > 1.e-10f)) return fallback;
			const float n = 1.f / std::sqrt(norm);
			r = r * n;
			t = t * n;
			return r.Rotate(v.bind) + t.Product(r.Conjugate()).vector * 2.f;
		}

		struct Frame
		{
			Vec3 along, across, normal;
			float angle;

			Vec3 Inverse(Vec3 v) const { return {Dot(along, v), Dot(across, v), Dot(normal, v)}; }
			Vec3 Apply(Vec3 v) const { return along * v.x + across * v.y + normal * v.z; }
		};

		// A corner's orientation and angle provide a covariant local coordinate
		// chart for transporting rest-shape details after the Laplacian pass.
		inline Frame AtCorner(Vec3 middle, Vec3 a, Vec3 b)
		{
			const Vec3 e0 = Unit(b - middle);
			const Vec3 e1 = Unit(middle - a);
			const Vec3 turn = Cross(e0, e1);
			const Vec3 normal = Unit(turn);
			const Vec3 bisector = Unit(e0 + e1);
			if (Dot(normal, normal) < .5f || Dot(bisector, bisector) < .5f) return {};
			return {
				bisector, Cross(normal, bisector), normal,
				std::atan2(std::sqrt(Dot(turn, turn)), Dot(e0, e1)),
			};
		}

		inline bool IsRigid(const Matrix& matrix)
		{
			const auto& m = matrix.m;
			for (const float value : m)
				if (!std::isfinite(value)) return false;
			const Vec3 x{m[0], m[4], m[8]}, y{m[1], m[5], m[9]}, z{m[2], m[6], m[10]};
			constexpr float tolerance = .005f;
			return std::abs(Dot(x, x) - 1.f) < tolerance &&
			       std::abs(Dot(y, y) - 1.f) < tolerance &&
			       std::abs(Dot(z, z) - 1.f) < tolerance &&
			       std::abs(Dot(x, y)) < tolerance &&
			       std::abs(Dot(x, z)) < tolerance &&
			       std::abs(Dot(y, z)) < tolerance &&
			       Dot(Cross(x, y), z) > 0.f;
		}
	}

	class Kernel
	{
		struct Corner { uint32_t v, a, b; };
		std::vector<Vertex> vertices_;
		std::vector<Vec3> bind_;
		std::vector<uint32_t> representatives_;
		std::vector<std::vector<uint32_t>> neighbors_;
		std::vector<Corner> corners_;
		std::vector<uint32_t> smoothVertices_;
		std::vector<bool> volumeSlots_;
		uint16_t largestSlot_{};
		bool ready_{};

		void Smooth(std::vector<Vec3>& positions, float strength) const
		{
			std::vector<Vec3> updates(smoothVertices_.size());
			for (int pass = 0; pass < 5; ++pass)
			{
				for (size_t i = 0; i < updates.size(); ++i)
				{
					const uint32_t v = smoothVertices_[i];
					Vec3 offset{};
					for (const uint32_t adj : neighbors_[v]) offset += positions[adj] - positions[v];
					const float amount = .5f * strength * vertices_[representatives_[v]].smoothMask /
					                     static_cast<float>(neighbors_[v].size());
					updates[i] = positions[v] + offset * amount;
				}
				for (size_t i = 0; i < updates.size(); ++i)
					positions[smoothVertices_[i]] = updates[i];
			}
		}

	public:
		bool Prepare(std::span<const Vertex> vertices, std::span<const Triangle> triangles)
		{
			*this = Kernel{};
			if (vertices.empty() || triangles.empty() ||
			    vertices.size() > std::numeric_limits<uint32_t>::max()) return false;
			vertices_.assign(vertices.begin(), vertices.end());
			representatives_.assign(vertices.size(), UINT32_MAX);
			for (size_t i = 0; i < vertices.size(); ++i)
			{
				const auto& v = vertices[i];
				if (v.weld >= representatives_.size() || !IsFinite(v.bind) ||
				    !std::isfinite(v.volumeMask) || !std::isfinite(v.smoothMask) ||
				    v.volumeMask < 0.f || v.volumeMask > 1.f ||
				    v.smoothMask < 0.f || v.smoothMask > 1.f) return false;
				float total = 0.f;
				for (size_t j = 0; j < v.weights.size(); ++j)
				{
					const float weight = v.weights[j];
					if (!std::isfinite(weight) || weight < 0.f || weight > 1.f) return false;
					total += weight;
					if (weight > 0.f) largestSlot_ = std::max(largestSlot_, v.slots[j]);
				}
				if (std::abs(total - 1.f) > .00001f) return false;
				if (representatives_[v.weld] == UINT32_MAX)
					representatives_[v.weld] = static_cast<uint32_t>(i);
			}
			volumeSlots_.resize(static_cast<size_t>(largestSlot_) + 1);
			for (const auto& v : vertices_)
			{
				const auto& reference = vertices_[representatives_[v.weld]];
				if (v.bind.x != reference.bind.x || v.bind.y != reference.bind.y || v.bind.z != reference.bind.z ||
				    v.weights != reference.weights || v.volumeMask != reference.volumeMask ||
				    v.smoothMask != reference.smoothMask || v.forearmAnchor != reference.forearmAnchor) return false;
				for (size_t i = 0; i < v.weights.size(); ++i)
				{
					if (v.weights[i] == 0.f) continue;
					if (v.slots[i] != reference.slots[i]) return false;
					if (v.volumeMask > 0.f && !v.forearmAnchor) volumeSlots_[v.slots[i]] = true;
				}
			}
			while (!representatives_.empty() && representatives_.back() == UINT32_MAX)
				representatives_.pop_back();
			bind_.resize(representatives_.size());
			for (size_t i = 0; i < representatives_.size(); ++i)
			{
				if (representatives_[i] == UINT32_MAX) return false;
				bind_[i] = vertices_[representatives_[i]].bind;
			}

			std::unordered_map<uint64_t, unsigned> useCount;
			useCount.reserve(triangles.size() * 2);
			std::vector<Corner> corners;
			corners.reserve(triangles.size() * 3);
			for (const auto& triangle : triangles)
			{
				Triangle face;
				for (size_t i = 0; i < face.size(); ++i)
				{
					if (triangle[i] >= vertices_.size()) return false;
					face[i] = vertices_[triangle[i]].weld;
				}
				if (face[0] == face[1] || face[1] == face[2] || face[2] == face[0]) return false;
				for (size_t i = 0; i < face.size(); ++i)
				{
					const uint32_t a = face[i], b = face[(i + 1) % 3];
					const uint64_t edge = (uint64_t(std::min(a, b)) << 32) | std::max(a, b);
					++useCount[edge];
					corners.push_back({a, b, face[(i + 2) % 3]});
				}
			}
			neighbors_.resize(bind_.size());
			std::vector<bool> onBoundary(bind_.size());
			for (const auto& [edge, uses] : useCount)
			{
				const uint32_t a = static_cast<uint32_t>(edge >> 32), b = static_cast<uint32_t>(edge);
				neighbors_[a].push_back(b);
				neighbors_[b].push_back(a);
				if (uses == 1) onBoundary[a] = onBoundary[b] = true;
			}
			std::vector<bool> smoothable(bind_.size());
			for (size_t i = 0; i < bind_.size(); ++i)
			{
				const auto& v = vertices_[representatives_[i]];
				if (v.forearmAnchor || v.smoothMask == 0.f || onBoundary[i] || neighbors_[i].empty()) continue;
				std::sort(neighbors_[i].begin(), neighbors_[i].end());
				smoothVertices_.push_back(static_cast<uint32_t>(i));
				smoothable[i] = true;
			}
			for (const auto& c : corners)
				if (smoothable[c.v]) corners_.push_back(c);
			ready_ = true;
			return true;
		}

		bool Evaluate(std::span<const Matrix> bones, float volume, float smooth,
		              std::vector<Vec3>& posed, std::vector<Vec3>& linear) const
		{
			if (!ready_ || bones.size() <= largestSlot_ ||
			    !std::isfinite(volume) || !std::isfinite(smooth) ||
			    volume < 0.f || volume > 1.f || smooth < 0.f || smooth > 1.f ||
			    std::addressof(posed) == std::addressof(linear)) return false;
			std::vector<Detail::DualQuaternion> palette;
			if (volume > 0.f)
			{
				palette.resize(volumeSlots_.size());
				for (size_t i = 0; i < palette.size(); ++i)
				{
					if (!volumeSlots_[i]) continue;
					if (!Detail::IsRigid(bones[i])) return false;
					palette[i] = Detail::ToDual(bones[i]);
				}
			}

			std::vector<Vec3> uniquePose(bind_.size()), uniqueLinear(bind_.size());
			for (size_t i = 0; i < bind_.size(); ++i)
			{
				const auto& v = vertices_[representatives_[i]];
				const Vec3 base = LinearDeform(v, bones).Apply(v.bind);
				uniqueLinear[i] = base;
				const float mix = v.forearmAnchor ? 0.f : volume * v.volumeMask;
				uniquePose[i] = mix > 0.f ? base + (Detail::VolumePoint(v, palette, base) - base) * mix : base;
			}

			if (smooth > 0.f)
			{
				std::vector<Vec3> rest = bind_;
				Smooth(rest, smooth);
				Smooth(uniquePose, smooth);
				std::vector<Vec3> detail(bind_.size());
				std::vector<float> weights(bind_.size());
				for (const auto& c : corners_)
				{
					const auto reference = Detail::AtCorner(rest[c.v], rest[c.a], rest[c.b]);
					const auto current = Detail::AtCorner(uniquePose[c.v], uniquePose[c.a], uniquePose[c.b]);
					if (!(reference.angle > 0.f && current.angle > 0.f)) continue;
					const Vec3 coordinates = reference.Inverse(bind_[c.v] - rest[c.v]);
					detail[c.v] += current.Apply(coordinates) * current.angle;
					weights[c.v] += current.angle;
				}
				for (const uint32_t v : smoothVertices_)
					if (weights[v] > 1.e-8f) uniquePose[v] += detail[v] * (1.f / weights[v]);
			}

			linear.resize(vertices_.size());
			posed.resize(vertices_.size());
			for (size_t i = 0; i < vertices_.size(); ++i)
			{
				const uint32_t v = vertices_[i].weld;
				linear[i] = uniqueLinear[v];
				posed[i] = uniquePose[v];
				if (!IsFinite(linear[i]) || !IsFinite(posed[i])) return false;
			}
			return true;
		}
	};
}
