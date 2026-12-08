namespace GakuMotion
{
	inline bool Core::SoleIkReady() const
	{
		return SoleIkDeveloperExperimentAvailable && fnSolveSoleIk && InjectionAllowed() &&
			!formation.active && player.state != PlaybackState::Stopped &&
			player.controller.targetActor && player.controller.targetActor == soleSnapshot.actor &&
			soleSnapshot.calibrated && foot_ik::CanAnalyzeClip(player.clip);
	}

	inline void Core::ClearSoleIk()
	{
		experimentalSoleIk.enabled = false;
		soleIkActor = nullptr;
		soleIkFeet = {};
		soleIkTraces = {};
		soleIkPlanAttempted = soleIkPlanReady = false;
		soleIkPlan = {};
		soleIkBlockedTimes = {};
	}

	inline bool Core::SetSoleIkSettings(const foot_ik::Settings& settings)
	{
		if (settings.enabled && (!SoleIkReady() || (!settings.allowHorizontal && !settings.allowFloorLift)))
			return false;
		if (settings == experimentalSoleIk) return true;
		ClearSoleIk();
		experimentalSoleIk = settings;
		if (settings.enabled)
		{
			soleIkActor = player.controller.targetActor;
			soleIkMotionGeneration = loadedMotionGeneration;
			soleIkSceneSession = injectionSession;
			soleIkPlaybackCalibration = soleCalibrationGeneration;
		}
		return true;
	}

	inline bool Core::BuildSoleIkPlan(void* actor)
	{
		auto& controller = player.controller;
		const auto& clip = player.clip;
		const auto binding = controller.bindings.find(actor);
		const auto reject = [this](const char* reason, int hid = -1)
		{
			LogWarn(std::string("[GakuMotion][SoleIK] ") + reason + " hid=" + std::to_string(hid));
			return false;
		};
		if (!foot_ik::CanAnalyzeClip(clip) || binding == controller.bindings.end() ||
			!binding->second.actorTransform || !binding->second.rootTransform)
			return reject("unsupported clip or missing actor binding");

		foot_ik::ContactRig rig;
		rig.localStream = clip.IsLocalDeltaStream();
		std::array<void*, foot_ik::LegHids.size()> transforms{};
		std::array<Vector3, foot_ik::LegHids.size()> positions{};
		std::array<Quaternion, foot_ik::LegHids.size()> rotations{};
		const auto getRotation = [&](void* transform)
		{
			float q[4]{};
			controller.fnGetWorldRotation(transform, q);
			return Quaternion(q[0], q[1], q[2], q[3]);
		};
		for (size_t i = 0; i < rig.indices.size(); ++i)
		{
			const int hid = foot_ik::LegHids[i];
			const auto bone = std::find_if(clip.bones.begin(), clip.bones.end(), [hid](const BoneMeta& v)
				{ return v.humanoid_id == hid; });
			if (bone == clip.bones.end() || bone->head_space_eye_delta) return reject("missing driven leg bone", hid);
			if (controller.boneOverrides && controller.boneOverrides->enabled &&
				controller.boneOverrides->Find(hid, bone->name))
				return reject("active leg rotation override", hid);
			rig.indices[i] = static_cast<size_t>(bone - clip.bones.begin());
			if (rig.indices[i] >= binding->second.boneTransforms.size()) return reject("no bound leg bone", hid);
			transforms[i] = binding->second.boneTransforms[rig.indices[i]];
			if (!transforms[i] || transforms[i] != controller.fnGetBoneTransform(actor, hid))
				return reject("driven leg transform differs from humanoid binding", hid);
			float p[3]{};
			controller.fnGetWorldPosition(transforms[i], p);
			positions[i] = {p[0], p[1], p[2]};
			rotations[i] = getRotation(transforms[i]);
			if (!sole::Finite(positions[i]) || !sole::ValidRotation(rotations[i])) return reject("invalid leg transform", hid);
			rotations[i] = rotations[i].Normalized();
			if (const int parent = foot_ik::LegParents[i]; parent >= 0)
			{
				void* immediateParent = controller.fnGetTransformParent(transforms[i]);
				void* ancestor = immediateParent;
				for (int depth = 0; ancestor && ancestor != transforms[parent] && depth < 8; ++depth)
				{
					const auto& driven = binding->second.boneTransforms;
					if (std::find(driven.begin(), driven.end(), ancestor) != driven.end())
						return reject("driven intermediary in leg hierarchy", hid);
					ancestor = controller.fnGetTransformParent(ancestor);
				}
				if (ancestor != transforms[parent]) return reject("unexpected leg hierarchy", hid);
				const auto parentRotation = getRotation(immediateParent);
				if (!sole::ValidRotation(parentRotation)) return reject("invalid intermediary rotation", hid);
				rig.parentFrames[i] = (rotations[parent].Inverse() * parentRotation.Normalized()).Normalized();
				rig.offsets[i] = rotations[parent].Inverse().Rotate(positions[i] - positions[parent]);
			}
		}
		if (transforms[0] != binding->second.rootTransform || transforms[3] != soleIkFeet[0] ||
			transforms[6] != soleIkFeet[1])
			return reject("hips or feet differ from certified rig");

		Vector3 sampleRoot;
		std::vector<Quaternion> sampleRotations;
		clip.Sample(player.MotionSourceTime(), sampleRoot, sampleRotations);
		if (rig.indices[0] >= sampleRotations.size() || !sole::ValidRotation(sampleRotations[rig.indices[0]]))
			return reject("missing animated hips rotation");
		const auto actorRotation = getRotation(binding->second.actorTransform);
		if (!sole::ValidRotation(actorRotation)) return reject("invalid actor orientation");
		const auto yaw = Quaternion::FromEulerDegreesXYZ(0.f, controller.placementYawDegrees, 0.f);
		rig.translationBasis = (yaw * actorRotation).Normalized();
		rig.rotationBasis = (rotations[0] * sampleRotations[rig.indices[0]].Normalized().Inverse()).Normalized();
		rig.rootOrigin = positions[0] - rig.translationBasis.Rotate(sampleRoot);

		std::array<SoleFootPose, 2> feet{};
		if (!rig.Predict(sampleRoot, sampleRotations, feet)) return reject("invalid initial rigid leg sample");
		for (int side = 0; side < 2; ++side)
		{
			const auto& live = soleSnapshot.feet[side].pose;
			const auto delta = feet[side].ankle - live.ankle;
			if (sole::Dot(delta, delta) > .000009f ||
				std::abs(Quaternion::Dot(feet[side].footRotation, live.footRotation.Normalized())) < .99996f)
				return reject("animated leg replay differs from live pose", 5 + side);
		}

		std::vector<foot_ik::ContactFrame> samples(clip.total_frames);
		for (size_t frame = 0; frame < samples.size(); ++frame)
		{
			const auto dense = std::span<const Quaternion>(clip.bone_rotations).subspan(
				frame * clip.bone_count, clip.bone_count);
			if (!rig.Predict(clip.root_positions[frame], dense, feet)) return reject("invalid dense leg sample");
			for (int side = 0; side < 2; ++side)
				samples[frame][side] = foot_ik::SampleContact(MeasureSole(feet[side], soleSettings, side));
		}
		soleIkRig = rig;
		soleIkPlan = foot_ik::BuildContactPlan(samples, clip.fps, soleSettings.planeNormal);
		const size_t subdivision = clip.fps < 60.f ? 2 : 1;
		const size_t checks = (samples.size() - 1) * subdivision + 1;
		const float rate = clip.fps * static_cast<float>(subdivision);
		soleIkReachGuardSeconds = .5f / rate;
		soleIkBlockedTimes = {};
		std::array<foot_ik::ContactLegRotations, 2> legRotations;
		for (size_t i = 0; i < checks; ++i)
		{
			const float time = static_cast<float>(i) / rate;
			const std::array contacts{foot_ik::EvaluateContacts(soleIkPlan, 0, time),
				foot_ik::EvaluateContacts(soleIkPlan, 1, time)};
			if (std::none_of(contacts.begin(), contacts.end(), [&](const auto& contact)
				{ return contact.supportWeight > 0.f || (experimentalSoleIk.allowFloorLift && contact.floorLiftM > 0.f); }))
				continue;
			clip.Sample(time, sampleRoot, sampleRotations);
			if (!rig.Predict(sampleRoot, sampleRotations, feet, &legRotations)) return false;
			for (int side = 0; side < 2; ++side)
			{
				const auto foot = MeasureSole(feet[side], soleSettings, side);
				const auto target = foot_ik::PlanTarget(experimentalSoleIk, soleSettings, foot, contacts[side]);
				if (target.actionable && !foot_ik::CanReachTarget(fnSolveSoleIk, feet[side], legRotations[side].hip,
					legRotations[side].knee, target.ankle, soleSettings.planeNormal, foot.floorMinimumDistanceM))
					soleIkBlockedTimes[side].push_back(time);
			}
		}
		LogInfo("[GakuMotion][SoleIK] analyzed " + std::to_string(samples.size()) + " source frames; supports L=" +
			std::to_string(soleIkPlan.supports[0].size()) + " R=" + std::to_string(soleIkPlan.supports[1].size()) +
			"; reach guards L=" + std::to_string(soleIkBlockedTimes[0].size()) +
			" R=" + std::to_string(soleIkBlockedTimes[1].size()));
		return true;
	}

	inline void Core::ApplyExperimentalSoleIk(void* actor, uint64_t priorPoseSerial)
	{
		auto& controller = player.controller;
		const auto& stamp = controller.footPoseWriteStamp;
		if (!SoleIkReady() || controller.targetActor != soleIkActor ||
			soleIkMotionGeneration != loadedMotionGeneration || soleIkSceneSession != injectionSession ||
			soleIkPlaybackCalibration != soleCalibrationGeneration)
		{
			ClearSoleIk();
			return;
		}
		if (actor != soleIkActor) return;
		soleIkTraces = {};
		if (!controller.CanDriveActor(actor) ||
			!soleSnapshot.calibrated || soleSnapshot.actor != actor || soleSnapshot.clipTime != player.currentTime ||
			stamp.actor != actor || stamp.serial == priorPoseSerial ||
			!controller.fnGetBoneTransform || !controller.fnGetTransformParent ||
			!controller.fnGetWorldPosition || !controller.fnGetWorldRotation ||
			!controller.fnGetLocalRotation || !controller.fnSetLocalRotation)
		{
			for (auto& trace : soleIkTraces) trace.status = "missing_fresh_calibrated_pose";
			return;
		}
		const std::array feet{controller.fnGetBoneTransform(actor, 5), controller.fnGetBoneTransform(actor, 6)};
		if (!feet[0] || !feet[1] || (soleIkFeet[0] && soleIkFeet != feet))
		{
			ClearSoleIk();
			return;
		}
		soleIkFeet = feet;
		if (!soleIkPlanAttempted || !sole::Same(soleIkPlacementOffset, controller.initialPositionOffset) ||
			soleIkPlacementYaw != controller.placementYawDegrees)
		{
			soleIkPlanAttempted = true;
			soleIkPlacementOffset = controller.initialPositionOffset;
			soleIkPlacementYaw = controller.placementYawDegrees;
			soleIkPlanReady = BuildSoleIkPlan(actor);
			if (!soleIkPlanReady) LogWarn("[GakuMotion][SoleIK] calibrated leg replay does not match this binding");
		}
		if (!soleIkPlanReady)
		{
			for (auto& trace : soleIkTraces) trace.status = "contact_analysis_unavailable";
			return;
		}

		const auto descendsFrom = [&](void* node, void* ancestor)
		{
			for (int i = 0; node && i < 8; ++i)
			{
				if (node == ancestor) return true;
				node = controller.fnGetTransformParent(node);
			}
			return false;
		};
		const auto rotation = [](IdolController::GetRotationFn get, void* node)
		{
			float q[4]{};
			get(node, q);
			return Quaternion(q[0], q[1], q[2], q[3]);
		};
		const auto set = [&](void* node, const Quaternion& q)
		{
			controller.fnSetLocalRotation(node, q.x, q.y, q.z, q.w);
		};
		const auto position = [&](void* node)
		{
			float v[3]{};
			controller.fnGetWorldPosition(node, v);
			return Vector3(v[0], v[1], v[2]);
		};
		const float sourceTime = player.MotionSourceTime();
		Vector3 sampleRoot;
		std::vector<Quaternion> sampleRotations;
		player.clip.Sample(sourceTime, sampleRoot, sampleRotations);
		std::array<SoleFootPose, 2> predicted{};
		if (!soleIkRig.Predict(sampleRoot, sampleRotations, predicted)) return;
		for (int side = 0; side < 2; ++side)
		{
			auto& trace = soleIkTraces[side];
			const auto& original = soleSnapshot.feet[side];
			const auto delta = predicted[side].ankle - original.pose.ankle;
			if (sole::Dot(delta, delta) > .000009f ||
				!foot_ik::WithinRotation(predicted[side].footRotation, original.pose.footRotation, .99996f))
			{
				trace.status = "calibrated_replay_mismatch";
				continue;
			}
			auto contact = foot_ik::EvaluateContacts(soleIkPlan, side, sourceTime);
			const float gain = foot_ik::ReachWeight(soleIkBlockedTimes[side], sourceTime, soleIkReachGuardSeconds);
			const bool reachRelease = gain == 0.f && (contact.supportWeight > 0.f || contact.floorLiftM > 0.f);
			contact.supportWeight *= gain;
			contact.floorWeight *= gain;
			contact.floorLiftM *= gain;
			trace.target = foot_ik::PlanTarget(experimentalSoleIk, soleSettings, original, contact);
			trace.status = reachRelease ? "reach_release" : trace.target.status;
			if (!trace.target.actionable) continue;

			void* foot = stamp.transforms[side];
			void* hip = controller.fnGetBoneTransform(actor, 1 + side);
			void* knee = controller.fnGetBoneTransform(actor, 3 + side);
			if (!hip || !knee || !foot || !(stamp.mask & (1U << side)) || foot != soleIkFeet[side] ||
				hip == knee || knee == foot || !descendsFrom(knee, hip) || !descendsFrom(foot, knee))
			{
				trace.status = "leg_binding_changed";
				continue;
			}
			void* footParent = controller.fnGetTransformParent(foot);
			const auto hipLocal = rotation(controller.fnGetLocalRotation, hip);
			const auto kneeLocal = rotation(controller.fnGetLocalRotation, knee);
			const auto footLocal = rotation(controller.fnGetLocalRotation, foot);
			const auto hipWorld = rotation(controller.fnGetWorldRotation, hip);
			const auto kneeWorld = rotation(controller.fnGetWorldRotation, knee);
			if (!footParent || !sole::ValidRotation(hipLocal) || !sole::ValidRotation(kneeLocal) ||
				!sole::ValidRotation(footLocal) || !sole::ValidRotation(hipWorld) || !sole::ValidRotation(kneeWorld))
			{
				trace.status = "invalid_leg_rotation";
				continue;
			}
			const auto& pose = original.pose;
			Quaternion hipCorrection, kneeCorrection;
			if (!foot_ik::SolveLeg(fnSolveSoleIk, pose, hipWorld, kneeWorld, trace.target.ankle,
				hipCorrection, kneeCorrection, trace.reached))
			{
				trace.status = "ik_unavailable_or_joint_limit";
				continue;
			}
			set(hip, (hipLocal.Normalized() * hipCorrection).Normalized());
			set(knee, (kneeLocal.Normalized() * kneeCorrection).Normalized());
			const auto parentRotation = rotation(controller.fnGetWorldRotation, footParent);
			const auto preservedFoot = (parentRotation.Normalized().Inverse() * pose.footRotation.Normalized()).Normalized();
			const bool compensate = sole::ValidRotation(parentRotation) &&
				foot_ik::WithinRotation(footLocal, preservedFoot, .96592583f); // Compensation limit: 30 degrees.
			if (compensate) set(foot, preservedFoot);

			auto corrected = pose;
			corrected.ankle = position(foot);
			corrected.footRotation = rotation(controller.fnGetWorldRotation, foot);
			const auto after = MeasureSole(corrected, soleSettings, side);
			if (!compensate) trace.readbackRejection = "foot_compensation_unavailable";
			else if (!after.valid) trace.readbackRejection = "invalid_sole_measurement";
			else if (!foot_ik::WithinRotation(corrected.footRotation, pose.footRotation, .99999f))
				trace.readbackRejection = "foot_rotation_changed";
			else if (const auto* reason = foot_ik::AnkleReadbackRejection(pose.ankle, corrected.ankle,
				trace.target.ankle, soleSettings.planeNormal, original.floorMinimumDistanceM))
				trace.readbackRejection = reason;
			else if (after.floorMinimumDistanceM < (std::min)(0.f, original.floorMinimumDistanceM) - .001f)
				trace.readbackRejection = "sole_increases_penetration";
			if (trace.readbackRejection)
			{
				set(hip, hipLocal);
				set(knee, kneeLocal);
				set(foot, footLocal);
				trace.status = "readback_rejected";
				continue;
			}
			trace.applied = true;
			trace.status = "applied";
		}
	}
}
