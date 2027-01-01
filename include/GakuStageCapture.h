// SPDX-License-Identifier: MIT
// Optional Stage capture. Each call uses a fresh Loader query.
// UTF-8 strings. Input pointers are borrowed for the duration of the call.
#pragma once
#include "GakuPlugin.h"
#include <stdint.h>

#define GAKU_STAGE_CAPTURE_SERVICE "gakustage.capture/v1"
#define GAKU_STAGE_CAPTURE_VERSION 1u

struct GakuStageCaptureStateV1 {
    uint32_t abiVersion, structSize;
    uint64_t ticket; // Owner only. Zero for idle or another owner's job.
    uint32_t busy, whole;
    double elapsed;
    uint64_t encoded, repeats;
    char phase[32]; // idle, busy, preparing, starting, recording, finishing, photo
    char message[1024], path[4096], photoPath[4096];
};

struct GakuStageCaptureServiceV1 {
    uint32_t abiVersion, structSize;
    // status, start, stop, photo, openMovie, openPhoto. Only start/photo
    // issue tickets. A successful stop drains asynchronously, keeping busy set.
    GakuStatus (*command)(const char* op, uint64_t ticket, const char* optionsJson,
                          GakuStageCaptureStateV1* out);
    // Heartbeat on the game thread. One play request when ready for a whole
    // take. Confirm after Motion started its own transport. Never drives Stage.
    // GAKU_E_CONFLICT for a stale or completed ticket.
    GakuStatus (*update)(uint64_t ticket, uint32_t playing, uint32_t* requestPlay);
};

// Separate service name so that a v1 provider can never silently record the
// game window for a clean/offline request. Status uses the v1 layout.
#define GAKU_STAGE_CAPTURE_SERVICE_V2 "gakustage.capture/v2"
#define GAKU_STAGE_CAPTURE_VERSION_V2 2u
#define GAKU_STAGE_CAPTURE_PLAY 1u
#define GAKU_STAGE_CAPTURE_ACCEPTED 2u
#define GAKU_STAGE_CAPTURE_FINISHED 3u

struct GakuStageCaptureServiceV2 {
    uint32_t abiVersion, structSize;
    // clean/offline are booleans in optionsJson. Offline start only:
    // frameCount is the exact video length. Optional local 48 kHz stereo
    // PCM16 WAV is owned by Motion and available until the ticket retires.
    // Optional extension: probe with "rangeSupport" (read only, GAKU_OK).
    // "startRange" requires whole, clean and offline, plus preRollFrames
    // (integer 0..UINT32_MAX). frameCount and WAV exclude the pre-roll.
    GakuStatus (*command)(const char* op, uint64_t ticket, const char* optionsJson,
                          uint64_t frameCount, const char* wavPath,
                          GakuStageCaptureStateV1* out);
    // Unity main thread. Borrow the completed camera RenderTexture for this
    // call only. UINT64_MAX means no offline frame offered. A frame is consumed
    // once on ACCEPTED or FINISHED. No advancement on preparation heartbeats.
    // startRange uses one consecutive sequence from 0, including pre-roll.
    // The first preRollFrames are acknowledged with ACCEPTED without encoding.
    GakuStatus (*update)(uint64_t ticket, uint32_t playing, uint64_t frameIndex,
                         uint64_t unityFrame, void* targetTexture, uint32_t* action);
};
