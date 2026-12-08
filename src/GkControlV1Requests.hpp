#pragma once

#include "../include/GakuMotionControlV1.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

namespace GakuMotion::control::v1
{
    inline const char* Message(Error error) noexcept
    {
        switch (error)
        {
        case Error::Ok: return "Command completed";
        case Error::Pending: return "Waiting for Unity main-thread command drain";
        case Error::Unavailable: return "Control provider is unavailable";
        case Error::InvalidArgument: return "Invalid control argument";
        case Error::VersionMismatch: return "Unsupported Control API version";
        case Error::SizeMismatch: return "Control API structure size mismatch";
        case Error::Unsupported: return "Control capability is not supported";
        case Error::NotFound: return "Control item or ticket was not found";
        case Error::NotReady: return "Playback or scene is not ready";
        case Error::Protected: return "Screenshot, sharing, or scene protection blocks control";
        case Error::StaleSession: return "Session changed; refresh state before submitting";
        case Error::StaleMotion: return "Motion, formation, or library changed; refresh state before submitting";
        case Error::Busy: return "Control queue or operation is busy";
        case Error::Failed: return "Control operation failed";
        }
        return "Unknown control error";
    }

    namespace detail
    {
        inline bool IsFiniteVec3(const Vec3& v) noexcept
        {
            return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
        }

        inline bool IsValidTransform(const CameraModeTransform& t) noexcept
        {
            return IsFiniteVec3(t.position) && IsFiniteVec3(t.rotation) &&
                std::fabs(t.rotation.x) <= 360.0f &&
                std::fabs(t.rotation.y) <= 360.0f &&
                std::fabs(t.rotation.z) <= 360.0f;
        }

        inline bool IsNullTerminated(const char* buf, std::size_t cap) noexcept
        {
            return std::memchr(buf, '\0', cap) != nullptr;
        }

        inline bool InRange(float v, float lo, float hi) noexcept
        {
            return std::isfinite(v) && v >= lo && v <= hi;
        }
    } // namespace detail

