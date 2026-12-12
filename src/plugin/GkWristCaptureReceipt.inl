// Diagnostic-only readback. Include after the verified mesh and costume API.
namespace WristMeshProbe
{
	using namespace ShoeMeshProbe;

	struct ReceiptReadback
	{
		Json pose, bakeBefore, bakeAfter, bindingBefore, bindingAfter;
	};

	inline Json IdentityText(const std::string& value) { return value.empty() ? Json{} : Text(value); }

	inline Json ExactCounter(uint64_t value)
	{
		// The shared JSON serializer stores numbers as doubles.
		return value && value <= (uint64_t{1} << 53) ? Number(static_cast<double>(value)) : Json{};
	}

	inline Json ReadEvaluation(const GakuMotion::Core& core, const GakuMotion::MotionPlayer& track,
	                           void* actor, uint64_t probeId, uint64_t previousPlayerEvaluation)
	{
		Json read = Object();
		const auto* active = core.sceneActorRegistry.Find(actor);
		const auto& controller = track.controller;
		const auto& write = controller.bodySourceWriteStamp;
		const auto& sample = write.sample;
		const int liveActorId = active ? StageLoader::ReadInt(StageLoader::instanceId, actor) : 0;
		const bool current = active && liveActorId && liveActorId == active->instanceId &&
			track.evaluatedFrameSerial > previousPlayerEvaluation &&
			write.actor == actor && write.poseSerial == controller.footPoseWriteStamp.serial &&
			controller.footPoseWriteStamp.actor == actor && sample.valid;
		const int unityFrame = g_faceUnityFrame ? g_faceUnityFrame() : -1;
		Set(read, "probeId", ExactCounter(probeId));
		Set(read, "unityFrame", unityFrame >= 0 ? Number(unityFrame) : Json{});
		Set(read, "actorToken", current ? ExactCounter(active->token) : Json{});
		Set(read, "actorInstanceId", liveActorId ? Number(liveActorId) : Json{});
		Set(read, "actorEpoch", ExactCounter(core.sceneActorRegistry.Epoch()));
		Set(read, "motionGeneration", ExactCounter(core.loadedMotionGeneration));
		Set(read, "poseSerial", current ? ExactCounter(write.poseSerial) : Json{});
		Set(read, "playerEvaluationSerial", current ? ExactCounter(track.evaluatedFrameSerial) : Json{});
		// Time.frameCount and the player's counter are independent observations,
		// but BakeMesh returns void and has no exposed native evaluator identity.
		Set(read, "unityEvaluationId", Json{});
		Set(read, "sourceTime", current ? Number(sample.sourceSeconds) : Json{});
		Set(read, "sourceFps", current ? Number(sample.fps) : Json{});
		Set(read, "frame0", current ? Number(static_cast<double>(sample.frame0)) : Json{});
		Set(read, "frame1", current ? Number(static_cast<double>(sample.frame1)) : Json{});
		Set(read, "alpha", current ? Number(sample.alpha) : Json{});
		const double position = static_cast<double>(sample.frame0) + sample.alpha;
		const double frame = std::round(position);
		Set(read, "samplePositionFrames", current ? Number(position) : Json{});
		Set(read, "sourceFrame", current && std::fabs(position - frame) <= 0.002 &&
		    std::fabs(static_cast<double>(sample.sourceSeconds) * sample.fps - frame) <= 0.002
		    ? Number(frame) : Json{});
		return read;
	}

