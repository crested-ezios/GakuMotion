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
			core.RefreshFormationView();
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
			core.RefreshFormationView();
			GakuMotionPhysicsDiagSummaryV1 summary{};
			summary.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			summary.structSize = sizeof(summary);
			summary.formationActive = core.formation.active ? 1u : 0u;
			summary.selectedSlotIndex = core.formation.selectedSlotIndex;
			summary.primarySlotIndex = -1;

			if (core.formation.active)
			{
				const size_t totalSlots = (std::max)(core.formation.slots.size(), g_followerPhysics.size());
				summary.slotCount = static_cast<uint32_t>(totalSlots);
				int primaryIdx = -1;
				const int sel = core.formation.selectedSlotIndex;
				if (sel >= 0 && static_cast<size_t>(sel) < g_followerPhysics.size() &&
					g_followerPhysics[static_cast<size_t>(sel)].diagnostic.actor != 0)
				{
					primaryIdx = sel;
				}
				else
				{
					for (size_t i = 0; i < g_followerPhysics.size(); ++i)
					{
						if (g_followerPhysics[i].diagnostic.actor != 0)
						{
							primaryIdx = static_cast<int>(i);
							break;
						}
					}
				}
				summary.primarySlotIndex = primaryIdx;
				if (primaryIdx >= 0)
				{
					const auto& ph = g_followerPhysics[static_cast<size_t>(primaryIdx)];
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
			core.RefreshFormationView();
			GakuMotionPhysicsDiagSlotV1 slot{};
			slot.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			slot.structSize = sizeof(slot);
			slot.slotIndex = slotIndex;

			if (slotIndex >= core.formation.slots.size()) return GAKU_E_INVALID_ARGUMENT;
			const auto& fm = core.formation.slots[slotIndex];
			slot.occupied = fm.occupied ? 1u : 0u;
			slot.actorToken = fm.actorToken;
			CopyDiagText(slot.character, fm.character);
			CopyDiagText(slot.displayName, fm.displayName);
			CopyDiagText(slot.physicsBackend, fm.physicsBackend);
			if (slotIndex == 0)
			{
				slot.snapshot = g_physicsDiagnostic;
				CopyDiagText(slot.reason, g_physicsReason);
			}
			else if (const size_t index = slotIndex - 1; index < g_followerPhysics.size())
			{
				slot.snapshot = g_followerPhysics[index].diagnostic;
				CopyDiagText(slot.reason, g_followerPhysics[index].reason);
			}
			slot.available = slot.snapshot.actor != 0 ? 1u : 0u;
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
			core.RefreshFormationView();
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
			core.RefreshFormationView();
			GakuMotionBurstSummaryV1 summary{};
			summary.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			summary.structSize = sizeof(summary);
			summary.beforeQuartz = core.config.beforeQuartzExperiment ? 1u : 0u;
			summary.sleeveDiagnostics = core.config.sleeveMuscleDiagnostics ? 1u : 0u;
			summary.requestedBackend = core.config.secondaryPhysicsBackend;
			summary.multiHasCaptureInput = g_followerBridge.HasCaptureInput() ? 1u : 0u;
			summary.singleHasCaptureInput = g_burstBridge.HasCaptureInput() ? 1u : 0u;
			CopyDiagText(summary.multiReason, g_followerBridge.reason);
			CopyDiagText(summary.singleReason, g_burstBridge.reason);
			summary.singleStatus = g_burstBridge.status;
			summary.singlePerf = g_burstBridge.perf;

			summary.multiSlotCount = static_cast<uint32_t>(g_followerPhysics.size());
			summary.multiMode = core.ensemble.HasFollowers() ? 1u : 0u;
			summary.actualBackend = g_physicsActual;
			summary.primaryStatus = g_burstBridge.status;
			summary.primaryPerf = g_burstBridge.perf;
			CopyDiagText(summary.primaryReason, g_burstBridge.reason);
			const int selected = core.formation.selectedSlotIndex;
			if (selected > 0 && static_cast<size_t>(selected - 1) < g_followerPhysics.size())
			{
				const auto& selectedSlot = g_followerBridge.State(static_cast<size_t>(selected - 1));
				summary.actualBackend = g_followerPhysics[selected - 1].actual;
				summary.primaryStatus = selectedSlot.status;
				summary.primaryPerf = selectedSlot.perf;
				CopyDiagText(summary.primaryReason, selectedSlot.reason);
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
			core.RefreshFormationView();
			const size_t slotCount = (std::max)(core.formation.slots.size(), g_followerPhysics.size());
			if (slotIndex >= slotCount) return GAKU_E_INVALID_ARGUMENT;
			const auto& ms = g_followerBridge.State(slotIndex == 0 ? g_followerPhysics.size() : slotIndex - 1);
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
			slot.status = slotIndex == 0 ? g_burstBridge.status : ms.status;
			slot.perf = slotIndex == 0 ? g_burstBridge.perf : ms.perf;
			if (slotIndex == 0)
			{
				slot.actor = reinterpret_cast<uint64_t>(g_physicsActor);
				slot.outstanding = g_burstBridge.HasCaptureInput() ? 1u : 0u;
				CopyDiagText(slot.reason, g_burstBridge.reason);
			}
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
			core.RefreshFormationView();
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
			int res = core.formation.active ? g_followerBridge.DumpTraces(wpath.c_str()) : GBB_E_UNAVAILABLE;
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
