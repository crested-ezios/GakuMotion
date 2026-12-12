#pragma once
#include "GakuVmdSourceMorph.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace GakuMotion::vmd_source_morph
{
    inline constexpr size_t kMaxChannels = GAKU_VMD_SOURCE_MORPH_MAX_CHANNELS;
    inline constexpr uint32_t Bit(size_t slot) { return uint32_t{1} << slot; }
    inline constexpr uint32_t Mask(size_t count) { return count == 32 ? UINT32_MAX : Bit(count) - 1; }

    struct Binding
    {
        const GakuVmdSourceMorphProfile* profile{};
        const GakuVmdSourceMorphService* provider{};
        std::array<int, kMaxChannels> sourceSlots{}, outputSlots{};
        uint32_t sourceMask{}, outputMask{};
    };

    inline int UniqueSlot(const std::vector<std::string>& names, std::string_view name)
    {
        const auto found = std::find(names.begin(), names.end(), name);
        if (found == names.end() || std::find(found + 1, names.end(), name) != names.end()) return -1;
        return static_cast<int>(found - names.begin());
    }

    inline bool ValidNames(const char* const* names, size_t count, std::string_view prefix)
    {
        if (!names || count == 0 || count > kMaxChannels) return false;
        for (size_t slot = 0; slot < count; ++slot)
        {
            if (!names[slot] || !*names[slot] || !std::string_view(names[slot]).starts_with(prefix)) return false;
            if (std::any_of(names, names + slot, [&](const char* earlier) { return earlier == std::string_view(names[slot]); }))
                return false;
        }
        return true;
    }

    inline void BindOutputs(Binding& binding, const std::vector<std::string>& modelNames)
    {
        if (!binding.profile) return;
        binding.outputMask = 0;
        for (size_t slot = 0; slot < binding.profile->outputCount; ++slot)
        {
            binding.outputSlots[slot] = UniqueSlot(modelNames, binding.profile->outputNames[slot]);
            if (binding.outputSlots[slot] >= 0) binding.outputMask |= Bit(slot);
        }
    }

    inline Binding Bind(const GakuVmdSourceMorphService& provider, const std::string& faceName,
        const std::vector<std::string>& clipNames, const std::vector<std::string>& modelNames,
        std::string_view family)
    {
        if (faceName.empty() || !provider.findFace || !provider.evaluate) return {};
        const auto* profile = provider.findFace(provider.context, faceName.c_str());
        if (!profile || !profile->faceName || faceName != profile->faceName || !profile->character ||
            !*profile->character || !profile->dataSha256 || !profile->outputFamilyPrefix || family.empty() ||
            family != profile->outputFamilyPrefix || !ValidNames(profile->sourceNames, profile->sourceCount, {}) ||
            !ValidNames(profile->outputNames, profile->outputCount, family) ||
            !(profile->requiredSourceMask) || profile->requiredSourceMask & ~Mask(profile->sourceCount) ||
            !(profile->requiredOutputMask) || profile->requiredOutputMask & ~Mask(profile->outputCount)) return {};

        Binding binding{profile, &provider};
        for (size_t slot = 0; slot < profile->sourceCount; ++slot)
        {
            binding.sourceSlots[slot] = UniqueSlot(clipNames, profile->sourceNames[slot]);
            if (binding.sourceSlots[slot] >= 0) binding.sourceMask |= Bit(slot);
        }
        if ((binding.sourceMask & profile->requiredSourceMask) != profile->requiredSourceMask) return {};
        BindOutputs(binding, modelNames);
        if ((binding.outputMask & profile->requiredOutputMask) != profile->requiredOutputMask) return {};
        return binding;
    }

    inline GakuStatus Apply(const Binding& binding, const std::vector<float>& input,
        const std::vector<std::string>& modelNames, std::vector<float>& adapted, uint32_t& decision)
    {
        if (!binding.profile || !binding.provider) return GAKU_E_UNAVAILABLE;
        const auto& profile = *binding.profile;
        if (adapted.size() != modelNames.size() ||
            (binding.outputMask & profile.requiredOutputMask) != profile.requiredOutputMask)
        {
            decision = GAKU_VMD_MORPH_MISSING_OUTPUT;
            return GAKU_OK;
        }
        std::array<float, kMaxChannels> source{};
        for (size_t slot = 0; slot < profile.sourceCount; ++slot)
        {
            if (!(binding.sourceMask & Bit(slot))) continue;
            const auto clipSlot = static_cast<size_t>(binding.sourceSlots[slot]);
            if (clipSlot >= input.size() || !std::isfinite(input[clipSlot]))
            {
                decision = GAKU_VMD_MORPH_INVALID_SOURCE;
                return GAKU_OK;
            }
            source[slot] = input[clipSlot];
        }
        GakuVmdSourceMorphResult result{};
        const auto status = binding.provider->evaluate(binding.provider->context, &profile, source.data(),
            profile.sourceCount, binding.sourceMask, binding.outputMask, &result);
        if (status != GAKU_OK) return status;
        if (result.decision > GAKU_VMD_MORPH_RESIDUAL || (result.outputMask & ~binding.outputMask)) return GAKU_E_INTERNAL;
        if (result.decision < GAKU_VMD_MORPH_BASE)
        {
            if (result.outputMask) return GAKU_E_INTERNAL;
            decision = result.decision;
            return GAKU_OK;
        }
        if (!result.outputMask) return GAKU_E_INTERNAL;
        for (size_t slot = 0; slot < profile.outputCount; ++slot)
        {
            if (!(result.outputMask & Bit(slot))) continue;
            if (!(result.weights[slot] >= 0.f && result.weights[slot] <= 1.f) ||
                static_cast<size_t>(binding.outputSlots[slot]) >= adapted.size()) return GAKU_E_INTERNAL;
        }
        for (size_t slot = 0; slot < modelNames.size(); ++slot)
            if (modelNames[slot].starts_with(profile.outputFamilyPrefix)) adapted[slot] = 0.f;
        for (size_t slot = 0; slot < profile.outputCount; ++slot)
            if (result.outputMask & Bit(slot)) adapted[binding.outputSlots[slot]] = result.weights[slot];
        decision = result.decision;
        return GAKU_OK;
    }
}
