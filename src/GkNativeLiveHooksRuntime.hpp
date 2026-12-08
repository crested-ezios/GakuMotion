#pragma once
#include "GkEquipmentLateShare.hpp"
namespace NativeLiveRuntime
{
    namespace frame_hooks
    {
        using Callback = void (*)(void*, const void*);
        inline Callback originalUpdate{}, originalLate{}, originalReceiver{};
        inline void *targets[3]{};
        inline std::atomic<int> controllerId{}, receiverId{}, controllerScene{}, receiverScene{};
        inline bool IsOwned(void* value, int expected, int scene)
        {
            if (!expected || !ProtectionOnUnityThread() || !value) return false;
            // Only inspect this fresh callback argument. Never dereference an
            // old cached component; require both component and scene identity.
            try
            {
                if (r::Read<int>(StageLoader::instanceId, value) != expected) return false;
                r::Arena roots; void* go = roots.Keep(r::Call(StageLoader::componentGo, value));
                return r::Read<int>(StageLoader::goScene, go) == scene;
            }
            catch (...) { return false; }
        }
        inline void Update(void* value, const void* method)
        { if (!IsOwned(value, controllerId.load(), controllerScene.load()) && originalUpdate) originalUpdate(value, method); }
        inline void Late(void* value, const void* method)
        { if (!IsOwned(value, controllerId.load(), controllerScene.load()) && originalLate) originalLate(value, method); }
        inline void Receiver(void* value, const void* method)
        { if (!IsOwned(value, receiverId.load(), receiverScene.load()) && originalReceiver) originalReceiver(value, method); }
        // True while LateUpdate rides on the LiveEquipment lease (targets[1] stays null).
        inline bool sharedLate{};
        inline bool SkipShared(void* value) { return IsOwned(value, controllerId.load(), controllerScene.load()); }
        inline void Release();
        inline bool Install()
        {
            if (targets[0] || targets[1] || targets[2])
                return targets[0] && targets[2] && (targets[1] || sharedLate) && originalUpdate && originalLate && originalReceiver;
            if (!GakuMotion::host::hooks.acquireBatch || !GakuMotion::host::hooks.release) return false;
            const void* callbackMethods[]{equipmentUpdate, equipmentLate, receiverUpdate};
            void* addresses[3]{};
            for (int i = 0; i < 3; ++i) { if (!callbackMethods[i]) return false; addresses[i] = *static_cast<void* const*>(callbackMethods[i]); }
            if (!addresses[0] || !addresses[1] || !addresses[2] || addresses[0] == addresses[1] || addresses[1] == addresses[2] || addresses[0] == addresses[2]) return false;
            const GakuHookRequest requests[]{
                {addresses[0], reinterpret_cast<void*>(Update), reinterpret_cast<void**>(&originalUpdate)},
                {addresses[1], reinterpret_cast<void*>(Late), reinterpret_cast<void**>(&originalLate)},
                {addresses[2], reinterpret_cast<void*>(Receiver), reinterpret_cast<void**>(&originalReceiver)}};
            // LiveEquipment (Art-Net) may already hold LateUpdate; the host refuses a
            // second lease on one target, so call through its trampoline instead.
            namespace late = GakuMotion::equipment_late;
            const auto heldOriginal = late::heldOriginal.load(std::memory_order_acquire);
            sharedLate = heldOriginal && late::heldTarget.load(std::memory_order_acquire) == addresses[1];
            const GakuHookRequest shared[]{requests[0], requests[2]};
            const auto status = sharedLate ?
                GakuMotion::host::hooks.acquireBatch(GakuMotion::host::hooks.context, 2, shared) :
                GakuMotion::host::hooks.acquireBatch(GakuMotion::host::hooks.context, 3, requests);
            if (sharedLate) originalLate = heldOriginal;
            // Batch acquisition is atomic in the host contract. Preserve any
            // returned trampoline/lease even on an abnormal host response.
            Callback originals[]{originalUpdate, originalLate, originalReceiver};
            for (int i = 0; i < 3; ++i)
                if (!(i == 1 && sharedLate) && (status == GAKU_OK || originals[i])) targets[i] = addresses[i];
            const bool ready = status == GAKU_OK && originalUpdate && originalLate && originalReceiver;
            if (ready && sharedLate) late::skip.store(SkipShared, std::memory_order_release);
            if (!ready) Release();
            return ready;
        }
        inline void Release()
        {
            GakuMotion::equipment_late::skip.store(nullptr, std::memory_order_release);
            controllerId.store(0); receiverId.store(0); controllerScene.store(0); receiverScene.store(0);
            for (auto& target : targets)
                if (target && GakuMotion::host::hooks.release &&
                    GakuMotion::host::hooks.release(GakuMotion::host::hooks.context, target) == GAKU_OK) target = nullptr;
            if (!targets[0] && !targets[1] && !targets[2]) sharedLate = false;
            // Trampolines are process-lifetime, including failed hook release.
        }
    }
}
