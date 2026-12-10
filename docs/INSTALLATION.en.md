[简体中文](INSTALLATION.md) | **English** | [日本語](INSTALLATION.ja.md)

# Installation and Updates

GakuMotion is loaded by GakuLoader in the Windows x64 PC DMM version of *Gakuen Idolmaster*.

## Installation Layout

```text
<Game Root>/
  gakumas.exe
  version.dll
  WebView2Loader.dll
  GakuLoader/
    plugins/
      GakuMotion.dll
      GakuMotion.VmdImporter.Native.dll
      GakuMotion.UI/                    # WebView2 React offline frontend build
        index.html
        assets/
      GakuBurstBridge.dll               # Optional companion library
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
        <preset-name>.json
    PluginData/gakumotion/
      motions/<track-folder>/
      playlist.json
    Logs/gakumotion/
    Temp/gakumotion/transactions/
    tools/
```

Configuration files are generated on demand; an empty library is created on first initialization, so you do not need to add tracks beforehand in order to refresh. A track directory may contain body `motion.gkclip`, facials, camera tracks, multi-format local audio (`.wav`/`.mp3`/`.flac`/`.ogg`/`.oga`/`.m4a`, etc.), cover art, metadata, and user sidecar files; preserve the entire track folder when moving or backing up. User motion assets belong in `PluginData/gakumotion/motions/`.

Both Motion DLLs and `GakuMotion.UI/` must come from the same matching release package and remain in the same `plugins/` directory. The target machine must have Microsoft Edge WebView2 Evergreen Runtime installed (host `version.dll` and `WebView2Loader.dll` are provided by GakuLoader).

## First-Time Setup

1. Exit the game cleanly, then extract the matching release package into the game root directory.
2. Launch the game, enter Idol Photography, and press `Ctrl+M` to open the Motion panel.
3. Click **Add track** or drag and drop VMD files; you can attach facial, camera, and audio files (`.wav`/`.mp3`/`.flac`/`.ogg`/`.oga`/`.m4a`, etc.) at the same time.
4. Select a track to load preview or play; use `F9` to pause/resume and `F10` to stop and release control.

## Updating and Rollback

Before updating, exit the game, back up your current binaries, configs, and entire track library, then replace `GakuMotion.dll`, `GakuMotion.VmdImporter.Native.dll`, and `GakuMotion.UI/` together from the matching release.

[Usage Guide](USAGE.en.md) · [Troubleshooting](TROUBLESHOOTING.en.md)
