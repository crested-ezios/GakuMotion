// Isolated diagnostics. A descriptor names the requested model. The built
// costume is verified only by matching the sampled renderer to its live part.
namespace WristMeshProbe
{
	struct CostumeIdentity
	{
		std::string character, costumeAssetId, descriptorBodyAsset, builtBodyAsset;
		const char* status = "unavailable";
	};

	namespace CostumeRead
	{
		using namespace ShoeMeshProbe;
		using Clock = std::chrono::steady_clock;
		constexpr int kMaxParts = 32, kMaxPartRenderers = 64;
		constexpr std::string_view kList = "System.Collections.Generic.List<";
		constexpr std::string_view kPartNamespace = "Campus.Common.";

		inline std::string ObjectType(void* object)
		{
			void* klass = ObjectClass(object);
			return klass && api.classType ? TypeName(api.classType(klass)) : std::string{};
		}

		inline Method Getter(void* klass, const char* name, const char* result)
		{
			for (int depth = 0; klass && depth < 8; ++depth)
			{
				if (const auto method = IdentityMethod(klass, name, result, {})) return method;
				klass = g_faceRuntime.parentClass ? g_faceRuntime.parentClass(klass) : nullptr;
			}
			return nullptr;
		}

		inline std::string TextGetter(void* object, const char* name)
		{
			std::string error;
			Pin value(Invoke(Getter(ObjectClass(object), name, "System.String"), object, nullptr, error));
			return error.empty() ? ManagedString(value.Get()) : std::string{};
		}

		inline std::string ListElement(std::string_view type)
		{
			if (!type.starts_with(kList) || !type.ends_with('>')) return {};
			type.remove_prefix(kList.size());
			type.remove_suffix(1);
			return type.empty() || type.find_first_of("<>,[]&* ") != std::string_view::npos
				? std::string{} : std::string(type);
		}

		inline Method PartsGetter(void* klass, std::string& returnType, std::string& partType)
		{
			if (!api.methods || !api.methodName || !api.paramCount || !api.returnType || !api.flags) return nullptr;
			for (int depth = 0; klass && depth < 8; ++depth)
			{
				Method selected{};
				void* iter{};
				while (const Method method = api.methods(klass, &iter))
				{
					const char* name = api.methodName(method);
					if (!name || std::string_view(name) != "GetModelPartsList" || api.paramCount(method) != 0) continue;
					if (selected) return nullptr;
					uint32_t impl{};
					if (api.flags(method, &impl) & 0x10) return nullptr;
					returnType = TypeName(api.returnType(method));
					partType = ListElement(returnType);
					if (!partType.starts_with(kPartNamespace)) return nullptr;
					selected = method;
				}
				if (selected) return selected;
				klass = g_faceRuntime.parentClass ? g_faceRuntime.parentClass(klass) : nullptr;
			}
			return nullptr;
		}

		enum class PartMatch { Unknown, Absent, Present };

		inline PartMatch MatchRenderer(void* part, void* renderer, Clock::time_point deadline)
		{
			if (!renderer || !g_faceRuntime.findField || !g_faceRuntime.fieldFlags ||
			    !g_faceRuntime.fieldType || !g_faceRuntime.readField) return PartMatch::Unknown;

			void* field = g_faceRuntime.findField(ObjectClass(part), "renderers");
			if (!field || (g_faceRuntime.fieldFlags(field) & 0x10)) return PartMatch::Unknown;
			const std::string type = TypeName(g_faceRuntime.fieldType(field));
			const bool array = type.ends_with("[]");
			const std::string element = array ? type.substr(0, type.size() - 2) : ListElement(type);
			if (element != "UnityEngine.Renderer" && element != "UnityEngine.SkinnedMeshRenderer")
				return PartMatch::Unknown;

			void* raw{};
			g_faceRuntime.readField(part, field, &raw);
			Pin collection(raw);
			if (!collection.Get() || ObjectType(collection.Get()) != type) return PartMatch::Unknown;
			std::string error;
			int count{};
			Method getItem{};
			if (array)
			{
				const auto length = ArrayLength(collection.Get());
				if (length > kMaxPartRenderers) return PartMatch::Unknown;
				count = static_cast<int>(length);
			}
			else
			{
				void* klass = ObjectClass(collection.Get());
				getItem = IdentityMethod(klass, "get_Item", element.c_str(), {"System.Int32"});
				if (!getItem || !Primitive(Getter(klass, "get_Count", "System.Int32"),
				    collection.Get(), 0x08, &count, error) || count < 0 || count > kMaxPartRenderers)
					return PartMatch::Unknown;
			}

			for (int i = 0; i < count; ++i)
			{
				if (Clock::now() >= deadline) return PartMatch::Unknown;
				void* args[] = {&i};
				Pin item(array ? Element(collection.Get(), i, error) : Invoke(getItem, collection.Get(), args, error));
				if (!error.empty()) return PartMatch::Unknown;
				if (item.Get() == renderer) return PartMatch::Present;
			}
			return PartMatch::Absent;
		}

