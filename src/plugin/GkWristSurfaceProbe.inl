#pragma once

namespace WristSurfaceProbe
{
	using namespace ShoeMeshProbe;
	using WristMeshProbe::IdentityArrayType;
	using WristMeshProbe::IdentityMethod;
	using WristMeshProbe::IdentitySystemClass;
	using WristMeshProbe::IdentityValue;
	using Clock = std::chrono::steady_clock;

	constexpr int kMaxSourceVertices = 24000;
	constexpr size_t kMaxPoints = 512;
	constexpr uint32_t kMaxSubmeshes = 64;
	constexpr uint32_t kMaxSourceIndices = 180000;
	constexpr uint32_t kMaxFaces = 1024;
	constexpr double kMinAxis = -0.36;
	constexpr double kMaxAxis = 0.36;
	constexpr double kMaxRadius = 0.09;

	struct SurfacePoint
	{
		int index;
		UnityVector3 local;
	};

	inline Json PointJson(int index, const UnityVector3& value)
	{
		Json row = Object();
		Set(row, "index", Number(index));
		Set(row, "rendererLocal", Vector(value));
		return row;
	}

	inline const char* ReadPositions(void* positions, int count, const Matrix& rendererToWorld,
	                                 const UnityVector3& elbow, const UnityVector3& wrist,
	                                 Clock::time_point deadline, int& inspected,
	                                 std::vector<SurfacePoint>& points)
	{
		const double ax = static_cast<double>(wrist.x) - elbow.x;
		const double ay = static_cast<double>(wrist.y) - elbow.y;
		const double az = static_cast<double>(wrist.z) - elbow.z;
		const double lengthSquared = ax * ax + ay * ay + az * az;
		if (!std::isfinite(lengthSquared) || lengthSquared < 0.02 * 0.02 || lengthSquared > 1.0)
			return "axis_unavailable";
		if (!IdentityArrayType(positions, "UnityEngine.Vector3[]") ||
		    ArrayLength(positions) != static_cast<uintptr_t>(count))
			return "position_array_mismatch";
		std::string error;
		for (int i = 0; i < count; ++i)
		{
			if (Clock::now() >= deadline)
				return "budget_exhausted";
			Pin boxed(Element(positions, i, error));
			UnityVector3 local{};
			if (!error.empty() || !ReadVector(boxed.Get(), local, error))
				return "position_read_failed";
			++inspected;
			const auto world = Point(rendererToWorld, local);
			const double x = static_cast<double>(world.x) - elbow.x;
			const double y = static_cast<double>(world.y) - elbow.y;
			const double z = static_cast<double>(world.z) - elbow.z;
			const double t = (x * ax + y * ay + z * az) / lengthSquared;
			if (!std::isfinite(t))
				return "position_not_finite";
			if (t < kMinAxis || t >= kMaxAxis)
				continue;
			const double rx = x - t * ax, ry = y - t * ay, rz = z - t * az;
			const double radiusSquared = rx * rx + ry * ry + rz * rz;
			if (!std::isfinite(radiusSquared))
				return "position_not_finite";
			if (radiusSquared <= kMaxRadius * kMaxRadius)
				points.push_back({i, local});
		}
		return Clock::now() < deadline ? "complete" : "budget_exhausted";
	}

	inline const char* ReadNormals(void* scratch, int count, const std::vector<SurfacePoint>& points,
	                               Clock::time_point deadline, uintptr_t& normalCount,
	                               uint32_t& emitted, Json& rows)
	{
		if (points.empty())
			return "not_attempted_no_emitted_vertices";
		if (Clock::now() >= deadline)
			return "budget_exhausted";
		static const Method getNormals = IdentityMethod(meshClass, "get_normals", "UnityEngine.Vector3[]", {});
		if (!getNormals)
			return "api_unavailable";
		std::string error;
		Pin normals(Invoke(getNormals, scratch, nullptr, error));
		if (!error.empty() || !IdentityArrayType(normals.Get(), "UnityEngine.Vector3[]"))
			return "normal_array_unavailable";
		normalCount = ArrayLength(normals.Get());
		if (!normalCount)
			return "normals_absent";
		if (normalCount != static_cast<uintptr_t>(count))
			return "normal_array_count_mismatch";
		for (const auto& point : points)
		{
			if (Clock::now() >= deadline)
				return "budget_exhausted";
			Pin boxed(Element(normals.Get(), point.index, error));
			UnityVector3 normal{};
			if (!error.empty() || !ReadVector(boxed.Get(), normal, error))
				return "normal_read_failed";
			Push(rows, PointJson(point.index, normal));
			++emitted;
		}
		return Clock::now() < deadline ? "complete" : "budget_exhausted";
	}

	struct TriangleCounts
	{
		int32_t submeshes = 0;
		uint32_t skippedNonTriangles = 0;
		uint32_t sourceIndices = 0;
		uint32_t inspectedIndices = 0;
		uint32_t inside = 0;
		uint32_t boundary = 0;
		uint32_t emitted = 0;
	};

