static void TestSceneActorSelection()
{
	BeginTest("scene actor roster and target selection lifetime");
	Check(DetectIdolCharacterCode("MDL_CHR_KRNH-base-0000_face(Clone)") == "krnh" &&
		FormatIdolDisplayName("krnh").find("贺阳燐羽") != std::string::npos,
		"replacement identity and Chinese naming do not depend on a facial baseline existing");
	Check(DetectIdolCharacterCode("xkrnhx").empty() && DetectIdolCharacterCode("chr_krnh_ttmr").empty(),
		"unknown substrings and ambiguous character codes are not assigned a character name");
	Check(FormatIdolDisplayName("amao").find("有村麻央") != std::string::npos &&
		FormatIdolDisplayName("atbm").find("雨夜燕") != std::string::npos &&
		FormatIdolDisplayName("hmsz").find("秦谷美铃") != std::string::npos &&
		FormatIdolDisplayName("hrnm").find("姬崎莉波") != std::string::npos,
		"character identifiers use the corrected Chinese names");
	Check(GakuActorsPresetName("krnh | GakuActors[2] | preset:我的燐羽 hski") == "我的燐羽 hski" &&
		GakuActorsPresetName("krnh | GakuActors[x] | preset:错误").empty() &&
		GakuActorsPresetName("普通角色").empty(), "preset names are read only from valid actor markers");
	StageCastCallbacks callbacks;
	Check(ExternalActorLabel("External_ 姓名_A_2_-102",-102) == "姓名_A_2" &&
		ExternalActorLabel("External_同名_102",102) == "同名" &&
		ExternalActorLabel("External_同名_102",103).empty() &&
		ExternalActorLabel("External_a/b_-1",-1).empty() &&
		ExternalActorLabel("External_   _1",1).empty() &&
		ExternalActorLabel("External_bad\n_1",1).empty(), "Stage and Actors labels retain underscores and match the signed instance");
	Check(ActorNamePrefix("中文名", 8) == "中文", "ABI label limit never splits a UTF-8 character");
	SceneActorEntry stampA{}, stampB{};
	stampA.token = 11;
	stampB.token = 12;
	callbacks.Observe(3, &stampA, 100);
	Check(!callbacks.Current(3, 2, 100) && callbacks.Current(3, 1, 102),
		"Stage needs every current actor before avoiding global searches");
	callbacks.Observe(3, &stampB, 101);
	Check(callbacks.Current(3, 2, 102) && !callbacks.Current(3, 2, 103) &&
		!callbacks.Current(3, 2, 99) && !callbacks.Current(4, 2, 102),
		"missing callbacks, frame resets and cast changes require fresh observation");
	callbacks.Observe(0, nullptr, -1);
	Check(!callbacks.Current(3, 2, 102), "releasing Stage drops callback evidence");
	{
		std::vector<SceneActorEntry> cast(5);
		for (int i = 0; i < 5; ++i)
		{
			cast[i].token = i + 1;
			cast[i].actor = &cast[i];
			cast[i].instanceId = -100 - i;
		}
		int probes = 0, scans = 0;
		auto matches = [&](const SceneActorEntry& actor) {
			++probes;
			return actor.token != 1 && actor.instanceId == -99 - static_cast<int>(actor.token);
		};
		for (int frame = 0; frame < 8 * 120; ++frame)
		{
			callbacks.Observe(9, &cast.front(), frame);
			if (frame % 30 == 0 && !callbacks.VerifySilent(9, cast, frame, matches)) ++scans;
		}
		Check(scans == 0 && probes == 128, "four silent Stage actors need only targeted checks over 32 deadlines");
		cast.back().instanceId = 777;
		Check(!callbacks.VerifySilent(9, cast, 960, matches), "a replaced silent actor requires a fresh census");
		cast.back().instanceId = -104;
		auto valid = [](const auto&) { return true; };
		Check(!callbacks.VerifySilent(9, cast, 962, valid) && !callbacks.VerifySilent(10, cast, 960, valid) &&
			!callbacks.VerifySilent(9, cast, 10, valid) && !callbacks.VerifySilent(9, cast, -1, valid),
			"paused callbacks, new owner and frame resets preserve discovery");
		callbacks.Observe(9, &cast.back(), 960);
		probes = 0;
		Check(callbacks.VerifySilent(9, cast, 960, matches) && probes == 3,
			"a waking actor resumes ordinary callback validation");
	}
	Core core;
	GakuMotionActorSnapshot snapshot{};
	snapshot.actorToken = 0xffff;
	Check(core.ReadSelectedActor(sizeof(snapshot), &snapshot) == GAKU_E_UNAVAILABLE && snapshot.actorToken == 0xffff,
		"an inactive actor service does not change the caller's output");
	core.SetControlActive(true);
	Check(core.ReadSelectedActor(sizeof(snapshot), &snapshot) == GAKU_OK && snapshot.actorToken == 0 &&
		snapshot.abiVersion == GAKU_MOTION_ACTOR_VERSION, "the selected actor service represents an empty scene");
	void* a = reinterpret_cast<void*>(0x7100);
	void* b = reinterpret_cast<void*>(0x7200);
	for (auto state : {PlaybackState::Preview, PlaybackState::Playing, PlaybackState::Paused, PlaybackState::Stopped})
	{
		auto game = std::make_unique<Core>();
		int ids[8]{};
		std::vector<SceneActorObservation> cast;
		for (int i = 0; i < 4; ++i) cast.push_back({&ids[i], -101-i, "amao"});
		game->PublishGameSceneActors(cast);
		game->player.state = state;
		game->SetSlotOffset(0, {2,3,4}, 37);
		game->SelectSlot(2);
		auto& fm = game->formation;
		const auto first = fm.slots[0].actorToken;
		const auto target = game->player.controller.targetActor;
		static void* pending;
		game->fnEnsembleActorEligible = [](void* actor){return actor != pending;};
		for (int i = 4; i < 8; ++i)
		{
			pending = &ids[i];
			cast.push_back({pending,-101-i,"amao"});
			game->PublishGameSceneActors(cast);
			Check(fm.slotCount == i && !game->AdmitStableActor(pending, ""), "first scan sees but cannot admit the new actor");
			pending = nullptr;
			const auto rev = fm.revision;
			const auto label = "External_外部_同名_" + std::to_string(-101-i);
			Check(!game->AdmitStableActor(&ids[i], label) && fm.slotCount == i+1 &&
				fm.slots[i].shortName == "外部_同名" && fm.slots[i].displayName == "外部_同名" &&
				fm.slots[i].actorInstanceId == -101-i && fm.revision == rev+1 &&
				!game->TrackForSlot(i), "late actor admitted without census, duplicate names stay independent and unbound");
			game->AdmitStableActor(&ids[i], label);
			Check(fm.revision == rev+1 && fm.slots[0].actorToken == first && fm.selectedSlotIndex == 2 &&
				fm.slots[0].offset.x == 2 && fm.slots[0].offset.y == 3 && fm.slots[0].offset.z == 4 &&
				fm.slots[0].yawDegrees == 37 && game->player.controller.targetActor == target &&
				game->player.state == state, "admission preserves selection, target, placement and playback");
		}
		game->AdmitStableActor(&ids[3], "External_新名字_-104");
		game->SetControlActive(true);
		GakuMotionActorSnapshot selected{};
		Check(game->ReadSelectedActor(sizeof(selected), &selected) == GAKU_OK &&
			std::string(selected.displayName) == "新名字" && fm.slots[0].shortName == "新名字",
			"external label replaces host alias in selected service and existing slot");
	}
	core.PublishSceneActors({{a, 101, "hski"}, {b, 102, "ttmr"}, {a, 101, "hski"}});
	{
		auto game = std::make_unique<Core>();
		void* c = reinterpret_cast<void*>(0x7300);
		game->PublishGameSceneActors({{a,101,"a"}});
		game->PublishGameSceneActors({{a,101,"a"},{b,102,"b"},{c,103,"c"}});
		auto& slots = game->formation.slots;
		Check(slots.size()==3 && slots[0].actorInstanceId==103 && slots[1].actorInstanceId==102 &&
			slots[2].actorInstanceId==101 && game->sceneActorRegistry.Entries().front().actor==a,
			"game formation assigns newest actors first without changing registry order");
		game->RebuildFormationForTrack(nullptr);
		Check(slots.front().actorInstanceId==103 && game->SwapSlots(0,2), "reverse lineup survives track rebuild");
		game->PublishGameSceneActors({{c,103,"c"},{b,102,"b"},{a,101,"a"}});
		Check(slots.front().actorInstanceId==101, "refresh preserves manual swap");
	}
	{
		auto game = std::make_unique<Core>();
		void* c = reinterpret_cast<void*>(0x7300);
		void* d = reinterpret_cast<void*>(0x7400);
		game->PublishGameSceneActors({{a,101,"a"},{b,102,"b"},{c,103,"c"}});
		game->player.currentMotionDir = "loaded";
		game->PublishGameSceneActors({{a,101,"a"},{b,102,"b"},{c,103,"c"},{d,104,"d"}});
		const auto& slots = game->formation.slots;
		Check(slots.size()==4 && slots[0].actorInstanceId==104 && slots[1].actorInstanceId==103 &&
			slots[2].actorInstanceId==102 && slots[3].actorInstanceId==101 &&
			game->player.controller.targetActor==d, "fourth actor leads even with a motion loaded");
		MotionEntry group{};
		group.isGroup = true;
		group.positionCount = 3;
		game->RebuildFormationForTrack(&group);
		Check(slots.front().actorInstanceId==104 && slots[2].actorInstanceId==102 &&
			slots.back().actorInstanceId==101 && slots.back().isOverflow, "three tracks use 4,3,2 with 1 in overflow");
	}
	auto context = core.BuildGuiContext();
	Check(context.sceneActors.size() == 2 && core.player.controller.targetActor == a,
		"fresh actual actors are deduplicated and the first actor is selected automatically");
	Check(context.sceneActors[0].label.find("花海咲季") != std::string::npos && context.sceneActors[1].label.find("月村手毬") != std::string::npos,
		"scene entries use the existing character-name table");
	core.PublishSceneActors({{a, 101, "hski", "花海咲季", "face", "自定义演出"}, {b, 102, "ttmr"}});
	context = core.BuildGuiContext();
	Check(context.sceneActors[0].label.find("自定义演出") != std::string::npos,
		"the actor preset label is shown without changing facial identity");
	const auto token = context.sceneActors[1].token;
	const auto epoch = context.actorRosterEpoch;
	core.PublishSceneActors({{b, 102, "ttmr"}, {a, 101, "hski"}});
	Check(core.sceneActorRegistry.Epoch() == epoch && core.sceneActorRegistry.Resolve(token, epoch) == b,
		"Unity search order changes preserve stable choices");
	core.player.state = PlaybackState::Paused;
	core.player.currentTime = .45f;
	core.player.controller.bindings[a].actor = a;
	core.player.controller.currentBinding.actor = a;
	core.fnBeforeTargetChange = [] { return false; };
	context.fnSelectTargetActor(context.self, token, epoch);
	core.ProcessPendingGuiCommands();
	Check(core.player.controller.targetActor == a && !core.player.controller.bindings.empty(),
		"unconfirmed secondary physics restoration rejects switching without discarding ownership");
	core.fnBeforeTargetChange = nullptr;
	context.fnSelectTargetActor(context.self, token, epoch);
	Check(core.player.controller.targetActor == a, "GUI selection waits for the main-thread queue");
	core.ProcessPendingGuiCommands();
	Check(core.player.controller.targetActor == b && core.player.controller.bindings.empty() &&
		!core.player.controller.currentBinding.actor && core.player.currentTime == .45f,
		"switching releases the previous body/face binding while keeping the playback position");
	context.fnSelectTargetActor(context.self, context.sceneActors[0].token, epoch);
	core.PublishSceneActors({{b, 102, "ttmr"}});
	core.ProcessPendingGuiCommands();
	Check(core.player.controller.targetActor == b && core.KnownActorCount() == 1,
		"a removed actor disappears and a queued old-roster choice is rejected");
	const auto old = core.BuildGuiContext();
	core.PublishSceneActors({{b, 202, "hmsz"}}); // Same native address, new Unity instance.
	Check(core.player.state == PlaybackState::Stopped && core.sceneActorRegistry.Resolve(old.sceneActors[0].token, old.actorRosterEpoch) == nullptr,
		"pointer reuse is a new actor and cannot inherit the old playback or token");
	core.PublishSceneActors({});
	Check(core.BuildGuiContext().sceneActors.empty() && !core.player.controller.targetActor && !core.IsTargetActor(a),
		"an empty scene offers no entries and never means drive all actors");
	core.PublishSceneActors({{a, 301, ""}, {b, 302, ""}});
	const auto priorScene = core.BuildGuiContext();
	core.AbandonScene();
	core.PublishSceneActors({{a, 301, "npc0", "NPC", "mdl_chr_npc0-base-0000_face"}});
	Check(!core.sceneActorRegistry.Resolve(priorScene.sceneActors[0].token, priorScene.actorRosterEpoch),
		"scene boundaries invalidate old commands even if addresses and instance IDs are reused");
	Check(core.ReadSelectedActor(sizeof(snapshot), &snapshot) == GAKU_OK &&
		snapshot.actorToken == core.sceneActorRegistry.Find(a)->token && snapshot.rosterEpoch != priorScene.actorRosterEpoch &&
		std::string_view(snapshot.character) == "npc0" && std::string_view(snapshot.displayName) == "NPC" &&
		std::string_view(snapshot.faceName) == "mdl_chr_npc0-base-0000_face",
		"the selected actor API exposes the current adapter identity and roster revision");
}
