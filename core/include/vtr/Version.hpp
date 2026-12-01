#pragma once
// Version parsing and VTR's compatibility policy. VTR's own version, the Beat
// Saber version, Vivify-Quest's version and ReeSabers' version are distinct
// and must never be compared with each other.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vtr::version {

struct SemVer {
  int major = 0, minor = 0, patch = 0;
  std::string prerelease;  // "" for releases
  std::string ToString() const;
};

// Accepts "1.2.3", "v1.2.3", "1.2.3-beta.1", "1.2.3+meta", "1.2" (patch 0).
std::optional<SemVer> Parse(std::string_view text);
// -1, 0, 1. A prerelease sorts before its release.
int Compare(SemVer const& a, SemVer const& b);

// Beat Saber reports "1.40.8_7379" (game version, then build number).
std::optional<SemVer> ParseGameVersion(std::string_view text);

// VTR 0.0.1 through 0.4.x: Beat Saber 1.40.8 only (roadmap section 1).
inline constexpr char const* kSupportedGameVersions[] = {"1.40.8"};
// Minimum ReeSabers version (dependency floor, not a VTR milestone).
inline constexpr char const* kMinReeSabers = "0.4.0";

enum class GateResult { Supported, UnsupportedGame, UnknownGame };
GateResult CheckGameVersion(std::string_view reported);

enum class DependencyState { Ok, Missing, TooOld, Unparseable };
DependencyState CheckReeSabers(std::optional<std::string> const& installedVersion);

std::string Describe(DependencyState s);

}  // namespace vtr::version
