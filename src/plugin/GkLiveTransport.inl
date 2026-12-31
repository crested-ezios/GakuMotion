// Included by the optional Live viewing guard on the Unity thread.
namespace LiveTransport
{
    template<class T>
    inline bool Read(const void* method, void* object, T& value)
    {
        if (!method || !object || !g_faceRuntime.invoke || !g_safeBones.unbox) return false;
        void* ex = nullptr;
        void* boxed = g_faceRuntime.invoke(method, object, nullptr, &ex);
        void* raw = boxed && !ex ? g_safeBones.unbox(boxed) : nullptr;
        if (!raw) return false;
        std::memcpy(&value, raw, sizeof(value));
        return true;
    }

    struct Fitters
    {
        void* fitterClass{};
        void* fitter{};
        const void* getRatio{};
        unsigned count{};
        float ratio{};
    };

    inline Fitters FindFitters(int ownerScene)
    {
        if (!ownerScene || !g_gameAssembly) return {};
        const auto md = StageLoader::metadata;
        void* viewClass = FindClass("Assembly-CSharp.dll", "Campus.Live", "LiveSceneContentView");
        void* fitterClass = FindClass("UnityEngine.UI.dll", "UnityEngine.UI", "AspectRatioFitter");
        if (!viewClass || !fitterClass || !il2cpp_class_get_type || !il2cpp_type_get_object ||
            !StageLoader::findAll || !StageLoader::componentGo || !StageLoader::goScene || !StageLoader::arrayLength ||
            !StageLoader::newHandle || !StageLoader::freeHandle || !g_faceRuntime.findField || !g_faceRuntime.fieldType ||
            !g_faceRuntime.fieldFlags || !g_faceRuntime.typeCode || !g_faceRuntime.readField || !md.classFromType) return {};
        void* field = g_faceRuntime.findField(viewClass, "_aspectRatioFitter");
        void* fieldType = field ? g_faceRuntime.fieldType(field) : nullptr;
        const void* getRatio = md.Find(fitterClass, "get_aspectRatio", false, {0x0c}, {});
        if (!fieldType || (g_faceRuntime.fieldFlags(field) & 0x10) || g_faceRuntime.typeCode(fieldType) != 0x12 ||
            md.classFromType(fieldType) != fitterClass || !getRatio) return {};
        void* type = il2cpp_class_get_type(viewClass);
        void* typeObject = type ? il2cpp_type_get_object(type) : nullptr;
        bool includeInactive = false; void* args[]{typeObject, &includeInactive};
        void* array = typeObject ? StageLoader::Invoke(StageLoader::findAll, nullptr, args) : nullptr;
        auto pin = array ? StageLoader::newHandle(array, false) : 0;
        if (!pin) return {};
        struct Release { StageLoader::Handle pin; ~Release() { StageLoader::freeHandle(pin); } } release{pin};
        const uintptr_t count = StageLoader::arrayLength(array);
        if (count > 128) return {};
        auto items = reinterpret_cast<void**>(static_cast<char*>(array) + 32);
        Fitters result{fitterClass, nullptr, getRatio};
        for (uintptr_t i = 0; i < count; ++i) {
            void* view = items[i];
            void* go = view ? StageLoader::Invoke(StageLoader::componentGo, view) : nullptr;
            if (!go || StageLoader::SceneOfFreshGo(go) != ownerScene) continue;
            void* fitter = nullptr; g_faceRuntime.readField(view, field, &fitter);
            float current = 0;
            if (fitter && CameraBridge::IsAlive(fitter) && Read(getRatio, fitter, current) && std::isfinite(current)) {
                result.fitter = fitter;
                result.ratio = current;
                ++result.count;
            }
        }
        return result;
    }

    inline bool Invoke(const void* method, void* object, void* argument)
    {
        if (!method || !object || !g_faceRuntime.invoke) return false;
        void* exception = nullptr;
        void* args[]{argument};
        g_faceRuntime.invoke(method, object, argument ? args : nullptr, &exception);
        return exception == nullptr;
    }


    inline GakuMotion::live_takeover::AspectLifecycle aspectSession;

