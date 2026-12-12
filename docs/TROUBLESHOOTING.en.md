[简体中文](TROUBLESHOOTING.md) | **English** | [日本語](TROUBLESHOOTING.ja.md)

# Troubleshooting

When diagnosing an issue, first identify which stage failed: plugin host loading, scene and state gating, asset import, or motion/camera playback. GakuLoader host logs and in-game panel status make it straightforward to separate these stages.

> ⚠️ **Note**: After updating or replacing any DLL file, you must **fully exit the game process and relaunch it**. Hot-swapping or overwriting while the game is running will not take effect.

---

## 1. Loading

### F1 does not open the GakuLoader menu
1. **Verify entrypoint**: Confirm that `version.dll` and `WebView2Loader.dll` in the game root directory come from the matching [GakuLoader](https://github.com/Gaku-Mod-Tools/GakuLoader) runtime package and that you restarted the game after copying them.
2. **Window focus**: Click inside the game window so it holds focus, then press **F1**.
3. **Check logs**: Check whether `GakuLoader/Logs/gakuloader.log` exists:
   - If no log is generated at all, `version.dll` was not loaded by Windows (check the VC++ 2015–2022 x64 redistributable or antivirus quarantine/blocking).
   - If the log exists, inspect it for initialization or window hook errors.

### F1 menu opens, but GakuMotion is missing or the panel will not open
1. Confirm that `GakuMotion.dll`, `GakuMotion.VmdImporter.Native.dll`, and the `GakuMotion.UI/` directory are all inside `GakuLoader/plugins/`, and that Microsoft Edge WebView2 Evergreen Runtime is installed on the target machine (only explicit `-LegacyImGui` fallback builds do not require `GakuMotion.UI/`).
2. The plugin and frontend assets must come from the same matching release; version mismatches or a missing `GakuMotion.UI/index.html` will cause loading or panel initialization to fail.
3. Review `GakuMotion` load entries in `gakuloader.log` for missing dependencies or signature check failures.

---

## 2. Panel

### Hotkey does nothing or the panel shows disabled
1. **Open hotkey**: Enter Idol Photography mode, then press **Ctrl+M** to open or refocus the GakuMotion control panel.
2. **Scene and screen gating**:
   - GakuMotion only takes over motion and camera in **Idol Photography** and **Dressing Room** scenes.
   - On the home screen, Producing mode, regular Lives, story dialogues, and unrecognized special photo backgrounds, the engine is in a protected state and the panel explicitly shows disabled.
3. **Manual capture protection**:
   - If entering a scene shows a black screen for a few seconds, or the log reports that manual capture guard is not ready, the game's native photography camera or animator has not finished initializing yet. This guard prevents crashes and cannot be bypassed by forcing playback parameters; wait briefly or re-enter the photography scene.

> GakuMotion only hooks performance runtime state locally in memory, **contains no network hooks**, and never requires disconnecting from the internet to work.

---

## 3. Library

### Library is empty, or manually added files do not appear
On a clean setup, all tracks must be placed in **direct subdirectories** of `GakuLoader/PluginData/gakumotion/motions/`:
```text
  motions/
    └── MyDance/
        ├── motion.gkclip (or .gkmotion / .gk_world_dump)
        └── song.wav / song.mp3 / song.flac / song.ogg / song.oga / song.m4a (optional audio)

```

Adding an extra nested folder level causes the scanner to skip that track. **Manage imported tracks through the control panel UI rather than placing files manually whenever possible.**

* **Refresh vs. Reload**:
* **Refresh library** in the top-right `...` menu of the Library tab: rescans disk directories to update the list without interrupting or replacing an active performance in memory.
* **Reload current track** (or **Reload motion** on the Motion tab): re-reads the active track's files from disk and updates immediately while preserving your current playback timestamp and pause state.


* **Selection vs. loaded state**: Clicking a row in the list only selects it for inspection; you must click **Load preview** in the row/context menu or click Play / double-click the track to load its data into the runtime.
* **Deletion warning**: Selecting **Delete from library…** in the context menu and confirming **Delete permanently** in the dialog **permanently deletes that track folder from disk**—this cannot be undone.

---

## 4. VMD Import

| Error / Message | Root Cause & Fix |
| --- | --- |
| **Matching importer not found / DLL failed to load** | Check whether `GakuMotion.VmdImporter.Native.dll` is missing; it must be updated alongside `GakuMotion.dll` and `GakuMotion.UI/` inside `plugins/`. |
| **Importer ABI mismatch (Body ABI 4 / Camera ABI 1 / MouthSource v1/v2)** | Importer DLL version does not match the plugin core. Replace all files from the same release package and restart. |
| **Selected VMD does not contain required keyframes** | VMD bone/facial/camera content mismatch. Facial-only or camera-only VMDs cannot be imported as the main body motion. |
| **Track name already exists** | A track directory with the same name already exists on disk. Choose another name or use **Edit tracks…** in the context menu to update the existing track. |
| **Unsupported audio format or failed to open** | Local `.wav`, `.mp3`, `.flac`, `.ogg`, `.oga`, `.m4a` (and `.aac`, `.opus`, `.wma`) files are supported; network/streaming paths are not. Renaming an incompatible file's extension will still cause the decoder to reject it. |

---

## 5. Playback

### Motion plays without audio

Verify that a valid local audio file (such as `song.wav`, `song.mp3`, `song.flac`, `song.ogg`, `song.oga`, `song.m4a`, etc.) exists in the track directory and that playback is not in `Recording` clock mode or muted.

* When using auto-import, the plugin matches supported audio files from the same drop batch or directory.

### Audio mutes at non-1.0x playback speed

When `GakuAudio` (`gakuaudio.core/v1`) is loaded by the host, variable-speed playback from `0.05x–4.0x` effective speed is supported. When falling back to the legacy Windows MCI backend, **audio automatically mutes whenever the effective speed (`global playback speed × music file speed`) is not 1.0** to prevent audio resampling tearing or engine clock desync.

### Camera stays frozen or cannot be adjusted manually

* **Static camera state**: If the track contains no camera track (or VMD camera mode is not active), the virtual camera holds the studio's baseline camera position. Use right-click **Edit tracks…** to attach a camera VMD or `.gkcamera` file.
* **Manual framing conflict**: When GakuMotion controls the camera, native gamepad/keyboard camera movement is blocked. To frame manually, switch to **Game** in the Camera tab or bottom bar quick menu first, adjust your view, and then switch back to another camera mode.
* **Bounds clamping and VR notes**:
* Enabling "Clamp camera within scene bounds" applies a hard clamp against the configured world-space box without mesh collision detection.
* Current builds have known render-boundary conflicts in VR free-space camera scheduling; desktop mode is recommended when recording camera choreography.

### In-game shutter button stops responding during playback

Sending anomalous screenshots to official servers significantly increases risk for both your account and this project. For safety, the in-game shutter button is disabled while the plugin is active on screen. Use OS/system screenshot tools (or external capture) instead.

---

## 6. Pose, Facial, and Physics Anomalies

* **Baseline character note**: During Technical Preview, bone solving and micro-expression retargeting are prioritized for Hanami Saki. Extreme deformations, unique bone proportions, and certain long hair/skirt physics for other characters are being calibrated in batches.
* **Reporting anomalies**: If you encounter severe joint flipping, frozen facials, or clipping, use the panel's **pause and frame-stepping controls** to pinpoint the exact frame number, and submit an Issue noting the character and outfit.

---

## 7. Log Collection and Issue Reporting

All diagnostic logs are written under `<Game Root>/GakuLoader/Logs/`:

| Log File | Contents |
| --- | --- |
| `GakuLoader/Logs/gakuloader.log` | Plugin load order, scene access gating, state machine guards, runtime errors |
| `GakuLoader/Logs/gakumotion/import.log` | Body bone, facial, eye-gaze conversion, and full track import pipeline |
| `GakuLoader/Logs/gakumotion/camera_import.log` | Standalone camera trajectory import and camera parameter parsing |

---

[Installation & Updates](INSTALLATION.en.md) · [Usage Guide](USAGE.en.md) · [Documentation Index](README.en.md)
