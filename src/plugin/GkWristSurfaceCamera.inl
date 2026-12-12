#pragma once

namespace WristSurfaceCamera
{
	using namespace ShoeMeshProbe;

	inline bool ReadCameraMatrix(Method getter, const Pin& camera, Matrix& result, bool affine)
	{
		Pin boxed(StageLoader::Invoke(getter, camera.Get()));
		if (!boxed.Get() || ObjectClass(boxed.Get()) != matrixClass || !g_faceRuntime.readField)
			return false;
		for (size_t i = 0; i != 16; ++i)
		{
			if (!matrixFields[i])
				return false;
			g_faceRuntime.readField(boxed.Get(), matrixFields[i], &result.m[i]);
			if (!std::isfinite(result.m[i]))
				return false;
		}
		if (affine)
			return std::fabs(result.m[12]) <= 1e-4f && std::fabs(result.m[13]) <= 1e-4f &&
			       std::fabs(result.m[14]) <= 1e-4f && std::fabs(result.m[15] - 1) <= 1e-4f;
		return result.m[12] != 0 || result.m[13] != 0 || result.m[14] != 0 || result.m[15] != 0;
	}

	inline Json Read()
	{
		Json result = Object();
		Set(result, "scope", Text("actor_tick_main_camera_observation"));
		Pin camera(StageLoader::Invoke(StageLoader::cameraMain));
		if (!camera.Get() || !CameraBridge::IsAlive(camera.Get()))
		{
			Set(result, "status", Text(StageLoader::cameraMain ? "main_camera_unavailable" : "camera_api_unavailable"));
			return result;
		}
		static void* const cameraClass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Camera");
		static const Method getView =
			WristMeshProbe::IdentityMethod(cameraClass, "get_worldToCameraMatrix", "UnityEngine.Matrix4x4", {});
		static const Method getProjection =
			WristMeshProbe::IdentityMethod(cameraClass, "get_projectionMatrix", "UnityEngine.Matrix4x4", {});
		static const Method getWidth =
			WristMeshProbe::IdentityMethod(cameraClass, "get_pixelWidth", "System.Int32", {});
		static const Method getHeight =
			WristMeshProbe::IdentityMethod(cameraClass, "get_pixelHeight", "System.Int32", {});
		Matrix view, projection;
		int32_t width = 0, height = 0;
		std::string error;
		const auto id = WristMeshProbe::InstanceToken(camera.Get());
		if (!id || !getView || !getProjection || !getWidth || !getHeight ||
		    !ReadCameraMatrix(getView, camera, view, true) ||
		    !ReadCameraMatrix(getProjection, camera, projection, false) ||
		    !Primitive(getWidth, camera.Get(), 0x08, &width, error) ||
		    !Primitive(getHeight, camera.Get(), 0x08, &height, error) || width <= 0 || height <= 0)
		{
			Set(result, "status", Text("main_camera_readback_unavailable"));
			return result;
		}
		Set(result, "status", Text("observed"));
		Set(result, "instanceToken", Text(std::to_string(id)));
		Set(result, "worldToCamera", MatrixJson(view));
		Set(result, "projection", MatrixJson(projection));
		Set(result, "pixelWidth", Number(width));
		Set(result, "pixelHeight", Number(height));
		return result;
	}
}