#pragma once
#include "GkBurstBridgeMultiClient.hpp"
#include "GkBurstBridgeClient.hpp"
#include "GkFallbackPhysics.hpp"
#include "GkGmlClient.hpp"
#include "GakuPhysicsDiagnostics.h"
namespace MultiBridgeFixture {
    struct Context { GbbContext token{}; GbbStatus status{}; unsigned publishes{},clears{},destroys{}; uint32_t flags{}; };
    inline std::array<Context,8> contexts;
    inline uint64_t next=1;
    inline int fail=-1, stale=-1;
    inline bool discovery=false;
    inline unsigned primed=0;
    inline bool refuseClear=false,refuseDestroy=false;
    inline unsigned shutdowns=0;
    inline Context* Find(GbbContext token) { for (auto& c:contexts) if (token && c.token==token) return &c; return nullptr; }
    inline int GBB_CALL Create(GbbContext* token) {
        for (auto& c:contexts) if (!c.token) {
            c={}; c.token=next++; c.status.size=sizeof(GbbStatus); c.status.version=GBB_API_VERSION;
            c.status.generation=1; c.status.state=GBB_STATE_READY; *token=c.token; return GBB_OK;
        }
        return GBB_E_CAPACITY;
    }
    inline int GBB_CALL Destroy(GbbContext token) { auto* c=Find(token); if (!c) return GBB_E_CONTEXT; ++c->destroys; if (refuseDestroy) return GBB_E_FAULT; c->token=0; return GBB_OK; }
    inline int GBB_CALL Publish(GbbContext token,const GbbFrame* frame) {
        auto* c=Find(token); if (!c) return GBB_E_CONTEXT;
        const auto index=static_cast<int>(c-contexts.data()); ++c->publishes;
        c->flags=frame->flags;
        if (index==fail) return GBB_E_FAULT;
        if (discovery) { c->status.state=GBB_STATE_DISCOVERING; return GBB_PENDING; }
        for (const auto& other : contexts) {
            if (&other == c || !other.token || other.status.actor != frame->actor) continue;
            c->status.last_result = GBB_E_BINDING;
            std::snprintf(c->status.detail, sizeof(c->status.detail), "Actor double fingerprint aliases another context");
            return GBB_E_BINDING;
        }
        if (index!=stale) {
            c->status.actor=frame->actor; c->status.injected=1; c->status.writes=frame->bone_count;
            c->status.state=GBB_STATE_INJECTING; c->status.source_frame=frame->unity_frame;
            c->status.clip_time=frame->clip_time; ++c->status.sequence;
        }
        return GBB_OK;
    }
    inline int GBB_CALL Clear(GbbContext token,uint32_t) {
        auto* c=Find(token); if (!c) return GBB_E_CONTEXT; ++c->clears;
        if (refuseClear) return GBB_OK;
        const auto generation=c->status.generation+1; c->status={}; c->status.size=sizeof(GbbStatus);
        c->status.version=GBB_API_VERSION; c->status.generation=generation; c->status.state=GBB_STATE_READY; return GBB_OK;
    }
    inline int GBB_CALL Status(GbbContext token,GbbStatus* out) { auto* c=Find(token); if (!c) return GBB_E_CONTEXT; *out=c->status; return GBB_OK; }
    inline int GBB_CALL Perf(GbbContext token,GbbPerf* out) {
        auto* c=Find(token); if (!c) return GBB_E_CONTEXT; out->publish_calls=c->publishes; return GBB_OK;
    }
    inline int GBB_CALL Shutdown() { ++shutdowns; return GBB_OK; }
}
namespace GakuMotion {
    struct BurstBridgeClientTestAccess {
        static GbbApi& Api(BurstBridgeClient& client) { return client.api_; }
    };
    struct BurstBridgeMultiClientTestAccess {
        static void SetSceneForceFilterSupported(BurstBridgeMultiClient& client) {
            client.supportsSceneForceFilter_=true;
        }
        static void Install(BurstBridgeMultiClient& client) {
            using namespace MultiBridgeFixture;
            contexts={}; next=1; fail=stale=-1; refuseClear=refuseDestroy=false; shutdowns=0;
            client.api_={}; client.api_.size=sizeof(GbbApiV3); client.api_.version=GBB_API_VERSION_V3;
            client.api_.create_context=Create; client.api_.destroy_context=Destroy;
            client.api_.publish_context=Publish; client.api_.clear_context=Clear;
            client.api_.get_context_status=Status; client.api_.get_context_perf=Perf; client.api_.shutdown=Shutdown;
        }
    };
}
static void TestBurstBridgeMultiClient() {
    using namespace GakuMotion;
    using namespace MultiBridgeFixture;
    BeginTest("ensemble bridge client context isolation and confirmed cancellation");
    BurstBridgeMultiClient client; BurstBridgeMultiClientTestAccess::Install(client);
    const BurstBridgeMultiClient& constClient = client;
    Check(!constClient.State(4).token && !constClient.State(4).outstanding,
        "const State() returns an empty slot safely when out of range");
    IdolController ctrl;
    ctrl.fnGetLocalRotation=[](void*,float* q) { q[0]=q[1]=q[2]=0; q[3]=1; };
    ctrl.fnGetLocalPosition=[](void*,float* p) { p[0]=p[1]=p[2]=0; };
    std::array<IdolBoneBinding,5> bindings;
    for (size_t i=0;i<bindings.size();++i) {
        auto& b=bindings[i]; b.actor=reinterpret_cast<void*>(uintptr_t(i+1));
        b.cachedAnimator=reinterpret_cast<void*>(uintptr_t(i+11));
        b.boneTransforms={reinterpret_cast<void*>(0x20),reinterpret_cast<void*>(0x21)}; b.boneHids={0,10};
        if (!i) {
            nativeGraphInput=[](const GbbFrame&,const GbbStatus&,bool pending){ if (pending) ++primed; };
            discovery=true;
            Check(!client.Publish(i,b,ctrl,1.f,60) && primed==1 && client.State(i).reason=="native_pending",
                "discovery primes the actor graph without claiming a physics write");
            discovery=false;
            nativeGraphInput=nullptr;
        }
        Check(client.Publish(i,b,ctrl,1.f,60),"each actor consumes only its own confirmed native context");
    }
    {
        NativeSwingRenderHistory history;
        float display=0;
        IdolController renderer;
        renderer.fnSetLocalPosition=[](void* t,float x,float,float){*static_cast<float*>(t)=x;};
        renderer.fnSetLocalRotation=[](void*,float,float,float,float){};
        GbbFrame frame{};
        frame.actor=&renderer; frame.animator=&history; frame.bone_count=1; frame.unity_frame=10;
        frame.bones[0].transform=&display; frame.bones[0].humanoid_id=0; frame.bones[0].local_position.x=7;
        GbbStatus observed{}; observed.generation=1; observed.injected=1; observed.writes=1;
        observed.actor=frame.actor; observed.source_frame=9;
        Check(!history.Present(frame,observed,renderer),"first pose only primes the history");
        frame.unity_frame++; observed.source_frame++; frame.bones[0].local_position.x=8;
        Check(history.Present(frame,observed,renderer) && display==7 && history.previous.bones[0].local_position.x==8,
              "display follows the consumed pose without modifying the next sample");
        frame.unity_frame++; observed.source_frame++; observed.generation++;
        Check(!history.Present(frame,observed,renderer),"generation boundary drops prior poses");
        frame.unity_frame+=2; observed.source_frame+=2;
        Check(!history.Present(frame,observed,renderer),"missing frames are not interpolated");
        history.Clear(); frame.unity_frame++; observed.source_frame++;
        Check(!history.Present(frame,observed,renderer),"clear invalidates render history");
    }
    const auto a=client.State(0).token,b=client.State(1).token,c=client.State(2).token;
    Check(a && b && c && a!=b && b!=c && a!=c,"three actors have distinct opaque context tokens");
    Check(client.Publish(0,bindings[0],ctrl,1.f,60,false,false,true) &&
        !(Find(a)->flags & GBB_FRAME_NO_SCENE_FORCES),
        "older v3 bridge never receives an unknown flag");
    BurstBridgeMultiClientTestAccess::SetSceneForceFilterSupported(client);
    Check(client.Publish(0,bindings[0],ctrl,1.f,60,false,false,true) &&
        (Find(a)->flags & GBB_FRAME_NO_SCENE_FORCES),
        "supported bridge receives a filter request only for the selected actor packet");
    Check(client.Publish(0,bindings[0],ctrl,1.f,60) && !(Find(a)->flags & GBB_FRAME_NO_SCENE_FORCES),
        "an unfiltered frame does not inherit the previous filter request");
    Check(!client.Publish(5,bindings[2],ctrl,1.f,60) && client.State(5).faulted &&
        client.State(5).reason.find("Actor double fingerprint aliases another context") != std::string::npos,
        "duplicate native ownership fails closed and keeps the bridge rejection detail");
    client.Clear(5);
    Check(client.State(3).token && client.State(4).token &&
        client.State(3).token != client.State(4).token && client.State(3).token != a && client.State(4).token != c,
        "additional actors acquire separate native contexts beyond the legacy three slots");
    fail=1;
    Check(!client.Publish(1,bindings[1],ctrl,1.1f,61) && client.State(1).faulted,"native failure latches only the matching actor");
    Check(!client.State(0).faulted && !client.State(2).faulted && Find(a)->status.actor==bindings[0].actor && Find(c)->status.actor==bindings[2].actor,
        "one actor's failure leaves the other stream inputs intact");
    Check(client.Publish(0,bindings[0],ctrl,1.1f,61) && client.Publish(2,bindings[2],ctrl,1.1f,61),"unaffected actors keep consuming native data");
    client.Clear(1); fail=-1;
    Check(!Find(b) && client.State(0).token==a && client.State(2).token==c,"clearing a slot destroys only its own token");
    Check(client.Publish(1,bindings[1],ctrl,1.2f,62) && client.State(1).token!=b,"a lifecycle reset negotiates a fresh context");
    stale=0;
    Check(!client.Publish(0,bindings[0],ctrl,2.f,120) && client.State(0).reason=="native_pending_stale" && !client.State(0).faulted,
        "stale native consumption reports pending without resetting another context");
    stale=-1;
    Check(client.Publish(0,bindings[0],ctrl,2.f,121),"fresh native consumption recovers after a scheduling skip");
    refuseDestroy=true;
    Check(!client.Clear(2) && client.State(2).token==c && client.State(2).outstanding && Find(c),
        "failed destroy retains the exact context token and unconfirmed input evidence");
    refuseDestroy=false;
    Check(client.Clear(2) && !Find(c) && client.Publish(2,bindings[2],ctrl,2.f,121),
        "successful destroy retires the token before a new actor context can publish");
    auto pending=bindings[0];
    pending.cachedAnimator=nullptr;
    refuseClear=true;
    Check(!client.Publish(0,pending,ctrl,2.f,122) && client.State(0).outstanding &&
        client.State(0).reason=="body_binding_clear_unconfirmed" && Find(a)->status.actor==bindings[0].actor,
        "missing animator retains ownership until the companion confirms cancellation");
    refuseClear=false;
    Check(!client.Publish(0,pending,ctrl,2.f,123) && !client.State(0).outstanding &&
        !client.State(0).status.actor && !client.State(0).status.writes && !client.State(0).sequence &&
        client.State(0).reason=="body_binding_pending","confirmed cancellation drops the old pose");
    const auto clears=Find(a)->clears;
    Check(!client.Publish(0,pending,ctrl,2.f,124) && Find(a)->clears==clears,
        "waiting for a binding does not churn the cancellation generation");
    Check(client.Publish(0,bindings[0],ctrl,2.f,125) && client.State(0).minimumFrame==125,
        "the next binding establishes a fresh frame floor");
    refuseClear=true;
    Check(!client.ClearForCapture(0) && client.State(0).outstanding,"silent cancellation failure retains capture ownership");
    refuseClear=false;
    Check(client.ClearForCapture() && !client.HasCaptureInput(),"capture checks cancellation generation for every actor");
    Check(client.Shutdown() && shutdowns==1,"one module shutdown covers all contexts");
    Check(!client.Shutdown() && shutdowns==1,"repeated client shutdown never repeats the module call");

    {
        BeginTest("host Connect queries optional gakuloader.swing-physics v1 and clients validate it");
        static struct SwingHostMock {
            GakuSwingPhysicsServiceV1 svc{};
            bool expose{true};
        } swingMock;
        swingMock = {};
        swingMock.svc.abiVersion = GAKU_SWING_PHYSICS_VERSION;
        swingMock.svc.structSize = sizeof(GakuSwingPhysicsServiceV1);
        swingMock.svc.acquireTarget = [](void*, const GakuSwingTargetDescV1*) -> GakuStatus { return GAKU_OK; };
        swingMock.svc.releaseTarget = [](void*, void*) -> GakuStatus { return GAKU_OK; };
        swingMock.svc.registerPoseInjector = [](void*, const GakuSwingPoseInjectorV1*, uint64_t*) -> GakuStatus { return GAKU_OK; };
        swingMock.svc.unregisterPoseInjector = [](void*, uint64_t) -> GakuStatus { return GAKU_OK; };

        GakuHostApi host{};
        host.abiVersion = GAKU_ABI_VERSION;
        host.structSize = sizeof(host);
        host.hostContext = &swingMock;
        host.registerService = [](void*, const char*, uint32_t, const void*) -> GakuStatus { return GAKU_OK; };
        host.queryService = [](void* ctx, const char* name, uint32_t version, uint32_t size, void* out) -> GakuStatus {
            auto* m = static_cast<SwingHostMock*>(ctx);
            if (std::strcmp(name, GAKU_SERVICE_LOG) == 0) {
                GakuLogService log{GAKU_SERVICE_VERSION, sizeof(GakuLogService), nullptr, [](void*, GakuLogLevel, const char*) {}};
                if (size < sizeof(log)) return GAKU_E_SIZE;
                std::memcpy(out, &log, sizeof(log));
                return GAKU_OK;
            }
            if (std::strcmp(name, GAKU_SERVICE_RUNTIME) == 0) {
                GakuRuntimeService rt{GAKU_SERVICE_VERSION, sizeof(GakuRuntimeService), L"", L"", L"", []() -> void* { return nullptr; }};
                if (size < sizeof(rt)) return GAKU_E_SIZE;
                std::memcpy(out, &rt, sizeof(rt));
                return GAKU_OK;
            }
            if (std::strcmp(name, GAKU_SERVICE_MAIN_THREAD) == 0) {
                GakuMainThreadService mt{GAKU_SERVICE_VERSION, sizeof(GakuMainThreadService), nullptr,
                    [](void*, GakuTaskFn, void*) -> GakuStatus { return GAKU_OK; },
                    [](void*) -> uint32_t { return 1u; }};
                if (size < sizeof(mt)) return GAKU_E_SIZE;
                std::memcpy(out, &mt, sizeof(mt));
                return GAKU_OK;
            }
            if (std::strcmp(name, GAKU_SERVICE_HOOKS) == 0) {
                GakuHookService hk{GAKU_SERVICE_VERSION, sizeof(GakuHookService), nullptr,
                    [](void*, void*, void*, void**) -> GakuStatus { return GAKU_OK; },
                    [](void*, void*) -> GakuStatus { return GAKU_OK; },
                    nullptr};
                if (size < sizeof(hk)) return GAKU_E_SIZE;
                std::memcpy(out, &hk, sizeof(hk));
                return GAKU_OK;
            }
            if (std::strcmp(name, GAKU_SERVICE_SWING_PHYSICS) == 0) {
                if (!m->expose || version != GAKU_SWING_PHYSICS_VERSION) return GAKU_E_UNAVAILABLE;
                if (size < sizeof(GakuSwingPhysicsServiceV1)) return GAKU_E_SIZE;
                std::memcpy(out, &m->svc, sizeof(GakuSwingPhysicsServiceV1));
                return GAKU_OK;
            }
            return GAKU_E_UNAVAILABLE;
        };

        Check(GakuMotion::host::Connect(&host) == GAKU_OK &&
              GakuMotion::host::swingPhysics.acquireTarget == swingMock.svc.acquireTarget,
              "Connect populates host::swingPhysics when gakuloader.swing-physics v1 is present");

        swingMock.expose = false;
        Check(GakuMotion::host::Connect(&host) == GAKU_OK &&
              GakuMotion::host::swingPhysics.acquireTarget == nullptr,
              "Connect clears host::swingPhysics when gakuloader.swing-physics is absent");

        BurstBridgeClient single;
        single.Configure(L"", nullptr, nullptr, &swingMock.svc);
        GakuSwingPhysicsServiceV1 bad = swingMock.svc;
        bad.abiVersion = 99u;
        single.Configure(L"", nullptr, nullptr, &bad);
        BurstBridgeMultiClient multi;
        multi.Configure(L"", nullptr, nullptr, &swingMock.svc);
        multi.Configure(L"", nullptr, nullptr, &bad);
        GakuMotion::host::api = {};
        GakuMotion::host::swingPhysics = {};
        GakuMotion::host::active = false;
    }
}

