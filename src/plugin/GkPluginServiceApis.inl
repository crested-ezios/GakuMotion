// The loader copies this domain service table. No new loader ABI or DLL export
// is needed, and the resident functions reject mutations after shutdown.
template<class Function>
GakuMotion::control::v0::Error ControlCall(Function&& function) noexcept
{
	try { return function(GakuMotion::Core::Instance()); }
	catch (...) { return GakuMotion::control::v0::Error::Failed; }
}

GakuStatus PublishControlApi()
{
	using namespace GakuMotion::control::v0;
	const Api service{Version, sizeof(Api),
		[](uint32_t size, State* output) { return ControlCall([&](auto& core) { return core.ReadControlState(size, output); }); },
		[](uint32_t size, Capabilities* output) { return ControlCall([&](auto& core) { return core.ReadControlCapabilities(size, output); }); },
		[](uint64_t revision, uint32_t index, uint32_t size, Motion* output) {
			return ControlCall([&](auto& core) { return core.ReadControlMotion(revision, index, size, output); }); },
		[](const Command* command, uint64_t* ticket) {
			if (ticket) *ticket = 0;
			return ControlCall([&](auto& core) { return core.SubmitControl(command, ticket); }); },
		[](uint64_t ticket, uint32_t size, Result* output) { return ControlCall([&](auto& core) { return core.PollControl(ticket, size, output); }); },
		[](uint64_t ticket) { return ControlCall([&](auto& core) { return core.ReleaseControl(ticket); }); }};
	return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext, ServiceName, sizeof(service), &service);
}

template<class Function>
GakuMotion::control::v1::Error ControlV1Call(Function&& function) noexcept
{
	try { return function(GakuMotion::Core::Instance()); }
	catch (...) { return GakuMotion::control::v1::Error::Failed; }
}

GakuStatus PublishControlV1Api()
{
	using namespace GakuMotion::control::v1;
	const Api service{Version, sizeof(Api),
		[](uint32_t size, State* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1State(size, output); }); },
		[](uint64_t revision, uint32_t index, uint32_t size, TrackInfo* output) {
			return ControlV1Call([&](auto& core) { return core.ReadControlV1Track(revision, index, size, output); }); },
		[](uint32_t size, FormationState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1Formation(size, output); }); },
		[](uint64_t revision, uint32_t slotIndex, uint32_t size, FormationSlot* output) {
			return ControlV1Call([&](auto& core) { return core.ReadControlV1FormationSlot(revision, slotIndex, size, output); }); },
		[](uint32_t size, CameraState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1Camera(size, output); }); },
		[](uint32_t size, StageState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1Stage(size, output); }); },
		[](int32_t slotIndex, uint32_t size, FacialState* output) {
			return ControlV1Call([&](auto& core) { return core.ReadControlV1Facial(slotIndex, size, output); }); },
		[](uint32_t size, BoneState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1BoneState(size, output); }); },
		[](uint64_t revision, uint32_t index, uint32_t size, BoneOverrideItem* output) {
			return ControlV1Call([&](auto& core) { return core.ReadControlV1BoneOverride(revision, index, size, output); }); },
		[](int32_t humanoidId, uint32_t size, BoneOverrideItem* output) {
			return ControlV1Call([&](auto& core) { return core.ReadControlV1BoneByHumanoidId(humanoidId, size, output); }); },
		[](uint32_t size, GazeState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1Gaze(size, output); }); },
		[](uint32_t size, StudioState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1Studio(size, output); }); },
		[](uint32_t size, ExperimentState* output) { return ControlV1Call([&](auto& core) { return core.ReadControlV1Experiments(size, output); }); },
		[](const Command* command, uint64_t* ticket) {
			if (ticket) *ticket = 0;
			return ControlV1Call([&](auto& core) { return core.SubmitControlV1(command, ticket); }); },
		[](uint64_t ticket, uint32_t size, Result* output) { return ControlV1Call([&](auto& core) { return core.PollControlV1(ticket, size, output); }); },
		[](uint64_t ticket) { return ControlV1Call([&](auto& core) { return core.ReleaseControlV1(ticket); }); }};
	return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext, ServiceName, sizeof(service), &service);
}

template<class T>
GakuStatus ValidateDiagOutput(const T* ptr) noexcept
{
	if (!ptr) return GAKU_E_INVALID_ARGUMENT;
	if (ptr->abiVersion != 0 && ptr->abiVersion != GAKU_MOTION_DIAGNOSTICS_VERSION) return GAKU_E_VERSION;
	if (ptr->structSize != 0 && ptr->structSize != sizeof(T)) return GAKU_E_SIZE;
	return GAKU_OK;
}

template<size_t N>
void CopyDiagText(char (&dst)[N], const std::string& src) noexcept
{
	std::snprintf(dst, N, "%s", src.c_str());
}

bool DiagIsUnityMainThread() noexcept
{
	return !GakuMotion::host::mainThread.isMainThread ||
		GakuMotion::host::mainThread.isMainThread(GakuMotion::host::mainThread.context) != 0;
}

