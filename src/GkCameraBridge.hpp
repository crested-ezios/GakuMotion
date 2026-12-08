#pragma once
#include "GkLog.hpp"

#include "minhook/include/MinHook.h"
#include "GakuLocalifyCameraWrite.h"
#include "GakuVrifyCameraBegin.h"

// Included inside the plugin's anonymous namespace, after IL2CPP resolution helpers.
// No game ABI offsets are used. All methods/icalls are resolved on Unity's thread.
namespace CameraBridge
{
	using ResolveIcall = void* (*)(const char*);
	using GetMain = void* (*)(void*);
	using Alive = bool (*)(void*, void*);
	using SetPosition = void (*)(void*, UnityVector3*);
	using SetRotation = void (*)(void*, UnityQuaternion*);
	using SetPose = void (*)(void*, UnityVector3*, UnityQuaternion*);
	using InversePoint = void (*)(void*, UnityVector3*, UnityVector3*);
	using GetFloat = float (*)(void*);
	using SetFloat = void (*)(void*, float);
	using GetBool = bool (*)(void*);
	using SetBool = void (*)(void*, bool);
	using Render = void (*)(void*, void*, void*);
	using MethodParam = void* (*)(const void*, uint32_t);

	inline GetMain getMain = nullptr;
	inline Alive alive = nullptr;
	inline InversePoint inversePoint = nullptr;
	inline SetPosition worldPosition = nullptr, localPosition = nullptr;
	inline SetRotation worldRotation = nullptr, localRotation = nullptr;
	inline SetPose worldPose = nullptr, localPose = nullptr;
	inline GetFloat getFov = nullptr, getSize = nullptr;
	inline SetFloat setFov = nullptr, setSize = nullptr;
	inline GetBool getOrthographic = nullptr;
	inline SetBool setOrthographic = nullptr;
	inline Render render = nullptr, managerRender = nullptr;
	inline void (*projectionBegin)(void*) = nullptr;
	inline void (*stageLightingCamera)(void*) = nullptr;
	inline void (*secondaryPoseBegin)(void*) = nullptr;
	inline std::vector<void*> installed;
	inline thread_local bool writing = false;
	inline bool ready = false;
	inline bool authorityMode = false;
	inline GakuVrifyCameraBeginService sharedBegin{};
	inline std::atomic<bool> sharedBeginEnabled{false};
	inline bool sharedBeginSubscribed = false;
	inline std::atomic<DWORD> unityThreadId{0};
	inline bool nativeSelf = false;
	inline void* cachedPtrField = nullptr;
	inline void* ownedNativeCamera = nullptr;
	inline void* ownedNativeTransform = nullptr;
	inline GakuLocalifyCameraWriteService sharedWrites{};
	inline bool sharedWritesSubscribed = false;
	inline void* sharedWriteTargets[GAKULOCALIFY_CAMERA_WRITE_COUNT]{};
	inline std::atomic<bool> sharedWritesEnabled{false};

	// Cinemachine virtual camera & brain reflection
	inline void* brainKlass = nullptr;
	inline void* brainTypeObj = nullptr;
	inline void* brainGetActiveVcamMethod = nullptr;
	inline void* brainCurrentStateField = nullptr;
	inline int brainCurrentStateOffset = -1;

	inline void* vcamKlass = nullptr;
	inline void* vcamTypeObj = nullptr;
	inline void* vcamLensField = nullptr;
	inline int vcamLensOffset = -1;
	inline void* vcamStateField = nullptr;
	inline int vcamStateOffset = -1;

	inline void* lensSettingsKlass = nullptr;
	inline void* lensFovField = nullptr;
	inline int lensFovOffset = -1;
	inline int unboxedLensFovOffset = 0;

	inline void* cameraStateKlass = nullptr;
	inline void* cameraStateLensField = nullptr;
	inline int cameraStateLensOffset = -1;
	inline int unboxedCameraStateLensOffset = 0;

	// Photography Focus & DoF reflection
	inline void* actCtrlKlass = nullptr;
	inline void* actCtrlTypeObj = nullptr;
	inline void* actCtrlModelField = nullptr;
	inline int actCtrlModelOffset = -1;
	inline void* modelKlass = nullptr;
	inline const void* modelSetFocalPointMethod = nullptr;
	inline void* trackedActCtrl = nullptr;
	inline void* trackedModel = nullptr;

	inline void* findObjectOfTypeMethod = nullptr;
	inline void* findObjectsOfTypeMethod = nullptr;
	using Il2CppArrayLengthFn = uintptr_t (*)(void*);
	inline Il2CppArrayLengthFn il2cppArrayLength = nullptr;

	struct TrackedVcam
	{
		void* vcamPtr{nullptr};
		float originalFov{0.0f};
		bool originalFovSaved{false};
		float originalStateFov{0.0f};
		bool originalStateFovSaved{false}, lensModified{false}, stateModified{false};
	};
	inline std::vector<TrackedVcam> trackedVcams;
	struct TrackedBrain { void* object{}; float fov{}; bool saved{}, modified{}; };
	inline std::vector<TrackedBrain> trackedBrains;
	inline const void* modelGetFocalPointMethod = nullptr;
	inline void* focalOwner = nullptr;
	inline void* focalModel = nullptr;
	inline float originalFocalPoint = 0.0f;
	inline bool originalFocalPointSaved = false, focalPointModified = false;
	inline bool OnUnityThread();
	inline bool liveDofMetadataReported = false;
	// Enumerate metadata only; a candidate class does not imply an active wind
	// or physics instance. Limit output and never invoke candidate methods.
	inline void ReportLivePhysicsMetadata()
	{
		using Assemblies = const void** (*)(void*, size_t*);
		using ImageCount = size_t (*)(void*);
		using ImageClass = void* (*)(void*, size_t);
		using ClassText = const char* (*)(void*);
		using ImageName = const char* (*)(void*);
		if (!OnUnityThread() || !g_gameAssembly || !g_hostContext.logInfo) return;
		auto assemblies = reinterpret_cast<Assemblies>(GetProcAddress(g_gameAssembly, "il2cpp_domain_get_assemblies"));
		auto countClasses = reinterpret_cast<ImageCount>(GetProcAddress(g_gameAssembly, "il2cpp_image_get_class_count"));
		auto getClass = reinterpret_cast<ImageClass>(GetProcAddress(g_gameAssembly, "il2cpp_image_get_class"));
		auto className = reinterpret_cast<ClassText>(GetProcAddress(g_gameAssembly, "il2cpp_class_get_name"));
		auto classNamespace = reinterpret_cast<ClassText>(GetProcAddress(g_gameAssembly, "il2cpp_class_get_namespace"));
		auto imageName = reinterpret_cast<ImageName>(GetProcAddress(g_gameAssembly, "il2cpp_image_get_name"));
		if (!assemblies || !countClasses || !getClass || !className || !classNamespace || !il2cpp_domain_get || !il2cpp_assembly_get_image)
		{ g_hostContext.logInfo("[GakuMotion][LivePhysicsMetadata] exports unavailable"); return; }
		size_t count = 0, scanned = 0, matched = 0;
		const void** list = assemblies(il2cpp_domain_get(), &count);
		if (!list || count > 2048) return;
		const auto api = GroundShadowProbeBootstrap::Resolve(g_gameAssembly);
		for (size_t i = 0; i < count && scanned < 300000 && matched < 40; ++i)
		{
			void* image = list[i] ? il2cpp_assembly_get_image(const_cast<void*>(list[i])) : nullptr;
			if (!image) continue;
			const size_t classes = (std::min)(countClasses(image), size_t{300000} - scanned);
			for (size_t j = 0; j < classes && matched < 40; ++j, ++scanned)
			{
				void* klass = getClass(image, j);
				const char* name = klass ? className(klass) : nullptr;
				if (!name) continue;
				std::string lower(name);
				std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				// "window" contains "wind" but is unrelated to wind fields.
				if (lower.find("window") != std::string::npos) continue;
				if (lower.find("wind") == std::string::npos && lower.find("swing") == std::string::npos &&
				    lower.find("springbone") == std::string::npos && lower.find("dynamicbone") == std::string::npos &&
				    lower.find("externalforce") == std::string::npos && lower.find("cloth") == std::string::npos) continue;
				const char* ns = classNamespace(klass);
				const char* img = imageName ? imageName(image) : nullptr;
				g_hostContext.logInfo("[GakuMotion][LivePhysicsMetadata] type=%s.%s image=%s fields=%s",
				                     ns ? ns : "", name, img ? img : "unknown", BodyShadowBootstrap::AllFields(g_gameAssembly, api, klass).c_str());
				++matched;
			}
		}
		g_hostContext.logInfo("[GakuMotion][LivePhysicsMetadata] metadata_only=1 scanned=%zu matches=%zu limit=40", scanned, matched);
	}
	inline void* FindLoadedDofClass(const char* namespaze, const char* name, std::string& imageName)
	{
		using Assemblies = const void** (*)(void*, size_t*);
		using ImageName = const char* (*)(void*);
		const auto assemblies = reinterpret_cast<Assemblies>(GetProcAddress(g_gameAssembly, "il2cpp_domain_get_assemblies"));
		const auto getImageName = reinterpret_cast<ImageName>(GetProcAddress(g_gameAssembly, "il2cpp_image_get_name"));
		if (!assemblies || !il2cpp_domain_get || !il2cpp_assembly_get_image || !il2cpp_class_from_name) return nullptr;
		void* domain = il2cpp_domain_get();
		size_t count = 0;
		const void** list = domain ? assemblies(domain, &count) : nullptr;
		if (!list || count > 2048) return nullptr;
		for (size_t i = 0; i < count; ++i)
		{
			void* image = list[i] ? il2cpp_assembly_get_image(const_cast<void*>(list[i])) : nullptr;
			void* klass = image ? il2cpp_class_from_name(image, namespaze, name) : nullptr;
			if (!klass) continue;
			const char* value = getImageName ? getImageName(image) : nullptr;
			imageName = value ? value : "unknown";
			return klass;
		}
		return nullptr;
	}

	// Read-only metadata probe: identify the Live volume API before attempting
	// any focus mutation. The logged classes are candidates, not proof that a
	// particular loaded object is the active blended volume.
	inline void ReportLiveDofMetadata()
	{
		if (liveDofMetadataReported || !OnUnityThread() || !g_gameAssembly || !g_hostContext.logInfo) return;
		liveDofMetadataReported = true;
		const auto api = GroundShadowProbeBootstrap::Resolve(g_gameAssembly);
		struct Candidate { const char* assembly; const char* nameSpace; const char* name; };
		const Candidate candidates[] = {
			{"vl-unity.Runtime.dll", "VL.Rendering", "VLDOF"},
			{"vl-unity.Runtime.dll", "VL.Rendering", "DepthOfFieldData"},
			{"Unity.RenderPipelines.Universal.Runtime.dll", "UnityEngine.Rendering.Universal", "UniversalAdditionalCameraData"},
			{"Unity.RenderPipelines.Universal.Runtime.dll", "VL.Rendering.Internal", "VLPostProcessPass"},
			{"Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", "VolumeManager"},
			{"Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", "VolumeStack"},
			{"Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", "FloatParameter"},
			{"Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", "ClampedFloatParameter"}
		};
		for (const auto& candidate : candidates)
		{
			std::string imageName = candidate.assembly;
			void* klass = FindClass(candidate.assembly, candidate.nameSpace, candidate.name);
			if (!klass) klass = FindLoadedDofClass(candidate.nameSpace, candidate.name, imageName);
			const std::string fields = BodyShadowBootstrap::AllFields(g_gameAssembly, api, klass);
			g_hostContext.logInfo("[GakuMotion][LiveDoFProbe] type=%s.%s image=%s fields=%s", candidate.nameSpace, candidate.name, imageName.c_str(), fields.c_str());
			if (klass && std::strcmp(candidate.name, "VLPostProcessPass") == 0)
			{
				using NextField = void* (*)(void*, void**);
				using FieldName = const char* (*)(void*);
				auto next = reinterpret_cast<NextField>(GetProcAddress(g_gameAssembly, "il2cpp_class_get_fields"));
				auto nameOf = reinterpret_cast<FieldName>(GetProcAddress(g_gameAssembly, "il2cpp_field_get_name"));
				void* owner = klass;
				for (unsigned depth = 0; owner && next && nameOf && depth < 6; ++depth)
				{
					void* iter = nullptr;
					for (unsigned i = 0; i < 128; ++i)
					{
						void* field = next(owner, &iter); if (!field) break;
						const char* fieldName = nameOf(field); if (!fieldName) continue;
						std::string lower(fieldName);
						std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
						if (lower.find("dof") == std::string::npos && lower.find("focus") == std::string::npos &&
						    lower.find("volume") == std::string::npos && lower.find("depth") == std::string::npos) continue;
						const auto fieldInfo = GroundShadowProbeBootstrap::Field(api, owner, fieldName);
						g_hostContext.logInfo("[GakuMotion][LiveDoFRenderField] depth=%u field=%s", depth, fieldInfo.c_str());
					}
					owner = g_faceRuntime.parentClass ? g_faceRuntime.parentClass(owner) : nullptr;
				}
			}
			if (!klass || !api.method.methods || !api.method.name || !api.method.count) continue;
			void* iterator = nullptr;
			for (unsigned i = 0; i < 96; ++i)
			{
				const void* method = api.method.methods(klass, &iterator);
				if (!method) break;
				const char* name = api.method.name(method);
				if (name) g_hostContext.logInfo("[GakuMotion][LiveDoFProbe] type=%s.%s method=%s argc=%u",
					candidate.nameSpace, candidate.name, name, api.method.count(method));
			}
		}
	}

