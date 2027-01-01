# GakuMotion Web Panel Bridge 协议（v1）

前端权威定义：`frontend/src/motion/protocol.ts`（分模块位于 `frontend/src/motion/protocol/*.ts`）。本文档供 GakuMotion native
web-panel 服务（`gakumotion.web-panel/v1`，`src/web/GkBridgeTypes.hpp` / `src/web/GkBridgeDispatch.inl`）与 GakuLoader 转发层对齐。
传输核心在 `frontend/src/bridge/core.ts`。

## 1. Wire 形状（必须严格一致）

所有消息为 JSON 对象，`v` 必须等于 `1`，否则前端直接忽略。

```jsonc
// 请求（React → native）
{ "v": 1, "id": 1, "type": "request", "method": "player.play", "params": {} }

// 成功响应（native → React，id 与请求一致）
{ "v": 1, "type": "response", "id": 1, "ok": true, "result": {} }

// 失败响应
{ "v": 1, "type": "response", "id": 1, "ok": false,
  "error": { "code": "stale_revision", "message": "曲库已变化", "details": {} } }

// 事件（native → React）
{ "v": 1, "type": "event", "name": "player.stateChanged", "payload": {}, "seq": 12, "sid": 1 }
```

- `seq`：每个 session 内单调递增（用于诊断，前端目前不据此排序）。
- `sid`：native session id。前端收到更大的 `sid` 会 reject 所有 pending 请求
  （错误码 `reset`）；收到更小的 `sid` 的事件被丢弃。
- `bridge.hello` 的 result 必须含 `{ "protocol": 1, "sessionId": <number> }`。
- 服务关闭/失效时推送 `{ "name": "bridge.closed", "payload": { "reason": "..." } }`。
- 请求默认 15s 超时（前端 `timeout`），支持 AbortSignal（`cancelled`）。

## 2. 能力协商

启动顺序：`bridge.hello` → `motion.hello` → `state.get`。

`motion.hello` result：

```jsonc
{
  "protocol": 1,
  "sessionId": 1,
  "pluginVersion": "0.3.0-beta.3",
  "supportedMethods": ["bridge.hello", "bridge.ping", "motion.hello", "state.get", "player.play", "..."],
  "supportedEvents": ["player.stateChanged", "library.changed", "..."]
}
```

**前端只调用 `supportedMethods` 中列出的方法。** 未列出的方法在 UI 上显示
“待迁移/不可用”，不会发出请求。native 对未实现方法仍应返回
`{ "code": "not_implemented" }`（防御未知调用）。

## 3. 错误码

| code | 语义 |
|---|---|
| `unknown_method` | allow-list 之外的方法 |
| `not_implemented` | 已注册但尚未实现（待迁移） |
| `invalid_params` | 参数缺失/越界/格式错误 |
| `stale_revision` | libraryRevision 不匹配（曲库已变化） |
| `stale_token` | actor token/epoch 过期 |
| `not_allowed` | injectionAllowed=false 或权限不足 |
| `not_ready` | 播放器/镜头/场景接口未就绪 |
| `protected` | 播放中编辑保护等（issue#5 语义） |
| `busy` | 导入/刷新/对话框进行中 |
| `failed` | 操作执行失败（message 携带用户可读原因） |
| `internal` | 未分类异常 |

前端本地错误码（不由 native 产生）：`timeout`、`cancelled`、`closed`、`reset`、
`transport_error`、`no_webview`。

## 4. 状态快照 `state.get`

result（完整形状见 protocol.ts `MotionStateSnapshot`）：