GakuStatus PublishDiagnosticsApi()
{
	static GakuMotionDiagnosticsServiceV1 service{};
	service.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
	service.structSize = sizeof(service);
	service.context = &GakuMotion::Core::Instance();

	service.readCameraSample = [](void* ctx, GakuMotionCameraSampleV1* output) -> GakuStatus
	{
		if (!ctx) return GAKU_E_INVALID_ARGUMENT;
		if (const auto v = ValidateDiagOutput(output); v != GAKU_OK) return v;
		if (!DiagIsUnityMainThread()) return GAKU_E_CONFLICT;
		try
		{
			auto& core = *static_cast<GakuMotion::Core*>(ctx);
			std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
			GakuMotionCameraSampleV1 sample{};
			sample.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			sample.structSize = sizeof(sample);
			const auto camSnap = core.camera.ReadSnapshot();
			if (camSnap.available && !core.captureSuspended && core.InjectionAllowed() &&
				core.camera.fnGetCamera && core.camera.fnAlive && core.camera.fnGetTransform && core.camera.fnRead)
			{
				void* current = core.camera.fnGetCamera();
				if (current && core.camera.fnAlive(current))
				{
					void* transform = core.camera.fnGetTransform(current);
					GakuMotion::CameraFrame frame{};
					if (transform && core.camera.fnRead(current, transform, frame))
					{
						sample.hasOutput = 1u;
						sample.orthographic = (frame.flags & 1u) ? 1u : 0u;
						sample.position[0] = frame.position.x;
						sample.position[1] = frame.position.y;
						sample.position[2] = frame.position.z;
						sample.rotation[0] = frame.rotation.x;
						sample.rotation[1] = frame.rotation.y;
						sample.rotation[2] = frame.rotation.z;
						sample.rotation[3] = frame.rotation.w;
						sample.fov = frame.fov;
						sample.orthographicSize = frame.orthographicSize;

						GakuMotion::CameraProjectionSample proj{};
						if (core.camera.fnReadProjection && core.camera.fnReadProjection(current, proj))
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
						if (core.camera.fnReadFocus && core.camera.fnReadFocus(current, focus))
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
		}
		catch (...) { return GAKU_E_INTERNAL; }
	};

	service.getPhysicsSummary = [](void* ctx, GakuMotionPhysicsDiagSummaryV1* output) -> GakuStatus
	{
		if (!ctx) return GAKU_E_INVALID_ARGUMENT;
		if (const auto v = ValidateDiagOutput(output); v != GAKU_OK) return v;
		try
		{
			auto& core = *static_cast<GakuMotion::Core*>(ctx);
			std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
			GakuMotionPhysicsDiagSummaryV1 summary{};
			summary.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			summary.structSize = sizeof(summary);
			summary.formationActive = core.formation.active ? 1u : 0u;
			summary.selectedSlotIndex = core.formation.selectedSlotIndex;
			summary.primarySlotIndex = -1;

			if (core.formation.active)
			{
				const size_t totalSlots = (std::max)(core.formation.slots.size(), g_ensemblePhysics.size());
				summary.slotCount = static_cast<uint32_t>(totalSlots);
				int primaryIdx = -1;
				const int sel = core.formation.selectedSlotIndex;
				if (sel >= 0 && static_cast<size_t>(sel) < g_ensemblePhysics.size() &&
					g_ensemblePhysics[static_cast<size_t>(sel)].diagnostic.actor != 0)
				{
					primaryIdx = sel;
				}
				else
				{
					for (size_t i = 0; i < g_ensemblePhysics.size(); ++i)
					{
						if (g_ensemblePhysics[i].diagnostic.actor != 0)
						{
							primaryIdx = static_cast<int>(i);
							break;
						}
					}
				}
				summary.primarySlotIndex = primaryIdx;
				if (primaryIdx >= 0)
				{
					const auto& ph = g_ensemblePhysics[static_cast<size_t>(primaryIdx)];
					summary.available = 1u;
					summary.primary = ph.diagnostic;
					CopyDiagText(summary.reason, ph.reason);
				}
				else
				{
					CopyDiagText(summary.reason, "no_physics_snapshot_for_actor");
				}
			}
			else
			{
				summary.slotCount = g_physicsDiagnostic.actor != 0 ? 1u : 0u;
				if (g_physicsDiagnostic.actor != 0)
				{
					summary.available = 1u;
					summary.primarySlotIndex = 0;
					summary.primary = g_physicsDiagnostic;
					CopyDiagText(summary.reason, g_physicsReason);
				}
				else
				{
					CopyDiagText(summary.reason, "no_physics_snapshot_for_actor");
				}
			}
			*output = summary;
			return GAKU_OK;
		}
		catch (...) { return GAKU_E_INTERNAL; }
	};

	service.getPhysicsSlot = [](void* ctx, uint32_t slotIndex, GakuMotionPhysicsDiagSlotV1* output) -> GakuStatus
	{
		if (!ctx) return GAKU_E_INVALID_ARGUMENT;
		if (const auto v = ValidateDiagOutput(output); v != GAKU_OK) return v;
		try
		{
			auto& core = *static_cast<GakuMotion::Core*>(ctx);
			std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
			GakuMotionPhysicsDiagSlotV1 slot{};
			slot.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			slot.structSize = sizeof(slot);
			slot.slotIndex = slotIndex;

			if (!core.formation.active)
			{
				if (slotIndex != 0) return GAKU_E_INVALID_ARGUMENT;
				if (!core.formation.slots.empty())
				{
					const auto& fm = core.formation.slots[0];
					slot.occupied = fm.occupied ? 1u : 0u;
					slot.actorToken = fm.actorToken;
					CopyDiagText(slot.character, fm.character);
					CopyDiagText(slot.displayName, fm.displayName);
					CopyDiagText(slot.physicsBackend, fm.physicsBackend);
				}
				slot.available = g_physicsDiagnostic.actor != 0 ? 1u : 0u;
				slot.snapshot = g_physicsDiagnostic;
				CopyDiagText(slot.reason, g_physicsReason);
			}
			else
			{
				const size_t totalSlots = (std::max)(core.formation.slots.size(), g_ensemblePhysics.size());
				if (slotIndex >= totalSlots) return GAKU_E_INVALID_ARGUMENT;
				if (slotIndex < core.formation.slots.size())
				{
					const auto& fm = core.formation.slots[slotIndex];
					slot.occupied = fm.occupied ? 1u : 0u;
					slot.actorToken = fm.actorToken;
					CopyDiagText(slot.character, fm.character);
					CopyDiagText(slot.displayName, fm.displayName);
					CopyDiagText(slot.physicsBackend, fm.physicsBackend);
				}
				if (slotIndex < g_ensemblePhysics.size())
				{
					const auto& ph = g_ensemblePhysics[slotIndex];
					slot.available = ph.diagnostic.actor != 0 ? 1u : 0u;
					slot.snapshot = ph.diagnostic;
					CopyDiagText(slot.reason, ph.reason);
				}
			}
			*output = slot;
			return GAKU_OK;
		}
		catch (...) { return GAKU_E_INTERNAL; }
	};

	service.readFaceDiagnostics = [](void* ctx, const GakuMotionFaceDiagQueryV1* query,
		GakuMotionFaceDiagHeaderV1* header, uint32_t channelCapacity, GakuFaceChannelDiagnostic* channels) -> GakuStatus
	{
		if (!ctx) return GAKU_E_INVALID_ARGUMENT;
		if (const auto v = ValidateDiagOutput(header); v != GAKU_OK) return v;
		if (query)
		{
			if (const auto qv = ValidateDiagOutput(query); qv != GAKU_OK) return qv;
		}
		if (channelCapacity > 0 && !channels) return GAKU_E_INVALID_ARGUMENT;
		if (!DiagIsUnityMainThread()) return GAKU_E_CONFLICT;

		try
		{
			auto& core = *static_cast<GakuMotion::Core*>(ctx);
			std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
			GakuMotionFaceDiagHeaderV1 outHeader{};
			outHeader.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			outHeader.structSize = sizeof(outHeader);
			outHeader.resolvedSlotIndex = -1;

			if (core.player.state == GakuMotion::PlaybackState::Stopped)
			{
				CopyDiagText(outHeader.reason, "no_face_snapshot_for_actor");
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
			if (query)
			{
				const size_t len = strnlen(query->filter, sizeof(query->filter));
				filter.assign(query->filter, len);
			}

			void* actor = nullptr;
			GakuMotion::MotionPlayer* track = nullptr;
			int resolvedSlot = -1;
			auto tryActor = [&](void* candidate, int slotIdx) -> bool
			{
				if (!candidate) return false;
				auto* t = core.PlayerForActor(candidate);
				if (!t) t = &core.player;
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
				if (static_cast<size_t>(requestedSlot) < core.formation.slots.size())
				{
					const auto& s = core.formation.slots[static_cast<size_t>(requestedSlot)];
					if (s.occupied && s.actorToken != 0)
					{
						tryActor(core.sceneActorRegistry.Resolve(s.actorToken, core.formation.actorEpoch), requestedSlot);
					}
				}
			}
			else if (core.formation.active)
			{
				if (const auto* sel = core.formation.SelectedSlot(); sel && sel->occupied && sel->actorToken != 0)
				{
					tryActor(core.sceneActorRegistry.Resolve(sel->actorToken, core.formation.actorEpoch), sel->slotIndex);
				}
				if (!actor)
				{
					for (const auto& s : core.formation.slots)
					{
						if (s.occupied && s.actorToken != 0 &&
							tryActor(core.sceneActorRegistry.Resolve(s.actorToken, core.formation.actorEpoch), s.slotIndex))
							break;
					}
				}
			}
			else
			{
				if (!tryActor(core.player.controller.targetActor, core.formation.selectedSlotIndex) &&
					!tryActor(core.currentActor, core.formation.selectedSlotIndex))
				{
					if (!core.player.controller.bindings.empty())
					{
						tryActor(core.player.controller.bindings.begin()->first, core.formation.selectedSlotIndex);
					}
				}
			}

			if (!actor || !track)
			{
				CopyDiagText(outHeader.reason, "no_face_snapshot_for_actor");
				*header = outHeader;
				return GAKU_OK;
			}
			auto it = track->controller.bindings.find(actor);
			if (it == track->controller.bindings.end())
			{
				CopyDiagText(outHeader.reason, "no_face_snapshot_for_actor");
				*header = outHeader;
				return GAKU_OK;
			}

			auto& face = it->second.face;
			face.Observe();

			const uint32_t total = static_cast<uint32_t>(
				(std::min)(face.diagnosticChannels.size(), static_cast<size_t>(GAKU_FACE_DIAGNOSTICS_CAPACITY)));
			uint32_t matched = 0;
			uint32_t emitted = 0;
			const uint32_t maxEmit = (std::min)(limit, channelCapacity);
			for (uint32_t i = 0; i < total; ++i)
			{
				const auto& ch = face.diagnosticChannels[i];
				if (!filter.empty() && std::string(ch.name).find(filter) == std::string::npos)
					continue;
				if (onlyActive &&
					std::fabs(ch.target) <= eps &&
					std::fabs(ch.before) <= eps &&
					std::fabs(ch.after) <= eps)
					continue;
				if (onlyDiff && (ch.index < 0 || std::fabs(ch.target - ch.after) <= eps))
					continue;
				++matched;
				if (emitted < maxEmit && channels)
				{
					channels[emitted++] = ch;
				}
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
			outHeader.playbackState = static_cast<int32_t>(core.player.state);
			outHeader.unityFrame = face.diagnosticUnityFrame;
			outHeader.resolvedSlotIndex = resolvedSlot;
			*header = outHeader;
			return GAKU_OK;
		}
		catch (...) { return GAKU_E_INTERNAL; }
	};

	service.getBurstSummary = [](void* ctx, GakuMotionBurstSummaryV1* output) -> GakuStatus
	{
		if (!ctx) return GAKU_E_INVALID_ARGUMENT;
		if (const auto v = ValidateDiagOutput(output); v != GAKU_OK) return v;
		try
		{
			auto& core = *static_cast<GakuMotion::Core*>(ctx);
			std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
			GakuMotionBurstSummaryV1 summary{};
			summary.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			summary.structSize = sizeof(summary);
			summary.beforeQuartz = core.config.beforeQuartzExperiment ? 1u : 0u;
			summary.sleeveDiagnostics = core.config.sleeveMuscleDiagnostics ? 1u : 0u;
			summary.requestedBackend = core.config.secondaryPhysicsBackend;
			summary.multiHasCaptureInput = g_multiBurstBridge.HasCaptureInput() ? 1u : 0u;
			summary.singleHasCaptureInput = g_burstBridge.HasCaptureInput() ? 1u : 0u;
			CopyDiagText(summary.multiReason, g_multiBurstBridge.reason);
			CopyDiagText(summary.singleReason, g_burstBridge.reason);
			summary.singleStatus = g_burstBridge.status;
			summary.singlePerf = g_burstBridge.perf;

			const size_t slotCount = (std::max)(core.formation.slots.size(), g_ensemblePhysics.size());
			summary.multiSlotCount = static_cast<uint32_t>(slotCount);

			if (core.formation.active)
			{
				int actual = 0;
				const int sel = core.formation.selectedSlotIndex;
				if (sel >= 0 && static_cast<size_t>(sel) < g_ensemblePhysics.size() &&
					g_ensemblePhysics[static_cast<size_t>(sel)].actor)
				{
					actual = g_ensemblePhysics[static_cast<size_t>(sel)].actual;
				}
				else
				{
					for (const auto& es : g_ensemblePhysics)
					{
						if (es.actor) { actual = es.actual; break; }
					}
				}
				summary.actualBackend = actual;
			}
			else
			{
				summary.actualBackend = g_physicsActual;
			}

			bool useMulti = core.formation.active && slotCount > 0;
			size_t primaryMultiIdx = 0;
			bool hasPrimaryMulti = false;
			if (useMulti)
			{
				const int sel = core.formation.selectedSlotIndex;
				if (sel >= 0 && static_cast<size_t>(sel) < slotCount)
				{
					const auto& candidate = g_multiBurstBridge.State(static_cast<size_t>(sel));
					if (candidate.token != 0 || candidate.actor != nullptr || candidate.reason != "not_requested")
					{
						primaryMultiIdx = static_cast<size_t>(sel);
						hasPrimaryMulti = true;
					}
				}
				if (!hasPrimaryMulti)
				{
					for (size_t i = 0; i < slotCount; ++i)
					{
						const auto& candidate = g_multiBurstBridge.State(i);
						if (candidate.token != 0 || candidate.actor != nullptr || candidate.reason != "not_requested")
						{
							primaryMultiIdx = i;
							hasPrimaryMulti = true;
							break;
						}
					}
				}
				if (!hasPrimaryMulti && g_burstBridge.reason != "not_requested")
					useMulti = false;
			}

			summary.multiMode = useMulti ? 1u : 0u;
			if (hasPrimaryMulti)
			{
				const auto& ms = g_multiBurstBridge.State(primaryMultiIdx);
				summary.primaryStatus = ms.status;
				summary.primaryPerf = ms.perf;
				CopyDiagText(summary.primaryReason, ms.reason);
			}
			else
			{
				summary.primaryStatus = g_burstBridge.status;
				summary.primaryPerf = g_burstBridge.perf;
				CopyDiagText(summary.primaryReason, useMulti ? g_multiBurstBridge.reason : g_burstBridge.reason);
			}

			const std::string primaryReason(summary.primaryReason);
			const bool available = (summary.primaryStatus.state != GBB_STATE_UNINITIALIZED &&
			                        summary.primaryStatus.state != GBB_STATE_UNAVAILABLE) ||
				primaryReason == "native" || primaryReason == "discovering" || primaryReason == "native_pending";
			summary.available = available ? 1u : 0u;
			*output = summary;
			return GAKU_OK;
		}
		catch (...) { return GAKU_E_INTERNAL; }
	};

	service.getBurstSlot = [](void* ctx, uint32_t slotIndex, GakuMotionBurstSlotV1* output) -> GakuStatus
	{
		if (!ctx) return GAKU_E_INVALID_ARGUMENT;
		if (const auto v = ValidateDiagOutput(output); v != GAKU_OK) return v;
		try
		{
			auto& core = *static_cast<GakuMotion::Core*>(ctx);
			std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
			const size_t slotCount = (std::max)(core.formation.slots.size(), g_ensemblePhysics.size());
			if (slotIndex >= slotCount) return GAKU_E_INVALID_ARGUMENT;
			const auto& ms = g_multiBurstBridge.State(slotIndex);
			GakuMotionBurstSlotV1 slot{};
			slot.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			slot.structSize = sizeof(slot);
			slot.slotIndex = slotIndex;
			slot.faulted = ms.faulted ? 1u : 0u;
			slot.outstanding = ms.outstanding ? 1u : 0u;
			slot.minimumFrame = ms.minimumFrame;
			slot.token = ms.token;
			slot.actor = reinterpret_cast<uint64_t>(ms.actor);
			CopyDiagText(slot.reason, ms.reason);
			slot.status = ms.status;
			slot.perf = ms.perf;
			*output = slot;
			return GAKU_OK;
		}
		catch (...) { return GAKU_E_INTERNAL; }
	};

	service.dumpBurstTrace = [](void* ctx, const wchar_t* absoluteFile,
		uint32_t outPathCapacity, char* outUtf8Path) -> GakuStatus
	{
		if (!ctx) return GAKU_E_INVALID_ARGUMENT;
		if (outPathCapacity > 0 && !outUtf8Path) return GAKU_E_INVALID_ARGUMENT;
		if (!DiagIsUnityMainThread()) return GAKU_E_CONFLICT;
		try
		{
			auto& core = *static_cast<GakuMotion::Core*>(ctx);
			std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
			std::filesystem::path targetPath;
			if (absoluteFile && *absoluteFile)
			{
				targetPath = std::filesystem::path(absoluteFile);
			}
			else if (!core.diagnosticsRoot.empty())
			{
				std::error_code ec;
				const auto dir = GakuMotion::MotionPathFromUtf8(core.diagnosticsRoot);
				std::filesystem::create_directories(dir, ec);
				targetPath = dir / "before_quartz_trace.json";
			}
			else
			{
				return GAKU_E_UNAVAILABLE;
			}
			if (outUtf8Path && outPathCapacity > 0)
			{
				const std::string utf8 = GakuMotion::MotionPathToUtf8(targetPath);
				std::snprintf(outUtf8Path, outPathCapacity, "%s", utf8.c_str());
			}
			const auto wpath = targetPath.wstring();
			int res = core.formation.active ? g_multiBurstBridge.DumpTraces(wpath.c_str()) : GBB_E_UNAVAILABLE;
			if (res == GBB_E_UNAVAILABLE) res = g_burstBridge.DumpTraces(wpath.c_str());
			if (res == GBB_OK) return GAKU_OK;
			if (res == GBB_E_UNAVAILABLE) return GAKU_E_UNAVAILABLE;
			return GAKU_E_INTERNAL;
		}
		catch (...) { return GAKU_E_INTERNAL; }
	};

	return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext,
		GAKU_SERVICE_MOTION_DIAGNOSTICS, sizeof(service), &service);
}

GakuStatus PublishActorApi()
{
	const GakuMotionActorService service{GAKU_MOTION_ACTOR_VERSION, sizeof(service),
		[](uint32_t size, GakuMotionActorSnapshot* output) -> GakuStatus {
			try { return GakuMotion::Core::Instance().ReadSelectedActor(size, output); }
			catch (...) { return GAKU_E_INTERNAL; }
		}};
	return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext,
		GAKU_MOTION_ACTOR_SERVICE, sizeof(service), &service);
}

GakuStatus PublishActorReleaseApi()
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
				if (!core.controlActive) return GAKU_E_UNAVAILABLE;
				if (!g_sceneOwner.Valid() || g_sceneOwner.sceneHandle != sceneHandle) return GAKU_OK;
				if (core.player.state == GakuMotion::PlaybackState::Playing) return GAKU_E_CONFLICT;

				const bool released = core.ReleaseActorByInstanceId(actorInstanceId, true,
					[&](void* actor, uint64_t token) -> bool
					{
#ifdef GKMOTION_ENABLE_SLEEVE_VOLUME_TRIAL
						if (!SleeveVolumeTrial::Release(token)) return false;
#endif
						if (!ReleaseActorSecondaryPhysics(core, actor, token, /*departed=*/false))
							return false;
						HelperEraseActorAnimatorCache(actor);
						return true;
					});
				if (!released)
				{
					core.ensembleRestoreUnconfirmed = true;
					core.formation.notice = "销毁或换模前未能确认角色绑定已释放；请停止播放后重试";
					MotionLogWarn("[GakuMotion][ActorRelease] failed to release scene=%d instance=%d",
						sceneHandle, actorInstanceId);
					return GAKU_E_INTERNAL;
				}
				ReconcileEnsemblePhysicsSlots(core);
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

GakuStatus PublishActorRosterApi()
{
	const auto service = GakuMotion::MakeActorRosterService();
	return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext,
		GAKU_MOTION_ACTOR_ROSTER_SERVICE, sizeof(service), &service);
}

template<class Function>
GakuMotion::scene_nodes::v1::Status SceneNodesCall(bool mutation, Function&& function) noexcept
{
	using GakuMotion::scene_nodes::v1::Status;
	if (mutation && (!GakuMotion::host::mainThread.isMainThread ||
		!GakuMotion::host::mainThread.isMainThread(GakuMotion::host::mainThread.context)))
		return Status::WrongThread;
	try { return function(GakuMotion::Core::Instance()); }
	catch (...) { return Status::Failed; }
}

GakuStatus PublishSceneNodesApi()
{
	using namespace GakuMotion::scene_nodes::v1;
	const Api service{Version, sizeof(Api),
		[](uint32_t size, State* output) {
			return SceneNodesCall(false, [&](auto& core) { return core.stageManager.ReadSceneNodesState(size, output); }); },
		[](uint64_t revision, uint32_t index, uint32_t size, Node* output) {
			return SceneNodesCall(false, [&](auto& core) { return core.stageManager.ReadSceneNode(revision, index, size, output); }); },
		[](uint64_t revision, uint64_t* lease) {
			if (lease) *lease = 0;
			return SceneNodesCall(true, [&](auto& core) { return core.AcquireSceneNodes(revision, lease); }); },
		[](uint64_t lease, uint64_t revision, uint32_t count, const Visibility* values) {
			return SceneNodesCall(true, [&](auto& core) { return core.ApplySceneNodes(lease, revision, count, values); }); },
		[](uint64_t lease) {
			return SceneNodesCall(true, [&](auto& core) { return core.stageManager.ReleaseSceneNodes(lease); }); }};
	return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext,
		ServiceName, sizeof(service), &service);
}

GakuStatus PublishClockApi()
{
	static GakuMotionClockServiceV1 service{};
	service.abiVersion = GAKU_MOTION_CLOCK_VERSION;
	service.structSize = sizeof(service);
	service.context = &GakuMotion::Core::Instance();
	service.getSnapshot = [](void* ctx, GakuMotionClockSnapshotV1* out) -> GakuStatus
	{
		return ctx ? static_cast<GakuMotion::Core*>(ctx)->ReadClockSnapshot(out) : GAKU_E_INVALID_ARGUMENT;
	};
	service.setRunMode = [](void* ctx, uint32_t runMode) -> GakuStatus
	{
		return ctx ? static_cast<GakuMotion::Core*>(ctx)->SetClockRunMode(runMode) : GAKU_E_INVALID_ARGUMENT;
	};
	service.configureClock = [](void* ctx, uint32_t clockSource, uint32_t fpsNum, uint32_t fpsDen) -> GakuStatus
	{
		return ctx ? static_cast<GakuMotion::Core*>(ctx)->ConfigureClock(clockSource, fpsNum, fpsDen) : GAKU_E_INVALID_ARGUMENT;
	};
	service.acquireRecordingLease = [](void* ctx, const char* ownerName, uint32_t fpsNum, uint32_t fpsDen, uint64_t* outLeaseId) -> GakuStatus
	{
		return ctx ? static_cast<GakuMotion::Core*>(ctx)->AcquireRecordingLease(ownerName, fpsNum, fpsDen, outLeaseId) : GAKU_E_INVALID_ARGUMENT;
	};
	service.releaseRecordingLease = [](void* ctx, uint64_t leaseId) -> GakuStatus
	{
		return ctx ? static_cast<GakuMotion::Core*>(ctx)->ReleaseRecordingLease(leaseId) : GAKU_E_INVALID_ARGUMENT;
	};
	service.recordingBegin = [](void* ctx, uint64_t leaseId, double startSeconds) -> GakuStatus
	{
		return ctx ? static_cast<GakuMotion::Core*>(ctx)->RecordingBegin(leaseId, startSeconds) : GAKU_E_INVALID_ARGUMENT;
	};
	service.recordingStop = [](void* ctx, uint64_t leaseId) -> GakuStatus
	{
		return ctx ? static_cast<GakuMotion::Core*>(ctx)->RecordingStop(leaseId) : GAKU_E_INVALID_ARGUMENT;
	};
	service.notifyFrameRendered = [](void* ctx, uint64_t leaseId, uint64_t evaluatedFrameSerial, uint32_t advanceFrames) -> GakuStatus
	{
		return ctx ? static_cast<GakuMotion::Core*>(ctx)->NotifyFrameRendered(leaseId, evaluatedFrameSerial, advanceFrames) : GAKU_E_INVALID_ARGUMENT;
	};
	service.beginOffscreenCapture = [](void* ctx) -> GakuStatus
	{
		return ctx ? static_cast<GakuMotion::Core*>(ctx)->BeginOffscreenCapture() : GAKU_E_INVALID_ARGUMENT;
	};
	service.endOffscreenCapture = [](void* ctx) -> GakuStatus
	{
		return ctx ? static_cast<GakuMotion::Core*>(ctx)->EndOffscreenCapture() : GAKU_E_INVALID_ARGUMENT;
	};
	return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext,
		GAKU_SERVICE_MOTION_CLOCK, sizeof(service), &service);
}

