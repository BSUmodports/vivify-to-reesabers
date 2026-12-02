#pragma once
// Nightly auto-update logic shared by the Quest updater and the tests.
//
// CI's nightly workflow publishes a rolling GitHub pre-release tagged
// "nightly" holding the QMOD and nightly.json:
//   {"format":"vtr-nightly/1","version":"0.1.0","commit":"<sha>",
//    "builtAt":<unix seconds>,"qmod":"<file name>","sha256":"<hex>",
//    "gameVersion":"1.40.8"}
// The updater installs it when it is a different commit built later than the
// running build, after checking the download.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "vtr/Json.hpp"

namespace vtr::update {

struct NightlyInfo {
  std::string version, commit, qmod, sha256, gameVersion;
  int64_t builtAt = 0;
  // Optional (dev builds): build channel, branch and the commit's subject line.
  std::string channel, branch, subject;
};

std::optional<NightlyInfo> ParseNightlyInfo(json::Value const& v, std::string& error);

struct RunningBuild {
  std::string commit;  // "" for a local build
  int64_t builtAt = 0;
};

// True when `nightly` should replace the running build: a different commit
// built later. A local build (no commit) never auto-updates.
bool ShouldInstall(NightlyInfo const& nightly, RunningBuild const& running);

// "^1.2.3", ">=1.2.3", "1.2.3", "*": does `installed` satisfy it?
bool SatisfiesRange(std::string const& installed, std::string const& range);

struct QmodCheck {
  bool ok = false;
  std::string error;
  std::string id, version, packageVersion;
  std::string libraryName;   // from lateModFiles
  std::string libraryBytes;  // the .so to install
  std::vector<std::pair<std::string, std::string>> dependencies;  // id, version range
};

// Unzips and checks a QMOD: mod.json present, id == expectedId, built for
// `gameVersion` (packageVersion "1.40.8_7379" matches "1.40.8"), and the
// library it lists is inside and looks like an ELF shared object.
QmodCheck InspectQmod(std::string const& bytes, std::string const& expectedId, std::string const& gameVersion);

}  // namespace vtr::update