	inline const char* ReadTriangles(void* scratch, const std::vector<uint8_t>& emittedIndices,
	                                 Clock::time_point deadline, TriangleCounts& counts, Json& faces)
	{
		if (Clock::now() >= deadline)
			return "budget_exhausted";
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
		if (!getSubmeshCount || !getTopology || !getIndexCount || !getIndices ||
		    !topologyClass || !intClass || !uintClass)
			return "api_unavailable";
		std::string error;
		if (!Primitive(getSubmeshCount, scratch, 0x08, &counts.submeshes, error) || counts.submeshes < 0 ||
		    static_cast<uint32_t>(counts.submeshes) > kMaxSubmeshes)
			return "submesh_count_invalid";
		if (!counts.submeshes)
			return "submeshes_absent";
		for (int32_t submesh = 0; submesh < counts.submeshes; ++submesh)
		{
			if (Clock::now() >= deadline)
				return "budget_exhausted";
			void* submeshArgs[] = {&submesh};
			Pin topology(Invoke(getTopology, scratch, submeshArgs, error));
			uint32_t mode = 0;
			if (!error.empty() || !IdentityValue(topology.Get(), topologyClass, mode))
				return "submesh_topology_unavailable";
			if (mode != 0) // UnityEngine.MeshTopology.Triangles
			{
				++counts.skippedNonTriangles;
				continue;
			}
			if (Clock::now() >= deadline)
				return "budget_exhausted";
			Pin indexCountValue(Invoke(getIndexCount, scratch, submeshArgs, error));
			uint32_t submeshCount = 0;
			if (!error.empty() || !IdentityValue(indexCountValue.Get(), uintClass, submeshCount) ||
			    submeshCount % 3 != 0)
				return "index_count_invalid";
			if (submeshCount > kMaxSourceIndices - counts.sourceIndices)
				return "source_index_cap_exceeded";
			counts.sourceIndices += submeshCount;
			if (!submeshCount)
				continue;
			if (Clock::now() >= deadline)
				return "budget_exhausted";
			bool applyBaseVertex = true;
			void* indexArgs[] = {&submesh, &applyBaseVertex};
			Pin indices(Invoke(getIndices, scratch, indexArgs, error));
			if (!error.empty() || !IdentityArrayType(indices.Get(), "System.Int32[]") ||
			    ArrayLength(indices.Get()) != submeshCount)
				return "index_array_mismatch";
			for (uint32_t i = 0; i < submeshCount; i += 3)
			{
				int32_t corners[3]{};
				unsigned included = 0;
				for (unsigned corner = 0; corner != 3; ++corner)
				{
					if (Clock::now() >= deadline)
						return "budget_exhausted";
					Pin boxed(Element(indices.Get(), static_cast<int>(i + corner), error));
					int32_t& index = corners[corner];
					if (!error.empty() || !IdentityValue(boxed.Get(), intClass, index) ||
					    index < 0 || static_cast<size_t>(index) >= emittedIndices.size())
						return "index_out_of_range";
					++counts.inspectedIndices;
					included += emittedIndices[index];
				}
				if (included != 3)
				{
					if (included)
						++counts.boundary;
					continue;
				}
				++counts.inside;
				if (counts.emitted == kMaxFaces)
					continue;
				Json cornersJson = Array();
				for (const auto index : corners)
					Push(cornersJson, Number(index));
				Json face = Object();
				Set(face, "submesh", Number(submesh));
				Set(face, "indices", std::move(cornersJson));
				Push(faces, std::move(face));
				++counts.emitted;
			}
		}
		if (Clock::now() >= deadline)
			return "budget_exhausted";
		if (!counts.sourceIndices)
			return "triangles_absent";
		return counts.inside > counts.emitted ? "face_cap_exceeded" : "complete";
	}

