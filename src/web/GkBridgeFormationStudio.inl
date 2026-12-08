// Included inside Bridge. Read snapshots under stateMutex and queue Unity work.
		CmdResult DispatchFormation(const std::string& method, const jsonlite::Value& params)
		{
			using namespace control_v1;
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			core_.RefreshFormationView();
			if (method == "formation.get") return CmdResult::Ok(FormationJsonLocked());
			if (const auto guard = MutationGuardLocked(); !guard.ok) return guard;

			Command command{};
			const auto readIndex = [&](const char* key, int32_t& value) {
				int64_t parsed = -1;
				if (!IntParam(params, key, parsed) || parsed < 0 || parsed > INT32_MAX) return false;
				value = static_cast<int32_t>(parsed);
				return true;
			};
			auto& slot = command.formation;
			if (!readIndex(method == "formation.swapSlots" ? "fromSlotIndex" : "slotIndex", slot.slotIndex))
				return CmdResult::Err("invalid_params", "Invalid formation slot");
			if (method == "formation.selectSlot") command.kind = CommandKind::FormationSelectSlot;
			else if (method == "formation.resetSlotOffset") command.kind = CommandKind::FormationResetSlotOffset;
			else if (method == "formation.saveSlotOffset") command.kind = CommandKind::FormationSaveSlotOffset;
			else if (method == "formation.swapSlots")
			{
				command.kind = CommandKind::FormationSwapSlots;
				if (!readIndex("toSlotIndex", slot.targetSlotIndex))
					return CmdResult::Err("invalid_params", "Invalid destination slot");
			}
			else if (method == "formation.setSlotSource")
			{
				command.kind = CommandKind::FormationSetSlotSource;
				if (!readIndex("sourceSlotIndex", slot.sourceSlotIndex))
					return CmdResult::Err("invalid_params", "Invalid source slot");
			}
			else if (method == "formation.setSlotOffset")
			{
				command.kind = CommandKind::FormationSetSlotOffset;
				double x{}, y{}, z{}, yaw{};
				if (!NumberParam(params, "x", x) || !NumberParam(params, "y", y) ||
					!NumberParam(params, "z", z) ||
					(params.Find("yawDegrees") && !NumberParam(params, "yawDegrees", yaw)))
					return CmdResult::Err("invalid_params", "Invalid formation placement");
				slot.offset = {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
				slot.yawDegrees = static_cast<float>(yaw);
			}
			else return CmdResult::Err("method_not_found", method);

			core_.SyncControlSession();
			command.session = core_.controlSession;
			command.motionGeneration = core_.loadedMotionGeneration;
			command.formationRevision = core_.formation.revision;
			command.actorEpoch = core_.formation.actorEpoch;
			if (ValidateCommand(&command) != Error::Ok)
				return CmdResult::Err("invalid_params", "Invalid formation settings");
			const auto status = core_.CheckControlV1(command);
			if (status == Error::NotFound || status == Error::InvalidArgument)
				return CmdResult::Err("invalid_params", "Formation slot or source is unavailable");
			if (status != Error::Ok)
				return CmdResult::Err("not_ready", "Formation is unavailable");
			Core::GuiCommand queued{GuiAction::ControlV1};
			queued.controlV1Command = command;
			core_.QueueGui(std::move(queued));
			return CmdResult::Ok();
		}

		CmdResult DispatchStudio(const std::string& method, const jsonlite::Value& params)
		{
			std::lock_guard<std::recursive_mutex> lock(core_.stateMutex);
			if (method == "studio.get") return CmdResult::Ok(StudioJsonLocked());
			studio::Settings next = core_.PendingStudioSettings();
			if (method == "studio.reset") next = {};
			else
			{
				jsonlite::Value patch;
				const jsonlite::Value* requested = Param(params, "settings");
				if (method == "studio.setLighting" || method == "studio.setVideo")
				{
					const char* key = method == "studio.setLighting" ? "lighting" : "video";
					const auto* value = Param(params, key);
					if (!value) return CmdResult::Err("invalid_params", "Missing studio settings");
					patch.type = jsonlite::Type::Object;
					patch.objectMembers.emplace_back(key, *value);
					requested = &patch;
				}
				else if (method != "studio.set") return CmdResult::Err("method_not_found", method);
				std::string error;
				if (!requested || !ParseStudioSettings(*requested, next, error))
					return CmdResult::Err("invalid_params", requested ? error : "Missing studio settings");
			}
			Core::GuiCommand queued{GuiAction::StudioSettings};
			queued.studioSettings = std::move(next);
			core_.QueueGui(std::move(queued));
			return CmdResult::Ok();
		}

		std::string FormationJsonLocked() const
		{
			const auto& fm = core_.formation;
			std::string slotsJson = "[";
			for (size_t i = 0; i < fm.slots.size(); ++i)
			{
				const auto& s = fm.slots[i];
				if (i) slotsJson += ",";
				const bool hasTrackMotion = !core_.loadedMotionKey.empty() && !s.isOverflow;
				slotsJson += "{\"slotIndex\":" + JNum(s.slotIndex) +
					",\"occupied\":" + JBool(s.occupied) +
					",\"actorToken\":" + JNum(static_cast<double>(s.actorToken)) +
					",\"actorInstanceId\":" + JNum(s.actorInstanceId) +
					",\"character\":" + JString(s.character) +
					",\"shortName\":" + JString(s.shortName) +
					",\"displayName\":" + JString(s.displayName) +
					",\"isOverflow\":" + JBool(s.isOverflow) +
					",\"hasTrackMotion\":" + JBool(hasTrackMotion) +
					",\"sourceSlotIndex\":" + JNum(s.sourceSlotIndex) +
					",\"placementDirty\":" + JBool(s.placementDirty) +
					",\"hasActorBoneOverrides\":" + JBool(s.hasActorBoneOverrides) +
					",\"physicsBackend\":" + JString(s.physicsBackend) +
					",\"offset\":{\"x\":" + JNum(s.offset.x) +
					",\"y\":" + JNum(s.offset.y) +
					",\"z\":" + JNum(s.offset.z) +
					",\"yawDegrees\":" + JNum(s.yawDegrees) + "}" +
					",\"facialWeights\":{\"overall\":" + JNum(s.facialWeights.overall) +
					",\"brow\":" + JNum(s.facialWeights.brow) +
					",\"eye\":" + JNum(s.facialWeights.eye) +
					",\"mouth\":" + JNum(s.facialWeights.mouth) + "}}";
			}
			slotsJson += "]";
			return "{\"active\":" + JBool(fm.active) +
				",\"available\":" + JBool(fm.available) +
				",\"verified\":" + JBool(fm.verified) +
				",\"isGroupSong\":" + JBool(fm.isGroupSong) +
				",\"trackPositionCount\":" + JNum(fm.trackPositionCount) +
				",\"slotCount\":" + JNum(fm.slotCount) +
				",\"selectedSlotIndex\":" + JNum(fm.selectedSlotIndex) +
				",\"revision\":" + JNum(static_cast<double>(fm.revision)) +
				",\"actorEpoch\":" + JNum(static_cast<double>(fm.actorEpoch)) +
				",\"notice\":" + JString(fm.notice) +
				",\"slots\":" + slotsJson + "}";
		}

		static std::string StudioSettingsJson(const studio::Settings& settings)
		{
			const auto& l = settings.lighting;
			const auto& v = settings.video;
			return "{\"lighting\":{\"enabled\":" + JBool(l.enabled) +
				",\"actorStyle\":" + JBool(l.actorStyle) +
				",\"decalEnabled\":" + JBool(l.decalEnabled) +
				",\"keyColor\":" + JColor3(l.keyColor) +
				",\"fillColor\":" + JColor3(l.fillColor) +
				",\"rimColor\":" + JColor3(l.rimColor) +
				",\"decalTint\":" + JColor3(l.decalTint) +
				",\"keyIntensity\":" + JNum(l.keyIntensity) +
				",\"fillIntensity\":" + JNum(l.fillIntensity) +
				",\"rimIntensity\":" + JNum(l.rimIntensity) +
				",\"keyYaw\":" + JNum(l.keyYaw) + ",\"keyPitch\":" + JNum(l.keyPitch) +
				",\"fillYaw\":" + JNum(l.fillYaw) + ",\"fillPitch\":" + JNum(l.fillPitch) +
				",\"rimYaw\":" + JNum(l.rimYaw) + ",\"rimPitch\":" + JNum(l.rimPitch) +
				",\"actorIntensity\":" + JNum(l.actorIntensity) +
				",\"rimPower\":" + JNum(l.rimPower) +
				",\"decalIntensityScale\":" + JNum(l.decalIntensityScale) + "}" +
				",\"video\":{\"enabled\":" + JBool(v.enabled) +
				",\"paused\":" + JBool(v.paused) + ",\"loop\":" + JBool(v.loop) +
				",\"path\":" + JString(v.path) +
				",\"distance\":" + JNum(v.distance) + ",\"width\":" + JNum(v.width) +
				",\"offsetX\":" + JNum(v.offsetX) + ",\"offsetY\":" + JNum(v.offsetY) + "}}";
		}

		std::string StudioJsonLocked() const
		{
			return "{\"settings\":" + StudioSettingsJson(core_.studioSettings) +
				",\"revision\":" + JNum(static_cast<double>(core_.studioRevision)) +
				",\"lightingNotice\":" + JString(core_.studioLightingNotice) +
				",\"videoNotice\":" + JString(core_.studioVideoNotice) + "}";
		}

		bool ParseStudioSettings(const jsonlite::Value& value, studio::Settings& settings, std::string& error)
		{
			if (!value.IsObject()) { error = "settings object is required"; return false; }
			const auto boolField = [&](const jsonlite::Value& object, const char* name, bool& target) {
				const jsonlite::Value* field = object.Find(name);
				if (!field) return true;
				if (!field->IsBool()) { error = std::string(name) + " must be a boolean"; return false; }
				target = field->boolValue; return true;
			};
			const auto floatField = [&](const jsonlite::Value& object, const char* name, float& target) {
				const jsonlite::Value* field = object.Find(name);
				if (!field) return true;
				if (!field->IsNumber() || !std::isfinite(field->numberValue))
				{ error = std::string(name) + " must be a finite number"; return false; }
				target = static_cast<float>(field->numberValue); return true;
			};
			const auto colorField = [&](const jsonlite::Value& object, const char* name, std::array<float, 3>& target) {
				const jsonlite::Value* field = object.Find(name);
				if (!field) return true;
				if (!field->IsArray() || field->Size() != 3) { error = std::string(name) + " must be an RGB array"; return false; }
				for (size_t i = 0; i < 3; ++i)
				{
					const jsonlite::Value* component = field->At(i);
					if (!component || !component->IsNumber() || !std::isfinite(component->numberValue))
					{ error = std::string(name) + " must contain finite numbers"; return false; }
					target[i] = static_cast<float>(component->numberValue);
				}
				return true;
			};
			if (const jsonlite::Value* lighting = value.Find("lighting"))
			{
				if (!lighting->IsObject()) { error = "lighting must be an object"; return false; }
				auto& l = settings.lighting;
				if (!boolField(*lighting, "enabled", l.enabled) || !boolField(*lighting, "actorStyle", l.actorStyle) ||
					!boolField(*lighting, "decalEnabled", l.decalEnabled) ||
					!colorField(*lighting, "keyColor", l.keyColor) || !colorField(*lighting, "fillColor", l.fillColor) ||
					!colorField(*lighting, "rimColor", l.rimColor) || !colorField(*lighting, "decalTint", l.decalTint))
					return false;
				for (auto [name, target] : {std::pair{"keyIntensity", &l.keyIntensity}, {"fillIntensity", &l.fillIntensity},
					{"rimIntensity", &l.rimIntensity}, {"keyYaw", &l.keyYaw}, {"keyPitch", &l.keyPitch},
					{"fillYaw", &l.fillYaw}, {"fillPitch", &l.fillPitch}, {"rimYaw", &l.rimYaw}, {"rimPitch", &l.rimPitch},
					{"actorIntensity", &l.actorIntensity}, {"rimPower", &l.rimPower}, {"decalIntensityScale", &l.decalIntensityScale}})
					if (!floatField(*lighting, name, *target)) return false;
			}
			if (const jsonlite::Value* video = value.Find("video"))
			{
				if (!video->IsObject()) { error = "video must be an object"; return false; }
				auto& v = settings.video;
				if (!boolField(*video, "enabled", v.enabled) || !boolField(*video, "paused", v.paused) ||
					!boolField(*video, "loop", v.loop)) return false;
				if (const jsonlite::Value* path = video->Find("path"))
				{
					if (!path->IsString()) { error = "video.path must be a string"; return false; }
					v.path = path->stringValue;
				}
				if (!floatField(*video, "distance", v.distance) || !floatField(*video, "width", v.width) ||
					!floatField(*video, "offsetX", v.offsetX) || !floatField(*video, "offsetY", v.offsetY))
					return false;
			}
			return settings.Validate(error);
		}
