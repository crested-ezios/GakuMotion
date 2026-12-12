static void TestActorRoster()
{
	BeginTest("actor roster service for companion plugins");
	Core core;
	GakuMotionActorRosterState state{};
	state.structSize = sizeof(state);
	state.count = 0xffff;
	Check(core.ReadActorRosterState(sizeof(state), &state) == GAKU_E_UNAVAILABLE && state.count == 0xffff,
		"an inactive roster service leaves the caller's output untouched");
	core.SetControlActive(true);
	Check(core.ReadActorRosterState(sizeof(state), &state) == GAKU_OK && state.count == 0 &&
		state.selectedToken == 0 && state.abiVersion == GAKU_MOTION_ACTOR_ROSTER_VERSION,
		"an empty scene reports an empty roster with its epoch");
	Check(core.ReadActorRosterState(sizeof(state) - 1, &state) == GAKU_E_SIZE,
		"the roster state rejects an ABI size mismatch");

	void* a = reinterpret_cast<void*>(0x7300);
	void* b = reinterpret_cast<void*>(0x7400);
	core.PublishSceneActors({ {a, 201, "hski"}, {b, 202, "ttmr"} });
	Check(core.ReadActorRosterState(sizeof(state), &state) == GAKU_OK && state.count == 2,
		"both synthesised actors are listed");
	const auto* selected = core.sceneActorRegistry.Find(core.player.controller.targetActor);
	Check(selected && state.selectedToken == selected->token,
		"the roster reports the selected target token without changing it");

	GakuMotionActorRosterEntry entry{};
	entry.structSize = sizeof(entry);
	Check(core.ReadActorRosterEntry(state.rosterEpoch, 0, sizeof(entry), &entry) == GAKU_OK,
		"the first roster entry reads");
	Check(entry.abiVersion == GAKU_MOTION_ACTOR_ROSTER_VERSION && entry.instanceId == 201 &&
		std::string(entry.character) == "hski" &&
		std::string(entry.displayName).find("花海咲季") != std::string::npos,
		"the first entry exposes its own code, name and correlation handle");
	GakuMotionActorRosterEntry other{};
	other.structSize = sizeof(other);
	Check(core.ReadActorRosterEntry(state.rosterEpoch, 1, sizeof(other), &other) == GAKU_OK &&
		other.instanceId == 202 && std::string(other.displayName).find("月村手毬") != std::string::npos &&
		other.actorToken != entry.actorToken,
		"the second entry keeps its own identity instead of the selected one");

	const uint64_t epoch = state.rosterEpoch;
	core.player.controller.targetActor = b;
	Check(core.ReadActorRosterState(sizeof(state), &state) == GAKU_OK && state.count == 2,
		"changing the selected target keeps the roster size");
	Check(core.ReadActorRosterEntry(epoch, 0, sizeof(entry), &entry) == GAKU_OK && entry.instanceId == 201,
		"entries stay addressable by the epoch after a selection change");

	// Unity search order changes must not disturb identities.
	core.PublishSceneActors({ {b, 202, "ttmr"}, {a, 201, "hski"} });
	Check(core.ReadActorRosterState(sizeof(state), &state) == GAKU_OK && state.rosterEpoch == epoch,
		"reordered discoveries keep the same epoch");
	Check(core.ReadActorRosterEntry(epoch, 0, sizeof(entry), &entry) == GAKU_OK && entry.instanceId == 201,
		"reordering does not move an actor to another index");

	// Departure voids the previous epoch and rejects stale readers.
	core.PublishSceneActors({ {b, 202, "ttmr"} });
	Check(core.ReadActorRosterState(sizeof(state), &state) == GAKU_OK && state.count == 1 &&
		state.rosterEpoch != epoch, "a departure shrinks the roster and bumps the epoch");
	GakuMotionActorRosterEntry stale{};
	stale.structSize = sizeof(stale);
	stale.actorToken = 0xffff;
	Check(core.ReadActorRosterEntry(epoch, 0, sizeof(stale), &stale) == GAKU_E_UNAVAILABLE && stale.actorToken == 0xffff,
		"entries read with a stale epoch are rejected without touching the output");
	Check(core.ReadActorRosterEntry(state.rosterEpoch, 5, sizeof(stale), &stale) == GAKU_E_INVALID_ARGUMENT,
		"an out-of-range index is rejected");
	Check(core.ReadActorRosterEntry(state.rosterEpoch, 0, sizeof(stale), nullptr) == GAKU_E_INVALID_ARGUMENT,
		"a null entry output is rejected");

	// Shutdown must stop serving copies rather than returning stale data.
	core.SetControlActive(false);
	Check(core.ReadActorRosterState(sizeof(state), &state) == GAKU_E_UNAVAILABLE &&
		core.ReadActorRosterEntry(epoch, 0, sizeof(entry), &entry) == GAKU_E_UNAVAILABLE,
		"a deactivated runtime stops serving roster snapshots");
}