```jsonc
{
  "permission": { "injectionAllowed": true, "notice": "" },
  "player": {
    "state": "stopped",            // stopped | playing | paused | preview
    "title": "未加载曲目",
    "time": 0,                      // 秒，连续时间
    "duration": 0,                  // 秒，TimelineDuration
    "totalFrames": 0,               // 采样帧数；末帧 = totalFrames - 1
    "fps": 60,
    "speed": 1,                     // 0.1..3
    "volume": 1,                    // 0..1（UI 显示 0-100%）
    "playMode": 1                   // 见 §6
  },
  "library": {
    "revision": 7,                  // libraryRevision，单调递增
    "entries": [ { "id": "folder-key", "title": "...", "subtitle": "", "directory": "PluginData/gakumotion/motions/...",
                   "durationSeconds": 200, "totalFrames": 12000,
                   "hasMotion": true, "hasFacial": false, "hasCamera": true, "hasAudio": true,
                   "audioFile": "song.flac", "hasCover": false,
                   "isGroup": false, "positionCount": 1, "positions": [] } ],
    "refreshing": false,
    "notice": ""
  },
  "loaded": {
    "motionKey": "",                // 当前加载曲目 key
    "generation": 0,                // loadedMotionGeneration
    "injectionSession": 0,          // 权限会话；变化时前端丢弃 scrub
    "sourceMissing": false,
    "sourceChanged": false
  },
  "playlist": { "mode": 1, "notice": "" },
  "actors": {
    "epoch": 3,                     // actorRosterEpoch
    "actors": [ { "token": 123, "label": "咲季", "character": "hski",
                  "displayName": "花海咲季", "shortName": "咲季", "selected": true } ],
    "targetLabel": "咲季",
    "boundLabel": "咲季"
  },
  "formation": {
    "active": false, "available": false, "verified": false,
    "isGroupSong": false, "trackPositionCount": 1, "slotCount": 1,
    "selectedSlotIndex": 0, "revision": 1, "actorEpoch": 1, "notice": "",
    "slots": [ { "slotIndex": 0, "occupied": false, "actorToken": 0, "actorInstanceId": 0,
                 "character": "", "shortName": "", "displayName": "", "isOverflow": false,
                 "hasTrackMotion": false, "sourceSlotIndex": 0, "placementDirty": false,
                 "hasActorBoneOverrides": false, "physicsBackend": "",
                 "offset": { "x": 0, "y": 0, "z": 0, "yawDegrees": 0 },
                 "facialWeights": { "overall": 1, "brow": 1, "eye": 1, "mouth": 1 } } ]
  },
  "camera": {
    "settings": { /* CameraSettings，见 §7 */ },
    "available": true, "owned": false, "hasTrack": true,
    "error": "", "followTargetError": "", "notice": ""
  },
  "stage": { "settings": { /* StageSettings，见 §8 */ }, "sceneName": "", "statusNotice": "" },
  "stageNodes": [ /* StageNode[] */ ],
  "facial": { "weights": { "overall": 1, "brow": 1, "eye": 1, "mouth": 1 }, "notice": "" },
  "position": { "offset": { "x": 0, "y": 0, "z": 0 }, "notice": "" },
  "physicsBackend": 2,              // 0 关闭 / 1 内建 / 2 原生（实验）
  "musicVolumeSupport": 0,          // <0 表示后端不支持独立音量
  "musicVolumeNotice": "",
  "importProgress": null,           // 或 { active, finished, succeeded, progress(0..1), stage, statusText, errorDetail, importedKey? }
  "motionsRoot": "PluginData/gakumotion/motions",
  "gaze": { /* GazeState */ },
  "bone": { /* BoneState */ },
  "sole": { /* SoleState */ },
  "solePitch": { /* SolePitchState */ },
  "studio": { /* StudioState */ },
  "experiments": { /* ExperimentsState */ },
  "clock": { "autoMode": true, "runMode": "realtime", "configuredSource": "audio", "effectiveSource": "engine_delta",
             "fpsNumerator": 60, "fpsDenominator": 1, "waitingForRenderComplete": false,
             "leaseId": 0, "leaseOwner": "", "evaluatedFrameSerial": 0 },
  "audioEffect": { "available": false, "activeId": "flat", "presets": [] }
}
```

## 5. 事件

