#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "GkNativeSwingRenderFilter.hpp"
#include "GakuLocalifyCameraRender.h"
#include "GakuRenderCoordination.h"
#include "GkCaptureGuard.hpp"
#include "GkCaptureSafety.hpp"
#include "GkGmlClient.hpp"
#include "GakuMotion.hpp"
#include "GkWebPanelBridge.hpp"
#include "GkWicCover.hpp"
#include "GakuScreenshot.h"
#include "GakuLanguage.h"
#include <condition_variable>
#include <shellapi.h>
#include "GkLog.hpp"
#include "GkCsharpImport.hpp"
#include "GkHotkey.hpp"
#include "GakuSafeBoneLookup.h"
#include "GkExactMethod.hpp"
#include "GkLiveApi.hpp"
#include "GkLiveAudio.hpp"
#include "GkLiveViewingGate.hpp"
#include "GkLiveTakeoverDriver.hpp"
#include "GkLivePlaybackProbeGate.hpp"
#include "GkLiveEndLoopContract.hpp"
#include "GkLivePreEndLoop.hpp"
#include "GkLivePhysicsClockPolicy.hpp"
#include "GkLiveWindLeasePolicy.hpp"
#include "GkLiveActorPropPolicy.hpp"
#include "GkLiveAspectProjection.hpp"
#include "GkLiveArmSnapshotSchedule.hpp"
#include <set>
#include <fstream>
#include <iomanip>
#include "GkReadOnlyCode.hpp"
#include "GkBgmSuppression.hpp"
#include <cstddef>
#include "GkFaceRuntime.hpp"
#include "GkLiveEquipment.hpp"
#include "GkEquipmentLateShare.hpp"
#include "GakuMotionDiagnostics.h"
#include "GakuPluginMetadata.h"
#include "plugin/GkAutoToolsAdapter.hpp"
#include "GkBurstBridgeClient.hpp"
#include "GkBurstBridgeMultiClient.hpp"
#include "GkLiveProbeSummary.hpp"
#include "GkFallbackPhysics.hpp"
#include "GkCostumePhysicsCapture.hpp"
#include "GkPlacementResetDebounce.hpp"
#include "GakuPhysicsDiagnostics.h"
#include "GakuFrameContext.h"
#include <windows.h>
#include <mmsystem.h>
#include <commdlg.h>
#include <fstream>
#include <algorithm>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <atomic>
#include "../include/GakuMotionClock.h"
#include "../include/GakuMotionStageState.h"
#include "../include/GakuMotionActorRelease.h"
#include "GkAudioPluginClient.hpp"
#include <mutex>
#include <limits>
#include <sstream>
#include <iomanip>
#include <locale>
#include "GkWindowsPaths.hpp"
#include "GkDofRenderGate.hpp"

static bool RefreshSceneActors(GakuMotion::Core& core, bool force = false, bool refreshProps = true);

namespace
{
	// File-local view of the host services. Field names deliberately match the
	// retired host context so the existing call sites stay unchanged; there is
	// no legacy ABI struct behind it and nothing is exported.
	struct MotionHostContext
	{
		uint32_t apiVersion;
		const wchar_t* gameRoot;
		const wchar_t* localRoot;
		const wchar_t* pluginsRoot;
		void* gameAssemblyHandle;
		void (*logInfo)(const char* fmt, ...);
		void (*logWarn)(const char* fmt, ...);
		void (*logError)(const char* fmt, ...);
		bool (*isVRActive)(void);
		bool (*isVRifyLiveGazeActive)(void);
		void (*setMotionPlaying)(bool playing);
		bool (*isMotionPlaying)(void);
	};
	bool g_developerDiagnostics = false;

	static void MotionLogInfo(const char* fmt, ...)
	{
		if (!GakuMotion::host::log.write) return;
		char buffer[2048]{};
		va_list args;
		va_start(args, fmt);
		std::vsnprintf(buffer, sizeof(buffer), fmt, args);
		va_end(args);
		GakuMotion::host::log.write(GakuMotion::host::log.context, GAKU_LOG_INFO, buffer);
	}

	static void MotionLogWarn(const char* fmt, ...)
	{
		if (!GakuMotion::host::log.write) return;
		char buffer[2048]{};
		va_list args;
		va_start(args, fmt);
		std::vsnprintf(buffer, sizeof(buffer), fmt, args);
		va_end(args);
		GakuMotion::host::log.write(GakuMotion::host::log.context, GAKU_LOG_WARNING, buffer);
	}

	static void MotionLogError(const char* fmt, ...)
	{
		if (!GakuMotion::host::log.write) return;
		char buffer[2048]{};
		va_list args;
		va_start(args, fmt);
		std::vsnprintf(buffer, sizeof(buffer), fmt, args);
		va_end(args);
		GakuMotion::host::log.write(GakuMotion::host::log.context, GAKU_LOG_ERROR, buffer);
	}

	static void MotionSetMotionPlaying(bool playing) { GakuMotion::host::SetPlaying(playing); }
	static bool MotionIsMotionPlaying() { return GakuMotion::host::IsPlayingFlag(); }

	// Identity-bearing fields of StatusSummary(), with the moving clock removed.
	// Comparing the whole summary would fire on every frame of playback because
	// "time=9.74/110.57s" changes continuously; comparing this fires exactly
	// when something STRUCTURAL changed (track, state, bone count, clock source,
	// override set) or when the user seeked.
	static std::string StatusFingerprint(const std::string& summary)
	{
		std::string out;
		size_t pos = 0;
		while (pos <= summary.size())
		{
			const size_t bar = summary.find(" | ", pos);
			const std::string field = summary.substr(pos, bar == std::string::npos ? std::string::npos : bar - pos);
			const bool structural = field.rfind("state=", 0) == 0 || field.rfind("motion=", 0) == 0
				|| field.rfind("bones=", 0) == 0 || field.rfind("gaze=", 0) == 0
				|| field.rfind("overrides=", 0) == 0 || field.rfind("clk=", 0) == 0
				|| field.rfind("secondary=", 0) == 0;
			if (structural) out += field;
			else if (field.rfind("seeks=", 0) == 0) out += field.substr(0, field.find(' '));
			out.push_back('|');
			if (bar == std::string::npos) break;
			pos = bar + 3;
		}
		return out;
	}

	MotionHostContext g_hostContext{};
	std::mutex g_lifecycleMutex;
	GakuMotion::audio::AudioPluginClient g_audioPlugin;
	GakuMotion::TrackCoverCache g_trackCoverCache;
	std::mutex g_audioProbeMutex;
	bool g_usingPluginAudio = false;
	bool g_pluginInitialized = false;
	std::atomic<bool> g_runtimeReady{false};
	bool g_cameraAttempted = false;
	bool g_groundShadowProbeAttempted = false;
	bool g_bodyShadowProbeAttempted = false;
	GakuMotion::BurstBridgeClient g_burstBridge;
	GakuMotion::FallbackPhysics g_fallbackPhysics;
    struct LivePhaseTimes {
        using Clock = std::chrono::steady_clock;
        Clock::duration presenterScan{}, protection{}, roster{}, clock{}, diagnostics{}, smooth{}, renderApply{}, renderRestore{};
    };
    thread_local LivePhaseTimes g_livePerf;
    struct LivePhaseTimer {
        LivePhaseTimes::Clock::duration& total;
        LivePhaseTimes::Clock::time_point start = LivePhaseTimes::Clock::now();
        ~LivePhaseTimer() { total += LivePhaseTimes::Clock::now() - start; }
    };
	GakuMotion::CostumePhysicsCapture g_costumeCapture;
	int g_costumeCaptureMotion{-1};
    int g_costumeCaptureBackend{-1};

    bool ThreeActorNativeTakeover(const GakuMotion::Core& core)
    {
        return core.liveTakeoverActive && core.InjectionAllowed() && !core.captureSuspended &&
            !core.ensembleRestoreUnconfirmed && core.config.secondaryPhysicsBackend == 2 &&
            core.sceneActorRegistry.Entries().size() >= 3 && core.player.controller.targetActor;
    }

    bool ThreeActorNativePlayback(const GakuMotion::Core& core)
    {
        return ThreeActorNativeTakeover(core) &&
            core.player.state == GakuMotion::PlaybackState::Playing && !core.player.scrubbing;
    }

	void FinishCostumeCapture(GakuMotion::Core& core, const char* reason, bool complete)
	{
		using Status = GakuMotion::CostumeCaptureStatus;
		const unsigned frames = g_costumeCapture.Frames();
		const bool saved = g_costumeCapture.Close(reason);
		core.costumeCaptureStatus = !saved ? Status::FileError :
			!complete ? Status::Interrupted : frames ? Status::Complete : Status::NoSamples;
		if (g_hostContext.logInfo)
			g_hostContext.logInfo("[GakuMotion][CostumePhysics] end=%s frames=%u saved=%d", reason, frames, int(saved));
	}

	bool CostumeCaptureEligible(const GakuMotion::Core& core)
	{
		return core.liveTakeoverActive && core.InjectionAllowed() && !core.captureSuspended &&
			!core.ensembleRestoreUnconfirmed && core.config.secondaryPhysicsBackend != 0 &&
			core.player.state != GakuMotion::PlaybackState::Stopped;
	}

	bool CostumeCaptureMatches(const GakuMotion::Core& core)
	{
		return CostumeCaptureEligible(core) && core.injectionSession == g_costumeCapture.Session() &&
			core.currentMotionIndex == g_costumeCaptureMotion &&
            core.config.secondaryPhysicsBackend == g_costumeCaptureBackend;
	}

