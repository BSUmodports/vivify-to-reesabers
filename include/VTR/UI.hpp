#pragma once
// VTR's in-game menu: a Beat Saber flow coordinator with the standard three
// screens (left, main, right), opened from the main menu's mod button rail like
// other mods. Built with BSML so it uses the game's own controls.

#include "HMUI/FlowCoordinator.hpp"
#include "HMUI/ViewController.hpp"
#include "custom-types/shared/macros.hpp"

// Left: Config, Export Settings, Errors.
DECLARE_CLASS_CODEGEN(VTR::UI, LeftViewController, HMUI::ViewController) {
  DECLARE_OVERRIDE_METHOD_MATCH(void, DidActivate, &HMUI::ViewController::DidActivate, bool firstActivation,
                                bool addedToHierarchy, bool screenSystemEnabling);
  DECLARE_INSTANCE_METHOD(void, OnDestroy);
  DECLARE_DEFAULT_CTOR();

 public:
  void Refresh();
};

// Middle: version + upgrade, angled progress bar, map list, Index/Convert, Vivify version.
DECLARE_CLASS_CODEGEN(VTR::UI, MainViewController, HMUI::ViewController) {
  DECLARE_OVERRIDE_METHOD_MATCH(void, DidActivate, &HMUI::ViewController::DidActivate, bool firstActivation,
                                bool addedToHierarchy, bool screenSystemEnabling);
  DECLARE_INSTANCE_METHOD(void, OnDestroy);
  DECLARE_DEFAULT_CTOR();

 public:
  void Refresh();
};

// Right: output preview and statistics, Try On.
DECLARE_CLASS_CODEGEN(VTR::UI, RightViewController, HMUI::ViewController) {
  DECLARE_OVERRIDE_METHOD_MATCH(void, DidActivate, &HMUI::ViewController::DidActivate, bool firstActivation,
                                bool addedToHierarchy, bool screenSystemEnabling);
  DECLARE_OVERRIDE_METHOD_MATCH(void, DidDeactivate, &HMUI::ViewController::DidDeactivate, bool removedFromHierarchy,
                                bool screenSystemDisabling);
  DECLARE_INSTANCE_METHOD(void, OnDestroy);
  DECLARE_DEFAULT_CTOR();

 public:
  void Refresh();
};

DECLARE_CLASS_CODEGEN(VTR::UI, VTRFlowCoordinator, HMUI::FlowCoordinator) {
  DECLARE_INSTANCE_FIELD(VTR::UI::LeftViewController*, left);
  DECLARE_INSTANCE_FIELD(VTR::UI::MainViewController*, main);
  DECLARE_INSTANCE_FIELD(VTR::UI::RightViewController*, right);
  DECLARE_OVERRIDE_METHOD_MATCH(void, DidActivate, &HMUI::FlowCoordinator::DidActivate, bool firstActivation,
                                bool addedToHierarchy, bool screenSystemEnabling);
  DECLARE_OVERRIDE_METHOD_MATCH(void, BackButtonWasPressed, &HMUI::FlowCoordinator::BackButtonWasPressed,
                                HMUI::ViewController* topViewController);
  DECLARE_DEFAULT_CTOR();
};

namespace VTR::UI {
// Tilt of the progress bar: "angled downward by ~26.5 degrees" is applied as a
// pitch about the bar's horizontal axis, so the bar faces down toward the
// player from its raised position (see docs/ASSESSMENT.md).
inline constexpr float kProgressBarPitchDegrees = 26.5f;
void Register();
}  // namespace VTR::UI
