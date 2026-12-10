[简体中文](USAGE.md) | **English** | [日本語](USAGE.ja.md)

# GakuMotion Usage Guide

This guide explains how to open GakuMotion in-game, import and manage MMD motion/camera assets, and configure stage performance and physics.

> Before getting started, make sure GakuLoader and plugin dependencies are installed according to the [Installation Guide](INSTALLATION.en.md).

---

## 1. Opening the Control Panel

1. Launch the game and enter **Idol Photography** mode (or a Dressing Room photography scene supported by the plugin).
2. Press **Ctrl+M** to open or refocus the GakuMotion control window.

> **Scene Access Notes**:
> - To avoid disrupting game logic, the plugin only activates in permitted photography scenes; on the home screen, regular Lives, and Producing mode, the panel remains safely disabled.
> - While GakuMotion takes over character motion and camera control, the game's native manual shutter button is temporarily locked. To use native in-game photography, click Stop in the bottom bar to restore native state.

---

## 2. Track and Motion Asset Management

In the panel's **Library** tab, you can add and manage dances, facials, camera tracks, and backing audio in one place.

### Adding a New Track (4 Steps)
1. Click **Add track** and start by selecting a `.vmd` motion file containing body bone keyframes.
2. Configure the corresponding assets in the dialog (where supported by the host, you can also drag and drop multiple files directly into the window):
   - **Body motion**: Required, a `.vmd` containing body bone keyframes.
   - **Facial & gaze**: Optional, supports a separate facial `.vmd`; if omitted, facial data is extracted from the body VMD by default when present.
   - **Camera**: Optional, supports camera `.vmd` or pre-baked `.gkcamera` files.
   - **Audio**: Optional, supports local audio files such as `.wav`, `.mp3`, `.flac`, `.ogg`, `.oga`, `.m4a` (as well as `.aac`, `.opus`, `.wma`); matching audio files in the same batch or folder are auto-matched by default.
3. Enter a recognizable **Track name** and click **Import** (when editing an existing track, **Save changes**; if the track is currently playing, click **Stop and save**) to parse and import the assets.
4. Hover over a track in the library or open its context menu and click **Load preview** (freezes on frame 0 for inspection), or click the play button / double-click the track to start performing immediately.

When importing or managing tracks, you can configure both "Source FPS" and "Output sample FPS": source FPS determines the asset time base, while output FPS controls sampling density. Auto-detection references body bones and audio; if motion plays too fast or too slow, specify the source FPS explicitly. Changing FPS on an already-imported track re-bakes it—back up the original track first and verify the result. If the facial track is noticeably longer than the body motion, the import log will warn you to check synchronization.

The importer detects clearly baked leg motions—including VMDs using `D` leg bones or per-frame standard leg bone curves paired with per-frame empty IK tracks—and preserves their leg poses. Motions with explicit IK toggles, animated IK tracks, or ambiguous patterns continue to use the existing handling. Updating the importer does not automatically modify already-imported tracks; re-import the original VMD to apply this fix.

### Library Management Tips
- **External file changes**: If you manually copy or remove folders under `GakuLoader/PluginData/gakumotion/motions/`, open the `...` (more library actions) menu at the top right of the Library tab and click **Refresh library** to update the list.
- **Hot-reloading the current track**: After editing motion or audio files on disk for the active track, click **Reload current track** in the `...` menu (or **Reload motion** on the Motion tab) to reload in place while preserving your current timestamp.
- **Editing and deleting tracks**: Right-click a track to choose **Edit tracks…** or **Edit cover…**. Choosing **Delete from library…** and confirming **Delete permanently** will **permanently delete the track folder from disk**—use with caution.

---

## 3. Playback Control and Frame Stepping

The persistent bottom playback bar provides full transport and fine-tuning controls:

