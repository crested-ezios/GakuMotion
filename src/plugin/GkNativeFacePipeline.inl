// Included in the plugin's private namespace after StageLoader and the main-thread check.
namespace NativeFace
{
	using GakuMotion::ExactMethodMetadata;
	using Type = ExactMethodMetadata::Type;
	constexpr Type kVoid{0x01};
	constexpr Type kBool{0x02};

	inline void *facialClass = nullptr, *correctionClass = nullptr, *highlightClass = nullptr;
	inline void *actorFacial = nullptr, *facialModel = nullptr;
	inline void *actorCorrection = nullptr, *correctionModel = nullptr, *correctionIndices = nullptr;
	inline void *actorHighlight = nullptr, *highlightTarget = nullptr, *indicesClass = nullptr;
	inline const void *objectAlive = nullptr, *updateLimits = nullptr, *correctEyePitch = nullptr;
	inline const void* setupSkinning = nullptr;
	inline void *registerTarget = nullptr, *scheduleTarget = nullptr;
	using SkinningFn = void (*)(void*, const void*);
	inline SkinningFn originalRegister = nullptr, originalSchedule = nullptr;
	inline bool registerLeased = false, scheduleLeased = false, hooksAttempted = false, replayReady = false;
	inline bool reportedReplayFailure = false, reportedLimitsFailure = false;
	inline thread_local void* replayingModel = nullptr;

	struct Pending
	{
		void* model{};
		int instance{};
	};
	// The hook uses only these tokens for equality. Native ScheduleSkinning supplies
	// the live object. Nothing in the queue is used as an invocation target.
	inline std::array<Pending, 64> pending{};
	inline int pendingFrame = -1;

	bool InvokeVoid(const void* method, void* self)
	{
		if (!method || !self || !g_faceRuntime.invoke) return false;
		void* exception = nullptr;
		g_faceRuntime.invoke(method, self, nullptr, &exception);
		return !exception;
	}

	void* Field(void* owner, const char* name, Type expected)
	{
		const auto& metadata = StageLoader::metadata;
		if (!owner || !expected.klass || !g_faceRuntime.findField || !g_faceRuntime.fieldType ||
			!g_faceRuntime.fieldFlags || !metadata.byRef || !metadata.typeCode || !metadata.classFromType)
			return nullptr;
		void* field = g_faceRuntime.findField(owner, name);
		return field && !(g_faceRuntime.fieldFlags(field) & 0x10) &&
			metadata.Matches(g_faceRuntime.fieldType(field), expected) ? field : nullptr;
	}

	void* ReadRef(void* object, void* field)
	{
		void* result = nullptr;
		if (object && field && g_faceRuntime.readField) g_faceRuntime.readField(object, field, &result);
		return result;
	}

	bool IsLive(void* object, void* expectedClass)
	{
		if (!object || !expectedClass || !objectAlive || !StageLoader::assignable ||
			!g_faceRuntime.objectClass || !StageLoader::assignable(expectedClass, g_faceRuntime.objectClass(object)))
			return false;
		void* args[]{object};
		return StageLoader::ReadBool(objectAlive, nullptr, false, args);
	}

	bool Requested()
	{
		return ProtectionOnUnityThread() && GakuMotion::Core::Instance().config.facialNativePipeline;
	}

	void* FacialOwner(void* actor)
	{
		if (!IsLive(actor, g_campusActorControllerKlass)) return nullptr;
		void* facial = ReadRef(actor, actorFacial);
		return IsLive(facial, facialClass) ? facial : nullptr;
	}

	void* OwnerModel(void* facial)
	{
		void* model = ReadRef(facial, facialModel);
		return IsLive(model, g_faceModelClass) ? model : nullptr;
	}

	void* GetModel(void* actor)
	{
		// The facial extension owns the model on supported Campus actors.
		return Requested() && updateLimits ? OwnerModel(FacialOwner(actor)) : nullptr;
	}

	bool IsCurrentModel(void* actor, void* model)
	{
		// Restore through the native owner even after a config change.
		return ProtectionOnUnityThread() && OwnerModel(FacialOwner(actor)) == model;
	}

