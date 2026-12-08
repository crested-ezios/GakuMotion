#pragma once

#include "GkMotionData.hpp"
#include "GkLog.hpp"
#include "GkIdolController.hpp"
#include "GkMotionPlayer.hpp"
#include "GkEnsembleRuntime.hpp"
#include "GkNumberedMotion.hpp"
#include "GkFolderLibrary.hpp"
#include "GkLookAtManager.hpp"
#include "GkRuntimeConfig.hpp"
#include "GkBoneOverride.hpp"
#include "GkGuiOverlay.hpp"
#include "GkPlaylist.hpp"
#include "GkLibraryState.hpp"
#include "GkLibraryDelete.hpp"
#include "GkInjectionPolicy.hpp"
#include "GkLiveObservation.hpp"
#include "GkCaptureSafety.hpp"
#include "GkStageLoadSettings.hpp"
#include "GkStagePropTimeline.hpp"
#include "GkDataLayout.hpp"
#include "GkVisualHandoff.hpp"
#include "GkCameraHandoff.hpp"
#include "GkControlRequests.hpp"
#include "GkControlV1Requests.hpp"
#include "GkStageFormation.hpp"
#include "GkStageStudioSettings.hpp"
#include "GakuMotionClock.h"
#include "GkCharacterNames.hpp"
#include "GakuMotionActor.h"
#include "GkLibraryTempo.hpp"

#include <cstdarg>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>
#include <filesystem>
#include <atomic>
#include <mutex>
#include <deque>
#include <future>
#include <chrono>

namespace GakuMotion
{
	namespace control_v0 = control::v0;
	namespace control_v1 = control::v1;
	// -----------------------------------------------------------------------------
	// 日志格式化小工具（避免在 Core 各处重复写 snprintf 样板）
	// -----------------------------------------------------------------------------
	namespace detail
	{
		inline std::string FormatMsg(const char* fmt, ...)
		{
			char buf[1024]{};
			va_list args;
			va_start(args, fmt);
			std::vsnprintf(buf, sizeof(buf), fmt, args);
			va_end(args);
			return std::string(buf);
		}
	} // namespace detail

	// -----------------------------------------------------------------------------
	// Core：GakuMotion 运行时的唯一聚合根
	// -----------------------------------------------------------------------------
	// 职责边界（阶段一）：
	//   1. 持有播放器 / 视线管理器 / 控制面板骨架 / 运行时配置 / 骨骼覆盖集合；
	//   2. 每帧在 OnLateUpdate 内消费 control.json 的声明式状态与一次性命令；
	//   3. 维护曲目库索引与「当前激活角色」的状态快照（供面板与日志使用）。
	// 正式宿主为 GML；插件入口将版本化服务适配为本模块的有限回调，
	// 本文件不直接依赖 Windows API，便于离线单元测试（tests/test_core.cpp）。
	// -----------------------------------------------------------------------------
	class Core
	{
	public:
		Core()
		{
			player.audioOpenGuardContext = this;
			player.fnCanOpenAudio = [](void* context) { return static_cast<Core*>(context)->CanOpenLoadedAudio(); };
			player.playbackStartContext = this;
			player.fnOnPlaybackStarted = [](void* context)
			{
				auto& stage = static_cast<Core*>(context)->stageManager;
				std::lock_guard<std::mutex> lock(stage.stageMutex);
				if (!stage.settings.muteNativeBgm) stage.settings.muteNativeBgm = true;
			};
		}
		static Core& Instance()
		{
			static Core s_instance;
			return s_instance;
		}

		LiveFrameMonitor liveFrameMonitor;
		MotionPlayer player;
		EnsembleRuntime ensemble;
		bool ensembleRestoreUnconfirmed{false};
		std::string ensembleNotice;
        std::vector<uint64_t> ensembleAutoActors;
        uint64_t ensembleAutoEpoch{0}, ensembleAutoGeneration{0};
        bool ensembleAutoAlignPending{false};
        uint64_t ensembleAutoAlignSession{0}, ensembleAutoAlignEpoch{0};
		std::vector<std::string> followerPhysicsStatus = std::vector<std::string>(2);
		struct EnsemblePresetRole { bool enabled{false}; Vector3 world{}; float heading{0}; };
		struct EnsemblePreset { std::string name; std::array<EnsemblePresetRole, 3> roles{}; };
		std::vector<EnsemblePreset> ensemblePresets;
		std::string ensemblePresetNotice;
		std::string ensemblePresetPath;

		bool (*fnReadFormationOrigin)(const std::string&, Vector3&){nullptr};
		void RememberCurrentPlacement()
		{
			if (const auto* actor = sceneActorRegistry.Find(player.controller.targetActor))
				ensemble.RememberPlacement(actor->token, player.controller.initialPositionOffset,
				                           player.controller.initialYawDegrees);
		}
		bool RestoreEnsemble()
		{
			if (ensembleRestoreUnconfirmed) return false;
			if (ensemble.RestoreLive(sceneActorRegistry) && !ensemble.RestoreUnconfirmed()) return !ensembleRestoreUnconfirmed;
			ensembleRestoreUnconfirmed = true;
			ensembleNotice = "多角色恢复未确认，已停止动作注入";
			player.Pause();
			NotifyMotionPlaying(false);
			return false;
		}
		CameraController camera;
		LookAtManager lookAt;
		GuiOverlay gui;
		StageManager stageManager;
		std::string stageLoadNotice;
		studio::Settings studioSettings;
		uint64_t studioRevision{1};
		std::string studioLightingNotice, studioVideoNotice;
		stage_load::SceneMusicPreference photographySceneMusic;
		std::string nativeLiveCatalogNotice;
		tempo::Library libraryTempo;
		void UpdateLibraryTempo()
		{
			const auto mode=stageManager.settings.liveLighting.mode;
			const bool needed=mode==stage_light::Mode::SongTimeline || mode==stage_light::Mode::AutoBeat;
			libraryTempo.Update(needed && !loadedMotionKey.empty() && !loadedSourceMissing && !loadedSourceChanged ? player.currentMotionDir : "",loadedMotionGeneration);
		}
		double LightingAudioTime(double performanceTime) const
		{ return TrackSourceTime(static_cast<float>(performanceTime),player.timing.audio); }
		bool LibraryTempoReady() const
		{ return !loadedMotionKey.empty() && !loadedSourceMissing && !loadedSourceChanged && libraryTempo.Matches(player.currentMotionDir,loadedMotionGeneration) && libraryTempo.value.Ready(); }
		injection::Policy injectionPolicy;
		// The runtime enables enforcement before initialization. Offline consumers
		// may exercise the playback core without a game or native hook service.
		bool enforceInjectionPolicy{false};
		bool customWasActivated{false};
		bool stageStoppedByTransport{false};
		std::string injectionStatus;
		live_takeover::Observation liveObservation;
		bool liveViewingConfirmed{false};
		bool liveTakeoverActive{false}, liveTakeoverAvailable{false};
		bool liveAspectPreviewRequested{true};
		bool liveParaffinEnabled{true}, liveParaffinAvailable{false};
		int liveDepthOfFieldOverride{-1};
		bool liveDepthOfFieldUnavailable{false};
		PhysicsMonitor physicsMonitor;
		std::chrono::steady_clock::time_point physicsMonitorAt{};
		struct ActorLightingStrengths
		{
			float key{0.40f}, fill{0.035f}, rim{0.25f};
			bool operator==(const ActorLightingStrengths&) const = default;
		};
		struct ActorLightingAngles { float x, y; };
		struct ActorLightingStyle {
			ActorLightingAngles keyAngle{-15.f, 25.f}, rimAngle{35.f, 15.f};
			Vector3 colors[3]{{1,1,1},{1,1,1},{1,1,1}};
			float weight{1.f};
		};
		ActorLightingStyle actorLightingStyle;
		uint64_t actorLightingStyleRevision{};
		ActorLightingStrengths actorLightingStrengths;
		static constexpr float actorLightingMax = 10.f;
		uint64_t actorLightingSampleActor{};
		uintptr_t actorLightingSampleOwner{};
		bool actorLightingSampled{};
		bool fixedActorLighting{false};
        bool photographyFixedActorLighting{};
        int photographyLightingScene{};

        bool PhotographyLightingFollowsStage(bool builtin) const
        {
            return externalStageEnabled.load() && builtin && externalStageActorAmbient.load();
        }
		std::string fixedActorLightingNotice;
		bool liveTakeoverFault{false};
		uint64_t liveAlignmentLoggedSession{~uint64_t{0}}, liveAlignmentLoggedMotion{~uint64_t{0}};
		void* liveAlignmentLoggedActor{nullptr}; // identity only
		uintptr_t liveOwnerToken{0}, livePauseRequestOwner{0}, liveFaultOwner{0};
		int liveOwnerScene{0}, livePauseRequestScene{0}, liveTakeoverRequestScene{0};
		int livePauseRequest{0}; // 0 none, 1 pause, 2 resume; stateMutex guarded.
		bool liveSeekPending{false};
		float liveSeekTime{0};
		uintptr_t liveSeekOwner{0};
		int liveSeekScene{0};
		bool liveAudioAvailable{false}, liveAudioSeekPending{false};
		float liveAudioTime{0},liveAudioDuration{0},liveAudioSeekTime{0};
		unsigned liveAudioSources{0};
		uintptr_t liveAudioSeekOwner{0};int liveAudioSeekScene{0};
		std::string liveAudioNotice;
		bool liveLoopEnabled{false}, liveLoopWaiting{false};
		float liveLoopLead{1.0f};
		uint64_t liveLoopCycles{};
		bool liveActorClockAvailable{},liveActorClockActive{},liveActorClockFault{};
		int liveActorClockRequest{};
		uintptr_t liveActorClockRequestOwner{};
		int liveActorClockRequestScene{};
		float liveActorClockOrigin{};
		std::string liveActorClockNotice;
		uintptr_t liveLoopOwner{0};
		int liveLoopScene{0};
		bool liveRecordPending{false};
		bool liveContinuousArmDiagnostics{false};
		bool swingReportLoadPending{false};
		uintptr_t liveRecordOwner{0};
		int liveRecordScene{0};
		uint64_t liveRecordSequence{0};
		int liveTakeoverRequest{0};
		uintptr_t liveTakeoverRequestOwner{0};
		std::string liveControlNotice;
		bool (*fnBeforeInjection)(){nullptr};
		bool ShouldDisableLiveDof() const
		{
			if (!liveTakeoverActive) return false;
			return liveDepthOfFieldOverride < 0
				? camera.settings.enabled && camera.settings.mode == CameraMode::Track
				: liveDepthOfFieldOverride != 0;
		}

		bool InjectionAllowed() const { return !enforceInjectionPolicy || injectionPolicy.CanInject(); }
		Vector3 LiveCameraTrackAnchor(void* actor) const
		{
			const auto& binding = player.controller.currentBinding;
			if (!liveTakeoverActive || !actor || binding.actor != actor || !binding.bindPoseCaptured) return {};
			const auto first = player.clip.root_positions.empty() ? Vector3{} : player.clip.root_positions.front();
			return {binding.restRootPos.x - first.x, 0.0f, binding.restRootPos.z - first.z};
		}
		bool PrepareInjection()
		{
			return InjectionAllowed() && !ensembleRestoreUnconfirmed && (!fnBeforeInjection || fnBeforeInjection());
		}

		bool captureSuspended{false};
		PlaybackState capturePlaybackState{PlaybackState::Stopped};
		float capturePlaybackTime{0.0f};
		std::string captureMotionFile;
		uint64_t injectionSession{0}, captureSession{0};
		capture::RestoreReport captureRestoreReport;
		const char* captureResumeReason{"no_capture_session"};
		bool capturePerformanceWasActive{false};
		// Physics and native audio are released by the runtime before this method.
		bool SuspendForCapture()
		{
			if (captureSuspended) return captureRestoreReport.AllConfirmed();
			if (ensembleRestoreUnconfirmed)
			{
				captureSuspended = true;
				captureRestoreReport = {};
				captureRestoreReport.body = capture::RestoreState::Unconfirmed;
				captureSession = injectionSession;
				return false;
			}
			captureSuspended = true;
			captureRestoreReport = {};
			capturePlaybackState = player.state;
			capturePlaybackTime = player.currentTime;
			captureMotionFile = player.loadedMotionFile;
			captureSession = injectionSession;
			capturePerformanceWasActive = player.state != PlaybackState::Stopped ||
				(!stageStoppedByTransport && stageManager.HasCustomizations());
			const bool customAudioOwned = player.audioStarted;
			if (customAudioOwned && player.fnPauseAudio) player.fnPauseAudio();
			if (customAudioOwned)
			{
				const auto audioState = player.ObserveAudio();
				captureRestoreReport.nativeAudio = player.fnObserveAudio && audioState.confirmed && audioState.errorCode == 0 &&
					(audioState.state == audio::PlaybackState::Paused || audioState.state == audio::PlaybackState::Stopped)
					? capture::RestoreState::Confirmed : capture::RestoreState::Unconfirmed;
			}
			// Disabled GUI cancels its drag; retain the sampled time, not a scrub
			// ownership flag whose release event can no longer arrive.
			player.scrubbing = false;
			player.audioStarted = false;
			player.state = PlaybackState::Stopped;
			const bool ensembleWasActive = ensemble.HasActiveFollowers();
			const auto actorRestore = player.controller.RestoreForCapture();
			const bool ensembleRestored = RestoreEnsemble();
			auto status = [](bool modified, bool confirmed) {
				return !confirmed ? capture::RestoreState::Unconfirmed :
					modified ? capture::RestoreState::Confirmed : capture::RestoreState::NotModified;
			};
			captureRestoreReport.body = status(actorRestore.bodyModified || ensembleWasActive,
			                                   actorRestore.bodyConfirmed && ensembleRestored);
			captureRestoreReport.face = status(actorRestore.faceModified, actorRestore.faceConfirmed);
			captureRestoreReport.gaze = status(actorRestore.gazeModified, actorRestore.gazeConfirmed);
			const auto cameraRestore = camera.ReleaseForCapture();
			captureRestoreReport.camera = status(cameraRestore.modified, cameraRestore.confirmed);
			const bool stageModified = stageManager.HasCustomizations();
			captureRestoreReport.stage = status(stageModified, stageManager.SetInjectionEnabled(false));
			NotifyMotionPlaying(false);
			return captureRestoreReport.AllConfirmed();
		}

		// A restored Live session must sample a fresh actor pose on the next takeover.
		// Retain snapshots whenever restoration or session ownership is uncertain.
		bool ReleaseRestoredLiveBinding()
		{
			if (!captureSuspended || captureSession != injectionSession || ensembleRestoreUnconfirmed ||
				!captureRestoreReport.AllConfirmed()) return false;
			player.controller.DiscardBindings();
			return true;
		}

		bool ResumeAfterCapture()
		{
			if (!captureSuspended) return false;
			captureSuspended = false;
			if (!captureRestoreReport.AllConfirmed()) { captureResumeReason = "restore_unconfirmed"; return false; }
			if (!InjectionAllowed()) { captureResumeReason = "injection_not_allowed"; return false; }
			if (captureSession != injectionSession) { captureResumeReason = "stale_session"; return false; }
			if (captureMotionFile != player.loadedMotionFile) { captureResumeReason = "clip_changed"; return false; }
			player.currentTime = capturePlaybackTime;
			player.state = capturePlaybackState;
			if (capturePlaybackState == PlaybackState::Playing)
			{
				player.state = PlaybackState::Paused;
				player.Resume();
			}
			// Preview and paused states retain their exact time and do not start audio.
			NotifyMotionPlaying(player.state == PlaybackState::Playing);
			const bool resumeStage = !visual_handoff::Requested() && capturePerformanceWasActive && !stageStoppedByTransport &&
				stageManager.HasCustomizations();
			const bool stageEnabled = resumeStage && stageManager.SetInjectionEnabled(true);
			captureResumeReason = player.state != PlaybackState::Stopped ? "same_session_restored" :
				stageEnabled ? "same_session_stage_reenabled" : resumeStage ? "stage_reenable_unconfirmed" : "gm_was_off";
			// This restores runtime ownership; pose/stage pixels update on the next tick.
			return player.state != PlaybackState::Stopped || stageEnabled;
		}

		void RevokeInjection()
		{
			captureResumeReason = "gm_revoked";
			++injectionSession;
			captureSuspended = false;
			if (ensembleRestoreUnconfirmed)
			{
				if (player.fnStopAudio) player.fnStopAudio();
				player.audioStarted = false; player.state = PlaybackState::Stopped;
				camera.Release(false); NotifyMotionPlaying(false); return;
			}
			RestoreEnsemble();
			if (player.state != PlaybackState::Stopped) player.Stop();
			camera.Release();
			stageManager.SetInjectionEnabled(false);
			NotifyMotionPlaying(false);
		}
		void StopPerformance()
		{
			++injectionSession;
			captureSuspended = false;
			captureResumeReason = "gm_stopped";
			stageStoppedByTransport = true;
			if (ensembleRestoreUnconfirmed)
			{
				if (player.fnStopAudio) player.fnStopAudio();
				player.audioStarted = false; player.state = PlaybackState::Stopped;
				camera.Release(false); NotifyMotionPlaying(false); return;
			}
			RestoreEnsemble();
			player.Stop();
			camera.Release();
			stageManager.SetInjectionEnabled(false);
			NotifyMotionPlaying(false);
		}

		RuntimeConfig config;
		std::vector<MotionEntry> motions;
		PlaylistSettings playlist;
		std::string playlistNotice;
		std::string libraryNotice;
		uint64_t libraryRevision{0}, loadedMotionGeneration{0}, libraryMutationGeneration{0};
		std::string loadedMotionKey;
		MotionEntry loadedMotionEntry;
		MotionFileVersion loadedMotionVersion;
		std::map<std::string, MotionFileVersion> libraryVersions;
		bool loadedSourceMissing{false}, loadedSourceChanged{false};
		std::future<LibraryScanSnapshot> libraryScan;
		uint64_t libraryScanGeneration{0};
        std::vector<std::string> folderLibraryRoots;
        std::vector<MotionEntry> folderCompiledMotions;
        std::string folderLibraryPath, folderLibraryNotice, folderActiveSource;
        bool folderLibraryConfigValid{true}, folderScanAgain{false}, folderImportActive{false};
        size_t folderImported{0}, folderFailed{0};
        uint64_t folderRootsRevision{0}, folderScanRevision{0};
        std::future<FolderScanResult> folderScan;
        std::deque<FolderMotionCandidate> folderQueue;
		std::string playlistPath;
		std::string initialPositionPath;
		std::string initialPositionNotice;
		std::string facialWeightsNotice;
		bool forearmAxisLocked{false};
		std::string forearmAxisNotice;
		std::string musicVolumeNotice;
		foot_grounding::Settings footGroundingSettings;
		std::string footGroundingNotice;
		std::string ReadFootGroundingStatusJson();
		void LoadFootGroundingSettings();
		bool SetFootGroundingSettings(const foot_grounding::Settings& settings);
		SoleMeasurementSettings soleSettings;
		SoleMeasurementSnapshot soleSnapshot;
		sole_pitch::Settings experimentalSolePitchSettings;
		sole_pitch::Snapshot experimentalSolePitchSnapshot;
		uint64_t experimentalSolePitchConsumedSerial{0};
		void* experimentalSolePitchConsumedActor{nullptr}; // identity only, never dereferenced
		bool solePitchSnapshotPending{false};
		long long solePitchSnapshotCommandSeq{0};
		long long burstTraceRequestedSeq{0}; // Consumed by the Unity main-thread plugin after physics dispatch.
		std::string soleNotice;
		void* soleObservedActor{nullptr};
		uint64_t soleCalibrationGeneration{0};
		bool importBusy{false};
		ImportProgressState importProgress;
		ImportProgressState guiImportProgressSnapshot;
		bool pendingImportCoverClear{false};
		std::string pendingImportCoverDataUri;
		bool (*fnSaveTrackCoverPng)(const std::vector<uint8_t>&, std::string_view,
			const std::filesystem::path&, std::string&, std::string&){};
		std::string (*fnLoadTrackCoverDataUri)(const std::filesystem::path&){};

		std::string activeImportEditDir;
		bool (*fnStartImport)(const MotionImportRequest&, std::string&){nullptr};
		int (*fnPollImport)(std::string&){nullptr};
		int (*fnPollImportProgress)(std::string&, ImportProgressState*){nullptr};
		bool (*fnPickFile)(int, std::string&){nullptr};
		bool (*fnBeginPickFile)(int, std::string&){nullptr};
		int (*fnPollPickFile)(std::string&, std::string&){nullptr};
		bool cameraImportBusy{false};
		std::string cameraNotice, cameraImportDirectory;
		bool (*fnStartCameraImport)(const CameraImportRequest&, std::string&){nullptr};
		int (*fnPollCameraImport)(std::string&){nullptr};
		// Fresh active actors in the admitted owner scene; managed reads stay on Unity thread.
		std::vector<void*> sceneActors;
		bool traceExternalStageCamera{false};
		uint64_t cameraTraceMotion{0};
		int cameraTraceSeek{-1};
		bool cameraTracePaused{};
		SceneActorRegistry sceneActorRegistry;
		std::unordered_set<std::string> actorPropHidden;
		bool CanControlActorProps() const
		{
			return InjectionAllowed() && injectionPolicy.Read().captureDepth == 0 &&
				!visual_handoff::Requested() && !captureSuspended && !ensembleRestoreUnconfirmed;
		}
		std::unordered_map<uint64_t, bool> actorModelHidden;
		std::unordered_set<uint64_t> stageHiddenActorModels;

		bool IsActorModelHidden(uint64_t token) const
		{
			return actorModelHidden.contains(token) || stageHiddenActorModels.contains(token);
		}
		bool (*fnApplyActorModelHidden)(uint64_t, uint64_t, bool){nullptr};
		std::vector<GuiActorProp> actorProps;
		static bool IsMovingStageProp(const GuiActorProp& prop)
		{
			if (!prop.timeline || prop.timelineLight) return true;
			auto name = prop.actorLabel + " " + prop.modelName + " " + prop.propName;
			std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			for (const auto* marker : {"手持", "移动", "轨道", "摇臂", "角色位", "灯柱", "penlight", "trolley",
				"dolly", "crane", "constraint", "baton", "movable", "suitcase", "microphone"})
				if (name.find(marker) != std::string::npos) return true;
			return false;
		}
		// The caller holds the stage mutex. 1 = moving subtree, 2 = shared ancestor.
		std::vector<unsigned char> StagePropOwnership(const std::vector<StageCandidate>& nodes) const
		{
			std::unordered_set<int> ids;
			for (const auto& prop : actorProps) {
				if (!IsMovingStageProp(prop)) continue;
				if (prop.instanceId) ids.insert(prop.instanceId);
				if (prop.modelId) ids.insert(prop.modelId);
			}
			std::vector<unsigned char> ownership(nodes.size());
			for (size_t i = 0; i < nodes.size(); ++i) {
				if (!ids.contains(nodes[i].instanceId)) continue;
				ownership[i] = 1;
				int parent = nodes[i].parentIndex;
				for (size_t depth = 0; parent >= 0 && static_cast<size_t>(parent) < nodes.size() && depth < nodes.size(); ++depth) {
					if (!ownership[parent]) ownership[parent] = 2;
					parent = nodes[parent].parentIndex;
				}
			}
			for (size_t i = 0; i < nodes.size(); ++i) {
				int parent = nodes[i].parentIndex;
				for (size_t depth = 0; parent >= 0 && static_cast<size_t>(parent) < nodes.size() && depth < nodes.size(); ++depth) {
					if (ownership[parent] == 1) { ownership[i] = 1; break; }
					parent = nodes[parent].parentIndex;
				}
			}
			return ownership;
		}
		bool actorPropScanRequested{};
		bool timelinePropDiscoveryRequested{};
		bool (*fnBeforeTargetChange)(){nullptr};

		BoneOverrideSet globalOverrides; // <localRoot>/GakuMotion/bone_overrides.json
		BoneOverrideSet motionOverrides; // <曲目目录>/bone_overrides.json
		BoneOverrideSet effectiveOverrides; // 合成结果（交给 IdolController 只读引用）

		// 日志回调（由插件在 Init 阶段注入宿主 logger）
		using LogFn = void (*)(const char* fmt, ...);
		LogFn fnLogInfo{nullptr};
		LogFn fnLogWarn{nullptr};
		// 播放状态上报（对应宿主 context 的 setMotionPlaying）
		using NotifyMotionPlayingFn = void (*)(bool playing);
		NotifyMotionPlayingFn fnNotifyMotionPlaying{nullptr};

		// ---- 路径 ----
		std::string localRoot;
		std::string motionsRoot;
		std::string configRoot;
		struct StagePropSample { int frame{}; Vector3 position{}, rotation{}; };
		std::array<std::optional<StagePropSample>, 11> stagePropSamples{};
		std::chrono::steady_clock::time_point localMeniPollAt{};
		std::string localMeniLastRequest;
		std::vector<stage_prop_timeline::Cue> stagePropCues = stage_prop_timeline::meniDefaults;
		std::optional<std::vector<stage_prop_timeline::Cue>> stagePropPreview;
		std::optional<uint64_t> sourcePropTrialGeneration;
		bool SourcePropTrialActive() const noexcept
		{
			return sourcePropTrialGeneration == loadedMotionGeneration && !player.sourcePropTrialCues.empty() &&
				player.state != PlaybackState::Stopped && externalStageFollow.load();
		}
		std::string logsRoot, diagnosticsRoot, transactionRoot;
		DataLayout dataLayout;
		std::string globalOverridePath;

		// ---- 运行时状态 ----
		int currentMotionIndex{-1};
		bool masterOverridesEnabled{true};
		bool initialized{false};

		// 「当前激活角色」状态快照（阶段一仅跟踪宿主传入的摄影角色）
		void* currentActor{nullptr};
		size_t currentActorBoundBones{0};
		size_t currentActorTotalBones{0};

		// 上一次「因声明而应用」的配置快照：
		// 用于区分「用户在文件里改了字段」与「运行时被快捷键改过」，
		// 避免用户按快捷键切歌/切视线后，仅因为文件里旧的声明值又被拉回去。
		struct AppliedDeclaration
		{
			std::string selectedMotion;
			int gazeMode{-1};
			int desktopLookAt{-1};
			float eyeWeight{-1.0f};
			float headWeight{-1.0f};
			float bodyWeight{-1.0f};
			int useRestRotations{-1};
			int legRestBasis{-1};
			int eyePoseRelativeGain{-1};
			int preserveAnimatorForSecondaryPhysics{-1};
			int overridesEnabled{-1};
			int auxMode{-1};
			int experimentalWaistSupport{-1};
			int muteNativeSoundEffects{-2};
			std::string globalFile;
			std::string motionFile;
			float playbackSpeed{-1.0f};
			int facialEnableBaseline{-1};
			int facialMikuMouthFit{-1};
			int facialMikuEyeFit{-1};
			int facialMikuFitAllowUnverified{-1};
			float facialBaselineMultiplier{-1.0f};
			std::string facialCharacterOverride;
		} applied;

		CameraSettings appliedCamera;
		bool cameraConfigApplied{false};

		// -------------------------------------------------------------------------
		// GUI 线程与 Unity 主线程安全通信队列（杜绝在 GUI 线程调用 Unity API 导致闪退）
		// -------------------------------------------------------------------------
		enum class GuiAction
		{
			Select, Cycle, Play, Pause, Resume, Stop, Seek,
			ScrubBegin, ScrubUpdate, ScrubEnd, Refresh, Move,
			SaveList, LoadList, Mode, Mute, Speed, Import, ClearTarget, NextTarget, PickTarget,
			InitialPosition, InitialYaw, SaveInitialPosition, SaveFacialWeights, MusicVolume, SaveMusicVolume, PhysicsBackend,
			CameraSettings, SaveCameraSettings, CameraImport, ReloadCamera,
			FootGroundingSettings, SoleSettings, SaveSoleSettings, LoadSoleSettings, ExperimentalSolePitch, ExperimentalWaistSupport,
			BeforeQuartzExperiment, CostumePhysicsCapture, AuxDriveMode, WristDiagnostic, WristTwistShare, ForearmAxisAdjustment, ForearmAxisLock,
			StageSettings, StagePreset, ToggleStageCandidate, ScanStageCandidates,
			MountCustomStage, UnloadCustomStage, RestoreCameraSkybox,
			SeekFrame, StepFrame, ReloadMotion, DeleteFiles, StageLoadReplacement, SelectTarget, SetActorPropHidden, SetActorModelHidden, InitializeBeforeMotion,
			AddLibraryFolder, RemoveLibraryFolder, SetEnsembleFollower, ReorderEnsembleFollowers, ClearEnsembleFollower, EnsemblePosition, EnsembleYaw, FollowerArm, SceneArm, AlignEnsemble, AutoAssignEnsemble, SaveEnsemblePreset, ApplyEnsemblePreset,
			LiveLightingPreference, StudioSettings, FaceCamera, Control, ControlV1
		};

		std::atomic<int> guiPhysicsBackend{2};
		CostumeCaptureStatus costumeCaptureStatus{};
		std::atomic_bool guiTextInputActive{false};
		std::atomic<bool> placementResetExperiment{true};
		std::atomic<bool> guiBeforeQuartzExperiment{false};
		std::atomic<bool> guiExperimentalWaistSupport{true};

		struct GuiCommand
		{
			GuiAction action;
			float value{0};
			bool flag{false};
			std::string key;
			MotionImportRequest import;
			bool importCoverClear{false};
			std::string importCoverDataUri;
			Vector3 position;
			GakuMotion::CameraSettings cameraSettings;
			CameraImportRequest cameraImport;
			foot_grounding::Settings footGroundingSettings;
			SoleMeasurementSettings soleSettings;
			sole_pitch::Settings experimentalSolePitchSettings;
			GakuMotion::StageSettings stageSettings;
			studio::Settings studioSettings;
			int stagePresetIndex{0};
			int candidateIndex{-1};
			int64_t frame{0};
			uint64_t loadedGeneration{0}, sceneSession{0}, libraryRevision{0};
			uint64_t actorToken{0}, actorEpoch{0};
			control_v0::Command controlCommand{};
			uint64_t controlTicket{0};
			control_v1::Command controlV1Command{};
			uint64_t controlV1Ticket{0};
			std::vector<uint64_t> formationTokens, formationGenerations;
		};

		std::mutex guiCommandMutex;
		std::recursive_mutex stateMutex; // Host LateUpdate and render share this guard.
		std::deque<GuiCommand> guiCommands;
		control_v0::Requests controlRequests;
		control_v1::Requests controlV1Requests;
		bool controlActive{false};
		uint64_t controlSession{1}, controlObservedInjectionSession{0};
#include "core/GkCoreFormationView.inl"
#include "core/GkUnifiedClock.inl"
#include "GkControlCore.inl"
#include "GkControlV1Core.inl"

		GakuStatus ReadSelectedActor(uint32_t size, GakuMotionActorSnapshot* output)
		{
			if (!output) return GAKU_E_INVALID_ARGUMENT;
			if (size != sizeof(*output)) return GAKU_E_SIZE;
			std::lock_guard lock(stateMutex);
			if (!controlActive) return GAKU_E_UNAVAILABLE;
			GakuMotionActorSnapshot snapshot{};
			snapshot.abiVersion = GAKU_MOTION_ACTOR_VERSION;
			snapshot.structSize = sizeof(snapshot);
			snapshot.rosterEpoch = sceneActorRegistry.Epoch();
			if (const auto* actor = sceneActorRegistry.Find(player.controller.targetActor))
			{
				if (actor->character.size() >= sizeof(snapshot.character) ||
					actor->displayName.size() >= sizeof(snapshot.displayName) ||
					actor->faceName.size() >= sizeof(snapshot.faceName)) return GAKU_E_SIZE;
				snapshot.actorToken = actor->token;
				std::snprintf(snapshot.character, sizeof(snapshot.character), "%s", actor->character.c_str());
				const char* displayName = actor->displayName.empty() ? LookupIdolChineseName(actor->character.c_str()) :
					actor->displayName.c_str();
				if (displayName) std::snprintf(snapshot.displayName, sizeof(snapshot.displayName), "%s", displayName);
				std::snprintf(snapshot.faceName, sizeof(snapshot.faceName), "%s", actor->faceName.c_str());
			}
			*output = snapshot;
			return GAKU_OK;
		}

		bool SceneNodesAllowed() const
		{
			return controlActive && initialized && currentActor && !captureSuspended &&
				InjectionAllowed() && !stageStoppedByTransport && player.state != PlaybackState::Stopped;
		}

		void RefreshSceneNodes()
		{
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			stageManager.RefreshSceneNodes(SceneNodesAllowed());
		}

