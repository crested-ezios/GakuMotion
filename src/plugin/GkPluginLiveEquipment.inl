// Included in the plugin's private namespace after StageLoader and protection helpers.
namespace LiveEquipmentRuntime
{
    namespace equipment = GakuMotion::live_equipment;
    namespace artnet = GakuMotion::ArtNet;
    using Type = GakuMotion::ExactMethodMetadata::Type;
    using Callback = void (*)(void*, const void*);

    struct NativeArray
    {
        std::byte* buffer{};
        int32_t length{}, allocator{};
    };
    static_assert(sizeof(NativeArray) == 16);

    struct Root
    {
        StageLoader::Handle handle{};
        explicit Root(void* object) : handle(object ? StageLoader::newHandle(object, false) : nullptr) {}
        Root(const Root&) = delete;
        Root& operator=(const Root&) = delete;
        ~Root() { if (handle) StageLoader::freeHandle(handle); }
    };

    struct Settings
    {
        bool enabled{}, receive{}, exportOnLoad{};
        uint16_t firstUniverse{};
        std::string bind{"127.0.0.1"}, destination{"127.0.0.1"};
        std::filesystem::path exportDirectory;
    };
    inline Settings settings;
    inline bool stopping = true;
    inline std::mutex mutex;
    inline std::atomic<bool> applied{};
    inline Callback originalLate{};
    inline void* lateTarget{};

    struct Metadata
    {
        void *owner{}, *controller{}, *receiver{}, *device{}, *transform{}, *timelineAsset{};
        void *basic{}, *plain{}, *laser{};
        void *animation{}, *receiverField{}, *directorField{}, *listField{}, *listClass{};
        void *listItems{}, *listCount{}, *listVersion{}, *idField{};
        void *basicHorizontal{}, *basicVertical{}, *plainLight{}, *laserHorizontal{}, *laserVertical{}, *laserRenderer{};
        const void *ownerController{}, *ownerReceiver{}, *activeAndEnabled{}, *playableAsset{}, *validGraph{}, *alive{}, *localRotation{}, *late{};
        const char* (*className)(void*){};
        const char* (*classNamespace)(void*){};
        size_t (*arrayHeaderSize)(){};
        uint32_t (*arrayElementSize)(void*){};
        void* (*elementClass)(void*){};
        void (*staticField)(void*, void*){};
        size_t arrayHeader{};
    };
    inline Metadata meta;

    inline void* Field(void* klass, const char* name, Type type)
    {
        void* field = klass ? g_faceRuntime.findField(klass, name) : nullptr;
        return field && !(g_faceRuntime.fieldFlags(field) & 0x10) &&
            StageLoader::metadata.Matches(g_faceRuntime.fieldType(field), type) ? field : nullptr;
    }

    template<class T> T Read(void* instance, void* field)
    {
        T value{};
        if (instance && field) g_faceRuntime.readField(instance, field, &value);
        return value;
    }

    inline bool Named(void* klass, const char* nameSpace, const char* name)
    {
        const char* actualName = klass ? meta.className(klass) : nullptr;
        const char* actualSpace = klass ? meta.classNamespace(klass) : nullptr;
        return actualName && actualSpace && !std::strcmp(actualName, name) && !std::strcmp(actualSpace, nameSpace);
    }

    inline bool ValueLayout(void* klass, size_t size, uint32_t alignment)
    {
        uint32_t actualAlignment{};
        return klass && StageLoader::valueSize(klass, &actualAlignment) == static_cast<int>(size) && actualAlignment == alignment;
    }

    struct Member { const char* name; Type type; size_t offset; };
    inline bool Offsets(void* klass, std::initializer_list<Member> members)
    {
        void* first = Field(klass, members.begin()->name, members.begin()->type);
        if (!first) return false;
        // Depending on the player metadata ABI, value type offsets include
        // either the boxed object header or just the unboxed value.
        const int base = il2cpp_field_get_offset(first);
        if (base != 0 && base != sizeof(void*) * 2) return false;
        for (const Member& member : members)
        {
            void* field = Field(klass, member.name, member.type);
            if (!field || il2cpp_field_get_offset(field) != base + static_cast<int>(member.offset)) return false;
        }
        return true;
    }

    inline bool EnumMatches(void* klass, std::initializer_list<std::pair<const char*, int>> values)
    {
        if (!ValueLayout(klass, sizeof(int), alignof(int))) return false;
        for (const auto& [name, expected] : values)
        {
            void* field = g_faceRuntime.findField(klass, name);
            if (!field || !(g_faceRuntime.fieldFlags(field) & 0x40) ||
                !StageLoader::metadata.Matches(g_faceRuntime.fieldType(field), {0x11, klass})) return false;
            int value{};
            meta.staticField(field, &value);
            if (value != expected) return false;
        }
        return true;
    }

