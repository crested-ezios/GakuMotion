	// ---- gakumotion.web-panel/v1 provider ------------------------------------
	// The Loader owns the WebView2 controller and calls these on its desktop UI
	// thread (onUiTick shares the onDesktopUi callback gate, so the host
	// file-drop services are legal here). Domain semantics live in
	// GkWebPanelBridge.hpp; this block only wires Windows/host services to it.

	void WebPanelModuleAnchor() {}

	std::wstring WebPanelModuleAssetsDir()
	{
		static std::wstring cached;
		static bool resolved = false;
		if (resolved) return cached;
		resolved = true;
		HMODULE module = nullptr;
		if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			reinterpret_cast<LPCWSTR>(&WebPanelModuleAnchor), &module) || !module)
			return {};
		wchar_t buffer[32768]{};
		const DWORD length = GetModuleFileNameW(module, buffer, static_cast<DWORD>(std::size(buffer)));
		if (!length || length >= std::size(buffer)) return {};
		const std::filesystem::path modulePath(buffer, buffer + length);
		cached = (modulePath.parent_path() / L"GakuMotion.UI").wstring();
		return cached;
	}

	// GakuMotion owns its React/WebView2 UI bundle and ships GakuMotion.UI beside
	// GakuMotion.dll in the plugin directory (for example GakuLoader/plugins/GakuMotion.UI).
	// Never read a host-global UI folder outside the plugin's own directory.
	std::vector<std::wstring> WebPanelAssetsDirs()
	{
		std::vector<std::wstring> candidates;
		const std::wstring moduleDir = WebPanelModuleAssetsDir();
		if (!moduleDir.empty()) candidates.push_back(moduleDir);
		return candidates;
	}

	bool WebPanelOpenLibraryFolder(std::string& notice)
	{
		std::string folder;
		{
			auto& core = GakuMotion::Core::Instance();
			std::lock_guard<std::recursive_mutex> lock(core.stateMutex);
			folder = core.motionsRoot;
		}
		std::wstring wide;
		if (folder.empty() || !GakuMotion::windows_path::FromUtf8(folder, wide))
		{
			notice = "曲库目录不可用";
			return false;
		}
		const auto result = reinterpret_cast<INT_PTR>(
			ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
		if (result <= 32)
		{
			notice = "无法打开曲库文件夹，请检查目录是否存在（错误 " + std::to_string(result) + "）";
			return false;
		}
		return true;
	}

	bool WebPanelDropSetTarget(bool enabled, std::string& notice)
	{
		const auto& service = GakuMotion::host::fileDrop;
		if (!service.setTarget)
		{
			notice = "宿主文件拖放服务不可用";
			return false;
		}
		if (!enabled)
		{
			service.setTarget(service.context, nullptr);
			return true;
		}
		HWND window = GakuMotion::host::desktopWindow.getWindow
			? static_cast<HWND>(GakuMotion::host::desktopWindow.getWindow()) : nullptr;
		RECT rect{0, 0, 1920, 1080};
		if (window) GetClientRect(window, &rect);
		const GakuFileDropTarget target{GAKU_SERVICE_VERSION, sizeof(GakuFileDropTarget),
			static_cast<float>(rect.left), static_cast<float>(rect.top),
			static_cast<float>(rect.right), static_cast<float>(rect.bottom)};
		if (service.setTarget(service.context, &target) != GAKU_OK)
		{
			notice = "拖放目标注册失败";
			return false;
		}
		return true;
	}

    bool IsStagePackage(const std::filesystem::path& file)
    {
        const auto extension = file.extension().wstring();
        if (_wcsicmp(extension.c_str(), L".bundle") != 0 && _wcsicmp(extension.c_str(), L".unity3d") != 0)
            return false;
        std::ifstream input(file, std::ios::binary);
        std::array<char, 8> signature{};
        return input.read(signature.data(), signature.size()) &&
            std::string_view(signature.data(), signature.size()) == std::string_view("UnityFS\0", 8);
    }

    std::string StagePackageName(const std::filesystem::path& path)
    {
        const auto name = path.filename().u8string();
        return {name.begin(), name.end()};
    }

    std::vector<std::string> WebPanelStagePackages()
    {
        std::vector<std::string> files;
        const auto folder = ExternalStage::StageDirectory();
        if (folder.empty()) return files;
        std::error_code error;
        for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        {
            const auto name = it->path().filename();
            if (it->symlink_status(error).type() != std::filesystem::file_type::regular ||
                _wcsicmp(name.c_str(), L"meni-shuki-rush-scene.bundle") == 0) continue;
            if (IsStagePackage(it->path())) files.push_back(StagePackageName(name));
        }
        std::sort(files.begin(), files.end());
        return files;
    }

    bool WebPanelStagePackageAction(std::string_view action, std::string_view value, std::string& notice)
    {
        const auto folder = ExternalStage::StageDirectory();
        std::error_code error;
        if (folder.empty())
        {
            notice = "舞台目录不可用";
            return false;
        }
        if (action == "externalStage.openFolder")
        {
            std::filesystem::create_directories(folder, error);
            if (!error && reinterpret_cast<INT_PTR>(
                ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32)
                return true;
            notice = "无法打开舞台目录";
            return false;
        }
        if (action == "externalStage.select")
        {
            const auto files = WebPanelStagePackages();
            if (!value.empty() && std::find(files.begin(), files.end(), value) == files.end())
            {
                notice = "舞台包不存在或格式不受支持";
                return false;
            }
            std::lock_guard lock(ExternalStage::selectionMutex);
            ExternalStage::selectedBundle = value;
            return true;
        }
        const auto source = std::filesystem::path(std::u8string(value.begin(), value.end()));
        const auto name = source.filename();
        if (!IsStagePackage(source) || _wcsicmp(name.c_str(), L"meni-shuki-rush-scene.bundle") == 0)
        {
            notice = "请选择 UnityFS 舞台包（.bundle 或 .unity3d）";
            return false;
        }
        std::filesystem::create_directories(folder, error);
        wchar_t temporary[MAX_PATH]{};
        if (error || !GetTempFileNameW(folder.c_str(), L"gks", 0, temporary))
        {
            notice = "无法在舞台目录创建导入文件";
            return false;
        }
        const auto destination = folder / name;
        const bool copied = CopyFileW(source.c_str(), temporary, FALSE) != FALSE;
        if (!copied || !MoveFileW(temporary, destination.c_str()))
        {
            const DWORD failure = GetLastError();
            DeleteFileW(temporary);
            notice = failure == ERROR_ALREADY_EXISTS || failure == ERROR_FILE_EXISTS
                ? "同名舞台包已存在，可从列表选择" : "无法复制舞台包";
            return false;
        }
        std::lock_guard lock(ExternalStage::selectionMutex);
        ExternalStage::selectedBundle = StagePackageName(name);
        return true;
    }

	bool WebPanelBeginFileDialog(int webKind, bool /*multiple*/, std::string& notice)
	{
		const auto& service = GakuMotion::host::fileDialog;
		if (!service.beginOpen || !service.poll || !service.release)
		{
			notice = "GakuLoader 文件选择服务不可用，请更新宿主或输入完整文件路径";
			return false;
		}
		if (g_fileDialogTicket)
		{
			notice = "已有文件选择请求正在进行";
			return false;
		}
		GakuFileFilter filter{L"VMD 动作", L"*.vmd"};
		const wchar_t* title = L"选择文件";
		switch (webKind)
		{
		case 0:
			title = L"选择演出与导入素材";
			filter = GakuFileFilter{L"演出与导入素材", L"*.vmd;*.gkcamera;*.wav;*.mp3;*.flac;*.ogg;*.m4a;*.aac;*.opus"};
			break;
		case 1:
			title = L"选择身体动作 VMD";
			filter = GakuFileFilter{L"VMD 身体动作", L"*.vmd"};
			break;
		case 2:
			title = L"选择表情/口型 VMD";
			filter = GakuFileFilter{L"VMD 表情动作", L"*.vmd"};
			break;
		case 3:
			title = L"选择镜头文件";
			filter = GakuFileFilter{L"镜头 VMD / GKCAM", L"*.vmd;*.gkcamera"};
			break;
		case 4:
			title = L"选择本地音频";
			filter = GakuFileFilter{L"本地音频", L"*.wav;*.mp3;*.flac;*.ogg;*.m4a;*.aac;*.opus"};
			break;
		case 5:
			title = L"选择本地视频";
			filter = GakuFileFilter{L"本地视频", L"*.mp4;*.m4v;*.mov;*.webm;*.avi;*.wmv"};
			break;
        case 6:
            title = L"导入摄影舞台包";
            filter = GakuFileFilter{L"Unity 舞台包", L"*.bundle;*.unity3d"};
            break;
		case 7:
			title = L"选择封面图片";
			filter = GakuFileFilter{L"图片", L"*.png;*.jpg;*.jpeg;*.webp;*.bmp"};
			break;
		default:
			notice = "不支持的文件选择类型";
			return false;
		}
		const GakuFileDialogRequest request{GAKU_SERVICE_VERSION, sizeof(GakuFileDialogRequest), title, 1, &filter};
		uint64_t ticket = 0;
		const auto status = service.beginOpen(service.context, &request, &ticket);
		if (status != GAKU_OK || !ticket)
		{
			char detail[128]{};
			std::snprintf(detail, sizeof(detail), "文件选择请求失败 (status=%d)", status);
			notice = detail;
			return false;
		}
		g_fileDialogTicket = ticket;
		notice.clear();
		return true;
	}

	GakuMotion::webpanel::DropPeek WebPanelDropPeek()
	{
		GakuMotion::webpanel::DropPeek peek;
		const auto& drop = GakuMotion::host::fileDrop;
		const auto& drag = GakuMotion::host::fileDrag;
		if (!drop.poll) return peek;
		GakuFileDropResult result{};
		if (drop.poll(drop.context, sizeof(result), &result, 0, nullptr) == GAKU_OK)
			peek.pendingCount = result.fileCount;
		if (drag.peek)
		{
			GakuFileDragState state{};
			const auto dragStatus = drag.peek(drag.context, sizeof(state), &state, 0, nullptr);
			if (dragStatus == GAKU_OK || dragStatus == GAKU_E_SIZE)
			{
				peek.hostBlocked = (state.flags & GAKU_FILE_DRAG_HOST_BLOCKED) != 0;
				peek.hostElevated = (state.flags & GAKU_FILE_DRAG_HOST_ELEVATED) != 0;
				if (state.flags & GAKU_FILE_DRAG_INSIDE_TARGET) peek.visual = "hover";
				else if (state.flags & GAKU_FILE_DRAG_ACTIVE) peek.visual = "armed";
				if (state.fileCount > 0) peek.fileCount = state.fileCount;
				if (state.requiredBytes > 0 && state.requiredBytes <= GAKU_FILE_DROP_MAX_BYTES)
				{
					std::string buffer(state.requiredBytes, '\0');
					if (drag.peek(drag.context, sizeof(state), &state,
						static_cast<uint32_t>(buffer.size()), buffer.data()) == GAKU_OK)
					{
						size_t start = 0;
						while (start < buffer.size())
						{
							const size_t end = buffer.find('\0', start);
							if (end == std::string::npos) break;
							if (end > start) peek.dragPaths.push_back(buffer.substr(start, end - start));
							start = end + 1;
						}
						if (peek.fileCount == 0 && !peek.dragPaths.empty())
							peek.fileCount = static_cast<uint32_t>(peek.dragPaths.size());
					}
				}
			}
		}
		else if (peek.pendingCount > 0) peek.visual = "armed";
		peek.ok = true;
		return peek;
	}

	GakuMotion::webpanel::DropBatch WebPanelDropConsume()
	{
		GakuMotion::webpanel::DropBatch batch;
		const auto& service = GakuMotion::host::fileDrop;
		if (!service.poll) return batch;
		GakuFileDropResult result{};
		if (service.poll(service.context, sizeof(result), &result, 0, nullptr) != GAKU_OK ||
			result.fileCount == 0)
		{
			batch.ok = true;
			return batch;
		}
		if (result.requiredBytes == 0 || result.requiredBytes > GAKU_FILE_DROP_MAX_BYTES)
		{
			batch.notice = "拖放批次超出宿主限制";
			return batch;
		}
		std::string buffer(result.requiredBytes, '\0');
		if (service.poll(service.context, sizeof(result), &result,
			static_cast<uint32_t>(buffer.size()), buffer.data()) != GAKU_OK)
		{
			batch.notice = "拖放读取失败";
			return batch;
		}
		size_t start = 0;
		while (start < buffer.size() && batch.paths.size() < result.fileCount)
		{
			const size_t end = buffer.find('\0', start);
			if (end == std::string::npos) break;
			if (end > start) batch.paths.push_back(buffer.substr(start, end - start));
			start = end + 1;
		}
		batch.ok = true;
		return batch;
	}

	GakuMotion::webpanel::AppearanceInfo WebPanelAppearance()
	{
		GakuMotion::webpanel::AppearanceInfo info;
		const auto& service = GakuMotion::host::appearance;
		if (!service.getAppearance) return info;
		GakuUiAppearanceV1 data{};
		if (service.getAppearance(sizeof(data), &data) != GAKU_OK) return info;
		info.ok = true;
		info.theme = static_cast<int>(data.theme);
		info.uiScale = data.uiScale;
		return info;
	}

	GakuMotion::webpanel::AudioProbeView WebPanelProbeAudio(const std::string& pathUtf8, bool includeCover)
	{
		GakuMotion::webpanel::AudioProbeView out;
		GakuMotion::audio::AudioProbeResult probed;
		{
			std::lock_guard<std::mutex> probeLock(g_audioProbeMutex);
			probed = g_audioPlugin.ProbeFile(pathUtf8, includeCover);
		}
		out.valid = probed.valid;
		out.sampleRate = probed.sampleRate;
		out.channels = probed.channels;
		out.hasCover = probed.hasCover;
		out.durationSeconds = probed.durationSeconds;
		out.codec = probed.codec;
		out.title = probed.title;
		out.artist = probed.artist;
		out.album = probed.album;
		if (includeCover && !probed.coverBytes.empty())
		{
			out.coverDataUri = GakuMotion::cover::BytesToThumbnailDataUri(
				probed.coverBytes.data(), probed.coverBytes.size(), probed.coverMime, 512);
			if (out.coverDataUri.empty()) out.hasCover = false;
		}
		return out;
	}

	std::string WebPanelGetTrackCoverDataUri(const std::string& trackDirUtf8)
	{
		if (trackDirUtf8.empty()) return {};
		const auto dirPath = GakuMotion::MotionPathFromUtf8(trackDirUtf8);
		const std::string coverFile = GakuMotion::audio::ResolveTrackCoverFileName(dirPath);
		if (!coverFile.empty())
		{
			std::string uri = GakuMotion::cover::LoadCoverAsDataUri(
				dirPath / GakuMotion::MotionPathFromUtf8(coverFile), 512);
			if (!uri.empty()) return uri;
		}
		const std::string audioFile = GakuMotion::audio::ResolveTrackAudioFileName(dirPath);
		if (!audioFile.empty())
		{
			GakuMotion::audio::AudioProbeResult probed;
			{
				std::lock_guard<std::mutex> probeLock(g_audioProbeMutex);
				probed = g_audioPlugin.ProbeFile(
					GakuMotion::MotionPathToUtf8(dirPath / GakuMotion::MotionPathFromUtf8(audioFile)), true);
			}
			if (!probed.coverBytes.empty())
			{
				return GakuMotion::cover::BytesToThumbnailDataUri(
					probed.coverBytes.data(), probed.coverBytes.size(), probed.coverMime, 512);
			}
		}
		return {};
	}

	std::string WebPanelReadImagePreviewDataUri(const std::string& pathUtf8)
	{
		if (pathUtf8.empty()) return {};
		return GakuMotion::cover::LoadCoverAsDataUri(GakuMotion::MotionPathFromUtf8(pathUtf8), 1024);
	}

	std::string WebPanelLanguage()
	{
		GakuLanguageServiceV1 service{};
		if (GakuMotion::host::Query(GAKU_SERVICE_LANGUAGE, service) != GAKU_OK || !service.getLanguage) return {};
		GakuUiLanguageV1 result{GAKU_LANGUAGE_VERSION, sizeof(GakuUiLanguageV1), 0, 0};
		if (service.getLanguage(sizeof(result), &result) != GAKU_OK || result.abiVersion != GAKU_LANGUAGE_VERSION)
			return {};
		switch (result.language)
		{
		case GAKU_LANGUAGE_ENGLISH: return "en";
		case GAKU_LANGUAGE_SIMPLIFIED_CHINESE: return "zh-CN";
		case GAKU_LANGUAGE_TRADITIONAL_CHINESE: return "zh-TW";
		case GAKU_LANGUAGE_JAPANESE: return "ja";
		default: return {};
		}
	}

	GakuMotion::webpanel::HostHooks MakeWebPanelHooks()
	{
		GakuMotion::webpanel::HostHooks hooks;
		g_trackCoverCache.Configure(WebPanelGetTrackCoverDataUri);
		hooks.language = WebPanelLanguage;
		hooks.queryTrackCoverAsync = [](const std::string& key, const std::string& dir, std::string& uri, bool& pending) {
			return g_trackCoverCache.QueryOrEnqueue(key, dir, uri, pending);
		};
		hooks.drainReadyCovers = [](size_t limit) { return g_trackCoverCache.DrainCompleted(limit); };
		hooks.invalidateTrackCover = [](const std::string& key) {
			if (key.empty()) g_trackCoverCache.InvalidateAll();
			else g_trackCoverCache.Invalidate(key);
		};
		hooks.assetsDirs = WebPanelAssetsDirs;
		hooks.openLibraryFolder = WebPanelOpenLibraryFolder;
		hooks.beginWebFileDialog = WebPanelBeginFileDialog;
        hooks.externalStagePackages = WebPanelStagePackages;
        hooks.externalStageSelection = ExternalStage::SelectedBundle;
        hooks.externalStagePackageAction = WebPanelStagePackageAction;
		hooks.releaseFileDialog = ReleasePendingFileDialog;
		hooks.dropSetTarget = WebPanelDropSetTarget;
		hooks.dropPeek = WebPanelDropPeek;
		hooks.dropConsume = WebPanelDropConsume;
		hooks.appearance = WebPanelAppearance;
		hooks.probeAudio = WebPanelProbeAudio;
		hooks.getTrackCoverDataUri = WebPanelGetTrackCoverDataUri;
		hooks.readImagePreviewDataUri = WebPanelReadImagePreviewDataUri;
		hooks.setAudioEffectPreset = [](const std::string& id, std::string& error) {
			return g_audioPlugin.SetActivePreset(id, &error);
		};
		hooks.getAudioEffectsState = [] {
			GakuMotion::webpanel::AudioEffectState out;
			out.available = g_audioPlugin.Available();
			out.activeId = g_audioPlugin.ActivePresetId();
			for (const auto& preset : g_audioPlugin.Presets())
				out.presets.push_back({preset.id, preset.name, preset.category, preset.description});
			return out;
		};
		hooks.getScreenshotCapabilities = WebPanelGetScreenshotCapabilities;
		hooks.captureScreenshot = WebPanelCaptureScreenshot;
		hooks.getActorPortraitDataUri = [](const std::string& character, std::string& uri, bool& cached) {
			return g_portraitCache.QueryOrEnqueue(character, uri, cached);
		};
		hooks.pluginVersion = kPluginVersion;
		return hooks;
	}

	GakuStatus WebPanelGetAssets(void* context, GakuWebPanelAssetsV1* output)
	{
		auto* bridge = static_cast<GakuMotion::webpanel::Bridge*>(context);
		if (!bridge) return GAKU_E_UNAVAILABLE;
		try { return bridge->GetAssets(output); }
		catch (...) { return GAKU_E_INTERNAL; }
	}
	void WebPanelOnShow(void* context)
	{
		if (auto* bridge = static_cast<GakuMotion::webpanel::Bridge*>(context)) bridge->OnShow();
	}
	void WebPanelOnHide(void* context)
	{
		if (auto* bridge = static_cast<GakuMotion::webpanel::Bridge*>(context)) bridge->OnHide();
	}
	void WebPanelOnUiTick(void* context)
	{
		if (auto* bridge = static_cast<GakuMotion::webpanel::Bridge*>(context)) bridge->OnUiTick();
	}
	void WebPanelSetEventSink(void* context, GakuWebPanelEventSink sink, void* userData)
	{
		if (auto* bridge = static_cast<GakuMotion::webpanel::Bridge*>(context)) bridge->SetEventSink(sink, userData);
	}
	GakuStatus WebPanelHandleMessage(void* context, const char* requestJson,
		uint32_t responseCapacity, char* responseJson, uint32_t* requiredBytes)
	{
		auto* bridge = static_cast<GakuMotion::webpanel::Bridge*>(context);
		if (!bridge) return GAKU_E_UNAVAILABLE;
		return bridge->HandleMessage(requestJson, responseCapacity, responseJson, requiredBytes);
	}
	void WebPanelOnShutdown(void* context)
	{
		if (auto* bridge = static_cast<GakuMotion::webpanel::Bridge*>(context)) bridge->OnShutdown();
	}

	GakuStatus PublishWebPanelApi()
	{
		if (!g_webPanelBridge) return GAKU_E_UNAVAILABLE;
		const GakuWebPanelServiceV1 service{GAKU_WEB_PANEL_VERSION, sizeof(service), g_webPanelBridge,
			WebPanelGetAssets, WebPanelOnShow, WebPanelOnHide, WebPanelOnUiTick,
			WebPanelSetEventSink, WebPanelHandleMessage, WebPanelOnShutdown};
		return GakuMotion::host::api.registerService(GakuMotion::host::api.hostContext,
			"gakumotion" GAKU_WEB_PANEL_SERVICE_SUFFIX, sizeof(service), &service);
	}
