// Synthetic actor and serials only. The game supplies the actual render callbacks.
static void TestOfflineCapture()
{
	BeginTest("Stage offline capture clock and frame navigation");
	Core core;
	auto& player = core.player;
	int actor{}, other{};
	SceneActorObservation first;
	first.actor = &actor;
	first.instanceId = 1;
	core.sceneActorRegistry.Publish({first});
	core.initialized = core.controlActive = core.performancePanel.writable = true;
	core.currentActor = player.controller.targetActor = &actor;
	core.loadedMotionKey = "fixture";
	player.loadedMotionFile = "fixture.gkclip";
	player.currentMotionDir = "synthetic/absent-offline-fixture";
	player.clip.total_frames = 33;
	player.clip.fps = 30;
	player.clip.duration_seconds = 1.1f;
	player.state = PlaybackState::Preview;
	player.audioFileName = "source.wav";
	player.hasResolvedAudio = true;
	player.audioSourceDuration = .25f;
	player.timing.audio = { .5f, .125f };
	player.musicVolume = .625f;
	static int plays{};
	plays = 0;
	player.fnPlayAudio = [](const std::string&) { ++plays; };
	player.SetClockConfiguration({ performance::PlaybackRunMode::Realtime,
		performance::ClockSource::EngineDelta, { 30, 1 }, false });
	Core::OfflineCaptureInfo info;
	Check(!core.ReserveOfflineCapture(0, info) && !core.captureReserved, "invalid fps never claims the recorder");
	Check(core.ReserveOfflineCapture(60, info) && info.fps == 60 && info.frames == 66 &&
		!info.preRollFrames && !info.startSeconds && info.endSeconds == info.duration &&
		info.audioOffset == .125 && info.audioSpeed == .5 && info.volume == .625 &&
		info.hasAudio && !info.muted && info.audioPath == player.AudioPath(),
		"float duration rounds to 66 frames, retaining audio source, offset, rate and volume");
	Check(player.state == PlaybackState::Preview && core.StartCapturePlayback() && !plays &&
		!player.audioStarted && player.SeekCount() == 1, "no live audio and a single zero seek when armed");
	uint64_t lease{};
	Check(!core.StepFrame(1) && !core.ReserveCapture(false) &&
		core.AcquireRecordingLease("other", 30, 1, &lease) == GAKU_E_CONFLICT &&
		core.ConfigureClock(GAKUMOTION_CLOCK_AUDIO, 30, 1) == GAKU_E_CONFLICT &&
		core.NotifyFrameRendered(0, 0, 1) == GAKU_E_CONFLICT, "foreign transport cannot advance the offline take");
	bool continuous = true;
	for (uint64_t i = 0; i < info.frames; ++i)
	{
		player.AdvancePerformance(1.25f);
		continuous &= !core.OfflineFrameReady(i) && !core.ConfirmOfflineFrame(i) &&
			std::abs(player.preciseTimeSeconds - i / 60.) < 1.e-10 &&
			std::abs(core.EffectiveSimulationDelta(.2f) - (i ? 1. / 60 : 0.)) < 1.e-7;
		++player.evaluatedFrameSerial;
		continuous &= core.OfflineFrameReady(i) && !core.ConfirmOfflineFrame(i + 1) &&
			core.ConfirmOfflineFrame(i) && !core.ConfirmOfflineFrame(i);
	}
	Check(continuous && player.SeekCount() == 1 && !plays, "one fixed physics step per accepted sample");
	Check(core.CaptureShouldStop() && core.captureReserved && player.state == PlaybackState::Paused &&
		!player.finished && player.loop && std::abs(player.preciseTimeSeconds - 65. / 60.) < 1.e-10 &&
		player.clockConfig.source == performance::ClockSource::EngineDelta &&
		player.clockConfig.fixedFrameRate.numerator == 30 && !player.clockConfig.autoMode,
		"hold last sample and restore custom clock during encoder drain");
	core.ReleaseCapture();
	player.Resume();
	Check(player.state == PlaybackState::Playing && player.currentTime == 0 && !player.endHeld,
		"replaying a completed offline take starts at zero without an extra seek");
	Check(core.StepFrame(1) && player.state == PlaybackState::Paused &&
		std::abs(player.currentTime - 1.f / 30) < 1.e-6 && !core.StepFrame(5) &&
		core.StepFrame(-1) && player.currentTime == 0 && core.StepFrame(-1) && player.currentTime == 0,
		"single frame navigation pauses and clamps on the clip grid");

	Check(!core.ReserveOfflineCapture(60, info, -.1, .2) &&
		!core.ReserveOfflineCapture(60, info, .5, .5) &&
		!core.ReserveOfflineCapture(60, info, .5, .4) &&
		!core.ReserveOfflineCapture(60, info, 0, 1.2) &&
		!core.ReserveOfflineCapture(60, info, (std::numeric_limits<double>::quiet_NaN)(), .5) &&
		!core.ReserveOfflineCapture(60, info, 0, (std::numeric_limits<double>::infinity)()) &&
		!core.ReserveOfflineCapture(60, info, .001, .002) && !core.captureReserved && !info.frames,
		"invalid or empty sample ranges never acquire the clock");
	Check(core.ReserveOfflineCapture(100, info, .07, .08) && info.preRollFrames == 7 &&
		info.startSeconds == .07 && info.frames == 1 && info.TotalFrames() == 8,
		"floating-point multiplication cannot skip a decimal grid boundary");
	core.ReleaseCapture();

	player.SetPlaybackSpeed(1.25f);
	const int priorSeeks = player.SeekCount();
	const int priorPlays = plays;
	Check(core.ReserveOfflineCapture(60, info, .051, .1875) && info.preRollFrames == 3 &&
		info.frames == 6 && info.TotalFrames() == 9 && info.startSeconds == .0625 &&
		info.endSeconds == .1875 && info.duration == player.TimelineDuration() &&
		core.StartCapturePlayback(), "a cut uses the first grid point at or after its in-point and excludes its out-point");
	bool warm = true;
	for (uint64_t i = 0; i < info.TotalFrames(); ++i)
	{
		player.AdvancePerformance(.5f);
		warm &= !core.OfflineFrameReady(i) && !core.CaptureShouldStop() &&
			std::abs(player.preciseTimeSeconds - i * 1.25 / 60) < 1.e-10 &&
			std::abs(core.EffectiveSimulationDelta(.5f) - (i ? 1.25 / 60 : 0.)) < 1.e-7 &&
			(i < info.preRollFrames ? player.preciseTimeSeconds < info.startSeconds :
				player.preciseTimeSeconds >= info.startSeconds && player.preciseTimeSeconds < info.endSeconds);
		++player.evaluatedFrameSerial;
		warm &= !core.ConfirmOfflineFrame(i + 1) && core.ConfirmOfflineFrame(i) && !core.ConfirmOfflineFrame(i);
	}
	const double lastSample = player.preciseTimeSeconds;
	Check(warm && core.CaptureShouldStop() && !player.endHeld && player.state == PlaybackState::Paused &&
		std::abs(lastSample - 8. * 1.25 / 60) < 1.e-10 && player.SeekCount() == priorSeeks + 1 &&
		plays == priorPlays, "warm-up and cut use one continuous silent simulation with one initial seek");
	core.ReleaseCapture();
	player.Resume();
	Check(player.state == PlaybackState::Playing && player.preciseTimeSeconds == lastSample,
		"play after a mid-song cut resumes at the accepted sample");
	player.SetPlaybackSpeed(1.f);
	Check(core.ReserveOfflineCapture(60, info, 1., player.TimelineDuration()) &&
		info.preRollFrames == 60 && info.frames == 6 && core.StartCapturePlayback(),
		"a cut to the end retains the full take's float duration correction");
	for (uint64_t i = 0; i < info.TotalFrames(); ++i)
	{
		++player.evaluatedFrameSerial;
		Check(core.ConfirmOfflineFrame(i), "accept sample through the song tail");
	}
	core.ReleaseCapture();
	Check(player.endHeld && player.state == PlaybackState::Paused, "a cut through the song tail is complete");
	player.Resume();
	Check(player.state == PlaybackState::Playing && player.currentTime == 0, "replay after the song tail starts at zero");

	player.clip.duration_seconds = 225;
	player.clip.total_frames = 6750;
	player.SetPlaybackSpeed(1.25f);
	Check(core.ReserveOfflineCapture(120, info) && info.frames == 21600 && core.StartCapturePlayback(),
		"global speed scales the output sample count");
	bool exact = true;
	for (uint64_t i = 0; i < info.frames; ++i)
	{
		++player.evaluatedFrameSerial;
		exact &= std::abs(player.preciseTimeSeconds - i * 1.25 / 120.) < 1.e-10 && core.ConfirmOfflineFrame(i);
	}
	Check(exact && core.CaptureShouldStop(), "full 225-second synthetic take retains the original time anchor");
	core.ReleaseCapture();
	Check(core.ReserveOfflineCapture(30, info) && core.StartCapturePlayback(), "start a new offline take");
	player.timing.audio.offsetSeconds = -.25f;
	Check(core.CaptureShouldStop(), "audio timing change invalidates the frozen mux plan");
	core.ReleaseCapture();
	Check(!core.captureReserved && player.clockConfig.runMode == performance::PlaybackRunMode::Realtime,
		"interruption restores clock and releases exclusive access");

	SceneActorObservation second;
	second.actor = &other;
	second.instanceId = 2;
	core.sceneActorRegistry.Publish({ first, second });
	core.formation.active = true;
	core.formation.actorEpoch = core.sceneActorRegistry.Epoch();
	for (const auto& entry : core.sceneActorRegistry.Entries())
	{
		auto& slot = core.formation.slots.emplace_back();
		slot.occupied = true;
		slot.actorToken = entry.token;
		auto& track = core.formationTracks[entry.token];
		track = std::make_unique<MotionPlayer>();
		track->clip.total_frames = 6750;
		track->clip.duration_seconds = 225;
		track->controller.fnCanDriveActor = [](void*) { return false; };
	}
	player.controller.fnCanDriveActor = [](void*) { return false; };
	Check(core.ReserveOfflineCapture(60, info) && core.StartCapturePlayback(), "ensemble capture starts");
	auto it = core.formationTracks.begin();
	++player.evaluatedFrameSerial;
	++it->second->evaluatedFrameSerial;
	core.formationCameraTicked = true;
	Check(!core.OfflineFrameReady(0), "a missing actor cannot produce a complete frame");
	++it;
	++it->second->evaluatedFrameSerial;
	Check(core.ConfirmOfflineFrame(0), "all tracks and camera have sampled the same output frame");
	core.OnLateUpdate(&actor, nullptr, nullptr, 0.f, true, 0.f, 10);
	core.OnLateUpdate(&other, nullptr, nullptr, 0.f, false, 0.f, 10);
	Check(!core.CaptureShouldStop(), "multiple actors in a physical frame do not double-advance");
	core.OnLateUpdate(&actor, nullptr, nullptr, 0.f, true, 0.f, 11);
	Check(core.CaptureShouldStop() && !core.ConfirmOfflineFrame(1), "extra physics tick before acceptance aborts");
	core.ReleaseCapture();
	Check(core.AcquireRecordingLease("other", 30, 1, &lease) == GAKU_OK &&
		!core.ReserveOfflineCapture(30, info) && core.ReleaseRecordingLease(lease) == GAKU_OK,
		"other clock owner can acquire and release after cancellation");
}