	void PollCostumeCapture(GakuMotion::Core& core)
	{
		using Capture = GakuMotion::CostumePhysicsCapture;
		using Status = GakuMotion::CostumeCaptureStatus;
		const auto now = Capture::Clock::now();
		if (g_costumeCapture.Opened())
		{
			if (!CostumeCaptureMatches(core)) FinishCostumeCapture(core, "context_changed", false);
			else if (g_costumeCapture.Frames() >= Capture::kFrameLimit) FinishCostumeCapture(core, "frame_limit", true);
			else if (!g_costumeCapture.Active()) FinishCostumeCapture(core, "write_error", false);
			else if (g_costumeCapture.Expired(now)) FinishCostumeCapture(core, "timeout", true);
			return;
		}
        using Playback = std::tuple<uint64_t,uint64_t,int,int>;
        static Playback lastAutomatic{};
        static float lastTime{};
        const Playback playback{core.injectionSession,core.sceneActorRegistry.Epoch(),
            core.currentMotionIndex,core.player.SeekCount()};
        const float time = core.player.currentTime;
        const bool automatic = ThreeActorNativePlayback(core) &&
            (playback != lastAutomatic || time + .25f < lastTime);
        if (ThreeActorNativePlayback(core)) lastTime = time;
        if (automatic) lastAutomatic = playback;
        if (core.costumeCaptureStatus != Status::Requested && !automatic) return;
		if (!CostumeCaptureEligible(core))
		{
			core.costumeCaptureStatus = Status::Interrupted;
			return;
		}
		const auto label = "costume_physics_" + std::to_string(GetCurrentProcessId()) + "_" +
			std::to_string(std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count()) + ".jsonl";
		const auto path = GakuMotion::MotionPathFromUtf8(core.diagnosticsRoot) / label;
		const auto* motion = core.CurrentMotion();
		if (core.diagnosticsRoot.empty() || !g_costumeCapture.Open(path, motion ? motion->name : "", core.injectionSession,
            automatic ? std::chrono::seconds(60) : std::chrono::seconds(15)))
		{
			core.costumeCaptureStatus = Status::FileError;
			return;
		}
		g_costumeCaptureMotion = core.currentMotionIndex;
        g_costumeCaptureBackend = core.config.secondaryPhysicsBackend;
		core.costumeCaptureStatus = Status::Recording;
		if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][CostumePhysics] file=%s automatic=%d", label.c_str(), int(automatic));
	}

	void PublishFallbackPhysics(GakuMotion::Core& core, GakuMotion::FallbackPhysics& solver,
		const GakuMotion::IdolBoneBinding& binding, const GakuMotion::MotionPlayer& player,
		unsigned slot, float dt, int frame)
	{
		if (!g_costumeCapture.Active() || !CostumeCaptureMatches(core))
		{
			solver.Publish(binding, player.controller, dt, frame);
			return;
		}
		GakuMotion::FallbackPhysics::CostumeFrame costume;
		solver.Publish(binding, player.controller, dt, frame, &costume);
		g_costumeCapture.Record(slot, binding.actor, frame, player.currentTime, dt, static_cast<int>(core.player.state),
			core.player.SeekCount(), core.player.scrubbing, solver, costume);
	}

	void ReleaseFallbackToNative(GakuMotion::FallbackPhysics& solver,
		const GakuMotion::IdolBoneBinding& binding, const GakuMotion::IdolController& controller, unsigned role)
	{
		const auto result = solver.ReleaseToNative(binding, controller);
		if (g_hostContext.logInfo && (result.restored || result.preserved || result.unreadable))
			g_hostContext.logInfo("[GakuMotion][PhysicsHandoff] slot=%u actor=%p restored=%zu preserved=%zu unverified=%zu",
				role, binding.actor, result.restored, result.preserved, result.unreadable);
	}
	GakuPhysicsDiagnosticSnapshot g_physicsDiagnostic{};
	int g_physicsBackend = -1, g_physicsActual = 0, g_physicsFrame = -1;
	uint64_t g_physicsMotionGeneration = 0;
	int g_physicsSeeks = -1;
	bool g_physicsBeforeQuartz = false, g_physicsSleeveDiagnostics = false;
	float g_physicsTime = -1.0f;
	void* g_physicsActor = nullptr;
	std::string g_physicsReason;
	std::chrono::steady_clock::time_point g_physicsLastTick{};
	bool g_capturePhysicsUnconfirmed = false;
	extern bool g_motionSceneAllowed;
	GakuMotion::BurstBridgeMultiClient g_followerBridge;
	struct FollowerPhysics
	{
		GakuMotion::FallbackPhysics fallback;
		GakuPhysicsDiagnosticSnapshot diagnostic{};
		void* actor{};
		uint64_t bindingGeneration{};
		int backend{-1}, frame{-1}, seeks{-1}, actual{};
		float time{-1};
		bool quartz{}, diagnostics{};
		std::chrono::steady_clock::time_point lastTick{};
		std::string reason;
	};
	std::deque<FollowerPhysics> g_followerPhysics;
	bool RestoreFollowerClock(size_t index);
	void ResetFollowerClock(size_t index);

	bool ClearFollowerPhysics(size_t index, GakuMotion::MotionPlayer* player, bool abandoned = false)
	{
		if (index >= g_followerPhysics.size()) return true;
		auto& slot = g_followerPhysics[index];
		if (!abandoned && slot.fallback.HasCaptureWrites())
		{
			if (!player || player->controller.targetActor != slot.actor ||
			    !slot.fallback.RestoreForCapture(player->controller))
			{ g_capturePhysicsUnconfirmed = true; return false; }
		}
		if (!abandoned && !g_followerBridge.ClearForCapture(index))
		{ g_capturePhysicsUnconfirmed = true; return false; }
		if (!g_followerBridge.Clear(index))
		{ g_capturePhysicsUnconfirmed = true; return false; }
		slot = FollowerPhysics{};
		auto& statuses = GakuMotion::Core::Instance().followerPhysicsStatus;
		if (index < statuses.size()) statuses[index].clear();
		return true;
	}
	bool RestoreFollowerPhysics()
	{
		auto& core = GakuMotion::Core::Instance();
		bool clean = true;
		for (size_t i = 0; i < g_followerPhysics.size(); ++i)
		{
			clean = RestoreFollowerClock(i) && clean;
			const auto& follower = core.ensemble.Followers()[i];
			const bool identity = follower.player && follower.actorToken &&
				core.sceneActorRegistry.Resolve(follower.actorToken, core.sceneActorRegistry.Epoch()) ==
				follower.player->controller.targetActor;
			clean = ClearFollowerPhysics(i, identity ? follower.player.get() : nullptr) && clean;
		}
		return clean;
	}
	bool AbandonFollowerPhysics()
	{
		bool clean = true;
		for (size_t i = 0; i < g_followerPhysics.size(); ++i) {
			clean = RestoreFollowerClock(i) && clean;
			clean = ClearFollowerPhysics(i, nullptr, true) && clean;
		}
		return clean;
	}

	bool WantsNativeQuartz(const GakuMotion::Core& core, const GakuMotion::IdolController& controller, int frame)
	{
		return frame >= 0 && core.config.nativeQuartzHelpers &&
			controller.auxDriveMode == GakuMotion::kAuxNormal && !core.player.scrubbing;
	}

	bool CurrentNativeQuartzOutput(const GakuMotion::IdolBoneBinding& binding, int frame)
	{
		const auto& core = GakuMotion::Core::Instance();
		if (binding.animatorWasDisabled || binding.animatorControllerDetached) return false;
		if (binding.actor == core.player.controller.targetActor)
		{
			return WantsNativeQuartz(core, core.player.controller, frame) &&
				g_physicsActor == binding.actor && g_physicsMotionGeneration == core.loadedMotionGeneration &&
				g_physicsSeeks == core.player.SeekCount() &&
				g_burstBridge.HasNativeQuartzOutput(binding, frame);
		}
		const auto& followers = core.ensemble.Followers();
		for (size_t i = 0; i < followers.size() && i < g_followerPhysics.size(); ++i)
		{
			const auto& follower = followers[i];
			const auto& slot = g_followerPhysics[i];
			if (follower.active && follower.player && slot.actor == binding.actor &&
				slot.bindingGeneration == follower.bindingGeneration && slot.seeks == core.player.SeekCount() &&
				WantsNativeQuartz(core, follower.player->controller, frame))
				return g_followerBridge.HasNativeQuartzOutput(i, binding, frame);
		}
		return false;
	}

	void DispatchFollowerPhysics(GakuMotion::Core& core, void* actor, int frame, bool hasUnityFrame, bool filterSceneForces, bool photography)
	{
		const auto& followers = core.ensemble.Followers();
		for (size_t i = 0; i < followers.size(); ++i)
		{
			const auto& follower = followers[i];
			if (!follower.player || !follower.active ||
			    core.sceneActorRegistry.Resolve(follower.actorToken, core.sceneActorRegistry.Epoch()) != actor) continue;
			auto& player = *follower.player;
			auto& ctrl = player.controller;
			auto binding = ctrl.bindings.find(actor);
			if (!core.InjectionAllowed() || !g_motionSceneAllowed || core.ensembleRestoreUnconfirmed ||
			    binding == ctrl.bindings.end() || !binding->second.bindPoseCaptured || !ctrl.CanDriveActor(actor)) return;
			if (g_followerPhysics.size() <= i) g_followerPhysics.resize(i + 1);
			if (core.followerPhysicsStatus.size() <= i) core.followerPhysicsStatus.resize(i + 1);
			auto& slot = g_followerPhysics[i];
			if (slot.frame == frame && slot.actor == actor) return;
            const bool paused = GakuMotion::live_physics_clock::IsTransportPaused(
                core.liveTakeoverActive, core.player.state == GakuMotion::PlaybackState::Paused);
            const int requested = paused ? 0 : core.config.secondaryPhysicsBackend;
            const bool quartz = requested == 2 && ((!photography && core.config.beforeQuartzExperiment) ||
                WantsNativeQuartz(core, ctrl, hasUnityFrame ? frame : -1));
            const bool diagnostics = !photography && core.config.sleeveMuscleDiagnostics;
			if (slot.actor != actor || slot.bindingGeneration != follower.bindingGeneration || slot.backend != requested ||
			    slot.quartz != quartz || slot.diagnostics != diagnostics ||
			    (!paused && (!photography || !core.player.scrubbing) &&
                    (slot.seeks != core.player.SeekCount() || core.player.scrubbing || player.currentTime + .001f < slot.time)))
			{
				if (!ClearFollowerPhysics(i, &player))
				{
					core.ensembleRestoreUnconfirmed = true;
					core.ensembleNotice = "副角色物理恢复未确认，已停止动作注入";
					core.player.Pause();
					g_motionSceneAllowed = false;
					return;
				}
				slot.actor = actor; slot.bindingGeneration = follower.bindingGeneration; slot.backend = requested;
				slot.diagnostic.version = GAKU_PHYSICS_DIAGNOSTICS_VERSION;
				slot.diagnostic.size = sizeof(slot.diagnostic);
				slot.diagnostic.actor = reinterpret_cast<uintptr_t>(actor);
				slot.quartz = quartz; slot.diagnostics = diagnostics;
			}
			slot.frame = frame; slot.seeks = core.player.SeekCount(); slot.time = player.currentTime;
			const auto now = std::chrono::steady_clock::now();
			const float dt = slot.lastTick.time_since_epoch().count() ? std::chrono::duration<float>(now - slot.lastTick).count() : 0.f;
			slot.lastTick = now;
			const bool started = photography || core.player.state == GakuMotion::PlaybackState::Playing || g_followerBridge.State(i).outstanding;
			const bool native = requested == 2 && started && g_followerBridge.Publish(i, binding->second, ctrl, player.currentTime, frame, slot.quartz, slot.diagnostics,
                hasUnityFrame && core.liveTakeoverActive && core.player.state == GakuMotion::PlaybackState::Playing, filterSceneForces);
			const std::string reason = paused ? "transport_paused" : requested == 0 ? "off" : requested == 1 ? "fallback" :
				!started ? "native_waiting_for_playback" : g_followerBridge.State(i).reason == "not_requested" ? g_followerBridge.reason : g_followerBridge.State(i).reason;
			const int actual = GakuMotion::SelectSecondaryPhysicsBackend(requested, native,
                core.liveTakeoverActive || photography, reason, photography && core.config.photographyNativeOnly);
			if (requested == 2 && actual != 1 && slot.actual == 1)
				ReleaseFallbackToNative(slot.fallback, binding->second, ctrl, static_cast<unsigned>(i + 2));
			slot.actual = actual;
			if (slot.actual == 1) PublishFallbackPhysics(core, slot.fallback, binding->second, player, static_cast<unsigned>(i + 2), dt, frame);
			core.followerPhysicsStatus[i] = paused ? "动作已暂停" : slot.actual == 2 ? "原生运行中" :
				slot.actual == 0 ? (requested == 2 ? "等待原生任务" : "已关闭") :
				reason == "native_pending_stale" ? "内建（等待原生任务）" :
				reason == "native_pending" || reason == "native_waiting_for_playback" ? "内建（原生待确认）" :
				reason == "fallback" ? "内建运行中" : "内建（" + reason + "）";

			if (reason != slot.reason)
			{
				slot.reason = reason;
				if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][FollowerPhysics] slot=%zu actor=%p requested=%d actual=%d reason=%s", i + 2, actor, requested, slot.actual, reason.c_str());
			}
			return;
		}
	}


    // One bounded summary per bound role, including roles whose callbacks have
    // never arrived. Counters are per context and are not proof of success on
    // their own; the confirmed native result is reported separately.
    void RecordEnsemblePhysicsHealth(GakuMotion::Core& core)
    {
        static bool wasPlaying = false;
        if (!g_hostContext.logInfo || core.config.secondaryPhysicsBackend != 2 ||
            core.player.state != GakuMotion::PlaybackState::Playing || core.player.scrubbing)
        {
            wasPlaying = false;
            return;
        }
        static auto next = std::chrono::steady_clock::time_point{};
        static uint64_t previousSession{};
        static int previousSeeks = -1;
        static bool previousQuartz = false;
        const bool requestedQuartz = core.config.beforeQuartzExperiment;
        const int seeks = core.player.SeekCount();
        const bool changed = !wasPlaying || previousSession != core.injectionSession ||
            previousSeeks != seeks || previousQuartz != requestedQuartz;
        const auto now = std::chrono::steady_clock::now();
        if (!changed && now < next) return;
        wasPlaying = true;
        previousSession = core.injectionSession;
        previousSeeks = seeks;
        previousQuartz = requestedQuartz;
        next = now + std::chrono::seconds(10);
        SYSTEMTIME wall{};
        GetLocalTime(&wall);
        auto log = [&](size_t role, bool observed, bool active, int actual, const char* reason,
                       const GbbStatus& status, const GbbPerf& perf, bool identity, bool publishedQuartz, bool aligned) {
            const bool paired = publishedQuartz && actual == 2 && identity && status.injected && status.writes;
            g_hostContext.logInfo("[GakuMotion][EnsemblePhysicsHealth] slot=%zu observed=%d active=%d actual=%d reason=%s state=%u injected=%u writes=%u sequence=%llu matched=%llu failed=%llu swing=%llu native=%llu expired=%llu identity_skips=%llu actor_matches=%d clock_active=%d clock_fault=%d live_paused=%d before_quartz_requested=%d paired=%d source_frame=%d render_pose_aligned=%d seeks=%d motion_time=%.3f live_time=%.3f time=%04u-%02u-%02uT%02u:%02u:%02u.%03u",
                role, int(observed), int(active), actual, reason, status.state, status.injected, status.writes,
                static_cast<unsigned long long>(status.sequence), static_cast<unsigned long long>(status.matched_passes),
                static_cast<unsigned long long>(status.failed_passes), static_cast<unsigned long long>(status.swing_calls),
                static_cast<unsigned long long>(perf.native_passes), static_cast<unsigned long long>(perf.expired_skips),
                static_cast<unsigned long long>(perf.identity_skips), int(identity), int(core.liveActorClockActive),
                int(core.liveActorClockFault), int(core.liveObservation.paused), int(requestedQuartz),
                int(requestedQuartz && paired), actual == 2 && identity ? status.source_frame : -1,
                int(actual == 2 && identity && aligned), seeks, core.player.currentTime, core.liveObservation.time, wall.wYear, wall.wMonth, wall.wDay,
                wall.wHour, wall.wMinute, wall.wSecond, wall.wMilliseconds);
        };
        void* primary = core.player.controller.targetActor;
        if (primary) {
            const bool observed = g_physicsActor == primary;
            const GbbStatus emptyStatus{}; const GbbPerf emptyPerf{};
            const auto& status = observed ? g_burstBridge.status : emptyStatus;
            const auto& perf = observed ? g_burstBridge.perf : emptyPerf;
            log(1, observed, observed, observed ? g_physicsActual : 0,
                observed ? g_burstBridge.reason.c_str() : "awaiting_callback", status, perf,
                observed && status.actor == primary, observed && g_physicsBeforeQuartz, g_burstBridge.renderPoseAligned);
        }
        const auto& followers = core.ensemble.Followers();
        for (size_t i=0; i<followers.size(); ++i) {
            const auto& follower=followers[i];
            if (!follower.player || !follower.actorToken) continue;
            const bool observed = i < g_followerPhysics.size() &&
                g_followerPhysics[i].actor == follower.player->controller.targetActor &&
                g_followerPhysics[i].bindingGeneration == follower.bindingGeneration;
            const GbbStatus emptyStatus{}; const GbbPerf emptyPerf{};
            const auto& bridge = g_followerBridge.State(i);
            const auto& status = observed ? bridge.status : emptyStatus;
            const auto& perf = observed ? bridge.perf : emptyPerf;
            log(i+2, observed, follower.active, observed ? g_followerPhysics[i].actual : 0,
                observed ? g_followerPhysics[i].reason.c_str() : "awaiting_callback", status, perf,
                observed && status.actor == follower.player->controller.targetActor,
                observed && g_followerPhysics[i].quartz, bridge.renderPoseAligned);
        }
    }

	void ClearSecondaryPhysics(bool abandonedScene = false)
	{
		if (abandonedScene) g_capturePhysicsUnconfirmed = !AbandonFollowerPhysics();
		else if (g_fallbackPhysics.HasCaptureWrites() || g_burstBridge.HasCaptureInput())
			g_capturePhysicsUnconfirmed = true;
		g_burstBridge.Clear();
		g_fallbackPhysics.Clear();
		g_physicsDiagnostic = {};
		g_physicsActual = 0;
		g_physicsFrame = -1;
		g_physicsActor = nullptr;
		g_physicsMotionGeneration = 0;
		g_physicsSeeks = -1;
		g_physicsBeforeQuartz = g_physicsSleeveDiagnostics = false;
		g_physicsTime = -1.0f;
		g_physicsLastTick = {};
	}

	bool ReleaseActorSecondaryPhysics(GakuMotion::Core& core, void* actor, uint64_t token, bool departed)
	{
		bool clean = true;
		const auto& followers = core.ensemble.Followers();
		const size_t slotCount = (std::max)(g_followerPhysics.size(), followers.size());
		for (size_t i = 0; i < slotCount; ++i)
		{
			const bool hasPhysicsSlot = i < g_followerPhysics.size();
			const bool hasFollowerSlot = i < followers.size();
			const bool matchesActor = actor && hasPhysicsSlot && g_followerPhysics[i].actor == actor;
			const bool matchesFollower = hasFollowerSlot &&
				((token != 0 && followers[i].actorToken == token) ||
				 (actor && followers[i].player && followers[i].player->controller.targetActor == actor));
			if (!matchesActor && !matchesFollower) continue;

			if (!departed && !RestoreFollowerClock(i))
			{
				g_capturePhysicsUnconfirmed = true;
				clean = false;
				continue;
			}
			if (departed)
			{
				ResetFollowerClock(i);
			}
			GakuMotion::MotionPlayer* followerPlayer = hasFollowerSlot ? followers[i].player.get() : nullptr;
			if (hasPhysicsSlot)
			{
				clean = ClearFollowerPhysics(i, followerPlayer, departed) && clean;
			}
			else
			{
				if (!departed && !g_followerBridge.ClearForCapture(i))
				{
					g_capturePhysicsUnconfirmed = true;
					clean = false;
					continue;
				}
				if (!g_followerBridge.Clear(i))
				{
					g_capturePhysicsUnconfirmed = true;
					clean = false;
				}
			}
		}

		const bool hasSoloPhysics = g_physicsActor != nullptr || g_fallbackPhysics.HasCaptureWrites() ||
			g_burstBridge.HasCaptureInput();
		const bool matchesSolo = (actor && g_physicsActor == actor) ||
			(actor && core.IsTargetActor(actor) && hasSoloPhysics);
		if (matchesSolo)
		{
			if (!departed)
			{
				const bool fallbackClean = !g_fallbackPhysics.HasCaptureWrites() ||
					g_fallbackPhysics.RestoreForCapture(core.player.controller);
				const bool bridgeClean = !g_burstBridge.HasCaptureInput() || g_burstBridge.ClearForCapture();
				if (!fallbackClean || !bridgeClean)
				{
					g_capturePhysicsUnconfirmed = true;
					return false;
				}
			}
			if (g_burstBridge.HasCaptureInput()) g_burstBridge.Clear();
			g_fallbackPhysics.Clear();
			g_physicsDiagnostic = {};
			g_physicsActual = 0;
			g_physicsFrame = -1;
			g_physicsActor = nullptr;
			g_physicsMotionGeneration = 0;
			g_physicsSeeks = -1;
			g_physicsBeforeQuartz = g_physicsSleeveDiagnostics = false;
			g_physicsTime = -1.0f;
			g_physicsReason.clear();
			g_physicsLastTick = {};
		}
		return clean;
	}

	HMODULE g_gameAssembly{nullptr};

	// Typedefs for IL2CPP exported APIs
	using Il2CppDomainGetFn = void* (*)();
	using Il2CppDomainAssemblyOpenFn = void* (*)(void* domain, const char* name);
	using Il2CppAssemblyGetImageFn = void* (*)(void* assembly);
	using Il2CppClassFromNameFn = void* (*)(void* image, const char* namespaze, const char* name);
	using Il2CppClassGetParentFn = void* (*)(void* klass);
	using Il2CppClassGetTypeFn = void* (*)(void* klass);
	using Il2CppTypeGetObjectFn = void* (*)(void* type);
	using Il2CppClassGetFieldsFn = void* (*)(void* klass, void** iter);
	using Il2CppFieldGetNameFn = const char* (*)(void* field);
	using Il2CppFieldGetOffsetFn = int(*)(void* field);

	struct Il2CppMethodInfo
	{
		void* methodPointer;
	};

	using Il2CppClassGetMethodFromNameFn = Il2CppMethodInfo* (*)(void* klass, const char* name, int argsCount);

	Il2CppDomainGetFn il2cpp_domain_get = nullptr;
	Il2CppDomainAssemblyOpenFn il2cpp_domain_assembly_open = nullptr;
	Il2CppAssemblyGetImageFn il2cpp_assembly_get_image = nullptr;
	Il2CppClassFromNameFn il2cpp_class_from_name = nullptr;
	Il2CppClassGetParentFn il2cpp_class_get_parent = nullptr;
	Il2CppClassGetMethodFromNameFn il2cpp_class_get_method_from_name = nullptr;
	Il2CppClassGetTypeFn il2cpp_class_get_type = nullptr;
	Il2CppTypeGetObjectFn il2cpp_type_get_object = nullptr;
	Il2CppClassGetFieldsFn il2cpp_class_get_fields = nullptr;
	Il2CppFieldGetNameFn il2cpp_field_get_name = nullptr;
	Il2CppFieldGetOffsetFn il2cpp_field_get_offset = nullptr;

	void* g_campusActorControllerKlass = nullptr;
	void* g_campusVirtualActorControllerKlass = nullptr;
	void* g_transformKlass = nullptr;
	void* g_animatorKlass = nullptr;
	void* g_componentKlass = nullptr;
	void* g_playableDirectorKlass = nullptr;
	void* g_lookAtControllerKlass = nullptr;

	void* g_animatorTypeObj = nullptr;
	// il2cpp_type_get_object() hands back a managed System.Type, which belongs to
	// the Unity main thread. Runtime-ready may arrive on a loader worker, so the
	// request is deferred to the next actor tick instead of being built here.
	std::atomic<bool> g_pendingAnimatorTypeObj{false};
	std::atomic<bool> g_pendingTransformTypeObj{false};
	std::atomic<bool> g_pendingFaceModelTypeObj{false};
	void* g_faceModelClass = nullptr;
	void* g_faceModelTypeObj = nullptr;
	int (*g_faceShapeCount)(void*) = nullptr;
	void* (*g_faceShapeName)(void*, int) = nullptr;
	float (*g_faceShapeWeight)(void*, int) = nullptr;
	void (*g_setFaceShapeWeight)(void*, int, float) = nullptr;
	GakuMotion::FaceRuntimeAccess g_faceRuntime;
	std::unordered_set<void*> g_blinkUnavailableClasses, g_highlightUnavailableClasses;
	int g_actorAnimatorFieldOffset = -1;

	// Unity Transform & Animator method pointers
	using GetBoneTransformFn = void* (*)(void*, int);
	using AnimatorGetBoneTransformFn = void* (*)(void*, int);
	using GetComponentFn = void* (*)(void*, void*);
	using GetLocalPosFn = void (*)(void*, float*);
	using SetLocalPosFn = void (*)(void*, float, float, float);
	using GetLocalRotFn = void (*)(void*, float*);
	using SetLocalRotFn = void (*)(void*, float, float, float, float);

	GetBoneTransformFn g_getBoneTransform = nullptr;
	AnimatorGetBoneTransformFn g_animatorGetBoneTransform = nullptr;
	GakuRuntime::SafeBoneLookup g_safeBones;
	GetComponentFn g_getComponentNative = nullptr;
	GetComponentFn g_getComponentInChildrenNative = nullptr;
	GetComponentFn g_getComponentInParentNative = nullptr;
	using GetParentNativeFn = void* (*)(void* transform);
	GetParentNativeFn g_getParentNative = nullptr;

	static std::unordered_map<void*, void*> g_actorAnimatorMap;

	void HelperClearActorAnimatorCache()
	{
		g_actorAnimatorMap.clear();
	}

	void HelperEraseActorAnimatorCache(void* actor)
	{
		if (actor) g_actorAnimatorMap.erase(actor);
	}

	void* HelperGetActorAnimator(void* actor)
	{
		if (!actor) return nullptr;
		void* resolved = nullptr;

		// 1. Try Component.GetComponentInChildren(Animator)
		if (g_getComponentInChildrenNative && g_animatorTypeObj)
		{
			resolved = g_getComponentInChildrenNative(actor, g_animatorTypeObj);
		}

		// 2. Try Component.GetComponent(Animator)
		if (!resolved && g_getComponentNative && g_animatorTypeObj)
		{
			resolved = g_getComponentNative(actor, g_animatorTypeObj);
		}

		// 3. Try Component.GetComponentInParent(Animator)
		if (!resolved && g_getComponentInParentNative && g_animatorTypeObj)
		{
			resolved = g_getComponentInParentNative(actor, g_animatorTypeObj);
		}

		// 4. Try direct field offset if resolved
		if (!resolved && g_actorAnimatorFieldOffset > 0)
		{
			resolved = *reinterpret_cast<void**>(reinterpret_cast<char*>(actor) + g_actorAnimatorFieldOffset);
		}

		// 5. Try from Hips (bone 0) climbing up parents to find Animator
		if (!resolved && g_getBoneTransform)
		{
			void* hips = g_safeBones.ActorBone(actor, 0);
			if (hips && g_getComponentInParentNative && g_animatorTypeObj)
			{
				resolved = g_getComponentInParentNative(hips, g_animatorTypeObj);
			}
			void* cur = hips;
			for (int depth = 0; cur && depth < 6 && !resolved; ++depth)
			{
				if (g_getComponentNative && g_animatorTypeObj)
				{
					resolved = g_getComponentNative(cur, g_animatorTypeObj);
				}
				if (resolved) break;
				cur = g_getParentNative ? g_getParentNative(cur) : nullptr;
			}
		}

		if (resolved)
		{
			auto it = g_actorAnimatorMap.find(actor);
			if (g_hostContext.logInfo && (it == g_actorAnimatorMap.end() || it->second != resolved))
			{
				g_hostContext.logInfo("[GakuMotion] Resolved Animator=%p for Actor=%p", resolved, actor);
			}
			g_actorAnimatorMap[actor] = resolved;
		}

		return resolved;
	}

	void* HelperGetBoneTransform(void* actor, int boneId)
	{
		if (!actor) return nullptr;

		if (void* result = g_safeBones.ActorBone(actor, boneId)) return result;
		return g_safeBones.AnimatorBone(HelperGetActorAnimator(actor), boneId);
	}

	// IL2CPP struct memory layout for Vector3 and Quaternion
	struct UnityVector3
	{
		float x, y, z;
	};

	struct UnityQuaternion
	{
		float x, y, z, w;
	};

	using GetLocalPositionNativeFn = UnityVector3(*)(void* transform);
	using SetLocalPositionNativeFn = void(*)(void* transform, UnityVector3 pos);
	using GetLocalRotationNativeFn = UnityQuaternion(*)(void* transform);
	using SetLocalRotationNativeFn = void(*)(void* transform, UnityQuaternion rot);
	using GetPositionNativeFn = UnityVector3(*)(void* transform);
	using SetPositionNativeFn = void(*)(void* transform, UnityVector3 pos);
	using GetRotationNativeFn = UnityQuaternion(*)(void* transform);
	using SetRotationNativeFn = void(*)(void* transform, UnityQuaternion rot);
	using GetComponentTransformNativeFn = void* (*)(void* component);
	using SetComponentEnabledNativeFn = void(*)(void* component, bool enabled);
	using GetComponentEnabledNativeFn = bool(*)(void* component);
	using AnimatorRebindNativeFn = void(*)(void* animator);
	using GetAnimatorControllerNativeFn = void* (*)(void* animator);
	using SetAnimatorControllerNativeFn = void(*)(void* animator, void* controller);
	using PlayableDirectorPauseNativeFn = void(*)(void* director);
	using GetChildCountNativeFn = int(*)(void* transform);
	using GetChildNativeFn = void* (*)(void* transform, int index);
	using GetNameNativeFn = void* (*)(void* obj);

	GetLocalPositionNativeFn g_getPosNative = nullptr;
	SetLocalPositionNativeFn g_setPosNative = nullptr;
	GetLocalRotationNativeFn g_getRotNative = nullptr;
	SetLocalRotationNativeFn g_setRotNative = nullptr;
	GetPositionNativeFn g_getWorldPosNative = nullptr;
	GetPositionNativeFn g_getLossyScaleNative = nullptr;
	SetPositionNativeFn g_setWorldPosNative = nullptr;
	GetRotationNativeFn g_getWorldRotNative = nullptr;
	SetRotationNativeFn g_setWorldRotNative = nullptr;
	GetComponentTransformNativeFn g_getComponentTransformNative = nullptr;
	SetComponentEnabledNativeFn g_setAnimatorEnabledNative = nullptr;
	GetComponentEnabledNativeFn g_getAnimatorEnabledNative = nullptr;
	AnimatorRebindNativeFn g_animatorRebindNative = nullptr;
	GetAnimatorControllerNativeFn g_getAnimatorControllerNative = nullptr;
	SetAnimatorControllerNativeFn g_setAnimatorControllerNative = nullptr;
	PlayableDirectorPauseNativeFn g_pauseDirectorNative = nullptr;
	GetChildCountNativeFn g_getChildCountNative = nullptr;
	GetChildNativeFn g_getChildNative = nullptr;
	GetNameNativeFn g_getNameNative = nullptr;

	// Scene is an int handle; injected accessors make its struct ABI explicit.
	void* g_gameObjectKlass = nullptr;
	void* (*g_getGameObjectTransformNative)(void*) = nullptr;
	void* g_transformTypeObj = nullptr;
	void* (*g_getGameObjectNative)(void*, void*) = nullptr;
	void (*g_getSceneNative)(void*, int*, void*) = nullptr;
	int (*g_getSceneValueNative)(void*, void*) = nullptr;
	void* (*g_getSceneNameNative)(int, void*) = nullptr;
	int g_currentSceneHandle = INT_MIN;
	bool g_motionSceneAllowed = false;
	std::string g_currentSceneName;
#ifdef GKMOTION_ENABLE_SHOE_MESH_PROBE
	// Obtained from the actual scene-name API when this actor's scene changes.
	// Kept separate from the custom-motion write/takeover policy.
	std::string g_shoeProbeSceneName;
