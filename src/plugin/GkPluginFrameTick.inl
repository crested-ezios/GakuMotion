// Unity main thread, at most once per frame. Frame-scoped work that needs no
// actor (deferred queue drains, timers) would go here; actor work belongs to
// MotionActorTick.
static void MotionTickImpl(const char*& phase)
{
    const auto tickStarted = PluginTickClock::now();
    const auto phases = g_livePerf;
    g_livePerf = {};
    const auto actorTickTime = g_actorTickTime;
    const auto frameTickTime = g_frameTickTime;
    const auto actorTickCalls = g_actorTickCalls;
    g_actorTickTime = g_frameTickTime = {};
    g_actorTickCalls = 0;
    const PluginTickTimer profile{g_frameTickTime};
	// Preferences and file jobs do not need a dancer. The import UI is already
	// usable in Photography preparation, before any actor callback can arrive.
	// Playback and scene commands retain their actor timing and queue order.
	phase = "pending-commands";
	{
		auto& core = GakuMotion::Core::Instance();
		std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
		core.ProcessPendingStageLoadCommands();
		core.ProcessPendingLibraryCommands();
		core.ProcessPendingActorlessControlV1Commands();
		core.RejectObsoleteControlCommands();
		core.UpdateLibraryTempo();
	}
	if (g_runtimeReady.load(std::memory_order_acquire))
	{
		// Also restore at the next tick if the pipeline inlined its end event.
		phase = "release-projection";
		if (CameraBridge::OnUnityThread()) LiveAspectPreview::ReleaseProjection();
		if (auto adapter = EnsureAutoToolsAdapter()) adapter->OnTick();
		phase = "resolve-types";
		ResolveDeferredManagedTypes();
		StageLoader::ResolveDeferredTypeObjects();
		phase = "refresh-context";
		RefreshProtectedContext();
		auto& core = GakuMotion::Core::Instance();
		std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
        if (ProtectionOnUnityThread())
        {
            TickStudio(core);
            phase = "live-equipment";
            LiveEquipmentRuntime::Tick();
            phase = "camera-handoff";
            core.camera.RetryPendingHandoffRelease();
            phase = "external-stage";
            const bool photographyLightingContext = IsStagePhotography();
            const int photographyScene = photographyLightingContext ? g_sceneOwner.sceneHandle : 0;
            if (photographyScene != core.photographyLightingScene)
            {
                core.photographyLightingScene = photographyScene;
                core.photographyFixedActorLighting = false;
                core.actorLightingSampleActor = 0;
                core.fixedActorLightingNotice.clear();
            }
            if (photographyScene && core.PhotographyLightingFollowsStage(ExternalStage::SelectedBundle().empty()))
            {
                core.photographyFixedActorLighting = false;
                core.actorLightingSampleActor = 0;
            }
            const bool externalStageAdmitted = photographyLightingContext && GakuMotion::externalStageEnabled.load() &&
                !GakuMotion::visual_handoff::Requested() && !StageOwnsPhotographyBackground();
            const int nativeBackground = externalStageAdmitted &&
                SceneOwnerRuntime::cachedActiveScene.starts_with("env_3d_") &&
                g_verifiedActiveSceneHandle != g_sceneOwner.sceneHandle ? g_verifiedActiveSceneHandle : 0;
            void* stageActor = core.player.controller.targetActor;
            if (!stageActor && !core.sceneActorRegistry.Entries().empty()) stageActor = core.sceneActorRegistry.Entries().front().actor;
            ExternalStage::Tick(externalStageAdmitted, nativeBackground, g_sceneOwner, stageActor,
                core.player.state == GakuMotion::PlaybackState::Stopped ? &core.player.controller : nullptr);
            if (ExternalStage::status.load() == 1)
            {
                if (GakuMotion::externalStageLocate.exchange(false))
                {
                    GakuMotion::Core::ActorStart start{};
                    const bool ready = GakuMotion::Core::ReadActorStart(core.player, start);
                    if (ready)
                    {
                        const auto& anchor = ExternalStage::stageAnchor;
                        auto offset = core.player.controller.initialPositionOffset;
                        offset.x += anchor.x - start.world.x;
                        offset.z += anchor.z - start.world.z;
                        // The stage keeps the MMD X/Z basis, while GKClip negates both axes.
                        // Rotate the character travel into the stage basis around its first frame.
                        constexpr float radiansToDegrees = 57.2957795131f;
                        const float yaw = std::remainder(
                            ExternalStage::stageYaw * radiansToDegrees + 180.0f - start.heading, 360.0f);
                        core.QueueInitialPosition(offset);
                        core.QueueInitialYaw(yaw);
                        core.QueuePause();
                        core.QueueSeek(0);
                        GakuMotion::externalStageSeek.store(0);
                        GakuMotion::host::Info("[GakuMotion][ExternalStage] Place01 anchor=(%g,%g,%g) actor_start=(%g,%g,%g) offset=(%g,%g,%g) yaw=%g",
                            anchor.x, anchor.y, anchor.z, start.world.x, start.world.y, start.world.z,
                            offset.x, offset.y, offset.z, yaw);
                    }
                    GakuMotion::externalStageLocateResult.store(ready ? 1 : -1);
                }
                if (GakuMotion::externalStageMeasure.exchange(false))
                {
                    const auto height = ExternalStage::MeasureActorHeight(stageActor);
                    GakuMotion::externalStageActorHeight.store(height);
                    GakuMotion::host::Info("[GakuMotion][ExternalStage] actor bounds height=%g door=2.52 bench=0.885", height);
                }
            }
            else
            {
                GakuMotion::externalStageLocate.store(false);
                GakuMotion::externalStageMeasure.store(false);
                GakuMotion::externalStageLocateResult.store(0);
                GakuMotion::externalStageActorHeight.store(0);
            }
            ExternalStage::TickTimeline(core.player.meniSourceMotion ? core.player.AppliedMotionSourceTime() : core.player.currentTime,
                                        core.player.clip.total_frames != 0);
            ActorModelVisibility::UpdateMeniStage(core,
                externalStageAdmitted && ExternalStage::UsingMeni() && ExternalStage::status.load() == 1 &&
                !GakuMotion::visual_handoff::Requested() && core.injectionPolicy.Read().captureDepth == 0,
                GakuMotion::externalStageVisibilityFirst.load(), GakuMotion::externalStageVisibilitySecond.load());
            if (ExternalStage::UsingMeni())
            {
                ExternalStage::UpdateHeldProps(core);
                ExternalStage::UpdateContactShadows(core);
                ExternalStage::UpdateForegroundMask(core.camera);
            }
            GakuMotion::externalStageStatus.store(ExternalStage::status.load());
            bool mutePhotographyBgm = false;
            {
                std::lock_guard<std::mutex> stageLock(core.stageManager.stageMutex);
                core.photographySceneMusic.Update(photographyScene, core.stageManager.settings.muteNativeBgm);
                mutePhotographyBgm = core.stageManager.settings.muteNativeBgm;
            }
            NativeAudio::Sync();
            PhotographyBgm::Tick(mutePhotographyBgm && !core.captureSuspended &&
                core.injectionPolicy.Read().captureDepth == 0 && g_activeSceneVerified &&
                GakuMotion::stage_load::receipt.Context(SceneOwnerRuntime::cachedActiveScene,
                    g_verifiedOwnerSceneName, g_sceneOwner) == GakuMotion::injection::Context::Photography);
        }
		phase = "actor-ambient";
		ExternalStage::TickActorAmbient(core);
		PollCostumeCapture(core);
        phase = "live-frame-monitor";
        const bool frameLog = core.liveFrameMonitor.Update(tickStarted,
            core.liveViewingConfirmed && core.liveObservation.confirmed, core.liveOwnerToken, core.liveOwnerScene);
        if (frameLog && g_hostContext.logWarn) {
            GakuFrameContextV1 context{};
            GakuMotion_GetFrameContext(&context, sizeof(context));
            const auto& frame = core.liveFrameMonitor.display;
            SYSTEMTIME time{}; GetLocalTime(&time);
            g_hostContext.logWarn("[GakuMotion][LiveFrame][Stall] time=%04u-%02u-%02uT%02u:%02u:%02u.%03u frame_ms=%.2f baseline_ms=%.2f fps_1s=%.1f live_time=%.3f motion_time=%.3f live_paused=%u takeover=%u followers=%u motion_state=%d plugin_frame_tick_ms=%.3f plugin_actor_ticks=%u plugin_actor_tick_ms=%.3f physics_requested=%u physics_actual=%u physics_dispatch_ms=%.3f physics_native_avg_ms=%.3f physics_solver_avg_ms=%.3f failures=%llu expired=%llu identity_skips=%llu",
                time.wYear,time.wMonth,time.wDay,time.wHour,time.wMinute,time.wSecond,time.wMilliseconds,
                frame.lastStallMs,frame.baselineMs,frame.fps,context.liveTime,context.motionTime,context.livePaused,context.takeover,
                context.boundFollowers,static_cast<int>(core.player.state),
                std::chrono::duration<double, std::milli>(frameTickTime).count(),actorTickCalls,
                std::chrono::duration<double, std::milli>(actorTickTime).count(),context.physicsRequested,context.physicsActual,context.physicsDispatchNs/1e6,
                context.physicsNativeNs/1e6,context.physicsSolverNs/1e6,
                static_cast<unsigned long long>(context.physicsFailures),static_cast<unsigned long long>(context.physicsExpired),
                static_cast<unsigned long long>(context.physicsIdentitySkips));
        }
        static auto nextPhaseLog = PluginTickClock::time_point{};
        if (core.liveViewingConfirmed && core.liveObservation.confirmed && g_hostContext.logInfo &&
            (frameLog || tickStarted >= nextPhaseLog)) {
            nextPhaseLog = tickStarted + std::chrono::seconds(1);
            const auto ms = [](auto elapsed) { return std::chrono::duration<double,std::milli>(elapsed).count(); };
            g_hostContext.logInfo(
                "[GakuMotion][LiveFramePhases] motion_time=%.3f frame_ms=%.2f fps_1s=%.1f stall=%d frame_tick_ms=%.3f actor_tick_ms=%.3f protection_ms=%.3f presenter_scan_ms=%.3f roster_ms=%.3f actor_clock_ms=%.3f sample_log_ms=%.3f smooth_ms=%.3f render_apply_ms=%.3f render_restore_ms=%.3f",
                core.player.currentTime,core.liveFrameMonitor.display.frameMs,core.liveFrameMonitor.display.fps,int(frameLog),
                ms(frameTickTime),ms(actorTickTime),ms(phases.protection),ms(phases.presenterScan),ms(phases.roster),
                ms(phases.clock),ms(phases.diagnostics),ms(phases.smooth),ms(phases.renderApply),ms(phases.renderRestore));
        }
		if(core.swingReportLoadPending) {
			core.swingReportLoadPending=false;
			try {
				std::filesystem::path latest; std::filesystem::file_time_type latestTime{};
				if(!core.diagnosticsRoot.empty()) for(const auto& entry:std::filesystem::directory_iterator(GakuMotion::MotionPathFromUtf8(core.diagnosticsRoot))) {
					const auto name=entry.path().filename().wstring();
					if(entry.is_regular_file() && name.starts_with(L"live_native_observe_") && entry.path().extension()==L".json" &&
						(latest.empty() || entry.last_write_time()>latestTime)) { latest=entry.path(); latestTime=entry.last_write_time(); }
				}
				GakuMotion::jsonlite::Value json; std::string error;
				if(!latest.empty() && GakuMotion::jsonlite::ParseFile(GakuMotion::MotionPathToUtf8(latest),json,error)) {
					auto report=GakuMotion::ParseSwingCheckpointReport(json); report.source=GakuMotion::MotionPathToUtf8(latest.filename());
					core.physicsMonitor.checkpointReport=std::move(report); core.physicsMonitor.checkpointReportOwner=0;
					core.liveControlNotice=core.physicsMonitor.checkpointReport.parsed?"已读取历史报告；不会用于当前角色写入。":"报告缺少列表实例数据。";
				} else core.liveControlNotice="没有找到可读的 Swing 报告。";
			} catch(...) { core.liveControlNotice="读取 Swing 报告失败。"; }
		}
		if (core.liveViewingConfirmed && core.liveObservation.confirmed && core.liveOwnerToken)
		{
			const auto access = LiveRuntimeAccess();
			void* livePresenter = GakuMotion::live_takeover::SceneField(g_liveApi, access,
				reinterpret_cast<void*>(core.liveOwnerToken), "_live", g_liveApi.presenterClass);
			LiveSchedulingProbe::InstallEnd(g_liveApi.presenterClass, GroundShadowProbeBootstrap::Resolve(g_gameAssembly).method);
			void* graphPlayer = LiveAnimatorProbe::observedOwner == core.liveOwnerToken && LiveAnimatorProbe::observedScene == core.liveOwnerScene ?
				reinterpret_cast<void*>(LiveAnimatorProbe::observedPlayer) : nullptr;
			const int phase = core.liveTakeoverActive ? 2 : core.liveObservation.paused ? 1 : 0;
			LiveSchedulingProbe::SetTargets(graphPlayer, livePresenter, phase);
			const auto owner = core.liveOwnerToken, presenterId = reinterpret_cast<uintptr_t>(livePresenter);
			const bool canArm = GakuMotion::live_end_loop::CallbackReplayEnabled && core.liveLoopEnabled && LiveSchedulingProbe::endTarget && presenterId && phase == 0 &&
				core.liveLoopOwner == owner && core.liveLoopScene == core.liveOwnerScene &&
				core.injectionPolicy.Read().captureDepth == 0 && GakuMotion::capture::LiveAutoPhotoIdle();
			if (canArm && (g_loopBoundOwner != owner || g_loopBoundPresenter != presenterId || g_loopBoundScene != core.liveOwnerScene)) {
				g_liveEndLoopGuard.Disarm();
				if (g_liveEndLoopGuard.Arm({owner, presenterId, core.liveOwnerScene, true, false, false, false, false})) {
					g_loopBoundOwner = owner; g_loopBoundPresenter = presenterId; g_loopBoundScene = core.liveOwnerScene;
				}
			}
			if (!canArm) { g_liveEndLoopGuard.Disarm(); g_loopBoundOwner = g_loopBoundPresenter = 0; g_loopBoundScene = 0; }
			if (canArm && core.liveObservation.time >= core.liveObservation.duration - 2.0f) {
				g_loopNearEnd = true; g_loopNearEndAt = std::chrono::steady_clock::now();
			} else g_loopNearEnd = false;
			LiveSchedulingProbe::endInterceptor.store(canArm && g_loopBoundOwner == owner ? &TryInterceptLiveEndGuarded : nullptr, std::memory_order_release);
		}
		else { LiveSchedulingProbe::endInterceptor.store(nullptr, std::memory_order_release); LiveSchedulingProbe::SetTargets(nullptr, nullptr, 3);
			g_liveEndLoopGuard.Disarm(); g_loopBoundOwner = g_loopBoundPresenter = 0; g_loopBoundScene = 0; g_loopNearEnd = false; }
		{
			auto& monitor = core.physicsMonitor;
			monitor.scheduleEvalDeltaHook = LiveSchedulingProbe::evalDeltaTarget != nullptr;
			monitor.endLoopStatus=LiveSchedulingProbe::restartStatus.load(); monitor.endLoopAttempts=LiveSchedulingProbe::restartAttempts.load();
			monitor.scheduleEvalPlainHook = LiveSchedulingProbe::evalPlainTarget != nullptr;
			monitor.scheduleEndCheckHook = LiveSchedulingProbe::checkTarget != nullptr;
			monitor.scheduleEndHook = LiveSchedulingProbe::endTarget != nullptr;
			for (int i = 0; i < 3; ++i) {
				monitor.scheduleEvalDelta[i] = LiveSchedulingProbe::evalDelta[i].load(std::memory_order_relaxed);
				monitor.scheduleEvalPlain[i] = LiveSchedulingProbe::evalPlain[i].load(std::memory_order_relaxed);
				monitor.scheduleChecks[i] = LiveSchedulingProbe::checks[i].load(std::memory_order_relaxed);
				monitor.scheduleEnds[i] = LiveSchedulingProbe::ends[i].load(std::memory_order_relaxed);
			}
			monitor.scheduleLastDelta = LiveSchedulingProbe::Float(LiveSchedulingProbe::lastDeltaBits.load(std::memory_order_relaxed));
			monitor.scheduleLastEndTime = LiveSchedulingProbe::Float(LiveSchedulingProbe::lastCheckBits.load(std::memory_order_relaxed));
			static uintptr_t meterOwner{},meterPlayer{};static int meterScene{};
			const auto clockNow=std::chrono::steady_clock::now();
			const double seconds=std::chrono::duration<double>(clockNow.time_since_epoch()).count();
			const auto observedPlayer=LiveSchedulingProbe::actorPlayer.load();
			if(meterOwner!=core.liveOwnerToken||meterScene!=core.liveOwnerScene||meterPlayer!=observedPlayer){
				monitor.liveEvalMeter.Reset();monitor.liveSwingMeter.Reset();
				meterOwner=core.liveOwnerToken;meterScene=core.liveOwnerScene;meterPlayer=observedPlayer;
			}
			monitor.liveTelemetryActive=core.liveViewingConfirmed&&core.liveObservation.confirmed&&core.liveOwnerToken;
			monitor.liveTelemetryClockTrial=core.liveActorClockActive;
			monitor.liveTelemetryPhase=core.liveTakeoverActive?2:core.liveObservation.paused?1:0;
			monitor.liveTelemetryTime=seconds;
			uint64_t evalCount{};for(int p=0;p<3;++p)evalCount+=monitor.scheduleEvalDelta[p]+monitor.scheduleEvalPlain[p];
			monitor.liveEvalMeter.Sample(evalCount,monitor.liveTelemetryActive&&observedPlayer&&
				(monitor.scheduleEvalDeltaHook||monitor.scheduleEvalPlainHook),seconds);
			static auto nextSwingPoll=std::chrono::steady_clock::time_point{};
			if(clockNow>=nextSwingPoll){GbbStatus observed{};const bool known=monitor.liveTelemetryActive&&g_burstBridge.ReadObservationStatus(observed);
				monitor.liveSwingMeter.Sample(observed.swing_calls,known,seconds);nextSwingPoll=clockNow+std::chrono::milliseconds(250);}
			const auto timingEpoch = LiveSchedulingProbe::timingEpoch.load();
			monitor.scheduleTimingSamples = (std::min)(LiveSchedulingProbe::timingCount.load(), static_cast<unsigned>(LiveSchedulingProbe::evalTimings.size()));
			monitor.scheduleTimingCompleted = 0;
			for (unsigned i = 0; i < monitor.scheduleTimingSamples; ++i)
				if (LiveSchedulingProbe::evalTimings[i].epoch.load() == timingEpoch && LiveSchedulingProbe::evalTimings[i].end.load()) ++monitor.scheduleTimingCompleted;
			static auto nextScheduleLog = std::chrono::steady_clock::time_point{};
			static uint64_t lastLoggedEnds = 0;
			const auto now = std::chrono::steady_clock::now();
			const uint64_t endTotal = monitor.scheduleEnds[0] + monitor.scheduleEnds[1] + monitor.scheduleEnds[2];
			if (g_developerDiagnostics && now >= nextScheduleLog && (core.liveViewingConfirmed || endTotal != lastLoggedEnds)) {
				if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][LiveScheduling] owner=%p player=%p eval_hooks=%d/%d end_hooks=%d/%d eval_float=%llu/%llu/%llu eval_plain=%llu/%llu/%llu end_check=%llu/%llu/%llu end_callback=%llu/%llu/%llu last_dt=%.6f last_end_time=%.3f callers=%p/%p/%p restart_attempts=%llu restart_status=%d; phases=playing/paused/takeover cumulative",
					reinterpret_cast<void*>(core.liveOwnerToken), reinterpret_cast<void*>(LiveSchedulingProbe::actorPlayer.load()),
					int(monitor.scheduleEvalDeltaHook), int(monitor.scheduleEvalPlainHook), int(monitor.scheduleEndCheckHook), int(monitor.scheduleEndHook),
					static_cast<unsigned long long>(monitor.scheduleEvalDelta[0]), static_cast<unsigned long long>(monitor.scheduleEvalDelta[1]), static_cast<unsigned long long>(monitor.scheduleEvalDelta[2]),
					static_cast<unsigned long long>(monitor.scheduleEvalPlain[0]), static_cast<unsigned long long>(monitor.scheduleEvalPlain[1]), static_cast<unsigned long long>(monitor.scheduleEvalPlain[2]),
					static_cast<unsigned long long>(monitor.scheduleChecks[0]), static_cast<unsigned long long>(monitor.scheduleChecks[1]), static_cast<unsigned long long>(monitor.scheduleChecks[2]),
					static_cast<unsigned long long>(monitor.scheduleEnds[0]), static_cast<unsigned long long>(monitor.scheduleEnds[1]), static_cast<unsigned long long>(monitor.scheduleEnds[2]),
					monitor.scheduleLastDelta, monitor.scheduleLastEndTime, reinterpret_cast<void*>(LiveSchedulingProbe::evalCaller.load()),
					reinterpret_cast<void*>(LiveSchedulingProbe::checkCaller.load()), reinterpret_cast<void*>(LiveSchedulingProbe::endCaller.load()),
					static_cast<unsigned long long>(LiveSchedulingProbe::restartAttempts.load()), LiveSchedulingProbe::restartStatus.load());
				nextScheduleLog = now + std::chrono::seconds(5);
				lastLoggedEnds = endTotal;
			}
		}
		// One bounded observation of the game's own unpaused Live jobs before
		// takeover. The companion exports forward-only probes: no actor packet or
		// MMD injection is submitted. Stop before pausing or leaving the scene.
		static uintptr_t probeOwner = 0, visitedOwner = 0;
		static int probeScene = 0, visitedScene = 0;
		static bool nativeProbeActive = false;
		static uint64_t probeBaseCalls = 0;
		static bool probeBaseAvailable = false;
		static GakuMotion::live_takeover::PlaybackProbeGate playbackProbeGate;
		static auto nativeProbeStart = std::chrono::steady_clock::time_point{};
		static auto nativeProbeLastRead = std::chrono::steady_clock::time_point{};
		const auto probeNow = std::chrono::steady_clock::now();
		const bool probeEligible = g_developerDiagnostics && core.liveViewingConfirmed && core.liveObservation.confirmed &&
		    !core.liveObservation.paused && !core.liveTakeoverActive && !core.liveTakeoverRequest && !core.liveSeekPending && !core.livePauseRequest &&
		    core.liveOwnerToken && core.injectionPolicy.Read().captureDepth == 0;
		const bool playbackAdvancing = playbackProbeGate.Observe(core.liveOwnerToken, core.liveOwnerScene,
			probeEligible, core.liveObservation.time,
			std::chrono::duration<double>(probeNow.time_since_epoch()).count());
		if (nativeProbeActive && probeOwner == core.liveOwnerToken && probeScene == core.liveOwnerScene)
		{
			if (probeNow - nativeProbeLastRead >= std::chrono::milliseconds(250))
			{
				GbbPerf observation{};
				if (probeBaseAvailable && g_burstBridge.ReadObservationPerf(observation) && observation.delta_probe_calls >= probeBaseCalls)
				{
					core.physicsMonitor.liveDeltaCalls = observation.delta_probe_calls - probeBaseCalls;
					core.physicsMonitor.liveDeltaKnown = true;
				}
				nativeProbeLastRead = probeNow;
			}
			core.physicsMonitor.liveObserveSeconds = std::chrono::duration<float>(probeNow - nativeProbeStart).count();
			if (core.liveObservation.confirmed) core.physicsMonitor.liveTimeEnd = core.liveObservation.time;
		}
		const bool probeInterrupted = !probeEligible || !playbackAdvancing || probeOwner != core.liveOwnerToken || probeScene != core.liveOwnerScene;
		if (nativeProbeActive && (probeInterrupted ||
		                          probeNow - nativeProbeStart >= std::chrono::seconds(5)))
		{
			LiveSchedulingProbe::StopTiming();
			void* sampledActor{}; uint64_t matched{}, other{}, bad{};
			const int actorRead = g_burstBridge.ReadActorObservation(&sampledActor, &matched, &other, &bad);
			if (actorRead == GBB_OK && probeOwner == core.liveOwnerToken && probeScene == core.liveOwnerScene) {
				auto& m = core.physicsMonitor; m.liveActorProbeResult = GBB_OK;
				m.liveActorToken = reinterpret_cast<uint64_t>(sampledActor); m.liveActorMatches = matched;
				m.liveActorOther = other; m.liveActorBad = bad;
			}
			if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][LiveActorSwing] actor=%p read=%d matched=%llu other=%llu bad=%llu interrupted=%d",
				sampledActor, actorRead, static_cast<unsigned long long>(matched), static_cast<unsigned long long>(other),
				static_cast<unsigned long long>(bad), int(probeInterrupted));
			const int endResult = g_burstBridge.EndReadOnlyProbe();
			if (endResult == GBB_OK)
			{
				nativeProbeActive = false;
				const auto output = GakuMotion::MotionPathFromUtf8(core.diagnosticsRoot) /
				    (L"live_native_observe_" + std::to_wstring(GetCurrentProcessId()) + L".json");
				const int dumpResult = g_burstBridge.DumpTraces(output.wstring().c_str());
				LiveSchedulingProbe::LogTimings();
				if (probeOwner == core.liveOwnerToken && probeScene == core.liveOwnerScene)
				{
					auto& monitor = core.physicsMonitor;
					monitor.liveObserveState = dumpResult == GBB_OK ? (probeInterrupted ? 3 : 2) : -1;
					GakuMotion::jsonlite::Value json; std::string error;
					if (dumpResult == GBB_OK && GakuMotion::jsonlite::ParseFile(GakuMotion::MotionPathToUtf8(output), json, error))
					{
						const auto summary = GakuMotion::ParseLiveProbeSummary(json);
						monitor.checkpointReport=GakuMotion::ParseSwingCheckpointReport(json);
						monitor.checkpointReport.source=GakuMotion::MotionPathToUtf8(output.filename()); monitor.checkpointReportOwner=probeOwner;
						monitor.liveSwingKnown = summary.valid; monitor.liveSwingCalls = summary.swingCalls;
						monitor.liveSwingMinDt = summary.minDt; monitor.liveSwingMaxDt = summary.maxDt;
					}
				}
				if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][LiveNativeObserve] ended=%d dump=%d elapsed=%.2f", endResult, dumpResult,
				    std::chrono::duration<double>(probeNow - nativeProbeStart).count());
			}
			else if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][LiveNativeObserve] stop unavailable=%d", endResult);
		}
		if (!nativeProbeActive && probeEligible && playbackAdvancing && (visitedOwner != core.liveOwnerToken || visitedScene != core.liveOwnerScene))
		{
			visitedOwner = core.liveOwnerToken; visitedScene = core.liveOwnerScene;
			const int beginResult = g_burstBridge.BeginReadOnlyProbe();
			if (beginResult == GBB_OK)
			{
				LiveSchedulingProbe::BeginTiming();
				nativeProbeActive = true; nativeProbeStart = probeNow;
				probeOwner = core.liveOwnerToken; probeScene = core.liveOwnerScene;
				GbbPerf observation{};
				const bool baselineAvailable = g_burstBridge.ReadObservationPerf(observation);
				probeBaseAvailable = baselineAvailable;
				probeBaseCalls = baselineAvailable ? observation.delta_probe_calls : 0;
				auto& monitor = core.physicsMonitor;
				monitor.liveObserveOwner = core.liveOwnerToken; monitor.liveObserveState = 1;
				monitor.liveDeltaCalls = 0; monitor.liveObserveSeconds = 0; monitor.liveSwingKnown = false;
				monitor.liveActorProbeResult = GBB_PENDING; monitor.liveActorToken = 0;
				monitor.liveActorMatches = monitor.liveActorOther = monitor.liveActorBad = 0;
				monitor.liveDeltaKnown = baselineAvailable;
				monitor.liveTimeStart = monitor.liveTimeEnd = core.liveObservation.time;
			}
			else { core.physicsMonitor.liveObserveOwner = core.liveOwnerToken; core.physicsMonitor.liveObserveState = -1; }
			if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][LiveNativeObserve] begin=%d; no motion input", beginResult);
		}
		phase = "live-takeover";
		if (core.liveTakeoverFault && core.liveOwnerToken && core.liveFaultOwner &&
			core.liveOwnerToken != core.liveFaultOwner)
		{
			g_liveDriver.Observe({core.liveOwnerToken, false, false, false});
			if (g_liveDriver.State() == GakuMotion::live_takeover::Phase::Off)
			{
				core.liveTakeoverFault = false;
				core.liveFaultOwner = 0;
				g_liveTakeoverEnabled.store(false, std::memory_order_release);
			}
		}
		if (core.liveTakeoverActive && core.injectionPolicy.Read().captureDepth == 0 &&
			GakuMotion::capture::LiveAutoPhotoIdle())
		{
            if (g_liveDriver.State() != GakuMotion::live_takeover::Phase::Off)
                g_liveDriver.Observe(CurrentLiveTakeoverEvidence()); // This tick already refreshed the scene.
			if (!g_liveDriver.MayInject())
			{
				if (!LiveActorProps::RestoreAll(core)) g_capturePhysicsUnconfirmed = true;
				else { core.actorPropHidden.clear(); core.actorProps.clear(); }
                if (!ActorModelVisibility::RestoreAll(core)) g_capturePhysicsUnconfirmed = true;
				if (!LiveWindOverride::Restore(g_liveTakeoverOwner, g_liveTakeoverScene)) g_capturePhysicsUnconfirmed = true;
				if(LiveActorClockMvp::active)RestoreActorClockMvp("takeover_lost");
				core.liveTakeoverFault = g_liveDriver.State() == GakuMotion::live_takeover::Phase::Failed;
				if (core.liveTakeoverFault) core.liveFaultOwner = g_liveTakeoverOwner;
				core.liveTakeoverActive = false;
				g_liveTakeoverEnabled.store(core.liveTakeoverFault, std::memory_order_release);
				g_liveTakeoverOwner = 0;
				g_liveTakeoverScene = 0;
				core.liveControlNotice = core.liveTakeoverFault ?
					"Live 状态或角色归属无法确认，已停止接管；请重新进入场景。" : "Live 已离开，接管已结束。";
				RefreshProtectedContext(true);
			}
		}
		if (core.liveTakeoverRequest)
		{
			const int request = core.liveTakeoverRequest;
			const bool rosterExit = request == LiveRosterExitRequest;
			const bool exitRequested = request == 2 || rosterExit;
			const uintptr_t requestedOwner = core.liveTakeoverRequestOwner;
			const int requestedScene = core.liveTakeoverRequestScene;
			if (exitRequested && g_hostContext.logInfo)
				g_hostContext.logInfo("[GakuMotion][LiveExit] requested scene=%d source=%s",
					requestedScene, rosterExit ? "roster_change" : "manual");
			core.liveTakeoverRequest = 0; core.liveTakeoverRequestOwner = 0; core.liveTakeoverRequestScene = 0;
			core.livePauseRequest = 0; core.livePauseRequestOwner = 0; core.livePauseRequestScene = 0;
			RefreshProtectedContext(true);
			if (request == 1 && requestedOwner && requestedOwner == core.liveOwnerToken && requestedScene == core.liveOwnerScene &&
				core.liveTakeoverAvailable && !core.liveTakeoverActive)
			{
				g_liveTakeoverOwner = requestedOwner;
				g_liveTakeoverScene = requestedScene;
				g_liveDriver.Enable();
				core.liveTakeoverActive = g_liveDriver.MayInject();
				g_liveTakeoverEnabled.store(core.liveTakeoverActive, std::memory_order_release);
				core.liveTakeoverFault = g_liveDriver.State() == GakuMotion::live_takeover::Phase::Failed;
				if (core.liveTakeoverFault) core.liveFaultOwner = requestedOwner;
				if (!core.liveTakeoverActive) { g_liveTakeoverOwner = 0; g_liveTakeoverScene = 0; }
				core.liveControlNotice = core.liveTakeoverActive ? "Live 已暂停，可以为场景角色选择动作。" :
					"未能确认 Live 暂停和角色状态，未开启接管。";
				if (g_hostContext.logInfo) g_hostContext.logInfo(
					"[GakuMotion][LiveEnter] finished scene=%d active=%d driver_phase=%d",
					requestedScene, int(core.liveTakeoverActive), int(g_liveDriver.State()));
			}
			else if (exitRequested && requestedOwner && requestedOwner == core.liveOwnerToken && requestedScene == core.liveOwnerScene &&
				core.liveTakeoverActive && core.injectionPolicy.Read().captureDepth == 0)
			{
				const bool resumeLive = g_liveDriver.OwnsPause();
				if (!LiveActorProps::RestoreAll(core)) {
					if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][LiveExit] blocked scene=%d step=props", requestedScene);
					core.liveControlNotice = "角色道具恢复未确认，Live 保持暂停；请重试退出接管。";
					return;
				}
                if (!ActorModelVisibility::RestoreAll(core)) {
                    if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][LiveExit] blocked scene=%d step=models", requestedScene);
                    core.liveControlNotice = "角色模型恢复未确认，Live 保持暂停；请重试退出接管。";
                    return;
                }
				const char* windFailure = nullptr;
				if (!LiveWindOverride::Restore(requestedOwner, requestedScene, &windFailure)) {
					if (g_hostContext.logWarn) g_hostContext.logWarn(
						"[GakuMotion][LiveExit] blocked scene=%d step=wind reason=%s lease_scene=%d",
						requestedScene, windFailure ? windFailure : "unknown", LiveWindOverride::lease.scene);
					core.liveControlNotice = "风力恢复未确认，Live 保持暂停；请重试退出接管。";
					return;
				}
				if (!LiveAspectPreview::Restore(true)) {
					core.liveControlNotice = "原画幅恢复未确认，Live 保持暂停；请重试退出接管。";
					return;
				}
				const bool independent = g_primaryUsesIndependentGraph;
				const bool clockClean=!LiveActorClockMvp::active||RestoreActorClockMvp("takeover_disable");
				if (independent && !clockClean) {
					core.liveControlNotice = "独立角色图恢复未确认，Live 保持暂停。";
					return;
				}
				g_liveDriver.Disable();
				const bool clean = clockClean && g_liveDriver.State() == GakuMotion::live_takeover::Phase::Off &&
					core.ReleaseRestoredLiveBinding();
				if (core.injectionPolicy.Read().captureDepth != 0) core.injectionPolicy.EndCapture();
				if (clean)
				{
					core.captureSuspended = false;
					core.capturePerformanceWasActive = false;
					++core.injectionSession;
				}
				core.liveTakeoverActive = false;
				core.actorPropHidden.clear(); core.actorProps.clear();
				core.liveTakeoverFault = !clean;
				if (core.liveTakeoverFault) core.liveFaultOwner = requestedOwner;
				g_liveTakeoverEnabled.store(core.liveTakeoverFault, std::memory_order_release);
				g_liveTakeoverOwner = 0;
				g_liveTakeoverScene = 0;
				core.liveControlNotice = clean ? (resumeLive ? "已恢复角色与 Live 播放。" : "已恢复角色，Live 保持原有暂停状态。") :
					"角色或 Live 恢复未确认；已停止接管，请重新进入场景。";
				if (clean && rosterExit)
					core.liveControlNotice = "角色名单已更新，可以重新接管并分配动作。";
				if (g_hostContext.logInfo) g_hostContext.logInfo(
					"[GakuMotion][LiveExit] finished scene=%d clean=%d resume_requested=%d actor_clock_restored=%d driver_phase=%d source=%s",
					requestedScene, int(clean), int(resumeLive), int(clockClean), int(g_liveDriver.State()),
					rosterExit ? "roster_change" : "manual");
			}
			else
			{
				if (exitRequested && g_hostContext.logWarn) g_hostContext.logWarn(
					"[GakuMotion][LiveExit] blocked scene=%d step=admission current_scene=%d owner_matches=%d active=%d capture_depth=%u",
					requestedScene, core.liveOwnerScene, int(requestedOwner != 0 && requestedOwner == core.liveOwnerToken),
					int(core.liveTakeoverActive), static_cast<unsigned>(core.injectionPolicy.Read().captureDepth));
				core.liveControlNotice = "Live 场景或拍照状态已变化，操作未执行。";
			}
			RefreshProtectedContext(true);
		}
		LiveAspectPreview::Tick(core);
		LiveWindOverride::Tick(core);
		if (core.livePauseRequest)
		{
			const int request = core.livePauseRequest;
			const uintptr_t requestedOwner = core.livePauseRequestOwner;
			const int requestedScene = core.livePauseRequestScene;
			core.livePauseRequest = 0;
			core.livePauseRequestOwner = 0;
			core.livePauseRequestScene = 0;
			RefreshProtectedContext(true);
			bool changed = false;
			if (requestedOwner && requestedOwner == core.liveOwnerToken && requestedScene == core.liveOwnerScene && core.liveViewingConfirmed &&
				core.liveObservation.confirmed)
			{
				const GakuMotion::live_takeover::RuntimeAccess access{
					g_faceRuntime.objectClass, g_faceRuntime.findField, g_faceRuntime.fieldType,
					g_faceRuntime.fieldFlags, g_faceRuntime.typeCode, StageLoader::metadata.classFromType,
					g_faceRuntime.readField, g_faceRuntime.invoke, g_safeBones.unbox};
				changed = GakuMotion::live_takeover::SetPaused(g_liveApi, access,
					reinterpret_cast<void*>(requestedOwner), request == 1);
			}
			core.liveControlNotice = changed ? (request == 1 ? "Live 已暂停。" : "Live 已恢复播放。") :
				"未能确认 Live 状态，操作未完成；请检查场景或日志。";
			RefreshProtectedContext(true);
		}
		phase = "actor-clock";
		{
            const LivePhaseTimer timer{g_livePerf.clock};
			const double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
			const int request=core.liveActorClockRequest;
			const bool requestMatches=core.liveActorClockRequestOwner==core.liveOwnerToken&&core.liveActorClockRequestScene==core.liveOwnerScene;
			core.liveActorClockRequest=0;
			if(!LiveActorClockMvp::SameOwner()&&!LiveActorClockMvp::active){core.liveActorClockFault=false;core.liveActorClockAvailable=false;}
			const bool mmdWanted=GakuMotion::live_physics_clock::ShouldRun(core.liveTakeoverActive, core.liveTakeoverFault,
				core.config.secondaryPhysicsBackend, core.player.state==GakuMotion::PlaybackState::Playing,
				core.player.state==GakuMotion::PlaybackState::Paused, g_burstBridge.HasCaptureInput(),
				OwnsPrimaryMmdClock(core.player.controller.targetActor),
				core.player.state==GakuMotion::PlaybackState::Preview && core.player.clip.total_frames>0);
			const bool mmdMatches=reinterpret_cast<void*>(LiveActorClockMvp::actor)==core.player.controller.targetActor;
			const bool loopContext=LiveActorClockMvp::SameOwner()&&core.liveObservation.confirmed&&core.liveObservation.paused&&
				std::abs(core.liveObservation.time-core.liveActorClockOrigin)<=0.1f&&core.injectionPolicy.Read().captureDepth==0&&GakuMotion::capture::LiveAutoPhotoIdle();
			const bool independentContextOk = !g_primaryUsesIndependentGraph ||
				(mmdMatches && !core.liveActorClockFault && CameraBridge::IsAlive(core.player.controller.targetActor));
			const bool clockStopping = LiveActorClockMvp::active && LiveActorClockMvp::mmdSession && !mmdWanted;
            const bool loopOk = independentContextOk && (!LiveActorClockMvp::active || !loopContext ||
                clockStopping || TickPrimaryActorClock(now));
			if(LiveActorClockMvp::active && ((request==2&&requestMatches) || (!LiveActorClockMvp::mmdSession&&now-LiveActorClockMvp::started>=3.0) ||
				(LiveActorClockMvp::mmdSession&&(!mmdWanted||!mmdMatches)) || !LiveActorClockMvp::SameOwner() ||
				!core.liveObservation.confirmed || !core.liveObservation.paused || std::abs(core.liveObservation.time-core.liveActorClockOrigin)>0.1f ||
				core.injectionPolicy.Read().captureDepth!=0 || !GakuMotion::capture::LiveAutoPhotoIdle() || !loopOk)) {
				RestoreActorClockMvp(loopOk?"stop_or_timeout_or_context":"actor_loop_failed");
			if(!loopOk){core.liveActorClockFault=true;core.liveActorClockNotice="角色图状态或片段恢复未确认，独立时钟已停止；请退出接管并重新进入 Live。";}
			}
			else if(!LiveActorClockMvp::active&&((request==1&&requestMatches&&!core.liveTakeoverActive)||mmdWanted)&&
				!core.liveActorClockFault&&!core.liveTakeoverFault&&core.injectionPolicy.Read().captureDepth==0&&
				GakuMotion::capture::LiveAutoPhotoIdle()) {
				core.liveActorClockOrigin=core.liveObservation.time;
				const bool actorRecent=g_lastLiveActorOwner==core.liveOwnerToken&&g_lastLiveActorScene==core.liveOwnerScene&&
					std::chrono::steady_clock::now()-g_lastLiveActorTime<std::chrono::seconds(2);
				void* clockActor=mmdWanted?core.player.controller.targetActor:reinterpret_cast<void*>(LiveActorClockMvp::actor);
				const bool actorValid=actorRecent&&clockActor&&CameraBridge::IsAlive(clockActor);
				if(actorValid)
					LiveAnimatorProbe::SampleActorGraph(clockActor,mmdWanted?3:1);
				const bool prepared=actorValid&&LiveActorClockMvp::SameOwner()&&LiveActorClockMvp::actor==reinterpret_cast<uintptr_t>(clockActor)&&
					LiveActorClockMvp::offered&&(mmdWanted||LiveActorClockMvp::CaptureLoop(now,core.liveObservation.duration-core.liveObservation.time));
				const bool started=prepared&&StartPrimaryActorClock(clockActor,now,mmdWanted);
				core.liveActorClockActive=LiveActorClockMvp::active;
				if (!started) core.liveActorClockNotice = "角色图归属或启动未确认，独立时钟未启动。";
				else if (!mmdWanted) core.liveActorClockNotice = "角色图使用 Unity 时钟运行中（最多 3 秒），接近结尾会仅循环角色图。";
				else if (g_primaryUsesIndependentGraph) core.liveActorClockNotice = "原主角独立角色图已启动，等待原生 Swing 确认。";
				else core.liveActorClockNotice = LiveActorClockMvp::clipEnd.ClipCount()
					? "原 Live 动画停在片段末尾，原生物理时钟运行中。"
					: "原生物理兼容模式，原 Live 动画未停在末尾。";
				if(started)RecordActorClockPhysics(true,now);
				// Failed preparation must not be retried every tick without a user action.
				if(!started&&LiveActorClockMvp::active)RestoreActorClockMvp("partial_start");
				if(!started&&mmdWanted)core.liveActorClockFault=true;
				if(g_hostContext.logInfo)g_hostContext.logInfo("[GakuMotion][ActorClockMVP] start=%d origin=%.3f",int(started),core.liveActorClockOrigin);
				if(g_hostContext.logInfo)g_hostContext.logInfo("[GakuMotion][ActorClockLoop] mmd=%d prepared=%d nodes=%zu window=%.3f error=%s",int(mmdWanted),int(prepared),LiveActorClockMvp::nodes.size(),LiveActorClockMvp::loopWindow,LiveActorClockMvp::loopError?LiveActorClockMvp::loopError:"none");
				if(started && mmdWanted && !g_primaryUsesIndependentGraph && g_hostContext.logInfo)
					g_hostContext.logInfo("[GakuMotion][LiveActorClipEnd] slot=1 mode=%s parked_clips=%zu outputs=%u",
						LiveActorClockMvp::clipEnd.ClipCount() ? "past_last_frame" : "native_compatibility",
						LiveActorClockMvp::clipEnd.ClipCount(), LiveActorClockMvp::verifiedOutputs);
			}
			if(LiveActorClockMvp::active&&now>=g_clockNextLog)RecordActorClockPhysics(false,now);
			// Each bound follower must own an independently verified animation
			// graph. A shared graph or unconfirmed identity is never started.
            static std::vector<double> followerRetry;
            const auto& followers = core.ensemble.Followers();
            if (g_followerClocks.size() < followers.size()) g_followerClocks.resize(followers.size());
            if (followerRetry.size() < followers.size()) followerRetry.resize(followers.size());
            for (size_t index=0; index<followers.size(); ++index) {
                auto& clock = g_followerClocks[index];
                const auto& follower = followers[index];
                void* actor = follower.player && follower.active ? core.sceneActorRegistry.Resolve(follower.actorToken, core.sceneActorRegistry.Epoch()) : nullptr;
                const bool wanted = LiveActorClockMvp::active && LiveActorClockMvp::mmdSession && loopContext && mmdWanted && actor && follower.player->controller.targetActor == actor && CameraBridge::IsAlive(actor) && g_followerBridge.State(index).outstanding && !core.liveActorClockFault;
                if (clock.active && (!wanted || clock.actor != reinterpret_cast<uintptr_t>(actor) || !clock.TickLoop(now)))
                    if (!RestoreFollowerClock(index)) core.ensembleRestoreUnconfirmed = true;
                if (!wanted || clock.active || now < followerRetry[index]) continue;
                followerRetry[index] = now + 2.0;
                clock.offered = false;
                LiveAnimatorProbe::SampleActorGraph(actor, 3, static_cast<int>(index + 1), &clock);
                const bool samePrimary = clock.graph == LiveActorClockMvp::graph;
                bool sameOther = false;
                for (size_t j=0; j<g_followerClocks.size(); ++j)
                    if (j != index && g_followerClocks[j].active && clock.graph == g_followerClocks[j].graph) sameOther = true;
                const bool prepared = clock.offered && clock.SameOwner() && clock.actor == reinterpret_cast<uintptr_t>(actor) && !samePrimary && !sameOther;
                const bool started = prepared && clock.Start(now, true);
                if (!started && clock.active && !RestoreFollowerClock(index)) core.ensembleRestoreUnconfirmed = true;
                if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][FollowerClock] slot=%zu prepared=%d started=%d same_primary=%d same_other=%d parked_clips=%zu error=%s",
                    index + 2, int(prepared), int(started), int(samePrimary), int(sameOther), clock.clipEnd.ClipCount(),
                    clock.loopError ? clock.loopError : "none");
            }
		}
		if (core.liveLoopEnabled && (core.liveLoopOwner != core.liveOwnerToken || core.liveLoopScene != core.liveOwnerScene || !core.liveViewingConfirmed))
		{
			core.liveLoopEnabled = false; core.liveLoopWaiting = false; core.liveLoopOwner = 0; core.liveLoopScene = 0;
		}
		{
			using namespace GakuMotion::live_pre_end;
			const auto& o=core.liveObservation;
			const bool blocked=core.liveTakeoverActive||core.liveTakeoverFault||core.liveTakeoverRequest||core.liveSeekPending||core.livePauseRequest||
				g_liveDriver.State()!=GakuMotion::live_takeover::Phase::Off||core.injectionPolicy.Read().captureDepth!=0||!GakuMotion::capture::LiveAutoPhotoIdle();
			const double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
			const auto action=g_livePreEndLoop.Step({core.liveOwnerToken,core.liveOwnerScene,core.liveLoopEnabled,
				core.liveViewingConfirmed&&o.confirmed,o.paused,blocked,o.time,o.duration,core.liveLoopLead,now});
			if(action==Action::SeekStart) {
				const bool dispatched=GakuMotion::live_takeover::Seek(g_liveApi,LiveRuntimeAccess(),reinterpret_cast<void*>(core.liveOwnerToken),0.0f);
				core.liveControlNotice=dispatched?"已请求自动跳回，正在确认 Live 进度。":"自动跳回失败，已关闭循环。";
				if(!dispatched){core.liveLoopEnabled=false;g_livePreEndLoop.Reset();}
				if(g_hostContext.logInfo)g_hostContext.logInfo("[GakuMotion][LivePreEndLoop] seek=%d time=%.3f lead=%.3f",int(dispatched),o.time,core.liveLoopLead);
			} else if(action==Action::Confirmed) core.liveControlNotice="已确认 Live 进度回到开头；请检查舞台、音乐和特效。";
			else if(action==Action::Failed){core.liveLoopEnabled=false;g_livePreEndLoop.Reset();core.liveControlNotice="自动跳回未确认或数据无效，已关闭循环。";}
			core.liveLoopWaiting=g_livePreEndLoop.Waiting();core.liveLoopCycles=g_livePreEndLoop.Cycles();
		}
		if (core.liveSeekPending)
		{
			const float target = core.liveSeekTime;
			const auto requestedOwner = core.liveSeekOwner;
			const int requestedScene = core.liveSeekScene;
			core.liveSeekPending = false; core.liveSeekOwner = 0; core.liveSeekScene = 0;
			RefreshProtectedContext(true);
			bool dispatched = false;
			if (requestedOwner && requestedOwner == core.liveOwnerToken && requestedScene == core.liveOwnerScene &&
				core.liveViewingConfirmed && core.liveObservation.confirmed && !core.liveTakeoverActive &&
				!core.liveTakeoverFault && g_liveDriver.State() == GakuMotion::live_takeover::Phase::Off &&
				core.injectionPolicy.Read().captureDepth == 0 && GakuMotion::capture::LiveAutoPhotoIdle())
			{
				const auto access = LiveRuntimeAccess();
				dispatched = GakuMotion::live_takeover::Seek(g_liveApi, access, reinterpret_cast<void*>(requestedOwner), target);
			}
			core.liveControlNotice = dispatched ? "已请求跳转 Live；请观察进度与画面。" :
				"Live 跳转未执行，请检查场景、接管和拍照状态。";
			if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][LiveSeek] dispatched=%d target=%.3f", int(dispatched), target);
			RefreshProtectedContext(true);
		}
		phase = "refresh-actors";
		RefreshSceneActors(core);
	}
}

void MotionTick(void*, float)
{
	const char* phase = "init";
	try
	{
		MotionTickImpl(phase);
	}
	catch (const std::exception& e)
	{
		MotionLogError("[GakuMotion][ABI] MotionTick exception at phase=%s: %s", phase, e.what());
	}
	catch (...)
	{
		MotionLogError("[GakuMotion][ABI] MotionTick unknown exception at phase=%s", phase);
	}
}
