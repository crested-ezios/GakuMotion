**简体中文** | [English](INSTALLATION.en.md) | [日本語](INSTALLATION.ja.md)

# 安装与更新

GakuMotion 在 Windows x64 的 PC DMM 版中由 GakuLoader 加载。

## 安装布局

```text
<游戏根目录>/
  gakumas.exe
  version.dll
  WebView2Loader.dll
  GakuLoader/
    plugins/
      GakuMotion.dll
      GakuMotion.VmdImporter.Native.dll
      GakuMotion.UI/                    # WebView2 React 前端离线产物
        index.html
        assets/
      GakuBurstBridge.dll               # 可选伴生库
    Configs/gakumotion/
      control.json
      bone_overrides.json
      facial_weights.json
      initial_position.json
      camera.json
      sole_measurement.json
      stage.json
      stage_studio.json
      ensembles/
        <预设名>.json
    PluginData/gakumotion/
      motions/<曲目目录>/
      playlist.json
    Logs/gakumotion/
    Temp/gakumotion/transactions/
    tools/
```

配置按需生成；空曲库会在首次初始化时创建，不需要先添加曲目才能刷新。曲目目录可包含身体 `motion.gkclip`、表情、运镜、多格式本地音频（`.wav`/`.mp3`/`.flac`/`.ogg`/`.oga`/`.m4a` 等）、封面、元数据和用户附属文件；移动或备份时保留整个曲目目录。用户动作文件归 `PluginData/gakumotion/motions/`。

两个 Motion DLL 与 `GakuMotion.UI/` 应来自同一配套包，并保留在同一个插件目录下。目标机器需已安装 Microsoft Edge WebView2 Evergreen Runtime（宿主 `version.dll` 与 `WebView2Loader.dll` 由 GakuLoader 提供）。

## 首次使用

1. 正常退出游戏后将配套包解压到游戏根目录。
2. 启动游戏，进入偶像摄影，按 `Ctrl+M` 打开 Motion 面板。
3. 点击“添加到曲库”或拖入 VMD，可同时附加表情、镜头和音频文件（`.wav`/`.mp3`/`.flac`/`.ogg`/`.oga`/`.m4a` 等）。
4. 选择曲目加载预览或播放；`F9` 暂停/继续，`F10` 停止并释放接管。

## 更新与恢复

更新前退出游戏，备份当前程序、配置和完整曲库，再同时替换配套的 `GakuMotion.dll`、`GakuMotion.VmdImporter.Native.dll` 与 `GakuMotion.UI/`。

[使用指南](USAGE.md) · [排错指南](TROUBLESHOOTING.md)
