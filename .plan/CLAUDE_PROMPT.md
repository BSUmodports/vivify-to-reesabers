# Claude Implementation Prompt — VTR (Vivify to Reesabers)

You are the coding agent responsible for implementing VTR in this repository. Read `.plan/ROADMAP.md` completely before making changes. Treat that roadmap as the authoritative product and release specification. This prompt restates the critical requirements and adds execution guidance.

## 1. First: inspect, do not assume

Before editing code:

1. Inspect the complete repository structure, current source, build configuration, dependencies, mod framework, existing UI patterns, tests, and CI.
2. Identify the exact supported Beat Saber 1.40.8 integration points and current Vivify-Quest APIs/file formats.
3. Treat Reesabers as closed source. Read its public BeatLeader wiki documentation and inspect its documented preset/editor/import/export workflow. Confirm the minimum supported dependency is Reesabers 0.4.0.
4. Inspect ReeSaber Studio and public ReeSabers preset repositories as secondary research sources. Compare their exported examples with files accepted by the real installed Quest ReeSabers 0.4.0+ version. Never treat community schemas/validators as authoritative.
5. Resolve the exact meaning of **Reenotes** before VTR 0.2.0: ReeSabers 0.4.0 publicly documents Note and Bomb root types and a built-in ReeNote preset, but do not assume this is the user's intended target if a separate Reenotes project exists.
6. Inspect the exact installed Vivify-Quest version. Use the exact repository https://github.com/trail-b1az3r/vivify-quest, not another Vivify fork. Its current source/mod metadata (0.16.7 at the time of research) describes fixes for custom sabers, invisible notes and arcs, and includes runtime hooks for saber models, note prefabs, and visual replacement. Inspect those actual code paths and the installed version to determine precisely which map-authored content is available to VTR; do not infer universal support from the feature labels.
7. Verify how installed maps and converter bundles can be enumerated safely.
8. Verify whether ReeSabers exposes a supported in-session preset refresh/apply path. Do not invent a hot-reload API. If no supported method can be verified, document the blocker and safest alternative.
9. Record verified findings, uncertainties, version constraints, and evidence links before implementing dependent features.

Do not invent APIs, file paths, JSON keys, bundle formats, preset schemas, or runtime reload methods. Reesabers is closed source: use documented user-facing behavior and verified exported/imported fixtures, not imagined private APIs. Community editor/sample files are clues only. If an essential behavior is not supported by documented or experimentally verified behavior, explain the limitation and propose the safest compatible approach instead of faking it.

## 2. Map source pipeline and conversion parity testing

**Hard requirement for the in-game mod: all VTR conversion and asset processing inside Beat Saber runs locally on Quest.** This includes map discovery, extraction, parsing, inspection, merging, conflict resolution, conversion, validation, preview preparation, caching, and export processing. The in-game mod must not depend on cloud conversion, a remote worker, or a PC companion. It may use HTTPS only to download BeatSaver archives and optional linked GitHub source files; all processing happens on Quest after download. Never upload maps, bundles, extracted assets, or intermediate conversion data.

**Unix headless CLI — testing utility only:** a Unix-based CLI (Linux/macOS) may be used only as a test harness to measure conversion success and compare conversion results/diagnostics against the actual Quest C++ mod. It is not a VTR milestone, product, release, alternate production converter, or user-facing conversion route. Do not implement it as a competing source of truth or move production conversion off Quest. Share platform-independent conversion code and test fixtures where feasible; where Quest-specific runtime behavior differs, report parity gaps explicitly. A passing CLI test does not prove that a preset loads or works in Beat Saber; Quest runtime tests are authoritative.

VTR must use all available map sources, not only the local Vivify bundle:

1. The installed Vivify-Quest converted Android bundle is the primary local/runtime baseline.
2. Retrieve and inspect the map's available BeatSaver download files as an additional source.
3. If the map has a verified/linked GitHub repository, inspect it as an optional additional source. Many maps will not have one; absence is normal and must not block conversion.

Merge available inputs into a validated per-map staging workspace in VTR's app-private storage on Quest. The network layer is download-only; all archive extraction, parsing, indexing, merging, and conversion happens locally. Keep source files isolated until validation, track source provenance and hashes for every asset, preserve original paths, and generate a manifest of selected, ignored, missing, and conflicting assets. Never blindly overwrite same-path files: compare content, metadata, platform target, and references, and report unresolved ambiguity. Use the Vivify-converted bundle for the Quest-ready representation when present; use BeatSaver files and the optional GitHub repository to fill in source assets or metadata missing from it. If BeatSaver is unavailable, continue from the installed bundle. If no GitHub link exists, skip that source normally. A failure in one source must not discard valid data from another.

