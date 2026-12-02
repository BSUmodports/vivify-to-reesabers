#pragma once
// Makes a VTR-owned copy of a Unity AssetBundle in which every Mesh is marked
// readable, so the Quest mod can read saber geometry through Unity's API.
//
// Map authors almost never enable Read/Write on meshes, and Unity then drops
// the CPU copy after upload: Mesh.get_vertices refuses. m_IsReadable is one
// serialized byte in a fixed-size field, so it can be set in place without
// moving anything else in the file (the technique trail-b1az3r/vivify-quest
// uses for textures and geometry-lowered meshes). The copy is written
// uncompressed; the source bundle is only read.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace vtr::unity {

inline constexpr int32_t kClassMesh = 43;
inline constexpr int32_t kClassTexture2D = 28;

struct BundleSummary {
  bool ok = false;
  std::string error;
  std::string unityVersion;
  size_t serializedFiles = 0;
  size_t meshes = 0;                 // Mesh objects with a type tree
  size_t meshesAlreadyReadable = 0;
  size_t meshesPatched = 0;
  size_t meshesWithoutTypeTree = 0;  // could not be located safely
  size_t textures = 0, texturesPatched = 0;
};

// Decompresses a UnityFS bundle (none/LZMA/LZ4/LZ4HC) into memory.
struct Archive {
  uint32_t formatVersion = 0;
  std::string unityVersion, unityRevision;
  struct Node {
    uint64_t offset = 0, size = 0;
    uint32_t flags = 0;
    std::string path;
  };
  std::vector<Node> nodes;
  std::vector<uint8_t> data;  // all blocks, uncompressed
};
bool ReadArchive(std::filesystem::path const& file, Archive& out, std::string& error,
                 uint64_t maxUncompressed = 1536ull * 1024 * 1024);
// Serialises as an uncompressed UnityFS archive (128 KiB stored blocks).
std::vector<uint8_t> WriteArchive(Archive const& archive);
// Same bytes as WriteArchive, streamed to a file (temporary name, then
// renamed) without a second in-memory copy of the data.
bool WriteArchiveFile(Archive const& archive, std::filesystem::path const& dest, std::string& error);

// Finds every Mesh's and Texture2D's m_IsReadable byte via the type trees and
// sets it to 1, so meshes and texture pixels can be read on the CPU.
BundleSummary MarkMeshesReadable(Archive& archive);

// ReadArchive + MarkMeshesReadable + WriteArchive to `dest` (atomic).
BundleSummary MakeReadableCopy(std::filesystem::path const& source, std::filesystem::path const& dest);

}  // namespace vtr::unity
