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

## 6. VTR 0.1.0: shaders, animations and saber colours

### Verified findings

| Topic | Finding | Evidence |
|---|---|---|
| How Vivify colours a custom saber | Every renderer of a map saber gets the game's saber colour written to `_Color` through a MaterialPropertyBlock; the trail is built with the saber colour | vivify-quest `src/VivifyObjectPrefabs.cpp` (`ApplyColorToRenderers`, `ApplySaberReplacementColor`, `InitFromSaber`) |
| ReeSabers model material | `MaterialSettings`: color, opacity, metallic, roughness, fresnel, env/reflection, renderQueue, `cullMode` (0 both sides, 1 back faces, 2 front faces), depthWrite, opaque; `TexturesSettings`: main, normal, glow, colour, metallic, roughness, opacity and reflection maps, `tilingLayout`, `uvScroll`, flipbook `animationLayout` | ReeSaber Studio templates and field help (community tool) |
| ReeSabers colour | `ColorOverride.colorSource` 0 custom, 1 game saber colour, 2 note colour, 3 opposite; `type` 0 Multiply, 1 Hue override, 2 Add, 3 Replace; `ForceColorOverride` locks a layer to the override | ReeSaber Studio |
| ReeSabers time-based motion | Groups (`reezonate.empty`) take `RotationSpeed` {x,y,z} degrees per second ("added in ReeSabers 0.4"); drivers take `valueType` 9 "Time loop" with colour/alpha/scale curves | ReeSaber Studio |
| Map colours | v2 difficulty `_customData._colorLeft/_colorRight`; v2 `_colorSchemes[].colorScheme.saberAColor/saberBColor` with `_beatmapColorSchemeIdx`; v4 `colorSchemes[]` hex strings with `beatmapColorSchemeIdx` | Beat Saber map formats |
| Runtime animation reading | Unity players cannot list an AnimationClip's curves, but `AnimationClip.SampleAnimation(GameObject, time)` applies them to any matching hierarchy | Unity API in bs-cordl 4008 |

### What 0.1.0 does

- **Materials:** every shader property is read on Quest (colours, floats, vectors, textures with tiling, render queue, keywords). `core/src/Materials.cpp` classifies the shader (lit, unlit, additive, transparent, custom) and maps metallic, smoothness → roughness, transparency (from `_SrcBlend/_DstBlend` and render queue), `_ZWrite`, `_Cull`, and the main, normal, emission (→ glow) and metallic maps with tiling. Each decision is reported. The map's shader code cannot run in ReeSabers, so a custom shader is always *approximated*.
- **Colours:** materials with `_Color` follow the game's saber colour (colour source 1), exactly as Vivify-Quest tints them. Materials without `_Color` keep their own colour (`_BaseColor`, `_TintColor`, ...) via `ForceColorOverride` with a white Multiply over the model colour. Map colour schemes, per-material colour behaviour and fixed colours are stored in the result (`colors` in `quest.json` and `provenance.json`) for the Color/Original exports of 0.4.0.
- **Animations:** clips on Animator and Animation components are sampled at 30 Hz on a VTR-built hierarchy of empty GameObjects (map components are never instantiated). `core/src/Animation.cpp` converts: steady single-axis spins → a group with `RotationSpeed` around the node's pivot; uniform scale loops and `_Color`-type loops → a Time-loop driver; linear texture-offset animation and shader scroll properties → `uvScroll`. Moving parts, wobbling rotation and other material values are reported *unsupported* and the rest of the saber still converts.

### Assumptions to verify in-game (0.1.0)

1. `RotationSpeed` is applied as degrees per second about the group's local axes (exact for single-axis spins, which is all VTR emits).
2. A Time-loop driver's value counts seconds within one loop, so VTR sets `valueTo` to the clip length and curve times in seconds.
3. `ColorOverride` hue/saturation/value are 0–1, and `ForceColorOverride` + Multiply by white leaves `MaterialSettings.color` visible.
4. `tilingLayout` z/w are the texture offset.
5. Texture ids are file names in the `.reesaber` `textures/` folder (as before).

## 7. Bundle sources (added within 0.1.0)

VTR now converts from whichever bundle a map has, in this order:

1. **Quest bundle in the song folder**: `bundleAndroid2021.vivify`, or any Unity bundle whose name contains "android" or "quest". This is also what the Vivify Quest converter (desktop app, Unity Editor package, CLI) writes beside the PC bundle (vivify-quest `converter/README.md`).
2. **Vivify-Quest's on-device conversion**: `ConvertedBundles/<prefix>/<prefix>_<hash>.vivify`; the older flat layout `ConvertedBundles/<prefix>_<hash>.vivify`; a `_replay` build only when nothing else exists.
3. **A Unity bundle with any other name** in the song folder (found by its `UnityFS` signature).
4. **The original PC bundle** (`bundleWindows2021.vivify`, then `bundleWindows2019.vivify`, then other Windows/standalone names), even if Vivify never converted it.

Bundles are found by content: only files starting with `UnityFS` count, so a `.vivify` file that is not a bundle is ignored. Bundles from sources 3 and 4 always go through VTR's private copy, which sets `m_TargetPlatform` to Android (13) in every serialized file. This is the same step as the Vivify converter's `--retarget-only` mode, which that project documents as producing a bundle Quest can load. VTR never renders map shaders, so the PC shader code left inside does not matter; geometry, material values and textures are read from the copy.

PC textures are block-compressed (BC1/BC3/BC4/BC5/BC6H/BC7), which Quest GPUs cannot sample. VTR decodes them on the CPU from the raw texture data, using vivify-quest's `TextureDecode` wrapper (TBRL, attributed) around the vendored `bcdec.h` (MIT/Unlicense, `core/third_party/`).