    inline Error ValidateCommand(const Command* command) noexcept
    {
        if (!command) return Error::InvalidArgument;
        if (command->apiVersion != Version) return Error::VersionMismatch;
        if (command->structSize != sizeof(Command)) return Error::SizeMismatch;
        if (!Mask(command->kind)) return Error::Unsupported;

        switch (command->kind)
        {
        case CommandKind::Load:
            if (!command->load.motionKey[0] || !detail::IsNullTerminated(command->load.motionKey, sizeof(command->load.motionKey)))
                return Error::InvalidArgument;
            break;

        case CommandKind::Cycle:
        case CommandKind::StepFrame:
            if (command->transport.delta == 0) return Error::InvalidArgument;
            break;

        case CommandKind::Seek:
            if (!std::isfinite(command->transport.value) || command->transport.value < 0.0f)
                return Error::InvalidArgument;
            break;

        case CommandKind::SeekFrame:
            if (command->transport.frame < 0) return Error::InvalidArgument;
            break;

        case CommandKind::Speed:
            if (!detail::InRange(command->transport.value, 0.1f, 5.0f))
                return Error::InvalidArgument;
            break;

        case CommandKind::SetVolume:
            if (!detail::InRange(command->transport.value, 0.0f, 1.0f))
                return Error::InvalidArgument;
            break;

        case CommandKind::SetPlayMode:
            if (command->transport.playMode > static_cast<std::uint32_t>(PlayMode::Shuffle))
                return Error::InvalidArgument;
            break;

        case CommandKind::Offset:
            if (!detail::IsFiniteVec3(command->offset)) return Error::InvalidArgument;
            break;

        case CommandKind::FormationSelectSlot:
        case CommandKind::FormationResetSlotOffset:
        case CommandKind::FormationSaveSlotOffset:
            if (command->formation.slotIndex < 0) return Error::InvalidArgument;
            break;

        case CommandKind::FormationSwapSlots:
            if (command->formation.slotIndex < 0 || command->formation.targetSlotIndex < 0)
                return Error::InvalidArgument;
            break;

        case CommandKind::FormationSetSlotOffset:
            if (command->formation.slotIndex < 0 || !detail::IsFiniteVec3(command->formation.offset) ||
                !std::isfinite(command->formation.yawDegrees))
                return Error::InvalidArgument;
            break;

        case CommandKind::FormationSetSlotSource:
            if (command->formation.slotIndex < 0 || command->formation.sourceSlotIndex < 0)
                return Error::InvalidArgument;
            break;

        case CommandKind::SetFacialWeights:
        {
            if (command->facial.slotIndex < -1) return Error::InvalidArgument;
            if ((command->fieldMask & ~FacialField_All) != 0) return Error::InvalidArgument;
            const std::uint64_t mask = command->fieldMask ? command->fieldMask : FacialField_All;
            if ((mask & FacialField_Overall) && !detail::InRange(command->facial.weights.overall, 0.0f, 2.0f))
                return Error::InvalidArgument;
            if ((mask & FacialField_Brow) && !detail::InRange(command->facial.weights.brow, 0.0f, 2.0f))
                return Error::InvalidArgument;
            if ((mask & FacialField_Eye) && !detail::InRange(command->facial.weights.eye, 0.0f, 2.0f))
                return Error::InvalidArgument;
            if ((mask & FacialField_Mouth) && !detail::InRange(command->facial.weights.mouth, 0.0f, 2.0f))
                return Error::InvalidArgument;
            break;
        }

        case CommandKind::ResetFacialWeights:
            if (command->facial.slotIndex < -1) return Error::InvalidArgument;
            break;

        case CommandKind::SetCamera:
        {
            if ((command->fieldMask & ~CameraField_All) != 0) return Error::InvalidArgument;
            const std::uint64_t mask = command->fieldMask ? command->fieldMask : CameraField_All;
            const auto& c = command->camera;
            if ((mask & CameraField_Enabled) && c.enabled > 1) return Error::InvalidArgument;
            if ((mask & CameraField_Mode) && c.mode > 2) return Error::InvalidArgument;
            if ((mask & CameraField_FollowBehavior) && c.followBehavior > 1) return Error::InvalidArgument;
            if ((mask & CameraField_FollowTarget) && c.followTarget > 2) return Error::InvalidArgument;
            if ((mask & CameraField_FollowSlotIndex) && c.followSlotIndex < -1) return Error::InvalidArgument;
            if ((mask & CameraField_FollowActor) && c.followActor > 1) return Error::InvalidArgument;
            if ((mask & CameraField_FollowPlacementYaw) && c.followPlacementYaw > 1) return Error::InvalidArgument;
            if ((mask & CameraField_LimitToScene) && c.limitToScene > 1) return Error::InvalidArgument;
            if ((mask & CameraField_BoundsMin) && !detail::IsFiniteVec3(c.boundsMin)) return Error::InvalidArgument;
            if ((mask & CameraField_BoundsMax) && !detail::IsFiniteVec3(c.boundsMax)) return Error::InvalidArgument;
            if ((mask & CameraField_BoundsMin) && (mask & CameraField_BoundsMax) &&
                (c.boundsMin.x > c.boundsMax.x || c.boundsMin.y > c.boundsMax.y || c.boundsMin.z > c.boundsMax.z))
                return Error::InvalidArgument;
            if ((mask & CameraField_FollowOffset) && !detail::IsFiniteVec3(c.followOffset)) return Error::InvalidArgument;
            if ((mask & CameraField_TargetOffset) && !detail::IsFiniteVec3(c.targetOffset)) return Error::InvalidArgument;
            if ((mask & CameraField_VmdOffset) && !detail::IsFiniteVec3(c.vmdOffset)) return Error::InvalidArgument;
            if ((mask & CameraField_VmdRangeScale) && !detail::InRange(c.vmdRangeScale, 0.3f, 1.0f))
                return Error::InvalidArgument;
            if ((mask & CameraField_VmdScaleAroundActor) && c.vmdScaleAroundActor > 1) return Error::InvalidArgument;
            if ((mask & CameraField_FollowFactor) &&
                (!detail::InRange(c.followFactor.x, 0.0f, 1.0f) ||
                 !detail::InRange(c.followFactor.y, 0.0f, 1.0f) ||
                 !detail::InRange(c.followFactor.z, 0.0f, 1.0f)))
                return Error::InvalidArgument;
            if ((mask & CameraField_FollowRate) &&
                (!detail::InRange(c.followRate.x, 0.0f, 1.0f) ||
                 !detail::InRange(c.followRate.y, 0.0f, 1.0f) ||
                 !detail::InRange(c.followRate.z, 0.0f, 1.0f)))
                return Error::InvalidArgument;
            if ((mask & CameraField_FollowFov) && !detail::InRange(c.followFov, 1.0f, 179.0f))
                return Error::InvalidArgument;
            if ((mask & CameraField_SrpFinalOverwriteFallback) && c.srpFinalOverwriteFallback > 1)
                return Error::InvalidArgument;
            if ((mask & CameraField_ActorShadowExperimentMode) &&
                (c.actorShadowExperimentMode < 0 || c.actorShadowExperimentMode > 2))
                return Error::InvalidArgument;
            if ((mask & CameraField_StudioFocusMode) && c.studioFocusMode > 3) return Error::InvalidArgument;
            if ((mask & CameraField_StudioFocusDistance) && !detail::InRange(c.studioFocusDistance, 0.1f, 50.0f))
                return Error::InvalidArgument;
            if ((mask & CameraField_TransformTrack) && !detail::IsValidTransform(c.transformTrack))
                return Error::InvalidArgument;
            if ((mask & CameraField_TransformFollowMove) && !detail::IsValidTransform(c.transformFollowMove))
                return Error::InvalidArgument;
            if ((mask & CameraField_TransformLookAt) && !detail::IsValidTransform(c.transformLookAt))
                return Error::InvalidArgument;
            if ((mask & CameraField_UsePerModeTransforms) && c.usePerModeTransforms > 1)
                return Error::InvalidArgument;
            break;
        }

        case CommandKind::SetStage:
        {
            if ((command->fieldMask & ~StageField_All) != 0) return Error::InvalidArgument;
            const std::uint64_t mask = command->fieldMask ? command->fieldMask : StageField_All;
            const auto& v = command->stage.visual;
            if ((mask & StageField_HideBackground) && v.hideBackground > 1) return Error::InvalidArgument;
            if ((mask & StageField_GreenScreenActive) && v.greenScreenActive > 1) return Error::InvalidArgument;
            if (mask & StageField_GreenScreenColor)
            {
                for (float c : v.greenScreenColor)
                    if (!detail::InRange(c, 0.0f, 1.0f)) return Error::InvalidArgument;
            }
            if ((mask & StageField_ScreenDistance) && (!std::isfinite(v.screenDistance) || v.screenDistance <= 0.0f))
                return Error::InvalidArgument;
            if ((mask & StageField_ScreenScale) && (!std::isfinite(v.screenScale) || v.screenScale <= 0.0f))
                return Error::InvalidArgument;
            if ((mask & StageField_ScreenHeightOffset) && !std::isfinite(v.screenHeightOffset))
                return Error::InvalidArgument;
            if ((mask & StageField_OverrideCameraClear) && v.overrideCameraClear > 1) return Error::InvalidArgument;
            if ((mask & StageField_LightingEffectsEnabled) && v.lightingEffectsEnabled > 1)
                return Error::InvalidArgument;
            if ((mask & StageField_CustomNodeControl) && v.customNodeControl > 1) return Error::InvalidArgument;
            if ((mask & StageField_StageFloorYOffset) && !std::isfinite(v.stageFloorYOffset))
                return Error::InvalidArgument;
            if ((mask & StageField_StageYawOffset) && !std::isfinite(v.stageYawOffset))
                return Error::InvalidArgument;
            if ((mask & StageField_StagePosXOffset) && !std::isfinite(v.stagePosXOffset))
                return Error::InvalidArgument;
            if ((mask & StageField_StagePosZOffset) && !std::isfinite(v.stagePosZOffset))
                return Error::InvalidArgument;
            break;
        }

        case CommandKind::ApplyStagePreset:
            if (command->stage.presetIndex < 0 ||
                command->stage.presetIndex > static_cast<std::int32_t>(ScenePreset::Gray))
                return Error::InvalidArgument;
            break;

        case CommandKind::SetStageLoadReplacement:
            if (!detail::IsNullTerminated(command->stage.loadReplacementKey, sizeof(command->stage.loadReplacementKey)))
                return Error::InvalidArgument;
            break;

        case CommandKind::SetBoneOverride:
            if (!detail::IsNullTerminated(command->bone.boneName, sizeof(command->bone.boneName)))
                return Error::InvalidArgument;
            if (command->bone.humanoidId < 0 && command->bone.boneName[0] == '\0')
                return Error::InvalidArgument;
            if (command->bone.enabled > 1 || command->bone.spaceWorld > 1)
                return Error::InvalidArgument;
            if (!detail::IsFiniteVec3(command->bone.eulerDeg))
                return Error::InvalidArgument;
            break;

        case CommandKind::ResetBoneOverride:
            if (!detail::IsNullTerminated(command->bone.boneName, sizeof(command->bone.boneName)))
                return Error::InvalidArgument;
            if (command->bone.humanoidId < 0 && command->bone.boneName[0] == '\0')
                return Error::InvalidArgument;
            break;

        case CommandKind::SetBoneMaster:
            if (command->bone.masterEnabled > 1) return Error::InvalidArgument;
            break;

        case CommandKind::SetGaze:
        {
            if ((command->fieldMask & ~GazeField_All) != 0) return Error::InvalidArgument;
            const std::uint64_t mask = command->fieldMask ? command->fieldMask : GazeField_All;
            if ((mask & GazeField_Mode) && command->gaze.mode > 2) return Error::InvalidArgument;
            if ((mask & GazeField_DesktopLookAtEnabled) && command->gaze.desktopLookAtEnabled > 1)
                return Error::InvalidArgument;
            if ((mask & GazeField_EyeWeight) && !detail::InRange(command->gaze.eyeWeight, 0.0f, 1.0f))
                return Error::InvalidArgument;
            if ((mask & GazeField_HeadWeight) && !detail::InRange(command->gaze.headWeight, 0.0f, 1.0f))
                return Error::InvalidArgument;
            if ((mask & GazeField_BodyWeight) && !detail::InRange(command->gaze.bodyWeight, 0.0f, 1.0f))
                return Error::InvalidArgument;
            break;
        }

        case CommandKind::SetStudio:
        {
            if ((command->fieldMask & ~StudioField_All) != 0) return Error::InvalidArgument;
            const std::uint64_t mask = command->fieldMask ? command->fieldMask : StudioField_All;
            const auto& l = command->studio.lighting;
            const auto& v = command->studio.video;
            if ((mask & StudioField_LightingEnabled) && l.enabled > 1) return Error::InvalidArgument;
            if ((mask & StudioField_LightingActorStyle) && l.actorStyle > 1) return Error::InvalidArgument;
            if ((mask & StudioField_LightingDecalEnabled) && l.decalEnabled > 1) return Error::InvalidArgument;
            auto checkRgb = [](const float c[3]) noexcept {
                return detail::InRange(c[0], 0.0f, 1.0f) && detail::InRange(c[1], 0.0f, 1.0f) &&
                    detail::InRange(c[2], 0.0f, 1.0f);
            };
            if ((mask & StudioField_LightingKeyColor) && !checkRgb(l.keyColor)) return Error::InvalidArgument;
            if ((mask & StudioField_LightingFillColor) && !checkRgb(l.fillColor)) return Error::InvalidArgument;
            if ((mask & StudioField_LightingRimColor) && !checkRgb(l.rimColor)) return Error::InvalidArgument;
            if ((mask & StudioField_LightingDecalTint) && !checkRgb(l.decalTint)) return Error::InvalidArgument;
            if ((mask & StudioField_LightingKeyIntensity) && !detail::InRange(l.keyIntensity, 0.0f, 8.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_LightingFillIntensity) && !detail::InRange(l.fillIntensity, 0.0f, 8.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_LightingRimIntensity) && !detail::InRange(l.rimIntensity, 0.0f, 8.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_LightingKeyYaw) && !detail::InRange(l.keyYaw, -180.0f, 180.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_LightingKeyPitch) && !detail::InRange(l.keyPitch, -90.0f, 90.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_LightingFillYaw) && !detail::InRange(l.fillYaw, -180.0f, 180.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_LightingFillPitch) && !detail::InRange(l.fillPitch, -90.0f, 90.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_LightingRimYaw) && !detail::InRange(l.rimYaw, -180.0f, 180.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_LightingRimPitch) && !detail::InRange(l.rimPitch, -90.0f, 90.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_LightingActorIntensity) && !detail::InRange(l.actorIntensity, 0.0f, 4.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_LightingRimPower) && !detail::InRange(l.rimPower, 0.0f, 8.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_LightingDecalIntensityScale) && !detail::InRange(l.decalIntensityScale, 0.0f, 10.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_VideoEnabled) && v.enabled > 1) return Error::InvalidArgument;
            if ((mask & StudioField_VideoPaused) && v.paused > 1) return Error::InvalidArgument;
            if ((mask & StudioField_VideoLoop) && v.loop > 1) return Error::InvalidArgument;
            if ((mask & StudioField_VideoDistance) && !detail::InRange(v.distance, 0.25f, 100.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_VideoWidth) && !detail::InRange(v.width, 0.1f, 100.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_VideoOffsetX) && !detail::InRange(v.offsetX, -50.0f, 50.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_VideoOffsetY) && !detail::InRange(v.offsetY, -50.0f, 50.0f))
                return Error::InvalidArgument;
            if ((mask & StudioField_VideoPath) && !detail::IsNullTerminated(v.path, sizeof(v.path)))
                return Error::InvalidArgument;
            break;
        }

        case CommandKind::SetFootGrounding:
        {
            if ((command->fieldMask & ~FootGroundingField_All) != 0) return Error::InvalidArgument;
            const auto mask = command->fieldMask ? command->fieldMask : FootGroundingField_All;
            const auto& f = command->footGrounding;
            if (((mask & FootGroundingField_Enabled) && f.enabled > 1) ||
                ((mask & FootGroundingField_Diagnostics) && f.diagnostics > 1) ||
                ((mask & FootGroundingField_ContactHeight) && !detail::InRange(f.contactHeightM, .005f, .15f)) ||
                ((mask & FootGroundingField_BlendSeconds) && !detail::InRange(f.blendSeconds, 0.f, 1.f)) ||
                ((mask & FootGroundingField_MaxHipsDrop) && !detail::InRange(f.maxHipsDropM, 0.f, .30f)) ||
                ((mask & FootGroundingField_MaxSoleAngle) && !detail::InRange(f.maxSoleAngleDeg, 0.f, 90.f)))
                return Error::InvalidArgument;
            break;
        }

        case CommandKind::SetExperiments:
        {
            if ((command->fieldMask & ~ExperimentField_All) != 0) return Error::InvalidArgument;
            const std::uint64_t mask = command->fieldMask ? command->fieldMask : ExperimentField_All;
            const auto& e = command->experiments;
            if ((mask & ExperimentField_SecondaryPhysicsBackend) && e.secondaryPhysicsBackend > 2)
                return Error::InvalidArgument;
            if ((mask & ExperimentField_BeforeQuartzExperiment) && e.beforeQuartzExperiment > 1)
                return Error::InvalidArgument;
            if ((mask & ExperimentField_PreserveAnimator) && e.preserveAnimator > 1)
                return Error::InvalidArgument;
            if ((mask & ExperimentField_MikuMouthFitTri) && (e.mikuMouthFitTri < -1 || e.mikuMouthFitTri > 1))
                return Error::InvalidArgument;
            if ((mask & ExperimentField_MikuEyeFitTri) && (e.mikuEyeFitTri < -1 || e.mikuEyeFitTri > 1))
                return Error::InvalidArgument;
            if ((mask & ExperimentField_MikuFitAllowUnverifiedTri) &&
                (e.mikuFitAllowUnverifiedTri < -1 || e.mikuFitAllowUnverifiedTri > 1))
                return Error::InvalidArgument;
            if ((mask & ExperimentField_WaistSupport) && e.waistSupport > 1)
                return Error::InvalidArgument;
            if ((mask & ExperimentField_MuteNativeSoundEffects) && e.muteNativeSoundEffects > 1)
                return Error::InvalidArgument;
            if ((mask & ExperimentField_SelectedMouthWeight) && !detail::InRange(e.selectedMouthWeight, 0.0f, 2.0f))
                return Error::InvalidArgument;
            break;
        }

        default:
            break;
        }

        return Error::Ok;
    }

