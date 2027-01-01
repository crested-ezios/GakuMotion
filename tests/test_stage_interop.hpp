#pragma once

#include "GakuStageMotionInput.h"
#include "GkGmlClient.hpp"
#include "GkStageCleanup.hpp"

namespace StageInteropHarness
{
	inline std::atomic_bool g_runtimeReady{true};
	inline GakuMotion::injection::OwnerSnapshot g_sceneOwner{
		true, 0x1234, 17, true, GakuMotion::injection::OwnerRole::Photography, false};
	inline bool g_activeSceneVerified = true;
	inline std::string g_verifiedOwnerSceneName = "Photography";
	inline bool sceneAllowed = true;
	inline int activeScene = 17;
	namespace SceneOwnerRuntime { inline std::string cachedActiveScene = "Photography"; }
	namespace StageLoader { inline GakuMotion::StageOrphanLedger orphanedStages; }
	bool ProtectionOnUnityThread() { return true; }
	void RefreshProtectedContext(bool) {}
	namespace StudioRuntime
	{
		struct Context
		{
			GakuMotion::injection::OwnerSnapshot owner;
			int activeScene;
			std::string_view activeName;
			bool allowed;
		};
		Context Current() { return {g_sceneOwner, activeScene, SceneOwnerRuntime::cachedActiveScene, sceneAllowed}; }
	}

#include "plugin/GkPluginStageInterop.inl"