    inline bool LiveAspectActive(void* presenter, const GakuMotion::live_takeover::RuntimeAccess& access)
    {
        if (aspectSession.exited) return false;
        static void* modelClass = FindClass("Assembly-CSharp.dll","Campus.Live","LiveSceneModel");
        void* model = GakuMotion::live_takeover::SceneField(g_liveApi,access,presenter,"_sceneModel",modelClass);
        if (!model) return false;
        static void* endField = g_faceRuntime.InstanceField(model,"<IsEndLive>k__BackingField",0x02);
        static void* skipField = g_faceRuntime.InstanceField(model,"<IsSkipLive>k__BackingField",0x02);
        static void* confirmField = g_faceRuntime.InstanceField(model,"<IsSkipLiveConfirm>k__BackingField",0x02);
        if (!endField || !skipField || !confirmField || !access.readField) return false;
        bool ended{}, skipped{}, confirming{};
        access.readField(model,endField,&ended);
        access.readField(model,skipField,&skipped);
        access.readField(model,confirmField,&confirming);
        const bool allowed = aspectSession.Allows(true,ended,skipped,confirming);
        if (aspectSession.exited && g_hostContext.logInfo)
            g_hostContext.logInfo("[GakuMotion][LiveAspect] native handoff end=%d skip=%d; camera released",
                int(ended),int(skipped));
        return allowed;
    }

    using GakuMotion::live_aspect::Projection;
    using GakuMotion::live_aspect::LensSample;
    inline constexpr float nativeAspect = 2.35f, previewAspect = 16.f/9.f;
    inline uintptr_t renderOwner{};
    inline int renderScene{};
    inline StageLoader::Handle projected{};
    inline Projection original{}, written{};
    inline bool explicitWide{}, physical{}, displaced{};
    inline unsigned lensFrames{};
    inline float nativeSensorAspect{};
    inline const void *getMatrix{}, *setMatrix{}, *resetMatrix{}, *getAspect{}, *stereo{},
        *getPhysical{}, *setPhysical{}, *getSensor{}, *getFocal{};

#include "GkLiveMovieCanvases.inl"

    inline LensSample ReadLens(void* camera)
    {
        LensSample lens{};
        if (!Read(getSensor,camera,lens.sensor) || !Read(getFocal,camera,lens.focal)) return {};
        return lens;
    }

    inline void EndLens(void*, void* camera, uint32_t) noexcept
    {
        if (!CameraBridge::OnUnityThread() || !projected) return;
        void* target = SceneOwnerRuntime::handleTarget(projected);
        if (camera && target && target != camera) return;
        if (target && CameraBridge::IsAlive(target)) {
            Projection actual{};
            if (!Read(getMatrix,target,actual)) return;
            if (actual == written) {
                if (lensFrames == 1 && g_hostContext.logInfo)
                    g_hostContext.logInfo("[GakuMotion][LiveAspect] render end x=%.5f y=%.5f",actual[0],actual[5]);
                if (explicitWide) {
                    if (!Invoke(setMatrix,target,original.data())) return;
                } else {
                    if (!Invoke(resetMatrix,target,nullptr)) return;
                    if (physical) Invoke(setPhysical,target,&physical);
                }
            } else if (!displaced && g_hostContext.logWarn) {
                displaced = true;
                g_hostContext.logWarn("[GakuMotion][LiveAspect] projection replaced before release frame=%u expected_x=%.5f actual_x=%.5f",
                    lensFrames,written[0],actual[0]);
            }
            // Refit against the lens that actually survived the render pass.
            Movies::Sync(target,true);
        } else Movies::canvases.Clear();
        StageLoader::freeHandle(projected);
        projected = {};
    }

