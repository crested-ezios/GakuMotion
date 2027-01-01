// SPDX-License-Identifier: MIT
#pragma once

#include "GakuStageCapture.h"
#include "GkCaptureAudio.hpp"
#include "GkWebPanelBridge.hpp"
#include <chrono>
#include <cstring>
#include <future>
#include <mutex>

namespace GakuMotion::webpanel
{
	// Resolve per call. No service pointers or Unity objects cross ticks.
	// Core's mutex is never held across a Stage call.
	class StageCaptureClient
	{
		using Legacy = GakuStageCaptureServiceV1;
		using Frames = GakuStageCaptureServiceV2;
		using State = GakuStageCaptureStateV1;
		using Time = std::chrono::steady_clock;
		using Info = Core::OfflineCaptureInfo;
		using BakeAudio = std::string (*)(const Info&, const std::string&, const std::string&);
		struct Service
		{
			Legacy legacy{};
			Frames frames{};
			GakuStatus Command(const char* op, uint64_t id, const std::string& options,
				State& state, uint64_t length = 0, const char* wav = nullptr) const
			{
				return frames.command ? frames.command(op, id, options.c_str(), length, wav, &state)
					: legacy.command(op, id, options.c_str(), &state);
			}
			GakuStatus Update(uint64_t id, bool playing, uint64_t frame, uint64_t unityFrame,
				void* target, uint32_t& action) const
			{
				return frames.update ? frames.update(id, playing, frame, unityFrame, target, &action)
					: legacy.update(id, playing, &action);
			}
		};

		bool (*resolve_)(Legacy&);
		bool (*resolveFrames_)(Frames&);
		BakeAudio bake_;
		std::mutex mutex_;
		uint64_t ticket_{}, nextFrame_{};
		int previousRender_{-1};
		bool reserved_{}, whole_{}, photo_{}, clean_{}, offline_{}, range_{}, playing_{}, stopping_{}, draining_{};
		Time::time_point lastContact_{}, simulationStart_{};
		std::string notice_, pendingOptions_, wav_;
		Info info_{};
		capture::MixFile mix_;
		std::future<std::string> preparing_;

		bool Resolve(Service& api, bool frames) const
		{
			if (frames) {
				auto& f = api.frames;
				return resolveFrames_ && resolveFrames_(f) && f.abiVersion == GAKU_STAGE_CAPTURE_VERSION_V2 &&
					f.structSize >= sizeof(f) && f.command && f.update;
			}
			auto& l = api.legacy;
			return resolve_(l) && l.abiVersion == GAKU_STAGE_CAPTURE_VERSION &&
				l.structSize >= sizeof(l) && l.command && l.update;
		}

		static bool Options(const jsonlite::Value& params, bool whole, bool clean, bool offline, std::string& result)
		{
			result = "{\"op\":\"start\",\"whole\":" + JBool(whole);
			if (clean) result += ",\"clean\":true,\"offline\":" + JBool(offline);
			for (const auto key : {"size", "encoder", "format", "audioCodec", "rateControl"})
			{
				const auto* v = params.Find(key);
				if (!v) continue;
				if (!v->IsString() || v->stringValue.size() > 32) return false;
				result += "," + JString(key) + ":" + JString(v->stringValue);
			}
			for (const auto key : {"fps", "width", "height", "audioKbps", "bitrateMbps", "peakMbps", "customCq"})
			{
				const auto* v = params.Find(key);
				if (!v) continue;
				if (!v->IsNumber() || !std::isfinite(v->numberValue) || v->numberValue < 0 ||
					v->numberValue > 4096 || std::floor(v->numberValue) != v->numberValue) return false;
				result += "," + JString(key) + ":" + JNum(v->numberValue);
			}
			if (offline && !params.Find("fps")) result += ",\"fps\":60";
			result += ",\"audio\":" + JBool(params.BoolPath("audio", true)) + "}";
			return true;
		}

		void Release(Core& core)
		{
			if (preparing_.valid()) { preparing_.wait(); preparing_ = {}; }
			if (reserved_) core.ReleaseCapture();
			reserved_ = false;
			mix_.Clear();
			info_ = {};
			wav_.clear();
			pendingOptions_.clear();
			ticket_ = nextFrame_ = 0;
			previousRender_ = -1;
			playing_ = whole_ = photo_ = stopping_ = draining_ = offline_ = range_ = clean_ = false;
		}

