namespace SleeveMesh
{
	struct ReadbackApi
	{
		Method vertexBuffer{}, indexBuffer{}, stream{}, offset{}, stride{};
		Method bufferCount{}, bufferStride{}, getData{}, dispose{}, isValid{};
		ArrayLayout bytes;

		bool Resolve(std::string& error)
		{
			if (bytes.klass && getData && dispose) return true;
			const auto coreClass = [](const char* ns, const char* name) {
				return FindClass("UnityEngine.CoreModule.dll", ns, name);
			};
			const auto mesh = Unity::meshClass;
			const auto buffer = coreClass("UnityEngine", "GraphicsBuffer");
			vertexBuffer = Find(mesh, "GetVertexBuffer", "UnityEngine.GraphicsBuffer", {"System.Int32"});
			indexBuffer = Find(mesh, "GetIndexBuffer", "UnityEngine.GraphicsBuffer", {});
			stream = Find(mesh, "GetVertexAttributeStream", "System.Int32", {"UnityEngine.Rendering.VertexAttribute"});
			offset = Find(mesh, "GetVertexAttributeOffset", "System.Int32", {"UnityEngine.Rendering.VertexAttribute"});
			stride = Find(mesh, "GetVertexBufferStride", "System.Int32", {"System.Int32"});
			bufferCount = Find(buffer, "get_count", "System.Int32", {});
			bufferStride = Find(buffer, "get_stride", "System.Int32", {});
			getData = Find(buffer, "GetData", "System.Void", {"System.Array"});
			dispose = Find(buffer, "Dispose", "System.Void", {});
			isValid = Find(buffer, "IsValid", "System.Boolean", {});
			const bool complete = vertexBuffer && indexBuffer && stream && offset && stride &&
				bufferCount && bufferStride && getData && dispose && isValid &&
				bytes.Setup(WristMeshProbe::IdentitySystemClass("Byte"), "System.Byte", 1);
			if (!complete)
				error = "Unity GraphicsBuffer metadata missing (vertex=" + std::to_string(!!vertexBuffer) +
					", index=" + std::to_string(!!indexBuffer) + ", stream=" + std::to_string(!!stream) +
					", GetData=" + std::to_string(!!getData) + ", IsValid=" + std::to_string(!!isValid) + ")";
			return complete;
		}
	};
	inline ReadbackApi readback;

	struct BufferBytes
	{
		int32_t count{}, stride{};
		std::vector<uint8_t> data;
	};

	inline bool ReadGraphicsBuffer(Method getter, void* mesh, void** args, BufferBytes& result, std::string& error)
	{
		error.clear();
		Pin buffer(Unity::Invoke(getter, mesh, args, error));
		if (!buffer.Get())
		{
			if (error.empty()) error = "Unity returned a null GraphicsBuffer";
			return false;
		}
		struct Scope
		{
			Pin& buffer;
			~Scope()
			{
				std::string ignored;
				InvokeVoid(readback.dispose, buffer.Get(), nullptr, ignored);
			}
		} local{buffer};
		bool valid = false;
		const auto integer = WristMeshProbe::IdentitySystemClass("Int32");
		if (!Unity::Primitive(readback.isValid, buffer.Get(), 0x02, &valid, error) || !valid ||
			!Scalar(readback.bufferCount, buffer.Get(), integer, result.count, error) ||
			!Scalar(readback.bufferStride, buffer.Get(), integer, result.stride, error) ||
			result.count <= 0 || result.stride <= 0 ||
			uint64_t(result.count) * uint64_t(result.stride) > Volume::GeometryDetail::kMaxProfileBytes)
		{
			if (error.empty()) error = "GraphicsBuffer is invalid or claims an unsupported size";
			return false;
		}
		const size_t byteCount = size_t(result.count) * size_t(result.stride);
		Pin array(methods.newArray(readback.bytes.klass, byteCount));
		auto* out = readback.bytes.Payload(array.Get(), byteCount);
		if (!out)
		{
			error = "could not allocate a managed Byte array for GraphicsBuffer.GetData";
			return false;
		}
		void* readArgs[] = {array.Get()};
		if (!InvokeVoid(readback.getData, buffer.Get(), readArgs, error)) return false;
		out = readback.bytes.Payload(array.Get(), byteCount);
		if (!out) { error = "readback destination became unavailable"; return false; }
		result.data.assign(out, out + byteCount);
		return true;
	}

