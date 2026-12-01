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

}  // namespace VTR
