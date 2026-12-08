#pragma once

#include "GkExperimentalSolePitch.hpp"

namespace GakuMotion::foot_grounding
{
	struct Settings
	{
		bool enabled{true};
		bool diagnostics{false};
		float contactHeightM{.035f};
		float blendSeconds{.10f};
		float maxHipsDropM{.08f};
		float maxSoleAngleDeg{35.f};

		bool operator==(const Settings&) const = default;
		bool IsValid() const
		{
			return contactHeightM >= .005f && contactHeightM <= .15f &&
				blendSeconds >= 0.f && blendSeconds <= 1.f &&
				maxHipsDropM >= 0.f && maxHipsDropM <= .30f &&
				maxSoleAngleDeg >= 0.f && maxSoleAngleDeg <= 90.f;
		}
	};

	using sole::Dot;
	using sole::Scale;
	using sole_pitch::Cross;
	using sole_pitch::Normalize;
	inline const Vector3 Up{0, 1, 0};
	inline constexpr float Clearance = .0001f;
	inline float Length(const Vector3& v) { return std::sqrt(Dot(v, v)); }

	struct Geometry
	{
		bool valid{};
		float upper{}, lower{};
		Vector3 footUp, toeUp, toePoint, footForward;
		std::array<std::array<Vector3, 4>, 2> footPatches{};
	};

	struct LegPose
	{
		Vector3 hip, knee, ankle, toe;
		Quaternion thigh, shin, foot, toes;
		bool valid{}, toeKeyed{};
	};

	// The existing boot profile supplies the footprint. Rebuild the vertical
	// coordinates on this actor's bind plane and scale the footprint by the
	// actor's ankle-to-ToeBase span. All offsets are rotation-only world metres.
	inline Geometry BindGeometry(const LegPose& bind, const Vector3& origin, int side)
	{
		Geometry g;
		if (!bind.valid) return g;
		g.upper = Length(bind.knee - bind.hip);
		g.lower = Length(bind.ankle - bind.knee);
		const Vector3 ankleToToe = bind.toe - bind.ankle;
		const Vector3 proxyToe = sole::BootProxyCenter(side, 2);
		Vector3 proxyForward = proxyToe - sole::BootProxyCenter(side, 0);
		Vector3 proxyLateral;
		if (!sole_pitch::LocalPitchAxis(side, proxyLateral) || !Normalize(proxyForward)) return {};
		Vector3 proxyUp = Cross(proxyLateral, proxyForward);
		if (!Normalize(proxyUp)) return {};
		const Vector3 proxyFore = sole::BootProxyCenter(side, 1);
		const float proxyDepth = -Dot(proxyUp, proxyFore);
		const float proxySpan = Dot(proxyForward, proxyFore);
		if (!(g.upper > .02f && g.lower > .02f && proxyDepth > .01f && proxySpan > .01f)) return {};

		// Some controller pivots sit near Hips, and a preserved Animator can
		// still have a posed foot at bind. In either case use the scaled profile
		// for the floor depth and normal when the layout-plane sample is implausible.
		Vector3 up = Up;
		float ankleHeight = bind.ankle.y - origin.y;
		float toeHeight = bind.toe.y - origin.y;
		const float span = Length(ankleToToe - Scale(Up, ankleToToe.y));
		float scale = span / proxySpan;
		if (!(scale > .25f && scale < 3.f && ankleHeight >= .45f * scale * proxyDepth &&
			ankleHeight <= 1.65f * scale * proxyDepth && toeHeight >= -.015f &&
			toeHeight <= ankleHeight * 1.2f && Dot(Up, bind.foot.Rotate(proxyUp)) > .7f))
		{
			up = bind.foot.Rotate(proxyUp);
			const float toeDifference = Dot(up, ankleToToe);
			scale = Length(ankleToToe - Scale(up, toeDifference)) / proxySpan;
			if (!(scale > .25f && scale < 3.f)) return {};
			ankleHeight = scale * proxyDepth;
			toeHeight = ankleHeight + toeDifference;
		}
		Vector3 forward = ankleToToe - Scale(up, Dot(up, ankleToToe));
		if (!Normalize(forward)) return {};
		const auto footInverse = bind.foot.Inverse();
		g.footUp = footInverse.Rotate(up);
		g.footForward = footInverse.Rotate(forward);
		g.toeUp = bind.toes.Inverse().Rotate(up);
		g.toePoint = bind.toes.Inverse().Rotate(Scale(up, -toeHeight) +
			Scale(forward, scale * Dot(proxyForward, proxyToe - proxyFore)));

		const Vector3 lateral = Cross(forward, up);
		const Vector3 profileLateral = Cross(proxyForward, proxyUp);
		for (int patch = 0; patch < 2; ++patch)
			for (int corner = 0; corner < 4; ++corner)
			{
				const auto point = sole::BootProxyCorner(side, patch, corner);
				g.footPatches[patch][corner] = footInverse.Rotate(
					Scale(forward, scale * Dot(proxyForward, point)) +
					Scale(lateral, scale * Dot(profileLateral, point)) - Scale(up, ankleHeight));
			}
		g.valid = true;
		return g;
	}