	inline float FromHalf(uint16_t bits)
	{
		const unsigned exponent = (bits >> 10) & 31;
		const unsigned mantissa = bits & 1023;
		const float sign = bits & 0x8000 ? -1.f : 1.f;
		if (exponent == 31) return std::numeric_limits<float>::quiet_NaN();
		return sign * (exponent == 0 ? std::ldexp(float(mantissa), -24) :
			std::ldexp(float(1024 + mantissa), static_cast<int>(exponent) - 25));
	}

	template<typename T>
	inline T LoadChannel(const uint8_t* at)
	{
		T value{};
		std::memcpy(&value, at, sizeof(value));
		return value;
	}

	inline bool ReadGpuGeometry(void* renderer, Volume::GeometryProfile& out, std::string& error, std::string& summary)
	{
		if (!ProtectionOnUnityThread() || !methods.Resolve(error) || !Alive(renderer) ||
			Unity::ObjectClass(renderer) != Unity::rendererClass)
			return false;
		Pin source(Unity::Invoke(Unity::getSharedMesh, renderer, nullptr, error));
		Pin bones(Unity::Invoke(Unity::getBones, renderer, nullptr, error));
		const auto count = Unity::ArrayLength(bones.Get());
		if (!source.Get() || !bones.Get() || !WristMeshProbe::IdentityArrayType(bones.Get(), "UnityEngine.Transform[]") ||
			count == 0 || count > Volume::GeometryDetail::kMaxBones || Unity::ObjectClass(source.Get()) != Unity::meshClass)
			return false;
		Volume::GeometryProfile geometry;
		geometry.boneCount = static_cast<uint32_t>(count);
		for (size_t i = 0; i < count; ++i)
		{
			Pin bone(Unity::Element(bones.Get(), static_cast<int>(i), error));
			if (!bone.Get()) return false;
			geometry.boneNames.push_back(Unity::Name(bone.Get()));
		}
		for (const std::string_view required : {"LeftArm", "RightArm", "LeftForeArm", "RightForeArm",
			"LeftForeArm_H", "RightForeArm_H", "LeftHand", "RightHand"})
			if (std::find(geometry.boneNames.begin(), geometry.boneNames.end(), required) == geometry.boneNames.end())
			{
				error = "arm palette not present";
				return false;
			}
		const auto integer = WristMeshProbe::IdentitySystemClass("Int32");
		const auto unsignedInt = WristMeshProbe::IdentitySystemClass("UInt32");
		int32_t vertices{}, submeshes{}, shapeCount{};
		if (!readback.Resolve(error) ||
			!Scalar(Unity::getVertexCount, source.Get(), integer, vertices, error) ||
			!Scalar(methods.submeshes, source.Get(), integer, submeshes, error) ||
			!Scalar(methods.blendShapes, source.Get(), integer, shapeCount, error) ||
			!Scalar(methods.getIndexFormat, source.Get(), methods.indexEnum, geometry.indexFormat, error) ||
			vertices <= 0 || uint32_t(vertices) > Volume::GeometryDetail::kMaxVertices ||
			submeshes < 1 || submeshes > 32 || shapeCount != 0 ||
			(geometry.indexFormat != 0 && geometry.indexFormat != 1))
		{
			if (error.empty()) error = "unsupported live mesh dimensions";
			return false;
		}
		geometry.vertexCount = vertices;
		bool readable = false;
		Unity::Primitive(Unity::getReadable, source.Get(), 0x02, &readable, error);
		summary = "vertices=" + std::to_string(vertices) + " bones=" + std::to_string(count) +
			" readable=" + std::to_string(readable);
		int32_t indices{};
		for (int32_t i = 0; i < submeshes; ++i)
		{
			int32_t start{}, base{}, size{};
			void* get[] = {&i};
			if (!Scalar(methods.indexStart, source.Get(), unsignedInt, start, error, get) ||
				!Scalar(methods.baseVertex, source.Get(), unsignedInt, base, error, get) ||
				!Scalar(methods.indexCount, source.Get(), unsignedInt, size, error, get) ||
				base != 0 || start != indices || size <= 0 || size % 3 ||
				uint64_t(indices) + uint64_t(size) > Volume::GeometryDetail::kMaxIndices)
			{
				error = "unsupported live submesh index range";
				return false;
			}
			indices += size;
			geometry.submeshIndexCounts.push_back(size);
		}
		BufferBytes ib;
		if (!ReadGraphicsBuffer(readback.indexBuffer, source.Get(), nullptr, ib, error))
		{
			error = "GetIndexBuffer/GetData: " + error;
			return false;
		}
		const size_t ix = geometry.indexFormat == 0 ? 2 : 4;
		if (ib.data.size() < size_t(indices) * ix)
		{
			error = "GPU index buffer shorter than declared submesh ranges";
			return false;
		}
		geometry.indices.resize(indices);
		for (int32_t i = 0; i < indices; ++i)
			geometry.indices[i] = ix == 2 ? LoadChannel<uint16_t>(&ib.data[ix * i]) : LoadChannel<uint32_t>(&ib.data[ix * i]);

		constexpr std::array<int32_t, 14> dims{3,3,4,4,2,2,0,0,0,0,0,0,4,4};
		constexpr std::array<int32_t, 14> formats{0,0,0,2,1,1,0,0,0,0,0,0,0,10};
		const auto formatClass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "VertexAttributeFormat");
		std::array<std::vector<float>*, 14> floatChannels{
			&geometry.positions, &geometry.normals, &geometry.tangents, nullptr, &geometry.uv0, &geometry.uv1,
			nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &geometry.weights, nullptr
		};
		std::array<BufferBytes, 8> streams;
		for (int32_t channel = 0; channel < static_cast<int32_t>(dims.size()); ++channel)
		{
			void* args[] = {&channel};
			int32_t dimension{}, format{}, stream{}, offset{};
			if (!Scalar(methods.attributeDimension, source.Get(), integer, dimension, error, args) ||
				dimension != dims[channel])
			{
				error = "unsupported vertex dimension at channel " + std::to_string(channel);
				return false;
			}
			if (dimension == 0) continue;
			if (!Scalar(methods.attributeFormat, source.Get(), formatClass, format, error, args) ||
				format != formats[channel] ||
				!Scalar(readback.stream, source.Get(), integer, stream, error, args) ||
				!Scalar(readback.offset, source.Get(), integer, offset, error, args) ||
				stream < 0 || stream >= static_cast<int32_t>(streams.size()) || offset < 0)
			{
				error = "unsupported vertex layout at channel " + std::to_string(channel);
				return false;
			}
			auto& b = streams[stream];
			if (b.data.empty())
			{
				void* request[] = {&stream};
				int32_t streamStride{};
				if (!Scalar(readback.stride, source.Get(), integer, streamStride, error, request) ||
					!ReadGraphicsBuffer(readback.vertexBuffer, source.Get(), request, b, error))
				{
					error = "GetVertexBuffer/GetData stream " + std::to_string(stream) +
						" channel " + std::to_string(channel) + ": " + error;
					return false;
				}
				if (streamStride <= 0 || size_t(streamStride) * size_t(vertices) > b.data.size())
				{
					error = "GPU vertex buffer shorter than declared stream";
					return false;
				}
				summary += " stream" + std::to_string(stream) + "=" + std::to_string(b.data.size()) +
					"B/" + std::to_string(streamStride);
				b.stride = streamStride;
			}
			const size_t step = format == 2 ? 1 : format == 1 ? 2 : 4;
			if (size_t(offset) + size_t(dimension) * step > size_t(b.stride))
			{
				error = "attribute exceeds declared buffer stride";
				return false;
			}
			if (auto* values = floatChannels[channel])
			{
				values->resize(size_t(vertices) * dimension);
				for (int32_t v = 0; v < vertices; ++v)
					for (int32_t c = 0; c < dimension; ++c)
					{
						const auto* at = &b.data[size_t(v) * b.stride + offset + size_t(c) * step];
						(*values)[v * dimension + c] = format == 1 ? FromHalf(LoadChannel<uint16_t>(at)) : LoadChannel<float>(at);
					}
			}
			else if (channel == 3)
			{
				geometry.colorRgba.resize(vertices);
				for (int32_t v = 0; v < vertices; ++v)
					geometry.colorRgba[v] = LoadChannel<uint32_t>(&b.data[size_t(v) * b.stride + offset]);
			}
			else if (channel == 13)
			{
				geometry.originalSlots.resize(size_t(vertices) * 4);
				for (int32_t v = 0; v < vertices; ++v)
					std::memcpy(&geometry.originalSlots[v * 4], &b.data[size_t(v) * b.stride + offset], 16);
			}
		}
		Pin binds(Unity::Invoke(methods.getBindposes, source.Get(), nullptr, error));
		const auto* raw = methods.matrices.Payload(binds.Get(), count);
		if (!raw)
		{
			if (error.empty()) error = "live inverse bind matrices unavailable";
			return false;
		}
		geometry.bindPoses.resize(16 * count);
		for (size_t i = 0; i < geometry.bindPoses.size(); ++i)
			geometry.bindPoses[i] = LoadChannel<float>(raw + 64 * (i / 16) + methods.matrices.offsets[i % 16]);
		out = std::move(geometry);
		return true;
	}
}
