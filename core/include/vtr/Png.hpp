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

// Trail textures from map shaders are usually made for additive blending: the
// shape is in RGB on black, and alpha is either 0 everywhere or fully opaque.
// ReeSabers then draws the black too (a solid sheet). With no usable alpha
// (all transparent or all opaque), alpha is taken from brightness. Returns
// Invisible only when nothing at all would show (mean brightness x alpha
// under 0.2 %). `rgba` is width*height*4, modified in place.
TrailTextureFix PrepareTrailTexture(std::string& rgba);

// Beat Saber trail UVs run U along the trail's length and V across its width;
// ReeSabers' (as far as community tools show) run U across the width and V
// along the length. Re-lays the image so it shows the same way in ReeSabers.
// Rows top to bottom; width and height swap.
void RelayTrailForReeSabers(std::string& rgba, uint32_t& width, uint32_t& height);

// Turns the image `turns` quarter turns counter-clockwise (rows top to
// bottom). Width and height swap on odd turns.
void RotateCcw(std::string& rgba, uint32_t& width, uint32_t& height, int turns);

// Mirrors the image left-right (`x`) and/or top-bottom (`y`). Rows top to bottom.
void Mirror(std::string& rgba, uint32_t width, uint32_t height, bool x, bool y);

// Grey image of the alpha channel (R = G = B = A = alpha), for ReeSabers'
// opacity texture slot.
std::string AlphaAsGrey(std::string const& rgba);

}  // namespace vtr::png
