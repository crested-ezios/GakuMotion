// Included inside Core. The recording ABI and Web panel share a single transport and lease.
		struct RecordingSession
		{
			uint64_t lease{};
			uint64_t generation{};
			uint32_t numerator{}, denominator{};
			std::string owner;
			bool active{}, waiting{}, touched{}, prepared{};
			uint64_t frame{};
			double start{}, duration{};
			float originalTime{};
			PlaybackState originalState{};
		};

		RecordingSession recording;
		uint64_t nextRecordingLease{};
		uint64_t evaluatedRecordingSerial{};

		performance::ClockConfiguration clockPreference;
		bool clockPreferencePending{};
		std::string (*fnActiveAudioEffectId)(){};

		static bool ValidClockRate(uint32_t numerator, uint32_t denominator)
		{
			return numerator && denominator && double(numerator) / denominator >= 1.0 &&
				double(numerator) / denominator <= 240.0;
		}

		void LoadClockSettings()
		{
			if (configRoot.empty()) return;
			const auto path = configRoot + "/clock.json";
			std::error_code ec;
			if (!std::filesystem::exists(MotionPathFromUtf8(path), ec)) return;
			jsonlite::Value root;
			std::string error;
			if (!jsonlite::ParseFile(path, root, error) || !root.IsObject()) return;

			performance::ClockConfiguration next = player.clockConfig;
			const std::string rm = root.StringPath("runMode", "realtime");
			next.runMode = (rm == "recording") ? performance::PlaybackRunMode::ForRecording : performance::PlaybackRunMode::Realtime;
			const std::string src = root.StringPath("source", "audio");
			if (src == "engine_delta") next.source = performance::ClockSource::EngineDelta;
			else if (src == "fixed_step") next.source = performance::ClockSource::FixedStep;
			else if (src == "external") next.source = performance::ClockSource::External;
			else next.source = performance::ClockSource::Audio;

			if (const auto* autoVal = root.Find("auto"); autoVal && autoVal->IsBool())
				next.autoMode = autoVal->boolValue;
			else
				next.autoMode = (next.runMode == performance::PlaybackRunMode::Realtime &&
				                 next.source == performance::ClockSource::Audio);

			if (next.autoMode)
			{
				next.runMode = performance::PlaybackRunMode::Realtime;
				next.source = performance::ClockSource::Audio;
			}

			const int num = root.IntPath("fpsNumerator", static_cast<int>(next.fixedFrameRate.numerator));
			const int den = root.IntPath("fpsDenominator", static_cast<int>(next.fixedFrameRate.denominator));
			if (num > 0 && den > 0 && ValidClockRate(num, den))
				next.fixedFrameRate = { static_cast<uint32_t>(num), static_cast<uint32_t>(den) };

			std::lock_guard<std::recursive_mutex> lock(stateMutex);
			clockPreference = next;
			clockPreferencePending = true;
		}


		GakuStatus StoreClockPreference(const performance::ClockConfiguration& next)
		{
			if (recording.lease || recording.touched) return GAKU_E_CONFLICT;
			if (!configRoot.empty())
			{
				std::ostringstream value;
				value << "{\"auto\":" << (next.autoMode ? "true" : "false")
					<< ",\"runMode\":\"" << performance::RunModeName(next.runMode)
					<< "\",\"source\":\"" << performance::ClockSourceName(next.source)
					<< "\",\"fpsNumerator\":" << next.fixedFrameRate.numerator
					<< ",\"fpsDenominator\":" << next.fixedFrameRate.denominator << "}\n";
				std::string error;
				if (!WriteTrackInfoJsonAtomically(MotionPathFromUtf8(configRoot + "/clock.json"), value.str(), error))
					return GAKU_E_INTERNAL;
			}
			clockPreference = next;
			clockPreferencePending = true;
			return GAKU_OK;
		}

		GakuStatus SetClockAutoMode(bool automatic)
		{
			std::lock_guard lock(stateMutex);
			auto next = clockPreference;
			next.autoMode = automatic;
			if (automatic)
			{
				next.runMode = performance::PlaybackRunMode::Realtime;
				next.source = performance::ClockSource::Audio;
			}
			return StoreClockPreference(next);
		}

		GakuStatus SetClockRunMode(uint32_t mode)
		{
			if (mode > GAKUMOTION_RUN_RECORDING) return GAKU_E_INVALID_ARGUMENT;
			std::lock_guard lock(stateMutex);
			auto next = clockPreference;
			next.autoMode = false;
			next.runMode = static_cast<performance::PlaybackRunMode>(mode);
			return StoreClockPreference(next);
		}

		GakuStatus ConfigureClock(uint32_t source, uint32_t numerator, uint32_t denominator)
		{
			if (source > GAKUMOTION_CLOCK_EXTERNAL || !ValidClockRate(numerator, denominator))
				return GAKU_E_INVALID_ARGUMENT;
			std::lock_guard lock(stateMutex);
			auto next = clockPreference;
			next.autoMode = false;
			next.source = static_cast<performance::ClockSource>(source);
			next.fixedFrameRate = {numerator, denominator};
			return StoreClockPreference(next);
		}

		void ApplyClockPreference()
		{
			if (clockPreferencePending && !recording.lease && !recording.touched)
			{
				clockPreferencePending = false;
				player.ApplyClockConfiguration(clockPreference);
			}
		}

		GakuStatus AcquireRecordingLease(const char* owner, uint32_t numerator, uint32_t denominator, uint64_t* id)
		{
			if (!owner || !*owner || !id || !ValidClockRate(numerator, denominator)) return GAKU_E_INVALID_ARGUMENT;
			*id = 0;
			std::lock_guard lock(stateMutex);
			if (recording.lease || recording.touched) return GAKU_E_CONFLICT;
			recording = {};
			if (++nextRecordingLease == 0) ++nextRecordingLease;
			recording.lease = nextRecordingLease;
			recording.numerator = numerator;
			recording.denominator = denominator;
			recording.owner.assign(owner, strnlen(owner, 63));
			*id = recording.lease;
			return GAKU_OK;
		}

		GakuStatus ReleaseRecordingLease(uint64_t id)
		{
			std::lock_guard lock(stateMutex);
			if (!id || id != recording.lease) return GAKU_E_CONFLICT;
			recording.lease = 0;
			recording.owner.clear();
			recording.active = recording.waiting = recording.prepared = false;
			return GAKU_OK;
		}

		GakuStatus ReadClockSnapshot(GakuMotionClockSnapshotV1* out, bool audioMetadata = true)
		{
			if (!out) return GAKU_E_INVALID_ARGUMENT;
			std::lock_guard lock(stateMutex);
			*out = {};
			out->abiVersion = GAKU_MOTION_CLOCK_VERSION;
			out->structSize = sizeof(*out);
			const bool lease = recording.lease != 0;
			const auto& config = clockPreference;
			out->runMode = lease ? GAKUMOTION_RUN_RECORDING : static_cast<uint32_t>(config.runMode);
			out->configuredSource = lease ? GAKUMOTION_CLOCK_FIXED_STEP : static_cast<uint32_t>(config.source);
			out->hasAudio = player.audioSourceDuration > 0.0f && !player.muted;
			if (lease) out->effectiveSource = GAKUMOTION_CLOCK_EXTERNAL;
			else if (config.source == performance::ClockSource::External) out->effectiveSource = GAKUMOTION_CLOCK_EXTERNAL;
			else if (config.runMode == performance::PlaybackRunMode::ForRecording || config.source == performance::ClockSource::FixedStep)
				out->effectiveSource = GAKUMOTION_CLOCK_FIXED_STEP;
			else out->effectiveSource = out->hasAudio && config.source == performance::ClockSource::Audio
				? GAKUMOTION_CLOCK_AUDIO : GAKUMOTION_CLOCK_ENGINE_DELTA;
			out->playbackState = static_cast<uint32_t>(player.state);
			out->fpsNumerator = lease ? recording.numerator : config.fixedFrameRate.numerator;
			out->fpsDenominator = lease ? recording.denominator : config.fixedFrameRate.denominator;
			out->currentTimeSeconds = player.currentTime;
			out->timelineDurationSeconds = player.TimelineDuration();
			out->fixedFrameIndex = lease ? static_cast<int64_t>(recording.frame) : player.fixedClock.FrameIndex();
			out->waitingForRenderComplete = lease && recording.active && recording.waiting;
			out->evaluatedFrameSerial = lease ? evaluatedRecordingSerial : player.evaluatedFrameSerial;
			out->leaseId = recording.lease;
			out->audioOffsetSeconds = player.timing.audio.offsetSeconds;
			out->audioSpeed = player.timing.audio.speed;
			out->playbackSpeed = lease ? 1.0f : player.playbackSpeedMultiplier;
			out->musicVolume = player.muted ? 0.0f : player.musicVolume;
			if (lease) std::snprintf(out->leaseOwner, sizeof(out->leaseOwner), "%s", recording.owner.c_str());
			if (out->hasAudio && audioMetadata)
			{
				std::snprintf(out->audioFilePath, sizeof(out->audioFilePath), "%s", player.AudioPath().c_str());
				const auto effect = fnActiveAudioEffectId ? fnActiveAudioEffectId() : std::string("off");
				std::snprintf(out->activeAudioEffectId, sizeof(out->activeAudioEffectId), "%s", effect.c_str());
			}
			if (const auto* motion = CurrentMotion()) std::snprintf(out->trackTitle, sizeof(out->trackTitle), "%s", motion->title.c_str());
			return GAKU_OK;
		}
