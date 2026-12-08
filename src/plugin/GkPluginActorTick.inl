void MotionActorTick(void*, void* activeActor, float deltaTime)
{
    ++g_actorTickCalls;
    const PluginTickTimer profile{g_actorTickTime};
	if (g_restoringNative) return;
	if (!EnsureRuntimeReadyForActor(activeActor, MotionRuntimeReady)) return;
	if (activeActor) ActorGroundShadow::BindUnityThread();
	ResolveDeferredManagedTypes();
	StageLoader::ResolveDeferredTypeObjects();
	auto& core = GakuMotion::Core::Instance();
	std::lock_guard<std::recursive_mutex> stateLock(core.stateMutex);
	RefreshProtectedContext();
	auto& player = core.player;
	if (g_developerDiagnostics && activeActor && !g_bodyShadowProbeAttempted)
	{
		// Metadata/native windows precede this module's shadow hook. They do
		// not require an active motion or call any generated game method.
		try { BodyShadowBootstrap::Capture(g_gameAssembly, core.diagnosticsRoot); }
		catch (...) { if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][BodyShadow] bootstrap failed; native rendering preserved"); }
	}
	// UnityReady may be dispatched by a loader worker. Install on the first
	// actor callback so camera reads/writes and teardown know the Unity thread.
	if (activeActor && !g_cameraAttempted)
	{
		g_cameraAttempted = true;
		if (CameraBridge::Install())
		{
			if (g_hostContext.logInfo) g_hostContext.logInfo(
				"[GakuMotion][Camera] runtime bridge and camera write interception ready");
		}
		else if (g_hostContext.logWarn)
		{
			g_hostContext.logWarn("[GakuMotion][Camera] runtime bridge unavailable; camera control disabled");
		}
	}
	if (activeActor && !g_groundShadowProbeAttempted)
	{
		g_groundShadowProbeAttempted = true;
		const bool probeReady = GroundShadowProbe::Install();
		if (g_hostContext.logInfo) g_hostContext.logInfo(
			"[GakuMotion][GroundShadowProbe] scoped AO bounds adaptation %s (native cache preserved; diagnostic capture is request-driven)",
			probeReady ? "ready" : "unavailable");
	}
	if (activeActor && !g_bodyShadowProbeAttempted)
	{
		g_bodyShadowProbeAttempted = true;
		BodyShadowProbe::Install();
	}

	// Never restore old bindings before scene/actor invalidation. Import polling
	// alone is safe without a dancer; transport commands wait for a valid actor.
	if (!activeActor)
	{
		NativeAudio::Release(GakuMotion::bgm::ReleaseReason::SceneLost);
		core.camera.Release(false);
		core.PollImport();
		core.PollCameraImport();
		return;
	}
	int sceneHandle = 0;
	if (g_getGameObjectNative && g_getSceneNameNative)
	{
		if (void* go = g_getGameObjectNative(activeActor, nullptr))
		{
			if (g_getSceneNative) g_getSceneNative(go, &sceneHandle, nullptr);
			else if (g_getSceneValueNative) sceneHandle = g_getSceneValueNative(go, nullptr);
		}
	}
	if (core.liveObservation.confirmed && activeActor)
	{
		if (g_developerDiagnostics && core.liveViewingConfirmed && g_sceneOwner.Valid() && sceneHandle == g_sceneOwner.sceneHandle &&
			core.sceneActorRegistry.Find(activeActor)) {
			static std::array<void*, 3> sampledActors{};
			static auto nextWindReport = std::chrono::steady_clock::time_point{};
			const auto now = std::chrono::steady_clock::now();
			if (now >= nextWindReport) { sampledActors = {}; nextWindReport = now + std::chrono::seconds(5); }
			if (std::find(sampledActors.begin(), sampledActors.end(), activeActor) == sampledActors.end()) {
				const auto free = std::find(sampledActors.begin(), sampledActors.end(), nullptr);
				if (free != sampledActors.end()) { *free = activeActor; LiveWindProbe::Sample(activeActor, sceneHandle, core); }
			}
		}
		if (g_developerDiagnostics && core.liveViewingConfirmed && g_sceneOwner.Valid() && sceneHandle == g_sceneOwner.sceneHandle)
		{
			static auto nextLetterboxReport = std::chrono::steady_clock::time_point{};
			const auto now = std::chrono::steady_clock::now();
			if (now >= nextLetterboxReport) {
				nextLetterboxReport = now + std::chrono::seconds(15);
				LiveLetterboxProbe::Report(sceneHandle);
			}
		}
		if (core.liveViewingConfirmed && !core.liveObservation.paused && !core.liveTakeoverActive &&
			core.physicsMonitor.liveObserveState == 1 && sceneHandle == core.liveOwnerScene &&
			(!player.controller.targetActor || player.controller.targetActor == activeActor))
		{
			void* animator = HelperGetActorAnimator(activeActor);
			const int result = animator ? g_burstBridge.ObserveActor(activeActor, animator) : GBB_E_BINDING;
			void* observedActor{}; uint64_t matched{}, other{}, bad{};
			const int read = g_burstBridge.ReadActorObservation(&observedActor, &matched, &other, &bad);
			auto& monitor = core.physicsMonitor;
			if (read == GBB_OK) {
				monitor.liveActorProbeResult = GBB_OK; monitor.liveActorToken = reinterpret_cast<uint64_t>(observedActor);
				monitor.liveActorMatches = matched; monitor.liveActorOther = other; monitor.liveActorBad = bad;
			} else if (monitor.liveActorProbeResult != GBB_OK) monitor.liveActorProbeResult = result;
		}
		if (core.liveViewingConfirmed && g_sceneOwner.Valid() && sceneHandle == g_sceneOwner.sceneHandle)
		{
			g_lastLiveActorOwner = core.liveOwnerToken;
			g_lastLiveActorScene = sceneHandle;
			g_lastLiveActorTime = std::chrono::steady_clock::now();
		}
		if (g_developerDiagnostics)
		{
			static auto nextReport = std::chrono::steady_clock::time_point{};
			static unsigned callbacks = 0, ownerMatches = 0;
			++callbacks;
			if (g_sceneOwner.Valid() && sceneHandle == g_sceneOwner.sceneHandle) ++ownerMatches;
			const auto now = std::chrono::steady_clock::now();
			if (now >= nextReport) {
				if (g_hostContext.logInfo) g_hostContext.logInfo(
					"[GakuMotion][LiveProbe] actor_callbacks=%u owner_scene_matches=%u playback=%s",
					callbacks, ownerMatches, core.liveObservation.paused ? "paused" : "playing");
				callbacks = ownerMatches = 0;
				nextReport = now + std::chrono::seconds(1);
			}
		}
	}
#ifdef GKMOTION_CAPTURE_DIAGNOSTICS
	{
		struct FreshActorSceneState
		{
			int actorScene, unityActive, ownerScene;
			bool activeVerified, matchesOwner;
			std::string actorSceneName;
			bool operator==(const FreshActorSceneState&) const = default;
		};
		const FreshActorSceneState current{sceneHandle, g_verifiedActiveSceneHandle, g_sceneOwner.sceneHandle,
			g_activeSceneVerified, g_sceneOwner.OwnsActor(sceneHandle),
			sceneHandle && g_getSceneNameNative ? Il2CppStringToUtf8(g_getSceneNameNative(sceneHandle, nullptr)) : ""};
		static FreshActorSceneState previous{};
		static bool observed = false;
		if ((!observed || !(current == previous)) && g_hostContext.logInfo)
		{
			g_hostContext.logInfo("[GakuMotion][FreshActorScene] actor_scene_handle=%d actor_scene=%s unity_active_handle=%d active_verified=%d matches_unity_active=%d owner_scene_handle=%d matches_owner=%d",
				current.actorScene, current.actorSceneName.c_str(), current.unityActive, current.activeVerified,
				current.actorScene != 0 && current.actorScene == current.unityActive, current.ownerScene, current.matchesOwner);
			previous = current;
			observed = true;
		}
	}
#endif
	// Match the current logical presenter's owning Scene, never the active
	// additive background. Other loaded actors cannot borrow this ownership.
	if (!g_sceneOwner.OwnsActor(sceneHandle)) return;
	const bool sceneChanged = sceneHandle != g_currentSceneHandle || !g_boundSceneOwner.SameOwner(g_sceneOwner);
	if (sceneChanged)
	{
		NativeAudio::Release(GakuMotion::bgm::ReleaseReason::SceneLost);
		ClearSecondaryPhysics(true);
		core.stageManager.SetInjectionEnabled(false);
        ActorModelVisibility::Abandon();
		LiveActorProps::Abandon();
		core.AbandonScene();
		HelperClearActorAnimatorCache();
		g_currentSceneHandle = sceneHandle;
		g_boundSceneOwner = g_sceneOwner;
		const std::string name = g_getSceneNameNative
			                         ? Il2CppStringToUtf8(g_getSceneNameNative(sceneHandle, nullptr))
			                         : "<unavailable>";
		g_currentSceneName = name;
#ifdef GKMOTION_ENABLE_SHOE_MESH_PROBE
		g_shoeProbeSceneName = name;
#endif
		g_motionSceneAllowed = core.InjectionAllowed();
		GM_DEBUG("[GakuMotion][Scene] handle=%d name=%s custom_motion=%s (bindings discarded)",
			sceneHandle, name.c_str(), g_motionSceneAllowed ? "allowed" : "blocked");
	}

	// All actors share one physical playback clock. Target identity and roster
	// lifetimes are managed by the fresh typed snapshot below, not callback order.
	static auto s_lastPhysicalFrameTime = std::chrono::steady_clock::now();
	static int s_lastUnityFrame = -1, s_fallbackFrame = 0;
	// The camera target may be a later actor in this frame. Cache its unscaled
	// wall-clock delta independently of the existing playback/physics delta.
	static float s_cameraFrameDelta = 0.0333f;
	static uint64_t s_cameraPhysicalFrame = 0;
	auto now = std::chrono::steady_clock::now();
	const float elapsedMs = std::chrono::duration<float, std::milli>(now - s_lastPhysicalFrameTime).count();
	const int unityFrame = g_faceUnityFrame ? g_faceUnityFrame() : -1;
	const bool isNewPhysicalFrame = unityFrame >= 0 ? unityFrame != s_lastUnityFrame : elapsedMs > 2.0f;
	if (isNewPhysicalFrame) TickPortraitExtractionOnMainThread();
	float realDeltaTime = deltaTime;
	if (isNewPhysicalFrame)
	{
		s_lastUnityFrame = unityFrame;
		++s_fallbackFrame;
		s_lastPhysicalFrameTime = now;
		realDeltaTime = elapsedMs > 100.0f ? 0.0333f : elapsedMs / 1000.0f;
		s_cameraFrameDelta = s_cameraPhysicalFrame == 0 ? 0.0333f :
			(std::max)(0.0f, elapsedMs / 1000.0f);
		// Zero is reserved by CameraController for callers without a frame ID.
		if (++s_cameraPhysicalFrame == 0) ++s_cameraPhysicalFrame;
	}
	// Without Unity's frame counter, the first callbacks can precede the 2ms
	// fallback boundary. They still share a nonzero camera deduplication ID.
	if (s_cameraPhysicalFrame == 0) s_cameraPhysicalFrame = 1;
    if (core.InjectionAllowed() && core.injectionPolicy.Read().captureDepth==0 && !GakuMotion::visual_handoff::Requested())
        ActorModelVisibility::Tick(core,activeActor);
    static auto nextVisualHandoffAttempt=std::chrono::steady_clock::time_point{};
    const auto visualHandoffNow=std::chrono::steady_clock::now();
    // Camera handoff is a host-level ownership operation, independent of
    // whether animation injection is enabled for the current scene.
    static auto nextCameraHandoffAttempt=std::chrono::steady_clock::time_point{};
    if(GakuMotion::camera_handoff::Requested()&&!GakuMotion::camera_handoff::IsReleased()&&visualHandoffNow>=nextCameraHandoffAttempt) {
        nextCameraHandoffAttempt=visualHandoffNow+std::chrono::milliseconds(500);
        const bool wasOwned=core.camera.owned;
        // A new camera owner inherits the live pose. Restore the borrowed
        // virtual-camera settings, then stop all Motion pose and lens writes.
        const auto lensRestore=CameraBridge::ReleaseVirtualCamerasForCapture();
        core.camera.Release(false);
        const bool ready=!core.camera.owned&&!core.camera.captureRestorePending;
        if(ready)GakuMotion::camera_handoff::released.store(true,std::memory_order_release);
        if(g_hostContext.logInfo)g_hostContext.logInfo("[GakuMotion][CameraHandoff] requested=1 owned_before=%d lens_restored=%d released=%d",int(wasOwned),int(lensRestore.confirmed),int(ready));
    }
    if (GakuMotion::visual_handoff::Requested() && !GakuMotion::visual_handoff::IsReleased() && visualHandoffNow>=nextVisualHandoffAttempt) {
        nextVisualHandoffAttempt=visualHandoffNow+std::chrono::milliseconds(500);
        const bool props=LiveActorProps::RestoreAll(core);
        const bool models=ActorModelVisibility::RestoreAll(core);
        const bool stage=core.stageManager.SetInjectionEnabled(false);
        StageLoadOverride::Shutdown();
        const bool hookReleased=StageLoadOverride::target==nullptr;
        if(props)core.actorPropHidden.clear();
        if(props&&models&&stage&&hookReleased&&FixedActorLighting::Release())GakuMotion::visual_handoff::released.store(true,std::memory_order_release);
    } else if (!GakuMotion::visual_handoff::Requested() && !StageLoadOverride::attempted) {
        StageLoadOverride::Install();
    }
    // Fresh typed snapshots remove disabled/destroyed actors even when no actor
	// callback remains. Never retain an accumulating list of seen scene actors.
	RefreshSceneActors(core, sceneChanged);
    if (isNewPhysicalFrame) RecordEnsemblePhysicsHealth(core);
	if(isNewPhysicalFrame) {
		const bool valid=core.liveViewingConfirmed&&core.liveObservation.confirmed&&core.liveOwnerToken&&
			g_sceneOwner.Valid()&&sceneHandle==core.liveOwnerScene&&sceneHandle==g_sceneOwner.sceneHandle&&
			core.injectionPolicy.Read().captureDepth==0&&GakuMotion::capture::LiveAutoPhotoIdle();
		if(valid) {
			if(!g_liveAudioApi.Ready())g_liveAudioApi=GakuMotion::live_audio::Api::Resolve(FindClass,StageLoader::metadata);
			auto access=LiveRuntimeAccess();void* scene=reinterpret_cast<void*>(core.liveOwnerToken);
			if(core.liveAudioSeekPending) {
				const bool same=core.liveAudioSeekOwner==core.liveOwnerToken&&core.liveAudioSeekScene==sceneHandle&&!core.liveTakeoverFault;
				const bool ok=same&&GakuMotion::live_audio::Seek(g_liveAudioApi,g_liveApi,access,scene,core.liveAudioSeekTime);
				core.liveAudioSeekPending=false;core.liveAudioSeekOwner=0;core.liveAudioSeekScene=0;
				core.liveAudioNotice=ok?"已调整原生歌曲音频位置。":"音频调整未完成，请重新确认 Live 状态。";
			}
			const auto a=GakuMotion::live_audio::Observe(g_liveAudioApi,g_liveApi,access,scene);
			core.liveAudioAvailable=a.available;core.liveAudioTime=a.time;core.liveAudioDuration=a.duration;core.liveAudioSources=a.sources;
			static uintptr_t graphOwner{};static int graphScene{};static auto nextGraphProbe=std::chrono::steady_clock::time_point{};
			if(g_developerDiagnostics && (graphOwner!=core.liveOwnerToken||graphScene!=sceneHandle)&&core.liveObservation.time>3.0f&&std::chrono::steady_clock::now()>=nextGraphProbe) {
				nextGraphProbe=std::chrono::steady_clock::now()+std::chrono::seconds(5);
				if(LiveAudioGraphProbe::Inspect(scene,access)){graphOwner=core.liveOwnerToken;graphScene=sceneHandle;}
			}
			static uintptr_t lastOwner{};static unsigned lastCount=~0u;static bool lastPaused{};
			static auto nextAudioLog=std::chrono::steady_clock::time_point{};const auto audioNow=std::chrono::steady_clock::now();
			if(g_developerDiagnostics && g_hostContext.logInfo&&(lastOwner!=core.liveOwnerToken||lastCount!=a.sources||lastPaused!=core.liveObservation.paused||audioNow>=nextAudioLog)) {
				void* playerObj=GakuMotion::live_takeover::SceneField(g_liveApi,access,scene,"_livePlayer",g_liveApi.playerClass);
				void* threeD=GakuMotion::live_audio::Field(access,playerObj,g_liveApi.playerClass,"_3dLive",g_liveAudioApi.threeD);
				void* bgm=GakuMotion::live_audio::Field(access,threeD,g_liveAudioApi.threeD,"_bgmSource",g_liveAudioApi.source);
				void* voice=GakuMotion::live_audio::Field(access,threeD,g_liveAudioApi.threeD,"_voiceSource",g_liveAudioApi.source);
				auto clipInfo=[&](void* s)->int {if(!s||!g_liveAudioApi.getClip||!access.invoke)return -1;void* ex=nullptr;void* c=access.invoke(g_liveAudioApi.getClip,s,nullptr,&ex);return ex?-2:!c?0:access.objectClass(c)==g_liveAudioApi.clip?1:2;};
				void* liveClip=GakuMotion::live_audio::Field(access,threeD,g_liveAudioApi.threeD,"_liveAudio",g_liveAudioApi.clip);
				std::string clipName;
				if(liveClip&&g_getNameNative){void* s=g_getNameNative(liveClip);auto* str=static_cast<Il2CppString*>(s);if(str&&str->length>0&&str->length<=256){auto v=Il2CppStringToUtf8(s);if(v.rfind("sud_music_",0)==0&&v.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-/")==std::string::npos)clipName=v;}}
				g_hostContext.logInfo("[GakuMotion][LiveAudioProbe] available=%d api=%d player=%d threeD=%d bgm=%d bgm_clip=%d voice=%d voice_clip=%d live_clip=%d live_clip_name=%s sources=%u audio_time=%.3f audio_duration=%.3f live_time=%.3f live_paused=%d takeover=%d",
					int(a.available),int(g_liveAudioApi.Ready()),int(playerObj!=nullptr),int(threeD!=nullptr),int(bgm!=nullptr),clipInfo(bgm),int(voice!=nullptr),clipInfo(voice),int(liveClip!=nullptr),clipName.empty()?"-":clipName.c_str(),a.sources,a.time,a.duration,core.liveObservation.time,int(core.liveObservation.paused),int(core.liveTakeoverActive));
				lastOwner=core.liveOwnerToken;lastCount=a.sources;lastPaused=core.liveObservation.paused;
				nextAudioLog=audioNow+std::chrono::seconds(5);
			}
		} else {
			core.liveAudioAvailable=false;core.liveAudioSeekPending=false;core.liveAudioSources=0;
		}
	}
	uint64_t requestedArmSnapshot = 0;
	uint64_t periodicArmSnapshot = 0;
	if (core.liveContinuousArmDiagnostics && !g_costumeCapture.Opened() && core.liveViewingConfirmed && core.liveObservation.confirmed && g_sceneOwner.Valid() &&
		core.liveOwnerToken && sceneHandle == core.liveOwnerScene && sceneHandle == g_sceneOwner.sceneHandle &&
		core.injectionPolicy.Read().captureDepth == 0 && GakuMotion::capture::LiveAutoPhotoIdle()) {
		static GakuMotion::live_arm_snapshot::Schedule schedule;
		static uint64_t snapshotSequence{};
		const double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
		if (schedule.Due(core.liveOwnerToken,sceneHandle,activeActor,now)) {
			periodicArmSnapshot=(uint64_t{1}<<63) | ++snapshotSequence;
			LiveArmSnapshot::Record(activeActor,periodicArmSnapshot,core.liveTakeoverActive?"before_mmd_pose":"native_live",core);
		}
	}
	if (core.liveRecordPending && (core.liveRecordOwner != core.liveOwnerToken || core.liveRecordScene != core.liveOwnerScene ||
		!core.liveViewingConfirmed || !core.liveObservation.confirmed || core.liveTakeoverFault))
	{
		core.liveRecordPending = false; core.liveControlNotice = "场景已变化，未记录状态。";
	}
	if (core.liveRecordPending && activeActor && sceneHandle == core.liveRecordScene &&
		(!player.controller.targetActor || player.controller.targetActor == activeActor) &&
		core.injectionPolicy.Read().captureDepth == 0 && GakuMotion::capture::LiveAutoPhotoIdle())
	{
		core.liveRecordPending = false;
		const auto& o = core.liveObservation;
		const auto& m = core.physicsMonitor;
		const bool fresh = m.observed && m.live == core.liveTakeoverActive &&
			std::chrono::steady_clock::now() - core.physicsMonitorAt < std::chrono::seconds(3);
		const auto seq = ++core.liveRecordSequence;
		requestedArmSnapshot=seq;
		LiveArmSnapshot::Record(activeActor,seq,"native_after_actor",core);
		if (g_hostContext.logInfo) g_hostContext.logInfo(
			"[GakuMotion][LiveManualSnapshot] sequence=%llu actor=%p target_selected=%d paused=%d takeover=%d live_time=%.3f duration=%.3f motion_time=%.3f bridge_fresh=%d requested=%d actual=%d swing=%llu matched=%llu identity_skips=%llu expired=%llu failures=%llu",
			static_cast<unsigned long long>(seq), activeActor, int(player.controller.targetActor != nullptr), int(o.paused),
			int(core.liveTakeoverActive), o.time, o.duration, player.currentTime, int(fresh), m.requested, m.actual,
			static_cast<unsigned long long>(m.swingCalls), static_cast<unsigned long long>(m.matched),
			static_cast<unsigned long long>(m.identitySkips), static_cast<unsigned long long>(m.expired), static_cast<unsigned long long>(m.failed));
		LiveAnimatorProbe::Resolve();
		LiveAnimatorProbe::SampleActorGraph(activeActor, (o.paused ? 1 : 0) | (core.liveTakeoverActive ? 2 : 0));
		core.liveControlNotice = GakuMotion::detail::FormatMsg("已记录第 %llu 次 Live 状态（只读）。", static_cast<unsigned long long>(seq));
	}
	if (core.liveViewingConfirmed && core.liveObservation.confirmed) {
		LiveAnimatorProbe::Sample(activeActor, core.liveObservation.paused, core.liveTakeoverActive, static_cast<int>(player.state));
		// Confirm the game's own graph pause for each unbound role during
		// single-target playback, without borrowing or reconfiguring its graph.
		if (core.liveTakeoverActive && core.liveObservation.paused && core.InjectionAllowed() &&
			player.state == GakuMotion::PlaybackState::Playing && player.controller.targetActor &&
			activeActor != player.controller.targetActor && g_hostContext.logInfo &&
			std::none_of(core.ensemble.Followers().begin(), core.ensemble.Followers().end(),
				[](const auto& follower) { return follower.active && follower.player && follower.actorToken; })) {
			if (const auto* entry = core.sceneActorRegistry.Find(activeActor)) {
				using Clock = std::chrono::steady_clock;
				static uint64_t epoch{}, session{};
				static std::unordered_map<uint64_t, Clock::time_point> nextSample;
				if (epoch != core.sceneActorRegistry.Epoch() || session != core.injectionSession) {
					epoch = core.sceneActorRegistry.Epoch();
					session = core.injectionSession;
					nextSample.clear();
				}
				const auto now = Clock::now();
				auto& next = nextSample[entry->token];
				if (now >= next) {
					next = now + std::chrono::seconds(5);
					LiveAnimatorProbe::Resolve();
					LiveAnimatorProbe::SampleActorGraph(activeActor, 3, 0, nullptr, entry->token);
				}
			}
		}
	}
	else if (g_motionSceneAllowed && g_sceneOwner.role == GakuMotion::injection::OwnerRole::Photography &&
		core.IsTargetActor(activeActor) && player.state == GakuMotion::PlaybackState::Playing)
		LiveAnimatorProbe::SamplePhotography(activeActor);
	StageLoader::BindContext(sceneHandle, activeActor);
	if (isNewPhysicalFrame) core.ProcessPendingGuiCommands();
	void* anim = g_motionSceneAllowed && player.state != GakuMotion::PlaybackState::Stopped
		             ? HelperGetActorAnimator(activeActor)
		             : nullptr;

	// 一次性骨骼树探查：首次见到包含上肢骨骼的角色时，探测并打印肩胛骨、大臂、胸腔完整子树
	static std::unordered_set<void*> s_probedActors;
	if (sceneChanged) s_probedActors.clear();
#if defined(GKMOTION_ENABLE_SKELETON_PROBE)
	if (g_motionSceneAllowed && player.state != GakuMotion::PlaybackState::Stopped &&
		s_probedActors.find(activeActor) == s_probedActors.end())
	{
		void* rArm = HelperGetBoneTransform(activeActor, 14); // RightUpperArm
		void* rSh = HelperGetBoneTransform(activeActor, 12); // RightShoulder
		if (rArm || rSh)
		{
			s_probedActors.insert(activeActor);
			if (g_hostContext.logInfo)
			{
				g_hostContext.logInfo("[GakuMotion] ========================================================");
				g_hostContext.logInfo("[GakuMotion] === INITIATING SKELETON TWIST BONE PROBE: ACTOR %p ===",
				                      activeActor);
				g_hostContext.logInfo("[GakuMotion] ========================================================");
			}
			void* uChest = HelperGetBoneTransform(activeActor, 54);
			void* lSh = HelperGetBoneTransform(activeActor, 11);
			void* lArm = HelperGetBoneTransform(activeActor, 13);
			if (uChest) ProbeTransformHierarchy(uChest, "UpperChest", 0, 2);
			if (rSh) ProbeTransformHierarchy(rSh, "RightShoulder", 0, 2);
			if (rArm) ProbeTransformHierarchy(rArm, "RightUpperArm", 0, 2);
			if (lSh) ProbeTransformHierarchy(lSh, "LeftShoulder", 0, 2);
			if (lArm) ProbeTransformHierarchy(lArm, "LeftUpperArm", 0, 2);
			if (g_hostContext.logInfo)
			{
				g_hostContext.logInfo("[GakuMotion] === SKELETON PROBE COMPLETE ===");
			}
		}
	}
#endif

	// 仅在每一帧首个 Actor 到达时检测键盘热键，避免同帧被多次触发
	if (isNewPhysicalFrame)
	{
		// ---- 焦点门控 + 上升沿检测（替代旧的`GetAsyncKeyState(vk) & 1`）----
		// 详见上方 IsGameForeground / GkHotkey.hpp 的注释：旧写法的低位 bit 是
		// 粘滞的，会把失焦/掉帧期间的按键在帧循环恢复后一次性补发，造成
		// 「暂停一段时间后无人操作却自动 prev/next 切歌」。
		{
			const bool focused = IsGameForeground();
			g_hotkeys.SetForegroundWindowFocused(focused);
			g_hotkeys.NewFrame();
			// The former "foreground focus in -> out" line fired on every alt-tab
			// and carried no user-visible meaning; the edge baseline rebuild is
			// unconditional and needs no trace.
		}
		auto keyPressed = [&core](int vk)
		{
			const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
			const bool pressed = g_hotkeys.Pressed(vk, down);
			const bool editingPanel = core.guiTextInputActive.load(std::memory_order_relaxed) &&
				(!GakuMotion::host::desktopWindow.getWindow ||
					GetForegroundWindow() == static_cast<HWND>(GakuMotion::host::desktopWindow.getWindow()));
			if (pressed && !editingPanel && core.ensemble.HasActiveFollowers() &&
			    (vk == VK_F10 || vk == VK_OEM_COMMA || vk == VK_OEM_PERIOD) &&
			    (!RefreshSceneActors(core, true) || core.ensembleRestoreUnconfirmed)) return false;
			return pressed && core.InjectionAllowed() && !editingPanel;
		};
		// 非焦点期间仍需逐帧喂入按键态，否则焦点切回时会补发历史按键。
		// 为省开销，失焦时只喂会改动作的少数几个键。
		if (!g_hotkeys.ForegroundFocused())
		{
			keyPressed(VK_F9);
			keyPressed(VK_F10);
			keyPressed(VK_OEM_COMMA);
			keyPressed(VK_OEM_PERIOD);
			keyPressed(VK_OEM_MINUS);
			keyPressed(VK_OEM_PLUS);
			keyPressed(VK_OEM_5);
			keyPressed(VK_F8);
			keyPressed(VK_OEM_4);
			keyPressed(VK_OEM_6);
			keyPressed(VK_OEM_1);
		}

		// Hotkey F9: Toggle Play / Pause —— 契约与改动前保持一致
		if (keyPressed(VK_F9))
		{
			core.stageStoppedByTransport = false;
			if (player.state == GakuMotion::PlaybackState::Playing)
			{
				player.Pause();
				NotifyHostMotionPlaying(false);
				if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion] Hotkey F9: Paused | %s",
				                                                 core.StatusSummary().c_str());
			}
			else if (player.state == GakuMotion::PlaybackState::Paused)
			{
				player.Resume();
				NotifyHostMotionPlaying(true);
				if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion] Hotkey F9: Resumed (seek-resume) | %s",
				                                                 core.StatusSummary().c_str());
			}
			else
			{
				// Stopped: 若尚未载入曲目，则按曲目库当前下标补载
				bool startable = true;
				if (player.clip.total_frames == 0)
				{
					if (core.motions.empty()) core.RefreshMotionLibrary();
					int index = core.currentMotionIndex;
					if (index < 0 && !core.motions.empty()) index = 0;
					if (index >= 0)
					{
						core.SelectMotionByIndex(index, false);
					}
					else
					{
						// 2026-11-11: 旧兜底加载 "<motionsRoot>/test_motion"，那是研发用的
						// 固定曲目，用户安装里根本不存在，只会静默播一个空表演。曲库为空
						// 是用户状态，不是隐藏默认曲：说清楚并保持传输状态不变。
						startable = false;
						GM_WARN("[GakuMotion] F9 ignored: the motion library is empty; import a VMD or drop a gkclip first");
					}
				}
				if (startable)
				{
					player.Play();
					NotifyHostMotionPlaying(true);
					GM_INFO("[GakuMotion] Hotkey F9: Started playing | %s",
					        core.StatusSummary().c_str());
				}
			}
		}

		// Hotkey F10: Stop & Reset to start (restores Animator) —— 契约与改动前保持一致
		if (keyPressed(VK_F10))
		{
			player.Seek(0.0f);
			core.StopPerformance();
			NotifyHostMotionPlaying(false);
			if (g_hostContext.logInfo) g_hostContext.logInfo(
				"[GakuMotion] Hotkey F10: Stopped and reset to start (Animator restored & rebinded)");
		}

		// ',' / '.' : 上一曲 / 下一曲
		if (keyPressed(VK_OEM_COMMA))
		{
			core.CycleMotion(-1, "hotkey,");
		}
		if (keyPressed(VK_OEM_PERIOD))
		{
			core.CycleMotion(+1, "hotkey.");
		}

		// '-' / '=' : 进度 -5s / +5s（动作与 MCI 音频同步跳转）
		if (keyPressed(VK_OEM_MINUS))
		{
			player.SeekRelative(-5.0f);
			if (g_hostContext.logInfo) g_hostContext.logInfo(
				"[GakuMotion] Hotkey '-': Seek -5s -> %.2fs (audioOffset=%.3fs)", player.currentTime,
				player.AudioSyncOffsetSeconds());
		}
		if (keyPressed(VK_OEM_PLUS))
		{
			player.SeekRelative(+5.0f);
			if (g_hostContext.logInfo) g_hostContext.logInfo(
				"[GakuMotion] Hotkey '=': Seek +5s -> %.2fs (audioOffset=%.3fs)", player.currentTime,
				player.AudioSyncOffsetSeconds());
		}

		// '\' : 视线模式三态循环 (Auto -> ForceOff -> DesktopOn)
		if (keyPressed(VK_OEM_5))
		{
			core.CycleGazeMode();
		}

		// 'F8' : 辅助骨驱动模式循环 (NORMAL -> SILENCE -> IDENTITY -> REPLAY)
		//        —— 实机袖筒塌陷靶向对照实验：同一帧 features 同一动作，现场 A/B 肉眼裁决。
		if (keyPressed(VK_F8))
		{
			player.controller.CycleAuxDriveMode();
			if (g_hostContext.logInfo)
			{
				g_hostContext.logInfo("[GakuMotion] Hotkey F8: aux bones -> %d = %s (gt tracks=%zu)",
				                      player.controller.auxDriveMode,
				                      GakuMotion::AuxDriveModeName(player.controller.auxDriveMode),
				                      player.controller.auxGroundTruth.tracks.size());
			}
		}

		// Shift+F11/Ctrl+F11 are registered with the Loader so Localify conflicts
		// cannot bypass its registry through this actor polling path.

		// 既有热键：'[' / ']' 臂部 roll 微调；';' 切换 useRestRotations
		if (keyPressed(VK_OEM_4))
		{
			player.controller.armOffsetRoll -= 5.0f;
			if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion] Live Arm Roll Offset: %.1f deg",
			                                                 player.controller.armOffsetRoll);
		}
		if (keyPressed(VK_OEM_6))
		{
			player.controller.armOffsetRoll += 5.0f;
			if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion] Live Arm Roll Offset: %.1f deg",
			                                                 player.controller.armOffsetRoll);
		}
		if (keyPressed(VK_OEM_1))
		{
			player.controller.useRestRotations = !player.controller.useRestRotations;
			if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion] useRestRotations toggled to: %s",
			                                                 player.controller.useRestRotations ? "TRUE" : "FALSE");
		}

		// 状态心跳：结构变化立刻打，否则 30 s 一条。旧版固定 5 s，782 s 的会话里
		// 142 条中 130 条内容完全相同；而切曲/暂停这些真正要看的事件反而淹没在里面。
		static std::string s_lastStatusFingerprint;
		static auto s_lastStatusEmit = std::chrono::steady_clock::now();
		const float sinceStatusEmit = std::chrono::duration<float>(now - s_lastStatusEmit).count();
		if (sinceStatusEmit >= 0.25f) // 去抖：最多 4 次/秒，顺带避免每帧构造摘要
		{
			const std::string summary = core.StatusSummary();
			const std::string fingerprint = StatusFingerprint(summary);
			if (fingerprint != s_lastStatusFingerprint || sinceStatusEmit >= 30.0f)
			{
				s_lastStatusFingerprint = fingerprint;
				s_lastStatusEmit = now;
				// ASCII only: the host decodes log lines as ANSI, so a Chinese
				// literal here arrives as mojibake (was "本帧覆盖生效"). It also
				// adds nothing -- the count is already in StatusSummary()'s
				// "overrides=ON(n)" field.
				GM_INFO("[GakuMotion][Status] %s", summary.c_str());
			}
		}
	}

	// 播放速度修复（方案 A）：动作时钟一律以 realDeltaTime 为基准。
	// - Unity deltaTime 可能被游戏 timeScale 缩放（>1 时动作快于 1.0x）；
	// - 同帧多 Actor 依次进入本函数时，若相邻间隔超过 2ms 会被误判为
	//   「新物理帧」，旧逻辑每 Actor 各推一次满帧 deltaTime，帧内累计
	//   远超真实帧长（实测表现为约 1.2~1.5x 加速播放）。
	// realDeltaTime 由 steady_clock 实测得出，跨帧累计恒等于真实墙钟，
	// 与 MCI 音频时钟同速，从根本上消除音画漂移。
	float dtToPass = realDeltaTime;
	const auto bodyBegin = std::chrono::steady_clock::now();
	const auto* posePlayer = ActorGroundShadow::PlayerForActor(activeActor);
	const uint64_t poseSerialBefore = posePlayer ? posePlayer->controller.footPoseWriteStamp.serial : 0;
    const auto recordMainActorPose = [&](const char* stage, bool after) {
        if (!g_costumeCapture.Active() || !CostumeCaptureMatches(core) || !core.IsTargetActor(activeActor) ||
            player.state != GakuMotion::PlaybackState::Playing || unityFrame < 0) return;
        const LivePhaseTimer timer{g_livePerf.diagnostics};
        const auto& controller = player.controller;
        const auto binding = controller.bindings.find(activeActor);
        if (binding == controller.bindings.end() || !binding->second.bindPoseCaptured ||
            controller.targetActor != activeActor || !controller.CanDriveActor(activeActor)) return;
        const int actual = after && g_physicsActor == activeActor && g_physicsFrame == unityFrame ? g_physicsActual : -1;
        const auto& native = g_burstBridge.status;
        const bool currentNative = actual == 2 && native.actor == activeActor && native.injected;
        GbbSwingOutputSample swingOutput{};
        const char* swingBone = nullptr;
        bool sampledSwing = false;
        if (currentNative) {
            for (uint32_t slot=0; slot<2; ++slot) {
                GbbSwingStateSample state{};
                const auto [bone,transform] = g_costumeCapture.FindSwingTarget(binding->second,controller,slot);
                if (slot==0 && transform) {
                    swingBone = bone;
                    sampledSwing = g_burstBridge.SampleSwingOutput(activeActor,transform,unityFrame,swingOutput);
                }
                const int result = g_burstBridge.SampleSwingState(activeActor,transform,slot,unityFrame,state);
                const bool valid = result==GBB_OK && state.source_frame==unityFrame-1 &&
                    state.before_count && state.after_count && state.before_count<=4 && state.after_count<=4 &&
                    state.before[0].index==state.after[0].index;
                const char* reason = valid ? "capturing" : state.reason[0] ? state.reason :
                    result==GBB_OK ? "invalid_frame_or_chain" : "bridge_rejected_sample";
                if (g_costumeCapture.SwingStatusChanged(slot,reason) && g_hostContext.logInfo)
                    g_hostContext.logInfo("[GakuMotion][SwingStateCapture] bone=%s result=%d reason=%s frame=%d source_frame=%d before=%u after=%u",
                        bone,result,reason,unityFrame,state.source_frame,state.before_count,state.after_count);
                if (valid) {
                    g_costumeCapture.RecordSwingState(bone,binding->second,unityFrame,player.currentTime,state);
                    GbbSwingInputSample input{};
                    const bool sampled = g_burstBridge.ReadSwingInputs(activeActor,transform,slot,unityFrame,input);
                    g_costumeCapture.RecordSwingInputs(bone,binding->second,unityFrame,player.currentTime,
                        slot,state,sampled ? &input : nullptr);
                    GbbSwingStepSample steps{};
                    const bool sampledSteps = g_burstBridge.ReadSwingSteps(activeActor,transform,slot,unityFrame,steps);
                    g_costumeCapture.RecordSwingSteps(bone,binding->second,unityFrame,player.currentTime,
                        state,sampledSteps ? &steps : nullptr);
                }
            }
        }
        g_costumeCapture.RecordActorPose(stage, binding->second, controller, unityFrame, player.currentTime,
            core.config.secondaryPhysicsBackend, actual, currentNative ? native.source_frame : -1, native.delta_time, realDeltaTime, sampledSwing ? &swingOutput : nullptr, swingBone,
            after ? player.AppliedPoseTime() : -1.f);
    };
    recordMainActorPose("before_plugin_pose", false);
	EyeGazeProbe::Before(activeActor);
	core.traceExternalStageCamera = ExternalStage::status.load() == 1 &&
		g_sceneOwner.AllowedContext() == GakuMotion::injection::Context::Photography;
	core.ApplyClockPreference();
	const bool recordingPose = PrepareRecordingPose(core, isNewPhysicalFrame, dtToPass);
	if (player.controller.targetActor)
		GakuMotion::OnLateUpdate(activeActor, anim, nullptr, dtToPass, isNewPhysicalFrame && !recordingPose,
		                        s_cameraFrameDelta, s_cameraPhysicalFrame,
                                !recordingPose && ThreeActorNativeTakeover(core) && !core.ensemble.HasActiveFollowers() &&
                                activeActor == player.controller.targetActor);
	if (recordingPose && player.controller.targetActor == activeActor)
		FinishRecordingPose(core);
	EyeGazeProbe::After(activeActor);
    // Only observed Motion-owned actors can trigger this. Each role has its own
    // identity, scene epoch and follower generation; never retain managed rigs.
    if (!core.placementResetExperiment.load() || !core.InjectionAllowed() || core.captureSuspended ||
        player.state == GakuMotion::PlaybackState::Stopped || core.ensembleRestoreUnconfirmed)
        g_placementResetDebounce.Clear();
    else {
        const auto epoch = core.sceneActorRegistry.Epoch();
        const auto* entry = core.sceneActorRegistry.Find(activeActor);
        const GakuMotion::IdolController* controller = nullptr;
        unsigned slot = 0; uint64_t generation = entry ? entry->token : 0;
        if (entry && core.IsTargetActor(activeActor) && player.controller.bindings.count(activeActor)) controller = &player.controller;
        if (entry && !controller) {
            for (size_t i=0; i<core.ensemble.Followers().size(); ++i) {
                const auto& f = core.ensemble.Followers()[i];
                if (f.active && f.player && f.actorToken == entry->token && f.player->controller.targetActor == activeActor &&
                    core.sceneActorRegistry.Resolve(f.actorToken, epoch) == activeActor) {
                    controller = &f.player->controller; slot = static_cast<unsigned>(i+1); generation = f.bindingGeneration; break;
                }
            }
        }
        if (controller) {
            const auto& pos = controller->initialPositionOffset;
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
            if (g_placementResetDebounce.Observe(slot, activeActor, epoch, generation, pos.x, pos.y, pos.z, seconds))
                ResetPlacementDynamicBone(activeActor);
        }
    }
	const bool filterSceneForces = core.liveTakeoverActive ||
		g_sceneOwner.AllowedContext() == GakuMotion::injection::Context::Photography;
	if (player.state != GakuMotion::PlaybackState::Stopped)
		DispatchFollowerPhysics(core, activeActor, unityFrame >= 0 ? unityFrame : s_fallbackFrame,
			unityFrame >= 0, filterSceneForces,
            g_sceneOwner.AllowedContext() == GakuMotion::injection::Context::Photography);
	if (isNewPhysicalFrame && !GakuMotion::visual_handoff::IsReleased())
	{
		void* mainCam = HelperCameraGetMain();
		const bool applyStage = !GakuMotion::visual_handoff::Requested() && core.InjectionAllowed() && !core.stageStoppedByTransport &&
			core.stageManager.HasCustomizations() && core.PrepareInjection();
		core.stageManager.SetInjectionEnabled(applyStage, mainCam);
		core.stageManager.OnLateUpdate(activeActor, dtToPass, g_currentSceneName, mainCam, player.currentTime);
		const bool rangeAllowed = !GakuMotion::camera_handoff::Requested() &&
			!GakuMotion::visual_handoff::Requested() && core.InjectionAllowed() && !core.stageStoppedByTransport && core.PrepareInjection();
		bool hasMountedStage = false;
		bool hideBackgroundOrNodes = false;
		float stagePosX = 0.0f, stageFloorY = 0.0f, stagePosZ = 0.0f;
		if (rangeAllowed)
		{
			core.stageManager.ReadCameraRangeInputs(
				hasMountedStage, hideBackgroundOrNodes, stagePosX, stageFloorY, stagePosZ);
		}
		float anchorDist = 0.0f;
		if (rangeAllowed && (hasMountedStage || core.camera.owned) && mainCam && CameraBridge::IsAlive(mainCam))
		{
			GakuMotion::Vector3 camPos{};
			if (void* camTr = HelperGetComponentTransform(mainCam); camTr && CameraBridge::IsAlive(camTr))
			{
				const auto p = g_getWorldPosNative(camTr);
				camPos = {p.x, p.y, p.z};
			}
			else if (core.camera.owned)
			{
				camPos = core.camera.desired.position;
			}
			anchorDist = std::sqrt(camPos.x * camPos.x + camPos.y * camPos.y + camPos.z * camPos.z);
			if (core.camera.owned)
			{
				const auto d = camPos - core.camera.origin;
				const float actorDist = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
				anchorDist = (std::max)(anchorDist, actorDist);
			}
			if (hasMountedStage)
			{
				const float dx = camPos.x - stagePosX;
				const float dy = camPos.y - stageFloorY;
				const float dz = camPos.z - stagePosZ;
				const float stageDist = std::sqrt(dx * dx + dy * dy + dz * dz);
				anchorDist = (std::max)(anchorDist, stageDist);
			}
		}
		const auto rangeReq = rangeAllowed
			? GakuMotion::StageManager::EvaluateCameraRangeRequest(
				hasMountedStage, hideBackgroundOrNodes, core.camera.owned, anchorDist)
			: GakuMotion::StageManager::CameraRangeRequest{};
		core.stageManager.SyncCameraRange(
			mainCam, rangeReq.active, rangeReq.targetDistance, rangeReq.disableOcclusion);
		core.RefreshSceneNodes();
		if (core.InjectionAllowed() && !core.stageManager.candidatesDiscovered)
			core.stageManager.RescanCandidates(activeActor); // Read-only discovery while GM stage controls are inactive.
	}
	if (core.IsTargetActor(activeActor))
	{
		auto binding = player.controller.bindings.find(activeActor);
		const int frame = unityFrame >= 0 ? unityFrame : s_fallbackFrame;
		const bool canDrive = g_motionSceneAllowed && !core.ensembleRestoreUnconfirmed && binding != player.controller.bindings.end() &&
			binding->second.bindPoseCaptured && player.controller.CanDriveActor(activeActor);
		if (!canDrive || player.state == GakuMotion::PlaybackState::Stopped)
		{
			if (canDrive)
			{
				const bool fallbackClean = g_fallbackPhysics.RestoreForCapture(player.controller);
				const bool bridgeClean = g_burstBridge.ClearForCapture();
				g_capturePhysicsUnconfirmed |= !fallbackClean || !bridgeClean;
			}
			if (g_physicsActor) ClearSecondaryPhysics();
		}
		else if (frame != g_physicsFrame || g_physicsActor != activeActor)
		{
            const bool photography = g_sceneOwner.AllowedContext() == GakuMotion::injection::Context::Photography;
            const bool paused = GakuMotion::live_physics_clock::IsTransportPaused(
                core.liveTakeoverActive, player.state == GakuMotion::PlaybackState::Paused);
            const int requested = paused ? 0 : core.config.secondaryPhysicsBackend;
            const bool quartz = requested == 2 && ((!photography && core.config.beforeQuartzExperiment) ||
                (!recordingPose && WantsNativeQuartz(core, player.controller, unityFrame)));
            const bool diagnostics = !photography && core.config.sleeveMuscleDiagnostics;
			if (requested != g_physicsBackend || quartz != g_physicsBeforeQuartz ||
				diagnostics != g_physicsSleeveDiagnostics ||
				activeActor != g_physicsActor || core.loadedMotionGeneration != g_physicsMotionGeneration ||
				(!paused && (!photography || !player.scrubbing) &&
                    (player.SeekCount() != g_physicsSeeks || player.scrubbing || player.currentTime + .001f < g_physicsTime)))
			{
				if (g_physicsActor == activeActor)
				{
					const bool fallbackClean = g_fallbackPhysics.RestoreForCapture(player.controller);
					const bool bridgeClean = g_burstBridge.ClearForCapture();
					g_capturePhysicsUnconfirmed |= !fallbackClean || !bridgeClean;
				}
				ClearSecondaryPhysics();
				g_burstBridge.RetryUnavailable();
				g_physicsBackend = requested;
				g_physicsBeforeQuartz = quartz;
				g_physicsSleeveDiagnostics = diagnostics;
				g_physicsMotionGeneration = core.loadedMotionGeneration;
				g_physicsActor = activeActor;
			}
			g_physicsSeeks = player.SeekCount();
			g_physicsTime = player.currentTime;
			g_physicsFrame = frame;
			const auto bodyEnd = std::chrono::steady_clock::now();
			auto& d = g_physicsDiagnostic;
			++d.body_calls;
			d.body_total_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(bodyEnd - bodyBegin).count();
			const auto dispatchBegin = bodyEnd;
			const float physicalDt = g_physicsLastTick.time_since_epoch().count() == 0
				                         ? 0.0f
				                         : std::chrono::duration<float>(dispatchBegin - g_physicsLastTick).count();
			g_physicsLastTick = dispatchBegin;
			// A seek or track change invalidates the packet. The same role clock
			// can receive the replacement pose in track preview.
			const bool nativeReadyToStart = photography || GakuMotion::live_physics_clock::CanPublish(
				player.state == GakuMotion::PlaybackState::Playing,
				player.state == GakuMotion::PlaybackState::Paused, g_burstBridge.HasCaptureInput(),
				core.liveTakeoverActive && !core.liveTakeoverFault && OwnsPrimaryMmdClock(activeActor),
				player.state == GakuMotion::PlaybackState::Preview && player.clip.total_frames > 0);
			bool native = requested == 2 && nativeReadyToStart && g_burstBridge.Publish(binding->second, player.controller,
			                                                      player.AppliedPoseTime(), frame,
			                                                      quartz,
			                                                      diagnostics,
                                                          unityFrame >= 0 && core.liveTakeoverActive &&
                                                          player.state == GakuMotion::PlaybackState::Playing, filterSceneForces);
			const std::string reason = paused ? "transport_paused" : requested == 2 ? (nativeReadyToStart ? g_burstBridge.reason : "native_waiting_for_playback") : requested == 1 ? "fallback" : "off";
			const int actual = GakuMotion::SelectSecondaryPhysicsBackend(requested, native,
                core.liveTakeoverActive || photography, reason, photography && core.config.photographyNativeOnly);
			if (requested == 2 && actual != 1 && g_physicsActual == 1)
			{
				ReleaseFallbackToNative(g_fallbackPhysics, binding->second, player.controller, 1);
			}
			g_physicsActual = actual;
			if (g_physicsActual == 1)
			{
				// Original engine jobs have completed at this LateUpdate callback.
				// Override only secondary local rotations after MMD body writes.
				PublishFallbackPhysics(core, g_fallbackPhysics, binding->second, player, 1, physicalDt, frame);
			}
			const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
				std::chrono::steady_clock::now() - dispatchBegin).count();
			++d.dispatch_calls;
			d.dispatch_last_ns = elapsed;
			d.dispatch_total_ns += elapsed;
			d.dispatch_max_ns = (std::max)(d.dispatch_max_ns, static_cast<uint64_t>(elapsed));
			d.version = GAKU_PHYSICS_DIAGNOSTICS_VERSION;
			d.size = sizeof(d);
			d.actor = reinterpret_cast<uintptr_t>(activeActor);
			++d.sequence;
			d.unity_frame = frame;
			d.playback_state = static_cast<int>(player.state);
			d.clip_time = player.currentTime;
			d.requested_backend = requested;
			d.actual_backend = g_physicsActual;
			d.bridge_state = g_burstBridge.status.state;
			d.bridge_fault = g_burstBridge.status.injection_fault;
			const auto stats = g_fallbackPhysics.GetStats();
			d.bound_bones = static_cast<uint32_t>(stats.boundBones);
			d.solved_bones = static_cast<uint32_t>(stats.solvedBones);
			d.fallback_calls = stats.publishCalls;
			d.fallback_total_ns = stats.totalCpuNs;
			d.fallback_clamps = stats.clamps;
			d.fallback_resets = stats.resets;
			const auto& perf = g_burstBridge.perf;
			d.bridge_publish_calls = perf.publish_calls;
			d.bridge_publish_total_ns = perf.publish_total_ns;
			d.bridge_native_calls = perf.native_passes;
			d.bridge_native_total_ns = perf.native_total_ns;
			d.native_solver_calls = perf.solver_calls;
			d.native_solver_total_ns = perf.solver_total_ns;
			d.bridge_failures = perf.failed_passes;
			d.bridge_expired_skips = perf.expired_skips;
			d.bridge_identity_skips = perf.identity_skips;
			auto& monitor = core.physicsMonitor;
			monitor.observed = true; monitor.live = core.liveTakeoverActive;
			monitor.actor = reinterpret_cast<uintptr_t>(activeActor); monitor.session = core.injectionSession;
			monitor.requested = requested; monitor.actual = g_physicsActual;
			monitor.beforeQuartzRequested = g_physicsBeforeQuartz;
			monitor.fault = g_burstBridge.status.injection_fault != 0;
			monitor.publishResult = g_burstBridge.lastPublishResult;
			monitor.swingCalls = g_burstBridge.status.swing_calls;
			monitor.matched = g_burstBridge.status.matched_passes;
			monitor.identitySkips = perf.identity_skips; monitor.expired = perf.expired_skips;
			monitor.failed = perf.failed_passes; monitor.writes = g_burstBridge.status.writes;
			core.physicsMonitorAt = dispatchBegin;
			// Bounded diagnostics only; selecting a native backend does not prove
			// that the native job actually consumed the motion packet.
			static auto physicsTraceTime = std::chrono::steady_clock::time_point{};
			if (player.state == GakuMotion::PlaybackState::Playing && g_hostContext.logInfo &&
			    dispatchBegin - physicsTraceTime >= std::chrono::seconds(3))
			{
				static uint64_t reportedRebinds = 0;
				if (stats.rebinds != reportedRebinds && stats.boundBones)
				{
					g_hostContext.logInfo("[GakuMotion][PhysicsRest] live=%d rebinds=%llu sampled=%s",
					    int(core.liveTakeoverActive), static_cast<unsigned long long>(stats.rebinds),
					    g_fallbackPhysics.RestSamples().c_str());
					reportedRebinds = stats.rebinds;
				}
				g_hostContext.logInfo("[GakuMotion][PhysicsTrace] live=%d requested=%d actual=%d dt=%.5f reason=%s bridge_state=%d fault=%d publish_result=%d bridge_result=%d profile=%.64s detail=%.192s native_passes=%llu solver_calls=%llu fallback_resets=%llu fallback_clamps=%llu bones=%zu solved=%zu input_compared=%zu input_changed=%zu input_mean_deg=%.3f input_max_deg=%.3f",
				    int(core.liveTakeoverActive), requested, g_physicsActual, physicalDt, reason.c_str(),
				    int(d.bridge_state), int(d.bridge_fault), g_burstBridge.lastPublishResult, g_burstBridge.status.last_result,
				    g_burstBridge.status.profile, g_burstBridge.status.detail, static_cast<unsigned long long>(d.bridge_native_calls),
				    static_cast<unsigned long long>(d.native_solver_calls), static_cast<unsigned long long>(d.fallback_resets),
				    static_cast<unsigned long long>(d.fallback_clamps), stats.boundBones, stats.solvedBones,
				    stats.inputCompared, stats.inputChanged, stats.inputMeanDeltaDegrees, stats.inputMaxDeltaDegrees);
				// These bridge counters are cumulative for the process. Logging the
				// raw hook, identity and expiry counts separately distinguishes an
				// unscheduled Swing job from a job that rejected this actor's packet.
				if (requested == 2 && nativeReadyToStart)
				{
					const auto& status = g_burstBridge.status;
					g_hostContext.logInfo("[GakuMotion][NativeSwingTrace] live=%d actor=%p swing_calls=%llu matched=%llu identity_skips=%llu expired_skips=%llu failed=%llu native_passes=%llu solver_calls=%llu status_actor=%p sequence=%llu writes=%u injected=%u source_frame=%d frame=%d",
					    int(core.liveTakeoverActive), activeActor,
					    static_cast<unsigned long long>(status.swing_calls), static_cast<unsigned long long>(status.matched_passes),
					    static_cast<unsigned long long>(perf.identity_skips), static_cast<unsigned long long>(perf.expired_skips),
					    static_cast<unsigned long long>(perf.failed_passes), static_cast<unsigned long long>(perf.native_passes),
					    static_cast<unsigned long long>(perf.solver_calls), status.actor,
					    static_cast<unsigned long long>(status.sequence), status.writes, status.injected, status.source_frame, frame);
				}
				physicsTraceTime = dispatchBegin;
			}
			if (reason != g_physicsReason)
			{
				g_physicsReason = reason;
                if (photography && native)
                    GakuMotion::host::Info("[GakuMotion][Photography] native-only Swing actor=%p; scene force filter requested", activeActor);
				// Transient by design: native_pending resolves to native within a
				// frame or two, so this is a trace, not a warning.
				GM_DEBUG("[GakuMotion][Physics] requested=%d actual=%d reason=%s", requested, g_physicsActual,
					reason.c_str());
			}
		}
	}
	if (core.burstTraceRequestedSeq > 0 && core.IsTargetActor(activeActor))
	{
		const auto seq = core.burstTraceRequestedSeq;
		core.burstTraceRequestedSeq = 0;
		const std::filesystem::path directory(core.diagnosticsRoot);
		const int result = g_burstBridge.DumpTraces((directory / "before_quartz_trace.json").wstring().c_str());
		LARGE_INTEGER qpc{}; QueryPerformanceCounter(&qpc);
		char json[1024]{};
		std::snprintf(json, sizeof(json),
			"{\"command_seq\":%lld,\"pid\":%lu,\"actor\":\"0x%llx\",\"unity_frame\":%d,"
			"\"clip_time\":%.6f,\"qpc_ticks\":%lld,\"enabled\":%s,\"sleeve_diagnostics\":%s,"
			"\"requested_backend\":%d,\"actual_backend\":%d,\"result\":%d}\n",
			seq, GetCurrentProcessId(), static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(activeActor)),
			unityFrame, player.currentTime, qpc.QuadPart, core.config.beforeQuartzExperiment ? "true" : "false",
			core.config.sleeveMuscleDiagnostics ? "true" : "false", core.config.secondaryPhysicsBackend,
			g_physicsActual, result);
		std::ofstream snapshot(directory / "before_quartz_snapshot.json", std::ios::binary | std::ios::trunc);
		snapshot << json;
		if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][BeforeQuartz] trace seq=%lld result=%d", seq, result);
	}
	// Native foot AO may have been derived before the post-actor callback.
	// Consume the completed body + secondary pose in the same tick.
    ExternalStage::UpdateHeldProps(core, activeActor);
	ActorGroundShadow::RefreshAfterPose(activeActor, poseSerialBefore);
	GroundShadowProbe::AfterPose(activeActor, poseSerialBefore);
    recordMainActorPose("after_plugin_pose", true);
    NativeSwingRenderPreview::Sample(core,activeActor,unityFrame,
        g_physicsActor == activeActor && g_physicsFrame == unityFrame && g_physicsActual == 2 &&
        g_burstBridge.status.actor == activeActor && g_burstBridge.status.injected &&
        g_burstBridge.status.source_frame == unityFrame-1);
	const auto* snapshotPlayer=ActorGroundShadow::PlayerForActor(activeActor);
	if (core.liveTakeoverActive && snapshotPlayer && snapshotPlayer->controller.footPoseWriteStamp.actor==activeActor &&
		snapshotPlayer->controller.footPoseWriteStamp.serial!=poseSerialBefore) {
		if (requestedArmSnapshot) LiveArmSnapshot::Record(activeActor,requestedArmSnapshot,"after_mmd_pose",core);
		if (periodicArmSnapshot) LiveArmSnapshot::Record(activeActor,periodicArmSnapshot,"after_mmd_pose",core);
	}
