# GakuMotion MCP 工具手册（GakuAutoTools 集成）

本手册由 **GakuMotion** 自身维护，面向通过 [GakuAutoTools](https://github.com/crested-ezios/GakuAutoTools)（`gakuautotools.registry/v1`）与 MCP 协议在后台自动化操控 GakuMotion 的 AI Agent 与脚本开发者。

- **C++ 控制契约与三层架构原理**：见 [`CONTROL_API_V1.md`](CONTROL_API_V1.md)
- **契约头文件**：[`include/GakuMotionControlV1.h`](../include/GakuMotionControlV1.h) · [`include/GakuMotionDiagnostics.h`](../include/GakuMotionDiagnostics.h)
- **适配器实现**：[`src/plugin/GkAutoToolsAdapter.hpp`](../src/plugin/GkAutoToolsAdapter.hpp)

---

## 1. 发现、命名与调用约定

GakuMotion 启动就绪后，会向 `GakuAutoTools` 的进程内注册表（`owner = "gakumotion"`）延迟注册 **16 个工具**。

- **MCP 动态工具名映射**：`GakuAutoTools` 的 `gaku_mcp_server.py` 会将注册名中的 `.` 替换为 `_` 并加上 `gaku_` 前缀，例如：
  - `motion.stage` → `gaku_motion_stage`
  - `motion.formation` → `gaku_motion_formation`
  - `diag.face` → `gaku_diag_face`
- **通用调用方式**：也可使用 `gaku_tools(owner="gakumotion")` 实时拉取完整 Schema，或通过 `gaku_call(name="motion.stage", arguments={...})` / HTTP `POST /call` 调用。
- **线程模型（调用方透明）**：
  - `motion.status`、`motion.scene_nodes`、`diag.physics`、`diag.face`、`diag.burst` 注册为 `GAKU_AUTOTOOLS_THREAD_MAIN`。
  - 其余 12 个控制/变更工具均注册为 `GAKU_AUTOTOOLS_THREAD_ANY`，经 `gakumotion.control/v1` 异步提交到 Unity 主线程消费并等待完成（默认超时 5000 ms）。
- **统一响应与错误语义**：
  - 所有工具返回 JSON 对象，包含 `"ok": true | false`。
  - 失败时附带 `"status"`（如 `InvalidArgument`、`Unavailable`、`Unsupported`、`NotFound`、`NotReady`、`Protected`、`StaleSession`、`StaleMotion`、`Busy`、`Failed`、`WrongThread`）与 `"error"` 诊断信息。

---

## 2. 工具速查总览（17 个）

| 注册名 | MCP 名称 | 线程 | 职责 |
|---|---|---|---|
| `motion.status` | `gaku_motion_status` | `MAIN` | 读取播放、时间线、相机、选中角色与时钟状态 |
| `motion.list` | `gaku_motion_list` | `ANY` | 列出曲库曲目（支持关键字过滤与触发重扫） |
| `motion.load` | `gaku_motion_load` | `ANY` | 按精确 key 加载曲目（单人与多人阵型均可用） |
| `motion.transport` | `gaku_motion_transport` | `ANY` | 播放走带、帧步进、倍速、音量、模式与旧版快捷设置 |
| `motion.stage` | `gaku_motion_stage` | `ANY` | 舞台背景一键隐藏/恢复、自动/手动设色、光影与替换预约 |
| `motion.scene_nodes` | `gaku_motion_scene_nodes` | `MAIN` | `cmn-parts` 子节点可见性租约控制 |
| `motion.formation` | `gaku_motion_formation` | `ANY` | 团曲/多人编排：状态、选槽、换位、偏移、重置/保存、来源复用 |
| `motion.facial` | `gaku_motion_facial` | `ANY` | 按槽位读写、重置或保存表情幅度（整体/眉/眼/嘴） |
| `motion.bone` | `gaku_motion_bone` | `ANY` | 51 块人形骨骼覆盖的查询、修改、对称重置、重载与保存 |
| `motion.camera` | `gaku_motion_camera` | `ANY` | 镜头预设、跟随部位/槽位、FOV、VMD 范围、对焦与偏移 |
| `motion.gaze` | `gaku_motion_gaze` | `ANY` | 视线模式、桌面注视及眼/头/身追随权重 |
| `motion.studio` | `gaku_motion_studio` | `ANY` | 摄影棚三点布光与背景视频幕布配置/重置 |
| `motion.experiment` | `gaku_motion_experiment` | `ANY` | 内存态实验开关（物理后端、BeforeQuartz、Miku 拟合等） |
| `motion.foot_grounding` | `gaku_motion_foot_grounding` | `ANY` | 读取或保存 VMD 脚底接地设置 |
| `diag.physics` | `gaku_diag_physics` | `MAIN` | 单人或多人全槽位次级物理诊断快照 |
| `diag.face` | `gaku_diag_face` | `MAIN` | 选中/指定角色表情通道数值诊断（支持过滤与差异筛选） |
| `diag.burst` | `gaku_diag_burst` | `MAIN` | `GakuBurstBridge` 物理桥摘要与可选 Trace 导出 |

---

## 3. 详细工具手册

### 3.1 状态、曲库与加载

#### `motion.status`
- **参数**：`{}`（无参数）
- **返回要点**：
  - `ok`、`available`、`ready`、`protectedContext`、`captureSuspended`、`formationActive`
  - `playback`（`0=Stopped`、`1=Playing`、`2=Paused`、`3=Preview`）、`time`、`duration`、`speed`、`motionCount`、`loadedMotionKey`
  - `camera`：`available`、`enabled`、`owned`、`restorePending`、`output`（`position`、`fov`、`orthographic`）、`projection`（`physical`、`focalLengthMm`、`sensorSizeMm`、`gateFittedFov`、`matrixFov`）、`focus`（`locked`、`overrideState`、`targetDepth`、`profileDepth`、`aperture`）
  - `actor`：`available`、`actorToken`、`character`、`displayName`、`faceName`
  - `clock`：`available`、`playbackState`、`currentTimeSeconds`、`timelineDurationSeconds`、`playbackSpeed`、`trackTitle`
  - `footGrounding` 含 `enabled`、`diagnostics` 和每个播放角色的 `actors`。每项含 `actorToken`、`character`、零起始 `slotIndex`（单人 `-1`）、`clipTimeSeconds`、`floorY`、`hipsDeltaM` 和 `hipsDropM`。
  - `feet` 按左右脚返回 `side`、`valid` 和有效脚的 `contactWeight`（0–1）、`heelBeforeM`、`toeBeforeM`、`heelAfterM`、`toeAfterM`、`reachClamped`。高度为相对参考地面的带符号米数；`toe*` 取前掌代理和随 ToeBase 转动的脚尖代理两者最低点。打开诊断后读取 Unity 写入后的变换，并每个活跃角色最多每秒记录一次摘要。IK 关闭时可同时开启诊断做对照。

#### `motion.list`
- **参数**：
  - `filter`（`string`，可选）：按曲目 `key` 或 `title` 做不区分大小写子串过滤
  - `refresh`（`boolean`，默认 `false`）：为 `true` 时先触发一次曲库重新扫描再返回列表
- **返回要点**：
  - `available`、`libraryRevision`、`motionCount`（过滤后数量）、`totalMotionCount`、`refreshed`、`loadedMotionKey`
  - `motions`（`string[]`）与 `details`（`[{key, title, subtitle, duration, durationSeconds, totalFrames, fps, isGroup, slotCount, hasAudio, hasCamera, hasFacial}]`）

#### `motion.load`
- **参数**：
  - `motion_key`（别名 `motionKey`，`string`，**必填**）：曲库精确 key（非文件路径）
  - `autoplay`（`boolean`，默认 `false`）：是否加载后立即播放
  - `mode`（`"preview" | "play"`，可选）：显式覆盖加载模式（`"play"` 等价于 `autoplay=true`）
- **说明**：单人与多人阵型激活（`formationActive == true`）下均可正常切歌。
- **返回要点**：`motionKey`、`loadedMotionKey`、`autoplay`、`mode`、`formationActive`、`playback`、`duration`、`libraryRevision`、`motionGeneration`

---

### 3.2 播放走带与快捷控制

#### `motion.transport`
- **参数**：
  - `action`（`string`，**必填**）：
    - `play` / `pause` / `stop` / `reload`
    - `seek`：配合 `value`（秒数，`>= 0` 且 `<= duration`）
    - `seek_frame`：配合 `frame`（别名 `value`，0-based 整数帧号）
    - `step_frame`：配合 `delta`（别名 `value`，`-1` 或 `1`）
    - `cycle`：配合 `delta`（别名 `value`，`[-100, 100]` 非零整数）
    - `speed`：配合 `value`（倍速，`[0.1, 5.0]`）
    - `play_mode`：配合 `mode`（别名 `value` / `play_mode`）：`"once"` (`0`)、`"single_loop"` (`1`)、`"list_loop"` (`2`)、`"shuffle"` (`3`)
    - `volume`：配合 `value`（`[0.0, 1.0]`）与可选 `save`（`boolean`）
    - `offset`：配合 `offset`（`[x, y, z]` 或 `{x, y, z}`，单人初始位置偏移；**多人阵型激活时返回 `Unsupported`**，请改用 `motion.formation`）
    - `camera`：配合 `camera` 对象（含 `enabled`、`mode`、`followBehavior`/`follow_behavior`、`followTarget`/`follow_target`、`rateXYZ`/`rate_xyz`/`followRate`/`follow_rate`；完整配置建议使用 `motion.camera`）
    - `scene`：配合 `scene` 整数（`0=Native`、`1=Green`、`2=Blue`、`3=Black`、`4=White`、`5=Gray`；完整背景与设色建议使用 `motion.stage`）
- **返回要点**：`ok`、`action`、`status`、`message`、`playback`、`time`、`duration`、`speed`、`playMode`、`musicVolume`

---

### 3.3 舞台、场景节点与摄影棚

#### `motion.stage`
用于控制摄影舞台背景显隐、纯色幕布颜色、光影联动及下次摄影舞台替换预约。**不传任何变更参数时为只读查询。**
- **参数**（全部可选，支持 `snake_case` 与 `camelCase` 别名）：
  - `backdrop`（`"native" | "solid_color"`）：
    - `"solid_color"`：**一键隐藏三维背景**，同步启用 `greenScreenActive` 与 `overrideCameraClear`；若同时未传颜色参数，则**自动沿用当前/默认纯色**（初始为纯绿 `[0, 1, 0, 1]`）。
    - `"native"`：恢复原生场景背景并还原相机天空盒。
  - `color_preset`（别名 `colorPreset`，`"green" | "blue" | "black" | "white" | "gray"`）：**手动选择预设纯色**（对应 `[0,1,0]`、`[0,0.35,0.85]`、`[0,0,0]`、`[1,1,1]`、`[0.5,0.5,0.5]`，Alpha 固定 `1.0`）。
  - `color_rgb`（别名 `colorRgb`，`[r, g, b]`，每项 `[0, 1]`）：**手动指定自定义 RGB 颜色**；若与 `color_preset` 同传，`color_rgb` 覆盖前者。
  - `lighting_effects`（别名 `lightingEffects`，`boolean`）：开关场景 `Lighting&PostEffects` 光影节点并联动 `camera.actorShadowExperimentMode`。
  - `custom_node_control`（别名 `customNodeControl`，`boolean`）：开关高级自定义场景节点接管（开启后会冻结 `StageManager` 自动显隐管理）。
  - `load_replacement`（别名 `loadReplacement`，`string`）：预设下次进入偶像摄影时替换的官方舞台 key（传空串 `""` 恢复原生，绕过页面保护检查）。
- **互斥提示**：当 `motion.scene_nodes` 持有独占租约（`owned == true` 或 `restorePending == true`）时，变更 `backdrop` / 颜色 / 光影等 `SetStage` 操作会返回 `Busy`，需先调用 `motion.scene_nodes(action="release")`。
- **返回要点**：`ok`、`updated`、`backdrop`、`hide_background`、`green_screen_active`、`override_camera_clear`、`color_rgb`、`green_screen_color`（RGBA）、`lighting_effects`、`custom_node_control`、`load_replacement`、`scene_name`、`selected_preset_index`、`restore_pending`

#### `motion.scene_nodes`
对当前场景 `cmn-parts` 下的一级子节点（自动排除 `floor`、容器本身、角色、灯光与碰撞节点）进行显隐租约控制：
- **参数**：
  - `action`（`"list" | "apply" | "release"`，默认 `"list"`）
  - `updates`（数组，`action="apply"` 时使用）：`[{"name": "...", "handle": 123, "active": false}]`（`name` 或 `handle` 匹配均可）
- **返回要点**：`list` 返回 `available`、`ready`、`count`、`owned`、`restorePending`、`catalogRevision`、`nodes`；使用完毕应调用 `release` 归还基线。

#### `motion.studio`
配置摄影棚自定义三点布光与背景视频幕布（设置写入 `stage_studio.json` 且绕过保护拦截）：
- **参数**：
  - `action`（`"status" | "set_lighting" | "set_video" | "reset"`，默认 `"status"`）
  - `lighting`（`object`，`set_lighting` 时必填）：支持 `enabled`、`actor_style`、`decal_enabled`、`key_color` / `fill_color` / `rim_color` / `decal_tint`（`[r,g,b]` in `[0,1]`）、`key_intensity` / `fill_intensity` / `rim_intensity`（`[0,8]`）、`key_yaw` / `fill_yaw` / `rim_yaw`（`[-180,180]`）、`key_pitch` / `fill_pitch` / `rim_pitch`（`[-90,90]`）、`actor_intensity`（`[0,4]`）、`rim_power`（`[0,8]`）、`decal_intensity_scale`（`[0,10]`），均支持 `camelCase` 别名。
  - `video`（`object`，`set_video` 时必填）：支持 `enabled`、`paused`、`loop`、`distance`（`[0.25,100]`）、`width`（`[0.1,100]`）、`offset_x` / `offset_y`（`[-50,50]`）、`path`（本地 Windows 绝对路径，`enabled=true` 时非空）。

---

### 3.4 团曲与多人编排

#### `motion.formation`
管理多人舞台的逻辑槽位、站位互换、每槽位世界偏移与朝向、以及超编槽位的动作来源复用。
- **参数**：
  - `action`（`"status" | "select_slot" | "swap_slots" | "set_offset" | "reset_offset" | "save_offset" | "set_source"`，默认 `"status"`）
  - `slot_index`（别名 `slotIndex`，整数 `0..slotCount-1`）：用于 `select_slot`、`set_offset`、`reset_offset`、`save_offset`、`set_source`。
  - `from_slot` / `to_slot`（别名 `fromSlot` / `fromSlotIndex`、`toSlot` / `toSlotIndex`）：用于 `swap_slots`，需为两个不同有效槽位索引。
  - 位置与朝向（用于 `set_offset`，至少传坐标或 `yaw_degrees` 之一；未传字段保持该槽当前值）：
    - `offset`：`[x, y, z]` 或 `{x, y, z}`，也可直接平铺传 `x`、`y`、`z`（米）
    - `yaw_degrees`（别名 `yawDegrees`）：绕世界 Y 轴旋转角度（`[-360, 360]` 度）
  - `source_slot_index`（别名 `sourceSlotIndex`，整数 `0..trackPositionCount-1`）：用于 `set_source`，指定该槽位复用的团曲位置轨道。
- **返回要点**：
  - `active`、`available`、`verified`、`isGroupSong`、`trackPositionCount`、`slotCount`、`selectedSlotIndex`、`revision`、`actorEpoch`
  - `slots[]`：`index`、`slotIndex`、`occupied`、`actorToken`、`actorInstanceId`、`character`、`displayName`、`shortName`、`sourceSlotIndex`、`sourceMode`、`built`、`hasTrack`、`bound`、`isOverflow`、`physicsBackend`、`offset: {x, y, z, yawDegrees}`
- **并发提示**：修改始终校验快照时的 `formationRevision` 与 `actorEpoch`，换人或切歌后需重新读取。

---

### 3.5 表情、骨骼、视线与镜头

#### `motion.facial`
按槽位读写、重置或保存表情幅度（整体与分项倍率相乘，范围 `[0, 2]`）。**不传变更参数时为只读查询。**
- **参数**：
  - `slot_index`（别名 `slotIndex`，整数 `>= -1`，默认 `-1`）：`-1` 表示当前选中槽位，`0..slotCount-1` 可直接操作任意槽位而无需切换选中状态。
  - `overall`、`brow`、`eye`、`mouth`（`number`，`[0, 2]`）：支持部分更新，未传分量保持不变。
  - `reset`（`boolean`，默认 `false`）：全部恢复 `1.0`（不能与显式权重字段同时传入）。
  - `save`（`boolean`，默认 `false`）：保存至 `Configs/gakumotion/facial_weights.json`（按角色保存 `by_character`）。
- **返回要点**：`ok`、`updated`、`saved`、`slot_index`、`overall`、`brow`、`eye`、`mouth`

#### `motion.bone`
对当前选中角色的人形骨骼（51 块标准骨骼）执行局部/世界欧拉角微调：
- **参数**：
  - `action`（`"list" | "set" | "reset" | "reset_all" | "set_master" | "reload" | "save_motion" | "save_global"`，默认 `"list"`）
  - 目标骨骼（`set` / `reset` 必填其一）：`humanoid_id`（别名 `humanoidId` / `hid`，`0..53` 对应有效人形骨 ID）或 `bone`（别名 `bone_name` / `boneName`，如 `"Hips"`、`"LeftUpperArm"` 等）
  - 角度（`set` 使用）：`pitch`、`yaw`、`roll`（度），或 `euler_deg` / `eulerDeg`（`[p, y, r]` / `{x, y, z}`）
  - `space_world`（别名 `spaceWorld`，`boolean`，默认 `false`）、`enabled`（`boolean`，`set` 默认 `true`；`set_master` **必填**）、`symmetrical`（`boolean`，默认 `false`）
- **返回要点**：`ok`、`action`、`master_enabled`、`revision`、`effective_count`、`overrides[]`

#### `motion.camera`
读写并保存镜头配置（**不传参数时为只读查询**）：
- **参数**（全部可选，支持 `camelCase` 别名）：
  - `preset`：`"game" | "vmd" | "follow" | "look_at"`
  - `follow_target`：`"hips" | "chest" | "head"`
  - `slot_index`（整数 `>= -1`）：`-1` 为全员中心，`0..N-1` 为指定槽位
  - `fov`（`followFov`，`[1, 179]`）、`vmd_range_scale`（`[0.3, 1.0]`）
  - `studio_focus_mode`：`"native" | "eyes" | "head" | "fixed_distance"`、`studio_focus_distance`（`[0.1, 50.0]`）
  - `offset`（`[x, y, z]` 或 `{x, y, z}`）：根据当前/目标模式写入 `vmdOffset` / `followOffset` 及对应模式变换
  - `save`（`boolean`，默认 `false`）：写入 `Configs/gakumotion/camera.json`

#### `motion.gaze`
读写视线控制器状态（**不传参数时为只读查询**）：
- **参数**：`mode`（`"auto" | "force_off" | "desktop_on"`）、`desktop_look_at`（`boolean`）、`eye_weight` / `head_weight` / `body_weight`（`[0, 1]`）

---

### 3.6 实验参数与数值诊断

#### `motion.experiment`
读写内存态实验开关（不落盘修改 `control.json`）及当前选中角色的嘴部权重：
- **参数**：`before_quartz_experiment`（`boolean`）、`secondary_physics_backend`（`0|1|2` 或 `"off"|"fallback"|"native"`）、`preserve_animator`（`boolean`）、`miku_mouth_fit`（`boolean | -1..1 | null`）、`mouth_weight`（`[0, 2]`）、`waist_support`（`boolean`）

#### `motion.foot_grounding`

传入 `{}` 读取当前配置。写入任意字段即合并并保存至 GakuMotion 配置目录的 `foot_grounding.json`。以下参数均可省略。

| 参数 | 默认值 | 范围或用途 |
|---|---:|---|
| `enabled` | `true` | 启用 VMD 脚底接地 |
| `diagnostics` | `false` | 开启变换读回和每秒摘要 |
| `contact_height_m` | 0.035 | 0.005–0.15 m |
| `blend_seconds` | 0.10 | 0–1 s |
| `max_hips_drop_m` | 0.08 | 0–0.30 m |
| `max_sole_angle_deg` | 35 | 0–90° |

用 `{"enabled":false,"diagnostics":true}` 记录原始姿态。使用 `{"enabled":true}` 重新开启并保留诊断设置。地面为各角色布局位置的水平面，加 `stageFloorYOffset`。

#### `diag.physics`
- **参数**：`slot_index`（可选，整数 `>= 0`）
- **返回要点**：单人返回顶层 `requestedBackend` / `actualBackend` / `bridgeState` / `solvedBones` / `boundBones` 等计数器；多人阵型时额外返回全槽位 `slots[]`。

#### `diag.face`
- **参数**：`only_active`（默认 `true`）、`only_diff`（默认 `false`）、`eps`（默认 `0.0001`）、`filter`（子串）、`limit`（`1..1024`，默认 `64`）、`slot_index`（可选）
- **返回要点**：`status`、`channelCount`、`sequence`、`unityFrame`、`playbackState`、`clipTime`、`actor`、`slotIndex`、`channels[{name, index, target, before, after}]`、`matchedCount`、`truncated`

#### `diag.burst`
- **参数**：`dump_trace`（默认 `false`，为 `true` 时导出追踪文件并返回 `traceDumped` / `traceResult` / `tracePath`）
- **返回要点**：`mode`（`"single" | "multi"`）、`beforeQuartz`、`requestedBackend`、`actualBackend`、`state`、`stateName`、`fault`、`writes`、`slots[]`

---

## 4. 常见自动化场景示例

### 4.1 舞台一键隐藏背景与设色
```json
// 1) 一键隐藏背景并自动沿用当前/默认纯色（默认绿幕）
{ "name": "motion.stage", "arguments": { "backdrop": "solid_color" } }

// 2) 一键隐藏背景并手动指定中性灰预设（或自定义 color_rgb: [0.18, 0.18, 0.18]）
{ "name": "motion.stage", "arguments": { "backdrop": "solid_color", "color_preset": "gray" } }

// 3) 恢复原生舞台背景与天空盒
{ "name": "motion.stage", "arguments": { "backdrop": "native" } }
```

### 4.2 团曲换位、偏移与逐槽位表情幅度调节
```json
// 1) 加载团曲（多人阵型下可直接加载）
{ "name": "motion.load", "arguments": { "motion_key": "Beyond the way", "autoplay": false } }

// 2) 查询当前槽位分配与偏移
{ "name": "motion.formation", "arguments": { "action": "status" } }

// 3) 调换 0 号位与 2 号位角色
{ "name": "motion.formation", "arguments": { "action": "swap_slots", "from_slot": 0, "to_slot": 2 } }

// 4) 调整 1 号位世界坐标偏移与朝向，并保存至当前团曲 info.json
{ "name": "motion.formation", "arguments": { "action": "set_offset", "slot_index": 1, "offset": [-0.6, 0.0, 0.25], "yaw_degrees": 12.0 } }
{ "name": "motion.formation", "arguments": { "action": "save_offset", "slot_index": 1 } }

// 5) 直接调整 1 号位表情幅度并保存
{ "name": "motion.facial", "arguments": { "slot_index": 1, "overall": 1.0, "mouth": 0.85, "save": true } }
```

---

## 5. 已知边界与当前未覆盖范围

1. **多人阵型下的旧 `offset` 边界**：`formationActive == true` 时，`motion.transport(action="offset")` 与旧 `gakumotion.control/v0` 的 `Load`/`Offset` 仍按设计返回 `Unsupported`；**多人编排请使用 `motion.load` 切歌，并使用 `motion.formation`（`set_offset` / `reset_offset` / `save_offset` / `swap_slots` / `set_source`）调整站位**。
2. **`motion.stage` 与 `motion.scene_nodes` 租约互斥**：当 `motion.scene_nodes` 处于 `owned=true` 或 `restorePending=true` 时，修改 `motion.stage` 会被拒并返回 `Busy`，须先执行 `motion.scene_nodes(action="release")`。
3. **当前未通过 `motion.stage` 暴露的内部能力**：官方 `env_3d_*` 舞台热挂载/卸载（`StageManager::ApplyPreset(6..12)`）、舞台位置微调（`stageFloorYOffset` / `stageYawOffset` / `stagePosXOffset` / `stagePosZOffset`）以及通用候选树 `stage.scan` / `stage.toggleNode` 当前仍由 Web Panel 与 `StageManager` 管理。
4. **快照读取字段边界**：`motion.formation(action="status")` 的 `slots[]` 不直接包含 `facialWeights`（需调用 `motion.facial(slot_index=...)` 读取），`motion.list` 的 `details[]` 不包含 `positions[]` 默认偏移明细。
