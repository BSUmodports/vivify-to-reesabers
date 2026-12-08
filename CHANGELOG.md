# CHANGELOG

*Everything changed since the last release is (or at least SHOULD be) logged here. Versions are in order from newest to oldest, newest first for your viewing pleasure (if you read changelogs for fun youre the fenzo type of weird. be proud of that).*

---

## v0.2.5 - unreleased

* Fixed (needs re-testing): the 3D preview crashing the game when a conversion finished. The preview kept a plain pointer to its image; when Unity destroyed or rebuilt it, the next frame used the dead object and the Unity error was not caught. The preview now checks the image is alive, catches every error (and then just turns itself off for the session instead of crashing), checks each frame's size before uploading it, keeps its texture from being unloaded by the game, and its renderer skips broken triangles
* Changed: the first preview frame of each conversion is recorded in the crash trace, so if it ever crashes the game again, VTR turns the preview off on the next start and says so

## v0.2.4 - unreleased

* Fixed (needs re-testing): white notes and white saber models. Parts that follow the game colour now carry exactly what ReeSabers' own exported presets carry (no forced colour, colour source 0); VTR's earlier "saber colour" / "note colour" source numbers, taken from community tools, left layers white in game
* Fixed: sabers whose shader uses its own colour property instead of _Color (Friends' hands use "_Colorrr", a skin tone) came out white; VTR now takes the shader's main colour property
* Changed: parts with no colour and no texture to go by (the shader computes the look) follow the game colour instead of turning white
* Changed: Export Settings "Turn saber 180" is now "Flip saber" (a 180 degree turn around X, Fenzo's fix from game testing), and "Trail texture turn" defaults to 270, the setting the saber guides found right for Get Your Wish and Aether. A turn already saved in your Config is kept
* Added: `vtr-parity colortest <dir>` writes "VTR Colour Test" saber and notes presets: eight numbered cubes, each with a different ReeSabers colour setting, to settle in game which settings colour a part

## v0.2.3 - unreleased

* Fixed (needs re-testing): Get Your Wish converting only its trails on Quest. VTR could pick one of the extra builds Vivify-Quest keeps next to its conversion of a map (\_blit, \_donor), which are not the map's full bundle; it now only takes the conversion itself
* Added: when the bundle VTR reads lacks the map's saber or note prefabs, VTR tries the map's other bundles (the PC bundle always has them) and says which one it used
* Changed: maps are indexed again once after updating, so the corrected bundle choice applies

## v0.2.2 - unreleased

* Added: texture mirror switches in Config: "Mirror trail X" / "Mirror trail Y" (trail textures, after the trail texture turn) and "Mirror model X" / "Mirror model Y" (saber and note model textures). X mirrors left-right, Y top-bottom. Convert again after changing them

## v0.2.1 - unreleased (0.2.0 in-game fixes)

* Fixed (needs re-testing): trail textures (Get Your Wish, Aether) attached to the saber at the wrong edge. They are turned 90 degrees counter-clockwise from 0.2.0, as found in game. New Export setting "Trail texture turn" (0/90/180/270) to adjust without a new version; convert again after changing it
* Fixed (needs re-testing): notes made of several layers coming out pure white. Layers that follow the note colour now force it in ReeSabers (an unforced note colour was ignored, leaving the white base)
* Added: shader outlines (Get Your Wish's white note outline) are drawn as an inflated copy of the model showing its back faces, the way ReeSaber Studio builds outlines, capped at 2 % of the model's size

## v0.2.0 - unreleased (Vivify Notes -> Reenotes)

* Added: **note conversion**. Maps that restyle their notes with Vivify (note, dot, chain and bomb prefabs) now convert into ReeSabers 0.4's own **Notes** and **Bomb** presets, next to the saber presets. "Reenotes" was confirmed to mean ReeSabers' Note/Bomb presets: no separate Reenotes mod exists
  * Arrow notes, dot notes, chain heads and chain links (also used for the chain's last piece) go into one Notes preset; bombs into a Bomb preset. Without a separate dot prefab, dot notes use the arrow note's look, as in Vivify
  * Parts Vivify tints follow your note colours; other parts keep the map's colours
  * Same reader and model conversion as sabers (materials, textures, animations, built-in shapes, the 180 degree turn)
  * Reported, not converted: cut debris prefabs (ReeSabers notes have no debris), and the map's note styles past the first one when it uses several on different tracks (ReeSabers gives every note one look)
  * A separate job: if note conversion fails, the saber presets are unaffected
* Added: maps with custom notes but no custom saber are listed and convertible too
* Added: "Notes" switch in Config (on by default)
* Added: dev builds log every note conversion to its own folder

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

### 0.1.0 fixes, round 4: conversion rewritten

* Fixed (needs re-testing): converting a saber with a model crashing the game. VTR no longer loads the map's bundle into the game at all. It reads the saber (objects, meshes, materials, textures and animations) straight from the bundle file, on a background thread, the way tools like AssetStudio do. Loading a PC bundle into the game on Quest was the step every crash happened in, and the "readable copy" step is gone with it
* Fixed: trails coming out as plain default trails. On Quest the game cannot run a PC map's shaders and swaps in an error shader that reports no settings, so VTR never saw the trail's texture or colour. Reading the file gets the real values. VTR also checks whether the trail's shader uses the saber colour at all; when it does not (Get Your Wish: a white trail), the trail keeps its own colour instead of your saber colour
* Fixed: parts using a shader with a colour in its name and no colour setting ("Unlit Black") are that colour instead of white
* Added: parts made from Unity's built-in shapes (cube, cylinder, sphere, capsule, plane, quad) convert; they used to be skipped as "has no mesh"
* Added: more texture formats decode: ETC/ETC2, ASTC, crunched textures and most uncompressed formats
* Removed: the "Read meshes" switch (nothing to switch any more). Switches crash recovery turned off are turned back on once
* Checked on real Vivify maps from BeatSaver: all 16 (of 61 downloaded) that assign a saber and ship a bundle convert, and all 117 saber parts and every embedded texture match what UnityPy reads from the same bundle

### 0.1.0 fixes, round 5: in-game test feedback, and the dev build

* Fixed (needs re-testing): converted trails showing as a solid white sheet. VTR set the trail's glow to full, which blooms the whole trail white; ReeSabers' own presets keep it at 0. Trails without a texture now fade along their length like Beat Saber's
* Fixed (needs re-testing): trail textures with no transparency (white shapes on black, made for additive blending, like Aether's and Get Your Wish's) now have their black made see-through, and also go in ReeSabers' opacity texture slot
* Fixed (needs re-testing): trail textures looking sideways. Beat Saber runs a trail texture along the trail, ReeSabers across it, so VTR turns the texture to match (Export Settings > "Re-lay trail texture" to turn off)
* Fixed: Get Your Wish's text trail was left out as "too dark"; it is kept now
* Fixed (needs re-testing): converted models upside down in ReeSabers. The whole saber is now turned 180 degrees around its blade, as players did by hand (Export Settings > "Turn saber 180" to turn off)
* Note: Aether's saber has no texture in the map itself: its look comes from a "Gemstone" shader that ReeSabers cannot run, so it converts in your saber colour
* Added: **VTR Dev**, a dev build of the mod. Everything in the standard mod, plus:
  * Debug logging (on by default): everything VTR does goes to Mods/VTR/logs/vtr-debug.txt, and every conversion gets its own folder with a full summary (objects, meshes, materials, shaders, textures, animations, every report line), the source data and the presets it made
  * Dev updates in a Developer section: Check, Install (any published dev build, including unreleased ones, unless it is the one running), "Auto-install dev" and "Use nightly" options
  * An orange "DEV" look: badge on the version line, orange progress bar, "VTR Dev" menu button
  * Built by the new "Dev build" workflow on pushes to the dev and claude/... branches, published as the rolling "dev" pre-release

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
