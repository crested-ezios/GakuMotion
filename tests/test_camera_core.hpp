#pragma once

static void TestCameraCoreWorkflow(const std::string& repoRoot)
{
	using namespace GakuMotion;
	g_current = "camera ordered GUI/save/import integration";
	Core core;
	core.configRoot = repoRoot + "/build/tests/camera-core";
	CameraSettings settings = core.camera.settings;
	settings.mode = CameraMode::Follow;
	settings.limitToScene = true;
	settings.boundsMin = {-2, 0, -3};
	settings.boundsMax = {2, 4, 3};
	settings.followOffset = {0, .7f, 2.5f};
	settings.vmdOffset = {0.1f, -0.2f, 0.3f};
	settings.followFactor = {0.5f, 0.75f, 1.0f};
	settings.followRate = {0.0f, 0.1f, 1.0f};
	settings.followTarget = CameraFollowTarget::Head;
	settings.followFov = 51;
	settings.vmdRangeScale = 0.75f;
	settings.vmdScaleAroundActor = true;
	settings.followPlacementYaw = true;
	settings.studioFocusMode = StudioFocusMode::FixedDistance;
	settings.studioFocusDistance = 3.25f;
	core.QueueCameraSettings(settings);
	core.QueueGui({Core::GuiAction::SaveCameraSettings});
	Check(core.camera.settings.mode == CameraMode::Track,
	      "render queue does not mutate camera before Unity consumes it");
	core.ProcessPendingGuiCommands();
	Check(core.camera.settings == settings, "ordered camera update precedes save");
	Core reopened;
	reopened.configRoot = core.configRoot;
	Check(reopened.LoadCameraSettings() && reopened.camera.settings == settings,
	      "camera settings survive restart without changing control.json");
	Check(reopened.camera.settings.followRate.x == 0.0f && reopened.camera.settings.followRate.y == 0.1f &&
	      reopened.camera.settings.followRate.z == 1.0f && reopened.camera.settings.followFactor.x == 0.5f,
	      "independent pursuit rates and displacement fractions survive camera.json round-trip");
	Check(reopened.camera.settings.followTarget == CameraFollowTarget::Head,
	      "selected camera follow body part survives camera.json round-trip");
	Check(reopened.camera.settings.vmdRangeScale == 0.75f && reopened.camera.settings.vmdScaleAroundActor &&
	      reopened.camera.settings.followPlacementYaw,
	      "VMD range scale, around-actor flag, and followPlacementYaw survive camera.json round-trip");
	Check(reopened.camera.settings.studioFocusMode == StudioFocusMode::FixedDistance &&
	      reopened.camera.settings.studioFocusDistance == 3.25f,
	      "single-actor focus settings survive camera.json round-trip");
	settings.boundsMin.x = 4;
	core.QueueCameraSettings(settings);
	core.ProcessPendingGuiCommands();
	Check(core.camera.settings.boundsMin.x == -2, "invalid queued scene bounds cannot reach clamp");

	static int liveCameraWrites = 0;
	static CameraFrame liveCameraPose;
	liveCameraWrites = 0;
	liveCameraPose = {};
	liveCameraPose.position = {0, 1, 4};
	core.camera.fnGetCamera = [] { return reinterpret_cast<void*>(0x10); };
	core.camera.fnGetTransform = [](void*) { return reinterpret_cast<void*>(0x20); };
	core.camera.fnAlive = [](void* object) { return object != nullptr; };
	core.camera.fnRead = [](void*, void*, CameraFrame& out) { out = liveCameraPose; return true; };
	core.camera.fnWrite = [](void*, void*, const CameraFrame& frame) { liveCameraPose = frame; ++liveCameraWrites; };
	core.camera.fnActorPose = [](void*, Vector3& origin, Quaternion& rotation, Vector3& hips)
	{
		origin = {};
		rotation = Quaternion::Identity();
		hips = {0, 1, 0};
		return true;
	};
	core.camera.fnFollowTarget = [](void*, CameraFollowTarget, Vector3& target)
	{
		target = {0, 1.5f, 0};
		return true;
	};
	const auto actor = reinterpret_cast<void*>(0x30);
	core.NoteActor(actor);
	core.player.state = PlaybackState::Paused;
	core.OnLateUpdate(actor, nullptr, nullptr, .016f, false);
	Check(core.camera.owned && liveCameraWrites == 1, "active Motion session can take over the camera before selecting Game mode");
	const int beforeHandoff = liveCameraWrites;
	settings = core.camera.settings;
	settings.enabled = false;
	core.QueueCameraSettings(settings);
	core.ProcessPendingGuiCommands();
	Check(!core.camera.settings.enabled && !core.camera.owned && liveCameraWrites == beforeHandoff + 1 &&
	      liveCameraPose.position.z == 4 && core.player.state == PlaybackState::Paused,
	      "selecting Game mode restores the camera while Motion remains active");
	liveCameraPose.position.x = 20;
	core.OnLateUpdate(actor, nullptr, nullptr, .016f, false);
	core.camera.BeforeRender(reinterpret_cast<void*>(0x10));
	Check(liveCameraWrites == beforeHandoff + 1 && liveCameraPose.position.x == 20,
	      "active Motion ticks and render hooks leave the camera with the game after handoff");
	core.player.state = PlaybackState::Stopped;
	Core gameCameraReopened;
	gameCameraReopened.configRoot = core.configRoot;
	Check(gameCameraReopened.LoadCameraSettings() && !gameCameraReopened.camera.settings.enabled,
	      "game camera selection persists even when mode and follow behavior are unchanged");
	settings.enabled = true;
	core.QueueCameraSettings(settings);
	core.ProcessPendingGuiCommands();
	Check(gameCameraReopened.LoadCameraSettings() && gameCameraReopened.camera.settings.enabled,
	      "returning from game to the same GM camera mode persists ownership selection");
	RuntimeConfig legacyHold;
	legacyHold.path = core.configRoot + "/legacy-hold.json";
	WriteTextFile(legacyHold.path, R"({"camera":{"mode":1,"enabled":true,"follow_fov":51}})");
	Check(legacyHold.Reload() && legacyHold.camera.mode == CameraMode::Track && legacyHold.camera.enabled &&
	      legacyHold.camera.followFov == 51 && legacyHold.camera.studioFocusMode == StudioFocusMode::Eyes,
	      "retired fixed-camera files migrate to VMD without changing other camera parameters");
	for (const char* invalidFocus : {R"({"camera":{"studio_focus_mode":2.5}})",
		R"({"camera":{"studio_focus_mode":4}})", R"({"camera":{"studio_focus_distance":0.05}})",
		R"({"camera":{"studio_focus_distance":"3.25"}})"})
	{
		WriteTextFile(legacyHold.path, invalidFocus);
		Check(!legacyHold.Reload() && legacyHold.camera.studioFocusMode == StudioFocusMode::Eyes,
		      "rejecting malformed focus settings preserves the last applied camera settings");
	}

	static CameraImportRequest received;
	core.fnStartCameraImport = [](const CameraImportRequest& r, std::string&)-> bool
	{
		received = r;
		return true;
	};
	core.fnPollCameraImport = [](std::string& message)-> int
	{
		message = "test import failed";
		return -1;
	};
	MotionEntry selected;
	selected.name = "song";
	selected.dir = repoRoot + "/Motions/Fighting My Way";
	core.motions = {selected};
	CameraImportRequest request;
	request.source = "example.vmd";
	request.motionKey = "song";
	request.motionDirectory = "untrusted GUI destination";
	core.StartCameraImport(request);
	Check(core.cameraImportBusy && received.motionDirectory == selected.dir,
	      "camera import uses stable song key and trusted library directory");
	Check(received.script.empty() && received.python.empty(),
	      "camera import starts without an installed Python helper or interpreter");
	core.PollCameraImport();
	Check(!core.cameraImportBusy && core.cameraNotice == "test import failed",
	      "camera import failures leave busy state and surface error");
	core.player.state = PlaybackState::Paused;
	core.StartCameraImport(request);
	Check(!core.cameraImportBusy, "paused playback blocks destructive camera replacement");
	core.player.state = PlaybackState::Stopped;
	request.motionKey = "removed song";
	core.StartCameraImport(request);
	Check(!core.cameraImportBusy, "removed song cannot redirect camera import");
	core.player.state = PlaybackState::Preview;
	core.QueueStop();
	core.ProcessPendingGuiCommands();
	Check(core.player.state == PlaybackState::Stopped && !core.camera.owned,
	      "GUI stop releases camera in same command batch");

	// Per-mode Transform settings queued through Core
	CameraSettings perModeSettings = core.camera.settings;
	perModeSettings.usePerModeTransforms = true;
	perModeSettings.transformTrack = {{0.1f, 0.2f, 0.3f}, {5.0f, 10.0f, 15.0f}};
	perModeSettings.transformFollowMove = {{0.4f, 0.7f, 2.5f}, {-5.0f, 0.0f, 10.0f}};
	perModeSettings.transformLookAt = {{0.0f, 0.6f, 3.0f}, {0.0f, 15.0f, 0.0f}};
	perModeSettings.vmdOffset = perModeSettings.transformTrack.position;
	perModeSettings.followOffset = perModeSettings.transformFollowMove.position;
	core.QueueCameraSettings(perModeSettings);
	core.ProcessPendingGuiCommands();
	Check(core.camera.settings.usePerModeTransforms, "usePerModeTransforms queued and applied in core");
	Check(core.camera.settings.transformFollowMove == perModeSettings.transformFollowMove,
	      "per-mode follow move transform preserved through queue");
	Check(core.camera.settings.transformTrack == perModeSettings.transformTrack,
	      "per-mode track transform preserved through queue");
	Check(core.camera.settings.transformLookAt == perModeSettings.transformLookAt,
	      "per-mode look at transform preserved through queue");

	// Per-mode Transform disk persistence round-trip (SaveCameraSettings -> LoadCameraSettings)
	core.QueueGui({Core::GuiAction::SaveCameraSettings});
	core.ProcessPendingGuiCommands();
	Core reopenedPerMode;
	reopenedPerMode.configRoot = core.configRoot;
	Check(reopenedPerMode.LoadCameraSettings(),
	      "camera.json with per-mode transforms loads cleanly");
	Check(reopenedPerMode.camera.settings.usePerModeTransforms,
	      "use_per_mode_transforms survives camera.json round-trip");
	Check(reopenedPerMode.camera.settings.transformTrack == perModeSettings.transformTrack,
	      "transform_track pos and rot survive camera.json round-trip");
	Check(reopenedPerMode.camera.settings.transformFollowMove == perModeSettings.transformFollowMove,
	      "transform_follow_move pos and rot survive camera.json round-trip");
	Check(reopenedPerMode.camera.settings.transformLookAt == perModeSettings.transformLookAt,
	      "transform_look_at pos and rot survive camera.json round-trip");

	BeginTest("camera pursuit rate config validation and legacy fields");
	RuntimeConfig rateConfig;
	rateConfig.path = core.configRoot + "/rate-control.json";
	WriteTextFile(rateConfig.path, R"({"camera":{"follow_factor":[0.25,0.5,0.75]}})");
	Check(rateConfig.Reload() && rateConfig.camera.followFactor.x == 0.25f &&
	      rateConfig.camera.followFactor.y == 0.5f && rateConfig.camera.followFactor.z == 0.75f &&
	      rateConfig.camera.followRate.x == 0.1f && rateConfig.camera.followRate.y == 0.1f &&
	      rateConfig.camera.followRate.z == 0.1f,
	      "legacy displacement fractions retain their meaning and missing rates use smooth defaults");
	Check(rateConfig.camera.vmdRangeScale == 1.0f, "legacy camera config defaults to original VMD range");
	const auto originalCamera = rateConfig.camera;
	for (const char* invalidScale : {R"({"camera":{"vmd_range_scale":0.2}})",
		R"({"camera":{"vmd_range_scale":1.1}})", R"({"camera":{"vmd_range_scale":"0.8"}})",
		R"({"camera":{"vmd_range_scale":1e100}})"})
	{
		WriteTextFile(rateConfig.path, invalidScale);
		Check(!rateConfig.Reload() && rateConfig.camera == originalCamera,
		      "invalid VMD range scales cannot replace camera settings");
	}
	WriteTextFile(rateConfig.path, R"({"camera":{"follow_rate":[0,0.2,1]}})");
	Check(rateConfig.Reload() && rateConfig.camera.followRate.x == 0.0f &&
	      rateConfig.camera.followRate.y == 0.2f && rateConfig.camera.followRate.z == 1.0f &&
	      rateConfig.camera.followFactor.y == 0.5f,
	      "pursuit rate endpoints parse independently of retained displacement fractions");
	const auto previousRates = rateConfig.camera;
	const char* invalidRates[] = {
		R"({"camera":{"follow_rate":[-0.1,0.1,0.1],"follow_factor":[1,1,1]}})",
		R"({"camera":{"follow_rate":[0.1,1.1,0.1]}})",
		R"({"camera":{"follow_rate":[0.1,0.1]}})",
		R"({"camera":{"follow_rate":[0.1,"0.1",0.1]}})",
		R"({"camera":{"follow_rate":[0.1,0.1,1e100]}})"
	};
	for (const char* invalid : invalidRates)
	{
		WriteTextFile(rateConfig.path, invalid);
		Check(!rateConfig.Reload() && rateConfig.camera == previousRates,
		      "invalid pursuit rates cannot partially replace camera settings");
	}
	WriteTextFile(rateConfig.path, R"({"camera":{"follow_fov":60}})");
	Check(rateConfig.Reload() && rateConfig.camera.followRate.y == 0.2f &&
	      rateConfig.camera.followRate.z == 1.0f,
	      "partial camera declarations preserve an existing pursuit rate");
	WriteTextFile(rateConfig.path, RuntimeConfig::DefaultTemplate());
	RuntimeConfig rateDefaults;
	rateDefaults.path = rateConfig.path;
	Check(rateDefaults.Reload() && rateDefaults.camera.followRate.x == 0.1f &&
	      rateDefaults.camera.followRate.y == 0.1f && rateDefaults.camera.followRate.z == 0.1f,
	      "generated control template declares smooth pursuit defaults");

	BeginTest("camera follow body part persistence and strict config validation");
	RuntimeConfig targetConfig;
	targetConfig.path = core.configRoot + "/target-control.json";
	WriteTextFile(targetConfig.path, R"({"camera":{"follow_factor":[0.5,1,1]}})");
	Check(targetConfig.Reload() && targetConfig.camera.followTarget == CameraFollowTarget::Hips,
	      "legacy camera config without a body part defaults to hips");
	for (const auto target : {CameraFollowTarget::Hips, CameraFollowTarget::Chest, CameraFollowTarget::Head})
	{
		const std::string name = CameraFollowTargetName(target);
		WriteTextFile(targetConfig.path, "{\"camera\":{\"follow_target\":\"" + name + "\"}}");
		Check(targetConfig.Reload() && targetConfig.camera.followTarget == target,
		      "supported camera follow body part names parse without changing displacement settings");
		auto bodyPartSettings = core.camera.settings;
		bodyPartSettings.followTarget = target;
		core.QueueCameraSettings(bodyPartSettings);
		core.QueueGui({Core::GuiAction::SaveCameraSettings});
		core.ProcessPendingGuiCommands();
		Core targetReopened;
		targetReopened.configRoot = core.configRoot;
		Check(targetReopened.LoadCameraSettings() && targetReopened.camera.settings.followTarget == target,
		      "each camera follow body part saves and reloads through the real Core workflow");
	}
	const auto previousTargetSettings = targetConfig.camera;
	const char* invalidTargets[] = {
		R"({"camera":{"follow_target":"neck","follow_factor":[1,1,1]}})",
		R"({"camera":{"follow_target":"Head"}})",
		R"({"camera":{"follow_target":1}})",
		R"({"camera":{"follow_target":false}})",
		R"({"camera":{"follow_target":null}})",
		R"({"camera":{"follow_target":["hips"]}})"
	};
	for (const char* invalid : invalidTargets)
	{
		WriteTextFile(targetConfig.path, invalid);
		Check(!targetConfig.Reload() && targetConfig.camera == previousTargetSettings,
		      "unsupported or mistyped camera follow body parts reject the entire camera declaration");
	}
	WriteTextFile(targetConfig.path, R"({"camera":{"follow_rate":[0.2,0.3,0.4]}})");
	Check(targetConfig.Reload() && targetConfig.camera.followTarget == CameraFollowTarget::Head,
	      "camera declarations without a body part preserve the existing selection");
	WriteTextFile(targetConfig.path, RuntimeConfig::DefaultTemplate());
	RuntimeConfig targetDefaults;
	targetDefaults.path = targetConfig.path;
	Check(targetDefaults.Reload() && targetDefaults.camera.followTarget == CameraFollowTarget::Hips &&
	      !targetDefaults.camera.followPlacementYaw && !targetDefaults.camera.vmdScaleAroundActor,
	      "generated camera template declares the hips follow target and optical/yaw defaults");

	BeginTest("stage camera range and occlusion culling lease");
	{
		static float mockFarClip = 50.0f;
		static bool mockOcclusion = true;
		static bool mockFailRestore = false;
		static unsigned farClipWrites = 0;
		static unsigned occlusionWrites = 0;
		mockFarClip = 50.0f;
		mockOcclusion = true;
		mockFailRestore = false;
		void* fakeCamera = reinterpret_cast<void*>(0xCAFE);
		StageManager sm;
		sm.api.fnCameraGetMain = []() -> void* { return reinterpret_cast<void*>(0xCAFE); };
		sm.api.fnCameraGetFarClip = [](void*) -> float { return mockFarClip; };
		sm.api.fnCameraSetFarClip = [](void*, float v) -> bool {
			++farClipWrites;
			if (mockFailRestore) return false;
			mockFarClip = v;
			return true;
		};
		sm.api.fnCameraTryGetOcclusion = [](void*, bool& out) -> bool {
			out = mockOcclusion;
			return true;
		};
		sm.api.fnCameraSetOcclusion = [](void*, bool v) -> bool {
			++occlusionWrites;
			if (mockFailRestore) return false;
			mockOcclusion = v;
			return true;
		};

		// Close range (< current 50m) with occlusion kept on leaves native camera untouched.
		sm.SyncCameraRange(fakeCamera, true, 30.0f, false);
		Check(!sm.HasCustomizations() && mockFarClip == 50.0f && mockOcclusion,
		      "camera range stays unowned when native farClip suffices and occlusion disable is unneeded");

		// Expanding beyond native farClip + disabling occlusion claims ownership and restores cleanly.
		sm.SyncCameraRange(fakeCamera, true, 125.0f, true);
		Check(sm.HasCustomizations() && mockFarClip == 140.0f && !mockOcclusion,
		      "SyncCameraRange expands farClipPlane and disables occlusionCulling when required");
		Check(sm.SetInjectionEnabled(false, fakeCamera) && !sm.HasCustomizations() &&
		      std::fabs(mockFarClip - 50.0f) < 1e-4f && mockOcclusion,
		      "SetInjectionEnabled(false) restores exact farClipPlane and occlusionCulling");

		// Capture safety refuses to clear ownership when restore fails.
		sm.SyncCameraRange(fakeCamera, true, 125.0f, true);
		mockFailRestore = true;
		Check(!sm.SetInjectionEnabled(false, fakeCamera) && sm.HasCustomizations(),
		      "failed camera range restore keeps stage suspension dirty for capture gate");
		mockFailRestore = false;
		Check(sm.SetInjectionEnabled(false, fakeCamera) && !sm.HasCustomizations() &&
		      std::fabs(mockFarClip - 50.0f) < 1e-4f && mockOcclusion,
		      "subsequent restore succeeds and clears stage camera range lease");

		// Close-range (<25m) camera ownership, hidden background, or mounted stage all disable occlusion culling.
		const auto idleReq = StageManager::EvaluateCameraRangeRequest(false, false, false, 12.5f);
		Check(!idleReq.active && idleReq.targetDistance == 0.0f && !idleReq.disableOcclusion,
		      "idle native stage leaves camera range and occlusion untouched");
		const auto hiddenBgReq = StageManager::EvaluateCameraRangeRequest(false, true, false, 12.5f);
		Check(hiddenBgReq.active && hiddenBgReq.targetDistance == 0.0f && hiddenBgReq.disableOcclusion,
		      "hidden background disables baked occlusion culling even without camera ownership");
		const auto closeCameraReq = StageManager::EvaluateCameraRangeRequest(false, false, true, 12.5f);
		Check(closeCameraReq.active && std::fabs(closeCameraReq.targetDistance - 22.5f) < 1e-4f &&
		      closeCameraReq.disableOcclusion,
		      "owned VMD/follow camera disables occlusion culling at <25m range");
		const auto mountedReq = StageManager::EvaluateCameraRangeRequest(true, false, false, 12.5f);
		Check(mountedReq.active && std::fabs(mountedReq.targetDistance - 142.5f) < 1e-4f &&
		      mountedReq.disableOcclusion,
		      "mounted custom stage keeps 120m range offset and disables occlusion culling");

		// Toggling disableOcclusion off while active restores occlusion cleanly.
		sm.SyncCameraRange(fakeCamera, true, 125.0f, true);
		Check(!mockOcclusion && sm.HasCustomizations(), "active disableOcclusion turns off mockOcclusion");
		sm.SyncCameraRange(fakeCamera, true, 30.0f, false);
		Check(mockOcclusion && sm.HasCustomizations(), "toggling disableOcclusion false restores occlusion while farClip lease remains");
		Check(sm.SetInjectionEnabled(false, fakeCamera) && !sm.HasCustomizations(), "final restore clears farClip lease");

		BeginTest("external stage background ownership handoff");
		auto desired = sm.settings;
		desired.hideBackground = true;
		desired.greenScreenActive = true;
		desired.overrideCameraClear = true;
		sm.ApplySettings(desired);
		Check(sm.SetInjectionEnabled(true, fakeCamera), "Motion can apply its own stage before handoff");
		sm.SyncCameraRange(fakeCamera, true, 125.0f, true);
		const unsigned farClipBeforeHandoff = farClipWrites;
		const unsigned occlusionBeforeHandoff = occlusionWrites;
		Check(sm.SyncExternalBackgroundOwnership(true) && sm.ExternalBackgroundOwned() &&
		      mockFarClip == 50.0f && mockOcclusion &&
		      farClipWrites == farClipBeforeHandoff + 1 && occlusionWrites == occlusionBeforeHandoff + 1,
		      "taking external ownership restores original far clip and occlusion exactly once");
		Check(sm.settings == desired, "yielding preserves the user's stage settings");

		// Simulate the stage owning the camera while Motion still has active input.
		mockFarClip = 85.0f;
		mockOcclusion = false;
		Check(sm.SyncExternalBackgroundOwnership(true) && !sm.SetInjectionEnabled(true, fakeCamera) &&
		      sm.SetInjectionEnabled(false, fakeCamera), "repeated ownership checks keep Motion suspended");
		sm.OnLateUpdate(nullptr, 0.016f, "Photography", fakeCamera);
		sm.SyncCameraRange(fakeCamera, true, 225.0f, false);
		Check(mockFarClip == 85.0f && !mockOcclusion &&
		      farClipWrites == farClipBeforeHandoff + 1 && occlusionWrites == occlusionBeforeHandoff + 1,
		      "Motion leaves the externally owned camera untouched during playback and repeated ticks");
		static unsigned nodeWrites = 0;
		sm.api.fnSetActive = [](void*, bool) { ++nodeWrites; return true; };
		StageCandidate node{};
		node.gameObject = reinterpret_cast<void*>(0xD00D);
		node.name = "Backdrop";
		node.originalActive = node.currentlyActive = true;
		sm.candidates = {node};
		sm.candidatesDiscovered = true;
		auto manual = desired;
		manual.customNodeControl = true;
		sm.ApplySettings(manual);
		const auto writesBeforeToggle = nodeWrites;
		sm.ToggleCandidate(0, false);
		sm.RescanCandidates(nullptr);
		Check(nodeWrites == writesBeforeToggle && sm.candidatesDiscovered,
		      "manual toggle and rescan leave the externally owned background untouched");
		sm.ApplySettings(desired);

		// The external provider restores the native baseline before releasing ownership.
		mockFarClip = 50.0f;
		mockOcclusion = true;
		Check(sm.SyncExternalBackgroundOwnership(false) && !sm.ExternalBackgroundOwned() &&
		      sm.settings == desired && sm.SetInjectionEnabled(true, fakeCamera),
		      "handback restores Motion eligibility and retains the original stage configuration");
		sm.SyncCameraRange(fakeCamera, true, 125.0f, true);
		Check(mockFarClip == 140.0f && !mockOcclusion,
		      "Motion starts a new camera range lease after handback");

		mockFailRestore = true;
		Check(!sm.SyncExternalBackgroundOwnership(true) && !sm.SetInjectionEnabled(true, fakeCamera),
		      "camera restoration failure declines the handoff and keeps Motion suspended");
		mockFailRestore = false;
		Check(sm.SyncExternalBackgroundOwnership(true) && sm.ExternalBackgroundOwned() &&
		      mockFarClip == 50.0f && mockOcclusion,
		      "the next handoff acknowledgement retries an incomplete restoration");
		Check(sm.SyncExternalBackgroundOwnership(false) && sm.SetInjectionEnabled(true, fakeCamera),
		      "Motion can resume after releasing a retried handoff");
		sm.SyncCameraRange(fakeCamera, true, 125.0f, true);
		mockFailRestore = true;
		Check(!sm.SyncExternalBackgroundOwnership(true), "the new handoff has its own restoration result");
		mockFailRestore = false;
		Check(sm.SyncExternalBackgroundOwnership(false) && sm.SetInjectionEnabled(true, fakeCamera) &&
		      mockFarClip == 50.0f && mockOcclusion,
		      "handback allows pending camera restoration to finish before Motion applies again");

		StageManager pending;
		pending.RequestMountStage("env_3d_live_all004-00-noon");
		Check(pending.BackgroundBusyForHandoff() &&
		      !pending.SyncExternalBackgroundOwnership(true) && !pending.ExternalBackgroundOwned(),
		      "a pending Motion stage prevents external ownership from replacing its request");
	}

	BeginTest("formation VMD camera stays anchored to slot 0 across SwapSlots");
	{
		Core formationCore;
		formationCore.configRoot = repoRoot + "/build/tests/camera-formation-swap";
		static CameraFrame mockCamFrame{};
		mockCamFrame = {};
		mockCamFrame.position = {0.f, 1.5f, -3.5f};
		mockCamFrame.rotation = Quaternion::Identity();
		mockCamFrame.fov = 40.f;
		formationCore.camera.fnGetCamera = [] { return reinterpret_cast<void*>(0x110); };
		formationCore.camera.fnGetTransform = [](void*) { return reinterpret_cast<void*>(0x120); };
		formationCore.camera.fnAlive = [](void* object) { return object != nullptr; };
		formationCore.camera.fnRead = [](void*, void*, CameraFrame& out) { out = mockCamFrame; return true; };
		formationCore.camera.fnWrite = [](void*, void*, const CameraFrame& frame) { mockCamFrame = frame; };

		struct FakeFormActor {
			Vector3 worldRootPos{};
			Vector3 worldHipPos{0.f, 1.f, 0.f};
		};
		static std::array<FakeFormActor, 3> formActors;
		formActors[0].worldRootPos = {10.0f, 0.0f, -10.0f};
		formActors[1].worldRootPos = {12.0f, 0.0f, -8.0f};
		formActors[2].worldRootPos = {7.0f, 0.0f, -14.0f};
		static Core* s_camCore = nullptr;
		s_camCore = &formationCore;
		formationCore.player.controller.fnGetComponentTransform = [](void* a) { return a; };
		formationCore.player.controller.fnGetWorldPosition = [](void* tr, float* out) {
			const auto* a = static_cast<const FakeFormActor*>(tr);
			out[0] = a->worldRootPos.x; out[1] = a->worldRootPos.y; out[2] = a->worldRootPos.z;
		};
		formationCore.player.controller.fnGetWorldRotation = [](void*, float* out) {
			out[0] = 0.f; out[1] = 0.f; out[2] = 0.f; out[3] = 1.f;
		};
		formationCore.player.controller.fnCanDriveActor = [](void*) { return true; };
		formationCore.camera.fnActorPose = [](void* a, Vector3& origin, Quaternion& rotation, Vector3& hips) {
			const auto* fa = static_cast<const FakeFormActor*>(a);
			auto* trk = s_camCore->PlayerForActor(a);
			const auto offset = trk ? trk->controller.initialPositionOffset : Vector3{};
			origin = fa->worldRootPos + offset;
			rotation = Quaternion::Identity();
			hips = fa->worldHipPos;
			return true;
		};

		CameraTrack vmdCam;
		CameraFrame key{};
		key.position = {0.5f, 1.2f, -4.0f};
		key.rotation = Quaternion::Identity();
		key.fov = 35.0f;
		vmdCam.fps = 30.0f;
		vmdCam.frames = {key, key};
		formationCore.player.currentMotionDir = "test_swap_anchor";
		formationCore.camera.InstallTrack("test_swap_anchor", vmdCam);
		formationCore.camera.settings.enabled = true;
		formationCore.camera.settings.mode = CameraMode::Track;
		formationCore.camera.settings.followActor = false;

		formationCore.PublishSceneActors({{&formActors[0], 1}, {&formActors[1], 2}, {&formActors[2], 3}});
		Check(formationCore.formation.active && formationCore.formationAnchorCaptured,
		      "formation active and stage anchor captured");
		Check(formationCore.SetSlotOffset(0, {0.0f, 0.0f, 0.0f}, 0.0f) &&
		      formationCore.SetSlotOffset(2, {-1.5f, 0.0f, 0.5f}, 0.0f),
		      "slot offsets configured");
		formationCore.player.state = PlaybackState::Paused;
		for (int i = 0; i < 3; ++i)
			formationCore.OnLateUpdate(&formActors[i], nullptr, nullptr, 0.016f, i == 0, 0.016f, 100);
		const Vector3 beforeSwapPos = mockCamFrame.position;
		Check(std::fabs(beforeSwapPos.x - 10.5f) < 1e-4f && std::fabs(beforeSwapPos.z - (-14.0f)) < 1e-4f,
		      "VMD camera anchors at slot 0 stage position before swap");

		Check(formationCore.SwapSlots(0, 2), "swap slot 0 and slot 2 while paused");
		for (int i = 0; i < 3; ++i)
			formationCore.OnLateUpdate(&formActors[i], nullptr, nullptr, 0.016f, i == 0, 0.016f, 101);
		Check(std::fabs(mockCamFrame.position.x - beforeSwapPos.x) < 1e-4f &&
		      std::fabs(mockCamFrame.position.y - beforeSwapPos.y) < 1e-4f &&
		      std::fabs(mockCamFrame.position.z - beforeSwapPos.z) < 1e-4f,
		      "VMD camera does not shift when slot 0 swaps with slot 2");

		Check(formationCore.SetSlotOffset(0, {1.25f, 0.35f, -0.75f}, 45.0f),
		      "slot 0 offset and yaw updated independently");
		formationCore.camera.settings.followPlacementYaw = true;
		for (int i = 0; i < 3; ++i)
			formationCore.OnLateUpdate(&formActors[i], nullptr, nullptr, 0.016f, i == 0, 0.016f, 102);
		const auto yaw = Quaternion::FromEulerDegreesXYZ(0, 45, 0);
		const auto expected = beforeSwapPos - key.position + Vector3{1.25f, .35f, -.75f} + yaw.Rotate(key.position);
		Check(std::fabs(mockCamFrame.position.x - expected.x) < 1e-4f &&
		      std::fabs(mockCamFrame.position.y - expected.y) < 1e-4f &&
		      std::fabs(mockCamFrame.position.z - expected.z) < 1e-4f &&
		      std::fabs(Quaternion::Dot(mockCamFrame.rotation, yaw)) > .9999f,
		      "bound formation camera orbits the first actor and rotates the lens");
		formationCore.camera.settings.followPlacementYaw = false;
		for (int i = 0; i < 3; ++i)
			formationCore.OnLateUpdate(&formActors[i], nullptr, nullptr, .016f, i == 0, .016f, 103);
		Check(std::fabs(mockCamFrame.position.x - beforeSwapPos.x) < 1e-4f &&
		      std::fabs(mockCamFrame.position.z - beforeSwapPos.z) < 1e-4f,
		      "unbinding restores the shared stage origin");
	}
}
