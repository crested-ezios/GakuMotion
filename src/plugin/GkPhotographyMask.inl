// SPDX-License-Identifier: MIT
// Renderer-only mask: no GameObject activation, transform, Animator or Light writes.
namespace PhotographyMask {
    struct Entry { StageLoader::Handle handle{}; int id{}; bool forceOff{}; };
    inline const char* lastFailure="not_started";
    inline void Release(std::vector<Entry>& entries) { for(auto& e:entries) if(e.handle && StageLoader::freeHandle) StageLoader::freeHandle(e.handle); entries.clear(); }
    inline bool ReadBool(const void* method, void* object, bool& value) {
        if(!method || !object || !g_faceRuntime.invoke || !g_safeBones.unbox)return false;
        void* ex=nullptr; void* boxed=g_faceRuntime.invoke(method,object,nullptr,&ex);
        void* raw=boxed&&!ex?g_safeBones.unbox(boxed):nullptr; if(!raw)return false;
        value=*static_cast<unsigned char*>(raw)!=0; return true;
    }
    inline bool WriteBool(const void* set,const void* get,void* object,bool value) {
        if(!set || !get || !g_faceRuntime.invoke)return false;
        void* args[]{&value};void* ex=nullptr;g_faceRuntime.invoke(set,object,args,&ex);
        bool after{};return !ex && ReadBool(get,object,after) && after==value;
    }
    struct Methods { const void *children{},*element{},*getForce{},*setForce{},*getEnabled{},*setEnabled{}; void* rendererClass{}; };
    inline bool Resolve(Methods& m) {
        static Methods cached{};
        if(cached.children) { m=cached; return true; }
        void* component=FindClass("UnityEngine.CoreModule.dll","UnityEngine","Component");
        m.rendererClass=FindClass("UnityEngine.CoreModule.dll","UnityEngine","Renderer");
        void* array=FindClass("mscorlib.dll","System","Array");
        if(!array)array=FindClass("System.Private.CoreLib.dll","System","Array");
        auto& md=StageLoader::metadata;
        m.children=component?md.Find(component,"GetComponentsInChildren",false,{0x1d},{{0x12},{0x02}}):nullptr;
        m.element=array?md.Find(array,"GetValue",false,{0x1c},{{0x08}}):nullptr;
        m.getForce=m.rendererClass?md.Find(m.rendererClass,"get_forceRenderingOff",false,{0x02},{}):nullptr;
        m.setForce=m.rendererClass?md.Find(m.rendererClass,"set_forceRenderingOff",false,{0x01},{{0x02}}):nullptr;
        m.getEnabled=m.rendererClass?md.Find(m.rendererClass,"get_enabled",false,{0x02},{}):nullptr;
        m.setEnabled=m.rendererClass?md.Find(m.rendererClass,"set_enabled",false,{0x01},{{0x02}}):nullptr;
        if (!m.children) { lastFailure="GetComponentsInChildren"; return false; }
        if (!m.rendererClass) { lastFailure="Renderer_class"; return false; }
        if (!m.getForce || !m.setForce || !m.getEnabled || !m.setEnabled) { lastFailure="Renderer_enabled_methods"; return false; }
        if (!StageLoader::arrayLength || !StageLoader::newHandle || !StageLoader::freeHandle || !StageLoader::instanceId || !SceneOwnerRuntime::handleTarget) {
            lastFailure="handles_or_array_api"; return false;
        }
        // Require forceRenderingOff to leave Animator-driven enabled flags intact.
        cached=m; return true;
    }
    inline bool Capture(void* actor,std::vector<Entry>& entries, bool& visible) {
        Methods m{};if(!Resolve(m))return false;
        using ClassType=void*(*)(void*);using TypeObject=void*(*)(void*);
        auto classType=reinterpret_cast<ClassType>(GetProcAddress(g_gameAssembly,"il2cpp_class_get_type"));
        auto typeObject=reinterpret_cast<TypeObject>(GetProcAddress(g_gameAssembly,"il2cpp_type_get_object"));
        if(!classType||!typeObject){lastFailure="type_api";return false;}
        void* rendererType=classType(m.rendererClass); if(!rendererType){lastFailure="renderer_type";return false;}
        void* type=typeObject(rendererType);if(!type){lastFailure="type_object";return false;}
        StageLoader::Handle typeHandle=StageLoader::newHandle(type,false);if(!typeHandle){lastFailure="type_handle";return false;}
        auto target=SceneOwnerRuntime::handleTarget; type=target(typeHandle);
        bool inactive=true;void* args[]{type,&inactive};void* ex=nullptr;
        void* array=type?g_faceRuntime.invoke(m.children,actor,args,&ex):nullptr;
        StageLoader::Handle arrayHandle=array&&!ex?StageLoader::newHandle(array,false):nullptr;
        StageLoader::freeHandle(typeHandle);
        if(!arrayHandle){lastFailure="children_invoke";return false;}
        array=target(arrayHandle);const auto count=array?StageLoader::arrayLength(array):0;
        if(!array||count==0||count>512){lastFailure="renderer_count";StageLoader::freeHandle(arrayHandle);return false;}
        // Most builds expose Array.GetValue. When it is stripped, use the
        // IL2CPP-reported array header size, requiring the known x64 layout.
        using HeaderSize=size_t(*)();
        auto headerSize=reinterpret_cast<HeaderSize>(GetProcAddress(g_gameAssembly,"il2cpp_array_object_header_size"));
        const bool direct=!m.element && headerSize && headerSize()==32;
        if(!m.element && !direct){lastFailure="array_element_api";StageLoader::freeHandle(arrayHandle);return false;}
        bool ok=true;
        for(uintptr_t i=0;i<count;++i) {
            int index=static_cast<int>(i);void* elementArgs[]{&index};ex=nullptr;
            array=target(arrayHandle);
            void* renderer=array ? (m.element ? g_faceRuntime.invoke(m.element,array,elementArgs,&ex) :
                reinterpret_cast<void**>(static_cast<char*>(array)+32)[i]) : nullptr;
            if(ex||!renderer||!CameraBridge::IsAlive(renderer)){lastFailure="renderer_element";ok=false;break;}

            auto handle=StageLoader::newHandle(renderer,false);if(!handle){lastFailure="renderer_handle";ok=false;break;}
            renderer=target(handle);bool force{},enabled{};
            const int id=renderer?StageLoader::ReadInt(StageLoader::instanceId,renderer):0;
            if(!id||(m.getForce&&!ReadBool(m.getForce,renderer,force))||!ReadBool(m.getEnabled,renderer,enabled)){
                lastFailure="renderer_read";StageLoader::freeHandle(handle);ok=false;break;
            }
            visible |= enabled && !force;
            entries.push_back({handle,id,force});
        }
        StageLoader::freeHandle(arrayHandle);if(!ok)Release(entries);else lastFailure="none";return ok && !entries.empty();
    }
    inline bool ApplyMeshMask(const std::vector<Entry>& entries, bool hide) {
        Methods m{};
        const auto target = SceneOwnerRuntime::handleTarget;
        if (!target || !Resolve(m)) return false;
        const auto* get = m.getForce;
        const auto* set = m.setForce;
        bool ok = true, found = false;
        for (const auto& entry : entries) {
            void* renderer = target(entry.handle);
            if (!CameraBridge::IsAlive(renderer)) continue;
            found = true;
            bool current{};
            const bool wanted = hide || entry.forceOff;
            if (StageLoader::ReadInt(StageLoader::instanceId, renderer) != entry.id ||
                !ReadBool(get, renderer, current) ||
                (current != wanted && !WriteBool(set, get, renderer, wanted))) ok = false;
        }
        return ok && (!hide || found);
    }

