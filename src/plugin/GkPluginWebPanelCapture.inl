	bool ResolveScreenshotService(GakuScreenshotServiceV1& out)
	{
		return GakuMotion::host::active && GakuMotion::host::Query(GAKU_SERVICE_SCREENSHOT_CAPTURE, out) == GAKU_OK &&
			out.abiVersion == GAKU_SCREENSHOT_VERSION && out.structSize >= sizeof(out) &&
			out.getCapabilities && out.captureFrameImmediate;
	}


	GakuMotion::webpanel::ScreenshotCapabilitiesView WebPanelGetScreenshotCapabilities()
	{
		GakuMotion::webpanel::ScreenshotCapabilitiesView view;
		GakuScreenshotServiceV1 svc{};
		if (!ResolveScreenshotService(svc))
		{
			view.available = false;
			view.notice = "未检测到 ScreenshotManager 联动服务";
			return view;
		}
		GakuScreenshotCapabilitiesV1 caps{};
		caps.abiVersion = GAKU_SCREENSHOT_VERSION;
		caps.structSize = sizeof(caps);
		if (svc.getCapabilities(svc.context, &caps) != GAKU_OK)
		{
			view.available = false;
			view.notice = "无法读取 ScreenshotManager 状态";
			return view;
		}
		view.available = true;
		view.runtimeReady = caps.runtimeReady != 0;
		view.cameraAvailable = caps.cameraAvailable != 0;
		view.windowWidth = caps.windowWidth;
		view.windowHeight = caps.windowHeight;
		if (!view.runtimeReady) view.notice = "ScreenshotManager 运行时尚未就绪";
		else if (!view.cameraAvailable) view.notice = "当前场景暂无可用摄影机";
		return view;
	}

	GakuMotion::webpanel::ScreenshotCaptureView WebPanelCaptureScreenshot()
	{
		GakuMotion::webpanel::ScreenshotCaptureView out;
		if (!GakuMotion::host::active || !GakuMotion::host::mainThread.enqueue)
		{
			out.error = "宿主主线程调度服务不可用";
			return out;
		}

		struct CaptureJob
		{
			std::mutex mtx;
			std::condition_variable cv;
			bool done{false};
			bool ok{false};
			uint32_t width{0};
			uint32_t height{0};
			uint32_t rowPitch{0};
			std::vector<uint8_t> pixels;
			std::string error;
		};

		auto executeOnMainThread = [](CaptureJob& job) {
			GakuScreenshotServiceV1 svc{};
			if (!ResolveScreenshotService(svc))
			{
				std::lock_guard<std::mutex> lock(job.mtx);
				job.error = "未检测到 ScreenshotManager 联动服务";
				job.done = true;
				job.cv.notify_one();
				return;
			}
			GakuScreenshotCapabilitiesV1 caps{};
			caps.abiVersion = GAKU_SCREENSHOT_VERSION;
			caps.structSize = sizeof(caps);
			if (svc.getCapabilities(svc.context, &caps) != GAKU_OK)
			{
				std::lock_guard<std::mutex> lock(job.mtx);
				job.error = "无法查询 ScreenshotManager 能力";
				job.done = true;
				job.cv.notify_one();
				return;
			}
			if (!caps.runtimeReady)
			{
				std::lock_guard<std::mutex> lock(job.mtx);
				job.error = "ScreenshotManager 运行时尚未就绪";
				job.done = true;
				job.cv.notify_one();
				return;
			}
			if (!caps.cameraAvailable)
			{
				std::lock_guard<std::mutex> lock(job.mtx);
				job.error = "当前场景暂无可用摄影机，无法拍照";
				job.done = true;
				job.cv.notify_one();
				return;
			}

			uint32_t reqW = caps.windowWidth;
			uint32_t reqH = caps.windowHeight;
			constexpr uint32_t kMaxCaptureDim = 1024u;
			if (reqW > 0 && reqH > 0 && (reqW > kMaxCaptureDim || reqH > kMaxCaptureDim))
			{
				if (reqW >= reqH)
				{
					reqH = (std::max)(1u, static_cast<uint32_t>(static_cast<uint64_t>(reqH) * kMaxCaptureDim / reqW));
					reqW = kMaxCaptureDim;
				}
				else
				{
					reqW = (std::max)(1u, static_cast<uint32_t>(static_cast<uint64_t>(reqW) * kMaxCaptureDim / reqH));
					reqH = kMaxCaptureDim;
				}
			}

			GakuScreenshotFrameRequestV1 req{};
			req.abiVersion = GAKU_SCREENSHOT_VERSION;
			req.structSize = sizeof(req);
			req.width = reqW;
			req.height = reqH;
			req.pixelFormat = GAKU_PIXEL_BGRA8_SRGB_TOPDOWN;
			req.alphaMode = GAKU_SCREENSHOT_ALPHA_OPAQUE;

			const size_t initialBytes = (reqW > 0 && reqH > 0)
				? static_cast<size_t>(reqW) * reqH * 4u
				: static_cast<size_t>(1920u) * 1080u * 4u;
			std::vector<uint8_t> pixels(initialBytes);
			GakuScreenshotFrameInfoV1 info{};
			info.abiVersion = GAKU_SCREENSHOT_VERSION;
			info.structSize = sizeof(info);
			char errBuf[256]{};
			GakuStatus st = svc.captureFrameImmediate(
				svc.context, &req, pixels.data(), pixels.size(), &info, errBuf, static_cast<uint32_t>(sizeof(errBuf)));
			if (st == GAKU_E_SIZE && info.width > 0 && info.height > 0 && info.rowPitch >= info.width * 4u)
			{
				const size_t needed = static_cast<size_t>(info.rowPitch) * info.height;
				if (needed <= 128ULL * 1024ULL * 1024ULL)
				{
					pixels.resize(needed);
					std::memset(errBuf, 0, sizeof(errBuf));
					st = svc.captureFrameImmediate(
						svc.context, &req, pixels.data(), pixels.size(), &info, errBuf, static_cast<uint32_t>(sizeof(errBuf)));
				}
			}

			std::lock_guard<std::mutex> lock(job.mtx);
			if (st == GAKU_OK && info.width > 0 && info.height > 0)
			{
				job.ok = true;
				job.width = info.width;
				job.height = info.height;
				job.rowPitch = info.rowPitch;
				job.pixels = std::move(pixels);
			}
			else
			{
				job.ok = false;
				job.error = errBuf[0] != '\0' ? std::string(errBuf) : "ScreenshotManager 即时抓帧失败";
			}
			job.done = true;
			job.cv.notify_one();
		};

		auto job = std::make_shared<CaptureJob>();
		if (GakuMotion::host::mainThread.isMainThread &&
			GakuMotion::host::mainThread.isMainThread(GakuMotion::host::mainThread.context))
		{
			executeOnMainThread(*job);
		}
		else
		{
			struct EnqueuePayload
			{
				std::shared_ptr<CaptureJob> job;
				void (*fn)(CaptureJob&);
			};
			auto* payload = new EnqueuePayload{job, executeOnMainThread};
			const GakuStatus enq = GakuMotion::host::mainThread.enqueue(
				GakuMotion::host::mainThread.context,
				[](void* ud) {
					auto* p = static_cast<EnqueuePayload*>(ud);
					if (p)
					{
						p->fn(*p->job);
						delete p;
					}
				},
				payload);
			if (enq != GAKU_OK)
			{
				delete payload;
				out.error = "无法向 Unity 主线程提交拍照任务";
				return out;
			}
			std::unique_lock<std::mutex> lock(job->mtx);
			if (!job->cv.wait_for(lock, std::chrono::milliseconds(3000), [&]() { return job->done; }))
			{
				out.error = "等待 Unity 主线程拍照超时";
				return out;
			}
		}

		if (!job->ok)
		{
			out.error = job->error.empty() ? "拍照失败" : job->error;
			return out;
		}
		out.dataUri = GakuMotion::cover::EncodeBgraTopDownToDataUri(
			job->pixels.data(), job->width, job->height, job->rowPitch, 1024);
		if (out.dataUri.empty())
		{
			out.error = "拍照图像编码失败";
			return out;
		}
		out.ok = true;
		out.width = job->width;
		out.height = job->height;
		return out;
	}