	std::vector<int> CorrectionSlots(void* actor, void* model)
	{
		void* correction = ReadRef(actor, actorCorrection);
		if (!IsLive(correction, correctionClass) || ReadRef(correction, correctionModel) != model ||
			!indicesClass || !g_faceRuntime.objectClass || !StageLoader::arrayLength ||
			!StageLoader::newHandle || !StageLoader::freeHandle) return {};
		void* indices = ReadRef(correction, correctionIndices);
		if (!indices || g_faceRuntime.objectClass(indices) != indicesClass) return {};
		const auto handle = StageLoader::newHandle(indices, false);
		if (!handle) return {};
		struct Root
		{
			StageLoader::Handle handle;
			~Root() { StageLoader::freeHandle(handle); }
		} root{handle};
		const auto count = StageLoader::arrayLength(indices);
		if (!count || count > 1024) return {};
		// The Win64 IL2CPP array vector starts at byte 32. The exact SZARRAY
		// metadata and length are checked before reading its Int32 entries.
		const auto* values = reinterpret_cast<const int*>(static_cast<const char*>(indices) + 32);
		return {values, values + count};
	}

	bool RefreshHighlight(void* actor)
	{
		if (Requested() && actorHighlight && highlightTarget && IsLive(actor, g_campusActorControllerKlass))
		{
			void* link = ReadRef(actor, actorHighlight);
			if (!IsLive(link, highlightClass)) return true; // Native material call would have no active link.
			void* model = OwnerModel(FacialOwner(actor));
			if (model && ReadRef(link, highlightTarget) != model) return true;
		}
		return HelperRefreshHighlight(actor);
	}

	void RegisterSkinning(void* model, const void* method)
	{
		// SetupSkinning registers its model as a side effect. Keep the list
		// intact while the native scheduler is iterating its original entries.
		if (!replayingModel || model != replayingModel) originalRegister(model, method);
	}

	bool RefreshBindVertices(void* model)
	{
		replayingModel = model;
		const bool completed = InvokeVoid(setupSkinning, model);
		replayingModel = nullptr;
		if (!completed && !reportedReplayFailure)
		{
			reportedReplayFailure = true;
			GM_WARN("[GakuMotion][Face] Native bind-vertex refresh raised an exception");
		}
		return completed;
	}

	void ScheduleSkinning(void* model, const void* method)
	{
		if (ProtectionOnUnityThread() && replayReady && pendingFrame >= 0 && model &&
			pendingFrame == g_faceUnityFrame())
		{
			auto entry = std::find_if(pending.begin(), pending.end(),
				[model](const Pending& item) { return item.model == model; });
			if (entry != pending.end())
			{
				const int instance = entry->instance;
				*entry = {};
				if (StageLoader::ReadInt(StageLoader::instanceId, model) == instance)
					RefreshBindVertices(model);
			}
		}
		originalSchedule(model, method);
	}

	void Shutdown()
	{
		replayReady = false;
		pending.fill({});
		pendingFrame = -1;
		auto& hooks = GakuMotion::host::hooks;
		if (scheduleLeased && hooks.release(hooks.context, scheduleTarget) == GAKU_OK)
		{
			scheduleLeased = false;
			originalSchedule = nullptr;
		}
		if (registerLeased && hooks.release(hooks.context, registerTarget) == GAKU_OK)
		{
			registerLeased = false;
			originalRegister = nullptr;
		}
	}

	void InstallReplay()
	{
		if (hooksAttempted) return;
		hooksAttempted = true;
		auto& hooks = GakuMotion::host::hooks;
		if (registerTarget && scheduleTarget && hooks.acquire && hooks.release &&
			StageLoader::instanceId && g_safeBones.unbox && g_faceUnityFrame)
		{
			registerLeased = hooks.acquire(hooks.context, registerTarget,
				reinterpret_cast<void*>(RegisterSkinning), reinterpret_cast<void**>(&originalRegister)) == GAKU_OK;
			if (registerLeased && originalRegister)
				scheduleLeased = hooks.acquire(hooks.context, scheduleTarget,
					reinterpret_cast<void*>(ScheduleSkinning), reinterpret_cast<void**>(&originalSchedule)) == GAKU_OK;
			replayReady = registerLeased && originalRegister && scheduleLeased && originalSchedule;
			if (!replayReady) Shutdown();
		}
		if (replayReady)
			GM_INFO("[GakuMotion][Face] Native bind-vertex refresh ready");
		else
			GM_WARN("[GakuMotion][Face] Native bind-vertex refresh unavailable on this client or hook host");
	}

