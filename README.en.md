<div align="center">
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/branding/gakumotion-wordmark-dark.svg">
  <img alt="GakuMotion" src="assets/branding/gakumotion-wordmark-light.svg" width="480">
</picture>
<p>A Native Performance Extension for Gakumas</p>
</div>

<p align="center"><a href="README.md">简体中文</a> | <b>English</b> | <a href="README.ja.md">日本語</a></p>

GakuMotion is a native in-game performance extension running on the GakuLoader plugin host.

It leverages the native characters, outfits, materials, animation, and rendering environment of *Gakuen Idolmaster* (PC DMM) to provide external motion playback, facial performance, camera choreography, and stage control.

[Installation Guide](docs/INSTALLATION.en.md) · [Usage Guide](docs/USAGE.en.md) · [Troubleshooting](docs/TROUBLESHOOTING.en.md) · [Build from Source](BUILD_NOTES.md) · [Documentation Index](docs/README.en.md)

## Supported Scope

Currently supported:

| Area | Description |
| --- | --- |
| **Motion** | MMD/VMD dance motion import and playback |
| **Facial** | Facial expressions, eye movement, and related expressions |
| **Camera** | VMD native camera, actor-follow camera, and solo studio autofocus (`Studio focus`) |
| **Audio** | Synchronized playback of multi-format local audio (`.wav`, `.mp3`, `.flac`, `.ogg`, `.oga`, `.m4a`, etc.) |
| **Stage** | Supported scenes, plus custom stage environments and scene presentation |

GakuMotion is currently in Developer Preview.

Its long-term goal is to provide orchestratable native performance capabilities so standalone creative tools can drive in-game characters, motions, cameras, and scenes through controlled interfaces.

**Let idols perform in new ways—in the game's own native look.**

## Prerequisites and Layout

