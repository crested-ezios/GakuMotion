static void TestRaisedArmAuxHalfTurn()
{
	BeginTest("Raised upper arms preserve sleeve support across a half turn");
	IdolController controller;
	controller.fnGetLocalRotation = [](void* transform, float* out)
	{
		const auto q = *static_cast<Quaternion*>(transform);
		out[0] = q.x; out[1] = q.y; out[2] = q.z; out[3] = q.w;
	};
	controller.fnSetLocalRotation = [](void* transform, float x, float y, float z, float w)
	{
		*static_cast<Quaternion*>(transform) = {x, y, z, w};
	};
	IdolBoneBinding binding;
	Quaternion upper[2], forearm[2], helpers[4];
	for (int i = 0; i < 2; ++i)
	{
		auto& arm = i == 0 ? binding.leftArmAux : binding.rightArmAux;
		arm.upperArm = &upper[i];
		arm.foreArm = &forearm[i];
		arm.upperArmH = &helpers[i * 2];
		arm.upperArmRollH = &helpers[i * 2 + 1];
	}
	const auto elbow = Quaternion::FromEulerDegreesXYZ(0, 65, 0);
	const auto lift = Quaternion::FromEulerDegreesXYZ(0, 0, -90);
	const auto pose = [&](float twist, bool negate = false, bool continuity = true)
	{
		controller.forearmHContinuity = continuity;
		const auto turn = twist == 180.f ? Quaternion(1, 0, 0, 0)
			: Quaternion::FromEulerDegreesXYZ(twist, 0, 0);
		auto q = lift * turn;
		if (negate) q = Quaternion(-q.x, -q.y, -q.z, -q.w);
		upper[0] = upper[1] = q;
		forearm[0] = forearm[1] = elbow;
		controller.ApplyAuxModelToBinding(binding);
		for (int i = 0; i < 2; ++i)
			Check(QuatNear(upper[i], q) && QuatNear(forearm[i], elbow),
			      "upper-arm helper evaluation leaves both main joints unchanged");
		std::array<float, 4> angles{};
		for (std::size_t i = 0; i < angles.size(); ++i)
			angles[i] = 114.591559f * std::atan2(helpers[i].x, helpers[i].w);
		return angles;
	};
	for (float twist : {0.f, 45.f, -90.f, 120.f})
		Check(pose(twist) == pose(twist, false, false), "ordinary arm poses retain fitted values");

	const auto legacyBefore = pose(179.9f, false, false);
	const auto legacyAfter = pose(180.1f, false, false);
	const auto seam = pose(180.f);
	const auto before = pose(179.9f);
	const auto after = pose(180.1f);
	for (std::size_t i = 0; i < seam.size(); ++i)
	{
		Check(std::fabs(legacyAfter[i] - legacyBefore[i]) > 50.f,
		      "both fitted channels on each side exhibit the legacy branch cut");
		Check(std::fabs(before[i] - seam[i]) < 1.f && std::fabs(after[i] - seam[i]) < 1.f,
		      "sleeve helpers stay continuous through the half turn");
	}
	for (float twist : {180.f, 179.9f, 180.1f, 155.f, 205.f})
		Check(pose(twist) == pose(twist, true), "quaternion sign does not change sleeve support");
	Check(pose(180.f) == seam, "revisiting the seam is independent of playback order");
}

