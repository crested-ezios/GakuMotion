#pragma once

// =============================================================================
// GkAutoToolsAdapter.hpp — Optional gakuautotools.registry/v1 adapter
// =============================================================================
// Lazily connects to GakuAutoTools' process-wide tool registry on runtime ready
// and retries lazily on main-thread ticks so plugin load order never matters
// and there is zero impact when GakuAutoTools is absent.
//
// Strictly depends ONLY on public SDK contract headers under include/ +
// ../GkJsonLite.hpp + C++ STL. Never includes Core or internal plugin headers.
// =============================================================================

#include "GakuPlugin.h"
#include "GakuAutoToolsRegistry.h"
#include "GakuBurstBridge.h"
#include "GakuFaceDiagnostics.h"
#include "GakuMotionActor.h"
#include "GakuMotionClock.h"
#include "GakuMotionControlV1.h"
#include "GakuMotionDiagnostics.h"
#include "GakuMotionSceneNodes.h"
#include "GakuPhysicsDiagnostics.h"
#include "GakuStageMotionInput.h"
#include "../GkJsonLite.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace GakuMotion::autotools
{
	inline constexpr const char* kOwnerPluginId = "gakumotion";

	inline void AppendEscaped(std::string& out, const std::string& text)
	{
		out.push_back('"');
		for (const unsigned char ch : text)
		{
			switch (ch)
			{
			case '"': out += "\\\""; break;
			case '\\': out += "\\\\"; break;
			case '\b': out += "\\b"; break;
			case '\f': out += "\\f"; break;
			case '\n': out += "\\n"; break;
			case '\r': out += "\\r"; break;
			case '\t': out += "\\t"; break;
			default:
				if (ch < 0x20)
				{
					char buffer[8]{};
					std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(ch));
					out += buffer;
				}
				else
				{
					out.push_back(static_cast<char>(ch));
				}
			}
		}
		out.push_back('"');
	}

	inline std::string JStr(const std::string& text)
	{
		std::string out;
		AppendEscaped(out, text);
		return out;
	}

	inline std::string JNum(double value)
	{
		if (!std::isfinite(value)) return "0";
		char buffer[48]{};
		if (value == std::floor(value) && std::fabs(value) < 9.0e15)
			std::snprintf(buffer, sizeof(buffer), "%lld", static_cast<long long>(value));
		else
			std::snprintf(buffer, sizeof(buffer), "%.17g", value);
		return buffer;
	}

	inline std::string JBool(bool value)
	{
		return value ? "true" : "false";
	}

	template <class T>
	inline std::string JUInt(T value)
	{
		return std::to_string(static_cast<uint64_t>(value));
	}

	struct WristMeshRequest
	{
		bool right{}, surfaceProbe{};
		std::string renderer, mesh;
		int vertexCount{};
		std::vector<int> indices;
	};

	struct AdapterHooks
	{
		std::function<GakuStatus(const char* name, uint32_t version, uint32_t size, void* out)> queryService;
		std::function<bool()> isShuttingDown;
		std::function<void(const char*)> logInfo;
		std::function<void(const char*)> logWarn;
		uint32_t pollIntervalMs{2};
		uint32_t submitTimeoutMs{5000};
		std::function<std::string(bool arm, int32_t slotIndex, const std::string& filter)> readAuxPose;
		std::function<std::string(int32_t slotIndex, const std::string& filter, WristMeshRequest)> armWristMesh;
	};

	class Adapter
	{
	public:
		explicit Adapter(AdapterHooks hooks)
			: hooks_(std::move(hooks))
		{
		}

		~Adapter()
		{
			Shutdown();
		}

		Adapter(const Adapter&) = delete;
		Adapter& operator=(const Adapter&) = delete;

		bool IsConnected() const noexcept
		{
			return connected_.load(std::memory_order_acquire);
		}

		void OnRuntimeReady()
		{
			if (IsStopping()) return;
			std::lock_guard<std::mutex> lock(connectMutex_);
			if (connected_.load(std::memory_order_acquire) || IsStopping()) return;
			tickCounter_.store(0, std::memory_order_relaxed);
			nextRetryTick_.store(0, std::memory_order_relaxed);
			TryConnectLocked();
		}

		void OnTick()
		{
			if (connected_.load(std::memory_order_acquire) || IsStopping()) return;
			const uint64_t tick = tickCounter_.fetch_add(1, std::memory_order_relaxed);
			if (tick < nextRetryTick_.load(std::memory_order_relaxed)) return;

			std::lock_guard<std::mutex> lock(connectMutex_);
			if (connected_.load(std::memory_order_acquire) || IsStopping()) return;
			if (!TryConnectLocked())
			{
				nextRetryTick_.store(tick + 60, std::memory_order_relaxed);
			}
		}

		void Shutdown()
		{
			shuttingDown_.store(true, std::memory_order_release);
			{
				std::lock_guard<std::mutex> lock(leaseMutex_);
				sceneNodesLease_ = 0;
				sceneNodesRevision_ = 0;
			}
			{
				std::lock_guard<std::mutex> lock(servicesMutex_);
				controlV1_ = {};
				sceneNodes_ = {};
				actor_ = {};
				clock_ = {};
				diagnostics_ = {};
			}
			std::lock_guard<std::mutex> lock(connectMutex_);
			if (connected_.load(std::memory_order_acquire))
			{
				if (registry_.unregisterOwner)
				{
					registry_.unregisterOwner(registry_.context, kOwnerPluginId);
				}
				registry_ = {};
				connected_.store(false, std::memory_order_release);
			}
		}

	private:
		static std::string MakeErrorJson(const std::string& error,
		                                 const std::string& status = "",
		                                 const std::string& action = "")
		{
			std::string out = "{\"ok\":false";
			if (!action.empty()) out += ",\"action\":" + JStr(action);
			if (!status.empty()) out += ",\"status\":" + JStr(status);
			out += ",\"error\":" + JStr(error) + "}";
			return out;
		}

		static const char* ControlErrorName(control::v1::Error err) noexcept
		{
			using E = control::v1::Error;
			switch (err)
			{
			case E::Ok: return "Ok";
			case E::Pending: return "Pending";
			case E::Unavailable: return "Unavailable";
			case E::InvalidArgument: return "InvalidArgument";
			case E::VersionMismatch: return "VersionMismatch";
			case E::SizeMismatch: return "SizeMismatch";
			case E::Unsupported: return "Unsupported";
			case E::NotFound: return "NotFound";
			case E::NotReady: return "NotReady";
			case E::Protected: return "Protected";
			case E::StaleSession: return "StaleSession";
			case E::StaleMotion: return "StaleMotion";
			case E::Busy: return "Busy";
			case E::Failed: return "Failed";
			}
			return "Unknown";
		}

		static const char* ControlErrorMessage(control::v1::Error err) noexcept
		{
			using E = control::v1::Error;
			switch (err)
			{
			case E::Ok: return "Command completed";
			case E::Pending: return "Waiting for Unity main-thread command drain";
			case E::Unavailable: return "Control provider is unavailable";
			case E::InvalidArgument: return "Invalid control argument";
			case E::VersionMismatch: return "Unsupported Control API version";
			case E::SizeMismatch: return "Control API structure size mismatch";
			case E::Unsupported: return "Control capability is not supported";
			case E::NotFound: return "Control item or ticket was not found";
			case E::NotReady: return "Playback or scene is not ready";
			case E::Protected: return "Screenshot, sharing, or scene protection blocks control";
			case E::StaleSession: return "Session changed; refresh state before submitting";
			case E::StaleMotion: return "Motion, formation, or library changed; refresh state before submitting";
			case E::Busy: return "Control queue or operation is busy";
			case E::Failed: return "Control operation failed";
			}
			return "Unknown control error";
		}

		static const char* SceneStatusName(scene_nodes::v1::Status st) noexcept
		{
			using S = scene_nodes::v1::Status;
			switch (st)
			{
			case S::Ok: return "Ok";
			case S::Unavailable: return "Unavailable";
			case S::InvalidArgument: return "InvalidArgument";
			case S::VersionMismatch: return "VersionMismatch";
			case S::SizeMismatch: return "SizeMismatch";
			case S::NotReady: return "NotReady";
			case S::StaleCatalog: return "StaleCatalog";
			case S::Busy: return "Busy";
			case S::Protected: return "Protected";
			case S::Failed: return "Failed";
			case S::WrongThread: return "WrongThread";
			}
			return "Unknown";
		}

		static const char* BurstStateName(uint32_t state) noexcept
		{
			switch (state)
			{
			case GBB_STATE_UNINITIALIZED: return "uninitialized";
			case GBB_STATE_DISCOVERING: return "discovering";
			case GBB_STATE_READY: return "ready";
			case GBB_STATE_OBSERVING: return "observing";
			case GBB_STATE_INJECTING: return "injecting";
			case GBB_STATE_UNAVAILABLE: return "unavailable";
			case GBB_STATE_FAULTED: return "faulted";
			case GBB_STATE_SHUTDOWN: return "shutdown";
			default: return "unknown";
			}
		}

		static const char* PhysicsBackendName(int backend) noexcept
		{
			switch (backend)
			{
			case 0: return "off";
			case 1: return "fallback";
			case 2: return "native";
			default: return "unknown";
			}
		}

		static bool IsFiniteInt(const jsonlite::Value* v, int64_t& out) noexcept
		{
			if (!v || !v->IsNumber() || !std::isfinite(v->numberValue) ||
				v->numberValue != std::floor(v->numberValue))
				return false;
			if (v->numberValue < static_cast<double>(INT64_MIN) ||
				v->numberValue > static_cast<double>(INT64_MAX))
				return false;
			out = static_cast<int64_t>(v->numberValue);
			return true;
		}

		static bool IsFiniteNumber(const jsonlite::Value* v, double& out) noexcept
		{
			if (!v || !v->IsNumber() || !std::isfinite(v->numberValue)) return false;
			out = v->numberValue;
			return true;
		}

		static const jsonlite::Value* FindAlias(const jsonlite::Value& obj,
		                                        const char* primary,
		                                        const char* alias = nullptr) noexcept
		{
			if (const auto* p = obj.Find(primary)) return p;
			if (alias) return obj.Find(alias);
			return nullptr;
		}

		static bool EqualsIgnoreCase(const std::string& a, const std::string& b) noexcept
		{
			if (a.size() != b.size()) return false;
			for (size_t i = 0; i < a.size(); ++i)
			{
				if (std::tolower(static_cast<unsigned char>(a[i])) !=
					std::tolower(static_cast<unsigned char>(b[i])))
				{
					return false;
				}
			}
			return true;
		}

		static bool ContainsIgnoreCase(const std::string& haystack, const std::string& needle) noexcept
		{
			if (needle.empty()) return true;
			if (needle.size() > haystack.size()) return false;
			const auto it = std::search(
				haystack.begin(), haystack.end(),
				needle.begin(), needle.end(),
				[](char ch1, char ch2) {
					return std::tolower(static_cast<unsigned char>(ch1)) ==
						std::tolower(static_cast<unsigned char>(ch2));
				});
			return it != haystack.end();
		}

		static bool ParseVec3Value(const jsonlite::Value* node,
		                           control::v1::Vec3& out,
		                           const char* fieldName,
		                           std::string& error)
		{
			if (!node)
			{
				error = std::string(fieldName) + " is required";
				return false;
			}
			double x = 0.0, y = 0.0, z = 0.0;
			if (node->IsArray())
			{
				if (node->Size() != 3 ||
					!IsFiniteNumber(node->At(0), x) ||
					!IsFiniteNumber(node->At(1), y) ||
					!IsFiniteNumber(node->At(2), z))
				{
					error = std::string(fieldName) + " array must have 3 finite numbers";
					return false;
				}
			}
			else if (node->IsObject())
			{
				if (!IsFiniteNumber(node->Find("x"), x) ||
					!IsFiniteNumber(node->Find("y"), y) ||
					!IsFiniteNumber(node->Find("z"), z))
				{
					error = std::string(fieldName) + " object must have finite x, y, z";
					return false;
				}
			}
			else
			{
				error = std::string(fieldName) + " must be [x,y,z] or {x,y,z}";
				return false;
			}
			out = control::v1::Vec3{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
			return true;
		}

		static bool ParseRgbArray(const jsonlite::Value* node,
		                          float (&out)[3],
		                          const char* fieldName,
		                          std::string& error)
		{
			if (!node || !node->IsArray() || node->Size() != 3)
			{
				error = std::string(fieldName) + " must be an array of 3 numbers in [0,1]";
				return false;
			}
			for (size_t i = 0; i < 3; ++i)
			{
				double v = 0.0;
				if (!IsFiniteNumber(node->At(i), v) || v < 0.0 || v > 1.0)
				{
					error = std::string(fieldName) + " components must be finite numbers in [0,1]";
					return false;
				}
				out[i] = static_cast<float>(v);
			}
			return true;
		}

		static void PopulateControlTokens(control::v1::Command& cmd, const control::v1::State& st) noexcept
		{
			cmd.session = st.session;
			cmd.motionGeneration = st.motionGeneration;
			cmd.libraryRevision = st.libraryRevision;
			cmd.formationRevision = st.formationRevision;
			cmd.actorEpoch = st.actorEpoch;
		}

		struct HumanoidBoneEntry
		{
			int32_t id;
			const char* name;
		};

		static const std::array<HumanoidBoneEntry, 51>& HumanoidBoneTable() noexcept
		{
			static constexpr std::array<HumanoidBoneEntry, 51> kTable = {{
				{0, "Hips"},
				{7, "Spine"},
				{8, "Chest"},
				{9, "Neck"},
				{10, "Head"},
				{11, "LeftShoulder"},
				{12, "RightShoulder"},
				{13, "LeftUpperArm"},
				{14, "RightUpperArm"},
				{15, "LeftLowerArm"},
				{16, "RightLowerArm"},
				{17, "LeftHand"},
				{18, "RightHand"},
				{1, "LeftUpperLeg"},
				{2, "RightUpperLeg"},
				{3, "LeftLowerLeg"},
				{4, "RightLowerLeg"},
				{5, "LeftFoot"},
				{6, "RightFoot"},
				{19, "LeftToes"},
				{20, "RightToes"},
				{24, "LeftThumbProximal"},
				{25, "LeftThumbIntermediate"},
				{26, "LeftThumbDistal"},
				{27, "LeftIndexProximal"},
				{28, "LeftIndexIntermediate"},
				{29, "LeftIndexDistal"},
				{30, "LeftMiddleProximal"},
				{31, "LeftMiddleIntermediate"},
				{32, "LeftMiddleDistal"},
				{33, "LeftRingProximal"},
				{34, "LeftRingIntermediate"},
				{35, "LeftRingDistal"},
				{36, "LeftLittleProximal"},
				{37, "LeftLittleIntermediate"},
				{38, "LeftLittleDistal"},
				{39, "RightThumbProximal"},
				{40, "RightThumbIntermediate"},
				{41, "RightThumbDistal"},
				{42, "RightIndexProximal"},
				{43, "RightIndexIntermediate"},
				{44, "RightIndexDistal"},
				{45, "RightMiddleProximal"},
				{46, "RightMiddleIntermediate"},
				{47, "RightMiddleDistal"},
				{48, "RightRingProximal"},
				{49, "RightRingIntermediate"},
				{50, "RightRingDistal"},
				{51, "RightLittleProximal"},
				{52, "RightLittleIntermediate"},
				{53, "RightLittleDistal"},
			}};
			return kTable;
		}

		static const char* FindHumanoidBoneById(int32_t hid) noexcept
		{
			for (const auto& entry : HumanoidBoneTable())
			{
				if (entry.id == hid) return entry.name;
			}
			return nullptr;
		}

		static bool FindHumanoidBoneByName(const std::string& name, HumanoidBoneEntry& out) noexcept
		{
			for (const auto& entry : HumanoidBoneTable())
			{
				if (EqualsIgnoreCase(name, entry.name))
				{
					out = entry;
					return true;
				}
			}
			return false;
		}

		static bool ResolveBoneTarget(const jsonlite::Value& args,
		                              int32_t& outHid,
		                              std::string& outName,
		                              std::string& error)
		{
			const auto* hidNode = FindAlias(args, "humanoid_id", "humanoidId");
			if (!hidNode) hidNode = args.Find("hid");
			const auto* boneNode = FindAlias(args, "bone", "bone_name");
			if (!boneNode) boneNode = args.Find("boneName");

			if (hidNode)
			{
				int64_t hv = -1;
				if (!IsFiniteInt(hidNode, hv) || hv < 0 || hv > 53)
				{
					error = "humanoid_id must be a valid humanoid bone integer";
					return false;
				}
				const char* canonical = FindHumanoidBoneById(static_cast<int32_t>(hv));
				if (!canonical)
				{
					error = "Unknown humanoid_id";
					return false;
				}
				if (boneNode)
				{
					if (!boneNode->IsString() || boneNode->stringValue.empty())
					{
						error = "bone must be a non-empty string";
						return false;
					}
					HumanoidBoneEntry byName{};
					if (!FindHumanoidBoneByName(boneNode->stringValue, byName) ||
						byName.id != static_cast<int32_t>(hv))
					{
						error = "bone does not match humanoid_id";
						return false;
					}
				}
				outHid = static_cast<int32_t>(hv);
				outName = canonical;
				return true;
			}

			if (boneNode)
			{
				if (!boneNode->IsString() || boneNode->stringValue.empty())
				{
					error = "bone must be a non-empty string";
					return false;
				}
				HumanoidBoneEntry byName{};
				if (!FindHumanoidBoneByName(boneNode->stringValue, byName))
				{
					error = "Unknown humanoid bone name: " + boneNode->stringValue;
					return false;
				}
				outHid = byName.id;
				outName = byName.name;
				return true;
			}

			error = "humanoid_id or bone is required";
			return false;
		}

		static bool IsValidStudioVideoPath(const std::string& path, std::string& error)
		{
			if (path.size() >= control::v1::PathCapacity ||
				path.find('\0') != std::string::npos ||
				path.find("://") != std::string::npos ||
				path.rfind("\\\\", 0) == 0 ||
				path.rfind("//", 0) == 0)
			{
				error = "video.path must be a local file path shorter than PathCapacity";
				return false;
			}
			if (!path.empty())
			{
				const bool winAbs = path.size() >= 3 &&
					std::isalpha(static_cast<unsigned char>(path[0])) &&
					path[1] == ':' &&
					(path[2] == '\\' || path[2] == '/');
				if (!winAbs)
				{
					error = "video.path must use an absolute local file path";
					return false;
				}
			}
			return true;
		}

		static const char* CameraPresetName(const control::v1::CameraConfig& cfg) noexcept
		{
			if (cfg.enabled == 0) return "game";
			if (cfg.mode != static_cast<uint32_t>(control::v1::CameraMode::Follow)) return "vmd";
			return cfg.followBehavior == static_cast<uint32_t>(control::v1::FollowBehavior::LookAt)
				? "look_at"
				: "follow";
		}

		static const char* CameraModeName(uint32_t mode) noexcept
		{
			switch (static_cast<control::v1::CameraMode>(mode))
			{
			case control::v1::CameraMode::Track: return "track";
			case control::v1::CameraMode::Hold: return "hold";
			case control::v1::CameraMode::Follow: return "follow";
			}
			return "unknown";
		}

		static const char* FollowBehaviorName(uint32_t behavior) noexcept
		{
			return behavior == static_cast<uint32_t>(control::v1::FollowBehavior::LookAt)
				? "look_at"
				: "follow_move";
		}

		static const char* FollowTargetName(uint32_t target) noexcept
		{
			switch (static_cast<control::v1::CameraFollowTarget>(target))
			{
			case control::v1::CameraFollowTarget::Hips: return "hips";
			case control::v1::CameraFollowTarget::Chest: return "chest";
			case control::v1::CameraFollowTarget::Head: return "head";
			}
			return "unknown";
		}

		static const char* StudioFocusModeName(uint32_t mode) noexcept
		{
			switch (static_cast<control::v1::StudioFocusMode>(mode))
			{
			case control::v1::StudioFocusMode::Native: return "native";
			case control::v1::StudioFocusMode::Eyes: return "eyes";
			case control::v1::StudioFocusMode::Head: return "head";
			case control::v1::StudioFocusMode::FixedDistance: return "fixed_distance";
			}
			return "unknown";
		}

		static const char* GazeModeName(uint32_t mode) noexcept
		{
			switch (static_cast<control::v1::GazeMode>(mode))
			{
			case control::v1::GazeMode::Auto: return "auto";
			case control::v1::GazeMode::ForceOff: return "force_off";
			case control::v1::GazeMode::DesktopOn: return "desktop_on";
			}
			return "unknown";
		}

		static control::v1::Vec3 ActiveCameraOffset(const control::v1::CameraConfig& cfg) noexcept
		{
			if (cfg.mode != static_cast<uint32_t>(control::v1::CameraMode::Follow))
			{
				return cfg.usePerModeTransforms != 0 ? cfg.transformTrack.position : cfg.vmdOffset;
			}
			if (cfg.usePerModeTransforms != 0)
			{
				return cfg.followBehavior == static_cast<uint32_t>(control::v1::FollowBehavior::LookAt)
					? cfg.transformLookAt.position
					: cfg.transformFollowMove.position;
			}
			return cfg.followOffset;
		}

		static bool ParseArgsObject(const char* argsJson, jsonlite::Value& out, std::string& error)
		{
			if (!argsJson || *argsJson == '\0')
			{
				out = {};
				out.type = jsonlite::Type::Object;
				return true;
			}
			if (!jsonlite::ParseText(argsJson, out, error)) return false;
			if (!out.IsObject())
			{
				error = "Tool arguments must be a JSON object";
				return false;
			}
			return true;
		}

		static GakuStatus WriteJsonResponse(const std::string& json,
		                                    uint32_t responseCapacity,
		                                    char* responseJson,
		                                    uint32_t* requiredBytes)
		{
			if (!requiredBytes) return GAKU_E_INVALID_ARGUMENT;
			const uint32_t needed = static_cast<uint32_t>(json.size() + 1);
			*requiredBytes = needed;
			if (!responseJson || responseCapacity < needed) return GAKU_E_SIZE;
			std::memcpy(responseJson, json.data(), needed);
			return GAKU_OK;
		}

		bool IsStopping() const noexcept
		{
			return shuttingDown_.load(std::memory_order_acquire) ||
				(hooks_.isShuttingDown && hooks_.isShuttingDown());
		}

		template <class Handler>
		static GakuStatus InvokeTrampoline(void* userData,
		                                   const char* argsJson,
		                                   uint32_t responseCapacity,
		                                   char* responseJson,
		                                   uint32_t* requiredBytes,
		                                   Handler&& handler)
		{
			if (!requiredBytes) return GAKU_E_INVALID_ARGUMENT;
			auto* self = static_cast<Adapter*>(userData);
			if (!self || self->IsStopping())
			{
				return WriteJsonResponse(MakeErrorJson("gakumotion shutting down", "Unavailable"),
				                         responseCapacity, responseJson, requiredBytes);
			}
			try
			{
				jsonlite::Value args;
				std::string parseError;
				if (!ParseArgsObject(argsJson, args, parseError))
				{
					return WriteJsonResponse(MakeErrorJson(parseError, "InvalidArgument"),
					                         responseCapacity, responseJson, requiredBytes);
				}
				const std::string result = handler(*self, args);
				return WriteJsonResponse(result, responseCapacity, responseJson, requiredBytes);
			}
			catch (...)
			{
				try
				{
					return WriteJsonResponse(MakeErrorJson("Internal exception", "Failed"),
					                         responseCapacity, responseJson, requiredBytes);
				}
				catch (...)
				{
					return GAKU_E_INTERNAL;
				}
			}
		}

		static GakuStatus InvokeMotionStatus(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleMotionStatus(args); });
		}
		static GakuStatus InvokeMotionList(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleMotionList(args); });
		}
		static GakuStatus InvokeMotionLoad(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleMotionLoad(args); });
		}
		static GakuStatus InvokeMotionTransport(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleMotionTransport(args); });
		}
		static GakuStatus InvokeMotionSceneNodes(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleMotionSceneNodes(args); });
		}
		static GakuStatus InvokeMotionFormation(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleMotionFormation(args); });
		}
		static GakuStatus InvokeMotionExperiment(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleMotionExperiment(args); });
		}
		static GakuStatus InvokeMotionCamera(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleMotionCamera(args); });
		}
		static GakuStatus InvokeMotionStage(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleMotionStage(args); });
		}
		static GakuStatus InvokeMotionFacial(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleMotionFacial(args); });
		}
		static GakuStatus InvokeMotionBone(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleMotionBone(args); });
		}
		static GakuStatus InvokeMotionGaze(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleMotionGaze(args); });
		}
		static GakuStatus InvokeMotionStudio(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleMotionStudio(args); });
		}
		static GakuStatus InvokeDiagPhysics(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleDiagPhysics(args); });
		}
		static GakuStatus InvokeDiagAux(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleDiagAux(args); });
		}
		static GakuStatus InvokeDiagFace(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleDiagFace(args); });
		}
		static GakuStatus InvokeDiagBurst(void* ud, const char* a, uint32_t c, char* r, uint32_t* req)
		{
			return InvokeTrampoline(ud, a, c, r, req, [](Adapter& s, const jsonlite::Value& args) { return s.HandleDiagBurst(args); });
		}

		// ---- Lazy Domain Service Query Helpers -----------------------------

		bool EnsureControlV1(control::v1::Api& out)
		{
			{
				std::lock_guard<std::mutex> lock(servicesMutex_);
				if (controlV1_.apiVersion == control::v1::Version &&
					controlV1_.structSize >= sizeof(control::v1::Api) &&
					controlV1_.getState && controlV1_.submit && controlV1_.poll && controlV1_.release)
				{
					out = controlV1_;
					return true;
				}
			}
			if (!hooks_.queryService) return false;
			control::v1::Api queried{};
			if (hooks_.queryService(control::v1::ServiceName, control::v1::Version,
			                        sizeof(queried), &queried) != GAKU_OK)
			{
				return false;
			}
			if (queried.apiVersion != control::v1::Version ||
				queried.structSize < sizeof(control::v1::Api) ||
				!queried.getState || !queried.submit || !queried.poll || !queried.release)
			{
				return false;
			}
			std::lock_guard<std::mutex> lock(servicesMutex_);
			controlV1_ = queried;
			out = queried;
			return true;
		}

		bool EnsureSceneNodes(scene_nodes::v1::Api& out)
		{
			{
				std::lock_guard<std::mutex> lock(servicesMutex_);
				if (sceneNodes_.apiVersion == scene_nodes::v1::Version &&
					sceneNodes_.structSize >= sizeof(scene_nodes::v1::Api) &&
					sceneNodes_.getState && sceneNodes_.getNode &&
					sceneNodes_.acquire && sceneNodes_.apply && sceneNodes_.release)
				{
					out = sceneNodes_;
					return true;
				}
			}
			if (!hooks_.queryService) return false;
			scene_nodes::v1::Api queried{};
			if (hooks_.queryService(scene_nodes::v1::ServiceName, scene_nodes::v1::Version,
			                        sizeof(queried), &queried) != GAKU_OK)
			{
				return false;
			}
			if (queried.apiVersion != scene_nodes::v1::Version ||
				queried.structSize < sizeof(scene_nodes::v1::Api) ||
				!queried.getState || !queried.getNode ||
				!queried.acquire || !queried.apply || !queried.release)
			{
				return false;
			}
			std::lock_guard<std::mutex> lock(servicesMutex_);
			sceneNodes_ = queried;
			out = queried;
			return true;
		}

		bool EnsureActor(GakuMotionActorService& out)
		{
			{
				std::lock_guard<std::mutex> lock(servicesMutex_);
				if (actor_.abiVersion == GAKU_MOTION_ACTOR_VERSION &&
					actor_.structSize >= sizeof(GakuMotionActorService) &&
					actor_.getSelected)
				{
					out = actor_;
					return true;
				}
			}
			if (!hooks_.queryService) return false;
			GakuMotionActorService queried{};
			if (hooks_.queryService(GAKU_MOTION_ACTOR_SERVICE, GAKU_MOTION_ACTOR_VERSION,
			                        sizeof(queried), &queried) != GAKU_OK)
			{
				return false;
			}
			if (queried.abiVersion != GAKU_MOTION_ACTOR_VERSION ||
				queried.structSize < sizeof(GakuMotionActorService) ||
				!queried.getSelected)
			{
				return false;
			}
			std::lock_guard<std::mutex> lock(servicesMutex_);
			actor_ = queried;
			out = queried;
			return true;
		}

		bool EnsureClock(GakuMotionClockServiceV1& out)
		{
			{
				std::lock_guard<std::mutex> lock(servicesMutex_);
				if (clock_.abiVersion == GAKU_MOTION_CLOCK_VERSION &&
					clock_.structSize >= sizeof(GakuMotionClockServiceV1) &&
					clock_.getSnapshot)
				{
					out = clock_;
					return true;
				}
			}
			if (!hooks_.queryService) return false;
			GakuMotionClockServiceV1 queried{};
			if (hooks_.queryService(GAKU_SERVICE_MOTION_CLOCK, GAKU_MOTION_CLOCK_VERSION,
			                        sizeof(queried), &queried) != GAKU_OK)
			{
				return false;
			}
			if (queried.abiVersion != GAKU_MOTION_CLOCK_VERSION ||
				queried.structSize < sizeof(GakuMotionClockServiceV1) ||
				!queried.getSnapshot)
			{
				return false;
			}
			std::lock_guard<std::mutex> lock(servicesMutex_);
			clock_ = queried;
			out = queried;
			return true;
		}

		bool EnsureDiagnostics(GakuMotionDiagnosticsServiceV1& out)
		{
			{
				std::lock_guard<std::mutex> lock(servicesMutex_);
				if (diagnostics_.abiVersion == GAKU_MOTION_DIAGNOSTICS_VERSION &&
					diagnostics_.structSize >= sizeof(GakuMotionDiagnosticsServiceV1))
				{
					out = diagnostics_;
					return true;
				}
			}
			if (!hooks_.queryService) return false;
			GakuMotionDiagnosticsServiceV1 queried{};
			if (hooks_.queryService(GAKU_SERVICE_MOTION_DIAGNOSTICS, GAKU_MOTION_DIAGNOSTICS_VERSION,
			                        sizeof(queried), &queried) != GAKU_OK)
			{
				return false;
			}
			if (queried.abiVersion != GAKU_MOTION_DIAGNOSTICS_VERSION ||
				queried.structSize < sizeof(GakuMotionDiagnosticsServiceV1))
			{
				return false;
			}
			std::lock_guard<std::mutex> lock(servicesMutex_);
			diagnostics_ = queried;
			out = queried;
			return true;
		}

		void WarmDomainServices()
		{
			control::v1::Api cv1{};
			scene_nodes::v1::Api sn{};
			GakuMotionActorService ac{};
			GakuMotionClockServiceV1 cl{};
			GakuMotionDiagnosticsServiceV1 dg{};
			(void)EnsureControlV1(cv1);
			(void)EnsureSceneNodes(sn);
			(void)EnsureActor(ac);
			(void)EnsureClock(cl);
			(void)EnsureDiagnostics(dg);
		}

		// Submits a ControlV1 mutation and waits for terminal completion.
		// MUST NEVER be called from GAKU_AUTOTOOLS_THREAD_MAIN handlers.
		control::v1::Error SubmitControlV1AndWait(const control::v1::Api& api,
		                                          const control::v1::Command& cmd,
		                                          control::v1::Result& outResult)
		{
			using namespace control::v1;
			outResult = {};
			outResult.apiVersion = Version;
			outResult.structSize = sizeof(outResult);
			if (!api.submit || !api.poll || !api.release)
			{
				outResult.status = Error::Unavailable;
				std::snprintf(outResult.message, sizeof(outResult.message), "%s",
				              ControlErrorMessage(Error::Unavailable));
				return Error::Unavailable;
			}

			uint64_t ticket = 0;
			const Error submitErr = api.submit(&cmd, &ticket);
			if (submitErr != Error::Pending)
			{
				outResult.status = submitErr;
				std::snprintf(outResult.message, sizeof(outResult.message), "%s",
				              ControlErrorMessage(submitErr));
				return submitErr;
			}
			if (ticket == 0)
			{
				outResult.status = Error::Failed;
				std::snprintf(outResult.message, sizeof(outResult.message), "%s",
				              "submit returned Pending with zero ticket");
				return Error::Failed;
			}

			const uint32_t pollMs = hooks_.pollIntervalMs > 0 ? hooks_.pollIntervalMs : 1u;
			const uint32_t timeoutMs = hooks_.submitTimeoutMs > 0 ? hooks_.submitTimeoutMs : 5000u;
			const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);

			while (true)
			{
				Result res{};
				res.apiVersion = Version;
				res.structSize = sizeof(res);
				const Error pollErr = api.poll(ticket, sizeof(res), &res);
				if (pollErr != Error::Ok)
				{
					outResult.ticket = ticket;
					outResult.status = (pollErr == Error::Pending) ? Error::Failed : pollErr;
					std::snprintf(outResult.message, sizeof(outResult.message), "%s",
					              ControlErrorMessage(outResult.status));
					api.release(ticket);
					return outResult.status;
				}
				if (res.status != Error::Pending)
				{
					api.release(ticket);
					outResult = res;
					return res.status;
				}
				if (IsStopping())
				{
					outResult.ticket = ticket;
					outResult.status = Error::Unavailable;
					std::snprintf(outResult.message, sizeof(outResult.message), "%s",
					              "gakumotion shutting down while command pending");
					// Do not release a Pending ticket (release(Pending) returns Busy).
					return Error::Unavailable;
				}
				if (std::chrono::steady_clock::now() >= deadline)
				{
					outResult.ticket = ticket;
					outResult.status = Error::Busy;
					std::snprintf(outResult.message, sizeof(outResult.message), "%s",
					              "Timed out waiting for Unity main-thread command completion");
					// Do not release a Pending ticket (release(Pending) returns Busy).
					return Error::Busy;
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(pollMs));
			}
		}

		bool TryConnectLocked()
		{
			if (!hooks_.queryService) return false;
			GakuAutoToolsRegistryV1 reg{};
			const GakuStatus st = hooks_.queryService(
				GAKU_SERVICE_AUTOTOOLS_REGISTRY,
				GAKU_AUTOTOOLS_REGISTRY_VERSION,
				sizeof(reg),
				&reg);
			if (st != GAKU_OK) return false;
			if (reg.abiVersion != GAKU_AUTOTOOLS_REGISTRY_VERSION ||
				reg.structSize < sizeof(GakuAutoToolsRegistryV1) ||
				!reg.registerTool || !reg.unregisterOwner)
			{
				return false;
			}

			const GakuAutoToolsToolDescV1 tools[] = {
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"motion.status",
					"Read current GakuMotion playback, timeline, actor, formation, clock, and camera status.",
					R"({"type":"object","properties":{}})",
					GAKU_AUTOTOOLS_THREAD_MAIN,
					0u,
					&InvokeMotionStatus,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"motion.list",
					"List available GakuMotion tracks, loaded key, library revision, and track details.",
					R"({"type":"object","properties":{"filter":{"type":"string"},"refresh":{"type":"boolean","default":false}}})",
					GAKU_AUTOTOOLS_THREAD_ANY,
					0u,
					&InvokeMotionList,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"motion.load",
					"Load a GakuMotion track by exact library key (supports solo and multi-idol formation).",
					R"({"type":"object","properties":{"motion_key":{"type":"string"},"autoplay":{"type":"boolean","default":false},"mode":{"type":"string","enum":["preview","play"]}},"required":["motion_key"]})",
					GAKU_AUTOTOOLS_THREAD_ANY,
					0u,
					&InvokeMotionLoad,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"motion.transport",
					"Control GakuMotion playback: play, pause, stop, seek, seek_frame, step_frame, reload, cycle, speed, play_mode, volume, offset, camera, or scene.",
					R"({"type":"object","properties":{"action":{"type":"string","enum":["play","pause","stop","seek","seek_frame","step_frame","reload","cycle","speed","play_mode","volume","offset","camera","scene"]},"value":{"type":["number","string"]},"frame":{"type":"integer","minimum":0},"delta":{"type":"integer"},"mode":{"type":"string","enum":["once","single_loop","list_loop","shuffle"]},"save":{"type":"boolean","default":false},"offset":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3},"scene":{"type":"integer"},"camera":{"type":"object"}},"required":["action"]})",
					GAKU_AUTOTOOLS_THREAD_ANY,
					0u,
					&InvokeMotionTransport,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"motion.scene_nodes",
					"Inspect, apply, or release GakuMotion stage background scene node visibility.",
					R"({"type":"object","properties":{"action":{"type":"string","enum":["list","apply","release"],"default":"list"},"updates":{"type":"array","items":{"type":"object","properties":{"name":{"type":"string"},"handle":{"type":"integer"},"active":{"type":"boolean"}}}}}})",
					GAKU_AUTOTOOLS_THREAD_MAIN,
					0u,
					&InvokeMotionSceneNodes,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"motion.formation",
					"Query or update multi-idol StageFormation slot status, selection, swapping, offsets, and source reuse.",
					R"({"type":"object","properties":{"action":{"type":"string","enum":["status","select_slot","swap_slots","set_offset","reset_offset","save_offset","set_source","assign_track"],"default":"status"},"motion_key":{"type":"string"},"actor_instance_id":{"type":"integer"},"slot_index":{"type":"integer"},"from_slot":{"type":"integer"},"to_slot":{"type":"integer"},"source_slot_index":{"type":"integer"},"offset":{"type":["array","object"]},"x":{"type":"number"},"y":{"type":"number"},"z":{"type":"number"},"yaw_degrees":{"type":"number"}}})",
					GAKU_AUTOTOOLS_THREAD_ANY,
					0u,
					&InvokeMotionFormation,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"motion.experiment",
					"Read or update live experiment settings and the selected actor's mouth weight in memory.",
					R"({"type":"object","properties":{"before_quartz_experiment":{"type":"boolean"},"secondary_physics_backend":{"type":["integer","string"]},"preserve_animator":{"type":"boolean"},"miku_mouth_fit":{"type":["boolean","integer","null"]},"mouth_weight":{"type":"number","minimum":0,"maximum":2},"waist_support":{"type":"boolean"}}})",
					GAKU_AUTOTOOLS_THREAD_ANY,
					0u,
					&InvokeMotionExperiment,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"motion.camera",
					"Read or update GakuMotion camera preset, follow target, slot, FOV, VMD range scale, studio focus, and offset.",
					R"({"type":"object","properties":{"preset":{"type":"string","enum":["game","vmd","follow","look_at"]},"follow_target":{"type":"string","enum":["hips","chest","head"]},"slot_index":{"type":"integer","minimum":-1},"fov":{"type":"number","minimum":1,"maximum":179},"vmd_range_scale":{"type":"number","minimum":0.3,"maximum":1},"studio_focus_mode":{"type":"string","enum":["native","eyes","head","fixed_distance"]},"studio_focus_distance":{"type":"number","minimum":0.1,"maximum":50},"offset":{"type":["array","object"]},"save":{"type":"boolean","default":false}}})",
					GAKU_AUTOTOOLS_THREAD_ANY,
					0u,
					&InvokeMotionCamera,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"motion.stage",
					"Read or update GakuMotion stage backdrop, solid color, lighting effects, custom node control, and load replacement.",
					R"({"type":"object","properties":{"backdrop":{"type":"string","enum":["native","solid_color"]},"color_preset":{"type":"string","enum":["green","blue","black","white","gray"]},"color_rgb":{"type":"array","items":{"type":"number","minimum":0,"maximum":1},"minItems":3,"maxItems":3},"lighting_effects":{"type":"boolean"},"custom_node_control":{"type":"boolean"},"load_replacement":{"type":"string"}}})",
					GAKU_AUTOTOOLS_THREAD_ANY,
					0u,
					&InvokeMotionStage,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"motion.facial",
					"Read, update, reset, or save facial expression weights for the selected or specified slot.",
					R"({"type":"object","properties":{"slot_index":{"type":"integer","minimum":-1},"overall":{"type":"number","minimum":0,"maximum":2},"brow":{"type":"number","minimum":0,"maximum":2},"eye":{"type":"number","minimum":0,"maximum":2},"mouth":{"type":"number","minimum":0,"maximum":2},"reset":{"type":"boolean","default":false},"save":{"type":"boolean","default":false}}})",
					GAKU_AUTOTOOLS_THREAD_ANY,
					0u,
					&InvokeMotionFacial,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"motion.bone",
					"List, set, reset, reload, save, or toggle master switch for humanoid bone rotation overrides.",
					R"({"type":"object","properties":{"action":{"type":"string","enum":["list","set","reset","reset_all","set_master","reload","save_motion","save_global"],"default":"list"},"humanoid_id":{"type":"integer"},"bone":{"type":"string"},"pitch":{"type":"number"},"yaw":{"type":"number"},"roll":{"type":"number"},"space_world":{"type":"boolean","default":false},"enabled":{"type":"boolean","default":true},"symmetrical":{"type":"boolean","default":false}}})",
					GAKU_AUTOTOOLS_THREAD_ANY,
					0u,
					&InvokeMotionBone,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"motion.gaze",
					"Read or update GakuMotion gaze mode, desktop look-at, and eye/head/body tracking weights.",
					R"({"type":"object","properties":{"mode":{"type":"string","enum":["auto","force_off","desktop_on"]},"desktop_look_at":{"type":"boolean"},"eye_weight":{"type":"number","minimum":0,"maximum":1},"head_weight":{"type":"number","minimum":0,"maximum":1},"body_weight":{"type":"number","minimum":0,"maximum":1}}})",
					GAKU_AUTOTOOLS_THREAD_ANY,
					0u,
					&InvokeMotionGaze,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"motion.studio",
					"Read, configure, or reset studio custom 3-point lighting and background video projection.",
					R"({"type":"object","properties":{"action":{"type":"string","enum":["status","set_lighting","set_video","reset"],"default":"status"},"lighting":{"type":"object"},"video":{"type":"object"}}})",
					GAKU_AUTOTOOLS_THREAD_ANY,
					0u,
					&InvokeMotionStudio,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"diag.physics",
					"Read live GakuMotion physics diagnostics across solo or all formation slots.",
					R"({"type":"object","properties":{"slot_index":{"type":"integer"}}})",
					GAKU_AUTOTOOLS_THREAD_MAIN,
					0u,
					&InvokeDiagPhysics,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"diag.aux",
					"Arm an auxiliary pose sample for the next actor tick or read the sampled transforms.",
					R"({"type":"object","properties":{"action":{"type":"string","enum":["arm","read"],"default":"read"},"slot_index":{"type":"integer","minimum":0,"maximum":2147483647,"description":"Actor slot for arm only."},"filter":{"type":"string","maxLength":64,"description":"Case-sensitive bone name substring for arm only, up to 64 UTF-8 bytes."},"wrist_mesh":{"type":"object","properties":{"side":{"type":"string","enum":["left","right"]},"renderer":{"type":"string","maxLength":128},"mesh":{"type":"string","maxLength":128},"vertex_count":{"type":"integer","minimum":1,"maximum":80000},"surface_probe":{"type":"boolean","default":false})"
					R"(,"indices":{"type":"array","items":{"type":"integer","minimum":0},"maxItems":128}},"required":["side"],"additionalProperties":false}},"additionalProperties":false})",
					GAKU_AUTOTOOLS_THREAD_MAIN,
					0u,
					&InvokeDiagAux,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"diag.face",
					"Read filtered GakuMotion facial channel diagnostics on the active or selected actor.",
					R"({"type":"object","properties":{"only_active":{"type":"boolean","default":true},"only_diff":{"type":"boolean","default":false},"eps":{"type":"number","default":0.0001},"filter":{"type":"string","default":""},"limit":{"type":"integer","default":64},"slot_index":{"type":"integer"}}})",
					GAKU_AUTOTOOLS_THREAD_MAIN,
					0u,
					&InvokeDiagFace,
					this
				},
				{
					GAKU_AUTOTOOLS_REGISTRY_VERSION,
					sizeof(GakuAutoToolsToolDescV1),
					kOwnerPluginId,
					"diag.burst",
					"Read live GakuBurstBridge / multi-burst physics bridge summary and optional trace dump.",
					R"({"type":"object","properties":{"dump_trace":{"type":"boolean","default":false}}})",
					GAKU_AUTOTOOLS_THREAD_MAIN,
					0u,
					&InvokeDiagBurst,
					this
				}
			};

			for (const auto& desc : tools)
			{
				const GakuStatus regSt = reg.registerTool(reg.context, &desc);
				if (regSt != GAKU_OK)
				{
					reg.unregisterOwner(reg.context, kOwnerPluginId);
					if (hooks_.logWarn)
					{
						char msg[192]{};
						std::snprintf(msg, sizeof(msg),
							"[GakuMotion][AutoTools] Failed to register tool '%s' (status=%d)", desc.name, regSt);
						hooks_.logWarn(msg);
					}
					return false;
				}
			}

			WarmDomainServices();
			registry_ = reg;
			connected_.store(true, std::memory_order_release);
			if (hooks_.logInfo)
			{
				hooks_.logInfo("[GakuMotion][AutoTools] Registered 17 tools via gakuautotools.registry/v1");
			}
			return true;
		}

		// ---- Tool Handlers -------------------------------------------------

		std::string HandleMotionStatus(const jsonlite::Value&)
		{
			control::v1::Api cv1{};
			control::v1::State st{};
			control::v1::Error stErr = control::v1::Error::Unavailable;
			control::v1::CameraState camSt{};
			bool hasCamState = false;
			if (EnsureControlV1(cv1))
			{
				st.apiVersion = control::v1::Version;
				st.structSize = sizeof(st);
				stErr = cv1.getState(sizeof(st), &st);
				if (stErr == control::v1::Error::Ok && cv1.getCamera)
				{
					camSt.apiVersion = control::v1::Version;
					camSt.structSize = sizeof(camSt);
					hasCamState = (cv1.getCamera(sizeof(camSt), &camSt) == control::v1::Error::Ok);
				}
			}

			GakuMotionActorSnapshot actorSnap{};
			actorSnap.abiVersion = GAKU_MOTION_ACTOR_VERSION;
			actorSnap.structSize = sizeof(actorSnap);
			GakuMotionActorService actorSvc{};
			const bool hasActor = EnsureActor(actorSvc) &&
				(actorSvc.getSelected(sizeof(actorSnap), &actorSnap) == GAKU_OK);

			GakuMotionClockSnapshotV1 clockSnap{};
			clockSnap.abiVersion = GAKU_MOTION_CLOCK_VERSION;
			clockSnap.structSize = sizeof(clockSnap);
			GakuMotionClockServiceV1 clockSvc{};
			const bool hasClock = EnsureClock(clockSvc) &&
				(clockSvc.getSnapshot(clockSvc.context, &clockSnap) == GAKU_OK);

			GakuMotionCameraSampleV1 camSample{};
			camSample.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			camSample.structSize = sizeof(camSample);
			if (st.cameraAvailable != 0 && st.protectedContext == 0)
			{
				GakuMotionDiagnosticsServiceV1 diagSvc{};
				if (EnsureDiagnostics(diagSvc) && diagSvc.readCameraSample)
				{
					(void)diagSvc.readCameraSample(diagSvc.context, &camSample);
				}
			}

			const bool hasControl = (stErr == control::v1::Error::Ok);
			const bool ready = hasControl && (st.available != 0);
			const bool cameraAvailable = hasCamState ? (camSt.available != 0) : (st.cameraAvailable != 0);
			const bool cameraEnabled = hasCamState ? (camSt.config.enabled != 0) : false;
			const bool cameraOwned = hasCamState ? (camSt.owned != 0) : (st.cameraOwned != 0);
			const bool cameraRestorePending = hasCamState ? (camSt.restorePending != 0) : (st.cameraRestorePending != 0);
			const bool hasOutput = camSample.hasOutput != 0;
			const bool hasProjection = hasOutput && (camSample.hasProjection != 0);
			const bool hasFocus = hasOutput && (camSample.hasFocus != 0);

			return std::string("{\"ok\":true,\"available\":") + JBool(hasControl) +
				",\"ready\":" + JBool(ready) +
				",\"protectedContext\":" + JBool(st.protectedContext != 0) +
				",\"captureSuspended\":" + JBool(st.captureSuspended != 0) +
				",\"formationActive\":" + JBool(st.formationActive != 0) +
				",\"playback\":" + JUInt(st.playback) +
				",\"time\":" + JNum(st.time) +
				",\"duration\":" + JNum(st.duration) +
				",\"speed\":" + JNum(st.speed) +
				",\"motionCount\":" + JUInt(st.motionCount) +
				",\"loadedMotionKey\":" + JStr(st.loadedMotionKey) +
				",\"camera\":{\"available\":" + JBool(cameraAvailable) +
				",\"enabled\":" + JBool(cameraEnabled) +
				",\"owned\":" + JBool(cameraOwned) +
				",\"restorePending\":" + JBool(cameraRestorePending) +
				",\"output\":" + (hasOutput ? std::string("{\"position\":[") +
					JNum(camSample.position[0]) + "," + JNum(camSample.position[1]) + "," + JNum(camSample.position[2]) +
					"],\"fov\":" + JNum(camSample.fov) + ",\"orthographic\":" + JBool(camSample.orthographic != 0) + "}" : "null") +
				",\"projection\":" + (hasProjection ? std::string("{\"physical\":") + JBool(camSample.physical != 0) +
					",\"focalLengthMm\":" + JNum(camSample.focalLengthMm) + ",\"sensorSizeMm\":[" +
					JNum(camSample.sensorWidthMm) + "," + JNum(camSample.sensorHeightMm) +
					"],\"gateFittedFov\":" + JNum(camSample.gateFittedFov) + ",\"matrixFov\":" +
					(camSample.projectionFov > 0 ? JNum(camSample.projectionFov) : "null") + "}" : "null") +
				",\"focus\":" + (hasFocus ? std::string("{\"locked\":") + JBool(camSample.focusLocked != 0) +
					",\"overrideState\":" + JBool(camSample.focusOverrideState != 0) + ",\"targetDepth\":" +
					(camSample.targetDepth > 0 ? JNum(camSample.targetDepth) : "null") + ",\"profileDepth\":" + JNum(camSample.profileDepth) +
					",\"aperture\":" + (camSample.aperture > 0 ? JNum(camSample.aperture) : "null") + "}" : "null") + "}" +
				",\"actor\":{\"available\":" + JBool(hasActor) +
				",\"actorToken\":" + JUInt(actorSnap.actorToken) +
				",\"character\":" + JStr(actorSnap.character) +
				",\"displayName\":" + JStr(actorSnap.displayName) +
				",\"faceName\":" + JStr(actorSnap.faceName) + "}" +
				",\"clock\":{\"available\":" + JBool(hasClock) +
				",\"playbackState\":" + JUInt(clockSnap.playbackState) +
				",\"currentTimeSeconds\":" + JNum(clockSnap.currentTimeSeconds) +
				",\"timelineDurationSeconds\":" + JNum(clockSnap.timelineDurationSeconds) +
				",\"playbackSpeed\":" + JNum(clockSnap.playbackSpeed) +
				",\"trackTitle\":" + JStr(clockSnap.trackTitle) + "}}";
		}

		std::string HandleMotionList(const jsonlite::Value& args)
		{
			std::string filter;
			if (const auto* fltNode = args.Find("filter"))
			{
				if (!fltNode->IsString())
					return MakeErrorJson("filter must be a string", "InvalidArgument");
				filter = fltNode->stringValue;
			}
			bool refresh = false;
			if (const auto* refNode = args.Find("refresh"))
			{
				if (!refNode->IsBool())
					return MakeErrorJson("refresh must be a boolean", "InvalidArgument");
				refresh = refNode->boolValue;
			}

			control::v1::Api cv1{};
			if (!EnsureControlV1(cv1))
			{
				return MakeErrorJson("Control v1 service unavailable", "Unavailable");
			}

			if (refresh)
			{
				control::v1::State pre{};
				pre.apiVersion = control::v1::Version;
				pre.structSize = sizeof(pre);
				const auto preErr = cv1.getState(sizeof(pre), &pre);
				if (preErr != control::v1::Error::Ok)
				{
					return MakeErrorJson(ControlErrorMessage(preErr), ControlErrorName(preErr), "refresh");
				}
				control::v1::Command cmd{};
				cmd.kind = control::v1::CommandKind::RefreshLibrary;
				PopulateControlTokens(cmd, pre);
				control::v1::Result res{};
				const auto refErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (refErr != control::v1::Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(refErr);
					return MakeErrorJson(msg, ControlErrorName(refErr), "refresh");
				}
			}

			control::v1::State st{};
			std::vector<control::v1::TrackInfo> tracks;
			for (int attempt = 0; attempt < 2; ++attempt)
			{
				st = {};
				st.apiVersion = control::v1::Version;
				st.structSize = sizeof(st);
				const auto stErr = cv1.getState(sizeof(st), &st);
				if (stErr != control::v1::Error::Ok)
				{
					return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr));
				}

				tracks.clear();
				tracks.reserve(st.motionCount);
				if (!cv1.getTrack) break;

				bool stale = false;
				for (uint32_t i = 0; i < st.motionCount; ++i)
				{
					control::v1::TrackInfo info{};
					info.apiVersion = control::v1::Version;
					info.structSize = sizeof(info);
					const auto trErr = cv1.getTrack(st.libraryRevision, i, sizeof(info), &info);
					if (trErr == control::v1::Error::StaleMotion)
					{
						stale = true;
						break;
					}
					if (trErr == control::v1::Error::Ok)
					{
						tracks.push_back(info);
					}
				}
				if (!stale) break;
			}

			std::vector<const control::v1::TrackInfo*> filtered;
			filtered.reserve(tracks.size());
			for (const auto& entry : tracks)
			{
				if (filter.empty() ||
					ContainsIgnoreCase(entry.key, filter) ||
					ContainsIgnoreCase(entry.title, filter))
				{
					filtered.push_back(&entry);
				}
			}

			std::string motionsArr = "[";
			std::string detailsArr = "[";
			for (size_t i = 0; i < filtered.size(); ++i)
			{
				const auto& entry = *filtered[i];
				if (i)
				{
					motionsArr += ",";
					detailsArr += ",";
				}
				motionsArr += JStr(entry.key);
				const int slotCount = (std::max)(1, static_cast<int>(entry.positionCount));
				detailsArr += "{\"key\":" + JStr(entry.key) +
					",\"title\":" + JStr(entry.title) +
					",\"subtitle\":" + JStr(entry.subtitle) +
					",\"duration\":" + JNum(entry.durationSeconds) +
					",\"durationSeconds\":" + JNum(entry.durationSeconds) +
					",\"totalFrames\":" + JUInt(entry.totalFrames) +
					",\"fps\":" + JNum(entry.fps) +
					",\"isGroup\":" + JBool(entry.isGroup != 0) +
					",\"slotCount\":" + JNum(slotCount) +
					",\"hasAudio\":" + JBool(entry.hasAudio != 0) +
					",\"hasCamera\":" + JBool(entry.hasCamera != 0) +
					",\"hasFacial\":" + JBool(entry.hasFacial != 0) + "}";
			}
			motionsArr += "]";
			detailsArr += "]";

			const uint32_t reportedCount = filter.empty()
				? st.motionCount
				: static_cast<uint32_t>(filtered.size());

			return "{\"ok\":true,\"available\":" + JBool(st.available != 0) +
				",\"libraryRevision\":" + JUInt(st.libraryRevision) +
				",\"motionCount\":" + JUInt(reportedCount) +
				",\"totalMotionCount\":" + JUInt(st.motionCount) +
				",\"refreshed\":" + JBool(refresh) +
				",\"loadedMotionKey\":" + JStr(st.loadedMotionKey) +
				",\"motions\":" + motionsArr +
				",\"details\":" + detailsArr + "}";
		}

		std::string HandleMotionLoad(const jsonlite::Value& args)
		{
			const auto* keyNode = FindAlias(args, "motion_key", "motionKey");
			if (!keyNode || !keyNode->IsString() || keyNode->stringValue.empty())
			{
				return MakeErrorJson("motion_key is required", "InvalidArgument", "load");
			}
			const std::string& motionKey = keyNode->stringValue;
			if (motionKey.size() >= control::v1::KeyCapacity)
			{
				return MakeErrorJson("motion_key exceeds KeyCapacity", "InvalidArgument", "load");
			}

			bool autoplay = false;
			if (const auto* ap = args.Find("autoplay"))
			{
				if (!ap->IsBool())
					return MakeErrorJson("autoplay must be a boolean", "InvalidArgument", "load");
				autoplay = ap->boolValue;
			}
			if (const auto* modeNode = args.Find("mode"))
			{
				if (!modeNode->IsString())
					return MakeErrorJson("mode must be 'preview' or 'play'", "InvalidArgument", "load");
				if (modeNode->stringValue == "play") autoplay = true;
				else if (modeNode->stringValue == "preview") autoplay = false;
				else return MakeErrorJson("mode must be 'preview' or 'play'", "InvalidArgument", "load");
			}

			control::v1::Api cv1{};
			if (!EnsureControlV1(cv1))
			{
				return MakeErrorJson("Control v1 service unavailable", "Unavailable", "load");
			}

			control::v1::State st{};
			st.apiVersion = control::v1::Version;
			st.structSize = sizeof(st);
			const auto stErr = cv1.getState(sizeof(st), &st);
			if (stErr != control::v1::Error::Ok)
			{
				return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr), "load");
			}

			control::v1::Command cmd{};
			cmd.kind = control::v1::CommandKind::Load;
			PopulateControlTokens(cmd, st);
			cmd.flags = autoplay ? control::v1::CommandFlag_Autoplay : control::v1::CommandFlag_None;
			std::snprintf(cmd.load.motionKey, sizeof(cmd.load.motionKey), "%s", motionKey.c_str());

			control::v1::Result res{};
			const auto resErr = SubmitControlV1AndWait(cv1, cmd, res);
			if (resErr != control::v1::Error::Ok)
			{
				const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
				return MakeErrorJson(msg, ControlErrorName(resErr), "load");
			}

			control::v1::State post{};
			post.apiVersion = control::v1::Version;
			post.structSize = sizeof(post);
			if (cv1.getState(sizeof(post), &post) != control::v1::Error::Ok)
			{
				post = st;
			}

			return "{\"ok\":true,\"action\":\"load\",\"status\":\"Ok\""
				",\"motionKey\":" + JStr(motionKey) +
				",\"loadedMotionKey\":" + JStr(post.loadedMotionKey) +
				",\"autoplay\":" + JBool(autoplay) +
				",\"mode\":" + JStr(autoplay ? "play" : "preview") +
				",\"formationActive\":" + JBool(post.formationActive != 0) +
				",\"playback\":" + JUInt(post.playback) +
				",\"duration\":" + JNum(post.duration) +
				",\"libraryRevision\":" + JUInt(post.libraryRevision) +
				",\"motionGeneration\":" + JUInt(post.motionGeneration) + "}";
		}

		std::string HandleMotionTransport(const jsonlite::Value& args)
		{
			const auto* actNode = args.Find("action");
			if (!actNode || !actNode->IsString() || actNode->stringValue.empty())
				return MakeErrorJson("action is required", "InvalidArgument");
			const std::string& action = actNode->stringValue;

			using namespace control::v1;
			CommandKind kind{};
			if (action == "play") kind = CommandKind::Play;
			else if (action == "pause") kind = CommandKind::Pause;
			else if (action == "stop") kind = CommandKind::Stop;
			else if (action == "seek") kind = CommandKind::Seek;
			else if (action == "seek_frame") kind = CommandKind::SeekFrame;
			else if (action == "step_frame") kind = CommandKind::StepFrame;
			else if (action == "reload") kind = CommandKind::Reload;
			else if (action == "cycle") kind = CommandKind::Cycle;
			else if (action == "speed") kind = CommandKind::Speed;
			else if (action == "play_mode") kind = CommandKind::SetPlayMode;
			else if (action == "volume") kind = CommandKind::SetVolume;
			else if (action == "offset") kind = CommandKind::Offset;
			else if (action == "camera") kind = CommandKind::SetCamera;
			else if (action == "scene") kind = CommandKind::ApplyStagePreset;
			else return MakeErrorJson("Unknown motion transport action: " + action, "InvalidArgument", action);

			Api cv1{};
			if (!EnsureControlV1(cv1))
				return MakeErrorJson("Control v1 service unavailable", "Unavailable", action);

			State st{};
			st.apiVersion = Version;
			st.structSize = sizeof(st);
			const Error stErr = cv1.getState(sizeof(st), &st);
			if (stErr != Error::Ok)
				return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr), action);

			Command cmd{};
			cmd.kind = kind;
			PopulateControlTokens(cmd, st);

			if (kind == CommandKind::Seek || kind == CommandKind::Speed)
			{
				double val = 0.0;
				if (!IsFiniteNumber(args.Find("value"), val))
					return MakeErrorJson("value must be a finite number", "InvalidArgument", action);
				cmd.transport.value = static_cast<float>(val);
			}
			else if (kind == CommandKind::SeekFrame)
			{
				int64_t frame = -1;
				if (!IsFiniteInt(FindAlias(args, "frame", "value"), frame) || frame < 0)
					return MakeErrorJson("frame must be a non-negative integer", "InvalidArgument", action);
				cmd.transport.frame = frame;
			}
			else if (kind == CommandKind::StepFrame)
			{
				int64_t delta = 0;
				if (!IsFiniteInt(FindAlias(args, "delta", "value"), delta) || (delta != -1 && delta != 1))
					return MakeErrorJson("delta must be -1 or 1", "InvalidArgument", action);
				cmd.transport.delta = static_cast<int32_t>(delta);
			}
			else if (kind == CommandKind::Cycle)
			{
				int64_t delta = 0;
				if (!IsFiniteInt(FindAlias(args, "delta", "value"), delta) ||
					delta == 0 || delta < -100 || delta > 100)
					return MakeErrorJson("delta must be a non-zero integer in [-100, 100]", "InvalidArgument", action);
				cmd.transport.delta = static_cast<int32_t>(delta);
			}
			else if (kind == CommandKind::SetPlayMode)
			{
				const auto* pmNode = FindAlias(args, "mode", "value");
				if (!pmNode) pmNode = args.Find("play_mode");
				if (!pmNode)
					return MakeErrorJson("mode or value is required for play_mode", "InvalidArgument", action);
				if (pmNode->IsString())
				{
					if (pmNode->stringValue == "once") cmd.transport.playMode = static_cast<uint32_t>(PlayMode::Once);
					else if (pmNode->stringValue == "single_loop") cmd.transport.playMode = static_cast<uint32_t>(PlayMode::SingleLoop);
					else if (pmNode->stringValue == "list_loop") cmd.transport.playMode = static_cast<uint32_t>(PlayMode::ListLoop);
					else if (pmNode->stringValue == "shuffle") cmd.transport.playMode = static_cast<uint32_t>(PlayMode::Shuffle);
					else return MakeErrorJson("mode must be once, single_loop, list_loop, or shuffle", "InvalidArgument", action);
				}
				else
				{
					int64_t iv = -1;
					if (!IsFiniteInt(pmNode, iv) || iv < 0 || iv > 3)
						return MakeErrorJson("play_mode must be 0..3 or once/single_loop/list_loop/shuffle", "InvalidArgument", action);
					cmd.transport.playMode = static_cast<uint32_t>(iv);
				}
			}
			else if (kind == CommandKind::SetVolume)
			{
				double val = 0.0;
				if (!IsFiniteNumber(args.Find("value"), val) || val < 0.0 || val > 1.0)
					return MakeErrorJson("value must be a number in [0, 1]", "InvalidArgument", action);
				bool save = false;
				if (const auto* sv = args.Find("save"))
				{
					if (!sv->IsBool())
						return MakeErrorJson("save must be a boolean", "InvalidArgument", action);
					save = sv->boolValue;
				}
				cmd.transport.value = static_cast<float>(val);
				cmd.flags = save ? CommandFlag_Save : CommandFlag_None;
			}
			else if (kind == CommandKind::Offset)
			{
				std::string vecErr;
				if (!ParseVec3Value(args.Find("offset"), cmd.offset, "offset", vecErr))
					return MakeErrorJson(vecErr, "InvalidArgument", action);
			}
			else if (kind == CommandKind::ApplyStagePreset)
			{
				int64_t sceneIdx = -1;
				if (!IsFiniteInt(args.Find("scene"), sceneIdx) || sceneIdx < 0 ||
					sceneIdx > (std::numeric_limits<int32_t>::max)())
					return MakeErrorJson("scene must be a non-negative integer", "InvalidArgument", action);
				cmd.stage.presetIndex = static_cast<int32_t>(sceneIdx);
			}
			else if (kind == CommandKind::SetCamera)
			{
				const auto* cam = args.Find("camera");
				if (!cam || !cam->IsObject())
					return MakeErrorJson("camera object is required", "InvalidArgument", action);

				if (cv1.getCamera)
				{
					CameraState camSt{};
					camSt.apiVersion = Version;
					camSt.structSize = sizeof(camSt);
					if (cv1.getCamera(sizeof(camSt), &camSt) == Error::Ok)
					{
						cmd.camera = camSt.config;
					}
				}

				uint64_t mask = 0;
				if (const auto* en = cam->Find("enabled"))
				{
					int64_t iv = 0;
					if (en->IsBool()) cmd.camera.enabled = en->boolValue ? 1u : 0u;
					else if (IsFiniteInt(en, iv)) cmd.camera.enabled = iv != 0 ? 1u : 0u;
					else return MakeErrorJson("camera.enabled must be boolean", "InvalidArgument", action);
					mask |= CameraField_Enabled;
				}
				if (const auto* m = cam->Find("mode"))
				{
					int64_t iv = 0;
					if (!IsFiniteInt(m, iv) || iv < 0)
						return MakeErrorJson("camera.mode must be a non-negative integer", "InvalidArgument", action);
					cmd.camera.mode = static_cast<uint32_t>(iv);
					mask |= CameraField_Mode;
				}
				if (const auto* fb = FindAlias(*cam, "followBehavior", "follow_behavior"))
				{
					int64_t iv = 0;
					if (!IsFiniteInt(fb, iv) || iv < 0)
						return MakeErrorJson("camera.followBehavior must be a non-negative integer", "InvalidArgument", action);
					cmd.camera.followBehavior = static_cast<uint32_t>(iv);
					mask |= CameraField_FollowBehavior;
				}
				if (const auto* ft = FindAlias(*cam, "followTarget", "follow_target"))
				{
					int64_t iv = 0;
					if (!IsFiniteInt(ft, iv) || iv < 0)
						return MakeErrorJson("camera.followTarget must be a non-negative integer", "InvalidArgument", action);
					cmd.camera.followTarget = static_cast<uint32_t>(iv);
					mask |= CameraField_FollowTarget;
				}
				const auto* rate = FindAlias(*cam, "rateXYZ", "rate_xyz");
				if (!rate) rate = FindAlias(*cam, "followRate", "follow_rate");
				if (rate)
				{
					std::string rateErr;
					if (!ParseVec3Value(rate, cmd.camera.followRate, "camera rate", rateErr))
						return MakeErrorJson(rateErr, "InvalidArgument", action);
					mask |= CameraField_FollowRate;
				}
				cmd.fieldMask = mask;
			}

			Result res{};
			const Error execErr = SubmitControlV1AndWait(cv1, cmd, res);

			State post{};
			post.apiVersion = Version;
			post.structSize = sizeof(post);
			if (cv1.getState(sizeof(post), &post) != Error::Ok)
			{
				post = st;
			}

			const char* msg = res.message[0] ? res.message : ControlErrorMessage(execErr);
			return std::string("{\"ok\":") + JBool(execErr == Error::Ok) +
				",\"action\":" + JStr(action) +
				",\"status\":" + JStr(ControlErrorName(execErr)) +
				",\"message\":" + JStr(msg) +
				",\"playback\":" + JUInt(post.playback) +
				",\"time\":" + JNum(post.time) +
				",\"duration\":" + JNum(post.duration) +
				",\"speed\":" + JNum(post.speed) +
				",\"playMode\":" + JUInt(post.playMode) +
				",\"musicVolume\":" + JNum(post.musicVolume) + "}";
		}

		std::string HandleMotionSceneNodes(const jsonlite::Value& args)
		{
			using namespace scene_nodes::v1;
			std::string action = "list";
			if (const auto* actNode = args.Find("action"))
			{
				if (!actNode->IsString() || actNode->stringValue.empty())
					return MakeErrorJson("action must be a non-empty string", "InvalidArgument");
				action = actNode->stringValue;
			}

			Api sn{};
			if (!EnsureSceneNodes(sn))
			{
				return MakeErrorJson("Scene nodes service unavailable", "Unavailable", action);
			}

			if (action == "list")
			{
				State st{};
				st.apiVersion = Version;
				st.structSize = sizeof(st);
				const Status s = sn.getState(sizeof(st), &st);
				std::string nodesJson = "[";
				for (uint32_t i = 0; i < st.count; ++i)
				{
					Node n{};
					n.apiVersion = Version;
					n.structSize = sizeof(n);
					if (sn.getNode(st.catalogRevision, i, sizeof(n), &n) == Status::Ok)
					{
						if (nodesJson.size() > 1) nodesJson += ",";
						nodesJson += "{\"handle\":" + JUInt(n.handle) +
							",\"ordinal\":" + JUInt(n.ordinal) +
							",\"active\":" + JBool(n.active != 0) +
							",\"name\":" + JStr(n.name) + "}";
					}
				}
				nodesJson += "]";
				return std::string("{\"ok\":") + JBool(s == Status::Ok && st.available != 0) +
					",\"available\":" + JBool(st.available != 0) +
					",\"ready\":" + JBool(st.ready != 0) +
					",\"count\":" + JUInt(st.count) +
					",\"owned\":" + JBool(st.owned != 0) +
					",\"restorePending\":" + JBool(st.restorePending != 0) +
					",\"catalogRevision\":" + JUInt(st.catalogRevision) +
					",\"status\":" + JStr(SceneStatusName(st.status)) +
					",\"message\":" + JStr(st.message) +
					",\"nodes\":" + nodesJson + "}";
			}

			if (action == "release")
			{
				std::lock_guard<std::mutex> leaseLock(leaseMutex_);
				if (sceneNodesLease_ != 0)
				{
					const Status rel = sn.release(sceneNodesLease_);
					if (rel == Status::Ok || rel == Status::StaleCatalog)
					{
						sceneNodesLease_ = 0;
						sceneNodesRevision_ = 0;
					}
					return std::string("{\"ok\":") + JBool(rel == Status::Ok) +
						",\"action\":\"release\"" +
						",\"status\":" + JStr(SceneStatusName(rel)) + "}";
				}
				return "{\"ok\":true,\"action\":\"release\",\"status\":\"Ok\"}";
			}

			if (action != "apply")
			{
				return MakeErrorJson("Unknown scene_nodes action: " + action, "InvalidArgument", action);
			}

			struct NodeUpdate
			{
				std::string name;
				bool hasHandle{false};
				uint64_t handle{0};
				bool active{true};
			};
			std::vector<NodeUpdate> updates;
			if (const auto* arr = args.Find("updates"))
			{
				if (!arr->IsArray())
					return MakeErrorJson("updates must be an array", "InvalidArgument", "apply");
				for (const auto& item : arr->arrayItems)
				{
					if (!item.IsObject())
						return MakeErrorJson("each update must be an object", "InvalidArgument", "apply");
					NodeUpdate u;
					if (const auto* nm = item.Find("name"))
					{
						if (!nm->IsString())
							return MakeErrorJson("update.name must be a string", "InvalidArgument", "apply");
						u.name = nm->stringValue;
					}
					if (const auto* h = item.Find("handle"))
					{
						int64_t hv = 0;
						if (!IsFiniteInt(h, hv) || hv <= 0)
							return MakeErrorJson("update.handle must be a positive integer", "InvalidArgument", "apply");
						u.hasHandle = true;
						u.handle = static_cast<uint64_t>(hv);
					}
					if (const auto* act = item.Find("active"))
					{
						if (!act->IsBool())
							return MakeErrorJson("update.active must be a boolean", "InvalidArgument", "apply");
						u.active = act->boolValue;
					}
					if (!u.name.empty() || u.hasHandle) updates.push_back(std::move(u));
				}
			}

			std::lock_guard<std::mutex> leaseLock(leaseMutex_);
			State st{};
			st.apiVersion = Version;
			st.structSize = sizeof(st);
			if (sn.getState(sizeof(st), &st) != Status::Ok || !st.available || !st.ready)
			{
				return MakeErrorJson("Scene nodes not ready", SceneStatusName(st.status), "apply");
			}

			if (sceneNodesLease_ != 0 && sceneNodesRevision_ != st.catalogRevision)
			{
				sn.release(sceneNodesLease_);
				sceneNodesLease_ = 0;
				sceneNodesRevision_ = 0;
			}

			std::vector<Node> catalog;
			catalog.reserve(st.count);
			for (uint32_t i = 0; i < st.count; ++i)
			{
				Node n{};
				n.apiVersion = Version;
				n.structSize = sizeof(n);
				if (sn.getNode(st.catalogRevision, i, sizeof(n), &n) == Status::Ok)
					catalog.push_back(n);
			}

			if (sceneNodesLease_ == 0)
			{
				uint64_t lease = 0;
				const Status acq = sn.acquire(st.catalogRevision, &lease);
				if (acq != Status::Ok || lease == 0)
				{
					return MakeErrorJson(std::string("scene-nodes acquire failed: ") + SceneStatusName(acq),
					                     SceneStatusName(acq), "apply");
				}
				sceneNodesLease_ = lease;
				sceneNodesRevision_ = st.catalogRevision;
			}

			std::vector<Visibility> vis;
			vis.reserve(catalog.size());
			for (const auto& n : catalog)
			{
				uint32_t activeVal = n.active;
				for (const auto& u : updates)
				{
					if ((!u.name.empty() && u.name == n.name) ||
						(u.hasHandle && u.handle == n.handle) ||
						(!u.name.empty() && u.name == std::to_string(n.handle)))
					{
						activeVal = u.active ? 1u : 0u;
					}
				}
				vis.push_back(Visibility{n.handle, activeVal, 0u});
			}

			const Status app = sn.apply(sceneNodesLease_, st.catalogRevision,
			                            static_cast<uint32_t>(vis.size()), vis.data());
			if (app == Status::StaleCatalog)
			{
				sn.release(sceneNodesLease_);
				sceneNodesLease_ = 0;
				sceneNodesRevision_ = 0;
			}

			return std::string("{\"ok\":") + JBool(app == Status::Ok) +
				",\"action\":\"apply\"" +
				",\"status\":" + JStr(SceneStatusName(app)) +
				",\"appliedCount\":" + JUInt(vis.size()) +
				",\"catalogRevision\":" + JUInt(st.catalogRevision) +
				",\"lease\":" + JUInt(sceneNodesLease_) + "}";
		}

		std::string HandleMotionFormation(const jsonlite::Value& args)
		{
			std::string action = "status";
			if (const auto* actNode = args.Find("action"))
			{
				if (!actNode->IsString() || actNode->stringValue.empty())
					return MakeErrorJson("action must be a non-empty string", "InvalidArgument");
				action = actNode->stringValue;
			}

			using namespace control::v1;
			Api cv1{};
			if (!EnsureControlV1(cv1) || !cv1.getFormation || !cv1.getFormationSlot)
			{
				return MakeErrorJson("Control v1 formation service unavailable", "Unavailable", action);
			}

			State st{};
			st.apiVersion = Version;
			st.structSize = sizeof(st);
			const Error stErr = cv1.getState(sizeof(st), &st);
			if (stErr != Error::Ok)
			{
				return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr), action);
			}

			FormationState fm{};
			fm.apiVersion = Version;
			fm.structSize = sizeof(fm);
			const Error fmErr = cv1.getFormation(sizeof(fm), &fm);
			if (fmErr != Error::Ok)
			{
				return MakeErrorJson(ControlErrorMessage(fmErr), ControlErrorName(fmErr), action);
			}

			if (action == "assign_track")
			{
				int64_t index = 0, actor = 0;
				const auto* key = args.Find("motion_key");
				if (!IsFiniteInt(args.Find("slot_index"), index) || index <= 0 || index >= fm.slotCount ||
					!IsFiniteInt(args.Find("actor_instance_id"), actor) || !actor ||
					!key || !key->IsString() || key->stringValue.empty() ||
					key->stringValue.size() >= KeyCapacity || key->stringValue.find('\0') != std::string::npos)
					return MakeErrorJson("Provide secondary slot_index, actor_instance_id and motion_key", "InvalidArgument", action);
				FormationSlot slot{};
				if (cv1.getFormationSlot(fm.revision, static_cast<uint32_t>(index), sizeof(slot), &slot) != Error::Ok ||
					!slot.occupied || slot.actorInstanceId != actor)
					return MakeErrorJson("Formation actor changed", "StaleMotion", action);
				Command cmd{};
				PopulateControlTokens(cmd, st);
				cmd.kind = CommandKind::FormationAssignTrack;
				cmd.libraryRevision = st.libraryRevision;
				cmd.formationRevision = fm.revision;
				cmd.actorEpoch = fm.actorEpoch;
				cmd.formation.slotIndex = static_cast<int32_t>(index);
				std::snprintf(cmd.load.motionKey, sizeof(cmd.load.motionKey), "%s", key->stringValue.c_str());
				Result res{};
				const auto err = SubmitControlV1AndWait(cv1, cmd, res);
				if (err != Error::Ok)
					return MakeErrorJson(ControlErrorMessage(err), ControlErrorName(err), action);
			}
			else if (action == "select_slot")
			{
				int64_t slotIdx = -1;
				if (!IsFiniteInt(FindAlias(args, "slot_index", "slotIndex"), slotIdx) ||
					slotIdx < 0 || slotIdx >= fm.slotCount)
				{
					return MakeErrorJson("slot_index is out of range", "InvalidArgument", action);
				}
				Command cmd{};
				cmd.kind = CommandKind::FormationSelectSlot;
				cmd.session = st.session;
				cmd.motionGeneration = st.motionGeneration;
				cmd.formationRevision = fm.revision;
				cmd.actorEpoch = fm.actorEpoch;
				cmd.formation.slotIndex = static_cast<int32_t>(slotIdx);

				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr), action);
				}
			}
			else if (action == "swap_slots")
			{
				const auto* fromNode = FindAlias(args, "from_slot", "fromSlot");
				if (!fromNode) fromNode = args.Find("fromSlotIndex");
				const auto* toNode = FindAlias(args, "to_slot", "toSlot");
				if (!toNode) toNode = args.Find("toSlotIndex");
				int64_t fromIdx = -1, toIdx = -1;
				if (!IsFiniteInt(fromNode, fromIdx) || !IsFiniteInt(toNode, toIdx) ||
					fromIdx < 0 || fromIdx >= fm.slotCount ||
					toIdx < 0 || toIdx >= fm.slotCount ||
					fromIdx == toIdx)
				{
					return MakeErrorJson("from_slot and to_slot must be distinct valid slot indices", "InvalidArgument", action);
				}
				Command cmd{};
				cmd.kind = CommandKind::FormationSwapSlots;
				cmd.session = st.session;
				cmd.motionGeneration = st.motionGeneration;
				cmd.formationRevision = fm.revision;
				cmd.actorEpoch = fm.actorEpoch;
				cmd.formation.slotIndex = static_cast<int32_t>(fromIdx);
				cmd.formation.targetSlotIndex = static_cast<int32_t>(toIdx);

				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr), action);
				}
			}
			else if (action == "set_offset")
			{
				int64_t slotIdx = -1;
				if (!IsFiniteInt(FindAlias(args, "slot_index", "slotIndex"), slotIdx) ||
					slotIdx < 0 || slotIdx >= fm.slotCount)
				{
					return MakeErrorJson("slot_index is out of range", "InvalidArgument", action);
				}
				FormationSlot curSlot{};
				curSlot.apiVersion = Version;
				curSlot.structSize = sizeof(curSlot);
				if (cv1.getFormationSlot(fm.revision, static_cast<uint32_t>(slotIdx), sizeof(curSlot), &curSlot) != Error::Ok)
				{
					curSlot.offset = {};
					curSlot.yawDegrees = 0.0f;
				}
				Vec3 nextOffset = curSlot.offset;
				bool hasAny = false;
				if (const auto* offNode = args.Find("offset"))
				{
					std::string vecErr;
					if (!ParseVec3Value(offNode, nextOffset, "offset", vecErr))
						return MakeErrorJson(vecErr, "InvalidArgument", action);
					hasAny = true;
				}
				else
				{
					const auto* xn = args.Find("x");
					const auto* yn = args.Find("y");
					const auto* zn = args.Find("z");
					if (xn || yn || zn)
					{
						double v = 0.0;
						if (xn) { if (!IsFiniteNumber(xn, v)) return MakeErrorJson("x must be a finite number", "InvalidArgument", action); nextOffset.x = static_cast<float>(v); }
						if (yn) { if (!IsFiniteNumber(yn, v)) return MakeErrorJson("y must be a finite number", "InvalidArgument", action); nextOffset.y = static_cast<float>(v); }
						if (zn) { if (!IsFiniteNumber(zn, v)) return MakeErrorJson("z must be a finite number", "InvalidArgument", action); nextOffset.z = static_cast<float>(v); }
						hasAny = true;
					}
				}
				float yaw = curSlot.yawDegrees;
				if (const auto* yawNode = FindAlias(args, "yaw_degrees", "yawDegrees"))
				{
					double yv = 0.0;
					if (!IsFiniteNumber(yawNode, yv) || yv < -360.0 || yv > 360.0)
						return MakeErrorJson("yaw_degrees must be a finite number in [-360, 360]", "InvalidArgument", action);
					yaw = static_cast<float>(yv);
					hasAny = true;
				}
				if (!hasAny)
				{
					return MakeErrorJson("offset (or x/y/z) or yaw_degrees is required for set_offset", "InvalidArgument", action);
				}

				Command cmd{};
				cmd.kind = CommandKind::FormationSetSlotOffset;
				PopulateControlTokens(cmd, st);
				cmd.formationRevision = fm.revision;
				cmd.actorEpoch = fm.actorEpoch;
				cmd.formation.slotIndex = static_cast<int32_t>(slotIdx);
				cmd.formation.offset = nextOffset;
				cmd.formation.yawDegrees = yaw;

				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr), action);
				}
			}
			else if (action == "reset_offset" || action == "save_offset")
			{
				int64_t slotIdx = -1;
				if (!IsFiniteInt(FindAlias(args, "slot_index", "slotIndex"), slotIdx) ||
					slotIdx < 0 || slotIdx >= fm.slotCount)
				{
					return MakeErrorJson("slot_index is out of range", "InvalidArgument", action);
				}
				Command cmd{};
				cmd.kind = (action == "reset_offset")
					? CommandKind::FormationResetSlotOffset
					: CommandKind::FormationSaveSlotOffset;
				PopulateControlTokens(cmd, st);
				cmd.formationRevision = fm.revision;
				cmd.actorEpoch = fm.actorEpoch;
				cmd.formation.slotIndex = static_cast<int32_t>(slotIdx);

				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr), action);
				}
			}
			else if (action == "set_source")
			{
				int64_t slotIdx = -1;
				if (!IsFiniteInt(FindAlias(args, "slot_index", "slotIndex"), slotIdx) ||
					slotIdx < 0 || slotIdx >= fm.slotCount)
				{
					return MakeErrorJson("slot_index is out of range", "InvalidArgument", action);
				}
				int64_t srcIdx = -1;
				if (!IsFiniteInt(FindAlias(args, "source_slot_index", "sourceSlotIndex"), srcIdx) ||
					srcIdx < 0 || srcIdx >= (std::max)(1, fm.trackPositionCount))
				{
					return MakeErrorJson("source_slot_index is out of range", "InvalidArgument", action);
				}
				Command cmd{};
				cmd.kind = CommandKind::FormationSetSlotSource;
				PopulateControlTokens(cmd, st);
				cmd.formationRevision = fm.revision;
				cmd.actorEpoch = fm.actorEpoch;
				cmd.formation.slotIndex = static_cast<int32_t>(slotIdx);
				cmd.formation.sourceSlotIndex = static_cast<int32_t>(srcIdx);

				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr), action);
				}
			}
			else if (action != "status")
			{
				return MakeErrorJson("Unknown formation action: " + action, "InvalidArgument", action);
			}

			std::vector<FormationSlot> slots;
			for (int attempt = 0; attempt < 2; ++attempt)
			{
				if (action != "status" || attempt > 0)
				{
					st = {};
					st.apiVersion = Version;
					st.structSize = sizeof(st);
					(void)cv1.getState(sizeof(st), &st);
					fm = {};
					fm.apiVersion = Version;
					fm.structSize = sizeof(fm);
					const Error rErr = cv1.getFormation(sizeof(fm), &fm);
					if (rErr != Error::Ok)
						return MakeErrorJson(ControlErrorMessage(rErr), ControlErrorName(rErr), action);
				}

				slots.clear();
				const int32_t count = (std::max)(int32_t{0}, fm.slotCount);
				slots.reserve(static_cast<size_t>(count));
				bool stale = false;
				for (int32_t i = 0; i < count; ++i)
				{
					FormationSlot s{};
					s.apiVersion = Version;
					s.structSize = sizeof(s);
					const Error sErr = cv1.getFormationSlot(fm.revision, static_cast<uint32_t>(i), sizeof(s), &s);
					if (sErr == Error::StaleMotion)
					{
						stale = true;
						break;
					}
					if (sErr == Error::Ok)
					{
						slots.push_back(s);
					}
				}
				if (!stale) break;
			}

			const bool motionLoaded = (st.totalFrames > 0) || (st.duration > 0.0f) || (st.loadedMotionKey[0] != '\0');
			std::string slotsJson = "[";
			for (size_t i = 0; i < slots.size(); ++i)
			{
				const auto& s = slots[i];
				if (i) slotsJson += ",";
				const bool occupied = (s.occupied != 0);
				const bool hasTrack = occupied && s.reserved!=0;
                const bool bound = st.playback != 0 && hasTrack && s.actorToken!=0;
                const bool built = hasTrack;
                const std::string sourceMode = !occupied ? "empty" : hasTrack ?
                    "slot_"+std::to_string(s.reserved) : motionLoaded ? "unbound" : "unloaded";
                slotsJson += "{\"index\":" + JNum(s.slotIndex) +
					",\"slotIndex\":" + JNum(s.slotIndex) +
					",\"occupied\":" + JBool(occupied) +
					",\"actorToken\":" + JUInt(s.actorToken) +
					",\"actorInstanceId\":" + JNum(s.actorInstanceId) +
					",\"character\":" + JStr(s.character) +
					",\"displayName\":" + JStr(s.displayName) +
					",\"shortName\":" + JStr(s.shortName) +
					",\"sourceSlotIndex\":" + JNum(s.sourceSlotIndex) +
					",\"sourceMode\":" + JStr(sourceMode) +
					",\"built\":" + JBool(built) +
					",\"hasTrack\":" + JBool(hasTrack) +
					",\"bound\":" + JBool(bound) +
					",\"isOverflow\":" + JBool(s.isOverflow != 0) +
					",\"physicsBackend\":" + JStr(s.physicsBackend) +
					",\"offset\":{\"x\":" + JNum(s.offset.x) +
					",\"y\":" + JNum(s.offset.y) +
					",\"z\":" + JNum(s.offset.z) +
					",\"yawDegrees\":" + JNum(s.yawDegrees) + "}}";
			}
			slotsJson += "]";

			std::string stageAnchorJson = "{\"active\":false,\"mode\":\"none\",\"position\":[0,0,0],\"rotation\":[0,0,0,1]}";
			if (hooks_.queryService)
			{
				GakuStagePlacementAnchorV1 anchorSvc{};
				if (hooks_.queryService(kGakuStagePlacementAnchorService,
					kGakuStagePlacementAnchorVersion, sizeof(anchorSvc), &anchorSvc) == GAKU_OK &&
					anchorSvc.abiVersion == kGakuStagePlacementAnchorVersion &&
					anchorSvc.structSize == sizeof(anchorSvc) &&
					anchorSvc.read)
				{
					GakuStagePlacementAnchor anchor{};
					if (anchorSvc.read(&anchor) &&
						anchor.abiVersion == kGakuStagePlacementAnchorVersion &&
						anchor.structSize == sizeof(anchor))
					{
						const bool active = anchor.valid != 0u && anchor.followStage != 0u &&
							anchor.mode == GAKU_STAGE_ANCHOR_STAGE_MARK && anchor.ownerScene != 0 &&
							std::isfinite(anchor.position[0]) && std::isfinite(anchor.position[1]) &&
							std::isfinite(anchor.position[2]);
						const char* modeName = anchor.mode == GAKU_STAGE_ANCHOR_STAGE_MARK
							? "stage_mark" : (!anchor.followStage ? "photography" : "none");
						stageAnchorJson = std::string("{\"active\":") + JBool(active) +
							",\"mode\":" + JStr(modeName) +
							",\"revision\":" + JUInt(anchor.stageRevision) +
							",\"position\":[" + JNum(anchor.position[0]) + "," +
							JNum(anchor.position[1]) + "," + JNum(anchor.position[2]) + "]" +
							",\"rotation\":[" + JNum(anchor.rotation[0]) + "," +
							JNum(anchor.rotation[1]) + "," + JNum(anchor.rotation[2]) + "," +
							JNum(anchor.rotation[3]) + "]}";
					}
				}
			}

			return "{\"ok\":true,\"action\":" + JStr(action) +
				",\"active\":" + JBool(fm.active != 0) +
				",\"available\":" + JBool(fm.available != 0) +
				",\"verified\":" + JBool(fm.verified != 0) +
				",\"isGroupSong\":" + JBool(fm.isGroupSong != 0) +
				",\"trackPositionCount\":" + JNum(fm.trackPositionCount) +
				",\"slotCount\":" + JNum(fm.slotCount) +
				",\"selectedSlotIndex\":" + JNum(fm.selectedSlotIndex) +
				",\"revision\":" + JUInt(fm.revision) +
				",\"actorEpoch\":" + JUInt(fm.actorEpoch) +
				",\"stageAnchor\":" + stageAnchorJson +
				",\"slots\":" + slotsJson + "}";
		}

		std::string HandleMotionExperiment(const jsonlite::Value& args)
		{
			using namespace control::v1;
			bool hasBeforeQuartz = false, beforeQuartz = false;
			bool hasBackend = false; int backend = 2;
			bool hasPreserveAnimator = false, preserveAnimator = false;
			bool hasMikuMouthFit = false; int mikuMouthFitTri = -1;
			double mouthWeight = 1.0;
			const auto* mouthWeightParam = FindAlias(args, "mouth_weight", "mouthWeight");
			if (mouthWeightParam && (!IsFiniteNumber(mouthWeightParam, mouthWeight) || mouthWeight < 0.0 || mouthWeight > 2.0))
				return MakeErrorJson("mouth_weight must be a number within 0..2", "InvalidArgument");
			bool hasWaistSupport = false, waistSupport = true;

			if (const auto* v = FindAlias(args, "before_quartz_experiment", "beforeQuartz"))
			{
				if (!v->IsBool())
					return MakeErrorJson("before_quartz_experiment must be a boolean", "InvalidArgument");
				hasBeforeQuartz = true;
				beforeQuartz = v->boolValue;
			}
			if (const auto* v = FindAlias(args, "secondary_physics_backend", "secondaryPhysicsBackend"))
			{
				hasBackend = true;
				if (v->IsString())
				{
					if (v->stringValue == "off") backend = 0;
					else if (v->stringValue == "fallback") backend = 1;
					else if (v->stringValue == "native") backend = 2;
					else return MakeErrorJson("secondary_physics_backend must be 0/1/2 or off/fallback/native", "InvalidArgument");
				}
				else
				{
					int64_t iv = -1;
					if (!IsFiniteInt(v, iv) || iv < 0 || iv > 2)
						return MakeErrorJson("secondary_physics_backend must be 0, 1, or 2", "InvalidArgument");
					backend = static_cast<int>(iv);
				}
			}
			if (const auto* v = FindAlias(args, "preserve_animator", "preserveAnimator"))
			{
				if (!v->IsBool())
					return MakeErrorJson("preserve_animator must be a boolean", "InvalidArgument");
				hasPreserveAnimator = true;
				preserveAnimator = v->boolValue;
			}
			if (const auto* v = FindAlias(args, "miku_mouth_fit", "mikuMouthFit"))
			{
				hasMikuMouthFit = true;
				if (v->IsNull()) mikuMouthFitTri = -1;
				else if (v->IsBool()) mikuMouthFitTri = v->boolValue ? 1 : 0;
				else
				{
					int64_t iv = -2;
					if (!IsFiniteInt(v, iv) || iv < -1 || iv > 1)
						return MakeErrorJson("miku_mouth_fit must be boolean, null, or -1/0/1", "InvalidArgument");
					mikuMouthFitTri = static_cast<int>(iv);
				}
			}
			if (const auto* v = FindAlias(args, "waist_support", "waistSupport"))
			{
				if (!v->IsBool())
					return MakeErrorJson("waist_support must be a boolean", "InvalidArgument");
				hasWaistSupport = true;
				waistSupport = v->boolValue;
			}

			Api cv1{};
			if (!EnsureControlV1(cv1) || !cv1.getExperiments)
			{
				return MakeErrorJson("Control v1 experiments service unavailable", "Unavailable");
			}

			uint64_t fieldMask = 0;
			Command cmd{};
			cmd.kind = CommandKind::SetExperiments;
			if (hasBackend)
			{
				fieldMask |= ExperimentField_SecondaryPhysicsBackend;
				cmd.experiments.secondaryPhysicsBackend = static_cast<uint32_t>(backend);
			}
			if (hasBeforeQuartz)
			{
				fieldMask |= ExperimentField_BeforeQuartzExperiment;
				cmd.experiments.beforeQuartzExperiment = beforeQuartz ? 1u : 0u;
			}
			if (hasPreserveAnimator)
			{
				fieldMask |= ExperimentField_PreserveAnimator;
				cmd.experiments.preserveAnimator = preserveAnimator ? 1u : 0u;
			}
			if (hasMikuMouthFit)
			{
				fieldMask |= ExperimentField_MikuMouthFitTri;
				cmd.experiments.mikuMouthFitTri = static_cast<int32_t>(mikuMouthFitTri);
			}
			if (hasWaistSupport)
			{
				fieldMask |= ExperimentField_WaistSupport;
				cmd.experiments.waistSupport = waistSupport ? 1u : 0u;
			}
			if (mouthWeightParam != nullptr)
			{
				fieldMask |= ExperimentField_SelectedMouthWeight;
				cmd.experiments.selectedMouthWeight = static_cast<float>(mouthWeight);
			}

			const bool updated = (fieldMask != 0);
			if (updated)
			{
				State st{};
				st.apiVersion = Version;
				st.structSize = sizeof(st);
				const Error stErr = cv1.getState(sizeof(st), &st);
				if (stErr != Error::Ok)
					return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr));

				cmd.session = st.session;
				cmd.motionGeneration = st.motionGeneration;
				cmd.libraryRevision = st.libraryRevision;
				cmd.formationRevision = st.formationRevision;
				cmd.actorEpoch = st.actorEpoch;
				cmd.fieldMask = fieldMask;

				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr));
				}
			}

			ExperimentState expSt{};
			expSt.apiVersion = Version;
			expSt.structSize = sizeof(expSt);
			const Error expErr = cv1.getExperiments(sizeof(expSt), &expSt);
			if (expErr != Error::Ok)
			{
				return MakeErrorJson(ControlErrorMessage(expErr), ControlErrorName(expErr));
			}

			return "{\"ok\":true,\"updated\":" + JBool(updated) +
				",\"before_quartz_experiment\":" + JBool(expSt.beforeQuartzExperiment != 0) +
				",\"secondary_physics_backend\":" + JNum(expSt.secondaryPhysicsBackend) +
				",\"secondary_physics_backend_name\":" + JStr(PhysicsBackendName(static_cast<int>(expSt.secondaryPhysicsBackend))) +
				",\"preserve_animator\":" + JBool(expSt.preserveAnimator != 0) +
				",\"miku_mouth_fit\":" + JBool(expSt.effectiveMikuMouthFit != 0) +
				",\"mouth_weight\":" + JNum(expSt.selectedMouthWeight) +
				",\"waist_support\":" + JBool(expSt.waistSupport != 0) + "}";
		}

		std::string HandleMotionCamera(const jsonlite::Value& args)
		{
			using namespace control::v1;
			Api cv1{};
			if (!EnsureControlV1(cv1) || !cv1.getCamera)
			{
				return MakeErrorJson("Control v1 camera service unavailable", "Unavailable");
			}

			CameraState camSt{};
			camSt.apiVersion = Version;
			camSt.structSize = sizeof(camSt);
			const Error initErr = cv1.getCamera(sizeof(camSt), &camSt);
			if (initErr != Error::Ok)
			{
				return MakeErrorJson(ControlErrorMessage(initErr), ControlErrorName(initErr));
			}

			CameraConfig nextCfg = camSt.config;
			uint64_t mask = 0;

			if (const auto* presetNode = args.Find("preset"))
			{
				if (!presetNode->IsString())
					return MakeErrorJson("preset must be a string", "InvalidArgument");
				const std::string& p = presetNode->stringValue;
				if (p == "game")
				{
					nextCfg.enabled = 0u;
					mask |= CameraField_Enabled;
				}
				else if (p == "vmd")
				{
					nextCfg.enabled = 1u;
					nextCfg.mode = static_cast<uint32_t>(control::v1::CameraMode::Track);
					nextCfg.followActor = 0u;
					mask |= CameraField_Enabled | CameraField_Mode | CameraField_FollowActor;
				}
				else if (p == "follow")
				{
					nextCfg.enabled = 1u;
					nextCfg.mode = static_cast<uint32_t>(control::v1::CameraMode::Follow);
					nextCfg.followBehavior = static_cast<uint32_t>(control::v1::FollowBehavior::FollowMove);
					nextCfg.followActor = 1u;
					mask |= CameraField_Enabled | CameraField_Mode | CameraField_FollowBehavior | CameraField_FollowActor;
				}
				else if (p == "look_at")
				{
					nextCfg.enabled = 1u;
					nextCfg.mode = static_cast<uint32_t>(control::v1::CameraMode::Follow);
					nextCfg.followBehavior = static_cast<uint32_t>(control::v1::FollowBehavior::LookAt);
					nextCfg.followActor = 1u;
					mask |= CameraField_Enabled | CameraField_Mode | CameraField_FollowBehavior | CameraField_FollowActor;
				}
				else
				{
					return MakeErrorJson("preset must be game, vmd, follow, or look_at", "InvalidArgument");
				}
			}

			if (const auto* ftNode = FindAlias(args, "follow_target", "followTarget"))
			{
				if (!ftNode->IsString())
					return MakeErrorJson("follow_target must be a string", "InvalidArgument");
				const std::string& ft = ftNode->stringValue;
				if (ft == "hips") nextCfg.followTarget = static_cast<uint32_t>(control::v1::CameraFollowTarget::Hips);
				else if (ft == "chest") nextCfg.followTarget = static_cast<uint32_t>(control::v1::CameraFollowTarget::Chest);
				else if (ft == "head") nextCfg.followTarget = static_cast<uint32_t>(control::v1::CameraFollowTarget::Head);
				else return MakeErrorJson("follow_target must be hips, chest, or head", "InvalidArgument");
				mask |= CameraField_FollowTarget;
			}

			if (const auto* slotNode = FindAlias(args, "slot_index", "slotIndex"))
			{
				int64_t sv = -2;
				if (!IsFiniteInt(slotNode, sv) || sv < -1 || sv > (std::numeric_limits<int32_t>::max)())
					return MakeErrorJson("slot_index must be an integer >= -1", "InvalidArgument");
				nextCfg.followSlotIndex = static_cast<int32_t>(sv);
				mask |= CameraField_FollowSlotIndex;
			}

			if (const auto* fovNode = FindAlias(args, "fov", "followFov"))
			{
				double fv = 0.0;
				if (!IsFiniteNumber(fovNode, fv) || fv < 1.0 || fv > 179.0)
					return MakeErrorJson("fov must be a number in [1, 179]", "InvalidArgument");
				nextCfg.followFov = static_cast<float>(fv);
				mask |= CameraField_FollowFov;
			}

			if (const auto* vmdScaleNode = FindAlias(args, "vmd_range_scale", "vmdRangeScale"))
			{
				double vs = 0.0;
				if (!IsFiniteNumber(vmdScaleNode, vs) || vs < 0.3 || vs > 1.0)
					return MakeErrorJson("vmd_range_scale must be a number in [0.3, 1.0]", "InvalidArgument");
				nextCfg.vmdRangeScale = static_cast<float>(vs);
				mask |= CameraField_VmdRangeScale;
			}

			if (const auto* fmNode = FindAlias(args, "studio_focus_mode", "studioFocusMode"))
			{
				if (!fmNode->IsString())
					return MakeErrorJson("studio_focus_mode must be a string", "InvalidArgument");
				const std::string& fm = fmNode->stringValue;
				if (fm == "native") nextCfg.studioFocusMode = static_cast<uint32_t>(control::v1::StudioFocusMode::Native);
				else if (fm == "eyes") nextCfg.studioFocusMode = static_cast<uint32_t>(control::v1::StudioFocusMode::Eyes);
				else if (fm == "head") nextCfg.studioFocusMode = static_cast<uint32_t>(control::v1::StudioFocusMode::Head);
				else if (fm == "fixed_distance") nextCfg.studioFocusMode = static_cast<uint32_t>(control::v1::StudioFocusMode::FixedDistance);
				else return MakeErrorJson("studio_focus_mode must be native, eyes, head, or fixed_distance", "InvalidArgument");
				mask |= CameraField_StudioFocusMode;
			}

			if (const auto* fdNode = FindAlias(args, "studio_focus_distance", "studioFocusDistance"))
			{
				double fd = 0.0;
				if (!IsFiniteNumber(fdNode, fd) || fd < 0.1 || fd > 50.0)
					return MakeErrorJson("studio_focus_distance must be a number in [0.1, 50.0]", "InvalidArgument");
				nextCfg.studioFocusDistance = static_cast<float>(fd);
				mask |= CameraField_StudioFocusDistance;
			}

			if (const auto* offNode = args.Find("offset"))
			{
				Vec3 offVec{};
				std::string offErr;
				if (!ParseVec3Value(offNode, offVec, "offset", offErr))
					return MakeErrorJson(offErr, "InvalidArgument");
				if (nextCfg.mode != static_cast<uint32_t>(control::v1::CameraMode::Follow))
				{
					nextCfg.vmdOffset = offVec;
					nextCfg.transformTrack.position = offVec;
					mask |= CameraField_VmdOffset | CameraField_TransformTrack;
				}
				else if (nextCfg.followBehavior == static_cast<uint32_t>(control::v1::FollowBehavior::LookAt))
				{
					nextCfg.followOffset = offVec;
					nextCfg.transformLookAt.position = offVec;
					mask |= CameraField_FollowOffset | CameraField_TransformLookAt;
				}
				else
				{
					nextCfg.followOffset = offVec;
					nextCfg.transformFollowMove.position = offVec;
					mask |= CameraField_FollowOffset | CameraField_TransformFollowMove;
				}
			}

			bool save = false;
			if (const auto* svNode = args.Find("save"))
			{
				if (!svNode->IsBool())
					return MakeErrorJson("save must be a boolean", "InvalidArgument");
				save = svNode->boolValue;
			}

			const bool updated = (mask != 0) || save;
			if (updated)
			{
				State st{};
				st.apiVersion = Version;
				st.structSize = sizeof(st);
				const Error stErr = cv1.getState(sizeof(st), &st);
				if (stErr != Error::Ok)
					return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr));

				Command cmd{};
				cmd.kind = CommandKind::SetCamera;
				PopulateControlTokens(cmd, st);
				cmd.fieldMask = mask ? mask : CameraField_Enabled;
				cmd.flags = save ? CommandFlag_Save : CommandFlag_None;
				cmd.camera = nextCfg;

				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr));
				}

				CameraState post{};
				post.apiVersion = Version;
				post.structSize = sizeof(post);
				if (cv1.getCamera(sizeof(post), &post) == Error::Ok)
				{
					camSt = post;
				}
			}

			const auto& cfg = camSt.config;
			const Vec3 activeOff = ActiveCameraOffset(cfg);
			return std::string("{\"ok\":true,\"updated\":") + JBool(updated) +
				",\"saved\":" + JBool(save) +
				",\"preset\":" + JStr(CameraPresetName(cfg)) +
				",\"enabled\":" + JBool(cfg.enabled != 0) +
				",\"mode\":" + JStr(CameraModeName(cfg.mode)) +
				",\"follow_behavior\":" + JStr(FollowBehaviorName(cfg.followBehavior)) +
				",\"follow_target\":" + JStr(FollowTargetName(cfg.followTarget)) +
				",\"slot_index\":" + JNum(cfg.followSlotIndex) +
				",\"fov\":" + JNum(cfg.followFov) +
				",\"vmd_range_scale\":" + JNum(cfg.vmdRangeScale) +
				",\"studio_focus_mode\":" + JStr(StudioFocusModeName(cfg.studioFocusMode)) +
				",\"studio_focus_distance\":" + JNum(cfg.studioFocusDistance) +
				",\"offset\":[" + JNum(activeOff.x) + "," + JNum(activeOff.y) + "," + JNum(activeOff.z) + "]" +
				",\"available\":" + JBool(camSt.available != 0) +
				",\"owned\":" + JBool(camSt.owned != 0) +
				",\"has_track\":" + JBool(camSt.hasTrack != 0) +
				",\"restore_pending\":" + JBool(camSt.restorePending != 0) +
				",\"error\":" + JStr(camSt.error) + "}";
		}

		std::string HandleMotionStage(const jsonlite::Value& args)
		{
			using namespace control::v1;
			Api cv1{};
			if (!EnsureControlV1(cv1) || !cv1.getStage)
			{
				return MakeErrorJson("Control v1 stage service unavailable", "Unavailable");
			}

			StageState stg{};
			stg.apiVersion = Version;
			stg.structSize = sizeof(stg);
			const Error initErr = cv1.getStage(sizeof(stg), &stg);
			if (initErr != Error::Ok)
			{
				return MakeErrorJson(ControlErrorMessage(initErr), ControlErrorName(initErr));
			}

			uint64_t visualMask = 0;
			StageVisualConfig visual{};
			visual.hideBackground = stg.hideBackground;
			visual.greenScreenActive = stg.greenScreenActive;
			for (int i = 0; i < 4; ++i) visual.greenScreenColor[i] = stg.greenScreenColor[i];
			visual.screenDistance = stg.screenDistance;
			visual.screenScale = stg.screenScale;
			visual.screenHeightOffset = stg.screenHeightOffset;
			visual.overrideCameraClear = stg.overrideCameraClear;
			visual.lightingEffectsEnabled = stg.lightingEffectsEnabled;
			visual.customNodeControl = stg.customNodeControl;
			visual.stageFloorYOffset = stg.stageFloorYOffset;
			visual.stageYawOffset = stg.stageYawOffset;
			visual.stagePosXOffset = stg.stagePosXOffset;
			visual.stagePosZOffset = stg.stagePosZOffset;

			if (const auto* bdNode = args.Find("backdrop"))
			{
				if (!bdNode->IsString())
					return MakeErrorJson("backdrop must be a string", "InvalidArgument");
				if (bdNode->stringValue == "solid_color")
				{
					visual.hideBackground = 1u;
					visual.greenScreenActive = 1u;
					visual.overrideCameraClear = 1u;
				}
				else if (bdNode->stringValue == "native")
				{
					visual.hideBackground = 0u;
					visual.greenScreenActive = 0u;
					visual.overrideCameraClear = 0u;
				}
				else
				{
					return MakeErrorJson("backdrop must be native or solid_color", "InvalidArgument");
				}
				visualMask |= StageField_HideBackground | StageField_GreenScreenActive | StageField_OverrideCameraClear;
			}

			if (const auto* cpNode = FindAlias(args, "color_preset", "colorPreset"))
			{
				if (!cpNode->IsString())
					return MakeErrorJson("color_preset must be a string", "InvalidArgument");
				const std::string& cp = cpNode->stringValue;
				if (cp == "green") { visual.greenScreenColor[0] = 0.0f; visual.greenScreenColor[1] = 1.0f; visual.greenScreenColor[2] = 0.0f; }
				else if (cp == "blue") { visual.greenScreenColor[0] = 0.0f; visual.greenScreenColor[1] = 0.35f; visual.greenScreenColor[2] = 0.85f; }
				else if (cp == "black") { visual.greenScreenColor[0] = 0.0f; visual.greenScreenColor[1] = 0.0f; visual.greenScreenColor[2] = 0.0f; }
				else if (cp == "white") { visual.greenScreenColor[0] = 1.0f; visual.greenScreenColor[1] = 1.0f; visual.greenScreenColor[2] = 1.0f; }
				else if (cp == "gray") { visual.greenScreenColor[0] = 0.5f; visual.greenScreenColor[1] = 0.5f; visual.greenScreenColor[2] = 0.5f; }
				else return MakeErrorJson("color_preset must be green, blue, black, white, or gray", "InvalidArgument");
				visual.greenScreenColor[3] = 1.0f;
				visualMask |= StageField_GreenScreenColor;
			}

			if (const auto* rgbNode = FindAlias(args, "color_rgb", "colorRgb"))
			{
				float rgb[3]{};
				std::string rgbErr;
				if (!ParseRgbArray(rgbNode, rgb, "color_rgb", rgbErr))
					return MakeErrorJson(rgbErr, "InvalidArgument");
				visual.greenScreenColor[0] = rgb[0];
				visual.greenScreenColor[1] = rgb[1];
				visual.greenScreenColor[2] = rgb[2];
				visual.greenScreenColor[3] = 1.0f;
				visualMask |= StageField_GreenScreenColor;
			}

			if (const auto* leNode = FindAlias(args, "lighting_effects", "lightingEffects"))
			{
				if (!leNode->IsBool())
					return MakeErrorJson("lighting_effects must be a boolean", "InvalidArgument");
				visual.lightingEffectsEnabled = leNode->boolValue ? 1u : 0u;
				visualMask |= StageField_LightingEffectsEnabled;
			}

			if (const auto* cncNode = FindAlias(args, "custom_node_control", "customNodeControl"))
			{
				if (!cncNode->IsBool())
					return MakeErrorJson("custom_node_control must be a boolean", "InvalidArgument");
				visual.customNodeControl = cncNode->boolValue ? 1u : 0u;
				visualMask |= StageField_CustomNodeControl;
			}

			bool hasLoadReplacement = false;
			std::string loadReplacementKey;
			if (const auto* lrNode = FindAlias(args, "load_replacement", "loadReplacement"))
			{
				if (!lrNode->IsString())
					return MakeErrorJson("load_replacement must be a string", "InvalidArgument");
				if (lrNode->stringValue.size() >= StageKeyCapacity)
					return MakeErrorJson("load_replacement exceeds StageKeyCapacity", "InvalidArgument");
				hasLoadReplacement = true;
				loadReplacementKey = lrNode->stringValue;
			}

			const bool updated = hasLoadReplacement || (visualMask != 0);
			if (hasLoadReplacement)
			{
				State st{};
				st.apiVersion = Version;
				st.structSize = sizeof(st);
				const Error stErr = cv1.getState(sizeof(st), &st);
				if (stErr != Error::Ok)
					return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr));

				Command cmd{};
				cmd.kind = CommandKind::SetStageLoadReplacement;
				PopulateControlTokens(cmd, st);
				std::snprintf(cmd.stage.loadReplacementKey, sizeof(cmd.stage.loadReplacementKey), "%s",
				              loadReplacementKey.c_str());
				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr));
				}
			}

			if (visualMask != 0)
			{
				State st{};
				st.apiVersion = Version;
				st.structSize = sizeof(st);
				const Error stErr = cv1.getState(sizeof(st), &st);
				if (stErr != Error::Ok)
					return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr));

				Command cmd{};
				cmd.kind = CommandKind::SetStage;
				PopulateControlTokens(cmd, st);
				cmd.fieldMask = visualMask;
				cmd.stage.visual = visual;
				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr));
				}
			}

			if (updated)
			{
				StageState post{};
				post.apiVersion = Version;
				post.structSize = sizeof(post);
				if (cv1.getStage(sizeof(post), &post) == Error::Ok)
				{
					stg = post;
				}
			}

			const bool solid = (stg.hideBackground != 0);
			return std::string("{\"ok\":true,\"updated\":") + JBool(updated) +
				",\"backdrop\":" + JStr(solid ? "solid_color" : "native") +
				",\"hide_background\":" + JBool(solid) +
				",\"green_screen_active\":" + JBool(stg.greenScreenActive != 0) +
				",\"override_camera_clear\":" + JBool(stg.overrideCameraClear != 0) +
				",\"color_rgb\":[" + JNum(stg.greenScreenColor[0]) + "," + JNum(stg.greenScreenColor[1]) + "," + JNum(stg.greenScreenColor[2]) + "]" +
				",\"green_screen_color\":[" + JNum(stg.greenScreenColor[0]) + "," + JNum(stg.greenScreenColor[1]) + "," +
					JNum(stg.greenScreenColor[2]) + "," + JNum(stg.greenScreenColor[3]) + "]" +
				",\"lighting_effects\":" + JBool(stg.lightingEffectsEnabled != 0) +
				",\"custom_node_control\":" + JBool(stg.customNodeControl != 0) +
				",\"load_replacement\":" + JStr(stg.loadReplacementKey) +
				",\"scene_name\":" + JStr(stg.sceneName) +
				",\"selected_preset_index\":" + JNum(stg.selectedPresetIndex) +
				",\"restore_pending\":" + JBool(stg.restorePending != 0) + "}";
		}

		std::string HandleMotionFacial(const jsonlite::Value& args)
		{
			using namespace control::v1;
			Api cv1{};
			if (!EnsureControlV1(cv1) || !cv1.getFacial)
			{
				return MakeErrorJson("Control v1 facial service unavailable", "Unavailable");
			}

			int32_t slotIndex = -1;
			if (const auto* slotNode = FindAlias(args, "slot_index", "slotIndex"))
			{
				int64_t sv = -2;
				if (!IsFiniteInt(slotNode, sv) || sv < -1 || sv > (std::numeric_limits<int32_t>::max)())
					return MakeErrorJson("slot_index must be an integer >= -1", "InvalidArgument");
				slotIndex = static_cast<int32_t>(sv);
			}

			bool reset = false;
			if (const auto* rNode = args.Find("reset"))
			{
				if (!rNode->IsBool())
					return MakeErrorJson("reset must be a boolean", "InvalidArgument");
				reset = rNode->boolValue;
			}
			bool save = false;
			if (const auto* sNode = args.Find("save"))
			{
				if (!sNode->IsBool())
					return MakeErrorJson("save must be a boolean", "InvalidArgument");
				save = sNode->boolValue;
			}

			FacialWeightsConfig weights{};
			uint64_t mask = 0;
			auto parseWeight = [&](const char* name, uint64_t bit, float& dst, std::string& errOut) -> bool {
				if (const auto* node = args.Find(name))
				{
					double v = 0.0;
					if (!IsFiniteNumber(node, v) || v < 0.0 || v > 2.0)
					{
						errOut = std::string(name) + " must be a number in [0, 2]";
						return false;
					}
					dst = static_cast<float>(v);
					mask |= bit;
				}
				return true;
			};

			std::string wErr;
			if (!parseWeight("overall", FacialField_Overall, weights.overall, wErr) ||
				!parseWeight("brow", FacialField_Brow, weights.brow, wErr) ||
				!parseWeight("eye", FacialField_Eye, weights.eye, wErr) ||
				!parseWeight("mouth", FacialField_Mouth, weights.mouth, wErr))
			{
				return MakeErrorJson(wErr, "InvalidArgument");
			}

			if (reset && mask != 0)
			{
				return MakeErrorJson("reset cannot be combined with explicit weight fields", "InvalidArgument");
			}

			FacialState fs{};
			fs.apiVersion = Version;
			fs.structSize = sizeof(fs);
			const Error readErr = cv1.getFacial(slotIndex, sizeof(fs), &fs);
			if (readErr != Error::Ok)
			{
				return MakeErrorJson(ControlErrorMessage(readErr), ControlErrorName(readErr));
			}

			const bool updated = reset || (mask != 0) || save;
			if (updated)
			{
				State st{};
				st.apiVersion = Version;
				st.structSize = sizeof(st);
				const Error stErr = cv1.getState(sizeof(st), &st);
				if (stErr != Error::Ok)
					return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr));

				Command cmd{};
				PopulateControlTokens(cmd, st);
				cmd.facial.slotIndex = slotIndex;
				cmd.flags = save ? CommandFlag_Save : CommandFlag_None;
				if (reset)
				{
					cmd.kind = CommandKind::ResetFacialWeights;
				}
				else
				{
					cmd.kind = CommandKind::SetFacialWeights;
					cmd.fieldMask = mask ? mask : FacialField_All;
					cmd.facial.weights.overall = (mask & FacialField_Overall) ? weights.overall : fs.overall;
					cmd.facial.weights.brow = (mask & FacialField_Brow) ? weights.brow : fs.brow;
					cmd.facial.weights.eye = (mask & FacialField_Eye) ? weights.eye : fs.eye;
					cmd.facial.weights.mouth = (mask & FacialField_Mouth) ? weights.mouth : fs.mouth;
				}

				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr));
				}

				FacialState post{};
				post.apiVersion = Version;
				post.structSize = sizeof(post);
				if (cv1.getFacial(slotIndex, sizeof(post), &post) == Error::Ok)
				{
					fs = post;
				}
			}

			return std::string("{\"ok\":true,\"updated\":") + JBool(updated) +
				",\"saved\":" + JBool(save) +
				",\"slot_index\":" + JNum(fs.slotIndex) +
				",\"overall\":" + JNum(fs.overall) +
				",\"brow\":" + JNum(fs.brow) +
				",\"eye\":" + JNum(fs.eye) +
				",\"mouth\":" + JNum(fs.mouth) + "}";
		}

		std::string HandleMotionBone(const jsonlite::Value& args)
		{
			using namespace control::v1;
			std::string action = "list";
			if (const auto* actNode = args.Find("action"))
			{
				if (!actNode->IsString() || actNode->stringValue.empty())
					return MakeErrorJson("action must be a non-empty string", "InvalidArgument");
				action = actNode->stringValue;
			}

			Api cv1{};
			if (!EnsureControlV1(cv1) || !cv1.getBoneState)
			{
				return MakeErrorJson("Control v1 bone service unavailable", "Unavailable", action);
			}

			if (action != "list")
			{
				State st{};
				st.apiVersion = Version;
				st.structSize = sizeof(st);
				const Error stErr = cv1.getState(sizeof(st), &st);
				if (stErr != Error::Ok)
					return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr), action);

				Command cmd{};
				PopulateControlTokens(cmd, st);

				if (action == "set")
				{
					int32_t hid = -1;
					std::string boneName;
					std::string targetErr;
					if (!ResolveBoneTarget(args, hid, boneName, targetErr))
						return MakeErrorJson(targetErr, "InvalidArgument", action);

					double pitch = 0.0, yaw = 0.0, roll = 0.0;
					if (const auto* p = args.Find("pitch"))
					{
						if (!IsFiniteNumber(p, pitch))
							return MakeErrorJson("pitch must be a finite number", "InvalidArgument", action);
					}
					if (const auto* y = args.Find("yaw"))
					{
						if (!IsFiniteNumber(y, yaw))
							return MakeErrorJson("yaw must be a finite number", "InvalidArgument", action);
					}
					if (const auto* r = args.Find("roll"))
					{
						if (!IsFiniteNumber(r, roll))
							return MakeErrorJson("roll must be a finite number", "InvalidArgument", action);
					}
					if (!args.Find("pitch") && !args.Find("yaw") && !args.Find("roll"))
					{
						if (const auto* euler = FindAlias(args, "euler_deg", "eulerDeg"))
						{
							Vec3 ev{};
							std::string eErr;
							if (!ParseVec3Value(euler, ev, "euler_deg", eErr))
								return MakeErrorJson(eErr, "InvalidArgument", action);
							pitch = ev.x;
							yaw = ev.y;
							roll = ev.z;
						}
					}

					bool spaceWorld = false;
					if (const auto* sw = FindAlias(args, "space_world", "spaceWorld"))
					{
						if (!sw->IsBool())
							return MakeErrorJson("space_world must be a boolean", "InvalidArgument", action);
						spaceWorld = sw->boolValue;
					}
					bool enabled = true;
					if (const auto* en = args.Find("enabled"))
					{
						if (!en->IsBool())
							return MakeErrorJson("enabled must be a boolean", "InvalidArgument", action);
						enabled = en->boolValue;
					}
					bool symmetrical = false;
					if (const auto* sym = args.Find("symmetrical"))
					{
						if (!sym->IsBool())
							return MakeErrorJson("symmetrical must be a boolean", "InvalidArgument", action);
						symmetrical = sym->boolValue;
					}

					cmd.kind = CommandKind::SetBoneOverride;
					cmd.bone.humanoidId = hid;
					cmd.bone.enabled = enabled ? 1u : 0u;
					cmd.bone.spaceWorld = spaceWorld ? 1u : 0u;
					cmd.bone.eulerDeg = Vec3{static_cast<float>(pitch), static_cast<float>(yaw), static_cast<float>(roll)};
					cmd.flags = symmetrical ? CommandFlag_Symmetrical : CommandFlag_None;
					std::snprintf(cmd.bone.boneName, sizeof(cmd.bone.boneName), "%s", boneName.c_str());
				}
				else if (action == "reset")
				{
					int32_t hid = -1;
					std::string boneName;
					std::string targetErr;
					if (!ResolveBoneTarget(args, hid, boneName, targetErr))
						return MakeErrorJson(targetErr, "InvalidArgument", action);

					bool symmetrical = false;
					if (const auto* sym = args.Find("symmetrical"))
					{
						if (!sym->IsBool())
							return MakeErrorJson("symmetrical must be a boolean", "InvalidArgument", action);
						symmetrical = sym->boolValue;
					}

					cmd.kind = CommandKind::ResetBoneOverride;
					cmd.bone.humanoidId = hid;
					cmd.flags = symmetrical ? CommandFlag_Symmetrical : CommandFlag_None;
					std::snprintf(cmd.bone.boneName, sizeof(cmd.bone.boneName), "%s", boneName.c_str());
				}
				else if (action == "reset_all")
				{
					cmd.kind = CommandKind::ResetAllBoneOverrides;
				}
				else if (action == "set_master")
				{
					const auto* en = args.Find("enabled");
					if (!en || !en->IsBool())
						return MakeErrorJson("enabled boolean is required for set_master", "InvalidArgument", action);
					cmd.kind = CommandKind::SetBoneMaster;
					cmd.bone.masterEnabled = en->boolValue ? 1u : 0u;
				}
				else if (action == "reload")
				{
					cmd.kind = CommandKind::ReloadBoneOverrides;
				}
				else if (action == "save_motion")
				{
					cmd.kind = CommandKind::SaveBoneOverrides;
					cmd.flags = CommandFlag_None;
				}
				else if (action == "save_global")
				{
					cmd.kind = CommandKind::SaveBoneOverrides;
					cmd.flags = CommandFlag_SaveToGlobal;
				}
				else
				{
					return MakeErrorJson("Unknown bone action: " + action, "InvalidArgument", action);
				}

				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr), action);
				}
			}

			BoneState bs{};
			std::vector<BoneOverrideItem> items;
			for (int attempt = 0; attempt < 2; ++attempt)
			{
				bs = {};
				bs.apiVersion = Version;
				bs.structSize = sizeof(bs);
				const Error bsErr = cv1.getBoneState(sizeof(bs), &bs);
				if (bsErr != Error::Ok)
					return MakeErrorJson(ControlErrorMessage(bsErr), ControlErrorName(bsErr), action);

				items.clear();
				items.reserve(bs.effectiveCount);
				if (!cv1.getBoneOverride) break;

				bool stale = false;
				for (uint32_t i = 0; i < bs.effectiveCount; ++i)
				{
					BoneOverrideItem item{};
					item.apiVersion = Version;
					item.structSize = sizeof(item);
					const Error itErr = cv1.getBoneOverride(bs.revision, i, sizeof(item), &item);
					if (itErr == Error::StaleMotion)
					{
						stale = true;
						break;
					}
					if (itErr == Error::Ok)
					{
						items.push_back(item);
					}
				}
				if (!stale) break;
			}

			std::string overridesJson = "[";
			for (size_t i = 0; i < items.size(); ++i)
			{
				const auto& it = items[i];
				if (i) overridesJson += ",";
				overridesJson += "{\"humanoid_id\":" + JNum(it.humanoidId) +
					",\"bone\":" + JStr(it.boneName) +
					",\"enabled\":" + JBool(it.enabled != 0) +
					",\"space_world\":" + JBool(it.spaceWorld != 0) +
					",\"is_dynamic\":" + JBool(it.isDynamic != 0) +
					",\"pitch\":" + JNum(it.eulerDeg.x) +
					",\"yaw\":" + JNum(it.eulerDeg.y) +
					",\"roll\":" + JNum(it.eulerDeg.z) +
					",\"euler_deg\":[" + JNum(it.eulerDeg.x) + "," + JNum(it.eulerDeg.y) + "," + JNum(it.eulerDeg.z) + "]}";
			}
			overridesJson += "]";

			return std::string("{\"ok\":true,\"action\":") + JStr(action) +
				",\"master_enabled\":" + JBool(bs.masterEnabled != 0) +
				",\"revision\":" + JUInt(bs.revision) +
				",\"effective_count\":" + JUInt(bs.effectiveCount) +
				",\"overrides\":" + overridesJson + "}";
		}

		std::string HandleMotionGaze(const jsonlite::Value& args)
		{
			using namespace control::v1;
			Api cv1{};
			if (!EnsureControlV1(cv1) || !cv1.getGaze)
			{
				return MakeErrorJson("Control v1 gaze service unavailable", "Unavailable");
			}

			GazeState gz{};
			gz.apiVersion = Version;
			gz.structSize = sizeof(gz);
			const Error initErr = cv1.getGaze(sizeof(gz), &gz);
			if (initErr != Error::Ok)
			{
				return MakeErrorJson(ControlErrorMessage(initErr), ControlErrorName(initErr));
			}

			GazePayload payload{};
			payload.mode = gz.mode;
			payload.desktopLookAtEnabled = gz.desktopLookAtEnabled;
			payload.eyeWeight = gz.eyeWeight;
			payload.headWeight = gz.headWeight;
			payload.bodyWeight = gz.bodyWeight;

			uint64_t mask = 0;
			if (const auto* mNode = args.Find("mode"))
			{
				if (!mNode->IsString())
					return MakeErrorJson("mode must be a string", "InvalidArgument");
				if (mNode->stringValue == "auto") payload.mode = static_cast<uint32_t>(control::v1::GazeMode::Auto);
				else if (mNode->stringValue == "force_off") payload.mode = static_cast<uint32_t>(control::v1::GazeMode::ForceOff);
				else if (mNode->stringValue == "desktop_on") payload.mode = static_cast<uint32_t>(control::v1::GazeMode::DesktopOn);
				else return MakeErrorJson("mode must be auto, force_off, or desktop_on", "InvalidArgument");
				mask |= GazeField_Mode;
			}

			const auto* dlNode = FindAlias(args, "desktop_look_at", "desktopLookAt");
			if (!dlNode) dlNode = args.Find("desktop_look_at_enabled");
			if (dlNode)
			{
				if (!dlNode->IsBool())
					return MakeErrorJson("desktop_look_at must be a boolean", "InvalidArgument");
				payload.desktopLookAtEnabled = dlNode->boolValue ? 1u : 0u;
				mask |= GazeField_DesktopLookAtEnabled;
			}

			auto parseUnitWeight = [&](const char* snake, const char* camel, uint64_t bit, float& dst, std::string& errOut) -> bool {
				if (const auto* n = FindAlias(args, snake, camel))
				{
					double v = 0.0;
					if (!IsFiniteNumber(n, v) || v < 0.0 || v > 1.0)
					{
						errOut = std::string(snake) + " must be a number in [0, 1]";
						return false;
					}
					dst = static_cast<float>(v);
					mask |= bit;
				}
				return true;
			};

			std::string gwErr;
			if (!parseUnitWeight("eye_weight", "eyeWeight", GazeField_EyeWeight, payload.eyeWeight, gwErr) ||
				!parseUnitWeight("head_weight", "headWeight", GazeField_HeadWeight, payload.headWeight, gwErr) ||
				!parseUnitWeight("body_weight", "bodyWeight", GazeField_BodyWeight, payload.bodyWeight, gwErr))
			{
				return MakeErrorJson(gwErr, "InvalidArgument");
			}

			const bool updated = (mask != 0);
			if (updated)
			{
				State st{};
				st.apiVersion = Version;
				st.structSize = sizeof(st);
				const Error stErr = cv1.getState(sizeof(st), &st);
				if (stErr != Error::Ok)
					return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr));

				Command cmd{};
				cmd.kind = CommandKind::SetGaze;
				PopulateControlTokens(cmd, st);
				cmd.fieldMask = mask;
				cmd.gaze = payload;

				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr));
				}

				GazeState post{};
				post.apiVersion = Version;
				post.structSize = sizeof(post);
				if (cv1.getGaze(sizeof(post), &post) == Error::Ok)
				{
					gz = post;
				}
			}

			return std::string("{\"ok\":true,\"updated\":") + JBool(updated) +
				",\"mode\":" + JStr(GazeModeName(gz.mode)) +
				",\"mode_index\":" + JUInt(gz.mode) +
				",\"desktop_look_at\":" + JBool(gz.desktopLookAtEnabled != 0) +
				",\"eye_weight\":" + JNum(gz.eyeWeight) +
				",\"head_weight\":" + JNum(gz.headWeight) +
				",\"body_weight\":" + JNum(gz.bodyWeight) +
				",\"vrify_query_available\":" + JBool(gz.vrifyQueryAvailable != 0) +
				",\"vrify_live_gaze_active\":" + JBool(gz.vrifyLiveGazeActive != 0) + "}";
		}

		std::string HandleMotionStudio(const jsonlite::Value& args)
		{
			using namespace control::v1;
			std::string action = "status";
			if (const auto* actNode = args.Find("action"))
			{
				if (!actNode->IsString() || actNode->stringValue.empty())
					return MakeErrorJson("action must be a non-empty string", "InvalidArgument");
				action = actNode->stringValue;
			}

			Api cv1{};
			if (!EnsureControlV1(cv1) || !cv1.getStudio)
			{
				return MakeErrorJson("Control v1 studio service unavailable", "Unavailable", action);
			}

			StudioState ss{};
			ss.apiVersion = Version;
			ss.structSize = sizeof(ss);
			const Error initErr = cv1.getStudio(sizeof(ss), &ss);
			if (initErr != Error::Ok)
			{
				return MakeErrorJson(ControlErrorMessage(initErr), ControlErrorName(initErr), action);
			}

			if (action == "set_lighting")
			{
				const auto* obj = args.Find("lighting");
				if (!obj || !obj->IsObject())
					return MakeErrorJson("lighting object is required for set_lighting", "InvalidArgument", action);

				StudioConfig next = ss.config;
				auto& l = next.lighting;

				auto parseBoolOpt = [&](const char* k1, const char* k2, uint32_t& dst, std::string& errOut) -> bool {
					if (const auto* n = FindAlias(*obj, k1, k2))
					{
						if (!n->IsBool())
						{
							errOut = std::string("lighting.") + k1 + " must be a boolean";
							return false;
						}
						dst = n->boolValue ? 1u : 0u;
					}
					return true;
				};
				auto parseRangeOpt = [&](const char* k1, const char* k2, float lo, float hi, float& dst, std::string& errOut) -> bool {
					if (const auto* n = FindAlias(*obj, k1, k2))
					{
						double v = 0.0;
						if (!IsFiniteNumber(n, v) || v < lo || v > hi)
						{
							errOut = std::string("lighting.") + k1 + " out of range";
							return false;
						}
						dst = static_cast<float>(v);
					}
					return true;
				};
				auto parseRgbOpt = [&](const char* k1, const char* k2, float (&dst)[3], std::string& errOut) -> bool {
					if (const auto* n = FindAlias(*obj, k1, k2))
					{
						return ParseRgbArray(n, dst, k1, errOut);
					}
					return true;
				};

				std::string lErr;
				if (!parseBoolOpt("enabled", nullptr, l.enabled, lErr) ||
					!parseBoolOpt("actor_style", "actorStyle", l.actorStyle, lErr) ||
					!parseBoolOpt("decal_enabled", "decalEnabled", l.decalEnabled, lErr) ||
					!parseRgbOpt("key_color", "keyColor", l.keyColor, lErr) ||
					!parseRgbOpt("fill_color", "fillColor", l.fillColor, lErr) ||
					!parseRgbOpt("rim_color", "rimColor", l.rimColor, lErr) ||
					!parseRgbOpt("decal_tint", "decalTint", l.decalTint, lErr) ||
					!parseRangeOpt("key_intensity", "keyIntensity", 0.0f, 8.0f, l.keyIntensity, lErr) ||
					!parseRangeOpt("fill_intensity", "fillIntensity", 0.0f, 8.0f, l.fillIntensity, lErr) ||
					!parseRangeOpt("rim_intensity", "rimIntensity", 0.0f, 8.0f, l.rimIntensity, lErr) ||
					!parseRangeOpt("key_yaw", "keyYaw", -180.0f, 180.0f, l.keyYaw, lErr) ||
					!parseRangeOpt("key_pitch", "keyPitch", -90.0f, 90.0f, l.keyPitch, lErr) ||
					!parseRangeOpt("fill_yaw", "fillYaw", -180.0f, 180.0f, l.fillYaw, lErr) ||
					!parseRangeOpt("fill_pitch", "fillPitch", -90.0f, 90.0f, l.fillPitch, lErr) ||
					!parseRangeOpt("rim_yaw", "rimYaw", -180.0f, 180.0f, l.rimYaw, lErr) ||
					!parseRangeOpt("rim_pitch", "rimPitch", -90.0f, 90.0f, l.rimPitch, lErr) ||
					!parseRangeOpt("actor_intensity", "actorIntensity", 0.0f, 4.0f, l.actorIntensity, lErr) ||
					!parseRangeOpt("rim_power", "rimPower", 0.0f, 8.0f, l.rimPower, lErr) ||
					!parseRangeOpt("decal_intensity_scale", "decalIntensityScale", 0.0f, 10.0f, l.decalIntensityScale, lErr))
				{
					return MakeErrorJson(lErr, "InvalidArgument", action);
				}

				State st{};
				st.apiVersion = Version;
				st.structSize = sizeof(st);
				const Error stErr = cv1.getState(sizeof(st), &st);
				if (stErr != Error::Ok)
					return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr), action);

				Command cmd{};
				cmd.kind = CommandKind::SetStudio;
				PopulateControlTokens(cmd, st);
				cmd.fieldMask = StudioField_AllLighting;
				cmd.studio = next;

				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr), action);
				}
			}
			else if (action == "set_video")
			{
				const auto* obj = args.Find("video");
				if (!obj || !obj->IsObject())
					return MakeErrorJson("video object is required for set_video", "InvalidArgument", action);

				StudioConfig next = ss.config;
				auto& v = next.video;

				auto parseBoolOpt = [&](const char* k, uint32_t& dst, std::string& errOut) -> bool {
					if (const auto* n = obj->Find(k))
					{
						if (!n->IsBool())
						{
							errOut = std::string("video.") + k + " must be a boolean";
							return false;
						}
						dst = n->boolValue ? 1u : 0u;
					}
					return true;
				};
				auto parseRangeOpt = [&](const char* k1, const char* k2, float lo, float hi, float& dst, std::string& errOut) -> bool {
					if (const auto* n = FindAlias(*obj, k1, k2))
					{
						double val = 0.0;
						if (!IsFiniteNumber(n, val) || val < lo || val > hi)
						{
							errOut = std::string("video.") + k1 + " out of range";
							return false;
						}
						dst = static_cast<float>(val);
					}
					return true;
				};

				std::string vErr;
				if (!parseBoolOpt("enabled", v.enabled, vErr) ||
					!parseBoolOpt("paused", v.paused, vErr) ||
					!parseBoolOpt("loop", v.loop, vErr) ||
					!parseRangeOpt("distance", nullptr, 0.25f, 100.0f, v.distance, vErr) ||
					!parseRangeOpt("width", nullptr, 0.1f, 100.0f, v.width, vErr) ||
					!parseRangeOpt("offset_x", "offsetX", -50.0f, 50.0f, v.offsetX, vErr) ||
					!parseRangeOpt("offset_y", "offsetY", -50.0f, 50.0f, v.offsetY, vErr))
				{
					return MakeErrorJson(vErr, "InvalidArgument", action);
				}

				if (const auto* pNode = obj->Find("path"))
				{
					if (!pNode->IsString())
						return MakeErrorJson("video.path must be a string", "InvalidArgument", action);
					if (!IsValidStudioVideoPath(pNode->stringValue, vErr))
						return MakeErrorJson(vErr, "InvalidArgument", action);
					std::snprintf(v.path, sizeof(v.path), "%s", pNode->stringValue.c_str());
				}
				if (v.enabled != 0 && v.path[0] == '\0')
				{
					return MakeErrorJson("Choose a local video file before enabling video", "InvalidArgument", action);
				}

				State st{};
				st.apiVersion = Version;
				st.structSize = sizeof(st);
				const Error stErr = cv1.getState(sizeof(st), &st);
				if (stErr != Error::Ok)
					return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr), action);

				Command cmd{};
				cmd.kind = CommandKind::SetStudio;
				PopulateControlTokens(cmd, st);
				cmd.fieldMask = StudioField_AllVideo;
				cmd.studio = next;

				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr), action);
				}
			}
			else if (action == "reset")
			{
				State st{};
				st.apiVersion = Version;
				st.structSize = sizeof(st);
				const Error stErr = cv1.getState(sizeof(st), &st);
				if (stErr != Error::Ok)
					return MakeErrorJson(ControlErrorMessage(stErr), ControlErrorName(stErr), action);

				Command cmd{};
				cmd.kind = CommandKind::ResetStudio;
				PopulateControlTokens(cmd, st);

				Result res{};
				const Error resErr = SubmitControlV1AndWait(cv1, cmd, res);
				if (resErr != Error::Ok)
				{
					const char* msg = res.message[0] ? res.message : ControlErrorMessage(resErr);
					return MakeErrorJson(msg, ControlErrorName(resErr), action);
				}
			}
			else if (action != "status")
			{
				return MakeErrorJson("Unknown studio action: " + action, "InvalidArgument", action);
			}

			if (action != "status")
			{
				StudioState post{};
				post.apiVersion = Version;
				post.structSize = sizeof(post);
				if (cv1.getStudio(sizeof(post), &post) == Error::Ok)
				{
					ss = post;
				}
			}

			const auto& l = ss.config.lighting;
			const auto& v = ss.config.video;
			return std::string("{\"ok\":true,\"action\":") + JStr(action) +
				",\"revision\":" + JUInt(ss.revision) +
				",\"lighting\":{\"enabled\":" + JBool(l.enabled != 0) +
				",\"actor_style\":" + JBool(l.actorStyle != 0) +
				",\"decal_enabled\":" + JBool(l.decalEnabled != 0) +
				",\"key_color\":[" + JNum(l.keyColor[0]) + "," + JNum(l.keyColor[1]) + "," + JNum(l.keyColor[2]) + "]" +
				",\"fill_color\":[" + JNum(l.fillColor[0]) + "," + JNum(l.fillColor[1]) + "," + JNum(l.fillColor[2]) + "]" +
				",\"rim_color\":[" + JNum(l.rimColor[0]) + "," + JNum(l.rimColor[1]) + "," + JNum(l.rimColor[2]) + "]" +
				",\"decal_tint\":[" + JNum(l.decalTint[0]) + "," + JNum(l.decalTint[1]) + "," + JNum(l.decalTint[2]) + "]" +
				",\"key_intensity\":" + JNum(l.keyIntensity) +
				",\"fill_intensity\":" + JNum(l.fillIntensity) +
				",\"rim_intensity\":" + JNum(l.rimIntensity) +
				",\"key_yaw\":" + JNum(l.keyYaw) +
				",\"key_pitch\":" + JNum(l.keyPitch) +
				",\"fill_yaw\":" + JNum(l.fillYaw) +
				",\"fill_pitch\":" + JNum(l.fillPitch) +
				",\"rim_yaw\":" + JNum(l.rimYaw) +
				",\"rim_pitch\":" + JNum(l.rimPitch) +
				",\"actor_intensity\":" + JNum(l.actorIntensity) +
				",\"rim_power\":" + JNum(l.rimPower) +
				",\"decal_intensity_scale\":" + JNum(l.decalIntensityScale) + "}" +
				",\"video\":{\"enabled\":" + JBool(v.enabled != 0) +
				",\"paused\":" + JBool(v.paused != 0) +
				",\"loop\":" + JBool(v.loop != 0) +
				",\"distance\":" + JNum(v.distance) +
				",\"width\":" + JNum(v.width) +
				",\"offset_x\":" + JNum(v.offsetX) +
				",\"offset_y\":" + JNum(v.offsetY) +
				",\"path\":" + JStr(v.path) + "}}";
		}

		static std::string PhysicsFieldsJson(const GakuPhysicsDiagnosticSnapshot& p)
		{
			return "\"version\":" + JUInt(p.version) +
				",\"requestedBackend\":" + JUInt(p.requested_backend) +
				",\"actualBackend\":" + JUInt(p.actual_backend) +
				",\"bridgeState\":" + JUInt(p.bridge_state) +
				",\"solvedBones\":" + JUInt(p.solved_bones) +
				",\"boundBones\":" + JUInt(p.bound_bones) +
				",\"bridgeFault\":" + JUInt(p.bridge_fault) +
				",\"actor\":" + JUInt(p.actor) +
				",\"sequence\":" + JUInt(p.sequence) +
				",\"unityFrame\":" + JNum(p.unity_frame) +
				",\"playbackState\":" + JNum(p.playback_state) +
				",\"clipTime\":" + JNum(p.clip_time) +
				",\"bodyCalls\":" + JUInt(p.body_calls) +
				",\"dispatchCalls\":" + JUInt(p.dispatch_calls) +
				",\"dispatchLastNs\":" + JUInt(p.dispatch_last_ns) +
				",\"dispatchMaxNs\":" + JUInt(p.dispatch_max_ns) +
				",\"fallbackCalls\":" + JUInt(p.fallback_calls) +
				",\"fallbackClamps\":" + JUInt(p.fallback_clamps) +
				",\"fallbackResets\":" + JUInt(p.fallback_resets) +
				",\"bridgePublishCalls\":" + JUInt(p.bridge_publish_calls) +
				",\"bridgeNativeCalls\":" + JUInt(p.bridge_native_calls) +
				",\"nativeSolverCalls\":" + JUInt(p.native_solver_calls) +
				",\"bridgeFailures\":" + JUInt(p.bridge_failures) +
				",\"bridgeExpiredSkips\":" + JUInt(p.bridge_expired_skips) +
				",\"bridgeIdentitySkips\":" + JUInt(p.bridge_identity_skips);
		}

		std::string HandleDiagPhysics(const jsonlite::Value& args)
		{
			int64_t requestedSlot = -1;
			bool hasRequestedSlot = false;
			if (const auto* si = FindAlias(args, "slot_index", "slotIndex"))
			{
				if (!IsFiniteInt(si, requestedSlot) || requestedSlot < 0)
					return MakeErrorJson("slot_index must be a non-negative integer", "InvalidArgument");
				hasRequestedSlot = true;
			}

			GakuMotionDiagnosticsServiceV1 diag{};
			if (!EnsureDiagnostics(diag) || !diag.getPhysicsSummary)
			{
				return MakeErrorJson("Diagnostics service unavailable", "Unavailable");
			}

			GakuMotionPhysicsDiagSummaryV1 summary{};
			summary.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			summary.structSize = sizeof(summary);
			const GakuStatus sumSt = diag.getPhysicsSummary(diag.context, &summary);
			if (sumSt != GAKU_OK)
			{
				return MakeErrorJson("getPhysicsSummary failed", "Failed");
			}

			if (summary.formationActive != 0)
			{
				std::string slotsJson = "[";
				bool firstSlot = true;
				bool foundRequested = false;
				GakuMotionPhysicsDiagSlotV1 requestedSlotView{};

				if (diag.getPhysicsSlot)
				{
					for (uint32_t i = 0; i < summary.slotCount; ++i)
					{
						GakuMotionPhysicsDiagSlotV1 slot{};
						slot.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
						slot.structSize = sizeof(slot);
						if (diag.getPhysicsSlot(diag.context, i, &slot) != GAKU_OK)
							continue;

						const bool hasDiag = (slot.available != 0 && slot.snapshot.actor != 0);
						const bool occupied = (slot.occupied != 0);
						if (hasRequestedSlot && static_cast<int64_t>(i) == requestedSlot && hasDiag)
						{
							foundRequested = true;
							requestedSlotView = slot;
						}
						if (!occupied && !hasDiag) continue;

						if (!firstSlot) slotsJson += ",";
						firstSlot = false;
						slotsJson += "{\"slotIndex\":" + JNum(static_cast<double>(slot.slotIndex)) +
							",\"occupied\":" + JBool(occupied) +
							",\"actorToken\":" + JUInt(slot.actorToken) +
							",\"character\":" + JStr(slot.character) +
							",\"displayName\":" + JStr(slot.displayName) +
							",\"physicsBackend\":" + JStr(slot.physicsBackend) +
							",\"reason\":" + JStr(slot.reason) +
							",\"available\":" + JBool(hasDiag) +
							"," + PhysicsFieldsJson(slot.snapshot) + "}";
					}
				}
				slotsJson += "]";

				if (foundRequested)
				{
					return "{\"ok\":true,\"available\":true,\"formationActive\":true"
						",\"selectedSlotIndex\":" + JNum(summary.selectedSlotIndex) +
						",\"primarySlotIndex\":" + JNum(static_cast<int>(requestedSlot)) +
						",\"reason\":" + JStr(requestedSlotView.reason) +
						"," + PhysicsFieldsJson(requestedSlotView.snapshot) +
						",\"slots\":" + slotsJson + "}";
				}
				if (summary.available != 0 && summary.primarySlotIndex >= 0 && summary.primary.actor != 0)
				{
					return "{\"ok\":true,\"available\":true,\"formationActive\":true"
						",\"selectedSlotIndex\":" + JNum(summary.selectedSlotIndex) +
						",\"primarySlotIndex\":" + JNum(summary.primarySlotIndex) +
						",\"reason\":" + JStr(summary.reason) +
						"," + PhysicsFieldsJson(summary.primary) +
						",\"slots\":" + slotsJson + "}";
				}
				return "{\"ok\":false,\"available\":false,\"formationActive\":true"
					",\"selectedSlotIndex\":" + JNum(summary.selectedSlotIndex) +
					",\"reason\":" + JStr(summary.reason[0] ? summary.reason : "no_physics_snapshot_for_actor") +
					",\"slots\":" + slotsJson + "}";
			}

			if (summary.available == 0 || summary.primary.actor == 0)
			{
				return std::string("{\"ok\":false,\"available\":false,\"formationActive\":false,\"reason\":") +
					JStr(summary.reason[0] ? summary.reason : "no_physics_snapshot_for_actor") + "}";
			}
			return "{\"ok\":true,\"available\":true,\"formationActive\":false"
				",\"reason\":" + JStr(summary.reason) +
				"," + PhysicsFieldsJson(summary.primary) + "}";
		}

		static bool ParseWristMeshRequest(const jsonlite::Value& value, WristMeshRequest& request)
		{
			if (!value.IsObject()) return false;
			for (const auto& member : value.objectMembers)
				if (member.first != "side" && member.first != "renderer" && member.first != "mesh" &&
				    member.first != "vertex_count" && member.first != "indices" && member.first != "surface_probe"
				)
					return false;
			const auto* side = value.Find("side");
			if (!side || !side->IsString() || (side->stringValue != "left" && side->stringValue != "right")) return false;
			request.right = side->stringValue == "right";
			const auto* renderer = value.Find("renderer");
			const auto* mesh = value.Find("mesh");
			const auto* count = value.Find("vertex_count");
			const auto* indices = value.Find("indices");
			const auto* surface = value.Find("surface_probe");
			if (surface && !surface->IsBool()) return false;
			request.surfaceProbe = surface && surface->boolValue;
			if (!renderer && !mesh && !count && !indices && !request.surfaceProbe) return true;
			const auto validName = [](const jsonlite::Value* name) {
				return name && name->IsString() && !name->stringValue.empty() && name->stringValue.size() <= 128;
			};
			double number = 0;
			if (!validName(renderer) || !validName(mesh) || !IsFiniteNumber(count, number) ||
			    number < 1 || number > 80000 || number != std::floor(number))
				return false;
			request.renderer = renderer->stringValue;
			request.mesh = mesh->stringValue;
			request.vertexCount = static_cast<int>(number);
			if (!indices) return true;
			if (!indices->IsArray() || indices->arrayItems.empty() || indices->arrayItems.size() > 128) return false;
			for (const auto& index : indices->arrayItems)
			{
				if (!IsFiniteNumber(&index, number) || number < 0 || number >= request.vertexCount ||
				    number != std::floor(number))
					return false;
				const int parsed = static_cast<int>(number);
				if (std::find(request.indices.begin(), request.indices.end(), parsed) != request.indices.end()) return false;
				request.indices.push_back(parsed);
			}
			return true;
		}

		std::string HandleDiagAux(const jsonlite::Value& args)
		{
			for (const auto& member : args.objectMembers)
				if (member.first != "action" && member.first != "slot_index" && member.first != "filter" && member.first != "wrist_mesh")
					return MakeErrorJson("Unrecognized auxiliary pose argument", "InvalidArgument");
			bool arm = false;
			if (const auto* action = args.Find("action"))
			{
				if (!action->IsString() || (action->stringValue != "arm" && action->stringValue != "read"))
					return MakeErrorJson("action must be arm or read", "InvalidArgument");
				arm = action->stringValue == "arm";
			}
			const auto* slot = args.Find("slot_index");
			const auto* filter = args.Find("filter");
			const auto* wristMesh = args.Find("wrist_mesh");
			if (!arm && (slot || filter || wristMesh))
				return MakeErrorJson("slot_index, filter and wrist_mesh are accepted only when arming", "InvalidArgument");

			int32_t requestedSlot = -1;
			if (slot)
			{
				double number = 0;
				if (!IsFiniteNumber(slot, number) || number < 0 ||
					number > (std::numeric_limits<int32_t>::max)() || number != std::floor(number))
					return MakeErrorJson("slot_index must be a non-negative 32-bit integer", "InvalidArgument");
				requestedSlot = static_cast<int32_t>(number);
			}
			if (filter && (!filter->IsString() || filter->stringValue.size() > 64))
				return MakeErrorJson("filter must be a string of at most 64 UTF-8 bytes", "InvalidArgument");
			const std::string filterValue = filter ? filter->stringValue : std::string{};
			if (wristMesh)
			{
				if (!filterValue.empty())
					return MakeErrorJson("Omit filter when arming wrist_mesh so all pose channels are captured", "InvalidArgument");
				if (!hooks_.armWristMesh)
					return MakeErrorJson("Wrist mesh diagnostic build required", "Unavailable");
				WristMeshRequest request;
				if (!ParseWristMeshRequest(*wristMesh, request))
					return MakeErrorJson("Invalid wrist_mesh request. Specify side and optional exact renderer, mesh, vertex_count and indices. surface_probe requires the exact renderer, mesh and vertex_count.", "InvalidArgument");
				return hooks_.armWristMesh(requestedSlot, filterValue, std::move(request));
			}
			if (!hooks_.readAuxPose)
				return MakeErrorJson("Auxiliary pose probe unavailable", "Unavailable");
			return hooks_.readAuxPose(arm, requestedSlot, filterValue);
		}

		std::string HandleDiagFace(const jsonlite::Value& args)
		{
			bool onlyActive = true;
			if (const auto* v = FindAlias(args, "only_active", "onlyActive"))
			{
				if (!v->IsBool()) return MakeErrorJson("only_active must be a boolean", "InvalidArgument");
				onlyActive = v->boolValue;
			}
			bool onlyDiff = false;
			if (const auto* v = FindAlias(args, "only_diff", "onlyDiff"))
			{
				if (!v->IsBool()) return MakeErrorJson("only_diff must be a boolean", "InvalidArgument");
				onlyDiff = v->boolValue;
			}
			float eps = 0.0001f;
			if (const auto* v = args.Find("eps"))
			{
				double d = 0.0;
				if (!IsFiniteNumber(v, d) || d < 0.0)
					return MakeErrorJson("eps must be a non-negative finite number", "InvalidArgument");
				eps = static_cast<float>(d);
			}
			std::string filter;
			if (const auto* v = args.Find("filter"))
			{
				if (!v->IsString()) return MakeErrorJson("filter must be a string", "InvalidArgument");
				filter = v->stringValue;
			}
			uint32_t limit = 64u;
			if (const auto* v = args.Find("limit"))
			{
				int64_t lv = 0;
				if (!IsFiniteInt(v, lv) || lv < 1)
					return MakeErrorJson("limit must be a positive integer", "InvalidArgument");
				limit = static_cast<uint32_t>((std::min)(lv, static_cast<int64_t>(GAKU_FACE_DIAGNOSTICS_CAPACITY)));
			}
			int64_t requestedSlot = -1;
			bool hasRequestedSlot = false;
			if (const auto* si = FindAlias(args, "slot_index", "slotIndex"))
			{
				if (!IsFiniteInt(si, requestedSlot) || requestedSlot < 0)
					return MakeErrorJson("slot_index must be a non-negative integer", "InvalidArgument");
				hasRequestedSlot = true;
			}

			GakuMotionDiagnosticsServiceV1 diag{};
			if (!EnsureDiagnostics(diag) || !diag.readFaceDiagnostics)
			{
				return MakeErrorJson("Diagnostics service unavailable", "Unavailable");
			}

			GakuMotionFaceDiagQueryV1 query{};
			query.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			query.structSize = sizeof(query);
			query.slotIndex = hasRequestedSlot ? static_cast<int32_t>(requestedSlot) : -1;
			query.onlyActive = onlyActive ? 1u : 0u;
			query.onlyDiff = onlyDiff ? 1u : 0u;
			query.eps = eps;
			query.limit = limit;
			std::snprintf(query.filter, sizeof(query.filter), "%s", filter.c_str());

			GakuMotionFaceDiagHeaderV1 header{};
			header.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			header.structSize = sizeof(header);
			std::vector<GakuFaceChannelDiagnostic> channels(limit);

			const GakuStatus st = diag.readFaceDiagnostics(
				diag.context, &query, &header, limit, channels.data());
			if (st != GAKU_OK)
			{
				return MakeErrorJson("readFaceDiagnostics failed",
				                     st == GAKU_E_CONFLICT ? "WrongThread" : "Failed");
			}

			if (header.available == 0)
			{
				return std::string("{\"ok\":false,\"available\":false,\"reason\":") +
					JStr(header.reason[0] ? header.reason : "no_face_snapshot_for_actor") + "}";
			}

			const uint32_t emitted = (std::min)(header.emittedCount, static_cast<uint32_t>(channels.size()));
			std::string channelsJson = "[";
			for (uint32_t i = 0; i < emitted; ++i)
			{
				const auto& ch = channels[i];
				if (i > 0) channelsJson += ",";
				channelsJson += "{\"name\":" + JStr(ch.name) +
					",\"index\":" + JNum(ch.index) +
					",\"target\":" + JNum(ch.target) +
					",\"before\":" + JNum(ch.before) +
					",\"after\":" + JNum(ch.after) + "}";
			}
			channelsJson += "]";

			return "{\"ok\":true,\"available\":true"
				",\"status\":" + JUInt(header.status) +
				",\"channelCount\":" + JUInt(header.totalChannelCount) +
				",\"sequence\":" + JUInt(header.sequence) +
				",\"unityFrame\":" + JNum(header.unityFrame) +
				",\"playbackState\":" + JNum(header.playbackState) +
				",\"clipTime\":" + JNum(header.clipTime) +
				",\"actor\":" + JUInt(header.actor) +
				",\"slotIndex\":" + JNum(header.resolvedSlotIndex) +
				",\"channels\":" + channelsJson +
				",\"matchedCount\":" + JUInt(header.matchedCount) +
				",\"truncated\":" + JBool(header.truncated != 0) + "}";
		}

		std::string HandleDiagBurst(const jsonlite::Value& args)
		{
			bool dumpTrace = false;
			if (const auto* dt = FindAlias(args, "dump_trace", "dumpTrace"))
			{
				if (!dt->IsBool()) return MakeErrorJson("dump_trace must be a boolean", "InvalidArgument");
				dumpTrace = dt->boolValue;
			}

			GakuMotionDiagnosticsServiceV1 diag{};
			if (!EnsureDiagnostics(diag) || !diag.getBurstSummary)
			{
				return MakeErrorJson("Diagnostics service unavailable", "Unavailable");
			}

			GakuMotionBurstSummaryV1 summary{};
			summary.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
			summary.structSize = sizeof(summary);
			if (diag.getBurstSummary(diag.context, &summary) != GAKU_OK)
			{
				return MakeErrorJson("getBurstSummary failed", "Failed");
			}

			bool traceDumped = false;
			int traceResult = GBB_E_UNAVAILABLE;
			std::string tracePathUtf8;
			if (dumpTrace && diag.dumpBurstTrace)
			{
				char pathBuf[512]{};
				const GakuStatus dumpSt = diag.dumpBurstTrace(
					diag.context, nullptr, static_cast<uint32_t>(sizeof(pathBuf)), pathBuf);
				tracePathUtf8 = pathBuf;
				traceDumped = (dumpSt == GAKU_OK);
				traceResult = traceDumped ? GBB_OK : (dumpSt == GAKU_E_UNAVAILABLE ? GBB_E_UNAVAILABLE : -1);
			}

			auto statusFields = [](const GbbStatus& st, const GbbPerf& perf, const std::string& reason) -> std::string
			{
				return "\"state\":" + JUInt(st.state) +
					",\"stateName\":" + JStr(BurstStateName(st.state)) +
					",\"reason\":" + JStr(reason) +
					",\"fault\":" + JBool(st.injection_fault != 0 || st.state == GBB_STATE_FAULTED) +
					",\"injectionFault\":" + JUInt(st.injection_fault) +
					",\"writes\":" + JUInt(st.writes) +
					",\"injected\":" + JBool(st.injected != 0) +
					",\"actor\":" + JUInt(reinterpret_cast<uintptr_t>(st.actor)) +
					",\"sequence\":" + JUInt(st.sequence) +
					",\"generation\":" + JUInt(st.generation) +
					",\"matchedPasses\":" + JUInt(st.matched_passes) +
					",\"failedPasses\":" + JUInt(st.failed_passes) +
					",\"swingCalls\":" + JUInt(st.swing_calls) +
					",\"sourceFrame\":" + JNum(st.source_frame) +
					",\"clipTime\":" + JNum(st.clip_time) +
					",\"deltaTime\":" + JNum(st.delta_time) +
					",\"profile\":" + JStr(st.profile) +
					",\"detail\":" + JStr(st.detail) +
					",\"publishCalls\":" + JUInt(perf.publish_calls) +
					",\"nativePasses\":" + JUInt(perf.native_passes) +
					",\"solverCalls\":" + JUInt(perf.solver_calls) +
					",\"expiredSkips\":" + JUInt(perf.expired_skips) +
					",\"identitySkips\":" + JUInt(perf.identity_skips);
			};

			std::string slotsJson = "[";
			if (diag.getBurstSlot)
			{
				bool first = true;
				for (uint32_t i = 0; i < summary.multiSlotCount; ++i)
				{
					GakuMotionBurstSlotV1 ms{};
					ms.abiVersion = GAKU_MOTION_DIAGNOSTICS_VERSION;
					ms.structSize = sizeof(ms);
					if (diag.getBurstSlot(diag.context, i, &ms) != GAKU_OK)
						continue;
					if (!first) slotsJson += ",";
					first = false;
					slotsJson += "{\"slotIndex\":" + JNum(static_cast<double>(ms.slotIndex)) +
						",\"token\":" + JUInt(ms.token) +
						",\"faulted\":" + JBool(ms.faulted != 0) +
						",\"outstanding\":" + JBool(ms.outstanding != 0) +
						",\"minimumFrame\":" + JNum(ms.minimumFrame) +
						"," + statusFields(ms.status, ms.perf, ms.reason) + "}";
				}
			}
			slotsJson += "]";

			const bool useMulti = (summary.multiMode != 0);
			std::string json = "{\"ok\":true,\"available\":" + JBool(summary.available != 0) +
				",\"mode\":" + JStr(useMulti ? "multi" : "single") +
				",\"beforeQuartz\":" + JBool(summary.beforeQuartz != 0) +
				",\"sleeveDiagnostics\":" + JBool(summary.sleeveDiagnostics != 0) +
				",\"requestedBackend\":" + JNum(summary.requestedBackend) +
				",\"actualBackend\":" + JNum(summary.actualBackend) +
				"," + statusFields(summary.primaryStatus, summary.primaryPerf, summary.primaryReason) +
				",\"multiReason\":" + JStr(summary.multiReason) +
				",\"multiHasCaptureInput\":" + JBool(summary.multiHasCaptureInput != 0) +
				",\"singleReason\":" + JStr(summary.singleReason) +
				",\"singleHasCaptureInput\":" + JBool(summary.singleHasCaptureInput != 0) +
				",\"slots\":" + slotsJson +
				",\"single\":{" + statusFields(summary.singleStatus, summary.singlePerf, summary.singleReason) + "}";
			if (dumpTrace)
			{
				json += ",\"traceDumped\":" + JBool(traceDumped) +
					",\"traceResult\":" + JNum(traceResult) +
					",\"tracePath\":" + JStr(tracePathUtf8);
			}
			json += "}";
			return json;
		}

		AdapterHooks hooks_;
		mutable std::mutex connectMutex_;
		mutable std::mutex servicesMutex_;
		mutable std::mutex leaseMutex_;
		GakuAutoToolsRegistryV1 registry_{};
		control::v1::Api controlV1_{};
		scene_nodes::v1::Api sceneNodes_{};
		GakuMotionActorService actor_{};
		GakuMotionClockServiceV1 clock_{};
		GakuMotionDiagnosticsServiceV1 diagnostics_{};
		std::atomic<bool> connected_{false};
		std::atomic<bool> shuttingDown_{false};
		std::atomic<uint64_t> tickCounter_{0};
		std::atomic<uint64_t> nextRetryTick_{0};
		uint64_t sceneNodesLease_{0};
		uint64_t sceneNodesRevision_{0};
	};
} // namespace GakuMotion::autotools