    inline void LateUpdate(void* self, const void* method);
    inline bool Resolve()
    {
        const auto& methods = StageLoader::metadata;
        if (!g_gameAssembly || !g_faceRuntime.objectClass || !g_faceRuntime.invoke ||
            !g_faceRuntime.findField || !g_faceRuntime.fieldType || !g_faceRuntime.fieldFlags || !g_faceRuntime.readField ||
            !g_safeBones.unbox || !il2cpp_field_get_offset || !il2cpp_class_get_type || !il2cpp_type_get_object ||
            !methods.byRef || !methods.typeCode || !methods.classFromType || !StageLoader::valueSize ||
            !StageLoader::assignable || !StageLoader::arrayLength || !StageLoader::newHandle || !StageLoader::freeHandle ||
            !StageLoader::findAll || !StageLoader::componentGo || !StageLoader::goScene || !StageLoader::sceneLoaded ||
            !StageLoader::instanceId || !StageLoader::goTransform || !StageLoader::objectName || !StageLoader::parent || !StageLoader::sceneName ||
            !GakuMotion::host::hooks.acquire || !GakuMotion::host::hooks.release) return false;
        auto exportAddress = [](const char* name) { return GetProcAddress(g_gameAssembly, name); };
        meta.className = reinterpret_cast<decltype(meta.className)>(exportAddress("il2cpp_class_get_name"));
        meta.classNamespace = reinterpret_cast<decltype(meta.classNamespace)>(exportAddress("il2cpp_class_get_namespace"));
        meta.arrayHeaderSize = reinterpret_cast<decltype(meta.arrayHeaderSize)>(exportAddress("il2cpp_array_object_header_size"));
        meta.arrayElementSize = reinterpret_cast<decltype(meta.arrayElementSize)>(exportAddress("il2cpp_array_element_size"));
        meta.elementClass = reinterpret_cast<decltype(meta.elementClass)>(exportAddress("il2cpp_class_get_element_class"));
        meta.staticField = reinterpret_cast<decltype(meta.staticField)>(exportAddress("il2cpp_field_static_get_value"));
        if (!meta.className || !meta.classNamespace || !meta.arrayHeaderSize || !meta.arrayElementSize || !meta.elementClass || !meta.staticField) return false;
        meta.arrayHeader = meta.arrayHeaderSize();
        if (meta.arrayHeader < sizeof(void*) * 2 || meta.arrayHeader > 256 || meta.arrayHeader % alignof(void*) != 0) return false;

        const auto campus = [](const char* nameSpace, const char* name) {
            return FindClass("campus-submodule.Runtime.dll", nameSpace, name);
        };
        const auto unity = [](const char* name) { return FindClass("UnityEngine.CoreModule.dll", "UnityEngine", name); };
        const auto core = [&](const char* name) { return campus("Campus.Live.Equipment", name); };
        const auto light = [&](const char* name) { return campus("Campus.Live.Equipment.Environment", name); };
        const auto maths = [](const char* name) { return FindClass("Unity.Mathematics.dll", "Unity.Mathematics", name); };
        meta.owner = campus("Campus.Common.Live", "CampusLiveTimelineController");
        meta.controller = core("LiveEquipmentController");
        meta.receiver = core("LiveEquipmentReceiver");
        meta.device = core("EnvironmentBase");
        meta.transform = StageLoader::transformClass;
        meta.timelineAsset = FindClass("Unity.Timeline.dll", "UnityEngine.Timeline", "TimelineAsset");
        meta.basic = light("LiveLightBasic");
        meta.plain = light("LiveLightComponent");
        meta.laser = light("LiveLaser");
        void* director = FindClass("UnityEngine.DirectorModule.dll", "UnityEngine.Playables", "PlayableDirector");
        void* animation = core("LiveEquipmentAnimationData");
        void* jobType = core("LiveEquipmentStreamJobType");
        void* float3 = maths("float3");
        void* float4 = maths("float4");
        void* int4 = maths("int4");
        void* color = unity("Color");
        void* quaternion = unity("Quaternion");
        void* object = unity("Object");
        void* realLight = unity("Light");
        void* meshRenderer = unity("MeshRenderer");
        void* playableAsset = FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Playables", "PlayableAsset");
        if (!meta.owner || !meta.controller || !meta.receiver || !meta.device || !meta.transform || !meta.timelineAsset ||
            !meta.basic || !meta.plain || !meta.laser || !director || !animation || !jobType ||
            !float3 || !float4 || !int4 || !color || !quaternion || !object || !realLight || !meshRenderer || !playableAsset) return false;
        using Slot = equipment::AnimationSlot;
        if (!ValueLayout(animation, sizeof(Slot), alignof(Slot)) ||
            !ValueLayout(quaternion, sizeof(float) * 4, alignof(float)) ||
            !Offsets(animation, {
                {"<UseFlags>k__BackingField", {0x08}, offsetof(Slot, flags)},
                {"jobType", {0x11, jobType}, offsetof(Slot, jobType)},
                {"processedInstanceID", {0x08}, offsetof(Slot, instance)},
                {"intensity", {0x0c}, offsetof(Slot, intensity)}, {"color", {0x11, color}, offsetof(Slot, color)},
                {"bpmTime", {0x0c}, offsetof(Slot, bpmTime)}, {"v0", {0x0c}, offsetof(Slot, yaw)},
                {"v1", {0x0c}, offsetof(Slot, pitch)}, {"v2", {0x0c}, offsetof(Slot, roll)},
                {"v3", {0x0c}, offsetof(Slot, lookBlend)}, {"position", {0x11, float3}, offsetof(Slot, position)},
                {"lookAtParam", {0x11, float4}, offsetof(Slot, lookAt)}, {"lightParam", {0x11, float4}, offsetof(Slot, light)},
                {"valueInt", {0x11, int4}, offsetof(Slot, valueInt)}, {"valueFloat", {0x11, float4}, offsetof(Slot, valueFloat)}})) return false;
        meta.animation = Field(meta.controller, "<AnimationData>k__BackingField", {0x15});
        void* nativeArrayType = meta.animation ? g_faceRuntime.fieldType(meta.animation) : nullptr;
        void* nativeArray = nativeArrayType ? methods.classFromType(nativeArrayType) : nullptr;
        if (!Named(nativeArray, "Unity.Collections", "NativeArray`1") ||
            !ValueLayout(nativeArray, sizeof(NativeArray), alignof(NativeArray)) ||
            !Offsets(nativeArray, {{"m_Buffer", {0x0f}, offsetof(NativeArray, buffer)}, {"m_Length", {0x08}, offsetof(NativeArray, length)}}) ||
            !methods.Find(meta.controller, "get_AnimationData", false, {0x15, nativeArray}, {})) return false;
        const auto typeName = reinterpret_cast<char* (*)(void*)>(exportAddress("il2cpp_type_get_name"));
        const auto freeNative = reinterpret_cast<void (*)(void*)>(exportAddress("il2cpp_free"));
        if (!typeName || !freeNative) return false;
        char* name = typeName(nativeArrayType);
        const bool animationElement = name && std::strstr(name, "Campus.Live.Equipment.LiveEquipmentAnimationData");
        if (name) freeNative(name);
        if (!animationElement || !EnumMatches(jobType, {{"None", 0}, {"Light", equipment::LightJob}, {"Laser", equipment::LaserJob}}) ||
            !EnumMatches(core("EquipmentValueType"), {{"Position", equipment::Position}, {"Intensity", equipment::Intensity},
                {"Color", equipment::Color}, {"Yow", equipment::Yaw}, {"Pitch", equipment::Pitch}, {"V2", equipment::Roll},
                {"V3", equipment::Blend}, {"Rotate", equipment::Rotate}, {"RotateIgnoreInitialRoll", equipment::RotateWithoutRoll}})) return false;

        // MyuriKanao native Live composition and 54yq's 08c6097 resolve the
        // typed PlayableDirector and the controller's bound equipment receiver.
        // Start from the loaded Campus owner to identify the current Live only.
        meta.ownerController = methods.Find(meta.owner, "get_equipmentController", false, {0x12, meta.controller}, {});
        meta.ownerReceiver = methods.Find(meta.owner, "get_equipmentReceiver", false, {0x12, meta.receiver}, {});
        meta.receiverField = Field(meta.controller, "_receiver", {0x12, meta.receiver});
        meta.directorField = Field(meta.controller, "_director", {0x12, director});
        meta.playableAsset = methods.Find(director, "get_playableAsset", false, {0x12, playableAsset}, {});
        meta.validGraph = methods.Find(meta.controller, "get_IsValidPlayableGraph", false, {0x02}, {});
        meta.activeAndEnabled = methods.Find(unity("Behaviour"), "get_isActiveAndEnabled", false, {0x02}, {});
        meta.alive = methods.Find(object, "op_Implicit", true, {0x02}, {{0x12, object}});
        meta.localRotation = methods.Find(meta.transform, "get_localRotation", false, {0x11, quaternion}, {});
        meta.late = methods.Find(meta.controller, "LateUpdate", false, {0x01}, {});
        meta.idField = Field(meta.device, "id", {0x08});
        meta.basicHorizontal = Field(meta.basic, "horizontal", {0x12, meta.transform});
        meta.basicVertical = Field(meta.basic, "vertical", {0x12, meta.transform});
        meta.plainLight = Field(meta.plain, "_light", {0x12, realLight});
        meta.laserHorizontal = Field(meta.laser, "horizontal", {0x12, meta.transform});
        meta.laserVertical = Field(meta.laser, "vertical", {0x12, meta.transform});
        meta.laserRenderer = Field(meta.laser, "_renderer", {0x12, meshRenderer});
        meta.listField = Field(meta.receiver, "_equipments", {0x15});
        meta.listClass = meta.listField ? methods.classFromType(g_faceRuntime.fieldType(meta.listField)) : nullptr;
        if (!Named(meta.listClass, "System.Collections.Generic", "List`1")) return false;
        meta.listItems = Field(meta.listClass, "_items", {0x1d});
        meta.listCount = Field(meta.listClass, "_size", {0x08});
        meta.listVersion = Field(meta.listClass, "_version", {0x08});
        void* array = meta.listItems ? methods.classFromType(g_faceRuntime.fieldType(meta.listItems)) : nullptr;
        if (!array || meta.elementClass(array) != meta.device || meta.arrayElementSize(array) != sizeof(void*) ||
            !meta.ownerController || !meta.ownerReceiver || !meta.receiverField || !meta.directorField ||
            !meta.playableAsset || !meta.validGraph || !meta.activeAndEnabled || !meta.alive || !meta.localRotation ||
            !meta.late || !meta.idField || !meta.basicHorizontal || !meta.basicVertical || !meta.plainLight ||
            !meta.laserHorizontal || !meta.laserVertical || !meta.laserRenderer || !meta.listCount || !meta.listVersion) return false;

        // DMM 2026-11-08 dump: LiveEquipmentController.LateUpdate (0x2AF89C0).
        // Lease its validated native entry point, after director evaluation and
        // before the stream/dependency jobs begin. No fixed RVA is invoked.
        void* address = GakuMotion::capture::Pointer(meta.late);
        if (!address) return false;
        originalLate = nullptr;
        const auto status = GakuMotion::host::hooks.acquire(GakuMotion::host::hooks.context, address,
            reinterpret_cast<void*>(LateUpdate), reinterpret_cast<void**>(&originalLate));
        if (status == GAKU_OK && originalLate)
        {
            lateTarget = address;
            // Let the native lighting template share this lease (one per target).
            GakuMotion::equipment_late::heldOriginal.store(originalLate, std::memory_order_release);
            GakuMotion::equipment_late::heldTarget.store(address, std::memory_order_release);
            return true;
        }
        if ((status == GAKU_OK || originalLate) &&
            GakuMotion::host::hooks.release(GakuMotion::host::hooks.context, address) != GAKU_OK)
            lateTarget = address;
        return false;
    }

