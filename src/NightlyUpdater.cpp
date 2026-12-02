#include <atomic>
#include <filesystem>
#include <thread>

#include "VTR/Common.hpp"
#include "VTR/Config.hpp"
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

NightlyResult Run() {
  NightlyResult res;
  std::string error;
  // 1. The rolling nightly release and its nightly.json.
  auto releaseText = GetText(std::string("https://api.github.com/repos/") + kRepo + "/releases/tags/nightly", error);
  if (!releaseText) {
    Log.info("nightly update: no nightly release ({})", error);
    return res;
  }
  auto release = vtr::json::Parse(*releaseText);
  if (!release.value) return res;
  std::string infoUrl, qmodUrl;
  std::map<std::string, std::string> assets;
  if (auto const* list = release.value->Find("assets"))
    for (auto const& a : list->AsArray())
      if (auto name = a.GetString("name"))
        assets[*name] = a.GetString("browser_download_url").value_or("");
  if (!assets.count("nightly.json")) {
    Log.info("nightly update: the nightly release has no nightly.json");
    return res;
  }
  auto infoText = GetText(assets["nightly.json"], error);
  auto infoJson = infoText ? vtr::json::Parse(*infoText).value : std::nullopt;
  auto info = infoJson ? vtr::update::ParseNightlyInfo(*infoJson, error) : std::nullopt;
  if (!info) {
    Log.warn("nightly update: {}", error);
    return res;
  }
  // 2. Newer than this build, not already put in place?
  if (info->gameVersion != kGameVersion) return res;
  if (!vtr::update::ShouldInstall(*info, {BuildCommit(), BuildTime()})) return res;
  if (Config::Get().installedNightly == info->commit) {
    res.installed = true;
    res.commit = info->commit;
    res.message = "Nightly " + info->commit.substr(0, 7) + " is installed: restart Beat Saber to use it.";
    return res;
  }
  if (!assets.count(info->qmod)) {
    Log.warn("nightly update: release has no asset {}", info->qmod);
    return res;
  }
  // 3. Download and check.
  auto qmod = GetData(assets[info->qmod], error);
  if (!qmod) {
    res.message = "Nightly update: " + error;
    return res;
  }
  if (vtr::hash::Sha256Hex(*qmod) != info->sha256) {
    res.message = "Nightly update refused: the download does not match its checksum.";
    return res;
  }
  auto check = vtr::update::InspectQmod(*qmod, "vtr", kGameVersion);
  if (!check.ok) {
    res.message = "Nightly update refused: " + check.error;
    return res;
  }
  for (auto const& [id, range] : check.dependencies) {
    CModInfo want{id.c_str(), nullptr, 0};
    auto found = modloader_get_mod(&want, MatchType_IdOnly);
    if (found.handle == nullptr || found.info.version == nullptr) continue;  // not loaded as a mod: not checked
    if (!vtr::update::SatisfiesRange(found.info.version, range)) {
      res.message = "Nightly update needs " + id + " " + range + " (installed: " + found.info.version +
                    "); update it with your mod manager.";
      return res;
    }
  }
  // 4. Install: back up, write beside, rename over.
  fs::path target = fs::path(kModloaderMods) / check.libraryName;
  std::error_code ec;
  if (!fs::is_directory(target.parent_path(), ec)) {
    res.message = "Nightly update: the Modloader mods folder was not found.";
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
    res.message = "Nightly update: could not write the new library (" + error + ")";
    return res;
  }
  fs::rename(temporary, target, ec);
  if (ec) {
    fs::remove(temporary, ec);
    res.message = "Nightly update: could not replace the library.";
    return res;
  }
  Log.info("nightly update: installed {} ({}) over {}", info->commit, info->version, target.string());
  res.installed = true;
  res.commit = info->commit;
  res.message = "Nightly " + info->commit.substr(0, 7) + " installed: restart Beat Saber to use it.";
  return res;
}
}  // namespace

std::string BuildCommit() { return VTR_BUILD_COMMIT; }
std::string BuildChannel() { return VTR_BUILD_CHANNEL; }
int64_t BuildTime() { return static_cast<int64_t>(VTR_BUILD_TIME); }

void RunNightlyUpdate(std::function<void(NightlyResult)> done) {
  if (BuildCommit().empty() || gRunning.exchange(true)) return;
  std::thread([done = std::move(done)]() {
    NightlyResult res;
    try {
      res = Run();
    } catch (std::exception const& e) {
      res.message = std::string("Nightly update failed: ") + e.what();
    } catch (...) {
      res.message = "Nightly update failed";
    }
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

}  // namespace VTR
