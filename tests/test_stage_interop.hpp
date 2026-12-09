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

		player.state = savedState;
		player.currentTime = savedTime;
		player.clip.total_frames = savedFrames;
		player.timing.motion = savedTiming;
	}
}
