#pragma once

// Diagnostic build only. Reuses the runtime-checked mesh API and pinned managed
// objects used by the historical Live sleeve probe (52f89fb).
// The separate aux A/B build has a scoped single-bone perturbation.
namespace WristMeshProbe
{
	using namespace ShoeMeshProbe;

	using Clock = std::chrono::steady_clock;
	using Request = GakuMotion::autotools::WristMeshRequest;
	constexpr uintptr_t kMaxRenderers = 24, kMaxBones = 256;
	constexpr int kMaxVertices = 80000, kScanSamples = 512;
	inline bool faulted = false;

	inline bool Active(void* renderer)
	{
		std::string error;
		bool active = false, enabled = false;
		Pin gameObject(Invoke(getGameObject, renderer, nullptr, error));
		return gameObject.Get() && Primitive(getActive, gameObject.Get(), 0x02, &active, error) && active &&
		       Primitive(getEnabled, renderer, 0x02, &enabled, error) && enabled;
	}

	inline bool ContainsChain(void* renderer, void* forearm, void* hand, Clock::time_point deadline)
	{
		std::string error;
		Pin bones(Invoke(getBones, renderer, nullptr, error));
		const auto count = ArrayLength(bones.Get());
		if (!count || count > kMaxBones) return false;
		bool foundForearm = false, foundHand = false;
		for (uintptr_t i = 0; i < count && Clock::now() < deadline; ++i)
		{
			Pin bone(Element(bones.Get(), static_cast<int>(i), error));
			if (!error.empty()) return false;
			foundForearm |= bone.Get() == forearm;
			foundHand |= bone.Get() == hand;
			if (foundForearm && foundHand) return true;
		}
		return false;
	}

	inline void ReadArmPose(const GakuMotion::IdolController& controller, const Pin& forearm, const Pin& hand,
	                       const Matrix& foreToWorld, const Matrix& worldToFore,
	                       const UnityVector3& elbow, const UnityVector3& wrist, Json& result)
	{
		Json worldRotation;
		if (controller.fnGetWorldRotation)
		{
			std::array<float, 4> values;
			values.fill(std::numeric_limits<float>::quiet_NaN());
			controller.fnGetWorldRotation(hand.Get(), values.data());
			float normSquared = 0.f;
			for (float value : values) normSquared += value * value;
			if (std::isfinite(normSquared) && std::fabs(normSquared - 1.f) < 0.01f)
			{
				worldRotation = Array();
				const float norm = std::sqrt(normSquared);
				for (float value : values) Push(worldRotation, Number(value / norm));
			}
		}
		Set(result, "handWorldRotation", std::move(worldRotation));
		Set(result, "handDirectChildOfForearm", controller.fnGetTransformParent
		    ? Flag(controller.fnGetTransformParent(hand.Get()) == forearm.Get()) : Json{});

		// Express the live elbow-to-wrist vector in the forearm's local frame.
		// This is also valid if the hand has intermediary parents.
		const auto localElbow = Point(worldToFore, elbow);
		const auto localWrist = Point(worldToFore, wrist);
		const float localLength = Distance(localElbow, localWrist);
		Json localAxis;
		if (std::isfinite(localLength) && localLength > 1e-5f &&
		    Distance(Point(foreToWorld, localWrist), wrist) < 0.001f &&
		    Distance(Point(foreToWorld, localElbow), elbow) < 0.001f)
		{
			localAxis = Vector({(localWrist.x - localElbow.x) / localLength,
			                    (localWrist.y - localElbow.y) / localLength,
			                    (localWrist.z - localElbow.z) / localLength});
		}
		Set(result, "forearmLocalLongitudinalAxis", std::move(localAxis));
	}

	struct CaptureScope
	{
		const GakuMotion::Core& core;
		const GakuMotion::MotionPlayer& track;
		void* actor;
		uint64_t probeId;
		uint64_t previousPlayerEvaluation;
		ReceiptReadback& receipt;
	};