#endif
	bool g_restoringNative = false;
	const void* g_captureAnimatorUpdateMethod = nullptr;
	const void* g_activeSceneMethod = nullptr;
	bool g_activeSceneVerified = false;
	std::atomic<bool> g_pendingProtectionFault{false};
	int g_verifiedActiveSceneHandle = 0;
	GakuMotion::injection::OwnerSnapshot g_sceneOwner, g_boundSceneOwner;
	GakuMotion::live_takeover::Api g_liveApi;
	GakuMotion::live_audio::Api g_liveAudioApi;
	GakuMotion::live_takeover::ViewingGate g_liveViewingGate;
	GakuMotion::live_takeover::Driver g_liveDriver;
	constexpr int LiveRosterExitRequest = 3;
	std::atomic<bool> g_liveTakeoverEnabled{false};
	uintptr_t g_liveTakeoverOwner = 0, g_lastLiveActorOwner = 0;
	int g_liveTakeoverScene = 0, g_lastLiveActorScene = 0;
	std::chrono::steady_clock::time_point g_lastLiveActorTime{};
	std::string g_verifiedOwnerSceneName;

	bool HelperCanDriveActor(void* actor)
	{
		if (g_restoringNative) return true;
		if (!actor || !g_activeSceneVerified || !g_motionSceneAllowed ||
			!GakuMotion::Core::Instance().InjectionAllowed() || !g_getGameObjectNative) return false;
		void* go = g_getGameObjectNative(actor, nullptr);
		int scene = 0;
		if (go && g_getSceneNative) g_getSceneNative(go, &scene, nullptr);
		else if (go && g_getSceneValueNative) scene = g_getSceneValueNative(go, nullptr);
		return g_sceneOwner.OwnsActor(scene);
	}
	bool HelperCanPlay() { return GakuMotion::Core::Instance().PrepareInjection(); }

	struct Il2CppString
	{
		void* klass;
		void* monitor;
		int32_t length;
		wchar_t chars[1];
	};

	static std::string Il2CppStringToUtf8(void* strObj)
	{
		if (!strObj) return "<null>";
		auto s = reinterpret_cast<Il2CppString*>(strObj);
		if (!s || s->length <= 0) return "";
		int size = WideCharToMultiByte(CP_UTF8, 0, s->chars, s->length, nullptr, 0, nullptr, nullptr);
		if (size <= 0) return "<conv_err>";
		std::string res(size, '\0');
		WideCharToMultiByte(CP_UTF8, 0, s->chars, s->length, res.data(), size, nullptr, nullptr);
		return res;
	}

	void* HelperGetFaceModel(void* actor)
	{
		if (!actor || !g_faceModelTypeObj || !g_getComponentInChildrenNative) return nullptr;
		return g_getComponentInChildrenNative(actor, g_faceModelTypeObj);
	}

	uint64_t HelperFaceQpcTicks()
	{
		LARGE_INTEGER ticks{};
		QueryPerformanceCounter(&ticks);
		return static_cast<uint64_t>(ticks.QuadPart);
	}

	int (*g_faceUnityFrame)(){nullptr};

	std::string HelperGetFaceShapeName(void* model, int index)
	{
		return g_faceShapeName ? Il2CppStringToUtf8(g_faceShapeName(model, index)) : "";
	}

	void* HelperGetFacial(void* actor) { return g_faceRuntime.Facial(actor); }

	bool HelperReadBlink(void* facial, bool& useBlink, bool& autoDisabled)
	{
		const bool ok = g_faceRuntime.ReadBlink(facial, useBlink, autoDisabled);
		if (!ok && g_hostContext.logWarn)
		{
			void* klass = g_faceRuntime.objectClass ? g_faceRuntime.objectClass(facial) : nullptr;
			if (g_blinkUnavailableClasses.insert(klass).second)
				g_hostContext.logWarn("[GakuMotion][Face] Blink fields unavailable; facial weights remain playable");
		}
		return ok;
	}

	bool HelperWriteBlink(void* facial, bool useBlink, bool autoDisabled)
	{
		const bool ok = g_faceRuntime.WriteBlink(facial, useBlink, autoDisabled);
		if (!ok && g_hostContext.logWarn)
		{
			void* klass = g_faceRuntime.objectClass ? g_faceRuntime.objectClass(facial) : nullptr;
			if (g_blinkUnavailableClasses.insert(klass).second)
				g_hostContext.logWarn(
					"[GakuMotion][Face] Blink fields cannot be written; native blink configuration retained");
		}
		return ok;
	}

	void HelperBeginFaceBinding()
	{
		g_blinkUnavailableClasses.clear();
		g_highlightUnavailableClasses.clear();
	}

	bool HelperRefreshHighlight(void* actor)
	{
		const bool ok = g_faceRuntime.RefreshHighlight(actor);
		if (!ok && g_hostContext.logWarn)
		{
			void* klass = g_faceRuntime.objectClass ? g_faceRuntime.objectClass(actor) : nullptr;
			if (g_highlightUnavailableClasses.insert(klass).second)
				g_hostContext.logWarn(
					"[GakuMotion][Face] Highlight refresh unavailable or raised a managed exception; native component remains enabled");
		}
		return ok;
	}

	std::string HelperGetActorName(void* actor)
	{
		if (!actor) return "";
		if (g_getGameObjectNative && g_getNameNative)
		{
			void* go = g_getGameObjectNative(actor, nullptr);
			if (go)
			{
				std::string name = Il2CppStringToUtf8(g_getNameNative(go));
				if (!name.empty()) return name;
			}
		}
		if (g_getNameNative)
		{
			std::string name = Il2CppStringToUtf8(g_getNameNative(actor));
			if (!name.empty()) return name;
		}
		return "";
	}

	static std::string FaceNameFromMaterials(void* model);
	std::string HelperGetFaceModelName(void* model, bool reportBinding);
	std::string HelperGetFaceModelName(void* model) { return HelperGetFaceModelName(model, false); }


	std::string HelperGetFaceModelName(void* model, bool reportBinding)
	{
		// VLActorFaceModel is an existing Component. Use the same confirmed
		// Unity Component/Object methods as actor naming, without new hooks.
		if (!model || !g_getGameObjectNative || !g_getNameNative || !g_componentKlass ||
			!g_faceRuntime.objectClass || !g_faceRuntime.parentClass) return "";
		bool component = false;
		void* klass = g_faceRuntime.objectClass(model);
		for (int depth = 0; klass && depth < 64; ++depth, klass = g_faceRuntime.parentClass(klass))
			if (klass == g_componentKlass) { component = true; break; }
		if (!component) return "";
		void* go = g_getGameObjectNative(model, nullptr);
		if (!go) return "";
		const std::string objectName = Il2CppStringToUtf8(g_getNameNative(go));
		std::string identity = GakuMotion::face_identity::FacePrefab(objectName);
		const char* source = "component";
		if (identity.empty() && g_getComponentTransformNative && g_getParentNative)
		{
			void* transform = g_getComponentTransformNative(model);
			for (int depth = 0; transform && depth < 16; ++depth)
			{
				transform = g_getParentNative(transform);
				if (!transform) break;
				identity = GakuMotion::face_identity::FacePrefab(Il2CppStringToUtf8(g_getNameNative(transform)));
				if (!identity.empty()) break;
			}
			source = "prefab_ancestor";
		}
		if (identity.empty())
		{
			identity = FaceNameFromMaterials(model);
			source = "face_material_base_map";
		}
		if (reportBinding && !identity.empty())
			GM_INFO("[GakuMotion][FaceIdentity] component=%s actual_face=%s source=%s",
				objectName.c_str(), identity.c_str(), source);
		return identity.empty() ? objectName : identity;
	}

	void ProbeTransformHierarchy(void* rootTransform, const char* label, int depth = 0, int maxDepth = 3)
	{
		if (!rootTransform || depth > maxDepth) return;
		std::string indent(depth * 2, ' ');
		std::string name = "<unknown>";
		if (g_getNameNative)
		{
			name = Il2CppStringToUtf8(g_getNameNative(rootTransform));
		}
		if (g_hostContext.logInfo)
		{
			g_hostContext.logInfo("[GakuMotion][BoneTree][%s] %s- %s (ptr=%p)", label, indent.c_str(), name.c_str(),
			                      rootTransform);
		}
		if (g_getChildCountNative && g_getChildNative)
		{
			int count = g_getChildCountNative(rootTransform);
			for (int i = 0; i < count; ++i)
			{
				void* child = g_getChildNative(rootTransform, i);
				ProbeTransformHierarchy(child, label, depth + 1, maxDepth);
			}
		}
	}

	int HelperGetChildCount(void* transform)
	{
		if (!transform || !g_getChildCountNative) return 0;
		return g_getChildCountNative(transform);
	}

	void* HelperGetChild(void* transform, int index)
	{
		if (!transform || !g_getChildNative) return nullptr;
		return g_getChildNative(transform, index);
	}

	std::string HelperGetTransformName(void* transform)
	{
		if (!transform || !g_getNameNative) return "";
		return Il2CppStringToUtf8(g_getNameNative(transform));
	}

	void HelperGetLocalPos(void* transform, float* outPos)
	{
		if (g_getPosNative && transform && outPos)
		{
			UnityVector3 v = g_getPosNative(transform);
			outPos[0] = v.x;
			outPos[1] = v.y;
			outPos[2] = v.z;
		}
	}

	void HelperSetLocalPos(void* transform, float x, float y, float z)
	{
		if (g_setPosNative && transform)
		{
			UnityVector3 v{x, y, z};
			g_setPosNative(transform, v);
		}
	}

	void HelperGetLocalRot(void* transform, float* outRot)
	{
		if (g_getRotNative && transform && outRot)
		{
			UnityQuaternion q = g_getRotNative(transform);
			outRot[0] = q.x;
			outRot[1] = q.y;
			outRot[2] = q.z;
			outRot[3] = q.w;
		}
	}

	void HelperSetLocalRot(void* transform, float x, float y, float z, float w)
	{
		if (g_setRotNative && transform)
		{
			UnityQuaternion q{x, y, z, w};
			g_setRotNative(transform, q);
		}
	}

	void HelperGetWorldPos(void* transform, float* outPos)
	{
		if (g_getWorldPosNative && transform && outPos)
		{
			UnityVector3 v = g_getWorldPosNative(transform);
			outPos[0] = v.x;
			outPos[1] = v.y;
			outPos[2] = v.z;
		}
	}

	void HelperSetWorldPos(void* transform, float x, float y, float z)
	{
		if (g_setWorldPosNative && transform)
		{
			UnityVector3 v{x, y, z};
			g_setWorldPosNative(transform, v);
		}
	}

	void HelperGetWorldRot(void* transform, float* outRot)
	{
		if (g_getWorldRotNative && transform && outRot)
		{
			UnityQuaternion q = g_getWorldRotNative(transform);
			outRot[0] = q.x;
			outRot[1] = q.y;
			outRot[2] = q.z;
			outRot[3] = q.w;
		}
	}

	void HelperSetWorldRot(void* transform, float x, float y, float z, float w)
	{
		if (g_setWorldRotNative && transform)
		{
			UnityQuaternion q{x, y, z, w};
			g_setWorldRotNative(transform, q);
		}
	}

	void* HelperGetComponentTransform(void* component)
	{
		if (g_getComponentTransformNative && component)
		{
			return g_getComponentTransformNative(component);
		}
		return nullptr;
	}

	void* HelperGetGameObjectTransform(void* go)
	{
		if (g_getGameObjectTransformNative && go)
		{
			return g_getGameObjectTransformNative(go);
		}
		return nullptr;
	}

	void HelperSetAnimatorEnabled(void* animator, bool enabled)
	{
		if (g_setAnimatorEnabledNative && animator)
		{
			g_setAnimatorEnabledNative(animator, enabled);
		}
	}

	bool HelperGetAnimatorEnabled(void* animator)
	{
		return animator && g_getAnimatorEnabledNative && g_getAnimatorEnabledNative(animator);
	}

	void HelperAnimatorRebind(void* animator)
	{
		if (g_animatorRebindNative && animator)
		{
			g_animatorRebindNative(animator);
		}
	}

	void* HelperGetAnimatorController(void* animator)
	{
		if (g_getAnimatorControllerNative && animator)
		{
			return g_getAnimatorControllerNative(animator);
		}
		return nullptr;
	}

	void HelperSetAnimatorController(void* animator, void* controller)
	{
		if (g_setAnimatorControllerNative && animator)
		{
			g_setAnimatorControllerNative(animator, controller);
		}
	}

	void HelperPauseDirector(void* director)
	{
		if (g_pauseDirectorNative && director)
		{
			g_pauseDirectorNative(director);
		}
	}

	// -----------------------------------------------------------------------------
	// The host owns UTF-16 paths; all Motion string paths are UTF-8. Filesystem
	// streams use MotionPathFromUtf8 rather than the Windows ANSI code page.
	// -----------------------------------------------------------------------------
	std::string WidePathToNarrow(const wchar_t* wide)
	{
		if (!wide || !*wide) return std::string();
		std::string out;
		if (!GakuMotion::windows_path::ToUtf8(wide, out)) return {};
		return out;
	}

	std::wstring ToWide(const std::string& text, UINT codePage)
	{
		if (text.empty()) return {};
		if (codePage != CP_UTF8) return {};
		std::wstring out;
		if (!GakuMotion::windows_path::FromUtf8(text, out)) return {};
		return out;
	}

	std::string g_importLog;
	uint64_t g_importLogReadOffset{0};
	std::string g_importPendingLine;
	uint64_t g_fileDialogTicket{0};

	constexpr char kPluginVersion[] = "0.2.2+fork.4.6.22-web";
	GakuMotion::webpanel::Bridge* g_webPanelBridge = nullptr;
	void ReleasePendingFileDialog()
	{
		const auto ticket = g_fileDialogTicket;
		g_fileDialogTicket = 0;
		if (ticket && GakuMotion::host::fileDialog.release)
			GakuMotion::host::fileDialog.release(GakuMotion::host::fileDialog.context, ticket);
	}

	bool BeginMotionFile(int kind, std::string& notice)
	{
		const auto& service = GakuMotion::host::fileDialog;
		if (!service.beginOpen || !service.poll || !service.release)
		{
			notice = "GakuLoader 文件选择服务不可用，请更新宿主或输入完整文件路径";
			return false;
		}
		if (g_fileDialogTicket)
		{
			notice = "已有文件选择请求正在进行";
			return false;
		}
		const GakuFileFilter filter = kind == 0 ? GakuFileFilter{L"VMD motion", L"*.vmd"}
			: kind == 2 ? GakuFileFilter{L"Camera VMD / GKCAM", L"*.vmd;*.gkcamera"}
			: GakuFileFilter{L"WAV audio", L"*.wav"};
		const GakuFileDialogRequest request{GAKU_SERVICE_VERSION, sizeof(GakuFileDialogRequest),
			kind == 0 ? L"选择 VMD 动作" : kind == 2 ? L"选择镜头文件" : L"选择 WAV 音频", 1, &filter};
		uint64_t ticket = 0;
		const auto status = service.beginOpen(service.context, &request, &ticket);
		if (status != GAKU_OK || !ticket)
		{
			char detail[128]{};
			std::snprintf(detail, sizeof(detail), "文件选择请求失败 (status=%d)", status);
			notice = detail;
			return false;
		}
		g_fileDialogTicket = ticket;
		notice.clear();
		return true;
	}

	int PollMotionFile(std::string& path, std::string& notice)
	{
		const auto& service = GakuMotion::host::fileDialog;
		if (!g_fileDialogTicket || !service.poll)
		{
			notice = "文件选择请求已失效";
			ReleasePendingFileDialog();
			return GAKU_FILE_DIALOG_FAILED;
		}
		GakuFileDialogResult result{};
		auto status = service.poll(service.context, g_fileDialogTicket, sizeof(result), &result, 0, nullptr);
		if (status == GAKU_OK && result.state == GAKU_FILE_DIALOG_PENDING) return GAKU_FILE_DIALOG_PENDING;
		if (status == GAKU_OK && result.state == GAKU_FILE_DIALOG_ACCEPTED)
		{
			// The host supplies UTF-8 including NUL. Bound allocation even for an
			// invalid provider result; the GUI separately refuses truncation.
			if (result.requiredBytes == 0 || result.requiredBytes > 1024 * 1024) status = GAKU_E_SIZE;
			else
			{
				std::string selected(result.requiredBytes, '\0');
				status = service.poll(service.context, g_fileDialogTicket, sizeof(result), &result,
					static_cast<uint32_t>(selected.size()), selected.data());
				if (status == GAKU_OK && result.state == GAKU_FILE_DIALOG_ACCEPTED && selected.back() == '\0')
				{
					selected.resize(std::strlen(selected.c_str()));
					path = std::move(selected);
					notice.clear();
					ReleasePendingFileDialog();
					return GAKU_FILE_DIALOG_ACCEPTED;
				}
				if (status == GAKU_OK) status = GAKU_E_INTERNAL;
			}
		}
		if (status == GAKU_OK && result.state == GAKU_FILE_DIALOG_CANCELLED)
		{
			notice.clear();
			ReleasePendingFileDialog();
			return GAKU_FILE_DIALOG_CANCELLED;
		}
		char detail[160]{};
		std::snprintf(detail, sizeof(detail), "文件选择失败 (status=%d, HRESULT=0x%08X)",
			status, static_cast<unsigned int>(result.osError));
		notice = detail;
		GakuMotion::host::Warn("[GakuMotion][FileDialog] %s", detail);
		ReleasePendingFileDialog();
		return GAKU_FILE_DIALOG_FAILED;
	}

	bool PickMotionFile(int kind, std::string& result)
	{
		wchar_t buffer[32768]{};
		OPENFILENAMEW dialog{};
		dialog.lStructSize = sizeof(dialog);
		// Legacy Localify owns a real desktop window. Avoid accidentally owning
		// the dialog to another process if focus changed before this callback.
		dialog.hwndOwner = FindWindowW(L"Gakumas Localify", L"Gakumas Config GUI");
		if (!dialog.hwndOwner)
		{
			HWND foreground = GetForegroundWindow();
			DWORD process = 0;
			if (foreground) GetWindowThreadProcessId(foreground, &process);
			if (process == GetCurrentProcessId()) dialog.hwndOwner = foreground;
		}
		dialog.lpstrFile = buffer;
		dialog.nMaxFile = static_cast<DWORD>(std::size(buffer));
		dialog.lpstrFilter = kind == 0
			                     ? L"VMD motion\0*.vmd\0\0"
			                     : kind == 2
			                     ? L"Camera VMD / GKCAM\0*.vmd;*.gkcamera\0\0"
			                     : L"WAV audio\0*.wav\0\0";
		dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
		if (!GetOpenFileNameW(&dialog))
		{
			const DWORD error = CommDlgExtendedError();
			if (error && g_hostContext.logWarn)
				g_hostContext.logWarn("[GakuMotion][FileDialog] legacy open failed error=0x%08lx owner=%p thread=%lu", error, dialog.hwndOwner, GetCurrentThreadId());
			else if (!error && g_hostContext.logInfo)
				g_hostContext.logInfo("[GakuMotion][FileDialog] legacy open cancelled");
			return false;
		}
		const int n = WideCharToMultiByte(CP_UTF8, 0, buffer, -1, nullptr, 0, nullptr, nullptr);
		result.resize(static_cast<size_t>(n));
		WideCharToMultiByte(CP_UTF8, 0, buffer, -1, result.data(), n, nullptr, nullptr);
		result.resize(static_cast<size_t>(n - 1));
		return true;
	}

	void DrainImportProgressLog(GakuMotion::ImportProgressState* progress)
	{
		if (g_importLog.empty()) return;
		HANDLE h = CreateFileW(ToWide(g_importLog, CP_UTF8).c_str(), GENERIC_READ,
		                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (h == INVALID_HANDLE_VALUE) return;

		LARGE_INTEGER offset;
		offset.QuadPart = static_cast<LONGLONG>(g_importLogReadOffset);
		if (!SetFilePointerEx(h, offset, nullptr, FILE_BEGIN))
		{
			CloseHandle(h);
			return;
		}

		char buffer[4096];
		DWORD bytesRead = 0;
		while (ReadFile(h, buffer, sizeof(buffer), &bytesRead, nullptr) && bytesRead > 0)
		{
			g_importLogReadOffset += bytesRead;
			g_importPendingLine.append(buffer, bytesRead);
		}
		CloseHandle(h);

		size_t pos = 0;
		while ((pos = g_importPendingLine.find('\n')) != std::string::npos)
		{
			std::string line = g_importPendingLine.substr(0, pos);
			g_importPendingLine.erase(0, pos + 1);
			if (!line.empty() && line.back() == '\r') line.pop_back();

			if (line.rfind("@PROGRESS:", 0) == 0)
			{
				const size_t c1 = line.find(':', 10);
				if (c1 != std::string::npos)
				{
					const size_t c2 = line.find(':', c1 + 1);
					if (c2 != std::string::npos)
					{
						const std::string pctStr = line.substr(10, c1 - 10);
						const std::string stage = line.substr(c1 + 1, c2 - (c1 + 1));
						const std::string msg = line.substr(c2 + 1);
						char* endPtr = nullptr;
						const float pct = std::strtof(pctStr.c_str(), &endPtr);
						if (endPtr != pctStr.c_str() && progress)
						{
							progress->active = true;
							progress->progress = std::clamp(pct / 100.0f, 0.0f, 1.0f);
							progress->stage = stage;
							progress->statusText = msg;
						}
					}
				}
			}
		}
	}

	bool StartMotionImport(const GakuMotion::MotionImportRequest& r, std::string& message)
	{
		if (GakuMotion::csharp_import::Busy() || GakuMotion::csharp_import::CameraBusy())
		{
			message = "已有导入任务正在运行";
			return false;
		}
		if (!GakuMotion::csharp_import::CanHandle(r, message)) return false;
		if (!GakuMotion::csharp_import::Begin(r, message)) return false;
		g_importLog = r.log;
		g_importLogReadOffset = 0;
		g_importPendingLine.clear();
		return true;
	}

	int PollMotionImportWithProgress(std::string& message, GakuMotion::ImportProgressState* progress)
	{
		if (!GakuMotion::csharp_import::Busy()) return 0;
		DrainImportProgressLog(progress);
		return GakuMotion::csharp_import::Poll(message, progress);
	}

	int PollMotionImport(std::string& message)
	{
		return PollMotionImportWithProgress(message, nullptr);
	}

	bool StartCameraImport(const GakuMotion::CameraImportRequest& r, std::string& message)
	{
		if (GakuMotion::csharp_import::Busy() || GakuMotion::csharp_import::CameraBusy())
		{
			message = "已有导入任务正在运行";
			return false;
		}
		if (r.source.empty() || r.motionDirectory.empty())
		{
			message = "请选择镜头文件与目标曲目";
			return false;
		}
		if (!std::isfinite(r.fps) || !std::isfinite(r.scale) || r.fps < 30 || r.fps > 240 || r.scale <= 0)
		{
			message = "镜头采样率或缩放无效";
			return false;
		}
		return GakuMotion::csharp_import::BeginCamera(r.source, r.motionDirectory,
			r.fps, r.scale, r.detectCuts, r.log, message);
	}

	int PollCameraImport(std::string& message)
	{
		return GakuMotion::csharp_import::PollCamera(message);
	}

	// -----------------------------------------------------------------------------
	// Windows MCI Audio Helpers：硬件播放、毫秒时钟与「进度跳转 / 断点续播」
	// -----------------------------------------------------------------------------
	std::string g_lastAudioPath{};
	GakuMotion::audio::Observation g_audioObservation{};
	MCIERROR g_audioCommandError{0}; // A successful status query cannot erase a failed transport.
	float g_musicVolume{1.0f};
	int g_musicVolumeSupport{0}; // 0=no open source, 1=available, -1=unavailable
	bool g_audioUsesDigitalVideo{false};
	decltype(&mciSendStringA) g_sendMciAudio = &GakuMotion::windows_path::SendMciUtf8;
	GakuMotion::bgm::Lease g_bgmLease;
	GakuMotion::bgm::Lease g_voiceLease;
	GakuMotion::bgm::Lease g_seLease;

	bool HelperAudioMissingAlias(MCIERROR error)
	{
		return error == MCIERR_INVALID_DEVICE_ID || error == MCIERR_INVALID_DEVICE_NAME;
	}

	bool HelperAudioSetVolume(float volume)
	{
		if (g_usingPluginAudio)
		{
			if (!std::isfinite(volume)) return false;
			g_musicVolume = std::clamp(volume, 0.0f, 1.0f);
			return g_audioPlugin.SetVolume(g_musicVolume);
		}
		if (!std::isfinite(volume)) return false;
		g_musicVolume = std::clamp(volume, 0.0f, 1.0f);
		if (!g_audioObservation.sourceOpen) { g_musicVolumeSupport = 0; return true; }
		if (!g_audioUsesDigitalVideo) { g_musicVolumeSupport = -1; return false; }
		char cmd[80]{};
		std::snprintf(cmd, sizeof(cmd), "setaudio mmd_song volume to %d",
		              static_cast<int>(std::lround(g_musicVolume * 1000.0f)));
		const MCIERROR result = g_sendMciAudio(cmd, NULL, 0, NULL);
		g_musicVolumeSupport = result ? -1 : 1;
		// A volume failure must not poison transport observation or synchronization.
		return result == 0;
	}
	int HelperAudioVolumeSupport() { return g_usingPluginAudio ? 1 : g_musicVolumeSupport; }

	GakuMotion::audio::Observation HelperAudioObserve()
	{
		if (g_usingPluginAudio)
		{
			GakuMotion::audio::Observation observation{};
			g_audioPlugin.Observe(observation);
			return observation;
		}
		auto observed = g_audioObservation;
		if (!observed.sourceOpen) return observed;
		char mode[32]{};
		const MCIERROR rc = g_sendMciAudio("status mmd_song mode", mode, sizeof(mode), NULL);
		if (HelperAudioMissingAlias(rc)) observed.sourceOpen = false;
		observed.errorCode = g_audioCommandError ? g_audioCommandError : rc;
		observed.confirmed = observed.errorCode == 0;
		observed.state = observed.errorCode ? GakuMotion::audio::PlaybackState::Failed :
			std::strcmp(mode, "playing") == 0 ? GakuMotion::audio::PlaybackState::Playing :
			std::strcmp(mode, "paused") == 0 ? GakuMotion::audio::PlaybackState::Paused :
			std::strcmp(mode, "stopped") == 0 ? GakuMotion::audio::PlaybackState::Stopped : GakuMotion::audio::PlaybackState::Starting;
		if (observed.state == GakuMotion::audio::PlaybackState::Starting) observed.confirmed = false;
		g_audioObservation = observed;
		return observed;
	}

	void HelperAudioRecordCommand(MCIERROR error)
	{
		g_audioCommandError = error;
		g_audioObservation.errorCode = error;
		g_audioObservation.confirmed = false;
		if (error) g_audioObservation.state = GakuMotion::audio::PlaybackState::Failed;
		g_audioObservation = HelperAudioObserve();
	}

	bool HelperAudioIsOpen()
	{
		char buf[64]{};
		const MCIERROR error = g_sendMciAudio("status mmd_song mode", buf, sizeof(buf), NULL);
		if (error)
		{
			if (HelperAudioMissingAlias(error)) g_audioObservation.sourceOpen = false;
			HelperAudioRecordCommand(error);
			return false;
		}
		g_audioObservation.sourceOpen = buf[0] != '\0';
		return g_audioObservation.sourceOpen;
	}

	int HelperAudioMsFromSeconds(float seconds)
	{
		if (!std::isfinite(seconds) || seconds <= 0.0f) return 0;
		return static_cast<int>((std::min)(double(seconds) * 1000.0 + 0.5,
			static_cast<double>((std::numeric_limits<int>::max)())));
	}

	// 打开并以 startMs 为起点播放
	void HelperAudioOpenAndPlay(const std::string& path, int startMs)
	{
		if (g_usingPluginAudio)
		{
			if (!g_audioPlugin.Stop()) return;
			g_usingPluginAudio = false;
		}
		if (g_audioPlugin.Available() && g_audioPlugin.ActivePresetId() != "off")
		{
			const auto close = g_sendMciAudio("close mmd_song", nullptr, 0, nullptr);
			if (!close || HelperAudioMissingAlias(close))
			{
				g_audioPlugin.SetVolume(g_musicVolume);
				g_usingPluginAudio = g_audioPlugin.OpenAndPlay(path, startMs / 1000.0);
				if (g_usingPluginAudio) return;
			}
		}
		const MCIERROR closeError = g_sendMciAudio("close mmd_song", NULL, 0, NULL);
		if (closeError && !HelperAudioMissingAlias(closeError))
		{
			// The old alias may still be playing; do not replace its identity or
			// pretend it was closed because a new open was requested.
			g_audioObservation.sourceOpen = true;
			HelperAudioRecordCommand(closeError);
			return;
		}
		const uint64_t previousEpoch = g_audioObservation.sourceEpoch;
		g_audioObservation = {};
		g_musicVolumeSupport = 0;
		g_audioUsesDigitalVideo = false;
		g_audioObservation.sourceEpoch = previousEpoch;
		g_audioObservation.state = GakuMotion::audio::PlaybackState::Starting;
		g_audioCommandError = 0;
		std::string cmdOpen = "open \"" + path + "\" type mpegvideo alias mmd_song";
		MCIERROR rc = g_sendMciAudio(cmdOpen.c_str(), NULL, 0, NULL);
		if (!rc) g_audioUsesDigitalVideo = true;
		else
		{
			// Preserve the original playback backend if DirectShow cannot open this WAV.
			cmdOpen = "open \"" + path + "\" type waveaudio alias mmd_song";
			rc = g_sendMciAudio(cmdOpen.c_str(), NULL, 0, NULL);
		}
		if (!rc)
		{
			g_audioObservation.sourceOpen = true;
			g_audioObservation.sourceEpoch = previousEpoch + 1;
			if (!g_audioObservation.sourceEpoch) g_audioObservation.sourceEpoch = 1;
			rc = g_sendMciAudio("set mmd_song time format milliseconds", NULL, 0, NULL);
			if (!rc) HelperAudioSetVolume(g_musicVolume);
		}
		char cmd[128]{};
		std::snprintf(cmd, sizeof(cmd), "play mmd_song from %d", (startMs > 0) ? startMs : 0);
		if (!rc) rc = g_sendMciAudio(cmd, NULL, 0, NULL);
		if (rc)
		{
			if (g_audioObservation.sourceOpen)
			{
				const MCIERROR cleanup = g_sendMciAudio("close mmd_song", NULL, 0, NULL);
				if (!cleanup || HelperAudioMissingAlias(cleanup))
				{ g_audioObservation.sourceOpen = false; g_musicVolumeSupport = 0; g_audioUsesDigitalVideo = false; }
			}
			HelperAudioRecordCommand(rc);
			return;
		}
		HelperAudioRecordCommand(0);
	}

	// 从头播放（保持改动前的既有语义）
	void HelperAudioPlay(const std::string& path)
	{
		g_lastAudioPath = path;
		HelperAudioOpenAndPlay(path, 0);
	}

	void HelperAudioPause()
	{
		if (g_usingPluginAudio) { g_audioPlugin.Pause(); return; }
		HelperAudioRecordCommand(g_sendMciAudio("pause mmd_song", NULL, 0, NULL));
	}

	// Always use the requested absolute timeline position, including zero.
	void HelperAudioResumeAt(float seconds)
	{
		if (g_usingPluginAudio) { g_audioPlugin.ResumeAt(seconds); return; }
		const int ms = HelperAudioMsFromSeconds(seconds);
		if (HelperAudioIsOpen())
		{
			char cmd[128]{};
			std::snprintf(cmd, sizeof(cmd), "play mmd_song from %d", ms);
			HelperAudioRecordCommand(g_sendMciAudio(cmd, NULL, 0, NULL));
		}
		else if (!g_lastAudioPath.empty())
		{
			HelperAudioOpenAndPlay(g_lastAudioPath, ms);
		}
		else HelperAudioRecordCommand(MCIERR_INVALID_DEVICE_ID);
	}

	// 进度跳转：仅在音频已打开时生效；未打开时由播放器下一次 Play() 负责对齐
	void HelperAudioSeekTo(float seconds, bool playing)
	{
		if (g_usingPluginAudio) { g_audioPlugin.Seek(seconds, playing); return; }
		if (!HelperAudioIsOpen()) return;
		const int ms = HelperAudioMsFromSeconds(seconds);
		char cmd[128]{};
		if (playing)
			std::snprintf(cmd, sizeof(cmd), "play mmd_song from %d", ms);
		else
			std::snprintf(cmd, sizeof(cmd), "seek mmd_song to %d", ms);
		HelperAudioRecordCommand(g_sendMciAudio(cmd, NULL, 0, NULL));
	}
	void HelperAudioSeek(float seconds) { HelperAudioSeekTo(seconds, true); }
	void HelperAudioSeekPaused(float seconds) { HelperAudioSeekTo(seconds, false); }

	void HelperAudioStop()
	{
		if (g_usingPluginAudio)
		{
			if (g_audioPlugin.Stop()) g_usingPluginAudio = false;
			return;
		}
		MCIERROR stopError = g_sendMciAudio("stop mmd_song", NULL, 0, NULL);
		const MCIERROR closeError = g_sendMciAudio("close mmd_song", NULL, 0, NULL);
		if (HelperAudioMissingAlias(stopError)) stopError = 0;
		const bool closed = !closeError || HelperAudioMissingAlias(closeError);
		const uint64_t epoch = g_audioObservation.sourceEpoch;
		g_audioObservation = {};
		g_audioObservation.sourceEpoch = epoch;
		g_audioObservation.sourceOpen = !closed;
		if (closed) { g_musicVolumeSupport = 0; g_audioUsesDigitalVideo = false; }
		HelperAudioRecordCommand(stopError ? stopError : closed ? 0 : closeError);
		if (closed && !g_audioCommandError) g_audioObservation.confirmed = true;
	}

	float HelperAudioGetTime()
	{
		if (g_usingPluginAudio)
		{
			GakuMotion::audio::Observation observation{};
			double position = 0;
			return g_audioPlugin.Observe(observation, &position) && observation.EffectivePlaying()
				? static_cast<float>(position) : -1.0f;
		}
		// A failed seek/resume cannot pull the motion back to an old alias clock.
		if (!HelperAudioObserve().EffectivePlaying()) return -1.0f;
		char buf[64]{};
		MCIERROR err = g_sendMciAudio("status mmd_song position", buf, sizeof(buf), NULL);
		if (err == 0 && buf[0] != '\0')
		{
			int ms = atoi(buf);
			return static_cast<float>(ms) / 1000.0f;
		}
		return -1.0f;
	}

	void* FindClass(const char* assemblyName, const char* namespaze, const char* className)
	{
		if (!il2cpp_domain_get || !il2cpp_domain_assembly_open || !il2cpp_assembly_get_image || !il2cpp_class_from_name)
		{
			return nullptr;
		}
		void* domain = il2cpp_domain_get();
		if (!domain) return nullptr;
		void* assembly = il2cpp_domain_assembly_open(domain, assemblyName);
		if (!assembly) return nullptr;
		void* image = il2cpp_assembly_get_image(assembly);
		if (!image) return nullptr;
		return il2cpp_class_from_name(image, namespaze, className);
	}

	void* FindMethodPointer(void* klass, const char* methodName, int argsCount)
	{
		if (!klass || !il2cpp_class_get_method_from_name) return nullptr;
		Il2CppMethodInfo* m = il2cpp_class_get_method_from_name(klass, methodName, argsCount);
		return m ? m->methodPointer : nullptr;
	}

#include "GkGroundShadowBootstrap.hpp"
#include "GkBodyShadowBootstrap.hpp"

// Experimental: resolve the target rig afresh on the Unity actor callback.
// A managed exception or unavailable metadata is reported and never retried
// until the user changes the placement again.
static GakuMotion::PlacementResetDebounce g_placementResetDebounce;
static void ResetPlacementDynamicBone(void* actor)
{
    if (!actor || !g_gameAssembly || !g_getComponentInChildrenNative || !il2cpp_class_get_type ||
        !il2cpp_type_get_object || !g_faceRuntime.objectClass || !g_faceRuntime.parentClass ||
        !g_faceRuntime.readField || !g_faceRuntime.invoke) return;
    void* componentClass = FindClass("campus-submodule.Runtime.dll", "Campus.Common", "CampusActorAnimation");
    if (!componentClass) componentClass = FindClass("Assembly-CSharp.dll", "Campus.Common", "CampusActorAnimation");
    void* rigClass = FindClass("campus-submodule.Runtime.dll", "ActorAnimation", "CampusActorAnimationRig");
    void* type = componentClass ? il2cpp_class_get_type(componentClass) : nullptr;
    void* typeObject = type ? il2cpp_type_get_object(type) : nullptr;
    void* component = typeObject ? g_getComponentInChildrenNative(actor, typeObject) : nullptr;
    void* field = component ? g_faceRuntime.InstanceField(component, "_actorAnimationRig", 0x12) : nullptr;
    void* rig = nullptr;
    if (field) g_faceRuntime.readField(component, field, &rig);
    bool matches = false;
    for (void* k = rig ? g_faceRuntime.objectClass(rig) : nullptr; k; k = g_faceRuntime.parentClass(k))
        if (k == rigClass && rigClass) { matches = true; break; }
    const auto metadata = GroundShadowProbeBootstrap::Resolve(g_gameAssembly).method;
    const void* method = matches ? metadata.Find(rigClass, "ResetDynamicBone", false, {0x01}, {}) : nullptr;
    using VirtualFn = const void* (*)(void*, const void*);
    const auto getVirtual = reinterpret_cast<VirtualFn>(GetProcAddress(g_gameAssembly, "il2cpp_object_get_virtual_method"));
    if (method && getVirtual) method = getVirtual(rig, method);
    // Recognition probe only. The native job's synchronization and the
    // method's effects have not been established, so do not invoke it here.
    if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][PlacementResetProbe] actor=%p component_class=%d component=%d rig_class=%d field=%d rig_object=%d rig_matches=%d virtual_api=%d virtual_method=%d invoked=0",
        actor, int(componentClass!=nullptr), int(component!=nullptr), int(rigClass!=nullptr),
        int(field!=nullptr), int(rig!=nullptr), int(matches), int(getVirtual!=nullptr), int(method!=nullptr));
}