	void Test()
	{
		BeginTest("Stage interop transport when Photography is the active scene");
		auto& player = GakuMotion::Core::Instance().player;
		const auto savedState = player.state;
		const auto savedTime = player.currentTime;
		const auto savedFrames = player.clip.total_frames;
		const auto savedTiming = player.timing.motion;
		player.state = GakuMotion::PlaybackState::Playing;
		player.currentTime = 2.5f;
		player.clip.total_frames = 180;
		player.timing.motion = {2.0f, .5f};
		GakuStageMotionInput sample{};
		Check(StageInterop::ReadMotionInput(&sample) && sample.hasMotion && sample.playing &&
			sample.playbackSeconds == 2.5f && sample.sourceSeconds == 4.0f,
			"the verified owning Photography scene publishes transport and track-adjusted time");
		Check(!sample.photography && !sample.session && !sample.ownerScene && !sample.backgroundScene && !sample.primaryActor,
			"transport-only reports no legacy additive background identity or actor pointer");

		sceneAllowed = false;
		Check(StageInterop::ReadMotionInput(&sample) && !sample.hasMotion && !sample.playing && sample.sourceSeconds == 0.f,
			"protected Photography does not publish transport");
		sceneAllowed = true;
		activeScene = 18;
		Check(StageInterop::ReadMotionInput(&sample) && !sample.hasMotion,
			"a non-owning Photography scene does not publish transport");
		SceneOwnerRuntime::cachedActiveScene = "env_3d_adv_studio-01-00-noon";
		Check(StageInterop::ReadMotionInput(&sample) && sample.photography && sample.session &&
			sample.ownerScene == 17 && sample.backgroundScene == 18 && sample.playing,
			"an active additive background still publishes the legacy scene and transport sample");

		// Camera handoff service contract ("gakumotion.camera-handoff")
		auto& core = GakuMotion::Core::Instance();
		const auto savedCamera = core.camera.settings;
		const bool savedOwned = core.camera.owned;
		const bool savedCapturePending = core.camera.captureRestorePending;
		auto vmdSettings = savedCamera;
		vmdSettings.enabled = true;
		vmdSettings.mode = GakuMotion::CameraMode::Track;
		core.ApplyCameraSettings(vmdSettings, false);
		core.camera.owned = true;
		core.camera.captureRestorePending = false;
		Check(StageInterop::ReadMotionInput(&sample) && sample.trackCamera,
			"trackCamera is reported when VMD camera owns the output");

		Check(GakuMotion::StageCameraHandoff::Request(1) == 1u &&
			GakuMotion::StageCameraHandoff::Requested() && !GakuMotion::StageCameraHandoff::IsReleased(),
			"request(1) marks handoff pending until the main-thread sync releases the camera");
		StageInterop::SyncCameraHandoff(core);
		Check(GakuMotion::StageCameraHandoff::IsReleased() == 1u &&
			!core.camera.settings.enabled && !core.camera.owned,
			"SyncCameraHandoff releases Motion camera and confirms release");
		Check(StageInterop::ReadMotionInput(&sample) && !sample.trackCamera,
			"trackCamera clears after camera handoff completes");

		// Re-enabling Motion camera clears any prior Stage handoff latch.
		core.ApplyCameraSettings(vmdSettings, false);
		Check(!GakuMotion::StageCameraHandoff::Requested() && !GakuMotion::StageCameraHandoff::IsReleased(),
			"re-enabling Motion camera clears pending Stage camera handoff");
		GakuMotion::StageCameraHandoff::Request(1);
		StageInterop::SyncCameraHandoff(core);
		Check(GakuMotion::StageCameraHandoff::Request(0) == 1u &&
			!GakuMotion::StageCameraHandoff::Requested() && !GakuMotion::StageCameraHandoff::IsReleased(),
			"request(0) resets camera handoff state");

		core.camera.settings = savedCamera;
		core.camera.owned = savedOwned;
		core.camera.captureRestorePending = savedCapturePending;
		player.state = savedState;
		player.currentTime = savedTime;
		player.clip.total_frames = savedFrames;
		player.timing.motion = savedTiming;
		SceneOwnerRuntime::cachedActiveScene = "Photography";
		activeScene = 17;

		// GakuStageMotionPose / gakumotion.stage-pose/v1 contract
		BeginTest("Stage interop pose ownership across solo, formation, and playback states");
		static_assert(std::is_trivially_copyable_v<GakuStageMotionPose>);
		static_assert(sizeof(void*) != 8 || sizeof(GakuStageMotionPose) == 88);
		static_assert(offsetof(GakuStageMotionPose, abiVersion) == 0);
		static_assert(offsetof(GakuStageMotionPose, structSize) == 4);
		static_assert(offsetof(GakuStageMotionPose, playbackState) == 8);
		static_assert(offsetof(GakuStageMotionPose, drivingActorCount) == 12);
		static_assert(offsetof(GakuStageMotionPose, ownsActorPose) == 16);
		static_assert(offsetof(GakuStageMotionPose, hasMotion) == 17);
		static_assert(offsetof(GakuStageMotionPose, cameraOwned) == 18);
		static_assert(offsetof(GakuStageMotionPose, trackCamera) == 19);
		static_assert(offsetof(GakuStageMotionPose, ownerScene) == 20);
		static_assert(offsetof(GakuStageMotionPose, drivingActors) == 24);
		static_assert(sizeof(GakuStageMotionPoseV1) == 16);

		Check(!StageInterop::ReadMotionPose(nullptr), "ReadMotionPose rejects null output");
		{
			GakuStageMotionPose notReadyPose{};
			notReadyPose.ownsActorPose = 1u;
			notReadyPose.drivingActorCount = 3u;
			notReadyPose.ownerScene = 99;
			g_runtimeReady.store(false, std::memory_order_release);
			Check(!StageInterop::ReadMotionPose(&notReadyPose) &&
				notReadyPose.abiVersion == kGakuStageMotionPoseVersion &&
				notReadyPose.structSize == sizeof(GakuStageMotionPose) &&
				notReadyPose.playbackState == GAKU_STAGE_MOTION_STOPPED &&
				notReadyPose.ownsActorPose == 0u &&
				notReadyPose.drivingActorCount == 0u &&
				notReadyPose.ownerScene == 0,
				"ReadMotionPose initializes output and fails closed when runtime is not ready");
			g_runtimeReady.store(true, std::memory_order_release);
		}

		const auto savedTarget = player.controller.targetActor;
		const auto savedCanDrive = player.controller.fnCanDriveActor;
		const auto savedActorEntries = core.sceneActorRegistry.Entries();
		const auto savedHostApi = GakuMotion::host::api;

		static void* s_blockedActor = nullptr;
		void* actor1 = reinterpret_cast<void*>(0x2001);
		void* actor2 = reinterpret_cast<void*>(0x2002);
		void* actor3 = reinterpret_cast<void*>(0x2003);
		s_blockedActor = nullptr;

		// PublishMotionInput registers gakumotion.stage-pose/v1 alongside stage-input/v1.
		{
			struct RegisteredPose { bool seen{false}; GakuStageMotionPoseV1 table{}; };
			static RegisteredPose s_regPose;
			static GakuMotion::VisualHandoff::ServiceV1 visual{};
			s_regPose = {};
			GakuMotion::host::api.hostContext = &s_regPose;
			GakuMotion::host::api.registerService = [](void* ctx, const char* name, uint32_t size, const void* table) -> GakuStatus {
				if (name && std::string_view(name) == "gakumotion.visual-handoff" && size == sizeof(visual) && table)
					visual = *static_cast<const GakuMotion::VisualHandoff::ServiceV1*>(table);
				if (ctx && name && std::string_view(name) == kGakuStageMotionPoseService &&
					size == sizeof(GakuStageMotionPoseV1) && table)
				{
					auto* reg = static_cast<RegisteredPose*>(ctx);
					reg->seen = true;
					reg->table = *static_cast<const GakuStageMotionPoseV1*>(table);
				}
				return GAKU_OK;
			};
			Check(StageInterop::PublishMotionInput() == GAKU_OK && s_regPose.seen &&
				s_regPose.table.abiVersion == kGakuStageMotionPoseVersion &&
				s_regPose.table.structSize == sizeof(GakuStageMotionPoseV1) &&
				s_regPose.table.read == StageInterop::ReadMotionPose,
				"PublishMotionInput registers gakumotion.stage-pose/v1");
			Check(visual.abiVersion == 1 && visual.structSize == sizeof(visual) &&
				visual.request && visual.isReleased, "visual handoff ABI v1");
			Check(visual.request(1) && !visual.isReleased(), "request waits for restoration");
			core.restorePhotographyMasks = [] { return false; };
			Check(!StageInterop::SyncBackgroundOwnership(core, false) && !visual.isReleased(),
				"unconfirmed renderer recovery blocks Actors");
			core.restorePhotographyMasks = nullptr;
			core.stageManager.stageLoadRequested = true;
			Check(!StageInterop::SyncBackgroundOwnership(core, false) && !visual.isReleased(),
				"pending stage load blocks handoff");
			core.stageManager.stageLoadRequested = false;
			Check(StageInterop::SyncBackgroundOwnership(core, false) && visual.isReleased() &&
				core.stageManager.ExternalBackgroundOwned(), "Actors receives restored background");
			Check(visual.request(1) && visual.isReleased() && !StageInterop::SyncBackgroundOwnership(core, true),
				"repeated request retains ownership and excludes another writer");
			Check(visual.request(0) && !visual.isReleased() && visual.request(1) && !visual.isReleased(),
				"re-request cannot reuse an acknowledgement");
			Check(visual.request(0) && StageInterop::SyncBackgroundOwnership(core, false) &&
				!core.stageManager.ExternalBackgroundOwned(), "Motion resumes after return");
			GakuMotion::host::api = savedHostApi;
		}

		// Solo mode setup: 1 drivable actor, before any BindActor (bindings.empty()).
		core.PublishSceneActors({{actor1, 201, "hski", "Saki"}});
		player.controller.SetTargetActor(actor1);
		player.controller.fnCanDriveActor = [](void* a) -> bool { return a != nullptr && a != s_blockedActor; };
		player.clip.total_frames = 180;
		core.camera.settings.enabled = true;
		core.camera.settings.mode = GakuMotion::CameraMode::Track;
		core.camera.owned = true;

		GakuStageMotionPose pose{};
		// 1) Stopped with trackCamera ON: ownsActorPose == 0, drivingActorCount == 0
		player.state = GakuMotion::PlaybackState::Stopped;
		player.currentTime = 0.0f;
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.playbackState == GAKU_STAGE_MOTION_STOPPED &&
			pose.hasMotion == 1u &&
			pose.cameraOwned == 1u &&
			pose.trackCamera == 1u &&
			pose.ownerScene == g_sceneOwner.sceneHandle &&
			pose.ownsActorPose == 0u &&
			pose.drivingActorCount == 0u &&
			pose.drivingActors[0] == nullptr,
			"Stopped leaves ownsActorPose=0 and drivingActorCount=0 even when trackCamera=1");

