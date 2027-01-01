namespace RosterVisibility
{
    using Mask = std::vector<ModelRendererMask::Entry>;
    inline std::unordered_map<uint64_t,Mask> masks;
    // Keep a prior prop-only snapshot underneath a temporary whole-actor mask.
    inline std::unordered_map<uint64_t,Mask> savedProps;
    inline uint64_t epoch{};
    inline std::unordered_set<uint64_t> attachedOnly;
    inline bool Restore()
    {
        for (auto i=masks.begin(); i!=masks.end(); )
        {
            if (!HiddenRest::Wake(i->first) || !ModelRendererMask::Apply(i->second,false)) { ++i; continue; }
            ModelRendererMask::Release(i->second);
            if (auto previous=savedProps.extract(i->first); !previous.empty()) {
                i->second=std::move(previous.mapped());
                attachedOnly.insert(i->first);
                continue;
            }
            attachedOnly.erase(i->first);
            i=masks.erase(i);
        }
        return masks.empty();
    }
    inline void Abandon()
    {
        for (auto& pair:masks) { HiddenRest::Wake(pair.first,true); ModelRendererMask::Release(pair.second); }
        masks.clear();
        for (auto& pair:savedProps) ModelRendererMask::Release(pair.second);
        savedProps.clear();
        attachedOnly.clear();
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
    inline void Tick(GakuMotion::Core& core, bool panelCommand=false)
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
        auto& panel=core.performancePanel;
        if (!panelCommand) {
            if (key==held) return;
            held=key;
            if (!key) return;
        }
        // A manual snapshot must never record the temporary photography mask.
        if (!PhotographyMask::RestoreAll()) return;
        if (panelCommand ? panel.Is("restoreActors") : key=='0') {
            PhotographyMask::SyncShown(core);
            if (Restore() && core.hideUnboundPhotographyActors)
                for (const auto& actor : registry.Entries()) PhotographyMask::shown.insert(actor.token);
            return;
        }
        size_t index=0;
        if (panelCommand) {
            while (index<registry.Entries().size() && std::to_string(registry.Entries()[index].token)!=panel.key) ++index;
        } else index=key-'1';
        if (index>=registry.Entries().size()) return;
        const auto& entry=registry.Entries()[index];
        auto old=masks.find(entry.token);
        PhotographyMask::SyncShown(core);
        if (core.hideUnboundPhotographyActors && panelCommand && panel.Is("actor")) {
            if (panel.value) PhotographyMask::shown.erase(entry.token);
            else PhotographyMask::shown.insert(entry.token);
        }
        const bool layerActor=panelCommand && panel.Is("actor") && old!=masks.end() && attachedOnly.contains(entry.token);
        if (panelCommand && bool(panel.value)==(old!=masks.end() && !layerActor)) return;
        if (old!=masks.end() && !layerActor)
        {
            if (HiddenRest::Wake(entry.token) && ModelRendererMask::Apply(old->second,false))
            {
                ModelRendererMask::Release(old->second);
                if (auto previous=savedProps.extract(entry.token); !previous.empty()) {
                    old->second=std::move(previous.mapped());
                    attachedOnly.insert(entry.token);
                } else {
                    attachedOnly.erase(entry.token);
                    masks.erase(old);
                }
            }
            return;
        }
        void* actor=registry.Resolve(entry.token,epoch);
        if (!actor || !CameraBridge::IsAlive(actor) || StageLoader::ReadInt(StageLoader::instanceId,actor)!=entry.instanceId) return;
        void* go=StageLoader::Invoke(StageLoader::componentGo,actor);
        if (!go || StageLoader::SceneOfFreshGo(go)!=g_sceneOwner.sceneHandle) return;
        void* root=HelperGetComponentTransform(actor);
        const bool props=panelCommand ? panel.Is("attached") : (GetAsyncKeyState(VK_SHIFT)&0x8000)!=0;
        Mask mask;
        if (!ModelRendererMask::Capture(actor,mask,[&](void* renderer){
            return !props || AttachedProp(renderer,root);
        })) return;
        if (layerActor) {
            savedProps.emplace(entry.token,std::move(old->second));
            masks.erase(old);
        }
        if (props) attachedOnly.insert(entry.token); else attachedOnly.erase(entry.token);
        auto& saved=masks.emplace(entry.token,std::move(mask)).first->second;
        if (!ModelRendererMask::Apply(saved,true) && ModelRendererMask::Apply(saved,false))
        {
            ModelRendererMask::Release(saved);
            if (auto previous=savedProps.extract(entry.token); !previous.empty()) {
                saved=std::move(previous.mapped());
                attachedOnly.insert(entry.token);
            } else masks.erase(entry.token);
        }
    }
}