	struct Heights
	{
		float heel{}, toe{};
		float Minimum() const { return (std::min)(heel, toe); }
		float Maximum() const { return (std::max)(heel, toe); }
	};

	inline Heights Measure(const Geometry& g, const LegPose& pose, float floor)
	{
		Heights heights{std::numeric_limits<float>::infinity(),
			(pose.toe + pose.toes.Rotate(g.toePoint)).y - floor};
		for (int patch = 0; patch < 2; ++patch)
			for (const auto& point : g.footPatches[patch])
			{
				auto& height = patch == 0 ? heights.heel : heights.toe;
				height = (std::min)(height, (pose.ankle + pose.foot.Rotate(point)).y - floor);
			}
		return heights;
	}

	struct Contact
	{
		Heights previous;
		float weight{};
		bool planted{};
	};

	inline float Smooth(float current, float target, float dt, float blend)
	{
		if (blend <= 0.f) return target;
		const float value = current + (target - current) * -std::expm1(-3.f * dt / blend);
		return std::fabs(target - value) < .005f ? target : value;
	}

	inline void DetectContact(Contact& state, Heights h, float dt, bool reset, const Settings& s)
	{
		if (!reset && dt <= 0.f) return;
		if (reset) state = {};
		const float spread = h.Maximum() - h.Minimum();
		const float band = s.contactHeightM;
		const float heelSpeed = reset ? 0.f : (h.heel - state.previous.heel) / dt;
		const float toeSpeed = reset ? 0.f : (h.toe - state.previous.toe) / dt;
		const float velocity = (std::max)(std::fabs(heelSpeed), std::fabs(toeSpeed));
		state.previous = h;
		const bool takingOff = h.Minimum() > 0.f && (std::min)(heelSpeed, toeSpeed) > .55f;
		const bool airborne = h.Minimum() > band || takingOff || spread > (std::max)(.065f, 2.f * band);
		state.planted = !airborne &&
			h.Maximum() <= band * (state.planted ? 1.f : .65f) &&
			spread <= (std::max)(.038f, band * (state.planted ? 1.5f : 1.f)) &&
			velocity <= (state.planted ? .55f : .25f);
		const float target = state.planted ? 1.f : 0.f;
		state.weight = reset || airborne ? target : Smooth(state.weight, target, dt, s.blendSeconds);
	}

	inline Quaternion Swing(Vector3 from, Vector3 to, Vector3 fallback, float limit = 180.f, float weight = 1.f)
	{
		if (!Normalize(from) || !Normalize(to)) return Quaternion::Identity();
		Vector3 axis = Cross(from, to);
		const float sine = Length(axis);
		const float cosine = std::clamp(Dot(from, to), -1.f, 1.f);
		if (!Normalize(axis))
		{
			if (cosine >= 0.f) return Quaternion::Identity();
			axis = Cross(from, fallback);
			if (!Normalize(axis))
			{
				axis = Cross(from, std::fabs(from.x) < .8f ? Vector3{1, 0, 0} : Up);
				Normalize(axis);
			}
		}
		const float degrees = std::atan2(sine, cosine) * (180.f / 3.14159265358979323846f);
		return sole_pitch::Delta(axis, (std::min)(degrees, limit) * weight);
	}

	struct FootTarget
	{
		Vector3 ankle;
		Quaternion foot, toes;
		float minimumAnkleY{};
	};

