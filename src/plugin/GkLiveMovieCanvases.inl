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
        const void* getTransform = StageLoader::metadata.Find(graphic,"get_rectTransform",false,{0x12,rectTransform},{});
        const void* getRect = StageLoader::metadata.Find(rectTransform,"get_rect",false,{0x11,rect},{});
        const void* getModel = StageLoader::metadata.Find(StageLoader::transformClass,"get_localToWorldMatrix",false,{0x11,matrix},{});
        const void* getView = StageLoader::metadata.Find(camera,"get_worldToCameraMatrix",false,{0x11,matrix},{});
        const void* getScale = StageLoader::metadata.Find(StageLoader::transformClass,"get_localScale",false,{0x11,vec},{});
        const void* setScale = StageLoader::metadata.Find(StageLoader::transformClass,"set_localScale",false,{0x01},{{0x11,vec}});

        bool CanMeasure() const
        {
            return rect && matrix && getRect && getModel && getView;
        }

        bool Ready() const
        {
            return canvas && mode && camera && behaviour && type && raw && movie && parent && renderMode &&
                worldCamera && active && vec && graphic && rectTransform && getTransform && getScale && setScale &&
                StageLoader::instanceId && StageLoader::findByInstanceId &&
                StageLoader::newHandle && StageLoader::freeHandle && StageLoader::metadata.typeCode &&
                il2cpp_class_get_type && il2cpp_type_get_object && g_faceRuntime.objectClass && g_faceRuntime.readField;
        }
    };

    inline const Api& Methods() { static const Api api; return api; }

    using GakuMotion::live_aspect::VideoScale;
    struct Image
    {
        int id;
        uintptr_t identity;
        int canvasId;
        uintptr_t canvasIdentity;
        bool seen{};
        GakuMotion::live_aspect::VideoFit fit{};
        bool logged{}, reported{};
    };
    inline std::vector<Image> images;

    inline void Track(void* graphic, void* canvas)
    {
        const auto& api = Methods();
        auto* tr = StageLoader::Invoke(api.getTransform,graphic);
        if (!tr || !CameraBridge::IsAlive(tr)) return;
        const int id = StageLoader::ReadInt(StageLoader::instanceId,tr);
        const int canvasId = StageLoader::ReadInt(StageLoader::instanceId,canvas);
        if (!id || !canvasId) return;
        const auto identity = reinterpret_cast<uintptr_t>(tr);
        const auto parent = reinterpret_cast<uintptr_t>(canvas);
        for (auto& target : images) {
            if (target.id == id && target.identity == identity) {
                target.seen = true;
                target.canvasId = canvasId;
                target.canvasIdentity = parent;
                return;
            }
        }
        images.push_back({id,identity,canvasId,parent,true});
    }

    inline void* Resolve(int id, uintptr_t identity, void* klass)
    {
        void* args[]{&id};
        auto* object = StageLoader::Invoke(StageLoader::findByInstanceId,nullptr,args);
        return object && reinterpret_cast<uintptr_t>(object)==identity &&
            g_faceRuntime.objectClass(object)==klass && CameraBridge::IsAlive(object) ? object : nullptr;
    }

    inline void FitImage(Image& image, void* camera, float factor = 1.f)
    {
        if (!camera && image.fit.factor == 1.f) return;
        const auto& api = Methods();
        auto* tr = Resolve(image.id,image.identity,api.rectTransform);
        VideoScale scale{};
        if (!tr || !Read(api.getScale,tr,scale)) {
            if (!image.logged && g_hostContext.logWarn)
                g_hostContext.logWarn("[GakuMotion][LiveAspect] movie transform unavailable id=%d",image.id);
            image.logged = true;
            return;
        }

        // The CRI player may pause or hide a target while the last submitted
        // quad is still visible. Bind both clips, independent of decoder flags.
        if (camera) {
            auto* canvas = Resolve(image.canvasId,image.canvasIdentity,api.canvas);
            bool matches = canvas && StageLoader::ReadInt(api.renderMode,canvas,-1)==1 &&
                StageLoader::Invoke(api.worldCamera,canvas)==camera;
            if (!matches) {
                if (!image.logged && g_hostContext.logWarn)
                    g_hostContext.logWarn("[GakuMotion][LiveAspect] movie awaiting main canvas id=%d",image.id);
                image.logged = true;
                factor = 1.f;
            }
        }
        const float previous = image.fit.factor;
        const bool ok = image.fit.Update(scale,factor,[&](VideoScale next) {
            return Invoke(api.setScale,tr,next.data());
        });
        if (!ok && !image.logged && g_hostContext.logWarn) {
            image.logged = true;
            g_hostContext.logWarn("[GakuMotion][LiveAspect] movie scale write failed id=%d",image.id);
        }
        if (ok && previous != image.fit.factor && image.fit.factor != 1.f && g_hostContext.logInfo) {
            VideoScale observed{};
            const bool verified = Read(api.getScale,tr,observed) && observed==image.fit.applied;
            if (!image.reported)
                g_hostContext.logInfo("[GakuMotion][LiveAspect] movie layout id=%d factor=%.5f scale=%.4f,%.4f readback=%d",
                    image.id,image.fit.factor,observed[0],observed[1],int(verified));
            image.reported = true;
        }
    }

    // Run on Unity's normal update, before the canvas batches are submitted.
    // No per-frame dependence on the transient transform inside BeginCamera.
    inline void Layout()
    {
        if (images.empty()) return;
        auto* camera = CameraBridge::getMain ? CameraBridge::getMain(nullptr) : nullptr;
        bool xr{};
        float aspect{};
        if (!camera || !CameraBridge::IsAlive(camera) || !Read(stereo,camera,xr) || xr ||
            !Read(getAspect,camera,aspect) || std::abs(aspect-previewAspect)>.005f) camera = nullptr;
        const float native = reinterpret_cast<uintptr_t>(camera)==aspectSession.camera &&
            nativeSensorAspect>0.f ? nativeSensorAspect : nativeAspect;
        const float factor = camera ? GakuMotion::live_aspect::MovieLensFactor(native,previewAspect) : 1.f;
        for (auto& image : images) FitImage(image,camera,factor);
    }

    // Diagnostics only. Canvas.UpdateCanvasRectTransform can change what a
    // projection query sees without changing the geometry already submitted.
    inline void Inspect(void* camera)
    {
        const auto& api = Methods();
        if (!g_hostContext.logInfo || !api.CanMeasure()) return;
        Projection view{};
        if (!Read(api.getView,camera,view)) return;
        for (const auto& image : images) {
            auto* tr = Resolve(image.id,image.identity,api.rectTransform);
            Projection model{};
            std::array<float,4> rect{};
            if (!tr || !Read(api.getModel,tr,model) || !Read(api.getRect,tr,rect)) continue;
            const auto size = GakuMotion::live_aspect::ProjectVideo(rect,model,view,written);
            g_hostContext.logInfo("[GakuMotion][LiveAspect] movie sample id=%d frame=%u rect=%.0fx%.0f projected=%.5f,%.5f",
                image.id,lensFrames,rect[2],rect[3],size.width,size.height);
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
                Track(graphic,canvas);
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
        if (!release && updated && (lensFrames==2 || lensFrames==30 || lensFrames==120))
            Inspect(camera);
    }
}
