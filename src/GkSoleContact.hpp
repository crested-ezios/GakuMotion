#pragma once

#include "GkSoleMeasurement.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace GakuMotion::foot_ik
{
	struct ContactSample
	{
		bool valid{false};
		float minimumDistanceM{}, floorMinimumDistanceM{};
		Vector3 ankle;
		std::array<SolePointMeasurement, 3> points;
	};

	using ContactFrame = std::array<ContactSample, 2>;

	inline ContactSample SampleContact(const SoleFootMeasurement& foot) noexcept
	{
		return {foot.valid, foot.minimumDistanceM, foot.floorMinimumDistanceM, foot.pose.ankle, foot.points};
	}

	struct ContactInterval
	{
		float beginSeconds{}, endSeconds{};
	};

	struct SupportContact
	{
		float beginSeconds{}, endSeconds{}, strength{};
		Vector3 anchor;
		uint8_t pointIndex{1};
	};

	struct ContactPlan
	{
		std::array<std::vector<SupportContact>, 2> supports;
		std::array<std::vector<ContactInterval>, 2> floor;
		std::array<std::vector<ContactInterval>, 2> slides;
		std::array<std::vector<float>, 2> floorLift;
		std::array<std::optional<std::vector<float>>, 2> floorLiftWithoutLead;
		float sampleRate{};
	};

	struct ContactAtTime
	{
		float supportWeight{}, floorWeight{}, floorLiftM{};
		Vector3 anchor;
		uint8_t pointIndex{1};
		bool sliding{false}, liftBeforeSlide{false};
	};

	namespace contact_detail
	{
		inline float Length(const Vector3& value) noexcept
		{
			return std::sqrt(sole::Dot(value, value));
		}

		inline Vector3 Tangent(const Vector3& value, const Vector3& normal) noexcept
		{
			return value - sole::Scale(normal, sole::Dot(value, normal));
		}

		inline bool Usable(const ContactSample& sample) noexcept
		{
			return sample.valid && std::isfinite(sample.minimumDistanceM) &&
				std::isfinite(sample.floorMinimumDistanceM) && sole::Finite(sample.ankle) &&
				std::all_of(sample.points.begin(), sample.points.end(), [](const SolePointMeasurement& point)
				{
					return sole::Finite(point.world) && std::isfinite(point.signedDistanceM);
				});
		}

		inline bool CloseToFloor(const ContactSample& sample, float upperLimit) noexcept
		{
			return sample.valid && sample.minimumDistanceM >= -.06f && sample.minimumDistanceM <= upperLimit;
		}

		inline float Fade(float begin, float end, float time, float fadeLimit) noexcept
		{
			if (time <= begin || time >= end) return 0.f;
			const float fadeSeconds = (std::min)(fadeLimit, (end - begin) * .5f);
			const float t = (std::min)(1.f, (std::min)(time - begin, end - time) / fadeSeconds);
			return t * t * t * (t * (t * 6.f - 15.f) + 10.f);
		}

		template <class Span>
		inline const Span* At(const std::vector<Span>& spans, float time) noexcept
		{
			const auto position = std::lower_bound(spans.begin(), spans.end(), time,
				[](const Span& span, float value) { return span.endSeconds < value; });
			return position != spans.end() && position->beginSeconds <= time ? &*position : nullptr;
		}

		inline bool SustainedGlide(std::span<const ContactFrame> frames, int side, size_t first, size_t last,
			float minimumTravel, const Vector3& normal) noexcept
		{
			if (last - first < 2) return false;
			const auto& start = frames[first][side];
			const auto& end = frames[last][side];
			if (!CloseToFloor(start, .045f) || !CloseToFloor(end, .045f) ||
				Length(Tangent(end.ankle - start.ankle, normal)) < .85f * minimumTravel)
				return false;

			std::array<float, 3> paths{};
			size_t nearFloor = 1;
			for (size_t i = first + 1; i <= last; ++i)
			{
				const auto& current = frames[i][side];
				const auto& prior = frames[i - 1][side];
				if (!current.valid) return false;
				nearFloor += CloseToFloor(current, .045f);
				for (size_t point = 0; point < paths.size(); ++point)
					paths[point] += Length(Tangent(current.points[point].world - prior.points[point].world, normal));
			}
			if (nearFloor * 5 < (last - first + 1) * 4) return false;

			// A genuine translating sole moves coherently at every point. A rolling
			// heel or toe can move the ankle quickly while one contact stays put.
			for (size_t point = 0; point < paths.size(); ++point)
			{
				const float travel = Length(Tangent(end.points[point].world - start.points[point].world, normal));
				if (travel < minimumTravel || travel < .85f * paths[point]) return false;
			}
			return true;
		}

		struct SlideClassification
		{
			std::vector<uint8_t> protectedFrames;
			std::vector<uint8_t> leadFrames;
		};

		inline SlideClassification FindSlides(std::span<const ContactFrame> frames, int side, float rate,
			const Vector3& normal)
		{
			const size_t shortHalf = static_cast<size_t>(std::ceil(.10f * rate));
			const size_t longHalf = static_cast<size_t>(std::ceil(.20f * rate));
			const size_t lead = static_cast<size_t>(std::ceil(.20f * rate));
			const size_t tail = static_cast<size_t>(std::ceil(.065f * rate));
			const size_t lastFrame = frames.size() - 1;
			SlideClassification result;
			result.protectedFrames.resize(frames.size());
			result.leadFrames.resize(frames.size());
			std::vector<uint8_t> glideCenters(frames.size());
			for (size_t i = 0; i < frames.size(); ++i)
			{
				if (!CloseToFloor(frames[i][side], .045f)) continue;
				const auto looksLikeGlide = [&](size_t half, float travel)
				{
					const size_t begin = i > half ? i - half : 0;
					const size_t end = (std::min)(lastFrame, i + half);
					return SustainedGlide(frames, side, begin, end, travel, normal);
				};
				if (!looksLikeGlide(shortHalf, .058f) && !looksLikeGlide(longHalf, .070f)) continue;
				// Release before a clear glide to preserve the slower authored
				// preparation for it, then give the end room before reacquiring.
				const size_t begin = i > lead ? i - lead : 0;
				const size_t end = (std::min)(lastFrame, i + tail);
				std::fill(result.protectedFrames.begin() + begin, result.protectedFrames.begin() + end + 1, uint8_t{1});
				glideCenters[i] = 1;
			}
			bool beforeGlide = true;
			for (size_t i = 0; i < frames.size(); ++i)
			{
				if (!result.protectedFrames[i]) beforeGlide = true;
				else if (glideCenters[i]) beforeGlide = false;
				else if (beforeGlide) result.leadFrames[i] = 1;
			}
			return result;
		}

		template <class Predicate, class Visitor>
		inline void VisitRuns(size_t size, Predicate inRun, Visitor visit)
		{
			for (size_t i = 0; i < size;)
			{
				if (!inRun(i)) { ++i; continue; }
				const size_t begin = i;
				do { ++i; } while (i < size && inRun(i));
				visit(begin, i - 1);
			}
		}

		inline constexpr float SteadyVerticalSpeedMps = .32f;
		inline constexpr float SteadyTangentSpeedMps = .33f;
		inline constexpr float SlideLeadLiftLimitM = .006f;

		inline bool SlowSoleMotion(std::span<const ContactFrame> frames, int side, size_t frame,
			float rate, const Vector3& normal) noexcept
		{
			// A rolling foot can have one slow point. Check the entire measured motion.
			if (frame == 0 || frame + 1 >= frames.size()) return false;
			const auto& previous = frames[frame - 1][side];
			const auto& next = frames[frame + 1][side];
			if (!previous.valid || !next.valid) return false;
			const auto slow = [&](const Vector3& a, const Vector3& b)
			{
				const auto velocity = sole::Scale(b - a, rate * .5f);
				return std::abs(sole::Dot(velocity, normal)) <= SteadyVerticalSpeedMps &&
					Length(Tangent(velocity, normal)) <= SteadyTangentSpeedMps;
			};
			if (!slow(previous.ankle, next.ankle)) return false;
			for (size_t point = 0; point < previous.points.size(); ++point)
				if (!slow(previous.points[point].world, next.points[point].world)) return false;
			return true;
		}

		inline bool SlowSlideLead(std::span<const ContactFrame> frames, int side, size_t frame,
			float rate, const Vector3& normal) noexcept
		{
			return frames[frame][side].floorMinimumDistanceM <= -2.f * SlideLeadLiftLimitM &&
				SlowSoleMotion(frames, side, frame, rate, normal);
		}

		inline bool SteadyPoint(std::span<const ContactFrame> frames, int side, size_t frame, size_t point,
			float rate, const Vector3& normal) noexcept
		{
			const auto& foot = frames[frame][side];
			const float height = foot.points[point].signedDistanceM;
			if (!CloseToFloor(foot, .045f) || height > .045f || height - foot.minimumDistanceM > .022f)
				return false;
			const auto& previous = frames[frame > 0 ? frame - 1 : frame][side];
			const auto& next = frames[(std::min)(frame + 1, frames.size() - 1)][side];
			if (!previous.valid || !next.valid) return false;
			const auto& a = previous.points[point];
			const auto& b = next.points[point];
			const float inverseDt = frame == 0 || frame + 1 == frames.size() ? rate : rate * .5f;
			return std::abs(b.signedDistanceM - a.signedDistanceM) * inverseDt <= SteadyVerticalSpeedMps &&
				Length(Tangent(b.world - a.world, normal)) * inverseDt <= SteadyTangentSpeedMps;
		}

		inline constexpr float SupportFadeLimit = .105f;
		inline constexpr float FloorFadeLimit = .065f;
		inline constexpr float FloorLiftSpeedMps = .14f;

		inline void BoundFloorLiftSpeed(std::vector<float>& lift, float rate) noexcept
		{
			const float maximumStep = FloorLiftSpeedMps / rate;
			// Restrict how rapidly the correction can grow or disappear. The
			// envelope never adds a lift to an airborne sample to hide a spike.
			for (size_t i = 1; i < lift.size(); ++i)
				lift[i] = (std::min)(lift[i], lift[i - 1] + maximumStep);
			for (size_t i = lift.size(); i > 1; --i)
				lift[i - 2] = (std::min)(lift[i - 2], lift[i - 1] + maximumStep);
		}

		template <class InRun, class LiftLimit>
		inline void BuildFloorLift(std::span<const ContactFrame> frames, int side, float rate,
			const Vector3& normal, InRun inRun, LiftLimit liftLimit, std::vector<ContactInterval>& intervals,
			std::vector<float>& lift)
		{
			VisitRuns(frames.size(), [&](size_t i)
			{
				const auto& foot = frames[i][side];
				// The glide detector uses the three support points. Outside its
				// near-floor band, only relieve the envelope during slow motion.
				return inRun(i) && foot.valid && foot.floorMinimumDistanceM >= -.060f &&
					foot.floorMinimumDistanceM <= .030f &&
					(CloseToFloor(foot, .045f) || SlowSoleMotion(frames, side, i, rate, normal));
			}, [&](size_t first, size_t last)
			{
				if (last - first < 2) return;
				const ContactInterval span{static_cast<float>(first) / rate, static_cast<float>(last) / rate};
				bool observedPenetration = false;
				for (size_t i = first + 1; i < last; ++i)
				{
					const float penetration = std::clamp(-frames[i][side].floorMinimumDistanceM, 0.f, .035f);
					const float limit = liftLimit(i);
					if (penetration <= 0.f || limit <= 0.f) continue;
					if (lift.empty()) lift.resize(frames.size());
					const float ramp = (std::min)(1.f, penetration / .001f);
					const float time = static_cast<float>(i) / rate;
					lift[i] = (std::min)(limit, penetration * ramp * ramp * (3.f - 2.f * ramp) *
						Fade(span.beginSeconds, span.endSeconds, time, FloorFadeLimit));
					observedPenetration = true;
				}
				if (observedPenetration) intervals.push_back(span);
			});
			BoundFloorLiftSpeed(lift, rate);
		}

		inline float SampleFloorLift(const std::vector<float>& lift, float frame) noexcept
		{
			if (lift.empty() || frame <= 0.f || frame >= static_cast<float>(lift.size() - 1))
				return 0.f;
			const auto first = static_cast<size_t>(frame);
			const float t = frame - static_cast<float>(first);
			const float a = lift[first];
			const float b = lift[first + 1];
			const float difference = b - a;
			const auto monotoneSlope = [](float before, float after)
			{
				// Harmonic mean of same-direction slopes, flat at extrema.
				return before * after > 0.f ? 2.f * before * after / (before + after) : 0.f;
			};
			const float aSlope = first > 0 ? monotoneSlope(a - lift[first - 1], difference) : 0.f;
			const float bSlope = first + 2 < lift.size() ? monotoneSlope(difference, lift[first + 2] - b) : 0.f;
			const float t2 = t * t;
			const float t3 = t2 * t;
			return std::clamp(a + (3.f * t2 - 2.f * t3) * difference +
				(t3 - 2.f * t2 + t) * aSlope + (t3 - t2) * bSlope, (std::min)(a, b), (std::max)(a, b));
		}

		inline std::vector<SupportContact> FindSupports(std::span<const ContactFrame> frames, int side,
			float rate, const Vector3& normal, const std::vector<uint8_t>& sliding)
		{
			struct Candidate { SupportContact contact; float quality; };
			std::vector<Candidate> candidates;
			constexpr std::array<uint8_t, 3> points{1, 0, 2}; // Prefer the forefoot when confidence ties.
			for (const uint8_t point : points)
			{
				VisitRuns(frames.size(), [&](size_t i)
				{
					return !sliding[i] && SteadyPoint(frames, side, i, point, rate, normal);
				}, [&](size_t first, size_t last)
				{
					const float duration = static_cast<float>(last - first) / rate;
					if (duration < .080f) return;
					float lowest = .045f;
					float meanHeight = 0.f;
					const auto origin = frames[first][side].points[point].world;
					Vector3 relativeAnchor;
					for (size_t i = first; i <= last; ++i)
					{
						const auto& sample = frames[i][side].points[point];
						lowest = (std::min)(lowest, sample.signedDistanceM);
						meanHeight += std::abs(sample.signedDistanceM);
						relativeAnchor = relativeAnchor + (sample.world - origin);
					}
					if (lowest > .032f) return;
					const float inverseCount = 1.f / static_cast<float>(last - first + 1);
					const auto anchor = origin + sole::Scale(relativeAnchor, inverseCount);
					float maximumDrift = 0.f;
					for (size_t i = first; i <= last; ++i)
						maximumDrift = (std::max)(maximumDrift,
							Length(Tangent(anchor - frames[i][side].points[point].world, normal)));
					if (maximumDrift > .045f) return;
					const float fadeSeconds = (std::min)(SupportFadeLimit, duration * .5f);
					// Limit the change driven by the fade itself. The maximum slope
					// of the quintic is 1.875, in units of the fade duration.
					const float strength = maximumDrift > 0.f ?
						(std::min)(1.f, .30f * fadeSeconds / (1.875f * maximumDrift)) : 1.f;
					const float quality = duration / (1.f + 12.f * meanHeight * inverseCount + 10.f * maximumDrift);
					candidates.push_back({
						{static_cast<float>(first) / rate, static_cast<float>(last) / rate, strength, anchor, point},
						quality});
				});
			}
			std::stable_sort(candidates.begin(), candidates.end(),
				[](const Candidate& a, const Candidate& b) { return a.quality > b.quality; });
			std::vector<SupportContact> supports;
			for (const auto& candidate : candidates)
			{
				const auto& contact = candidate.contact;
				auto position = std::upper_bound(supports.begin(), supports.end(), contact.beginSeconds,
					[](float value, const SupportContact& span) { return value < span.endSeconds; });
				if (position == supports.end() || contact.endSeconds <= position->beginSeconds)
					supports.insert(position, contact);
			}
			return supports;
		}
	}

	inline ContactPlan BuildContactPlan(std::span<const ContactFrame> frames, float sampleRate,
		const Vector3& planeNormal)
	{
		ContactPlan plan;
		if (frames.size() < 3 || !std::isfinite(sampleRate) || sampleRate < 12.f || sampleRate > 240.f ||
			!sole::Finite(planeNormal) || std::abs(sole::Dot(planeNormal, planeNormal) - 1.f) > .001f)
			return plan;
		plan.sampleRate = sampleRate;
		std::vector<ContactFrame> checked(frames.begin(), frames.end());
		for (auto& frame : checked)
			for (auto& foot : frame)
				foot.valid = contact_detail::Usable(foot);
		for (int side = 0; side < 2; ++side)
		{
			const auto [sliding, leading] = contact_detail::FindSlides(checked, side, sampleRate, planeNormal);
			plan.supports[side] = contact_detail::FindSupports(checked, side, sampleRate, planeNormal, sliding);
			contact_detail::VisitRuns(checked.size(), [&](size_t i) { return sliding[i] != 0; },
				[&](size_t first, size_t last)
				{
					plan.slides[side].push_back({static_cast<float>(first) / sampleRate,
						static_cast<float>(last) / sampleRate});
				});
			auto& floor = plan.floor[side];
			auto& lift = plan.floorLift[side];
			contact_detail::BuildFloorLift(checked, side, sampleRate, planeNormal,
				[&](size_t i) { return !sliding[i]; }, [](size_t) { return .035f; }, floor, lift);

			std::vector<uint8_t> eligibleLead(checked.size());
			bool hasEligibleLead = false;
			for (size_t i = 0; i < checked.size(); ++i)
			{
				if (!leading[i] || !contact_detail::SlowSlideLead(checked, side, i, sampleRate, planeNormal))
					continue;
				eligibleLead[i] = 1;
				hasEligibleLead = true;
			}
			if (!hasEligibleLead) continue;

			// Allow one zero-lift endpoint after a qualified lead sample. This
			// gives the interpolation a continuous release at the first glide.
			const float maximumAddedLift = contact_detail::SlideLeadLiftLimitM;
			std::vector<ContactInterval> leadFloor;
			std::vector<float> leadLift;
			contact_detail::BuildFloorLift(checked, side, sampleRate, planeNormal,
				[&](size_t i) { return !sliding[i] || eligibleLead[i] || (i > 0 && eligibleLead[i - 1]); },
				[&](size_t i) { return sliding[i] ? (eligibleLead[i] ? maximumAddedLift : 0.f) : .035f; },
				leadFloor, leadLift);
			if (leadLift.empty()) continue;
			for (size_t i = 0; i < leadLift.size(); ++i)
			{
				const float original = lift.empty() ? 0.f : lift[i];
				leadLift[i] = std::clamp(leadLift[i], original, original + maximumAddedLift);
			}
			plan.floorLiftWithoutLead[side] = std::move(lift);
			lift = std::move(leadLift);
			floor = std::move(leadFloor);
		}
		return plan;
	}

	inline ContactAtTime EvaluateContacts(const ContactPlan& plan, int side, float sourceSeconds) noexcept
	{
		ContactAtTime result;
		if ((side != 0 && side != 1) || !std::isfinite(sourceSeconds) || sourceSeconds < 0.f)
			return result;
		result.sliding = contact_detail::At(plan.slides[side], sourceSeconds) != nullptr;
		if (const auto* support = result.sliding ? nullptr : contact_detail::At(plan.supports[side], sourceSeconds))
		{
			result.pointIndex = support->pointIndex;
			result.anchor = support->anchor;
			result.supportWeight = support->strength * contact_detail::Fade(
				support->beginSeconds, support->endSeconds, sourceSeconds, contact_detail::SupportFadeLimit);
		}
		if (const auto* floor = contact_detail::At(plan.floor[side], sourceSeconds))
		{
			result.floorWeight = contact_detail::Fade(
				floor->beginSeconds, floor->endSeconds, sourceSeconds, contact_detail::FloorFadeLimit);
			const float sample = sourceSeconds * plan.sampleRate;
			result.floorLiftM = contact_detail::SampleFloorLift(plan.floorLift[side], sample);
			if (const auto& original = plan.floorLiftWithoutLead[side])
			{
				const float priorLift = contact_detail::SampleFloorLift(*original, sample);
				result.floorLiftM = std::clamp(result.floorLiftM, priorLift,
					priorLift + contact_detail::SlideLeadLiftLimitM);
			}
			result.liftBeforeSlide = result.sliding && result.floorLiftM > 0.f;
			if (result.sliding && !result.liftBeforeSlide) result.floorWeight = 0.f;
		}
		return result;
	}
}