		scene_nodes::v1::Status AcquireSceneNodes(uint64_t revision, uint64_t* lease)
		{
			if (lease) *lease = 0;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			if (!controlActive) return scene_nodes::v1::Status::Unavailable;
			if (captureSuspended || !InjectionAllowed()) return scene_nodes::v1::Status::Protected;
			if (!SceneNodesAllowed()) return scene_nodes::v1::Status::NotReady;
			if (!PrepareInjection()) return scene_nodes::v1::Status::Protected;
			return stageManager.AcquireSceneNodes(revision, lease);
		}

		scene_nodes::v1::Status ApplySceneNodes(uint64_t lease, uint64_t revision, uint32_t count, const scene_nodes::v1::Visibility* values)
		{
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			if (!controlActive) return scene_nodes::v1::Status::Unavailable;
			if (captureSuspended || !InjectionAllowed()) return scene_nodes::v1::Status::Protected;
			if (!SceneNodesAllowed()) return scene_nodes::v1::Status::NotReady;
			return stageManager.ApplySceneNodes(lease, revision, count, values);
		}

		void QueueGui(GuiCommand cmd)
		{
			std::lock_guard<std::mutex> lock(guiCommandMutex);
			// Only adjacent scrub/placement updates may coalesce. Begin/end/save/
			// transport events retain their order across physical frames.
			const bool sameFollowerPosition = (cmd.action == GuiAction::EnsemblePosition || cmd.action == GuiAction::EnsembleYaw) && !guiCommands.empty() &&
				guiCommands.back().action == cmd.action && guiCommands.back().candidateIndex == cmd.candidateIndex &&
				guiCommands.back().actorToken == cmd.actorToken && guiCommands.back().actorEpoch == cmd.actorEpoch &&
				guiCommands.back().loadedGeneration == cmd.loadedGeneration;
			const bool sameMainPlacement = (cmd.action == GuiAction::InitialPosition || cmd.action == GuiAction::InitialYaw) &&
				!guiCommands.empty() && guiCommands.back().action == cmd.action &&
				guiCommands.back().actorToken == cmd.actorToken && guiCommands.back().actorEpoch == cmd.actorEpoch;
			const bool sameScrub = cmd.action == GuiAction::ScrubUpdate && !guiCommands.empty() && guiCommands.back().action == cmd.action;
			if (sameFollowerPosition || sameMainPlacement || sameScrub)
				guiCommands.back() = std::move(cmd);
			else guiCommands.push_back(std::move(cmd));
		}

		studio::Settings PendingStudioSettings()
		{
			std::lock_guard<std::mutex> lock(guiCommandMutex);
			for (auto it = guiCommands.rbegin(); it != guiCommands.rend(); ++it)
				if (it->action == GuiAction::StudioSettings) return it->studioSettings;
			return studioSettings;
		}

		void QueueEnsemblePresetCommand(GuiAction action, const char* name = nullptr)
		{
			GuiCommand cmd{action};
			cmd.key = name ? name : "";
			cmd.actorEpoch = sceneActorRegistry.Epoch();
			if (const auto* actor = sceneActorRegistry.Find(player.controller.targetActor)) cmd.actorToken = actor->token;
			cmd.sceneSession = injectionSession;
			for (size_t i = 0; i < ensemble.Followers().size(); ++i)
			{
				cmd.formationTokens.push_back(ensemble.Followers()[i].actorToken);
				cmd.formationGenerations.push_back(ensemble.Followers()[i].bindingGeneration);
			}
			QueueGui(std::move(cmd));
		}

		void QueueAlignEnsemble() { QueueEnsemblePresetCommand(GuiAction::AlignEnsemble); }
        void QueueAutoAssignEnsemble() {
            GuiCommand cmd{GuiAction::AutoAssignEnsemble};
            cmd.actorEpoch=sceneActorRegistry.Epoch(); cmd.loadedGeneration=loadedMotionGeneration;
            cmd.sceneSession=injectionSession; cmd.libraryRevision=libraryRevision;
            if(const auto* actor=sceneActorRegistry.Find(player.controller.targetActor)) cmd.actorToken=actor->token;
            QueueGui(std::move(cmd));
        }

		void QueueSelectMotion(int index, bool autoplay)
		{
			if (index >= 0 && index < static_cast<int>(motions.size()))
				QueueGui({GuiAction::Select, 0, autoplay, motions[index].name});
		}

		void QueueCycleMotion(int delta) { QueueGui({GuiAction::Cycle, static_cast<float>(delta)}); }
		void QueuePlay() { QueueGui({GuiAction::Play}); }
		void QueuePause() { QueueGui({GuiAction::Pause}); }
		void QueueResume() { QueueGui({GuiAction::Resume}); }
		void QueueStop() { QueueGui({GuiAction::Stop}); }
		GuiCommand PositionCommand(GuiAction action, float value = 0)
		{
			GuiCommand command{action, value, false, player.loadedMotionFile};
			command.loadedGeneration = loadedMotionGeneration;
			command.sceneSession = injectionSession;
			return command;
		}
		void QueueSeek(float seconds) { QueueGui(PositionCommand(GuiAction::Seek, seconds)); }
		void QueueSeekFrame(int64_t frame)
		{
			auto command = PositionCommand(GuiAction::SeekFrame);
			command.frame = frame;
			QueueGui(std::move(command));
		}
		void QueueStepFrame(int delta) { QueueGui(PositionCommand(GuiAction::StepFrame, static_cast<float>(delta))); }
		void QueueReloadMotion() { QueueGui(PositionCommand(GuiAction::ReloadMotion)); }

		void QueueScrubBegin(float seconds)
		{
			QueueGui(PositionCommand(GuiAction::ScrubBegin, seconds));
		}

		void QueueScrubUpdate(float seconds)
		{
			QueueGui(PositionCommand(GuiAction::ScrubUpdate, seconds));
		}

		void QueueScrubEnd(float seconds) { QueueGui(PositionCommand(GuiAction::ScrubEnd, seconds)); }

		void QueueInitialPosition(const Vector3& offset)
		{
			GuiCommand cmd{GuiAction::InitialPosition};
			cmd.position = offset;
			cmd.actorEpoch = sceneActorRegistry.Epoch();
			if (const auto* actor = sceneActorRegistry.Find(player.controller.targetActor)) cmd.actorToken = actor->token;
			QueueGui(std::move(cmd));
		}
		void QueueInitialYaw(float yaw)
		{
			GuiCommand cmd{GuiAction::InitialYaw, yaw};
			cmd.actorEpoch = sceneActorRegistry.Epoch();
			if (const auto* actor = sceneActorRegistry.Find(player.controller.targetActor)) cmd.actorToken = actor->token;
			QueueGui(std::move(cmd));
		}
		bool IsCurrentPlacementTarget(const GuiCommand& cmd) const
		{
			if (cmd.actorEpoch != sceneActorRegistry.Epoch()) return false;
			if (!cmd.actorToken) return player.controller.targetActor == nullptr;
			return sceneActorRegistry.Resolve(cmd.actorToken, cmd.actorEpoch) == player.controller.targetActor;
		}

		void QueueFaceCamera()
		{
			GuiCommand cmd{GuiAction::FaceCamera};
			cmd.actorEpoch = sceneActorRegistry.Epoch();
			if (const auto* actor = sceneActorRegistry.Find(player.controller.targetActor)) cmd.actorToken = actor->token;
			QueueGui(std::move(cmd));
		}

		// A changed facing invalidates the plugin camera's captured actor frame;
		// releasing it makes the next tick re-anchor to the turned dancer.
		bool SetInitialYaw(float degrees)
		{
			const float before = player.controller.initialYawDegrees;
			if (!player.controller.SetInitialYawDegrees(degrees)) return false;
			if (player.controller.initialYawDegrees != before) camera.Release();
			ensembleAutoAlignPending = false;
			RememberCurrentPlacement();
			return true;
		}

		// Turn the dancer to face the game's current camera, horizontally.
		// Uses only the actor pivot, the camera position and the native facing,
		// so the result does not depend on the current animated pose.
		std::string facingNotice;
		bool FaceCamera()
		{
			void* actor = player.controller.targetActor;
			Vector3 origin, hips, cameraPosition;
			Quaternion actorRotation;
			if (!actor || !camera.fnActorPose || !camera.fnCameraPosition ||
				!camera.fnActorPose(actor, origin, actorRotation, hips) || !camera.fnCameraPosition(cameraPosition))
			{
				facingNotice = "无法读取角色或游戏镜头位置；请在偶像摄影中选中角色后重试";
				return false;
			}
			const auto yaw = FacingYawToward(actorRotation, origin, cameraPosition);
			if (!yaw)
			{
				facingNotice = "镜头与角色水平位置重合，无法判断方向";
				return false;
			}
			if (!SetInitialYaw(*yaw)) return false;
			facingNotice = "已让角色正面朝向当前镜头（朝向修正 " + jsonlite::FormatNumber(player.controller.initialYawDegrees, 1) + "°）";
			return true;
		}

		bool ApplyCameraSettings(const GakuMotion::CameraSettings& settings, bool persistMode)
		{
			if (!settings.IsValid()) return false;
			const auto prevMode = camera.settings.mode;
			const auto prevBehavior = camera.settings.followBehavior;
			const bool prevEnabled = camera.settings.enabled;
			if (camera.settings.followGroupCenter != settings.followGroupCenter ||
				camera.settings.followSlotIndex != settings.followSlotIndex) camera.Release();
			camera.settings = settings;
			if (!camera.settings.enabled) camera.Release();
			camera.Publish();
			if (persistMode && (prevEnabled != settings.enabled || prevMode != settings.mode || prevBehavior != settings.followBehavior) &&
				!configRoot.empty() && std::filesystem::exists(MotionPathFromUtf8(configRoot + "/camera.json")))
				SaveCameraSettings();
			return true;
		}

		void QueueCameraSettings(const GakuMotion::CameraSettings& settings)
		{
			GuiCommand cmd{GuiAction::CameraSettings};
			cmd.cameraSettings = settings;
			QueueGui(std::move(cmd));
		}

		void QueueSoleSettings(const SoleMeasurementSettings& settings)
		{
			GuiCommand cmd{GuiAction::SoleSettings};
			cmd.soleSettings = settings;
			QueueGui(std::move(cmd));
		}

		void QueueExperimentalSolePitch(const sole_pitch::Settings& settings)
		{
			GuiCommand cmd{GuiAction::ExperimentalSolePitch};
			cmd.experimentalSolePitchSettings = settings;
			QueueGui(std::move(cmd));
		}

		bool SetSoleSettings(const SoleMeasurementSettings& settings)
		{
			if (!settings.IsValid())
			{
				soleNotice = "鞋底测量设置无效，保留已应用设置";
				return false;
			}
			soleSettings = settings;
			soleSnapshot = {};
			soleNotice = "已应用测量设置（姿态不变，尚未保存）";
			return true;
		}

		void QueuePhysicsBackend(int backend)
		{
			if (backend >= 0 && backend <= 2) QueueGui({GuiAction::PhysicsBackend, static_cast<float>(backend)});
		}

		void QueueAuxDriveMode(int mode)
		{
			if (mode >= 0 && mode < kAuxModeCount) QueueGui({GuiAction::AuxDriveMode, static_cast<float>(mode)});
		}

		void QueueExperimentalWaistSupport(bool enabled)
		{
			QueueGui({GuiAction::ExperimentalWaistSupport, 0, enabled});
		}

		void QueueBeforeQuartzExperiment(bool enabled)
		{
			QueueGui({GuiAction::BeforeQuartzExperiment, 0, enabled});
		}

		void ApplyStageSettingsWithSideEffects(StageSettings parsed, bool queueMode)
		{
			bool lightingChanged = false;
			bool restoreSkybox = false;
			{
				std::lock_guard<std::mutex> stageLock(stageManager.stageMutex);
				lightingChanged = parsed.lightingEffectsEnabled != stageManager.settings.lightingEffectsEnabled;
				restoreSkybox = stageManager.settings.hideBackground && !parsed.hideBackground;
			}
			// Preserve the separately saved load-time replacement key.
			parsed.loadReplacementKey = stageManager.GetLoadReplacementKey();
			parsed.greenScreenActive = parsed.hideBackground;
			parsed.overrideCameraClear = parsed.hideBackground;
			if (lightingChanged)
			{
				CameraSettings cameraSettings = camera.settings;
				cameraSettings.actorShadowExperimentMode = parsed.lightingEffectsEnabled ? 1 : 2;
				if (queueMode) QueueCameraSettings(cameraSettings);
				else ApplyCameraSettings(cameraSettings, true);
			}
			if (queueMode) QueueStageSettings(parsed);
			else stageManager.ApplySettings(parsed);
			if (restoreSkybox)
			{
				if (queueMode) QueueRestoreCameraSkybox();
				else stageManager.ForceRestoreCameraClear(nullptr);
			}
		}

		void ApplyNativeSoundEffectsPreference(bool muted)
		{
			config.muteNativeSoundEffects = muted ? 1 : 0;
			applied.muteNativeSoundEffects = config.muteNativeSoundEffects;
			std::lock_guard<std::mutex> lock(stageManager.stageMutex);
			stageManager.settings.muteNativeSoundEffects = muted;
		}

		void LoadNativeAudioSettings()
		{
			if (configRoot.empty() || config.muteNativeSoundEffects >= 0) return;
			jsonlite::Value root;
			std::string error;
			if (!jsonlite::ParseFile(configRoot + "/native_audio.json", root, error) || root.IntPath("version", 0) != 1) return;
			const auto* muted = root.Find("mute_sound_effects");
			if (muted && muted->IsBool()) ApplyNativeSoundEffectsPreference(muted->boolValue);
		}

		bool SetNativeSoundEffectsPreference(bool muted)
		{
			if (!configRoot.empty())
			{
				std::string error;
				const std::string json = std::string("{\"version\":1,\"mute_sound_effects\":") +
					(muted ? "true}\n" : "false}\n");
				if (!WriteTrackInfoJsonAtomically(MotionPathFromUtf8(configRoot + "/native_audio.json"), json, error))
					return false;
			}
			ApplyNativeSoundEffectsPreference(muted);
			return true;
		}

		struct LiveExperimentUpdate
		{
			bool hasSecondaryPhysicsBackend{false};
			int secondaryPhysicsBackend{2};
			bool hasBeforeQuartz{false};
			bool beforeQuartz{false};
			bool hasPreserveAnimator{false};
			bool preserveAnimator{false};
			bool hasMikuMouthFit{false};
			int mikuMouthFitTri{-1};
			bool hasMikuEyeFit{false};
			int mikuEyeFitTri{-1};
			bool hasMikuFitAllowUnverified{false};
			int mikuFitAllowUnverifiedTri{-1};
			bool hasWaistSupport{false};
			bool waistSupport{true};
			bool hasMuteNativeSoundEffects{false};
			bool muteNativeSoundEffects{false};
		};
		bool ApplyLiveExperiments(const LiveExperimentUpdate& update)
		{
			if (update.hasSecondaryPhysicsBackend &&
				(update.secondaryPhysicsBackend < 0 || update.secondaryPhysicsBackend > 2))
			{
				return false;
			}
			if ((update.hasMikuMouthFit && (update.mikuMouthFitTri < -1 || update.mikuMouthFitTri > 1)) ||
				(update.hasMikuEyeFit && (update.mikuEyeFitTri < -1 || update.mikuEyeFitTri > 1)) ||
				(update.hasMikuFitAllowUnverified &&
					(update.mikuFitAllowUnverifiedTri < -1 || update.mikuFitAllowUnverifiedTri > 1)))
			{
				return false;
			}

			auto syncPreserveAnimator = [&](bool enabled)
			{
				const int flag = enabled ? 1 : 0;
				config.preserveAnimatorForSecondaryPhysics = flag;
				applied.preserveAnimatorForSecondaryPhysics = flag;
				player.controller.preserveAnimatorForSecondaryPhysics = enabled;
				for (const auto& follower : ensemble.Followers())
				{
					if (follower.player) follower.player->controller.preserveAnimatorForSecondaryPhysics = enabled;
				}
			};

			auto applyFacialTri = [&](int tri, int& configField, int& appliedField,
				bool IdolController::* controllerMember, bool BlendshapeBinding::* faceMember)
			{
				configField = tri;
				appliedField = tri;
				if (tri < 0) return;
				const bool enabled = (tri != 0);
				auto applyToController = [&](IdolController& ctrl)
				{
					ctrl.*controllerMember = enabled;
					for (auto& pair : ctrl.bindings) pair.second.face.*faceMember = enabled;
					ctrl.currentBinding.face.*faceMember = enabled;
				};
				applyToController(player.controller);
				for (const auto& follower : ensemble.Followers())
				{
					if (follower.player) applyToController(follower.player->controller);
				}
			};

			if (update.hasSecondaryPhysicsBackend)
			{
				const int backend = update.secondaryPhysicsBackend;
				config.secondaryPhysicsBackend = backend;
				guiPhysicsBackend.store(backend, std::memory_order_release);
				if (!update.hasBeforeQuartz)
				{
					const bool bq = (backend == 2);
					config.beforeQuartzExperiment = bq;
					guiBeforeQuartzExperiment.store(bq, std::memory_order_release);
				}
				if (!update.hasPreserveAnimator)
				{
					syncPreserveAnimator(backend == 2);
				}
			}
			if (update.hasBeforeQuartz)
			{
				config.beforeQuartzExperiment = update.beforeQuartz;
				guiBeforeQuartzExperiment.store(update.beforeQuartz, std::memory_order_release);
			}
			if (update.hasPreserveAnimator)
			{
				syncPreserveAnimator(update.preserveAnimator);
			}
			if (update.hasMikuMouthFit)
			{
				applyFacialTri(update.mikuMouthFitTri, config.facialMikuMouthFit, applied.facialMikuMouthFit,
					&IdolController::facialMikuMouthFit, &BlendshapeBinding::enableMikuMouthFit);
			}
			if (update.hasMikuEyeFit)
			{
				applyFacialTri(update.mikuEyeFitTri, config.facialMikuEyeFit, applied.facialMikuEyeFit,
					&IdolController::facialMikuEyeFit, &BlendshapeBinding::enableMikuEyeFit);
			}
			if (update.hasMikuFitAllowUnverified)
			{
				applyFacialTri(update.mikuFitAllowUnverifiedTri, config.facialMikuFitAllowUnverified,
					applied.facialMikuFitAllowUnverified,
					&IdolController::facialMikuFitAllowUnverified, &BlendshapeBinding::facialFitAllowUnverified);
			}
			if (update.hasWaistSupport)
			{
				const int flag = update.waistSupport ? 1 : 0;
				config.experimentalWaistSupport = flag;
				applied.experimentalWaistSupport = flag;
				guiExperimentalWaistSupport.store(update.waistSupport, std::memory_order_release);
				player.controller.SetExperimentalWaistSupportEnabled(update.waistSupport);
				for (const auto& follower : ensemble.Followers())
				{
					if (follower.player) follower.player->controller.SetExperimentalWaistSupportEnabled(update.waistSupport);
				}
			}
			if (update.hasMuteNativeSoundEffects && !SetNativeSoundEffectsPreference(update.muteNativeSoundEffects))
				return false;
			return true;
		}

		void QueueStageSettings(const StageSettings& settings)
		{
            {
                std::lock_guard<std::mutex> lock(stageManager.stageMutex);
                stageManager.settings.muteNativeBgm = settings.muteNativeBgm;
                stageManager.settings.muteNativeSoundEffects = settings.muteNativeSoundEffects;
            }
			GuiCommand cmd{GuiAction::StageSettings};
			cmd.stageSettings = settings;
			QueueGui(std::move(cmd));
		}

		void QueueStageLoadReplacement(const std::string& key)
		{
			GuiCommand cmd{GuiAction::StageLoadReplacement};
			cmd.key = key;
			QueueGui(std::move(cmd));
		}

		void QueueStagePreset(int presetIndex)
		{
			GuiCommand cmd{GuiAction::StagePreset};
			cmd.stagePresetIndex = presetIndex;
			QueueGui(std::move(cmd));
		}

		void QueueToggleStageCandidate(int candidateIndex, bool active)
		{
			GuiCommand cmd{GuiAction::ToggleStageCandidate};
			cmd.candidateIndex = candidateIndex;
			cmd.flag = active;
			QueueGui(std::move(cmd));
		}

		void QueueScanStageCandidates()
		{
			QueueGui({GuiAction::ScanStageCandidates});
		}

		void QueueMountCustomStage(const std::string& stageKey)
		{
			GuiCommand cmd{GuiAction::MountCustomStage};
			cmd.key = stageKey;
			QueueGui(std::move(cmd));
		}

		void QueueUnloadCustomStage()
		{
			QueueGui({GuiAction::UnloadCustomStage});
		}

		void QueueRestoreCameraSkybox()
		{
			QueueGui({GuiAction::RestoreCameraSkybox});
		}

		void ProcessPendingStageLoadCommands()
		{
			std::deque<GuiCommand> commands;
			{
				std::lock_guard<std::mutex> lock(guiCommandMutex);
				for (auto it = guiCommands.begin(); it != guiCommands.end();)
				{
					if (it->action != GuiAction::StageLoadReplacement && it->action != GuiAction::LiveLightingPreference)
					{ ++it; continue; }
					commands.push_back(std::move(*it));
					it = guiCommands.erase(it);
				}
			}
			for (const auto& command : commands)
				if (command.action == GuiAction::StageLoadReplacement) SetStageLoadReplacement(command.key);
				else SetLiveLightingPreference(command.stageSettings.liveLighting);
		}

		// The lighting template decides which stage the next Photography load
		// uses, so it must be saved even while injection is denied (e.g. on the
		// native background or the preparation page). This stores preferences
		// only; it never touches Unity, playback or the current scene.
		bool SetLiveLightingPreference(const stage_light::Settings& requested)
		{
			const auto lighting = stage_light::Sanitize(requested);
			if (lighting == stageManager.settings.liveLighting) return true;
			if (!SaveStageLightingSettings(lighting)) return false;
			StageSettings settings = stageManager.settings;
			settings.liveLighting = lighting;
			stageManager.ApplySettings(settings);
			return true;
		}

		void QueueLiveLightingPreference(const stage_light::Settings& lighting)
		{
			GuiCommand cmd{GuiAction::LiveLightingPreference};
			cmd.stageSettings.liveLighting = lighting;
			QueueGui(std::move(cmd));
		}

		bool HasPendingTargetSelection()
		{
			std::lock_guard<std::mutex> lock(guiCommandMutex);
			const bool activeFollowers = ensemble.HasActiveFollowers();
			return std::any_of(guiCommands.begin(), guiCommands.end(), [activeFollowers](const auto& command)
				{ return command.action == GuiAction::SelectTarget || command.action == GuiAction::SetEnsembleFollower ||
				         command.action == GuiAction::ReorderEnsembleFollowers ||
				         command.action == GuiAction::ClearEnsembleFollower ||
				         (activeFollowers && (command.action == GuiAction::Stop || command.action == GuiAction::Select ||
				                              command.action == GuiAction::Cycle || command.action == GuiAction::ReloadMotion ||
				                              command.action == GuiAction::DeleteFiles)); });
		}

		// File work must keep progressing on host frames even when Photography
		// has not created a dancer yet. Do not pass an earlier transport/scene
		// command: e.g. a queued Stop must still precede a camera import.
		void ProcessPendingLibraryCommands()
		{
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			std::deque<GuiCommand> commands;
			{
				std::lock_guard<std::mutex> queueLock(guiCommandMutex);
				while (!guiCommands.empty())
				{
					const auto action = guiCommands.front().action;
					if (action != GuiAction::Import && action != GuiAction::CameraImport && action != GuiAction::Refresh && action != GuiAction::AddLibraryFolder && action != GuiAction::RemoveLibraryFolder) break;
					commands.push_back(std::move(guiCommands.front()));
					guiCommands.pop_front();
				}
			}
			for (const auto& command : commands)
			{
				if (command.action == GuiAction::Import) StartImport(command.import, command.importCoverClear, command.importCoverDataUri);
                else if (command.action == GuiAction::AddLibraryFolder) AddLibraryFolder(command.key);
                else if (command.action == GuiAction::RemoveLibraryFolder) RemoveLibraryFolder(command.key);
				else if (command.action == GuiAction::CameraImport) StartCameraImport(command.cameraImport);
				else BeginLibraryRefresh();
			}
			PollImport();
			PollCameraImport();
			PollLibraryRefresh();
            PollFolderLibrary();
		}

