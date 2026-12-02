#pragma once

#include <string>

namespace VTR {

enum class MeshCountMode { Triangles, Polygons };

struct Config {
  // No Beat Saber mod setting for triangle-vs-polygon display could be found
  // to follow, so this is VTR's clearly labelled fallback toggle.
  MeshCountMode meshCountMode = MeshCountMode::Triangles;
  bool convertTrails = true;
  bool trailTextures = true;  // embed the map's trail texture (off: plain trail)
  bool checkForUpdates = true;
  // Crash-recovery switches: turned off automatically when a conversion
  // crashed in that step, and back on by the player in Config.
  bool readTextures = true;
  bool readAnimations = true;  // 0.1.0: sample animation clips
  bool useReadableCopy = true;
  bool showPreview = true;

  static Config& Get();
  void Load();
  void Save() const;
};

}  // namespace VTR
