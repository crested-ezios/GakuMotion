namespace SleeveVolumeTrial
{
	using namespace GakuMotion::SleeveVolume;
	using MeshBinding = SleeveMesh::Binding;
	using Clock = std::chrono::steady_clock;

	enum class Mode { Off, Edge3, Hybrid };
	struct Settings
	{
		Mode mode = Mode::Off;
		float volume = .125f;
		float smooth = .0625f;
		bool upperTwist = false;
		bool operator==(const Settings&) const = default;
	};

	inline Settings settings;
	inline Clock::time_point nextPoll{};
	inline Asset asset;
	inline Kernel kernel;
	inline std::vector<Vertex> original;
	inline std::vector<Matrix> binds;
	inline std::array<size_t,3> rightJoint{};
	inline std::vector<float> upperTwistWeights;
	inline size_t upperTwistDonor{};
	inline Vec3 upperTwistAxis{};
	inline Clock::time_point retryUpperTwist{};
	inline bool assetReady = false;
	inline Clock::time_point retryAsset{};
	struct Actor
	{
		MeshBinding mesh;
		void* actor{};
		Clock::time_point retry{};
		int physicalFrame = -1;
		float lastTime = -1.f;
		Settings applied{};
		std::string lastMotion, error;
	};
	inline std::unordered_map<uint64_t,std::unique_ptr<Actor>> actors;
	inline std::unordered_map<std::string,bool> clipVerified;

	inline void Warn(const std::string& info)
	{
		if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][SleeveVolumeTrial] %s",info.c_str());
	}

	inline bool Release(uint64_t token)
	{
		const auto it = actors.find(token);
		if (it == actors.end()) return true;
		std::string error;
		if (!it->second->mesh.Restore(error))
		{
			Warn("restore_failed " + error);
			return false;
		}
		if (it->second->lastTime >= 0.f && g_hostContext.logInfo)
			g_hostContext.logInfo("[GakuMotion][SleeveVolumeTrial] restored actor=%llu",static_cast<unsigned long long>(token));
		actors.erase(it);
		return true;
	}

	inline bool ReleaseAll()
	{
		bool ok = true;
		for (auto it=actors.begin(); it!=actors.end();)
		{
			const auto token = it->first;
			++it;
			if (!Release(token)) ok = false;
		}
		return ok;
	}

	inline void PollSettings(const GakuMotion::Core& core)
	{
		const auto now = Clock::now();
		if (now<nextPoll || core.configRoot.empty()) return;
		nextPoll=now+std::chrono::milliseconds(200);
		std::ifstream input(GakuMotion::MotionPathFromUtf8(core.configRoot + "/sleeve-volume-trial.txt"));
		Settings parsed;
		std::string mode,extra;
		input.imbue(std::locale::classic());
		if (input>>mode)
		{
			if (mode=="edge3" && !(input>>extra)) parsed.mode=Mode::Edge3;
			if (mode=="hybrid" && (input>>parsed.volume>>parsed.smooth) &&
				std::isfinite(parsed.volume) && std::isfinite(parsed.smooth) &&
				parsed.volume>=0.f && parsed.volume<=1.f && parsed.smooth>=0.f && parsed.smooth<=1.f &&
				!(input>>extra))
				parsed.mode=Mode::Hybrid;
		}
		std::ifstream upperInput(GakuMotion::MotionPathFromUtf8(core.configRoot + "/sleeve-upper-twist-trial.txt"));
		parsed.upperTwist=static_cast<bool>(upperInput>>mode) && mode=="on" && !(upperInput>>extra);
		if (parsed==settings) return;
		settings=parsed;
		if (g_hostContext.logInfo)
			g_hostContext.logInfo("[GakuMotion][SleeveVolumeTrial] settings mode=%d volume=%.6f smooth=%.6f upper_twist=%d",
				static_cast<int>(settings.mode),settings.volume,settings.smooth,settings.upperTwist);
	}

	inline bool PrepareUpperTwist(const GakuMotion::Core& core)
	{
		if (!upperTwistWeights.empty()) return true;
		if (Clock::now()<retryUpperTwist) return false;
		retryUpperTwist=Clock::now()+std::chrono::seconds(5);
		const auto donor=std::find(asset.boneNames.begin(),asset.boneNames.end(),"RightForeArm_H");
		if (donor==asset.boneNames.end()) return false;
		const auto& armBind=binds[rightJoint[0]];
		const auto& elbowBind=binds[rightJoint[1]];
		Vec3 restElbow{};
		if (!InverseSkinOffset(elbowBind,Origin(elbowBind)*-1.f,restElbow) ||
			!Axis({},armBind.Apply(restElbow),upperTwistAxis))
		{
			Warn("upper_twist_bind_axis_invalid");
			return false;
		}
		std::string error;
		if (!LoadUpperTwistWeights(GakuMotion::MotionPathFromUtf8(core.configRoot + "/sleeve-upper-twist.gktwist"),
			asset,upperTwistWeights,error))
		{
			Warn("upper_twist_asset_unavailable "+error);
			return false;
		}
		upperTwistDonor=static_cast<size_t>(donor-asset.boneNames.begin());
		return true;
	}

	inline float UpperTwistStrength(const Motion& motion,float frame)
	{
		// Only the archived Getcha! excerpt has been validated. Ease in and out
		// inside that window, leaving all other frames at the existing result.
		if (!settings.upperTwist || motion.title!="Getcha!" || !std::isfinite(frame))
			return 0.f;
		return Ease((frame-629.f)/2.f)*Ease((639.f-frame)/2.f);
	}

	inline bool Prepare(const GakuMotion::Core& core)
	{
		if (assetReady) return true;
		if (Clock::now()<retryAsset) return false;
		std::string error;
		retryAsset=Clock::now()+std::chrono::seconds(5);
		if (!LoadAsset(GakuMotion::MotionPathFromUtf8(core.configRoot + "/sleeve-volume.gkslv"),asset,error))
		{
			Warn("asset_unavailable "+error);
			return false;
		}
		const size_t count=asset.positions.size()/3;
		const auto n=asset.boneNames.size();
		for (size_t i=0;i<rightJoint.size();++i)
		{
			const char* name=std::array<const char*,3>{"RightArm","RightForeArm","RightHand"}[i];
			const auto found=std::find(asset.boneNames.begin(),asset.boneNames.end(),name);
			if (found==asset.boneNames.end()) return false;
			rightJoint[i]=static_cast<size_t>(found-asset.boneNames.begin());
		}
		original.assign(count,{});
		binds.resize(n);
		for (size_t i=0;i<n;++i)
			std::copy_n(asset.bindPoses.begin()+i*16,12,binds[i].m.begin());
		std::vector<Vertex> edge(count);
		for (size_t i=0;i<count;++i)
		{
			auto& v=original[i];
			v.bind={asset.positions[3*i],asset.positions[3*i+1],asset.positions[3*i+2]};
			float helperWeight=0.f;
			for (size_t k=0;k<4;++k)
			{
				v.slots[k]=static_cast<uint16_t>(asset.originalSlots[4*i+k]);
				v.weights[k]=asset.weights[4*i+k];
				if (asset.boneNames[v.slots[k]].ends_with("ForeArm_H")) helperWeight+=v.weights[k];
			}
			v.weld=asset.weld[i];
			v.volumeMask=asset.volumeMask[i];
			v.smoothMask=asset.smoothMask[i];
			v.forearmAnchor=helperWeight>=1.f-1.e-7f;
			edge[i]=v;
			for (size_t k=0;k<4;++k) edge[i].slots[k]=static_cast<uint16_t>(asset.edgeSlots[i*4+k]);
		}
		std::vector<Triangle> triangles;
		triangles.reserve(asset.indices.size()/3);
		for (size_t i=0;i<asset.indices.size();i+=3)
			triangles.push_back({asset.indices[i],asset.indices[i+1],asset.indices[i+2]});
		assetReady=kernel.Prepare(edge,triangles);
		if (!assetReady) Warn("invalid_kernel_input");
		return assetReady;
	}

	inline bool CheckedClip(const std::filesystem::path& path,const std::string& expected)
	{
		const auto key=path.u8string();
		const std::string name(key.begin(),key.end());
		if (const auto old=clipVerified.find(name);old!=clipVerified.end()) return old->second;
		std::error_code ec;
		const auto length=std::filesystem::file_size(path,ec);
		bool match=false;
		if (!ec && length>32 && length<64*1024*1024)
		{
			std::vector<uint8_t> bytes(static_cast<size_t>(length));
			std::ifstream input(path,std::ios::binary);
			if (input.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size())))
				match=::WristMeshProbe::HashMeshIdentity(bytes)==expected;
		}
		clipVerified.emplace(name,match);
		if (!match) Warn("clip_hash_mismatch "+name);
		return match;
	}

	inline void* FindRenderer(GakuMotion::Core& core,void* actor)
	{
		using namespace ShoeMeshProbe;
		if (!available) Resolve(g_gameAssembly,"");
		if (!available) return nullptr;
		Pin pinned(actor), volumeType(api.typeObject(api.classType(rendererClass)));
		if (!pinned.Get() || !volumeType.Get()) return nullptr;
		bool inactive=false;
		void* args[]={volumeType.Get(),&inactive};
		std::string error;
		Pin renderers(Invoke(getComponents,pinned.Get(),args,error));
		const auto count=renderers.Get() && error.empty() ? ArrayLength(renderers.Get()) : 0;
		if (count>64) return nullptr;
		void* selected=nullptr;
		for (int i=0; i<static_cast<int>(count); ++i)
		{
			Pin renderer(Element(renderers.Get(),i,error));
			if (!error.empty()) return nullptr;
			if (!renderer.Get() || !WristMeshProbe::Active(renderer.Get()) || Name(renderer.Get())!=asset.meshName) continue;
			Pin mesh(Invoke(getSharedMesh,renderer.Get(),nullptr,error));
			int vertices{};
			if (!mesh.Get() || Name(mesh.Get())!=asset.meshName ||
				!Primitive(getVertexCount,mesh.Get(),0x08,&vertices,error) ||
				vertices!=static_cast<int>(original.size())) continue;
			const auto identity=WristMeshProbe::ReadCostumeIdentity(core,pinned.Get(),renderer.Get());
			if ((!identity.costumeAssetId.empty() && identity.costumeAssetId!=asset.assetId) ||
				(!identity.builtBodyAsset.empty() && identity.builtBodyAsset!=asset.bodyName) || selected) return nullptr;
			selected=renderer.Get();
		}
		// Binding additionally proves the archive by comparing actual BakeMesh.
		return selected;
	}

	inline bool Apply(Actor& state,const Motion& motion,float at,float upperStrength,std::string& error)
	{
		std::vector<Matrix> posed;
		if (!state.mesh.ReadPose(posed,error) || posed.size()!=binds.size()) return false;
		std::vector<Matrix> skin;
		skin.reserve(binds.size()+asset.recipes.size());
		for (size_t i=0;i<binds.size();++i) skin.push_back(Compose(posed[i],binds[i]));
		const auto shoulder=Origin(posed[rightJoint[0]]), elbow=Origin(posed[rightJoint[1]]), wrist=Origin(posed[rightJoint[2]]);
		Vec3 upper{},lower{};
		if (!Axis(shoulder,elbow,upper) || !Axis(elbow,wrist,lower)) {error="arm axis collapsed";return false;}
		const float f=at*motion.sourceFps;
		std::array<float,2> phase{};
		if (!motion.Sample(f,phase)) {error="source twist phase unavailable";return false;}
		const bool useVolume=settings.mode!=Mode::Off;
		std::vector<Vec3> target,edgeLinear;
		if (useVolume)
		{
			const auto angle=Edge3Angles(phase[0],phase[1]);
			for (const auto& recipe:asset.recipes)
			{
				const bool proximal=recipe.axis==0;
				const auto spin=AxisRotation(proximal?shoulder:elbow,proximal?upper:lower,
					angle[recipe.axis]*recipe.station);
				skin.push_back(Compose(spin,skin[recipe.donor]));
			}
			const float strength=settings.mode==Mode::Hybrid ? settings.volume : 0.f;
			const float smooth=settings.mode==Mode::Hybrid ? settings.smooth : 0.f;
			if (!kernel.Evaluate(skin,strength,smooth,target,edgeLinear))
			{
				error="native volume kernel could not solve the observed matrices";
				return false;
			}
		}
		Matrix upperTwistSkin{};
		if (upperStrength>0.f)
		{
			const auto& arm=posed[rightJoint[0]];
			Vec3 axis{};
			if (!Axis(shoulder,arm.Apply(upperTwistAxis),axis))
			{
				error="upper twist axis collapsed";
				return false;
			}
			// A pivot anywhere on this line has the same skin transform as the
			// in-chain Blender bone. Read the pose without writing its hierarchy.
			upperTwistSkin=Compose(AxisRotation(shoulder,axis,.8f*phase[0]),skin[rightJoint[0]]);
		}
		std::vector<Vec3> newBind(original.size());
		size_t changed=0;
		float maxShift=0;
		for (size_t i=0;i<original.size();++i)
		{
			const auto& vertex=original[i];
			newBind[i]=vertex.bind;
			const float transfer=upperStrength>0.f ? upperStrength*upperTwistWeights[i] : 0.f;
			if ((!useVolume || vertex.forearmAnchor) && transfer<=0.f) continue;
			const auto affine=LinearDeform(vertex,skin);
			Vec3 delta{};
			if (useVolume && !vertex.forearmAnchor)
				delta=target[i]-affine.Apply(vertex.bind);
			if (transfer>0.f)
			{
				// Apply the weight transfer to the position already prepared by
				// the volume trial, then upload through the original four slots.
				Vec3 volumeOffset{};
				if (Dot(delta,delta)>=1.e-14f && !InverseSkinOffset(affine,delta,volumeOffset))
				{
					error="singular original skin transform";
					return false;
				}
				const auto p=vertex.bind+volumeOffset;
				delta+=(upperTwistSkin.Apply(p)-skin[upperTwistDonor].Apply(p))*transfer;
			}
			const float square=Dot(delta,delta);
			if (square<1.e-14f) continue;
			Vec3 inverse{};
			if (!InverseSkinOffset(affine,delta,inverse))
			{
				error="singular original skin transform";
				return false;
			}
			++changed;
			maxShift=(std::max)(maxShift,std::sqrt(square));
			newBind[i]=vertex.bind+inverse;
		}
		if (!state.mesh.Apply(newBind,error)) return false;
		if ((state.lastTime<0.f || state.applied!=settings || state.lastTime!=at) && g_hostContext.logInfo &&
		    (state.lastTime<0.f || state.applied!=settings || std::abs(state.lastTime-at)>.09f))
			g_hostContext.logInfo("[GakuMotion][SleeveVolumeTrial] applied mode=%d frame=%.3f changed=%zu max_pose_mm=%.4f upper_twist=%.4f",
				static_cast<int>(settings.mode),f,changed,maxShift*1000.f,upperStrength);
		return true;
	}

	inline void Tick(GakuMotion::Core& core,void* actor,int frame)
	{
		if (!ProtectionOnUnityThread()) return;
		PollSettings(core);
		if ((settings.mode==Mode::Off && !settings.upperTwist) || !core.InjectionAllowed() ||
			core.player.state==GakuMotion::PlaybackState::Stopped)
		{
			if (!actors.empty()) ReleaseAll();
			return;
		}
		const auto* entry=core.sceneActorRegistry.Find(actor);
		if (!entry || entry->character!="hski" || !entry->token || !Prepare(core)) return;
		auto* track=core.PlayerForActor(actor);
		if (!track && !core.formation.active) track=&core.player;
		if (!track || track->controller.footPoseWriteStamp.actor!=actor)
		{
			Release(entry->token);
			return;
		}
		const auto motion=std::find_if(asset.motions.begin(),asset.motions.end(),[&](const auto& item) {
			return GakuMotion::MotionPathFromUtf8(track->currentMotionDir).filename()==GakuMotion::MotionPathFromUtf8(item.title);
		});
		if (motion==asset.motions.end() ||
			!CheckedClip(GakuMotion::MotionPathFromUtf8(track->CurrentSlotDirectory())/"motion.gkclip",motion->clipHash))
		{
			Release(entry->token);
			return;
		}
		const float at=track->MotionSourceTime();
		float upperStrength=UpperTwistStrength(*motion,at*motion->sourceFps);
		if (upperStrength>0.f && !PrepareUpperTwist(core)) upperStrength=0.f;
		if (settings.mode==Mode::Off && upperStrength<=0.f)
		{
			Release(entry->token);
			return;
		}
		auto& slot=actors[entry->token];
		if (!slot) slot=std::make_unique<Actor>();
		auto& state=*slot;
		state.actor=actor;
		if (state.physicalFrame==frame && frame>=0 && state.lastTime==at && state.applied==settings) return;
		if (Clock::now()<state.retry) return;
		std::string error;
		if (!state.mesh.Ready())
		{
			auto* renderer=FindRenderer(core,actor);
			if (!renderer || !state.mesh.Bind(renderer,asset,error))
			{
				if (error.empty()) error="matching renderer unavailable";
				if (error!=state.error) Warn("bind_failed "+error);
				state.error=error;
				state.retry=Clock::now()+std::chrono::seconds(2);
				return;
			}
		}
		if (!Apply(state,*motion,at,upperStrength,error))
		{
			if (error!=state.error) Warn("apply_failed "+error);
			state.error=error;
			state.retry=Clock::now()+std::chrono::seconds(2);
			std::string restoreError;
			if (!state.mesh.Restore(restoreError)) Warn("restore_after_apply_failed "+restoreError);
			state.lastTime=-1.f;
			return;
		}
		state.physicalFrame=frame;
		state.lastTime=at;
		state.applied=settings;
		state.error.clear();
	}
}