    inline bool Alive(void* object)
    {
        if (!object) return false;
        void* args[]{object};
        return StageLoader::ReadBool(meta.alive, nullptr, false, args);
    }

    inline void* Transform(void* component)
    {
        return Alive(component) ? StageLoader::Invoke(StageLoader::goTransform,
            StageLoader::Invoke(StageLoader::componentGo, component)) : nullptr;
    }

    inline GakuMotion::Quaternion Rotation(void* transform)
    {
        if (!Alive(transform)) return {};
        void* result = StageLoader::Invoke(meta.localRotation, transform);
        void* raw = result ? g_safeBones.unbox(result) : nullptr;
        if (!raw) return {};
        std::array<float, 4> values;
        std::memcpy(values.data(), raw, sizeof(values));
        if (!std::all_of(values.begin(), values.end(), [](float v) { return std::isfinite(v); })) return {};
        return GakuMotion::Quaternion(values[0], values[1], values[2], values[3]).Normalized();
    }

    inline std::string FixtureName(void* device, const std::string& sceneName)
    {
        std::string path;
        void* cursor = Transform(device);
        for (unsigned depth = 0; cursor && depth < 32; ++depth)
        {
            std::string part = Il2CppStringToUtf8(StageLoader::Invoke(StageLoader::objectName, cursor));
            if (!part.empty()) path = path.empty() ? std::move(part) : part + "/" + path;
            cursor = StageLoader::Invoke(StageLoader::parent, cursor);
        }
        return sceneName + "/" + path;
    }

