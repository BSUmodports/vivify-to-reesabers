#pragma once

#include <functional>
#include <optional>
#include <cstdint>
#include <string>

namespace VTR {

struct UpdateInfo {
  bool checked = false;
  bool available = false;
  std::string latestVersion;
  std::string releaseUrl;
  std::string error;
};

// Asks GitHub for the latest VTR release in the background and calls `done`
// on the main thread. Never downloads or installs anything: the Upgrade button
// only opens the release page after the player presses it.
void CheckForUpdate(std::function<void(UpdateInfo)> done);

// A published VTR build on a rolling release ("nightly" or "dev").
struct BuildUpdate {
  bool available = false;  // differs from (and, unless installing the latest, is newer than) this build
  bool installed = false;  // a new build is in place for the next launch
  std::string commit, subject, branch, channel, version;
  int64_t builtAt = 0;
  std::string message;  // for the menu ("" = nothing to say)
};
using NightlyResult = BuildUpdate;

enum class UpdateAction {
  CheckOnly,       // read what is published, change nothing
  InstallIfNewer,  // install when built later than this build
  InstallLatest,   // install whatever is published, unless it is this build (dev: unreleased/older builds too)
};

// Reads the rolling release tagged `tag` and its <tag>.json and acts on it,
// in the background; `done` runs on the main thread. Installing always checks
// the checksum, mod id, game version, library and installed dependencies,
// backs up the current library and takes effect on the next launch.
void RunBuildUpdate(std::string const& tag, UpdateAction action, std::function<void(BuildUpdate)> done);

// Nightly auto-updater. In the background: reads the rolling "nightly"
// pre-release's nightly.json; when it is a different commit built later than
// this build, downloads the QMOD, checks its SHA-256, mod id, game version,
// library and that installed dependencies satisfy it, backs up the current
// library and puts the new one in Modloader/mods (written beside it, then
// renamed over it; the running game keeps the old copy until restarted).
// Calls `done` on the main thread. Never runs for a local (non-CI) build.
void RunNightlyUpdate(std::function<void(NightlyResult)> done);

// This build's identity ("" / 0 for a local build).
std::string BuildCommit();
std::string BuildChannel();  // "nightly", "stable" or "" (local)
int64_t BuildTime();

}  // namespace VTR