    inline void BeginLens(void*, void* camera, uint32_t role) noexcept
    {
        using namespace GakuMotion::live_aspect;
        if (!CameraBridge::OnUnityThread() || !renderOwner || !camera ||
            !GakuMotion::render_events::MainCandidate(role) || !g_activeSceneVerified ||
            renderOwner != g_sceneOwner.presenterIdentity || renderScene != g_sceneOwner.sceneHandle ||
            !CameraBridge::getMain || CameraBridge::getMain(nullptr) != camera ||
            GakuMotion::VisualHandoff::Requested() || !GakuMotion::capture::LiveAutoPhotoIdle() ||
            GakuMotion::Core::Instance().injectionPolicy.Read().captureDepth) return;
        // A later render pass can replace the first projection or change cameras.
        // Release only our own write and never expand an unchanged matrix twice.
        if (projected) {
            if (SceneOwnerRuntime::handleTarget(projected) == camera) {
                Projection current{};
                if (!Read(getMatrix,camera,current) || current == written) return;
            }
            EndLens(nullptr,nullptr,role);
            if (projected) return;
        }
        bool xr{};
        float aspect{};
        if (!Read(stereo,camera,xr) || xr || !Read(getAspect,camera,aspect) ||
            !Read(getMatrix,camera,original) || std::abs(original[11]+1.f) > .001f) return;
        physical = false;
        if (!Read(getPhysical,camera,physical)) return;
        // Setting a custom matrix can clear Unity's physical-mode bit. Only
        // trust the pre-switch calibration on the exact same native camera.
        const bool calibrated = reinterpret_cast<uintptr_t>(camera) == aspectSession.camera && nativeSensorAspect > 0.f;
        const float native = calibrated ? nativeSensorAspect : nativeAspect;
        const bool motionLens = CameraBridge::Controller().BlocksCamera(camera);
        const auto lens = !motionLens && (physical || calibrated) ? ReadLens(camera) : LensSample{};
        written = original;
        if (!ExpandLiveCameraProjection(written,aspect,native,previewAspect,lens) || written == original) return;
        explicitWide = ProjectionMatchesAspect(original,native) && std::abs(aspect-previewAspect)<.005f;
        projected = StageLoader::newHandle(camera,false);
        if (!projected) return;
        if (!Invoke(setMatrix,camera,written.data())) { EndLens(nullptr,camera,role); return; }
        ++lensFrames;
        // Unity laid out camera-space video before this temporary projection.
        Movies::Sync(camera,false);
        if ((lensFrames <= 2 || lensFrames == 30 || lensFrames == 120) && g_hostContext.logInfo)
            g_hostContext.logInfo("[GakuMotion][LiveAspect] frame=%u physical=%d calibrated=%d motion=%d sensor=%.4f,%.4f focal=%.4f input=%.5f,%.5f output=%.5f,%.5f",
                lensFrames,int(physical),int(calibrated),int(motionLens),lens.sensor[0],lens.sensor[1],lens.focal,
                original[0],original[5],written[0],written[5]);
    }

    inline bool PrepareLens()
    {
        using namespace GakuMotion::render_events;
        if (!SceneOwnerRuntime::handleTarget) return false;
        auto& md = StageLoader::metadata;
        auto cls = FindClass("UnityEngine.CoreModule.dll","UnityEngine","Camera");
        auto matrix = FindClass("UnityEngine.CoreModule.dll","UnityEngine","Matrix4x4");
        auto vec = FindClass("UnityEngine.CoreModule.dll","UnityEngine","Vector2");
        if (!cls || !matrix || !vec) return false;
        getMatrix=md.Find(cls,"get_projectionMatrix",false,{0x11,matrix},{});
        setMatrix=md.Find(cls,"set_projectionMatrix",false,{0x01},{{0x11,matrix}});
        resetMatrix=md.Find(cls,"ResetProjectionMatrix",false,{0x01},{});
        stereo=md.Find(cls,"get_stereoEnabled",false,{0x02},{});
        getAspect=md.Find(cls,"get_aspect",false,{0x0c},{});
        getPhysical=md.Find(cls,"get_usePhysicalProperties",false,{0x02},{});
        setPhysical=md.Find(cls,"set_usePhysicalProperties",false,{0x01},{{0x02}});
        getSensor=md.Find(cls,"get_sensorSize",false,{0x11,vec},{});
        getFocal=md.Find(cls,"get_focalLength",false,{0x0c},{});
        return getMatrix && setMatrix && resetMatrix && stereo && getAspect && getPhysical && setPhysical &&
            observer.Connect(GakuMotion::host::api,BeginLens,EndLens) == Route::Shared;
    }

