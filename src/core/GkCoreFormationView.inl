// Included in Core. The ensemble owns playback and restoration. This snapshot
// adapts that roster to the slot-based control and Web Panel contracts.
		StageFormation formation;
		int primarySourceIndex{0};

		uint64_t groupedMotionGeneration{}, groupedRosterEpoch{}, groupedPrimaryToken{};

		static const MotionPositionEntry* GroupPosition(const MotionEntry& motion, int index)
		{
			const auto found = std::find_if(motion.positions.begin(), motion.positions.end(),
				[&](const auto& value) { return value.slot == index + 1; });
			return found == motion.positions.end() ? nullptr : &*found;
		}

		static MotionEntry GroupSource(const MotionEntry& motion, int index)
		{
			MotionEntry entry = motion;
			entry.dir = motion.SlotDirectory(index + 1);
			if (const auto* position = GroupPosition(motion, index); position && position->hasTiming)
			{
				entry.timing.motion = position->motionTiming;
				entry.timing.facial = position->facialTiming;
			}
			return entry;
		}

		void PrepareGroupedFormation()
		{
			const auto& motion = loadedMotionEntry;
			if (loadedMotionKey.empty() || !motion.isGroup || liveTakeoverActive || ensembleRestoreUnconfirmed ||
				player.state == PlaybackState::Stopped) return;
			const auto* primary = sceneActorRegistry.Find(player.controller.targetActor);
			if (!primary) return;
			const auto epoch = sceneActorRegistry.Epoch();
			if (groupedMotionGeneration == loadedMotionGeneration && groupedRosterEpoch == epoch &&
				groupedPrimaryToken == primary->token) return;
			groupedMotionGeneration = loadedMotionGeneration;
			groupedRosterEpoch = epoch;
			groupedPrimaryToken = primary->token;

			// Preflight every source before releasing an existing ensemble.
			std::vector<EnsembleRuntime::Follower> prepared;
			for (const auto& actor : sceneActorRegistry.Entries())
			{
				if (actor.token == primary->token) continue;
				const int index = static_cast<int>(prepared.size()) + 1;
				if (index >= motion.positionCount || index >= 64) break;
				const auto source = GroupSource(motion, index);
				auto& follower = prepared.emplace_back();
				if (!ensemble.PrepareFollower(follower, actor.token, actor.actor, source,
					0.0f, player, globalOverrides, masterOverridesEnabled))
				{
					ensembleNotice = "无法载入编队位置 " + std::to_string(index + 1);
					return;
				}
				follower.sourceSlotIndex = index;
				follower.player->controller.facialWeights = SavedFacialWeights(actor.character);
				if (const auto* placement = GroupPosition(motion, index))
				{
					follower.player->controller.SetInitialPositionOffset({placement->x, placement->y, placement->z});
					follower.player->controller.SetInitialYawDegrees(placement->yawDegrees);
				}
			}
			if (!ensemble.ClearAll(sceneActorRegistry))
			{
				ensembleRestoreUnconfirmed = true;
				ensembleNotice = "编队恢复未确认";
				return;
			}
			if (const auto* placement = GroupPosition(motion, 0))
			{
				player.controller.SetInitialPositionOffset({placement->x, placement->y, placement->z});
				SetInitialYaw(placement->yawDegrees);
			}
			ensemble.EnsureSlots(prepared.size());
			for (size_t index = 0; index < prepared.size(); ++index)
				ensemble.InstallFollower(index, std::move(prepared[index]));
			ensembleNotice.clear();
			RefreshFormationView();
		}

		MotionPlayer* PlayerForActor(void* actor)
		{
			if (actor && actor == player.controller.targetActor) return &player;
			for (const auto& follower : ensemble.Followers())
				if (follower.player && actor && actor == follower.player->controller.targetActor) return follower.player.get();
			return nullptr;
		}

		MotionPlayer* TrackForSlot(int index)
		{
			if (index == 0) return &player;
			const auto& followers = ensemble.Followers();
			return index > 0 && static_cast<size_t>(index - 1) < followers.size()
				? followers[index - 1].player.get() : nullptr;
		}

		void RefreshFormationView()
		{
			const auto* motion = CurrentMotion();
			StageFormation next;
			next.actorEpoch = sceneActorRegistry.Epoch();
			next.available = !sceneActorRegistry.Entries().empty();
			next.verified = next.available && !ensembleRestoreUnconfirmed;
			next.active = ensemble.HasFollowers();
			next.isGroupSong = motion && motion->isGroup;
			next.trackPositionCount = next.isGroupSong ? (std::max)(1, motion->positionCount) : 1;
			next.slotCount = (std::max)({1, next.trackPositionCount,
				static_cast<int>(sceneActorRegistry.Entries().size()), static_cast<int>(ensemble.Followers().size() + 1)});
			next.selectedSlotIndex = std::clamp(formation.selectedSlotIndex, 0, next.slotCount - 1);
			next.notice = ensembleNotice;
			next.slots.resize(static_cast<size_t>(next.slotCount));
			for (int i = 0; i < next.slotCount; ++i)
			{
				auto& slot = next.slots[i];
				slot.slotIndex = i;
				slot.isOverflow = i >= next.trackPositionCount;
				const auto* track = TrackForSlot(i);
				if (!track) continue;
				const auto& ctrl = track->controller;
				const auto* entry = sceneActorRegistry.Find(ctrl.targetActor);
				if (!entry) continue;
				slot.actorToken = entry->token;
				slot.actorInstanceId = entry->instanceId;
				slot.character = entry->character;
				slot.displayName = entry->displayName;
				slot.shortName = entry->character;
				slot.occupied = true;
				slot.offset = ctrl.initialPositionOffset;
				slot.yawDegrees = ctrl.initialYawDegrees;
				slot.facialWeights = ctrl.facialWeights;
				slot.sourceSlotIndex = i == 0 ? primarySourceIndex : ensemble.Followers()[i - 1].sourceSlotIndex;
				slot.placementDirty = i < static_cast<int>(formation.slots.size()) &&
					formation.slots[i].actorToken == slot.actorToken && formation.slots[i].placementDirty;
				slot.physicsBackend = i == 0 ? (physicsMonitor.actual == 2 ? "native" : physicsMonitor.actual == 1 ? "fallback" : "off")
					: static_cast<size_t>(i - 1) < followerPhysicsStatus.size() ? followerPhysicsStatus[i - 1] : "";
			}
			const auto sameSlot = [](const StageSlotState& a, const StageSlotState& b) {
				return a.actorToken == b.actorToken && a.actorInstanceId == b.actorInstanceId &&
					a.sourceSlotIndex == b.sourceSlotIndex && a.offset.x == b.offset.x && a.offset.y == b.offset.y &&
					a.offset.z == b.offset.z && a.yawDegrees == b.yawDegrees && a.placementDirty == b.placementDirty &&
					a.facialWeights.overall == b.facialWeights.overall && a.facialWeights.brow == b.facialWeights.brow &&
					a.facialWeights.eye == b.facialWeights.eye && a.facialWeights.mouth == b.facialWeights.mouth;
			};
			const bool changed = next.actorEpoch != formation.actorEpoch || next.active != formation.active ||
				next.verified != formation.verified || next.trackPositionCount != formation.trackPositionCount ||
				next.isGroupSong != formation.isGroupSong || next.selectedSlotIndex != formation.selectedSlotIndex ||
				!std::equal(next.slots.begin(), next.slots.end(), formation.slots.begin(), formation.slots.end(), sameSlot);
			next.revision = formation.revision + static_cast<uint64_t>(changed);
			formation = std::move(next);
		}

		bool HasSlot(int index) const noexcept
		{
			return index >= 0 && static_cast<size_t>(index) < formation.slots.size();
		}

		bool SelectSlot(int index)
		{
			if (!HasSlot(index)) return false;
			if (formation.selectedSlotIndex != index)
			{
				formation.selectedSlotIndex = index;
				++formation.revision;
			}
			return true;
		}

		bool SetSlotOffset(int index, const Vector3& offset, float yaw)
		{
			if (!HasSlot(index) || !CameraFinite(offset) || !std::isfinite(yaw)) return false;
			if (index == 0)
			{
				if (!player.controller.SetInitialPositionOffset(offset) || !SetInitialYaw(yaw)) return false;
			}
			else
			{
				const auto& followers = ensemble.Followers();
				const auto at = static_cast<size_t>(index - 1);
				if (at >= followers.size()) return false;
				const auto& slot = followers[at];
				if (!ensemble.SetPosition(at, slot.actorToken, formation.actorEpoch, slot.bindingGeneration, offset, sceneActorRegistry) ||
					!ensemble.SetYaw(at, slot.actorToken, formation.actorEpoch, slot.bindingGeneration, yaw, sceneActorRegistry))
					return false;
			}
			formation.slots[index].placementDirty = true;
			RefreshFormationView();
			return true;
		}

		bool ResetSlotOffset(int index)
		{
			if (!HasSlot(index)) return false;
			const auto* motion = CurrentMotion();
			if (index == 0 && motion && motion->isGroup)
				if (const auto* placement = GroupPosition(*motion, 0))
					return SetSlotOffset(0, {placement->x, placement->y, placement->z}, placement->yawDegrees);
			return SetSlotOffset(index, ComputeDefaultSlotOffset(motion, index, {}, formation.slots),
				ComputeDefaultSlotYaw(motion, index));
		}

		bool SaveSlotOffset(int index)
		{
			if (!HasSlot(index) || !formation.slots[index].occupied) return false;
			const auto* motion = CurrentMotion();
			const auto& slot = formation.slots[index];
			if (motion && motion->isGroup && !motion->externalFolder && index < motion->positionCount)
			{
				std::string error;
				if (!UpdateTrackInfoJsonPositionPlacement(MotionPathFromUtf8(motion->dir), index + 1,
					slot.offset.x, slot.offset.y, slot.offset.z, slot.yawDegrees, error))
				{
					LogWarn("[GakuMotion][Formation] Cannot save position: " + error);
					return false;
				}
				BeginLibraryRefresh();
			}
			else if (index != 0 || !SaveInitialPosition()) return false;
			formation.slots[index].placementDirty = false;
			++formation.revision;
			return true;
		}

		bool SwapGroupedActors(int from, int to)
		{
			const auto& motion = loadedMotionEntry;
			const auto epoch = formation.actorEpoch;
			const auto layout = formation.slots;
			if (!layout[from].occupied || !layout[to].occupied || layout[from].isOverflow || layout[to].isOverflow)
				return false;
			const auto actorFrom = [&](int slot) { return slot == from ? to : slot == to ? from : slot; };
			const auto& nextPrimary = layout[actorFrom(0)];
			void* primaryActor = sceneActorRegistry.Resolve(nextPrimary.actorToken, epoch);
			if (!primaryActor) return false;

			std::vector<std::pair<size_t, EnsembleRuntime::Follower>> prepared;
			for (int index = 1; index < formation.slotCount; ++index)
			{
				const int originSlot = actorFrom(index);
				const auto& origin = layout[originSlot];
				if (!origin.occupied) continue;
				const auto& destination = layout[index];
				const auto followerIndex = static_cast<size_t>(index - 1);
				const auto& existing = ensemble.Followers()[followerIndex];
				const auto source = GroupSource(motion, destination.sourceSlotIndex);
				void* actor = sceneActorRegistry.Resolve(origin.actorToken, epoch);
				EnsembleRuntime::Follower follower;
				if (!ensemble.PrepareFollower(follower, origin.actorToken, actor, source,
					existing.offsetSeconds, player, globalOverrides, masterOverridesEnabled, primaryActor))
					return false;
				follower.sourceSlotIndex = destination.sourceSlotIndex;
				follower.player->controller.SetInitialPositionOffset(destination.offset);
				follower.player->controller.SetInitialYawDegrees(destination.yawDegrees);
				follower.player->controller.facialWeights = origin.facialWeights;
				prepared.emplace_back(followerIndex, std::move(follower));
			}
			if (player.controller.targetActor != primaryActor)
			{
				SetTargetActor(primaryActor);
				if (player.controller.targetActor != primaryActor) return false;
			}
			else if (!ensemble.ClearAll(sceneActorRegistry))
			{
				ensembleRestoreUnconfirmed = true;
				return false;
			}
			player.controller.facialWeights = nextPrimary.facialWeights;
			player.controller.SetInitialPositionOffset(layout.front().offset);
			SetInitialYaw(layout.front().yawDegrees);
			for (auto& [index, follower] : prepared)
			{
				ensemble.EnsureSlots(index + 1);
				ensemble.InstallFollower(index, std::move(follower));
			}
			groupedPrimaryToken = nextPrimary.actorToken;
			++injectionSession;
			RefreshFormationView();
			return true;
		}

		bool SwapSlots(int from, int to)
		{
			if (!HasSlot(from) || !HasSlot(to) || from == to || ensembleRestoreUnconfirmed ||
				player.state == PlaybackState::Playing || player.state == PlaybackState::Paused) return false;
			if (loadedMotionEntry.isGroup && formation.slots[from].occupied && formation.slots[to].occupied)
				return SwapGroupedActors(from, to);
			if (from == 0 || to == 0) return false;
			if (!formation.slots[from].occupied) std::swap(from, to);
			if (!formation.slots[from].occupied) return false;
			if (!ensemble.SwapFollowerSlots(static_cast<size_t>(from - 1), static_cast<size_t>(to - 1),
				sceneActorRegistry))
			{
				if (ensemble.RestoreUnconfirmed()) ensembleRestoreUnconfirmed = true;
				return false;
			}
			++injectionSession;
			RefreshFormationView();
			return true;
		}

		bool SetSlotSource(int index, int source)
		{
			const auto* motion = CurrentMotion();
			if (!HasSlot(index) || !motion || !motion->isGroup || source < 0 || source >= motion->positionCount ||
				player.state == PlaybackState::Playing || player.state == PlaybackState::Paused) return false;

			const auto entry = GroupSource(*motion, source);
			if (entry.dir.empty()) return false;
			if (index == 0)
			{
				if (source == primarySourceIndex) return true;
				const bool stopped = player.state == PlaybackState::Stopped;
				if (!player.LoadMotion(motion->dir, entry.dir)) return false;
				player.timing = entry.timing;
				player.cameraSourceDuration = camera.track.frames.empty() ? 0.0f :
					static_cast<float>(camera.track.frames.size()) / camera.track.fps;
				if (stopped) player.state = PlaybackState::Stopped;
				primarySourceIndex = source;
				++loadedMotionGeneration;
				groupedMotionGeneration = loadedMotionGeneration; // Preserve the other slots.
				RefreshFormationView();
				return true;
			}
			const auto slot = static_cast<size_t>(index - 1);
			const auto& followers = ensemble.Followers();
			if (slot >= followers.size() || !followers[slot].player) return false;
			const auto& follower = followers[slot];
			const auto placement = formation.slots[index];
			if (!ensemble.Set(slot, follower.actorToken, formation.actorEpoch, entry, follower.offsetSeconds,
				sceneActorRegistry, player, globalOverrides, masterOverridesEnabled, nullptr, source))
			{
				if (ensemble.RestoreUnconfirmed()) ensembleRestoreUnconfirmed = true;
				return false;
			}
			auto& updated = *ensemble.Followers()[slot].player;
			updated.controller.SetInitialPositionOffset(placement.offset);
			updated.controller.SetInitialYawDegrees(placement.yawDegrees);
			updated.controller.facialWeights = placement.facialWeights;
			++injectionSession;
			RefreshFormationView();
			return true;
		}

		bool SetSlotFacialWeights(int slot, const FacialWeights& weights)
		{
			auto* track = TrackForSlot(slot);
			const auto valid = [](float value) { return std::isfinite(value) && value >= 0.0f && value <= 2.0f; };
			if (!track || !valid(weights.overall) || !valid(weights.brow) || !valid(weights.eye) || !valid(weights.mouth))
				return false;
			track->controller.facialWeights = weights;
			RefreshFormationView();
			return true;
		}
