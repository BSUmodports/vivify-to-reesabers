#pragma once

#include <optional>
#include <string>

namespace vtr {

struct Color {
  float r = 1, g = 1, b = 1, a = 1;
  bool operator==(Color const&) const = default;
};

// "#RRGGBB" / "RRGGBBAA" (v4 map colour schemes). nullopt when malformed.
std::optional<Color> ParseHexColor(std::string const& text);
std::string ToHex(Color const& c);  // "#rrggbbaa"

}  // namespace vtr
