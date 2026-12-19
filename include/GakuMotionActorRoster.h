#pragma once
#include "GakuPlugin.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Read-only actor roster for companion plugins.
   gakumotion.actor/v1 exposes only the selected target. Ensemble and lighting
   companions also need every recognised actor in the current scene so they can
   label a per-actor panel and bind their own state to the right idol.

   The roster is a synchronized snapshot: readers copy main-thread data under
   the runtime mutex, invoke no Unity API and receive no Unity pointer.
   actorToken is stable for the lifetime of one rosterEpoch and is never a
   Unity identity. instanceId exists only so a companion can correlate an entry
   with its own Unity component handle; it is the same native handle that
   gakumotion.actor-release/v1 accepts as actorInstanceId, is not a pointer,
   may be recycled by Unity after an actor unloads, and must be treated as void
   outside the epoch it was read from. */
#define GAKU_MOTION_ACTOR_ROSTER_SERVICE "gakumotion.actor-roster/v1"
#define GAKU_MOTION_ACTOR_ROSTER_VERSION 1u

typedef struct GakuMotionActorRosterState {
    uint32_t abiVersion;
    uint32_t structSize;
    uint64_t rosterEpoch;
    uint64_t selectedToken; /* Token of the currently selected target, 0 when none. */
    uint32_t count;
    uint32_t reserved;
} GakuMotionActorRosterState;

typedef struct GakuMotionActorRosterEntry {
    uint32_t abiVersion;
    uint32_t structSize;
    uint64_t actorToken;
    int32_t instanceId; /* Epoch-scoped correlation handle, never a pointer. */
    uint32_t reserved;
    char character[32];
    char displayName[96];
    char shortName[48];
} GakuMotionActorRosterEntry;

typedef struct GakuMotionActorRosterService {
    uint32_t abiVersion;
    uint32_t structSize;
    /* Copy the current roster counters. Fails with GAKU_E_UNAVAILABLE before
       the runtime is ready or after shutdown, leaving output untouched. */
    GakuStatus (*getState)(uint32_t outputSize, GakuMotionActorRosterState* output);
    /* Copy one entry belonging to rosterEpoch. A stale epoch fails with
       GAKU_E_UNAVAILABLE; callers re-read getState and restart iteration.
       Out-of-range index fails with GAKU_E_INVALID_ARGUMENT. Both failures
       leave output untouched. */
    GakuStatus (*getEntry)(uint64_t rosterEpoch, uint32_t index, uint32_t outputSize,
        GakuMotionActorRosterEntry* output);
} GakuMotionActorRosterService;

#ifdef __cplusplus
}
#endif
