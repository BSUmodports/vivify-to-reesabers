#include "VTR/Controller.hpp"

#include <filesystem>
#include <memory>
#include <thread>

#include "VTR/Common.hpp"
#include "VTR/Config.hpp"
#include "VTR/DebugLog.hpp"
#include "VTR/Trace.hpp"
#include "bsml/shared/BSML/MainThreadScheduler.hpp"
#include "songcore/shared/SongCore.hpp"
#include "vtr/BundleSaber.hpp"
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
  }
  if (!turnedOff.empty()) config.Save();
  previousCrash = "The last conversion crashed the game during: " + *step + "." +
                  (turnedOff.empty() ? std::string(" Please send VTR's log and convert-trace.txt.")
                                     : " VTR turned off \"" + turnedOff + "\" in Config so you can keep converting; "
                                       "please send VTR's log and convert-trace.txt.");
  Log.error("{}", previousCrash);
  DebugLog::Line("crash", previousCrash);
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

std::string Controller::DevTag() const { return Config::Get().devUseNightly ? "nightly" : "dev"; }

void Controller::DevUpdate(UpdateAction action) {
  devBusy = true;
  dev.message = action == UpdateAction::CheckOnly ? "Checking..." : "Downloading and checking...";
  Notify();
  RunBuildUpdate(DevTag(), action, [this](BuildUpdate r) {
    devBusy = false;
    dev = std::move(r);
    if (dev.installed) nightly = dev;  // the version line says a restart is needed
    Notify();
  });
}

