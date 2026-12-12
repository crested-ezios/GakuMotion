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
		const bool wasExternal = core.stageManager.ExternalBackgroundOwned();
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

	GakuStatus PublishMotionInput()
	{
		const auto& host = GakuMotion::host::api;
		const GakuStageMotionInputV1 service{
			kGakuStageMotionInputVersion, sizeof(GakuStageMotionInputV1), ReadMotionInput
		};
		const auto inputStatus = host.registerService(
			host.hostContext, kGakuStageMotionInputService, sizeof(service), &service);
		if (inputStatus != GAKU_OK) return inputStatus;
		const GakuMotion::CameraHandoffServiceV1 cameraHandoff{
			GakuMotion::kCameraHandoffVersion, sizeof(GakuMotion::CameraHandoffServiceV1),
			GakuMotion::StageCameraHandoff::Request, GakuMotion::StageCameraHandoff::IsReleased
		};
		return host.registerService(
			host.hostContext, GakuMotion::kCameraHandoffService, sizeof(cameraHandoff), &cameraHandoff);
	}
}
