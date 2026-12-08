# GakuMotion Control API v1 与自动化工具映射

本文档说明 GakuMotion `gakumotion.control/v1` 进程内 C++ 控制契约、Web Panel 语义对齐、单向依赖边界、无死锁线程模型，以及通过 `GkAutoToolsAdapter.hpp` 暴露给 `GakuAutoTools` / MCP 的 17 个自动化工具映射。

> 契约权威源文件：[`include/GakuMotionControlV1.h`](../include/GakuMotionControlV1.h) · 内核执行实现：[`src/GkControlV1Core.inl`](../src/GkControlV1Core.inl) · 适配器实现：[`src/plugin/GkAutoToolsAdapter.hpp`](../src/plugin/GkAutoToolsAdapter.hpp) · 面向 Agent 的工具调用手册：[`MCP_TOOLS.md`](MCP_TOOLS.md)

---

## 1. 架构总览

GakuMotion 将运行时控制平面划分为三层，保证进程内 ABI 稳定、Web 面板语义一致与外部自动化可观测：

1. **进程内 C++ POD ABI 契约层：`gakumotion.control/v1`（`include/GakuMotionControlV1.h`）**
   - 面向同进程 C++ 消费者（适配器、VR/Director 插件等），通过 `GakuHostApi::queryService` 按 `ServiceName`（`"gakumotion.control/v1"`）与 `Version`（`1`）获取 `GakuMotion::control::v1::Api` 函数表（发布入口见 [`src/plugin/GkPluginControlServices.inl`](../src/plugin/GkPluginControlServices.inl) `PublishControlV1Api`）。
   - **零 Unity / STL / 内存所有权 / 回调跨界**：所有结构体均为 `std::is_standard_layout_v` 且 `std::is_trivially_copyable_v` 的固定宽度 POD（如 `sizeof(Api) == 136`、`sizeof(State) == 824`、`sizeof(Command) == 1936`、`sizeof(Result) == 184`，x64 布局由 `static_assert` 锁定），字符串使用定长 UTF-8 `char[]` 数组，输入输出均以 `apiVersion` 与 `structSize` 校验版本和大小。
   - 互补只读/专用服务：
     - `gakumotion.diagnostics/v1`（[`include/GakuMotionDiagnostics.h`](../include/GakuMotionDiagnostics.h)）：相机输出/投影/景深采样、物理诊断、表情通道诊断与 `GakuBurstBridge` 追踪导出。
     - `gakumotion.scene-nodes/v1`（[`include/GakuMotionSceneNodes.h`](../include/GakuMotionSceneNodes.h)）：固定作用域背景节点可见性租约控制。
     - `gakumotion.actor/v1`（[`include/GakuMotionActor.h`](../include/GakuMotionActor.h)）与 `gakumotion.clock/v1`（[`include/GakuMotionClock.h`](../include/GakuMotionClock.h)）：当前选中角色与时钟快照。

2. **语义参考层：Web Panel UI（`frontend/src/motion/pages/*` & `frontend/docs/motion-bridge-protocol.md`）**
   - WebView2 前端（`frontend/src/motion/pages/`、`components/`、`store/slices/`）与 Bridge 协议（[`frontend/docs/motion-bridge-protocol.md`](../frontend/docs/motion-bridge-protocol.md)）定义了用户可见的业务语义、参数范围、快捷模式（如 `cameraMode.ts` 的 `游戏 / VMD / 跟随 / 注视`）与跨域联动规则（如 `StagePage` 切换背景隐藏与 `lightingEffectsEnabled` 时的联锁语义）。
   - `GkControlV1Core.inl` 将这些语义与参数校验直接下沉至 C++ 核心，避免不同控制前端各自重复实现业务规则。

3. **操作员与自动化层：`GkAutoToolsAdapter.hpp`（`gakuautotools.registry/v1`）与动态 MCP（`gaku_*`）**
   - `GakuMotion::autotools::Adapter` 通过 `gakuautotools.registry/v1` 延迟发现并注册 `owner = "gakumotion"` 的工具（`motion.*` / `diag.*`）。
   - `GakuAutoTools.dll` 将工具暴露为本地 HTTP `/tools` 与 `/call` 端点；[`GakuAutoTools/python/gaku_mcp_server.py`](../../../GakuAutoTools/python/gaku_mcp_server.py) 动态拉取 `/tools` 并将其映射为 `gaku_<sanitized>` MCP 工具（如 `motion.camera` → `gaku_motion_camera`），供自动化测试与 Agent 零图优先调用。