### Requirements
- OS: Windows 10 / 11 64-bit (x64)
- Runtime: Microsoft Edge WebView2 Evergreen Runtime (used by default for the React WebView2 panel `GakuMotion.UI/` in GakuLoader's plugin pane; legacy ImGui is only a compatibility fallback requiring an explicit `-LegacyImGui` build)
- Host: [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader) (`version.dll` and `WebView2Loader.dll` in the game root directory)
- Core files: matching versions of `GakuMotion.dll`, `GakuMotion.VmdImporter.Native.dll`, and the frontend asset directory `GakuMotion.UI/`

### File Placement

Exit the game and place the files in the corresponding folders under the game root directory:

```text
<Game Root>/
├── gakumas.exe
├── version.dll                                  # GakuLoader host
├── WebView2Loader.dll                           # GakuLoader companion WebView2 SDK loader
└── GakuLoader/
    ├── plugins/
    │   ├── GakuMotion.dll                       # Motion playback plugin
    │   ├── GakuMotion.VmdImporter.Native.dll    # Native VMD importer
    │   ├── GakuMotion.UI/                       # GakuMotion React offline frontend build
    │   │   ├── index.html
    │   │   └── assets/
    │   └── GakuBurstBridge.dll                  # Optional native physics companion
    ├── Configs/gakumotion/                      # Motion configuration
    ├── Logs/
    │   ├── gakuloader.log                       # Host log
    │   └── gakumotion/                          # Import and diagnostic logs
    └── PluginData/gakumotion/
        ├── playlist.json                        # Playlist
        └── motions/MyDance/                     # Separate subdirectory per track
            ├── motion.gkclip                    # Imported body motion
            ├── camera.gkcamera                  # Camera track, optional
            └── song.wav                         # Audio file, optional (.wav/.mp3/.flac/.ogg/.oga/.m4a, etc.)
```

You can either extract the complete release archive directly or compile from source following the [Build Notes](BUILD_NOTES.md). When upgrading, always replace matching versions of `GakuMotion.dll`, `GakuMotion.VmdImporter.Native.dll`, and `GakuMotion.UI/` together; existing library tracks and personal configs will not be overwritten.

## Usage and Hotkeys

Launch the game, enter the "Idol Photography" screen, and control GakuMotion using the panel and hotkeys below:

| Hotkey | Action | Notes |
| --- | --- | --- |
| **Ctrl+M** | Open or focus the control panel | Responds only on supported Idol Photography or Dressing Room screens |
| **F9** | Play / Pause | Toggles playback and pause for the current motion |
| **F10** | Stop and release control | Stops playback and restores the character's native pose |

### Typical Workflow
1. **Open the panel**: Enter the Idol Photography studio and press **Ctrl+M** to bring up the GakuMotion control panel.
2. **Import assets**: Switch to the **Library** tab. Drag and drop VMD motion/facial/camera files, `.gkcamera`, and local audio files (`.wav`, `.mp3`, `.flac`, `.ogg`, `.oga`, `.m4a`, etc.) directly into the window, or click **Add track** to pick files.
3. **Preview and play**: Hover over a track row or open its context menu and click **Load preview** to inspect the first frame, or click the play button / double-click the track to start immediately.
4. **Adjust playback and camera**:
   - Playback timeline: Drag the bottom progress bar, jump to a specific timestamp, or use the **Precision playback controls** popover for first/last-frame and frame-by-frame stepping.
   - Speed and sync offset: Adjust global playback speed, as well as per-second audio and motion time offsets.
   - Camera and focus: Both the Camera tab and the bottom bar quick menu offer `Game / VMD / Follow / Look At`. Selecting **Game** releases Motion camera control while keeping parameters and restores manual in-game framing; selecting **VMD** plays the track's camera motion or holds the camera pose when no camera track is available (legacy Fixed mode configs are migrated to VMD on load). In solo studio mode, autofocus is enabled by default when playing a VMD with a camera track, and can be configured under **Settings → Studio focus** (`Native focus / Track eyes / Track head / Fixed distance`).

For detailed feature descriptions and advanced settings, see the [Usage Guide](docs/USAGE.en.md).

An optional `chara-adapter` v1 service can provide character identity, display name, and facial fit tables for the actually loaded face. GakuMotion also remains compatible with existing `rinha.facial-fit` v1 providers. Eye and brow fitting evaluates the entire curve to determine actually used keys, so zero-weight unverified curves will not block verified ones. Other plugins can read the currently selected character's identity and face snapshot via `gakumotion.actor/v1` ([GakuMotionActor.h](include/GakuMotionActor.h)), or orchestrate performances and collect diagnostics via `gakumotion.control/v1` and `GakuAutoTools` (see [Control API v1](docs/CONTROL_API_V1.md) and [MCP Tools Manual](docs/MCP_TOOLS.md)).

## FAQ

GakuMotion is still under active development. See [Known Issues](docs/KNOWN_ISSUES.en.md) for documented limitations.

1. **Where can I get VMD motion assets?**
   - GakuMotion does not provide or distribute MMD motion assets. You can find publicly shared motions from MMD creators on platforms such as Bilibili, Niconico, and BowlRoll.
   - Before downloading or using a motion, read the creator's distribution terms and pay attention to rules on modification, redistribution, commercial use, and credits.
   - GakuMotion lets you manually enter author information for each track to keep track of motion sources. Because the VMD format does not contain standardized author or license metadata, you need to fill in those details yourself.
   - When publishing works, credit the relevant contributors according to each asset's distribution terms.
2. **Pressing Ctrl+M does not open the panel**:
   - GakuMotion is only enabled on Idol Photography and designated Dressing Room screens. The home screen, regular Lives, Producing mode, and unsupported pages block takeover by default and ignore the hotkey.
   - Check `GakuLoader/Logs/gakuloader.log` to verify that `GakuMotion.dll` loaded successfully.
3. **The in-game shutter button stops responding during takeover**:
   - While GakuMotion overrides character bones, the mod automatically blocks the game's manual shutter entry to prevent camera and pose conflicts. Stop playback (**F10**) or release takeover to restore it. See [Scene Access and Shutter Guard](docs/USAGE.en.md#1-opening-the-control-panel).
4. **No audio when playback speed is not 1.0x**:
   - When `GakuAudio` (`gakuaudio.core/v1`) is loaded by the host, variable-speed audio playback is supported across `0.05x–4.0x` effective speed. When falling back to the legacy Windows MCI backend, audio cannot be time-stretched and mutes whenever the effective speed (`global playback speed × music file speed`) is not `1.0`, resuming from the current position once restored to `1.0`. For example, under MCI mode, 0.5x global speed with 2.0x music file speed still plays audio; simply resetting global speed to 1.0 may not restore audio on its own. See [Playback Timing](docs/PLAYBACK_TIMING.md).
5. **More troubleshooting**:
   - For import errors or mesh/pose distortion, see [Troubleshooting](docs/TROUBLESHOOTING.en.md). GakuMotion prioritizes issues observed on `Hanami Saki`.

## Building from Source

Building from source requires Windows x64, Visual Studio 2022 (or newer, with the MSVC C++20 toolset), the .NET 8 SDK, and Node.js 24 (to build the React UI in `frontend/`).

Use the commands documented in [Build Notes](BUILD_NOTES.md) for your repository. After building, copy `GakuMotion.dll`, `GakuMotion.VmdImporter.Native.dll`, and `GakuMotion.UI/` together into `<Game Root>/GakuLoader/plugins/` and restart the game.

## Related Projects
### Dependencies
- [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader): Plugin host, hotkey dispatch, and control window support.
- [KineTexture](https://github.com/crested-ezios/KineTexture): Core forward kinematics, math, and motion sampling.
- [GakuBurstBridge](https://github.com/crested-ezios/GakuBurstBridge): Optional native physics companion allowing official Burst physics to consume motion input.
- Mod source code is licensed under the [MIT License](LICENSE); third-party components follow their respective licenses (see [Third-Party Notices](THIRD_PARTY_NOTICES.md)).
### References and Acknowledgments
During development, GakuMotion referenced the MMD motion ecosystem, game modding tools, and related technical research. Thanks to the following projects and researchers for motion semantics validation, compatibility insights, and design inspiration:
 - [Chinosk - Gakumas Localify](https://git.chinosk6.cn/chinosk/gkms-localify-dmm) — Native plugin compatibility ecosystem.
 - [KagaminTheMirror - Gakumas VRify](https://github.com/KagaminTheMirror/gakumas-VRify) — Original VR compatibility ecosystem (companion fork: [GakuVRify](https://github.com/crested-ezios/gakumas-VRify)).
 - [三目YYB - YYB Hatsune Miku_Default](https://www.bilibili.com/video/BV1Bg411D7Me/) — Key MMD/PMX reference model in GakuMotion VMD Source Evaluator research.
 - [樋口優 - MikuMikuDance](https://www.nicovideo.jp/watch/sm2420025) — Original VMD execution environment.
 - [Mogg - MikuMikuMoving](https://sites.google.com/site/mikumikumovingeng/) — Independent MMD motion execution environment used for behavior verification.
 - [powroupi / maintainers - blender_mmd_tools](https://github.com/powroupi/blender_mmd_tools) — Reference for MMD data structures and behavior.
 - [Countd360 - MMD Director](https://www.patreon.com/posts/mmd-director-pv-55604378) — Precedent for VMD playback and choreography in HS2/AI/KK/KKS CharaStudio.
 - [ifui小灰灰 / ArinLee](https://arin3000.github.io/) — Research on Gakumas animation and native presentation.
 - [nijinekoyo - Gakuen-idolmaster-ab-decrypt](https://github.com/nijinekoyo/Gakuen-idolmaster-ab-decrypt) — Insights for version research.
 - [Akisaira](https://github.com/Akisaira) — Contributed AI agent quota for early compatibility research.
