#pragma once

#include "GakuMotionControlV1.h"
#include "GakuMotionDiagnostics.h"
#include "GkControlV1Requests.hpp"
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <type_traits>

namespace ControlV1Test
{
    namespace api = GakuMotion::control::v1;

    inline void WriteClipFrames(const std::filesystem::path& path, uint32_t frames, float fps)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        const auto write = [&](const auto& value) { file.write(reinterpret_cast<const char*>(&value), sizeof(value)); };
        file.write("GKCLIPCL", 8);
        write(uint32_t{4}); write(fps); write(frames); write(static_cast<float>(frames) / fps); write(uint32_t{1}); write(.083f);
        write(uint16_t{0}); write(uint8_t{4}); write(uint8_t{0}); file.write("Hips", 4);
        for (uint32_t frame = 0; frame < frames; ++frame)
        {
            write(GakuMotion::Vector3{});
            write(GakuMotion::Quaternion::Identity());
        }
        write(uint8_t{0}); write(uint32_t{0});
    }

    inline void Prepare(GakuMotion::Core& core, const std::filesystem::path& tempRoot)
    {
        std::error_code ec;
        std::filesystem::create_directories(tempRoot / "motions", ec);
        std::filesystem::create_directories(tempRoot / "configs", ec);
        core.localRoot = MotionPathToUtf8(tempRoot);
        core.motionsRoot = MotionPathToUtf8(tempRoot / "motions");
        core.configRoot = MotionPathToUtf8(tempRoot / "configs");
        core.globalOverridePath = core.configRoot + "/bone_overrides.json";
        core.playlistPath = core.configRoot + "/playlist.json";
        core.initialPositionPath = core.configRoot + "/initial_position.json";
        core.initialized = true;
        core.SetControlActive(true);
        core.currentActor = reinterpret_cast<void*>(1);
        core.player.clip = MakeSmallClip();
        core.player.clip.duration_seconds = 10.0f;
        core.player.clip.fps = 30.0f;
        core.player.clip.total_frames = 300;
        core.player.loadedMotionFile = "v1-fixture";
        core.loadedMotionKey = "fixture";
        core.loadedMotionGeneration = 7;
        core.libraryRevision = 11;
    }

    inline api::State State(GakuMotion::Core& core)
    {
        api::State state{};
        Check(core.ReadControlV1State(sizeof(state), &state) == api::Error::Ok,
            "v1 state query returns Ok");
        return state;
    }

    inline api::Command MakeCommand(GakuMotion::Core& core, api::CommandKind kind)
    {
        const auto st = State(core);
        api::Command cmd{};
        cmd.kind = kind;
        cmd.session = st.session;
        cmd.motionGeneration = st.motionGeneration;
        cmd.libraryRevision = st.libraryRevision;
        cmd.formationRevision = st.formationRevision;
        cmd.actorEpoch = st.actorEpoch;
        return cmd;
    }

    inline api::Error RunActor(GakuMotion::Core& core, const api::Command& cmd)
    {
        uint64_t ticket = 0;
        const auto sub = core.SubmitControlV1(&cmd, &ticket);
        if (sub != api::Error::Pending) return sub;
        Check(ticket != 0, "v1 accepted command gets nonzero ticket");
        api::Result res{};
        Check(core.PollControlV1(ticket, sizeof(res), &res) == api::Error::Ok &&
            res.status == api::Error::Pending,
            "v1 submission remains pending before drain");
        core.ProcessPendingGuiCommands();
        Check(core.PollControlV1(ticket, sizeof(res), &res) == api::Error::Ok,
            "v1 terminal result lookup succeeds");
        const auto status = res.status;
        Check(res.ticket == ticket && res.message[0] != '\0',
            "v1 result carries matching ticket and non-empty message");
        Check(core.ReleaseControlV1(ticket) == api::Error::Ok,
            "v1 terminal ticket is explicitly released");
        return status;
    }

    inline api::Error RunActorless(GakuMotion::Core& core, const api::Command& cmd)
    {
        uint64_t ticket = 0;
        const auto sub = core.SubmitControlV1(&cmd, &ticket);
        if (sub != api::Error::Pending) return sub;
        Check(ticket != 0, "v1 actorless command gets nonzero ticket");
        core.ProcessPendingActorlessControlV1Commands();
        api::Result res{};
        Check(core.PollControlV1(ticket, sizeof(res), &res) == api::Error::Ok,
            "v1 actorless poll succeeds");
        Check(res.status != api::Error::Pending,
            "v1 actorless command reached terminal state without actor tick");
        const auto status = res.status;
        Check(core.ReleaseControlV1(ticket) == api::Error::Ok,
            "v1 actorless ticket released");
        return status;
    }
}

