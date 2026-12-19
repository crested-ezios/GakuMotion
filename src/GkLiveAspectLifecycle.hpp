#pragma once
#include <cstdint>

namespace GakuMotion::live_takeover
{
    // The presenter can survive the handoff to Home. Terminal states stay
    // terminal for this session even if the scene model is later cleared.
    struct AspectLifecycle
    {
        bool exited{};
        uintptr_t camera{};
        bool Allows(bool known, bool ended, bool skipped, bool confirming)
        {
            if (known && (ended || skipped)) {
                exited = true;
                camera = 0;
            }
            return known && !exited && !confirming;
        }
    };
}
