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

// VTR 0.2.0: what a Vivify AssignObjectPrefab assigns to notes. Vivify
// replaces the whole note with the prefab: `asset` for notes with a cut
// direction, `anyDirectionAsset` for dot notes, and the chain and bomb keys.
enum class NoteKind {
  Arrow,      // colorNotes.asset
  Dot,        // colorNotes.anyDirectionAsset
  ChainHead,  // burstSliders.asset
  ChainLink,  // burstSliderElements.asset
  Bomb,       // bombNotes.asset
};
char const* ToString(NoteKind kind);

struct NoteAssignment {
  NoteKind kind = NoteKind::Arrow;
  std::string asset;        // prefab asset path inside the bundle
  std::string debrisAsset;  // cut debris prefab ("" = none); ReeSabers has no debris part
  std::string track;        // Vivify applies the prefab to notes on this track ("" = all notes)
  double beat = 0.0;
  std::string difficultyFile;
};

// Where a bundle VTR can read came from, best first.
enum class BundleOrigin {
  Android,          // Quest bundle in the song folder (shipped, or written by the Vivify Quest converter)
  VivifyConverted,  // Vivify-Quest's on-device conversion cache
  Unnamed,          // a Unity bundle in the song folder with a non-standard name (platform read at convert time)
  Pc,               // original PC bundle, not converted yet: VTR retargets a private copy
};
char const* ToString(BundleOrigin origin);

struct BundleChoice {
  std::filesystem::path path;
  BundleOrigin origin = BundleOrigin::Android;
};

struct BundleInfo {
  std::optional<std::filesystem::path> android;    // Quest bundle (name contains "android")
  std::optional<std::filesystem::path> converted;  // Vivify's on-device conversion
  std::vector<std::filesystem::path> windows;      // PC bundles, best first (2021 before 2019)
  std::vector<std::filesystem::path> unnamed;      // other files that are Unity bundles
  uint32_t androidCrc = 0;                         // Info.dat assetBundle checksum, 0 when absent
  // The bundle VTR converts from: Quest bundle, then Vivify's conversion, then
  // an unnamed bundle, then the PC bundle (retargeted by VTR).
  std::optional<BundleChoice> Best() const;
  // Every bundle VTR can read, Best() first, then PC bundles (which always
  // hold the map's original prefabs), then the rest.
  std::vector<BundleChoice> Candidates() const;
  std::optional<std::filesystem::path> QuestBundle() const {
    auto b = Best();
    return b ? std::optional<std::filesystem::path>(b->path) : std::nullopt;
  }
};

// True when the file starts with Unity's "UnityFS" archive signature.
bool IsUnityBundle(std::filesystem::path const& file);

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
  std::vector<NoteAssignment> notes;    // 0.2.0: in beat order, all difficulties
  std::vector<ColorScheme> colorSchemes;
  std::string coverFile;  // Info.dat cover image, relative to the folder ("" = none)
  bool eligible = false;
  std::string ineligibleReason;
  Report report;

  // First non-additive-or-additive assignment per hand (earliest beat).
  std::optional<SaberAssignment> PrimaryFor(Hand hand) const;
  std::string DisplayName() const;
  json::Value ToJson() const;
  // True when the map assigns a custom saber model or trail.
  bool HasCustomSaber() const;
  // 0.2.0: true when the map assigns note or bomb prefabs.
  bool HasCustomNotes() const;
  // Earliest assignment of `kind` (preferring one without a track), or nullopt.
  std::optional<NoteAssignment> PrimaryNote(NoteKind kind) const;
  // Full round-trippable form for the on-device index cache.
  json::Value ToCacheJson() const;
  static std::optional<MapEntry> FromCacheJson(json::Value const& v);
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
  // Previous IndexResult::cache. Folders whose stamp (folder, Info.dat and
  // Vivify-conversion modification times) is unchanged are reused from it
  // instead of being read again, so only new or changed maps are indexed.
  json::Value const* cache = nullptr;
};

struct IndexResult {
  std::vector<MapEntry> maps;  // Vivify maps only (eligible and ineligible)
  size_t scannedFolders = 0;
  bool cancelled = false;
  size_t reused = 0, indexed = 0;  // from the cache / read again
  json::Value cache;               // pass back as Options::cache next time
  Report report;
  size_t EligibleCount() const;
};

// Vivify's ConvertedBundles/<prefix> name for a song folder.
std::string ConvertedPrefix(std::string_view folderName);

MapEntry IndexMapFolder(std::filesystem::path const& folder, Options const& options);
IndexResult IndexAll(Options const& options);

// Parses the custom events of one difficulty JSON document (v2, v3 or v4
// layout) and appends the saber assignments found. Exposed for tests.
// 0.2.0: note, chain and bomb prefab assignments.
void CollectNoteAssignments(json::Value const& difficulty, std::string const& file, std::vector<NoteAssignment>& out,
                            size_t maxNotes = 512);
void CollectSaberAssignments(json::Value const& difficulty, std::string const& file, std::vector<SaberAssignment>& out,
                             Report& report, size_t maxSabers);

}  // namespace vtr::index
