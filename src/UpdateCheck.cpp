#include "VTR/UpdateCheck.hpp"

#include <thread>

#include "VTR/Common.hpp"
#include "bsml/shared/BSML/MainThreadScheduler.hpp"
#include "vtr/Json.hpp"
#include "vtr/Version.hpp"
#include "web-utils/shared/WebUtils.hpp"

namespace VTR {

void CheckForUpdate(std::function<void(UpdateInfo)> done) {
  std::thread([done = std::move(done)]() {
    UpdateInfo info;
    info.checked = true;
    try {
      WebUtils::URLOptions options(std::string("https://api.github.com/repos/") + kRepo + "/releases/latest",
                                   std::nullopt, 15);
      options.noEscape = true;
      auto response = WebUtils::Get<WebUtils::StringResponse>(options);
      if (!response.IsSuccessful() || !response.responseData.has_value()) {
        info.error = "update check failed (http " + std::to_string(response.get_HttpCode()) + ")";
      } else {
        vtr::json::ParseLimits limits;
        limits.maxBytes = 2 * 1024 * 1024;
        auto parsed = vtr::json::Parse(*response.responseData, limits);
        auto tag = parsed.value ? parsed.value->GetString("tag_name") : std::nullopt;
        auto latest = tag ? vtr::version::Parse(*tag) : std::nullopt;
        auto current = vtr::version::Parse(Version());
        if (!latest || !current) {
          info.error = "update check: unreadable release version";
        } else {
          info.latestVersion = latest->ToString();
          info.releaseUrl = parsed.value->GetString("html_url").value_or("");
          info.available = vtr::version::Compare(*latest, *current) > 0;
        }
      }
    } catch (std::exception const& e) {
      info.error = std::string("update check failed: ") + e.what();
    }
    if (!info.error.empty()) Log.info("{}", info.error);
    BSML::MainThreadScheduler::Schedule([done, info]() { done(info); });
  }).detach();
}

}  // namespace VTR
