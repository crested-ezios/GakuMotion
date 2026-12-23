// SPDX-License-Identifier: MIT
#include "GkHiddenRest.inl"
namespace PhotographyMask {
    using namespace ModelRendererMask;

    bool CaptureVisible(void* actor, std::vector<Entry>& entries, bool& visible)
    {
        if (!ModelRendererMask::Capture(actor, entries)) return false;
        visible = std::any_of(entries.begin(), entries.end(),
            [](const Entry& e) {
                if (!e.enabled || e.forceOff || !StageLoader::componentGo || !g_faceRuntime.objectClass) return false;
                auto* renderer=Target()(e.handle);
                auto* go=renderer ? StageLoader::Invoke(StageLoader::componentGo,renderer) : nullptr;
                if (!go) return false;
                static const auto active=StageLoader::metadata.Find(g_faceRuntime.objectClass(go),
                    "get_activeInHierarchy",false,{0x02},{});
                bool enabled{};
                return ReadBool(active,go,enabled) && enabled;
            });
        return true;
    }

    // Retain the actor switch separately from each renderer's original state.
    struct Mask {
        std::vector<Entry> entries;
        StageLoader::Handle actor{};
        int id{};
        const void* get{};
        const void* set{};
        bool changed{};
    };
    inline void Drop(Mask& mask) {
        Release(mask.entries);
        if (mask.actor) StageLoader::freeHandle(mask.actor);
        mask={};
    }
    inline bool Save(void* actor, int id, Mask& mask) {
        if (!StageLoader::instanceId || !id || StageLoader::ReadInt(StageLoader::instanceId,actor)!=id ||
            !ModelRendererMask::Capture(actor,mask.entries)) return false;
        mask.id=id;
        mask.actor=StageLoader::newHandle(actor,false);
        if (!mask.actor) { Drop(mask); return false; }
        if (g_faceRuntime.objectClass && g_faceRuntime.parentClass) {
            auto* klass=g_faceRuntime.objectClass(actor);
            for (int i=0; klass && i<32; ++i,klass=g_faceRuntime.parentClass(klass)) {
                auto& md=StageLoader::metadata;
                if (!mask.get) mask.get=md.Find(klass,"IsRendererActive",false,{0x02},{});
                if (!mask.set) mask.set=md.Find(klass,"SetRendererActive",false,{0x01},{{0x02}});
                if (mask.get && mask.set) break;
            }
        }
        bool visible{};
        mask.changed=mask.set && mask.get && ReadBool(mask.get,actor,visible) && visible;
        return true;
    }
    inline bool ApplyMeshMask(Mask& mask,bool hide) {
        auto target=Target();
        if (!target) return false;
        auto* actor=target(mask.actor);
        if (!actor || !CameraBridge::IsAlive(actor)) return !hide;
        if (StageLoader::ReadInt(StageLoader::instanceId,actor)!=mask.id) return !hide;
        bool ok=true;
        if (mask.changed) {
            bool visible{};
            ok=ReadBool(mask.get,actor,visible) &&
                (visible==!hide || WriteBool(mask.set,mask.get,actor,!hide));
        }
        const bool meshes=ModelRendererMask::Apply(mask.entries,hide);
        return meshes && (hide || ok);
    }

    static std::unordered_map<uint64_t, Mask> masks;
    static uint64_t epoch{};
    static uint64_t shownEpoch{}, shownGeneration{};
    static std::unordered_set<uint64_t> shown;
    void SyncShown(GakuMotion::Core& core)
    {
        if (!core.hideUnboundPhotographyActors || shownEpoch != core.sceneActorRegistry.Epoch() ||
            shownGeneration != core.loadedMotionGeneration || core.player.state == GakuMotion::PlaybackState::Stopped)
            shown.clear();
        shownEpoch = core.sceneActorRegistry.Epoch();
        shownGeneration = core.loadedMotionGeneration;
    }

    void Abandon()
    {
        for (auto& [token, entries] : masks) { HiddenRest::Wake(token,true); Drop(entries); }
        masks.clear();
    }

    bool RestoreAll()
    {
        for (auto it = masks.begin(); it != masks.end();)
        {
            if (!HiddenRest::Wake(it->first) || !ApplyMeshMask(it->second, false)) { ++it; continue; }
            Drop(it->second);
            it = masks.erase(it);
        }
        return masks.empty();
    }