#include "GkCameraBridge.hpp"
#include "GkLiveSchedulingProbe.hpp"
#include "GkLiveCodeCapture.hpp"
#include "GkLiveAudioGraphProbe.hpp"
#include "GkLiveActorClockMvp.hpp"
    bool OwnsPrimaryMmdClock(void* actor)
    {
        return actor && LiveActorClockMvp::active && LiveActorClockMvp::mmdSession &&
            LiveActorClockMvp::SameOwner() && LiveActorClockMvp::actor == reinterpret_cast<uintptr_t>(actor);
    }
    std::deque<LiveDynamicFollowerClock> g_followerClocks;
	bool RestoreFollowerClock(size_t index)
	{
		const bool ok = index >= g_followerClocks.size() || g_followerClocks[index].RestoreGraph();
		if (!ok) {
			GakuMotion::Core::Instance().liveActorClockFault = true;
			g_capturePhysicsUnconfirmed = true;
		}
		return ok;
	}
	void ResetFollowerClock(size_t index)
	{
		if (index < g_followerClocks.size()) g_followerClocks[index] = {};
	}
#include "GkLiveAnimatorProbe.hpp"
#ifdef GKMOTION_ENABLE_SHOE_MESH_PROBE
#include "GkShoeMeshProbe.hpp"
#endif

#include "GkStageRuntime.hpp"
#include "GkLiveIndependentActorGraph.hpp"
	IndependentLiveActorGraph g_independentActorGraph;
	bool g_primaryUsesIndependentGraph{};
#include "GkLiveLetterboxProbe.hpp"
#include "GkLiveWindProbe.hpp"
#include "GkLiveWindOverride.hpp"
#include "GkLiveActorProps.hpp"
#include "GkLiveAspectPreview.hpp"
#include "GkNativeSwingRenderPreview.hpp"
#include "GkModelRendererMask.hpp"
#include "GkLiveTimelineProps.hpp"
#include "GkActorModelVisibility.hpp"
#include "GkLiveArmSnapshot.hpp"
#include "GkActorGroundShadow.hpp"
#include "GkNativeAudio.hpp"
#include "GkShadowPoseSnapshot.hpp"
#include "GkGroundShadowProbe.hpp"
#include "GkBodyShadowProbe.hpp"
#include "GkEyeGazeProbe.hpp"
	void RefreshProtectedContext(bool forceOwnerRead = false);
	bool ProtectionOnUnityThread()
	{
		return GakuMotion::host::mainThread.isMainThread &&
			GakuMotion::host::mainThread.isMainThread(GakuMotion::host::mainThread.context);
	}

#include "plugin/GkPluginPortraits.inl"
#include "plugin/GkNativeFacePipeline.inl"
#include "GkSceneOwnerRuntime.hpp"
#include "GkStudioRuntime.hpp"
#include "GkStudioLightingRuntime.hpp"
#include "GkStudioVideoRuntime.hpp"
#include "GkStudioDiagnostics.hpp"

