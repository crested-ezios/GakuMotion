#include "GkActorGraphInspection.hpp"
namespace ActorGraphRuntime {
// Enumerate every output before borrowing any clip. No graph state changes here.
template<class RejectFn>
inline unsigned VerifiedActorOutputs(void* value, void* klass, void* actorValue, RejectFn reject) {
        if (!value || !klass || !actorValue) return 0;
        using ValueSize=int(*)(void*,uint32_t*);
        const auto size=reinterpret_cast<ValueSize>(GetProcAddress(g_gameAssembly,"il2cpp_class_value_size"));
        uint32_t align{};if(!size){reject("图值类型大小查询接口缺失");return 0;}
        const int graphSize=size(klass,&align);if(graphSize!=16){reject("图句柄大小不符："+std::to_string(graphSize));return 0;}
        const auto metadata=GroundShadowProbeBootstrap::Resolve(g_gameAssembly).method;
        void* outputHandle=FindClass("UnityEngine.DirectorModule.dll","UnityEngine.Playables","PlayableOutputHandle");
        if(!outputHandle)outputHandle=FindClass("UnityEngine.CoreModule.dll","UnityEngine.Playables","PlayableOutputHandle");
        void* outputClass=FindClass("UnityEngine.DirectorModule.dll","UnityEngine.Playables","PlayableOutput");
        if(!outputClass)outputClass=FindClass("UnityEngine.CoreModule.dll","UnityEngine.Playables","PlayableOutput");
        void* animationClass=FindClass("UnityEngine.AnimationModule.dll","UnityEngine.Animations","AnimationPlayableOutput");
        const void* publicGet=outputClass?metadata.Find(klass,"GetOutput",false,{0x11,outputClass},{{0x08}}):nullptr;
        const void* internalGet=outputHandle?metadata.Find(klass,"GetOutputInternal",false,{0x02},{{0x08},{0x11,outputHandle,true}}):nullptr;
        const void* getHandle=outputClass&&outputHandle?metadata.Find(outputClass,"GetHandle",false,{0x11,outputHandle},{}):nullptr;
        const void* isNull=outputHandle?metadata.Find(outputHandle,"IsNull",false,{0x02},{}):nullptr;
        const void* outputValid=outputHandle?metadata.Find(outputHandle,"IsValid",false,{0x02},{}):nullptr;
        const void* cast=outputClass&&animationClass?metadata.Find(animationClass,"op_Explicit",true,{0x11,animationClass},{{0x11,outputClass}}):nullptr;
        const void* target=animationClass&&g_animatorKlass?metadata.Find(animationClass,"GetTarget",false,{0x12,g_animatorKlass},{}):nullptr;
        if(!publicGet||!getHandle||!isNull||!outputValid||!cast||!target){reject("输出类型或目标枚举接口未解析");return 0;}
        uint32_t a{};
        if(size(outputClass,&a)!=16||size(outputHandle,&a)!=16||size(animationClass,&a)!=16){reject("输出值类型大小不符");return 0;}
        void* expected=HelperGetActorAnimator(actorValue);
        if(!expected){reject("当前角色 Animator 不可用");return 0;}
        unsigned checked=0;bool ended=false;
        // Multiple animation outputs are allowed only when EVERY output is
        // valid and targets this actor. Count alone is not a sharing test.
        for(int index=0;index<32;++index){
            void* args[]{&index};void* ex=nullptr;
            void* boxed=g_faceRuntime.invoke(publicGet,value,args,&ex);void* raw=boxed&&!ex?g_safeBones.unbox(boxed):nullptr;
            if(!raw){
                // Some Unity builds throw at the first out-of-range index.
                // Only a successful internal false result establishes the end.
                if(internalGet){
                    alignas(16) std::array<unsigned char,16> unused{};void* fallbackArgs[]{&index,unused.data()};ex=nullptr;
                    boxed=g_faceRuntime.invoke(internalGet,value,fallbackArgs,&ex);raw=boxed&&!ex?g_safeBones.unbox(boxed):nullptr;
                    if(raw&&*static_cast<unsigned char*>(raw)==0){ended=true;break;}
                }
                reject("输出 "+std::to_string(index)+" 查询失败，无法确认完整输出列表");return 0;
            }
            alignas(16) std::array<unsigned char,16> output{};std::memcpy(output.data(),raw,16);
            boxed=g_faceRuntime.invoke(getHandle,output.data(),nullptr,&ex);raw=boxed&&!ex?g_safeBones.unbox(boxed):nullptr;
            if(!raw){reject("输出句柄读取失败");return 0;}
            alignas(16) std::array<unsigned char,16> handle{};std::memcpy(handle.data(),raw,16);
            boxed=g_faceRuntime.invoke(isNull,handle.data(),nullptr,&ex);raw=boxed&&!ex?g_safeBones.unbox(boxed):nullptr;
            if(!raw){reject("无法确认输出是否为空");return 0;}
            if(*static_cast<unsigned char*>(raw)!=0){ended=true;break;}
            boxed=g_faceRuntime.invoke(outputValid,handle.data(),nullptr,&ex);raw=boxed&&!ex?g_safeBones.unbox(boxed):nullptr;
            if(!raw||*static_cast<unsigned char*>(raw)==0){reject("输出 "+std::to_string(index)+" 句柄无效");return 0;}
            void* castArgs[]{output.data()};boxed=g_faceRuntime.invoke(cast,nullptr,castArgs,&ex);raw=boxed&&!ex?g_safeBones.unbox(boxed):nullptr;
            if(!raw){reject("输出 "+std::to_string(index)+" 不是可确认的动画输出");return 0;}
            alignas(16) std::array<unsigned char,16> animation{};std::memcpy(animation.data(),raw,16);
            void* animator=g_faceRuntime.invoke(target,animation.data(),nullptr,&ex);
            if(ex||animator!=expected){reject("输出 "+std::to_string(index)+" 指向其他对象或目标未知");return 0;}
            ++checked;
        }
        if(!ended||!checked){reject("输出为空或超过 32 项检查上限，未确认角色专用图");return 0;}
        return checked;
}


struct ActorGraphSource {
    void *sourceClass{}, *sourcePlayer{};
    alignas(16) LiveIndependentGraphProbe::Handle source{};
};
#pragma once

// One experiment-owned graph. The engine still owns the actor, costume and
// its initialized rig. The two graphs must never evaluate that rig together.
struct BorrowedActorClock {
    alignas(16) LiveIndependentGraphProbe::Handle graph{};
    void* graphClass{};
    uintptr_t player{};
    unsigned verifiedOutputs{};
    bool stoppedGameTime{};
    const void *valid{}, *playing{}, *mode{}, *setMode{}, *play{}, *stop{};
    bool SameOwner() const { return verifiedOutputs!=0; }
    int Read(const void* method,bool boolean=false) const {
        auto copy=graph;
        unsigned char flag{};
        int value{};
        if (boolean) return LiveIndependentGraphProbe::Read(method,copy.data(),flag)?int(flag):-1;
        return LiveIndependentGraphProbe::Read(method,copy.data(),value)?value:-1;
    }
    bool Bind(ActorGraphSource& sample,void* actor,bool allowStopped) {
        graph=sample.source;
        graphClass=sample.sourceClass;
        player=reinterpret_cast<uintptr_t>(sample.sourcePlayer);
        verifiedOutputs=VerifiedActorOutputs(graph.data(),graphClass,actor,[](const std::string& why){
            if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][ActorGraph] output_check=%s",why.c_str());
        });
        if (!player || !verifiedOutputs) return false;
        const auto md=GroundShadowProbeBootstrap::Resolve(g_gameAssembly).method;
        void* type=FindClass("UnityEngine.DirectorModule.dll","UnityEngine.Playables","DirectorUpdateMode");
        if (!type) type=FindClass("UnityEngine.CoreModule.dll","UnityEngine.Playables","DirectorUpdateMode");
        if (!type) return false;
        valid=md.Find(graphClass,"IsValid",false,{0x02},{});
        playing=md.Find(graphClass,"IsPlaying",false,{0x02},{});
        mode=md.Find(graphClass,"GetTimeUpdateMode",false,{0x11,type},{});
        setMode=md.Find(graphClass,"SetTimeUpdateMode",false,{0x01},{{0x11,type}});
        play=md.Find(graphClass,"Play",false,{0x01},{});
        stop=md.Find(graphClass,"Stop",false,{0x01},{});
        if (!valid || !playing || !mode || !setMode || !play || !stop || Read(valid,true)!=1) return false;
        const int update=Read(mode),running=Read(playing,true);
        if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][ActorGraph] outputs=%u update=%d playing=%d",
            verifiedOutputs,update,running);
        if (!GakuMotion::live_physics_clock::AcceptSourceClock(update,running,allowStopped)) return false;
        stoppedGameTime=update==1 && running==0;
        return true;
    }
};