Validate archives and paths locally on Quest (including traversal, symlinks, decompression bombs, malformed archives, and size limits); use bounded downloads and safe cache keys. Cache downloads and intermediate artifacts on-device. Never upload user map data externally or mutate installed maps/assets. Conversion must work offline with already-installed/cached source inputs.

The CLI test harness should run repeatable fixtures and compare normalized conversion outputs, provenance, and structured diagnostics against Quest test results. Track conversion success rates, unsupported/missing assets, conflicts, output differences, and regressions. Do not require byte-identical outputs where platform-specific behavior makes that inappropriate. The Quest C++ implementation remains the production converter and runtime source of truth.

## 3. Exact compatibility policy

- VTR 0.0.1 through 0.4.x: **Beat Saber 1.40.8 only**.
- VTR 0.5.0: **Beat Saber 1.40.8 and 1.45.3**. Keep 1.40.8 working; 1.45.3 is an additional target, not a replacement.
- Do not claim support for other game versions.
- Add a runtime version gate and isolate version-specific code behind adapters.
- Reesabers 0.4.0+ is the minimum dependency. This is not a VTR milestone. Reesabers is closed source; do not assume private APIs or source availability.
- Never conflate VTR version, Beat Saber version, Vivify-Quest version, Reenotes version, or Reesabers version.

## 4. VTR milestone order — preserve exactly

- **0.0.1:** Custom saber model conversion and the complete foundation of the in-game menu/output preview.
- **0.0.2:** Trail conversion.
- **0.1.0:** Shaders, animations, and saber colors.
- **0.2.0:** Specifically **Vivify Notes → Reenotes** conversion. Resolve whether this target is a separate Reenotes project or ReeSabers 0.4.0+'s documented Note/Bomb roots and built-in ReeNote preset; do not silently conflate them.
- **0.3.0:** **Optimization only.** No new conversion features, export modes, or game-version support in this milestone. Profile and optimize existing behavior without changing output correctness.
- **0.4.0:** Exporting, including two distinct export types: **Color** and **Original**. Color export can use user-customized colors or colors originally present/used by the source map. Original export preserves the original-style appearance without VTR's custom color overrides.
- **0.5.0:** Add Beat Saber **1.45.3** support while retaining Beat Saber **1.40.8** support.

Do not reorder, merge, or rename these milestones without explicit user approval.

## 5. Required in-game menu

Build a dedicated VTR menu using Beat Saber-native mod-menu conventions and interaction patterns comparable to Better Song Search, Replay, and Graphics Tweaks. These are UI references; do not copy their code or assets. The menu must be usable in VR and must not feel like an unrelated desktop UI.

Use a three-column layout:

### Left column
- Config.
- Export Settings (advanced Color/Original export functionality becomes active in VTR 0.4.0).
- Errors section, visible when errors exist; include useful actionable details. Distinguish blocking errors from non-blocking warnings.

### Middle column
- A map-selection list/experience similar to Vivify's selection menu.
- **Index** button: scan the user's already-installed Vivify maps for converter bundles and maps that actually use custom sabers.
- **Convert** button: convert the selected eligible map.
- Display selection and eligibility clearly. Disable Convert if no eligible map is selected.
- Below this middle selection menu, show the currently installed **Vivify-Quest version**.

### Above the middle selection menu, outside the panel
- At the highest position, display the VTR version number.
- If a newer VTR version exists, make the version number **red** and display an **Upgrade** button beside it. If there is no update, use normal styling and hide the button.
- Directly below the version line, show the indexing/conversion progress bar.
- The progress bar must be angled downward by approximately **26.5 degrees** and positioned above the selection panel, not inside it. Keep it readable and ensure its progress reflects actual work.
- Upgrade must require an explicit click; never silently update the mod.

