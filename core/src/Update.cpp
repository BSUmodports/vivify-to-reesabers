#include "vtr/Update.hpp"

#include "vtr/Version.hpp"
#include "vtr/Zip.hpp"

namespace vtr::update {

std::optional<NightlyInfo> ParseNightlyInfo(json::Value const& v, std::string& error) {
  if (v.GetString("format").value_or("") != "vtr-nightly/1") {
    error = "not a vtr-nightly/1 document";
    return std::nullopt;
  }
  NightlyInfo n;
  n.version = v.GetString("version").value_or("");
  n.commit = v.GetString("commit").value_or("");
  n.qmod = v.GetString("qmod").value_or("");
  n.sha256 = v.GetString("sha256").value_or("");
  n.gameVersion = v.GetString("gameVersion").value_or("");
  n.builtAt = static_cast<int64_t>(v.GetNumber("builtAt").value_or(0));
  n.channel = v.GetString("channel").value_or("nightly");
  n.branch = v.GetString("branch").value_or("");
  n.subject = v.GetString("subject").value_or("");
  if (n.commit.size() < 7 || n.qmod.empty() || n.sha256.size() != 64 || n.builtAt <= 0) {
    error = "nightly.json is incomplete";
    return std::nullopt;
  }
  return n;
}

bool ShouldInstall(NightlyInfo const& nightly, RunningBuild const& running) {
  if (running.commit.empty()) return false;  // local/dev build: never replaced automatically
  if (nightly.commit == running.commit) return false;
  return nightly.builtAt > running.builtAt;
}

bool SatisfiesRange(std::string const& installed, std::string const& rangeIn) {
  std::string range;
  for (char c : rangeIn)
    if (c != ' ') range += c;
  if (range.empty() || range == "*") return true;
  auto have = version::Parse(installed);
  if (!have) return false;
  auto bare = [&](size_t skip) { return version::Parse(range.substr(skip)); };
  if (range.rfind(">=", 0) == 0) {
    auto want = bare(2);
    return want && version::Compare(*have, *want) >= 0;
  }
  if (range[0] == '^') {
    auto want = bare(1);
    if (!want || version::Compare(*have, *want) < 0) return false;
    if (want->major > 0) return have->major == want->major;
    if (want->minor > 0) return have->major == 0 && have->minor == want->minor;
    return have->major == 0 && have->minor == 0 && have->patch == want->patch;
  }
  auto want = bare(0);
  return want && version::Compare(*have, *want) == 0;
}

QmodCheck InspectQmod(std::string const& bytes, std::string const& expectedId, std::string const& gameVersion) {
  QmodCheck c;
  std::string error;
  zip::ReadLimits limits;
  limits.maxEntries = 64;
  limits.maxTotalBytes = 256ull * 1024 * 1024;
  auto files = zip::ReadAny(bytes, error, limits);
  if (!files) {
    c.error = "the download is not a readable QMOD: " + error;
    return c;
  }
  auto mj = files->find("mod.json");
  if (mj == files->end()) {
    c.error = "the QMOD has no mod.json";
    return c;
  }
  auto parsed = json::Parse(mj->second);
  if (!parsed.value) {
    c.error = "the QMOD's mod.json is not valid JSON";
    return c;
  }
  auto const& mod = *parsed.value;
  c.id = mod.GetString("id").value_or("");
  c.version = mod.GetString("version").value_or("");
  c.packageVersion = mod.GetString("packageVersion").value_or("");
  if (c.id != expectedId) {
    c.error = "the download is not a " + expectedId + " QMOD (id '" + c.id + "')";
    return c;
  }
  if (c.packageVersion.substr(0, c.packageVersion.find('_')) != gameVersion) {
    c.error = "the download is for Beat Saber " + c.packageVersion + ", not " + gameVersion;
    return c;
  }
  if (auto const* deps = mod.Find("dependencies"))
    for (auto const& d : deps->AsArray())
      if (auto id = d.GetString("id")) c.dependencies.emplace_back(*id, d.GetString("version").value_or("*"));
  if (auto const* late = mod.Find("lateModFiles"))
    for (auto const& f : late->AsArray())
      if (f.IsString() && files->count(f.AsString())) {
        c.libraryName = f.AsString();
        break;
      }
  if (c.libraryName.empty() || c.libraryName.find('/') != std::string::npos) {
    c.error = "the QMOD holds no library listed in lateModFiles";
    return c;
  }
  c.libraryBytes = files->at(c.libraryName);
  if (c.libraryBytes.size() < 64 || c.libraryBytes.compare(0, 4, "\x7f" "ELF") != 0) {
    c.error = "the QMOD's library is not an ELF shared object";
    return c;
  }
  c.ok = true;
  return c;
}

}  // namespace vtr::update
