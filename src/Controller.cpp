#include "VTR/Controller.hpp"

#include <filesystem>
#include <memory>
#include <thread>

#include "VTR/BundleExtractor.hpp"
#include "VTR/Common.hpp"
#include "VTR/Config.hpp"
#include "VTR/Trace.hpp"
#include "bsml/shared/BSML/MainThreadScheduler.hpp"
#include "songcore/shared/SongCore.hpp"
#include "vtr/Hash.hpp"
#include "vtr/Paths.hpp"
#include "vtr/UnityBundle.hpp"

namespace fs = std::filesystem;

namespace VTR {

namespace {
// Every main-thread step is guarded: an exception escaping a scheduled
// callback would otherwise take the game down.
void OnMain(std::function<void()> f) {
  BSML::MainThreadScheduler::Schedule([f = std::move(f)]() {
    try {
      f();
    } catch (std::exception const& e) {
      Controller::Get().Fail(e.what());
    } catch (...) {
      Controller::Get().Fail("unknown error");
    }
  });
}

std::string Summary(vtr::ConversionResult const& r) {
  std::string s;
  switch (r.status) {
    case vtr::ConversionStatus::Success: s = "Converted"; break;
    case vtr::ConversionStatus::PartialSuccess: s = "Partly converted"; break;
    case vtr::ConversionStatus::Failed: s = "Conversion failed"; break;
  }
  if (!r.packages.empty())
    s += ": " + std::to_string(r.packages.size()) + " preset" + (r.packages.size() > 1 ? "s" : "") + " ready to try on";
  return s;
}

// Results the Quest produced, in the formats the Unix parity harness reads,
// so a real map can be turned into a fixture case and compared.
void WriteParityExport(vtr::SaberSource const& source, vtr::ConversionResult const& result) {
  fs::path dir = fs::path(kDataDir) / "results" / vtr::paths::Slug(source.mapFolderName, 64, "map");
  std::string error;
  vtr::paths::WriteFileAtomic(dir / "saber_source.json", vtr::json::Write(source.ToJson()), error);
  vtr::paths::WriteFileAtomic(dir / "quest.json", vtr::json::Write(result.ToParityJson()), error);
  vtr::paths::WriteFileAtomic(dir / "provenance.json", vtr::json::Write(result.provenance), error);
  if (!error.empty()) Log.warn("parity export: {}", error);
}
}  // namespace

Controller& Controller::Get() {
  static Controller c;
  return c;
}

void Controller::Subscribe(void* key, std::function<void()> onChange) { listeners_[key] = std::move(onChange); }
void Controller::Unsubscribe(void* key) { listeners_.erase(key); }

void Controller::Notify() {
  auto copy = listeners_;
  for (auto& [key, fn] : copy) {
    if (!fn) continue;
    try {
      fn();
    } catch (std::exception const& e) {
      Log.error("menu refresh failed: {}", e.what());
    } catch (...) {
      Log.error("menu refresh failed (unknown error)");
    }
  }
}

void Controller::Fail(std::string const& what) {
  Log.error("VTR step failed: {}", what);
  status = "Failed: " + what;
  install = {};
  Trace::End();
  SetProgress(Phase::Idle, 1.0f, "Failed");
}

void Controller::RecoverFromPreviousCrash() {
  std::error_code ec;
  fs::remove_all(fs::path(kDataDir) / "work", ec);  // copies left by a crashed run
  auto step = Trace::UnfinishedStep();
  if (!step) return;
  auto& config = Config::Get();
  std::string turnedOff;
  auto starts = [&](char const* p) { return step->rfind(p, 0) == 0; };
  if ((starts("sample animations") || starts("sample clip")) && config.readAnimations) {
    config.readAnimations = false;
    turnedOff = "Read animations";
  } else if (starts("texture") && config.readTextures) {
    config.readTextures = false;
    turnedOff = "Read textures";
  } else if (starts("preview") && config.showPreview) {
    config.showPreview = false;
    turnedOff = "Show 3D preview";
  } else if ((starts("load bundle (readable copy)") || starts("load prefab") || starts("read mesh") ||
              starts("unload bundle") || starts("make readable copy")) &&
             config.useReadableCopy) {
    config.useReadableCopy = false;
    turnedOff = "Read unreadable meshes";
  }
  if (!turnedOff.empty()) config.Save();
  previousCrash = "The last conversion crashed the game during: " + *step + "." +
                  (turnedOff.empty() ? std::string(" Please send VTR's log and convert-trace.txt.")
                                     : " VTR turned off \"" + turnedOff + "\" in Config so you can keep converting; "
                                       "please send VTR's log and convert-trace.txt.");
  Log.error("{}", previousCrash);
  Trace::Acknowledge();
}

void Controller::SetProgress(Phase phase, float fraction, std::string label) {
  progress = {phase, std::clamp(fraction, 0.0f, 1.0f), std::move(label)};
  Notify();
}

void Controller::RefreshEnvironment() {
  env = DetectEnvironment();
  Notify();
}

void Controller::CheckUpdates() {
  if (Config::Get().nightlyUpdates && !nightly.installed)
    RunNightlyUpdate([this](NightlyResult r) {
      nightly = std::move(r);
      Notify();
    });
  if (!Config::Get().checkForUpdates || update.checked) return;
  CheckForUpdate([this](UpdateInfo info) {
    update = std::move(info);
    Notify();
  });
}

bool Controller::CanIndex() const { return !Busy() && env && env->GameSupported(); }

std::string Controller::ConvertBlocker() const {
  if (!env) return "Checking the game version";
  if (!env->GameSupported()) return env->GameMessage();
  if (!env->vivifyVersion) return "Vivify-Quest is not installed";
  if (Busy()) return "Busy";
  if (!index) return "Press Index first";
  if (selected < 0 || selected >= static_cast<int>(index->maps.size())) return "Select a map";
  auto const& m = index->maps[selected];
  if (!m.eligible) return m.ineligibleReason;
  return {};
}

bool Controller::CanConvert() const { return ConvertBlocker().empty(); }

std::string Controller::TryOnBlocker() const {
  if (!env || !env->GameSupported()) return "Unsupported game version";
  if (env->reeSabers != vtr::version::DependencyState::Ok) return vtr::version::Describe(env->reeSabers);
  if (Busy()) return "Busy";
  if (!result || result->packages.empty()) return "Convert a map first";
  return {};
}

bool Controller::CanTryOn() const { return TryOnBlocker().empty(); }

std::vector<vtr::Diagnostic> Controller::Problems() const {
  std::vector<vtr::Diagnostic> out;
  if (!previousCrash.empty()) out.push_back({vtr::Severity::Error, "crash", "Previous conversion", previousCrash});
  if (env) {
    if (!env->GameSupported()) out.push_back({vtr::Severity::Error, "env.game", "Beat Saber", env->GameMessage()});
    if (!env->vivifyVersion)
      out.push_back({vtr::Severity::Error, "env.vivify", "Vivify-Quest",
                     "Vivify-Quest is not loaded. Install trail-b1az3r/vivify-quest to use VTR."});
    if (env->reeSabers != vtr::version::DependencyState::Ok)
      out.push_back({vtr::Severity::Error, "env.reesabers", "ReeSabers", vtr::version::Describe(env->reeSabers)});
  }
  if (index)
    for (auto const& m : index->maps)
      for (auto const& d : m.report.diagnostics) out.push_back(d);
  if (result)
    for (auto const& d : result->report.diagnostics)
      if (d.severity != vtr::Severity::Info) out.push_back(d);
  if (install.attempted && !install.ok)
    out.push_back({vtr::Severity::Error, "install", "ReeSabers presets", install.message});
  return out;
}

void Controller::AutoIndex() {
  if (CanIndex()) StartIndex(false);
}

void Controller::StartIndex(bool full) {
  if (!CanIndex()) return;
  vtr::index::Options options;
  for (auto const& root : SongCore::API::Loading::GetRootCustomLevelPaths()) options.roots.push_back(root);
  for (auto const& root : SongCore::API::Loading::GetRootCustomWIPLevelPaths()) options.roots.push_back(root);
  options.convertedRoot = fs::path(kVivifyConvertedDir);
  cancel_ = false;
  options.cancel = &cancel_;
  std::string keepSelected;
  if (index && selected >= 0 && selected < static_cast<int>(index->maps.size()))
    keepSelected = index->maps[selected].folder.string();
  status = "Looking for new maps...";
  SetProgress(Phase::Indexing, 0.0f, "Checking for new maps");
  std::thread([this, options, full, keepSelected]() mutable {
    fs::path const cachePath = fs::path(kDataDir) / "index-cache.json";
    std::optional<vtr::json::Value> cache;
    if (!full) {
      std::string error;
      if (auto text = vtr::paths::ReadFileBounded(cachePath, 64ull * 1024 * 1024, error)) {
        auto parsed = vtr::json::Parse(*text);
        if (parsed.value && parsed.value->GetString("format") == std::string("vtr-index-cache/1")) cache = std::move(parsed.value);
      }
    }
    if (cache) options.cache = &*cache;
    options.progress = [this](size_t done, size_t total) {
      if (done % 32 != 0 && done != total) return;
      float f = total ? static_cast<float>(done) / static_cast<float>(total) : 1.0f;
      OnMain([this, f, done, total]() {
        SetProgress(Phase::Indexing, f, "Checking maps " + std::to_string(done) + "/" + std::to_string(total));
      });
    };
    vtr::index::IndexResult r;
    try {
      r = vtr::index::IndexAll(options);
      std::string error;
      if (!r.cancelled && !vtr::paths::WriteFileAtomic(cachePath, vtr::json::Write(r.cache, false), error))
        Log.warn("index cache not saved: {}", error);
    } catch (std::exception const& e) {
      r.report.Error("index.exception", "index", std::string("Indexing failed: ") + e.what());
    }
    // Only maps that assign a custom saber model or trail are listed.
    size_t vivify = r.maps.size();
    std::erase_if(r.maps, [](vtr::index::MapEntry const& m) { return !m.HasCustomSaber(); });
    Log.info("Index: {} folders, {} read, {} unchanged; {} Vivify maps, {} with custom sabers", r.scannedFolders,
             r.indexed, r.reused, vivify, r.maps.size());
    OnMain([this, r = std::move(r), vivify, keepSelected]() mutable {
      size_t sabers = r.maps.size(), fresh = r.indexed;
      index = std::move(r);
      indexGeneration++;
      selected = -1;
      for (size_t i = 0; i < index->maps.size(); i++)
        if (!keepSelected.empty() && index->maps[i].folder.string() == keepSelected) selected = static_cast<int>(i);
      if (vivify == 0) status = "No Vivify maps found in your custom levels.";
      else if (sabers == 0) status = std::to_string(vivify) + " Vivify maps, none with a custom saber.";
      else status = std::to_string(sabers) + " maps with custom sabers" +
                    (fresh > 0 ? " (" + std::to_string(fresh) + " new or changed folders read)." : ".");
      SetProgress(Phase::Idle, 1.0f, "Up to date");
    });
  }).detach();
}

void Controller::Select(int i) {
  selected = i;
  Notify();
}

void Controller::StartConvert() {
  if (!CanConvert()) return;
  auto map = index->maps[selected];
  auto choice = *map.bundles.Best();
  auto bundle = choice.path;
  std::string origin = vtr::index::ToString(choice.origin);
  // A PC bundle (or one whose name does not say) may not be built for Android:
  // it always goes through VTR's copy, which retargets it.
  bool const mayNeedRetarget =
      choice.origin == vtr::index::BundleOrigin::Pc || choice.origin == vtr::index::BundleOrigin::Unnamed;
  bool wantTrails = Config::Get().convertTrails;
  install = {};
  status = "Converting " + map.DisplayName() + "...";
  bool const useCopy = Config::Get().useReadableCopy;
  Trace::Begin(map.folderName);
  SetProgress(Phase::Hashing, 0.0f, "Reading bundle");

  // 1. Hash the bundle off the UI thread (provenance).
  std::thread([this, map, bundle, origin, wantTrails, useCopy, mayNeedRetarget]() {
    std::string error;
    Trace::Step("hash bundle");
    auto sha = vtr::hash::Sha256File(bundle, 2ull * 1024 * 1024 * 1024, error);
    // Map bundles almost never have readable meshes, so Unity would refuse to
    // hand over their vertices. Make a VTR-owned copy with every Mesh marked
    // readable and load that instead; the map's own file is only read.
    OnMain([this]() { SetProgress(Phase::Hashing, 0.15f, "Preparing a readable copy of the bundle"); });
    fs::path copy = fs::path(kDataDir) / "work" /
                    (vtr::paths::Slug(map.folderName, 48, "map") + "-" + sha.value_or("nohash").substr(0, 12) + ".vivify");
    vtr::unity::BundleSummary summary;
    if (useCopy || mayNeedRetarget) {
      Trace::Step("make readable copy");
      try {
        vtr::unity::CopyOptions copyOptions;
        copyOptions.markReadable = useCopy;
        copyOptions.retargetToAndroid = true;
        auto lastShown = std::make_shared<int>(-1);
        copyOptions.progress = [this, lastShown](float f) {
          int pct = static_cast<int>(f * 100.0f);
          if (pct / 5 == *lastShown / 5) return;  // every 5 %
          *lastShown = pct;
          OnMain([this, f, pct]() {
            SetProgress(Phase::Hashing, 0.15f + 0.15f * f, "Preparing a readable copy of the bundle " + std::to_string(pct) + "%");
          });
        };
        summary = vtr::unity::MakeReadableCopy(bundle, copy, copyOptions);
      } catch (std::exception const& e) {
        summary.ok = false;
        summary.error = e.what();
      } catch (...) {
        summary.ok = false;
        summary.error = "unknown error";
      }
    } else {
      summary.error = "turned off in Config";
    }
    Log.info("Copy of {} ({}): ok={} platform={} retargeted={} meshes={} patched={} alreadyReadable={} unlocated={} "
             "textures={} {}",
             bundle.string(), origin, summary.ok, vtr::unity::BuildTargetName(summary.sourcePlatform),
             summary.retargeted, summary.meshes, summary.meshesPatched, summary.meshesAlreadyReadable,
             summary.meshesWithoutTypeTree, summary.texturesPatched, summary.error);
    Log.info("Copy memory: needed {} MB, available {} MB", summary.memoryNeeded >> 20, summary.memoryAvailable >> 20);
    OnMain([this, map, bundle, origin, wantTrails, sha = sha.value_or(""), copy, summary, mayNeedRetarget]() {
      // 2. Read the prefab on the main thread (Unity API).
      SetProgress(Phase::Extracting, 0.33f, "Reading saber prefab");
      OnMain([this, map, bundle, origin, wantTrails, sha, copy, summary, mayNeedRetarget]() {
        vtr::SaberSource source;
        if (!summary.ok && mayNeedRetarget) {
          // A PC (or unknown) bundle is only loadable through the retargeted copy.
          source.mapFolderName = map.folderName;
          source.songName = map.songName;
          source.bundleFile = bundle.filename().string();
          source.bundleOrigin = origin;
          source.extraction.Error("extract.copy_failed", map.folderName,
                                  "This map only has a PC bundle and VTR could not prepare its Quest copy: " +
                                      summary.error);
        } else {
          source = ExtractSaberSource({map, bundle, summary.ok ? copy : fs::path(), origin, sha, wantTrails});
        }
        std::error_code ec;
        fs::remove(copy, ec);  // only needed while the prefab is read
        if (summary.ok && summary.retargeted > 0)
          source.extraction.Property("bundle", bundle.filename().string(), vtr::PropertyStatus::Approximated,
                                     "built for " + vtr::unity::BuildTargetName(summary.sourcePlatform) +
                                         " (not converted for Quest yet): VTR read a private copy retargeted to "
                                         "Android. Geometry, materials and textures are read from it; the map's PC "
                                         "shaders are not used (VTR never renders them)");
        else if (summary.ok)
          source.extraction.Property("bundle", bundle.filename().string(), vtr::PropertyStatus::Converted,
                                     std::string("read from the ") + origin + " (built for " +
                                         vtr::unity::BuildTargetName(summary.sourcePlatform) + ")");
        if (!summary.ok && summary.error.find("free memory") != std::string::npos)
          source.extraction.Warn("extract.memory", map.folderName,
                                 "Not enough free memory to prepare this bundle (" + summary.error +
                                     "). Restart the game and convert before playing anything, or convert a map with a "
                                     "smaller bundle.");
        else if (!summary.ok)
          source.extraction.Warn("extract.readable_copy", map.folderName,
                                 "Could not prepare a readable copy of the bundle (" + summary.error +
                                     "); meshes that are not Read/Write enabled cannot be converted");
        else if (summary.meshesWithoutTypeTree > 0)
          source.extraction.Warn("extract.mesh_flags", map.folderName,
                                 std::to_string(summary.meshesWithoutTypeTree) +
                                     " mesh(es) could not be marked readable (the bundle has no type information)");
        SetProgress(Phase::Converting, 0.66f, "Converting");
        Trace::Step("convert");
        // 3. Convert off the UI thread.
        std::thread([this, map, source = std::move(source), wantTrails]() {
          vtr::ConvertOptions options;
          options.vtrVersion = Version();
          options.convertTrails = wantTrails;
          options.trailTextures = Config::Get().trailTextures;
          vtr::ConversionResult r;
          try {
            r = vtr::Convert(map, source, options);
            WriteParityExport(source, r);
          } catch (std::exception const& e) {
            r.status = vtr::ConversionStatus::Failed;
            r.report.Error("convert.exception", map.folderName, std::string("Conversion failed: ") + e.what());
          } catch (...) {
            r.status = vtr::ConversionStatus::Failed;
            r.report.Error("convert.exception", map.folderName, "Conversion failed (unknown error)");
          }
          OnMain([this, map, r = std::move(r)]() mutable {
            status = Summary(r);
            resultMap = map.folderName;
            result = std::move(r);
            Trace::Step("preview");
            SetProgress(Phase::Idle, 1.0f, status);  // the menu refresh builds the preview
            Trace::End();
          });
        }).detach();
      });
    });
  }).detach();
}

void Controller::StartTryOn() {
  if (!CanTryOn()) return;
  auto packages = result->packages;
  std::string map = resultMap;
  SetProgress(Phase::Installing, 0.0f, "Installing preset");
  std::thread([this, packages = std::move(packages), map]() {
    InstallState state;
    state.attempted = true;
    state.ok = true;
    vtr::OutputStore store(vtr::reesabers::kPresetsDir, kDataDir);
    std::vector<vtr::OutputStore::InstallResult> done;
    for (auto const& pkg : packages) {
      vtr::OutputStore::InstallResult r;
      try {
        r = store.Install(pkg, map);
      } catch (std::exception const& e) {
        r.ok = false;
        r.error = e.what();
      } catch (...) {
        r.ok = false;
        r.error = "unknown error";
      }
      if (!r.ok) {
        state.ok = false;
        state.message = pkg.fileName + ": " + r.error;
        // Roll back this batch so a partial install never lingers.
        for (auto it = done.rbegin(); it != done.rend(); ++it) {
          std::string err;
          store.Rollback(*it, err);
        }
        state.installedFiles.clear();
        break;
      }
      done.push_back(r);
      state.installedFiles.push_back(r.installed.filename().string());
    }
    if (state.ok) {
      // ReeSabers is closed source and documents no in-session reload API.
      // VTR does not change the active preset (so the current saber stays as it
      // was) and does not claim restartless try-on until verified in-game.
      state.message = "Installed in ReeSabers' presets. Select it in ReeSabers' preset list. VTR has not yet verified "
                      "that ReeSabers lists new presets without a game restart.";
    }
    OnMain([this, state = std::move(state)]() {
      install = state;
      status = state.ok ? "Preset installed" : "Install failed; nothing was changed";
      SetProgress(Phase::Idle, 1.0f, status);
    });
  }).detach();
}

}  // namespace VTR
