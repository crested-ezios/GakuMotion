#pragma once

#include "GkFootGrounding.hpp"

static void TestFootGrounding()
{
	using namespace GakuMotion;
	using namespace foot_grounding;
	BeginTest("foot grounding analytic solver");
	const auto makeBind = [](int side, float scale, float shortened)
	{
		LegPose pose;
		Vector3 forward = sole::BootProxyCenter(side, 2) - sole::BootProxyCenter(side, 0);
		Vector3 lateral;
		Normalize(forward);
		sole_pitch::LocalPitchAxis(side, lateral);
		const Vector3 normal = Cross(lateral, forward);
		pose.foot = pose.toes = Swing(normal, Up, forward);
		const Vector3 worldForward = pose.foot.Rotate(forward);
		pose.ankle = {side ? .10f : -.10f, .092f * scale, 0};
		pose.toe = pose.ankle + Scale(worldForward, .103f * scale) - Scale(Up, .065f * scale);
		const float upper = .412f * scale;
		const float lower = .387f * scale - shortened;
		const float bend = .11f * scale;
		pose.knee = pose.ankle + Scale(worldForward, bend) + Scale(Up, std::sqrt(lower * lower - bend * bend));
		pose.hip = pose.ankle + Scale(Up, pose.knee.y - pose.ankle.y + std::sqrt(upper * upper - bend * bend));
		pose.valid = pose.toeKeyed = true;
		return pose;
	};
	const auto translate = [](LegPose pose, float y)
	{
		pose.hip.y += y;
		pose.knee.y += y;
		pose.ankle.y += y;
		pose.toe.y += y;
		return pose;
	};
	const auto pitch = [](LegPose pose, const Geometry& g, float degrees)
	{
		const auto delta = sole_pitch::Delta(Cross(pose.foot.Rotate(g.footForward), Up), degrees);
		pose.foot = (delta * pose.foot).Normalized();
		pose.toes = (delta * pose.toes).Normalized();
		pose.toe = pose.ankle + delta.Rotate(pose.toe - pose.ankle);
		return pose;
	};

	for (const float scale : {.957f, 1.115f})
	{
		const std::array bind{makeBind(0, scale, 0.f), makeBind(1, scale, .0079f)};
		const std::array g{BindGeometry(bind[0], {}, 0), BindGeometry(bind[1], {}, 1)};
		Check(g[0].valid && g[1].valid, "scaled geometry is accepted");
		Check(std::fabs(g[0].lower - g[1].lower - .0079f) < .00001f, "actual shorter shin is used");
		Settings settings;
		State state;
		std::array pose{translate(pitch(bind[0], g[0], 4.f), .012f), translate(bind[1], .018f)};
		const auto plant = Solve(g, pose, 0, 0, true, settings, state);
		for (size_t side = 0; side < g.size(); ++side)
		{
			const auto& foot = plant.feet[side];
			const auto& output = plant.legs[side].pose;
			Check(foot.weight == 1.f && foot.after.Minimum() >= 0.f && foot.after.Maximum() < .002f,
				"stable contact is flat within 2 mm");
			const auto knee = output.hip + (output.thigh * pose[side].thigh.Inverse()).Rotate(pose[side].knee - pose[side].hip);
			const auto ankle = knee + (output.shin * pose[side].shin.Inverse()).Rotate(pose[side].ankle - pose[side].knee);
			Check(Length(ankle - output.ankle) < .00001f, "solved rotations reproduce the target via FK");
		}

		pose = {translate(bind[0], .18f), translate(bind[1], .15f)};
		const auto air = Solve(g, pose, 0, 1.f / 60, false, settings, state);
		Check(air.hipsDelta == 0 && air.feet[0].weight == 0 && air.feet[1].weight == 0 &&
			!air.legs[0].write && !air.legs[1].write, "airborne pose has no writes");

		pose[0] = translate(pitch(bind[0], g[0], 60.f), -.025f);
		const auto penetration = Solve(g, pose, 0, 2.f / 60, false, settings, state);
		Check(penetration.feet[0].weight == 0 && penetration.feet[0].before.Minimum() < -.01f &&
			penetration.feet[0].after.Minimum() >= -1e-6f, "penetration cleared at zero contact weight");
		Check(std::fabs(Quaternion::Dot(penetration.legs[0].pose.foot, pose[0].foot)) > .99999f,
			"penetration-only solve preserves the authored foot angle");

		pose = {translate(bind[0], .018f), translate(bind[1], .018f)};
		const auto landing = Solve(g, pose, 0, 3.f / 60, false, settings, state);
		const auto blending = Solve(g, pose, 0, 4.f / 60, false, settings, state);
		Check(landing.feet[0].weight == 0 && blending.feet[0].weight > 0 && blending.feet[0].weight < 1,
			"velocity gate and timed contact blend");
		const auto paused = Solve(g, pose, 0, 4.f / 60, false, settings, state);
		Check(paused.feet[0].weight == blending.feet[0].weight, "repeated clip sample advances no filter");

		for (size_t side = 0; side < g.size(); ++side)
		{
			pose[side].knee = pose[side].ankle + Scale(Up, g[side].lower);
			pose[side].hip = pose[side].knee + Scale(Up, g[side].upper);
		}
		settings.maxHipsDropM = .01f;
		const auto clamp = Solve(g, pose, 0, 1, true, settings, state);
		Check(clamp.feet[0].reachClamped && clamp.feet[1].reachClamped && std::fabs(clamp.hipsDelta + .01f) < 1e-6f,
			"full extension is clamped at the permitted hips drop");
		settings.maxHipsDropM = .08f;
		const auto reach = Solve(g, pose, 0, 1, true, settings, state);
		Check(std::fabs(reach.hipsDelta + .018f) < .0003f && reach.feet[0].after.Maximum() < .002f,
			"minimum sufficient hips drop reaches the plane");
		std::printf("  k=%.3f pen %.3f -> %.3f mm; planted L %.3f/%.3f R %.3f/%.3f mm; "
			"air weights %.2f/%.2f, writes %d/%d; clamp %d/%d, drop %.3f mm; full contact drop %.3f mm\n",
			scale, 1000 * penetration.feet[0].before.Minimum(), 1000 * penetration.feet[0].after.Minimum(),
			1000 * plant.feet[0].after.heel, 1000 * plant.feet[0].after.toe,
			1000 * plant.feet[1].after.heel, 1000 * plant.feet[1].after.toe,
			air.feet[0].weight, air.feet[1].weight, int(air.legs[0].write), int(air.legs[1].write),
			int(clamp.feet[0].reachClamped), int(clamp.feet[1].reachClamped), -1000 * clamp.hipsDelta,
			-1000 * reach.hipsDelta);
	}
}
