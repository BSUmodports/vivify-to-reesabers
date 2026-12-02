#include "vtr/Metrics.hpp"

#include <cmath>
#include <map>
#include <utility>

namespace vtr::metrics {

namespace {
struct V {
  double x, y, z;
};
V Sub(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V Cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
}  // namespace

size_t PolygonCount(MeshData const& mesh) {
  size_t polygons = 0;
  auto P = [&](uint32_t i) { return V{mesh.positions[i * 3], mesh.positions[i * 3 + 1], mesh.positions[i * 3 + 2]}; };
  for (auto const& tri : mesh.submeshes) {
    size_t const n = tri.size() / 3;
    std::vector<V> normal(n);
    std::vector<bool> degenerate(n, false);
    for (size_t t = 0; t < n; t++) {
      V c = Cross(Sub(P(tri[t * 3 + 1]), P(tri[t * 3])), Sub(P(tri[t * 3 + 2]), P(tri[t * 3])));
      double len = std::sqrt(c.x * c.x + c.y * c.y + c.z * c.z);
      if (len < 1e-12) degenerate[t] = true;
      else normal[t] = {c.x / len, c.y / len, c.z / len};
    }
    // Undirected edge -> first triangle that has it.
    std::map<std::pair<uint32_t, uint32_t>, size_t> edgeOwner;
    std::vector<bool> merged(n, false);
    size_t quads = 0;
    for (size_t t = 0; t < n; t++) {
      if (degenerate[t]) continue;
      for (int e = 0; e < 3 && !merged[t]; e++) {
        uint32_t a = tri[t * 3 + e], b = tri[t * 3 + (e + 1) % 3];
        auto key = a < b ? std::make_pair(a, b) : std::make_pair(b, a);
        auto it = edgeOwner.find(key);
        if (it == edgeOwner.end()) {
          edgeOwner.emplace(key, t);
          continue;
        }
        size_t o = it->second;
        if (merged[o] || o == t) continue;
        double dot = normal[t].x * normal[o].x + normal[t].y * normal[o].y + normal[t].z * normal[o].z;
        if (dot > 0.99996) {  // cos(0.5 deg)
          merged[t] = merged[o] = true;
          quads++;
        }
      }
    }
    polygons += n - quads;  // each merged pair becomes one polygon
  }
  return polygons;
}

std::optional<FpsEstimate> EstimateFps(Inputs const& in) {
  if (in.triangles == 0 && in.trails == 0) return std::nullopt;
  // Assumptions (documented in docs/METRICS.md):
  //  * Quest 2, 90 Hz, multiview stereo: one draw renders both eyes.
  //  * ~1.2 M triangles/frame for the whole game budget -> 9.3e-6 ms per triangle.
  //  * 0.02 ms CPU+GPU per draw call; 0.12 ms per transparent trail (overdraw).
  //  * A typical Vivify map leaves the game at ~9.0 ms/frame before sabers.
  constexpr double kMsPerTriangle = 11.1 / 1'200'000.0;
  constexpr double kMsPerDraw = 0.02;
  constexpr double kMsPerTrail = 0.12;
  constexpr double kBaselineMs = 9.0;
  constexpr double kFrameMs = 1000.0 / 90.0;
  FpsEstimate e;
  e.costMs = static_cast<double>(in.triangles) * kMsPerTriangle + static_cast<double>(in.drawCalls) * kMsPerDraw +
             static_cast<double>(in.trails) * kMsPerTrail;
  e.budgetPercent = e.costMs / kFrameMs * 100.0;
  double frame = kBaselineMs + e.costMs;
  e.estimatedFps = frame <= kFrameMs ? 90.0 : 1000.0 / frame;
  e.basis =
      "Estimate, not a measurement: Quest 2 at 90 Hz, ~1.2M triangles per frame, 0.02 ms per draw, 0.12 ms per trail, "
      "9 ms baseline for the rest of the map.";
  return e;
}

json::Value Metrics::ToJson() const {
  auto opt = [](std::optional<size_t> const& v) { return v ? json::Value(static_cast<uint64_t>(*v)) : json::Value(); };
  json::Value o = json::Value::MakeObject();
  o.Set("triangles", opt(triangles));
  o.Set("polygons", opt(polygons));
  o.Set("vertices", opt(vertices));
  o.Set("convertedShaderCount", opt(convertedShaderCount));
  o.Set("sourceShaderCount", opt(sourceShaderCount));
  o.Set("materials", opt(materials));
  o.Set("textures", opt(textures));
  o.Set("animationTracks", opt(animationTracks));
  o.Set("animationsConverted", opt(animationsConverted));
  if (fps) {
    json::Value f = json::Value::MakeObject();
    f.Set("costMs", std::round(fps->costMs * 1000.0) / 1000.0);
    f.Set("budgetPercent", std::round(fps->budgetPercent * 10.0) / 10.0);
    f.Set("estimatedFps", std::round(fps->estimatedFps * 10.0) / 10.0);
    f.Set("basis", fps->basis);
    o.Set("fpsEstimate", std::move(f));
  } else {
    o.Set("fpsEstimate", json::Value());
  }
  return o;
}

}  // namespace vtr::metrics
