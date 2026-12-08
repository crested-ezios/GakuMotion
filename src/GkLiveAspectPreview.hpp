#pragma once

// Use the native 16:9 target and fit the UI to it. Extend the original camera
// framing vertically for rendering and leave the animated lens under native control.
namespace LiveAspectPreview
{
    constexpr float normalRatio = 2.35f;
    constexpr float previewRatio = 16.0f / 9.0f;

    struct Lease
    {
        uintptr_t owner{};
        int scene{};
        StageLoader::Handle camera{};
        StageLoader::Handle helper{};
        StageLoader::Handle fitter{};
        const void* setCamera{};
        const void* setRatio{};
        const void* getRatio{};
        float originalRatio{}, originalCameraAspect{};
        bool restoring{};
        float nativeHorizontalScale{};
        float originalLiveTime{};
        float originalSensorRatio{};
        bool physicalLens{}, originalPhysicalMode{};
        GakuMotion::live_aspect::Projection originalProjection{};
    };

    inline Lease lease;
    using Projection = GakuMotion::live_aspect::Projection;
    inline const void *getProjection{}, *setProjection{}, *resetProjection{}, *getAspect{}, *getStereo{};
    inline CameraBridge::Render managerEnd{};
    inline const void *getSensorScale{}, *getPhysicalSensor{}, *getFocalLength{}, *getFieldOfView{};
    inline const void *getPhysicalMode{}, *setPhysicalMode{}, *setPhysicalSensor{}, *setFocalLength{}, *setFieldOfView{}, *setAspect{};
    inline void* cameraModelClass{};
    inline void* nativeHelperClass{};
    inline std::chrono::steady_clock::time_point restoreObservationDeadline{};
    inline uintptr_t restoredOwner{};
    inline int restoredScene{};
    inline StageLoader::Handle restoredHelper{};
    inline StageLoader::Handle restoredCamera{};
    inline unsigned restoreRenderChecks{};
    inline unsigned fovWriteSamples{};
    inline unsigned lensRenderSamples{};
    inline std::chrono::steady_clock::time_point nextLensSample{};
    inline StageLoader::Handle projectedCamera{};
    inline Projection writtenProjection{}, displacedProjection{};
    inline bool displacedWideProjection{}, displacedPhysicalMode{}, projectionWritten{};
    inline bool projectionObserved{};
    inline unsigned wideCameraFrames{}, unsupportedProjectionFrames{}, cameraHandoffs{};
    inline bool projectionRefreshLogged{}, projectionDisplacedLogged{};
    using SetupParaffin = void (*)(void*, void*, float, void*, const void*);
    using ValidParaffinAspect = bool (*)(void*, float, const void*);
    inline SetupParaffin setupParaffin{};
    inline ValidParaffinAspect validParaffinAspect{};
    inline bool flareHooksAttempted{}, flareAspectHookReady{}, flareAspectObserved{};
    inline std::atomic_bool suppressParaffin{false};

    inline bool Invoke(const void* method, void* object, void* argument)
    {
        if (!method || !object || !g_faceRuntime.invoke) return false;
        void* exception = nullptr;
        void* args[]{argument};
        g_faceRuntime.invoke(method, object, argument ? args : nullptr, &exception);
        return exception == nullptr;
    }

    inline void ReportLens(const char* phase, void* helper, void* camera)
    {
        if (!g_hostContext.logInfo || !CameraBridge::IsAlive(camera)) return;
        const float missing = std::numeric_limits<float>::quiet_NaN();
        float sensorScale = missing, zoomRatio = missing, focalLength = missing, fov = missing, aspect = missing;
        std::array<float, 2> sensor{missing, missing};
        Projection projection{};
        projection.fill(missing);
        void* model = nullptr;
        const auto modelField = helper && g_faceRuntime.readField
            ? g_faceRuntime.InstanceField(helper, "_model", 0x12) : nullptr;
        if (modelField) g_faceRuntime.readField(helper, modelField, &model);
        if (model && g_faceRuntime.objectClass(model) == cameraModelClass) {
            LiveLetterboxProbe::Read(getSensorScale, model, sensorScale);
            void* zoomProperty = nullptr;
            auto zoomField = g_faceRuntime.InstanceField(model, "_zoomRatio", 0x15);
            if (!zoomField) zoomField = g_faceRuntime.InstanceField(model, "_zoomRatio", 0x12);
            if (zoomField) g_faceRuntime.readField(model, zoomField, &zoomProperty);
            if (zoomProperty && il2cpp_class_get_method_from_name) {
                const auto md = GroundShadowProbeBootstrap::Resolve(g_gameAssembly).method;
                void* zoomClass = g_faceRuntime.objectClass(zoomProperty);
                const auto getValue = zoomClass ? il2cpp_class_get_method_from_name(zoomClass, "get_Value", 0) : nullptr;
                uint32_t implementation{};
                if (getValue && md.flags && md.result && md.typeCode && md.byRef &&
                    !(md.flags(getValue, &implementation) & (0x10 | 0x400)) &&
                    md.Matches(md.result(getValue), {0x0c}))
                    LiveLetterboxProbe::Read(getValue, zoomProperty, zoomRatio);
            }
        }
        LiveLetterboxProbe::Read(getFieldOfView, camera, fov);
        LiveLetterboxProbe::Read(getPhysicalSensor, camera, sensor);
        LiveLetterboxProbe::Read(getFocalLength, camera, focalLength);
        LiveLetterboxProbe::Read(getAspect, camera, aspect);
        LiveLetterboxProbe::Read(getProjection, camera, projection);
        g_hostContext.logInfo("[GakuMotion][LiveLens] phase=%s time=%.3f camera=%p zoom=%.5f sensor_scale=%.5f sensor=%.4f,%.4f focal=%.4f fov=%.4f aspect=%.4f projection=%.5f,%.5f shift=%.5f,%.5f",
            phase, GakuMotion::Core::Instance().liveObservation.time, camera, zoomRatio, sensorScale,
            sensor[0], sensor[1], focalLength, fov, aspect, projection[0], projection[5], projection[8], projection[9]);
    }

