namespace GakuMotion
{
	inline foot_grounding::LegPose IdolController::ReadGroundingLeg(const std::array<void*, 4>& bones,
		bool toeKeyed) const
	{
		foot_grounding::LegPose leg;
		leg.toeKeyed = toeKeyed;
		Vector3* positions[] = {&leg.hip, &leg.knee, &leg.ankle, &leg.toe};
		Quaternion* rotations[] = {&leg.thigh, &leg.shin, &leg.foot, &leg.toes};
		for (size_t i = 0; i < bones.size(); ++i)
		{
			if (!bones[i]) return {};
			const float nan = std::numeric_limits<float>::quiet_NaN();
			float p[]{nan, nan, nan}, q[4]{};
			fnGetWorldPosition(bones[i], p);
			fnGetWorldRotation(bones[i], q);
			*positions[i] = {p[0], p[1], p[2]};
			*rotations[i] = {q[0], q[1], q[2], q[3]};
			if (!sole::Finite(*positions[i]) || !sole::ValidRotation(*rotations[i])) return {};
			*rotations[i] = rotations[i]->Normalized();
		}
		leg.valid = true;
		return leg;
	}

	inline void IdolController::BindFootGrounding(IdolBoneBinding& b) const
	{
		if (!b.actorTransform || !b.rootTransform || !fnGetWorldPosition || !fnGetWorldRotation ||
			!fnGetTransformParent || !fnSetWorldPosition || !fnSetLocalRotation)
			return;
		auto& binding = b.footGrounding;
		for (size_t side = 0; side < binding.bones.size(); ++side)
		{
			auto& bones = binding.bones[side];
			auto& parents = binding.parents[side];
			for (size_t i = 0; i < bones.size(); ++i)
			{
				bones[i] = fnGetBoneTransform(b.actor, FootGroundingBinding::Hids[side][i]);
				if (bones[i]) parents[i] = fnGetTransformParent(bones[i]);
			}
			bool chainValid = true;
			for (size_t i = 0; i < bones.size() && chainValid; ++i)
			{
				void* ancestor = parents[i];
				const void* expected = i == 0 ? b.rootTransform : bones[i - 1];
				for (int depth = 0; ancestor && ancestor != expected && depth < 12; ++depth)
					ancestor = fnGetTransformParent(ancestor);
				chainValid = bones[i] && expected && ancestor == expected;
			}
			if (chainValid)
				binding.geometry[side] = foot_grounding::BindGeometry(
					ReadGroundingLeg(bones, false), b.restActorPos, static_cast<int>(side));
		}
	}

	inline void IdolController::ApplyFootGrounding(IdolBoneBinding& b, const MotionClip& clip, float time,
		float floor, const std::array<unsigned, 2>& written)
	{
		using namespace foot_grounding;
		auto& binding = b.footGrounding;
		auto& sample = binding.sample;
		sample = {};
		const auto& settings = footGroundingSettings;
		if ((!settings.enabled && !settings.diagnostics) || !CanDriveActor(b.actor) ||
			(clip.format != MotionClip::Format::kGkClip && clip.format != MotionClip::Format::kLegacyGkmo) ||
			!std::isfinite(time) || !std::isfinite(floor))
		{
			binding.state = {};
			return;
		}

		std::array<LegPose, 2> pose{};
		for (size_t side = 0; side < pose.size(); ++side)
			if (binding.geometry[side].valid && (written[side] & 7u) == 7u)
			{
				auto& leg = pose[side];
				leg = ReadGroundingLeg(binding.bones[side], (written[side] & 8u) != 0);
				const auto& g = binding.geometry[side];
				// A scaled or rebuilt chain needs fresh bind geometry. A
				// transform-only solve cannot change an authored segment length.
				leg.valid = leg.valid &&
					std::fabs(Length(leg.knee - leg.hip) - g.upper) < .001f &&
					std::fabs(Length(leg.ankle - leg.knee) - g.lower) < .001f;
			}
		const bool reset = binding.seek != footGroundingSeek || !(binding.appliedSettings == settings);
		binding.seek = footGroundingSeek;
		binding.appliedSettings = settings;
		sample = Solve(binding.geometry, pose, floor, time, reset, settings, binding.state);
		if (std::fabs(sample.hipsDelta) > 1e-7f)
		{
			float p[3]{};
			fnGetWorldPosition(b.rootTransform, p);
			fnSetWorldPosition(b.rootTransform, p[0], p[1] + sample.hipsDelta, p[2]);
		}

		for (size_t side = 0; side < pose.size(); ++side)
		{
			auto& foot = sample.feet[side];
			if (!foot.valid) continue;
			auto& leg = sample.legs[side];
			if (leg.write)
			{
				const Quaternion output[] = {leg.pose.thigh, leg.pose.shin, leg.pose.foot, leg.pose.toes};
				const size_t count = pose[side].toeKeyed ? 4 : 3;
				for (size_t i = 0; i < count; ++i)
				{
					float q[4]{};
					fnGetWorldRotation(binding.parents[side][i], q);
					const Quaternion parent{q[0], q[1], q[2], q[3]};
					if (!sole::ValidRotation(parent)) break;
					const auto local = (parent.Normalized().Inverse() * output[i]).Normalized();
					fnSetLocalRotation(binding.bones[side][i], local.x, local.y, local.z, local.w);
				}
			}
			if (settings.diagnostics && (leg.write || std::fabs(sample.hipsDelta) > 1e-7f))
			{
				const auto readback = ReadGroundingLeg(binding.bones[side], pose[side].toeKeyed);
				if (readback.valid) foot.after = Measure(binding.geometry[side], readback, floor);
				else foot.valid = false;
			}
		}
		if (settings.diagnostics && fnLogInfo)
		{
			const auto now = std::chrono::steady_clock::now();
			if (now - binding.lastLog >= std::chrono::seconds(1))
			{
				binding.lastLog = now;
				const auto& l = sample.feet[0];
				const auto& r = sample.feet[1];
				fnLogInfo("[GakuMotion][FootGrounding] actor=%p t=%.3f enabled=%d floor_m=%.4f hips_delta_mm=%+.2f "
					"L(valid=%d w=%.2f heel/toe_mm=%+.2f/%+.2f->%+.2f/%+.2f clamp=%d) "
					"R(valid=%d w=%.2f heel/toe_mm=%+.2f/%+.2f->%+.2f/%+.2f clamp=%d)",
					b.actor, time, int(settings.enabled), floor, sample.hipsDelta * 1000.f,
					int(l.valid), l.weight, l.before.heel * 1000.f, l.before.toe * 1000.f,
					l.after.heel * 1000.f, l.after.toe * 1000.f, int(l.reachClamped),
					int(r.valid), r.weight, r.before.heel * 1000.f, r.before.toe * 1000.f,
					r.after.heel * 1000.f, r.after.toe * 1000.f, int(r.reachClamped));
			}
		}
	}
}