static std::string FaceNameFromMaterials(void* model)
{
	if (!ProtectionOnUnityThread() || !g_faceModelClass || !g_faceRuntime.objectClass ||
		!g_faceRuntime.readField || !StageLoader::assignable || !StageLoader::arrayLength ||
		!StageLoader::stringNew || !StageLoader::objectName ||
		!StageLoader::assignable(g_faceModelClass, g_faceRuntime.objectClass(model))) return {};
	struct MaterialIdentityMetadata
	{
		void* field{};
		void* arrayClass{};
		const void* getTexture{};
	};
	static const auto access = []() -> MaterialIdentityMetadata
	{
		auto arrayClass = reinterpret_cast<void* (*)(void*, uint32_t)>(
			GetProcAddress(g_gameAssembly, "il2cpp_array_class_get"));
		void* material = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Material");
		void* texture = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Texture");
		const auto& metadata = StageLoader::metadata;
		if (!arrayClass || !material || !texture || !metadata.byRef || !metadata.typeCode ||
			!metadata.classFromType || !g_faceRuntime.findField || !g_faceRuntime.fieldType ||
			!g_faceRuntime.fieldFlags) return {};
		void* materials = arrayClass(material, 1);
		void* field = g_faceRuntime.findField(g_faceModelClass, "sharedMaterials");
		if (!field || !materials || (g_faceRuntime.fieldFlags(field) & 0x10) ||
			!metadata.Matches(g_faceRuntime.fieldType(field), {0x1d, materials})) return {};
		return {field, materials, metadata.Find(material, "GetTexture", false, {0x12, texture}, {{0x0e}})};
	}();
	if (!access.field || !access.getTexture) return {};

	void* materials = nullptr;
	g_faceRuntime.readField(model, access.field, &materials);
	StudioRuntime::ScopedRoots roots;
	materials = roots.Keep(materials);
	if (!materials || g_faceRuntime.objectClass(materials) != access.arrayClass) return {};
	const uintptr_t count = StageLoader::arrayLength(materials);
	if (!count || count > 32) return {};
	void* property = roots.Keep(StageLoader::stringNew("_BaseMap"));
	if (!property) return {};
	void** items = reinterpret_cast<void**>(static_cast<char*>(materials) + 32);
	std::string identity;
	for (uintptr_t index = 0; index < count; ++index)
	{
		if (!items[index]) continue;
		void* args[]{property};
		void* texture = StageLoader::Invoke(access.getTexture, items[index], args);
		if (!texture) continue;
		const auto name = Il2CppStringToUtf8(StageLoader::Invoke(StageLoader::objectName, texture));
		if (!GakuMotion::face_identity::Merge(identity, GakuMotion::face_identity::FaceColorTexture(name)))
			return {};
	}
	return identity;
}

	static bool StageOwnsPhotographyBackground();
	bool CanApplyMotionStageLighting()
	{
		return !GakuMotion::visual_handoff::Requested() &&
			!GakuMotion::externalStageEnabled.load(std::memory_order_acquire) &&
			!StageOwnsPhotographyBackground();
	}
#include "GkFixedActorLighting.hpp"
#include "GkExternalStageProfile.hpp"
#include "GkExternalStage.hpp"
#include "GkExternalStageLighting.hpp"
#include "GkExternalStageProps.hpp"
#include "GkExternalStageShadows.hpp"
#include "GkPhotographyBgm.hpp"
#include "GkStageLoadOverride.hpp"
#include "plugin/GkPluginNativeQuartz.inl"
#include "plugin/GkPluginLiveEquipment.inl"

	std::atomic<bool> g_autoToolsShuttingDown{false};
	std::mutex g_autoToolsAdapterMutex;
	std::shared_ptr<GakuMotion::autotools::Adapter> g_autoToolsAdapter;

	std::shared_ptr<GakuMotion::autotools::Adapter> EnsureAutoToolsAdapter()
	{
		std::lock_guard<std::mutex> lock(g_autoToolsAdapterMutex);
		if (g_autoToolsShuttingDown.load(std::memory_order_acquire)) return {};
		if (!g_autoToolsAdapter)
		{
			GakuMotion::autotools::AdapterHooks hooks;
			hooks.queryService = [](const char* name, uint32_t version, uint32_t size, void* out) -> GakuStatus
			{
				if (!GakuMotion::host::api.queryService || !GakuMotion::host::api.hostContext)
					return GAKU_E_UNAVAILABLE;
				return GakuMotion::host::api.queryService(GakuMotion::host::api.hostContext, name, version, size, out);
			};
			hooks.isShuttingDown = []() -> bool
			{
				return g_autoToolsShuttingDown.load(std::memory_order_acquire);
			};
			hooks.logInfo = [](const char* msg)
			{
				if (msg) GakuMotion::host::Info("%s", msg);
			};
			hooks.logWarn = [](const char* msg)
			{
				if (msg) GakuMotion::host::Warn("%s", msg);
			};
			hooks.readFootGroundingStatus = [] { return GakuMotion::Core::Instance().ReadFootGroundingStatusJson(); };
			g_autoToolsAdapter = std::make_shared<GakuMotion::autotools::Adapter>(std::move(hooks));
		}
		return g_autoToolsAdapter;
	}

	void ShutdownAutoToolsAdapter()
	{
		g_autoToolsShuttingDown.store(true, std::memory_order_release);
		std::shared_ptr<GakuMotion::autotools::Adapter> adapter;
		{
			std::lock_guard<std::mutex> lock(g_autoToolsAdapterMutex);
			adapter = std::move(g_autoToolsAdapter);
		}
		if (adapter) adapter->Shutdown();
	}
