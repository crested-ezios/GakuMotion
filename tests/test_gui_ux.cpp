// Headless interaction regression for the active product pages. Mouse/key events
// drive actual ImGui widgets; callbacks and commands use the real Core consumer.
#include "GakuMotion.hpp"
#include "../preview/GkMockState.hpp"
#include "imgui_internal.h"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

using namespace GakuMotion;

// The headless harness does not load the host plugin's logging service.
namespace GakuMotion::Log { void Write(Level, const char*, ...) {} }

namespace
{
	struct Item
	{
		ImRect rect;
		std::string label;
		ImGuiItemFlags flags{0};
		ImGuiItemStatusFlags status{0};
		bool inComboPopup{false};
	};
	std::map<ImGuiID, Item> items;
	std::vector<ImGuiID> order;
	int passed = 0, failed = 0, audioPlays = 0, audioResumes = 0, audioPauses = 0;

	void Check(bool condition, const char* message)
	{
		if (condition) { ++passed; std::printf("PASS: %s\n", message); }
		else { ++failed; std::printf("FAIL: %s\n", message); }
	}
	void AudioPlay(const std::string&) { ++audioPlays; }
	void AudioResume(float) { ++audioResumes; }
	void AudioPause() { ++audioPauses; }
	void AudioSeekPaused(float) {}
	int importRequests = 0;
	void CountImportRequest(void*, const MotionImportRequest&) { ++importRequests; }
	std::map<void*, Vector3> formationPositions;
	std::map<void*, Quaternion> formationRotations;
	bool formationSourceUnavailable = false;
	void FormationPosition(void* actor, float* out)
	{ const auto p = formationPositions[actor]; out[0] = p.x; out[1] = p.y; out[2] = p.z; }
	void FormationRotation(void* actor, float* out)
	{ const auto q = formationRotations[actor]; out[0] = q.x; out[1] = q.y; out[2] = q.z; out[3] = q.w; }
	bool FormationOrigin(const std::string& directory, Vector3& out)
	{
		if (formationSourceUnavailable) return false;
		out = directory.ends_with("B") ? Vector3{1,0,0} : Vector3{};
		return true;
	}
    std::map<uint64_t,bool> modelVisibility;
    bool ApplyModelVisibility(uint64_t token, uint64_t, bool hidden) { modelVisibility[token]=hidden; return true; }
	int actorSelections = 0;
	uint64_t selectedActorToken = 0, selectedActorEpoch = 0;
	void SelectSceneActor(void*, uint64_t token, uint64_t epoch)
	{
		++actorSelections;
		selectedActorToken = token;
		selectedActorEpoch = epoch;
	}

	// A host extension boundary fake. The production library submits the whole
	// client area as its target, performs both poll calls and opens the real modal.
	struct FileDropHost
	{
		GakuFileDropService previous{host::fileDrop};
		GakuFileDragService previousDrag{host::fileDrag};
		GakuFileDropTarget target{};
		std::vector<std::string> queued;
		std::string dragged;
		uint32_t draggedCount{0}, generation{0};
		bool dragging{false}, inside{false}, blocked{false}, elevated{true};
		bool enabled{false};
		int consumed{0}, polls{0}, registrations{0};
		FileDropHost()
		{
			host::fileDrop = {GAKU_FILE_DROP_VERSION, sizeof(GakuFileDropService), this, SetTarget, Poll};
			host::fileDrag = {GAKU_FILE_DRAG_VERSION, sizeof(GakuFileDragService), this, Peek};
		}
		~FileDropHost() { host::fileDrop = previous; host::fileDrag = previousDrag; }
		// Simulates one OS drag: the packed payload is copied once, exactly like
		// the host does, and every new drag bumps the generation.
		void BeginDrag(const std::vector<std::string>& files)
		{
			dragged.clear();
			for (const auto& file : files) { dragged.append(file); dragged.push_back('\0'); }
			draggedCount = static_cast<uint32_t>(files.size());
			++generation;
			dragging = true;
		}
		void EndDrag() { dragging = false; inside = false; dragged.clear(); draggedCount = 0; }
		static GakuStatus SetTarget(void* context, const GakuFileDropTarget* value)
		{
			auto& self = *static_cast<FileDropHost*>(context);
			self.enabled = value != nullptr;
			if (value) { self.target = *value; ++self.registrations; }
			else self.queued.clear();
			return GAKU_OK;
		}
		static GakuStatus Peek(void* context, uint32_t size, GakuFileDragState* state, uint32_t capacity, char* paths)
		{
			auto& self = *static_cast<FileDropHost*>(context);
			if (!state || size < sizeof(*state)) return GAKU_E_SIZE;
			*state = {GAKU_FILE_DRAG_VERSION, sizeof(*state), 0u, 0u, 0u, 0u, -1.0f, -1.0f};
			// Host capability survives an idle drag, exactly like the broker reports it.
			if (self.blocked)
				state->flags = GAKU_FILE_DRAG_HOST_BLOCKED | (self.elevated ? GAKU_FILE_DRAG_HOST_ELEVATED : 0u);
			if (!self.dragging) return GAKU_OK;
			state->flags = GAKU_FILE_DRAG_ACTIVE | (self.inside ? GAKU_FILE_DRAG_INSIDE_TARGET : 0u) |
				(self.blocked ? GAKU_FILE_DRAG_HOST_BLOCKED : 0u) |
				(self.blocked && self.elevated ? GAKU_FILE_DRAG_HOST_ELEVATED : 0u);
			state->generation = self.generation;
			state->fileCount = self.draggedCount;
			state->requiredBytes = static_cast<uint32_t>(self.dragged.size());
			state->x = self.inside ? self.target.left + 1.0f : self.target.left - 50.0f;
			state->y = self.target.top + 1.0f;
			if (!paths && !capacity) return GAKU_OK;
			if (!paths || capacity < state->requiredBytes) return GAKU_E_SIZE;
			std::memcpy(paths, self.dragged.data(), self.dragged.size());
			return GAKU_OK;
		}
		static GakuStatus Poll(void* context, uint32_t size, GakuFileDropResult* result, uint32_t capacity, char* paths)
		{
			auto& self = *static_cast<FileDropHost*>(context);
			++self.polls;
			if (!result || size < sizeof(*result)) return GAKU_E_SIZE;
			*result = {GAKU_FILE_DROP_VERSION, sizeof(*result), static_cast<uint32_t>(self.queued.size()), 0};
			for (const auto& path : self.queued) result->requiredBytes += static_cast<uint32_t>(path.size() + 1);
			if (!paths && !capacity) return GAKU_OK;
			if (!paths || capacity < result->requiredBytes) return GAKU_E_SIZE;
			size_t offset = 0;
			for (const auto& path : self.queued) { std::memcpy(paths + offset, path.c_str(), path.size() + 1); offset += path.size() + 1; }
			self.queued.clear();
			++self.consumed;
			return GAKU_OK;
		}
	};

	void WriteDropVmd(const std::filesystem::path& path, uint32_t bones, uint32_t morphs, uint32_t cameras)
	{
		std::filesystem::create_directories(path.parent_path());
		std::ofstream out(path, std::ios::binary);
		const auto number = [&](uint32_t value) { out.write(reinterpret_cast<const char*>(&value), sizeof(value)); };
		char header[50]{};
		std::memcpy(header, "Vocaloid Motion Data 0002", 25);
		out.write(header, sizeof(header)); number(bones);
		for (uint32_t i = 0; i < bones; ++i) { char frame[111]{}; std::memcpy(frame, "Center", 6); out.write(frame, sizeof(frame)); }
		number(morphs);
		for (uint32_t i = 0; i < morphs; ++i) { char frame[23]{}; std::memcpy(frame, "smile", 5); out.write(frame, sizeof(frame)); }
		number(cameras);
		for (uint32_t i = 0; i < cameras; ++i) { char frame[61]{}; out.write(frame, sizeof(frame)); }
	}

	std::map<std::filesystem::path, std::string> SnapshotFiles(const std::filesystem::path& root)
	{
		std::map<std::filesystem::path, std::string> files;
		for (const auto& entry : std::filesystem::recursive_directory_iterator(root))
			if (entry.is_regular_file())
			{
				std::ifstream in(entry.path(), std::ios::binary);
				files[entry.path().lexically_relative(root)] = std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
			}
		return files;
	}

	struct Harness
	{
		Core core;
		MockGuiState* previewState{nullptr};
		std::filesystem::path fixture;
		bool captureText{false};
		std::string renderedText;
		float windowWidth{1120.0f}, windowHeight{900.0f}, fontScale{1.0f};
		std::function<void(GuiContext&)> contextPatch;

		static void WriteClip(const std::filesystem::path& path)
		{
			std::filesystem::create_directories(path.parent_path());
			std::ofstream out(path, std::ios::binary | std::ios::trunc);
			const auto write = [&](const auto& value) { out.write(reinterpret_cast<const char*>(&value), sizeof(value)); };
			out.write("GKCLIPCL", 8);
			write(uint32_t{4}); write(60.0f); write(uint32_t{901}); write(901.0f / 60.0f); write(uint32_t{1}); write(.083f);
			write(uint16_t{0}); write(uint8_t{4}); write(uint8_t{1}); out.write("Hips", 4);
			for (uint32_t i = 0; i < 901; ++i) { write(Vector3{}); write(Quaternion{}); }
			write(uint8_t{0}); write(uint32_t{0});
		}