		// 2) Preview@0.0s before first BindActor: ownsActorPose == 1, drivingActorCount == 1
		player.state = GakuMotion::PlaybackState::Preview;
		player.currentTime = 0.0f;
		Check(player.controller.bindings.empty(), "solo actor has not bound yet before first LateUpdate");
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.playbackState == GAKU_STAGE_MOTION_PREVIEW &&
			pose.hasMotion == 1u &&
			pose.ownerScene == g_sceneOwner.sceneHandle &&
			pose.ownsActorPose == 1u &&
			pose.drivingActorCount == 1u &&
			pose.drivingActors[0] == actor1,
			"Preview@0.0s claims solo actor pose immediately before first BindActor");

		// 3) Paused@0.0s (trackCamera OFF)
		core.camera.settings.mode = GakuMotion::CameraMode::Hold;
		player.state = GakuMotion::PlaybackState::Paused;
		player.currentTime = 0.0f;
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.playbackState == GAKU_STAGE_MOTION_PAUSED &&
			pose.cameraOwned == 1u &&
			pose.trackCamera == 0u &&
			pose.ownsActorPose == 1u &&
			pose.drivingActorCount == 1u &&
			pose.drivingActors[0] == actor1,
			"Paused@0.0s with trackCamera=0 owns solo actor pose");

		// 4) Paused@>0.0s (cameraOwned OFF)
		core.camera.owned = false;
		player.state = GakuMotion::PlaybackState::Paused;
		player.currentTime = 1.25f;
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.playbackState == GAKU_STAGE_MOTION_PAUSED &&
			pose.cameraOwned == 0u &&
			pose.trackCamera == 0u &&
			pose.ownsActorPose == 1u &&
			pose.drivingActorCount == 1u &&
			pose.drivingActors[0] == actor1,
			"Paused@>0.0s with cameraOwned=0 owns solo actor pose");

		// 5) Playing with trackCamera ON and OFF
		core.camera.owned = true;
		core.camera.settings.mode = GakuMotion::CameraMode::Track;
		player.state = GakuMotion::PlaybackState::Playing;
		player.currentTime = 2.5f;
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.playbackState == GAKU_STAGE_MOTION_PLAYING &&
			pose.cameraOwned == 1u &&
			pose.trackCamera == 1u &&
			pose.ownsActorPose == 1u &&
			pose.drivingActorCount == 1u &&
			pose.drivingActors[0] == actor1,
			"Playing with trackCamera=1 owns solo actor pose");

		core.camera.settings.mode = GakuMotion::CameraMode::Hold;
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.playbackState == GAKU_STAGE_MOTION_PLAYING &&
			pose.cameraOwned == 1u &&
			pose.trackCamera == 0u &&
			pose.ownsActorPose == 1u &&
			pose.drivingActorCount == 1u &&
			pose.drivingActors[0] == actor1,
			"Playing with trackCamera=0 owns solo actor pose");

		// 6) Non-drivable solo actor -> ownsActorPose == 0
		s_blockedActor = actor1;
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.playbackState == GAKU_STAGE_MOTION_PLAYING &&
			pose.ownsActorPose == 0u &&
			pose.drivingActorCount == 0u,
			"non-drivable solo actor yields ownsActorPose=0");
		s_blockedActor = nullptr;

		// 7) Outside allowed scene -> ownsActorPose == 0, drivingActorCount == 0, ownerScene == 0
		sceneAllowed = false;
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.playbackState == GAKU_STAGE_MOTION_STOPPED &&
			pose.hasMotion == 0u &&
			pose.cameraOwned == 0u &&
			pose.trackCamera == 0u &&
			pose.ownerScene == 0 &&
			pose.ownsActorPose == 0u &&
			pose.drivingActorCount == 0u,
			"outside allowed scene resets pose ownership, ownerScene, and camera flags");
		sceneAllowed = true;
		activeScene = 18;
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.playbackState == GAKU_STAGE_MOTION_STOPPED &&
			pose.ownerScene == 0 &&
			pose.ownsActorPose == 0u &&
			pose.drivingActorCount == 0u,
			"non-owning Photography scene resets pose ownership and ownerScene");
		SceneOwnerRuntime::cachedActiveScene = "env_3d_adv_studio-01-00-noon";
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.playbackState == GAKU_STAGE_MOTION_PLAYING &&
			pose.ownerScene == g_sceneOwner.sceneHandle &&
			pose.ownsActorPose == 1u &&
			pose.drivingActorCount == 1u &&
			pose.drivingActors[0] == actor1,
			"additive env_3d_* background scene reports ownerScene and driving actor");
		SceneOwnerRuntime::cachedActiveScene = "Photography";
		activeScene = 17;

		// 8) 3-idol StageFormation mode
		core.PublishSceneActors({
			{actor1, 201, "hski", "Saki"},
			{actor2, 202, "ttmr", "Temari"},
			{actor3, 203, "fktn", "Kotone"}
		});
		Check(core.formation.active && core.formation.slots.size() >= 3,
			"3-actor PublishSceneActors activates formation");
		for (const auto& slot : core.formation.slots)
		{
			if (!slot.occupied || slot.actorToken == 0) continue;
			auto tr = std::make_unique<GakuMotion::MotionPlayer>();
			tr->controller.CopyRuntimeConfigurationFrom(player.controller);
			tr->clip.total_frames = 180;
			core.formationTracks[slot.actorToken] = std::move(tr);
		}
		player.state = GakuMotion::PlaybackState::Preview;
		player.currentTime = 0.0f;
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.playbackState == GAKU_STAGE_MOTION_PREVIEW &&
			pose.hasMotion == 1u &&
			pose.ownsActorPose == 1u &&
			pose.drivingActorCount == 3u &&
			pose.drivingActors[0] == actor1 &&
			pose.drivingActors[1] == actor2 &&
			pose.drivingActors[2] == actor3,
			"3-idol StageFormation Preview@0.0s reports all 3 driving actors");

		player.state = GakuMotion::PlaybackState::Playing;
		core.camera.owned = true;
		core.camera.settings.mode = GakuMotion::CameraMode::Track;
		s_blockedActor = actor2;
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.playbackState == GAKU_STAGE_MOTION_PLAYING &&
			pose.trackCamera == 1u &&
			pose.ownsActorPose == 1u &&
			pose.drivingActorCount == 2u &&
			pose.drivingActors[0] == actor1 &&
			pose.drivingActors[1] == actor3,
			"3-idol StageFormation filters out non-drivable actor");
		s_blockedActor = nullptr;

		// Slot without track is excluded in formation mode
		core.formationTracks.erase(core.formation.slots[1].actorToken);
		Check(core.HasMotionBinding(core.formation.slots[0].actorToken) &&
			!core.HasMotionBinding(core.formation.slots[1].actorToken) &&
			core.HasMotionBinding(core.formation.slots[2].actorToken), "only the untracked slot may be masked");
		Check(core.ShouldMaskPhotographyActors(true) && !core.ShouldMaskPhotographyActors(false),
			"photography only, enabled by default");
		core.hideUnboundPhotographyActors = false;
		Check(!core.ShouldMaskPhotographyActors(true), "opt-out restores actors");
		core.hideUnboundPhotographyActors = true;
		GakuMotion::VisualHandoff::Request(1);
		Check(!core.ShouldMaskPhotographyActors(true), "Actors request suspends masking");
		GakuMotion::VisualHandoff::Request(0);
		const auto previousPlayback = player.state;
		player.state = GakuMotion::PlaybackState::Stopped;
		Check(!core.ShouldMaskPhotographyActors(true), "stop restores actors");
		player.state = GakuMotion::PlaybackState::Paused;
		Check(core.ShouldMaskPhotographyActors(true), "pause keeps the mask");
		player.state = previousPlayback;
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.ownsActorPose == 1u &&
			pose.drivingActorCount == 2u &&
			pose.drivingActors[0] == actor1 &&
			pose.drivingActors[1] == actor3,
			"3-idol StageFormation reports only slots with tracks");

		player.state = GakuMotion::PlaybackState::Stopped;
		Check(StageInterop::ReadMotionPose(&pose) &&
			pose.playbackState == GAKU_STAGE_MOTION_STOPPED &&
			pose.ownsActorPose == 0u &&
			pose.drivingActorCount == 0u,
			"3-idol StageFormation Stopped clears ownsActorPose and drivingActorCount");

		// Restore Core state cleanly for subsequent test suites
		core.StopAndReleaseFormationTracks(false);
		std::vector<GakuMotion::SceneActorObservation> restoreActors;
		restoreActors.reserve(savedActorEntries.size());
		for (const auto& entry : savedActorEntries) restoreActors.push_back(entry);
		core.PublishSceneActors(restoreActors);
		player.controller.fnCanDriveActor = savedCanDrive;
		player.controller.SetTargetActor(savedTarget);
		core.camera.settings = savedCamera;
		core.camera.owned = savedOwned;
		core.camera.captureRestorePending = savedCapturePending;
		player.state = savedState;
		player.currentTime = savedTime;
		player.clip.total_frames = savedFrames;
		player.timing.motion = savedTiming;
		SceneOwnerRuntime::cachedActiveScene = "Photography";
		activeScene = 17;

		// GakuStagePlacementAnchor / gakustage.placement-anchor/v1 contract + anchor transform
		BeginTest("Stage placement anchor queries and Stage<->Photography transform switching");
		static_assert(std::is_trivially_copyable_v<GakuStagePlacementAnchor>);
		static_assert(sizeof(GakuStagePlacementAnchor) == 56);
		static_assert(offsetof(GakuStagePlacementAnchor, ownerScene) == 12);
		static_assert(offsetof(GakuStagePlacementAnchor, stageRevision) == 16);
		static_assert(offsetof(GakuStagePlacementAnchor, position) == 24);
		static_assert(offsetof(GakuStagePlacementAnchor, rotation) == 36);
		static_assert(offsetof(GakuStagePlacementAnchor, followStage) == 52);
		static_assert(offsetof(GakuStagePlacementAnchor, valid) == 53);
		static_assert(sizeof(GakuStagePlacementAnchorV1) == 16);

		{
			static GakuStagePlacementAnchor s_mockAnchor{};
			static bool s_anchorAvailable = true;
			s_mockAnchor = {
				kGakuStagePlacementAnchorVersion,
				sizeof(GakuStagePlacementAnchor),
				GAKU_STAGE_ANCHOR_STAGE_MARK,
				g_sceneOwner.sceneHandle,
				7u,
				{0.0f, 1.2f, 0.0f},
				{0.0f, 0.0f, 0.0f, 1.0f},
				1u,
				1u,
				{}
			};
			GakuMotion::host::api.queryService = [](void*, const char* name, uint32_t ver, uint32_t sz, void* out) -> GakuStatus {
				if (s_anchorAvailable && name && std::string_view(name) == kGakuStagePlacementAnchorService &&
					ver == kGakuStagePlacementAnchorVersion && sz == sizeof(GakuStagePlacementAnchorV1) && out)
				{
					auto* tbl = static_cast<GakuStagePlacementAnchorV1*>(out);
					*tbl = {
						kGakuStagePlacementAnchorVersion,
						sizeof(GakuStagePlacementAnchorV1),
						[](GakuStagePlacementAnchor* dst) -> bool {
							if (!dst) return false;
							*dst = s_mockAnchor;
							return true;
						}
					};
					return GAKU_OK;
				}
				return GAKU_E_UNAVAILABLE;
			};

			GakuMotion::Vector3 qPos{};
			GakuMotion::Quaternion qRot = GakuMotion::Quaternion::Identity();
			uint64_t qRev = 0;
			Check(StageInterop::ReadStagePlacementAnchor(qPos, qRot, qRev) &&
				std::fabs(qPos.y - 1.2f) < 1e-5f && qRev == 7u &&
				std::fabs(qRot.w - 1.0f) < 1e-5f,
				"ReadStagePlacementAnchor accepts valid active STAGE_MARK anchor in matching ownerScene");

			s_mockAnchor.ownerScene = 999;
			Check(!StageInterop::ReadStagePlacementAnchor(qPos, qRot, qRev),
				"ReadStagePlacementAnchor rejects mismatched ownerScene");
			s_mockAnchor.ownerScene = g_sceneOwner.sceneHandle;

			s_mockAnchor.followStage = 0u;
			Check(!StageInterop::ReadStagePlacementAnchor(qPos, qRot, qRev),
				"ReadStagePlacementAnchor rejects followStage=0 (Photography mode)");
			s_mockAnchor.followStage = 1u;

			s_mockAnchor.mode = GAKU_STAGE_ANCHOR_NONE;
			Check(!StageInterop::ReadStagePlacementAnchor(qPos, qRot, qRev),
				"ReadStagePlacementAnchor rejects GAKU_STAGE_ANCHOR_NONE");
			s_mockAnchor.mode = GAKU_STAGE_ANCHOR_STAGE_MARK;

			s_mockAnchor.rotation[3] = 0.0f;
			Check(!StageInterop::ReadStagePlacementAnchor(qPos, qRot, qRev),
				"ReadStagePlacementAnchor rejects zero quaternion");
			s_mockAnchor.rotation[3] = 1.0f;

			sceneAllowed = false;
			Check(!StageInterop::ReadStagePlacementAnchor(qPos, qRot, qRev),
				"ReadStagePlacementAnchor rejects protected context");
			sceneAllowed = true;

			// Verify ResolveEffectiveStageAnchor + ApplyMotionToBinding without polluting formation offsets
			struct PoseNode { GakuMotion::Vector3 pos; GakuMotion::Quaternion rot; };
			static PoseNode s_actorRoot, s_hips;
			s_actorRoot = {{-0.86f, 0.0f, -2.9f}, GakuMotion::Quaternion::FromEulerDegreesXYZ(0.f, 180.f, 0.f)};
			s_hips = {{0.0f, 0.90f, 0.0f}, GakuMotion::Quaternion::Identity()};

			GakuMotion::MotionClip anchorClip;
			anchorClip.format = GakuMotion::MotionClip::Format::kGkClip;
			anchorClip.version = 4;
			anchorClip.total_frames = 1;
			anchorClip.fps = 30.0f;
			anchorClip.bones.push_back({0, "Hips", false});
			anchorClip.bone_count = 1;
			anchorClip.bone_parents = GakuMotion::BuildBoneParentIndex(anchorClip.bones);
			anchorClip.bone_parent_hids = GakuMotion::BuildBoneParentHids(anchorClip.bones);
			anchorClip.root_positions = {{0.1f, 0.0f, 0.2f}};
			anchorClip.bone_rotations = {GakuMotion::Quaternion::Identity()};

			GakuMotion::IdolController ic;
			ic.fnGetWorldPosition = [](void* v, float* out) {
				const auto* n = static_cast<PoseNode*>(v);
				out[0] = n->pos.x; out[1] = n->pos.y; out[2] = n->pos.z;
			};
			ic.fnGetWorldRotation = [](void* v, float* out) {
				const auto* n = static_cast<PoseNode*>(v);
				out[0] = n->rot.x; out[1] = n->rot.y; out[2] = n->rot.z; out[3] = n->rot.w;
			};
			ic.fnGetLocalRotation = [](void* v, float* out) {
				const auto* n = static_cast<PoseNode*>(v);
				out[0] = n->rot.x; out[1] = n->rot.y; out[2] = n->rot.z; out[3] = n->rot.w;
			};
			ic.fnSetWorldPosition = [](void* v, float x, float y, float z) {
				static_cast<PoseNode*>(v)->pos = {x, y, z};
			};
			ic.fnSetLocalRotation = [](void* v, float x, float y, float z, float w) {
				static_cast<PoseNode*>(v)->rot = {x, y, z, w};
			};
			ic.fnGetTransformParent = [](void* v) -> void* { return v == &s_hips ? &s_actorRoot : nullptr; };
			ic.probeFirstFrameDone = true;
			ic.SetExperimentalWaistSupportEnabled(false);
			ic.auxDriveMode = GakuMotion::kAuxSilence;

			GakuMotion::IdolBoneBinding binding;
			binding.actor = &s_actorRoot;
			binding.actorTransform = &s_actorRoot;
			binding.rootTransform = &s_hips;
			binding.bindPoseCaptured = true;
			binding.defensivelyMuted = true;
			binding.restActorPos = s_actorRoot.pos;
			binding.restActorRot = s_actorRoot.rot;
			binding.restRootPos = {0.0f, 0.90f, 0.0f};
			binding.clipGroundAnchored = false;
			binding.boneTransforms = {&s_hips};
			binding.boneHids = {0};
			binding.restLocals = {GakuMotion::Quaternion::Identity()};
			binding.restRotations = {GakuMotion::Quaternion::Identity()};
			ic.currentBinding = binding;
			ic.bindings[&s_actorRoot] = binding;

			core.formation.active = true;
			core.formation.slots.resize(2);
			core.formation.slots[0].occupied = true;
			core.formation.slots[0].offset = {0.0f, 0.0f, 0.0f};
			core.formation.slots[1].occupied = true;
			core.formation.slots[1].offset = {0.5f, 0.0f, 0.0f};
			core.formationAnchorCaptured = true;
			core.formationAnchorPos = s_actorRoot.pos;
			core.formationAnchorRot = s_actorRoot.rot;

			const auto savedQueryFn = core.fnQueryStagePlacementAnchor;
			core.fnQueryStagePlacementAnchor = &StageInterop::ReadStagePlacementAnchor;
			core.RefreshStagePlacementAnchor();

			GakuMotion::Vector3 effPos{};
			GakuMotion::Quaternion effRot = GakuMotion::Quaternion::Identity();
			Check(core.stagePlacementAnchorActive && core.ResolveEffectiveStageAnchor(effPos, effRot) &&
				std::fabs(effPos.y - 1.2f) < 1e-5f && std::fabs(effPos.z) < 1e-5f,
				"ResolveEffectiveStageAnchor prioritizes active Stage anchor (0,1.2,0) over Photography rest");
			Check(core.formation.slots[0].offset.x == 0.0f && core.formation.slots[0].offset.y == 0.0f &&
				core.formation.slots[1].offset.x == 0.5f && core.formation.slots[1].offset.y == 0.0f,
				"Applying Stage anchor leaves user formation slot offsets unpolluted");

			// Slot 0 facing +Z at Stage anchor (0, 1.2, 0) + local clip root (0.1, 0, 0.2) -> world (0.1, 2.1, 0.2)
			ic.SetReferenceAnchor(effPos, effRot);
			ic.SetInitialPositionOffset(core.formation.slots[1].offset);
			ic.ApplyMotion(anchorClip, 0.0f, &s_actorRoot);
			const auto worldHipsRotStage = (s_actorRoot.rot * s_hips.rot).Normalized();
			Check(std::fabs(s_hips.pos.x - 0.6f) < 1e-4f && std::fabs(s_hips.pos.y - 2.1f) < 1e-4f &&
				std::fabs(s_hips.pos.z - 0.2f) < 1e-4f &&
				std::fabs(std::fabs(worldHipsRotStage.w) - 1.0f) < 1e-4f,
				"ApplyMotionToBinding places Hips on Stage deck (Y=1.2, facing +Z) with local formation offset");

			// Clear Stage anchor -> immediately restores Photography rest (-0.86, 0, -2.9) facing -Z
			s_mockAnchor.followStage = 0u;
			core.RefreshStagePlacementAnchor();
			Check(!core.stagePlacementAnchorActive && core.ResolveEffectiveStageAnchor(effPos, effRot) &&
				std::fabs(effPos.x - (-0.86f)) < 1e-5f && std::fabs(effPos.y) < 1e-5f &&
				std::fabs(effPos.z - (-2.9f)) < 1e-5f,
				"Clearing Stage anchor falls back cleanly to Photography formation anchor");
			ic.SetReferenceAnchor(effPos, effRot);
			ic.ApplyMotion(anchorClip, 0.0f, &s_actorRoot);
			const auto worldHipsRotPhoto = (s_actorRoot.rot * s_hips.rot).Normalized();
			Check(std::fabs(s_hips.pos.x - (-1.46f)) < 1e-4f && std::fabs(s_hips.pos.y - 0.9f) < 1e-4f &&
				std::fabs(s_hips.pos.z - (-3.1f)) < 1e-4f &&
				std::fabs(std::fabs(worldHipsRotPhoto.y) - 1.0f) < 1e-4f,
				"Clearing Stage anchor restores Hips back to Photography position and yaw 180");

			// Verify clipGroundAnchored ignores contaminated horizontal restRootPos under both anchors
			binding.clipGroundAnchored = true;
			binding.groundLift = 0.90f;
			binding.restRootPos = {-0.51f, 0.92f, 1.97f};
			ic.currentBinding = binding;
			ic.bindings[&s_actorRoot] = binding;

			s_mockAnchor.followStage = 1u;
			s_mockAnchor.mode = GAKU_STAGE_ANCHOR_STAGE_MARK;
			core.RefreshStagePlacementAnchor();
			Check(core.stagePlacementAnchorActive && core.ResolveEffectiveStageAnchor(effPos, effRot),
				"Re-enabling Stage anchor reactivates stage_mark anchor");
			ic.SetReferenceAnchor(effPos, effRot);
			ic.ApplyMotion(anchorClip, 0.0f, &s_actorRoot);
			Check(std::fabs(s_hips.pos.x - 0.6f) < 1e-4f && std::fabs(s_hips.pos.y - 2.1f) < 1e-4f &&
				std::fabs(s_hips.pos.z - 0.2f) < 1e-4f,
				"clipGroundAnchored ignores contaminated restRootPos under Stage anchor");

			s_mockAnchor.followStage = 0u;
			core.RefreshStagePlacementAnchor();
			Check(!core.stagePlacementAnchorActive && core.ResolveEffectiveStageAnchor(effPos, effRot),
				"Disabling Stage anchor resolves Photography anchor");
			ic.SetReferenceAnchor(effPos, effRot);
			ic.ApplyMotion(anchorClip, 0.0f, &s_actorRoot);
			Check(std::fabs(s_hips.pos.x - (-1.46f)) < 1e-4f && std::fabs(s_hips.pos.y - 0.9f) < 1e-4f &&
				std::fabs(s_hips.pos.z - (-3.1f)) < 1e-4f,
				"clipGroundAnchored ignores contaminated restRootPos under Photography anchor");

			// Stage restores both photography pivots synchronously on a single Pose claim.
			{
				auto session = std::make_unique<GakuMotion::Core>();
				auto& c = *session;
				static PoseNode other, otherHips;
				other.pos = {7, 2, 4};
				otherHips.pos = {8, 2.4f, 5};
				s_actorRoot.pos = {-2, 1.2f, 3};
				s_hips.pos = {-3, 2.7f, 4};
				c.sceneActorRegistry.Publish({{&s_actorRoot, -11, "first"}, {&other, 22, "second"}});
				c.player.controller.fnGetComponentTransform = [](void* a) { return a; };
				c.player.controller.fnGetBoneTransform = [](void* a, int) -> void* {
					return a == &s_actorRoot ? &s_hips : &otherHips;
				};
				c.player.controller.fnGetWorldPosition = ic.fnGetWorldPosition;
				c.player.state = GakuMotion::PlaybackState::Preview;
				c.fnReleaseStage = [](uint32_t mask) -> uint32_t {
					if (mask & PerformanceHandoff::Pose)
						s_actorRoot.pos = s_hips.pos = other.pos = otherHips.pos = {};
					return mask;
				};
				c.stageManager.SyncExternalBackgroundOwnership(true);
				Check(c.AcquirePerformance() && c.handoffOrigins.size() == 2, "capture whole Stage cast before releasing either actor");
				ic.ClearReferenceAnchor();
				c.SelectHandoffOrigin(ic, &s_actorRoot);
				ic.ApplyMotion(anchorClip, 0, &s_actorRoot);
				Check(std::fabs(s_hips.pos.x + 3) < 1e-4f && std::fabs(s_hips.pos.z - 4) < 1e-4f &&
					std::fabs(s_hips.pos.y - 2.1f) < 1e-4f, "solo inherits rendered XZ and deck Y, not jump height or saved offset");
				auto secondBinding = binding;
				secondBinding.actor = secondBinding.actorTransform = &other;
				secondBinding.rootTransform = &otherHips;
				ic.bindings[&other] = secondBinding;
				ic.SetReferenceAnchor({42,10,7}, GakuMotion::Quaternion::Identity());
				c.SelectHandoffOrigin(ic, &other);
				ic.ApplyMotion(anchorClip, 0, &other);
				Check(std::fabs(otherHips.pos.x-8)<1e-4f && std::fabs(otherHips.pos.z-5)<1e-4f &&
					std::fabs(otherHips.pos.y-2.9f)<1e-4f, "second actor retains independent position under a shared anchor");
				Check(std::fabs(ic.handoffOrigin.cameraTranslation.x + 34.6f) < 1e-4f &&
					std::fabs(ic.handoffOrigin.cameraTranslation.z + 2.2f) < 1e-4f,
					"camera delta includes formation offset and authored starting point");
				auto moving = anchorClip;
				moving.total_frames = 2;
				moving.root_positions.push_back({1.1f, .4f, -.8f});
				moving.bone_rotations.push_back(GakuMotion::Quaternion::Identity());
				ic.SetInitialPositionOffset({.75f,0,0});
				c.player.state = GakuMotion::PlaybackState::Playing;
				c.camera.settings.enabled = true;
				Check(c.AcquirePerformance(), "camera claim retains pose origins");
				for (float time : {1.f, 0.f, 1.f, 1.f}) {
					c.SelectHandoffOrigin(ic, &other);
					ic.ApplyMotion(moving,time,&other);
					Check(std::fabs(otherHips.pos.x-(8.25f+time))<1e-4f && std::fabs(otherHips.pos.z-(5-time))<1e-4f &&
						std::fabs(otherHips.pos.y-(2.9f+.4f*time))<1e-4f, "motion, seek, replay and manual edits remain relative");
				}
				c.player.clip = moving;
				c.player.clip.duration_seconds = 2.f;
				c.player.loop = false;
				c.player.AdvancePerformance(3.f);
				Check(c.player.state == GakuMotion::PlaybackState::Paused && c.player.endHeld &&
					c.AcquirePerformance() && c.handoffOrigins.size() == 2,
					"natural finish keeps the existing Stage pose and camera claim");
				c.SelectHandoffOrigin(ic, &other);
				ic.ApplyMotion(moving, c.player.currentTime, &other);
				Check(std::fabs(otherHips.pos.x - 9.25f) < 1e-4f && std::fabs(otherHips.pos.z - 4.f) < 1e-4f,
					"held last sample keeps the original Stage position and manual edit");
				c.sceneActorRegistry.Publish({{&other, 88, "replacement"}});
				c.SelectHandoffOrigin(ic,&other);
				Check(!ic.HasHandoffOrigin(secondBinding), "same pointer with new instance cannot inherit a previous performer");
				c.StopPerformance();
				Check(c.handoffOrigins.empty(), "stop clears handoff positions");
				c.stageManager.SyncExternalBackgroundOwnership(false);
				c.player.state = GakuMotion::PlaybackState::Paused;
				Check(c.AcquirePerformance() && c.handoffOrigins.empty(), "ordinary photography keeps authored placements");
				c.StopPerformance();
				c.performancePanel.live = c.performancePanel.active = true;
				c.player.state = GakuMotion::PlaybackState::Paused;
				c.fnReleaseStage = [](uint32_t) -> uint32_t { return 0; };
				Check(!c.AcquirePerformance() && c.handoffOrigins.empty(), "denied pose claim discards speculative snapshots");
				c.fnReleaseStage = [](uint32_t mask) { return mask; };
				otherHips.pos.x = NAN;
				Check(c.AcquirePerformance() && c.handoffOrigins.empty(), "invalid live coordinates cannot reach the pose");
				c.StopPerformance();
				otherHips.pos.x = 9;
				c.player.state = GakuMotion::PlaybackState::Paused;
				Check(c.AcquirePerformance() && c.handoffOrigins.size()==1, "native Live uses fresh coordinates on reacquisition");
				c.AbandonScene();
				Check(c.handoffOrigins.empty() && !c.performanceClaim.held, "scene exit drops origins and ownership");
			}

			// Verify BindActor zeroes contaminated horizontal restRootPos (> 0.35m) while preserving small (< 0.35m) offsets
			{
				static PoseNode s_bindActor, s_bindHips;
				GakuMotion::IdolController bindCtrl;
				bindCtrl.fnGetBoneTransform = [](void*, int hid) -> void* { return hid == 0 ? &s_bindHips : nullptr; };
				bindCtrl.fnGetComponentTransform = [](void*) -> void* { return &s_bindActor; };
				bindCtrl.fnGetWorldPosition = [](void* v, float* out) {
					const auto* n = static_cast<PoseNode*>(v);
					out[0] = n->pos.x; out[1] = n->pos.y; out[2] = n->pos.z;
				};
				bindCtrl.fnGetWorldRotation = [](void* v, float* out) {
					const auto* n = static_cast<PoseNode*>(v);
					out[0] = n->rot.x; out[1] = n->rot.y; out[2] = n->rot.z; out[3] = n->rot.w;
				};
				bindCtrl.fnGetLocalRotation = bindCtrl.fnGetWorldRotation;
				bindCtrl.probeFirstFrameDone = true;

				s_bindActor = {{0.0f, 0.0f, 0.0f}, GakuMotion::Quaternion::Identity()};
				s_bindHips = {{-0.51f, 0.92f, 1.97f}, GakuMotion::Quaternion::Identity()};
				bindCtrl.BindActor(&s_bindActor, anchorClip);
				Check(bindCtrl.currentBinding.bindPoseCaptured &&
					std::fabs(bindCtrl.currentBinding.restRootPos.x) < 1e-6f &&
					std::fabs(bindCtrl.currentBinding.restRootPos.z) < 1e-6f &&
					std::fabs(bindCtrl.currentBinding.restRootPos.y - 0.92f) < 1e-5f,
					"BindActor zeroes contaminated horizontal restRootPos (> 0.35m) while preserving Y");

				bindCtrl.OnActorChanged(nullptr);
				s_bindHips = {{0.05f, 0.90f, -0.05f}, GakuMotion::Quaternion::Identity()};
				bindCtrl.BindActor(&s_bindActor, anchorClip);
				Check(bindCtrl.currentBinding.bindPoseCaptured &&
					std::fabs(bindCtrl.currentBinding.restRootPos.x - 0.05f) < 1e-5f &&
					std::fabs(bindCtrl.currentBinding.restRootPos.y - 0.90f) < 1e-5f &&
					std::fabs(bindCtrl.currentBinding.restRootPos.z - (-0.05f)) < 1e-5f,
					"BindActor preserves small (< 0.35m) horizontal restRootPos offsets");
			}

			core.fnQueryStagePlacementAnchor = savedQueryFn;
			core.stagePlacementAnchorActive = false;
			core.stagePlacementAnchorPos = {};
			core.stagePlacementAnchorRot = GakuMotion::Quaternion::Identity();
			core.formationAnchorCaptured = false;
			core.formationAnchorPos = {};
			core.formationAnchorRot = GakuMotion::Quaternion::Identity();
			core.formation = GakuMotion::StageFormation{};
			GakuMotion::host::api = savedHostApi;
		}
		SceneOwnerRuntime::cachedActiveScene = "Photography";
		activeScene = 17;
	}
}