		CmdResult View(Core& core, const State& state, bool available)
		{
			const bool pending = preparing_.valid();
			const bool own = pending || (ticket_ && state.ticket == ticket_);
			const bool busy = state.busy || pending || ticket_;
			Service ext;
			const bool supported = available && Resolve(ext, true);
			double duration = 0;
			bool hasAudio = false;
			{
				std::lock_guard lock(core.stateMutex);
				duration = core.player.TimelineDuration();
				hasAudio = core.player.hasResolvedAudio && !core.player.currentMotionDir.empty();
			}
			if (offline_) duration = double(info_.frames) / info_.fps;
			const bool warming = offline_ && playing_ && nextFrame_ < info_.preRollFrames;
			const double remaining = offline_ && playing_ && nextFrame_ >= info_.fps && nextFrame_ < info_.TotalFrames()
				? std::chrono::duration<double>(Time::now() - simulationStart_).count() *
					double(info_.TotalFrames() - nextFrame_) / nextFrame_ : 0.;
			const double elapsed = offline_ ?
				double(nextFrame_ > info_.preRollFrames ? nextFrame_ - info_.preRollFrames : 0) / info_.fps : state.elapsed;
			const std::string phase = (own && (draining_ || stopping_)) ? "finishing" :
				pending ? "preparing" : warming ? "preroll" : (ticket_ && !own && !state.busy) ? "finishing" :
				state.phase[0] ? state.phase : "idle";
			const std::string message = pending ? "正在生成离线音轨" :
				!notice_.empty() && !state.busy ? notice_ : state.message;
			return CmdResult::Ok("{\"available\":" + JBool(available) +
				",\"busy\":" + JBool(busy) + ",\"owned\":" + JBool(own) +
				",\"whole\":" + JBool(own && whole_) + ",\"phase\":" + JString(phase) +
				",\"offline\":" + JBool(own && offline_) + ",\"clean\":" + JBool(own && clean_) +
				",\"canClean\":" + JBool(supported) + ",\"canOffline\":" + JBool(supported) +
				",\"range\":" + JBool(own && range_) +
				",\"eta\":" + JNum(remaining) +
				",\"preRollFrames\":" + std::to_string(info_.preRollFrames) +
				",\"preparedFrames\":" + std::to_string((std::min)(nextFrame_,info_.preRollFrames)) +
				",\"hasAudio\":" + JBool(hasAudio) + ",\"message\":" + JString(message) +
				",\"path\":" + JString(state.path) + ",\"photoPath\":" + JString(state.photoPath) +
				",\"elapsed\":" + JNum(elapsed) + ",\"duration\":" + JNum(duration) +
				",\"canPlay\":" + JBool(available && !busy && core.CanStartCapture()) +
				",\"encoded\":" + std::to_string(state.encoded) + ",\"repeats\":" + std::to_string(state.repeats) + "}");
		}

		void Drain(Core& core, const Service& api)
		{
			core.EndCapturePlayback();
			playing_ = false;
			State state{};
			const auto status = api.Command("status", ticket_, "{}", state);
			if (status == GAKU_E_UNAVAILABLE) return;
			if (status != GAKU_OK || !state.busy || state.ticket != ticket_) Release(core);
			else lastContact_ = Time::now();
		}

		void Stop(Core& core, const Service& api)
		{
			State state{};
			stopping_ = true;
			core.EndCapturePlayback();
			if (api.Command("stop", ticket_, "{}", state) == GAKU_E_UNAVAILABLE) return;
			draining_ = true;
			Drain(core, api);
		}

		GakuStatus Start(Core& core, const Service& api, const std::string& options, State& state)
		{
			const auto status = api.Command(photo_ ? "photo" : range_ ? "startRange" : "start", 0, options, state,
				info_.frames, wav_.empty() ? nullptr : wav_.c_str());
			if (status == GAKU_OK && state.ticket && state.busy) {
				ticket_ = state.ticket;
				lastContact_ = Time::now();
				return GAKU_OK;
			}
			Release(core);
			return status == GAKU_OK ? GAKU_E_INTERNAL : status;
		}

	public:
		explicit StageCaptureClient(bool (*resolve)(Legacy&), bool (*frames)(Frames&) = nullptr,
			BakeAudio bake = nullptr) : resolve_(resolve), resolveFrames_(frames), bake_(bake) {}

