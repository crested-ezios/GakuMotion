		std::string NativeLightingJsonLocked(const GuiContext& ctx)
		{
			const auto& lights = ctx.stageSettings.liveLighting;
			std::string palettes = "[";
			for (const auto& palette : stage_light::palettes)
			{
				if (palettes.size() > 1) palettes += ",";
				palettes += JString(palette.name);
			}
			palettes += "," + JString("自定义") + "]";
			std::string songs = "[";
			for (const auto& song : native_live::catalog.Snapshot())
			{
				if (songs.size() > 1) songs += ",";
				const auto version = song.variant.empty() ? std::to_string(song.grade) : song.variant;
				songs += "{\"key\":" + JString(song.key) +
					",\"title\":" + JString(song.title + " / " + version) + ",\"stage\":" + JString(song.stage) + "}";
			}
			songs += "]";
			std::string colors = "[";
			for (const auto& color : lights.custom)
			{
				if (colors.size() > 1) colors += ",";
				colors += JColor3(color);
			}
			colors += "]";
			return "{\"settings\":{\"mode\":" + JNum(static_cast<int>(lights.mode)) +
				",\"palette\":" + JNum(lights.palette) + ",\"strength\":" + JNum(lights.strength) +
				",\"bpm\":" + JNum(lights.bpm) + ",\"speed\":" + JNum(lights.speed) +
				",\"song_key\":" + JString(lights.songKey) + ",\"native_offset\":" + JNum(lights.nativeOffset) +
				",\"environment\":" + JBool(lights.environment) + ",\"monitor\":" + JBool(lights.monitor) +
				",\"audience\":" + JBool(lights.audience) + ",\"custom_count\":" + JNum(lights.customCount) +
				",\"custom_colors\":" + colors + "},\"palettes\":" + palettes + ",\"songs\":" + songs +
				",\"notice\":" + JString(ctx.stageLightingNotice) +
				",\"catalogNotice\":" + JString(ctx.nativeLiveCatalogNotice) +
				",\"tempo\":{\"analyzing\":" + JBool(ctx.tempoAnalyzing) +
				",\"bpm\":" + JNum(ctx.libraryTempo.Ready() ? ctx.libraryTempo.bpm : 0) +
				",\"source\":" + JString(ctx.libraryTempo.source) + ",\"notice\":" + JString(ctx.libraryTempo.error) + "}}";
		}

		// Translate Web controls to the fork's existing GUI command paths.
		std::string ForkStateLocked()
		{
			const auto ctx = core_.BuildGuiContext();
			std::string followers = "[";
			for (size_t i = 0; i < ctx.ensembleFollowers.size(); ++i)
			{
				const auto& follower = ctx.ensembleFollowers[i];
				if (i) followers += ",";
				followers += "{\"slot\":" + JNum(i) + ",\"actorToken\":" + JNum(follower.actorToken) +
					",\"generation\":" + JNum(follower.bindingGeneration) + ",\"motionKey\":" + JString(follower.motionKey) +
					",\"offsetSeconds\":" + JNum(follower.offsetSeconds) + ",\"position\":" + JVec(follower.position) +
					",\"yaw\":" + JNum(follower.yawDegrees) + ",\"physics\":" + JString(follower.physicsStatus) + "}";
			}
			followers += "]";
			std::string arms = "[";
			for (const auto& arm : ctx.sceneArmCalibrations)
			{
				if (arms.size() > 1) arms += ",";
				arms += "{\"token\":" + JNum(arm.token) + ",\"share\":" + JNum(arm.share) +
					",\"degrees\":" + JNum(arm.degrees) + ",\"locked\":" + JBool(arm.locked) +
					",\"bound\":" + JBool(arm.bound) + ",\"primary\":" + JBool(arm.primary) + "}";
			}
			arms += "]";
			std::string props = "[";
			for (const auto& prop : ctx.actorProps)
			{
				if (props.size() > 1) props += ",";
				props += "{\"key\":" + JString(ActorPropKey(prop)) + ",\"actorToken\":" + JNum(prop.actorToken) +
					",\"actor\":" + JString(prop.actorLabel) +
					",\"name\":" + JString(live_actor_props::DisplayName(prop.propName)) +
					",\"modelId\":" + JNum(prop.modelId) + ",\"modelName\":" + JString(prop.modelName) +
					",\"hidden\":" + JBool(prop.hidden) + ",\"editable\":" + JBool(prop.controllable) +
					",\"active\":" + JBool(prop.active) + ",\"timeline\":" + JBool(prop.timeline) +
					",\"moving\":" + JBool(core_.IsMovingStageProp(prop)) + "}";
			}
			props += "]";
			const auto strings = [](const auto& values) {
				std::string json = "[";
				for (const auto& value : values) { if (json.size() > 1) json += ","; json += JString(value); }
				return json + "]";
			};
            std::string stageCues = "[";
            for (const auto& cue : core_.stagePropCues)
            {
                if (stageCues.size() > 1) stageCues += ",";
                stageCues += "{\"prop\":" + JNum(cue.prop) + ",\"place\":" + JNum(cue.place) +
                    ",\"left\":" + JBool(cue.left) + ",\"first\":" + JNum(cue.first) +
                    ",\"last\":" + JNum(cue.last) + ",\"position\":" + JVec(cue.position) +
                    ",\"rotation\":" + JVec(cue.rotation) + ",\"anchor\":" + JNum(static_cast<int>(cue.anchor)) +
                    ",\"movement\":" + JNum(static_cast<int>(cue.movement)) + ",\"bone\":" + JNum(cue.bone) +
                    ",\"blendFrames\":" + JNum(cue.blendFrames) + ",\"endPosition\":" + JVec(cue.endPosition) +
                    ",\"endRotation\":" + JVec(cue.endRotation) + ",\"arcHeight\":" + JNum(cue.arcHeight) +
                    ",\"hideAfter\":" + JBool(cue.hideAfter) + "}";
            }
            stageCues += "]";
            std::string propSamples = "[";
            for (const auto& sample : core_.stagePropSamples)
            {
                if (propSamples.size() > 1) propSamples += ",";
                propSamples += sample ? "{\"frame\":" + JNum(sample->frame) +
                    ",\"position\":" + JVec(sample->position) + ",\"rotation\":" + JVec(sample->rotation) + "}" : "null";
            }
            propSamples += "]";
            const bool sourceTrial = core_.SourcePropTrialActive();
            const float sourceFrame = stage_prop_timeline::FrameAtTime(core_.player.AppliedMotionSourceTime());
            std::string sourceTrialCues = "[";
            for (const auto& cue : core_.player.sourcePropTrialCues)
            {
                if (sourceTrialCues.size() > 1) sourceTrialCues += ",";
                const bool current = sourceTrial && stage_prop_timeline::ContainsFrame(cue, sourceFrame);
                const auto& sample = core_.stagePropSamples[cue.prop - 1];
                const bool applied = current && sample && sample->frame == std::lround(sourceFrame);
                sourceTrialCues += "{\"prop\":" + JNum(cue.prop) + ",\"place\":" + JNum(cue.place) +
                    ",\"left\":" + JBool(cue.left) + ",\"first\":" + JNum(cue.first) +
                    ",\"last\":" + JNum(cue.last) + ",\"current\":" + JBool(current) +
                    ",\"applied\":" + JBool(applied) + "}";
            }
            sourceTrialCues += "]";
			return "{\"session\":" + JNum(core_.injectionSession) + ",\"owner\":" + JNum(core_.liveOwnerToken) +
				",\"nativeLighting\":" + NativeLightingJsonLocked(ctx) +
                ",\"externalStageCues\":" + stageCues +
                ",\"sourcePropTrial\":{\"active\":" + JBool(sourceTrial) + ",\"frame\":" + JNum(sourceFrame) +
                    ",\"cues\":" + sourceTrialCues + "}" +
                ",\"externalStagePropSamples\":" + propSamples +
                ",\"externalStageEnabled\":" + JBool(externalStageEnabled.load()) +
                ",\"externalStageStatus\":" + JNum(externalStageStatus.load()) +
                ",\"externalStageTime\":" + JNum(externalStageTime.load()) +
                ",\"externalStageDuration\":" + JNum(externalStageDuration) +
                ",\"externalStagePlaying\":" + JBool(externalStagePlaying.load()) +
                ",\"externalStageFollow\":" + JBool(externalStageFollow.load()) +
                ",\"externalStageActorHeight\":" + JNum(externalStageActorHeight.load()) +
                ",\"externalStageLocateResult\":" + JNum(externalStageLocateResult.load()) +
                ",\"externalStageActorAmbient\":" + JBool(externalStageActorAmbient.load()) +
                ",\"externalStageActorAmbientStrength\":" + JNum(externalStageActorAmbientStrength.load()) +
                ",\"externalStageGroundOverlay\":" + JBool(externalStageGroundOverlay.load()) +
                ",\"externalStageContactShadows\":" + JBool(externalStageContactShadows.load()) +
                ",\"externalStageVisibilityFirst\":" + JBool(externalStageVisibilityFirst.load()) +
                ",\"externalStageVisibilitySecond\":" + JBool(externalStageVisibilitySecond.load()) +
                ",\"externalStageShadowSize\":" + JNum(externalStageShadowSize.load()) +
                ",\"externalStageGrade\":" + JBool(externalStageGrade.load()) +
                ",\"externalStageGradeColor\":" + JNum(externalStageGradeColor.load()) +
                ",\"externalStageGradeStrength\":" + JNum(externalStageGradeStrength.load()) +
                ",\"externalStageSelection\":" + JString(hooks_.externalStageSelection ? hooks_.externalStageSelection() : "") +
                ",\"externalStagePackages\":" + (hooks_.externalStagePackages ? strings(hooks_.externalStagePackages()) : "[]") +
                ",\"externalStagePropStart\":" + JNum(externalStagePropStart.load()) +
                ",\"externalStagePropEnd\":" + JNum(externalStagePropEnd.load()) +
                ",\"externalStageHeldProp\":" + JNum(externalStageHeldProp.load()) +
                ",\"externalStageLeftHand\":" + JBool(externalStageLeftHand.load()) +
				",\"epoch\":" + JNum(ctx.actorRosterEpoch) + ",\"revision\":" + JNum(core_.libraryRevision) +
				",\"observed\":" + JBool(ctx.liveObserved) + ",\"viewing\":" + JBool(ctx.liveViewingConfirmed) +
				",\"paused\":" + JBool(ctx.livePaused) + ",\"active\":" + JBool(ctx.liveTakeoverActive) +
				",\"available\":" + JBool(ctx.liveTakeoverAvailable) + ",\"aspect\":" + JBool(ctx.liveAspectPreviewRequested) +
				",\"loop\":" + JBool(ctx.liveLoopEnabled) + ",\"loopLead\":" + JNum(ctx.liveLoopLead) +
				",\"liveTime\":" + JNum(ctx.liveTime) + ",\"duration\":" + JNum(ctx.liveDuration) +
				",\"liveNotice\":" + JString(ctx.liveControlNotice) + ",\"followers\":" + followers +
				",\"placementReset\":" + JBool(ctx.placementResetExperiment) +
				",\"initializeBones\":" + JBool(core_.player.initializeBeforeMotion) +
				",\"auxMode\":" + JNum(core_.player.controller.auxDriveMode) +
				",\"wristStatus\":" + JNum(core_.player.controller.wristDiagnosticStatus) +
				",\"armNotice\":" + JString(ctx.forearmAxisNotice) + ",\"arms\":" + arms +
				",\"props\":" + props + ",\"propsEditable\":" + JBool(ctx.actorPropsEditable) +
				",\"propsCanScan\":" + JBool(ctx.injectionAllowed || ctx.liveViewingConfirmed) +
				",\"propsScanning\":" + JBool(core_.actorPropScanRequested) +
				",\"propsNotice\":" + JString(ctx.ensembleNotice.starts_with("该时间轴道具") ? ctx.ensembleNotice : "") +
				",\"livePostEffects\":{\"paraffinEnabled\":" + JBool(core_.liveParaffinEnabled) +
					",\"paraffinAvailable\":" + JBool(core_.liveParaffinAvailable) +
					",\"disableDepthOfField\":" + JBool(core_.ShouldDisableLiveDof()) +
					",\"manualDepthOfField\":" + JBool(core_.liveDepthOfFieldOverride >= 0) +
					",\"depthOfFieldUnavailable\":" + JBool(core_.liveDepthOfFieldUnavailable) + "}" +
				",\"fixedActorLighting\":" + JBool(core_.fixedActorLighting) +
                ",\"photographyFixedActorLighting\":" + JBool(core_.photographyFixedActorLighting && !PhotographyLightingFollowsStage()) +
                ",\"photographyLighting\":" + JBool(core_.photographyLightingScene != 0) +
                ",\"photographyLightingAvailable\":" + JBool(core_.photographyLightingScene != 0 && core_.InjectionAllowed()) +
                ",\"photographyLightingFollowsStage\":" + JBool(PhotographyLightingFollowsStage()) +
				",\"actorLightingStrengths\":{\"key\":" + JNum(core_.actorLightingStrengths.key) +
					",\"fill\":" + JNum(core_.actorLightingStrengths.fill) +
					",\"rim\":" + JNum(core_.actorLightingStrengths.rim) + "}" +
				",\"actorLightingStyle\":{\"key\":" + JVec(core_.actorLightingStyle.colors[0]) +
					",\"fill\":" + JVec(core_.actorLightingStyle.colors[1]) +
					",\"rim\":" + JVec(core_.actorLightingStyle.colors[2]) +
					",\"weight\":" + JNum(core_.actorLightingStyle.weight) +
					",\"keyAngle\":" + JVec({core_.actorLightingStyle.keyAngle.x, core_.actorLightingStyle.keyAngle.y, 0.f}) +
					",\"rimAngle\":" + JVec({core_.actorLightingStyle.rimAngle.x, core_.actorLightingStyle.rimAngle.y, 0.f}) + "}" +
				",\"actorLightingLimits\":{\"key\":" + JNum(core_.actorLightingMax) +
					",\"fill\":" + JNum(core_.actorLightingMax) +
					",\"rim\":" + JNum(core_.actorLightingMax) + "}" +
				",\"fixedActorLightingNotice\":" + JString(core_.fixedActorLightingNotice) +
				",\"followYaw\":" + JBool(core_.camera.settings.followPlacementYaw) +
				",\"liveClock\":" + JBool(ctx.liveActorClockActive) + ",\"liveClockAvailable\":" + JBool(ctx.liveActorClockAvailable) +
				",\"liveDiagnostics\":" + JBool(ctx.liveContinuousArmDiagnostics) +
				",\"liveFps\":" + JNum(ctx.liveFrameMonitor.available ? ctx.liveFrameMonitor.fps : 0) +
				",\"liveStalls\":" + JNum(static_cast<double>(ctx.liveFrameMonitor.stalls)) +
				",\"swingReportLoaded\":" + JBool(ctx.physicsMonitor.checkpointReport.parsed) +
				",\"liveClockNotice\":" + JString(ctx.liveActorClockNotice) +
				",\"position\":" + JVec(core_.player.controller.initialPositionOffset) +
				",\"yaw\":" + JNum(core_.player.controller.initialYawDegrees) +
				",\"primaryPhysics\":" + JString(PrimaryPhysicsLabel(ctx)) +
				",\"formationNotice\":" + JString(ctx.ensembleNotice) + ",\"folders\":" + strings(ctx.folderLibraryRoots) +
				",\"folderNotice\":" + JString(ctx.folderLibraryNotice) + "}";
		}

        bool PhotographyLightingFollowsStage() const
        {
            return core_.photographyLightingScene != 0 &&
                core_.PhotographyLightingFollowsStage(!hooks_.externalStageSelection || hooks_.externalStageSelection().empty());
        }

        void ApplyPhotographyLightingPriority()
        {
            if (!PhotographyLightingFollowsStage()) return;
            core_.photographyFixedActorLighting = false;
            core_.actorLightingSampleActor = 0;
        }

		CmdResult ForkCommand(const jsonlite::Value& params)
		{
			std::string action;
			if (!StringParam(params, "action", action))
				return CmdResult::Err("invalid_params", "缺少操作类型");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			int64_t session = -1;
			if (!IntParam(params, "session", session) || session < 0 ||
				static_cast<uint64_t>(session) != core_.injectionSession)
				return CmdResult::Err("stale_revision", "场景已切换，请重新操作");
			if (action == "stage.nativeLighting")
			{
				stage_light::Settings lighting;
				std::string error;
				if (!stage_load::ReadLightingSettings(Param(params, "settings"), lighting, error))
					return CmdResult::Err("invalid_params", error);
				core_.QueueLiveLightingPreference(lighting);
				return CmdResult::Ok();
			}
			if (action == "stage.nativeLighting.refresh" || action == "stage.nativeLighting.retry")
			{
				if (action == "stage.nativeLighting.refresh") native_live::refreshRequested.store(true);
				else native_live::retryRequested.store(true);
				return CmdResult::Ok();
			}
			if (action == "motion.faceCamera")
			{
				if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
				if (!core_.currentActor) return CmdResult::Err("not_ready", "尚未绑定演员");
				core_.QueueFaceCamera();
				return CmdResult::Ok();
			}
			const auto ctx = core_.BuildGuiContext();
            if (action == "externalStage.openFolder" || action == "externalStage.importBundle" ||
                action == "externalStage.select")
            {
                if (!hooks_.externalStagePackageAction)
                    return CmdResult::Err("not_implemented", "宿主不支持外部舞台包操作");
                std::string value, notice;
                if (action != "externalStage.openFolder" && !StringParam(params, "value", value))
                    return CmdResult::Err("invalid_params", "缺少舞台包信息");
                if (action == "externalStage.importBundle" &&
                    (dialogKind_ != 6 || dialogState_ != "accepted" ||
                     dialogPaths_.size() != 1 || dialogPaths_.front() != value))
                    return CmdResult::Err("invalid_params", "请先通过文件选择器选择舞台包");
                if (!hooks_.externalStagePackageAction(action, value, notice))
                    return CmdResult::Err("failed", notice);
                ApplyPhotographyLightingPriority();
                return CmdResult::Ok();
            }
            if (action == "externalStage.saveStrengths" || action == "externalStage.resetStrengths")
            {
                const auto* target = params.Find("target");
                const bool grade = !target || (target->IsString() && target->AsString("") == "grade");
                const bool ambient = !target || (target->IsString() && target->AsString("") == "ambient");
                if (!grade && !ambient) return CmdResult::Err("invalid_params", "无效的强度选项");
                if (action == "externalStage.saveStrengths")
                    return core_.SaveExternalStageStrengths(grade, ambient) ? CmdResult::Ok() :
                        CmdResult::Err("failed", "无法保存舞台调光强度");
                if (grade) externalStageGradeStrength.store(1.0f);
                if (ambient) externalStageActorAmbientStrength.store(1.0f);
                return CmdResult::Ok();
            }
            if (action == "externalStage.gradeColor" || action == "externalStage.gradeStrength" ||
                action == "externalStage.actorAmbientStrength")
            {
                double value = 0;
                if (!NumberParam(params, "value", value) || value < 0)
                    return CmdResult::Err("invalid_params", "调色参数无效");
                if (action == "externalStage.gradeColor")
                {
                    if (value > 0xffffff || std::floor(value) != value)
                        return CmdResult::Err("invalid_params", "调色颜色无效");
                    externalStageGradeColor.store(static_cast<unsigned>(value));
                }
                else
                {
                    if (value > 2) return CmdResult::Err("invalid_params", "强度必须在 0% 到 200% 之间");
                    auto& strength = action == "externalStage.gradeStrength"
                        ? externalStageGradeStrength : externalStageActorAmbientStrength;
                    strength.store(static_cast<float>(value));
                }
                return CmdResult::Ok();
            }
            if (action == "externalStage.enable")
            {
                bool enable = false;
                if (!BoolParam(params, "value", enable)) return CmdResult::Err("invalid_params", "缺少舞台开关状态");
                externalStageEnabled.store(enable);
                ApplyPhotographyLightingPriority();
                if (!enable)
                {
                    core_.stagePropPreview.reset();
                    core_.sourcePropTrialGeneration.reset();
                }
                return CmdResult::Ok();
            }
            if (action == "externalStage.locate" || action == "externalStage.measure")
            {
                if (externalStageStatus.load() != 1)
                    return CmdResult::Err("stage_unavailable", "独立舞台尚未就绪");
                if (action == "externalStage.locate") externalStageLocate.store(true);
                else externalStageMeasure.store(true);
                return CmdResult::Ok();
            }
            if (action == "externalStage.actorAmbient")
            {
                bool value = false;
                if (!BoolParam(params, "value", value)) return CmdResult::Err("invalid_params", "缺少角色调光状态");
                externalStageActorAmbient.store(value);
                ApplyPhotographyLightingPriority();
                return CmdResult::Ok();
            }
            if (action == "externalStage.groundOverlay")
            {
                bool enabled{};
                if (!BoolParam(params, "value", enabled))
                    return CmdResult::Err("invalid_params", "缺少贴地暗纹开关状态");
                externalStageGroundOverlay.store(enabled);
                return CmdResult::Ok();
            }
            if (action == "externalStage.visibilityFirst" || action == "externalStage.visibilitySecond")
            {
                bool enabled{};
                if (!BoolParam(params, "value", enabled))
                    return CmdResult::Err("invalid_params", "缺少角色显隐轴开关状态");
                auto& setting = action == "externalStage.visibilityFirst"
                    ? externalStageVisibilityFirst : externalStageVisibilitySecond;
                setting.store(enabled);
                return CmdResult::Ok();
            }
            if (action == "externalStage.contactShadows")
            {
                bool enabled{};
                if (!BoolParam(params, "value", enabled))
                    return CmdResult::Err("invalid_params", "缺少接触阴影开关状态");
                externalStageContactShadows.store(enabled);
                return CmdResult::Ok();
            }
            if (action == "externalStage.shadowSize")
            {
                double size = 0;
                if (!NumberParam(params, "value", size) || !(size >= 0.25 && size <= 3))
                    return CmdResult::Err("invalid_params", "阴影大小超出范围");
                externalStageShadowSize.store(static_cast<float>(size));
                return CmdResult::Ok();
            }
            if (action == "externalStage.grade")
            {
                bool value = false;
                if (!BoolParam(params, "value", value)) return CmdResult::Err("invalid_params", "缺少调色开关状态");
                externalStageGrade.store(value);
                return CmdResult::Ok();
            }
            if (action == "externalStage.sourcePropTrial")
            {
                bool enable = false;
                if (!BoolParam(params, "value", enable))
                    return CmdResult::Err("invalid_params", "缺少原挂点试播状态");
                if (!enable)
                {
                    core_.sourcePropTrialGeneration.reset();
                    return CmdResult::Ok();
                }
                if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
                if (externalStageStatus.load() != 1 || !externalStageFollow.load() ||
                    core_.player.state == PlaybackState::Stopped || core_.player.sourcePropTrialCues.empty())
                    return CmdResult::Err("not_ready", "请载入带原挂点试播文件的曲目，开启外部舞台并跟随曲目");
                core_.stagePropPreview.reset();
                core_.stagePropSamples = {};
                core_.sourcePropTrialGeneration = core_.loadedMotionGeneration;
                return CmdResult::Ok();
            }
            if (action == "externalStage.sourcePropTrialSeek")
            {
                if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
                int64_t frame{};
                if (!core_.SourcePropTrialActive() || externalStageStatus.load() != 1 ||
                    !IntParam(params, "frame", frame) || frame < 0 || frame > stage_prop_timeline::lastFrame)
                    return CmdResult::Err("invalid_params", "原挂点试播尚未开启或源帧无效");
                const auto& timing = core_.player.timing.motion;
                const double time = timing.speed > 0.f ? frame / (30.0 * timing.speed) + timing.offsetSeconds : -1.0;
                if (!std::isfinite(time) || time < 0.0 || time > core_.player.TimelineDuration() ||
                    frame / 30.0 > core_.player.clip.duration_seconds)
                    return CmdResult::Err("out_of_range", "当前动作时间设置无法到达此源帧");
                core_.QueuePause();
                core_.QueueSeek(static_cast<float>(time));
                return CmdResult::Ok();
            }
            if (action == "externalStage.cueSeek")
            {
                int64_t frame{};
                if (externalStageStatus.load() != 1 || !IntParam(params, "frame", frame) ||
                    frame < 0 || frame > stage_prop_timeline::lastFrame)
                    return CmdResult::Err("invalid_params", "预览时间无效");
                const float time = static_cast<float>(frame) / 30.f;
                if (externalStageFollow.load())
                {
                    core_.QueuePause();
                    core_.QueueSeek(time);
                }
                else
                {
                    externalStagePlaying.store(false);
                    externalStageSeek.store(time);
                }
                return CmdResult::Ok();
            }
            if (action == "externalStage.cuePreviewClear")
            {
                core_.stagePropPreview.reset();
                return CmdResult::Ok();
            }
            if (action == "externalStage.cuePreview" || action == "externalStage.cueSave" ||
                action == "externalStage.cueDelete" || action == "externalStage.cueSplit" || action == "externalStage.cueLeaveOnStage" ||
                action == "externalStage.cueReset")
            {
                if (action == "externalStage.cuePreview" && externalStageStatus.load() != 1)
                    return CmdResult::Err("stage_unavailable", "独立舞台尚未就绪");
                auto cues = core_.stagePropCues;
                if (action == "externalStage.cueReset") cues = stage_prop_timeline::meniDefaults;
                else
                {
                    int64_t index{};
                    if (!IntParam(params, "index", index) || index < 0 || index > static_cast<int64_t>(cues.size()))
                        return CmdResult::Err("invalid_params", "道具片段已改变");
                    if (action == "externalStage.cueSplit" || action == "externalStage.cueLeaveOnStage")
                    {
                        int64_t frame{};
                        if (index == static_cast<int64_t>(cues.size()) || cues.size() >= stage_prop_timeline::maxCues ||
                            !IntParam(params, "frame", frame))
                            return CmdResult::Err("invalid_params", "无法分割此片段");
                        auto& source = cues[static_cast<size_t>(index)];
                        const bool leaveOnStage = action == "externalStage.cueLeaveOnStage";
                        if (frame <= source.first || frame > source.last || (!leaveOnStage && frame == source.last) ||
                            source.movement != stage_prop_timeline::Movement::Hold)
                            return CmdResult::Err("invalid_params", "只能在固定片段内部的帧分割");
                        if (leaveOnStage && source.anchor != stage_prop_timeline::Anchor::Camera)
                            return CmdResult::Err("invalid_params", "请选择镜头固定片段");
                        if (!leaveOnStage && source.anchor == stage_prop_timeline::Anchor::CameraToStage)
                            return CmdResult::Err("invalid_params", "留在舞台片段的开始帧决定交接位置");
                        auto next = source;
                        next.first = static_cast<int>(frame);
                        if (leaveOnStage)
                        {
                            const auto& sample = core_.stagePropSamples[source.prop - 1];
                            if (sample && sample->frame == frame && frame < source.last)
                            {
                                next.anchor = stage_prop_timeline::Anchor::Stage;
                                next.position = next.endPosition = sample->position;
                                next.rotation = next.endRotation = sample->rotation;
                                if (!stage_prop_timeline::Valid(next))
                                    return CmdResult::Err("invalid_params", "当前道具位置超出舞台坐标范围");
                            }
                            else
                                next.anchor = stage_prop_timeline::Anchor::CameraToStage;
                            next.hideAfter = true;
                            if (next.first == next.last)
                            {
                                next.last = std::min(next.first + 30, stage_prop_timeline::lastFrame);
                                for (const auto& other : cues)
                                    if (other.prop == next.prop && other.first >= next.first)
                                        next.last = std::min(next.last, other.first);
                                if (next.first >= next.last)
                                    return CmdResult::Err("invalid_params", "当前帧之后没有空间放置舞台片段");
                            }
                        }
                        source.last = next.first;
                        cues.push_back(next);
                    }
                    else if (action == "externalStage.cueDelete")
                    {
                        if (index == static_cast<int64_t>(cues.size()))
                            return CmdResult::Err("invalid_params", "道具片段不存在");
                        cues.erase(cues.begin() + index);
                    }
                    else
                    {
                        int64_t prop{}, place{}, first{}, last{};
                        stage_prop_timeline::Cue cue;
                        if (!IntParam(params, "prop", prop) || prop < 1 || prop > 11 ||
                            !IntParam(params, "place", place) || place < 1 || place > 10 ||
                            !IntParam(params, "first", first) || first < 0 ||
                            !IntParam(params, "last", last) || last > stage_prop_timeline::lastFrame || last <= first ||
                            !BoolParam(params, "left", cue.left) || !VecParam(params, "position", cue.position) ||
                            !VecParam(params, "rotation", cue.rotation))
                            return CmdResult::Err("invalid_params", "检查道具、站位、拿放帧和握持参数");
                        cue.prop = static_cast<int>(prop);
                        cue.place = static_cast<int>(place);
                        cue.first = static_cast<int>(first);
                        cue.last = static_cast<int>(last);
                        if (params.Find("anchor"))
                        {
                            int64_t anchor{}, movement{}, bone{}, blend{};
                            double arc{};
                            if (!IntParam(params, "anchor", anchor) || anchor < 0 || anchor > 4 ||
                                !IntParam(params, "movement", movement) || movement < 0 || movement > 6 ||
                                !IntParam(params, "bone", bone) || bone < -1 || bone > 54 ||
                                !IntParam(params, "blendFrames", blend) || blend < 1 || blend > stage_prop_timeline::lastFrame ||
                                !NumberParam(params, "arcHeight", arc) || arc < 0 || arc > 20 ||
                                !BoolParam(params, "hideAfter", cue.hideAfter) ||
                                !VecParam(params, "endPosition", cue.endPosition) || !VecParam(params, "endRotation", cue.endRotation))
                                return CmdResult::Err("invalid_params", "检查固定坐标、移动方式、骨骼和轨迹参数");
                            cue.anchor = static_cast<stage_prop_timeline::Anchor>(anchor);
                            cue.movement = static_cast<stage_prop_timeline::Movement>(movement);
                            cue.bone = static_cast<int>(bone);
                            cue.blendFrames = static_cast<int>(blend);
                            cue.arcHeight = static_cast<float>(arc);
                        }
                        else if (index < static_cast<int64_t>(cues.size()))
                        {
                            const auto& saved = cues[index];
                            cue.anchor = saved.anchor; cue.movement = saved.movement;
                            cue.bone = saved.bone; cue.blendFrames = saved.blendFrames;
                            cue.endPosition = saved.endPosition; cue.endRotation = saved.endRotation;
                            cue.arcHeight = saved.arcHeight; cue.hideAfter = saved.hideAfter;
                        }
                        if (!stage_prop_timeline::Valid(cue))
                            return CmdResult::Err("invalid_params", "握持位移上限 2 米，旋转上限 360 度");
                        for (size_t i = 0; i < cues.size(); ++i)
                            if (i != static_cast<size_t>(index) && stage_prop_timeline::Overlap(cue, cues[i]))
                                return CmdResult::Err("invalid_params", "同一道具的两个片段不能重叠");
                        if (index < static_cast<int64_t>(cues.size())) cues[index] = cue;
                        else if (cues.size() < stage_prop_timeline::maxCues) cues.push_back(cue);
                        else return CmdResult::Err("invalid_params", "道具片段数量已到上限");
                    }
                }
                if (action == "externalStage.cuePreview")
                {
                    core_.stagePropPreview = std::move(cues);
                    return CmdResult::Ok();
                }
                if (core_.configRoot.empty() || !stage_prop_timeline::Save(
                    MotionPathFromUtf8(core_.configRoot + "/meni_stage_props.txt"), cues))
                    return CmdResult::Err("write_failed", "无法保存道具编排");
                core_.stagePropCues = std::move(cues);
                core_.stagePropPreview.reset();
                externalStageHeldProp.store(0);
                return CmdResult::Ok();
            }
            if (action == "externalStage.propRange")
            {
                double start = 0, end = 0;
                if (!NumberParam(params, "start", start) || !NumberParam(params, "end", end) ||
                    !(0 <= start && start < end && end <= externalStageDuration))
                    return CmdResult::Err("invalid_params", "道具时间区间无效");
                externalStagePropStart.store(static_cast<float>(start));
                externalStagePropEnd.store(static_cast<float>(end));
                return CmdResult::Ok();
            }
            if (action == "externalStage.handProp")
            {
                int64_t prop = 0;
                bool left = false;
                if (externalStageStatus.load() != 1 || !IntParam(params, "prop", prop) ||
                    prop < 0 || prop > 10 || !BoolParam(params, "left", left))
                    return CmdResult::Err("invalid_params", "手持道具选择无效");
                externalStageLeftHand.store(left);
                externalStageHeldProp.store(static_cast<int>(prop));
                return CmdResult::Ok();
            }
            if (action == "externalStage.follow" || action == "externalStage.play" || action == "externalStage.seek")
            {
                if (externalStageStatus.load() != 1)
                    return CmdResult::Err("stage_unavailable", "独立舞台尚未就绪");
                if (action == "externalStage.follow" || action == "externalStage.play")
                {
                    bool value = false;
                    if (!BoolParam(params, "value", value) ||
                        (action == "externalStage.play" && externalStageFollow.load()))
                        return CmdResult::Err("invalid_params", "舞台播放状态无效");
                    if (action == "externalStage.follow")
                    {
                        externalStageFollow.store(value);
                        if (!value) core_.sourcePropTrialGeneration.reset();
                    }
                    else externalStagePlaying.store(value);
                }
                else
                {
                    double seconds = 0;
                    if (externalStageFollow.load() || !NumberParam(params, "value", seconds) || !std::isfinite(seconds))
                        return CmdResult::Err("invalid_params", "舞台时间无效");
                    externalStageSeek.store(static_cast<float>(std::clamp(seconds, 0.0, double(externalStageDuration))));
                }
                return CmdResult::Ok();
            }
            const bool photographyLighting = action == "photography.fixedActorLighting" ||
                action.starts_with("photography.actorLighting");
            if (photographyLighting)
            {
                if (!core_.photographyLightingScene || !core_.InjectionAllowed() || visual_handoff::Requested())
                    return CmdResult::Err("not_ready", "当前摄影角色打光不可用");
                if (PhotographyLightingFollowsStage())
                    return CmdResult::Err("not_ready", "关闭跟随舞台调光后可使用固定打光");
                action.replace(0, sizeof("photography") - 1, "live");
            }
			if (action.rfind("live.", 0) == 0)
			{
				int64_t owner = -1;
                if (!photographyLighting && (!IntParam(params, "owner", owner) || owner <= 0 ||
                    static_cast<uint64_t>(owner) != core_.liveOwnerToken || core_.injectionPolicy.Read().captureDepth != 0))
					return CmdResult::Err("stale_token", "当前 Live 已变化或处于拍照保护期间");
                const bool lightingAvailable = photographyLighting || ctx.liveTakeoverActive;
                auto& fixedLighting = photographyLighting ? core_.photographyFixedActorLighting : core_.fixedActorLighting;
				bool enable = false;
				double number = 0;
				if (action == "live.takeover" && BoolParam(params, "value", enable) &&
					(enable ? ctx.liveTakeoverAvailable && !ctx.liveTakeoverActive : ctx.liveTakeoverActive))
					ctx.fnSetLiveTakeover(ctx.self, enable);
				else if (action == "live.fixedActorLighting" && lightingAvailable &&
					!visual_handoff::Requested() && BoolParam(params, "value", enable))
				{
					fixedLighting = enable;
					core_.fixedActorLightingNotice.clear();
				}
				else if (action == "live.actorLightingStrength" && lightingAvailable &&
					fixedLighting && !visual_handoff::Requested())
				{
					std::string channel;
					if (!StringParam(params, "channel", channel)) return CmdResult::Err("invalid_params", "缺少角色光照通道");
					if (!NumberParam(params, "value", number) || number < 0.0 || number > core_.actorLightingMax)
						return CmdResult::Err("invalid_params", "角色光照强度超出范围");
					const auto value = static_cast<float>(number);
					if (channel == "key") core_.actorLightingStrengths.key = value;
					else if (channel == "fill") core_.actorLightingStrengths.fill = value;
					else if (channel == "rim") core_.actorLightingStrengths.rim = value;
					else return CmdResult::Err("invalid_params", "无效的角色光照通道");
				}
				else if (action == "live.actorLightingDirection" && lightingAvailable &&
					fixedLighting && !visual_handoff::Requested())
				{
					std::string channel, axis;
					if (!StringParam(params, "channel", channel) || (channel != "key" && channel != "rim") ||
						!StringParam(params, "axis", axis) || (axis != "x" && axis != "y") ||
						!NumberParam(params, "value", number) || number < -180 || number > 180)
						return CmdResult::Err("invalid_params", "角色打光方向无效");
					auto& style = core_.actorLightingStyle;
					auto& angle = channel == "key" ? style.keyAngle : style.rimAngle;
					(axis == "x" ? angle.x : angle.y) = static_cast<float>(number);
					++core_.actorLightingStyleRevision;
				}
				else if ((action == "live.actorLightingColor" || action == "live.actorLightingWeight") &&
					lightingAvailable && fixedLighting && !visual_handoff::Requested())
				{
					auto& style = core_.actorLightingStyle;
					if (action == "live.actorLightingWeight") {
						if (!NumberParam(params, "value", number) || number < 0 || number > 1)
							return CmdResult::Err("invalid_params", "固定打光占比超出范围");
						style.weight = static_cast<float>(number);
					} else {
						std::string channel;
						Vector3 rgb;
						if (!StringParam(params, "channel", channel) || !VecParam(params, "value", rgb) ||
							rgb.x < 0 || rgb.x > 1 || rgb.y < 0 || rgb.y > 1 || rgb.z < 0 || rgb.z > 1)
							return CmdResult::Err("invalid_params", "角色打光颜色无效");
						const int index = channel == "key" ? 0 : channel == "fill" ? 1 : channel == "rim" ? 2 : -1;
						if (index < 0) return CmdResult::Err("invalid_params", "无效的角色光照通道");
						style.colors[index] = rgb;
					}
					++core_.actorLightingStyleRevision;
				}
				else if (action == "live.actorLightingReset" && lightingAvailable &&
					fixedLighting && !visual_handoff::Requested())
				{
					core_.actorLightingStrengths = {};
					core_.actorLightingStyle = {};
					++core_.actorLightingStyleRevision;
					core_.actorLightingSampled = false;
					core_.actorLightingSampleActor = 0;
					core_.fixedActorLightingNotice.clear();
				}
				else if (action == "live.actorLightingSample" && lightingAvailable && !visual_handoff::Requested())
				{
					const auto* actor = core_.sceneActorRegistry.Find(core_.player.controller.targetActor);
					if (!actor) return CmdResult::Err("not_ready", "当前未绑定主角色");
					core_.actorLightingSampleActor = actor->token;
					core_.actorLightingSampleOwner = photographyLighting
                        ? static_cast<uintptr_t>(core_.photographyLightingScene) : core_.liveOwnerToken;
                    core_.fixedActorLightingNotice = "正在读取当前场景的角色打光…";
				}
				else if (action == "live.paraffin" && ctx.liveTakeoverActive && core_.liveParaffinAvailable &&
					!camera_handoff::Requested() && BoolParam(params, "value", enable))
					core_.liveParaffinEnabled = enable;
				else if (action == "live.depthOfField" && ctx.liveTakeoverActive &&
					!camera_handoff::Requested() && BoolParam(params, "value", enable))
					core_.liveDepthOfFieldOverride = enable ? 1 : 0;
				else if (action == "live.depthOfFieldAuto" && ctx.liveTakeoverActive && !camera_handoff::Requested())
					core_.liveDepthOfFieldOverride = -1;
				else if (action == "live.aspect" && BoolParam(params, "value", enable))
					ctx.fnSetLiveAspectPreview(ctx.self, enable);
				else if (action == "live.pause" && ctx.liveViewingConfirmed && !ctx.liveTakeoverActive &&
					BoolParam(params, "value", enable))
					ctx.fnSetLivePaused(ctx.self, enable);
				else if (action == "live.loop" && ctx.liveViewingConfirmed && !ctx.liveTakeoverActive &&
					BoolParam(params, "value", enable))
					ctx.fnSetLiveLoop(ctx.self, enable);
				else if (action == "live.loopLead" && NumberParam(params, "value", number) && number >= 0.5 && number <= 3.0)
					ctx.fnSetLiveLoopLead(ctx.self, static_cast<float>(number));
				else if (action == "live.seek" && ctx.liveViewingConfirmed && !ctx.liveTakeoverActive &&
					NumberParam(params, "value", number) && number >= 0 && number < ctx.liveDuration)
					ctx.fnSeekLive(ctx.self, static_cast<float>(number));
				else if (action == "live.record" && ctx.liveViewingConfirmed)
					ctx.fnRecordLiveState(ctx.self);
				else if (action == "live.swingReport") ctx.fnLoadSwingReport(ctx.self);
				else if (action == "live.clock" && BoolParam(params, "value", enable) &&
					(enable ? ctx.liveActorClockAvailable && ctx.livePaused && !ctx.liveTakeoverActive : ctx.liveActorClockActive))
					ctx.fnActorClockTrial(ctx.self, enable);
				else if (action == "live.armDiagnostics" && BoolParam(params, "value", enable))
				{
					ctx.fnSetContinuousArmDiagnostics(ctx.self, enable);
					if (enable && ctx.liveTakeoverActive && ctx.injectionAllowed && ctx.physicsBackend != 0 &&
						ctx.player && ctx.player->state != PlaybackState::Stopped)
						ctx.fnCaptureCostumePhysics(ctx.self);
				}
				else return CmdResult::Err("not_ready", "当前 Live 状态不支持此操作");
				return CmdResult::Ok();
			}
			if (action == "folder.add" || action == "folder.remove")
			{
				std::string path;
				if (!StringParam(params, "path", path) || path.empty() || path.size() > 4096 || path.find('\0') != std::string::npos)
					return CmdResult::Err("invalid_params", "请选择有效的目录");
				if (action == "folder.add") ctx.fnAddLibraryFolder(ctx.self, path.c_str());
				else ctx.fnRemoveLibraryFolder(ctx.self, path.c_str());
				return CmdResult::Ok();
			}
			if (action == "stage.propsScan")
			{
				if (!ctx.injectionAllowed && !ctx.liveViewingConfirmed)
					return CmdResult::Err("not_ready", "当前场景不可扫描道具");
				int64_t owner = 0;
				if (ctx.liveViewingConfirmed && (!IntParam(params, "owner", owner) || owner <= 0 ||
					static_cast<uint64_t>(owner) != core_.liveOwnerToken))
					return CmdResult::Err("stale_token", "当前 Live 已变化，请重新扫描");
				ctx.fnScanActorProps(ctx.self);
				return CmdResult::Ok();
			}
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;
			int64_t epoch = -1;
			if (!IntParam(params, "epoch", epoch) || epoch < 0 || static_cast<uint64_t>(epoch) != ctx.actorRosterEpoch)
				return CmdResult::Err("stale_token", "角色名单已变化，请重新选择");
			if (action == "formation.align") ctx.fnAlignEnsemble(ctx.self);
			else if (action == "formation.auto") ctx.fnAutoAssignEnsemble(ctx.self);
			else if (action == "motion.resetPhysics" || action == "motion.initializeBones" || action == "camera.followYaw")
			{
				bool enable = false;
				if (!BoolParam(params, "value", enable)) return CmdResult::Err("invalid_params", "需要布尔值");
				if (action == "motion.resetPhysics") ctx.fnSetPlacementResetExperiment(ctx.self, enable);
				else if (action == "motion.initializeBones") ctx.fnSetInitializeBeforeMotion(ctx.self, enable);
				else
				{
					auto settings = core_.camera.settings;
					settings.followPlacementYaw = enable;
					core_.QueueCameraSettings(settings);
				}
			}
			else if (action == "motion.auxMode")
			{
				int64_t mode = -1;
				if (!IntParam(params, "value", mode) || mode < 0 || mode >= kAuxModeCount)
					return CmdResult::Err("invalid_params", "辅助骨模式无效");
				ctx.fnSetAuxDriveMode(ctx.self, static_cast<int>(mode));
			}
			else if (action == "motion.wristReport")
			{
				if (core_.player.state == PlaybackState::Stopped)
					return CmdResult::Err("not_ready", "请先载入动作");
				ctx.fnCaptureWristDiagnostic(ctx.self);
			}
			else if (action == "motion.arm")
			{
				int64_t token = -1, op = -1;
				double value = 0;
				if (!IntParam(params, "actorToken", token) || token <= 0 ||
					!core_.sceneActorRegistry.Resolve(static_cast<uint64_t>(token), ctx.actorRosterEpoch) ||
					!IntParam(params, "operation", op) || op < 0 || op > 3 ||
					!NumberParam(params, "value", value) ||
					(op == 0 && std::abs(value) > 1) || (op == 1 && std::abs(value) > 90) ||
					(op == 3 && value != 0 && value != 1))
					return CmdResult::Err("invalid_params", "校正角色或数值无效");
				ctx.fnSetSceneArm(ctx.self, static_cast<uint64_t>(token), ctx.actorRosterEpoch,
					static_cast<int>(op), static_cast<float>(value));
			}
			else if (action == "stage.prop" || action == "stage.propGroup")
			{
				std::string key;
				int64_t token = -1;
				int64_t owner = 0;
				bool hidden = false;
				const bool timelineCurrent = ctx.liveViewingConfirmed && ctx.liveTakeoverActive &&
					IntParam(params, "owner", owner) && owner > 0 && static_cast<uint64_t>(owner) == core_.liveOwnerToken;
				if (!ctx.actorPropsEditable || !BoolParam(params, "value", hidden))
					return CmdResult::Err("stale_token", "道具不可编辑或已变化");
				std::vector<const GuiActorProp*> targets;
				const auto add = [&](const std::string& id, int64_t expectedToken) {
					const auto found = std::find_if(ctx.actorProps.begin(), ctx.actorProps.end(), [&](const auto& prop) {
						return (expectedToken < 0 || prop.actorToken == static_cast<uint64_t>(expectedToken)) &&
							prop.controllable && ActorPropKey(prop) == id &&
							(prop.timeline ? timelineCurrent : core_.sceneActorRegistry.Resolve(prop.actorToken, ctx.actorRosterEpoch) != nullptr);
					});
					if (found == ctx.actorProps.end()) return false;
					targets.push_back(&*found);
					return true;
				};
				if (action == "stage.propGroup") {
					const auto* keys = params.Find("keys");
					if (!keys || !keys->IsArray() || keys->Empty() || keys->Size() > ctx.actorProps.size())
						return CmdResult::Err("invalid_params", "道具列表无效");
					for (const auto& id : keys->arrayItems)
						if (!id.IsString() || !add(id.stringValue, -1))
							return CmdResult::Err("stale_token", "道具组已变化，请重新扫描");
				} else if (!IntParam(params, "actorToken", token) || token < 0 ||
					!StringParam(params, "key", key) || !add(key, token))
					return CmdResult::Err("stale_token", "道具不可编辑或已变化");
				for (const auto* prop : targets)
					ctx.fnSetActorPropHidden(ctx.self, prop->actorToken, ctx.actorRosterEpoch, ActorPropKey(*prop).c_str(), hidden);
			}
			else if (action == "actor.hideModel")
			{
				int64_t token = -1;
				bool hidden = false;
				if (!IntParam(params, "actorToken", token) || token <= 0 ||
					!core_.sceneActorRegistry.Resolve(static_cast<uint64_t>(token), ctx.actorRosterEpoch) ||
					!BoolParam(params, "value", hidden))
					return CmdResult::Err("stale_token", "角色已变化，请重新选择");
				ctx.fnSetActorModelHidden(ctx.self, static_cast<uint64_t>(token), ctx.actorRosterEpoch, hidden);
			}
			else if (action == "formation.savePrimary") ctx.fnSaveInitialPosition(ctx.self);
			else if (action == "formation.place")
			{
				int64_t slot = -2;
				Vector3 position;
				double yaw = 0;
				const bool setPosition = params.Find("position") != nullptr;
				const bool setYaw = params.Find("yaw") != nullptr;
				if (!IntParam(params, "slot", slot) || (!setPosition && !setYaw) ||
					(setYaw && (!NumberParam(params, "yaw", yaw) || std::abs(yaw) > 180)) ||
					(setPosition && (!VecParam(params, "position", position) || std::abs(position.x) > 256 ||
						std::abs(position.y) > 256 || std::abs(position.z) > 256)))
					return CmdResult::Err("invalid_params", "站位或朝向超出范围");
				if (slot == -1)
				{
					int64_t token = -1;
					if (!IntParam(params, "actorToken", token) || token <= 0 ||
					!core_.player.controller.targetActor ||
						core_.sceneActorRegistry.Resolve(static_cast<uint64_t>(token), ctx.actorRosterEpoch) != core_.player.controller.targetActor)
						return CmdResult::Err("stale_token", "主角色已变化");
					if (setPosition) core_.QueueInitialPosition(position);
					if (setYaw) core_.QueueInitialYaw(static_cast<float>(yaw));
				}
				else
				{
					int64_t token = -1, generation = -1;
					if (slot < 0 || static_cast<size_t>(slot) >= ctx.ensembleFollowers.size() ||
						!IntParam(params, "actorToken", token) || token <= 0 ||
						!IntParam(params, "generation", generation) || generation <= 0)
						return CmdResult::Err("stale_token", "副角色尚未绑定");
					const auto& follower = ctx.ensembleFollowers[static_cast<size_t>(slot)];
					if (follower.actorToken != static_cast<uint64_t>(token) || follower.bindingGeneration != static_cast<uint64_t>(generation))
						return CmdResult::Err("stale_token", "副角色绑定已变化");
					if (setPosition) ctx.fnSetEnsemblePosition(ctx.self, static_cast<int>(slot), follower.actorToken, ctx.actorRosterEpoch, follower.bindingGeneration, position);
					if (setYaw) ctx.fnSetEnsembleYaw(ctx.self, static_cast<int>(slot), follower.actorToken, ctx.actorRosterEpoch, follower.bindingGeneration, static_cast<float>(yaw));
				}
			}
			else if (action == "formation.reorder")
			{
				int64_t from = -1, to = -1, fromGeneration = 0, toGeneration = -1, revision = -1;
				if (!IntParam(params, "fromSlot", from) || from < 0 || from >= 64 ||
				    !IntParam(params, "toSlot", to) || to < 0 || to >= 64 || from == to ||
				    !IntParam(params, "fromGeneration", fromGeneration) || fromGeneration <= 0 ||
				    !IntParam(params, "toGeneration", toGeneration) || toGeneration < 0 ||
				    !IntParam(params, "revision", revision) || revision < 0 ||
				    static_cast<uint64_t>(revision) != core_.libraryRevision)
					return CmdResult::Err("invalid_params", "角色槽或曲库版本无效");
				const auto& followers = ctx.ensembleFollowers;
				const auto toIndex = static_cast<size_t>(to);
				const auto fromIndex = static_cast<size_t>(from);
				const bool hasTarget = toIndex < followers.size() && followers[toIndex].bindingGeneration != 0;
				if (fromIndex >= followers.size() ||
				    followers[fromIndex].bindingGeneration != static_cast<uint64_t>(fromGeneration) ||
				    (hasTarget ? followers[toIndex].bindingGeneration : 0) != static_cast<uint64_t>(toGeneration))
					return CmdResult::Err("stale_token", "副角色绑定已变化");
				const auto& source = followers[fromIndex];
				const auto& motionSlot = hasTarget ? followers[toIndex] : source;
				GuiCommand cmd{GuiAction::ReorderEnsembleFollowers};
				cmd.stagePresetIndex = static_cast<int>(from);
				cmd.candidateIndex = static_cast<int>(to);
				cmd.actorToken = source.actorToken;
				cmd.actorEpoch = ctx.actorRosterEpoch;
				cmd.sceneSession = core_.injectionSession;
				cmd.libraryRevision = core_.libraryRevision;
				cmd.formationGenerations = {static_cast<uint64_t>(fromGeneration), static_cast<uint64_t>(toGeneration)};
				cmd.key = motionSlot.motionKey;
				cmd.value = motionSlot.offsetSeconds;
				cmd.flag = hasTarget;
				core_.QueueGui(std::move(cmd));
			}
			else if (action == "formation.bind" || action == "formation.swap" || action == "formation.clear")
			{
				int64_t slot = -1, revision = -1;
				if (!IntParam(params, "slot", slot) || slot < 0 || slot >= 64 ||
					!IntParam(params, "revision", revision) || revision < 0 || static_cast<uint64_t>(revision) != core_.libraryRevision)
					return CmdResult::Err("stale_revision", "角色槽或曲库版本无效");
				if (action == "formation.clear") ctx.fnClearEnsembleFollower(ctx.self, static_cast<int>(slot), ctx.actorRosterEpoch);
				else
				{
					int64_t token = -1;
					std::string key;
					double offset = 0;
					if (!IntParam(params, "actorToken", token) || token <= 0 ||
						!core_.sceneActorRegistry.Resolve(static_cast<uint64_t>(token), ctx.actorRosterEpoch) ||
						!StringParam(params, "motionKey", key) || FindPlaylistIndex(core_.motions, key) < 0 ||
						!NumberParam(params, "offsetSeconds", offset) || std::abs(offset) > 120)
						return CmdResult::Err("invalid_params", "请选择有效的副角色、动作和时间偏移");
					GuiCommand cmd{GuiAction::SetEnsembleFollower};
					cmd.candidateIndex = static_cast<int>(slot);
					cmd.actorToken = static_cast<uint64_t>(token);
					cmd.actorEpoch = ctx.actorRosterEpoch;
					cmd.sceneSession = core_.injectionSession;
					cmd.libraryRevision = core_.libraryRevision;
					cmd.key = std::move(key);
					cmd.value = static_cast<float>(offset);
					cmd.flag = action == "formation.swap";
					core_.QueueGui(std::move(cmd));
				}
			}
			else return CmdResult::Err("unknown_method", "未知的本地看板操作");
			return CmdResult::Ok();
		}
