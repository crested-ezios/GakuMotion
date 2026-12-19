// SPDX-License-Identifier: MIT
// Renderer-only mask: no GameObject activation, transform, Animator or Light writes.
namespace PhotographyMask {
    using namespace ModelRendererMask;

    bool CaptureVisible(void* actor, std::vector<Entry>& entries, bool& visible)
    {
        if (!ModelRendererMask::Capture(actor, entries)) return false;
        visible = std::any_of(entries.begin(), entries.end(),
            [](const Entry& e) { return e.enabled && !e.forceOff; });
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

    void Abandon()
    {
        for (auto& [token, entries] : masks) Drop(entries);
        masks.clear();
    }

    bool RestoreAll()
    {
        for (auto it = masks.begin(); it != masks.end();)
        {
            if (!ApplyMeshMask(it->second, false)) { ++it; continue; }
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
        auto& actors = core.sceneActorRegistry;
        if (masks.empty() && (!core.hideUnboundPhotographyActors || core.KnownActorCount() < 2)) return;
        if (epoch != actors.Epoch() && !RestoreAll()) return;
        if (!core.ShouldMaskPhotographyActors(core.performancePanel.active || StudioRuntime::Current().allowed))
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
            Drop(it->second);
            it = masks.erase(it);
        }
        if (std::all_of(actors.Entries().begin(), actors.Entries().end(),
            [&](const auto& entry) { return core.HasMotionBinding(entry.token); })) return;
        bool anchor = false;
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
                    continue;
                }
            }
            std::vector<Entry> probe;
            bool visible = false;
            anchor = CaptureVisible(actor.actor, probe, visible) && visible;
            Release(probe);
            if (anchor) break;
        }
        if (!anchor) { RestoreAll(); return; }
        for (const auto& actor : actors.Entries())
        {
            if (manualMasks.contains(actor.token) || core.HasMotionBinding(actor.token) || !CameraBridge::IsAlive(actor.actor)) continue;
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
            if (!ApplyMeshMask(mask, true)) { RestoreAll(); return; }
        }
    }
}
