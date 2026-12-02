#pragma once
// Discovers installed Vivify maps and the custom sabers they assign.
//
// Verified against trail-b1az3r/vivify-quest 0.16.7 (src/VivifyObjectPrefabs.cpp,
// src/VivifyAssets.cpp, include/VivifyTypes.hpp):
//  * Custom sabers come from the `AssignObjectPrefab` custom event's `saber`
//    object: type (Left/Right/Both, also SaberA/SaberB), asset, trailAsset,
//    trailTopPos, trailBottomPos, trailDuration, trailSamplingFrequency,
//    trailGranularity; `loadMode: "Additive"` keeps the original saber.
//  * The Quest bundle in a song folder is `bundleAndroid2021.vivify`; PC
//    bundles are `bundleWindows2021.vivify` / `bundleWindows2019.vivify`.
//  * Bundles Vivify converted on device are cached under
//    /sdcard/ModData/com.beatgames.beatsaber/Mods/Vivify/ConvertedBundles/<prefix>/
//    where <prefix> is the song folder name reduced to [A-Za-z0-9_-] (48 chars).
// Nothing here writes to, moves, or deletes map files.

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "vtr/Color.hpp"
#include "vtr/Diagnostics.hpp"
#include "vtr/Json.hpp"

namespace vtr::index {

inline constexpr char const* kAndroidBundle = "bundleAndroid2021.vivify";
inline constexpr char const* kWindowsBundles[] = {"bundleWindows2021.vivify", "bundleWindows2019.vivify"};

struct Vec3 {
  float x = 0, y = 0, z = 0;
};

enum class Hand { Left = 0, Right = 1 };

struct TrailAssignment {
  std::string asset;  // material asset path inside the bundle
  std::optional<Vec3> topPos, bottomPos;
  std::optional<float> duration;
  std::optional<int> samplingFrequency, granularity;
};

struct SaberAssignment {
  Hand hand = Hand::Right;
  std::string asset;  // prefab asset path inside the bundle
  std::optional<TrailAssignment> trail;
  bool additive = false;
  double beat = 0.0;
  std::string difficultyFile;
};

struct BundleInfo {
  std::optional<std::filesystem::path> android;    // shipped Quest bundle
  std::optional<std::filesystem::path> converted;  // Vivify's on-device conversion
  std::vector<std::filesystem::path> windows;      // PC bundles (not loadable on Quest)
  uint32_t androidCrc = 0;                         // Info.dat assetBundle checksum, 0 when absent
  // The bundle VTR reads on Quest: shipped Android bundle first, then Vivify's conversion.
  std::optional<std::filesystem::path> QuestBundle() const { return android ? android : converted; }
};

// Saber colours a difficulty asks for (0.1.0), kept so later export modes can
// use the map's own colours. `source` says where they came from.
struct ColorScheme {
  std::string difficultyFile;
  std::string difficulty;  // "ExpertPlus", ...
  std::optional<Color> left, right;
  std::string source;  // "difficulty _colorLeft/_colorRight" or "Info.dat colour scheme N"
};

struct MapEntry {
  std::filesystem::path folder;
  std::string folderName;
  std::string songName, songAuthor, mapper;
  bool isVivifyMap = false;
  BundleInfo bundles;
  std::vector<SaberAssignment> sabers;  // in beat order, all difficulties
  std::vector<ColorScheme> colorSchemes;
  bool eligible = false;
  std::string ineligibleReason;
  Report report;

  // First non-additive-or-additive assignment per hand (earliest beat).
  std::optional<SaberAssignment> PrimaryFor(Hand hand) const;
  std::string DisplayName() const;
  json::Value ToJson() const;
};

struct Limits {
  uint64_t maxInfoBytes = 2ull * 1024 * 1024;
  uint64_t maxDifficultyBytes = 96ull * 1024 * 1024;
  size_t maxDifficulties = 64;
  size_t maxMaps = 20000;
  size_t maxSabersPerMap = 512;
};

struct Options {
  std::vector<std::filesystem::path> roots;            // SongCore level roots
  std::optional<std::filesystem::path> convertedRoot;  // Vivify ConvertedBundles dir
  Limits limits;
  std::function<void(size_t done, size_t total)> progress;  // called from the indexing thread
  std::atomic<bool> const* cancel = nullptr;
};

struct IndexResult {
  std::vector<MapEntry> maps;  // Vivify maps only (eligible and ineligible)
  size_t scannedFolders = 0;
  bool cancelled = false;
  Report report;
  size_t EligibleCount() const;
};

// Vivify's ConvertedBundles/<prefix> name for a song folder.
std::string ConvertedPrefix(std::string_view folderName);

MapEntry IndexMapFolder(std::filesystem::path const& folder, Options const& options);
IndexResult IndexAll(Options const& options);

// Parses the custom events of one difficulty JSON document (v2, v3 or v4
// layout) and appends the saber assignments found. Exposed for tests.
void CollectSaberAssignments(json::Value const& difficulty, std::string const& file, std::vector<SaberAssignment>& out,
                             Report& report, size_t maxSabers);

}  // namespace vtr::index
