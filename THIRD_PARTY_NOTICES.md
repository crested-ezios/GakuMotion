# Third-party notices for GakuMotion

GakuMotion's first-party software is covered by the root MIT `LICENSE`.
Original models, textures, motions, audio, recordings and training inputs are not bundled.

## GakuStage behavior reference

The Live 16:9 video layout was compared with 54yq's
[GakuStage](https://github.com/54yq/GakuStage) at local revision `d929f01`
(`src/NativeBackgroundCanvas.hpp`, `src/NativeBackgroundMovies.hpp` and
`src/NativePerformance.hpp`). Motion independently uses the game's existing
timeline and Unity Canvas API. No Stage code or assets are included or linked.

## Dear ImGui and embedded stb components

The declared upstream is https://github.com/ocornut/imgui at
`f3f6295d532b98e322691afb8ef418209d963786` (v1.89.4). The included local core
snapshot is fixed by individual SHA256 records. No upstream pristine-byte claim
is made because an independent source object was unavailable locally.

Retain `deps/imgui/LICENSE.txt` (MIT, Omar Cornut) and all original copyright and
license sections in the bundled `imstb_*.h` headers and embedded font source.
The upstream license at the declared commit was reviewed by the Loader staging
reviewer; that confirms the license text, not byte identity of every source file.

## MinHook, HDE32 and HDE64

Retain `include/minhook/LICENSE.txt` and each original source copyright header.
The complete license contains the MinHook and separate HDE32/HDE64 BSD-2-Clause
notices (Tsuda Kageyu and Vyacheslav Patkov). The license text was obtained by the
Loader staging reviewer from:

https://raw.githubusercontent.com/TsudaKageyu/minhook/8af6b4acae5a9388fd742b56fa79ece89d96f823/LICENSE.txt

This retained UTF-8/LF text is normalized; its hash is not presented as the raw
upstream blob hash. The selected local implementation is independently hashed.
The old research notice's “3-Clause” label was inaccurate for these texts.

## KineTexture

Retain `deps/KineTexture/src/KineTexture/LICENSE` and `NOTICE` (Apache-2.0).
The manifest records the original core revision and the separate corrected
NOTICE revision. No game-specific KineTexture export presets or model resources
are bundled in this core-only dependency.

## NumPy scalar float32 trigonometry adaptation

`candidate/csharp/src/GakuMotion.VmdImporter/Core/NativeFloatTrig.cs` transcribes
the scalar operation sequence and coefficients from NumPy 1.26.4. It is a
BSD-3-Clause third-party adaptation, not wholly first-party MIT code.

Retain `candidate/csharp/THIRD_PARTY_NOTICES.md` and
`candidate/csharp/third_party/numpy/LICENSE.txt` with relevant source and any
derived binaries. No NumPy binary or Python runtime is included here.

## ozz-animation two-bone IK

The optional sole IK developer build compiles the `IKTwoBoneJob` implementation and its header
dependency closure from ozz-animation 0.16.0, revision
`6cbdc790123aa4731d82e255df187b3a8a808256`.
The imported files match the pinned upstream bytes recorded in
`deps/ozz-animation/UPSTREAM.json`.
Retain `deps/ozz-animation/LICENSE.md` (MIT, Guillaume Blanc) and the original
source copyright and license headers.

Upstream release
[ozz-animation 0.16.0](https://github.com/guillaumeblanc/ozz-animation/releases/tag/0.16.0).

## Bundled Web UI runtime packages (`GakuMotion.UI`)

The compiled WebView2 frontend (`GakuMotion.UI/assets/*.js`) bundles open-source
JavaScript UI dependencies locked in `frontend/package-lock.json`:

- `react` (`^19.3.1`, MIT) and `react-dom` (`^19.3.1`, MIT)
- `@base-ui/react` (`^1.9.0`, MIT)
- `@remixicon/react` (`4.9.0`, Remix Icon License 1.0)
- `clsx` (`^2.1.1`, MIT) and `tailwind-merge` (`^3.7.0`, MIT)
- `class-variance-authority` (`^0.7.1`, Apache-2.0)

Build-time CSS/tooling and test dependencies (`tailwindcss`, `tailwindcss-animate`,
`postcss`, `autoprefixer`, `vite`, `@vitejs/plugin-react`, `vitest`,
`playwright`, `typescript`, `jsdom`, `@testing-library/react`,
`@testing-library/jest-dom`, `@testing-library/user-event`, `@types/*`) are
listed in `frontend/package.json` / `frontend/package-lock.json`; `node_modules`
and source maps are excluded from `GakuMotion.UI` and release packages.

`tools/release-licenses.mjs` includes the full license texts of the locked
production dependencies under `licenses/ui/` in the ZIP. Package records in
`frontend/package-lock.json` identify the version, source URL and integrity of
each dependency. Icons by Remix Design, [Remix Icon 4.9.0](https://github.com/Remix-Design/RemixIcon/tree/v4.9.0),
are used as UI controls. Their [License](https://github.com/Remix-Design/RemixIcon/blob/v4.9.0/License)
is reproduced in `frontend/licenses/RemixIcon.txt` because the npm package
omits the original file.

## NativeAOT runtime

The Windows x64 importer includes runtime code from Microsoft and the
[.NET runtime contributors](https://github.com/dotnet/runtime) under the MIT
license. The package includes LICENSE.TXT and THIRD-PARTY-NOTICES.TXT from
the resolved `runtime.win-x64.Microsoft.DotNet.ILCompiler` NuGet package under
`licenses/runtime.win-x64.microsoft.dotnet.ilcompiler/<version>/`.
See the [runtime source](https://github.com/dotnet/runtime/tree/v8.0.33)
for the .NET 8.0.33 components used with the pinned SDK.

## Photography renderer visibility

Adapted from [54yq / WILD_BLANK's GakuMotion fork](https://github.com/54yq/GakuMotion),
local 5.0.13 revision 83fe53e643cbc1e5bc51944b1e4bc345006a1aa6,
src/GkModelRendererMask.hpp and src/GkActorModelVisibility.hpp.
Copyright (c) 2026 GakuMotion Contributors, MIT (full text in root LICENSE).
src/plugin/GkPhotographyMask.inl uses the upstream formation registry and
scene handles and only changes Renderer.forceRenderingOff. No assets are included.

## Independent venue admission

Adapted from [54yq / WILD_BLANK's MIT Motion fork](https://github.com/54yq/GakuMotion),
5.0.14 local commit 341d646, include/GakuStageApi.h, src/GkStageLoadPolicy.hpp,
src/GkSceneOwnerRuntime.hpp and tests/test_stage_load_runtime.cpp. Copyright (c)
2026 GakuMotion Contributors, MIT (root LICENSE). Revalidate ownership and
mount status on fresh and cached observations without creating a rewrite receipt.
The independent x64 status layout references only the service ABI of
[54yq/GakuStage](https://github.com/54yq/GakuStage) caab7a6,
include/GakuStageApi.h (AGPL-3.0). No Stage implementation or binary is bundled.

## Optional capture service

The new MIT contract in `include/GakuStageCapture.h` defines
`gakustage.capture/v1` and `gakustage.capture/v2` for this client and [54yq/GakuStage](https://github.com/54yq/GakuStage).
The provider is part of GakuStage 2.2.0 (AGPL-3.0-only). The shared
header was developed with the Stage contributors for window capture,
clean output, and range export. See [GakuStage sources](https://github.com/54yq/GakuStage/tree/2.0).
The shared MIT header documents optional v2 commands `rangeSupport` and
`startRange` for continuous pre-roll without changing the ABI. We checked
`src/StageMovieSettings.hpp`, `src/StageMovie.hpp`, `src/StageOutputCamera.hpp` and `src/StagePhoto.hpp` for
parameter and session semantics. Motion implements its own UI and transport
and discovers the optional provider at runtime via GakuLoader. No Stage
implementation, assets, encoder libraries or executables are bundled with Motion.

## Photography scene actor labels

Motion independently reads the signed instance suffix written by
[54yq/GakuActors](https://github.com/54yq/GakuActors) (local baseline
ee4d5e1, src/NativeStaticFbx.inl) and follows the label convention used by
[54yq/GakuStage](https://github.com/54yq/GakuStage) (bf8df69,
frontend/stage-characters.js). Format reference only. No implementation,
assets or binaries from either project are included for this feature.

## Live player interaction reference

The transport interaction in frontend/src/motion/components/LiveClock.tsx and
src/plugin/GkLiveTransport.inl was implemented independently using Motion UI
components, the Motion player clock and the native Live observer. Interaction
reference only, [54yq/GakuStage](https://github.com/54yq/GakuStage) 1dcb06a
(AGPL-3.0), frontend/index.html and frontend/stage-console.js. No Stage UI
source, styles, artwork or binary were incorporated.

## GakuAudio v0.2.0

Copyright (c) 2026 GakuAudio Contributors. MIT.
https://github.com/crested-ezios/GakuAudio/tree/124cbfa7afbab2d3318e4244669f23dcc6f18c90

Motion embeds the engine, Media Foundation decoder, DSP graph, metadata reader,
miniaudio and stb_vorbis. The private adapter uses callbacks from GakuAudioPlugin.cpp.
See deps/GakuAudio/LICENSE and THIRD_PARTY_NOTICES.md (deps/GakuAudio in binary packages).

### GakuMotion 5.0.13 fork

[54yq (野生的空白) / GakuMotion](https://github.com/54yq/GakuMotion/tree/83fe53e643cbc1e5bc51944b1e4bc345006a1aa6), Copyright (c) 2026 GakuMotion Contributors. MIT, full terms in [LICENSE](LICENSE).
Adapted src/GkLiveWindLeasePolicy.hpp, GkLiveWindOverride.hpp, GkDofRenderGate.hpp, GkLiveAudio.hpp, GkCameraBridge.hpp, GkLiveAspectPreview.hpp, GakuMotion.hpp, GkCsharpImport.hpp and interop/GakuMotion.VmdImporter.Native/NativeExports.cs for beta scene ownership, camera effect gates, audio transport and validated per-slot source formation. The beta Web controls and paired arm-angle measurements are independently implemented.

The automatic visibility logic in src/plugin/GkPhotographyMask.inl adapts src/GkActorModelVisibility.hpp and src/GkModelRendererMask.hpp from the same 54yq 83fe53e MIT fork above, using beta actor identities, renderer fallback and restoration.

The same 54yq/GakuMotion 83fe53e MIT sources above supply src/GkSwingCheckpointReport.hpp (historical report parser) and the initialization pattern in src/GkMotionPlayer.hpp. Arm, clock, motion directory and placement controls adapt the behavior of src/GkWebPanelFork.inl, src/GakuMotion.hpp and src/GakuMotionPlugin.cpp using beta RPC, per-slot tracks and native graph leases. No game assets were imported.

src/GkLiveArmSnapshot.hpp is adapted from the same MIT fork and revision, using the current roster, actor graph status, bounded sampling and beta transform helpers.

## Optional VRify Live photo interoperability

The local build adapter `tools/prepare_vrify_photo_peer.py` targets
[crested-ezios/gakumas-VRify v1.2.1+gaku.2](https://github.com/crested-ezios/gakumas-VRify/tree/v1.2.1%2Bgaku.2)
by crested-ezios and the VRify contributors (GPL-3.0, see upstream LICENSE
and THIRD_PARTY_NOTICES.md for component terms). It modifies a clean source
copy of `src/vr/LivePause.cpp` and `src/host/GakuVrifyPlugin.cpp` to share
the automatic photo callback and clear registration at shutdown.
Run `python -B tools/prepare_vrify_photo_peer.py <clean-source-directory>`
before the upstream Plugin build. Keep the default DLL names.
The shared header is independently written. No VRify binary is bundled.
When distributing a modified VRify build, supply its complete corresponding
source, build scripts, modification notices and all applicable licenses.

## Live camera projection and render callbacks

Copyright (c) 2026 GakuMotion Contributors, MIT (see LICENSE).
[GakuMotion fork a1ee026](https://github.com/54yq/GakuMotion/tree/a1ee026c063e084d0ded5705935ef140add13a4f)
provides src/GkLiveAspectProjection.hpp and src/GkRenderEvents.hpp unchanged.
The render pairing and lens correction in src/plugin/GkLiveTransport.inl are
adapted from src/GkLiveAspectPreview.hpp for the beta Live lifecycle.
The Stage camera framing principle was checked independently, without importing Stage code.

GakuLoader contributors, MIT License. Public C ABI declarations from
[GakuLoader v1.2.1](https://github.com/Gaku-Mod-Tools/GakuLoader/tree/v1.2.1/include)
include GakuRenderCoordination.h (unchanged, via the fork above).
The MIT terms are reproduced below.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
