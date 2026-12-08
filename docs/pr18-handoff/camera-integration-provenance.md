# PR #18 相机、音频、集成与来源调查

审查基线为 GakuMotion `dev` `9cec530`、PR `dc84c72`，GakuAudio 参考源码为 `124cbfa`。本报告核对源码与 Git 历史。候选的实际画面、复现场景和跨版本兼容仍待验收。[PR #18](https://github.com/crested-ezios/GakuMotion/pull/18) · [一期逐提交索引](commit-audit.md)

## Live 播放接管、相机与音频（31）

| 功能 | 来源提交 | 二阶段判断 |
| --- | --- | --- |
| Live 接管、会话和内容时间轴 | `428ec72` `bfad809` `e7e63e0` `f6acc38` `c8ba5e6` `13948cf` `44cd59d` `2482ccd` `de5fb35` `2fb8276` | 跳过。暂停原生播片、维持图输入以及将角色置于原生镜头前，需要整套下游接管会话。 |
| 接管入口的观察与诊断 | `ff030ee` `b2f3fcf` `34c553d` `61091b1` | 留下游。多人设备时钟与日志可参考其取样方法，须有上游自身的 MMD 或摄影问题才转为诊断任务。 |
| Live 16:9 取景与镜头恢复 | `634250e` `1779dee` `0b61f87` `7de1fba` `678a5ef` `d44bda0` `dca011e` | 保留最终版两项测试思路，覆盖同镜头恢复、跨镜头重新采样。PR `GkLiveAspectPreview.hpp:606` 明确要求 takeover，且还更新 Paraffin UI 与游戏自身投影，功能留在下游。dev 已有 `src/camera/GkCameraBridgeProjection.hpp` 的 StudioProjection 租约与 Capture/Handoff 恢复。上游出现具体摄影摄像机问题时，只在现有 Camera Authority 渲染入口复现和修复。 |
| VMD 镜头朝向和基准 | `3b98bfa` `f0f6f7b` | 已有或重叠。dev `2fcd096` 已有相机跟随站位角度开关，`7514313` 的 `CameraStageAnchor` 及 `92e379b` 的 0.080 根配准更贴合当前单人和编队工作流。可参考下游相机测试的相对朝向样例。 |
| 原生景深检测与接管策略 | `814731c` `e813097` | 留下游。前者自动改场景景深依赖 Live 所有权。后者仅保留读数方案，出现摄影棚景深异常时用现有诊断入口复现后再决定。 |
| 自由相机交接和游戏音频图 | `d6d146d` | 已有上游相机交接机制，音频图探查留在下游。dev 的 `CameraAuthority` 驱动 lease/epoch 申请、状态提交、释放确认和可用通知。遇到新交接问题只独立补现有路径的竞态回归，避免共享写入相机。 |
| 摄影棚停止状态的场景 BGM | `483e44d` `af28227` `75783e2` `e6b2808` | 有价值的可选下一批候选。保留临时静音原生 BGM 的交互，以及可分开评估的摄影偏好。跳过全总线静音、对 Load/Play 注入场景设置及新摄影音源路径。 |
| 录制和时钟设置 | `9259843` | 已有 `GakuMotionClock.h`、录制 lease 与 Web 的自动时钟。测试可对照 24/30/60 fps 以及录制完成后的时钟恢复，fork 的共享 transport 属整包集成。 |

**最强独立候选是摄影棚停止状态的 BGM 可选静音。** 当前 dev 的 `src/GkNativeAudio.hpp:122–147` 随非 Stopped 演出持有 BGM、Voice、SE 租约。摄影棚停下来排镜头或拍静态照片时，原生背景乐会按现有路径恢复。允许用户在受支持的摄影棚会话单独继续静音，复用同一 BGM 租约和现有配置/状态，初始默认维持原行为。现有 `src/plugin/GkPluginProtectedContext.inl` 捕获恢复应继续收回同一租约，离场后恢复借用前状态。保持 Voice/SE 现有语义。GakuAudio `include/GakuAudio.h` 是外部曲目、效果、媒体读写服务，原生 BGM 租约应留在 GakuMotion 现有边界。该候选无需灯光、Art-Net、QLC+、GakuStage 或接口增量。[摄影 BGM 入口](https://github.com/crested-ezios/GakuMotion/commit/483e44d) · [摄影会话偏好](https://github.com/crested-ezios/GakuMotion/commit/e6b2808)

从 `tests/test_refresh_core.cpp` 的 `TestNativeAudioSettingsPersistence` 和现有 BGM lease 测试扩展，验证关闭默认、开启后停止/暂停/预览、缺失原生类别、其他写者抢占、连续摄影场景、截图挂起和场景离开。实机应在同一段 MMD 的声轨设置下对比「摄影棚原生场景音乐」与「导入歌曲」是否独立，检查停止和退出时恢复。若有保存需求，先确定全局会话偏好的用户语义，再选择现有配置入口。

## 合并、运行时适配与测试恢复（46）

| 功能 | 来源提交 | 依赖与可复用性 |
| --- | --- | --- |
| Fork、上游和专项分支的同步及版本合并 | `9042cb2` `fc865ec` `fb92c6d` `e94b027` `2676a58` `09cc7e2` `741efe9` `b0da09a` `36f6725` `a61daad` `340581c` `a7b5777` `fe4b484` `1eac38c` `359ec9b` `ed56dbb` `c19fed4` `cb99240` `483a4d0` `7d63ca1` `4715a9f` `d8af939` `60076f7` `497eff6` `118d34d` | 用于追溯功能来源、两边合并先后和回归起点。Fork Web UI、灯光及各原生引擎实验是这些合并的前提，保留在原历史。 |
| 快照、Control v0/v1、Diagnostics 与 AutoTools | `2463c8c` `8444074` `68c1869` `46670a1` | 用 fork 共享演员和编队实现重新提供上游能力。dev `773883c` 已提供 Control/Diagnostics v1。保留容量、票据、过期 session 与编队状态的测试思路。PR 版 `ExperimentState` 支持旧 52 字节和新 76 字节，若未来挑选脚贴地协议再独立跑双版本互操作。 |
| 录制/截图/音频、SDK、摄影棚和 NativeAOT 恢复 | `8bdbf94` `824d0bf` `da4976f` `4314b4e` | 录制和截图测试可对照现有服务，公共头仍以其 owning repo 与同步脚本为准。摄影棚灯光租约部分归 GakuLTM。嘴形身份探针和导入轨道测试可作为对照，不能用集成分支的 NativeAOT 实现替换 dev 的重烘焙和已验收能力。 |
| 模块拆分与集成清理 | `93747b5` `16f2b68` `86a245c` | 第一项把 fork 合并版的大回调拆成原生模块，第二项移除 38 个已在 fork 停用的上游拆分模块。上游已按现有服务边界拆分。可参考 Frame/Actor tick 的测试边界，现阶段没有需要先迁移的重构。 |
| 可独立复用的交互稳定性 | `2fd858a` | 重新归入播放条交互，提取等待 seek 确认的读数保持。测试延迟及乱序快照、连续拖动、失败恢复。保留上游当前的 heading 字段和编队组件。 |
| 默认值、配置和 UI 恢复 | `c7904c0` `f0e0c94` `314e0a0` | 修 fork 整包接线带来的默认值与 ImGui 上下文差异。dev 已有 native SE 持久化和回归测试。对现有入口更有价值的是保留实验默认值的回归场景。 |
| 离线夹具、编译和字节布局 | `989ec5e` `e623586` `1acf26e` `f5a0ef3` `27463fa` `dc84c72` | SDK 路径字面量、离线日志、时间与字节布局、编辑保护可转写成独立夹具。KineTexture include 是 fork 的灯光测试带来的依赖，dev 当前的 stage-load 编译参数和测试不依赖该 include。PR 仍有独立的 actor visibility 替身失配。按现有上游守护和语义保留回归用例，避免迁移为满足 fork yaw 更新而改写的断言。 |

最适合复用的测试资产为异步拖动、actor token 失效后请求隔离，以及按帧输入的相机恢复夹具。上游已有 `tests/test_web_panel_bridge.cpp`、`tests/test_camera_core.hpp` 和 `tests/e2e_refactor/multi_actor`，可以直接在现有用例上补足缺口。离线日志替身 `tests/test_log_stub.hpp` 明确标为 GPL-3.0-only，可以在现有上游测试环境重新实现所需的替身。[集成拆分](https://github.com/crested-ezios/GakuMotion/commit/93747b5) · [上游模块移除](https://github.com/crested-ezios/GakuMotion/commit/16f2b68) · [测试日志替身来源](https://github.com/crested-ezios/GakuMotion/commit/989ec5e)

## 已有与重叠（29）

| 处理 | 提交 | 理由 |
| --- | --- | --- |
| 已有相同 Git 对象，跳过 | `96ae536` `312d95a` `6cd8900` `889e452` `773883c` `38c18bd` `ff6ddc6` `a92e87f` `66ecb2f` `728b5bf` | 已在 dev 祖先历史。 |
| 已有同类实现，保留上游 | `6366c95` `e7f89fc` `a7a80a0` `f8aa1ad` `9e3fe8d` `398119c` `c3de592` `d0c6e08` `7aba0af` `3d33cbe` `55f421d` `0a8f54d` `5145763` `324908a` `2050d32` | 口型、首帧、眨眼、相机尺度、四元数、烘焙 D 腿、音效开关、演员标签、元数据复用、姿态及演员释放、Camera Authority、市场清单分别已有相应实现或来源。首帧按钮后的播放问题另在新交互分支处理。 |
| 保留上游读文件鲁棒性 | `d135ce2` | dev 已有允许原子替换的共享标志，并提供共享冲突重试和 64 MiB 上限。fork 的排除原位写入规则只有出现上游可复现的并发读写问题才另评估。 |
| 换位覆盖上游用例 | `85e8b1d` `7d011f9` | dev 的 `GkEnsembleCore.inl` 按角色身份交换，站位、角度和来源继续绑定槽位。现有合成测试已经验证原生后端和相机锚点。剩余价值仅是补上换位时角色离场、动作加载失败时的回滚用例，须先检查现有覆盖。 |
| 已复现并离线验证的导入稳定性 | `e9d2af1` | 普通同名导入已有 C++ Web Bridge 与 Vitest 用例。导入处理中另一首合成曲目先被枚举时，原 dev 将回执、选中曲目和封面归给外部曲目，6 个归属断言失败。分支 `fix/pr18-import-commit-attribution` 的 `15db937` 使用 NativeAOT 已有的实际提交目录。Web Bridge 479/479、EditTrackTests 45/45，Runtime 构建通过。既有 Web Bridge `importedKey` 协议兼容。 |

[同名导入修复](https://github.com/crested-ezios/GakuMotion/commit/e9d2af1) · [编队换位来源](https://github.com/crested-ezios/GakuMotion/commit/7d011f9) · [原子替换来源](https://github.com/crested-ezios/GakuMotion/commit/d135ce2)

## Fork 发布、研究资产与署名（20）

| 保留类型 | 来源提交 | 处理 |
| --- | --- | --- |
| 版本号、打包和分支发布 | `f420127` `48142bf` `dba46aa` `bea7342` `3bfe491` `9e6f812` `ed86b99` | Fork 独有，保留其历史版本和标签作为查找已有视觉记录的索引。 |
| README、演示、范围、署名 | `6bed5f1` `ab0859b` `fde0994` `8e4deff` `63ec9ff` `796eec4` `c56534e` `a27b5ec` `ac7cf7a` `2a12b55` | Fork 的产品说明、Bilibili 演示、舞台来源与分支发布范围保留在原文。被吸收功能在上游 commit 正文保留来源 SHA 和 PR #18，记录实际作者并保留适用版权声明。 |
| 通用技术和测试资产 | `5ba5588` `a1275c4` `9b6fa32` | D 腿说明可核对上游 PR #10 当前导入语义。保留「同帧采集管理器字段与求解器实际输入」「先核验探针及 DLL 导出」的诊断方法。风力下限与阶段顺序按游戏版本记为逆向观察。4.3.49-web 针对两场各自条件的实机结论只作为原场景证据，适用条件与新的合成替代输入单独记录。 |

[烘焙腿说明](https://github.com/crested-ezios/GakuMotion/commit/5ba5588) · [Swing 复测记录](https://github.com/crested-ezios/GakuMotion/commit/a1275c4) · [原有贡献署名](https://github.com/crested-ezios/GakuMotion/commit/fde0994)

顶层 LICENSE 标为 MIT。PR 新增的 `tests/test_log_stub.hpp` 和 dev 已有的 `src/GkLog.hpp` 各自标为 GPL-3.0-only，保留单文件授权判断，避免从新增替身直接移植代码。GakuBurstBridge 内随附的 MinHook 及 HDE32/HDE64 BSD-2-Clause 文本与版权头应留在现有桥接仓库。涉及 KineTexture 的 Apache-2.0 LICENSE/NOTICE 与 NumPy 数学改写的 BSD-3-Clause 归属应随各自来源保留。Meni 挂点时序、动作、截图与游戏资源用合成替代数据验证，原资产保留原用途。[顶层第三方说明](https://github.com/crested-ezios/GakuMotion/blob/dc84c72ac4f3c2d8771697670f8f115ad6493c55/THIRD_PARTY_NOTICES.md) · [桥接库第三方说明](https://github.com/crested-ezios/GakuMotion/blob/dc84c72ac4f3c2d8771697670f8f115ad6493c55/tools/GakuBurstBridge/THIRD_PARTY_NOTICES.md)
