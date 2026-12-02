#pragma once
// Reads Unity objects straight from an AssetBundle file on the CPU, through
// the bundle's type trees (the way UnityPy/AssetStudio do), so VTR never has
// to hand a map's bundle to Unity. Loading a map bundle into the running game
// to read its saber was where every conversion crash happened; reading the
// file needs no Unity API at all and runs on any thread.
//
// Only blocks that are actually read are decompressed (a small cache holds the
// most recent ones); the map's file is only read.

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vtr::unity {

// One deserialised field.
struct Value {
  enum class Kind { Null, Int, UInt, Float, Bool, String, Prims, Array, Object };
  Kind kind = Kind::Null;
  int64_t i = 0;
  uint64_t u = 0;
  double f = 0;
  bool b = false;
  // String: the text. Prims: the raw little-endian bytes of an array of
  // primitives (also byte arrays and TypelessData), elemSize bytes each.
  std::string s;
  int elemSize = 0;
  char elemKind = 'u';  // Prims: 'i' signed, 'u' unsigned, 'f' float, 'b' bool
  std::vector<Value> items;                           // Array
  std::vector<std::pair<std::string, Value>> fields;  // Object

  bool IsNull() const { return kind == Kind::Null; }
  // Field by name (Null when missing or not an object).
  Value const& operator[](std::string_view key) const;
  // Array element or primitive-array element (as a Value) by index.
  Value const& at(size_t i) const;
  size_t size() const;  // array / primitive array length
  double Num(double fallback = 0) const;
  int64_t Int(int64_t fallback = 0) const;
  bool Bool() const { return Num() != 0; }
  std::string const& Str() const { return s; }
  // Element `i` of a primitive array as a number.
  double PrimAt(size_t i) const;
};

struct ObjectRef {
  int file = -1;  // serialized file index within the bundle
  int64_t pathId = 0;
  explicit operator bool() const { return file >= 0 && pathId != 0; }
  bool operator==(ObjectRef const& o) const { return file == o.file && pathId == o.pathId; }
};

class AssetFile {
 public:
  AssetFile();
  ~AssetFile();
  AssetFile(AssetFile const&) = delete;
  AssetFile& operator=(AssetFile const&) = delete;

  // Opens a UnityFS bundle. Serialized-file metadata is parsed; object data is
  // read on demand.
  bool Open(std::filesystem::path const& bundle, std::string& error);

  std::string const& UnityVersion() const;
  int32_t Platform() const;   // BuildTarget of the first serialized file
  bool HasTypeTrees() const;  // false: built with DisableWriteTypeTree

  // AssetBundle container lookup; case-insensitive.
  ObjectRef FindAsset(std::string_view assetPath) const;
  std::vector<std::string> AssetPaths() const;

  int32_t ClassOf(ObjectRef ref) const;  // -1 when unknown
  // Deserialises an object. With `onlyFields`, other top-level fields are
  // skipped (not stored), e.g. to read a Shader's name without its programs.
  std::optional<Value> Read(ObjectRef ref, std::string& error,
                            std::vector<std::string> const* onlyFields = nullptr) const;
  // Resolves a PPtr value ({m_FileID, m_PathID}) seen in an object of `from`.
  // Returns a null ref for null pointers and for objects outside the bundle
  // (Unity's built-in resources).
  ObjectRef Resolve(ObjectRef from, Value const& pptr) const;
  // True when the PPtr points at Unity's built-in resources.
  bool IsBuiltin(ObjectRef from, Value const& pptr) const;
  // Reads `size` bytes at `offset` of a streamed resource
  // ("archive:/CAB-.../CAB-....resS").
  bool ReadResource(std::string const& path, uint64_t offset, uint64_t size, std::string& out,
                    std::string& error) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// Whether a Shader object's compiled programs (its compressedBlob, read with
// at least compressedBlob, offsets, compressedLengths and decompressedLengths)
// take a vertex COLOR input: DirectX signatures and GLSL attribute names both
// spell it out. A program that merely passes a value under the COLOR
// semantic also counts, so "true" can be a false positive; "false" is
// reliable. nullopt when the programs cannot be read.
std::optional<bool> ShaderReadsVertexColor(Value const& shader);

// Unity class ids used by VTR.
inline constexpr int32_t kClassGameObject = 1;
inline constexpr int32_t kClassTransform = 4;
inline constexpr int32_t kClassMaterial = 21;
inline constexpr int32_t kClassMeshRenderer = 23;
inline constexpr int32_t kClassMeshFilter = 33;
inline constexpr int32_t kClassShader = 48;
inline constexpr int32_t kClassAnimationClip = 74;
inline constexpr int32_t kClassAnimator = 95;
inline constexpr int32_t kClassAnimatorController = 91;
inline constexpr int32_t kClassAnimation = 111;
inline constexpr int32_t kClassSkinnedMeshRenderer = 137;
inline constexpr int32_t kClassRectTransform = 224;
inline constexpr int32_t kClassAnimatorOverrideController = 221;

}  // namespace vtr::unity