    void Maintain(GakuMotion::Core& core,void* actor) {
        if (masks.empty() || epoch!=core.sceneActorRegistry.Epoch() ||
            !core.ShouldMaskPhotographyActors(core.performancePanel.active || StudioRuntime::Current().allowed)) return;
        const auto* entry=core.sceneActorRegistry.Find(actor);
        if (!entry || core.HasMotionBinding(entry->token)) return;
        const auto it=masks.find(entry->token);
        if (it!=masks.end() && !ApplyMeshMask(it->second,true)) RestoreAll();
    }

    void Update(GakuMotion::Core& core, const auto& manualMasks)
    {
        SyncShown(core);
        auto& actors = core.sceneActorRegistry;
        if (masks.empty() && (!core.hideUnboundPhotographyActors || core.KnownActorCount() < 2)) return;
        if (epoch != actors.Epoch() && !RestoreAll()) return;
        const bool allowed=core.performancePanel.active || StudioRuntime::Current().allowed;
        static int lastGate=-1;
        const int gate=!core.hideUnboundPhotographyActors ? 1 : !allowed ? 2 :
            core.player.state==GakuMotion::PlaybackState::Stopped ? 3 :
            GakuMotion::VisualHandoff::Requested() ? 4 :
            !core.ShouldMaskPhotographyActors(allowed) ? 5 : 0;
        if (gate!=lastGate && g_hostContext.logInfo)
            g_hostContext.logInfo("[GakuMotion][AutoHide] gate=%d actors=%u enabled=%d scene=%d capture=%d restore=%d",
                gate,core.KnownActorCount(),int(core.hideUnboundPhotographyActors),int(allowed),
                int(core.captureSuspended),int(core.ensembleRestoreUnconfirmed));
        lastGate=gate;
        if (gate!=0)
        {
            RestoreAll();
            return;
        }
        epoch = actors.Epoch();
        // Restore newly bound actors before checking the visible anchor.
        for (auto it = masks.begin(); it != masks.end();)
        {
            if (!shown.contains(it->first) && actors.Resolve(it->first, epoch) && !core.HasMotionBinding(it->first))
            {
                ++it;
                continue;
            }
            if (!HiddenRest::Wake(it->first) || !ApplyMeshMask(it->second, false)) { RestoreAll(); return; }
            Drop(it->second);
            it = masks.erase(it);
        }
        if (std::all_of(actors.Entries().begin(), actors.Entries().end(),
            [&](const auto& entry) { return core.HasMotionBinding(entry.token); })) return;
        bool anchor = false;
        const char* anchorReason="no_bound_actor";
        for (const auto& actor : actors.Entries())
        {
            if (manualMasks.contains(actor.token) || !core.HasMotionBinding(actor.token) || !CameraBridge::IsAlive(actor.actor)) continue;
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
                    // A stale actor switch does not describe active child renderers.
                    // Check their enabled, force-off and hierarchy flags before deciding.
                }
            }
            std::vector<Entry> probe;
            bool visible = false;
            const bool captured=CaptureVisible(actor.actor, probe, visible);
            anchor = captured && visible;
            anchorReason=captured ? "no_active_mesh" : lastFailure;
            Release(probe);
            if (anchor) break;
        }
        static uint64_t warnedEpoch{};
        if (!anchor) {
            if (warnedEpoch!=epoch && g_hostContext.logWarn)
                g_hostContext.logWarn("[GakuMotion][AutoHide] no visible anchor: %s",anchorReason);
            warnedEpoch=epoch;
            RestoreAll(); return;
        }
        warnedEpoch=0;
        for (const auto& actor : actors.Entries())
        {
            if (shown.contains(actor.token) || manualMasks.contains(actor.token) || core.HasMotionBinding(actor.token) || !CameraBridge::IsAlive(actor.actor)) continue;
            auto& mask = masks[actor.token];
            if (mask.entries.empty()) {
                if (!Save(actor.actor,actor.instanceId,mask)) {
                    masks.erase(actor.token);
                    static uint64_t warned{};
                    if (warned!=actor.token && g_hostContext.logWarn)
                        g_hostContext.logWarn("[GakuMotion][AutoHide] capture failed: %s",lastFailure);
                    warned=actor.token;
                    continue;
                }
                if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][AutoHide] token=%llu meshes=%zu actorSwitch=%d",
                    static_cast<unsigned long long>(actor.token),mask.entries.size(),int(mask.changed));
            }
            if (!ApplyMeshMask(mask, true)) {
                static uint64_t failed{};
                if (failed!=actor.token && g_hostContext.logWarn)
                    g_hostContext.logWarn("[GakuMotion][AutoHide] apply failed token=%llu",static_cast<unsigned long long>(actor.token));
                failed=actor.token; RestoreAll(); return;
            }
        }
    }
}
