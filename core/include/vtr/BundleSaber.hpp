#pragma once
// Reads a map's saber (prefab hierarchy, meshes, materials, textures,
// animations) and trail materials straight from the bundle file on the CPU.
//
// This replaced loading the bundle into the running game (0.1.0 and before):
// Unity had to load a PC bundle retargeted to Android with shaders it cannot
// run, and every crash users saw happened there. Nothing here calls Unity, so
// it runs on a background thread and is tested on the host against real map
// bundles. It also reads material values Unity would hide: on Quest a PC
// shader is replaced by Unity's error shader, which reports no properties, so
// trails lost their texture and colours.

#include <filesystem>
#include <functional>
#include <string>

#include "vtr/MapIndex.hpp"
#include "vtr/SaberSource.hpp"

namespace vtr {

struct BundleExtractOptions {
  bool readTextures = true;
  bool readAnimations = true;
  bool wantTrails = true;
  // Re-lay trail textures for ReeSabers' UV layout (png::RelayTrailForReeSabers).
  bool relayTrailTextures = true;
  // Then this many quarter turns counter-clockwise. 1: what players found
  // right in game with 0.2.0's textures (the saber edge was a quarter turn off).
  int trailTextureTurns = 3;
  // Then mirrored left-right (X) and/or top-bottom (Y), set in game.
  bool trailMirrorX = false, trailMirrorY = false;
  // Model (saber and note) textures: mirrored left-right / top-bottom.
  bool modelMirrorX = false, modelMirrorY = false;
  // Called before each step ("read mesh Saber", ...), e.g. for a crash trace.
  std::function<void(std::string const&)> step;
};

SaberSource ExtractFromBundle(index::MapEntry const& map, std::filesystem::path const& bundle,
                              std::string const& bundleOrigin, std::string const& bundleSha256,
                              BundleExtractOptions const& options = {});

// Tries `candidates` in order (BundleInfo::Candidates()) and returns the
// first read in which every assigned prefab was found with geometry; if none
// manages that, the read with the most model parts. A Vivify-Quest converted
// bundle that lacks the saber falls back to the map's PC bundle.
// `bundleSha256` belongs to candidates[0].
SaberSource ExtractFromBundles(index::MapEntry const& map, std::vector<index::BundleChoice> const& candidates,
                               std::string const& bundleSha256, BundleExtractOptions const& options = {});

// VTR 0.2.0: reads the map's note, chain and bomb prefabs (the earliest
// assignment of each kind). Separate from the saber read, so a failure here
// never affects saber conversion.
NotesSource ExtractNotesFromBundle(index::MapEntry const& map, std::filesystem::path const& bundle,
                                   std::string const& bundleOrigin, std::string const& bundleSha256,
                                   BundleExtractOptions const& options = {});

// The same fallback for note prefabs.
NotesSource ExtractNotesFromBundles(index::MapEntry const& map, std::vector<index::BundleChoice> const& candidates,
                                    std::string const& bundleSha256, BundleExtractOptions const& options = {});

}  // namespace vtr
