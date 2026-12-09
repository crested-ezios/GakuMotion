# PR #18 原生模拟与诊断评测

审查基线为 2026-12-09 的上游 `dev` `9cec530`，候选为 PR #18 的 `dc84c72`。先做可独立运行的求解器及读回评测，再决定接入 Motion 的位置。每个专项均保留现有默认值。Live 播放接管和对应图重写留在下游。摄影试验使用当前受控场景及角色生命周期。 [PR #18](https://github.com/crested-ezios/GakuMotion/pull/18) · [逐提交分类](commit-audit.md)

## 60 个提交的处理

序号沿用逐提交审计。部分功能横跨多个提交，表格按可独立评测的主要用途归组。

| 专项 | 数量与序号 | 最小候选及依赖 |
| --- | --- | --- |
| 足底接触与根高 | 3（269–271） | `90f0d05` 为解析接触与双骨求解，可从数学层与原夹具开始。逐帧轮廓、根高、水平锚定分别做消融。评测分支 `feat/pr18-foot-grounding-eval`。 |
| 原生表情 | 1（261） | `ffac6ac` 把 Motion 表情输出交给原生限制、骨骼及蒙皮流程。先读回固定脸组件、权重和原生处理次序。仅在经核验的 Campus 角色、模型可用且 Hook 租约成功时验证写入。评测分支 `feat/pr18-native-facial-eval`。 |
| 原生 Quartz 和腰部支撑 | 2（263、295） | `3c2d507` 中的 BeforeQuartz 作业配对和原生腰部 Calc 各自比较。先把原结果作为旁路参照，保留现有几何腰部修正。使用独立 GakuBurstBridge 的能力和布局检查。评测分支 `feat/pr18-native-quartz-eval`。 |
| 前臂与袖口 | 14（1、2、4–6、8、64、66、68、70、72、75、76、78） | 已有 ForeArm_H 连续性、袖量配方、手腕和网格回执。下游可比较的增量是手腕扭转重新分配及演员独立校准。早期 Live 采集和临时网格探针作为方法证据。评测分支 `feat/pr18-forearm-sleeve-eval`。 |
| 摄影 Swing 姿态与退出恢复 | 11（117、129–131、148、168、169、172、173、176、177） | 先复现暂停发尾/衣摆漂移，加一次限量的输入与输出读回。当前摄影已有环境力过滤。若确认是渲染阶段，才验证一项短窗口渲染姿态或暂停策略。拆去 `df411e2` 的道具定位与 `b2d3e8d` 的镜头跟踪。评测分支 `feat/pr18-photography-swing-eval`。 |
| 有界诊断与回放方法 | 11（118、119、121、123、124、126–128、133、134、136） | 优先复用现有 physics、aux、burst 诊断。若读回不足，新增针对一名演员、一条骨链、有限帧的观测。读取型检查点和合成夹具可单独复用，排程或导出能力由现有模块承接。 |
| Live 播放接管与图调整 | 17（3、7、9–14、22、24、94、114、120、122、139、141、144） | 保留历史证据。包括原图解绑、重复作业隔离、暂停/追帧、头颈预滤和 Live 环境力过滤。Live 侧视觉结果只对原复现场次成立。 |
| GakuBurstBridge 源码内嵌 | 1（95） | 使用独立 GakuBurstBridge 仓库。可选诊断导出和逐游戏构建的档案应在提供方讨论，保留 MinHook、桥接源码和测试的许可证与来源。 |

