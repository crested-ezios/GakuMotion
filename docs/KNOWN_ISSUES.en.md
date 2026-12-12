[简体中文](KNOWN_ISSUES.md) | **English** | [日本語](KNOWN_ISSUES.ja.md)

# Known Issues

GakuMotion is currently in **Developer / Technical Preview**.  
This document lists known system limitations and compatibility boundaries and is not an exhaustive list of every issue you may encounter.

---

## Motion Retargeting and Playback
- **Source motion quality**: Final motion quality depends in part on the original VMD file. Artifacts already present in the source motion—such as foot sliding, unstable center of gravity, or jitter—remain after import and retargeting.
- **Authoring convention differences**: Differences in source model rig structure and authoring conventions can lead to retargeting variance across motions.
- **Finger and palm matching**: Palm, thumb, and finger poses in some motions may not 100% conform to the target character's default bone proportions.
- **Body-proportion adaptation**: Adaptation algorithms for character-specific body proportions and heights are still under active iteration.

## Asset Import
- **VMD compatibility**: A small number of specially encoded or malformed VMD files may not produce the expected result.
- **Facial and camera support**: Support for facials, eye gaze, and camera choreography depends on the input data format and currently supported conversion pipelines. Solo studio mode supports autofocus when playing a VMD with a camera track (`Settings → Studio focus`, default `Track eyes`, options `Native focus / Track head / Fixed distance`; aperture remains controlled by the game); multi-actor and non-studio scenes still use native focus. The eye-gaze conversion pipeline is still under active iteration.
- **Camera root node**: Under certain combinations of motion and camera data, automatic Camera Root registration may not succeed. In Auto mode, raw camera data still imports, though root alignment may not be completed.
- **Audio formats**: Local audio formats including `.wav`, `.mp3`, `.flac`, `.ogg`, `.oga`, and `.m4a` (as well as `.aac`, `.opus`, and `.wma`) are supported, while network/streaming URLs are not. If `GakuAudio` is not loaded and playback falls back to the legacy Windows MCI `waveaudio` backend, some non-standard encodings may fail to decode or lack independent volume/speed control.

## Runtime and Secondary Physics
- **Physics variance**: Native secondary physics simulation (hair, skirts, accessories, etc.) can behave differently across characters, outfits, and scene lighting conditions.
- **Boundary solver artifacts**: Extreme poses may exhibit slight foot sliding, mesh clipping, or unreachable inverse kinematics (IK) targets.
- **Scene support limits**: Not all in-game scenes are fully enabled for custom performance playback.

## VR Compatibility (VR)
- **Interaction**: VR viewpoint support does not imply a dedicated native VR control or editing UI.
- **Camera motion and comfort**: Camera movement and comfort in VR space can differ noticeably from desktop screen playback.
- **Input mapping**: Some desktop hotkeys and control features may be unavailable in VR mode.

## General
- **Architecture changes**: Prior to 1.0 release, preview API definitions, data interfaces, and configuration file formats remain subject to change.
- **Data safety**: Always back up your personal configs and user data before installing or overwriting a new build.

---

## Reporting an Issue

When reporting a bug or anomaly, please include:
- GakuMotion plugin version
- GakuLoader host version
- Game client version (if known)
- Detailed reproduction steps
- Expected behavior vs. actual behavior

Never upload copyrighted game assets, private account credentials/data, or unauthorized models/project files in public Issues.

- **Bug reports**: Submit via **GitHub Issues** in this repository.
- **Questions and ideas**: Feel free to post in **GitHub Discussions**.
