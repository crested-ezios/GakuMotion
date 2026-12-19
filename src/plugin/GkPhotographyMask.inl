// SPDX-License-Identifier: MIT
// Renderer-only mask: no GameObject activation, transform, Animator or Light writes.
namespace PhotographyMask {
    using namespace ModelRendererMask;

    bool CaptureVisible(void* actor, std::vector<Entry>& entries, bool& visible)
    {
        Methods methods{};
        if (!Resolve(methods) || !methods.getForce || !methods.setForce ||
            !ModelRendererMask::Capture(actor, entries)) return false;
        visible = std::any_of(entries.begin(), entries.end(),
            [](const Entry& e) { return e.enabled && !e.forceOff; });
        return true;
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

    void Abandon()
    {
        for (auto& [token, entries] : masks) Release(entries);
        masks.clear();
    }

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
            Release(it->second);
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
            Mask probe;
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
            bool visible = false;
            if (mask.empty() && !CaptureVisible(actor.actor, mask, visible)) { masks.erase(actor.token); continue; }
            if (!ApplyMeshMask(mask, true)) { RestoreAll(); return; }
        }
    }
}
