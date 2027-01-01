#pragma once

// Included in GakuMotionPlugin.cpp after the scene-owner and stage adapters.
namespace FixedActorLighting
{
	using Type = GakuMotion::ExactMethodMetadata::Type;
	struct Color { float r, g, b, a; };
	using Angles = GakuMotion::Core::ActorLightingAngles;
	struct Sample {
		Color key, shade, fill, rim;
		Angles keyAngle, rimAngle;
		float rimPower;
	};
	inline Sample sampledLight{};
	inline uintptr_t sampledOwner{};
	inline int sampledScene{};
	inline bool appliedSampled{}, sampledPhotography{}, appliedPhotography{};
	struct Root {
		StageLoader::Handle handle{};
		void* Get() const { return handle ? SceneOwnerRuntime::handleTarget(handle) : nullptr; }
		bool Keep(void* object) {
			if (object) handle = StageLoader::newHandle(object, false);
			return Get() != nullptr;
		}
		void Reset() {
			if (handle) StageLoader::freeHandle(handle);
			handle = nullptr;
		}
		~Root() { Reset(); }
		Root() = default;
		Root(const Root&) = delete;
		Root& operator=(const Root&) = delete;
	};
	inline Root volumeObject, profileObject, parameterObject, volumeComponent;
	inline uint64_t appliedStyleRevision{};
	inline uintptr_t owner{};
	inline int scene{}, layer{-1};
	inline bool ready{};
	inline GakuMotion::Core::ActorLightingStrengths appliedStrengths;
	inline std::chrono::steady_clock::time_point nextCameraCheck{};
	inline void *actorClass{}, *volumeClass{}, *profileClass{}, *colorClass{}, *anglesClass{}, *cameraDataClass{};
	inline void* (*objectNew)(void*){};
	inline const void *ctor{}, *alive{}, *destroy{}, *addComponent{}, *getComponent{}, *setLayer{},
		*createProfile{}, *addParameter{}, *setProfile{}, *setGlobal{}, *getVolumeMask{}, *getCameraComponent{}, *getCameraTransform{}, *getManagedType{}, *getComponentCount{}, *getComponentAtIndex{};

