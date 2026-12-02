#include <atomic>
#include <filesystem>
#include <thread>

#include "VTR/Common.hpp"
#include "VTR/Config.hpp"
#include "VTR/DebugLog.hpp"
#include "VTR/Trace.hpp"
#include "VTR/UpdateCheck.hpp"
#include "bsml/shared/BSML/MainThreadScheduler.hpp"
#include "scotland2/shared/modloader.h"
#include "vtr/Hash.hpp"
#include "vtr/Json.hpp"
#include "vtr/Paths.hpp"
#include "vtr/Update.hpp"
#include "web-utils/shared/WebUtils.hpp"

namespace fs = std::filesystem;

namespace VTR {

namespace {
constexpr char const* kModloaderMods = "/sdcard/ModData/com.beatgames.beatsaber/Modloader/mods";
constexpr char const* kGameVersion = "1.40.8";
constexpr uint64_t kMaxQmodBytes = 64ull * 1024 * 1024;
std::atomic<bool> gRunning{false};

WebUtils::URLOptions Request(std::string const& url, int timeout) {
  WebUtils::URLOptions o(url, std::nullopt, timeout);
  o.noEscape = true;  // keep '?', '=' as written (see vivify-quest VivifyUpdater)
  return o;
}

std::optional<std::string> GetText(std::string const& url, std::string& error) {
  auto r = WebUtils::Get<WebUtils::StringResponse>(Request(url, 20));
  if (!r.IsSuccessful() || !r.responseData) {
    error = "download failed (http " + std::to_string(r.get_HttpCode()) + ")";
    return std::nullopt;
  }
  return *r.responseData;
}

std::optional<std::string> GetData(std::string const& url, std::string& error) {
  auto r = WebUtils::Get<WebUtils::DataResponse>(Request(url, 300));
  if (!r.IsSuccessful() || !r.responseData) {
    error = "download failed (http " + std::to_string(r.get_HttpCode()) + ")";
    return std::nullopt;
  }
  if (r.responseData->size() > kMaxQmodBytes) {
    error = "download is larger than 64 MB";
    return std::nullopt;
  }
  return std::string(r.responseData->begin(), r.responseData->end());
}

BuildUpdate Run(std::string const& tag, UpdateAction action) {
  BuildUpdate res;
  res.channel = tag;
  std::string error;
  std::string const label = tag == "dev" ? "Dev build" : "Nightly";
  DebugLog::Line("update", "checking the '" + tag + "' release (" + (action == UpdateAction::CheckOnly ? "check only"
                           : action == UpdateAction::InstallIfNewer ? "install if newer" : "install latest") + ")");
  // 1. The rolling release and its <tag>.json.
  auto releaseText = GetText(std::string("https://api.github.com/repos/") + kRepo + "/releases/tags/" + tag, error);
  if (!releaseText) {
    Log.info("{} update: no '{}' release ({})", label, tag, error);
    res.message = label + ": no build published yet (" + error + ")";
    return res;
  }
  auto release = vtr::json::Parse(*releaseText);
  if (!release.value) return res;
  std::map<std::string, std::string> assets;
  if (auto const* list = release.value->Find("assets"))
    for (auto const& a : list->AsArray())
      if (auto name = a.GetString("name"))
        assets[*name] = a.GetString("browser_download_url").value_or("");
  std::string const infoName = tag + ".json";
  if (!assets.count(infoName)) {
    res.message = label + ": the release has no " + infoName;
    return res;
  }
  auto infoText = GetText(assets[infoName], error);
  auto infoJson = infoText ? vtr::json::Parse(*infoText).value : std::nullopt;
  auto info = infoJson ? vtr::update::ParseNightlyInfo(*infoJson, error) : std::nullopt;
  if (!info) {
    Log.warn("{} update: {}", label, error);
    res.message = label + ": " + error;
    return res;
  }
  res.commit = info->commit;
  res.subject = info->subject;
  res.branch = info->branch;
  res.version = info->version;
  res.builtAt = info->builtAt;
  if (info->gameVersion != kGameVersion) {
    res.message = label + " " + info->commit.substr(0, 7) + " is for Beat Saber " + info->gameVersion;
    return res;
  }
  bool const differs = info->commit != BuildCommit();
  bool const newer = vtr::update::ShouldInstall(*info, {BuildCommit(), BuildTime()});
  res.available = action == UpdateAction::InstallLatest ? differs : newer;
  if (Config::Get().installedNightly == info->commit && differs) {
    res.installed = true;
    res.message = label + " " + info->commit.substr(0, 7) + " is installed: restart Beat Saber to use it.";
    return res;
  }
  if (!res.available || action == UpdateAction::CheckOnly) {
    res.message = !differs ? label + " " + info->commit.substr(0, 7) + " is the build you are running."
                  : res.available ? label + " " + info->commit.substr(0, 7) + " is available."
                                  : label + " " + info->commit.substr(0, 7) + " is not newer than this build.";
    return res;
  }
  if (!assets.count(info->qmod)) {
    res.message = label + ": the release has no " + info->qmod;
    return res;
  }
  // 2. Download and check.
  DebugLog::Line("update", "downloading " + info->qmod);
  auto qmod = GetData(assets[info->qmod], error);
  if (!qmod) {
    res.message = label + " update: " + error;
    return res;
  }
  if (vtr::hash::Sha256Hex(*qmod) != info->sha256) {
    res.message = label + " update refused: the download does not match its checksum.";
    return res;
  }
  auto check = vtr::update::InspectQmod(*qmod, "vtr", kGameVersion);
  if (!check.ok) {
    res.message = label + " update refused: " + check.error;
    return res;
  }
  for (auto const& [id, range] : check.dependencies) {
    CModInfo want{id.c_str(), nullptr, 0};
    auto found = modloader_get_mod(&want, MatchType_IdOnly);
    if (found.handle == nullptr || found.info.version == nullptr) continue;  // not loaded as a mod: not checked
    if (!vtr::update::SatisfiesRange(found.info.version, range)) {
      res.message = label + " update needs " + id + " " + range + " (installed: " + found.info.version +
                    "); update it with your mod manager.";
      return res;
    }
  }
  // 3. Install: back up, write beside, rename over.
  fs::path target = fs::path(kModloaderMods) / check.libraryName;
  std::error_code ec;
  if (!fs::is_directory(target.parent_path(), ec)) {
    res.message = label + " update: the Modloader mods folder was not found.";
    return res;
  }
  if (fs::exists(target, ec)) {
    fs::create_directories(fs::path(kDataDir) / "backup", ec);
    fs::copy_file(target, fs::path(kDataDir) / "backup" / (check.libraryName + ".previous"),
                  fs::copy_options::overwrite_existing, ec);
  }
  fs::path temporary = target;
  temporary += ".new";
  if (!vtr::paths::WriteFileAtomic(temporary, check.libraryBytes, error)) {
    res.message = label + " update: could not write the new library (" + error + ")";
    return res;
  }
  fs::rename(temporary, target, ec);
  if (ec) {
    fs::remove(temporary, ec);
    res.message = label + " update: could not replace the library.";
    return res;
  }
  Log.info("{} update: installed {} ({}) over {}", label, info->commit, info->version, target.string());
  DebugLog::Line("update", "installed " + info->commit + " over " + target.string());
  res.installed = true;
  res.message = label + " " + info->commit.substr(0, 7) + " installed: restart Beat Saber to use it.";
  return res;
}
}  // namespace

std::string BuildCommit() { return VTR_BUILD_COMMIT; }
std::string BuildChannel() { return VTR_BUILD_CHANNEL; }
int64_t BuildTime() { return static_cast<int64_t>(VTR_BUILD_TIME); }

void RunBuildUpdate(std::string const& tag, UpdateAction action, std::function<void(BuildUpdate)> done) {
  if (gRunning.exchange(true)) return;
  if (action != UpdateAction::CheckOnly && BuildCommit().empty()) {
    gRunning = false;
    if (done) done(BuildUpdate{false, false, "", "", "", tag, "", 0, "Builds you compile yourself are not replaced."});
    return;
  }
  std::thread([tag, action, done = std::move(done)]() {
    BuildUpdate res;
    try {
      res = Run(tag, action);
    } catch (std::exception const& e) {
      res.message = std::string("Update failed: ") + e.what();
    } catch (...) {
      res.message = "Update failed";
    }
    DebugLog::Line("update", res.message);
    BSML::MainThreadScheduler::Schedule([done, res]() {
      gRunning = false;
      if (res.installed && Config::Get().installedNightly != res.commit) {
        Config::Get().installedNightly = res.commit;
        Config::Get().Save();
      }
      if (done) done(res);
    });
  }).detach();
}

void RunNightlyUpdate(std::function<void(NightlyResult)> done) {
  if (BuildCommit().empty()) return;
  RunBuildUpdate("nightly", UpdateAction::InstallIfNewer, [done = std::move(done)](BuildUpdate r) {
    if (!r.installed && !r.available) r.message.clear();  // nothing to say on the menu
    if (done) done(r);
  });
}

}  // namespace VTR
