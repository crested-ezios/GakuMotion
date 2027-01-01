#pragma once

#include "plugin/GkAutoToolsAdapter.hpp"
#include "test_actorless_library.hpp"
#include "test_scene_nodes.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace AutoToolsAdapterTest
{
	struct PhysicsSlotView
	{
		GakuPhysicsDiagnosticSnapshot snapshot{};
		std::string reason;
	};

	struct BurstSlotView
	{
		uint64_t token{};
		void* actor{};
		bool faulted{};
		bool outstanding{};
		uint64_t sequence{};
		uint64_t generation{};
		int minimumFrame{-1};
		GbbStatus status{};
		GbbPerf perf{};
		std::string reason{"not_requested"};
	};

	struct BurstSummaryView
	{
		bool multiHasCaptureInput{false};
		std::string multiReason{"not_requested"};
		std::vector<BurstSlotView> multiSlots;
		bool singleHasCaptureInput{false};
		std::string singleReason{"not_requested"};
		GbbStatus singleStatus{};
		GbbPerf singlePerf{};
		int requestedBackend{0};
		int actualBackend{0};
		bool beforeQuartz{false};
		bool sleeveDiagnostics{false};
		std::function<int(const wchar_t* path)> dumpTraces;
	};

	struct MockRegistry
	{
		bool available{false};
		std::vector<GakuAutoToolsToolDescV1> tools;
		int unregisterOwnerCalls{0};
		std::string lastUnregisteredOwner;

		GakuAutoToolsRegistryV1 Table()
		{
			GakuAutoToolsRegistryV1 reg{};
			reg.abiVersion = GAKU_AUTOTOOLS_REGISTRY_VERSION;
			reg.structSize = sizeof(GakuAutoToolsRegistryV1);
			reg.context = this;
			reg.registerTool = [](void* ctx, const GakuAutoToolsToolDescV1* desc) -> GakuStatus
			{
				auto* self = static_cast<MockRegistry*>(ctx);
				if (!self || !desc || !desc->name || !desc->invoke) return GAKU_E_INVALID_ARGUMENT;
				for (auto& existing : self->tools)
				{
					if (std::strcmp(existing.name, desc->name) == 0)
					{
						existing = *desc;
						return GAKU_OK;
					}
				}
				self->tools.push_back(*desc);
				return GAKU_OK;
			};
			reg.unregisterTool = [](void* ctx, const char* name) -> GakuStatus
			{
				auto* self = static_cast<MockRegistry*>(ctx);
				if (!self || !name) return GAKU_E_INVALID_ARGUMENT;
				std::erase_if(self->tools, [&](const GakuAutoToolsToolDescV1& d) {
					return std::strcmp(d.name, name) == 0;
				});
				return GAKU_OK;
			};
			reg.unregisterOwner = [](void* ctx, const char* owner) -> GakuStatus
			{
				auto* self = static_cast<MockRegistry*>(ctx);
				if (!self || !owner) return GAKU_E_INVALID_ARGUMENT;
				++self->unregisterOwnerCalls;
				self->lastUnregisteredOwner = owner;
				std::erase_if(self->tools, [&](const GakuAutoToolsToolDescV1& d) {
					return d.ownerPluginId && std::strcmp(d.ownerPluginId, owner) == 0;
				});
				return GAKU_OK;
			};
			return reg;
		}

		const GakuAutoToolsToolDescV1* Find(const char* name) const
		{
			for (const auto& t : tools)
			{
				if (t.name && std::strcmp(t.name, name) == 0) return &t;
			}
			return nullptr;
		}

		jsonlite::Value Call(const char* name, const std::string& args = "{}") const
		{
			const auto* tool = Find(name);
			Check(tool != nullptr, std::string("tool registered: ") + name);
			if (!tool) return {};
			std::string buf(65536, '\0');
			uint32_t req = 0;
			GakuStatus st = tool->invoke(tool->userData, args.c_str(), static_cast<uint32_t>(buf.size()), buf.data(), &req);
			if (st == GAKU_E_SIZE && req > 0)
			{
				buf.assign(req, '\0');
				st = tool->invoke(tool->userData, args.c_str(), req, buf.data(), &req);
			}
			Check(st == GAKU_OK && req > 0, std::string(name) + " succeeds");
			buf.resize(req > 0 ? req - 1 : 0);
			jsonlite::Value out;
			std::string err;
			Check(jsonlite::ParseText(buf, out, err), std::string(name) + " returned valid JSON: " + err);
			return out;
		}

		jsonlite::Value CallWithSizeRetry(const char* name, const std::string& args = "{}") const
		{
			const auto* tool = Find(name);
			Check(tool != nullptr, std::string("tool registered: ") + name);
			if (!tool) return {};
			char smallBuf[4]{};
			uint32_t req = 0;
			const GakuStatus st1 = tool->invoke(tool->userData, args.c_str(), sizeof(smallBuf), smallBuf, &req);
			Check(st1 == GAKU_E_SIZE && req > sizeof(smallBuf),
			      std::string(name) + " returns GAKU_E_SIZE and requiredBytes for small buffer");
			std::string buf(req, '\0');
			uint32_t req2 = 0;
			const GakuStatus st2 = tool->invoke(tool->userData, args.c_str(), req, buf.data(), &req2);
			Check(st2 == GAKU_OK && req2 == req, std::string(name) + " succeeds on exact retry buffer");
			if (!buf.empty() && buf.back() == '\0') buf.pop_back();
			jsonlite::Value out;
			std::string err;
			Check(jsonlite::ParseText(buf, out, err), std::string(name) + " returned valid JSON: " + err);
			return out;
		}
	};

	struct TestServiceHost
	{
		GakuMotion::Core& core;
		MockRegistry& reg;
		PhysicsSlotView& singlePhys;
		std::vector<PhysicsSlotView>& ensemblePhys;
		BurstSummaryView& burstSummary;

		static inline TestServiceHost* activeHost = nullptr;

		struct ScopedBind
		{
			TestServiceHost* prev{nullptr};
			explicit ScopedBind(TestServiceHost* host) noexcept : prev(activeHost) { activeHost = host; }
			~ScopedBind() { activeHost = prev; }
		};

		template<size_t N>
		static void CopyText(char (&dst)[N], const std::string& src) noexcept
		{
			std::snprintf(dst, N, "%s", src.c_str());
		}

		GakuStatus QueryService(const char* name, uint32_t version, uint32_t size, void* out)
		{
			if (!name || !out) return GAKU_E_INVALID_ARGUMENT;

			if (std::strcmp(name, GAKU_SERVICE_AUTOTOOLS_REGISTRY) == 0)
			{
				if (!reg.available) return GAKU_E_UNAVAILABLE;
				if (version != GAKU_AUTOTOOLS_REGISTRY_VERSION) return GAKU_E_VERSION;
				if (size < sizeof(GakuAutoToolsRegistryV1)) return GAKU_E_SIZE;
				*static_cast<GakuAutoToolsRegistryV1*>(out) = reg.Table();
				return GAKU_OK;
			}

			if (std::strcmp(name, GakuMotion::control::v1::ServiceName) == 0)
			{
				using namespace GakuMotion::control::v1;
				if (version != Version) return GAKU_E_VERSION;
				if (size < sizeof(Api)) return GAKU_E_SIZE;
				Api api{};
				api.apiVersion = Version;
				api.structSize = sizeof(Api);
				api.getState = [](uint32_t sz, State* s) -> Error {
					return activeHost ? activeHost->core.ReadControlV1State(sz, s) : Error::Unavailable;
				};
				api.getTrack = [](uint64_t rev, uint32_t idx, uint32_t sz, TrackInfo* t) -> Error {
					return activeHost ? activeHost->core.ReadControlV1Track(rev, idx, sz, t) : Error::Unavailable;
				};
				api.getFormation = [](uint32_t sz, FormationState* f) -> Error {
					return activeHost ? activeHost->core.ReadControlV1Formation(sz, f) : Error::Unavailable;
				};
				api.getFormationSlot = [](uint64_t rev, uint32_t idx, uint32_t sz, FormationSlot* s) -> Error {
					return activeHost ? activeHost->core.ReadControlV1FormationSlot(rev, idx, sz, s) : Error::Unavailable;
				};
				api.getCamera = [](uint32_t sz, CameraState* c) -> Error {
					return activeHost ? activeHost->core.ReadControlV1Camera(sz, c) : Error::Unavailable;
				};
				api.getStage = [](uint32_t sz, StageState* s) -> Error {
					return activeHost ? activeHost->core.ReadControlV1Stage(sz, s) : Error::Unavailable;
				};
				api.getFacial = [](int32_t slot, uint32_t sz, FacialState* f) -> Error {
					return activeHost ? activeHost->core.ReadControlV1Facial(slot, sz, f) : Error::Unavailable;
				};
				api.getBoneState = [](uint32_t sz, BoneState* b) -> Error {
					return activeHost ? activeHost->core.ReadControlV1BoneState(sz, b) : Error::Unavailable;
				};
				api.getBoneOverride = [](uint64_t rev, uint32_t idx, uint32_t sz, BoneOverrideItem* b) -> Error {
					return activeHost ? activeHost->core.ReadControlV1BoneOverride(rev, idx, sz, b) : Error::Unavailable;
				};
				api.getBoneByHumanoidId = [](int32_t id, uint32_t sz, BoneOverrideItem* b) -> Error {
					return activeHost ? activeHost->core.ReadControlV1BoneByHumanoidId(id, sz, b) : Error::Unavailable;
				};
				api.getGaze = [](uint32_t sz, GazeState* g) -> Error {
					return activeHost ? activeHost->core.ReadControlV1Gaze(sz, g) : Error::Unavailable;
				};
				api.getStudio = [](uint32_t sz, StudioState* s) -> Error {
					return activeHost ? activeHost->core.ReadControlV1Studio(sz, s) : Error::Unavailable;
				};
				api.getExperiments = [](uint32_t sz, ExperimentState* e) -> Error {
					return activeHost ? activeHost->core.ReadControlV1Experiments(sz, e) : Error::Unavailable;
				};
				api.submit = [](const Command* cmd, uint64_t* ticket) -> Error {
					if (!activeHost) return Error::Unavailable;
					const Error err = activeHost->core.SubmitControlV1(cmd, ticket);
					if (err == Error::Pending)
					{
						std::lock_guard<std::recursive_mutex> lock(activeHost->core.stateMutex);
						activeHost->core.ProcessPendingActorlessControlV1Commands();
						activeHost->core.ProcessPendingGuiCommands();
					}
					return err;
				};
				api.poll = [](uint64_t ticket, uint32_t sz, Result* r) -> Error {
					return activeHost ? activeHost->core.PollControlV1(ticket, sz, r) : Error::Unavailable;
				};
				api.release = [](uint64_t ticket) -> Error {
					return activeHost ? activeHost->core.ReleaseControlV1(ticket) : Error::Unavailable;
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
				api.structSize = sizeof(Api);
				api.getState = [](uint32_t sz, State* s) -> Status {
					return activeHost ? activeHost->core.stageManager.ReadSceneNodesState(sz, s) : Status::Unavailable;
				};
				api.getNode = [](uint64_t rev, uint32_t idx, uint32_t sz, Node* n) -> Status {
					return activeHost ? activeHost->core.stageManager.ReadSceneNode(rev, idx, sz, n) : Status::Unavailable;
				};
				api.acquire = [](uint64_t rev, uint64_t* lease) -> Status {
					return activeHost ? activeHost->core.AcquireSceneNodes(rev, lease) : Status::Unavailable;
				};
				api.apply = [](uint64_t lease, uint64_t rev, uint32_t count, const Visibility* vals) -> Status {
					return activeHost ? activeHost->core.ApplySceneNodes(lease, rev, count, vals) : Status::Unavailable;
				};
				api.release = [](uint64_t lease) -> Status {
					return activeHost ? activeHost->core.stageManager.ReleaseSceneNodes(lease) : Status::Unavailable;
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
				svc.getSelected = [](uint32_t sz, GakuMotionActorSnapshot* snap) -> GakuStatus {
					return activeHost ? activeHost->core.ReadSelectedActor(sz, snap) : GAKU_E_UNAVAILABLE;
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
				svc.context = &core;
				svc.getSnapshot = [](void* ctx, GakuMotionClockSnapshotV1* snap) -> GakuStatus {
					return ctx ? static_cast<GakuMotion::Core*>(ctx)->ReadClockSnapshot(snap) : GAKU_E_INVALID_ARGUMENT;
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

				svc.readCameraSample = [](void* ctx, GakuMotionCameraSampleV1* output) -> GakuStatus
				{
					auto* host = static_cast<TestServiceHost*>(ctx);
					if (!host || !output) return GAKU_E_INVALID_ARGUMENT;
					std::lock_guard<std::recursive_mutex> lock(host->core.stateMutex);
					GakuMotionCameraSampleV1 sample{};
					sample.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
					sample.structSize = sizeof(sample);
					const auto camSnap = host->core.camera.ReadSnapshot();
					if (camSnap.available && !host->core.captureSuspended && host->core.InjectionAllowed() &&
						host->core.camera.fnGetCamera && host->core.camera.fnAlive &&
						host->core.camera.fnGetTransform && host->core.camera.fnRead)
					{
						void* current = host->core.camera.fnGetCamera();
						if (current && host->core.camera.fnAlive(current))
						{
							void* transform = host->core.camera.fnGetTransform(current);
							GakuMotion::CameraFrame frame{};
							if (transform && host->core.camera.fnRead(current, transform, frame))
							{
								sample.hasOutput = 1u;
								sample.orthographic = (frame.flags & 1u) ? 1u : 0u;
								sample.position[0] = frame.position.x;
								sample.position[1] = frame.position.y;
								sample.position[2] = frame.position.z;
								sample.fov = frame.fov;
								sample.orthographicSize = frame.orthographicSize;

								GakuMotion::CameraProjectionSample proj{};
								if (host->core.camera.fnReadProjection && host->core.camera.fnReadProjection(current, proj))
								{
									sample.hasProjection = 1u;
									sample.physical = proj.physical ? 1u : 0u;
									sample.focalLengthMm = proj.focalLengthMm;
									sample.sensorWidthMm = proj.sensorWidthMm;
									sample.sensorHeightMm = proj.sensorHeightMm;
									sample.gateFittedFov = proj.gateFittedFov;
									sample.projectionFov = proj.projectionFov;
								}
								GakuMotion::CameraFocusSample focus{};
								if (host->core.camera.fnReadFocus && host->core.camera.fnReadFocus(current, focus))
								{
									sample.hasFocus = 1u;
									sample.focusLocked = focus.locked ? 1u : 0u;
									sample.focusOverrideState = focus.overrideState ? 1u : 0u;
									sample.targetDepth = focus.targetDepth;
									sample.profileDepth = focus.profileDepth;
									sample.aperture = focus.aperture;
								}
							}
						}
					}
					*output = sample;
					return GAKU_OK;
				};

				svc.getPhysicsSummary = [](void* ctx, GakuMotionPhysicsDiagSummaryV1* output) -> GakuStatus
				{
					auto* host = static_cast<TestServiceHost*>(ctx);
					if (!host || !output) return GAKU_E_INVALID_ARGUMENT;
					std::lock_guard<std::recursive_mutex> lock(host->core.stateMutex);
					GakuMotionPhysicsDiagSummaryV1 summary{};
					summary.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
					summary.structSize = sizeof(summary);
					summary.formationActive = host->core.formation.active ? 1u : 0u;
					summary.selectedSlotIndex = host->core.formation.selectedSlotIndex;
					summary.primarySlotIndex = -1;

					if (host->core.formation.active)
					{
						const size_t totalSlots = (std::max)(host->core.formation.slots.size(), host->ensemblePhys.size());
						summary.slotCount = static_cast<uint32_t>(totalSlots);
						int primaryIdx = -1;
						const int sel = host->core.formation.selectedSlotIndex;
						if (sel >= 0 && static_cast<size_t>(sel) < host->ensemblePhys.size() &&
							host->ensemblePhys[static_cast<size_t>(sel)].snapshot.actor != 0)
						{
							primaryIdx = sel;
						}
						else
						{
							for (size_t i = 0; i < host->ensemblePhys.size(); ++i)
							{
								if (host->ensemblePhys[i].snapshot.actor != 0)
								{
									primaryIdx = static_cast<int>(i);
									break;
								}
							}
						}
						summary.primarySlotIndex = primaryIdx;
						if (primaryIdx >= 0)
						{
							const auto& ph = host->ensemblePhys[static_cast<size_t>(primaryIdx)];
							summary.available = 1u;
							summary.primary = ph.snapshot;
							CopyText(summary.reason, ph.reason);
						}
						else
						{
							CopyText(summary.reason, "no_physics_snapshot_for_actor");
						}
					}
					else
					{
						summary.slotCount = host->singlePhys.snapshot.actor != 0 ? 1u : 0u;
						if (host->singlePhys.snapshot.actor != 0)
						{
							summary.available = 1u;
							summary.primarySlotIndex = 0;
							summary.primary = host->singlePhys.snapshot;
							CopyText(summary.reason, host->singlePhys.reason);
						}
						else
						{
							CopyText(summary.reason, "no_physics_snapshot_for_actor");
						}
					}
					*output = summary;
					return GAKU_OK;
				};

				svc.getPhysicsSlot = [](void* ctx, uint32_t slotIndex, GakuMotionPhysicsDiagSlotV1* output) -> GakuStatus
				{
					auto* host = static_cast<TestServiceHost*>(ctx);
					if (!host || !output) return GAKU_E_INVALID_ARGUMENT;
					std::lock_guard<std::recursive_mutex> lock(host->core.stateMutex);
					GakuMotionPhysicsDiagSlotV1 slot{};
					slot.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
					slot.structSize = sizeof(slot);
					slot.slotIndex = slotIndex;
					const size_t totalSlots = (std::max)(host->core.formation.slots.size(), host->ensemblePhys.size());
					if (slotIndex >= totalSlots) return GAKU_E_INVALID_ARGUMENT;
					if (slotIndex < host->core.formation.slots.size())
					{
						const auto& fm = host->core.formation.slots[slotIndex];
						slot.occupied = fm.occupied ? 1u : 0u;
						slot.actorToken = fm.actorToken;
						CopyText(slot.character, fm.character);
						CopyText(slot.displayName, fm.displayName);
						CopyText(slot.physicsBackend, fm.physicsBackend);
					}
					if (slotIndex < host->ensemblePhys.size())
					{
						const auto& ph = host->ensemblePhys[slotIndex];
						slot.available = ph.snapshot.actor != 0 ? 1u : 0u;
						slot.snapshot = ph.snapshot;
						CopyText(slot.reason, ph.reason);
					}
					*output = slot;
					return GAKU_OK;
				};

				svc.readFaceDiagnostics = [](void* ctx, const GakuMotionFaceDiagQueryV1* query,
					GakuMotionFaceDiagHeaderV1* header, uint32_t channelCapacity, GakuFaceChannelDiagnostic* channels) -> GakuStatus
				{
					auto* host = static_cast<TestServiceHost*>(ctx);
					if (!host || !header) return GAKU_E_INVALID_ARGUMENT;
					std::lock_guard<std::recursive_mutex> lock(host->core.stateMutex);
					GakuMotionFaceDiagHeaderV1 outHeader{};
					outHeader.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
					outHeader.structSize = sizeof(outHeader);
					outHeader.resolvedSlotIndex = -1;

					if (host->core.player.state == GakuMotion::PlaybackState::Stopped)
					{
						CopyText(outHeader.reason, "no_face_snapshot_for_actor");
						*header = outHeader;
						return GAKU_OK;
					}

					const int32_t requestedSlot = query ? query->slotIndex : -1;
					const bool onlyActive = query ? (query->onlyActive != 0) : true;
					const bool onlyDiff = query ? (query->onlyDiff != 0) : false;
					const float eps = (query && std::isfinite(query->eps) && query->eps >= 0.0f) ? query->eps : 0.0001f;
					const uint32_t limit = (query && query->limit > 0)
						? (std::min)(query->limit, static_cast<uint32_t>(GAKU_FACE_DIAGNOSTICS_CAPACITY))
						: 64u;
					std::string filter;
					if (query) filter.assign(query->filter, strnlen(query->filter, sizeof(query->filter)));

					void* actor = nullptr;
					GakuMotion::MotionPlayer* track = nullptr;
					int resolvedSlot = -1;
					auto tryActor = [&](void* candidate, int slotIdx) -> bool
					{
						if (!candidate) return false;
						auto* t = host->core.PlayerForActor(candidate);
						if (!t) t = &host->core.player;
						if (t->controller.bindings.find(candidate) != t->controller.bindings.end())
						{
							actor = candidate;
							track = t;
							resolvedSlot = slotIdx;
							return true;
						}
						return false;
					};

					if (requestedSlot >= 0)
					{
						if (static_cast<size_t>(requestedSlot) < host->core.formation.slots.size())
						{
							const auto& s = host->core.formation.slots[static_cast<size_t>(requestedSlot)];
							if (s.occupied && s.actorToken != 0)
								tryActor(host->core.sceneActorRegistry.Resolve(s.actorToken, host->core.formation.actorEpoch), requestedSlot);
						}
					}
					else if (host->core.formation.active)
					{
						if (const auto* sel = host->core.formation.SelectedSlot(); sel && sel->occupied && sel->actorToken != 0)
							tryActor(host->core.sceneActorRegistry.Resolve(sel->actorToken, host->core.formation.actorEpoch), sel->slotIndex);
					}
					else
					{
						tryActor(host->core.player.controller.targetActor, host->core.formation.selectedSlotIndex);
					}

					if (!actor || !track)
					{
						CopyText(outHeader.reason, "no_face_snapshot_for_actor");
						*header = outHeader;
						return GAKU_OK;
					}
					auto& face = track->controller.bindings.find(actor)->second.face;
					face.Observe();
					const uint32_t total = static_cast<uint32_t>(
						(std::min)(face.diagnosticChannels.size(), static_cast<size_t>(GAKU_FACE_DIAGNOSTICS_CAPACITY)));
					uint32_t matched = 0;
					uint32_t emitted = 0;
					const uint32_t maxEmit = (std::min)(limit, channelCapacity);
					for (uint32_t i = 0; i < total; ++i)
					{
						const auto& ch = face.diagnosticChannels[i];
						if (!filter.empty() && std::string(ch.name).find(filter) == std::string::npos) continue;
						if (onlyActive && std::fabs(ch.target) <= eps && std::fabs(ch.before) <= eps && std::fabs(ch.after) <= eps)
							continue;
						if (onlyDiff && (ch.index < 0 || std::fabs(ch.target - ch.after) <= eps)) continue;
						++matched;
						if (emitted < maxEmit && channels) channels[emitted++] = ch;
					}
					outHeader.available = 1u;
					outHeader.status = face.diagnosticStatus;
					outHeader.totalChannelCount = total;
					outHeader.matchedCount = matched;
					outHeader.emittedCount = emitted;
					outHeader.truncated = (matched > emitted) ? 1u : 0u;
					outHeader.sequence = face.diagnosticSequence;
					outHeader.actor = reinterpret_cast<uint64_t>(actor);
					outHeader.model = reinterpret_cast<uint64_t>(face.diagnosticModel);
					outHeader.qpcTicks = face.diagnosticTicks;
					outHeader.clipTime = face.diagnosticTime;
					outHeader.playbackState = static_cast<int32_t>(host->core.player.state);
					outHeader.unityFrame = face.diagnosticUnityFrame;
					outHeader.resolvedSlotIndex = resolvedSlot;
					*header = outHeader;
					return GAKU_OK;
				};

				svc.getBurstSummary = [](void* ctx, GakuMotionBurstSummaryV1* output) -> GakuStatus
				{
					auto* host = static_cast<TestServiceHost*>(ctx);
					if (!host || !output) return GAKU_E_INVALID_ARGUMENT;
					std::lock_guard<std::recursive_mutex> lock(host->core.stateMutex);
					GakuMotionBurstSummaryV1 summary{};
					summary.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
					summary.structSize = sizeof(summary);
					summary.beforeQuartz = host->burstSummary.beforeQuartz ? 1u : 0u;
					summary.sleeveDiagnostics = host->burstSummary.sleeveDiagnostics ? 1u : 0u;
					summary.requestedBackend = host->burstSummary.requestedBackend;
					summary.actualBackend = host->burstSummary.actualBackend;
					summary.multiHasCaptureInput = host->burstSummary.multiHasCaptureInput ? 1u : 0u;
					summary.singleHasCaptureInput = host->burstSummary.singleHasCaptureInput ? 1u : 0u;
					summary.multiSlotCount = static_cast<uint32_t>(host->burstSummary.multiSlots.size());
					CopyText(summary.multiReason, host->burstSummary.multiReason);
					CopyText(summary.singleReason, host->burstSummary.singleReason);
					summary.singleStatus = host->burstSummary.singleStatus;
					summary.singlePerf = host->burstSummary.singlePerf;

					bool useMulti = host->core.formation.active && !host->burstSummary.multiSlots.empty();
					const BurstSlotView* primaryMulti = nullptr;
					if (useMulti)
					{
						const int sel = host->core.formation.selectedSlotIndex;
						if (sel >= 0 && static_cast<size_t>(sel) < host->burstSummary.multiSlots.size())
						{
							const auto& cand = host->burstSummary.multiSlots[static_cast<size_t>(sel)];
							if (cand.token != 0 || cand.actor != nullptr || cand.reason != "not_requested")
								primaryMulti = &cand;
						}
						if (!primaryMulti)
						{
							for (const auto& cand : host->burstSummary.multiSlots)
							{
								if (cand.token != 0 || cand.actor != nullptr || cand.reason != "not_requested")
								{
									primaryMulti = &cand;
									break;
								}
							}
						}
						if (!primaryMulti && host->burstSummary.singleReason != "not_requested")
							useMulti = false;
					}
					summary.multiMode = useMulti ? 1u : 0u;
					summary.primaryStatus = primaryMulti ? primaryMulti->status : host->burstSummary.singleStatus;
					summary.primaryPerf = primaryMulti ? primaryMulti->perf : host->burstSummary.singlePerf;
					const std::string topReason = primaryMulti
						? primaryMulti->reason
						: (useMulti ? host->burstSummary.multiReason : host->burstSummary.singleReason);
					CopyText(summary.primaryReason, topReason);
					const bool avail = (summary.primaryStatus.state != GBB_STATE_UNINITIALIZED &&
					                    summary.primaryStatus.state != GBB_STATE_UNAVAILABLE) ||
						topReason == "native" || topReason == "discovering" || topReason == "native_pending";
					summary.available = avail ? 1u : 0u;
					*output = summary;
					return GAKU_OK;
				};

				svc.getBurstSlot = [](void* ctx, uint32_t slotIndex, GakuMotionBurstSlotV1* output) -> GakuStatus
				{
					auto* host = static_cast<TestServiceHost*>(ctx);
					if (!host || !output) return GAKU_E_INVALID_ARGUMENT;
					if (slotIndex >= host->burstSummary.multiSlots.size()) return GAKU_E_INVALID_ARGUMENT;
					const auto& ms = host->burstSummary.multiSlots[slotIndex];
					GakuMotionBurstSlotV1 slot{};
					slot.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
					slot.structSize = sizeof(slot);
					slot.slotIndex = slotIndex;
					slot.faulted = ms.faulted ? 1u : 0u;
					slot.outstanding = ms.outstanding ? 1u : 0u;
					slot.minimumFrame = ms.minimumFrame;
					slot.token = ms.token;
					slot.actor = reinterpret_cast<uint64_t>(ms.actor);
					CopyText(slot.reason, ms.reason);
					slot.status = ms.status;
					slot.perf = ms.perf;
					*output = slot;
					return GAKU_OK;
				};

				svc.dumpBurstTrace = [](void* ctx, const wchar_t* absoluteFile,
					uint32_t outPathCapacity, char* outUtf8Path) -> GakuStatus
				{
					auto* host = static_cast<TestServiceHost*>(ctx);
					if (!host || !host->burstSummary.dumpTraces) return GAKU_E_UNAVAILABLE;
					const wchar_t* target = (absoluteFile && *absoluteFile) ? absoluteFile : L"before_quartz_trace.json";
					if (outUtf8Path && outPathCapacity > 0)
						std::snprintf(outUtf8Path, outPathCapacity, "%s", "before_quartz_trace.json");
					const int res = host->burstSummary.dumpTraces(target);
					return res == GBB_OK ? GAKU_OK : GAKU_E_INTERNAL;
				};

				*static_cast<GakuMotionDiagnosticsServiceV1*>(out) = svc;
				return GAKU_OK;
			}

			return GAKU_E_UNAVAILABLE;
		}
	};

	inline void WriteGroupTrack(const std::filesystem::path& dir)
	{
		ActorlessLibraryFixture::WriteClip(dir / "motion.gkclip");
		ActorlessLibraryFixture::WriteClip(dir / "positions" / "slot_2" / "motion.gkclip");
		ActorlessLibraryFixture::WriteClip(dir / "positions" / "slot_3" / "motion.gkclip");
		WriteTextFile(dir / "song.wav", "RIFF");
		WriteTextFile(dir / "info.json",
			"{\"title\":\"Beyond the way\",\"subtitle\":\"Test Trio\",\"duration_seconds\":123.5,\"total_frames\":3705,\"fps\":30.0,\"has_audio\":true,\"positions\":[{\"slot\":1,\"x\":0,\"y\":0,\"z\":0,\"yaw_degrees\":0},{\"slot\":2,\"x\":-0.8,\"y\":0,\"z\":0.2,\"yaw_degrees\":10},{\"slot\":3,\"x\":0.8,\"y\":0,\"z\":0.2,\"yaw_degrees\":-10}]}");
	}
}

static void TestAutoToolsAdapter()
{
	using namespace AutoToolsAdapterTest;

	BeginTest("autotools_adapter_lazy_registration_and_buffer_retry");
	{
		GakuMotion::Core core;
		core.initialized = true;
		core.SetControlActive(true);
		MockRegistry reg;
		PhysicsSlotView singlePhys;
		std::vector<PhysicsSlotView> ensemblePhys;
		BurstSummaryView burstSummary;
		TestServiceHost host{core, reg, singlePhys, ensemblePhys, burstSummary};
		TestServiceHost::ScopedBind bind(&host);

		GakuMotion::autotools::AdapterHooks hooks;
		hooks.queryService = [&](const char* name, uint32_t version, uint32_t size, void* out) -> GakuStatus
		{
			return host.QueryService(name, version, size, out);
		};

		GakuMotion::autotools::Adapter adapter(hooks);
		adapter.OnRuntimeReady();
		Check(!adapter.IsConnected() && reg.tools.empty(),
		      "unavailable registry during onRuntimeReady leaves adapter cleanly disconnected");

		reg.available = true;
		adapter.OnTick();
		Check(adapter.IsConnected() && reg.tools.size() == 17,
		      "onTick lazily connects and registers all 17 tools when GakuAutoTools loads later");

		const char* expectedTools[] = {
			"motion.status", "motion.list", "motion.load", "motion.transport", "motion.scene_nodes",
			"motion.formation", "motion.experiment",
			"motion.camera", "motion.stage", "motion.facial", "motion.bone", "motion.gaze", "motion.studio",
			"diag.physics", "diag.aux", "diag.face", "diag.burst"
		};
		for (const char* name : expectedTools)
		{
			const auto* desc = reg.Find(name);
			Check(desc != nullptr && desc->ownerPluginId && std::strcmp(desc->ownerPluginId, "gakumotion") == 0,
			      std::string("registered under owner gakumotion: ") + name);
		}

		const auto unavailableAux = reg.Call("diag.aux");
		Check(!unavailableAux.BoolPath("ok", true) && unavailableAux.StringPath("status", "") == "Unavailable",
		      "diag.aux reports when the host has no auxiliary pose probe");

		// Buffer retry check via motion.status & motion.list
		const auto statusRes = reg.CallWithSizeRetry("motion.status");
		Check(statusRes.BoolPath("ok", false) && statusRes.Find("actor") && statusRes.Find("clock"),
		      "motion.status returns actor and clock fields");
		const auto* unavailableOutput = statusRes.FindPath("camera.output");
		const auto* unavailableProjection = statusRes.FindPath("camera.projection");
		Check(!statusRes.BoolPath("camera.available", true) && unavailableOutput && unavailableOutput->IsNull() &&
		      unavailableProjection && unavailableProjection->IsNull(),
		      "motion.status reports null output and projection until the camera bridge is ready");
		static int cameraReads = 0;
		static bool orthographic = true;
		cameraReads = 0;
		orthographic = true;
		core.camera.settings.enabled = false;
		core.camera.captureRestorePending = true;
		core.camera.fnGetCamera = [] { return reinterpret_cast<void*>(0x10); };
		core.camera.fnGetTransform = [](void*) { return reinterpret_cast<void*>(0x20); };
		core.camera.fnAlive = [](void* object) { return object != nullptr; };
		core.camera.fnWrite = [](void*, void*, const GakuMotion::CameraFrame&) {};
		core.camera.fnActorPose = [](void*, GakuMotion::Vector3&, GakuMotion::Quaternion&, GakuMotion::Vector3&) { return false; };
		core.camera.fnRead = [](void*, void*, GakuMotion::CameraFrame& output)
		{
			++cameraReads;
			output.position = {2, -4, 8};
			output.fov = 36;
			output.flags = orthographic ? 1u : 0u;
			return true;
		};
		core.camera.Publish();
		const auto gameCamera = reg.Call("motion.status");
		const auto* position = gameCamera.FindPath("camera.output.position");
		Check(gameCamera.BoolPath("camera.available", false) && !gameCamera.BoolPath("camera.enabled", true) &&
		      !gameCamera.BoolPath("camera.owned", true) && gameCamera.BoolPath("camera.restorePending", false) &&
		      position && position->IsArray() && position->Size() == 3 && position->arrayItems[1].AsFloat(0) == -4 &&
		      gameCamera.FloatPath("camera.output.fov", 0) == 36 && gameCamera.BoolPath("camera.output.orthographic", false) &&
		      cameraReads == 1, "motion.status reads native output in Game mode and reports pending restoration independently");
		const auto* missingProjectionReader = gameCamera.FindPath("camera.projection");
		const auto* missingFocusReader = gameCamera.FindPath("camera.focus");
		Check(missingProjectionReader && missingProjectionReader->IsNull() && missingFocusReader && missingFocusReader->IsNull(),
		      "motion.status supports a ready camera with unavailable projection and focus access");
		static GakuMotion::CameraProjectionSample projectionSample;
		static bool projectionReadable = true;
		static int projectionReads = 0;
		orthographic = false;
		projectionReadable = true;
		projectionReads = 0;
		projectionSample = {true, 48.5f, 36.0f, 24.0f, 25.0f, 24.75f};
		core.camera.fnReadProjection = [](void* target, GakuMotion::CameraProjectionSample& sample)
		{
			++projectionReads;
			sample = projectionSample;
			return target == reinterpret_cast<void*>(0x10) && projectionReadable;
		};
		static int focusReads = 0;
		focusReads = 0;
		core.camera.fnReadFocus = [](void* target, GakuMotion::CameraFocusSample& sample)
		{
			++focusReads;
			sample = {4.25f, 4.25f, 1.2f, true, true};
			return target == reinterpret_cast<void*>(0x10);
		};
		const auto physicalCamera = reg.Call("motion.status");
		const auto* sensor = physicalCamera.FindPath("camera.projection.sensorSizeMm");
		Check(physicalCamera.BoolPath("camera.projection.physical", false) &&
		      physicalCamera.FloatPath("camera.projection.focalLengthMm", 0) == 48.5f &&
		      sensor && sensor->IsArray() && sensor->Size() == 2 &&
		      sensor->arrayItems[0].AsFloat(0) == 36.0f && sensor->arrayItems[1].AsFloat(0) == 24.0f &&
		      physicalCamera.FloatPath("camera.projection.gateFittedFov", 0) == 25.0f &&
		      physicalCamera.FloatPath("camera.projection.matrixFov", 0) == 24.75f && projectionReads == 1,
		      "motion.status reports focal length, sensor size, fitted FOV, and matrix FOV for the output camera");
		Check(physicalCamera.BoolPath("camera.focus.locked", false) && physicalCamera.BoolPath("camera.focus.overrideState", false) &&
		      physicalCamera.FloatPath("camera.focus.targetDepth", 0) == 4.25f &&
		      physicalCamera.FloatPath("camera.focus.profileDepth", 0) == 4.25f &&
		      std::fabs(physicalCamera.FloatPath("camera.focus.aperture", 0) - 1.2f) < 1e-5f &&
		      focusReads == 1, "motion.status reports the native aperture and focus profile");
		projectionSample.projectionFov = 0;
		const auto noMatrix = reg.Call("motion.status");
		const auto* matrixFov = noMatrix.FindPath("camera.projection.matrixFov");
		Check(matrixFov && matrixFov->IsNull() && noMatrix.FloatPath("camera.projection.gateFittedFov", 0) == 25.0f,
		      "motion.status preserves optical data when matrix FOV is unavailable");
		projectionReadable = false;
		const auto noProjection = reg.Call("motion.status");
		const auto* failedProjection = noProjection.FindPath("camera.projection");
		Check(failedProjection && failedProjection->IsNull() && noProjection.FloatPath("camera.output.fov", 0) == 36.0f,
		      "motion.status preserves output when the projection sample could not be read");
		projectionReadable = true;
		const int outputReadsBeforeProtection = cameraReads;
		const int projectionReadsBeforeProtection = projectionReads;
		const int focusReadsBeforeProtection = focusReads;
		core.captureSuspended = true;
		const auto protectedCamera = reg.Call("motion.status");
		const auto* protectedOutput = protectedCamera.FindPath("camera.output");
		const auto* protectedProjection = protectedCamera.FindPath("camera.projection");
		const auto* protectedFocus = protectedCamera.FindPath("camera.focus");
		Check(protectedCamera.BoolPath("protectedContext", false) && protectedOutput && protectedOutput->IsNull() &&
		      protectedProjection && protectedProjection->IsNull() && protectedFocus && protectedFocus->IsNull() &&
		      cameraReads == outputReadsBeforeProtection && projectionReads == projectionReadsBeforeProtection &&
		      focusReads == focusReadsBeforeProtection,
		      "motion.status skips reading camera output, projection, and focus in a protected context");
		core.captureSuspended = false;
		const auto listRes = reg.CallWithSizeRetry("motion.list");
		Check(listRes.BoolPath("ok", false) && listRes.IntPath("motionCount", -1) == 0,
		      "motion.list succeeds with empty library");

		adapter.Shutdown();
		Check(!adapter.IsConnected() && reg.unregisterOwnerCalls == 1 &&
		      reg.lastUnregisteredOwner == "gakumotion" && reg.tools.empty(),
		      "shutdown unregisters owner gakumotion cleanly");
	}

	BeginTest("autotools_adapter_library_formation_load_transport_and_experiment");
	{
		namespace fs = std::filesystem;
		const fs::path fixture = fs::temp_directory_path() /
			("gkmotion_autotools_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		fs::remove_all(fixture);
		ActorlessLibraryFixture::WriteClip(fixture / "motions" / "solo_song" / "motion.gkclip");
		WriteGroupTrack(fixture / "motions" / "Beyond the way");

		GakuMotion::Core core;
		core.Initialize(fixture.string());
		core.SetControlActive(true);
		core.currentActor = reinterpret_cast<void*>(0x1001);

		const fs::path controlPath = fixture / "control.json";
		std::error_code ec;
		const auto controlBefore = fs::exists(controlPath, ec) ? StatFile(MotionPathToUtf8(controlPath)) : FileSignature{};

		MockRegistry reg;
		reg.available = true;
		PhysicsSlotView singlePhys;
		std::vector<PhysicsSlotView> ensemblePhys(3);
		BurstSummaryView burstSummary;
		int dumpCalls = 0;
		burstSummary.dumpTraces = [&](const wchar_t*) -> int { ++dumpCalls; return GBB_OK; };

		TestServiceHost host{core, reg, singlePhys, ensemblePhys, burstSummary};
		TestServiceHost::ScopedBind bind(&host);

		GakuMotion::autotools::AdapterHooks hooks;
		hooks.queryService = [&](const char* name, uint32_t version, uint32_t size, void* out) -> GakuStatus
		{
			return host.QueryService(name, version, size, out);
		};

		GakuMotion::autotools::Adapter adapter(hooks);
		adapter.OnRuntimeReady();
		Check(adapter.IsConnected(), "connected in functional test");

		// 1. motion.list includes details (duration/slotCount/hasAudio)
		const auto listRes = reg.CallWithSizeRetry("motion.list");
		Check(listRes.BoolPath("ok", false) && listRes.IntPath("motionCount", 0) == 2,
		      "motion.list sees 2 scanned tracks");
		const auto* details = listRes.Find("details");
		Check(details && details->IsArray() && details->Size() == 2, "motion.list returns details array");
		bool sawGroupDetails = false;
		if (details && details->IsArray())
		{
			for (const auto& d : details->arrayItems)
			{
				if (d.StringPath("key", "") == "Beyond the way")
				{
					sawGroupDetails = d.IntPath("slotCount", 0) == 3 && d.BoolPath("hasAudio", false) &&
						d.FloatPath("duration", 0.0f) > 0.0f;
				}
			}
		}
		Check(sawGroupDetails, "motion.list details include duration, slotCount, and hasAudio");

		// 2. Publish 3 actors -> formation.active == true
		void* actor1 = reinterpret_cast<void*>(0x2001);
		void* actor2 = reinterpret_cast<void*>(0x2002);
		void* actor3 = reinterpret_cast<void*>(0x2003);
		core.fnEnsembleActorEligible = [](void*) { return true; };
		core.PublishSceneActors({
			{actor1, 101, "hski", "Saki", "Saki", "face1"},
			{actor2, 102, "ttmr", "Temari", "Temari", "face2"},
			{actor3, 103, "fktn", "Kotone", "Kotone", "face3"}
		});
		Check(core.formation.active && core.formation.slotCount == 3,
		      "3 actors activate StageFormation with 3 slots");

		// 3. motion.load works even when formation.active == true!
		const auto loadRes = reg.Call("motion.load", R"({"motion_key":"Beyond the way","autoplay":false})");
		Check(loadRes.BoolPath("ok", false) &&
		      loadRes.StringPath("loadedMotionKey", "") == "Beyond the way" &&
		      loadRes.BoolPath("formationActive", false) &&
		      core.player.state == PlaybackState::Preview,
		      "motion.load switches ensemble track under formation.active=true in Preview mode");
		Check(core.formationTracks.size()==1 && core.TrackForSlot(0), "motion.load only drives primary");
		const auto soloStatus = reg.CallWithSizeRetry("motion.formation");
        const auto* soloSlots=soloStatus.Find("slots");
        Check(soloSlots && soloSlots->Size()==3 && soloSlots->At(0)->BoolPath("bound",false) &&
            !soloSlots->At(1)->BoolPath("hasTrack",true) && soloSlots->At(1)->StringPath("sourceMode","")=="unbound",
            "unassigned actors never report a fallback track");
        Check(core.BindPanelTrack(core.formation.slots[1].actorToken,{}) &&
		      core.BindPanelTrack(core.formation.slots[2].actorToken,{}) && core.formationTracks.size()==3,
		      "explicit assignment enables remaining diagnostic tracks");

		// 4. motion.formation status / select_slot / swap_slots
		const auto fmStatus = reg.CallWithSizeRetry("motion.formation");
		Check(fmStatus.BoolPath("ok", false) && fmStatus.BoolPath("active", false) &&
		      fmStatus.IntPath("slotCount", 0) == 3 && fmStatus.IntPath("selectedSlotIndex", -1) == 0,
		      "motion.formation returns active=true, slotCount=3, selectedSlotIndex=0");
		const auto* fmSlots = fmStatus.Find("slots");
		Check(fmSlots && fmSlots->IsArray() && fmSlots->Size() == 3 &&
		      fmSlots->At(0)->BoolPath("built", false) &&
		      fmSlots->At(1)->StringPath("character", "") == "ttmr" &&
		      fmSlots->At(1)->StringPath("sourceMode", "") == "slot_2",
		      "motion.formation slots report character, sourceMode, and built");
		const auto savedState = core.player.state;
		core.player.state = PlaybackState::Stopped;
		const auto stoppedStatus = reg.CallWithSizeRetry("motion.formation");
		const auto* cached = stoppedStatus.Find("slots");
		Check(cached && cached->Size()==3 && cached->At(1)->BoolPath("hasTrack",false) &&
			!cached->At(1)->BoolPath("bound",true), "cached secondary is not performing after unload");
		core.player.state = savedState;

		const auto selSlot = reg.Call("motion.formation", R"({"action":"select_slot","slot_index":1})");
		Check(selSlot.BoolPath("ok", false) && selSlot.IntPath("selectedSlotIndex", -1) == 1,
		      "motion.formation select_slot selects slot 1");

		const auto swapSlot = reg.Call("motion.formation", R"({"action":"swap_slots","from_slot":0,"to_slot":2})");
		Check(swapSlot.BoolPath("ok", false) &&
		      swapSlot.Find("slots") && swapSlot.Find("slots")->Size() == 3 &&
		      swapSlot.Find("slots")->At(0)->StringPath("character", "") == "fktn" &&
		      swapSlot.Find("slots")->At(2)->StringPath("character", "") == "hski",
		      "motion.formation swap_slots swaps slot 0 and slot 2 actors");

		// 5. motion.transport under formation.active
		const auto playRes = reg.Call("motion.transport", R"({"action":"play"})");
		Check(playRes.BoolPath("ok", false) && core.player.state == PlaybackState::Playing,
		      "motion.transport play works under formation.active");
		const auto seekRes = reg.Call("motion.transport", R"({"action":"seek","value":0.015})");
		Check(seekRes.BoolPath("ok", false) && std::fabs(core.player.currentTime - 0.015f) < 0.005f,
		      "motion.transport seek updates timeline");
		const auto speedRes = reg.Call("motion.transport", R"({"action":"speed","value":1.5})");
		Check(speedRes.BoolPath("ok", false) && std::fabs(core.player.playbackSpeedMultiplier - 1.5f) < 0.01f,
		      "motion.transport speed updates playbackSpeedMultiplier");
		const auto offsetBlocked = reg.Call("motion.transport", R"({"action":"offset","offset":[0,0,0]})");
		Check(!offsetBlocked.BoolPath("ok", true) && offsetBlocked.StringPath("status", "") == "Unsupported",
		      "motion.transport offset retains GkControlCore Unsupported under formation.active");

		// 6. diag.physics across all 3 slots + top-level selected slot fields
		for (int i = 0; i < 3; ++i)
		{
			auto& snap = ensemblePhys[static_cast<size_t>(i)].snapshot;
			snap.version = GAKU_PHYSICS_DIAGNOSTICS_VERSION;
			snap.size = sizeof(snap);
			snap.requested_backend = 2;
			snap.actual_backend = 2;
			snap.bridge_state = GBB_STATE_INJECTING;
			snap.solved_bones = 12 + static_cast<uint32_t>(i);
			snap.bound_bones = 20;
			snap.actor = reinterpret_cast<uintptr_t>(
				core.sceneActorRegistry.Resolve(core.formation.slots[static_cast<size_t>(i)].actorToken,
				                                core.formation.actorEpoch));
			snap.sequence = 100 + static_cast<uint64_t>(i);
			snap.unity_frame = 500;
			ensemblePhys[static_cast<size_t>(i)].reason = "native";
		}
		const auto physRes = reg.CallWithSizeRetry("diag.physics");
		Check(physRes.BoolPath("ok", false) && physRes.BoolPath("available", false) &&
		      physRes.BoolPath("formationActive", false) &&
		      physRes.IntPath("primarySlotIndex", -1) == 1 &&
		      physRes.IntPath("solvedBones", 0) == 13 &&
		      physRes.Find("slots") && physRes.Find("slots")->Size() == 3,
		      "diag.physics returns all 3 ensemble slots and top-level selected slot fields");

		// 6b. If selected slot (1) has no snapshot yet, diag.physics falls back to first active slot (0)
		ensemblePhys[1].snapshot.actor = 0;
		const auto physFallback = reg.Call("diag.physics");
		Check(physFallback.BoolPath("ok", false) && physFallback.IntPath("primarySlotIndex", -1) == 0 &&
		      physFallback.IntPath("solvedBones", 0) == 12,
		      "diag.physics falls back to first populated slot when selected slot snapshot is missing");

		// 7. diag.face filtered diagnostics on selected actor
		auto* selTrack = core.TrackForSlot(1);
		Check(selTrack != nullptr, "selected slot has track");
		if (selTrack)
		{
			auto& b = selTrack->controller.bindings[actor2];
			b.actor = actor2;
			b.face.diagnosticStatus = GAKU_FACE_BOUND;
			b.face.diagnosticSequence = 42;
			b.face.diagnosticUnityFrame = 501;
			b.face.diagnosticTime = 0.5f;
			GakuFaceChannelDiagnostic ch0{}, ch1{}, ch2{};
			std::snprintf(ch0.name, sizeof(ch0.name), "mouth_a"); ch0.index = 1; ch0.target = 50.f; ch0.before = 0.f; ch0.after = 50.f;
			std::snprintf(ch1.name, sizeof(ch1.name), "eye_blink"); ch1.index = 2; ch1.target = 0.f; ch1.before = 0.f; ch1.after = 0.f;
			std::snprintf(ch2.name, sizeof(ch2.name), "mouth_i"); ch2.index = 3; ch2.target = 30.f; ch2.before = 0.f; ch2.after = 10.f;
			b.face.diagnosticChannels = {ch0, ch1, ch2};
		}
		const auto faceActive = reg.CallWithSizeRetry("diag.face", R"({"only_active":true,"only_diff":false})");
		Check(faceActive.BoolPath("ok", false) && faceActive.IntPath("matchedCount", 0) == 2 &&
		      faceActive.IntPath("slotIndex", -1) == 1,
		      "diag.face filters active channels on selected formation actor");
		const auto faceDiff = reg.Call("diag.face", R"({"only_active":true,"only_diff":true,"filter":"mouth"})");
		Check(faceDiff.BoolPath("ok", false) && faceDiff.IntPath("matchedCount", 0) == 1 &&
		      faceDiff.Find("channels")->At(0)->StringPath("name", "") == "mouth_i",
		      "diag.face only_diff + filter returns mismatched channel");

		// 8. motion.experiment updates memory without touching control.json
		const auto expRead = reg.Call("motion.experiment");
		Check(expRead.BoolPath("ok", false) && !expRead.BoolPath("updated", true) &&
		      expRead.IntPath("secondary_physics_backend", -1) == 2,
		      "motion.experiment read-only returns current settings");
		const auto expSet = reg.Call("motion.experiment",
			R"({"secondary_physics_backend":1,"before_quartz_experiment":false,"preserve_animator":true,"miku_mouth_fit":false,"waist_support":false})");
		Check(expSet.BoolPath("ok", false) && expSet.BoolPath("updated", false) &&
		      expSet.IntPath("secondary_physics_backend", -1) == 1 &&
		      !expSet.BoolPath("before_quartz_experiment", true) &&
		      expSet.BoolPath("preserve_animator", false) &&
		      !expSet.BoolPath("miku_mouth_fit", true) &&
		      !expSet.BoolPath("waist_support", true) &&
		      core.config.secondaryPhysicsBackend == 1 &&
		      !core.player.controller.IsExperimentalWaistSupportEnabled(),
		      "motion.experiment updates live settings in memory");
		core.SetSlotFacialWeights(1, {1.25f, 0.5f, 1.5f, 1.0f});
		const auto mouthSet = reg.Call("motion.experiment", R"({"mouth_weight":0.75})");
		const auto mouthRead = reg.Call("motion.experiment");
		const auto& selectedWeights = selTrack->controller.facialWeights;
		Check(mouthSet.BoolPath("ok", false) && mouthSet.BoolPath("updated", false) &&
		      mouthRead.FloatPath("mouth_weight", -1.0f) == 0.75f &&
		      selectedWeights.overall == 1.25f && selectedWeights.brow == 0.5f &&
		      selectedWeights.eye == 1.5f && selectedWeights.mouth == 0.75f &&
		      core.formation.slots[0].facialWeights.mouth == 1.0f,
		      "live mouth adjustment is local to the selected actor and preserves the other weights");
		core.captureSuspended = true;
		const auto mouthBlocked = reg.Call("motion.experiment", R"({"mouth_weight":1})");
		core.captureSuspended = false;
		const auto mouthOutOfRange = reg.Call("motion.experiment", R"({"mouth_weight":2.01})");
		Check(mouthBlocked.StringPath("status", "") == "Protected" &&
		      mouthOutOfRange.StringPath("status", "") == "InvalidArgument" && selectedWeights.mouth == 0.75f,
		      "live mouth adjustment rejects reserved contexts and invalid values");
		const FileSignature controlAfter = fs::exists(controlPath, ec) ? StatFile(MotionPathToUtf8(controlPath)) : FileSignature{};
		Check(controlBefore == controlAfter, "motion.experiment does not touch control.json on disk");

		// 9. diag.burst summary & optional dump_trace
		burstSummary.beforeQuartz = true;
		burstSummary.requestedBackend = 2;
		burstSummary.actualBackend = 2;
		burstSummary.multiReason = "native";
		burstSummary.multiSlots.resize(3);
		burstSummary.multiSlots[1].token = 77;
		burstSummary.multiSlots[1].actor = actor2;
		burstSummary.multiSlots[1].reason = "native";
		burstSummary.multiSlots[1].status.state = GBB_STATE_INJECTING;
		burstSummary.multiSlots[1].status.writes = 24;
		burstSummary.multiSlots[1].status.injected = 1;
		const auto burstRes = reg.Call("diag.burst", R"({"dump_trace":true})");
		Check(burstRes.BoolPath("ok", false) && burstRes.StringPath("mode", "") == "multi" &&
		      burstRes.IntPath("state", 0) == GBB_STATE_INJECTING &&
		      burstRes.StringPath("reason", "") == "native" &&
		      !burstRes.BoolPath("fault", true) &&
		      burstRes.IntPath("writes", 0) == 24 &&
		      burstRes.BoolPath("beforeQuartz", false) &&
		      burstRes.BoolPath("traceDumped", false) && dumpCalls == 1,
		      "diag.burst exposes multi-slot burst summary, beforeQuartz, and dump_trace");

		// 10. motion.scene_nodes list / apply / release
		SceneNodesTest::Fixture snFix;
		snFix.StandardTree();
		core.stageManager.api = snFix.manager.api;
		core.stageManager.candidates = snFix.manager.candidates;
		core.stageManager.currentSceneName = "Photography";
		core.stageManager.candidatesDiscovered = true;
		core.stageManager.SetInjectionEnabled(true);
		core.player.state = PlaybackState::Preview;
		core.RefreshSceneNodes();
		const auto snList = reg.CallWithSizeRetry("motion.scene_nodes", R"({"action":"list"})");
		Check(snList.BoolPath("ok", false) && snList.IntPath("count", 0) == 2,
		      "motion.scene_nodes list returns 2 eligible nodes");
		const auto snApply = reg.Call("motion.scene_nodes",
			R"({"action":"apply","updates":[{"name":"Banner","active":false}]})");
		Check(snApply.BoolPath("ok", false) && snApply.StringPath("status", "") == "Ok",
		      "motion.scene_nodes apply updates visibility");
		const auto snRelease = reg.Call("motion.scene_nodes", R"({"action":"release"})");
		Check(snRelease.BoolPath("ok", false) && snRelease.StringPath("status", "") == "Ok",
		      "motion.scene_nodes release restores baseline");

		// 11. Solo mode: transition back to 1 actor and verify solo diag.physics + solo motion.load + offset
		core.PublishSceneActors({{actor1, 101, "hski", "Saki", "Saki", "face1"}});
		core.currentActor = actor1;
		Check(!core.formation.active, "single actor returns formation.active to false");
		const auto soloPhysEmpty = reg.Call("diag.physics");
		Check(!soloPhysEmpty.BoolPath("ok", true) &&
		      soloPhysEmpty.StringPath("reason", "") == "no_physics_snapshot_for_actor",
		      "solo diag.physics reports no_physics_snapshot_for_actor when actor snapshot is empty");
		singlePhys.snapshot.version = GAKU_PHYSICS_DIAGNOSTICS_VERSION;
		singlePhys.snapshot.size = sizeof(singlePhys.snapshot);
		singlePhys.snapshot.actor = reinterpret_cast<uintptr_t>(actor1);
		singlePhys.snapshot.requested_backend = 2;
		singlePhys.snapshot.actual_backend = 2;
		singlePhys.snapshot.solved_bones = 15;
		singlePhys.reason = "native";
		const auto soloPhysOk = reg.Call("diag.physics");
		Check(soloPhysOk.BoolPath("ok", false) && !soloPhysOk.BoolPath("formationActive", true) &&
		      soloPhysOk.IntPath("solvedBones", 0) == 15,
		      "solo diag.physics returns single-actor snapshot");
		const auto soloLoad = reg.Call("motion.load", R"({"motion_key":"solo_song","autoplay":true})");
		Check(soloLoad.BoolPath("ok", false) && soloLoad.StringPath("loadedMotionKey", "") == "solo_song" &&
		      core.player.state == PlaybackState::Playing,
		      "solo motion.load supports autoplay=true");
		const auto soloOffset = reg.Call("motion.transport", R"({"action":"offset","offset":[0.1,0.2,0.3]})");
		Check(soloOffset.BoolPath("ok", false) &&
		      std::fabs(core.player.controller.initialPositionOffset.x - 0.1f) < 1e-4f,
		      "solo motion.transport offset applies in solo mode");

		// 12. Enhanced list/load/transport/formation against Core
		const auto filteredList = reg.Call("motion.list", R"({"filter":"beyond"})");
		Check(filteredList.BoolPath("ok", false) && filteredList.IntPath("motionCount", 0) == 1 &&
		      filteredList.IntPath("totalMotionCount", 0) == 2,
		      "Core motion.list filter matches Beyond the way");

		const auto loadPreviewMode = reg.Call("motion.load", R"({"motion_key":"solo_song","mode":"preview","autoplay":true})");
		Check(loadPreviewMode.BoolPath("ok", false) && core.player.state == PlaybackState::Preview,
		      "Core motion.load mode=preview overrides autoplay");
		const auto loadPlayMode = reg.Call("motion.load", R"({"motion_key":"solo_song","mode":"play"})");
		Check(loadPlayMode.BoolPath("ok", false) && core.player.state == PlaybackState::Playing,
		      "Core motion.load mode=play starts playback");

		const auto trSeekFrame = reg.Call("motion.transport", R"({"action":"seek_frame","frame":3})");
		Check(trSeekFrame.BoolPath("ok", false) && core.player.state == PlaybackState::Paused,
		      "Core motion.transport seek_frame pauses at frame");
		const auto trStepFrame = reg.Call("motion.transport", R"({"action":"step_frame","delta":1})");
		Check(trStepFrame.BoolPath("ok", false) && core.player.state == PlaybackState::Paused,
		      "Core motion.transport step_frame steps forward");
		const auto trPlayMode = reg.Call("motion.transport", R"({"action":"play_mode","mode":"list_loop"})");
		Check(trPlayMode.BoolPath("ok", false) && core.playlist.mode == PlaylistMode::ListLoop,
		      "Core motion.transport play_mode updates playlist mode");
		const auto trReload = reg.Call("motion.transport", R"({"action":"reload"})");
		Check(trReload.BoolPath("ok", false) && core.player.state == PlaybackState::Paused,
		      "Core motion.transport reload reloads current motion");
		const auto trCycle = reg.Call("motion.transport", R"({"action":"cycle","delta":1})");
		Check(trCycle.BoolPath("ok", false) && core.loadedMotionKey == "Beyond the way",
		      "Core motion.transport cycle switches track");

		const auto fmSetOff = reg.Call("motion.formation",
			R"({"action":"set_offset","slot_index":0,"offset":[0.25,0.5,-0.25],"yaw_degrees":30})");
		Check(fmSetOff.BoolPath("ok", false) &&
		      std::fabs(core.formation.slots[0].offset.x - 0.25f) < 1e-4f &&
		      std::fabs(core.formation.slots[0].yawDegrees - 30.0f) < 1e-4f,
		      "Core motion.formation set_offset updates slot offset and yaw");
		const auto fmResetOff = reg.Call("motion.formation", R"({"action":"reset_offset","slot_index":0})");
		Check(fmResetOff.BoolPath("ok", false) && std::fabs(core.formation.slots[0].offset.x) < 1e-4f,
		      "Core motion.formation reset_offset restores default offset");

		// 13. motion.camera against Core (make camera bridge available)
		core.camera.fnGetCamera = [] { return reinterpret_cast<void*>(0x10); };
		core.camera.fnGetTransform = [](void*) { return reinterpret_cast<void*>(0x20); };
		core.camera.fnAlive = [](void* object) { return object != nullptr; };
		core.camera.fnWrite = [](void*, void*, const GakuMotion::CameraFrame&) {};
		core.camera.fnRead = [](void*, void*, GakuMotion::CameraFrame& out) { out.fov = 45; return true; };
		core.camera.fnActorPose = [](void*, GakuMotion::Vector3&, GakuMotion::Quaternion&, GakuMotion::Vector3&) { return false; };
		core.camera.Publish();

		const auto camRead = reg.Call("motion.camera", "{}");
		Check(camRead.BoolPath("ok", false) && !camRead.BoolPath("updated", true),
		      "Core motion.camera {} reads current camera state");
		const auto camSet = reg.Call("motion.camera",
			R"({"preset":"look_at","follow_target":"head","slot_index":0,"fov":35,"studio_focus_mode":"eyes","studio_focus_distance":2.5,"offset":[0.1,0.8,2.2]})");
		Check(camSet.BoolPath("ok", false) && camSet.StringPath("preset", "") == "look_at" &&
		      core.camera.settings.enabled &&
		      core.camera.settings.mode == CameraMode::Follow &&
		      core.camera.settings.followBehavior == FollowBehavior::LookAt &&
		      core.camera.settings.followActor &&
		      core.camera.settings.followTarget == CameraFollowTarget::Head &&
		      std::fabs(core.camera.settings.followFov - 35.0f) < 1e-4f &&
		      std::fabs(core.camera.settings.transformLookAt.position.z - 2.2f) < 1e-4f,
		      "Core motion.camera applies UI-semantic preset, target, focus, and offset");
		const auto camVmd = reg.Call("motion.camera", R"({"preset":"vmd"})");
		Check(camVmd.BoolPath("ok", false) &&
		      core.camera.settings.enabled &&
		      core.camera.settings.mode == CameraMode::Track &&
		      !core.camera.settings.followActor,
		      "Core motion.camera vmd preset clears single-actor follow");
		const auto camGame = reg.Call("motion.camera", R"({"preset":"game"})");
		Check(camGame.BoolPath("ok", false) && !core.camera.settings.enabled,
		      "Core motion.camera game disables camera takeover");

		// 14. motion.stage against Core
		const auto stageRead = reg.Call("motion.stage", "{}");
		Check(stageRead.BoolPath("ok", false) && stageRead.StringPath("backdrop", "") == "native",
		      "Core motion.stage {} reads stage state");
		const auto stageSet = reg.Call("motion.stage",
			R"({"backdrop":"solid_color","color_preset":"blue","lighting_effects":false,"load_replacement":"env_3d_live_all001-00-noon"})");
		Check(stageSet.BoolPath("ok", false) &&
		      core.stageManager.settings.hideBackground &&
		      core.stageManager.settings.greenScreenActive &&
		      core.stageManager.settings.overrideCameraClear &&
		      !core.stageManager.settings.lightingEffectsEnabled &&
		      core.stageManager.settings.loadReplacementKey == "env_3d_live_all001-00-noon",
		      "Core motion.stage updates backdrop, color preset, lighting, and load_replacement");
		const auto stageBadRepl = reg.Call("motion.stage", R"({"load_replacement":"invalid_stage_key"})");
		Check(!stageBadRepl.BoolPath("ok", true) && stageBadRepl.StringPath("status", "") == "InvalidArgument",
		      "Core motion.stage rejects unknown load_replacement");

		// 15. motion.facial against Core
		const auto facialSet = reg.Call("motion.facial", R"({"overall":1.4,"brow":0.8,"eye":1.2,"mouth":0.6})");
		Check(facialSet.BoolPath("ok", false) &&
		      std::fabs(core.player.controller.facialWeights.overall - 1.4f) < 1e-4f &&
		      std::fabs(core.player.controller.facialWeights.mouth - 0.6f) < 1e-4f,
		      "Core motion.facial updates facial weights");
		const auto facialReset = reg.Call("motion.facial", R"({"reset":true})");
		Check(facialReset.BoolPath("ok", false) &&
		      std::fabs(core.player.controller.facialWeights.overall - 1.0f) < 1e-4f &&
		      std::fabs(core.player.controller.facialWeights.mouth - 1.0f) < 1e-4f,
		      "Core motion.facial reset restores defaults");

		// 16. motion.bone against Core
		const auto boneSet = reg.Call("motion.bone",
			R"({"action":"set","bone":"leftupperarm","pitch":-8,"yaw":4,"roll":12,"space_world":true,"symmetrical":true})");
		Check(boneSet.BoolPath("ok", false) && boneSet.IntPath("effective_count", 0) >= 2 &&
		      core.effectiveOverrides.Find(13, "LeftUpperArm") != nullptr &&
		      core.effectiveOverrides.Find(14, "RightUpperArm") != nullptr,
		      "Core motion.bone set resolves bone name and symmetrical mirror");
		const auto boneMaster = reg.Call("motion.bone", R"({"action":"set_master","enabled":false})");
		Check(boneMaster.BoolPath("ok", false) && !core.masterOverridesEnabled,
		      "Core motion.bone set_master toggles masterOverridesEnabled");
		const auto boneResetAll = reg.Call("motion.bone", R"({"action":"reset_all"})");
		Check(boneResetAll.BoolPath("ok", false) && core.effectiveOverrides.offsets.empty(),
		      "Core motion.bone reset_all clears live overrides");

		// 17. motion.gaze against Core
		const auto gazeSet = reg.Call("motion.gaze",
			R"({"mode":"desktop_on","desktop_look_at":false,"eye_weight":0.85,"head_weight":0.35,"body_weight":0.15})");
		Check(gazeSet.BoolPath("ok", false) &&
		      core.lookAt.gazeMode.load() == GazeMode::DesktopOn &&
		      !core.lookAt.desktopLookAtEnabled.load() &&
		      std::fabs(core.lookAt.eyeWeight.load() - 0.85f) < 1e-4f,
		      "Core motion.gaze updates gaze settings");

		// 18. motion.studio against Core
		const auto studioLight = reg.Call("motion.studio",
			R"({"action":"set_lighting","lighting":{"enabled":true,"key_intensity":2.2}})");
		Check(studioLight.BoolPath("ok", false) && core.studioSettings.lighting.enabled &&
		      std::fabs(core.studioSettings.lighting.keyIntensity - 2.2f) < 1e-4f,
		      "Core motion.studio set_lighting updates lighting settings");
		const auto studioVideo = reg.Call("motion.studio",
			R"({"action":"set_video","video":{"enabled":true,"path":"C:\\media\\stage.mp4","width":2.5}})");
		Check(studioVideo.BoolPath("ok", false) && core.studioSettings.video.enabled &&
		      core.studioSettings.video.path == "C:\\media\\stage.mp4",
		      "Core motion.studio set_video updates video settings");
		const auto studioReset = reg.Call("motion.studio", R"({"action":"reset"})");
		Check(studioReset.BoolPath("ok", false) && !core.studioSettings.lighting.enabled &&
		      !core.studioSettings.video.enabled,
		      "Core motion.studio reset restores defaults");

		adapter.Shutdown();
		fs::remove_all(fixture, ec);
	}
}
