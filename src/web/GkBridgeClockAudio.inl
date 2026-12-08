// Included inside Bridge.
		CmdResult ClockSetRunMode(const jsonlite::Value& params)
		{
			bool setAuto = false;
			uint32_t rawMode = GAKUMOTION_RUN_REALTIME;
			if (const auto* rm = params.Find("runMode"))
			{
				if (rm->IsString())
				{
					if (rm->stringValue == "auto") setAuto = true;
					else if (rm->stringValue == "recording") rawMode = GAKUMOTION_RUN_RECORDING;
					else if (rm->stringValue == "realtime") rawMode = GAKUMOTION_RUN_REALTIME;
					else return CmdResult::Err("invalid_params", "runMode must be auto, realtime or recording");
				}
				else if (rm->IsNumber())
				{
					const int v = rm->AsInt(-1);
					if (v != 0 && v != 1) return CmdResult::Err("invalid_params", "runMode must be 0 or 1");
					rawMode = static_cast<uint32_t>(v);
				}
				else return CmdResult::Err("invalid_params", "runMode must be auto, realtime or recording");
			}
			else return CmdResult::Err("invalid_params", "runMode is required");

			const GakuStatus st = setAuto ? core_.SetClockAutoMode(true) : core_.SetClockRunMode(rawMode);
			if (st != GAKU_OK)
				return CmdResult::Err("failed", "Failed to update run mode");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			return CmdResult::Ok(ClockJsonLocked());
		}

		CmdResult ClockConfigure(const jsonlite::Value& params)
		{
			GakuMotionClockSnapshotV1 cur{};
			core_.ReadClockSnapshot(&cur);
			uint32_t source = cur.configuredSource;
			uint32_t fpsNum = cur.fpsNumerator > 0 ? cur.fpsNumerator : 60u;
			uint32_t fpsDen = cur.fpsDenominator > 0 ? cur.fpsDenominator : 1u;

			if (const auto* a = params.Find("auto"))
			{
				if (!a->IsBool())
					return CmdResult::Err("invalid_params", "auto must be boolean");
				if (a->boolValue)
				{
					if (core_.SetClockAutoMode(true) != GAKU_OK)
						return CmdResult::Err("failed", "Failed to enable auto clock");
					std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
					return CmdResult::Ok(ClockJsonLocked());
				}
			}

			if (const auto* s = params.Find("source"))
			{
				if (s->IsString())
				{
					if (s->stringValue == "audio") source = GAKUMOTION_CLOCK_AUDIO;
					else if (s->stringValue == "engine_delta") source = GAKUMOTION_CLOCK_ENGINE_DELTA;
					else if (s->stringValue == "fixed_step") source = GAKUMOTION_CLOCK_FIXED_STEP;
					else if (s->stringValue == "external") source = GAKUMOTION_CLOCK_EXTERNAL;
					else return CmdResult::Err("invalid_params", "unknown clock source");
				}
				else if (s->IsNumber())
				{
					const int v = s->AsInt(-1);
					if (v < 0 || v > 3) return CmdResult::Err("invalid_params", "clock source out of range");
					source = static_cast<uint32_t>(v);
				}
				else return CmdResult::Err("invalid_params", "source must be string or number");
			}
			int64_t num = 0, den = 0;
			if (params.Find("fpsNumerator"))
			{
				if (!IntParam(params, "fpsNumerator", num) || num < 1 || num > 1000)
					return CmdResult::Err("invalid_params", "fpsNumerator must be in 1..1000");
				fpsNum = static_cast<uint32_t>(num);
			}
			if (params.Find("fpsDenominator"))
			{
				if (!IntParam(params, "fpsDenominator", den) || den < 1 || den > 100)
					return CmdResult::Err("invalid_params", "fpsDenominator must be in 1..100");
				fpsDen = static_cast<uint32_t>(den);
			}

			if (core_.ConfigureClock(source, fpsNum, fpsDen) != GAKU_OK)
				return CmdResult::Err("failed", "Failed to configure clock");
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			return CmdResult::Ok(ClockJsonLocked());
		}

		std::string ClockJsonLocked(std::string* outMeta = nullptr) const
		{
			GakuMotionClockSnapshotV1 snap{};
			core_.ReadClockSnapshot(&snap, false);
			const char* rm = snap.runMode == GAKUMOTION_RUN_RECORDING ? "recording" : "realtime";
			auto srcName = [](uint32_t s) -> const char*
			{
				switch (s)
				{
				case GAKUMOTION_CLOCK_ENGINE_DELTA: return "engine_delta";
				case GAKUMOTION_CLOCK_FIXED_STEP: return "fixed_step";
				case GAKUMOTION_CLOCK_EXTERNAL: return "external";
				default: return "audio";
				}
			};
			std::string meta = "{\"autoMode\":" + JBool(core_.clockPreference.autoMode) +
				",\"runMode\":" + JString(rm) +
				",\"configuredSource\":" + JString(srcName(snap.configuredSource)) +
				",\"effectiveSource\":" + JString(srcName(snap.effectiveSource)) +
				",\"fpsNumerator\":" + JNum(snap.fpsNumerator) +
				",\"fpsDenominator\":" + JNum(snap.fpsDenominator) +
				",\"waitingForRenderComplete\":" + JBool(snap.waitingForRenderComplete != 0) +
				",\"leaseId\":" + JNum(static_cast<double>(snap.leaseId)) +
				",\"leaseOwner\":" + JString(snap.leaseOwner);
			if (outMeta) *outMeta = meta;
			return meta + ",\"evaluatedFrameSerial\":" + JNum(static_cast<double>(snap.evaluatedFrameSerial)) + "}";
		}

		static std::string BuildAudioEffectJsonFromState(const AudioEffectState& state)
		{
			const std::string& activeId = state.activeId.empty() ? std::string("flat") : state.activeId;
			std::string list = "[";
			if (state.presets.empty())
			{
				list += "{\"id\":\"flat\",\"name\":" + JString("原声") +
					",\"category\":\"flat\",\"description\":" + JString("直通输出") + "}";
			}
			else
			{
				for (size_t i = 0; i < state.presets.size(); ++i)
				{
					if (i) list += ",";
					const auto& p = state.presets[i];
					list += "{\"id\":" + JString(p.id) +
						",\"name\":" + JString(p.name) +
						",\"category\":" + JString(p.category) +
						",\"description\":" + JString(p.description) + "}";
				}
			}
			list += "]";
			return "{\"available\":" + JBool(state.available) +
				",\"activeId\":" + JString(activeId) +
				",\"presets\":" + list + "}";
		}

		std::string BuildAudioEffectJson() const
		{
			AudioEffectState st;
			if (hooks_.getAudioEffectsState) st = hooks_.getAudioEffectsState();
			return BuildAudioEffectJsonFromState(st);
		}

		std::string CachedAudioEffectJson(bool refresh = false)
		{
			if (refresh || !cachedAudioEffectJson_) cachedAudioEffectJson_ = BuildAudioEffectJson();
			return *cachedAudioEffectJson_;
		}

		CmdResult AudioEffectSet(const jsonlite::Value& params)
		{
			std::string preset, error;
			if (!StringParam(params, "presetId", preset) || preset.empty() || preset.size() > 128)
				return CmdResult::Err("invalid_params", "Invalid audio preset");
			if (!hooks_.setAudioEffectPreset)
				return CmdResult::Err("not_ready", "Audio preset is unavailable");
			if (!hooks_.setAudioEffectPreset(preset, error))
				return CmdResult::Err("failed", error);
			lastAudioEffectRead_ = {};
			return CmdResult::Ok(CachedAudioEffectJson(true));
		}
