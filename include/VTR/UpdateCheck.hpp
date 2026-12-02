#pragma once

#include <functional>
#include <optional>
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

struct NightlyResult {
  bool installed = false;   // a new build is in place for the next launch
  std::string commit;       // its commit
  std::string message;      // for the menu ("" = nothing to say)
};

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