    inline bool Matches(float a, float b) { return std::abs(a - b) < 0.005f; }

    inline float ParaffinAspect(float aspect)
    {
        if (!CameraBridge::OnUnityThread() || !projectedCamera || !Matches(aspect, previewRatio))
            return aspect;
        if (!flareAspectObserved && g_hostContext.logInfo) {
            flareAspectObserved = true;
            g_hostContext.logInfo("[GakuMotion][LiveAspectPreview] paraffin_aspect=%.4f target_aspect=%.4f",
                lease.originalCameraAspect, aspect);
        }
        return lease.originalCameraAspect;
    }

    inline void SetupParaffinWithOriginalAspect(void* self, void* cmd, float aspect, void* volume, const void* method)
    {
        setupParaffin(self, cmd, ParaffinAspect(aspect), volume, method);
    }

    inline bool CheckOriginalParaffinAspect(void* self, float aspect, const void* method)
    {
        if (suppressParaffin.load(std::memory_order_acquire) && CameraBridge::OnUnityThread() &&
            GakuMotion::Core::Instance().injectionPolicy.Read().captureDepth == 0) return false;
        return validParaffinAspect(self, ParaffinAspect(aspect), method);
    }

    inline void PrepareParaffin(const GakuMotion::ExactMethodMetadata& md)
    {
        if (flareHooksAttempted) return;
        flareHooksAttempted = true;
        constexpr const char* pipeline = "Unity.RenderPipelines.Universal.Runtime.dll";
        void* pass = FindClass(pipeline, "VL.Rendering.Internal", "VLPostProcessPass");
        void* volume = FindClass(pipeline, "VL.Rendering", "VLParaffin");
        void* command = FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "CommandBuffer");
        const bool setup = pass && volume && command &&
            md.Find(pass, "SetupVLParaffin", false, {0x01}, {{0x12, command}, {0x0c}, {0x12, volume}}) &&
            CameraBridge::InstallHook("VLPostProcessPass.SetupVLParaffin", FindMethodPointer(pass, "SetupVLParaffin", 3),
                reinterpret_cast<void*>(SetupParaffinWithOriginalAspect), reinterpret_cast<void**>(&setupParaffin));
        const void* aspectCheck = volume ? md.Find(volume, "IsValidAspect", false, {0x02}, {{0x0c}}) : nullptr;
        const bool check = aspectCheck &&
            CameraBridge::InstallHook("VLParaffin.IsValidAspect", GroundShadowProbeBootstrap::MethodPointer(aspectCheck),
                reinterpret_cast<void*>(CheckOriginalParaffinAspect), reinterpret_cast<void**>(&validParaffinAspect));
        flareAspectHookReady = check && validParaffinAspect;
        const auto log = setup && check ? g_hostContext.logInfo : g_hostContext.logWarn;
        if (log) log("[GakuMotion][LiveAspectPreview] paraffin hooks setup=%d aspect_check=%d", int(setup), int(check));
    }

    inline bool ReleaseProjection(void* renderedCamera = nullptr)
    {
        if (!projectedCamera) return true;
        auto target = LiveActorProps::Target();
        if (!target || !CameraBridge::OnUnityThread()) return false;
        void* camera = target(projectedCamera);
        if (renderedCamera && renderedCamera != camera) return true;
        if (projectionWritten && CameraBridge::IsAlive(camera)) {
            Projection actual{};
            if (!LiveLetterboxProbe::Read(getProjection, camera, actual)) return false;
            // Another writer owns a different matrix. Leave its write intact.
            if (actual == writtenProjection) {
                // A wide matrix on a 16:9 camera is an explicit native projection.
                // Automatic 16:9 inputs must go back to Unity's automatic lens.
                if (displacedWideProjection) {
                    if (!Invoke(setProjection, camera, displacedProjection.data())) return false;
                } else {
                    if (!Invoke(resetProjection, camera, nullptr)) return false;
                    if (displacedPhysicalMode) {
                        bool physical = true;
                        if (!Invoke(setPhysicalMode, camera, &physical)) return false;
                    }
                }
            }
        }
        StageLoader::freeHandle(projectedCamera);
        projectedCamera = {};
        projectionWritten = false;
        return true;
    }

    inline void FinishRestoreObservation();

    inline void AfterCamera(void* context, void* camera, void* method)
    {
        if (projectedCamera && projectionWritten && !projectionDisplacedLogged &&
            CameraBridge::OnUnityThread()) {
            const auto target = LiveActorProps::Target();
            Projection actual{};
            if (target && target(projectedCamera) == camera &&
                LiveLetterboxProbe::Read(getProjection, camera, actual) && actual != writtenProjection) {
                projectionDisplacedLogged = true;
                if (g_hostContext.logWarn)
                    g_hostContext.logWarn("[GakuMotion][LiveAspectPreview] projection changed before render end: expected_x=%.5f actual_x=%.5f",
                        writtenProjection[0], actual[0]);
            }
        }
        if (managerEnd) managerEnd(context, camera, method);
        ReleaseProjection(camera);
    }

    inline void BeforeCamera(void* camera)
    {
        if (!lease.owner || lease.restoring || lease.owner != g_sceneOwner.presenterIdentity ||
            lease.scene != g_sceneOwner.sceneHandle || !CameraBridge::getMain ||
            camera != CameraBridge::getMain(nullptr) || !CameraBridge::IsAlive(camera) ||
            GakuMotion::Core::Instance().injectionPolicy.Read().captureDepth != 0 ||
            !GakuMotion::capture::LiveAutoPhotoIdle()) return;
        bool stereo{};
        float aspect{};
        Projection native{};
        if (!LiveLetterboxProbe::Read(getStereo, camera, stereo) || stereo ||
            !LiveLetterboxProbe::Read(getAspect, camera, aspect) ||
            !LiveLetterboxProbe::Read(getProjection, camera, native)) return;

        // The pipeline and manager callbacks can both run for the same camera.
        // Reuse our write if it survived, or follow the newer native lens.
        if (projectedCamera) {
            const auto target = LiveActorProps::Target();
            if (!target) return;
            const bool sameCamera = target(projectedCamera) == camera;
            if (sameCamera && projectionWritten && native == writtenProjection) return;
            if (sameCamera && projectionWritten && !projectionRefreshLogged && g_hostContext.logInfo) {
                projectionRefreshLogged = true;
                g_hostContext.logInfo("[GakuMotion][LiveAspectPreview] refreshing projection after a render callback changed it: previous_x=%.5f native_x=%.5f",
                    writtenProjection[0], native[0]);
            }
            if (!ReleaseProjection()) return;
            if (!sameCamera) ++cameraHandoffs;
        }

        using namespace GakuMotion::live_aspect;
        const auto leaseCamera = LiveActorProps::Target();
        const bool initialCamera = leaseCamera && camera == leaseCamera(lease.camera);
        const bool motionLens = CameraBridge::Controller().BlocksCamera(camera);
        if (initialCamera && !motionLens && lease.nativeHorizontalScale == 0.f &&
            !projectionObserved && ProjectionMatchesAspect(native, aspect) &&
            std::abs(GakuMotion::Core::Instance().liveObservation.time - lease.originalLiveTime) < 0.02f)
            lease.nativeHorizontalScale = HorizontalScaleAfterSwitch(
                lease.originalProjection, native, lease.originalCameraAspect, aspect);
        float lensScale = initialCamera && !motionLens ? lease.nativeHorizontalScale : 0.f;
        if (lease.physicalLens && !motionLens) {
            std::array<float, 2> sensor{};
            float focal{};
            if (LiveLetterboxProbe::Read(getPhysicalSensor, camera, sensor) &&
                LiveLetterboxProbe::Read(getFocalLength, camera, focal))
                lensScale = PhysicalHorizontalCorrection(native, focal, sensor[1], lease.originalCameraAspect);
        }
        const auto now = std::chrono::steady_clock::now();
        const bool sampleLens = leaseCamera && lensRenderSamples < 20 && now >= nextLensSample;
        if (sampleLens) {
            ++lensRenderSamples;
            nextLensSample = now + std::chrono::milliseconds(500);
            ReportLens("render_before_compensation", leaseCamera(lease.helper), camera);
        }
        auto widened = native;
        // The output stays 16:9 even when a newly selected Live camera
        // reports the original wide lens aspect.
        if (!ExpandLiveCameraProjection(widened, aspect, lease.originalCameraAspect, previewRatio, lensScale)) {
            ++unsupportedProjectionFrames;
            return;
        }
        const bool wideCamera = Matches(aspect, lease.originalCameraAspect);
        const bool wideProjection = ProjectionMatchesAspect(native, lease.originalCameraAspect);
        projectedCamera = StageLoader::newHandle(camera, false);
        if (!projectedCamera) return;
        writtenProjection = widened;
        displacedProjection = native;
        displacedPhysicalMode = false;
        if (setPhysicalMode) LiveLetterboxProbe::Read(getPhysicalMode, camera, displacedPhysicalMode);
        displacedWideProjection = wideProjection && !wideCamera;
        projectionWritten = widened != native;
        if (projectionWritten && !Invoke(setProjection, camera, widened.data())) {
            ReleaseProjection(camera);
            return;
        }
        if (wideCamera) ++wideCameraFrames;
        if (sampleLens) ReportLens("render_with_preview", leaseCamera(lease.helper), camera);
        if (!projectionObserved) {
            Projection actual{};
            projectionObserved = LiveLetterboxProbe::Read(getProjection, camera, actual) && actual == widened;
            if (projectionObserved && g_hostContext.logInfo)
                g_hostContext.logInfo("[GakuMotion][LiveAspectPreview] horizontal framing original_x=%.5f input_x=%.5f input_y=%.5f output_x=%.5f output_y=%.5f lens_scale=%.5f wide_input=%d motion_lens=%d",
                    lease.originalProjection[0], native[0], native[5], actual[0], actual[5],
                    lensScale, int(wideProjection), int(motionLens));
        }
    }

    inline bool EnsureCameraEnd()
    {
        if (managerEnd) return true;
        void* manager = FindClass("UnityEngine.CoreModule.dll", "UnityEngine.Rendering", "RenderPipelineManager");
        return manager && CameraBridge::InstallHook("RenderPipelineManager.EndCameraRendering",
            FindMethodPointer(manager, "EndCameraRendering", 2), reinterpret_cast<void*>(AfterCamera),
            reinterpret_cast<void**>(&managerEnd));
    }

    inline bool PrepareProjection(const GakuMotion::ExactMethodMetadata& md)
    {
        if (!CameraBridge::ready) return false;
        if (getProjection && setProjection && resetProjection && getAspect && getStereo && managerEnd) return true;
        void* cameraClass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Camera");
        void* matrixClass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Matrix4x4");
        if (!cameraClass || !LiveLetterboxProbe::HasValueSize(matrixClass, sizeof(Projection))) return false;
        getProjection = md.Find(cameraClass, "get_projectionMatrix", false, {0x11, matrixClass}, {});
        setProjection = md.Find(cameraClass, "set_projectionMatrix", false, {0x01}, {{0x11, matrixClass}});
        resetProjection = md.Find(cameraClass, "ResetProjectionMatrix", false, {0x01}, {});
        getAspect = md.Find(cameraClass, "get_aspect", false, {0x0c}, {});
        getStereo = md.Find(cameraClass, "get_stereoEnabled", false, {0x02}, {});
        return getProjection && setProjection && resetProjection && getAspect && getStereo &&
            EnsureCameraEnd();
    }

    inline void DropLease()
    {
        CameraBridge::projectionBegin = nullptr;
        if (lease.camera) StageLoader::freeHandle(lease.camera);
        if (lease.helper) StageLoader::freeHandle(lease.helper);
        if (lease.fitter) StageLoader::freeHandle(lease.fitter);
        lease = {};
    }

    inline void ReportManagedFovWriter(void* pc, void* klass)
    {
        if (!pc || !klass || !g_hostContext.logInfo) return;
        DWORD64 imageBase{};
        const auto address = reinterpret_cast<DWORD64>(pc);
        const auto* function = RtlLookupFunctionEntry(address - 1, &imageBase, nullptr);
        if (!function) return;
        const auto start = imageBase + function->BeginAddress;
        const auto md = GroundShadowProbeBootstrap::Resolve(g_gameAssembly).method;
        if (!md.methods || !md.name) return;
        void* iterator = nullptr;
        while (const auto* method = md.methods(klass, &iterator)) {
            if (reinterpret_cast<DWORD64>(GroundShadowProbeBootstrap::MethodPointer(method)) == start)
                g_hostContext.logInfo("[GakuMotion][LiveLens] managed 40-degree caller: %s", md.name(method));
        }
    }

    inline void ObserveRestoredFov(void* camera, float fov)
    {
        if (fovWriteSamples >= 3 || !Matches(fov, 40.f) || CameraBridge::writing ||
            (!restoredOwner && (!lease.owner || !lease.restoring))) return;
        const auto target = LiveActorProps::Target();
        const auto cameraHandle = restoredCamera ? restoredCamera : lease.camera;
        if (!target || !cameraHandle) return;
        void* main = target(cameraHandle);
        if (!CameraBridge::IsAlive(main) || camera != CameraBridge::Self(main)) return;
        ++fovWriteSamples;
        void* stack[8]{};
        const auto count = CaptureStackBackTrace(0, 8, stack, nullptr);
        const auto base = reinterpret_cast<uintptr_t>(g_gameAssembly);
        if (g_hostContext.logInfo)
            g_hostContext.logInfo("[GakuMotion][LiveLens] 40-degree write: frames=%u game_base=%p caller=%p,%p,%p,%p,%p,%p,%p,%p",
                unsigned(count), reinterpret_cast<void*>(base), stack[0], stack[1], stack[2], stack[3],
                stack[4], stack[5], stack[6], stack[7]);
        if (fovWriteSamples == 1) {
            for (unsigned i = 2; i < count; ++i) {
                ReportManagedFovWriter(stack[i], CameraBridge::brainKlass);
                ReportManagedFovWriter(stack[i], nativeHelperClass);
            }
        }
    }

    inline void FinishRestoreObservation()
    {
        if (restoredHelper) StageLoader::freeHandle(restoredHelper);
        if (restoredCamera) StageLoader::freeHandle(restoredCamera);
        restoredHelper = restoredCamera = {};
        restoredOwner = 0;
        CameraBridge::projectionBegin = nullptr;
        CameraBridge::observeFovWrite = nullptr;
    }

    inline void CheckNativeHandback(void* camera)
    {
        if (restoredOwner != g_sceneOwner.presenterIdentity || restoredScene != g_sceneOwner.sceneHandle ||
            GakuMotion::Core::Instance().injectionPolicy.Read().captureDepth != 0) {
            FinishRestoreObservation();
            return;
        }
        const auto target = LiveActorProps::Target();
        if (!target || camera != target(restoredCamera)) return;
        void* helper = target(restoredHelper);
        ReportLens("after_native_render_update", helper, camera);
        if (++restoreRenderChecks >= 2) FinishRestoreObservation();
    }

    inline bool RestorePhysicalLens(void* camera, std::array<float, 2> sensor, float focal)
    {
        using namespace GakuMotion::live_aspect;
        float aspect = lease.originalCameraAspect;
        bool physical = lease.originalPhysicalMode;
        const float vertical = PhysicalVerticalScale(focal, sensor[1]);
        if (vertical <= 0.f) return false;
        sensor[0] = sensor[1] * lease.originalSensorRatio;
        float fov = 2.f * std::atan(1.f / vertical) * (180.f / 3.14159265358979323846f);

        std::array<float, 2> actualSensor{};
        float actualAspect{}, actualFocal{};
        bool actualPhysical{};
        Projection actual{};
        // Reset the temporary matrix before restoring the automatic lens mode.
        bool modeAfterReset{};
        if (!Invoke(resetProjection, camera, nullptr)) return false;
        LiveLetterboxProbe::Read(getPhysicalMode, camera, modeAfterReset);
        if (!Invoke(setPhysicalSensor, camera, sensor.data()) ||
            !Invoke(setFocalLength, camera, &focal) ||
            !Invoke(setAspect, camera, &aspect) ||
            !Invoke(setPhysicalMode, camera, &physical) ||
            (!physical && !Invoke(setFieldOfView, camera, &fov)) ||
            !LiveLetterboxProbe::Read(getPhysicalSensor, camera, actualSensor) ||
            !LiveLetterboxProbe::Read(getAspect, camera, actualAspect) ||
            !LiveLetterboxProbe::Read(getFocalLength, camera, actualFocal) ||
            !LiveLetterboxProbe::Read(getProjection, camera, actual)) return false;
        const bool lensRestored = Matches(actualAspect, aspect) && Matches(actualFocal, focal) &&
            Matches(actualSensor[0], sensor[0]) && Matches(actualSensor[1], sensor[1]) &&
            ProjectionMatchesAspect(actual, aspect) && Matches(actual[5], vertical);
        const bool modeRead = LiveLetterboxProbe::Read(getPhysicalMode, camera, actualPhysical);
        if (g_hostContext.logInfo)
            g_hostContext.logInfo("[GakuMotion][LiveLens] restore mode after_matrix_reset=%d final=%d expected=%d",
                int(modeAfterReset), int(actualPhysical), int(physical));
        if ((!lensRestored || !modeRead || actualPhysical != physical) && g_hostContext.logWarn)
            g_hostContext.logWarn("[GakuMotion][LiveLens] restore verification: lens_ok=%d mode_read=%d mode_expected=%d mode_actual=%d focal=%.6f/%.6f sensor=%.6f,%.6f/%.6f,%.6f aspect=%.6f/%.6f scale_y=%.6f/%.6f",
                int(lensRestored), int(modeRead), int(physical), int(actualPhysical), actualFocal, focal,
                actualSensor[0], actualSensor[1], sensor[0], sensor[1], actualAspect, aspect, actual[5], vertical);
        // Cinemachine can own Unity's mode flag while yielding the original
        // lens. Once the visible lens matches, let the native timeline resume.
        return lensRestored;
    }

    inline bool Restore(bool sameOwner)
    {
        if (!lease.owner) return ReleaseProjection();
        lease.restoring = true;
        if (!ReleaseProjection()) return false;
        const auto target = LiveActorProps::Target();
        if (!target) return false;
        void* helper = target(lease.helper);
        void* fitter = target(lease.fitter);
        void* camera = target(lease.camera);
        // The native output camera can survive a Live presenter change.
        const bool reusedCamera = CameraBridge::IsAlive(camera) && CameraBridge::getMain &&
            camera == CameraBridge::getMain(nullptr);
        float currentAspect{};
        const bool needsCameraRestore = sameOwner || (reusedCamera &&
            LiveLetterboxProbe::Read(getAspect, camera, currentAspect) && Matches(currentAspect, previewRatio));
        if (sameOwner) ReportLens("before_restore", helper, camera);
        std::array<float, 2> sensor{};
        float focal{};
        const bool restoreLens = sameOwner && lease.physicalLens && CameraBridge::IsAlive(camera);
        const bool lensRead = !restoreLens || (LiveLetterboxProbe::Read(getPhysicalSensor, camera, sensor) &&
            LiveLetterboxProbe::Read(getFocalLength, camera, focal));
        bool useNativeWide = false;
        CameraBridge::observeFovWrite = ObserveRestoredFov;
        const bool nativeOk = !needsCameraRestore || Invoke(lease.setCamera, helper, &useNativeWide);
        const bool cameraOk = nativeOk && lensRead && (!restoreLens || RestorePhysicalLens(camera, sensor, focal));
        float ratio = 0.0f;
        const bool uiOk = !fitter || !CameraBridge::IsAlive(fitter) ||
            (Invoke(lease.setRatio, fitter, &lease.originalRatio) &&
             LiveLetterboxProbe::Read(lease.getRatio, fitter, ratio) && Matches(ratio, lease.originalRatio));
        if (sameOwner) ReportLens("after_restore", helper, camera);
        const bool ok = cameraOk && uiOk;
        if (g_hostContext.logInfo)
            g_hostContext.logInfo("[GakuMotion][LiveAspectPreview] restore scene=%d same_owner=%d camera_requested=%d camera_ok=%d ui=%d",
                lease.scene, int(sameOwner), int(needsCameraRestore), int(cameraOk), int(uiOk));
        if (g_hostContext.logInfo)
            g_hostContext.logInfo("[GakuMotion][LiveAspectPreview] render summary wide_camera=%u unsupported_projection=%u camera_handoffs=%u",
                wideCameraFrames, unsupportedProjectionFrames, cameraHandoffs);
        if (ok) {
            if (sameOwner && restoreLens) {
                restoredOwner = lease.owner;
                restoredScene = lease.scene;
                restoredHelper = lease.helper;
                restoredCamera = lease.camera;
                lease.helper = lease.camera = {};
                restoreRenderChecks = 0;
                restoreObservationDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
            }
            DropLease();
            if (restoredOwner) CameraBridge::projectionBegin = CheckNativeHandback;
            else CameraBridge::observeFovWrite = nullptr;
        }
        return ok;
    }

    inline bool Apply(uintptr_t owner, int scene, const LiveLetterboxProbe::Fitters& ui)
    {
        if (ui.count != 1 || !Matches(ui.ratio, normalRatio) || !g_gameAssembly ||
            !StageLoader::newHandle || !StageLoader::freeHandle || !LiveActorProps::Target() ||
            !g_faceRuntime.objectClass || !g_faceRuntime.readField) return false;

        const auto md = GroundShadowProbeBootstrap::Resolve(g_gameAssembly).method;
        if (!PrepareProjection(md)) return false;
        PrepareParaffin(md);
        float originalCameraAspect{};
        Projection originalProjection{};
        void* camera = CameraBridge::getMain ? CameraBridge::getMain(nullptr) : nullptr;
        if (!CameraBridge::IsAlive(camera) ||
            !LiveLetterboxProbe::Read(getAspect, camera, originalCameraAspect) ||
            !Matches(originalCameraAspect, normalRatio)) return false;
        LiveLetterboxProbe::Read(getProjection, camera, originalProjection);
        void* helperClass = FindClass("Assembly-CSharp.dll", "Campus.Live", "LiveSceneCameraHelper");
        void* presenterClass = FindClass("Assembly-CSharp.dll", "Campus.Live", "LiveScenePresenter");
        void* presenter = reinterpret_cast<void*>(owner);
        void* field = presenterClass && g_faceRuntime.objectClass(presenter) == presenterClass
            ? g_faceRuntime.InstanceField(presenter, "_cameraHelper", 0x12) : nullptr;
        void* helper = nullptr;
        if (field) g_faceRuntime.readField(presenter, field, &helper);
        if (!helper || !helperClass || g_faceRuntime.objectClass(helper) != helperClass) return false;

        if (restoredOwner) FinishRestoreObservation();
        nativeHelperClass = helperClass;
        fovWriteSamples = 0;
        const void* setCamera = md.Find(helperClass, "SetVLCameraAspectRatio", false, {0x01}, {{0x02}});
        const void* setRatio = md.Find(ui.fitterClass, "set_aspectRatio", false, {0x01}, {{0x0c}});
        if (!setCamera || !setRatio) return false;

        lease = {owner, scene, StageLoader::newHandle(camera, false),
            StageLoader::newHandle(helper, false), StageLoader::newHandle(ui.fitter, false),
            setCamera, setRatio, ui.getRatio, ui.ratio, originalCameraAspect};
        if (!lease.camera || !lease.helper || !lease.fitter) {
            DropLease();
            return false;
        }

        cameraModelClass = FindClass("Assembly-CSharp.dll", "Campus.Live", "LiveSceneCameraModel");
        getSensorScale = cameraModelClass ? md.Find(cameraModelClass, "get_SensorScale", false, {0x0c}, {}) : nullptr;
        void* cameraClass = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Camera");
        void* vector2 = FindClass("UnityEngine.CoreModule.dll", "UnityEngine", "Vector2");
        getPhysicalSensor = cameraClass && LiveLetterboxProbe::HasValueSize(vector2, 8)
            ? md.Find(cameraClass, "get_sensorSize", false, {0x11, vector2}, {}) : nullptr;
        getFocalLength = cameraClass ? md.Find(cameraClass, "get_focalLength", false, {0x0c}, {}) : nullptr;
        getFieldOfView = cameraClass ? md.Find(cameraClass, "get_fieldOfView", false, {0x0c}, {}) : nullptr;
        getPhysicalMode = cameraClass ? md.Find(cameraClass, "get_usePhysicalProperties", false, {0x02}, {}) : nullptr;
        setPhysicalMode = cameraClass ? md.Find(cameraClass, "set_usePhysicalProperties", false, {0x01}, {{0x02}}) : nullptr;
        setPhysicalSensor = getPhysicalSensor ? md.Find(cameraClass, "set_sensorSize", false, {0x01}, {{0x11, vector2}}) : nullptr;
        setFocalLength = cameraClass ? md.Find(cameraClass, "set_focalLength", false, {0x01}, {{0x0c}}) : nullptr;
        setFieldOfView = cameraClass ? md.Find(cameraClass, "set_fieldOfView", false, {0x01}, {{0x0c}}) : nullptr;
        setAspect = cameraClass ? md.Find(cameraClass, "set_aspect", false, {0x01}, {{0x0c}}) : nullptr;
        std::array<float, 2> sensor{};
        float focal{};
        if (setPhysicalMode && setPhysicalSensor && setFocalLength && setFieldOfView && setAspect &&
            LiveLetterboxProbe::Read(getPhysicalMode, camera, lease.originalPhysicalMode) &&
            LiveLetterboxProbe::Read(getPhysicalSensor, camera, sensor) &&
            LiveLetterboxProbe::Read(getFocalLength, camera, focal)) {
            const float vertical = GakuMotion::live_aspect::PhysicalVerticalScale(focal, sensor[1]);
            lease.physicalLens = vertical > 0.f &&
                Matches(vertical, originalProjection[5]) &&
                Matches(sensor[0] / sensor[1], originalCameraAspect) &&
                GakuMotion::live_aspect::ProjectionMatchesAspect(originalProjection, originalCameraAspect);
            if (lease.physicalLens) lease.originalSensorRatio = sensor[0] / sensor[1];
        }
        ReportLens("before_native_switch", helper, camera);
        bool useNative169 = true;
        const bool cameraSwitched = Invoke(setCamera, helper, &useNative169);
        ReportLens("after_native_switch", helper, camera);
        float target = previewRatio;
        float actual = 0.0f;
        if (!cameraSwitched || !Invoke(setRatio, ui.fitter, &target) ||
            !LiveLetterboxProbe::Read(ui.getRatio, ui.fitter, actual) || !Matches(actual, target)) {
            Restore(true);
            return false;
        }
        lease.originalProjection = originalProjection;
        lease.originalLiveTime = GakuMotion::Core::Instance().liveObservation.time;
        float switchedAspect{};
        Projection switchedProjection{};
        if (camera == CameraBridge::getMain(nullptr) &&
            LiveLetterboxProbe::Read(getAspect, camera, switchedAspect) && Matches(switchedAspect, previewRatio) &&
            LiveLetterboxProbe::Read(getProjection, camera, switchedProjection))
            lease.nativeHorizontalScale = GakuMotion::live_aspect::HorizontalScaleAfterSwitch(
                originalProjection, switchedProjection, originalCameraAspect, switchedAspect);
        ReportLens("after_ui_switch", helper, camera);
        lensRenderSamples = 0;
        nextLensSample = {};
        projectionObserved = false;
        wideCameraFrames = unsupportedProjectionFrames = cameraHandoffs = 0;
        projectionRefreshLogged = false;
        projectionDisplacedLogged = false;
        flareAspectObserved = false;
        CameraBridge::projectionBegin = BeforeCamera;
        return true;
    }

    inline void Tick(GakuMotion::Core& core)
    {
        using Clock = std::chrono::steady_clock;
        static uintptr_t attemptedOwner{};
        static int attemptedScene{};
        static auto inspectAt = Clock::time_point{};
        static auto restoreAt = Clock::time_point{};
        const auto now = Clock::now();
        const auto owner = g_sceneOwner.Valid() && g_sceneOwner.role == GakuMotion::injection::OwnerRole::Live
            ? g_sceneOwner.presenterIdentity : 0;
        const int scene = owner ? g_sceneOwner.sceneHandle : 0;
        if (restoredOwner && (restoredOwner != owner || restoredScene != scene || now >= restoreObservationDeadline))
            FinishRestoreObservation();
        const bool takeover = owner && owner == core.liveOwnerToken && scene == core.liveOwnerScene &&
            core.liveTakeoverActive && !core.liveTakeoverFault;
        // The handoff releases pose and lens driving. The render-scoped
        // framing lease can continue using Unity's current projection/FOV.
        const bool requested = takeover && core.liveAspectPreviewRequested;
        const bool cameraEffects = takeover && !GakuMotion::camera_handoff::Requested();
        const bool sameOwner = lease.owner && lease.owner == owner && lease.scene == scene;
        const bool protectedCamera = core.injectionPolicy.Read().captureDepth != 0 ||
            !GakuMotion::capture::LiveAutoPhotoIdle();
        if (takeover && !protectedCamera && !flareHooksAttempted && g_gameAssembly)
            PrepareParaffin(GroundShadowProbeBootstrap::Resolve(g_gameAssembly).method);
        core.liveParaffinAvailable = flareAspectHookReady;
        suppressParaffin.store(cameraEffects && !protectedCamera && core.liveParaffinAvailable && !core.liveParaffinEnabled,
            std::memory_order_release);
        if (!core.liveTakeoverActive) {
            core.liveParaffinEnabled = true;
            core.liveDepthOfFieldOverride = -1;
        }
        const bool disableDepth = cameraEffects && !protectedCamera && core.ShouldDisableLiveDof();
        const bool depthInstalled = disableDepth && CameraBridge::InstallIndependentDof();
        core.liveDepthOfFieldUnavailable = disableDepth && !depthInstalled;
        CameraBridge::independentDofDisabled.store(depthInstalled, std::memory_order_release);
        static auto lastDofTrace = Clock::time_point{};
        if (disableDepth && g_hostContext.logInfo && now - lastDofTrace >= std::chrono::seconds(4)) {
            lastDofTrace = now;
            g_hostContext.logInfo("[GakuMotion][LiveDoFRenderTrace] hook=%d calls=%llu skipped=%llu",
                int(depthInstalled), static_cast<unsigned long long>(CameraBridge::dofRenderCalls.load(std::memory_order_relaxed)),
                static_cast<unsigned long long>(CameraBridge::dofRenderSkipped.load(std::memory_order_relaxed)));
        }

        if (lease.owner && (lease.restoring || !requested || !sameOwner)) {
            if (!protectedCamera && now >= restoreAt) {
                restoreAt = now + std::chrono::milliseconds(300);
                if (Restore(sameOwner)) {
                    if (!requested || !sameOwner) {
                        attemptedOwner = 0;
                        attemptedScene = 0;
                    }
                    inspectAt = {};
                    LiveLetterboxProbe::Report(scene);
                }
            }
            return;
        }
        restoreAt = {};
        if (!requested) {
            attemptedOwner = 0;
            attemptedScene = 0;
            return;
        }
        if (protectedCamera) return;

        if (lease.owner) {
            if (inspectAt != Clock::time_point{} && now >= inspectAt) {
                inspectAt = {};
                if (!projectionObserved) {
                    Restore(sameOwner);
                    core.liveControlNotice = "未确认 16:9 构图，已尝试恢复原画幅。";
                    if (g_hostContext.logWarn)
                        g_hostContext.logWarn("[GakuMotion][LiveAspectPreview] no verified render projection; scene=%d", scene);
                }
            }
            return;
        }
        if (attemptedOwner == owner && attemptedScene == scene) return;
        attemptedOwner = owner;
        attemptedScene = scene;
        const auto ui = LiveLetterboxProbe::FindFitters(scene);
        const bool applied = Apply(owner, scene, ui);
        if (g_hostContext.logInfo)
            g_hostContext.logInfo("[GakuMotion][LiveAspectPreview] scene=%d wrote_16x9=%d fitters=%u original=%.4f live_time=%.3f",
                scene, int(applied), ui.count, ui.ratio, core.liveObservation.time);
        if (!applied) core.liveControlNotice = "当前镜头无法启用 16:9 画幅。";
        inspectAt = now + std::chrono::seconds(1);
    }
}