	inline const char* Sample(const Request& request, const CaptureScope& scope,
	                          void* renderer, void* shared, const Pin& forearm, const Pin& hand,
	                          Clock::time_point deadline, Json& result)
	{
		std::string error;
		Pin transform(Invoke(getTransform, renderer, nullptr, error));
		Matrix rendererToWorld, worldToRenderer, foreToWorld, worldToFore, handToWorld;
		if (!transform.Get() || !ReadMatrix(getLocalToWorld, transform.Get(), rendererToWorld, error) ||
		    !ReadMatrix(getWorldToLocal, transform.Get(), worldToRenderer, error) ||
		    !InversePair(rendererToWorld, worldToRenderer) ||
		    !ReadMatrix(getLocalToWorld, forearm.Get(), foreToWorld, error) ||
		    !ReadMatrix(getWorldToLocal, forearm.Get(), worldToFore, error) || !InversePair(foreToWorld, worldToFore) ||
		    !ReadMatrix(getLocalToWorld, hand.Get(), handToWorld, error))
			return "transform_unavailable";

		Pin boxedScale(Invoke(getLossyScale, transform.Get(), nullptr, error));
		UnityVector3 scale{};
		if (!ReadVector(boxedScale.Get(), scale, error) || std::fabs(scale.x - 1.f) > 0.001f ||
		    std::fabs(scale.y - 1.f) > 0.001f || std::fabs(scale.z - 1.f) > 0.001f)
			return "renderer_scale_unverified";

		const auto elbow = Point(foreToWorld, {});
		const auto wrist = Point(handToWorld, {});
		const UnityVector3 axis{wrist.x - elbow.x, wrist.y - elbow.y, wrist.z - elbow.z};
		const float axisLength = Distance(elbow, wrist);
		if (axisLength < 0.02f || axisLength > 1.f) return "forearm_axis_unavailable";
		ReadArmPose(scope.track.controller, forearm, hand, foreToWorld, worldToFore, elbow, wrist, result);
		if (Clock::now() >= deadline) return "budget_exhausted";

		// One temporary destination mesh. The source is pinned by the caller.
		Scratch scratch(api.objectNew(meshClass), result);
		if (!scratch.mesh.Get()) return "scratch_allocation_failed";
		Invoke(meshCtor, scratch.mesh.Get(), nullptr, error);
		if (!error.empty()) return "scratch_constructor_failed";
		bool useScale = false;
		void* args[] = {scratch.mesh.Get(), &useScale};
		const auto observedBefore = Clock::now();
		constexpr auto identityBudget = std::chrono::milliseconds(20);
		scope.receipt.bindingBefore = ReadBinding(scope.core, scope.actor, renderer, shared, transform, forearm,
			request.vertexCount, observedBefore + identityBudget);
		Json surfaceCameraBefore, surfaceCameraAfter;
		if (request.surfaceProbe) surfaceCameraBefore = WristSurfaceCamera::Read();
		scope.receipt.bakeBefore = ReadEvaluation(scope.core, scope.track, scope.actor,
			scope.probeId, scope.previousPlayerEvaluation);
		deadline += Clock::now() - observedBefore;
		Invoke(bakeMesh, renderer, args, error);
		const auto observedAfter = Clock::now();
		scope.receipt.bakeAfter = ReadEvaluation(scope.core, scope.track, scope.actor,
			scope.probeId, scope.previousPlayerEvaluation);
		if (!error.empty()) return "bake_failed";
		if (request.surfaceProbe) surfaceCameraAfter = WristSurfaceCamera::Read();
		scope.receipt.bindingAfter = ReadBinding(scope.core, scope.actor, renderer, shared, transform, forearm,
			request.vertexCount, observedAfter + identityBudget);
		deadline += Clock::now() - observedAfter;

		Pin checkShared(Invoke(getSharedMesh, renderer, nullptr, error));
		Pin vertices(Invoke(getVertices, scratch.mesh.Get(), nullptr, error));
		if (!error.empty() || checkShared.Get() != shared || !vertices.Get() ||
		    ArrayLength(vertices.Get()) != static_cast<uintptr_t>(request.vertexCount))
			return "mesh_identity_changed";

		Json samples = Array();
		const int planned = request.indices.empty() ? (std::min)(request.vertexCount, kScanSamples)
		                                            : static_cast<int>(request.indices.size());
		int scanned = 0;
		for (int i = 0; i < planned && Clock::now() < deadline; ++i)
		{
			const int index = request.indices.empty()
				? (planned > 1 ? i * (request.vertexCount - 1) / (planned - 1) : 0)
				: request.indices[static_cast<size_t>(i)];
			Pin boxed(Element(vertices.Get(), index, error));
			UnityVector3 local{};
			if (!error.empty() || !ReadVector(boxed.Get(), local, error)) return "vertex_read_failed";
			++scanned;
			const auto world = Point(rendererToWorld, local);
			const float t = ((world.x - elbow.x) * axis.x + (world.y - elbow.y) * axis.y +
			                 (world.z - elbow.z) * axis.z) / (axisLength * axisLength);
			const float radius = Distance(world, {elbow.x + t * axis.x, elbow.y + t * axis.y, elbow.z + t * axis.z});
			if (!std::isfinite(t) || !std::isfinite(radius)) return "vertex_not_finite";
			if (request.indices.empty() && (t < -0.25f || t > 1.25f || radius > 0.12f)) continue;

			Json vertex = Object();
			Set(vertex, "index", Number(index));
			Set(vertex, "rendererLocal", Vector(local));
			Set(vertex, "forearmLocal", Vector(Point(worldToFore, world)));
			Set(vertex, "axisFraction", Number(t));
			Set(vertex, "axisDistanceMeters", Number(radius));
			Push(samples, std::move(vertex));
		}
		Set(result, "scanned", Number(scanned));
		Set(result, "planned", Number(planned));
		Set(result, "rendererLocalToWorld", MatrixJson(rendererToWorld));
		Set(result, "forearmWorldToLocal", MatrixJson(worldToFore));
		Set(result, "elbowWorld", Vector(elbow));
		Set(result, "wristWorld", Vector(wrist));
		Set(result, "vertices", std::move(samples));
		if (request.surfaceProbe)
		{
			auto surface = WristSurfaceProbe::Capture(scratch.mesh.Get(), vertices.Get(), request.vertexCount,
				rendererToWorld, elbow, wrist, Clock::now() + std::chrono::milliseconds(75));
			Set(surface, "cameraBefore", std::move(surfaceCameraBefore));
			Set(surface, "cameraAfter", std::move(surfaceCameraAfter));
			Set(surface, "surfaceEnd", ReadEvaluation(scope.core, scope.track, scope.actor,
				scope.probeId, scope.previousPlayerEvaluation));
			Set(result, "surface", std::move(surface));
		}
		scratch.Close();
		return scanned == planned ? "sampled" : "sampled_partial_budget";
	}