namespace EnsemblePhysicsRuntimeFixture {
#include "plugin/GkPluginContextAndPhysics.inl"

    static void TestSwappingNativeSlots() {
        using namespace GakuMotion;
        using namespace MultiBridgeFixture;
        BeginTest("ensemble native physics ownership follows formation slot changes");
        Core core;
        std::array<int, 4> actors{}, animators{};
        const std::vector<SceneActorObservation> roster{
            {&actors[0], 1}, {&actors[1], 2}, {&actors[2], 3}, {&actors[3], 4},
        };
        core.player.controller.fnGetLocalRotation = [](void*, float* q) {
            q[0] = q[1] = q[2] = 0.f; q[3] = 1.f;
        };
        core.player.controller.fnGetLocalPosition = [](void*, float* p) {
            p[0] = p[1] = p[2] = 0.f;
        };
        core.PublishSceneActors(roster);
        core.config.secondaryPhysicsBackend = 2;
        core.player.state = PlaybackState::Paused;
        for (size_t i = 0; i < actors.size(); ++i) {
            const auto& slot = core.formation.slots[i];
            // Synthetic physics tracks explicitly opt in; no motion files are loaded.
            core.CheckTrackSession();
            core.trackChoices[slot.actorToken] = {};
            MotionEntry group{};
            group.isGroup = true;
            group.positionCount = static_cast<int>(actors.size());
            core.ConfigureFormationTrackForSlot(slot, &group, false);
            auto& binding = core.TrackForSlot(static_cast<int>(i))->controller.bindings[&actors[i]];
            binding.actor = &actors[i];
            binding.cachedAnimator = &animators[i];
            binding.boneTransforms = {&actors[i]};
            binding.boneHids = {0};
            binding.bindPoseCaptured = true;
        }
        BurstBridgeMultiClientTestAccess::Install(g_multiBurstBridge);
        const auto publish = [&](size_t actorIndex, int frame, bool photography = false) {
            DispatchEnsemblePhysics(core, &actors[actorIndex], frame, 1.f / 60.f, std::chrono::steady_clock::now(), photography);
        };
        for (size_t i = 0; i < actors.size(); ++i) publish(i, 60);
        const auto slot1 = g_multiBurstBridge.State(0).token;
        const auto slot2 = g_multiBurstBridge.State(1).token;
        const auto slot3 = g_multiBurstBridge.State(2).token;
        const auto slot4 = g_multiBurstBridge.State(3).token;
        Check(slot1 && slot2 && slot3 && slot4, "every occupied slot publishes a native context");

        Check(core.SwapSlots(1, 2), "swap the second and third actors while paused");
        publish(2, 61);
        Check(!Find(slot2) && !Find(slot3) && g_ensemblePhysics[1].actual == 2,
            "both old contexts retire before the first displaced actor can publish");
        publish(1, 61);
        Check(g_ensemblePhysics[2].actual == 2 && g_multiBurstBridge.State(0).token == slot1 &&
            g_multiBurstBridge.State(3).token == slot4 && !g_capturePhysicsUnconfirmed,
            "both moved actors retain native physics and unaffected actors retain their contexts");

        core.PublishSceneActors({roster[0], roster[1], roster[2]});
        Check(core.formation.slots.size() == 3 && ReconcileEnsemblePhysicsSlots(core) && !Find(slot4),
            "roster reconciliation retires a removed overflow slot without its callback");

        Check(core.SwapSlots(1, 2), "restore the original formation");
        const auto priorToken = g_multiBurstBridge.State(1).token;
        refuseDestroy = true;
        publish(1, 62);
        Check(g_multiBurstBridge.State(1).token == priorToken && g_capturePhysicsUnconfirmed,
            "failed retirement keeps the old context and prevents an ambiguous publication");
        publish(0, 62);
        Check(g_multiBurstBridge.State(0).token == slot1 && g_multiBurstBridge.State(0).status.source_frame == 62,
            "an unchanged slot continues publishing while a displaced context awaits retirement");
        refuseDestroy = false;
        publish(1, 63);
        publish(2, 63);
        Check(!Find(priorToken) && g_ensemblePhysics[1].actual == 2 && g_ensemblePhysics[2].actual == 2,
            "successful retirement retry admits both actors");

        stale = 0;
        publish(0, 70, true);
        Check(g_ensemblePhysics[0].actual == 0 && g_ensemblePhysics[0].fallback.GetStats().frames == 0 &&
            !core.TrackForSlot(0)->controller.fallbackMuteAnimator && g_multiBurstBridge.State(0).token == slot1 &&
            core.formation.slots[0].physicsBackend == "native pending: native_pending_stale",
            "pending native jobs in Photography keep the game graph active without running fallback");
        stale = -1;
        publish(0, 71, true);
        Check(g_ensemblePhysics[0].actual == 2 && g_ensemblePhysics[0].fallback.GetStats().frames == 0,
            "fresh native consumption resumes without a fallback write");
        stale = 0;
        publish(0, 77);
        Check(g_ensemblePhysics[0].actual == 1 && g_ensemblePhysics[0].fallback.GetStats().frames == 1 &&
            !core.TrackForSlot(0)->controller.fallbackMuteAnimator,
            "pending native jobs outside Photography retain their existing fallback behavior");
        Check(SelectSecondaryPhysicsBackend(0, true, true) == 0 &&
            SelectSecondaryPhysicsBackend(1, false, true) == 1 &&
            SelectSecondaryPhysicsBackend(2, true, true) == 2 &&
            SelectSecondaryPhysicsBackend(2, false, true) == 0 &&
            SelectSecondaryPhysicsBackend(2, false, false) == 1,
            "Photography only runs built-in springs on explicit selection");
        stale = -1;
        publish(0, 78);
        fail = 0;
        publish(0, 79, true);
        Check(g_ensemblePhysics[0].actual == 0 && g_ensemblePhysics[0].fallback.GetStats().frames == 1 &&
            !core.TrackForSlot(0)->controller.fallbackMuteAnimator &&
            core.formation.slots[0].physicsBackend.rfind("native unavailable:", 0) == 0,
            "rejected native job in Photography stays off");
        const auto control = std::filesystem::temp_directory_path() / "gkmotion_rc4_physics_upgrade.json";
        core.config.path = control.string();
        WriteTextFile(control, R"({"secondary_physics":{"backend":"native","photography_native_only":false,"preserve_animator":false,"sleeve_muscle_diagnostics":false}})");
        Check(!core.config.EnsureFileExists() && core.config.Reload(), "read the unchanged RC4 physics defaults");
        publish(0, 80, true);
        Check(g_ensemblePhysics[0].actual == 0 && g_ensemblePhysics[0].fallback.GetStats().frames == 1 &&
            !core.TrackForSlot(0)->controller.fallbackMuteAnimator, "RC4 false cannot opt users into fallback");
        WriteTextFile(control, R"({"secondary_physics":{"backend":"fallback"}})");
        Check(core.config.Reload(), "read explicit fallback");
        publish(0, 81, true);
        Check(g_ensemblePhysics[0].actual == 1 && core.TrackForSlot(0)->controller.fallbackMuteAnimator,
            "explicit fallback remains available in Photography");
        WriteTextFile(control, R"({"secondary_physics":{"backend":"native"}})");
        Check(core.config.Reload(), "return to native");
        fail = -1;
        publish(0, 82, true);
        Check(g_ensemblePhysics[0].actual == 2 && !core.TrackForSlot(0)->controller.fallbackMuteAnimator,
            "native recovery releases fallback mute");
        std::filesystem::remove(control);
        ClearSecondaryPhysics(true);
    }

