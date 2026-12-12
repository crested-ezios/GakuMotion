#pragma once

#include "GkSleeveVolumeAsset.hpp"

#include <charconv>
#include <locale>
#include <sstream>

namespace GakuMotion::SleeveVolume
{
	inline bool LoadUpperTwistWeights(const std::filesystem::path& path, const Asset& asset,
		std::vector<float>& weights, std::string& error)
	{
		constexpr size_t vertexCount = 17135;
		constexpr size_t transferCount = 99;
		constexpr auto maxFileBytes = static_cast<std::streamoff>(4096);
		const auto fail = [&](const char* message) {
			error = message;
			return false;
		};
		const auto donor = std::find(asset.boneNames.begin(), asset.boneNames.end(), "RightForeArm_H");
		if (asset.assetId != "hski-schl-0000" || asset.meshName != "Geo_Body" ||
			asset.restOrderSha256 != AssetDetail::kRestHash || asset.vertexCount != vertexCount ||
			asset.originalSlots.size() != 4 * vertexCount || asset.weights.size() != 4 * vertexCount ||
			donor == asset.boneNames.end())
			return fail("upper twist weights require the verified pink school uniform");
		const auto donorIndex = static_cast<uint32_t>(donor - asset.boneNames.begin());
		std::ifstream file(path, std::ios::binary | std::ios::ate);
		if (!file) return fail("upper twist weights are unavailable");
		const auto size = file.tellg();
		if (size <= 0 || size > maxFileBytes) return fail("upper twist weight file size is invalid");
		std::string contents(static_cast<size_t>(size), '\0');
		file.seekg(0);
		if (!file.read(contents.data(), static_cast<std::streamsize>(contents.size())))
			return fail("upper twist weights could not be read");
		std::istringstream input(contents);
		input.imbue(std::locale::classic());
		std::string magic, count;
		if (!(input >> magic >> count) || magic != "GKUpperTwist01" || count != "99")
			return fail("upper twist weight header differs from the verified format");
		std::vector<float> parsed(vertexCount);
		size_t previous = 0;
		for (size_t i = 0; i < transferCount; ++i)
		{
			std::string indexText, weightText;
			if (!(input >> indexText >> weightText))
				return fail("upper twist weight entries are truncated");
			size_t vertex = 0;
			float weight = 0.f;
			const auto indexEnd = indexText.data() + indexText.size();
			const auto weightEnd = weightText.data() + weightText.size();
			const auto indexResult = std::from_chars(indexText.data(), indexEnd, vertex);
			const auto weightResult = std::from_chars(weightText.data(), weightEnd, weight);
			if (indexResult.ec != std::errc{} || indexResult.ptr != indexEnd ||
				weightResult.ec != std::errc{} || weightResult.ptr != weightEnd ||
				vertex >= vertexCount || (i && vertex <= previous) ||
				!std::isfinite(weight) || !(weight > 0.f))
				return fail("upper twist weights contain an invalid vertex or transfer");
			float available = 0.f;
			for (size_t slot = 4 * vertex; slot < 4 * (vertex + 1); ++slot)
				if (asset.originalSlots[slot] == donorIndex)
					available += asset.weights[slot];
			if (!std::isfinite(available) || weight > available)
				return fail("upper twist transfer exceeds the original right elbow helper weight");
			parsed[vertex] = weight;
			previous = vertex;
		}
		std::string extra;
		if (input >> extra) return fail("upper twist weights contain extra entries");
		weights.swap(parsed);
		error.clear();
		return true;
	}
}
