// Standalone compile & contract proof for src/plugin/GkAutoToolsAdapter.hpp.
// Must compile with ONLY -I<src> -I<include> (NO GakuMotion.hpp, NO KineTexture).

#include "plugin/GkAutoToolsAdapter.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
	int g_pass = 0;
	int g_fail = 0;

	void Check(bool cond, const std::string& msg)
	{
		if (cond)
		{
			++g_pass;
		}
		else
		{
			++g_fail;
			std::printf("  [FAIL] %s\n", msg.c_str());
		}
	}

	template <size_t N>
	void CopyStr(char (&dst)[N], const std::string& src) noexcept
	{
		std::snprintf(dst, N, "%s", src.c_str());
	}

	struct MockEnvironment
	{
		static inline MockEnvironment* current = nullptr;

		std::mutex mutex;
		bool registryAvailable{false};
		bool domainServicesAvailable{false};
		bool asyncWorkerComplete{true};
		bool forceSyncSubmitError{false};
		GakuMotion::control::v1::Error forcedSubmitError{GakuMotion::control::v1::Error::Ok};
		bool keepTicketPendingForever{false};

		std::vector<GakuAutoToolsToolDescV1> tools;
		int unregisterOwnerCalls{0};
		std::string lastUnregisteredOwner;

		GakuMotion::control::v1::State controlState{};
		std::vector<GakuMotion::control::v1::TrackInfo> tracks;
		GakuMotion::control::v1::FormationState formationState{};
		std::vector<GakuMotion::control::v1::FormationSlot> formationSlots;
		GakuMotion::control::v1::CameraState cameraState{};
		GakuMotion::control::v1::StageState stageState{};
		std::vector<GakuMotion::control::v1::FacialState> facialStates;
		GakuMotion::control::v1::BoneState boneState{};
		std::vector<GakuMotion::control::v1::BoneOverrideItem> boneItems;
		GakuMotion::control::v1::GazeState gazeState{};
		GakuMotion::control::v1::StudioState studioState{};
		GakuMotion::control::v1::ExperimentState experimentState{};

		int refreshCalls{0};
		int reloadCalls{0};
		int cycleCalls{0};
		int32_t lastCycleDelta{0};
		int64_t lastSeekFrame{-1};
		int32_t lastStepDelta{0};
		uint32_t lastCommandFlags{0};
		uint64_t lastCommandFieldMask{0};
		int boneReloadCalls{0};
		int boneSaveMotionCalls{0};
		int boneSaveGlobalCalls{0};

		struct TicketRecord
		{
			GakuMotion::control::v1::Result result{};
			int pollsRemaining{0};
		};
		uint64_t nextTicket{1};
		std::map<uint64_t, TicketRecord> tickets;
		std::atomic<int> submitCalls{0};
		std::atomic<int> pollCalls{0};
		std::atomic<int> releaseCalls{0};

		// SceneNodes mock
		GakuMotion::scene_nodes::v1::State snState{};
		std::vector<GakuMotion::scene_nodes::v1::Node> snNodes;
		uint64_t snLease{0};

		// Actor / Clock / Diagnostics mocks
		GakuMotionActorSnapshot actorSnap{};
		GakuMotionClockSnapshotV1 clockSnap{};
		GakuMotionCameraSampleV1 camSample{};
		GakuMotionPhysicsDiagSummaryV1 physSummary{};
		std::vector<GakuMotionPhysicsDiagSlotV1> physSlots;
		GakuMotionFaceDiagHeaderV1 faceHeader{};
		std::vector<GakuFaceChannelDiagnostic> faceChannels;
		GakuMotionBurstSummaryV1 burstSummary{};
		std::vector<GakuMotionBurstSlotV1> burstSlots;
		int dumpTraceCalls{0};

		MockEnvironment()
		{
			controlState.apiVersion = GakuMotion::control::v1::Version;
			controlState.structSize = sizeof(controlState);
			controlState.session = 10;
			controlState.motionGeneration = 20;
			controlState.libraryRevision = 30;
			controlState.formationRevision = 40;
			controlState.actorEpoch = 50;
			controlState.available = 1;
			controlState.formationActive = 1;
			controlState.playback = static_cast<uint32_t>(GakuMotion::control::v1::Playback::Preview);
			controlState.duration = 90.0f;
			controlState.totalFrames = 2700;
			controlState.fps = 30.0f;
			controlState.speed = 1.0f;
			controlState.cameraAvailable = 1;
			CopyStr(controlState.loadedMotionKey, "track_alpha");

			GakuMotion::control::v1::TrackInfo t0{};
			t0.apiVersion = GakuMotion::control::v1::Version;
			t0.structSize = sizeof(t0);
			CopyStr(t0.key, "track_alpha");
			CopyStr(t0.title, "Alpha");
			CopyStr(t0.subtitle, "Test");
			t0.durationSeconds = 90.0f;
			t0.totalFrames = 2700;
			t0.fps = 30.0f;
			t0.isGroup = 1;
			t0.positionCount = 3;
			t0.hasAudio = 1;
			tracks.push_back(t0);
			GakuMotion::control::v1::TrackInfo t1{};
			t1.apiVersion = GakuMotion::control::v1::Version;
			t1.structSize = sizeof(t1);
			CopyStr(t1.key, "track_beta");
			CopyStr(t1.title, "Beta Dance");
			CopyStr(t1.subtitle, "Solo");
			t1.durationSeconds = 60.0f;
			t1.totalFrames = 1800;
			t1.fps = 30.0f;
			t1.isGroup = 0;
			t1.positionCount = 1;
			t1.hasAudio = 1;
			tracks.push_back(t1);
			controlState.motionCount = static_cast<uint32_t>(tracks.size());
			controlState.musicVolume = 0.8f;
			controlState.playMode = static_cast<uint32_t>(GakuMotion::control::v1::PlayMode::SingleLoop);

			formationState.apiVersion = GakuMotion::control::v1::Version;
			formationState.structSize = sizeof(formationState);
			formationState.revision = 40;
			formationState.actorEpoch = 50;
			formationState.active = 1;
			formationState.available = 1;
			formationState.verified = 1;
			formationState.isGroupSong = 1;
			formationState.trackPositionCount = 3;
			formationState.slotCount = 2;
			formationState.selectedSlotIndex = 0;

			for (int i = 0; i < 2; ++i)
			{
				GakuMotion::control::v1::FormationSlot s{};
				s.apiVersion = GakuMotion::control::v1::Version;
				s.structSize = sizeof(s);
				s.slotIndex = i;
				s.sourceSlotIndex = i;
				s.occupied = 1;
				s.actorToken = static_cast<uint64_t>(100 + i);
				s.actorInstanceId = 1000 + i;
				CopyStr(s.character, i == 0 ? "hski" : "ttmr");
				CopyStr(s.displayName, i == 0 ? "Saki" : "Temari");
				CopyStr(s.physicsBackend, "native");
				formationSlots.push_back(s);
			}

			cameraState.apiVersion = GakuMotion::control::v1::Version;
			cameraState.structSize = sizeof(cameraState);
			cameraState.available = 1;
			cameraState.config.enabled = 1;
			cameraState.config.mode = 2;
			cameraState.config.followBehavior = 1;
			cameraState.config.followTarget = 1;
			cameraState.config.followRate = {0.25f, 0.35f, 0.45f};

			stageState.apiVersion = GakuMotion::control::v1::Version;
			stageState.structSize = sizeof(stageState);
			stageState.lightingEffectsEnabled = 1;
			CopyStr(stageState.sceneName, "Photography");

			for (int i = 0; i < 2; ++i)
			{
				GakuMotion::control::v1::FacialState fs{};
				fs.apiVersion = GakuMotion::control::v1::Version;
				fs.structSize = sizeof(fs);
				fs.slotIndex = i;
				facialStates.push_back(fs);
			}

			boneState.apiVersion = GakuMotion::control::v1::Version;
			boneState.structSize = sizeof(boneState);
			boneState.revision = 1;
			boneState.masterEnabled = 1;

			gazeState.apiVersion = GakuMotion::control::v1::Version;
			gazeState.structSize = sizeof(gazeState);

			studioState.apiVersion = GakuMotion::control::v1::Version;
			studioState.structSize = sizeof(studioState);
			studioState.revision = 1;

			experimentState.apiVersion = GakuMotion::control::v1::Version;
			experimentState.structSize = sizeof(experimentState);
			experimentState.secondaryPhysicsBackend = 2;
			experimentState.beforeQuartzExperiment = 1;
			experimentState.preserveAnimator = 0;
			experimentState.effectiveMikuMouthFit = 1;
			experimentState.waistSupport = 1;
			experimentState.selectedMouthWeight = 1.0f;

			snState.apiVersion = GakuMotion::scene_nodes::v1::Version;
			snState.structSize = sizeof(snState);
			snState.available = 1;
			snState.ready = 1;
			snState.count = 1;
			snState.status = GakuMotion::scene_nodes::v1::Status::Ok;
			snState.catalogRevision = 7;

			GakuMotion::scene_nodes::v1::Node n{};
			n.apiVersion = GakuMotion::scene_nodes::v1::Version;
			n.structSize = sizeof(n);
			n.handle = 5001;
			n.ordinal = 0;
			n.active = 1;
			CopyStr(n.name, "Banner");
			snNodes.push_back(n);

			actorSnap.abiVersion = GAKU_MOTION_ACTOR_VERSION;
			actorSnap.structSize = sizeof(actorSnap);
			actorSnap.actorToken = 100;
			CopyStr(actorSnap.character, "hski");
			CopyStr(actorSnap.displayName, "Saki");
			CopyStr(actorSnap.faceName, "face_saki");

			clockSnap.abiVersion = GAKU_MOTION_CLOCK_VERSION;
			clockSnap.structSize = sizeof(clockSnap);
			clockSnap.playbackState = 3;
			clockSnap.currentTimeSeconds = 1.5;
			clockSnap.timelineDurationSeconds = 90.0;
			clockSnap.playbackSpeed = 1.0f;
			CopyStr(clockSnap.trackTitle, "Alpha");

			camSample.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			camSample.structSize = sizeof(camSample);
			camSample.hasOutput = 1;
			camSample.position[0] = 1.0f;
			camSample.position[1] = 2.0f;
			camSample.position[2] = 3.0f;
			camSample.fov = 40.0f;

			physSummary.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			physSummary.structSize = sizeof(physSummary);
			physSummary.available = 1;
			physSummary.formationActive = 1;
			physSummary.selectedSlotIndex = 0;
			physSummary.primarySlotIndex = 0;
			physSummary.slotCount = 1;
			CopyStr(physSummary.reason, "native");
			physSummary.primary.actor = 0x1234;
			physSummary.primary.solved_bones = 18;

			GakuMotionPhysicsDiagSlotV1 ps{};
			ps.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			ps.structSize = sizeof(ps);
			ps.slotIndex = 0;
			ps.occupied = 1;
			ps.available = 1;
			ps.actorToken = 100;
			CopyStr(ps.character, "hski");
			CopyStr(ps.reason, "native");
			ps.snapshot = physSummary.primary;
			physSlots.push_back(ps);

			faceHeader.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			faceHeader.structSize = sizeof(faceHeader);
			faceHeader.available = 1;
			faceHeader.status = GAKU_FACE_BOUND;
			faceHeader.totalChannelCount = 1;
			faceHeader.matchedCount = 1;
			faceHeader.emittedCount = 1;
			faceHeader.actor = 0x1234;
			faceHeader.resolvedSlotIndex = 0;
			GakuFaceChannelDiagnostic fc{};
			CopyStr(fc.name, "mouth_a");
			fc.index = 1;
			fc.target = 0.5f;
			fc.after = 0.4f;
			faceChannels.push_back(fc);

			burstSummary.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			burstSummary.structSize = sizeof(burstSummary);
			burstSummary.available = 1;
			burstSummary.multiMode = 1;
			burstSummary.beforeQuartz = 1;
			burstSummary.requestedBackend = 2;
			burstSummary.actualBackend = 2;
			burstSummary.multiSlotCount = 1;
			CopyStr(burstSummary.primaryReason, "native");
			CopyStr(burstSummary.multiReason, "native");
			burstSummary.primaryStatus.state = GBB_STATE_INJECTING;
			burstSummary.primaryStatus.writes = 10;
			burstSummary.primaryStatus.injected = 1;

			GakuMotionBurstSlotV1 bs{};
			bs.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			bs.structSize = sizeof(bs);
			bs.slotIndex = 0;
			bs.token = 100;
			bs.actor = 0x1234;
			CopyStr(bs.reason, "native");
			bs.status = burstSummary.primaryStatus;
			burstSlots.push_back(bs);
		}

		const GakuAutoToolsToolDescV1* FindTool(const char* name) const
		{
			for (const auto& t : tools)
			{
				if (t.name && std::strcmp(t.name, name) == 0) return &t;
			}
			return nullptr;
		}

		GakuMotion::jsonlite::Value CallTool(const char* name, const std::string& args = "{}", bool expectOk = true) const
		{
			const auto* tool = FindTool(name);
			Check(tool != nullptr, std::string("tool registered: ") + name);
			if (!tool) return {};
			std::string buf(16384, '\0');
			uint32_t req = 0;
			GakuStatus st = tool->invoke(tool->userData, args.c_str(), static_cast<uint32_t>(buf.size()), buf.data(), &req);
			if (st == GAKU_E_SIZE && req > 0)
			{
				buf.assign(req, '\0');
				st = tool->invoke(tool->userData, args.c_str(), req, buf.data(), &req);
			}
			Check(st == GAKU_OK && req > 0, std::string(name) + " invoke returned GAKU_OK");
			buf.resize(req > 0 ? req - 1 : 0);
			GakuMotion::jsonlite::Value out;
			std::string err;
			Check(GakuMotion::jsonlite::ParseText(buf, out, err), std::string(name) + " valid JSON: " + err);
			if (expectOk)
			{
				Check(out.BoolPath("ok", false), std::string(name) + " returned ok=true");
			}
			return out;
		}

		GakuStatus QueryService(const char* name, uint32_t version, uint32_t size, void* out)
		{
			if (!name || !out) return GAKU_E_INVALID_ARGUMENT;

			if (std::strcmp(name, GAKU_SERVICE_AUTOTOOLS_REGISTRY) == 0)
			{
				if (!registryAvailable) return GAKU_E_UNAVAILABLE;
				if (version != GAKU_AUTOTOOLS_REGISTRY_VERSION) return GAKU_E_VERSION;
				if (size < sizeof(GakuAutoToolsRegistryV1)) return GAKU_E_SIZE;
				GakuAutoToolsRegistryV1 reg{};
				reg.abiVersion = GAKU_AUTOTOOLS_REGISTRY_VERSION;
				reg.structSize = sizeof(reg);
				reg.context = this;
				reg.registerTool = [](void* ctx, const GakuAutoToolsToolDescV1* desc) -> GakuStatus
				{
					auto* env = static_cast<MockEnvironment*>(ctx);
					if (!env || !desc || !desc->name || !desc->invoke) return GAKU_E_INVALID_ARGUMENT;
					env->tools.push_back(*desc);
					return GAKU_OK;
				};
				reg.unregisterOwner = [](void* ctx, const char* owner) -> GakuStatus
				{
					auto* env = static_cast<MockEnvironment*>(ctx);
					if (!env || !owner) return GAKU_E_INVALID_ARGUMENT;
					++env->unregisterOwnerCalls;
					env->lastUnregisteredOwner = owner;
					std::erase_if(env->tools, [&](const GakuAutoToolsToolDescV1& d) {
						return d.ownerPluginId && std::strcmp(d.ownerPluginId, owner) == 0;
					});
					return GAKU_OK;
				};
				*static_cast<GakuAutoToolsRegistryV1*>(out) = reg;
				return GAKU_OK;
			}

			if (!domainServicesAvailable) return GAKU_E_UNAVAILABLE;

			if (std::strcmp(name, GakuMotion::control::v1::ServiceName) == 0)
			{
				using namespace GakuMotion::control::v1;
				if (version != Version) return GAKU_E_VERSION;
				if (size < sizeof(Api)) return GAKU_E_SIZE;
				Api api{};
				api.apiVersion = Version;
				api.structSize = sizeof(api);
				api.getState = [](uint32_t sz, State* s) -> Error {
					auto* e = current;
					if (!e || !s) return Error::InvalidArgument;
					if (sz != sizeof(State)) return Error::SizeMismatch;
					std::lock_guard<std::mutex> lock(e->mutex);
					*s = e->controlState;
					return Error::Ok;
				};
				api.getTrack = [](uint64_t rev, uint32_t idx, uint32_t sz, TrackInfo* t) -> Error {
					auto* e = current;
					if (!e || !t) return Error::InvalidArgument;
					if (sz != sizeof(TrackInfo)) return Error::SizeMismatch;
					std::lock_guard<std::mutex> lock(e->mutex);
					if (rev != e->controlState.libraryRevision) return Error::StaleMotion;
					if (idx >= e->tracks.size()) return Error::NotFound;
					*t = e->tracks[idx];
					return Error::Ok;
				};
				api.getFormation = [](uint32_t sz, FormationState* f) -> Error {
					auto* e = current;
					if (!e || !f) return Error::InvalidArgument;
					if (sz != sizeof(FormationState)) return Error::SizeMismatch;
					std::lock_guard<std::mutex> lock(e->mutex);
					*f = e->formationState;
					return Error::Ok;
				};
				api.getFormationSlot = [](uint64_t rev, uint32_t idx, uint32_t sz, FormationSlot* s) -> Error {
					auto* e = current;
					if (!e || !s) return Error::InvalidArgument;
					if (sz != sizeof(FormationSlot)) return Error::SizeMismatch;
					std::lock_guard<std::mutex> lock(e->mutex);
					if (rev != e->formationState.revision) return Error::StaleMotion;
					if (idx >= e->formationSlots.size()) return Error::NotFound;
					*s = e->formationSlots[idx];
					return Error::Ok;
				};
				api.getCamera = [](uint32_t sz, CameraState* c) -> Error {
					auto* e = current;
					if (!e || !c) return Error::InvalidArgument;
					if (sz != sizeof(CameraState)) return Error::SizeMismatch;
					std::lock_guard<std::mutex> lock(e->mutex);
					*c = e->cameraState;
					return Error::Ok;
				};
				api.getStage = [](uint32_t sz, StageState* s) -> Error {
					auto* e = current;
					if (!e || !s) return Error::InvalidArgument;
					if (sz != sizeof(StageState)) return Error::SizeMismatch;
					std::lock_guard<std::mutex> lock(e->mutex);
					*s = e->stageState;
					return Error::Ok;
				};
				api.getFacial = [](int32_t slotIndex, uint32_t sz, FacialState* f) -> Error {
					auto* e = current;
					if (!e || !f) return Error::InvalidArgument;
					if (sz != sizeof(FacialState)) return Error::SizeMismatch;
					std::lock_guard<std::mutex> lock(e->mutex);
					const int32_t resolved = (slotIndex < 0) ? e->formationState.selectedSlotIndex : slotIndex;
					if (resolved < 0 || static_cast<size_t>(resolved) >= e->facialStates.size())
						return Error::NotFound;
					*f = e->facialStates[static_cast<size_t>(resolved)];
					return Error::Ok;
				};
				api.getBoneState = [](uint32_t sz, BoneState* b) -> Error {
					auto* e = current;
					if (!e || !b) return Error::InvalidArgument;
					if (sz != sizeof(BoneState)) return Error::SizeMismatch;
					std::lock_guard<std::mutex> lock(e->mutex);
					e->boneState.effectiveCount = static_cast<uint32_t>(e->boneItems.size());
					*b = e->boneState;
					return Error::Ok;
				};
				api.getBoneOverride = [](uint64_t rev, uint32_t idx, uint32_t sz, BoneOverrideItem* b) -> Error {
					auto* e = current;
					if (!e || !b) return Error::InvalidArgument;
					if (sz != sizeof(BoneOverrideItem)) return Error::SizeMismatch;
					std::lock_guard<std::mutex> lock(e->mutex);
					if (rev != e->boneState.revision) return Error::StaleMotion;
					if (idx >= e->boneItems.size()) return Error::NotFound;
					*b = e->boneItems[idx];
					return Error::Ok;
				};
				api.getBoneByHumanoidId = [](int32_t hid, uint32_t sz, BoneOverrideItem* b) -> Error {
					auto* e = current;
					if (!e || !b) return Error::InvalidArgument;
					if (sz != sizeof(BoneOverrideItem)) return Error::SizeMismatch;
					std::lock_guard<std::mutex> lock(e->mutex);
					for (const auto& item : e->boneItems)
					{
						if (item.humanoidId == hid) { *b = item; return Error::Ok; }
					}
					return Error::NotFound;
				};
				api.getGaze = [](uint32_t sz, GazeState* g) -> Error {
					auto* e = current;
					if (!e || !g) return Error::InvalidArgument;
					if (sz != sizeof(GazeState)) return Error::SizeMismatch;
					std::lock_guard<std::mutex> lock(e->mutex);
					*g = e->gazeState;
					return Error::Ok;
				};
				api.getStudio = [](uint32_t sz, StudioState* s) -> Error {
					auto* e = current;
					if (!e || !s) return Error::InvalidArgument;
					if (sz != sizeof(StudioState)) return Error::SizeMismatch;
					std::lock_guard<std::mutex> lock(e->mutex);
					*s = e->studioState;
					return Error::Ok;
				};
				api.getExperiments = [](uint32_t sz, ExperimentState* ex) -> Error {
					auto* e = current;
					if (!e || !ex) return Error::InvalidArgument;
					if (sz != sizeof(ExperimentState)) return Error::SizeMismatch;
					std::lock_guard<std::mutex> lock(e->mutex);
					*ex = e->experimentState;
					return Error::Ok;
				};
				api.submit = [](const Command* cmd, uint64_t* ticket) -> Error {
					auto* e = current;
					if (!e || !cmd || !ticket) return Error::InvalidArgument;
					e->submitCalls.fetch_add(1, std::memory_order_relaxed);
					std::lock_guard<std::mutex> lock(e->mutex);
					if (e->forceSyncSubmitError)
					{
						*ticket = 0;
						return e->forcedSubmitError;
					}
					const uint64_t tk = e->nextTicket++;
					*ticket = tk;
					TicketRecord rec{};
					rec.result.apiVersion = Version;
					rec.result.structSize = sizeof(Result);
					rec.result.ticket = tk;
					rec.result.status = Error::Pending;
					rec.pollsRemaining = e->keepTicketPendingForever ? 1000000 : (e->asyncWorkerComplete ? 2 : 0);
					e->lastCommandFlags = cmd->flags;
					e->lastCommandFieldMask = cmd->fieldMask;

					// Apply command side effects to mock state
					switch (cmd->kind)
					{
					case CommandKind::Load:
						CopyStr(e->controlState.loadedMotionKey, cmd->load.motionKey);
						e->controlState.playback = static_cast<uint32_t>(
							(cmd->flags & CommandFlag_Autoplay) ? Playback::Playing : Playback::Preview);
						break;
					case CommandKind::Play:
						e->controlState.playback = static_cast<uint32_t>(Playback::Playing);
						break;
					case CommandKind::Pause:
						e->controlState.playback = static_cast<uint32_t>(Playback::Paused);
						break;
					case CommandKind::Stop:
						e->controlState.playback = static_cast<uint32_t>(Playback::Stopped);
						break;
					case CommandKind::Reload:
						++e->reloadCalls;
						e->controlState.playback = static_cast<uint32_t>(Playback::Paused);
						break;
					case CommandKind::Cycle:
						++e->cycleCalls;
						e->lastCycleDelta = cmd->transport.delta;
						break;
					case CommandKind::Seek:
						e->controlState.time = cmd->transport.value;
						break;
					case CommandKind::SeekFrame:
						e->lastSeekFrame = cmd->transport.frame;
						e->controlState.playback = static_cast<uint32_t>(Playback::Paused);
						e->controlState.time = static_cast<float>(cmd->transport.frame) / e->controlState.fps;
						break;
					case CommandKind::StepFrame:
						e->lastStepDelta = cmd->transport.delta;
						e->controlState.playback = static_cast<uint32_t>(Playback::Paused);
						break;
					case CommandKind::Speed:
						e->controlState.speed = cmd->transport.value;
						break;
					case CommandKind::SetVolume:
						e->controlState.musicVolume = cmd->transport.value;
						break;
					case CommandKind::SetPlayMode:
						e->controlState.playMode = cmd->transport.playMode;
						break;
					case CommandKind::RefreshLibrary:
						++e->refreshCalls;
						++e->controlState.libraryRevision;
						break;
					case CommandKind::SetCamera:
						e->cameraState.config = cmd->camera;
						break;
					case CommandKind::SetStage:
					{
						const uint64_t m = cmd->fieldMask ? cmd->fieldMask : StageField_All;
						if (m & StageField_HideBackground) e->stageState.hideBackground = cmd->stage.visual.hideBackground;
						if (m & StageField_GreenScreenActive) e->stageState.greenScreenActive = cmd->stage.visual.greenScreenActive;
						if (m & StageField_GreenScreenColor)
						{
							for (int i = 0; i < 4; ++i) e->stageState.greenScreenColor[i] = cmd->stage.visual.greenScreenColor[i];
						}
						if (m & StageField_OverrideCameraClear) e->stageState.overrideCameraClear = cmd->stage.visual.overrideCameraClear;
						if (m & StageField_LightingEffectsEnabled) e->stageState.lightingEffectsEnabled = cmd->stage.visual.lightingEffectsEnabled;
						if (m & StageField_CustomNodeControl) e->stageState.customNodeControl = cmd->stage.visual.customNodeControl;
						break;
					}
					case CommandKind::SetStageLoadReplacement:
						CopyStr(e->stageState.loadReplacementKey, cmd->stage.loadReplacementKey);
						break;
					case CommandKind::SetFacialWeights:
					case CommandKind::ResetFacialWeights:
					{
						const int32_t idx = (cmd->facial.slotIndex < 0)
							? e->formationState.selectedSlotIndex
							: cmd->facial.slotIndex;
						if (idx >= 0 && static_cast<size_t>(idx) < e->facialStates.size())
						{
							auto& fs = e->facialStates[static_cast<size_t>(idx)];
							if (cmd->kind == CommandKind::ResetFacialWeights)
							{
								fs.overall = fs.brow = fs.eye = fs.mouth = 1.0f;
							}
							else
							{
								const uint64_t m = cmd->fieldMask ? cmd->fieldMask : FacialField_All;
								if (m & FacialField_Overall) fs.overall = cmd->facial.weights.overall;
								if (m & FacialField_Brow) fs.brow = cmd->facial.weights.brow;
								if (m & FacialField_Eye) fs.eye = cmd->facial.weights.eye;
								if (m & FacialField_Mouth) fs.mouth = cmd->facial.weights.mouth;
							}
						}
						break;
					}
					case CommandKind::FormationAssignTrack:
						if (cmd->libraryRevision != e->controlState.libraryRevision ||
							cmd->formationRevision != e->formationState.revision ||
							cmd->actorEpoch != e->formationState.actorEpoch ||
							std::strcmp(cmd->load.motionKey, "synthetic-B") != 0)
							return Error::InvalidArgument;
						e->formationSlots.at(cmd->formation.slotIndex).reserved = 1;
						++e->formationState.revision;
						break;
					case CommandKind::FormationSelectSlot:
						e->formationState.selectedSlotIndex = cmd->formation.slotIndex;
						break;
					case CommandKind::FormationSwapSlots:
						std::swap(e->formationSlots[static_cast<size_t>(cmd->formation.slotIndex)],
						          e->formationSlots[static_cast<size_t>(cmd->formation.targetSlotIndex)]);
						break;
					case CommandKind::FormationSetSlotOffset:
					{
						auto& s = e->formationSlots[static_cast<size_t>(cmd->formation.slotIndex)];
						s.offset = cmd->formation.offset;
						s.yawDegrees = cmd->formation.yawDegrees;
						s.placementDirty = 1;
						++e->formationState.revision;
						break;
					}
					case CommandKind::FormationResetSlotOffset:
					{
						auto& s = e->formationSlots[static_cast<size_t>(cmd->formation.slotIndex)];
						s.offset = {};
						s.yawDegrees = 0.0f;
						s.placementDirty = 0;
						++e->formationState.revision;
						break;
					}
					case CommandKind::FormationSaveSlotOffset:
						e->formationSlots[static_cast<size_t>(cmd->formation.slotIndex)].placementDirty = 0;
						break;
					case CommandKind::FormationSetSlotSource:
						e->formationSlots[static_cast<size_t>(cmd->formation.slotIndex)].sourceSlotIndex =
							cmd->formation.sourceSlotIndex;
						++e->formationState.revision;
						break;
					case CommandKind::SetBoneOverride:
					{
						bool found = false;
						for (auto& item : e->boneItems)
						{
							if (item.humanoidId == cmd->bone.humanoidId)
							{
								item.enabled = cmd->bone.enabled;
								item.spaceWorld = cmd->bone.spaceWorld;
								item.eulerDeg = cmd->bone.eulerDeg;
								CopyStr(item.boneName, cmd->bone.boneName);
								found = true;
								break;
							}
						}
						if (!found)
						{
							BoneOverrideItem item{};
							item.apiVersion = Version;
							item.structSize = sizeof(item);
							item.humanoidId = cmd->bone.humanoidId;
							item.enabled = cmd->bone.enabled;
							item.spaceWorld = cmd->bone.spaceWorld;
							item.eulerDeg = cmd->bone.eulerDeg;
							CopyStr(item.boneName, cmd->bone.boneName);
							e->boneItems.push_back(item);
						}
						++e->boneState.revision;
						break;
					}
					case CommandKind::ResetBoneOverride:
						std::erase_if(e->boneItems, [&](const BoneOverrideItem& it) {
							return it.humanoidId == cmd->bone.humanoidId;
						});
						++e->boneState.revision;
						break;
					case CommandKind::ResetAllBoneOverrides:
						e->boneItems.clear();
						++e->boneState.revision;
						break;
					case CommandKind::SetBoneMaster:
						e->boneState.masterEnabled = cmd->bone.masterEnabled;
						++e->boneState.revision;
						break;
					case CommandKind::ReloadBoneOverrides:
						++e->boneReloadCalls;
						break;
					case CommandKind::SaveBoneOverrides:
						if (cmd->flags & CommandFlag_SaveToGlobal) ++e->boneSaveGlobalCalls;
						else ++e->boneSaveMotionCalls;
						break;
					case CommandKind::SetGaze:
					{
						const uint64_t m = cmd->fieldMask ? cmd->fieldMask : GazeField_All;
						if (m & GazeField_Mode) e->gazeState.mode = cmd->gaze.mode;
						if (m & GazeField_DesktopLookAtEnabled) e->gazeState.desktopLookAtEnabled = cmd->gaze.desktopLookAtEnabled;
						if (m & GazeField_EyeWeight) e->gazeState.eyeWeight = cmd->gaze.eyeWeight;
						if (m & GazeField_HeadWeight) e->gazeState.headWeight = cmd->gaze.headWeight;
						if (m & GazeField_BodyWeight) e->gazeState.bodyWeight = cmd->gaze.bodyWeight;
						break;
					}
					case CommandKind::SetStudio:
					{
						const uint64_t m = cmd->fieldMask ? cmd->fieldMask : StudioField_All;
						if (m == StudioField_AllLighting) e->studioState.config.lighting = cmd->studio.lighting;
						else if (m == StudioField_AllVideo) e->studioState.config.video = cmd->studio.video;
						else e->studioState.config = cmd->studio;
						++e->studioState.revision;
						break;
					}
					case CommandKind::ResetStudio:
						e->studioState.config = StudioConfig{};
						++e->studioState.revision;
						break;
					case CommandKind::SetExperiments:
					{
						const uint64_t m = cmd->fieldMask ? cmd->fieldMask : ExperimentField_All;
						if (m & ExperimentField_SecondaryPhysicsBackend)
							e->experimentState.secondaryPhysicsBackend = cmd->experiments.secondaryPhysicsBackend;
						if (m & ExperimentField_BeforeQuartzExperiment)
							e->experimentState.beforeQuartzExperiment = cmd->experiments.beforeQuartzExperiment;
						if (m & ExperimentField_PreserveAnimator)
							e->experimentState.preserveAnimator = cmd->experiments.preserveAnimator;
						if (m & ExperimentField_MikuMouthFitTri)
							e->experimentState.effectiveMikuMouthFit = (cmd->experiments.mikuMouthFitTri != 0) ? 1u : 0u;
						if (m & ExperimentField_WaistSupport)
							e->experimentState.waistSupport = cmd->experiments.waistSupport;
						if (m & ExperimentField_SelectedMouthWeight)
							e->experimentState.selectedMouthWeight = cmd->experiments.selectedMouthWeight;
						break;
					}
					default:
						break;
					}
					CopyStr(rec.result.message, "Mock command completed");
					e->tickets.emplace(tk, rec);
					return Error::Pending;
				};
				api.poll = [](uint64_t ticket, uint32_t sz, Result* r) -> Error {
					auto* e = current;
					if (!e || !r) return Error::InvalidArgument;
					if (sz != sizeof(Result)) return Error::SizeMismatch;
					e->pollCalls.fetch_add(1, std::memory_order_relaxed);
					std::lock_guard<std::mutex> lock(e->mutex);
					auto it = e->tickets.find(ticket);
					if (it == e->tickets.end()) return Error::NotFound;
					if (it->second.pollsRemaining > 0)
					{
						--it->second.pollsRemaining;
						*r = it->second.result;
						r->status = Error::Pending;
					}
					else
					{
						it->second.result.status = Error::Ok;
						*r = it->second.result;
					}
					return Error::Ok;
				};
				api.release = [](uint64_t ticket) -> Error {
					auto* e = current;
					if (!e) return Error::InvalidArgument;
					e->releaseCalls.fetch_add(1, std::memory_order_relaxed);
					std::lock_guard<std::mutex> lock(e->mutex);
					auto it = e->tickets.find(ticket);
					if (it == e->tickets.end()) return Error::NotFound;
					if (it->second.result.status == Error::Pending) return Error::Busy;
					e->tickets.erase(it);
					return Error::Ok;
				};
				*static_cast<Api*>(out) = api;
				return GAKU_OK;
			}

			if (std::strcmp(name, GakuMotion::scene_nodes::v1::ServiceName) == 0)
			{
				using namespace GakuMotion::scene_nodes::v1;
				if (version != Version) return GAKU_E_VERSION;
				if (size < sizeof(Api)) return GAKU_E_SIZE;
				Api api{};
				api.apiVersion = Version;
				api.structSize = sizeof(api);
				api.getState = [](uint32_t sz, State* s) -> Status {
					auto* e = current;
					if (!e || !s || sz != sizeof(State)) return Status::InvalidArgument;
					*s = e->snState;
					return Status::Ok;
				};
				api.getNode = [](uint64_t rev, uint32_t idx, uint32_t sz, Node* n) -> Status {
					auto* e = current;
					if (!e || !n || sz != sizeof(Node)) return Status::InvalidArgument;
					if (rev != e->snState.catalogRevision) return Status::StaleCatalog;
					if (idx >= e->snNodes.size()) return Status::InvalidArgument;
					*n = e->snNodes[idx];
					return Status::Ok;
				};
				api.acquire = [](uint64_t rev, uint64_t* lease) -> Status {
					auto* e = current;
					if (!e || !lease) return Status::InvalidArgument;
					if (rev != e->snState.catalogRevision) return Status::StaleCatalog;
					e->snLease = 99;
					e->snState.owned = 1;
					*lease = e->snLease;
					return Status::Ok;
				};
				api.apply = [](uint64_t lease, uint64_t rev, uint32_t count, const Visibility* vals) -> Status {
					auto* e = current;
					if (!e || lease != e->snLease || rev != e->snState.catalogRevision) return Status::StaleCatalog;
					for (uint32_t i = 0; i < count; ++i)
					{
						for (auto& n : e->snNodes)
							if (n.handle == vals[i].handle) n.active = vals[i].active;
					}
					return Status::Ok;
				};
				api.release = [](uint64_t lease) -> Status {
					auto* e = current;
					if (!e || lease != e->snLease) return Status::InvalidArgument;
					e->snLease = 0;
					e->snState.owned = 0;
					return Status::Ok;
				};
				*static_cast<Api*>(out) = api;
				return GAKU_OK;
			}

			if (std::strcmp(name, GAKU_MOTION_ACTOR_SERVICE) == 0)
			{
				if (version != GAKU_MOTION_ACTOR_VERSION) return GAKU_E_VERSION;
				if (size < sizeof(GakuMotionActorService)) return GAKU_E_SIZE;
				GakuMotionActorService svc{};
				svc.abiVersion = GAKU_MOTION_ACTOR_VERSION;
				svc.structSize = sizeof(svc);
				svc.getSelected = [](uint32_t sz, GakuMotionActorSnapshot* s) -> GakuStatus {
					auto* e = current;
					if (!e || !s || sz != sizeof(GakuMotionActorSnapshot)) return GAKU_E_INVALID_ARGUMENT;
					*s = e->actorSnap;
					return GAKU_OK;
				};
				*static_cast<GakuMotionActorService*>(out) = svc;
				return GAKU_OK;
			}

			if (std::strcmp(name, GAKU_SERVICE_MOTION_CLOCK) == 0)
			{
				if (version != GAKU_MOTION_CLOCK_VERSION) return GAKU_E_VERSION;
				if (size < sizeof(GakuMotionClockServiceV1)) return GAKU_E_SIZE;
				GakuMotionClockServiceV1 svc{};
				svc.abiVersion = GAKU_MOTION_CLOCK_VERSION;
				svc.structSize = sizeof(svc);
				svc.context = this;
				svc.getSnapshot = [](void* ctx, GakuMotionClockSnapshotV1* s) -> GakuStatus {
					auto* e = static_cast<MockEnvironment*>(ctx);
					if (!e || !s) return GAKU_E_INVALID_ARGUMENT;
					*s = e->clockSnap;
					return GAKU_OK;
				};
				*static_cast<GakuMotionClockServiceV1*>(out) = svc;
				return GAKU_OK;
			}

			if (std::strcmp(name, GAKU_SERVICE_MOTION_DIAGNOSTICS) == 0)
			{
				if (version != GAKU_MOTION_DIAGNOSTICS_VERSION) return GAKU_E_VERSION;
				if (size < sizeof(GakuMotionDiagnosticsServiceV1)) return GAKU_E_SIZE;
				GakuMotionDiagnosticsServiceV1 svc{};
				svc.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
				svc.structSize = sizeof(svc);
				svc.context = this;
				svc.readCameraSample = [](void* ctx, GakuMotionCameraSampleV1* s) -> GakuStatus {
					auto* e = static_cast<MockEnvironment*>(ctx);
					*s = e->camSample;
					return GAKU_OK;
				};
				svc.getPhysicsSummary = [](void* ctx, GakuMotionPhysicsDiagSummaryV1* s) -> GakuStatus {
					auto* e = static_cast<MockEnvironment*>(ctx);
					*s = e->physSummary;
					return GAKU_OK;
				};
				svc.getPhysicsSlot = [](void* ctx, uint32_t idx, GakuMotionPhysicsDiagSlotV1* s) -> GakuStatus {
					auto* e = static_cast<MockEnvironment*>(ctx);
					if (idx >= e->physSlots.size()) return GAKU_E_INVALID_ARGUMENT;
					*s = e->physSlots[idx];
					return GAKU_OK;
				};
				svc.readFaceDiagnostics = [](void* ctx, const GakuMotionFaceDiagQueryV1*,
					GakuMotionFaceDiagHeaderV1* h, uint32_t cap, GakuFaceChannelDiagnostic* ch) -> GakuStatus {
					auto* e = static_cast<MockEnvironment*>(ctx);
					*h = e->faceHeader;
					const uint32_t n = (std::min)(cap, static_cast<uint32_t>(e->faceChannels.size()));
					for (uint32_t i = 0; i < n; ++i) ch[i] = e->faceChannels[i];
					h->emittedCount = n;
					return GAKU_OK;
				};
				svc.getBurstSummary = [](void* ctx, GakuMotionBurstSummaryV1* s) -> GakuStatus {
					auto* e = static_cast<MockEnvironment*>(ctx);
					*s = e->burstSummary;
					return GAKU_OK;
				};
				svc.getBurstSlot = [](void* ctx, uint32_t idx, GakuMotionBurstSlotV1* s) -> GakuStatus {
					auto* e = static_cast<MockEnvironment*>(ctx);
					if (idx >= e->burstSlots.size()) return GAKU_E_INVALID_ARGUMENT;
					*s = e->burstSlots[idx];
					return GAKU_OK;
				};
				svc.dumpBurstTrace = [](void* ctx, const wchar_t*, uint32_t cap, char* outPath) -> GakuStatus {
					auto* e = static_cast<MockEnvironment*>(ctx);
					++e->dumpTraceCalls;
					if (outPath && cap > 0) std::snprintf(outPath, cap, "%s", "mock_trace.json");
					return GAKU_OK;
				};
				*static_cast<GakuMotionDiagnosticsServiceV1*>(out) = svc;
				return GAKU_OK;
			}

			return GAKU_E_UNAVAILABLE;
		}
	};
}