	inline Json ReadBinding(const GakuMotion::Core& core, void* actor, void* renderer, void* shared,
	                        const Pin& transform, const Pin& forearm, int expectedVertices,
	                        std::chrono::steady_clock::time_point deadline)
	{
		Json binding = Object();
		std::string error;
		int vertexCount = 0;
		Pin liveMesh(Invoke(getSharedMesh, renderer, nullptr, error));
		const bool sameMesh = liveMesh.Get() && liveMesh.Get() == shared && error.empty();
		const bool validCount = sameMesh && Primitive(getVertexCount, liveMesh.Get(), 0x08, &vertexCount, error)
			&& vertexCount == expectedVertices;
		const auto costume = ReadCostumeIdentity(core, actor, renderer);
		Set(binding, "character", IdentityText(costume.character));
		Set(binding, "costumeAssetId", IdentityText(costume.costumeAssetId));
		Set(binding, "descriptorBodyAsset", IdentityText(costume.descriptorBodyAsset));
		Set(binding, "builtBodyAsset", IdentityText(costume.builtBodyAsset));
		Set(binding, "costumeStatus", Text(costume.status));
		Set(binding, "renderer", IdentityText(Name(renderer)));
		Set(binding, "mesh", sameMesh ? IdentityText(Name(liveMesh.Get())) : Json{});
		Set(binding, "vertexCount", validCount ? Number(vertexCount) : Json{});
		const int rendererId = InstanceToken(renderer);
		const int meshId = sameMesh ? InstanceToken(liveMesh.Get()) : 0;
		Set(binding, "rendererToken", rendererId ? Text(std::to_string(rendererId)) : Json{});
		Set(binding, "sharedMeshToken", meshId ? Text(std::to_string(meshId)) : Json{});
		Matrix rendererToWorld, worldToFore;
		const bool rendererMatrix = transform.Get() &&
			ReadMatrix(getLocalToWorld, transform.Get(), rendererToWorld, error);
		const bool forearmMatrix = forearm.Get() &&
			ReadMatrix(getWorldToLocal, forearm.Get(), worldToFore, error);
		Set(binding, "rendererLocalToWorld", rendererMatrix ? MatrixJson(rendererToWorld) : Json{});
		Set(binding, "forearmWorldToLocal", forearmMatrix ? MatrixJson(worldToFore) : Json{});
		if (validCount)
		{
			const auto identity = ReadMeshIdentity(liveMesh.Get(), vertexCount, deadline);
			Set(binding, "topologySha256", IdentityText(identity.topologySha256));
			Set(binding, "restOrderSha256", IdentityText(identity.restOrderSha256));
			Set(binding, "meshIdentityStatus", Text(identity.status));
		}
		else
		{
			Set(binding, "topologySha256", Json{});
			Set(binding, "restOrderSha256", Json{});
			Set(binding, "meshIdentityStatus", Text("mesh_identity_changed"));
		}
		return binding;
	}

	inline bool HasObservation(const Json& observation, const char* key)
	{
		const auto* value = observation.Find(key);
		return value && value->type != GakuMotion::jsonlite::Type::Null;
	}

	inline Json MakeProof(ReceiptReadback readback, const std::string& motionKey)
	{
		Json result = Object(), reads = Object(), unknown = Array();
		Set(result, "origin", Text("instrumented"));
		Set(result, "runtimeContract", Text("gakumotion-wrist-capture/v1"));
		Set(result, "motionKey", IdentityText(motionKey));
		// These bytes were not observed by the scoped runtime API. The offline
		// release manifest is a separate record, never copied into the receipt.
		for (const char* key : {"buildSha256", "sourceSha256"})
		{
			Set(result, key, Json{});
			Push(unknown, Text(key));
		}
		for (const char* key : {"sourceFrame", "sourceFps"})
		{
			const auto* value = readback.pose.Find(key);
			Set(result, key, value ? *value : Json{});
		}
		auto addRead = [&](const char* stage, Json sample)
		{
			for (const char* key : {"probeId", "unityFrame", "poseSerial", "actorToken", "actorEpoch",
				"motionGeneration", "playerEvaluationSerial", "unityEvaluationId", "sourceFrame", "sourceTime",
				"sourceFps", "frame0", "frame1", "alpha", "samplePositionFrames"})
				if (!HasObservation(sample, key)) Push(unknown, Text(std::string(stage) + "." + key));
			Set(reads, stage, std::move(sample));
		};
		addRead("pose", std::move(readback.pose));
		addRead("bakeBefore", std::move(readback.bakeBefore));
		addRead("bakeAfter", std::move(readback.bakeAfter));
		Set(result, "reads", std::move(reads));
		auto addBinding = [&](const char* stage, Json binding)
		{
			for (const char* key : {"character", "costumeAssetId", "renderer", "mesh", "vertexCount",
				"topologySha256", "restOrderSha256", "rendererToken", "sharedMeshToken",
				"rendererLocalToWorld", "forearmWorldToLocal"})
				if (!HasObservation(binding, key)) Push(unknown, Text(std::string(stage) + "." + key));
			Set(result, stage, std::move(binding));
		};
		addBinding("bindingBefore", std::move(readback.bindingBefore));
		addBinding("bindingAfter", std::move(readback.bindingAfter));
		Set(result, "readStatus", Text(unknown.arrayItems.empty() ? "observed" : "provisional"));
		Set(result, "unknown", std::move(unknown));
		return result;
	}
}
