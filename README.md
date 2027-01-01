<div align="center">
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/branding/gakumotion-wordmark-dark.svg">
  <img alt="GakuMotion" src="assets/branding/gakumotion-wordmark-light.svg" width="480">
</picture>
<p>A Native Performance Extension for Gakumas</p>
</div>

<p align="center"><b>简体中文</b> | <a href="README.en.md">English</a> | <a href="README.ja.md">日本語</a></p>

GakuMotion 是运行在 GakuLoader 插件宿主之上的游戏原生演出扩展。

它利用《学园偶像大师》原生角色、服装、材质、动画与渲染环境，为玩家提供外部动作回放、面部表现、摄像机运镜及舞台控制能力。

[安装指南](docs/INSTALLATION.md) · [使用指南](docs/USAGE.md) · [常见问题排查](docs/TROUBLESHOOTING.md) · [源码构建](BUILD_NOTES.md) · [全部文档索引](docs/README.md)

## 支持范围

当前支持：

| 内容 | 说明 |
| --- | --- |
| **Motion** | MMD/VMD 舞蹈动作导入与回放 |
| **Facial** | 面部表情、眼动及相关表现 |
| **Camera** | VMD 原生运镜、角色跟随运镜及单人摄影棚自动对焦（`摄影棚焦点`） |
| **Audio** | 同步播放多格式本地音频（`.wav`、`.mp3`、`.flac`、`.ogg`、`.oga`、`.m4a` 等） |
| **Stage** | 部分场景，以及自定义舞台环境与场景表现 |