| name | payload | 频率/时机 |
|---|---|---|
| `player.stateChanged` | PlayerState（同上） | 播放中 ~10Hz（onUiTick 节流）；命令后立即 |
| `permission.changed` | `{ injectionAllowed, notice }` | 权限翻转；false 时前端丢弃进行中的 scrub |
| `library.changed` | `{ revision, entries, refreshing, notice }` | 刷新/导入/删除后 |
| `library.coverReady` | `{ key, hasCover, coverDataUri }` | 曲目封面异步解码完成 |
| `loaded.changed` | `{ motionKey, generation, injectionSession, sourceMissing, sourceChanged }` | 加载/重载/源文件变化 |
| `playlist.changed` | `{ mode, notice }` | 模式/通知变化 |
| `actors.changed` | `{ epoch, actors, targetLabel, boundLabel }` | roster/选择变化 |
| `formation.changed` | `StageFormation`（同上） | 舞台编排/槽位变化 |
| `camera.changed` | `{ settings, available, owned, hasTrack, error, followTargetError, notice }` | 设置被 native 确认/外部变化（pending ack 依据） |
| `stage.changed` | `{ settings, sceneName, statusNotice }` | 舞台设置确认 |
| `stage.nodesChanged` | `{ nodes: StageNode[] }` | 节点扫描或切换后 |
| `facial.changed` | `{ weights, notice }` | 表情幅度变化/保存结果 |
| `position.changed` | `{ offset, notice }` | 初始位置变化/保存结果 |
| `settings.changed` | `{ physicsBackend }` | 物理后端变化 |
| `import.progress` | `{ active, finished, succeeded, progress, stage, statusText, errorDetail, importedKey? }` | 导入进度（见 §10） |
| `appearance.changed` | `{ theme, uiScale, dpiScale, scaleLimited }` | 宿主外观（可选转发） |
| `gaze.changed` | `GazeState` | 视线设置变化 |
| `bone.changed` | `BoneState` | 骨骼微调变化 |
| `sole.changed` | `SoleState` | 鞋底测量变化 |
| `solePitch.changed` | `SolePitchState` | Pitch Demo 状态变化 |
| `studio.changed` | `StudioState` | 布光与视频状态变化 |
| `experiments.changed` | `ExperimentsState` | 实验设置或 Miku 拟合状态变化 |
| `clock.changed` | `ClockState` | 时钟模式/源/帧率或录制租约变化 |
| `audioEffect.changed` | `AudioEffectState` | `GakuAudio` 音效预设或可用性变化 |
| `bridge.closed` | `{ reason }` | 服务关闭 |

## 6. 播放语义（与 ImGui 一致）

- `playMode`：`0=播放一次, 1=单曲循环, 2=列表循环, 3=随机播放`；
  ensemble 激活时 UI 只显示 `0=演出一次, 1=整场循环`（数值复用 0/1）。
  非法值按 1 处理。默认 1。
- `speed` 档位：`0.1, 0.2, 0.5, 0.8, 1.0, 1.2, 1.5, 2.0, 3.0`。
- `volume`：0..1 浮点。`player.setVolume` 拖动中调用；**松开时前端追加
  `player.saveVolume`**（commit 才保存）。
- 帧基准：**0-based**。`player.seekFrame { frame }` 末帧 = `totalFrames - 1`；
  越界返回 `invalid_params`。`player.stepFrame { delta: -1 | 1 }` 暂停并帧步。
- `player.seek { seconds }`：秒，可位于两采样帧之间；`> duration` 由前端拦截，
  native 也应拒绝（`invalid_params`）。
- scrub 三段式：`player.scrubBegin { seconds }`（冻结主时钟）→
  `player.scrubUpdate { seconds }`（拖动中）→ `player.scrubEnd { seconds }`（提交）。
  权限丢失/曲目切换时前端**丢弃** scrub（不再发 scrubEnd），native 侧也应在
  权限翻转时自行结束 scrub 状态。
- `player.stop`：归零并恢复游戏动作。`player.cycle { delta }`：ensemble 激活时
  前端禁用；native 返回 `protected`。
- `player.reload`：重新加载当前曲目，保留时间并暂停。

## 7. CameraSettings（与 GkCamera.hpp 数值一致）

