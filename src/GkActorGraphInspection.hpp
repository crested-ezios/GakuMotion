#pragma once

// Read-only evidence for an independent native graph on the existing actor.
// In particular, do not call the native custom-player getter or setup methods.
namespace LiveIndependentGraphProbe
{
    using Handle = std::array<unsigned char, 16>;

    inline void* Call(const void* method, void* receiver, void** args = nullptr)
    {
        if (!method || !receiver) return nullptr;
        void* exception = nullptr;
        void* result = g_faceRuntime.invoke(method, receiver, args, &exception);
        return exception ? nullptr : result;
    }

    template<typename T>
    bool Read(const void* method, void* receiver, T& result, void** args = nullptr)
    {
        void* boxed = Call(method, receiver, args);
        void* raw = boxed ? g_safeBones.unbox(boxed) : nullptr;
        if (!raw) return false;
        std::memcpy(&result, raw, sizeof(result));
        return true;
    }

    inline void* ReferenceField(void* object, const char* name)
    {
        if (!object) return nullptr;
        for (void* klass = g_faceRuntime.objectClass(object); klass; klass = il2cpp_class_get_parent(klass)) {
            void* field = g_faceRuntime.findField(klass, name);
            if (!field) continue;
            void* type = g_faceRuntime.fieldType(field);
            if (!type || (g_faceRuntime.fieldFlags(field) & 0x10)) return nullptr;
            const int code = g_faceRuntime.typeCode(type);
            if (code != 0x12 && code != 0x1c) return nullptr;
            void* value = nullptr;
            g_faceRuntime.readField(object, field, &value);
            return value;
        }
        return nullptr;
    }

    inline void* PlayableClass(const char* name)
    {
        void* type = FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Playables", name);
        return type ? type : FindClass("UnityEngine.DirectorModule.dll", "UnityEngine.Playables", name);
    }

    inline bool SameHandle(const Handle& a, const Handle& b)
    {
        return std::memcmp(a.data(), b.data(), sizeof(uintptr_t) + sizeof(uint32_t)) == 0;
    }

    struct Counts {
        alignas(16) Handle job{};
        int nodes{}, scriptJobs{}, campusJobs{}, motionClips{};
        bool complete{};
    };

    template<typename Metadata>
    Counts Inspect(void* graphClass, const Handle& graphHandle, const Metadata& metadata)
    {
        alignas(16) Handle graph = graphHandle;
        Counts result;
        const auto fromReflection = reinterpret_cast<void*(*)(void*)>(
            GetProcAddress(g_gameAssembly, "il2cpp_class_from_system_type"));
        const auto valueSize = reinterpret_cast<int(*)(void*, uint32_t*)>(
            GetProcAddress(g_gameAssembly, "il2cpp_class_value_size"));
        void* handleClass = PlayableClass("PlayableHandle");
        void* typeClass = FindClass("mscorlib.dll", "System", "Type");
        void* scriptPlayable = FindClass("UnityEngine.AnimationModule.dll", "UnityEngine.Animations", "AnimationScriptPlayable");
        void* animationClip = FindClass("UnityEngine.AnimationModule.dll", "UnityEngine.Animations", "AnimationClipPlayable");
        void* motionClip = FindClass("vl-unity.Runtime.dll", "VL.Animation", "MotionClipPlayable");
        void* campusJob = FindClass("campus-submodule.Runtime.dll", "ActorAnimation", "CampusActorAnimationJob");
        uint32_t alignment{};
        if (!fromReflection || !valueSize || !handleClass || !typeClass || !scriptPlayable || !animationClip ||
            !motionClip || !campusJob || valueSize(handleClass, &alignment) != static_cast<int>(sizeof(Handle))) return result;
        const void* rootCount = metadata.Find(graphClass, "GetRootPlayableCount", false, {0x08}, {});
        const void* rootAt = metadata.Find(graphClass, "GetRootPlayableInternal", false, {0x11, handleClass}, {{0x08}});
        const void* valid = metadata.Find(handleClass, "IsValid", false, {0x02}, {});
        const void* inputCount = metadata.Find(handleClass, "GetInputCount", false, {0x08}, {});
        const void* inputAt = metadata.Find(handleClass, "GetInputHandle", false, {0x11, handleClass}, {{0x08}});
        const void* playableType = metadata.Find(handleClass, "GetPlayableType", false, {0x12, typeClass}, {});
        const void* jobType = metadata.Find(handleClass, "GetJobType", false, {0x12, typeClass}, {});
        if (!rootCount || !rootAt || !valid || !inputCount || !inputAt || !playableType || !jobType) return result;

        constexpr int limit = 256;
        alignas(16) std::array<Handle, limit> nodes{};
        int roots{};
        if (!Read(rootCount, graph.data(), roots) || roots < 0 || roots > limit) return result;
        int count = 0;
        auto enqueue = [&](const Handle& node) {
            if (SameHandle(node, {})) return true;
            for (int i = 0; i < count; ++i)
                if (SameHandle(nodes[i], node)) return true;
            if (count == limit) return false;
            nodes[count++] = node;
            return true;
        };
        for (int index = 0; index < roots; ++index) {
            Handle node{};
            void* args[]{&index};
            if (!Read(rootAt, graph.data(), node, args) || SameHandle(node, {}) || !enqueue(node)) return result;
        }
        for (int index = 0; index < count; ++index) {
            auto* node = nodes[index].data();
            unsigned char live{};
            if (!Read(valid, node, live) || !live) return result;
            void* reflected = Call(playableType, node);
            void* type = reflected ? fromReflection(reflected) : nullptr;
            if (!type) return result;
            ++result.nodes;
            if (type == animationClip || type == motionClip) ++result.motionClips;
            if (type == scriptPlayable) {
                void* job = Call(jobType, node);
                if (!job) return result;
                ++result.scriptJobs;
                if (fromReflection(job) == campusJob) { ++result.campusJobs; result.job=nodes[index]; }
            }
            int inputs{};
            if (!Read(inputCount, node, inputs) || inputs < 0 || inputs > limit) return result;
            for (int i = 0; i < inputs; ++i) {
                Handle input{};
                void* args[]{&i};
                if (!Read(inputAt, node, input, args) || !enqueue(input)) return result;
            }
        }
        result.complete = true;
        return result;
    }

}
