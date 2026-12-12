// Synthetic times and shoe point trajectories exercise the classification
// independently of a clip's name, pose evaluator, and process play state.
static void TestAutomaticSoleContacts()
{
	BeginTest("automatic sole supports, transitions, and authored slides");
	using namespace GakuMotion::foot_ik;
	SoleMeasurementSettings calibration;
	calibration.enabled = calibration.planeCalibrated = calibration.shoeCalibrated = true;
	for (auto& points : calibration.points)
		points = {Vector3{0, -.10f, -.06f}, Vector3{0, -.10f, .04f}, Vector3{0, -.10f, .12f}};
	constexpr float rate = 30.f;
	const auto at = [&](const ContactPlan& plan, int side, float frame)
	{
		return EvaluateContacts(plan, side, frame / rate);
	};
	const auto sample = [&](int side, float x, float signedDistance)
	{
		SoleFootPose pose;
		pose.valid = true;
		pose.hip = {x, .85f, .01f};
		pose.knee = {x, .45f, .05f};
		pose.ankle = {x, .10f + signedDistance, 0};
		pose.toe = {x, signedDistance, .13f};
		return SampleContact(MeasureSole(pose, calibration, side));
	};
	std::array<ContactFrame, 100> frames{};
	for (size_t frame = 0; frame < frames.size(); ++frame)
	{
		const bool leftGround = frame >= 6 && frame <= 82;
		const float leftHeight = frame == 26 ? -.003f : (leftGround ? .008f : .11f);
		frames[frame][0] = sample(0, .006f * std::sin(static_cast<float>(frame) * .19f), leftHeight);
		const bool rightGround = (frame >= 9 && frame <= 31) || (frame >= 44 && frame <= 85);
		const auto rightSlideFrame = std::clamp(static_cast<int>(frame) - 45, 0, 30);
		frames[frame][1] = sample(1, .3f + .014f * static_cast<float>(rightSlideFrame),
			rightGround ? .005f : .15f);
	}
	const auto plan = BuildContactPlan(frames, rate, calibration.planeNormal);
	Check(!plan.supports[0].empty() && !plan.supports[1].empty(), "both feet get independently timed supports");
	Check(at(plan, 1, 20).supportWeight > .95f && !at(plan, 1, 20).sliding,
		"a close and stationary foot is eligible for a lock");
	Check(at(plan, 0, 26).floorWeight > .95f && at(plan, 1, 26).floorWeight == 0.f,
		"floor correction is eligible only for the foot with a credible penetration");
	Check(std::abs(at(plan, 0, 26).floorLiftM - .003f) < 1e-6f &&
		at(plan, 0, 25).floorLiftM == 0.f && at(plan, 0, 27).floorLiftM == 0.f,
		"an isolated shallow penetration retains its correction without raising adjacent sample poses");
	Check(at(plan, 0, 59).supportWeight > .95f && !at(plan, 0, 59).sliding,
		"the opposite foot can be supported during a slide");
	Check(at(plan, 1, 59).sliding && at(plan, 1, 59).supportWeight == 0.f &&
		at(plan, 1, 59).floorWeight == 0.f, "a coherent low glide is authored motion");
	Check(at(plan, 1, 39).supportWeight == 0.f && !at(plan, 1, 39).sliding,
		"the airborne foot is released");
	Check(at(plan, 0, 95).floorWeight == 0.f && at(plan, 0, 95).supportWeight == 0.f,
		"floor and support envelopes finish before sustained airborne travel");

	if (!plan.supports[1].empty())
	{
		const auto& span = plan.supports[1].front();
		const auto landing = EvaluateContacts(plan, 1, span.beginSeconds + .0005f);
		const auto lift = EvaluateContacts(plan, 1, span.endSeconds - .0005f);
		Check(EvaluateContacts(plan, 1, span.beginSeconds).supportWeight == 0.f &&
			EvaluateContacts(plan, 1, span.endSeconds).supportWeight == 0.f &&
			landing.supportWeight < .00001f && lift.supportWeight < .00001f,
			"contact starts and finishes with flat zero correction slopes");
		const auto first = at(plan, 1, 20);
		const auto atSlide = at(plan, 1, 59);
		const auto again = at(plan, 1, 20);
		Check(atSlide.sliding && first.supportWeight == again.supportWeight &&
			first.pointIndex == again.pointIndex && sole::Same(first.anchor, again.anchor),
			"same-source sampling is repeatable");
	}

	std::array<ContactFrame, 30> roll{};
	for (size_t frame = 0; frame < roll.size(); ++frame)
	{
		auto& contact = roll[frame][0];
		contact = sample(0, .003f * static_cast<float>(frame), .001f);
		contact.points[0].signedDistanceM = contact.points[0].world.y = .063f;
		contact.points[1].signedDistanceM = contact.points[1].world.y = .036f;
		contact.points[2].world.x = 0.f;
	}
	const auto rollPlan = BuildContactPlan(roll, rate, calibration.planeNormal);
	const auto toe = at(rollPlan, 0, 12);
	Check(!toe.sliding && toe.pointIndex == 2 && toe.supportWeight > .95f && toe.anchor.x == 0.f,
		"rolling over a stationary toe preserves the foot orientation and selects the toe anchor");
	Check(rollPlan.supports[1].empty() && !at(rollPlan, 1, 12).sliding,
		"invalid or missing foot samples do not become supports");

	std::array<ContactFrame, 72> slowGlide{};
	for (size_t frame = 0; frame < slowGlide.size(); ++frame)
	{
		const int glideFrame = std::clamp(static_cast<int>(frame) - 31, 0, 24);
		slowGlide[frame][0] = sample(0, .0065f * static_cast<float>(glideFrame), .006f);
	}
	const auto slowGlidePlan = BuildContactPlan(slowGlide, rate, calibration.planeNormal);
	Check(at(slowGlidePlan, 0, 24).supportWeight > .5f && at(slowGlidePlan, 0, 39).sliding &&
		at(slowGlidePlan, 0, 39).supportWeight == 0.f,
		"a sustained slow glide releases the earlier stance");

	std::array<ContactFrame, 68> delayedGlide{};
	for (size_t frame = 0; frame < delayedGlide.size(); ++frame)
	{
		const int leadIn = std::clamp(static_cast<int>(frame) - 30, 0, 10);
		const int fast = std::clamp(static_cast<int>(frame) - 40, 0, 13);
		delayedGlide[frame][1] = sample(1,
			.0006f * static_cast<float>(leadIn) + .029f * static_cast<float>(fast), .008f);
	}
	const auto delayedGlidePlan = BuildContactPlan(delayedGlide, rate, calibration.planeNormal);
	Check(at(delayedGlidePlan, 1, 20).supportWeight > .5f && at(delayedGlidePlan, 1, 32).sliding &&
		at(delayedGlidePlan, 1, 32).supportWeight == 0.f && at(delayedGlidePlan, 1, 47).sliding,
		"anticipatory release preserves the low gliding lead-in before the visible acceleration");

	auto deepLead = delayedGlide;
	for (size_t frame = 21; frame <= 54; ++frame)
		deepLead[frame][1] = sample(1, deepLead[frame][1].ankle.x, -.025f);
	const auto deepLeadPlan = BuildContactPlan(deepLead, rate, calibration.planeNormal);
	const auto lead = at(deepLeadPlan, 1, 32.f);
	Check(lead.sliding && lead.liftBeforeSlide && lead.supportWeight == 0.f && lead.floorLiftM >= .004f,
		"deep, slow glide preparation permits a small vertical correction with tangential support released");
	const auto glide = at(deepLeadPlan, 1, 37.f);
	const auto tail = at(deepLeadPlan, 1, 54.5f);
	Check(glide.sliding && !glide.liftBeforeSlide && glide.supportWeight == 0.f &&
		glide.floorWeight == 0.f && glide.floorLiftM == 0.f && tail.sliding && !tail.liftBeforeSlide &&
		tail.supportWeight == 0.f && tail.floorWeight == 0.f && tail.floorLiftM == 0.f,
		"the detected glide, including its slow tail, has zero correction despite penetration");
	const auto& originalLeadLift = deepLeadPlan.floorLiftWithoutLead[1];
	Check(originalLeadLift.has_value(), "the glide lead can be compared to the original floor envelope");
	if (originalLeadLift)
	{
		float peakAddedLift = 0.f;
		float peakStep = 0.f;
		for (int tick = 1; tick < static_cast<int>(deepLead.size()) * 8; ++tick)
		{
			const float frame = static_cast<float>(tick) / 8.f;
			const float correction = at(deepLeadPlan, 1, frame).floorLiftM;
			peakAddedLift = (std::max)(peakAddedLift, correction -
				contact_detail::SampleFloorLift(*originalLeadLift, frame));
			if (tick % 8 == 0)
				peakStep = (std::max)(peakStep, std::abs(correction - at(deepLeadPlan, 1, frame - 1.f).floorLiftM));
		}
		Check(peakAddedLift <= .006001f && peakStep <= .14f / rate + 1e-6f,
			"glide lead stays within the increment cap at fractional seeks and the source-frame slew limit");
	}
	const auto repeatedLead = at(deepLeadPlan, 1, 32.f);
	Check(repeatedLead.floorLiftM == lead.floorLiftM && repeatedLead.floorWeight == lead.floorWeight &&
		repeatedLead.supportWeight == lead.supportWeight && repeatedLead.liftBeforeSlide == lead.liftBeforeSlide,
		"seeking from a glide back into its lead repeats the planned correction");

	std::array<ContactFrame, 32> deepLanding{};
	for (size_t frame = 0; frame < deepLanding.size(); ++frame)
	{
		const float depth = frame >= 10 && frame <= 21 ? -.040f : .002f;
		deepLanding[frame][0] = sample(0, 0, depth);
	}
	const auto deepPlan = BuildContactPlan(deepLanding, rate, calibration.planeNormal);
	float maximumStep = 0.f;
	for (int frame = 1; frame < static_cast<int>(deepLanding.size()); ++frame)
		maximumStep = (std::max)(maximumStep, std::abs(
			at(deepPlan, 0, static_cast<float>(frame)).floorLiftM -
			at(deepPlan, 0, static_cast<float>(frame - 1)).floorLiftM));
	Check(at(deepPlan, 0, 15).floorLiftM > .025f && maximumStep <= .14f / rate + 1e-6f &&
		at(deepPlan, 0, 9).floorLiftM == 0.f && at(deepPlan, 0, 22).floorLiftM == 0.f,
		"deep floor correction has a bounded rise and release without spreading lift to clear samples");
	const auto beforeRelease = at(deepPlan, 0, 21.999f).floorLiftM;
	const auto atRelease = at(deepPlan, 0, 22.f).floorLiftM;
	const auto afterRelease = at(deepPlan, 0, 22.001f).floorLiftM;
	Check(beforeRelease >= 0.f && beforeRelease < .0000001f && atRelease == 0.f && afterRelease == 0.f,
		"fractional-frame floor release reaches zero continuously with a flat slope");


	std::array<ContactFrame, 24> toeEdgeContact{};
	for (auto& frame : toeEdgeContact)
	{
		frame[0] = sample(0, 0.f, .052f);
		frame[0].floorMinimumDistanceM = -.018f;
	}
	const auto toeFloorPlan = BuildContactPlan(toeEdgeContact, rate, calibration.planeNormal);
	const auto toeFloor = at(toeFloorPlan, 0, 12);
	Check(toeFloorPlan.supports[0].empty() && toeFloor.supportWeight == 0.f &&
		std::abs(toeFloor.floorLiftM - .018f) < 1e-6f,
		"the shoe edge can receive vertical relief without becoming a horizontal anchor");

	auto movingToeEdge = toeEdgeContact;
	for (size_t frame = 0; frame < movingToeEdge.size(); ++frame)
	{
		movingToeEdge[frame][0] = sample(0, .020f * static_cast<float>(frame), .052f);
		movingToeEdge[frame][0].floorMinimumDistanceM = -.018f;
	}
	const auto movingToeFloor = BuildContactPlan(movingToeEdge, rate, calibration.planeNormal);
	Check(movingToeFloor.supports[0].empty() && movingToeFloor.floor[0].empty() &&
		at(movingToeFloor, 0, 12).floorLiftM == 0.f,
		"rapid envelope-only contact does not lift a translating shoe");

	std::array<ContactFrame, 30> hovering{};
	for (size_t frame = 0; frame < hovering.size(); ++frame)
		hovering[frame][0] = sample(0, .001f * static_cast<float>(frame), .060f);
	const auto hoveringPlan = BuildContactPlan(hovering, rate, calibration.planeNormal);
	Check(hoveringPlan.supports[0].empty() && hoveringPlan.floor[0].empty() && hoveringPlan.slides[0].empty(),
		"a slow foot above the contact band is not planted");
	Check(BuildContactPlan(frames, 0.f, calibration.planeNormal).supports[0].empty() &&
		BuildContactPlan(frames, rate, {0, 2, 0}).supports[0].empty(),
		"invalid sample rate and plane do not yield a contact plan");
	Check(EvaluateContacts(plan, 0, std::numeric_limits<float>::quiet_NaN()).supportWeight == 0.f &&
		EvaluateContacts(plan, -1, .50f).supportWeight == 0.f, "invalid lookup inputs stay released");
}