    inline bool SetWide(void* presenter, int scene, bool enable)
    {
        EndLens(nullptr,nullptr,0);
        if (projected) return false;
        auto ui = FindFitters(scene);
        const float wide = previewAspect, normal = nativeAspect;
        if (ui.count != 1 || (std::abs(ui.ratio-normal) > .005f && std::abs(ui.ratio-wide) > .005f)) return false;
        auto& md = StageLoader::metadata;
        // Unity may already have reassigned the Live camera to Home while
        // the presenter and its UI still exist. Only undo our own aspect.
        auto& previewCamera = aspectSession.camera;
        void* current = CameraBridge::getMain ? CameraBridge::getMain(nullptr) : nullptr;
        if (!current || !CameraBridge::IsAlive(current)) return false;
        auto aspect = md.Find(g_faceRuntime.objectClass(current),"get_aspect",false,{0x0c},{});
        float observed{};
        if (!Read(aspect,current,observed) || !std::isfinite(observed)) return false;
        const bool ownsAspect = previewCamera == reinterpret_cast<uintptr_t>(current) &&
            std::abs(observed-wide) < .005f;
        Projection before{};
        if (enable && ((std::abs(observed-normal) > .005f && std::abs(observed-wide) > .005f) ||
            !PrepareLens() || !Read(getMatrix,current,before))) return false;
        const auto prior = enable && !CameraBridge::Controller().BlocksCamera(current) ? ReadLens(current) : LensSample{};
        void* cls = FindClass("Assembly-CSharp.dll","Campus.Live","LiveSceneCameraHelper");
        void* field = g_faceRuntime.InstanceField(presenter,"_cameraHelper",0x12);
        void* helper{};
        if (field && g_faceRuntime.readField) g_faceRuntime.readField(presenter,field,&helper);
        if (!helper || !cls || g_faceRuntime.objectClass(helper)!=cls) return false;
        auto camera = md.Find(cls,"SetVLCameraAspectRatio",false,{0x01},{{0x02}});
        auto ratio = md.Find(ui.fitterClass,"set_aspectRatio",false,{0x01},{{0x0c}});
        float desired = enable ? wide : normal;
        if (!ratio) return false;
        if (!enable && !ownsAspect) {
            Movies::canvases.Clear();
            previewCamera = 0;
            return Invoke(ratio,ui.fitter,&desired);
        }
        // A matching camera and aspect alone cannot distinguish a 16:9 Home
        // from Live. Require a running session and a valid native player too.
        const auto access = LiveRuntimeAccess();
        if (!GakuMotion::live_takeover::Observe(g_liveApi,access,presenter).confirmed ||
            !LiveAspectActive(presenter,access) || !Invoke(camera,helper,&enable)) return false;
        float actual{};
        if (Invoke(ratio,ui.fitter,&desired) && Read(ui.getRatio,ui.fitter,actual) &&
            std::abs(actual-desired)<.005f) {
            if (enable) {
                lensFrames = 0;
                displaced = false;
                Movies::Discover(presenter,access,true);
                if (std::abs(observed-normal)<.005f)
                    nativeSensorAspect = prior.MatchesNative(before,normal) ? prior.Aspect() : 0.f;
                else if (!ownsAspect) nativeSensorAspect = 0.f;
                if (g_hostContext.logInfo)
                    g_hostContext.logInfo("[GakuMotion][LiveAspect] before switch aspect=%.5f sensor=%.4f,%.4f focal=%.4f projection=%.5f,%.5f",
                        observed,prior.sensor[0],prior.sensor[1],prior.focal,before[0],before[5]);
            }
            if (!enable) Movies::canvases.Clear();
            previewCamera = enable ? reinterpret_cast<uintptr_t>(current) : 0;
            return true;
        }
        if (!LiveAspectActive(presenter,access) || CameraBridge::getMain(nullptr)!=current) return false;
        enable = !enable;
        Invoke(camera,helper,&enable);
        Invoke(ratio,ui.fitter,&ui.ratio);
        return false;
    }

