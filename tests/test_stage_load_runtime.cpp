#include "GkVisualHandoff.hpp"
// Exercise the production resource-name detour at its IL2CPP/host boundary.
// A redirected string is not evidence that a scene finished loading.
#include "GakuPlugin.h"
#include "GkExactMethod.hpp"
#include "GkStageLoadPolicy.hpp"
#include "GkLiveAspectLifecycle.hpp"
#include "GkLiveAspectProjection.hpp"
#include "GkBgmSuppression.hpp"
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace GakuMotion::host
{
    inline GakuHookService hooks{};
    template<class... Args> void Info(const char*, Args...) {}
    template<class... Args> void Warn(const char*, Args...) {}
}

namespace GakuMotion
{
    struct FakeStageManager
    {
        std::string selected;
        std::string GetLoadReplacementKey() const { return selected; }
    };
    struct Core
    {
        FakeStageManager stageManager;
        std::recursive_mutex stateMutex;
        static Core& Instance() { static Core value; return value; }
    };
}

namespace StageRuntimeHarness
{
    struct Il2CppString
    {
        void* klass{};
        void* monitor{};
        int32_t length{};
        char16_t chars[257]{};
    };
    inline std::vector<std::unique_ptr<Il2CppString>> strings;
    inline int allocations{}, failAllocation{};
    void* Text(std::string_view value)
    {
        auto result = std::make_unique<Il2CppString>();
        result->length = static_cast<int32_t>(value.size());
        for (size_t i = 0; i < value.size() && i < 257; ++i)
            result->chars[i] = static_cast<unsigned char>(value[i]);
        void* address = result.get();
        strings.push_back(std::move(result));
        return address;
    }
    void* NewString(const char* value)
    {
        ++allocations;
        return allocations == failAllocation ? nullptr : Text(value);
    }
    std::string Value(void* value)
    {
        if (!value) return {};
        const auto* str = static_cast<const Il2CppString*>(value);
        std::string result;
        for (int32_t i = 0; i < str->length; ++i) result += static_cast<char>(str->chars[i]);
        return result;
    }

    struct MetadataClass
    {
        const char* name{};
        bool valueType{};
        int size{};
        uint32_t alignment{};
    };
    struct MetadataType { int code{}; void* klass{}; bool byRef{}; };
    struct MetadataMethod
    {
        void* pointer{};
        const char* name{"GetEnvAssetId"};
        void* owner{};
        MetadataType returns{0x0e};
        std::array<MetadataType, 2> parameters{{{0x0e}, {0x11}}};
        uint32_t count{2}, flags{0x96};
        bool generic{}, inflated{};
    };
    inline MetadataClass ruleClass{"ABRule"}, photoClass{"PhotoBackground"},
        enumClass{"PhotoBackgroundTimeType", true, 4, 4}, otherClass{"Other", true, 4, 4};
    inline std::vector<MetadataClass*> nestedClasses;
    inline std::vector<MetadataMethod*> methods;
    const MetadataMethod& Method(const void* value) { return *static_cast<const MetadataMethod*>(value); }
    const void* Methods(void*, void** iterator)
    {
        const auto index = reinterpret_cast<uintptr_t>(*iterator);
        if (index >= methods.size()) return nullptr;
        *iterator = reinterpret_cast<void*>(index + 1);
        return methods[index];
    }
    const char* MethodName(const void* value) { return Method(value).name; }
    uint32_t MethodCount(const void* value) { return Method(value).count; }
    uint32_t MethodFlags(const void* value, uint32_t* implementation)
    { *implementation = 0; return Method(value).flags; }
    bool MethodGeneric(const void* value) { return Method(value).generic; }
    bool MethodInflated(const void* value) { return Method(value).inflated; }
    void* MethodClass(const void* value) { return Method(value).owner; }
    void* MethodParameter(const void* value, uint32_t index)
    { return index < 2 ? const_cast<MetadataType*>(&Method(value).parameters[index]) : nullptr; }
    void* MethodResult(const void* value) { return const_cast<MetadataType*>(&Method(value).returns); }
    int TypeCode(void* value) { return static_cast<MetadataType*>(value)->code; }
    bool TypeByRef(void* value) { return static_cast<MetadataType*>(value)->byRef; }
    void* TypeClass(void* value) { return static_cast<MetadataType*>(value)->klass; }
    const char* ClassName(void* value) { return static_cast<MetadataClass*>(value)->name; }
    bool ClassValueType(void* value) { return static_cast<MetadataClass*>(value)->valueType; }
    int ValueSize(void* value, uint32_t* alignment)
    { *alignment = static_cast<MetadataClass*>(value)->alignment; return static_cast<MetadataClass*>(value)->size; }
    void* NestedTypes(void* owner, void** iterator)
    {
        if (owner != &ruleClass) return nullptr;
        const auto index = reinterpret_cast<uintptr_t>(*iterator);
        if (index >= nestedClasses.size()) return nullptr;
        *iterator = reinterpret_cast<void*>(index + 1);
        return nestedClasses[index];
    }
    void* FindClass(const char* image, const char* namespaze, const char* name)
    {
        if (std::strcmp(image, "Assembly-CSharp.dll")) return nullptr;
        if (!std::strcmp(namespaze, "Campus.Common.AssetNames") && !std::strcmp(name, "ABRule")) return &ruleClass;
        if (!std::strcmp(namespaze, "Campus.Common.Proto.Client.Enums") &&
            !std::strcmp(name, "PhotoBackgroundTimeType")) return &enumClass;
        return nullptr;
    }
    namespace StageLoader
    {
        inline GakuMotion::ExactMethodMetadata metadata{};
        inline void* (*stringNew)(const char*) = NewString;
        inline int (*valueSize)(void*, uint32_t*) = ValueSize;
    }
    inline GakuMotion::injection::OwnerSnapshot g_sceneOwner, observedOwner;
    inline std::atomic<bool> g_runtimeReady{true};
    inline bool g_activeSceneVerified{}, observedVerified{}, unityThread{};
    inline std::string g_verifiedOwnerSceneName, observedPresenter, observedActive;
    inline int refreshCalls{};
    inline bool forcedRefresh{};
    namespace SceneOwnerRuntime { inline std::string cachedActiveScene; }
    namespace StageInterop
    {
        inline bool externalBackgroundOwned{};
        bool OwnsPhotographyBackground() { return externalBackgroundOwned; }
    }
    bool ProtectionOnUnityThread() { return unityThread; }
    void RefreshProtectedContext(bool force)
    {
        ++refreshCalls;
        forcedRefresh = force;
        g_sceneOwner = observedOwner;
        g_activeSceneVerified = observedVerified;
        g_verifiedOwnerSceneName = observedPresenter;
        SceneOwnerRuntime::cachedActiveScene = observedActive;
    }

#include "GkStageLoadOverride.hpp"

