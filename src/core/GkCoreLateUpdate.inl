namespace GakuMotion
{
	inline void Core::OnLateUpdate(void* actor, void* animator, void* playableDirector, float deltaTime, bool advanceClock, float cameraDeltaTime, uint64_t physicalFrame)
	{
		currentActor = actor;

		// 在 Unity 主线程安全执行由 GUI 线程发出的所有控制指令
		if (advanceClock)
		{
			ProcessPendingGuiCommands();
		}

		// 1. 配置轮询（低频，内部自带时间累加；无变化时几乎零开销）
		if (advanceClock && config.Poll(deltaTime))
		{
			if (!config.lastChangeLog.empty())
			{
				LogInfo("[GakuMotion][Config] " + config.lastChangeLog);
			}
			if (!config.lastError.empty())
			{
				LogWarn("[GakuMotion][Config] " + config.lastError);
			}
			ApplyDeclarativeConfig();
			ConsumeConfigCommands();
		}

		if (!InjectionAllowed())
		{
			if (experimentalSoleIk.enabled) ClearSoleIk();
			config.ClearCommands();
			return;
		}
		if (!AcquirePerformance()) return;

		if (captureRun_.offlineClock && advanceClock)
		{
			// More Unity frames than accepted samples would integrate native
			// springs twice for a single pose. Do not silently encode that run.
			if (captureRun_.actorFrameSeen && (!physicalFrame || physicalFrame != captureRun_.physicalFrame))
			{
				captureRun_.discontinuity = true;
				player.lastStepDeltaSeconds = 0;
				return;
			}
			captureRun_.actorFrameSeen = true;
			captureRun_.physicalFrame = physicalFrame;
		}

		// A multi-actor scene can still use the single-player path until secondary tracks load.
		const auto resolveCameraAnchor = [&](CameraStageAnchor& anchor, float& yaw, bool primaryAvailable) {
			if (!formation.active || !ResolveEffectiveStageAnchor(anchor.origin, anchor.rotation)) return false;
			anchor.valid = true;
			yaw = 0.f;
			if (camera.settings.followPlacementYaw && primaryAvailable)
			{
				const auto& primary = formation.slots.front();
				anchor.origin = anchor.origin + anchor.rotation.Rotate(primary.offset);
				yaw = primary.yawDegrees;
			}
			return true;
		};
		if (player.state != PlaybackState::Stopped && !PrepareInjection())
		{
			if (experimentalSoleIk.enabled) ClearSoleIk();
			return;
		}

		if (experimentalSoleIk.enabled && !SoleIkReady()) ClearSoleIk();

		// 2. 骨骼覆盖集合始终指向最新合成结果，并刷新主锚点世界姿态
		RefreshFormationAnchorPose();
		RefreshStagePlacementAnchor();
		if (!formation.active || formationTracks.empty()) player.controller.SetBoneOverrides(&effectiveOverrides);

		// 3. 姿态灌入（仅新物理帧首个 Actor 推进全局时钟，同帧其余 Actor 仅应用姿态）
		// Marker proves that this callback wrote each Foot's original motion.
		// No historical delta/cache is retained, so pause/seek cannot integrate it.
		auto* actorPlayer = PlayerForActor(actor);
		auto& actorController = actorPlayer ? actorPlayer->controller : player.controller;
		actorController.footPoseWriteStamp.actor = nullptr;
		actorController.footPoseWriteStamp.mask = 0;
		actorController.footPoseWriteStamp.transforms = {};
		actorController.eyePoseWriteStamp.actor = nullptr;
		actorController.eyePoseWriteStamp.mask = 0;
		actorController.eyePoseWriteStamp.transforms = {};

		// A finished track without a successor still needs this frame's pose
		// and camera writes. Only an explicit Stop releases the performance.
		const auto advancePlaylist = [&]() {
			if (!player.finished) return false;
			player.finished = false;
			const int next = playlist.Next(motions, currentMotionIndex);
			if (next >= 0)
			{
				SelectMotionByIndex(next, true, false, /*keepAutoHide=*/true);
				return true;
			}
			SyncFormationTracksToPlayer();
			NotifyMotionPlaying(false);
			return false;
		};

		if (formation.active && !formationTracks.empty())
		{
			const bool isNewFrame = advanceClock && (!physicalFrame || formationLastFrame != physicalFrame);
			if (isNewFrame)
			{
				formationLastFrame = physicalFrame;
				formationCameraFrame = physicalFrame;
				formationFrameWrittenActors.clear();
				formationCameraTicked = false;
				player.AdvancePerformance(deltaTime);
				if (advancePlaylist()) return;
			}

			const int slotIdx = SlotIndexForActor(actor);
			if (slotIdx >= 0 && actorPlayer && actorPlayer != &player)
			{
				const auto& slot = formation.slots[static_cast<size_t>(slotIdx)];
				actorController.CopyRuntimeConfigurationFrom(player.controller);
				Vector3 effAnchorPos{};
				Quaternion effAnchorRot = Quaternion::Identity();
				if (ResolveEffectiveStageAnchor(effAnchorPos, effAnchorRot))
				{
					actorController.SetReferenceAnchor(effAnchorPos, effAnchorRot);
				}
				else
				{
					actorController.ClearReferenceAnchor();
				}
				actorController.SetInitialPositionOffset(slot.offset);
				actorController.SetPlacementYawDegrees(slot.yawDegrees);
				ApplyActorRestBaseline(slot.actorToken, slot.actorInstanceId, actorController, actor);
				if (const auto custIt = actorCustomizations.find(slot.actorToken); custIt != actorCustomizations.end())
				{
					actorController.facialWeights = custIt->second.facialWeights;
					actorController.SetBoneOverrides(&custIt->second.effectiveOverrides);
				}
				SelectHandoffOrigin(actorController, actor);
				actorPlayer->SampleAtPerformanceTime(player.currentTime, player.state, player.scrubbing,
				                                     actor, animator, playableDirector);
				CaptureActorRestBaseline(slot.actorToken, slot.actorInstanceId, actorController, actor);
				if (player.state != PlaybackState::Stopped)
				{
					formationFrameWrittenActors.insert(actor);
				}
				if (slotIdx == formation.selectedSlotIndex || (formation.selectedSlotIndex < 0 && slotIdx == 0))
				{
					currentActorBoundBones = actorController.currentBinding.boundBoneCount;
					currentActorTotalBones = actorController.currentBinding.boneTransforms.size();
				}
			}
			if (isNewFrame && player.state != PlaybackState::Stopped)
			{
				++player.evaluatedFrameSerial;
				if (player.state == PlaybackState::Playing &&
					player.clockConfig.runMode == performance::PlaybackRunMode::ForRecording &&
					player.recordingLeaseId == 0 &&
					player.clockConfig.source != performance::ClockSource::External &&
					player.gateRecordingByRenderComplete)
				{
					player.waitingForRenderComplete = true;
				}
			}
			ObserveSoles(actor);
			WriteRequestedSolePitchSnapshot(actor);
			camera.RetryPendingHandoffRelease();

			if (player.state == PlaybackState::Stopped)
			{
				camera.ReleaseIfOwned();
			}
			else
			{
				std::vector<void*> allActiveActors;
				allActiveActors.reserve(formation.slots.size());
				for (const auto& s : formation.slots)
				{
					// Only loaded tracks can contribute a pose to this frame.
                    if (!s.occupied || !HasMotionBinding(s.actorToken)) continue;
					void* resolved = sceneActorRegistry.Resolve(s.actorToken, formation.actorEpoch);
					if (resolved &&
						(!player.controller.fnCanDriveActor || player.controller.fnCanDriveActor(resolved)) &&
						(!fnEnsembleActorEligible || fnEnsembleActorEligible(resolved)))
					{
						allActiveActors.push_back(resolved);
					}
				}
				if (!formationCameraTicked && !allActiveActors.empty() &&
					std::all_of(allActiveActors.begin(), allActiveActors.end(),
                        [&](void* target) { return formationFrameWrittenActors.contains(target); }))
				{
					formationCameraTicked = true;
					std::vector<void*> camTargets;
					if (camera.settings.followSlotIndex == -1)
					{
						camTargets = allActiveActors;
					}
					else
					{
						void* specific = nullptr;
						if (HasSlot(camera.settings.followSlotIndex))
						{
							const auto& targetSlot = formation.slots[static_cast<size_t>(camera.settings.followSlotIndex)];
							if (targetSlot.occupied && targetSlot.actorToken != 0)
							{
								specific = sceneActorRegistry.Resolve(targetSlot.actorToken, formation.actorEpoch);
							}
						}
						if (specific && std::find(allActiveActors.begin(), allActiveActors.end(), specific) != allActiveActors.end() &&
                            (!camera.fnAlive || camera.fnAlive(specific)))
						{
							camTargets.push_back(specific);
						}
						else
						{
							for (void* fallbackActor : allActiveActors)
							{
								if (!camera.fnAlive || camera.fnAlive(fallbackActor))
								{
									camTargets.push_back(fallbackActor);
									break;
								}
							}
						}
					}
					camera.LoadTrack(player.currentMotionDir, player.clip);
					player.cameraSourceDuration = camera.track.frames.empty() ? 0.0f :
						static_cast<float>(camera.track.frames.size()) / camera.track.fps;
					void* slot0Actor = (!formation.slots.empty() && formation.slots[0].occupied && formation.slots[0].actorToken != 0)
						? sceneActorRegistry.Resolve(formation.slots[0].actorToken, formation.actorEpoch)
						: nullptr;
					void* anchorPtr = (slot0Actor && (!player.controller.fnCanDriveActor || player.controller.fnCanDriveActor(slot0Actor)))
						? slot0Actor
						: (formationAnchorActor ? formationAnchorActor
						                        : (!allActiveActors.empty() ? allActiveActors.front() : actor));
					CameraStageAnchor stageAnchor{};
					float placementYawDegrees = player.controller.placementYawDegrees;
					const auto* cameraPlayer = PlayerForActor(anchorPtr);
					if (!resolveCameraAnchor(stageAnchor, placementYawDegrees, anchorPtr && anchorPtr == slot0Actor) && cameraPlayer)
						placementYawDegrees = cameraPlayer->controller.placementYawDegrees;
					camera.TickMulti(
						player.state == PlaybackState::Playing || player.state == PlaybackState::Paused ||
						player.state == PlaybackState::Preview,
						player.CameraSourceTime(),
						cameraDeltaTime >= 0.0f ? cameraDeltaTime : deltaTime,
						camTargets, anchorPtr, physicalFrame, placementYawDegrees,
						stageAnchor.valid ? &stageAnchor : nullptr,
						cameraPlayer && cameraPlayer->controller.handoffOrigin.actor == anchorPtr
							? cameraPlayer->controller.handoffOrigin.cameraTranslation : Vector3{});
				}
			}
			return;
		}

		if (stagePlacementAnchorActive)
		{
			player.controller.SetReferenceAnchor(stagePlacementAnchorPos, stagePlacementAnchorRot);
		}
		else
		{
			player.controller.ClearReferenceAnchor();
		}
		if (const auto* entry = sceneActorRegistry.Find(actor))
		{
			ApplyActorRestBaseline(entry->token, entry->instanceId, player.controller, actor);
		}
		else
		{
			player.controller.restBaseline.reset();
		}
		const auto priorFootPoseSerial = player.controller.footPoseWriteStamp.serial;
		SelectHandoffOrigin(player.controller, actor);
		player.Tick(deltaTime, actor, animator, playableDirector, advanceClock);
		if (const auto* entry = sceneActorRegistry.Find(actor))
		{
			CaptureActorRestBaseline(entry->token, entry->instanceId, player.controller, actor);
		}
		ObserveSoles(actor); // Read-only Unity queries, on the same main-thread frame.
		if (experimentalSoleIk.enabled) ApplyExperimentalSoleIk(actor, priorFootPoseSerial);
		else ApplyExperimentalSolePitch(actor); // Opt-in demo, separate from #078 evidence.
		WriteRequestedSolePitchSnapshot(actor);
		if (advanceClock && advancePlaylist()) return;

		// A stable target prevents multiple actors from fighting over one camera.
		void* cameraActor = player.controller.targetActor;
		if (cameraActor && camera.fnAlive && !camera.fnAlive(cameraActor)) cameraActor = nullptr;
		if (!cameraActor)
		{
			for (void* candidate : sceneActors)
			{
				if (!camera.fnAlive || camera.fnAlive(candidate))
				{
					cameraActor = candidate;
					break;
				}
			}
		}
		if (!cameraActor) cameraActor = actor;
		camera.RetryPendingHandoffRelease();
		if (player.state == PlaybackState::Stopped) camera.ReleaseIfOwned();
		else if (actor == cameraActor)
		{
			camera.LoadTrack(player.currentMotionDir, player.clip);
			player.cameraSourceDuration = camera.track.frames.empty() ? 0.0f :
				static_cast<float>(camera.track.frames.size()) / camera.track.fps;
			CameraStageAnchor soloStageAnchor{};
			float cameraYaw = player.controller.placementYawDegrees;
			const bool hasPrimary = !formation.slots.empty() && formation.slots.front().occupied;
			if (!resolveCameraAnchor(soloStageAnchor, cameraYaw, hasPrimary) && stagePlacementAnchorActive)
			{
				soloStageAnchor.valid = true;
				soloStageAnchor.origin = stagePlacementAnchorPos +
					stagePlacementAnchorRot.Rotate(player.controller.initialPositionOffset);
				soloStageAnchor.rotation = stagePlacementAnchorRot;
			}
			camera.Tick(player.state == PlaybackState::Playing || player.state == PlaybackState::Paused || player.state == PlaybackState::Preview,
			            player.CameraSourceTime(), cameraDeltaTime >= 0.0f ? cameraDeltaTime : deltaTime,
			            actor, physicalFrame, cameraYaw,
			            soloStageAnchor.valid ? &soloStageAnchor : nullptr, player.controller.handoffOrigin.cameraTranslation);
		}

		// 4. 角色状态快照（供面板/日志）
		currentActorBoundBones = player.controller.currentBinding.boundBoneCount;
		currentActorTotalBones = player.controller.currentBinding.boneTransforms.size();
	}

	inline void Core::OnLookAtUpdate(void* lookAtController, void* cameraTransform)
	{
		if (!InjectionAllowed() || player.state == PlaybackState::Stopped || !AcquirePerformance() || !PrepareInjection()) return;
		lookAt.Update(lookAtController, cameraTransform);
	}
} // namespace GakuMotion
