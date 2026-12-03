# Verification status

A compile or a passing test is not proof of compatibility. This file tracks what has been verified and how, and the in-game checks still owed for VTR 0.0.1 and 0.0.2.

## Verified off-device

| Check | How | Result |
|---|---|---|
| Core unit tests (JSON, paths and symlink escape, versions/gates, hashing, indexer for v2/v3/v4 maps, glTF, zip, polygon count, FPS estimate, trail conversion, converter, package validator, ownership/rollback) | `ctest --test-dir build-host` with AddressSanitizer + UBSan | pass |
| Parity fixtures (5 cases: shared saber + trail, split hands v2, trail only, missing prefab, partial/unsupported) | `build-host/vtr-parity run fixtures` | 5/5 match expected |
| Quest mod compiles and links for arm64-v8a against the Beat Saber 1.40.8 dependency set | `scripts/build.sh` with NDK r27c | builds; every `NEEDED` library is provided by a dependency or Android |
| QMOD packaging and version consistency | `scripts/package-qmod.sh`, `scripts/version.py check` | pass |

## Owed in-game checks (Quest, Beat Saber 1.40.8_7379)

Mark each with date, VTR commit, Vivify-Quest and ReeSabers versions.

| # | Check | Status |
|---|---|---|
| G1 | On 1.40.8, the VTR button opens the menu; Back closes it; reopening keeps the last index and conversion | not yet run |
| G2 | On another game version, VTR shows the unsupported-version error and Index/Convert/Try On stay disabled | not yet run |
| G3 | Layout: left Config / Export Settings / Errors (Errors hidden when empty); version line highest above the middle panel, red + Upgrade only when a newer release exists; progress bar below it, outside the panel, tilted 26.5°; Vivify-Quest version below the panel; output on the right | not yet run |
| G4 | No Vivify, no maps, no eligible maps, missing ReeSabers, old ReeSabers states each show a clear message | not yet run |
| I1 | Index finds installed Vivify maps, marks only maps with saber assignments and a Quest bundle as eligible, menu stays responsive, progress tracks folders scanned | not yet run |
| C1 | Convert a map whose saber meshes are readable: preview shows the converted model rotating slowly; statistics match `quest.json` | not yet run |
| C2 | Map with unreadable meshes or particle renderers: actionable errors/unsupported entries, no preset written | not yet run |
| C3 | Song folder and Vivify files unchanged after index + convert (compare hashes before/after) | not yet run |
| P1 | `results/<map>/` copied into a fixture case: `vtr-parity run` reports quest parity identical | not yet run |
| R1 | **ReeSabers 0.4.0+ loads a VTR `.reesaber` preset** (model visible, oriented along the blade) | not yet run — format unverified |
| R2 | Trail from 0.0.2 renders; compare length/width/position with the Vivify map in play | not yet run |
| R3 | **Restartless try-on:** after Try On, the preset appears in ReeSabers' list in the same session | not yet run — no documented reload API |
| R4 | Try On refuses to overwrite a user preset with the same file name; reinstall over VTR's own preset works; a failed install leaves nothing behind | not yet run |
| C4 | Maps whose meshes are not Read/Write enabled now convert a model (first in-game test: every map came out trail-only) | fix in place, re-test owed |
| C5 | Trail and model show the map's texture instead of flat white (first in-game test: flat white) | fix in place, re-test owed |
| S1 | Game starts reliably with VTR installed (report: up to 10 tries). VTR now sets custom-types' 1.40.8 liveness switch itself; cause not confirmed without a crash log | needs logs |
| S2 | Convert no longer crashes (report: every conversion crashed, even simple sabers). GPU texture readback removed, all main-thread steps guarded, crash trail + auto-recovery added | re-test owed |
| M1 | 0.1.0 materials: metallic/rough/transparent/culling look right on a converted saber; normal and glow maps show | not yet run |
| M2 | 0.1.0 colours: `_Color` parts follow the player's saber colours; parts without `_Color` keep the map's fixed colour | not yet run |
| A1 | 0.1.0 spins: a spinning part spins at the same speed and around the same point as in the Vivify map | not yet run |
| A2 | 0.1.0 Time-loop drivers: scale/colour loops play once per clip length (assumption 2 in ASSESSMENT §6) | not yet run |
| T2 | Trails: no solid white sheet; textured trails show their texture with see-through black, the right way round; untextured trails fade along their length | re-test owed |
| O1 | Converted models stand the right way up without turning them by hand (Export Settings "Turn saber 180" on) | re-test owed |
| D1 | VTR Dev: "VTR Dev" button and orange DEV badge; Mods/VTR/logs/vtr-debug.txt fills; a conversion folder appears per conversion; Check shows the latest dev build; Install puts it in place for the next launch | not yet run |
| T3 | 0.2.1: Get Your Wish and Aether trail textures start at the saber (one counter-clockwise turn from 0.2.0); "Trail texture turn" changes it after reconverting | re-test owed |
| N5 | 0.2.1: multi-layer notes (Get Your Wish) show the note colour, a white outline and the black arrow, not pure white | re-test owed |
| N1 | VTR 0.2.0: converting a map with custom notes (Get Your Wish) makes a Notes preset; ReeSabers 0.4 lists it under notes and shows the map's arrow, dot and chain pieces in play, in the note colours | not yet run |
| N2 | A map with a custom bomb makes a Bomb preset that ReeSabers shows in play | not yet run |
| N3 | Note size and orientation match the Vivify map (VTR keeps the map's note-space size; unverified against ReeSabers) | not yet run |
| N4 | Turning "Notes" off in Config converts sabers only; a failing note conversion still leaves the saber presets installable | not yet run |
| S3 | Converting a saber with a model no longer crashes: the bundle is read from the file, never loaded into the game (Get Your Wish, a Gamified Vivify map, an RSIH map) | re-test owed |
| T1 | Get Your Wish trail is white (its shader ignores saber colour), not the default saber-coloured trail; a trail whose shader uses `_Color` still follows the saber colour | re-test owed |
| A3 | 0.1.0 sampling never crashes; if it does, VTR turns off "Read animations" on the next launch | not yet run |
| B1 | A map with only `bundleWindows2021.vivify` (never played): converts with model and textures (from a retargeted copy) | not yet run |
| B2 | A map converted with the Vivify Quest converter app (`bundleAndroid2021.vivify` beside the PC bundle): uses the Quest bundle | not yet run |
| B3 | A map Vivify converted on device (cache only): uses `ConvertedBundles` | not yet run |
| U1 | Config: all switches stay inside the left panel and can be scrolled to; Output: long text wraps, Try On is always reachable | not yet run |
| C6 | "Preparing a readable copy" completes on large bundles (progress moves in 5 % steps); low memory gives a message, not a crash | not yet run |
| T1 | Converted trail shows in ReeSabers with "Trail texture" on and off | not yet run |
| C7 | Converting a map with a saber model no longer crashes at the end; the preview picture turns slowly | not yet run |
| L1 | Opening the menu lists saber maps without pressing anything; reopening with no new maps is instant; adding a map shows it | not yet run |
| L2 | Covers appear left of each title | not yet run |
| F1 | Trail and model performance in a Vivify map stays within the shown estimate's order of magnitude | not yet run |

If R1 fails, fix the format in `core/src/ReeSabers.cpp` only and update `kFormatVerifiedInGame`. If R3 fails, keep the message that a restart may be needed and look for a documented ReeSabers refresh path; do not fake one.
- Nightly updater: with a CI nightly build installed and a newer nightly published, open the VTR menu; the version line says an update is ready; after restarting, the new commit shows and `Mods/VTR/backup/` holds the previous library. With "Nightly updates" off, nothing is downloaded.
