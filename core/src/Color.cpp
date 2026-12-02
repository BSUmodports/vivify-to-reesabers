#include "vtr/Color.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vtr {

std::optional<Color> ParseHexColor(std::string const& text) {
  std::string s = text;
  if (!s.empty() && s[0] == '#') s.erase(0, 1);
  if (s.size() != 6 && s.size() != 8) return std::nullopt;
  unsigned v[4] = {0, 0, 0, 255};
  for (size_t i = 0; i < s.size() / 2; i++) {
    unsigned x = 0;
    for (int k = 0; k < 2; k++) {
      char c = s[i * 2 + k];
      x <<= 4;
      if (c >= '0' && c <= '9') x |= c - '0';
      else if (c >= 'a' && c <= 'f') x |= c - 'a' + 10;
      else if (c >= 'A' && c <= 'F') x |= c - 'A' + 10;
      else return std::nullopt;
    }
    v[i] = x;
  }
  return Color{v[0] / 255.0f, v[1] / 255.0f, v[2] / 255.0f, v[3] / 255.0f};
}

std::string ToHex(Color const& c) {
  auto b = [](float f) { return static_cast<int>(std::lround(std::clamp(std::isfinite(f) ? f : 0.0f, 0.0f, 1.0f) * 255)); };
  char buf[16];
  std::snprintf(buf, sizeof(buf), "#%02x%02x%02x%02x", b(c.r), b(c.g), b(c.b), b(c.a));
  return buf;
}

}  // namespace vtr
