#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>
#include <bcrypt.h>

namespace WristMeshProbe
{
	using namespace ShoeMeshProbe;

	struct MeshIdentity
	{
		std::string topologySha256;
		std::string restOrderSha256;
		const char* status;
	};

	// Resolve against public managed signatures without changing the shoe probe's
	// resolution evidence, which is already populated before this opt-in call.
	inline Method IdentityMethod(void* klass, const char* name, const char* result,
	                             std::initializer_list<const char*> parameters)
	{
		if (!klass || !api.methods || !api.methodName || !api.paramCount || !api.paramType ||
		    !api.returnType || !api.flags)
			return nullptr;
		Method match = nullptr;
		void* iterator = nullptr;
		while (Method method = api.methods(klass, &iterator))
		{
			const char* actualName = api.methodName(method);
			uint32_t impl = 0;
			if (!actualName || std::strcmp(actualName, name) != 0 ||
			    api.paramCount(method) != parameters.size() || (api.flags(method, &impl) & 0x10) ||
			    TypeName(api.returnType(method)) != result)
				continue;
			bool exact = true;
			uint32_t index = 0;
			for (auto parameter : parameters)
				exact &= TypeName(api.paramType(method, index++)) == parameter;
			if (!exact)
				continue;
			if (match)
				return nullptr;
			match = method;
		}
		return match;
	}

	inline void* IdentitySystemClass(const char* name)
	{
		if (void* klass = FindClass("mscorlib.dll", "System", name))
			return klass;
		return FindClass("System.Private.CoreLib.dll", "System", name);
	}

	template<typename T>
	inline bool IdentityValue(void* value, void* expectedClass, T& output)
	{
		if (!value || !expectedClass || ObjectClass(value) != expectedClass ||
		    !api.valueSize || !g_safeBones.unbox ||
		    !TraceFirst("int32_t il2cpp_class_value_size(void*, uint32_t*)"))
			return false;
		uint32_t alignment = 0;
		if (api.valueSize(expectedClass, &alignment) != static_cast<int32_t>(sizeof(T)) ||
		    !TraceFirst("void* il2cpp_object_unbox(void*)"))
			return false;
		const void* data = g_safeBones.unbox(value);
		if (!data)
			return false;
		std::memcpy(&output, data, sizeof(T));
		return true;
	}

	inline bool IdentityArrayType(void* array, const char* expected)
	{
		void* klass = ObjectClass(array);
		return klass && api.classType &&
		       TraceFirst("Il2CppType* il2cpp_class_get_type(Il2CppClass*)") &&
		       TypeName(api.classType(klass)) == expected;
	}

	inline int32_t InstanceToken(void* object)
	{
		if (!object)
			return 0;
		static const Method getInstanceId = IdentityMethod(
			FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Object"),
			"GetInstanceID", "System.Int32", {});
		static void* const intClass = IdentitySystemClass("Int32");
		std::string error;
		Pin boxed(Invoke(getInstanceId, object, nullptr, error));
		int32_t id = 0;
		return error.empty() && IdentityValue(boxed.Get(), intClass, id) ? id : 0;
	}

	inline void AppendIdentityU32(std::vector<uint8_t>& bytes, uint32_t value)
	{
		for (unsigned shift = 0; shift != 32; shift += 8)
			bytes.push_back(static_cast<uint8_t>(value >> shift));
	}

	inline void AppendIdentityFloat(std::vector<uint8_t>& bytes, float value)
	{
		static_assert(sizeof(float) == sizeof(uint32_t));
		uint32_t bits = 0;
		// Both signed zeros denote the same mesh position.
		if (value != 0.f)
			std::memcpy(&bits, &value, sizeof(bits));
		AppendIdentityU32(bytes, bits);
	}

