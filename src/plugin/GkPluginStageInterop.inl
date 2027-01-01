// SPDX-License-Identifier: MIT
namespace StageInterop
{
	GakuMotion::injection::OwnerSnapshot photographyOwner;
	uint64_t photographySession = 0;

	bool OwnsPhotographyBackground()
	{
		const auto& host = GakuMotion::host::api;
		GakuStageSceneOwnershipV1 service{};
		return host.queryService &&
			host.queryService(host.hostContext, kGakuStageSceneOwnershipService,
				kGakuStageSceneOwnershipVersion, sizeof(service), &service) == GAKU_OK &&
			service.abiVersion == kGakuStageSceneOwnershipVersion &&
			service.structSize == sizeof(service) && service.ownsPhotographyBackground &&
			service.ownsPhotographyBackground();
	}

	bool ReadStagePlacementAnchor(GakuMotion::Vector3& outPos, GakuMotion::Quaternion& outRot,
	                              uint64_t& outRevision) noexcept
	{
		if (!ProtectionOnUnityThread() || !g_runtimeReady.load(std::memory_order_acquire)) return false;
		try
		{
			const auto& host = GakuMotion::host::api;
			GakuStagePlacementAnchorV1 service{};
			if (!host.queryService ||
				host.queryService(host.hostContext, kGakuStagePlacementAnchorService,
					kGakuStagePlacementAnchorVersion, sizeof(service), &service) != GAKU_OK ||
				service.abiVersion != kGakuStagePlacementAnchorVersion ||
				service.structSize != sizeof(service) || !service.read)
			{
				return false;
			}
			GakuStagePlacementAnchor anchor{};
			if (!service.read(&anchor) ||
				anchor.abiVersion != kGakuStagePlacementAnchorVersion ||
				anchor.structSize != sizeof(anchor) ||
				anchor.valid != 1u ||
				anchor.followStage != 1u ||
				anchor.mode != GAKU_STAGE_ANCHOR_STAGE_MARK)
			{
				return false;
			}
			const auto photo = StudioRuntime::Current();
			if (!photo.allowed || photo.owner.sceneHandle == 0 ||
				anchor.ownerScene != photo.owner.sceneHandle)
			{
				return false;
			}
			const GakuMotion::Vector3 pos(anchor.position[0], anchor.position[1], anchor.position[2]);
			const GakuMotion::Quaternion rot(anchor.rotation[0], anchor.rotation[1],
				anchor.rotation[2], anchor.rotation[3]);
			const float n2 = GakuMotion::Quaternion::Dot(rot, rot);
			if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z) ||
				!std::isfinite(n2) || !(n2 > 1e-8f))
			{
				return false;
			}
			outPos = pos;
			outRot = rot.Normalized();
			outRevision = anchor.stageRevision;
			return true;
		}
		catch (...)
		{
			return false;
		}
	}

	// The caller holds the Motion state lock and runs on the Unity thread.
	inline void SyncCameraHandoff(GakuMotion::Core& core)
	{
		if (!GakuMotion::StageCameraHandoff::Requested() ||
			GakuMotion::StageCameraHandoff::IsReleased())
			return;
		const bool wasOwned = core.camera.owned;
		const bool wasEnabled = core.camera.settings.enabled;
		if (core.camera.settings.enabled)
		{
			auto next = core.camera.settings;
			next.enabled = false;
			core.ApplyCameraSettings(next, false);
		}
		else if (core.camera.owned || core.camera.captureRestorePending)
		{
			core.camera.Release(true);
		}
		const bool ready = !core.camera.settings.enabled && !core.camera.owned && !core.camera.captureRestorePending;
		if (ready)
		{
			GakuMotion::StageCameraHandoff::released.store(true, std::memory_order_release);
			GakuMotion::host::Info("[GakuMotion][CameraHandoff] requested=1 owned_before=%d enabled_before=%d released=1",
				wasOwned ? 1 : 0, wasEnabled ? 1 : 0);
		}
	}

	// The caller holds the Motion state lock and runs on the Unity thread.
	bool SyncBackgroundOwnership(GakuMotion::Core& core, bool requested)
	{
		namespace visual = GakuMotion::VisualHandoff;
		const bool wasExternal = core.stageManager.ExternalBackgroundOwned();
		auto ticket = visual::state.load();
		if (ticket & visual::Pending)
		{
			// A Stage reader must never return the background to Motion
			// while Actors holds it. Do not grant two writers at once.
			if (ticket & visual::Released) return !requested;
			if (!requested)
			{
				if (core.injectionPolicy.Read().captureDepth != 0 || StageLoader::orphanedStages.Pending() ||
					(core.restorePhotographyMasks && !core.restorePhotographyMasks()) ||
					!core.stageManager.SyncExternalBackgroundOwnership(true)) return false;
				return visual::state.compare_exchange_strong(ticket, ticket | visual::Released);
			}
		}
		if (requested)
		{
			const auto& activeName = SceneOwnerRuntime::cachedActiveScene;
			const bool photography = g_activeSceneVerified && g_verifiedOwnerSceneName == "Photography" &&
				g_sceneOwner.AllowedContext() == GakuMotion::injection::Context::Photography &&
				(activeName == "Photography" || activeName.starts_with("env_3d_"));
			if (!photography || core.injectionPolicy.Read().captureDepth != 0 ||
				StageLoader::orphanedStages.Pending()) return false;
		}
		const bool ready = core.stageManager.SyncExternalBackgroundOwnership(requested);
		if (ready && wasExternal && !requested) core.handoffOrigins.clear();
		if (wasExternal != core.stageManager.ExternalBackgroundOwned())
			GakuMotion::host::Info("[GakuMotion][GakuStage] photography background %s",
				requested ? (ready ? "handed to GakuStage" : "restoration unconfirmed") : "returned to GakuMotion");
		return ready;
	}

	bool ReadMotionInput(GakuStageMotionInput* output) noexcept
	{
		if (!output) return false;
		*output = {};
		if (!ProtectionOnUnityThread() || !g_runtimeReady.load(std::memory_order_acquire)) return false;
		try
		{
			auto& core = GakuMotion::Core::Instance();
			std::lock_guard lock(core.stateMutex);
			SyncCameraHandoff(core);
			const bool requested = OwnsPhotographyBackground();
			RefreshProtectedContext(requested && (!core.stageManager.ExternalBackgroundOwned() ||
				core.stageManager.BackgroundBusyForHandoff()));
			// A direct Stage mount can see the Photography scene active even when
			// Motion cannot supply the legacy additive-background sample below.
			if (!SyncBackgroundOwnership(core, requested)) return false;
			const auto photo = StudioRuntime::Current();
			const bool backgroundActive = photo.activeScene != photo.owner.sceneHandle &&
				photo.activeName.starts_with("env_3d_");
			const bool photographyActive = photo.activeScene == photo.owner.sceneHandle &&
				photo.activeName == "Photography";
			if (photo.allowed && (backgroundActive || photographyActive))
			{
				output->hasMotion = core.player.clip.total_frames != 0;
				output->playing = core.player.state == GakuMotion::PlaybackState::Playing;
				output->trackCamera = core.camera.owned && core.camera.settings.mode == GakuMotion::CameraMode::Track;
				output->playbackSeconds = core.player.currentTime;
				output->sourceSeconds = core.player.MotionSourceTime();
			}
			if (!photo.allowed || !backgroundActive)
			{
				photographyOwner = {};
				return true;
			}
			if (!photographyOwner.SameOwner(photo.owner))
			{
				photographyOwner = photo.owner;
				++photographySession;
			}

			const auto& actors = core.sceneActorRegistry;
			const auto* primary = actors.Find(core.player.controller.targetActor);
			if (!primary && !actors.Entries().empty()) primary = &actors.Entries().front();
			output->session = photographySession;
			output->ownerScene = photo.owner.sceneHandle;
			output->backgroundScene = photo.activeScene;
			output->photography = true;
			output->primaryActor = primary ? primary->actor : nullptr;
			return true;
		}
		catch (...)
		{
			return false;
		}
	}

	bool ReadMotionPose(GakuStageMotionPose* output) noexcept
	{
		if (!output) return false;
		*output = {
			kGakuStageMotionPoseVersion,
			sizeof(GakuStageMotionPose),
			GAKU_STAGE_MOTION_STOPPED,
			0u,
			0u,
			0u,
			0u,
			0u,
			0,
			{}
		};
		if (!ProtectionOnUnityThread() || !g_runtimeReady.load(std::memory_order_acquire)) return false;
		try
		{
			auto& core = GakuMotion::Core::Instance();
			std::lock_guard lock(core.stateMutex);
			SyncCameraHandoff(core);
			const bool requested = OwnsPhotographyBackground();
			RefreshProtectedContext(requested && (!core.stageManager.ExternalBackgroundOwned() ||
				core.stageManager.BackgroundBusyForHandoff()));
			if (!SyncBackgroundOwnership(core, requested)) return false;
			const auto photo = StudioRuntime::Current();
			const bool backgroundActive = photo.activeScene != photo.owner.sceneHandle &&
				photo.activeName.starts_with("env_3d_");
			const bool photographyActive = photo.activeScene == photo.owner.sceneHandle &&
				photo.activeName == "Photography";
			if (!photo.allowed || !(backgroundActive || photographyActive))
			{
				return true;
			}
			output->ownerScene = photo.owner.sceneHandle;

			switch (core.player.state)
			{
			case GakuMotion::PlaybackState::Playing:
				output->playbackState = GAKU_STAGE_MOTION_PLAYING;
				break;
			case GakuMotion::PlaybackState::Paused:
				output->playbackState = GAKU_STAGE_MOTION_PAUSED;
				break;
			case GakuMotion::PlaybackState::Preview:
				output->playbackState = GAKU_STAGE_MOTION_PREVIEW;
				break;
			case GakuMotion::PlaybackState::Stopped:
			default:
				output->playbackState = GAKU_STAGE_MOTION_STOPPED;
				break;
			}

			bool hasFormationTrackWithMotion = false;
			if (core.formation.active)
			{
				for (const auto& slot : core.formation.slots)
				{
					if (!slot.occupied || slot.actorToken == 0) continue;
					const auto trIt = core.formationTracks.find(slot.actorToken);
					if (trIt != core.formationTracks.end() && trIt->second &&
						trIt->second->clip.total_frames != 0)
					{
						hasFormationTrackWithMotion = true;
						break;
					}
				}
			}

			const bool hasMotion = (core.player.clip.total_frames != 0) || hasFormationTrackWithMotion;
			output->hasMotion = hasMotion ? 1u : 0u;
			output->cameraOwned = core.camera.owned ? 1u : 0u;
			output->trackCamera = (core.camera.owned &&
				core.camera.settings.mode == GakuMotion::CameraMode::Track) ? 1u : 0u;

			if (output->playbackState == GAKU_STAGE_MOTION_STOPPED || !hasMotion)
			{
				return true;
			}

			const auto addDrivingActor = [&](void* actor) noexcept
			{
				if (!actor || output->drivingActorCount >= 8u) return;
				for (uint32_t i = 0; i < output->drivingActorCount; ++i)
				{
					if (output->drivingActors[i] == actor) return;
				}
				output->drivingActors[output->drivingActorCount++] = actor;
			};

			if (core.formation.active && !core.formationTracks.empty())
			{
				for (const auto& slot : core.formation.slots)
				{
					if (!slot.occupied || slot.actorToken == 0) continue;
					const auto trIt = core.formationTracks.find(slot.actorToken);
					if (trIt == core.formationTracks.end() || !trIt->second) continue;
					if (trIt->second->clip.total_frames == 0 && core.player.clip.total_frames == 0) continue;
					void* actor = core.sceneActorRegistry.Resolve(slot.actorToken, core.formation.actorEpoch);
					if (!actor) continue;
					if (!core.player.controller.CanDriveActor(actor) ||
						!trIt->second->controller.CanDriveActor(actor))
					{
						continue;
					}
					addDrivingActor(actor);
				}
			}
			else
			{
				void* target = core.player.controller.targetActor;
				if (target &&
					(core.sceneActorRegistry.Entries().empty() || core.sceneActorRegistry.Find(target) != nullptr) &&
					core.player.controller.CanDriveActor(target))
				{
					addDrivingActor(target);
				}
				else if (target == nullptr)
				{
					const auto drivable = core.CollectDrivableSceneActors();
					if (!drivable.empty())
					{
						addDrivingActor(drivable.front().actor);
					}
				}
			}

			output->ownsActorPose = output->drivingActorCount > 0u ? 1u : 0u;
			return true;
		}
		catch (...)
		{
			return false;
		}
	}

	uint32_t ReleaseStage(uint32_t mask)
	{
		using namespace PerformanceHandoff;
		if (!ProtectionOnUnityThread()) return 0;
		Service peer{};
		return Query(GakuMotion::host::api, Stage, peer) ? peer.release(mask) : mask;
	}

	uint32_t ReleaseMotion(uint32_t mask) noexcept
	{
		using namespace PerformanceHandoff;
		if (!Valid(mask) || !ProtectionOnUnityThread() || !g_runtimeReady.load()) return 0;
		try {
			auto& core = GakuMotion::Core::Instance();
			std::unique_lock lock(core.stateMutex, std::try_to_lock);
			if (!lock) return 0;
			core.performanceClaim.held &= ~mask;
			if ((mask & Pose) && core.player.state != GakuMotion::PlaybackState::Stopped)
				core.StopPerformance();
			if (mask & Camera) {
				// With no running clip the camera cannot tick. Keep the preference
				// for the next explicit playback. Camera-only transfers leave pose running.
				if (core.player.state != GakuMotion::PlaybackState::Stopped && core.camera.settings.enabled) {
					auto next = core.camera.settings;
					next.enabled = false;
					core.ApplyCameraSettings(next, false);
				}
				if (core.camera.owned || core.camera.captureRestorePending) core.camera.Release(true);
				if (core.camera.owned || core.camera.captureRestorePending) mask &= ~Camera;
			}
			GakuMotion::host::Info("[GakuMotion][PerformanceHandoff] released=%u", mask);
			return mask;
		} catch (...) { return 0; }
	}

	GakuStatus PublishMotionInput()
	{
		const auto& host = GakuMotion::host::api;
		const PerformanceHandoff::Service handoff{1, sizeof(PerformanceHandoff::Service), ReleaseMotion};
		const auto status = host.registerService(host.hostContext, PerformanceHandoff::Motion, sizeof(handoff), &handoff);
		if (status != GAKU_OK) GakuMotion::host::Warn("[GakuMotion] performance handoff unavailable (%d)", status);
		const GakuStageMotionInputV1 service{
			kGakuStageMotionInputVersion, sizeof(GakuStageMotionInputV1), ReadMotionInput
		};
		const auto inputStatus = host.registerService(
			host.hostContext, kGakuStageMotionInputService, sizeof(service), &service);
		if (inputStatus != GAKU_OK) return inputStatus;
		const GakuStageMotionPoseV1 poseService{
			kGakuStageMotionPoseVersion, sizeof(GakuStageMotionPoseV1), ReadMotionPose
		};
		const auto poseStatus = host.registerService(
			host.hostContext, kGakuStageMotionPoseService, sizeof(poseService), &poseService);
		if (poseStatus != GAKU_OK) return poseStatus;
		const GakuMotion::VisualHandoff::ServiceV1 visuals{
			1u, sizeof(GakuMotion::VisualHandoff::ServiceV1),
			GakuMotion::VisualHandoff::Request, GakuMotion::VisualHandoff::IsReleased
		};
		const auto visualStatus = host.registerService(
			host.hostContext, GakuMotion::VisualHandoff::ServiceName, sizeof(visuals), &visuals);
		if (visualStatus != GAKU_OK)
			GakuMotion::host::Warn("[GakuMotion] visual handoff unavailable: %d", visualStatus);
		const GakuMotion::CameraHandoffServiceV1 cameraHandoff{
			GakuMotion::kCameraHandoffVersion, sizeof(GakuMotion::CameraHandoffServiceV1),
			GakuMotion::StageCameraHandoff::Request, GakuMotion::StageCameraHandoff::IsReleased
		};
		return host.registerService(
			host.hostContext, GakuMotion::kCameraHandoffService, sizeof(cameraHandoff), &cameraHandoff);
	}
}
