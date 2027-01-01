// Included inside Core. Unified multi-actor StageFormation management,
// anchor capture/updates, slot swapping/offsets/source reuse, and track
// synchronization across single-actor and multi-actor sessions.

		bool HasSlot(int slotIndex) const noexcept
		{
			return slotIndex >= 0 && slotIndex < static_cast<int>(formation.slots.size());
		}

		MotionPlayer* PlayerForActor(void* actor)
		{
			if (!actor) return nullptr;
			if (!formation.active)
			{
				return IsTargetActor(actor) ? &player : nullptr;
			}
			const int idx = SlotIndexForActor(actor);
			return idx >= 0 ? TrackForSlot(idx) : nullptr;
		}

		bool IsPerformanceActor(void* actor) { return PlayerForActor(actor) != nullptr; }

		int SlotIndexForActor(void* actor) const noexcept
		{
			if (!actor) return -1;
			const auto* found = sceneActorRegistry.Find(actor);
			if (!found || found->token == 0) return -1;
			return formation.FindSlotIndexByToken(found->token);
		}

		MotionPlayer* TrackForSlot(int slotIndex) noexcept
		{
			if (!HasSlot(slotIndex)) return nullptr;
			const auto& slot = formation.slots[static_cast<size_t>(slotIndex)];
			if (!slot.occupied || slot.actorToken == 0) return nullptr;
			if (!formation.active)
			{
				return player.controller.targetActor == sceneActorRegistry.Resolve(slot.actorToken, formation.actorEpoch)
					       ? &player
					       : nullptr;
			}
			auto it = formationTracks.find(slot.actorToken);
			return it != formationTracks.end() ? it->second.get() : nullptr;
		}

		void SyncSelectedFacialWeightsFromPlayer() noexcept
		{
			if (!playerFacialWeightsBaselineInit)
			{
				lastSyncedPlayerFacialWeights = player.controller.facialWeights;
				playerFacialWeightsBaselineInit = true;
				return;
			}
			const auto sameWeights = [](const FacialWeights& a, const FacialWeights& b) noexcept
			{
				auto eq = [](float x, float y) noexcept
				{
					return (std::isnan(x) && std::isnan(y)) || x == y;
				};
				return eq(a.overall, b.overall) && eq(a.brow, b.brow) &&
					eq(a.eye, b.eye) && eq(a.mouth, b.mouth);
			};
			if (sameWeights(player.controller.facialWeights, lastSyncedPlayerFacialWeights))
			{
				return;
			}
			lastSyncedPlayerFacialWeights = player.controller.facialWeights;
			if (auto* sel = formation.SelectedSlot(); sel && sel->occupied && sel->actorToken != 0)
			{
				sel->facialWeights = lastSyncedPlayerFacialWeights;
				auto& cust = actorCustomizations[sel->actorToken];
				cust.facialWeights = lastSyncedPlayerFacialWeights;
				cust.facialCustomized = true;
				if (auto it = formationTracks.find(sel->actorToken); it != formationTracks.end() && it->second)
				{
					it->second->controller.facialWeights = lastSyncedPlayerFacialWeights;
				}
			}
		}

		void SyncPlayerFacialAndOverridesToSelectedSlot() noexcept
		{
			if (const auto* sel = formation.SelectedSlot(); sel && sel->occupied && sel->actorToken != 0)
			{
				const auto custIt = actorCustomizations.find(sel->actorToken);
				const FacialWeights targetWeights = (custIt != actorCustomizations.end())
					                                    ? custIt->second.facialWeights
					                                    : sel->facialWeights;
				player.controller.facialWeights = targetWeights;
				lastSyncedPlayerFacialWeights = targetWeights;
				playerFacialWeightsBaselineInit = true;

				if (custIt != actorCustomizations.end())
				{
					motionOverrides = custIt->second.actorMotionOverrides;
					BoneOverrideSet::BuildEffective(globalOverrides, motionOverrides,
					                                masterOverridesEnabled, effectiveOverrides);
				}
				else
				{
					motionOverrides.Clear();
					BoneOverrideSet::BuildEffective(globalOverrides, motionOverrides,
					                                masterOverridesEnabled, effectiveOverrides);
				}
				return;
			}
			player.controller.facialWeights = defaultFacialWeights;
			lastSyncedPlayerFacialWeights = defaultFacialWeights;
			playerFacialWeightsBaselineInit = true;
			motionOverrides.Clear();
			BoneOverrideSet::BuildEffective(globalOverrides, motionOverrides,
			                                masterOverridesEnabled, effectiveOverrides);
		}

		FacialWeights ResolveSavedFacialWeightsForCharacter(const std::string& character) const
		{
			if (!character.empty())
			{
				if (const auto it = facialWeightsByCharacter.find(character); it != facialWeightsByCharacter.end())
				{
					return it->second;
				}
			}
			return defaultFacialWeights;
		}

		void UpdateFormationDuration() noexcept
		{
			float maxDur = 0.0f;
			for (const auto& kv : formationTracks)
			{
				if (kv.second)
				{
					maxDur = (std::max)(maxDur, kv.second->TimelineDuration());
				}
			}
			player.additionalPerformanceDuration = maxDur;
		}

		void CaptureFormationAnchorFromScene(const std::vector<SceneActorEntry>& eligible)
		{
			void* candidate = nullptr;
			if (!formation.slots.empty() && formation.slots[0].occupied && formation.slots[0].actorToken != 0)
			{
				candidate = sceneActorRegistry.Resolve(formation.slots[0].actorToken, formation.actorEpoch);
			}
			if (!candidate && !eligible.empty())
			{
				candidate = eligible.front().actor;
			}
			if (!candidate)
			{
				formationAnchorActor = nullptr;
				formationAnchorCaptured = false;
				formationAnchorPos = {};
				formationAnchorRot = Quaternion::Identity();
				return;
			}
			formationAnchorActor = candidate;
			RefreshFormationAnchorPose();
		}

		void RefreshFormationAnchorPose() noexcept
		{
			if (!formationAnchorActor) return;
			const auto* entry = sceneActorRegistry.Find(formationAnchorActor);
			if (!entry) return;
			if (player.controller.fnCanDriveActor && !player.controller.fnCanDriveActor(formationAnchorActor)) return;
			if (!player.controller.fnGetComponentTransform || !player.controller.fnGetWorldPosition ||
				!player.controller.fnGetWorldRotation)
			{
				return;
			}
			void* tr = player.controller.fnGetComponentTransform(formationAnchorActor);
			if (!tr) return;
			float pos[3]{0.0f, 0.0f, 0.0f};
			float rot[4]{0.0f, 0.0f, 0.0f, 1.0f};
			player.controller.fnGetWorldPosition(tr, pos);
			player.controller.fnGetWorldRotation(tr, rot);
			const Vector3 nextPos(pos[0], pos[1], pos[2]);
			const Quaternion nextRot(rot[0], rot[1], rot[2], rot[3]);
			const float n2 = nextRot.x * nextRot.x + nextRot.y * nextRot.y + nextRot.z * nextRot.z + nextRot.w * nextRot.w;
			if (std::isfinite(nextPos.x) && std::isfinite(nextPos.y) && std::isfinite(nextPos.z) &&
				std::isfinite(n2) && n2 > 1e-8f)
			{
				formationAnchorPos = nextPos;
				formationAnchorRot = nextRot.Normalized();
				formationAnchorCaptured = true;
			}
		}

		void EnsureActorCustomizationInitialized(StageSlotState& slot, const MotionEntry* motion)
		{
			if (!slot.occupied || slot.actorToken == 0)
			{
				slot.hasActorBoneOverrides = false;
				return;
			}
			auto& cust = actorCustomizations[slot.actorToken];
			if (!cust.facialCustomized)
			{
				cust.facialWeights = ResolveSavedFacialWeightsForCharacter(slot.character);
			}
			slot.facialWeights = cust.facialWeights;

			const std::string slotDir = motion
				                            ? motion->SlotDirectory(slot.sourceSlotIndex + 1)
				                            : (!player.currentMotionDir.empty()
					                               ? ResolveMotionSlotDirectory(player.currentMotionDir, slot.sourceSlotIndex + 1)
					                               : std::string());
			if (!cust.overridesLoaded || cust.loadedSlotDir != slotDir)
			{
				cust.actorMotionOverrides.Clear();
				if (!slotDir.empty())
				{
					const std::string overridePath = slotDir + "/bone_overrides.json";
					std::error_code ec;
					if (std::filesystem::exists(MotionPathFromUtf8(overridePath), ec) && !ec)
					{
						cust.actorMotionOverrides.LoadFromFile(overridePath);
					}
				}
				cust.loadedSlotDir = slotDir;
				cust.overridesLoaded = true;
			}
			BoneOverrideSet::BuildEffective(globalOverrides, cust.actorMotionOverrides,
			                                masterOverridesEnabled, cust.effectiveOverrides);
			slot.hasActorBoneOverrides = !cust.actorMotionOverrides.Empty();
		}

		void RebuildSlotActorOverrides(StageSlotState& slot)
		{
			if (!slot.occupied || slot.actorToken == 0)
			{
				slot.hasActorBoneOverrides = false;
				return;
			}
			auto& cust = actorCustomizations[slot.actorToken];
			BoneOverrideSet::BuildEffective(globalOverrides, cust.actorMotionOverrides,
			                                masterOverridesEnabled, cust.effectiveOverrides);
			slot.hasActorBoneOverrides = !cust.actorMotionOverrides.Empty();
			if (auto it = formationTracks.find(slot.actorToken); it != formationTracks.end() && it->second)
			{
				it->second->controller.SetBoneOverrides(&cust.effectiveOverrides);
			}
		}

		// Choices are scoped to the verified roster and the current master song.
		void CheckTrackSession()
		{
			if (choiceEpoch == sceneActorRegistry.Epoch() && choiceSong == loadedMotionKey) return;
			if (choiceSong != loadedMotionKey) trackChoices.clear();
			else std::erase_if(trackChoices, [&](const auto& pair) {
				return !sceneActorRegistry.Resolve(pair.first, sceneActorRegistry.Epoch());
			});
			choiceEpoch = sceneActorRegistry.Epoch();
			choiceSong = loadedMotionKey;
		}

		bool ApplySecondaryTrack(int index, const std::string& motion, bool alignOnly, bool autoAssign = false)
		{
			if (!formation.active || index <= 0 || !HasSlot(index) || player.state == PlaybackState::Stopped)
				return false;
			const auto& anchor = formation.slots.front();
			const auto& slot = formation.slots[index];
			const auto* song = CurrentMotion();
			if (!anchor.occupied || !slot.occupied || !song || song->name != loadedMotionKey) return false;
			if (!alignOnly)
			{
				// A selection must never replace a manual binding or move it again.
				if (HasMotionBinding(slot.actorToken)) return true;
				if (!BindPanelTrack(slot.actorToken, {motion, 0, false})) return false;
				// Automatic track assignment must not overwrite an inherited position.
				// The explicit alignOnly action remains available.
				if (handoffOrigins.contains(slot.actorToken) || (!motion.empty() && !autoAssign)) return true;
			}
			const auto position = [&](int source) {
				return std::find_if(song->positions.begin(), song->positions.end(),
					[source](const auto& p) { return p.slot == source + 1; });
			};
			const auto origin = position(anchor.sourceSlotIndex);
			const auto target = position(slot.sourceSlotIndex);
			if (origin == song->positions.end() || target == song->positions.end())
            {
                // Independent clips need live actor transforms before we can use their VMD origins.
                if (autoAssign && !alignOnly && !motion.empty())
                    trackChoices.at(slot.actorToken).placement = {slot.actorToken, formation.actorEpoch,
                        loadedMotionGeneration, injectionSession, index,
                        std::chrono::steady_clock::now() + std::chrono::seconds(3)};
                return !alignOnly;
            }
			const float yaw = anchor.yawDegrees - origin->yawDegrees;
			const float angle = yaw * 0.01745329252f;
			const float x = target->x - origin->x, z = target->z - origin->z;
			return SetSlotOffset(index, {anchor.offset.x + x * std::cos(angle) + z * std::sin(angle),
				anchor.offset.y + target->y - origin->y,
				anchor.offset.z + z * std::cos(angle) - x * std::sin(angle)}, yaw + target->yawDegrees);
		}

		bool BindEditorTrack(uint64_t token, TrackChoice next)
		{
			const bool preview = !next.detached && player.state == PlaybackState::Stopped;
			if (preview && (!player.clip.total_frames || !PrepareInjection())) return false;
			if (!BindPanelTrack(token, next)) return false;
			if (preview && player.state == PlaybackState::Stopped)
			{
				stageStoppedByTransport = false;
				player.Seek(0.f);
				SyncFormationTracksToPlayer();
			}
			return !preview || player.state != PlaybackState::Stopped;
		}

		bool BindPanelTrack(uint64_t token, TrackChoice next)
		{
			CheckTrackSession();
			const int index = formation.FindSlotIndexByToken(token);
			if (!formation.active || !HasSlot(index) || !formation.slots[index].occupied ||
				!sceneActorRegistry.Resolve(token, formation.actorEpoch) || loadedMotionKey.empty() ||
				!std::isfinite(next.delay) || std::abs(next.delay)>60) return false;
			const auto& slot = formation.slots[index];
			if (next.detached)
			{
				auto it = formationTracks.find(token);
				if (it == formationTracks.end() || formationTracks.size()<2 || index==0) return false;
				if (it->second)
				{
					auto& ctrl = it->second->controller;
					if (!ctrl.bindings.empty())
					{
						const auto result=ctrl.RestoreForCapture();
						if (!result.bodyConfirmed || !result.faceConfirmed || !result.gazeConfirmed) return false;
					}
					it->second->Stop();
					ctrl.DiscardBindings();
				}
				formationTracks.erase(it);
				trackChoices[token] = next;
			}
			else
			{
				const auto old = trackChoices.find(token);
				const bool had = old!=trackChoices.end();
				const TrackChoice previous = had ? old->second : TrackChoice{};
				if (index > 0 && !next.motion.empty() && next.motion == loadedMotionKey) return false;
				if (!next.motion.empty()) {
					const auto entry = std::find_if(motions.begin(), motions.end(),
						[&](const auto& value){ return value.name == next.motion; });
					if (entry == motions.end()) return false;
					if (!entry->isGroup && std::any_of(trackChoices.begin(), trackChoices.end(),
						[&](const auto& pair){ return pair.first != token && !pair.second.detached &&
							pair.second.motion == next.motion; })) return false;
				}
				// Slot one owns audio, camera and transport. Keep explicit secondary
				// choices across this switch only, never across ordinary library loads.
				if (index==0 && !next.motion.empty() && next.motion!=loadedMotionKey) {
					const int master=FindPlaylistIndex(motions,next.motion);
					if (master<0) return false;
					const auto prior=trackChoices;
					choiceSong=next.motion;
					trackChoices[token]={"",next.delay,false};
					const bool preview=player.state!=PlaybackState::Playing && player.state!=PlaybackState::Paused;
					if (!SelectMotionByIndex(master,false,preview)) {
						choiceSong=loadedMotionKey;
						trackChoices=prior;
						return false;
					}
					return HasMotionBinding(token);
				}
				trackChoices[token]=next;
				if (!ConfigureFormationTrackForSlot(slot,CurrentMotion(),false))
				{
					if (had) trackChoices[token]=previous;
					else trackChoices.erase(token);
					if (previous.detached) formationTracks.erase(token);
					return false;
				}
			}
			UpdateFormationDuration();
			++formation.revision;
			return true;
		}

		bool ConfigureFormationTrackForSlot(const StageSlotState& slot, const MotionEntry* motion, bool forceReloadClip)
		{
			if (!formation.active || !slot.occupied || slot.actorToken == 0) return false;
			void* actor = sceneActorRegistry.Resolve(slot.actorToken, formation.actorEpoch);
			if (!actor) return false;

			CheckTrackSession();
			auto choice = trackChoices.find(slot.actorToken);
			auto release = [&]() {
				auto it = formationTracks.find(slot.actorToken);
				if (it != formationTracks.end()) {
					if (it->second) {
						it->second->Stop();
						it->second->controller.DiscardBindings();
					}
					formationTracks.erase(it);
				}
				return false;
			};
			if (choice!=trackChoices.end() && choice->second.detached) return release();
			bool alternate=false;
			if (choice!=trackChoices.end() && !choice->second.motion.empty())
			{
				const auto entry=std::find_if(motions.begin(),motions.end(),
					[&](const auto& m){return m.name==choice->second.motion;});
				if (entry==motions.end()) { trackChoices.erase(choice); choice=trackChoices.end(); }
				else { motion=&*entry; alternate=true; }
			}
			// Roster discovery never opts a secondary position into playback.
			if (slot.slotIndex > 0 && choice == trackChoices.end()) return release();
			const int targetSlot1Based = alternate && !motion->isGroup ? 1 : slot.slotIndex + 1;
			if (targetSlot1Based > 1 && (!motion || !motion->isGroup ||
				targetSlot1Based > motion->positionCount)) return forceReloadClip ? release() : false;
			auto& trackPtr = formationTracks[slot.actorToken];
			const bool newlyCreated = !trackPtr;
			if (!trackPtr)
			{
				trackPtr = std::make_unique<MotionPlayer>();
			}
			MotionPlayer* track = trackPtr.get();
			track->controller.CopyRuntimeConfigurationFrom(player.controller);
			track->audioSourceDuration = 0.0f;
			track->cameraSourceDuration = 0.0f;
			track->fnPlayAudio = nullptr;
			track->fnPauseAudio = nullptr;
			track->fnStopAudio = nullptr;
			track->fnResumeAudio = nullptr;
			track->fnSeekAudio = nullptr;
			track->fnSeekPausedAudio = nullptr;
			track->fnGetAudioTime = nullptr;
			track->fnObserveAudio = nullptr;
			track->fnObserveAudioWithTime = nullptr;

			const std::string trackDir = motion ? motion->dir : player.currentMotionDir;
			bool loadedSlotClip = false;
			if (!trackDir.empty() &&
				(forceReloadClip || newlyCreated || track->currentMotionDir != trackDir ||
				 track->currentMotionSlot != targetSlot1Based || track->clip.total_frames == 0))
			{
				if (track->LoadMotionSlot(trackDir, targetSlot1Based))
				{
					loadedSlotClip = true;
				}
				else
				{
					if (newlyCreated || forceReloadClip) return release();
					return false;
				}
				track->audioSourceDuration = 0.0f;
				track->cameraSourceDuration = 0.0f;
				if (const auto auxPath = track->SlotAuxReplayPath(); !auxPath.empty())
				{
					std::error_code auxEc;
					if (std::filesystem::exists(MotionPathFromUtf8(auxPath), auxEc) && !auxEc)
						track->controller.LoadAuxGroundTruth(auxPath);
				}
			}
			if (motion)
			{
				track->timing = ResolveSlotPerformanceTiming(motion, targetSlot1Based, alternate ? motion->timing : player.timing);
				if (choice!=trackChoices.end()) {
					track->timing.motion.offsetSeconds += choice->second.delay;
					track->timing.facial.offsetSeconds += choice->second.delay;
				}
			}
			else if (!loadedSlotClip && track->currentMotionDir.empty())
			{
				track->timing = player.timing;
			}
			track->controller.SetTargetActor(actor);
			ApplyActorRestBaseline(slot.actorToken, slot.actorInstanceId, track->controller, actor);
			RefreshStagePlacementAnchor();
			Vector3 effAnchorPos{};
			Quaternion effAnchorRot = Quaternion::Identity();
			if (ResolveEffectiveStageAnchor(effAnchorPos, effAnchorRot))
			{
				track->controller.SetReferenceAnchor(effAnchorPos, effAnchorRot);
			}
			else
			{
				track->controller.ClearReferenceAnchor();
			}
			track->controller.SetInitialPositionOffset(slot.offset);
			track->controller.SetPlacementYawDegrees(slot.yawDegrees);
			if (auto it = actorCustomizations.find(slot.actorToken); it != actorCustomizations.end())
			{
				track->controller.facialWeights = it->second.facialWeights;
				track->controller.SetBoneOverrides(&it->second.effectiveOverrides);
			}
			track->SyncClockState(player.currentTime);
			track->state = player.state;
			return true;
		}

		void SyncFormationTracksToPlayer(bool includeScrubbing = false)
		{
			for (auto& kv : formationTracks)
			{
				if (!kv.second) continue;
				kv.second->SyncClockState(player.currentTime);
				kv.second->state = player.state;
				kv.second->SetPlaybackSpeed(player.playbackSpeedMultiplier);
				if (includeScrubbing) kv.second->scrubbing = player.scrubbing;
			}
		}

		void CaptureActorRestBaseline(uint64_t token, int32_t instanceId, const IdolController& controller, void* actor)
		{
			if (!token || !actor) return;
			const auto bindIt = controller.bindings.find(actor);
			if (bindIt == controller.bindings.end()) return;
			const auto& b = bindIt->second;
			if (!b.bindPoseCaptured || b.boundBoneCount == 0 || !b.rootTransform) return;

			if (const auto existing = actorRestBaselines.find(token); existing != actorRestBaselines.end() &&
				existing->second && existing->second->actor == actor && existing->second->instanceId == instanceId &&
				existing->second->rootTransform == b.rootTransform)
			{
				return;
			}
			auto baseline = std::make_shared<RestPoseBaseline>();
			baseline->actor = actor;
			baseline->instanceId = instanceId;
			baseline->rootTransform = b.rootTransform;
			baseline->restRootPos = b.restRootPos;
			baseline->placementRestRootLocal = b.placementRestRootLocal;
			baseline->placementRestRootCaptured = b.placementRestRootCaptured;
			baseline->groundLift = b.groundLift;
			baseline->boundBoneCount = b.boundBoneCount;
			baseline->boneHids = b.boneHids;
			baseline->restRotations = b.restRotations;
			baseline->restLocals = b.restLocals;
			actorRestBaselines[token] = std::move(baseline);
		}

		void ApplyActorRestBaseline(uint64_t token, int32_t instanceId, IdolController& controller, void* actor) const
		{
			if (!token || !actor)
			{
				controller.restBaseline.reset();
				return;
			}
			const auto it = actorRestBaselines.find(token);
			if (it != actorRestBaselines.end() && it->second &&
				it->second->actor == actor && it->second->instanceId == instanceId)
			{
				controller.restBaseline = it->second;
			}
			else
			{
				controller.restBaseline.reset();
			}
		}

		void PruneActorStateCaches()
		{
			for (auto it = actorRestBaselines.begin(); it != actorRestBaselines.end();)
			{
				const auto* entry = sceneActorRegistry.FindByToken(it->first);
				if (!entry || !it->second || entry->actor != it->second->actor || entry->instanceId != it->second->instanceId)
				{
					it = actorRestBaselines.erase(it);
				}
				else
				{
					++it;
				}
			}
			for (auto it = slotProbeMissStreak.begin(); it != slotProbeMissStreak.end();)
			{
				if (!sceneActorRegistry.FindByToken(it->first))
				{
					it = slotProbeMissStreak.erase(it);
				}
				else
				{
					++it;
				}
			}
		}

		std::vector<SceneActorEntry> CollectDrivableSceneActors() const
		{
			std::vector<SceneActorEntry> drivable;
			for (const auto& entry : sceneActorRegistry.Entries())
			{
				if (!entry.actor) continue;
				if (player.controller.fnCanDriveActor && !player.controller.fnCanDriveActor(entry.actor)) continue;
				drivable.push_back(entry);
			}
			return drivable;
		}

		std::vector<SceneActorEntry> CollectEnsembleEligibleActors(const std::vector<SceneActorEntry>& drivable) const
		{
			std::vector<SceneActorEntry> eligible;
			for (const auto& entry : drivable)
			{
				if (fnEnsembleActorEligible && !fnEnsembleActorEligible(entry.actor)) continue;
				eligible.push_back(entry);
			}
			return eligible;
		}

		std::vector<SceneActorEntry> CollectEligibleSceneActors() const
		{
			const auto drivable = CollectDrivableSceneActors();
			auto eligible = CollectEnsembleEligibleActors(drivable);
			return !eligible.empty() ? eligible : drivable;
		}

		std::vector<SceneActorEntry> CollectEnsembleEligibleWithSlotGrace(
			const std::unordered_map<uint64_t, SceneActorEntry>& drivableByToken,
			const std::vector<SceneActorEntry>& ensembleEligible)
		{
			if (!fnEnsembleActorEligible)
			{
				slotProbeMissStreak.clear();
				return ensembleEligible;
			}
			std::unordered_set<uint64_t> eligibleTokens;
			eligibleTokens.reserve(ensembleEligible.size());
			for (const auto& item : ensembleEligible)
			{
				eligibleTokens.insert(item.token);
				slotProbeMissStreak.erase(item.token);
			}
			for (auto it = slotProbeMissStreak.begin(); it != slotProbeMissStreak.end();)
			{
				if (drivableByToken.find(it->first) == drivableByToken.end())
				{
					it = slotProbeMissStreak.erase(it);
				}
				else
				{
					++it;
				}
			}

			std::vector<SceneActorEntry> result = ensembleEligible;
			// Global ensembleProbeMissStreak handles < 2 eligible actors; per-slot grace handles
			// surviving extra-actor misses while >= 2 actors (e.g. native slots) keep formation active.
			if (!formation.active || ensembleEligible.size() < 2)
			{
				return result;
			}
			for (const auto& slot : formation.slots)
			{
				if (!slot.occupied || slot.actorToken == 0 || eligibleTokens.count(slot.actorToken)) continue;
				const auto drivableIt = drivableByToken.find(slot.actorToken);
				if (drivableIt == drivableByToken.end() ||
					drivableIt->second.instanceId != slot.actorInstanceId)
				{
					slotProbeMissStreak.erase(slot.actorToken);
					continue;
				}
				int& misses = slotProbeMissStreak[slot.actorToken];
				if (misses < 5)
				{
					++misses;
					result.push_back(drivableIt->second);
					eligibleTokens.insert(slot.actorToken);
				}
			}
			return result;
		}

		void StopAndReleaseFormationTracks(bool abandonOnly)
		{
			for (auto& kv : formationTracks)
			{
				if (!kv.second) continue;
				if (abandonOnly) kv.second->AbandonScene();
				else
				{
					if (const auto* entry = sceneActorRegistry.FindByToken(kv.first))
					{
						CaptureActorRestBaseline(kv.first, entry->instanceId, kv.second->controller, entry->actor);
					}
					kv.second->Stop();
					kv.second->controller.DiscardBindings();
					kv.second->controller.SetTargetActor(nullptr);
				}
			}
			formationTracks.clear();
		}

		void ApplySlotCustomizationToState(StageSlotState& slot, const MotionEntry* motion)
		{
			EnsureActorCustomizationInitialized(slot, motion);
			if (formation.active)
			{
				ConfigureFormationTrackForSlot(slot, motion, false);
			}
		}

		// Called when loading a new track in SelectMotionByIndex, or initializing with 0..N actors.
		void RebuildFormationForTrack(const MotionEntry* motion, bool sameTrack = false)
		{
			const bool keepPlacement = sameTrack && formation.actorEpoch == sceneActorRegistry.Epoch();
			SyncSelectedFacialWeightsFromPlayer();
			auto drivable = CollectDrivableSceneActors();
			if (formation.newestFirst) std::reverse(drivable.begin(), drivable.end());
			std::unordered_map<uint64_t, SceneActorEntry> drivableByToken;
			for (const auto& item : drivable) drivableByToken[item.token] = item;
			const auto rawEnsembleEligible = CollectEnsembleEligibleActors(drivable);
			const auto ensembleEligible = CollectEnsembleEligibleWithSlotGrace(drivableByToken, rawEnsembleEligible);
			const auto& eligible = !ensembleEligible.empty() ? ensembleEligible : drivable;
			const bool wasActive = formation.active;
			formation.active = ensembleEligible.size() >= 2;
			if (formation.active) ensembleProbeMissStreak = 0;
			else if (drivable.size() < 2) ensembleProbeMissStreak = 0;
			if (!enforceInjectionPolicy)
			{
				formation.available = !eligible.empty();
				formation.verified = !eligible.empty();
			}
			formation.actorEpoch = sceneActorRegistry.Epoch();
			formation.isGroupSong = (motion && motion->isGroup && motion->positionCount >= 2);
			formation.trackPositionCount = formation.isGroupSong ? motion->positionCount : 1;
			formation.slotCount = (std::max)(1, (std::max)(static_cast<int>(eligible.size()), formation.trackPositionCount));

			// Clean up stale secondary tracks from any prior song or solo transition.
			if (!formation.active && wasActive)
			{
				StopAndReleaseFormationTracks(false);
			}
			if (formation.active && !player.controller.bindings.empty())
			{
				if (const auto* entry = sceneActorRegistry.Find(player.controller.currentBinding.actor))
				{
					CaptureActorRestBaseline(entry->token, entry->instanceId, player.controller, entry->actor);
				}
				player.controller.RestoreMute();
				player.controller.DiscardBindings();
			}

			// A newly loaded track must consider the entire cast, including late arrivals.
			if (!keepPlacement && formation.newestFirst && !formation.manualOrder) SortAutomaticSlots();

			// Determine actor ordering: preserve existing slot occupants when they still
			// exist in eligible and fit within [0, slotCount), otherwise compact and fill.
			std::vector<SceneActorEntry> orderedActors(static_cast<size_t>(formation.slotCount));
			std::vector<bool> slotHasActor(static_cast<size_t>(formation.slotCount), false);
			std::unordered_set<uint64_t> assignedTokens;

			for (const auto& prevSlot : formation.slots)
			{
				if (!keepPlacement && formation.newestFirst && !formation.manualOrder) break;
				if (!prevSlot.occupied || prevSlot.actorToken == 0) continue;
				for (const auto& item : eligible)
				{
					if (item.token == prevSlot.actorToken)
					{
						if (prevSlot.slotIndex >= 0 && prevSlot.slotIndex < formation.slotCount &&
							!slotHasActor[static_cast<size_t>(prevSlot.slotIndex)])
						{
							orderedActors[static_cast<size_t>(prevSlot.slotIndex)] = item;
							slotHasActor[static_cast<size_t>(prevSlot.slotIndex)] = true;
							assignedTokens.insert(item.token);
						}
						break;
					}
				}
			}
			for (const auto& item : eligible)
			{
				if (assignedTokens.count(item.token)) continue;
				for (int i = 0; i < formation.slotCount; ++i)
				{
					if (!slotHasActor[static_cast<size_t>(i)])
					{
						orderedActors[static_cast<size_t>(i)] = item;
						slotHasActor[static_cast<size_t>(i)] = true;
						assignedTokens.insert(item.token);
						break;
					}
				}
			}

			std::vector<StageSlotState> nextSlots(static_cast<size_t>(formation.slotCount));
			for (int i = 0; i < formation.slotCount; ++i)
			{
				auto& dst = nextSlots[static_cast<size_t>(i)];
				dst.slotIndex = i;
				dst.isOverflow = formation.isGroupSong ? (i >= formation.trackPositionCount) : false;
				dst.sourceSlotIndex = i;
				dst.offset = ComputeDefaultSlotOffset(motion, i, savedSlot0InitialOffset, nextSlots);
				dst.yawDegrees = ComputeDefaultSlotYaw(motion, i);
				dst.placementDirty = false;
				if (slotHasActor[static_cast<size_t>(i)])
				{
					const auto& item = orderedActors[static_cast<size_t>(i)];
					dst.occupied = true;
					dst.actorToken = item.token;
					dst.actorInstanceId = item.instanceId;
					dst.character = item.character;
					dst.displayName = ResolveSceneActorDisplayName(item);
					dst.shortName = ResolveSceneActorShortName(item);
				}
			}
			// Resolve all defaults first so an edited leading slot never displaces
			// its neighbours. Do not transfer edits to a replacement actor.
			if (keepPlacement)
			{
				for (size_t i = 0; i < nextSlots.size() && i < formation.slots.size(); ++i)
				{
					const auto& prev = formation.slots[i];
					auto& dst = nextSlots[i];
					if (!prev.placementDirty || !prev.occupied || !dst.occupied || prev.slotIndex != dst.slotIndex ||
						prev.actorToken != dst.actorToken || prev.actorInstanceId != dst.actorInstanceId) continue;
					dst.offset = prev.offset;
					dst.yawDegrees = prev.yawDegrees;
					dst.placementDirty = true;
				}
			}
			formation.slots = std::move(nextSlots);

			// Drop actorCustomizations/tracks for actors no longer in the eligible roster.
			for (auto it = formationTracks.begin(); it != formationTracks.end();)
			{
				if (!assignedTokens.count(it->first))
				{
					if (it->second) it->second->AbandonScene();
					it = formationTracks.erase(it);
				}
				else
				{
					++it;
				}
			}
			for (auto it = actorCustomizations.begin(); it != actorCustomizations.end();)
			{
				if (!assignedTokens.count(it->first)) it = actorCustomizations.erase(it);
				else ++it;
			}

			CaptureFormationAnchorFromScene(eligible);
			RefreshStagePlacementAnchor();

			for (auto& kv : actorCustomizations)
			{
				kv.second.overridesLoaded = false;
			}
			for (auto& slot : formation.slots)
			{
				if (!slot.occupied) continue;
				// Reset facialCustomized on track load only if not yet populated?
				// Actually Keep user's explicit unsaved facial tweaks across track switches if actor persisted,
				// OR load saved per-character on first appearance. Since actorCustomizations only created
				// once per actor session, LoadFacialWeights/default populates first time smoothly.
				EnsureActorCustomizationInitialized(slot, motion);
				if (formation.active)
				{
					ConfigureFormationTrackForSlot(slot, motion, /*forceReloadClip=*/true);
				}
			}
			UpdateFormationDuration();

			if (formation.selectedSlotIndex < 0 || formation.selectedSlotIndex >= formation.slotCount)
			{
				formation.selectedSlotIndex = 0;
			}

			// Sync solo controller & selected-slot facade.
			if (!formation.active)
			{
				if (stagePlacementAnchorActive)
				{
					player.controller.SetReferenceAnchor(stagePlacementAnchorPos, stagePlacementAnchorRot);
				}
				else
				{
					player.controller.ClearReferenceAnchor();
				}
				if (eligible.empty())
				{
					player.controller.SetInitialPositionOffset(savedSlot0InitialOffset);
					player.controller.SetPlacementYawDegrees(0.0f);
				}
				else
				{
					const int idx = formation.FindSlotIndexByToken(eligible.front().token);
					if (idx >= 0)
					{
						player.controller.SetTargetActor(eligible.front().actor);
						player.controller.SetInitialPositionOffset(formation.slots[static_cast<size_t>(idx)].offset);
						player.controller.SetPlacementYawDegrees(formation.slots[static_cast<size_t>(idx)].yawDegrees);
					}
				}
			}
			else if (void* anchorTarget = formationAnchorActor ? formationAnchorActor : (!eligible.empty() ? eligible.front().actor : nullptr))
			{
				player.controller.SetTargetActor(anchorTarget);
			}

			SyncPlayerFacialAndOverridesToSelectedSlot();
			if (!formation.active)
			{
				player.controller.SetBoneOverrides(&effectiveOverrides);
			}
			formationLastFrame = 0;
			formationFrameWrittenActors.clear();
			formationCameraTicked = false;
			++formation.revision;
		}

		void SwapActorIdentity(StageSlotState& a, StageSlotState& b)
		{
			// Manual assignments stay at their stage positions when actors swap.
			CheckTrackSession();
			auto left = trackChoices.extract(a.actorToken);
			auto right = trackChoices.extract(b.actorToken);
			if (left && b.occupied) { left.key() = b.actorToken; trackChoices.insert(std::move(left)); }
			if (right && a.occupied) { right.key() = a.actorToken; trackChoices.insert(std::move(right)); }
			// Swap ONLY actor entity state; offset, yawDegrees, sourceSlotIndex,
			// isOverflow, placementDirty stay bound to the slot position.
			std::swap(a.occupied, b.occupied);
			std::swap(a.actorToken, b.actorToken);
			std::swap(a.actorInstanceId, b.actorInstanceId);
			std::swap(a.character, b.character);
			std::swap(a.displayName, b.displayName);
			std::swap(a.shortName, b.shortName);
			std::swap(a.facialWeights, b.facialWeights);
			std::swap(a.hasActorBoneOverrides, b.hasActorBoneOverrides);
			std::swap(a.physicsBackend, b.physicsBackend);
		}

		void SortAutomaticSlots()
		{
			auto& slots = formation.slots;
			for (size_t i = 1; i < slots.size(); ++i)
				for (size_t j = i; j && slots[j].occupied &&
					(!slots[j-1].occupied || slots[j].actorToken > slots[j-1].actorToken); --j)
					SwapActorIdentity(slots[j-1], slots[j]);
		}

		static void SetSlotIdentity(StageSlotState& slot, const SceneActorEntry& item)
		{
			slot.occupied = true;
			slot.actorToken = item.token;
			slot.actorInstanceId = item.instanceId;
			slot.character = item.character;
			slot.displayName = ResolveSceneActorDisplayName(item);
			slot.shortName = ResolveSceneActorShortName(item);
		}

		void AppendFormationSlot(const MotionEntry* motion)
		{
			StageSlotState next;
			const int i = static_cast<int>(formation.slots.size());
			next.slotIndex = next.sourceSlotIndex = i;
			next.isOverflow = formation.isGroupSong && i >= formation.trackPositionCount;
			next.offset = ComputeDefaultSlotOffset(motion, i, savedSlot0InitialOffset, formation.slots);
			next.yawDegrees = ComputeDefaultSlotYaw(motion, i);
			formation.slots.push_back(std::move(next));
		}

		bool AutomaticLineup() const
		{
			return formation.newestFirst && !formation.manualOrder && player.state == PlaybackState::Stopped &&
				formationTracks.empty() && trackChoices.empty() &&
				std::none_of(formation.slots.begin(), formation.slots.end(), [](const auto& s) { return s.placementDirty; });
		}

		// Called only on a fresh callback's stability edge. Never visit other Unity
		// objects here: Stage can have sleeping actors, and this can run mid-frame.
		bool AdmitStableActor(void* actor, const std::string& name)
		{
			if (!actor || formation.actorEpoch != sceneActorRegistry.Epoch() ||
				!sceneActorRegistry.Find(actor) || !fnEnsembleActorEligible || !fnEnsembleActorEligible(actor) ||
				(player.controller.fnCanDriveActor && !player.controller.fnCanDriveActor(actor))) return false;
			const auto* item = sceneActorRegistry.RefreshExternalLabel(actor, name);
			if (!item) return false;
			slotProbeMissStreak.erase(item->token);
			const int index = formation.FindSlotIndexByToken(item->token);
			if (index >= 0)
			{
				auto& slot = formation.slots[index];
				if (slot.actorInstanceId == item->instanceId &&
					(slot.displayName != ResolveSceneActorDisplayName(*item) || slot.shortName != ResolveSceneActorShortName(*item)))
				{
					SetSlotIdentity(slot, *item);
					++formation.revision;
				}
				return false;
			}
			// Solo handoff and the unedited idle lineup need a fresh census before
			// touching existing controllers. Active formations only fill a vacancy.
			if (!formation.active || AutomaticLineup()) return true;
			const auto* motion = CurrentMotion();
			size_t i = 0;
			while (i < formation.slots.size() && formation.slots[i].occupied) ++i;
			if (i == formation.slots.size()) AppendFormationSlot(motion);
			formation.slotCount = static_cast<int>(formation.slots.size());
			auto& slot = formation.slots[i];
			SetSlotIdentity(slot, *item);
			EnsureActorCustomizationInitialized(slot, motion);
			++formation.revision;
			return false;
		}

		// Called from PublishSceneActors when scene actors arrive, depart, or reuse addresses.
		void SyncFormationWithRoster()
		{
			const auto slotsEqual = [](const StageFormation& lhs, const std::vector<StageSlotState>& prevSlots,
			                           bool prevActive, bool prevAvailable, bool prevVerified, bool prevIsGroupSong,
			                           int prevTrackPositionCount, int prevSlotCount, int prevSelectedSlotIndex,
			                           uint64_t prevActorEpoch) noexcept -> bool
			{
				if (lhs.active != prevActive || lhs.available != prevAvailable || lhs.verified != prevVerified ||
					lhs.isGroupSong != prevIsGroupSong || lhs.trackPositionCount != prevTrackPositionCount ||
					lhs.slotCount != prevSlotCount || lhs.selectedSlotIndex != prevSelectedSlotIndex ||
					lhs.actorEpoch != prevActorEpoch || lhs.slots.size() != prevSlots.size())
				{
					return false;
				}
				for (size_t i = 0; i < lhs.slots.size(); ++i)
				{
					const auto& a = lhs.slots[i];
					const auto& b = prevSlots[i];
					if (a.slotIndex != b.slotIndex || a.actorToken != b.actorToken ||
						a.actorInstanceId != b.actorInstanceId || a.occupied != b.occupied ||
						a.isOverflow != b.isOverflow || a.sourceSlotIndex != b.sourceSlotIndex ||
						a.placementDirty != b.placementDirty || a.hasActorBoneOverrides != b.hasActorBoneOverrides ||
						a.offset.x != b.offset.x || a.offset.y != b.offset.y || a.offset.z != b.offset.z ||
						a.yawDegrees != b.yawDegrees || a.character != b.character ||
						a.displayName != b.displayName || a.shortName != b.shortName ||
						a.facialWeights.overall != b.facialWeights.overall ||
						a.facialWeights.brow != b.facialWeights.brow ||
						a.facialWeights.eye != b.facialWeights.eye ||
						a.facialWeights.mouth != b.facialWeights.mouth)
					{
						return false;
					}
				}
				return true;
			};

			const auto prevSlots = formation.slots;
			const bool prevActive = formation.active;
			const bool prevAvailable = formation.available;
			const bool prevVerified = formation.verified;
			const bool prevIsGroupSong = formation.isGroupSong;
			const int prevTrackPositionCount = formation.trackPositionCount;
			const int prevSlotCount = formation.slotCount;
			const int prevSelectedSlotIndex = formation.selectedSlotIndex;
			const uint64_t prevActorEpoch = formation.actorEpoch;

			SyncSelectedFacialWeightsFromPlayer();
			const MotionEntry* motion = CurrentMotion();
			const bool hasLoadedMotion = !player.currentMotionDir.empty() || motion != nullptr;
			auto drivable = CollectDrivableSceneActors();
			if (formation.newestFirst) std::reverse(drivable.begin(), drivable.end());
			std::unordered_map<uint64_t, SceneActorEntry> drivableByToken;
			for (const auto& item : drivable)
			{
				drivableByToken[item.token] = item;
			}
			const auto rawEnsembleEligible = CollectEnsembleEligibleActors(drivable);
			const auto ensembleEligible = CollectEnsembleEligibleWithSlotGrace(drivableByToken, rawEnsembleEligible);

			const bool wasActive = formation.active;
			bool keepActiveByHysteresis = false;
			if (ensembleEligible.size() >= 2)
			{
				ensembleProbeMissStreak = 0;
			}
			else if (wasActive && drivable.size() >= 2 && ensembleEligible.size() < 2)
			{
				int survivingOccupiedCount = 0;
				for (const auto& s : formation.slots)
				{
					if (!s.occupied) continue;
					const auto found = drivableByToken.find(s.actorToken);
					if (found != drivableByToken.end() && found->second.instanceId == s.actorInstanceId)
					{
						++survivingOccupiedCount;
					}
				}
				if (survivingOccupiedCount >= 2 && ensembleProbeMissStreak < 5)
				{
					++ensembleProbeMissStreak;
					keepActiveByHysteresis = true;
				}
			}
			else if (drivable.size() < 2)
			{
				ensembleProbeMissStreak = 0;
			}

			const std::vector<SceneActorEntry>& eligible =
				(!ensembleEligible.empty() && !keepActiveByHysteresis) ? ensembleEligible : drivable;
			std::unordered_map<uint64_t, SceneActorEntry> eligibleByToken;
			for (const auto& item : eligible)
			{
				eligibleByToken[item.token] = item;
			}

			auto retireTrackSafely = [&](uint64_t token, int32_t expectedInstanceId, std::unique_ptr<MotionPlayer>& trackPtr)
			{
				if (!trackPtr) return;
				const auto drivableIt = drivableByToken.find(token);
				if (drivableIt != drivableByToken.end() &&
					(expectedInstanceId == 0 || drivableIt->second.instanceId == expectedInstanceId))
				{
					// Actor is still alive and drivable: preserve its clean pre-offset rest
					// pose baseline, then restore its Hips/bones before discarding the track.
					CaptureActorRestBaseline(token, drivableIt->second.instanceId, trackPtr->controller, drivableIt->second.actor);
					trackPtr->Stop();
					trackPtr->controller.DiscardBindings();
					trackPtr->controller.SetTargetActor(nullptr);
				}
				else
				{
					trackPtr->AbandonScene();
				}
			};

			// Step 1: Retire or abandon any actor no longer valid/eligible WITHOUT touching dead actors.
			for (auto& slot : formation.slots)
			{
				if (!slot.occupied) continue;
				const auto found = eligibleByToken.find(slot.actorToken);
				const bool stillValid = (found != eligibleByToken.end()) &&
					(found->second.instanceId == slot.actorInstanceId);
				if (stillValid) SetSlotIdentity(slot, found->second);
				if (!stillValid)
				{
					if (auto trIt = formationTracks.find(slot.actorToken); trIt != formationTracks.end())
					{
						retireTrackSafely(slot.actorToken, slot.actorInstanceId, trIt->second);
						formationTracks.erase(trIt);
					}
					actorCustomizations.erase(slot.actorToken);
					slot.occupied = false;
					slot.actorToken = 0;
					slot.actorInstanceId = 0;
					slot.character.clear();
					slot.displayName.clear();
					slot.shortName.clear();
					slot.hasActorBoneOverrides = false;
					slot.physicsBackend.clear();
				}
			}
			for (auto it = formationTracks.begin(); it != formationTracks.end();)
			{
				const auto found = eligibleByToken.find(it->first);
				bool inSlot = false;
				int32_t slotInstanceId = 0;
				for (const auto& s : formation.slots)
				{
					if (s.occupied && s.actorToken == it->first)
					{
						inSlot = true;
						slotInstanceId = s.actorInstanceId;
						break;
					}
				}
				if (found == eligibleByToken.end() || !inSlot)
				{
					retireTrackSafely(it->first, slotInstanceId, it->second);
					it = formationTracks.erase(it);
				}
				else
				{
					++it;
				}
			}

			// Solo actors remain bound as long as they are present in the registry and drivable;
			// Photography ensemble gating must never evict a single-actor controller binding.
			if (player.controller.targetActor)
			{
				const auto* reg = sceneActorRegistry.Find(player.controller.targetActor);
				const bool canDrive = !player.controller.fnCanDriveActor ||
					(reg && player.controller.fnCanDriveActor(player.controller.targetActor));
				if (!reg || !canDrive)
				{
					player.controller.DiscardBindings();
					player.controller.SetTargetActor(nullptr);
				}
			}

			formation.active = (ensembleEligible.size() >= 2) || keepActiveByHysteresis;
			if (!enforceInjectionPolicy)
			{
				formation.available = !eligible.empty();
				formation.verified = !eligible.empty();
			}
			formation.actorEpoch = sceneActorRegistry.Epoch();
			formation.isGroupSong = (motion && motion->isGroup && motion->positionCount >= 2);
			formation.trackPositionCount = formation.isGroupSong ? motion->positionCount : 1;

			// Compute target slot count: keep at least max(eligible.size(), trackPositionCount)
			// and keep any already-occupied higher slot if shrink still needs its index.
			int targetSlotCount = (std::max)(1, (std::max)(static_cast<int>(eligible.size()), formation.trackPositionCount));
			for (int i = static_cast<int>(formation.slots.size()) - 1; i >= targetSlotCount; --i)
			{
				if (formation.slots[static_cast<size_t>(i)].occupied)
				{
					targetSlotCount = i + 1;
					break;
				}
			}
			formation.slotCount = targetSlotCount;

			if (static_cast<int>(formation.slots.size()) < formation.slotCount)
			{
				const int oldCount = static_cast<int>(formation.slots.size());
				for (int i = oldCount; i < formation.slotCount; ++i)
				{
					AppendFormationSlot(motion);
				}
			}
			else if (static_cast<int>(formation.slots.size()) > formation.slotCount)
			{
				formation.slots.resize(static_cast<size_t>(formation.slotCount));
			}

			// Re-verify slot properties on existing empty or uncustomized slots if needed.
			std::unordered_set<uint64_t> assignedTokens;
			for (const auto& s : formation.slots)
			{
				if (s.occupied && s.actorToken != 0) assignedTokens.insert(s.actorToken);
			}
			for (const auto& item : eligible)
			{
				if (assignedTokens.count(item.token)) continue;
				for (auto& slot : formation.slots)
				{
					if (!slot.occupied)
					{
						SetSlotIdentity(slot, item);
						assignedTokens.insert(item.token);
						break;
					}
				}
			}

			// Actors may arrive one at a time. Tokens survive Unity census reshuffles.
			if (eligible.empty()) formation.manualOrder = false;
			const bool automatic = AutomaticLineup();
			if (automatic)
			{
				SortAutomaticSlots();
				const auto& slots = formation.slots;
				if (!slots.empty() && slots.front().occupied &&
					sceneActorRegistry.Resolve(slots.front().actorToken, formation.actorEpoch) != formationAnchorActor)
					formationAnchorCaptured = false;
			}
			if (!formationAnchorCaptured || !formationAnchorActor || !sceneActorRegistry.Find(formationAnchorActor))
			{
				CaptureFormationAnchorFromScene(eligible);
			}
			else if (formation.active)
			{
				RefreshFormationAnchorPose();
			}
			RefreshStagePlacementAnchor();

			if (formation.active && !wasActive)
			{
				// Transitioning solo -> multi: hand off single actor cleanly from player.controller
				// to formationTracks without double-detaching AnimatorController.
				if (!player.controller.bindings.empty())
				{
					if (const auto* entry = sceneActorRegistry.Find(player.controller.currentBinding.actor))
					{
						CaptureActorRestBaseline(entry->token, entry->instanceId, player.controller, entry->actor);
					}
					player.controller.RestoreMute();
					player.controller.DiscardBindings();
				}
			}
			else if (!formation.active && wasActive)
			{
				// Transitioning multi -> solo: cleanly restore surviving actors from formationTracks
				// so the sole survivor binds cleanly onto player.controller.
				StopAndReleaseFormationTracks(false);
				player.additionalPerformanceDuration = 0.0f;
			}

			for (auto& slot : formation.slots)
			{
				if (!slot.occupied) continue;
				EnsureActorCustomizationInitialized(slot, motion);
				if (formation.active && hasLoadedMotion)
				{
					ConfigureFormationTrackForSlot(slot, motion, false);
				}
			}

			if (formation.active)
			{
				UpdateFormationDuration();
				if (automatic ||
					!player.controller.targetActor || !sceneActorRegistry.Find(player.controller.targetActor))
				{
					if (void* primary = formationAnchorActor ? formationAnchorActor : (!eligible.empty() ? eligible.front().actor : nullptr))
					{
						player.controller.SetTargetActor(primary);
					}
				}
			}
			else
			{
				if (stagePlacementAnchorActive)
				{
					player.controller.SetReferenceAnchor(stagePlacementAnchorPos, stagePlacementAnchorRot);
				}
				else
				{
					player.controller.ClearReferenceAnchor();
				}
				if (!eligible.empty())
				{
					const int idx = formation.FindSlotIndexByToken(eligible.front().token);
					if (idx >= 0)
					{
						const auto& s = formation.slots[static_cast<size_t>(idx)];
						const bool needFilterSwitch = !ensembleEligible.empty() && drivable.size() > ensembleEligible.size() &&
							player.controller.targetActor != eligible.front().actor;
						if (!player.controller.targetActor || !sceneActorRegistry.Find(player.controller.targetActor) ||
							needFilterSwitch)
						{
							if (needFilterSwitch && !player.controller.bindings.empty())
							{
								player.controller.DiscardBindings();
							}
							player.controller.SetTargetActor(eligible.front().actor);
						}
						player.controller.SetInitialPositionOffset(s.offset);
						player.controller.SetPlacementYawDegrees(s.yawDegrees);
					}
				}
				else
				{
					player.controller.SetTargetActor(nullptr);
				}
			}

			if (formation.selectedSlotIndex < 0 || formation.selectedSlotIndex >= formation.slotCount)
			{
				formation.selectedSlotIndex = 0;
			}
			SyncPlayerFacialAndOverridesToSelectedSlot();
			if (!formation.active)
			{
				player.controller.SetBoneOverrides(&effectiveOverrides);
			}

			const bool changed = !slotsEqual(formation, prevSlots, prevActive, prevAvailable, prevVerified,
			                                 prevIsGroupSong, prevTrackPositionCount, prevSlotCount,
			                                 prevSelectedSlotIndex, prevActorEpoch);
			if (changed)
			{
				formationFrameWrittenActors.clear();
				formationCameraTicked = false;
				++formation.revision;
			}
		}

		// ---- Public Formation API (M3) ------------------------------------------
		bool SelectSlot(int slotIndex)
		{
			if (!HasSlot(slotIndex)) return false;
			SyncSelectedFacialWeightsFromPlayer();
			formation.selectedSlotIndex = slotIndex;
			SyncPlayerFacialAndOverridesToSelectedSlot();
			if (!formation.active)
			{
				player.controller.SetBoneOverrides(&effectiveOverrides);
			}
			++formation.revision;
			return true;
		}

		bool SwapSlots(int fromSlot, int toSlot)
		{
			if (!HasSlot(fromSlot) || !HasSlot(toSlot)) return false;
			if (fromSlot == toSlot) return true;
			SyncSelectedFacialWeightsFromPlayer();

			auto& a = formation.slots[static_cast<size_t>(fromSlot)];
			auto& b = formation.slots[static_cast<size_t>(toSlot)];

			formation.manualOrder = true;
			SwapActorIdentity(a, b);

			const MotionEntry* motion = CurrentMotion();
			if (formation.active)
			{
				if (a.occupied) ConfigureFormationTrackForSlot(a, motion, false);
				if (b.occupied) ConfigureFormationTrackForSlot(b, motion, false);
				UpdateFormationDuration();
			}
			else
			{
				// Single-actor swapped into a different slot updates its offset/yaw and clip source if needed.
				for (const auto& s : {a, b})
				{
					if (s.occupied)
					{
						player.controller.SetInitialPositionOffset(s.offset);
						player.controller.SetPlacementYawDegrees(s.yawDegrees);
					}
				}
			}

			SyncPlayerFacialAndOverridesToSelectedSlot();
			if (!formation.active)
			{
				player.controller.SetBoneOverrides(&effectiveOverrides);
			}
			formation.notice.clear();
			++formation.revision;
			return true;
		}

		bool SetSlotOffset(int slotIndex, const Vector3& offset, float yawDegrees)
		{
			if (!HasSlot(slotIndex)) return false;
			if (!std::isfinite(offset.x) || !std::isfinite(offset.y) || !std::isfinite(offset.z) ||
				!std::isfinite(yawDegrees))
			{
				return false;
			}
			auto& slot = formation.slots[static_cast<size_t>(slotIndex)];
			slot.offset = {
				std::clamp(offset.x, -ActorOffsetLimitMeters, ActorOffsetLimitMeters),
				std::clamp(offset.y, -ActorOffsetLimitMeters, ActorOffsetLimitMeters),
				std::clamp(offset.z, -ActorOffsetLimitMeters, ActorOffsetLimitMeters)
			};
			slot.yawDegrees = std::remainder(yawDegrees, 360.0f);
			slot.placementDirty = true;
            if (auto choice=trackChoices.find(slot.actorToken); choice!=trackChoices.end())
                choice->second.placement = {};
            if (effects.resetSkin && slot.actorToken && player.state!=PlaybackState::Stopped)
                effects.resetAfter[slot.actorToken]=std::chrono::steady_clock::now()+std::chrono::milliseconds(180);

			if (slotIndex == 0 && !formation.active)
			{
				player.controller.SetInitialPositionOffset(slot.offset);
				player.controller.SetPlacementYawDegrees(slot.yawDegrees);
			}
			else if (slot.occupied && slot.actorToken != 0)
			{
				if (formation.active)
				{
					if (auto it = formationTracks.find(slot.actorToken); it != formationTracks.end() && it->second)
					{
						it->second->controller.SetInitialPositionOffset(slot.offset);
						it->second->controller.SetPlacementYawDegrees(slot.yawDegrees);
					}
				}
				else
				{
					player.controller.SetInitialPositionOffset(slot.offset);
					player.controller.SetPlacementYawDegrees(slot.yawDegrees);
				}
			}
			++formation.revision;
			return true;
		}

		bool ResetSlotOffset(int slotIndex)
		{
			if (!HasSlot(slotIndex)) return false;
			const MotionEntry* motion = CurrentMotion();
			const Vector3 defaultOff = ComputeDefaultSlotOffset(motion, slotIndex, savedSlot0InitialOffset, formation.slots);
			const float defaultYaw = ComputeDefaultSlotYaw(motion, slotIndex);
			if (!SetSlotOffset(slotIndex, defaultOff, defaultYaw)) return false;
			formation.slots[static_cast<size_t>(slotIndex)].placementDirty = false;
			return true;
		}

		bool SaveSlotOffset(int slotIndex)
		{
			if (!HasSlot(slotIndex)) return false;
			auto& slot = formation.slots[static_cast<size_t>(slotIndex)];
			if (slotIndex == 0)
			{
				savedSlot0InitialOffset = slot.offset;
				player.controller.SetInitialPositionOffset(slot.offset);
				const bool ok = SaveInitialPosition();
				if (ok) slot.placementDirty = false;
				return ok;
			}
			if (!formation.isGroupSong || slotIndex >= formation.trackPositionCount)
			{
				initialPositionNotice = "当前位置不支持独立保存（仅团曲 2 号位及以后支持写入曲目）";
				return false;
			}
			const MotionEntry* m = CurrentMotion();
			if (!m || m->dir.empty())
			{
				initialPositionNotice = "保存初始位置失败：当前未加载曲目";
				return false;
			}
			const std::filesystem::path trackDir = MotionPathFromUtf8(m->dir);
			std::error_code ec;
			if (!std::filesystem::exists(trackDir / "info.json", ec))
			{
				initialPositionNotice = "保存初始位置失败：缺少 info.json";
				return false;
			}
			std::string err;
			const int slot1Based = slotIndex + 1;
			if (!UpdateTrackInfoJsonPositionPlacement(trackDir, slot1Based,
				                                      slot.offset.x, slot.offset.y, slot.offset.z,
				                                      slot.yawDegrees, err))
			{
				initialPositionNotice = "保存初始位置失败: " + err;
				return false;
			}
			// Sync in-memory MotionEntry positions so subsequent loads reuse saved placement.
			auto updateEntryPositions = [&](MotionEntry& target)
			{
				for (auto& pos : target.positions)
				{
					if (pos.slot == slot1Based)
					{
						pos.x = slot.offset.x;
						pos.y = slot.offset.y;
						pos.z = slot.offset.z;
						pos.yawDegrees = slot.yawDegrees;
						return;
					}
				}
			};
			if (currentMotionIndex >= 0 && currentMotionIndex < static_cast<int>(motions.size()))
			{
				updateEntryPositions(motions[static_cast<size_t>(currentMotionIndex)]);
			}
			if (!loadedMotionEntry.dir.empty())
			{
				updateEntryPositions(loadedMotionEntry);
			}
			slot.placementDirty = false;
			initialPositionNotice = "已保存当前槽位初始位置至团曲配置";
			++formation.revision;
			return true;
		}

		bool SetSlotSource(int slotIndex, int sourceSlotIndex)
		{
			if (!HasSlot(slotIndex)) return false;
			const int maxSource = (std::max)(1, formation.trackPositionCount);
			if (sourceSlotIndex != slotIndex || sourceSlotIndex >= maxSource) return false;
			auto& slot = formation.slots[static_cast<size_t>(slotIndex)];
			slot.sourceSlotIndex = sourceSlotIndex;
			const MotionEntry* motion = CurrentMotion();
			if (slot.occupied && slot.actorToken != 0 && formation.active)
			{
				ConfigureFormationTrackForSlot(slot, motion, false);
				UpdateFormationDuration();
			}
			else if (slot.occupied && !formation.active && motion)
			{
				// Single actor in overflow slot on group song: reload slot clip on player if needed.
				const float savedTime = player.currentTime;
				const PlaybackState savedState = player.state;
				if (player.LoadMotionSlot(motion->dir, sourceSlotIndex + 1))
				{
					player.timing = ResolveSlotPerformanceTiming(motion, sourceSlotIndex + 1, player.timing);
					player.SyncClockState(savedTime);
					player.state = savedState;
				}
			}
			++formation.revision;
			return true;
		}

		bool SetSlotFacialWeights(int slotIndex, const FacialWeights& weights)
		{
			if (!HasSlot(slotIndex)) return false;
			for (const float v : {weights.overall, weights.brow, weights.eye, weights.mouth})
			{
				if (!std::isfinite(v) || v < 0.0f || v > 2.0f) return false;
			}
			auto& slot = formation.slots[static_cast<size_t>(slotIndex)];
			slot.facialWeights = weights;
			if (slot.occupied && slot.actorToken != 0)
			{
				auto& cust = actorCustomizations[slot.actorToken];
				cust.facialWeights = weights;
				cust.facialCustomized = true;
				if (formation.active)
				{
					if (auto it = formationTracks.find(slot.actorToken); it != formationTracks.end() && it->second)
					{
						it->second->controller.facialWeights = weights;
					}
				}
			}
			if (slotIndex == formation.selectedSlotIndex)
			{
				player.controller.facialWeights = weights;
				lastSyncedPlayerFacialWeights = weights;
				playerFacialWeightsBaselineInit = true;
			}
			++formation.revision;
			return true;
		}

		// Releases a single actor by Unity instance ID before the caller
		// destroys or rebuilds it. Releases secondary physics (via fnBeforeRelease)
		// before restoring and discarding controller/track bindings so surviving
		// actors and playback state remain intact.
		template<class FnBeforeRelease>
		bool ReleaseActorByInstanceId(int32_t actorInstanceId, bool restoreActor, FnBeforeRelease&& fnBeforeRelease)
		{
			if (actorInstanceId == 0) return false;
			void* targetActor = nullptr;
			uint64_t targetToken = 0;
			for (const auto& entry : sceneActorRegistry.Entries())
			{
				if (entry.instanceId == actorInstanceId)
				{
					targetActor = entry.actor;
					targetToken = entry.token;
					break;
				}
			}
			if (!targetActor && !targetToken)
			{
				for (const auto& slot : formation.slots)
				{
					if (slot.occupied && slot.actorInstanceId == actorInstanceId)
					{
						targetToken = slot.actorToken;
						targetActor = sceneActorRegistry.Resolve(targetToken, formation.actorEpoch);
						break;
					}
				}
			}
			if (!targetActor && !targetToken)
			{
				return fnBeforeRelease(nullptr, 0);
			}

			if (!fnBeforeRelease(targetActor, targetToken))
			{
				return false;
			}

			if (restoreActor && targetActor)
			{
				if (auto trIt = formationTracks.find(targetToken); trIt != formationTracks.end() && trIt->second)
				{
					auto& ctrl = trIt->second->controller;
					if (!ctrl.bindings.empty() && (!ctrl.fnCanDriveActor || ctrl.fnCanDriveActor(targetActor)))
					{
						const auto res = ctrl.RestoreForCapture();
						if (!res.bodyConfirmed || !res.faceConfirmed || !res.gazeConfirmed)
						{
							return false;
						}
					}
					ctrl.RestoreMute();
					ctrl.DiscardBindings();
					ctrl.SetTargetActor(nullptr);
				}
				if (player.controller.targetActor == targetActor || player.controller.bindings.count(targetActor))
				{
					if (!player.controller.bindings.empty() &&
						(!player.controller.fnCanDriveActor || player.controller.fnCanDriveActor(targetActor)))
					{
						const auto res = player.controller.RestoreForCapture();
						if (!res.bodyConfirmed || !res.faceConfirmed || !res.gazeConfirmed)
						{
							return false;
						}
					}
					player.controller.RestoreMute();
					player.controller.DiscardBindings();
					player.controller.SetTargetActor(nullptr);
				}
			}

			if (auto trIt = formationTracks.find(targetToken); trIt != formationTracks.end())
			{
				if (trIt->second && !restoreActor) trIt->second->AbandonScene();
				formationTracks.erase(trIt);
			}
			actorCustomizations.erase(targetToken);
			actorRestBaselines.erase(targetToken);
			slotProbeMissStreak.erase(targetToken);
			if (targetActor) formationFrameWrittenActors.erase(targetActor);
			if (formationAnchorActor == targetActor)
			{
				formationAnchorActor = nullptr;
				formationAnchorCaptured = false;
			}
			if (currentActor == targetActor)
			{
				currentActor = nullptr;
			}

			std::vector<SceneActorObservation> remaining;
			remaining.reserve(sceneActorRegistry.Entries().size());
			for (const auto& entry : sceneActorRegistry.Entries())
			{
				if (entry.instanceId == actorInstanceId || (targetActor && entry.actor == targetActor)) continue;
				remaining.push_back(entry);
			}
			PublishSceneActors(remaining);
			if (remaining.empty() && player.state != PlaybackState::Stopped)
			{
				StopPerformance();
			}
			++injectionSession;
			++formation.revision;
			return true;
		}
