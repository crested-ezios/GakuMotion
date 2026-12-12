#pragma once

// Included in the plugin private namespace, after the ordered Shoe/Wrist APIs.
// This adapter owns only its private Mesh. It never changes bones, material slots,
// skin weights, bindposes or shared vertex data on the original renderer resource.
namespace SleeveMesh
{
	namespace Unity = ShoeMeshProbe;
	namespace Volume = ::GakuMotion::SleeveVolume;
	using Method = Unity::Method;
	using Pin = Unity::Pin;

	inline Method Find(void* klass, const char* name, const char* result,
	                   std::initializer_list<const char*> parameters, bool isStatic = false)
	{
		auto& a = Unity::api;
		if (!klass || !a.methods || !a.methodName || !a.paramCount || !a.paramType || !a.returnType || !a.flags)
			return nullptr;
		Method match = nullptr;
		void* it = nullptr;
		while (const auto method = a.methods(klass, &it))
		{
			const char* actual = a.methodName(method);
			uint32_t impl = 0;
			if (!actual || std::strcmp(actual, name) || a.paramCount(method) != parameters.size() ||
			    ((a.flags(method, &impl) & 0x10) != 0) != isStatic || Unity::TypeName(a.returnType(method)) != result)
				continue;
			bool exact = true;
			uint32_t index = 0;
			for (const auto* parameter : parameters)
				exact &= Unity::TypeName(a.paramType(method, index++)) == parameter;
			if (!exact) continue;
			if (match) return nullptr;
			match = method;
		}
		return match;
	}

	struct ArrayLayout
	{
		void* klass = nullptr;
		std::string type;
		size_t stride = 0;
		std::vector<size_t> offsets;

		bool Setup(void* element, std::string elementName, size_t expectedSize,
		           const std::vector<std::pair<std::string, int>>& fields = {})
		{
			klass = element;
			type = std::move(elementName) + "[]";
			stride = expectedSize;
			uint32_t alignment = 0;
			if (!klass || !Unity::api.valueSize || Unity::api.valueSize(klass, &alignment) != static_cast<int>(stride) ||
			    !alignment || alignment > stride)
				return false;
			if (fields.empty()) return true;
			offsets.clear();
			if (fields.size() != stride / 4 || !g_faceRuntime.findField || !g_faceRuntime.fieldType ||
			    !g_faceRuntime.typeCode || !g_faceRuntime.fieldFlags || !il2cpp_field_get_offset)
				return false;
			for (const auto& [name, typeCode] : fields)
			{
				void* field = g_faceRuntime.findField(klass, name.c_str());
				void* fieldType = field ? g_faceRuntime.fieldType(field) : nullptr;
				const int32_t offset = field ? il2cpp_field_get_offset(field) : -1;
				if (!fieldType || g_faceRuntime.typeCode(fieldType) != typeCode ||
				    (g_faceRuntime.fieldFlags(field) & 0x10) || offset < 0)
					return false;
				offsets.push_back(static_cast<size_t>(offset));
			}
			const size_t first = *std::min_element(offsets.begin(), offsets.end());
			for (auto& offset : offsets) offset -= first;
			auto sorted = offsets;
			std::sort(sorted.begin(), sorted.end());
			for (size_t i = 0; i < sorted.size(); ++i)
				if (sorted[i] != i * 4) return false;
			return true;
		}

		unsigned char* Payload(void* array, size_t count) const
		{
			if (!array || !Unity::api.arrayElementSize || !Unity::api.arrayHeaderSize ||
			    !WristMeshProbe::IdentityArrayType(array, type.c_str()) || Unity::ArrayLength(array) != count)
				return nullptr;
			void* arrayClass = Unity::ObjectClass(array);
			const size_t header = Unity::api.arrayHeaderSize();
			if (!arrayClass || Unity::api.arrayElementSize(arrayClass) != stride ||
			    header < sizeof(void*) || header > 128 || header % alignof(void*))
				return nullptr;
			return static_cast<unsigned char*>(array) + header;
		}
	};

	struct Methods
	{
		Method alive{}, instantiate{}, setShared{}, submeshes{}, blendShapes{}, topology{}, indexCount{},
		       baseVertex{}, indexStart{}, getIndices{}, attributeDimension{}, attributeFormat{}, setSubmeshes{}, vertices{}, normals{}, tangents{},
		       uv0{}, uv1{}, colors{}, triangles{}, bindposes{}, getBindposes{}, weights{}, bounds{},
		       setBounds{}, markDynamic{}, setName{};
		void* (*newArray)(void*, uintptr_t) = nullptr;
		ArrayLayout vec2, vec3, vec4, color, indices, matrices, skinWeights;
		void* indexEnum{};
		Method getIndexFormat{}, setIndexFormat{};