```jsonc
{
  "enabled": true,
  "mode": 0,                        // CameraMode: Track=0, Hold=1(legacy), Follow=2
  "followBehavior": 1,              // LookAt=0, FollowMove=1
  "followTarget": 0,                // Hips=0, Chest=1, Head=2
  "followActor": false,
  "followPlacementYaw": false,
  "limitToScene": false,
  "boundsMin": { "x": -5, "y": 0.05, "z": -5 },
  "boundsMax": { "x": 5, "y": 5, "z": 5 },
  "followOffset": { "x": 0, "y": 0.6, "z": 3 },
  "targetOffset": { "x": 0, "y": 0.4, "z": 0 },
  "vmdOffset": { "x": 0, "y": 0, "z": 0 },
  "vmdRangeScale": 1,               // 0.3..1.0
  "vmdScaleAroundActor": false,
  "followFactor": { "x": 1, "y": 1, "z": 1 },   // 0..1
  "followRate": { "x": 0.1, "y": 0.1, "z": 0.1 }, // 0..1
  "followFov": 45,                  // 15..90
  "srpFinalOverwriteFallback": false,
  "actorShadowExperimentMode": 0,   // 0 默认 / 1 锚定角色 / 2 旁路
  "transformTrack":      { "position": { "x": 0, "y": 0, "z": 0 },   "rotation": { "x": 0, "y": 0, "z": 0 } },
  "transformFollowMove": { "position": { "x": 0, "y": 0.6, "z": 3 }, "rotation": { "x": 0, "y": 0, "z": 0 } },
  "transformLookAt":     { "position": { "x": 0, "y": 0.6, "z": 3 }, "rotation": { "x": 0, "y": 0, "z": 0 } },
  "usePerModeTransforms": false
}
```

- UI 快捷模式映射：`游戏 → enabled=false`；`VMD → enabled=true, mode=Track`；
  `跟随 → mode=Follow, followBehavior=FollowMove, followActor=true`；
  `注视 → mode=Follow, followBehavior=LookAt, followActor=true`。
- `camera.set { settings }`：立即应用；native 确认后推 `camera.changed`，
  前端以“快照 settings 与 expected 深度相等”作为 pending ack。
- `camera.save`：写 camera.json。
- legacy `usePerModeTransforms=false` 时前端自动把 vmdOffset/followOffset
  同步进对应 transform 并升级（与 ImGui 相同）。

## 8. StageSettings（与 GkStageManager.hpp 一致）

```jsonc
{
  "hideBackground": false,
  "greenScreenActive": false,
  "greenScreenColor": [0, 1, 0, 1],   // RGBA 0..1
  "screenDistance": 4, "screenScale": 35, "screenHeightOffset": 1,
  "overrideCameraClear": false,
  "selectedPresetIndex": 0,
  "customStageKey": "", "loadReplacementKey": "",
  "stageFloorYOffset": 0, "stageYawOffset": 0, "stagePosXOffset": 0, "stagePosZOffset": 0,
  "lightingEffectsEnabled": true,
  "customNodeControl": false
}
```

**跨域联动必须由 native 在 `stage.set` 内保留**：
- `lightingEffectsEnabled` 变化 → 同步 `cameraSettings.actorShadowExperimentMode = enabled ? 1 : 2`
  并推 `camera.changed`（ImGui 原来在 UI 层做，迁移后下沉到 native，前端只发 stage.set）。
- `hideBackground=true` → `greenScreenActive=true, overrideCameraClear=true`；
  `hideBackground=false` → 两者清零并恢复 skybox（RestoreCameraSkybox）。
  前端会同时提交这些字段，native 以提交值为准并执行 skybox 恢复副作用。
- 视觉舞台设置（`stage.set`）仅作用于当前运行态，不写入 `stage.json`；`stage.json` 仅由 `stage.setLoadReplacement` 持久化 `loadReplacementKey`。

## 9. Library 守卫与删除确认

- `library.select { key, autoplay, revision }`：revision 必须等于当前
  libraryRevision，否则 `stale_revision`。autoplay=true 双击播放/播放选中；
  false 加载预览。
- `library.delete { key, revision }`：
  1. 前端先弹确认模态，显示 key + directory + “永久删除整个曲目目录…无法撤销”。
  2. 模态打开期间若 `library.changed` 使 revision 变化 / key 消失 / directory
     变化 → 显示“曲库已变化，请取消后重新选择曲目。”并禁用确认按钮。
  3. 确认时携带**打开模态时记录的 revision**；native 不匹配返回 `stale_revision`。
  4. 导入/刷新进行中 native 返回 `busy`；播放中保护按 Core 语义返回 `protected`。