// The fixture contains only local ForeArm quaternions and ForeArm_H angles
// sampled from the Getcha! runtime diagnostic, never the VMD or baked clip.
static void TestForearmGetchaAuxRegression()
{
	TestRaisedArmAuxHalfTurn();
	BeginTest("Getcha ForeArm_H continuity from bilateral live readback");

	struct Pose
	{
		int frame;
		std::array<Quaternion, 2> source;
		std::array<float, 2> expectedY;
		std::array<float, 2> legacyY;
	};
	const Pose samples[] = {
		{
			3374,
			{Quaternion{0.121640682f, 0.231642663f, 0.0198603217f, 0.964961529f},
			 Quaternion{-0.599343956f, 0.124676913f, -0.790722728f, 0.000179830939f}},
			{-10.79891776f, -0.0001758808624f}, {-10.79891776f, -71.93389909f},
		},
		{
			3375,
			{Quaternion{0.121640623f, 0.231642663f, 0.0198602602f, 0.964961588f},
			 Quaternion{-0.596471548f, 0.122964762f, -0.793156683f, -0.00197697617f}},
			{-10.79891776f, 0.01839997587f}, {-10.79891776f, 71.26313584f},
		},
		{
			3376,
			{Quaternion{0.121640667f, 0.231642678f, 0.0198602881f, 0.964961529f},
			 Quaternion{-0.594270051f, 0.13144353f, -0.793440819f, 0.00418731757f}},
			{-10.79891776f, -0.1256064164f}, {-10.79891776f, -70.54031565f},
		},
		{
			3334,
			{Quaternion{0.121640593f, 0.231642708f, 0.0198602602f, 0.964961588f},
			 Quaternion{-0.134506926f, 0.330457032f, -0.0584353209f, 0.932358027f}},
			{-10.79891861f, -15.61274396f}, {-10.79891861f, -15.61274396f},
		},
		{
			3335,
			{Quaternion{0.12164066f, 0.231642693f, 0.0198603068f, 0.964961648f},
			 Quaternion{-0.194951519f, 0.239604414f, -0.0631670803f, 0.948996127f}},
			{-10.79891776f, -11.33600494f}, {-10.79891776f, -11.33600494f},
		},
		{
			3336,
			{Quaternion{0.121640682f, 0.231642723f, 0.0198603217f, 0.964961588f},
			 Quaternion{-0.255647033f, 0.183466882f, -0.064511992f, 0.947007239f}},
			{-10.79891946f, -8.771420736f}, {-10.79891946f, -8.771420736f},
		},
		{
			2378,
			{Quaternion{-0.402094543f, 0.221414372f, -0.888418913f, 0.00275780354f},
			 Quaternion{-0.546496451f, 0.169459686f, -0.819930911f, 0.0183951873f}},
			{-0.2247467947f, -4.811053534f}, {-71.42912233f, -67.04376178f},
		},
		{
			2379,
			{Quaternion{-0.402468741f, 0.213336304f, -0.890227675f, -0.00116274005f},
			 Quaternion{-0.529505014f, 0.119369805f, -0.839602351f, -0.0210514665f}},
			{0.03957996654f, 0.9661193831f}, {71.75018558f, 63.99876684f},
		},
	};

	struct Arm
	{
		Quaternion forearm, hand, support, roll, handSupport;
	};
	Arm arms[2];
	const auto configure = [](auto& binding, Arm& arm)
	{
		binding.foreArm = &arm.forearm;
		binding.hand = &arm.hand;
		binding.foreArmH = &arm.support;
		binding.foreArmRollH = &arm.roll;
		binding.handH = &arm.handSupport;
	};

	IdolController controller;
	controller.fnGetLocalRotation = [](void* transform, float* out)
	{
		const auto& rotation = *static_cast<Quaternion*>(transform);
		out[0] = rotation.x; out[1] = rotation.y; out[2] = rotation.z; out[3] = rotation.w;
	};
	controller.fnSetLocalRotation = [](void* transform, float x, float y, float z, float w)
	{
		*static_cast<Quaternion*>(transform) = {x, y, z, w};
	};
	IdolBoneBinding binding;
	configure(binding.leftArmAux, arms[0]);
	configure(binding.rightArmAux, arms[1]);
	arms[0].hand = Quaternion::FromEulerDegreesXYZ(35.0f, 0, 0);
	arms[1].hand = Quaternion::FromEulerDegreesXYZ(-35.0f, 0, 0);

	const auto evaluate = [&](const std::array<Quaternion, 2>& input, bool negate)
	{
		for (std::size_t side = 0; side < 2; ++side)
		{
			const auto q = input[side];
			arms[side].forearm = negate ? Quaternion(-q.x, -q.y, -q.z, -q.w) : q;
		}
		controller.ApplyAuxModelToBinding(binding);
		std::array<float, 2> angles{};
		for (std::size_t side = 0; side < 2; ++side)
		{
			const auto q = arms[side].support;
			angles[side] = 114.591559f * std::atan2(q.y, q.w);
			Check(std::fabs(q.x) < 1.0e-6f && std::fabs(q.z) < 1.0e-6f,
			      "support is a local Y rotation");
			const auto got = arms[side].forearm;
			const auto want = input[side];
			const float sign = negate ? -1.0f : 1.0f;
			Check(got.x == sign * want.x && got.y == sign * want.y &&
			      got.z == sign * want.z && got.w == sign * want.w,
			      "support evaluation leaves the authored main forearm untouched");
		}
		return angles;
	};
	const auto verify = [&](const Pose& sample, bool negate, bool legacy = false)
	{
		const auto actual = evaluate(sample.source, negate);
		const auto expected = legacy ? sample.legacyY : sample.expectedY;
		for (std::size_t side = 0; side < 2; ++side)
		{
			Check(std::fabs(actual[side] - expected[side]) <= 0.002f,
			      "f" + std::to_string(sample.frame) + (side == 0 ? " left" : " right") +
			      " observed ForeArm_H Y matches");
		}
		return actual;
	};

	// Start on the problem pose, then replay chronological and out-of-order seeks.
	Check(controller.forearmHContinuity, "new controllers enable the validated mode");
	const auto direct = verify(samples[1], false);
	for (const auto& sample : samples)
	{
		verify(sample, false);
		verify(sample, true);
	}
	for (std::size_t approach : {0u, 2u, 4u})
	{
		verify(samples[approach], false);
		Check(verify(samples[1], false) == direct, "target frame is independent of seek approach");
	}
	const auto preceding = verify(samples[0], false);
	const auto following = verify(samples[2], false);
	Check(std::fabs(direct[1] - preceding[1]) < 0.20f &&
	      std::fabs(following[1] - direct[1]) < 0.20f,
	      "right three-frame visual repro has no independent helper discontinuity");

	const Quaternion exactHalfTurn(0, 1, 0, 0);
	const Quaternion undefinedY(1, 0, 0, 0);
	for (const auto input : {exactHalfTurn, undefinedY})
	{
		const std::array<Quaternion, 2> pose{input, input};
		const auto seam = evaluate(pose, false);
		Check(std::fabs(seam[0]) < 0.002f && std::fabs(seam[1]) < 0.002f &&
		      seam == evaluate(pose, true), "both sides agree at the half-turn or undefined Y projection");
	}
	const auto calibrated = Quaternion::FromEulerDegreesXYZ(0, 150.0f, 0);
	const auto calibration = evaluate({calibrated, calibrated}, false);
	Check(std::fabs(calibration[0] + 60.0f) < 0.002f &&
	      std::fabs(calibration[1] + 60.0f) < 0.002f,
	      "both sides retain the existing calibration through reliable 150-degree input");

	verify(samples[1], false);
	const auto leftRoll = arms[0].roll;
	const auto rightRoll = arms[1].roll;
	const auto leftHand = arms[0].handSupport;
	const auto rightHand = arms[1].handSupport;
	controller.forearmHContinuity = false;
	const auto first = verify(samples[0], false, true);
	const auto middle = verify(samples[1], false, true);
	const auto last = verify(samples[2], false, true);
	Check(std::fabs(middle[1] - first[1]) > 140.0f && std::fabs(last[1] - middle[1]) > 140.0f,
	      "diagnostic opt-out reproduces both legacy hops despite PR #4 sign normalization");
	for (std::size_t ordinary : {3u, 4u, 5u})
		verify(samples[ordinary], false, true);
	verify(samples[1], false, true);
	Check(QuatNear(leftRoll, arms[0].roll) && QuatNear(rightRoll, arms[1].roll) &&
	      QuatNear(leftHand, arms[0].handSupport) && QuatNear(rightHand, arms[1].handSupport),
	      "continuity keeps ordinary +-35 degree wrist calibration identical when disabled");
}

