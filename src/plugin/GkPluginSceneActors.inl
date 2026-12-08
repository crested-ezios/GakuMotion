static bool ReadSceneActors(std::vector<GakuMotion::SceneActorObservation>& observations, bool includeInactive)
{
	if (!StageLoader::findAll || !StageLoader::componentGo || !StageLoader::goScene || !StageLoader::instanceId ||
	    !StageLoader::arrayLength || !StageLoader::newHandle || !StageLoader::freeHandle ||
	    (!StageLoader::actorTypes[0] && !StageLoader::actorTypes[1])) return false;
	for (void* actorType : StageLoader::actorTypes)
	{
		if (!actorType) continue;
		const size_t first = observations.size();
		void* array = nullptr;
		if (!includeInactive && StageLoader::findAllUnsorted) {
			int excludeInactive = 0, noSort = 0;
			void* args[]{actorType, &excludeInactive, &noSort};
			array = StageLoader::Invoke(StageLoader::findAllUnsorted, nullptr, args);
		}
		const bool unsorted = array != nullptr;
		if (!array) {
			void* args[]{actorType, &includeInactive};
			array = StageLoader::Invoke(StageLoader::findAll, nullptr, args);
		}
		if (!array) return false;
		StageLoader::Handle pin = StageLoader::newHandle(array, false);
		if (!pin) return false;
		struct Release { StageLoader::Handle value; ~Release() { StageLoader::freeHandle(value); } } release{pin};
		const uintptr_t count = StageLoader::arrayLength(array);
		if (count > 4096) return false;
		void** items = reinterpret_cast<void**>(static_cast<char*>(array) + 32);
		for (uintptr_t i = 0; i < count; ++i)
		{
			void* actor = items[i];
			if (!actor || std::any_of(observations.begin(), observations.end(), [&](const auto& item) { return item.actor == actor; })) continue;
			void* go = StageLoader::Invoke(StageLoader::componentGo, actor);
			const int scene = go ? StageLoader::SceneOfFreshGo(go) : 0;
			if (!scene && includeInactive && CameraBridge::IsAlive(actor)) return false;
			if (scene != g_sceneOwner.sceneHandle) continue;
			const int id = StageLoader::ReadInt(StageLoader::instanceId, actor);
			if (!id) {
				if (includeInactive) return false;
				continue;
			}
			if (includeInactive) {
				observations.push_back({actor, id});
				continue;
			}
			// Prefer the loaded face identity, including a replacement's actual face.
			const auto actorName = HelperGetActorName(actor);
			const auto presetName = GakuMotion::GakuActorsPresetName(actorName);
			void* face = HelperGetFaceModel(actor);
			const auto faceName = face ? HelperGetFaceModelName(face) : "";
			std::string character = GakuMotion::DetectIdolCharacterCode(faceName);
			if (character.empty()) character = GakuMotion::DetectIdolCharacterCode(presetName.empty()?actorName:actorName.substr(0,actorName.find(" | GakuActors[")));
			observations.push_back({actor, id, std::move(character), presetName, faceName});
		}
		// Preserve existing instance-id order for startup and target selection.
		if (unsorted) std::sort(observations.begin() + first, observations.end(),
			[](const auto& a, const auto& b) { return a.instanceId < b.instanceId; });
	}
	return true;
}

