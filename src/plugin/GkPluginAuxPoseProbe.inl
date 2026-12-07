// Included in the plugin's anonymous namespace. Access is serialized by
// Core::stateMutex on Unity's main thread.
namespace AuxPoseProbe
{
	using Clock = std::chrono::steady_clock;
	using GakuMotion::Core;
	using GakuMotion::IdolBoneBinding;
	using GakuMotion::IdolController;
	using GakuMotion::MotionPlayer;

	constexpr std::string_view kBones[] = {
		"Hips", "Spine", "Spine1", "Spine2",
		"LeftArm", "LeftArm_H", "LeftArm_Roll_H", "LeftForeArm", "LeftForeArm_H", "LeftForeArm_Roll_H",
		"LeftHand", "LeftHand_H", "LeftSleeve_Up_H", "LeftSleeve_Down_H",
		"LeftForeArmSleeve1_S", "LeftForeArmSleeve2_S", "LeftForeArmSleeve3_S_End",
		"LeftUpLeg", "LeftUpLeg_H", "LeftUpLeg_Roll_H", "LeftLeg", "LeftLeg_H",
		"LeftFoot", "LeftFoot_H", "LeftToeBase", "LeftBust1_S", "LeftBust2_S_End", "LeftWaist_H",
		"RightArm", "RightArm_H", "RightArm_Roll_H", "RightForeArm", "RightForeArm_H", "RightForeArm_Roll_H",
		"RightHand", "RightHand_H", "RightSleeve_Up_H", "RightSleeve_Down_H",
		"RightForeArmSleeve1_S", "RightForeArmSleeve2_S", "RightForeArmSleeve3_S_End",
		"RightUpLeg", "RightUpLeg_H", "RightUpLeg_Roll_H", "RightLeg", "RightLeg_H",
		"RightFoot", "RightFoot_H", "RightToeBase", "RightBust1_S", "RightBust2_S_End", "RightWaist_H",
	};
	constexpr size_t kTraversalLimit = 2048;
	constexpr int kChildLimit = 256;

	struct Request
	{
		uint64_t id{}, actorToken{}, actorEpoch{}, motionGeneration{}, injectionSession{}, formationRevision{};
		int slotIndex{-1};
		Clock::time_point deadline;
		std::string filter;
		std::string result;
		std::optional<GakuMotion::autotools::WristMeshRequest> wristMesh;
	};
	Request g_request;
	uint64_t g_nextId{};

	struct Observation
	{
		std::array<float, 4> localRotation{};
		std::array<float, 3> worldPosition{};
		bool rotationValid{}, positionValid{};
	};

	struct Bone
	{
		std::string_view name;
		void* transform{};
		bool ambiguous{};
		Observation before;
	};

	// Transform pointers exist only on the stack of the selected Actor callback.
	struct Frame
	{
		uint64_t id{}, serial{};
		void* root{};
		std::vector<Bone> bones;
		bool truncated{};
#ifdef GKMOTION_ENABLE_WRIST_MESH_PROBE
		uint64_t previousPlayerEvaluation{};
#endif
	};

	std::string Status(const char* state)
	{
		return std::string("{\"ok\":true,\"status\":\"") + state +
			"\",\"probeId\":" + std::to_string(g_request.id) + "}";
	}

	void* ResolveTarget(const Core& core)
	{
		if (!core.InjectionAllowed() || core.captureSuspended || core.IsInOffscreenCapture() ||
			core.player.state == GakuMotion::PlaybackState::Stopped ||
			g_request.motionGeneration != core.loadedMotionGeneration ||
			g_request.injectionSession != core.injectionSession ||
			g_request.formationRevision != core.formation.revision)
			return nullptr;
		return core.sceneActorRegistry.Resolve(g_request.actorToken, g_request.actorEpoch);
	}

	const IdolBoneBinding* BoundActor(MotionPlayer* track, void* actor)
	{
		if (!track || !track->controller.CanDriveActor(actor)) return nullptr;
		const auto it = track->controller.bindings.find(actor);
		if (it == track->controller.bindings.end() || !it->second.bindPoseCaptured ||
			!it->second.rootTransform || it->second.clipBindingDirty)
			return nullptr;
		return &it->second;
	}