```mermaid
flowchart LR
    MCP["GakuAutoTools MCP (gaku_*)"] -->|HTTP /tools & /call| Registry["gakuautotools.registry/v1"]
    Registry --> Adapter["src/plugin/GkAutoToolsAdapter.hpp"]
    Adapter -->|POD ABI| CV1["gakumotion.control/v1"]
    Adapter -->|POD ABI| Diag["gakumotion.diagnostics/v1 & scene-nodes/v1"]
    WebUI["Web Panel (frontend/src/motion/pages/*)"] -->|gakumotion.web-panel/v1| Core["GakuMotion::Core (GkControlV1Core.inl)"]
    CV1 -->|submit / poll / release| Core
```

---

## 2. 严格单向依赖边界与无死锁线程模型

### 2.1 严格单向依赖边界

- [`src/plugin/GkAutoToolsAdapter.hpp`](../src/plugin/GkAutoToolsAdapter.hpp) **仅允许** `#include` 以下头文件：
  - `include/` 下的公共契约头文件（`GakuPlugin.h`、`GakuAutoToolsRegistry.h`、`GakuBurstBridge.h`、`GakuFaceDiagnostics.h`、`GakuMotionActor.h`、`GakuMotionClock.h`、`GakuMotionControlV1.h`、`GakuMotionDiagnostics.h`、`GakuMotionSceneNodes.h`、`GakuPhysicsDiagnostics.h`）
  - `../GkJsonLite.hpp`
  - C++ 标准库（STL）
- 严禁反向包含 `GakuMotion.hpp`、`Core` 或任何内部 Unity/KineTexture 头文件。
- 该边界由离线测试 [`tests/test_autotools_adapter_standalone.cpp`](../tests/test_autotools_adapter_standalone.cpp) 在**仅传递 `-Isrc -Iinclude`** 的独立编译环境下持续验证；公共头文件跨仓库 SHA-256 一致性由 `GakuAutoTools/tools/check_contract_headers.ps1` 校验。

### 2.2 `control/v1` 查询与提交契约

- **线程安全的快照查询**：`Api` 上的 13 个查询函数（`getState`、`getTrack`、`getFormation`、`getFormationSlot`、`getCamera`、`getStage`、`getFacial`、`getBoneState`、`getBoneOverride`、`getBoneByHumanoidId`、`getGaze`、`getStudio`、`getExperiments`）均可从**任意线程**调用。它们仅在 `stateMutex`（以及阶段设置所需 `stageMutex`）保护下拷贝状态快照，绝不调用 Unity API。
  - 枚举分页接口（`getTrack`、`getFormationSlot`、`getBoneOverride`）要求传入快照中的 `libraryRevision` / `formation.revision` / `boneState.revision`，若期间发生变更则返回 `Error::StaleMotion`，调用方应刷新快照后重试。
- **异步命令生命周期（`submit` → `poll` → `release`）**：
  - 调用方以 `Command{}` 初始化命令，填入当前快照的 `session`、`motionGeneration`、`libraryRevision`、`formationRevision`、`actorEpoch`、可选 `fieldMask`（`0` 表示应用该域全部字段）及 `flags`（`CommandFlag_*`）。
  - `submit(&cmd, &ticket)` 在预检通过后分配未释放容量上限为 `MaxOutstanding`（`128`）的票据，将 `GuiCommand{GuiAction::ControlV1}` 推入 `guiCommands` 队列并返回 `Error::Pending`。
  - `poll(ticket, sizeof(res), &res)` 查询状态；当 `res.status != Error::Pending` 时必须调用 `release(ticket)` 归还槽位（处于 `Pending` 状态的票据不可释放，调用 `release` 会返回 `Error::Busy`）。
