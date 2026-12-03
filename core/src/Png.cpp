#include "vtr/Png.hpp"

#include <cstring>

#include <algorithm>

#include "vtr/Hash.hpp"

namespace vtr::png {

namespace {
void Be32(std::string& s, uint32_t v) {
  for (int i = 3; i >= 0; i--) s.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}
void Chunk(std::string& out, char const* type, std::string const& data) {
  Be32(out, static_cast<uint32_t>(data.size()));
  std::string body = std::string(type, 4) + data;
  out += body;
  Be32(out, hash::Crc32(body));
}
}  // namespace

std::string EncodeRgba(uint32_t width, uint32_t height, uint8_t const* rgba) {
  // Filtered scanlines: filter byte 0 + row.
  size_t const row = static_cast<size_t>(width) * 4;
  std::string raw;
  raw.reserve((row + 1) * height);
  for (uint32_t y = 0; y < height; y++) {
    raw.push_back('\0');
    raw.append(reinterpret_cast<char const*>(rgba + y * row), row);
  }
  // zlib stream of stored blocks.
  std::string z = {'\x78', '\x01'};
  size_t pos = 0;
  do {
    size_t n = std::min<size_t>(65535, raw.size() - pos);
    bool last = pos + n == raw.size();
    z.push_back(last ? '\x01' : '\x00');
    z.push_back(static_cast<char>(n & 0xFF));
    z.push_back(static_cast<char>(n >> 8));
    z.push_back(static_cast<char>(~n & 0xFF));
    z.push_back(static_cast<char>((~n >> 8) & 0xFF));
    z.append(raw, pos, n);
    pos += n;
  } while (pos < raw.size());
  uint32_t a = 1, b = 0;
  for (unsigned char c : raw) {
    a = (a + c) % 65521;
    b = (b + a) % 65521;
  }
  Be32(z, (b << 16) | a);

  std::string out("\x89PNG\r\n\x1a\n", 8);
  std::string ihdr;
  Be32(ihdr, width);
  Be32(ihdr, height);
  ihdr += std::string("\x08\x06\x00\x00\x00", 5);  // 8-bit, RGBA, deflate, adaptive, no interlace
  Chunk(out, "IHDR", ihdr);
  Chunk(out, "IDAT", z);
  Chunk(out, "IEND", "");
  return out;
}

bool Downscale(uint32_t width, uint32_t height, uint8_t const* rgba, uint32_t maxSide, uint32_t& outW, uint32_t& outH,
               std::string& out) {
  if (width <= maxSide && height <= maxSide) return false;
  uint32_t factor = (std::max(width, height) + maxSide - 1) / maxSide;
  outW = std::max(1u, width / factor);
  outH = std::max(1u, height / factor);
  out.assign(static_cast<size_t>(outW) * outH * 4, '\0');
  for (uint32_t y = 0; y < outH; y++)
    for (uint32_t x = 0; x < outW; x++)
      for (int c = 0; c < 4; c++) {
        uint32_t sum = 0, n = 0;
        for (uint32_t dy = 0; dy < factor && y * factor + dy < height; dy++)
          for (uint32_t dx = 0; dx < factor && x * factor + dx < width; dx++, n++)
            sum += rgba[((static_cast<size_t>(y) * factor + dy) * width + x * factor + dx) * 4 + c];
        out[(static_cast<size_t>(y) * outW + x) * 4 + c] = static_cast<char>(n ? sum / n : 0);
      }
  return true;
}

TrailTextureFix PrepareTrailTexture(std::string& rgba) {
  size_t const n = rgba.size() / 4;
  if (n == 0) return TrailTextureFix::Invisible;
  auto px = [&](size_t i, int c) { return static_cast<unsigned>(static_cast<uint8_t>(rgba[i * 4 + c])); };
  unsigned maxAlpha = 0, minAlpha = 255;
  for (size_t i = 0; i < n; i++) {
    maxAlpha = std::max(maxAlpha, px(i, 3));
    minAlpha = std::min(minAlpha, px(i, 3));
  }
  TrailTextureFix fix = TrailTextureFix::Unchanged;
  if (maxAlpha < 16 || minAlpha > 240) {
    for (size_t i = 0; i < n; i++) rgba[i * 4 + 3] = static_cast<char>(std::max({px(i, 0), px(i, 1), px(i, 2)}));
    fix = TrailTextureFix::AlphaFromBrightness;
  }
  double visible = 0;
  for (size_t i = 0; i < n; i++) visible += std::max({px(i, 0), px(i, 1), px(i, 2)}) / 255.0 * px(i, 3) / 255.0;
  if (visible / static_cast<double>(n) < 0.002) return TrailTextureFix::Invisible;
  return fix;
}

void RelayTrailForReeSabers(std::string& rgba, uint32_t& width, uint32_t& height) {
  // out(row r, col c) = in(row h-1-c, col w-1-r); out is h wide, w high.
  uint32_t const w = width, h = height;
  std::string out(rgba.size(), '\0');
  for (uint32_t r = 0; r < w; r++)
    for (uint32_t c = 0; c < h; c++)
      std::memcpy(out.data() + (static_cast<size_t>(r) * h + c) * 4,
                  rgba.data() + (static_cast<size_t>(h - 1 - c) * w + (w - 1 - r)) * 4, 4);
  rgba.swap(out);
  width = h;
  height = w;
}

void RotateCcw(std::string& rgba, uint32_t& width, uint32_t& height, int turns) {
  turns = ((turns % 4) + 4) % 4;
  for (int t = 0; t < turns; t++) {
    // One CCW turn: out(row r, col c) = in(row c, col w-1-r); out is h wide, w high.
    uint32_t const w = width, h = height;
    std::string out(rgba.size(), '\0');
    for (uint32_t r = 0; r < w; r++)
      for (uint32_t c = 0; c < h; c++)
        std::memcpy(out.data() + (static_cast<size_t>(r) * h + c) * 4,
                    rgba.data() + (static_cast<size_t>(c) * w + (w - 1 - r)) * 4, 4);
    rgba.swap(out);
    width = h;
    height = w;
  }
}

void Mirror(std::string& rgba, uint32_t width, uint32_t height, bool x, bool y) {
  if (rgba.size() < static_cast<size_t>(width) * height * 4) return;
  if (x)
    for (uint32_t r = 0; r < height; r++)
      for (uint32_t c = 0; c < width / 2; c++)
        for (int k = 0; k < 4; k++)
          std::swap(rgba[(static_cast<size_t>(r) * width + c) * 4 + k],
                    rgba[(static_cast<size_t>(r) * width + (width - 1 - c)) * 4 + k]);
  if (y)
    for (uint32_t r = 0; r < height / 2; r++)
      std::swap_ranges(rgba.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(r) * width * 4),
                       rgba.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(r + 1) * width * 4),
                       rgba.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(height - 1 - r) * width * 4));
}

std::string AlphaAsGrey(std::string const& rgba) {
  std::string out(rgba.size(), '\0');
  for (size_t i = 0; i + 3 < rgba.size(); i += 4) out[i] = out[i + 1] = out[i + 2] = out[i + 3] = rgba[i + 3];
  return out;
}

}  // namespace vtr::png
