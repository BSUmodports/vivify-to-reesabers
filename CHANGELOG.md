# CHANGELOG

*Everything changed since the last release is (or at least SHOULD be) logged here. Versions are in order from newest to oldest, newest first for your viewing pleasure (if you read changelogs for fun youre the fenzo type of weird. be proud of that).*

---

## v0.1.0 - unreleased (authored by Blazer)

* Added: shader/material conversion. Metallic, smoothness, transparency, culling, normal maps, glow (emission) maps, metallic maps and texture tiling carry over. Custom shader effects are approximated and listed
* Added: saber colours. Parts Vivify tints with the saber colour follow your saber colours; parts with their own colour keep it. The map's colour schemes are saved for the export modes coming in 0.4.0
* Added: animations. Steady spins, pulsing scale, colour loops and scrolling textures convert; other movement is listed as unsupported and the rest of the saber still converts
* Added: Output panel shows materials, textures and how many animations converted; the 3D preview shows each part's colour
* Added: "Read animations" switch in Config (turned off automatically if sampling ever crashes)
* Added: maps no longer need to be converted first. VTR converts from the original PC bundle too (it makes its own private Quest-loadable copy), and from Quest bundles made by the Vivify Quest converter app, Vivify's on-device cache (new and old layouts) or any bundle file with an unusual name
* Added: PC textures (BC/DXT compressed) are decoded so they still show up
* Added: the map list says which bundle each map will be converted from
* Fixed (needs re-testing): crash at "Preparing a readable copy of the bundle". The copy no longer loads the whole bundle into memory (it streams it block by block and only keeps the small parts it changes), shows real progress, and refuses with a clear message instead of crashing when the headset is short on memory
* Fixed: Config settings spilling past the edges of the left panel, and the Output panel stretching to fit long text and hiding the "Try On" button. Text now wraps inside fixed-width panels, long messages are cut off with "...", and Try On sits right under the preview
* Fixed (needs re-testing): converted trails not showing. Trail textures that are transparent or black (made for the map's own shader) are no longer used as-is: alpha is taken from brightness, or the texture is left out so the trail still shows in your saber colour. New "Trail texture" switch in Config to turn trail textures off

### 0.1.0 fixes, round 3

* Fixed (needs re-testing): the crash right at the end of converting a saber with a model ("100%"). The 3D preview used to build a model in the game world when a conversion finished, which was the one thing every crashing conversion had in common (trail-only maps never built it and never crashed). The preview is now drawn by VTR itself into a picture, so nothing is created in the game world any more
* Fixed: switches that crash recovery had turned off (textures, meshes, animations, preview, trail texture) are turned back on once with this update, so trails use the map's texture again
* Added: VTR finds maps by itself when you open the menu, and only reads maps that are new or changed since last time (the "Index" button is now "Rescan", which reads everything again)

### Nightly auto-updater

* Added: nightly auto-updater. Nightly builds check the rolling "nightly" pre-release when the menu opens; if a newer build exists it is downloaded, checked (SHA-256, mod id, game version 1.40.8, library, installed dependency versions) and put in place for the next game launch. The previous version is kept in Mods/VTR/backup. Turn it off with "Nightly updates" in Config (on by default in nightly builds, off in stable releases; builds you compile yourself never update)
* Added: the nightly workflow now publishes each successful build as the "nightly" pre-release with a nightly.json the updater reads
* Added: the list only shows maps that have custom sabers, each with its cover on the left

## Unreleased (0.0.2 fixes) (Authored by Blazer)

* Fixed: every map converted as trail only. Map meshes are now read from a temporary readable copy of the bundle
* Fixed: trails came out flat white. Saber and trail textures are now embedded in the preset
* Fixed (needs re-testing): converting crashed the game every time. Textures are now read on the CPU instead of the GPU, and every menu step is guarded
* Added: if a conversion ever crashes, VTR says which step on the next launch and turns that step off in Config (Read unreadable meshes / Read textures / Show 3D preview)
* Added: VTR sets the custom-types 1.40.8 crash workaround itself, like Vivify does (may help startup crashes; not confirmed)

## v0.0.2 - 12/1/26 (Authored by Fenzo)

* Added custom trail functionality *(which shouldve existed in the first place but mmk)*
* (potentially) Fixed a bug causing saber trail textures to not appear and the saber model to not be detected *(you had ONE job)*

## v0.0.1 - the middle child except theres not a third so its just forgotten. we did not build it (Authored by Fenzo)

* Made the mod exist *(very original LMAO)*
* Added custom saber functionality *(✨the entire point of the mod✨)*
* Added compatibility with Reesabers *(wow, thats all you could think of to put here?)*

---

# ***🏳️‍🌈✨Thats it✨💅***