当前 Beta 为 **0.3.0-beta.3**。常规摄影和动作播放可以单独使用 Motion。需要录制或导出时，请另装 [GakuStage 2.2.0](https://github.com/54yq/GakuStage/releases) 或支持相应拍摄接口的版本。

- **摄影补位**　在「动作分轨」为新人物选轨，已有角色保留动作与站位。人物 XYZ 偏移范围扩展到 ±256 米。
- **播放和镜头**　「播放一次」会停在末帧，按 F9 可重播。开启「屏蔽滤镜」可隐藏镜头前的彩色遮罩、漏光和光斑。摄影使用可用的滤镜接口，Live 需要先接管动作。跟随角色朝向的开关在「镜头位置与旋转偏移」中。
- **拍摄**　选择「游戏内录 → 离线导出」，可录整曲或自定义区间。区间导出先从曲首预演到入点，只写入选中片段。详见[拍摄操作](docs/USAGE.md)。

长期目标是提供可编排的原生演出能力，让独立创作工具能够通过受控接口调用游戏内的角色、动作、镜头与场景。

**让偶像以游戏原本的方式，呈现更多可能。**

## 准备工作与依赖

### 前置要求
- 操作系统：Windows 10 / 11 64 位（x64）
- 运行环境：Microsoft Edge WebView2 Evergreen Runtime（默认用于 GakuLoader 插件内容区的 React WebView2 面板 `GakuMotion.UI/`；旧版 ImGui 仅作为需 `-LegacyImGui` 显式编译的兼容回退路径）
- 宿主程序：[GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader)（游戏根目录下的 `version.dll` 与 `WebView2Loader.dll`）
- 核心文件：配套版本的 `GakuMotion.dll`、`GakuMotion.VmdImporter.Native.dll` 与插件前端资产目录 `GakuMotion.UI/`

### 文件放置路径

退出游戏后，将相关文件放置在游戏根目录下对应的文件夹中：

```text
<游戏根目录>/
├── gakumas.exe
├── version.dll                                  # GakuLoader 宿主
├── WebView2Loader.dll                           # GakuLoader 伴生 WebView2 SDK loader
└── GakuLoader/
    ├── plugins/
    │   ├── GakuMotion.dll                       # 动作播放插件
    │   ├── GakuMotion.VmdImporter.Native.dll     # VMD 原生导入器
    │   ├── GakuMotion.UI/                       # GakuMotion React 前端离线构建产物
    │   │   ├── index.html
    │   │   └── assets/
    │   └── GakuBurstBridge.dll                  # 可选物理伴生库
    ├── Configs/gakumotion/                      # Motion 配置
    ├── Logs/
    │   ├── gakuloader.log                       # 宿主日志
    │   └── gakumotion/                          # 导入和诊断日志
    └── PluginData/gakumotion/
        ├── playlist.json                        # 播放列表
        └── motions/MyDance/                     # 每支曲目使用独立子目录
            ├── motion.gkclip                    # 导入后的身体动作
            ├── camera.gkcamera                  # 运镜，可选
            └── song.wav                         # 音频文件，可选（.wav/.mp3/.flac/.ogg/.oga/.m4a 等）
```

可以直接解压发布包中的完整安装包，也可以按 [构建指南](BUILD_NOTES.md) 自行编译。升级时需同时替换配套的 `GakuMotion.dll`、`GakuMotion.VmdImporter.Native.dll` 与 `GakuMotion.UI/`，不会影响已有曲库素材或个人配置。

## 使用方法与快捷键

启动游戏并进入“偶像摄影”页面，通过以下快捷键与面板进行操作：

| 快捷键 | 功能 | 说明 |
| --- | --- | --- |
| **Ctrl+M** | 唤出或唤回控制面板 | 仅在支持的偶像摄影或更衣室页面中响应 |
| **F9** | 播放 / 暂停 | 切换当前动作的播放与暂停状态 |
| **F10** | 停止播放并释放接管 | 停止动作，角色恢复游戏原生姿态 |

### 常用操作流程
1. **呼出面板**：进入偶像摄影棚后，按 **Ctrl+M** 唤出 GakuMotion 控制面板。
2. **导入资源**：切换到“曲库”页，可直接将 VMD 动作/表情/镜头文件、`.gkcamera` 与 `.wav/.mp3/.flac/.ogg/.oga/.m4a` 等本地音频拖入窗口，也可点击 **“添加到曲库”** 选取文件。
3. **播放与预览**：在列表中悬停条目或打开右键菜单可点击 **“加载预览”** 查看动作第一帧；点击播放按钮或双击条目直接开演。
4. **调整控制**：
   - 播放进度：支持底部进度线拖动、时间定位，以及在 **“精细播放控制”** 浮层中进行首帧/末帧/逐帧微调。
   - 速度与时差：支持全局播放倍速调节，以及单独微调音频和动作的秒级时间偏移。
   - 运镜与对焦：镜头页与底栏快捷菜单统一提供 `游戏 / VMD / 跟随 / 注视`。选择“游戏”释放 Motion 镜头接管并保留参数，恢复游戏手动取景；选择 VMD 播放曲目运镜，无可用轨道时保持机位（旧固定模式配置会在载入时迁移为 VMD）。单人摄影棚播放带镜头轨的 VMD 时默认启用自动对焦，可在“设置”页调整 **“摄影棚焦点”**（`原生对焦 / 跟踪双眼 / 跟踪头部 / 固定距离`）。

详细的功能说明与进阶设置请查阅 [使用指南](docs/USAGE.md)。

多人摄影时，可通过 MCP 的 `motion.formation` 读取角色实例，再用 `assign_track` 按动作库键名分配独立副轨，保留各人的位置和主轨镜头。详见 [分轨参数与示例](docs/MCP_TOOLS.md#motionformation)。

可选的 `chara-adapter` v1 服务可为实际载入的脸部提供角色身份、显示名与表情拟合表。GakuMotion 也兼容现有的 `rinha.facial-fit` v1。眼眉拟合依据整段曲线判断实际使用的键，零权重的未验收曲线不会阻止已验收曲线。其他插件可通过 `gakumotion.actor/v1` 读取当前选中角色的身份与脸部快照（[GakuMotionActor.h](include/GakuMotionActor.h)），或通过 `gakumotion.control/v1` 与 `GakuAutoTools` 自动化接口编排演出与采集诊断（详见 [Control API v1](docs/CONTROL_API_V1.md) 与 [MCP 工具手册](docs/MCP_TOOLS.md)）。需要多人名单的插件可读取只读的 `gakumotion.actor-roster/v1`（[GakuMotionActorRoster.h](include/GakuMotionActorRoster.h)、[说明](docs/ACTOR_ROSTER_API_V1.md)）。

## 常见问题

GakuMotion 当前仍在积极开发中。已知问题目录请参考 [已知问题](docs/KNOWN_ISSUES.md)。

1. **如何获取 VMD 动作资源？**
   - GakuMotion 本身不提供或分发 MMD 动作资源。你可以通过 Bilibili、Niconico、BowlRoll 等平台寻找 MMD 创作者公开配布的动作。
   - 下载和使用动作前，请阅读原作者的配布说明，留意改编、转载、商业使用及借物表等相关要求。
   - GakuMotion 支持为曲目手动填写作者信息，方便管理动作来源。由于 VMD 格式本身不包含标准化的作者及授权信息，相关信息需要由用户自行填写。
   - 发布演出作品时，请按照所使用资源的配布规则注明相关贡献者。
2. **按 Ctrl+M 无法打开面板**：
   - GakuMotion 仅在偶像摄影及指定更衣室页面开放。游戏主界面、Live 演出、养成培育和未适配页面默认不开放接管，按键不会响应。
   - 检查 `GakuLoader/Logs/gakuloader.log`，确认 `GakuMotion.dll` 是否已成功被加载。
3. **接管期间官方拍照按钮无法点击**：
   - 在 GakuMotion 接管角色骨骼期间，为了避免相机和姿态产生冲突，模组会自动屏蔽游戏官方的手动拍照入口。停止播放（按 **F10**）或收起接管后即可恢复。详情见 [页面准入与拍照边界](docs/USAGE.md#打开面板)。
4. **播放倍速不为 1.0 时没有声音**：
   - 本地整合版内置 `GakuAudio`，无需单独安装音频插件，支持有效速度 `0.05x–4.0x` 变速播放；若回退至旧版 Windows MCI 后端，当前无法拉伸音频，音乐的有效速度（`全局播放倍速 × 音乐文件速度`）不为 `1.0` 时静音，恢复为 `1.0` 后从当前位置起播。例如 MCI 模式下全局 0.5 倍、音乐文件 2 倍时仍可有声播放；只把全局倍速调回 1.0 不一定能恢复音乐。详见 [播放时序](docs/PLAYBACK_TIMING.md)。
5. **更多排错指南**：
   - 若遇到动作导入报错或模型变形，请参考 [常见问题与排查](docs/TROUBLESHOOTING.md)。GakuMotion 会优先处理播放角色为`花海咲季`的相关问题。

## 源码构建

源码构建需要 Windows x64 系统，并安装 Visual Studio 2022（或更高版本，包含 MSVC C++20 工具集）、.NET 8 SDK 以及 Node.js 24（用于构建 `frontend/` 中的 React 界面）。

请按所在仓库使用 [构建指南](BUILD_NOTES.md) 中对应的命令。编译完成后，将 `GakuMotion.dll`、`GakuMotion.VmdImporter.Native.dll` 与 `GakuMotion.UI/` 一并放入游戏的 `GakuLoader/plugins/`，并重启游戏。

## 相关项目
### 依赖项目
- [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader)：提供插件宿主、按键分发与控制窗口支持。
- [KineTexture](https://github.com/crested-ezios/KineTexture)：提供底层正向运动学、数学计算与动作采样能力。
- [GakuBurstBridge](https://github.com/crested-ezios/GakuBurstBridge)：可选的原生物理伴生库，用于让官方 Burst 物理读取动作输入。
- 模组源码遵循 [MIT 许可证](LICENSE)，第三方组件遵循各自许可证，详见 [第三方通知](THIRD_PARTY_NOTICES.md)。
### 参考项目与致谢
GakuMotion 的开发过程中参考了 MMD 动作生态、游戏 Mod 工具及相关研究成果。感谢以下为动作语义验证、兼容性研究和技术设计提供的帮助。
 - [Chinosk - Gakumas Localify](https://git.chinosk6.cn/chinosk/gkms-localify-dmm) — 原生插件兼容生态。
 - [KagaminTheMirror - Gakumas VRify](https://github.com/KagaminTheMirror/gakumas-VRify) — 原始 VR 兼容生态（配套分支见 [GakuVRify](https://github.com/crested-ezios/gakumas-VRify)）。
 - [三目YYB - YYB Hatsune Miku_Default](https://www.bilibili.com/video/BV1Bg411D7Me/) — GakuMotion VMD Source Evaluator 研究中的重要 MMD/PMX 参考模型。
 - [樋口優 - MikuMikuDance](https://www.nicovideo.jp/watch/sm2420025) — VMD 的原始执行环境。
 - [Mogg - MikuMikuMoving](https://sites.google.com/site/mikumikumovingeng/) — 另一个独立的 MMD 动作执行环境，作为动作表现验证。
 - [powroupi / 后续维护者 - blender_mmd_tools](https://github.com/powroupi/blender_mmd_tools) — MMD 数据与行为研究参考。
 - [Countd360 - MMD Director](https://www.patreon.com/posts/mmd-director-pv-55604378) — HS2/AI/KK/KKS CharaStudio的 VMD 播放与编排工具先例。
 - [ifui小灰灰 / ArinLee](https://arin3000.github.io/) — 学马仕动画与原生表现相关研究。
 - [nijinekoyo - Gakuen-idolmaster-ab-decrypt](https://github.com/nijinekoyo/Gakuen-idolmaster-ab-decrypt) — 提供了版本研究思路。
 - [Akisaira](https://github.com/Akisaira) — 援助了早期兼容性研究的智能体调用额度。

### Live 接管与编队

在 Live 鉴赏面板点击或拖动进度条，松开后定位。悬停可预览时间和帧号，点击帧号可以精确跳转。30 / 60 fps 是定位用的时间网格。上方显示本场累计出画帧数，下方 FPS 显示实际渲染帧率。接管后保留原有的 16:9 选择。

选择「接管动作」后，「设置」上方会出现「Live 接管」。此页继续使用原生 Live 时间轴，场景保持暂停，可单独调整场景时间。按「还原 Live」回到接管前的位置和播放状态。

进入摄影或 Live 鉴赏，在 Live 中先接管。默认只驱动 1 号位并隐藏空位。要增加人物，在「动作分轨」逐位选择对应分轨或不同的独立动作，缺轨时保持空位。使用「按原始 VMD 对齐队形」前请保留各位置导入时的 source.vmd 和 info.json，任一校验失败时保留原站位。

- 「画面与道具」分别控制摄影和 Live 景深。摄影和已接管的 Live 可按需屏蔽 Paraffin，自动扫描只读取道具列表。原生 16:9 使用 GakuLoader 共享渲染服务，按当前镜头向上下扩展视野，退出 Live 时停止校正。
- 「人物光照」可先采样主角色，再固定光照并微调三路颜色、强度、方向及混合权重。
- 「角色物理与风场」可调整独立动画图、Swing 对齐和风力过滤。默认保留场景风，非原生物理仅在 Live 接管暂停期间临时抑制共享风场。接管已停止的游戏时钟动画图时，先验证所有输出均属于该角色，再用独立空轨驱动原生物理。原图保持停止，若游戏恢复或替换原图，插件会释放空轨。
- 「游戏音频」可分开静音背景音乐、人声和音效。暂停 Live 后可定位检测到的原生音轨。
- 「演出诊断」可记录时钟、动画图、Swing 和音频状态。打开手臂采样并播放后记录，UL/UR/FL/FR 分别为左右上臂、左右前臂姿态写入前后的局部角度差，破折号表示缺少样本。状态记录不会录制视频。演出开关按运行会话管理。