    // Only plain completion records live here. Core owns the command queue and
    // session gates. This class never calls a consumer or Unity while locked.
    class Requests
    {
        mutable std::mutex mutex_;
        std::map<std::uint64_t, Result> results_;
        std::uint64_t nextTicket_{1};

        static void SetResult(Result& result, Error error, const char* message) noexcept
        {
            result.status = error;
            std::snprintf(result.message, sizeof(result.message), "%s", message ? message : Message(error));
        }

    public:
        static constexpr std::uint32_t Capacity = MaxOutstanding;

        Error Allocate(std::uint64_t& ticket)
        {
            ticket = 0;
            std::lock_guard<std::mutex> lock(mutex_);
            if (results_.size() >= Capacity) return Error::Busy;
            if (!nextTicket_) return Error::Unavailable;
            Result result;
            result.ticket = nextTicket_;
            SetResult(result, Error::Pending, nullptr);
            try { results_.emplace(nextTicket_, result); }
            catch (...) { return Error::Failed; }
            ticket = nextTicket_++;
            return Error::Ok;
        }

        void Complete(std::uint64_t ticket, Error error, const char* message = nullptr)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = results_.find(ticket);
            if (found != results_.end() && found->second.status == Error::Pending)
                SetResult(found->second, error, message);
        }

        Error Poll(std::uint64_t ticket, std::uint32_t outputSize, Result* output) const
        {
            if (!output) return Error::InvalidArgument;
            if (outputSize != sizeof(Result)) return Error::SizeMismatch;
            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = results_.find(ticket);
            if (found == results_.end()) return Error::NotFound;
            *output = found->second;
            return Error::Ok;
        }

        Error Release(std::uint64_t ticket)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = results_.find(ticket);
            if (found == results_.end()) return Error::NotFound;
            if (found->second.status == Error::Pending) return Error::Busy;
            results_.erase(found);
            return Error::Ok;
        }

        void CancelPending(Error reason = Error::Unavailable)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (reason == Error::Pending) reason = Error::Unavailable;
            for (auto& item : results_)
                if (item.second.status == Error::Pending) SetResult(item.second, reason, nullptr);
        }
    };
} // namespace GakuMotion::control::v1