    struct Binding
    {
        // Identity tokens only. Unity objects are read from fresh callbacks
        // and rooted scan arrays. These values are never cast back to pointers.
        uintptr_t controller{}, receiver{}, director{}, asset{}, list{};
        int ownerId{}, controllerId{}, receiverId{}, scene{}, version{};
        bool operator==(const Binding&) const = default;
    };

    inline std::span<void* const> RefArray(void* array, size_t limit)
    {
        if (!array || meta.arrayElementSize(g_faceRuntime.objectClass(array)) != sizeof(void*)) return {};
        const auto length = StageLoader::arrayLength(array);
        if (length > limit) return {};
        return {reinterpret_cast<void* const*>(static_cast<const std::byte*>(array) + meta.arrayHeader), length};
    }

    struct Candidate
    {
        Binding key;
        void* list{};
        std::string receiverScene;
    };
    inline Candidate ReadCandidate(void* owner)
    {
        Candidate result;
        if (!Alive(owner) || !StageLoader::assignable(meta.owner, g_faceRuntime.objectClass(owner)) ||
            !StageLoader::ReadBool(meta.activeAndEnabled, owner)) return result;
        void* controller = StageLoader::Invoke(meta.ownerController, owner);
        void* receiver = StageLoader::Invoke(meta.ownerReceiver, owner);
        if (!Alive(controller) || !Alive(receiver) ||
            g_faceRuntime.objectClass(controller) != meta.controller || g_faceRuntime.objectClass(receiver) != meta.receiver ||
            !StageLoader::ReadBool(meta.activeAndEnabled, controller) || !StageLoader::ReadBool(meta.activeAndEnabled, receiver) ||
            Read<void*>(controller, meta.receiverField) != receiver) return result;
        void* director = Read<void*>(controller, meta.directorField);
        void* asset = Alive(director) ? StageLoader::Invoke(meta.playableAsset, director) : nullptr;
        if (!Alive(asset) || !StageLoader::assignable(meta.timelineAsset, g_faceRuntime.objectClass(asset)) ||
            !StageLoader::ReadBool(meta.validGraph, controller)) return result;
        void* ownerGo = StageLoader::Invoke(StageLoader::componentGo, owner);
        int scene = StageLoader::SceneOfFreshGo(ownerGo);
        void* sceneArgs[]{&scene};
        if (!scene || !StageLoader::ReadBool(StageLoader::sceneLoaded, nullptr, false, sceneArgs)) return result;
        void* list = Read<void*>(receiver, meta.listField);
        if (!list || g_faceRuntime.objectClass(list) != meta.listClass) return result;
        result.key = {reinterpret_cast<uintptr_t>(controller), reinterpret_cast<uintptr_t>(receiver),
            reinterpret_cast<uintptr_t>(director), reinterpret_cast<uintptr_t>(asset), reinterpret_cast<uintptr_t>(list),
            StageLoader::ReadInt(StageLoader::instanceId, owner), StageLoader::ReadInt(StageLoader::instanceId, controller),
            StageLoader::ReadInt(StageLoader::instanceId, receiver), scene, Read<int>(list, meta.listVersion)};
        if (!result.key.ownerId || !result.key.controllerId || !result.key.receiverId) return {};
        result.list = list;
        int receiverScene = StageLoader::SceneOfFreshGo(StageLoader::Invoke(StageLoader::componentGo, receiver));
        void* receiverSceneArgs[]{&receiverScene};
        if (!receiverScene || !StageLoader::ReadBool(StageLoader::sceneLoaded, nullptr, false, receiverSceneArgs)) return {};
        result.receiverScene = Il2CppStringToUtf8(StageLoader::Invoke(StageLoader::sceneName, nullptr, receiverSceneArgs));
        return result;
    }

