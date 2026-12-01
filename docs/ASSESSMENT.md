# VTR implementation assessment (0.0.1 and 0.0.2)

What was verified before building, what is still uncertain, and the decisions that follow from it. Evidence is linked so each claim can be rechecked against newer versions.

## 1. Repository state at the start

The repository held only `.plan/ROADMAP.md`, `.plan/CLAUDE_PROMPT.md`, an empty `README.md` and `LICENSE`: no build system, sources, tests or CI. The build setup was therefore taken from the upstream Quest project VTR depends on, [trail-b1az3r/vivify-quest](https://github.com/trail-b1az3r/vivify-quest) (0.16.7): qpm, Scotland2, NDK r27, beatsaber-hook 6.4.2, bs-cordl 4008, BSML 0.4.55, custom-types 0.18.4, SongCore 1.1.26, web-utils 0.6.8 and paper2_scotland2 4.7.0, all for Beat Saber `1.40.8_7379`.

## 2. Verified findings

| Topic | Finding | Evidence |
|---|---|---|
| Vivify-Quest mod id/version | id `vivify`, version 0.16.7, `packageVersion` 1.40.8_7379 | `mod.json`, `qpm.json` in vivify-quest |
| Custom saber source | The `AssignObjectPrefab` custom event's `saber` object: `type` (Left/Right/Both, SaberA/SaberB), `asset`, `trailAsset`, `trailTopPos`, `trailBottomPos`, `trailDuration`, `trailSamplingFrequency`, `trailGranularity`; `loadMode: "Additive"` keeps the original | `src/VivifyObjectPrefabs.cpp` (`HandleAssignObjectPrefab`) |
| Quest bundle in a song folder | `bundleAndroid2021.vivify`; PC bundles `bundleWindows2021.vivify` / `bundleWindows2019.vivify` | `include/VivifyTypes.hpp` (`kBundleFile`), `src/VivifyAssets.cpp` |
| Bundles Vivify converted on device | `/sdcard/ModData/com.beatgames.beatsaber/Mods/Vivify/ConvertedBundles/<prefix>/<prefix>_<hash>.vivify`, `<prefix>` = song folder reduced to `[A-Za-z0-9_-]`, max 48 chars; derived builds add `.eye-left.vivify` etc. | `src/VivifyAssets.cpp` (`ConvertedBundleCacheDir`, cache-path builder) |
| Map enumeration | SongCore's `GetRootCustomLevelPaths()` and `GetRootCustomWIPLevelPaths()` | `src/VivifyAssets.cpp` (`CollectCustomLevelDirectories`) |
| Reading meshes at runtime | `Mesh.isReadable` must be true; Vivify reports and skips meshes that are not | `src/VivifyLoweredGeometry.cpp` |
| ReeSabers Quest preset folder | `/sdcard/ModData/com.beatgames.beatsaber/Mods/ReeSabers/Presets/` | `fileCopies` in the preset QMODs of [SyncBS/SY-Sabers](https://github.com/SyncBS/SY-Sabers) |
| ReeSabers preset JSON (0.3.x) | `ModVersion`, `Version` 1, `LocalTransform`, `Modules[]` of `{ModuleId, Version, Config, Children}`; module ids `reezonate.blur-saber`, `reezonate.simple-trail`, `reezonate.sparks-vfx`; `BinaryAssets {Textures, Geometry}` | real exports, ModVersion 0.3.9 (SY-Sabers) and 0.3.18 ([iza-ttv/ReeSabers-presets](https://github.com/iza-ttv/ReeSabers-presets)) |
| `reezonate.simple-trail` | `MeshSettings {TrailLength, HorizontalResolution, VerticalResolution}`, `MaterialSettings {trailType, materialType, mappingType, offset, width, distortionMultiplier, generalSettings{customTextureId, blendingMode, renderQueue, ...}, maskSettings}` | same exports |
| ReeSabers 0.4 package layout | `Version` 2, `RootSettings.Type` (0 saber, 7 notes, 12 bomb), `Roots[]`, `reezonate.custom-model` with `MeshSettings.modelId` naming a `.glb` under `geometry/` in a stored-zip `.reesaber` file next to `preset.json` | [ReeSaber Studio](https://spanky3651.github.io/ReeSaber-Studio/) exporter (community tool, **not** authoritative) |
| Trail semantics in Studio | `trailType` 0 tip / 1 full blade; `offset` = position on blade (1 = tip); `width` = share of the blade from the tip down; `blendingMode` 0 additive / 1 normal / 2 multiply | ReeSaber Studio field help |

## 3. Uncertainties and blockers (not resolved here)

1. **ReeSabers 0.4 package format on Quest.** The `.reesaber` + `reezonate.custom-model` layout comes from a community editor. No VTR-written preset has been loaded by a real ReeSabers 0.4.0+ on Quest yet. `vtr::reesabers::kFormatVerifiedInGame` is `false`. All ReeSabers serialisation sits in `core/src/ReeSabers.cpp`, so a correction stays in one file.
2. **Restartless try-on.** ReeSabers is closed source and documents no in-session reload API. VTR installs the preset atomically, never changes the active preset (so the current saber stays as it was), rolls back on failure, and tells the player to pick the preset in ReeSabers. It does **not** claim that ReeSabers picks up new presets without a restart. This must be checked in-game (docs/VERIFICATION.md item R3).
3. **ReeSabers' mod id.** It is not documented. VTR treats any loaded mod whose id contains `reesaber` as ReeSabers and reports which id it found. Confirm on a real install.
4. **Unit equivalence for trails.** VTR maps `trailDuration` (seconds) to `TrailLength` 1:1 and treats 1 m along the saber as one ReeSabers blade length for `offset`/`width`. Both are marked *approximated* in every report until checked in-game.
5. **Unreadable meshes (fixed after the first in-game test).** Map bundles almost never have Read/Write enabled on meshes, so Unity refused to give VTR their vertices and every map ended up "trail only". VTR now writes a temporary, VTR-owned, uncompressed copy of the bundle (`core/src/UnityBundle.cpp`) in which each Mesh's `m_IsReadable` byte is set in place, found through the bundle's type trees (the technique Vivify-Quest uses for textures; its LZ4/LZMA decoders are reused under the TBRL with attribution). Only that byte changes; the map's file is only read and the copy is deleted after the prefab is read. Limits: bundles without type trees cannot be patched safely (reported), and if Vivify still has the original bundle loaded, Unity refuses the copy (reported; restart and convert before playing the map).
   **Textures:** model and trail main textures are now read back through the GPU (blit to a render texture, `ReadPixels`, PNG), which works for compressed and non-readable textures, capped at 1024 px, and embedded as `textures/<id>.png` referenced by `mainTextureId` / `customTextureId` (ReeSaber Studio's layout, unverified in ReeSabers on Quest). Custom shader effects (UV animation, gradients computed in the shader) are still not reproduced.
6. **Polygon vs triangle setting.** No Beat Saber Quest mod setting for this preference was found to follow, so VTR provides its own clearly labelled fallback toggle (roadmap's allowed fallback).
7. **Progress bar angle.** "Angled downward by ~26.5°" is implemented as a 26.5° pitch about the bar's horizontal axis, so the raised bar faces down toward the player. If a 2D slant (rotation in the panel plane) was meant, change `kProgressBarPitchDegrees` and the axis in `src/UI.cpp`; it is one line.
8. **BeatSaver and linked GitHub sources.** The multi-source pipeline (roadmap §3) is not part of the 0.0.1/0.0.2 scope bullets and is **not implemented**. VTR 0.0.x converts from the installed Quest bundle only, records this in each provenance file (`"beatsaver": "not-used"`), and makes no network requests for maps. The provenance format is ready to take further sources.
9. **Reenotes (0.2.0)** is out of scope here and unresolved, as the roadmap requires.

## 4. Architecture as built

```
core/      platform-independent C++20, no Unity: JSON, path safety, map indexer,
           SaberSource model, glTF writer, stored zip, ReeSabers adapter (+ trail
           conversion), metrics, converter, OutputStore (staging/ownership/rollback)
src/       Quest mod: environment gate, bundle extractor (Unity API), preview,
           controller (async jobs), BSML menu, update check
host/      Linux/macOS build of core + unit tests + vtr-parity (testing only)
cli/       vtr-parity: runs fixtures, compares with expected and Quest results
fixtures/  synthetic parity cases (scripts/make_fixtures.py)
```

The Quest mod and the CLI call the same `vtr::Convert()` on the same `vtr::SaberSource`. After each conversion the mod writes `saber_source.json`, `quest.json` and `provenance.json` to `/sdcard/ModData/com.beatgames.beatsaber/Mods/VTR/results/<map>/`. Copying that folder into `fixtures/<case>/` (plus the map's `Info.dat` and difficulty files) turns a real map into a parity case. Floating-point contraction is disabled in `core/` so ARM64 and x86-64 produce identical bytes.

## 5. Scope delivered per milestone

**0.0.1:** dependency and version gate (1.40.8 only; Vivify-Quest and ReeSabers detection), indexing of installed Vivify maps (v2/v3/v4 map formats, Quest and Vivify-converted bundles), eligibility with reasons, prefab mesh extraction without instantiation, conversion to `reezonate.custom-model` modules with glTF geometry, validation, the three-column menu with every placement rule, a rotating preview of the converted geometry, shader/triangle/polygon/FPS-estimate statistics with N/A, errors vs warnings, staged and owned installation with rollback.

**0.0.2:** trail detection (per hand), conversion to `reezonate.simple-trail` (duration, granularity, span, x/y offset, blending), and a per-property report: converted, approximated, skipped or unsupported. Model-only conversion stays available (trail toggle; trail-less maps).

Neither milestone is *done* by the roadmap's definition until the in-game checks in `docs/VERIFICATION.md` pass on a Quest with Beat Saber 1.40.8.
