namespace GakuMotion
{
	inline void Core::LoadClockSettings()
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
		if (num > 0 && den > 0)
			next.fixedFrameRate = { static_cast<uint32_t>(num), static_cast<uint32_t>(den) };

		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		player.SetClockConfiguration(next);
	}

	inline bool Core::SaveClockSettingsLocked() const
	{
		if (configRoot.empty()) return false;
		const auto path = MotionPathFromUtf8(configRoot + "/clock.json");
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		std::ofstream out(path, std::ios::binary | std::ios::trunc);
		if (!out) return false;
		out << "{\n"
		    << "  \"auto\": " << (player.clockConfig.autoMode ? "true" : "false") << ",\n"
		    << "  \"runMode\": \"" << performance::RunModeName(player.clockConfig.runMode) << "\",\n"
		    << "  \"source\": \"" << performance::ClockSourceName(player.clockConfig.source) << "\",\n"
		    << "  \"fpsNumerator\": " << player.clockConfig.fixedFrameRate.numerator << ",\n"
		    << "  \"fpsDenominator\": " << player.clockConfig.fixedFrameRate.denominator << "\n"
		    << "}\n";
		return out.good();
	}

	inline GakuStatus Core::SetClockAutoMode(bool autoMode)
	{
		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		if (captureReserved || player.recordingLeaseId) return GAKU_E_CONFLICT;
		auto next = player.clockConfig;
		next.autoMode = autoMode;
		if (autoMode)
		{
			next.runMode = performance::PlaybackRunMode::Realtime;
			next.source = performance::ClockSource::Audio;
		}
		player.SetClockConfiguration(next);
		SaveClockSettingsLocked();
		return GAKU_OK;
	}

	inline GakuStatus Core::SetClockRunMode(uint32_t rawMode)
	{
		if (rawMode != GAKUMOTION_RUN_REALTIME && rawMode != GAKUMOTION_RUN_RECORDING)
			return GAKU_E_INVALID_ARGUMENT;
		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		if (captureReserved || player.recordingLeaseId) return GAKU_E_CONFLICT;
		auto next = player.clockConfig;
		next.autoMode = false;
		next.runMode = (rawMode == GAKUMOTION_RUN_RECORDING)
			? performance::PlaybackRunMode::ForRecording
			: performance::PlaybackRunMode::Realtime;
		player.SetClockConfiguration(next);
		SaveClockSettingsLocked();
		return GAKU_OK;
	}

	inline GakuStatus Core::ConfigureClock(uint32_t clockSource, uint32_t fpsNumerator, uint32_t fpsDenominator)
	{
		if (clockSource > GAKUMOTION_CLOCK_EXTERNAL)
			return GAKU_E_INVALID_ARGUMENT;
		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		if (captureReserved || player.recordingLeaseId) return GAKU_E_CONFLICT;
		auto next = player.clockConfig;
		next.autoMode = false;
		next.source = static_cast<performance::ClockSource>(clockSource);
		if (fpsNumerator > 0 && fpsDenominator > 0)
			next.fixedFrameRate = { fpsNumerator, fpsDenominator };
		player.SetClockConfiguration(next);
		SaveClockSettingsLocked();
		return GAKU_OK;
	}

	inline bool Core::CaptureClockReadyLocked() const
	{
		const auto& clock = player.clockConfig;
		if (player.recordingLeaseId || captureSuspended || injectionPolicy.Read().captureDepth) return false;
		if (captureRun_.offlineClock)
			return clock.runMode == performance::PlaybackRunMode::ForRecording &&
				clock.source == performance::ClockSource::External &&
				clock.fixedFrameRate.numerator == captureRun_.offline.fps && clock.fixedFrameRate.denominator == 1;
		return clock.runMode == performance::PlaybackRunMode::Realtime &&
			(clock.source == performance::ClockSource::Audio || clock.source == performance::ClockSource::EngineDelta);
	}

	inline bool Core::CaptureTrackReadyLocked()
	{
		if (!controlActive || !initialized || !currentActor || !performancePanel.writable ||
			!InjectionAllowed() || VisualHandoff::Requested() || ensembleRestoreUnconfirmed ||
			libraryRebakeActive || player.scrubbing || player.state == PlaybackState::Stopped ||
			!player.clip.total_frames || player.loadedMotionFile.empty() || loadedMotionKey.empty())
			return false;
		const float duration = player.TimelineDuration();
		if (!std::isfinite(duration) || duration <= 0) return false;
		const auto& actors = sceneActorRegistry.Entries();
		return std::any_of(actors.begin(), actors.end(), [this](const auto& actor) {
			return HasMotionBinding(actor.token);
		});
	}

	inline bool Core::SameCaptureTrackLocked() const
	{
		return captureRun_.session == injectionSession && captureRun_.generation == loadedMotionGeneration &&
			captureRun_.song == loadedMotionKey && captureRun_.owner == performancePanel.owner &&
			captureRun_.scene == performancePanel.scene;
	}

	inline bool Core::CanStartCapture()
	{
		std::lock_guard lock(stateMutex);
		return !captureReserved && !IsInOffscreenCapture() && CaptureClockReadyLocked() && CaptureTrackReadyLocked();
	}

	inline bool Core::ReserveCapture(bool whole)
	{
		std::lock_guard lock(stateMutex);
		if (captureReserved || IsInOffscreenCapture() || !CaptureClockReadyLocked() ||
			(whole && !CaptureTrackReadyLocked())) return false;
		auto& run = captureRun_;
		run = {};
		run.whole = whole;
		run.owner = performancePanel.owner;
		run.scene = performancePanel.scene;
		if (whole)
		{
			run.session = injectionSession;
			run.generation = loadedMotionGeneration;
			run.actorEpoch = sceneActorRegistry.Epoch();
			run.song = loadedMotionKey;
			run.initialState = player.state;
			run.seeks = player.SeekCount();
		}
		captureReserved = true;
		return true;
	}

	inline bool Core::ReserveOfflineCapture(uint32_t fps, OfflineCaptureInfo& out)
	{
		std::lock_guard lock(stateMutex);
		return ReserveOfflineCapture(fps, out, 0., player.TimelineDuration());
	}

	inline bool Core::ReserveOfflineCapture(uint32_t fps, OfflineCaptureInfo& out, double startSeconds, double endSeconds)
	{
		std::lock_guard lock(stateMutex);
		out = {};
		if (!fps || fps > 120 || !std::isfinite(startSeconds) || !std::isfinite(endSeconds) ||
			startSeconds < 0 || startSeconds >= endSeconds || !CanStartCapture()) return false;
		OfflineCaptureInfo info{};
		info.fps = fps;
		info.duration = player.TimelineDuration();
		if (endSeconds > info.duration || !CanOpenLoadedAudio()) return false;
		info.playbackSpeed = player.playbackSpeedMultiplier;
		info.audioOffset = player.timing.audio.offsetSeconds;
		info.audioSpeed = player.timing.audio.speed;
		info.volume = player.musicVolume;
		info.muted = player.muted;
		info.hasAudio = player.hasResolvedAudio && !player.currentMotionDir.empty();
		if (info.hasAudio) info.audioPath = player.AudioPath();
		if (!ValidPerformanceTiming(player.timing) || !std::isfinite(info.volume) ||
			!std::isfinite(info.playbackSpeed) || info.playbackSpeed < 0.1 || info.playbackSpeed > 5) return false;
		// Cut the same zero-anchored sample grid as a full take. Compare the
		// candidate in FixedStep's operation order, since e.g. .07 * 100 can
		// round above an integer and a plain ceil would drop a valid frame.
		const auto sampleTime = [&](double index) { return index / fps * info.playbackSpeed; };
		const auto firstAtOrAfter = [&](double time) {
			const double index = std::floor(time * fps / info.playbackSpeed);
			return sampleTime(index) < time ? index + 1 : index;
		};
		const double first = firstAtOrAfter(startSeconds);
		double stop = firstAtOrAfter(endSeconds);
		if (stop > (std::numeric_limits<uint32_t>::max)()) return false;
		// A float clip header may round up to include a duplicate terminal sample.
		if (stop > 1 && static_cast<float>(sampleTime(stop - 1)) >= info.duration) --stop;
		if (first >= stop) return false;
		info.preRollFrames = static_cast<uint64_t>(first);
		info.frames = static_cast<uint64_t>(stop - first);
		info.startSeconds = sampleTime(first);
		info.endSeconds = endSeconds;
		std::vector<std::pair<uint64_t, uint64_t>> actors;
		if (formation.active && !formationTracks.empty())
			for (const auto& [token, track] : formationTracks)
				if (track && HasMotionBinding(token)) actors.emplace_back(token, track->evaluatedFrameSerial);
		out = info;
		if (!ReserveCapture(true)) return false;
		captureRun_.offline = std::move(info);
		captureRun_.actorSerials = std::move(actors);
		captureRun_.formationRevision = formation.revision;
		return true;
	}

	inline bool Core::SameOfflineSettingsLocked() const
	{
		const auto& run = captureRun_;
		const auto& info = run.offline;
		return !run.discontinuity && run.frame < info.TotalFrames() && formation.revision == run.formationRevision &&
			player.playbackSpeedMultiplier == info.playbackSpeed && player.TimelineDuration() == info.duration &&
			player.timing.audio.offsetSeconds == info.audioOffset && player.timing.audio.speed == info.audioSpeed &&
			player.musicVolume == info.volume && player.muted == info.muted;
	}

	inline bool Core::OfflineFrameReady(uint64_t index)
	{
		std::lock_guard lock(stateMutex);
		const auto& run = captureRun_;
		if (!run.offlineClock || !run.started || run.frame != index || CaptureShouldStop() ||
			player.evaluatedFrameSerial == run.serial) return false;
		if (!run.actorSerials.empty() && !formationCameraTicked) return false;
		for (const auto& [token, serial] : run.actorSerials)
		{
			const auto actor = formationTracks.find(token);
			if (actor == formationTracks.end() || !actor->second || actor->second->evaluatedFrameSerial == serial)
				return false;
		}
		return true;
	}

	// Called exactly once after Stage has accepted this sample. Keep the fixed
	// clock anchored at zero; never seek the transport or reset physics per frame.
	inline bool Core::ConfirmOfflineFrame(uint64_t index)
	{
		std::lock_guard lock(stateMutex);
		if (!OfflineFrameReady(index)) return false;
		auto& run = captureRun_;
		if (++run.frame == run.offline.TotalFrames())
		{
			EndCapturePlayback();
			// A cut inside the song is a normal pause on the accepted sample.
			// Only a take through the end rewinds on the next Play.
			player.endHeld = run.offline.endSeconds == run.offline.duration;
			return true;
		}
		if (!player.fixedClock_.SetFrameIndex(static_cast<int64_t>(run.frame)))
		{
			run.discontinuity = true;
			return false;
		}
		const double next = player.fixedClock_.Time().seconds;
		player.lastStepDeltaSeconds = next - player.preciseTimeSeconds;
		player.preciseTimeSeconds = next;
		player.currentTime = static_cast<float>(next);
		player.lastClockSource = "recording(stage-offline)";
		run.actorFrameSeen = false;
		run.serial = player.evaluatedFrameSerial;
		for (auto& [token, serial] : run.actorSerials)
			serial = formationTracks.at(token)->evaluatedFrameSerial;
		run.lastProgress = std::chrono::steady_clock::now();
		return true;
	}

	inline void Core::RestoreOfflineClockLocked()
	{
		auto& run = captureRun_;
		if (!run.offlineClock) return;
		run.offlineClock = false;
		player.fixedClock_ = run.savedFixedClock;
		player.SyncClockState(player.preciseTimeSeconds);
		player.lastStepDeltaSeconds = 0;
		if (player.state == PlaybackState::Playing)
		{
			player.fixedClock_.Resume();
			// A user-selected replacement may have started while audio was suppressed.
			player.audioWaitingForTiming = !player.muted && !player.audioStarted;
		}
		else player.fixedClock_.Pause();
		player.SetClockConfiguration(run.savedClock);
	}

	// Unity thread, after the recorder has armed its video and audio inputs.
	inline bool Core::StartCapturePlayback()
	{
		std::lock_guard lock(stateMutex);
		auto& run = captureRun_;
		if (!run.whole || run.started || CaptureShouldStop() || !PrepareInjection() ||
			!CanOpenLoadedAudio()) return false;
		player.Pause();
		if (run.offline.fps)
		{
			run.savedClock = player.clockConfig;
			run.savedFixedClock = player.fixedClock_;
			run.offlineClock = true;
			run.serial = player.evaluatedFrameSerial;
			for (auto& [token, serial] : run.actorSerials)
			{
				const auto actor = formationTracks.find(token);
				if (actor == formationTracks.end() || !actor->second)
				{
					RestoreOfflineClockLocked();
					return false;
				}
				serial = actor->second->evaluatedFrameSerial;
			}
			player.fixedClock_ = performance::FixedStep{};
			player.fixedClock_.SetPlaybackRate(run.offline.playbackSpeed);
			player.SetClockConfiguration({performance::PlaybackRunMode::ForRecording,
				performance::ClockSource::External, {run.offline.fps, 1}, false});
		}
		player.Seek(0);
		player.Play();
		run.started = player.state == PlaybackState::Playing;
		if (!run.started) RestoreOfflineClockLocked();
		player.capturePlayOnce = run.started;
		run.seeks = player.SeekCount();
		run.lastProgress = std::chrono::steady_clock::now();
		SyncFormationTracksToPlayer(true);
		NotifyMotionPlaying(run.started);
		return run.started;
	}

	inline bool Core::CaptureShouldStop()
	{
		std::lock_guard lock(stateMutex);
		auto& run = captureRun_;
		if (!captureReserved || run.ended || !CaptureClockReadyLocked() ||
			run.owner != performancePanel.owner || run.scene != performancePanel.scene) return true;
		if (!run.whole) return false;
		if (!SameCaptureTrackLocked() || run.actorEpoch != sceneActorRegistry.Epoch() ||
			run.seeks != player.SeekCount() || !CaptureTrackReadyLocked()) return true;
		if (run.offline.fps && !SameOfflineSettingsLocked()) return true;
		if (!run.started) return player.state != run.initialState;
		if (!player.capturePlayOnce || player.state != PlaybackState::Playing ||
			player.currentTime >= player.TimelineDuration()) return true;
		// A lost actor callback must not leave a static movie recording forever.
		const auto now = std::chrono::steady_clock::now();
		if (player.preciseTimeSeconds > run.lastTime)
		{
			run.lastTime = player.preciseTimeSeconds;
			run.lastProgress = now;
		}
		return now - run.lastProgress >= std::chrono::seconds(10);
	}

	inline void Core::EndCapturePlayback()
	{
		std::lock_guard lock(stateMutex);
		if (!captureReserved || captureRun_.ended) return;
		captureRun_.ended = true;
		if (!captureRun_.started) return RestoreOfflineClockLocked();
		const bool owned = player.capturePlayOnce;
		player.capturePlayOnce = false;
		const bool same = SameCaptureTrackLocked();
		if (same && owned && player.state == PlaybackState::Playing) player.Pause();
		RestoreOfflineClockLocked();
		if (!same) return;
		if (player.state == PlaybackState::Paused)
		{
			SyncFormationTracksToPlayer();
			NotifyMotionPlaying(false);
		}
	}

	inline void Core::ReleaseCapture()
	{
		std::lock_guard lock(stateMutex);
		EndCapturePlayback();
		captureRun_ = {};
		captureReserved = false;
	}

	inline GakuStatus Core::AcquireRecordingLease(const char* ownerName, uint32_t fpsNumerator, uint32_t fpsDenominator, uint64_t* outLeaseId)
	{
		if (!outLeaseId || fpsNumerator == 0 || fpsDenominator == 0)
			return GAKU_E_INVALID_ARGUMENT;
		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		if (captureReserved || player.recordingLeaseId != 0)
			return GAKU_E_CONFLICT;
		const uint64_t lease = nextRecordingLeaseId++;
		if (nextRecordingLeaseId == 0) nextRecordingLeaseId = 1;
		savedClockBeforeLease = player.clockConfig;
		savedLoopBeforeLease = player.loop;
		hasSavedLeaseState = true;

		player.recordingLeaseId = lease;
		player.recordingLeaseOwner = ownerName ? ownerName : "VideoExporter";
		auto next = player.clockConfig;
		next.runMode = performance::PlaybackRunMode::ForRecording;
		next.source = performance::ClockSource::External;
		next.fixedFrameRate = { fpsNumerator, fpsDenominator };
		player.SetClockConfiguration(next);
		player.loop = false;
		*outLeaseId = lease;
		return GAKU_OK;
	}

	inline GakuStatus Core::ReleaseRecordingLease(uint64_t leaseId)
	{
		if (leaseId == 0) return GAKU_E_INVALID_ARGUMENT;
		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		if (player.recordingLeaseId != leaseId) return GAKU_E_CONFLICT;
		player.recordingLeaseId = 0;
		player.recordingLeaseOwner.clear();
		if (hasSavedLeaseState)
		{
			player.SetClockConfiguration(savedClockBeforeLease);
			player.loop = savedLoopBeforeLease;
			hasSavedLeaseState = false;
		}
		else
		{
			auto next = player.clockConfig;
			next.runMode = performance::PlaybackRunMode::Realtime;
			if (next.source == performance::ClockSource::External)
				next.source = performance::ClockSource::Audio;
			player.SetClockConfiguration(next);
		}
		return GAKU_OK;
	}

	inline GakuStatus Core::RecordingBegin(uint64_t leaseId, double startSeconds)
	{
		if (leaseId == 0 || !std::isfinite(startSeconds) || startSeconds < 0.0)
			return GAKU_E_INVALID_ARGUMENT;
		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		if (player.recordingLeaseId != leaseId) return GAKU_E_CONFLICT;
		if (player.clip.total_frames == 0) return GAKU_E_UNAVAILABLE;
		const double maxDur = static_cast<double>(player.TimelineDuration());
		const double clamped = maxDur > 0.0 ? (std::min)(startSeconds, maxDur) : startSeconds;
		player.loop = false;
		player.finished = player.endHeld = false;
		player.scrubbing = false;
		player.waitingForRenderComplete = false;
		player.lastStepDeltaSeconds = 0.0;
		if (player.audioStarted && player.fnStopAudio)
		{
			player.fnStopAudio();
			player.audioStarted = false;
		}
		player.SyncClockState(clamped);
		player.fixedClock_.Resume();
		player.state = PlaybackState::Playing;
		return GAKU_OK;
	}

	inline GakuStatus Core::RecordingStop(uint64_t leaseId)
	{
		if (leaseId == 0) return GAKU_E_INVALID_ARGUMENT;
		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		if (player.recordingLeaseId != leaseId) return GAKU_E_CONFLICT;
		// Safe on non-Unity threads: move to Paused rather than invoking native Animator restore off-thread.
		if (player.state == PlaybackState::Playing)
			player.state = PlaybackState::Paused;
		player.waitingForRenderComplete = false;
		player.lastStepDeltaSeconds = 0.0;
		return GAKU_OK;
	}

	inline GakuStatus Core::NotifyFrameRendered(uint64_t leaseId, uint64_t evaluatedFrameSerial, uint32_t advanceFrames)
	{
		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		if (captureReserved || (!leaseId && player.recordingLeaseId)) return GAKU_E_CONFLICT;
		if (leaseId != 0)
		{
			if (player.recordingLeaseId != leaseId) return GAKU_E_CONFLICT;
			if (evaluatedFrameSerial != 0 && evaluatedFrameSerial != player.evaluatedFrameSerial)
				return GAKU_E_CONFLICT;
			player.StepRecordingFrames(advanceFrames);
			return GAKU_OK;
		}
		player.MarkCurrentFrameRendered();
		if (advanceFrames > 0)
			player.StepRecordingFrames(advanceFrames);
		return GAKU_OK;
	}

	inline bool Core::IsInOffscreenCapture() const noexcept
	{
		return offscreenCaptureDepth.load(std::memory_order_acquire) > 0;
	}

	inline GakuStatus Core::BeginOffscreenCapture() noexcept
	{
		offscreenCaptureDepth.fetch_add(1, std::memory_order_acq_rel);
		return GAKU_OK;
	}

	inline GakuStatus Core::EndOffscreenCapture() noexcept
	{
		uint32_t cur = offscreenCaptureDepth.load(std::memory_order_acquire);
		while (cur > 0 &&
		       !offscreenCaptureDepth.compare_exchange_weak(cur, cur - 1, std::memory_order_acq_rel))
		{
		}
		return GAKU_OK;
	}

	inline void Core::OnMainCameraRendered(bool fromEndFrameHook)
	{
		if (IsInOffscreenCapture()) return;
		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		if (fromEndFrameHook)
		{
			renderCompletionHookObserved = true;
		}
		player.gateRecordingByRenderComplete = true;
		player.MarkCurrentFrameRendered();
	}

	inline float Core::EffectiveSimulationDelta(float engineDeltaSeconds)
	{
		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		if (player.state == PlaybackState::Playing)
		{
			if (player.clockConfig.runMode == performance::PlaybackRunMode::ForRecording)
				return static_cast<float>(player.lastStepDeltaSeconds);
			if (player.clockConfig.source == performance::ClockSource::FixedStep ||
				player.clockConfig.source == performance::ClockSource::External)
				return static_cast<float>(player.lastStepDeltaSeconds);
		}
		return engineDeltaSeconds;
	}

	inline void Core::InvalidateClockAudioProbeCache() const noexcept
	{
		cachedClockAudioPath_.clear();
		cachedClockAudioExists_ = false;
		cachedClockAudioProbeTime_ = {};
	}

	inline GakuStatus Core::ReadClockSnapshot(GakuMotionClockSnapshotV1* output, bool probeAudioFile)
	{
		if (!output) return GAKU_E_INVALID_ARGUMENT;
		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		GakuMotionClockSnapshotV1 snap{};
		snap.abiVersion = GAKU_MOTION_CLOCK_VERSION;
		snap.structSize = sizeof(snap);
		const std::string audioPath = (!player.currentMotionDir.empty()) ? player.AudioPath() : std::string();
		bool audioExists = false;
		if (!audioPath.empty())
		{
			if (probeAudioFile)
			{
				const auto now = std::chrono::steady_clock::now();
				if (audioPath != cachedClockAudioPath_ ||
					cachedClockAudioProbeTime_ == std::chrono::steady_clock::time_point{} ||
					now - cachedClockAudioProbeTime_ >= std::chrono::seconds(1))
				{
					std::error_code ec;
					cachedClockAudioExists_ = std::filesystem::is_regular_file(MotionPathFromUtf8(audioPath), ec);
					cachedClockAudioPath_ = audioPath;
					cachedClockAudioProbeTime_ = now;
				}
				audioExists = cachedClockAudioExists_;
			}
			else if (audioPath == cachedClockAudioPath_)
			{
				audioExists = cachedClockAudioExists_;
			}
			else
			{
				audioExists = player.hasResolvedAudio || player.audioSourceDuration > 0.0f;
			}
		}

		snap.runMode = static_cast<uint32_t>(player.clockConfig.runMode);
		snap.configuredSource = static_cast<uint32_t>(player.clockConfig.source);
		if (player.recordingLeaseId != 0 ||
			(player.clockConfig.runMode == performance::PlaybackRunMode::ForRecording &&
			 player.clockConfig.source == performance::ClockSource::External))
		{
			snap.effectiveSource = GAKUMOTION_CLOCK_EXTERNAL;
		}
		else if (player.clockConfig.runMode == performance::PlaybackRunMode::ForRecording)
		{
			snap.effectiveSource = GAKUMOTION_CLOCK_FIXED_STEP;
		}
		else if (player.clockConfig.autoMode)
		{
			snap.effectiveSource = audioExists ? GAKUMOTION_CLOCK_AUDIO : GAKUMOTION_CLOCK_ENGINE_DELTA;
		}
		else
		{
			snap.effectiveSource = snap.configuredSource;
		}
		snap.playbackState = static_cast<uint32_t>(player.state);
		snap.fpsNumerator = player.clockConfig.fixedFrameRate.numerator;
		snap.fpsDenominator = player.clockConfig.fixedFrameRate.denominator;
		snap.waitingForRenderComplete = player.waitingForRenderComplete ? 1u : 0u;
		snap.hasAudio = audioExists ? 1u : 0u;
		snap.currentTimeSeconds = player.preciseTimeSeconds;
		snap.timelineDurationSeconds = static_cast<double>(player.TimelineDuration());
		snap.lastStepDeltaSeconds = player.lastStepDeltaSeconds;
		snap.fixedFrameIndex = player.fixedClock_.FrameIndex();
		snap.leaseId = player.recordingLeaseId;
		snap.evaluatedFrameSerial = player.evaluatedFrameSerial;
		snap.audioOffsetSeconds = player.timing.audio.offsetSeconds;
		snap.audioSpeed = player.timing.audio.speed;
		snap.playbackSpeed = player.playbackSpeedMultiplier;
		snap.musicVolume = player.musicVolume;
		std::snprintf(snap.leaseOwner, sizeof(snap.leaseOwner), "%s", player.recordingLeaseOwner.c_str());
		std::string title;
		if (currentMotionIndex >= 0 && currentMotionIndex < static_cast<int>(motions.size()))
			title = motions[currentMotionIndex].title;
		std::snprintf(snap.trackTitle, sizeof(snap.trackTitle), "%s", title.c_str());
		if (audioExists)
			std::snprintf(snap.audioFilePath, sizeof(snap.audioFilePath), "%s", audioPath.c_str());
		const std::string effId = fnActiveAudioEffectId ? fnActiveAudioEffectId() : std::string("flat");
		std::snprintf(snap.activeAudioEffectId, sizeof(snap.activeAudioEffectId), "%s", effId.c_str());
		*output = snap;
		return GAKU_OK;
	}

	inline GakuStatus Core::ReadStageState(GakuMotionStageStateV1* output)
	{
		if (!output) return GAKU_E_INVALID_ARGUMENT;
		std::lock_guard<std::recursive_mutex> lock(stateMutex);
		GakuMotionStageStateV1 st{};
		st.abiVersion = GAKU_MOTION_STAGE_STATE_VERSION;
		st.structSize = sizeof(st);
		st.sceneAllowed = (controlActive && initialized && currentActor && !captureSuspended && InjectionAllowed()) ? 1u : 0u;
		st.injectionActive = (stageManager.HasCustomizations() && SceneNodesAllowed()) ? 1u : 0u;
		st.greenScreenActive = stageManager.settings.greenScreenActive ? 1u : 0u;
		st.overrideCameraClear = stageManager.settings.overrideCameraClear ? 1u : 0u;
		st.hideBackground = stageManager.settings.hideBackground ? 1u : 0u;
		for (int i = 0; i < 4; ++i)
			st.greenScreenColor[i] = stageManager.settings.greenScreenColor[i];
		*output = st;
		return GAKU_OK;
	}
} // namespace GakuMotion
