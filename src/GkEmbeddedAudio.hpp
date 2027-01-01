// SPDX-License-Identifier: MIT
#pragma once
#include "../include/GakuAudio.h"
#include <filesystem>

namespace GakuMotion::audio {
    const GakuAudioServiceV1* EmbeddedAudio(const std::filesystem::path& configRoot);
    void ShutdownEmbeddedAudio();
}