int main()
{
	std::printf("[TEST] autotools_adapter_standalone\n");
	MockEnvironment env;
	MockEnvironment::current = &env;

	GakuMotion::autotools::AdapterHooks hooks;
	hooks.queryService = [&](const char* name, uint32_t version, uint32_t size, void* out) -> GakuStatus {
		return env.QueryService(name, version, size, out);
	};
	hooks.pollIntervalMs = 1;
	hooks.submitTimeoutMs = 150;
	bool auxArmed = false;
	int32_t auxSlot = -1;
	std::string auxFilter;
	uint32_t auxCalls = 0;
	hooks.readAuxPose = [&](bool arm, int32_t slot, const std::string& filter) -> std::string {
		++auxCalls;
		auxArmed = arm;
		auxSlot = slot;
		auxFilter = filter;
		return R"({"ok":true,"probe":"mock"})";
	};

	GakuMotion::autotools::Adapter adapter(hooks);

	// 1. Lazy connect: unavailable at OnRuntimeReady -> connects on OnTick
	adapter.OnRuntimeReady();
	Check(!adapter.IsConnected() && env.tools.empty(), "disconnected when registry unavailable");
	env.registryAvailable = true;
	adapter.OnTick();
	Check(adapter.IsConnected() && env.tools.size() == 17, "lazy connect registers 17 tools");

	// 2. Verify thread assignment invariant (never submit+poll on THREAD_MAIN)
	auto checkThread = [&](const char* name, uint32_t expectedThread) {
		const auto* t = env.FindTool(name);
		Check(t != nullptr && t->executionThread == expectedThread,
		      std::string(name) + " executionThread matches invariant");
	};
	checkThread("motion.status", GAKU_AUTOTOOLS_THREAD_MAIN);
	checkThread("motion.scene_nodes", GAKU_AUTOTOOLS_THREAD_MAIN);
	checkThread("diag.physics", GAKU_AUTOTOOLS_THREAD_MAIN);
	checkThread("diag.aux", GAKU_AUTOTOOLS_THREAD_MAIN);
	checkThread("diag.face", GAKU_AUTOTOOLS_THREAD_MAIN);
	checkThread("diag.burst", GAKU_AUTOTOOLS_THREAD_MAIN);
	checkThread("motion.list", GAKU_AUTOTOOLS_THREAD_ANY);
	checkThread("motion.load", GAKU_AUTOTOOLS_THREAD_ANY);
	checkThread("motion.transport", GAKU_AUTOTOOLS_THREAD_ANY);
	checkThread("motion.formation", GAKU_AUTOTOOLS_THREAD_ANY);
	checkThread("motion.experiment", GAKU_AUTOTOOLS_THREAD_ANY);
	checkThread("motion.camera", GAKU_AUTOTOOLS_THREAD_ANY);
	checkThread("motion.stage", GAKU_AUTOTOOLS_THREAD_ANY);
	checkThread("motion.facial", GAKU_AUTOTOOLS_THREAD_ANY);
	checkThread("motion.bone", GAKU_AUTOTOOLS_THREAD_ANY);
	checkThread("motion.gaze", GAKU_AUTOTOOLS_THREAD_ANY);
	checkThread("motion.studio", GAKU_AUTOTOOLS_THREAD_ANY);

	// 3. Domain services become available lazily AFTER connect
	env.domainServicesAvailable = true;

	// GAKU_E_SIZE retry check
	{
		const auto* t = env.FindTool("motion.status");
		char tiny[4]{};
		uint32_t req = 0;
		const GakuStatus st1 = t->invoke(t->userData, "{}", sizeof(tiny), tiny, &req);
		Check(st1 == GAKU_E_SIZE && req > sizeof(tiny), "motion.status returns GAKU_E_SIZE on small buffer");
	}

	// 4. Smoke all 17 tools + async Pending -> Ok polling
	const auto stRes = env.CallTool("motion.status");
	Check(stRes.BoolPath("ready", false) && stRes.FloatPath("camera.output.fov", 0.0f) == 40.0f &&
	      stRes.StringPath("actor.character", "") == "hski" &&
	      stRes.StringPath("clock.trackTitle", "") == "Alpha",
	      "motion.status combines control/v1, actor/v1, clock/v1, diagnostics/v1");

	const auto listRes = env.CallTool("motion.list");
	Check(listRes.IntPath("motionCount", 0) == 2 &&
	      listRes.FindPath("details.0.slotCount")->AsInt(0) == 3,
	      "motion.list enumerates tracks via control/v1");
	const auto listFilt = env.CallTool("motion.list", R"({"filter":"BETA","refresh":true})");
	Check(listFilt.IntPath("motionCount", 0) == 1 &&
	      listFilt.IntPath("totalMotionCount", 0) == 2 &&
	      listFilt.FindPath("motions.0")->AsString("") == "track_beta" &&
	      env.refreshCalls == 1,
	      "motion.list supports case-insensitive filter and refresh");

	// Async Pending -> Ok polling check on worker thread
	const int pollsBefore = env.pollCalls.load();
	const int relBefore = env.releaseCalls.load();
	std::thread worker([&]() {
		const auto loadRes = env.CallTool("motion.load", R"({"motion_key":"track_alpha","autoplay":true})");
		Check(loadRes.StringPath("loadedMotionKey", "") == "track_alpha" &&
		      loadRes.IntPath("playback", 0) == 1,
		      "motion.load succeeds after multi-poll async Pending -> Ok");
	});
	worker.join();
	Check(env.pollCalls.load() - pollsBefore >= 3, "SubmitControlV1AndWait polled Pending -> Ok multiple times");
	Check(env.releaseCalls.load() - relBefore == 1 && env.tickets.empty(),
	      "SubmitControlV1AndWait released terminal ticket");

	const auto loadPrev = env.CallTool("motion.load", R"({"motion_key":"track_beta","mode":"preview","autoplay":true})");
	Check(loadPrev.IntPath("playback", 0) == 3 && !loadPrev.BoolPath("autoplay", true),
	      "motion.load mode='preview' overrides autoplay");
	const auto loadPlay = env.CallTool("motion.load", R"({"motion_key":"track_alpha","mode":"play"})");
	Check(loadPlay.IntPath("playback", 0) == 1 && loadPlay.BoolPath("autoplay", false),
	      "motion.load mode='play' sets autoplay");

	// Partial camera patch preserves unpatched fields (followTarget=1, followRate=[0.25, 0.35, 0.45])
	const auto camRes = env.CallTool("motion.transport", R"({"action":"camera","camera":{"mode":1}})");
	Check(camRes.BoolPath("ok", false) &&
	      env.cameraState.config.mode == 1 &&
	      env.cameraState.config.followTarget == 1 &&
	      std::fabs(env.cameraState.config.followRate.x - 0.25f) < 1e-5f,
	      "motion.transport camera preserves existing fields via getCamera");

	// Enhanced motion.transport actions
	const auto sfRes = env.CallTool("motion.transport", R"({"action":"seek_frame","frame":45})");
	Check(sfRes.BoolPath("ok", false) && env.lastSeekFrame == 45, "motion.transport seek_frame works");
	const auto stepRes = env.CallTool("motion.transport", R"({"action":"step_frame","delta":-1})");
	Check(stepRes.BoolPath("ok", false) && env.lastStepDelta == -1, "motion.transport step_frame works");
	const auto reloadRes = env.CallTool("motion.transport", R"({"action":"reload"})");
	Check(reloadRes.BoolPath("ok", false) && env.reloadCalls == 1, "motion.transport reload works");
	const auto cycRes = env.CallTool("motion.transport", R"({"action":"cycle","delta":1})");
	Check(cycRes.BoolPath("ok", false) && env.cycleCalls == 1 && env.lastCycleDelta == 1, "motion.transport cycle works");
	const auto pmRes = env.CallTool("motion.transport", R"({"action":"play_mode","mode":"shuffle"})");
	Check(pmRes.BoolPath("ok", false) && env.controlState.playMode == 3, "motion.transport play_mode string works");
	const auto pmIntRes = env.CallTool("motion.transport", R"({"action":"play_mode","value":0})");
	Check(pmIntRes.BoolPath("ok", false) && env.controlState.playMode == 0, "motion.transport play_mode int works");
	const auto volRes = env.CallTool("motion.transport", R"({"action":"volume","value":0.35,"save":true})");
	Check(volRes.BoolPath("ok", false) && std::fabs(env.controlState.musicVolume - 0.35f) < 1e-4f &&
	      (env.lastCommandFlags & GakuMotion::control::v1::CommandFlag_Save) != 0,
	      "motion.transport volume + save works");

	// A stale slot identifier must not bind a different actor after reordering.
	Check(!env.CallTool("motion.formation", R"({"action":"assign_track","slot_index":1,"actor_instance_id":999,"motion_key":"synthetic-B"})", false).BoolPath("ok", true),
		  "secondary assignment rejects an old actor id");
	Check(!env.CallTool("motion.formation", R"({"action":"assign_track","slot_index":0,"actor_instance_id":1000,"motion_key":"synthetic-B"})", false).BoolPath("ok", true),
		  "secondary assignment protects master");
	Check(!env.CallTool("motion.formation", R"({"action":"assign_track","slot_index":1,"actor_instance_id":1001})", false).BoolPath("ok", true),
		  "secondary assignment requires key");
	Check(env.CallTool("motion.formation", R"({"action":"assign_track","slot_index":1,"actor_instance_id":1001,"motion_key":"synthetic-B"})").BoolPath("ok", false)
		  && env.formationSlots[1].reserved, "secondary assignment uses current tokens and exact key");
	// Enhanced motion.formation actions
	const auto fmRes = env.CallTool("motion.formation", R"({"action":"select_slot","slot_index":1})");
	Check(fmRes.IntPath("selectedSlotIndex", -1) == 1, "motion.formation select_slot updates slot");
	const auto fmOff = env.CallTool("motion.formation", R"({"action":"set_offset","slot_index":1,"offset":[0.2,0.1,-0.3],"yaw_degrees":45})");
	Check(fmOff.BoolPath("ok", false) && std::fabs(env.formationSlots[1].offset.x - 0.2f) < 1e-4f &&
	      std::fabs(env.formationSlots[1].yawDegrees - 45.0f) < 1e-4f,
	      "motion.formation set_offset updates slot offset and yaw");
	const auto fmSave = env.CallTool("motion.formation", R"({"action":"save_offset","slot_index":1})");
	Check(fmSave.BoolPath("ok", false) && env.formationSlots[1].placementDirty == 0,
	      "motion.formation save_offset clears dirty");
	const auto fmReset = env.CallTool("motion.formation", R"({"action":"reset_offset","slot_index":1})");
	Check(fmReset.BoolPath("ok", false) && env.formationSlots[1].offset.x == 0.0f,
	      "motion.formation reset_offset resets offset");
	const auto fmSrc = env.CallTool("motion.formation", R"({"action":"set_source","slot_index":1,"source_slot_index":2})");
	Check(fmSrc.BoolPath("ok", false) && env.formationSlots[1].sourceSlotIndex == 2,
	      "motion.formation set_source updates sourceSlotIndex");

	// New UI-semantic tools
	// 4a. motion.camera
	const auto mcRead = env.CallTool("motion.camera", "{}");
	Check(!mcRead.BoolPath("updated", true) && mcRead.StringPath("mode", "") == "hold",
	      "motion.camera {} reads current config");
	const auto mcFollow = env.CallTool("motion.camera", R"({"preset":"follow","offset":[0,0.7,2.8]})");
	Check(mcFollow.BoolPath("updated", false) && mcFollow.StringPath("preset", "") == "follow" &&
	      env.cameraState.config.mode == 2 && env.cameraState.config.followBehavior == 1 &&
	      env.cameraState.config.followActor == 1 &&
	      std::fabs(env.cameraState.config.transformFollowMove.position.z - 2.8f) < 1e-4f,
	      "motion.camera follow preset updates mode, followActor, and transformFollowMove");
	const auto mcSet = env.CallTool("motion.camera",
		R"({"preset":"look_at","follow_target":"head","slot_index":0,"fov":32,"studio_focus_mode":"fixed_distance","studio_focus_distance":3.5,"offset":[0.1,1.2,2.4],"save":true})");
	Check(mcSet.BoolPath("updated", false) && mcSet.BoolPath("saved", false) &&
	      mcSet.StringPath("preset", "") == "look_at" &&
	      mcSet.StringPath("follow_target", "") == "head" &&
	      mcSet.IntPath("slot_index", -1) == 0 &&
	      std::fabs(mcSet.FloatPath("fov", 0.0f) - 32.0f) < 1e-4f &&
	      mcSet.StringPath("studio_focus_mode", "") == "fixed_distance" &&
	      std::fabs(mcSet.FloatPath("studio_focus_distance", 0.0f) - 3.5f) < 1e-4f &&
	      env.cameraState.config.followActor == 1 &&
	      std::fabs(env.cameraState.config.transformLookAt.position.z - 2.4f) < 1e-4f &&
	      (env.lastCommandFlags & GakuMotion::control::v1::CommandFlag_Save) != 0,
	      "motion.camera look_at preset, params, offset, and save work");
	const auto mcVmd = env.CallTool("motion.camera", R"({"preset":"vmd","vmd_range_scale":0.75,"offset":[0,0.2,0]})");
	Check(mcVmd.StringPath("preset", "") == "vmd" &&
	      std::fabs(env.cameraState.config.vmdRangeScale - 0.75f) < 1e-4f &&
	      std::fabs(env.cameraState.config.transformTrack.position.y - 0.2f) < 1e-4f,
	      "motion.camera vmd preset updates vmdRangeScale and track transform");
	const auto mcGame = env.CallTool("motion.camera", R"({"preset":"game"})");
	Check(mcGame.StringPath("preset", "") == "game" && env.cameraState.config.enabled == 0,
	      "motion.camera game preset disables camera");

	// 4b. motion.stage
	const auto msRead = env.CallTool("motion.stage", "{}");
	Check(!msRead.BoolPath("updated", true) && msRead.StringPath("backdrop", "") == "native",
	      "motion.stage {} reads current stage state");
	const auto msSet = env.CallTool("motion.stage",
		R"({"backdrop":"solid_color","color_preset":"blue","lighting_effects":false,"custom_node_control":true,"load_replacement":"stage_x"})");
	Check(msSet.BoolPath("updated", false) && msSet.StringPath("backdrop", "") == "solid_color" &&
	      msSet.BoolPath("hide_background", false) && msSet.BoolPath("green_screen_active", false) &&
	      msSet.BoolPath("override_camera_clear", false) &&
	      std::fabs(env.stageState.greenScreenColor[2] - 0.85f) < 1e-4f &&
	      !msSet.BoolPath("lighting_effects", true) && msSet.BoolPath("custom_node_control", false) &&
	      msSet.StringPath("load_replacement", "") == "stage_x",
	      "motion.stage updates backdrop, preset, lighting, custom nodes, and load_replacement");

	// 4c. motion.facial
	const auto mfRead = env.CallTool("motion.facial", "{}");
	Check(!mfRead.BoolPath("updated", true) && mfRead.IntPath("slot_index", -1) == 1,
	      "motion.facial {} reads selected slot facial weights");
	const auto mfSet = env.CallTool("motion.facial", R"({"slot_index":0,"overall":1.5,"mouth":0.4,"save":true})");
	Check(mfSet.BoolPath("updated", false) && mfSet.BoolPath("saved", false) &&
	      std::fabs(mfSet.FloatPath("overall", 0.0f) - 1.5f) < 1e-4f &&
	      std::fabs(mfSet.FloatPath("mouth", 0.0f) - 0.4f) < 1e-4f &&
	      std::fabs(mfSet.FloatPath("brow", 0.0f) - 1.0f) < 1e-4f,
	      "motion.facial updates partial weights and preserves others");
	const auto mfReset = env.CallTool("motion.facial", R"({"slot_index":0,"reset":true})");
	Check(mfReset.BoolPath("updated", false) &&
	      std::fabs(mfReset.FloatPath("overall", 0.0f) - 1.0f) < 1e-4f &&
	      std::fabs(mfReset.FloatPath("mouth", 0.0f) - 1.0f) < 1e-4f,
	      "motion.facial reset restores defaults");

	// 4d. motion.bone
	const auto mbSet = env.CallTool("motion.bone",
		R"({"action":"set","bone":"leftupperarm","pitch":-10,"yaw":5,"roll":15,"space_world":true,"symmetrical":true})");
	Check(mbSet.IntPath("effective_count", 0) == 1 &&
	      mbSet.FindPath("overrides.0.humanoid_id")->AsInt(-1) == 13 &&
	      mbSet.FindPath("overrides.0.bone")->AsString("") == "LeftUpperArm" &&
	      mbSet.FindPath("overrides.0.space_world")->AsBool(false) &&
	      (env.lastCommandFlags & GakuMotion::control::v1::CommandFlag_Symmetrical) != 0,
	      "motion.bone set resolves case-insensitive bone name and flags");
	const auto mbMaster = env.CallTool("motion.bone", R"({"action":"set_master","enabled":false})");
	Check(!mbMaster.BoolPath("master_enabled", true), "motion.bone set_master toggles master");
	const auto mbReload = env.CallTool("motion.bone", R"({"action":"reload"})");
	Check(mbReload.BoolPath("ok", false) && env.boneReloadCalls == 1, "motion.bone reload works");
	const auto mbSaveM = env.CallTool("motion.bone", R"({"action":"save_motion"})");
	const auto mbSaveG = env.CallTool("motion.bone", R"({"action":"save_global"})");
	Check(mbSaveM.BoolPath("ok", false) && env.boneSaveMotionCalls == 1 &&
	      mbSaveG.BoolPath("ok", false) && env.boneSaveGlobalCalls == 1,
	      "motion.bone save_motion and save_global work");
	const auto mbReset = env.CallTool("motion.bone", R"({"action":"reset","humanoid_id":13})");
	Check(mbReset.IntPath("effective_count", -1) == 0, "motion.bone reset removes override");
	const auto mbResetAll = env.CallTool("motion.bone", R"({"action":"reset_all"})");
	Check(mbResetAll.BoolPath("ok", false), "motion.bone reset_all works");

	// 4e. motion.gaze
	const auto mgRead = env.CallTool("motion.gaze", "{}");
	Check(!mgRead.BoolPath("updated", true) && mgRead.StringPath("mode", "") == "auto",
	      "motion.gaze {} reads gaze state");
	const auto mgSet = env.CallTool("motion.gaze",
		R"({"mode":"desktop_on","desktop_look_at":false,"eye_weight":0.9,"head_weight":0.5,"body_weight":0.1})");
	Check(mgSet.BoolPath("updated", false) && mgSet.StringPath("mode", "") == "desktop_on" &&
	      !mgSet.BoolPath("desktop_look_at", true) &&
	      std::fabs(mgSet.FloatPath("eye_weight", 0.0f) - 0.9f) < 1e-4f,
	      "motion.gaze updates mode, desktop_look_at, and weights");

	// 4f. motion.studio
	const auto mstRead = env.CallTool("motion.studio", R"({"action":"status"})");
	Check(mstRead.IntPath("revision", 0) == 1, "motion.studio status reads config");
	const auto mstLight = env.CallTool("motion.studio",
		R"({"action":"set_lighting","lighting":{"enabled":true,"key_intensity":2.5,"key_color":[0.9,0.8,0.7]}})");
	Check(mstLight.BoolPath("lighting.enabled", false) &&
	      std::fabs(mstLight.FloatPath("lighting.key_intensity", 0.0f) - 2.5f) < 1e-4f &&
	      env.lastCommandFieldMask == GakuMotion::control::v1::StudioField_AllLighting,
	      "motion.studio set_lighting submits StudioField_AllLighting");
	const auto mstVideo = env.CallTool("motion.studio",
		R"({"action":"set_video","video":{"enabled":true,"path":"C:\\videos\\bg.mp4","distance":3.0}})");
	Check(mstVideo.BoolPath("video.enabled", false) &&
	      mstVideo.StringPath("video.path", "") == "C:\\videos\\bg.mp4" &&
	      env.lastCommandFieldMask == GakuMotion::control::v1::StudioField_AllVideo,
	      "motion.studio set_video submits StudioField_AllVideo");
	const auto mstReset = env.CallTool("motion.studio", R"({"action":"reset"})");
	Check(!mstReset.BoolPath("lighting.enabled", true) && !mstReset.BoolPath("video.enabled", true),
	      "motion.studio reset restores defaults");

	const auto expRes = env.CallTool("motion.experiment", R"({"mouth_weight":0.5,"waist_support":false})");
	Check(std::fabs(expRes.FloatPath("mouth_weight", 0.0f) - 0.5f) < 1e-5f &&
	      !expRes.BoolPath("waist_support", true),
	      "motion.experiment updates via SetExperiments");

	const auto snList = env.CallTool("motion.scene_nodes", R"({"action":"list"})");
	Check(snList.IntPath("count", 0) == 1, "motion.scene_nodes list returns 1 node");
	const auto snApply = env.CallTool("motion.scene_nodes", R"({"action":"apply","updates":[{"name":"Banner","active":false}]})");
	Check(snApply.StringPath("status", "") == "Ok" && env.snNodes[0].active == 0,
	      "motion.scene_nodes apply toggles node");
	const auto snRel = env.CallTool("motion.scene_nodes", R"({"action":"release"})");
	Check(snRel.StringPath("status", "") == "Ok" && env.snLease == 0,
	      "motion.scene_nodes release clears lease");

	const auto physRes = env.CallTool("diag.physics");
	Check(physRes.IntPath("solvedBones", 0) == 18, "diag.physics reads diagnostics/v1");
	const auto auxArm = env.CallTool("diag.aux", R"({"action":"arm","slot_index":2,"filter":"ForeArm_H"})");
	Check(auxArm.StringPath("probe", "") == "mock" && auxCalls == 1 && auxArmed && auxSlot == 2 &&
	      auxFilter == "ForeArm_H", "diag.aux routes slot and exact case filter to the probe");
	env.CallTool("diag.aux");
	Check(auxCalls == 2 && !auxArmed && auxSlot == -1 && auxFilter.empty(),
	      "diag.aux defaults to reading without supplying selection parameters");
	env.CallTool("diag.aux", R"({"action":"arm"})");
	Check(auxCalls == 3 && auxArmed && auxSlot == -1 && auxFilter.empty(),
	      "diag.aux can arm the active or selected actor");
	const auto faceRes = env.CallTool("diag.face");
	Check(faceRes.IntPath("matchedCount", 0) == 1, "diag.face reads diagnostics/v1");
	const auto burstRes = env.CallTool("diag.burst", R"({"dump_trace":true})");
	Check(burstRes.BoolPath("traceDumped", false) && env.dumpTraceCalls == 1,
	      "diag.burst reads diagnostics/v1 and dumps trace");

	// Invalid argument checks across new & enhanced tools
	auto checkInvalid = [&](const char* tool, const char* args, const char* label) {
		const auto r = env.CallTool(tool, args, false);
		Check(!r.BoolPath("ok", true) && r.StringPath("status", "") == "InvalidArgument", label);
	};
	checkInvalid("diag.aux", R"({"action":"clear"})", "diag.aux rejects unsupported action");
	checkInvalid("diag.aux", R"({"action":"read","filter":"Sleeve"})", "diag.aux rejects selection on read");
	checkInvalid("diag.aux", R"({"slot_index":0})", "diag.aux rejects selection with default action");
	checkInvalid("diag.aux", R"({"action":"arm","slot_index":1.5})", "diag.aux rejects fractional slot");
	checkInvalid("diag.aux", R"({"action":"arm","slot_index":2147483648})", "diag.aux rejects out-of-range slot");
	checkInvalid("diag.aux", R"({"action":"arm","filter":42})", "diag.aux rejects non-string filter");
	const std::string longAuxFilter = R"({"action":"arm","filter":")" + std::string(65, 'x') + "\"}";
	checkInvalid("diag.aux", longAuxFilter.c_str(), "diag.aux rejects oversized filter");
	checkInvalid("diag.aux", R"({"action":"arm","unknown":true})", "diag.aux rejects unknown field");
	Check(auxCalls == 3, "invalid diag.aux requests do not invoke the probe");
	checkInvalid("motion.load", R"({"motion_key":"track_alpha","mode":"fast"})", "motion.load invalid mode");
	checkInvalid("motion.list", R"({"filter":123})", "motion.list non-string filter");
	checkInvalid("motion.transport", R"({"action":"seek_frame","frame":-1})", "motion.transport negative seek_frame");
	checkInvalid("motion.transport", R"({"action":"step_frame","delta":2})", "motion.transport step_frame delta=2");
	checkInvalid("motion.transport", R"({"action":"cycle","delta":0})", "motion.transport cycle delta=0");
	checkInvalid("motion.transport", R"({"action":"play_mode","mode":"invalid"})", "motion.transport invalid play_mode");
	checkInvalid("motion.transport", R"({"action":"volume","value":1.5})", "motion.transport out-of-range volume");
	checkInvalid("motion.formation", R"({"action":"set_offset","slot_index":0,"yaw_degrees":400})", "motion.formation invalid yaw");
	checkInvalid("motion.camera", R"({"preset":"orbit"})", "motion.camera invalid preset");
	checkInvalid("motion.camera", R"({"fov":200})", "motion.camera out-of-range fov");
	checkInvalid("motion.camera", R"({"vmd_range_scale":0.1})", "motion.camera out-of-range vmd_range_scale");
	checkInvalid("motion.camera", R"({"studio_focus_distance":99})", "motion.camera out-of-range focus distance");
	checkInvalid("motion.stage", R"({"backdrop":"transparent"})", "motion.stage invalid backdrop");
	checkInvalid("motion.stage", R"({"color_rgb":[1.2,0,0]})", "motion.stage out-of-range color_rgb");
	checkInvalid("motion.facial", R"({"overall":2.5})", "motion.facial out-of-range overall");
	checkInvalid("motion.facial", R"({"reset":true,"mouth":0.5})", "motion.facial reset+weight conflict");
	checkInvalid("motion.bone", R"({"action":"set","bone":"NotABone"})", "motion.bone unknown bone");
	checkInvalid("motion.bone", R"({"action":"set","humanoid_id":999})", "motion.bone unknown humanoid_id");
	checkInvalid("motion.gaze", R"({"eye_weight":1.5})", "motion.gaze out-of-range weight");
	checkInvalid("motion.studio", R"({"action":"set_lighting","lighting":{"key_intensity":99}})", "motion.studio invalid lighting");
	checkInvalid("motion.studio", R"({"action":"set_video","video":{"enabled":true,"path":"relative.mp4"}})", "motion.studio relative video path");
	checkInvalid("motion.studio", R"({"action":"set_video","video":{"enabled":true,"path":""}})", "motion.studio enabled with empty path");

	// 5. Synchronous error mappings (no poll sleep!)
	{
		std::lock_guard<std::mutex> lock(env.mutex);
		env.forceSyncSubmitError = true;
		env.forcedSubmitError = GakuMotion::control::v1::Error::Protected;
	}
	const int pollsBeforeSyncErr = env.pollCalls.load();
	const auto protRes = env.CallTool("motion.transport", R"({"action":"play"})", false);
	Check(!protRes.BoolPath("ok", true) && protRes.StringPath("status", "") == "Protected" &&
	      env.pollCalls.load() == pollsBeforeSyncErr,
	      "Protected submit error returns immediately without polling");

	{
		std::lock_guard<std::mutex> lock(env.mutex);
		env.forcedSubmitError = GakuMotion::control::v1::Error::StaleSession;
	}
	const auto staleRes = env.CallTool("motion.transport", R"({"action":"play"})", false);
	Check(!staleRes.BoolPath("ok", true) && staleRes.StringPath("status", "") == "StaleSession",
	      "StaleSession submit error mapped cleanly");

	{
		std::lock_guard<std::mutex> lock(env.mutex);
		env.forceSyncSubmitError = false;
	}
	const auto badArg = env.CallTool("motion.experiment", R"({"mouth_weight":3.0})", false);
	Check(!badArg.BoolPath("ok", true) && badArg.StringPath("status", "") == "InvalidArgument",
	      "InvalidArgument mapped cleanly");

	// 6. Timeout handling does not call release(Pending)
	{
		std::lock_guard<std::mutex> lock(env.mutex);
		env.keepTicketPendingForever = true;
	}
	const int relBeforeTimeout = env.releaseCalls.load();
	const auto timeoutRes = env.CallTool("motion.transport", R"({"action":"pause"})", false);
	Check(!timeoutRes.BoolPath("ok", true) && timeoutRes.StringPath("status", "") == "Busy" &&
	      env.releaseCalls.load() == relBeforeTimeout,
	      "Pending timeout returns Busy without calling release(Pending)");

	// 7. Shutdown unregister
	adapter.Shutdown();
	Check(!adapter.IsConnected() && env.unregisterOwnerCalls == 1 &&
	      env.lastUnregisteredOwner == "gakumotion" && env.tools.empty(),
	      "Shutdown unregisters owner gakumotion cleanly");

	std::printf("Standalone autotools adapter: %d passed, %d failed\n", g_pass, g_fail);
	return g_fail == 0 ? 0 : 1;
}