static void TestWristTwistContinuityRegression()
{
	BeginTest("Wrist ForeArm_Roll_H and Hand_H continuity across +-180 deg twist");

	struct Arm
	{
		Quaternion forearm, hand, support, roll, handSupport;
	};
	Arm arms[2];
	const auto configure = [](auto& binding, Arm& arm)
	{
		binding.foreArm = &arm.forearm;
		binding.hand = &arm.hand;
		binding.foreArmH = &arm.support;
		binding.foreArmRollH = &arm.roll;
		binding.handH = &arm.handSupport;
	};

	IdolController controller;
	controller.fnGetLocalRotation = [](void* transform, float* out)
	{
		const auto& rotation = *static_cast<Quaternion*>(transform);
		out[0] = rotation.x; out[1] = rotation.y; out[2] = rotation.z; out[3] = rotation.w;
	};
	controller.fnSetLocalRotation = [](void* transform, float x, float y, float z, float w)
	{
		*static_cast<Quaternion*>(transform) = {x, y, z, w};
	};
	IdolBoneBinding binding;
	configure(binding.leftArmAux, arms[0]);
	configure(binding.rightArmAux, arms[1]);

	const auto degX = [](Quaternion q)
	{
		return 114.591559f * std::atan2(q.x, q.w);
	};
	const auto degY = [](Quaternion q)
	{
		return 114.591559f * std::atan2(q.y, q.w);
	};
	const auto shortestAngleDeg = [](Quaternion a, Quaternion b)
	{
		const float dot = std::clamp(std::fabs(Quaternion::Dot(a, b)), 0.0f, 1.0f);
		return 114.591559f * std::acos(dot);
	};

	struct SampleOut
	{
		std::array<float, 2> forearmH{};
		std::array<float, 2> rollAngle{};
		std::array<float, 2> handAngle{};
		std::array<Quaternion, 2> rollQ{};
		std::array<Quaternion, 2> handQ{};
	};

	const auto evalWrist = [&](const Quaternion& leftHand, const Quaternion& rightHand, bool negate = false)
	{
		arms[0].forearm = Quaternion::FromEulerDegreesXYZ(0.0f, 60.0f, 0.0f);
		arms[1].forearm = Quaternion::FromEulerDegreesXYZ(0.0f, 60.0f, 0.0f);
		arms[0].hand = negate ? Quaternion(-leftHand.x, -leftHand.y, -leftHand.z, -leftHand.w) : leftHand;
		arms[1].hand = negate ? Quaternion(-rightHand.x, -rightHand.y, -rightHand.z, -rightHand.w) : rightHand;
		controller.ApplyAuxModelToBinding(binding);

		SampleOut out{};
		for (std::size_t side = 0; side < 2; ++side)
		{
			out.forearmH[side] = degY(arms[side].support);
			out.rollAngle[side] = degX(arms[side].roll);
			out.handAngle[side] = degX(arms[side].handSupport);
			out.rollQ[side] = arms[side].roll;
			out.handQ[side] = arms[side].handSupport;
			Check(std::fabs(arms[side].roll.y) < 1.0e-6f && std::fabs(arms[side].roll.z) < 1.0e-6f &&
			      std::fabs(arms[side].handSupport.y) < 1.0e-6f && std::fabs(arms[side].handSupport.z) < 1.0e-6f,
			      "wrist helpers remain pure local X rotations");
			Check(std::fabs(out.forearmH[side] + 24.0f) <= 0.002f,
			      "bent forearm helper stays steady at -24 deg during wrist twist");
		}
		return out;
	};

	Check(controller.forearmHContinuity, "continuity mode enabled by default for wrist channels");

	// Issue #25 minimal repro across +180 and -180 on both sides.
	for (const float center : {180.0f, -180.0f})
	{
		const float xBefore = center - 0.1f;
		const float xAfter = center + 0.1f;
		const auto before = evalWrist(Quaternion::FromEulerDegreesXYZ(xBefore, 0.0f, 0.0f),
		                              Quaternion::FromEulerDegreesXYZ(xBefore, 0.0f, 0.0f));
		const auto after = evalWrist(Quaternion::FromEulerDegreesXYZ(xAfter, 0.0f, 0.0f),
		                             Quaternion::FromEulerDegreesXYZ(xAfter, 0.0f, 0.0f));
		for (std::size_t side = 0; side < 2; ++side)
		{
			const float rollStep = shortestAngleDeg(before.rollQ[side], after.rollQ[side]);
			const float handStep = shortestAngleDeg(before.handQ[side], after.handQ[side]);
			Check(rollStep < 0.01f && handStep < 0.01f,
			      std::string(side == 0 ? "left" : "right") + " seam crossing near " + std::to_string(center) +
			      " stays continuous within 0.01 deg");
		}
	}

	// Preserve existing calibration identically through +-150 deg and verify sign & reverse-seek invariance.
	for (const float angle : {-150.0f, -90.0f, -35.0f, 35.0f, 90.0f, 150.0f})
	{
		const auto q = Quaternion::FromEulerDegreesXYZ(angle, 0.0f, 0.0f);
		const auto direct = evalWrist(q, q, false);
		const auto negated = evalWrist(q, q, true);
		for (std::size_t side = 0; side < 2; ++side)
		{
			Check(std::fabs(direct.rollAngle[side] - 0.36666667f * angle) <= 0.002f &&
			      std::fabs(direct.handAngle[side] - 0.66f * angle) <= 0.002f,
			      "both sides retain exact calibrated wrist twist at " + std::to_string(angle));
			Check(QuatNear(direct.rollQ[side], negated.rollQ[side]) &&
			      QuatNear(direct.handQ[side], negated.handQ[side]),
			      "wrist output is invariant to quaternion sign at " + std::to_string(angle));
		}
	}

	// Reverse / out-of-order sampling at the seam gives identical results regardless of prior pose.
	const auto q179 = Quaternion::FromEulerDegreesXYZ(179.9f, 0.0f, 0.0f);
	const auto q180 = Quaternion::FromEulerDegreesXYZ(180.1f, 0.0f, 0.0f);
	const auto q90 = Quaternion::FromEulerDegreesXYZ(90.0f, 0.0f, 0.0f);
	const auto forward180 = evalWrist(q180, q180);
	evalWrist(q90, q90);
	const auto reverse179 = evalWrist(q179, q179);
	const auto forward179 = evalWrist(q179, q179);
	evalWrist(q180, q180);
	const auto back179 = evalWrist(q179, q179);
	const auto reseek180 = evalWrist(q180, q180);
	for (std::size_t side = 0; side < 2; ++side)
	{
		Check(QuatNear(forward180.rollQ[side], reseek180.rollQ[side]) &&
		      QuatNear(forward180.handQ[side], reseek180.handQ[side]) &&
		      QuatNear(reverse179.rollQ[side], forward179.rollQ[side]) &&
		      QuatNear(forward179.handQ[side], back179.handQ[side]),
		      "wrist continuity is stateless across reverse and out-of-order seeks");
	}

	// Exact half turn (1, 0, 0, 0) and undefined X projection half turns (0, 1, 0, 0) / (0, 0, 1, 0) settle at 0 deg.
	for (const Quaternion& singularity : {Quaternion{1.0f, 0.0f, 0.0f, 0.0f},
	                                      Quaternion{0.0f, 1.0f, 0.0f, 0.0f},
	                                      Quaternion{0.0f, 0.0f, 1.0f, 0.0f}})
	{
		const auto s = evalWrist(singularity, singularity, false);
		const auto sNeg = evalWrist(singularity, singularity, true);
		for (std::size_t side = 0; side < 2; ++side)
		{
			Check(std::fabs(s.rollAngle[side]) <= 0.002f && std::fabs(s.handAngle[side]) <= 0.002f &&
			      QuatNear(s.rollQ[side], sNeg.rollQ[side]) && QuatNear(s.handQ[side], sNeg.handQ[side]),
			      "exact X half-turn and undefined X projection agree at 0 deg on both sides");
		}
	}

	// Exercise the actual sampled-pose path, not just two isolated rotations.
	// The left and right hands move through opposite branches. Alternate q/-q.
	MotionClip sweep;
	sweep.version = 4;
	sweep.format = MotionClip::Format::kGkClip;
	sweep.fps = 30.f;
	sweep.total_frames = 361;
	sweep.bones = {{15, "LeftLowerArm"}, {16, "RightLowerArm"}, {17, "LeftHand"}, {18, "RightHand"}};
	sweep.bone_count = 4;
	sweep.bone_parent_hids = BuildBoneParentHids(sweep.bones);
	sweep.root_positions.resize(sweep.total_frames);
	const auto elbow = Quaternion::FromEulerDegreesXYZ(0, 60, 0);
	for (int i = 0; i <= 360; ++i)
	{
		sweep.bone_rotations.insert(sweep.bone_rotations.end(), {elbow, elbow});
		for (int sign : {-1, 1})
		{
			auto q = Quaternion::FromEulerDegreesXYZ(float(sign * i), 0, 0);
			if (i % 2) q = Quaternion(-q.x, -q.y, -q.z, -q.w);
			sweep.bone_rotations.push_back(q);
		}
	}
	binding.actor = &binding;
	binding.bindPoseCaptured = true;
	binding.boneTransforms = {&arms[0].forearm, &arms[1].forearm, &arms[0].hand, &arms[1].hand};
	const auto sampleFrame = [&](float f)
	{
		controller.ApplyMotionToBinding(binding, sweep, f / sweep.fps);
		for (int side = 0; side < 2; ++side)
		{
			const float angle = side ? f : -f;
			const auto& arm = arms[side];
			if (!QuatNear(arm.hand, Quaternion::FromEulerDegreesXYZ(angle, 0, 0)) ||
			    std::fabs(degY(arm.support) + 24.f) > .002f) return false;
			if (f <= 240.f && (std::fabs(degX(arm.roll) - angle * .36666667f) > .002f ||
			                   std::fabs(degX(arm.handSupport) - angle * .66f) > .002f)) return false;
		}
		return true;
	};
	Check(sampleFrame(180.1f) && sampleFrame(179.9f) && sampleFrame(0.f) && sampleFrame(180.f),
	      "first sample beyond seam, reverse seek and exact half turn retain calibrated twist");
	bool valid = true;
	float previous = 0.f;
	for (int i = 0; i <= 360; ++i)
	{
		valid &= sampleFrame(float(i));
		const float current = degX(arms[1].handSupport);
		valid &= std::isfinite(current) && std::fabs(current - previous) < 1.51f;
		previous = current;
	}
	Check(valid && std::fabs(previous) < .002f, "no snap through a full revolution or on returning to neutral");
	for (int i = 480; i >= 0; --i) valid &= sampleFrame(.5f * i);
	Check(valid, "reverse fractional samples use source keys, not previous helper outputs");

	BoneOverrideSet wristEdits;
	BoneRotationOffset pitch;
	pitch.humanoidId = 18;
	controller.SetBoneOverrides(&wristEdits);
	for (float x : {179.9f, 180.1f, 179.9f})
	{
		pitch.eulerDeg = {x, 0, 0};
		wristEdits.SetDynamic({pitch});
		controller.ApplyMotionToBinding(binding, sweep, 0.f);
		Check(std::fabs(degX(arms[1].handSupport) - .66f * x) < .002f,
		      "paused local X edits keep the authored turn across the seam");
	}
	// A second turn crosses the original zero at 360, but a -60 degree
	// local adjustment puts the actual neutral crossing at 420.
	auto twice = sweep;
	twice.total_frames = 721;
	twice.root_positions.resize(721);
	twice.bone_rotations.insert(twice.bone_rotations.end(), sweep.bone_rotations.begin() + 4,
	                           sweep.bone_rotations.end());
	pitch.eulerDeg = {-60, 0, 0};
	wristEdits.SetDynamic({pitch});
	previous = -.66f * 60.f;
	bool bounded = true;
	for (int i = 0; i <= 720; ++i)
	{
		controller.ApplyMotionToBinding(binding, twice, float(i) / twice.fps);
		const float current = degX(arms[1].handSupport);
		bounded &= std::isfinite(current) && std::fabs(current - previous) < 1.51f;
		previous = current;
	}
	Check(bounded, "local pitch is included before resolving turns, including the authored neutral crossing");
	controller.SetBoneOverrides(nullptr);

	auto world = sweep;
	world.format = MotionClip::Format::kGkWorldDump;
	for (size_t i = 0; i < world.bone_rotations.size(); i += 4)
		for (size_t side : {2u, 3u}) world.bone_rotations[i + side] = elbow * world.bone_rotations[i + side];
	aux_model::WristTwistTrack track;
	track.Build(world, 18, Quaternion::Identity());
	Check(std::fabs(track.Reference(190.5f) - 190.5f) < .002f,
	      "actor-relative hand is expressed in the moving forearm frame");
	world.bone_rotations[180 * 4 + 3] = elbow * Quaternion{0, 1, 0, 0};
	track.Build(world, 18, Quaternion::Identity());
	Check(!std::isfinite(track.Reference(180.f)) && track.Reference(181.f) < 0.f,
	      "undefined X projection breaks the turn instead of propagating a stale branch");

	// Diagnostic opt-out confirms the legacy >120 deg jump is reproduced without continuity.
	controller.forearmHContinuity = false;
	const auto legacyBefore = evalWrist(q179, q179);
	const auto legacyAfter = evalWrist(q180, q180);
	for (std::size_t side = 0; side < 2; ++side)
	{
		Check(shortestAngleDeg(legacyBefore.rollQ[side], legacyAfter.rollQ[side]) > 120.0f &&
		      shortestAngleDeg(legacyBefore.handQ[side], legacyAfter.handQ[side]) > 120.0f,
		      "disabling continuity reproduces Issue #25 >120 deg jump across 180 deg");
	}
}

