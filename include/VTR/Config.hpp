#pragma once

#include <string>
#include <string_view>

namespace VTR {

enum class MeshCountMode { Triangles, Polygons };

struct Config {
  // No Beat Saber mod setting for triangle-vs-polygon display could be found
  // to follow, so this is VTR's clearly labelled fallback toggle.
  MeshCountMode meshCountMode = MeshCountMode::Triangles;
  bool convertTrails = true;
  bool convertNotes = true;  // 0.2.0: map note/chain/bomb prefabs -> ReeSabers Note/Bomb presets
  bool trailTextures = true;  // embed the map's trail texture (off: plain trail)
  bool checkForUpdates = true;
  // Install new nightly builds automatically (next launch). Defaults to on in
  // nightly builds and off in stable releases; a saved choice wins.
  bool nightlyUpdates = std::string_view(VTR_BUILD_CHANNEL) == "nightly";
  std::string installedNightly;  // commit of the nightly already put in place
  // Crash-recovery switches: turned off automatically when a conversion
  // crashed in that step, and back on by the player in Config.
  bool readTextures = true;
  bool readAnimations = true;  // 0.1.0: sample animation clips
  bool useReadableCopy = true;  // unused since the CPU reader; kept so old configs load
  bool showPreview = true;
  bool turnSaber = true;  // Export: turn the converted saber 180 degrees around Z (ReeSabers showed models upside down)
  bool relayTrailTextures = true;
  int trailTextureTurns = 3;  // 270: what the in-game guides found right for Get Your Wish and Aether
  bool trailMirrorX = false;  // mirror trail textures left-right
  bool trailMirrorY = false;  // mirror trail textures top-bottom
  bool modelMirrorX = false;  // mirror model textures left-right
  bool modelMirrorY = false;  // mirror model textures top-bottom  // Export: quarter turns counter-clockwise after the re-lay  // Export: re-lay trail textures for ReeSabers' UV layout
  bool debugLogging = std::string_view(VTR_BUILD_CHANNEL) == "dev";  // Dev builds: automatic debug log (Mods/VTR/logs)
  bool devAutoInstall = false;  // Dev builds: install the newest dev build by itself when the menu opens
  bool devUseNightly = false;  // Dev builds: take builds from the nightly release instead of the dev release

  static Config& Get();
  void Load();
  void Save() const;
};

}  // namespace VTR
