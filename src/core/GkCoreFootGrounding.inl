namespace GakuMotion
{
	inline void Core::LoadFootGroundingSettings()
	{
		footGroundingSettings = {};
		footGroundingNotice.clear();
		const auto path = configRoot + "/foot_grounding.json";
		std::error_code ec;
		if (!std::filesystem::exists(MotionPathFromUtf8(path), ec) && !ec) return;
		jsonlite::Value root;
		std::string error;
		foot_grounding::Settings next;
		const auto boolean = [&](const char* key, bool& field)
		{
			const auto* v = root.Find(key);
			if (!v) return true;
			if (!v->IsBool()) return false;
			field = v->boolValue;
			return true;
		};
		const auto number = [&](const char* key, float& field)
		{
			const auto* v = root.Find(key);
			if (!v) return true;
			if (!v->IsNumber()) return false;
			field = static_cast<float>(v->numberValue);
			return true;
		};
		if (!jsonlite::ParseFile(path, root, error) || root.IntPath("version", 0) != 1 ||
			!boolean("enabled", next.enabled) || !boolean("diagnostics", next.diagnostics) ||
			!number("contact_height_m", next.contactHeightM) || !number("blend_seconds", next.blendSeconds) ||
			!number("max_hips_drop_m", next.maxHipsDropM) || !number("max_sole_angle_deg", next.maxSoleAngleDeg) ||
			!next.IsValid())
		{
			footGroundingNotice = "无法载入接地设置，已使用默认值";
			LogWarn("[GakuMotion][FootGrounding] Invalid foot_grounding.json; using defaults");
			return;
		}
		footGroundingSettings = next;
	}

	inline bool Core::SetFootGroundingSettings(const foot_grounding::Settings& next)
	{
		if (configRoot.empty() || !next.IsValid()) return false;
		const auto destination = MotionPathFromUtf8(configRoot + "/foot_grounding.json");
		const auto temporary = MotionPathFromUtf8(configRoot + "/foot_grounding.json.tmp");
		std::error_code ec;
		std::filesystem::create_directories(destination.parent_path(), ec);
		if (!ec)
		{
			std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
			out << "{\n  \"version\": 1,\n  \"enabled\": " << (next.enabled ? "true" : "false")
				<< ",\n  \"diagnostics\": " << (next.diagnostics ? "true" : "false")
				<< ",\n  \"contact_height_m\": " << jsonlite::FormatNumber(next.contactHeightM, 8)
				<< ",\n  \"blend_seconds\": " << jsonlite::FormatNumber(next.blendSeconds, 8)
				<< ",\n  \"max_hips_drop_m\": " << jsonlite::FormatNumber(next.maxHipsDropM, 8)
				<< ",\n  \"max_sole_angle_deg\": " << jsonlite::FormatNumber(next.maxSoleAngleDeg, 8) << "\n}\n";
			out.close();
			if (out) std::filesystem::rename(temporary, destination, ec);
			else ec = std::make_error_code(std::errc::io_error);
		}
		if (ec)
		{
			std::error_code ignored;
			std::filesystem::remove(temporary, ignored);
			footGroundingNotice = "接地设置保存失败";
			LogWarn("[GakuMotion][FootGrounding] Could not save foot_grounding.json: " + ec.message());
			return false;
		}
		footGroundingNotice.clear();
		footGroundingSettings = next;
		return true;
	}

	inline std::string Core::ReadFootGroundingStatusJson()
	{
		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		std::string result = std::string("{\"enabled\":") + (footGroundingSettings.enabled ? "true" : "false") +
			",\"diagnostics\":" + (footGroundingSettings.diagnostics ? "true" : "false") + ",\"actors\":[";
		bool first = true;
		const auto number = [](float value) { return jsonlite::FormatNumber(value, 8); };
		const auto add = [&](const MotionPlayer* track, const SceneActorEntry* entry, int slot)
		{
			if (!track || track->state == PlaybackState::Stopped) return;
			const auto& binding = track->controller.currentBinding;
			const auto& grounding = binding.footGrounding;
			const auto& sample = grounding.sample;
			if (!binding.actor || !sample.sampled || !(grounding.appliedSettings == footGroundingSettings) ||
				(entry && binding.actor != entry->actor)) return;
			if (!first) result += ',';
			first = false;
			result += "{\"actorToken\":" + std::to_string(entry ? entry->token : 0) +
				",\"character\":\"" + jsonlite::EscapeString(entry ? entry->character : "") +
				"\",\"slotIndex\":" + std::to_string(slot) + ",\"clipTimeSeconds\":" + number(sample.time) +
				",\"floorY\":" + number(sample.floor) + ",\"hipsDeltaM\":" + number(sample.hipsDelta) +
				",\"hipsDropM\":" + number((std::max)(0.f, -sample.hipsDelta)) + ",\"feet\":[";
			for (size_t side = 0; side < sample.feet.size(); ++side)
			{
				if (side) result += ',';
				const auto& foot = sample.feet[side];
				result += side == 0 ? "{\"side\":\"left\"" : "{\"side\":\"right\"";
				if (foot.valid)
					result += ",\"valid\":true,\"contactWeight\":" + number(foot.weight) +
						",\"heelBeforeM\":" + number(foot.before.heel) + ",\"toeBeforeM\":" + number(foot.before.toe) +
						",\"heelAfterM\":" + number(foot.after.heel) + ",\"toeAfterM\":" + number(foot.after.toe) +
						",\"reachClamped\":" + (foot.reachClamped ? "true" : "false");
				else result += ",\"valid\":false";
				result += '}';
			}
			result += "]}";
		};
		if (player.state != PlaybackState::Stopped && InjectionAllowed())
		{
			add(&player, sceneActorRegistry.Find(player.controller.targetActor), 0);
			const auto& followers = ensemble.Followers();
			for (size_t i = 0; i < followers.size(); ++i)
			{
				const auto& follower = followers[i];
				if (!follower.active || !follower.player) continue;
				const auto* entry = sceneActorRegistry.Find(sceneActorRegistry.Resolve(follower.actorToken, sceneActorRegistry.Epoch()));
				if (entry) add(follower.player.get(), entry, static_cast<int>(i + 1));
			}
		}
		return result + "]}";
	}
}
