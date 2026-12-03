# VTR — Vivify to ReeSabers

A Beat Saber Quest mod that finds installed [Vivify-Quest](https://github.com/trail-b1az3r/vivify-quest) maps with custom sabers and converts their saber models (0.0.1), trails (0.0.2), materials, colours and supported animations (0.1.0) into ReeSabers presets, and their custom notes, chains and bombs into ReeSabers Note and Bomb presets (0.2.0), on the Quest itself.

- **Game:** Beat Saber 1.40.8 only (VTR 0.0.x–0.4.x).
- **Needs:** Vivify-Quest, ReeSabers 0.4.0 or newer.
- **Status:** 0.2.2. Builds and passes off-device tests; in-game checks are still owed (see [docs/VERIFICATION.md](docs/VERIFICATION.md)). The ReeSabers 0.4 preset format and restartless try-on are **not yet verified** on a real install.

## Using it

Open **VTR** from the main menu's mod buttons.

1. When the menu opens, VTR lists your Vivify maps with custom sabers by itself, with their covers. Only new or changed maps are read; **Rescan** reads everything again. Any bundle works: a Quest bundle, one made by the Vivify Quest converter, Vivify's on-device conversion, or the original PC bundle (VTR makes its own private Quest-loadable copy).
2. Pick a map and press **Convert**. The right panel shows a picture of the converted model turning slowly, with shader count, triangle (or polygon) count and an estimated FPS impact.
3. **Try On** installs the preset into ReeSabers' preset folder. Select it in ReeSabers. VTR never changes your active preset and never overwrites a preset it did not create.

Your maps and Vivify's files are only read, never changed. Errors and warnings appear on the left.

Each conversion also writes `saber_source.json`, `quest.json` and `provenance.json` to `/sdcard/ModData/com.beatgames.beatsaber/Mods/VTR/results/<map>/`.

## Building

```sh
qpm restore                 # dependencies into extern/
qpm s build                 # or: bash scripts/build.sh
qpm s qmod                  # VTR-v<version>.qmod
```

Host tests and the parity harness (Linux/macOS, testing only):

```sh
cmake -S host -B build-host -G Ninja && cmake --build build-host
ctest --test-dir build-host --output-on-failure
build-host/vtr-parity run fixtures            # compare with expected (and quest.json if present)
```

`vtr-parity` is a test tool: it is not a converter you can use instead of the mod, and it is never released.

## CI

- **Nightly build** (`.github/workflows/nightly.yml`): runs every night at 03:23 UTC, or from Actions → Nightly build → Run workflow. Uploads the nightly QMOD, unstripped symbols, build log and metadata as artifacts kept 14 days. It never tags or releases.
- **Release** (`.github/workflows/release.yml`): start from Actions → Release → Run workflow. Reads the version from `qpm.json` (must match `mod.json` and `qpm_defines.cmake`), fails if tag `v<version>` exists, tests, builds, then tags the built commit and publishes a GitHub Release with the QMOD, debug symbols and checksums, and verifies them. To release again, bump the version.

## Docs

- [docs/ASSESSMENT.md](docs/ASSESSMENT.md): verified findings, evidence, open questions.
- [docs/VERIFICATION.md](docs/VERIFICATION.md): what is verified and the in-game checklist.
- [docs/METRICS.md](docs/METRICS.md): how the output statistics are computed.
- [.plan/ROADMAP.md](.plan/ROADMAP.md): the milestone plan.