    inline Binding binding;
    inline uint64_t generation = 1;
    inline std::vector<artnet::Fixture> fixtures;
    inline std::array<equipment::Angles, equipment::SlotCount> angles{};
    inline std::array<equipment::Override, equipment::SlotCount> overrides{};
    inline artnet::Receiver receiver;
    inline std::vector<artnet::Universe> universes;
    inline uint16_t controlUniverse{};
    inline bool patchReady{}, listening{}, exportPending{}, attempted{}, hookReady{};

    inline void Clear()
    {
        if (binding.controller) ++generation;
        binding = {};
        fixtures.clear();
        overrides.fill({});
        angles.fill({});
        if (listening) receiver.Stop();
        universes.clear();
        controlUniverse = 0;
        patchReady = listening = exportPending = false;
        applied.store(false, std::memory_order_release);
    }

    inline std::optional<artnet::Kind> KindOf(void* device, void*& pan, void*& tilt, void*& roll)
    {
        void* klass = g_faceRuntime.objectClass(device);
        if (klass == meta.basic)
        {
            pan = Read<void*>(device, meta.basicHorizontal);
            tilt = Read<void*>(device, meta.basicVertical);
            return Alive(pan) || Alive(tilt) ? artnet::Kind::MovingHead : artnet::Kind::Wash;
        }
        if (klass == meta.plain)
        {
            pan = tilt = Transform(Read<void*>(device, meta.plainLight));
            return artnet::Kind::PlainLight;
        }
        if (klass == meta.laser)
        {
            pan = Read<void*>(device, meta.laserHorizontal);
            tilt = Read<void*>(device, meta.laserVertical);
            roll = Transform(Read<void*>(device, meta.laserRenderer));
            return artnet::Kind::Laser;
        }
        return std::nullopt;
    }