struct NativeActorGraph
{
    using Handle = LiveIndependentGraphProbe::Handle;
    BorrowedActorClock clock{};


    alignas(16) Handle graph{};
    StageLoader::Handle builderPin{};
    const void *getOriginalGraph{}, *destroy{}, *rootAt{}, *nodeTime{};
    bool owned{}, originalRigChanged{};
    alignas(16) Handle suspendedOriginal{};
    bool originalSuspended{}, restoredRunningOriginal{};
    unsigned releaseFailures{};
    double nextCheck{};
    const char* reason{};

    static bool Invoke(const void* method, void* self, void** args = nullptr)
    {
        if (!method) return false;
        void* exception = nullptr;
        g_faceRuntime.invoke(method, self, args, &exception);
        return !exception;
    }

    int State(const void* method)
    {
        if (!owned) return -1;
        unsigned char value{};
        return LiveIndependentGraphProbe::Read(method, graph.data(), value) ? int(value != 0) : -1;
    }

    bool OriginalPaused() const
    {
        alignas(16) Handle current{};
        return clock.SameOwner() && clock.Read(clock.valid, true) == 1 &&
            GakuMotion::live_physics_clock::StillPaused(clock.Read(clock.mode),clock.Read(clock.playing,true),clock.stoppedGameTime) &&
            LiveIndependentGraphProbe::Read(getOriginalGraph, reinterpret_cast<void*>(clock.player), current) &&
            LiveIndependentGraphProbe::SameHandle(current, clock.graph);
    }