- `library.refresh`：重新扫描；完成后推 `library.changed`。
- `library.openFolder`：native ShellExecute 打开 motionsRoot。

## 10. 其余方法

| method | params | result | 备注 |
|---|---|---|---|
| `actors.selectTarget` | `{ token, epoch }` | `{}` | epoch 过期 → `stale_token` |
| `actors.getPortrait` | `{ character?, token? }` | `{ ok, character, cached, dataUri }` | 读取或按缓存获取角色立绘 PNG Data URI |
| `facial.setWeights` | `{ overall, brow, eye, mouth }` | `{}` | 各 0..2；作用于当前选中槽位或当前驱动角色 |
| `facial.save` | `{}` | `{}` | 保存默认 |
| `position.set` | `{ x, y, z }` | `{}` | 各 `-10..10` 米（由 `GkBridgeDispatch.inl` 校验）；即时生效 |
| `position.save` | `{}` | `{}` | 保存为下次启动默认 |
| `settings.setPhysics` | `{ backend }` | `{}` | 0/1/2；本次运行生效 |
| `shell.setTextInputActive` | `{ active }` | `{}` | 宿主转发：editable focus 热键抑制 |
| `appearance.get` | `{}` | `{ theme, uiScale, dpiScale, scaleLimited }` | 可选宿主转发 |

### 扩展域与媒体方法（capability 门控；未 advertise 前前端显示“待迁移/不可用”）

权威类型见 `frontend/src/motion/protocol/*.ts`。

**文件对话框 / 导入 / 封面 / 编辑**

| method | params | result |
|---|---|---|
| `dialog.pickFile` | `{ kind, multiple }` | `{ dialogId }` |
| `dialog.poll` | `{ dialogId }` | `{ state: pending/accepted/cancelled/failed, paths, notice }` |
| `library.probeFiles` | `{ paths }` | `{ classification: ImportClassification, probes: VmdProbe[] }` |
| `library.import` | `{ request: ImportRequest }` | `{ started }` |
| `library.rebakeAll` | `{}` | `{ started }` |
| `library.startEdit` | `{ key, revision }` | `EditEntryInfo { key, title, subtitle?, hasFacial, hasCamera, hasAudio, audioFile?, hasCover?, isGroup?, positionCount?, positions?, timing }` |
| `library.probeAudio` | `{ path, includeCover? }` | `AudioProbeInfo` |
| `library.getCover` | `{ key?, directory? }` | `{ hasCover, coverDataUri, pending? }` |
| `library.setCover` | `{ key, coverDataUri?, clear? }` | `{ hasCover, coverDataUri, revision }` |
| `library.readImagePreview` | `{ path }` | `{ dataUri }` |

- `kind`：`0`=全部演出与导入素材（`*.vmd;*.gkcamera;*.wav;*.mp3;*.flac;*.ogg;*.oga;*.m4a;*.aac;*.opus`） `1`=动作 VMD `2`=表情 VMD `3`=镜头（`*.vmd;*.gkcamera`） `4`=音频文件（`*.wav;*.mp3;*.flac;*.ogg;*.oga;*.m4a;*.aac;*.opus`） `5`=本地视频（studio 用） `6`=封面图片（`*.png;*.jpg;*.jpeg;*.webp;*.bmp`）。过滤串与 `GkPluginWebPanelHost.inl` 一致。
- `dialog.poll` 由前端以 ~200ms 轮询直到非 pending；同一时刻只允许一个对话框（busy）。
- `library.probeFiles`：classification 为 ClassifyImportFiles 语义（建议标题/四槽推荐/多位置候选 `motionCandidates`/不支持音频计数）；probes 为每个 `.vmd`/`.gkcamera` 的 VmdProbe（tendency:
  `invalid/motionOnly/motionAndFacial/facialOnly/cameraOnly/empty`；`isGkCamera`→[烘焙镜头]；含 `hasRootOrigin` / `rootOrigin`）。
