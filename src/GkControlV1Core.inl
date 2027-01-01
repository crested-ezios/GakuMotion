// Included inside Core. All state access is guarded by stateMutex; mutations
// execute on the Unity main thread (actor tick or actorless MotionTick drain).
		static bool IsActorlessControlV1Command(control_v1::CommandKind kind) noexcept
		{
			using K = control_v1::CommandKind;
			switch (kind)
			{
			case K::RefreshLibrary:
			case K::SetStageLoadReplacement:
			case K::SetStudio:
			case K::ResetStudio:
			case K::SetExperiments:
			case K::SetGaze:
			case K::SetBoneMaster:
			case K::SetBoneOverride:
			case K::ResetBoneOverride:
			case K::ResetAllBoneOverrides:
			case K::ReloadBoneOverrides:
			case K::SaveBoneOverrides:
				return true;
			default:
				return false;
			}
		}

		static bool ControlV1NeedsMotionGeneration(control_v1::CommandKind kind, uint64_t fieldMask) noexcept
		{
			using K = control_v1::CommandKind;
			switch (kind)
			{
			case K::Load:
			case K::Play:
			case K::Pause:
			case K::Resume:
			case K::Stop:
			case K::Reload:
			case K::Cycle:
			case K::Seek:
			case K::SeekFrame:
			case K::StepFrame:
			case K::Speed:
			case K::Offset:
			case K::FormationSelectSlot:
			case K::FormationSwapSlots:
			case K::FormationSetSlotOffset:
			case K::FormationResetSlotOffset:
			case K::FormationSaveSlotOffset:
			case K::FormationSetSlotSource:
			case K::FormationAssignTrack:
			case K::SetFacialWeights:
			case K::ResetFacialWeights:
				return true;
			case K::SetExperiments:
				return ((fieldMask ? fieldMask : control_v1::ExperimentField_All) &
					control_v1::ExperimentField_SelectedMouthWeight) != 0;
			default:
				return false;
			}
		}

		static bool ControlV1NeedsFormationRevision(control_v1::CommandKind kind) noexcept
		{
			using K = control_v1::CommandKind;
			switch (kind)
			{
			case K::FormationSelectSlot:
			case K::FormationSwapSlots:
			case K::FormationSetSlotOffset:
			case K::FormationResetSlotOffset:
			case K::FormationSaveSlotOffset:
			case K::FormationSetSlotSource:
			case K::FormationAssignTrack:
				return true;
			default:
				return false;
			}
		}

		template<std::size_t N>
		static void CopyControlV1String(char (&dst)[N], const std::string& src) noexcept
		{
			std::snprintf(dst, N, "%s", src.c_str());
		}

		static control_v1::CameraConfig ExportControlV1CameraConfig(const CameraSettings& s) noexcept
		{
			control_v1::CameraConfig out{};
			out.enabled = s.enabled ? 1u : 0u;
			out.mode = static_cast<uint32_t>(s.mode);
			out.followBehavior = static_cast<uint32_t>(s.followBehavior);
			out.followTarget = static_cast<uint32_t>(s.followTarget);
			out.followSlotIndex = s.followSlotIndex;
			out.followActor = s.followActor ? 1u : 0u;
			out.followPlacementYaw = s.followPlacementYaw ? 1u : 0u;
			out.limitToScene = s.limitToScene ? 1u : 0u;
			out.boundsMin = {s.boundsMin.x, s.boundsMin.y, s.boundsMin.z};
			out.boundsMax = {s.boundsMax.x, s.boundsMax.y, s.boundsMax.z};
			out.followOffset = {s.followOffset.x, s.followOffset.y, s.followOffset.z};
			out.targetOffset = {s.targetOffset.x, s.targetOffset.y, s.targetOffset.z};
			out.vmdOffset = {s.vmdOffset.x, s.vmdOffset.y, s.vmdOffset.z};
			out.vmdRangeScale = s.vmdRangeScale;
			out.vmdScaleAroundActor = s.vmdScaleAroundActor ? 1u : 0u;
			out.followFactor = {s.followFactor.x, s.followFactor.y, s.followFactor.z};
			out.followRate = {s.followRate.x, s.followRate.y, s.followRate.z};
			out.followFov = s.followFov;
			out.srpFinalOverwriteFallback = s.srpFinalOverwriteFallback ? 1u : 0u;
			out.actorShadowExperimentMode = s.actorShadowExperimentMode;
			out.studioFocusMode = static_cast<uint32_t>(s.studioFocusMode);
			out.studioFocusDistance = s.studioFocusDistance;
			out.transformTrack = {
				{s.transformTrack.position.x, s.transformTrack.position.y, s.transformTrack.position.z},
				{s.transformTrack.rotation.x, s.transformTrack.rotation.y, s.transformTrack.rotation.z}};
			out.transformFollowMove = {
				{s.transformFollowMove.position.x, s.transformFollowMove.position.y, s.transformFollowMove.position.z},
				{s.transformFollowMove.rotation.x, s.transformFollowMove.rotation.y, s.transformFollowMove.rotation.z}};
			out.transformLookAt = {
				{s.transformLookAt.position.x, s.transformLookAt.position.y, s.transformLookAt.position.z},
				{s.transformLookAt.rotation.x, s.transformLookAt.rotation.y, s.transformLookAt.rotation.z}};
			out.usePerModeTransforms = s.usePerModeTransforms ? 1u : 0u;
			return out;
		}

		static CameraSettings MergeControlV1CameraConfig(
			const CameraSettings& base, const control_v1::CameraConfig& src, uint64_t fieldMask) noexcept
		{
			using namespace control_v1;
			CameraSettings out = base;
			const uint64_t mask = fieldMask ? fieldMask : CameraField_All;
			if (mask & CameraField_Enabled) out.enabled = src.enabled != 0;
			if (mask & CameraField_Mode) out.mode = static_cast<GakuMotion::CameraMode>(src.mode);
			if (mask & CameraField_FollowBehavior) out.followBehavior = static_cast<GakuMotion::FollowBehavior>(src.followBehavior);
			if (mask & CameraField_FollowTarget) out.followTarget = static_cast<GakuMotion::CameraFollowTarget>(src.followTarget);
			if (mask & CameraField_FollowSlotIndex) out.followSlotIndex = src.followSlotIndex;
			if (mask & CameraField_FollowActor) out.followActor = src.followActor != 0;
			if (mask & CameraField_FollowPlacementYaw) out.followPlacementYaw = src.followPlacementYaw != 0;
			if (mask & CameraField_LimitToScene) out.limitToScene = src.limitToScene != 0;
			if (mask & CameraField_BoundsMin) out.boundsMin = {src.boundsMin.x, src.boundsMin.y, src.boundsMin.z};
			if (mask & CameraField_BoundsMax) out.boundsMax = {src.boundsMax.x, src.boundsMax.y, src.boundsMax.z};
			if (mask & CameraField_FollowOffset) out.followOffset = {src.followOffset.x, src.followOffset.y, src.followOffset.z};
			if (mask & CameraField_TargetOffset) out.targetOffset = {src.targetOffset.x, src.targetOffset.y, src.targetOffset.z};
			if (mask & CameraField_VmdOffset) out.vmdOffset = {src.vmdOffset.x, src.vmdOffset.y, src.vmdOffset.z};
			if (mask & CameraField_VmdRangeScale) out.vmdRangeScale = src.vmdRangeScale;
			if (mask & CameraField_VmdScaleAroundActor) out.vmdScaleAroundActor = src.vmdScaleAroundActor != 0;
			if (mask & CameraField_FollowFactor) out.followFactor = {src.followFactor.x, src.followFactor.y, src.followFactor.z};
			if (mask & CameraField_FollowRate) out.followRate = {src.followRate.x, src.followRate.y, src.followRate.z};
			if (mask & CameraField_FollowFov) out.followFov = src.followFov;
			if (mask & CameraField_SrpFinalOverwriteFallback) out.srpFinalOverwriteFallback = src.srpFinalOverwriteFallback != 0;
			if (mask & CameraField_ActorShadowExperimentMode) out.actorShadowExperimentMode = src.actorShadowExperimentMode;
			if (mask & CameraField_StudioFocusMode) out.studioFocusMode = static_cast<GakuMotion::StudioFocusMode>(src.studioFocusMode);
			if (mask & CameraField_StudioFocusDistance) out.studioFocusDistance = src.studioFocusDistance;
			if (mask & CameraField_TransformTrack)
			{
				out.transformTrack = {
					{src.transformTrack.position.x, src.transformTrack.position.y, src.transformTrack.position.z},
					{src.transformTrack.rotation.x, src.transformTrack.rotation.y, src.transformTrack.rotation.z}};
			}
			if (mask & CameraField_TransformFollowMove)
			{
				out.transformFollowMove = {
					{src.transformFollowMove.position.x, src.transformFollowMove.position.y, src.transformFollowMove.position.z},
					{src.transformFollowMove.rotation.x, src.transformFollowMove.rotation.y, src.transformFollowMove.rotation.z}};
			}
			if (mask & CameraField_TransformLookAt)
			{
				out.transformLookAt = {
					{src.transformLookAt.position.x, src.transformLookAt.position.y, src.transformLookAt.position.z},
					{src.transformLookAt.rotation.x, src.transformLookAt.rotation.y, src.transformLookAt.rotation.z}};
			}
			if (mask & CameraField_UsePerModeTransforms) out.usePerModeTransforms = src.usePerModeTransforms != 0;
			return out;
		}

		static studio::Settings MergeControlV1StudioConfig(
			const studio::Settings& base, const control_v1::StudioConfig& src, uint64_t fieldMask)
		{
			using namespace control_v1;
			studio::Settings out = base;
			const uint64_t mask = fieldMask ? fieldMask : StudioField_All;
			const auto& sl = src.lighting;
			auto& dl = out.lighting;
			if (mask & StudioField_LightingEnabled) dl.enabled = sl.enabled != 0;
			if (mask & StudioField_LightingActorStyle) dl.actorStyle = sl.actorStyle != 0;
			if (mask & StudioField_LightingDecalEnabled) dl.decalEnabled = sl.decalEnabled != 0;
			if (mask & StudioField_LightingKeyColor) dl.keyColor = {sl.keyColor[0], sl.keyColor[1], sl.keyColor[2]};
			if (mask & StudioField_LightingFillColor) dl.fillColor = {sl.fillColor[0], sl.fillColor[1], sl.fillColor[2]};
			if (mask & StudioField_LightingRimColor) dl.rimColor = {sl.rimColor[0], sl.rimColor[1], sl.rimColor[2]};
			if (mask & StudioField_LightingDecalTint) dl.decalTint = {sl.decalTint[0], sl.decalTint[1], sl.decalTint[2]};
			if (mask & StudioField_LightingKeyIntensity) dl.keyIntensity = sl.keyIntensity;
			if (mask & StudioField_LightingFillIntensity) dl.fillIntensity = sl.fillIntensity;
			if (mask & StudioField_LightingRimIntensity) dl.rimIntensity = sl.rimIntensity;
			if (mask & StudioField_LightingKeyYaw) dl.keyYaw = sl.keyYaw;
			if (mask & StudioField_LightingKeyPitch) dl.keyPitch = sl.keyPitch;
			if (mask & StudioField_LightingFillYaw) dl.fillYaw = sl.fillYaw;
			if (mask & StudioField_LightingFillPitch) dl.fillPitch = sl.fillPitch;
			if (mask & StudioField_LightingRimYaw) dl.rimYaw = sl.rimYaw;
			if (mask & StudioField_LightingRimPitch) dl.rimPitch = sl.rimPitch;
			if (mask & StudioField_LightingActorIntensity) dl.actorIntensity = sl.actorIntensity;
			if (mask & StudioField_LightingRimPower) dl.rimPower = sl.rimPower;
			if (mask & StudioField_LightingDecalIntensityScale) dl.decalIntensityScale = sl.decalIntensityScale;

			const auto& sv = src.video;
			auto& dv = out.video;
			if (mask & StudioField_VideoEnabled) dv.enabled = sv.enabled != 0;
			if (mask & StudioField_VideoPaused) dv.paused = sv.paused != 0;
			if (mask & StudioField_VideoLoop) dv.loop = sv.loop != 0;
			if (mask & StudioField_VideoDistance) dv.distance = sv.distance;
			if (mask & StudioField_VideoWidth) dv.width = sv.width;
			if (mask & StudioField_VideoOffsetX) dv.offsetX = sv.offsetX;
			if (mask & StudioField_VideoOffsetY) dv.offsetY = sv.offsetY;
			if (mask & StudioField_VideoPath) dv.path = sv.path;
			return out;
		}

		control_v1::Error ReadControlV1State(uint32_t size, control_v1::State* output)
		{
			using namespace control_v1;
			if (!output) return Error::InvalidArgument;
			if (size != sizeof(State)) return Error::SizeMismatch;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			SyncControlSession();
			State state;
			state.session = controlSession;
			state.motionGeneration = loadedMotionGeneration;
			state.libraryRevision = libraryRevision;
			state.formationRevision = formation.revision;
			state.actorEpoch = formation.actorEpoch;
			state.studioRevision = studioRevision;
			state.boneRevision = effectiveOverrides.revision;
			state.available = ControlReady() ? 1u : 0u;
			state.protectedContext = (captureSuspended || !InjectionAllowed()) ? 1u : 0u;
			state.captureSuspended = captureSuspended ? 1u : 0u;
			state.formationActive = formation.active ? 1u : 0u;
			state.playback = static_cast<uint32_t>(player.state);
			state.time = player.currentTime;
			state.duration = player.TimelineDuration();
			state.totalFrames = player.clip.total_frames;
			state.fps = player.clip.fps;
			state.speed = player.playbackSpeedMultiplier;
			state.musicVolume = player.musicVolume;
			state.playMode = static_cast<uint32_t>(playlist.mode);
			state.physicsBackend = static_cast<uint32_t>(std::clamp(config.secondaryPhysicsBackend, 0, 2));
			state.motionCount = static_cast<uint32_t>(motions.size());
			if (loadedMotionKey.size() >= sizeof(state.loadedMotionKey)) return Error::SizeMismatch;
			CopyControlV1String(state.loadedMotionKey, loadedMotionKey);
			const auto cameraState = camera.ReadSnapshot();
			state.cameraAvailable = cameraState.available ? 1u : 0u;
			state.cameraOwned = cameraState.owned ? 1u : 0u;
			state.cameraRestorePending = camera.captureRestorePending ? 1u : 0u;
			{
				std::lock_guard<std::mutex> stageLock(stageManager.stageMutex);
				state.sceneRestorePending = !stageManager.suspensionRestored ? 1u : 0u;
			}
			CopyControlV1String(state.cameraError,
				cameraState.followTargetError.empty() ? cameraState.error : cameraState.followTargetError);
			const auto& offset = player.controller.initialPositionOffset;
			state.actorOffset = {offset.x, offset.y, offset.z};
			*output = state;
			return Error::Ok;
		}

		control_v1::Error ReadControlV1Track(uint64_t revision, uint32_t index, uint32_t size, control_v1::TrackInfo* output)
		{
			using namespace control_v1;
			if (!output) return Error::InvalidArgument;
			if (size != sizeof(TrackInfo)) return Error::SizeMismatch;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			if (!controlActive) return Error::Unavailable;
			if (revision != libraryRevision) return Error::StaleMotion;
			if (index >= motions.size()) return Error::NotFound;
			const auto& entry = motions[index];
			if (entry.name.size() >= sizeof(output->key)) return Error::SizeMismatch;
			TrackInfo info;
			CopyControlV1String(info.key, entry.name);
			CopyControlV1String(info.title, entry.title);
			CopyControlV1String(info.subtitle, entry.subtitle);
			info.durationSeconds = entry.durationSeconds;
			info.totalFrames = entry.totalFrames;
			info.fps = entry.fps;
			info.isGroup = entry.isGroup ? 1u : 0u;
			info.positionCount = (entry.isGroup || !entry.positions.empty())
				? (std::max)(entry.positionCount, static_cast<int>(entry.positions.size()))
				: (std::max)(1, entry.positionCount);
			info.hasAudio = entry.hasAudio ? 1u : 0u;
			info.hasCamera = entry.hasCamera ? 1u : 0u;
			info.hasFacial = entry.hasFacial ? 1u : 0u;
			info.hasCover = entry.hasCover ? 1u : 0u;
			*output = info;
			return Error::Ok;
		}

		control_v1::Error ReadControlV1Formation(uint32_t size, control_v1::FormationState* output)
		{
			using namespace control_v1;
			if (!output) return Error::InvalidArgument;
			if (size != sizeof(FormationState)) return Error::SizeMismatch;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			FormationState state;
			state.revision = formation.revision;
			state.actorEpoch = formation.actorEpoch;
			state.active = formation.active ? 1u : 0u;
			state.available = formation.available ? 1u : 0u;
			state.verified = formation.verified ? 1u : 0u;
			state.isGroupSong = formation.isGroupSong ? 1u : 0u;
			state.trackPositionCount = formation.trackPositionCount;
			state.slotCount = static_cast<int32_t>(formation.slots.size());
			state.selectedSlotIndex = formation.selectedSlotIndex;
			*output = state;
			return Error::Ok;
		}

		control_v1::Error ReadControlV1FormationSlot(uint64_t revision, uint32_t slotIndex, uint32_t size, control_v1::FormationSlot* output)
		{
			using namespace control_v1;
			if (!output) return Error::InvalidArgument;
			if (size != sizeof(FormationSlot)) return Error::SizeMismatch;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			if (!controlActive) return Error::Unavailable;
			if (revision != formation.revision) return Error::StaleMotion;
			if (slotIndex >= formation.slots.size()) return Error::NotFound;
			const auto& src = formation.slots[slotIndex];
			FormationSlot dst;
			dst.actorToken = src.actorToken;
			dst.slotIndex = src.slotIndex;
			dst.occupied = src.occupied ? 1u : 0u;
			dst.isOverflow = src.isOverflow ? 1u : 0u;
			dst.sourceSlotIndex = src.sourceSlotIndex;
            // Formerly reserved word, zero means no loaded track. Preserve ABI size.
            if (HasMotionBinding(src.actorToken)) {
                const auto* bound=TrackForSlot(src.slotIndex);
                dst.reserved=bound ? (std::max)(1,int(bound->currentMotionSlot)) : 1;
            }
			dst.actorInstanceId = src.actorInstanceId;
			dst.offset = {src.offset.x, src.offset.y, src.offset.z};
			dst.yawDegrees = src.yawDegrees;
			dst.placementDirty = src.placementDirty ? 1u : 0u;
			dst.facialWeights = {src.facialWeights.overall, src.facialWeights.brow, src.facialWeights.eye, src.facialWeights.mouth};
			dst.hasActorBoneOverrides = src.hasActorBoneOverrides ? 1u : 0u;
			CopyControlV1String(dst.character, src.character);
			CopyControlV1String(dst.displayName, src.displayName);
			CopyControlV1String(dst.shortName, src.shortName);
			CopyControlV1String(dst.physicsBackend, src.physicsBackend);
			*output = dst;
			return Error::Ok;
		}

		control_v1::Error ReadControlV1Camera(uint32_t size, control_v1::CameraState* output)
		{
			using namespace control_v1;
			if (!output) return Error::InvalidArgument;
			if (size != sizeof(CameraState)) return Error::SizeMismatch;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			const auto snap = camera.ReadSnapshot();
			CameraState state;
			state.config = ExportControlV1CameraConfig(camera.settings);
			state.available = snap.available ? 1u : 0u;
			state.owned = snap.owned ? 1u : 0u;
			state.hasTrack = snap.hasTrack ? 1u : 0u;
			state.restorePending = camera.captureRestorePending ? 1u : 0u;
			CopyControlV1String(state.error,
				snap.followTargetError.empty() ? snap.error : snap.followTargetError);
			*output = state;
			return Error::Ok;
		}

		control_v1::Error ReadControlV1Stage(uint32_t size, control_v1::StageState* output)
		{
			using namespace control_v1;
			if (!output) return Error::InvalidArgument;
			if (size != sizeof(StageState)) return Error::SizeMismatch;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			std::lock_guard<std::mutex> stageLock(stageManager.stageMutex);
			const auto& s = stageManager.settings;
			StageState state;
			state.hideBackground = s.hideBackground ? 1u : 0u;
			state.greenScreenActive = s.greenScreenActive ? 1u : 0u;
			for (int i = 0; i < 4; ++i) state.greenScreenColor[i] = s.greenScreenColor[i];
			state.screenDistance = s.screenDistance;
			state.screenScale = s.screenScale;
			state.screenHeightOffset = s.screenHeightOffset;
			state.overrideCameraClear = s.overrideCameraClear ? 1u : 0u;
			state.selectedPresetIndex = s.selectedPresetIndex;
			state.lightingEffectsEnabled = s.lightingEffectsEnabled ? 1u : 0u;
			state.customNodeControl = s.customNodeControl ? 1u : 0u;
			state.stageFloorYOffset = s.stageFloorYOffset;
			state.stageYawOffset = s.stageYawOffset;
			state.stagePosXOffset = s.stagePosXOffset;
			state.stagePosZOffset = s.stagePosZOffset;
			state.restorePending = !stageManager.suspensionRestored ? 1u : 0u;
			CopyControlV1String(state.loadReplacementKey, s.loadReplacementKey);
			CopyControlV1String(state.sceneName, stageManager.currentSceneName);
			*output = state;
			return Error::Ok;
		}

		control_v1::Error ReadControlV1Facial(int32_t slotIndex, uint32_t size, control_v1::FacialState* output)
		{
			using namespace control_v1;
			if (!output) return Error::InvalidArgument;
			if (size != sizeof(FacialState)) return Error::SizeMismatch;
			if (slotIndex < -1) return Error::InvalidArgument;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			int32_t resolvedSlot = slotIndex;
			FacialWeights w = player.controller.facialWeights;
			if (slotIndex == -1)
			{
				resolvedSlot = HasSlot(formation.selectedSlotIndex) ? formation.selectedSlotIndex : 0;
				if (formation.active && HasSlot(formation.selectedSlotIndex))
				{
					w = formation.slots[static_cast<size_t>(formation.selectedSlotIndex)].facialWeights;
				}
			}
			else
			{
				if (!HasSlot(slotIndex)) return Error::NotFound;
				if (formation.active || slotIndex != formation.selectedSlotIndex)
				{
					w = formation.slots[static_cast<size_t>(slotIndex)].facialWeights;
				}
			}
			FacialState state;
			state.slotIndex = resolvedSlot;
			state.overall = w.overall;
			state.brow = w.brow;
			state.eye = w.eye;
			state.mouth = w.mouth;
			*output = state;
			return Error::Ok;
		}

		control_v1::Error ReadControlV1BoneState(uint32_t size, control_v1::BoneState* output)
		{
			using namespace control_v1;
			if (!output) return Error::InvalidArgument;
			if (size != sizeof(BoneState)) return Error::SizeMismatch;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			BoneState state;
			state.revision = effectiveOverrides.revision;
			state.masterEnabled = masterOverridesEnabled ? 1u : 0u;
			state.effectiveCount = static_cast<uint32_t>(effectiveOverrides.offsets.size());
			*output = state;
			return Error::Ok;
		}

		control_v1::Error ReadControlV1BoneOverride(uint64_t revision, uint32_t index, uint32_t size, control_v1::BoneOverrideItem* output)
		{
			using namespace control_v1;
			if (!output) return Error::InvalidArgument;
			if (size != sizeof(BoneOverrideItem)) return Error::SizeMismatch;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			if (!controlActive) return Error::Unavailable;
			if (revision != effectiveOverrides.revision) return Error::StaleMotion;
			if (index >= effectiveOverrides.offsets.size()) return Error::NotFound;
			const auto& src = effectiveOverrides.offsets[index];
			BoneOverrideItem item;
			item.humanoidId = src.humanoidId;
			item.enabled = src.enabled ? 1u : 0u;
			item.spaceWorld = src.spaceWorld ? 1u : 0u;
			item.isDynamic = src.isDynamic ? 1u : 0u;
			item.eulerDeg = {src.eulerDeg.x, src.eulerDeg.y, src.eulerDeg.z};
			CopyControlV1String(item.boneName, src.boneName);
			*output = item;
			return Error::Ok;
		}

		control_v1::Error ReadControlV1BoneByHumanoidId(int32_t humanoidId, uint32_t size, control_v1::BoneOverrideItem* output)
		{
			using namespace control_v1;
			if (!output) return Error::InvalidArgument;
			if (size != sizeof(BoneOverrideItem)) return Error::SizeMismatch;
			if (humanoidId < 0) return Error::InvalidArgument;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			const char* bname = BoneOverrideSet::GetBoneNameByHumanoidId(humanoidId);
			const auto* found = effectiveOverrides.Find(humanoidId, bname ? bname : "");
			if (!found) return Error::NotFound;
			BoneOverrideItem item;
			item.humanoidId = found->humanoidId;
			item.enabled = found->enabled ? 1u : 0u;
			item.spaceWorld = found->spaceWorld ? 1u : 0u;
			item.isDynamic = found->isDynamic ? 1u : 0u;
			item.eulerDeg = {found->eulerDeg.x, found->eulerDeg.y, found->eulerDeg.z};
			CopyControlV1String(item.boneName, found->boneName);
			*output = item;
			return Error::Ok;
		}

		control_v1::Error ReadControlV1Gaze(uint32_t size, control_v1::GazeState* output)
		{
			using namespace control_v1;
			if (!output) return Error::InvalidArgument;
			if (size != sizeof(GazeState)) return Error::SizeMismatch;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			GazeState state;
			state.mode = static_cast<uint32_t>(lookAt.gazeMode.load());
			state.desktopLookAtEnabled = lookAt.desktopLookAtEnabled.load() ? 1u : 0u;
			state.vrifyQueryAvailable = lookAt.fnQueryVRifyGaze ? 1u : 0u;
			state.vrifyLiveGazeActive = lookAt.IsVRifyLiveGazeActive() ? 1u : 0u;
			state.eyeWeight = lookAt.eyeWeight.load();
			state.headWeight = lookAt.headWeight.load();
			state.bodyWeight = lookAt.bodyWeight.load();
			*output = state;
			return Error::Ok;
		}

		control_v1::Error ReadControlV1Studio(uint32_t size, control_v1::StudioState* output)
		{
			using namespace control_v1;
			if (!output) return Error::InvalidArgument;
			if (size != sizeof(StudioState)) return Error::SizeMismatch;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			StudioState state;
			state.revision = studioRevision;
			const auto& sl = studioSettings.lighting;
			auto& dl = state.config.lighting;
			dl.enabled = sl.enabled ? 1u : 0u;
			dl.actorStyle = sl.actorStyle ? 1u : 0u;
			dl.decalEnabled = sl.decalEnabled ? 1u : 0u;
			for (int i = 0; i < 3; ++i)
			{
				dl.keyColor[i] = sl.keyColor[i];
				dl.fillColor[i] = sl.fillColor[i];
				dl.rimColor[i] = sl.rimColor[i];
				dl.decalTint[i] = sl.decalTint[i];
			}
			dl.keyIntensity = sl.keyIntensity;
			dl.fillIntensity = sl.fillIntensity;
			dl.rimIntensity = sl.rimIntensity;
			dl.keyYaw = sl.keyYaw;
			dl.keyPitch = sl.keyPitch;
			dl.fillYaw = sl.fillYaw;
			dl.fillPitch = sl.fillPitch;
			dl.rimYaw = sl.rimYaw;
			dl.rimPitch = sl.rimPitch;
			dl.actorIntensity = sl.actorIntensity;
			dl.rimPower = sl.rimPower;
			dl.decalIntensityScale = sl.decalIntensityScale;

			const auto& sv = studioSettings.video;
			auto& dv = state.config.video;
			dv.enabled = sv.enabled ? 1u : 0u;
			dv.paused = sv.paused ? 1u : 0u;
			dv.loop = sv.loop ? 1u : 0u;
			dv.distance = sv.distance;
			dv.width = sv.width;
			dv.offsetX = sv.offsetX;
			dv.offsetY = sv.offsetY;
			CopyControlV1String(dv.path, sv.path);
			*output = state;
			return Error::Ok;
		}

		control_v1::Error ReadControlV1Experiments(uint32_t size, control_v1::ExperimentState* output)
		{
			using namespace control_v1;
			if (!output) return Error::InvalidArgument;
			if (size != sizeof(ExperimentState)) return Error::SizeMismatch;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			ExperimentState state;
			state.secondaryPhysicsBackend = static_cast<uint32_t>(std::clamp(config.secondaryPhysicsBackend, 0, 2));
			state.beforeQuartzExperiment = config.beforeQuartzExperiment ? 1u : 0u;
			state.preserveAnimator = player.controller.preserveAnimatorForSecondaryPhysics ? 1u : 0u;
			state.mikuMouthFitTri = config.facialMikuMouthFit;
			state.mikuEyeFitTri = config.facialMikuEyeFit;
			state.mikuFitAllowUnverifiedTri = config.facialMikuFitAllowUnverified;
			state.effectiveMikuMouthFit = (config.facialMikuMouthFit >= 0
				? (config.facialMikuMouthFit != 0)
				: player.controller.facialMikuMouthFit) ? 1u : 0u;
			state.effectiveMikuEyeFit = (config.facialMikuEyeFit >= 0
				? (config.facialMikuEyeFit != 0)
				: player.controller.facialMikuEyeFit) ? 1u : 0u;
			state.waistSupport = player.controller.IsExperimentalWaistSupportEnabled() ? 1u : 0u;
			state.muteNativeSoundEffects = guiMuteNativeSoundEffects.load(std::memory_order_acquire) ? 1u : 0u;
			const auto* sel = formation.SelectedSlot();
			state.selectedMouthWeight = (formation.active && sel)
				? sel->facialWeights.mouth
				: player.controller.facialWeights.mouth;
			*output = state;
			return Error::Ok;
		}

		control_v1::Error CheckControlV1(const control_v1::Command& command)
		{
			using namespace control_v1;
			SyncControlSession();
			if (!controlActive) return Error::Unavailable;
			if (command.session != controlSession) return Error::StaleSession;
			if (ControlV1NeedsMotionGeneration(command.kind, command.fieldMask) &&
				command.motionGeneration != loadedMotionGeneration)
			{
				return Error::StaleMotion;
			}
			if (ControlV1NeedsFormationRevision(command.kind))
			{
				if (command.formationRevision != formation.revision) return Error::StaleMotion;
				if (command.actorEpoch != formation.actorEpoch) return Error::StaleSession;
			}
			if (command.kind == CommandKind::Offset && formation.active) return Error::Unsupported;

			const bool actorless = IsActorlessControlV1Command(command.kind);
			const bool bypassesProtection =
				command.kind == CommandKind::RefreshLibrary ||
				command.kind == CommandKind::SetStageLoadReplacement ||
				command.kind == CommandKind::SetStudio ||
				command.kind == CommandKind::ResetStudio;
			if (!bypassesProtection && (captureSuspended || !InjectionAllowed())) return Error::Protected;
			if (!initialized) return Error::NotReady;
			if (!actorless && !currentActor) return Error::NotReady;

			switch (command.kind)
			{
			case CommandKind::Load:
				if (command.libraryRevision != libraryRevision) return Error::StaleMotion;
				if (FindPlaylistIndex(motions, command.load.motionKey) < 0) return Error::NotFound;
				break;
			case CommandKind::Play:
				if (!player.clip.total_frames) return Error::NotReady;
				break;
			case CommandKind::Pause:
				if (!player.clip.total_frames ||
					(player.state != PlaybackState::Playing && player.state != PlaybackState::Paused))
					return Error::NotReady;
				break;
			case CommandKind::Resume:
				if (!player.clip.total_frames || player.state != PlaybackState::Paused)
					return Error::NotReady;
				break;
			case CommandKind::Reload:
				if (player.currentMotionDir.empty()) return Error::NotReady;
				if (importBusy || cameraImportBusy) return Error::Busy;
				break;
			case CommandKind::Cycle:
				if (motions.empty()) return Error::NotReady;
				break;
			case CommandKind::Seek:
				if (!player.clip.total_frames) return Error::NotReady;
				if (command.transport.value > player.TimelineDuration()) return Error::InvalidArgument;
				break;
			case CommandKind::SeekFrame:
			case CommandKind::StepFrame:
				if (!ValidTransportTimeline(player.clip.total_frames, player.clip.fps)) return Error::NotReady;
				break;
			case CommandKind::Speed:
				if (!player.clip.total_frames) return Error::NotReady;
				break;
			case CommandKind::RefreshLibrary:
				if (libraryScan.valid() || importBusy || cameraImportBusy) return Error::Busy;
				break;
			case CommandKind::FormationAssignTrack:
				if (command.libraryRevision != libraryRevision) return Error::StaleMotion;
				if (!formation.active || player.state == PlaybackState::Stopped) return Error::NotReady;
				if (command.formation.slotIndex <= 0 || !HasSlot(command.formation.slotIndex) ||
					!formation.slots[command.formation.slotIndex].occupied ||
					FindPlaylistIndex(motions, command.load.motionKey) < 0) return Error::NotFound;
				break;
			case CommandKind::FormationSelectSlot:
			case CommandKind::FormationResetSlotOffset:
			case CommandKind::FormationSaveSlotOffset:
				if (!HasSlot(command.formation.slotIndex)) return Error::NotFound;
				break;
			case CommandKind::FormationSwapSlots:
				if (!HasSlot(command.formation.slotIndex) || !HasSlot(command.formation.targetSlotIndex))
					return Error::NotFound;
				break;
			case CommandKind::FormationSetSlotOffset:
				if (!HasSlot(command.formation.slotIndex)) return Error::NotFound;
				break;
			case CommandKind::FormationSetSlotSource:
				if (!HasSlot(command.formation.slotIndex)) return Error::NotFound;
				if (command.formation.sourceSlotIndex >= (std::max)(1, formation.trackPositionCount))
					return Error::InvalidArgument;
				break;
			case CommandKind::SetFacialWeights:
			case CommandKind::ResetFacialWeights:
				if (command.facial.slotIndex >= 0 && !HasSlot(command.facial.slotIndex))
					return Error::NotFound;
				break;
			case CommandKind::SetCamera:
			{
				const CameraSettings merged = MergeControlV1CameraConfig(
					camera.settings, command.camera, command.fieldMask);
				if (!merged.IsValid()) return Error::InvalidArgument;
				if (merged.enabled && !camera.ReadSnapshot().available) return Error::NotReady;
				break;
			}
			case CommandKind::SetStage:
			case CommandKind::ApplyStagePreset:
			{
				scene_nodes::v1::State sceneNodes;
				stageManager.ReadSceneNodesState(sizeof(sceneNodes), &sceneNodes);
				if (sceneNodes.owned || sceneNodes.restorePending) return Error::Busy;
				break;
			}
			case CommandKind::SetStageLoadReplacement:
			{
				const std::string key(command.stage.loadReplacementKey);
				if (!key.empty() && !stage_load::IsTarget(key)) return Error::InvalidArgument;
				if (configRoot.empty()) return Error::NotReady;
				break;
			}
			case CommandKind::SetBoneOverride:
			{
				std::string bname(command.bone.boneName);
				if (bname.empty() && command.bone.humanoidId >= 0)
					bname = BoneOverrideSet::GetBoneNameByHumanoidId(command.bone.humanoidId);
				if (bname.empty()) return Error::InvalidArgument;
				break;
			}
			case CommandKind::SetStudio:
			{
				const studio::Settings merged = MergeControlV1StudioConfig(
					studioSettings, command.studio, command.fieldMask);
				std::string err;
				if (!merged.Validate(err)) return Error::InvalidArgument;
				if (configRoot.empty()) return Error::NotReady;
				break;
			}
			case CommandKind::ResetStudio:
				if (configRoot.empty()) return Error::NotReady;
				break;
			default:
				break;
			}

			return Error::Ok;
		}

		control_v1::Error SubmitControlV1(const control_v1::Command* command, uint64_t* ticket)
		{
			using namespace control_v1;
			if (!ticket) return Error::InvalidArgument;
			*ticket = 0;
			const auto valid = ValidateCommand(command);
			if (valid != Error::Ok) return valid;
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			const auto ready = CheckControlV1(*command);
			if (ready != Error::Ok) return ready;
			const auto allocated = controlV1Requests.Allocate(*ticket);
			if (allocated != Error::Ok) return allocated;
			try
			{
				GuiCommand queued{GuiAction::ControlV1};
				queued.controlV1Command = *command;
				queued.controlV1Ticket = *ticket;
				QueueGui(std::move(queued));
			}
			catch (...)
			{
				controlV1Requests.Complete(*ticket, Error::Failed);
				controlV1Requests.Release(*ticket);
				*ticket = 0;
				return Error::Failed;
			}
			return Error::Pending;
		}

		control_v1::Error PollControlV1(uint64_t ticket, uint32_t size, control_v1::Result* output)
		{
			return controlV1Requests.Poll(ticket, size, output);
		}

		control_v1::Error ReleaseControlV1(uint64_t ticket)
		{
			return controlV1Requests.Release(ticket);
		}

		control_v1::Error ExecuteControlV1(const control_v1::Command& command)
		{
			using namespace control_v1;
			const auto checked = CheckControlV1(command);
			if (checked != Error::Ok) return checked;

			const bool starts =
				command.kind == CommandKind::Load ||
				command.kind == CommandKind::Play ||
				command.kind == CommandKind::Resume ||
				command.kind == CommandKind::Reload ||
				command.kind == CommandKind::Cycle ||
				command.kind == CommandKind::Seek ||
				command.kind == CommandKind::SeekFrame ||
				command.kind == CommandKind::StepFrame ||
				command.kind == CommandKind::SetStage ||
				command.kind == CommandKind::ApplyStagePreset;
			if (starts && !PrepareInjection()) return Error::Protected;
			if (starts) stageStoppedByTransport = false;

			switch (command.kind)
			{
			case CommandKind::Load:
			{
				const bool autoplay = (command.flags & CommandFlag_Autoplay) != 0;
				const int index = FindPlaylistIndex(motions, command.load.motionKey);
				if (!SelectMotionByIndex(index, autoplay, !autoplay))
				{
					++loadedMotionGeneration;
					return Error::Failed;
				}
				break;
			}
			case CommandKind::Play:
				if (player.state == PlaybackState::Paused) player.Resume();
				else if (player.state != PlaybackState::Playing) player.Play();
				SyncFormationTracksToPlayer();
				if (player.state != PlaybackState::Playing) return Error::Failed;
				break;
			case CommandKind::Pause:
				player.Pause();
				SyncFormationTracksToPlayer();
				break;
			case CommandKind::Resume:
				player.Resume();
				SyncFormationTracksToPlayer();
				if (player.state != PlaybackState::Playing) return Error::Failed;
				break;
			case CommandKind::Stop:
				StopPerformance();
				{
					std::lock_guard<std::mutex> stageLock(stageManager.stageMutex);
					if (camera.captureRestorePending || !stageManager.suspensionRestored) return Error::Failed;
				}
				break;
			case CommandKind::Reload:
				if (!ReloadCurrentMotion()) return Error::Failed;
				SyncFormationTracksToPlayer();
				break;
			case CommandKind::Cycle:
				if (!CycleMotion(command.transport.delta, "control_v1")) return Error::Failed;
				break;
			case CommandKind::Seek:
				player.Seek(command.transport.value);
				SyncFormationTracksToPlayer();
				break;
			case CommandKind::SeekFrame:
				player.SeekFrame(command.transport.frame);
				SyncFormationTracksToPlayer();
				break;
			case CommandKind::StepFrame:
				player.StepFrame(command.transport.delta);
				SyncFormationTracksToPlayer();
				break;
			case CommandKind::Speed:
				player.SetPlaybackSpeed(command.transport.value);
				SyncFormationTracksToPlayer();
				break;
			case CommandKind::SetVolume:
				if (!player.SetMusicVolume(command.transport.value))
				{
					musicVolumeNotice = "音乐音量暂不可调，原播放音量未改变";
					return Error::Failed;
				}
				musicVolumeNotice.clear();
				if ((command.flags & CommandFlag_Save) != 0 && !SaveMusicVolume()) return Error::Failed;
				break;
			case CommandKind::SetPlayMode:
				playlist.mode = static_cast<PlaylistMode>(command.transport.playMode);
				player.loop = playlist.mode == PlaylistMode::SingleLoop;
				playlist.shuffleRemaining.clear();
				SavePlaylist();
				break;
			case CommandKind::RefreshLibrary:
				if (!RefreshMotionLibrary()) return Error::Failed;
				break;
			case CommandKind::Offset:
			{
				const Vector3 off{command.offset.x, command.offset.y, command.offset.z};
				if (!player.controller.SetInitialPositionOffset(off)) return Error::InvalidArgument;
				if (!formation.slots.empty())
				{
					formation.slots[0].offset = off;
					formation.slots[0].placementDirty = true;
					++formation.revision;
				}
				if ((command.flags & CommandFlag_Save) != 0)
				{
					savedSlot0InitialOffset = off;
					if (!SaveInitialPosition()) return Error::Failed;
					if (!formation.slots.empty()) formation.slots[0].placementDirty = false;
				}
				break;
			}
			case CommandKind::FormationAssignTrack:
			{
				// An explicit assignment never repositions or replaces an existing binding.
				const int index = command.formation.slotIndex;
				const auto token = formation.slots[index].actorToken;
				if (!HasMotionBinding(token) && !ApplySecondaryTrack(index, command.load.motionKey, false, false))
					return Error::Failed;
				const auto it = trackChoices.find(token);
				if (it == trackChoices.end() || it->second.detached ||
					it->second.motion != command.load.motionKey || !HasMotionBinding(token))
					return Error::Busy;
				break;
			}
			case CommandKind::FormationSelectSlot:
				if (!SelectSlot(command.formation.slotIndex)) return Error::NotFound;
				break;
			case CommandKind::FormationSwapSlots:
				if (!SwapSlots(command.formation.slotIndex, command.formation.targetSlotIndex))
					return Error::NotFound;
				break;
			case CommandKind::FormationSetSlotOffset:
				if (!SetSlotOffset(command.formation.slotIndex,
					{command.formation.offset.x, command.formation.offset.y, command.formation.offset.z},
					command.formation.yawDegrees))
					return Error::InvalidArgument;
				break;
			case CommandKind::FormationResetSlotOffset:
				if (!ResetSlotOffset(command.formation.slotIndex)) return Error::NotFound;
				break;
			case CommandKind::FormationSaveSlotOffset:
				if (!SaveSlotOffset(command.formation.slotIndex)) return Error::Failed;
				break;
			case CommandKind::FormationSetSlotSource:
				if (!SetSlotSource(command.formation.slotIndex, command.formation.sourceSlotIndex))
					return Error::InvalidArgument;
				break;
			case CommandKind::SetFacialWeights:
			case CommandKind::ResetFacialWeights:
			{
				const int targetSlot = command.facial.slotIndex < 0
					? formation.selectedSlotIndex
					: command.facial.slotIndex;
				FacialWeights fw;
				if (command.kind == CommandKind::SetFacialWeights)
				{
					if (HasSlot(targetSlot) && (formation.active || targetSlot != formation.selectedSlotIndex))
						fw = formation.slots[static_cast<size_t>(targetSlot)].facialWeights;
					else
						fw = player.controller.facialWeights;
					const uint64_t mask = command.fieldMask ? command.fieldMask : FacialField_All;
					if (mask & FacialField_Overall) fw.overall = command.facial.weights.overall;
					if (mask & FacialField_Brow) fw.brow = command.facial.weights.brow;
					if (mask & FacialField_Eye) fw.eye = command.facial.weights.eye;
					if (mask & FacialField_Mouth) fw.mouth = command.facial.weights.mouth;
				}
				if (HasSlot(targetSlot))
				{
					if (!SetSlotFacialWeights(targetSlot, fw)) return Error::InvalidArgument;
				}
				else
				{
					player.controller.facialWeights = fw;
					lastSyncedPlayerFacialWeights = fw;
					playerFacialWeightsBaselineInit = true;
				}
				if ((command.flags & CommandFlag_Save) != 0)
				{
					if (HasSlot(targetSlot) && targetSlot != formation.selectedSlotIndex)
					{
						const int prevSlot = formation.selectedSlotIndex;
						SelectSlot(targetSlot);
						const bool saved = SaveFacialWeights();
						SelectSlot(prevSlot);
						if (!saved) return Error::Failed;
					}
					else if (!SaveFacialWeights())
					{
						return Error::Failed;
					}
				}
				break;
			}
			case CommandKind::SetCamera:
			{
				const CameraSettings merged = MergeControlV1CameraConfig(
					camera.settings, command.camera, command.fieldMask);
				if (!ApplyCameraSettings(merged, false)) return Error::Failed;
				if (!merged.enabled && camera.captureRestorePending) return Error::Failed;
				if ((command.flags & CommandFlag_Save) != 0 && !SaveCameraSettings()) return Error::Failed;
				break;
			}
			case CommandKind::SetStage:
			{
				StageSettings next;
				{
					std::lock_guard<std::mutex> stageLock(stageManager.stageMutex);
					next = stageManager.settings;
				}
				const uint64_t mask = command.fieldMask ? command.fieldMask : StageField_All;
				const auto& v = command.stage.visual;
				if (mask & StageField_HideBackground) next.hideBackground = v.hideBackground != 0;
				if (mask & StageField_GreenScreenActive) next.greenScreenActive = v.greenScreenActive != 0;
				if (mask & StageField_GreenScreenColor)
				{
					for (int i = 0; i < 4; ++i) next.greenScreenColor[i] = v.greenScreenColor[i];
				}
				if (mask & StageField_ScreenDistance) next.screenDistance = v.screenDistance;
				if (mask & StageField_ScreenScale) next.screenScale = v.screenScale;
				if (mask & StageField_ScreenHeightOffset) next.screenHeightOffset = v.screenHeightOffset;
				if (mask & StageField_OverrideCameraClear) next.overrideCameraClear = v.overrideCameraClear != 0;
				if (mask & StageField_LightingEffectsEnabled) next.lightingEffectsEnabled = v.lightingEffectsEnabled != 0;
				if (mask & StageField_CustomNodeControl) next.customNodeControl = v.customNodeControl != 0;
				if (mask & StageField_StageFloorYOffset) next.stageFloorYOffset = v.stageFloorYOffset;
				if (mask & StageField_StageYawOffset) next.stageYawOffset = v.stageYawOffset;
				if (mask & StageField_StagePosXOffset) next.stagePosXOffset = v.stagePosXOffset;
				if (mask & StageField_StagePosZOffset) next.stagePosZOffset = v.stagePosZOffset;
				ApplyStageSettingsWithSideEffects(next, false);
				break;
			}
			case CommandKind::ApplyStagePreset:
				stageManager.ApplyPreset(command.stage.presetIndex);
				break;
			case CommandKind::SetStageLoadReplacement:
				if (!SetStageLoadReplacement(command.stage.loadReplacementKey)) return Error::Failed;
				break;
			case CommandKind::SetBoneOverride:
			{
				std::string bname(command.bone.boneName);
				if (bname.empty() && command.bone.humanoidId >= 0)
					bname = BoneOverrideSet::GetBoneNameByHumanoidId(command.bone.humanoidId);
				SetLiveBoneOverride(command.bone.humanoidId, bname.c_str(),
					command.bone.eulerDeg.x, command.bone.eulerDeg.y, command.bone.eulerDeg.z,
					command.bone.spaceWorld != 0, command.bone.enabled != 0,
					(command.flags & CommandFlag_Symmetrical) != 0);
				break;
			}
			case CommandKind::ResetBoneOverride:
			{
				std::string bname(command.bone.boneName);
				if (bname.empty() && command.bone.humanoidId >= 0)
					bname = BoneOverrideSet::GetBoneNameByHumanoidId(command.bone.humanoidId);
				ResetLiveBoneOverride(command.bone.humanoidId, bname.c_str(),
					(command.flags & CommandFlag_Symmetrical) != 0);
				break;
			}
			case CommandKind::ResetAllBoneOverrides:
				ResetAllLiveOverrides();
				break;
			case CommandKind::SetBoneMaster:
			{
				const bool desired = command.bone.masterEnabled != 0;
				if (masterOverridesEnabled != desired) ToggleOverrides();
				break;
			}
			case CommandKind::ReloadBoneOverrides:
				LoadOverrides(true);
				break;
			case CommandKind::SaveBoneOverrides:
			{
				const bool ok = (command.flags & CommandFlag_SaveToGlobal) != 0
					? SaveLiveOverridesToGlobal()
					: SaveLiveOverridesToMotion();
				if (!ok) return Error::Failed;
				break;
			}
			case CommandKind::SetGaze:
			{
				const uint64_t mask = command.fieldMask ? command.fieldMask : GazeField_All;
				if (mask & GazeField_Mode)
				{
					lookAt.gazeMode.store(static_cast<GakuMotion::GazeMode>(command.gaze.mode));
					config.gazeMode = static_cast<int>(command.gaze.mode);
					applied.gazeMode = config.gazeMode;
				}
				if (mask & GazeField_DesktopLookAtEnabled)
				{
					const bool desktop = command.gaze.desktopLookAtEnabled != 0;
					lookAt.desktopLookAtEnabled.store(desktop);
					config.desktopLookAtEnabled = desktop ? 1 : 0;
					applied.desktopLookAt = config.desktopLookAtEnabled;
				}
				if (mask & GazeField_EyeWeight)
				{
					lookAt.eyeWeight.store(command.gaze.eyeWeight);
					config.eyeWeight = command.gaze.eyeWeight;
					applied.eyeWeight = config.eyeWeight;
				}
				if (mask & GazeField_HeadWeight)
				{
					lookAt.headWeight.store(command.gaze.headWeight);
					config.headWeight = command.gaze.headWeight;
					applied.headWeight = config.headWeight;
				}
				if (mask & GazeField_BodyWeight)
				{
					lookAt.bodyWeight.store(command.gaze.bodyWeight);
					config.bodyWeight = command.gaze.bodyWeight;
					applied.bodyWeight = config.bodyWeight;
				}
				break;
			}
			case CommandKind::SetStudio:
			{
				const studio::Settings merged = MergeControlV1StudioConfig(
					studioSettings, command.studio, command.fieldMask);
				if (!SetStudioSettings(merged)) return Error::Failed;
				break;
			}
			case CommandKind::ResetStudio:
				if (!SetStudioSettings(studio::Settings{})) return Error::Failed;
				break;
			case CommandKind::SetExperiments:
			{
				const uint64_t mask = command.fieldMask ? command.fieldMask : ExperimentField_All;
				const auto& e = command.experiments;
				LiveExperimentUpdate update;
				if (mask & ExperimentField_SecondaryPhysicsBackend)
				{
					update.hasSecondaryPhysicsBackend = true;
					update.secondaryPhysicsBackend = static_cast<int>(e.secondaryPhysicsBackend);
				}
				if (mask & ExperimentField_BeforeQuartzExperiment)
				{
					update.hasBeforeQuartz = true;
					update.beforeQuartz = e.beforeQuartzExperiment != 0;
				}
				if (mask & ExperimentField_PreserveAnimator)
				{
					update.hasPreserveAnimator = true;
					update.preserveAnimator = e.preserveAnimator != 0;
				}
				if (mask & ExperimentField_MikuMouthFitTri)
				{
					update.hasMikuMouthFit = true;
					update.mikuMouthFitTri = e.mikuMouthFitTri;
				}
				if (mask & ExperimentField_MikuEyeFitTri)
				{
					update.hasMikuEyeFit = true;
					update.mikuEyeFitTri = e.mikuEyeFitTri;
				}
				if (mask & ExperimentField_MikuFitAllowUnverifiedTri)
				{
					update.hasMikuFitAllowUnverified = true;
					update.mikuFitAllowUnverifiedTri = e.mikuFitAllowUnverifiedTri;
				}
				if (mask & ExperimentField_WaistSupport)
				{
					update.hasWaistSupport = true;
					update.waistSupport = e.waistSupport != 0;
				}
				if (mask & ExperimentField_MuteNativeSoundEffects)
				{
					update.hasMuteNativeSoundEffects = true;
					update.muteNativeSoundEffects = e.muteNativeSoundEffects != 0;
				}
				if (!ApplyLiveExperiments(update)) return Error::InvalidArgument;
				if (mask & ExperimentField_SelectedMouthWeight)
				{
					const auto* slot = formation.SelectedSlot();
					FacialWeights fw = (formation.active && slot)
						? slot->facialWeights
						: player.controller.facialWeights;
					fw.mouth = e.selectedMouthWeight;
					if (!SetSlotFacialWeights(formation.selectedSlotIndex, fw))
					{
						player.controller.facialWeights = fw;
						lastSyncedPlayerFacialWeights = fw;
						playerFacialWeightsBaselineInit = true;
					}
				}
				break;
			}
			default:
				return Error::Unsupported;
			}

			NotifyMotionPlaying(player.state == PlaybackState::Playing);
			return Error::Ok;
		}

		void CompleteControlV1Command(const GuiCommand& command)
		{
			control_v1::Error result;
			try { result = ExecuteControlV1(command.controlV1Command); }
			catch (...) { result = control_v1::Error::Failed; }
			const char* message = result == control_v1::Error::Ok &&
				(command.controlV1Command.kind == control_v1::CommandKind::SetCamera ||
				 command.controlV1Command.kind == control_v1::CommandKind::SetStage ||
				 command.controlV1Command.kind == control_v1::CommandKind::ApplyStagePreset)
				? "Settings accepted; native application and rendering follow the normal tick" : nullptr;
			if (result == control_v1::Error::Failed && command.controlV1Command.kind == control_v1::CommandKind::Stop)
				message = "Stop dispatched; native camera or scene restoration is unconfirmed";
			controlV1Requests.Complete(command.controlV1Ticket, result, message);
		}

		void ProcessPendingActorlessControlV1Commands()
		{
			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			std::deque<GuiCommand> commands;
			{
				std::lock_guard<std::mutex> queueLock(guiCommandMutex);
				for (auto it = guiCommands.begin(); it != guiCommands.end();)
				{
					if (it->action == GuiAction::ControlV1 &&
						IsActorlessControlV1Command(it->controlV1Command.kind))
					{
						commands.push_back(std::move(*it));
						it = guiCommands.erase(it);
					}
					else
					{
						++it;
					}
				}
			}
			for (const auto& command : commands)
			{
				CompleteControlV1Command(command);
			}
		}
