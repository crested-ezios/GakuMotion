#pragma once
#include "GakuRenderCoordination.h"
#include <atomic>

namespace GakuMotion::render_events {
enum class Route { Shared, Legacy, Unavailable };

inline bool MainCandidate(uint32_t role) {
    // Unregistered native cameras still have to pass Camera.main in the consumer.
    return role == GAKU_CAMERA_ROLE_UNKNOWN || role == GAKU_CAMERA_ROLE_NORMAL_MAIN;
}

class Observer {
    GakuRenderCoordinationServiceV1 service{};
    std::atomic_bool listening{false};
public:
    bool Active() const { return listening.load(std::memory_order_acquire); }

    Route Connect(const GakuHostApi& host, decltype(GakuRenderCoordinationCallbacksV1::onBeginCameraPost) begin,
                  decltype(GakuRenderCoordinationCallbacksV1::onEndCameraPost) end) {
        if (Active()) return Route::Shared;
        if (!host.queryService || !begin || !end) return Route::Unavailable;
        GakuRenderCoordinationServiceV1 next{};
        const auto result = host.queryService(host.hostContext, GAKU_SERVICE_RENDER_COORDINATION,
            GAKU_RENDER_COORDINATION_VERSION, sizeof(next), &next);
        if (result == GAKU_E_UNAVAILABLE) return Route::Legacy;
        if (result != GAKU_OK || next.abiVersion != GAKU_RENDER_COORDINATION_VERSION ||
            next.structSize < sizeof(next) || !next.getCapabilities || !next.registerObserver ||
            !next.unregisterObserver) return Route::Unavailable;
        GakuRenderCoordinationCallbacksV1 callbacks{};
        callbacks.abiVersion = GAKU_RENDER_COORDINATION_VERSION;
        callbacks.structSize = sizeof(callbacks);
        callbacks.observerId = "gakumotion.live-camera";
        callbacks.userData = this;
        callbacks.onBeginCameraPost = begin;
        callbacks.onEndCameraPost = end;
        if (next.registerObserver(next.context, &callbacks) != GAKU_OK) return Route::Unavailable;
        if (!(next.getCapabilities(next.context) & GAKU_RENDER_COORD_CAP_CAMERA_EVENTS)) {
            next.unregisterObserver(next.context);
            return Route::Unavailable;
        }
        service = next;
        listening.store(true, std::memory_order_release);
        return Route::Shared;
    }
    void Disconnect() {
        if (listening.exchange(false, std::memory_order_acq_rel))
            service.unregisterObserver(service.context);
    }
};
inline Observer observer;
}
