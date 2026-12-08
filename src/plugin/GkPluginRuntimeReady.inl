// Unity-main-thread callbacks.
void MotionRuntimeReady(void*)
{
	std::lock_guard<std::mutex> lifecycleLock(g_lifecycleMutex);
	if (!g_pluginInitialized || g_runtimeReady.load(std::memory_order_acquire)) return;
	if (!g_gameAssembly)
	{
		g_gameAssembly = GetModuleHandleW(L"GameAssembly.dll");
		if (!g_gameAssembly) return;
	}

	il2cpp_domain_get = reinterpret_cast<Il2CppDomainGetFn>(GetProcAddress(g_gameAssembly, "il2cpp_domain_get"));
	il2cpp_domain_assembly_open = reinterpret_cast<Il2CppDomainAssemblyOpenFn>(GetProcAddress(
		g_gameAssembly, "il2cpp_domain_assembly_open"));
	il2cpp_assembly_get_image = reinterpret_cast<Il2CppAssemblyGetImageFn>(GetProcAddress(
		g_gameAssembly, "il2cpp_assembly_get_image"));
	il2cpp_class_from_name = reinterpret_cast<Il2CppClassFromNameFn>(GetProcAddress(
		g_gameAssembly, "il2cpp_class_from_name"));
	il2cpp_class_get_parent = reinterpret_cast<Il2CppClassGetParentFn>(GetProcAddress(
		g_gameAssembly, "il2cpp_class_get_parent"));
	il2cpp_class_get_method_from_name = reinterpret_cast<Il2CppClassGetMethodFromNameFn>(GetProcAddress(
		g_gameAssembly, "il2cpp_class_get_method_from_name"));
	il2cpp_class_get_type = reinterpret_cast<Il2CppClassGetTypeFn>(GetProcAddress(
		g_gameAssembly, "il2cpp_class_get_type"));
	il2cpp_type_get_object = reinterpret_cast<Il2CppTypeGetObjectFn>(GetProcAddress(
		g_gameAssembly, "il2cpp_type_get_object"));
	il2cpp_class_get_fields = reinterpret_cast<Il2CppClassGetFieldsFn>(GetProcAddress(
		g_gameAssembly, "il2cpp_class_get_fields"));
	il2cpp_field_get_name = reinterpret_cast<Il2CppFieldGetNameFn>(GetProcAddress(
		g_gameAssembly, "il2cpp_field_get_name"));
	il2cpp_field_get_offset = reinterpret_cast<Il2CppFieldGetOffsetFn>(GetProcAddress(
		g_gameAssembly, "il2cpp_field_get_offset"));
	g_safeBones.invoke = reinterpret_cast<GakuRuntime::SafeBoneLookup::RuntimeInvoke>(
		GetProcAddress(g_gameAssembly, "il2cpp_runtime_invoke"));
	g_safeBones.unbox = reinterpret_cast<GakuRuntime::SafeBoneLookup::ObjectUnbox>(
		GetProcAddress(g_gameAssembly, "il2cpp_object_unbox"));
	g_faceRuntime.objectClass = reinterpret_cast<decltype(g_faceRuntime.objectClass)>(
		GetProcAddress(g_gameAssembly, "il2cpp_object_get_class"));
	g_faceRuntime.parentClass = il2cpp_class_get_parent;
	g_faceRuntime.findField = reinterpret_cast<decltype(g_faceRuntime.findField)>(
		GetProcAddress(g_gameAssembly, "il2cpp_class_get_field_from_name"));
	g_faceRuntime.fieldType = reinterpret_cast<decltype(g_faceRuntime.fieldType)>(
		GetProcAddress(g_gameAssembly, "il2cpp_field_get_type"));
	g_faceRuntime.fieldFlags = reinterpret_cast<decltype(g_faceRuntime.fieldFlags)>(
		GetProcAddress(g_gameAssembly, "il2cpp_field_get_flags"));
	g_faceRuntime.typeCode = reinterpret_cast<decltype(g_faceRuntime.typeCode)>(
		GetProcAddress(g_gameAssembly, "il2cpp_type_get_type"));
	g_faceRuntime.readField = reinterpret_cast<decltype(g_faceRuntime.readField)>(
		GetProcAddress(g_gameAssembly, "il2cpp_field_get_value"));
	g_faceRuntime.writeField = reinterpret_cast<decltype(g_faceRuntime.writeField)>(
		GetProcAddress(g_gameAssembly, "il2cpp_field_set_value"));
	g_faceRuntime.findMethod = reinterpret_cast<decltype(g_faceRuntime.findMethod)>(il2cpp_class_get_method_from_name);
	g_faceRuntime.returnType = reinterpret_cast<decltype(g_faceRuntime.returnType)>(
		GetProcAddress(g_gameAssembly, "il2cpp_method_get_return_type"));
	g_faceRuntime.methodFlags = reinterpret_cast<decltype(g_faceRuntime.methodFlags)>(
		GetProcAddress(g_gameAssembly, "il2cpp_method_get_flags"));
	g_faceRuntime.invoke = g_safeBones.invoke;
	g_blinkUnavailableClasses.clear();
	g_highlightUnavailableClasses.clear();

	// 1. Resolve CampusActorController & GetHumanBodyBoneTransform
	const char* campusAsms[] = {
		"campus-submodule.Runtime.dll", "campus-submodule.Runtime", "campus-submodule", nullptr
	};
	for (int i = 0; campusAsms[i] && !g_campusActorControllerKlass; ++i)
	{
		g_campusActorControllerKlass = FindClass(campusAsms[i], "Campus.Common", "CampusActorController");
	}
	if (g_campusActorControllerKlass && il2cpp_class_get_parent)
	{
		g_campusVirtualActorControllerKlass = il2cpp_class_get_parent(g_campusActorControllerKlass);
		if (g_campusVirtualActorControllerKlass)
		{
			g_getBoneTransform = reinterpret_cast<GetBoneTransformFn>(
				FindMethodPointer(g_campusVirtualActorControllerKlass, "GetHumanBodyBoneTransform", 1)
			);
		}
	}
	if (!g_getBoneTransform && g_campusActorControllerKlass)
	{
		g_getBoneTransform = reinterpret_cast<GetBoneTransformFn>(
			FindMethodPointer(g_campusActorControllerKlass, "GetHumanBodyBoneTransform", 1)
		);
	}

	// 2. Resolve Animator methods & type
	g_animatorKlass = FindClass("UnityEngine.AnimationModule.dll", "UnityEngine", "Animator");
	if (g_animatorKlass)
	{
		g_setAnimatorEnabledNative = reinterpret_cast<SetComponentEnabledNativeFn>(FindMethodPointer(
			g_animatorKlass, "set_enabled", 1));
		g_getAnimatorEnabledNative = reinterpret_cast<GetComponentEnabledNativeFn>(FindMethodPointer(
			g_animatorKlass, "get_enabled", 0));
		g_animatorRebindNative = reinterpret_cast<AnimatorRebindNativeFn>(FindMethodPointer(
			g_animatorKlass, "Rebind", 0));
		g_getAnimatorControllerNative = reinterpret_cast<GetAnimatorControllerNativeFn>(FindMethodPointer(
			g_animatorKlass, "get_runtimeAnimatorController", 0));
		g_setAnimatorControllerNative = reinterpret_cast<SetAnimatorControllerNativeFn>(FindMethodPointer(
			g_animatorKlass, "set_runtimeAnimatorController", 1));
		g_animatorGetBoneTransform = reinterpret_cast<AnimatorGetBoneTransformFn>(FindMethodPointer(
			g_animatorKlass, "GetBoneTransform", 1));
		if (il2cpp_class_get_type && il2cpp_type_get_object)
		{
			g_pendingAnimatorTypeObj.store(true, std::memory_order_release);
		}
	}

	// 3. Resolve Component GetComponent methods
	if (il2cpp_class_get_method_from_name)
	{
		g_safeBones.actorBone = g_campusVirtualActorControllerKlass
			                        ? il2cpp_class_get_method_from_name(g_campusVirtualActorControllerKlass,
			                                                            "GetHumanBodyBoneTransform", 1)
			                        : nullptr;
		if (!g_safeBones.actorBone && g_campusActorControllerKlass)
			g_safeBones.actorBone = il2cpp_class_get_method_from_name(g_campusActorControllerKlass,
			                                                          "GetHumanBodyBoneTransform", 1);
		if (g_animatorKlass)
		{
			g_safeBones.animatorBone = il2cpp_class_get_method_from_name(g_animatorKlass, "GetBoneTransform", 1);
			g_safeBones.animatorIsHuman = il2cpp_class_get_method_from_name(g_animatorKlass, "get_isHuman", 0);
			g_safeBones.animatorIsInitialized = il2cpp_class_get_method_from_name(
				g_animatorKlass, "get_isInitialized", 0);
		}
	}
	if (g_hostContext.logInfo)
		g_hostContext.logInfo(
			"[GakuMotion] Guarded bone lookup: invoke=%p actor=%p animator=%p initialized=%p human=%p",
			g_safeBones.invoke, g_safeBones.actorBone, g_safeBones.animatorBone,
			g_safeBones.animatorIsInitialized, g_safeBones.animatorIsHuman);
	g_componentKlass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Component");
	if (g_componentKlass)
	{
		g_getComponentNative = reinterpret_cast<GetComponentFn>(FindMethodPointer(g_componentKlass, "GetComponent", 1));
		g_getComponentInChildrenNative = reinterpret_cast<GetComponentFn>(FindMethodPointer(
			g_componentKlass, "GetComponentInChildren", 1));
		g_getComponentInParentNative = reinterpret_cast<GetComponentFn>(FindMethodPointer(
			g_componentKlass, "GetComponentInParent", 1));
		g_getComponentTransformNative = reinterpret_cast<GetComponentTransformNativeFn>(FindMethodPointer(
			g_componentKlass, "get_transform", 0));
		g_getGameObjectNative = reinterpret_cast<decltype(g_getGameObjectNative)>(FindMethodPointer(
			g_componentKlass, "get_gameObject", 0));
	}

	// 4. Scan actor fields (and parent classes) for Animator caching
	void* curKlass = g_campusActorControllerKlass;
	while (curKlass && g_actorAnimatorFieldOffset < 0)
	{
		if (il2cpp_class_get_fields && il2cpp_field_get_name && il2cpp_field_get_offset)
		{
			void* iter = nullptr;
			while (void* f = il2cpp_class_get_fields(curKlass, &iter))
			{
				const char* fname = il2cpp_field_get_name(f);
				if (fname && (strcmp(fname, "_animator") == 0 || strcmp(fname, "animator") == 0 ||
					strstr(fname, "_animator") || strstr(fname, "Animator")))
				{
					g_actorAnimatorFieldOffset = il2cpp_field_get_offset(f);
					break;
				}
			}
		}
		curKlass = il2cpp_class_get_parent ? il2cpp_class_get_parent(curKlass) : nullptr;
	}

	// 5. Resolve Transform methods (Local & World & Hierarchy)
	g_transformKlass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Transform");
	if (g_transformKlass)
	{
		if (il2cpp_class_get_type && il2cpp_type_get_object)
		{
			// Managed System.Type creation is deferred to the Unity main thread.
			g_pendingTransformTypeObj.store(true, std::memory_order_release);
		}
		g_getPosNative = reinterpret_cast<GetLocalPositionNativeFn>(FindMethodPointer(
			g_transformKlass, "get_localPosition", 0));
		g_setPosNative = reinterpret_cast<SetLocalPositionNativeFn>(FindMethodPointer(
			g_transformKlass, "set_localPosition", 1));
		g_getRotNative = reinterpret_cast<GetLocalRotationNativeFn>(FindMethodPointer(
			g_transformKlass, "get_localRotation", 0));
		g_setRotNative = reinterpret_cast<SetLocalRotationNativeFn>(FindMethodPointer(
			g_transformKlass, "set_localRotation", 1));
		g_getWorldPosNative = reinterpret_cast<GetPositionNativeFn>(FindMethodPointer(
			g_transformKlass, "get_position", 0));
		g_getLossyScaleNative = reinterpret_cast<GetPositionNativeFn>(FindMethodPointer(
			g_transformKlass, "get_lossyScale", 0));
		g_setWorldPosNative = reinterpret_cast<SetPositionNativeFn>(FindMethodPointer(
			g_transformKlass, "set_position", 1));
		g_getWorldRotNative = reinterpret_cast<GetRotationNativeFn>(FindMethodPointer(
			g_transformKlass, "get_rotation", 0));
		g_setWorldRotNative = reinterpret_cast<SetRotationNativeFn>(FindMethodPointer(
			g_transformKlass, "set_rotation", 1));
		g_getChildCountNative = reinterpret_cast<GetChildCountNativeFn>(FindMethodPointer(
			g_transformKlass, "get_childCount", 0));
		g_getChildNative = reinterpret_cast<GetChildNativeFn>(FindMethodPointer(g_transformKlass, "GetChild", 1));
		g_getParentNative = reinterpret_cast<GetParentNativeFn>(FindMethodPointer(g_transformKlass, "get_parent", 0));
	}

	void* objKlass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Object");
	if (objKlass)
	{
		g_getNameNative = reinterpret_cast<GetNameNativeFn>(FindMethodPointer(objKlass, "get_name", 0));
	}

	g_gameObjectKlass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "GameObject");
	if (g_gameObjectKlass)
	{
		g_getGameObjectTransformNative = reinterpret_cast<decltype(g_getGameObjectTransformNative)>(
			FindMethodPointer(g_gameObjectKlass, "get_transform", 0));
	}

	// 6. Resolve PlayableDirector methods
	g_playableDirectorKlass = FindClass("UnityEngine.DirectorModule.dll", "UnityEngine.Playables", "PlayableDirector");
	if (g_playableDirectorKlass)
	{
		g_pauseDirectorNative = reinterpret_cast<PlayableDirectorPauseNativeFn>(FindMethodPointer(
			g_playableDirectorKlass, "Pause", 0));
	}

	// 7. Bind function pointers into GakuMotion Core
	auto& ctrl = GakuMotion::Core::Instance().player.controller;
	g_getSceneNative = reinterpret_cast<decltype(g_getSceneNative)>(FindMethodPointer(
		FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "GameObject"), "get_scene_Injected", 1));
	g_getSceneValueNative = reinterpret_cast<decltype(g_getSceneValueNative)>(FindMethodPointer(
		FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "GameObject"), "get_scene", 0));
	g_getSceneNameNative = reinterpret_cast<decltype(g_getSceneNameNative)>(FindMethodPointer(
		FindClass("UnityEngine.CoreModule.dll", "UnityEngine.SceneManagement", "Scene"), "GetNameInternal", 1));
	StageLoader::ResolveReflection(g_gameAssembly);
	g_captureAnimatorUpdateMethod = StageLoader::metadata.Find(g_animatorKlass, "Update", false, {0x01}, {{0x0c}});
	void* sceneClass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine.SceneManagement", "Scene");
	g_activeSceneMethod = StageLoader::metadata.Find(
		FindClass("UnityEngine.CoreModule.dll", "UnityEngine.SceneManagement", "SceneManager"),
		"GetActiveScene_Injected", true, {0x01}, {{0x11, sceneClass, true}});
	uint32_t sceneAlignment = 0;
	if (!StageLoader::valueSize || StageLoader::valueSize(sceneClass, &sceneAlignment) != sizeof(int))
		g_activeSceneMethod = nullptr;
	ctrl.fnCanDriveActor = HelperCanDriveActor;
	g_faceUnityFrame = reinterpret_cast<int (*)()>(FindMethodPointer(
		FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Time"), "get_frameCount", 0));
	if (g_hostContext.logInfo)
		g_hostContext.logInfo(
			"[GakuMotion][Scene] API gameObject=%d injected=%d value=%d name=%d",
			!!g_getGameObjectNative, !!g_getSceneNative, !!g_getSceneValueNative, !!g_getSceneNameNative);
	// Gakumas faces are VLActorFaceModel components with GPU deformation;
	// the base Unity Mesh intentionally contains no SMR blendshape channels.
	const char* faceAsms[] = {"vl-unity.Runtime.dll", "vl-unity.Runtime", "vl-unity", nullptr};
	void* faceClass = nullptr;
	for (int i = 0; faceAsms[i] && !faceClass; ++i)
		faceClass = FindClass(faceAsms[i], "VL.FaceSystem", "VLActorFaceModel");
	if (faceClass && il2cpp_class_get_type && il2cpp_type_get_object)
	{
		g_faceModelClass = faceClass;
		// System.Type for VLActorFaceModel is materialised on the main thread;
		// HelperGetFaceModel returns null until then.
		g_pendingFaceModelTypeObj.store(true, std::memory_order_release);
		g_faceShapeCount = reinterpret_cast<int (*)(void*)>(FindMethodPointer(faceClass, "get_blendShapeLength", 0));
		g_faceShapeName = reinterpret_cast<void* (*)(void*, int)>(FindMethodPointer(faceClass, "GetBlendShapeName", 1));
		g_faceShapeWeight = reinterpret_cast<float (*)(void*, int)>(FindMethodPointer(
			faceClass, "GetBlendShapeWeight", 1));
		g_setFaceShapeWeight = reinterpret_cast<void (*)(void*, int, float)>(FindMethodPointer(
			faceClass, "SetBlendShapeWeight", 2));
	}
	if (faceClass && g_getComponentInChildrenNative && g_faceShapeCount &&
		g_faceShapeName && g_faceShapeWeight && g_setFaceShapeWeight)
	{
		g_faceUnityFrame = reinterpret_cast<int (*)()>(FindMethodPointer(
			FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Time"), "get_frameCount", 0));
		ctrl.faceApi = {
			HelperGetFaceModel, g_faceShapeCount, HelperGetFaceShapeName,
			g_faceShapeWeight, g_setFaceShapeWeight, HelperFaceQpcTicks, g_faceUnityFrame,
			HelperGetFacial, HelperReadBlink, HelperWriteBlink, HelperRefreshHighlight,
			HelperBeginFaceBinding, HelperGetActorName
		};
		ctrl.faceApi.getModelName = HelperGetFaceModelName;
		ctrl.faceApi.reportFacialFit = [](const char* component, const char* decision, const char* faceName)
		{
			GM_INFO("[GakuMotion][FacialFit] component=%s decision=%s actual_face=%s (prefab identity; asset bytes not runtime-verified)",
				component, decision, faceName);
		};
		ctrl.faceApi.reportMouthFit = [](const char* decision, const char* faceName, const char* tableSha256, uint32_t qualityGrade)
		{
			GM_INFO("[GakuMotion][MouthFit] decision=%s actual_face=%s table_sha256=%s quality_grade=%u",
				decision, faceName, tableSha256 ? tableSha256 : "", qualityGrade);
		};
		if (g_hostContext.logInfo)
			g_hostContext.logInfo(
				"[GakuMotion][Face] Named blendshapes use native percentage weights; blink metadata=%d highlight invoke=%d",
				!!g_faceRuntime.findField && !!g_faceRuntime.readField && !!g_faceRuntime.writeField,
				!!g_faceRuntime.invoke && !!g_faceRuntime.returnType && !!g_faceRuntime.methodFlags);
	}
	else
	{
		ctrl.faceApi = {};
		if (g_hostContext.logWarn) g_hostContext.logWarn(
			"[GakuMotion][Face] VLActorFaceModel API incomplete; facial playback unavailable");
	}
	// Talk ownership also applies to body-only clips and does not require the
	// optional VLActorFaceModel blendshape API.
	ctrl.faceApi.getTalk = [](void* actor, int slot) { return g_faceRuntime.Talk(actor, slot); };
	ctrl.faceApi.readTalk = [](void* talk, bool& enabled) { return g_faceRuntime.ReadTalk(talk, enabled); };
	ctrl.faceApi.writeTalk = [](void* talk, bool enabled) { return g_faceRuntime.WriteTalk(talk, enabled); };
	ctrl.fnGetBoneTransform = HelperGetBoneTransform;
	ctrl.fnGetComponentTransform = HelperGetComponentTransform;
	ctrl.fnGetTransformParent = g_getParentNative;
	ctrl.fnGetLocalPosition = HelperGetLocalPos;
	ctrl.fnSetLocalPosition = HelperSetLocalPos;
	ctrl.fnGetLocalRotation = HelperGetLocalRot;
	ctrl.fnSetLocalRotation = HelperSetLocalRot;
	ctrl.fnGetWorldPosition = HelperGetWorldPos;
	if (g_getLossyScaleNative)
	{
		ctrl.fnGetLossyScale = [](void* transform, float* outScale)
		{
			const UnityVector3 value = g_getLossyScaleNative(transform);
			outScale[0] = value.x;
			outScale[1] = value.y;
			outScale[2] = value.z;
		};
	}
	else ctrl.fnGetLossyScale = nullptr;
	ctrl.fnSetWorldPosition = HelperSetWorldPos;
	ctrl.fnGetWorldRotation = HelperGetWorldRot;
	ctrl.fnSetWorldRotation = HelperSetWorldRot;
	ctrl.fnSetAnimatorEnabled = g_setAnimatorEnabledNative ? HelperSetAnimatorEnabled : nullptr;
	ctrl.fnGetAnimatorEnabled = g_getAnimatorEnabledNative ? HelperGetAnimatorEnabled : nullptr;
	ctrl.fnAnimatorRebind = g_animatorRebindNative ? HelperAnimatorRebind : nullptr;
	ctrl.fnGetAnimatorController = g_getAnimatorControllerNative ? HelperGetAnimatorController : nullptr;
	ctrl.fnSetAnimatorController = g_setAnimatorControllerNative ? HelperSetAnimatorController : nullptr;
	ctrl.fnPausePlayableDirector = HelperPauseDirector;
	ctrl.fnGetChildCount = HelperGetChildCount;
	ctrl.fnGetChild = HelperGetChild;
	ctrl.fnGetTransformName = HelperGetTransformName;
	GakuMotion::Core::Instance().fnBeforeTargetChange = []
	{
		auto& controller = GakuMotion::Core::Instance().player.controller;
		const bool followersClean = RestoreFollowerPhysics();
		const bool fallbackClean = g_fallbackPhysics.RestoreForCapture(controller);
		const bool bridgeClean = g_burstBridge.ClearForCapture();
		if (g_capturePhysicsUnconfirmed || !followersClean || !fallbackClean || !bridgeClean)
		{
			g_capturePhysicsUnconfirmed = true;
			return false; // Preserve failed ownership snapshots for the capture gate.
		}
		ClearSecondaryPhysics();
		return true;
	};
	GakuMotion::Core::Instance().ensemble.fnReleaseDetached = [](size_t slot)
	{
		if (!ClearFollowerPhysics(slot, nullptr, true)) return false;
		if (slot < g_followerClocks.size()) g_followerClocks[slot] = {};
		return true;
	};
	GakuMotion::Core::Instance().ensemble.fnBeforeRestore = [](size_t index, GakuMotion::MotionPlayer& player)
	{
		return RestoreFollowerClock(index) && ClearFollowerPhysics(index, &player);
	};
	ctrl.fnLogInfo = g_hostContext.logInfo;
	ctrl.fnLogWarn = g_hostContext.logWarn;

	auto& stageApi = GakuMotion::Core::Instance().stageManager.api;
	stageApi.fnSetActive = HelperGameObjectSetActive;
	stageApi.fnGetActiveSelf = HelperGameObjectGetActiveSelf;
	stageApi.fnTryGetActiveSelf = HelperTryGetActiveSelf;
	stageApi.fnCameraGetMain = HelperCameraGetMain;
	stageApi.fnCameraSetClearFlags = HelperCameraSetClearFlags;
	stageApi.fnCameraGetClearFlags = HelperCameraGetClearFlags;
	stageApi.fnCameraSetBgColor = HelperCameraSetBgColor;
	stageApi.fnCameraGetBgColor = HelperCameraGetBgColor;
	stageApi.fnCameraGetFarClip = HelperCameraGetFarClip;
	stageApi.fnCameraSetFarClip = HelperCameraSetFarClip;
	stageApi.fnCameraTryGetOcclusion = HelperCameraTryGetOcclusion;
	stageApi.fnCameraSetOcclusion = HelperCameraSetOcclusion;
	stageApi.fnGetParent = StageLoader::Parent;
	stageApi.fnGetChildCount = StageLoader::ChildCount;
	stageApi.fnGetChild = StageLoader::Child;
	stageApi.fnGetComponentTransform = nullptr; // Root discovery never dereferences a cached actor.
	stageApi.fnGetGameObject = HelperGetGameObject;
	stageApi.fnGetObjectName = HelperGetObjectName;
	stageApi.fnSetWorldPos = HelperSetWorldPos;
	stageApi.fnSetWorldRot = HelperSetWorldRot;
	stageApi.fnGetWorldPos = HelperGetWorldPos;
	stageApi.fnLoadBackground = HelperLoadBackground;
	stageApi.fnUnloadBackground = HelperUnloadBackground;
	stageApi.fnSetStageTransform = HelperSetStageTransform;
	stageApi.fnSetLoadedStageRoot = HelperSetLoadedStageRoot;
	stageApi.fnFindSceneRoots = HelperFindSceneRoots;
	stageApi.fnBeginAccess = StageLoader::BeginAccess;
	stageApi.fnEndAccess = StageLoader::EndAccess;
	stageApi.fnObjectId = StageLoader::ObjectId;
	stageApi.fnGeneration = []() -> uint64_t { return StageLoader::generation; };
	stageApi.fnMatches = StageLoader::Matches;
	stageApi.fnAbandonScene = StageLoader::Abandon;
	stageApi.fnSetMountedStageActive = StageLoader::SetMountedStageActive;
	stageApi.fnIsMountedStageObject = StageLoader::IsMountedStageObject;
	stageApi.fnUpdateStageLighting = [](const GakuMotion::stage_light::Settings& configured,
		double time, std::string& notice)
	{
		auto settings = configured;
		if (!CanApplyMotionStageLighting()) settings.mode = GakuMotion::stage_light::Mode::Native;
		return NativeLiveRuntime::Update(settings, time, notice);
	};
	stageApi.fnRestoreStageLighting = NativeLiveRuntime::Restore;

	NativeFace::Resolve();
	if (ctrl.faceApi.Ready())
	{
		ctrl.faceApi.getNativeModel = NativeFace::GetModel;
		ctrl.faceApi.isCurrentNativeModel = NativeFace::IsCurrentModel;
		ctrl.faceApi.refreshHighlight = NativeFace::RefreshHighlight;
		ctrl.faceApi.nativeCorrectionSlots = NativeFace::CorrectionSlots;
		ctrl.faceApi.finishNativeWeights = NativeFace::FinishWeights;
		ctrl.faceApi.correctNativeEyePitch = NativeFace::CorrectEyePitch;
	}
	ctrl.fnHasNativeQuartzOutput = [](const GakuMotion::IdolBoneBinding& binding) {
		return g_faceUnityFrame && CurrentNativeQuartzOutput(binding, g_faceUnityFrame());
	};
	ctrl.fnHasQuartzDriver = HasActiveQuartzDriver;
	ctrl.fnSolveNativeWaist = SolveNativeWaist;
	// Metadata inspection only. Live remains denied by the existing policy;
	// resolving these signatures does not discover or modify a game object.
	g_liveApi = GakuMotion::live_takeover::Api::Resolve(FindClass, StageLoader::metadata);
	g_liveAudioApi = GakuMotion::live_audio::Api::Resolve(FindClass, StageLoader::metadata);
	auto readStaticField = reinterpret_cast<void (*)(void*, void*)>(
		GetProcAddress(g_gameAssembly, "il2cpp_field_static_get_value"));
	g_liveViewingGate = GakuMotion::live_takeover::ViewingGate::Resolve(FindClass, StageLoader::metadata,
		g_faceRuntime.findField, g_faceRuntime.fieldType, g_faceRuntime.fieldFlags,
		readStaticField, StageLoader::valueSize);
	g_liveDriver.SetAdapter({nullptr, ObserveLiveTakeover, PauseLiveForTakeover,
		RestoreLiveActors, ResumeLiveAfterTakeover});
	if (g_hostContext.logInfo) g_hostContext.logInfo(
		"[GakuMotion][Live] exact playback metadata %s; viewing gate %s; takeover remains disabled",
		g_liveApi.Ready() ? "resolved" : "unavailable", g_liveViewingGate.ready ? "resolved" : "unavailable");
	StageLightingRuntime::Resolve(g_gameAssembly);
	NativeLiveRuntime::Initialize(g_gameAssembly);
	const GakuMotion::capture::Callbacks protection{
		CustomCaptureActive, BeginProtectedCapture, EndProtectedCapture, ManualCaptureFault, ProtectedPageChanged,
		ObserveCapture, ContinueProtectedCapture,
		[]() { return g_liveTakeoverEnabled.load(std::memory_order_acquire); }, ProtectionOnUnityThread};
	const bool captureReady = GakuMotion::capture::Install(g_gameAssembly, FindClass, protection);
	const bool ownerSceneReady = SceneOwnerRuntime::Resolve();
	StageLoadOverride::nestedTypes = reinterpret_cast<decltype(StageLoadOverride::nestedTypes)>(
		GetProcAddress(g_gameAssembly, "il2cpp_class_get_nested_types"));
	StageLoadOverride::className = reinterpret_cast<decltype(StageLoadOverride::className)>(
		GetProcAddress(g_gameAssembly, "il2cpp_class_get_name"));
	if (ownerSceneReady && g_activeSceneMethod) StageLoadOverride::Install();
#ifdef GKMOTION_CAPTURE_DIAGNOSTICS
	PageObservation::Resolve();
#endif
	GakuMotion::Core::Instance().injectionPolicy.SetCaptureHooksReady(
		captureReady && g_activeSceneMethod && ownerSceneReady);
	if (g_hostContext.logInfo) g_hostContext.logInfo(
		"[GakuMotion][Protection] capture=%d animatorEvaluation=%d activeScene=%d ownerScene=%d",
		captureReady, !!g_captureAnimatorUpdateMethod, !!g_activeSceneMethod, ownerSceneReady);

	// Check VRify query
	GakuMotion::Core::Instance().lookAt.fnQueryVRifyGaze = g_hostContext.isVRifyLiveGazeActive;

	if (g_hostContext.logInfo)
	{
		g_hostContext.logInfo(
			"[GakuMotion] Unity runtime resolved. BoneMethod=%p, AnimatorBoneMethod=%p, AnimatorRebind=%p, GetCtrl=%p, SetCtrl=%p, CompTransform=%p, WorldPos=%p, WorldRot=%p (managed System.Type handles deferred to main thread)",
			g_getBoneTransform, g_animatorGetBoneTransform, g_animatorRebindNative, g_getAnimatorControllerNative,
			g_setAnimatorControllerNative, g_getComponentTransformNative, g_setWorldPosNative,
			g_setWorldRotNative);

		// PROBE A4: hard assertion on the IL2CPP bindings this module depends
		// on. Every helper is a silent no-op when its native pointer is null --
		// HelperSetLocalRot() checks `if (g_setRotNative && transform)` and
		// simply returns. A failed FindMethodPointer therefore produces a DLL
		// that loads cleanly, binds "successfully" at the fn-pointer level, and
		// silently writes nothing. That is the same class of silent failure as
		// the parent-chain bug, and it must be ruled out explicitly.
		struct
		{
			const char* name;
			bool bound;
		} binds[] = {
			{"get_localRotation", g_getRotNative != nullptr},
			{"set_localRotation", g_setRotNative != nullptr},
			{"get_rotation", g_getWorldRotNative != nullptr},
			{"set_rotation", g_setWorldRotNative != nullptr},
			{"get_localPosition", g_getPosNative != nullptr},
			{"set_localPosition", g_setPosNative != nullptr},
			{"get_position", g_getWorldPosNative != nullptr},
			{"set_position", g_setWorldPosNative != nullptr},
			{"get_childCount", g_getChildCountNative != nullptr},
			{"GetChild", g_getChildNative != nullptr},
			{"get_parent", g_getParentNative != nullptr},
			{"get_boneTransform", g_getBoneTransform != nullptr},
			{"Animator.Rebind", g_animatorRebindNative != nullptr},
			{"get_animatorController", g_getAnimatorControllerNative != nullptr},
			{"set_animatorController", g_setAnimatorControllerNative != nullptr},
		};
		int missing = 0;
		for (const auto& b : binds)
		{
			if (!b.bound)
			{
				++missing;
				g_hostContext.logInfo("[PROBE A4] *** MISSING BINDING: %s -> writes/reads are SILENT NO-OP", b.name);
			}
		}
		g_hostContext.logInfo("[PROBE A4] binding check: %d/%d resolved%s",
		                      static_cast<int>(sizeof(binds) / sizeof(binds[0])) - missing,
		                      static_cast<int>(sizeof(binds) / sizeof(binds[0])),
		                      missing ? " *** SOME BINDINGS MISSING ***" : " (all OK)");

		// PROBE A5: the gkclip path calls setLocalRotation unconditionally. If
		// that pointer is null it degrades to setWorldRotation, which back-
		// subtracts the parent chain and is a known-wrong path for this format.
		// State which branch will actually run, before any frame is played.
		g_hostContext.logInfo("[PROBE A5] gkclip local write path: %s",
		                      g_setRotNative
			                      ? "setLocalRotation (CORRECT)"
			                      : (g_setWorldRotNative
				                         ? "setWorldRotation (DEGRADED -- will back-subtract parent chain)"
				                         : "NEITHER -- gkclip will not write bone rotations at all"));
	}
	g_runtimeReady.store(true, std::memory_order_release);
}