Not verified on a headset: that Unity 2021 on Quest loads a retargeted Windows bundle built with Unity 2019 or 2021 without crashing. VTR loads it with the same crash trail as before: a crash during "load bundle (readable copy)" turns off "Read unreadable meshes" on the next launch. PC bundles still get the retarget-only copy.

## 8. CPU bundle reader (0.1.0, round 4)

Every reported conversion crash happened while the map's bundle was loaded into the running game: a PC bundle retargeted to Android, whose shaders Unity on Quest cannot run. VTR no longer loads map bundles into Unity. `core/src/UnityAssets.inl` reads UnityFS bundles through their type trees (Unity's common-string table from UnityPy, MIT), decompressing only the blocks it reads, and `core/src/BundleSaber.cpp` builds the `SaberSource` from it: prefab hierarchy, MeshFilter/SkinnedMeshRenderer meshes (vertex streams in every vertex format, 16/32-bit indices, base vertex, quads, compressed meshes), Unity's built-in primitive meshes (rebuilt), materials from `m_SavedProperties` with shader property types, defaults and queue from the shader's parsed form, textures (`core/src/TextureFormats.cpp`: uncompressed, BC via bcdec, ETC/ETC2/EAC, ASTC and crunch via texture2ddecoder, MIT / zlib, `core/third_party/texture2ddecoder/`), and animation clips (mecanim streamed/dense/constant curves and legacy keyframes; material bindings are `crc32(property) & 0x0FFFFFFF` with the component in the top 4 bits).

**Why trails came out default:** on Quest a PC shader is replaced by Unity's error shader, which reports no properties, so trail textures and colours were never seen. Reading `m_SavedProperties` fixes that. Separately, VTR checks the shader's compiled programs for a vertex `COLOR` input (`ShaderReadsVertexColor`): Beat Saber passes the saber colour to trails as vertex colour and Vivify-Quest writes it to `_Color`, so a trail shader using neither draws its own colour, which VTR forces with a ReeSabers Replace colour override (hue/saturation/value from the trail's own colour property). Unverified in ReeSabers on Quest.

**Verification:** `vtr-parity extract <map> <out>` runs the same reader and converter on a map folder. Of 61 BeatSaver Vivify maps, the 16 that assign a saber and ship a bundle all converted; all 117 saber parts matched UnityPy exactly (vertex/triangle counts, transformed positions), and every embedded texture matched UnityPy's decode (DXT1, ETC1, RGBA32, crunched DXT1/DXT5/ETC). ASTC is decoded but no sampled map used it. Map files were not added to the repository (copyright); the committed tests use synthetic bundles.

## 9. Trail and orientation fixes, dev build (0.1.0, round 5)

In-game feedback: trails were solid white sheets, textures looked wrong, models were upside down. Sources for the fixes, none authoritative (ReeSabers is closed source): two presets exported by ReeSabers itself (iza-ttv/ReeSabers-presets) keep the trail mask colour curves' alpha at 0, and asdodod/saber-preset-converter's preview reads that alpha as glow, opacity from `alphaOverValue`, and maps trail UVs as U across the width, V along the length (Beat Saber's are the other way). The ReeSabers 0.3.17 changelog adds trail textures with an opacity mask. VTR now writes glow 0, a length fade for untextured trails, a brightness-derived alpha and an opacity texture for additive-style trail textures, re-lays trail textures for the swapped axes, and turns the whole saber 180 degrees around Z (the manual fix players used). Each change is a Config/Export setting so a wrong guess can be undone in-game.

The dev build is the same mod compiled with `VTR_BUILD_CHANNEL=dev` (`.github/workflows/dev.yml`), published as the rolling `dev` pre-release with `dev.json` (`vtr-nightly/1` plus channel, branch and subject). Its Developer section reads it through the same checked install path as the nightly updater (`RunBuildUpdate`).

## 10. VTR 0.2.0: Vivify Notes -> Reenotes

**Target, verified with the user:** a web search found no separate "Reenotes" project; the user confirmed the target is ReeSabers 0.4's own Note and Bomb presets ([BeatLeader announcement](https://www.patreon.com/beatleader/posts/ree-notes-174594350)). VTR writes them through the same ReeSabers adapter as sabers, as a separate job and separate packages, and does not invent a Reenotes schema.

**Format (ReeSaber Studio, community, not authoritative):** a notes preset has `RootSettings.Type` 7 and one root per part: 7 body (shown on every note), 8 arrow, 9 dot, 10 chain head, 11 chain link, 13 chain tail; a bomb preset has type 12. Each part sits at the note's centre. The validator now accepts these roots and refuses parts in the wrong preset type.

**Source:** Vivify's `AssignObjectPrefab` assigns `colorNotes.asset` (notes with a direction), `colorNotes.anyDirectionAsset` (dot notes), `burstSliders.asset` (chain heads), `burstSliderElements.asset` (chain links) and `bombNotes.asset`, each optionally on a track and with a `debrisAsset`. Vivify replaces the whole note with the prefab, so VTR leaves ReeSabers' body part empty and puts the arrow prefab in the arrow part (and the dot part when no dot prefab is given), the dot prefab in the dot part, chain heads in the head part and chain links in both the link and tail parts. Parts Vivify tints through `_Color` use ReeSabers colour source 2 (note colour). Debris and per-track styles cannot be expressed in ReeSabers and are reported.

**Checked off-device:** of the 61 BeatSaver Vivify maps used for 0.1.0, all 27 that assign note prefabs converted their notes into valid Notes/Bomb packages (`vtr-parity extract`). Owed in game: N1 to N4 in VERIFICATION.md, in particular the note size and orientation.