#include "GkStageLightingRuntime.hpp"
#include "GkNativeLiveRuntime.hpp"
#include "GkPageObservation.hpp"


	bool RevokeStudio()
	{
		auto& core = GakuMotion::Core::Instance();
		const bool lights = StudioLighting::Revoke(core.studioLightingNotice);
		const bool video = StudioVideo::Revoke(core.studioVideoNotice);
		return lights && video;
	}

	void TickStudio(GakuMotion::Core& core)
	{
		const bool hadObjects = StudioLighting::HasObjects() || StudioVideo::HasObjects();
		auto context = StudioRuntime::Current();
		context.allowed = context.allowed && CanApplyMotionStageLighting();
		auto lightingContext = context;
		lightingContext.allowed = lightingContext.allowed && !core.photographyFixedActorLighting &&
			core.stageManager.settings.liveLighting.mode == GakuMotion::stage_light::Mode::Native;
		StudioLighting::Tick(core.studioSettings.lighting, lightingContext, core.studioLightingNotice);
		StudioVideo::Tick(core.studioSettings.video, context, core.studioVideoNotice);
		const bool hasObjects = StudioLighting::HasObjects() || StudioVideo::HasObjects();
		if (hasObjects && context.allowed) core.customWasActivated = true;
		static auto lastStatus = std::chrono::steady_clock::time_point{};
		const auto now = std::chrono::steady_clock::now();
		if (!hadObjects && !hasObjects && !core.studioSettings.lighting.enabled && !core.studioSettings.video.enabled) return;
		if (now - lastStatus < std::chrono::seconds(1) && !(hadObjects && !hasObjects)) return;
		lastStatus = now;
		const auto quote = [](const std::string& value) { return "\"" + GakuMotion::jsonlite::EscapeString(value) + "\""; };
		const std::string bytes = "{\"schema\":\"gakumotion-stage-studio-status-v1\",\"process_id\":" +
			std::to_string(GetCurrentProcessId()) + ",\"frame\":" + std::to_string(g_faceUnityFrame ? g_faceUnityFrame() : -1) +
			",\"allowed\":" + (context.allowed ? "true" : "false") + ",\"active_scene\":" + quote(context.activeName) +
			",\"lighting_owned\":" + (StudioLighting::HasObjects() ? "true" : "false") +
			",\"lighting_notice\":" + quote(core.studioLightingNotice) +
			",\"video_owned\":" + (StudioVideo::HasObjects() ? "true" : "false") +
			",\"video_decoded_frame\":" + (StudioVideo::runtime.DecodedFrameObserved() ? "true" : "false") +
			",\"video_notice\":" + quote(core.studioVideoNotice) +
			",\"video_diagnostics\":" + quote(StudioVideo::Diagnostics()) +
			",\"photography_diagnostics\":" + StudioDiagnostics::Snapshot(context) + "}\n";
		const auto target = GakuMotion::MotionPathFromUtf8(core.logsRoot) / "stage_studio_status.json";
		auto temporary = target; temporary += ".tmp";
		std::ofstream out(temporary, std::ios::binary | std::ios::trunc); out << bytes; out.close();
		if (out) MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
	}

	GakuMotion::injection::OwnerSnapshot g_captureOriginOwner;
	void LogCaptureRestore(const char* phase, const char* reason, bool allowed)
	{
#ifdef GKMOTION_CAPTURE_DIAGNOSTICS
		if (!g_hostContext.logInfo) return;
		const auto& core = GakuMotion::Core::Instance();
		const auto& r = core.captureRestoreReport;
		using GakuMotion::capture::StateName;
		g_hostContext.logInfo(
			"[GakuMotion][CaptureSafety] capture_id=%llu type=%s phase=%s scene=%s scene_handle=%d session=%llu capture_session=%llu gm_active=%d lease_depth=%llu body=%s face=%s gaze=%s camera=%s stage=%s physics=%s native_audio=%s allowed=%d reason=%s",
			GakuMotion::capture::CurrentTransactionId(), GakuMotion::capture::CurrentTransactionType(), phase,
			g_verifiedOwnerSceneName.c_str(), g_sceneOwner.sceneHandle, core.injectionSession, core.captureSession,
			core.capturePerformanceWasActive, core.injectionPolicy.Read().captureDepth,
			StateName(r.body), StateName(r.face), StateName(r.gaze), StateName(r.camera), StateName(r.stage),
			StateName(r.physics), StateName(r.nativeAudio), allowed, reason);
#else
		(void)phase; (void)reason; (void)allowed;
#endif
	}

	void ObserveCapture(const GakuMotion::capture::Event& event)
	{
#ifdef GKMOTION_CAPTURE_DIAGNOSTICS
		if (!g_hostContext.logInfo) return;
		if (!ProtectionOnUnityThread())
		{
			g_hostContext.logInfo("[GakuMotion][CaptureSafety] capture_id=%llu type=%s phase=%s scene=unavailable session=0 gm_active=%d lease_depth=%u reason=%s",
				event.id, event.type, event.phase, event.gmActive, event.depth, event.reason);
			return;
		}
		const auto& core = GakuMotion::Core::Instance();
		g_hostContext.logInfo(
			"[GakuMotion][CaptureSafety] capture_id=%llu parent_id=%llu type=%s phase=%s scene=%s scene_handle=%d session=%llu capture_session=%llu gm_active=%d guard_active=%d lease_depth=%u state=%d reason=%s",
			event.id, event.parentId, event.type, event.phase, g_currentSceneName.c_str(), g_verifiedActiveSceneHandle,
			core.injectionSession, core.captureSession, event.gmActive, event.gmActive, event.depth, event.state, event.reason);
#else
		(void)event;
#endif
	}

	void ApplyCaptureFailureInjection(GakuMotion::capture::RestoreReport& report)
	{
#ifdef GKMOTION_CAPTURE_DIAGNOSTICS
		char value[128]{};
		const auto size = GetEnvironmentVariableA("GAKUMOTION_DEVREVIEW_FAIL_RESTORE", value, sizeof(value));
		if (size && size < sizeof(value)) GakuMotion::capture::ApplyFailures(report, GakuMotion::capture::ParseFailureMask(value));
#else
		(void)report;
#endif
	}

	bool PrepareProtectedInjection()
	{
		if (GakuMotion::Core::Instance().liveTakeoverActive && !GakuMotion::capture::LiveAutoPhotoIdle())
			return false;
		// Only a local provenance marker for unknown-scene capture cancellation.
		// It is not a claim that any particular photo is contaminated.
		GakuMotion::Core::Instance().customWasActivated = true;
		return true;
	}

	bool CustomCaptureActive()
	{
		auto& core = GakuMotion::Core::Instance();
		std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
		return core.player.state != GakuMotion::PlaybackState::Stopped ||
			core.camera.owned || core.stageManager.injectionEnabled || LiveActorProps::HasSaved() ||
			StudioLighting::HasObjects() || StudioVideo::HasObjects() ||
			LiveEquipmentRuntime::applied.load(std::memory_order_acquire) ||
			(core.liveTakeoverFault && core.liveOwnerToken && core.liveOwnerToken == core.liveFaultOwner);
	}

	void ManualCaptureFault(const char* reason)
	{
		// Publish loss of the manual guard immediately. Existing Unity-thread
		// revocation performs native cleanup; this callback never starts capture.
		GakuMotion::Core::Instance().injectionPolicy.SetCaptureHooksReady(false);
		g_pendingProtectionFault.store(true, std::memory_order_release);
		if (g_hostContext.logError) g_hostContext.logError("[GakuMotion][Capture] manual guard disabled: %s", reason);
	}

	bool RestoreActorClockMvp(const char* reason, bool detached = false);
	void RevokeProtectedInjection()
	{
		auto& core = GakuMotion::Core::Instance();
		std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
		if (!RevokeStudio()) g_capturePhysicsUnconfirmed = true;
		core.fixedActorLighting = false;
		if (!FixedActorLighting::Release()) g_capturePhysicsUnconfirmed = true;
		if (!LiveActorProps::RestoreAll(core)) g_capturePhysicsUnconfirmed = true;
        if (!ActorModelVisibility::RestoreAll(core)) g_capturePhysicsUnconfirmed = true;
		if (!LiveWindOverride::Restore(g_liveTakeoverOwner, g_liveTakeoverScene)) g_capturePhysicsUnconfirmed = true;
		if(LiveActorClockMvp::active)RestoreActorClockMvp("injection_revoke");
		g_restoringNative = true;
		const bool followersClean = RestoreFollowerPhysics();
		const bool fallbackClean = g_fallbackPhysics.RestoreForCapture(core.player.controller);
		const bool bridgeClean = g_burstBridge.ClearForCapture();
		g_capturePhysicsUnconfirmed |= !followersClean || !fallbackClean || !bridgeClean;
		ClearSecondaryPhysics();
		core.RevokeInjection();
		NativeAudio::Release(GakuMotion::bgm::ReleaseReason::PolicyInactive);
		g_restoringNative = false;
		g_motionSceneAllowed = false;
	}

	bool ContinueProtectedCapture(const char*);
	bool BeginProtectedCapture(const char* type)
	{
		if (!ProtectionOnUnityThread()) return false;
		auto& core = GakuMotion::Core::Instance();
		std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
		RefreshProtectedContext(true);
		if (!RevokeStudio() || !FixedActorLighting::Release() || !LiveActorProps::RestoreAll(core)) return false;
		if (!LiveWindOverride::Restore(g_liveTakeoverOwner, g_liveTakeoverScene)) return false;
		if(LiveActorClockMvp::active&&!RestoreActorClockMvp("capture_begin"))return false;
		const bool rosterConfirmed = !core.ensemble.HasActiveFollowers() || RefreshSceneActors(core, true, false);
		core.injectionPolicy.BeginCapture();
		if (core.injectionPolicy.Read().captureDepth > 1) return ContinueProtectedCapture(type);
		g_captureOriginOwner = g_sceneOwner;
		if (!g_sceneOwner.Valid() && core.customWasActivated && CustomCaptureActive())
		{
			// An unreadable/ambiguous owner is not permission to touch cached old
			// game objects or erase their snapshots. Cancel before native work.
			core.captureRestoreReport = {};
			core.captureRestoreReport.body = GakuMotion::capture::RestoreState::Unconfirmed;
			LogCaptureRestore("restore", "owner-unconfirmed-snapshots-retained", false);
			return false;
		}
		if (!rosterConfirmed || core.ensembleRestoreUnconfirmed)
		{
			core.ensembleRestoreUnconfirmed = true;
			core.captureRestoreReport = {};
			core.captureRestoreReport.body = GakuMotion::capture::RestoreState::Unconfirmed;
			LogCaptureRestore("restore", "multi-actor-restore-unconfirmed", false);
			return false;
		}
		const bool orphansClean = StageLoader::EnsureNoOrphanedStages();
		g_motionSceneAllowed = false;
		g_restoringNative = true;
		bool physicsModified = g_fallbackPhysics.HasCaptureWrites() || g_burstBridge.HasCaptureInput() || g_followerBridge.HasCaptureInput();
		for (const auto& follower : g_followerPhysics) physicsModified |= follower.fallback.HasCaptureWrites();
		const bool followersClean = RestoreFollowerPhysics();
		const bool fallbackClean = g_fallbackPhysics.RestoreForCapture(core.player.controller);
		const bool bridgeClean = g_burstBridge.ClearForCapture();
		g_capturePhysicsUnconfirmed |= !followersClean || !fallbackClean || !bridgeClean;
		// Preserve failed ownership in each checked provider; do not call the
		// old blind Clear path and erase the evidence before the capture gate.
		if (followersClean && fallbackClean && bridgeClean) ClearSecondaryPhysics();
		const bool bgmModified = g_bgmLease.GetSnapshot().ownsMutation || g_bgmLease.GetSnapshot().recoveryPending ||
			g_voiceLease.GetSnapshot().ownsMutation || g_voiceLease.GetSnapshot().recoveryPending ||
			g_seLease.GetSnapshot().ownsMutation || g_seLease.GetSnapshot().recoveryPending;
		core.SuspendForCapture();
		auto& report = core.captureRestoreReport;
		using GakuMotion::capture::RestoreState;
		report.physics = g_capturePhysicsUnconfirmed ? RestoreState::Unconfirmed :
			physicsModified ? RestoreState::Confirmed : RestoreState::NotModified;
		if (!orphansClean) report.stage = RestoreState::Unconfirmed;
		if (!g_sceneOwner.Valid() && core.customWasActivated) report.body = RestoreState::Unconfirmed;
		if (!NativeAudio::ReleaseForCapture()) report.nativeAudio = RestoreState::Unconfirmed;
		else if (bgmModified && report.nativeAudio != RestoreState::Unconfirmed) report.nativeAudio = RestoreState::Confirmed;
		// Rebind only restores the graph. Evaluate it now so a capture that renders
		// synchronously cannot consume the previous custom skeleton/rest pose.
		if (report.body != RestoreState::NotModified || report.gaze != RestoreState::NotModified)
		{
			auto evaluateAnimator = [&](void* actor)
			{
				void* animator = HelperGetActorAnimator(actor);
				if (!animator || !g_captureAnimatorUpdateMethod) { report.body = RestoreState::Unconfirmed; return; }
				float zero = 0.0f;
				void* args[]{&zero}; void* exception = nullptr;
				g_faceRuntime.invoke(g_captureAnimatorUpdateMethod, animator, args, &exception);
				if (exception) report.body = RestoreState::Unconfirmed;
			};
			for (const auto& entry : core.player.controller.bindings) evaluateAnimator(entry.first);
			for (const auto& follower : core.ensemble.Followers())
			{
				if (!follower.player) continue;
				void* actor = core.sceneActorRegistry.Resolve(follower.actorToken, core.sceneActorRegistry.Epoch());
				if (actor && follower.player->controller.bindings.find(actor) != follower.player->controller.bindings.end())
					evaluateAnimator(actor);
			}
		}
		g_restoringNative = false;
		ApplyCaptureFailureInjection(report);
		LogCaptureRestore("restore", report.FailureReason(), report.AllConfirmed());
		return report.AllConfirmed();
	}

	bool ContinueProtectedCapture(const char*)
	{
		if (!ProtectionOnUnityThread()) return false;
		auto& core = GakuMotion::Core::Instance();
		std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
		RefreshProtectedContext(true);
		if (!core.captureSuspended || core.captureSession != core.injectionSession ||
			!g_captureOriginOwner.SameOwner(g_sceneOwner))
		{
			LogCaptureRestore("continuation_gate", "scene_or_session_changed", false);
			return false;
		}
		if (!core.stageManager.SetInjectionEnabled(false) || !StageLoader::EnsureNoOrphanedStages())
			core.captureRestoreReport.stage = GakuMotion::capture::RestoreState::Unconfirmed;
		ApplyCaptureFailureInjection(core.captureRestoreReport);
		const bool clean = core.captureRestoreReport.AllConfirmed();
		LogCaptureRestore("continuation_gate", core.captureRestoreReport.FailureReason(), clean);
		return clean;
	}

	void EndProtectedCapture(const char*)
	{
		if (!ProtectionOnUnityThread())
		{
			GakuMotion::Core::Instance().injectionPolicy.SetCaptureHooksReady(false);
			g_pendingProtectionFault.store(true, std::memory_order_release);
			return;
		}
		auto& core = GakuMotion::Core::Instance();
		std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
		RefreshProtectedContext(true);
		if (!core.injectionPolicy.EndCapture()) return;
		if (core.injectionPolicy.Read().captureDepth != 0) return;
		g_motionSceneAllowed = core.InjectionAllowed();
		const bool restored = core.ResumeAfterCapture();
#ifdef GKMOTION_CAPTURE_DIAGNOSTICS
		if (g_hostContext.logInfo) g_hostContext.logInfo(
			"[GakuMotion][CaptureSafety] capture_id=%llu type=%s phase=resume scene=%s scene_handle=%d session=%llu capture_session=%llu gm_active=%d restored=%d reason=%s",
			GakuMotion::capture::CurrentTransactionId(), GakuMotion::capture::CurrentTransactionType(),
			g_verifiedOwnerSceneName.c_str(), g_sceneOwner.sceneHandle, core.injectionSession, core.captureSession,
			core.capturePerformanceWasActive, restored, core.captureResumeReason);
#else
		(void)restored;
#endif
	}

	GakuMotion::live_takeover::RuntimeAccess LiveRuntimeAccess()
	{
		return {g_faceRuntime.objectClass, g_faceRuntime.findField, g_faceRuntime.fieldType,
			g_faceRuntime.fieldFlags, g_faceRuntime.typeCode, StageLoader::metadata.classFromType,
			g_faceRuntime.readField, g_faceRuntime.invoke, g_safeBones.unbox};
	}
	GbbStatus g_clockStatusStart{}; GbbPerf g_clockPerfStart{};
	bool g_clockStatusKnown{},g_clockPerfKnown{}; double g_clockNextLog{};
	void RecordActorClockPhysics(bool begin,double now) {
		GbbStatus s{};GbbPerf p{};
		const bool sk=g_burstBridge.ReadObservationStatus(s),pk=g_burstBridge.ReadObservationPerf(p);
		if(begin){g_clockStatusStart=s;g_clockPerfStart=p;g_clockStatusKnown=sk;g_clockPerfKnown=pk;g_clockNextLog=now;}
		const bool sd=sk&&g_clockStatusKnown&&s.swing_calls>=g_clockStatusStart.swing_calls;
		const bool pd=pk&&g_clockPerfKnown&&p.native_passes>=g_clockPerfStart.native_passes&&p.solver_calls>=g_clockPerfStart.solver_calls;
		const bool consumed=sk&&pd&&s.actor==reinterpret_cast<void*>(LiveActorClockMvp::actor)&&s.injected&&s.writes&&
			p.native_passes>g_clockPerfStart.native_passes&&p.solver_calls>g_clockPerfStart.solver_calls;
		double root{};
		const bool rootKnown=LiveActorClockMvp::active && (g_primaryUsesIndependentGraph
			? g_independentActorGraph.RootTime(root) : LiveActorClockMvp::RootTime(root));
		const int playing=LiveActorClockMvp::active ? (g_primaryUsesIndependentGraph
			? g_independentActorGraph.State(LiveActorClockMvp::playing)
			: LiveActorClockMvp::Read(LiveActorClockMvp::playing,true)) : -1;
		if(g_hostContext.logInfo)g_hostContext.logInfo("[GakuMotion][ActorClockContinuous] root_known=%d root=%.3f start_known=%d start=%.3f stage=%.3f duration=%.3f playing=%d",
			int(rootKnown),root,int(LiveActorClockMvp::rootSampled),LiveActorClockMvp::rootStart,GakuMotion::Core::Instance().liveObservation.time,
			GakuMotion::Core::Instance().liveObservation.duration,playing);
		if(g_hostContext.logInfo)g_hostContext.logInfo("[GakuMotion][ActorClockPhysics] begin=%d mmd=%d actor=%p status_actor=%p status_known=%d perf_known=%d swing_delta=%llu native_delta=%llu solver_delta=%llu matched=%llu writes=%u injected=%u loops=%llu stage=%.3f motion=%.3f",
			int(begin),int(LiveActorClockMvp::mmdSession),reinterpret_cast<void*>(LiveActorClockMvp::actor),s.actor,int(sd),int(pd),
			static_cast<unsigned long long>(sd?s.swing_calls-g_clockStatusStart.swing_calls:0),
			static_cast<unsigned long long>(pd?p.native_passes-g_clockPerfStart.native_passes:0),
			static_cast<unsigned long long>(pd?p.solver_calls-g_clockPerfStart.solver_calls:0),
			static_cast<unsigned long long>(s.matched_passes),s.writes,s.injected,static_cast<unsigned long long>(LiveActorClockMvp::loops),
			GakuMotion::Core::Instance().liveObservation.time,GakuMotion::Core::Instance().player.currentTime);
		if(!begin){
			auto& c=GakuMotion::Core::Instance();
			const char* clockMode = "3 秒角色图实验运行中";
			if (g_primaryUsesIndependentGraph)
				clockMode = g_independentActorGraph.confirmedSwing ? "独立角色图运行中，已确认原生 Swing 求解" : "独立角色图运行中，等待确认原生 Swing";
			else if (LiveActorClockMvp::mmdSession)
				clockMode = LiveActorClockMvp::clipEnd.ClipCount()
					? "原 Live 动画停在片段末尾，原生物理时钟运行中"
					: "原生物理兼容模式，原 Live 动画未停在末尾";
			c.liveActorClockNotice=GakuMotion::detail::FormatMsg("%s；Swing 增量 %s；原生执行增量 %s；当前角色注入：%s。",
				clockMode,
				sd?std::to_string(s.swing_calls-g_clockStatusStart.swing_calls).c_str():"未知",
				pd?std::to_string(p.native_passes-g_clockPerfStart.native_passes).c_str():"未知",consumed?"已观测":"待确认");
		}
		g_clockNextLog=now+1.0;
	}

	bool StartPrimaryActorClock(void* actor, double now, bool forMotion)
	{
		auto& core = GakuMotion::Core::Instance();
		auto& graph = g_independentActorGraph;
		using Clock = LiveActorClockMvp;
		if (!forMotion || graph.fallbackSession == core.injectionSession)
			return Clock::Start(now, forMotion);
		if (!graph.Start(actor, now)) {
			if (g_hostContext.logInfo) g_hostContext.logInfo(
				"[GakuMotion][IndependentActorGraph] start=0 fallback=past_last_frame reason=%s", graph.reason);
			graph.fallbackSession = core.injectionSession;
			const bool mustCheckOriginal = graph.owned;
			if (!graph.Release() || graph.originalRigChanged) {
				g_primaryUsesIndependentGraph = true;
				Clock::active = true;
				return false;
			}
			if (mustCheckOriginal && !graph.OriginalRestored()) return false;
			return Clock::Start(now, true);
		}
		g_primaryUsesIndependentGraph = Clock::active = Clock::mmdSession = true;
		Clock::borrowedRunningGraph = Clock::rootAdvancedKnown = false;
		Clock::started = now;
		Clock::loops = 0;
		Clock::nodes.clear();
		Clock::loopError = nullptr;
		Clock::rootSampled = graph.RootTime(Clock::rootStart);
		if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][IndependentActorGraph] start=1");
		return true;
	}

	bool TickPrimaryActorClock(double now)
	{
		if (!g_primaryUsesIndependentGraph) return LiveActorClockMvp::TickLoop(now);
		auto& core = GakuMotion::Core::Instance();
		auto& graph = g_independentActorGraph;
		const bool healthy = graph.Check(now);
		if (healthy && graph.confirmedSwing) return true;
		if (healthy) {
			GbbStatus status{};
			GbbPerf perf{};
			if (g_clockStatusKnown && g_clockPerfKnown && g_burstBridge.ReadObservationStatus(status) &&
				g_burstBridge.ReadObservationPerf(perf) && status.actor == reinterpret_cast<void*>(LiveActorClockMvp::actor) &&
				status.injected && status.writes && status.matched_passes > g_clockStatusStart.matched_passes &&
				perf.solver_calls > g_clockPerfStart.solver_calls) {
				graph.confirmedSwing = true;
				if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][IndependentActorGraph] confirmed_swing=1 writes=%u", status.writes);
				return true;
			}
			if (now - LiveActorClockMvp::started < 2.0) return true;
		}
		graph.fallbackSession = core.injectionSession;
		if (!graph.Release() || !graph.OriginalRestored()) return false;
		g_primaryUsesIndependentGraph = LiveActorClockMvp::active = false;
		const bool started = LiveActorClockMvp::Start(now, true);
		if (g_hostContext.logInfo) g_hostContext.logInfo(
			"[GakuMotion][IndependentActorGraph] fallback=past_last_frame started=%d reason=%s",
			int(started), healthy ? "swing_not_observed" : "graph_state_changed");
		if (started) RecordActorClockPhysics(true, now);
		else core.liveActorClockFault = true;
		return started;
	}

	bool RestoreActorClockMvp(const char* reason, bool detached) {
		auto& core=GakuMotion::Core::Instance();
		if (!detached) RecordActorClockPhysics(false,0);
		bool followersRestored=true;
        for (size_t i=0;i<g_followerClocks.size();++i) followersRestored=RestoreFollowerClock(i)&&followersRestored;
		const bool same=LiveActorClockMvp::SameOwner();
        const bool borrowed=LiveActorClockMvp::borrowedRunningGraph;
		const bool independent = g_primaryUsesIndependentGraph;
		if (independent) {
			if (!g_independentActorGraph.Release()) {
				core.liveActorClockFault = true;
				core.liveActorClockNotice = "独立角色图未能确认停止。";
				if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][IndependentActorGraph] release_failed reason=%s", reason);
				return false;
			}
			if (!detached && same && (g_independentActorGraph.originalRigChanged ||
			    !CameraBridge::IsAlive(reinterpret_cast<void*>(LiveActorClockMvp::actor)) ||
			    !g_independentActorGraph.OriginalRestored())) {
				core.liveActorClockFault = true;
				core.liveActorClockNotice = "原角色图或骨架恢复未确认，Live 保持暂停。";
				return false;
			}
			g_primaryUsesIndependentGraph = false;
			LiveActorClockMvp::active = LiveActorClockMvp::offered = false;
			LiveActorClockMvp::rootAdvancedKnown = false;
		}
		if (detached) {
			LiveActorClockMvp::active = false;
			LiveActorClockMvp::offered = false;
			LiveActorClockMvp::borrowedRunningGraph = false;
			LiveActorClockMvp::rootAdvancedKnown = false;
			LiveActorClockMvp::nodes.clear();
			LiveActorClockMvp::clipEnd = {};
		}
		const bool graphRestored=detached || independent || LiveActorClockMvp::RestoreGraph();
		bool timelineRestored=false;
		if(same&&graphRestored) {
			const auto access=LiveRuntimeAccess();void* scene=reinterpret_cast<void*>(core.liveOwnerToken);
            // An already-running graph was only observed, so do not seek the
            // stage as a side effect of releasing that observation.
			const bool seekOk=detached || borrowed || independent || GakuMotion::live_takeover::Seek(g_liveApi,access,scene,core.liveActorClockOrigin);
			const auto after=GakuMotion::live_takeover::Observe(g_liveApi,access,scene);
			timelineRestored=seekOk&&after.confirmed&&after.paused&&std::abs(after.time-core.liveActorClockOrigin)<0.1f;
		}
		core.liveActorClockActive=false;core.liveActorClockAvailable=false;
		core.liveActorClockFault=!followersRestored || (same&&!(graphRestored&&timelineRestored));
		core.liveActorClockNotice=followersRestored&&graphRestored&&timelineRestored?"角色图实验结束；图模式、播放状态和原 Live 暂停节点已确认恢复。":
			"实验已停止，但恢复未全部确认；请重新进入 Live 后再使用接管。";
		if(LiveActorClockMvp::rootAdvancedKnown) core.liveActorClockNotice+=" 根节点时间变化："+std::to_string(LiveActorClockMvp::rootDelta)+" 秒。";
		else core.liveActorClockNotice+=" 未取得根节点时间差，不能仅凭播放标志判断已推进。";
		if(g_hostContext.logInfo)g_hostContext.logInfo("[GakuMotion][ActorClockMVP] stop=%s same_owner=%d graph_restored=%d timeline_restored=%d",reason,int(same),int(graphRestored),int(timelineRestored));
		if(g_hostContext.logInfo)g_hostContext.logInfo("[GakuMotion][ActorClockMVP] root_time_known=%d delta=%.6f; engine clock evidence only, not proof of Swing result",int(LiveActorClockMvp::rootAdvancedKnown),LiveActorClockMvp::rootDelta);
		return followersRestored&&graphRestored&&timelineRestored;
	}
	// End callback can be reached by engine code outside our normal tick. Never
	// wait for our lock or touch Unity unless the host confirms the Unity thread.
	GakuMotion::live_end_loop::Guard g_liveEndLoopGuard;
	GakuMotion::live_pre_end::Loop g_livePreEndLoop;
	thread_local GakuMotion::live_end_loop::Reentry g_liveEndReentry;
	thread_local bool g_liveEndLockHeld = false;
	uintptr_t g_loopBoundOwner{}, g_loopBoundPresenter{};
	int g_loopBoundScene{};
	std::chrono::steady_clock::time_point g_loopNearEndAt{};
	bool g_loopNearEnd{};
	GakuMotion::live_end_loop::RestartResult TryRestartEndedLive(void*, const GakuMotion::live_end_loop::Evidence& e)
	{
		auto& core = GakuMotion::Core::Instance();
		const auto access = LiveRuntimeAccess();
		void* scene = reinterpret_cast<void*>(e.owner);
		const bool accepted = GakuMotion::live_takeover::SeekAtEnd(g_liveApi, access, scene, reinterpret_cast<void*>(e.presenter));
		const auto after = accepted ? GakuMotion::live_takeover::Observe(g_liveApi, access, scene) : GakuMotion::live_takeover::Observation{};
		const void* isPlaying = GroundShadowProbeBootstrap::Resolve(g_gameAssembly).method.Find(g_liveApi.executionClass, "get_IsPlaying", false, {0x02}, {});
		void* player = GakuMotion::live_takeover::SceneField(g_liveApi, access, scene, "_livePlayer", g_liveApi.playerClass);
		void* ex = nullptr; void* execution = player && access.invoke ? access.invoke(g_liveApi.execution, player, nullptr, &ex) : nullptr;
		void* boxed = !ex && execution && isPlaying ? access.invoke(isPlaying, execution, nullptr, &ex) : nullptr;
		const auto* playingValue = boxed && !ex && access.unbox ? static_cast<const uint8_t*>(access.unbox(boxed)) : nullptr;
		const bool playing = playingValue && *playingValue != 0;
		return {accepted, after.confirmed, core.liveOwnerToken == e.owner && core.liveOwnerScene == e.scene,
			playing && !after.paused, after.time};
	}
	bool TryInterceptLiveEnd(void* presenter)
	{
		if (!GakuMotion::live_end_loop::CallbackReplayEnabled) return false;
		LiveSchedulingProbe::restartAttempts.fetch_add(1, std::memory_order_relaxed);
		// A restart may synchronously re-enter this very callback. Forward an
		// unrelated presenter's end, but defer the same presenter's nested end to
		// the outer attempt, which either succeeds or forwards its original once.
		const auto entry = g_liveEndReentry.Begin(reinterpret_cast<uintptr_t>(presenter));
		if (entry != GakuMotion::live_end_loop::Entry::Entered) return entry == GakuMotion::live_end_loop::Entry::NestedSame;
		struct ResetFlag { GakuMotion::live_end_loop::Reentry& value; ~ResetFlag() { value.End(); } } reset{g_liveEndReentry};
		if (!GakuMotion::host::mainThread.isMainThread || !GakuMotion::host::mainThread.isMainThread(GakuMotion::host::mainThread.context)) { LiveSchedulingProbe::restartStatus.store(1); return false; }
		auto& core = GakuMotion::Core::Instance();
		if (!core.stateMutex.try_lock()) { LiveSchedulingProbe::restartStatus.store(2); return false; }
		g_liveEndLockHeld = true;
		struct Unlock { std::recursive_mutex& mutex; ~Unlock() { g_liveEndLockHeld = false; mutex.unlock(); } } unlock{core.stateMutex};
		if (!core.liveLoopEnabled || core.liveLoopOwner != core.liveOwnerToken || core.liveLoopScene != core.liveOwnerScene ||
			!core.liveViewingConfirmed || core.liveTakeoverActive || core.liveTakeoverFault || core.liveTakeoverRequest ||
			core.injectionPolicy.Read().captureDepth != 0 || !GakuMotion::capture::LiveAutoPhotoIdle()) { LiveSchedulingProbe::restartStatus.store(2); return false; }
		const auto access = LiveRuntimeAccess();
		void* scene = reinterpret_cast<void*>(core.liveOwnerToken);
		if (GakuMotion::live_takeover::SceneField(g_liveApi, access, scene, "_live", g_liveApi.presenterClass) != presenter) { LiveSchedulingProbe::restartStatus.store(3); return false; }
		const auto before = GakuMotion::live_takeover::InspectEnd(g_liveApi, access, scene, presenter);
		const double age = g_loopNearEnd ? std::chrono::duration<double>(std::chrono::steady_clock::now() - g_loopNearEndAt).count() : -1;
		int rejection = !before.identity ? 41 : !before.execution ? 42 : !before.pauseKnown ? 43 : before.paused ? 44 :
			!before.durationKnown || !std::isfinite(before.duration) || before.duration <= 0 ? 45 :
			!GakuMotion::live_end_loop::TerminalEvidence(before.timeKnown, before.time, before.duration, g_loopNearEnd, age) ? (before.timeKnown ? 47 : 46) : 0;
		if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][LiveEndInspect] reject=%d identity=%d execution=%d pause_known=%d paused=%d time_known=%d time=%.6f duration_known=%d duration=%.6f recent=%d age=%.3f",
			rejection, int(before.identity), int(before.execution), int(before.pauseKnown), int(before.paused), int(before.timeKnown), before.time,
			int(before.durationKnown), before.duration, int(g_loopNearEnd), age);
		if (rejection) { LiveSchedulingProbe::restartStatus.store(rejection); core.liveControlNotice=GakuMotion::live_end_loop::StatusText(rejection); return false; }
		using namespace GakuMotion::live_end_loop;
		Evidence evidence{core.liveOwnerToken, reinterpret_cast<uintptr_t>(presenter), core.liveOwnerScene, true, true, false, false, false};
		const auto result = g_liveEndLoopGuard.OnEnd(evidence, nullptr, TryRestartEndedLive);
		const bool restarted = result == Decision::SuppressEnd;
		LiveSchedulingProbe::restartStatus.store(restarted ? 6 : 5);
		core.liveControlNotice = restarted ? "已在结尾请求重播并确认进度回到开头；请检查音乐与画面。" : "结尾重播未确认，已恢复原本结束流程。";
		if (!restarted) core.liveLoopEnabled = false;
		if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][LiveEndLoop] restarted=%d before=%.3f duration=%.3f", int(restarted), before.time, before.duration);
		return restarted;
	}
	bool TryInterceptLiveEndCpp(void* presenter) noexcept
	{
		try { return TryInterceptLiveEnd(presenter); } catch (...) { LiveSchedulingProbe::restartStatus.store(-1); return false; }
	}
	bool TryInterceptLiveEndGuarded(void* presenter)
	{
		const bool wasHeld = g_liveEndLockHeld;
		__try { return TryInterceptLiveEndCpp(presenter); } __except(EXCEPTION_EXECUTE_HANDLER) {
			if (!wasHeld && g_liveEndLockHeld) { g_liveEndLockHeld = false; GakuMotion::Core::Instance().stateMutex.unlock(); }
			if (!wasHeld) g_liveEndReentry.End(); LiveSchedulingProbe::restartStatus.store(-1); return false;
		}
	}
	GakuMotion::live_takeover::Evidence CurrentLiveTakeoverEvidence()
	{
		auto& core = GakuMotion::Core::Instance();
		const auto recent = std::chrono::steady_clock::now() - g_lastLiveActorTime < std::chrono::seconds(2);
		const bool actors = core.liveTakeoverActive || (core.liveOwnerToken &&
			core.liveOwnerToken == g_lastLiveActorOwner && core.liveOwnerScene == g_lastLiveActorScene && recent);
		const bool ready = core.liveViewingConfirmed && core.liveObservation.confirmed &&
			GakuMotion::capture::LiveAutoPhotoIdle() && core.injectionPolicy.Read().captureHooksReady &&
			!core.captureSuspended && !core.ensembleRestoreUnconfirmed && actors;
		const bool sameScene = !g_liveTakeoverOwner || (core.liveOwnerToken == g_liveTakeoverOwner &&
			core.liveOwnerScene == g_liveTakeoverScene);
		return {sameScene ? core.liveOwnerToken : 0, ready && sameScene,
			core.liveObservation.confirmed && sameScene, core.liveObservation.paused};
	}
	GakuMotion::live_takeover::Evidence ObserveLiveTakeover(void*)
	{
		RefreshProtectedContext();
		return CurrentLiveTakeoverEvidence();
	}
	bool PauseLiveForTakeover(void*, uint64_t owner)
	{
		auto& core = GakuMotion::Core::Instance();
		return owner && owner == core.liveOwnerToken && core.liveViewingConfirmed &&
			GakuMotion::live_takeover::SetPaused(g_liveApi, LiveRuntimeAccess(), reinterpret_cast<void*>(owner), true);
	}
	bool RestoreLiveActors(void*, uint64_t owner)
	{
		auto& core = GakuMotion::Core::Instance();
		return owner && owner == core.liveOwnerToken && BeginProtectedCapture("Live takeover exit");
	}
	bool ResumeLiveAfterTakeover(void*, uint64_t owner)
	{
		auto& core = GakuMotion::Core::Instance();
		return owner && owner == core.liveOwnerToken && core.liveViewingConfirmed &&
			GakuMotion::live_takeover::SetPaused(g_liveApi, LiveRuntimeAccess(), reinterpret_cast<void*>(owner), false);
	}

	void ProtectedCaptureFault(const char* reason)
	{
		auto& core = GakuMotion::Core::Instance();
		if (!ProtectionOnUnityThread())
		{
			core.injectionPolicy.SetCaptureHooksReady(false);
			g_pendingProtectionFault.store(true, std::memory_order_release);
			if (g_hostContext.logError) g_hostContext.logError("[GakuMotion][Capture] off-thread failure: %s", reason);
			return;
		}
		std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
		RefreshProtectedContext(true);
		core.injectionPolicy.SetCaptureHooksReady(false);
		if (g_sceneOwner.Valid()) RevokeProtectedInjection();
		else
		{
			// Keep all body/camera/stage/physics evidence until a confirmed owner
			// permits checked recovery. Do not treat failed discovery as destruction.
			++core.injectionSession;
			core.captureResumeReason = "owner_unconfirmed";
			core.captureRestoreReport.body = GakuMotion::capture::RestoreState::Unconfirmed;
			if (core.player.audioStarted && core.player.fnPauseAudio) core.player.fnPauseAudio();
			core.player.state = GakuMotion::PlaybackState::Stopped;
			core.player.scrubbing = false;
			if (core.fnNotifyMotionPlaying) core.fnNotifyMotionPlaying(false);
			g_motionSceneAllowed = false;
		}
		core.injectionStatus = "截图保护未能确认原生状态；GakuMotion 已禁用，请查看日志。";
		if (g_hostContext.logError) g_hostContext.logError("[GakuMotion][Capture] fail closed: %s", reason);
	}

	void ProtectedPageChanged(bool pageStable)
	{
		if (!ProtectionOnUnityThread())
		{
			ManualCaptureFault("page transition off Unity thread");
			return;
		}
		auto& core = GakuMotion::Core::Instance();
		std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
		RefreshProtectedContext(true);
		// The latch only marks WillChange -> DidChange. Current page identity
		// comes from the fresh exact TopScreen read, including child navigation.
		if (g_sceneOwner.role == GakuMotion::injection::OwnerRole::OutGame && !pageStable)
		{
			core.injectionPolicy.SetSceneAllowed(false);
			if (CustomCaptureActive()) RevokeProtectedInjection();
		}
	}

	void RefreshProtectedContext(bool forceOwnerRead)
	{
		if (!ProtectionOnUnityThread()) return;
        const LivePhaseTimer timer{g_livePerf.protection};
		auto& core = GakuMotion::Core::Instance();
		std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
		const bool wasAllowed = core.InjectionAllowed();
		int activeHandle = 0; void* exception = nullptr;
		void* args[]{&activeHandle};
		g_activeSceneVerified = g_activeSceneMethod && g_getSceneNameNative && g_faceRuntime.invoke;
		if (g_activeSceneVerified)
		{
			g_faceRuntime.invoke(g_activeSceneMethod, nullptr, args, &exception);
			g_activeSceneVerified = exception == nullptr && activeHandle != 0;
		}
		const std::string name = g_activeSceneVerified
			? Il2CppStringToUtf8(g_getSceneNameNative(activeHandle, nullptr)) : "";
		g_verifiedActiveSceneHandle = g_activeSceneVerified ? activeHandle : 0;
		if (GakuMotion::stage_load::receipt.owner.Valid() &&
			SceneOwnerRuntime::ConfirmedUnloaded(GakuMotion::stage_load::receipt.owner.sceneHandle))
			GakuMotion::stage_load::receipt.Clear();
		const auto ownerObservation = SceneOwnerRuntime::Read(name, forceOwnerRead || g_pendingProtectionFault.load(std::memory_order_acquire));
		g_sceneOwner = ownerObservation.owner;
		g_verifiedOwnerSceneName = ownerObservation.sceneName;
		if (LiveWindOverride::lease.active)
		{
			const bool ownerConfirmed = g_sceneOwner.Valid();
			LiveWindOverride::RetireIfOwnerLost(
				ownerConfirmed ? g_sceneOwner.presenterIdentity : 0,
				ownerConfirmed ? g_sceneOwner.sceneHandle : 0,
				!ownerConfirmed && SceneOwnerRuntime::ConfirmedUnloaded(LiveWindOverride::lease.scene));
		}
		// Read only the fresh, exact current presenter; never scan unrelated Live
		// objects or retain managed pointers across frames. This does not admit
		// injection or change the game playback state.
		if (g_activeSceneVerified && g_sceneOwner.Valid() &&
			ownerObservation.rootClassName == "Campus.Live.LiveScenePresenter")
		{
			const GakuMotion::live_takeover::RuntimeAccess access{
				g_faceRuntime.objectClass, g_faceRuntime.findField, g_faceRuntime.fieldType,
				g_faceRuntime.fieldFlags, g_faceRuntime.typeCode, StageLoader::metadata.classFromType,
				g_faceRuntime.readField, g_faceRuntime.invoke, g_safeBones.unbox};
			core.liveObservation = GakuMotion::live_takeover::Observe(g_liveApi, access,
				reinterpret_cast<void*>(g_sceneOwner.presenterIdentity));
			core.liveOwnerToken = core.liveObservation.confirmed ? g_sceneOwner.presenterIdentity : 0;
			core.liveOwnerScene = core.liveObservation.confirmed ? g_sceneOwner.sceneHandle : 0;
			core.liveViewingConfirmed = core.liveObservation.confirmed && g_liveViewingGate.Allows(
				g_liveApi, access, reinterpret_cast<void*>(g_sceneOwner.presenterIdentity));
		}
		else { core.liveObservation = {}; core.liveOwnerToken = 0; core.liveOwnerScene = 0; core.liveViewingConfirmed = false; }
		// Read-only diagnostic for Live entry and pause tests. Log only class and
		// scene state; do not log account data, actor names or managed pointers.
		if (name == "Live" || name.rfind("env_3d_live_", 0) == 0 ||
			ownerObservation.rootClassName == "Campus.Live.LiveScenePresenter")
		{
			static std::string previous;
			const std::string state = name + "|" + ownerObservation.rootClassName + "|" +
				ownerObservation.reason + "|" + (core.liveObservation.confirmed ?
					(core.liveObservation.paused ? "paused" : "playing") : "unconfirmed");
			if (state != previous && g_hostContext.logInfo)
			{
				g_hostContext.logInfo("[GakuMotion][LiveProbe] scene=%s owner_class=%s owner_reason=%s playback=%s",
					name.c_str(), ownerObservation.rootClassName.c_str(), ownerObservation.reason,
					core.liveObservation.confirmed ? (core.liveObservation.paused ? "paused" : "playing") : "unconfirmed");
				previous = state;
			}
		}
		StageLoadOverride::ObserveActiveScene(g_verifiedActiveSceneHandle, name);
		const bool liveOwner = core.liveViewingConfirmed && core.liveOwnerToken &&
			g_sceneOwner.role == GakuMotion::injection::OwnerRole::Live;
		const bool recentLiveActor = g_lastLiveActorOwner == core.liveOwnerToken && core.liveOwnerToken &&
			g_lastLiveActorScene == core.liveOwnerScene &&
			(std::chrono::steady_clock::now() - g_lastLiveActorTime < std::chrono::seconds(2));
		core.liveTakeoverAvailable = liveOwner && GakuMotion::capture::LiveAutoPhotoIdle() &&
			core.injectionPolicy.Read().captureHooksReady && core.injectionPolicy.Read().captureDepth == 0 &&
			!core.ensembleRestoreUnconfirmed && !core.liveTakeoverFault && (core.liveTakeoverActive || recentLiveActor);
		auto admitted = g_activeSceneVerified ? ownerObservation.context : GakuMotion::injection::Context::Unknown;
		const auto liveAdmission = GakuMotion::injection::LiveTakeoverContext(g_sceneOwner,
			g_liveTakeoverOwner, g_liveTakeoverScene, core.liveTakeoverActive,
			core.liveViewingConfirmed && g_activeSceneVerified, core.liveObservation.paused,
			GakuMotion::capture::LiveReady());
		if (liveAdmission != GakuMotion::injection::Context::Unknown) admitted = liveAdmission;
		core.injectionPolicy.SetContext(admitted);
		g_motionSceneAllowed = core.InjectionAllowed();
		const bool oldSceneLost = g_currentSceneHandle != INT_MIN &&
			(g_boundSceneOwner.ReplacedBy(g_sceneOwner) ||
				(!g_sceneOwner.Valid() && SceneOwnerRuntime::ConfirmedUnloaded(g_boundSceneOwner.sceneHandle)));
		if (oldSceneLost)
		{
			// The old Scene may already have destroyed its actors. Never Rebind or
			// restore cached Unity instances here; orphan stages have a fresh scan.
            ActorModelVisibility::Abandon();
			LiveActorProps::Abandon();
			ClearSecondaryPhysics(true);
			core.AbandonScene();
			HelperClearActorAnimatorCache();
			NativeAudio::Release(GakuMotion::bgm::ReleaseReason::SceneLost);
			g_currentSceneHandle = INT_MIN;
			g_currentSceneName.clear();
			g_boundSceneOwner = {};
		}
		else if (g_sceneOwner.Valid() && ((wasAllowed && !g_motionSceneAllowed) || g_pendingProtectionFault.load(std::memory_order_acquire)))
			RevokeProtectedInjection();
		if (g_sceneOwner.Valid() || oldSceneLost) g_pendingProtectionFault.store(false, std::memory_order_release);
		// A retired asynchronous load can finish even with no actor callbacks.
		StageLoader::EnsureNoOrphanedStages();
		const auto& stage = core.stageManager.settings;
		NativeLiveRuntime::PollRestoration(CanApplyMotionStageLighting() && core.InjectionAllowed() && !core.stageStoppedByTransport &&
			core.stageManager.injectionEnabled && stage.lightingEffectsEnabled && !stage.customNodeControl &&
			stage.liveLighting.mode != GakuMotion::stage_light::Mode::Native, stage.liveLighting);
		core.nativeLiveCatalogNotice = NativeLiveRuntime::catalogNotice;
		if (stage.liveLighting.mode == GakuMotion::stage_light::Mode::SongTimeline)
			core.stageManager.lightingStatusNotice = NativeLiveRuntime::Notice(stage.liveLighting);
		const auto state = core.injectionPolicy.Read();
#ifdef GKMOTION_CAPTURE_DIAGNOSTICS
		PageObservation::Poll(CustomCaptureActive());
#endif
		if (state.captureDepth != 0)
			core.injectionStatus = core.captureSuspended
				? "游戏截图事务尚未结束，自定义注入保持暂停；仅在同一有效会话结束后恢复。"
				: "仍有游戏截图事务未结束，GakuMotion 保持暂停；角色或场景变化后不会恢复旧状态。";
		else if (!g_motionSceneAllowed && !core.captureSuspended)
		{
			core.injectionStatus = !state.captureHooksReady
				? "手动拍照保护不可用，GakuMotion 已禁用；设置仍保留，请查看日志。"
				: "仅支持已验证的偶像摄影场景与更衣室；当前页面的自定义设置不生效。";
		}
		else if (core.captureSuspended)
			core.injectionStatus = "游戏正在截图，自定义注入已临时暂停；拍摄结束后恢复。";
		else
			core.injectionStatus.clear();
#ifdef GKMOTION_CAPTURE_DIAGNOSTICS
		// Stored scene identities are copied values only. Never dereference an
		// old actor merely to explain an admission failure after a scene change.
		struct AdmissionDiagnosticState
		{
			bool activeVerified;
			int activeHandle;
			std::string activeName, ownerName, rootClass, ownerReason;
			GakuMotion::injection::OwnerSnapshot owner;
			int actorHandle;
			bool sceneAllowed, captureHooksReady;
			uint64_t captureDepth;
			bool suspended;
		};
		const AdmissionDiagnosticState current{g_activeSceneVerified, g_verifiedActiveSceneHandle, name,
			g_verifiedOwnerSceneName, ownerObservation.rootClassName, ownerObservation.reason, g_sceneOwner,
			g_currentSceneHandle, state.sceneAllowed, state.captureHooksReady, state.captureDepth, core.captureSuspended};
		static std::string previous;
		const std::string signature = std::to_string(current.activeHandle) + ":" + current.activeName + ":" +
			std::to_string(current.owner.presenterIdentity) + ":" + std::to_string(current.owner.sceneHandle) + ":" +
			current.ownerReason + ":" + std::to_string(current.actorHandle) + ":" + std::to_string(current.sceneAllowed) + ":" +
			std::to_string(current.captureHooksReady) + ":" + std::to_string(current.captureDepth) + ":" +
			std::to_string(current.suspended) + ":" + std::to_string(current.owner.costumePage);
		if (signature != previous && g_hostContext.logInfo)
		{
			g_hostContext.logInfo(
				"[GakuMotion][Admission] active_verified=%d active_scene_handle=%d active_scene=%s owner_confirmed=%d presenter=%llu presenter_class=%s owner_scene_handle=%d owner_scene=%s actor_scene_handle=%d scene_allowed=%d capture_hooks_ready=%d capture_depth=%llu capture_suspended=%d costume_page=%d reason=%s",
				current.activeVerified, current.activeHandle, current.activeName.c_str(), current.owner.confirmed,
				static_cast<unsigned long long>(current.owner.presenterIdentity), current.rootClass.c_str(),
				current.owner.sceneHandle, current.ownerName.c_str(), current.actorHandle, current.sceneAllowed,
				current.captureHooksReady, current.captureDepth, current.suspended, current.owner.costumePage, current.ownerReason.c_str());
			previous = signature;
		}
#endif
	}

	bool HelperLoadBackground(const char* stageKey)
	{
		return StageLoader::LoadBackground(stageKey);
	}

	bool HelperUnloadBackground()
	{
		return StageLoader::UnloadBackground();
	}

	void HelperSetStageTransform(float x, float y, float z, float rotY)
	{
		StageLoader::SetStageTransform(x, y, z, rotY);
	}

	void HelperSetLoadedStageRoot(void* go)
	{
		StageLoader::SetLoadedStageRoot(go);
	}

	// -----------------------------------------------------------------------------
	// Phase 0：宿主 context 能力探测（HostCaps）
	// -----------------------------------------------------------------------------
	// Init copies only the prefix guaranteed by the host API version. API v1
	// has no playback-state callbacks; those fields remain zero. VirtualQuery
	// is an additional callback sanity check, not a context-size negotiation.
	struct HostCaps
	{
		uint32_t apiVersion{0};
		bool hasLogInfo{false};
		bool hasLogWarn{false};
		bool hasIsVRActive{false};
		bool hasVRifyLiveGaze{false};
		bool setMotionPlayingValid{false};
		bool isMotionPlayingValid{false};
	};

	HostCaps g_hostCaps{};

	bool LooksCallable(const void* ptr)
	{
		if (!ptr) return false;
		MEMORY_BASIC_INFORMATION mbi{};
		if (VirtualQuery(ptr, &mbi, sizeof(mbi)) == 0) return false;
		if (mbi.State != MEM_COMMIT) return false;
		if (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return false;
		const DWORD prot = mbi.Protect & 0xFF;
		return prot == PAGE_EXECUTE || prot == PAGE_EXECUTE_READ ||
			prot == PAGE_EXECUTE_READWRITE || prot == PAGE_EXECUTE_WRITECOPY;
	}

	void ValidateHostContext()
	{
		g_hostCaps = HostCaps{};
		g_hostCaps.apiVersion = g_hostContext.apiVersion;
		g_hostCaps.hasLogInfo = LooksCallable(reinterpret_cast<const void*>(g_hostContext.logInfo));
		g_hostCaps.hasLogWarn = LooksCallable(reinterpret_cast<const void*>(g_hostContext.logWarn));
		g_hostCaps.hasIsVRActive = LooksCallable(reinterpret_cast<const void*>(g_hostContext.isVRActive));
		g_hostCaps.hasVRifyLiveGaze = LooksCallable(reinterpret_cast<const void*>(g_hostContext.isVRifyLiveGazeActive));
		// These adapter hooks always exist; VR queries have no service equivalent.
		g_hostCaps.setMotionPlayingValid = LooksCallable(reinterpret_cast<const void*>(g_hostContext.setMotionPlaying));
		g_hostCaps.isMotionPlayingValid = LooksCallable(reinterpret_cast<const void*>(g_hostContext.isMotionPlaying));

		if (g_hostCaps.hasLogInfo)
		{
			g_hostContext.logInfo(
				"[GakuMotion] Host API v%u caps: log=%d warn=%d vr=%d liveGaze=%d setMotionPlaying=%d isMotionPlaying=%d",
				g_hostCaps.apiVersion, g_hostCaps.hasLogInfo, g_hostCaps.hasLogWarn,
				g_hostCaps.hasIsVRActive, g_hostCaps.hasVRifyLiveGaze,
				g_hostCaps.setMotionPlayingValid, g_hostCaps.isMotionPlayingValid);
		}
		if (g_hostCaps.hasLogWarn && !g_hostCaps.setMotionPlayingValid)
		{
			g_hostContext.logWarn(
				"[GakuMotion] Host provided no valid setMotionPlaying callback (older context?); playback-state reporting disabled");
		}
	}

	// 统一的播放状态上报（能力缺失时静默跳过，绝不调用野指针）
	void NotifyHostMotionPlaying(bool playing)
	{
		playing = playing && GakuMotion::Core::Instance().player.state == GakuMotion::PlaybackState::Playing;
		if (g_hostCaps.setMotionPlayingValid && g_hostContext.setMotionPlaying)
		{
			g_hostContext.setMotionPlaying(playing);
		}
	}
} // namespace