	// Observe only the currently blended volume; never write focus from this probe.
	inline void ReportLiveDofValue()
	{
		if (!OnUnityThread() || !g_hostContext.logInfo || !g_faceRuntime.invoke || !g_faceRuntime.readField ||
		    !il2cpp_class_get_type || !il2cpp_type_get_object || !g_safeBones.unbox) return;
		const auto api = GroundShadowProbeBootstrap::Resolve(g_gameAssembly);
		void* managerClass = FindClass("Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", "VolumeManager");
		void* stackClass = FindClass("Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", "VolumeStack");
		void* componentClass = FindClass("Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", "VolumeComponent");
		void* typeClass = FindClass("mscorlib.dll", "System", "Type");
		std::string image;
		void* dofClass = FindLoadedDofClass("VL.Rendering", "VLDOF", image);
		void* minFloatClass = FindClass("Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", "MinFloatParameter");
		const auto instance = api.method.Find(managerClass, "get_instance", true, {0x12, managerClass}, {});
		const auto stack = api.method.Find(managerClass, "get_stack", false, {0x12, stackClass}, {});
		const auto component = api.method.Find(stackClass, "GetComponent", false, {0x12, componentClass}, {{0x12, typeClass}});
		const auto getter = api.method.Find(minFloatClass, "get_value", false, {0x0c}, {});
		void* focalField = dofClass && api.field ? api.field(dofClass, "focalPoint") : nullptr;
		if (!instance || !stack || !component || !getter || !focalField || !api.fieldType || !api.method.classFromType ||
		    api.method.classFromType(api.fieldType(focalField)) != minFloatClass)
		{ g_hostContext.logInfo("[GakuMotion][LiveDoFValue] metadata unavailable; no focus changed"); return; }
		void* ex = nullptr;
		void* manager = g_faceRuntime.invoke(instance, nullptr, nullptr, &ex);
		void* stackObject = manager && !ex ? g_faceRuntime.invoke(stack, manager, nullptr, &ex) : nullptr;
		void* classType = il2cpp_class_get_type(dofClass);
		void* type = classType ? il2cpp_type_get_object(classType) : nullptr;
		void* args[] = {type};
		void* volume = stackObject && type && !ex ? g_faceRuntime.invoke(component, stackObject, args, &ex) : nullptr;
		void* focal = nullptr;
		if (volume && !ex) g_faceRuntime.readField(volume, focalField, &focal);
		void* boxed = focal && !ex ? g_faceRuntime.invoke(getter, focal, nullptr, &ex) : nullptr;
		void* value = boxed && !ex ? g_safeBones.unbox(boxed) : nullptr;
		if (!value) { g_hostContext.logInfo("[GakuMotion][LiveDoFValue] active value unavailable; no focus changed"); return; }
		const float current = *static_cast<float*>(value);
		if (std::isfinite(current)) g_hostContext.logInfo("[GakuMotion][LiveDoFValue] focalPoint=%.4f; read-only", current);
	}

	struct LiveFocusAccess
	{
		void* dofClass{}; void* focalField{};
		const void* instance{}; const void* stack{}; const void* component{}; const void* getter{};
	};
	inline LiveFocusAccess liveFocusApi;
	using DofRender = bool (*)(void*, void*, void*, void*, void*, void*);
	inline DofRender originalDofRender = nullptr;
	inline std::atomic_bool independentDofDisabled{false};
	inline std::atomic<uint64_t> dofRenderCalls{0}, dofRenderSkipped{0};
	inline bool dofRenderInstalled = false, dofRenderAttempted = false;
	inline bool InstallIndependentDof();
	inline bool DofRenderDetour(void* self, void* cmd, void* source, void* destination, void* cameraData, void* method)
	{
		const bool disabled = independentDofDisabled.load(std::memory_order_acquire) &&
			GakuMotion::Core::Instance().injectionPolicy.Read().captureDepth == 0;
		dofRenderCalls.fetch_add(1, std::memory_order_relaxed);
		if (disabled) dofRenderSkipped.fetch_add(1, std::memory_order_relaxed);
		return GakuMotion::InvokeDofRender(disabled,
		                                originalDofRender, self, cmd, source, destination, cameraData, method);
	}
	inline bool ResolveLiveFocusApi()
	{
		if (liveFocusApi.getter) return true;
		if (!OnUnityThread() || !g_faceRuntime.invoke || !g_faceRuntime.readField || !g_safeBones.unbox ||
		    !il2cpp_class_get_type || !il2cpp_type_get_object) return false;
		const auto api = GroundShadowProbeBootstrap::Resolve(g_gameAssembly);
		auto find = [](const char* n) { return FindClass("Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", n); };
		void* manager = find("VolumeManager"); void* stack = find("VolumeStack"); void* component = find("VolumeComponent");
		void* minFloat = find("MinFloatParameter"); void* type = FindClass("mscorlib.dll", "System", "Type");
		std::string image; void* dof = FindLoadedDofClass("VL.Rendering", "VLDOF", image);
		LiveFocusAccess a;
		a.dofClass = dof; a.focalField = dof && api.field ? api.field(dof, "focalPoint") : nullptr;
		a.instance = api.method.Find(manager, "get_instance", true, {0x12, manager}, {});
		a.stack = api.method.Find(manager, "get_stack", false, {0x12, stack}, {});
		a.component = api.method.Find(stack, "GetComponent", false, {0x12, component}, {{0x12, type}});
		a.getter = api.method.Find(minFloat, "get_value", false, {0x0c}, {});
		if (!manager || !stack || !component || !minFloat || !type || !a.dofClass || !a.focalField ||
		    !a.instance || !a.stack || !a.component || !a.getter || !api.fieldType ||
		    !api.method.classFromType || api.method.classFromType(api.fieldType(a.focalField)) != minFloat) return false;
		liveFocusApi = a; return true;
	}
	inline bool ReadLiveFocus(void* focal, float& value)
	{
		void* ex = nullptr;
		void* boxed = focal ? g_faceRuntime.invoke(liveFocusApi.getter, focal, nullptr, &ex) : nullptr;
		void* raw = boxed && !ex ? g_safeBones.unbox(boxed) : nullptr;
		if (!raw) return false;
		value = *static_cast<float*>(raw); return std::isfinite(value);
	}
	// Compare the global blended stack against the selected camera's existing
	// stack without creating a stack or changing either one. A null camera stack
	// is a valid observation and does not prove which stack the renderer uses.
	inline void TraceCameraFocus(void* camera)
	{
		static auto last = std::chrono::steady_clock::time_point{};
		const auto now = std::chrono::steady_clock::now();
		if (!g_hostContext.logInfo || now - last < std::chrono::seconds(4)) return;
		last = now;
		if (!camera || !ResolveLiveFocusApi()) return;
		const auto api = GroundShadowProbeBootstrap::Resolve(g_gameAssembly);
		void* additional = FindClass("Unity.RenderPipelines.Universal.Runtime.dll", "UnityEngine.Rendering.Universal", "UniversalAdditionalCameraData");
		void* componentClass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Component");
		void* typeClass = FindClass("mscorlib.dll", "System", "Type");
		void* stackClass = FindClass("Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", "VolumeStack");
		const auto getComponent = api.method.Find(componentClass, "GetComponent", false, {0x12, componentClass}, {{0x12, typeClass}});
		const auto getStack = api.method.Find(additional, "get_volumeStack", false, {0x12, stackClass}, {});
		if (!additional || !componentClass || !typeClass || !stackClass || !getComponent || !getStack)
		{ g_hostContext.logInfo("[GakuMotion][CameraFocusTrace] metadata_unavailable=1"); return; }
		void* ex = nullptr;
		void* additionalClassType = il2cpp_class_get_type(additional);
		void* additionalType = additionalClassType ? il2cpp_type_get_object(additionalClassType) : nullptr;
		void* args[]{additionalType};
		void* data = additionalType ? g_faceRuntime.invoke(getComponent, camera, args, &ex) : nullptr;
		void* cameraStack = data && !ex ? g_faceRuntime.invoke(getStack, data, nullptr, &ex) : nullptr;
		void* manager = !ex ? g_faceRuntime.invoke(liveFocusApi.instance, nullptr, nullptr, &ex) : nullptr;
		void* globalStack = manager && !ex ? g_faceRuntime.invoke(liveFocusApi.stack, manager, nullptr, &ex) : nullptr;
		void* classType = il2cpp_class_get_type(liveFocusApi.dofClass);
		void* dofType = classType ? il2cpp_type_get_object(classType) : nullptr;
		void* dofArgs[]{dofType};
		void* volume = cameraStack && dofType && !ex ? g_faceRuntime.invoke(liveFocusApi.component, cameraStack, dofArgs, &ex) : nullptr;
		void* focal = nullptr;
		if (volume && !ex) g_faceRuntime.readField(volume, liveFocusApi.focalField, &focal);
		float value = 0;
		const bool valid = !ex && focal && ReadLiveFocus(focal, value);
		g_hostContext.logInfo("[GakuMotion][CameraFocusTrace] data=%p camera_stack=%p global_stack=%p same_stack=%d focal=%p valid=%d value=%.3f exception=%d",
		                     data, cameraStack, globalStack, int(cameraStack && cameraStack == globalStack), focal,
		                     int(valid), value, int(ex != nullptr));
	}

	inline bool ReadNativeFov(void* object, int offset, float& value)
	{
		if (!object || offset < 0) return false;
		__try { value = *reinterpret_cast<float*>(static_cast<char*>(object)+offset); }
		__except(EXCEPTION_EXECUTE_HANDLER) { return false; }
		return std::isfinite(value) && value > 1.0f && value < 179.0f;
	}
	inline bool RestoreNativeFov(void* object, int offset, float value)
	{
		if (!object || offset < 0 || !std::isfinite(value)) return false;
		__try { *reinterpret_cast<float*>(static_cast<char*>(object)+offset) = value; }
		__except(EXCEPTION_EXECUTE_HANDLER) { return false; }
		float actual=0; return ReadNativeFov(object,offset,actual) && std::fabs(actual-value)<=1e-4f;
	}

	inline int GetUnboxedFieldOffset(void* field)
	{
		if (!field || !il2cpp_field_get_offset) return 0;
		int off = il2cpp_field_get_offset(field);
		if (off >= 16) return off - 16;
		return off >= 0 ? off : 0;
	}

	inline void* FindCinemachineClass(const char* className)
	{
		void* k = FindClass("Cinemachine.dll", "Cinemachine", className);
		if (!k) k = FindClass("Cinemachine", "Cinemachine", className);
		return k;
	}

	inline void* FindPhotographyClass(const char* className)
	{
		void* k = FindClass("campus-submodule.Runtime.dll", "Campus.Photography", className);
		if (!k) k = FindClass("campus-submodule.Runtime", "Campus.Photography", className);
		if (!k) k = FindClass("Assembly-CSharp.dll", "Campus.Photography", className);
		return k;
	}

	inline auto& Controller() { return GakuMotion::Core::Instance().camera; }

	inline bool OnUnityThread()
	{
		return GetCurrentThreadId() == unityThreadId.load(std::memory_order_acquire);
	}

	inline bool IsAlive(void* object)
	{
		return OnUnityThread() && object && alive && alive(object, nullptr);
	}

	inline void TrackVirtualCamera(void* vcam)
	{
		if (!vcam || !IsAlive(vcam)) return;
		for (const auto& t : trackedVcams)
		{
			if (t.vcamPtr == vcam) return;
		}
		TrackedVcam item;
		item.vcamPtr = vcam;
		if (vcamLensOffset >= 0)
		{
			float* pFov = reinterpret_cast<float*>(reinterpret_cast<char*>(vcam) + vcamLensOffset + unboxedLensFovOffset);
			if (std::isfinite(*pFov) && *pFov > 1.0f && *pFov < 179.0f)
			{
				item.originalFov = *pFov;
				item.originalFovSaved = true;
			}
		}
		item.originalStateFovSaved = ReadNativeFov(vcam,
			vcamStateOffset >= 0 ? vcamStateOffset + unboxedCameraStateLensOffset + unboxedLensFovOffset : -1,
			item.originalStateFov);
		trackedVcams.push_back(item);
		GM_DEBUG("[GakuMotion][Cinemachine] Tracked virtual camera %p (saved FOV=%.2f)", vcam, item.originalFov);
	}