	inline FootTarget MakeTarget(const Geometry& g, const LegPose& pose, Heights before, float weight,
		float floor, const Settings& settings)
	{
		FootTarget target{pose.ankle, pose.foot, pose.toes};
		LegPose oriented = pose;
		if (weight > 0.f)
		{
			const Vector3 forward = pose.foot.Rotate(g.footForward);
			const float angle = settings.maxSoleAngleDeg;
			const auto footDelta = Swing(pose.foot.Rotate(g.footUp), Up, forward, angle, weight);
			oriented.foot = (footDelta * pose.foot).Normalized();
			oriented.toe = pose.ankle + footDelta.Rotate(pose.toe - pose.ankle);
			if (pose.toeKeyed)
			{
				const auto toeDelta = Swing(pose.toes.Rotate(g.toeUp), Up, forward, angle, weight);
				oriented.toes = (toeDelta * pose.toes).Normalized();
			}
			else oriented.toes = (footDelta * pose.toes).Normalized();
		}
		target.foot = oriented.foot;
		target.toes = oriented.toes;
		const float height = Measure(g, oriented, floor).Minimum();
		target.minimumAnkleY = pose.ankle.y - height + Clearance;
		const float desiredHeight = (std::max)(Clearance, before.Minimum() * (1.f - weight));
		target.ankle.y += desiredHeight - height;
		return target;
	}

	inline float Reach(const Geometry& g) { return g.upper + g.lower - .0001f; }

	inline float RequiredDrop(const Geometry& g, const Vector3& hip, const Vector3& target)
	{
		const Vector3 delta = hip - target;
		const float remaining = Reach(g) * Reach(g) - delta.x * delta.x - delta.z * delta.z;
		if (remaining < 0.f) return 0.f; // Lowering Hips cannot fix lateral overreach.
		return (std::max)(0.f, delta.y - std::sqrt(remaining));
	}

	struct LegResult
	{
		bool write{}, reachClamped{};
		LegPose pose;
	};

	inline LegResult SolveLeg(const Geometry& g, const LegPose& base, const FootTarget& target,
		float hipsDelta, float weight)
	{
		LegResult result;
		auto& pose = result.pose;
		pose = base;
		pose.hip.y += hipsDelta;
		pose.knee.y += hipsDelta;
		pose.ankle.y += hipsDelta;
		pose.toe.y += hipsDelta;
		if (weight <= 0.f && pose.ankle.y >= target.minimumAnkleY - Clearance) return result;

		Vector3 delta = target.ankle - pose.hip;
		if (weight <= 0.f)
		{
			delta = pose.ankle - pose.hip;
			delta.y = target.minimumAnkleY - pose.hip.y;
		}
		const float maximum = Reach(g);
		const float minimum = std::fabs(g.upper - g.lower) + .0001f;
		const float distance = Length(delta);
		Vector3 axis = delta;
		if (!Normalize(axis)) axis = Scale(Up, -1.f);
		float reach = std::clamp(distance, minimum, maximum);
		result.reachClamped = reach != distance;
		Vector3 ankle = pose.hip + Scale(axis, reach);
		if (ankle.y < target.minimumAnkleY - .00001f)
		{
			// Intersect the reach shell with the clearance plane. A radial
			// clamp alone can put a low-Hips pose back through the floor.
			const float y = std::clamp(target.minimumAnkleY - pose.hip.y, -maximum, maximum);
			const float nearRadius = std::sqrt((std::max)(0.f, minimum * minimum - y * y));
			const float farRadius = std::sqrt((std::max)(0.f, maximum * maximum - y * y));
			Vector3 horizontal{delta.x, 0, delta.z};
			const float radius = std::clamp(Length(horizontal), nearRadius, farRadius);
			if (!Normalize(horizontal)) horizontal = {1, 0, 0};
			delta = Scale(horizontal, radius) + Scale(Up, y);
			reach = (std::max)(minimum, Length(delta));
			axis = Scale(delta, 1.f / reach);
			ankle = pose.hip + delta;
			result.reachClamped = true;
		}

		Vector3 pole = base.knee - base.hip;
		const Vector3 animatedAxis = base.ankle - base.hip;
		Vector3 animatedDirection = animatedAxis;
		if (Normalize(animatedDirection))
			pole = pole - Scale(animatedDirection, Dot(pole, animatedDirection));
		pole = pole - Scale(axis, Dot(pole, axis));
		if (!Normalize(pole))
		{
			pole = base.foot.Rotate(g.footForward);
			pole = pole - Scale(axis, Dot(pole, axis));
			if (!Normalize(pole))
			{
				pole = Cross(axis, std::fabs(axis.x) < .8f ? Vector3{1, 0, 0} : Up);
				Normalize(pole);
			}
		}
		const float along = (g.upper * g.upper - g.lower * g.lower + reach * reach) / (2.f * reach);
		const float bend = std::sqrt((std::max)(0.f, g.upper * g.upper - along * along));
		const Vector3 knee = pose.hip + Scale(axis, along) + Scale(pole, bend);
		const auto thighDelta = Swing(base.knee - base.hip, knee - pose.hip, pole);
		const auto shinDelta = Swing(thighDelta.Rotate(animatedAxis - (base.knee - base.hip)),
			ankle - knee, pole);
		pose.thigh = (thighDelta * base.thigh).Normalized();
		pose.shin = (shinDelta * thighDelta * base.shin).Normalized();
		pose.knee = knee;
		pose.ankle = ankle;
		pose.toe = ankle + (target.foot * base.foot.Inverse()).Rotate(base.toe - base.ankle);
		pose.foot = target.foot;
		pose.toes = target.toes;
		result.write = true;
		return result;
	}