- **主线程 Drain 路径**：
  - **Actorless 命令**（`IsActorlessControlV1Command`：`RefreshLibrary`、`SetStageLoadReplacement`、`SetStudio`、`ResetStudio`、`SetExperiments`、`SetFootGrounding`、`SetGaze`、`SetBoneMaster`、`SetBoneOverride`、`ResetBoneOverride`、`ResetAllBoneOverrides`、`ReloadBoneOverrides`、`SaveBoneOverrides`）：在 `MotionTick` 中由 `Core::ProcessPendingActorlessControlV1Commands()`（[`src/GkControlV1Core.inl`](../src/GkControlV1Core.inl)）直接于 Unity 主线程消费，无需活跃舞者角色。
  - **其余命令**（Load/Transport/Formation/Facial/Camera/Stage）：进入 `Core::ProcessPendingGuiCommands()` → `CompleteControlV1Command()`（[`src/GakuMotion.hpp`](../src/GakuMotion.hpp)、[`src/GkControlV1Core.inl`](../src/GkControlV1Core.inl)），在 Unity 主线程 actor/LateUpdate tick 消费。
- **Session / Revision / Protection 校验**：
  - `CheckControlV1` 强制校对 `session`；对受动作生命周期影响的命令（`ControlV1NeedsMotionGeneration`，含 `Load`、Transport、Formation、Facial 及 `ExperimentField_SelectedMouthWeight`）校对 `motionGeneration`；对编排命令（`ControlV1NeedsFormationRevision`）同时校对 `formationRevision` 与 `actorEpoch`。
  - `CommandKind::Offset` 在 `formation.active == true` 时返回 `Error::Unsupported`（多人编排请改用 `FormationSetSlotOffset`）。
  - 仅 `RefreshLibrary`、`SetStageLoadReplacement`、`SetStudio`、`ResetStudio` 绕过页面/截图保护检查（`bypassesProtection`），其余命令在 `captureSuspended || !InjectionAllowed()` 时返回 `Error::Protected`。

### 2.3 脚底接地设置

`SetFootGrounding` 使用 `Command::footGrounding`，与 `Command::experiments` 共用载荷空间。`Api` 与 `Command` 的大小和既有命令编号保持兼容。构造 `Command{}` 后给 `cmd.footGrounding` 整体赋值，使用 `FootGroundingField_*` 更改相应字段。零掩码应用全部字段。提交成功后，主线程合并设置并原子替换配置文件，下一次动作采样使用新值。

