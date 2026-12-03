#include "VTR/Config.hpp"

#include <filesystem>

#include "VTR/Common.hpp"
#include "vtr/Json.hpp"
#include "vtr/Paths.hpp"

namespace VTR {

namespace {
constexpr char const* kRecoveryReset = "0.1.0-cpu-reader";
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
  if (auto const* x = v.Find("convertNotes"); x && x->IsBool()) convertNotes = x->AsBool();
  if (auto const* tt = v.Find("trailTextures"); tt && tt->IsBool()) trailTextures = tt->AsBool();
  if (auto const* u = v.Find("checkForUpdates"); u && u->IsBool()) checkForUpdates = u->AsBool();
  if (auto const* n = v.Find("nightlyUpdates"); n && n->IsBool()) nightlyUpdates = n->AsBool();
  installedNightly = v.GetString("installedNightly").value_or("");
  if (auto const* t = v.Find("readTextures"); t && t->IsBool()) readTextures = t->AsBool();
  if (auto const* a = v.Find("readAnimations"); a && a->IsBool()) readAnimations = a->AsBool();
  if (auto const* c = v.Find("useReadableCopy"); c && c->IsBool()) useReadableCopy = c->AsBool();
  if (auto const* p = v.Find("showPreview"); p && p->IsBool()) showPreview = p->AsBool();
  if (auto const* x = v.Find("turnSaber"); x && x->IsBool()) turnSaber = x->AsBool();
  if (auto const* x = v.Find("relayTrailTextures"); x && x->IsBool()) relayTrailTextures = x->AsBool();
  if (auto const* x = v.Find("trailMirrorX"); x && x->IsBool()) trailMirrorX = x->AsBool();
  if (auto const* x = v.Find("trailMirrorY"); x && x->IsBool()) trailMirrorY = x->AsBool();
  if (auto const* x = v.Find("modelMirrorX"); x && x->IsBool()) modelMirrorX = x->AsBool();
  if (auto const* x = v.Find("modelMirrorY"); x && x->IsBool()) modelMirrorY = x->AsBool();
  if (auto n = v.GetNumber("trailTextureTurns")) trailTextureTurns = ((static_cast<int>(*n) % 4) + 4) % 4;
  if (auto const* x = v.Find("debugLogging"); x && x->IsBool()) debugLogging = x->AsBool();
  if (auto const* x = v.Find("devAutoInstall"); x && x->IsBool()) devAutoInstall = x->AsBool();
  if (auto const* x = v.Find("devUseNightly"); x && x->IsBool()) devUseNightly = x->AsBool();
  // Crash recovery may have switched steps off while the in-world 3D preview
  // (the likely cause, now replaced) was crashing conversions. Turn them back
  // on once for this build; recovery still works if something else crashes.
  if (v.GetString("recoveryReset").value_or("") != kRecoveryReset) {
    readTextures = useReadableCopy = readAnimations = showPreview = trailTextures = true;
    Save();
  }
}

void Config::Save() const {
  vtr::json::Value v = vtr::json::Value::MakeObject();
  v.Set("meshCountMode", meshCountMode == MeshCountMode::Polygons ? "polygons" : "triangles");
  v.Set("convertTrails", convertTrails);
  v.Set("convertNotes", convertNotes);
  v.Set("trailTextures", trailTextures);
  v.Set("checkForUpdates", checkForUpdates);
  v.Set("nightlyUpdates", nightlyUpdates);
  v.Set("installedNightly", installedNightly);
  v.Set("readTextures", readTextures);
  v.Set("readAnimations", readAnimations);
  v.Set("useReadableCopy", useReadableCopy);
  v.Set("showPreview", showPreview);
  v.Set("turnSaber", turnSaber);
  v.Set("relayTrailTextures", relayTrailTextures);
  v.Set("trailTextureTurns", trailTextureTurns);
  v.Set("trailMirrorX", trailMirrorX);
  v.Set("trailMirrorY", trailMirrorY);
  v.Set("modelMirrorX", modelMirrorX);
  v.Set("modelMirrorY", modelMirrorY);
  v.Set("debugLogging", debugLogging);
  v.Set("devAutoInstall", devAutoInstall);
  v.Set("devUseNightly", devUseNightly);
  v.Set("recoveryReset", kRecoveryReset);
  std::string error;
  if (!vtr::paths::WriteFileAtomic(ConfigPath(), vtr::json::Write(v), error)) Log.warn("config not saved: {}", error);
}

}  // namespace VTR