    bool SuspendRunningOriginal(const GakuMotion::ExactMethodMetadata& metadata)
    {
        using namespace LiveIndependentGraphProbe;

        alignas(16) Handle current{};
        if (!clock.SameOwner() || !clock.verifiedOutputs ||
            clock.Read(clock.valid, true) != 1 || clock.Read(clock.mode) != 1 ||
            clock.Read(clock.playing, true) != 1 ||
            !Read(getOriginalGraph, reinterpret_cast<void*>(clock.player), current) ||
            !SameHandle(current, clock.graph)) return false;
        const auto scanned = Inspect(clock.graphClass, current, metadata);
        if (!scanned.complete || !scanned.campusJobs) return false;

        suspendedOriginal = current;
        originalSuspended = true;
        int manualMode = 3;
        void* args[]{&manualMode};
        const bool ok = Invoke(clock.stop, current.data()) && Invoke(clock.setMode, current.data(), args) && OriginalPaused();
        if (g_hostContext.logInfo)
            g_hostContext.logInfo("[GakuMotion][IndependentActorGraph] suspended_running_original=%d campus_jobs=%d",
                int(ok), static_cast<int>(scanned.campusJobs));
        return ok;
    }

    bool Fail(const char* message)
    {
        reason = message;
        return false;
    }

    // The graph can be torn down even after the old scene is gone. Never invoke
    // the actor or destroy the borrowed rig from this cleanup path.
    bool Release()
    {
        if (owned) {
            const int valid = State(clock.valid);
            if (valid != 0) {
                // An invalidated Unity graph is already stopped and released.
                if (!GakuMotion::live_physics_clock::StopBeforeDestroy(
                    [&] { return State(clock.playing); },
                    [&] { return Invoke(clock.stop, graph.data()); },
                    [&] { return Invoke(destroy, graph.data()); })) return false;
            }
        }
        if (builderPin) StageLoader::freeHandle(builderPin);
        builderPin = nullptr;
        owned = false;
        graph = {};
        // Actor discovery can briefly lose the target without destroying its
        // graph. Use only the versioned graph handle, never the old player.
        if (originalSuspended) {
            unsigned char valid{};
            if (!LiveIndependentGraphProbe::Read(clock.valid, suspendedOriginal.data(), valid)) {
                if (++releaseFailures >= 3) {
                    if (g_hostContext.logWarn)
                        g_hostContext.logWarn("[GakuMotion][ActorGraph] abandoning suspended original graph after %u unreadable handle checks", releaseFailures);
                    suspendedOriginal = {};
                    originalSuspended = false;
                    releaseFailures = 0;
                    return true;
                }
                return false;
            }
            if (valid) {
                int gameTime = 1;
                void* args[]{&gameTime};
                if (!GakuMotion::live_physics_clock::RestoreRunningGraph(
                    [&](int& mode, unsigned char& playing) {
                        return LiveIndependentGraphProbe::Read(clock.mode,suspendedOriginal.data(),mode) &&
                            LiveIndependentGraphProbe::Read(clock.playing,suspendedOriginal.data(),playing);
                    },
                    [&]{return Invoke(clock.setMode,suspendedOriginal.data(),args);},
                    [&]{return Invoke(clock.play,suspendedOriginal.data());})) {
                    if (++releaseFailures >= 3) {
                        if (g_hostContext.logWarn)
                            g_hostContext.logWarn("[GakuMotion][ActorGraph] abandoning suspended original graph after %u failed restore attempts", releaseFailures);
                        suspendedOriginal = {};
                        originalSuspended = false;
                        releaseFailures = 0;
                        return true;
                    }
                    return false;
                }
            }
            if (g_hostContext.logInfo)
                g_hostContext.logInfo("[GakuMotion][IndependentActorGraph] original_valid=%d release_complete=1",int(valid));
            restoredRunningOriginal = valid != 0;
            suspendedOriginal = {};
            originalSuspended = false;
            releaseFailures = 0;
        }
        return true;
    }

