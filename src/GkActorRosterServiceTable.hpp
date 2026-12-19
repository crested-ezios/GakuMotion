#pragma once
#include "GakuMotion.hpp"
#include "GakuMotionActorRoster.h"

namespace GakuMotion
{
	// Service table construction is kept separate from host registration so the
	// contract can be compiled and inspected without the loader present.
	inline GakuMotionActorRosterService MakeActorRosterService()
	{
		return GakuMotionActorRosterService{GAKU_MOTION_ACTOR_ROSTER_VERSION, sizeof(GakuMotionActorRosterService),
			[](uint32_t size, GakuMotionActorRosterState* output) -> GakuStatus {
				try { return Core::Instance().ReadActorRosterState(size, output); }
				catch (...) { return GAKU_E_INTERNAL; }
			},
			[](uint64_t rosterEpoch, uint32_t index, uint32_t size,
				GakuMotionActorRosterEntry* output) -> GakuStatus {
				try { return Core::Instance().ReadActorRosterEntry(rosterEpoch, index, size, output); }
				catch (...) { return GAKU_E_INTERNAL; }
			}};
	}
}