		inline std::string CostumeKey(std::string_view asset)
		{
			constexpr std::string_view prefix = "mdl_chr_", suffix = "_body";
			if (asset.size() <= prefix.size() + suffix.size() || !asset.starts_with(prefix) ||
			    !asset.ends_with(suffix)) return {};
			asset.remove_prefix(prefix.size());
			asset.remove_suffix(suffix.size());
			for (const char c : asset)
				if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return {};
			return std::string(asset);
		}
	}

	inline CostumeIdentity ReadCostumeIdentity(const GakuMotion::Core& core, void* actor, void* renderer)
	{
		using namespace ShoeMeshProbe;
		using namespace CostumeRead;
		CostumeIdentity out;
		if (!ProtectionOnUnityThread()) return out;
		const auto* entry = actor ? core.sceneActorRegistry.Find(actor) : nullptr;
		if (!entry || !entry->instanceId || InstanceToken(actor) != entry->instanceId)
		{
			out.status = "actor_identity_unverified";
			return out;
		}
		out.character = entry->character;
		out.status = "descriptor_unavailable";
		if (!g_campusActorControllerKlass || !StageLoader::assignable) return out;
		Pin boundActor(actor);
		Pin boundRenderer(renderer);
		void* actorClass = ObjectClass(boundActor.Get());
		if (!actorClass || !StageLoader::assignable(g_campusActorControllerKlass, actorClass)) return out;
		const auto deadline = CostumeRead::Clock::now() + std::chrono::milliseconds(10);
		constexpr const char* descriptorType = "Campus.Common.CampusActorDescriptor";
		std::string error;
		{
			Pin descriptor(Invoke(Getter(g_campusActorControllerKlass, "get_descriptor", descriptorType),
				boundActor.Get(), nullptr, error));
			if (error.empty() && ObjectType(descriptor.Get()) == descriptorType)
				out.descriptorBodyAsset = TextGetter(descriptor.Get(), "get_body");
		}
		if (!out.descriptorBodyAsset.empty()) out.status = "descriptor_only";
		if (!boundRenderer.Get() || CostumeRead::Clock::now() >= deadline) return out;

		std::string listType, partType;
		const Method getParts = PartsGetter(g_campusActorControllerKlass, listType, partType);
		if (!getParts) return out;
		error.clear();
		Pin list(Invoke(getParts, boundActor.Get(), nullptr, error));
		if (!error.empty() || ObjectType(list.Get()) != listType) return out;
		void* listClass = ObjectClass(list.Get());
		const auto getItem = IdentityMethod(listClass, "get_Item", partType.c_str(), {"System.Int32"});
		int count{};
		if (!getItem || !Primitive(Getter(listClass, "get_Count", "System.Int32"), list.Get(), 0x08, &count, error) ||
		    count <= 0 || count > kMaxParts) return out;

		std::string body, matched;
		bool bodyAmbiguous = false, ownerUnverified = false;
		for (int i = 0; i < count; ++i)
		{
			if (CostumeRead::Clock::now() >= deadline) return out;
			void* args[] = {&i};
			Pin part(Invoke(getItem, list.Get(), args, error));
			if (!error.empty() || ObjectType(part.Get()) != partType) return out;
			const auto kind = TextGetter(part.Get(), "get_partsId");
			if (kind.empty()) return out;
			if (kind != "body") continue;

			bool active{};
			if (!Primitive(Getter(ObjectClass(part.Get()), "get_rendererActive", "System.Boolean"),
			    part.Get(), 0x02, &active, error)) return out;
			if (!active) continue;
			const auto asset = TextGetter(part.Get(), "get_assetName");
			if (asset.empty()) return out;
			bodyAmbiguous |= !body.empty();
			body = asset;
			const auto match = MatchRenderer(part.Get(), boundRenderer.Get(), deadline);
			ownerUnverified |= match == PartMatch::Unknown || (match == PartMatch::Present && !matched.empty());
			if (match == PartMatch::Present) matched = asset;
		}

		if (!bodyAmbiguous) out.builtBodyAsset = body;
		if (!out.builtBodyAsset.empty()) out.status = "built_body_renderer_unverified";
		if (matched.empty() || ownerUnverified || CostumeRead::Clock::now() >= deadline) return out;
		out.builtBodyAsset = matched;
		out.costumeAssetId = CostumeKey(matched);
		if (out.costumeAssetId.empty())
		{
			out.status = "renderer_body_asset_key_unrecognized";
			return out;
		}
		out.status = !out.descriptorBodyAsset.empty() && out.descriptorBodyAsset != matched
			? "verified_renderer_body_descriptor_mismatch" : "verified_renderer_body";
		return out;
	}
}