    bool RootTime(double& time)
    {
        if (!owned) return false;
        alignas(16) Handle root{};
        int index = 0;
        void* args[]{&index};
        return LiveIndependentGraphProbe::Read(rootAt, graph.data(), root, args) &&
            !LiveIndependentGraphProbe::SameHandle(root, {}) &&
            LiveIndependentGraphProbe::Read(nodeTime, root.data(), time) && std::isfinite(time);
    }

    bool Check(double now)
    {
        // This graph remains owned and stopped by the game. Do not change
        // its mode or call Play on release. Yield if its owner resumes it.
        if (clock.stoppedGameTime && !OriginalPaused()) return Fail("source_resumed_or_replaced");
        if (now < nextCheck) return true;
        nextCheck = now + 0.25;
        {
            return (clock.stoppedGameTime || (clock.Read(clock.valid,true)==1 && clock.Read(clock.mode)==3 &&
                clock.Read(clock.playing,true)==0)) && State(clock.valid)==1 && State(clock.playing)==1;
        }

    }

    static bool RigInitialized(void* rig)
    {
        for (void* klass = g_faceRuntime.objectClass(rig); klass; klass = il2cpp_class_get_parent(klass)) {
            void* field = g_faceRuntime.findField(klass, "<isInitialized>k__BackingField");
            if (!field) continue;
            void* type = g_faceRuntime.fieldType(field);
            if (!type || g_faceRuntime.typeCode(type) != 0x02 || (g_faceRuntime.fieldFlags(field) & 0x10)) return false;
            unsigned char initialized{};
            g_faceRuntime.readField(rig, field, &initialized);
            return initialized == 1;
        }
        return false;
    }

    bool VerifyOutputs(void* animator, const Handle& job, const GakuMotion::ExactMethodMetadata& metadata)
    {
        using namespace LiveIndependentGraphProbe;
        void* output = PlayableClass("PlayableOutput");
        void* outputHandle = PlayableClass("PlayableOutputHandle");
        void* handle = PlayableClass("PlayableHandle");
        void* animation = FindClass("UnityEngine.AnimationModule.dll", "UnityEngine.Animations", "AnimationPlayableOutput");
        uint32_t align{};
        if (!output || !outputHandle || !handle || !animation || StageLoader::valueSize(output, &align) != 16 ||
            StageLoader::valueSize(outputHandle, &align) != 16 || StageLoader::valueSize(handle, &align) != 16 ||
            StageLoader::valueSize(animation, &align) != 16) return false;
        const auto get = metadata.Find(clock.graphClass, "GetOutputInternal", false, {0x02}, {{0x08}, {0x11, outputHandle, true}});
        const auto cast = metadata.Find(animation, "op_Explicit", true, {0x11, animation}, {{0x11, output}});
        const auto target = metadata.Find(animation, "GetTarget", false, {0x12, g_animatorKlass}, {});
        const auto source = metadata.Find(outputHandle, "GetSourcePlayable", false, {0x11, handle}, {});
        if (!get || !cast || !target || !source) return false;
        bool jobConnected = false;
        for (int index = 0; index < 32; ++index) {
            alignas(16) Handle value{}, typed{}, sourceHandle{};
            unsigned char present{};
            void* args[]{&index, value.data()};
            if (!Read(get, graph.data(), present, args)) return false;
            if (!present) return jobConnected;
            void* castArgs[]{value.data()};
            void* exception = nullptr;
            void* boxed = g_faceRuntime.invoke(cast, nullptr, castArgs, &exception);
            void* raw = boxed && !exception ? g_safeBones.unbox(boxed) : nullptr;
            if (!raw) return false;
            std::memcpy(typed.data(), raw, typed.size());
            if (Call(target, typed.data()) != animator || !Read(source, value.data(), sourceHandle)) return false;
            jobConnected |= SameHandle(sourceHandle, job);
        }
        return false;
    }