    inline bool Collect(const Candidate& candidate)
    {
        void* array = Read<void*>(candidate.list, meta.listItems);
        Root root(array);
        int count = Read<int>(candidate.list, meta.listCount);
        if (!root.handle || count <= 0 || count > 4096) return false;
        auto entries = RefArray(array, 16384);
        if (static_cast<size_t>(count) > entries.size()) return false;
        entries = entries.first(count);
        std::array<unsigned, equipment::SlotCount> idCount{};
        for (void* device : entries)
        {
            if (!Alive(device) || !StageLoader::assignable(meta.device, g_faceRuntime.objectClass(device))) continue;
            int id = Read<int>(device, meta.idField);
            if (id >= 0 && static_cast<size_t>(id) < idCount.size()) ++idCount[id];
        }
        for (void* device : entries)
        {
            if (!Alive(device)) continue;
            void *pan{}, *tilt{}, *roll{};
            auto kind = KindOf(device, pan, tilt, roll);
            if (!kind) continue;
            int id = Read<int>(device, meta.idField);
            // Skip shared slots entirely, including collisions with unpatched types.
            if (id < 0 || static_cast<size_t>(id) >= idCount.size() || idCount[id] != 1) continue;
            constexpr float Degrees = 57.295779513f;
            const auto panForward = Rotation(pan).Rotate({0, 0, 1});
            const auto tiltForward = Rotation(tilt).Rotate({0, 0, 1});
            const auto rollRight = Rotation(roll).Rotate({1, 0, 0});
            const float pitch = *kind == artnet::Kind::PlainLight ? std::asin(std::clamp(tiltForward.y, -1.f, 1.f)) :
                std::atan2(tiltForward.y, tiltForward.z);
            angles[id] = {std::atan2(panForward.x, panForward.z) * Degrees,
                pitch * Degrees, std::atan2(rollRight.y, rollRight.x) * Degrees};
            fixtures.push_back({static_cast<uint16_t>(id), *kind, FixtureName(device, candidate.receiverScene), 0, 0});
        }
        return !fixtures.empty();
    }

    inline void Scan()
    {
        void* type = il2cpp_class_get_type(meta.owner);
        void* typeObject = type ? il2cpp_type_get_object(type) : nullptr;
        Root typeRoot(typeObject);
        if (!typeRoot.handle) { Clear(); return; }
        bool includeInactive = false;
        void* args[]{typeObject, &includeInactive};
        void* array = StageLoader::Invoke(StageLoader::findAll, nullptr, args);
        Root root(array);
        if (!root.handle) { Clear(); return; }
        Candidate selected;
        for (void* owner : RefArray(array, 128))
        {
            Candidate candidate = ReadCandidate(owner);
            if (!candidate.key.controller) continue;
            if (selected.key.controller && selected.key != candidate.key) { Clear(); return; }
            selected = std::move(candidate);
        }
        if (binding == selected.key) return;
        Clear();
        if (!selected.key.controller) return;
        try
        {
            if (!Collect(selected)) return;
            patchReady = artnet::BuildPatch(fixtures, settings.firstUniverse, controlUniverse);
            if (patchReady && settings.receive)
            {
                universes.resize(static_cast<size_t>(controlUniverse - settings.firstUniverse) + 1);
                listening = receiver.Start(settings.bind, settings.firstUniverse, controlUniverse);
                if (!listening) GakuMotion::host::Warn("[GakuMotion][LiveEquipment] Could not bind Art-Net on %s:6454", settings.bind.c_str());
            }
            binding = selected.key;
        }
        catch (...)
        {
            Clear();
            throw;
        }
        ++generation;
        exportPending = patchReady && settings.exportOnLoad;
        GakuMotion::host::Info("[GakuMotion][LiveEquipment] Bound %zu fixtures, patch=%d Art-Net=%d",
            fixtures.size(), patchReady, listening);
    }

    inline bool EnabledForFrame()
    {
        const auto protection = GakuMotion::Core::Instance().injectionPolicy.Read();
        return g_runtimeReady.load(std::memory_order_acquire) && GakuMotion::capture::Ready() &&
            protection.captureHooksReady && protection.captureDepth == 0;
    }

    inline void Tick()
    {
        if (!ProtectionOnUnityThread()) return;
        std::lock_guard lock(mutex);
        if (stopping || !settings.enabled) return;
        if (!EnabledForFrame())
        {
            if (binding.controller) Clear();
            return;
        }
        if (!attempted)
        {
            attempted = true;
            hookReady = Resolve();
            if (!hookReady) GakuMotion::host::Warn("[GakuMotion][LiveEquipment] Required metadata or equipment hook unavailable");
        }
        if (!hookReady) return;
        static std::chrono::steady_clock::time_point scanned;
        const auto now = std::chrono::steady_clock::now();
        if (now - scanned >= std::chrono::milliseconds(500))
        {
            scanned = now;
            Scan();
        }
        if (exportPending)
        {
            exportPending = false;
            const bool written = artnet::ExportQlc(settings.exportDirectory, settings.destination, fixtures,
                settings.firstUniverse, controlUniverse);
            if (written) GakuMotion::host::Info("[GakuMotion][LiveEquipment] Wrote QLC+ workspace to %s",
                GakuMotion::MotionPathToUtf8(settings.exportDirectory).c_str());
            else GakuMotion::host::Warn("[GakuMotion][LiveEquipment] QLC+ export failed");
        }
    }

    inline NativeArray Animation(void* controller)
    {
        const auto array = Read<NativeArray>(controller, meta.animation);
        return array.buffer && array.length == static_cast<int32_t>(equipment::SlotCount) &&
            reinterpret_cast<uintptr_t>(array.buffer) % alignof(equipment::AnimationSlot) == 0 ? array : NativeArray{};
    }