	inline void ResolveAllVirtualCameras(void* camera)
	{
		if (!OnUnityThread()) return;

		// 1. Check CinemachineBrain on camera
		if (camera && IsAlive(camera) && g_getComponentNative && brainTypeObj)
		{
			void* brain = g_getComponentNative(camera, brainTypeObj);
			if (brain && IsAlive(brain) && brainGetActiveVcamMethod && g_faceRuntime.invoke)
			{
				void* ex = nullptr;
				void* activeVcam = g_faceRuntime.invoke(brainGetActiveVcamMethod, brain, nullptr, &ex);
				if (!ex && activeVcam && IsAlive(activeVcam))
				{
					TrackVirtualCamera(activeVcam);
				}
			}
		}

		// 2. Query all CinemachineVirtualCamera instances in the scene
		if (findObjectsOfTypeMethod && vcamTypeObj && g_faceRuntime.invoke && il2cppArrayLength)
		{
			void* args[1] = { vcamTypeObj };
			void* ex = nullptr;
			void* arr = g_faceRuntime.invoke(findObjectsOfTypeMethod, nullptr, args, &ex);
			if (!ex && arr)
			{
				uintptr_t len = il2cppArrayLength(arr);
				void** items = reinterpret_cast<void**>(reinterpret_cast<char*>(arr) + 32);
				for (uintptr_t i = 0; i < len; ++i)
				{
					if (items[i] && IsAlive(items[i]))
					{
						TrackVirtualCamera(items[i]);
					}
				}
			}
		}
		else if (trackedVcams.empty() && findObjectOfTypeMethod && vcamTypeObj && g_faceRuntime.invoke)
		{
			void* args[1] = { vcamTypeObj };
			void* ex = nullptr;
			void* vcam = g_faceRuntime.invoke(findObjectOfTypeMethod, nullptr, args, &ex);
			if (!ex && vcam && IsAlive(vcam))
			{
				TrackVirtualCamera(vcam);
			}
		}
	}

	inline void WriteVirtualCamerasFov(void* camera, float fov)
	{
		if (!std::isfinite(fov) || fov < 1.0f || fov > 179.0f) return;

		if (trackedVcams.empty())
		{
			ResolveAllVirtualCameras(camera);
		}

		for (auto& item : trackedVcams)
		{
			void* v = item.vcamPtr;
			if (!v || !IsAlive(v)) continue;

			// Write m_Lens.FieldOfView
			if (vcamLensOffset >= 0)
			{
				item.lensModified = true;
				float* pFov = reinterpret_cast<float*>(reinterpret_cast<char*>(v) + vcamLensOffset + unboxedLensFovOffset);
				if (!item.originalFovSaved && std::isfinite(*pFov) && *pFov > 1.0f && *pFov < 179.0f)
				{
					item.originalFov = *pFov;
					item.originalFovSaved = true;
				}
				*pFov = fov;

				if (vcamLensField && g_faceRuntime.readField && g_faceRuntime.writeField)
				{
					char lensBuffer[128]{};
					g_faceRuntime.readField(v, vcamLensField, lensBuffer);
					*reinterpret_cast<float*>(lensBuffer + unboxedLensFovOffset) = fov;
					g_faceRuntime.writeField(v, vcamLensField, lensBuffer);
				}
			}

			// Write m_State.Lens.FieldOfView
			if (vcamStateOffset >= 0)
			{
				item.stateModified = true;
				float* pStateFov = reinterpret_cast<float*>(
					reinterpret_cast<char*>(v) + vcamStateOffset + unboxedCameraStateLensOffset + unboxedLensFovOffset);
				*pStateFov = fov;
			}
		}

		// Also update CinemachineBrain CurrentCameraState if brain is present
		if (camera && g_getComponentNative && brainTypeObj && brainCurrentStateOffset >= 0)
		{
			void* brain = g_getComponentNative(camera, brainTypeObj);
			if (brain && IsAlive(brain))
			{
				auto found = std::find_if(trackedBrains.begin(),trackedBrains.end(),[&](const TrackedBrain& item) { return item.object==brain; });
				if (found==trackedBrains.end())
				{
					TrackedBrain item; item.object=brain;
					item.saved=ReadNativeFov(brain,brainCurrentStateOffset + unboxedCameraStateLensOffset + unboxedLensFovOffset,item.fov);
					trackedBrains.push_back(item); found=std::prev(trackedBrains.end());
				}
				found->modified=true;
				float* pBrainFov = reinterpret_cast<float*>(
					reinterpret_cast<char*>(brain) + brainCurrentStateOffset + unboxedCameraStateLensOffset + unboxedLensFovOffset);
				*pBrainFov = fov;
			}
		}
	}

	inline bool ReadFocalPoint(void* model, float& value)
	{
		if (!model || !modelKlass || !g_faceRuntime.findMethod || !g_faceRuntime.returnType ||
			!g_faceRuntime.typeCode || !g_faceRuntime.methodFlags || !g_faceRuntime.invoke || !g_safeBones.unbox) return false;
		if (!modelGetFocalPointMethod)
		{
			const void* getter=g_faceRuntime.findMethod(modelKlass,"get_FocalPoint",0);
			uint32_t impl=0;
			void* returns=getter ? g_faceRuntime.returnType(getter):nullptr;
			if (!getter || !returns || (g_faceRuntime.methodFlags(getter,&impl)&0x10) ||
				g_faceRuntime.typeCode(returns)!=0x0c) return false;
			modelGetFocalPointMethod=getter;
		}
		void* exception=nullptr;
		void* boxed=g_faceRuntime.invoke(modelGetFocalPointMethod,model,nullptr,&exception);
		void* raw=boxed && !exception ? g_safeBones.unbox(boxed):nullptr;
		if (!raw) return false;
		value=*static_cast<float*>(raw);
		return std::isfinite(value);
	}

	inline bool RestorePhotographyFocus()
	{
		if (!focalPointModified) return true;
		void* current = nullptr;
		if (IsAlive(focalOwner) && actCtrlModelField && g_faceRuntime.readField)
			g_faceRuntime.readField(focalOwner, actCtrlModelField, &current);
		if (!originalFocalPointSaved || current != focalModel || !modelSetFocalPointMethod || !g_faceRuntime.invoke)
			return false;
		void* args[]{&originalFocalPoint};
		void* exception = nullptr;
		g_faceRuntime.invoke(modelSetFocalPointMethod, focalModel, args, &exception);
		float actual{};
		if (exception || !ReadFocalPoint(focalModel, actual) || std::fabs(actual - originalFocalPoint) > 1e-4f)
			return false;
		focalOwner = focalModel = nullptr;
		originalFocalPointSaved = focalPointModified = false;
		return true;
	}

	inline GakuMotion::CaptureRestoreStatus ReleaseVirtualCamerasForHandoff()
	{
		GakuMotion::CaptureRestoreStatus result;
		for (const auto& item : trackedVcams)
		{
			if (!item.lensModified && !item.stateModified) continue;
			result.modified = true;
			if (IsAlive(item.vcamPtr))
			{
				if (item.lensModified && item.originalFovSaved)
					(void)RestoreNativeFov(item.vcamPtr, vcamLensOffset + unboxedLensFovOffset, item.originalFov);
				if (item.stateModified && item.originalStateFovSaved)
					(void)RestoreNativeFov(item.vcamPtr,
						vcamStateOffset + unboxedCameraStateLensOffset + unboxedLensFovOffset, item.originalStateFov);
			}
		}
		for (const auto& item : trackedBrains)
		{
			if (!item.modified) continue;
			result.modified = true;
			if (item.saved && IsAlive(item.object))
			{
				(void)RestoreNativeFov(item.object,
					brainCurrentStateOffset + unboxedCameraStateLensOffset + unboxedLensFovOffset, item.fov);
			}
		}
		if (independentDofDisabled.exchange(false, std::memory_order_acq_rel)) result.modified = true;
		if (focalPointModified)
		{
			result.modified = true;
			(void)RestorePhotographyFocus();
		}
		trackedVcams.clear();
		trackedBrains.clear();
		focalOwner = focalModel = nullptr;
		originalFocalPointSaved = focalPointModified = false;
		trackedActCtrl = nullptr;
		trackedModel = nullptr;
		result.confirmed = true;
		return result;
	}

	inline GakuMotion::CaptureRestoreStatus ReleaseVirtualCamerasForCapture()
	{
		GakuMotion::CaptureRestoreStatus result;
		for (const auto& item:trackedVcams)
		{
			if (!item.lensModified && !item.stateModified) continue;
			result.modified=true;
			if (!IsAlive(item.vcamPtr)) { result.confirmed=false; continue; }
			if (item.lensModified && (!item.originalFovSaved || !RestoreNativeFov(item.vcamPtr,
				vcamLensOffset + unboxedLensFovOffset,item.originalFov))) result.confirmed=false;
			if (item.stateModified && (!item.originalStateFovSaved || !RestoreNativeFov(item.vcamPtr,
				vcamStateOffset + unboxedCameraStateLensOffset + unboxedLensFovOffset,item.originalStateFov))) result.confirmed=false;
		}
		for (const auto& item:trackedBrains)
		{
			if (!item.modified) continue;
			result.modified=true;
			if (!item.saved || !IsAlive(item.object) || !RestoreNativeFov(item.object,
				brainCurrentStateOffset + unboxedCameraStateLensOffset + unboxedLensFovOffset,item.fov)) result.confirmed=false;
		}
		if (independentDofDisabled.exchange(false, std::memory_order_acq_rel)) result.modified = true;
		if (focalPointModified)
		{
			result.modified = true;
			if (!RestorePhotographyFocus()) result.confirmed = false;
		}
		if (result.confirmed)
		{
			trackedVcams.clear(); trackedBrains.clear(); focalOwner=focalModel=nullptr;
			originalFocalPointSaved=focalPointModified=false;
			trackedActCtrl=nullptr; trackedModel=nullptr;
		}
		return result;
	}

	inline void ReleaseVirtualCameras(bool restore)
	{
		if (restore) { ReleaseVirtualCamerasForCapture(); return; }
		trackedVcams.clear(); trackedBrains.clear(); focalOwner=focalModel=nullptr;
		independentDofDisabled.store(false, std::memory_order_release);
		originalFocalPointSaved=focalPointModified=false;
		trackedActCtrl=nullptr; trackedModel=nullptr;
	}

	inline void ResolvePhotographyFocusController()
	{
		if (!OnUnityThread()) return;
		if (trackedActCtrl && IsAlive(trackedActCtrl) && trackedModel) return;
		trackedActCtrl = nullptr;
		trackedModel = nullptr;

		if (findObjectOfTypeMethod && actCtrlTypeObj && g_faceRuntime.invoke)
		{
			void* args[1] = { actCtrlTypeObj };
			void* ex = nullptr;
			void* ctrl = g_faceRuntime.invoke(findObjectOfTypeMethod, nullptr, args, &ex);
			if (!ex && ctrl && IsAlive(ctrl))
			{
				trackedActCtrl = ctrl;
				if (actCtrlModelOffset >= 0)
				{
					trackedModel = *reinterpret_cast<void**>(reinterpret_cast<char*>(ctrl) + actCtrlModelOffset);
				}
				GM_DEBUG("[GakuMotion][DoF] Tracked PhotographyActivityController %p, Model %p", trackedActCtrl, trackedModel);
			}
		}
	}

	inline void WritePhotographyDoFFocalPoint(float focalDistance)
	{
		if (!std::isfinite(focalDistance) || focalDistance <= 0.05f) return;
		ResolvePhotographyFocusController();

		if (trackedModel && modelSetFocalPointMethod && g_faceRuntime.invoke)
		{
			// Do not extend ownership to a replacement model while the old focus
			// mutation still needs restoration.
			if (focalPointModified && trackedModel!=focalModel) return;
			if (!focalPointModified)
			{
				focalOwner=trackedActCtrl; focalModel=trackedModel;
				originalFocalPointSaved = ReadFocalPoint(focalModel, originalFocalPoint);
				if (!originalFocalPointSaved)
				{
					focalOwner = focalModel = nullptr;
					return;
				}
			}
			focalPointModified=true;
			void* args[1] = { &focalDistance };
			void* ex = nullptr;
			g_faceRuntime.invoke(modelSetFocalPointMethod, trackedModel, args, &ex);
		}
	}

