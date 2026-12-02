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

enum class TrailTextureFix { Unchanged, AlphaFromBrightness, Invisible };

// Trail textures from map shaders are often made for additive blending: RGB
// carries the shape and alpha is 0 everywhere, or the image is nearly black.
// In ReeSabers such a texture can make the trail vanish. With no usable alpha,
// alpha is taken from brightness; when the result would still be invisible
// (mean of brightness x alpha under 2 %), returns Invisible and the caller
// should not use the texture. `rgba` is width*height*4, modified in place.
TrailTextureFix PrepareTrailTexture(std::string& rgba);

}  // namespace vtr::png
