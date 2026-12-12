#pragma once

#include "GkSleeveVolumeAsset.hpp"

namespace GakuMotion::SleeveVolume
{
	struct GeometryView
	{
		uint32_t vertexCount{}, boneCount{};
		int32_t indexFormat{-1}; // A legacy fixture uses its source renderer's format.
		std::span<const uint32_t> submeshIndexCounts, indices, colorRgba, originalSlots;
		std::span<const float> positions, normals, tangents, uv0, uv1, weights, bindPoses;
		std::span<const std::string> boneNames;
	};

	struct GeometryProfile
	{
		uint32_t vertexCount{}, boneCount{};
		int32_t indexFormat{};
		std::string payloadSha256;
		std::vector<uint32_t> submeshIndexCounts, indices, colorRgba, originalSlots;
		std::vector<float> positions, normals, tangents, uv0, uv1, weights, bindPoses;
		std::vector<std::string> boneNames;

		GeometryView View() const
		{
			return {vertexCount, boneCount, indexFormat, submeshIndexCounts, indices, colorRgba,
				originalSlots, positions, normals, tangents, uv0, uv1, weights, bindPoses, boneNames};
		}
	};

	namespace GeometryDetail
	{
		inline constexpr std::array<char, 8> kMagic{'G','K','M','E','S','H','0','1'};
		inline constexpr size_t kHeaderBytes = 8 + 4 + 32;
		inline constexpr size_t kMaxProfileBytes = 32u * 1024 * 1024;
		inline constexpr uint32_t kMaxVertices = 225'000;
		inline constexpr uint32_t kMaxIndices = 1'500'000;
		inline constexpr uint32_t kMaxBones = 1024;

		inline bool ComputeDigest(std::span<const uint8_t> bytes, std::array<uint8_t, 32>& hash)
		{
			struct Algorithm
			{
				BCRYPT_ALG_HANDLE handle{};
				~Algorithm() { if (handle) BCryptCloseAlgorithmProvider(handle, 0); }
			} algorithm;
			if (BCryptOpenAlgorithmProvider(&algorithm.handle, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0 ||
				BCryptHash(algorithm.handle, nullptr, 0, const_cast<PUCHAR>(bytes.data()),
					static_cast<ULONG>(bytes.size()), hash.data(), static_cast<ULONG>(hash.size())) < 0)
				return false;
			return true;
		}

		inline std::string DigestText(const std::array<uint8_t, 32>& hash)
		{
			constexpr auto digits = "0123456789abcdef";
			std::string hex;
			hex.reserve(hash.size()*2);
			for (const auto part : hash)
			{
				hex.push_back(digits[part >> 4]);
				hex.push_back(digits[part & 15]);
			}
			return hex;
		}

		inline bool CheckDigest(std::span<const uint8_t> bytes, std::span<const uint8_t> expected, std::string& hex)
		{
			std::array<uint8_t, 32> hash{};
			if (!ComputeDigest(bytes, hash) || !std::equal(hash.begin(), hash.end(), expected.begin(), expected.end()))
				return false;
			hex = DigestText(hash);
			return true;
		}

		inline bool ReadProfile(AssetDetail::Reader& reader, GeometryProfile& p)
		{
			uint32_t totalIndices{}, submeshes{}, format{};
			if (!reader.Value(p.vertexCount) || p.vertexCount == 0 || p.vertexCount > kMaxVertices ||
				!reader.Value(p.boneCount) || p.boneCount == 0 || p.boneCount > kMaxBones ||
				!reader.Value(totalIndices) || totalIndices == 0 || totalIndices > kMaxIndices ||
				!reader.Value(submeshes) || submeshes == 0 || submeshes > 32 ||
				!reader.Value(format) || format > 1 ||
				!reader.Array(p.submeshIndexCounts, submeshes))
				return false;
			p.indexFormat = static_cast<int32_t>(format);
			size_t sum = 0;
			for (const auto count : p.submeshIndexCounts)
			{
				if (count == 0 || count % 3 != 0 || count > totalIndices - sum) return false;
				sum += count;
			}
			const size_t v = p.vertexCount;
			if (sum != totalIndices ||
				!reader.Array(p.positions, v*3) || !reader.Array(p.normals, v*3) ||
				!reader.Array(p.tangents, v*4) || !reader.Array(p.uv0, v*2) || !reader.Array(p.uv1, v*2) ||
				!reader.Array(p.colorRgba, v) || !reader.Array(p.indices, totalIndices) ||
				!reader.Array(p.originalSlots, v*4) || !reader.Array(p.weights, v*4) ||
				!reader.Array(p.bindPoses, static_cast<size_t>(p.boneCount)*16) ||
				!AssetDetail::AllBelow(p.indices, format == 0 ? (std::min)(v, size_t{65536}) : v) ||
				!AssetDetail::AllBelow(p.originalSlots, p.boneCount))
				return false;
			for (size_t vertex = 0; vertex < v; ++vertex)
			{
				float weightSum = 0.f;
				for (size_t s = 0; s < 4; ++s)
				{
					const auto weight = p.weights[4*vertex+s];
					if (weight < 0.f || weight > 1.f) return false;
					weightSum += weight;
				}
				if (std::abs(weightSum-1.f) > 1.e-5f) return false;
			}
			for (size_t bone = 0; bone < p.boneCount; ++bone)
			{
				const auto* b = p.bindPoses.data()+16*bone;
				for (size_t i = 12; i < 16; ++i)
					if (std::abs(b[i] - (i == 15 ? 1.f : 0.f)) > 1.e-5f) return false;
				const auto determinant = b[0]*(b[5]*b[10]-b[6]*b[9]) -
					b[1]*(b[4]*b[10]-b[6]*b[8]) + b[2]*(b[4]*b[9]-b[5]*b[8]);
				if (!std::isfinite(determinant) || std::abs(determinant) < 1.e-8f) return false;
			}
			p.boneNames.resize(p.boneCount);
			std::unordered_set<std::string> names;
			for (auto& name : p.boneNames)
				if (!reader.Text(name) || !names.insert(name).second) return false;
			return reader.Done();
		}
	}

