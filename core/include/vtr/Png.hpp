#pragma once
// Minimal PNG writer (8-bit RGBA, stored deflate blocks). Used on Quest to
// save textures read on the CPU, so no GPU readback or Unity image encoder
// is involved.

#include <cstdint>
#include <string>

namespace vtr::png {

// `rgba` is width*height*4 bytes, rows top to bottom.
std::string EncodeRgba(uint32_t width, uint32_t height, uint8_t const* rgba);

// Box-downscales so neither side exceeds maxSide. Rows top to bottom.
// Returns false (and leaves out untouched) when no scaling is needed.
bool Downscale(uint32_t width, uint32_t height, uint8_t const* rgba, uint32_t maxSide, uint32_t& outW, uint32_t& outH,
               std::string& out);

}  // namespace vtr::png