static void TestForearmAuxContinuityConfig()
{
	BeginTest("ForeArm_H continuity defaults and runtime configuration");
	namespace fs = std::filesystem;
	const fs::path file = fs::temp_directory_path() / "gkmotion_forearm_continuity_control.json";
	Core core;
	core.config.path = file.string();
	IdolController secondary;
	const auto reload = [&](const char* input)
	{
		WriteTextFile(file, input);
		Check(core.config.Reload(), "load forearm continuity option");
		core.ApplyDeclarativeConfig();
		secondary.CopyRuntimeConfigurationFrom(core.player.controller);
	};
	Check(core.config.forearmHContinuity && core.player.controller.forearmHContinuity,
	      "control and controller defaults agree");
	reload(R"({"aux":{"mode":0,"forearm_h_continuity":false}})");
	Check(!core.config.forearmHContinuity && !core.player.controller.forearmHContinuity &&
	      !secondary.forearmHContinuity, "explicit false follows the actor runtime settings");
	reload(R"({"aux":{"mode":0}})");
	Check(core.config.forearmHContinuity && core.player.controller.forearmHContinuity &&
	      secondary.forearmHContinuity, "removing the option restores the default for all controllers");
	reload(R"({"aux":{"forearm_h_continuity":false}})");
	reload(R"({"aux":{"forearm_h_continuity":"false"}})");
	Check(core.config.forearmHContinuity && core.player.controller.forearmHContinuity,
	      "invalid types cannot turn off continuity");
	fs::remove(file);
}