- **Timeline seeking**: Drag the top progress line, or enter seconds / `mm:ss.mmm` (e.g., `01:23.450`) in the **Precision playback controls** popover on the right and press Enter to jump precisely.
- **Frame-by-frame stepping and jumping**:
  - In the **Precision playback controls** popover, you can enter a 0-based motion frame index directly, or click **First** / **Prev frame** / **Next frame** / **Last**.
  - Stepping automatically pauses playback, making it easy to inspect a specific moment for bone clipping or screenshots.
- **Speed and time-stretch rules**:
  - Supports `0.10x` to `3.00x` presets or slider speed adjustment.
  - ⚠️ **Audio speed and muting rules**: When `GakuAudio` (`gakuaudio.core/v1`) is loaded by the host, effective speed (`global playback speed × music file speed`) from `0.05x–4.0x` and audio effect presets are supported. If falling back to the legacy Windows MCI backend, **audio automatically mutes whenever effective speed is not 1.0**, resuming once set back to `1.0x` (audio is also muted in `Recording` clock mode).
- **Stop and reset**: Clicking Stop on the bottom bar (or pressing **F10**) immediately clears motion injection and returns full character and camera control to the game's native systems.
- **Music volume**: The Volume control popover on the right side of the playback bar adjusts GakuMotion music volume from `0–100%` and saves automatically upon releasing the slider. It does not change the game's native audio. If a file can only be opened by the legacy `waveaudio` backend when `GakuAudio` is absent, the UI notes that independent volume adjustment is unavailable while playback continues at its original volume.

---

## 4. Character Placement and Camera Control

### Character Offset Adjustment
Under **Motion → Stage placement & actor lineup**, the plugin automatically detects active idols in the current scene:
- Under **Initial slot offset**, you can fine-tune the selected slot's X / Y / Z world-space offset (in meters, `-10` to `+10` m) and `Yaw (°)` (`-360` to `+360` degrees).
- Adjustments take effect live and persist across track switches; click **Reset offset** to zero out, or **Save track offset** to write the current placement to the active track's config.

### Multi-Actor Synchronized Playback

In supported photography scenes, **Motion → Stage placement & actor lineup** dynamically generates logical slots based on the number of idols detected in the scene (allowing drag-and-drop card swapping between slots). Each slot can be configured individually for placement offset (`-10` to `+10` m, Yaw `-360°` to `+360°`), facial weights, and bone overrides. When a unit song has fewer tracks than active members, **Source slot reuse** lets a slot reuse motion and facial tracks from another slot, while audio and camera remain driven by the primary slot.

Multi-actor driving requires the photography probe to confirm both the scene and actor identities. Extra actors outside official photography slots additionally require two consecutive frames of valid callbacks and stable identities; if verification is insufficient, they will not be driven. Native physics requires a physics bridge supporting dynamic contexts (`GakuBurstBridge.dll`), falling back to built-in physics when native state cannot be confirmed. Actual client behavior, resource usage, and visual results for added actors still require in-game verification.

### Facial Weights

Under **Motion → Facial weights**, you can adjust Overall, Brow, Eye, and Mouth multipliers in the range `0%–200%` (`0.00–2.00x`, defaulting to `1.00`). The Overall multiplier stacks multiplicatively with each part multiplier; output is normally clamped to 0–100%. Existing custom baselines above 100% are neither truncated at default values nor further amplified. Knobs and numeric inputs affect active facial blendshapes, including default character expressions, without altering eye bone gaze or LookAt. Click **Reset weights** to restore `1.00`, or **Save weights** to save to `Configs/gakumotion/facial_weights.json` for automatic loading on next startup; unsaved changes only persist for the current session. Results vary by character and source motion.

### Camera Modes
Switch freely among the following modes in the **Camera** tab or the bottom bar quick menu:

| Mode | Behavior | Recommended Use |
| :--- | :--- | :--- |
| **Game** | Fully releases camera takeover back to native game control | When manually orbiting with the mouse or framing an initial angle |
| **VMD** | Strictly follows the track's bound VMD / GKCamera trajectory | Reproducing original MMD camera choreography |
| **Follow** | Camera position and look-at target follow the idol's movement | When the idol moves significantly across the stage |
| **Look At** | Camera position stays fixed while orientation tracks the idol | Simulating a fixed-tripod stage close-up |

