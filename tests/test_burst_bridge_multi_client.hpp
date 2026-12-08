#pragma once
#include "GkBurstBridgeMultiClient.hpp"
namespace MultiBridgeFixture {
    struct Context { GbbContext token{}; GbbStatus status{}; unsigned publishes{},clears{},destroys{}; };
    inline std::array<Context,8> contexts;
    inline uint64_t next=1;
    inline int fail=-1, stale=-1;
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
        if (index==fail) return GBB_E_FAULT;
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
    struct BurstBridgeMultiClientTestAccess {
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
    IdolController ctrl;
    ctrl.fnGetLocalRotation=[](void*,float* q) { q[0]=q[1]=q[2]=0; q[3]=1; };
    ctrl.fnGetLocalPosition=[](void*,float* p) { p[0]=p[1]=p[2]=0; };
    std::array<IdolBoneBinding,5> bindings;
    for (size_t i=0;i<bindings.size();++i) {
        auto& b=bindings[i]; b.actor=reinterpret_cast<void*>(uintptr_t(i+1));
        b.cachedAnimator=reinterpret_cast<void*>(uintptr_t(i+11));
        b.boneTransforms={reinterpret_cast<void*>(0x20),reinterpret_cast<void*>(0x21)}; b.boneHids={0,10};
        Check(client.Publish(i,b,ctrl,1.f,60),"each actor consumes only its own confirmed native context");
    }
    const auto a=client.State(0).token,b=client.State(1).token,c=client.State(2).token;
    Check(a && b && c && a!=b && b!=c && a!=c && client.State(3).token && client.State(4).token,"five actors have distinct opaque context tokens");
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
        "stale native consumption falls back without resetting another context");
    stale=-1;
    Check(client.Publish(0,bindings[0],ctrl,2.f,121),"fresh native consumption recovers after a scheduling skip");
    refuseDestroy=true;
    Check(!client.Clear(2) && client.State(2).token==c && client.State(2).outstanding && Find(c),
        "failed destroy retains the exact context token and unconfirmed input evidence");
    refuseDestroy=false;
    Check(client.Clear(2) && !Find(c) && client.Publish(2,bindings[2],ctrl,2.f,121),
        "successful destroy retires the token before a new actor context can publish");
    refuseClear=true;
    Check(!client.ClearForCapture(0) && client.State(0).outstanding,"silent cancellation failure retains capture ownership");
    refuseClear=false;
    Check(client.ClearForCapture() && !client.HasCaptureInput(),"capture checks cancellation generation for every actor");
    Check(client.Shutdown() && shutdowns==1,"one module shutdown covers all contexts");
    Check(!client.Shutdown() && shutdowns==1,"repeated client shutdown never repeats the module call");
}