	bool FinishWeights(void* actor, void* model, bool restoring)
	{
		if (!ProtectionOnUnityThread()) return false;
		void* facial = FacialOwner(actor);
		if (!model || OwnerModel(facial) != model) return false;
		if (restoring)
		{
			// The capture gate needs restored bind positions immediately,
			// including when it runs before the next native skinning dispatch.
			return !replayReady || RefreshBindVertices(model);
		}
		// Blink has already run in the native actor update. Replay only the
		// facial limits so the game does not advance its blink timer twice.
		if (!InvokeVoid(updateLimits, facial) && !reportedLimitsFailure)
		{
			reportedLimitsFailure = true;
			GM_WARN("[GakuMotion][Face] Native facial limits raised an exception");
		}
		InstallReplay();
		if (!replayReady) return true;
		const int frame = g_faceUnityFrame();
		if (frame < 0) return true;
		if (frame != pendingFrame)
		{
			pending.fill({});
			pendingFrame = frame;
		}
		const int instance = StageLoader::ReadInt(StageLoader::instanceId, model);
		if (!instance) return true;
		auto entry = std::find_if(pending.begin(), pending.end(),
			[model](const Pending& item) { return item.model == model; });
		if (entry == pending.end())
			entry = std::find_if(pending.begin(), pending.end(),
				[](const Pending& item) { return item.model == nullptr; });
		if (entry != pending.end()) *entry = {model, instance};
		return true;
	}

	void CorrectEyePitch(void* actor)
	{
		if (Requested() && correctEyePitch && IsLive(actor, g_campusActorControllerKlass))
			InvokeVoid(correctEyePitch, actor);
	}

	void Resolve()
	{
		auto vl = [](const char* ns, const char* name) -> void*
		{
			for (const char* assembly : {"vl-unity.Runtime.dll", "vl-unity.Runtime", "vl-unity"})
				if (void* klass = FindClass(assembly, ns, name)) return klass;
			return nullptr;
		};
		auto campus = [](const char* name) -> void*
		{
			for (const char* assembly : {"campus-submodule.Runtime.dll", "campus-submodule.Runtime", "campus-submodule"})
				if (void* klass = FindClass(assembly, "Campus.Common", name)) return klass;
			return nullptr;
		};
		const auto& m = StageLoader::metadata;
		void* actor = g_campusActorControllerKlass, *model = g_faceModelClass;
		void* object = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Object");
		objectAlive = m.Find(object, "op_Implicit", true, kBool, {{0x12, object}});
		facialClass = vl("VL", "VLActorFacialSystem");
		correctionClass = campus("CampusActorFaceCorrection");
		highlightClass = campus("CampusActorEyeHighlight");
		actorFacial = Field(actor, "_facial", {0x12, facialClass});
		facialModel = Field(facialClass, "_faceModel", {0x12, model});
		actorCorrection = Field(actor, "_faceCorrection", {0x12, correctionClass});
		correctionModel = Field(correctionClass, "faceModel", {0x12, model});
		actorHighlight = Field(actor, "_eyeHighlight", {0x12, highlightClass});
		highlightTarget = Field(highlightClass, "target", {0x12, model});
		void* intClass = FindClass("mscorlib.dll", "System", "Int32");
		auto arrayClass = reinterpret_cast<void* (*)(void*, uint32_t)>(
			GetProcAddress(g_gameAssembly, "il2cpp_array_class_get"));
		if (intClass && arrayClass) indicesClass = arrayClass(intClass, 1);
		correctionIndices = Field(correctionClass, "blendShapeIndices", {0x1d, indicesClass});
		updateLimits = m.Find(facialClass, "UpdateFacialParts", false, kVoid, {});
		correctEyePitch = m.Find(actor, "UpdateLookAtEyePitchCorrection", false, kVoid, {});
		setupSkinning = m.Find(model, "SetupSkinning", false, kVoid, {});
		void* subsystem = vl("VL.Subsystems", "VLSubsystem");
		void* skinningModel = vl("VL.Rendering.Skinning", "VLSkinningModel");
		const void* registerModel = m.Find(subsystem, "RegisterSkinningModel", true, kVoid, {{0x12, skinningModel}});
		const void* scheduleSkinning = m.Find(model, "ScheduleSkinning", false, kVoid, {});
		const void* lastLateUpdate = m.Find(subsystem, "LastLateUpdate", true, kVoid, {});
		auto pointer = [](const void* method)
		{
			return method ? static_cast<const Il2CppMethodInfo*>(method)->methodPointer : nullptr;
		};
		auto at = [&](const void* method, uintptr_t rva)
		{
			return reinterpret_cast<uintptr_t>(pointer(method)) ==
				reinterpret_cast<uintptr_t>(g_gameAssembly) + rva;
		};
		// DMM 2026-11-08 dump: SetupSkinning directly calls RegisterSkinningModel,
		// and LastLateUpdate dispatches ScheduleSkinning over that registered list.
		// Replay depends on this call order and is limited to the examined layout.
		if (at(setupSkinning, 0x818E7D0) && at(registerModel, 0x81659A0) &&
			at(scheduleSkinning, 0x818E210) && at(lastLateUpdate, 0x8165410))
		{
			registerTarget = pointer(registerModel);
			scheduleTarget = pointer(scheduleSkinning);
		}
	}
}