[解析求解器](https://github.com/crested-ezios/GakuMotion/commit/90f0d05) · [原生表情](https://github.com/crested-ezios/GakuMotion/commit/ffac6ac) · [原生 Quartz](https://github.com/crested-ezios/GakuMotion/commit/3c2d507) · [GakuBurstBridge 内嵌](https://github.com/crested-ezios/GakuMotion/commit/25ec92e)

## 可复用评测集

| 组别 | 离线与冻结基准 | 实机场景、读数与失败类型 |
| --- | --- | --- |
| 足底接触 | 当前 `tests/test_sole_contact.hpp`、`tests/test_sole_ik.hpp`、`tests/test_ozz_two_bone.cpp`，候选 `test_foot_grounding.hpp`。同一份合成骨链夹具应覆盖双侧腿长不等、有中间 Pelvis、平脚/前掌/脚跟、全伸、跳跃、作者滑步和缺标定。已有 388 个冻结源状态包含屋顶校服 FMW、海边红鞋 Whiplash、屋顶 Boom，并有法向、过程标签和对照。 | 先复用已标定屋顶同鞋的 Like JENNIE 正常接触及 FMW 短穿地，然后以 Whiplash 滑步、Boom 双脚滑步和未标定鞋/地板作反例。记录最终鞋网格最低距离、穿地时长、支撑脚水平漂移、膝角/位置峰值、根高与原镜头偏移、无效链回退及运行时求解耗时。保留起跳、脚滚动和编舞滑步。 |
| 原生表情 | `tests/test_face_ownership.hpp`、`interop/MikuRawSourceTests`、`tests/miku_fit_runner.cpp`。检查原生手写通道优先、正常眨眼、表情族归属、强度边界、身体/表情/相机的独立时钟、缺脸或替换时回退。 | 保留普通偶像作为参考，另用麟羽的 Roki、一组导入口型对照和 JUMP 原曲作已知正负对照。使用 75% 与 100% 嘴部强度、同侧脸身份和同表指纹，记录有效参与通道、边界插值、闭嘴及原有齿音。切换槽位与退回原生后无残权重，跳转无额外 blink advance。 |
| Swing 与 Quartz | Core 的摄影编队、腰部支撑和暂停六槽清理夹具，加 GakuBurstBridge 的 ABI、Quartz、场景力及多上下文测试。复用分阶段限时 trace 的观测方法。按实际加载的插件和当前 MCP 工具重新确认格式。 | 三人舞蹈训练室复用 Beyond the way 的暂停点约 68.178 s 及 64–71 s 窗。按角色观察 job/pose 注入配对、桥接丢弃、17 项环境力、碰撞是否保留、头/髋与衣发锚点角度、恢复验证和 CPU p95/p99。Quartz 必须取得同角色、同模型绑定、同代际的 BeforeQuartz 与 Swing 应答。使用原生输出与上游辅助骨/腰部模型的角度和位移对比，测试不受支持时的回退。 |
| 前臂与袖口 | `tests/test_forearm_aux_getcha.hpp`、`tools/forearm_capture_receipt`。研究目录已有 29 次冻结姿态和 13 次 C++ 回放。冻结夹具内含衣装的局部取样，留在本机。 | Getcha! 深屈区和 ForeArm_H 半转帧、Whiplash 零帧及回跳；近期袖肘工作也可作为持出对照。先同一服装、同袖部和同视角，查半转角峰、主腕姿、袖面深度差、面积退化/相交及 BakeMesh 回执身份。再检查另一件适用服装和一个无配方场景，保留主动作手势。 |

### 历史样本与可公开的复现入口

- **足底接触。** 历史 388 状态来自固定源姿态、鞋与地面认证及配对采样。旧实机记录包含同机位比较与恢复。云端从 `tests/test_sole_contact.hpp`、`tests/test_sole_ik.hpp`、`tests/test_ozz_two_bone.cpp` 重建合成用例，保留接触分类、鞋底形状、根高和已编舞滑步四个维度。既有上游入口及开关见 [sole IK 接入](https://github.com/crested-ezios/GakuMotion/commit/78e8435) 和 [脚底净空](https://github.com/crested-ezios/GakuMotion/commit/6f21f9e)。
- **原生表情。** 旧验证覆盖原口型和源补齐，进出过渡与排序仍待同源时刻正速对比。云端从演员口型身份契约、现有 VMD morph 和公开测试起步。 [KRNH 支持](https://github.com/crested-ezios/GakuMotion/commit/07bb28b) · [VMD 源表情契约](../VMD_SOURCE_MORPH.md)
- **摄影 Swing。** 上游摄影注入已经请求 `GBB_FRAME_NO_SCENE_FORCES`。历史三人场景确认过滤有效，但暂停时 2 号位长发仍移动。下游 4.3.49-web 有两场 Live 使用 SOS 的目检记录，摄影暂停仍需单独验证。 [fork 复现记录](https://github.com/crested-ezios/GakuMotion/blob/dc84c72ac4f3c2d8771697670f8f115ad6493c55/docs/KNOWN_ISSUES.md)
- **袖口与手腕。** 历史冻结姿态与 C++ 回放源于单帧同姿态、同角色网格和分阶段采样。云端使用仓库的相同回执门禁和合成网格复现角度、体积及相交指标。 [ForeArm_H 连续性](https://github.com/crested-ezios/GakuMotion/commit/84ed825) · [袖量试验](https://github.com/crested-ezios/GakuMotion/commit/19a45b5)
- 历史游戏日志、截图、网格、动作资产及冻结数据保留在原验证环境。上面的采样条件及公开入口足以启动替代夹具，各组 Windows 构建与本地实机要求详见[验证与复现](verification.md)。

## 同场景对照方法

1. **先建立共同输入。** 每项加入问题样本、正常样本和预留的演员/鞋/服装样本。记录候选与基线 SHA、实际加载 DLL 哈希、游戏构建、场地和角色身份、服装/脸/鞋/地板绑定、曲库 key、各轨 FPS/偏移、镜头/FOV、实际时钟和物理后端。每组先用 `dev` 跑 A/A，测重复采样与测量噪声，再在同样的输入上对比 B。鞋底测试先锁定当前 `0.080` 配准和根高，同时对照原姿、当前 Ozz、候选解析法及单独启用静态根高。两种逐帧求解每组只启用其一。
2. **覆盖写入顺序和生命周期。** 每项走首帧、1× 连续播放、暂停固定源时间、向前/回跳、暂停继续、曲目切换和离开场景。多演员项加换位与移除演员。对帧记录使用同一源时间并核对 player evaluation、actor token/epoch、运动代际、相机采样和原生回调次序。比较播放、暂停及跳转重复结果。验收时保留各个失败分支的计数及实际处理路径。
3. **离线通过后用现有自动化。** 由 GakuAutoTools MCP 的 `gaku_status` 先确认运行状态、`protectedContext`、演员及录制条件，用现有 Home/舞蹈室流程和 `gaku_wait_for`。播放用 `gaku_motion_load`、`gaku_motion_transport`，诊断优先 `gaku_diag_physics`、`gaku_diag_burst`、`gaku_diag_aux`，脸部用 `gaku_diag_face(only_active=true)`。当前 dev 脚底的 opt-in 入口是开发者构建的 Web `experiments.set`（`soleIkEnabled`、`soleIkHorizontal`、`soleIkVertical`），先核对部署的发现结果并走现有支持入口。旧研究的 `command.sole_ik` 不能直接套用。
4. **定量定位，正速核验。** 先用 `gaku_capture_diff` 定位暂停时变化的 ROI，再保存 3D 帧图或通过已核实的 Present 路径采集同机位连续画面。同源时间配对，保留原速和接触/转折前后的上下文。向用户交付同步左右对照及简短结论，数值原始记录留作证据。每组对比视觉目标、现有正常行为、退出状态和帧耗时。CPU 对照关掉高频跟踪，限量跟踪组单列开销、缓冲上限及丢弃。
5. **先试只读路径。** 原生表情与 Quartz 的反射方法、布局和模型绑定按实际构建校验。IL2CPP 组件名或 hook 已安装，均不足以证明运行期支配权。表情观测需要来源语义、原生限值与画面匹配。暂停时桥接计数变动同样不足以证明衣发更新正确。识别或恢复失败时，用当前上游流程继续播放，记录样本缺失。临时诊断由试验构建开启，现场完成后用工作区规定的哈希方式复核恢复。 [MCP 工具文档](../MCP_TOOLS.md)

## 首个专项的接入边界

- 脚底 PR 的 `Settings.enabled` 默认 true，缺配置走该默认。另有 `8723a8e` 改动静态 `groundLift`，关闭逐帧 IK 后仍生效。候选可以先用离线 fixture 调用原算法，统一到同一采样与世界根，再把高度策略、接触分类和腿骨求解逐项切换。推迟公共 API、整套配置和编辑器 UI。PR 把 Control v1 的 `ExperimentState` 从 52 扩至 76 字节并显式接受旧大小。本专项没有新增该契约的必要。 [默认设置](https://github.com/crested-ezios/GakuMotion/blob/dc84c72ac4f3c2d8771697670f8f115ad6493c55/src/GkFootGrounding.hpp) · [根高变更](https://github.com/crested-ezios/GakuMotion/commit/8723a8e)
- 第一组固定同一髋、膝、踝、膝平面、足姿及指定踝目标，比较 Ozz 与解析双骨，经同一 FK 回算踝残差和骨长。第二组才给同一段源时刻、根、地面、鞋底点及脚姿，让两者各自检测支撑，统一读独立的测量坐标。这样可区分是接触分类、目标形状，还是纯解算造成差异。两种算法可在独立程序读同一输入，避免把不同快照的同名类型编进一个翻译单元。
- 表情候选以当前源 VMD morph、牙齿覆盖、嘴型表及眼眉权重为参考。最小试验先对一个已知 actor 的原生结果作只读核验，再验证一个有条件的权重提交路径。把渲染时 bind-vertex 刷新与原生权重限幅分成两个问题。
- 摄影 Swing 以已知漂移场景的阶段读回为起点。渲染阶段稳定策略必须在已有 hook 租约内退出，也要检查静止截图与正常播放。Quartz 则先比较辅助骨、腰部原生函数的结果和配对应答，保持为独立实验。两个专项无需 PR 的原生 Live 图、外部舞台、原生灯具或 Art-Net。提供方如缺新桥接能力，在 GakuBurstBridge 审查可选诊断接口与测试，消费者用能力缺失时的现行路径。

## 本轮独立运行的离线基线

| 运行 | 结果 |
| --- | --- |
| GakuMotion dev `9cec530`，`tests/run_release_tests.ps1 -OutputRoot …` | 合成 Core 3088 通过、0 失败。独立 AutoTools 419 通过、舞台 88 通过。Ozz 双骨及 ImGui 语法通过。系统权限不足跳过符号链接夹具。 |
| dev 的 MikuRawSourceTests（托管构建） | 93 通过，覆盖 VMD 原口型、眼眉原始键及已声称原生结果的覆盖约束。 |
| dev 的腕部探针回执 `python -B -m unittest discover -s tools/forearm_capture_receipt -p 'test_*.py'` | 34 通过，覆盖同源帧、演员/服装绑定、网格拓扑和相机有效性。 |
| 独立 GakuBurstBridge dev `2c06b78`，`build.ps1 -RunTests -OutputDirectory …` | C ABI、Core 通过，Quartz 379、袖部读回 25、多上下文 79 通过。MinHook 编译报告既有类型转换及初始化警告。 |
| PR `dc84c72` 原 `test_foot_grounding.hpp` | 由归档头文件及同 SHA KineTexture 独立编译，26 通过、0 失败。两组虚拟腿长中的穿地约 −20.619／−19.896 mm 校正为 +0.100 mm，稳定支撑足跟和前掌均 +0.100 mm，腾空无写入。这是原测试给定的合成条件。 |

第二阶段已完成纯求解、动态接触与静态根高的同输入合成对照。动态结果支持保留上游的编舞滑步，静态结果暴露缺失几何时的净空回退差。实机鞋底和镜头配准 A/B 待验，现有默认维持。 [合成夹具、结果与重跑](simulation-fixtures/README.md) · [候选决策](ledger.md#6-原生模拟表情脚贴地与诊断)