	inline bool RequireDependency(const char* name, const void* value)
	{
		if (value) return true;
		if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][Camera] missing required dependency: %s", name);
		return false;
	}

	inline void* ResolveCameraIcall(ResolveIcall resolver, const char* signature)
	{
		if (!resolver || !signature) return nullptr;
		if (void* full = resolver(signature)) return full;
		// IL2CPP supports internal calls registered by either full signature or
		// qualified method name. Only strip arguments for the known Camera /
		// Transform methods used by this bridge; never change a method's ABI.
		const char* args = std::strchr(signature, '(');
		if (!args || (std::strncmp(signature, "UnityEngine.Camera::", 20) != 0 &&
			std::strncmp(signature, "UnityEngine.Transform::", 23) != 0))
			return nullptr;
		const std::string shortName(signature, static_cast<size_t>(args - signature));
		void* address = resolver(shortName.c_str());
		if (address && g_hostContext.logInfo)
			g_hostContext.logInfo("[GakuMotion][Camera] icall resolved by short name: %s -> %p", shortName.c_str(),
			                      address);
		return address;
	}

	inline bool ResolveNativeSelfField(void* objectClass)
	{
		if (!RequireDependency("UnityEngine.Object class", objectClass)) return false;
		const auto& api = g_faceRuntime;
		if (!RequireDependency("il2cpp_class_get_field_from_name", reinterpret_cast<void*>(api.findField)) ||
			!RequireDependency("il2cpp_field_get_type", reinterpret_cast<void*>(api.fieldType)) ||
			!RequireDependency("il2cpp_field_get_flags", reinterpret_cast<void*>(api.fieldFlags)) ||
			!RequireDependency("il2cpp_type_get_type", reinterpret_cast<void*>(api.typeCode)) ||
			!RequireDependency("il2cpp_field_get_value", reinterpret_cast<void*>(api.readField)) ||
			!RequireDependency("il2cpp_field_get_offset", reinterpret_cast<void*>(il2cpp_field_get_offset)))
			return false;
		cachedPtrField = api.findField(objectClass, "m_CachedPtr");
		if (!RequireDependency("UnityEngine.Object.m_CachedPtr field", cachedPtrField)) return false;
		void* type = api.fieldType(cachedPtrField);
		const int code = type ? api.typeCode(type) : -1;
		const int offset = il2cpp_field_get_offset(cachedPtrField);
		// IL2CPP_TYPE_I is System.IntPtr. Read through the field API, not an
		// assumed managed-object offset; validate offset metadata as a guard.
		if (!type || code != 0x18 || (api.fieldFlags(cachedPtrField) & 0x10) || offset < 0 ||
			offset % alignof(void*) != 0)
		{
			if (g_hostContext.logWarn)
				g_hostContext.logWarn(
					"[GakuMotion][Camera] invalid Object.m_CachedPtr metadata: type=%d offset=%d flags=%u",
					code, offset, api.fieldFlags(cachedPtrField));
			cachedPtrField = nullptr;
			return false;
		}
		if (g_hostContext.logInfo)
			g_hostContext.logInfo(
				"[GakuMotion][Camera] Unity native-self ABI: m_CachedPtr metadata offset=%d type=System.IntPtr",
				offset);
		return true;
	}

	inline void* Self(void* managed)
	{
		if (!OnUnityThread() || !managed) return nullptr;
		if (!nativeSelf) return managed;
		if (!cachedPtrField || !g_faceRuntime.readField) return nullptr;
		void* native = nullptr;
		g_faceRuntime.readField(managed, cachedPtrField, &native);
		return native;
	}

	inline bool RequireNativeSelfMethod(void* klass, const char* name, int count, MethodParam paramType)
	{
		const auto* method = klass && il2cpp_class_get_method_from_name
			                     ? il2cpp_class_get_method_from_name(klass, name, count)
			                     : nullptr;
		if (!RequireDependency(name, method) || !paramType || !g_faceRuntime.methodFlags || !g_faceRuntime.typeCode)
			return false;
		void* selfType = paramType(method, 0);
		uint32_t implementation = 0;
		const uint32_t flags = g_faceRuntime.methodFlags(method, &implementation);
		const int code = selfType ? g_faceRuntime.typeCode(selfType) : -1;
		if (!method->methodPointer || code != 0x18 || !(flags & 0x10))
		{
			if (g_hostContext.logWarn)
				g_hostContext.logWarn(
					"[GakuMotion][Camera] injected method ABI mismatch: %s selfType=%d flags=%u pointer=%p",
					name, code, flags, method->methodPointer);
			return false;
		}
		return true;
	}

	struct ObjectFinderMetadata
	{
		const void* (*nextMethod)(void*, void**){nullptr};
		const char* (*methodName)(const void*){nullptr};
		uint32_t (*parameterCount)(const void*){nullptr};
		bool (*isGeneric)(const void*){nullptr};
		MethodParam parameterType{nullptr};
		void* (*classFromType)(const void*){nullptr};
		void* (*elementClass)(void*){nullptr};
	};

	// Object also exposes FindObjectOfType<T>(bool). Name/arity lookup can
	// select that generic overload before FindObjectOfType(System.Type).
	inline const void* FindObjectFinder(void* objectClass, void* systemTypeClass, const char* name,
		bool arrayResult, const ObjectFinderMetadata& metadata)
	{
		if (!objectClass || !systemTypeClass || !name || !metadata.nextMethod || !metadata.methodName ||
			!metadata.parameterCount || !metadata.isGeneric || !metadata.parameterType ||
			!metadata.classFromType || (arrayResult && !metadata.elementClass) ||
			!g_faceRuntime.methodFlags || !g_faceRuntime.returnType || !g_faceRuntime.typeCode)
			return nullptr;
		const void* match = nullptr;
		void* iterator = nullptr;
		while (const void* method = metadata.nextMethod(objectClass, &iterator))
		{
			const char* methodName = metadata.methodName(method);
			if (!methodName || std::strcmp(methodName, name) != 0 || metadata.isGeneric(method) ||
				metadata.parameterCount(method) != 1)
				continue;
			uint32_t implementation = 0;
			if (!(g_faceRuntime.methodFlags(method, &implementation) & 0x10)) continue;
			void* parameter = metadata.parameterType(method, 0);
			void* result = g_faceRuntime.returnType(method);
			if (!parameter || !result || g_faceRuntime.typeCode(parameter) != 0x12 ||
				metadata.classFromType(parameter) != systemTypeClass)
				continue;
			const int expectedResult = arrayResult ? 0x1d : 0x12; // SZARRAY / CLASS
			if (g_faceRuntime.typeCode(result) != expectedResult) continue;
			void* resultClass = metadata.classFromType(result);
			if (!resultClass || (arrayResult ? metadata.elementClass(resultClass) : resultClass) != objectClass)
				continue;
			if (match) return nullptr; // An ambiguous signature must not be invoked.
			match = method;
		}
		return match;
	}

	inline bool ReadStudioFocus(void* camera, GakuMotion::CameraFocusSample& output)
	{
		if (!IsAlive(camera) || g_sceneOwner.AllowedContext() != GakuMotion::injection::Context::Photography)
			return false;
		ResolvePhotographyFocusController();
		output = {};
		if (!ReadFocalPoint(trackedModel, output.profileDepth)) return false;
		output.locked = focalPointModified && trackedModel == focalModel;
		output.targetDepth = output.locked ? output.profileDepth : 0.0f;
		return true;
	}

	inline float StudioActorDepth(const GakuMotion::CameraController& controller,
		const GakuMotion::CameraFrame& frame, bool useEyes)
	{
		if (!IsAlive(controller.actor)) return 0.0f;
		const auto point = [&](int bone, GakuMotion::Vector3& position) {
			void* transform = HelperGetBoneTransform(controller.actor, bone);
			if (!IsAlive(transform)) return false;
			const auto value = g_getWorldPosNative(transform);
			position = {value.x, value.y, value.z};
			return GakuMotion::CameraFinite(position);
		};
		GakuMotion::Vector3 target, left, right;
		if (useEyes && point(21, left) && point(22, right))
			target = {(left.x + right.x) * 0.5f, (left.y + right.y) * 0.5f, (left.z + right.z) * 0.5f};
		else if (!point(GakuMotion::CameraFollowTargetBoneId(GakuMotion::CameraFollowTarget::Head), target)) return 0.0f;
		const auto delta = target - frame.position;
		const auto axis = frame.rotation.Normalized().Rotate({0, 0, 1});
		return delta.x * axis.x + delta.y * axis.y + delta.z * axis.z;
	}

	inline void ApplyAuxCameraOverrides(void* camera, const GakuMotion::CameraFrame& frame)
	{
		// Drive active Cinemachine Virtual Camera Lens with VMD FOV
		WriteVirtualCamerasFov(camera, frame.fov);
		auto& core = GakuMotion::Core::Instance();
		if (g_sceneOwner.AllowedContext() == GakuMotion::injection::Context::Photography)
		{
			const auto& controller = Controller();
			using Mode = GakuMotion::StudioFocusMode;
			const auto mode = controller.settings.studioFocusMode;
			if (mode == Mode::Native)
			{
				(void)RestorePhotographyFocus();
				return;
			}
			const float depth = mode == Mode::FixedDistance ? controller.settings.studioFocusDistance :
				StudioActorDepth(controller, frame, mode == Mode::Eyes);
			if (std::isfinite(depth) && depth >= 0.05f && depth <= 100.0f)
			{
				WritePhotographyDoFFocalPoint(depth);
				return;
			}
			if (mode == Mode::Head)
			{
				(void)RestorePhotographyFocus();
				return;
			}
		}

		// Drive Photography DoF Focal Point from VMD camera distance
		float focalDistance = 0.0f;
		if ((frame.flags & 1u) == 0 && std::isfinite(frame.fov) && frame.fov > 1.0f && frame.fov < 179.0f)
		{
			constexpr float kPi = 3.14159265358979323846f;
			float tanHalfFov = std::tan(frame.fov * (kPi / 360.0f));
			if (tanHalfFov > 1e-4f && frame.orthographicSize > 0.0015f)
			{
				focalDistance = frame.orthographicSize / tanHalfFov;
			}
		}

		// Fallback to Euclidean distance to actor if distance is ~0.0 or unavailable (e.g. SOS camera)
		if (focalDistance < 0.2f)
		{
			auto& ctrl = Controller();
			if (ctrl.actor && ctrl.fnActorPose)
			{
				GakuMotion::Vector3 actorPos, hips;
				GakuMotion::Quaternion actorRot;
				if (ctrl.fnActorPose(ctrl.actor, actorPos, actorRot, hips))
				{
					if (GakuMotion::Core::Instance().liveTakeoverActive)
					{
						const GakuMotion::Vector3 delta = hips - frame.position;
						const GakuMotion::Vector3 forward = frame.rotation.Normalized().Rotate({0,0,1});
						focalDistance = delta.x*forward.x + delta.y*forward.y + delta.z*forward.z;
					}
					else
					{
						const GakuMotion::Vector3 delta = frame.position - actorPos;
						focalDistance = std::sqrt(delta.x*delta.x + delta.y*delta.y + delta.z*delta.z);
					}
				}
			}
		}

		if (core.liveTakeoverActive) TraceCameraFocus(camera);
		else if (focalDistance >= 0.2f && focalDistance <= 50.0f)
			WritePhotographyDoFFocalPoint(focalDistance);
	}

	inline void WriteOverridesOnly(void* camera, void*, const GakuMotion::CameraFrame& frame)
	{
		if (!OnUnityThread() || !ready || writing || !IsAlive(camera)) return;
		writing = true;
		struct ResetWriting { ~ResetWriting() { writing = false; } } resetWriting;
		ApplyAuxCameraOverrides(camera, frame);
	}

	inline void Write(void* camera, void* transform, const GakuMotion::CameraFrame& frame)
	{
		if (!OnUnityThread() || !ready || writing || !IsAlive(camera) || !IsAlive(transform)) return;
		if (GakuMotion::Core::Instance().liveTakeoverActive && !liveDofMetadataReported)
		{
			ReportLivePhysicsMetadata();
			ReportLiveDofMetadata();
			ReportLiveDofValue();
		}
		if (authorityMode && GakuMotion::host::camera.writeState)
		{
			writing = true;
			struct ResetWriting { ~ResetWriting() { writing = false; } } resetWriting;
			GakuCameraStateV1 st{};
			st.abiVersion = GAKU_CAMERA_VERSION;
			st.structSize = sizeof(st);
			st.position[0] = frame.position.x;
			st.position[1] = frame.position.y;
			st.position[2] = frame.position.z;
			st.rotation[0] = frame.rotation.x;
			st.rotation[1] = frame.rotation.y;
			st.rotation[2] = frame.rotation.z;
			st.rotation[3] = frame.rotation.w;
			st.fov = frame.fov;
			st.orthographicSize = frame.orthographicSize;
			st.stateFlags = (frame.flags & 1u) != 0 ? GAKU_CAMERA_STATE_ORTHOGRAPHIC : 0u;
			const auto stWrite = GakuMotion::host::camera.writeState(
				GakuMotion::host::camera.context, camera, &st,
				GAKU_CAMERA_RES_POSE | GAKU_CAMERA_RES_LENS,
				Controller().authorityLeaseId);
			if (stWrite != GAKU_OK) return;
			ApplyAuxCameraOverrides(camera, frame);
			return;
		}
		void* cameraSelf = Self(camera);
		void* transformSelf = Self(transform);
		if (!cameraSelf || !transformSelf) return;
		ownedNativeCamera = cameraSelf;
		ownedNativeTransform = transformSelf;
		writing = true;
		struct ResetWriting { ~ResetWriting() { writing = false; } } resetWriting;
		UnityVector3 position{frame.position.x, frame.position.y, frame.position.z};
		auto q = frame.rotation;
		// The host already hooks world setters. Its free-camera detour can replace
		// our arguments, so apply through the native LOCAL pair setter instead.
		// Parent conversion makes this work for camera rigs as well as scene roots.
		if (void* parent = g_getParentNative(transform); IsAlive(parent))
		{
			UnityVector3 local{};
			void* parentSelf = Self(parent);
			if (!parentSelf) return;
			inversePoint(parentSelf, &position, &local);
			position = local;
			UnityQuaternion p = g_getWorldRotNative(parent);
			q = GakuMotion::Quaternion(p.x, p.y, p.z, p.w).Inverse() * q;
		}
		UnityQuaternion rotation{q.x, q.y, q.z, q.w};
		localPose(transformSelf, &position, &rotation);
		ApplyAuxCameraOverrides(camera, frame);

		// Use icalls rather than the host's managed FOV detour.
		setOrthographic(cameraSelf, (frame.flags & 1u) != 0);
		setSize(cameraSelf, frame.orthographicSize);
		setFov(cameraSelf, frame.fov);
	}

	using ReadSensorSize = void (*)(void*, float*);
	inline GetBool getPhysicalProjection = nullptr;
	inline GetFloat getFocalLength = nullptr, getGateFittedFov = nullptr;
	inline ReadSensorSize getSensorSize = nullptr;
	inline const void* getProjectionMatrix = nullptr;

	inline void ResolveProjectionAccess(void* klass, ResolveIcall resolve)
	{
		if (!nativeSelf) return;
		const auto api = GroundShadowProbeBootstrap::Resolve(g_gameAssembly);
		const auto& metadata = api.method;
		void* vector2 = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Vector2");
		void* matrix = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Matrix4x4");
		if (metadata.Find(klass, "get_usePhysicalProperties_Injected", true, {0x02}, {{0x18}}))
			getPhysicalProjection = reinterpret_cast<GetBool>(ResolveCameraIcall(resolve,
				"UnityEngine.Camera::get_usePhysicalProperties_Injected(System.IntPtr)"));
		if (metadata.Find(klass, "get_focalLength_Injected", true, {0x0c}, {{0x18}}))
			getFocalLength = reinterpret_cast<GetFloat>(ResolveCameraIcall(resolve,
				"UnityEngine.Camera::get_focalLength_Injected(System.IntPtr)"));
		if (metadata.Find(klass, "GetGateFittedFieldOfView_Injected", true, {0x0c}, {{0x18}}))
			getGateFittedFov = reinterpret_cast<GetFloat>(ResolveCameraIcall(resolve,
				"UnityEngine.Camera::GetGateFittedFieldOfView_Injected(System.IntPtr)"));
		uint32_t alignment = 0;
		if (vector2 && api.valueSize && api.valueSize(vector2, &alignment) == sizeof(float) * 2 &&
			metadata.Find(klass, "get_sensorSize_Injected", true, {0x01}, {{0x18}, {0x11, vector2, true}}))
			getSensorSize = reinterpret_cast<ReadSensorSize>(ResolveCameraIcall(resolve,
				"UnityEngine.Camera::get_sensorSize_Injected(System.IntPtr,UnityEngine.Vector2&)"));
		if (matrix && api.valueSize && api.valueSize(matrix, &alignment) == sizeof(float) * 16)
			getProjectionMatrix = metadata.Find(klass, "get_projectionMatrix", false, {0x11, matrix}, {});
	}

	inline bool ReadProjection(void* camera, GakuMotion::CameraProjectionSample& out)
	{
		if (!getPhysicalProjection || !getFocalLength || !getSensorSize || !getGateFittedFov || !IsAlive(camera)) return false;
		void* self = Self(camera);
		if (!self) return false;
		out.physical = getPhysicalProjection(self);
		out.focalLengthMm = getFocalLength(self);
		out.gateFittedFov = getGateFittedFov(self);
		float sensor[2]{};
		getSensorSize(self, sensor);
		out.sensorWidthMm = sensor[0];
		out.sensorHeightMm = sensor[1];
		if (getProjectionMatrix && g_faceRuntime.invoke && g_safeBones.unbox && !getOrthographic(self))
		{
			void* ex = nullptr;
			void* boxed = g_faceRuntime.invoke(getProjectionMatrix, camera, nullptr, &ex);
			if (const auto* matrix = boxed && !ex ? static_cast<const float*>(g_safeBones.unbox(boxed)) : nullptr)
			{
				out.projectionFov = std::isfinite(matrix[5]) && matrix[5] > 0.0f ?
					2.0f * std::atan(1.0f / matrix[5]) * 180.0f / 3.14159265f : 0.0f; // Unity Matrix4x4 m11
			}
		}
		return std::isfinite(out.focalLengthMm) && out.focalLengthMm > 0 && std::isfinite(out.gateFittedFov) &&
			std::isfinite(out.sensorWidthMm) && out.sensorWidthMm > 0 && std::isfinite(out.sensorHeightMm) && out.sensorHeightMm > 0;
	}


	inline bool Read(void* camera, void* transform, GakuMotion::CameraFrame& frame)
	{
		if (!OnUnityThread() || !IsAlive(camera) || !IsAlive(transform)) return false;
		void* cameraSelf = Self(camera);
		if (!cameraSelf) return false;
		UnityVector3 p = g_getWorldPosNative(transform);
		UnityQuaternion q = g_getWorldRotNative(transform);
		frame.position = {p.x, p.y, p.z};
		frame.rotation = {q.x, q.y, q.z, q.w};
		frame.fov = getFov(cameraSelf);
		frame.orthographicSize = getSize(cameraSelf);
		frame.flags = getOrthographic(cameraSelf) ? 1u : 0u;
		float norm = GakuMotion::Quaternion::Dot(frame.rotation, frame.rotation);
		return GakuMotion::CameraFinite(frame.position) && std::isfinite(frame.fov) &&
			frame.fov >= 1 && frame.fov <= 179 && std::isfinite(frame.orthographicSize) &&
			frame.orthographicSize > 0 && std::isfinite(norm) && norm > 1e-8f;
	}

	inline void ReapplyTransform(void* tr)
	{
		if (!OnUnityThread()) return;
		if (!writing && Controller().owned &&
			(nativeSelf ? tr == ownedNativeTransform : Controller().BlocksTransform(tr)))
			Controller().BeforeRender(Controller().camera);
		if(nativeSelf)GakuMotion::camera_handoff::Notify(0,tr);
	}

	inline void SharedTransformWritten(void*, uint32_t kind, void* transformSelf)
	{
		// Provider notifications can also originate from non-Unity writers. Do
		// not inspect controller state on those threads or after retirement.
		if (!OnUnityThread() || kind >= GAKULOCALIFY_CAMERA_WRITE_COUNT ||
			!sharedWritesEnabled.load(std::memory_order_acquire)) return;
		ReapplyTransform(transformSelf);
	}

	inline bool SubscribeSharedTransformWrites(void* const (&targets)[GAKULOCALIFY_CAMERA_WRITE_COUNT])
	{
		if (!GakuMotion::host::active) return true;
		GakuLocalifyCameraWriteService candidate{};
		const auto& api = GakuMotion::host::api;
		const auto queried = api.queryService
			? api.queryService(api.hostContext, GAKULOCALIFY_SERVICE_CAMERA_WRITE,
				GAKULOCALIFY_CAMERA_WRITE_VERSION, sizeof(candidate), &candidate)
			: GAKU_E_INVALID_ARGUMENT;
		// An absent provider keeps the existing exclusive-lease path. A present
		// but incompatible provider must never waive any interception lease.
		if (queried == GAKU_E_UNAVAILABLE) return true;
		if (queried != GAKU_OK || candidate.abiVersion != GAKULOCALIFY_CAMERA_WRITE_VERSION ||
			candidate.structSize < sizeof(candidate) || !candidate.getTarget ||
			!candidate.subscribe || !candidate.unsubscribe)
		{
			if (g_hostContext.logWarn) g_hostContext.logWarn(
				"[GakuMotion][Camera] Localify camera-write service incompatible: status=%d version=%u size=%u",
				queried, candidate.abiVersion, candidate.structSize);
			return false;
		}
		void* providerTargets[GAKULOCALIFY_CAMERA_WRITE_COUNT]{};
		bool anyProvided = false;
		for (uint32_t kind = 0; kind < GAKULOCALIFY_CAMERA_WRITE_COUNT; ++kind)
		{
			void* target = candidate.getTarget(candidate.context, kind);
			// A disabled or partially initialized provider owns only its non-null
			// targets. Unprovided entries still require our exclusive hook lease.
			if (target && (!targets[kind] || target != targets[kind]))
			{
				if (g_hostContext.logWarn) g_hostContext.logWarn(
					"[GakuMotion][Camera] Localify camera-write target mismatch: kind=%u provider=%p expected=%p",
					kind, target, targets[kind]);
				return false;
			}
			providerTargets[kind] = target;
			anyProvided |= target != nullptr;
		}
		if (!anyProvided) return true;
		const auto subscribed = candidate.subscribe(candidate.context, SharedTransformWritten, nullptr);
		if (subscribed != GAKU_OK)
		{
			if (g_hostContext.logWarn) g_hostContext.logWarn(
				"[GakuMotion][Camera] Localify camera-write subscription refused: status=%d", subscribed);
			return false;
		}
		sharedWrites = candidate;
		sharedWritesSubscribed = true;
		for (uint32_t kind = 0; kind < GAKULOCALIFY_CAMERA_WRITE_COUNT; ++kind)
			sharedWriteTargets[kind] = providerTargets[kind];
		if (g_hostContext.logInfo) g_hostContext.logInfo(
			"[GakuMotion][Camera] Localify camera-write observer connected: exact Transform targets validated");
		return true;
	}

	inline bool InstallHook(const char* name, void* target, void* detour, void** original, int sharedKind = -1)
	{
		if (!RequireDependency(name, target)) return false;
		if (sharedWritesSubscribed && sharedKind >= 0 && sharedKind < GAKULOCALIFY_CAMERA_WRITE_COUNT &&
			sharedWriteTargets[sharedKind] == target) return true;
		if (GakuMotion::host::active)
		{
			const auto acquired = GakuMotion::host::hooks.acquire(
				GakuMotion::host::hooks.context, target, detour, original);
			if (acquired == GAKU_OK) installed.push_back(target);
			else if (g_hostContext.logWarn) g_hostContext.logWarn(
				"[GakuMotion][Camera] GakuLoader hook lease refused: %s status=%d", name, acquired);
			return acquired == GAKU_OK;
		}
		const auto created = MH_CreateHook(target, detour, original);
		if (created != MH_OK)
		{
			if (g_hostContext.logWarn) g_hostContext.logWarn(
				"[GakuMotion][Camera] MH_CreateHook failed: %s target=%p status=%s", name, target,
				MH_StatusToString(created));
			return false;
		}
		installed.push_back(target);
		const auto enabled = MH_EnableHook(target);
		if (enabled != MH_OK && g_hostContext.logWarn)
			g_hostContext.logWarn("[GakuMotion][Camera] MH_EnableHook failed: %s target=%p status=%s", name, target,
				MH_StatusToString(enabled));
		return enabled == MH_OK;
	}
	inline bool InstallIndependentDof()
	{
		if (dofRenderInstalled) return true;
		if (dofRenderAttempted || !OnUnityThread() || !g_gameAssembly) return false;
		dofRenderAttempted = true;
		const auto api = GroundShadowProbeBootstrap::Resolve(g_gameAssembly);
		void* pass = FindClass("Unity.RenderPipelines.Universal.Runtime.dll", "VL.Rendering.Internal", "VLPostProcessPass");
		void* cmd = FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "CommandBuffer");
		void* rt = FindClass("Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", "RTHandle");
		void* cameraData = FindClass("Unity.RenderPipelines.Universal.Runtime.dll", "UnityEngine.Rendering.Universal", "CameraData");
		if (!pass || !cmd || !rt || !cameraData) return false;
		const void* method = api.method.Find(pass, "DoVLDOF", false, {0x02},
			{{0x12, cmd}, {0x12, rt}, {0x12, rt}, {0x11, cameraData, true}});
		void* target = method ? GroundShadowProbeBootstrap::MethodPointer(method) : nullptr;
		if (!target)
		{
			if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][LiveDoF] exact render signature unavailable; no hook installed");
			return false;
		}
		dofRenderInstalled = InstallHook("Live DoVLDOF", target, reinterpret_cast<void*>(&DofRenderDetour),
		                                 reinterpret_cast<void**>(&originalDofRender));
		if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][LiveDoF] independent render hook installed=%d", int(dofRenderInstalled));
		return dofRenderInstalled;
	}

	inline void ReapplyLens(void* c)
	{
		if (!OnUnityThread()) return;
		if (!writing && Controller().owned &&
			(nativeSelf ? c == ownedNativeCamera : Controller().BlocksCamera(c)))
			Controller().BeforeRender(Controller().camera);
		if(nativeSelf)GakuMotion::camera_handoff::Notify(1,c);
	}

	inline void WorldPosition(void* tr, UnityVector3* p)
	{
		worldPosition(tr, p);
		ReapplyTransform(tr);
	}

	inline void LocalPosition(void* tr, UnityVector3* p)
	{
		localPosition(tr, p);
		ReapplyTransform(tr);
	}

	inline void WorldRotation(void* tr, UnityQuaternion* q)
	{
		worldRotation(tr, q);
		ReapplyTransform(tr);
	}

	inline void LocalRotation(void* tr, UnityQuaternion* q)
	{
		localRotation(tr, q);
		ReapplyTransform(tr);
	}

	inline void WorldPose(void* tr, UnityVector3* p, UnityQuaternion* q)
	{
		worldPose(tr, p, q);
		ReapplyTransform(tr);
	}

	inline void LocalPose(void* tr, UnityVector3* p, UnityQuaternion* q)
	{
		localPose(tr, p, q);
		ReapplyTransform(tr);
	}

	inline void (*observeFovWrite)(void*, float) = nullptr;

	inline void Fov(void* c, float v)
	{
		setFov(c, v);
		if (observeFovWrite && OnUnityThread()) observeFovWrite(c, v);
		ReapplyLens(c);
	}

	inline void Size(void* c, float v)
	{
		setSize(c, v);
		ReapplyLens(c);
	}

	inline void Orthographic(void* c, bool v)
	{
		setOrthographic(c, v);
		ReapplyLens(c);
	}

	inline GakuRenderCoordinationServiceV1 renderCoordination{};

	inline bool ConnectRenderCoordination()
	{
		GakuRenderCoordinationServiceV1 service{};
		if (GakuMotion::host::Query(GAKU_SERVICE_RENDER_COORDINATION, service) != GAKU_OK ||
			!service.getCapabilities || !service.registerObserver || !service.unregisterObserver ||
			!(service.getCapabilities(service.context) & GAKU_RENDER_COORD_CAP_CAMERA_EVENTS))
			return false;
		GakuRenderCoordinationCallbacksV1 callbacks{};
		callbacks.abiVersion = GAKU_RENDER_COORDINATION_VERSION;
		callbacks.structSize = sizeof(callbacks);
		callbacks.observerId = "gakumotion.stage-camera";
		callbacks.onBeginCameraPost = [](void*, void* camera, uint32_t) {
			if (OnUnityThread()) GakuMotion::camera_handoff::NotifyRender(camera);
		};
		if (service.registerObserver(service.context, &callbacks) != GAKU_OK) return false;
		renderCoordination = service;
		return true;
	}

	inline void SharedCameraBegin(void*, void* camera)
	{
		if (sharedBeginEnabled.load(std::memory_order_acquire) && OnUnityThread()) {
			Controller().BeforeRender(camera);
			if (projectionBegin) projectionBegin(camera);
			if (stageLightingCamera) stageLightingCamera(camera);
			if (secondaryPoseBegin) secondaryPoseBegin(camera);
			GakuMotion::camera_handoff::NotifyRender(camera);
		}
	}
	// selected=false keeps independent leases. A present but invalid provider
	// fails visibly rather than requesting the same exclusive leases.
	inline bool ConnectSharedCameraBegin(void* begin, void* manager, bool& selected)
	{
		selected = false;
		if (!GakuMotion::host::active) return true;
		GakuVrifyCameraBeginService service{};
		const auto status = GakuMotion::host::api.queryService(GakuMotion::host::api.hostContext,
			GAKU_VRIFY_CAMERA_BEGIN_SERVICE, 1, sizeof(service), &service);
		if (status == GAKU_E_UNAVAILABLE) return true;
		selected = true;
		if (status != GAKU_OK || service.abiVersion != 1 || service.structSize < sizeof(service) ||
			!service.context || !service.getTarget || !service.subscribe || !service.unsubscribe ||
			(!begin && !manager))
		{
			if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][Camera] VRify camera-begin service invalid: status=%d", status);
			return false;
		}
		// No installed VR begin hooks (VR disabled/native-only) leaves Motion sole owner.
		if (!service.getTarget(service.context, 0) && !service.getTarget(service.context, 1))
		{
			selected = false;
			return true;
		}
		if (service.getTarget(service.context, 0) != begin ||
			service.getTarget(service.context, 1) != manager)
		{
			if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][Camera] VRify camera-begin provider incompatible or target mismatch: status=%d", status);
			return false;
		}
		const auto subscribed = service.subscribe(service.context, SharedCameraBegin, nullptr);
		if (subscribed != GAKU_OK) return false;
		sharedBegin = service;
		sharedBeginSubscribed = true;
		sharedBeginEnabled.store(true, std::memory_order_release);
		if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][Camera] VRify camera-begin observer connected: exact render targets validated");
		return true;
	}

	inline void BeforeCameraRendering(void* context, void* camera, void* method)
	{
		if (render) render(context, camera, method);
		// Event handlers and the host run first, then the MMD pose wins at render.
		if (OnUnityThread()) {
			Controller().BeforeRender(camera);
			if (projectionBegin) projectionBegin(camera);
			if (stageLightingCamera) stageLightingCamera(camera);
			if (secondaryPoseBegin) secondaryPoseBegin(camera);
			GakuMotion::camera_handoff::NotifyRender(camera);
		}
	}

	inline void BeforeCameraRenderingManager(void* context, void* camera, void* method)
	{
		if (managerRender) managerRender(context, camera, method);
		if (OnUnityThread()) {
			Controller().BeforeRender(camera);
			if (projectionBegin) projectionBegin(camera);
			if (stageLightingCamera) stageLightingCamera(camera);
			if (secondaryPoseBegin) secondaryPoseBegin(camera);
			GakuMotion::camera_handoff::NotifyRender(camera);
		}
	}

	using AddRenderPassesFn = void (*)(void*, void*, void*, void*);
	inline AddRenderPassesFn orig_AddRenderPasses = nullptr;
	using ShadowObserver = void (*)(void*, void*, const char*);
	inline ShadowObserver shadowObserver = nullptr;
	inline void ObserveShadow(void* feature, void* data, const char* phase) noexcept
	{
		// A diagnostic failure must never suppress or repeat the game's draw.
		try { if (shadowObserver) shadowObserver(feature, data, phase); }
		catch (...) {}
	}
	inline void InvokeShadowOriginal(void* self, void* renderer, void* data, void* method)
	{
		ObserveShadow(self, data, "native");
		try { if (orig_AddRenderPasses) orig_AddRenderPasses(self, renderer, data, method); }
		catch (...) { ObserveShadow(self, data, "aborted"); throw; }
	}
	inline int renderingDataCameraDataOffset = -1;
	inline int cameraDataViewMatrixOffset = -1;
	inline int cameraDataWorldPosOffset = -1;
	inline bool shadowOffsetsResolved = false;

	inline void ResolveShadowFieldOffsets()
	{
		if (shadowOffsetsResolved) return;
		shadowOffsetsResolved = true;

		void* renderingDataClass = FindClass("Unity.RenderPipelines.Universal.Runtime.dll",
											 "UnityEngine.Rendering.Universal", "RenderingData");
		void* cameraDataClass = FindClass("Unity.RenderPipelines.Universal.Runtime.dll",
										  "UnityEngine.Rendering.Universal", "CameraData");
		if (!renderingDataClass || !cameraDataClass || !g_faceRuntime.findField || !il2cpp_field_get_offset)
			return;

		constexpr int kBoxedHeader = 16;
		void* fCamData = g_faceRuntime.findField(renderingDataClass, "cameraData");
		if (fCamData)
		{
			int off = il2cpp_field_get_offset(fCamData);
			if (off >= kBoxedHeader) renderingDataCameraDataOffset = off - kBoxedHeader;
		}

		void* fView = g_faceRuntime.findField(cameraDataClass, "m_ViewMatrix");
		if (!fView) fView = g_faceRuntime.findField(cameraDataClass, "viewMatrix");
		if (fView)
		{
			int off = il2cpp_field_get_offset(fView);
			if (off >= kBoxedHeader) cameraDataViewMatrixOffset = off - kBoxedHeader;
		}

		void* fPos = g_faceRuntime.findField(cameraDataClass, "worldSpaceCameraPos");
		if (fPos)
		{
			int off = il2cpp_field_get_offset(fPos);
			if (off >= kBoxedHeader) cameraDataWorldPosOffset = off - kBoxedHeader;
		}

		if (g_hostContext.logInfo)
		{
			g_hostContext.logInfo("[GakuMotion][ShadowExp] rdCamOff=%d viewOff=%d posOff=%d",
								  renderingDataCameraDataOffset, cameraDataViewMatrixOffset, cameraDataWorldPosOffset);
		}
	}

	inline void Detour_AddRenderPasses(void* self, void* renderer, void* renderingData, void* methodInfo)
	{
		ObserveShadow(self, renderingData, "entry");
		const int expMode = Controller().settings.actorShadowExperimentMode;

		// Mode 0: Native game default
		if (expMode == 0 || !renderingData || !OnUnityThread())
		{
			InvokeShadowOriginal(self, renderer, renderingData, methodInfo);
			ObserveShadow(self, renderingData, "exit");
			return;
		}

		// Mode 2: Bypass actor shadow pass completely
		if (expMode == 2)
		{
			ObserveShadow(self, renderingData, "bypass");
			return;
		}

		// Mode 1: Anchor shadow camera near actor if distance is large
		ResolveShadowFieldOffsets();
		if (renderingDataCameraDataOffset < 0 || cameraDataViewMatrixOffset < 0 || cameraDataWorldPosOffset < 0)
		{
			InvokeShadowOriginal(self, renderer, renderingData, methodInfo);
			ObserveShadow(self, renderingData, "exit");
			return;
		}

		uint8_t* pCamData = reinterpret_cast<uint8_t*>(renderingData) + renderingDataCameraDataOffset;
		float* pWorldPos = reinterpret_cast<float*>(pCamData + cameraDataWorldPosOffset);
		float* pView = reinterpret_cast<float*>(pCamData + cameraDataViewMatrixOffset);

		float origPos[3] = { pWorldPos[0], pWorldPos[1], pWorldPos[2] };
		float origViewTrans[3] = { pView[12], pView[13], pView[14] };

		bool anchored = false;
		struct RestoreShadowCamera
		{
			float* position;
			float* view;
			const float* savedPosition;
			const float* savedTranslation;
			bool& active;
			void Restore() noexcept
			{
				if (!active) return;
				std::memcpy(position, savedPosition, 3 * sizeof(float));
				std::memcpy(view + 12, savedTranslation, 3 * sizeof(float));
				active = false;
			}
			~RestoreShadowCamera() { Restore(); }
		} restore{pWorldPos, pView, origPos, origViewTrans, anchored};
		auto& ctrl = Controller();
		if (ctrl.actor && ctrl.fnActorPose)
		{
			GakuMotion::Vector3 actorPos, hips;
			GakuMotion::Quaternion actorRot;
			if (ctrl.fnActorPose(ctrl.actor, actorPos, actorRot, hips))
			{
				float dx = origPos[0] - actorPos.x;
				float dy = origPos[1] - (actorPos.y + 1.0f);
				float dz = origPos[2] - actorPos.z;
				float dist = std::sqrt(dx * dx + dy * dy + dz * dz);

				if (dist > 2.0f && std::isfinite(dist))
				{
					float scale = 1.8f / dist;
					float anchorPos[3] = {
						actorPos.x + dx * scale,
						(actorPos.y + 1.0f) + dy * scale,
						actorPos.z + dz * scale
					};

					float newTx = -(pView[0] * anchorPos[0] + pView[4] * anchorPos[1] + pView[8] * anchorPos[2]);
					float newTy = -(pView[1] * anchorPos[0] + pView[5] * anchorPos[1] + pView[9] * anchorPos[2]);
					float newTz = -(pView[2] * anchorPos[0] + pView[6] * anchorPos[1] + pView[10] * anchorPos[2]);

					pWorldPos[0] = anchorPos[0];
					pWorldPos[1] = anchorPos[1];
					pWorldPos[2] = anchorPos[2];

					pView[12] = newTx;
					pView[13] = newTy;
					pView[14] = newTz;

					anchored = true;
				}
			}
		}

		InvokeShadowOriginal(self, renderer, renderingData, methodInfo);
		restore.Restore();
		ObserveShadow(self, renderingData, "exit");
	}

	inline void Shutdown()
	{
		projectionBegin = nullptr;
		stageLightingCamera = nullptr;
		secondaryPoseBegin = nullptr;
		independentDofDisabled.store(false, std::memory_order_release);
		sharedBeginEnabled.store(false, std::memory_order_release);
		if (sharedBeginSubscribed) sharedBegin.unsubscribe(sharedBegin.context, SharedCameraBegin, nullptr);
		sharedBeginSubscribed = false;
		sharedBegin = {};
		sharedWritesEnabled.store(false, std::memory_order_release);
		if (sharedWritesSubscribed && sharedWrites.unsubscribe)
		{
			const auto status = sharedWrites.unsubscribe(sharedWrites.context, SharedTransformWritten, nullptr);
			if (status != GAKU_OK && g_hostContext.logWarn) g_hostContext.logWarn(
				"[GakuMotion][Camera] Localify camera-write unsubscribe failed: status=%d", status);
		}
		sharedWritesSubscribed = false;
		sharedWrites = {};
		for (auto& target : sharedWriteTargets) target = nullptr;
		ReleaseVirtualCameras(OnUnityThread());
		Controller().Release(OnUnityThread());
		if (authorityMode && GakuMotion::host::cameraAuthority.unregisterProvider)
		{
			GakuMotion::host::cameraAuthority.unregisterProvider(GakuMotion::host::cameraAuthority.context);
		}
		authorityMode = false;
		ready = false;
		GakuMotion::camera_handoff::nativeAbi.store(false,std::memory_order_release);
		GakuMotion::camera_handoff::renderAvailable.store(false, std::memory_order_release);
		if (renderCoordination.unregisterObserver)
			renderCoordination.unregisterObserver(renderCoordination.context);
		renderCoordination = {};
		// Never disable/uninitialize another module's hooks.
		for (void* target : installed)
		{
			if (GakuMotion::host::active) {
				GakuMotion::host::hooks.release(GakuMotion::host::hooks.context, target);
				continue;
			}
			MH_DisableHook(target);
			MH_RemoveHook(target);
		}
		installed.clear();
		orig_AddRenderPasses = nullptr;
		ownedNativeCamera = ownedNativeTransform = nullptr;
	}

	inline bool Install()
	{
		if (ready) return true;
		unityThreadId = GetCurrentThreadId();
		auto resolve = reinterpret_cast<ResolveIcall>(GetProcAddress(g_gameAssembly, "il2cpp_resolve_icall"));
		if (!RequireDependency("GameAssembly.il2cpp_resolve_icall", reinterpret_cast<void*>(resolve))) return false;
		void* klass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Camera");
		void* object = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Object");
		void* transformClass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Transform");
		getMain = reinterpret_cast<GetMain>(FindMethodPointer(klass, "get_main", 0));
		alive = reinterpret_cast<Alive>(FindMethodPointer(object, "op_Implicit", 1));
		nativeSelf = FindMethodPointer(klass, "get_fieldOfView_Injected", 1) != nullptr;
		if (nativeSelf)
		{
			bool nativeComplete = ResolveNativeSelfField(object);
			auto paramType = reinterpret_cast<MethodParam>(GetProcAddress(g_gameAssembly, "il2cpp_method_get_param"));
			nativeComplete &= RequireDependency("il2cpp_method_get_param", reinterpret_cast<void*>(paramType));
			nativeComplete &= RequireDependency("il2cpp_method_get_flags",
			                                    reinterpret_cast<void*>(g_faceRuntime.methodFlags));
			const char* transformSetters[] = {
				"set_position_Injected", "set_localPosition_Injected", "set_rotation_Injected",
				"set_localRotation_Injected"
			};
			for (const auto* name : transformSetters) nativeComplete &= RequireNativeSelfMethod(
				transformClass, name, 2, paramType);
			for (const auto* name : {
				     "SetPositionAndRotation_Injected", "SetLocalPositionAndRotation_Injected",
				     "InverseTransformPoint_Injected"
			     })
				nativeComplete &= RequireNativeSelfMethod(transformClass, name, 3, paramType);
			for (const auto* name : {
				     "get_fieldOfView_Injected", "get_orthographicSize_Injected", "get_orthographic_Injected"
			     })
				nativeComplete &= RequireNativeSelfMethod(klass, name, 1, paramType);
			for (const auto* name : {
				     "set_fieldOfView_Injected", "set_orthographicSize_Injected", "set_orthographic_Injected"
			     })
				nativeComplete &= RequireNativeSelfMethod(klass, name, 2, paramType);
			if (!nativeComplete) return false;
		}
		// The old ABI is accepted only by its exact signature. New Unity versions
		// expose static _Injected calls taking the native m_CachedPtr IntPtr.
		auto resolveCall = [&](const char* legacy, const char* current)
		{
			return nativeSelf ? ResolveCameraIcall(resolve, current) : resolve(legacy);
		};
		inversePoint = reinterpret_cast<InversePoint>(resolveCall(
			"UnityEngine.Transform::InverseTransformPoint_Injected(UnityEngine.Vector3&,UnityEngine.Vector3&)",
			"UnityEngine.Transform::InverseTransformPoint_Injected(System.IntPtr,UnityEngine.Vector3&,UnityEngine.Vector3&)"));
		getFov = reinterpret_cast<GetFloat>(resolveCall("UnityEngine.Camera::get_fieldOfView()",
		                                                "UnityEngine.Camera::get_fieldOfView_Injected(System.IntPtr)"));
		getSize = reinterpret_cast<GetFloat>(resolveCall("UnityEngine.Camera::get_orthographicSize()",
		                                                 "UnityEngine.Camera::get_orthographicSize_Injected(System.IntPtr)"));
		getOrthographic = reinterpret_cast<GetBool>(resolveCall("UnityEngine.Camera::get_orthographic()",
		                                                        "UnityEngine.Camera::get_orthographic_Injected(System.IntPtr)"));
		ResolveProjectionAccess(klass, resolve);
		bool complete = true;
		complete &= RequireDependency("UnityEngine.Camera class", klass);
		complete &= RequireDependency("UnityEngine.Object class", object);
		complete &= RequireDependency("Camera.get_main method", reinterpret_cast<void*>(getMain));
		complete &= RequireDependency("Object.op_Implicit method", reinterpret_cast<void*>(alive));
		complete &= RequireDependency("Transform.InverseTransformPoint_Injected icall",
		                              reinterpret_cast<void*>(inversePoint));
		complete &= RequireDependency("Camera.get_fieldOfView icall", reinterpret_cast<void*>(getFov));
		complete &= RequireDependency("Camera.get_orthographicSize icall", reinterpret_cast<void*>(getSize));
		complete &= RequireDependency("Camera.get_orthographic icall", reinterpret_cast<void*>(getOrthographic));
		complete &= RequireDependency("Transform.get_parent method", reinterpret_cast<void*>(g_getParentNative));
		complete &= RequireDependency("Transform.get_position method", reinterpret_cast<void*>(g_getWorldPosNative));
		complete &= RequireDependency("Transform.get_rotation method", reinterpret_cast<void*>(g_getWorldRotNative));
		complete &= RequireDependency("Component.get_transform method",
		                              reinterpret_cast<void*>(g_getComponentTransformNative));
		if (!complete) return false;
		const bool useAuthority = GakuMotion::host::active &&
			GakuMotion::host::camera.writeState &&
			GakuMotion::host::cameraAuthority.registerProvider &&
			GakuMotion::host::camera.isReady && GakuMotion::host::camera.isReady(GakuMotion::host::camera.context);
		authorityMode = useAuthority;
		if (!useAuthority)
		{
			MH_STATUS status = GakuMotion::host::active ? MH_OK : MH_Initialize();
			if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED)
			{
				if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][Camera] MH_Initialize failed: %s",
				                                                 MH_StatusToString(status));
				return false;
			}
			struct Entry
			{
				const char* name;
				const char* current;
				void* detour;
				void** original;
				int sharedKind{-1};
				void* target{nullptr};
			};
			Entry entries[] = {
				{
					"UnityEngine.Transform::set_position_Injected(UnityEngine.Vector3&)",
					"UnityEngine.Transform::set_position_Injected(System.IntPtr,UnityEngine.Vector3&)",
					(void*)WorldPosition, (void**)&worldPosition, GAKULOCALIFY_CAMERA_WORLD_POSITION
				},
				{
					"UnityEngine.Transform::set_localPosition_Injected(UnityEngine.Vector3&)",
					"UnityEngine.Transform::set_localPosition_Injected(System.IntPtr,UnityEngine.Vector3&)",
					(void*)LocalPosition, (void**)&localPosition, GAKULOCALIFY_CAMERA_LOCAL_POSITION
				},
				{
					"UnityEngine.Transform::set_rotation_Injected(UnityEngine.Quaternion&)",
					"UnityEngine.Transform::set_rotation_Injected(System.IntPtr,UnityEngine.Quaternion&)",
					(void*)WorldRotation, (void**)&worldRotation, GAKULOCALIFY_CAMERA_WORLD_ROTATION
				},
				{
					"UnityEngine.Transform::set_localRotation_Injected(UnityEngine.Quaternion&)",
					"UnityEngine.Transform::set_localRotation_Injected(System.IntPtr,UnityEngine.Quaternion&)",
					(void*)LocalRotation, (void**)&localRotation
				},
				{
					"UnityEngine.Transform::SetPositionAndRotation_Injected(UnityEngine.Vector3&,UnityEngine.Quaternion&)",
					"UnityEngine.Transform::SetPositionAndRotation_Injected(System.IntPtr,UnityEngine.Vector3&,UnityEngine.Quaternion&)",
					(void*)WorldPose, (void**)&worldPose, GAKULOCALIFY_CAMERA_WORLD_POSE
				},
				{
					"UnityEngine.Transform::SetLocalPositionAndRotation_Injected(UnityEngine.Vector3&,UnityEngine.Quaternion&)",
					"UnityEngine.Transform::SetLocalPositionAndRotation_Injected(System.IntPtr,UnityEngine.Vector3&,UnityEngine.Quaternion&)",
					(void*)LocalPose, (void**)&localPose
				},
				{
					"UnityEngine.Camera::set_fieldOfView(System.Single)",
					"UnityEngine.Camera::set_fieldOfView_Injected(System.IntPtr,System.Single)", (void*)Fov, (void**)&setFov
				},
				{
					"UnityEngine.Camera::set_orthographicSize(System.Single)",
					"UnityEngine.Camera::set_orthographicSize_Injected(System.IntPtr,System.Single)", (void*)Size,
					(void**)&setSize
				},
				{
					"UnityEngine.Camera::set_orthographic(System.Boolean)",
					"UnityEngine.Camera::set_orthographic_Injected(System.IntPtr,System.Boolean)", (void*)Orthographic,
					(void**)&setOrthographic
				},
			};
			void* sharedTargets[GAKULOCALIFY_CAMERA_WRITE_COUNT]{};
			for (auto& e : entries)
			{
				e.target = resolveCall(e.name, e.current);
				if (!RequireDependency(nativeSelf ? e.current : e.name, e.target))
				{
					Shutdown();
					return false;
				}
				if (e.sharedKind >= 0) sharedTargets[e.sharedKind] = e.target;
			}
			if (!SubscribeSharedTransformWrites(sharedTargets))
			{
				Shutdown();
				return false;
			}
			for (const auto& e : entries)
			{
				if (!InstallHook(nativeSelf ? e.current : e.name, e.target, e.detour, e.original, e.sharedKind))
				{
					if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][Camera] hook unavailable: %s", e.name);
					Shutdown();
					return false;
				}
			}
		}
		void* pipeline = FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "RenderPipeline");
		void* manager = FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "RenderPipelineManager");
		if (!useAuthority)
		{
			void* begin = FindMethodPointer(pipeline, "BeginCameraRendering", 2);
			void* managerBegin = FindMethodPointer(manager, "BeginCameraRendering", 2);
			if (g_hostContext.logInfo)
				g_hostContext.logInfo(
					"[GakuMotion][Camera] render boundary: pipelineClass=%p begin=%p managerClass=%p begin=%p",
					pipeline, begin, manager, managerBegin);
			if (!begin && !managerBegin && g_hostContext.logWarn)
				g_hostContext.logWarn(
					"[GakuMotion][Camera] missing required dependency: RenderPipeline/Manager.BeginCameraRendering method");
			bool sharedRenderSelected = false;
			if (!ConnectSharedCameraBegin(begin, managerBegin, sharedRenderSelected) ||
				(!sharedRenderSelected && ((!begin && !managerBegin) ||
				(begin && !InstallHook("RenderPipeline.BeginCameraRendering", begin, (void*)BeforeCameraRendering,
				                (void**)&render)) ||
				(managerBegin && managerBegin != begin && !InstallHook("RenderPipelineManager.BeginCameraRendering", managerBegin,
				                                                (void*)BeforeCameraRenderingManager,
				                                                (void**)&managerRender)))))
			{
				Shutdown();
				return false;
			}
		}
		else
		{
			GakuCameraProviderCallbacksV1 callbacks{};
			callbacks.abiVersion = GAKU_CAMERA_AUTHORITY_VERSION;
			callbacks.structSize = sizeof(callbacks);
			callbacks.providerId = "gakumotion";
			callbacks.userData = nullptr;
			callbacks.onReleaseRequested = [](void*, uint64_t leaseId, uint32_t)
			{
				if (!OnUnityThread()) return;
				std::lock_guard<std::recursive_mutex> stateLock(GakuMotion::Core::Instance().stateMutex);
				const bool confirmed = Controller().ReleaseForHandoff(leaseId);
				if (g_hostContext.logInfo) g_hostContext.logInfo(
					"[GakuMotion][CameraAuthority] handoff release requested lease=%llu confirmed=%d",
					static_cast<unsigned long long>(leaseId), confirmed ? 1 : 0);
			};
			callbacks.onAuthorityAvailable = [](void*, uint64_t epoch)
			{
				if (!OnUnityThread()) return;
				std::lock_guard<std::recursive_mutex> stateLock(GakuMotion::Core::Instance().stateMutex);
				Controller().OnAuthorityAvailable(epoch);
				if (g_hostContext.logInfo) g_hostContext.logInfo(
					"[GakuMotion][CameraAuthority] authority available again epoch=%llu",
					static_cast<unsigned long long>(epoch));
			};
			callbacks.onBeforeCameraRender = [](void*, uint64_t, void* camera)
			{
				if (!OnUnityThread()) return;
				std::lock_guard<std::recursive_mutex> stateLock(GakuMotion::Core::Instance().stateMutex);
				Controller().BeforeRender(camera);
				if (projectionBegin) projectionBegin(camera);
				if (stageLightingCamera) stageLightingCamera(camera);
				if (secondaryPoseBegin) secondaryPoseBegin(camera);
			};
			const auto reg = GakuMotion::host::cameraAuthority.registerProvider(
				GakuMotion::host::cameraAuthority.context, &callbacks);
			if (reg != GAKU_OK)
			{
				if (g_hostContext.logWarn) g_hostContext.logWarn(
					"[GakuMotion][CameraAuthority] registerProvider failed: status=%d", static_cast<int>(reg));
				Shutdown();
				return false;
			}
			if (g_hostContext.logInfo) g_hostContext.logInfo(
				"[GakuMotion][CameraAuthority] connected to gakuloader.camera-authority (zero direct camera hooks)");
		}
		il2cppArrayLength = reinterpret_cast<Il2CppArrayLengthFn>(GetProcAddress(g_gameAssembly, "il2cpp_array_length"));

		// Hook DrawActorShadowPass.AddRenderPasses for actor shadow experiments (anchor / bypass)
		void* drawShadowPassKlass = FindClass("vl-unity.Runtime.dll", "VL.Rendering", "DrawActorShadowPass");
		if (drawShadowPassKlass)
		{
			const auto metadata = GroundShadowProbeBootstrap::Resolve(g_gameAssembly).method;
			void* rendererClass = FindClass("Unity.RenderPipelines.Universal.Runtime.dll", "UnityEngine.Rendering.Universal", "ScriptableRenderer");
			void* dataClass = FindClass("Unity.RenderPipelines.Universal.Runtime.dll", "UnityEngine.Rendering.Universal", "RenderingData");
			const void* method = rendererClass && dataClass ? metadata.Find(drawShadowPassKlass, "AddRenderPasses", false,
				{0x01}, {{0x12, rendererClass}, {0x11, dataClass, true}}) : nullptr;
			void* pAddPasses = GroundShadowProbeBootstrap::MethodPointer(method);
			if (pAddPasses)
			{
				InstallHook("DrawActorShadowPass.AddRenderPasses", pAddPasses,
					 reinterpret_cast<void*>(Detour_AddRenderPasses),
					 reinterpret_cast<void**>(&orig_AddRenderPasses));
			}
		}

		// Resolve Cinemachine classes
		brainKlass = FindCinemachineClass("CinemachineBrain");
		if (brainKlass && il2cpp_class_get_type && il2cpp_type_get_object)
		{
			brainTypeObj = il2cpp_type_get_object(il2cpp_class_get_type(brainKlass));
			brainGetActiveVcamMethod = il2cpp_class_get_method_from_name(brainKlass, "get_ActiveVirtualCamera", 0);
			void* csField = g_faceRuntime.findField ? g_faceRuntime.findField(brainKlass, "<CurrentCameraState>k__BackingField") : nullptr;
			if (csField && il2cpp_field_get_offset) brainCurrentStateOffset = il2cpp_field_get_offset(csField);
		}

		vcamKlass = FindCinemachineClass("CinemachineVirtualCamera");
		if (vcamKlass && il2cpp_class_get_type && il2cpp_type_get_object)
		{
			vcamTypeObj = il2cpp_type_get_object(il2cpp_class_get_type(vcamKlass));
			vcamLensField = g_faceRuntime.findField ? g_faceRuntime.findField(vcamKlass, "m_Lens") : nullptr;
			if (vcamLensField && il2cpp_field_get_offset) vcamLensOffset = il2cpp_field_get_offset(vcamLensField);
			vcamStateField = g_faceRuntime.findField ? g_faceRuntime.findField(vcamKlass, "m_State") : nullptr;
			if (vcamStateField && il2cpp_field_get_offset) vcamStateOffset = il2cpp_field_get_offset(vcamStateField);
		}

		lensSettingsKlass = FindCinemachineClass("LensSettings");
		if (lensSettingsKlass && g_faceRuntime.findField)
		{
			lensFovField = g_faceRuntime.findField(lensSettingsKlass, "FieldOfView");
			if (lensFovField && il2cpp_field_get_offset)
			{
				lensFovOffset = il2cpp_field_get_offset(lensFovField);
				unboxedLensFovOffset = GetUnboxedFieldOffset(lensFovField);
			}
		}

		cameraStateKlass = FindCinemachineClass("CameraState");
		if (cameraStateKlass && g_faceRuntime.findField)
		{
			cameraStateLensField = g_faceRuntime.findField(cameraStateKlass, "<Lens>k__BackingField");
			if (cameraStateLensField && il2cpp_field_get_offset)
			{
				cameraStateLensOffset = il2cpp_field_get_offset(cameraStateLensField);
				unboxedCameraStateLensOffset = GetUnboxedFieldOffset(cameraStateLensField);
			}
		}

		void* systemTypeClass = FindClass("mscorlib.dll", "System", "Type");
		if (!systemTypeClass) systemTypeClass = FindClass("mscorlib", "System", "Type");
		ObjectFinderMetadata finderMetadata;
		finderMetadata.nextMethod = reinterpret_cast<decltype(finderMetadata.nextMethod)>(
			GetProcAddress(g_gameAssembly, "il2cpp_class_get_methods"));
		finderMetadata.methodName = reinterpret_cast<decltype(finderMetadata.methodName)>(
			GetProcAddress(g_gameAssembly, "il2cpp_method_get_name"));
		finderMetadata.parameterCount = reinterpret_cast<decltype(finderMetadata.parameterCount)>(
			GetProcAddress(g_gameAssembly, "il2cpp_method_get_param_count"));
		finderMetadata.isGeneric = reinterpret_cast<decltype(finderMetadata.isGeneric)>(
			GetProcAddress(g_gameAssembly, "il2cpp_method_is_generic"));
		finderMetadata.parameterType = reinterpret_cast<MethodParam>(
			GetProcAddress(g_gameAssembly, "il2cpp_method_get_param"));
		finderMetadata.classFromType = reinterpret_cast<decltype(finderMetadata.classFromType)>(
			GetProcAddress(g_gameAssembly, "il2cpp_class_from_type"));
		finderMetadata.elementClass = reinterpret_cast<decltype(finderMetadata.elementClass)>(
			GetProcAddress(g_gameAssembly, "il2cpp_class_get_element_class"));
		findObjectOfTypeMethod = const_cast<void*>(FindObjectFinder(object, systemTypeClass,
			"FindObjectOfType", false, finderMetadata));
		findObjectsOfTypeMethod = const_cast<void*>(FindObjectFinder(object, systemTypeClass,
			"FindObjectsOfType", true, finderMetadata));
		if (g_hostContext.logInfo)
			g_hostContext.logInfo("[GakuMotion][Camera] exact Object finders: single=%p array=%p",
				findObjectOfTypeMethod, findObjectsOfTypeMethod);

		// Resolve Photography Focus & DoF classes
		actCtrlKlass = FindPhotographyClass("PhotographyActivityController");
		if (actCtrlKlass)
		{
			if (il2cpp_class_get_type && il2cpp_type_get_object)
				actCtrlTypeObj = il2cpp_type_get_object(il2cpp_class_get_type(actCtrlKlass));
			if (g_faceRuntime.findField)
				actCtrlModelField = g_faceRuntime.findField(actCtrlKlass, "_model");
			if (actCtrlModelField && il2cpp_field_get_offset)
				actCtrlModelOffset = il2cpp_field_get_offset(actCtrlModelField);
		}
		modelKlass = FindPhotographyClass("PhotographyActivityControllerModel");
		if (modelKlass && g_faceRuntime.findMethod)
		{
			modelSetFocalPointMethod = g_faceRuntime.findMethod(modelKlass, "SetFocalPoint", 1);
		}

		if (g_hostContext.logInfo)
		{
			g_hostContext.logInfo("[GakuMotion][Cinemachine] vcamKlass=%p lensOffset=%d unboxedFovOffset=%d brain=%p activeMethod=%p",
			                      vcamKlass, vcamLensOffset, unboxedLensFovOffset, brainKlass, brainGetActiveVcamMethod);
			g_hostContext.logInfo("[GakuMotion][DoF] actCtrlKlass=%p modelField=%p modelOffset=%d modelKlass=%p setFocalPoint=%p",
			                      actCtrlKlass, actCtrlModelField, actCtrlModelOffset, modelKlass, modelSetFocalPointMethod);
		}

		ready = true;
		GakuMotion::camera_handoff::nativeAbi.store(nativeSelf, std::memory_order_release);
		GakuMotion::camera_handoff::renderAvailable.store(!useAuthority || ConnectRenderCoordination(),
			std::memory_order_release);
		sharedWritesEnabled.store(sharedWritesSubscribed, std::memory_order_release);
		auto& c = Controller();
		c.fnGetCamera = []() -> void* { return OnUnityThread() ? getMain(nullptr) : nullptr; };
		c.fnGetTransform = HelperGetComponentTransform;
		c.fnAlive = IsAlive;
		c.fnWrite = Write;
		c.fnRead = Read;
		c.fnReadProjection = ReadProjection;
		c.fnReadFocus = ReadStudioFocus;
		c.fnReleaseVcam = ReleaseVirtualCameras;
		c.fnReleaseVcamForCapture = ReleaseVirtualCamerasForCapture;
		c.fnReleaseVcamForHandoff = ReleaseVirtualCamerasForHandoff;
		c.fnWriteFovFallback = [](void* camera, float fov)
		{
			if (setFov && camera)
			{
				void* cameraSelf = Self(camera);
				if (cameraSelf) setFov(cameraSelf, fov);
			}
		};
		c.fnActorPose = [](void* actor, GakuMotion::Vector3& origin, GakuMotion::Quaternion& rotation,
		                   GakuMotion::Vector3& hips)
		{
			if (!IsAlive(actor)) return false;
			void* root = HelperGetComponentTransform(actor);
			void* hip = HelperGetBoneTransform(actor, 0);
			if (!IsAlive(root) || !IsAlive(hip)) return false;
			auto p = g_getWorldPosNative(root);
			auto h = g_getWorldPosNative(hip);
			auto q = g_getWorldRotNative(root);
			// Main playback applies XYZ to the hips world target rather than the
			// actor component. Include it in the camera's logical scene anchor.
			const auto& controller = GakuMotion::Core::Instance().player.controller;
			origin = GakuMotion::Vector3{p.x, p.y, p.z} + controller.initialPositionOffset;
			hips = {h.x, h.y, h.z};
			rotation = {q.x, q.y, q.z, q.w};
			float norm = GakuMotion::Quaternion::Dot(rotation, rotation);
			if (!std::isfinite(norm) || norm < 1e-8f) return false;
			rotation = rotation.Normalized();
			return GakuMotion::CameraFinite(origin) && GakuMotion::CameraFinite(hips);
		};
		c.fnCameraPosition = [](GakuMotion::Vector3& position)
		{
			if (!OnUnityThread() || !getMain) return false;
			void* camera = getMain(nullptr);
			if (!IsAlive(camera)) return false;
			void* transform = HelperGetComponentTransform(camera);
			if (!IsAlive(transform)) return false;
			const auto p = g_getWorldPosNative(transform);
			position = {p.x, p.y, p.z};
			return GakuMotion::CameraFinite(position);
		};
		c.fnFollowTarget = [](void* actor, GakuMotion::CameraFollowTarget target, GakuMotion::Vector3& position)
		{
			const int hid = GakuMotion::CameraFollowTargetBoneId(target);
			if (hid < 0 || !IsAlive(actor)) return false;
			void* bone = HelperGetBoneTransform(actor, hid);
			if (!IsAlive(bone)) return false;
			const auto p = g_getWorldPosNative(bone);
			position = {p.x, p.y, p.z};
			return GakuMotion::CameraFinite(position);
		};
		if (authorityMode)
		{
			c.fnWriteOverrides = WriteOverridesOnly;
			c.fnAcquireAuthority = [](void* cam, uint64_t& outLeaseId, uint64_t& outEpoch) -> bool
			{
				if (!GakuMotion::host::cameraAuthority.acquireLease) return false;
				uint32_t state = 0;
				const auto st = GakuMotion::host::cameraAuthority.acquireLease(
					GakuMotion::host::cameraAuthority.context, cam,
					GAKU_CAMERA_RES_POSE | GAKU_CAMERA_RES_LENS | GAKU_CAMERA_RES_FOCUS | GAKU_CAMERA_RES_CINEMACHINE,
					GAKU_CAMERA_ACQUIRE_DEFAULT, &outLeaseId, &state, &outEpoch);
				return st == GAKU_OK && state == GAKU_CAMERA_LEASE_ACTIVE && outLeaseId != 0;
			};
			c.fnReleaseAuthority = [](uint64_t leaseId, bool restoreNative)
			{
				if (!GakuMotion::host::cameraAuthority.releaseLease || leaseId == 0) return;
				GakuMotion::host::cameraAuthority.releaseLease(
					GakuMotion::host::cameraAuthority.context, leaseId,
					restoreNative ? GAKU_CAMERA_RELEASE_RESTORE_NATIVE : GAKU_CAMERA_RELEASE_HANDOFF);
			};
			c.fnConfirmAuthorityRelease = [](uint64_t leaseId, int32_t status)
			{
				if (!GakuMotion::host::cameraAuthority.confirmRelease || leaseId == 0) return;
				GakuMotion::host::cameraAuthority.confirmRelease(
					GakuMotion::host::cameraAuthority.context, leaseId, static_cast<GakuStatus>(status));
			};
			c.fnGetAuthorityLeaseState = [](uint64_t leaseId, uint32_t& outState, uint64_t& outEpoch) -> bool
			{
				if (!GakuMotion::host::cameraAuthority.getLeaseState || leaseId == 0) return false;
				return GakuMotion::host::cameraAuthority.getLeaseState(
					GakuMotion::host::cameraAuthority.context, leaseId, &outState, &outEpoch) == GAKU_OK;
			};
			c.fnSubmitAuthority = [](uint64_t leaseId, const GakuMotion::CameraFrame& desired) -> bool
			{
				if (!GakuMotion::host::cameraAuthority.submitState || leaseId == 0) return false;
				GakuCameraDesiredStateV1 req{};
				req.abiVersion = GAKU_CAMERA_AUTHORITY_VERSION;
				req.structSize = sizeof(req);
				req.resourceMask = GAKU_CAMERA_RES_POSE | GAKU_CAMERA_RES_LENS;
				req.suppressMask = 0;
				req.position[0] = desired.position.x;
				req.position[1] = desired.position.y;
				req.position[2] = desired.position.z;
				req.rotation[0] = desired.rotation.x;
				req.rotation[1] = desired.rotation.y;
				req.rotation[2] = desired.rotation.z;
				req.rotation[3] = desired.rotation.w;
				req.fov = desired.fov;
				req.orthographicSize = desired.orthographicSize;
				req.stateFlags = (desired.flags & 1u) != 0 ? GAKU_CAMERA_STATE_ORTHOGRAPHIC : 0u;
				return GakuMotion::host::cameraAuthority.submitState(
					GakuMotion::host::cameraAuthority.context, leaseId, &req) == GAKU_OK;
			};
		}
		c.Publish();
		return true;
	}
} // namespace CameraBridge
