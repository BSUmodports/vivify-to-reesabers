#pragma once
// Animation conversion (VTR 0.1.0). Map prefabs animate with AnimationClips;
// ReeSabers has no keyframe animation, but it has two time-based features:
//  * groups (reezonate.empty) with RotationSpeed: a constant spin,
//  * drivers with valueType 9 "Time loop" that map a looping value to scale,
//    alpha and colour curves.
// Sampled clips (see AnimationClipInfo) are fitted to those; everything else
// is reported as unsupported, track by track, without blocking the rest.

#include <string>
#include <vector>

#include "vtr/Diagnostics.hpp"
#include "vtr/SaberSource.hpp"

namespace vtr::animation {

struct Spin {
  int node = -1;
  std::string clip;
  index::Vec3 pivot;          // saber space
  index::Vec3 degreesPerSec;  // saber-space axes
  float maxErrorDeg = 0;
  bool looping = true;
};

struct CurvePoint {
  float time = 0;  // 0..1 across one loop
  Vec4 value{};    // scale: x; colour: rgba
};

// A looping value for a Time-loop driver: uniform scale or colour.
struct Loop {
  enum class Kind { Scale, Color } kind = Kind::Scale;
  int node = -1;
  std::string clip, property;
  float period = 1;  // seconds per loop
  std::vector<CurvePoint> curve;
};

struct UvScroll {
  int node = -1;
  std::string clip;
  float u = 0, v = 0;  // units per second
};

struct Plan {
  std::vector<Spin> spins;
  std::vector<Loop> loops;
  std::vector<UvScroll> scrolls;
  size_t clips = 0, tracks = 0, converted = 0, unsupported = 0;

  // Innermost spin whose node is `node` or an ancestor of it; nullptr if none.
  Spin const* SpinFor(HandSource const& hand, int node) const;
};

Plan Analyze(HandSource const& hand, Report& report, std::string const& subject);

}  // namespace vtr::animation