	std::string HandleInternal(bool arm, int32_t requestedSlot, const std::string& filter,
	                           std::optional<GakuMotion::autotools::WristMeshRequest> wristMesh)
	{
		if (!ProtectionOnUnityThread())
			return R"({"ok":false,"error":"Unity main thread required"})";
		auto& core = Core::Instance();
		std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
		if (!arm)
		{
			if (!g_request.id) return Status("idle");
			if (!ResolveTarget(core)) return Status("target_changed");
			if (!g_request.result.empty()) return g_request.result;
			return Status(Clock::now() < g_request.deadline ? "armed" : "expired");
		}
		if (!core.InjectionAllowed() || core.captureSuspended || core.IsInOffscreenCapture() ||
			core.player.state == GakuMotion::PlaybackState::Stopped)
			return R"({"ok":false,"error":"Active motion in a supported scene required"})";
		if (std::none_of(std::begin(kBones), std::end(kBones),
			[&](auto name) { return name.find(filter) != std::string_view::npos; }))
			return R"({"ok":false,"error":"Filter matches no tracked bone"})";

		void* actor = core.player.controller.targetActor;
		int slotIndex = requestedSlot;
		if (core.formation.active || requestedSlot >= 0)
		{
			if (slotIndex < 0) slotIndex = core.formation.selectedSlotIndex;
			if (!core.HasSlot(slotIndex)) return R"({"ok":false,"error":"Motion slot unavailable"})";
			const auto& slot = core.formation.slots[static_cast<size_t>(slotIndex)];
			actor = slot.occupied ? core.sceneActorRegistry.Resolve(slot.actorToken, core.formation.actorEpoch) : nullptr;
		}
		const auto* entry = actor ? core.sceneActorRegistry.Find(actor) : nullptr;
		if (!entry || !BoundActor(core.PlayerForActor(actor), actor))
			return R"({"ok":false,"error":"Actor motion binding unavailable"})";

		g_request = {++g_nextId, entry->token, core.sceneActorRegistry.Epoch(), core.loadedMotionGeneration,
			core.injectionSession, core.formation.revision, slotIndex, Clock::now() + std::chrono::seconds(3), filter, {}, std::move(wristMesh)};
		return Status("armed");
	}

	std::string Handle(bool arm, int32_t requestedSlot, const std::string& filter)
	{
		return HandleInternal(arm, requestedSlot, filter, std::nullopt);
	}

#ifdef GKMOTION_ENABLE_WRIST_MESH_PROBE
	std::string ArmWithMesh(int32_t slot, const std::string& filter, GakuMotion::autotools::WristMeshRequest request)
	{
		return HandleInternal(true, slot, filter, std::move(request));
	}
#endif

	Observation Read(const IdolController& controller, void* transform)
	{
		Observation value;
		const float nan = std::numeric_limits<float>::quiet_NaN();
		value.localRotation.fill(nan);
		value.worldPosition.fill(nan);
		controller.fnGetLocalRotation(transform, value.localRotation.data());
		controller.fnGetWorldPosition(transform, value.worldPosition.data());
		const auto finite = [](float component) { return std::isfinite(component); };
		float lengthSquared = 0.0f;
		for (float component : value.localRotation) lengthSquared += component * component;
		value.rotationValid = std::isfinite(lengthSquared) && lengthSquared > 0.25f && lengthSquared < 4.0f;
		value.positionValid = std::all_of(value.worldPosition.begin(), value.worldPosition.end(), finite);
		return value;
	}

	std::optional<Frame> Begin(Core& core, void* actor, int unityFrame) noexcept
	{
		if (!g_request.id || !g_request.result.empty() || unityFrame < 0 ||
			Clock::now() >= g_request.deadline || ResolveTarget(core) != actor)
			return std::nullopt;
		try
		{
			auto* track = core.PlayerForActor(actor);
			const auto* binding = BoundActor(track, actor);
			if (!binding) return std::nullopt;
			const auto& controller = track->controller;
			if (!controller.fnGetChildCount || !controller.fnGetChild || !controller.fnGetTransformName ||
				!controller.fnGetLocalRotation || !controller.fnGetWorldPosition)
				return std::nullopt;
			if (!controller.fnGetBoneTransform || controller.fnGetBoneTransform(actor, 0) != binding->rootTransform)
				return std::nullopt;
			Frame frame{g_request.id, controller.footPoseWriteStamp.serial, binding->rootTransform};
#ifdef GKMOTION_ENABLE_WRIST_MESH_PROBE
			frame.previousPlayerEvaluation = track->evaluatedFrameSerial;
#endif
			for (auto name : kBones)
				if (name.find(g_request.filter) != std::string_view::npos) frame.bones.push_back({name});
			std::vector<void*> traversal{binding->rootTransform};
			for (size_t i = 0; i < traversal.size(); ++i)
			{
				void* transform = traversal[i];
				const auto name = controller.fnGetTransformName(transform);
				for (auto& bone : frame.bones)
				{
					if (bone.name != name) continue;
					if (bone.transform && bone.transform != transform) bone.ambiguous = true;
					bone.transform = transform;
					break;
				}
				const int children = controller.fnGetChildCount(transform);
				if (children < 0) { frame.truncated = true; continue; }
				if (children > kChildLimit) frame.truncated = true;
				for (int child = 0; child < std::min(children, kChildLimit); ++child)
				{
					if (traversal.size() == kTraversalLimit) { frame.truncated = true; break; }
					if (void* node = controller.fnGetChild(transform, child)) traversal.push_back(node);
				}
			}
			for (auto& bone : frame.bones)
				if (bone.transform && !bone.ambiguous) bone.before = Read(controller, bone.transform);
			return frame;
		}
		catch (...)
		{
			return std::nullopt;
		}
	}

