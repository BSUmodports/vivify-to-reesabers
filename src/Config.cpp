#include "VTR/Config.hpp"

#include <filesystem>

#include "VTR/Common.hpp"
#include "vtr/Json.hpp"
#include "vtr/Paths.hpp"

namespace VTR {

namespace {
std::filesystem::path ConfigPath() { return std::filesystem::path(kDataDir) / "config.json"; }
}  // namespace

Config& Config::Get() {
  static Config config;
  return config;
}

void Config::Load() {
  std::string error;
  auto text = vtr::paths::ReadFileBounded(ConfigPath(), 64 * 1024, error);
  if (!text) return;
  auto parsed = vtr::json::Parse(*text);
  if (!parsed.value) {
    Log.warn("config.json is invalid ({}); using defaults", parsed.error);
    return;
  }
  auto const& v = *parsed.value;
  meshCountMode = v.GetString("meshCountMode").value_or("triangles") == "polygons" ? MeshCountMode::Polygons
                                                                                    : MeshCountMode::Triangles;
  if (auto const* t = v.Find("convertTrails"); t && t->IsBool()) convertTrails = t->AsBool();
  if (auto const* u = v.Find("checkForUpdates"); u && u->IsBool()) checkForUpdates = u->AsBool();
}

void Config::Save() const {
  vtr::json::Value v = vtr::json::Value::MakeObject();
  v.Set("meshCountMode", meshCountMode == MeshCountMode::Polygons ? "polygons" : "triangles");
  v.Set("convertTrails", convertTrails);
  v.Set("checkForUpdates", checkForUpdates);
  std::string error;
  if (!vtr::paths::WriteFileAtomic(ConfigPath(), vtr::json::Write(v), error)) Log.warn("config not saved: {}", error);
}

}  // namespace VTR
