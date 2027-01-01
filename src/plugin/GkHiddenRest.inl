// SPDX-License-Identifier: MIT
// A lease belongs to the exact Unity object, never to a replaceable roster slot.
namespace HiddenRest {
    struct Lease { StageLoader::Handle handle{}; int id{}; };
    inline std::unordered_map<uint64_t,Lease> leases;

    inline bool Wake(uint64_t token, bool abandon=false) {
        auto it=leases.find(token);
        if (it==leases.end()) return true;
        const auto lease=it->second;
        if (!abandon) {
            auto target=ModelRendererMask::Target();
            if (!target || !StageLoader::instanceId) return false;
            auto* go=target(lease.handle);
            if (go && CameraBridge::IsAlive(go)) {
                bool active{};
                if (StageLoader::ReadInt(StageLoader::instanceId,go)!=lease.id ||
                    !ModelRendererMask::ReadBool(StageLoader::activeSelf,go,active) ||
                    (!active && !ModelRendererMask::WriteBool(StageLoader::setActive,StageLoader::activeSelf,go,true)))
                    return false;
            }
        }
        StageLoader::freeHandle(lease.handle);
        leases.erase(it);
        if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][HiddenRest] released id=%d abandon=%d",lease.id,int(abandon));
        return true;
    }

    inline void Sync(GakuMotion::Core& core, const auto& hidden) {
        auto& registry=core.sceneActorRegistry;
        const bool allowed=g_sceneOwner.Valid() && g_activeSceneVerified && StudioRuntime::Current().allowed &&
            !core.performancePanel.live && core.InjectionAllowed() && !core.captureSuspended &&
            !GakuMotion::VisualHandoff::Requested() && !core.injectionPolicy.Read().captureDepth;
        auto eligible=[&](uint64_t token) {
            return allowed && hidden(token) && !core.HasMotionBinding(token) &&
                registry.Resolve(token,registry.Epoch())!=core.player.controller.targetActor;
        };
        for (auto it=leases.begin();it!=leases.end();) {
            const auto token=(it++)->first;
            if (!registry.Resolve(token,registry.Epoch()) || !eligible(token)) Wake(token);
        }
        if (!allowed || !StageLoader::setActive || !StageLoader::activeSelf || !StageLoader::componentGo ||
            !StageLoader::newHandle || !StageLoader::freeHandle || !StageLoader::instanceId ||
            !ModelRendererMask::Target() || !g_getParentNative) return;
        // Keep a visible actor driving the scene and its command callbacks.
        bool anchor=false;
        for (const auto& a:registry.Entries())
            if (!hidden(a.token) && CameraBridge::IsAlive(a.actor)) { anchor=true; break; }
        if (!anchor) return;
        for (const auto& a:registry.Entries()) {
            if (leases.contains(a.token) || !eligible(a.token) || !CameraBridge::IsAlive(a.actor) ||
                StageLoader::ReadInt(StageLoader::instanceId,a.actor)!=a.instanceId) continue;
            auto* root=HelperGetComponentTransform(a.actor);
            if (!root) continue;
            bool shared=false;
            for (const auto& other:registry.Entries()) {
                if (other.token==a.token || !CameraBridge::IsAlive(other.actor)) continue;
                auto* t=HelperGetComponentTransform(other.actor);
                if (!t) { shared=true; break; }
                for (int depth=0;t && depth<128;++depth,t=g_getParentNative(t))
                    if (t==root) break;
                if (t) { shared=true; break; }
            }
            if (shared) continue;
            auto* go=StageLoader::Invoke(StageLoader::componentGo,a.actor);
            bool active{};
            if (!go || !ModelRendererMask::ReadBool(StageLoader::activeSelf,go,active) || !active) continue;
            int id=StageLoader::ReadInt(StageLoader::instanceId,go);
            if (!id) continue;
            auto handle=StageLoader::newHandle(go,false);
            if (!handle) continue;
            leases.emplace(a.token,Lease{handle,id});
            if (!ModelRendererMask::WriteBool(StageLoader::setActive,StageLoader::activeSelf,go,false)) {
                Wake(a.token);
            } else if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][HiddenRest] suspended id=%d",id);
        }
    }
}