    static void TestSoloToEnsembleClearsLegacyBridge() {
        using namespace GakuMotion;
        BeginTest("solo-to-ensemble transition clears legacy single-actor bridge before multi publish");
        static struct LegacyMock {
            void* actor{};
            uint64_t generation{1};
            unsigned clears{};
        } legacyMock;
        legacyMock = {};
        Core core;
        std::array<int, 2> actors{}, animators{};
        core.player.controller.fnGetLocalRotation = [](void*, float* q) {
            q[0] = q[1] = q[2] = 0.f; q[3] = 1.f;
        };
        core.player.controller.fnGetLocalPosition = [](void*, float* p) {
            p[0] = p[1] = p[2] = 0.f;
        };
        auto& legacyApi = BurstBridgeClientTestAccess::Api(g_burstBridge);
        legacyApi = {};
        legacyApi.size = sizeof(GbbApi);
        legacyApi.version = GBB_API_VERSION;
        legacyApi.publish = [](const GbbFrame* f) -> int {
            legacyMock.actor = f->actor;
            return GBB_OK;
        };
        legacyApi.clear = [](uint32_t) -> int {
            ++legacyMock.clears;
            ++legacyMock.generation;
            legacyMock.actor = nullptr;
            return GBB_OK;
        };
        legacyApi.get_status = [](GbbStatus* out) -> int {
            *out = {};
            out->size = sizeof(*out);
            out->version = GBB_API_VERSION;
            out->generation = legacyMock.generation;
            out->actor = legacyMock.actor;
            out->state = legacyMock.actor ? GBB_STATE_INJECTING : GBB_STATE_READY;
            out->injected = legacyMock.actor ? 1u : 0u;
            out->writes = legacyMock.actor ? 2u : 0u;
            out->sequence = legacyMock.actor ? 1u : 0u;
            out->source_frame = legacyMock.actor ? 10 : -1;
            return GBB_OK;
        };
        legacyApi.get_perf = [](GbbPerf* out) -> int {
            *out = {};
            out->size = sizeof(*out);
            out->version = GBB_API_VERSION;
            return GBB_OK;
        };
        IdolBoneBinding soloBinding;
        soloBinding.actor = &actors[0];
        soloBinding.cachedAnimator = &animators[0];
        soloBinding.boneTransforms = {&actors[0], &actors[1]};
        soloBinding.boneHids = {0, 10};
        Check(g_burstBridge.Publish(soloBinding, core.player.controller, 0.5f, 10) &&
            g_burstBridge.HasCaptureInput() && legacyMock.actor == &actors[0],
            "solo actor publishes to legacy single bridge");
        g_physicsActor = &actors[0];
        core.PublishSceneActors({{&actors[0], 1}, {&actors[1], 2}});
        Check(core.formation.active && HasSoloPhysics(), "ensemble becomes active while solo bridge still holds input");
        Check(ClearSoloPhysicsForEnsemble(core) && !g_burstBridge.HasCaptureInput() &&
            !legacyMock.actor && legacyMock.clears >= 1 && !g_physicsActor && !g_capturePhysicsUnconfirmed,
            "transitioning to ensemble clears the legacy single bridge so multi contexts do not alias");
        ClearSecondaryPhysics(true);
    }