void Controller::CheckUpdates() {
  if (DebugLog::IsDevBuild()) {
    if (!devChecked) {
      devChecked = true;
      DevUpdate(Config::Get().devAutoInstall ? UpdateAction::InstallIfNewer : UpdateAction::CheckOnly);
    }
  } else if (Config::Get().nightlyUpdates && !nightly.installed)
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
    std::erase_if(r.maps, [](vtr::index::MapEntry const& m) { return !m.HasCustomSaber() && !m.HasCustomNotes(); });
    Log.info("Index: {} folders, {} read, {} unchanged; {} Vivify maps, {} with custom sabers", r.scannedFolders,
             r.indexed, r.reused, vivify, r.maps.size());
    DebugLog::Line("index", std::to_string(r.scannedFolders) + " folders, " + std::to_string(r.indexed) + " read, " +
                                std::to_string(r.reused) + " unchanged; " + std::to_string(vivify) + " Vivify maps, " +
                                std::to_string(r.maps.size()) + " with custom sabers");
    for (auto const& m : r.maps) {
      auto best = m.bundles.Best();
      DebugLog::Line("index", "  " + m.folderName + ": " + (best ? best->path.filename().string() + " (" +
                                                                         vtr::index::ToString(best->origin) + ")"
                                                                   : std::string("no bundle")) +
                                  (m.eligible ? "" : ", not eligible: " + m.ineligibleReason));
    }
    for (auto const& d : r.report.diagnostics) DebugLog::Line("index", d.code + " [" + d.subject + "] " + d.message);
    OnMain([this, r = std::move(r), vivify, keepSelected]() mutable {
      size_t sabers = r.maps.size(), fresh = r.indexed;
      index = std::move(r);
      indexGeneration++;
      selected = -1;
      for (size_t i = 0; i < index->maps.size(); i++)
        if (!keepSelected.empty() && index->maps[i].folder.string() == keepSelected) selected = static_cast<int>(i);
      if (vivify == 0) status = "No Vivify maps found in your custom levels.";
      else if (sabers == 0) status = std::to_string(vivify) + " Vivify maps, none with a custom saber or notes.";
      else status = std::to_string(sabers) + " maps with custom sabers or notes" +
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
  install = {};
  status = "Converting " + map.DisplayName() + "...";
  auto const& config = Config::Get();
  vtr::BundleExtractOptions extract;
  extract.readTextures = config.readTextures;
  extract.readAnimations = config.readAnimations;
  extract.wantTrails = config.convertTrails;
  extract.relayTrailTextures = config.relayTrailTextures;
  extract.trailTextureTurns = config.trailTextureTurns;
  extract.trailMirrorX = config.trailMirrorX;
  extract.trailMirrorY = config.trailMirrorY;
  extract.modelMirrorX = config.modelMirrorX;
  extract.modelMirrorY = config.modelMirrorY;
  bool const turnSaber = config.turnSaber;
  DebugLog::Line("convert", "start '" + map.folderName + "' from " + bundle.string() + " (" + origin + "); trails " +
                                (extract.wantTrails ? "on" : "off") + ", textures " + (extract.readTextures ? "on" : "off") +
                                ", animations " + (extract.readAnimations ? "on" : "off") + ", trail texture " +
                                (config.trailTextures ? "on" : "off") + ", relay " + (extract.relayTrailTextures ? "on" : "off") + ", turns " + std::to_string(extract.trailTextureTurns) + ", mirror trail " + (extract.trailMirrorX ? "X" : "") + (extract.trailMirrorY ? "Y" : "") + " model " + (extract.modelMirrorX ? "X" : "") + (extract.modelMirrorY ? "Y" : "") +
                                ", turn saber " + (turnSaber ? "on" : "off"));
  bool const trailTextures = config.trailTextures;
  Trace::Begin(map.folderName);
  SetProgress(Phase::Hashing, 0.0f, "Reading bundle");

  // Everything runs on this thread: the saber is read straight from the
  // bundle file (vtr/BundleSaber.hpp). The map's bundle is never handed to
  // Unity, which is where every earlier conversion crash happened.
  bool const convertNotes = config.convertNotes;
  std::thread([this, map, bundle, origin, extract, trailTextures, turnSaber, convertNotes]() mutable {
    vtr::ConversionResult r;  // sabers (and, merged in below, notes)
    std::string sha;
    vtr::ConvertOptions options;
    options.vtrVersion = Version();
    options.convertTrails = extract.wantTrails;
    options.trailTextures = trailTextures;
    if (!turnSaber) options.modelRotation = {0, 0, 0};
    auto shown = std::make_shared<int>(0);
    extract.step = [this, shown](std::string const& step) {
      Trace::Step(step);
      if (++*shown % 4 != 1) return;  // a few menu updates, not one per texture
      std::string label = step.size() > 48 ? step.substr(0, 45) + "..." : step;
      OnMain([this, label]() { SetProgress(Phase::Extracting, 0.4f, "Reading: " + label); });
    };
    bool const wantSaber = map.HasCustomSaber();
    bool const wantNotes = convertNotes && map.HasCustomNotes();
    try {
      Trace::Step("hash bundle");
      std::string error;
      sha = vtr::hash::Sha256File(bundle, 2ull * 1024 * 1024 * 1024, error).value_or("");
    } catch (...) {
    }
    // 1. Sabers.
    if (wantSaber) {
      try {
        OnMain([this]() { SetProgress(Phase::Extracting, 0.2f, "Reading the saber from the bundle"); });
        auto source = vtr::ExtractFromBundles(map, map.bundles.Candidates(), sha, extract);
        OnMain([this]() { SetProgress(Phase::Converting, 0.5f, "Converting the saber"); });
        Trace::Step("convert");
        r = vtr::Convert(map, source, options);
        WriteParityExport(source, r);
        DebugLog::Line("convert", std::string("saber finished: ") + vtr::ToString(r.status) + ", " +
                                      std::to_string(r.packages.size()) + " preset(s)");
        DebugLog::Conversion(map, source, r);
      } catch (std::exception const& e) {
        r.status = vtr::ConversionStatus::Failed;
        r.report.Error("convert.exception", map.folderName, std::string("Saber conversion failed: ") + e.what());
        DebugLog::Line("convert", std::string("saber exception: ") + e.what());
      } catch (...) {
        r.status = vtr::ConversionStatus::Failed;
        r.report.Error("convert.exception", map.folderName, "Saber conversion failed (unknown error)");
        DebugLog::Line("convert", "saber unknown exception");
      }
    }
    // 2. Notes (VTR 0.2.0): a separate job; its failure never touches the saber presets.
    if (wantNotes) {
      vtr::ConversionResult n;
      try {
        OnMain([this]() { SetProgress(Phase::Extracting, 0.7f, "Reading note prefabs"); });
        Trace::Step("notes");
        auto notes = vtr::ExtractNotesFromBundles(map, map.bundles.Candidates(), sha, extract);
        Trace::Step("convert notes");
        n = vtr::ConvertNotes(map, notes, options);
        DebugLog::Line("notes", std::string("finished: ") + vtr::ToString(n.status) + ", " +
                                    std::to_string(n.packages.size()) + " preset(s)");
        DebugLog::Notes(map, notes, n);
      } catch (std::exception const& e) {
        n.status = vtr::ConversionStatus::Failed;
        n.report.Error("notes.exception", map.folderName, std::string("Note conversion failed: ") + e.what());
        DebugLog::Line("notes", std::string("exception: ") + e.what());
      } catch (...) {
        n.status = vtr::ConversionStatus::Failed;
        n.report.Error("notes.exception", map.folderName, "Note conversion failed (unknown error)");
      }
      if (!wantSaber) {
        r = std::move(n);
      } else {
        bool const saberOk = !r.packages.empty(), notesOk = !n.packages.empty();
        r.report.Append(n.report);
        for (auto& p : n.packages) r.packages.push_back(std::move(p));
        for (auto& v : n.validations) r.validations.push_back(std::move(v));
        if (saberOk && notesOk)
          r.status = r.status == vtr::ConversionStatus::Success && n.status == vtr::ConversionStatus::Success
                         ? vtr::ConversionStatus::Success
                         : vtr::ConversionStatus::PartialSuccess;
        else if (saberOk || notesOk)
          r.status = vtr::ConversionStatus::PartialSuccess;
      }
    } else if (!wantSaber) {
      r.status = vtr::ConversionStatus::Failed;
      r.report.Error("convert.nothing", map.folderName,
                     map.HasCustomNotes() ? "This map only has custom notes, and note conversion is off in Config"
                                          : "The map assigns nothing VTR can convert");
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
    DebugLog::Line("tryon", (state.ok ? "installed: " : "failed: ") + state.message);
    for (auto const& f : state.installedFiles) DebugLog::Line("tryon", "  " + f);
    OnMain([this, state = std::move(state)]() {
      install = state;
      status = state.ok ? "Preset installed" : "Install failed; nothing was changed";
      SetProgress(Phase::Idle, 1.0f, status);
    });
  }).detach();
}

}  // namespace VTR
