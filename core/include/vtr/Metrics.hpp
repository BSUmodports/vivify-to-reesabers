#pragma once
// Output statistics for the preview panel, computed from the converted output.

#include <optional>
#include <string>
#include <vector>

#include "vtr/Json.hpp"
#include "vtr/SaberSource.hpp"

namespace vtr::metrics {

// Triangles merged into quads when two share an edge and are coplanar
// (normals within ~0.5 degrees); everything else counts as one polygon.
// Unity stores only triangles, so "polygons" is a derived, documented figure.
size_t PolygonCount(MeshData const& mesh);

struct FpsEstimate {
  double costMs = 0;          // estimated extra GPU+CPU time per frame
  double budgetPercent = 0;   // of a 90 Hz frame (11.1 ms)
  double estimatedFps = 0;    // at a 90 Hz target with the baseline below
  std::string basis;          // human-readable assumptions
};

struct Inputs {
  size_t triangles = 0;     // both hands, as rendered
  size_t drawCalls = 0;     // primitives/modules rendered
  size_t trails = 0;        // trail modules (transparent, overdraw)
};

// Transparent heuristic for Quest 2 at 90 Hz; never a measurement. Returns
// nullopt when there is nothing to estimate from.
std::optional<FpsEstimate> EstimateFps(Inputs const& in);

struct Metrics {
  std::optional<size_t> triangles, polygons, vertices;
  std::optional<size_t> convertedShaderCount;  // distinct ReeSabers materials in the output
  std::optional<size_t> sourceShaderCount;     // distinct Unity shaders the converted parts used
  std::optional<FpsEstimate> fps;
  // 0.1.0
  std::optional<size_t> materials;           // model modules (one per material and group)
  std::optional<size_t> textures;            // embedded textures
  std::optional<size_t> animationTracks;     // animated values found
  std::optional<size_t> animationsConverted; // turned into spins, drivers or scrolls
  json::Value ToJson() const;
};

}  // namespace vtr::metrics
