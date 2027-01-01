namespace GakuMotion::webpanel
{
	inline bool Bridge::IsSlowDomainMutatingMethod(const std::string& method)
	{
		// Read-only queries, UI-only polls, and high-frequency transport/clock updates
		// must not trigger a full slow-domain refresh on every RPC.
		if (method == "bridge.hello" || method == "bridge.ping" || method == "motion.hello" ||
			method == "state.get" || method == "telemetry.get" || method == "appearance.get" ||
			method == "performance.get" || method == "fork.get" ||
			method == "dialog.pickFile" || method == "dialog.poll" ||
			method == "drop.setTarget" || method == "drop.poll" || method == "drop.peek" ||
			method == "shell.setTextInputActive" ||
			method == "library.openFolder" || method == "library.probeFiles" ||
			method == "library.startEdit" || method == "library.probeAudio" ||
			method == "library.getCover" || method == "library.readImagePreview" ||
			method == "screenshot.capabilities" || method == "screenshot.capture" || method == "capture.session" ||
			method == "actors.getPortrait" ||
			method == "bone.tree" || method == "bone.get" ||
			method == "gaze.get" ||
			method == "sole.get" || method == "sole.read" ||
			method == "solePitch.get" ||
			method == "studio.get" ||
			method == "experiments.get" ||
			method == "clock.setRunMode" || method == "clock.configure" ||
			method == "player.seek" || method == "player.seekFrame" || method == "player.stepFrame" ||
			method == "player.scrubBegin" || method == "player.scrubUpdate" || method == "player.scrubEnd" ||
			method == "player.setSpeed" || method == "player.setVolume" || method == "player.saveVolume")
		{
			return false;
		}
		return true;
	}

	inline CmdResult Bridge::Dispatch(const std::string& method, const jsonlite::Value& params)
	{
		if (method == "bridge.hello")
			return CmdResult::Ok("{\"protocol\":1,\"sessionId\":" + JNum(static_cast<double>(sessionId_)) + "}");
		if (method == "bridge.ping")
			return CmdResult::Ok("{\"pong\":true}");
		if (method == "motion.hello")
			return CmdResult::Ok(BuildHello());
		if (method == "state.get")
		{
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			EnsureFormationSyncedLocked();
			return CmdResult::Ok(BuildSnapshotLocked());
		}

		// Transport ---------------------------------------------------------
		if (method == "player.play") return TransportSimple(GuiAction::Play, true);
		if (method == "player.pause") return TransportSimple(GuiAction::Pause, false);
		if (method == "player.resume") return TransportSimple(GuiAction::Resume, true);
		if (method == "player.stop") return TransportSimple(GuiAction::Stop, false);
		if (method == "player.reload")
		{
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			if (core_.loadedMotionKey.empty()) return CmdResult::Err("not_ready", "No motion is loaded");
			core_.QueueReloadMotion();
			ForcePlayerEvent();
			return CmdResult::Ok();
		}
		if (method == "player.cycle")
		{
			int64_t delta = 0;
			if (!IntParam(params, "delta", delta) || delta == 0 || delta < -100 || delta > 100)
				return CmdResult::Err("invalid_params", "delta must be a non-zero integer in [-100, 100]");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			if (core_.motions.empty()) return CmdResult::Err("not_ready", "Motion library is empty");
			core_.QueueCycleMotion(static_cast<int>(delta));
			ForcePlayerEvent();
			return CmdResult::Ok();
		}
		if (method == "player.seek") return SeekCommand(params, GuiAction::Seek);
		if (method == "player.scrubBegin") return SeekCommand(params, GuiAction::ScrubBegin);
		if (method == "player.scrubUpdate") return SeekCommand(params, GuiAction::ScrubUpdate);
		if (method == "player.scrubEnd") return SeekCommand(params, GuiAction::ScrubEnd);
		if (method == "player.seekFrame")
		{
			int64_t frame = 0;
			if (!IntParam(params, "frame", frame) || frame < 0)
				return CmdResult::Err("invalid_params", "frame must be a 0-based integer");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			if (!core_.player.clip.total_frames) return CmdResult::Err("not_ready", "No motion is loaded");
			if (frame >= static_cast<int64_t>(core_.player.clip.total_frames))
				return CmdResult::Err("invalid_params", "frame exceeds totalFrames - 1");
			core_.QueueSeekFrame(frame);
			ForcePlayerEvent();
			return CmdResult::Ok();
		}
		if (method == "player.stepFrame")
		{
			int64_t delta = 0;
			if (!IntParam(params, "delta", delta) || (delta != -1 && delta != 1))
				return CmdResult::Err("invalid_params", "delta must be -1 or 1");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			if (!core_.player.clip.total_frames) return CmdResult::Err("not_ready", "No motion is loaded");
			if (core_.captureReserved || core_.player.recordingLeaseId || core_.player.scrubbing)
				return CmdResult::Err("busy", "拍摄或拖动进度期间无法逐帧移动");
			core_.QueueStepFrame(static_cast<int>(delta));
			ForcePlayerEvent();
			return CmdResult::Ok();
		}
		if (method == "player.setSpeed")
		{
			double speed = 0;
			if (!NumberParam(params, "speed", speed) || speed < 0.1 || speed > 3.0)
				return CmdResult::Err("invalid_params", "speed must be within 0.1..3.0");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			core_.QueueGui({GuiAction::Speed, static_cast<float>(speed)});
			ForcePlayerEvent();
			return CmdResult::Ok();
		}
		if (method == "player.setVolume")
		{
			double volume = 0;
			if (!NumberParam(params, "volume", volume) || volume < 0.0 || volume > 1.0)
				return CmdResult::Err("invalid_params", "volume must be within 0..1");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			core_.QueueGui({GuiAction::MusicVolume, static_cast<float>(volume)});
			ForcePlayerEvent();
			return CmdResult::Ok();
		}
		if (method == "player.saveVolume")
		{
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			core_.QueueGui({GuiAction::SaveMusicVolume});
			return CmdResult::Ok();
		}
		if (method == "playlist.setMode")
		{
			int64_t mode = 1;
			if (!IntParam(params, "mode", mode) || mode < 0 || mode > 3) mode = 1; // protocol §6: invalid -> 1
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			core_.QueueGui({GuiAction::Mode, static_cast<float>(mode)});
			return CmdResult::Ok();
		}

		// Library -----------------------------------------------------------
		if (method == "library.refresh")
		{
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (core_.libraryScan.valid()) return CmdResult::Ok("{\"started\":false}");
			if (hooks_.invalidateTrackCover) hooks_.invalidateTrackCover("");
			core_.QueueGui({GuiAction::Refresh});
			return CmdResult::Ok("{\"started\":true}");
		}
		if (method == "library.select")
		{
			std::string key;
			bool autoplay = false;
			int64_t revision = -1;
			if (!StringParam(params, "key", key) || key.empty() ||
				!IntParam(params, "revision", revision))
				return CmdResult::Err("invalid_params", "key and revision are required");
			if (!BoolParam(params, "autoplay", autoplay))
				return CmdResult::Err("invalid_params", "autoplay must be a boolean");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (static_cast<uint64_t>(revision) != core_.libraryRevision)
				return CmdResult::Err("stale_revision", "Motion library changed; refresh before selecting");
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			if (core_.libraryRebakeActive) return CmdResult::Err("busy", "动作库正在重烘焙。");
			const int index = FindPlaylistIndex(core_.motions, key);
			if (index < 0) return CmdResult::Err("invalid_params", "Motion key not found: " + key);
			core_.QueueSelectMotion(index, autoplay);
			ForcePlayerEvent();
			return CmdResult::Ok("{\"key\":" + JString(key) + "}");
		}
		if (method == "library.delete")
		{
			std::string key;
			int64_t revision = -1;
			if (!StringParam(params, "key", key) || key.empty() || !IntParam(params, "revision", revision))
				return CmdResult::Err("invalid_params", "key and revision are required");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (static_cast<uint64_t>(revision) != core_.libraryRevision)
				return CmdResult::Err("stale_revision", "Motion library changed; reopen the delete confirmation");
			if (core_.importBusy || core_.cameraImportBusy || core_.libraryScan.valid())
				return CmdResult::Err("busy", "Import or refresh is in progress");
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			if (FindPlaylistIndex(core_.motions, key) < 0)
				return CmdResult::Err("invalid_params", "Motion key not found: " + key);
			GuiCommand command{GuiAction::DeleteFiles, 0, true, key};
			command.libraryRevision = core_.libraryRevision;
			if (hooks_.invalidateTrackCover) hooks_.invalidateTrackCover(key);
			core_.QueueGui(std::move(command));
			return CmdResult::Ok();
		}
		if (method == "library.openFolder")
		{
			if (!hooks_.openLibraryFolder)
				return CmdResult::Err("not_implemented", "Host folder opener is unavailable");
			std::string notice;
			if (!hooks_.openLibraryFolder(notice))
				return CmdResult::Err("failed", notice.empty() ? "Cannot open the motions folder" : notice);
			return CmdResult::Ok();
		}
		if (method == "library.import") return LibraryImport(params);
		if (method == "library.rebakeAll")
		{
			if (!params.IsObject() || params.Size() != 0)
				return CmdResult::Err("invalid_params", "library.rebakeAll takes no parameters");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (core_.player.state == PlaybackState::Playing || core_.player.state == PlaybackState::Paused ||
				core_.captureSuspended)
				return CmdResult::Err("protected", "请停止播放后再重烘焙动作库。");
			if (core_.motions.empty())
				return CmdResult::Err("not_ready", "动作库为空。");
			if (!core_.QueueLibraryRebake())
				return CmdResult::Err("busy", "已有动作库任务，请等待完成。");
			return CmdResult::Ok("{\"started\":true}");
		}
		if (method == "library.probeFiles") return LibraryProbeFiles(params);
		if (method == "library.startEdit") return LibraryStartEdit(params);
		if (method == "library.probeAudio") return LibraryProbeAudio(params);
		if (method == "library.getCover") return LibraryGetCover(params);
		if (method == "library.setCover") return LibrarySetCover(params);
		if (method == "library.readImagePreview") return LibraryReadImagePreview(params);
		if (method == "screenshot.capabilities") return ScreenshotCapabilitiesMethod();
		if (method == "screenshot.capture") return ScreenshotCaptureMethod();
		if (method == "capture.session")
			return hooks_.captureSession ? hooks_.captureSession(params)
				: CmdResult::Err("not_implemented", "当前版本没有拍摄接口");

		// Clock & Audio Effects ---------------------------------------------
		if (method == "clock.setRunMode") return ClockSetRunMode(params);
		if (method == "clock.configure") return ClockConfigure(params);
		if (method == "audioEffect.set") return AudioEffectSet(params);

		// Actors ------------------------------------------------------------
		if (method == "actors.selectTarget")
		{
			int64_t token = 0, epoch = -1;
			if (!IntParam(params, "token", token) || token <= 0 || !IntParam(params, "epoch", epoch) || epoch < 0)
				return CmdResult::Err("invalid_params", "token and epoch are required");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (static_cast<uint64_t>(epoch) != core_.sceneActorRegistry.Epoch())
				return CmdResult::Err("stale_token", "Actor roster changed; refresh before selecting");
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			if (!core_.sceneActorRegistry.Resolve(static_cast<uint64_t>(token), static_cast<uint64_t>(epoch)))
				return CmdResult::Err("stale_token", "Actor token is no longer present");
			GuiCommand command{GuiAction::SelectTarget};
			command.actorToken = static_cast<uint64_t>(token);
			command.actorEpoch = static_cast<uint64_t>(epoch);
			core_.QueueGui(std::move(command));
			return CmdResult::Ok();
		}
		if (method == "actors.getPortrait") return ActorsGetPortrait(params);

		// Formation ---------------------------------------------------------
		if (method == "formation.hideUnbound")
		{
			bool value = false;
			if (!BoolParam(params, "value", value)) return CmdResult::Err("invalid_params", "expected boolean value");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			core_.hideUnboundPhotographyActors = value;
			forceDomainRefresh_.store(true, std::memory_order_release);
			return CmdResult::Ok();
		}
		if (method == "formation.selectSlot") return FormationSelectSlot(params);
		if (method == "formation.swapSlots") return FormationSwapSlots(params);
		if (method == "formation.setSlotOffset") return FormationSetSlotOffset(params);
		if (method == "formation.resetSlotOffset") return FormationResetSlotOffset(params);
		if (method == "formation.saveSlotOffset") return FormationSaveSlotOffset(params);
		if (method == "formation.setSlotSource") return FormationSetSlotSource(params);

		// Facial / position ---------------------------------------------------
		if (method == "facial.setWeights")
		{
			double overall = 1, brow = 1, eye = 1, mouth = 1;
			if (!NumberParam(params, "overall", overall) || !NumberParam(params, "brow", brow) ||
				!NumberParam(params, "eye", eye) || !NumberParam(params, "mouth", mouth))
				return CmdResult::Err("invalid_params", "overall/brow/eye/mouth numbers are required");
			for (const double value : {overall, brow, eye, mouth})
				if (value < 0.0 || value > 2.0)
					return CmdResult::Err("invalid_params", "Facial weights must be within 0..2");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			EnsureFormationSyncedLocked();
			const FacialWeights fw{
				static_cast<float>(overall), static_cast<float>(brow),
				static_cast<float>(eye), static_cast<float>(mouth)};
			if (!core_.SetSlotFacialWeights(core_.formation.selectedSlotIndex, fw))
			{
				core_.player.controller.facialWeights = fw;
			}
			forceDomainRefresh_.store(true, std::memory_order_release);
			return CmdResult::Ok();
		}
		if (method == "facial.save")
		{
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			core_.QueueGui({GuiAction::SaveFacialWeights});
			return CmdResult::Ok();
		}
		if (method == "position.set")
		{
			double x = 0, y = 0, z = 0;
			if (!NumberParam(params, "x", x) || !NumberParam(params, "y", y) || !NumberParam(params, "z", z))
				return CmdResult::Err("invalid_params", "x/y/z numbers are required");
			for (const double value : {x, y, z})
				if (value < -ActorOffsetLimitMeters || value > ActorOffsetLimitMeters)
					return CmdResult::Err("invalid_params", "Position offset must be within -256..256 meters");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			core_.QueueInitialPosition({static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)});
			return CmdResult::Ok();
		}
		if (method == "position.save")
		{
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			core_.QueueGui({GuiAction::SaveInitialPosition});
			return CmdResult::Ok();
		}

		// Camera / stage ------------------------------------------------------
		if (method == "camera.set")
		{
			const jsonlite::Value* settings = Param(params, "settings");
			if (!settings || !settings->IsObject())
				return CmdResult::Err("invalid_params", "settings object is required");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			CameraSettings parsed = core_.camera.settings;
			std::string error;
			if (!ParseCameraSettings(*settings, parsed, error))
				return CmdResult::Err("invalid_params", error);
			if (!parsed.IsValid())
				return CmdResult::Err("invalid_params", "Camera settings failed validation");
			core_.QueueCameraSettings(parsed);
			forceDomainRefresh_.store(true, std::memory_order_release);
			return CmdResult::Ok();
		}
		if (method == "camera.save")
		{
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			core_.QueueGui({GuiAction::SaveCameraSettings});
			return CmdResult::Ok();
		}
		if (method == "stage.set") return StageSet(params);
		if (method == "stage.scan")
		{
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			core_.QueueScanStageCandidates();
			return CmdResult::Ok("{\"nodes\":" + StageNodesJsonLocked() + "}");
		}
		if (method == "stage.toggleNode") return StageToggleNode(params);
		if (method == "stage.setLoadReplacement") return StageSetLoadReplacement(params);
		if (method == "performance.get" || method == "performance.control")
		{
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			auto& p = core_.performancePanel;
			const auto now = std::chrono::steady_clock::now();
			if (method == "performance.get")
			{
				p.poll = now + std::chrono::seconds(2);
				p.snapshotRequested = true;
				auto rows = [](const auto& list) {
					std::string json = "[";
					for (const auto& row : list)
					{
						if (json.size() > 1) json += ",";
						json += "{\"key\":" + JString(row.key) + ",\"label\":" + JString(row.label) +
							",\"group\":" + JString(row.group) + ",\"hidden\":" + JBool(row.hidden) +
							",\"writable\":" + JBool(row.writable) + "}";
					}
					return json + "]";
				};
				std::string tracks="[";
				for (const auto& [token,choice] : core_.trackChoices) {
					if (tracks.size()>1) tracks+=",";
					tracks+="{\"token\":"+JString(std::to_string(token))+",\"motion\":"+JString(choice.motion)+
						",\"delay\":"+JNum(choice.delay)+",\"detached\":"+JBool(choice.detached)+"}";
				}
				tracks+="]";
				const auto& e=core_.effects;
				const auto& st=core_.actorLightingStyle;
				const auto& l=core_.actorLightingStrengths;
				const auto rgb=[](const auto& color) {
					auto byte=[](float v){return int(std::clamp(v,0.f,1.f)*255.f+0.5f);};
					return (byte(color.x)<<16)|(byte(color.y)<<8)|byte(color.z);
				};
				std::string options="{";
				auto add=[&](const char* key, std::string v){
					if (options.size()>1) options+=",";
					options+=JString(key)+":"+v;
				};
				#define MOTION_OPTION(k,v) add(#k,JBool(v))
				#define MOTION_NUMBER(k,v) add(#k,JNum(double(v)))
				MOTION_OPTION(initialize,e.initialize); MOTION_OPTION(resetSkin,e.resetSkin);
                MOTION_OPTION(lockAxis,e.lockAxis); MOTION_OPTION(clockTrial,e.clockTrial);
                MOTION_NUMBER(aux,core_.player.controller.auxDriveMode);
                MOTION_NUMBER(armSlot,e.armSlot); MOTION_NUMBER(slotCount,core_.formation.slots.size());
                const auto& arms=core_.config.forearmSlots;
                MOTION_NUMBER(share,e.armSlot<int(arms.size())?arms[e.armSlot].share:0);
                MOTION_NUMBER(axis,e.armSlot<int(arms.size())?arms[e.armSlot].degrees:0);
                add("history",JString(e.history)); add("wrist",JString(e.wrist));
                MOTION_OPTION(dof,p.live?e.liveDof:e.photoDof); MOTION_OPTION(dofReady,e.dofReady);
				MOTION_OPTION(paraffin,e.paraffin); MOTION_OPTION(paraffinReady,e.paraffinReady);
				MOTION_OPTION(wind,e.suppressWind); MOTION_OPTION(forceSupported,e.forceSupported);
				MOTION_OPTION(windHeld,e.windHeld); MOTION_OPTION(graph,core_.config.independentActorGraph);
				MOTION_OPTION(arms,core_.config.sleeveMuscleDiagnostics);
				MOTION_OPTION(alignment,core_.config.photographySwingRenderAlignment);
				MOTION_OPTION(autoProps,e.autoProps); MOTION_OPTION(bgm,e.muteBgm);
				MOTION_OPTION(voice,e.muteVoice); MOTION_OPTION(se,core_.guiMuteNativeSoundEffects.load());
				MOTION_OPTION(lighting,core_.fixedActorLighting); MOTION_OPTION(sampled,core_.actorLightingSampled);
				MOTION_NUMBER(key,l.key); MOTION_NUMBER(fill,l.fill); MOTION_NUMBER(rim,l.rim);
				MOTION_NUMBER(keyX,st.keyAngle.x); MOTION_NUMBER(keyY,st.keyAngle.y);
				MOTION_NUMBER(rimX,st.rimAngle.x); MOTION_NUMBER(rimY,st.rimAngle.y);
				MOTION_NUMBER(weight,st.weight); MOTION_NUMBER(keyColor,rgb(st.colors[0]));
				MOTION_NUMBER(fillColor,rgb(st.colors[1])); MOTION_NUMBER(rimColor,rgb(st.colors[2]));
				MOTION_NUMBER(swing,e.swing); MOTION_NUMBER(matches,e.matches); MOTION_NUMBER(failures,e.failures);
				MOTION_NUMBER(graphs,e.graphs); MOTION_NUMBER(faults,e.faults);
				MOTION_NUMBER(sources,e.sources); MOTION_NUMBER(audioTime,e.audioTime);
				MOTION_NUMBER(audioDuration,e.audioDuration); MOTION_NUMBER(backend,core_.config.secondaryPhysicsBackend);
				#undef MOTION_OPTION
				#undef MOTION_NUMBER
				add("audioStatus",JString(e.audioStatus)); add("report",JString(e.report));
				add("lightingNotice",JString(core_.fixedActorLightingNotice));
				return CmdResult::Ok("{\"effects\":"+options+"},\"tracks\":"+tracks+",\"revision\":" + JNum(double(p.revision)) +
					",\"live\":" + JBool(p.live) + ",\"viewing\":" + JBool(p.viewing) +
					",\"active\":" + JBool(p.active) + ",\"enabled\":" + JBool(p.enabled) +
					",\"paused\":" + JBool(p.paused) + ",\"repeat\":" + JBool(p.repeat) +
					",\"outputFrames\":" + JNum(p.output.frames) + ",\"outputFps\":" + JNum(p.output.fps) +
					",\"wide\":" + JBool(p.wide) + ",\"time\":" + JNum(p.time) +
					",\"duration\":" + JNum(p.duration) + ",\"lead\":" + JNum(p.lead) +
					",\"busy\":" + JBool(!p.pending.empty() && p.Fresh()) +
					",\"writable\":" + JBool(p.writable && !VisualHandoff::Requested()) +
					",\"actors\":" + rows(p.actors) + ",\"props\":" + rows(p.props) +
					",\"notice\":" + JString(p.notice) + "}");
			}
			std::string action, key;
			int64_t revision{};
			double value{};
			if (!StringParam(params,"action",action) || !IntParam(params,"revision",revision) ||
				!StringParam(params,"key",key) || !NumberParam(params,"value",value) || !std::isfinite(value))
				return CmdResult::Err("invalid_params","invalid performance command");
			if (!p.Polling() || revision != int64_t(p.revision) || p.epoch != core_.sceneActorRegistry.Epoch())
				return CmdResult::Err("stale","场景或名单已变化");
			const bool effect=action=="effect";
			// The panel can deliver many pointer moves between Unity ticks. Only
			// replace an unconsumed absolute value for the exact same control.
			const bool continuous = action=="lead" || (effect && (key=="share" || key=="axis" ||
				key=="audioSeek" || key=="weight" || key=="key" || key=="fill" || key=="rim" ||
				key=="keyX" || key=="keyY" || key=="rimX" || key=="rimY" ||
				key=="keyColor" || key=="fillColor" || key=="rimColor"));
			if (p.dispatch || (!p.pending.empty() && p.Fresh() &&
				(!continuous || action!=p.pending || key!=p.key)))
				return CmdResult::Err("busy","上一条操作尚未完成");
			if (effect && (key=="clockTrial" || !core_.ValidEffect(key,value)))
				return CmdResult::Err("invalid_params","演出设置无效或来源已变化");
			const bool binding=action=="bind" || action=="detach";
			std::string motion;
			if (binding && (!StringParam(params,"motion",motion) || std::abs(value)>60 ||
				p.song!=core_.loadedMotionKey || p.formationRevision!=core_.formation.revision || !core_.formation.active ||
				(!motion.empty() && std::none_of(core_.motions.begin(),core_.motions.end(),
					[&](const auto& m){return m.name==motion;}))))
				return CmdResult::Err("invalid_params","编队或曲目已变化");
			const bool actor = binding || action=="actor" || action=="attached" || action=="restoreActors";
			const bool prop = action=="scan" || action=="prop" || action=="group" || action=="allProps";
			const bool transport = action=="clockTrial" || action=="step" || action=="pause" || action=="seek" || action=="repeat" || action=="wide" || action=="lead";
			if (!effect && !actor && !prop && !transport && action!="takeover")
				return CmdResult::Err("invalid_params","unknown performance command");
			if (!effect && !binding && (action=="step" ? (std::abs(value)!=30 && std::abs(value)!=60) : action=="seek" ? value<0 || value>p.duration : action=="lead" ? value<0.5 || value>3 : value!=0 && value!=1))
				return CmdResult::Err("invalid_params","value out of range");
			if (effect || actor || prop)
			{
				if (!p.writable || VisualHandoff::Requested() || (prop && !p.active))
					return CmdResult::Err("not_ready","当前无法控制显隐");
				if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
				const auto& list = actor ? p.actors : p.props;
				if (!effect && action!="scan" && action!="restoreActors" && action!="allProps" &&
					std::none_of(list.begin(),list.end(),[&](const auto& r){
						return r.writable && (action=="group" ? r.group : r.key)==key;
					})) return CmdResult::Err("stale","项目已失效");
			}
			else if (!p.live || (transport && (p.active
                ? (!p.paused || !p.writable || VisualHandoff::Requested() || (action!="seek" && action!="step"))
                : !p.viewing)) ||
				(action=="takeover" && (!p.active && !p.viewing)))
				return CmdResult::Err("not_ready","当前无法操作原生 Live");
			p.motion=motion; p.pending=action; p.key=key; p.value=value; p.notice.clear();
			p.deadline=now + std::chrono::seconds(1);
			return CmdResult::Ok();
		}
		if (method == "fork.get")
		{
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			const bool busy = core_.stageManager.BackgroundBusyForHandoff();
			return CmdResult::Ok("{\"externalStageEnabled\":" + JBool(busy) +
				",\"externalStageStatus\":" + JNum(busy ? 1 : 0) + "}");
		}

		// Settings / shell / appearance ---------------------------------------
		if (method=="settings.folders") {
            std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
            std::string op,path,error;
            if (!StringParam(params,"op",op)) return CmdResult::Err("invalid_params","missing op");
            if (op!="list") {
                if (const auto guard=MutationGuardLocked(); !guard.ok) return guard;
                if ((op!="add" && op!="remove") || !StringParam(params,"path",path))
                    return CmdResult::Err("invalid_params","invalid folder operation");
                if (!core_.ChangeMotionFolder(path,op=="add",error)) return CmdResult::Err("failed",error);
            }
            std::string result="[";
            for (const auto& dir:core_.config.motionFolders) {
                if (result.size()>1) result+=",";
                result+=JString(dir);
            }
            return CmdResult::Ok("{\"folders\":"+result+"]}");
        }
        if (method == "settings.setPhysics")
		{
			int64_t backend = -1;
			if (!IntParam(params, "backend", backend) || backend < 0 || backend > 2)
				return CmdResult::Err("invalid_params", "backend must be 0, 1 or 2");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			core_.QueuePhysicsBackend(static_cast<int>(backend));
			return CmdResult::Ok();
		}
		if (method == "shell.setTextInputActive")
		{
			bool active = false;
			if (!BoolParam(params, "active", active))
				return CmdResult::Err("invalid_params", "active must be a boolean");
			core_.guiTextInputActive.store(active, std::memory_order_relaxed);
			return CmdResult::Ok();
		}
		if (method == "appearance.get")
			return CmdResult::Ok(BuildAppearanceJson());

		if (method == "dialog.pickFile") return DialogPickFile(params);
		if (method == "dialog.poll") return DialogPoll(params);
		if (method == "drop.setTarget") return DropSetTarget(params);
		if (method == "drop.poll") return DropPoll();
		if (method == "drop.peek") return DropPeekMethod();

		if (method == "bone.tree") return BoneTree();
		if (method == "bone.get") return BoneGet(params);
		if (method == "bone.set") return BoneSet(params);
		if (method == "bone.reset") return BoneReset(params);
		if (method == "bone.resetAll") return BoneResetAll();
		if (method == "bone.setMaster") return BoneSetMaster(params);
		if (method == "bone.toggle") return BoneToggle();
		if (method == "bone.reload") return BoneReload();
		if (method == "bone.saveToMotion") return BoneSaveToMotion();
		if (method == "bone.saveToGlobal") return BoneSaveToGlobal();

		if (method == "gaze.get") { std::lock_guard<std::recursive_mutex> lock(core_.stateMutex); return CmdResult::Ok(GazeJsonLocked()); }
		if (method == "gaze.set") return GazeSet(params);
		if (method == "gaze.setMode") return GazeSetMode(params);
		if (method == "gaze.setDesktop") return GazeSetDesktop(params);
		if (method == "gaze.setWeights") return GazeSetWeights(params);
		if (method == "gaze.cycle") return GazeCycle();

		if (method == "sole.get" || method == "sole.read") { std::lock_guard<std::recursive_mutex> lock(core_.stateMutex); return CmdResult::Ok(SoleJsonLocked()); }
		if (method == "sole.set" || method == "sole.apply") return SoleSet(params);
		if (method == "sole.save") { std::lock_guard<std::recursive_mutex> lock(core_.stateMutex); core_.QueueGui({GuiAction::SaveSoleSettings}); return CmdResult::Ok(); }
		if (method == "sole.load") { std::lock_guard<std::recursive_mutex> lock(core_.stateMutex); core_.QueueGui({GuiAction::LoadSoleSettings}); return CmdResult::Ok(); }

		if (method == "solePitch.get") { std::lock_guard<std::recursive_mutex> lock(core_.stateMutex); return CmdResult::Ok(SolePitchJsonLocked()); }
		if (method == "solePitch.set") return SolePitchSet(params);

		if (method == "studio.get") { std::lock_guard<std::recursive_mutex> lock(core_.stateMutex); return CmdResult::Ok(StudioJsonLocked()); }
		if (method == "studio.set") return StudioSet(params);
		if (method == "studio.setLighting") return StudioSetLighting(params);
		if (method == "studio.setVideo") return StudioSetVideo(params);
		if (method == "studio.reset") { std::lock_guard<std::recursive_mutex> lock(core_.stateMutex); core_.QueueStudioReset(); return CmdResult::Ok(); }

		if (method == "experiments.get") { std::lock_guard<std::recursive_mutex> lock(core_.stateMutex); return CmdResult::Ok(ExperimentsJsonLocked()); }
		if (method == "experiments.set") return ExperimentsSet(params);
		if (method == "experiments.setMiku") return ExperimentsSetMiku(params);
		if (method == "experiments.setWaistSupport") return ExperimentsSetWaistSupport(params);
		if (method == "experiments.setBeforeQuartz") return ExperimentsSetBeforeQuartz(params);

		if (method == "telemetry.get") { std::lock_guard<std::recursive_mutex> lock(core_.stateMutex); return CmdResult::Ok(TelemetryJsonLocked()); }

		return CmdResult::Err("unknown_method", "Unknown method: " + method);
	}
} // namespace GakuMotion::webpanel
