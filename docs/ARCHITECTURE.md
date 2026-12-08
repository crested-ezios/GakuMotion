# GakuMotion 架构

GakuMotion 把动作导入和游戏内回放分成两层：C# NativeAOT 负责将 VMD 转成可直接采样的数据，C++ 插件负责播放时钟、角色绑定、姿态写入和恢复。GakuLoader 提供插件生命周期与宿主服务。

## 数据流

```mermaid
flowchart LR
    Source[身体与表情 VMD / 镜头 / WAV] --> Import[C# NativeAOT 导入器]
    Import --> Library[动作目录与元数据]
    Library --> Player[C++ 播放器与时钟]
    Player --> Runtime[身体 / 表情 / 镜头 / 音频]
    Host[GakuLoader 宿主] --> Player
    Guard[页面准入与手动拍照保护] --> Runtime
```

导入生成 `motion.gkclip`，镜头可独立存放为 `camera.gkcamera`；音频和 `info.json` 随曲目保存。格式契约见 [动作与镜头格式](formats/ACTION_FORMATS.md)。Python 工具保留为离线研究、参考与验证入口，产品导入不启动 Python。

## 模块与职责

| 位置 | 职责 |
| --- | --- |
| [`src/GakuMotionPlugin.cpp`](../src/GakuMotionPlugin.cpp) | `GakuPlugin_Query` 入口、宿主接线、IL2CPP 方法解析与运行时回调 |
| [`src/GakuMotion.hpp`](../src/GakuMotion.hpp) | Core 状态、GUI 命令队列、动作库与播放协调 |
| [`src/GkMotionPlayer.hpp`](../src/GkMotionPlayer.hpp) | 播放、暂停、预览、跳转和时钟推进 |
| [`src/GkIdolController.hpp`](../src/GkIdolController.hpp) | 角色绑定、主骨与辅助骨写入、原状态恢复 |
| [`src/GkMotionData.hpp`](../src/GkMotionData.hpp) | 二进制读取、资源预算和动作采样适配 |
| [`src/GkCsharpImport.hpp`](../src/GkCsharpImport.hpp) | NativeAOT DLL 加载、ABI 检查、工作线程与导入进度 |
| [`interop/GakuMotion.VmdImporter.Native/`](../interop/GakuMotion.VmdImporter.Native/) | 产品导入事务、身体与表情轨道、眼动、时基、镜头和曲目编辑 |
| [`candidate/csharp/`](../candidate/csharp/) | 冻结源求值器生产源码 |
| [`deps/KineTexture/`](../deps/KineTexture/) | 通用动作计算、采样、变换与重定向核心 |
| [`frontend/`](../frontend/) | WebView2 React 前端界面（`src/motion/`）、Mock 预览、单测与离线构建产物 `GakuMotion.UI/` |
| [`src/GkWebPanelBridge.hpp`](../src/GkWebPanelBridge.hpp) | `gakumotion.web-panel/v1` Native Bridge 协议实现 |
| [`src/GkControlV1Core.inl`](../src/GkControlV1Core.inl) & [`include/GakuMotionControlV1.h`](../include/GakuMotionControlV1.h) | `gakumotion.control/v1` 进程内 POD 控制契约与主线程执行核心 |
| [`src/plugin/GkAutoToolsAdapter.hpp`](../src/plugin/GkAutoToolsAdapter.hpp) & [`include/GakuMotionDiagnostics.h`](../include/GakuMotionDiagnostics.h) | `gakuautotools.registry/v1` 零核心依赖适配器（暴露 16 个 MCP 自动化工具与诊断接口） |
| [`src/gui/`](../src/gui/) | Legacy ImGui 回退界面（默认构建关闭，需 `-LegacyImGui` 显式启用） |

## 导入边界

导入器接收 UTF-8 JSON 请求，返回结构化结果。身体与独立镜头导入共用互斥门，同一时间只执行一个任务；C++ 侧在工作线程中调用，界面轮询进度日志。

新曲目与轨道编辑先在暂存区生成和校验产物，再发布到目标目录。编辑流程会检查原文件身份，避免覆盖同时发生的修改。已有曲目可编辑音频、表情与镜头；带匹配 SHA-256 绑定的 `target_leg_geometry.json` 仍不受原生目标几何烘焙支持，导入器会报告 `unsupported_target_geometry`。