	inline std::string HashMeshIdentity(const std::vector<uint8_t>& bytes)
	{
		struct Algorithm
		{
			BCRYPT_ALG_HANDLE handle = nullptr;
			~Algorithm() { if (handle) BCryptCloseAlgorithmProvider(handle, 0); }
		} algorithm;
		struct Hash
		{
			BCRYPT_HASH_HANDLE handle = nullptr;
			~Hash() { if (handle) BCryptDestroyHash(handle); }
		} hash;
		std::array<uint8_t, 32> digest{};
		if (!NT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm.handle, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) ||
		    !NT_SUCCESS(BCryptCreateHash(algorithm.handle, &hash.handle, nullptr, 0, nullptr, 0, 0)) ||
		    !NT_SUCCESS(BCryptHashData(hash.handle, const_cast<PUCHAR>(bytes.data()),
		                              static_cast<ULONG>(bytes.size()), 0)) ||
		    !NT_SUCCESS(BCryptFinishHash(hash.handle, digest.data(), static_cast<ULONG>(digest.size()), 0)))
			return {};
		constexpr char hex[] = "0123456789abcdef";
		std::string result;
		result.reserve(digest.size() * 2);
		for (uint8_t byte : digest)
		{
			result.push_back(hex[byte >> 4]);
			result.push_back(hex[byte & 0x0f]);
		}
		return result;
	}

	inline MeshIdentity ReadMeshIdentity(void* shared, int vertexCount,
	                                    std::chrono::steady_clock::time_point deadline)
	{
		using IdentityClock = std::chrono::steady_clock;
		constexpr uint32_t maxSubmeshes = 64;
		constexpr uint32_t maxIndices = 1u << 20;
		constexpr int maxVertices = 80000;
		if (IdentityClock::now() >= deadline)
			return {{}, {}, "mesh_identity_budget_exhausted"};
		if (!shared || vertexCount < 1 || vertexCount > maxVertices)
			return {{}, {}, "mesh_identity_limits"};
		Pin source(shared);
		if (!source.Get() || ObjectClass(source.Get()) != meshClass)
			return {{}, {}, "mesh_identity_source_unavailable"};
		std::string error;
		bool readable = false;
		if (!Primitive(getReadable, source.Get(), 0x02, &readable, error))
			return {{}, {}, "shared_mesh_readability_unavailable"};
		if (!readable)
			return {{}, {}, "shared_mesh_not_readable"};
		int32_t liveVertexCount = 0;
		if (!Primitive(getVertexCount, source.Get(), 0x08, &liveVertexCount, error) ||
		    liveVertexCount != vertexCount)
			return {{}, {}, "mesh_identity_vertex_count_changed"};

		static const Method getSubmeshCount = IdentityMethod(meshClass, "get_subMeshCount", "System.Int32", {});
		static const Method getTopology = IdentityMethod(meshClass, "GetTopology", "UnityEngine.MeshTopology",
		                                                 {"System.Int32"});
		static const Method getIndexCount = IdentityMethod(meshClass, "GetIndexCount", "System.UInt32",
		                                                   {"System.Int32"});
		static const Method getIndices = IdentityMethod(meshClass, "GetIndices", "System.Int32[]",
		                                                {"System.Int32", "System.Boolean"});
		static void* const topologyClass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "MeshTopology");
		static void* const intClass = IdentitySystemClass("Int32");
		static void* const uintClass = IdentitySystemClass("UInt32");
		if (!getSubmeshCount || !getTopology || !getIndexCount || !getIndices || !getVertices ||
		    !topologyClass || !intClass || !uintClass)
			return {{}, {}, "mesh_identity_api_unavailable"};

		int32_t submeshCount = 0;
		if (!Primitive(getSubmeshCount, source.Get(), 0x08, &submeshCount, error) ||
		    submeshCount < 1 || static_cast<uint32_t>(submeshCount) > maxSubmeshes)
			return {{}, {}, "mesh_identity_submesh_count_invalid"};
		constexpr char topologyTag[] = "gkm-topology-v1";
		std::vector<uint8_t> topology(topologyTag, topologyTag + sizeof(topologyTag));
		AppendIdentityU32(topology, static_cast<uint32_t>(vertexCount));
		AppendIdentityU32(topology, static_cast<uint32_t>(submeshCount));
		uint32_t totalIndices = 0;
		for (int32_t submesh = 0; submesh < submeshCount; ++submesh)
		{
			if (IdentityClock::now() >= deadline)
				return {{}, {}, "mesh_identity_budget_exhausted"};
			void* args[] = {&submesh};
			Pin mode(Invoke(getTopology, source.Get(), args, error));
			uint32_t kind = 0;
			if (!error.empty() || !IdentityValue(mode.Get(), topologyClass, kind))
				return {{}, {}, "mesh_identity_topology_unavailable"};
			Pin count(Invoke(getIndexCount, source.Get(), args, error));
			uint32_t indexCount = 0;
			if (!error.empty() || !IdentityValue(count.Get(), uintClass, indexCount))
				return {{}, {}, "mesh_identity_index_count_unavailable"};
			if (indexCount > maxIndices - totalIndices || (kind == 0 && indexCount % 3 != 0))
				return {{}, {}, "mesh_identity_index_count_invalid"};
			totalIndices += indexCount;
			bool applyBaseVertex = true;
			void* indexArgs[] = {&submesh, &applyBaseVertex};
			Pin indices(Invoke(getIndices, source.Get(), indexArgs, error));
			if (!error.empty() || !IdentityArrayType(indices.Get(), "System.Int32[]") ||
			    ArrayLength(indices.Get()) != indexCount)
				return {{}, {}, "mesh_identity_indices_unavailable"};
			AppendIdentityU32(topology, static_cast<uint32_t>(submesh));
			AppendIdentityU32(topology, kind);
			AppendIdentityU32(topology, indexCount);
			for (uint32_t i = 0; i < indexCount; ++i)
			{
				if (IdentityClock::now() >= deadline)
					return {{}, {}, "mesh_identity_budget_exhausted"};
				Pin value(Element(indices.Get(), static_cast<int>(i), error));
				int32_t index = 0;
				if (!error.empty() || !IdentityValue(value.Get(), intClass, index) ||
				    index < 0 || index >= vertexCount)
					return {{}, {}, "mesh_identity_index_invalid"};
				AppendIdentityU32(topology, static_cast<uint32_t>(index));
			}
		}

		if (IdentityClock::now() >= deadline)
			return {{}, {}, "mesh_identity_budget_exhausted"};
		Pin vertices(Invoke(getVertices, source.Get(), nullptr, error));
		if (!error.empty() || !IdentityArrayType(vertices.Get(), "UnityEngine.Vector3[]") ||
		    ArrayLength(vertices.Get()) != static_cast<uintptr_t>(vertexCount))
			return {{}, {}, "mesh_identity_rest_positions_unavailable"};
		constexpr char restTag[] = "gkm-rest-order-v1";
		std::vector<uint8_t> rest(restTag, restTag + sizeof(restTag));
		rest.reserve(sizeof(restTag) + sizeof(uint32_t) + static_cast<size_t>(vertexCount) * 12);
		AppendIdentityU32(rest, static_cast<uint32_t>(vertexCount));
		for (int i = 0; i < vertexCount; ++i)
		{
			if (IdentityClock::now() >= deadline)
				return {{}, {}, "mesh_identity_budget_exhausted"};
			Pin value(Element(vertices.Get(), i, error));
			UnityVector3 point{};
			if (!error.empty() || !ReadVector(value.Get(), point, error))
				return {{}, {}, "mesh_identity_rest_vertex_invalid"};
			AppendIdentityFloat(rest, point.x);
			AppendIdentityFloat(rest, point.y);
			AppendIdentityFloat(rest, point.z);
		}

		if (IdentityClock::now() >= deadline)
			return {{}, {}, "mesh_identity_budget_exhausted"};
		auto topologyHash = HashMeshIdentity(topology);
		auto restHash = HashMeshIdentity(rest);
		if (IdentityClock::now() >= deadline)
			return {{}, {}, "mesh_identity_budget_exhausted"};
		if (topologyHash.empty() || restHash.empty())
			return {{}, {}, "mesh_identity_sha256_unavailable"};
		return {std::move(topologyHash), std::move(restHash), "complete"};
	}
}
