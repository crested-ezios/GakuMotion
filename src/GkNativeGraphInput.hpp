#pragma once
#include "GakuBurstBridge.h"
namespace GakuMotion {
    inline void (*nativeGraphInput)(const GbbFrame&,const GbbStatus&,bool){};
    // Discovery needs a running Swing job. A pending publication can prime the
    // graph but must never be counted as a confirmed pose write.
    inline void NotifyNativeGraph(const GbbFrame& packet,const GbbStatus& status,int result) {
        if (!nativeGraphInput || (result!=GBB_OK && result!=GBB_PENDING) ||
            status.injection_fault || status.state>=GBB_STATE_UNAVAILABLE ||
            (status.actor && status.actor!=packet.actor)) return;
        nativeGraphInput(packet,status,result==GBB_PENDING);
    }
}