### Right column — output preview
- Show the converted 3D saber model, rotating slowly.
- Show converted saber shader count.
- Show mesh complexity as polygon count or triangle count. Follow the relevant Beat Saber mod setting for which count is displayed when that setting is accessible. If it is not accessible, provide a clearly labeled fallback toggle.
- Show estimated FPS/performance impact. Label this as an estimate and explain its basis; never fabricate a live FPS reading.
- Show N/A when a metric cannot be reliably calculated.
- Show warnings about unsupported or approximated visual features.

### Menu behavior
- Keep scanning/conversion asynchronous so the menu remains responsive.
- Include no-Vivify, no-maps, no-eligible-maps, missing-Reesabers, unsupported-Reesabers, unsupported-game-version, indexing, conversion, success, partial-success, and failure states.
- Preserve completed work when the menu closes/reopens.
- Use normal VR/controller navigation and readable sizing.

## 6. Core product behavior

VTR must use the player's existing Vivify-Quest installation and local maps. The user should not need to download maps again.

The flow is:

1. Detect game/dependency compatibility.
2. Index installed Vivify maps and converter bundles.
3. Identify maps with custom saber references.
4. Let the user select an eligible map.
5. Build and validate an asset inventory.
6. Convert supported content according to the current VTR milestone.
7. Show the converted model and output metrics.
8. Let the user try/apply the saber in the same game session without restarting Beat Saber.
9. In VTR 0.4.0+, optionally export Color and/or Original variants.

Reesabers is closed source. Use only a documented or experimentally verified supported import/apply/refresh path. Public documentation describes presets and preview, but that alone does not prove a Quest runtime hot-reload API exists. If no safe in-session refresh path can be verified, document the blocker and do not claim restartless try-on until proven in-game. Preserve the previous active saber and restore it if applying the new one fails.

## 7. Conversion scope

- 0.0.1: supported custom saber models.
- 0.0.2: trails and trail properties.
- 0.1.0: shaders/materials, animations, and saber color data.
- 0.2.0: Vivify note content into the verified Reenotes target. Public ReeSabers 0.4.0 material documents Note/Bomb root types and a ReeNote preset; determine whether this is what the user means before implementing.
- 0.3.0: optimize only; no feature expansion.
- 0.4.0: Color and Original exports. Color can use custom user colors or source-map colors originally present/used. Original must not accidentally inherit VTR color overrides.
- 0.5.0: add 1.45.3 adapter while preserving 1.40.8.

Keep note conversion failure-isolated from saber conversion. If the verified Reenotes target is ReeSabers' own Note/Bomb preset system, it shares the ReeSabers output adapter but must remain a separate conversion job/root type; if it is a separate mod, use a separate adapter.

## 8. Safety and data integrity

- Never modify, move, rename, or delete original Vivify maps or assets.
- Treat map metadata and bundle paths as untrusted.
- Normalize and validate all paths; prevent traversal outside the selected map and VTR-owned workspace.
- Bound file sizes, recursion, asset counts, and processing time.
- Never execute content from a map.
- Do not upload maps/assets to any external service.
- Stage generated output and validate it before installation/export.
- Never overwrite user-created Reesabers presets without explicit confirmation.
- Track VTR-owned output so cleanup/uninstall cannot delete user data.
- Make conversion, validation, live application, and export separate recoverable stages.
- A failed conversion or hot apply must not leave partial output or a broken active saber.
- Report converted, approximated, skipped, and unsupported properties honestly.

## 9. Output preview and metrics

Calculate statistics from the actual converted output, not source guesses:
- Shader count: count unique/used shader or material shader references according to a documented definition.
- Polygon/triangle count: use actual mesh geometry and the selected display preference.
- Estimated FPS: create a transparent heuristic based on measurable output properties and target hardware/runtime assumptions. State that it is an estimate, not a benchmark. If the estimate cannot be made responsibly, show N/A.
- 3D preview: use a safe preview scene/renderer, slowly rotate the model, and avoid changing live gameplay state just to render the preview.

## 10. Export behavior in VTR 0.4.0

Implement two separate export variants:

**Color**
- Export with selected color customization.
- Allow color source to be user-customized colors or colors originally present/used by the source map.
- Preserve left/right distinctions and supported gradients/palettes where possible.
- Clearly show which color source is selected.

**Original**
- Export the converted saber in its original-style appearance.
- Do not apply VTR's custom color override.
- Preserve source appearance as closely as supported by Reesabers.

Both exports must:
- Have distinct identities/names and provenance metadata.
- Validate before final write.
- Avoid overwriting each other or unrelated presets.
- Be usable without restarting the game; exporting is not required for live try-on.