	struct State
	{
		std::array<Contact, 2> contacts{};
		float drop{}, time{}, floor{};
		bool sampled{};
	};

	struct FootSample
	{
		bool valid{}, reachClamped{};
		float weight{};
		Heights before, after;
	};

	struct Frame
	{
		bool sampled{};
		float time{}, floor{}, hipsDelta{};
		std::array<FootSample, 2> feet{};
		std::array<LegResult, 2> legs{};
	};

	inline Frame Solve(const std::array<Geometry, 2>& geometry, const std::array<LegPose, 2>& pose,
		float floor, float time, bool discontinuity, const Settings& settings, State& state)
	{
		Frame frame;
		frame.sampled = true;
		frame.time = time;
		frame.floor = floor;
		const float dt = time - state.time;
		const bool reset = discontinuity || !state.sampled || dt < 0.f || dt > .25f ||
			std::fabs(floor - state.floor) > .005f;
		state.time = time;
		state.floor = floor;
		state.sampled = true;
		std::array<FootTarget, 2> targets{};
		float requiredDrop = 0.f;
		bool hasContact = false;
		for (size_t side = 0; side < 2; ++side)
		{
			auto& foot = frame.feet[side];
			const auto& leg = pose[side];
			const auto& g = geometry[side];
			foot.valid = g.valid && leg.valid;
			if (!foot.valid)
			{
				state.contacts[side] = {};
				continue;
			}
			foot.before = foot.after = Measure(g, leg, floor);
			if (!settings.enabled) continue;
			auto& contact = state.contacts[side];
			// A lowered knee or a near-horizontal shin can belong to a heel
			// lift or kneel. Clear intersections without flattening that foot.
			if (leg.knee.y - leg.ankle.y <= .2f * g.lower) contact = {foot.before};
			else DetectContact(contact, foot.before, dt, reset, settings);
			foot.weight = contact.weight;
			targets[side] = MakeTarget(g, leg, foot.before, foot.weight, floor, settings);
			if (foot.weight <= 0.f) continue;
			hasContact = true;
			requiredDrop = (std::max)(requiredDrop, RequiredDrop(g, leg.hip, targets[side].ankle));
		}
		if (!settings.enabled) { state = {}; return frame; }

		if (hasContact && frame.feet[0].valid && frame.feet[1].valid)
		{
			const float bounded = (std::min)(requiredDrop, settings.maxHipsDropM);
			state.drop = reset ? bounded : Smooth(state.drop, bounded, dt, settings.blendSeconds);
		}
		else state.drop = 0.f;
		frame.hipsDelta = -state.drop;
		if (frame.feet[0].valid && frame.feet[1].valid)
			for (size_t side = 0; side < 2; ++side)
				frame.hipsDelta = (std::max)(frame.hipsDelta,
					targets[side].minimumAnkleY - pose[side].hip.y - Reach(geometry[side]));
		for (size_t side = 0; side < 2; ++side)
		{
			auto& foot = frame.feet[side];
			if (!foot.valid) continue;
			auto& solved = frame.legs[side];
			solved = SolveLeg(geometry[side], pose[side], targets[side], frame.hipsDelta, foot.weight);
			foot.reachClamped = solved.reachClamped;
			foot.after = Measure(geometry[side], solved.pose, floor);
		}
		return frame;
	}
}
