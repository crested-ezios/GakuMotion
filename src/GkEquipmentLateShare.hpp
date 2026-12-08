#pragma once
#include <atomic>

// GakuLoader grants one lease per hook target, so LiveEquipmentController.LateUpdate
// can have only one detour. LiveEquipment (Art-Net) leases it at startup; the native
// lighting template then shares that detour instead of requesting a second, refused
// lease. Plain data only, so headless tests can include it.
namespace GakuMotion::equipment_late
{
    using Callback = void (*)(void*, const void*);
    using Filter = bool (*)(void*);
    // Published by the current lease holder; null while nobody holds it.
    inline std::atomic<void*> heldTarget{};
    inline std::atomic<Callback> heldOriginal{};
    // Set by the native template while sharing: true for the controller it drives
    // itself, whose automatic LateUpdate the holder must skip.
    inline std::atomic<Filter> skip{};
}