		CmdResult Command(Core& core, const jsonlite::Value& params)
		{
			const auto op = params.StringPath("op", "");
			const bool start = op == "start", photo = op == "photo";
			if (!start && !photo && op != "status" && op != "stop" && op != "openMovie" && op != "openPhoto")
				return CmdResult::Err("invalid_params", "未知拍摄操作");
			for (const auto key : {"whole", "clean", "offline", "audio", "range"})
				if (const auto* v = params.Find(key); v && !v->IsBool())
					return CmdResult::Err("invalid_params", "拍摄选项无效");
			const bool offline = start && params.BoolPath("offline", false);
			const bool range = params.BoolPath("range", false);
			const auto *in = params.Find("inPoint"), *out = params.Find("outPoint");
			const auto* generation = params.Find("generation");
			if (range ? (!offline || !in || !out || !in->IsNumber() || !out->IsNumber() ||
				!std::isfinite(in->numberValue) || !std::isfinite(out->numberValue) ||
				in->numberValue < 0 || out->numberValue <= in->numberValue) : (in || out))
				return CmdResult::Err("invalid_params", "请设置有效的离线导出入点和出点");
			const bool whole = start && (offline || params.BoolPath("whole", true));
			const bool clean = offline || ((start || photo) && params.BoolPath("clean", false));
			std::string options = photo ? (clean ? R"({"op":"take","save":true,"clean":true})" :
				R"({"op":"take","save":true})") : "{}";
			if (start && !Options(params, whole, clean, offline, options))
				return CmdResult::Err("invalid_params", "请检查拍摄参数");
			const int fps = params.IntPath("fps", 60);
			if (offline && fps != 60 && fps != 120)
				return CmdResult::Err("invalid_params", "离线导出仅支持 60 或 120 FPS");

			std::lock_guard lock(mutex_);
			if ((start || photo) && (ticket_ || preparing_.valid())) return CmdResult::Err("busy", "已有拍摄任务");
			if (op == "stop" && preparing_.valid()) {
				stopping_ = true;
				return View(core, {}, true);
			}
			Service api{};
			State state{};
			if (!Resolve(api, clean || clean_)) {
				const auto* missing = clean || clean_ ? "净画面和离线导出需要新版 GakuStage，请同时更新两个插件" :
					"未连接拍摄服务，请启用支持拍摄接口的 GakuStage";
				if (op != "status") return CmdResult::Err("unavailable", missing);
				std::snprintf(state.message, sizeof(state.message), "%s", missing);
				return View(core, state, false);
			}
			if (op == "stop" && (!ticket_ || photo_))
				return CmdResult::Err("not_allowed", "没有由 Motion 启动的录像");
			GakuStatus status{};
			if (start || photo)
			{
				if (range) {
					// An older provider must never interpret a selection as a whole song.
					State probe{};
					const auto support = api.Command("rangeSupport", 0, "{}", probe);
					if (support == GAKU_E_UNAVAILABLE) return CmdResult::Err("busy", "Stage 正在更新画面，请稍后重试");
					if (support != GAKU_OK) return CmdResult::Err("unavailable", "区间导出需要更新 GakuStage");
					std::lock_guard scene(core.stateMutex);
					if (generation && (!generation->IsNumber() || generation->numberValue != double(core.loadedMotionGeneration)))
						return CmdResult::Err("stale", "当前曲目已变化，请重新确认区间");
					if (!core.CanStartCapture()) return CmdResult::Err("busy", "请检查角色绑定、场景控制权和播放时钟");
					if (!core.ReserveOfflineCapture(fps, info_, in->numberValue, out->numberValue))
						return CmdResult::Err("invalid_params", "区间超出曲目时长或未包含可导出的画面帧");
				} else if (offline ? !core.ReserveOfflineCapture(fps, info_) : !core.ReserveCapture(whole))
					return CmdResult::Err("busy", whole ? "请载入动作并确认当前场景和播放时钟可用" : "已有拍摄或录制时钟正在使用");
				reserved_ = true;
				photo_ = photo;
				whole_ = whole;
				offline_ = offline;
				range_ = range;
				clean_ = clean;
				notice_.clear();
				try {
					if (range_) {
						options.pop_back();
						options += ",\"preRollFrames\":" + std::to_string(info_.preRollFrames) + "}";
					}
					if (offline && params.BoolPath("audio", true)) {
						if (!info_.hasAudio || !bake_) {
							Release(core);
							return CmdResult::Err("unavailable", "未找到可用的导入音轨，请检查音频或选择静音");
						}
						status = api.Command("status", 0, "{}", state);
						if (status != GAKU_OK || state.busy) {
							Release(core);
							return CmdResult::Err("busy", "Stage 正在拍摄，请等待任务结束");
						}
						std::string root, preset;
						{
							std::lock_guard lock(core.stateMutex);
							root = core.configRoot;
							preset = core.fnActiveAudioEffectId ? core.fnActiveAudioEffectId() : "flat";
						}
						wav_ = mix_.Create(MotionPathFromUtf8(root), Time::now().time_since_epoch().count());
						if (wav_.empty()) {
							Release(core);
							return CmdResult::Err("failed", "无法创建离线音轨临时目录");
						}
						pendingOptions_ = options;
						preparing_ = std::async(std::launch::async, bake_, info_, preset, wav_);
					} else status = Start(core, api, options, state);
				} catch (...) {
					Release(core);
					return CmdResult::Err("failed", "无法准备拍摄任务");
				}
			} else status = api.Command(op.c_str(), ticket_, options, state);
			if (status != GAKU_OK) {
				if (op == "stop" && status == GAKU_E_UNAVAILABLE) stopping_ = true;
				return CmdResult::Err(status == GAKU_E_CONFLICT ? "busy" : "failed",
					state.message[0] ? state.message : "拍摄服务暂忙，请稍后重试");
			}
			if (op == "stop") draining_ = true;
			return View(core, state, true);
		}