    // Read only the original routing. Never import a controller, clip or weight.
    bool ConnectEmptyTrack(Handle& job, void* handle, const GakuMotion::ExactMethodMetadata& md)
    {
        using namespace LiveIndependentGraphProbe;
        auto reflect=reinterpret_cast<void*(*)(void*)>(GetProcAddress(g_gameAssembly,"il2cpp_class_from_system_type"));
        void* mixer=FindClass("UnityEngine.AnimationModule.dll","UnityEngine.Animations","AnimationMixerPlayable");
        void* layer=FindClass("UnityEngine.AnimationModule.dll","UnityEngine.Animations","AnimationLayerMixerPlayable");
        const auto count=md.Find(handle,"GetInputCount",false,{0x08},{});
        const auto resize=md.Find(handle,"SetInputCount",false,{0x01},{{0x08}});
        const auto input=md.Find(handle,"GetInputHandle",false,{0x11,handle},{{0x08}});
        const auto output=md.Find(handle,"GetOutputHandle",false,{0x11,handle},{{0x08}});
        const auto type=md.Find(handle,"GetPlayableType",false,{0x12},{});
        const auto connect=md.Find(clock.graphClass,"ConnectInternal",false,{0x02},{{0x11,handle},{0x08},{0x11,handle},{0x08}});
        const auto weight=md.Find(handle,"GetInputWeightFromIndex",false,{0x0c},{{0x08}});
        const auto setWeight=md.Find(handle,"SetInputWeightFromIndex",false,{0x01},{{0x08},{0x0c}});
        if (!reflect || !mixer || !layer || !count || !resize || !input || !output || !type || !connect || !weight || !setWeight)
            return Fail("track_methods");
        auto klass=[&](Handle& h)->void* {
            void* t=Call(type,h.data());
            return t?reflect(t):nullptr;
        };
        int zero=0, one=1, ports=-1;
        void* index[]{&zero};
        alignas(16) Handle track{}, source{};
        if (!Read(count,job.data(),ports) || ports<0 || ports>1 ||
            (ports && !Read(input,job.data(),track,index))) return Fail("track_ports");
        const bool reuse=!SameHandle(track,{});
        void* kind=reuse?klass(track):mixer;
        bool matched=false;
        if (!reuse) {
            auto original=Inspect(clock.graphClass,clock.graph,md);
            int n{};
            if (original.complete && original.campusJobs==1 && Read(count,original.job.data(),n) && n==1 &&
                Read(input,original.job.data(),source,index) && !SameHandle(source,{})) {
                void* upstream=klass(source);
                if (upstream==layer || upstream==mixer) { kind=upstream; matched=true; }
            }
            uint32_t alignment{};
            if (StageLoader::valueSize(kind,&alignment)!=sizeof(Handle)) return Fail("track_size");
            const auto create=md.Find(kind,"Create",true,{0x11,kind},{{0x11,clock.graphClass},{0x08}});
            const auto get=md.Find(kind,"GetHandle",false,{0x11,handle},{});
            if (!create || !get) return Fail("track_factory");
            void* args[]{graph.data(),&zero};
            void* ex=nullptr;
            void* box=g_faceRuntime.invoke(create,nullptr,args,&ex);
            void* raw=box&&!ex?g_safeBones.unbox(box):nullptr;
            if (!raw) return Fail("track_create");
            alignas(16) Handle playable{};
            std::memcpy(playable.data(),raw,playable.size());
            if (!Read(get,playable.data(),track) || SameHandle(track,{}) || klass(track)!=kind)
                return Fail("track_handle");
            void* sizeArgs[]{&one};
            if (!ports && !Invoke(resize,job.data(),sizeArgs)) return Fail("track_resize");
            unsigned char connected{};
            void* link[]{track.data(),&zero,job.data(),&zero};
            if (!Read(connect,graph.data(),connected,link) || !connected) return Fail("track_connect");
        }
        if (kind!=mixer && kind!=layer) return Fail("track_unexpected_input");
        int slots{};
        if (!Read(count,track.data(),slots) || slots<0 || slots>32) return Fail("track_slots");
        for (int i=0;i<slots;++i) {
            Handle child{}; void* args[]{&i};
            if (!Read(input,track.data(),child,args) || !SameHandle(child,{})) return Fail("track_not_empty");
        }
        float full=1.f, actual{};
        void* set[]{&zero,&full};
        alignas(16) Handle up{}, down{};
        if (!Invoke(setWeight,job.data(),set) || !Read(weight,job.data(),actual,index) ||
            !Read(count,job.data(),ports) || !Read(input,job.data(),up,index) ||
            !Read(output,track.data(),down,index) ||
            !GakuMotion::live_physics_clock::ValidEmptyTrack(ports,SameHandle(up,track),SameHandle(down,job),actual))
            return Fail("track_readback");
        if (g_hostContext.logInfo) g_hostContext.logInfo("[GakuMotion][EmptyTrack] layer=%d reuse=%d matched=%d slots=%d connected=1 weight=1",
            int(kind==layer),int(reuse),int(matched),slots);
        return true;
    }