static void TestPausedSixActorPreReleaseAndDepartedCleanup(const std::string& repoRoot) {
    using namespace GakuMotion;
    using namespace MultiBridgeFixture;
    BeginTest("paused six-actor pre-release and departed cleanup preserve surviving actors");
    namespace fs = std::filesystem;
    const auto root = fs::absolute(fs::path(repoRoot) / "build" / "tests" / "six_actor_pre_release");
    EnsembleFixture::WriteClip(root / "A" / "motion.gkclip", 25.0f);
    MotionEntry entry;
    entry.name = "A";
    entry.dir = MotionPathToUtf8(root / "A");

    Core core;
    EnsembleFixture::rotations.clear();
    EnsembleFixture::positions.clear();
    EnsembleFixture::Wire(core.player.controller);
    core.player.controller.fnGetLocalRotation = EnsembleFixture::GetRot;
    core.player.controller.fnGetLocalPosition = EnsembleFixture::GetPos;
    core.player.controller.preserveAnimatorForSecondaryPhysics = true;
    core.motions = {entry};

    std::array<void*, 6> actors{
        reinterpret_cast<void*>(0x1000000), reinterpret_cast<void*>(0x2000000),
        reinterpret_cast<void*>(0x3000000), reinterpret_cast<void*>(0x4000000),
        reinterpret_cast<void*>(0x5000000), reinterpret_cast<void*>(0x6000000)
    };
    std::vector<SceneActorObservation> roster;
    for (size_t i = 0; i < actors.size(); ++i) {
        EnsembleFixture::positions[EnsembleFixture::Bone(actors[i], 0)] = {0.0f, 0.9f, 0.0f};
        EnsembleFixture::rotations[EnsembleFixture::Bone(actors[i], 0)] = Quaternion::Identity();
        roster.push_back({actors[i], static_cast<int>(100 + i), ""});
    }
    core.PublishSceneActors(roster);
    Check(core.player.LoadMotion(entry.dir), "primary motion loads");
    core.player.state = PlaybackState::Preview;

    // Bind primary actor (actors[0]) and 5 followers (actors[1..5]) while Preview, then pause at 12.5s.
    core.player.controller.SetInitialPositionOffset({0.75f, 0.0f, -0.5f});
    core.player.controller.BindActor(actors[0], core.player.clip, nullptr);
    core.player.controller.ApplyMotion(core.player.clip, 0.0f, actors[0]);

    BurstBridgeMultiClient multiBridge;
    BurstBridgeMultiClientTestAccess::Install(multiBridge);
    core.ensemble.EnsureSlots(5);
    for (size_t slot = 0; slot < 5; ++slot) {
        void* followerActor = actors[slot + 1];
        const auto token = core.sceneActorRegistry.Find(followerActor)->token;
        Check(core.ensemble.Set(slot, token, core.sceneActorRegistry.Epoch(), entry, 0.0f,
              core.sceneActorRegistry, core.player, core.globalOverrides, true),
              "follower slot configures before pause");
        auto* fp = core.ensemble.Followers()[slot].player.get();
        Check(fp != nullptr, "follower player allocated");
        if (fp) {
            fp->controller.SetInitialPositionOffset({static_cast<float>(slot + 1), 0.0f, 0.0f});
            core.ensemble.Tick(followerActor, reinterpret_cast<void*>(0x900 + slot), nullptr, core.player, core.sceneActorRegistry);
            auto& binding = fp->controller.bindings[followerActor];
            Check(multiBridge.Publish(slot, binding, fp->controller, 12.5f, 90),
                  "follower slot acquires native physics context");
        }
    }
    core.player.state = PlaybackState::Paused;
    core.player.currentTime = 12.5f;

    const auto slot3Token = multiBridge.State(3).token; // actors[4], instance 104
    const auto slot4Token = multiBridge.State(4).token; // actors[5], instance 105
    Check(slot3Token && slot4Token && core.ensemble.HasActiveFollowers(),
          "followers hold active physics contexts and bindings");

    auto releasePhysics = [&](void* actor, uint64_t token, bool departed) -> bool {
        for (size_t i = 0; i < core.ensemble.Followers().size(); ++i) {
            const auto& f = core.ensemble.Followers()[i];
            if (!f.player) continue;
            if ((token && f.actorToken == token) || (actor && f.player->controller.targetActor == actor)) {
                if (!departed && !multiBridge.ClearForCapture(i)) return false;
                if (!multiBridge.Clear(i)) return false;
            }
        }
        return true;
    };

    // 1. Unconfirmed physics release must fail closed without dropping slot 4 or its physics context.
    refuseDestroy = true;
    Check(!core.ReleaseActorByInstanceId(105, true, [&](void* actor, uint64_t token) {
        return releasePhysics(actor, token, false);
    }), "unconfirmed physics release rejects actor release");
    Check(core.sceneActorRegistry.Entries().size() == 6 &&
          core.ensemble.Followers()[4].player != nullptr && Find(slot4Token),
          "rejected release preserves sixth actor, follower slot, and physics context");
    refuseDestroy = false;

    // 2. Confirmed pre-release on follower 105 restores rest pose, drops physics context, and keeps remaining 5 actors & paused time.
    Check(core.ReleaseActorByInstanceId(105, true, [&](void* actor, uint64_t token) {
        return releasePhysics(actor, token, false);
    }), "confirmed pre-release releases follower 105 while paused");
    Check(!Find(slot4Token) && core.ensemble.Followers()[4].player == nullptr &&
          core.sceneActorRegistry.Entries().size() == 5 &&
          core.player.state == PlaybackState::Paused &&
          std::fabs(core.player.currentTime - 12.5f) < 1e-4f &&
          multiBridge.State(3).token == slot3Token && Find(slot3Token),
          "surviving five actors keep their bindings, physics contexts, and paused playback position");
    Check(std::fabs(EnsembleFixture::positions[EnsembleFixture::Bone(actors[5], 0)].x) < 1e-4f,
          "released follower 105 was restored to rest position");

    // 3. Confirmed pre-release on primary actor 100 restores primary rest pose and promotes a surviving actor without wiping remaining followers.
    Check(core.ReleaseActorByInstanceId(100, true, [&](void* actor, uint64_t token) {
        return releasePhysics(actor, token, false);
    }), "confirmed pre-release on primary actor promotes a surviving actor");
    Check(std::fabs(EnsembleFixture::positions[EnsembleFixture::Bone(actors[0], 0)].x) < 1e-4f &&
          core.sceneActorRegistry.Entries().size() == 4 &&
          core.player.controller.targetActor == actors[1] &&
          core.ensemble.Followers()[0].player == nullptr &&
          core.ensemble.Followers()[3].player != nullptr &&
          Find(slot3Token) &&
          core.player.state == PlaybackState::Paused &&
          std::fabs(core.player.currentTime - 12.5f) < 1e-4f,
          "primary actor release restores rest pose, promotes survivor, and preserves other followers and paused time");

    // 4. Departed cleanup (restoreActor=false) destroys follower physics context without touching departed actor pointers.
    const auto slot2Token = multiBridge.State(2).token; // actors[3], instance 103
    Check(core.ReleaseActorByInstanceId(103, false, [&](void* actor, uint64_t token) {
        return releasePhysics(actor, token, true);
    }) && !Find(slot2Token) && core.sceneActorRegistry.Entries().size() == 3 &&
        core.player.state == PlaybackState::Paused,
        "departed cleanup removes physics context and actor while keeping survivors paused");

    // 5. Releasing remaining actors down to 0 stops playback cleanly.
    Check(core.ReleaseActorByInstanceId(101, true, [&](void* a, uint64_t t) { return releasePhysics(a, t, false); }) &&
          core.ReleaseActorByInstanceId(102, true, [&](void* a, uint64_t t) { return releasePhysics(a, t, false); }) &&
          core.ReleaseActorByInstanceId(104, true, [&](void* a, uint64_t t) { return releasePhysics(a, t, false); }),
          "releasing all remaining actors succeeds");
    Check(core.sceneActorRegistry.Entries().empty() && core.player.state == PlaybackState::Stopped,
          "releasing last actor stops playback");
    core.AbandonScene();
}
