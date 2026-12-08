#include "GakuStageMotionInput.h"

static bool IsStagePhotography()
{
    return g_activeSceneVerified && g_verifiedOwnerSceneName == "Photography" &&
        g_sceneOwner.AllowedContext() == GakuMotion::injection::Context::Photography &&
        (g_verifiedActiveSceneHandle == g_sceneOwner.sceneHandle ||
            SceneOwnerRuntime::cachedActiveScene.starts_with("env_3d_"));
}

static bool ReadStageMotionInput(GakuStageMotionInput* output)
{
    if (!output || !ProtectionOnUnityThread()) return false;
    auto& core = GakuMotion::Core::Instance();
    std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
    const bool photography = IsStagePhotography() && !GakuMotion::visual_handoff::Requested();
    void* actor = core.player.controller.targetActor;
    if (!actor && !core.sceneActorRegistry.Entries().empty())
        actor = core.sceneActorRegistry.Entries().front().actor;
    *output = {
        core.injectionSession, g_sceneOwner.sceneHandle,
        photography && g_verifiedActiveSceneHandle != g_sceneOwner.sceneHandle ? g_verifiedActiveSceneHandle : 0,
        photography, core.player.clip.total_frames != 0,
        core.player.state == GakuMotion::PlaybackState::Playing,
        core.camera.owned && core.camera.settings.mode == GakuMotion::CameraMode::Track,
        core.player.currentTime,
        core.player.meniSourceMotion ? core.player.AppliedMotionSourceTime() : core.player.currentTime,
        actor,
    };
    return true;
}

static bool StageOwnsPhotographyBackground()
{
    const auto& host = GakuMotion::host::api;
    GakuStageSceneOwnershipV1 service{};
    return host.queryService && host.queryService(host.hostContext, kGakuStageSceneOwnershipService, 1,
        sizeof(service), &service) == GAKU_OK && service.ownsPhotographyBackground &&
        service.ownsPhotographyBackground();
}

static const GakuMotion::MotionPlayer* FindStageActorPlayer(GakuMotion::Core& core, void* actor)
{
    if (core.player.controller.targetActor == actor) return &core.player;
    for (const auto& follower : core.ensemble.Followers())
        if (follower.active && follower.player && follower.player->controller.targetActor == actor)
            return follower.player.get();
    return nullptr;
}

static bool ReadStageBoneWorldPose(void* actor, int32_t bone, GakuStageRigPose* output)
{
    if (!output || !actor || bone < 0 || bone > 54 || !ProtectionOnUnityThread() ||
        !g_getWorldPosNative || !g_getWorldRotNative) return false;
    auto& core = GakuMotion::Core::Instance();
    std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
    const auto* player = FindStageActorPlayer(core, actor);
    if (!player) return false;
    const auto getBone = player->controller.fnGetBoneTransform;
    void* transform = getBone ? getBone(actor, bone) : nullptr;
    if (!transform) return false;
    const auto p = g_getWorldPosNative(transform);
    const auto q = g_getWorldRotNative(transform);
    *output = {{p.x, p.y, p.z}, {q.x, q.y, q.z, q.w}};
    return true;
}

static bool ReadStageSourceHandAttachment(void* actor, bool left, float seconds, GakuStageRigPose* output)
{
    if (!output || !actor || !std::isfinite(seconds) || seconds < 0.0f || !ProtectionOnUnityThread()) return false;
    auto& core = GakuMotion::Core::Instance();
    std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
    const auto* player = FindStageActorPlayer(core, actor);
    if (!player) return false;
    const auto& track = player->sourceHandAttachments[left ? 0 : 1];
    if (track.empty()) return false;
    const auto key = GakuMotion::source_vmd::Sample(track, seconds * 30.0f);
    *output = {{key.position.x, key.position.y, key.position.z},
               {key.rotation.x, key.rotation.y, key.rotation.z, key.rotation.w}};
    return true;
}

static GakuStatus PublishStageMotionInput()
{
    const auto& host = GakuMotion::host::api;
    const GakuStageMotionInputV1 service{
        kGakuStageMotionInputVersion, sizeof(GakuStageMotionInputV1), ReadStageMotionInput};
    const auto status = host.registerService(host.hostContext, kGakuStageMotionInputService, sizeof(service), &service);
    if (status != GAKU_OK) return status;
    const GakuStageMotionRigV1 rig{1, sizeof(GakuStageMotionRigV1),
        ReadStageBoneWorldPose, ReadStageSourceHandAttachment};
    return host.registerService(host.hostContext, kGakuStageMotionRigService, sizeof(rig), &rig);
}

static GakuStatus PublishActorReleaseApi()
{
	const GakuMotionActorReleaseServiceV1 service{GAKU_MOTION_ACTOR_RELEASE_VERSION, sizeof(service),
		[](int32_t sceneHandle, int32_t actorInstanceId, uint32_t flags) -> GakuStatus {
			try
			{
				if (sceneHandle == 0 || actorInstanceId == 0 || flags != 0) return GAKU_E_INVALID_ARGUMENT;
				if (!ProtectionOnUnityThread()) return GAKU_E_CONFLICT;
				if (!g_pluginInitialized || !g_runtimeReady.load(std::memory_order_acquire))
					return GAKU_E_UNAVAILABLE;
				auto& core = GakuMotion::Core::Instance();
				std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
				if (!g_sceneOwner.Valid() || g_sceneOwner.sceneHandle != sceneHandle) return GAKU_OK;
				if (core.player.state == GakuMotion::PlaybackState::Playing) return GAKU_E_CONFLICT;

				const bool released = core.ReleaseActorByInstanceId(actorInstanceId, true,
					[&](void* actor, uint64_t token) -> bool
					{
						if (!ReleaseActorSecondaryPhysics(core, actor, token, /*departed=*/false))
							return false;
						HelperEraseActorAnimatorCache(actor);
						return true;
					});
				if (!released)
				{
					core.ensembleRestoreUnconfirmed = true;
					core.ensembleNotice = "销毁或换模前未能确认角色绑定已释放；请停止播放后重试";
					MotionLogWarn("[GakuMotion][ActorRelease] failed to release scene=%d instance=%d",
						sceneHandle, actorInstanceId);
					return GAKU_E_INTERNAL;
				}
				MotionLogInfo("[GakuMotion][ActorRelease] released scene=%d instance=%d (remaining=%zu state=%d)",
					sceneHandle, actorInstanceId, core.sceneActorRegistry.Entries().size(),
					static_cast<int>(core.player.state));
				return GAKU_OK;
			}
			catch (const std::exception& e)
			{
				MotionLogError("[GakuMotion][ActorRelease] exception: %s", e.what());
				return GAKU_E_INTERNAL;
			}
			catch (...)
			{
				MotionLogError("[GakuMotion][ActorRelease] unknown exception");
				return GAKU_E_INTERNAL;
			}
		}};
	return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext,
		GAKU_MOTION_ACTOR_RELEASE_SERVICE, sizeof(service), &service);
}