`getExperiments(sizeof(ExperimentState), &out)` 在末尾返回 `out.footGrounding`（76 字节响应）。传入旧版 52 字节大小仍返回完整的旧版字段。可通过 `motion.status.footGrounding` 读取各角色最近一次动作采样的接地诊断。Web Panel 通过 `sole.get` 读取 `grounding`，通过 `sole.set { grounding }` 提交一组接地设置。参数默认值和范围见 [MCP_TOOLS.md](MCP_TOOLS.md#motionfoot_grounding)。

### 2.4 无死锁线程模型（`THREAD_ANY` vs `THREAD_MAIN`）

`GkAutoToolsAdapter.hpp` 中的 `SubmitControlV1AndWait` 会调用 `submit` 后睡眠轮询 `poll` 直到 Unity 主线程消费完成或超时（默认 `submitTimeoutMs = 5000`）。因此：

| 注册线程常量 | 适用工具 | 原因 |
|---|---|---|
| `GAKU_AUTOTOOLS_THREAD_ANY` | `motion.list`、`motion.load`、`motion.transport`、`motion.formation`、`motion.experiment`、`motion.foot_grounding`、`motion.camera`、`motion.stage`、`motion.facial`、`motion.bone`、`motion.gaze`、`motion.studio` | 所有通过 `SubmitControlV1AndWait` 执行变更的工具，以及可能触发 `RefreshLibrary` 的 `motion.list`，**必须**在工作线程执行。若注册到 `GAKU_AUTOTOOLS_THREAD_MAIN`，HTTP 调用会在 Unity 主线程阻塞等待 `poll`，从而卡死负责 drain `guiCommands` 的同一个 Unity 主线程，造成**确定性死锁**。 |
| `GAKU_AUTOTOOLS_THREAD_MAIN` | `motion.status`、`motion.scene_nodes`、`diag.physics`、`diag.face`、`diag.burst` | 这些工具不经过 `SubmitControlV1AndWait`，而是直接调用必须在 Unity 主线程读取/操作场景对象的服务（如 `readCameraSample`、`scene_nodes::v1` 的 `acquire`/`apply`/`release`——非主线程返回 `WrongThread`——以及 `readFaceDiagnostics`、`dumpBurstTrace`）。 |

---

## 3. Control v1 ↔ Web Panel UI ↔ Adapter / MCP 完整映射（共 17 个工具）

### 3.1 既有工具与增强工具（11 个）

| Adapter 工具（线程） | 工具参数与动作 | Control v1 / 辅助契约原语 | Web Panel UI 页面与方法参考 |
|---|---|---|---|
| `motion.status` (`THREAD_MAIN`) | `{}`（只读状态汇总：播放、时间线、镜头输出/投影/对焦、当前角色、时钟） | `control::v1::getState`、`getCamera`；`GakuMotionActorService::getSelected`；`GakuMotionClockServiceV1::getSnapshot`；`GakuMotionDiagnosticsServiceV1::readCameraSample` | `state.get` / `player.stateChanged` / `camera.changed` / `actors.changed` / `clock.changed`（`MotionStatusBar.tsx`、`TransportBar.tsx`） |
| `motion.foot_grounding` (`THREAD_ANY`) | `{}` 读取；可提供 `enabled`、`diagnostics`、`contact_height_m`、`blend_seconds`、`max_hips_drop_m`、`max_sole_angle_deg` | `CommandKind::SetFootGrounding`、`FootGroundingField_*`、`getExperiments` | 开发者页面鞋底标签（`sole.get`、`sole.set`） |
| `motion.list` (`THREAD_ANY`) | `filter`（关键字过滤）、`refresh`（触发曲库重扫后读取） | `control::v1::getState`、`getTrack`；`refresh=true` 时提交 `CommandKind::RefreshLibrary` | `LibraryPage.tsx`（`library.refresh`、`library.entries`、`library.revision`） |
| `motion.load` (`THREAD_ANY`) | `motion_key`、`autoplay`、`mode`（`"preview" \| "play"`） | `CommandKind::Load`；`load.motionKey`、`libraryRevision`；`autoplay` 或 `mode="play"` 设置 `CommandFlag_Autoplay`（`mode="preview"` 置 `CommandFlag_None`） | `LibraryPage.tsx`（`library.select { key, autoplay, revision }`，双击播放 / 单击预览） |
| `motion.transport` (`THREAD_ANY`) | `action`: `play` / `pause` / `stop` / `seek` / `seek_frame` / `step_frame` / `reload` / `cycle` / `speed` / `play_mode` / `volume` / `offset` / `camera` / `scene`；相关参数：`value`、`frame`、`delta`、`mode`、`save`、`offset`、`camera`、`scene` | `CommandKind::Play`、`Pause` / `Resume`、`Stop`、`Seek`（`transport.value`）、`SeekFrame`（`transport.frame`）、`StepFrame`（`transport.delta`）、`Reload`、`Cycle`（`transport.delta`）、`Speed`（`transport.value`）、`SetPlayMode`（`transport.playMode`：`Once=0`/`SingleLoop=1`/`ListLoop=2`/`Shuffle=3`）、`SetVolume`（`transport.value` + 可选 `CommandFlag_Save`）、`Offset`（`Command::offset` + 可选 `CommandFlag_Save`；多人激活时 `Unsupported`）、`SetCamera`、`ApplyStagePreset` | `TransportBar.tsx` / `PrecisionControlPanel.tsx` / `transport.ts`（`player.play` / `resume` / `pause` / `stop` / `seek` / `seekFrame` / `stepFrame` / `reload` / `cycle` / `setSpeed` / `playlist.setMode` / `setVolume` + `saveVolume`）、`MotionPage.tsx`（`position.set` / `position.save`） |
| `motion.scene_nodes` (`THREAD_MAIN`) | `action`: `list` / `apply` / `release`；`updates`（`[{name, handle, active}]`） | `scene_nodes::v1::Api`（`getState`、`getNode`、`acquire`、`apply`、`release`），维护租约 `sceneNodesLease_` 与 `sceneNodesRevision_` | `StagePage.tsx` 高级场景编辑（`stage.scan`、`stage.toggleNode`） |
| `motion.formation` (`THREAD_ANY`) | `action`: `status` / `select_slot` / `swap_slots` / `set_offset` / `reset_offset` / `save_offset` / `set_source`；参数：`slot_index`、`from_slot`/`to_slot`、`offset`（`[x,y,z]`/`{x,y,z}` 或 `x,y,z`）、`yaw_degrees`、`source_slot_index` | 查询：`getState`、`getFormation`、`getFormationSlot`；变更：`CommandKind::FormationSelectSlot`、`FormationSwapSlots`、`FormationSetSlotOffset`、`FormationResetSlotOffset`、`FormationSaveSlotOffset`、`FormationSetSlotSource`（均校验 `formationRevision` 与 `actorEpoch`） | `MotionPage.tsx` & `ActorSlotStrip.tsx`（`formation.selectSlot`、`swapSlots`、`setSlotOffset`、`resetSlotOffset`、`saveSlotOffset`、`setSlotSource`） |
| `motion.experiment` (`THREAD_ANY`) | 无变更参数时只读；支持 `before_quartz_experiment`、`secondary_physics_backend`、`preserve_animator`、`miku_mouth_fit`、`waist_support`、`mouth_weight` | `getExperiments`；`CommandKind::SetExperiments` + `ExperimentField_*`（`SecondaryPhysicsBackend`、`BeforeQuartzExperiment`、`PreserveAnimator`、`MikuMouthFitTri`、`WaistSupport`、`SelectedMouthWeight`） | `DeveloperPage.tsx` `ExperimentsTab`（`experiments.get`、`experiments.set`）& `SettingsPage.tsx`（`settings.setPhysics`） |
| `diag.physics` (`THREAD_MAIN`) | `slot_index`（可选，指定编排槽位） | `GakuMotionDiagnosticsServiceV1::getPhysicsSummary`、`getPhysicsSlot` | 无独立页面（供自动化与故障诊断） |
| `diag.face` (`THREAD_MAIN`) | `only_active`、`only_diff`、`eps`、`filter`、`limit`、`slot_index` | `GakuMotionDiagnosticsServiceV1::readFaceDiagnostics`（`GakuMotionFaceDiagQueryV1`） | 无独立页面（供表情通道数值验收） |
| `diag.burst` (`THREAD_MAIN`) | `dump_trace`（布尔，是否导出追踪文件） | `GakuMotionDiagnosticsServiceV1::getBurstSummary`、`getBurstSlot`、`dumpBurstTrace` | 无独立页面（供 `GakuBurstBridge` 诊断） |

### 3.2 新增领域工具（6 个，全部注册为 `GAKU_AUTOTOOLS_THREAD_ANY`）

| Adapter 工具（线程） | 工具参数与语义 | Control v1 原语（查询 / 命令 / 字段掩码） | Web Panel UI 页面与方法参考 |
|---|---|---|---|
| `motion.camera` (`THREAD_ANY`) | 读/改/保存相机配置：<br>- `preset`: `"game" \| "vmd" \| "follow" \| "look_at"`（对应 `enabled` / `mode` / `followBehavior` / `followActor` 组合）<br>- `follow_target`: `"hips" \| "chest" \| "head"`<br>- `slot_index`（`-1` 全部，`0..N-1` 槽位）<br>- `fov`（`followFov`）、`vmd_range_scale`<br>- `studio_focus_mode`: `"native" \| "eyes" \| "head" \| "fixed_distance"`、`studio_focus_distance`<br>- `offset`（按模式偏移 / `vmdOffset` / `followOffset` 等）<br>- `save`（布尔，持久化） | 查询：`getCamera`（`CameraState` / `CameraConfig`）<br>命令：`CommandKind::SetCamera` + `CameraField_*`（`Enabled`、`Mode`、`FollowBehavior`、`FollowTarget`、`FollowSlotIndex`、`FollowActor`、`FollowFov`、`VmdRangeScale`、`StudioFocusMode`、`StudioFocusDistance`、`FollowOffset`、`VmdOffset`、`TransformTrack`/`TransformFollowMove`/`TransformLookAt`/`UsePerModeTransforms` 等）；`save=true` 附加 `CommandFlag_Save` | [`CameraPage.tsx`](../frontend/src/motion/pages/CameraPage.tsx) & [`cameraMode.ts`](../frontend/src/motion/cameraMode.ts)：`setCameraControlMode`、`motionStore.patchCameraDraft`（`camera.set`）、`motionStore.saveCamera`（`camera.save`） |
| `motion.stage` (`THREAD_ANY`) | 读/改舞台背景、纯色幕布与预约替换：<br>- `backdrop`: `"native" \| "solid_color"`<br>- `color_preset`: `"green" \| "blue" \| "black" \| "white" \| "gray"`<br>- `color_rgb`（`[r,g,b]`，各 `[0,1]`）<br>- `lighting_effects`（布尔）<br>- `custom_node_control`（布尔）<br>- `load_replacement`（字符串，空串恢复原生） | 查询：`getStage`（`StageState`）<br>命令：<br>- `CommandKind::SetStage` + `StageField_*`（`HideBackground`、`GreenScreenActive`、`GreenScreenColor`、`OverrideCameraClear`、`LightingEffectsEnabled`、`CustomNodeControl`；`hideBackground` 与 `lightingEffectsEnabled` 联动副作用由 Core 维护）<br>- `CommandKind::SetStageLoadReplacement`（`stage.loadReplacementKey`，`bypassesProtection`） | [`StagePage.tsx`](../frontend/src/motion/pages/StagePage.tsx)：`motionStore.patchStage`（`stage.set`）；[`DeveloperPage.tsx`](../frontend/src/motion/pages/DeveloperPage.tsx) `StageReplacementTab`：`motionStore.setStageLoadReplacement`（`stage.setLoadReplacement`） |
| `motion.facial` (`THREAD_ANY`) | 读/改/重置/保存表情权重：<br>- `slot_index`（可选，默认 `-1` 当前选中槽位）<br>- `overall`、`brow`、`eye`、`mouth`（`0..2`）<br>- `reset`（布尔）<br>- `save`（布尔） | 查询：`getFacial(slotIndex, ...)`（`FacialState`）<br>命令：`CommandKind::SetFacialWeights`（`FacialField_Overall \| Brow \| Eye \| Mouth`）或 `CommandKind::ResetFacialWeights`；`save=true` 附加 `CommandFlag_Save` | [`MotionPage.tsx`](../frontend/src/motion/pages/MotionPage.tsx) 表情幅度旋钮组：`motionStore.setFacialWeights` / `commitFacialWeights`（`facial.setWeights`）、`resetFacialWeights`、`saveFacialWeights`（`facial.save`） |
| `motion.bone` (`THREAD_ANY`) | 读/改 51 块人形骨骼角度覆盖：<br>- `action`: `"list" \| "set" \| "reset" \| "reset_all" \| "set_master" \| "reload" \| "save_motion" \| "save_global"`<br>- `humanoid_id` 或 `bone`（`boneName`）<br>- `pitch`、`yaw`、`roll`（度）<br>- `space_world`、`enabled`、`symmetrical`（`set_master` 读取 `enabled`） | 查询：`getBoneState`、`getBoneOverride`、`getBoneByHumanoidId`（`BoneState`、`BoneOverrideItem`）<br>命令：`CommandKind::SetBoneOverride`、`ResetBoneOverride`（`symmetrical=true` 附加 `CommandFlag_Symmetrical`）、`ResetAllBoneOverrides`、`SetBoneMaster`、`ReloadBoneOverrides`、`SaveBoneOverrides`（`save_global` 附加 `CommandFlag_SaveToGlobal`） | [`BoneSection.tsx`](../frontend/src/motion/components/BoneSection.tsx)：`motionStore.setBoneOverride`（`bone.set`）、`resetBoneOverride`（`bone.reset`）、`resetAllBoneOverrides`（`bone.resetAll`）、`setBoneMaster`（`bone.setMaster`）、`reloadBoneOverrides`（`bone.reload`）、`saveBoneOverridesToMotion`（`bone.saveToMotion`）、`saveBoneOverridesToGlobal`（`bone.saveToGlobal`） |
| `motion.gaze` (`THREAD_ANY`) | 读/改视线追焦控制：<br>- `mode`: `"auto" \| "force_off" \| "desktop_on"`<br>- `desktop_look_at`（布尔）<br>- `eye_weight`、`head_weight`、`body_weight`（`0..1`） | 查询：`getGaze`（`GazeState`：`GazeMode::Auto=0`、`ForceOff=1`、`DesktopOn=2`、`vrifyQueryAvailable`、`vrifyLiveGazeActive`）<br>命令：`CommandKind::SetGaze` + `GazeField_*`（`Mode`、`DesktopLookAtEnabled`、`EyeWeight`、`HeadWeight`、`BodyWeight`） | [`DeveloperPage.tsx`](../frontend/src/motion/pages/DeveloperPage.tsx) `ExperimentsTab` 视线区块：`motionStore.setGazeSettings`（`gaze.set`）、`cycleGazeMode` |
| `motion.studio` (`THREAD_ANY`) | 读/改摄影棚三点布光与视频幕布：<br>- `action`: `"status" \| "set_lighting" \| "set_video" \| "reset"`<br>- `lighting`（对象：颜色/强度/俯仰偏航/`enabled`/`actor_style`/`decal_enabled` 等）<br>- `video`（对象：`enabled`/`paused`/`loop`/`distance`/`width`/`offset_x`/`offset_y`/`path` 等） | 查询：`getStudio`（`StudioState`、`StudioConfig`）<br>命令：`CommandKind::SetStudio` + `StudioField_*`（`StudioField_AllLighting` / `StudioField_AllVideo` 及各子字段掩码）、`CommandKind::ResetStudio`（二者均 `bypassesProtection`） | [`DeveloperPage.tsx`](../frontend/src/motion/pages/DeveloperPage.tsx) `StudioTab`：`motionStore.applyStudioLighting` / `disableStudioLighting` / `applyStudioVideo` / `disableStudioVideo`（`studio.set`）、`resetStudioSettings`（`studio.reset`） |

---

## 4. 关键 Enum 与常量速查（`GakuMotionControlV1.h`）

- **`Playback`**：`Stopped=0`、`Playing=1`、`Paused=2`、`Preview=3`
- **`PlayMode`**：`Once=0`、`SingleLoop=1`、`ListLoop=2`、`Shuffle=3`
- **`ScenePreset`**：`Native=0`、`Green=1`、`Blue=2`、`Black=3`、`White=4`、`Gray=5`
- **`CameraMode`**：`Track=0`、`Hold=1`（legacy）、`Follow=2`
- **`FollowBehavior`**：`LookAt=0`、`FollowMove=1`
- **`CameraFollowTarget`**：`Hips=0`、`Chest=1`、`Head=2`
- **`StudioFocusMode`**：`Native=0`、`Eyes=1`、`Head=2`、`FixedDistance=3`
- **`GazeMode`**：`Auto=0`、`ForceOff=1`、`DesktopOn=2`
- **`PhysicsBackend`**：`Off=0`、`Fallback=1`、`Native=2`
- **`CommandFlag_*`**：`CommandFlag_None`（`0`）、`CommandFlag_Autoplay`（`1<<0`）、`CommandFlag_Save`（`1<<1`）、`CommandFlag_Reset`（`1<<2`）、`CommandFlag_Symmetrical`（`1<<3`）、`CommandFlag_SaveToGlobal`（`1<<4`）
- **`Error`**：`Ok`、`Pending`、`Unavailable`、`InvalidArgument`、`VersionMismatch`、`SizeMismatch`、`Unsupported`、`NotFound`、`NotReady`、`Protected`、`StaleSession`、`StaleMotion`、`Busy`、`Failed`