## 11. Optimization-only milestone 0.3.0

Before optimization, establish reproducible baselines for indexing time, conversion time, memory use, UI responsiveness, preview cost, and hot-apply time. Optimize allocations, redundant parsing, file I/O, duplicate asset work, UI-thread blocking, preview rebuilds, and caching/invalidation. Document measured improvements. Do not reduce output fidelity or add features in 0.3.0.

## 12. Verification and test matrix

Test:
- Each feature converter with fixtures and malformed/missing assets.
- Reesabers 0.4.0+ preset validation and actual in-game loading. Use public docs, community examples, and ReeSaber Studio as research aids, but the real Quest plugin is the final compatibility check.
- Vivify note conversion against the confirmed Reenotes target's actual supported format and in-game behavior. Test Note/Bomb roots and ReeNote only if the target is confirmed to be ReeSabers.
- All menu columns, version/update states, progress placement, errors, map indexing, Vivify version label, and output preview.
- Restartless live application and rollback after failure.
- Color and Original export from the same map, including source-map colors and user-customized colors.
- Source-map immutability and safe cleanup.
- Performance before/after 0.3.0.

Game compatibility matrix:
- VTR 0.0.1–0.4.x: 1.40.8 only.
- VTR 0.5.0: 1.40.8 and 1.45.3.

Compilation is not sufficient proof. Verify behavior in the actual game and with the actual dependent mods. The selected Vivify-Quest repository is trail-b1az3r/vivify-quest. Its source includes custom-saber and note-visual runtime handling plus an on-device PC-to-Android AssetBundle converter. Verify the exact installed version and actual map-asset coverage before deciding whether VTR needs additional offline bundle parsing.

## 13. Required GitHub Actions workflows

Implement two separate workflows for the actual Quest C++ mod. Before writing workflows, inspect the repository and establish its real C++ build system, QPM/Quest toolchain, dependencies, authoritative version source, packaging steps, and existing CI. Do not guess build commands or artifact paths.

### Automatic nightly build

- Schedule an automatic build every night (UTC).
- Build the Quest C++ mod using the verified project toolchain and run available checks/tests.
- Upload downloadable artifacts (mod package(s), useful symbols/debug output, logs, and build metadata including commit SHA, branch, timestamp, toolchain/dependency versions, and target game version).
- Mark outputs clearly as nightly/pre-release. Do not create or move stable version tags and do not overwrite stable releases.
- Configure finite artifact retention and useful failure logs.

### Manual release build

- Trigger with GitHub Actions workflow_dispatch.
- Gate release publishing with a repository Actions variable such as ENABLE_MANUAL_RELEASE_BUILD=true. Missing/false means disabled; when disabled, do not create tags or releases.
- When enabled and manually dispatched, compile the Quest C++ mod, run release checks, and package the actual Quest mod. This must not publish the Unix CLI test harness as the mod.
- Read the release version from the repository's authoritative version source; validate it and fail if its tag already exists.
- Only after a successful build and packaging, automatically create the matching Git tag pointing to the exact commit built, then create a GitHub Release for that tag and attach the built artifacts and release notes.
- Never force-update or overwrite an existing tag/release. Make reruns safe and report conflicts clearly.
- Use least-privilege permissions: read-only for build/test jobs and contents: write only for the release-publishing job. Protect secrets from untrusted pull-request code.
- Add concurrency protection so two manual releases cannot race for the same version.

Keep nightly builds and manual release publication separate. Document the repository setting needed to enable/disable manual releases and how to run each workflow. Verify the final tag points at the built commit and that the release assets are downloadable.

## 14. Execution discipline

- Work in small, reviewable changes that match the milestone.
- Do not silently broaden scope or change the release plan.
- Add tests alongside each converter and integration.
- Keep existing project conventions and avoid unrelated refactors.
- Do not break existing configuration or packaging.
- If a required API or feature is impossible, stop that subtask, document evidence, and propose alternatives rather than shipping a fake implementation.
- At the end of each milestone, report changed files, verified behavior, tests run, known limitations, and remaining work.
- Do not claim a feature is complete until it is built and verified in-game on the specified game version.

**Start by inspecting the repository and writing a short implementation assessment. Do not immediately implement every milestone in one pass. Follow the roadmap in order.**
