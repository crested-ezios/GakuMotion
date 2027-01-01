// SPDX-License-Identifier: MIT
#pragma once
#include "GakuAudio.h"
#include <cmath>
#include <filesystem>
#include <string>

namespace GakuMotion::capture
{
	// Reuse the embedded mixer's resampler and DSP. In output seconds the
	// source position is (startSeconds + t * playbackSpeed - audioOffset) * audioSpeed.
	template<typename Info>
	std::string Bake(const GakuAudioServiceV1* mixer, const Info& info,
		const std::string& preset, const std::string& wav)
	{
		if (!mixer || !mixer->renderOfflineWav) return "离线音频服务不可用";
		const auto rate = info.playbackSpeed * info.audioSpeed;
		if (!std::isfinite(rate) || rate < .1 || rate > 5 || info.playbackSpeed <= 0 ||
			!std::isfinite(info.startSeconds) || info.startSeconds < 0 ||
			!std::isfinite(info.audioOffset) || !std::isfinite(info.volume) || !info.fps ||
			!info.frames || info.frames > 0x7fffffffULL / 4 / 48000 * info.fps)
			return "音轨速度或导出时长超出离线音频范围";
		GakuAudioOfflineRenderRequestV1 req{};
		req.abiVersion = GAKU_AUDIO_VERSION;
		req.structSize = sizeof(req);
		req.inputPathUtf8 = info.audioPath.c_str();
		req.outputWavPathUtf8 = wav.c_str();
		req.effectPresetId = preset.c_str();
		req.timelineDurationSeconds = static_cast<double>(info.frames) / info.fps;
		req.trimOffsetSeconds = (info.audioOffset - info.startSeconds) / info.playbackSpeed;
		req.audioSpeed = static_cast<float>(info.audioSpeed);
		req.playbackSpeed = static_cast<float>(info.playbackSpeed);
		req.volume = static_cast<float>(info.volume);
		req.targetSampleRate = 48000;
		char error[256]{};
		if (mixer->renderOfflineWav(mixer->context, &req, error, sizeof(error)) != GAKU_OK)
			return std::string("无法生成离线音轨，请检查导入的音频文件。") + error;
		return {};
	}

	// Only the two files in a directory created by this instance are ours.
	class MixFile
	{
		std::filesystem::path dir_;
	public:
		MixFile() = default;
		MixFile(const MixFile&) = delete;
		~MixFile() { Clear(); }
		void Clear()
		{
			if (dir_.empty()) return;
			std::error_code ec;
			std::filesystem::remove(dir_ / "mix.wav.tmp", ec);
			std::filesystem::remove(dir_ / "mix.wav", ec);
			std::filesystem::remove(dir_, ec);
			dir_.clear();
		}
		std::string Create(const std::filesystem::path& root, uint64_t nonce)
		{
			if (root.empty() || !dir_.empty()) return {};
			auto path = root / ("motion-mix-" + std::to_string(nonce));
			std::error_code ec;
			if (!std::filesystem::create_directory(path, ec)) return {};
			dir_ = path;
			auto utf8 = (path / "mix.wav").u8string();
			return {utf8.begin(), utf8.end()};
		}
	};
}