	inline const char* Capture(const CaptureScope& scope, const Request& request, Json& result)
	{
		const auto deadline = Clock::now() + std::chrono::milliseconds(25);
		if (!available) Resolve(g_gameAssembly, "");
		if (!available) return "mesh_api_unavailable";
		Pin boundActor(scope.actor);
		if (!boundActor.Get()) return "actor_pin_failed";
		Pin forearm(HelperGetBoneTransform(boundActor.Get(), request.right ? 16 : 15));
		Pin hand(HelperGetBoneTransform(boundActor.Get(), request.right ? 18 : 17));
		if (!forearm.Get() || !hand.Get() || forearm.Get() == hand.Get()) return "arm_chain_unavailable";
		auto* type = api.classType(rendererClass);
		Pin managedType(type ? api.typeObject(type) : nullptr);
		if (!managedType.Get()) return "renderer_type_unavailable";
		bool includeInactive = false;
		void* args[] = {managedType.Get(), &includeInactive};
		std::string error;
		Pin renderers(Invoke(getComponents, boundActor.Get(), args, error));
		if (!renderers.Get() || !error.empty()) return "renderer_enumeration_failed";
		const auto count = ArrayLength(renderers.Get());
		if (count > kMaxRenderers) return "renderer_limit";

		Json candidates = Array();
		std::unique_ptr<Pin> selected, selectedMesh;
		for (uintptr_t i = 0; i < count; ++i)
		{
			if (Clock::now() >= deadline) return "budget_exhausted";
			error.clear();
			auto renderer = std::make_unique<Pin>(Element(renderers.Get(), static_cast<int>(i), error));
			if (!error.empty()) return "renderer_read_failed";
			if (!renderer->Get() || !Active(renderer->Get())) continue;
			const auto rendererName = Name(renderer->Get());
			if (rendererName.empty() || (!request.renderer.empty() && rendererName != request.renderer)) continue;
			auto shared = std::make_unique<Pin>(Invoke(getSharedMesh, renderer->Get(), nullptr, error));
			int meshVertices = 0;
			if (!shared->Get() || !Primitive(getVertexCount, shared->Get(), 0x08, &meshVertices, error) ||
			    meshVertices <= 0 || meshVertices > kMaxVertices) continue;
			const auto meshName = Name(shared->Get());
			if (meshName.empty() || (!request.renderer.empty() &&
			    (meshName != request.mesh || meshVertices != request.vertexCount))) continue;
			if (!ContainsChain(renderer->Get(), forearm.Get(), hand.Get(), deadline)) continue;
			if (request.renderer.empty())
			{
				Json identity = Object();
				Set(identity, "renderer", Text(rendererName));
				Set(identity, "mesh", Text(meshName));
				Set(identity, "vertexCount", Number(meshVertices));
				Push(candidates, std::move(identity));
				continue;
			}
			if (selected) return "renderer_ambiguous";
			selected = std::move(renderer);
			selectedMesh = std::move(shared);
		}
		if (Clock::now() >= deadline) return "budget_exhausted";
		if (request.renderer.empty())
		{
			Set(result, "candidates", std::move(candidates));
			return "inventory_only";
		}
		if (!selected || !selected->Get() || !selectedMesh || !selectedMesh->Get()) return "renderer_not_matched";
		return Sample(request, scope, selected->Get(), selectedMesh->Get(), forearm, hand, deadline, result);
	}

