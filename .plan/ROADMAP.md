# VTR — Vivify to Reesabers Roadmap

> **Planning specification only.** This document is for a future coding agent (Claude or another agent). Do not begin implementation merely because this roadmap exists.
>
> **Project/mod name:** VTR (Vivify to Reesabers).
>
> **Product goal:** Let players use their existing Vivify installation to find installed maps with custom sabers, convert supported content into Reesabers-compatible presets, preview the result, and try it in-game without restarting Beat Saber.
>
> **Dependency floor:** Reesabers 0.4.0 or newer. Reesabers 0.4.0 is a dependency requirement, not a VTR milestone.
>
> **Closed-source integration constraint:** Reesabers is closed source. VTR must integrate only through verified public/documented behavior, supported user-facing import/export paths, and formats demonstrated by real exported presets. Do not assume a public runtime API or invent a preset schema. Community tools and sample presets are investigative references, not authoritative specifications.

## 1. Non-negotiable compatibility policy

- VTR versions **0.0.1 through 0.4.x support Beat Saber 1.40.8 only**.
- **VTR 0.5.0** continues to support Beat Saber **1.40.8** and adds support for **1.45.3**. It must not drop 1.40.8 when adding 1.45.3.
- Do not advertise, build, or silently attempt support for other Beat Saber versions unless a later roadmap change explicitly adds them.
- Detect the running game version at startup and show a clear compatibility error for unsupported versions. Do not proceed with scanning, conversion, export, or live application when the runtime is unsupported.
- Keep version-specific game integration behind compatibility adapters so adding 1.45.3 does not destabilize the 1.40.8 implementation.
- Require Reesabers 0.4.0 or newer. Detect its installed version and use only verified, supported preset schemas/APIs.
- Never confuse Reesabers' version with VTR's own project version.

## 2. Research findings and integration constraints

The following public resources were reviewed and should guide implementation. Their claims must be rechecked against the exact installed versions during development.