    struct Frame
    {
        struct Saved { uint16_t id; equipment::AnimationSlot slot; };
        void* controller{};
        NativeArray animation;
        std::array<Saved, equipment::SlotCount> saved;
        size_t count = 0;

        std::byte* At(uint16_t id) const { return animation.buffer + id * sizeof(equipment::AnimationSlot); }
        void Apply(const artnet::Fixture& fixture, const equipment::Angles& reference,
            const equipment::Override& network, const equipment::Override& manual)
        {
            if (!network.fields && !manual.fields) return;
            Saved& backup = saved[count];
            backup.id = fixture.id;
            std::memcpy(&backup.slot, At(backup.id), sizeof(backup.slot));
            auto slot = backup.slot;
            const bool fromNetwork = equipment::Apply(slot, fixture.kind, reference, network);
            const bool fromManual = equipment::Apply(slot, fixture.kind, reference, manual);
            if (!fromNetwork && !fromManual) return;
            std::memcpy(At(backup.id), &slot, sizeof(slot));
            ++count;
        }
        void Restore()
        {
            // The DMM LateUpdate completes conversion and dependency jobs before
            // returning. Use the fresh header in case game teardown detached it.
            if (count && Animation(controller).buffer == animation.buffer)
                for (size_t i = 0; i < count; ++i) std::memcpy(At(saved[i].id), &saved[i].slot, sizeof(saved[i].slot));
            count = 0;
        }
        ~Frame() { Restore(); }
    };

    inline void Prepare(void* controller, Frame& frame)
    {
        if (!controller || !ProtectionOnUnityThread() || !EnabledForFrame()) return;
        std::lock_guard lock(mutex);
        if (stopping || reinterpret_cast<uintptr_t>(controller) != binding.controller ||
            g_faceRuntime.objectClass(controller) != meta.controller) return;
        void* liveReceiver = Read<void*>(controller, meta.receiverField);
        void* director = Read<void*>(controller, meta.directorField);
        void* list = Read<void*>(liveReceiver, meta.listField);
        if (reinterpret_cast<uintptr_t>(liveReceiver) != binding.receiver || !Alive(liveReceiver) ||
            reinterpret_cast<uintptr_t>(director) != binding.director || !Alive(director) ||
            reinterpret_cast<uintptr_t>(StageLoader::Invoke(meta.playableAsset, director)) != binding.asset ||
            reinterpret_cast<uintptr_t>(list) != binding.list || Read<int>(list, meta.listVersion) != binding.version ||
            StageLoader::ReadInt(StageLoader::instanceId, controller) != binding.controllerId)
        {
            Clear();
            return;
        }
        if (!StageLoader::ReadBool(meta.validGraph, controller)) { Clear(); return; }
        frame.animation = Animation(controller);
        if (!frame.animation.buffer) { Clear(); return; }
        frame.controller = controller;
        if (listening) receiver.Snapshot(universes);
        const bool hasControl = listening && universes.back().length >= 2;
        const float master = hasControl ? equipment::Unit(universes.back().slots[0]) : 1.f;
        const bool takeAll = hasControl && universes.back().slots[1] >= 128;
        for (const auto& fixture : fixtures)
        {
            equipment::Override network{};
            if (listening && fixture.address)
            {
                const auto& universe = universes[fixture.universe - settings.firstUniverse];
                const size_t start = fixture.address - 1;
                if (start < universe.length)
                    network = equipment::Decode(fixture.kind, std::span(universe.slots).first(universe.length).subspan(start), master, takeAll);
            }
            frame.Apply(fixture, angles[fixture.id], network, overrides[fixture.id]);
        }
        applied.store(frame.count != 0, std::memory_order_release);
    }

    inline void LateUpdate(void* self, const void* method)
    {
        // The native template drives its own controller explicitly.
        if (const auto skip = GakuMotion::equipment_late::skip.load(std::memory_order_acquire); skip && skip(self)) return;
        Frame frame;
        try { Prepare(self, frame); }
        catch (...)
        {
            frame.Restore();
            applied.store(false, std::memory_order_release);
            GakuMotion::host::Warn("[GakuMotion][LiveEquipment] Override preparation failed");
        }
        if (originalLate) originalLate(self, method);
    }

