#pragma once
// Game and dependency detection. Kept separate from conversion so a future
// Beat Saber 1.45.3 adapter (VTR 0.5.0) can be added beside the 1.40.8 one.

#include <optional>
#include <string>

#include "vtr/Version.hpp"

namespace VTR {

struct Environment {
  std::string gameVersion;  // as reported, e.g. "1.40.8_7379"
  vtr::version::GateResult gate = vtr::version::GateResult::UnknownGame;
  std::optional<std::string> vivifyVersion;     // loaded mod id "vivify"
  std::optional<std::string> reeSabersVersion;  // loaded mod whose id names ReeSabers
  std::string reeSabersId;
  vtr::version::DependencyState reeSabers = vtr::version::DependencyState::Missing;

  bool GameSupported() const { return gate == vtr::version::GateResult::Supported; }
  std::string GameMessage() const;
};

// Main thread only (reads Unity's Application.version).
Environment DetectEnvironment();

}  // namespace VTR