- `ImportRequest`：`{ title, subtitle?, editKey(''=新增), motionFile, motionVmd?, facialFile, cameraFile, audioFile,
  disableMorph, clearCamera, clearAudio, coverDataUri?, clearCover?, fps(0=auto), sourceFps?, rebakeOutput?, timing: PerformanceTiming, isGroup?, positions? }`。
  三态映射：新增 facial 自动=不传 morphVmd 也不 disableMorph；（不导入）=disableMorph；
  编辑（留空/清除）=disableMorph，[保持当前已导入轨道]=两者都不传。audio 同理用 clearAudio；
  camera 编辑清除=clearCamera。timing 每槽 `{ speed>=0, offsetSeconds }`（秒，正数后移）。
- `library.rebakeAll` 保留为兼容接口。设置页仅在有批次记录时显示进度或结果，不提供批量启动按钮。暂停或播放返回 `protected`，已有曲库任务返回 `busy`。使用新版导入器逐曲迁移身体动作，沿用可读取的项目内 VMD 源文件，无需旧指纹。每首多人曲的全部站位一起发布。进度与结束汇总复用 `import.progress`，`stage` 为 `REBAKE`，`rebakeRunId` 标记本批次。终态可返回 `rebakeFailedTracks` 曲名数组，`rebakeFailedTracksTruncated` 表示其余条目可查导入日志。批次不发送 `importedKey`。
- `library.startEdit`：revision 不匹配→`stale_revision`；key 不存在→`invalid_params`。
- 播放中编辑保护（`fix-issue-5`，已合入 `9051ce8`）：编辑已加载且 `Playing`/`Paused` 的曲目时 native 在 `library.import` 阶段即返回 `protected` 错误（`"当前曲目正在播放，无法替换其资源文件。请停止播放后重试。你的修改尚未丢失。"`）；前端弹窗保留用户输入并提供 **“停止并保存”**（先调用 `player.stop`，停止确认后自动重新提交），同时对导入失败自动切换至错误展示，防止进度模态卡死。
- `import.progress` 事件与 `state.get.importProgress` 形状：
  `{ active, finished, succeeded, progress(0..1), stage, statusText, errorDetail, importedKey? }`。
  前端全局进度模态：最短显示 550ms；提交后 250ms 内到达的 finished+succeeded 视为
  stale-success 忽略（awaitingImportStart 守卫）；失败切换到独立错误模态显示 errorDetail。

**整窗拖放**

| method | params | result |
|---|---|---|
| `drop.setTarget` | `{ enabled }` | `{}` |
| `drop.poll` | `{}` | `{ files: string[] }`（消费已投放文件，空=无） |
| `drop.peek` | `{}` | `DropPeek { visual: none/armed/hover/invalid, fileCount, accepted, hostElevated, hostBlocked }` |

- 前端在曲库页且无模态/导入/刷新/对话框时注册目标；~200ms 轮询 peek+poll。
- accepted=批次内受支持文件数（`.vmd`/`.gkcamera`/`.wav`/`.mp3`/`.flac`/`.ogg`/`.oga`/`.m4a`/`.aac`/`.opus`/`.wma`）；
  accepted=0 且有文件→invalid。hostElevated/hostBlocked 为宿主能力位，非拖拽态。

**舞台站位与编排 formation.\***（替代已移除的 `ensemble.*`）

| method | params | result | 备注 |
|---|---|---|---|
| `formation.selectSlot` | `{ slotIndex }` | `{}` | 选中当前编辑槽位 |
| `formation.swapSlots` | `{ fromSlotIndex, toSlotIndex }` | `{}` | 互换两个槽位的绑定角色 |
| `formation.setSlotOffset` | `{ slotIndex, x, y, z, yawDegrees? }` | `{}` | `x/y/z` 各 `-10..10` 米，`yawDegrees` `-360..360` |
| `formation.resetSlotOffset` | `{ slotIndex }` | `{}` | 重置该槽位偏移与朝向 |
| `formation.saveSlotOffset` | `{ slotIndex }` | `{}` | 保存该槽位偏移到当前曲目配置 |
| `formation.setSlotSource` | `{ slotIndex, sourceSlotIndex }` | `{}` | 团曲超出编制时选择复用的动作/表情来源槽位 |

**截屏 / 时钟 / 音效**