	inline bool SerializeGeometryProfile(GeometryProfile& profile, std::vector<uint8_t>& bytes, std::string& error)
	{
		using namespace GeometryDetail;
		bytes.clear();
		bytes.insert(bytes.end(), kMagic.begin(), kMagic.end());
		bytes.resize(kHeaderBytes);
		const auto append = [&]<typename T>(std::span<const T> values) {
			if (values.empty()) return;
			const auto* first = reinterpret_cast<const uint8_t*>(values.data());
			bytes.insert(bytes.end(), first, first + values.size_bytes());
		};
		const uint32_t dims[] = {profile.vertexCount, profile.boneCount,
			static_cast<uint32_t>(profile.indices.size()), static_cast<uint32_t>(profile.submeshIndexCounts.size()),
			static_cast<uint32_t>(profile.indexFormat)};
		append(std::span<const uint32_t>(dims));
		append(std::span<const uint32_t>(profile.submeshIndexCounts));
		append(std::span<const float>(profile.positions));
		append(std::span<const float>(profile.normals));
		append(std::span<const float>(profile.tangents));
		append(std::span<const float>(profile.uv0));
		append(std::span<const float>(profile.uv1));
		append(std::span<const uint32_t>(profile.colorRgba));
		append(std::span<const uint32_t>(profile.indices));
		append(std::span<const uint32_t>(profile.originalSlots));
		append(std::span<const float>(profile.weights));
		append(std::span<const float>(profile.bindPoses));
		for (const auto& bone : profile.boneNames)
		{
			const auto length = static_cast<uint32_t>(bone.size());
			append(std::span<const uint32_t>(&length, 1));
			append(std::span<const char>(bone.data(), bone.size()));
		}
		if (bytes.size() > kMaxProfileBytes) { error = "live sleeve profile exceeds byte limit"; return false; }
		const auto payload = std::span<const uint8_t>(bytes).subspan(kHeaderBytes);
		AssetDetail::Reader reader(payload);
		GeometryProfile proof;
		std::array<uint8_t, 32> digest{};
		if (!ReadProfile(reader, proof) || !ComputeDigest(payload, digest))
		{
			error = "live GPU bytes do not represent a compatible mesh and skin";
			return false;
		}
		const auto length = static_cast<uint32_t>(payload.size());
		std::memcpy(bytes.data() + kMagic.size(), &length, sizeof(length));
		std::memcpy(bytes.data() + kMagic.size() + sizeof(length), digest.data(), digest.size());
		profile.payloadSha256 = DigestText(digest);
		return true;
	}

