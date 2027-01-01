namespace GakuMotion
{
	inline void IdolController::ApplyMotionToBinding(IdolBoneBinding& b, const MotionClip& clip, float currentTimeSeconds,
	                                                 float facialTimeSeconds)
	{
		if (!b.actor || !b.bindPoseCaptured || b.boneTransforms.empty()) return;

		if (sampleArmRotation) armDeltaDegrees.fill(-1);
        ++footPoseWriteStamp.serial;
		footPoseWriteStamp.actor = b.actor;
		footPoseWriteStamp.mask = 0;
		footPoseWriteStamp.transforms = {};
		++eyePoseWriteStamp.serial;
		eyePoseWriteStamp.actor = b.actor;
		eyePoseWriteStamp.mask = 0;
		eyePoseWriteStamp.transforms = {};

		Vector3 vmdRootPos;
		std::vector<Quaternion> vmdRotations;
#ifdef GKMOTION_ENABLE_WRIST_MESH_PROBE
		bodySourceWriteStamp = {b.actor, footPoseWriteStamp.serial, {}};
		clip.Sample(currentTimeSeconds, vmdRootPos, vmdRotations, &bodySourceWriteStamp.sample);
#else
		clip.Sample(currentTimeSeconds, vmdRootPos, vmdRotations);
#endif
		// A partial clip may omit Hips. Start that unkeyed root from its original
		// local pose, never from the preceding frame's placed rotation.
		const bool clipWritesRoot = [&]
		{
			for (size_t i = 0; i < clip.bones.size() && i < b.boneTransforms.size(); ++i)
				if (clip.bones[i].humanoid_id == 0 && b.boneTransforms[i] == b.rootTransform) return true;
			return false;
		}();
		if ((placementYawDegrees != 0.0f || b.placementYawApplied) && !clipWritesRoot &&
			b.rootTransform && fnGetLocalRotation && fnSetLocalRotation)
		{
			if (!b.placementRestRootCaptured)
			{
				float q[4]{0, 0, 0, 1}; fnGetLocalRotation(b.rootTransform, q);
				b.placementRestRootLocal = Quaternion(q[0], q[1], q[2], q[3]);
				b.placementRestRootCaptured = true;
			}
			const auto& q = b.placementRestRootLocal;
			fnSetLocalRotation(b.rootTransform, q.x, q.y, q.z, q.w);
			b.placementYawApplied = false;
		}
		Quaternion wristShare[2]{Quaternion::Identity(), Quaternion::Identity()};
		bool wristShareActive[2]{false, false};
		if (clip.IsLocalDeltaStream() && (wristTwistShare != 0.0f || forearmAxisAdjustmentDeg != 0.0f))
		{
			for (int side = 0; side < 2; ++side)
			{
				const int foreHid = 15 + side, handHid = 17 + side;
				int foreIndex = -1, handIndex = -1;
				for (size_t i = 0; i < clip.bones.size() && i < b.boneTransforms.size(); ++i)
				{
					if (!b.boneTransforms[i]) continue;
					if (clip.bones[i].humanoid_id == foreHid) foreIndex = static_cast<int>(i);
					if (clip.bones[i].humanoid_id == handHid) handIndex = static_cast<int>(i);
				}
				if (foreIndex >= 0 && handIndex > foreIndex && static_cast<size_t>(handIndex) < vmdRotations.size() &&
				    static_cast<size_t>(handIndex) < clip.bone_parent_hids.size() &&
				    clip.bone_parent_hids[handIndex] == foreHid)
				{
					wristShare[side] = WristTwistShareRotation(vmdRotations[handIndex], wristTwistShare) *
						Quaternion::FromEulerDegreesXYZ(forearmAxisAdjustmentDeg, 0.0f, 0.0f);
					wristShareActive[side] = true;
				}
			}
		}
		if (facialTimeSeconds < 0.0f) facialTimeSeconds = currentTimeSeconds;
		if (facialTimeSeconds != currentTimeSeconds && std::any_of(clip.bones.begin(), clip.bones.end(),
			[](const auto& bone) { return bone.head_space_eye_delta; }))
		{
			// Eye rotations imported from the facial VMD share the pose stream,
			// but must follow that file's timing together with its morphs.
			Vector3 unusedRoot;
			std::vector<Quaternion> facialRotations;
			clip.Sample(facialTimeSeconds, unusedRoot, facialRotations);
			for (size_t i = 0; i < clip.bones.size(); ++i)
				if (clip.bones[i].head_space_eye_delta) vmdRotations[i] = facialRotations[i];
		}
		b.face.enableBaseline = facialEnableBaseline;
		b.face.baselineMultiplier = facialBaselineMultiplier;
		b.face.facialWeights = facialWeights;
		b.face.characterOverride = facialCharacterOverride;
		b.face.enableMikuMouthFit = facialMikuMouthFit;
		b.face.enableMikuEyeFit = facialMikuEyeFit;
		b.face.facialFitAllowUnverified = facialMikuFitAllowUnverified;
		b.face.Apply(b.actor, clip, facialTimeSeconds, faceApi, b.animatorControllerDetached || b.animatorWasDisabled);
		// Roles come from the binding, never from pointer arithmetic on the
		// compiled table: an external profile has no home there.
		const unsigned fittedRole = b.face.fitRole;
		const unsigned eyeDecision = static_cast<unsigned>(b.face.mikuEyeDecision);
		guiMikuFitSnapshot.store(static_cast<unsigned>(b.face.mikuFitDecision) | (fittedRole << 8) |
			(eyeDecision << 16), std::memory_order_relaxed);

		// 1. Current Actor World Transform (and optional multi-actor reference anchor)
		Vector3 ownActorPos = b.restActorPos;
		Quaternion ownActorRot = b.restActorRot;
		if (b.actorTransform && fnGetWorldPosition && fnGetWorldRotation)
		{
			float aPos[3]{0.0f, 0.0f, 0.0f};
			float aRot[4]{0.0f, 0.0f, 0.0f, 1.0f};
			fnGetWorldPosition(b.actorTransform, aPos);
			fnGetWorldRotation(b.actorTransform, aRot);
			ownActorPos = Vector3(aPos[0], aPos[1], aPos[2]);
			ownActorRot = Quaternion(aRot[0], aRot[1], aRot[2], aRot[3]);
		}
		const bool inherited = HasHandoffOrigin(b);
		const Vector3 curActorPos = inherited ? handoffOrigin.standing :
			(referenceAnchorActive ? referenceAnchorPos : ownActorPos);
		const Quaternion curActorRot = referenceAnchorActive ? referenceAnchorRot : ownActorRot;
		const Vector3 worldOffset = PlacementOffset(b);

		// Anchor supported v2+ clips to the actor pivot using one clip-wide
		// FK floor offset. Bind-time hips height never enters that path.
		// Other clips retain the legacy baseline. In solo mode the initial
		// placement is WORLD-space; when referenceAnchorActive is true it is
		// expressed in slot-1 local coordinates and rotated by curActorRot.
		if (b.rootTransform)
		{
			float rootY = vmdRootPos.y;
			if (b.compensatedRootY.size() == clip.total_frames && clip.total_frames > 0 &&
				std::isfinite(currentTimeSeconds) && std::isfinite(clip.fps) && clip.fps > 0.0f)
			{
				const size_t lastFrame = static_cast<size_t>(clip.total_frames - 1);
				const float position = (std::max)(0.0f, currentTimeSeconds * clip.fps);
				const bool atEnd = position >= static_cast<float>(lastFrame);
				const size_t frame0 = atEnd ? lastFrame : static_cast<size_t>(position);
				const size_t frame1 = (std::min)(frame0 + 1, lastFrame);
				const float alpha = atEnd ? 0.0f : position - static_cast<float>(frame0);
				rootY = b.compensatedRootY[frame0] +
					(b.compensatedRootY[frame1] - b.compensatedRootY[frame0]) * alpha;
			}
			Vector3 localTarget(
				(b.clipGroundAnchored ? 0.0f : b.restRootPos.x) + vmdRootPos.x,
				(b.clipGroundAnchored ? 0.0f : b.restRootPos.y) + rootY + b.groundLift +
				(rootHeightCalibrationEnabled ? b.calibratedRootHeight : 0.0f),
				(b.clipGroundAnchored ? 0.0f : b.restRootPos.z) + vmdRootPos.z
			);
			if (inherited)
			{
				// Offset only the trajectory origin. Keep jumps, FK floor correction
				// and the existing rotation around the new per-actor pivot.
				const auto start = clip.root_positions.empty() ? Vector3{} : clip.root_positions.front();
				// Translate the authored camera by the same world delta as the opening pose.
				const auto pivot = referenceAnchorActive ? referenceAnchorPos : ownActorPos;
				const auto offset = referenceAnchorActive ? curActorRot.Rotate(handoffOrigin.offsetAtStart) : handoffOrigin.offsetAtStart;
				const Vector3 opening{localTarget.x - vmdRootPos.x + start.x, 0, localTarget.z - vmdRootPos.z + start.z};
				const auto yaw = Quaternion::FromEulerDegreesXYZ(0, placementYawDegrees, 0);
				handoffOrigin.cameraTranslation = curActorPos - pivot - offset - yaw.Rotate(curActorRot.Rotate(opening));
				localTarget.x = vmdRootPos.x - start.x;
				localTarget.z = vmdRootPos.z - start.z;
			}
			Vector3 worldTarget = curActorPos + curActorRot.Rotate(localTarget) + worldOffset;
			if (fnSetWorldPosition)
			{
				fnSetWorldPosition(b.rootTransform, worldTarget.x, worldTarget.y, worldTarget.z);
			}
			else if (fnSetLocalPosition)
			{
				localTarget = inherited ? ownActorRot.Inverse().Rotate(worldTarget - ownActorPos) :
					localTarget + curActorRot.Inverse().Rotate(worldOffset);
				fnSetLocalPosition(b.rootTransform, localTarget.x, localTarget.y, localTarget.z);
			}
		}

		// 3. Bone World Rotations
		bool hasDynamicArm = (armOffsetPitch != 0.0f || armOffsetYaw != 0.0f || armOffsetRoll != 0.0f);
		Quaternion qArmLeft = hasDynamicArm
			                      ? FromEulerXYZ(armOffsetPitch, armOffsetYaw, armOffsetRoll)
			                      : Quaternion::Identity();
		Quaternion qArmRight = hasDynamicArm
			                       ? FromEulerXYZ(armOffsetPitch, -armOffsetYaw, -armOffsetRoll)
			                       : Quaternion::Identity();

		// 4. 全身骨骼旋转自定义编辑（外部 JSON 热加载覆盖表）
		const bool overridesActive =
			(boneOverrides != nullptr) && boneOverrides->enabled && !boneOverrides->Empty();
		int appliedOverrides = 0;
		std::array<float, 2> wristPitch{};
		const auto readWorldRotation = [this](void* transform)
		{
			float q[4]{0, 0, 0, 1};
			if (transform) fnGetWorldRotation(transform, q);
			return Quaternion(q[0], q[1], q[2], q[3]).Normalized();
		};

		// 缓存本帧已写入骨骼的世界旋转，供下游子关节与半角支撑骨实时引用
		std::array<Quaternion, 64> writtenWorldRots;
		std::array<bool, 64> writtenWorldRotValid{};
		writtenWorldRotValid.fill(false);

		// PROBE A3/A6 fire once, on the first frame that actually writes a bone.
		bool probeA3Pending = probeFirstFrameDone ? false : true;

		for (size_t i = 0; i < clip.bones.size() && i < b.boneTransforms.size(); ++i)
		{
			void* trans = b.boneTransforms[i];
			if (!trans || i >= vmdRotations.size()) continue;

			const Quaternion& rVmd = vmdRotations[i];
			const Quaternion& rRestRel = (i < b.restRotations.size()) ? b.restRotations[i] : Quaternion::Identity();
			const int hid = clip.bones[i].humanoid_id;
            const bool sampleArm = sampleArmRotation && hid>=13 && hid<=18 && fnGetLocalRotation;
            float beforeArm[4]{};
            if (sampleArm) fnGetLocalRotation(trans,beforeArm);
			Quaternion rTarget = Quaternion::Identity();
			Quaternion gkLocalOut = Quaternion::Identity();
			bool isGkClip = false;
			const auto* edit = overridesActive ? boneOverrides->Find(hid, clip.bones[i].name) : nullptr;
			if (!ComputeMainBoneTarget(b, clip, i, hid, trans, rVmd, rRestRel, curActorRot,
			                           edit, hasDynamicArm, qArmLeft, qArmRight,
			                           writtenWorldRots, writtenWorldRotValid,
			                           rTarget, gkLocalOut, isGkClip, appliedOverrides))
			{
				continue;
			}

			// Transfer axial rotation from hand to forearm. Forearm offsets lie
			// along local X; the inverse hand pre-rotation preserves P*L exactly.
			if (isGkClip && hid >= 15 && hid <= 18)
			{
				const int side = (hid == 15 || hid == 17) ? 0 : 1;
				if (wristShareActive[side])
				{
					if (hid == 15 || hid == 16)
					{
						gkLocalOut = gkLocalOut * wristShare[side];
						rTarget = rTarget * wristShare[side];
					}
					else
					{
						gkLocalOut = wristShare[side].Inverse() * gkLocalOut;
						if (writtenWorldRotValid[15 + side]) rTarget = writtenWorldRots[15 + side] * gkLocalOut;
					}
				}
			}

			// A local X edit can itself cross the seam on a paused frame.
			// Keep its authored sign even when the engine returns -q.
			if (edit && (hid == 17 || hid == 18) && !edit->spaceWorld && !edit->useQuaternion)
				wristPitch[hid - 17] = edit->eulerDeg.x;

			if (isGkClip && edit && edit->spaceWorld)
			{
				// A World edit left-multiplies the final scene rotation. The
				// placement pass will still rotate the entire subtree afterwards.
				auto delta = edit->Resolve();
				if (CanApplyPlacementYaw(*this, b, clipWritesRoot))
				{
					const auto yaw = Quaternion::FromEulerDegreesXYZ(0, placementYawDegrees, 0);
					delta = yaw.Inverse() * delta * yaw;
				}
				const bool anchorRoot = referenceAnchorActive && trans == b.rootTransform;
				if (fnSetLocalRotation)
				{
					// Keep the FK cache in clip coordinates. Unity's actual parent
					// can include unkeyed nodes, or a rotated actor/formation root.
					const auto clipParent = (rTarget * gkLocalOut.Inverse()).Normalized();
					const auto parent = anchorRoot ? curActorRot :
						(fnGetTransformParent && fnGetWorldRotation
							? readWorldRotation(fnGetTransformParent(trans))
							: curActorRot * clipParent);
					gkLocalOut = parent.Inverse() * delta * parent * gkLocalOut;
					rTarget = clipParent * gkLocalOut;
				}
				else
				{
					// The world-only fallback below prepends just the root anchor.
					if (anchorRoot) delta = curActorRot.Inverse() * delta * curActorRot;
					rTarget = delta * rTarget;
				}
				++appliedOverrides;
			}

			// 写入主骨骼旋转
			//
			// gkclip MUST go through setLocalRotation. Handing a canonical delta
			// to setWorldRotation makes the engine solve for a local rotation
			// that back-subtracts the parent chain, which is a documented
			// failure mode in this project (it is what the "thin waist trough"
			// bug turned out to be). gk_world_dump keeps the absolute world
			// write, which is exactly what that format records.
			bool mainRotationWritten = false;
			if (isGkClip)
			{
				if (fnSetLocalRotation)
				{
					Quaternion writeLocal = gkLocalOut;
					if (referenceAnchorActive && trans == b.rootTransform)
					{
						Quaternion ownParentRot = ownActorRot;
						if (fnGetTransformParent && fnGetWorldRotation)
						{
							if (void* parent = fnGetTransformParent(trans))
							{
								float pq[4]{0.0f, 0.0f, 0.0f, 1.0f};
								fnGetWorldRotation(parent, pq);
								ownParentRot = Quaternion(pq[0], pq[1], pq[2], pq[3]).Normalized();
							}
							else
							{
								ownParentRot = Quaternion::Identity();
							}
						}
						writeLocal = (ownParentRot.Inverse() * curActorRot * gkLocalOut).Normalized();
					}
					fnSetLocalRotation(trans, writeLocal.x, writeLocal.y, writeLocal.z, writeLocal.w);
					mainRotationWritten = true;
				}
				else if (fnSetWorldRotation)
				{
					// Degraded path: no local setter available, so fall back to
					// the world write using the already-composed rTarget.
					const Quaternion writeWorld = (referenceAnchorActive && trans == b.rootTransform)
						                              ? (curActorRot * rTarget).Normalized()
						                              : rTarget;
					fnSetWorldRotation(trans, writeWorld.x, writeWorld.y, writeWorld.z, writeWorld.w);
					mainRotationWritten = true;
				}
			}
			else if (fnSetWorldRotation)
			{
				fnSetWorldRotation(trans, rTarget.x, rTarget.y, rTarget.z, rTarget.w);
				mainRotationWritten = true;
			}
			else if (fnSetLocalRotation)
			{
				fnSetLocalRotation(trans, rTarget.x, rTarget.y, rTarget.z, rTarget.w);
				mainRotationWritten = true;
			}
			if (mainRotationWritten && sampleArm) {
                float after[4]{}, dot=0, a=0, b2=0;
                fnGetLocalRotation(trans,after);
                std::copy_n(after,4,armLocal[hid-13].begin());
                for (int j=0;j<4;++j) {
                    dot+=beforeArm[j]*after[j];
                    a+=beforeArm[j]*beforeArm[j];
                    b2+=after[j]*after[j];
                }
                if (a*b2>1e-8f && std::isfinite(a*b2) && std::isfinite(dot))
                    armDeltaDegrees[hid-13]=114.59156f*std::acos(std::min(1.f,std::abs(dot)/std::sqrt(a*b2)));
            }
            if (mainRotationWritten && (hid == 5 || hid == 6))
			{
				const unsigned side = static_cast<unsigned>(hid - 5);
				footPoseWriteStamp.mask |= 1u << side;
				footPoseWriteStamp.transforms[side] = trans;
			}
			if (mainRotationWritten && (hid == 21 || hid == 22)) b.eyePoseModified = true;
			if (mainRotationWritten && clip.bones[i].head_space_eye_delta && (hid == 21 || hid == 22))
			{
				const unsigned side = static_cast<unsigned>(hid - 21);
				eyePoseWriteStamp.mask |= 1u << side;
				eyePoseWriteStamp.transforms[side] = trans;
				eyePoseWriteStamp.localTargets[side] = gkLocalOut;
			}

			if (hid >= 0 && hid < 64)
			{
				writtenWorldRots[hid] = rTarget;
				writtenWorldRotValid[hid] = true;
			}

#if GAKUMOTION_ENABLE_GEOMETRY_PROBE
			ProbeMotionBoneReadback(b, clip, i, hid, trans, rVmd, gkLocalOut, vmdRotations, currentTimeSeconds, isGkClip,
			                        probeA3Pending, overridesActive, hasDynamicArm);
#endif

			// A missing UpperChest must follow the actual Chest in the scene.
			// For gkclip, rTarget is still in the actor-relative FK cache.
			if (hid == 8 && !b.upperChestInClip && b.upperChestTransform)
			{
				if (isGkClip && fnSetLocalRotation)
				{
					auto local = Quaternion::Identity();
					if (fnGetTransformParent && fnGetWorldRotation)
					{
						void* parent = fnGetTransformParent(b.upperChestTransform);
						if (parent != trans)
							local = readWorldRotation(parent).Inverse() * readWorldRotation(trans);
					}
					fnSetLocalRotation(b.upperChestTransform, local.x, local.y, local.z, local.w);
				}
				else if (fnSetWorldRotation)
				{
					const auto q = isGkClip && fnGetWorldRotation ? readWorldRotation(trans) : rTarget;
					fnSetWorldRotation(b.upperChestTransform, q.x, q.y, q.z, q.w);
				}
				else if (fnSetLocalRotation)
				{
					fnSetLocalRotation(b.upperChestTransform, 0.0f, 0.0f, 0.0f, 1.0f);
				}
				writtenWorldRots[54] = rTarget;
				writtenWorldRotValid[54] = true;
			}
				ApplyArmAuxiliaryForBone(b, hid, rRestRel, curActorRot, rTarget, writtenWorldRots, writtenWorldRotValid, currentTimeSeconds);
			}

		if (auxDriveMode == kAuxNormal)
		{
			const bool wristRest = clip.version < 2 && useRestRotations && !clip.IsLocalDeltaStream();
			if (forearmHContinuity && (!b.wristTracks || b.wristUsesRest != wristRest ||
			    (*b.wristTracks)[0].pitch != wristPitch[0] || (*b.wristTracks)[1].pitch != wristPitch[1]))
			{
				auto tracks = std::make_shared<IdolBoneBinding::WristTracks>();
				for (int side = 0; side < 2; ++side)
				{
					Quaternion rest = Quaternion::Identity();
					if (wristRest)
					{
						for (size_t i = 0; i < clip.bones.size() && i < b.restRotations.size(); ++i)
							if (clip.bones[i].humanoid_id == 17 + side) rest = b.restRotations[i];
					}
					(*tracks)[side].Build(clip, 17 + side, rest, wristPitch[side]);
				}
				b.wristTracks = std::move(tracks);
				b.wristUsesRest = wristRest;
			}
			aux_model::WristReferences wrists{};
			if (b.wristTracks)
				for (size_t side = 0; side < wrists.size(); ++side)
					wrists[side] = (*b.wristTracks)[side].Reference(currentTimeSeconds * clip.fps);
			ApplyAuxModelToBinding(b, b.wristTracks ? &wrists : nullptr);
		}
		// This opt-in geometric support sees the completed main pose and arm
		// auxiliary postpass. It writes only exact Waist_H local transforms.
		ApplyWaistSupport(b);
		// Placement is one rigid world-Y rotation of the completed Hips subtree.
		// Child locals, auxiliary output and face pose remain mutually coherent.
		// Rotate around the original actor pivot, then retain the world-axis XYZ
		// translation. Never rotate the official actor/layout transform itself.
			ApplyPlacementYawToBinding(b, curActorPos, worldOffset, clipWritesRoot);

#if GAKUMOTION_ENABLE_GEOMETRY_PROBE
			ProbeMotionPostApplyGeometry(b, clip, vmdRootPos, curActorRot, currentTimeSeconds, probeA3Pending);
#endif
		b.poseApplied = true;
		lastAppliedOverrideCount = appliedOverrides;
		probeFirstFrameDone = true; // PROBE A3/A6 are strictly one-shot
	}

	inline void IdolController::ApplyMotion(const MotionClip& clip, float currentTimeSeconds, void* actor,
	                                        float facialTimeSeconds)
	{
		if (actor)
		{
			auto it = bindings.find(actor);
			if (it != bindings.end())
			{
				ApplyMotionToBinding(it->second, clip, currentTimeSeconds, facialTimeSeconds);
				currentBinding = it->second;
				return;
			}
		}
		// 2026-10-07 self-heal: the target actor was set, but no binding exists
		// for it this frame. Either the scene reloaded (the pointer is stale and
		// every actor would be rejected) or the target never bound. Binding
		// nothing means the character freezes in its rest pose -- audio plays,
		// the status line reads bones=0/0, and nothing moves. So if the target
		// produced no binding, fall back to driving whatever actor we DO have a
		// binding for rather than silently doing nothing.
		if (currentBinding.actor && currentBinding.bindPoseCaptured)
		{
			ApplyMotionToBinding(currentBinding, clip, currentTimeSeconds, facialTimeSeconds);
		}
	}
} // namespace GakuMotion