		void ProcessPendingGuiCommands()
		{
			std::deque<GuiCommand> commands;
			{
				std::lock_guard<std::mutex> lock(guiCommandMutex);
				commands.swap(guiCommands);
			}
			for (const auto& cmd : commands)
			{
                if(visual_handoff::Requested() && (cmd.action==GuiAction::SetActorModelHidden ||
                    cmd.action==GuiAction::SetActorPropHidden ||
                    cmd.action==GuiAction::StageSettings || cmd.action==GuiAction::StagePreset ||
                    cmd.action==GuiAction::ToggleStageCandidate || cmd.action==GuiAction::MountCustomStage ||
                    cmd.action==GuiAction::UnloadCustomStage || cmd.action==GuiAction::RestoreCameraSkybox)) {
                    ensembleNotice="资源控制已交给 GakuActors；请先在 GakuActors 中释放";continue;
                }
				// This command stores a future Photography-load preference only.
				// It never touches Unity, playback or the current background.
				if (cmd.action == GuiAction::AddLibraryFolder) { AddLibraryFolder(cmd.key); continue; }
                if (cmd.action == GuiAction::RemoveLibraryFolder) { RemoveLibraryFolder(cmd.key); continue; }
                if (cmd.action == GuiAction::StageLoadReplacement)
				{
					SetStageLoadReplacement(cmd.key);
					continue;
				}
				if (cmd.action == GuiAction::StudioSettings)
				{
					SetStudioSettings(cmd.studioSettings);
					continue;
				}
				if (cmd.action == GuiAction::LiveLightingPreference)
				{
					SetLiveLightingPreference(cmd.stageSettings.liveLighting);
					continue;
				}
				// Never replay controls queued before a scene/capture boundary.
				if (!InjectionAllowed()) continue;
				const bool canStartInjection = cmd.action == GuiAction::Play || cmd.action == GuiAction::Resume ||
					cmd.action == GuiAction::Select || cmd.action == GuiAction::Cycle || cmd.action == GuiAction::Seek ||
					cmd.action == GuiAction::ScrubBegin || cmd.action == GuiAction::StageSettings ||
					cmd.action == GuiAction::StagePreset || cmd.action == GuiAction::ToggleStageCandidate ||
					cmd.action == GuiAction::MountCustomStage || cmd.action == GuiAction::SeekFrame ||
					cmd.action == GuiAction::StepFrame || cmd.action == GuiAction::ReloadMotion;
				const bool positionCommand = (cmd.action >= GuiAction::Seek && cmd.action <= GuiAction::ScrubEnd) ||
					cmd.action == GuiAction::SeekFrame || cmd.action == GuiAction::StepFrame || cmd.action == GuiAction::ReloadMotion;
				if (positionCommand && (cmd.key != player.loadedMotionFile ||
					cmd.loadedGeneration != loadedMotionGeneration || cmd.sceneSession != injectionSession))
					continue;
				if (canStartInjection && !PrepareInjection()) continue;
				if (canStartInjection) stageStoppedByTransport = false;
#ifdef GKMOTION_SCRUB_TRACE
				if (cmd.action >= GuiAction::ScrubBegin && cmd.action <= GuiAction::ScrubEnd)
					player.Probe("[GakuMotion][ProbeS1][CORE] dequeued event=%d value=%.3f",
					             static_cast<int>(cmd.action), cmd.value);
#endif
				switch (cmd.action)
				{
				case GuiAction::AddLibraryFolder:
				case GuiAction::RemoveLibraryFolder:
				case GuiAction::StageLoadReplacement:
				case GuiAction::StudioSettings:
				case GuiAction::LiveLightingPreference:
					break;
				case GuiAction::Select: SelectMotionByIndex(FindPlaylistIndex(motions, cmd.key), cmd.flag, !cmd.flag);
					break;
				case GuiAction::InitializeBeforeMotion: player.initializeBeforeMotion = cmd.flag; break;
				case GuiAction::Cycle: CycleMotion(static_cast<int>(cmd.value), "gui");
					break;
				case GuiAction::Play: player.Play();
					break;
				case GuiAction::Pause: player.Pause();
					break;
				case GuiAction::Resume: player.Resume();
					break;
				case GuiAction::Stop: StopPerformance();
					break;
				case GuiAction::Seek: player.Seek(cmd.value);
					break;
				case GuiAction::SeekFrame: player.SeekFrame(cmd.frame);
					break;
				case GuiAction::StepFrame: player.StepFrame(static_cast<int>(cmd.value));
					break;
				case GuiAction::ReloadMotion: ReloadCurrentMotion();
					break;
				case GuiAction::ScrubBegin: player.BeginScrub(cmd.value);
					break;
				case GuiAction::ScrubUpdate: player.UpdateScrub(cmd.value);
					break;
				case GuiAction::ScrubEnd: player.EndScrub(cmd.value);
					break;
				case GuiAction::Refresh: BeginLibraryRefresh();
					break;
				case GuiAction::DeleteFiles:
					if (cmd.libraryRevision == libraryRevision) DeleteMotionFiles(cmd.key, cmd.flag);
					else playlistNotice = "曲库已变化，请重新选择并确认删除";
					break;
				case GuiAction::Move: MoveMotion(cmd.key, static_cast<int>(cmd.value));
					break;
				case GuiAction::SaveList: SavePlaylist(cmd.key);
					break;
				case GuiAction::LoadList:
					if (playlist.Load(cmd.key.empty() ? playlistPath : cmd.key, playlistNotice))
					{
						player.loop = playlist.mode == PlaylistMode::SingleLoop;
						RefreshMotionLibrary();
						SavePlaylist();
					}
					break;
				case GuiAction::Mode:
					playlist.mode = static_cast<PlaylistMode>(std::clamp(static_cast<int>(cmd.value), 0, 3));
					player.loop = playlist.mode == PlaylistMode::SingleLoop;
					playlist.shuffleRemaining.clear();
					SavePlaylist();
					break;
				case GuiAction::Mute: player.SetMuted(cmd.flag);
					break;
				case GuiAction::Speed:
					player.SetPlaybackSpeed(cmd.value);
					break;
				case GuiAction::MusicVolume:
					if (!player.SetMusicVolume(cmd.value)) musicVolumeNotice = "音乐音量暂不可调，原播放音量未改变";
					else musicVolumeNotice.clear();
					break;
				case GuiAction::SaveMusicVolume: SaveMusicVolume();
					break;
				case GuiAction::Import: StartImport(cmd.import, cmd.importCoverClear, cmd.importCoverDataUri);
					break;
				case GuiAction::CameraSettings:
					ApplyCameraSettings(cmd.cameraSettings, true);
					break;
				case GuiAction::Control:
					CompleteControlCommand(cmd);
					break;
				case GuiAction::ControlV1:
					CompleteControlV1Command(cmd);
					break;
				case GuiAction::SaveCameraSettings: SaveCameraSettings();
					break;
				case GuiAction::CameraImport: StartCameraImport(cmd.cameraImport);
					break;
				case GuiAction::ReloadCamera:
					if (!cameraImportBusy) ReloadCamera();
					break;
				case GuiAction::FootGroundingSettings:
					SetFootGroundingSettings(cmd.footGroundingSettings);
					break;
				case GuiAction::SoleSettings: SetSoleSettings(cmd.soleSettings);
					break;
				case GuiAction::SaveSoleSettings: SaveSoleSettings();
					break;
				case GuiAction::LoadSoleSettings: LoadSoleSettings();
					break;
				case GuiAction::ExperimentalSolePitch:
					if (cmd.experimentalSolePitchSettings.IsValid()) experimentalSolePitchSettings = cmd.
						experimentalSolePitchSettings;
					break;
				case GuiAction::ExperimentalWaistSupport:
					// Waist support is internalized (crested 21032db); GUI requests cannot turn it off.
					config.experimentalWaistSupport = 1;
					ApplyDeclarativeConfig();
					break;
				case GuiAction::AuxDriveMode:
					if (cmd.value >= 0 && cmd.value < static_cast<float>(kAuxModeCount))
						player.controller.SetAuxDriveMode(static_cast<int>(cmd.value));
					break;
				case GuiAction::WristDiagnostic:
					if (player.state != PlaybackState::Stopped)
					{
						player.controller.wristDiagnosticPending = true;
						player.controller.wristDiagnosticStatus = 1;
					}
					break;
				case GuiAction::WristTwistShare:
					if (std::isfinite(cmd.value) && cmd.value >= -1.0f && cmd.value <= 1.0f)
						player.controller.wristTwistShare = cmd.value;
					break;
				case GuiAction::ForearmAxisAdjustment:
					if (!forearmAxisLocked && std::isfinite(cmd.value) && cmd.value >= -90.0f && cmd.value <= 90.0f)
						player.controller.forearmAxisAdjustmentDeg = cmd.value;
					break;
				case GuiAction::ForearmAxisLock:
					SaveForearmAxisLock(cmd.flag);
					break;
				case GuiAction::BeforeQuartzExperiment:
					config.beforeQuartzExperiment = cmd.flag && config.secondaryPhysicsBackend == 2;
					guiBeforeQuartzExperiment.store(config.beforeQuartzExperiment);
					break;
				case GuiAction::CostumePhysicsCapture:
					if (costumeCaptureStatus != CostumeCaptureStatus::Recording)
						costumeCaptureStatus = CostumeCaptureStatus::Requested;
					break;
				case GuiAction::SelectTarget:
					if (void* actor = sceneActorRegistry.Resolve(cmd.actorToken, cmd.actorEpoch)) SetTargetActor(actor);
					break;
                case GuiAction::SetActorModelHidden:
                    if (InjectionAllowed() && injectionPolicy.Read().captureDepth == 0 &&
                        sceneActorRegistry.Resolve(cmd.actorToken, cmd.actorEpoch) && fnApplyActorModelHidden &&
                        fnApplyActorModelHidden(cmd.actorToken, cmd.actorEpoch,
                            cmd.flag || stageHiddenActorModels.contains(cmd.actorToken))) {
                        if (cmd.flag) actorModelHidden[cmd.actorToken] = true;
                        else actorModelHidden.erase(cmd.actorToken);
                        ensembleNotice = cmd.flag ? "角色模型已隐藏" : "角色模型已恢复";
                    } else ensembleNotice = "模型显隐未完成：角色、场景或原生渲染接口不可用";
                    break;
				case GuiAction::SetActorPropHidden:
					if (CanControlActorProps() && cmd.actorEpoch == sceneActorRegistry.Epoch() &&
						std::any_of(actorProps.begin(), actorProps.end(), [&](const auto& prop) {
							return prop.controllable && prop.actorToken == cmd.actorToken && ActorPropKey(prop) == cmd.key &&
								(prop.timeline || sceneActorRegistry.Resolve(cmd.actorToken, cmd.actorEpoch));
						}))
					{
						if (cmd.flag) actorPropHidden.insert(cmd.key);
						else actorPropHidden.erase(cmd.key);
						actorPropScanRequested = true;
					}
					break;
				case GuiAction::SetEnsembleFollower:
				case GuiAction::ReorderEnsembleFollowers:
				{
					if (ensemble.HasActiveFollowers() && !PrepareInjection())
					{ ensembleNotice = "当前场景无法安全调整多角色绑定"; break; }
					const int motionIndex = FindPlaylistIndex(motions, cmd.key);
					if ((cmd.sceneSession && cmd.sceneSession != injectionSession) ||
					    cmd.libraryRevision != libraryRevision || motionIndex < 0 ||
					    cmd.candidateIndex < 0 || ensembleRestoreUnconfirmed ||
					    player.state == PlaybackState::Playing || player.state == PlaybackState::Paused)
					{ ensembleNotice = "绑定失败：请停止播放并确认角色和曲库未变化"; break; }
					const MotionEntry* swapMotion = nullptr;
					const auto slot = static_cast<size_t>(cmd.candidateIndex);
					const bool reorder = cmd.action == GuiAction::ReorderEnsembleFollowers;
					if (reorder)
					{
						const auto& followers = ensemble.Followers();
						const auto from = static_cast<size_t>(cmd.stagePresetIndex);
						const auto targetGeneration = slot < followers.size() ? followers[slot].bindingGeneration : 0;
						if (cmd.actorEpoch != sceneActorRegistry.Epoch() || from >= followers.size() ||
						    followers[from].actorToken != cmd.actorToken ||
						    followers[from].bindingGeneration != cmd.formationGenerations[0] ||
						    targetGeneration != cmd.formationGenerations[1])
						{ ensembleNotice = "换位失败：角色绑定已变化"; break; }
						if (!targetGeneration)
						{
							if (ensemble.MoveToEmptySlot(from, slot, cmd.actorEpoch, sceneActorRegistry))
							{ ++injectionSession; ensembleNotice = "已移动副角色及其动作"; }
							else if (ensemble.RestoreUnconfirmed())
							{ ensembleRestoreUnconfirmed = true; ensembleNotice = "角色恢复未确认，已停止动作注入"; }
							else ensembleNotice = "移动失败：请确认副角色仍可用";
							break;
						}
					}
					if (cmd.flag) {
						const auto& followers = ensemble.Followers();
						const auto occupied = std::find_if(followers.begin(), followers.end(), [&](const auto& follower) {
							return follower.actorToken == cmd.actorToken;
						});
						const int otherMotion = occupied == followers.end() ? -1 : FindPlaylistIndex(motions, occupied->motionKey);
						if (slot >= followers.size() || !followers[slot].player || followers[slot].actorToken == cmd.actorToken ||
						    otherMotion < 0) { ensembleNotice = "交换失败：请确认两个副角色及对应动作仍可用"; break; }
						swapMotion = &motions[otherMotion];
					}
					const bool ok = ensemble.Set(slot, cmd.actorToken, cmd.actorEpoch, motions[motionIndex], cmd.value,
						sceneActorRegistry, player, globalOverrides, masterOverridesEnabled, swapMotion);
					if (ok) { ++injectionSession; ensembleNotice = cmd.flag ? "已交换两位副角色" : "已绑定角色动作"; }
					else if (ensemble.RestoreUnconfirmed())
					{ ensembleRestoreUnconfirmed = true; ensembleNotice = "角色恢复未确认，已停止动作注入"; }
					else ensembleNotice = "绑定失败：角色重复、名单已变化或动作无法读取";
					break;
				}
				case GuiAction::ClearEnsembleFollower:
				{
					if (cmd.actorEpoch != sceneActorRegistry.Epoch() || cmd.candidateIndex < 0 ||
					    static_cast<size_t>(cmd.candidateIndex) >= ensemble.Followers().size())
					{ ensembleNotice = "角色槽已变化，请重试"; break; }
					const auto slot = static_cast<size_t>(cmd.candidateIndex);
					if (ensemble.Followers()[slot].bindingGeneration != cmd.loadedGeneration)
					{ ensembleNotice = "角色槽已换绑，请重试"; break; }
					if (ensemble.HasMissingActor(slot, sceneActorRegistry))
					{
						if (!ensemble.ClearMissingActor(slot, sceneActorRegistry))
						{ ensembleNotice = "残留槽位清理失败：物理绑定未能释放"; break; }
						++injectionSession;
						if (ensembleRestoreUnconfirmed || ensemble.RestoreUnconfirmed())
							ensembleRestoreUnconfirmed = !ensemble.RetryRestoreAfterMissingActor(sceneActorRegistry);
						ensembleNotice = ensembleRestoreUnconfirmed
							? "已删除残留槽位；其他角色的状态仍未确认" : "已删除残留角色槽位";
						break;
					}
					if (ensemble.HasActiveFollowers() && !PrepareInjection())
					{ ensembleNotice = "当前场景无法安全解除多角色绑定"; break; }
					if (player.state == PlaybackState::Playing || player.state == PlaybackState::Paused)
					{ ensembleNotice = "请停止播放后解除绑定"; break; }
					if (ensemble.Clear(slot, sceneActorRegistry))
					{ ++injectionSession; ensembleNotice = "已解除角色动作"; }
					else { ensembleRestoreUnconfirmed = true; ensembleNotice = "角色恢复未确认，已停止动作注入"; }
					break;
				}
				case GuiAction::SceneArm:
				{
					void* actor = sceneActorRegistry.Resolve(cmd.actorToken, cmd.actorEpoch);
					if (!actor || ensembleRestoreUnconfirmed) break;
					if (actor == player.controller.targetActor)
					{
						if (cmd.stagePresetIndex == 0 && std::isfinite(cmd.value) && cmd.value >= -1.0f && cmd.value <= 1.0f)
							player.controller.wristTwistShare = cmd.value;
						else if (cmd.stagePresetIndex == 1 && !forearmAxisLocked && std::isfinite(cmd.value) && cmd.value >= -90.0f && cmd.value <= 90.0f)
							player.controller.forearmAxisAdjustmentDeg = cmd.value;
						else if (cmd.stagePresetIndex == 2 && !forearmAxisLocked)
						{ player.controller.wristTwistShare = 0.0f; player.controller.forearmAxisAdjustmentDeg = 45.0f; }
						else if (cmd.stagePresetIndex == 3) SaveForearmAxisLock(cmd.value != 0.0f);
						else break;
						ensemble.RememberArmCalibration(cmd.actorToken, {player.controller.wristTwistShare, player.controller.forearmAxisAdjustmentDeg, forearmAxisLocked});
					}
					else ensemble.SetSceneArmCalibration(cmd.actorToken, cmd.actorEpoch, cmd.stagePresetIndex, cmd.value, sceneActorRegistry);
					break;
				}
                case GuiAction::AutoAssignEnsemble:
                    if (cmd.actorEpoch != sceneActorRegistry.Epoch() || cmd.loadedGeneration != loadedMotionGeneration ||
                        cmd.sceneSession != injectionSession || cmd.libraryRevision != libraryRevision ||
                        sceneActorRegistry.Resolve(cmd.actorToken,cmd.actorEpoch) != player.controller.targetActor) {
                        ensembleNotice="自动分配取消：角色或曲目已变化"; break;
                    }
                    AutoAssignEnsemble(); break;
				case GuiAction::AlignEnsemble:
					AlignEnsembleFormation(cmd);
					break;
				case GuiAction::SaveEnsemblePreset:
					SaveEnsemblePreset(cmd);
					break;
				case GuiAction::ApplyEnsemblePreset:
					ApplyEnsemblePreset(cmd);
					break;
				case GuiAction::FollowerArm:
					if (!ensembleRestoreUnconfirmed && cmd.candidateIndex >= 0 && static_cast<size_t>(cmd.candidateIndex) < ensemble.Followers().size())
						ensemble.SetArmCalibration(static_cast<size_t>(cmd.candidateIndex), cmd.actorToken, cmd.actorEpoch,
						                           cmd.loadedGeneration, cmd.stagePresetIndex, cmd.value, sceneActorRegistry);
					break;
				case GuiAction::EnsemblePosition:
                    ensembleAutoAlignPending=false;
					if (!ensembleRestoreUnconfirmed && cmd.candidateIndex >= 0 && static_cast<size_t>(cmd.candidateIndex) < ensemble.Followers().size())
						ensemble.SetPosition(static_cast<size_t>(cmd.candidateIndex), cmd.actorToken, cmd.actorEpoch,
						                     cmd.loadedGeneration, cmd.position, sceneActorRegistry);
					break;
				case GuiAction::EnsembleYaw:
                    ensembleAutoAlignPending=false;
					if (!ensembleRestoreUnconfirmed && cmd.candidateIndex >= 0 && static_cast<size_t>(cmd.candidateIndex) < ensemble.Followers().size())
						ensemble.SetYaw(static_cast<size_t>(cmd.candidateIndex), cmd.actorToken, cmd.actorEpoch,
						                cmd.loadedGeneration, cmd.value, sceneActorRegistry);
					break;
				case GuiAction::ClearTarget: PickBoundActorAsTarget();
					break;
				case GuiAction::NextTarget: CycleTargetActor();
					break;
				case GuiAction::PickTarget: PickBoundActorAsTarget();
					break;
				case GuiAction::InitialPosition:
                    ensembleAutoAlignPending=false;
					if (IsCurrentPlacementTarget(cmd) && player.controller.SetInitialPositionOffset(cmd.position)) RememberCurrentPlacement();
					break;
				case GuiAction::InitialYaw:
                    ensembleAutoAlignPending=false;
					if (IsCurrentPlacementTarget(cmd)) SetInitialYaw(cmd.value);
					break;
				case GuiAction::FaceCamera:
					if (IsCurrentPlacementTarget(cmd)) FaceCamera();
					break;
				case GuiAction::SaveInitialPosition: SaveInitialPosition();
					break;
				case GuiAction::SaveFacialWeights:
					if (cmd.candidateIndex < 0) SaveFacialWeights();
					else
					{
						RefreshFormationView();
						if (cmd.actorEpoch == formation.actorEpoch && HasSlot(cmd.candidateIndex) &&
							cmd.actorToken == formation.slots[cmd.candidateIndex].actorToken)
							SaveFacialWeights(cmd.candidateIndex);
					}
					break;
				case GuiAction::PhysicsBackend:
					{
						const int backend = static_cast<int>(cmd.value);
						if (backend < 0 || backend > 2) break;
						config.secondaryPhysicsBackend = backend;
						config.preserveAnimatorForSecondaryPhysics = backend == 2 ? 1 : 0;
						ApplyDeclarativeConfig();
						LogInfo(detail::FormatMsg("[GakuMotion][Physics] GUI selected %s",
						                          backend == 2 ? "native(experimental)" : backend == 1 ? "fallback" : "off"));
						break;
					}
				case GuiAction::StageSettings:
					{
						StageSettings settings = cmd.stageSettings;
						// A stale visual-settings snapshot cannot overwrite the separately
						// saved load-time selection from the dedicated control.
						settings.loadReplacementKey = stageManager.GetLoadReplacementKey();
                        {
                            std::lock_guard<std::mutex> lock(stageManager.stageMutex);
                            settings.muteNativeBgm = stageManager.settings.muteNativeBgm;
                            settings.muteNativeSoundEffects = stageManager.settings.muteNativeSoundEffects;
                        }
						settings.liveLighting = stage_light::Sanitize(settings.liveLighting);
						if (settings.liveLighting != stageManager.settings.liveLighting &&
							!SaveStageLightingSettings(settings.liveLighting))
							settings.liveLighting = stageManager.settings.liveLighting;
						stageManager.ApplySettings(settings);
					}
					break;
				case GuiAction::StagePreset:
					stageManager.ApplyPreset(cmd.stagePresetIndex);
					break;
				case GuiAction::ToggleStageCandidate:
				{
					bool allowed = false;
					{
						std::lock_guard<std::mutex> lock(stageManager.stageMutex);
						const auto& nodes = stageManager.candidates;
						const auto index = static_cast<size_t>(cmd.candidateIndex);
						allowed = index < nodes.size() && !StagePropOwnership(nodes)[index];
					}
					if (allowed) stageManager.ToggleCandidate(cmd.candidateIndex, cmd.flag);
					break;
				}
				case GuiAction::ScanStageCandidates:
					stageManager.RescanCandidates(currentActor);
					break;
				case GuiAction::MountCustomStage:
					stageManager.RequestMountStage(cmd.key);
					break;
				case GuiAction::UnloadCustomStage:
					stageStoppedByTransport = false; // Explicit cleanup may run while transport is stopped.
					stageManager.RequestUnloadStage();
					break;
				case GuiAction::RestoreCameraSkybox:
					stageManager.ForceRestoreCameraClear(nullptr);
					break;
				}
			}
			PollImport();
			PollCameraImport();
			PollLibraryRefresh();
            PollFolderLibrary();
			NotifyMotionPlaying(player.state == PlaybackState::Playing);
		}

		bool ApplyTrackCoverToDirectory(const std::filesystem::path& trackDir, bool clear, const std::string& coverDataUri, std::string& outCoverFile, std::string& outError) const
		{
			outCoverFile.clear();
			outError.clear();
			if (trackDir.empty())
			{
				outError = "Track directory is empty";
				return false;
			}
			if (clear)
			{
				RemoveTrackCoverFiles(trackDir);
				return UpdateTrackInfoJsonCover(trackDir, false, "", outError);
			}
			std::string mime;
			std::vector<uint8_t> rawBytes;
			if (!DecodeCoverDataUri(coverDataUri, mime, rawBytes))
			{
				outError = "封面图片数据无效（需要 PNG/JPEG/WEBP/BMP Data URI）";
				return false;
			}
			if (fnSaveTrackCoverPng)
			{
				if (!fnSaveTrackCoverPng(rawBytes, mime, trackDir, outCoverFile, outError))
					return false;
			}
			else
			{
				const bool isPngMagic = rawBytes.size() >= 8 &&
					rawBytes[0] == 0x89 && rawBytes[1] == 0x50 && rawBytes[2] == 0x4E && rawBytes[3] == 0x47;
				if (!isPngMagic && mime != "image/png")
				{
					outError = "Cover PNG encoder is unavailable";
					return false;
				}
				if (!WriteRawPngCoverAtomic(rawBytes, trackDir, outCoverFile, outError))
					return false;
			}
			return UpdateTrackInfoJsonCover(trackDir, true, outCoverFile, outError);
		}

		bool SetTrackCover(const std::string& key, bool clear, const std::string& coverDataUri, std::string& outThumbnailDataUri, std::string& outError)
		{
			outThumbnailDataUri.clear();
			outError.clear();
			if (key.empty())
			{
				outError = "Track key is required";
				return false;
			}
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			if (importBusy || cameraImportBusy || libraryScan.valid())
			{
				outError = "正在导入或刷新曲库，请稍后再试";
				return false;
			}
			const int index = FindPlaylistIndex(motions, key);
			if (index < 0)
			{
				outError = "Motion key not found: " + key;
				return false;
			}
			if (motions[index].externalFolder)
				{
					outError = "外部文件夹为只读";
					return false;
				}
				const std::filesystem::path trackDir = MotionPathFromUtf8(motions[index].dir);
			std::string savedFile;
			if (!ApplyTrackCoverToDirectory(trackDir, clear, coverDataUri, savedFile, outError))
			{
				return false;
			}
			motions[index].hasCover = !clear;
			motions[index].coverFile = savedFile;
			if (loadedMotionKey == key)
			{
				loadedMotionEntry.hasCover = motions[index].hasCover;
				loadedMotionEntry.coverFile = motions[index].coverFile;
			}
			libraryVersions[key] = ReadMotionFileVersion(motions[index].dir);
			++libraryRevision;
			++libraryMutationGeneration;
			if (!clear && !savedFile.empty())
			{
				if (fnLoadTrackCoverDataUri)
					outThumbnailDataUri = fnLoadTrackCoverDataUri(trackDir / MotionPathFromUtf8(savedFile));
				if (outThumbnailDataUri.empty())
					outThumbnailDataUri = coverDataUri;
			}
			return true;
		}


		void PollImport()
		{
			if (!importBusy) return;
			std::string result;
			int state = 0;
			{
				std::lock_guard<std::recursive_mutex> lock(stateMutex);
				state = fnPollImportProgress ? fnPollImportProgress(result, &importProgress)
				                             : (fnPollImport ? fnPollImport(result) : 0);
				if (state != 0)
				{
					importBusy = false;
					const bool folderImport = folderImportActive;
                    if (folderImportActive) { if (state > 0) ++folderImported; else ++folderFailed; folderImportActive = false; folderActiveSource.clear(); }
					importProgress.active = false;
					importProgress.finished = true;
					importProgress.succeeded = (state > 0);
					if (state > 0)
					{
						importProgress.progress = 1.0f;
						if (importProgress.statusText.empty()) importProgress.statusText = "导入完成";
						if (!importProgress.importedDirectory.empty() && (pendingImportCoverClear || !pendingImportCoverDataUri.empty()))
						{
							std::string savedFile, error;
							if (!ApplyTrackCoverToDirectory(MotionPathFromUtf8(importProgress.importedDirectory),
								pendingImportCoverClear, pendingImportCoverDataUri, savedFile, error))
								importProgress.statusText += "；封面保存失败：" + error;
						}
						RefreshMotionLibrary();
						if (!importProgress.importedDirectory.empty())
						{
							const auto imported = std::find_if(motions.begin(), motions.end(), [&](const auto& motion) {
								return MotionPathEqualsUtf8(motion.dir, importProgress.importedDirectory);
							});
							if (imported != motions.end())
							{
								importProgress.importedKey = imported->name;
								if (activeImportEditDir.empty() && !folderImport &&
									(player.state == PlaybackState::Stopped || player.state == PlaybackState::Preview))
									SelectMotionByIndex(static_cast<int>(imported - motions.begin()), false, true);
							}
						}
						SavePlaylist();
						// Keep every loaded channel on one version until explicit reload.
						if (!activeImportEditDir.empty() && player.currentMotionDir == activeImportEditDir)
							loadedSourceChanged = true;
					}
					else
					{
						if (importProgress.errorDetail.empty()) importProgress.errorDetail = result;
						if (importProgress.statusText.empty()) importProgress.statusText = "导入失败";
					}
					activeImportEditDir.clear();
					pendingImportCoverClear = false;
					pendingImportCoverDataUri.clear();
					playlistNotice = result;
				}
			}
		}

		// =========================================================================
		// 生命周期
		// =========================================================================
		void Initialize(const std::string& rootPath, const DataLayout* selectedLayout = nullptr)
		{
			if (initialized) return;

			// PROBE S1：GUI 侧与播放器侧的探针都汇入宿主 logger，宿主按 ANSI 解码，
			// 故探针文案一律 ASCII（中文会变乱码）。挂在这里保证任何早于面板首次
			// 绘制的拖动动作也能出日志。
			player.fnProbe = [](const char* line)
			{
				auto& c = Core::Instance();
				if (c.fnLogInfo) c.fnLogInfo("%s", line);
			};

			localRoot = rootPath;
			dataLayout = selectedLayout ? *selectedLayout : DataLayout::Legacy(rootPath);
			motionsRoot = dataLayout.Motions();
            // A fresh empty library is a valid first-run state. Create it
            // before the initial scan; permission and I/O errors remain visible.
            std::error_code libraryError;
            std::filesystem::create_directories(MotionPathFromUtf8(motionsRoot), libraryError);
            if (libraryError) LogWarn("[GakuMotion][Paths] Cannot create library: " + libraryError.message());
			configRoot = dataLayout.configs;
			logsRoot = dataLayout.logs;
			diagnosticsRoot = dataLayout.managed ? logsRoot + "/diagnostics" : configRoot;
			transactionRoot = dataLayout.managed ? dataLayout.temp + "/transactions" : "";
			LoadStageLoadSettings();
			LoadStudioSettings();
			LoadClockSettings();
            folderLibraryPath = configRoot + "/folder_library.json";
            LoadFolderLibrary();
			playlistPath = dataLayout.Playlist();
			initialPositionPath = configRoot + "/initial_position.json";
			ensemblePresetPath = configRoot + "/ensemble_position_presets.json";
			LoadEnsemblePresetFile();
			LoadInitialPosition();
			LoadFacialWeights();
			LoadMusicVolume();
			LoadExternalStageStrengths();
			LoadForearmAxisLock();
			globalOverridePath = configRoot + "/bone_overrides.json";

			gui.motionsRoot = motionsRoot;

			// 1. 控制文件：首次运行生成模板，随后立即读取一次
			stagePropCues = stage_prop_timeline::Load(MotionPathFromUtf8(configRoot + "/meni_stage_props.txt"));
			config.rootDir = configRoot;
			config.path = configRoot + "/control.json";
			const bool createdConfig = config.EnsureFileExists();
			config.Poll(0.0f, /*forceReload=*/true);
			if (!config.lastError.empty())
			{
				LogWarn("[GakuMotion][Config] control file parse failed: " + config.lastError);
			}

			// 2. 全局骨骼覆盖文件：首次运行生成「模板但不启用」的空表
			const bool createdOverrides = EnsureGlobalOverrideTemplate();

			// 3. 曲目库
			if (std::filesystem::exists(MotionPathFromUtf8(playlistPath))) playlist.Load(playlistPath, playlistNotice);
			player.loop = playlist.mode == PlaylistMode::SingleLoop;
			RefreshMotionLibrary();
            BeginFolderLibraryScan();

			// 4. 初始曲目：优先取控制文件声明，其次取列表第一个
			if (!config.selectedMotion.empty())
			{
				const int idx = FindMotionIndex(motions, config.selectedMotion);
				if (idx >= 0)
				{
					SelectMotionByIndex(idx, false);
					applied.selectedMotion = config.selectedMotion;
				}
				else
				{
					LogWarn("[GakuMotion][Config] selected_motion not found: " + config.selectedMotion);
				}
			}
			if (currentMotionIndex < 0 && !motions.empty())
			{
				SelectMotionByIndex(0, false);
			}

			// 5. 配置与覆盖首次应用
			LoadNativeAudioSettings();
			ApplyDeclarativeConfig();
			LoadCameraSettings();
			LoadSoleSettings();
			LoadFootGroundingSettings();
			LoadOverrides(true);

			// Loading the persisted selection is not a request to take over the
			// first actor created by the game (home/work/official Live).
			player.state = PlaybackState::Stopped;
			config.ClearCommands();

			initialized = true;
			LogInfo(detail::FormatMsg(
				"[GakuMotion] Core initialized. motions=%zu, current=%s, control=%s, globalOverrides=%s",
				motions.size(),
				(currentMotionIndex >= 0 && currentMotionIndex < static_cast<int>(motions.size()))
					? motions[currentMotionIndex].name.c_str()
					: "<none>",
				config.path.c_str(),
				globalOverridePath.c_str()));
			if (createdConfig) LogInfo("[GakuMotion][Config] generated control-file template (hot reload ~0.5s)");
			if (createdOverrides) LogInfo(
				"[GakuMotion][Overrides] generated global bone-override template (enabled=false, inactive by default)");
		}

		void OnActorChanged(void* newActor)
		{
			++injectionSession;
			if (!newActor) camera.Release(false);
			currentActor = newActor;
			player.OnActorChanged(newActor);
			ResetSoleObservation();
		}

		void AbandonScene()
		{
			captureResumeReason = "scene_changed";
			++injectionSession;
			captureSuspended = false;
			// The old scene may already be unloading. Drop references without
			// calling RestoreMute/Rebind on its destroyed Unity objects.
			camera.Release(false);
			ensemble.Abandon();
			ensembleRestoreUnconfirmed = false;
			player.AbandonScene();
			stageManager.AbandonScene();
			ResetSoleObservation();
			sceneActors.clear();
			sceneActorRegistry.Clear();
			actorPropHidden.clear(); actorProps.clear(); actorModelHidden.clear();
			currentActor = nullptr;
			currentActorBoundBones = currentActorTotalBones = 0;
			NotifyMotionPlaying(false);
		}

		bool DiscardPreviousActorBindings()
		{
			// Stop restores animation but keeps rest snapshots for switching songs.
			// When the actor set changes, those snapshots are no longer safe, even
			// if playback was already stopped before the actor was destroyed.
			if (player.controller.bindings.empty() && !ensemble.HasFollowers()) return false;
			++injectionSession;
			// Actor replacement in the SAME scene must retain stage ownership.
			// The stage manager restores/rescans independently before this call.
			captureSuspended = false;
			camera.Release(false);
			ensemble.Abandon();
			ensembleRestoreUnconfirmed = false;
			player.AbandonScene();
			ResetSoleObservation();
			sceneActors.clear();
			sceneActorRegistry.Clear();
			actorPropHidden.clear(); actorProps.clear(); actorModelHidden.clear();
			currentActor = nullptr;
			currentActorBoundBones = currentActorTotalBones = 0;
			NotifyMotionPlaying(false);
			return true;
		}

		// =========================================================================
		// 每帧驱动入口（由插件在 OnLateUpdate 中调用）
		// =========================================================================
#include "GkLocalMeniControl.inl"

		void OnLateUpdate(void* actor, void* animator = nullptr,
		                  void* playableDirector = nullptr, float deltaTime = 0.0333f,
		                  bool advanceClock = true, float cameraDeltaTime = -1.0f,
		                  uint64_t physicalFrame = 0, bool limitPoseAdvance = false)
		{
			currentActor = actor;

			// 在 Unity 主线程安全执行由 GUI 线程发出的所有控制指令
			if (advanceClock)
			{
				ProcessPendingGuiCommands();
				PollLocalMeniControl();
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
				config.ClearCommands();
				return;
			}
			if (player.state != PlaybackState::Stopped && !PrepareInjection()) return;
			if (advanceClock) PrepareGroupedFormation();

			// 2. 骨骼覆盖集合始终指向最新合成结果
			player.controller.SetBoneOverrides(&effectiveOverrides);

			// 3. 姿态灌入（仅新物理帧首个 Actor 推进全局时钟，同帧其余 Actor 仅应用姿态）
			// Marker proves that this callback wrote each Foot's original motion.
			// No historical delta/cache is retained, so pause/seek cannot integrate it.
			const float floorOffset = stageManager.ReadFloorYOffset();
			auto prepareGrounding = [&](MotionPlayer& track) {
				track.controller.footGroundingSettings = footGroundingSettings;
				track.controller.footGroundingFloorOffset = floorOffset;
				track.controller.footGroundingSeek = player.SeekCount();
			};
			prepareGrounding(player);
			for (const auto& follower : ensemble.Followers())
				if (follower.player && follower.active) prepareGrounding(*follower.player);
			player.controller.footPoseWriteStamp.actor = nullptr;
			player.controller.footPoseWriteStamp.mask = 0;
			player.controller.footPoseWriteStamp.transforms = {};
			player.controller.eyePoseWriteStamp.actor = nullptr;
			player.controller.eyePoseWriteStamp.mask = 0;
			player.controller.eyePoseWriteStamp.transforms = {};
			player.controller.rebaseLiveMotionStart = liveTakeoverActive;
			player.Tick(deltaTime, actor, animator, playableDirector, advanceClock, limitPoseAdvance);
			if (player.state == PlaybackState::Stopped) RestoreEnsemble();
			else ensemble.Tick(actor, animator, playableDirector, player, sceneActorRegistry);
			if (ensemble.RestoreUnconfirmed())
			{
				ensembleRestoreUnconfirmed = true;
				ensembleNotice = "角色状态不可安全恢复，已停止动作注入";
				player.Pause();
				NotifyMotionPlaying(false);
				return;
			}
            if (advanceClock && ensembleAutoAlignPending) {
                if (ensembleAutoAlignSession != injectionSession || ensembleAutoAlignEpoch != sceneActorRegistry.Epoch() ||
                    player.state == PlaybackState::Stopped || !fnReadFormationOrigin) ensembleAutoAlignPending=false;
                else {
                    ActorStart start; bool ready=ReadActorStart(player,start); size_t bound=0;
                    for(const auto& follower:ensemble.Followers()) if(follower.player) {
                        ++bound; ActorStart other; ready=ready && ReadActorStart(*follower.player,other);
                    }
                    if(ready && bound) { ensembleAutoAlignPending=false; QueueAlignEnsemble(); }
                }
            }
			ObserveSoles(actor); // Read-only Unity queries, on the same main-thread frame.
			ApplyExperimentalSolePitch(actor); // Opt-in demo, separate from #078 evidence.
			WriteRequestedSolePitchSnapshot(actor);
			if (advanceClock && player.finished)
			{
				player.finished = false;
				const int next = playlist.Next(motions, currentMotionIndex);
				if (next >= 0) SelectMotionByIndex(next, true);
				else NotifyMotionPlaying(false);
			}

			// A stable target prevents multiple actors from fighting over one camera.
			const auto* cameraTrack = camera.settings.mode == CameraMode::Follow && camera.settings.followSlotIndex >= 0 &&
				!liveTakeoverActive ? TrackForSlot(camera.settings.followSlotIndex) : nullptr;
			void* cameraActor = cameraTrack ? cameraTrack->controller.targetActor : player.controller.targetActor;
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
			if (camera_handoff::Requested()) {
				// The host processes the release before the injection gate, so a
				// disabled Motion session can still hand the camera to GakuActors.
			}
			else if (player.state == PlaybackState::Stopped) camera.ReleaseIfOwned();
			else if (actor == cameraActor)
			{
				camera.LoadTrack(player.currentMotionDir, player.clip);
				player.cameraSourceDuration = camera.track.frames.empty() ? 0.0f :
					static_cast<float>(camera.track.frames.size()) / camera.track.fps;
				const Vector3 liveTrackAnchor = LiveCameraTrackAnchor(actor);
				Vector3 groupCenter{};
				unsigned groupCount = 0;
				if (!cameraTrack && camera.settings.followGroupCenter && camera.settings.mode == CameraMode::Follow && camera.fnActorPose)
				{
					for (const auto& entry : sceneActorRegistry.Entries())
					{
						if (IsActorModelHidden(entry.token) || (camera.fnAlive && !camera.fnAlive(entry.actor))) continue;
						Vector3 root, hips;
						Quaternion rotation;
						if (camera.fnActorPose(entry.actor, root, rotation, hips) && CameraFinite(hips))
						{
							groupCenter = groupCenter + hips;
							++groupCount;
						}
					}
					if (groupCount)
					{
						const float count = static_cast<float>(groupCount);
						groupCenter = {groupCenter.x / count, groupCenter.y / count, groupCenter.z / count};
					}
				}
                const float cameraTime = player.meniSourceMotion && externalStageEnabled.load() && externalStageFollow.load()
                    ? player.AppliedMotionSourceTime() : player.CameraSourceTime();
				camera.Tick(player.state == PlaybackState::Playing || player.state == PlaybackState::Paused || player.state == PlaybackState::Preview,
				            cameraTime, cameraDeltaTime >= 0.0f ? cameraDeltaTime : deltaTime,
				            actor, physicalFrame, player.controller.initialYawDegrees, liveTrackAnchor, groupCount ? &groupCenter : nullptr);
				const bool paused = player.state == PlaybackState::Paused;
				const bool justPaused = paused && !cameraTracePaused;
				cameraTracePaused = paused;
				if (traceExternalStageCamera && camera.owned && camera.settings.mode == CameraMode::Track &&
					camera.fnFollowTarget &&
					(cameraTraceMotion != loadedMotionGeneration || cameraTraceSeek != player.SeekCount() || justPaused))
				{
					CameraFrame trackFrame;
					if (camera.track.Sample(player.CameraSourceTime(), trackFrame))
					{
						cameraTraceMotion = loadedMotionGeneration;
						cameraTraceSeek = player.SeekCount();
						const auto& pos = camera.desired.position;
						LogInfo(detail::FormatMsg("[GakuMotion][ExternalStageCamera] t=%.3f track=(%.3f,%.3f,%.3f) world=(%.3f,%.3f,%.3f) placement_yaw=%.2f scale=%.3f fov=%.2f",
							player.CameraSourceTime(), trackFrame.position.x, trackFrame.position.y, trackFrame.position.z,
							pos.x, pos.y, pos.z, player.controller.initialYawDegrees, camera.settings.vmdRangeScale, camera.desired.fov));
						for (void* candidate : sceneActors)
						{
							Vector3 head;
							if (camera.fnFollowTarget(candidate, CameraFollowTarget::Head, head))
								LogInfo(detail::FormatMsg("[GakuMotion][ExternalStageCamera] actor=%p head=(%.3f,%.3f,%.3f) camera_distance=%.3f",
									candidate, head.x, head.y, head.z, std::hypot(head.x - pos.x, head.y - pos.y, head.z - pos.z)));
						}
					}
				}
				// One local diagnostic per session/clip/actor. These values let us
				// distinguish a bad baseline from a mismatched imported camera.
				if (liveTakeoverActive && player.controller.currentBinding.actor == actor &&
				    player.controller.currentBinding.bindPoseCaptured && camera.owned && camera.settings.mode == CameraMode::Track &&
				    !camera.track.frames.empty() && camera.fnActorPose &&
				    (liveAlignmentLoggedSession != injectionSession || liveAlignmentLoggedMotion != loadedMotionGeneration ||
				     liveAlignmentLoggedActor != actor))
				{
					Vector3 origin, hips;
					Quaternion rotation;
					if (camera.fnActorPose(actor, origin, rotation, hips))
					{
						CameraFrame sample;
						if (camera.track.Sample(player.CameraSourceTime(), sample))
						{
							LogInfo(detail::FormatMsg("[GakuMotion][LiveAlignment] t=%.3f origin=(%.3f,%.3f,%.3f) hips=(%.3f,%.3f,%.3f) baseline=(%.3f,%.3f,%.3f) camera_local=(%.3f,%.3f,%.3f) camera_world=(%.3f,%.3f,%.3f)",
							    player.CameraSourceTime(), origin.x, origin.y, origin.z, hips.x, hips.y, hips.z,
							    liveTrackAnchor.x, liveTrackAnchor.y, liveTrackAnchor.z,
							    sample.position.x, sample.position.y, sample.position.z,
							    camera.desired.position.x, camera.desired.position.y, camera.desired.position.z));
							liveAlignmentLoggedSession = injectionSession;
							liveAlignmentLoggedMotion = loadedMotionGeneration;
							liveAlignmentLoggedActor = actor;
						}
					}
				}
			}

			// 4. 角色状态快照（供面板/日志）
			currentActorBoundBones = player.controller.currentBinding.boundBoneCount;
			currentActorTotalBones = player.controller.currentBinding.boneTransforms.size();
		}