	inline bool LoadGeometryProfile(const std::filesystem::path& path, GeometryProfile& output, std::string& error)
	{
		using namespace GeometryDetail;
		try
		{
			std::ifstream file(path, std::ios::binary | std::ios::ate);
			const auto size = file ? static_cast<std::streamoff>(file.tellg()) : -1;
			if (size <= static_cast<std::streamoff>(kHeaderBytes) ||
				size > static_cast<std::streamoff>(kMaxProfileBytes))
			{
				error = "local sleeve geometry is missing or has invalid size";
				return false;
			}
			std::vector<uint8_t> bytes(static_cast<size_t>(size));
			file.seekg(0);
			if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())) ||
				!std::equal(kMagic.begin(), kMagic.end(), bytes.begin()))
			{
				error = "local sleeve geometry signature or read failed";
				return false;
			}
			uint32_t payloadSize{};
			std::memcpy(&payloadSize, bytes.data()+kMagic.size(), sizeof(payloadSize));
			const std::span<uint8_t> data(bytes);
			const auto payload = data.subspan(kHeaderBytes);
			GeometryProfile parsed;
			if (payloadSize != payload.size() ||
				!CheckDigest(payload, data.subspan(kMagic.size()+sizeof(payloadSize), 32), parsed.payloadSha256))
			{
				error = "local sleeve geometry payload length or digest differs";
				return false;
			}
			AssetDetail::Reader reader(payload);
			if (!ReadProfile(reader, parsed))
			{
				error = "local sleeve geometry structure is invalid";
				return false;
			}
			output = std::move(parsed);
			error.clear();
			return true;
		}
		catch (const std::exception& ex)
		{
			error = ex.what();
			return false;
		}
	}

	inline size_t LoadGeometryProfiles(const std::filesystem::path& directory,
		std::vector<GeometryProfile>& profiles, std::vector<std::string>& warnings)
	{
		constexpr size_t byteBudget = 256u * 1024 * 1024;
		constexpr size_t profileBudget = 128;
		std::error_code ec;
		std::vector<std::filesystem::directory_entry> files;
		for (auto it = std::filesystem::directory_iterator(directory, ec);
			!ec && it != std::filesystem::directory_iterator{}; it.increment(ec))
		{
			std::error_code typeError;
			if (it->path().extension() == ".gkmesh" && it->is_regular_file(typeError))
				files.push_back(*it);
		}
		if (ec && ec != std::errc::no_such_file_or_directory)
			warnings.push_back("could not list local sleeve profiles: " + ec.message());
		std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.path() < b.path(); });
		const auto initial = profiles.size();
		size_t total = 0;
		for (const auto& file : files)
		{
			if (profiles.size() - initial >= profileBudget)
			{
				warnings.push_back("local sleeve profile count exceeds the load budget");
				break;
			}
			ec.clear();
			const auto bytes = file.file_size(ec);
			if (!ec && bytes > byteBudget - total)
			{
				warnings.push_back("local sleeve profiles exceed the load memory budget");
				break;
			}
			GeometryProfile profile;
			std::string error;
			if (!LoadGeometryProfile(file.path(), profile, error))
			{
				const auto name = file.path().filename().u8string();
				warnings.push_back(std::string(name.begin(), name.end()) + ": " + error);
				continue;
			}
			if (std::none_of(profiles.begin(), profiles.end(),
				[&](const auto& old) { return old.payloadSha256 == profile.payloadSha256; }))
			{
				if (!ec) total += static_cast<size_t>(bytes);
				profiles.push_back(std::move(profile));
			}
		}
		return profiles.size() - initial;
	}
}