static const char* RestoreForLiveRosterChange(GakuMotion::Core& core,
	const std::vector<GakuMotion::SceneActorObservation>& observations)
{
	std::vector<GakuMotion::SceneActorObservation> loaded;
	if (!ReadSceneActors(loaded, true) ||
	    !std::all_of(observations.begin(), observations.end(), [&](const auto& actor) {
		    return GakuMotion::ObservedSceneActor(loaded, actor);
	    })) return "actor_census_unconfirmed";

	const auto& registry = core.sceneActorRegistry;
	const auto isLoaded = [&](void* actor) {
		const auto* old = registry.Find(actor);
		return old && GakuMotion::ObservedSceneActor(loaded, *old);
	};
	for (const auto& actor : registry.Entries()) {
		if (GakuMotion::ObservedSceneActor(loaded, actor)) continue;
		LiveActorProps::AbandonActor(actor.token);
		ActorModelVisibility::AbandonActor(actor.token);
		if (g_hostContext.logInfo) g_hostContext.logInfo(
			"[GakuMotion][LiveRoster] detached scene=%d actor_token=%llu",
			core.liveOwnerScene, static_cast<unsigned long long>(actor.token));
	}
	if (!LiveActorProps::RestoreAll(core)) return "props_restore_unconfirmed";
	if (!ActorModelVisibility::RestoreAll(core)) return "models_restore_unconfirmed";

	// Animator restoration can invoke native animation callbacks.
	struct RestoreScope {
		bool previous{g_restoringNative};
		RestoreScope() { g_restoringNative = true; }
		~RestoreScope() { g_restoringNative = previous; }
	} restoring;
	if (!core.ensemble.ClearForLiveRosterChange(registry, loaded, [](size_t slot) {
		if (!ClearFollowerPhysics(slot, nullptr, true)) return false;
		if (slot < g_followerClocks.size()) g_followerClocks[slot] = {};
		return true;
	})) return "follower_restore_or_release_unconfirmed";

	if (LiveActorClockMvp::active &&
	    !RestoreActorClockMvp("roster_change", !isLoaded(reinterpret_cast<void*>(LiveActorClockMvp::actor))))
		return "actor_clock_restore_unconfirmed";

	auto& controller = core.player.controller;
	const auto* primary = registry.Find(controller.targetActor);
	if (controller.targetActor && !primary) return "primary_identity_unconfirmed";
	if (primary && !GakuMotion::ObservedSceneActor(observations, *primary))
	{
		if (!g_burstBridge.ClearForCapture()) return "primary_physics_release_unconfirmed";
		if (GakuMotion::ObservedSceneActor(loaded, *primary))
		{
			if (!g_fallbackPhysics.RestoreForCapture(controller)) return "primary_physics_restore_unconfirmed";
			const auto restored = controller.RestoreForCapture();
			if (!restored.bodyConfirmed || !restored.faceConfirmed || !restored.gazeConfirmed)
				return "primary_pose_restore_unconfirmed";
		}
		if (!core.camera.ReleaseForCapture().confirmed) return "camera_restore_unconfirmed";
	}
	return nullptr;
}

