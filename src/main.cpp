#include "VTR/Common.hpp"
#include "VTR/Config.hpp"
#include "VTR/Controller.hpp"

#include <cstdlib>
#include "VTR/UI.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-functions.hpp"
#include "bsml/shared/BSML.hpp"
#include "custom-types/shared/register.hpp"
#include "scotland2/shared/modloader.h"

static modloader::ModInfo modInfo{MOD_ID, VERSION, 0};

extern "C" __attribute__((visibility("default"))) void setup(CModInfo* info) noexcept {
  *info = modInfo.to_c();
  // custom-types' supported process-wide switch for Beat Saber 1.40.8: its GC
  // liveness debug hooks read a Unity 2019 layout and can crash on this game
  // (see trail-b1az3r/vivify-quest setup()). Vivify sets it too; setting it
  // here covers VTR's own custom types even if Vivify is missing or loads
  // later. Never overrides a value already set.
  ::setenv("CT_DISABLE_LIVENESS_CHECKS", "1", 0);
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
    VTR::Controller::Get().RecoverFromPreviousCrash();
    VTR::UI::Register();
    VTR::Log.info("VTR {} loaded", VERSION);
  } catch (std::exception const& e) {
    VTR::Log.error("VTR failed to load: {}", e.what());
  } catch (...) {
    VTR::Log.error("VTR failed to load (unknown exception)");
  }
}