身体求值、表情映射和镜头烘焙是不同步骤。当前产品层使用冻结求值器，但另有禁用腿 IK 的 FK 修正和时基处理。

## 回放与资源所有权

Core 在宿主 LateUpdate 中消费声明式配置和排队的用户操作。ImGui 提交命令，由运行时统一执行。角色回调共享状态锁，镜头选择稳定的目标角色，避免多个角色竞争同一台相机。

`.gkclip` 主姿态使用目标骨架父链上的局部旋转；录制格式使用 actor 相对世界姿态。眼动、辅助骨、根高度、角色表情适配和可选修正各有独立处理。

音频由 Windows MCI 或 `GakuAudio` 播放，播放器读取音频状态和毫秒位置协调动作。镜头通过独立控制器接管并恢复；新配置优先请求实验性原生物理，伴生组件缺失或不可用时回退到内建物理；保存过的后端配置沿用其选择。跨插件相机共存的实现和已知范围见 [使用指南](USAGE.md)。

`control.json` 的 `secondary_physics.native_quartz_helpers` 默认为 `false`。设为 `true` 并选择 `native` 物理后端时，运行时使用 GakuBurstBridge 的 `BeforeQuartz` 配对模式。确认配对、角色、绑骨、世代及上一帧的完整输入后，带活动 Quartz 驱动组件的臂部及腰部辅助骨由游戏接管。首次采样、定位跳转、拖动、录制模式或原生输入不可用时，帧内回退仍然生效。启用该选项后，帧内腰部回退也会优先调用游戏的 `ActorAnimationQuartzDriverWaistBone.Calc`，使用角色原有的参照骨和权重。类型或绑定验证失败时沿用几何回退。

DMM 2026-11-08 dump 的 `CampusActorAnimationBuilder.Build` 和 `CampusActorAnimationJob.ProcessAnimation` 显示角色图先执行 IK、注视限制、关节限制和约束，再执行 Quartz 和 Swing。插件在宿主 LateUpdate 发布骨骼输入，供下一次角色图求值。`BeforeQuartz` 能接管 Quartz 和 Swing 的输入。更早的 IK 和限制仍由游戏对原有输入求值。游戏内须核对快速动作时辅助骨与主骨之间一帧的采样差，以及依赖人形肌肉的驱动结果。

## 页面与手动拍照保护

[`GkInjectionPolicy.hpp`](../src/GkInjectionPolicy.hpp)、[`GkPageObservation.hpp`](../src/GkPageObservation.hpp) 与 [`GkSceneOwnerRuntime.hpp`](../src/GkSceneOwnerRuntime.hpp) 将页面状态、活动场景和角色所有者纳入准入判断。进入不支持的页面或场景所有者变化时，需要停止注入并释放对应资源。

[`GkCaptureGuard.hpp`](../src/GkCaptureGuard.hpp) 实现当前最小手动拍照保护。GM 未接管时，手动请求直接调用原始实现，包括原有异步等待；GM 接管期间，拦截已识别的 Photography 手动 Click、按住快门入口和直接手动异步任务。松开按键仍交给原始处理。接管状态由播放（含暂停与预览）、镜头所有权或启用的舞台应用决定。

自动与公共捕获入口不安装保护 Hook；当前流程不进入旧的自动释放、恢复或异步 lease。规则与使用边界见 [打开控制面板](USAGE.md#1-打开控制面板)。用户操作和故障排查分别见 [使用指南](USAGE.md) 与 [故障排查](TROUBLESHOOTING.md)。

## 深入开发

- 构建命令、依赖前提和离线测试见 [构建与验证](../BUILD_NOTES.md)。
- 进程内控制契约与 MCP 自动化工具见 [Control API v1](CONTROL_API_V1.md) 与 [MCP 工具手册](MCP_TOOLS.md)。
- 格式维护见 [动作与镜头格式](formats/ACTION_FORMATS.md) 与 [原生表情尾部](formats/NATIVE_FACIAL_TAIL.md)。
- Agent 工作规则见 [根指引](../AGENTS.md)；具体仓库中的历史记录保留原版本范围。