    namespace seam = StageLoadOverride;
    inline int passed{}, failed{};
    void Check(bool condition, const char* description)
    {
        if (condition) ++passed;
        else { ++failed; std::printf("[FAIL] %s\n", description); }
    }

    struct Call { int count{}; void* background{}; int time{}; const void* method{}; };
    inline Call nativeCall;
    inline int methodToken{}, otherMethodToken{}, targetToken{};
    inline void* nativeResult{};
    inline int acquireCalls{}, releaseCalls{};
    inline bool releaseDisabled{}, publishOriginal{true};
    inline GakuStatus acquireStatus{GAKU_OK}, releaseStatus{GAKU_OK};
    inline void* acquiredTarget{}, *releasedTarget{}, *acquiredDetour{};
    void* NativeGetEnv(void* background, int time, const void* method)
    {
        nativeCall = {nativeCall.count + 1, background, time, method};
        return nativeResult;
    }
    GakuStatus Acquire(void*, uint32_t count, const GakuHookRequest* requests)
    {
        ++acquireCalls;
        Check(count == 1, "install acquires exactly one resource-name hook");
        acquiredTarget = requests[0].target;
        acquiredDetour = requests[0].detour;
        if (publishOriginal) *requests[0].original = reinterpret_cast<void*>(NativeGetEnv);
        return acquireStatus;
    }
    GakuStatus Release(void*, void* value)
    {
        ++releaseCalls;
        releaseDisabled = !seam::enabled.load();
        releasedTarget = value;
        return releaseStatus;
    }
    void Reset()
    {
        allocations = failAllocation = refreshCalls = acquireCalls = releaseCalls = 0;
        forcedRefresh = releaseDisabled = false;
        acquiredTarget = releasedTarget = acquiredDetour = nullptr;
        acquireStatus = releaseStatus = GAKU_OK;
        publishOriginal = true;
        nativeCall = {};
        nativeResult = Text("env_3d_adv_studio-01-00-noon");
        GakuMotion::stage_load::receipt.Clear();
        GakuMotion::Core::Instance().stageManager.selected = "env_3d_live_all001-00-noon";
        g_runtimeReady = true;
        StageInterop::externalBackgroundOwned = false;
        unityThread = observedVerified = g_activeSceneVerified = true;
        observedOwner = {true, 0x1234, 17, true, GakuMotion::injection::OwnerRole::Photography, false};
        g_sceneOwner = observedOwner;
        observedPresenter = g_verifiedOwnerSceneName = "Photography";
        observedActive = SceneOwnerRuntime::cachedActiveScene = "env_3d_adv_studio-01-00-noon";
        StageLoader::stringNew = NewString;
        StageLoader::valueSize = ValueSize;
        GakuMotion::host::hooks = {};
        GakuMotion::host::hooks.acquireBatch = Acquire;
        GakuMotion::host::hooks.release = Release;
        seam::original = NativeGetEnv;
        seam::enabled = true;
        seam::envMethod = &methodToken;
        seam::target = nullptr;
        seam::attempted = true;
        seam::nestedTypes = NestedTypes;
        seam::className = ClassName;
        seam::samples = seam::changes = 0;
        for (auto& entry : seam::entries) entry.store(0);
        enumClass = {"PhotoBackgroundTimeType", true, 4, 4};
        nestedClasses = {&photoClass};
        methods.clear();
        auto& api = StageLoader::metadata;
        api.methods = Methods; api.name = MethodName; api.count = MethodCount;
        api.flags = MethodFlags; api.generic = MethodGeneric; api.inflated = MethodInflated;
        api.declaringClass = MethodClass; api.parameter = MethodParameter; api.result = MethodResult;
        api.typeCode = TypeCode; api.byRef = TypeByRef; api.classFromType = TypeClass;
    }
    bool NativePreserved(void* background, int time, const void* method, void* result)
    {
        return nativeCall.count == 1 && nativeCall.background == background && nativeCall.time == time &&
            nativeCall.method == method && result == nativeResult && allocations == 0;
    }
    void TestDetour()
    {
        void* background = Text("studio-01-00");
        for (int refusal = 0; refusal < 9; ++refusal)
        {
            Reset();
            if (refusal == 0) seam::enabled = false;
            if (refusal == 1) g_runtimeReady = false;
            if (refusal == 2) unityThread = false;
            if (refusal == 3) observedVerified = false;
            if (refusal == 4) observedOwner.role = GakuMotion::injection::OwnerRole::Other;
            if (refusal == 5) observedOwner.confirmed = false;
            if (refusal == 6) observedOwner.sceneLoaded = false;
            if (refusal == 7) observedPresenter = "Live";
            if (refusal == 8) observedActive = "env_3d_live_courtyard-00-00-noon";
            void* result = seam::GetEnvAssetId(background, 7, &methodToken);
            Check(NativePreserved(background, 7, &methodToken, result), "denied detour forwards every input and native return exactly once");
            Check(refusal < 3 ? refreshCalls == 0 : refreshCalls == 1 && forcedRefresh,
                "worker/unready/disabled calls avoid managed refresh while current owner is read on the Unity thread");
            Check(GakuMotion::stage_load::receipt.target.empty(), "denied request cannot create a stage receipt");
        }
        Reset();
        GakuMotion::VisualHandoff::Request(1);
        void* forwarded = seam::GetEnvAssetId(background, 7, &methodToken);
        Check(NativePreserved(background, 7, &methodToken, forwarded) && refreshCalls == 0,
            "Actors request suppresses Motion replacement immediately");
        GakuMotion::VisualHandoff::Request(0);
        Reset();
        StageInterop::externalBackgroundOwned = true;
        void* result = seam::GetEnvAssetId(background, 7, &methodToken);
        Check(NativePreserved(background, 7, &methodToken, result) && refreshCalls == 0 &&
            GakuMotion::stage_load::receipt.target.empty(),
            "an external background lease defers the Motion replacement and forwards the native request");
        StageInterop::externalBackgroundOwned = false;
        result = seam::GetEnvAssetId(background, 7, &methodToken);
        Check(Value(result) == "env_3d_live_all001-00-noon" && nativeCall.count == 2 &&
            allocations == 1 && refreshCalls == 1 && GakuMotion::stage_load::receipt.owner.SameOwner(observedOwner),
            "releasing the external lease restores the saved Motion replacement on the next native request");

        Reset();
        nativeResult = reinterpret_cast<void*>(1);
        result = seam::GetEnvAssetId(background, 2, &otherMethodToken);
        Check(NativePreserved(background, 2, &otherMethodToken, result) && refreshCalls == 0,
            "an unrelated folded MethodInfo never reads an arbitrary native result as a string");
        for (const char* key : {"", "unknown", "mdl_chr_ttmr-casl-0000_body", "ENV_3D_STAGE"})
        {
            Reset(); nativeResult = Text(key);
            result = seam::GetEnvAssetId(background, 3, &methodToken);
            Check(NativePreserved(background, 3, &methodToken, result), "non-scene resource names retain native identity");
        }
        Reset(); nativeResult = nullptr;
        result = seam::GetEnvAssetId(background, 3, &methodToken);
        Check(NativePreserved(background, 3, &methodToken, result), "null native result is preserved");
        for (int malformed = 0; malformed < 4; ++malformed)
        {
            Reset(); auto* text = static_cast<Il2CppString*>(nativeResult);
            if (malformed == 0) text->length = 257;
            if (malformed == 1) text->length = -1;
            if (malformed == 2) text->chars[8] = 0;
            if (malformed == 3) text->chars[8] = 0x4e00;
            result = seam::GetEnvAssetId(background, 9, &methodToken);
            Check(NativePreserved(background, 9, &methodToken, result), "oversized, negative-length, NUL and non-ASCII scene results fail closed");
        }
        for (const char* selection : {"", "env_3d_live_hski001-00-noon", "env_3d_live_all001-00-noon_extra"})
        {
            Reset(); GakuMotion::Core::Instance().stageManager.selected = selection;
            result = seam::GetEnvAssetId(background, 1, &methodToken);
            Check(NativePreserved(background, 1, &methodToken, result), "native selection and targets outside the exact standard-stage allowlist remain native");
        }
        Reset(); failAllocation = 1;
        result = seam::GetEnvAssetId(background, 6, &methodToken);
        Check(result == nativeResult && nativeCall.count == 1 && allocations == 1 && GakuMotion::stage_load::receipt.target.empty(),
            "allocation failure preserves native return and creates no receipt");
        for (const char* selection : {"env_3d_live_all001-00-noon", "env_3d_prod_hifstage-00-00-noon", "env_3d_live_courtyard-00-00-noon"})
        {
            Reset(); GakuMotion::Core::Instance().stageManager.selected = selection;
            result = seam::GetEnvAssetId(background, 19, &methodToken);
            Check(Value(result) == selection && result != nativeResult && nativeCall.count == 1 && nativeCall.background == background &&
                nativeCall.time == 19 && nativeCall.method == &methodToken && allocations == 1,
                "allowed request changes only returned key after exactly one native call with original arguments");
            Check(GakuMotion::stage_load::receipt.owner.SameOwner(observedOwner) && GakuMotion::stage_load::receipt.target == selection,
                "receipt binds the request to the fresh exact Photography owner and selected target");
        }
        Reset(); nativeResult = Text("env_3d_live_all001-00-noon");
        result = seam::GetEnvAssetId(background, 0, nullptr);
        Check(result == nativeResult && allocations == 0 && nativeCall.count == 1 && !nativeCall.method &&
            GakuMotion::stage_load::receipt.owner.SameOwner(observedOwner),
            "equal resource key preserves pointer identity and records same owner's request without allocation");
    }
    void TestInstall()
    {
        MetadataMethod valid;
        valid.pointer = &targetToken; valid.owner = &photoClass; valid.parameters[1].klass = &enumClass;
        for (int refusal = 0; refusal < 19; ++refusal)
        {
            Reset(); seam::enabled = false; seam::attempted = false; seam::original = nullptr;
            MetadataMethod candidate = valid, alternate = valid; methods = {&candidate};
            if (refusal == 0) enumClass.size = 8;
            if (refusal == 1) enumClass.alignment = 8;
            if (refusal == 2) StageLoader::valueSize = nullptr;
            if (refusal == 3) seam::nestedTypes = nullptr;
            if (refusal == 4) seam::className = nullptr;
            if (refusal == 5) nestedClasses.clear();
            if (refusal == 6) nestedClasses = {&photoClass, &photoClass};
            if (refusal == 7) candidate.flags &= ~0x10u;
            if (refusal == 8) candidate.parameters[0].byRef = true;
            if (refusal == 9) candidate.parameters[1].klass = &otherClass;
            if (refusal == 10) candidate.parameters[1].byRef = true;
            if (refusal == 11) candidate.returns.code = 0x11;
            if (refusal == 12) candidate.generic = true;
            if (refusal == 13) candidate.inflated = true;
            if (refusal == 14) methods.push_back(&alternate);
            if (refusal == 15) StageLoader::stringNew = nullptr;
            if (refusal == 16) GakuMotion::host::hooks.acquireBatch = nullptr;
            if (refusal == 17) GakuMotion::host::hooks.release = nullptr;
            if (refusal == 18) candidate.owner = &otherClass;
            Check(!seam::Install() && !seam::enabled && acquireCalls == 0,
                "unverified enum layout, nested type, exact metadata or host service prevents acquisition");
        }
        Reset(); seam::enabled = false; seam::attempted = false; seam::original = nullptr; methods = {&valid};
        Check(seam::Install() && seam::enabled && seam::envMethod == &valid && seam::target == &targetToken &&
            seam::original == NativeGetEnv && acquiredDetour == reinterpret_cast<void*>(seam::GetEnvAssetId),
            "exact static string-returning metadata and verified enum layout install the production detour");
        Check(seam::Install() && acquireCalls == 1, "repeated install does not acquire another lease");
        for (bool published : {false, true})
        {
            Reset(); seam::enabled = false; seam::attempted = false; seam::original = nullptr; methods = {&valid};
            acquireStatus = GAKU_E_INTERNAL; publishOriginal = published;
            Check(!seam::Install() && !seam::enabled && acquireCalls == 1 && releaseCalls == (published ? 1 : 0),
                "failed acquisition stays disabled and cleans up any published trampoline lease");
        }
    }
    struct TestAudioCategory { bool muted{}; uint64_t generation{1}; };
    bool AudioThread(void*) { return true; }
    GakuMotion::bgm::ReadStatus ResolveAudio(void* ctx, GakuMotion::bgm::Target& target)
    {
        target = {1, static_cast<TestAudioCategory*>(ctx)->generation, 2, GakuMotion::bgm::Scope::SoundEffectsOnly};
        return GakuMotion::bgm::ReadStatus::Ok;
    }
    GakuMotion::bgm::ReadStatus ReadAudio(void* ctx, const GakuMotion::bgm::Target&, GakuMotion::bgm::MuteState& state)
    { state = {static_cast<TestAudioCategory*>(ctx)->muted, 0}; return GakuMotion::bgm::ReadStatus::Ok; }
    GakuMotion::bgm::WriteResult WriteAudio(void* ctx, const GakuMotion::bgm::Target&, const GakuMotion::bgm::MuteState& expected, bool muted)
    {
        using namespace GakuMotion::bgm;
        auto& value = *static_cast<TestAudioCategory*>(ctx);
        if (value.muted != expected.muted) return {WriteStatus::Conflict};
        value.muted = muted;
        return {WriteStatus::Applied, {muted, 0}, true};
    }
    void TestSoundEffectSwitch()
    {
        using namespace GakuMotion::bgm;
        for (bool originallyMuted : {false, true})
        {
            TestAudioCategory category{originallyMuted};
            Backend backend{&category, AudioThread, ResolveAudio, ReadAudio, WriteAudio};
            Lease lease;
            lease.Sync(backend, true, 1);
            Check(category.muted, "sound-effect switch mutes its identified category");
            lease.Sync(backend, false, 1);
            Check(category.muted == originallyMuted, "switch off restores the original mute setting");
            lease.Sync(backend, true, 1);
            Check(ReleaseForCapture(lease) && category.muted == originallyMuted, "native capture releases sound-effect mute before capture");
        }
    }
    void TestShutdown()
    {
        void* background = Text("studio-01-00");
        for (auto status : {GAKU_OK, GAKU_E_INTERNAL})
        {
            Reset(); seam::target = &targetToken; releaseStatus = status; seam::Shutdown();
            Check(!seam::enabled && releaseCalls == 1 && releaseDisabled && releasedTarget == &targetToken,
                "shutdown disables redirection before releasing exact target lease");
            Check(status == GAKU_OK ? !seam::target && !seam::attempted : seam::target == &targetToken && seam::attempted,
                "release success clears identity while failure retains identity for cleanup");
            void* result = seam::GetEnvAssetId(background, 43, &methodToken);
            Check(seam::original == NativeGetEnv && NativePreserved(background, 43, &methodToken, result) && refreshCalls == 0,
                "post-shutdown detour retains valid original and forwards unchanged inputs and result");
        }
    }
}

