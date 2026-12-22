#pragma once
#include <windows.h>
#include <atomic>

// The first plugin leases MoveNext. The second participates synchronously.
// Never cache a foreign callback past the lifetime of its module reference.
namespace LivePhotoPeer {
using Next = void (*)(void*, void*);
using Around = void (*)(void*, void*, Next);
using Query = Around (*)(void*, bool);
inline std::atomic<void*> owner{}, guest{};
inline std::atomic<Around> handler{};

struct Peer {
    HMODULE module{};
    Query query{};
    Peer(const Peer&) = delete;
    Peer& operator=(const Peer&) = delete;
    Peer() {
#ifdef VRIFY_LIVE_PHOTO
        constexpr auto name = L"GakuMotion.dll";
#else
        constexpr auto name = L"GakuVRify.dll";
#endif
        if (GetModuleHandleExW(0, name, &module))
            query = reinterpret_cast<Query>(GetProcAddress(module, "GakuLivePhotoPeerV1"));
    }
    ~Peer() { if (module) FreeLibrary(module); }
    Around find(void* target, bool wantOwner) const {
        return target && query ? query(target, wantOwner) : nullptr;
    }
};

extern "C" __declspec(dllexport) inline Around GakuLivePhotoPeerV1(void* target, bool wantOwner) {
    if (!target || (wantOwner ? owner : guest).load() != target) return nullptr;
    return handler.load();
}

inline void reset() {
    guest = nullptr;
    owner = nullptr;
    handler = nullptr;
}
inline bool available() {
    if (owner.load()) return true;
    auto target = guest.load();
    return target && Peer{}.find(target, true);
}
template<class Acquire>
bool connect(void* target, Around around, Acquire acquire) {
    if (!target || !around) return false;
    handler = around;
    if (Peer{}.find(target, true)) {
        guest = target;
        return true;
    }
    if (!acquire()) { reset(); return false; }
    owner = target;
    return true;
}
inline void dispatch(void* self, void* info, Next next) {
    Peer peer;
    auto around = peer.find(owner.load(), false);
    if (around) around(self, info, next);
    else if (next) next(self, info);
}
}