static bool RefreshSceneActors(GakuMotion::Core& core, bool force, bool refreshProps)
{
	static auto lastScan = std::chrono::steady_clock::time_point{};
	static GakuMotion::injection::OwnerSnapshot lastPropOwner;
	static bool lastPropWritable = false;
	const auto now = std::chrono::steady_clock::now();
	const bool motionReady = core.InjectionAllowed() && g_boundSceneOwner.SameOwner(g_sceneOwner);
	const bool liveViewing = core.liveViewingConfirmed &&
		g_sceneOwner.role == GakuMotion::injection::OwnerRole::Live;
	const bool propsScene = g_activeSceneVerified && g_sceneOwner.Valid() &&
		(core.injectionPolicy.Read().sceneAllowed || liveViewing);
	if (!propsScene) {
		core.actorProps.clear();
		lastPropOwner = {};
	}
	if (!motionReady && !propsScene) return false;

	const bool propWritable = motionReady && core.CanControlActorProps() &&
		(!liveViewing || GakuMotion::capture::LiveAutoPhotoIdle());
	const bool propScanDue = refreshProps && propsScene && (force || !lastPropOwner.SameOwner(g_sceneOwner) ||
		core.actorPropScanRequested || lastPropWritable != propWritable);
	if (!force && !propScanDue && (!motionReady ||
		(!core.HasPendingTargetSelection() && now - lastScan < std::chrono::milliseconds(250)))) return motionReady;
    const LivePhaseTimer timer{g_livePerf.roster};
	lastScan = now;
	auto scanProps = [&](const auto& actors) {
		const auto start = std::chrono::steady_clock::now();
		LiveActorProps::Scan(core, actors, propWritable);
		const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		if (g_developerDiagnostics && g_hostContext.logInfo)
			g_hostContext.logInfo("[GakuMotion][LiveProp] scene=%d actors=%zu found=%zu scan_ms=%.2f",
				g_sceneOwner.sceneHandle, actors.size(), core.actorProps.size(), elapsed);
		core.actorPropScanRequested = false;
		lastPropOwner = g_sceneOwner;
		lastPropWritable = propWritable;
	};
	auto unavailable = [&]
	{
		core.actorProps.clear();
		if (core.ensemble.HasActiveFollowers() || LiveActorProps::HasSaved())
		{
			// A failed scan is not proof of destruction. Retain ownership without
			// touching actor pointers; block further injection and native capture.
			core.ensembleRestoreUnconfirmed = true;
			core.ensembleNotice = "无法确认多角色状态，已暂停注入；请重新进入场景";
			core.player.Pause();
			if (core.fnNotifyMotionPlaying) core.fnNotifyMotionPlaying(false);
			g_motionSceneAllowed = false;
			return false;
		}
		// A failed fresh check must not admit a command through yesterday's token.
		if (core.PublishSceneActors({}))
		{
			ClearSecondaryPhysics(true);
			HelperClearActorAnimatorCache();
			NativeAudio::Release(GakuMotion::bgm::ReleaseReason::SceneLost);
		}
		return false;
	};
	std::vector<GakuMotion::SceneActorObservation> observations;
	if (!ReadSceneActors(observations, false)) {
		if (propScanDue) {
			core.actorProps.clear();
			core.actorPropScanRequested = false;
			lastPropOwner = g_sceneOwner;
			lastPropWritable = propWritable;
		}
		return motionReady ? unavailable() : false;
	}
	if (!motionReady) {
		if (propScanDue) scanProps(observations);
		return false;
	}
	const auto oldEpoch = core.sceneActorRegistry.Epoch();
	const auto oldEntries = core.sceneActorRegistry.Entries();
	const size_t oldCount = oldEntries.size();
	const bool previousActorMissing = std::any_of(oldEntries.begin(), oldEntries.end(), [&](const auto& old) {
		return !GakuMotion::ObservedSceneActor(observations, old);
	});
	const bool anyPreviousSurvived = oldCount && std::any_of(oldEntries.begin(), oldEntries.end(), [&](const auto& old) {
		return GakuMotion::ObservedSceneActor(observations, old);
	});
	const bool actorSetChanged = oldCount != observations.size() || previousActorMissing;
	const bool liveRosterChanged = oldCount && actorSetChanged && core.liveTakeoverActive &&
		core.liveViewingConfirmed && core.liveObservation.confirmed && core.liveObservation.paused &&
		core.liveOwnerToken == g_liveTakeoverOwner && core.liveOwnerScene == g_liveTakeoverScene &&
		core.injectionPolicy.Read().captureDepth == 0 && GakuMotion::capture::LiveAutoPhotoIdle();
	const bool addedLiveActors = liveRosterChanged && !previousActorMissing && observations.size() > oldCount;
	const bool preservePhotographyActors = oldCount && actorSetChanged &&
		g_sceneOwner.AllowedContext() == GakuMotion::injection::Context::Photography;
	if (preservePhotographyActors && previousActorMissing)
	{
		// Actors may be deactivated before Unity destroys them. Keep the last
		// roster until the full census confirms the departure.
		std::vector<GakuMotion::SceneActorObservation> loaded;
		if (!ReadSceneActors(loaded, true) ||
		    !std::all_of(observations.begin(), observations.end(), [&](const auto& actor) {
			    return GakuMotion::ObservedSceneActor(loaded, actor);
		    }) ||
		    std::any_of(oldEntries.begin(), oldEntries.end(), [&](const auto& actor) {
			    return !GakuMotion::ObservedSceneActor(observations, actor) &&
				    GakuMotion::ObservedSceneActor(loaded, actor);
		    }))
			return true;
		bool departedRemoved = false;
		for (const auto& actor : oldEntries)
		{
			if (GakuMotion::ObservedSceneActor(observations, actor)) continue;
			if (!ReleaseActorSecondaryPhysics(core, actor.actor, actor.token, /*departed=*/true))
			{
				core.ensembleRestoreUnconfirmed = true;
				core.ensembleNotice = "离场角色的物理绑定未能释放；已暂停动作注入";
				core.player.Pause();
				if (core.fnNotifyMotionPlaying) core.fnNotifyMotionPlaying(false);
				g_motionSceneAllowed = false;
				return false;
			}
			HelperEraseActorAnimatorCache(actor.actor);
			LiveActorProps::AbandonActor(actor.token);
			ActorModelVisibility::AbandonActor(actor.token);
			departedRemoved = true;
		}
		if (departedRemoved)
		{
			core.ensembleNotice = "已解除离场角色绑定";
			if (g_hostContext.logInfo)
				g_hostContext.logInfo("[GakuMotion][PhotographyRoster] released departed physics & bindings; surviving actors preserved");
		}
	}
	if (liveRosterChanged && !addedLiveActors)
	{
		if (const char* reason = RestoreForLiveRosterChange(core, observations)) {
			core.actorProps.clear();
			if (g_hostContext.logWarn) g_hostContext.logWarn(
				"[GakuMotion][LiveRoster] blocked scene=%d reason=%s", core.liveOwnerScene, reason);
			core.ensembleRestoreUnconfirmed = true;
			core.ensembleNotice = "角色名单已变化，旧状态恢复未确认；已暂停动作注入";
			core.player.Pause();
			g_motionSceneAllowed = false;
			return false;
		}
	}
	else if (actorSetChanged && !addedLiveActors && (!LiveActorProps::RestoreAll(core) || !ActorModelVisibility::RestoreAll(core))) {
		core.actorProps.clear();
		core.ensembleRestoreUnconfirmed=true;
		core.ensembleNotice="角色道具恢复未确认，已暂停注入；请重新进入场景";
		core.player.Pause(); g_motionSceneAllowed=false; return false;
	}
	const bool lostTarget = core.PublishSceneActors(observations, addedLiveActors || preservePhotographyActors);
	if (preservePhotographyActors)
	{
		bool removed = false;
		for (size_t slot = 0; slot < core.ensemble.Followers().size(); ++slot)
		{
			if (!core.ensemble.HasMissingActor(slot, core.sceneActorRegistry)) continue;
			if (!core.ensemble.ClearMissingActor(slot, core.sceneActorRegistry))
			{
				core.ensembleRestoreUnconfirmed = true;
				core.ensembleNotice = "离场角色的物理绑定未能释放；已暂停动作注入";
				core.player.Pause();
				if (core.fnNotifyMotionPlaying) core.fnNotifyMotionPlaying(false);
				g_motionSceneAllowed = false;
				return false;
			}
			removed = true;
		}
		if (removed)
		{
			core.ensembleNotice = "已解除离场角色绑定";
			if (g_hostContext.logInfo)
				g_hostContext.logInfo("[GakuMotion][PhotographyRoster] removed departed bindings; remaining actors kept");
		}
		if (core.ensembleAutoAlignPending && core.ensembleAutoAlignEpoch == oldEpoch && !lostTarget)
			core.ensembleAutoAlignEpoch = core.sceneActorRegistry.Epoch();
	}
	if (lostTarget)
	{
		if (!(preservePhotographyActors && anyPreviousSurvived))
		{
			ClearSecondaryPhysics(true);
			HelperClearActorAnimatorCache();
		}
		NativeAudio::Release(GakuMotion::bgm::ReleaseReason::SceneLost);
		core.PickBoundActorAsTarget(); // Old physics has been abandoned; bind only a fresh actor.
	}
	if (!addedLiveActors && oldCount && oldEpoch != core.sceneActorRegistry.Epoch() &&
		!(preservePhotographyActors && anyPreviousSurvived))
	{
		void* current = observations.empty() ? nullptr : observations.front().actor;
		if (current) StageLoader::BindContext(g_sceneOwner.sceneHandle, current);
		if (!core.stageManager.OnActorSetChanged(current))
		{
			// Actor replacement is not a capture transaction. A pending native
			// scene unload keeps stage injection suspended and retries next tick;
			// it must not permanently revoke the installed capture hooks.
			GakuMotion::host::Info("[GakuMotion][Stage] actor replacement: restoration pending; stage injection suspended");
		}
	}
	if (propScanDue || (refreshProps && propsScene && actorSetChanged)) scanProps(observations);
	if (addedLiveActors && g_hostContext.logInfo)
		g_hostContext.logInfo("[GakuMotion][LiveRoster] added scene=%d previous=%zu current=%zu",
			core.liveOwnerScene, oldCount, observations.size());
	if (liveRosterChanged && !addedLiveActors && g_liveDriver.MayInject() && !core.liveTakeoverRequest)
	{
		core.liveTakeoverRequest = LiveRosterExitRequest;
		core.liveTakeoverRequestOwner = core.liveOwnerToken;
		core.liveTakeoverRequestScene = core.liveOwnerScene;
		core.liveControlNotice = "角色名单已变化，正在退出接管。";
		if (g_hostContext.logInfo) g_hostContext.logInfo(
			"[GakuMotion][LiveRoster] exit_queued scene=%d previous=%zu current=%zu",
			core.liveOwnerScene, oldCount, observations.size());
	}
	return true;
}
