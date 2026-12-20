	GakuMotion::live_takeover::RuntimeAccess LiveRuntimeAccess()
	{
		return {g_faceRuntime.objectClass, g_faceRuntime.findField, g_faceRuntime.fieldType,
			g_faceRuntime.fieldFlags, g_faceRuntime.typeCode, StageLoader::metadata.classFromType,
			g_faceRuntime.readField, g_faceRuntime.invoke, g_safeBones.unbox};
	}

#if __has_include("GkLiveTransport.inl")
#include "GkLiveTransport.inl"
#endif
namespace LiveRuntime
{
    using namespace GakuMotion::injection;
    inline std::atomic<bool> active{};
    inline uintptr_t token{};
    inline int handle{};
    inline bool ownsPause{}, releasing{}, held{};

    inline Context Tick(const SceneOwnerRuntime::Observation& sample, const std::string& name, bool shutdown=false)
    {
        using namespace GakuMotion::live_takeover;
        auto& core = GakuMotion::Core::Instance();
        const auto& owner = sample.owner;
        DWORD pid{};
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        const bool down = pid == GetCurrentProcessId() && (GetAsyncKeyState(VK_CONTROL)&0x8000)
            && (GetAsyncKeyState(VK_MENU)&0x8000) && (GetAsyncKeyState(VK_F9)&0x8000);
        auto& panel = core.performancePanel;
        const bool same = owner.Valid() && panel.owner == owner.presenterIdentity && panel.scene == owner.sceneHandle;
        const bool request = same && panel.Is("takeover") && (panel.value != 0) != bool(token);
        const bool toggle = (down && !held) || request;
        held = down;
        const auto trialNow=std::chrono::steady_clock::now();
        if (core.effects.clockTrial && (!same || shutdown || toggle || !panel.paused || !panel.viewing ||
            trialNow>=PerformanceEffects::trialUntil || panel.dispatch || core.injectionPolicy.Read().captureDepth ||
            !GakuMotion::capture::LiveAutoPhotoIdle() || !g_activeSceneVerified || !sample.livePresenter)) {
            if (!PerformanceEffects::StopTrial()) return Context::Unknown;
            panel.notice="角色时钟试验已结束";
        }
        if (token && (owner.ReplacedBy({true,token,handle,true,OwnerRole::Live,false}) ||
            (!owner.Valid() && SceneOwnerRuntime::ConfirmedUnloaded(handle))))
        {
            active = ownsPause = releasing = false;
            token = 0;
        }
        if (!g_activeSceneVerified || !owner.Valid() || owner.role != OwnerRole::Live ||
            !sample.livePresenter || (name != "Live" && name.rfind("env_3d_live_",0)!=0))
            return sample.context;
        const auto policy = core.injectionPolicy.Read();
        if (request && !token && panel.viewing && !shutdown) panel.sessionEnabled = true;
        const bool panelSession = same && panel.sessionEnabled;
#if __has_include("GkLiveTransport.inl")
        LiveTransport::Tick(sample,LiveRuntimeAccess(),shutdown || toggle || token || !policy.captureHooksReady ||
            policy.captureDepth || !GakuMotion::capture::LiveAutoPhotoIdle());
#endif
        if (same && panel.Is("clockTrial") && panel.value && !token && !shutdown && !toggle &&
            panel.viewing && panel.paused && policy.captureHooksReady && !policy.captureDepth &&
            GakuMotion::capture::LiveAutoPhotoIdle() && !GakuMotion::VisualHandoff::Requested()) {
            PerformanceEffects::trialOwner=owner.presenterIdentity;
            PerformanceEffects::trialScene=owner.sceneHandle;
            PerformanceEffects::trialUntil=trialNow+std::chrono::seconds(3);
            core.effects.clockTrial=true;
            panel.notice="角色时钟试验 · 3 s";
        }
        if (!token && (!toggle || shutdown || !(core.config.liveEnableTakeover || panelSession))) return Context::Unknown;
        if (!policy.captureHooksReady || policy.captureDepth || !GakuMotion::capture::LiveAutoPhotoIdle())
            return Context::Unknown;
        auto access = LiveRuntimeAccess();
        void* scene = sample.livePresenter;
        if (!g_liveViewingGate.Allows(g_liveApi,access,scene)) return Context::Unknown;
        auto observed = Observe(g_liveApi,access,scene);
        if (!observed.confirmed) return Context::Unknown;
        panel.time=observed.time;
        panel.duration=observed.duration;
        panel.paused=observed.paused;
        if (!token)
        {
            if (!observed.paused && !SetPaused(g_liveApi,access,scene,true)) return Context::Unknown;
            ownsPause = !observed.paused;
            token = owner.presenterIdentity;
            handle = owner.sceneHandle;
            active = true;
        }
        else if (toggle || shutdown || !(core.config.liveEnableTakeover || panelSession) || !observed.paused) releasing = true;
        if (releasing)
        {
            RevokeProtectedInjection();
            if (g_capturePhysicsUnconfirmed || (ownsPause && observed.paused &&
                !SetPaused(g_liveApi,access,scene,false))) return Context::Unknown;
            active = ownsPause = releasing = false;
            token = 0;
            panel.sessionEnabled = false;
            return Context::Unknown;
        }
        return LiveTakeoverContext(owner,token,handle,true,true,true,true);
    }
}
