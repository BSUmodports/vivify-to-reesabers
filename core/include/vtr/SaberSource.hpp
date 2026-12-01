#pragma once
// Platform-independent description of what was extracted from a map's saber
// prefab. On Quest it is filled from the loaded AssetBundle (src/BundleExtractor.cpp);
// in the Unix parity harness it is read from a fixture JSON file. The same
// converter consumes both, so CLI and Quest results can be compared.
//
// Coordinates are Unity's (left-handed, +Y up, +Z along the blade), metres,
// already transformed into the saber prefab's root space.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "vtr/Diagnostics.hpp"
#include "vtr/Json.hpp"
#include "vtr/MapIndex.hpp"

namespace vtr {

struct Color {
  float r = 1, g = 1, b = 1, a = 1;
};

struct MeshData {
  std::string name;
  std::vector<float> positions;  // xyz
  std::vector<float> normals;    // xyz, empty or same count as positions
  std::vector<float> uv0;        // uv, empty or one per vertex
  std::vector<std::vector<uint32_t>> submeshes;  // triangle lists

  size_t VertexCount() const { return positions.size() / 3; }
  size_t TriangleCount() const;
  // Checks index bounds, attribute sizes, finite values. Returns "" when valid.
  std::string Validate(size_t maxVertices = 2'000'000, size_t maxTriangles = 3'000'000) const;
};

struct MaterialInfo {
  std::string name;
  std::string shader;
  std::optional<Color> color;     // _Color when the material has it
  std::string mainTextureName;    // "" when none
  bool mainTextureReadable = false;
  // The main texture as PNG, read back through the GPU on Quest (works for
  // compressed and non-readable textures). Empty when there is none or it
  // could not be read.
  std::string mainTexturePng;
  bool mainTextureDownscaled = false;
};

struct MeshPart {
  std::string name;  // GameObject path below the prefab root
  MeshData mesh;     // in prefab-root space
  std::vector<int> materialIndices;  // per submesh, index into HandSource::materials (-1 = none)
  bool skinned = false;              // SkinnedMeshRenderer: bind pose used
};

struct HandSource {
  std::string assetPath;
  bool prefabFound = false;
  std::vector<MeshPart> parts;
  std::vector<MaterialInfo> materials;
  size_t rendererCount = 0;
  std::vector<std::string> skippedRenderers;  // "name: reason"
};

struct TrailSource {
  index::TrailAssignment assignment;
  bool materialFound = false;
  std::optional<MaterialInfo> material;
};

struct SaberSource {
  std::string mapFolderName;
  std::string songName;
  std::string bundleFile;    // file name only
  std::string bundleSha256;  // "" when not hashed
  std::string bundleOrigin;  // "android" or "vivify-converted"
  std::optional<HandSource> left, right;
  std::optional<TrailSource> leftTrail, rightTrail;
  Report extraction;

  json::Value ToJson() const;
  static std::optional<SaberSource> FromJson(json::Value const& v, std::string& error);
};

json::Value ToJson(MeshData const& m);
std::optional<MeshData> MeshFromJson(json::Value const& v, std::string& error);

}  // namespace vtr
