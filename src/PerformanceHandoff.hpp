#pragma once
#include <cstdint>

namespace PerformanceHandoff {
constexpr uint32_t Camera = 1, Pose = 2, All = Camera | Pose;
constexpr auto Stage = "gakustage.performance-handoff/v1";
constexpr auto Motion = "gakumotion.performance-handoff/v1";
// Unity thread only. Return only channels whose writers have stopped.
struct Service {
    uint32_t abiVersion, structSize;
    uint32_t (*release)(uint32_t);
};
inline bool Valid(uint32_t mask) { return mask && !(mask & ~All); }

template<class Host>
bool Query(const Host& host, const char* name, Service& service) {
    return host.queryService && host.queryService(host.hostContext, name, 1,
        sizeof(service), &service) == 0 && service.abiVersion == 1 &&
        service.structSize >= sizeof(service) && service.release;
}

struct Claim {
    uint32_t held{};
    bool Acquire(uint32_t wanted, uint32_t (*request)(uint32_t)) {
        held &= wanted;
        const auto missing = wanted & ~held;
        if (missing && request) held |= request(missing) & missing;
        return !request || held == wanted;
    }
};
}