| method | params | result |
|---|---|---|
| `screenshot.capabilities` | `{}` | `{ available, runtimeReady, cameraAvailable, windowWidth, windowHeight, notice }` |
| `screenshot.capture` | `{}` | `{ dataUri, width, height }` |
| `capture.session` | `{ op, whole?, fps?, size?, format?, encoder?, audio?, audioCodec?, audioKbps? }` | `{ available, busy, owned, whole, phase, message, path, photoPath, elapsed, duration, canPlay, encoded, repeats }` |
| `clock.setRunMode` | `{ runMode }` | `ClockState`（`'auto' | 'realtime' | 'recording'` 或 `0 | 1`） |
| `clock.configure` | `{ auto?, source?, fpsNumerator?, fpsDenominator? }` | `ClockState`（`source`: `'audio' | 'engine_delta' | 'fixed_step' | 'external'`） |
| `audioEffect.set` | `{ presetId }` | `AudioEffectState` |

**骨骼微调 bone.***

| method | params | result |
|---|---|---|
| `bone.get` | `{}` | `BoneState { masterEnabled, overrides: BoneOverrideEntry[], notice }` |
| `bone.set` | `{ humanoidId, boneName, pitch, yaw, roll, spaceWorld, enabled, symmetrical }` | `{}` |
| `bone.reset` | `{ humanoidId, boneName, symmetrical }` | `{}` |
| `bone.resetAll` | `{}` | `{}` |
| `bone.setMaster` | `{ enabled }` | `{}` |
| `bone.reload` | `{}` | `{}` |
| `bone.saveToMotion` / `bone.saveToGlobal` | `{}` | `{}` |

- `BoneOverrideEntry { humanoidId, boneName, enabled, spaceWorld, eulerDeg:{x,y,z}, isDynamic }`。
- 每次变更推 `bone.changed`（BoneState）；保存成功/失败文案走 notice
  （“已成功写入当前曲目 bone_overrides.json”/“保存失败：无法写入当前曲目目录”等）。
- symmetrical=true 时 native 同时写镜像骨（GetSymmetricalHumanoidId 映射）。

**视线 gaze.***

| method | params | result |
|---|---|---|
| `gaze.get` | `{}` | `GazeState { settings, runtimeAvailable, vrifyQueryAvailable, vrifyLiveGazeActive, notice }` |
| `gaze.set` | `{ settings: GazeSettings }` | `{}` |

- `GazeSettings { mode(0 Auto/1 ForceOff/2 DesktopOn), desktopLookAtEnabled, eyeWeight, headWeight, bodyWeight }`
  权重 0..1；持久化到 control.json；变更推 `gaze.changed`。“循环切换”由前端 (mode+1)%3 后 set。

**场景节点 / 舞台替换**

| method | params | result |
|---|---|---|
| `stage.scan` | `{}` | `{ nodes: StageNode[] }` |
| `stage.toggleNode` | `{ index, active }` | `{}` |
| `stage.setLoadReplacement` | `{ key }` | `{ notice }` |

- `StageNode { index, name, displayName, parentIndex, depth, hasChildren, currentlyActive,
  isColliderLocked, isIdentifiedBackground, isLightingRoot, isLightingNode }`。
- toggleNode 后推 `stage.nodesChanged { nodes }`；碰撞锁定节点前端禁用勾选。
- setLoadReplacement 允许在 injectionAllowed=false 时调用（开发者模式）；key 为空=恢复原生。

**实验 / 遥测**

| method | params | result |
|---|---|---|
| `experiments.get` | `{}` | `ExperimentsState { settings, mouthFitStatus, eyeFitStatus, fittedFaceLabel, notice }` |
| `experiments.set` | `{ patch: Partial<ExperimentSettings> }` | `{}` |
| `telemetry.get` | `{}` | `TelemetrySnapshot { statusLine, player{...}, actor{...} }` |

- `ExperimentSettings { mikuMouthFit, mikuEyeFit, mikuFitAllowUnverified, waistSupport, beforeQuartz }`。
- mouthFitStatus/eyeFitStatus 为 native 计算好的显示文案（MikuFitStatusText；
  关闭→“已关闭”，Stopped→“尚未接管”）；变更推 `experiments.changed`。
- telemetry 为按钮触发快照；scrub 探针计数由前端本地统计。

**鞋底测量 sole.* / Pitch Demo solePitch.***

