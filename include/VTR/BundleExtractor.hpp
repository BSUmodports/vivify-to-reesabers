#pragma once
// Reads a map's saber prefabs and trail materials out of its Quest AssetBundle
// into a platform-independent vtr::SaberSource. Main thread only (Unity API).
//
// Safety: the prefab is never instantiated, so no map component runs; only
// mesh, transform and material data are read. A bundle VTR loaded itself is
// unloaded afterwards; a bundle Vivify already has loaded is borrowed and left
// alone. Map files are only read. Meshes are read from `loadPath`, a VTR-owned
// copy with Mesh m_IsReadable set (vtr::unity::MakeReadableCopy).

#include <filesystem>
#include <optional>
#include <string>

#include "vtr/MapIndex.hpp"
#include "vtr/SaberSource.hpp"

namespace VTR {

struct ExtractRequest {
  vtr::index::MapEntry map;
  std::filesystem::path bundle;    // the map's bundle (provenance)
  std::filesystem::path loadPath;  // what Unity loads: VTR's readable copy, or `bundle`
  std::string bundleOrigin;  // "android" / "vivify-converted"
  std::string bundleSha256;
  bool wantTrails = true;
};

vtr::SaberSource ExtractSaberSource(ExtractRequest const& request);

}  // namespace VTR