		// Loader pumps once before the first actor's LateUpdate. Offer the
		// previous completed render, then permit exactly one simulation step.
		void Tick(Core& core, uint64_t unityFrame = 0, void* (*texture)() = nullptr,
			int (*renderedFrames)() = nullptr)
		{
			std::lock_guard lock(mutex_);
			if (!ticket_ && !preparing_.valid()) return;
			Service api{};
			const bool connected = Resolve(api, clean_);
			if (preparing_.valid()) {
				if (preparing_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
				try { notice_ = preparing_.get(); }
				catch (...) { notice_ = "无法解码导入的音频"; }
				if (!connected || stopping_ || core.CaptureShouldStop() || !notice_.empty()) {
					if (notice_.empty()) notice_ = "已取消离线导出";
					Release(core);
					return;
				}
				State state{};
				if (Start(core, api, pendingOptions_, state) != GAKU_OK) {
					notice_ = state.message[0] ? state.message : "无法开始离线导出，拍摄服务忙";
					return;
				}
			}
			if (!connected || Time::now() - lastContact_ > std::chrono::seconds(15)) {
				notice_ = "与拍摄服务的连接已中断";
				if (connected && !photo_) {
					State state{};
					api.Command("stop", ticket_, "{}", state);
				}
				Release(core);
				return;
			}
			if (draining_) return Drain(core, api);
			if (!photo_ && (stopping_ || core.CaptureShouldStop())) return Stop(core, api);

			const bool submit = offline_ && playing_;
			// Unity's frameCount may keep advancing while rendering is
			// suspended. Never silently re-encode a stale camera texture.
			const int render = offline_ && renderedFrames ? renderedFrames() : -1;
			if (submit && previousRender_ >= 0 && int64_t(render) != int64_t(previousRender_) + 1) {
				notice_ = "游戏渲染不连续，已停止离线导出。请保持游戏正常出画";
				return Stop(core, api);
			}
			previousRender_ = render;
			if (submit && !core.OfflineFrameReady(nextFrame_)) {
				notice_ = "动作帧未完成，已中止离线导出以避免错帧";
				return Stop(core, api);
			}
			auto* rt = clean_ && texture ? texture() : nullptr;
			uint32_t action = 0;
			auto status = api.Update(ticket_, playing_, submit ? nextFrame_ : UINT64_MAX, unityFrame, rt, action);
			if (submit && status == GAKU_OK) {
				const bool last = nextFrame_ + 1 == info_.TotalFrames();
				if (action != (last ? GAKU_STAGE_CAPTURE_FINISHED : GAKU_STAGE_CAPTURE_ACCEPTED) ||
					!core.ConfirmOfflineFrame(nextFrame_)) {
					notice_ = "离线导出帧号不匹配，已停止";
					return Stop(core, api);
				}
				++nextFrame_;
				if (last) {
					draining_ = true;
					return Drain(core, api);
				}
			}
			if (status == GAKU_OK && action == GAKU_STAGE_CAPTURE_PLAY && !playing_ && whole_) {
				if (!core.StartCapturePlayback()) {
					notice_ = "动作或场景已改变，已取消整曲录制";
					return Stop(core, api);
				}
				playing_ = true;
				simulationStart_ = Time::now();
				if (!offline_) status = api.Update(ticket_, 1, UINT64_MAX, unityFrame, rt, action);
			}
			if (status == GAKU_E_UNAVAILABLE) {
				if (submit) {
					notice_ = "离线取帧中断，已停止以避免物理跳帧";
					Stop(core, api);
				}
				return;
			}
			if (status != GAKU_OK) {
				draining_ = true;
				Drain(core, api);
			} else lastContact_ = Time::now();
		}

		bool BlocksCover()
		{
			std::lock_guard lock(mutex_);
			if (ticket_ || preparing_.valid()) return true;
			Service api{};
			State state{};
			return Resolve(api, false) && (api.Command("status", 0, "{}", state) != GAKU_OK || state.busy);
		}

		void Shutdown(Core& core)
		{
			std::lock_guard lock(mutex_);
			Service api{};
			State state{};
			if (ticket_ && !photo_ && Resolve(api, clean_)) api.Command("stop", ticket_, "{}", state);
			Release(core);
		}
	};
}
