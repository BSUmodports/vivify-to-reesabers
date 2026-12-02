#pragma once
// Software preview renderer: draws converted saber geometry into an RGBA image
// on the CPU (orthographic, z-buffered, simple lighting). The Quest menu shows
// the image in a normal UI image, so the preview creates no GameObjects,
// meshes, materials or custom components in the game world.

#include <cstdint>
#include <vector>

#include "vtr/Converter.hpp"

namespace vtr::render {

struct View {
  int size = 192;          // square image, pixels
  float yawDegrees = 0;    // rotation about the blade's long axis' vertical (spin)
  bool bottomUp = true;    // Unity texture row order
  size_t maxTriangles = 60000;  // larger models draw a subset (preview only)
};

// RGBA32, size*size*4 bytes, transparent background. Blade (+Z) points up.
std::vector<uint8_t> Draw(std::vector<PreviewModel> const& models, View const& view);

}  // namespace vtr::render