		void OnLookAtUpdate(void* lookAtController, void* cameraTransform)
		{
			if (!InjectionAllowed() || player.state == PlaybackState::Stopped || !PrepareInjection()) return;
			lookAt.Update(lookAtController, cameraTransform);
		}

		// =========================================================================
		// 曲目库与选曲
		// =========================================================================
		bool ApplyLibrarySnapshot(LibraryScanSnapshot snapshot)
		{
			if (!snapshot.result.Succeeded())
			{
				libraryNotice = "刷新失败，仍显示上次结果: " + snapshot.result.error;
				LogWarn("[GakuMotion][Library] " + snapshot.result.error);
				return false;
			}
			std::error_code rootError;
			if (!std::filesystem::is_directory(MotionPathFromUtf8(motionsRoot), rootError))
			{
				libraryNotice = "刷新失败，曲库目录已不可访问；仍显示上次结果";
				return false;
			}
			const std::string current = !loadedMotionKey.empty() ? loadedMotionKey :
				(CurrentMotion() ? CurrentMotion()->name : "");
			auto found = std::move(snapshot.result.motions);
            for(const auto& external:folderCompiledMotions) {
                const bool alreadyPresent=!external.sourceVmd.empty() && std::any_of(found.begin(),found.end(),[&](const auto& existing){
                    return !existing.sourceVmd.empty() && MotionPathEqualsUtf8(existing.sourceVmd,external.sourceVmd);
                });
                if(!alreadyPresent && FindPlaylistIndex(found,external.name)<0) {found.push_back(external);snapshot.versions[external.name]=ReadMotionFileVersion(external.dir);}
            }
			const bool complete = snapshot.result.Complete();
			if (!complete)
			{
				// Unreadable/half-copied files are not evidence that an old song was deleted.
				for (const auto& old : motions)
					if (FindPlaylistIndex(found, old.name) < 0)
					{
						std::error_code error;
						const bool exists = std::filesystem::exists(MotionPathFromUtf8(old.dir), error);
						if (exists || error)
						{
							found.push_back(old);
							if (libraryVersions.contains(old.name)) snapshot.versions[old.name] = libraryVersions[old.name];
						}
					}
			}
			playlist.Apply(found);
			size_t added = 0, removed = 0, changed = 0;
			for (const auto& entry : found)
			{
				if (FindPlaylistIndex(motions, entry.name) < 0) ++added;
				else if (libraryVersions.contains(entry.name) && snapshot.versions.contains(entry.name) &&
					libraryVersions[entry.name] != snapshot.versions[entry.name]) ++changed;
			}
			for (const auto& entry : motions) if (FindPlaylistIndex(found, entry.name) < 0) ++removed;
			motions = std::move(found);
			libraryVersions = std::move(snapshot.versions);
			currentMotionIndex = current.empty() ? -1 : FindPlaylistIndex(motions, current);
			++libraryRevision;
			++libraryMutationGeneration;
			if (!player.currentMotionDir.empty())
			{
				loadedSourceMissing = FindMotionFile(player.currentMotionDir).empty();
				loadedSourceChanged = !loadedSourceMissing && ReadMotionFileVersion(player.currentMotionDir) != loadedMotionVersion;
			}
			libraryNotice = added || removed || changed
				? detail::FormatMsg("刷新完成：新增 %zu，移除 %zu，更新 %zu", added, removed, changed)
				: "曲库已是最新";
			if (!snapshot.result.warnings.empty())
				libraryNotice += detail::FormatMsg("；%zu 项扫描提示：", snapshot.result.warnings.size()) + snapshot.result.warnings.front();
			return true;
		}

