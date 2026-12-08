#pragma once

#include "GakuBurstBridge.h"
#include <chrono>

namespace GakuMotion
{
	// DMM 2026-11-08 dump, CampusActorAnimationJob.ProcessAnimation:
	// the actor graph runs Quartz between Constraint and Swing. A positive
	// acknowledgement of an explicit BeforeQuartz packet proves the companion
	// paired both calls. An ordinary Swing acknowledgement is insufficient.
	struct NativeQuartzSubmission
	{
		using Clock = std::chrono::steady_clock;
		bool unavailable{};
		void* actor{};
		void* animator{};
		void* root{};
		uint64_t generation{};
		uint32_t bones{};
		int frame{-1};
		float clipTime{};
		Clock::time_point published{};

		void Record(const GbbFrame& packet, const GbbStatus& status, void* rootTransform,
		            Clock::time_point now = Clock::now()) noexcept
		{
			frame = -1;
			if (!(packet.flags & GBB_FRAME_BEFORE_QUARTZ) || !status.generation) return;
			actor = packet.actor;
			animator = packet.animator;
			root = rootTransform;
			generation = status.generation;
			bones = packet.bone_count;
			frame = packet.unity_frame;
			clipTime = packet.clip_time;
			published = now;
		}

		bool IsPreviousFrame(void* targetActor, void* targetAnimator, void* targetRoot, int currentFrame,
		                     Clock::time_point now = Clock::now()) const noexcept
		{
			return frame >= 0 && currentFrame > 0 && frame == currentFrame - 1 &&
				actor == targetActor && animator == targetAnimator && root == targetRoot &&
				now >= published && now - published <= std::chrono::milliseconds(100);
		}

		bool Acknowledged(const GbbStatus& status) const noexcept
		{
			return status.size == sizeof(status) && status.version == GBB_API_VERSION &&
				status.state == GBB_STATE_INJECTING && !status.injection_fault && status.injected &&
				status.generation == generation && status.actor == actor && status.sequence &&
				status.source_frame == frame && status.clip_time == clipTime && status.writes == bones;
		}
	};
}
