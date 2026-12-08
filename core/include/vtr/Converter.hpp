#pragma once
// Saber conversion pipeline (VTR 0.0.1 models, 0.0.2 trails). Pure and
// platform-independent: the Quest mod and the Unix parity harness call this
// same function with the same SaberSource, so their results are comparable.

#include <optional>
#include <string>
#include <vector>

#include "vtr/Diagnostics.hpp"
#include "vtr/MapIndex.hpp"
#include "vtr/Metrics.hpp"
#include "vtr/ReeSabers.hpp"
#include "vtr/SaberSource.hpp"

namespace vtr {

struct ConvertOptions {
  std::string vtrVersion = "0.0.0";
  bool convertModels = true;  // 0.0.1
  bool convertTrails = true;  // 0.0.2
  bool trailTextures = true;  // embed trail textures (off: plain trail in the saber colour)
  // Turn applied to the whole converted saber (degrees, Unity Euler order).
  // Players reported converted models upside down in ReeSabers and fixed
  // them with a 180-degree turn around Z, so that is the default.
  // fenzo here: Claude was wrong above me; rotating around Z makes it spin. We need to mirror on Z, which is different. 
  // We can accomplish this by flipping it 180 degrees around either X or Y.
  //This flips it upside down, which is now visually right side up. You're welcome.
  index::Vec3 modelRotation {180, 0, 0};
};

enum class ConversionStatus { Success, PartialSuccess, Failed };
char const* ToString(ConversionStatus s);

// What the preview renders: the converted geometry (Unity space), one entry
// per output model module.
struct PreviewModel {
  std::string hand;  // "left" / "right" / "both"
  MeshData mesh;     // one submesh per module
  std::vector<Color> submeshColors;  // what each module looks like (saber colour shown as the game default)
};

struct ConversionResult {
  ConversionStatus status = ConversionStatus::Failed;
  std::vector<reesabers::Package> packages;
  std::vector<reesabers::ValidationResult> validations;
  std::vector<PreviewModel> preview;
  metrics::Metrics metrics;
  Report report;
  json::Value provenance;
  // 0.1.0: the colour information found, kept for later export modes:
  // map colour schemes, per-material colour behaviour and fixed colours.
  json::Value colors;

  // Normalised result for CLI/Quest parity comparison: package and model
  // hashes, counts, metric values and diagnostic/property codes. Excludes
  // absolute paths, timestamps and anything platform-specific.
  json::Value ToParityJson() const;
};

ConversionResult Convert(index::MapEntry const& map, SaberSource const& source, ConvertOptions const& options);

// VTR 0.2.0, "Vivify Notes -> Reenotes": the target is ReeSabers 0.4's own
// Note and Bomb presets (confirmed with the user; no separate "Reenotes" mod
// was found). Makes up to two packages: a Notes preset (arrow, dot, chain
// head/link/tail parts) and a Bomb preset. A separate job from Convert().
ConversionResult ConvertNotes(index::MapEntry const& map, NotesSource const& source, ConvertOptions const& options);

}  // namespace vtr
