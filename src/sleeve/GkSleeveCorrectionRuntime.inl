
namespace SleeveCorrectionRuntime
{
	using namespace GakuMotion::SleeveVolume;
	using Clock = std::chrono::steady_clock;
	using GakuMotion::MotionPathFromUtf8;
	using GakuMotion::MotionPathToUtf8;

	struct PhaseResult
	{
		std::vector<float> values;
	};

	struct PhaseJob
	{
		std::filesystem::path directory;
		float fps;
		uint32_t frames;
		std::array<float, 12> axes;
		std::shared_future<PhaseResult> result;
	};

	struct Profile
	{
		std::shared_ptr<SleeveCorrection> correction;
		bool prepared{};
		std::vector<uint8_t> geometryBytes;
		std::vector<uint8_t> recipeBytes;
	};

	struct Actor
	{
		SleeveMesh::Binding mesh;
		std::shared_ptr<const SleeveCorrection> correction;
		std::shared_ptr<PhaseJob> phase;
		Clock::time_point retry{};
		Clock::time_point started{};
		int processedFrame{-1};
		float processedTime{-1.f};
		bool requestedGeometry{};
	};

	struct Library
	{
		std::vector<Profile> profiles;
		std::vector<std::string> errors;
	};

	inline std::unordered_map<uint64_t, std::unique_ptr<Actor>> actors;
	inline std::vector<std::shared_ptr<PhaseJob>> jobs;
	inline std::future<Library> libraryJob;
	inline std::vector<std::future<Profile>> profileJobs;
	inline Library library;
	inline std::filesystem::path libraryPath;
	inline Clock::time_point retryLibrary{};
	inline Clock::time_point nextSettingsPoll{};
	inline std::filesystem::file_time_type settingsModified{};

