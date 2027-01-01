// Adapted from 54yq/GakuMotion 83fe53e (MIT). See THIRD_PARTY_NOTICES.md.
namespace PerformanceEffects {
    using namespace GakuMotion;
    using DofRender = bool (*)(void*,void*,void*,void*,void*,void*);
    using Paraffin = bool (*)(void*,float,const void*);
    inline DofRender originalDofRender{};
    inline Paraffin originalParaffin{};
    inline std::atomic<void*> dofCamera{};
    inline std::atomic<int> dofCameraOffset{-1};
    inline std::atomic<bool> skipParaffin{};
    inline bool dofRenderInstalled{}, dofRenderAttempted{}, triedParaffin{};
    inline bool DofRenderDetour(void* self,void* cmd,void* src,void* dest,void* data,void* method) {
        auto expected=dofCamera.load();
        const int offset=dofCameraOffset.load();
        void* rendered{};
        if (expected && data && offset>=0) std::memcpy(&rendered,static_cast<char*>(data)+offset,sizeof(rendered));
        const bool skip=expected && expected==rendered && !Core::Instance().injectionPolicy.Read().captureDepth;
        return InvokeDofRender(skip,originalDofRender,self,cmd,src,dest,data,method);
    }
    inline bool ParaffinDetour(void* self,float ratio,const void* method) {
        if (skipParaffin.load() && CameraBridge::OnUnityThread() &&
            !Core::Instance().injectionPolicy.Read().captureDepth) return false;
        return originalParaffin(self,ratio,method);
    }
	inline bool InstallIndependentDof()
	{
		if (dofRenderInstalled) return true;
		if (dofRenderAttempted || !CameraBridge::OnUnityThread() || !g_gameAssembly) return false;
		dofRenderAttempted = true;
		const auto api = GroundShadowProbeBootstrap::Resolve(g_gameAssembly);
		void* pass = FindClass("Unity.RenderPipelines.Universal.Runtime.dll", "VL.Rendering.Internal", "VLPostProcessPass");
		void* cmd = FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "CommandBuffer");
		void* rt = FindClass("Unity.RenderPipelines.Core.Runtime.dll", "UnityEngine.Rendering", "RTHandle");
		void* cameraData = FindClass("Unity.RenderPipelines.Universal.Runtime.dll", "UnityEngine.Rendering.Universal", "CameraData");
		if (!pass || !cmd || !rt || !cameraData) return false;
		auto* cameraClass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Camera");
		auto* cameraField = api.field ? api.field(cameraData, "camera") : nullptr;
		auto* cameraType = cameraField && api.fieldType ? api.fieldType(cameraField) : nullptr;
		if (cameraClass && cameraType && api.method.classFromType && api.method.classFromType(cameraType) == cameraClass &&
			api.fieldFlags && !(api.fieldFlags(cameraField) & 0x10) && api.fieldOffset && api.valueSize)
		{
			uint32_t alignment = 0;
			const int size = api.valueSize(cameraData, &alignment);
			const int offset = api.fieldOffset(cameraField) - static_cast<int>(2 * sizeof(void*));
			if (offset >= 0 && size >= static_cast<int>(sizeof(void*)) && offset <= size - static_cast<int>(sizeof(void*)))
				dofCameraOffset.store(offset, std::memory_order_release);
		}
		const void* method = api.method.Find(pass, "DoVLDOF", false, {0x02},
			{{0x12, cmd}, {0x12, rt}, {0x12, rt}, {0x11, cameraData, true}});
		void* target = method ? GroundShadowProbeBootstrap::MethodPointer(method) : nullptr;
		if (!target)
		{
			if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][LiveDoF] exact render signature unavailable; no hook installed");
			return false;
		}
		dofRenderInstalled = CameraBridge::InstallHook("Live DoVLDOF", target, reinterpret_cast<void*>(&DofRenderDetour),
		                                 reinterpret_cast<void**>(&originalDofRender));
		if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][LiveDoF] independent render hook installed=%d", int(dofRenderInstalled));
		return dofRenderInstalled;
    }

    // Probe once. Never acquire a lease on panel open or fall back to a private hook.
    inline bool ParaffinAvailable(bool requestSuppression) {
        if (!host::active || !host::hooks.acquire) return false;
        if (triedParaffin) return originalParaffin != nullptr;
        static auto target = []() -> void* {
            auto cls=FindClass("Unity.RenderPipelines.Universal.Runtime.dll","VL.Rendering","VLParaffin");
            auto method=cls ? StageLoader::metadata.Find(cls,"IsValidAspect",false,{0x02},{{0x0c}}) : nullptr;
            return method ? GroundShadowProbeBootstrap::MethodPointer(method) : nullptr;
        }();
        if (!target) return false;
        if (!requestSuppression) return true;
        triedParaffin=true;
        return CameraBridge::InstallHook("VLParaffin.IsValidAspect",target,
            reinterpret_cast<void*>(&ParaffinDetour),reinterpret_cast<void**>(&originalParaffin)) && originalParaffin;
    }
    // A short, opt-in trial on one freshly observed Live actor, never a roster takeover.
    inline ActorGraphRuntime::NativeActorGraph trial;
    inline std::chrono::steady_clock::time_point trialUntil{};
    inline uintptr_t trialOwner{};
    inline int trialScene{};
    inline bool StopTrial() {
        auto& c=Core::Instance();
        if (!c.effects.clockTrial) return true;
        if (!trial.Release()) return false;
        c.effects.clockTrial=false;
        trial={};
        return true;
    }
    inline void TryTrialActor(void* actor) {
        auto& c=Core::Instance();
        if (!c.effects.clockTrial || trial.owned || trial.originalSuspended || trial.builderPin || !actor || !StageLoader::componentGo ||
            !g_sceneOwner.Valid() || g_sceneOwner.presenterIdentity!=trialOwner ||
            g_sceneOwner.sceneHandle!=trialScene || !c.performancePanel.paused ||
            c.injectionPolicy.Read().captureDepth || !capture::LiveAutoPhotoIdle() ||
            !CameraBridge::IsAlive(actor)) return;
        auto* go=StageLoader::Invoke(StageLoader::componentGo,actor);
        if (!go || StageLoader::SceneOfFreshGo(go)!=trialScene) return;
        double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (!ActorGraphRuntime::Bind(actor,trial) || trial.clock.Read(trial.clock.playing,true)!=0 || !trial.Start(actor,now)) {
            c.performancePanel.notice="角色图未确认暂停或不可用";
            StopTrial();
        }
    }
    inline bool Modified() { return Core::Instance().effects.clockTrial || dofCamera.load() || skipParaffin.load() || LiveWindOverride::lease.active; }
    inline bool Release() {
        if (!StopTrial()) return false;
        dofCamera=nullptr;
        skipParaffin=false;
        auto& lease=LiveWindOverride::lease;
        if (!lease.active) return true;
        if (g_sceneOwner.Valid() && !lease.Matches(g_sceneOwner.presenterIdentity,g_sceneOwner.sceneHandle,lease.instance)) {
            LiveWindOverride::Release();
            return true;
        }
        return LiveWindOverride::Restore(lease.owner,lease.scene);
    }
		struct ActorStart { Vector3 world; Quaternion rotation; float heading; };
		static bool ReadActorStart(GakuMotion::MotionPlayer& p, ActorStart& out)
		{
				auto& c = p.controller;
				const auto it = c.bindings.find(c.targetActor);
				if (!c.targetActor || it == c.bindings.end() || !it->second.bindPoseCaptured ||
				    !it->second.actorTransform || !c.fnGetWorldPosition || !c.fnGetWorldRotation || p.clip.root_positions.empty()) return false;
				const auto& b = it->second;
				float pos[3]{NAN,NAN,NAN}, q[4]{NAN,NAN,NAN,NAN};
				c.fnGetWorldPosition(b.actorTransform, pos); c.fnGetWorldRotation(b.actorTransform, q);
				const float n = q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3];
				if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2]) || !std::isfinite(n) || n < 1e-8f) return false;
				const float inv = 1.0f / std::sqrt(n);
				out.rotation = Quaternion(q[0]*inv, q[1]*inv, q[2]*inv, q[3]*inv);
				const Vector3 forward = out.rotation.Rotate({0,0,1});
				if (!std::isfinite(forward.x) || !std::isfinite(forward.z) || forward.x*forward.x + forward.z*forward.z < 1e-8f) return false;
				out.heading = std::atan2(forward.x, forward.z) * (180.0f / 3.14159265358979323846f);
				Vector3 r = p.clip.root_positions.front();
				if (!b.compensatedRootY.empty()) r.y = b.compensatedRootY.front();
				const Vector3 local{(b.clipGroundAnchored ? 0.f : b.restRootPos.x) + r.x,
					(b.clipGroundAnchored ? 0.0f : b.restRootPos.y) + r.y + b.groundLift +
					(c.rootHeightCalibrationEnabled ? b.calibratedRootHeight : 0.0f), (b.clipGroundAnchored ? 0.f : b.restRootPos.z) + r.z};
				if (c.referenceAnchorActive) {
                    out.rotation = c.referenceAnchorRot;
                    out.heading = 0;
                    out.world = c.referenceAnchorPos + out.rotation.Rotate(local + c.initialPositionOffset);
                } else out.world = Vector3{pos[0],pos[1],pos[2]} + out.rotation.Rotate(local) + c.initialPositionOffset;
				if (c.HasHandoffOrigin(b))
					out.world = c.handoffOrigin.standing + out.rotation.Rotate({0.f,local.y,0.f}) + c.PlacementOffset(b);
				return std::isfinite(out.world.x) && std::isfinite(out.world.y) && std::isfinite(out.world.z);
		}


    inline bool Align(Core& c, uint64_t onlyToken = 0) {
        auto* first=c.TrackForSlot(0);
        ActorStart main{};
        Vector3 origin{};
        if (!first || !first->clip.IsLocalDeltaStream() || !ReadActorStart(*first,main) ||
            !csharp_import::ReadFormationOrigin(first->CurrentSlotDirectory(),origin)) return false;
        const auto yaw=c.formation.slots[0].yawDegrees;
        const auto basis=main.rotation * Quaternion::FromEulerDegreesXYZ(0,yaw,0);
        struct Placement { int slot; Vector3 offset; float angle; };
        std::vector<Placement> plan;
        for (const auto& s:c.formation.slots) {
            if (!s.slotIndex || !s.occupied || (onlyToken && s.actorToken != onlyToken)) continue;
            auto* track=c.TrackForSlot(s.slotIndex);
            if (!track) continue;
            ActorStart start{};
            Vector3 source{};
            if (!track->clip.IsLocalDeltaStream() || !ReadActorStart(*track,start) ||
                !csharp_import::ReadFormationOrigin(track->CurrentSlotDirectory(),source)) continue;
            auto delta=main.world+basis.Rotate(source-origin)-start.world;
            if (track->controller.referenceAnchorActive) delta=start.rotation.Inverse().Rotate(delta);
            const auto offset=s.offset+delta;
            if (!(std::abs(offset.x)<=256 && std::abs(offset.y)<=256 && std::abs(offset.z)<=256)) continue;
            plan.push_back({s.slotIndex,offset,main.heading+yaw-start.heading});
        }
        for (const auto& update:plan) c.SetSlotOffset(update.slot,update.offset,update.angle);
        return !plan.empty();
    }
}