#include "plugin/GkPluginNativeInit.inl"

#include "plugin/GkPluginRuntimeReady.inl"

// =============================================================================
// 热键采样辅助
// =============================================================================
// 实机故障：暂停一段时间后无人操作，日志却出现
//   [Config] switch prev -> like JENNIE
//   [Config] switch next -> Fighting My Way
// 即`.` / `,` 在「无人按键」时触发。根因是旧写法`GetAsyncKeyState(vk) & 1`：
//低位 bit 的语义是「自上次调用以来该键是否被按下过」，它有两个致命性质：
//   (a) 粘滞——按键状态是在你读它的时候才被清掉的。掉帧/切场景/窗口失焦期间
//       本函数可能几十秒不被调用，用户在别的程序里敲的键全部堆积在bit 里，
//       帧循环恢复后的第一次读取就会一次性「补发」历史按键；
//   (b) 不区分前台窗口——GetAsyncKeyState 报的是物理键态，与「发给谁」无关。
// 此外长按的系统自动重复会被当成一串新按下，导致按住不放连环切歌。
//
// 修法（见 GkHotkey.hpp）：只用 0x8000 高位（真实物理按下态）自己做上升沿，
// 焦点不在本进程时一律不触发，且焦点切换瞬间清空沿基线，使失焦期间的按键
// 永不补发。下面两个函数把 Win32 状态翻译成 HotkeyGate 的输入。
static bool IsGameForeground()
{
	HWND fg = GetForegroundWindow();
	if (!fg) return false;
	DWORD fgPid = 0;
	GetWindowThreadProcessId(fg, &fgPid);
	return fgPid == GetCurrentProcessId();
}

static GakuMotion::HotkeyGate g_hotkeys;

// Materialises the deferred managed System.Type handles. Runtime-ready may run
// on a loader worker thread, where creating managed objects is not allowed, so
// every il2cpp_type_get_object call waits for the Unity main thread.
static void ResolveDeferredManagedTypes()
{
	if (!il2cpp_class_get_type || !il2cpp_type_get_object) return;
	if (g_pendingAnimatorTypeObj.load(std::memory_order_acquire) && g_animatorKlass)
	{
		if (void* typePtr = il2cpp_class_get_type(g_animatorKlass))
		{
			g_animatorTypeObj = il2cpp_type_get_object(typePtr);
			g_pendingAnimatorTypeObj.store(false, std::memory_order_release);
		}
	}
	if (g_pendingTransformTypeObj.load(std::memory_order_acquire) && g_transformKlass)
	{
		if (void* typePtr = il2cpp_class_get_type(g_transformKlass))
		{
			g_transformTypeObj = il2cpp_type_get_object(typePtr);
			g_pendingTransformTypeObj.store(false, std::memory_order_release);
		}
	}
	if (g_pendingFaceModelTypeObj.load(std::memory_order_acquire) && g_faceModelClass)
	{
		if (void* typePtr = il2cpp_class_get_type(g_faceModelClass))
		{
			g_faceModelTypeObj = il2cpp_type_get_object(typePtr);
			g_pendingFaceModelTypeObj.store(false, std::memory_order_release);
		}
	}
}

static bool EnsureRuntimeReadyForActor(void* activeActor, void (*initialize)(void*))
{
	if (g_runtimeReady.load(std::memory_order_acquire)) return true;
	if (!activeActor || !initialize) return false;
	// The loader may not have delivered runtime-ready yet; the first actor
	// callback is a safe Unity-thread retry and is a no-op once it has run.
	initialize(nullptr);
	return g_runtimeReady.load(std::memory_order_acquire);
}

// Reuse the exact typed Unity finder already validated for the scene bridge.
// Search only an admitted owner scene, at most four times per second unless a
// scene boundary or a target-selection command requires a fresh admission check.
// No callbacks, managed pointers or speculative metadata are exposed to ImGui.
#include "plugin/GkPluginSceneActors.inl"

namespace {
    using PluginTickClock = std::chrono::steady_clock;
    thread_local PluginTickClock::duration g_actorTickTime{};
    thread_local PluginTickClock::duration g_frameTickTime{};
    thread_local unsigned g_actorTickCalls{};

    struct PluginTickTimer {
        PluginTickClock::duration& total;
        PluginTickClock::time_point begin = PluginTickClock::now();
        ~PluginTickTimer() { total += PluginTickClock::now() - begin; }
    };
}

#include "GkRecordingService.inl"

#include "plugin/GkPluginActorTick.inl"

