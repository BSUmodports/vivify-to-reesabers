#pragma once
// ReeSabers output adapter: the only place that knows ReeSabers' preset layout.
//
// ReeSabers is closed source. Everything here is derived from observable,
// version-stamped artefacts, not from a published schema:
//  * Quest preset folder: /sdcard/ModData/com.beatgames.beatsaber/Mods/ReeSabers/Presets/
//    (fileCopies destination in the generated preset QMODs of SyncBS/SY-Sabers).
//  * Module ids and config keys: real exported presets (ModVersion 0.3.9 and
//    0.3.18 in SyncBS/SY-Sabers and iza-ttv/ReeSabers-presets).
//  * 0.4 layout (Version 2, RootSettings.Type, Roots[], reezonate.custom-model
//    with MeshSettings.modelId naming a .glb under geometry/ inside a stored
//    .reesaber zip): ReeSaber Studio's exporter, a community tool.
// The format is therefore marked UNVERIFIED until a preset written by VTR has
// been loaded by a real ReeSabers 0.4.0+ install on Quest (docs/VERIFICATION.md).

#include <optional>
#include <string>
#include <vector>

#include "vtr/Animation.hpp"
#include "vtr/Diagnostics.hpp"
#include "vtr/Materials.hpp"
#include "vtr/Json.hpp"
#include "vtr/SaberSource.hpp"
#include "vtr/Zip.hpp"

namespace vtr::reesabers {

inline constexpr char const* kPresetsDir = "/sdcard/ModData/com.beatgames.beatsaber/Mods/ReeSabers/Presets";
inline constexpr char const* kPresetModVersion = "0.4.0";
inline constexpr char const* kPackageExtension = ".reesaber";
inline constexpr bool kFormatVerifiedInGame = false;

inline constexpr char const* kModuleCustomModel = "reezonate.custom-model";
inline constexpr char const* kModuleSimpleTrail = "reezonate.simple-trail";
inline constexpr char const* kModuleGroup = "reezonate.empty";
inline constexpr int kRootSaber = 0;
// ReeSabers 0.4 note and bomb presets (RootSettings.Type 7 / 12). A notes
// preset has one root per note part. Source: ReeSaber Studio (community tool),
// not an official ReeSabers document.
inline constexpr int kRootNotes = 7;  // also the note body part
inline constexpr int kRootNoteArrow = 8;
inline constexpr int kRootNoteDot = 9;
inline constexpr int kRootChainHead = 10;
inline constexpr int kRootChainLink = 11;
inline constexpr int kRootBomb = 12;
inline constexpr int kRootChainTail = 13;

json::Value Transform(index::Vec3 position = {}, index::Vec3 rotationEuler = {}, index::Vec3 scale = {1, 1, 1});

// A reezonate.custom-model module showing geometry/<modelId>, optionally
// textured with textures/<textureId> as its main texture.
json::Value CustomModelModule(std::string const& name, std::string const& modelId, std::string const& textureId = "");

// An outline as ReeSaber Studio builds one: the same model inflated
// (MeshSettings.inflate, taken to be millimetres; unverified), showing its
// back faces, no depth write, drawn before the model, in a fixed colour.
// `modelSize` (largest extent, metres) caps the width at 2 % of it: shader
// outline widths use the shader's own scale (Get Your Wish's 0.125 on a 0.5 m
// note would be a quarter of the note), while Studio's outlines are 1-2.5 %.
json::Value OutlineModule(std::string const& name, std::string const& modelId, Color color, float widthMetres,
                          float modelSize);

struct TrailConversion {
  json::Value module;  // reezonate.simple-trail
};

struct Package {
  std::string presetName;
  std::string fileName;  // "<slug>.reesaber"
  json::Value preset;    // preset.json
  std::vector<zip::Entry> geometry;  // geometry/<id>.glb
  std::vector<zip::Entry> textures;  // textures/<id>.png
  std::string bytes;     // the .reesaber archive, filled by Finish()
  void Finish();
};

// Adds a PNG as textures/<id> (identical images are stored once) and returns
// the id to put in a *TextureId field. Texture ids are file names, as in
// ReeSaber Studio's .reesaber export.
std::string AddTexture(Package& pkg, std::string const& name, std::string const& png);

// Converts one Vivify trail (AssignObjectPrefab saber.trail*) into a
// reezonate.simple-trail module, recording the fate of every property. When
// `pkg` is given and the trail material's texture was read, it is embedded.
TrailConversion ConvertTrail(TrailSource const& trail, Report& report, std::string const& subject,
                             Package* pkg = nullptr, bool useTexture = true);

// ReeSabers 0.4 group: moves `children` together, positioned at `pivot`, and
// spins them at `degreesPerSec` (RotationSpeed, omitted when all zero).
json::Value GroupModule(std::string const& name, index::Vec3 pivot, index::Vec3 degreesPerSec,
                        std::vector<json::Value> children);

struct MaterialTextures {
  std::string main, normal, glow, metallic;  // texture ids ("" = none)
};
// Writes a material mapping into a reezonate.custom-model module: surface,
// transparency, culling, texture slots, tiling, UV scroll and colour mode.
void ApplyMaterial(json::Value& module, materials::Mapping const& mapping, MaterialTextures const& textures);

// Puts a Time-loop driver (valueType 9) on a model module's first driver slot.
void ApplyLoopDriver(json::Value& module, animation::Loop const& loop);
// Sets a model module's UV scroll (units per second).
void ApplyUvScroll(json::Value& module, float u, float v);

Package NewPackage(std::string const& presetName, std::string const& fileStem, std::string const& description,
                   int rootType = kRootSaber);
void AddModule(Package& pkg, json::Value module);
// Adds to the root of `rootType`, creating that root (note parts) if needed.
void AddModule(Package& pkg, int rootType, json::Value module);

struct ValidationResult {
  bool ok = false;
  std::string error;
  size_t modules = 0, models = 0, trails = 0, textures = 0, groups = 0;
  size_t triangles = 0, vertices = 0;
};

// Re-reads finished package bytes and checks: stored zip with safe names,
// preset.json parses, Version 2 / saber root, known module ids, every
// modelId resolves to a valid .glb inside geometry/, no stray files.
ValidationResult Validate(std::string const& packageBytes);

}  // namespace vtr::reesabers