| method | params | result |
|---|---|---|
| `sole.get` | `{}` | `SoleState { settings, snapshot, generation, notice }` |
| `sole.set` | `{ settings }` | `{}` |
| `sole.save` / `sole.load` | `{}` | `{}` |
| `solePitch.get` | `{}` | `SolePitchState { settings, clipTime, feet[2], notice }` |
| `solePitch.set` | `{ settings }` | `{}` |

- SoleSettings/SoleSnapshot 形状见 protocol.ts（与 GkSoleMeasurement.hpp 对齐；
  points[2][3]，patches[2] 各 4 角；距离单位米）。
- generation=soleCalibrationGeneration；变化时前端把草稿 planeCalibrated/shoeCalibrated 复位。
- 前端在对应 tab 可见且测量开启时以 ~500ms 轮询 sole.get / solePitch.get；
  变更 also 推 `sole.changed` / `solePitch.changed`。
- solePitch.settings `{ enabled(=experimentalSolePitchCorrection), maxPitchDegrees(0..35 UI), useMeshEnvelope }`。

**布光与视频 studio.***

| method | params | result |
|---|---|---|
| `studio.get` | `{}` | `StudioState { settings, revision, lightingNotice, videoNotice }` |
| `studio.set` | `{ settings }` | `{}` |
| `studio.reset` | `{}` | `{}` |

- StudioSettings 与 GkStageStudioSettings.hpp 字段一致；native 用 studio::Validate
  校验（invalid_params），持久化并推 `studio.changed`。
- 视频路径必须本地绝对路径；enabled 且 path 空→invalid_params。浏览用 dialog.pickFile kind=5。
- injectionAllowed=false 时仍可编辑/保存预设（应用延后到有效摄影场景）。

**新增事件**：`library.coverReady`、`formation.changed`、`bone.changed`、`gaze.changed`、`stage.nodesChanged`、
`experiments.changed`、`sole.changed`、`solePitch.changed`、`studio.changed`、`clock.changed`、`audioEffect.changed`。

### 拍摄会话

`capture.session` 的 `op` 可选 `status`、`start`、`stop`、`photo`、`openMovie`、`openPhoto`。整曲使用 `start` 和 `whole: true`，手动使用 `whole: false`。照片直接写入 PNG。仅原生端持有票据，界面轮询只读状态，不负责心跳和停止计时。服务缺失时 `available=false`，其他任务占用时 `busy=true` 且 `owned=false`。时间单位为秒。

原生接口见 `include/GakuStageCapture.h`。游戏窗口仍走 `gakustage.capture/v1`。净画面录像和照片用 `clean: true`，要求 `gakustage.capture/v2`。离线录像用 `offline: true`，强制整曲和净画面，帧率为 60 或 120。此时 `audio: true` 使用已导入的音轨，音频路径和时长由原生端从曲目读取。实时录像的同一选项使用游戏进程混音。

状态中的 `canClean` 和 `canOffline` 表示服务能力，实际能否读到纹理由游戏线程检查。`hasAudio` 表示已找到导入音轨。`offline` 和 `clean` 表示当前任务类型。离线进度用已提交帧数除以输出帧率。准备音轨、采集、封装期间保持忙碌。

Motion 逐次查询服务，用 `command` 预约。游戏线程通过 `update` 确认起播。离线时从第 0 帧开始，每次只在 Stage 接受当前画面后推进一次。FrameIndex 与 Unity 帧必须连续。只有当前任务的票据能够停止录制，写入完成后才允许重新预约。

以上方法与事件已在 `src/web/GkBridgeTypes.hpp` 与 `src/web/GkBridgeDispatch.inl` 实现并纳入 `motion.hello.supportedMethods` / `supportedEvents`，前端据此自动启用对应控件。

## 11. 前端行为约定（native 可依赖）

- 前端不会在 `supportedMethods` 之外发请求；native allow-list 仍应独立校验。
- 播放中高频状态只走 `player.stateChanged` 事件，前端不轮询 `state.get`。
- 前端在 `bridge.closed` / sid 升级后进入断连页，不会继续发请求。
- 音量/表情/位置滑条：拖动中节流发送 set，commit 时发送最终值（音量另发 save）。