#ifdef GKMOTION_ENABLE_SHOE_MESH_PROBE
	// Independent one-shot geometry evidence. Keep #054's observer and playback
	// untouched; only the explicit request file enables this detached snapshot.
	// Resolve here, not UnityReady: the loader can dispatch UnityReady on a worker.
	static bool shoeProbeResolved = false;
	if (g_motionSceneAllowed && core.IsTargetActor(activeActor) &&
		(player.controller.targetActor || player.controller.currentBinding.actor == activeActor))
	{
		if (!shoeProbeResolved)
		{
			ShoeMeshProbe::Resolve(g_gameAssembly, core.diagnosticsRoot);
			shoeProbeResolved = true;
		}
		ShoeMeshProbe::Tick(activeActor, unityFrame, player.currentTime);
	}
	else if (g_shoeProbeSceneName == "Live")
	{
		// Official Live evidence is independent of custom playback ownership.
		// Exact PID/scene/actor request matching precedes Resolve; no matching
		// request means no probe metadata resolution or managed getter calls.
		ShoeMeshProbe::SnapshotContext context;
		context.source = ShoeMeshProbe::Source::OfficialLive;
		context.processId = GetCurrentProcessId();
		context.sceneHandle = sceneHandle;
		context.sceneName = g_shoeProbeSceneName;
		if (ShoeMeshProbe::OfficialRequestReady(core.diagnosticsRoot, activeActor, context))
		{
			if (!shoeProbeResolved)
			{
				ShoeMeshProbe::Resolve(g_gameAssembly, core.diagnosticsRoot);
				shoeProbeResolved = true;
			}
			// The custom player's time cannot describe an official animation.
			// The context serializes clip_time=null and an unavailable clock.
			ShoeMeshProbe::Tick(activeActor, unityFrame, 0.0f, &context);
		}
	}
#endif
}