// Read-only context for an independent frame monitor, called on the Unity thread.
extern "C" GAKU_PLUGIN_EXPORT int GakuMotion_GetFrameContext(GakuFrameContextV1* out, uint32_t size)
{
    if (!out || size != sizeof(*out)) return -1;
    auto& core = GakuMotion::Core::Instance();
    std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
    GakuFrameContextV1 snapshot{};
    snapshot.version=1; snapshot.size=sizeof(snapshot);
    snapshot.liveConfirmed=core.liveViewingConfirmed && core.liveObservation.confirmed;
    snapshot.livePaused=core.liveObservation.paused; snapshot.takeover=core.liveTakeoverActive;
    for (const auto& follower : core.ensemble.Followers()) if (follower.player && follower.actorToken) ++snapshot.boundFollowers;
    snapshot.liveTime=core.liveObservation.time; snapshot.motionTime=core.player.currentTime;
    const auto& physics=g_physicsDiagnostic;
    snapshot.physicsRequested=physics.requested_backend; snapshot.physicsActual=physics.actual_backend;
    snapshot.physicsDispatchNs=physics.dispatch_last_ns;
    snapshot.physicsNativeNs=physics.bridge_native_calls ? physics.bridge_native_total_ns / physics.bridge_native_calls : 0;
    snapshot.physicsSolverNs=physics.native_solver_calls ? physics.native_solver_total_ns / physics.native_solver_calls : 0;
    snapshot.physicsFailures=physics.bridge_failures; snapshot.physicsExpired=physics.bridge_expired_skips;
    snapshot.physicsIdentitySkips=physics.bridge_identity_skips;
    *out=snapshot; return 1;
}

extern "C" GAKU_PLUGIN_EXPORT int GakuMotion_GetPhysicsDiagnostics(
	void* actor, GakuPhysicsDiagnosticSnapshot* out, uint32_t size)
{
	if (!actor || !out || size != sizeof(*out)) return -1;
	if (g_physicsDiagnostic.actor != reinterpret_cast<uintptr_t>(actor)) return 0;
	*out = g_physicsDiagnostic;
	return 1;
}

// Optional read-only observer entry point. Recorder calls on Unity's main
// thread; the lease enables readback on subsequent writes for two seconds.
extern "C" GAKU_PLUGIN_EXPORT int GakuMotion_GetFaceDiagnostics(
	void* actor, GakuFaceDiagnosticSnapshot* out, uint32_t size)
{
	if (!actor || !out || size != sizeof(*out)) return -1;
	auto& player = GakuMotion::Core::Instance().player;
	auto it = player.controller.bindings.find(actor);
	if (it == player.controller.bindings.end() || player.state == GakuMotion::PlaybackState::Stopped) return 0;
	auto& face = it->second.face;
	face.Observe();
	std::memset(out, 0, sizeof(*out));
	out->version = GAKU_FACE_DIAGNOSTICS_VERSION;
	out->size = sizeof(*out);
	out->status = face.diagnosticStatus;
	out->sequence = face.diagnosticSequence;
	out->qpc_ticks = face.diagnosticTicks;
	out->actor = reinterpret_cast<uintptr_t>(actor);
	out->model = reinterpret_cast<uintptr_t>(face.diagnosticModel);
	out->clip_time = face.diagnosticTime;
	out->playback_state = static_cast<int32_t>(player.state);
	out->unity_frame = face.diagnosticUnityFrame;
	out->channel_count = static_cast<uint32_t>(face.diagnosticChannels.size());
	for (size_t i = 0; i < face.diagnosticChannels.size(); ++i)
		out->channels[i] = face.diagnosticChannels[i];
	return 1;
}

constexpr const char* kShowGuiActionId = "show-gui";
constexpr const char* kReloadOverridesActionId = "reload-overrides";
constexpr const char* kToggleOverridesActionId = "toggle-overrides";

void ReloadOverridesHotkey(void*)
{
	auto& core = GakuMotion::Core::Instance();
	std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
	if (!core.InjectionAllowed()) return;
	core.LoadOverrides(true);
}
void ToggleOverridesHotkey(void*)
{
	auto& core = GakuMotion::Core::Instance();
	std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
	if (!core.InjectionAllowed()) return;
	core.ToggleOverrides();
}

// Runs on the Unity main thread: the loader's hotkey registry dispatches there,
// so touching Core/gui state is safe.
void ShowGuiHotkey(void*)
{
	GakuMotion::Core::Instance().gui.showWindow = true;
	if (GakuMotion::host::desktopWindow.requestShow)
		GakuMotion::host::desktopWindow.requestShow(GakuMotion::host::desktopWindow.context);
	GakuMotion::host::Info("[GakuMotion] Hotkey Ctrl+M: showWindow=TRUE");
}

void MotionShutdown(void*)
{
    GakuMotion::visual_handoff::Request(0);
    GakuMotion::camera_handoff::Request(0);
	std::lock_guard<std::mutex> lifecycleLock(g_lifecycleMutex);
	if (!g_pluginInitialized) return;
	g_runtimeReady.store(false, std::memory_order_release);
	if (g_webPanelBridge) g_webPanelBridge->Invalidate("plugin-shutdown");
	GakuMotion::host::UnregisterHotkey(kShowGuiActionId);
	GakuMotion::host::UnregisterHotkey(kReloadOverridesActionId);
	GakuMotion::host::UnregisterHotkey(kToggleOverridesActionId);
	auto& core = GakuMotion::Core::Instance();
	std::lock_guard<std::recursive_mutex> stateLock(core.stateMutex);
	if (g_costumeCapture.Opened()) FinishCostumeCapture(core, "shutdown", false);
	ShutdownAutoToolsAdapter();
	core.SetControlActive(false);
	core.WaitForLibraryRefresh();
	core.libraryTempo.Wait();
	core.injectionPolicy.SetSceneAllowed(false);
	core.injectionPolicy.SetCaptureHooksReady(false);
	if (GakuMotion::host::mainThread.isMainThread &&
		GakuMotion::host::mainThread.isMainThread(GakuMotion::host::mainThread.context))
	{
		NativeSwingRenderPreview::Shutdown();
		LiveAspectPreview::Restore(LiveAspectPreview::lease.owner && g_sceneOwner.Valid() &&
			LiveAspectPreview::lease.owner == g_sceneOwner.presenterIdentity &&
			LiveAspectPreview::lease.scene == g_sceneOwner.sceneHandle);
		if(LiveActorClockMvp::active)RestoreActorClockMvp("shutdown");
		RevokeProtectedInjection();
	}
	LiveEquipmentRuntime::Shutdown();
	GakuMotion::capture::Shutdown();
	NativeLiveRuntime::Shutdown();
	StageLoadOverride::Shutdown();
	PhotographyBgm::Release();
	ExternalStage::ResetTimeline();
	ExternalStage::Tick(false, 0, {}, nullptr);
	SceneOwnerRuntime::Shutdown();
	ReleasePendingFileDialog();
	core.gui.browsePendingKind = -1;
	NativeAudio::Release(GakuMotion::bgm::ReleaseReason::Shutdown);
	const auto bgmStatus = g_bgmLease.GetSnapshot().status;
	const auto& bgmSnapshot = g_bgmLease.GetSnapshot();
	if (bgmSnapshot.held && g_hostContext.logWarn)
		g_hostContext.logWarn("[GakuMotion][NativeBgm] shutdown restoration pending: %s; held=%d owns_mutation=%d (no off-thread game call)",
			GakuMotion::bgm::StatusName(bgmStatus), bgmSnapshot.held, bgmSnapshot.ownsMutation);
	if (g_voiceLease.GetSnapshot().held && g_hostContext.logWarn)
		g_hostContext.logWarn("[GakuMotion][NativeAudio] Voice shutdown restoration pending: %s (no off-thread game call)",
			GakuMotion::bgm::StatusName(g_voiceLease.GetSnapshot().status));
	if (g_seLease.GetSnapshot().held && g_hostContext.logWarn)
		g_hostContext.logWarn("[GakuMotion][NativeAudio] Se shutdown restoration pending: %s",
			GakuMotion::bgm::StatusName(g_seLease.GetSnapshot().status));
	// Join native jobs before plugin code disappears. NativeAOT stays loaded
	// for the process lifetime; unloading its runtime is unsupported.
	GakuMotion::csharp_import::Shutdown();
	ClearSecondaryPhysics();
	if (!g_followerBridge.Shutdown()) g_burstBridge.Shutdown();
	NativeFace::Shutdown();
	EyeGazeProbe::Shutdown();
	BodyShadowProbe::Shutdown();
	g_bodyShadowProbeAttempted = false;
	GroundShadowProbe::Shutdown();
	g_groundShadowProbeAttempted = false;
	ActorGroundShadow::Reset();
	LiveSchedulingProbe::Shutdown();
	CameraBridge::Shutdown();
	g_cameraAttempted = false;
	core.AbandonScene();
	HelperAudioStop();
	GakuMotion::host::SetPlaying(false);
	if (g_hostContext.logInfo)
	{
		g_hostContext.logInfo("[GakuMotion] Plugin shut down.");
	}
	ResetRecording();
	g_trackCoverCache.Stop();
	g_audioPlugin.BindHost(nullptr);
	g_pluginInitialized = false;
}

namespace {

// Native activation: connect the loader services, publish the playback contract,
// fill the host adapter and initialize config/audio/import. Runs before Unity
// exists, so it must not call managed code.
#include "plugin/GkPluginWebPanelCapture.inl"
#include "GkWebPanelHost.inl"

#include "plugin/GkPluginStageServices.inl"

#include "plugin/GkPluginControlServices.inl"
#include "plugin/GkPluginDiagnostics.inl"

GakuStatus MotionActivate(const GakuHostApi* host, void** pluginState)
{
	if (!pluginState) return GAKU_E_INVALID_ARGUMENT;
	if (g_pluginInitialized) return GAKU_E_CONFLICT;
	const auto status = GakuMotion::host::Connect(host);
	if (status != GAKU_OK) return status;
	const auto published = GakuMotion::host::PublishPlayback();
	if (published != GAKU_OK) return published;

	g_hostContext = MotionHostContext{};
	g_hostContext.apiVersion = GAKU_ABI_VERSION;
	g_hostContext.gameRoot = GakuMotion::host::runtime.gameRoot;
	g_hostContext.localRoot = GakuMotion::host::runtime.localRoot;
	g_hostContext.pluginsRoot = GakuMotion::host::runtime.pluginsRoot;
	std::error_code diagnosticsError;
	g_developerDiagnostics = g_hostContext.gameRoot && std::filesystem::is_regular_file(
		std::filesystem::path(g_hostContext.gameRoot) / L"GakuLoader" / L"Configs" / L"gaku-diagnostics.enabled",
		diagnosticsError);
    LiveCodeCapture::enabled = g_hostContext.gameRoot && std::filesystem::is_regular_file(
        std::filesystem::path(g_hostContext.gameRoot) / L"GakuLoader" / L"Configs" / L"gaku-live-code.enabled",
        diagnosticsError);
	g_hostContext.gameAssemblyHandle = GakuMotion::host::runtime.getGameAssembly();
	g_hostContext.logInfo = MotionLogInfo;
	g_hostContext.logWarn = MotionLogWarn;
	g_hostContext.logError = MotionLogError;
	// The loader ABI exposes no VR query; those probes stay null and the gaze
	// feature reports itself unavailable.
	g_hostContext.isVRActive = nullptr;
	g_hostContext.isVRifyLiveGazeActive = nullptr;
	g_hostContext.setMotionPlaying = MotionSetMotionPlaying;
	g_hostContext.isMotionPlaying = MotionIsMotionPlaying;

	g_audioPlugin.BindHost(&GakuMotion::host::api);
	if (!InitializeMotion()) return GAKU_E_INTERNAL;
	g_autoToolsShuttingDown.store(false, std::memory_order_release);
	GakuMotion::Core::Instance().SetControlActive(true);
	const auto controlStatus = PublishControlApi();
	if (controlStatus != GAKU_OK) MotionLogWarn("[GakuMotion] Control API v0 unavailable (%d)", controlStatus);
	const auto controlV1Status = PublishControlV1Api();
	if (controlV1Status != GAKU_OK) MotionLogWarn("[GakuMotion] Control API v1 unavailable (%d)", controlV1Status);
	const auto diagnosticsStatus = PublishDiagnosticsApi();
	if (diagnosticsStatus != GAKU_OK) MotionLogWarn("[GakuMotion] Diagnostics API v1 unavailable (%d)", diagnosticsStatus);
	const auto actorStatus = PublishActorApi();
	if (actorStatus != GAKU_OK) MotionLogWarn("[GakuMotion] Selected actor API unavailable (%d)", actorStatus);
	const auto sceneNodeStatus = PublishSceneNodesApi();
	if (sceneNodeStatus != GAKU_OK) MotionLogWarn("[GakuMotion] Scene nodes API unavailable (%d)", sceneNodeStatus);
	const auto clockStatus = PublishRecordingClock();
	const auto equipmentStatus = LiveEquipmentRuntime::Publish();
	if (equipmentStatus != GAKU_OK)
		MotionLogWarn("[GakuMotion] Live equipment service unavailable (%d)", equipmentStatus);
	if (PublishStageMotionInput() != GAKU_OK)
		MotionLogWarn("[GakuMotion] Stage actor and playback input unavailable");
	const auto stageStatus = PublishCaptureStageState();
	if (stageStatus != GAKU_OK)
		MotionLogWarn("[GakuMotion] Capture stage state unavailable (%d)", stageStatus);
	if (clockStatus != GAKU_OK)
		MotionLogWarn("[GakuMotion] Recording clock unavailable (%d)", clockStatus);
	const auto actorReleaseStatus = PublishActorReleaseApi();
	if (actorReleaseStatus != GAKU_OK)
		MotionLogWarn("[GakuMotion] Actor release service unavailable (%d)", actorReleaseStatus);
	*pluginState = &GakuMotion::Core::Instance();

	if (g_webPanelBridge) g_webPanelBridge->Invalidate("plugin-reactivation");
	wchar_t nativePanel[4]{};
	auto webPanelHooks = MakeWebPanelHooks();
	if (GetEnvironmentVariableW(L"GAKUMOTION_NATIVE_PANEL", nativePanel, std::size(nativePanel)) == 1 && nativePanel[0] == L'1')
		webPanelHooks.assetsDirs = {};
	g_webPanelBridge = new GakuMotion::webpanel::Bridge(GakuMotion::Core::Instance(), std::move(webPanelHooks));
	const auto webPanelStatus = PublishWebPanelApi();
	if (webPanelStatus != GAKU_OK)
		MotionLogWarn("[GakuMotion] Web panel service unavailable (%d)", webPanelStatus);

	const auto hotkey = GakuMotion::host::RegisterHotkey(kShowGuiActionId, "Show Motion controls",
		'M', GAKU_HOTKEY_MOD_CTRL, ShowGuiHotkey);
	if (hotkey == GAKU_OK)
		GakuMotion::host::Info("[GakuMotion] Hotkey Ctrl+M registered for the motion controls panel");
	else
		GakuMotion::host::Warn(
			"[GakuMotion] hotkey service unavailable (status=%d); Ctrl+M disabled", hotkey);
	// Plain F11 belongs to Localify (toggle-fullscreen). Registering it here too
	// made the loader refuse BOTH bindings, so the user lost fullscreen and the
	// reload. Shift+F11 keeps the pair distinct without touching Localify.
	const auto reloadKey = GakuMotion::host::RegisterHotkey(kReloadOverridesActionId,
		"Reload bone overrides", VK_F11, GAKU_HOTKEY_MOD_SHIFT, ReloadOverridesHotkey);
	const auto toggleKey = GakuMotion::host::RegisterHotkey(kToggleOverridesActionId,
		"Toggle bone overrides", VK_F11, GAKU_HOTKEY_MOD_CTRL, ToggleOverridesHotkey);
	if (reloadKey != GAKU_OK || toggleKey != GAKU_OK)
		GakuMotion::host::Warn("[GakuMotion] hotkey registrations: Shift+F11 reload=%d Ctrl+F11 toggle=%d",
			reloadKey, toggleKey);
	GakuMotion::host::Info("[GakuMotion][GakuLoader] ABI v1 services connected; camera hooks leased from the loader; KineTexture consumer active");
	return GAKU_OK;
}

#include "plugin/GkPluginFrameTick.inl"

void RenderGmlMotion(void*)
{
#if defined(GKMOTION_ENABLE_IMGUI) || defined(HAS_IMGUI)
	if (!g_runtimeReady.load(std::memory_order_acquire) || !GakuMotion::host::desktop.bind) return;
	const GakuImGuiAbi abi{IMGUI_VERSION_NUM, sizeof(ImGuiIO), sizeof(ImGuiStyle),
		sizeof(ImDrawVert), sizeof(ImDrawIdx), sizeof(ImWchar)};
	GakuDesktopUiBinding binding{};
	const auto status = GakuMotion::host::desktop.bind(&abi, sizeof(binding), &binding);
	if (status != GAKU_OK || !binding.imguiContext || !binding.alloc || !binding.free) return;
	// ImGui allocations may persist in plugin UI objects between callbacks. Keep
	// the negotiated host allocator for their entire lifetime, including teardown.
	ImGui::SetAllocatorFunctions(binding.alloc, binding.free, binding.allocatorUserData);
	auto* previous = ImGui::GetCurrentContext();
	ImGui::SetCurrentContext(static_cast<ImGuiContext*>(binding.imguiContext));
	GakuMotion::Core::Instance().OnRenderGui(
		GakuMotion::host::desktopWindow.presentationKind == GAKU_DESKTOP_PRESENTATION_PLUGIN_PANEL);
	ImGui::SetCurrentContext(previous);
	static bool logged = false;
	if (!logged) {
		logged = true;
		GakuMotion::host::Info("[GakuMotion][GakuLoader] desktop UI callback rendered with negotiated ImGui context/allocator");
	}
#endif
}
}

namespace GakuMotion::Log {
// Single choke point for every GakuMotion diagnostic that goes through GkLog.
// Kept out of the anonymous namespace above so the header declaration resolves
// to external linkage; the wire levels stay exactly the three the ABI defines.
void Write(Level level, const char* format, ...)
{
	if (!format) return;
	char buffer[2048]{};
	va_list args;
	va_start(args, format);
	std::vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);
	switch (level)
	{
	case Level::Error: MotionLogError("%s", buffer); break;
	case Level::Warn: MotionLogWarn("%s", buffer); break;
	case Level::Info: MotionLogInfo("%s", buffer); break;
	case Level::Debug:
		// Reachable only from a development build: GM_DEBUG compiles to nothing
		// when GAKUMOTION_LOG_FLOOR > 0, so release never emits this path.
		MotionLogInfo("[D] %s", buffer);
		break;
	}
}
} // namespace GakuMotion::Log

extern "C" GAKU_PLUGIN_EXPORT GakuStatus GakuPlugin_Query(
	uint32_t requestedAbi, uint32_t outputSize, GakuPluginDescriptor* output)
{
	if (requestedAbi != GAKU_ABI_VERSION) return GAKU_E_VERSION;
	if (!output) return GAKU_E_INVALID_ARGUMENT;
	if (outputSize < sizeof(GakuPluginDescriptor)) return GAKU_E_SIZE;
	const GakuPluginDescriptor descriptor{GAKU_ABI_VERSION, sizeof(GakuPluginDescriptor),
		"gakumotion", "GakuMotion", kPluginVersion,
		MotionActivate, MotionRuntimeReady, MotionTick, MotionActorTick,
		RenderGmlMotion, MotionShutdown};
	*output = descriptor;
	return GAKU_OK;
}

extern "C" GAKU_PLUGIN_EXPORT GakuStatus GakuPlugin_QueryMetadata(
	uint32_t requestedAbi, uint32_t outputSize, GakuPluginMetadataV1* output)
{
	if (requestedAbi != GAKU_METADATA_ABI_VERSION) return GAKU_E_VERSION;
	if (!output) return GAKU_E_INVALID_ARGUMENT;
	if (outputSize < sizeof(GakuPluginMetadataV1)) return GAKU_E_SIZE;

	static const GakuPluginLocalizedTextV1 kLocalizedSummaries[] = {
		{"en", "Custom VMD/motion playback, facial retargeting, camera, and stage studio plugin for GakuLoader."},
		{"zh-Hans", "适用于 GakuLoader 的自定义 VMD/动作回放、表情重定向、镜头与舞台摄影棚插件。"},
		{"zh-Hant", "適用於 GakuLoader 的自訂 VMD/動作回放、表情重定向、鏡頭與舞台攝影棚外掛。"},
		{"ja", "GakuLoader 向けのカスタム VMD・モーション再生、表情リターゲット、カメラおよびステージスタジオプラグイン。"},
	};
	static const GakuPluginDependencyV1 kDependencies[] = {
		{"gakuaudio", "GakuAudio", ">=0.1.0", GAKU_DEPENDENCY_OPTIONAL, 0u},
	};
	static const char* const kAuxiliaryDlls[] = {
		"GakuBurstBridge.dll",
		"GakuMotion.VmdImporter.Native.dll",
	};

	const GakuPluginMetadataV1 metadata{
		GAKU_METADATA_ABI_VERSION,
		sizeof(GakuPluginMetadataV1),
		"crested-ezios",
		0u,
		0u,
		nullptr,
		"",
		"beta",
		"Custom VMD/motion playback, facial retargeting, camera, and stage studio plugin for GakuLoader.",
		static_cast<uint32_t>(std::size(kLocalizedSummaries)),
		0u,
		kLocalizedSummaries,
		"https://github.com/crested-ezios/GakuMotion",
		"https://github.com/crested-ezios/GakuMotion/releases",
		"https://github.com/crested-ezios/GakuMotion/issues",
		"MIT",
		"1.1.0",
		static_cast<uint32_t>(std::size(kDependencies)),
		0u,
		kDependencies,
		static_cast<uint32_t>(std::size(kAuxiliaryDlls)),
		0u,
		kAuxiliaryDlls,
	};
	*output = metadata;
	return GAKU_OK;
}