	inline void Warn(const std::string& message)
	{
		if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][SleeveCorrection] %s", message.c_str());
	}

	inline bool Release(uint64_t token)
	{
		auto found = actors.find(token);
		if (found == actors.end()) return true;
		std::string error;
		if (!found->second->mesh.Restore(error))
		{
			Warn(error);
			return false;
		}
		actors.erase(found);
		return true;
	}

	inline bool ReleaseAll()
	{
		bool ok = true;
		for (auto it = actors.begin(); it != actors.end();)
		{
			const auto token = (it++)->first;
			ok = Release(token) && ok;
		}
		return ok;
	}

	inline void JoinWorkers()
	{
		if (libraryJob.valid()) libraryJob.wait();
		for (auto& pending : profileJobs) pending.wait();
		for (const auto& job : jobs) job->result.wait();
	}

	inline void PollSetting(GakuMotion::Core& core)
	{
		const auto now = Clock::now();
		if (now < nextSettingsPoll || core.configRoot.empty()) return;
		nextSettingsPoll = now + std::chrono::milliseconds(250);
		const auto path = MotionPathFromUtf8(core.configRoot) / "sleeve_correction.json";
		std::error_code fileError;
		const auto modified = std::filesystem::last_write_time(path, fileError);
		if (fileError || modified == settingsModified) return;
		GakuMotion::jsonlite::Value root;
		std::string parseError;
		if (GakuMotion::jsonlite::ParseFile(MotionPathToUtf8(path), root, parseError))
		{
			core.sleeveCorrectionEnabled = root.BoolPath("enabled", core.sleeveCorrectionEnabled);
			settingsModified = modified;
		}
	}

	inline void RefreshLibrary(const GakuMotion::Core& core)
	{
		using namespace std::chrono_literals;
		if (libraryJob.valid())
		{
			if (libraryJob.wait_for(0s) != std::future_status::ready) return;
			try
			{
				auto loaded = libraryJob.get();
				for (const auto& error : loaded.errors) Warn(error);
				for (auto& profile : loaded.profiles)
					library.profiles.push_back(std::move(profile));
			}
			catch (const std::exception& e) { Warn(e.what()); }
		}
		if (!library.profiles.empty() || Clock::now() < retryLibrary || core.configRoot.empty()) return;
		retryLibrary = Clock::now() + 8s;
		libraryPath = MotionPathFromUtf8(core.configRoot) / "sleeve-correction";
		libraryJob = std::async(std::launch::async, [path = libraryPath]()
		{
			Library result;
			std::vector<GeometryProfile> geometry;
			LoadGeometryProfiles(path, geometry, result.errors);
			for (auto& geometryProfile : geometry)
			{
				std::error_code error;
				if (!std::filesystem::is_regular_file(path / (geometryProfile.payloadSha256 + ".gkrecipe"), error))
					continue;
				auto profile = std::make_shared<SleeveCorrection>();
				profile->geometry = std::move(geometryProfile);
				result.profiles.push_back({std::move(profile), false});
			}
			return result;
		});
	}

	inline void PollAutomaticProfiles()
	{
		for (auto it = profileJobs.begin(); it != profileJobs.end();)
		{
			if (it->wait_for(std::chrono::seconds(0)) != std::future_status::ready) { ++it; continue; }
			try
			{
				auto profile = it->get();
				if (profile.correction)
				{
					const auto& hash = profile.correction->geometry.payloadSha256;
					if (std::none_of(library.profiles.begin(), library.profiles.end(), [&](const auto& entry) {
						return entry.correction && entry.correction->geometry.payloadSha256 == hash;
					}))
						library.profiles.push_back(std::move(profile));
				}
			}
			catch (const std::exception& e) { Warn("automatic sleeve profile: " + std::string(e.what())); }
			it = profileJobs.erase(it);
		}
	}

	inline bool BindRenderer(void* actor, Actor& state)
	{
		namespace Unity = ShoeMeshProbe;
		if (!Unity::available) Unity::Resolve(g_gameAssembly, "");
		if (!Unity::available) return false;
		Unity::Pin pinned(actor), type(Unity::api.typeObject(Unity::api.classType(Unity::rendererClass)));
		if (!pinned.Get() || !type.Get()) return false;
		bool includeInactive = false;
		void* args[] = {type.Get(), &includeInactive};
		std::string error;
		Unity::Pin renderers(Unity::Invoke(Unity::getComponents, pinned.Get(), args, error));
		const auto count = renderers.Get() && error.empty() ? Unity::ArrayLength(renderers.Get()) : 0;
		if (count > 64) return false;
		for (int i = 0; i < static_cast<int>(count); ++i)
		{
			Unity::Pin renderer(Unity::Element(renderers.Get(), i, error));
			if (!renderer.Get() || !WristMeshProbe::Active(renderer.Get())) continue;
			for (auto& profile : library.profiles)
			{
				if (!profile.correction) continue;
				const auto& geometry = profile.correction->geometry;
				if (!SleeveMesh::PotentialGeometryMatch(renderer.Get(), geometry.View(), error)) continue;
				if (!profile.prepared)
				{
					const auto recipe = libraryPath / (geometry.payloadSha256 + ".gkrecipe");
					if (!PrepareSleeveCorrection(*profile.correction, recipe))
					{
						Warn("incompatible sleeve recipe " + geometry.payloadSha256);
						profile.correction.reset();
						continue;
					}
					profile.prepared = true;
				}
				if (!state.mesh.BindGeometry(renderer.Get(), geometry.View(), error))
					continue;
				state.correction = profile.correction;
				const bool generated = !profile.geometryBytes.empty();
				if (generated)
				{
					if (WriteSleeveRecipeCache(libraryPath / (geometry.payloadSha256 + ".gkmesh"), profile.geometryBytes, error) &&
						WriteSleeveRecipeCache(libraryPath / (geometry.payloadSha256 + ".gkrecipe"), profile.recipeBytes, error))
					{
						if (g_hostContext.logInfo)
							g_hostContext.logInfo("[GakuMotion][SleeveCorrection] auto cache stored %s",
								geometry.payloadSha256.c_str());
						profile.geometryBytes.clear();
						profile.recipeBytes.clear();
					}
					else Warn("automatic sleeve cache: " + error);
				}
				if (g_hostContext.logInfo)
					g_hostContext.logInfo("[GakuMotion][SleeveCorrection] bound source=%s profile=%s vertices=%u submeshes=%zu bake_error_mm=%.6f",
						generated ? "generated" : "cache", geometry.payloadSha256.c_str(),
						geometry.vertexCount, geometry.submeshIndexCounts.size(), state.mesh.BakeErrorMm());
				return true;
			}
		}
		return false;
	}

	inline void RequestAutomaticProfile(GakuMotion::Core& core, void* actor, Actor& state)
	{
		namespace Unity = ShoeMeshProbe;
		if (state.requestedGeometry || profileJobs.size() >= 4 || core.configRoot.empty()) return;
		const auto config = MotionPathFromUtf8(core.configRoot);
		const auto volume = config / "sleeve-volume.gkslv", upper = config / "sleeve-upper-twist.gktwist";
		std::error_code fileError;
		if (!std::filesystem::is_regular_file(volume, fileError) ||
			!std::filesystem::is_regular_file(upper, fileError)) return;
		state.requestedGeometry = true;
		if (!Unity::available) Unity::Resolve(g_gameAssembly, "");
		if (!Unity::available) { Warn("GPU readback Unity mesh metadata unavailable"); return; }
		Unity::Pin pinned(actor), type(Unity::api.typeObject(Unity::api.classType(Unity::rendererClass)));
		if (!pinned.Get() || !type.Get()) return;
		bool includeInactive = false;
		void* args[] = {type.Get(), &includeInactive};
		std::string error;
		Unity::Pin renderers(Unity::Invoke(Unity::getComponents, pinned.Get(), args, error));
		const auto count = renderers.Get() && error.empty() ? Unity::ArrayLength(renderers.Get()) : 0;
		if (count > 64) return;
		for (int i = 0; i < static_cast<int>(count); ++i)
		{
			Unity::Pin renderer(Unity::Element(renderers.Get(), i, error));
			if (!renderer.Get() || !WristMeshProbe::Active(renderer.Get())) continue;
			GeometryProfile mesh;
			std::string summary;
			error.clear();
			const auto begin = Clock::now();
			if (!SleeveMesh::ReadGpuGeometry(renderer.Get(), mesh, error, summary))
			{
				if (!summary.empty() || (error != "arm palette not present" && !error.empty()))
					Warn("GPU mesh readback failed " + summary + " " + error);
				continue;
			}
			if (g_hostContext.logInfo)
				g_hostContext.logInfo("[GakuMotion][SleeveCorrection] GPU mesh readback %s elapsed_ms=%.3f",
					summary.c_str(), std::chrono::duration<double, std::milli>(Clock::now() - begin).count());
			profileJobs.push_back(std::async(std::launch::async,
				[volume, upper, mesh = std::move(mesh)]() mutable
				{
					Profile profile;
					const auto begin = Clock::now();
					Asset reference;
					std::vector<float> weights;
					std::string error;
					if (!SerializeGeometryProfile(mesh, profile.geometryBytes, error) ||
						!LoadAsset(volume, reference, error) ||
						!LoadUpperTwistWeights(upper, reference, weights, error) ||
						!CompileSleeveRecipe(reference, weights, mesh, profile.recipeBytes, error))
						throw std::runtime_error(error);
					profile.correction = std::make_shared<SleeveCorrection>();
					profile.correction->geometry = std::move(mesh);
					if (!PrepareSleeveCorrection(*profile.correction, std::span<const uint8_t>(profile.recipeBytes)))
						throw std::runtime_error("native kernel rejected generated sleeve data");
					profile.prepared = true;
					if (g_hostContext.logInfo)
						g_hostContext.logInfo("[GakuMotion][SleeveCorrection] compiled automatic profile %s elapsed_ms=%.3f",
							profile.correction->geometry.payloadSha256.c_str(),
							std::chrono::duration<double, std::milli>(Clock::now() - begin).count());
					return profile;
				}));
			return;
		}
	}

	inline void RequestPhase(Actor& state, const GakuMotion::MotionPlayer& track)
	{
		using namespace std::chrono_literals;
		const auto path = MotionPathFromUtf8(track.CurrentSlotDirectory());
		if (path.empty()) return;
		const auto frames = track.clip.total_frames;
		const auto fps = track.clip.fps;
		if (state.phase && state.phase->directory == path && state.phase->fps == fps && state.phase->frames == frames)
			return;
		std::array<float, 12> axes{};
		for (size_t side = 0; side < state.correction->arms.size(); ++side)
			for (size_t j = 0; j < 2; ++j)
			{
				const auto [x, y, z] = state.correction->arms[side].sourceAxes[j];
				const size_t first = 6 * side + 3 * j;
				axes[first] = x;
				axes[first + 1] = y;
				axes[first + 2] = z;
			}
		const auto existing = std::find_if(jobs.begin(), jobs.end(), [&](const auto& job) {
			return job->directory == path && job->fps == fps && job->frames == frames && job->axes == axes;
		});
		if (existing != jobs.end())
			state.phase = *existing;
		else
		{
			std::erase_if(jobs, [](const auto& job) {
				return job.use_count() == 1 && job->result.wait_for(0s) == std::future_status::ready;
			});
			if (jobs.size() >= 12 || !frames || frames > 1'000'000u || !std::isfinite(fps) || fps <= 0.f)
			{
				state.phase.reset();
				return;
			}
			auto job = std::make_shared<PhaseJob>(PhaseJob{
				path, fps, frames, axes, std::async(std::launch::async, [path, fps, frames, axes]()
				{
					PhaseResult result;
					GakuMotion::jsonlite::Value meta;
					std::string error;
					float sourceFps = 30.f;
					if (GakuMotion::jsonlite::ParseFile(MotionPathToUtf8(path / "info.json"), meta, error))
						if (const auto* rate = meta.Find("source_fps"); rate && rate->IsNumber())
							sourceFps = rate->AsFloat(30.f);
					GakuMotion::csharp_import::ReadArmTwistSource(MotionPathToUtf8(path / "source.vmd"),
						sourceFps, fps, static_cast<int32_t>(frames), axes, result.values);
					return result;
				}).share()
			});
			jobs.push_back(job);
			state.phase = std::move(job);
		}
		state.started = {};
		state.processedFrame = -1;
	}

	inline std::array<float, 4> SamplePhase(const PhaseJob& phase, float at)
	{
		const auto& values = phase.result.get().values;
		std::array<float, 4> output{};
		if (values.empty()) return output;
		const auto sample = std::clamp(at * phase.fps, 0.f, static_cast<float>(phase.frames - 1));
		const auto first = static_cast<size_t>(sample);
		const auto second = (std::min)(first + 1, static_cast<size_t>(phase.frames - 1));
		for (size_t i = 0; i < output.size(); ++i)
			output[i] = std::lerp(values[first * 4 + i], values[second * 4 + i], sample - static_cast<float>(first));
		return output;
	}

	inline void Tick(GakuMotion::Core& core, void* actor, int frame)
	{
		using namespace std::chrono_literals;
		if (!ProtectionOnUnityThread()) return;
		PollSetting(core);
		if (!core.sleeveCorrectionEnabled || !core.InjectionAllowed() ||
			core.player.state == GakuMotion::PlaybackState::Stopped)
		{
			if (!actors.empty()) ReleaseAll();
			return;
		}
		auto* entry = core.sceneActorRegistry.Find(actor);
		if (!entry || !entry->token) return;
		auto* track = core.PlayerForActor(actor);
		if (!track && !core.formation.active) track = &core.player;
		if (!track || track->controller.footPoseWriteStamp.actor != actor ||
			track->state == GakuMotion::PlaybackState::Stopped)
		{
			Release(entry->token);
			return;
		}
		RefreshLibrary(core);
		PollAutomaticProfiles();
		if (libraryJob.valid()) return;
		const auto token = entry->token;
		auto& slot = actors[token];
		if (!slot) slot = std::make_unique<Actor>();
		auto& state = *slot;
		const auto now = Clock::now();
		if (now < state.retry) return;
		if (!state.mesh.Ready() && !BindRenderer(actor, state))
		{
			RequestAutomaticProfile(core, actor, state);
			state.retry = now + 2s;
			return;
		}
		core.sleeveCorrectionAvailable = true;
		const float at = track->MotionSourceTime();
		if (!std::isfinite(at)) return;
		const auto previousPhase = state.phase;
		RequestPhase(state, *track);
		if (previousPhase && previousPhase != state.phase && state.mesh.Published())
		{
			std::vector<Vec3> stock;
			stock.reserve(state.correction->original.size());
			for (const auto& v : state.correction->original) stock.push_back(v.bind);
			std::string error;
			if (!state.mesh.Apply(stock, error))
			{
				Warn(error);
				Release(token);
				return;
			}
		}
		if (!state.phase || state.phase->result.wait_for(0s) != std::future_status::ready)
			return;
		if (frame >= 0 && state.processedFrame == frame && state.processedTime == at) return;
		std::string error;
		std::vector<Matrix> pose;
		std::vector<Vec3> updated;
		size_t changed{};
		float maxShift{};
		const auto phase = SamplePhase(*state.phase, at);
		const bool hasSource = !state.phase->result.get().values.empty();
		if (!state.mesh.ReadPose(pose, error) ||
			!EvaluateSleeveCorrection(*state.correction, pose, phase, hasSource, updated, changed, maxShift))
		{
			if (!error.empty()) Warn(error);
			Release(token);
			return;
		}
		if (state.started == Clock::time_point{}) state.started = now;
		const float blend = Ease(std::chrono::duration<float>(now - state.started).count() / .10f);
		if (blend < 1.f)
			for (size_t i = 0; i < updated.size(); ++i)
			{
				const auto bind = state.correction->original[i].bind;
				updated[i] = bind + (updated[i] - bind) * blend;
			}
		if (!state.mesh.Apply(updated, error))
		{
			Warn(error);
			Release(token);
			return;
		}
		state.processedFrame = frame;
		state.processedTime = at;
	}
}