		explicit Harness(const std::filesystem::path& root)
		{
			fixture = root / "build/tests" / ("gui-ux-fixture-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			std::filesystem::create_directories(fixture);
			core.playlistPath = (fixture / "playlist.json").string();
			core.motionsRoot = fixture.string();
			core.gui.motionsRoot = fixture.string();
			core.loadedMotionKey = "A";
			core.loadedMotionGeneration = 1;
			core.currentMotionIndex = 0;
			core.libraryRevision = 1;
			for (const char* name : {"A", "B"})
			{
				MotionEntry entry;
				entry.name = name;
				entry.title = std::string("Song ") + name;
				entry.dir = (fixture / name).string();
				entry.motionFile = (fixture / name / "motion.gkclip").string();
				WriteClip(fixture / name / "motion.gkclip");
				entry.totalFrames = 901;
				entry.durationSeconds = 901.0f / 60.0f;
				core.motions.push_back(entry);
			}
			core.player.currentMotionDir = core.motions[0].dir;
			core.player.loadedMotionFile = core.motions[0].motionFile;
			core.player.clip.fps = 60.0f;
			core.player.clip.total_frames = 901;
			core.player.clip.duration_seconds = 901.0f / 60.0f;
			core.player.state = PlaybackState::Paused;
			core.player.audioStarted = true;
			core.player.fnPlayAudio = AudioPlay;
			core.player.fnResumeAudio = AudioResume;
			core.player.fnPauseAudio = AudioPause;
			core.player.fnSeekPausedAudio = AudioSeekPaused;
			core.gui.selectedLibraryKey = "A";
			core.gui.activePage = GuiPage::Library;
		}

		~Harness()
		{
			core.player.Stop();
			core.WaitForLibraryRefresh();
			std::filesystem::remove_all(fixture); // Unique synthetic directory owned by this harness.
		}

		void Frame()
		{
			items.clear();
			order.clear();
			ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
			ImGui::GetIO().FontGlobalScale = fontScale;
			ImGui::NewFrame();
			ImGui::SetNextWindowPos(ImVec2(0, 0));
			ImGui::SetNextWindowSize(ImVec2(windowWidth, windowHeight));
			ImGui::Begin("UX fixture", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
			if (captureText) ImGui::LogToBuffer();
			auto context = previewState ? previewState->BuildContext() : core.BuildGuiContext();
			if (contextPatch) contextPatch(context);
			core.gui.Draw(context, true);
			if (captureText)
			{
				renderedText = GImGui->LogBuffer.c_str();
				ImGui::LogFinish();
				captureText = false;
			}
			ImGui::End();
			ImGui::Render();
			if (!previewState) core.ProcessPendingGuiCommands();
		}

		std::string Text()
		{
			// ImGui ends logging when a tooltip window closes. Keep the synthetic
			// mouse off widgets while collecting rendered text, without touching OS input.
			ImGui::GetIO().AddMousePosEvent(-100.0f, -100.0f);
			captureText = true;
			Frame();
			return renderedText;
		}

		void Settle() { for (int i = 0; i < 6; ++i) Frame(); }

		ImGuiWindow* TransportWindow()
		{
			for (ImGuiWindow* window : GImGui->Windows)
				if (std::string_view(window->Name).find("/##gkmotion_global_transport_") != std::string_view::npos) return window;
			return nullptr;
		}

		ImGuiWindow* LibraryTableWindow()
		{
			for (ImGuiWindow* window : GImGui->Windows)
				if (std::string_view(window->Name).find("/##gkmotion_library_table_") != std::string_view::npos && window->Active) return window;
			return nullptr;
		}

		bool Find(const char* label, ImRect& rectangle, int occurrence = 0)
		{
			for (ImGuiID id : order)
			{
				const auto& item = items.at(id);
				if (item.label == label && occurrence-- == 0) { rectangle = item.rect; return true; }
			}
			std::printf("MISSING ITEM: %s\n", label);
			for (ImGuiID id : order) if (!items[id].label.empty()) std::printf("  item: %s\n", items[id].label.c_str());
			++failed;
			return false;
		}

		const Item* ItemWithLabel(const char* label) const
		{
			for (ImGuiID id : order)
				if (items.at(id).label == label) return &items.at(id);
			return nullptr;
		}

		bool Click(const char* label, int occurrence = 0)
		{
			ImRect rect;
			if (!Find(label, rect, occurrence)) return false;
			const auto center = rect.GetCenter();
			auto& io = ImGui::GetIO();
			io.AddMousePosEvent(center.x, center.y);
			Frame();
			io.AddMouseButtonEvent(0, true);
			Frame();
			io.AddMouseButtonEvent(0, false);
			Frame();
			Frame();
			return true;
		}

		void Key(ImGuiKey key)
		{
			ImGui::GetIO().AddKeyEvent(key, true); Frame();
			ImGui::GetIO().AddKeyEvent(key, false); Frame();
		}

		bool Type(const char* label, const char* text)
		{
			if (!Click(label)) return false;
			auto& io = ImGui::GetIO();
			io.AddKeyEvent(ImGuiMod_Ctrl, true);
			io.AddKeyEvent(ImGuiKey_A, true); Frame();
			io.AddKeyEvent(ImGuiKey_A, false);
			io.AddKeyEvent(ImGuiMod_Ctrl, false); Frame();
			io.AddInputCharactersUTF8(text); Frame();
			return true;
		}
	};

	#include "test_timing_gui.hpp"
	#include "test_responsive_layout.hpp"
	#include "test_stage_gui.hpp"

	void TestCameraPursuitControls(const std::filesystem::path& root)
	{
		Harness app(root);
		app.core.gui.activePage = GuiPage::Camera;
		app.core.camera.settings.mode = CameraMode::Follow;
		app.core.camera.settings.followBehavior = FollowBehavior::FollowMove;
		app.core.camera.settings.followRate = {0.2f, 0.3f, 0.4f};
		app.core.camera.settings.followFactor = {0.25f, 0.5f, 0.75f};
		app.core.camera.Publish();
		app.Settle();
		const auto mainText = app.Text();
		Check(mainText.find("追随速率 (Target Rate)") != std::string::npos &&
			mainText.find("0 停止追随，0.1 平滑追随，1 即时追随") != std::string::npos &&
			app.ItemWithLabel("##rate_x") && app.ItemWithLabel("##rate_y") && app.ItemWithLabel("##rate_z") &&
			!app.ItemWithLabel("##ff_x"),
			"camera page exposes pursuit rates as primary controls with displacement fractions initially folded away");

		const auto setCameraFloat = [&](const char* label, const char* text)
		{
			// Ctrl-click enters DragFloat's real temporary text editor.
			auto& io = ImGui::GetIO();
			io.AddKeyEvent(ImGuiMod_Ctrl, true);
			if (!app.Click(label)) { io.AddKeyEvent(ImGuiMod_Ctrl, false); app.Frame(); return false; }
			io.AddKeyEvent(ImGuiKey_A, true); app.Frame();
			io.AddKeyEvent(ImGuiKey_A, false);
			io.AddKeyEvent(ImGuiMod_Ctrl, false); app.Frame();
			io.AddInputCharactersUTF8(text); app.Frame();
			app.Key(ImGuiKey_Enter); app.Settle();
			return true;
		};
		setCameraFloat("##rate_x", "0");
		setCameraFloat("##rate_y", "1");
		setCameraFloat("##rate_z", "0.6");
		Check(app.core.camera.settings.followRate.x == 0.0f && app.core.camera.settings.followRate.y == 1.0f &&
			std::fabs(app.core.camera.settings.followRate.z - 0.6f) < 1e-6f &&
			app.core.camera.settings.followFactor.x == 0.25f && app.core.camera.settings.followFactor.y == 0.5f,
			"editing actual camera rate widgets applies zero, immediate and smooth values without changing displacement fractions");
		app.Click("重置追随速率"); app.Settle();
		Check(app.core.camera.settings.followRate.x == 0.1f && app.core.camera.settings.followRate.y == 0.1f &&
			app.core.camera.settings.followRate.z == 0.1f && app.core.camera.settings.followFactor.z == 0.75f,
			"camera pursuit reset restores all rates to 0.1 while preserving legacy displacement fractions");

		app.Click("高级镜头设置"); app.Settle();
		const auto advancedText = app.Text();
		Check(advancedText.find("位移比例（旧版跟随幅度）") != std::string::npos &&
			app.ItemWithLabel("##ff_x") && app.ItemWithLabel("##ff_y") && app.ItemWithLabel("##ff_z"),
			"camera advanced settings explicitly label and expose the independent legacy displacement controls");
		setCameraFloat("##ff_x", "0.9");
		Check(std::fabs(app.core.camera.settings.followFactor.x - 0.9f) < 1e-6f &&
			app.core.camera.settings.followRate.x == 0.1f && app.core.camera.settings.followRate.y == 0.1f &&
			app.core.camera.settings.followRate.z == 0.1f,
			"editing a legacy camera displacement widget preserves all pursuit rates");
		app.Click("恢复完整位移"); app.Settle();
		Check(app.core.camera.settings.followFactor.x == 1.0f && app.core.camera.settings.followFactor.y == 1.0f &&
			app.core.camera.settings.followFactor.z == 1.0f && app.core.camera.settings.followRate.y == 0.1f,
			"restoring full camera displacement preserves the separate smooth pursuit setting");
	}

	void TestCameraFollowTargetControls(const std::filesystem::path& root)
	{
		Harness app(root);
		app.core.gui.activePage = GuiPage::Camera;
		app.core.camera.settings.mode = CameraMode::Follow;
		app.core.camera.settings.followBehavior = FollowBehavior::FollowMove;
		app.core.camera.settings.followTarget = CameraFollowTarget::Hips;
		app.core.camera.settings.followOffset = {0.2f, 0.7f, 2.5f};
		app.core.camera.settings.targetOffset = {0.1f, 0.25f, -0.2f};
		app.core.camera.Publish();
		app.Settle();
		Check(app.ItemWithLabel("跟随部位") != nullptr,
			"camera FollowMove page exposes the actual body-part selector");
		for (const auto& choice : std::vector<std::pair<const char*, CameraFollowTarget>>{
			{"胸部", CameraFollowTarget::Chest}, {"头部", CameraFollowTarget::Head}, {"髋部", CameraFollowTarget::Hips}})
		{
			app.Click("跟随部位"); app.Click(choice.first); app.Settle();
			Check(app.core.camera.settings.followTarget == choice.second &&
				app.core.camera.settings.followOffset.x == 0.2f && app.core.camera.settings.followOffset.y == 0.7f &&
				app.core.camera.settings.followOffset.z == 2.5f && app.core.camera.settings.targetOffset.x == 0.1f &&
				app.core.camera.settings.targetOffset.y == 0.25f && app.core.camera.settings.targetOffset.z == -0.2f,
				"actual camera body-part choices reach Core without changing camera or target offsets");
		}
		app.Click("跟随部位"); app.Click("头部"); app.Settle();
		app.Click("##camera_mode"); app.Click("注视"); app.Settle();
		Check(app.core.camera.settings.followBehavior == FollowBehavior::LookAt &&
			app.core.camera.settings.followTarget == CameraFollowTarget::Head && app.ItemWithLabel("跟随部位"),
			"switching the real camera mode to LookAt preserves its shared selected body part");
		app.Click("跟随部位"); app.Click("胸部"); app.Settle();
		app.Click("##camera_mode"); app.Click("跟随"); app.Settle();
		Check(app.core.camera.settings.followBehavior == FollowBehavior::FollowMove &&
			app.core.camera.settings.followTarget == CameraFollowTarget::Chest,
			"FollowMove reuses the body part selected by the real LookAt controls");
		for (const char* mode : {"VMD", "游戏"})
		{
			app.Click("##camera_mode"); app.Click(mode); app.Settle();
			app.core.camera.settings.followActor = true;
			app.core.camera.Publish(); app.Settle();
			Check(app.core.camera.settings.followTarget == CameraFollowTarget::Chest && !app.ItemWithLabel("跟随部位"),
				"VMD and Game preserve the shared body part but hide its selector even while translating with hips");
		}
		app.Click("##camera_mode"); app.Click("注视"); app.Settle();
		Check(app.core.camera.settings.followTarget == CameraFollowTarget::Chest && app.ItemWithLabel("跟随部位"),
			"returning to a follow camera restores access to the retained body-part selection");
		app.contextPatch = [](GuiContext& context) { context.cameraSnapshot.followTargetError = "selected follow bone unavailable"; };
		const auto errorText = app.Text();
		Check(errorText.find("跟随目标错误") != std::string::npos && errorText.find("selected follow bone unavailable") != std::string::npos,
			"camera page displays follow-target binding failures separately from track errors");
	}

	void TestUnifiedCameraModeControls(const std::filesystem::path& root)
	{
		Harness app(root);
		app.core.configRoot = (app.fixture / "config").string();
		app.core.gui.activePage = GuiPage::Camera;
		app.core.camera.settings.enabled = true;
		app.core.camera.settings.mode = CameraMode::Track;
		app.core.camera.settings.transformTrack.position = {0.2f, 0.3f, 0.4f};
		app.core.camera.Publish();
		app.Settle();
		app.Click("镜头随主角色朝向"); app.Settle();
		Check(app.core.camera.settings.followPlacementYaw, "camera-facing checkbox reaches the camera runtime");
		ImRect rangeRect;
		if (app.Find("VMD 运镜范围", rangeRect))
		{
			auto& io = ImGui::GetIO();
			io.AddMousePosEvent(rangeRect.Min.x + 90.0f, rangeRect.GetCenter().y); app.Frame();
			io.AddMouseButtonEvent(0, true); app.Frame();
			io.AddMouseButtonEvent(0, false); app.Settle();
			Check(app.core.camera.settings.vmdRangeScale < .95f && app.core.camera.settings.vmdRangeScale >= .3f,
				"VMD camera range slider updates the actual camera settings");
			app.Click("保存镜头设置"); app.Settle();
			Core restored;
			restored.configRoot = app.core.configRoot;
			Check(restored.LoadCameraSettings() && std::fabs(restored.camera.settings.vmdRangeScale - app.core.camera.settings.vmdRangeScale) < 1e-5f,
				"VMD camera range slider persists through the camera settings save button");
			Check(restored.camera.settings.followPlacementYaw, "camera-facing checkbox is saved by the existing save button");
		}
		Check(!app.ItemWithLabel("启用 GakuMotion 镜头接管") && !app.ItemWithLabel("启用 MMD 镜头接管"),
			"camera page has no separate takeover checkbox");
		app.Click("##camera_mode");
		Check(app.ItemWithLabel("游戏") && app.ItemWithLabel("VMD") && app.ItemWithLabel("跟随") &&
			app.ItemWithLabel("注视") && !app.ItemWithLabel("固定接管时镜头"),
			"camera page offers the same four modes as the player without Hold");
		const auto lagging = app.core.camera.ReadSnapshot().settings;
		app.contextPatch = [lagging](GuiContext& context) { context.cameraSnapshot.settings = lagging; };
		app.Click("跟随"); app.Settle();
		Check(app.core.camera.settings.enabled && app.core.camera.settings.mode == CameraMode::Follow &&
			app.core.camera.settings.followBehavior == FollowBehavior::FollowMove &&
			CameraControlModeIndex(app.core.gui.cameraDraft) == 2 && app.core.gui.cameraSettingsPending &&
			app.Text().find("镜头: 跟随") != std::string::npos,
			"page selection reaches Core and both controls retain the pending choice while snapshots lag");
		app.Click("##camera_quick_mode"); app.Click("镜头: 注视"); app.Settle();
		Check(app.core.camera.settings.enabled && app.core.camera.settings.followBehavior == FollowBehavior::LookAt &&
			CameraControlModeIndex(app.core.gui.cameraDraft) == 3 &&
			app.core.gui.cameraExpected == app.core.camera.settings,
			"player mode changes update the camera page's pending draft without reverting to an old snapshot");
		app.contextPatch = {};
		app.core.camera.Publish(); app.Settle();
		Check(!app.core.gui.cameraSettingsPending && CameraControlModeIndex(app.core.gui.cameraDraft) == 3,
			"both camera entry points acknowledge the new mode after the runtime snapshot arrives");
		app.Click("##camera_mode"); app.Click("游戏"); app.Settle();
		const auto* advanced = app.ItemWithLabel("高级镜头设置");
		Check(!app.core.camera.settings.enabled && !app.ItemWithLabel("##cam_pos_x") && !app.ItemWithLabel("##rate_x") &&
			advanced && (advanced->flags & ImGuiItemFlags_Disabled) &&
			app.Text().find("镜头: 游戏") != std::string::npos,
			"page Game selection releases takeover, synchronizes the player and disables inactive camera parameters");
	}

	void TestAuxDriveModeControls(const std::filesystem::path& root)
	{
		Harness app(root);
		app.windowHeight = 1400;
		app.core.gui.activePage = GuiPage::Motion;
		app.Settle();
		app.Click("高级动作设置"); app.Settle();
		ImRect header;
		if (app.Find("高级动作设置", header))
			if (auto* page = FindResponsiveWindow("/##gkmotion_main_content_"))
				page->Scroll.y = (std::max)(0.0f, page->Scroll.y + header.Min.y - page->InnerRect.Min.y - 40.0f);
		app.Settle();
		const char* labels[] = {"正常：拟合模型", "静默：锁定初始姿态", "归零：单位旋转",
		                        "回放：录制数据", "旧版：世界空间解算"};
		for (int mode = 1; mode < kAuxModeCount; ++mode)
		{
			app.Click("##aux_drive_mode"); app.Click(labels[mode]); app.Settle();
			Check(app.core.player.controller.auxDriveMode == mode, "auxiliary mode selector applies the chosen runtime mode");
		}
		app.core.player.controller.CycleAuxDriveMode(); app.Settle();
		Check(app.core.player.controller.auxDriveMode == kAuxNormal && app.Text().find(labels[0]) != std::string::npos,
		      "F8-style cycling is reflected in the selector");
		app.Click("##aux_drive_mode"); app.Click(labels[1]); app.Settle();
		app.Click("##aux_drive_mode"); app.Click(labels[0]); app.Settle();
		Check(app.core.player.controller.auxDriveMode == kAuxNormal, "selector restores normal mode directly");
		app.Click("记录手腕诊断"); app.Settle();
		Check(app.core.player.controller.wristDiagnosticPending && app.Text().find("诊断请求已发送") != std::string::npos,
		      "wrist diagnostic button reports that capture is waiting for a pose");
		app.core.player.controller.wristDiagnosticPending = false;
		app.core.player.controller.wristDiagnosticStatus = 2;
		app.core.player.controller.wristDiagnosticTime = 20.23f;
		app.core.player.controller.wristDiagnosticCount = 2;
		Check(app.Text().find("第 2 次") != std::string::npos, "completed wrist capture displays its updated count");
		app.core.player.controller.wristDiagnosticStatus = 3;
		Check(app.Text().find("记录失败") != std::string::npos, "unavailable logger is visible to the user");
		app.core.player.controller.wristTwistShare = -0.5f; app.Settle();
		app.Click("前臂扭转分担 [实验]"); app.Settle();
		Check(std::fabs(app.core.player.controller.wristTwistShare) < 0.2f,
		      "twist share slider queues its centered value to the active controller");
		app.core.player.controller.forearmAxisAdjustmentDeg = -30.0f; app.Settle();
		app.Click("前臂轴向校正 [实验]"); app.Settle();
		Check(std::fabs(app.core.player.controller.forearmAxisAdjustmentDeg) < 18.0f,
		      "forearm axis slider queues a centered correction");
		app.core.configRoot = app.fixture.string();
		app.core.LoadForearmAxisLock(); app.Settle();
		Check(app.core.forearmAxisLocked && app.core.player.controller.forearmAxisAdjustmentDeg == 45.0f &&
		      app.ItemWithLabel("前臂轴向校正 [实验]") &&
		      (app.ItemWithLabel("前臂轴向校正 [实验]")->flags & ImGuiItemFlags_Disabled),
		      "first launch defaults to a locked 45 degree forearm correction");
		app.Click("前臂轴向校正 [实验]"); app.Settle();
		Check(app.core.player.controller.forearmAxisAdjustmentDeg == 45.0f,
		      "locked forearm slider cannot alter the default correction");
		app.Click("锁定并保存前臂校正"); app.Settle();
		Check(!app.core.forearmAxisLocked && std::filesystem::exists(app.fixture / "forearm_axis_lock.json"),
		      "unlock control persists the unlocked setting");
		app.Click("前臂轴向校正 [实验]"); app.Settle();
		Check(std::fabs(app.core.player.controller.forearmAxisAdjustmentDeg) < 18.0f,
		      "unlocked forearm correction can be changed");
		app.Click("锁定并保存前臂校正"); app.Settle();
		Core reloaded;
		reloaded.configRoot = app.fixture.string();
		reloaded.LoadForearmAxisLock();
		Check(app.core.forearmAxisLocked && reloaded.forearmAxisLocked &&
		      std::fabs(reloaded.player.controller.forearmAxisAdjustmentDeg - app.core.player.controller.forearmAxisAdjustmentDeg) < .01f,
		      "locking saves the selected correction across a new core instance");
		const auto badFile = app.fixture / "forearm_axis_lock.json";
		{ std::ofstream out(badFile, std::ios::binary | std::ios::trunc); out << "invalid"; }
		reloaded.LoadForearmAxisLock();
		Check(!reloaded.forearmAxisLocked && reloaded.player.controller.forearmAxisAdjustmentDeg == 0.0f &&
		      !reloaded.SaveForearmAxisLock(true), "invalid saved calibration fails closed and is not overwritten");
	}

	void TestEnsembleControls(const std::filesystem::path& root)
	{
		Harness app(root);
		app.windowHeight = 1400;
		app.core.gui.activePage = GuiPage::Motion;
		app.core.player.state = PlaybackState::Preview;
		void* a = reinterpret_cast<void*>(0xa1000), *b = reinterpret_cast<void*>(0xb1000), *c = reinterpret_cast<void*>(0xc1000);
		app.core.PublishSceneActors({{a, 1, ""}, {b, 2, ""}, {c, 3, ""}});
        modelVisibility.clear(); app.core.fnApplyActorModelHidden = ApplyModelVisibility;
		app.Settle();
        const auto primaryToken=app.core.BuildGuiContext().sceneActors[0].token;
        app.Click("隐藏角色模型##primary_model"); app.Settle();
        Check(modelVisibility[primaryToken] && app.core.actorModelHidden.count(primaryToken), "primary model visibility control hides the selected actor");
        app.Click("隐藏角色模型##primary_model"); app.Settle();
        Check(!modelVisibility[primaryToken] && !app.core.actorModelHidden.count(primaryToken), "primary model visibility control restores the actor");
        const auto setPositionText = [&](const char* label, const char* text) {
            auto& io=ImGui::GetIO(); io.AddKeyEvent(ImGuiMod_Ctrl,true);
            if (!app.Click(label)) { io.AddKeyEvent(ImGuiMod_Ctrl,false); app.Frame(); return; }
            io.AddKeyEvent(ImGuiKey_A,true); app.Frame(); io.AddKeyEvent(ImGuiKey_A,false);
            io.AddKeyEvent(ImGuiMod_Ctrl,false); app.Frame(); io.AddInputCharactersUTF8(text); app.Frame(); app.Key(ImGuiKey_Enter); app.Settle();
        };
        setPositionText("##pos_x", "300");
        Check(app.core.player.controller.initialPositionOffset.x==256.0f, "main position clamps numeric input at positive 256");
        setPositionText("##pos_x", "0");
		ImRect mainPositionRect, ensembleHeaderRect;
		if (app.Find("##pos_x", mainPositionRect) && app.Find("多人同步播放", ensembleHeaderRect))
			Check(mainPositionRect.Min.y < ensembleHeaderRect.Min.y, "main placement is above multiplayer controls");
		app.Click("多人同步播放");
		app.Settle();
        Check(!app.ItemWithLabel("##ensemble_actor"), "new ensemble starts with no follower slots");
        app.Click("新增角色"); app.Settle();
        app.Click("删除角色", 0); app.Settle();
        Check(!app.core.gui.ensembleHiddenSlots.empty() && app.core.gui.ensembleHiddenSlots[0], "deleting an unbound role removes its row");
        app.Click("新增角色"); app.Settle();
        Check(!app.core.gui.ensembleHiddenSlots[0] && app.core.gui.ensembleVisibleSlots == 1, "adding a role reuses a removed slot");
        app.Click("新增角色"); app.Settle();
        app.Click("新增角色"); app.Settle();
        app.Click("新增角色"); app.Settle();
        Check(app.core.gui.ensembleVisibleSlots == 4, "each click adds a follower slot beyond the former limit");
        app.core.gui.ensembleVisibleSlots = 2; app.Settle();
		Check(app.ItemWithLabel("##ensemble_actor") && app.ItemWithLabel("##ensemble_motion"),
		      "ensemble panel exposes actor and motion selectors");
		Check(app.Text().find("物理：未绑定动作") != std::string::npos,
		      "unbound follower displays its physics status");
		const auto roster = app.core.BuildGuiContext().sceneActors;
		// Calibrate an actor before it has an ensemble binding.
		app.Click("多人同步播放"); app.Settle();
		if (auto* page = FindResponsiveWindow("/##gkmotion_main_content_")) page->Scroll.y = 0.0f;
		app.Settle();
		if (!app.ItemWithLabel("校正角色")) app.Click("高级动作设置");
		app.Settle();
		ImRect prebindHeader;
		if (app.Find("高级动作设置", prebindHeader))
			if (auto* page = FindResponsiveWindow("/##gkmotion_main_content_"))
				page->Scroll.y = (std::max)(0.0f, page->Scroll.y + prebindHeader.Min.y - page->InnerRect.Min.y - 30.0f);
		app.Settle();
		app.Click("校正角色"); app.Click((roster[2].label + "##arm_" + std::to_string(roster[2].token)).c_str()); app.Settle();
		Check(app.core.gui.armCalibrationToken == roster[2].token && app.Text().find("尚未绑定动作") != std::string::npos,
		      "unbound scene actor is selectable and identified as awaiting a motion");
		app.Click("+0.1°"); app.Settle();
		EnsembleRuntime::ArmCalibration preset;
		Check(app.core.ensemble.GetArmCalibration(roster[2].token, preset) && std::fabs(preset.degrees - 45.1f) < .01f,
		      "unbound actor accepts an independent calibration before binding");
		app.Click("高级动作设置"); app.Settle();
		app.Click("多人同步播放"); app.Settle();
		const std::string actorB = roster[1].label + "##ensemble_" + std::to_string(roster[1].token);
		const std::string actorC = roster[2].label + "##ensemble_" + std::to_string(roster[2].token);
		app.Click("##ensemble_actor", 0); app.Click(actorB.c_str());
		app.Click("##ensemble_motion", 0); app.Click("Song B##ensemble_motion_B");
		app.Click("绑定动作", 0); app.Settle();
		Check(app.core.ensemble.Followers()[0].actorToken == roster[1].token &&
		      app.core.ensemble.Followers()[0].motionKey == "B",
		      "first follower controls enqueue and bind its selected actor and clip");
		app.Click("##ensemble_actor", 1); app.Click(actorC.c_str());
		app.Click("##ensemble_motion", 1); app.Click("Song A##ensemble_motion_A");
		app.Click("绑定动作", 1); app.Settle();
		Check(app.core.ensemble.Followers()[1].actorToken == roster[2].token &&
		      app.core.ensemble.Followers()[1].motionKey == "A",
		      "second follower controls bind a different actor and clip");
        app.Click("隐藏角色模型##follower_model",0); app.Settle();
        Check(modelVisibility[roster[1].token] && app.core.actorModelHidden.count(roster[1].token) && !app.core.actorModelHidden.count(primaryToken),
              "follower model visibility affects only the bound actor");
        app.Click("隐藏角色模型##follower_model",0); app.Settle();
        Check(!modelVisibility[roster[1].token] && !app.core.actorModelHidden.count(roster[1].token), "follower model visibility restores independently");
        app.Click("站位与朝向",0); app.Settle();
        setPositionText("##ensemble_pos_z", "-300");
        Check(app.core.ensemble.Followers()[0].player->controller.initialPositionOffset.z==-256.0f, "follower position clamps numeric input at negative 256");
        setPositionText("##ensemble_pos_z", "0");
		app.core.followerPhysicsStatus[0] = "原生运行中";
		app.core.followerPhysicsStatus[1] = "内建（等待原生任务）";
		app.Settle();
		Check(app.Text().find("物理：原生运行中") != std::string::npos &&
		      app.Text().find("物理：内建（等待原生任务）") != std::string::npos,
		      "both follower rows show their independent actual physics status");
		const auto& f0 = app.core.ensemble.Followers()[0];
		const auto& f1 = app.core.ensemble.Followers()[1];
		const auto epoch = app.core.sceneActorRegistry.Epoch();
		Check(std::fabs(f1.player->controller.forearmAxisAdjustmentDeg - 45.1f) < .01f,
		      "the pre-binding calibration is applied when that actor is bound");
		app.core.ensemble.SetArmCalibration(1, f1.actorToken, epoch, f1.bindingGeneration, 2, 0, app.core.sceneActorRegistry);
		Check(f0.player->controller.forearmAxisAdjustmentDeg == 45.0f && f1.player->controller.forearmAxisAdjustmentDeg == 45.0f &&
		      f0.player->controller.wristTwistShare == 0.0f && f1.player->controller.wristTwistShare == 0.0f,
		      "both follower calibrations start independently at 45 degrees and zero share");
		Check(app.core.ensemble.SetArmCalibration(0, f0.actorToken, epoch, f0.bindingGeneration, 1, 27.5f, app.core.sceneActorRegistry) &&
		      f0.player->controller.forearmAxisAdjustmentDeg == 27.5f && f1.player->controller.forearmAxisAdjustmentDeg == 45.0f,
		      "editing one follower leaves the other unchanged");
		Check(!app.core.ensemble.SetArmCalibration(0, f0.actorToken, epoch, f0.bindingGeneration + 1, 1, 20, app.core.sceneActorRegistry) &&
		      f0.player->controller.forearmAxisAdjustmentDeg == 27.5f,
		      "a stale binding cannot be adjusted");
		Check(app.core.ensemble.SetArmCalibration(0, f0.actorToken, epoch, f0.bindingGeneration, 0, 0.5f, app.core.sceneActorRegistry) &&
		      app.core.ensemble.SetArmCalibration(0, f0.actorToken, epoch, f0.bindingGeneration, 2, 0, app.core.sceneActorRegistry) &&
		      f0.player->controller.forearmAxisAdjustmentDeg == 45.0f && f0.player->controller.wristTwistShare == 0.0f,
		      "reset restores 45 degrees and zero share");
		Check(app.core.ensemble.SetArmCalibration(0, f0.actorToken, epoch, f0.bindingGeneration, 3, 1, app.core.sceneActorRegistry) &&
		      !app.core.ensemble.SetArmCalibration(0, f0.actorToken, epoch, f0.bindingGeneration, 1, 20, app.core.sceneActorRegistry) &&
		      app.core.ensemble.SetArmCalibration(0, f0.actorToken, epoch, f0.bindingGeneration, 3, 0, app.core.sceneActorRegistry),
		      "follower lock prevents axis edits and can be released");
		app.Click("多人同步播放"); app.Settle();
		if (auto* page = FindResponsiveWindow("/##gkmotion_main_content_")) page->Scroll.y = 0.0f;
		app.Settle();
		if (!app.ItemWithLabel("校正角色")) app.Click("高级动作设置");
		app.Settle();
		ImRect armHeader;
		if (app.Find("高级动作设置", armHeader))
			if (auto* page = FindResponsiveWindow("/##gkmotion_main_content_"))
				page->Scroll.y = (std::max)(0.0f, page->Scroll.y + armHeader.Min.y - page->InnerRect.Min.y - 30.0f);
		app.Settle();
		app.Click("校正角色"); app.Click((roster[1].label + "##arm_" + std::to_string(roster[1].token)).c_str()); app.Settle();
		Check(app.core.gui.armCalibrationToken == roster[1].token, "calibration selector chooses the first follower");
		app.Click("+0.1°"); app.Settle();
		Check(std::fabs(f0.player->controller.forearmAxisAdjustmentDeg - 45.1f) < 0.01f &&
		      f1.player->controller.forearmAxisAdjustmentDeg == 45.0f,
		      "0.1 degree button adjusts only the selected follower");
		app.Click("设为 +45°"); app.Settle();
		Check(f0.player->controller.forearmAxisAdjustmentDeg == 45.0f, "45 degree shortcut reaches the selected follower");
		app.core.ensemble.SetArmCalibration(0, f0.actorToken, epoch, f0.bindingGeneration, 0, .5f, app.core.sceneActorRegistry);
		app.Click("重置前臂校正"); app.Settle();
		Check(f0.player->controller.wristTwistShare == 0.0f && f0.player->controller.forearmAxisAdjustmentDeg == 45.0f,
		      "actual reset button restores both follower settings");
		app.Click("高级动作设置"); app.Settle();
		app.Click("多人同步播放"); app.Settle();
		app.core.player.state = PlaybackState::Playing; app.Settle();
		const auto* actorCombo = app.ItemWithLabel("##ensemble_actor");
		Check(actorCombo && (actorCombo->flags & ImGuiItemFlags_Disabled),
		      "ensemble configuration is disabled while playback owns actors");
		const auto* positionControl = app.ItemWithLabel("##ensemble_pos_x");
		Check(positionControl && !(positionControl->flags & ImGuiItemFlags_Disabled),
		      "each follower position remains adjustable during playback");
		const auto* mainYaw = app.ItemWithLabel("##main_yaw");
		const auto* followerYaw = app.ItemWithLabel("##ensemble_yaw");
		Check(mainYaw && followerYaw && !(mainYaw->flags & ImGuiItemFlags_Disabled) &&
		      !(followerYaw->flags & ImGuiItemFlags_Disabled), "main and follower yaw controls remain usable during playback");
		ImRect yawRect;
		if (app.Find("##ensemble_yaw", yawRect, 0))
		{
			auto& input = ImGui::GetIO();
			const auto center = yawRect.GetCenter();
			input.AddMousePosEvent(center.x, center.y); app.Frame();
			input.AddMouseButtonEvent(0, true); app.Frame();
			input.AddMousePosEvent(center.x + 40.0f, center.y); app.Frame();
			input.AddMouseButtonEvent(0, false); app.Settle();
			Check(app.core.ensemble.Followers()[0].player->controller.initialYawDegrees > 0 &&
			      app.core.ensemble.Followers()[1].player->controller.initialYawDegrees == 0 &&
			      app.core.player.controller.initialYawDegrees == 0,
			      "turning one follower leaves the other two orientations unchanged");
		}
		ImRect positionRect;
		if (app.Find("##ensemble_pos_x", positionRect, 0))
		{
			auto& input = ImGui::GetIO();
			const auto center = positionRect.GetCenter();
			input.AddMousePosEvent(center.x, center.y); app.Frame();
			input.AddMouseButtonEvent(0, true); app.Frame();
			input.AddMousePosEvent(center.x + 40.0f, center.y); app.Frame();
			input.AddMouseButtonEvent(0, false); app.Settle();
			Check(app.core.ensemble.Followers()[0].player->controller.initialPositionOffset.x > 0.0f &&
			      app.core.ensemble.Followers()[1].player->controller.initialPositionOffset.x == 0.0f,
			      "dragging a follower's position updates that follower only");
			app.Click("重置角色站位", 0); app.Settle();
			Check(app.core.ensemble.Followers()[0].player->controller.initialPositionOffset.x == 0.0f &&
			      app.core.ensemble.Followers()[0].player->controller.initialYawDegrees == 0.0f,
			      "the follower reset clears both position and yaw while playing");
		}
		ImRect mainYawRect;
		if (app.Find("##main_yaw", mainYawRect))
		{
			auto& input = ImGui::GetIO();
			const auto center = mainYawRect.GetCenter();
			input.AddMousePosEvent(center.x, center.y); app.Frame();
			input.AddMouseButtonEvent(0, true); app.Frame();
			input.AddMousePosEvent(center.x + 35.0f, center.y); app.Frame();
			input.AddMouseButtonEvent(0, false); app.Settle();
			Check(app.core.player.controller.initialYawDegrees > 0 &&
			      app.core.ensemble.Followers()[1].player->controller.initialYawDegrees == 0,
			      "main yaw adjusts only the primary actor");
			app.Click("重置站位"); app.Settle();
			Check(app.core.player.controller.initialYawDegrees == 0, "main placement reset clears yaw");
		}
		app.core.player.state = PlaybackState::Preview; app.Settle();
		app.Click("解除绑定", 0); app.Settle();
		Check(!app.core.ensemble.Followers()[0].player && app.core.ensemble.Followers()[1].player,
		      "removing one follower leaves the other binding intact");
        app.Click("删除角色", 1); app.Settle();
        Check(!app.core.ensemble.Followers()[1].player && app.core.gui.ensembleHiddenSlots[1],
              "deleting a bound role clears only its binding and removes its row");
		Check(!app.core.ensemble.SetSceneArmCalibration(roster[2].token, epoch + 1, 1, 12, app.core.sceneActorRegistry),
		      "stale scene roster cannot modify a calibration");
		app.core.ensemble.SetSceneArmCalibration(roster[2].token, epoch, 1, 33, app.core.sceneActorRegistry);
		app.core.SetTargetActor(c);
		Check(app.core.player.controller.targetActor == c && app.core.player.controller.forearmAxisAdjustmentDeg == 33.0f,
		      "a configured scene actor retains its calibration when selected as primary");
		app.core.SetTargetActor(a);
		Check(app.core.player.controller.targetActor == a && app.core.player.controller.forearmAxisAdjustmentDeg != 33.0f,
		      "switching primary actors restores each actor's own calibration");
	}
	void TestFormationAlignment(const std::filesystem::path& root)
	{
		Harness app(root);
		app.windowHeight = 1400;
		app.core.gui.activePage = GuiPage::Motion;
		app.core.player.state = PlaybackState::Preview;
		void* a = reinterpret_cast<void*>(0xa2000), *b = reinterpret_cast<void*>(0xb2000), *c = reinterpret_cast<void*>(0xc2000);
		formationPositions = {{a,{2,0,5}}, {b,{11,0,7}}, {c,{-3,0,10}}};
		formationRotations = {{a,Quaternion::FromEulerDegreesXYZ(0,30,0)}, {b,Quaternion::FromEulerDegreesXYZ(0,-40,0)},
		                      {c,Quaternion::FromEulerDegreesXYZ(0,90,0)}};
		app.core.configRoot = (app.fixture / "formation-config").string();
		app.core.ensemblePresetPath = app.core.configRoot + "/ensemble_position_presets.json";
		app.core.fnReadFormationOrigin = FormationOrigin;
		app.core.player.controller.fnGetWorldPosition = FormationPosition;
		app.core.player.controller.fnGetWorldRotation = FormationRotation;
		app.core.PublishSceneActors({{a,1,""},{b,2,""},{c,3,""}});
		app.core.player.controller.SetInitialYawDegrees(20);
		app.core.player.clip.format = MotionClip::Format::kGkClip;
		app.core.player.clip.root_positions = {Vector3{}};
		const auto roster = app.core.BuildGuiContext().sceneActors;
		const auto epoch = app.core.sceneActorRegistry.Epoch();
		Check(app.core.ensemble.Set(0, roster[1].token, epoch, app.core.motions[1], 0, app.core.sceneActorRegistry,
		                            app.core.player, app.core.globalOverrides, true) &&
		      app.core.ensemble.Set(1, roster[2].token, epoch, app.core.motions[0], 0, app.core.sceneActorRegistry,
		                            app.core.player, app.core.globalOverrides, true), "formation test binds both source tracks");
		auto bind = [](MotionPlayer& player, void* actor)
		{
			IdolBoneBinding binding; binding.actor = actor; binding.actorTransform = actor; binding.bindPoseCaptured = true;
			binding.clipGroundAnchored = true; player.controller.bindings[actor] = binding;
		};
		bind(app.core.player, a);
		auto& f0 = *app.core.ensemble.Followers()[0].player;
		auto& f1 = *app.core.ensemble.Followers()[1].player;
		bind(f0, b); bind(f1, c);
		app.Settle();
		if (!app.ItemWithLabel("以主角色对齐原曲队形")) app.Click("多人同步播放");
		app.Settle();
		app.Click("以主角色对齐原曲队形"); app.Settle();
		const Quaternion basis = Quaternion::FromEulerDegreesXYZ(0,50,0);
		const Vector3 expected = formationPositions[a] + basis.Rotate({1,0,0});
		const Vector3 actual = formationPositions[b] + f0.controller.initialPositionOffset;
		Check(std::fabs(actual.x-expected.x)<1e-4f && std::fabs(actual.z-expected.z)<1e-4f &&
		      std::fabs(f0.controller.initialYawDegrees-90.0f)<1e-4f &&
		      std::fabs(f1.controller.initialYawDegrees+40.0f)<1e-4f,
		      "button restores source formation and compensates each actor's native facing");
		const Quaternion followerBasis = Quaternion::FromEulerDegreesXYZ(0,f0.controller.initialYawDegrees,0) * formationRotations[b];
		const Vector3 travel = followerBasis.Rotate({0,0,1}), mainTravel = basis.Rotate({0,0,1});
		Check(std::fabs(travel.x-mainTravel.x)<1e-4f && std::fabs(travel.z-mainTravel.z)<1e-4f,
		      "all source motion travel uses the primary actor's world-facing basis");
		const auto firstOffset = f0.controller.initialPositionOffset;
		app.Click("以主角色对齐原曲队形"); app.Settle();
		Check(std::fabs(f0.controller.initialPositionOffset.x-firstOffset.x)<1e-4f &&
		      std::fabs(f0.controller.initialPositionOffset.z-firstOffset.z)<1e-4f,
		      "repeating formation alignment does not accumulate offsets");
		formationSourceUnavailable = true;
		app.Click("以主角色对齐原曲队形"); app.Settle();
		Check(std::fabs(f0.controller.initialPositionOffset.x-firstOffset.x)<1e-4f &&
		      app.core.ensembleNotice.find("原始 VMD") != std::string::npos,
		      "missing source fails visibly without changing actor placement");
		formationSourceUnavailable = false;
		Check(!app.ItemWithLabel("保存当前多人站位"), "position preset controls are hidden");
		app.core.QueueEnsemblePresetCommand(Core::GuiAction::SaveEnsemblePreset, "默认队形"); app.Settle();
		Check(app.core.ensemblePresets.size() == 1 && app.core.ensemblePresetNotice.find("已保存") != std::string::npos,
		      "preset command writes the selected three-role position preset");
		Core reloaded;
		reloaded.configRoot = app.core.configRoot;
		reloaded.ensemblePresetPath = app.core.ensemblePresetPath;
		Check(reloaded.LoadEnsemblePresetFile() && reloaded.ensemblePresets.size() == 1,
		      "formation position preset reloads in a new core instance");
		const Vector3 desiredA = formationPositions[a] + app.core.player.controller.initialPositionOffset;
		const Vector3 desiredB = formationPositions[b] + f0.controller.initialPositionOffset;
		const Vector3 desiredC = formationPositions[c] + f1.controller.initialPositionOffset;
		formationPositions[a] = {15,0,-3}; formationPositions[b] = {-2,0,4}; formationPositions[c] = {9,0,3};
		formationRotations[a] = Quaternion::FromEulerDegreesXYZ(0,-15,0);
		formationRotations[b] = Quaternion::FromEulerDegreesXYZ(0,10,0);
		formationRotations[c] = Quaternion::FromEulerDegreesXYZ(0,5,0);
		app.core.player.controller.SetInitialPositionOffset({}); app.core.player.controller.SetInitialYawDegrees(0);
		f0.controller.SetInitialPositionOffset({}); f0.controller.SetInitialYawDegrees(0);
		f1.controller.SetInitialPositionOffset({}); f1.controller.SetInitialYawDegrees(0);
		app.core.QueueEnsemblePresetCommand(Core::GuiAction::ApplyEnsemblePreset, "默认队形"); app.Settle();
		auto near = [](const Vector3& x, const Vector3& y) { return std::fabs(x.x-y.x)<1e-4f && std::fabs(x.y-y.y)<1e-4f && std::fabs(x.z-y.z)<1e-4f; };
		Check(near(formationPositions[a] + app.core.player.controller.initialPositionOffset, desiredA) &&
		      near(formationPositions[b] + f0.controller.initialPositionOffset, desiredB) &&
		      near(formationPositions[c] + f1.controller.initialPositionOffset, desiredC) &&
		      std::fabs(app.core.player.controller.initialYawDegrees - 65.0f) < .001f &&
		      std::fabs(f0.controller.initialYawDegrees - 40.0f) < .001f &&
		      std::fabs(f1.controller.initialYawDegrees - 45.0f) < .001f,
		      "preset restores world positions and facing even after actor spawn orientations change");
		{ std::ofstream out(app.core.ensemblePresetPath, std::ios::binary | std::ios::trunc); out << "broken preset"; }
		app.core.QueueEnsemblePresetCommand(Core::GuiAction::SaveEnsemblePreset, "默认队形");
		app.core.ProcessPendingGuiCommands();
		std::ifstream brokenFile(app.core.ensemblePresetPath, std::ios::binary);
		std::string preserved((std::istreambuf_iterator<char>(brokenFile)), std::istreambuf_iterator<char>());
		Check(preserved == "broken preset" && app.core.ensemblePresetNotice.find("无效") != std::string::npos,
		      "saving never overwrites an invalid existing preset file");
		const Vector3 appliedB = f0.controller.initialPositionOffset;
		app.core.QueueEnsemblePresetCommand(Core::GuiAction::ApplyEnsemblePreset, "默认队形");
		app.core.sceneActorRegistry.Publish({{a,1,""},{b,2,""}});
		app.core.ProcessPendingGuiCommands();
		Check(near(f0.controller.initialPositionOffset, appliedB) && app.core.ensemblePresetNotice.find("变化") != std::string::npos,
		      "a queued preset cannot affect actors after the scene roster changes");
		{ std::ofstream out(app.core.ensemblePresetPath, std::ios::binary | std::ios::trunc); out << "broken preset"; }
		Check(!reloaded.LoadEnsemblePresetFile() && reloaded.ensemblePresets.size() == 1,
		      "invalid preset file is rejected without discarding the last valid snapshot");
		app.core.player.controller.bindings.clear();
	}

}

void ImGuiTestEngineHook_ItemAdd(ImGuiContext* context, ImGuiID id, const ImRect& rect, const ImGuiLastItemData* data)
{
	if (!id) return;
	if (items.find(id) == items.end()) order.push_back(id);
	items[id].rect = rect;
	items[id].flags = data ? data->InFlags : 0;
	items[id].inComboPopup = context->CurrentWindow && id != context->CurrentWindow->ID &&
		std::string_view(context->CurrentWindow->Name).find("##Combo_") != std::string_view::npos;
	// This vendored BeginCombo emits ItemAdd but no ItemInfo. Identify its real
	// submitted item by the current ID stack without changing production code.
	if (context->CurrentWindow && !context->CurrentWindow->IDStack.empty())
	{
		for (const char* label : {"##play_mode", "##playback_speed", "##camera_quick_mode", "##physics_engine_select", "##drive_actor_combo", "##camera_mode", "跟随部位", "##ensemble_actor", "##ensemble_motion", "##aux_drive_mode", "校正角色", "文件夹", "灯光效果", "灯光配色", "下次摄影背景", "原生灯光模板"})
			if (ImHashStr(label, 0, context->CurrentWindow->IDStack.back()) == id) items[id].label = label;
		// ColorEdit3 pushes its label, then adds a "##ColorButton" swatch with no ItemInfo.
		const auto& stack = context->CurrentWindow->IDStack;
		if (stack.Size >= 2 && ImHashStr("##ColorButton", 0, stack.back()) == id)
			for (const char* label : {"颜色 1", "颜色 2", "颜色 3", "颜色 4"})
				if (ImHashStr(label, 0, stack[stack.Size - 2]) == stack.back()) items[id].label = label;
	}
}
void ImGuiTestEngineHook_ItemInfo(ImGuiContext*, ImGuiID id, const char* label, ImGuiItemStatusFlags status)
{
	if (id)
	{
		// Tabs report ItemInfo before ItemAdd in the vendored ImGui build.
		if (items.find(id) == items.end()) order.push_back(id);
		items[id].label = label ? label : "";
		items[id].status = status;
	}
}
void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}
const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID id)
{
	const auto found = items.find(id);
	return found == items.end() ? nullptr : found->second.label.c_str();
}

