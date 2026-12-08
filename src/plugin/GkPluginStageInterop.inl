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
	bool SyncBackgroundOwnership(GakuMotion::Core& core)
	{
		const bool requested = OwnsPhotographyBackground();
		const bool wasExternal = core.stageManager.ExternalBackgroundOwned();
		if (requested && !wasExternal && StageLoader::orphanedStages.Pending())
			return false;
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
			RefreshProtectedContext();
			auto& core = GakuMotion::Core::Instance();
			std::lock_guard lock(core.stateMutex);
			const auto photo = StudioRuntime::Current();
			const bool admitted = photo.allowed && photo.activeScene != photo.owner.sceneHandle &&
				photo.activeName.starts_with("env_3d_");
			if (!admitted)
			{
				photographyOwner = {};
				return true;
			}
			// Stage calls this before hiding the native background, regardless of
			// the relative order of the plugins' frame callbacks.
			if (!SyncBackgroundOwnership(core)) return false;
			if (!photographyOwner.SameOwner(photo.owner))
			{
				photographyOwner = photo.owner;
				++photographySession;
			}

			const auto& actors = core.sceneActorRegistry;
			const auto* primary = actors.Find(core.player.controller.targetActor);
			if (!primary && !actors.Entries().empty()) primary = &actors.Entries().front();
			*output = {
				photographySession, photo.owner.sceneHandle, photo.activeScene, true,
				core.player.clip.total_frames != 0,
				core.player.state == GakuMotion::PlaybackState::Playing,
				core.camera.owned && core.camera.settings.mode == GakuMotion::CameraMode::Track,
				core.player.currentTime, core.player.MotionSourceTime(), primary ? primary->actor : nullptr
			};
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
		return host.registerService(host.hostContext, kGakuStageMotionInputService, sizeof(service), &service);
	}
}