	inline bool Call(const void* method, void* object, void** args = nullptr, void** result = nullptr)
	{
		if (!method || !g_faceRuntime.invoke) return false;
		void* exception = nullptr;
		void* value = g_faceRuntime.invoke(method, object, args, &exception);
		if (result) *result = value;
		return !exception;
	}
	inline bool Resolve()
	{
		if (ready) return cameraDataClass && getComponent && getVolumeMask;
		if (!StageLoader::metadata.byRef || !StageLoader::metadata.typeCode || !StageLoader::newHandle || !StageLoader::freeHandle ||
			!SceneOwnerRuntime::handleTarget || !StageLoader::stringNew || !StageLoader::setActive ||
			!g_safeBones.unbox || !g_faceRuntime.readField || !g_faceRuntime.writeField) return false;
		const auto unity = [](const char* name) { return FindClass("UnityEngine.CoreModule.dll", "UnityEngine", name); };
		const auto urp = [](const char* space, const char* name) { return FindClass("Unity.RenderPipelines.Universal.Runtime.dll", space, name); };
		const auto core = [](const char* name) { return FindClass("Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", name); };
		const auto find = [](void* klass, const char* name, bool stat, Type result, std::initializer_list<Type> args) {
			if (!klass) return static_cast<const void*>(nullptr);
			if ((result.code == 0x11 || result.code == 0x12) && !result.klass) return static_cast<const void*>(nullptr);
			for (auto type : args) if ((type.code == 0x11 || type.code == 0x12) && !type.klass) return static_cast<const void*>(nullptr);
			return StageLoader::metadata.Find(klass, name, stat, result, args);
		};
		void* typeClass = FindClass("mscorlib.dll", "System", "Type");
		getManagedType = find(typeClass, "GetType", true, {0x12, typeClass}, {{0x0e}, {0x02}});
		void* objectClass = unity("Object");
		void* scriptable = unity("ScriptableObject");
		void* maskClass = unity("LayerMask");
		cameraDataClass = urp("UnityEngine.Rendering.Universal", "UniversalAdditionalCameraData");
		actorClass = urp("VL.Rendering", "VLActorParameter");
		volumeClass = core("Volume"); profileClass = core("VolumeProfile");
		colorClass = unity("Color"); anglesClass = unity("Vector2");
		const auto layout = [](void* klass, size_t size) {
			uint32_t alignment{};
			return klass && StageLoader::valueSize && StageLoader::valueSize(klass, &alignment) == static_cast<int>(size) &&
				alignment == alignof(float);
		};
		if (!layout(colorClass, sizeof(Color)) || !layout(anglesClass, sizeof(Angles)) || !layout(maskClass, sizeof(uint32_t))) return false;
		ctor = find(StageLoader::goClass, ".ctor", false, {0x01}, {{0x0e}});
		alive = find(objectClass, "op_Implicit", true, {0x02}, {{0x12, objectClass}});
		destroy = find(objectClass, "Destroy", true, {0x01}, {{0x12, objectClass}});
		addComponent = find(StageLoader::goClass, "AddComponent", false, {0x12, StageLoader::componentClass}, {{0x12, typeClass}});
		getComponent = find(StageLoader::goClass, "GetComponent", false, {0x12, StageLoader::componentClass}, {{0x12, typeClass}});
		getCameraComponent = find(StageLoader::componentClass, "GetComponent", false,
			{0x12, StageLoader::componentClass}, {{0x12, typeClass}});
		getCameraTransform = find(StageLoader::componentClass, "get_transform", false,
			{0x12, StageLoader::transformClass}, {});
		getComponentCount = find(StageLoader::goClass, "GetComponentCount", false, {0x08}, {});
		getComponentAtIndex = find(StageLoader::goClass, "GetComponentAtIndex", false,
			{0x12, StageLoader::componentClass}, {{0x08}});
		setLayer = find(StageLoader::goClass, "set_layer", false, {0x01}, {{0x08}});
		createProfile = find(scriptable, "CreateInstance", true, {0x12, scriptable}, {{0x12, typeClass}});
		addParameter = find(profileClass, "Add", false, {0x12, core("VolumeComponent")}, {{0x12, typeClass}, {0x02}});
		setProfile = find(volumeClass, "set_profile", false, {0x01}, {{0x12, profileClass}});
		setGlobal = find(volumeClass, "set_isGlobal", false, {0x01}, {{0x02}});
		getVolumeMask = find(cameraDataClass, "get_volumeLayerMask", false, {0x11, maskClass}, {});
		objectNew = reinterpret_cast<decltype(objectNew)>(GetProcAddress(g_gameAssembly, "il2cpp_object_new"));
		ready = cameraDataClass && actorClass && volumeClass && profileClass && ctor && alive && destroy && addComponent && getComponent && setLayer &&
			createProfile && addParameter && setProfile && setGlobal && getVolumeMask && objectNew &&
			StageLoader::cameraMain && StageLoader::componentGo && getManagedType;
		return ready;
	}
	inline constexpr char cameraVolumeType[] =
		"UnityEngine.Rendering.Universal.UniversalAdditionalCameraData, Unity.RenderPipelines.Universal.Runtime";
	inline constexpr char actorParameterType[] = "VL.Rendering.VLActorParameter, Unity.RenderPipelines.Universal.Runtime";
	inline constexpr char volumeProfileType[] = "UnityEngine.Rendering.VolumeProfile, Unity.RenderPipelines.Core.Runtime";
	inline constexpr char volumeComponentType[] = "UnityEngine.Rendering.Volume, Unity.RenderPipelines.Core.Runtime";