| Resource | What it establishes | How VTR should use it |
|---|---|---|
| [BeatLeader ReeSabers documentation](https://beatleader.wiki/en/reesabers/start) | ReeSabers has presets/configs, modules, saber preview, per-preset base colors, color syncing, stacked presets, and real-time drivers. | Treat these as documented product concepts. Confirm the current Quest-specific workflow and exact supported import/install process. |
| [ReeSaber Studio](https://spanky3651.github.io/ReeSaber-Studio/) | Community editor exposes a 3D preview, live JSON, validation, module editing, note/bomb editing, and import/export workflows. | Use as a research and fixture-generation aid. Its output is not an official schema contract; validate every generated file with the real ReeSabers version. |
| [Community ReeSabers preset examples](https://github.com/iza-ttv/ReeSabers-presets) and [SY-Sabers](https://github.com/SyncBS/SY-Sabers) | Public exported preset examples exist. | Inspect real files to learn observable structure and asset packaging. Treat them as version-specific samples, not a complete specification. |
| [Rayla's Vivify-Quest repository](https://github.com/trail-b1az3r/vivify-quest) | This is the required upstream project for VTR integration. Its current source identifies version 0.16.7 and Beat Saber 1.40.8, describes fixes for custom sabers, invisible notes and arcs, and includes an on-device PC-to-Android Unity AssetBundle retargeting converter. Source hooks include saber model tracking, note-controller initialization, and map-prefab assignment paths. | Treat this repository as the implementation source of truth, not another Vivify fork. Inspect its actual current code and release when building VTR's map discovery/conversion pipeline. Reuse its documented/runtime bundle behavior where appropriate; do not assume it exposes a stable public VTR API. |
| [BSMG Custom Sabers guide](https://bsmg.wiki/models/custom-sabers.html) | Quest and PC saber assets are platform-specific and not interchangeable. | Keep VTR's Quest asset pipeline platform-aware; do not feed PC-only formats into the Quest converter. |
| [BSMG PC mod development guide](https://bsmg.wiki/modding/pc/) | PC mod UI and dependency patterns are distinct from Quest native mod development. | Use only as general modding background; do not copy PC-only BSIPA/BSML assumptions into the Quest implementation. |
| [BeatLeader announcement for ReeSabers 0.4.0](https://www.patreon.com/beatleader/posts/ree-notes-174594350) | ReeSabers 0.4.0 introduced Note and Bomb root types, a built-in ReeNote preset, Anchors, note drivers, and Quest 1.45.3 support. | This is strong evidence that note conversion should investigate ReeSabers' native note/bomb preset system. It does not by itself prove the exact schema or that VTR can hot-load those presets. |

### Critical note terminology check

The public ReeSabers 0.4.0 announcement documents **Note** and **Bomb** root types and a built-in **ReeNote** preset. The roadmap's requested milestone name is **Vivify Notes → Reenotes**. Before implementing VTR 0.2.0, determine whether “Reenotes” means ReeSabers' native Note/Bomb/ Reenote preset system or a separate mod/project. Do not silently rename the requested target or assume these are the same thing. Record the verified target and its actual format/API in the implementation assessment.

### Closed-source integration rules

- Do not expect access to ReeSabers source code or private implementation details.
- Prefer its documented in-game editor, supported import/export workflow, and any officially documented external editor/format.
- Use ReeSaber Studio and community preset repositories to inspect examples and generate test fixtures, but never treat their validator as a replacement for validation by the actual installed ReeSabers version.
- Verify whether Quest supports the same preset file format and import path as PC. Do not infer Quest behavior from PC-only editor features.
- Confirm whether there is a supported way to refresh/reload a preset during the current session. If none is documented or experimentally verified, report that as a blocker/limitation; do not fabricate a hot-reload API.
- Keep all Reesabers-specific serialization and installation logic behind one adapter so format changes do not contaminate converters.

## 3. Multi-source map acquisition and conversion validation

**Hard requirement for the in-game mod: all VTR conversion and asset processing inside Beat Saber MUST execute locally on the Quest.** This includes discovery, archive extraction, parsing, asset inspection, source merging, conflict resolution, conversion, validation, preview-data generation, caching, and export processing. The in-game mod has no cloud converter, remote worker, PC companion dependency, or server-side asset processing. The Quest may make ordinary HTTPS requests to download map archives or source files from BeatSaver and an optional linked GitHub repository; those services are download sources only. Downloaded bytes are processed on the Quest after receipt. No map files, bundles, extracted assets, or conversion data may be uploaded.

**Unix headless CLI — testing utility only:** VTR may include a command-line test harness for Unix-based operating systems (Linux/macOS). Its sole purpose is to run conversion test cases, measure conversion success, and compare output/results against the actual Quest implementation to verify parity. It is not a VTR product, milestone, release, alternate converter, or supported user-facing conversion path. It must not become the source of truth or cause production conversion to move off Quest. Prefer shared, platform-independent conversion logic where technically possible; where Quest-specific behavior cannot be shared, the CLI must act as a test/reference harness and report differences rather than silently define expected runtime behavior. Tests must distinguish successful asset conversion from verified in-game compatibility.

VTR must build each map's conversion input from every relevant source that is available. Do not treat the installed Vivify bundle as the only possible source of map assets.

### Required source inputs for the Quest mod

1. **Installed Vivify converted bundle (primary local source):** discover and read the Android/Quest-ready bundle produced or used by the user's installed Vivify-Quest setup. Reuse the converted bundle as the local baseline because it reflects the bundle Vivify can load on Quest. Never modify the original bundle in place.
2. **BeatSaver map files (additional source):** retrieve the map's available downloadable files using its BeatSaver identity/metadata when available. Inspect the package for source assets, map metadata, custom-saber references, converter bundles, and files absent from the local converted bundle. Do not assume every map has every file or that BeatSaver's package contains the original authoring project.
3. **Associated GitHub repository (optional additional source):** when map metadata, author information, documentation, or a verified link identifies a relevant GitHub repository, inspect and retrieve useful source assets. This source is optional: many maps will not have a GitHub repository. Never guess repository names or scrape unrelated repositories based only on similar titles.

### Source resolution and merge rules

- Treat the three inputs as complementary sources, not mutually exclusive alternatives. Use all sources that are available for the selected map.
- Build a per-map staging workspace in VTR's app-private storage on the Quest. Keep each source's files isolated until they have been validated and indexed.
- Record provenance for every discovered asset: source kind, source URL or local origin, map/version identity, original relative path, content hash, and selected/ignored/conflicting status.
- Prefer the installed Vivify-converted bundle for the exact Quest-ready runtime representation when it contains the required asset. Use BeatSaver files to recover additional source assets and references that the converted bundle omits. Use a linked GitHub repository for additional authoring/source files when available and relevant.
- Do not blindly overwrite same-path files. Compare hashes, metadata, references, and platform/build target. Resolve conflicts deterministically and report ambiguous conflicts rather than silently choosing an arbitrary copy.
- Preserve original paths and maintain a manifest mapping source paths to normalized staging paths and final converted outputs.
- Validate all downloaded archives and paths locally on the Quest against traversal, symlink, decompression-bomb, oversized-file, and malformed-archive risks. Enforce bounded download sizes/timeouts and clean up incomplete downloads.
- Cache source downloads and all intermediate conversion artifacts locally on the Quest by stable map/version identity and content hash. Revalidate cache metadata; do not reuse stale files for a different map revision.
- If BeatSaver is unavailable or has no downloadable file, continue with the installed bundle. If no GitHub repository is linked, skip that source without treating it as an error. If one source fails, preserve usable data from the others and show a partial-source warning.
- Never upload user maps or extracted assets to an external service. Never modify, move, rename, or delete the user's installed source maps or Vivify files.
- The final on-device converter must receive a validated, merged asset view plus its provenance manifest, not an untracked pile of files. Conversion must continue to work offline from cached/local inputs; internet is needed only to fetch sources that are not already present.

### Conversion validation and parity testing

- The Unix headless CLI is only a testing utility. It runs test fixtures and comparison cases to measure conversion success and parity with the Quest C++ mod.
- It must not be assigned a VTR version, appear in the release sequence, or be treated as an independently shippable converter.
- Use the same conversion test fixtures, input manifests, and expected-output definitions for CLI and Quest tests wherever possible.
- Compare normalized outputs and structured diagnostics, accounting explicitly for platform-specific/runtime-only behavior rather than requiring byte-for-byte equality where that is not meaningful.
- Report success rates, unsupported assets, missing assets, conflicts, output differences, and regression results. A CLI pass is not proof that a preset loads or behaves correctly in Beat Saber; Quest runtime tests remain authoritative.
- The production converter and all actual in-game conversion remain in the Quest C++ mod.

## 4. Product behavior

VTR is an in-game converter and preview tool, not a replacement for Vivify. It reads the player's existing installed Vivify maps and assets. The player should be able to:

1. Open VTR's dedicated in-game menu.
2. Index installed maps and identify maps that use converter bundles and custom sabers.
3. Browse and select an eligible map using a selection experience inspired by Vivify's map-selection UI.
4. Convert supported saber content.
5. Inspect the converted output in a live 3D preview.
6. Apply/try the converted saber in the current game session without restarting Beat Saber.
7. In VTR 0.4.0+, export either the color-customized variant or the original-style variant.
8. Read errors, warnings, conversion counts, and compatibility information in the UI.

Use the player's existing Vivify installation. Do not require another map download, upload map data externally, or modify original map files.

## 5. Versioned roadmap

These are VTR project milestones. They are not Reesabers version numbers.

### VTR 0.0.1 — Core saber conversion and in-game menu foundation

**Scope:** Support Beat Saber 1.40.8 only. Require Reesabers 0.4.0+.

- Establish the mod framework, dependency detection, runtime version gate, and safe conversion workspace.
- Discover installed Vivify maps and their converter bundles.
- Detect maps that contain custom saber assets; do not mark unrelated maps as eligible.
- Parse and validate the first verified custom saber model formats.
- Convert supported custom saber models into a valid Reesabers preset.
- Add the dedicated VTR in-game menu. The menu should follow the general interaction and visual conventions of Beat Saber mod menus such as Better Song Search, Replay, and Graphics Tweaks. Reuse the game's established menu patterns rather than inventing a detached desktop-style interface.
- The menu's core three-column composition must be present:
  - **Left column:** Config, Export Settings (the panel can exist in 0.0.1 even if advanced export modes arrive in 0.4.0), and Errors (show this section only when errors exist; warnings may also be listed).
  - **Middle column:** Vivify-style map selection list; Index button; Convert button.
  - **Right column:** Output/preview panel with a slowly rotating converted 3D saber model and the available output statistics.
- The **Index** action scans installed maps for converter bundles and custom saber usage, then populates the selectable map list. Show indexing state and useful empty/error states.
- The **Convert** action converts the currently selected eligible map. Disable it when no valid map is selected or a blocking error exists.
- Place the VTR version number above the middle selection menu. If a newer VTR release is available, render the version number red and show an Upgrade button beside it. Do not interrupt gameplay with an automatic update.
- Place the conversion progress bar above the middle selection menu, outside the menu panel, visually angled downward by approximately **26.5 degrees**. It should be higher than (not embedded inside) the selection panel. Keep the progress indicator readable and ensure its animation represents actual scan/conversion stages.
- Place the currently installed **Vivify-Quest version** below the middle selection menu.
- Display clear loading, indexing, converting, success, partial-success, and failure states.
- Ensure the menu can be opened and closed using normal in-game menu conventions.

**Output panel requirements introduced in 0.0.1**
- Render the converted 3D model and rotate it slowly for inspection.
- Show converted saber shader count.
- Show mesh complexity as either polygon count or triangle count. The active display mode must follow the user's corresponding Beat Saber mod setting; do not invent a separate conflicting setting. If the game/mod settings do not expose a reliable preference, provide a clearly labeled VTR fallback toggle.
- Show an estimated FPS/performance impact value. Label it as an estimate, explain its assumptions in a tooltip/help text, and never present it as a guaranteed live FPS measurement.
- Show unavailable metrics as “N/A” rather than fabricated numbers.

**Live try-on requirement**
- A user must be able to try a successfully converted saber during the same Beat Saber session. Restarting the game must not be required.
- Investigate and use the supported runtime reload/apply path exposed by Reesabers or the game. If the target API does not support safe hot application, implement a safe in-session refresh mechanism and document its limits; do not claim restartless support until verified in-game.
- Keep the current active saber/preset recoverable if applying a new result fails.

**Acceptance criteria**
- On Beat Saber 1.40.8, the player can index installed Vivify maps, select an eligible custom-saber map, convert a supported model, preview it, and try it without restarting.
- The full menu layout and all specified placement relationships are present.
- Original map and Vivify files remain unchanged.
- Missing or unsupported content yields actionable errors and no broken preset.

### VTR 0.0.2 — Trails

**Scope:** Still Beat Saber 1.40.8 only; retain the 0.0.1 menu and workflow.

- Detect trail definitions and assets associated with the selected saber.
- Convert supported trail geometry, textures, color, lifetime, width, timing, and other properties where Reesabers provides a verified equivalent.
- Preserve model-only conversion when trail conversion is unsupported.
- Report each converted, approximated, skipped, or unsupported trail property.
- Keep the same in-game menu, output preview, progress indicator, version/update display, Vivify-Quest version display, and restartless try-on behavior.
- Validate trail rendering and performance in-game.

### VTR 0.1.0 — Shaders, animations, and saber colors

**Scope:** Still Beat Saber 1.40.8 only.

- Detect shader/material types and properties used by the selected saber assets.
- Convert verified shader/material equivalents and required textures.
- Use documented fallbacks for unsupported shaders and disclose each fallback.
- Convert supported transform, rotation, scale, and material animations, including timing, looping, interpolation, and coordinate conventions.
- Detect source colors, gradients, palettes, and left/right saber color data.
- Preserve original map/saber color information in the conversion result so later export modes can choose the intended color behavior.
- Keep partial conversion possible when one shader or animation track is unsupported.
- Expand preview statistics to reflect the converted output accurately.

### VTR 0.2.0 — Vivify Notes → Reenotes

**Scope:** Still Beat Saber 1.40.8 only.

**This milestone is specifically Vivify Notes → Reenotes. It is not a generic notes feature. Public ReeSabers 0.4.0 information documents Note and Bomb root types plus a built-in ReeNote preset; investigate whether that is the intended Reenotes target or whether Reenotes is a separate dependency. Do not conflate the names without verification.**

- Verify what the user means by Reenotes: inspect the actual separate project if one exists; otherwise verify the ReeSabers 0.4.0+ Note/Bomb roots, built-in ReeNote preset, Anchors, and note drivers using public documentation and real editor exports.
- Detect note-related content and customization in installed Vivify maps and Android converter bundles. Rayla's Vivify-Quest source is materially different from the other fork previously inspected: its mod metadata describes fixes for custom sabers, invisible notes and invisible arcs; its hooks track saber models and apply note prefabs, and its runtime includes visual-replacement handling. VTR must inspect these actual code paths and the exact installed version rather than treating Vivify as lacking saber/note visuals. This does not automatically mean every map-authored custom saber/note feature is supported or exportable to ReeSabers.
- Convert supported Vivify note content into the verified target format and behavior. If the target is ReeSabers' native note system, call that out explicitly in code/docs rather than inventing a separate Reenotes schema.
- Preserve the distinction between map-authored note data and global/game-level settings.
- Do not modify the original beatmap or its gameplay data.
- Report unsupported note effects and dependencies without claiming they were converted.
- Keep the saber conversion and Reesabers preset path independent from the Vivify-to-Reenotes path. A failure in note conversion must not corrupt a saber preset.

**Acceptance criteria**
- Supported Vivify note content is converted into valid output for the verified Reenotes target (including ReeSabers Note/Bomb roots only if confirmed to be the intended target) and verified in-game.
- The original map remains untouched.
- Missing target mod/dependency, unsupported versions, or unsupported note features produce clear diagnostics.
- Saber conversion remains usable if note conversion is unavailable or fails.

### VTR 0.3.0 — Optimization only

**Scope:** Still Beat Saber 1.40.8 only.

**This milestone is exclusively for optimization. Do not introduce new conversion features, export modes, game-version support, or user-facing feature scope in 0.3.0.**

- Profile map indexing, asset discovery, parsing, conversion, preview rendering, and runtime application.
- Reduce allocations, redundant parsing, unnecessary file I/O, duplicate asset processing, and avoidable main-thread work.
- Cache safe reusable scan/conversion metadata with correct invalidation when source files or settings change.
- Move expensive work off the game/UI thread where the mod framework permits.
- Improve preview rendering cost and avoid needless model/material rebuilds.
- Optimize memory use and temporary workspace cleanup.
- Preserve output correctness and deterministic conversion results.
- Add performance benchmarks and regression tests comparing before/after behavior.
- Do not reduce visual fidelity or silently skip conversion work merely to improve benchmark numbers.

**Acceptance criteria**
- Measurable performance and/or memory improvements are documented against a baseline.
- No regressions in converted model, trail, shader, animation, color, or Reenotes output.
- No new feature scope is added to this milestone.

### VTR 0.4.0 — Exporting and dual output variants

**Scope:** Still Beat Saber 1.40.8 only.

Add user-controlled exporting with two distinct output types:

1. **Color version:** Export a version using custom colors, including colors explicitly customized by the user and/or the colors originally present in or used by the source map. Preserve the source-map color choices when the user chooses that behavior. Do not assume every map has custom colors.
2. **Original version:** Export the original-style converted version without applying VTR's custom color variant. Preserve the source appearance/color behavior as closely as the target format allows.

- Add export settings to the left-side menu panel.
- Let the user choose the export type explicitly; explain the difference between Color and Original in the UI.
- Allow the color version to use user-customized colors or the original colors/palette that the map used, with a clear setting for which source is used.
- Keep the two variants distinguishable in filenames/preset names and provenance metadata.
- Do not overwrite one variant when exporting the other.
- Validate each exported output before writing it to the final destination.
- Show export progress and a completion/error report in the menu.
- Ensure exported presets remain compatible with Reesabers 0.4.0+.
- Preserve the restartless in-session preview/try-on workflow; exporting must not be required just to test a converted saber.

**Acceptance criteria**
- The user can export both Color and Original variants from the same successful conversion.
- The Color variant uses the selected custom or map-original color source.
- The Original variant remains separately identifiable and does not accidentally inherit VTR custom color overrides.
- Exporting either variant does not mutate source maps or overwrite unrelated presets.

### VTR 0.5.0 — Add Beat Saber 1.45.3 support

**Scope:** Support both Beat Saber **1.40.8 and 1.45.3**. 1.40.8 support must remain.

- Add a verified 1.45.3 compatibility adapter for the mod framework, game APIs, UI integration, asset loading, and Reesabers interaction as required.
- Retain and test the 1.40.8 adapter and all existing functionality.
- Detect the running game version and select the correct adapter.
- Keep unsupported versions blocked with a clear compatibility message.
- Verify VTR's menu, indexing, conversion, 3D preview, hot application, Reenotes path, optimization behavior, and both export variants on each supported game version.
- Do not implement 1.45.3 by changing shared code in a way that breaks 1.40.8. Isolate version-specific differences and test both targets in CI or an equivalent repeatable environment.

**Acceptance criteria**
- VTR 0.5.0 works on Beat Saber 1.40.8 and 1.45.3.
- Existing 1.40.8 behavior is preserved.
- 1.45.3 support is verified in-game rather than inferred from successful compilation.

## 6. Detailed menu specification

The VTR menu is an in-game Beat Saber mod menu, using familiar interaction patterns from Better Song Search, Replay, and Graphics Tweaks. Treat those mods as UI references for the type of menu and interaction, not as permission to copy their code or assets.

### Overall composition

Use a three-column layout: left controls, middle map selection/actions, right output preview. The menu should feel native to Beat Saber's mod UI and remain legible in VR.

**Above the middle selection panel (outside the panel):**
1. VTR version number at the highest position.
2. If an update is available, make the displayed version number red and show an Upgrade button next to it. Otherwise use the normal version styling and hide the Upgrade button.
3. Directly below the version line, show the conversion/indexing progress bar. It should be angled downward by approximately 26.5 degrees, positioned above—not inside—the middle selection panel. Keep text/status readable and avoid clipping.

**Middle panel:**
- Vivify-style map selector/list.
- Index button to scan installed maps for converter bundles and custom saber usage.
- Convert button for the selected eligible map.
- Clear selected-map identity, eligibility state, and scan results.
- Disable actions when their prerequisites are not met.
- Below the middle selection panel, display the currently installed Vivify-Quest version.

**Left panel:**
- Config.
- Export Settings (advanced dual-export behavior becomes functional in VTR 0.4.0).
- Errors, shown when present; include actionable error details and distinguish errors from non-blocking warnings.
- Do not hide errors behind an inaccessible log file.

**Right panel — Output:**
- Slowly rotating 3D preview of the converted saber.
- Converted saber shader count.
- Polygon or triangle count, with the display mode following the relevant Beat Saber mod setting when accessible.
- Estimated FPS/performance impact, clearly labeled as an estimate.
- Preview state when conversion has not yet produced a model.
- Conversion warnings relevant to visual differences.

### Interaction and accessibility

- Make menu navigation and selection usable with the normal VR/controller interaction model.
- Avoid tiny controls, overlapping columns, and text that cannot be read at normal menu distance.
- Keep indexing/conversion asynchronous so the menu remains responsive.
- Progress must reflect real work, not a decorative timer.
- Errors must identify the map/asset/operation that failed where safe.
- The Upgrade button must be explicit user intent; never auto-update.
- Closing and reopening the menu must not discard a completed conversion or corrupt an in-progress operation.
- The UI must handle no Vivify installation, no eligible maps, no selected map, missing Reesabers, old Reesabers, unsupported game version, and failed scans gracefully.

## 7. Conversion and runtime architecture

Use modular components, adapted to the repository's actual language and framework:

- **Game compatibility layer:** Explicit 1.40.8 adapter through VTR 0.4.x; add 1.45.3 adapter in 0.5.0 while retaining 1.40.8.
- **Vivify integration:** Detect Vivify-Quest and its installed version; enumerate installed maps using verified interfaces.
- **Map indexer:** Find converter bundles and map metadata; identify custom saber references and build an asset inventory.
- **Feature detector:** Identify models, trails, shaders/materials, animations, saber colors, and Vivify note content.
- **Saber conversion pipeline:** Convert saber features independently and report preserved/approximated/skipped content.
- **Notes-target adapter:** Convert supported Vivify note content into the verified Reenotes target. If this means ReeSabers Note/Bomb roots, keep that serialization in the Reesabers adapter; if it is a separate project, isolate it as its own adapter.
- **Reesabers adapter:** Require 0.4.0+, serialize/validate native presets, and use supported installation/reload APIs.
- **Preview renderer:** Display the converted model and derive accurate counts/estimates from the actual output.
- **Live apply service:** Apply/reload a converted saber in the current session and restore the previous state if application fails.
- **Exporter:** Added in 0.4.0; produce Color and Original variants with provenance.
- **UI controller:** Own menu state, scan/conversion progress, error display, and update availability.
- **Safety/transaction layer:** Stage output, validate, install/apply atomically where possible, and roll back failures.

### High-level data flow

```text
Installed Vivify-Quest maps
          |
          v
Index converter bundles + map metadata
          |
          v
Eligible map list (custom saber detected)
          |
          v
Selected map + validated asset inventory
          |
          v
Saber feature conversion ------------------ Vivify note conversion
(models / trails / shaders / animations /     (VTR 0.2.0+)
 colors)                                      |
          |                                  v
          v                               Reenotes output
Reesabers preset builder
          |
          v
Preview + counts + performance estimate
          |
          v
In-session apply (no game restart)
          |
          v
VTR 0.4.0+ optional Color / Original export
```

## 8. Safety, correctness, and implementation rules

- Inspect the actual repository, build system, target game APIs, Vivify-Quest interfaces, the verified Reenotes target, and public Reesabers 0.4.0+ documentation/import/export behavior before implementing. Reesabers is closed source; do not plan around source access.
- Do not guess class names, JSON keys, file paths, bundle layouts, preset schemas, or runtime reload methods. Derive tentative format knowledge from versioned exported fixtures and confirm it with the real ReeSabers application.
- Treat map metadata, asset paths, and bundle contents as untrusted input.
- Normalize and validate paths; prevent traversal outside the selected map and VTR-owned workspace.
- Bound file sizes, recursion depth, asset counts, and processing time.
- Never execute scripts or shaders from scanned maps during conversion.
- Do not upload maps or assets to external services.
- Never modify, move, rename, or delete original map files or Vivify assets.
- Never overwrite user-created Reesabers presets without explicit confirmation.
- Track ownership of generated files so uninstall/cleanup only touches VTR outputs.
- Keep source map identity, converted preview identity, active runtime state, and exported preset identity distinct.
- Conversion, validation, runtime apply, and export are separate stages. A failure in one must not leave another in a corrupted state.
- Report converted, approximated, skipped, and unsupported features accurately.
- Do not claim restartless try-on, game-version compatibility, shader preservation, or FPS estimates until verified in-game.

## 9. GitHub Actions build and release workflows

Create and maintain two separate GitHub Actions workflows for the Quest C++ mod. First inspect the repository's actual C++ toolchain, QPM/Quest build setup, dependency pinning, version source, artifact naming, and existing workflows; use the repository's real build commands rather than inventing them.

### Automatic nightly build workflow

- Run automatically once per night on a UTC schedule.
- Build the Quest C++ mod for the supported target(s) using the same reproducible toolchain and build steps as the manual build workflow.
- Run relevant formatting, static checks, and tests before or alongside the build where supported.
- Publish downloadable workflow artifacts containing the built mod package(s), symbols/debug files when useful, build logs, and a concise build metadata file (commit SHA, branch, timestamp, toolchain/dependency versions, game target, and build result).
- Nightly builds must not create a new stable version tag or overwrite a stable release. Keep nightly artifacts clearly marked as nightly/pre-release output.
- Retain artifacts for a configured finite period and make failed builds diagnosable from Actions logs.

### Manually triggered Quest C++ release build workflow

- Use GitHub Actions workflow_dispatch so the repository owner can manually start a release build.
- Include an explicit repository Actions variable gate, for example ENABLE_MANUAL_RELEASE_BUILD=true. Treat a missing or false value as disabled. When disabled, the workflow may report that release publishing is gated, but it must not publish a release or create a tag.
- When enabled and manually dispatched, build the actual Quest C++ mod with the verified project toolchain, run the release checks, and package the release artifacts.
- Derive the release version from the repository's authoritative version source. Validate the version and ensure the corresponding tag does not already exist; never silently move or overwrite an existing tag.
- After a successful build and packaging step, automatically create a Git tag for that exact release version, pointing to the commit that was built, then create a GitHub Release associated with that tag and attach the generated artifacts and release notes.
- Use least-privilege workflow permissions (contents: write only for the publishing job); keep build/test jobs read-only where possible. Do not expose secrets to untrusted pull-request code.
- Make the process safe to rerun: detect an existing tag/release and fail with a clear message or require an explicit version change; never force-push tags.
- The manual workflow must build the C++ Quest mod, not the Unix CLI test harness. The CLI may run as an additional parity test, but it is never the release payload.

### Workflow safety and verification

- Pin third-party Actions to reviewed immutable commit SHAs where practical.
- Use concurrency controls to prevent overlapping release publication for the same version.
- Verify the uploaded release assets and tag target after publication.
- Document how to enable/disable the manual release gate and how to launch both workflows.
- Nightly automation and manual release publication must remain separate so a nightly run can never accidentally create a stable release.

## 10. Testing requirements

- **Unit tests:** Bundle discovery, map metadata parsing, path validation, asset reference resolution, feature detection, conversion math, color selection, serializers, version gates, and export naming.
- **Fixture tests:** Representative supported models, trails, shaders/materials, animations, colors, and Vivify note content.
- **Notes integration tests:** Verify output against the actual identified Reenotes target. If it is ReeSabers' Note/Bomb system, test those root types and anchors with ReeSabers 0.4.0+ in-game.
- **Reesabers integration tests:** Verify native preset acceptance and loading with the actual installed Quest ReeSabers 0.4.0+ version. Use public sample presets and ReeSaber Studio only as supplementary fixtures; the real mod is the final validator.
- **UI tests:** Three-column layout, progress-bar placement/angle, version/update state, error visibility, Vivify version placement, preview, and no-result states.
- **Live apply tests:** Apply a converted saber without restarting; verify rollback if application fails.
- **Export tests:** Color and Original outputs from the same source; ensure color source selection and no accidental overwrites.
- **Performance tests:** Establish a baseline before VTR 0.3.0, then measure indexing, conversion, memory, UI responsiveness, preview rendering, and hot apply after optimization.
- **Game-version matrix:** VTR 0.0.1–0.4.x on 1.40.8 only; VTR 0.5.0 on both 1.40.8 and 1.45.3.
- **Regression tests:** Every later milestone must preserve earlier supported features and source-file safety.

A successful compile or file write is not proof of compatibility. Verify generated presets in the actual ReeSabers installation, note output in the confirmed Reenotes target, and runtime behavior in Beat Saber.

## 11. Definition of done

VTR is complete for a milestone only when its stated features work in-game on that milestone's supported Beat Saber version(s), the menu reports accurate status, source maps remain untouched, and failures are recoverable.

**Current planning status:** Specification only; implementation not started by this document.