        void LoadFolderLibrary() {
            folderLibraryRoots.clear(); std::error_code ec;
            if (!std::filesystem::exists(MotionPathFromUtf8(folderLibraryPath), ec)) { folderLibraryConfigValid = !ec; return; }
            jsonlite::Value root; std::string error;
            if (!jsonlite::ParseFile(folderLibraryPath,root,error) || !root.IsObject()) { folderLibraryConfigValid=false; folderLibraryNotice="文件夹配置无法读取，原文件已保留"; return; }
            const auto* paths=root.Find("folders");
            if (!paths || !paths->IsArray()) { folderLibraryConfigValid=false; folderLibraryNotice="文件夹配置无效，原文件已保留"; return; }
            for (const auto& value: paths->arrayItems) if (value.IsString() && !value.stringValue.empty()) folderLibraryRoots.push_back(value.stringValue);
        }
        bool SaveFolderLibrary() {
            if (!folderLibraryConfigValid) return false;
            std::error_code ec; const auto dst=MotionPathFromUtf8(folderLibraryPath);
            std::filesystem::create_directories(dst.parent_path(),ec); if(ec)return false;
            static std::atomic<uint64_t> folderFileSequence{0};
            auto tmp=dst; tmp += "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "." + std::to_string(++folderFileSequence) + ".tmp";
            std::ofstream out(tmp,std::ios::binary|std::ios::trunc); if(!out)return false;
            out << "{\n  \"folders\": [";
            for(size_t i=0;i<folderLibraryRoots.size();++i) out << (i?", ":"") << '\"' << jsonlite::EscapeString(folderLibraryRoots[i]) << '\"';
            out << "]\n}\n"; out.close(); if(!out)return false;
#ifdef _WIN32
            if (!MoveFileExW(tmp.c_str(),dst.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return false;
#else
            std::filesystem::rename(tmp,dst,ec); if(ec)return false;
#endif
            return true;
        }
        void BeginFolderLibraryScan() {
            if (folderLibraryRoots.empty()) return;
            if (folderScan.valid()) { folderScanAgain=true; return; }
            const auto roots=folderLibraryRoots; const auto managed=motionsRoot; folderScanRevision=folderRootsRevision;
            folderLibraryNotice="正在扫描文件夹…";
            folderScan=std::async(std::launch::async,[roots,managed]{
                try {return ScanFolderMotions(roots,managed);} catch (...) {FolderScanResult result; result.error="文件夹扫描失败"; return result;}
            });
        }
        void AddLibraryFolder(const std::string& folder) {
            std::error_code ec; auto p=std::filesystem::absolute(MotionPathFromUtf8(folder),ec).lexically_normal();
            if(ec || !std::filesystem::is_directory(p,ec) || ec) { folderLibraryNotice="无法访问所选文件夹"; return; }
            const auto value=MotionPathToUtf8(p);
            if(!folderLibraryConfigValid) { folderLibraryNotice="文件夹配置无效，请先修复原配置"; return; }
            for(const auto& old:folderLibraryRoots) if(MotionPathEqualsUtf8(old,value)) { BeginFolderLibraryScan(); return; }
            folderLibraryRoots.push_back(value);
            if(!SaveFolderLibrary()) {folderLibraryRoots.pop_back();folderLibraryNotice="无法保存文件夹配置";return;}
            ++folderRootsRevision; BeginFolderLibraryScan();
        }
        void RemoveLibraryFolder(const std::string& folder) {
            const auto old=folderLibraryRoots;
            folderLibraryRoots.erase(std::remove_if(folderLibraryRoots.begin(),folderLibraryRoots.end(),
                [&](const auto& value){return MotionPathEqualsUtf8(value,folder);}),folderLibraryRoots.end());
            if(old.size()==folderLibraryRoots.size())return;
            if(!SaveFolderLibrary()){folderLibraryRoots=old;folderLibraryNotice="无法保存文件夹配置";return;}
            ++folderRootsRevision; folderQueue.clear();
            if(folderLibraryRoots.empty()) {folderCompiledMotions.clear();RefreshMotionLibrary();}
            else BeginFolderLibraryScan();
            folderLibraryNotice="已移除文件夹，原文件和已转换缓存保留";
        }
        void PollFolderLibrary() {
            if(folderScan.valid() && folderScan.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
                auto scan=folderScan.get();
                if(folderScanRevision!=folderRootsRevision) { folderScanAgain=false; BeginFolderLibraryScan(); return; }
                if(scan.error.empty()) { folderCompiledMotions=std::move(scan.compiled); RefreshMotionLibrary(); }
                for(auto& file:scan.files) {
                    bool imported=!folderActiveSource.empty() && MotionPathEqualsUtf8(folderActiveSource,file.source);
                    for(const auto& m:motions) if(!m.sourceVmd.empty() && MotionPathEqualsUtf8(m.sourceVmd,file.source)) {imported=true;break;}
                    if(!imported) for(const auto& pending:folderQueue) if(MotionPathEqualsUtf8(pending.source,file.source)){imported=true;break;}
                    if(!imported && FindPlaylistIndex(motions,file.title)>=0) {++folderFailed;continue;}
                    if(!imported) folderQueue.push_back(std::move(file));
                }
                folderLibraryNotice=scan.error.empty()?detail::FormatMsg("文件夹扫描完成：%zu 个动作等待转换",folderQueue.size()):scan.error;
                if(folderScanAgain){folderScanAgain=false;BeginFolderLibraryScan();}
            }
            if(!importBusy && !cameraImportBusy && !folderQueue.empty()) {
                const auto next=folderQueue.front();folderQueue.pop_front();
                MotionImportRequest request;request.vmd=next.source;request.title=next.title;
                request.audio=next.audio;request.cameraVmd=next.camera;
                StartImport(std::move(request));
                folderImportActive=importBusy;
                if(importBusy) folderLibraryNotice=detail::FormatMsg("文件夹转换中：已完成 %zu，剩余 %zu，失败 %zu",folderImported,folderQueue.size(),folderFailed);
                folderActiveSource=importBusy ? next.source : std::string{};
                if(!importBusy) ++folderFailed;
            }
            if(!folderScan.valid() && folderQueue.empty() && !folderImportActive && (folderImported || folderFailed))
                folderLibraryNotice=detail::FormatMsg("文件夹转换完成：成功 %zu，失败 %zu",folderImported,folderFailed);
        }

		bool RefreshMotionLibrary() { return ApplyLibrarySnapshot(ReadLibrarySnapshot(motionsRoot)); }

		void BeginLibraryRefresh()
		{
            BeginFolderLibraryScan();
			if (libraryScan.valid()) return;
			if (importBusy || cameraImportBusy) { libraryNotice = "正在导入，请在完成后刷新"; return; }
			libraryScanGeneration = libraryMutationGeneration;
			const auto root = motionsRoot;
			try
			{
				libraryScan = std::async(std::launch::async, [root] { return ReadLibrarySnapshot(root); });
				libraryNotice = "正在刷新曲库…";
			}
			catch (const std::exception& error) { libraryNotice = "无法启动刷新: " + std::string(error.what()); }
		}

		void PollLibraryRefresh()
		{
			if (!libraryScan.valid() || libraryScan.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
			try
			{
				auto snapshot = libraryScan.get();
				if (libraryScanGeneration == libraryMutationGeneration && !importBusy && !cameraImportBusy)
					ApplyLibrarySnapshot(std::move(snapshot));
				else libraryNotice = "曲库在扫描期间已变化，请重新刷新";
			}
			catch (const std::exception& error) { libraryNotice = "刷新失败，仍显示上次结果: " + std::string(error.what()); }
		}

		void WaitForLibraryRefresh()
		{
			if (libraryScan.valid()) { libraryScan.wait(); libraryScan = {}; }
		}

		bool CanOpenLoadedAudio()
		{
			if (loadedMotionKey.empty() || player.currentMotionDir.empty()) return true;
			if (ReadMotionFileVersion(player.currentMotionDir).files[4] == loadedMotionVersion.files[4]) return true;
			loadedSourceChanged = true;
			libraryNotice = "音乐文件已更新或移除，请先重新加载当前曲目再播放";
			return false;
		}

		bool ReloadCurrentMotion()
		{
			if (importBusy || cameraImportBusy) { libraryNotice = "正在导入，完成后可重新加载"; return false; }
			const auto directory = player.currentMotionDir;
			const auto body = loadedMotionEntry.isGroup ? GroupSource(loadedMotionEntry, primarySourceIndex) : loadedMotionEntry;
			const auto file = FindMotionFile(body.dir.empty() ? directory : body.dir);
			if (file.empty()) { libraryNotice = "重新加载失败：源动作文件已移除"; loadedSourceMissing = true; return false; }
			const auto version = ReadMotionFileVersion(directory);
			MotionClip next;
			CameraTrack nextCamera;
			if (!next.LoadFromFile(file) || !CameraController::ReadTrack(directory, next, nextCamera))
			{
				libraryNotice = "重新加载失败，保留当前版本：" + (nextCamera.error.empty() ? std::string("动作文件无效") : nextCamera.error);
				return false;
			}
			if (version != ReadMotionFileVersion(directory)) { libraryNotice = "文件仍在更新，请稍后重新加载"; return false; }
			if (!RestoreEnsemble()) { libraryNotice = "多角色恢复未确认，无法重新加载"; return false; }
			const float time = player.currentTime;
			const bool preview = player.state == PlaybackState::Stopped || player.state == PlaybackState::Preview;
			player.AdoptLoadedMotion(directory, file, std::move(next), body.dir);
			if (loadedMotionEntry.isGroup) player.timing = body.timing;
			camera.InstallTrack(directory, std::move(nextCamera));
			player.cameraSourceDuration = camera.track.frames.empty() ? 0.0f :
				static_cast<float>(camera.track.frames.size()) / camera.track.fps;
			loadedMotionEntry.timing = player.timing;
			player.Seek(time);
			player.state = preview ? PlaybackState::Preview : PlaybackState::Paused;
			++loadedMotionGeneration;
			loadedMotionVersion = version;
			loadedSourceMissing = loadedSourceChanged = false;
			LoadOverrides(false);
			TryLoadAuxGroundTruth(directory);
			NotifyMotionPlaying(false);
			libraryNotice = "当前曲目已重新加载，保持静止；点击播放继续";
			return true;
		}

		void ClearCurrentMotion()
		{
			if (!RestoreEnsemble()) return;
			player.Stop();
			camera.Release();
			player.clip = MotionClip{};
			player.currentMotionDir.clear();
			player.loadedMotionFile.clear();
			currentMotionIndex = -1;
			loadedMotionKey.clear();
			libraryTempo.Update("");
			loadedMotionEntry = {};
			loadedSourceMissing = loadedSourceChanged = false;
			++loadedMotionGeneration;
			motionOverrides = BoneOverrideSet{};
			LoadOverrides(false);
			NotifyMotionPlaying(false);
		}

		bool SavePlaylist(const std::string& destination = "")
		{
			std::string error;
			const bool ok = playlist.Save(destination.empty() ? playlistPath : destination, error);
			playlistNotice = ok ? "播放列表已保存" : "保存失败: " + error;
			return ok;
		}

		bool DeleteMotionFiles(const std::string& key, bool confirmed = false)
		{
			if (!confirmed) return false;
			for (const auto& follower : ensemble.Followers())
				if (follower.player && follower.motionKey == key)
				{ playlistNotice = "曲目正被多角色使用，请先解除绑定"; return false; }
			if (importBusy || cameraImportBusy) { playlistNotice = "正在导入，完成后可删除曲目"; return false; }
			const int index = FindPlaylistIndex(motions, key);
			if (index < 0) return false;
            if(motions[index].externalFolder) {playlistNotice="外部文件夹中的原文件不会由 Motion 删除";return false;}
			const auto root = MotionPathFromUtf8(motionsRoot);
			const auto source = MotionPathFromUtf8(motions[index].dir);
			if (source.filename() != MotionPathFromUtf8(key).filename() || MotionPathFromUtf8(key).has_parent_path())
			{ playlistNotice = "删除失败：曲目路径与标识不一致"; return false; }
			std::filesystem::path checkedRoot, checkedSource;
			std::string error;
			if (!LibraryDelete::ResolveRoot(root, checkedRoot, error) || !LibraryDelete::ResolveChild(checkedRoot, source, checkedSource, error))
			{ playlistNotice = "删除失败，原文件保留: " + error; return false; }
			// Verify persistence before irreversible work. A later external write or
			// lock can still fail; that must never be reported as a file rollback.
			if (!playlist.Save(playlistPath, error))
			{ playlistNotice = "删除失败，原文件保留；列表无法保存: " + error; return false; }
			const auto current = CurrentMotion() ? CurrentMotion()->name : "";
			const bool deletingLoaded = loadedMotionKey == key ||
				(!player.currentMotionDir.empty() && DataLayout::SamePath(player.currentMotionDir, motions[index].dir));
			if (deletingLoaded)
			{
				if (!RestoreEnsemble()) { playlistNotice = "多角色恢复未确认，无法删除曲目"; return false; }
				player.Stop(); camera.Release(); NotifyMotionPlaying(false);
			}
			bool changed = false;
			if (!LibraryDelete::PermanentlyDelete(root, source, changed, error))
			{
				if (changed)
				{
					if (deletingLoaded) ClearCurrentMotion();
					++libraryMutationGeneration;
					const bool refreshed = RefreshMotionLibrary();
					playlistNotice = std::string("删除未完成，部分文件可能已永久删除；") +
						(refreshed ? "已刷新曲库: " : "曲库刷新失败，请稍后刷新: ") + error;
				}
				else playlistNotice = "删除失败，原文件保留: " + error;
				return false;
			}
			if (deletingLoaded) ClearCurrentMotion();
			motions.erase(motions.begin() + index);
			playlist.Remember(motions);
			libraryVersions.erase(key);
			currentMotionIndex = deletingLoaded ? -1 : FindPlaylistIndex(motions, current);
			++libraryRevision; ++libraryMutationGeneration;
			if (!playlist.Save(playlistPath, error))
				playlistNotice = "曲目目录已永久删除；列表保存失败，请稍后保存: " + error;
			else playlistNotice = "已永久删除曲目目录: " + MotionPathToUtf8(checkedSource);
			return true;
		}

		bool MoveMotion(const std::string& key, int delta)
		{
			const int index = FindPlaylistIndex(motions, key);
			const int target = index + delta;
			if (index < 0 || motions[index].name != key || target < 0 || target >= static_cast<int>(motions.size()))
				return false;
			const std::string current = CurrentMotion() ? CurrentMotion()->name : "";
			std::swap(motions[index], motions[target]);
			++libraryRevision;
			++libraryMutationGeneration;
			playlist.Remember(motions);
			currentMotionIndex = FindPlaylistIndex(motions, current);
			SavePlaylist();
			return true;
		}

		void StartImport(MotionImportRequest request, bool clearCover = false, std::string coverDataUri = {})
		{
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			if (importBusy || cameraImportBusy)
			{
				playlistNotice = "正在导入，请等待完成";
				return;
			}
			++libraryMutationGeneration; // Any in-flight scan predates this import.
			importProgress = {};
			importProgress.active = true;
			importProgress.progress = 0.02f;
			importProgress.stage = "INIT";
			importProgress.statusText = "正在启动原生转换后端...";

			if (!fnStartImport || (!fnPollImport && !fnPollImportProgress))
			{
				importProgress.active = false;
				importProgress.finished = true;
				importProgress.succeeded = false;
				importProgress.statusText = "导入服务未就绪";
				importProgress.errorDetail = "导入服务未就绪";
				playlistNotice = "导入服务未就绪";
				return;
			}

			if (!request.editKey.empty())
			{
				const int idx = FindPlaylistIndex(motions, request.editKey);
				if (idx < 0)
				{
					importProgress.active = false;
					importProgress.finished = true;
					importProgress.succeeded = false;
					importProgress.statusText = "目标曲目不存在";
					importProgress.errorDetail = "未找到待编辑曲目: " + request.editKey;
					playlistNotice = importProgress.errorDetail;
					return;
				}
                if (motions[idx].externalFolder) {
                    importProgress.active=false; importProgress.finished=true; importProgress.succeeded=false;
                    importProgress.statusText="外部文件夹为只读"; importProgress.errorDetail=importProgress.statusText;
                    playlistNotice=importProgress.statusText; return;
                }
				request.editDir = motions[idx].dir;
				// Never replace the files of the track that is playing or paused (crested 9051ce8).
				const bool editingActiveTrack =
					(loadedMotionKey == request.editKey ||
					 (!player.currentMotionDir.empty() && DataLayout::SamePath(player.currentMotionDir, request.editDir))) &&
					(player.state == PlaybackState::Playing || player.state == PlaybackState::Paused);
				if (editingActiveTrack)
				{
					importProgress.active = false;
					importProgress.finished = true;
					importProgress.succeeded = false;
					importProgress.statusText = "当前曲目正在播放";
					importProgress.errorDetail = "当前曲目正在播放，无法替换其资源文件。请停止播放后重试。你的修改尚未丢失。";
					playlistNotice = importProgress.errorDetail;
					return;
				}
				activeImportEditDir = request.editDir;
			}
			else
			{
				activeImportEditDir.clear();
			}

			request.motionsRoot = motionsRoot;
			request.transactionRoot = transactionRoot;
			request.log = logsRoot + "/import.log";
			request.useCsharp = true;
			if (request.useCsharp)
			{
				importProgress.statusText = "正在启动原生转换后端...";
				importProgress.stage = "INIT";
			}
			importBusy = fnStartImport(request, playlistNotice);
			if (importBusy)
			{
				pendingImportCoverClear = clearCover;
				pendingImportCoverDataUri = std::move(coverDataUri);
			}
			if (!importBusy)
			{
				importProgress.active = false;
				importProgress.finished = true;
				importProgress.succeeded = false;
				importProgress.statusText = "启动导入失败";
				importProgress.errorDetail = playlistNotice;
			}
			else
			{
				playlistNotice = request.editDir.empty() ? "正在转换 VMD，完成后将自动加入列表…"
				                                        : "正在更新曲目配置与轨道…";
			}
		}

		void ReloadCamera()
		{
			ReloadCurrentMotion();
			cameraNotice = libraryNotice;
		}

		void StartCameraImport(CameraImportRequest request)
		{
			if (cameraImportBusy || importBusy)
			{
				cameraNotice = "正在导入镜头，请等待完成";
				return;
			}
			if (player.state == PlaybackState::Playing || player.state == PlaybackState::Paused)
			{
				cameraNotice = "请先停止播放，再导入镜头";
				return;
			}
			const int index = FindPlaylistIndex(motions, request.motionKey);
			if (index < 0 || motions[index].name != request.motionKey)
			{
				cameraNotice = "目标曲目已不在列表中";
				return;
			}
            if(motions[index].externalFolder) { cameraNotice="外部文件夹为只读，不能覆盖原镜头";return; }
			if (!fnStartCameraImport || !fnPollCameraImport)
			{
				cameraNotice = "镜头导入服务未就绪";
				return;
			}
			request.motionDirectory = motions[index].dir;
			request.log = logsRoot + "/camera_import.log";
			cameraImportDirectory = request.motionDirectory;
			++libraryMutationGeneration;
			cameraImportBusy = fnStartCameraImport(request, cameraNotice);
			if (cameraImportBusy) cameraNotice = "正在导入镜头，完成后可重新加载当前曲目…";
		}

		void PollCameraImport()
		{
			if (!cameraImportBusy || !fnPollCameraImport) return;
			std::string result;
			const int state = fnPollCameraImport(result);
			if (!state) return;
			cameraImportBusy = false;
			if (state > 0)
			{
				RefreshMotionLibrary();
				if (player.currentMotionDir == cameraImportDirectory) loadedSourceChanged = true;
			}
			cameraNotice = result;
		}

		bool LoadStageLoadSettings()
		{
			stage_load::Settings saved;
			std::string error;
			const auto path = configRoot + "/stage.json";
			std::error_code ec;
			const bool exists = std::filesystem::exists(MotionPathFromUtf8(path), ec);
			const bool loaded = exists && !ec && saved.Load(path, error);
			StageSettings settings = stageManager.settings;
			settings.loadReplacementKey = loaded ? saved.key : "";
			photographySceneMusic.savedMute = loaded ? saved.muteSceneMusic : std::nullopt;
			settings.liveLighting = loaded ? saved.lighting : stage_light::Settings{};
			stageManager.ApplySettings(settings);
			if (ec || (exists && !loaded))
			{
				stageLoadNotice = "舞台设置读取失败，已使用原生背景: " + (ec ? ec.message() : error);
				LogWarn("[GakuMotion][StageLoad] saved settings rejected: " + (ec ? ec.message() : error));
				return false;
			}
			stageLoadNotice = loaded ? "摄影背景选择已载入；下次进入偶像摄影时生效" :
				"将使用原生背景；可预设下次进入偶像摄影时使用的舞台";
			return loaded;
		}

		bool SetStageLoadReplacement(const std::string& key)
		{
			if ((!key.empty() && !stage_load::IsSavedTarget(key)) || configRoot.empty())
			{
				stageLoadNotice = "舞台选择未保存：选项无效或配置目录尚未就绪";
				return false;
			}
			stage_load::Settings saved{key, photographySceneMusic.savedMute, stageManager.settings.liveLighting};
			std::string error;
			if (!saved.Save(configRoot + "/stage.json", error))
			{
				stageLoadNotice = "舞台选择保存失败，保留原有选择: " + error;
				LogWarn("[GakuMotion][StageLoad] cannot save settings: " + error);
				return false;
			}
			StageSettings settings = stageManager.settings;
			settings.loadReplacementKey = key;
			stageManager.ApplySettings(settings);
			stageLoadNotice = key.empty() ? "已记住恢复原生背景；下次进入偶像摄影时生效" :
				"舞台选择已保存；下次进入偶像摄影时生效（跨区域和重启保留）";
			LogInfo("[GakuMotion][StageLoad] saved next Photography key=" + (key.empty() ? std::string("native") : key));
			return true;
		}

		bool SavePhotographySceneMusic(bool muted, std::string& error)
		{
			if (configRoot.empty())
			{
				error = "配置目录尚未就绪";
				return false;
			}
			stage_load::Settings saved{stageManager.GetLoadReplacementKey(), muted, stageManager.settings.liveLighting};
			if (!saved.Save(configRoot + "/stage.json", error)) return false;
			photographySceneMusic.savedMute = muted;
			return true;
		}

		void LoadForearmAxisLock()
		{
			const auto path = configRoot + "/forearm_axis_lock.json";
			std::error_code ec;
			if (!std::filesystem::exists(MotionPathFromUtf8(path), ec) && !ec)
			{
				player.controller.forearmAxisAdjustmentDeg = 45.0f;
				forearmAxisLocked = true;
				forearmAxisNotice = "默认锁定 45°；仅用于当前绑定主角色的 gkclip";
				return;
			}
			jsonlite::Value root; std::string error;
			if (ec || !jsonlite::ParseFile(path, root, error) || root.IntPath("version", 0) != 1)
			{
				player.controller.forearmAxisAdjustmentDeg = 0.0f;
				forearmAxisLocked = false;
				forearmAxisNotice = "前臂校正载入失败，已恢复 0°";
				return;
			}
			const auto* value = root.Find("degrees");
			const auto* locked = root.Find("locked");
			if (!value || !value->IsNumber() || !std::isfinite(value->AsFloat(0)) ||
			    value->AsFloat(0) < -90.0f || value->AsFloat(0) > 90.0f || !locked || !locked->IsBool())
			{
				player.controller.forearmAxisAdjustmentDeg = 0.0f;
				forearmAxisLocked = false;
				forearmAxisNotice = "前臂校正载入失败，已恢复 0°";
				return;
			}
			player.controller.forearmAxisAdjustmentDeg = value->AsFloat(0);
			forearmAxisLocked = locked->AsBool(false);
			forearmAxisNotice = "已载入前臂校正设置";
		}

		bool SaveForearmAxisLock(bool locked)
		{
			const float degrees = player.controller.forearmAxisAdjustmentDeg;
			if (!std::isfinite(degrees) || degrees < -90.0f || degrees > 90.0f || configRoot.empty())
			{ forearmAxisNotice = "保存失败：前臂校正数值或路径无效"; return false; }
			std::error_code ec;
			std::filesystem::create_directories(MotionPathFromUtf8(configRoot), ec);
			if (ec) { forearmAxisNotice = "保存失败：无法创建配置目录"; return false; }
			const auto path = configRoot + "/forearm_axis_lock.json";
			if (std::filesystem::exists(MotionPathFromUtf8(path), ec))
			{
				jsonlite::Value existing; std::string error;
				if (!jsonlite::ParseFile(path, existing, error) || existing.IntPath("version", 0) != 1)
				{ forearmAxisNotice = "保存失败：已有校正文件无效，未覆盖"; return false; }
			}
			if (ec) { forearmAxisNotice = "保存失败：无法检查配置文件"; return false; }
			const auto temp = MotionPathFromUtf8(path + ".tmp"), final = MotionPathFromUtf8(path);
			HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (file == INVALID_HANDLE_VALUE) { forearmAxisNotice = "保存失败：无法创建临时文件"; return false; }
			const std::string content = "{\n  \"version\": 1,\n  \"degrees\": " +
				jsonlite::FormatNumber(degrees, 6) + ",\n  \"locked\": " + (locked ? "true" : "false") + "\n}\n";
			DWORD written = 0;
			const bool wrote = WriteFile(file, content.data(), static_cast<DWORD>(content.size()), &written, nullptr) &&
				written == content.size() && FlushFileBuffers(file);
			CloseHandle(file);
			if (!wrote || !MoveFileExW(temp.c_str(), final.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
			{
				DeleteFileW(temp.c_str());
				forearmAxisNotice = "保存失败：无法写入校正文件";
				return false;
			}
			forearmAxisLocked = locked;
			forearmAxisNotice = locked ? "已锁定并保存前臂校正" : "已解锁；调整后可重新锁定保存";
			return true;
		}

		bool SaveStageLightingSettings(const stage_light::Settings& lighting)
		{
			std::string error;
			stage_load::Settings saved{stageManager.GetLoadReplacementKey(), photographySceneMusic.savedMute, lighting};
			if (configRoot.empty() || !saved.Save(configRoot + "/stage.json", error))
			{
				stageLoadNotice = "灯光设置保存失败，保留原设置: " + error;
				LogWarn("[GakuMotion][StageLight] settings save failed: " + error);
				return false;
			}
			stageLoadNotice = "舞台与灯光设置已保存";
			stageStoppedByTransport = false;
			return true;
		}

		bool LoadStudioSettings()
		{
			studio::Settings loaded;
			std::string error;
			const auto path = configRoot + "/stage_studio.json";
			std::error_code ec;
			const bool exists = std::filesystem::exists(MotionPathFromUtf8(path), ec);
			const bool accepted = exists && !ec && loaded.Load(path, error);
			studioSettings = accepted ? loaded : studio::Settings{};
			++studioRevision;
			if (ec || (exists && !accepted))
			{
				studioLightingNotice = studioVideoNotice = "布光与视频设置读取失败，实验保持关闭: " + (ec ? ec.message() : error);
				LogWarn("[GakuMotion][Studio] saved settings rejected: " + (ec ? ec.message() : error));
				return false;
			}
			studioLightingNotice = studioSettings.lighting.enabled ? "已载入布光预设；等待有效摄影场景应用" : "自定义布光已关闭";
			studioVideoNotice = studioSettings.video.enabled ? "已载入视频设置；等待有效摄影场景应用" : "视频输入已关闭";
			return accepted;
		}

		bool SetStudioSettings(const studio::Settings& settings)
		{
			std::string error;
			if (configRoot.empty() || !settings.Save(configRoot + "/stage_studio.json", error))
			{
				studioLightingNotice = studioVideoNotice = "布光与视频设置保存失败，保留原设置: " +
					(configRoot.empty() ? std::string("配置目录尚未就绪") : error);
				LogWarn("[GakuMotion][Studio] cannot save settings: " + error);
				return false;
			}
			studioSettings = settings;
			++studioRevision;
			studioLightingNotice = settings.lighting.enabled ? "布光预设已保存；将在有效摄影场景应用" : "已保存停用自定义布光；等待恢复结果";
			studioVideoNotice = settings.video.enabled ? "视频设置已保存；将在有效摄影场景应用" : "已保存停用视频输入；等待恢复结果";
			return true;
		}

		bool LoadCameraSettings()
		{
			const auto path = configRoot + "/camera.json";
			if (!std::filesystem::exists(MotionPathFromUtf8(path))) return false;
			RuntimeConfig savedConfig;
			savedConfig.path = path;
			if (!savedConfig.Reload() || !savedConfig.cameraDeclared || !savedConfig.camera.IsValid())
			{
				cameraNotice = "镜头设置载入失败: " + savedConfig.lastError;
				return false;
			}
			camera.settings = savedConfig.camera;
			camera.Publish();
			cameraNotice = "已载入保存的镜头设置";
			return true;
		}

		bool SaveCameraSettings()
		{
			const auto& s = camera.settings;
			if (!s.IsValid())
			{
				cameraNotice = "镜头设置无效，无法保存";
				return false;
			}
			std::error_code ec;
			std::filesystem::create_directories(MotionPathFromUtf8(configRoot), ec);
			if (ec)
			{
				cameraNotice = "镜头设置保存失败: " + ec.message();
				return false;
			}
			const auto path = configRoot + "/camera.json", temporary = path + ".tmp";
			std::ofstream out(MotionPathFromUtf8(temporary), std::ios::binary | std::ios::trunc);
			auto vector = [&](const Vector3& v)
			{
				out << '[' << jsonlite::FormatNumber(v.x, 6) << ", " << jsonlite::FormatNumber(v.y, 6)
					<< ", " << jsonlite::FormatNumber(v.z, 6) << ']';
			};
			auto transform = [&](const char* key, const CameraModeTransform& t)
			{
				out << ",\n    \"" << key << "\": {\"pos\": ["
					<< jsonlite::FormatNumber(t.position.x, 6) << ", "
					<< jsonlite::FormatNumber(t.position.y, 6) << ", "
					<< jsonlite::FormatNumber(t.position.z, 6) << "], \"rot\": ["
					<< jsonlite::FormatNumber(t.rotation.x, 6) << ", "
					<< jsonlite::FormatNumber(t.rotation.y, 6) << ", "
					<< jsonlite::FormatNumber(t.rotation.z, 6) << "]}";
			};
			out << "{\n  \"camera\": {\n    \"enabled\": " << (s.enabled ? "true" : "false")
				<< ",\n    \"mode\": " << static_cast<int>(s.mode)
				<< ",\n    \"follow_behavior\": " << static_cast<int>(s.followBehavior)
				<< ",\n    \"follow_target\": \"" << CameraFollowTargetName(s.followTarget) << '"'
				<< ",\n    \"follow_slot_index\": " << s.followSlotIndex
				<< ",\n    \"studio_focus_mode\": " << static_cast<int>(s.studioFocusMode)
				<< ",\n    \"studio_focus_distance\": " << jsonlite::FormatNumber(s.studioFocusDistance, 6)
				<< ",\n    \"follow_actor\": " << (s.followActor ? "true" : "false")
				<< ",\n    \"follow_placement_yaw\": " << (s.followPlacementYaw ? "true" : "false")
				<< ",\n    \"limit_to_scene\": " << (s.limitToScene ? "true" : "false") << ",\n    \"bounds_min\": ";
			vector(s.boundsMin);
			out << ",\n    \"bounds_max\": ";
			vector(s.boundsMax);
			out << ",\n    \"follow_offset\": ";
			vector(s.followOffset);
			out << ",\n    \"target_offset\": ";
			vector(s.targetOffset);
			out << ",\n    \"vmd_offset\": ";
			vector(s.vmdOffset);
			out << ",\n    \"follow_factor\": ";
			vector(s.followFactor);
			out << ",\n    \"follow_rate\": ";
			vector(s.followRate);
			out << ",\n    \"follow_fov\": " << jsonlite::FormatNumber(s.followFov, 6)
				<< ",\n    \"follow_group_center\": " << (s.followGroupCenter ? "true" : "false")
				<< ",\n    \"vmd_scale_around_actor\": " << (s.vmdScaleAroundActor ? "true" : "false")
				<< ",\n    \"vmd_range_scale\": " << jsonlite::FormatNumber(s.vmdRangeScale, 6)
				<< ",\n    \"actor_shadow_experiment_mode\": " << s.actorShadowExperimentMode
				<< ",\n    \"use_per_mode_transforms\": " << (s.usePerModeTransforms ? "true" : "false");
			transform("transform_track", s.transformTrack);
			transform("transform_follow_move", s.transformFollowMove);
			transform("transform_look_at", s.transformLookAt);
			out << "\n  }\n}\n";
			out.close();
			if (!out)
			{
				cameraNotice = "镜头设置保存失败：无法写入文件";
				return false;
			}
			std::filesystem::copy_file(MotionPathFromUtf8(temporary), MotionPathFromUtf8(path), std::filesystem::copy_options::overwrite_existing, ec);
			if (ec)
			{
				cameraNotice = "镜头设置保存失败: " + ec.message();
				return false;
			}
			std::filesystem::remove(MotionPathFromUtf8(temporary), ec);
			cameraNotice = "镜头设置已保存，下次启动自动载入";
			return true;
		}

		void ResetSoleObservation()
		{
			solePitchSnapshotPending = false;
			experimentalSolePitchSettings.experimentalSolePitchCorrection = false;
			experimentalSolePitchSnapshot = {};
			experimentalSolePitchConsumedSerial = 0;
			experimentalSolePitchConsumedActor = nullptr;
			soleSnapshot = {};
			soleObservedActor = nullptr;
			++soleCalibrationGeneration;
			// A saved shape remains a draft when the actor/scene changes. Neither the
			// costume identity nor the physical floor is inferred from actor pivot.
			soleSettings.shoeCalibrated = false;
			soleSettings.planeCalibrated = false;
		}

		// A request is fulfilled only by fresh original Foot writes and current
		// target measurements in this callback. GUI rendering never reads Unity.
		void WriteRequestedSolePitchSnapshot(void* actor)
		{
			if (!solePitchSnapshotPending || configRoot.empty() || !actor ||
				player.state == PlaybackState::Stopped || soleSnapshot.actor != actor ||
				!soleSnapshot.available || soleSnapshot.clipTime != player.currentTime)
				return;
			auto& controller = player.controller;
			const auto& stamp = controller.footPoseWriteStamp;
			if (!controller.CanDriveActor(actor) || stamp.actor != actor || (stamp.mask & 3u) != 3u ||
				!stamp.transforms[0] || !stamp.transforms[1] || !controller.fnGetWorldPosition ||
				!controller.fnGetWorldRotation)
				return;
			if (experimentalSolePitchSettings.experimentalSolePitchCorrection &&
				(experimentalSolePitchSnapshot.actor != actor || experimentalSolePitchSnapshot.poseSerial != stamp.
					serial ||
					experimentalSolePitchSnapshot.clipTime != player.currentTime))
				return;
			std::array<SoleFootMeasurement, 2> after;
			for (int side = 0; side < 2; ++side)
			{
				auto pose = soleSnapshot.feet[side].pose;
				float p[3]{}, q[4]{};
				controller.fnGetWorldPosition(stamp.transforms[side], p);
				controller.fnGetWorldRotation(stamp.transforms[side], q);
				pose.ankle = {p[0], p[1], p[2]};
				pose.footRotation = {q[0], q[1], q[2], q[3]};
				after[side] = MeasureSole(pose, soleSettings, side);
				if (!after[side].valid) return;
			}
			auto number = [](double v) { return std::isfinite(v) ? jsonlite::FormatNumber(v, 9) : "null"; };
			auto boolean = [](bool v) { return v ? "true" : "false"; };
			auto vector = [&](const Vector3& v)
			{
				return "[" + number(v.x) + "," + number(v.y) + "," + number(v.z) + "]";
			};
			auto rotation = [&](const Quaternion& q)
			{
				return "[" + number(q.x) + "," + number(q.y) + "," + number(q.z) + "," + number(q.w) + "]";
			};
			auto measurement = [&](const SoleFootMeasurement& foot)
			{
				std::string out = "{\"valid\":" + std::string(boolean(foot.valid)) + ",\"minimum_distance_m\":" +
					number(foot.minimumDistanceM) + ",\"maximum_penetration_m\":" + number(foot.maximumPenetrationM) +
					",\"ankle_world_m\":" + vector(foot.pose.ankle) + ",\"foot_world_quaternion_xyzw\":" + rotation(
						foot.pose.footRotation) +
					",\"proxy_corner_world_m\":[";
				for (int patch = 0; patch < 2; ++patch)
					for (int corner = 0; corner < 4; ++corner)
					{
						if (patch || corner) out += ",";
						out += vector(foot.patches[patch].corners[corner].world);
					}
				return out + "]}";
			};
			char actorId[40]{};
			std::snprintf(actorId, sizeof(actorId), "%p", actor);
			std::string content = "{\"schema_version\":1,\"command_seq\":" + std::to_string(solePitchSnapshotCommandSeq)
				+
				",\"actor_identity\":\"" + actorId + "\",\"state\":\"" + PlaybackStateName(player.state) +
				"\",\"motion\":\"" + jsonlite::EscapeString(CurrentMotion() ? CurrentMotion()->name : "") +
				"\",\"motion_name\":\"" + jsonlite::EscapeString(CurrentMotion() ? CurrentMotion()->name : "") +
				"\",\"motion_dir\":\"" + jsonlite::EscapeString(player.currentMotionDir) +
				"\",\"clip_time_s\":" + number(player.currentTime) + ",\"pose_serial\":" + std::to_string(stamp.serial)
				+
				",\"initial_position_offset_m\":" + vector(controller.initialPositionOffset) +
				",\"plane_normal\":" + vector(soleSettings.planeNormal) + ",\"plane_offset_m\":" + number(
					soleSettings.planeOffsetM) +
				",\"plane_calibrated\":" + boolean(soleSettings.planeCalibrated) +
				",\"use_boot_proxy\":" + boolean(soleSettings.useBootProxy) +
				",\"experimental_enabled\":" + boolean(experimentalSolePitchSettings.experimentalSolePitchCorrection) +
				",\"use_mesh_envelope\":" + boolean(experimentalSolePitchSettings.useMeshEnvelope) +
				",\"max_pitch_degrees\":" + number(experimentalSolePitchSettings.maxPitchDegrees) + ",\"feet\":[";
			for (int side = 0; side < 2; ++side)
			{
				if (side) content += ",";
				const auto& trace = experimentalSolePitchSnapshot.feet[side];
				content += "{\"side\":\"" + std::string(side ? "right" : "left") + "\",\"before\":" + measurement(
						soleSnapshot.feet[side]) +
					",\"after\":" + measurement(after[side]) + ",\"solver_valid\":" + boolean(trace.solution.valid) +
					",\"fresh_pose\":" + boolean(trace.freshPose) + ",\"pitch_degrees\":" + number(
						trace.solution.pitchDegrees) +
					",\"applied\":" + boolean(trace.applied) + ",\"setter_readback_matches\":" + boolean(
						trace.setterReadbackMatches) +
					",\"solver_used_mesh_envelope\":" + boolean(trace.solution.usedMeshEnvelope) +
					",\"envelope_readback_valid\":" + boolean(trace.measuredAfterValid) +
					",\"envelope_after_minimum_distance_m\":" + (trace.measuredAfterValid
						                                             ? number(trace.measuredAfterMinimumDistanceM)
						                                             : "null") +
					",\"status\":\"" + jsonlite::EscapeString(trace.status ? trace.status : "off") + "\"}";
			}
			content += "]}\n";
			std::error_code ec;
			std::filesystem::create_directories(MotionPathFromUtf8(diagnosticsRoot), ec);
			if (ec) return;
			const auto path = diagnosticsRoot + "/sole_pitch_snapshot.json", temporary = path + ".tmp";
			{
				std::ofstream out(MotionPathFromUtf8(temporary), std::ios::binary | std::ios::trunc);
				out << content;
				out.flush();
				if (!out) return;
			}
			std::filesystem::copy_file(MotionPathFromUtf8(temporary), MotionPathFromUtf8(path), std::filesystem::copy_options::overwrite_existing, ec);
			if (ec) return;
			std::filesystem::remove(MotionPathFromUtf8(temporary), ec);
			solePitchSnapshotPending = false;
			LogInfo("[GakuMotion][SolePitchCheck] snapshot saved seq=" + std::to_string(solePitchSnapshotCommandSeq));
		}

		void ObserveSoles(void* actor)
		{
			if (!soleSettings.enabled)
			{
				soleSnapshot = {};
				return;
			}
			auto& controller = player.controller;
			if (!actor || !controller.CanDriveActor(actor))
			{
				if (actor == soleObservedActor) soleSnapshot = {};
				return;
			}
			void* selected = controller.targetActor;
			if (!selected) selected = sceneActors.empty() ? actor : sceneActors.front();
			if (actor != selected) return;
			if (soleObservedActor && soleObservedActor != actor) ResetSoleObservation();
			soleObservedActor = actor;
			soleSnapshot = {};
			soleSnapshot.actor = actor;
			soleSnapshot.clipTime = player.currentTime;
			if (!controller.fnGetBoneTransform || !controller.fnGetWorldPosition || !controller.fnGetWorldRotation)
				return;
			const int hids[2][4] = {{1, 3, 5, 19}, {2, 4, 6, 20}};
			for (int side = 0; side < 2; ++side)
			{
				SoleFootPose pose;
				Vector3* positions[] = {&pose.hip, &pose.knee, &pose.ankle, &pose.toe};
				bool valid = true;
				for (int i = 0; i < 4; ++i)
				{
					void* transform = controller.fnGetBoneTransform(actor, hids[side][i]);
					if (!transform)
					{
						valid = false;
						break;
					}
					float p[3]{};
					controller.fnGetWorldPosition(transform, p);
					*positions[i] = {p[0], p[1], p[2]};
					if (i == 2)
					{
						float q[4]{};
						controller.fnGetWorldRotation(transform, q);
						pose.footRotation = {q[0], q[1], q[2], q[3]};
					}
				}
				pose.valid = valid;
				soleSnapshot.feet[side] = MeasureSole(pose, soleSettings, side);
			}
			soleSnapshot.available = soleSnapshot.feet[0].valid && soleSnapshot.feet[1].valid;
			soleSnapshot.calibrated = soleSnapshot.available && soleSettings.planeCalibrated && soleSettings.
				shoeCalibrated;
		}

		void ApplyExperimentalSolePitch(void* actor)
		{
			if (!experimentalSolePitchSettings.experimentalSolePitchCorrection)
			{
				experimentalSolePitchSnapshot = {};
				return;
			}
			auto& controller = player.controller;
			if (soleSnapshot.actor != actor) return; // Other actors never replace target telemetry.
			const auto& stamp = controller.footPoseWriteStamp;
			if (stamp.actor == actor && stamp.mask && experimentalSolePitchConsumedSerial == stamp.serial &&
				experimentalSolePitchConsumedActor == actor)
				return;
			if (stamp.actor == actor && stamp.mask)
			{
				experimentalSolePitchConsumedSerial = stamp.serial;
				experimentalSolePitchConsumedActor = actor;
			}
			experimentalSolePitchSnapshot = {};
			experimentalSolePitchSnapshot.actor = actor;
			experimentalSolePitchSnapshot.clipTime = player.currentTime;
			experimentalSolePitchSnapshot.poseSerial = stamp.serial;
			const auto binding = controller.bindings.find(actor);
			if (footGroundingSettings.enabled && binding != controller.bindings.end())
			{
				const auto& sample = binding->second.footGrounding.sample;
				if (sample.sampled && (sample.feet[0].valid || sample.feet[1].valid))
				{
					for (auto& trace : experimentalSolePitchSnapshot.feet) trace.status = "VMD 接地 IK 已接管";
					return;
				}
			}
			for (int side = 0; side < 2; ++side)
			{
				auto& trace = experimentalSolePitchSnapshot.feet[side];
				trace.status = "等待本回调原动作 Foot 写入";
				if (player.state == PlaybackState::Stopped || !actor || !controller.CanDriveActor(actor) ||
					stamp.actor != actor || !(stamp.mask & (1U << side)) || !stamp.transforms[side])
					continue;
				trace.freshPose = true;
				if (!controller.fnGetLocalRotation || !controller.fnSetLocalRotation || !controller.fnGetWorldRotation)
				{
					trace.status = "Foot rotation API 不可用";
					continue;
				}
				const auto& original = soleSnapshot.feet[side];
				trace.solution = sole_pitch::Solve(original.pose, soleSettings, side, experimentalSolePitchSettings);
				if (!trace.solution.valid)
				{
					trace.status = "代理 / 已校准水平地面 / 姿态条件不满足";
					continue;
				}
				trace.after = original;
				trace.measuredAfterMinimumDistanceM = trace.solution.beforeMinimumDistanceM;
				trace.measuredAfterValid = true;
				if (!trace.solution.actionable)
				{
					trace.status = trace.solution.fullyCleared ? "无需修正" : "角限内纯 pitch 无法改善";
					continue;
				}
				float local[4]{};
				controller.fnGetLocalRotation(stamp.transforms[side], local);
				const Quaternion base(local[0], local[1], local[2], local[3]);
				if (!sole::ValidRotation(base))
				{
					trace.status = "原动作 Foot local rotation 无效";
					continue;
				}
				const Quaternion output = (base.Normalized() * trace.solution.localDelta).Normalized();
				controller.fnSetLocalRotation(stamp.transforms[side], output.x, output.y, output.z, output.w);
				trace.applied = true;
				float readback[4]{}, world[4]{};
				controller.fnGetLocalRotation(stamp.transforms[side], readback);
				controller.fnGetWorldRotation(stamp.transforms[side], world);
				const Quaternion read(readback[0], readback[1], readback[2], readback[3]);
				auto sameRotation = [](const Quaternion& a, const Quaternion& b)
				{
					const auto q = a.Normalized(), p = b.Normalized();
					const float minus = (q.x - p.x) * (q.x - p.x) + (q.y - p.y) * (q.y - p.y) + (q.z - p.z) * (q.z - p.
						z) + (q.w - p.w) * (q.w - p.w);
					const float plus = (q.x + p.x) * (q.x + p.x) + (q.y + p.y) * (q.y + p.y) + (q.z + p.z) * (q.z + p.z)
						+ (q.w + p.w) * (q.w + p.w);
					return (std::min)(minus, plus) < 1e-10f;
				};
				const Quaternion worldRead(world[0], world[1], world[2], world[3]);
				trace.setterReadbackMatches = sole::ValidRotation(read) && sameRotation(read, output) &&
					sole::ValidRotation(worldRead) && sameRotation(worldRead, trace.solution.correctedWorldRotation);
				auto correctedPose = original.pose;
				correctedPose.footRotation = {world[0], world[1], world[2], world[3]};
				trace.after = MeasureSole(correctedPose, soleSettings, side);
				trace.measuredAfterMinimumDistanceM = sole_pitch::MinimumDistance(
					correctedPose, soleSettings, side, experimentalSolePitchSettings);
				trace.measuredAfterValid = trace.measuredAfterMinimumDistanceM != -(std::numeric_limits<float>::max)();
				trace.status = trace.setterReadbackMatches && trace.after.valid ? "已施加实验 pitch" : "已尝试 setter，读回条件未满足";
			}
		}

		bool LoadSoleSettings()
		{
			const auto path = configRoot + "/sole_measurement.json";
			if (!std::filesystem::exists(MotionPathFromUtf8(path))) return false;
			jsonlite::Value root;
			std::string error;
			SoleMeasurementSettings next;
			if (!jsonlite::ParseFile(path, root, error) || !ParseSoleSettings(root, next, error))
			{
				soleNotice = "鞋底测量载入失败: " + error;
				return false;
			}
			// World floor and costume must be confirmed in this session; saved point
			// vectors are retained, but previous calibration is not scene detection.
			next.planeCalibrated = false;
			next.shoeCalibrated = false;
			SetSoleSettings(next);
			soleNotice = next.useBootProxy ? "已载入培育靴粗略代理；请核对本场景地面和代理范围" : "已载入代理点；请重新确认本场景地面和靴子";
			return true;
		}

		bool SaveSoleSettings()
		{
			const auto content = SerializeSoleSettings(soleSettings);
			if (content.empty())
			{
				soleNotice = "鞋底测量设置无效，无法保存";
				return false;
			}
			std::error_code ec;
			std::filesystem::create_directories(MotionPathFromUtf8(configRoot), ec);
			if (ec)
			{
				soleNotice = "鞋底测量保存失败: " + ec.message();
				return false;
			}
			const auto path = configRoot + "/sole_measurement.json", temporary = path + ".tmp";
			std::ofstream out(MotionPathFromUtf8(temporary), std::ios::binary | std::ios::trunc);
			out << content;
			out.close();
			if (!out)
			{
				soleNotice = "鞋底测量保存失败：无法写入文件";
				return false;
			}
			std::filesystem::copy_file(MotionPathFromUtf8(temporary), MotionPathFromUtf8(path), std::filesystem::copy_options::overwrite_existing, ec);
			if (ec)
			{
				soleNotice = "鞋底测量保存失败: " + ec.message();
				return false;
			}
			std::filesystem::remove(MotionPathFromUtf8(temporary), ec);
			soleNotice = "鞋底测量设置已保存";
			return true;
		}

		bool ReadExternalStageStrengths(float& savedGrade, float& savedAmbient) const
		{
			jsonlite::Value root;
			std::string error;
			if (!jsonlite::ParseFile(configRoot + "/external_stage_strengths.json", root, error) ||
				root.IntPath("version", 0) != 1) return false;
			const auto* grade = root.Find("gradeStrength");
			const auto* ambient = root.Find("actorAmbientStrength");
			if (!grade || !grade->IsNumber() || !ambient || !ambient->IsNumber()) return false;
			const float gradeValue = grade->AsFloat(-1.0f), ambientValue = ambient->AsFloat(-1.0f);
			if (!std::isfinite(gradeValue) || gradeValue < 0 || gradeValue > 2 ||
				!std::isfinite(ambientValue) || ambientValue < 0 || ambientValue > 2) return false;
			savedGrade = gradeValue;
			savedAmbient = ambientValue;
			return true;
		}

		bool LoadExternalStageStrengths()
		{
			float grade = 1, ambient = 1;
			if (!ReadExternalStageStrengths(grade, ambient)) return false;
			externalStageGradeStrength.store(grade);
			externalStageActorAmbientStrength.store(ambient);
			return true;
		}

		bool SaveExternalStageStrengths(bool saveGrade = true, bool saveAmbient = true) const
		{
			float grade = 1, ambient = 1;
			if (!saveGrade || !saveAmbient) ReadExternalStageStrengths(grade, ambient);
			if (saveGrade) grade = externalStageGradeStrength.load();
			if (saveAmbient) ambient = externalStageActorAmbientStrength.load();
			if (!std::isfinite(grade) || grade < 0 || grade > 2 ||
				!std::isfinite(ambient) || ambient < 0 || ambient > 2) return false;
			std::error_code ec;
			std::filesystem::create_directories(MotionPathFromUtf8(configRoot), ec);
			if (ec) return false;
			const auto path = MotionPathFromUtf8(configRoot + "/external_stage_strengths.json");
			const auto temp = MotionPathFromUtf8(configRoot + "/external_stage_strengths.json.tmp");
			std::ofstream out(temp, std::ios::binary | std::ios::trunc);
			out << "{\n  \"version\": 1,\n  \"gradeStrength\": " << jsonlite::FormatNumber(grade, 6)
				<< ",\n  \"actorAmbientStrength\": " << jsonlite::FormatNumber(ambient, 6) << "\n}\n";
			out.close();
			if (out) {
#ifdef _WIN32
				if (MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
#else
				std::filesystem::rename(temp, path, ec);
				if (!ec) return true;
#endif
			}
			std::filesystem::remove(temp, ec);
			return false;
		}

		bool LoadMusicVolume()
		{
			const auto path = configRoot + "/music_volume.json";
			std::error_code ec;
			if (!std::filesystem::exists(MotionPathFromUtf8(path), ec)) return false;
			jsonlite::Value root;
			std::string error;
			if (!jsonlite::ParseFile(path, root, error) || root.IntPath("version", 0) != 1)
			{ musicVolumeNotice = "音乐音量载入失败：配置无效"; return false; }
			const auto* value = root.Find("volume");
			if (!value || !value->IsNumber()) { musicVolumeNotice = "音乐音量载入失败：配置无效"; return false; }
			const float volume = value->AsFloat(-1.0f);
			if (!std::isfinite(volume) || volume < 0.0f || volume > 1.0f)
			{ musicVolumeNotice = "音乐音量载入失败：数值应在 0 到 1 之间"; return false; }
			if (!player.SetMusicVolume(volume)) { musicVolumeNotice = "音乐音量暂不可调"; return false; }
			musicVolumeNotice.clear();
			return true;
		}

		bool SaveMusicVolume()
		{
			const float volume = player.musicVolume;
			if (!std::isfinite(volume) || volume < 0.0f || volume > 1.0f)
			{ musicVolumeNotice = "音乐音量保存失败：数值无效"; return false; }
			std::error_code ec;
			std::filesystem::create_directories(MotionPathFromUtf8(configRoot), ec);
			if (ec) { musicVolumeNotice = "音乐音量保存失败: " + ec.message(); return false; }
			const auto path = configRoot + "/music_volume.json", temporary = path + ".tmp";
			std::ofstream out(MotionPathFromUtf8(temporary), std::ios::binary | std::ios::trunc);
			out << "{\n  \"version\": 1,\n  \"volume\": " << jsonlite::FormatNumber(volume, 6) << "\n}\n";
			out.close();
			if (!out) { musicVolumeNotice = "音乐音量保存失败：无法写入文件"; return false; }
			std::filesystem::copy_file(MotionPathFromUtf8(temporary), MotionPathFromUtf8(path),
			                           std::filesystem::copy_options::overwrite_existing, ec);
			if (ec) { musicVolumeNotice = "音乐音量保存失败: " + ec.message(); return false; }
			std::filesystem::remove(MotionPathFromUtf8(temporary), ec);
			return true;
		}

		FacialWeights defaultFacialWeights;
		std::map<std::string, FacialWeights> facialWeightsByCharacter;

		FacialWeights SavedFacialWeights(const std::string& character) const
		{
			const auto found = facialWeightsByCharacter.find(character);
			return found == facialWeightsByCharacter.end() ? defaultFacialWeights : found->second;
		}

		static bool ReadFacialWeightObject(const jsonlite::Value& object, FacialWeights& weights)
		{
			if (!object.IsObject()) return false;
			for (const auto& [key, target] : {std::pair{"overall", &weights.overall},
				{"brow", &weights.brow}, {"eye", &weights.eye}, {"mouth", &weights.mouth}})
			{
				const auto* value = object.Find(key);
				if (!value || !value->IsNumber()) return false;
				const float number = value->AsFloat(-1.0f);
				if (!std::isfinite(number) || number < 0.0f || number > 2.0f) return false;
				*target = number;
			}
			return true;
		}

		bool LoadFacialWeights()
		{
			const auto path = configRoot + "/facial_weights.json";
			std::error_code ec;
			if (!std::filesystem::exists(MotionPathFromUtf8(path), ec)) return false;
			jsonlite::Value root;
			std::string error;
			FacialWeights global;
			std::map<std::string, FacialWeights> characters;
			if (!jsonlite::ParseFile(path, root, error) || root.IntPath("version", 0) != 1 ||
				!ReadFacialWeightObject(root, global))
			{
				facialWeightsNotice = "表情幅度载入失败：配置无效";
				return false;
			}
			if (const auto* byCharacter = root.Find("by_character"))
			{
				if (!byCharacter->IsObject()) return false;
				for (const auto& [character, value] : byCharacter->objectMembers)
				{
					FacialWeights weights;
					if (!character.empty() && ReadFacialWeightObject(value, weights))
						characters.emplace(character, weights);
				}
			}
			defaultFacialWeights = global;
			facialWeightsByCharacter = std::move(characters);
			const auto* actor = sceneActorRegistry.Find(player.controller.targetActor);
			player.controller.facialWeights = actor ? SavedFacialWeights(actor->character) : defaultFacialWeights;
			facialWeightsNotice = "已载入保存的表情幅度";
			return true;
		}

		bool SaveFacialWeights(int slot = 0)
		{
			const auto* track = TrackForSlot(slot);
			if (!track || configRoot.empty()) return false;
			const auto& weights = track->controller.facialWeights;
			for (float value : {weights.overall, weights.brow, weights.eye, weights.mouth})
				if (!std::isfinite(value) || value < 0.0f || value > 2.0f) return false;
			const auto* actor = sceneActorRegistry.Find(track->controller.targetActor);
			if (slot > 0 && (!actor || actor->character.empty())) return false;

			auto nextDefault = defaultFacialWeights;
			auto nextCharacters = facialWeightsByCharacter;
			if (actor && !actor->character.empty()) nextCharacters[actor->character] = weights;
			else nextDefault = weights;
			const auto fields = [](const FacialWeights& w) {
				return "\"overall\":" + jsonlite::FormatNumber(w.overall, 6) + ",\"brow\":" + jsonlite::FormatNumber(w.brow, 6) +
					",\"eye\":" + jsonlite::FormatNumber(w.eye, 6) + ",\"mouth\":" + jsonlite::FormatNumber(w.mouth, 6);
			};
			std::string data = "{\"version\":1," + fields(nextDefault) + ",\"by_character\":{";
			bool comma = false;
			for (const auto& [character, value] : nextCharacters)
			{
				if (comma) data += ',';
				data += "\n\"" + jsonlite::EscapeString(character) + "\":{" + fields(value) + "}";
				comma = true;
			}
			data += "}}\n";
			std::string error;
			if (!WriteTrackInfoJsonAtomically(MotionPathFromUtf8(configRoot + "/facial_weights.json"), data, error))
			{
				facialWeightsNotice = "表情幅度保存失败：" + error;
				return false;
			}
			defaultFacialWeights = nextDefault;
			facialWeightsByCharacter = std::move(nextCharacters);
			facialWeightsNotice = "表情幅度已保存";
			return true;
		}

		bool LoadInitialPosition()
		{
			std::error_code ec;
			if (!std::filesystem::exists(MotionPathFromUtf8(initialPositionPath), ec)) return false;
			jsonlite::Value root;
			std::string error;
			if (!jsonlite::ParseFile(initialPositionPath, root, error))
			{
				initialPositionNotice = "初始位置载入失败: " + error;
				return false;
			}
			const auto* values = root.Find("offset_m");
			const auto* yawValue = root.Find("yaw_degrees");
			if (!yawValue) yawValue = root.Find("yaw_deg");
			if (root.IntPath("version", 0) != 1 || root.StringPath("space", "") != "world" ||
				!values || !values->IsArray() || values->Size() != 3 ||
				!values->At(0)->IsNumber() || !values->At(1)->IsNumber() || !values->At(2)->IsNumber() ||
				(yawValue && !yawValue->IsNumber()))
			{
				initialPositionNotice = "初始站位文件无效：需要三个坐标和可选朝向数值";
				return false;
			}
			const Vector3 offset(values->At(0)->AsFloat(0), values->At(1)->AsFloat(0), values->At(2)->AsFloat(0));
			const float yaw = yawValue ? yawValue->AsFloat(0) : 0.0f;
			if (!std::isfinite(offset.x) || !std::isfinite(offset.y) || !std::isfinite(offset.z) || !std::isfinite(yaw))
			{
				initialPositionNotice = "初始站位文件无效：坐标和朝向必须为有限数值";
				return false;
			}
			player.controller.SetInitialPositionOffset(offset);
			player.controller.SetInitialYawDegrees(yaw);
			RememberCurrentPlacement();
			initialPositionNotice = "已载入保存的初始位置";
			return true;
		}

		bool SaveInitialPosition()
		{
			const auto offset = player.controller.initialPositionOffset;
			if (!std::isfinite(offset.x) || !std::isfinite(offset.y) || !std::isfinite(offset.z) ||
			    !std::isfinite(player.controller.initialYawDegrees))
			{
				initialPositionNotice = "初始位置保存失败：坐标必须为有限数值";
				return false;
			}
			std::error_code ec;
			std::filesystem::create_directories(MotionPathFromUtf8(configRoot), ec);
			if (ec)
			{
				initialPositionNotice = "初始位置保存失败: " + ec.message();
				return false;
			}
			const auto temporary = initialPositionPath + ".tmp";
			std::ofstream out(MotionPathFromUtf8(temporary), std::ios::binary | std::ios::trunc);
			out << "{\n  \"version\": 1,\n  \"space\": \"world\",\n  \"offset_m\": ["
				<< jsonlite::FormatNumber(offset.x, 6) << ", " << jsonlite::FormatNumber(offset.y, 6) << ", "
				<< jsonlite::FormatNumber(offset.z, 6) << "],\n  \"yaw_degrees\": "
				<< jsonlite::FormatNumber(player.controller.initialYawDegrees, 6) << "\n}\n";
			out.close();
			if (!out)
			{
				initialPositionNotice = "初始位置保存失败：无法写入文件";
				return false;
			}
			std::filesystem::copy_file(MotionPathFromUtf8(temporary), MotionPathFromUtf8(initialPositionPath),
			                           std::filesystem::copy_options::overwrite_existing, ec);
			if (ec)
			{
				initialPositionNotice = "初始位置保存失败: " + ec.message();
				return false;
			}
			std::filesystem::remove(MotionPathFromUtf8(temporary), ec);
			initialPositionNotice = "初始位置已保存，下次启动自动载入";
			return true;
		}

		// 曲目目录若携带 aux_replay.json（官方实机录制的辅助骨逐帧局部四元数）则挂载为真值源。
		// 文件不存在属正常情况，不报错、不刷日志噪音。
		void TryLoadAuxGroundTruth(const std::string& motionDirectory)
		{
			std::error_code ec;
			const std::string auxPath = motionDirectory + "/aux_replay.json";
			if (!std::filesystem::exists(MotionPathFromUtf8(auxPath), ec) || ec) return;
			player.controller.LoadAuxGroundTruth(auxPath);
		}

        void AutoAssignEnsemble()
        {
            const auto previousState = player.state;
            const bool restoreProgress = previousState == PlaybackState::Playing || previousState == PlaybackState::Paused;
            const float previousTime = player.currentTime;
            if (ensembleRestoreUnconfirmed || ensemble.RestoreUnconfirmed()) {
                ensembleNotice = "自动分配失败：请先清理残留槽位或重新进入摄影"; return;
            }
            if (!player.controller.targetActor || !sceneActorRegistry.Find(player.controller.targetActor)) {
                ensembleNotice = "自动分配失败：请先选择场上主角色"; return;
            }
            const auto ordered = MatchSortedMotions(motions, currentMotionIndex);
            if (ordered.empty()) { ensembleNotice = "自动分配失败：当前动作没有可用的原始 VMD 路径"; return; }
            if (!PrepareInjection()) { ensembleNotice = "自动分配失败：当前场景尚未就绪"; return; }

            // Prepare each follower before stopping so unreadable clips leave
            // the currently playing formation intact.
            std::vector<uint64_t> actors;
            std::vector<EnsembleRuntime::Follower> prepared;
            for (const auto& actor : sceneActorRegistry.Entries()) {
                if (actor.actor == player.controller.targetActor) continue;
                if (actors.size() >= 63) break;
                actors.push_back(actor.token);
                if (actors.size() >= ordered.size()) continue;
                const auto& motion = motions[ordered[actors.size()]];
                if (!ensemble.PrepareFollower(prepared.emplace_back(), actor.token, actor.actor, motion,
                    0.0f, player, globalOverrides, masterOverridesEnabled)) {
                    ensembleNotice = "自动分配失败：无法载入 " + motion.name; return;
                }
            }
            if (currentMotionIndex != ordered.front()) {
                MotionPlayer candidate;
                if (!candidate.LoadMotion(motions[ordered.front()].dir)) {
                    ensembleNotice = "自动分配失败：首个动作无法载入"; return;
                }
            }
            if (restoreProgress) player.Pause();
            if (!ensemble.ClearAll(sceneActorRegistry)) {
                ensembleRestoreUnconfirmed = true;
                NotifyMotionPlaying(false);
                ensembleNotice = "自动分配失败：角色状态未能安全恢复"; return;
            }
            if (restoreProgress) {
                player.Stop();
                NotifyMotionPlaying(false);
            }
            if (currentMotionIndex != ordered.front() && !SelectMotionByIndex(ordered.front(), false, true)) {
                ensembleNotice = "自动分配失败：首个动作无法载入"; return;
            }
            ensemble.EnsureSlots(actors.size());
            for (size_t i = 0; i < prepared.size(); ++i)
                ensemble.InstallFollower(i, std::move(prepared[i]));
            ensembleAutoActors = std::move(actors);
            ensembleAutoEpoch = sceneActorRegistry.Epoch();
            ++ensembleAutoGeneration;
            ++injectionSession;
            ensembleAutoAlignPending = !prepared.empty();
            ensembleAutoAlignSession = injectionSession;
            ensembleAutoAlignEpoch = sceneActorRegistry.Epoch();

            ensembleNotice = detail::FormatMsg("已按名称顺序分配：主角色 1 个，附加角色 %zu 个；不足的角色留空", prepared.size());
            if (restoreProgress) {
                player.Seek(previousTime);
                if (previousState == PlaybackState::Paused) player.state = PlaybackState::Paused;
                else {
                    stageStoppedByTransport = false;
                    player.Play();
                    const bool resumed = player.state == PlaybackState::Playing;
                    NotifyMotionPlaying(resumed);
                    if (!resumed) ensembleNotice += "；未能自动续播，已保留原进度";
                }
            }
        }

		bool SelectMotionByIndex(int index, bool autoPlay = false, bool forcePreview = false)
		{
			if (index < 0 || index >= static_cast<int>(motions.size()))
			{
				LogWarn(detail::FormatMsg("[GakuMotion][Config] motion index out of range: %d", index));
				return false;
			}

			const MotionEntry& entry = motions[index];
			const auto source = entry.isGroup ? GroupSource(entry, 0) : entry;
			const auto file = FindMotionFile(source.dir);
			MotionClip next;
			if (file.empty() || !next.LoadFromFile(file))
			{
				LogWarn("[GakuMotion][Config] failed to load motion: " + source.dir);
				return false;
			}
			if (loadedMotionEntry.isGroup && !entry.isGroup && groupedMotionGeneration == loadedMotionGeneration &&
				!ensemble.ClearAll(sceneActorRegistry))
			{
				ensembleRestoreUnconfirmed = true;
				return false;
			}
			const bool wasPlaying = (player.state == PlaybackState::Playing);
			const bool wasPaused = (player.state == PlaybackState::Paused);

			// 切曲前先干净落停：停止音频、恢复官方 Animator，避免残留姿态串台。
			// 注意 LoadMotion 内部会把状态置为 Preview（静止保持第 0 帧），
			// 因此「选中但未播放」不再退回官方待机造型。
			if (player.state != PlaybackState::Stopped)
			{
				if (!RestoreEnsemble()) return false;
				player.Stop();
				NotifyMotionPlaying(false);
			}

			player.AdoptLoadedMotion(entry.dir, file, std::move(next), source.dir);

			currentMotionIndex = index;
			primarySourceIndex = 0;
			player.timing = source.timing;
			loadedMotionKey = entry.name;
			libraryTempo.Update("");
			loadedMotionEntry = entry;
			loadedMotionVersion = ReadMotionFileVersion(entry.dir);
			loadedSourceMissing = loadedSourceChanged = false;
			++loadedMotionGeneration;
			camera.LoadTrack(player.currentMotionDir, player.clip);
			player.cameraSourceDuration = camera.track.frames.empty() ? 0.0f :
				static_cast<float>(camera.track.frames.size()) / camera.track.fps;
			LoadOverrides(false); // 曲目级覆盖随曲目切换

			// 若本曲目目录自带辅助骨官方真值（aux_replay.json）则顺带挂载，供 mode=3 直接对照
			TryLoadAuxGroundTruth(entry.dir);


			LogInfo(detail::FormatMsg("[GakuMotion][Config] selected: %s | %s | overrides: %s",
			                          entry.name.c_str(),
			                          entry.DisplayLabel().c_str(),
			                          effectiveOverrides.Describe().c_str()));

			if (!forcePreview && (autoPlay || wasPlaying || config.autoPlayOnSelect))
			{
				player.Play();
				NotifyMotionPlaying(true);
			}
			else if (wasPaused && !forcePreview)
			{
				// 暂停中切曲：保持暂停语义（停在第 0 帧），不自动恢复播放
				player.state = PlaybackState::Paused; // No audio started for this new clip yet.
				NotifyMotionPlaying(false);
			}
			else
			{
				// Preview：已载入、静止保持第 0 帧姿态，不播音频。
				LogInfo(detail::FormatMsg(
					"[GakuMotion][Config] preview frame 0 of '%s' (loaded, not playing)", entry.name.c_str()));
			}
			return true;
		}

		// 上一曲 / 下一曲（delta = ±1）。若当前正在播放，则无缝续播新曲目。
		// source 仅用于诊断日志（"hotkey" / "gui" / "config"），便于实机定位
		// 「谁触发了切换」这类问题（参见 handoff：暂停后幽灵切换）。
		bool CycleMotion(int delta, const char* source = "unknown")
		{
			if (motions.empty())
			{
				LogWarn("[GakuMotion][Config] motion library is empty; cannot switch");
				return false;
			}
			const bool wasPlaying = (player.state == PlaybackState::Playing);
			int index = currentMotionIndex;
			if (index < 0)
			{
				index = (delta >= 0) ? 0 : static_cast<int>(motions.size()) - 1;
			}
			else
			{
				const int count = static_cast<int>(motions.size());
				index = ((index + delta) % count + count) % count;
			}
			const bool ok = SelectMotionByIndex(index, wasPlaying);
			if (ok)
			{
				LogInfo(detail::FormatMsg("[GakuMotion][Config] switch %s -> %s (source=%s)",
				                          delta > 0 ? "next" : "prev",
				                          motions[index].name.c_str(),
				                          source ? source : "unknown"));
			}
			return ok;
		}

		const MotionEntry* CurrentMotion() const
		{
			if (currentMotionIndex < 0 || currentMotionIndex >= static_cast<int>(motions.size()))
				return loadedMotionKey.empty() ? nullptr : &loadedMotionEntry;
			return &motions[currentMotionIndex];
		}

		// =========================================================================
		// 声明式配置应用
		// =========================================================================
		void ApplyDeclarativeConfig()
		{
			config.beforeQuartzExperiment = (config.secondaryPhysicsBackend == 2);
			guiPhysicsBackend.store(config.secondaryPhysicsBackend);
			guiBeforeQuartzExperiment.store(config.beforeQuartzExperiment);
			if (config.muteNativeSoundEffects != applied.muteNativeSoundEffects)
			{
				std::lock_guard<std::mutex> lock(stageManager.stageMutex);
				stageManager.settings.muteNativeSoundEffects = config.muteNativeSoundEffects != 0;
				applied.muteNativeSoundEffects = config.muteNativeSoundEffects;
			}
			if (config.cameraDeclared && (!cameraConfigApplied || !(config.camera == appliedCamera)))
			{
				camera.settings = config.camera;
				appliedCamera = config.camera;
				cameraConfigApplied = true;
				camera.Publish();
			}
			// ---- 1. 选曲（只在「文件里的值发生变化」时动作，避免快捷键切歌被旧值拉回） ----
			if (!config.selectedMotion.empty() &&
				config.selectedMotion != applied.selectedMotion)
			{
				const int idx = FindMotionIndex(motions, config.selectedMotion);
				if (idx >= 0)
				{
					SelectMotionByIndex(idx, false);
					applied.selectedMotion = config.selectedMotion;
				}
				else
				{
					LogWarn("[GakuMotion][Config] selected_motion not found: " + config.selectedMotion);
				}
			}

			// ---- 2. 视线 ----
			bool gazeChanged = false;
			if (config.gazeMode >= 0 && config.gazeMode != applied.gazeMode)
			{
				lookAt.gazeMode.store(static_cast<GazeMode>(config.gazeMode));
				applied.gazeMode = config.gazeMode;
				gazeChanged = true;
			}
			if (config.desktopLookAtEnabled >= 0 && config.desktopLookAtEnabled != applied.desktopLookAt)
			{
				lookAt.desktopLookAtEnabled.store(config.desktopLookAtEnabled != 0);
				applied.desktopLookAt = config.desktopLookAtEnabled;
				gazeChanged = true;
			}
			if (config.eyeWeight >= 0.0f && config.eyeWeight != applied.eyeWeight)
			{
				lookAt.eyeWeight.store(config.eyeWeight);
				applied.eyeWeight = config.eyeWeight;
				gazeChanged = true;
			}
			if (config.headWeight >= 0.0f && config.headWeight != applied.headWeight)
			{
				lookAt.headWeight.store(config.headWeight);
				applied.headWeight = config.headWeight;
				gazeChanged = true;
			}
			if (config.bodyWeight >= 0.0f && config.bodyWeight != applied.bodyWeight)
			{
				lookAt.bodyWeight.store(config.bodyWeight);
				applied.bodyWeight = config.bodyWeight;
				gazeChanged = true;
			}
			if (gazeChanged)
			{
				LogInfo(detail::FormatMsg(
					"[GakuMotion][Gaze] mode=%s desktop=%s eye=%.2f head=%.2f body=%.2f",
					GazeModeName(static_cast<int>(lookAt.gazeMode.load())),
					lookAt.desktopLookAtEnabled.load() ? "on" : "off",
					lookAt.eyeWeight.load(), lookAt.headWeight.load(), lookAt.bodyWeight.load()));
			}

			// ---- 3. 静息姿态相对校准 ----
			if (config.useRestRotations >= 0 && config.useRestRotations != applied.useRestRotations)
			{
				player.controller.useRestRotations = (config.useRestRotations != 0);
				applied.useRestRotations = config.useRestRotations;
				LogInfo(detail::FormatMsg("[GakuMotion][Config] use_rest_rotations=%s (applies on next bind)",
				                          player.controller.useRestRotations ? "true" : "false"));
			}

			// ---- 3b. gkclip 腿部静息基准（2026-10-07 A/B 实验）----
			if (config.legRestBasis >= 0 && config.legRestBasis != applied.legRestBasis)
			{
				player.controller.legRestBasis = (config.legRestBasis != 0);
				applied.legRestBasis = config.legRestBasis;
				LogInfo(detail::FormatMsg("[GakuMotion][Config] leg_rest_basis=%s",
				                          player.controller.legRestBasis ? "ON" : "off"));
			}

			// ---- 3b-2. gkclip 眼骨几何相对缩放（#150 §8）----
			// Gain comes from the measured per-character table, never from this file;
			// the switch only chooses between the table and the raw 1:1 control.
			if (config.eyePoseRelativeGain >= 0 && config.eyePoseRelativeGain != applied.eyePoseRelativeGain)
			{
				player.controller.eyePoseRelativeGain = (config.eyePoseRelativeGain != 0);
				applied.eyePoseRelativeGain = config.eyePoseRelativeGain;
				LogInfo(detail::FormatMsg("[GakuMotion][Config] eye_pose_relative_gain=%s",
				                          player.controller.eyePoseRelativeGain ? "geometry-relative" : "raw 1:1"));
			}

			// ---- 3c. 辅助骨驱动模式（实机靶向对照实验）----
			const int preserveAnimator = config.secondaryPhysicsBackend == 2
				                             ? 1
				                             : (config.preserveAnimatorForSecondaryPhysics >= 0
					                                ? config.preserveAnimatorForSecondaryPhysics
					                                : 0);
			if (preserveAnimator >= 0 && preserveAnimator != applied.preserveAnimatorForSecondaryPhysics)
			{
				applied.preserveAnimatorForSecondaryPhysics = preserveAnimator;
				player.controller.preserveAnimatorForSecondaryPhysics =
					preserveAnimator != 0;
				LogInfo(detail::FormatMsg(
					"[GakuMotion][SecondaryPhysics] preserve_animator=%s (experimental; device validation required)",
					player.controller.preserveAnimatorForSecondaryPhysics ? "ON" : "off"));
			}

			// ---- Auxiliary bone drive mode ----
			if (config.auxMode >= 0 && config.auxMode != applied.auxMode)
			{
				applied.auxMode = config.auxMode;
				player.controller.SetAuxDriveMode(config.auxMode);
			}
			if (config.experimentalWaistSupport >= 0 &&
				config.experimentalWaistSupport != applied.experimentalWaistSupport)
			{
				player.controller.SetExperimentalWaistSupportEnabled(config.experimentalWaistSupport != 0);
				applied.experimentalWaistSupport = config.experimentalWaistSupport;
				LogInfo(std::string("[GakuMotion][WaistSupport] experimental ") +
					(config.experimentalWaistSupport
						 ? "ON (scope-specific acceptance passed; broader scope unverified)"
						 : "off"));
			}
			guiExperimentalWaistSupport.store(player.controller.IsExperimentalWaistSupportEnabled());

			// ---- Character facial default prior (adapter v2) ----
			if (config.facialMikuMouthFit >= 0 && config.facialMikuMouthFit != applied.facialMikuMouthFit)
			{
				applied.facialMikuMouthFit = config.facialMikuMouthFit;
				player.controller.facialMikuMouthFit = config.facialMikuMouthFit != 0;
				for (auto& pair : player.controller.bindings)
					pair.second.face.enableMikuMouthFit = player.controller.facialMikuMouthFit;
				player.controller.currentBinding.face.enableMikuMouthFit = player.controller.facialMikuMouthFit;
			}
			if (config.facialMikuEyeFit >= 0 && config.facialMikuEyeFit != applied.facialMikuEyeFit)
			{
				applied.facialMikuEyeFit = config.facialMikuEyeFit;
				player.controller.facialMikuEyeFit = config.facialMikuEyeFit != 0;
				for (auto& pair : player.controller.bindings)
					pair.second.face.enableMikuEyeFit = player.controller.facialMikuEyeFit;
				player.controller.currentBinding.face.enableMikuEyeFit = player.controller.facialMikuEyeFit;
			}
			if (config.facialMikuFitAllowUnverified >= 0 &&
				config.facialMikuFitAllowUnverified != applied.facialMikuFitAllowUnverified)
			{
				applied.facialMikuFitAllowUnverified = config.facialMikuFitAllowUnverified;
				player.controller.facialMikuFitAllowUnverified = config.facialMikuFitAllowUnverified != 0;
				for (auto& pair : player.controller.bindings)
					pair.second.face.facialFitAllowUnverified = player.controller.facialMikuFitAllowUnverified;
				player.controller.currentBinding.face.facialFitAllowUnverified = player.controller.facialMikuFitAllowUnverified;
			}
			if (config.facialEnableBaseline >= 0 && config.facialEnableBaseline != applied.facialEnableBaseline)
			{
				applied.facialEnableBaseline = config.facialEnableBaseline;
				player.controller.facialEnableBaseline = (config.facialEnableBaseline != 0);
				for (auto& pair : player.controller.bindings)
				{
					pair.second.face.enableBaseline = player.controller.facialEnableBaseline;
				}
				player.controller.currentBinding.face.enableBaseline = player.controller.facialEnableBaseline;
			}
			if (config.facialBaselineMultiplier >= 0.0f && config.facialBaselineMultiplier != applied.
				facialBaselineMultiplier)
			{
				applied.facialBaselineMultiplier = config.facialBaselineMultiplier;
				player.controller.facialBaselineMultiplier = config.facialBaselineMultiplier;
				for (auto& pair : player.controller.bindings)
				{
					pair.second.face.baselineMultiplier = player.controller.facialBaselineMultiplier;
				}
				player.controller.currentBinding.face.baselineMultiplier = player.controller.facialBaselineMultiplier;
			}
			// Facial identity belongs to the bound actor, never an old manual override.
			if (player.controller.facialCharacterOverride != "auto" || applied.facialCharacterOverride != "auto")
			{
				applied.facialCharacterOverride = "auto";
				player.controller.facialCharacterOverride = "auto";
				for (auto& pair : player.controller.bindings) pair.second.face.characterOverride = "auto";
				player.controller.currentBinding.face.characterOverride = "auto";
			}

			// ---- 3b. Global transport rate (multiplied by each file's own speed). ----
			if (config.playbackSpeedMultiplier > 0.0f && config.playbackSpeedMultiplier != applied.playbackSpeed)
			{
				applied.playbackSpeed = config.playbackSpeedMultiplier;
				player.SetPlaybackSpeed(config.playbackSpeedMultiplier);
				LogInfo(detail::FormatMsg("[GakuMotion][Config] playback_speed_multiplier=%.3f",
				                          player.playbackSpeedMultiplier));
			}

			// ---- 4. 骨骼覆盖：总开关与可选路径 ----
			if (config.overridesEnabled >= 0 && config.overridesEnabled != applied.overridesEnabled)
			{
				masterOverridesEnabled = (config.overridesEnabled != 0);
				applied.overridesEnabled = config.overridesEnabled;
				RebuildEffectiveOverrides();
			}
			if (!config.overrideGlobalFile.empty() && config.overrideGlobalFile != applied.globalFile)
			{
				applied.globalFile = config.overrideGlobalFile;
				globalOverridePath = ResolvePath(config.overrideGlobalFile, globalOverridePath);
				LoadOverrides(true);
			}
			if (config.overrideMotionFile != applied.motionFile)
			{
				applied.motionFile = config.overrideMotionFile;
				LoadOverrides(true);
			}
		}

		// =========================================================================
		// 一次性命令
		// =========================================================================
		void ConsumeConfigCommands()
		{
			if (!config.HasPendingCommands()) return;
			if (!InjectionAllowed() || ((config.cmdPlay || config.cmdSeek || config.cmdSolePitchCheck) &&
				!PrepareInjection())) { config.ClearCommands(); return; }
			if (config.cmdBurstTrace) burstTraceRequestedSeq = config.appliedCommandSeq;

			if (config.cmdSolePitchCheck)
			{
				const auto& command = config.cmdSolePitchSettings;
				auto offset = player.controller.initialPositionOffset;
				offset.y = command.initialYM;
				auto settings = soleSettings;
				settings.enabled = true;
				settings.useBootProxy = true;
				if (command.hasPlane)
				{
					settings.planeNormal = {0, 1, 0};
					settings.planeOffsetM = command.planeOffsetM;
					settings.planeCalibrated = true;
				}
				if (settings.IsValid() && sole::Finite(offset) && player.controller.SetInitialPositionOffset(offset))
				{
					SetSoleSettings(settings);
					soleObservedActor = nullptr; // The explicit check starts a new observation on the current target.
					experimentalSolePitchSettings = {command.enabled, command.maxPitchDegrees};
					experimentalSolePitchSettings.useMeshEnvelope = command.useMeshEnvelope;
					experimentalSolePitchSnapshot = {};
					experimentalSolePitchConsumedSerial = 0;
					experimentalSolePitchConsumedActor = nullptr;
					LogInfo("[GakuMotion][SolePitchCheck] applied seq=" + std::to_string(config.appliedCommandSeq));
				}
				else LogWarn("[GakuMotion][SolePitchCheck] rejected runtime settings; experiment unchanged");
			}
			if (config.cmdSolePitchSnapshot)
			{
				solePitchSnapshotCommandSeq = config.appliedCommandSeq;
				solePitchSnapshotPending = true;
			}

			if (config.cmdPlay)
			{
				stageStoppedByTransport = false;
				player.Play();
				NotifyMotionPlaying(true);
				LogInfo("[GakuMotion][Config] command: play");
			}
			if (config.cmdPause)
			{
				player.Pause();
				NotifyMotionPlaying(false);
				LogInfo("[GakuMotion][Config] command: pause");
			}
			if (config.cmdStop)
			{
				StopPerformance();
				NotifyMotionPlaying(false);
				LogInfo("[GakuMotion][Config] command: stop");
			}
			if (config.cmdSeek)
			{
				player.Seek(config.cmdSeekSeconds);
				LogInfo(detail::FormatMsg("[GakuMotion][Config] command: seek %.2fs", config.cmdSeekSeconds));
			}
			if (config.cmdReloadOverrides)
			{
				LoadOverrides(true);
				LogInfo("[GakuMotion][Config] command: reload_overrides");
			}
			if (config.cmdToggleOverrides)
			{
				ToggleOverrides();
				LogInfo("[GakuMotion][Config] command: toggle_overrides");
			}
			config.ClearCommands();
		}

		// =========================================================================
		// 骨骼覆盖
		// =========================================================================
		std::string CurrentMotionOverridePath() const
		{
			if (!config.overrideMotionFile.empty())
			{
				return ResolvePath(config.overrideMotionFile, std::string());
			}
			const MotionEntry* m = CurrentMotion();
			if (m) return m->dir + "/bone_overrides.json";
			if (!player.currentMotionDir.empty()) return player.currentMotionDir + "/bone_overrides.json";
			return std::string();
		}

		void LoadOverrides(bool verbose)
		{
			// 全局
			globalOverrides.LoadFromFile(globalOverridePath);
			if (!globalOverrides.lastError.empty())
			{
				LogWarn("[GakuMotion][Overrides] global override load failed: " + globalOverrides.lastError);
			}
			for (const auto& w : globalOverrides.warnings)
			{
				LogWarn("[GakuMotion][Overrides] " + w);
			}

			// 曲目级
			motionOverrides.Clear();
			const std::string motionPath = CurrentMotionOverridePath();
			if (!motionPath.empty() && std::filesystem::exists(MotionPathFromUtf8(motionPath)))
			{
				motionOverrides.LoadFromFile(motionPath);
				if (!motionOverrides.lastError.empty())
				{
					LogWarn("[GakuMotion][Overrides] per-motion override load failed: " + motionOverrides.lastError);
				}
				for (const auto& w : motionOverrides.warnings)
				{
					LogWarn("[GakuMotion][Overrides] " + w);
				}
			}

			RebuildEffectiveOverrides();
			if (verbose)
			{
				LogInfo(detail::FormatMsg(
					"[GakuMotion][Overrides] composed | global: %s | motion: %s | effective=%zu (master=%s)",
					globalOverrides.Describe().c_str(),
					motionPath.empty() ? "<none>" : motionOverrides.Describe().c_str(),
					effectiveOverrides.offsets.size(),
					masterOverridesEnabled ? "on" : "off"));
			}
		}

		void RebuildEffectiveOverrides()
		{
			BoneOverrideSet::BuildEffective(globalOverrides, motionOverrides,
			                                masterOverridesEnabled, effectiveOverrides);
			ensemble.RebuildOverrides(globalOverrides, masterOverridesEnabled);
			player.controller.SetBoneOverrides(&effectiveOverrides);
		}

		bool ToggleOverrides()
		{
			masterOverridesEnabled = !masterOverridesEnabled;
			RebuildEffectiveOverrides();
			LogInfo(detail::FormatMsg("[GakuMotion][Overrides] master switch -> %s (effective entries=%zu)",
			                          masterOverridesEnabled ? "ON" : "OFF",
			                          effectiveOverrides.offsets.size()));
			return masterOverridesEnabled;
		}

		// ---- Target actor --------------------------------------------------------
		// 宿主对每个 actor 分别回调；当前只允许一个已确认的实际目标。
		// 不向 GUI 暴露托管指针；发布实际名单和带生命周期的选择 token。
		// Called only from a fresh, pinned Unity-thread actor search in the owner scene.
		// Missing actors are abandoned without touching possibly destroyed objects.
		struct ActorStart { Vector3 world; Quaternion rotation; float heading; };
		static bool ReadActorStart(MotionPlayer& p, ActorStart& out)
		{
				auto& c = p.controller;
				const auto it = c.bindings.find(c.targetActor);
				if (!c.targetActor || it == c.bindings.end() || !it->second.bindPoseCaptured ||
				    !it->second.actorTransform || !c.fnGetWorldPosition || !c.fnGetWorldRotation || p.clip.root_positions.empty()) return false;
				const auto& b = it->second;
				float pos[3]{NAN,NAN,NAN}, q[4]{NAN,NAN,NAN,NAN};
				c.fnGetWorldPosition(b.actorTransform, pos); c.fnGetWorldRotation(b.actorTransform, q);
				const float n = q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3];
				if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2]) || !std::isfinite(n) || n < 1e-8f) return false;
				const float inv = 1.0f / std::sqrt(n);
				out.rotation = Quaternion(q[0]*inv, q[1]*inv, q[2]*inv, q[3]*inv);
				const Vector3 forward = out.rotation.Rotate({0,0,1});
				if (!std::isfinite(forward.x) || !std::isfinite(forward.z) || forward.x*forward.x + forward.z*forward.z < 1e-8f) return false;
				out.heading = std::atan2(forward.x, forward.z) * (180.0f / 3.14159265358979323846f);
				const Vector3 r = p.clip.root_positions.front();
				const float lift = c.rootHeightCalibrationEnabled && b.calibratedRootHeight
					? b.markerGroundLift + *b.calibratedRootHeight : b.groundLift;
				const Vector3 local{b.restRootPos.x + (c.rebaseLiveMotionStart ? 0.0f : r.x),
					(b.clipGroundAnchored ? 0.0f : b.restRootPos.y) + r.y + lift,
					b.restRootPos.z + (c.rebaseLiveMotionStart ? 0.0f : r.z)};
				out.world = Vector3{pos[0],pos[1],pos[2]} + out.rotation.Rotate(local) + c.initialPositionOffset;
				return std::isfinite(out.world.x) && std::isfinite(out.world.y) && std::isfinite(out.world.z);
		}

		bool LoadEnsemblePresetFile()
		{
			std::error_code ec;
			if (ensemblePresetPath.empty()) ensemblePresetPath = configRoot + "/ensemble_position_presets.json";
			const auto file = MotionPathFromUtf8(ensemblePresetPath);
			if (!std::filesystem::exists(file, ec))
			{
				if (ec) { ensemblePresetNotice = "站位预设读取失败"; return false; }
				ensemblePresets.clear(); return true;
			}
			if (std::filesystem::file_size(file, ec) > 1024 * 1024 || ec)
			{ ensemblePresetNotice = "站位预设文件无效，未覆盖"; return false; }
			jsonlite::Value root; std::string error;
			if (!jsonlite::ParseFile(ensemblePresetPath, root, error) || root.IntPath("version", 0) != 1)
			{ ensemblePresetNotice = "站位预设文件无效，未覆盖"; return false; }
			const auto* entries = root.Find("presets");
			if (!entries || !entries->IsArray() || entries->Size() > 32)
			{ ensemblePresetNotice = "站位预设文件无效，未覆盖"; return false; }
			std::vector<EnsemblePreset> parsed;
			for (size_t i = 0; i < entries->Size(); ++i)
			{
				const auto* entry = entries->At(i);
				const auto* name = entry ? entry->Find("name") : nullptr;
				const auto* roles = entry ? entry->Find("roles") : nullptr;
				if (!name || !name->IsString() || name->stringValue.empty() || name->stringValue.size() > 100 ||
				    !roles || !roles->IsArray() || roles->Size() != 3 ||
				    std::any_of(parsed.begin(), parsed.end(), [&](const auto& item) { return item.name == name->stringValue; }))
				{ ensemblePresetNotice = "站位预设文件无效，未覆盖"; return false; }
				EnsemblePreset preset; preset.name = name->stringValue;
				for (size_t j = 0; j < preset.roles.size(); ++j)
				{
					const auto* role = roles->At(j);
					if (role && role->IsNull()) continue;
					if (!role || !role->IsArray() || role->Size() != 4)
					{ ensemblePresetNotice = "站位预设文件无效，未覆盖"; return false; }
					for (size_t k = 0; k < 4; ++k)
						if (!role->At(k)->IsNumber() || !std::isfinite(role->At(k)->AsFloat(NAN)))
						{ ensemblePresetNotice = "站位预设文件无效，未覆盖"; return false; }
					preset.roles[j] = {true, {role->At(0)->AsFloat(0), role->At(1)->AsFloat(0), role->At(2)->AsFloat(0)}, role->At(3)->AsFloat(0)};
				}
				if (!preset.roles[0].enabled || (!preset.roles[1].enabled && !preset.roles[2].enabled))
				{ ensemblePresetNotice = "站位预设文件无效，未覆盖"; return false; }
				parsed.push_back(std::move(preset));
			}
			ensemblePresets = std::move(parsed); return true;
		}

		bool WriteEnsemblePresetFile(const std::vector<EnsemblePreset>& presets)
		{
			std::error_code ec;
			std::filesystem::create_directories(MotionPathFromUtf8(configRoot), ec);
			if (ec) { ensemblePresetNotice = "站位预设保存失败：无法创建配置目录"; return false; }
			std::ostringstream out; out << "{\n  \"version\": 1,\n  \"presets\": [";
			for (size_t i = 0; i < presets.size(); ++i)
			{
				if (i) out << ',';
				out << "\n    {\"name\": \"" << jsonlite::EscapeString(presets[i].name) << "\", \"roles\": [";
				for (size_t j = 0; j < 3; ++j)
				{
					if (j) out << ", ";
					const auto& role = presets[i].roles[j];
					if (!role.enabled) out << "null";
					else out << '[' << jsonlite::FormatNumber(role.world.x, 6) << ',' << jsonlite::FormatNumber(role.world.y, 6)
					         << ',' << jsonlite::FormatNumber(role.world.z, 6) << ',' << jsonlite::FormatNumber(role.heading, 6) << ']';
				}
				out << "]}";
			}
			out << "\n  ]\n}\n";
			const std::string content = out.str();
			const auto final = MotionPathFromUtf8(ensemblePresetPath).wstring();
			const auto temp = final + L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount64());
			HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (file == INVALID_HANDLE_VALUE) { ensemblePresetNotice = "站位预设保存失败：无法创建临时文件"; return false; }
			DWORD written = 0;
			const bool wrote = WriteFile(file, content.data(), static_cast<DWORD>(content.size()), &written, nullptr) &&
			                   written == content.size() && FlushFileBuffers(file);
			CloseHandle(file);
			if (!wrote || !MoveFileExW(temp.c_str(), final.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
			{ DeleteFileW(temp.c_str()); ensemblePresetNotice = "站位预设保存失败：无法写入文件"; return false; }
			return true;
		}

		bool ValidEnsemblePresetContext(const GuiCommand& cmd)
		{
			if (ensembleRestoreUnconfirmed || cmd.sceneSession != injectionSession || !cmd.actorToken ||
			    sceneActorRegistry.Resolve(cmd.actorToken, cmd.actorEpoch) != player.controller.targetActor)
			{ ensemblePresetNotice = "站位预设失败：主角色或场景已变化"; return false; }
			for (size_t i = 0; i < ensemble.Followers().size(); ++i)
				if (i >= cmd.formationTokens.size() || ensemble.Followers()[i].actorToken != cmd.formationTokens[i] ||
				    ensemble.Followers()[i].bindingGeneration != cmd.formationGenerations[i])
				{ ensemblePresetNotice = "站位预设失败：角色绑定已变化，请重试"; return false; }
			return true;
		}

		void SaveEnsemblePreset(const GuiCommand& cmd)
		{
			if (!ValidEnsemblePresetContext(cmd)) return;
			if (cmd.key.empty() || cmd.key.size() > 100) { ensemblePresetNotice = "请输入不超过 100 字节的预设名称"; return; }
			EnsemblePreset preset; preset.name = cmd.key;
			ActorStart start;
			if (!ReadActorStart(player, start)) { ensemblePresetNotice = "请先播放或预览，等待主角色骨架就绪"; return; }
			preset.roles[0] = {true, start.world, std::remainder(start.heading + player.controller.initialYawDegrees, 360.0f)};
			for (size_t i = 0; i < 2; ++i)
			{
				const auto& follower = ensemble.Followers()[i];
				if (!follower.player) continue;
				if (sceneActorRegistry.Resolve(follower.actorToken, cmd.actorEpoch) != follower.player->controller.targetActor ||
				    !ReadActorStart(*follower.player, start)) { ensemblePresetNotice = "请先播放或预览，等待所有副角色骨架就绪"; return; }
				preset.roles[i+1] = {true, start.world, std::remainder(start.heading + follower.player->controller.initialYawDegrees, 360.0f)};
			}
			if (!preset.roles[1].enabled && !preset.roles[2].enabled) { ensemblePresetNotice = "请先绑定至少一个副角色"; return; }
			if (!LoadEnsemblePresetFile()) return;
			auto next = ensemblePresets;
			auto found = std::find_if(next.begin(), next.end(), [&](const auto& p) { return p.name == preset.name; });
			if (found != next.end()) *found = std::move(preset);
			else if (next.size() < 32) next.push_back(std::move(preset));
			else { ensemblePresetNotice = "站位预设已达 32 个上限"; return; }
			if (!WriteEnsemblePresetFile(next)) return;
			ensemblePresets = std::move(next);
			ensemblePresetNotice = "已保存站位预设：" + cmd.key;
		}

		void ApplyEnsemblePreset(const GuiCommand& cmd)
		{
			if (!ValidEnsemblePresetContext(cmd) || !LoadEnsemblePresetFile()) return;
			const auto found = std::find_if(ensemblePresets.begin(), ensemblePresets.end(), [&](const auto& p) { return p.name == cmd.key; });
			if (found == ensemblePresets.end()) { ensemblePresetNotice = "未找到站位预设：" + cmd.key; return; }
			struct Update { Vector3 offset; float yaw; };
			std::array<Update, 3> updates{};
			for (size_t i = 0; i < 3; ++i)
			{
				MotionPlayer* target = i == 0 ? &player : ensemble.Followers()[i-1].player.get();
				if (found->roles[i].enabled != (target != nullptr))
				{ ensemblePresetNotice = "站位预设需要相同的主角及副角色槽位，请先完成绑定"; return; }
				if (!target) continue;
				if (i && sceneActorRegistry.Resolve(ensemble.Followers()[i-1].actorToken, cmd.actorEpoch) != target->controller.targetActor)
				{ ensemblePresetNotice = "站位预设失败：角色名单已变化"; return; }
				ActorStart start;
				if (!ReadActorStart(*target, start)) { ensemblePresetNotice = "请先播放或预览，等待所有角色骨架就绪"; return; }
				const auto& role = found->roles[i];
				updates[i] = {target->controller.initialPositionOffset + (role.world - start.world),
				              std::remainder(role.heading - start.heading, 360.0f)};
				if (!std::isfinite(updates[i].offset.x) || !std::isfinite(updates[i].offset.y) || !std::isfinite(updates[i].offset.z) ||
				    !std::isfinite(updates[i].yaw)) { ensemblePresetNotice = "站位预设失败：结果无效"; return; }
			}
			player.controller.SetInitialPositionOffset(updates[0].offset);
			player.controller.SetInitialYawDegrees(updates[0].yaw);
			gui.initialPositionEditing = false;
			gui.initialYawEditing = false;
			RememberCurrentPlacement();
			for (size_t i = 0; i < 2; ++i) if (found->roles[i+1].enabled)
			{
				const auto& follower = ensemble.Followers()[i];
				ensemble.SetPosition(i, follower.actorToken, cmd.actorEpoch, follower.bindingGeneration, updates[i+1].offset, sceneActorRegistry);
				ensemble.SetYaw(i, follower.actorToken, cmd.actorEpoch, follower.bindingGeneration, updates[i+1].yaw, sceneActorRegistry);
			}
			ensemblePresetNotice = "已应用站位预设：" + cmd.key;
		}

		// One-shot alignment, committed only after all source and live actor data validate.
		void AlignEnsembleFormation(const GuiCommand& cmd)
		{
			if (ensembleRestoreUnconfirmed || cmd.sceneSession != injectionSession ||
			    !cmd.actorToken || sceneActorRegistry.Resolve(cmd.actorToken, cmd.actorEpoch) != player.controller.targetActor)
			{ ensembleNotice = "对齐失败：主角色或场景已变化"; return; }
			if (!fnReadFormationOrigin || !player.clip.IsLocalDeltaStream())
			{ ensembleNotice = "对齐失败：需要新版导入器和 gkclip 动作"; return; }
			for (size_t i = 0; i < ensemble.Followers().size(); ++i)
			{
				const auto& follower = ensemble.Followers()[i];
				if (i >= cmd.formationTokens.size() || cmd.formationTokens[i] != follower.actorToken || cmd.formationGenerations[i] != follower.bindingGeneration)
				{ ensembleNotice = "对齐失败：角色绑定已变化，请重试"; return; }
			}
			ActorStart main;
			Vector3 mainOrigin;
			if (!ReadActorStart(player, main)) { ensembleNotice = "对齐失败：请先播放或预览，等待主角色骨架就绪"; return; }
			if (!fnReadFormationOrigin(player.currentMotionDir, mainOrigin))
			{ ensembleNotice = "对齐失败：主角色曲目缺少可验证的原始 VMD 或导入器不兼容"; return; }
			const Quaternion basis = Quaternion::FromEulerDegreesXYZ(0, player.controller.initialYawDegrees, 0) * main.rotation;
			struct Update { bool active{false}; Vector3 position; float yaw{0}; };
			std::vector<Update> updates(ensemble.Followers().size());
			int count = 0;
			for (size_t i = 0; i < ensemble.Followers().size(); ++i)
			{
				const auto& follower = ensemble.Followers()[i];
				if (!follower.player) continue;
				if (sceneActorRegistry.Resolve(follower.actorToken, cmd.actorEpoch) != follower.player->controller.targetActor ||
				    !follower.player->clip.IsLocalDeltaStream())
				{ ensembleNotice = "对齐失败：副角色无效或动作格式不支持"; return; }
				ActorStart start;
				Vector3 origin;
				if (!ReadActorStart(*follower.player, start)) { ensembleNotice = "对齐失败：请先播放或预览，等待所有角色骨架就绪"; return; }
				if (!fnReadFormationOrigin(follower.player->currentMotionDir, origin))
				{ ensembleNotice = "对齐失败：副角色曲目缺少可验证的原始 VMD"; return; }
				const Vector3 relative = basis.Rotate(origin - mainOrigin);
				const Vector3 target = main.world + relative;
				const auto& old = follower.player->controller.initialPositionOffset;
				updates[i] = {true, {old.x + target.x - start.world.x, old.y + target.y - start.world.y, old.z + target.z - start.world.z},
				              std::remainder(main.heading + player.controller.initialYawDegrees - start.heading, 360.0f)};
				if (!std::isfinite(updates[i].position.x) || !std::isfinite(updates[i].position.y) || !std::isfinite(updates[i].position.z) || !std::isfinite(updates[i].yaw))
				{ ensembleNotice = "对齐失败：站位计算结果无效"; return; }
				++count;
			}
			if (!count) { ensembleNotice = "请先绑定至少一个副角色动作"; return; }
			for (size_t i = 0; i < updates.size(); ++i) if (updates[i].active)
			{
				const auto& follower = ensemble.Followers()[i];
				ensemble.SetPosition(i, follower.actorToken, cmd.actorEpoch, follower.bindingGeneration, updates[i].position, sceneActorRegistry);
				ensemble.SetYaw(i, follower.actorToken, cmd.actorEpoch, follower.bindingGeneration, updates[i].yaw, sceneActorRegistry);
			}
			ensembleNotice = "已按主角色恢复分轨初始站位并统一朝向与走位；可继续微调站位";
		}

		bool PublishSceneActors(const std::vector<SceneActorObservation>& observations, bool preserveExisting = false)
		{
			const uint64_t previousEpoch = sceneActorRegistry.Epoch();
			const auto* old = sceneActorRegistry.Find(player.controller.targetActor);
			const uint64_t oldToken = old ? old->token : 0;
			sceneActorRegistry.Publish(observations);
			const bool resetBindings = previousEpoch != sceneActorRegistry.Epoch() && !preserveExisting;
			if (resetBindings) { actorPropHidden.clear(); actorProps.clear(); actorModelHidden.clear(); }
			if (resetBindings && ensemble.HasFollowers() && !ensembleRestoreUnconfirmed)
			{
				if (!ensemble.ClearAll(sceneActorRegistry))
				{
					ensembleRestoreUnconfirmed = true;
					ensembleNotice = "角色名单变化，恢复未确认；已停止多角色注入";
					player.Pause();
					NotifyMotionPlaying(false);
				}
				else ensembleNotice = "角色名单变化，请重新绑定多角色动作";
			}
			sceneActors.clear();
			for (const auto& item : sceneActorRegistry.Entries()) sceneActors.push_back(item.actor);
			const auto* selected = sceneActorRegistry.Find(player.controller.targetActor);
			const bool lost = player.controller.targetActor && (!selected || selected->token != oldToken);
			if (lost)
			{
				++injectionSession;
				camera.Release(false);
				player.AbandonScene();
				currentActor = nullptr;
				ResetSoleObservation();
				NotifyMotionPlaying(false);
			}
			if (!lost && !player.controller.targetActor && !sceneActors.empty())
			{
				void* bound = player.controller.currentBinding.actor;
				SetTargetActor(sceneActorRegistry.Find(bound) ? bound : sceneActors.front());
			}
			return lost;
		}

		// Kept for offline/legacy callers; production publishes fresh typed snapshots.
		void NoteActor(void* a)
		{
			if (!a || sceneActorRegistry.Find(a)) return;
			std::vector<SceneActorObservation> observations;
			for (const auto& item : sceneActorRegistry.Entries()) observations.push_back(item);
			observations.push_back({a, static_cast<int>(sceneActorRegistry.Entries().size() + 1), {}});
			PublishSceneActors(observations);
		}

		unsigned KnownActorCount() const { return static_cast<unsigned>(sceneActorRegistry.Entries().size()); }
		bool IsTargetActor(void* a) const { return a && player.controller.targetActor == a; }

		void SetTargetActor(void* a)
		{
			if (ensembleRestoreUnconfirmed) return;
			if (!a || !sceneActorRegistry.Find(a) || player.controller.targetActor == a) return;
			const bool hadTarget = player.controller.targetActor != nullptr;
			if (fnBeforeTargetChange && !fnBeforeTargetChange())
			{
				LogWarn("[GakuMotion][Target] selection rejected: secondary physics restore unconfirmed");
				return;
			}
			if (!ensemble.ClearAll(sceneActorRegistry))
			{
				ensembleRestoreUnconfirmed = true;
				ensembleNotice = "切换主角色失败：多角色恢复未确认";
				player.Pause();
				NotifyMotionPlaying(false);
				return;
			}
			// Restore only a still-live old target, then release its cached body/face state.
			if (!player.controller.bindings.empty())
			{
				const auto restored = player.controller.RestoreForCapture();
				if (!restored.bodyConfirmed || !restored.faceConfirmed || !restored.gazeConfirmed)
				{
					LogWarn("[GakuMotion][Target] selection rejected: old actor restore unconfirmed");
					return;
				}
			}
			RememberCurrentPlacement();
			if (const auto* previous = sceneActorRegistry.Find(player.controller.targetActor))
				ensemble.RememberArmCalibration(previous->token, {player.controller.wristTwistShare, player.controller.forearmAxisAdjustmentDeg, forearmAxisLocked});
			if (const auto* nextActor = sceneActorRegistry.Find(a))
			{
				EnsembleRuntime::ArmCalibration savedArm;
				if (ensemble.GetArmCalibration(nextActor->token, savedArm) || hadTarget)
				{
					player.controller.wristTwistShare = savedArm.share;
					player.controller.forearmAxisAdjustmentDeg = savedArm.degrees;
					forearmAxisLocked = savedArm.locked;
				}
			}
			EnsembleRuntime::Placement savedPlacement;
			if (const auto* next = sceneActorRegistry.Find(a); next && ensemble.GetPlacement(next->token, savedPlacement))
			{
				player.controller.SetInitialPositionOffset(savedPlacement.position);
				player.controller.SetInitialYawDegrees(savedPlacement.yawDegrees);
			}
			else if (hadTarget)
			{
				player.controller.SetInitialPositionOffset({});
				player.controller.SetInitialYawDegrees(0);
			}
			player.controller.DiscardBindings();
			camera.Release();
			++injectionSession;
			ResetSoleObservation();
			player.controller.SetTargetActor(a);
			player.controller.facialWeights = SavedFacialWeights(sceneActorRegistry.Find(a)->character);
			LogDebug("[GakuMotion][Target] selected one current scene actor");
		}

		void CycleTargetActor()
		{
			if (sceneActors.empty()) return;
			const auto found = std::find(sceneActors.begin(), sceneActors.end(), player.controller.targetActor);
			const size_t next = found == sceneActors.end() ? 0 : (std::distance(sceneActors.begin(), found) + 1) % sceneActors.size();
			SetTargetActor(sceneActors[next]);
		}

		void PickBoundActorAsTarget()
		{
			void* bound = player.controller.currentBinding.actor;
			if (sceneActorRegistry.Find(bound)) SetTargetActor(bound);
			else if (!sceneActors.empty()) SetTargetActor(sceneActors.front());
		}

		// Releases a single actor by Unity instance ID before the caller
		// destroys or rebuilds it. Releases secondary physics (via fnBeforeRelease)
		// before restoring and discarding controller/follower bindings so surviving
		// actors and playback state remain intact.
		template<class FnBeforeRelease>
		bool ReleaseActorByInstanceId(int32_t actorInstanceId, bool restoreActor, FnBeforeRelease&& fnBeforeRelease)
		{
			if (actorInstanceId == 0) return false;
			void* targetActor = nullptr;
			uint64_t targetToken = 0;
			for (const auto& entry : sceneActorRegistry.Entries())
			{
				if (entry.instanceId == actorInstanceId)
				{
					targetActor = entry.actor;
					targetToken = entry.token;
					break;
				}
			}
			if (!targetActor && !targetToken)
			{
				return fnBeforeRelease(nullptr, 0);
			}

			if (!fnBeforeRelease(targetActor, targetToken))
			{
				return false;
			}

			if (!ensemble.ReleaseActor(targetToken, targetActor, restoreActor))
			{
				ensembleRestoreUnconfirmed = true;
				return false;
			}

			const bool isPrimary = targetActor && (player.controller.targetActor == targetActor ||
				player.controller.bindings.count(targetActor) != 0);
			if (isPrimary)
			{
				if (restoreActor)
				{
					if (!player.controller.bindings.empty() &&
						(!player.controller.fnCanDriveActor || player.controller.fnCanDriveActor(targetActor)))
					{
						const auto res = player.controller.RestoreForCapture();
						if (!res.bodyConfirmed || !res.faceConfirmed || !res.gazeConfirmed)
						{
							ensembleRestoreUnconfirmed = true;
							return false;
						}
					}
					player.controller.RestoreMute();
					player.controller.DiscardBindings();
					player.controller.SetTargetActor(nullptr);
					if (camera.actor == targetActor) camera.Release(false);
				}
				else
				{
					player.AbandonScene();
					if (camera.actor == targetActor) camera.Release(false);
				}
			}

			if (currentActor == targetActor)
			{
				currentActor = nullptr;
			}

			std::vector<SceneActorObservation> remaining;
			std::vector<uint64_t> remainingTokens;
			remaining.reserve(sceneActorRegistry.Entries().size());
			remainingTokens.reserve(sceneActorRegistry.Entries().size());
			for (const auto& entry : sceneActorRegistry.Entries())
			{
				if (entry.instanceId == actorInstanceId || (targetActor && entry.actor == targetActor)) continue;
				remaining.push_back(entry);
				remainingTokens.push_back(entry.token);
			}

			if (isPrimary && !remaining.empty())
			{
				// Pick a surviving actor for primary before PublishSceneActors so we
				// preserve surviving follower slots instead of triggering SetTargetActor -> ClearAll.
				void* nextPrimary = nullptr;
				uint64_t nextPrimaryToken = 0;
				for (size_t i = 0; i < remaining.size(); ++i)
				{
					const auto& entry = remaining[i];
					const uint64_t entryToken = remainingTokens[i];
					bool isFollower = false;
					for (const auto& follower : ensemble.Followers())
					{
						if (follower.player && (follower.actorToken == entryToken ||
							follower.player->controller.targetActor == entry.actor))
						{
							isFollower = true;
							break;
						}
					}
					if (!isFollower)
					{
						nextPrimary = entry.actor;
						nextPrimaryToken = entryToken;
						break;
					}
				}
				if (!nextPrimary)
				{
					nextPrimary = remaining.front().actor;
					nextPrimaryToken = remainingTokens.front();
					if (!fnBeforeRelease(nextPrimary, nextPrimaryToken) ||
						!ensemble.ReleaseActor(nextPrimaryToken, nextPrimary, restoreActor))
					{
						ensembleRestoreUnconfirmed = true;
						return false;
					}
				}
				EnsembleRuntime::ArmCalibration savedArm;
				if (ensemble.GetArmCalibration(nextPrimaryToken, savedArm))
				{
					player.controller.wristTwistShare = savedArm.share;
					player.controller.forearmAxisAdjustmentDeg = savedArm.degrees;
					forearmAxisLocked = savedArm.locked;
				}
				EnsembleRuntime::Placement savedPlacement;
				if (ensemble.GetPlacement(nextPrimaryToken, savedPlacement))
				{
					player.controller.SetInitialPositionOffset(savedPlacement.position);
					player.controller.SetInitialYawDegrees(savedPlacement.yawDegrees);
				}
				player.controller.SetTargetActor(nextPrimary);
			}

			PublishSceneActors(remaining, /*preserveExisting=*/true);
			if (remaining.empty() && player.state != PlaybackState::Stopped)
			{
				StopPerformance();
			}
			++injectionSession;
			return true;
		}

		// =========================================================================
		// 视线
		// =========================================================================
		int CycleGazeMode()
		{
			const int current = static_cast<int>(lookAt.gazeMode.load());
			const int next = (current + 1) % 3;
			lookAt.gazeMode.store(static_cast<GazeMode>(next));
			LogInfo(detail::FormatMsg("[GakuMotion][Gaze] mode: %s -> %s (VRifyLiveGaze=%s)",
			                          GazeModeName(current), GazeModeName(next),
			                          lookAt.IsVRifyLiveGazeActive() ? "active" : "inactive"));
			return next;
		}

		static const char* GazeModeName(int mode)
		{
			switch (mode)
			{
			case 0: return "Auto(defer to VRify)";
			case 1: return "ForceOff(pure VMD head)";
			case 2: return "DesktopOn(desktop look-at)";
			default: return "Unknown";
			}
		}

		// =========================================================================
		// 状态摘要（面板与日志共用）
		// =========================================================================
		std::string StatusSummary() const
		{
			const MotionEntry* m = CurrentMotion();
			// PROBE S1：把 scrub 累计计数与播放器侧时钟来源并入摘要。这样即使玩家
			// 没注意到拖动瞬间的日志，也能从 5 秒一次的状态行里看出
			// 「BEGIN/UPDATE/END 各发生了几次」以及「当前时钟由谁在推进」。
			return detail::FormatMsg(
				"motion=%s | state=%s | time=%.2f/%.2fs | bones=%zu/%zu | gaze=%s | overrides=%s(%zu) | seeks=%d corr=%.3fs | scrub=%d/%d/%d clk=%s | secondary=%s",
				m ? m->name.c_str() : "<none>",
				PlaybackStateName(player.state),
				player.currentTime,
				player.TimelineDuration(),
				currentActorBoundBones,
				currentActorTotalBones,
				GazeModeName(static_cast<int>(lookAt.gazeMode.load())),
				masterOverridesEnabled ? "ON" : "OFF",
				effectiveOverrides.offsets.size(),
				player.SeekCount(),
				player.AudioSyncOffsetSeconds(),
				gui.probeScrubBegin, gui.probeScrubUpdate, gui.probeScrubEnd,
				player.lastClockSource ? player.lastClockSource : "none",
				config.secondaryPhysicsBackend == 2
					? "native(optional; fallback on failure)"
					: config.secondaryPhysicsBackend == 1
					? "fallback"
					: "off");
		}

		static const char* PlaybackStateName(PlaybackState s)
		{
			switch (s)
			{
			case PlaybackState::Stopped: return "Stopped";
			case PlaybackState::Playing: return "Playing";
			case PlaybackState::Paused: return "Paused";
			case PlaybackState::Preview: return "Preview(f0)";
			}
			return "?";
		}

		void SetLiveBoneOverride(int hid, const char* name, float pitch, float yaw, float roll, bool world,
		                         bool enabled, bool symmetrical)
		{
			std::string bname = name ? name : "";
			if (bname.empty() && hid >= 0)
			{
				bname = BoneOverrideSet::GetBoneNameByHumanoidId(hid);
			}
			Vector3 euler(pitch, yaw, roll);

			auto applyOne = [&](int h, const std::string& n, const Vector3& e)
			{
				auto& eff = effectiveOverrides.GetOrAddOffset(h, n);
				eff.eulerDeg = e;
				eff.spaceWorld = world;
				eff.enabled = enabled;
				eff.useQuaternion = false;

				auto& mot = motionOverrides.GetOrAddOffset(h, n);
				mot.eulerDeg = e;
				mot.spaceWorld = world;
				mot.enabled = enabled;
				mot.useQuaternion = false;
			};

			applyOne(hid, bname, euler);

			if (symmetrical)
			{
				int symmHid = BoneOverrideSet::GetSymmetricalHumanoidId(hid);
				if (symmHid >= 0)
				{
					std::string symmName = BoneOverrideSet::GetBoneNameByHumanoidId(symmHid);
					Vector3 symmEuler(euler.x, -euler.y, -euler.z); // MMD mirror formula
					applyOne(symmHid, symmName, symmEuler);
				}
			}

			effectiveOverrides.enabled = true;
			effectiveOverrides.RebuildIndex();
			motionOverrides.enabled = true;
			motionOverrides.RebuildIndex();
			masterOverridesEnabled = true;
		}

		void ResetLiveBoneOverride(int hid, const char* name, bool symmetrical)
		{
			std::string bname = name ? name : "";
			effectiveOverrides.RemoveOffset(hid, bname);
			motionOverrides.RemoveOffset(hid, bname);

			if (symmetrical)
			{
				int symmHid = BoneOverrideSet::GetSymmetricalHumanoidId(hid);
				if (symmHid >= 0)
				{
					std::string symmName = BoneOverrideSet::GetBoneNameByHumanoidId(symmHid);
					effectiveOverrides.RemoveOffset(symmHid, symmName);
					motionOverrides.RemoveOffset(symmHid, symmName);
				}
			}
			effectiveOverrides.RebuildIndex();
			motionOverrides.RebuildIndex();
		}

		void ResetAllLiveOverrides()
		{
			effectiveOverrides.offsets.clear();
			motionOverrides.offsets.clear();
			effectiveOverrides.RebuildIndex();
			motionOverrides.RebuildIndex();
		}

		bool SaveLiveOverridesToMotion()
		{
            if(const auto* entry=CurrentMotion();entry && entry->externalFolder) {
                LogWarn("[GakuMotion] External source folder is read-only; motion overrides were not saved"); return false;
            }
			std::string targetFile = CurrentMotionOverridePath();
			if (targetFile.empty())
			{
				const MotionEntry* m = CurrentMotion();
				if (m) targetFile = m->dir + "/bone_overrides.json";
				else if (!player.currentMotionDir.empty()) targetFile = player.currentMotionDir +
					"/bone_overrides.json";
			}
			if (targetFile.empty()) return false;
			bool ok = effectiveOverrides.SaveToFile(targetFile);
			if (ok)
			{
				LogInfo("[GakuMotion] Saved bone overrides to: " + targetFile);
			}
			else
			{
				LogWarn("[GakuMotion] Failed to save bone overrides to: " + targetFile);
			}
			return ok;
		}

		bool SaveLiveOverridesToGlobal()
		{
			if (globalOverridePath.empty()) return false;
			bool ok = effectiveOverrides.SaveToFile(globalOverridePath);
			if (ok)
			{
				LogInfo("[GakuMotion] Saved global bone overrides to: " + globalOverridePath);
			}
			else
			{
				LogWarn("[GakuMotion] Failed to save global bone overrides to: " + globalOverridePath);
			}
			return ok;
		}

		bool GetLiveBoneOverride(int hid, const char* name, float* outPitch, float* outYaw, float* outRoll,
		                         bool* outWorld, bool* outEnabled) const
		{
			std::string bname = name ? name : "";
			const auto* o = effectiveOverrides.Find(hid, bname);
			if (o)
			{
				if (outPitch) *outPitch = o->eulerDeg.x;
				if (outYaw) *outYaw = o->eulerDeg.y;
				if (outRoll) *outRoll = o->eulerDeg.z;
				if (outWorld) *outWorld = o->spaceWorld;
				if (outEnabled) *outEnabled = o->enabled;
				return true;
			}
			if (outPitch) *outPitch = 0.0f;
			if (outYaw) *outYaw = 0.0f;
			if (outRoll) *outRoll = 0.0f;
			if (outWorld) *outWorld = false;
			if (outEnabled) *outEnabled = true;
			return false;
		}

		// =========================================================================
		// 面板接口（启用 ImGui 时由 GML Desktop UI capability 调用）
		// =========================================================================
#if defined(GKMOTION_ENABLE_IMGUI) || defined(HAS_IMGUI)
		void OnRenderGui(bool hostedPanel = false)
		{
			std::unique_lock<std::recursive_mutex> lock(stateMutex, std::try_to_lock);
			if (!lock) return; // The independent desktop panel can draw on its next frame.
			const auto start = std::chrono::steady_clock::now();
			gui.Draw(BuildGuiContext(), hostedPanel);
			guiTextInputActive.store(ImGui::GetIO().WantTextInput && !ImGui::GetIO().AppFocusLost, std::memory_order_relaxed);
			lock.unlock();
			const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			if (elapsed >= 40.0)
				LogWarn(detail::FormatMsg("[GakuMotion][DesktopUI] panel held shared state for %.1f ms", elapsed));
		}
#endif

		GuiContext BuildGuiContext()
		{
			GuiContext ctx;
			ctx.injectionAllowed = InjectionAllowed();
			ctx.liveObserved = liveObservation.confirmed;
            ctx.liveFrameMonitor = liveFrameMonitor.display;
            for (const auto& follower : ensemble.Followers())
                if (follower.player && follower.actorToken) ++ctx.liveFrameFollowers;
			ctx.livePaused = liveObservation.paused;
			ctx.liveTime = liveObservation.time;
			ctx.liveDuration = liveObservation.duration;
			ctx.liveAudioAvailable=liveAudioAvailable;ctx.liveAudioTime=liveAudioTime;
			ctx.liveAudioDuration=liveAudioDuration;ctx.liveAudioSources=liveAudioSources;ctx.liveAudioNotice=liveAudioNotice;
			ctx.fnSeekLiveAudio=[](void* self,float seconds) {
				auto* c=static_cast<Core*>(self);
				if(!c->liveViewingConfirmed||!c->liveOwnerToken||!c->liveAudioAvailable||c->liveTakeoverFault||
				   c->injectionPolicy.Read().captureDepth!=0||!std::isfinite(seconds)||seconds<0||seconds>=c->liveAudioDuration)return;
				c->liveAudioSeekPending=true;c->liveAudioSeekTime=seconds;c->liveAudioSeekOwner=c->liveOwnerToken;c->liveAudioSeekScene=c->liveOwnerScene;
			};
			ctx.liveViewingConfirmed = liveViewingConfirmed && !liveTakeoverFault;
			ctx.liveTakeoverActive = liveTakeoverActive;
			ctx.liveAspectPreviewRequested = liveAspectPreviewRequested;
			ctx.fnSetLiveAspectPreview = [](void* self, bool enabled) {
				static_cast<Core*>(self)->liveAspectPreviewRequested = enabled;
			};
			ctx.liveContinuousArmDiagnostics = liveContinuousArmDiagnostics;
            ctx.fnSetContinuousArmDiagnostics = [](void* self, bool enabled) { static_cast<Core*>(self)->liveContinuousArmDiagnostics = enabled; };
			ctx.fnLoadSwingReport = [](void* self) { static_cast<Core*>(self)->swingReportLoadPending=true; };
			ctx.fnRecordLiveState = [](void* self)
			{
				auto* core = static_cast<Core*>(self);
				if (!core->liveViewingConfirmed || !core->liveObservation.confirmed || !core->liveOwnerToken ||
					core->liveTakeoverFault || core->injectionPolicy.Read().captureDepth != 0) return;
				core->liveRecordPending = true; core->liveRecordOwner = core->liveOwnerToken;
				core->liveRecordScene = core->liveOwnerScene;
				core->liveControlNotice = "等待记录当前 Live 状态…";
			};
			ctx.liveLoopEnabled = liveLoopEnabled && liveLoopOwner == liveOwnerToken && liveLoopScene == liveOwnerScene;
			ctx.liveLoopLead = liveLoopLead; ctx.liveLoopCycles=liveLoopCycles;
			ctx.liveActorClockAvailable=liveActorClockAvailable;
			ctx.liveActorClockActive=liveActorClockActive;
			ctx.liveActorClockNotice=liveActorClockNotice;
			ctx.fnActorClockTrial=[](void* self,bool start) {
				auto* c=static_cast<Core*>(self);
				if(!c->liveViewingConfirmed||!c->liveObservation.confirmed||!c->liveOwnerToken)return;
				if(start&&(c->liveActorClockFault||!c->liveActorClockAvailable||c->liveActorClockActive||!c->liveObservation.paused||c->liveTakeoverActive||
					c->liveTakeoverFault||c->liveSeekPending||c->livePauseRequest||c->liveTakeoverRequest||c->injectionPolicy.Read().captureDepth!=0))return;
				c->liveActorClockRequest=start?1:2;c->liveActorClockRequestOwner=c->liveOwnerToken;c->liveActorClockRequestScene=c->liveOwnerScene;
			};
			ctx.fnSetLiveLoopLead = [](void* self,float value) {
				if(std::isfinite(value)&&value>=0.5f&&value<=3.0f) static_cast<Core*>(self)->liveLoopLead=value;
			};
			ctx.fnSetLiveLoop = [](void* self, bool enabled)
			{
				auto* core = static_cast<Core*>(self);
				if (enabled && (!core->liveViewingConfirmed || !core->liveObservation.confirmed || !core->liveOwnerToken ||
					core->liveTakeoverActive || core->liveTakeoverFault || core->injectionPolicy.Read().captureDepth!=0)) return;
				core->liveLoopEnabled = enabled; core->liveLoopWaiting = false;
				core->liveLoopCycles=0;
				core->liveLoopOwner = enabled ? core->liveOwnerToken : 0;
				core->liveLoopScene = enabled ? core->liveOwnerScene : 0;
			};
			ctx.liveTakeoverAvailable = liveTakeoverAvailable;
			ctx.liveControlNotice = liveControlNotice;
			ctx.fnSetLivePaused = [](void* self, bool paused)
			{
				auto* core = static_cast<Core*>(self);
				if (core->liveActorClockFault || core->liveActorClockActive || core->liveTakeoverActive || core->liveTakeoverFault || !core->liveViewingConfirmed ||
					!core->liveObservation.confirmed || !core->liveOwnerToken) return;
				core->livePauseRequest = paused ? 1 : 2;
				core->livePauseRequestOwner = core->liveOwnerToken;
				core->livePauseRequestScene = core->liveOwnerScene;
			};
			ctx.fnSeekLive = [](void* self, float seconds)
			{
				auto* core = static_cast<Core*>(self);
				if (core->liveActorClockFault || core->liveActorClockActive || core->liveTakeoverActive || core->liveTakeoverFault || !core->liveViewingConfirmed ||
					!core->liveObservation.confirmed || !core->liveOwnerToken || !std::isfinite(seconds) ||
					seconds < 0 || seconds >= core->liveObservation.duration || core->injectionPolicy.Read().captureDepth != 0) return;
				core->liveSeekPending = true; core->liveSeekTime = seconds;
				core->liveSeekOwner = core->liveOwnerToken; core->liveSeekScene = core->liveOwnerScene;
			};
			ctx.fnSetLiveTakeover = [](void* self, bool enabled)
			{
				auto* core = static_cast<Core*>(self);
				if ((enabled&&(core->liveActorClockFault||core->liveActorClockActive)) || !core->liveOwnerToken || (!enabled && !core->liveTakeoverActive) ||
					(enabled && (!core->liveTakeoverAvailable || core->liveTakeoverActive))) return;
				core->liveTakeoverRequest = enabled ? 1 : 2;
				core->liveTakeoverRequestOwner = core->liveOwnerToken;
				core->liveTakeoverRequestScene = core->liveOwnerScene;
			};
			ctx.injectionNotice = injectionStatus.empty()
				? "仅偶像摄影与更衣室可以使用；其他页面保留设置但不生效。" : injectionStatus;
			ctx.player = &player;
			ctx.fnSetAuxDriveMode = [](void* self, int mode)
			{
				static_cast<Core*>(self)->QueueAuxDriveMode(mode);
			};
			ctx.fnCaptureWristDiagnostic = [](void* self)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::WristDiagnostic});
			};
			ctx.fnSetWristTwistShare = [](void* self, float value)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::WristTwistShare, value});
			};
			ctx.fnSetForearmAxisAdjustment = [](void* self, float degrees)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::ForearmAxisAdjustment, degrees});
			};
			ctx.forearmAxisLocked = forearmAxisLocked;
			ctx.forearmAxisNotice = forearmAxisNotice;
			ctx.fnSetForearmAxisLock = [](void* self, bool locked)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::ForearmAxisLock, 0, locked});
			};
			ctx.cameraSnapshot = camera.ReadSnapshot();
			ctx.cameraImportBusy = cameraImportBusy;
			ctx.cameraNotice = cameraNotice;
			ctx.cameraSource = player.currentMotionDir.empty() ? "" : player.currentMotionDir + "/camera.gkcamera";
			ctx.cameraFrames = static_cast<uint32_t>(camera.track.frames.size());
			ctx.cameraFps = camera.track.fps;
			ctx.fnSetCameraSettings = [](void* self, const CameraSettings& settings)
			{
				static_cast<Core*>(self)->QueueCameraSettings(settings);
			};
			ctx.fnImportCamera = [](void* self, const CameraImportRequest& request)
			{
				GuiCommand cmd{GuiAction::CameraImport};
				cmd.cameraImport = request;
				static_cast<Core*>(self)->QueueGui(std::move(cmd));
			};
			ctx.fnSaveCameraSettings = [](void* self)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::SaveCameraSettings});
			};
			ctx.fnReloadCamera = [](void* self) { static_cast<Core*>(self)->QueueGui({GuiAction::ReloadCamera}); };
			ctx.lookAt = &lookAt;
			ctx.config = &config;
			ctx.motions = &motions;
			ctx.overrides = &effectiveOverrides;
			ctx.masterOverridesEnabled = &masterOverridesEnabled;
			ctx.selectedMotionIndex = &currentMotionIndex;
			ctx.libraryRevision = libraryRevision;
			ctx.loadedMotionGeneration = loadedMotionGeneration;
			ctx.injectionSession = injectionSession;
			ctx.libraryNotice = libraryNotice;
			ctx.initializeBeforeMotion = player.initializeBeforeMotion;
			ctx.fnSetInitializeBeforeMotion = [](void* self, bool value) {
				static_cast<Core*>(self)->QueueGui({GuiAction::InitializeBeforeMotion, 0, value});
			};
			ctx.libraryRefreshing = libraryScan.valid();
			ctx.loadedMotionKey = loadedMotionKey;
			ctx.libraryTempo = libraryTempo.value;
			ctx.tempoAnalyzing = libraryTempo.analyzing;
			ctx.loadedSourceMissing = loadedSourceMissing;
			ctx.loadedSourceChanged = loadedSourceChanged;
			ctx.actorRosterEpoch = sceneActorRegistry.Epoch();
            ctx.ensembleAutoGeneration=ensembleAutoGeneration;
            if(ensembleAutoEpoch==sceneActorRegistry.Epoch()) ctx.ensembleAutoActors=ensembleAutoActors;
			ctx.ensembleFollowers.resize(ensemble.Followers().size());
			for (size_t i = 0; i < ensemble.Followers().size(); ++i)
			{
				const auto& follower = ensemble.Followers()[i];
				ctx.ensembleFollowers[i] = {follower.actorToken, follower.motionKey, follower.offsetSeconds, follower.active,
				                            follower.bindingGeneration,
				                            follower.player ? follower.player->controller.initialPositionOffset : Vector3{},
				                            follower.player ? follower.player->controller.initialYawDegrees : 0.0f,
				                            follower.player ? follower.player->controller.wristTwistShare : 0.0f,
				                            follower.player ? follower.player->controller.forearmAxisAdjustmentDeg : 45.0f,
				                            follower.armLocked};
				if (i < followerPhysicsStatus.size()) ctx.ensembleFollowers[i].physicsStatus = followerPhysicsStatus[i];
			}
			ctx.fnSetFollowerArm = [](void* self, int slot, uint64_t token, uint64_t epoch,
			                              uint64_t generation, int operation, float value)
			{
				GuiCommand cmd{GuiAction::FollowerArm, value};
				cmd.candidateIndex = slot; cmd.actorToken = token; cmd.actorEpoch = epoch;
				cmd.loadedGeneration = generation; cmd.stagePresetIndex = operation;
				static_cast<Core*>(self)->QueueGui(std::move(cmd));
			};
			ctx.ensembleNotice = ensembleNotice;
			ctx.fnAlignEnsemble = [](void* self) { static_cast<Core*>(self)->QueueAlignEnsemble(); };
            ctx.fnAutoAssignEnsemble = [](void* self) { static_cast<Core*>(self)->QueueAutoAssignEnsemble(); };
			for (const auto& preset : ensemblePresets) ctx.ensemblePresetNames.push_back(preset.name);
			ctx.ensemblePresetNotice = ensemblePresetNotice;
			ctx.fnSaveEnsemblePreset = [](void* self, const char* name) { static_cast<Core*>(self)->QueueEnsemblePresetCommand(GuiAction::SaveEnsemblePreset, name); };
			ctx.fnApplyEnsemblePreset = [](void* self, const char* name) { static_cast<Core*>(self)->QueueEnsemblePresetCommand(GuiAction::ApplyEnsemblePreset, name); };
			ctx.fnSetEnsembleFollower = [](void* self, int slot, uint64_t token, uint64_t epoch,
			                                const char* key, float offset, uint64_t revision)
			{
				GuiCommand cmd{GuiAction::SetEnsembleFollower};
				cmd.candidateIndex = slot; cmd.actorToken = token; cmd.actorEpoch = epoch;
				cmd.key = key ? key : ""; cmd.value = offset; cmd.libraryRevision = revision;
				static_cast<Core*>(self)->QueueGui(std::move(cmd));
			};
			ctx.fnClearEnsembleFollower = [](void* self, int slot, uint64_t epoch)
			{
				GuiCommand cmd{GuiAction::ClearEnsembleFollower};
				auto& core = *static_cast<Core*>(self);
				if (slot < 0 || static_cast<size_t>(slot) >= core.ensemble.Followers().size()) return;
				cmd.candidateIndex = slot; cmd.actorEpoch = epoch;
				cmd.loadedGeneration = core.ensemble.Followers()[static_cast<size_t>(slot)].bindingGeneration;
				core.QueueGui(std::move(cmd));
			};
			ctx.fnSetEnsemblePosition = [](void* self, int slot, uint64_t token, uint64_t epoch,
			                               uint64_t generation, const Vector3& offset)
			{
				GuiCommand cmd{GuiAction::EnsemblePosition};
				cmd.candidateIndex = slot; cmd.actorToken = token; cmd.actorEpoch = epoch;
				cmd.loadedGeneration = generation; cmd.position = offset;
				static_cast<Core*>(self)->QueueGui(std::move(cmd));
			};
			ctx.fnSetEnsembleYaw = [](void* self, int slot, uint64_t token, uint64_t epoch,
			                          uint64_t generation, float yaw)
			{
				GuiCommand cmd{GuiAction::EnsembleYaw};
				cmd.candidateIndex = slot; cmd.actorToken = token; cmd.actorEpoch = epoch;
				cmd.loadedGeneration = generation; cmd.value = yaw;
				static_cast<Core*>(self)->QueueGui(std::move(cmd));
			};
			ctx.fnSetSceneArm = [](void* self, uint64_t token, uint64_t epoch, int operation, float value)
			{
				GuiCommand cmd{GuiAction::SceneArm, value};
				cmd.actorToken = token; cmd.actorEpoch = epoch; cmd.stagePresetIndex = operation;
				static_cast<Core*>(self)->QueueGui(std::move(cmd));
			};
			for (const auto& item : sceneActorRegistry.Entries())
			{
				EnsembleRuntime::ArmCalibration arm;
				ensemble.GetArmCalibration(item.token, arm);
				const bool primary = item.actor == player.controller.targetActor;
				if (primary) arm = {player.controller.wristTwistShare, player.controller.forearmAxisAdjustmentDeg, forearmAxisLocked};
				bool bound = primary;
				for (const auto& follower : ensemble.Followers())
					if (follower.player && follower.actorToken == item.token) bound = true;
				ctx.sceneArmCalibrations.push_back({item.token, arm.share, arm.degrees, arm.locked, bound, primary});
				ctx.sceneActors.push_back({item.token, FormatSceneActorLabel(item, ctx.sceneActors.size() + 1),
					item.actor == player.controller.targetActor,
                    actorModelHidden.find(item.token) != actorModelHidden.end()});
			}
			auto actorLabel = [&](void* actor)
			{
				for (size_t i = 0; i < sceneActorRegistry.Entries().size(); ++i)
					if (sceneActorRegistry.Entries()[i].actor == actor) return ctx.sceneActors[i].label;
				return std::string("尚未绑定角色");
			};
			ctx.boundActorLabel = actorLabel(player.controller.currentBinding.actor);
			ctx.targetActorLabel = actorLabel(player.controller.targetActor);
			ctx.fnSelectTargetActor = [](void* self, uint64_t token, uint64_t epoch)
			{
				GuiCommand command{GuiAction::SelectTarget};
				command.actorToken = token; command.actorEpoch = epoch;
				static_cast<Core*>(self)->QueueGui(std::move(command));
			};
            ctx.fnSetActorModelHidden = [](void* self, uint64_t token, uint64_t epoch, bool hidden)
            {
                GuiCommand command{GuiAction::SetActorModelHidden};
                command.actorToken=token; command.actorEpoch=epoch; command.flag=hidden;
                static_cast<Core*>(self)->QueueGui(std::move(command));
            };
			ctx.actorPropsEditable = CanControlActorProps();
			ctx.actorProps = actorProps;
			ctx.fnScanActorProps = [](void* self) {
				auto& core = *static_cast<Core*>(self);
				core.actorPropScanRequested = true;
				core.timelinePropDiscoveryRequested = true;
			};
			for (auto& prop : ctx.actorProps)
				prop.hidden = actorPropHidden.contains(ActorPropKey(prop));
			ctx.fnSetActorPropHidden = [](void* self, uint64_t token, uint64_t epoch, const char* key, bool hidden)
			{
				GuiCommand command{GuiAction::SetActorPropHidden}; command.actorToken=token; command.actorEpoch=epoch;
				command.key=key?key:""; command.flag=hidden; static_cast<Core*>(self)->QueueGui(std::move(command));
			};
            ctx.folderLibraryRoots = folderLibraryRoots;
            ctx.folderLibraryNotice = folderLibraryNotice;
            ctx.fnAddLibraryFolder = [](void* self, const char* path) { if(path) static_cast<Core*>(self)->QueueGui({GuiAction::AddLibraryFolder,0,false,path}); };
            ctx.fnRemoveLibraryFolder = [](void* self, const char* path) { if(path) static_cast<Core*>(self)->QueueGui({GuiAction::RemoveLibraryFolder,0,false,path}); };
			ctx.statusLine = StatusSummary();
			ctx.physicsBackend = guiPhysicsBackend.load();
			ctx.costumeCaptureStatus = costumeCaptureStatus;
			ctx.fnCaptureCostumePhysics = [](void* self)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::CostumePhysicsCapture});
			};
			ctx.physicsMonitor = physicsMonitor;
			ctx.physicsLiveObservationCurrent = liveViewingConfirmed && liveOwnerToken && physicsMonitor.liveObserveOwner == liveOwnerToken;
			ctx.physicsMonitorFresh = physicsMonitor.observed && player.state == PlaybackState::Playing &&
				player.controller.targetActor && physicsMonitor.actor == reinterpret_cast<uintptr_t>(player.controller.targetActor) &&
				physicsMonitor.session == injectionSession &&
				physicsMonitor.requested == ctx.physicsBackend && physicsMonitor.live == liveTakeoverActive &&
				std::chrono::steady_clock::now() - physicsMonitorAt < std::chrono::seconds(3);
			ctx.physicsGraphCurrent = liveViewingConfirmed && liveObservation.confirmed && physicsMonitor.graphSampled &&
				physicsMonitor.graphOwner == liveOwnerToken && physicsMonitor.graphSession == injectionSession &&
				physicsMonitor.graphPhase == ((liveObservation.paused ? 1 : 0) | (liveTakeoverActive ? 2 : 0));
			ctx.placementResetExperiment = placementResetExperiment.load();
			ctx.fnSetPlacementResetExperiment = [](void* self, bool enabled)
			{ static_cast<Core*>(self)->placementResetExperiment.store(enabled); };
			ctx.beforeQuartzExperiment = guiBeforeQuartzExperiment.load();
			ctx.fnSetBeforeQuartzExperiment = [](void* self, bool enabled)
			{
				static_cast<Core*>(self)->QueueBeforeQuartzExperiment(enabled);
			};
			ctx.experimentalWaistSupport = guiExperimentalWaistSupport.load();
			ctx.fnSetExperimentalWaistSupport = [](void* self, bool enabled)
			{
				static_cast<Core*>(self)->QueueExperimentalWaistSupport(enabled);
			};
			ctx.playlistMode = static_cast<int>(playlist.mode);
			ctx.importBusy = importBusy;
			guiImportProgressSnapshot = importProgress;
			ctx.importProgress = &guiImportProgressSnapshot;
			ctx.playlistNotice = playlistNotice;
			ctx.initialPositionNotice = initialPositionNotice;
			ctx.facialWeightsNotice = facialWeightsNotice;
			ctx.fnSaveFacialWeights = [](void* self) { static_cast<Core*>(self)->QueueGui({GuiAction::SaveFacialWeights}); };
			ctx.facingNotice = facingNotice;
			ctx.footGroundingSettings = footGroundingSettings;
			ctx.footGroundingNotice = footGroundingNotice;
			ctx.fnSetFootGrounding = [](void* self, const foot_grounding::Settings& settings)
			{
				GuiCommand cmd{GuiAction::FootGroundingSettings};
				cmd.footGroundingSettings = settings;
				static_cast<Core*>(self)->QueueGui(std::move(cmd));
			};
			ctx.soleSettings = soleSettings;
			ctx.soleSnapshot = soleSnapshot;
			ctx.soleNotice = soleNotice;
			ctx.experimentalSolePitchSettings = experimentalSolePitchSettings;
			ctx.experimentalSolePitchSnapshot = experimentalSolePitchSnapshot;
			ctx.fnSetExperimentalSolePitch = [](void* self, const sole_pitch::Settings& settings)
			{
				static_cast<Core*>(self)->QueueExperimentalSolePitch(settings);
			};
			ctx.soleCalibrationGeneration = soleCalibrationGeneration;
			ctx.fnSetSoleSettings = [](void* self, const SoleMeasurementSettings& settings)
			{
				static_cast<Core*>(self)->QueueSoleSettings(settings);
			};
			ctx.fnSaveSoleSettings = [](void* self)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::SaveSoleSettings});
			};
			ctx.fnLoadSoleSettings = [](void* self)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::LoadSoleSettings});
			};
			ctx.fnSetInitialPosition = [](void* self, const Vector3& offset)
			{
				static_cast<Core*>(self)->QueueInitialPosition(offset);
			};
			ctx.fnSetInitialYaw = [](void* self, float yaw)
			{
				static_cast<Core*>(self)->QueueInitialYaw(yaw);
			};
			ctx.fnSaveInitialPosition = [](void* self)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::SaveInitialPosition});
			};
			ctx.fnFaceCamera = [](void* self) { static_cast<Core*>(self)->QueueFaceCamera(); };
			ctx.fnPickFile = fnPickFile;
			ctx.fnBeginPickFile = fnBeginPickFile;
			ctx.fnPollPickFile = fnPollPickFile;
			ctx.fnPlaylistAction = [](void* self, int action, const char* key, int value)
			{
				auto& c = *static_cast<Core*>(self);
				GuiAction command;
				switch (static_cast<GuiPlaylistAction>(action))
				{
				case GuiPlaylistAction::Move: command = GuiAction::Move; break;
				case GuiPlaylistAction::SaveList: command = GuiAction::SaveList; break;
				case GuiPlaylistAction::LoadList: command = GuiAction::LoadList; break;
				case GuiPlaylistAction::SetMode: command = GuiAction::Mode; break;
				case GuiPlaylistAction::DeleteFiles: command = GuiAction::DeleteFiles; break;
				default: return;
				}
				std::string path = key ? key : "";
				// File-dialog paths already use UTF-8. Do not convert through ACP.
				GuiCommand queued{command, static_cast<float>(value), command == GuiAction::DeleteFiles && value == 1, path};
				queued.libraryRevision = c.libraryRevision;
				c.QueueGui(std::move(queued));
			};
			ctx.fnImportMotion = [](void* self, const MotionImportRequest& request)
			{
				GuiCommand cmd{GuiAction::Import};
				cmd.import = request;
				static_cast<Core*>(self)->QueueGui(std::move(cmd));
			};
			ctx.fnSetMuted = [](void* self, bool value)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::Mute, 0, value});
			};
			ctx.fnSetSpeed = [](void* self, float value)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::Speed, value});
			};
			ctx.fnSetMusicVolume = [](void* self, float value)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::MusicVolume, value});
			};
			ctx.fnSaveMusicVolume = [](void* self) { static_cast<Core*>(self)->QueueGui({GuiAction::SaveMusicVolume}); };
			ctx.musicVolumeSupport = player.fnAudioVolumeSupport ? player.fnAudioVolumeSupport() : 0;
			ctx.musicVolumeNotice = musicVolumeNotice;
			ctx.fnSeekFrame = [](void* self, int64_t frame) { static_cast<Core*>(self)->QueueSeekFrame(frame); };
			ctx.fnStepFrame = [](void* self, int delta) { static_cast<Core*>(self)->QueueStepFrame(delta); };
			ctx.fnReloadMotion = [](void* self) { static_cast<Core*>(self)->QueueReloadMotion(); };
			ctx.knownActorCount = KnownActorCount();
			ctx.fnClearTargetActor = [](void* self)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::ClearTarget});
			};
			ctx.fnNextTargetActor = [](void* self)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::NextTarget});
			};
			ctx.fnPickFocusedActor = [](void* self)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::PickTarget});
			};
			ctx.fnSelectMotion = [](void* self, int index, bool autoplay)
			{
				static_cast<Core*>(self)->QueueSelectMotion(index, autoplay);
				return true;
			};
			ctx.fnCycleMotion = [](void* self, int delta)
			{
				static_cast<Core*>(self)->QueueCycleMotion(delta);
				return true;
			};
			ctx.fnPlay = [](void* self) { static_cast<Core*>(self)->QueuePlay(); };
			ctx.fnPause = [](void* self) { static_cast<Core*>(self)->QueuePause(); };
			ctx.fnResume = [](void* self) { static_cast<Core*>(self)->QueueResume(); };
			ctx.fnStop = [](void* self) { static_cast<Core*>(self)->QueueStop(); };
			ctx.fnSeek = [](void* self, float seconds) { static_cast<Core*>(self)->QueueSeek(seconds); };
			ctx.fnSetPhysicsBackend = [](void* self, int backend)
			{
				static_cast<Core*>(self)->QueuePhysicsBackend(backend);
			};
			ctx.fnScrubBegin = [](void* self, float seconds) { static_cast<Core*>(self)->QueueScrubBegin(seconds); };
			ctx.fnScrubUpdate = [](void* self, float seconds) { static_cast<Core*>(self)->QueueScrubUpdate(seconds); };
			ctx.fnScrubEnd = [](void* self, float seconds) { static_cast<Core*>(self)->QueueScrubEnd(seconds); };