GakuStatus PublishStageStateApi()
{
	static GakuMotionStageStateServiceV1 service{};
	service.abiVersion = GAKU_MOTION_STAGE_STATE_VERSION;
	service.structSize = sizeof(service);
	service.context = &GakuMotion::Core::Instance();
	service.getState = [](void* ctx, GakuMotionStageStateV1* out) -> GakuStatus
	{
		return ctx ? static_cast<GakuMotion::Core*>(ctx)->ReadStageState(out) : GAKU_E_INVALID_ARGUMENT;
	};
	return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext,
		GAKU_SERVICE_MOTION_STAGE_STATE, sizeof(service), &service);
}

// Native activation: connect the loader services, publish the playback contract,
// fill the host adapter and initialize config/audio/import. Runs before Unity
// exists, so it must not call managed code.
GakuStatus MotionActivate(const GakuHostApi* host, void** pluginState)
{
	if (!pluginState) return GAKU_E_INVALID_ARGUMENT;
	if (g_pluginInitialized) return GAKU_E_CONFLICT;
	const auto status = GakuMotion::host::Connect(host);
	if (status != GAKU_OK) return status;
	const auto published = GakuMotion::host::PublishPlayback();
	if (published != GAKU_OK) return published;
	const auto controlPublished = PublishControlApi();
	if (controlPublished != GAKU_OK) return controlPublished;
	const auto controlV1Published = PublishControlV1Api();
	if (controlV1Published != GAKU_OK) return controlV1Published;
	const auto sceneNodesPublished = PublishSceneNodesApi();
	if (sceneNodesPublished != GAKU_OK) return sceneNodesPublished;
	const auto actorPublished = PublishActorApi();
	if (actorPublished != GAKU_OK)
		MotionLogWarn("[GakuMotion] Selected actor service unavailable (%d).", actorPublished);
	const auto actorReleasePublished = PublishActorReleaseApi();
	if (actorReleasePublished != GAKU_OK)
		MotionLogWarn("[GakuMotion] Actor release service unavailable (%d).", actorReleasePublished);
	const auto rosterPublished = PublishActorRosterApi();
	if (rosterPublished != GAKU_OK)
		MotionLogWarn("[GakuMotion] Actor roster service unavailable (%d).", rosterPublished);
	const auto clockPublished = PublishClockApi();
	if (clockPublished != GAKU_OK)
		MotionLogWarn("[GakuMotion] Clock service unavailable (%d).", clockPublished);
	const auto stagePublished = PublishStageStateApi();
	if (stagePublished != GAKU_OK)
		MotionLogWarn("[GakuMotion] Stage state service unavailable (%d).", stagePublished);
	const auto stageInputPublished = StageInterop::PublishMotionInput();
	if (stageInputPublished != GAKU_OK)
		MotionLogWarn("[GakuMotion] GakuStage motion input unavailable (%d).", stageInputPublished);
	GakuMotion::Core::Instance().fnReleaseStage = &StageInterop::ReleaseStage;
	GakuMotion::Core::Instance().fnQueryStagePlacementAnchor = &StageInterop::ReadStagePlacementAnchor;
	const auto diagPublished = PublishDiagnosticsApi();
	if (diagPublished != GAKU_OK)
		MotionLogWarn("[GakuMotion] Diagnostics service unavailable (%d).", diagPublished);

	g_hostContext = MotionHostContext{};
	g_hostContext.apiVersion = GAKU_ABI_VERSION;
	g_hostContext.gameRoot = GakuMotion::host::runtime.gameRoot;
	g_hostContext.localRoot = GakuMotion::host::runtime.localRoot;
	g_hostContext.pluginsRoot = GakuMotion::host::runtime.pluginsRoot;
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

	if (!InitializeMotion()) return GAKU_E_INTERNAL;
	GakuMotion::Core::Instance().SetControlActive(true);
	*pluginState = &GakuMotion::Core::Instance();

	// Optional provider-owned web panel. A registration miss never fails
	// activation: the Loader keeps the ImGui fallback (RenderGmlMotion).
	// Each activation builds a fresh bridge so the frontend sees a new sid;
	// the retired instance stays resident because copied service tables may
	// still reference its context until the Loader re-queries.
	if (g_webPanelBridge) g_webPanelBridge->Invalidate("plugin-reactivation");
	g_webPanelBridge = new GakuMotion::webpanel::Bridge(GakuMotion::Core::Instance(), MakeWebPanelHooks());
	const auto webPanelPublished = PublishWebPanelApi();
	if (webPanelPublished != GAKU_OK)
		MotionLogWarn("[GakuMotion] web-panel service unavailable (%d); ImGui fallback remains", webPanelPublished);
	else
		GakuMotion::host::Info("[GakuMotion] gakumotion.web-panel/v1 published (WebView2 manager panel)");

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

// Unity main thread, at most once per frame. Frame-scoped work that needs no
// actor (deferred queue drains, timers) would go here; actor work belongs to
// MotionActorTick.
void MotionTick(void*, float)
{
	const char* phase = "pending-commands";
	try
	{
		// Preferences and file jobs do not need a dancer. The import UI is already
		// usable in Photography preparation, before any actor callback can arrive.
		// Playback and scene commands retain their actor timing and queue order.
		{
			auto& core = GakuMotion::Core::Instance();
			std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
			core.ProcessPendingStageLoadCommands();
			core.ProcessPendingLibraryCommands();
			core.ProcessPendingActorlessControlV1Commands();
		}
		if (g_runtimeReady.load(std::memory_order_acquire))
		{
			phase = "autotools";
			if (auto adapter = EnsureAutoToolsAdapter()) adapter->OnTick();
			phase = "resolve-types";
			ResolveDeferredManagedTypes();
			StageLoader::ResolveDeferredTypeObjects();
			phase = "refresh-context";
			auto& core = GakuMotion::Core::Instance();
			std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
			core.restorePhotographyMasks = RestoreVisualWriters;
			StageInterop::SyncCameraHandoff(core);
			const bool requested = StageInterop::OwnsPhotographyBackground();
			const bool ownershipChanged = requested != core.stageManager.ExternalBackgroundOwned();
			auto& panel=core.performancePanel;
			// Never replay a partially executed command if a Unity callback throws.
			struct FinishPanelCommand {
				GakuMotion::Core::PerformancePanel& p;
				~FinishPanelCommand() { p.dispatch=false; p.pending.clear(); }
			} finishPanelCommand{panel};
			panel.dispatch=!panel.pending.empty() && panel.Fresh() &&
				panel.epoch==core.sceneActorRegistry.Epoch();
			RefreshProtectedContext((ownershipChanged && requested) || panel.dispatch);
			const bool sameOwner=g_sceneOwner.Valid() && panel.owner==g_sceneOwner.presenterIdentity &&
				panel.scene==g_sceneOwner.sceneHandle;
			if (!sameOwner) {
				panel.dispatch=false;
				panel.actors.clear();
				panel.props.clear();
				panel.sessionEnabled=false;
				panel.viewing=panel.repeat=panel.wide=false;
				panel.time=panel.duration=0;
				core.effects.resetAfter.clear();
                core.effects.armSlot=0;
                core.effects.wristRequested=false;
                core.effects.wrist.clear();
                core.effects.sources=0;
				core.effects.audioTime=core.effects.audioDuration=0;
				core.effects.report.clear();
				core.effects.paraffin=true;
				core.effects.windHeld=false;
				panel.notice.clear();
				LiveTimelineProps::selection={};
			}
			const bool live=g_sceneOwner.Valid() && g_activeSceneVerified &&
				g_sceneOwner.role==GakuMotion::injection::OwnerRole::Live;
			if (!sameOwner || !live) panel.output = {};
			if (live && g_unityRenderedFrameCount)
				panel.output.Sample(g_unityRenderedFrameCount(), std::chrono::steady_clock::now());
			panel.live=live;
			panel.active=live && LiveRuntime::active;
			panel.enabled=core.config.liveEnableTakeover || panel.sessionEnabled;
			if (panel.Is("takeover") && !LiveRuntime::releasing && panel.notice.empty() && panel.active!=bool(panel.value)) {
				panel.notice="接管状态未确认，请检查鉴赏模式与拍照保护";
				if (!panel.active) panel.sessionEnabled=false;
			}
			if (ownershipChanged || GakuMotion::VisualHandoff::Requested())
				StageInterop::SyncBackgroundOwnership(core, requested);
			core.RefreshStagePlacementAnchor();
			phase = "photography-probe";
			TickPhotographyEnsemble(core, g_faceUnityFrame ? g_faceUnityFrame() : -1);
			phase = "refresh-actors";
			RefreshSceneActors(core);
			const auto& registry=core.sceneActorRegistry;
			if (panel.epoch!=registry.Epoch() || panel.scene!=g_sceneOwner.sceneHandle ||
				panel.owner!=g_sceneOwner.presenterIdentity) {
				++panel.revision;
				panel.snapshotRequested=true;
				panel.epoch=registry.Epoch();
				panel.owner=g_sceneOwner.presenterIdentity;
				panel.scene=g_sceneOwner.sceneHandle;
				panel.dispatch=false;
			}
			panel.writable=g_activeSceneVerified && g_sceneOwner.Valid() && core.InjectionAllowed() &&
				!core.captureSuspended && !core.injectionPolicy.Read().captureDepth &&
				!GakuMotion::VisualHandoff::Requested() && (panel.active || StudioRuntime::Current().allowed);
			core.CheckTrackSession();
			if (panel.writable && (panel.Is("bind") || panel.Is("detach"))) {
				bool ok=false;
				if (panel.song==core.loadedMotionKey && panel.formationRevision==core.formation.revision)
					for (const auto& entry:registry.Entries())
						if (std::to_string(entry.token)==panel.key)
							ok=core.BindEditorTrack(entry.token,{panel.motion,float(panel.value),panel.Is("detach")});
				if (!ok) panel.notice="绑定未完成。请检查动作文件、角色及主角色绑定";
			}
			if (panel.song!=core.loadedMotionKey || panel.formationRevision!=core.formation.revision) {
				panel.song=core.loadedMotionKey;
				panel.formationRevision=core.formation.revision;
				++panel.revision;
			}
			if (panel.writable && (panel.Is("actor") || panel.Is("attached") || panel.Is("restoreActors"))) {
				RosterVisibility::Tick(core,true);
				if (panel.Is("restoreActors") && !RosterVisibility::masks.empty()) panel.notice="部分角色尚未恢复";
				for (const auto& actor:registry.Entries())
					if (panel.key==std::to_string(actor.token) &&
                        (RosterVisibility::masks.contains(actor.token) && (!panel.Is("actor") || !RosterVisibility::attachedOnly.contains(actor.token)))!=bool(panel.value))
						panel.notice="未找到可控制的网格，或显隐未确认";
			}
			if (!panel.writable) panel.dispatch=false;
			if (!panel.dispatch && !panel.pending.empty() && panel.notice.empty() &&
				!panel.live && !panel.writable) panel.notice="场景已变化，请重新选择";
			PerformanceEffects::Tick(core);
			PhotographyMask::Update(core, RosterVisibility::masks);
            if (!PhotographyMask::masks.empty() || !RosterVisibility::masks.empty() || !HiddenRest::leases.empty())
                HiddenRest::Sync(core, [](uint64_t token) {
                    return PhotographyMask::masks.contains(token) ||
                        (RosterVisibility::masks.contains(token) && !RosterVisibility::attachedOnly.contains(token));
                });
			phase = "reconcile-physics";
			g_releaseGraph=ActorGraphRuntime::Release;
			GakuMotion::nativeGraphInput=ActorGraphRuntime::Published;
			ReconcileEnsemblePhysicsSlots(core);
			ActorGraphRuntime::Tick(core);
			phase = "tick-studio";
			TickStudio(core);
			if (!panel.active && !LiveTimelineProps::selection.actorProps.empty()) LiveTimelineProps::selection={};
			if (panel.snapshotRequested || !panel.pending.empty()) {
				panel.snapshotRequested=false;
				panel.actors.clear();
				panel.props.clear();
				for (const auto& actor:registry.Entries()) {
					const bool hidden=RosterVisibility::masks.contains(actor.token) || PhotographyMask::masks.contains(actor.token);
					panel.actors.push_back({std::to_string(actor.token), GakuMotion::ResolveSceneActorDisplayName(actor),
						RosterVisibility::masks.contains(actor.token) && RosterVisibility::attachedOnly.contains(actor.token) ? "attached" : "actor",
						hidden, panel.writable});
				}
				for (const auto& prop:LiveTimelineProps::selection.actorProps) {
					const auto key=GakuMotion::ActorPropKey(prop);
					panel.props.push_back({key,prop.propName,LiveTimelineProps::Group(prop),
						LiveTimelineProps::saved.contains(key),prop.controllable});
				}
			}
			phase = "reject-obsolete";
			core.RejectObsoleteControlCommands();
		}
		phase = "stage-capture";
		const bool ready = g_runtimeReady.load(std::memory_order_acquire);
		g_stageCapture.Tick(GakuMotion::Core::Instance(), ready && g_faceUnityFrame ? g_faceUnityFrame() : 0,
			ready ? CurrentCaptureTexture : nullptr, ready ? g_unityRenderedFrameCount : nullptr);
	}
	catch (const std::exception& e)
	{
		MotionLogError("[GakuMotion][ABI] MotionTick exception at phase=%s: %s", phase, e.what());
		g_stageCapture.Shutdown(GakuMotion::Core::Instance());
	}
	catch (...)
	{
		MotionLogError("[GakuMotion][ABI] MotionTick unknown exception at phase=%s", phase);
		g_stageCapture.Shutdown(GakuMotion::Core::Instance());
	}
}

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