    inline void Configure(const std::string& configRoot)
    {
        std::lock_guard lock(mutex);
        stopping = false;
        settings = {};
        GakuMotion::jsonlite::Value file;
        std::string error;
        const auto folder = GakuMotion::MotionPathFromUtf8(configRoot);
        const auto path = folder / "live_equipment.json";
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) return;
        if (!GakuMotion::jsonlite::ParseFile(GakuMotion::MotionPathToUtf8(path), file, error) || !file.IsObject())
        {
            GakuMotion::host::Warn("[GakuMotion][LiveEquipment] Invalid live_equipment.json");
            return;
        }
        const auto* base = file.Find("first_universe");
        if (base && (!base->IsNumber() || !std::isfinite(base->numberValue) || base->numberValue < 0 ||
            base->numberValue > 32767 || std::floor(base->numberValue) != base->numberValue))
        {
            GakuMotion::host::Warn("[GakuMotion][LiveEquipment] first_universe must be an integer in 0..32767");
            return;
        }
        settings.enabled = file.BoolPath("enabled", false);
        settings.receive = file.BoolPath("artnet", false);
        settings.exportOnLoad = file.BoolPath("export_on_load", false);
        settings.firstUniverse = base ? static_cast<uint16_t>(base->numberValue) : 0;
        settings.bind = file.StringPath("bind_ipv4", "127.0.0.1");
        settings.destination = file.StringPath("destination_ipv4", settings.bind);
        settings.exportDirectory = folder / "live-equipment";
    }

    inline void Shutdown()
    {
        void* target{};
        {
            std::lock_guard lock(mutex);
            stopping = true;
            hookReady = false;
            Clear();
            target = lateTarget;
        }
        const bool released = target && GakuMotion::host::hooks.release &&
            GakuMotion::host::hooks.release(GakuMotion::host::hooks.context, target) == GAKU_OK;
        std::lock_guard lock(mutex);
        if (released)
        {
            lateTarget = nullptr;
            GakuMotion::equipment_late::heldTarget.store(nullptr, std::memory_order_release);
            GakuMotion::equipment_late::heldOriginal.store(nullptr, std::memory_order_release);
        }
        attempted = lateTarget != nullptr;
    }

    template<class Action> GakuStatus Service(Action&& action)
    {
        try
        {
            std::lock_guard lock(mutex);
            if (stopping) return GAKU_E_SHUTTING_DOWN;
            return action();
        }
        catch (...) { return GAKU_E_INTERNAL; }
    }

    inline GakuStatus Status(uint64_t expected)
    {
        if (expected != generation) return GAKU_E_CONFLICT;
        return binding.controller ? GAKU_OK : GAKU_E_UNAVAILABLE;
    }

    inline GakuStatus Publish()
    {
        static const GakuMotionLiveEquipmentServiceV1 table{
            GAKU_MOTION_LIVE_EQUIPMENT_VERSION, sizeof(table), nullptr,
            [](void*, GakuMotionLiveEquipmentStateV1* out) {
                if (!out) return GAKU_E_INVALID_ARGUMENT;
                if (out->structSize != sizeof(*out)) return GAKU_E_SIZE;
                return Service([&] {
                    *out = {sizeof(*out), static_cast<uint32_t>(fixtures.size()), generation, listening, patchReady};
                    return GAKU_OK;
                });
            },
            [](void*, uint64_t expected, uint32_t index, GakuMotionLiveFixtureV1* out) {
                if (!out) return GAKU_E_INVALID_ARGUMENT;
                if (out->structSize != sizeof(*out)) return GAKU_E_SIZE;
                return Service([&] {
                    const auto status = Status(expected);
                    if (status != GAKU_OK) return status;
                    if (index >= fixtures.size()) return GAKU_E_INVALID_ARGUMENT;
                    const auto& entry = fixtures[index];
                    GakuMotionLiveFixtureV1 snapshot{sizeof(snapshot), entry.id, static_cast<uint32_t>(entry.kind),
                        equipment::SupportedFields(entry.kind), entry.universe, entry.address, {}};
                    size_t length = std::min(entry.name.size(), sizeof(snapshot.name) - 1);
                    while (length < entry.name.size() && (static_cast<unsigned char>(entry.name[length]) & 0xc0) == 0x80) --length;
                    std::memcpy(snapshot.name, entry.name.data(), length);
                    *out = snapshot;
                    return GAKU_OK;
                });
            },
            [](void*, uint64_t expected, uint32_t id, const equipment::Override* value) {
                if (!value) return GAKU_E_INVALID_ARGUMENT;
                if (value->structSize != sizeof(*value)) return GAKU_E_SIZE;
                return Service([&] {
                    const auto status = Status(expected);
                    if (status != GAKU_OK) return status;
                    const auto fixture = std::find_if(fixtures.begin(), fixtures.end(), [&](const auto& entry) { return entry.id == id; });
                    if (fixture == fixtures.end() || !equipment::Validate(*value, fixture->kind)) return GAKU_E_INVALID_ARGUMENT;
                    overrides[id] = *value;
                    return GAKU_OK;
                });
            },
            [](void*, uint64_t expected) {
                return Service([&] {
                    const auto status = Status(expected);
                    if (status != GAKU_OK) return status;
                    if (!patchReady) return GAKU_E_UNAVAILABLE;
                    exportPending = true;
                    return GAKU_OK;
                });
            }};
        return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext,
            GAKU_SERVICE_MOTION_LIVE_EQUIPMENT, sizeof(table), &table);
    }
}
