// Unity-thread application of settings. The web bridge only reads copied values.
namespace PerformanceEffects {
    inline std::string History(const Core& c) {
        try {
            if (c.diagnosticsRoot.empty()) return "未设置诊断目录";
            std::filesystem::path latest;
            for (const auto& f:std::filesystem::directory_iterator(MotionPathFromUtf8(c.diagnosticsRoot))) {
                if (!f.is_regular_file() || !f.path().filename().wstring().starts_with(L"live_native_observe_") ||
                    f.path().extension()!=L".json" || f.file_size()>32*1024*1024) continue;
                if (latest.empty() || f.last_write_time()>std::filesystem::last_write_time(latest)) latest=f.path();
            }
            jsonlite::Value root; std::string err;
            if (latest.empty() || !jsonlite::ParseFile(MotionPathToUtf8(latest),root,err)) return "未找到可读的 Swing 历史报告";
            const auto r=ParseSwingCheckpointReport(root);
            if (!r.parsed) return "报告版本不匹配或缺少列表实例";
            std::string report=MotionPathToUtf8(latest.filename())+" · clock="+std::to_string(r.clockLayout);
            const char* names[]={"dynamic","static","breast","chain"};
            int i=0;
            for (const auto& row:r.lists) {
                report+="\n"+std::string(names[i++])+": ";
                if (!row.seen) { report+="—";continue; }
                report+=std::to_string(row.count)+"/"+std::to_string(row.capacity)+" stride="+std::to_string(row.stride)+
                    " samples="+std::to_string(row.samples)+" failures="+std::to_string(row.failures)+" changes="+std::to_string(row.changes)+
                    " stable="+std::to_string(row.stable)+" layout="+std::to_string(row.layout)+" "+row.container+" "+row.payload;
            }
            return report;
        } catch (...) {return "无法读取 Swing 历史报告";}
    }
    inline void Inspect(Core& c, bool log) {
        auto& e=c.effects;
        e.graphs=e.faults=0;
        {
            std::lock_guard<std::recursive_mutex> lock(ActorGraphRuntime::leasesMutex);
            for (const auto& item:ActorGraphRuntime::leases) {
                if (item.second.graph.owned) ++e.graphs;
                if (item.second.disabled) ++e.faults;
            }
        }
        e.swing=e.matches=e.failures=0;
        auto add=[&](const GbbStatus& s) {
            e.swing+=s.swing_calls; e.matches+=s.matched_passes; e.failures+=s.failed_passes;
        };
        bool multi=false;
        if (c.formation.active) for (const auto& slot:c.formation.slots) {
            if (!slot.occupied || !c.TrackForSlot(slot.slotIndex)) continue;
            const auto& ctx=std::as_const(g_multiBurstBridge).State(slot.slotIndex);
            if (ctx.token && ctx.actor==c.sceneActorRegistry.Resolve(slot.actorToken,c.formation.actorEpoch)) {
                add(ctx.status); multi=true;
            }
        }
        if (!multi) add(g_burstBridge.status);
        e.forceSupported=multi ? g_multiBurstBridge.SupportsSceneForces() : g_burstBridge.SupportsSceneForces();
        e.audioStatus=std::string("BGM ")+bgm::StatusName(g_bgmLease.GetSnapshot().status)+
            " · Voice "+bgm::StatusName(g_voiceLease.GetSnapshot().status)+" · SE "+bgm::StatusName(g_seLease.GetSnapshot().status);
        if (log) {
            const auto& p=c.performancePanel;
            e.report="Live "+std::to_string(p.time)+" s · Motion "+std::to_string(c.player.currentTime)+
                " s · Graph "+std::to_string(e.graphs)+" · Swing "+std::to_string(e.swing)+
                " · matched "+std::to_string(e.matches)+" · failed "+std::to_string(e.failures)+" · "+e.audioStatus;
            auto* selected=c.TrackForSlot(e.armSlot);
            if (selected && c.config.sleeveMuscleDiagnostics && selected->controller.sampleArmRotation) {
                e.report+=" · Arm Δ° UL/UR/FL/FR/WL/WR";
                for (float angle:selected->controller.armDeltaDegrees)
                    e.report+=angle<0 ? " —" : " "+std::to_string(int(std::round(angle)));
            }
            if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][Performance] scene=%d %s",p.scene,e.report.c_str());
        }
    }
    inline void Tick(Core& c) {
        auto& p=c.performancePanel;
        auto& e=c.effects;
        e.paraffinReady=false;
        if (e.clockTrial && p.live && !p.active && p.paused && p.viewing) {
            skipParaffin.store(false);
            double seconds{};
            if (trial.RootTime(seconds)) p.notice="Graph "+std::to_string(seconds)+" s · Live "+std::to_string(p.time)+" s";
            return;
        }
        const bool live=p.live && p.active && !LiveTransport::aspectSession.exited;
        if (!p.writable || (p.live && !live) || !g_sceneOwner.Valid() || !c.InjectionAllowed() ||
            c.captureSuspended || c.injectionPolicy.Read().captureDepth || VisualHandoff::Requested()) {
            Release();
            e.windHeld=false;
            return;
        }
        // BindPanelTrack may finish before the Unity actor tick captures the bind pose.
        // Wait for both transforms, then read the source files once for this new binding.
        for (auto& [token, choice] : c.trackChoices) {
            auto& pending = choice.placement;
            if (!pending.token) continue;
            if (c.handoffOrigins.contains(token) ||
                !c.formation.active || c.player.state == GakuMotion::PlaybackState::Stopped ||
                token != pending.token || pending.epoch != c.formation.actorEpoch ||
                pending.generation != c.loadedMotionGeneration || pending.session != c.injectionSession ||
                !c.HasSlot(pending.slot) || c.formation.slots[pending.slot].actorToken != token ||
                std::chrono::steady_clock::now() >= pending.deadline) {
                pending = {};
                continue;
            }
            auto* main = c.TrackForSlot(0);
            auto* track = c.TrackForSlot(pending.slot);
            ActorStart a{}, b{};
            if (!main || !track || !ReadActorStart(*main,a) || !ReadActorStart(*track,b)) continue;
            pending = {};
            Align(c, token);
        }
        // Stage can own an additive env_3d_ background while Photography remains
        // the verified scene owner. No camera, timeline or background handoff.
        const bool filterContext=live || (!p.live && StudioRuntime::Current().allowed);
        e.paraffinReady=filterContext && ParaffinAvailable(false);
        const bool command=p.Is("effect") && c.ValidEffect(p.key,p.value);
        if (command) {
            if (p.key=="history") e.history=History(c);
            else if (p.key=="alignVmd") {
                const bool ok=p.song==c.loadedMotionKey && p.formationRevision==c.formation.revision && Align(c);
                p.notice=ok ? "已按原始 VMD 对齐" : "对齐未应用，请检查角色绑定、原始 VMD 和导入信息";
            } else c.SetPerformanceOption(p.key,p.value);
        }
        e.dofReady=InstallIndependentDof() && dofCameraOffset.load()>=0;
        const bool allowDof=live ? e.liveDof : e.photoDof;
        void* main=e.dofReady && !allowDof && CameraBridge::getMain ? CameraBridge::getMain(nullptr) : nullptr;
        dofCamera.store(main && CameraBridge::IsAlive(main) ? main : nullptr);
        if (e.paraffinReady && !e.paraffin && !ParaffinAvailable(true)) {
            e.paraffinReady=false;
            e.paraffin=true;
        }
        skipParaffin.store(e.paraffinReady && !e.paraffin);
        const bool fallbackWind=live && e.suppressWind && c.config.secondaryPhysicsBackend!=2 &&
            p.paused && capture::LiveAutoPhotoIdle();
        LiveWindOverride::Tick(p.owner,p.scene,fallbackWind);
        e.windHeld=LiveWindOverride::lease.active;
        if (!p.snapshotRequested && !command) return;
        e.sources=0;
        if (live) {
            const auto fresh=SceneOwnerRuntime::Read(g_currentSceneName,true);
            if (fresh.livePresenter && fresh.owner.SameOwner(g_sceneOwner)) {
                static auto api=live_audio::Api::Resolve(FindClass,StageLoader::metadata);
                const auto access=LiveRuntimeAccess();
                if (command && p.key=="audioSeek" &&
                    (!p.paused || !live_audio::Seek(api,g_liveApi,access,fresh.livePresenter,float(p.value))))
                    p.notice="原生音轨无法定位，请确认 Live 已暂停";
                const auto a=live_audio::Observe(api,g_liveApi,access,fresh.livePresenter);
                e.sources=a.sources; e.audioTime=a.time; e.audioDuration=a.duration;
            }
        }
        Inspect(c,command && p.key=="diagnose");
    }
}
