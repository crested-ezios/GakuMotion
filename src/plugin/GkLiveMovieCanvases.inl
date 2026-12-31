// Included inside LiveTransport. Use the native Live timeline as the scope:
// its video targets may live in a separate additive scene from the presenter.
namespace Movies
{
    using GakuMotion::live_aspect::MovieCanvases;
    inline MovieCanvases canvases;
    inline bool reported{};

    struct Api
    {
        void* canvas = FindClass("UnityEngine.UIModule.dll","UnityEngine","Canvas");
        void* mode = FindClass("UnityEngine.UIModule.dll","UnityEngine","RenderMode");
        void* camera = FindClass("UnityEngine.CoreModule.dll","UnityEngine","Camera");
        void* behaviour = FindClass("UnityEngine.CoreModule.dll","UnityEngine","Behaviour");
        void* type = FindClass("mscorlib.dll","System","Type");
        void* raw = FindClass("UnityEngine.UI.dll","UnityEngine.UI","RawImage");
        void* movie = FindClass("campus-submodule.Runtime.dll","Campus.Timeline","CampusTimelineCriVideoPlayer");
        const void* parent = StageLoader::metadata.Find(StageLoader::componentClass,"GetComponentInParent",false,
            {0x12,StageLoader::componentClass},{{0x12,type},{0x02}});
        const void* renderMode = StageLoader::metadata.Find(canvas,"get_renderMode",false,{0x11,mode},{});
        const void* worldCamera = StageLoader::metadata.Find(canvas,"get_worldCamera",false,{0x12,camera},{});
        const void* active = StageLoader::metadata.Find(behaviour,"get_isActiveAndEnabled",false,{0x02},{});
        const void* align = StageLoader::metadata.Find(canvas,"UpdateCanvasRectTransform",false,{0x01},{{0x02}});

        bool Ready() const
        {
            return canvas && mode && camera && behaviour && type && raw && movie && parent && renderMode &&
                worldCamera && active && align && StageLoader::instanceId && StageLoader::findByInstanceId &&
                StageLoader::newHandle && StageLoader::freeHandle && StageLoader::metadata.typeCode &&
                il2cpp_class_get_type && il2cpp_type_get_object && g_faceRuntime.objectClass && g_faceRuntime.readField;
        }
    };

    inline const Api& Methods() { static const Api api; return api; }

    // Called at the initial switch and on the existing low-frequency view
    // check, never during rendering. Include inactive clips for the next cut.
    inline void Discover(void* presenter, const GakuMotion::live_takeover::RuntimeAccess& access, bool first)
    {
        if (projected) return;
        canvases.Clear();
        if (first) reported = false;
        const auto& api = Methods();
        if (!api.Ready()) {
            if (first && g_hostContext.logWarn)
                g_hostContext.logWarn("[GakuMotion][LiveAspect] video canvas API unavailable");
            return;
        }
        auto* controller = LiveTimelineProps::CurrentTimeline(presenter,access).controller;
        const auto* getPlayers = controller ? LiveTimelineProps::Method(access.objectClass(controller),"get_criVideoPlayers",false,0) : nullptr;
        auto* players = getPlayers ? StageLoader::Invoke(getPlayers,controller) : nullptr;
        void* type = players ? il2cpp_class_get_type(api.canvas) : nullptr;
        void* canvasType = type ? il2cpp_type_get_object(type) : nullptr;
        LiveTimelineProps::Root pinned(canvasType);
        unsigned found = 0;
        if (pinned.handle) LiveTimelineProps::VisitList(players,[&](void* movie) {
            if (access.objectClass(movie) != api.movie || !CameraBridge::IsAlive(movie)) return;
            ++found;
            auto* target = g_faceRuntime.InstanceField(movie,"target",0x12);
            if (!target) return;
            void* graphic{};
            access.readField(movie,target,&graphic);
            if (!graphic || access.objectClass(graphic) != api.raw || !CameraBridge::IsAlive(graphic)) return;
            bool includeInactive = true;
            void* args[]{canvasType,&includeInactive};
            auto* canvas = StageLoader::Invoke(api.parent,graphic,args);
            if (canvas && access.objectClass(canvas) == api.canvas && CameraBridge::IsAlive(canvas))
                canvases.Add(StageLoader::ReadInt(StageLoader::instanceId,canvas),canvas);
        });
        if (first && g_hostContext.logInfo)
            g_hostContext.logInfo("[GakuMotion][LiveAspect] video controller=%d players=%u canvases=%zu",
                int(controller != nullptr),found,canvases.Size());
    }

    inline void Sync(void* camera, bool release)
    {
        if (!canvases.Size()) return;
        const auto& api = Methods();
        const auto updated = canvases.Sync(camera,release,[&](int id) -> MovieCanvases::Binding {
            void* args[]{&id};
            void* canvas = StageLoader::Invoke(StageLoader::findByInstanceId,nullptr,args);
            if (!canvas || g_faceRuntime.objectClass(canvas) != api.canvas || !CameraBridge::IsAlive(canvas)) return {};
            return {canvas, StageLoader::ReadInt(api.renderMode,canvas,-1),
                StageLoader::Invoke(api.worldCamera,canvas), StageLoader::ReadBool(api.active,canvas)};
        },[&](void* canvas) {
            bool alignWithCamera = true;
            if (release || reported || !g_hostContext.logInfo)
                return Invoke(api.align,canvas,&alignWithCamera);
            // Read back the first fit for diagnosing camera/canvas timing on
            // the next game launch. No per-frame transform sampling or writes.
            auto* go = StageLoader::Invoke(StageLoader::componentGo,canvas);
            auto* tr = go ? StageLoader::Invoke(StageLoader::goTransform,go) : nullptr;
            static auto* vec = FindClass("UnityEngine.CoreModule.dll","UnityEngine","Vector3");
            static const auto* scale = vec ? StageLoader::metadata.Find(StageLoader::transformClass,
                "get_lossyScale",false,{0x11,vec},{}) : nullptr;
            std::array<float,3> before{}, after{};
            const bool measured = Read(scale,tr,before);
            if (!Invoke(api.align,canvas,&alignWithCamera)) return false;
            if (measured && Read(scale,tr,after))
                g_hostContext.logInfo("[GakuMotion][LiveAspect] video scale xy=%.6f,%.6f -> %.6f,%.6f",
                    before[0],before[1],after[0],after[1]);
            return true;
        });
        if (!release && updated && !reported && g_hostContext.logInfo) {
            reported = true;
            g_hostContext.logInfo("[GakuMotion][LiveAspect] aligned video canvases=%u frame=%u",updated,lensFrames);
        }
    }
}
