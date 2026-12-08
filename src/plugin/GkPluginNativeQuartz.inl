	struct NativeQuartzMetadata
	{
		void* driverType{};
		void* waistType{};
		const void* getComponent{};
		const void* activeAndEnabled{};
		void* setting{};
		void* weight{};
		void* waistReference{};
		void* thighReference{};
		const void* calcWaist{};
		void* resultClass{};
		void* resultRotation{};
		void* resultPosition{};
	};

	const NativeQuartzMetadata& QuartzMetadata()
	{
		static const auto access = []
		{
			NativeQuartzMetadata data;
			const auto& metadata = StageLoader::metadata;
			if (!il2cpp_class_get_type || !il2cpp_type_get_object || !g_faceRuntime.objectClass ||
			    !g_faceRuntime.findField || !g_faceRuntime.fieldFlags || !g_faceRuntime.fieldType ||
			    !g_faceRuntime.readField || !metadata.classFromType || !metadata.byRef ||
			    !metadata.typeCode || !StageLoader::valueSize) return data;
			auto actorAnimation = [](const char* name)
			{
				return FindClass("ActorAnimation.Runtime.dll", "ActorAnimation", name);
			};
			auto typeObject = [](void* klass)
			{
				return klass ? il2cpp_type_get_object(il2cpp_class_get_type(klass)) : nullptr;
			};
			void* type = FindClass("mscorlib.dll", "System", "Type");
			void* behaviour = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Behaviour");
			if (!type || !g_componentKlass || !StageLoader::goClass) return data;
			data.getComponent = metadata.Find(g_componentKlass, "GetComponent", false,
				{0x12, g_componentKlass}, {{0x12, type}});
			data.activeAndEnabled = metadata.Find(behaviour, "get_isActiveAndEnabled", false, {0x02}, {});
			data.driverType = typeObject(actorAnimation("ActorAnimationQuartzDriverBoneBase"));

			// DMM 2026-11-08 dump, ActorAnimationQuartzDriverWaistJobBone.Execute:
			// use the two authored reference transforms and the serialized weight.
			void* waist = actorAnimation("ActorAnimationQuartzDriverWaistBone");
			void* settingClass = actorAnimation("ActorAnimationQuartzDriverWaistSetting");
			void* float3 = FindClass("Unity.Mathematics.dll", "Unity.Mathematics", "float3");
			void* quaternion = FindClass("Unity.Mathematics.dll", "Unity.Mathematics", "quaternion");
			uint32_t alignment{};
			if (!waist || !settingClass || !float3 || !quaternion ||
			    StageLoader::valueSize(float3, &alignment) != sizeof(float) * 3 ||
			    StageLoader::valueSize(quaternion, &alignment) != sizeof(float) * 4) return data;
			auto field = [&](void* owner, const char* name, GakuMotion::ExactMethodMetadata::Type expected)
			{
				void* found = g_faceRuntime.findField(owner, name);
				return found && !(g_faceRuntime.fieldFlags(found) & 0x10) &&
					metadata.Matches(g_faceRuntime.fieldType(found), expected) ? found : nullptr;
			};
			data.waistType = typeObject(waist);
			data.setting = field(waist, "setting", {0x12, settingClass});
			data.weight = field(settingClass, "weight", {0x0c});
			data.waistReference = field(settingClass, "referenceWaistOffsetBone", {0x12, StageLoader::goClass});
			data.thighReference = field(settingClass, "referenceThighOffsetBone", {0x12, StageLoader::goClass});
			data.calcWaist = metadata.Find(waist, "Calc", true, {0x15},
				{{0x11, float3}, {0x11, quaternion}, {0x11, float3}, {0x0c}});
			if (!data.calcWaist) return data;
			data.resultClass = metadata.classFromType(metadata.result(data.calcWaist));
			if (data.resultClass)
			{
				data.resultRotation = field(data.resultClass, "Item1", {0x11, quaternion});
				data.resultPosition = field(data.resultClass, "Item2", {0x11, float3});
			}
			return data;
		}();
		return access;
	}

	void* ActiveQuartzDriver(void* transform, void* type, const NativeQuartzMetadata& metadata)
	{
		if (!transform || !type || !metadata.activeAndEnabled) return nullptr;
		void* args[]{type};
		void* driver = StageLoader::Invoke(metadata.getComponent, transform, args);
		return driver && StageLoader::ReadBool(metadata.activeAndEnabled, driver) ? driver : nullptr;
	}

	bool HasActiveQuartzDriver(void* transform)
	{
		if (!ProtectionOnUnityThread()) return false;
		const auto& metadata = QuartzMetadata();
		return ActiveQuartzDriver(transform, metadata.driverType, metadata) != nullptr;
	}

	bool SolveNativeWaist(const GakuMotion::WaistSupportChain& chain, const GakuMotion::Vector3& waistPosition,
	                      const GakuMotion::Quaternion& waistRotation, const GakuMotion::Vector3& thighPosition,
	                      GakuMotion::Quaternion& localRotation, GakuMotion::Vector3& worldPosition)
	{
		using namespace GakuMotion;
		const auto& core = Core::Instance();
		if (!core.config.nativeQuartzHelpers || core.player.controller.auxDriveMode != kAuxNormal ||
		    !ProtectionOnUnityThread() || !waist_support::Finite(waistPosition) || !waist_support::Finite(thighPosition)) return false;
		const float norm = Quaternion::Dot(waistRotation, waistRotation);
		if (!std::isfinite(norm) || std::abs(norm - 1.f) > .001f) return false;
		const auto& metadata = QuartzMetadata();
		if (!metadata.setting || !metadata.weight || !metadata.waistReference || !metadata.thighReference ||
		    !metadata.resultRotation || !metadata.resultPosition || !StageLoader::goTransform) return false;
		void* driver = ActiveQuartzDriver(chain.helper, metadata.waistType, metadata);
		if (!driver) return false;
		void* setting = nullptr;
		g_faceRuntime.readField(driver, metadata.setting, &setting);
		if (!setting) return false;
		void* waist = nullptr;
		void* thigh = nullptr;
		float weight = 0.f;
		g_faceRuntime.readField(setting, metadata.waistReference, &waist);
		g_faceRuntime.readField(setting, metadata.thighReference, &thigh);
		g_faceRuntime.readField(setting, metadata.weight, &weight);
		if (!waist || !thigh || !std::isfinite(weight) ||
		    StageLoader::Invoke(StageLoader::goTransform, waist) != chain.waistOffset ||
		    StageLoader::Invoke(StageLoader::goTransform, thigh) != chain.thighOffset) return false;

		float p[]{waistPosition.x, waistPosition.y, waistPosition.z};
		float q[]{waistRotation.x, waistRotation.y, waistRotation.z, waistRotation.w};
		float t[]{thighPosition.x, thighPosition.y, thighPosition.z};
		void* args[]{p, q, t, &weight};
		void* output = StageLoader::Invoke(metadata.calcWaist, nullptr, args);
		if (!output || g_faceRuntime.objectClass(output) != metadata.resultClass) return false;
		float rotation[4]{}, position[3]{};
		g_faceRuntime.readField(output, metadata.resultRotation, rotation);
		g_faceRuntime.readField(output, metadata.resultPosition, position);
		const Quaternion solvedRotation{rotation[0], rotation[1], rotation[2], rotation[3]};
		const Vector3 solvedPosition{position[0], position[1], position[2]};
		const float resultNorm = Quaternion::Dot(solvedRotation, solvedRotation);
		if (!std::isfinite(resultNorm) || std::abs(resultNorm - 1.f) > .001f ||
		    !waist_support::Finite(solvedPosition)) return false;
		localRotation = solvedRotation;
		worldPosition = solvedPosition;
		return true;
	}
