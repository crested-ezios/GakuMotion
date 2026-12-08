// Synthetic inputs cover automatic targeting without installation assets.
static void TestExperimentalSoleIkTarget()
{
	BeginTest("sole IK automatic targets and rigid contact replay");
	SoleMeasurementSettings calibration;
	calibration.enabled = calibration.planeCalibrated = calibration.shoeCalibrated = true;
	for (auto& points : calibration.points)
		points = {Vector3{0, -.10f, -.04f}, Vector3{0, -.10f, .06f}, Vector3{0, -.095f, .10f}};
	SoleFootPose pose;
	pose.valid = true;
	pose.hip = {0, .86f, .01f};
	pose.knee = {0, .45f, .08f};
	pose.ankle = {0, .085f, 0};
	pose.toe = {0, .02f, .09f};
	const auto foot = MeasureSole(pose, calibration, 1);
	foot_ik::Settings settings;
	settings.allowFloorLift = true;
	foot_ik::ContactAtTime contact;
	contact.pointIndex = 1;
	contact.supportWeight = contact.floorWeight = 1.f;
	contact.floorLiftM = .015f;
	contact.anchor = foot.points[1].world + Vector3{.03f, .4f, 0};
	auto target = [&] { return foot_ik::PlanTarget(settings, calibration, foot, contact); };
	Check(!target().actionable, "sole IK defaults off");
	settings.enabled = true;
	const auto inside = target();
	Check(inside.actionable && inside.ankle.x > .02f && inside.ankle.x < .03f &&
		std::fabs(inside.ankle.y - .10f) < 1e-6f, "sole IK corrects bounded drift and measured penetration");
	contact.sliding = true;
	Check(!target().actionable && std::string_view(target().window) == "slide", "authored slide vetoes all correction");
	contact.liftBeforeSlide = true;
	contact.floorLiftM = .005f;
	const auto lead = target();
	Check(lead.actionable && lead.supportWeight == 0.f && lead.ankle.x == pose.ankle.x &&
		std::fabs(lead.ankle.y - .09f) < 1e-6f, "eligible glide lead lifts vertically without restoring the anchor");
	settings.allowFloorLift = false;
	Check(!target().actionable, "eligible glide lead respects the floor lift switch");
	settings.allowFloorLift = true;
	contact.sliding = contact.liftBeforeSlide = false;
	contact.floorLiftM = .015f;
	contact.supportWeight = 1.f;
	settings.allowHorizontal = false;
	const auto floorOnly = target();
	Check(floorOnly.actionable && floorOnly.ankle.x == pose.ankle.x &&
		std::fabs(floorOnly.ankle.y - .10f) < 1e-6f, "floor-only correction preserves horizontal motion");
	settings.allowFloorLift = false;
	Check(!target().actionable, "sole IK floor lift can be disabled");
	settings.allowHorizontal = true;
	contact.supportWeight = .25f;
	Check(std::fabs(target().ankle.x - inside.ankle.x * .25f) < 1e-6f &&
		target().ankle.y == pose.ankle.y, "support correction follows the continuous envelope");
	contact.anchor.x = 1.0f;
	Check(!target().actionable && std::string_view(target().status) == "anchor_out_of_range",
		"sole IK rejects a distant world anchor");
	contact.anchor.x = .03f;
	calibration.shoeCalibrated = false;
	Check(!target().actionable, "sole IK requires explicit shoe calibration");
	calibration.shoeCalibrated = true;
	calibration.planeCalibrated = false;
	Check(!target().actionable, "sole IK requires explicit plane calibration");

	foot_ik::ContactRig rig;
	rig.localStream = true;
	std::array<Quaternion, foot_ik::LegHids.size()> rotations{};
	for (size_t i = 0; i < rotations.size(); ++i)
	{
		rig.indices[i] = i;
		rotations[i] = Quaternion::Identity();
		if (foot_ik::LegParents[i] >= 0) rig.offsets[i] = {0.f, -.2f, 0.f};
	}
	rotations[1] = Quaternion::FromEulerDegreesXYZ(0.f, 0.f, 90.f);
	std::array<SoleFootPose, 2> feet{};
	Check(rig.Predict({1.f, .9f, 2.f}, rotations, feet) &&
		std::fabs(feet[0].ankle.x - 1.4f) < 1e-5f && std::fabs(feet[1].ankle.y - .3f) < 1e-5f,
		"contact preview composes the target's actual parent-local translations");
	rig.parentFrames[1] = Quaternion::FromEulerDegreesXYZ(0.f, 0.f, -90.f);
	Check(rig.Predict({1.f, .9f, 2.f}, rotations, feet) &&
		std::fabs(feet[0].ankle.x - 1.f) < 1e-5f && std::fabs(feet[0].ankle.y - .3f) < 1e-5f,
		"contact preview includes the rigid intermediary parent rotation");
	const std::array blocked{.5f, .55f};
	Check(foot_ik::ReachWeight(blocked, .5f, .01f) == 0.f &&
		foot_ik::ReachWeight(blocked, .46f, .01f) > 0.f &&
		foot_ik::ReachWeight(blocked, .46f, .01f) < 1.f &&
		foot_ik::ReachWeight(blocked, .70f, .01f) == 1.f,
		"unreachable contact poses smoothly release based on source time");
}