    static void TestPausedSixActorPreReleaseAndDepartedCleanup() {
        using namespace GakuMotion;
        using namespace MultiBridgeFixture;
        BeginTest("paused six-actor pre-release and departed physics cleanup keep five surviving actors intact");
        Core core;
        std::array<int, 6> actors{}, animators{};
        std::vector<SceneActorObservation> roster;
        for (size_t i = 0; i < actors.size(); ++i)
            roster.push_back({&actors[i], static_cast<int>(100 + i)});
        core.player.controller.fnGetLocalRotation = [](void*, float* q) {
            q[0] = q[1] = q[2] = 0.f; q[3] = 1.f;
        };
        core.player.controller.fnGetLocalPosition = [](void*, float* p) {
            p[0] = p[1] = p[2] = 0.f;
        };
        core.PublishSceneActors(roster);
        core.config.secondaryPhysicsBackend = 2;
        core.player.state = PlaybackState::Paused;
        core.player.currentTime = 12.5f;
        for (size_t i = 0; i < actors.size(); ++i) {
            const auto& slot = core.formation.slots[i];
            // Synthetic physics tracks explicitly opt in; no motion files are loaded.
            core.CheckTrackSession();
            core.trackChoices[slot.actorToken] = {};
            MotionEntry group{};
            group.isGroup = true;
            group.positionCount = static_cast<int>(actors.size());
            core.ConfigureFormationTrackForSlot(slot, &group, false);
            auto& binding = core.TrackForSlot(static_cast<int>(i))->controller.bindings[&actors[i]];
            binding.actor = &actors[i];
            binding.cachedAnimator = &animators[i];
            binding.boneTransforms = {&actors[i]};
            binding.boneHids = {0};
            binding.bindPoseCaptured = true;
        }
        BurstBridgeMultiClientTestAccess::Install(g_multiBurstBridge);
        for (size_t i = 0; i < actors.size(); ++i)
            DispatchEnsemblePhysics(core, &actors[i], 90, 1.f / 60.f, std::chrono::steady_clock::now(), true);

        const auto slot5Token = g_multiBurstBridge.State(4).token;
        const auto slot6Token = g_multiBurstBridge.State(5).token;
        Check(core.formation.slots.size() == 6 && slot5Token && slot6Token,
            "all six slots hold active native physics contexts");

        refuseDestroy = true;
        Check(!core.ReleaseActorByInstanceId(105, true, [&](void* actor, uint64_t token) {
            return ReleaseActorSecondaryPhysics(core, actor, token, false);
        }), "unconfirmed physics release rejects actor release without dropping bindings");
        Check(core.formation.slots.size() == 6 && core.TrackForSlot(5) != nullptr && Find(slot6Token),
            "rejected release preserves the sixth slot and track");
        refuseDestroy = false;
        g_capturePhysicsUnconfirmed = false;

        Check(core.ReleaseActorByInstanceId(105, true, [&](void* actor, uint64_t token) {
            return ReleaseActorSecondaryPhysics(core, actor, token, false);
        }), "confirmed physics release cleans up the sixth actor while paused");
        Check(!Find(slot6Token) && core.formation.slots.size() == 5 &&
            core.formationTracks.size() == 5 &&
            core.player.state == PlaybackState::Paused &&
            std::fabs(core.player.currentTime - 12.5f) < 1e-4f &&
            g_multiBurstBridge.State(4).token == slot5Token,
            "five surviving actors keep their bindings, physics contexts, and paused playback position");

        const auto slot4Token = g_multiBurstBridge.State(4).token;
        const auto departedEntry = core.sceneActorRegistry.Entries()[4];
        Check(ReleaseActorSecondaryPhysics(core, departedEntry.actor, departedEntry.token, true) && !Find(slot4Token),
            "departed physics cleanup destroys the native physics context before roster shrink");
        core.PublishSceneActors({roster[0], roster[1], roster[2], roster[3]});
        Check(core.formation.slots.size() == 4 && core.player.state == PlaybackState::Paused,
            "roster shrinks cleanly to four actors while keeping paused state");

        // Regression test for partial Photography probe dip after actor deletion:
        // official actor remains eligible while extra actors transiently report ineligible (count == 1 < 2).
        static void* officialActorPtr = nullptr;
        officialActorPtr = roster[0].actor;
        core.fnEnsembleActorEligible = [](void* a) -> bool {
            return a == officialActorPtr;
        };
        for (int frame = 0; frame < 4; ++frame) {
            core.PublishSceneActors({roster[0], roster[1], roster[2], roster[3]});
            Check(core.formation.active && core.formationTracks.size() == 4,
                "single-official-actor probe dip preserves active formation and all surviving tracks");
        }

        // Regression test: if probe misses exceed hysteresis while drivable extra actors remain alive,
        // retiring a live actor's track resets its Hips/pose back to rest before discarding bindings.
        struct FakeNode { float p[3]{0.f, 0.9f, 0.f}; float q[4]{0.f, 0.f, 0.f, 1.f}; };
        static FakeNode fakeRoots[4];
        static FakeNode* activeNode = &fakeRoots[1];
        (void)activeNode;
        auto* track1 = core.TrackForSlot(1);
        Check(track1 != nullptr, "slot 1 track exists before hysteresis exhaustion");
        if (track1) {
            auto& b1 = track1->controller.bindings[roster[1].actor];
            b1.rootTransform = &fakeRoots[1];
            b1.restActorPos = {0.f, 0.f, 0.f};
            b1.restActorRot = {0.f, 0.f, 0.f, 1.f};
            b1.restRootPos = {0.f, 0.9f, 0.f};
            b1.poseApplied = true;
            b1.defensivelyMuted = false;
            b1.animatorStateCaptured = false;
            fakeRoots[1].p[0] = -3.05f; fakeRoots[1].p[1] = 0.9f; fakeRoots[1].p[2] = 1.25f;
            track1->controller.fnGetWorldPosition = [](void* tr, float* out) {
                const auto* n = static_cast<const FakeNode*>(tr);
                out[0] = n->p[0]; out[1] = n->p[1]; out[2] = n->p[2];
            };
            track1->controller.fnSetWorldPosition = [](void* tr, float x, float y, float z) {
                auto* n = static_cast<FakeNode*>(tr);
                n->p[0] = x; n->p[1] = y; n->p[2] = z;
            };
            track1->controller.fnSetWorldRotation = [](void* tr, float x, float y, float z, float w) {
                auto* n = static_cast<FakeNode*>(tr);
                n->q[0] = x; n->q[1] = y; n->q[2] = z; n->q[3] = w;
            };
        }
        // Push past the hysteresis ceiling (5 misses) so Step 1 retires extra live tracks.
        core.PublishSceneActors({roster[0], roster[1], roster[2], roster[3]});
        core.PublishSceneActors({roster[0], roster[1], roster[2], roster[3]});
        Check(std::fabs(fakeRoots[1].p[0]) < 1e-4f && std::fabs(fakeRoots[1].p[2]) < 1e-4f,
            "retiring a still-drivable extra track restores its Hips rest position even without animator muting");

        core.fnEnsembleActorEligible = nullptr;
        core.StopPerformance();
        core.AbandonScene();
        ClearSecondaryPhysics(true);
    }
}