    bool Start(void* actor, double now)
    {
        using namespace LiveIndependentGraphProbe;
        reason = nullptr;
        originalRigChanged = false;
        restoredRunningOriginal = false;
        auto metadata = GroundShadowProbeBootstrap::Resolve(g_gameAssembly).method;
        const auto objectNew = reinterpret_cast<void*(*)(void*)>(GetProcAddress(g_gameAssembly, "il2cpp_object_new"));
        void* playerBase = FindClass("vl-unity.Runtime.dll", "VL.Animation", "AnimationPlayerBase");
        void* componentClass = FindClass("campus-submodule.Runtime.dll", "Campus.Common", "CampusActorAnimation");
        void* rigClass = FindClass("campus-submodule.Runtime.dll", "ActorAnimation", "CampusActorAnimationRig");
        void* builderClass = FindClass("campus-submodule.Runtime.dll", "ActorAnimation", "CampusActorAnimationBuilder");
        void* initClass = FindClass("campus-submodule.Runtime.dll", "ActorAnimation", "CampusActorAnimationInitializeData");
        void* scriptClass = FindClass("UnityEngine.AnimationModule.dll", "UnityEngine.Animations", "AnimationScriptPlayable");
        void* handleClass = PlayableClass("PlayableHandle");
        if (owned || originalSuspended || builderPin || !objectNew || !componentClass || !rigClass || !builderClass || !initClass ||
            !scriptClass || !handleClass || !StageLoader::newHandle || !StageLoader::freeHandle ||
            !StageLoader::valueSize || !g_getComponentInChildrenNative || !clock.graphClass) return Fail("native_types");
        uint32_t align{};
        if (StageLoader::valueSize(scriptClass, &align) != 16 || StageLoader::valueSize(handleClass, &align) != 16)
            return Fail("handle_size");
        getOriginalGraph = metadata.Find(playerBase, "GetPlayableGraph", false, {0x11, clock.graphClass}, {});
        void* classType = il2cpp_class_get_type(componentClass);
        void* type = classType ? il2cpp_type_get_object(classType) : nullptr;
        void* component = type ? g_getComponentInChildrenNative(actor, type) : nullptr;
        void* animator = HelperGetActorAnimator(actor);
        void* rig = ReferenceField(component, "_actorAnimationRig");
        void* initData = ReferenceField(component, "_initializeData");
        void* stockBuilder = ReferenceField(component, "_builder");
        void* job = ReferenceField(rig, "_job");
        void* campusJob = FindClass("campus-submodule.Runtime.dll", "ActorAnimation", "CampusActorAnimationJob");
        if (!animator || !rig || !initData || !stockBuilder || !job || !campusJob ||
            g_faceRuntime.objectClass(rig) != rigClass || g_faceRuntime.objectClass(initData) != initClass ||
            g_faceRuntime.objectClass(stockBuilder) != builderClass || g_faceRuntime.objectClass(job) != campusJob ||
            ReferenceField(component, "_animationPlayer") != reinterpret_cast<void*>(clock.player) ||
            ReferenceField(rig, "_animator") != animator || !RigInitialized(rig)) return Fail("actor_rig_ownership");

        if (!OriginalPaused() && (clock.stoppedGameTime || !SuspendRunningOriginal(metadata)))
            return Fail("original_graph_not_paused");

        const auto create = metadata.Find(clock.graphClass, "Create", true, {0x11, clock.graphClass}, {});
        destroy = metadata.Find(clock.graphClass, "Destroy", false, {0x01}, {});
        const auto ctor = metadata.Find(builderClass, ".ctor", false, {0x01}, {});
        const auto build = metadata.Find(builderClass, "Build", false, {0x01},
            {{0x12, g_animatorKlass}, {0x11, clock.graphClass}, {0x12, rigClass}});
        const auto playable = metadata.Find(builderClass, "get_playable", false, {0x11, scriptClass}, {});
        const auto getHandle = metadata.Find(scriptClass, "GetHandle", false, {0x11, handleClass}, {});
        rootAt = metadata.Find(clock.graphClass, "GetRootPlayableInternal", false, {0x11, handleClass}, {{0x08}});
        nodeTime = metadata.Find(handleClass, "GetTime", false, {0x0d}, {});
        if (!create || !destroy || !ctor || !build || !playable || !getHandle) return Fail("graph_methods");
        void* exception = nullptr;
        void* box = g_faceRuntime.invoke(create, nullptr, nullptr, &exception);
        void* raw = box && !exception ? g_safeBones.unbox(box) : nullptr;
        if (!raw) return Fail("create");
        std::memcpy(graph.data(), raw, graph.size());
        if (SameHandle(graph, clock.graph) || SameHandle(graph, {})) return Fail("graph_handle_alias");
        owned = true;
        if (State(clock.valid) != 1 || State(clock.playing) != 0) return Fail("new_graph_state");
        void* builder = objectNew(builderClass);
        builderPin = builder ? StageLoader::newHandle(builder, false) : nullptr;
        if (!builderPin || !Invoke(ctor, builder)) return Fail("builder");
        void* args[]{animator, graph.data(), rig};
        const bool built = Invoke(build, builder, args);
        originalRigChanged = ReferenceField(component, "_actorAnimationRig") != rig ||
            ReferenceField(rig, "_animator") != animator || ReferenceField(rig, "_job") != job || !RigInitialized(rig);
        if (!built || originalRigChanged || !OriginalPaused())
            return Fail("build_or_rig_changed");
        alignas(16) Handle script{}, jobHandle{};
        if (!Read(playable, builder, script) || !Read(getHandle, script.data(), jobHandle) || SameHandle(jobHandle, {}) ||
            !VerifyOutputs(animator, jobHandle, metadata)) return Fail("job_output_binding");
        if (!ConnectEmptyTrack(jobHandle,handleClass,metadata)) return false;
        const auto scanned = Inspect(clock.graphClass, graph, metadata);
        if (!scanned.complete || scanned.campusJobs != 1 || !SameHandle(scanned.job,jobHandle) || scanned.motionClips != 0) return Fail("graph_contents");
        int gameTime = 1;
        void* modeArgs[]{&gameTime};
        if (!Invoke(clock.setMode, graph.data(), modeArgs) || !OriginalPaused() ||
            !Invoke(clock.play, graph.data()) || State(clock.playing) != 1) return Fail("graph_play");
        nextCheck = now;
        return true;
    }
};

	bool ResetMotionSkin(void* actor, void* animator)
	{
		using namespace LiveIndependentGraphProbe;
		if (!actor || !animator || !g_getComponentInChildrenNative || !il2cpp_class_get_type ||
			!il2cpp_type_get_object || !il2cpp_class_get_parent || !g_faceRuntime.objectClass ||
			!g_faceRuntime.invoke || !g_faceRuntime.findField || !g_faceRuntime.readField ||
			!g_faceRuntime.fieldType || !g_faceRuntime.fieldFlags || !g_faceRuntime.typeCode ||
			HelperGetActorAnimator(actor)!=animator) return false;
		void* klass=FindClass("campus-submodule.Runtime.dll","Campus.Common","CampusActorAnimation");
		if (!klass) klass=FindClass("Assembly-CSharp.dll","Campus.Common","CampusActorAnimation");
		void* type=klass ? il2cpp_class_get_type(klass) : nullptr;
		void* object=type ? il2cpp_type_get_object(type) : nullptr;
		void* component=object ? g_getComponentInChildrenNative(actor,object) : nullptr;
		if (!component || g_faceRuntime.objectClass(component)!=klass) return false;
		void* rig=ReferenceField(component,"_actorAnimationRig");
		if (!rig || ReferenceField(rig,"_animator")!=animator || !NativeActorGraph::RigInitialized(rig)) return false;
		// Same native component method as Stage ResetActorPhysics. No raw Swing cache writes.
		const auto metadata=GroundShadowProbeBootstrap::Resolve(g_gameAssembly).method;
		const void* method=nullptr;
		for (void* c=klass;c && !method;c=il2cpp_class_get_parent(c))
			method=metadata.Find(c,"ResetDynamicSkin",false,{0x01},{});
		if (!method) return false;
		void* exception=nullptr;
		g_faceRuntime.invoke(method,component,nullptr,&exception);
		return !exception;
	}


