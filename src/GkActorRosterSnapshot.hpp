#pragma once
#include <cstdio>
#include <string>

#include "GakuMotionActorRoster.h"
#include "GkSceneActors.hpp"

namespace GakuMotion
{
	// Pure snapshot builders: no mutex, no Unity call, no allocation on the output
	// path. Core supplies the synchronized registry view; tests drive them
	// directly with a synthetic registry.
	inline GakuStatus BuildActorRosterState(uint32_t size, const SceneActorRegistry& registry,
		uint64_t selectedToken, GakuMotionActorRosterState* output)
	{
		if (!output) return GAKU_E_INVALID_ARGUMENT;
		if (size != sizeof(*output)) return GAKU_E_SIZE;
		GakuMotionActorRosterState state{};
		state.abiVersion = GAKU_MOTION_ACTOR_ROSTER_VERSION;
		state.structSize = sizeof(state);
		state.rosterEpoch = registry.Epoch();
		state.selectedToken = selectedToken;
		state.count = static_cast<uint32_t>(registry.Entries().size());
		*output = state;
		return GAKU_OK;
	}

	inline GakuStatus BuildActorRosterEntry(uint32_t size, const SceneActorRegistry& registry, uint64_t rosterEpoch,
		uint32_t index, GakuMotionActorRosterEntry* output)
	{
		if (!output) return GAKU_E_INVALID_ARGUMENT;
		if (size != sizeof(*output)) return GAKU_E_SIZE;
		if (rosterEpoch != registry.Epoch()) return GAKU_E_UNAVAILABLE;
		const auto& entries = registry.Entries();
		if (index >= entries.size()) return GAKU_E_INVALID_ARGUMENT;
		const SceneActorEntry& entry = entries[index];
		const std::string displayName = ResolveSceneActorDisplayName(entry);
		const std::string shortName = ResolveSceneActorShortName(entry);
		if (entry.character.size() >= sizeof(output->character) ||
			displayName.size() >= sizeof(output->displayName) ||
			shortName.size() >= sizeof(output->shortName)) return GAKU_E_SIZE;
		GakuMotionActorRosterEntry next{};
		next.abiVersion = GAKU_MOTION_ACTOR_ROSTER_VERSION;
		next.structSize = sizeof(next);
		next.actorToken = entry.token;
		next.instanceId = entry.instanceId;
		std::snprintf(next.character, sizeof(next.character), "%s", entry.character.c_str());
		std::snprintf(next.displayName, sizeof(next.displayName), "%s", displayName.c_str());
		std::snprintf(next.shortName, sizeof(next.shortName), "%s", shortName.c_str());
		*output = next;
		return GAKU_OK;
	}
}
