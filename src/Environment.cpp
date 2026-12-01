#include "VTR/Environment.hpp"

#include <algorithm>
#include <cctype>

#include "UnityEngine/Application.hpp"
#include "VTR/Common.hpp"
#include "scotland2/shared/modloader.h"

namespace VTR {

std::string Environment::GameMessage() const {
  switch (gate) {
    case vtr::version::GateResult::Supported: return "Beat Saber " + gameVersion;
    case vtr::version::GateResult::UnsupportedGame:
      return "Beat Saber " + gameVersion + " is not supported by VTR " + Version() + " (it supports 1.40.8 only)";
    case vtr::version::GateResult::UnknownGame: return "VTR could not read the Beat Saber version";
  }
  return {};
}

Environment DetectEnvironment() {
  Environment env;
  env.gameVersion = static_cast<std::string>(UnityEngine::Application::get_version());
  env.gate = vtr::version::CheckGameVersion(env.gameVersion);

  // Mod ids come from each mod's mod.json. Vivify-Quest's is "vivify"
  // (trail-b1az3r/vivify-quest mod.json). ReeSabers is closed source and its
  // Quest mod id is not documented, so match any loaded id naming ReeSabers
  // and report which one was found.
  CModResults loaded = modloader_get_loaded();
  for (size_t i = 0; i < loaded.size; i++) {
    CModInfo const& info = loaded.array[i].info;
    if (info.id == nullptr) continue;
    std::string id = info.id;
    std::string lower = id;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });
    std::string version = info.version != nullptr ? info.version : "";
    if (lower == "vivify") env.vivifyVersion = version;
    if (lower.find("reesaber") != std::string::npos) {
      env.reeSabersVersion = version;
      env.reeSabersId = id;
    }
  }
  modloader_free_results(&loaded);
  env.reeSabers = vtr::version::CheckReeSabers(env.reeSabersVersion);
  Log.info("Environment: game {}, Vivify {}, ReeSabers {} ({})", env.gameVersion,
           env.vivifyVersion.value_or("not loaded"), env.reeSabersVersion.value_or("not loaded"), env.reeSabersId);
  return env;
}

}  // namespace VTR
