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
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "vtr/Color.hpp"
#include "vtr/Diagnostics.hpp"
#include "vtr/Json.hpp"
#include "vtr/MapIndex.hpp"

namespace vtr {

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

using Vec4 = std::array<float, 4>;

// One texture property of a material (0.1.0). The PNG is read on the CPU on
// Quest; empty when it could not be read or was not needed.
struct TextureSlot {
  std::string property;  // shader property, e.g. "_MainTex"
  std::string name;      // texture asset name
  std::string png;
  bool downscaled = false;
  float scaleX = 1, scaleY = 1, offsetX = 0, offsetY = 0;  // material tiling/offset
  std::string note;  // why the pixels were changed or left out ("" = as in the map)
  std::string opacityPng;  // trails: alpha as a grey image for ReeSabers' opacity slot
};

struct MaterialInfo {
  std::string name;
  std::string shader;
  std::optional<Color> color;     // _Color when the material has it
  std::string mainTextureName;    // "" when none
  bool mainTextureReadable = false;
  std::string mainTexturePng;     // PNG of the main texture ("" when not read)
  bool mainTextureDownscaled = false;
  // 0.1.0: everything the shader exposes, by property name.
  int renderQueue = -1;
  std::map<std::string, float> floats;  // Float, Range and Int properties
  std::map<std::string, Color> colors;
  std::map<std::string, Vec4> vectors;
  std::vector<TextureSlot> textures;
  std::vector<std::string> keywords;
  // Whether the shader's compiled programs read the mesh's vertex colour
  // (Beat Saber's trail mesh carries the saber colour there). nullopt:
  // unknown (built-in shader, or programs that could not be read).
  std::optional<bool> usesVertexColor;

  // True when Vivify-Quest tints this material with the saber colour: it sets
  // _Color through a property block on every renderer of a custom saber.
  bool FollowsSaberColor() const { return color.has_value() || colors.count("_Color") > 0; }
  TextureSlot const* Texture(std::string const& property) const;
  std::optional<float> Float(std::string const& property) const;
};

// A transform of the saber prefab, in rest pose (local to its parent).
struct NodeInfo {
  std::string path;  // "" for the prefab root
  int parent = -1;
  std::array<float, 3> position{0, 0, 0};
  std::array<float, 4> rotation{0, 0, 0, 1};  // quaternion x, y, z, w
  std::array<float, 3> scale{1, 1, 1};
};

// One animated transform, sampled at AnimationClipInfo::times. Position and
// rotation are in saber space (prefab root's parent), scale is local.
struct NodeTrack {
  int node = -1;
  std::vector<std::array<float, 3>> position;
  std::vector<std::array<float, 4>> rotation;
  std::vector<std::array<float, 3>> scale;
};

// One animated material value on a renderer node (e.g. "_Color",
// "_MainTex_ST"), sampled at AnimationClipInfo::times.
struct MaterialTrack {
  int node = -1;
  std::string property;
  std::vector<Vec4> values;
};

struct AnimationClipInfo {
  std::string name;
  std::string source;  // "Animator" or "Animation"
  int ownerNode = -1;  // node holding the Animator/Animation component
  float length = 0, frameRate = 0;
  bool looping = false;
  std::vector<float> times;
  std::vector<NodeTrack> nodes;          // only nodes that actually move
  std::vector<MaterialTrack> materials;  // only values that actually change
};

struct MeshPart {
  std::string name;  // GameObject path below the prefab root
  MeshData mesh;     // in prefab-root space
  std::vector<int> materialIndices;  // per submesh, index into HandSource::materials (-1 = none)
  bool skinned = false;              // SkinnedMeshRenderer: bind pose used
  int node = -1;                     // index into HandSource::nodes (-1 = unknown)
};

struct HandSource {
  std::string assetPath;
  bool prefabFound = false;
  std::vector<MeshPart> parts;
  std::vector<MaterialInfo> materials;
  size_t rendererCount = 0;
  std::vector<std::string> skippedRenderers;  // "name: reason"
  std::vector<NodeInfo> nodes;                // 0.1.0: prefab hierarchy
  std::vector<AnimationClipInfo> clips;       // 0.1.0: sampled animations

  // True when `node` is `ancestor` or below it.
  bool IsUnder(int node, int ancestor) const;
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

// VTR 0.2.0: note prefabs read from a map's bundle, one per note kind
// (arrow, dot, chain head, chain link, bomb), for ReeSabers' Note/Bomb presets.
struct NotePartSource {
  index::NoteAssignment assignment;
  HandSource prefab;  // read the same way as a saber prefab
};

struct NotesSource {
  std::string mapFolderName, songName, bundleFile, bundleSha256, bundleOrigin;
  std::vector<NotePartSource> parts;
  Report extraction;
  NotePartSource const* Part(index::NoteKind kind) const {
    for (auto const& p : parts)
      if (p.assignment.kind == kind) return &p;
    return nullptr;
  }
};

json::Value ToJson(MeshData const& m);
std::optional<MeshData> MeshFromJson(json::Value const& v, std::string& error);

}  // namespace vtr
