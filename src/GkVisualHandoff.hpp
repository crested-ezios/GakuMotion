// SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <cstdint>

namespace GakuMotion::VisualHandoff
{
	inline constexpr char ServiceName[] = "gakumotion.visual-handoff";
	struct ServiceV1
	{
		uint32_t abiVersion, structSize;
		uint32_t (*request)(uint32_t);
		uint32_t (*isReleased)();
	};

	// Only the Unity thread acknowledges restoration. A cancel/re-request
	// must invalidate an in-flight acknowledgement even within one frame.
	inline constexpr uint64_t Pending = 1, Released = 2;
	inline std::atomic<uint64_t> state{0};

	inline uint32_t Request(uint32_t value)
	{
		auto current = state.load();
		while (bool(current & Pending) != (value != 0))
		{
			const auto next = ((current & ~uint64_t{3}) + 4) | (value ? Pending : 0);
			if (state.compare_exchange_weak(current, next)) break;
		}
		return 1;
	}

	inline uint32_t Status()
	{
		const auto value = state.load();
		return (value & Released) ? 2u : (value & Pending) ? 1u : 0u;
	}

	inline bool Requested() { return (state.load() & Pending) != 0; }
	inline uint32_t IsReleased() { return (state.load() & Released) != 0; }
}
