#pragma once
// Binary glTF 2.0 writer/reader for converted saber geometry.
//
// Unity is left-handed; glTF is right-handed. The standard conversion (used by
// Unity glTF importers such as glTFast/UniGLTF) negates X on positions and
// normals and reverses triangle winding; an importer undoes it on load.

#include <optional>
#include <string>
#include <vector>

#include "vtr/SaberSource.hpp"

namespace vtr::glb {

struct Primitive {
  MeshData const* mesh = nullptr;  // only submesh `submesh` is written
  size_t submesh = 0;
  Color baseColor;
  std::string materialName;
};

// Writes all primitives into one mesh/node. Returns the .glb bytes.
std::string Write(std::vector<Primitive> const& primitives, std::string const& meshName);

struct Summary {
  size_t primitives = 0;
  size_t vertices = 0;
  size_t triangles = 0;
};

// Parses a .glb's container and JSON chunk and checks accessor/bufferView
// bounds against the binary chunk. Returns nullopt with error when invalid.
std::optional<Summary> Inspect(std::string const& bytes, std::string& error);

}  // namespace vtr::glb
