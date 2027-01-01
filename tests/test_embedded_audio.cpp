// SPDX-License-Identifier: MIT
#define NOMINMAX
#include <windows.h>
#include "GkEmbeddedAudio.hpp"
#include "GkCaptureAudio.hpp"
#include "GkAudioPluginClient.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>

int main(int argc, char**)
{
    using namespace GakuMotion::audio;
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("motion-audio-" + std::to_string(GetCurrentProcessId()));
    assert(fs::create_directory(root));
    const auto file = root / "input.wav", result = root / "output.wav";
    auto utf8 = [](const fs::path& p) {
        auto s = p.u8string();
        return std::string(s.begin(), s.end());
    };
    const auto input = utf8(file), output = utf8(result);
    {
        std::ofstream stream(file, std::ios::binary);
        auto put = [&](unsigned v, int n = 4) { stream.write(reinterpret_cast<char*>(&v), n); };
        stream.write("RIFF",4); put(36+192000); stream.write("WAVEfmt ",8);
        put(16); put(1,2); put(1,2); put(48000); put(96000); put(2,2); put(16,2);
        stream.write("data",4); put(192000);
        for (int i=0;i<96000;++i) put(i%100<50 ? 2000 : -2000,2);
    }
    AudioPluginClient client;
    auto legacy = root / "gakuaudio";
    auto configs = root / "gakumotion";
    fs::create_directory(legacy);
    std::ofstream(legacy / "config.json") << R"({"version":1,"activePreset":"live"})";
    client.SetConfigRoot(configs);
    auto svc = EmbeddedAudio(configs);
    client.BindDirectService(svc);
    assert(client.Available() && svc->getPresetCount(svc->context)>1);
    assert(client.ActivePresetId()=="live");
    assert(svc->setActivePreset(svc->context,"off")==GAKU_OK);
    assert(client.ActivePresetId()=="off");
    assert(svc->setActivePreset(svc->context,"live")==GAKU_OK);
    assert(client.ActivePresetId()=="live");
    GakuAudioMetadataV1 meta{};
    meta.structSize=sizeof(meta);
    assert(svc->probeFile(svc->context,input.c_str(),&meta)==GAKU_OK && meta.valid);
    GakuAudioOfflineRenderRequestV1 r{};
    r.structSize=sizeof(r); r.abiVersion=GAKU_AUDIO_VERSION;
    r.inputPathUtf8=input.c_str(); r.outputWavPathUtf8=output.c_str();
    r.effectPresetId="live"; r.trimOffsetSeconds=.25; r.timelineDurationSeconds=1;
    r.audioSpeed=r.playbackSpeed=r.volume=1; r.targetSampleRate=48000;
    char err[256]{};
    assert(svc->renderOfflineWav(svc->context,&r,err,sizeof(err))==GAKU_OK);
    assert(svc->probeFile(svc->context,output.c_str(),&meta)==GAKU_OK);
    assert(meta.channels==2 && std::abs(meta.durationSeconds-1)<.02);
    // Offline Motion video uses a frame-count master clock. At double
    // playback speed a +0.25 s track offset becomes exactly 6000 samples.
    struct Mix {
        std::string audioPath;
        double playbackSpeed{2}, audioSpeed{.5}, audioOffset{.25}, volume{.5}, startSeconds{};
        uint64_t frames{121};
        uint32_t fps{120};
    } mix{input};
    GakuMotion::capture::MixFile tmp;
    const auto bake = tmp.Create(root, 1);
    const auto wav = fs::u8path(bake);
    auto sample = [&](size_t index) {
        std::ifstream stream(wav, std::ios::binary);
        stream.seekg(44 + index*4);
        int16_t value{};
        stream.read(reinterpret_cast<char*>(&value), 2);
        assert(stream);
        return int(value);
    };
    assert(GakuMotion::capture::Bake(svc, mix, "off", bake).empty());
    assert(fs::file_size(wav)==44 + 121*400*4);
    assert(!sample(0) && !sample(5999) && sample(6000)>980 && sample(6000)<1020);
    // The anti-alias filter rounds the edges. Check transitions by sign
    // and verify gain in the middle of each plateau.
    assert(sample(6049)>0 && sample(6050)<0 && sample(6070)<-980 && sample(48399)<0);
    tmp.Clear();
    assert(!fs::exists(wav.parent_path()));
    // At 64 fps the track starts on frame 8. A cut one frame earlier
    // keeps 750 samples of leading silence; one frame later starts on
    // the negative half of the synthetic wave, 750 source samples in.
    mix.fps=64;
    mix.frames=8;
    mix.startSeconds=7.*mix.playbackSpeed/mix.fps;
    assert(GakuMotion::capture::Bake(svc, mix, "off", tmp.Create(root, 1)).empty());
    assert(fs::file_size(wav)==44 + 8*750*4);
    assert(!sample(0) && !sample(749) && sample(750)>980 && sample(800)<0);
    tmp.Clear();
    mix.startSeconds=9.*mix.playbackSpeed/mix.fps;
    assert(GakuMotion::capture::Bake(svc, mix, "off", tmp.Create(root, 1)).empty());
    assert(fs::file_size(wav)==44 + 8*750*4);
    assert(sample(0)<0 && sample(49)<0 && sample(50)>0 && sample(70)>980);
    tmp.Clear();
    mix.startSeconds=0;
    mix.frames=121;
    mix.audioOffset=-.5;
    mix.audioSpeed=2;
    mix.fps=60;
    const auto trim=tmp.Create(root, 1);
    assert(GakuMotion::capture::Bake(svc, mix, "off", trim).empty());
    assert(fs::file_size(wav)==44 + 121*800*4);
    assert(sample(0)>0 && sample(12)>0 && sample(13)<0 && sample(19)<-980);
    assert(sample(11999)<0 && !sample(12000) && !sample(96799));
    tmp.Clear();
    mix.audioSpeed=3;
    assert(!GakuMotion::capture::Bake(svc, mix, "off", trim).empty());
    assert(!fs::exists(wav.parent_path()));
    if(argc>1) {
        assert(client.SetVolume(0) && client.OpenAndPlay(input,0));
        assert(client.SetPlaybackRate(.5f));
        Observation obs{};
        double pos=0;
        for(int i=0;i<100 && pos<.05;++i) {
            Sleep(10);
            assert(client.Observe(obs,&pos));
        }
        assert(pos>=.05 && obs.EffectivePlaying());
        assert(client.Pause() && client.Seek(.5,false));
        assert(client.Observe(obs,&pos) && obs.state==PlaybackState::Paused && std::abs(pos-.5)<.05);
        assert(client.SetPlaybackRate(1.5f));
        assert(client.ResumeAt(.5) && client.Seek(.75,true));
        assert(client.Observe(obs,&pos) && obs.EffectivePlaying());
        assert(client.Stop());
        puts("Muted transport passed");
    }
    client.BindDirectService(nullptr);
    ShutdownEmbeddedAudio();
    assert(!client.Available());
    client.BindDirectService(EmbeddedAudio(configs));
    assert(client.ActivePresetId()=="live");
    client.BindDirectService(nullptr);
    ShutdownEmbeddedAudio();
    for(auto p:{file,result,configs/"embedded_audio.json",legacy/"config.json"}) fs::remove(p);
    fs::remove(legacy);
    fs::remove(configs);
    fs::remove(root);
    puts("Embedded audio passed");
}
