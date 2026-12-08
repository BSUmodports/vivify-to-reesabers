#include "vtr/Render.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace vtr::render {

namespace {
struct P3 {
  float x, y, z;
};
}  // namespace

std::vector<uint8_t> Draw(std::vector<PreviewModel> const& models, View const& view) {
  int const S = std::max(8, view.size);
  std::vector<uint8_t> img(static_cast<size_t>(S) * S * 4, 0);
  std::vector<float> depth(static_cast<size_t>(S) * S, std::numeric_limits<float>::infinity());

  // Bounds over all models (saber space: x right, y up, z along the blade).
  float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f};
  size_t totalTris = 0;
  for (auto const& m : models) {
    for (size_t i = 0; i + 2 < m.mesh.positions.size(); i += 3)
      for (int k = 0; k < 3; k++) {
        if (!std::isfinite(m.mesh.positions[i + k])) continue;
        mn[k] = std::min(mn[k], m.mesh.positions[i + k]);
        mx[k] = std::max(mx[k], m.mesh.positions[i + k]);
      }
    totalTris += m.mesh.TriangleCount();
  }
  if (totalTris == 0 || mn[0] > mx[0]) return img;
  float const cx = (mn[0] + mx[0]) / 2, cy = (mn[1] + mx[1]) / 2, cz = (mn[2] + mx[2]) / 2;
  float extent = std::max({mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2], 1e-4f});
  float const scale = (S * 0.92f) / extent;
  size_t const stride = std::max<size_t>(1, (totalTris + view.maxTriangles - 1) / view.maxTriangles);

  float const yaw = view.yawDegrees * 3.14159265f / 180.0f;
  float const cs = std::cos(yaw), sn = std::sin(yaw);
  float const spacing = models.size() > 1 ? extent * 0.35f : 0.0f;
  // Saber space -> view: spin about the blade axis (z), blade drawn upright.
  auto project = [&](float x, float y, float z, float side) {
    x -= cx;
    y -= cy;
    z -= cz;
    float rx = x * cs - y * sn, ry = x * sn + y * cs;
    return P3{(rx + side) * scale + S / 2.0f, z * scale + S / 2.0f, ry};  // screen x, screen y (up), depth
  };
  float const light[3] = {0.45f, 0.75f, -0.5f};

  size_t triIndex = 0;
  for (size_t mi = 0; mi < models.size(); mi++) {
    auto const& m = models[mi];
    float const side = models.size() > 1 ? (mi == 0 ? -spacing : spacing) : 0.0f;
    for (size_t s = 0; s < m.mesh.submeshes.size(); s++) {
      Color c = s < m.submeshColors.size() ? m.submeshColors[s] : Color{0.85f, 0.88f, 0.95f, 1};
      auto const& tris = m.mesh.submeshes[s];
      for (size_t t = 0; t + 2 < tris.size(); t += 3, triIndex++) {
        if (triIndex % stride) continue;
        P3 v[3];
        bool bad = false;
        for (int k = 0; k < 3; k++) {
          uint32_t i = tris[t + k];
          if (static_cast<size_t>(i) * 3 + 2 >= m.mesh.positions.size()) {
            bad = true;
            break;
          }
          v[k] = project(m.mesh.positions[i * 3], m.mesh.positions[i * 3 + 1], m.mesh.positions[i * 3 + 2], side);
          bad |= !std::isfinite(v[k].x) || !std::isfinite(v[k].y) || !std::isfinite(v[k].z);
        }
        if (bad) continue;
        // Flat shading from the face normal (two-sided).
        float ax = v[1].x - v[0].x, ay = v[1].y - v[0].y, az = v[1].z - v[0].z;
        float bx = v[2].x - v[0].x, by = v[2].y - v[0].y, bz = v[2].z - v[0].z;
        float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
        float len = std::sqrt(nx * nx + ny * ny + nz * nz);
        float shade = 0.35f;
        if (len > 1e-12f) shade = 0.35f + 0.65f * std::fabs((nx * light[0] + ny * light[1] + nz * light[2]) / len);
        uint8_t col[3] = {static_cast<uint8_t>(std::clamp(c.r * shade, 0.0f, 1.0f) * 255),
                          static_cast<uint8_t>(std::clamp(c.g * shade, 0.0f, 1.0f) * 255),
                          static_cast<uint8_t>(std::clamp(c.b * shade, 0.0f, 1.0f) * 255)};
        float area = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y);
        if (std::fabs(area) < 1e-9f) continue;
        int x0 = std::max(0, static_cast<int>(std::floor(std::min({v[0].x, v[1].x, v[2].x}))));
        int x1 = std::min(S - 1, static_cast<int>(std::ceil(std::max({v[0].x, v[1].x, v[2].x}))));
        int y0 = std::max(0, static_cast<int>(std::floor(std::min({v[0].y, v[1].y, v[2].y}))));
        int y1 = std::min(S - 1, static_cast<int>(std::ceil(std::max({v[0].y, v[1].y, v[2].y}))));
        for (int y = y0; y <= y1; y++)
          for (int x = x0; x <= x1; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float w0 = ((v[1].x - px) * (v[2].y - py) - (v[2].x - px) * (v[1].y - py)) / area;
            float w1 = ((v[2].x - px) * (v[0].y - py) - (v[0].x - px) * (v[2].y - py)) / area;
            float w2 = 1.0f - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            float z = w0 * v[0].z + w1 * v[1].z + w2 * v[2].z;
            size_t pi = static_cast<size_t>(y) * S + x;
            if (z >= depth[pi]) continue;
            depth[pi] = z;
            int row = view.bottomUp ? y : S - 1 - y;
            uint8_t* o = &img[(static_cast<size_t>(row) * S + x) * 4];
            o[0] = col[0];
            o[1] = col[1];
            o[2] = col[2];
            o[3] = 255;
          }
      }
    }
  }
  return img;
}

}  // namespace vtr::render
