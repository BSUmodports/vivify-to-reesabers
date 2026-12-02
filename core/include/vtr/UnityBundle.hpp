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
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace vtr::unity {

inline constexpr int32_t kClassMesh = 43;
inline constexpr int32_t kClassTexture2D = 28;
inline constexpr int32_t kBuildTargetAndroid = 13;

// Unity BuildTarget name for logs ("StandaloneWindows64", "Android", ...).
std::string BuildTargetName(int32_t target);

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
  // Platform the bundle was built for (first serialized file), and how many
  // serialized files VTR retargeted to Android so Unity on Quest loads it.
  int32_t sourcePlatform = -1;
  size_t retargeted = 0;
  uint64_t memoryNeeded = 0, memoryAvailable = 0;  // bytes; available 0 = unknown
};

struct CopyOptions {
  bool markReadable = true;       // set Mesh/Texture2D m_IsReadable
  bool retargetToAndroid = true;  // PC bundles: set m_TargetPlatform to Android
  // Refuse (with an error) when the copy would need more than half of this.
  // nullopt: read MemAvailable from /proc/meminfo.
  std::optional<uint64_t> availableMemory;
  std::function<void(float)> progress;  // 0..1, from the copying thread
};

// MemAvailable from /proc/meminfo, nullopt where unavailable.
std::optional<uint64_t> AvailableMemoryBytes();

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

// Sets m_TargetPlatform of every serialized file to Android (the step
// Vivify-Quest's converter calls --retarget-only). Shaders stay PC-only, which
// does not matter to VTR: it reads geometry, material values and textures and
// never renders map shaders.
void RetargetToAndroid(Archive& archive, BundleSummary& summary);

// ReadArchive + retarget + MarkMeshesReadable + WriteArchiveFile to `dest`.
BundleSummary MakeReadableCopy(std::filesystem::path const& source, std::filesystem::path const& dest,
                               CopyOptions const& options = {});

}  // namespace vtr::unity