	inline bool KeepManagedType(Root& type, const char* qualifiedName, std::string_view& failure)
	{
		if (!getManagedType) {
			failure = "resolve System.Type.GetType";
			return false;
		}
		Root name;
		void* text = StageLoader::stringNew(qualifiedName);
		if (!text || !name.Keep(text)) {
			failure = "create or retain managed type name";
			return false;
		}
		bool throwOnError = false;
		void* args[]{name.Get(), &throwOnError};
		void* result = nullptr;
		if (!Call(getManagedType, nullptr, args, &result)) {
			failure = "System.Type.GetType threw";
			return false;
		}
		if (!result) {
			failure = "System.Type.GetType returned null";
			return false;
		}
		if (!type.Keep(result)) {
			failure = "retain returned managed type";
			return false;
		}
		return true;
	}
	inline bool KeepManagedType(Root& type, const char* qualifiedName)
	{
		std::string_view failure;
		if (KeepManagedType(type, qualifiedName, failure)) return true;
		static std::string_view reportedType, reportedFailure;
		if (reportedType != qualifiedName || reportedFailure != failure) {
			GakuMotion::host::Warn("[GakuMotion][ActorLighting] type=%s step=%.*s failed",
				qualifiedName, static_cast<int>(failure.size()), failure.data());
			reportedType = qualifiedName;
			reportedFailure = failure;
		}
		return false;
	}
	inline bool Destroy(Root& root, bool deactivate = false)
	{
		if (!root.handle) return true;
		void* object = root.Get();
		void* args[]{object};
		void* boxed = nullptr;
		if (!object || !Call(alive, nullptr, args, &boxed) || !boxed || !g_safeBones.unbox(boxed)) return false;
		if (*static_cast<bool*>(g_safeBones.unbox(boxed))) {
			bool off = false;
			void* offArgs[]{&off};
			if (deactivate && !Call(StageLoader::setActive, object, offArgs)) return false;
			if (!Call(destroy, nullptr, args)) return false;
		}
		root.Reset();
		return true;
	}
	inline bool Release()
	{
		if ((volumeObject.handle || profileObject.handle || parameterObject.handle) && !ProtectionOnUnityThread()) return false;
		if (!Destroy(volumeObject, true)) return false;
		volumeComponent.Reset();
		const bool parameter = Destroy(parameterObject);
		const bool profile = Destroy(profileObject);
		if (!parameter || !profile) return false;
		owner = 0; scene = 0; layer = -1; nextCameraCheck = {};
		return true;
	}
	inline void* CameraVolumeData(void* camera, std::string_view& failure)
	{
		if (!camera || !CameraBridge::IsAlive(camera)) {
			failure = "locate active camera";
			return nullptr;
		}
		Root goRoot;
		void* go = StageLoader::Invoke(StageLoader::componentGo, camera);
		if (goRoot.Keep(go)) go = goRoot.Get();
		else go = nullptr;

		// Check the attachment by its resolved native class without converting that class to System.Type.
		static bool reportedTypeProbe = false;
		if (!reportedTypeProbe) {
			reportedTypeProbe = true;
			Root probe;
			if (KeepManagedType(probe, cameraVolumeType))
				GakuMotion::host::Info("[GakuMotion][ActorLighting] named camera type returned and retained");
		}
		if (go && g_faceRuntime.objectClass && getComponentCount && getComponentAtIndex) {
			const int count = StageLoader::ReadInt(getComponentCount, go);
			for (int index = 0; index < count; ++index) {
				void* args[]{&index};
				void* data = StageLoader::Invoke(getComponentAtIndex, go, args);
				if (data && g_faceRuntime.objectClass(data) == cameraDataClass) return data;
			}
		}
		Root type;
		if (!KeepManagedType(type, cameraVolumeType, failure)) return nullptr;
		void* args[]{type.Get()};
		if (auto* data = StageLoader::Invoke(getCameraComponent, camera, args)) return data;
		go = goRoot.Get();
		if (!go) {
			failure = "direct camera volume lookup failed and camera GameObject unavailable";
			return nullptr;
		}
		void* data = StageLoader::Invoke(getComponent, go, args);
		if (!data) failure = "find camera volume component on camera and GameObject";
		return data;
	}
	inline int CameraLayer(void* camera, std::string_view* failure = nullptr)
	{
		const auto reject = [&](std::string_view reason) {
			if (failure) *failure = reason;
			return -1;
		};
		std::string_view lookupFailure;
		void* data = CameraVolumeData(camera, lookupFailure);
		if (!data) return reject(lookupFailure);
		void* boxed = StageLoader::Invoke(getVolumeMask, data);
		const auto* mask = boxed ? static_cast<const uint32_t*>(g_safeBones.unbox(boxed)) : nullptr;
		if (!mask) return reject("read camera volume mask");
		if (!*mask) return reject("camera volume mask is empty");
		for (int bit = 0; bit < 32; ++bit) if ((*mask & (uint32_t{1} << bit)) != 0) return bit;
		return -1;
	}
	inline int CameraLayer()
	{
		return CameraLayer(StageLoader::Invoke(StageLoader::cameraMain));
	}
	inline bool Write(void* object, const char* name, Type type, const void* value)
	{
		void* field = object ? g_faceRuntime.InstanceField(object, name, type.code) : nullptr;
		if (!field || !StageLoader::metadata.Matches(g_faceRuntime.fieldType(field), type)) return false;
		g_faceRuntime.writeField(object, field, const_cast<void*>(value));
		return true;
	}
	inline void* FindParameter(void* actor, const char* name)
	{
		if (!actor) return nullptr;
		void* field = g_faceRuntime.InstanceField(actor, name, 0x12);
		if (!field) field = g_faceRuntime.InstanceField(actor, name, 0x15);
		if (!field) return nullptr;
		void* parameter = nullptr;
		g_faceRuntime.readField(actor, field, &parameter);
		return parameter;
	}
	inline bool Parameter(const char* name, Type type, const void* value)
	{
		Root root;
		const bool overrideState = true;
		return root.Keep(FindParameter(parameterObject.Get(), name)) && Write(root.Get(), "m_Value", type, value) &&
			Write(root.Get(), "m_OverrideState", {0x02}, &overrideState);
	}
	template<class T>
	inline bool ReadParameter(void* actor, const char* name, Type type, T& value)
	{
		Root parameter;
		if (!parameter.Keep(FindParameter(actor, name))) return false;
		void* field = g_faceRuntime.InstanceField(parameter.Get(), "m_Value", type.code);
		if (!field || !StageLoader::metadata.Matches(g_faceRuntime.fieldType(field), type)) return false;
		g_faceRuntime.readField(parameter.Get(), field, &value);
		return true;
	}
	inline float Strength(Color value)
	{
		return (std::max)({std::fabs(value.r), std::fabs(value.g), std::fabs(value.b)});
	}
	inline bool ReadNativeSample(Sample& sample, void* sourceCamera = nullptr)
	{
		if (!Resolve()) return false;
		const auto rendering = [](const char* name) {
			return FindClass("Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", name);
		};
		auto& m = StageLoader::metadata;
		void* managerClass = rendering("VolumeManager");
		void* stackClass = rendering("VolumeStack");
		void* componentClass = rendering("VolumeComponent");
		void* typeClass = FindClass("mscorlib.dll", "System", "Type");
		void* maskClass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "LayerMask");
		void* transformClass = StageLoader::transformClass;
		if (!managerClass || !stackClass || !componentClass || !typeClass || !maskClass || !transformClass) return false;
		const auto instance = m.Find(managerClass, "get_instance", true, {0x12, managerClass}, {});
		const auto create = m.Find(managerClass, "CreateStack", false, {0x12, stackClass}, {});
		const auto dispose = m.Find(managerClass, "DestroyStack", false, {0x01}, {{0x12, stackClass}});
		const auto update = m.Find(managerClass, "Update", false, {0x01},
			{{0x12, stackClass}, {0x12, transformClass}, {0x11, maskClass}});
		const auto getActor = m.Find(stackClass, "GetComponent", false, {0x12, componentClass}, {{0x12, typeClass}});
		const auto getTrigger = m.Find(cameraDataClass, "get_volumeTrigger", false, {0x12, transformClass}, {});
		if (!instance || !create || !dispose || !update || !getActor || !getTrigger) return false;
		Root data, trigger, manager, stack, actorType, actor;
		void* camera = sourceCamera ? sourceCamera : StageLoader::Invoke(StageLoader::cameraMain);
		std::string_view lookupFailure;
		if (!data.Keep(CameraVolumeData(camera, lookupFailure))) return false;
		void* boxed = StageLoader::Invoke(getVolumeMask, data.Get());
		const auto* maskBits = boxed ? static_cast<const uint32_t*>(g_safeBones.unbox(boxed)) : nullptr;
		if (!maskBits || !*maskBits) return false;
		uint32_t mask = *maskBits;
		void* customTrigger = nullptr;
		if (!Call(getTrigger, data.Get(), nullptr, &customTrigger)) return false;
		if (!customTrigger) customTrigger = StageLoader::Invoke(getCameraTransform, camera);
		if (!customTrigger) {
			void* go = StageLoader::Invoke(StageLoader::componentGo, camera);
			if (go) customTrigger = StageLoader::Invoke(StageLoader::goTransform, go);
		}
		if (!trigger.Keep(customTrigger) ||
			!manager.Keep(StageLoader::Invoke(instance)) || !KeepManagedType(actorType, actorParameterType)) return false;
		// Use an independent stack in this tick and exclude only our owned Volume.
		void* own = volumeObject.Get();
		bool disabled = false, enabled = true;
		void* disableArgs[]{&disabled};
		void* enableArgs[]{&enabled};
		if (own && !Call(StageLoader::setActive, own, disableArgs)) return false;
		const bool created = stack.Keep(StageLoader::Invoke(create, manager.Get()));
		void* updateArgs[]{stack.Get(), trigger.Get(), &mask};
		void* actorArgs[]{actorType.Get()};
		const bool read = created && Call(update, manager.Get(), updateArgs) &&
			actor.Keep(StageLoader::Invoke(getActor, stack.Get(), actorArgs)) &&
			ReadParameter(actor.Get(), "lightColor", {0x11, colorClass}, sample.key) &&
			ReadParameter(actor.Get(), "shadeColorMultiply", {0x11, colorClass}, sample.shade) &&
			ReadParameter(actor.Get(), "shadeColorAdditive", {0x11, colorClass}, sample.fill) &&
			ReadParameter(actor.Get(), "rimColor", {0x11, colorClass}, sample.rim) &&
			ReadParameter(actor.Get(), "mainLightAngle", {0x11, anglesClass}, sample.keyAngle) &&
			ReadParameter(actor.Get(), "rimAngle", {0x11, anglesClass}, sample.rimAngle) &&
			ReadParameter(actor.Get(), "rimPower", {0x0c}, sample.rimPower);
		void* disposeArgs[]{stack.Get()};
		const bool disposed = !created || Call(dispose, manager.Get(), disposeArgs);
		const bool restored = !own || Call(StageLoader::setActive, own, enableArgs);
		if (!restored) Release();
		const auto finiteColor = [](Color c) {
			return std::isfinite(c.r) && std::isfinite(c.g) && std::isfinite(c.b) && std::isfinite(c.a);
		};
		return read && disposed && restored && finiteColor(sample.key) && finiteColor(sample.shade) &&
			finiteColor(sample.fill) && finiteColor(sample.rim) && std::isfinite(sample.keyAngle.x) &&
			std::isfinite(sample.keyAngle.y) && std::isfinite(sample.rimAngle.x) &&
			std::isfinite(sample.rimAngle.y) && std::isfinite(sample.rimPower);
	}
	inline bool ApplyStrengths(const GakuMotion::Core& core)
	{
		const auto& strengths = core.actorLightingStrengths;
		const auto& style = core.actorLightingStyle;
		const bool sampled = core.actorLightingSampled;
		const auto tint = [](GakuMotion::Vector3 color, float strength, float alpha) {
			return Color{color.x * strength, color.y * strength, color.z * strength, alpha};
		};
		const Color key = tint(style.colors[0], strengths.key, sampled ? sampledLight.key.a : 1.f);
		const Color shade = sampled ? sampledLight.shade : Color{strengths.key, strengths.key, strengths.key, 1.f};
		const Color fill = tint(style.colors[1], strengths.fill, sampled ? sampledLight.fill.a : 1.f);
		const Color rim = tint(style.colors[2], strengths.rim, sampled ? sampledLight.rim.a : 1.f);
		const Angles keyAngle = style.keyAngle;
		const Angles rimAngle = style.rimAngle;
		const float rimPower = sampled ? sampledLight.rimPower : 8.f;
		if (!Parameter("lightColor", {0x11, colorClass}, &key) ||
			!Parameter("shadeColorMultiply", {0x11, colorClass}, &shade) ||
			!Parameter("shadeColorAdditive", {0x11, colorClass}, &fill) ||
			!Parameter("rimColor", {0x11, colorClass}, &rim) ||
			!Parameter("mainLightAngle", {0x11, anglesClass}, &keyAngle) ||
			!Parameter("rimAngle", {0x11, anglesClass}, &rimAngle) ||
			!Parameter("rimPower", {0x0c}, &rimPower)) return false;
		appliedStrengths = strengths;
		appliedStyleRevision = core.actorLightingStyleRevision;
		appliedSampled = sampled;
		return true;
	}
	inline bool Create(int targetLayer, const GakuMotion::Core& core, bool ambientOnly = false)
	{
		Root name, profileType, parameterType, volumeType;
		if (!name.Keep(StageLoader::stringNew("GakuMotion Fixed Actor Lighting")) ||
			!KeepManagedType(profileType, volumeProfileType) || !KeepManagedType(parameterType, actorParameterType) ||
			!KeepManagedType(volumeType, volumeComponentType)) return false;
		void* args[]{name.Get()};
		if (!volumeObject.Keep(objectNew(StageLoader::goClass)) || !Call(ctor, volumeObject.Get(), args)) return false;
		bool active = false;
		void* activeArgs[]{&active};
		void* layerArgs[]{&targetLayer};
		if (!Call(StageLoader::setActive, volumeObject.Get(), activeArgs) || !Call(setLayer, volumeObject.Get(), layerArgs)) return false;
		void* profileArgs[]{profileType.Get()};
		void* profile = nullptr;
		if (!Call(createProfile, nullptr, profileArgs, &profile) || !profileObject.Keep(profile)) return false;
		bool overrideAll = false;
		void* addArgs[]{parameterType.Get(), &overrideAll};
		void* parameter = nullptr;
		if (!Call(addParameter, profileObject.Get(), addArgs, &parameter) || !parameterObject.Keep(parameter)) return false;
		const float noStageAdditive = 0.f;
		if (!ambientOnly && (!ApplyStrengths(core) ||
			!Parameter("additiveLightScale", {0x0c}, &noStageAdditive))) return false;
		void* volumeArgs[]{volumeType.Get()};
		if (!volumeComponent.Keep(StageLoader::Invoke(addComponent, volumeObject.Get(), volumeArgs))) return false;
		bool global = true;
		float weight = ambientOnly ? 1.f : core.actorLightingStyle.weight, priority = 10000.f;
		void* globalArgs[]{&global};
		void* sharedArgs[]{profileObject.Get()};
		if (!Call(setGlobal, volumeComponent.Get(), globalArgs) || !Call(setProfile, volumeComponent.Get(), sharedArgs) ||
			!Write(volumeComponent.Get(), "weight", {0x0c}, &weight) || !Write(volumeComponent.Get(), "priority", {0x0c}, &priority)) return false;
		active = true;
		return Call(StageLoader::setActive, volumeObject.Get(), activeArgs);
	}
	inline void Tick(GakuMotion::Core& core)
	{
		if (!ProtectionOnUnityThread()) return;
        const bool photography = g_sceneOwner.role == GakuMotion::injection::OwnerRole::Photography;
        const auto currentOwner = g_sceneOwner.presenterIdentity;
        const int currentScene = g_sceneOwner.sceneHandle;
        const bool eligible = g_sceneOwner.Valid() && g_activeSceneVerified && core.InjectionAllowed() &&
            g_sceneOwner.role != GakuMotion::injection::OwnerRole::OutGame &&
            core.injectionPolicy.Read().captureDepth==0 && !core.captureSuspended;
        auto& enabled = core.fixedActorLighting;
        const bool ownerChanged = owner && (owner!=currentOwner || scene!=currentScene || appliedPhotography!=photography);
        if (!eligible || ownerChanged) enabled=false;
        DWORD pid{};
        GetWindowThreadProcessId(GetForegroundWindow(),&pid);
        static bool held{};
        const bool down=pid==GetCurrentProcessId() && (GetAsyncKeyState(VK_CONTROL)&0x8000) &&
            (GetAsyncKeyState(VK_MENU)&0x8000) && (GetAsyncKeyState('L')&0x8000);
        if (down && !held && eligible && !ownerChanged)
        {
            if (enabled) enabled=false;
            else if (GetAsyncKeyState(VK_SHIFT)&0x8000)
            {
                if (const auto* entry=core.sceneActorRegistry.Find(core.player.controller.targetActor))
                {
                    core.actorLightingSampleActor=entry->token;
                    core.actorLightingSampleOwner=currentOwner;
                }
            }
            else
            {
                core.actorLightingSampled=false;
                core.actorLightingStrengths={};
                core.actorLightingStyle={};
                ++core.actorLightingStyleRevision;
                enabled=true;
            }
        }
        held=down;
        if (ownerChanged && !Release()) {
            core.fixedActorLightingNotice = "角色光照覆盖清理失败，正在重试";
            return;
        }
        if (core.actorLightingSampled && (sampledOwner != currentOwner || sampledScene != currentScene ||
            sampledPhotography != photography)) {
			core.actorLightingSampled = false;
			core.actorLightingStrengths = {};
			core.actorLightingStyle = {};
			++core.actorLightingStyleRevision;
		}
		if (const auto requestedActor = core.actorLightingSampleActor) {
			core.actorLightingSampleActor = 0;
			const auto* selected = core.sceneActorRegistry.Find(core.player.controller.targetActor);
			Sample next{};
			if (eligible && currentOwner == core.actorLightingSampleOwner && selected &&
				selected->token == requestedActor && ReadNativeSample(next)) {
				sampledLight = next;
				sampledOwner = currentOwner; sampledScene = currentScene; sampledPhotography = photography;
				core.actorLightingStrengths = {Strength(next.key), Strength(next.fill), Strength(next.rim)};
				const auto rgb = [](Color color, float strength) {
					if (!strength) return GakuMotion::Vector3{1,1,1};
					return GakuMotion::Vector3{color.r / strength, color.g / strength, color.b / strength};
				};
				auto& style = core.actorLightingStyle;
				style.colors[0] = rgb(next.key, core.actorLightingStrengths.key);
				style.colors[1] = rgb(next.fill, core.actorLightingStrengths.fill);
				style.colors[2] = rgb(next.rim, core.actorLightingStrengths.rim);
				style.weight = 1.f;
				++core.actorLightingStyleRevision;
				style.keyAngle = next.keyAngle;
				style.rimAngle = next.rimAngle;
				core.actorLightingSampled = true;
				appliedSampled = false;
				enabled = true;
                core.fixedActorLightingNotice = "已读取当前场景的角色光照";
			} else core.fixedActorLightingNotice = "读取原生角色光照失败";
		}
		if (!eligible || !enabled) {
			if (!Release()) core.fixedActorLightingNotice = "角色光照覆盖清理失败，正在重试";
			return;
		}
		if (volumeObject.handle && (core.actorLightingStrengths != appliedStrengths || core.actorLightingSampled != appliedSampled ||
			core.actorLightingStyleRevision != appliedStyleRevision) &&
			(!ApplyStrengths(core) || !Write(volumeComponent.Get(), "weight", {0x0c}, &core.actorLightingStyle.weight))) {
			enabled = false;
			core.fixedActorLightingNotice = Release() ? "无法更新角色光照，已恢复原打光" : "角色光照覆盖清理失败，正在重试";
			return;
		}
		const auto now = std::chrono::steady_clock::now();
		if (volumeObject.handle && now < nextCameraCheck) return;
		const int targetLayer = Resolve() ? CameraLayer() : -1;
		if (volumeObject.handle && owner == currentOwner && layer == targetLayer) {
			nextCameraCheck = now + std::chrono::milliseconds(500);
			return;
		}
		if (!Release() || targetLayer < 0 || !Create(targetLayer, core)) {
			enabled = false;
			core.fixedActorLightingNotice = Release() ? "当前场景的角色光照接口不可用" : "角色光照覆盖清理失败，正在重试";
			return;
		}
		owner = currentOwner; scene = currentScene; layer = targetLayer; appliedPhotography = photography;
		nextCameraCheck = now + std::chrono::milliseconds(500);
	}
}
