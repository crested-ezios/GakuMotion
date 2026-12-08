#pragma once
#include "GkKrnhCustomMouthData.hpp"
#include "GkMouthSourceChannels.hpp"
#include "GakuMouthFit.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace GakuMotion::krnh_custom_mouth
{
    struct Binding
    {
        std::array<int, GAKU_MOUTH_FIT_MAX_OUTPUTS> outputSlots{}, baseSlots{};
        size_t upperTeeth{}, lowerTeeth{};
        bool ready{};
    };

    inline Binding Bind(const Profile& profile, const GakuMouthFitFace& face,
        const std::vector<std::string>& available)
    {
        Binding binding;
        if (profile.shapeNames.size() > binding.outputSlots.size()) return binding;
        for (size_t shape = 0; shape < profile.shapeNames.size(); ++shape)
        {
            const char* name = profile.shapeNames[shape];
            if (std::count(available.begin(), available.end(), name) != 1) return binding;
            binding.outputSlots[shape] = static_cast<int>(std::find(available.begin(), available.end(), name) - available.begin());
            binding.baseSlots[shape] = -1;
            for (uint32_t base = 0; base < face.outputCount; ++base)
                if (std::strcmp(name, face.outputNames[base]) == 0) binding.baseSlots[shape] = static_cast<int>(base);
            if (std::strcmp(name, "b_mouth.mouth_026") == 0) binding.upperTeeth = shape;
            if (std::strcmp(name, "b_mouth.mouth_028") == 0) binding.lowerTeeth = shape;
        }
        binding.ready = true;
        return binding;
    }

    struct Selection
    {
        size_t profile{};
        float strength{};
    };

    template<typename Sample>
    inline Selection Select(const std::array<int, mouth_source::CustomNames.size()>& slots,
        float unsupported, Sample sample)
    {
        using namespace mouth_source;
        if (sample(slots[CustomPresent]) != 1.f || sample(slots[CustomUnsupported]) != 0.f) return {};
        Selection selected;
        for (size_t profile = 0; profile < kProfiles.size(); ++profile)
        {
            const float strength = sample(slots[CustomDespair + profile]);
            if (!(strength >= 0.f && strength <= 1.f)) return {};
            if (strength == 0.f) continue;
            if (selected.strength != 0.f || std::abs(strength - unsupported) > .00001f) return {};
            selected = {profile, strength};
        }
        return selected;
    }

    inline void Apply(const Profile& profile, const Binding& binding, const std::array<float, 5>& vowels,
        float strength, std::span<const float> base, const std::vector<std::string>& available,
        std::vector<float>& adapted)
    {
        struct Interval { size_t lower, upper; float fraction; };
        const auto interval = [](std::span<const float> knots, float value) {
            const auto upper = (std::min)(std::upper_bound(knots.begin(), knots.end(), value), knots.end() - 1);
            return Interval{static_cast<size_t>(upper - knots.begin() - 1),
                static_cast<size_t>(upper - knots.begin()), (value - *(upper - 1)) / (*upper - *(upper - 1))};
        };
        const Interval vowelKnot = interval(profile.vowelKnots, *std::max_element(vowels.begin(), vowels.end()));
        const Interval gestureKnot = interval(profile.gestureKnots, strength);
        auto shares = vowels;
        float total = 0.f;
        for (float vowel : vowels) total += vowel;
        for (float& share : shares) share = total > 0.f ? share / total : .2f;

        const size_t shapeCount = profile.shapeNames.size();
        std::array<float, GAKU_MOUTH_FIT_MAX_OUTPUTS> output{};
        for (size_t shape = 0; shape < shapeCount; ++shape)
        {
            float addition = 0.f;
            for (size_t vowel = 0; vowel < vowels.size(); ++vowel)
            {
                const auto delta = [&](size_t vowelIndex, size_t gestureIndex) {
                    return profile.deltas[((vowel * profile.vowelKnots.size() + vowelIndex) *
                        profile.gestureKnots.size() + gestureIndex) * shapeCount + shape];
                };
                const float low = std::lerp(delta(vowelKnot.lower, gestureKnot.lower),
                    delta(vowelKnot.upper, gestureKnot.lower), vowelKnot.fraction);
                const float high = std::lerp(delta(vowelKnot.lower, gestureKnot.upper),
                    delta(vowelKnot.upper, gestureKnot.upper), vowelKnot.fraction);
                addition += shares[vowel] * std::lerp(low, high, gestureKnot.fraction);
            }
            const int baseSlot = binding.baseSlots[shape];
            output[shape] = std::clamp((baseSlot >= 0 ? base[baseSlot] : 0.f) + addition, 0.f, 1.f);
        }
        float& upper = output[binding.upperTeeth];
        float& lower = output[binding.lowerTeeth];
        const float dentalSum = upper + lower;
        if (dentalSum > 1.f) { upper /= dentalSum; lower /= dentalSum; }

        for (size_t slot = 0; slot < available.size(); ++slot)
            if (available[slot].starts_with("b_mouth.mouth_")) adapted[slot] = 0.f;
        for (size_t shape = 0; shape < shapeCount; ++shape)
            adapted[binding.outputSlots[shape]] = output[shape];
    }
}