struct Lease {
    NativeActorGraph graph;
    void* animator{};
    uint64_t sequence{};
    double lastWrite{};
    bool disabled{};
    unsigned stallTicks{};
    double lastPublish{};
    bool confirmed{};
    int seek{};
};
inline std::recursive_mutex leasesMutex;
inline std::unordered_map<void*,Lease> leases;

inline bool Release(void* actor) {
    std::lock_guard<std::recursive_mutex> lock(leasesMutex);
    bool ok=true;
    for (auto it=leases.begin();it!=leases.end();) {
        if (actor && it->first!=actor) { ++it; continue; }
        if (!it->second.graph.Release()) { it->second.disabled=true; ok=false; ++it; }
        else it=leases.erase(it);
    }
    return ok;
}

inline bool Bind(void* actor, NativeActorGraph& graph, bool allowStopped=false) {
    using namespace LiveIndependentGraphProbe;
    if (!actor || !g_getComponentInChildrenNative || !il2cpp_class_get_type || !il2cpp_type_get_object ||
        !il2cpp_class_get_parent || !g_faceRuntime.invoke || !g_faceRuntime.objectClass || !g_faceRuntime.findField ||
        !g_faceRuntime.readField || !g_faceRuntime.fieldType || !g_faceRuntime.typeCode || !g_faceRuntime.fieldFlags ||
        !g_safeBones.unbox || !StageLoader::valueSize || !g_gameAssembly) return false;
    auto* c=FindClass("campus-submodule.Runtime.dll","Campus.Common","CampusActorAnimation");
    auto* b=FindClass("vl-unity.Runtime.dll","VL.Animation","AnimationPlayerBase");
    auto* t=c?il2cpp_class_get_type(c):nullptr;
    auto* o=t?il2cpp_type_get_object(t):nullptr;
    auto* component=o?g_getComponentInChildrenNative(actor,o):nullptr;
    ActorGraphSource src;
    src.sourceClass=PlayableClass("PlayableGraph");
    src.sourcePlayer=ReferenceField(component,"_animationPlayer");
    if (!c || !component) return graph.Fail("actor_animation_missing");
    if (!src.sourceClass || !b) return graph.Fail("graph_types_missing");
    if (!src.sourcePlayer) return graph.Fail("player_not_ready");
    auto* klass=g_faceRuntime.objectClass(src.sourcePlayer);
    while (klass && klass!=b) klass=il2cpp_class_get_parent(klass);
    uint32_t align{};
    if (!klass || StageLoader::valueSize(src.sourceClass,&align)!=16) return graph.Fail("player_layout");
    auto md=GroundShadowProbeBootstrap::Resolve(g_gameAssembly).method;
    auto method=md.Find(b,"GetPlayableGraph",false,{0x11,src.sourceClass},{});
    if (!method || !Read(method,src.sourcePlayer,src.source)) return graph.Fail("source_graph_read");
    if (!graph.clock.Bind(src,actor,allowStopped))
        return graph.Fail(graph.clock.verifiedOutputs?"source_clock_state":"source_outputs");
    return true;
}