int main()
{
    using namespace StageRuntimeHarness;
    {
        using namespace GakuMotion::injection;
        using namespace GakuMotion::stage_load;
        OwnerSnapshot owner{true, 7, -62858, true, OwnerRole::Photography};
        GakuMotion::live_takeover::AspectLifecycle aspect;
        using namespace GakuMotion::live_aspect;
        for (float zoom : {0.8f,1.5f,3.f}) {
            Projection lens{};
            lens[0]=zoom; lens[5]=2.35f*zoom; lens[9]=.2f;
            Check(ExpandLiveCameraProjection(lens,2.35f,2.35f,16.f/9),"native lens expands");
            Check(std::abs(lens[0]-zoom)<.001f && std::abs(lens[5]-zoom*16/9)<.001f &&
                lens[9]<.16f,"preserve width and expand vertical lens shift");
            Check(!ExpandLiveCameraProjection(lens,1.f,2.35f,16.f/9),"ignore unrelated camera");
        }
        {
            constexpr float output=16.f/9.f;
            const LensSample prior{31.2853f,{56.4015f,24.f}};
            const float native=prior.Aspect();
            Projection before{};
            before[0]=1.10938f; before[5]=2.60711f;
            Check(prior.MatchesNative(before,2.35f),"recognize the wide physical lens before switching");
            Check(!LensSample{75.f,prior.sensor}.MatchesNative(before,2.35f),"reject stale lens calibration");
            // Replay the same camera while its sensor narrows and Unity temporarily
            // reports 40 degrees. Include both sides of that FOV and a long lens.
            for (float focal : {31.2853f,36.501f,75.f,180.f,31.2853f}) {
                const float expected=2.f*focal/prior.sensor[0];
                for (float vertical : {focal/12.f,2.74748f}) {
                    Projection lens{};
                    lens[0]=vertical/output; lens[5]=vertical;
                    lens[8]=.07f; lens[9]=.2f; lens[12]=-.09f; lens[13]=.1f; lens[11]=-1.f;
                    const LensSample switched{focal,{42.6667f,24.f}};
                    Check(ExpandLiveCameraProjection(lens,output,native,output,switched),"switched sensor expands per frame");
                    Check(std::abs(lens[0]-expected)<.0001f && std::abs(lens[5]-expected*output)<.0001f,
                        "preserve both horizontal edges while focal length changes");
                    Check(lens[8]==.07f && lens[12]==-.09f && lens[11]==-1.f &&
                        std::abs(lens[9]/output-.2f/native)<.00001f && std::abs(lens[13]/output-.1f/native)<.00001f,
                        "keep off-center subject at the same pixel position");
                }
            }
            Projection explicitWide=before;
            Check(ExpandLiveCameraProjection(explicitWide,output,native,output,{75.f,prior.sensor}) &&
                explicitWide[0]==before[0],"retain an explicit native matrix on a 16:9 camera");
            for (auto lens : {LensSample{}, LensSample{75.f,{36.f,24.f}}, LensSample{75.f,{42.f,0.f}}}) {
                Projection fallback{};
                fallback[0]=3.f/output; fallback[5]=3.f;
                Check(ExpandLiveCameraProjection(fallback,output,native,output,lens) &&
                    std::abs(fallback[0]-3.f/native)<.0001f,"fallback uses current projection only");
            }
            Projection portrait{};
            portrait[0]=16.f; portrait[5]=9.f;
            Check(!ExpandLiveCameraProjection(portrait,output,native,output,prior) && portrait[0]==16.f,
                "do not modify portrait or other unsupported projections");
        }
        {
            // A screen-space movie quad laid out by Unity before the main pass.
            // Its half extents are in camera space at unit depth. The actor
            // lens expands vertically while the video keeps covering the view.
            int main{}, monitor{}, background{}, overlay{}, replacement{};
            MovieCanvases movies;
            using Binding = MovieCanvases::Binding;
            Binding bg{&background,1,&main,true}, fg{&overlay,1,&main,false};
            auto resolve = [&](int id) { return id == 7 ? bg : fg; };
            unsigned writes{};
            auto record = [&](void*) { ++writes; return true; };
            Check(!movies.Sync(&main,false,resolve,record),"a Live with no movie has no canvas work");
            movies.Add(0,&background);
            movies.Add(7,&background);
            movies.Add(7,&background);
            movies.Add(9,&overlay);
            Check(movies.Size()==2,"deduplicate video tracks sharing one canvas");
            constexpr float output = 16.f/9.f;
            constexpr float native = 56.4015f/24.f;
            for (float focal : {70.7835f,71.1208f,32.f,160.f,70.7835f}) {
                Projection current{};
                current[5] = focal / 12.f;
                current[0] = current[5] / output;
                const auto original = current;
                float width = 1.f/current[0], height = 1.f/current[5];
                const auto covers = [&] {
                    return std::abs(width*current[0]-1.f)<.0001f && std::abs(height*current[5]-1.f)<.0001f;
                };
                auto align = [&](void* canvas) {
                    if (canvas != &background) return false;
                    width = 1.f/current[0]; height = 1.f/current[5];
                    return true;
                };
                Check(ExpandLiveCameraProjection(current,output,native,output,{focal,{42.6667f,24.f}}) &&
                    !covers() && std::abs(width*current[0]-.75648f)<.0001f,
                    "an unrefitted video shrinks to about 76 percent of the expanded camera");
                Check(movies.Sync(&main,false,resolve,align)==1 && covers() &&
                    std::abs(current[0]-2.f*focal/56.4015f)<.0001f,
                    "fill the camera after the projection write without changing subject framing");
                Check(movies.Aligned(&background) && !movies.Aligned(&overlay),
                    "only the verified camera canvas can supply video bounds");
                Check(!movies.Sync(&main,false,resolve,record),"a duplicate begin cannot refit twice");
                current = original;
                Check(!covers() && movies.Sync(&main,true,resolve,align)==1 && covers() &&
                    !movies.Aligned(&background) && !movies.Sync(&main,true,resolve,record),"end restores movie geometry exactly once");
            }
            Check(writes==0,"no spurious writes across cuts");
            bg.active=false;
            fg.active=true;
            Check(movies.Sync(&main,false,resolve,record)==1,"newly active overlay is already discoverable");
            fg.camera=&monitor;
            Check(!movies.Sync(&main,true,resolve,record) && !movies.Sync(&main,false,resolve,record),
                "do not follow a movie to a different camera during the render pass");
            fg.camera=&main;
            for (int mode : {0,2}) {
                fg.mode=mode;
                Check(!movies.Sync(&main,false,resolve,record),"ignore screen-overlay and world-space canvases");
            }
            fg.mode=1;
            fg.canvas=&replacement;
            Check(!movies.Sync(&main,false,resolve,record),"a recycled instance id must not redirect writes");
            fg.canvas=&overlay;
            Check(!movies.Sync(&main,false,resolve,[](void*) { return false; }) &&
                !movies.Sync(&main,true,resolve,record),"a failed refresh has no outstanding release");
            movies.Clear();
            Check(!movies.Sync(&main,false,resolve,record) && writes==1,"no cached targets after exit");
        }
        {
            // Replay a successful but ineffective Canvas refresh. Unlike a
            // 16:9 quad, 1280x544 should span the width and only 544/720 of
            // the output height, including when the native player is paused.
            constexpr float ratio = (16.f/9.f) / (56.4015f/24.f);
            constexpr std::array<float,4> rect{-640.f,-272.f,1280.f,544.f};
            Projection view{};
            view[0]=view[5]=view[10]=view[15]=1.f;
            view[12]=-4.f; view[13]=3.f; view[14]=-5.f;
            for (float depth : {.2f,10.f,16.f,50.f}) {
                VideoFit fit;
                VideoScale local{1,1,1};
                unsigned writes{};
                auto write = [&](VideoScale next) { local=next; ++writes; return true; };
                Projection lens{}, model{};
                model[10]=model[15]=1.f;
                model[12]=4.f; model[13]=-3.f; model[14]=5.f-depth;
                lens[11]=-1.f;
                auto measure = [&] (float nativeWidth) {
                    const float unit=2.f*depth*nativeWidth/(1280.f*lens[0]);
                    model[0]=unit*local[0]; model[5]=unit*local[1];
                    return ProjectVideo(rect,model,view,lens);
                };
                const float factor = MovieLensFactor(56.4015f/24.f,16.f/9.f);
                for (float focal : {85.719f,75.f,75.f,50.f,50.f,35.f,120.f,135.f}) {
                    lens[0]=2.f*focal/56.4015f; lens[5]=lens[0]*16.f/9.f;
                    // Replay batching order: Unity lays out the quad with the
                    // narrower sensor, then the camera hook changes projection.
                    if (!writes) {
                        Check(std::abs(measure(1.f).width-1.f)<.0001f,
                            "a transient full-width transform cannot veto the pre-batch fit");
                        Check(std::abs(measure(ratio).width-.75648f)<.0001f,
                            "uncorrected submitted quad matches the observed inset");
                    }
                    Check(fit.Update(local,factor,write),"fit before submission even without active decoder flags");
                    const auto result=measure(ratio);
                    Check(std::abs(result.width-1.f)<.0001f && std::abs(result.height-544.f/720.f)<.0001f &&
                        local[0]==local[1] && local[2]==1 && writes==1,
                        "video spans both horizontal edges with Stage framing, no compounding on pause or cuts");
                }
                Check(fit.Update(local,1.f,write) && local==VideoScale{1,1,1} && writes==2,
                    "restore the authored scale on exit");
                Check(fit.Update(local,factor,write) && fit.Update(local,1.f,write) &&
                    local==VideoScale{1,1,1} && writes==4,"restore on disable, capture, scene change or camera handoff");
                Check(!fit.Update(local,factor,[](auto){return false;}) && fit.factor==1.f,
                    "a failed scale write has no restoration claim");
                fit.Update(local,factor,write);
                local={.8f,.8f,1.f};
                Check(fit.Update(local,1.f,write) && local[0]==.8f && writes==5,
                    "external video animation wins over stale restoration");
                Check(fit.Update(local,factor,write) && std::abs(measure(ratio).width-.8f)<.0001f &&
                    fit.Update(local,1.f,write) && local[0]==.8f,"keep authored insets proportional");
                model[12]=4.f+depth;
                Check(measure(ratio).width==0,"ignore offset movie decorations in diagnostics");
                model[12]=4.f; model[14]=5.f+depth;
                Check(measure(ratio).width==0,"skip behind-camera images in diagnostics");
            }
            Check(MovieLensFactor(1.f,1.f)==1.f && MovieLensFactor(2.35f,0.f)==1.f &&
                MovieLensFactor(NAN,16.f/9.f)==1.f,"invalid or unchanged lens is neutral");
            for (float width : {1452.f,1454.f}) {
                VideoFit sample;
                VideoScale observed{1,1,1};
                Check(sample.Update(observed,MovieLensFactor(56.4015f/24.f,16.f/9.f),
                    [&](auto next) {observed=next;return true;}) &&
                    std::abs(width*observed[0]-1920.f)<4.f && std::abs(618.f*observed[1]-816.f)<2.f,
                    "both paused frames recover the authored 1920x816 area within edge rounding");
            }
        }
        aspect.camera=7;
        Check(aspect.Allows(true,false,false,false),"in-Live preview can restore");
        Check(!aspect.Allows(true,false,false,true) && aspect.camera==7,"exit confirmation suspends");
        Check(aspect.Allows(true,false,false,false),"cancel exit resumes control");
        Check(!aspect.Allows(false,false,false,false),"unknown lifecycle cannot write");
        Check(!aspect.Allows(true,true,false,false) && !aspect.camera,"16:9 Home releases same camera");
        Check(!aspect.Allows(true,false,false,false),"late native reset cannot reclaim camera");
        aspect={};
        Check(aspect.Allows(true,false,false,false),"new Live session");
        Check(!aspect.Allows(true,false,true,false) && aspect.exited,"confirmed skip ends preview");
        Receipt local;
        constexpr auto room = "env_3d_photo_fixture-00-00-noon";
        Check(local.Context(room,"Photography",owner)==Context::Unknown,"unobserved photo room");
        local.RecordNative(owner,room);
        Check(local.Context(room,"Photography",owner)==Context::Photography,"native photo key");
        Check(local.Context(room,"OutGame",owner)==Context::Unknown,"prepare screen denied");
        Check(local.Context("env_3d_photo_other","Photography",owner)==Context::Unknown,"different room");
        auto next = owner;
        ++next.presenterIdentity;
        Check(local.Context(room,"Photography",next)==Context::Unknown,"no reuse on next owner");
        local.Observe(next);
        Check(local.Context(room,"Photography",owner)==Context::Unknown,"old receipt cleared");
        local.RecordNative(owner,"env_3d_live_fixture");
        Check(local.Context("env_3d_live_fixture","Photography",owner)==Context::Unknown,"no implicit Live");
        local.RecordNative(owner,"env_3d_adv_fixture");
        Check(local.Context("env_3d_adv_fixture","Photography",owner)==Context::Photography,"native adv room");
        local.Clear();
        GakuStageStatusSnapshot status{};
        status.apiVersion=1; status.enabled=true; status.sourceKind=1;
        bool owns=true, available=true;
        int reads=0;
        auto sample=[&](std::string_view name) {
            return ResolvePreview(local,owner,"Photography",name,[&](auto& out){
                ++reads; out=status; return owns && available;
            });
        };
        for (const char* key : {"env_3d_live_all008-00-noon","env_3d_live_unit002-00-night","env_3d_prod_future"})
        {
            strcpy_s(status.activeStageId,key);
            status.mountStatus=2;
            Check(sample(key)==Context::Photography, "fresh matching Stage load");
            status.mountStatus=1;
            Check(sample(key)==Context::Photography && sample(key)==Context::Photography, "cached owner and same-frame read");
            Check(sample(std::string(key)+"x")==Context::Unknown && sample("env_3d")==Context::Unknown, "no partial matches");
            owns=false;
            Check(sample(key)==Context::Unknown, "lease loss invalidates cached owner admission");
            owns=true; available=false;
            Check(sample(key)==Context::Unknown, "status failure fails closed");
            available=true;
            for (int state : {0,-1,3}) {
                status.mountStatus=state;
                Check(sample(key)==Context::Unknown, "unmount or invalid mount state");
            }
            Check(sample("Photography")==Context::Photography && local.target.empty(), "native return without forged receipt");
        }
        status.mountStatus=1;
        auto denied=[&]{return sample(status.activeStageId)==Context::Unknown;};
        owner.role=OwnerRole::Live; Check(denied(),"no Live bypass");
        owner.role=OwnerRole::Photography; owner.sceneLoaded=false; Check(denied(),"departed presenter");
        owner.sceneLoaded=true; status.enabled=false; Check(denied(),"disabled stage");
        status.enabled=true; status.sourceKind=2; Check(denied(),"additive bundle");
        status.sourceKind=1; status.apiVersion=2; Check(denied(),"unknown ABI");
        status.apiVersion=1;
        Check(!MatchesVenue(owner,"Live",status.activeStageId,true,status),"other presenter");
        Check(!MatchesVenue(owner,"Photography",status.activeStageId,false,status),"Stage not owner");
        const int before=reads;
        Check(local.Record(owner,"env_3d_live_all001-00-noon") &&
            sample(local.target)==Context::Photography && reads==before,"existing Motion replacement still works");
    }
    TestDetour(); TestInstall(); TestShutdown(); TestSoundEffectSwitch();
    std::printf("Stage-load runtime detour: %d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