#ifdef GKMOTION_SCRUB_TRACE
			ctx.fnProbe = [](void* self, const char* line)
			{
				static_cast<Core*>(self)->LogInfo(line ? line : "");
			};
#endif
			ctx.fnReloadOverrides = [](void* self)
			{
				static_cast<Core*>(self)->LoadOverrides(true);
			};
			ctx.fnToggleOverrides = [](void* self)
			{
				return static_cast<Core*>(self)->ToggleOverrides();
			};
			ctx.fnCycleGaze = [](void* self)
			{
				return static_cast<Core*>(self)->CycleGazeMode();
			};
			ctx.fnRefreshMotions = [](void* self)
			{
				static_cast<Core*>(self)->QueueGui({GuiAction::Refresh});
				return true;
			};
			ctx.fnSetBoneOverride = [](void* self, int hid, const char* name, float pitch, float yaw, float roll,
			                           bool world, bool enabled, bool symmetrical)
			{
				static_cast<Core*>(self)->SetLiveBoneOverride(hid, name, pitch, yaw, roll, world, enabled, symmetrical);
			};
			ctx.fnResetBoneOverride = [](void* self, int hid, const char* name, bool symmetrical)
			{
				static_cast<Core*>(self)->ResetLiveBoneOverride(hid, name, symmetrical);
			};
			ctx.fnResetAllOverrides = [](void* self)
			{
				static_cast<Core*>(self)->ResetAllLiveOverrides();
			};
			ctx.fnSaveOverridesToMotion = [](void* self)
			{
				return static_cast<Core*>(self)->SaveLiveOverridesToMotion();
			};
			ctx.fnSaveOverridesToGlobal = [](void* self)
			{
				return static_cast<Core*>(self)->SaveLiveOverridesToGlobal();
			};
			ctx.fnGetBoneOverride = [](void* self, int hid, const char* name, float* outPitch, float* outYaw,
			                           float* outRoll, bool* outWorld, bool* outEnabled)
			{
				return static_cast<Core*>(self)->GetLiveBoneOverride(hid, name, outPitch, outYaw, outRoll, outWorld,
				                                                     outEnabled);
			};
			ctx.stageSettings = stageManager.settings;
			ctx.stageCandidates = stageManager.candidates;
			ctx.stageSceneName = stageManager.currentSceneName;
			ctx.stageMountedKey = stageManager.mountedStageKey;
			ctx.stageStatusNotice = stageManager.statusNotice;
			ctx.stageLoadNotice = stageLoadNotice;
			ctx.stageLightingNotice = stageManager.lightingStatusNotice;
			ctx.nativeLiveCatalogNotice = nativeLiveCatalogNotice;
			ctx.fnSetStageLoadReplacement = [](void* self, const char* key)
			{
				static_cast<Core*>(self)->QueueStageLoadReplacement(key ? key : "");
			};
			ctx.fnSetLiveLightingPreference = [](void* self, const stage_light::Settings& lighting)
			{
				static_cast<Core*>(self)->QueueLiveLightingPreference(lighting);
			};
			ctx.fnSetStageSettings = [](void* self, const StageSettings& settings)
			{
				static_cast<Core*>(self)->QueueStageSettings(settings);
			};
			ctx.fnSetStagePreset = [](void* self, int presetIndex)
			{
				static_cast<Core*>(self)->QueueStagePreset(presetIndex);
			};
			ctx.fnToggleStageCandidate = [](void* self, int index, bool active)
			{
				static_cast<Core*>(self)->QueueToggleStageCandidate(index, active);
			};
			ctx.fnScanStageCandidates = [](void* self)
			{
				static_cast<Core*>(self)->QueueScanStageCandidates();
			};
			ctx.fnMountCustomStage = [](void* self, const char* key)
			{
				static_cast<Core*>(self)->QueueMountCustomStage(key ? key : "");
			};
			ctx.fnUnloadCustomStage = [](void* self)
			{
				static_cast<Core*>(self)->QueueUnloadCustomStage();
			};
			ctx.fnRestoreCameraSkybox = [](void* self)
			{
				static_cast<Core*>(self)->QueueRestoreCameraSkybox();
			};
			ctx.self = this;
			return ctx;
		}

	private:
		void NotifyMotionPlaying(bool playing) const
		{
			if (fnNotifyMotionPlaying) fnNotifyMotionPlaying(playing);
		}

		void LogInfo(const std::string& message) const
		{
			if (fnLogInfo) fnLogInfo("%s", message.c_str());
		}

		void LogWarn(const std::string& message) const
		{
			if (fnLogWarn) fnLogWarn("%s", message.c_str());
		}

		// Release builds compile this to nothing (GAKUMOTION_LOG_FLOOR), which is
		// exactly what a scene-selection trace should do.
		void LogDebug(const std::string& message) const
		{
			GM_DEBUG("%s", message.c_str());
		}

		// 相对路径一律相对 localRoot 解析；绝对路径原样返回
		std::string ResolvePath(const std::string& candidate, const std::string& fallback) const
		{
			return dataLayout.ResolveOverride(candidate, fallback);
		}

		// 生成「不启用」的全局覆盖模板，便于用户发现该能力
		bool EnsureGlobalOverrideTemplate()
		{
			std::error_code ec;
			if (std::filesystem::exists(MotionPathFromUtf8(globalOverridePath), ec)) return false;

			std::filesystem::create_directories(MotionPathFromUtf8(configRoot), ec);
			std::ofstream out(MotionPathFromUtf8(globalOverridePath), std::ios::binary);
			if (!out.is_open()) return false;
			out <<
				"// GakuMotion 全局骨骼旋转覆盖表（热加载）\n"
				"// space=local: R = Q_actor * (R_vmd * R_rest) * Q_offset（默认，骨骼局部空间）\n"
				"// space=world: R = Q_offset * Q_actor * (R_vmd * R_rest)（世界空间左乘）\n"
				"// euler_deg 顺序为 [pitch(X), yaw(Y), roll(Z)]，单位为度。\n"
				"{\n"
				"  \"enabled\": false,\n"
				"  \"overrides\": [\n"
				"    { \"bone\": \"LeftUpperArm\", \"humanoid_id\": 13, \"enabled\": true,\n"
				"      \"space\": \"local\", \"euler_deg\": [-6.0, 0.0, 4.0] },\n"
				"    { \"bone\": \"RightUpperArm\", \"humanoid_id\": 14, \"enabled\": true,\n"
				"      \"space\": \"local\", \"euler_deg\": [-6.0, 0.0, -4.0] }\n"
				"  ]\n"
				"}\n";
			out.close();
			return true;
		}
	};

	// -----------------------------------------------------------------------------
	// 便捷自由函数（保持既有调用契约不变：插件侧仍可自由函数调用）
	// -----------------------------------------------------------------------------
	inline void Initialize(const std::string& rootPath)
	{
		Core::Instance().Initialize(rootPath);
	}

	inline void OnLateUpdate(void* actor, void* animator = nullptr, void* playableDirector = nullptr,
	                         float deltaTime = 0.0333f, bool advanceClock = true,
	                         float cameraDeltaTime = -1.0f, uint64_t physicalFrame = 0, bool limitPoseAdvance = false)
	{
		Core::Instance().OnLateUpdate(actor, animator, playableDirector, deltaTime, advanceClock,
		                             cameraDeltaTime, physicalFrame, limitPoseAdvance);
	}

	inline void OnLookAtUpdate(void* lookAtController, void* cameraTransform)
	{
		Core::Instance().OnLookAtUpdate(lookAtController, cameraTransform);
	}

	inline void OnActorChanged(void* newActor)
	{
		Core::Instance().OnActorChanged(newActor);
	}
} // namespace GakuMotion

using GakuMotion::VmdProbeInfo;

#include "core/GkCoreFootGrounding.inl"