int main(int argc, char** argv)
{
	const auto root = argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::current_path();
	ImGui::CreateContext();
	auto& io = ImGui::GetIO();
	io.DisplaySize = ImVec2(1120, 900);
	io.IniFilename = nullptr;
	io.LogFilename = nullptr;
	unsigned char* pixels = nullptr;
	int width = 0, height = 0;
	io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
	GImGui->TestEngineHookItems = true;
	TestPlaybackAndTrackTimingGui(root);
	TestResponsiveLibraryAndStageLayout(root);
	{
		Harness app(root);
		app.windowWidth = 330.0f;
		app.contextPatch = [](GuiContext& context) { context.injectionAllowed = true; };
		app.Settle();
		const auto* library = app.ItemWithLabel("曲库");
		const auto* motion = app.ItemWithLabel("动作");
		Check(library && motion && motion->rect.Min.x > library->rect.Min.x &&
			motion->rect.Min.y == library->rect.Min.y, "compact navigation puts the main pages in a row");
		app.Click("动作");
		Check(app.core.gui.activePage == GuiPage::Motion && app.ItemWithLabel("表情幅度"),
			"compact navigation opens the motion page with a dedicated facial section");
	}
	TestStageLightingGui(root);
	TestEmptyNativeLiveGui(root);
	TestNativeLiveGui(root);
	TestCameraPursuitControls(root);
	TestCameraFollowTargetControls(root);
	TestUnifiedCameraModeControls(root);
	TestAuxDriveModeControls(root);
	TestEnsembleControls(root);
	TestFormationAlignment(root);
	{
		// Outside Photography the panel is disabled, but the lighting template
		// decides the next stage load and must be choosable and saved there.
		Harness app(root);
		const auto config = app.fixture / "config-lighting";
		std::filesystem::create_directories(config);
		app.core.configRoot = config.string();
		app.contextPatch = [](GuiContext& context) { context.injectionAllowed = false; };
		app.Settle();
		app.Click("Live 舞台灯光（下次进入偶像摄影时生效）"); app.Settle();
		app.Click("灯光效果"); app.Click("原生模板 · 跟随曲库节拍"); app.Settle();
		app.core.ProcessPendingStageLoadCommands();
		Check(app.core.stageManager.settings.liveLighting.mode == stage_light::Mode::SongTimeline,
			"disabled panel lighting choice reaches the next-load preference");
		stage_load::Settings saved; std::string error;
		Check(saved.Load((config / "stage.json").string(), error) && saved.lighting.mode == stage_light::Mode::SongTimeline,
			"disabled panel lighting choice is saved before entering Photography");
		Check(app.Text().find("无需再切换一次") != std::string::npos,
			"disabled panel explains that the next Photography entry uses the choice directly");
	}
	{
		Harness app(root);
		app.core.gui.activePage = GuiPage::Motion;
		app.contextPatch = [](GuiContext& context) { context.injectionAllowed = true; };
		app.Settle();
		app.Click("右转 90°"); app.Settle();
		Check(app.core.player.controller.initialYawDegrees == 90.0f, "turn right button sets facing +90");
		app.Click("转身 180°"); app.Settle();
		Check(app.core.player.controller.initialYawDegrees == -90.0f, "turn around wraps facing into range");
		app.Click("左转 90°"); app.Settle();
		Check(app.core.player.controller.initialYawDegrees == 180.0f, "turn left button subtracts 90");
		app.Click("重置朝向"); app.Settle();
		Check(app.core.player.controller.initialYawDegrees == 0.0f, "reset facing returns to native facing");
		app.Click("让角色面向镜头"); app.Settle();
		Check(app.Text().find("无法读取角色或游戏镜头位置") != std::string::npos,
			"face camera without a target reports why nothing turned");
	}
	{
		const ImGuiConfigFlags originalConfigFlags = io.ConfigFlags;
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; // Escape closes native combo popups.
		Harness app(root);
		app.core.gui.activePage = GuiPage::Motion;
		std::vector<GuiSceneActor> roster;
		actorSelections = 0; selectedActorToken = 0; selectedActorEpoch = 0;
		app.contextPatch = [&](GuiContext& context) {
			context.injectionAllowed = true;
			context.sceneActors = roster;
			context.actorRosterEpoch = 77;
			context.fnSelectTargetActor = SelectSceneActor;
			context.targetActorLabel.clear();
			for (auto& actor : context.sceneActors)
			{
				actor.selected = actor.token == selectedActorToken;
				if (actor.selected) context.targetActorLabel = actor.label;
			}
		};
		const auto rowCount = [] {
			int result = 0;
			for (ImGuiID id : order)
				if (items.at(id).inComboPopup && !items.at(id).label.empty()) ++result;
			return result;
		};
		app.Settle();
		const auto* emptyCombo = app.ItemWithLabel("##drive_actor_combo");
		Check(emptyCombo && (emptyCombo->flags & ImGuiItemFlags_Disabled) &&
			app.Text().find("当前场景没有可驱动角色") != std::string::npos,
			"empty scene disables the real actor selector and explains why");
		app.Click("##drive_actor_combo");
		Check(actorSelections == 0 && rowCount() == 0, "empty actor selector cannot submit a target or open phantom rows");

		roster = {{101, "花海咲季", true}}; selectedActorToken = 101;
		app.Settle(); app.Click("##drive_actor_combo");
		Check(rowCount() == 1 && app.ItemWithLabel("花海咲季##actor_101"),
			"one scene actor produces exactly one named dropdown row");
		app.Key(ImGuiKey_Escape); app.Settle();
		roster.push_back({202, "月村手毬", false});
		app.Settle(); app.Click("##drive_actor_combo");
		Check(rowCount() == 2 && app.ItemWithLabel("花海咲季##actor_101") && app.ItemWithLabel("月村手毬##actor_202"),
			"two scene actors produce exactly two rows without all-actors or identity choices");
		app.Click("月村手毬##actor_202");
		Check(actorSelections == 1 && selectedActorToken == 202 && selectedActorEpoch == 77,
			"actual actor choice submits that actor token and the displayed roster epoch exactly once");
		Check(app.Text().find("月村手毬") != std::string::npos,
			"actor selector displays the selected scene character name after dispatch");
		roster = {{202, "月村手毬", true}};
		app.Settle(); app.Click("##drive_actor_combo");
		Check(rowCount() == 1 && !app.ItemWithLabel("花海咲季##actor_101"),
			"actor dropdown removes departed scene actors on the next snapshot");
		app.Key(ImGuiKey_Escape); app.Settle();
		const auto ordinaryText = app.Text();
		Check(!app.ItemWithLabel("只驱动当前绑定角色") && !app.ItemWithLabel("下一个场景角色") &&
			!app.ItemWithLabel("驱动全部场景角色") && !app.ItemWithLabel("##facial_actor_combo") &&
			!app.ItemWithLabel("实验：Miku 嘴形拟合") && ordinaryText.find("表情适配角色") == std::string::npos &&
			ordinaryText.find("实验：视线") == std::string::npos && ordinaryText.find("表情随驱动角色自动适配") != std::string::npos,
			"ordinary Motion page exposes one actor selector and automatic facial adaptation without experimental controls");

		app.core.gui.activePage = GuiPage::Developer;
		app.core.gui.developerMode = false;
		app.Settle();
		Check(!app.ItemWithLabel("实验：Miku 嘴形拟合") && !app.ItemWithLabel("DesktopOn（强制桌面追焦）"),
			"developer motion experiments stay hidden while developer mode is off");
		app.core.gui.developerMode = true;
		app.Settle(); app.Click("动作", 1); app.Settle();
		const auto* waistCheckbox = app.ItemWithLabel("实验：腰部支撑（默认开启）");
		Check(waistCheckbox && (waistCheckbox->status & ImGuiItemStatusFlags_Checked), "developer waist support is checked by default");
		app.Click("实验：腰部支撑（默认开启）");
		Check(!app.core.player.controller.IsExperimentalWaistSupportEnabled(), "developer waist checkbox disables support");
		app.Click("实验：腰部支撑（默认开启）");
		Check(app.core.player.controller.IsExperimentalWaistSupportEnabled(), "developer waist checkbox reenables support");
		const auto* fitCheckbox = app.ItemWithLabel("实验：Miku 嘴形拟合");
		Check(fitCheckbox && (fitCheckbox->status & ImGuiItemStatusFlags_Checked) && app.core.player.controller.facialMikuMouthFit,
			"developer Motion tab exposes the Miku experiment checked by default");
		app.Click("实验：Miku 嘴形拟合");
		Check(app.core.config.facialMikuMouthFit == 0, "developer Miku experiment checkbox actually disables the configured fit");
		app.Click("实验：Miku 嘴形拟合");
		Check(app.core.config.facialMikuMouthFit == 1, "developer Miku experiment checkbox can reenable the configured fit");
		const auto gazeText = app.Text();
		const auto* gazeControl = app.ItemWithLabel("DesktopOn（强制桌面追焦）");
		const auto* gazeWeight = app.ItemWithLabel("##eye_slider");
		Check(gazeText.find("实验：视线") != std::string::npos && gazeText.find("尚未接入视线控制器") != std::string::npos &&
			gazeText.find("尚未完成实机验收") != std::string::npos && gazeText.find("独立对视") == std::string::npos &&
			gazeControl && (gazeControl->flags & ImGuiItemFlags_Disabled) && gazeWeight && (gazeWeight->flags & ImGuiItemFlags_Disabled),
			"developer gaze reports its real unavailable experimental state and disables modes and weights");
		const auto gazeMode = app.core.lookAt.gazeMode.load();
		app.Click("DesktopOn（强制桌面追焦）");
		Check(app.core.lookAt.gazeMode.load() == gazeMode && app.core.config.gazeMode == -1,
			"clicking unavailable gaze cannot change the live mode or configuration");
		io.ConfigFlags = originalConfigFlags;
	}
	{
		Harness app(root);
		app.Frame(); app.Frame();
		app.core.configRoot = (app.fixture / "config").string();
		app.Settle();
		ImRect volumeRect;
		if (app.Find("音乐音量", volumeRect))
		{
			auto& input = ImGui::GetIO();
			input.AddMousePosEvent(volumeRect.Min.x + 35.0f, volumeRect.GetCenter().y); app.Frame();
			input.AddMouseButtonEvent(0, true); app.Frame();
			input.AddMouseButtonEvent(0, false); app.Frame(); app.Frame();
			Check(app.core.player.musicVolume < 0.5f &&
				std::filesystem::exists(app.fixture / "config" / "music_volume.json"),
				"actual music volume slider changes the player and saves on release");
			Core restored; restored.configRoot = app.core.configRoot;
			Check(restored.LoadMusicVolume() && std::fabs(restored.player.musicVolume - app.core.player.musicVolume) < .001f,
				"actual slider value is restored by a fresh player");
		}
		app.contextPatch = [](GuiContext& context) { context.musicVolumeSupport = -1; };
		app.Settle();
		Check(app.Text().find("当前音乐后端不支持独立音量") != std::string::npos,
			"unavailable audio volume control is disclosed in the player");
		app.contextPatch = {};
        const float libraryTopBefore = app.LibraryTableWindow() ? app.LibraryTableWindow()->Pos.y : -1.0f;
		app.Click("##row", 1);
        const float libraryTopAfter = app.LibraryTableWindow() ? app.LibraryTableWindow()->Pos.y : -2.0f;
        Check(libraryTopBefore >= 0 && std::fabs(libraryTopAfter-libraryTopBefore)<.1f, "selecting a song does not shift the library table");
		Check(app.core.gui.selectedLibraryKey == "B", "actual library single click browses B");
		Check(app.core.currentMotionIndex == 0 && app.core.loadedMotionKey == "A" &&
			app.core.player.loadedMotionFile == app.core.motions[0].motionFile,
			"browsing B preserves Core loaded identity A");

		app.Click("##play_mode");
		app.Click("列表循环");
		Check(app.core.playlist.mode == PlaylistMode::ListLoop && !app.core.player.loop,
			"actual play-mode combo dispatches SetMode rather than SaveList");

		app.Click("设置");
		for (const auto& choice : std::vector<std::pair<const char*, int>>{{"关闭", 0}, {"原生物理（默认，实验性）", 2}, {"内建物理", 1}})
		{
			app.Click("##physics_engine_select");
			app.Click(choice.first);
			Check(app.core.config.secondaryPhysicsBackend == choice.second && app.core.guiPhysicsBackend.load() == choice.second,
				"actual physics combo value reaches the Core consumer");
		}

		app.Click("##camera_quick_mode");
		Check(!app.ItemWithLabel("镜头: 固定") && app.ItemWithLabel("镜头: 游戏") && app.ItemWithLabel("镜头: VMD") &&
			app.ItemWithLabel("镜头: 跟随") && app.ItemWithLabel("镜头: 注视"),
			"quick camera offers four modes and removes the fixed-camera choice");
		app.Click("镜头: 注视");
		app.Click("##camera_quick_mode"); app.Click("镜头: 游戏");
		Check(!app.core.camera.settings.enabled && app.core.camera.settings.mode == CameraMode::Follow &&
			app.core.camera.settings.followBehavior == FollowBehavior::LookAt,
			"quick game-camera choice disables takeover while preserving GM mode");
		Check(app.Text().find("镜头: 游戏") != std::string::npos, "quick camera displays disabled takeover as game camera");
		app.Click("##camera_quick_mode"); app.Click("镜头: VMD");
		Check(app.core.camera.settings.enabled && app.core.camera.settings.mode == CameraMode::Track && !app.core.camera.settings.followActor,
			"quick VMD choice reenables Track mode");
		app.Click("##camera_quick_mode"); app.Click("镜头: 跟随");
		Check(app.core.camera.settings.mode == CameraMode::Follow && app.core.camera.settings.followActor &&
			app.core.camera.settings.followBehavior == FollowBehavior::FollowMove, "quick follow choice consumes FollowMove");
		app.Click("##camera_quick_mode"); app.Click("镜头: 注视");
		Check(app.core.camera.settings.mode == CameraMode::Follow && app.core.camera.settings.followActor &&
			app.core.camera.settings.followBehavior == FollowBehavior::LookAt, "quick look-at choice consumes LookAt");

		app.core.player.state = PlaybackState::Paused;
		app.core.player.audioStarted = true;
		app.core.player.currentTime = 1.25f;
		app.Frame();
		app.Click("##play");
		Check(app.core.player.state == PlaybackState::Playing && audioResumes == 1 && audioPlays == 0,
			"paused play button consumes Resume without reopening audio");
		app.Click("##pause");
		Check(app.core.player.state == PlaybackState::Paused && audioPauses == 1, "pause button consumes Pause");

		app.Type("##transport_time", "00:12.500");
		app.Click("定位##transport_time");
		Check(app.core.player.currentTime == 12.5f, "time input survives focus moving to its actual locate button");
		app.Type("##transport_time", "5.125"); app.Key(ImGuiKey_Enter);
		Check(app.core.player.currentTime == 5.125f, "decimal seconds commit through actual InputText Enter");
		app.Type("##transport_time", "NaN"); app.Key(ImGuiKey_Enter);
		Check(app.core.player.currentTime == 5.125f && !app.core.gui.transportNavigation.error.empty(),
			"invalid time preserves position and displays inline error");
		app.Type("##transport_frame", "750"); app.Key(ImGuiKey_Enter);
		Check(app.core.player.currentTime == 12.5f && app.core.player.state == PlaybackState::Paused,
			"actual sample-frame input dispatches SeekFrame at clip fps");
		app.Click("下一帧");
		Check(app.core.player.navigationFrame == 751, "next-frame button reaches actual relative command consumer");
		app.Click("上一帧");
		Check(app.core.player.navigationFrame == 750, "previous-frame button reaches actual relative command consumer");
		app.Type("##transport_frame", "9000"); app.Key(ImGuiKey_Enter);
		Check(app.core.player.navigationFrame == 750 && !app.core.gui.transportNavigation.error.empty(),
			"out-of-range frame input cannot alter current position");

		app.Type("##transport_time", "9.750");
		++app.core.injectionSession; app.Frame();
		Check(!app.core.gui.transportNavigation.editingTime && std::string(app.core.gui.transportNavigation.time) == "00:12.500",
			"scene session change clears an unsubmitted time draft");
		app.Click("定位##transport_time");
		Check(app.core.player.currentTime == 12.5f, "old session time draft cannot move the current session");
		app.Type("##transport_frame", "100");
		app.Click("##stop");
		Check(app.core.player.state == PlaybackState::Stopped && !app.core.gui.transportNavigation.editingFrame &&
			std::string(app.core.gui.transportNavigation.frame) == "0", "Stop invalidates the pending frame draft");

		app.Click("曲库");
		app.core.player.state = PlaybackState::Playing;
		app.core.player.currentTime = 4.0f;
		app.core.config.autoPlayOnSelect = true;
		app.Frame();
		app.Click("加载预览");
		Check(app.core.loadedMotionKey == "B" && app.core.currentMotionIndex == 1 && app.core.player.state == PlaybackState::Preview &&
			app.core.player.currentTime == 0 && audioPlays == 0,
			"explicit preview of B stays still even while A played and autoplay-on-select is enabled");
		app.core.gui.activePage = GuiPage::Motion;

		for (const float width : {720.0f, 1024.0f, 360.0f})
		{
			app.windowWidth = width;
			app.core.gui.transportNavigation.error.clear();
			app.Settle();
			auto* transport = app.TransportWindow();
			Check(transport != nullptr, "actual transport child is available for layout measurements");
			if (!transport) continue;
			const float normalHeight = transport->Size.y;
			const float blank = transport->Size.y - transport->ContentSize.y - transport->WindowPadding.y * 2.0f;
			std::printf("LAYOUT: host=%.0f transport=%.0f height=%.0f content=%.0f blank=%.0f\n",
				width, transport->Size.x, transport->Size.y, transport->ContentSize.y, blank);
			Check(blank >= -.5f && blank <= ImGui::GetFrameHeightWithSpacing(),
				"settled normal transport has at most one row of trailing blank space");
			Check(transport->ScrollMax.y <= .5f && std::fabs(app.core.gui.transportMeasuredHeight - normalHeight) <= .5f,
				"shell reservation and actual transport content fit the measured height");
			app.core.loadedSourceChanged = true;
			app.Settle();
			transport = app.TransportWindow();
			const auto updateText = app.Text();
			std::printf("SOURCE LAYOUT: host=%.0f height=%.0f content=%.0f scroll=%.0f found=%d\n", width,
				transport->Size.y, transport->ContentSize.y, transport->ScrollMax.y, updateText.find("曲目文件已更新") != std::string::npos);
			Check(transport->Size.y > normalHeight && transport->ScrollMax.y <= .5f &&
				updateText.find("曲目文件已更新") != std::string::npos,
				"source update is actionable in the transport and expands without clipping");
			app.core.loadedSourceChanged = false;
			app.core.loadedSourceMissing = true;
			app.Settle();
			const auto missingText = app.Text();
			std::printf("MISSING LAYOUT: host=%.0f height=%.0f content=%.0f scroll=%.0f found=%d\n", width,
				transport->Size.y, transport->ContentSize.y, transport->ScrollMax.y, missingText.find("曲目源文件已移除") != std::string::npos);
			Check(app.TransportWindow()->ScrollMax.y <= .5f && missingText.find("曲目源文件已移除") != std::string::npos,
				"missing source is visible outside the library page without clipping");
			app.core.loadedSourceMissing = false;
			app.core.gui.transportNavigation.error = "时间格式无效：请输入非负秒数或 mm:ss.mmm。请检查输入后重新定位。";
			app.Settle();
			transport = app.TransportWindow();
			Check(transport->Size.y > normalHeight && transport->ScrollMax.y <= .5f,
				"inline error expands actual transport height without clipping");
			const float originalDuration = app.core.player.clip.duration_seconds;
			app.core.player.clip.duration_seconds = .5f;
			app.Settle();
			transport = app.TransportWindow();
			Check(transport->Size.y > normalHeight && transport->ScrollMax.y <= .5f,
				"combined timebase warning and error remain fully visible");
			app.core.player.clip.duration_seconds = originalDuration;
			app.core.gui.transportNavigation.error.clear();
			app.Settle();
			Check(std::fabs(app.TransportWindow()->Size.y - normalHeight) <= .5f,
				"removing messages restores compact transport height");
		}
		app.windowWidth = 720.0f;
		app.fontScale = 1.35f;
		app.Settle();
		if (auto* transport = app.TransportWindow())
		{
			const float blank = transport->Size.y - transport->ContentSize.y - transport->WindowPadding.y * 2.0f;
			Check(transport->ScrollMax.y <= .5f && blank <= ImGui::GetFrameHeightWithSpacing() &&
				std::fabs(app.core.gui.transportMeasuredFontSize - ImGui::GetFontSize()) < .01f,
				"font-size change invalidates the cache and settles without clipping or excess blank rows");
		}
		app.windowWidth = 360.0f;
		app.fontScale = 1.0f;
		app.core.gui.activePage = GuiPage::Library;
		app.core.loadedSourceChanged = true;
		app.Settle();
		const auto narrowLibraryText = app.Text();
		if (auto* transport = app.TransportWindow())
		{
			std::printf("LIBRARY SOURCE LAYOUT: y=%.0f height=%.0f content=%.0f scroll=%.0f clip=%.0f..%.0f found=%d\n", transport->Pos.y, transport->Size.y,
				transport->ContentSize.y, transport->ScrollMax.y, transport->InnerClipRect.Min.y, transport->InnerClipRect.Max.y,
				narrowLibraryText.find("曲目文件已更新") != std::string::npos);
			Check(transport->ScrollMax.y <= .5f && narrowLibraryText.find("曲目文件已更新") != std::string::npos,
				"narrow library also retains the visible source-update transport notice");
		}
		app.windowWidth = 1120.0f;
		app.core.loadedSourceChanged = false;
		app.Settle();
		const auto read = [](const std::filesystem::path& path) {
			std::ifstream in(path, std::ios::binary);
			return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
		};
		app.core.SavePlaylist();
		const auto playlistBeforeCancel = read(app.core.playlistPath);
		const auto clipBeforeCancel = read(app.fixture / "B" / "motion.gkclip");
		app.Click("删除选中");
		ImRect confirmationButton;
		Check(app.core.gui.pendingDeleteDirectory == (app.fixture / "B").string() && app.Find("永久删除", confirmationButton),
			"actual delete confirmation displays the selected directory");
		app.Click("取消删除");
		Check(read(app.core.playlistPath) == playlistBeforeCancel && read(app.fixture / "B" / "motion.gkclip") == clipBeforeCancel &&
			!std::filesystem::exists(app.fixture / ".gakumotion-trash"), "actual cancel performs zero disk/list writes");
		app.Click("删除选中");
		app.Key(ImGuiKey_Escape);
		Check(read(app.core.playlistPath) == playlistBeforeCancel && std::filesystem::exists(app.fixture / "B"),
			"Escape cancels deletion without changing files");
		app.Click("删除选中");
		++app.core.libraryRevision;
		app.Frame();
		app.Click("永久删除");
		Check(std::filesystem::exists(app.fixture / "B") && FindPlaylistIndex(app.core.motions, "B") >= 0,
			"library revision change disables stale confirmation");
		app.Click("取消删除");
		Check(!app.ItemWithLabel("从列表移除") && !app.ItemWithLabel("恢复已移除曲目") && !app.ItemWithLabel("恢复最近删除"),
            "library has no list-removal or recovery controls");
		app.Settle();
		app.Click("##row", 1);
		app.Click("删除选中");
		app.Click("永久删除");
		Check(!std::filesystem::exists(app.fixture / "B") && FindPlaylistIndex(app.core.motions, "B") < 0,
			"actual explicit confirmation permanently deletes the selected track");
		app.core.RefreshMotionLibrary();
        app.Settle();
        Check(!std::filesystem::exists(app.fixture / "B") && FindPlaylistIndex(app.core.motions, "B") < 0 &&
            !std::filesystem::exists(app.fixture / ".gakumotion-trash"),
            "refresh cannot resurrect permanently deleted files and creates no recovery area");
	}
	{
		Harness app(root);
		FileDropHost drop;
		app.contextPatch = [](GuiContext& context) { context.fnImportMotion = CountImportRequest; };
		app.Settle();
		// 命中区已放宽到整块客户区：只要曲库页在绘制，登记的目标就必须等于宿主
		// 视口，且不受表格是否为空、过滤后是否零行影响。
		const auto validClientTarget = [&]() {
			const auto client = ImGui::GetIO().DisplaySize;
			return drop.enabled && drop.target.left == 0.0f && drop.target.top == 0.0f &&
				drop.target.right == client.x && drop.target.bottom == client.y;
		};
		Check(validClientTarget(), "file drop registers the whole client area instead of the table rectangle");
		std::snprintf(app.core.gui.libraryFilter.InputBuf, sizeof(app.core.gui.libraryFilter.InputBuf), "no matching song");
		app.core.gui.libraryFilter.Build(); app.Settle();
		Check(validClientTarget(), "a fully filtered library still accepts drops anywhere in the client area");
		app.core.gui.libraryFilter.Clear();
		const auto originalMotions = app.core.motions;
		app.core.motions.clear(); ++app.core.libraryRevision; app.Settle();
		Check(validClientTarget(), "a library with no songs still accepts drops anywhere in the client area");
		app.core.motions = originalMotions; ++app.core.libraryRevision; app.Settle();

		const auto sources = app.fixture / L"拖入来源 日本語";
		const auto motion = sources / L"舞蹈动作.vmd", facial = sources / L"表情.vmd", camera = sources / L"カメラ.vmd";
		const auto audio = sources / L"歌曲.wav", unsupported = sources / L"说明.txt";
		WriteDropVmd(motion, 1, 0, 0); WriteDropVmd(facial, 0, 1, 0); WriteDropVmd(camera, 0, 0, 1);
		std::ofstream(audio, std::ios::binary).write("RIFF synthetic test audio", 25);
		std::ofstream(unsupported).write("unsupported fixture", 19);
		const auto utf8 = [](const std::filesystem::path& path) { return WideToUtf8(path.wstring()); };
		app.core.SavePlaylist();
		const auto before = SnapshotFiles(app.fixture);
		const auto revision = app.core.libraryRevision;
		const int requestsBefore = importRequests;
		drop.queued = {utf8(motion), utf8(facial), utf8(camera), utf8(audio), utf8(motion), utf8(unsupported), utf8(sources), utf8(sources / L"不存在.vmd")};
		app.Frame();
		const auto* addModal = ImGui::FindWindowByName("添加到曲库##modal");
		Check(drop.consumed == 1 && g_libraryModal.isOpen && !g_libraryModal.isEditMode && addModal && addModal->Active,
			"one multi-file UTF-8 drop opens the existing add-to-library modal");
		const auto containsOnce = [](const auto& list, const std::string& path) { return std::count(list.begin(), list.end(), path) == 1; };
		Check(containsOnce(g_libraryModal.motionCandidates, utf8(motion)) && containsOnce(g_libraryModal.facialCandidates, utf8(facial)) &&
			containsOnce(g_libraryModal.cameraCandidates, utf8(camera)) && containsOnce(g_libraryModal.audioCandidates, utf8(audio)) &&
			g_libraryModal.motionCandidates[g_libraryModal.motionSelection] == utf8(motion),
			"drop preserves Unicode candidates, deduplicates files and uses the existing VMD classifier");
		Check(!drop.enabled && g_libraryModal.probeCache.find(utf8(unsupported)) == g_libraryModal.probeCache.end() &&
			app.core.gui.libraryUiNotice.find("3") != std::string::npos,
			"drop ignores unsupported files, directories and missing files and disables competing drops");
		Check(importRequests == requestsBefore && app.core.motions.size() == originalMotions.size() && app.core.libraryRevision == revision &&
			app.core.loadedMotionKey == "A" && SnapshotFiles(app.fixture) == before,
			"opening the drop modal does not submit an import, change playback or mutate the library files");
		const auto candidates = g_libraryModal.motionCandidates;
		drop.queued = {utf8(facial)}; app.Frame();
		Check(drop.consumed == 1 && g_libraryModal.motionCandidates == candidates && drop.queued.empty(),
			"a second drop cannot replace candidates in an already-open add modal");
		app.Click("取消"); app.Settle();
		Check(!g_libraryModal.isOpen && importRequests == requestsBefore && SnapshotFiles(app.fixture) == before,
			"cancel after file drop performs zero library writes or import requests");

		for (int busy = 0; busy < 2; ++busy)
		{
			app.Settle(); drop.queued = {utf8(motion)};
			app.contextPatch = [busy](GuiContext& context) { context.fnImportMotion = CountImportRequest; context.importBusy = busy == 0; context.libraryRefreshing = busy == 1; };
			const int pollsBefore = drop.polls;
			app.Frame();
			Check(!drop.enabled && drop.queued.empty() && drop.polls == pollsBefore && !g_libraryModal.isOpen,
				busy == 0 ? "busy import clears and rejects file drops" : "library refresh clears and rejects file drops");
			app.contextPatch = [](GuiContext& context) { context.fnImportMotion = CountImportRequest; };
		}
		app.Settle(); app.Click("管理选中");
		const auto editKey = g_libraryModal.editTargetKey;
		drop.queued = {utf8(motion)}; app.Frame();
		Check(g_libraryModal.isOpen && g_libraryModal.isEditMode && g_libraryModal.editTargetKey == editKey && !drop.enabled && drop.consumed == 1,
			"an edit modal rejects file drops without replacing its selected song");
		app.Click("取消"); app.Settle();
		app.Click("删除选中");
		drop.queued = {utf8(motion)}; app.Frame();
		Check(!drop.enabled && !g_libraryModal.isOpen && drop.queued.empty() && drop.consumed == 1,
			"another modal rejects file drops without opening an import modal");
		app.Click("取消删除"); app.Settle();
		Check(importRequests == requestsBefore && SnapshotFiles(app.fixture) == before,
			"all blocked drop paths preserve source bytes and playlist state");

		// 命中区是整块宿主客户区：曲库页活动时登记的矩形必须覆盖整个视口，
		// 而不是表格那一小块。这是"任意位置投递都能导入"在插件侧的自动断言。
		const ImVec2 client = ImGui::GetIO().DisplaySize;
		Check(drop.enabled && drop.target.left == 0.0f && drop.target.top == 0.0f &&
			drop.target.right == client.x && drop.target.bottom == client.y,
			"an active library page registers the whole host client area as the drop target");
		// 拖放视觉三态直接由宿主悬停状态驱动，不依赖真实鼠标拖拽。
		app.core.gui.libraryUiNotice.clear();
		Check(QueryDropVisual().visual == DropVisual::Idle, "no active OS drag leaves the library region unstyled");
		drop.BeginDrag({utf8(motion), utf8(camera)});
		drop.inside = false;
		app.Frame();
		Check(QueryDropVisual().visual == DropVisual::Armed && QueryDropVisual().accepted == 2,
			"a drag hovering the window arms the region with a neutral border and no fill");
		drop.inside = true;
		app.Frame();
		Check(QueryDropVisual().visual == DropVisual::Hover && QueryDropVisual().accepted == 2,
			"entering the target brightens acceptable files");
		drop.BeginDrag({utf8(unsupported)});
		app.Frame();
		Check(QueryDropVisual().visual == DropVisual::Invalid && QueryDropVisual().accepted == 0,
			"an unsupported payload switches the region to the warning colour before the drop");
		// 静默拒绝会让用户以为文件没投递成功，从而反复拖拽重试。页面内必须留一行
		// 说明，但仍然不得弹出任何窗口。
		app.core.gui.libraryUiNotice.clear();
		drop.queued = {utf8(unsupported)};
		app.Frame();
		Check(!app.core.gui.libraryUiNotice.empty() && !g_libraryModal.isOpen && drop.queued.empty(),
			"an unsupported drop is rejected with an inline notice and no modal");
		drop.EndDrag();
		app.Frame();
		Check(QueryDropVisual().visual == DropVisual::Idle, "finishing the drag clears every drop decoration");
		// 切到非曲库页后必须停止续登记，宿主下一帧就让目标过期，否则拖放会绕过
		// 页面状态直接导入。夹具没有宿主的逐帧过期机制，所以这里断言插件侧的真实
		// 契约：不再登记（目标过期本身由 Loader 的 broker 契约测试覆盖）。
		app.Click("动作");
		app.Settle();
		const int motionPageRegistrations = drop.registrations;
		app.Frame();
		app.Frame();
		Check(drop.registrations == motionPageRegistrations,
			"a non-library page stops renewing the drop target so the host lets it expire");
		app.Click("曲库");
		app.Settle();
		Check(drop.enabled && drop.target.right == client.x && drop.target.bottom == client.y,
			"returning to the library page restores the whole-client drop target");
		// GakuMotion 被禁用时（不在偶像摄影/更衣室）整块面板不绘制，同样不得续登记。
		const int disabledRegistrations = drop.registrations;
		app.contextPatch = [](GuiContext& context) { context.injectionAllowed = false; };
		app.Frame();
		app.Frame();
		app.contextPatch = nullptr;
		Check(drop.registrations == disabledRegistrations,
			"a disabled GakuMotion panel never renews the drop target");
		app.Frame();
		// A host running above Explorer's integrity level can never see a shell
		// drag; the page must report that instead of leaving the user to guess why
		// the region stays dark and the cursor shows no-drop.
		Check(!QueryDropVisual().hostBlocked && !QueryDropVisual().hostElevated,
			"a same-integrity host reports drag hover as available");
		drop.blocked = true;
		app.Frame();
		Check(QueryDropVisual().hostBlocked && QueryDropVisual().hostElevated &&
			QueryDropVisual().visual == DropVisual::Idle,
			"an elevated host reports the blocked hover capability with no drag in flight");
		// Blocked without elevation must not be blamed on administrator rights:
		// the panel wording differs, so the reported reason has to differ too.
		drop.elevated = false;
		app.Frame();
		Check(QueryDropVisual().hostBlocked && !QueryDropVisual().hostElevated,
			"a blocked host that is not elevated keeps the administrator claim out of the panel");
		drop.elevated = true;
		drop.blocked = false;
		app.Frame();

		// Missing-glyph fallback widths conceal Chinese-label overflow. Exercise
		// the actual Windows CJK font when it is available on the test machine.
		ImFont* originalFont = io.FontDefault;
		wchar_t windowsDirectory[MAX_PATH]{};
		const UINT windowsLength = GetWindowsDirectoryW(windowsDirectory, MAX_PATH);
		const auto cjkPath = std::filesystem::path(windowsDirectory) / L"Fonts" / L"msyh.ttc";
		if (windowsLength && windowsLength < MAX_PATH && std::filesystem::exists(cjkPath))
		{
			io.FontDefault = io.Fonts->AddFontFromFileTTF(cjkPath.string().c_str(), 18.0f, nullptr, io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
			io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
		}
		app.windowWidth = 720.0f;
		for (const float scale : {1.25f, 1.50f})
		{
			app.fontScale = scale; app.Settle();
			bool fits = true;
			int buttons = 0;
			for (ImGuiWindow* window : GImGui->Windows)
				if (window->Active && std::string_view(window->Name).find("/##gkmotion_main_content_") != std::string_view::npos)
					for (ImGuiID id : order)
						if (std::string_view(items[id].label) == "打开曲库文件夹" || items[id].label == "管理选中" || items[id].label == "删除选中" || items[id].label == "播放选中")
						{ ++buttons; fits = fits && items[id].rect.Max.x <= window->ContentRegionRect.Max.x + .5f; }
			Check(fits && buttons >= 3, scale == 1.25f ? "icon library toolbar wraps Chinese labels within a 720px window at 125%" : "icon library toolbar wraps Chinese labels within a 720px window at 150%");
		}
		app.fontScale = 1.50f;
		app.windowHeight = 820.0f;
		app.core.camera.settings.enabled = true;
		app.core.camera.settings.mode = CameraMode::Follow;
		app.core.camera.settings.followBehavior = FollowBehavior::FollowMove;
		app.core.camera.Publish();
		for (const float transportWidth : {720.0f, 1120.0f})
		{
			app.windowWidth = transportWidth; app.Settle();
			ImRect playMode, cameraMode, previousFrame, nextFrame, timeButton, frameButton;
			const bool controls = app.Find("##play_mode", playMode) && app.Find("##camera_quick_mode", cameraMode) &&
				app.Find("上一帧", previousFrame) && app.Find("下一帧", nextFrame) &&
				app.Find("定位##transport_time", timeButton) && app.Find("定位##transport_frame", frameButton);
			const auto& style = ImGui::GetStyle();
			Check(controls && playMode.GetWidth() - ImGui::GetFrameHeight() - 2.0f * style.FramePadding.x >= ImGui::CalcTextSize("单曲循环").x - .5f &&
				cameraMode.GetWidth() - ImGui::GetFrameHeight() - 2.0f * style.FramePadding.x >= ImGui::CalcTextSize("镜头: 跟随").x - .5f,
				"150% CJK transport combo previews retain full labels beside their arrow buttons");
			Check(controls && previousFrame.GetWidth() >= ImGui::CalcTextSize("上一帧").x + 2.0f * style.FramePadding.x - .5f &&
				nextFrame.GetWidth() >= ImGui::CalcTextSize("下一帧").x + 2.0f * style.FramePadding.x - .5f,
				"150% CJK frame-step buttons retain complete text labels");
			const auto* transport = app.TransportWindow();
			bool allVisible = controls && transport && transport->ScrollMax.y <= .5f;
			if (transport)
				for (const auto& rectangle : {playMode, cameraMode, previousFrame, nextFrame, timeButton, frameButton})
					allVisible = allVisible && rectangle.Min.x >= transport->InnerClipRect.Min.x - .5f &&
						rectangle.Max.x <= transport->InnerClipRect.Max.x + .5f && rectangle.Min.y >= transport->InnerClipRect.Min.y - .5f &&
						rectangle.Max.y <= transport->InnerClipRect.Max.y + .5f;
			Check(allVisible, transportWidth == 720.0f ? "150% CJK transport wraps all controls inside a 720x820 host" : "150% CJK transport keeps all controls visible inside a 1120x820 host");
		}
		io.FontDefault = originalFont;
		io.FontGlobalScale = 1.0f;
	}
    {
        MockGuiState preview;
        Harness app(root);
        app.previewState = &preview;
        app.core.gui.selectedLibraryKey = preview.motions.front().name;
        const auto key = preview.motions.front().name;
        const auto original = preview.motions.front();
        const auto revision = preview.libraryRevision;
        app.Settle();
        app.Click("删除选中");
        ImRect confirmationButton;
        Check(app.core.gui.pendingDeleteDirectory == original.dir && app.Find("永久删除", confirmationButton),
            "standalone mock supplies the same confirmation key and target-directory contract");
        app.Click("取消删除");
        Check(preview.motions.size() == 3 && preview.libraryRevision == revision,
            "standalone mock cancel preserves all memory state");
        auto context = preview.BuildContext();
        context.fnPlaylistAction(context.self, static_cast<int>(GuiPlaylistAction::DeleteFiles), key.c_str(), 0);
        Check(preview.motions.size() == 3, "standalone mock rejects deletion without explicit confirmation");
        app.Click("删除选中");
        ++preview.libraryRevision; app.Frame();
        app.Click("永久删除");
        Check(preview.motions.size() == 3, "standalone mock revision invalidates an open confirmation");
        app.Click("取消删除");
        app.Click("删除选中");
        app.Click("永久删除");
        Check(preview.motions.size() == 2 && preview.selectedMotionIndex == -1 &&
            preview.player.state == PlaybackState::Stopped && preview.player.loadedMotionFile.empty(),
            "standalone mock confirm simulates deletion and releases the loaded identity");
        Check(preview.playlistNotice.find("未操作本地文件") != std::string::npos,
            "standalone mock explicitly labels file operations as memory-only");
        Check(!app.ItemWithLabel("恢复最近删除") && !app.ItemWithLabel("恢复已移除曲目") && !app.ItemWithLabel("从列表移除"),
            "standalone preview has no removal or recovery controls");
        preview.Reset();
        const auto secondKey = preview.motions.front().name;
        context = preview.BuildContext();
        preview.importBusy = true;
        context.fnPlaylistAction(context.self, static_cast<int>(GuiPlaylistAction::DeleteFiles), secondKey.c_str(), 1);
        Check(preview.motions.size() == 3, "standalone mock import blocks competing deletion");
        preview.importBusy = false;
        context.fnPlaylistAction(context.self, static_cast<int>(GuiPlaylistAction::DeleteFiles), secondKey.c_str(), 1);
        Check(preview.motions.size() == 2, "standalone mock deletes after import is no longer busy");
    }
	{
		Harness app(root);
		app.windowHeight=1800;
		app.core.gui.activePage = GuiPage::Motion;
		void* actor = reinterpret_cast<void*>(0xa1000);
		app.core.PublishSceneActors({{actor,101,"hmsz"}});
		const auto token = app.core.BuildGuiContext().sceneActors[0].token;
		app.core.actorProps = {
			{token,"Root_Microphone","Prop_Microphone","秦谷美铃",1001,true,true},
			{token,"Root_Hknesuitcase","Prop_Hknesuitcase","秦谷美铃",1002,true,true},
			{token,"Root_Penlightklljduo","Prop_Penlightklljduo","秦谷美铃",1003,false,true},
			{token,"Root_WaterGun","Prop_WaterGun","秦谷美铃",1004,true,true},
			{token,"Root_Candy","Prop_Candy","秦谷美铃",1005,true,true}
		};
		const auto label = [&](size_t index, const char* name) {
			return std::string("秦谷美铃 / ") + name + "##" + ActorPropKey(app.core.actorProps[index]);
		};
		const auto mic = label(0, "麦克风"), bag = label(1, "行李箱"), light = label(2, "荧光棒（Penlightklljduo）");
		app.Settle();
		const auto gun = label(3, "水枪（WaterGun）"), candy = label(4, "糖果（Candy）");
		Check(app.ItemWithLabel(mic.c_str()) && app.ItemWithLabel(bag.c_str()) && app.ItemWithLabel(light.c_str()) &&
			app.ItemWithLabel(gun.c_str()) && app.ItemWithLabel(candy.c_str()),
			"the default-open Motion prop list exposes all detected item types");
		app.contextPatch = [](GuiContext& ctx) { ctx.actorPropsEditable = false; };
		app.Settle();
		const auto* readOnly = app.ItemWithLabel(light.c_str());
		Check(readOnly && (readOnly->flags & ImGuiItemFlags_Disabled),
			"recognized Live props remain visible when the scene is read-only");
		app.contextPatch = {};
		app.Settle();
		app.Click(light.c_str());
		Check(app.core.BuildGuiContext().actorProps[2].hidden,
			"the unified prop control submits the selected actor and prop instance");
		app.core.gui.activePage = GuiPage::Stage; app.Settle();
		if (auto* page = FindResponsiveWindow("/##gkmotion_main_content_")) page->StateStorage.Clear();
		app.Settle();
		app.Click("高级场景编辑"); app.Settle();
		Check(!app.ItemWithLabel(mic.c_str()) && !app.ItemWithLabel(bag.c_str()) && !app.ItemWithLabel(light.c_str()),
			"the Stage page has no duplicate prop controls");
	}
	{
		Harness app(root);
		app.core.gui.activePage=GuiPage::Motion;
		app.core.player.controller.targetActor=reinterpret_cast<void*>(0x1234);
		app.core.player.state=PlaybackState::Playing;
		app.core.guiPhysicsBackend.store(2);
		auto& m=app.core.physicsMonitor;
		m.observed=true; m.requested=2; m.actual=2; m.actor=0x1234; m.session=app.core.injectionSession;
		app.core.physicsMonitorAt=std::chrono::steady_clock::now();
		Check(app.Text().find("原生物理运行中")!=std::string::npos, "current actor shows its confirmed native physics");
		m.actor=0x5678;
		Check(app.Text().find("暂无当前数据")!=std::string::npos, "another actor's recent native status is not shown as current");
		m.actor=0x1234; m.session=app.core.injectionSession+1;
		Check(app.Text().find("暂无当前数据")!=std::string::npos, "previous session physics status is not shown as current");
		m.session=app.core.injectionSession; m.actual=1;
		Check(app.Text().find("原生待确认，当前内建")!=std::string::npos, "native fallback is shown distinctly");
		app.core.gui.activePage=GuiPage::Settings;
		Check(app.Text().find("物理运行监控")==std::string::npos, "settings omit detailed diagnostics");
		const char* beforeQuartzLabel = "BeforeQuartz 同源输入 [实验性]";
		Check(app.ItemWithLabel(beforeQuartzLabel) != nullptr, "normal settings expose the native same-source switch");
		app.Click(beforeQuartzLabel); app.Settle();
		Check(app.core.guiBeforeQuartzExperiment.load(), "settings switch reaches the native same-source command");
		m.actual = 2;
		Check(app.Text().find("等待主角色原生任务确认") != std::string::npos, "standard native status cannot confirm same-source mode");
		m.beforeQuartzRequested = true;
		app.core.physicsMonitorAt = std::chrono::steady_clock::now();
		Check(app.Text().find("同源输入已确认（主角色）") != std::string::npos, "current native paired status confirms the switch");
		app.Click(beforeQuartzLabel); app.Settle();
		Check(!app.core.guiBeforeQuartzExperiment.load(), "settings switch restores standard native input");
		app.core.player.controller.targetActor=nullptr;
	}
	{
		Harness app(root);
		app.core.enforceInjectionPolicy = true;
		app.core.liveObservation = {true, false, 12.0f, 150.0f};
		app.core.liveOwnerToken = 55;
		app.core.liveOwnerScene = 73;
		app.core.liveViewingConfirmed = true;
		app.Settle();
		app.Click("进入 Live 接管"); app.Settle();
		Check(app.core.gui.livePageOpen, "Live controls open on a separate page");
		const auto* seek=app.ItemWithLabel("##live_seek"); const auto* play=app.ItemWithLabel("##live_play_pause");
		const auto* start=app.ItemWithLabel("启动 Live 接管"); const auto* restore=app.ItemWithLabel("恢复 Live");
		Check(seek&&play&&std::abs(seek->rect.GetCenter().y-play->rect.GetCenter().y)<2.0f&&seek->rect.Min.x>play->rect.Max.x,
			"Live play control and seek share a transport row");
		Check(start&&restore&&(restore->flags&ImGuiItemFlags_Disabled), "restore is visible but disabled before takeover");
		Check(!app.ItemWithLabel("读取上次 Swing 报告"), "diagnostics are initially collapsed");
		app.Click("返回上一步"); app.Settle();
		Check(!app.core.gui.livePageOpen && app.core.liveTakeoverRequest==0, "back returns without changing the Live state");
		app.Click("进入 Live 接管"); app.Settle();
		app.Click("诊断与测试"); app.Settle();
		Check(app.ItemWithLabel("返回 Live 接管")&&!app.ItemWithLabel("##live_seek"), "diagnostics use a separate page");
		app.Click("读取上次 Swing 报告");
		Check(app.core.swingReportLoadPending, "checkpoint panel queues read-only historical report loading");
		app.Click("Swing 检查点");
		Check(!app.ItemWithLabel("角色独立更新（恢复条件未满足）"), "checkpoint report does not expose an obsolete disabled experiment button");
		Check(!app.core.liveActorClockActive, "opening a fixed report never starts the live graph trial");
		app.Click("Swing 检查点");
		app.Click("返回 Live 接管");
		app.Settle();
		app.Click("结束前自动循环 Live");
		Check(app.core.liveLoopEnabled, "pre-end seek loop does not require an end callback hook");
		app.core.physicsMonitor.scheduleEndHook = true;
		app.Settle();
		app.Click("诊断与测试"); app.Settle();
        Check(!app.core.liveContinuousArmDiagnostics, "continuous arm diagnostics default off");
        app.Click("连续记录手臂与服装骨（影响性能）"); app.Settle();
        Check(app.core.liveContinuousArmDiagnostics, "continuous arm diagnostics can be enabled explicitly");
        app.Click("连续记录手臂与服装骨（影响性能）"); app.Settle();
        Check(!app.core.liveContinuousArmDiagnostics, "continuous arm diagnostics can be disabled again");
        app.Click("记录当前 Live 状态（只读）");
		Check(app.core.liveRecordPending && app.core.liveRecordOwner == 55 && app.core.liveRecordScene == 73,
			"read-only snapshot button scopes the request to the Live owner");
		app.Click("详细物理运行监控");
		Check(app.Text().find("Live 调度监控")!=std::string::npos, "detailed monitor remains available in Live diagnostics");
		app.Click("详细物理运行监控");
		app.core.liveRecordPending = false; app.Click("返回 Live 接管"); app.Settle();
		app.Click("结束前自动循环 Live");
		Check(!app.core.liveLoopEnabled,
			"pre-end loop can be disabled");
		app.Settle(); app.Click("结束前自动循环 Live");
		Check(app.core.liveLoopEnabled, "pre-end loop can be re-enabled");
		app.Settle(); app.Click("结束前自动循环 Live");
		Check(!app.core.liveLoopEnabled, "Live loop checkbox can be disabled");
		app.Settle();
		Check(!app.ItemWithLabel("+5 秒") && !app.ItemWithLabel("-5 秒"), "Live transport omits five-second buttons");
		app.Click("##live_play_pause");
		Check(app.core.livePauseRequest == 1 && app.core.livePauseRequestOwner == 55 && app.core.livePauseRequestScene == 73,
			"Live pause button queues an owner-scoped pause while injection remains disabled");
		app.core.liveObservation.paused = true;
		app.core.livePauseRequest = 0; // model the main-thread completion of pause
		app.Click("诊断与测试");
		app.Settle();
		const auto* clockButton=app.ItemWithLabel("角色图运行 3 秒（MVP）");
		Check(clockButton&&(clockButton->flags&ImGuiItemFlags_Disabled),"clock trial remains disabled without exclusive graph evidence");
		app.core.liveActorClockAvailable=true;app.Settle();app.Click("角色图运行 3 秒（MVP）");
		Check(app.core.liveActorClockRequest==1&&app.core.liveActorClockRequestOwner==55,"clock trial button queues owner-scoped start");
		app.core.liveActorClockRequest=0;app.core.liveActorClockActive=true;app.Settle();app.Click("停止角色图实验并恢复");
		Check(app.core.liveActorClockRequest==2,"active trial exposes immediate stop and restore");
		app.core.liveActorClockRequest=0;app.core.liveActorClockActive=false;app.Settle();
		app.Click("返回 Live 接管"); app.Settle();
		app.Click("##live_play_pause");
		Check(app.core.livePauseRequest == 2 && app.core.livePauseRequestOwner == 55,
			"Live resume button queues an owner-scoped resume");
		app.core.livePauseRequest = 0;
		app.core.liveViewingConfirmed = false;
		app.Settle();
		app.Click("##live_play_pause");
		Check(app.core.livePauseRequest == 0, "unconfirmed viewing mode cannot queue Live control");
		app.core.liveViewingConfirmed = true;
		app.core.liveTakeoverAvailable = true;
		app.Settle(); app.Click("启动 Live 接管");
		Check(app.core.liveTakeoverRequest == 1 && app.core.liveTakeoverRequestOwner == 55 && app.core.liveTakeoverRequestScene == 73,
			"Live takeover enable is scoped to the observed owner");
		app.core.liveTakeoverActive = true;
		app.core.liveActorClockActive = true;
		app.core.enforceInjectionPolicy = false;
		app.Settle(); Check(!app.core.gui.livePageOpen && app.core.gui.activePage == GuiPage::Library, "confirmed takeover opens the MMD library");
		app.Settle(); Check(!app.ItemWithLabel("退出 Live 动作接管"), "MMD header omits the exit takeover button");
		app.Click("Live 接管页面"); app.Settle(); app.Click("退出 Live 动作接管");
		Check(app.core.liveTakeoverRequest == 2 && app.core.liveTakeoverRequestOwner == 55,
			"Live page retains the owner-scoped takeover restore button");
	}
    {
        Harness app(root);
        app.windowHeight=1400; app.core.gui.activePage=GuiPage::Motion;
        void *a=reinterpret_cast<void*>(0xa1000), *b=reinterpret_cast<void*>(0xb1000), *c=reinterpret_cast<void*>(0xc1000);
        app.core.PublishSceneActors({{a,1,""},{b,2,""},{c,3,""}});
        app.core.motions[0].sourceVmd=MotionPathToUtf8(app.fixture / "input" / "Song_A.vmd");
        app.core.motions[1].sourceVmd=MotionPathToUtf8(app.fixture / "input" / "Song_B.vmd");
        app.core.SelectMotionByIndex(1,false,true);
        Check(app.core.currentMotionIndex==1 && !app.core.ensemble.HasActiveFollowers(), "selecting a track does not automatically assign roles");
        app.Settle(); app.Click("多人同步播放"); app.Settle();
        Check(app.Click("按名称自动分配"), "manual automatic assignment button is visible"); app.Settle();
        Check(app.core.currentMotionIndex==0 && app.core.ensemble.Followers().size()>=2 &&
              app.core.ensemble.Followers()[0].motionKey==app.core.motions[1].name &&
              app.core.ensemble.Followers()[1].actorToken==0,
              "button assigns A then B to scene actors and leaves the extra actor empty");
        app.core.player.state=PlaybackState::Playing; app.Settle();
        const auto* button=app.ItemWithLabel("按名称自动分配");
        Check(button && (button->flags & ImGuiItemFlags_Disabled), "automatic assignment is disabled during playback");
    }
    {
        Harness app(root);
        const auto folderRoot=MotionPathToUtf8(app.fixture / "imported");
        const auto folderA=MotionPathToUtf8(app.fixture / "imported" / "showA");
        const auto folderB=MotionPathToUtf8(app.fixture / "imported" / "showB");
        app.core.folderLibraryRoots={folderRoot};
        app.core.motions[0].sourceVmd=MotionPathToUtf8(app.fixture / "imported" / "showA" / "Song_01.vmd");
        app.core.motions[1].sourceVmd=MotionPathToUtf8(app.fixture / "imported" / "showB" / "Song_01.vmd");
        ++app.core.libraryRevision;app.Settle();
        app.Click("文件夹");app.Settle();
        const auto label=std::string("showA##folder_")+folderA;
        Check(app.Click(label.c_str()), "folder selector exposes source subfolders");app.Settle();
        Check(MotionPathEqualsUtf8(app.core.gui.libraryFolderFilter,folderA), "choosing a subfolder filters the library to that folder");
        app.Click("文件夹");app.Click("所有文件夹");app.Settle();
        Check(app.core.gui.libraryFolderFilter.empty(), "all folders restores the full library");
    }
	ImGui::DestroyContext();
	std::printf("GUI UX interaction checks: %d passed, %d failed\n", passed, failed);
	return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
