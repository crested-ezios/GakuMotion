// SPDX-License-Identifier: MIT
#pragma once

#include "../deps/miniaudio/miniaudio.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace GakuAudio
{
	inline constexpr double kPi = 3.14159265358979323846;

	inline float DbToLinear(float db) noexcept
	{
		return (db <= -79.0f) ? 0.0f : std::pow(10.0f, db / 20.0f);
	}

	inline float FlushDenormal(float v) noexcept
	{
		return (std::fabs(v) < 1e-24f) ? 0.0f : v;
	}

	struct StereoBiquad
	{
		float b0{1.0f}, b1{0.0f}, b2{0.0f}, a1{0.0f}, a2{0.0f};
		float z1L{0.0f}, z2L{0.0f}, z1R{0.0f}, z2R{0.0f};
		bool bypass{true};

		void Reset() noexcept
		{
			z1L = z2L = z1R = z2R = 0.0f;
		}

		void SetBypass() noexcept
		{
			b0 = 1.0f; b1 = b2 = a1 = a2 = 0.0f;
			bypass = true;
		}

		void SetPeaking(double freq, double sampleRate, double q, double gainDb) noexcept
		{
			if (std::fabs(gainDb) < 0.01 || sampleRate <= 0.0 || freq <= 0.0 || freq >= sampleRate * 0.49)
			{
				SetBypass();
				return;
			}
			const double a = std::pow(10.0, gainDb / 40.0);
			const double w0 = 2.0 * kPi * freq / sampleRate;
			const double alpha = std::sin(w0) / (2.0 * (std::max)(0.1, q));
			const double cosW0 = std::cos(w0);
			const double norm = 1.0 + alpha / a;
			b0 = static_cast<float>((1.0 + alpha * a) / norm);
			b1 = static_cast<float>((-2.0 * cosW0) / norm);
			b2 = static_cast<float>((1.0 - alpha * a) / norm);
			a1 = static_cast<float>((-2.0 * cosW0) / norm);
			a2 = static_cast<float>((1.0 - alpha / a) / norm);
			bypass = false;
		}

		void SetLowShelf(double freq, double sampleRate, double q, double gainDb) noexcept
		{
			if (std::fabs(gainDb) < 0.01 || sampleRate <= 0.0 || freq <= 0.0 || freq >= sampleRate * 0.49)
			{
				SetBypass();
				return;
			}
			const double a = std::pow(10.0, gainDb / 40.0);
			const double w0 = 2.0 * kPi * freq / sampleRate;
			const double cosW0 = std::cos(w0);
			const double sinW0 = std::sin(w0);
			const double alpha = sinW0 / (2.0 * (std::max)(0.1, q));
			const double twoSqrtAAlpha = 2.0 * std::sqrt(a) * alpha;
			const double norm = (a + 1.0) + (a - 1.0) * cosW0 + twoSqrtAAlpha;
			b0 = static_cast<float>((a * ((a + 1.0) - (a - 1.0) * cosW0 + twoSqrtAAlpha)) / norm);
			b1 = static_cast<float>((2.0 * a * ((a - 1.0) - (a + 1.0) * cosW0)) / norm);
			b2 = static_cast<float>((a * ((a + 1.0) - (a - 1.0) * cosW0 - twoSqrtAAlpha)) / norm);
			a1 = static_cast<float>((-2.0 * ((a - 1.0) + (a + 1.0) * cosW0)) / norm);
			a2 = static_cast<float>(((a + 1.0) + (a - 1.0) * cosW0 - twoSqrtAAlpha) / norm);
			bypass = false;
		}

		void SetHighShelf(double freq, double sampleRate, double q, double gainDb) noexcept
		{
			if (std::fabs(gainDb) < 0.01 || sampleRate <= 0.0 || freq <= 0.0 || freq >= sampleRate * 0.49)
			{
				SetBypass();
				return;
			}
			const double a = std::pow(10.0, gainDb / 40.0);
			const double w0 = 2.0 * kPi * freq / sampleRate;
			const double cosW0 = std::cos(w0);
			const double sinW0 = std::sin(w0);
			const double alpha = sinW0 / (2.0 * (std::max)(0.1, q));
			const double twoSqrtAAlpha = 2.0 * std::sqrt(a) * alpha;
			const double norm = (a + 1.0) - (a - 1.0) * cosW0 + twoSqrtAAlpha;
			b0 = static_cast<float>((a * ((a + 1.0) + (a - 1.0) * cosW0 + twoSqrtAAlpha)) / norm);
			b1 = static_cast<float>((-2.0 * a * ((a - 1.0) + (a + 1.0) * cosW0)) / norm);
			b2 = static_cast<float>((a * ((a + 1.0) + (a - 1.0) * cosW0 - twoSqrtAAlpha)) / norm);
			a1 = static_cast<float>((2.0 * ((a - 1.0) - (a + 1.0) * cosW0)) / norm);
			a2 = static_cast<float>(((a + 1.0) - (a - 1.0) * cosW0 - twoSqrtAAlpha) / norm);
			bypass = false;
		}

		void SetLowPass(double freq, double sampleRate, double q = 0.7071) noexcept
		{
			if (sampleRate <= 0.0 || freq <= 0.0 || freq >= sampleRate * 0.49)
			{
				SetBypass();
				return;
			}
			const double w0 = 2.0 * kPi * freq / sampleRate;
			const double cosW0 = std::cos(w0);
			const double alpha = std::sin(w0) / (2.0 * (std::max)(0.1, q));
			const double norm = 1.0 + alpha;
			b0 = static_cast<float>(((1.0 - cosW0) * 0.5) / norm);
			b1 = static_cast<float>((1.0 - cosW0) / norm);
			b2 = static_cast<float>(((1.0 - cosW0) * 0.5) / norm);
			a1 = static_cast<float>((-2.0 * cosW0) / norm);
			a2 = static_cast<float>((1.0 - alpha) / norm);
			bypass = false;
		}

		void SetHighPass(double freq, double sampleRate, double q = 0.7071) noexcept
		{
			if (sampleRate <= 0.0 || freq <= 0.0 || freq >= sampleRate * 0.49)
			{
				SetBypass();
				return;
			}
			const double w0 = 2.0 * kPi * freq / sampleRate;
			const double cosW0 = std::cos(w0);
			const double alpha = std::sin(w0) / (2.0 * (std::max)(0.1, q));
			const double norm = 1.0 + alpha;
			b0 = static_cast<float>(((1.0 + cosW0) * 0.5) / norm);
			b1 = static_cast<float>(-(1.0 + cosW0) / norm);
			b2 = static_cast<float>(((1.0 + cosW0) * 0.5) / norm);
			a1 = static_cast<float>((-2.0 * cosW0) / norm);
			a2 = static_cast<float>((1.0 - alpha) / norm);
			bypass = false;
		}

		inline void Process(float& l, float& r) noexcept
		{
			if (bypass) return;
			const float yL = b0 * l + z1L;
			z1L = FlushDenormal(b1 * l - a1 * yL + z2L);
			z2L = FlushDenormal(b2 * l - a2 * yL);
			l = yL;

			const float yR = b0 * r + z1R;
			z1R = FlushDenormal(b1 * r - a1 * yR + z2R);
			z2R = FlushDenormal(b2 * r - a2 * yR);
			r = yR;
		}
	};

	// Phase-flat 2nd-order allpass filter for comb-free stereo decorrelation
	struct MonoBiquadAllpass
	{
		float b0{1.0f}, b1{0.0f}, b2{0.0f}, a1{0.0f}, a2{0.0f};
		float z1{0.0f}, z2{0.0f};
		bool bypass{true};

		void Reset() noexcept { z1 = z2 = 0.0f; }

		void SetBypass() noexcept
		{
			b0 = 1.0f; b1 = b2 = a1 = a2 = 0.0f;
			bypass = true;
		}

		void SetAllpass(double freq, double sampleRate, double q) noexcept
		{
			if (sampleRate <= 0.0 || freq <= 0.0 || freq >= sampleRate * 0.49)
			{
				SetBypass();
				return;
			}
			const double w0 = 2.0 * kPi * freq / sampleRate;
			const double cosW0 = std::cos(w0);
			const double alpha = std::sin(w0) / (2.0 * (std::max)(0.1, q));
			const double norm = 1.0 + alpha;
			b0 = static_cast<float>((1.0 - alpha) / norm);
			b1 = static_cast<float>((-2.0 * cosW0) / norm);
			b2 = 1.0f;
			a1 = b1;
			a2 = b0;
			bypass = false;
		}

		inline float Process(float x) noexcept
		{
			if (bypass) return x;
			const float y = b0 * x + z1;
			z1 = FlushDenormal(b1 * x - a1 * y + z2);
			z2 = FlushDenormal(b2 * x - a2 * y);
			return y;
		}
	};

	struct EffectPresetParams
	{
		const char* id;
		const char* name;
		const char* category;
		const char* description;

		float bassShelfFreq{100.0f}, bassShelfDb{0.0f};
		float trebleShelfFreq{8000.0f}, trebleShelfDb{0.0f};
		std::array<float, 10> eq10Db{}; // 31.25, 62.5, 125, 250, 500, 1k, 2k, 4k, 8k, 16k
		float presenceFreq{3200.0f}, presenceQ{0.9f}, presenceDb{0.0f};
		float stereoWidth{1.0f};        // >1.0 widens above 160Hz
		float decorrelateMix{0.0f};     // 0.0..1.0 phase-flat allpass decorrelation

		bool reverbEnabled{false};
		float dryDb{0.0f};
		float erDb{-80.0f};
		float wetDb{-80.0f};
		float preDelayMs{20.0f};
		float roomSize{0.7f};           // 0.25 .. 1.0
		float decaySeconds{1.5f};       // 0.3 .. 3.5
		float hfDamping{0.35f};         // 0.0 .. 1.0
		float erCrossfeed{0.25f};       // 0.0 .. 0.6
		float tailCrossfeed{0.20f};     // 0.0 .. 0.6
		float wetWidth{1.15f};          // M/S width on wet reverb
		float sendHpHz{160.0f};         // HPF on reverb send
		float sendLpHz{9000.0f};        // LPF on reverb send
		float tcLowFreq{220.0f}, tcLowGainDb{0.0f}, tcLowQ{0.7f};
		float tcMidFreq{1800.0f}, tcMidGainDb{0.0f}, tcMidQ{0.6f};
		float tcHighFreq{7500.0f}, tcHighGainDb{0.0f}, tcHighQ{0.6f};

		float compThresholdDb{0.0f};    // >= 0 disables RMS compressor
		float compRatio{1.0f};
		float compMakeupDb{0.0f};
		float outputTrimDb{0.0f};
	};

	inline constexpr std::array<EffectPresetParams, 6> kBuiltinPresets = {{
		{
			"off", "原声", "Default", "直通模式，不附加额外均衡或空间混响"
		},
		{
			"live", "演唱会现场", "Scene", "体育馆/巨蛋级演出声场，澎湃低频、通透高音与宽阔侧向空间空气感",
			128.0f, 6.4f, 3500.0f, 5.2f,
			{1.8f, 2.2f, 1.4f, -0.2f, -1.5f, 0.0f, 1.8f, 1.8f, 1.2f, 1.0f},
			3500.0f, 0.7f, 0.0f, 1.02f, 0.0f,
			true, 0.0f, -29.0f, -15.5f, 38.0f, 0.86f, 1.9f, 0.30f, 0.18f, 0.22f, 1.65f, 180.0f, 11000.0f,
			240.0f, -2.0f, 0.7f, 1800.0f, -0.5f, 0.6f, 8000.0f, 1.0f, 0.6f,
			0.0f, 1.0f, 0.0f, -0.8f
		},
		{
			"livehouse", "LiveHouse现场", "Scene", "近场俱乐部热烈氛围，紧致墙面早期反射与清澈干脆的中小型空间包围感",
			120.0f, 0.4f, 9500.0f, 0.2f,
			{0.2f, -0.1f, -0.2f, 0.3f, -0.4f, -0.2f, 0.0f, 0.2f, 0.0f, 0.1f},
			3400.0f, 0.9f, 0.6f, 1.03f, 0.0f,
			true, 0.0f, -19.5f, -13.5f, 26.0f, 0.54f, 0.90f, 0.34f, 0.32f, 0.24f, 1.05f, 260.0f, 10500.0f,
			220.0f, -2.5f, 0.7f, 1600.0f, -0.5f, 0.6f, 7500.0f, -1.5f, 0.6f,
			0.0f, 1.0f, 0.0f, -0.2f
		},
		{
			"bass", "极重低音", "EQ", "强力下潜低频与弹性低音冲击，保持中高频原汁清晰与柔和限幅",
			160.0f, 8.0f, 8000.0f, 0.0f,
			{0.6f, 0.6f, 0.8f, 1.6f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
			3200.0f, 0.9f, 0.0f, 1.00f, 0.0f,
			false, 0.0f, -80.0f, -80.0f, 0.0f, 0.5f, 1.0f, 0.3f, 0.0f, 0.0f, 1.0f, 160.0f, 9000.0f,
			200.0f, 0.0f, 0.7f, 2000.0f, 0.0f, 0.5f, 8000.0f, 0.0f, 0.5f,
			0.0f, 1.0f, 0.0f, -0.2f
		},
		{
			"vocal", "清澈人声", "EQ", "保留底盘厚度同时提升人声临场透亮度，配合轻柔电平平衡",
			100.0f, 0.6f, 6500.0f, 2.8f,
			{0.4f, 0.4f, 0.4f, 0.4f, 0.5f, 2.6f, 4.8f, 4.4f, 2.8f, 0.5f},
			3600.0f, 0.75f, 1.2f, 1.04f, 0.0f,
			false, 0.0f, -80.0f, -80.0f, 0.0f, 0.5f, 0.8f, 0.4f, 0.0f, 0.0f, 1.0f, 200.0f, 8000.0f,
			200.0f, 0.0f, 0.7f, 2000.0f, 0.0f, 0.5f, 8000.0f, 0.0f, 0.5f,
			-22.0f, 1.45f, 3.8f, 0.0f
		},
		{
			"concert_hall", "音乐厅", "Scene", "音乐厅自然厅堂残响，宽阔立体声延展与柔润高频空气衰减",
			120.0f, 0.8f, 7000.0f, 1.0f,
			{0.2f, 0.4f, 1.0f, 1.0f, 1.3f, 1.3f, 1.3f, 1.8f, 1.0f, 0.8f},
			3200.0f, 0.8f, 0.4f, 1.12f, 0.0f,
			true, 0.0f, -26.5f, -17.5f, 45.0f, 0.92f, 2.15f, 0.62f, 0.06f, 0.04f, 1.35f, 180.0f, 6500.0f,
			200.0f, -4.0f, 0.7f, 1600.0f, 0.0f, 0.6f, 5500.0f, -6.5f, 0.6f,
			0.0f, 1.0f, 0.0f, 0.0f
		}
	}};

	inline uint32_t FindPresetIndex(std::string_view id) noexcept
	{
		if (id == "flat") return 0;
		for (uint32_t i = 0; i < static_cast<uint32_t>(kBuiltinPresets.size()); ++i)
		{
			if (id == kBuiltinPresets[i].id) return i;
		}
		return 0;
	}

	struct DspChain
	{
		static constexpr std::array<double, 10> kEqFreqs = {
			31.25, 62.5, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0
		};
		static constexpr std::array<size_t, 8> kFdnBase48000 = {
			1231, 1483, 1747, 2029, 2341, 2683, 3049, 3461
		};
		static constexpr size_t kModHeadroom = 16;

		uint32_t sampleRate{48000};
		uint32_t presetIndex{0};
		bool isBypass{true};

		StereoBiquad lowShelf;
		StereoBiquad highShelf;
		std::array<StereoBiquad, 10> eq10;
		StereoBiquad presence;
		StereoBiquad crossoverLp;
		MonoBiquadAllpass apDecL1, apDecL2, apDecR1, apDecR2;

		float stereoWidth{1.0f};
		float decorrelateMix{0.0f};

		bool reverbEnabled{false};
		float dryGain{1.0f};
		float erGain{0.0f};
		float wetGain{0.0f};
		float erCrossfeed{0.25f};
		float tailCrossfeed{0.20f};
		float wetWidth{1.15f};

		StereoBiquad sendHp, sendLp, tcLow, tcMid, tcHigh;

		std::vector<float> preDelayL, preDelayR;
		size_t preDelayIdx{0};
		size_t preDelaySamples{1};

		std::vector<float> erLineL, erLineR;
		size_t erIdx{0};
		std::array<size_t, 8> erTapsL{};
		std::array<size_t, 8> erTapsR{};

		std::array<std::vector<float>, 8> fdnBuf;
		std::array<size_t, 8> fdnWrite{};
		std::array<float, 8> fdnDelay{};
		std::array<float, 8> fdnGain{};
		std::array<float, 8> fdnLp{};
		std::array<double, 8> lfoPhase{};
		std::array<double, 8> lfoInc{};
		float fdnDamp{0.15f};
		float fdnOutNorm{0.25f};

		bool compEnabled{false};
		float compThreshLin{1.0f};
		float compSlope{0.0f};
		float compMakeup{1.0f};
		float compAttCoeff{0.01f};
		float compRelCoeff{0.001f};
		float compEnvSq{0.0f};
		float limAttCoeff{0.1f};
		float limRelCoeff{0.001f};
		float limEnv{0.0f};
		float outputTrim{1.0f};

		void ResetState() noexcept
		{
			lowShelf.Reset();
			highShelf.Reset();
			for (auto& b : eq10) b.Reset();
			presence.Reset();
			crossoverLp.Reset();
			apDecL1.Reset();
			apDecL2.Reset();
			apDecR1.Reset();
			apDecR2.Reset();
			sendHp.Reset();
			sendLp.Reset();
			tcLow.Reset();
			tcMid.Reset();
			tcHigh.Reset();
			std::fill(preDelayL.begin(), preDelayL.end(), 0.0f);
			std::fill(preDelayR.begin(), preDelayR.end(), 0.0f);
			preDelayIdx = 0;
			std::fill(erLineL.begin(), erLineL.end(), 0.0f);
			std::fill(erLineR.begin(), erLineR.end(), 0.0f);
			erIdx = 0;
			for (size_t i = 0; i < 8; ++i)
			{
				std::fill(fdnBuf[i].begin(), fdnBuf[i].end(), 0.0f);
				fdnWrite[i] = 0;
				fdnLp[i] = 0.0f;
			}
			compEnvSq = 0.0f;
			limEnv = 0.0f;
		}

		void Configure(uint32_t sr, uint32_t idx)
		{
			sampleRate = sr > 0 ? sr : 48000;
			presetIndex = idx < kBuiltinPresets.size() ? idx : 0;
			const auto& p = kBuiltinPresets[presetIndex];
			isBypass = (presetIndex == 0);

			ResetState();

			if (isBypass)
			{
				lowShelf.SetBypass();
				highShelf.SetBypass();
				for (auto& b : eq10) b.SetBypass();
				presence.SetBypass();
				crossoverLp.SetBypass();
				apDecL1.SetBypass();
				apDecL2.SetBypass();
				apDecR1.SetBypass();
				apDecR2.SetBypass();
				stereoWidth = 1.0f;
				decorrelateMix = 0.0f;
				reverbEnabled = false;
				compEnabled = false;
				dryGain = 1.0f;
				erGain = 0.0f;
				wetGain = 0.0f;
				outputTrim = 1.0f;
				return;
			}

			lowShelf.SetLowShelf(p.bassShelfFreq, sampleRate, 0.707, p.bassShelfDb);
			highShelf.SetHighShelf(p.trebleShelfFreq, sampleRate, 0.707, p.trebleShelfDb);
			for (size_t i = 0; i < 10; ++i)
				eq10[i].SetPeaking(kEqFreqs[i], sampleRate, 1.414, p.eq10Db[i]);
			presence.SetPeaking(p.presenceFreq, sampleRate, p.presenceQ, p.presenceDb);
			crossoverLp.SetLowPass(160.0, sampleRate, 0.7071);

			stereoWidth = p.stereoWidth;
			decorrelateMix = p.decorrelateMix;
			if (decorrelateMix > 0.001f)
			{
				apDecL1.SetAllpass(410.0, sampleRate, 0.8);
				apDecL2.SetAllpass(1950.0, sampleRate, 0.8);
				apDecR1.SetAllpass(730.0, sampleRate, 0.8);
				apDecR2.SetAllpass(3400.0, sampleRate, 0.8);
			}
			else
			{
				apDecL1.SetBypass();
				apDecL2.SetBypass();
				apDecR1.SetBypass();
				apDecR2.SetBypass();
			}

			reverbEnabled = p.reverbEnabled;
			dryGain = DbToLinear(p.dryDb);
			erGain = DbToLinear(p.erDb);
			wetGain = DbToLinear(p.wetDb);
			erCrossfeed = p.erCrossfeed;
			tailCrossfeed = p.tailCrossfeed;
			wetWidth = p.wetWidth;

			if (reverbEnabled)
			{
				sendHp.SetHighPass(p.sendHpHz, sampleRate, 0.7071);
				sendLp.SetLowPass(p.sendLpHz, sampleRate, 0.7071);
				tcLow.SetPeaking(p.tcLowFreq, sampleRate, p.tcLowQ, p.tcLowGainDb);
				tcMid.SetPeaking(p.tcMidFreq, sampleRate, p.tcMidQ, p.tcMidGainDb);
				tcHigh.SetHighShelf(p.tcHighFreq, sampleRate, p.tcHighQ, p.tcHighGainDb);

				preDelaySamples = (std::max<size_t>)(1, static_cast<size_t>(p.preDelayMs * 0.001f * sampleRate));
				preDelayL.assign(preDelaySamples + 16, 0.0f);
				preDelayR.assign(preDelaySamples + 16, 0.0f);
				preDelayIdx = 0;

				const size_t erCap = static_cast<size_t>(sampleRate * 0.14) + 16;
				erLineL.assign(erCap, 0.0f);
				erLineR.assign(erCap, 0.0f);
				erIdx = 0;

				static constexpr std::array<float, 8> kErMsL = {6.7f, 11.3f, 17.9f, 25.1f, 34.7f, 46.3f, 59.1f, 73.3f};
				static constexpr std::array<float, 8> kErMsR = {7.9f, 12.7f, 19.3f, 27.1f, 36.7f, 48.7f, 61.9f, 76.1f};
				const float rScale = std::clamp(p.roomSize, 0.35f, 1.15f);
				for (size_t i = 0; i < 8; ++i)
				{
					erTapsL[i] = (std::min)(erCap - 1, (std::max<size_t>)(1, static_cast<size_t>(kErMsL[i] * rScale * 0.001f * sampleRate)));
					erTapsR[i] = (std::min)(erCap - 1, (std::max<size_t>)(1, static_cast<size_t>(kErMsR[i] * rScale * 0.001f * sampleRate)));
				}

				const double srScale = static_cast<double>(sampleRate) / 48000.0;
				const float roomMul = 0.55f + 0.55f * std::clamp(p.roomSize, 0.2f, 1.0f);
				static constexpr std::array<double, 8> kLfoHz = {0.31, 0.43, 0.53, 0.67, 0.79, 0.91, 1.03, 1.17};
				double meanG = 0.0;
				for (size_t i = 0; i < 8; ++i)
				{
					const size_t baseLen = (std::max<size_t>)(128, static_cast<size_t>(kFdnBase48000[i] * srScale * roomMul));
					fdnDelay[i] = static_cast<float>(baseLen);
					fdnBuf[i].assign(baseLen + kModHeadroom + 8, 0.0f);
					fdnWrite[i] = 0;
					fdnLp[i] = 0.0f;
					const double delaySec = static_cast<double>(baseLen) / static_cast<double>(sampleRate);
					const float g = static_cast<float>(std::clamp(std::pow(10.0, (-3.0 * delaySec) / (std::max)(0.25f, p.decaySeconds)), 0.35, 0.97));
					fdnGain[i] = g;
					meanG += g;
					lfoPhase[i] = i * (2.0 * kPi / 8.0);
					lfoInc[i] = 2.0 * kPi * kLfoHz[i] / static_cast<double>(sampleRate);
				}
				meanG /= 8.0;
				const double dampCutHz = 14000.0 * std::pow(0.18, std::clamp(p.hfDamping, 0.0f, 1.0f));
				fdnDamp = static_cast<float>(std::exp(-2.0 * kPi * dampCutHz / static_cast<double>(sampleRate)));
				fdnOutNorm = static_cast<float>(std::sqrt((std::max)(0.05, 2.0 * (1.0 - meanG * meanG))));
			}

			compEnabled = (p.compRatio > 1.01f && p.compThresholdDb < -0.5f);
			if (compEnabled)
			{
				compThreshLin = DbToLinear(p.compThresholdDb);
				compSlope = 1.0f - (1.0f / p.compRatio);
				compMakeup = DbToLinear(p.compMakeupDb);
				compAttCoeff = 1.0f - std::exp(-1.0f / (0.012f * sampleRate));
				compRelCoeff = 1.0f - std::exp(-1.0f / (0.140f * sampleRate));
			}
			limAttCoeff = 1.0f - std::exp(-1.0f / (0.0003f * sampleRate));
			limRelCoeff = 1.0f - std::exp(-1.0f / (0.055f * sampleRate));
			outputTrim = DbToLinear(p.outputTrimDb);
		}

		inline float ReadFdnModulated(size_t ch, float modSamples) const noexcept
		{
			const auto& buf = fdnBuf[ch];
			const size_t cap = buf.size();
			float readPos = static_cast<float>(fdnWrite[ch]) - (fdnDelay[ch] + modSamples);
			while (readPos < 0.0f) readPos += static_cast<float>(cap);
			const size_t i0 = static_cast<size_t>(readPos) % cap;
			const size_t i1 = (i0 + 1) % cap;
			const float frac = readPos - std::floor(readPos);
			return buf[i0] + (buf[i1] - buf[i0]) * frac;
		}

		static inline float SoftLimit(float x) noexcept
		{
			constexpr float kThresh = 0.93f;
			constexpr float kCeiling = 0.975f;
			const float ax = std::fabs(x);
			if (ax <= kThresh) return x;
			const float excess = (ax - kThresh) / (kCeiling - kThresh);
			const float compressed = kThresh + (kCeiling - kThresh) * std::tanh(excess);
			return x >= 0.0f ? compressed : -compressed;
		}

		inline void ProcessSample(float inL, float inR, float& outL, float& outR) noexcept
		{
			if (isBypass)
			{
				outL = inL;
				outR = inR;
				return;
			}

			float l = inL;
			float r = inR;

			lowShelf.Process(l, r);
			highShelf.Process(l, r);
			for (size_t i = 0; i < 10; ++i) eq10[i].Process(l, r);
			presence.Process(l, r);

			if (std::fabs(stereoWidth - 1.0f) > 0.005f || decorrelateMix > 0.001f)
			{
				float lowL = l, lowR = r;
				crossoverLp.Process(lowL, lowR);
				float hiL = l - lowL;
				float hiR = r - lowR;

				if (decorrelateMix > 0.001f)
				{
					const float apL = apDecL2.Process(apDecL1.Process(hiL));
					const float apR = apDecR2.Process(apDecR1.Process(hiR));
					hiL = hiL + (apL - hiL) * decorrelateMix;
					hiR = hiR + (apR - hiR) * decorrelateMix;
				}

				const float mid = 0.5f * (hiL + hiR);
				const float side = 0.5f * (hiL - hiR) * stereoWidth;
				l = lowL + (mid + side);
				r = lowR + (mid - side);
			}

			if (reverbEnabled)
			{
				const float dryL = l;
				const float dryR = r;
				float sendL = dryL, sendR = dryR;
				sendHp.Process(sendL, sendR);
				sendLp.Process(sendL, sendR);

				float pdL = sendL, pdR = sendR;
				if (!preDelayL.empty())
				{
					const size_t readIdx = (preDelayIdx + preDelayL.size() - preDelaySamples) % preDelayL.size();
					pdL = preDelayL[readIdx];
					pdR = preDelayR[readIdx];
					preDelayL[preDelayIdx] = sendL;
					preDelayR[preDelayIdx] = sendR;
					if (++preDelayIdx >= preDelayL.size()) preDelayIdx = 0;
				}

				float erL = 0.0f, erR = 0.0f;
				if (!erLineL.empty())
				{
					erLineL[erIdx] = pdL;
					erLineR[erIdx] = pdR;
					static constexpr std::array<float, 8> kErW = {
						0.38f, -0.37f, 0.36f, 0.38f, -0.35f, 0.34f, -0.32f, 0.32f
					};
					float selfL = 0.0f, selfR = 0.0f;
					for (size_t i = 0; i < 8; ++i)
					{
						const size_t rIdxL = (erIdx + erLineL.size() - erTapsL[i]) % erLineL.size();
						const size_t rIdxR = (erIdx + erLineR.size() - erTapsR[i]) % erLineR.size();
						selfL += erLineL[rIdxL] * kErW[i];
						selfR += erLineR[rIdxR] * kErW[i];
					}
					if (++erIdx >= erLineL.size()) erIdx = 0;
					const float c = erCrossfeed;
					erL = selfL * (1.0f - c) + selfR * c;
					erR = selfR * (1.0f - c) + selfL * c;
				}

				std::array<float, 8> x{};
				for (size_t i = 0; i < 8; ++i)
				{
					lfoPhase[i] += lfoInc[i];
					if (lfoPhase[i] >= 2.0 * kPi) lfoPhase[i] -= 2.0 * kPi;
					const float mod = 3.5f * static_cast<float>(std::sin(lfoPhase[i]));
					const float raw = ReadFdnModulated(i, mod);
					fdnLp[i] = FlushDenormal(raw * (1.0f - fdnDamp) + fdnLp[i] * fdnDamp);
					x[i] = fdnLp[i] * fdnGain[i];
				}

				for (int step = 1; step < 8; step <<= 1)
				{
					for (int i = 0; i < 8; i += (step << 1))
					{
						for (int j = 0; j < step; ++j)
						{
							const float u = x[i + j];
							const float v = x[i + j + step];
							x[i + j] = u + v;
							x[i + j + step] = u - v;
						}
					}
				}
				constexpr float kInvSqrt8 = 0.35355339f;
				const std::array<float, 8> tankIn = {pdL, pdR, pdL, pdR, pdL, pdR, pdL, pdR};
				for (size_t i = 0; i < 8; ++i)
				{
					fdnBuf[i][fdnWrite[i]] = FlushDenormal(x[i] * kInvSqrt8 + tankIn[i]);
					if (++fdnWrite[i] >= fdnBuf[i].size()) fdnWrite[i] = 0;
				}

				float wetL = (x[0] + x[2] + x[4] + x[6]) * kInvSqrt8 * fdnOutNorm;
				float wetR = (x[1] + x[3] + x[5] + x[7]) * kInvSqrt8 * fdnOutNorm;
				tcLow.Process(wetL, wetR);
				tcMid.Process(wetL, wetR);
				tcHigh.Process(wetL, wetR);

				const float tc = tailCrossfeed;
				const float cL = wetL * (1.0f - tc) + wetR * tc;
				const float cR = wetR * (1.0f - tc) + wetL * tc;
				const float wetM = 0.5f * (cL + cR);
				const float wetS = 0.5f * (cL - cR) * wetWidth;
				wetL = wetM + wetS;
				wetR = wetM - wetS;

				l = dryL * dryGain + erL * erGain + wetL * wetGain;
				r = dryR * dryGain + erR * erGain + wetR * wetGain;
			}

			if (compEnabled)
			{
				const float pSq = 0.5f * (l * l + r * r);
				const float coeff = (pSq > compEnvSq) ? compAttCoeff : compRelCoeff;
				compEnvSq += coeff * (pSq - compEnvSq);
				const float rms = std::sqrt((std::max)(1e-12f, compEnvSq));
				float gain = compMakeup;
				if (rms > compThreshLin)
					gain *= std::pow(rms / compThreshLin, -compSlope);
				l *= gain;
				r *= gain;
			}

			l *= outputTrim;
			r *= outputTrim;
			const float pk = (std::max)(std::fabs(l), std::fabs(r));
			const float lc = (pk > limEnv) ? limAttCoeff : limRelCoeff;
			limEnv += lc * (pk - limEnv);
			constexpr float kLimThresh = 0.90f;
			if (limEnv > kLimThresh)
			{
				const float gr = kLimThresh / limEnv;
				l *= gr;
				r *= gr;
			}

			outL = SoftLimit(l);
			outR = SoftLimit(r);
		}
	};

	class DspProcessor
	{
	public:
		void Init(uint32_t sampleRate, uint32_t initialPreset = 0)
		{
			sampleRate_ = sampleRate > 0 ? sampleRate : 48000;
			currentSlot_ = 0;
			const uint32_t safePreset = initialPreset < kBuiltinPresets.size() ? initialPreset : 0;
			targetPreset_.store(safePreset, std::memory_order_release);
			activePreset_ = safePreset;
			chains_[0].Configure(sampleRate_, safePreset);
			chains_[1].Configure(sampleRate_, 0);
			crossfadeTotal_ = (std::max<uint32_t>)(1, (sampleRate_ * 35u) / 1000u);
			crossfadeRemaining_ = 0;
			seenResetEpoch_ = resetEpoch_.load(std::memory_order_acquire);
		}

		void RequestPreset(uint32_t presetIdx) noexcept
		{
			const uint32_t safe = presetIdx < kBuiltinPresets.size() ? presetIdx : 0;
			targetPreset_.store(safe, std::memory_order_release);
		}

		void RequestPresetById(std::string_view id) noexcept
		{
			RequestPreset(FindPresetIndex(id));
		}

		void RequestReset() noexcept
		{
			resetEpoch_.fetch_add(1, std::memory_order_release);
		}

		uint32_t ActivePresetIndex() const noexcept
		{
			return targetPreset_.load(std::memory_order_acquire);
		}

		void ProcessStereo(const float* inInterleaved, float* outInterleaved, size_t frameCount)
		{
			const uint64_t resetReq = resetEpoch_.load(std::memory_order_acquire);
			if (resetReq != seenResetEpoch_)
			{
				chains_[0].ResetState();
				chains_[1].ResetState();
				crossfadeRemaining_ = 0;
				seenResetEpoch_ = resetReq;
			}

			const uint32_t desired = targetPreset_.load(std::memory_order_acquire);
			if (desired != activePreset_)
			{
				const uint32_t nextSlot = 1u - currentSlot_;
				chains_[nextSlot].Configure(sampleRate_, desired);
				currentSlot_ = nextSlot;
				activePreset_ = desired;
				crossfadeRemaining_ = crossfadeTotal_;
			}

			auto& active = chains_[currentSlot_];
			auto& prev = chains_[1u - currentSlot_];

			if (crossfadeRemaining_ == 0 && active.isBypass)
			{
				if (inInterleaved && outInterleaved && inInterleaved != outInterleaved)
					std::memcpy(outInterleaved, inInterleaved, frameCount * 2 * sizeof(float));
				return;
			}

			for (size_t i = 0; i < frameCount; ++i)
			{
				const float inL = inInterleaved ? inInterleaved[i * 2] : 0.0f;
				const float inR = inInterleaved ? inInterleaved[i * 2 + 1] : 0.0f;
				float aL = 0.0f, aR = 0.0f;
				active.ProcessSample(inL, inR, aL, aR);
				if (crossfadeRemaining_ > 0)
				{
					float pL = 0.0f, pR = 0.0f;
					prev.ProcessSample(inL, inR, pL, pR);
					const float alpha = 1.0f - (static_cast<float>(crossfadeRemaining_) / static_cast<float>(crossfadeTotal_));
					aL = pL + (aL - pL) * alpha;
					aR = pR + (aR - pR) * alpha;
					--crossfadeRemaining_;
				}
				outInterleaved[i * 2] = aL;
				outInterleaved[i * 2 + 1] = aR;
			}
		}

	private:
		uint32_t sampleRate_{48000};
		std::array<DspChain, 2> chains_;
		uint32_t currentSlot_{0};
		uint32_t activePreset_{0};
		std::atomic<uint32_t> targetPreset_{0};
		std::atomic<uint64_t> resetEpoch_{0};
		uint64_t seenResetEpoch_{0};
		uint32_t crossfadeTotal_{1680};
		uint32_t crossfadeRemaining_{0};
	};

	struct DspEffectNode
	{
		ma_node_base base{};
		DspProcessor* processor{nullptr};
	};

	namespace detail
	{
		inline void DspNodeOnProcess(ma_node* pNode, const float** ppFramesIn, ma_uint32* pFrameCountIn,
			float** ppFramesOut, ma_uint32* pFrameCountOut)
		{
			auto* node = reinterpret_cast<DspEffectNode*>(pNode);
			const ma_uint32 frames = pFrameCountOut ? *pFrameCountOut : 0;
			if (pFrameCountIn) *pFrameCountIn = frames;
			if (!ppFramesOut || !ppFramesOut[0] || frames == 0) return;

			const float* in = (ppFramesIn && ppFramesIn[0]) ? ppFramesIn[0] : nullptr;
			if (node && node->processor)
				node->processor->ProcessStereo(in, ppFramesOut[0], frames);
			else if (in)
				std::memcpy(ppFramesOut[0], in, static_cast<size_t>(frames) * 2 * sizeof(float));
			else
				std::memset(ppFramesOut[0], 0, static_cast<size_t>(frames) * 2 * sizeof(float));
		}

		inline ma_node_vtable g_dspNodeVtable = {
			DspNodeOnProcess,
			nullptr,
			1,
			1,
			MA_NODE_FLAG_CONTINUOUS_PROCESSING | MA_NODE_FLAG_ALLOW_NULL_INPUT
		};
	} // namespace detail

	inline ma_result InitDspEffectNode(ma_node_graph* graph, DspEffectNode& node, DspProcessor& processor, uint32_t sampleRate, uint32_t initialPreset)
	{
		processor.Init(sampleRate, initialPreset);
		node.processor = &processor;
		const ma_uint32 inCh[1] = {2};
		const ma_uint32 outCh[1] = {2};
		ma_node_config cfg = ma_node_config_init();
		cfg.vtable = &detail::g_dspNodeVtable;
		cfg.pInputChannels = inCh;
		cfg.pOutputChannels = outCh;
		return ma_node_init(graph, &cfg, nullptr, &node.base);
	}
} // namespace GakuAudio
