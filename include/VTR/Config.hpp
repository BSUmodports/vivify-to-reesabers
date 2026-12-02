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

  static Config& Get();
  void Load();
  void Save() const;
};

}  // namespace VTR