static void TestControlV1()
{
    using namespace ControlV1Test;

    BeginTest("control_v1_layout_and_validation");
    static_assert(std::is_standard_layout_v<GakuMotionCameraSampleV1> &&
        std::is_trivially_copyable_v<GakuMotionCameraSampleV1>);
    static_assert(std::is_standard_layout_v<GakuMotionPhysicsDiagSlotV1> &&
        std::is_trivially_copyable_v<GakuMotionPhysicsDiagSlotV1>);
    static_assert(std::is_standard_layout_v<GakuMotionPhysicsDiagSummaryV1> &&
        std::is_trivially_copyable_v<GakuMotionPhysicsDiagSummaryV1>);
    static_assert(std::is_standard_layout_v<GakuMotionFaceDiagQueryV1> &&
        std::is_trivially_copyable_v<GakuMotionFaceDiagQueryV1>);
    static_assert(std::is_standard_layout_v<GakuMotionFaceDiagHeaderV1> &&
        std::is_trivially_copyable_v<GakuMotionFaceDiagHeaderV1>);
    static_assert(std::is_standard_layout_v<GakuMotionBurstSlotV1> &&
        std::is_trivially_copyable_v<GakuMotionBurstSlotV1>);
    static_assert(std::is_standard_layout_v<GakuMotionBurstSummaryV1> &&
        std::is_trivially_copyable_v<GakuMotionBurstSummaryV1>);
    static_assert(std::is_standard_layout_v<GakuMotionDiagnosticsServiceV1> &&
        std::is_trivially_copyable_v<GakuMotionDiagnosticsServiceV1>);

    const auto tempRoot = std::filesystem::temp_directory_path() /
        ("gkmotion_control_v1_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    {
        GakuMotion::Core core;
        Prepare(core, tempRoot / "case1");
        const auto st = State(core);
        Check(st.available == 1u && st.motionGeneration == 7 && st.libraryRevision == 11 &&
            st.totalFrames == 300 && st.fps == 30.0f && st.duration == 10.0f &&
            std::strcmp(st.loadedMotionKey, "fixture") == 0,
            "v1 state reflects core session, revisions, and timeline");

        api::State badSize{};
        Check(core.ReadControlV1State(sizeof(badSize) - 1, &badSize) == api::Error::SizeMismatch &&
            core.ReadControlV1State(sizeof(badSize), nullptr) == api::Error::InvalidArgument,
            "v1 query checks null and size mismatch");

        uint64_t ticket = 99;
        auto invalid = MakeCommand(core, api::CommandKind::Seek);
        invalid.apiVersion = api::Version + 1;
        Check(core.SubmitControlV1(&invalid, &ticket) == api::Error::VersionMismatch && ticket == 0,
            "v1 rejects version mismatch without issuing a ticket");
        invalid.apiVersion = api::Version;
        invalid.structSize = sizeof(invalid) - 1;
        Check(core.SubmitControlV1(&invalid, &ticket) == api::Error::SizeMismatch,
            "v1 rejects structSize mismatch");
        invalid.structSize = sizeof(invalid);
        invalid.kind = static_cast<api::CommandKind>(999);
        Check(core.SubmitControlV1(&invalid, &ticket) == api::Error::Unsupported,
            "v1 rejects unknown command kind");

        invalid.kind = api::CommandKind::Speed;
        invalid.transport.value = 0.0f;
        Check(core.SubmitControlV1(&invalid, &ticket) == api::Error::InvalidArgument,
            "v1 rejects speed out of [0.1, 5.0]");
        invalid.kind = api::CommandKind::SetVolume;
        invalid.transport.value = 1.5f;
        Check(core.SubmitControlV1(&invalid, &ticket) == api::Error::InvalidArgument,
            "v1 rejects volume out of [0, 1]");
        invalid.kind = api::CommandKind::ApplyStagePreset;
        invalid.stage.presetIndex = 6;
        Check(core.SubmitControlV1(&invalid, &ticket) == api::Error::InvalidArgument,
            "v1 rejects stage preset outside 0..5");
        invalid.kind = api::CommandKind::SetFacialWeights;
        invalid.fieldMask = 1ull << 60;
        Check(core.SubmitControlV1(&invalid, &ticket) == api::Error::InvalidArgument,
            "v1 rejects unknown fieldMask bits");
    }

    BeginTest("control_v1_transport_load_and_formation_sync");
    {
        GakuMotion::Core core;
        Prepare(core, tempRoot / "case2");
        const auto trackDir = tempRoot / "case2" / "motions" / "song_a";
        WriteClipFrames(trackDir / "motion.gkclip", 10, 30.0f);
        WriteClipFrames(tempRoot / "case2" / "motions" / "song_b" / "motion.gkclip", 10, 30.0f);
        Check(core.RefreshMotionLibrary(), "library refresh picks up synthetic tracks");

        // Verify TrackInfo query and stale revision rejection
        api::TrackInfo tr{};
        Check(core.ReadControlV1Track(core.libraryRevision, 0, sizeof(tr), &tr) == api::Error::Ok &&
            std::strcmp(tr.key, "song_a") == 0,
            "ReadControlV1Track returns track metadata");
        Check(core.ReadControlV1Track(core.libraryRevision + 1, 0, sizeof(tr), &tr) == api::Error::StaleMotion &&
            core.ReadControlV1Track(core.libraryRevision, 99, sizeof(tr), &tr) == api::Error::NotFound,
            "ReadControlV1Track enforces libraryRevision and index bounds");

        // Simulate active formation with two scene actors
        void* actorA = reinterpret_cast<void*>(0x101);
        void* actorB = reinterpret_cast<void*>(0x102);
        core.PublishSceneActors({
            {actorA, 1, "hski", "咲季"},
            {actorB, 2, "fktn", "ことね"}
        });
        core.currentActor = actorA;
        Check(core.formation.active && core.formation.slots.size() >= 2,
            "PublishSceneActors activates 2-actor formation");

        // Load during formation with autoplay
        auto load = MakeCommand(core, api::CommandKind::Load);
        std::snprintf(load.load.motionKey, sizeof(load.load.motionKey), "song_a");
        load.flags = api::CommandFlag_Autoplay;
        Check(RunActor(core, load) == api::Error::Ok &&
            core.loadedMotionKey == "song_a" &&
            core.player.state == GakuMotion::PlaybackState::Playing,
            "v1 Load supports autoplay in active formation");

        const uint64_t tok0 = core.formation.slots[0].actorToken;
        const uint64_t tok1 = core.formation.slots[1].actorToken;
        auto track0 = [&]() -> GakuMotion::MotionPlayer* {
            const auto it = core.formationTracks.find(tok0);
            return it != core.formationTracks.end() ? it->second.get() : nullptr;
        };
        auto track1 = [&]() -> GakuMotion::MotionPlayer* {
            const auto it = core.formationTracks.find(tok1);
            return it != core.formationTracks.end() ? it->second.get() : nullptr;
        };
        Check(track0() && track1(), "formationTracks populated for both slots");

        // Pause / Seek / Speed / Resume sync formation tracks
        auto pause = MakeCommand(core, api::CommandKind::Pause);
        Check(RunActor(core, pause) == api::Error::Ok &&
            core.player.state == GakuMotion::PlaybackState::Paused &&
            track0() && track0()->state == GakuMotion::PlaybackState::Paused,
            "v1 Pause syncs formationTracks state");

        auto seek = MakeCommand(core, api::CommandKind::Seek);
        seek.transport.value = 0.2f;
        Check(RunActor(core, seek) == api::Error::Ok &&
            std::fabs(core.player.currentTime - 0.2f) < 1e-4f &&
            track1() && std::fabs(track1()->currentTime - 0.2f) < 1e-4f,
            "v1 Seek syncs formationTracks currentTime");

        auto speed = MakeCommand(core, api::CommandKind::Speed);
        speed.transport.value = 1.5f;
        Check(RunActor(core, speed) == api::Error::Ok &&
            std::fabs(core.player.playbackSpeedMultiplier - 1.5f) < 1e-4f &&
            track0() && std::fabs(track0()->playbackSpeedMultiplier - 1.5f) < 1e-4f,
            "v1 Speed syncs formationTracks speed");

        auto resume = MakeCommand(core, api::CommandKind::Resume);
        Check(RunActor(core, resume) == api::Error::Ok &&
            core.player.state == GakuMotion::PlaybackState::Playing &&
            track0() && track0()->state == GakuMotion::PlaybackState::Playing,
            "v1 Resume restores Playing and syncs formationTracks");

        auto seekFrame = MakeCommand(core, api::CommandKind::SeekFrame);
        seekFrame.transport.frame = 3;
        Check(RunActor(core, seekFrame) == api::Error::Ok &&
            core.player.state == GakuMotion::PlaybackState::Paused &&
            core.player.navigationFrame == 3,
            "v1 SeekFrame inspects exact frame and pauses");

        auto stepFrame = MakeCommand(core, api::CommandKind::StepFrame);
        stepFrame.transport.delta = 1;
        Check(RunActor(core, stepFrame) == api::Error::Ok &&
            core.player.navigationFrame == 4,
            "v1 StepFrame advances by +1 frame");

        // Solo Offset rejected during active formation
        auto off = MakeCommand(core, api::CommandKind::Offset);
        off.offset = {1.0f, 0.0f, 0.0f};
        Check(RunActor(core, off) == api::Error::Unsupported,
            "v1 solo Offset is Unsupported during active formation");

        // Formation commands
        auto selSlot = MakeCommand(core, api::CommandKind::FormationSelectSlot);
        selSlot.formation.slotIndex = 1;
        Check(RunActor(core, selSlot) == api::Error::Ok && core.formation.selectedSlotIndex == 1,
            "v1 FormationSelectSlot selects slot 1");

        auto slotOff = MakeCommand(core, api::CommandKind::FormationSetSlotOffset);
        slotOff.formation.slotIndex = 1;
        slotOff.formation.offset = {0.5f, 0.1f, -0.2f};
        slotOff.formation.yawDegrees = 45.0f;
        Check(RunActor(core, slotOff) == api::Error::Ok &&
            std::fabs(core.formation.slots[1].offset.x - 0.5f) < 1e-4f &&
            std::fabs(core.formation.slots[1].yawDegrees - 45.0f) < 1e-4f,
            "v1 FormationSetSlotOffset updates slot placement");

        api::FormationState fm{};
        Check(core.ReadControlV1Formation(sizeof(fm), &fm) == api::Error::Ok &&
            fm.active == 1u && fm.selectedSlotIndex == 1,
            "ReadControlV1Formation reflects updated formation state");
        api::FormationSlot fmSlot{};
        Check(core.ReadControlV1FormationSlot(fm.revision, 1, sizeof(fmSlot), &fmSlot) == api::Error::Ok &&
            std::fabs(fmSlot.yawDegrees - 45.0f) < 1e-4f,
            "ReadControlV1FormationSlot returns slot 1 metadata");
        Check(core.ReadControlV1FormationSlot(fm.revision + 1, 1, sizeof(fmSlot), &fmSlot) == api::Error::StaleMotion,
            "ReadControlV1FormationSlot rejects stale formationRevision");

        auto setVol = MakeCommand(core, api::CommandKind::SetVolume);
        setVol.transport.value = 0.4f;
        setVol.flags = api::CommandFlag_Save;
        Check(RunActor(core, setVol) == api::Error::Ok &&
            std::fabs(core.player.musicVolume - 0.4f) < 1e-4f,
            "v1 SetVolume updates and saves musicVolume");

        auto setMode = MakeCommand(core, api::CommandKind::SetPlayMode);
        setMode.transport.playMode = static_cast<uint32_t>(api::PlayMode::Shuffle);
        Check(RunActor(core, setMode) == api::Error::Ok &&
            core.playlist.mode == GakuMotion::PlaylistMode::Shuffle,
            "v1 SetPlayMode updates playlist mode");
    }

    BeginTest("control_v1_stage_camera_facial_and_actorless_domains");
    {
        GakuMotion::Core core;
        Prepare(core, tempRoot / "case3");
        core.currentActor = nullptr; // Explicitly test actorless execution first!

        // 1. Actorless SetStudio + ResetStudio
        auto studioCmd = MakeCommand(core, api::CommandKind::SetStudio);
        studioCmd.fieldMask = api::StudioField_LightingEnabled | api::StudioField_LightingKeyIntensity;
        studioCmd.studio.lighting.enabled = 1;
        studioCmd.studio.lighting.keyIntensity = 2.5f;
        Check(RunActorless(core, studioCmd) == api::Error::Ok &&
            core.studioSettings.lighting.enabled &&
            std::fabs(core.studioSettings.lighting.keyIntensity - 2.5f) < 1e-4f,
            "v1 SetStudio completes without active actor");

        api::StudioState studioSt{};
        Check(core.ReadControlV1Studio(sizeof(studioSt), &studioSt) == api::Error::Ok &&
            studioSt.config.lighting.enabled == 1u &&
            std::fabs(studioSt.config.lighting.keyIntensity - 2.5f) < 1e-4f,
            "ReadControlV1Studio reflects updated studio settings");

        auto resetStudio = MakeCommand(core, api::CommandKind::ResetStudio);
        Check(RunActorless(core, resetStudio) == api::Error::Ok &&
            !core.studioSettings.lighting.enabled,
            "v1 ResetStudio completes actorless");

        // 2. Actorless SetStageLoadReplacement
        auto loadRep = MakeCommand(core, api::CommandKind::SetStageLoadReplacement);
        std::snprintf(loadRep.stage.loadReplacementKey, sizeof(loadRep.stage.loadReplacementKey),
            "env_3d_live_all001-00-noon");
        Check(RunActorless(core, loadRep) == api::Error::Ok &&
            core.stageManager.GetLoadReplacementKey() == "env_3d_live_all001-00-noon",
            "v1 SetStageLoadReplacement completes actorless");

        // 3. Actorless SetGaze
        auto gazeCmd = MakeCommand(core, api::CommandKind::SetGaze);
        gazeCmd.fieldMask = api::GazeField_Mode | api::GazeField_EyeWeight;
        gazeCmd.gaze.mode = static_cast<uint32_t>(api::GazeMode::DesktopOn);
        gazeCmd.gaze.eyeWeight = 0.85f;
        Check(RunActorless(core, gazeCmd) == api::Error::Ok,
            "v1 SetGaze completes actorless");
        api::GazeState gazeSt{};
        Check(core.ReadControlV1Gaze(sizeof(gazeSt), &gazeSt) == api::Error::Ok &&
            gazeSt.mode == static_cast<uint32_t>(api::GazeMode::DesktopOn) &&
            std::fabs(gazeSt.eyeWeight - 0.85f) < 1e-4f,
            "ReadControlV1Gaze reflects partial update");

        // 4. Actorless Bone overrides
        auto boneCmd = MakeCommand(core, api::CommandKind::SetBoneOverride);
        boneCmd.bone.humanoidId = 13;
        boneCmd.bone.eulerDeg = {5.0f, 1.0f, -2.0f};
        boneCmd.bone.enabled = 1;
        boneCmd.flags = api::CommandFlag_Symmetrical;
        Check(RunActorless(core, boneCmd) == api::Error::Ok,
            "v1 SetBoneOverride completes actorless with symmetry");
        api::BoneState boneSt{};
        Check(core.ReadControlV1BoneState(sizeof(boneSt), &boneSt) == api::Error::Ok &&
            boneSt.effectiveCount == 2,
            "ReadControlV1BoneState reports 2 symmetrical overrides");
        api::BoneOverrideItem boneItem{};
        Check(core.ReadControlV1BoneByHumanoidId(14, sizeof(boneItem), &boneItem) == api::Error::Ok &&
            std::fabs(boneItem.eulerDeg.y + 1.0f) < 1e-4f,
            "ReadControlV1BoneByHumanoidId returns mirrored right arm override");

        auto boneMaster = MakeCommand(core, api::CommandKind::SetBoneMaster);
        boneMaster.bone.masterEnabled = 0;
        Check(RunActorless(core, boneMaster) == api::Error::Ok && !core.masterOverridesEnabled,
            "v1 SetBoneMaster toggles master switch actorless");

        auto saveGlobal = MakeCommand(core, api::CommandKind::SaveBoneOverrides);
        saveGlobal.flags = api::CommandFlag_SaveToGlobal;
        Check(RunActorless(core, saveGlobal) == api::Error::Ok &&
            std::filesystem::exists(MotionPathFromUtf8(core.globalOverridePath)),
            "v1 SaveBoneOverrides(SaveToGlobal) persists global overrides actorless");

        // 5. Actorless SetExperiments (in-memory without writing control.json)
        Check(!std::filesystem::exists(MotionPathFromUtf8(core.configRoot + "/control.json")),
            "control.json does not exist before SetExperiments");
        auto expCmd = MakeCommand(core, api::CommandKind::SetExperiments);
        expCmd.fieldMask = api::ExperimentField_SecondaryPhysicsBackend |
            api::ExperimentField_MikuMouthFitTri |
            api::ExperimentField_MuteNativeSoundEffects |
            api::ExperimentField_SelectedMouthWeight;
        expCmd.experiments.secondaryPhysicsBackend = 1;
        expCmd.experiments.mikuMouthFitTri = 0;
        expCmd.experiments.muteNativeSoundEffects = 0;
        expCmd.experiments.selectedMouthWeight = 1.4f;
        Check(RunActorless(core, expCmd) == api::Error::Ok,
            "v1 SetExperiments completes actorless");
        Check(!std::filesystem::exists(MotionPathFromUtf8(core.configRoot + "/control.json")) &&
            !std::filesystem::exists(MotionPathFromUtf8(core.configRoot + "/native_audio.json")),
            "v1 SetExperiments never touches control.json or native_audio.json");
        api::ExperimentState expSt{};
        Check(core.ReadControlV1Experiments(sizeof(expSt), &expSt) == api::Error::Ok &&
            expSt.secondaryPhysicsBackend == 1u &&
            expSt.beforeQuartzExperiment == 0u &&
            expSt.preserveAnimator == 0u &&
            expSt.mikuMouthFitTri == 0 &&
            expSt.effectiveMikuMouthFit == 0u &&
            expSt.muteNativeSoundEffects == 0u &&
            std::fabs(expSt.selectedMouthWeight - 1.4f) < 1e-4f,
            "ReadControlV1Experiments reflects all live experiment states");

        auto grounding = MakeCommand(core, api::CommandKind::SetFootGrounding);
        grounding.fieldMask = api::FootGroundingField_Enabled | api::FootGroundingField_ContactHeight;
        grounding.footGrounding = {0, 0, .045f, 0.f, 0.f, 0.f};
        Check(RunActorless(core, grounding) == api::Error::Ok && !core.footGroundingSettings.enabled &&
            core.footGroundingSettings.contactHeightM == .045f, "v1 persists masked grounding settings");
        grounding.fieldMask = api::FootGroundingField_Diagnostics;
        grounding.footGrounding.diagnostics = 1;
        Check(RunActorless(core, grounding) == api::Error::Ok, "v1 atomically replaces a saved grounding file");
        core.footGroundingSettings = {};
        core.LoadFootGroundingSettings();
        Check(!core.footGroundingSettings.enabled && core.footGroundingSettings.diagnostics &&
            core.footGroundingSettings.contactHeightM == .045f && core.footGroundingSettings.maxHipsDropM == .08f,
            "saved grounding settings round-trip with other fields preserved");
        Check(core.ReadControlV1Experiments(sizeof(expSt), &expSt) == api::Error::Ok &&
            expSt.footGrounding.enabled == 0 && expSt.footGrounding.diagnostics == 1,
            "extended v1 experiment snapshot returns grounding settings");
        expSt.footGrounding = {};
        Check(core.ReadControlV1Experiments(api::LegacyExperimentStateSize, &expSt) == api::Error::Ok &&
            expSt.structSize == api::LegacyExperimentStateSize && expSt.footGrounding.diagnostics == 0,
            "older v1-sized experiment queries write only the original bytes");

        // 6. Actor-required SetStage side effects & SetFacialWeights & SetCamera
        core.currentActor = reinterpret_cast<void*>(1);
        auto stageCmd = MakeCommand(core, api::CommandKind::SetStage);
        stageCmd.fieldMask = api::StageField_HideBackground | api::StageField_LightingEffectsEnabled;
        stageCmd.stage.visual.hideBackground = 1;
        stageCmd.stage.visual.lightingEffectsEnabled = 0;
        Check(RunActor(core, stageCmd) == api::Error::Ok,
            "v1 SetStage executes on actor drain");
        api::StageState stageSt{};
        Check(core.ReadControlV1Stage(sizeof(stageSt), &stageSt) == api::Error::Ok &&
            stageSt.hideBackground == 1u &&
            stageSt.greenScreenActive == 1u &&
            stageSt.overrideCameraClear == 1u &&
            stageSt.lightingEffectsEnabled == 0u &&
            std::strcmp(stageSt.loadReplacementKey, "env_3d_live_all001-00-noon") == 0 &&
            core.camera.settings.actorShadowExperimentMode == 2,
            "v1 SetStage triggers Core cross-domain side effects and preserves loadReplacementKey");

        auto facialCmd = MakeCommand(core, api::CommandKind::SetFacialWeights);
        facialCmd.facial.slotIndex = -1;
        facialCmd.fieldMask = api::FacialField_Eye;
        facialCmd.facial.weights.eye = 0.65f;
        Check(RunActor(core, facialCmd) == api::Error::Ok,
            "v1 SetFacialWeights partial update succeeds");
        api::FacialState facialSt{};
        Check(core.ReadControlV1Facial(-1, sizeof(facialSt), &facialSt) == api::Error::Ok &&
            std::fabs(facialSt.eye - 0.65f) < 1e-4f &&
            std::fabs(facialSt.mouth - 1.4f) < 1e-4f,
            "ReadControlV1Facial preserves unmasked weights");

        auto resetFacial = MakeCommand(core, api::CommandKind::ResetFacialWeights);
        resetFacial.facial.slotIndex = -1;
        Check(RunActor(core, resetFacial) == api::Error::Ok &&
            core.ReadControlV1Facial(-1, sizeof(facialSt), &facialSt) == api::Error::Ok &&
            std::fabs(facialSt.eye - 1.0f) < 1e-4f &&
            std::fabs(facialSt.mouth - 1.0f) < 1e-4f,
            "v1 ResetFacialWeights restores 1.0 weights");

        // Camera partial update (disabled so no camera bridge required)
        auto camCmd = MakeCommand(core, api::CommandKind::SetCamera);
        camCmd.fieldMask = api::CameraField_Enabled | api::CameraField_FollowFov;
        camCmd.camera.enabled = 0;
        camCmd.camera.followFov = 52.0f;
        Check(RunActor(core, camCmd) == api::Error::Ok,
            "v1 SetCamera partial update succeeds");
        api::CameraState camSt{};
        Check(core.ReadControlV1Camera(sizeof(camSt), &camSt) == api::Error::Ok &&
            camSt.config.enabled == 0u &&
            std::fabs(camSt.config.followFov - 52.0f) < 1e-4f,
            "ReadControlV1Camera reflects updated camera config");
    }

    BeginTest("control_v1_capacity_and_cancellation");
    {
        GakuMotion::Core core;
        Prepare(core, tempRoot / "case4");
        uint64_t tickets[api::MaxOutstanding]{};
        for (uint32_t i = 0; i < api::MaxOutstanding; ++i)
        {
            const auto cmd = MakeCommand(core, api::CommandKind::Stop);
            Check(core.SubmitControlV1(&cmd, &tickets[i]) == api::Error::Pending,
                "v1 accepts request within MaxOutstanding capacity");
        }
        uint64_t overflowTicket = 1;
        const auto overflowCmd = MakeCommand(core, api::CommandKind::Stop);
        Check(core.SubmitControlV1(&overflowCmd, &overflowTicket) == api::Error::Busy && overflowTicket == 0,
            "v1 returns Busy when MaxOutstanding tickets are outstanding");
        Check(core.ReleaseControlV1(tickets[0]) == api::Error::Busy,
            "v1 release(Pending) returns Busy");

        core.SetControlActive(false);
        api::Result cancelled{};
        Check(core.PollControlV1(tickets[0], sizeof(cancelled), &cancelled) == api::Error::Ok &&
            cancelled.status == api::Error::Unavailable,
            "v1 SetControlActive(false) cancels pending requests to Unavailable");
        for (uint32_t i = 0; i < api::MaxOutstanding; ++i)
        {
            Check(core.ReleaseControlV1(tickets[i]) == api::Error::Ok,
                "v1 cancelled tickets can be released");
        }
    }

    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
}
