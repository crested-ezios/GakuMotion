#pragma once

#include "GkMotionData.hpp"
#include "GkRestoreChecks.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace GakuMotion
{
	inline bool CameraFinite(const Vector3& v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	// Unity forward is +Z. Preserve the supplied up direction (including roll).
	inline Quaternion CameraLookRotation(Vector3 forward, Vector3 up = {0, 1, 0})
	{
		auto normalize = [](Vector3 v)
		{
			float n = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
			return n > 1e-6f ? Vector3{v.x / n, v.y / n, v.z / n} : Vector3{};
		};
		auto cross = [](Vector3 a, Vector3 b)
		{
			return Vector3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
		};
		forward = normalize(forward);
		if (forward.x == 0 && forward.y == 0 && forward.z == 0) return Quaternion::Identity();
		Vector3 right = normalize(cross(up, forward));
		if (right.x == 0 && right.y == 0 && right.z == 0)
			right = normalize(cross({0, 0, 1}, forward));
		up = cross(forward, right);
		float m00 = right.x, m01 = up.x, m02 = forward.x;
		float m10 = right.y, m11 = up.y, m12 = forward.y;
		float m20 = right.z, m21 = up.z, m22 = forward.z;
		Quaternion q;
		float trace = m00 + m11 + m22;
		if (trace > 0)
		{
			float s = std::sqrt(trace + 1) * 2;
			q = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, s / 4};
		}
		else if (m00 > m11 && m00 > m22)
		{
			float s = std::sqrt(1 + m00 - m11 - m22) * 2;
			q = {s / 4, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
		}
		else if (m11 > m22)
		{
			float s = std::sqrt(1 + m11 - m00 - m22) * 2;
			q = {(m01 + m10) / s, s / 4, (m12 + m21) / s, (m02 - m20) / s};
		}
		else
		{
			float s = std::sqrt(1 + m22 - m00 - m11) * 2;
			q = {(m02 + m20) / s, (m12 + m21) / s, s / 4, (m10 - m01) / s};
		}
		return q.Normalized();
	}

	// Rate is the fraction of remaining error removed in 1/60 second, not a
	// fraction of displacement from the capture pose. Compensate for tick rate.
	inline float CameraFollowAlpha(float rate, float dt)
	{
		if (!std::isfinite(dt) || dt <= 0.0f || rate <= 0.0f) return 0.0f;
		if (rate >= 1.0f) return 1.0f;
		return -std::expm1(std::log1p(-rate) * (60.0f * dt));
	}

	struct CameraFrame
	{
		Vector3 position;
		Quaternion rotation;
		float fov{45};
		float orthographicSize{2};
		uint32_t flags{0}; // bit 0: orthographic; bit 1: cut from preceding sample
	};

	static_assert(sizeof(CameraFrame) == 40);

	struct CameraProjectionSample
	{
		bool physical{false};
		float focalLengthMm{0}, sensorWidthMm{0}, sensorHeightMm{0};
		float gateFittedFov{0}, projectionFov{0};
	};

	struct CameraFocusSample
	{
		float targetDepth{0}, profileDepth{0}, aperture{0};
		bool locked{false}, overrideState{false};
	};

	inline float CameraSubjectDepth(const CameraFrame& frame, Vector3 subject)
	{
		if (!CameraFinite(frame.position) || !CameraFinite(subject)) return 0;
		const float norm = Quaternion::Dot(frame.rotation, frame.rotation);
		if (!std::isfinite(norm) || norm < 1e-8f) return 0;
		const Vector3 forward = frame.rotation.Normalized().Rotate({0, 0, 1});
		const Vector3 delta = subject - frame.position;
		const float depth = delta.x * forward.x + delta.y * forward.y + delta.z * forward.z;
		return std::isfinite(depth) && depth > 0.05f ? depth : 0;
	}

	inline constexpr float kCameraDegreesPerRadian = 57.29577951308232f;

	inline float CameraFocalLengthMm(float verticalFov, float gateHeightMm)
	{
		if (!(verticalFov > 0 && verticalFov < 180 && std::isfinite(gateHeightMm) && gateHeightMm > 0)) return 0;
		return gateHeightMm / (2 * std::tan(verticalFov / (2 * kCameraDegreesPerRadian)));
	}

	inline float CameraGateHeightMm(float verticalFov, float focalLengthMm)
	{
		if (!(verticalFov > 0 && verticalFov < 180 && std::isfinite(focalLengthMm) && focalLengthMm > 0)) return 0;
		return focalLengthMm * (2 * std::tan(verticalFov / (2 * kCameraDegreesPerRadian)));
	}

	inline float CameraVerticalFovFromScale(float m11)
	{
		return std::isfinite(m11) && m11 > 0 ? 2 * std::atan(1 / m11) * kCameraDegreesPerRadian : 0;
	}

	class CameraTrack
	{
	public:
		float fps{60};
		std::vector<CameraFrame> frames;
		std::string error;

		bool Load(const std::string& path)
		{
			frames.clear();
			error.clear();
			std::ifstream in(MotionPathFromUtf8(path), std::ios::binary | std::ios::ate);
			auto fail = [&](const char* message)
			{
				error = message;
				return false;
			};
			if (!in) return fail("camera file unavailable");
			const auto length = in.tellg();
			in.seekg(0);
			char magic[8]{};
			uint32_t version = 0, count = 0;
			in.read(magic, 8);
			in.read(reinterpret_cast<char*>(&version), 4);
			in.read(reinterpret_cast<char*>(&fps), 4);
			in.read(reinterpret_cast<char*>(&count), 4);
			if (!in || std::memcmp(magic, "GKCAM\0\0\0", 8) != 0 || version != 1)
				return fail("unsupported camera header");
			if (!std::isfinite(fps) || fps <= 0 || fps > 240 || count == 0 || count > 1000000 ||
				length != static_cast<std::streamoff>(20ull + 40ull * count))
				return fail("invalid camera length or sample rate");
			std::vector<CameraFrame> next(count);
			in.read(reinterpret_cast<char*>(next.data()), 40ull * count);
			for (auto& f : next)
			{
				float norm = Quaternion::Dot(f.rotation, f.rotation);
				if (!CameraFinite(f.position) || !std::isfinite(norm) || norm < 1e-8f ||
					!std::isfinite(f.fov) || f.fov < 1 || f.fov > 179 ||
					!std::isfinite(f.orthographicSize) || f.orthographicSize <= 0 || (f.flags & ~3u))
					return fail("invalid camera sample");
				f.rotation = f.rotation.Normalized();
			}
			frames = std::move(next);
			return true;
		}

		bool Sample(float seconds, CameraFrame& out) const
		{
			if (frames.empty() || !std::isfinite(seconds)) return false;
			float frame = std::clamp(seconds * fps, 0.0f, static_cast<float>(frames.size() - 1));
			size_t a = static_cast<size_t>(frame), b = std::min(a + 1, frames.size() - 1);
			float t = frame - static_cast<float>(a);
			out = frames[a];
			if (frames[b].flags & 2u) return true;
			out.position = Vector3::Lerp(out.position, frames[b].position, t);
			out.rotation = Quaternion::Slerp(out.rotation, frames[b].rotation, t);
			out.fov += (frames[b].fov - out.fov) * t;
			out.orthographicSize += (frames[b].orthographicSize - out.orthographicSize) * t;
			return true;
		}
	};

	enum class CameraMode : int { Track = 0, Hold = 1, Follow = 2 };
	enum class FollowBehavior : int { LookAt = 0, FollowMove = 1 };
	enum class CameraFollowTarget : int { Hips = 0, Chest = 1, Head = 2 };
	enum class StudioFocusMode : int { Native = 0, Eyes = 1, Head = 2, FixedDistance = 3 };

	inline const char* CameraFollowTargetName(CameraFollowTarget target)
	{
		switch (target)
		{
		case CameraFollowTarget::Hips: return "hips";
		case CameraFollowTarget::Chest: return "chest";
		case CameraFollowTarget::Head: return "head";
		}
		return "unknown";
	}

	inline const char* CameraFollowTargetLabel(CameraFollowTarget target)
	{
		switch (target)
		{
		case CameraFollowTarget::Hips: return "髋部";
		case CameraFollowTarget::Chest: return "胸部";
		case CameraFollowTarget::Head: return "头部";
		}
		return "未知部位";
	}

	inline int CameraFollowTargetBoneId(CameraFollowTarget target)
	{
		switch (target)
		{
		case CameraFollowTarget::Hips: return 0;
		case CameraFollowTarget::Chest: return 8;
		case CameraFollowTarget::Head: return 10;
		}
		return -1;
	}

	struct CameraModeTransform
	{
		Vector3 position{0.0f, 0.0f, 0.0f};
		Vector3 rotation{0.0f, 0.0f, 0.0f}; // Local Euler degrees (XYZ: Pitch, Yaw, Roll)

		bool IsValid() const
		{
			return CameraFinite(position) && CameraFinite(rotation) &&
				   std::fabs(rotation.x) <= 360.0f &&
				   std::fabs(rotation.y) <= 360.0f &&
				   std::fabs(rotation.z) <= 360.0f;
		}

		bool operator==(const CameraModeTransform& b) const
		{
			return position.x == b.position.x && position.y == b.position.y && position.z == b.position.z &&
				   rotation.x == b.rotation.x && rotation.y == b.rotation.y && rotation.z == b.rotation.z;
		}
	};

	struct CameraSettings
	{
		bool enabled{true};
		CameraMode mode{CameraMode::Track};
		FollowBehavior followBehavior{FollowBehavior::FollowMove};
		CameraFollowTarget followTarget{CameraFollowTarget::Hips};
		int followSlotIndex{-1}; // -1 = all active actors (group center); 0..N-1 = specific formation slot
		bool followActor{false}; // also translate the VMD path with the selected actor
		bool followPlacementYaw{false}; // rotate the camera with the primary actor placement yaw
		bool limitToScene{false};
		Vector3 boundsMin{-5, 0.05f, -5}, boundsMax{5, 5, 5}; // world-space AABB, opt-in
		Vector3 followOffset{0, 0.6f, 3}, targetOffset{0, 0.4f, 0}; // captured hips camera offset / selected part aim offset
		Vector3 vmdOffset{0, 0, 0}; // initial offset in actor coordinate frame (e.g. height adjustment for shorter idols)
		float vmdRangeScale{1.0f}; // optical FOV scale by default, or actor-local orbit scale when vmdScaleAroundActor is true
		bool vmdScaleAroundActor{false}; // false = optical zoom (scale FOV), true = scale position around {0, 1, 0}
		Vector3 followFactor{1.0f, 1.0f, 1.0f}; // captured camera-local X/Y/Z displacement fractions
		Vector3 followRate{0.1f, 0.1f, 0.1f}; // per-axis response at 60 Hz: 0 freezes, 1 tracks immediately
		float followFov{45};
		bool srpFinalOverwriteFallback{false};
		int actorShadowExperimentMode{0}; // 0: Default, 1: Anchor near actor, 2: Bypass
		StudioFocusMode studioFocusMode{StudioFocusMode::Eyes};
		float studioFocusDistance{2.0f}; // Meters along the camera axis.

		CameraModeTransform transformTrack{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
		CameraModeTransform transformFollowMove{{0.0f, 0.6f, 3.0f}, {0.0f, 0.0f, 0.0f}};
		CameraModeTransform transformLookAt{{0.0f, 0.6f, 3.0f}, {0.0f, 0.0f, 0.0f}};
		bool usePerModeTransforms{false};

		static CameraModeTransform DefaultTrackTransform() { return {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}}; }
		static CameraModeTransform DefaultFollowMoveTransform() { return {{0.0f, 0.6f, 3.0f}, {0.0f, 0.0f, 0.0f}}; }
		static CameraModeTransform DefaultLookAtTransform() { return {{0.0f, 0.6f, 3.0f}, {0.0f, 0.0f, 0.0f}}; }

		CameraModeTransform EffectiveTrackTransform() const
		{
			if (usePerModeTransforms) return transformTrack;
			return {vmdOffset, transformTrack.rotation};
		}

		CameraModeTransform EffectiveFollowMoveTransform() const
		{
			if (usePerModeTransforms) return transformFollowMove;
			return {followOffset, transformFollowMove.rotation};
		}

		CameraModeTransform EffectiveLookAtTransform() const
		{
			if (usePerModeTransforms) return transformLookAt;
			return {followOffset, transformLookAt.rotation};
		}

		bool IsValid() const
		{
			const int modeValue = static_cast<int>(mode);
			const int followBehaviorValue = static_cast<int>(followBehavior);
			const int focusModeValue = static_cast<int>(studioFocusMode);
			return modeValue >= 0 && modeValue <= 2 && followBehaviorValue >= 0 && followBehaviorValue <= 1 &&
				CameraFollowTargetBoneId(followTarget) >= 0 &&
				followSlotIndex >= -1 &&
				CameraFinite(boundsMin) && CameraFinite(boundsMax) &&
				boundsMin.x <= boundsMax.x && boundsMin.y <= boundsMax.y && boundsMin.z <= boundsMax.z &&
				CameraFinite(followOffset) && CameraFinite(targetOffset) &&
				CameraFinite(vmdOffset) && std::isfinite(vmdRangeScale) && vmdRangeScale >= 0.3f && vmdRangeScale <= 1.0f &&
				CameraFinite(followFactor) &&
				followFactor.x >= 0.0f && followFactor.x <= 1.0f &&
				followFactor.y >= 0.0f && followFactor.y <= 1.0f &&
				followFactor.z >= 0.0f && followFactor.z <= 1.0f &&
				CameraFinite(followRate) &&
				followRate.x >= 0.0f && followRate.x <= 1.0f &&
				followRate.y >= 0.0f && followRate.y <= 1.0f &&
				followRate.z >= 0.0f && followRate.z <= 1.0f &&
				std::isfinite(followFov) && followFov >= 1 && followFov <= 179 &&
				actorShadowExperimentMode >= 0 && actorShadowExperimentMode <= 2 &&
				focusModeValue >= 0 && focusModeValue <= 3 && std::isfinite(studioFocusDistance) &&
				studioFocusDistance >= 0.1f && studioFocusDistance <= 50.0f &&
				transformTrack.IsValid() &&
				transformFollowMove.IsValid() &&
				transformLookAt.IsValid();
		}

		bool operator==(const CameraSettings& b) const
		{
			auto same = [](Vector3 a, Vector3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
			return enabled == b.enabled && mode == b.mode && followBehavior == b.followBehavior && followTarget == b.followTarget &&
				followSlotIndex == b.followSlotIndex &&
				followActor == b.followActor && followPlacementYaw == b.followPlacementYaw &&
				limitToScene == b.limitToScene && same(boundsMin, b.boundsMin) && same(boundsMax, b.boundsMax) &&
				same(followOffset, b.followOffset) && same(targetOffset, b.targetOffset) &&
				same(vmdOffset, b.vmdOffset) && vmdRangeScale == b.vmdRangeScale &&
				vmdScaleAroundActor == b.vmdScaleAroundActor &&
				same(followFactor, b.followFactor) && same(followRate, b.followRate) && followFov == b.followFov &&
				srpFinalOverwriteFallback == b.srpFinalOverwriteFallback &&
				actorShadowExperimentMode == b.actorShadowExperimentMode &&
				studioFocusMode == b.studioFocusMode && studioFocusDistance == b.studioFocusDistance &&
				transformTrack == b.transformTrack &&
				transformFollowMove == b.transformFollowMove &&
				transformLookAt == b.transformLookAt &&
				usePerModeTransforms == b.usePerModeTransforms;
		}
	};

	struct CameraStageAnchor
	{
		bool valid{false};
		Vector3 origin{};
		Quaternion rotation{Quaternion::Identity()};
	};

	// Pure controller: Unity access is supplied by the plugin, only on the main thread.
	// An active session includes Pause, so a paused MMD frame cannot be moved manually.
	class CameraController
	{
	public:
		CameraSettings settings;
		CameraTrack track;
		void* camera{nullptr};
		void* transform{nullptr};
		void* actor{nullptr};
		CameraFrame saved, desired;
		Vector3 origin, followOrigin;
		Quaternion originRotation;
		bool owned{false};
		bool handoffSuspended{false};
		bool captureCheckEnforced{false}, captureRestorePending{false};
		bool followCaptured{false};
		uint64_t authorityLeaseId{0};
		uint64_t authorityEpoch{0};
		uint64_t pendingHandoffLeaseId{0};
		std::string loadedDirectory;

		void* (*fnGetCamera)(){nullptr};
		void* (*fnGetTransform)(void*){nullptr};
		bool (*fnAlive)(void*){nullptr};
		bool (*fnRead)(void*, void*, CameraFrame&){nullptr};
		bool (*fnReadProjection)(void*, CameraProjectionSample&){nullptr};
		bool (*fnReadFocus)(void*, CameraFocusSample&){nullptr};
		void (*fnWrite)(void*, void*, const CameraFrame&){nullptr};
		void (*fnWriteOverrides)(void*, void*, const CameraFrame&){nullptr};
		// Restore the Unity output without applying any new rig or focus overrides.
		void (*fnRestore)(void*, void*, const CameraFrame&){nullptr};
		bool (*fnActorPose)(void*, Vector3&, Quaternion&, Vector3&){nullptr};
		// Read only on the Unity-thread tick; Hips already comes from fnActorPose.
		bool (*fnFollowTarget)(void*, CameraFollowTarget, Vector3&){nullptr};
		void (*fnReleaseVcam)(bool){nullptr};
		// Includes virtual-camera/brain/focus mutations beyond CameraFrame.
		CaptureRestoreStatus (*fnReleaseVcamForCapture)(){nullptr};
		CaptureRestoreStatus (*fnReleaseVcamForHandoff)(){nullptr};
		void (*fnWriteFovFallback)(void*, float){nullptr};
		bool (*fnAcquireAuthority)(void* camera, uint64_t& outLeaseId, uint64_t& outEpoch){nullptr};
		void (*fnReleaseAuthority)(uint64_t leaseId, bool restoreNative){nullptr};
		void (*fnConfirmAuthorityRelease)(uint64_t leaseId, int32_t status){nullptr};
		bool (*fnGetAuthorityLeaseState)(uint64_t leaseId, uint32_t& outState, uint64_t& outEpoch){nullptr};
		bool (*fnSubmitAuthority)(uint64_t leaseId, const CameraFrame& desired){nullptr};

		struct Snapshot
		{
			CameraSettings settings;
			bool owned{false}, hasTrack{false};
			std::string error;
			bool available{false};
			Vector3 position;
			float fov{45};
			std::string followTargetError;
		};

		Snapshot ReadSnapshot() const
		{
			std::lock_guard lock(snapshotMutex_);
			return snapshot_;
		}

		void Publish()
		{
			std::lock_guard lock(snapshotMutex_);
			snapshot_ = {
				settings, owned, !track.frames.empty(), track.error,
				fnGetCamera && fnGetTransform && fnAlive && fnRead && fnWrite && fnActorPose,
				desired.position, desired.fov, followTargetError_
			};
		}

		void Release(bool restore = true)
		{
			if (restore && captureCheckEnforced) { ReleaseForCapture(); return; }
			const bool wasOwned = owned;
			owned = false;
			handoffSuspended = false;
			pendingHandoffLeaseId = 0;
			const auto restoreOutput = fnRestore ? fnRestore : fnWrite;
			const bool hasAuthorityRelease = (authorityLeaseId != 0 && fnReleaseAuthority);
			// Destroyed cameras are never written during a scene transition.
			// When Camera Authority owns the baseline, defer output restoration to fnReleaseAuthority
			// to avoid a double-write or overwriting the true native baseline with a handoff pose.
			if (wasOwned && restore && !hasAuthorityRelease && fnAlive && fnAlive(camera) && fnAlive(transform) && restoreOutput)
				restoreOutput(camera, transform, saved);
			if (fnReleaseVcam) fnReleaseVcam(restore);
			if (hasAuthorityRelease)
			{
				fnReleaseAuthority(authorityLeaseId, restore);
			}
			authorityLeaseId = 0;
			ownedGroupMode_ = false;
			captureRestorePending = outputRestorePending_ = false;
			camera = transform = actor = nullptr;
			followCaptured = false;
			followLocal_ = {};
			lastFollowFrame_ = 0;
			followTargetError_.clear();
			hasLastStageAnchor_ = false;
			lastStageAnchorOrigin_ = {};
			lastStageAnchorRot_ = Quaternion::Identity();
			Publish();
		}

		void ReleaseIfOwned()
		{
			// Idle ticks cannot reclaim a camera that has already been handed back.
			if (owned) Release();
		}

		bool ReleaseForHandoff(uint64_t leaseId)
		{
			if (leaseId == 0) leaseId = authorityLeaseId;
			owned = false;
			handoffSuspended = true;
			CaptureRestoreStatus extra{false, true};
			try
			{
				if (fnReleaseVcamForHandoff) extra = fnReleaseVcamForHandoff();
				else if (fnReleaseVcamForCapture) extra = fnReleaseVcamForCapture();
				else if (fnReleaseVcam) fnReleaseVcam(true);
			}
			catch (...) { extra.confirmed = false; }
			captureRestorePending = !extra.confirmed;
			outputRestorePending_ = false;
			followCaptured = false;
			followLocal_ = {};
			lastFollowFrame_ = 0;
			followTargetError_.clear();
			if (extra.confirmed)
			{
				pendingHandoffLeaseId = 0;
				if (authorityLeaseId == leaseId) authorityLeaseId = 0;
				if (fnConfirmAuthorityRelease && leaseId != 0) fnConfirmAuthorityRelease(leaseId, 0);
			}
			else
			{
				pendingHandoffLeaseId = leaseId;
			}
			Publish();
			return extra.confirmed;
		}

		bool RetryPendingHandoffRelease()
		{
			if (pendingHandoffLeaseId == 0) return true;
			if (fnGetAuthorityLeaseState)
			{
				uint32_t state = 0;
				uint64_t epoch = 0;
				// GAKU_CAMERA_LEASE_ACTIVE == 2
				if (fnGetAuthorityLeaseState(pendingHandoffLeaseId, state, epoch) && state != 2u)
				{
					const uint64_t staleLeaseId = pendingHandoffLeaseId;
					pendingHandoffLeaseId = 0;
					if (authorityLeaseId == staleLeaseId) authorityLeaseId = 0;
					owned = false;
					captureRestorePending = false;
					outputRestorePending_ = false;
					try
					{
						if (fnReleaseVcamForHandoff) fnReleaseVcamForHandoff();
						else if (fnReleaseVcam) fnReleaseVcam(false);
					}
					catch (...) {}
					Publish();
					return true;
				}
			}
			return ReleaseForHandoff(pendingHandoffLeaseId);
		}

		void OnAuthorityAvailable(uint64_t epoch)
		{
			handoffSuspended = false;
			authorityEpoch = epoch;
			Publish();
		}

		CaptureRestoreStatus ReleaseForCapture()
		{
			CaptureRestoreStatus result{owned || captureRestorePending, true};
			outputRestorePending_ |= owned;
			owned = false;
			handoffSuspended = false;
			pendingHandoffLeaseId = 0;
			const auto restoreOutput = fnRestore ? fnRestore : fnWrite;
			try
			{
				if (outputRestorePending_)
				{
					if (!fnAlive || !camera || !transform || !fnRead || !restoreOutput)
						result.confirmed = false;
					else if (fnAlive(camera) && fnAlive(transform))
					{
						restoreOutput(camera, transform, saved);
						CameraFrame after;
						const auto closeValue = [](float a, float b) { return std::isfinite(a) && std::isfinite(b) && std::fabs(a-b) <= 1e-4f; };
						const auto unit = [](const Quaternion& q) {
							const float n=Quaternion::Dot(q,q); return std::isfinite(n) && std::fabs(n-1.0f)<=1e-3f;
						};
						if (!fnRead(camera, transform, after) || !closeValue(after.position.x, saved.position.x) ||
							!closeValue(after.position.y, saved.position.y) || !closeValue(after.position.z, saved.position.z) ||
							!closeValue(after.fov,saved.fov) || !closeValue(after.orthographicSize,saved.orthographicSize) ||
							(after.flags & 1u) != (saved.flags & 1u) ||
							!unit(after.rotation) || !unit(saved.rotation) ||
							std::fabs(Quaternion::Dot(after.rotation, saved.rotation)) < 1.0f-1e-4f) result.confirmed=false;
					}
					outputRestorePending_ = !result.confirmed;
				}
			}
			catch (...) { result.confirmed = false; }
			try
			{
				if (fnReleaseVcamForCapture)
				{
					const auto extra = fnReleaseVcamForCapture();
					result.modified |= extra.modified;
					result.confirmed &= extra.confirmed;
				}
				else if (result.modified && fnReleaseVcam) { fnReleaseVcam(true); result.confirmed = false; }
			}
			catch (...) { result.confirmed = false; }
			ownedGroupMode_ = false;
			captureRestorePending = !result.confirmed;
			if (result.confirmed)
			{
				if (authorityLeaseId != 0 && fnReleaseAuthority)
				{
					fnReleaseAuthority(authorityLeaseId, true);
				}
				authorityLeaseId = 0;
				camera = transform = actor = nullptr;
			}
			followCaptured = false;
			followLocal_ = {};
			lastFollowFrame_ = 0;
			followTargetError_.clear();
			hasLastStageAnchor_ = false;
			lastStageAnchorOrigin_ = {};
			lastStageAnchorRot_ = Quaternion::Identity();
			Publish();
			return result;
		}

		// Imports replace the selected song's sidecar in place. Marking it dirty
		// keeps the original restore pose and actor anchor throughout that session.
		void InvalidateTrack() { trackDirty_ = true; }
		static bool ReadTrack(const std::string& directory, const MotionClip& clip, CameraTrack& next)
		{
			const auto path = directory + "/camera.gkcamera";
			std::error_code ec;
			const bool exists = std::filesystem::exists(std::filesystem::path(std::u8string(path.begin(), path.end())), ec);
			if (ec) { next.error = "cannot inspect camera file"; return false; }
			if (exists) return next.Load(path);
			next = {};
			next.fps = clip.fps;
			for (const auto& sample : clip.camera_frames)
			{
				CameraFrame frame;
				frame.position = sample.position;
				frame.rotation = CameraLookRotation(sample.target - sample.position);
				frame.fov = sample.fov;
				next.frames.push_back(frame);
			}
			return true;
		}
		void InstallTrack(const std::string& directory, CameraTrack next)
		{
			if (loadedDirectory != directory) ReleaseIfOwned();
			loadedDirectory = directory;
			trackDirty_ = false;
			track = std::move(next);
			Publish();
		}

		void LoadTrack(const std::string& directory, const MotionClip& clip, bool forceReload = false)
		{
			if (loadedDirectory == directory && !trackDirty_ && !forceReload) return;
			if (loadedDirectory != directory) ReleaseIfOwned();
			loadedDirectory = directory;
			trackDirty_ = false;
			track.frames.clear();
			track.error.clear();
			const auto path = directory + "/camera.gkcamera";
			if (std::ifstream(MotionPathFromUtf8(path), std::ios::binary)) track.Load(path);
			else
			{
				track.fps = clip.fps;
				for (const auto& c : clip.camera_frames)
				{
					CameraFrame f;
					f.position = c.position;
					f.rotation = CameraLookRotation(c.target - c.position);
					f.fov = c.fov;
					track.frames.push_back(f);
				}
			}
			Publish();
		}

		void Tick(bool active, float time, float dt, void* targetActor, uint64_t physicalFrame = 0,
		          float placementYawDegrees = 0.0f, const CameraStageAnchor* stageAnchor = nullptr, Vector3 handoffTranslation = {})
		{
			if (!targetActor)
			{
				ReleaseIfOwned();
				return;
			}
			std::vector<void*> single{targetActor};
			TickMulti(active, time, dt, single, targetActor, physicalFrame, placementYawDegrees, stageAnchor, handoffTranslation);
		}

		void TickMulti(bool active, float time, float dt, const std::vector<void*>& targetActors,
		               void* anchorActor, uint64_t physicalFrame = 0, float placementYawDegrees = 0.0f,
		               const CameraStageAnchor* stageAnchor = nullptr, Vector3 handoffTranslation = {})
		{
			if (handoffSuspended) return;
			if (!active || !settings.enabled || !settings.IsValid() || targetActors.empty())
			{
				ReleaseIfOwned();
				return;
			}
			if (!fnGetCamera || !fnGetTransform || !fnAlive || !fnRead || !fnWrite || !fnActorPose) return;
			void* next = fnGetCamera();
			if (!next || !fnAlive(next))
			{
				ReleaseIfOwned();
				return;
			}
			std::vector<void*> aliveActors;
			aliveActors.reserve(targetActors.size());
			for (void* candidate : targetActors)
			{
				if (candidate && fnAlive(candidate)) aliveActors.push_back(candidate);
			}
			if (aliveActors.empty())
			{
				ReleaseIfOwned();
				return;
			}
			const bool isGroupMode = aliveActors.size() > 1;
			void* primaryActor = aliveActors.front();
			if (owned && (camera != next || !fnAlive(transform) || isGroupMode != ownedGroupMode_ ||
				(!isGroupMode && actor != primaryActor)))
			{
				Release();
			}
			if (captureRestorePending) return;
			Vector3 sumOrigin{}, sumHips{};
			int validPoses = 0;
			Vector3 firstOrigin{}, firstHips{};
			Quaternion firstRotation = Quaternion::Identity();
			for (void* candidate : aliveActors)
			{
				Vector3 candidateOrigin{}, candidateHips{};
				Quaternion candidateRotation{};
				if (fnActorPose(candidate, candidateOrigin, candidateRotation, candidateHips) &&
					CameraFinite(candidateOrigin) && CameraFinite(candidateHips))
				{
					if (validPoses == 0)
					{
						firstOrigin = candidateOrigin;
						firstHips = candidateHips;
						firstRotation = candidateRotation;
					}
					sumOrigin = sumOrigin + candidateOrigin;
					sumHips = sumHips + candidateHips;
					++validPoses;
				}
			}
			if (validPoses == 0)
			{
				ReleaseIfOwned();
				return;
			}
			const float invPoseCount = 1.0f / static_cast<float>(validPoses);
			Vector3 actorOrigin = Vector3{sumOrigin.x * invPoseCount, sumOrigin.y * invPoseCount, sumOrigin.z * invPoseCount};
			const Vector3 hips = Vector3{sumHips.x * invPoseCount, sumHips.y * invPoseCount, sumHips.z * invPoseCount};
			Quaternion actorRotation = firstRotation;
			bool hasStageRotation = false;
			if (stageAnchor && stageAnchor->valid && CameraFinite(stageAnchor->origin))
			{
				actorOrigin = stageAnchor->origin;
				const float n2 = Quaternion::Dot(stageAnchor->rotation, stageAnchor->rotation);
				if (std::isfinite(n2) && n2 > 1e-8f)
				{
					actorRotation = stageAnchor->rotation.Normalized();
					hasStageRotation = true;
				}
			}
			else if (anchorActor && fnAlive(anchorActor))
			{
				Vector3 anchorOrigin{}, anchorHips{};
				Quaternion anchorRot{};
				if (fnActorPose(anchorActor, anchorOrigin, anchorRot, anchorHips) && CameraFinite(anchorOrigin))
				{
					actorOrigin = anchorOrigin;
					actorRotation = anchorRot;
				}
			}
			// Hips and bone targets already include the handoff. Only rebase authored tracks.
			if (settings.mode == CameraMode::Track && !track.frames.empty())
				actorOrigin = actorOrigin + handoffTranslation;
			Vector3 followTarget = hips;
			if (settings.mode == CameraMode::Follow && settings.followTarget != CameraFollowTarget::Hips)
			{
				if (!fnFollowTarget)
				{
					followTargetError_ = std::string("跟随部位（") + CameraFollowTargetLabel(settings.followTarget) +
						"）当前不可用；" + (owned ? "保持上次镜头，等待目标恢复。" : "等待目标恢复后接管镜头。");
					if (owned) fnWrite(camera, transform, desired);
					Publish();
					return;
				}
				Vector3 sumTarget{};
				int validTargets = 0;
				for (void* candidate : aliveActors)
				{
					Vector3 sample{};
					if (fnFollowTarget(candidate, settings.followTarget, sample) && CameraFinite(sample))
					{
						sumTarget = sumTarget + sample;
						++validTargets;
					}
				}
				if (validTargets == 0)
				{
					followTargetError_ = std::string("跟随部位（") + CameraFollowTargetLabel(settings.followTarget) +
						"）当前不可用；" + (owned ? "保持上次镜头，等待目标恢复。" : "等待目标恢复后接管镜头。");
					if (owned) fnWrite(camera, transform, desired);
					Publish();
					return;
				}
				const float invTargetCount = 1.0f / static_cast<float>(validTargets);
				followTarget = Vector3{sumTarget.x * invTargetCount, sumTarget.y * invTargetCount, sumTarget.z * invTargetCount};
			}
			followTargetError_.clear();
			if (!owned)
			{
				if (fnAcquireAuthority)
				{
					uint64_t nextLease = 0, nextEpoch = 0;
					if (!fnAcquireAuthority(next, nextLease, nextEpoch) || nextLease == 0)
					{
						Publish();
						return;
					}
					authorityLeaseId = nextLease;
					authorityEpoch = nextEpoch;
				}
				void* tr = fnGetTransform(next);
				CameraFrame initial;
				if (!tr || !fnAlive(tr) || !fnRead(next, tr, initial))
				{
					if (authorityLeaseId != 0 && fnReleaseAuthority)
					{
						fnReleaseAuthority(authorityLeaseId, true);
						authorityLeaseId = 0;
					}
					return;
				}
				camera = next;
				transform = tr;
				actor = primaryActor;
				ownedGroupMode_ = isGroupMode;
				saved = desired = initial;
				origin = actorOrigin;
				originRotation = actorRotation;
				followOrigin = hips;
				followCaptured = true;
				hasLastStageAnchor_ = (stageAnchor && stageAnchor->valid && CameraFinite(stageAnchor->origin));
				lastStageAnchorOrigin_ = hasLastStageAnchor_ ? actorOrigin : Vector3{};
				lastStageAnchorRot_ = hasLastStageAnchor_ ? actorRotation : Quaternion::Identity();
				owned = true;
			}
			else
			{
				const bool stageAnchorPresent = stageAnchor && stageAnchor->valid && CameraFinite(stageAnchor->origin);
				const Vector3 dPos = actorOrigin - lastStageAnchorOrigin_;
				const float dPosSq = dPos.x * dPos.x + dPos.y * dPos.y + dPos.z * dPos.z;
				const bool anchorChanged = (stageAnchorPresent != hasLastStageAnchor_) ||
					(stageAnchorPresent &&
						(dPosSq > 1e-6f || std::fabs(Quaternion::Dot(actorRotation, lastStageAnchorRot_)) < 0.9999f));
				if (anchorChanged)
				{
					origin = actorOrigin;
					originRotation = actorRotation;
					followOrigin = hips;
					followLocal_ = {};
					hasLastStageAnchor_ = stageAnchorPresent;
					lastStageAnchorOrigin_ = stageAnchorPresent ? actorOrigin : Vector3{};
					lastStageAnchorRot_ = stageAnchorPresent ? actorRotation : Quaternion::Identity();
				}
			}
			// Placement yaw turns the pose without changing the actor transform.
			// Apply the same world-up rotation to the camera basis, around its actor anchor.
			const Quaternion placementYaw = settings.followPlacementYaw && std::isfinite(placementYawDegrees)
				? Quaternion::FromEulerDegreesXYZ(0.0f, placementYawDegrees, 0.0f)
				: Quaternion::Identity();
			const Quaternion viewBasis = placementYaw * originRotation;
			CameraFrame frame = saved;
			bool hasTrack = settings.mode == CameraMode::Track && track.Sample(time, frame);
			if (hasTrack)
			{
				// The actor anchor includes the user XYZ placement. Its later
				// translation must move the VMD path as well. Full hips following
				// already includes that translation, so use the captured anchor
				// in that mode to avoid applying placement twice.
				// The formation can finish placing its anchor after the camera lease is acquired.
				const Quaternion trackBasis = hasStageRotation ? placementYaw * actorRotation : viewBasis;
				TransformTrackFrame(frame, settings.followActor ? origin : actorOrigin, trackBasis);
			}
			else if (settings.mode == CameraMode::Track)
			{
				const CameraModeTransform tf = settings.EffectiveTrackTransform();
				const Quaternion qRot = Quaternion::FromEulerDegreesXYZ(tf.rotation.x, tf.rotation.y, tf.rotation.z);
				frame.position = actorOrigin + placementYaw.Rotate(saved.position - actorOrigin) + viewBasis.Rotate(tf.position);
				frame.rotation = (placementYaw * saved.rotation * qRot).Normalized();
			}
			const bool followMode = settings.mode == CameraMode::Follow;
			Vector3 followDelta{};
			if (followMode || settings.followActor)
			{
				const Quaternion basis = saved.rotation.Normalized();
				// Integrate once per physical frame. Render callbacks only reapply
				// desired; paused playback still chases using real elapsed time.
				if (physicalFrame == 0 || physicalFrame != lastFollowFrame_)
				{
					const Vector3 local = basis.Inverse().Rotate(followTarget - followOrigin);
					const Vector3 goal{local.x * settings.followFactor.x,
						local.y * settings.followFactor.y, local.z * settings.followFactor.z};
					followLocal_.x += (goal.x - followLocal_.x) * CameraFollowAlpha(settings.followRate.x, dt);
					followLocal_.y += (goal.y - followLocal_.y) * CameraFollowAlpha(settings.followRate.y, dt);
					followLocal_.z += (goal.z - followLocal_.z) * CameraFollowAlpha(settings.followRate.z, dt);
					lastFollowFrame_ = physicalFrame;
				}
				followDelta = basis.Rotate(followLocal_);
			}
			else followLocal_ = {};
			Vector3 followLookTarget{};
			if (followMode)
			{
				if (settings.followBehavior == FollowBehavior::FollowMove)
				{
					const CameraModeTransform tf = settings.EffectiveFollowMoveTransform();
					const Quaternion qRot = Quaternion::FromEulerDegreesXYZ(tf.rotation.x, tf.rotation.y, tf.rotation.z);
					const Vector3 basePos = followOrigin + viewBasis.Rotate(tf.position);
					frame.position = basePos + followDelta;
					Vector3 baseForward = viewBasis.Rotate(settings.targetOffset - Vector3{0.0f, 0.6f, 3.0f});
					if (baseForward.x == 0.0f && baseForward.y == 0.0f && baseForward.z == 0.0f)
						baseForward = viewBasis.Rotate(Vector3{0.0f, 0.0f, -1.0f});
					frame.rotation = (CameraLookRotation(baseForward) * qRot).Normalized();
					frame.fov = settings.followFov;
					frame.flags = 0;
				}
				else
				{
					const CameraModeTransform tf = settings.EffectiveLookAtTransform();
					const Quaternion qRot = Quaternion::FromEulerDegreesXYZ(tf.rotation.x, tf.rotation.y, tf.rotation.z);
					const Vector3 basePos = followOrigin + viewBasis.Rotate(tf.position);
					const Vector3 baseLook = followOrigin + viewBasis.Rotate(settings.targetOffset);
					followLookTarget = baseLook + followDelta;
					frame.position = basePos;
					frame.rotation = (CameraLookRotation(followLookTarget - frame.position) * qRot).Normalized();
					frame.fov = settings.followFov;
					frame.flags = 0;
				}
			}
			else if (settings.followActor && followCaptured)
			{
				frame.position = frame.position + followDelta;
			}
			if (settings.limitToScene)
			{
				frame.position.x = std::clamp(frame.position.x, settings.boundsMin.x, settings.boundsMax.x);
				frame.position.y = std::clamp(frame.position.y, settings.boundsMin.y, settings.boundsMax.y);
				frame.position.z = std::clamp(frame.position.z, settings.boundsMin.z, settings.boundsMax.z);
				if (followMode && settings.followBehavior == FollowBehavior::LookAt)
				{
					const CameraModeTransform tf = settings.EffectiveLookAtTransform();
					const Quaternion qRot = Quaternion::FromEulerDegreesXYZ(tf.rotation.x, tf.rotation.y, tf.rotation.z);
					frame.rotation = (CameraLookRotation(followLookTarget - frame.position) * qRot).Normalized();
				}
			}
			desired = frame;
			bool submittedViaAuthority = false;
			if (fnSubmitAuthority && authorityLeaseId != 0)
			{
				if (!fnSubmitAuthority(authorityLeaseId, desired))
				{
					authorityLeaseId = 0;
					ReleaseForHandoff(0);
					return;
				}
				submittedViaAuthority = true;
			}
			if (submittedViaAuthority)
			{
				if (fnWriteOverrides) fnWriteOverrides(camera, transform, desired);
			}
			else
			{
				fnWrite(camera, transform, desired);
			}
			Publish();
		}

		// Called at the render boundary after all actor/Cinemachine updates.
		void BeforeRender(void* renderingCamera)
		{
			if (!settings.enabled || handoffSuspended) return;
			if (owned && fnAlive && (!fnAlive(camera) || !fnAlive(transform) || (!ownedGroupMode_ && !fnAlive(actor))))
			{
				Release();
				return;
			}
			if (owned && renderingCamera == camera && fnAlive && fnAlive(camera) && fnAlive(transform))
			{
				if (fnSubmitAuthority && authorityLeaseId != 0 && fnWriteOverrides)
				{
					fnWriteOverrides(camera, transform, desired);
				}
				else
				{
					if (fnWrite) fnWrite(camera, transform, desired);
					if (settings.srpFinalOverwriteFallback && fnWriteFovFallback)
					{
						fnWriteFovFallback(camera, desired.fov);
					}
				}
			}
		}

		bool BlocksTransform(void* tr) const { return settings.enabled && owned && tr == transform; }
		bool BlocksCamera(void* c) const { return settings.enabled && owned && c == camera; }

	private:
		void TransformTrackFrame(CameraFrame& frame, Vector3 trackOrigin, Quaternion viewBasis) const
		{
			const CameraModeTransform tf = settings.EffectiveTrackTransform();
			const Quaternion qRot = Quaternion::FromEulerDegreesXYZ(tf.rotation.x, tf.rotation.y, tf.rotation.z);
			if (settings.vmdScaleAroundActor)
			{
				if (settings.vmdRangeScale != 1.0f)
				{
					// A fixed actor-local anchor avoids scaling the track towards the floor.
					const Vector3 pivot{0.0f, 1.0f, 0.0f};
					const Vector3 delta = frame.position - pivot;
					const float scale = settings.vmdRangeScale;
					frame.position = pivot + Vector3{delta.x * scale, delta.y * scale, delta.z * scale};
					frame.orthographicSize *= scale;
				}
			}
			else if (settings.vmdRangeScale != 1.0f)
			{
				// Optical zoom preserves the authored center ray and camera position.
				constexpr float halfRadians = 0.00872664626f;
				frame.fov = (std::max)(1.0f, std::atan(std::tan(frame.fov * halfRadians) *
					settings.vmdRangeScale) / halfRadians);
				frame.orthographicSize = (std::max)(0.001f, frame.orthographicSize * settings.vmdRangeScale);
			}
			frame.position = trackOrigin + viewBasis.Rotate(frame.position + tf.position);
			frame.rotation = (viewBasis * frame.rotation * qRot).Normalized();
		}

		Vector3 followLocal_{}; // filtered displacement in the captured camera basis
		uint64_t lastFollowFrame_{0};
		std::string followTargetError_;
		bool hasLastStageAnchor_{false};
		Vector3 lastStageAnchorOrigin_{};
		Quaternion lastStageAnchorRot_{Quaternion::Identity()};
		bool trackDirty_{false};
		bool ownedGroupMode_{false};
		bool outputRestorePending_{false};
		mutable std::mutex snapshotMutex_;
		Snapshot snapshot_;
	};

	inline constexpr char kCameraHandoffService[] = "gakumotion.camera-handoff";
	inline constexpr uint32_t kCameraHandoffVersion = 1u;

	struct CameraHandoffServiceV1
	{
		uint32_t abiVersion;
		uint32_t structSize;
		uint32_t (*request)(uint32_t value);
		uint32_t (*isReleased)();
	};

	namespace StageCameraHandoff
	{
		inline std::atomic_bool requested{false};
		inline std::atomic_bool released{false};

		inline uint32_t Request(uint32_t value) noexcept
		{
			if (value == 0)
			{
				requested.store(false, std::memory_order_release);
				released.store(false, std::memory_order_release);
				return 1u;
			}
			const bool prev = requested.exchange(true, std::memory_order_acq_rel);
			if (!prev) released.store(false, std::memory_order_release);
			return 1u;
		}

		inline uint32_t IsReleased() noexcept
		{
			return (requested.load(std::memory_order_acquire) &&
				released.load(std::memory_order_acquire)) ? 1u : 0u;
		}

		inline bool Requested() noexcept { return requested.load(std::memory_order_acquire); }

		inline void ClearRequest() noexcept
		{
			requested.store(false, std::memory_order_release);
			released.store(false, std::memory_order_release);
		}
	}
} // namespace GakuMotion
