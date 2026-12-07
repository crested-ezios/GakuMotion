#pragma once

#include <Windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace GakuMotion::SleeveVolume
{
	struct Recipe
	{
		uint32_t donor{}, axis{};
		float station{};
	};

	struct Motion
	{
		std::string title, clipHash, vmdHash;
		float sourceFps{};
		uint32_t frameCount{};
		std::vector<float> twoAngles;

		// The source upper and lower phase curves already have their reliable
		// sections unwrapped, so interpolation does not create a ±180° seam.
		bool Sample(float sourceFrame, std::array<float, 2>& angles) const
		{
			if (!std::isfinite(sourceFrame) || frameCount == 0 ||
				twoAngles.size() != static_cast<size_t>(frameCount) * 2)
				return false;
			const auto frame = std::clamp(sourceFrame, 0.f, static_cast<float>(frameCount - 1));
			const auto first = static_cast<size_t>(frame);
			const auto second = (std::min)(first + 1, static_cast<size_t>(frameCount - 1));
			const float fraction = frame - static_cast<float>(first);
			for (size_t axis = 0; axis < angles.size(); ++axis)
				angles[axis] = std::lerp(twoAngles[first * 2 + axis], twoAngles[second * 2 + axis], fraction);
			return true;
		}
	};

	struct Asset
	{
		uint32_t vertexCount{}, indexCount{}, boneCount{}, virtualCount{};
		std::string assetId, bodyName, meshName, sourceSha256, edge3Sha256, topologySha256, restOrderSha256;
		std::array<float, 3> boundsCenter{}, boundsExtent{};
		float response{}, opposingGate{};
		// Vec3, Vec3, Vec4, Vec2, and Vec2 in original vertex order.
		std::vector<float> positions, normals, tangents, uv0, uv1;
		// One original order triangle submesh with base vertex zero.
		std::vector<uint32_t> colorRgba, indices, originalSlots, edgeSlots;
		// Four slots per vertex, and sixteen row-major floats per original bone.
		std::vector<float> weights, bindPoses;
		std::vector<uint32_t> originalWeld, originalReps, weld, reps;
		std::vector<float> volumeMask, smoothMask;
		std::vector<std::string> boneNames;
		std::vector<Recipe> recipes;
		std::vector<Motion> motions;
	};

	namespace AssetDetail
	{
		inline constexpr std::array<char, 8> kMagic{'G','K','S','L','V','0','0','1'};
		inline constexpr std::string_view kPayloadHash = "6de694d3849aa4afe6082fa5e447c313be548f82eb9a013620d32d5802c9ec54";
		inline constexpr std::string_view kBundleHash = "115208b53729da558ab077085f22d7d21acda3aea04525a232bdd49257afabb9";
		inline constexpr std::string_view kEdgeHash = "b28ad18001360d47b156dfebe8eb53f8622a8d3177a0b47812f5e7e03fca9c79";
		inline constexpr std::string_view kTopologyHash = "9f52e9852fb781bdc1c8bef2d79eb8ca8e15a8fef6fe480afa3583914f639430";
		inline constexpr std::string_view kRestHash = "3a20f1ce588e76f4ec1673586f45ae4775166d33425bb06fbc2385af31220ac6";
		inline constexpr size_t kHeaderBytes = 8 + 4 + 32;
		inline constexpr size_t kMaximumFileBytes = 8u * 1024 * 1024;

		inline bool PayloadMatches(std::span<const uint8_t> bytes, std::span<const uint8_t> headerDigest)
		{
			struct Algorithm
			{
				BCRYPT_ALG_HANDLE value = nullptr;
				~Algorithm() { if (value) BCryptCloseAlgorithmProvider(value, 0); }
			} algorithm;
			struct Hash
			{
				BCRYPT_HASH_HANDLE value = nullptr;
				~Hash() { if (value) BCryptDestroyHash(value); }
			} hash;
			std::array<uint8_t, 32> digest{};
			if (BCryptOpenAlgorithmProvider(&algorithm.value, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0 ||
				BCryptCreateHash(algorithm.value, &hash.value, nullptr, 0, nullptr, 0, 0) < 0 ||
				BCryptHashData(hash.value, const_cast<PUCHAR>(bytes.data()), static_cast<ULONG>(bytes.size()), 0) < 0 ||
				BCryptFinishHash(hash.value, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0 ||
				!std::equal(digest.begin(), digest.end(), headerDigest.begin(), headerDigest.end()))
				return false;
			constexpr char hex[] = "0123456789abcdef";
			for (size_t i = 0; i < digest.size(); ++i)
				if (kPayloadHash[2*i] != hex[digest[i] >> 4] || kPayloadHash[2*i+1] != hex[digest[i] & 15])
					return false;
			return true;
		}

		class Reader
		{
		public:
			explicit Reader(std::span<const uint8_t> bytes): m_remaining(bytes) {}
			bool Done() const { return m_remaining.empty(); }

			template<class T>
			bool Value(T& result)
			{
				static_assert(std::endian::native == std::endian::little);
				static_assert(std::is_same_v<T, uint32_t> || std::is_same_v<T, float>);
				if (m_remaining.size() < sizeof(result))
					return false;
				std::memcpy(&result, m_remaining.data(), sizeof(result));
				m_remaining = m_remaining.subspan(sizeof(result));
				if constexpr (std::is_same_v<T, float>)
					return std::isfinite(result);
				else
					return true;
			}

			template<class T>
			bool Array(std::vector<T>& result, size_t count)
			{
				static_assert(std::is_same_v<T, uint32_t> || std::is_same_v<T, float>);
				if (count > m_remaining.size() / sizeof(T))
					return false;
				const auto bytes = count * sizeof(T);
				result.resize(count);
				std::memcpy(result.data(), m_remaining.data(), bytes);
				m_remaining = m_remaining.subspan(bytes);
				if constexpr (std::is_same_v<T, float>)
					return std::all_of(result.begin(), result.end(), [](float v) { return std::isfinite(v); });
				else
					return true;
			}

			bool Text(std::string& result)
			{
				uint32_t length{};
				if (!Value(length) || length == 0 || length > 128 || length > m_remaining.size())
					return false;
				result.assign(reinterpret_cast<const char*>(m_remaining.data()), length);
				m_remaining = m_remaining.subspan(length);
				return std::all_of(result.begin(), result.end(), [](unsigned char c) { return c >= 32 && c < 127; });
			}

		private:
			std::span<const uint8_t> m_remaining;
		};

		inline bool AllBelow(const std::vector<uint32_t>& values, size_t limit)
		{
			return std::all_of(values.begin(), values.end(), [limit](uint32_t v) { return v < limit; });
		}

		inline bool ValidWeld(const std::vector<uint32_t>& map, const std::vector<uint32_t>& representatives)
		{
			if (!AllBelow(map, representatives.size()) || !AllBelow(representatives, map.size()))
				return false;
			for (size_t i = 0; i < representatives.size(); ++i)
				if (map[representatives[i]] != i)
					return false;
			return true;
		}

		inline bool ReadPayload(Reader& r, Asset& a)
		{
			uint32_t originalWeldCount{}, weldCount{}, motions{};
			if (!r.Value(a.vertexCount) || !r.Value(a.indexCount) || !r.Value(a.boneCount) ||
				!r.Value(a.virtualCount) || !r.Value(originalWeldCount) || !r.Value(weldCount) ||
				!r.Value(motions) || a.vertexCount != 17135 || a.indexCount != 74412 ||
				a.boneCount != 110 || a.virtualCount != 21 || motions != 2 ||
				!originalWeldCount || originalWeldCount > a.vertexCount || !weldCount || weldCount > a.vertexCount)
				return false;
			if (!r.Text(a.assetId) || !r.Text(a.bodyName) || !r.Text(a.meshName) ||
				!r.Text(a.sourceSha256) || !r.Text(a.edge3Sha256) || !r.Text(a.topologySha256) ||
				!r.Text(a.restOrderSha256) || a.assetId != "hski-schl-0000" ||
				a.bodyName != "mdl_chr_hski-schl-0000_body" || a.meshName != "Geo_Body" ||
				a.sourceSha256 != kBundleHash || a.edge3Sha256 != kEdgeHash ||
				a.topologySha256 != kTopologyHash || a.restOrderSha256 != kRestHash)
				return false;
			for (auto& v : a.boundsCenter)
				if (!r.Value(v)) return false;
			for (auto& v : a.boundsExtent)
				if (!r.Value(v) || v <= 0.f) return false;
			if (!r.Value(a.response) || !r.Value(a.opposingGate) || a.response != .22f || a.opposingGate != .55f)
				return false;
			const size_t v = a.vertexCount;
			if (!r.Array(a.positions, v*3) || !r.Array(a.normals, v*3) || !r.Array(a.tangents, v*4) ||
				!r.Array(a.uv0, v*2) || !r.Array(a.uv1, v*2) || !r.Array(a.colorRgba, v) ||
				!r.Array(a.indices, a.indexCount) || !r.Array(a.originalSlots, v*4) ||
				!r.Array(a.edgeSlots, v*4) || !r.Array(a.weights, v*4) || !r.Array(a.bindPoses, a.boneCount*16) ||
				!r.Array(a.originalWeld, v) || !r.Array(a.originalReps, originalWeldCount) ||
				!r.Array(a.weld, v) || !r.Array(a.reps, weldCount) ||
				!r.Array(a.volumeMask, v) || !r.Array(a.smoothMask, v) ||
				!AllBelow(a.indices, v) || !AllBelow(a.originalSlots, a.boneCount) ||
				!AllBelow(a.edgeSlots, a.boneCount + a.virtualCount) ||
				!ValidWeld(a.originalWeld, a.originalReps) || !ValidWeld(a.weld, a.reps))
				return false;
			a.boneNames.resize(a.boneCount);
			std::unordered_set<std::string> names;
			for (auto& label : a.boneNames)
				if (!r.Text(label) || !names.insert(label).second) return false;
			if (!names.contains("LeftForeArm_H") || !names.contains("RightForeArm_H") ||
				!names.contains("RightArm") || !names.contains("RightForeArm") || !names.contains("RightHand"))
				return false;
			a.recipes.resize(a.virtualCount);
			for (auto& recipe : a.recipes)
				if (!r.Value(recipe.donor) || !r.Value(recipe.axis) || !r.Value(recipe.station) ||
					recipe.donor >= a.boneCount || recipe.axis > 2 ||
					(recipe.station != .25f && recipe.station != .5f && recipe.station != .75f))
					return false;
			for (size_t i = 0, reshaped = 0; i < v; ++i)
			{
				if (a.smoothMask[i] < 0.f || a.smoothMask[i] > a.volumeMask[i] || a.volumeMask[i] > 1.f)
					return false;
				float mass = 0.f;
				bool changed = false;
				for (size_t j = 0; j < 4; ++j)
				{
					const auto index = 4*i+j;
					const auto old = a.originalSlots[index], modified = a.edgeSlots[index];
					const float q = a.weights[index];
					if (q < 0.f || q > 1.f) return false;
					mass += q;
					if (q == 0.f || old == modified) continue;
					if (modified < a.boneCount || a.recipes[modified-a.boneCount].donor != old ||
						a.boneNames[old].ends_with("ForeArm_H"))
						return false;
					changed = true;
				}
				if (std::abs(mass-1.f) > 1.e-6f)
					return false;
				reshaped += changed;
				if (i + 1 == v && reshaped != 22)
					return false;
			}
			a.motions.resize(motions);
			constexpr std::array<std::string_view, 2> titles{"Getcha!", "Whiplash"};
			constexpr std::array<std::string_view, 2> clipHashes{
				"21d82cd4f7260c033c5e63e3f737475e76b19cbda7e06626f31a7b9ecb1763d0",
				"5c180b3f3f286d3aa57d7b86543f50ef8ef5ac80fc3226927ea52859af372ea0"};
			constexpr std::array<std::string_view, 2> vmdHashes{
				"4b10147d1d48f47819c40a61cce88f8dd6e55d60cb1dc28e15b1531ea752d020",
				"6b700c0cf1deccc1acc43187332f0f278c52fdf3916a51c6acf2a4afb7a93bf0"};
			constexpr std::array<uint32_t, 2> frameCounts{6893,5541};
			for (size_t i = 0; i < a.motions.size(); ++i)
			{
				auto& motion = a.motions[i];
				if (!r.Text(motion.title) || !r.Text(motion.clipHash) || !r.Text(motion.vmdHash) ||
					motion.title != titles[i] || motion.clipHash != clipHashes[i] || motion.vmdHash != vmdHashes[i] ||
					!r.Value(motion.sourceFps) || !r.Value(motion.frameCount) || motion.sourceFps != 30.f ||
					motion.frameCount != frameCounts[i] ||
					!r.Array(motion.twoAngles, static_cast<size_t>(motion.frameCount)*2))
					return false;
			}
			return r.Done();
		}
	}

	inline bool LoadAsset(const std::filesystem::path& path, Asset& out, std::string& error)
	{
		using namespace AssetDetail;
		try
		{
			std::ifstream file(path, std::ios::binary | std::ios::ate);
			if (!file)
			{
				error = "sleeve fixture unavailable";
				return false;
			}
			const auto length = file.tellg();
			if (length < static_cast<std::streamoff>(kHeaderBytes) ||
				length > static_cast<std::streamoff>(kMaximumFileBytes))
			{
				error = "sleeve fixture size invalid";
				return false;
			}
			std::vector<uint8_t> bytes(static_cast<size_t>(length));
			file.seekg(0);
			if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(length)) ||
				!std::equal(kMagic.begin(), kMagic.end(), bytes.begin()))
			{
				error = "sleeve fixture signature or read failed";
				return false;
			}
			uint32_t payloadBytes{};
			std::memcpy(&payloadBytes, bytes.data()+kMagic.size(), sizeof(payloadBytes));
			const std::span<const uint8_t> all(bytes);
			const auto payload = all.subspan(kHeaderBytes);
			if (payload.size() != payloadBytes ||
				!PayloadMatches(payload, all.subspan(kMagic.size()+sizeof(payloadBytes), 32)))
			{
				error = "sleeve fixture length or pinned SHA-256 mismatch";
				return false;
			}
			Reader reader(payload);
			Asset candidate;
			if (!ReadPayload(reader, candidate))
			{
				error = "sleeve fixture structure invalid";
				return false;
			}
			out = std::move(candidate);
			error.clear();
			return true;
		}
		catch (const std::exception& ex)
		{
			error = ex.what();
			return false;
		}
	}
}