	inline ShoeMeshProbe::Json Capture(void* scratch, void* bakedPositions, int count,
	                                  const ShoeMeshProbe::Matrix& rendererToWorld,
	                                  const UnityVector3& elbow, const UnityVector3& wrist,
	                                  std::chrono::steady_clock::time_point deadline)
	{
		Json surface = Object(), roi = Object();
		Set(surface, "kind", Text("baked_scratch_elbow_roi"));
		Set(surface, "scope", Text("deformed BakeMesh scratch only; no material or bone weight attribution"));
		Set(roi, "axisMinInclusive", Number(kMinAxis));
		Set(roi, "axisMaxExclusive", Number(kMaxAxis));
		Set(roi, "radiusMaxMeters", Number(kMaxRadius));
		Set(roi, "axisBasis", Text("elbow is 0, wrist is 1; measured in world space"));
		Set(roi, "pointSelectionAtCap", Text("evenly sampled in increasing original vertex-index order"));
		Set(roi, "maxSourceVertices", Number(kMaxSourceVertices));
		Set(roi, "maxEmittedVertices", Number(kMaxPoints));
		Set(roi, "maxSourceTriangleIndices", Number(kMaxSourceIndices));
		Set(roi, "maxEmittedFaces", Number(kMaxFaces));
		Set(surface, "roi", std::move(roi));

		Json vertices = Object(), positions = Array(), normals = Object(), directions = Array();
		Json triangles = Object(), faces = Array();
		const char* vertexStatus = "source_unavailable";
		const char* normalStatus = "not_attempted_vertex_scan_incomplete";
		const char* triangleStatus = "not_attempted_vertex_scan_incomplete";
		int inspected = 0;
		uintptr_t normalCount = 0;
		uint32_t normalEmitted = 0;
		TriangleCounts triangleCounts;
		std::vector<SurfacePoint> points, selected;
		if (count < 1 || count > kMaxSourceVertices)
			vertexStatus = "source_vertex_count_out_of_bounds";
		else if (Clock::now() >= deadline)
			vertexStatus = "budget_exhausted";
		else
		{
			Pin scratchPin(scratch), positionPin(bakedPositions);
			if (scratchPin.Get() && positionPin.Get() && ObjectClass(scratchPin.Get()) == meshClass)
			{
				int32_t scratchCount = 0;
				std::string error;
				if (!Primitive(getVertexCount, scratchPin.Get(), 0x08, &scratchCount, error) || scratchCount != count)
					vertexStatus = "scratch_vertex_count_mismatch";
				else
				{
					vertexStatus = ReadPositions(positionPin.Get(), count, rendererToWorld, elbow, wrist,
					                              deadline, inspected, points);
					if (std::strcmp(vertexStatus, "complete") == 0)
					{
						if (points.size() <= kMaxPoints)
							selected = points;
						else
						{
							vertexStatus = "vertex_cap_exceeded";
							for (size_t i = 0; i != kMaxPoints; ++i)
								selected.push_back(points[i * (points.size() - 1) / (kMaxPoints - 1)]);
						}
						normalStatus = ReadNormals(scratchPin.Get(), count, selected,
						                           deadline, normalCount, normalEmitted, directions);
						triangleStatus = "not_attempted_no_emitted_vertices";
						if (!selected.empty())
						{
							std::vector<uint8_t> included(static_cast<size_t>(count), 0);
							for (const auto& point : selected)
								included[point.index] = 1;
							triangleStatus = ReadTriangles(scratchPin.Get(), included, deadline, triangleCounts, faces);
						}
						if (selected.size() != points.size() && std::strcmp(triangleStatus, "complete") == 0)
							triangleStatus = "complete_for_emitted_subset";
					}
				}
			}
		}
		for (const auto& point : selected)
			Push(positions, PointJson(point.index, point.local));

		Set(vertices, "status", Text(vertexStatus));
		Set(vertices, "sourceCount", Number(count));
		Set(vertices, "inspected", Number(inspected));
		Set(vertices, "insideRoi", Number(static_cast<double>(points.size())));
		Set(vertices, "emittedCount", Number(static_cast<double>(selected.size())));
		Set(vertices, "points", std::move(positions));
		Set(normals, "status", Text(normalStatus));
		Set(normals, "scope", Text("renderer-local baked normals for emitted positions only"));
		Set(normals, "sourceCount", Number(static_cast<double>(normalCount)));
		Set(normals, "emittedCount", Number(normalEmitted));
		Set(normals, "points", std::move(directions));
		Set(triangles, "status", Text(triangleStatus));
		Set(triangles, "scope", Text("triangle submeshes; only faces with all three indices among emitted vertices"));
		Set(triangles, "submeshCount", Number(triangleCounts.submeshes));
		Set(triangles, "nonTriangleSubmeshes", Number(triangleCounts.skippedNonTriangles));
		Set(triangles, "sourceIndexCount", Number(triangleCounts.sourceIndices));
		Set(triangles, "sourceIndexCountComplete", Flag(
			std::strcmp(triangleStatus, "complete") == 0 ||
			std::strcmp(triangleStatus, "complete_for_emitted_subset") == 0 ||
			std::strcmp(triangleStatus, "face_cap_exceeded") == 0 ||
			std::strcmp(triangleStatus, "triangles_absent") == 0));
		Set(triangles, "inspectedIndices", Number(triangleCounts.inspectedIndices));
		Set(triangles, "insideRoi", Number(triangleCounts.inside));
		Set(triangles, "boundaryFacesOmitted", Number(triangleCounts.boundary));
		Set(triangles, "emittedCount", Number(triangleCounts.emitted));
		Set(triangles, "faces", std::move(faces));
		Set(surface, "vertices", std::move(vertices));
		Set(surface, "normals", std::move(normals));
		Set(surface, "triangles", std::move(triangles));
		return surface;
	}
}
