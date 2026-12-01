#include "vtr/Version.hpp"

#include <cctype>
#include <cstdlib>

namespace vtr::version {

std::string SemVer::ToString() const {
  std::string s = std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
  if (!prerelease.empty()) s += "-" + prerelease;
  return s;
}

namespace {
bool ReadInt(std::string_view& s, int& out) {
  size_t i = 0;
  while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) i++;
  if (i == 0 || i > 9) return false;
  out = std::atoi(std::string(s.substr(0, i)).c_str());
  s.remove_prefix(i);
  return true;
}
}  // namespace

std::optional<SemVer> Parse(std::string_view text) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
  if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) text.remove_prefix(1);
  SemVer v;
  if (!ReadInt(text, v.major)) return std::nullopt;
  if (text.empty() || text.front() != '.') return std::nullopt;
  text.remove_prefix(1);
  if (!ReadInt(text, v.minor)) return std::nullopt;
  if (!text.empty() && text.front() == '.') {
    text.remove_prefix(1);
    if (!ReadInt(text, v.patch)) return std::nullopt;
  }
  if (!text.empty() && text.front() == '-') {
    text.remove_prefix(1);
    auto plus = text.find('+');
    v.prerelease = std::string(text.substr(0, plus));
    if (v.prerelease.empty()) return std::nullopt;
    text = plus == std::string_view::npos ? std::string_view() : text.substr(plus);
  }
  if (!text.empty() && text.front() == '+') text = {};
  if (!text.empty()) return std::nullopt;
  return v;
}

int Compare(SemVer const& a, SemVer const& b) {
  auto cmp = [](int x, int y) { return x < y ? -1 : (x > y ? 1 : 0); };
  if (int c = cmp(a.major, b.major)) return c;
  if (int c = cmp(a.minor, b.minor)) return c;
  if (int c = cmp(a.patch, b.patch)) return c;
  if (a.prerelease == b.prerelease) return 0;
  if (a.prerelease.empty()) return 1;
  if (b.prerelease.empty()) return -1;
  return a.prerelease < b.prerelease ? -1 : 1;
}

std::optional<SemVer> ParseGameVersion(std::string_view text) {
  auto underscore = text.find('_');
  if (underscore != std::string_view::npos) text = text.substr(0, underscore);
  auto v = Parse(text);
  if (v) v->prerelease.clear();
  return v;
}

GateResult CheckGameVersion(std::string_view reported) {
  auto v = ParseGameVersion(reported);
  if (!v) return GateResult::UnknownGame;
  for (auto const* supported : kSupportedGameVersions) {
    if (Compare(*v, *Parse(supported)) == 0) return GateResult::Supported;
  }
  return GateResult::UnsupportedGame;
}

DependencyState CheckReeSabers(std::optional<std::string> const& installedVersion) {
  if (!installedVersion) return DependencyState::Missing;
  auto v = Parse(*installedVersion);
  if (!v) return DependencyState::Unparseable;
  return Compare(*v, *Parse(kMinReeSabers)) < 0 ? DependencyState::TooOld : DependencyState::Ok;
}

std::string Describe(DependencyState s) {
  switch (s) {
    case DependencyState::Ok: return "ok";
    case DependencyState::Missing: return "ReeSabers is not installed (VTR needs ReeSabers 0.4.0 or newer)";
    case DependencyState::TooOld: return "ReeSabers is older than 0.4.0; update ReeSabers";
    case DependencyState::Unparseable: return "ReeSabers reported a version VTR cannot read";
  }
  return "unknown";
}

}  // namespace vtr::version