    inline void Tick(const SceneOwnerRuntime::Observation& sample,
                     const GakuMotion::live_takeover::RuntimeAccess& access, bool takeover, bool blocked)
    {
        using namespace GakuMotion::live_takeover;
        using namespace GakuMotion::live_pre_end;
        static Loop loop;
        static uintptr_t owner{};
        static int scene{}, held{};
        static bool repeat{}, wide{};
        if (owner!=sample.owner.presenterIdentity || scene!=sample.owner.sceneHandle)
        {
            owner=sample.owner.presenterIdentity; scene=sample.owner.sceneHandle;
            aspectSession = {};
            if (!projected) Movies::canvases.Clear();
            repeat=wide=false;
            loop.Reset();
        }
        void* presenter=sample.livePresenter;
        DWORD pid{};
        GetWindowThreadProcessId(GetForegroundWindow(),&pid);
        int key=0;
        if (pid==GetCurrentProcessId() && (GetAsyncKeyState(VK_CONTROL)&0x8000) && (GetAsyncKeyState(VK_MENU)&0x8000))
            for (int k : {VK_F6,VK_F7,VK_F8,VK_LEFT,VK_RIGHT,VK_HOME})
                if (GetAsyncKeyState(k)&0x8000) key=k;
        const int pressed=held==key ? 0 : key;
        held=key;
        auto& p = GakuMotion::Core::Instance().performancePanel;
        const bool same = p.owner == sample.owner.presenterIdentity && p.scene == scene;
        const bool command = same && (p.Is("clockTrial") || p.Is("step") || p.Is("pause") || p.Is("seek") || p.Is("repeat") || p.Is("lead") || p.Is("wide"));
        const auto now = std::chrono::steady_clock::now();
        const bool poll = p.Polling() && now >= p.nextSample;
        if (blocked || takeover) p.viewing = false;
        if (!repeat && !wide && !pressed && !poll && !command) return;
        if (poll) p.nextSample = now + std::chrono::milliseconds(50);
        p.viewing = false;
        if ((wide || pressed==VK_F8 || (command && p.Is("wide"))) && !LiveAspectActive(presenter,access))
        {
            if (aspectSession.exited) {
                if (!projected) Movies::canvases.Clear();
                wide=p.wide=repeat=p.repeat=false;
                loop.Reset();
            }
            return;
        }
        if (!g_liveViewingGate.Allows(g_liveApi,access,presenter)) return;
        if (blocked || takeover)
        {
            repeat=false;
            p.repeat=false;
            loop.Reset();
            if (blocked && wide && SetWide(presenter,scene,false)) wide=false;
            p.wide=wide;
            if (blocked || !wide) return;
        }
        const auto state=Observe(g_liveApi,access,presenter);
        if (!state.confirmed || !std::isfinite(state.time) || !std::isfinite(state.duration)) return;
        renderScene=scene;
        if (wide) {
            // Live can rebuild the content view during a cut or after a seek.
            // Recheck the UI at low frequency, never enumerate it inside render callbacks.
            static std::chrono::steady_clock::time_point nextCheck{};
            if (now >= nextCheck) {
                nextCheck = now + std::chrono::milliseconds(500);
                auto ui = FindFitters(scene);
                if (ui.count==1 && std::abs(ui.ratio-2.35f)<.005f) {
                    if (!SetWide(presenter,scene,true)) p.notice="Live 画幅恢复未确认";
                } else Movies::Discover(presenter,access,false);
            }
            renderOwner=owner;
        }
        // Keep the selected lens running, but never dispatch native playback
        // or hotkeys here while the frozen scene owns seek and step.
        if (takeover) return;
        p.viewing=true; p.time=state.time; p.duration=state.duration; p.paused=state.paused;
        if (command)
        {
            bool ok = true;
            if (p.Is("pause") && bool(p.value)!=state.paused) ok=SetPaused(g_liveApi,access,presenter,bool(p.value));
            if (p.Is("seek")) {
                loop.Reset();
                ok=p.value<=state.duration && Seek(g_liveApi,access,presenter,
                    (std::min)(float(p.value),std::nextafter(state.duration,0.f)));
            }
            if (p.Is("step")) {
                loop.Reset();
                ok=state.paused || SetPaused(g_liveApi,access,presenter,true);
                if (ok) {
                    const auto stopped=Observe(g_liveApi,access,presenter);
                    ok=stopped.confirmed && stopped.paused && Seek(g_liveApi,access,presenter,
                        StepTarget(stopped.time,stopped.duration,int(p.value)));
                }
            }
            if (p.Is("lead")) p.lead=p.value;
            if (p.Is("repeat")) { repeat=bool(p.value); loop.Reset(); }
            if (p.Is("wide") && wide!=bool(p.value)) {
                ok=SetWide(presenter,scene,bool(p.value));
                if (ok) wide=bool(p.value);
            }
            if (!ok) p.notice="Live 操作未确认，请检查当前播放状态";
            p.nextSample={};
            renderOwner=wide ? owner : 0;
            p.repeat=repeat; p.wide=wide;
            return;
        }
        if (pressed==VK_F8 && SetWide(presenter,scene,!wide)) wide=!wide;
        renderOwner=wide ? owner : 0;
        if (pressed==VK_F7) repeat=!repeat;
        if (pressed==VK_F6) { SetPaused(g_liveApi,access,presenter,!state.paused); return; }
        if (pressed==VK_HOME || pressed==VK_LEFT || pressed==VK_RIGHT)
        {
            loop.Reset();
            Seek(g_liveApi,access,presenter,pressed==VK_HOME ? 0.f :
                std::clamp(state.time+(pressed==VK_LEFT ? -5.f : 5.f),0.f,std::nextafter(state.duration,0.f)));
            return;
        }
        auto act=loop.Step({owner,scene,repeat,true,state.paused,false,state.time,state.duration,float(p.lead),GetTickCount64()*.001});
        if (act==Action::Failed || (act==Action::SeekStart && !Seek(g_liveApi,access,presenter,0.f))) repeat=false;
        p.repeat=repeat; p.wide=wide;
    }
}