	template <size_t N>
	void WriteArray(std::ostringstream& out, const std::array<float, N>& values, bool valid)
	{
		if (!valid) { out << "null"; return; }
		out << '[';
		for (size_t i = 0; i < N; ++i)
		{
			if (i) out << ',';
			out << values[i];
		}
		out << ']';
	}

	void WriteObservation(std::ostringstream& out, const Observation& value)
	{
		out << R"({"localRotation":)";
		WriteArray(out, value.localRotation, value.rotationValid);
		out << R"(,"worldPosition":)";
		WriteArray(out, value.worldPosition, value.positionValid);
		out << '}';
	}

	void Finish(Core& core, void* actor, int unityFrame, const Frame& frame) noexcept
	{
		if (g_request.id != frame.id || ResolveTarget(core) != actor) return;
		try
		{
			auto* track = core.PlayerForActor(actor);
			const auto* binding = BoundActor(track, actor);
			if (!binding || binding->rootTransform != frame.root || !std::isfinite(track->currentTime) ||
				!std::isfinite(track->MotionSourceTime()))
				return;
			const auto& controller = track->controller;
			const auto& stamp = controller.footPoseWriteStamp;
			if (stamp.actor != actor || stamp.serial == frame.serial) return;

			std::ostringstream out;
			out.imbue(std::locale::classic());
			out << std::setprecision(std::numeric_limits<float>::max_digits10)
				<< R"({"ok":true,"status":"captured","probeId":)" << frame.id
				<< R"(,"actorToken":)" << g_request.actorToken << R"(,"actorEpoch":)" << g_request.actorEpoch
				<< R"(,"slotIndex":)" << g_request.slotIndex << R"(,"unityFrame":)" << unityFrame
				<< R"(,"motionGeneration":)" << g_request.motionGeneration
				<< R"(,"motionKey":)" << GakuMotion::autotools::JStr(core.loadedMotionKey)
				<< R"(,"clipTime":)" << track->currentTime << R"(,"motionSourceTime":)" << track->MotionSourceTime()
				<< R"(,"poseSerial":)" << stamp.serial << R"(,"auxDriveMode":)" << controller.auxDriveMode
				<< R"(,"forearmHContinuity":)" << (controller.forearmHContinuity ? "true" : "false")
				<< R"(,"hierarchyTruncated":)" << (frame.truncated ? "true" : "false") << R"(,"bones":[)";
			bool first = true;
			for (const auto& bone : frame.bones)
			{
				if (!first) out << ',';
				first = false;
				out << R"({"name":")" << bone.name << '"';
				if (!bone.transform || bone.ambiguous)
					out << R"(,"status":")" << (bone.ambiguous ? "ambiguous" : "missing") << '"';
				else
				{
					out << R"(,"status":"found","beforeMotion":)";
					WriteObservation(out, bone.before);
					out << R"(,"afterMotion":)";
					WriteObservation(out, Read(controller, bone.transform));
				}
				out << '}';
			}
			out << ']';
#ifdef GKMOTION_ENABLE_WRIST_MESH_PROBE
			if (auto request = std::exchange(g_request.wristMesh, std::nullopt))
			{
				WristMeshProbe::ReceiptReadback receipts;
				out << R"(,"wristMesh":)";
				if (ProtectionOnUnityThread())
				{
					receipts.pose = WristMeshProbe::ReadEvaluation(core, *track, actor, frame.id,
						frame.previousPlayerEvaluation);
					WristMeshProbe::CaptureScope scope{
						core, *track, actor, frame.id, frame.previousPlayerEvaluation, receipts};
					WristMeshProbe::Write(out, scope, *request);
				}
				else
					out << R"({"status":"unity_thread_unavailable"})";
				out << '}';
				std::ostringstream envelope;
				envelope << R"({"ok":true,"status":"captured","receiptVersion":1,"aux":)"
					<< std::move(out).str() << R"(,"proof":)";
				ShoeMeshProbe::WriteJson(envelope, WristMeshProbe::MakeProof(std::move(receipts), core.loadedMotionKey));
				envelope << '}';
				g_request.result = std::move(envelope).str();
				return;
			}
#endif
			out << '}';
			g_request.result = std::move(out).str();
		}
		catch (...) {}
	}
} // namespace AuxPoseProbe
