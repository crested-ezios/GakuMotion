// Included inside LiveTransport. Use the native Live timeline as the scope:
// its video targets may live in a separate additive scene from the presenter.
namespace Movies
{
    using GakuMotion::live_aspect::MovieCanvases;
    inline MovieCanvases canvases;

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

        void* graphic = FindClass("UnityEngine.UI.dll","UnityEngine.UI","Graphic");
        void* rectTransform = FindClass("UnityEngine.CoreModule.dll","UnityEngine","RectTransform");
        void* rect = FindClass("UnityEngine.CoreModule.dll","UnityEngine","Rect");
        void* matrix = FindClass("UnityEngine.CoreModule.dll","UnityEngine","Matrix4x4");
        void* vec = FindClass("UnityEngine.CoreModule.dll","UnityEngine","Vector3");
        const void* getCanvas = StageLoader::metadata.Find(graphic,"get_canvas",false,{0x12,canvas},{});
        const void* getTransform = StageLoader::metadata.Find(graphic,"get_rectTransform",false,{0x12,rectTransform},{});
        const void* getRect = StageLoader::metadata.Find(rectTransform,"get_rect",false,{0x11,rect},{});
        const void* getModel = StageLoader::metadata.Find(StageLoader::transformClass,"get_localToWorldMatrix",false,{0x11,matrix},{});
        const void* getView = StageLoader::metadata.Find(camera,"get_worldToCameraMatrix",false,{0x11,matrix},{});
        const void* getScale = StageLoader::metadata.Find(StageLoader::transformClass,"get_localScale",false,{0x11,vec},{});
        const void* setScale = StageLoader::metadata.Find(StageLoader::transformClass,"set_localScale",false,{0x01},{{0x11,vec}});

        bool CanMeasure() const
        {
            return rect && matrix && vec && graphic && rectTransform && getCanvas && getTransform &&
                getRect && getModel && getView && getScale && setScale;
        }

        bool Ready() const
        {
            return canvas && mode && camera && behaviour && type && raw && movie && parent && renderMode &&
                worldCamera && active && align && StageLoader::instanceId && StageLoader::findByInstanceId &&
                StageLoader::newHandle && StageLoader::freeHandle && StageLoader::metadata.typeCode &&
                il2cpp_class_get_type && il2cpp_type_get_object && g_faceRuntime.objectClass && g_faceRuntime.readField;
        }
    };

    inline const Api& Methods() { static const Api api; return api; }

    using GakuMotion::live_aspect::VideoExtent;
    using GakuMotion::live_aspect::VideoScale;
    struct Image
    {
        int id;
        uintptr_t identity;
        bool seen{};
        GakuMotion::live_aspect::VideoFit fit{};
        bool logged{};
    };
    inline std::vector<Image> images;

    inline void Track(void* graphic)
    {
        const int id = StageLoader::ReadInt(StageLoader::instanceId,graphic);
        if (!id) return;
        const auto identity = reinterpret_cast<uintptr_t>(graphic);
        for (auto& target : images) {
            if (target.id == id && target.identity == identity) { target.seen = true; return; }
        }
        images.push_back({id,identity,true});
    }

    inline void FitImage(Image& image, const Projection* view)
    {
        if (!view && image.fit.factor == 1.f) return;
        const auto& api = Methods();
        void* args[]{&image.id};
        auto* graphic = StageLoader::Invoke(StageLoader::findByInstanceId,nullptr,args);
        if (!graphic || reinterpret_cast<uintptr_t>(graphic) != image.identity ||
            g_faceRuntime.objectClass(graphic) != api.raw || !CameraBridge::IsAlive(graphic)) {
            image.fit = {};
            return;
        }
        auto* tr = StageLoader::Invoke(api.getTransform,graphic);
        VideoScale scale{};
        if (!tr || !CameraBridge::IsAlive(tr) || !Read(api.getScale,tr,scale)) return;
        std::array<float,4> rect{};
        auto measure = [&]() -> VideoExtent {
            Projection model{};
            if (!view || !Read(api.getModel,tr,model)) return {};
            return GakuMotion::live_aspect::ProjectVideo(rect,model,*view,written);
        };
        VideoExtent extent{};
        if (view && StageLoader::ReadBool(api.active,graphic) &&
            canvases.Aligned(StageLoader::Invoke(api.getCanvas,graphic)) && Read(api.getRect,tr,rect))
            extent = measure();
        const float previous = image.fit.factor;
        const float native = nativeSensorAspect > 0.f ? nativeSensorAspect : nativeAspect;
        const bool ok = image.fit.Update(scale,extent,previewAspect/native,[&](VideoScale next) {
            return Invoke(api.setScale,tr,next.data());
        });
        if (!ok) {
            if (!image.logged && g_hostContext.logWarn)
                g_hostContext.logWarn("[GakuMotion][LiveAspect] movie scale write failed id=%d",image.id);
            image.logged = true;
        } else if (!image.logged && image.fit.factor != 1.f && previous != image.fit.factor) {
            const auto actual = measure();
            if (g_hostContext.logInfo)
                g_hostContext.logInfo("[GakuMotion][LiveAspect] movie id=%d frame=%u width=%.5f height=%.5f factor=%.5f measured=%.5f,%.5f",
                    image.id,lensFrames,extent.width,extent.height,image.fit.factor,actual.width,actual.height);
            image.logged = true;
        }
    }

    inline void RestoreImages()
    {
        for (auto& image : images) FitImage(image,nullptr);
    }

    inline void Clear()
    {
        RestoreImages();
        images.clear();
        canvases.Clear();
    }

    // Called at the initial switch and on the existing low-frequency view
    // check, never during rendering. Include inactive clips for the next cut.
    inline void Discover(void* presenter, const GakuMotion::live_takeover::RuntimeAccess& access, bool first)
    {
        if (projected) return;
        if (first) Clear();
        else canvases.Clear();
        for (auto& image : images) image.seen = false;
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
            if (canvas && access.objectClass(canvas) == api.canvas && CameraBridge::IsAlive(canvas)) {
                canvases.Add(StageLoader::ReadInt(StageLoader::instanceId,canvas),canvas);
                if (api.CanMeasure()) Track(graphic);
            }
        });
        for (auto& image : images) if (!image.seen) FitImage(image,nullptr);
        std::erase_if(images,[](const Image& image) { return !image.seen; });
        if (first && g_hostContext.logInfo)
            g_hostContext.logInfo("[GakuMotion][LiveAspect] video controller=%d players=%u canvases=%zu images=%zu",
                int(controller != nullptr),found,canvases.Size(),images.size());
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
            return Invoke(api.align,canvas,&alignWithCamera);
        });
        if (!release && !images.empty()) {
            Projection view{};
            const bool usable = updated && Read(api.getView,camera,view);
            for (auto& image : images) FitImage(image,usable ? &view : nullptr);
        }
    }
}
