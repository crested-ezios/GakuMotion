// SPDX-License-Identifier: MIT
// Private callbacks adapted from GakuAudio v0.2.0 GakuAudioPlugin.cpp.
#include "GkEmbeddedAudio.hpp"
#include "../deps/GakuAudio/src/GakuAudioEngine.hpp"
#include <memory>

namespace {
    struct PluginContext {
        GakuAudio::AudioEngine engine;
        GakuAudioServiceV1 service{};
    };
    std::unique_ptr<PluginContext> instance;

    GakuStatus ApiOpenAndPlay(void* ctx, const char* pathUtf8, double startSeconds)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.OpenAndPlay(pathUtf8, startSeconds) : GAKU_E_INVALID_ARGUMENT;
    }
    GakuStatus ApiPause(void* ctx)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.Pause() : GAKU_E_INVALID_ARGUMENT;
    }
    GakuStatus ApiResumeAt(void* ctx, double seconds)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.ResumeAt(seconds) : GAKU_E_INVALID_ARGUMENT;
    }
    GakuStatus ApiSeek(void* ctx, double seconds, uint32_t whilePlaying)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.Seek(seconds, whilePlaying != 0) : GAKU_E_INVALID_ARGUMENT;
    }
    GakuStatus ApiStop(void* ctx)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.Stop() : GAKU_E_INVALID_ARGUMENT;
    }
    GakuStatus ApiObserve(void* ctx, GakuAudioObservationV1* output)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.Observe(output) : GAKU_E_INVALID_ARGUMENT;
    }
    GakuStatus ApiSetVolume(void* ctx, float volume)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.SetVolume(volume) : GAKU_E_INVALID_ARGUMENT;
    }
    GakuStatus ApiSetPlaybackRate(void* ctx, float rate)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.SetPlaybackRate(rate) : GAKU_E_INVALID_ARGUMENT;
    }
    GakuStatus ApiProbeFile(void* ctx, const char* pathUtf8, GakuAudioMetadataV1* output)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.ProbeFile(pathUtf8, output) : GAKU_E_INVALID_ARGUMENT;
    }
    GakuStatus ApiExtractCover(void* ctx, const char* pathUtf8, void* outBuffer, uint32_t bufferCapacity,
        uint32_t* outBytes, char* outMime32)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.ExtractCover(
            pathUtf8, outBuffer, bufferCapacity, outBytes, outMime32) : GAKU_E_INVALID_ARGUMENT;
    }
    uint32_t ApiGetPresetCount(void* ctx)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.GetPresetCount() : 0u;
    }
    GakuStatus ApiGetPreset(void* ctx, uint32_t index, GakuAudioEffectPresetV1* output)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.GetPreset(index, output) : GAKU_E_INVALID_ARGUMENT;
    }
    GakuStatus ApiGetActivePreset(void* ctx, char* outId, uint32_t capacity)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.GetActivePreset(outId, capacity) : GAKU_E_INVALID_ARGUMENT;
    }
    GakuStatus ApiSetActivePreset(void* ctx, const char* presetId)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.SetActivePreset(presetId) : GAKU_E_INVALID_ARGUMENT;
    }
    GakuStatus ApiRenderOfflineWav(void* ctx, const GakuAudioOfflineRenderRequestV1* request,
        char* errorBuffer, uint32_t errorCapacity)
    {
        return ctx ? static_cast<PluginContext*>(ctx)->engine.RenderOfflineWav(request, errorBuffer, errorCapacity) : GAKU_E_INVALID_ARGUMENT;
    }

}

namespace GakuMotion::audio {
    const GakuAudioServiceV1* EmbeddedAudio(const std::filesystem::path& configRoot)
    {
        if (instance) return &instance->service;
        auto ctx = std::make_unique<PluginContext>();
        if (!configRoot.empty())
        {
            auto path = configRoot / L"embedded_audio.json";
            std::error_code ec;
            const auto old = configRoot.parent_path() / L"gakuaudio/config.json";
            if (!std::filesystem::exists(path, ec) && std::filesystem::is_regular_file(old, ec))
            {
                std::filesystem::create_directories(configRoot, ec);
                std::filesystem::copy_file(old, path, std::filesystem::copy_options::skip_existing, ec);
            }
            ctx->engine.SetConfigPath(path);
        }
        ctx->service.abiVersion = GAKU_AUDIO_VERSION;
        ctx->service.structSize = sizeof(GakuAudioServiceV1);
        ctx->service.context = ctx.get();
        ctx->service.openAndPlay = &ApiOpenAndPlay;
        ctx->service.pause = &ApiPause;
        ctx->service.resumeAt = &ApiResumeAt;
        ctx->service.seek = &ApiSeek;
        ctx->service.stop = &ApiStop;
        ctx->service.observe = &ApiObserve;
        ctx->service.setVolume = &ApiSetVolume;
        ctx->service.setPlaybackRate = &ApiSetPlaybackRate;
        ctx->service.probeFile = &ApiProbeFile;
        ctx->service.extractCover = &ApiExtractCover;
        ctx->service.getPresetCount = &ApiGetPresetCount;
        ctx->service.getPreset = &ApiGetPreset;
        ctx->service.getActivePreset = &ApiGetActivePreset;
        ctx->service.setActivePreset = &ApiSetActivePreset;
        ctx->service.renderOfflineWav = &ApiRenderOfflineWav;

        instance = std::move(ctx);
        return &instance->service;
    }

    void ShutdownEmbeddedAudio()
    {
        instance.reset();
    }
}