In VMD mode, **VMD range scale** scales the loaded camera trajectory down to `0.30–1.00x` (default `1.00` preserves the original framing; by default it scales field of view via equivalent focal length while keeping the camera position unchanged, or check **Scale track around actor** to shrink the trajectory around the character instead). This feature does not perform scene collision checks and cannot guarantee framing or depth of field; starting at `0.80` is recommended. When playing a VMD with a camera track in solo studio mode, autofocus can also be configured under **Settings → Studio focus** (default **Track eyes**, options `Native focus / Track eyes / Track head / Fixed distance`). Click **Save camera settings** to persist your configuration.

> 💡 **Follow & Look At Tuning**:
> - Follow target can be switched among **Hips**, **Chest**, or **Head** (Hips is recommended by default for the smoothest tracking); with multiple actors, **Follow slot** lets you track `All` or a specific slot.
> - **Follow rate**: `0` stops tracking, `0.1` tracks smoothly, and `1.0` tracks instantaneously.

---

## 5. Stage Controls and Physics

- **Backdrop and chroma key**: Under **Stage → Stage controls**, toggle **Lighting effects** and **Scene backdrop** (disabling Scene backdrop enables a solid chroma-key curtain with `White / Gray / Black / Green / Blue` presets and custom colors), or expand **Scene node tree** to search and toggle individual scene nodes.
- **Secondary physics backend** (under **Settings → Physics & simulation**):
  - **Native (default, experimental)**: Prioritizes calling *Gakuen Idolmaster*'s native Unity physics components for hair and skirts to achieve authentic cloth and hair dynamics.
  - **Built-in**: Automatically used as a fallback if native interfaces are unrecognized, providing basic cloth motion via built-in spring bones.
  - **Off**: Freezes all secondary physics completely (useful only for performance diagnostics).

### In-Game Sound Effects Toggle

During MMD performance (preview loaded, paused, and playing), game SE—including UI click sounds—are muted automatically by default without affecting the motion track's audio; native SE state is restored automatically when stopping, leaving a supported scene, or entering protected photography flows. To keep game SE audible during MMD playback, uncheck **Mute game SE during playback (on by default)** under **[Developer] → Motion** (saved persistently; can also be overridden via `native_audio.mute_sound_effects` in `control.json`).

---

## 6. Hotkey Reference

When the game or plugin window has focus and no text input is active, the following global hotkeys are available:

| Hotkey | Action |
| :--- | :--- |
| **Ctrl+M** | Open / hide the GakuMotion control panel |
| **F9** | Play / Pause / Resume current performance |
| **F10** | Stop playback and reset to native state |
| **,** (Comma) / **.** (Period) | Previous / Next track |
| **-** (Minus) / **=** (Equals) | Seek backward 5s / forward 5s |
| **F8** | Cycle auxiliary bone drive mode (`NORMAL → SILENCE → IDENTITY → REPLAY`) |
| **\\** (Backslash) | Cycle gaze mode (`Auto → ForceOff → DesktopOn`) |
| **[** / **]** | Adjust arm roll offset live (`-5°` / `+5°`) |
| **;** (Semicolon) | Toggle `useRestRotations` |
| **Shift+F11** | Reload bone overrides from disk |
| **Ctrl+F11** | Toggle global bone overrides on/off |

Additionally, while the WebView2 control panel is focused and not in a text box, panel shortcuts are available: `Space` (play/pause), `←` / `→` (seek backward/forward by configured step), `Shift+←` / `Shift+→` (step backward/forward one frame), and `Ctrl+K` or `/` (focus the Library search box).

---
[Troubleshooting](TROUBLESHOOTING.en.md) · [Installation Guide](INSTALLATION.en.md) · [Back to Project Home](../README.en.md)