		bool Resolve(std::string& error)
		{
			if (newArray && setName) return true;
			if (!g_gameAssembly || !Unity::available || !Unity::meshClass || !Unity::rendererClass)
			{
				error = "sleeve mesh API requires the resolved Unity mesh reader";
				return false;
			}
			const auto core = [](const char* type) { return FindClass("UnityEngine.CoreModule.dll", "UnityEngine", type); };
			const auto sys = [](const char* type) { return WristMeshProbe::IdentitySystemClass(type); };
			const auto mesh = Unity::meshClass;
			const auto object = core("Object");
			auto array = reinterpret_cast<decltype(newArray)>(GetProcAddress(g_gameAssembly, "il2cpp_array_new"));
			alive = Find(object, "op_Implicit", "System.Boolean", {"UnityEngine.Object"}, true);
			instantiate = Find(object, "Instantiate", "UnityEngine.Object", {"UnityEngine.Object"}, true);
			setName = Find(object, "set_name", "System.Void", {"System.String"});
			setShared = Find(Unity::rendererClass, "set_sharedMesh", "System.Void", {"UnityEngine.Mesh"});
			submeshes = Find(mesh, "get_subMeshCount", "System.Int32", {});
			blendShapes = Find(mesh, "get_blendShapeCount", "System.Int32", {});
			topology = Find(mesh, "GetTopology", "UnityEngine.MeshTopology", {"System.Int32"});
			indexCount = Find(mesh, "GetIndexCount", "System.UInt32", {"System.Int32"});
			baseVertex = Find(mesh, "GetBaseVertex", "System.UInt32", {"System.Int32"});
			indexStart = Find(mesh, "GetIndexStart", "System.UInt32", {"System.Int32"});
			getIndices = Find(mesh, "GetIndices", "System.Int32[]", {"System.Int32", "System.Boolean"});
			attributeDimension = Find(mesh, "GetVertexAttributeDimension", "System.Int32", {"UnityEngine.Rendering.VertexAttribute"});
			attributeFormat = Find(mesh, "GetVertexAttributeFormat", "UnityEngine.Rendering.VertexAttributeFormat", {"UnityEngine.Rendering.VertexAttribute"});
			setSubmeshes = Find(mesh, "set_subMeshCount", "System.Void", {"System.Int32"});
			vertices = Find(mesh, "SetVertices", "System.Void",
			                {"UnityEngine.Vector3[]", "System.Int32", "System.Int32", "UnityEngine.Rendering.MeshUpdateFlags"});
			normals = Find(mesh, "set_normals", "System.Void", {"UnityEngine.Vector3[]"});
			tangents = Find(mesh, "set_tangents", "System.Void", {"UnityEngine.Vector4[]"});
			uv0 = Find(mesh, "set_uv", "System.Void", {"UnityEngine.Vector2[]"});
			uv1 = Find(mesh, "set_uv2", "System.Void", {"UnityEngine.Vector2[]"});
			colors = Find(mesh, "set_colors32", "System.Void", {"UnityEngine.Color32[]"});
			triangles = Find(mesh, "SetTriangles", "System.Void", {"System.Int32[]", "System.Int32", "System.Boolean", "System.Int32"});
			bindposes = Find(mesh, "set_bindposes", "System.Void", {"UnityEngine.Matrix4x4[]"});
			getBindposes = Find(mesh, "get_bindposes", "UnityEngine.Matrix4x4[]", {});
			weights = Find(mesh, "set_boneWeights", "System.Void", {"UnityEngine.BoneWeight[]"});
			bounds = Find(mesh, "get_bounds", "UnityEngine.Bounds", {});
			setBounds = Find(mesh, "set_bounds", "System.Void", {"UnityEngine.Bounds"});
			markDynamic = Find(mesh, "MarkDynamic", "System.Void", {});
			indexEnum = FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "IndexFormat");
			getIndexFormat = Find(mesh, "get_indexFormat", "UnityEngine.Rendering.IndexFormat", {});
			setIndexFormat = Find(mesh, "set_indexFormat", "System.Void", {"UnityEngine.Rendering.IndexFormat"});
			std::vector<std::pair<std::string, int>> matrixFields, boneWeightFields;
			for (int r = 0; r < 4; ++r)
				for (int c = 0; c < 4; ++c)
					matrixFields.emplace_back("m" + std::to_string(r) + std::to_string(c), 0x0c);
			for (int n = 0; n < 4; ++n) boneWeightFields.emplace_back("m_Weight" + std::to_string(n), 0x0c);
			for (int n = 0; n < 4; ++n) boneWeightFields.emplace_back("m_BoneIndex" + std::to_string(n), 0x08);
			const bool layouts =
				vec2.Setup(core("Vector2"), "UnityEngine.Vector2", 8, {{"x",0x0c},{"y",0x0c}}) &&
				vec3.Setup(core("Vector3"), "UnityEngine.Vector3", 12, {{"x",0x0c},{"y",0x0c},{"z",0x0c}}) &&
				vec4.Setup(core("Vector4"), "UnityEngine.Vector4", 16, {{"x",0x0c},{"y",0x0c},{"z",0x0c},{"w",0x0c}}) &&
				color.Setup(core("Color32"), "UnityEngine.Color32", 4, {{"rgba",0x08}}) &&
				indices.Setup(sys("Int32"), "System.Int32", 4) &&
				matrices.Setup(core("Matrix4x4"), "UnityEngine.Matrix4x4", 64, matrixFields) &&
				skinWeights.Setup(core("BoneWeight"), "UnityEngine.BoneWeight", 32, boneWeightFields);
			if (!array || !layouts || !alive || !setShared || !submeshes || !blendShapes || !topology ||
			    !indexCount || !baseVertex || !indexStart || !getIndices || !attributeDimension || !setSubmeshes ||
			    !vertices || !normals || !tangents || !uv0 || !uv1 || !colors || !triangles ||
			    !bindposes || !getBindposes || !weights || !bounds || !setBounds || !markDynamic ||
			    !indexEnum || !getIndexFormat || !setIndexFormat || !setName || !StageLoader::stringNew)
			{
				error = "required Unity Mesh method or blittable layout unavailable";
				return false;
			}
			newArray = array;
			return true;
		}
	};

	inline Methods methods;

	inline bool Alive(void* object)
	{
		if (!object) return false;
		void* args[] = {object};
		std::string error;
		Pin boxed(Unity::Invoke(methods.alive, nullptr, args, error));
		bool alive = false;
		return error.empty() && WristMeshProbe::IdentityValue(boxed.Get(),
			WristMeshProbe::IdentitySystemClass("Boolean"), alive) && alive;
	}

	inline bool InvokeVoid(Method method, void* target, void** args, std::string& error)
	{
		error.clear();
		Unity::Invoke(method, target, args, error);
		return error.empty();
	}

	inline void Destroy(void* object)
	{
		std::string ignored;
		if (Alive(object))
		{
			void* args[] = {object};
			InvokeVoid(Unity::destroyObject, nullptr, args, ignored);
		}
	}

	inline bool Scalar(Method getter, void* instance, void* type, int32_t& value, std::string& error,
	                   void** args = nullptr)
	{
		error.clear();
		Pin boxed(Unity::Invoke(getter, instance, args, error));
		return error.empty() && WristMeshProbe::IdentityValue(boxed.Get(), type, value);
	}

	inline bool ReadMatrix(Method getter, void* object, Volume::Matrix& matrix, std::string& error)
	{
		error.clear();
		Pin boxed(Unity::Invoke(getter, object, nullptr, error));
		if (!error.empty() || !boxed.Get() || Unity::ObjectClass(boxed.Get()) != methods.matrices.klass)
			return false;
		const void* raw = g_safeBones.unbox(boxed.Get());
		if (!raw) return false;
		const auto* bytes = static_cast<const unsigned char*>(raw);
		for (size_t i = 0; i < 16; ++i)
		{
			float value = 0;
			std::memcpy(&value, bytes + methods.matrices.offsets[i], 4);
			if (!std::isfinite(value) || (i >= 12 && std::abs(value - (i == 15 ? 1.f : 0.f)) > 1.e-4f))
				return false;
			if (i < 12) matrix.m[i] = value;
		}
		return true;
	}

	inline Volume::Matrix Multiply(const Volume::Matrix& lhs, const Volume::Matrix& rhs)
	{
		Volume::Matrix result{};
		for (size_t r = 0; r < 3; ++r)
			for (size_t c = 0; c < 4; ++c)
				result.m[r * 4 + c] = lhs.m[r * 4] * rhs.m[c] +
					lhs.m[r * 4 + 1] * rhs.m[c + 4] + lhs.m[r * 4 + 2] * rhs.m[c + 8] +
					(c == 3 ? lhs.m[r * 4 + 3] : 0.f);
		return result;
	}

	inline void FillFloatRows(unsigned char* dest, const ArrayLayout& layout, std::span<const float> values)
	{
		const size_t n = layout.offsets.size();
		for (size_t i = 0; i < values.size() / n; ++i)
			for (size_t c = 0; c < n; ++c)
				std::memcpy(dest + i * layout.stride + layout.offsets[c], &values[n * i + c], 4);
	}

	template<typename Fill>
	inline bool AssignArray(void* mesh, Method setter, const ArrayLayout& layout, size_t count,
	                        Fill fill, std::string& error)
	{
		Pin array(methods.newArray(layout.klass, count));
		auto* bytes = layout.Payload(array.Get(), count);
		if (!bytes)
		{
			error = "sleeve mesh array allocation or layout failed";
			return false;
		}
		fill(bytes);
		void* args[] = {array.Get()};
		return InvokeVoid(setter, mesh, args, error);
	}

	inline bool MatchesGeometryLayout(void* source, const Volume::GeometryView& geometry, std::string& error)
	{
		const auto intClass = WristMeshProbe::IdentitySystemClass("Int32");
		const auto uintClass = WristMeshProbe::IdentitySystemClass("UInt32");
		int32_t value{};
		if (!Scalar(Unity::getVertexCount, source, intClass, value, error) ||
			value != static_cast<int32_t>(geometry.vertexCount) ||
			!Scalar(methods.submeshes, source, intClass, value, error) ||
			value != static_cast<int32_t>(geometry.submeshIndexCounts.size()) ||
			!Scalar(methods.blendShapes, source, intClass, value, error) || value != 0 ||
			(geometry.indexFormat >= 0 && (!Scalar(methods.getIndexFormat, source, methods.indexEnum, value, error) ||
				value != geometry.indexFormat)))
			return false;
		const auto topologyClass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "MeshTopology");
		int32_t indexStart = 0;
		for (int32_t s = 0; s < static_cast<int32_t>(geometry.submeshIndexCounts.size()); ++s)
		{
			void* args[] = {&s};
			if (!Scalar(methods.topology, source, topologyClass, value, error, args) || value != 0 ||
				!Scalar(methods.indexCount, source, uintClass, value, error, args) ||
				value != static_cast<int32_t>(geometry.submeshIndexCounts[s]) ||
				!Scalar(methods.baseVertex, source, uintClass, value, error, args) || value != 0 ||
				!Scalar(methods.indexStart, source, uintClass, value, error, args) || value != indexStart)
				return false;
			indexStart += static_cast<int32_t>(geometry.submeshIndexCounts[s]);
		}
		return true;
	}

	inline bool PotentialGeometryMatch(void* renderer, const Volume::GeometryView& geometry, std::string& error)
	{
		if (!ProtectionOnUnityThread() || !methods.Resolve(error) ||
			!Alive(renderer) || Unity::ObjectClass(renderer) != Unity::rendererClass)
			return false;
		Pin pinned(renderer);
		Pin mesh(Unity::Invoke(Unity::getSharedMesh, pinned.Get(), nullptr, error));
		return error.empty() && mesh.Get() && Unity::ObjectClass(mesh.Get()) == Unity::meshClass &&
			MatchesGeometryLayout(mesh.Get(), geometry, error);
	}

	struct Binding
	{
		Binding() = default;
		Binding(const Binding&) = delete;
		Binding& operator=(const Binding&) = delete;
		Binding(Binding&&) = delete;
		Binding& operator=(Binding&&) = delete;

		void* Renderer() const { return renderer ? renderer->Get() : nullptr; }
		bool Ready() const { return renderer && original && replacement && positionArray && transform; }
		bool Published() const { return published; }
		bool Rebuilt() const { return rebuilt; }
		float BakeErrorMm() const { return bakeErrorMm; }

		bool Bind(void* targetRenderer, const Volume::Asset& asset, std::string& error)
		{
			const uint32_t indexCount = static_cast<uint32_t>(asset.indices.size());
			const Volume::GeometryView geometry{asset.vertexCount, asset.boneCount, -1, {&indexCount, 1},
				asset.indices, asset.colorRgba, asset.originalSlots, asset.positions, asset.normals,
				asset.tangents, asset.uv0, asset.uv1, asset.weights, asset.bindPoses, asset.boneNames};
			return BindImpl(targetRenderer, geometry, asset.meshName, "Geo_Body (local sleeve volume trial)", error);
		}

		bool BindGeometry(void* targetRenderer, const Volume::GeometryView& geometry, std::string& error)
		{
			return BindImpl(targetRenderer, geometry, {}, "Sleeve geometry (private)", error);
		}

	private:
		bool BindImpl(void* targetRenderer, const Volume::GeometryView& asset, std::string_view expectedName,
			const char* privateMeshName, std::string& error)
		{
			if (!ProtectionOnUnityThread() || Ready() || !methods.Resolve(error) || !Alive(targetRenderer))
				return Fail(error, "sleeve renderer binding is unavailable");
			renderer = std::make_unique<Pin>(targetRenderer);
			void* target = Renderer();
			if (Unity::ObjectClass(target) != Unity::rendererClass ||
				(!expectedName.empty() && Unity::Name(target) != expectedName))
				return Abort(error, "active Geo_Body renderer identity differs");
			original = std::make_unique<Pin>(Unity::Invoke(Unity::getSharedMesh, target, nullptr, error));
			transform = std::make_unique<Pin>(Unity::Invoke(Unity::getTransform, target, nullptr, error));
			if (!original->Get() || !transform->Get() || Unity::ObjectClass(original->Get()) != Unity::meshClass ||
			    (!expectedName.empty() && Unity::Name(original->Get()) != expectedName) ||
				!ValidateSourceMetadata(asset, error))
				return Abort(error, "source Geo_Body metadata differs from the archive");
			boneHandles.clear();
			Pin originalBones(Unity::Invoke(Unity::getBones, target, nullptr, error));
			if (!error.empty() || !WristMeshProbe::IdentityArrayType(originalBones.Get(), "UnityEngine.Transform[]") ||
			    Unity::ArrayLength(originalBones.Get()) != asset.boneCount)
				return Abort(error, "original Geo_Body bone palette length differs");
			for (size_t i = 0; i < asset.boneNames.size(); ++i)
			{
				auto bone = std::make_unique<Pin>(Unity::Element(originalBones.Get(), static_cast<int>(i), error));
				if (!error.empty() || !bone->Get() || Unity::Name(bone->Get()) != asset.boneNames[i])
					return Abort(error, "original Geo_Body bone palette order differs");
				boneHandles.emplace_back(std::move(bone));
			}
			std::vector<Volume::Matrix> pose;
			if (!ReadPose(pose, error) || !ValidateSourceBake(asset, pose, error))
				return Abort(error, "current live BakeMesh does not reproduce the archive palette and vertex order");

			bool readable = false;
			if (!Unity::Primitive(Unity::getReadable, original->Get(), 0x02, &readable, error))
				return Abort(error, "could not inspect original mesh readability");
			if (readable && methods.instantiate)
			{
				void* args[] = {original->Get()};
				replacement = std::make_unique<Pin>(Unity::Invoke(methods.instantiate, nullptr, args, error));
				bool cloneReadable = false;
				if (!replacement->Get() || replacement->Get() == original->Get() ||
				    !Unity::Primitive(Unity::getReadable, replacement->Get(), 0x02, &cloneReadable, error) || !cloneReadable)
				{
					if (replacement->Get() != original->Get()) Destroy(replacement->Get());
					replacement.reset();
				}
			}
			rebuilt = !replacement;
			if (rebuilt && !Rebuild(asset, error))
				return Abort(error, "failed to construct an equivalent readable Geo_Body");
			if (!InvokeVoid(methods.markDynamic, replacement->Get(), nullptr, error))
				return Abort(error, "failed to mark the private mesh dynamic");
			Pin name(StageLoader::stringNew(privateMeshName));
			if (!name.Get()) return Abort(error, "failed to name the private mesh");
			void* nameArgs[] = {name.Get()};
			if (!InvokeVoid(methods.setName, replacement->Get(), nameArgs, error))
				return Abort(error, "failed to name the private mesh");
			vertexCount = asset.vertexCount;
			positionArray = std::make_unique<Pin>(methods.newArray(methods.vec3.klass, vertexCount));
			if (!methods.vec3.Payload(positionArray->Get(), vertexCount))
				return Abort(error, "could not allocate a stable position array");

			error.clear();
			return true;
		}

	public:
		bool ReadPose(std::vector<Volume::Matrix>& matrices, std::string& error) const
		{
			if (!ProtectionOnUnityThread() || !transform || !Alive(Renderer()) || boneHandles.empty())
				return Fail(error, "cannot sample sleeve pose on this renderer/thread");
			Volume::Matrix worldToRenderer{};
			if (!ReadMatrix(Unity::getWorldToLocal, transform->Get(), worldToRenderer, error))
				return Fail(error, "renderer world-to-local matrix unavailable");
			matrices.resize(boneHandles.size());
			for (size_t i = 0; i < boneHandles.size(); ++i)
			{
				Volume::Matrix localToWorld{};
				if (!ReadMatrix(Unity::getLocalToWorld, boneHandles[i]->Get(), localToWorld, error))
					return Fail(error, "live sleeve bone matrix unavailable");
				matrices[i] = Multiply(worldToRenderer, localToWorld);
			}
			return true;
		}

		bool Apply(std::span<const Volume::Vec3> vertices, std::string& error)
		{
			if (!ProtectionOnUnityThread() || !Ready() || vertices.size() != vertexCount || !Alive(Renderer()))
				return Fail(error, "cannot upload sleeve trial positions on this renderer/thread");
			Pin currentlyBound(Unity::Invoke(Unity::getSharedMesh, Renderer(), nullptr, error));
			if (!error.empty() || currentlyBound.Get() != (published ? replacement->Get() : original->Get()))
				return Fail(error, "renderer shared mesh changed outside the trial");
			auto* bytes = methods.vec3.Payload(positionArray->Get(), vertexCount);
			if (!bytes) return Fail(error, "private mesh vertex buffer became unavailable");
			for (size_t i = 0; i < vertices.size(); ++i)
			{
				const float values[] = {vertices[i].x, vertices[i].y, vertices[i].z};
				for (size_t c = 0; c < 3; ++c)
				{
					if (!std::isfinite(values[c])) return Fail(error, "nonfinite sleeve trial position");
					std::memcpy(bytes + 12 * i + methods.vec3.offsets[c], &values[c], 4);
				}
			}
			int32_t first = 0, length = static_cast<int32_t>(vertexCount), flags = 8; // DontRecalculateBounds
			void* vertexArgs[] = {positionArray->Get(), &first, &length, &flags};
			if (!InvokeVoid(methods.vertices, replacement->Get(), vertexArgs, error))
				return Fail(error, "private mesh vertex upload failed");
			if (!published)
			{
				void* bindArgs[] = {replacement->Get()};
				if (!InvokeVoid(methods.setShared, Renderer(), bindArgs, error))
					return Fail(error, "private mesh activation failed");
				published = true;
			}
			return true;
		}

		bool Restore(std::string& error)
		{
			error.clear();
			if (!ProtectionOnUnityThread())
				return Fail(error, "sleeve mesh restore requires the Unity main thread");
			if (Ready() && Alive(Renderer()))
			{
				Pin currentlyBound(Unity::Invoke(Unity::getSharedMesh, Renderer(), nullptr, error));
				if (!error.empty()) return false;
				if (currentlyBound.Get() == replacement->Get())
				{
					if (!Alive(original->Get())) return Fail(error, "source mesh unavailable for restoration");
					void* args[] = {original->Get()};
					if (!InvokeVoid(methods.setShared, Renderer(), args, error)) return false;
				}
			}
			Discard();
			return true;
		}

	private:
		std::unique_ptr<Pin> renderer, original, transform, replacement, positionArray;
		std::vector<std::unique_ptr<Pin>> boneHandles;
		size_t vertexCount = 0;
		bool published = false, rebuilt = false;
		float bakeErrorMm = 0.f;

		static bool Fail(std::string& error, const char* fallback)
		{
			if (error.empty()) error = fallback;
			return false;
		}

		bool Abort(std::string& error, const char* fallback)
		{
			Discard(); // Bind remains unpublished until Apply succeeds.
			return Fail(error, fallback);
		}

		void Discard()
		{
			if (replacement) Destroy(replacement->Get());
			positionArray.reset();
			replacement.reset();
			boneHandles.clear();
			transform.reset();
			original.reset();
			renderer.reset();
			vertexCount = 0;
			published = false;
			rebuilt = false;
			bakeErrorMm = 0.f;
		}

		bool ValidateSourceMetadata(const Volume::GeometryView& asset, std::string& error)
		{
			void* source = original->Get();
			const auto intClass = WristMeshProbe::IdentitySystemClass("Int32");
			int32_t value = 0;
			if (!MatchesGeometryLayout(source, asset, error)) return false;
			// Position, Normal, Tangent, Color, UV0, UV1, UV2–7, BlendWeight/Indices.
			constexpr int32_t dimensions[] = {3,3,4,4,2,2,0,0,0,0,0,0,4,4};
			constexpr int32_t formats[] = {0,0,0,2,1,1,0,0,0,0,0,0,0,10};
			const auto formatClass = asset.indexFormat >= 0 ?
				FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "VertexAttributeFormat") : nullptr;
			for (int32_t channel = 0; channel < 14; ++channel)
			{
				void* channelArgs[] = {&channel};
				if (!Scalar(methods.attributeDimension, source, intClass, value, error, channelArgs) ||
				    value != dimensions[channel])
				{
					error = "live Geo_Body vertex attribute " + std::to_string(channel) +
					        " dimension differs: " + std::to_string(value);
					return false;
				}
				if (asset.indexFormat >= 0 && dimensions[channel] != 0 &&
					(!methods.attributeFormat || !formatClass ||
						!Scalar(methods.attributeFormat, source, formatClass, value, error, channelArgs) ||
						value != formats[channel]))
				{
					error = "live mesh vertex attribute " + std::to_string(channel) + " format differs";
					return false;
				}
			}
			Pin bindArray(Unity::Invoke(methods.getBindposes, source, nullptr, error));
			const auto* bytes = methods.matrices.Payload(bindArray.Get(), asset.boneCount);
			if (!error.empty() || !bytes) return false;
			for (size_t i = 0; i < asset.bindPoses.size(); ++i)
			{
				float value = 0;
				std::memcpy(&value, bytes + 64 * (i / 16) + methods.matrices.offsets[i % 16], 4);
				if (!std::isfinite(value) || std::abs(value - asset.bindPoses[i]) > 1.e-5f)
				{
					error = "live Geo_Body inverse bind matrices differ from the archive";
					return false;
				}
			}
			return true;
		}

		bool ValidateSourceBake(const Volume::GeometryView& asset, const std::vector<Volume::Matrix>& pose,
		                        std::string& error)
		{
			Pin scratch(Unity::api.objectNew(Unity::meshClass));
			if (!scratch.Get() || !InvokeVoid(Unity::meshCtor, scratch.Get(), nullptr, error)) return false;
			struct Cleanup
			{
				Pin& mesh;
				~Cleanup() { Destroy(mesh.Get()); }
			} cleanup{scratch};
			bool useScale = false;
			void* args[] = {scratch.Get(), &useScale};
			if (!InvokeVoid(Unity::bakeMesh, Renderer(), args, error)) return false;
			Pin baked(Unity::Invoke(Unity::getVertices, scratch.Get(), nullptr, error));
			const auto* bytes = methods.vec3.Payload(baked.Get(), asset.vertexCount);
			if (!error.empty() || !bytes) return false;
			// BakeMesh makes the evaluated topology readable even when the source
			// resource has disabled CPU read access. Verify every source index.
			size_t indexStart = 0;
			for (int32_t s = 0; s < static_cast<int32_t>(asset.submeshIndexCounts.size()); ++s)
			{
				const auto count = asset.submeshIndexCounts[s];
				bool applyBaseVertex = true;
				void* topologyArgs[] = {&s, &applyBaseVertex};
				Pin bakedIndices(Unity::Invoke(methods.getIndices, scratch.Get(), topologyArgs, error));
				const auto* indexBytes = methods.indices.Payload(bakedIndices.Get(), count);
				if (!error.empty() || !indexBytes ||
					std::memcmp(indexBytes, asset.indices.data() + indexStart, 4 * count) != 0)
				{
					error = "live sleeve mesh baked triangle order differs from the archive";
					return false;
				}
				indexStart += count;
			}
			std::vector<Volume::Matrix> skin(pose.size());
			for (size_t i = 0; i < skin.size(); ++i)
			{
				Volume::Matrix bind{};
				std::copy_n(asset.bindPoses.data() + 16 * i, 12, bind.m.begin());
				skin[i] = Multiply(pose[i], bind);
			}
			float maxError = 0;
			for (size_t v = 0; v < asset.vertexCount; ++v)
			{
				float expected[3]{}, observed[3]{};
				for (size_t influence = 0; influence < 4; ++influence)
				{
					float weight = asset.weights[4 * v + influence];
					if (weight <= 0.f) continue;
					const auto& m = skin[asset.originalSlots[4 * v + influence]].m;
					for (size_t row = 0; row < 3; ++row)
						expected[row] += weight * (m[4 * row] * asset.positions[3 * v] +
							m[4 * row + 1] * asset.positions[3 * v + 1] +
							m[4 * row + 2] * asset.positions[3 * v + 2] + m[4 * row + 3]);
				}
				float squared = 0;
				for (size_t c = 0; c < 3; ++c)
				{
					std::memcpy(&observed[c], bytes + 12 * v + methods.vec3.offsets[c], 4);
					if (!std::isfinite(observed[c])) return false;
					const float difference = expected[c] - observed[c];
					squared += difference * difference;
				}
				maxError = (std::max)(maxError, std::sqrt(squared));
			}
			bakeErrorMm = maxError * 1000.f;
			if (maxError > 2.e-5f)
			{
				error = "live Geo_Body BakeMesh differs by " + std::to_string(bakeErrorMm) + " mm";
				return false;
			}
			return true;
		}

		bool Rebuild(const Volume::GeometryView& asset, std::string& error)
		{
			replacement = std::make_unique<Pin>(Unity::api.objectNew(Unity::meshClass));
			void* mesh = replacement->Get();
			if (!mesh || !InvokeVoid(Unity::meshCtor, mesh, nullptr, error)) return false;
			int32_t indexFormat = 0;
			if (!Scalar(methods.getIndexFormat, original->Get(), methods.indexEnum, indexFormat, error) ||
			    (indexFormat != 0 && indexFormat != 1))
				return false;
			void* indexFormatArgs[] = {&indexFormat};
			if (!InvokeVoid(methods.setIndexFormat, mesh, indexFormatArgs, error)) return false;

			Pin positions(methods.newArray(methods.vec3.klass, asset.vertexCount));
			auto* vertexBytes = methods.vec3.Payload(positions.Get(), asset.vertexCount);
			if (!vertexBytes) return false;
			FillFloatRows(vertexBytes, methods.vec3, asset.positions);
			int32_t start = 0, length = static_cast<int32_t>(asset.vertexCount), flags = 8;
			void* setPositions[] = {positions.Get(), &start, &length, &flags};
			if (!InvokeVoid(methods.vertices, mesh, setPositions, error)) return false;
			const auto floats = [&](Method setter, const ArrayLayout& layout, std::span<const float> values, size_t count)
			{
				return AssignArray(mesh, setter, layout, count, [&](auto* ptr) { FillFloatRows(ptr, layout, values); }, error);
			};
			if (!floats(methods.normals, methods.vec3, asset.normals, asset.vertexCount) ||
			    !floats(methods.tangents, methods.vec4, asset.tangents, asset.vertexCount) ||
			    !floats(methods.uv0, methods.vec2, asset.uv0, asset.vertexCount) ||
			    !floats(methods.uv1, methods.vec2, asset.uv1, asset.vertexCount) ||
			    !floats(methods.bindposes, methods.matrices, asset.bindPoses, asset.boneCount) ||
			    !AssignArray(mesh, methods.colors, methods.color, asset.vertexCount, [&](auto* ptr)
			    {
				    std::memcpy(ptr, asset.colorRgba.data(), 4 * asset.vertexCount);
			    }, error) ||
			    !AssignArray(mesh, methods.weights, methods.skinWeights, asset.vertexCount, [&](auto* ptr)
			    {
				    for (size_t v = 0; v < asset.vertexCount; ++v)
					    for (size_t i = 0; i < 4; ++i)
					    {
						    std::memcpy(ptr + 32 * v + methods.skinWeights.offsets[i], &asset.weights[4 * v + i], 4);
						    std::memcpy(ptr + 32 * v + methods.skinWeights.offsets[i + 4],
						                &asset.originalSlots[4 * v + i], 4);
					    }
			    }, error))
				return false;
			int32_t submeshCount = static_cast<int32_t>(asset.submeshIndexCounts.size());
			void* subCount[] = {&submeshCount};
			if (!InvokeVoid(methods.setSubmeshes, mesh, subCount, error)) return false;
			size_t indexStart = 0;
			for (int32_t s = 0; s < submeshCount; ++s)
			{
				const auto count = asset.submeshIndexCounts[s];
				Pin triangleIndices(methods.newArray(methods.indices.klass, count));
				auto* indexBytes = methods.indices.Payload(triangleIndices.Get(), count);
				if (!indexBytes) return false;
				std::memcpy(indexBytes, asset.indices.data() + indexStart, 4 * count);
				int32_t baseVertex = 0;
				bool recalculate = false;
				void* trisArgs[] = {triangleIndices.Get(), &s, &recalculate, &baseVertex};
				if (!InvokeVoid(methods.triangles, mesh, trisArgs, error)) return false;
				indexStart += count;
			}
			Pin oldBounds(Unity::Invoke(methods.bounds, original->Get(), nullptr, error));
			void* boundsClass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Bounds");
			uint32_t alignment = 0;
			if (!error.empty() || Unity::ObjectClass(oldBounds.Get()) != boundsClass ||
			    Unity::api.valueSize(boundsClass, &alignment) != 24)
				return false;
			void* data = g_safeBones.unbox(oldBounds.Get());
			if (!data) return false;
			void* setBounds[] = {data};
			return InvokeVoid(methods.setBounds, mesh, setBounds, error);
		}
	};
}
