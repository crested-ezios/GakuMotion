namespace RosterVisibility
{
    using Mask = std::vector<ModelRendererMask::Entry>;
    inline std::unordered_map<uint64_t,Mask> masks;
    inline uint64_t epoch{};
    inline bool Restore()
    {
        for (auto i=masks.begin(); i!=masks.end(); )
        {
            if (!ModelRendererMask::Apply(i->second,false)) { ++i; continue; }
            ModelRendererMask::Release(i->second);
            i=masks.erase(i);
        }
        return masks.empty();
    }
    inline void Abandon()
    {
        for (auto& pair:masks) ModelRendererMask::Release(pair.second);
        masks.clear();
    }
    inline bool AttachedProp(void* renderer, void* root)
    {
        using namespace GakuMotion::live_actor_props;
        if (!root || !g_getParentNative) return false;
        void* t=HelperGetComponentTransform(renderer);
        std::string prop;
        bool matched=false;
        for (int i=0; i<MaxPropDepth && t; ++i,t=g_getParentNative(t))
        {
            if (t==root) return matched;
            const auto name=HelperGetTransformName(t);
            if (name.starts_with("Prop_")) prop=name;
            if (!prop.empty() && IsSupportedPair(name,prop)) matched=true;
        }
        return false;
    }
    inline void Tick(GakuMotion::Core& core)
    {
        if (GakuMotion::VisualHandoff::Requested() || !ProtectionOnUnityThread() || !core.InjectionAllowed() || !g_sceneOwner.Valid()) return;
        auto& registry=core.sceneActorRegistry;
        if (epoch!=registry.Epoch() && !Restore()) return;
        epoch=registry.Epoch();
        DWORD pid{};
        GetWindowThreadProcessId(GetForegroundWindow(),&pid);
        int key=0;
        if (pid==GetCurrentProcessId() && (GetAsyncKeyState(VK_CONTROL)&0x8000) && (GetAsyncKeyState(VK_MENU)&0x8000))
            for (int k='0';k<='9';++k) if (GetAsyncKeyState(k)&0x8000) key=k;
        static int held{};
        if (key==held) return;
        held=key;
        if (!key) return;
        // A manual snapshot must never record the temporary photography mask.
        if (!PhotographyMask::RestoreAll()) return;
        if (key=='0') { Restore(); return; }
        const size_t index=key-'1';
        if (index>=registry.Entries().size()) return;
        const auto& entry=registry.Entries()[index];
        auto old=masks.find(entry.token);
        if (old!=masks.end())
        {
            if (ModelRendererMask::Apply(old->second,false))
            {
                ModelRendererMask::Release(old->second);
                masks.erase(old);
            }
            return;
        }
        void* actor=registry.Resolve(entry.token,epoch);
        if (!actor || !CameraBridge::IsAlive(actor) || StageLoader::ReadInt(StageLoader::instanceId,actor)!=entry.instanceId) return;
        void* go=StageLoader::Invoke(StageLoader::componentGo,actor);
        if (!go || StageLoader::SceneOfFreshGo(go)!=g_sceneOwner.sceneHandle) return;
        void* root=HelperGetComponentTransform(actor);
        const bool props=(GetAsyncKeyState(VK_SHIFT)&0x8000)!=0;
        Mask mask;
        if (!ModelRendererMask::Capture(actor,mask,[&](void* renderer){
            return !props || AttachedProp(renderer,root);
        })) return;
        auto& saved=masks.emplace(entry.token,std::move(mask)).first->second;
        if (!ModelRendererMask::Apply(saved,true) && ModelRendererMask::Apply(saved,false))
        {
            ModelRendererMask::Release(saved);
            masks.erase(entry.token);
        }
    }
}
