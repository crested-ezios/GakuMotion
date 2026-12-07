// The fixture contains only local ForeArm quaternions and ForeArm_H angles
// sampled from the Getcha! runtime diagnostic, never the VMD or baked clip.
static void TestForearmGetchaAuxRegression()
{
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
	      "the ForeArm_H option does not affect either wrist-driven helper");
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