inline void Published(const GbbFrame& packet,const GbbStatus& status,bool pending) {
    auto& core=GakuMotion::Core::Instance();
    auto* actor=packet.actor;
    if (pending && (!StudioRuntime::Current().allowed || core.performancePanel.active ||
        !core.PlayerForActor(actor) || core.injectionPolicy.Read().captureDepth ||
        core.ensembleRestoreUnconfirmed || GakuMotion::VisualHandoff::Requested())) return;
    if (!actor || !packet.animator || !packet.bone_count || !core.config.independentActorGraph ||
        !core.InjectionAllowed() || core.captureSuspended || core.player.scrubbing ||
        core.player.state==GakuMotion::PlaybackState::Stopped) return;
    std::lock_guard<std::recursive_mutex> lock(leasesMutex);
    auto& lease=leases[actor];
    auto& graph=lease.graph;
    if (lease.animator && lease.animator!=packet.animator) {
        if (!graph.Release()) {
            lease.disabled=true;
            g_capturePhysicsUnconfirmed=true;
            return;
        }
        lease=Lease{};
    }
    if (lease.disabled) return;
    const double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    lease.lastPublish=now;
    const bool starting=!graph.owned;
    bool ok=true;
    if (starting) {
        lease.animator=packet.animator;
        lease.lastWrite=now;
        lease.sequence=status.sequence;
        lease.stallTicks=0;
        ok=Bind(actor,graph,true) && graph.Start(actor,now);
        if (ok && g_hostContext.logInfo) g_hostContext.logInfo(
            "[GakuMotion][ActorGraph] empty_track=1 motion_clips=0 pending=%d bones=%u",int(pending),packet.bone_count);
    } else {
        if (status.actor==actor && status.injected && status.writes && status.sequence!=lease.sequence) {
            if (!lease.confirmed && g_hostContext.logInfo) g_hostContext.logInfo(
                "[GakuMotion][ActorGraph] native_confirmed=1 writes=%u",status.writes);
            lease.confirmed=true;
            lease.sequence=status.sequence;
            lease.lastWrite=now;
            lease.stallTicks=0;
        } else if (now-lease.lastWrite>=2.0) {
            ++lease.stallTicks;
        }
        const bool stalled=now-lease.lastWrite>=2.0 && lease.stallTicks>=10;
        if (stalled && !graph.reason) graph.reason="swing_write_stalled";
        ok=packet.animator==lease.animator && graph.Check(now) && !stalled;
    }
    if (ok && (starting || lease.seek!=core.player.SeekCount())) {
        lease.seek=core.player.SeekCount();
        ok=ResetMotionSkin(actor,packet.animator);
        if (!ok) graph.reason="reset_dynamic_skin_failed";
    }
    if (!ok) {
        lease.disabled=true;
        const bool restored=graph.Release();
        if (!restored) g_capturePhysicsUnconfirmed=true;
        if (g_hostContext.logWarn) g_hostContext.logWarn("[GakuMotion][ActorGraph] fallback=%s restored=%d",
            graph.reason?graph.reason:"binding_or_swing",int(restored));
    }
}

inline void Tick(GakuMotion::Core& core) {
    const bool active=core.config.independentActorGraph && core.config.secondaryPhysicsBackend==2 &&
        core.InjectionAllowed() && !core.captureSuspended && core.player.state!=GakuMotion::PlaybackState::Stopped;
    std::lock_guard<std::recursive_mutex> lock(leasesMutex);
    for (auto it=leases.begin();it!=leases.end();) {
        auto* actor=it->first;
        auto& lease=it++->second;
        const double now=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (!active || !core.PlayerForActor(actor) || (!lease.disabled && now-lease.lastPublish>2.0)) {
            if (!Release(actor)) g_capturePhysicsUnconfirmed=true;
        } else if (lease.disabled && (lease.graph.owned || lease.graph.originalSuspended)) {
            if (!lease.graph.Release()) g_capturePhysicsUnconfirmed=true;
        }
    }
}
}
