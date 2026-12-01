#include "VTR/Common.hpp"
#include "VTR/Config.hpp"
#include "VTR/UI.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-functions.hpp"
#include "bsml/shared/BSML.hpp"
#include "custom-types/shared/register.hpp"
#include "scotland2/shared/modloader.h"

static modloader::ModInfo modInfo{MOD_ID, VERSION, 0};

extern "C" __attribute__((visibility("default"))) void setup(CModInfo* info) noexcept {
  *info = modInfo.to_c();
  VTR::Log.info("VTR {} setup", VERSION);
}

// VTR installs no gameplay hooks: it only adds a menu. Anything thrown here is
// caught so a VTR failure never takes the game down.
extern "C" __attribute__((visibility("default"))) void late_load() noexcept {
  try {
    il2cpp_functions::Init();
    custom_types::Register::AutoRegister();
    BSML::Init();
    VTR::Config::Get().Load();
    VTR::UI::Register();
    VTR::Log.info("VTR {} loaded", VERSION);
  } catch (std::exception const& e) {
    VTR::Log.error("VTR failed to load: {}", e.what());
  } catch (...) {
    VTR::Log.error("VTR failed to load (unknown exception)");
  }
}