    using Mask = std::vector<Entry>;
    static std::unordered_map<uint64_t, Mask> masks;
    static uint64_t epoch{};

    bool RestoreAll()
    {
        for (auto it = masks.begin(); it != masks.end();)
        {
            if (!ApplyMeshMask(it->second, false)) { ++it; continue; }
            Release(it->second);
            it = masks.erase(it);
        }
        return masks.empty();
    }

    void Update(GakuMotion::Core& core)
    {
        auto& actors = core.sceneActorRegistry;
        if (masks.empty() && (!core.hideUnboundPhotographyActors || core.KnownActorCount() < 2)) return;
        if (epoch != actors.Epoch() && !RestoreAll()) return;
        if (!core.ShouldMaskPhotographyActors(StudioRuntime::Current().allowed))
        {
            RestoreAll();
            return;
        }
        epoch = actors.Epoch();
        // Restore newly bound actors before checking the visible anchor.
        for (auto it = masks.begin(); it != masks.end();)
        {
            if (actors.Resolve(it->first, epoch) && !core.HasMotionBinding(it->first))
            {
                ++it;
                continue;
            }
            if (!ApplyMeshMask(it->second, false)) { RestoreAll(); return; }
            Release(it->second);
            it = masks.erase(it);
        }
        if (std::all_of(actors.Entries().begin(), actors.Entries().end(),
            [&](const auto& entry) { return core.HasMotionBinding(entry.token); })) return;
        bool anchor = false;
        for (const auto& actor : actors.Entries())
        {
            if (!core.HasMotionBinding(actor.token) || !CameraBridge::IsAlive(actor.actor)) continue;
            // Avoid traversing the renderer hierarchy every frame on actors
            // with the native visibility getter.
            if (g_faceRuntime.objectClass && g_faceRuntime.parentClass)
            {
                auto* klass = g_faceRuntime.objectClass(actor.actor);
                static std::unordered_map<void*, const void*> getters;
                auto [it, inserted] = getters.try_emplace(klass, nullptr);
                if (inserted)
                {
                    for (int depth = 0; klass && depth < 32; ++depth, klass = g_faceRuntime.parentClass(klass))
                    {
                        it->second = StageLoader::metadata.Find(klass, "IsRendererActive", false, {0x02}, {});
                        if (it->second) break;
                    }
                }
                if (it->second && ReadBool(it->second, actor.actor, anchor))
                {
                    if (anchor) break;
                    continue;
                }
            }
            Mask probe;
            bool visible = false;
            anchor = Capture(actor.actor, probe, visible) && visible;
            Release(probe);
            if (anchor) break;
        }
        if (!anchor) { RestoreAll(); return; }
        for (const auto& actor : actors.Entries())
        {
            if (core.HasMotionBinding(actor.token) || !CameraBridge::IsAlive(actor.actor)) continue;
            auto& mask = masks[actor.token];
            bool visible = false;
            if (mask.empty() && !Capture(actor.actor, mask, visible)) { masks.erase(actor.token); continue; }
            if (!ApplyMeshMask(mask, true)) { RestoreAll(); return; }
        }
    }
}