	inline bool CaptureGuarded(const CaptureScope& scope, const Request& request, Json& result,
	                           const char*& status)
	{
		__try
		{
			status = Capture(scope, request, result);
			return true;
		}
		// Let ordinary C++ exceptions unwind the pinned-object RAII scopes.
		__except (GetExceptionCode() == 0xe06d7363u ? EXCEPTION_CONTINUE_SEARCH : EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}

	inline void Write(std::ostream& out, const CaptureScope& scope, const Request& request)
	{
		Json result = Object();
		Set(result, "phase", Text("after_motion_and_secondary_callbacks"));
		Set(result, "kind", Text("sampled_geometry_only"));
		Set(result, "side", Text(request.right ? "right" : "left"));
		Set(result, "forearmHid", Number(request.right ? 16 : 15));
		Set(result, "handHid", Number(request.right ? 18 : 17));
		if (!request.renderer.empty())
		{
			Set(result, "renderer", Text(request.renderer));
			Set(result, "mesh", Text(request.mesh));
			Set(result, "vertexCount", Number(request.vertexCount));
		}
		const char* status = "native_fault_disabled";
		if (!faulted)
		{
			try { faulted = !CaptureGuarded(scope, request, result, status); }
			catch (...) { faulted = true; }
		}
		Set(result, "status", Text(faulted ? "native_or_cpp_fault_disabled" : status));
		WriteJson(out, result);
	}
}
