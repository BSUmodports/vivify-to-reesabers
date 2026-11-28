# VTR — Vivify to Reesabers Roadmap

> **Planning specification only.** This document is for a future coding agent (Claude or another agent). Do not begin implementation merely because this roadmap exists.
>
> **Project/mod name:** VTR (Vivify to Reesabers).
>
> **Product goal:** Let players use their existing Vivify installation to find installed maps with custom sabers, convert supported content into Reesabers-compatible presets, preview the result, and try it in-game without restarting Beat Saber.
>
> **Dependency floor:** Reesabers 0.4.0 or newer. Reesabers 0.4.0 is a dependency requirement, not a VTR milestone.

## 1. Non-negotiable compatibility policy

- VTR versions **0.0.1 through 0.4.x support Beat Saber 1.40.8 only**.
- **VTR 0.5.0** continues to support Beat Saber **1.40.8** and adds support for **1.45.3**. It must not drop 1.40.8 when adding 1.45.3.
- Do not advertise, build, or silently attempt support for other Beat Saber versions unless a later roadmap change explicitly adds them.
- Detect the running game version at startup and show a clear compatibility error for unsupported versions. Do not proceed with scanning, conversion, export, or live application when the runtime is unsupported.
- Keep version-specific game integration behind compatibility adapters so adding 1.45.3 does not destabilize the 1.40.8 implementation.
- Require Reesabers 0.4.0 or newer. Detect its installed version and use only verified, supported preset schemas/APIs.
- Never confuse Reesabers' version with VTR's own project version.

## 2. Product behavior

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

## 3. Versioned roadmap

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

### VTR 0.2.0 — Vivify notes to Reenotes

**Scope:** Still Beat Saber 1.40.8 only.

**This milestone is specifically Vivify Notes → Reenotes. It is not a generic notes feature and must not be described as merely adding note customization to Reesabers.**

- Inspect the actual Reenotes implementation, supported formats, public interfaces, and runtime requirements before writing a converter.
- Detect note-related content and customization in installed Vivify maps.
- Convert supported Vivify note content into the format and behavior expected by **Reenotes**.
- Preserve the distinction between map-authored note data and global/game-level settings.
- Do not modify the original beatmap or its gameplay data.
- Report unsupported note effects and dependencies without claiming they were converted.
- Keep the saber conversion and Reesabers preset path independent from the Vivify-to-Reenotes path. A failure in note conversion must not corrupt a saber preset.

**Acceptance criteria**
- Supported Vivify note content is converted into a valid Reenotes-compatible output and verified in-game.
- The original map remains untouched.
- Missing Reenotes, unsupported versions, or unsupported note features produce clear diagnostics.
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

## 4. Detailed menu specification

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

## 5. Conversion and runtime architecture

Use modular components, adapted to the repository's actual language and framework:

- **Game compatibility layer:** Explicit 1.40.8 adapter through VTR 0.4.x; add 1.45.3 adapter in 0.5.0 while retaining 1.40.8.
- **Vivify integration:** Detect Vivify-Quest and its installed version; enumerate installed maps using verified interfaces.
- **Map indexer:** Find converter bundles and map metadata; identify custom saber references and build an asset inventory.
- **Feature detector:** Identify models, trails, shaders/materials, animations, saber colors, and Vivify note content.
- **Saber conversion pipeline:** Convert saber features independently and report preserved/approximated/skipped content.
- **Reenotes adapter:** Convert supported Vivify note content into verified Reenotes structures; keep this separate from Reesabers.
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

## 6. Safety, correctness, and implementation rules

- Inspect the actual repository, build system, target game APIs, Vivify-Quest interfaces, Reenotes formats, and Reesabers 0.4.0+ source/API before implementing.
- Do not guess class names, JSON keys, file paths, bundle layouts, preset schemas, or runtime reload methods.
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

## 7. Testing requirements

- **Unit tests:** Bundle discovery, map metadata parsing, path validation, asset reference resolution, feature detection, conversion math, color selection, serializers, version gates, and export naming.
- **Fixture tests:** Representative supported models, trails, shaders/materials, animations, colors, and Vivify note content.
- **Reenotes integration tests:** Verify output against the actual Reenotes version/API and test in-game.
- **Reesabers integration tests:** Verify native preset acceptance and loading with Reesabers 0.4.0+.
- **UI tests:** Three-column layout, progress-bar placement/angle, version/update state, error visibility, Vivify version placement, preview, and no-result states.
- **Live apply tests:** Apply a converted saber without restarting; verify rollback if application fails.
- **Export tests:** Color and Original outputs from the same source; ensure color source selection and no accidental overwrites.
- **Performance tests:** Establish a baseline before VTR 0.3.0, then measure indexing, conversion, memory, UI responsiveness, preview rendering, and hot apply after optimization.
- **Game-version matrix:** VTR 0.0.1–0.4.x on 1.40.8 only; VTR 0.5.0 on both 1.40.8 and 1.45.3.
- **Regression tests:** Every later milestone must preserve earlier supported features and source-file safety.

A successful compile or file write is not proof of compatibility. Verify generated presets in Reesabers, note output in Reenotes, and runtime behavior in Beat Saber.

## 8. Definition of done

VTR is complete for a milestone only when its stated features work in-game on that milestone's supported Beat Saber version(s), the menu reports accurate status, source maps remain untouched, and failures are recoverable.

**Current planning status:** Specification only; implementation not started by this document.
