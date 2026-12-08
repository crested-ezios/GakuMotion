// Included inside Bridge.
		CmdResult ScreenshotCapabilitiesMethod()
		{
			ScreenshotCapabilitiesView caps;
			if (hooks_.getScreenshotCapabilities)
			{
				caps = hooks_.getScreenshotCapabilities();
			}
			else
			{
				caps.available = false;
				caps.notice = "ScreenshotManager 联动服务不可用";
			}
			return CmdResult::Ok("{\"available\":" + JBool(caps.available) +
				",\"runtimeReady\":" + JBool(caps.runtimeReady) +
				",\"cameraAvailable\":" + JBool(caps.cameraAvailable) +
				",\"windowWidth\":" + JNum(caps.windowWidth) +
				",\"windowHeight\":" + JNum(caps.windowHeight) +
				",\"notice\":" + JString(caps.notice) + "}");
		}

		CmdResult ScreenshotCaptureMethod()
		{
			if (!hooks_.captureScreenshot)
				return CmdResult::Err("not_implemented", "ScreenshotManager 联动拍照服务不可用");
			const ScreenshotCaptureView captured = hooks_.captureScreenshot();
			if (!captured.ok || captured.dataUri.empty())
			{
				return CmdResult::Err("failed",
					captured.error.empty() ? "ScreenshotManager 拍照失败" : captured.error);
			}
			return CmdResult::Ok("{\"dataUri\":" + JString(captured.dataUri) +
				",\"width\":" + JNum(captured.width) +
				",\"height\":" + JNum(captured.height) + "}");
		}

		CmdResult ActorsGetPortrait(const jsonlite::Value& params)
		{
			const jsonlite::Value* charField = Param(params, "character");
			const jsonlite::Value* tokenField = Param(params, "token");
			if (!charField && !tokenField)
				return CmdResult::Err("invalid_params", "character or token is required");

			std::string normCode;
			if (charField)
			{
				if (!charField->IsString() || !portrait::IsSafeCharacterCode(charField->stringValue))
					return CmdResult::Err("invalid_params", "character code is invalid");
				normCode = portrait::NormalizeCharacterCode(charField->stringValue);
			}
			else
			{
				int64_t token = 0;
				if (!IntParam(params, "token", token) || token <= 0)
					return CmdResult::Err("invalid_params", "token must be a positive integer");
				std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
				for (const auto& item : core_.sceneActorRegistry.Entries())
				{
					if (item.token == static_cast<uint64_t>(token))
					{
						if (portrait::IsSafeCharacterCode(item.character))
							normCode = portrait::NormalizeCharacterCode(item.character);
						break;
					}
				}
				if (normCode.empty())
				{
					return CmdResult::Ok("{\"ok\":true,\"character\":\"\",\"cached\":false,\"dataUri\":null}");
				}
			}

			std::string dataUri;
			bool cached = false;
			if (hooks_.getActorPortraitDataUri)
			{
				hooks_.getActorPortraitDataUri(normCode, dataUri, cached);
			}
			else
			{
				std::string configRoot;
				{
					std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
					configRoot = core_.configRoot;
				}
				const auto path = portrait::PortraitCachePath(configRoot, normCode);
				std::error_code ec;
				if (!path.empty() && std::filesystem::is_regular_file(path, ec) && !ec)
				{
					std::ifstream ifs(path, std::ios::binary | std::ios::ate);
					if (ifs)
					{
						const auto len = ifs.tellg();
						if (len >= 45 && len <= static_cast<std::streamoff>(16LL * 1024LL * 1024LL))
						{
							ifs.seekg(0);
							std::vector<uint8_t> bytes(static_cast<size_t>(len));
							if (ifs.read(reinterpret_cast<char*>(bytes.data()), len) &&
								portrait::IsValidPngBytes(bytes))
							{
								dataUri = cover::ToDataUri(bytes, "image/png");
								cached = !dataUri.empty();
							}
						}
					}
				}
			}

			return CmdResult::Ok("{\"ok\":true,\"character\":" + JString(normCode) +
				",\"cached\":" + JBool(cached) +
				",\"dataUri\":" + (cached && !dataUri.empty() ? JString(dataUri) : "null") + "}");
		}
