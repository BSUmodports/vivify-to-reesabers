#include "VTR/UI.hpp"

#include <cstdio>

#include "HMUI/CurvedTextMeshPro.hpp"
#include "HMUI/ImageView.hpp"
#include "HMUI/TableView.hpp"
#include "HMUI/ViewController.hpp"
#include "TMPro/FontStyles.hpp"
#include "TMPro/TextAlignmentOptions.hpp"
#include "UnityEngine/Application.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/RectOffset.hpp"
#include "UnityEngine/RectTransform.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/UI/Button.hpp"
#include "UnityEngine/UI/HorizontalLayoutGroup.hpp"
#include "UnityEngine/UI/LayoutElement.hpp"
#include "UnityEngine/UI/Toggle.hpp"
#include "UnityEngine/UI/VerticalLayoutGroup.hpp"
#include "UnityEngine/Vector2.hpp"
#include "UnityEngine/Vector3.hpp"
#include "VTR/Common.hpp"
#include "VTR/Config.hpp"
#include "VTR/Controller.hpp"
#include "VTR/Preview.hpp"
#include "bsml/shared/BSML-Lite.hpp"
#include "bsml/shared/BSML.hpp"
#include "bsml/shared/BSML/Components/Backgroundable.hpp"
#include "bsml/shared/BSML/Components/CustomListTableData.hpp"
#include "bsml/shared/BSML/Components/Settings/ToggleSetting.hpp"
#include "bsml/shared/Helpers/creation.hpp"
#include "bsml/shared/Helpers/utilities.hpp"

DEFINE_TYPE(VTR::UI, LeftViewController);
DEFINE_TYPE(VTR::UI, MainViewController);
DEFINE_TYPE(VTR::UI, RightViewController);
DEFINE_TYPE(VTR::UI, VTRFlowCoordinator);

using namespace UnityEngine;

namespace VTR::UI {

namespace {

Color const kRed(1.0f, 0.35f, 0.35f, 1.0f);
Color const kWhite(1, 1, 1, 1);
Color const kDim(0.75f, 0.75f, 0.75f, 1.0f);

HMUI::CurvedTextMeshPro* Text(BSML::Lite::TransformWrapper const& parent, std::string const& text, float size = 3.5f,
                              bool bold = false) {
  auto* t = BSML::Lite::CreateText(parent, text, bold ? TMPro::FontStyles::Bold : TMPro::FontStyles::Normal, size);
  t->set_richText(true);
  t->set_enableWordWrapping(true);
  return t;
}

void SetHeight(GameObject* go, float h, float w = -1) {
  auto* le = go->GetComponent<UnityEngine::UI::LayoutElement*>();
  if (!le) le = go->AddComponent<UnityEngine::UI::LayoutElement*>();
  le->set_preferredHeight(h);
  if (w > 0) le->set_preferredWidth(w);
}

template <typename L>
L* Group(L* g, float spacing = 1.0f) {
  g->set_spacing(spacing);
  g->set_childForceExpandHeight(false);
  g->set_childForceExpandWidth(false);
  g->set_childControlHeight(true);
  g->set_childControlWidth(true);
  return g;
}

std::string Fmt(char const* f, double v) {
  char buf[64];
  std::snprintf(buf, sizeof(buf), f, v);
  return buf;
}

std::string Count(size_t n) {
  std::string s = std::to_string(n), out;
  for (size_t i = 0; i < s.size(); i++) {
    if (i && (s.size() - i) % 3 == 0) out.push_back(',');
    out.push_back(s[i]);
  }
  return out;
}

// --------------------------------------------------------------------------- left
struct LeftWidgets {
  GameObject* errorsHeader = nullptr;
  HMUI::CurvedTextMeshPro* errors = nullptr;
} gLeft;

// --------------------------------------------------------------------------- main
struct MainWidgets {
  HMUI::CurvedTextMeshPro* version = nullptr;
  UnityEngine::UI::Button* upgrade = nullptr;
  HMUI::CurvedTextMeshPro* progressLabel = nullptr;
  RectTransform* progressFill = nullptr;
  HMUI::CurvedTextMeshPro* selection = nullptr;
  BSML::CustomListTableData* list = nullptr;
  UnityEngine::UI::Button* index = nullptr;
  UnityEngine::UI::Button* convert = nullptr;
  HMUI::CurvedTextMeshPro* vivify = nullptr;
  size_t listedMaps = static_cast<size_t>(-1);
  void const* listedIndex = nullptr;
} gMain;

// --------------------------------------------------------------------------- right
struct RightWidgets {
  Transform* previewAnchor = nullptr;
  HMUI::CurvedTextMeshPro* placeholder = nullptr;
  HMUI::CurvedTextMeshPro* shaders = nullptr;
  HMUI::CurvedTextMeshPro* mesh = nullptr;
  HMUI::CurvedTextMeshPro* fps = nullptr;
  HMUI::CurvedTextMeshPro* materials = nullptr;
  HMUI::CurvedTextMeshPro* animations = nullptr;
  HMUI::CurvedTextMeshPro* warnings = nullptr;
  HMUI::CurvedTextMeshPro* status = nullptr;
  UnityEngine::UI::Button* tryOn = nullptr;
  void const* shownResult = nullptr;
} gRight;

}  // namespace

// =========================================================================== Left
void LeftViewController::DidActivate(bool firstActivation, bool, bool) {
  if (firstActivation) {
    auto* container = BSML::Lite::CreateScrollableSettingsContainer(get_transform());
    auto parent = container->get_transform();
    Text(parent, "Config", 5, true);
    auto& config = Config::Get();
    BSML::Lite::AddHoverHint(
        BSML::Lite::CreateToggle(parent, "Convert trails", config.convertTrails,
                                 [](bool v) {
                                   Config::Get().convertTrails = v;
                                   Config::Get().Save();
                                 })->get_gameObject(),
        "Also convert the map's saber trail (VTR 0.0.2). Models convert either way.");
    BSML::Lite::AddHoverHint(
        BSML::Lite::CreateToggle(parent, "Show polygons (VTR fallback)", config.meshCountMode == MeshCountMode::Polygons,
                                 [](bool v) {
                                   Config::Get().meshCountMode = v ? MeshCountMode::Polygons : MeshCountMode::Triangles;
                                   Config::Get().Save();
                                   Controller::Get().Select(Controller::Get().selected);  // refresh panels
                                 })->get_gameObject(),
        "VTR's own setting: no Beat Saber mod setting for triangle vs polygon display was found to follow. Polygons "
        "merge coplanar triangle pairs into quads.");
    BSML::Lite::CreateToggle(parent, "Check for VTR updates", config.checkForUpdates, [](bool v) {
      Config::Get().checkForUpdates = v;
      Config::Get().Save();
    });
    // Crash-recovery switches. VTR turns one off by itself if a conversion
    // crashed in that step; turn it back on here.
    BSML::Lite::AddHoverHint(
        BSML::Lite::CreateToggle(parent, "Read unreadable meshes", config.useReadableCopy,
                                 [](bool v) {
                                   Config::Get().useReadableCopy = v;
                                   Config::Get().Save();
                                 })->get_gameObject(),
        "Uses a temporary readable copy of the map's bundle so saber models can be read. Off: only meshes the map "
        "author made readable convert.");
    BSML::Lite::AddHoverHint(BSML::Lite::CreateToggle(parent, "Read textures", config.readTextures,
                                                      [](bool v) {
                                                        Config::Get().readTextures = v;
                                                        Config::Get().Save();
                                                      })->get_gameObject(),
                             "Embed the map's saber and trail textures in the preset.");
    BSML::Lite::AddHoverHint(BSML::Lite::CreateToggle(parent, "Read animations", config.readAnimations,
                                                      [](bool v) {
                                                        Config::Get().readAnimations = v;
                                                        Config::Get().Save();
                                                      })->get_gameObject(),
                             "Sample the saber's animations so spins, pulses, colour loops and texture scrolls "
                             "can be converted.");
    BSML::Lite::CreateToggle(parent, "Show 3D preview", config.showPreview, [](bool v) {
      Config::Get().showPreview = v;
      Config::Get().Save();
    });

    Text(parent, "Export Settings", 5, true);
    Text(parent,
         "<color=#bbbbbb>Color and Original export arrive in VTR 0.4.0. Until then, use Try On in the Output panel to "
         "install a converted preset into ReeSabers.</color>",
         3);

    gLeft.errorsHeader = Text(parent, "Errors", 5, true)->get_gameObject();
    gLeft.errors = Text(parent, "", 3);
    Controller::Get().Subscribe(this, [this]() { Refresh(); });
  }
  Refresh();
}

void LeftViewController::OnDestroy() {
  Controller::Get().Unsubscribe(this);
  gLeft = {};
}

void LeftViewController::Refresh() {
  if (!gLeft.errors) return;
  auto problems = Controller::Get().Problems();
  gLeft.errorsHeader->SetActive(!problems.empty());
  gLeft.errors->get_gameObject()->SetActive(!problems.empty());
  std::string text;
  size_t shown = 0;
  for (auto const& p : problems) {
    if (p.severity == vtr::Severity::Info) continue;
    if (++shown > 30) {
      text += "... and " + std::to_string(problems.size() - 30) + " more (see VTR's log)\n";
      break;
    }
    bool error = p.severity == vtr::Severity::Error;
    text += std::string(error ? "<color=#ff6060>Error" : "<color=#ffd060>Warning") + "</color> <b>" + p.subject +
            "</b>: " + p.message + "\n";
  }
  gLeft.errors->set_text(text);
}

// =========================================================================== Main
void MainViewController::DidActivate(bool firstActivation, bool, bool) {
  if (firstActivation) {
    auto* root = Group(BSML::Lite::CreateVerticalLayoutGroup(get_transform()), 1.0f);
    auto rootRect = root->get_rectTransform();
    rootRect->set_anchorMin(Vector2(0, 0));
    rootRect->set_anchorMax(Vector2(1, 1));
    rootRect->set_sizeDelta(Vector2(0, 0));

    // 1. Version line, highest, outside the selection panel.
    auto* header = Group(BSML::Lite::CreateHorizontalLayoutGroup(root->get_transform()), 2.0f);
    header->set_childAlignment(TextAnchor::MiddleCenter);
    SetHeight(header->get_gameObject(), 7);
    gMain.version = Text(header->get_transform(), "VTR v" + Version(), 5, true);
    gMain.upgrade = BSML::Lite::CreateUIButton(header->get_transform(), "Upgrade", []() {
      auto const& u = Controller::Get().update;
      if (!u.releaseUrl.empty()) Application::OpenURL(u.releaseUrl);  // explicit click only; never auto-updates
    });
    BSML::Lite::AddHoverHint(gMain.upgrade->get_gameObject(), "Opens the release page of the newer VTR version");
    gMain.upgrade->get_gameObject()->SetActive(false);

    // 2. Progress bar directly below, still outside the panel, pitched down 26.5 degrees.
    auto* barHolder = Group(BSML::Lite::CreateVerticalLayoutGroup(root->get_transform()), 0.5f);
    barHolder->set_childAlignment(TextAnchor::MiddleCenter);
    SetHeight(barHolder->get_gameObject(), 9);
    barHolder->get_transform()->set_localEulerAngles(Vector3(kProgressBarPitchDegrees, 0, 0));
    gMain.progressLabel = Text(barHolder->get_transform(), "Idle", 3);
    gMain.progressLabel->set_alignment(TMPro::TextAlignmentOptions::Center);
    auto* white = BSML::Utilities::ImageResources::GetWhitePixel();
    auto* track = BSML::Lite::CreateImage(barHolder->get_transform(), white);
    track->set_color(Color(0.1f, 0.1f, 0.1f, 0.85f));
    SetHeight(track->get_gameObject(), 2.0f, 70.0f);
    auto* fill = BSML::Lite::CreateImage(track->get_transform(), white);
    fill->set_color(Color(0.2f, 0.75f, 1.0f, 1.0f));
    gMain.progressFill = fill->get_rectTransform();
    gMain.progressFill->set_anchorMin(Vector2(0, 0));
    gMain.progressFill->set_anchorMax(Vector2(0, 1));
    gMain.progressFill->set_pivot(Vector2(0, 0.5f));
    gMain.progressFill->set_sizeDelta(Vector2(0, 0));
    gMain.progressFill->set_anchoredPosition(Vector2(0, 0));

    // 3. The selection panel.
    auto* panel = Group(BSML::Lite::CreateVerticalLayoutGroup(root->get_transform()), 1.0f);
    panel->set_padding(RectOffset::New_ctor(2, 2, 2, 2));
    panel->get_gameObject()->AddComponent<BSML::Backgroundable*>()->ApplyBackground("round-rect-panel");
    SetHeight(panel->get_gameObject(), 52, 92);
    gMain.selection = Text(panel->get_transform(), "No map selected", 3.2f);
    gMain.list = BSML::Lite::CreateScrollableList(panel->get_transform(), Vector2(88, 36), [](int i) {
      Controller::Get().Select(i);
    });
    auto* buttons = Group(BSML::Lite::CreateHorizontalLayoutGroup(panel->get_transform()), 3.0f);
    buttons->set_childAlignment(TextAnchor::MiddleCenter);
    gMain.index = BSML::Lite::CreateUIButton(buttons->get_transform(), "Index", []() { Controller::Get().StartIndex(); });
    BSML::Lite::AddHoverHint(gMain.index->get_gameObject(),
                             "Scan your installed Vivify maps for converter bundles and custom sabers");
    gMain.convert = BSML::Lite::CreateUIButton(buttons->get_transform(), "Convert",
                                               []() { Controller::Get().StartConvert(); });

    // 4. Installed Vivify-Quest version, below the panel.
    gMain.vivify = Text(root->get_transform(), "", 3);
    gMain.vivify->set_alignment(TMPro::TextAlignmentOptions::Center);

    Controller::Get().Subscribe(this, [this]() { Refresh(); });
  }
  Refresh();
}

void MainViewController::OnDestroy() {
  Controller::Get().Unsubscribe(this);
  gMain = {};
}

void MainViewController::Refresh() {
  if (!gMain.version) return;
  auto& c = Controller::Get();
  bool update = c.update.available;
  gMain.version->set_text("VTR v" + Version() + (update ? "  (v" + c.update.latestVersion + " available)" : ""));
  gMain.version->set_color(update ? kRed : kWhite);
  gMain.upgrade->get_gameObject()->SetActive(update);

  float f = c.progress.phase == Phase::Idle ? (c.progress.label == "Idle" ? 0.0f : 1.0f) : c.progress.fraction;
  gMain.progressFill->set_anchorMax(Vector2(f, 1));
  gMain.progressFill->set_sizeDelta(Vector2(0, 0));
  gMain.progressLabel->set_text(c.progress.label);

  // List contents change only after an index.
  void const* indexId = c.index ? static_cast<void const*>(&*c.index) : nullptr;
  size_t count = c.index ? c.index->maps.size() : 0;
  if (indexId != gMain.listedIndex || count != gMain.listedMaps) {
    gMain.listedIndex = indexId;
    gMain.listedMaps = count;
    gMain.list->data->Clear();
    if (c.index)
      for (auto const& m : c.index->maps) {
        std::string sub;
        if (m.eligible) {
          auto best = m.bundles.Best();
          char const* from = "";
          switch (best->origin) {
            case vtr::index::BundleOrigin::Android: from = "Quest bundle"; break;
            case vtr::index::BundleOrigin::VivifyConverted: from = "Vivify-converted bundle"; break;
            case vtr::index::BundleOrigin::Unnamed: from = "unnamed bundle"; break;
            case vtr::index::BundleOrigin::Pc: from = "PC bundle (not converted yet)"; break;
          }
          sub = std::string("<color=#7fff7f>Custom saber</color> <color=#aaaaaa>from ") + from + "</color>";
        } else {
          sub = "<color=#aaaaaa>" + m.ineligibleReason + "</color>";
        }
        gMain.list->data->Add(BSML::CustomCellInfo::construct(m.DisplayName(), sub));
      }
    gMain.list->tableView->ReloadData();
    gMain.list->tableView->ClearSelection();
  }
  if (c.index && c.selected >= 0 && c.selected < static_cast<int>(c.index->maps.size())) {
    auto const& m = c.index->maps[c.selected];
    gMain.selection->set_text("<b>" + m.DisplayName() + "</b> - " + (m.eligible ? "eligible" : m.ineligibleReason));
  } else if (c.index) {
    gMain.selection->set_text(c.index->maps.empty() ? c.status : "Select a map. " + c.status);
  } else {
    gMain.selection->set_text(c.status);
  }

  gMain.index->set_interactable(c.CanIndex());
  gMain.convert->set_interactable(c.CanConvert());
  auto const& env = c.env;
  std::string vivify = "Vivify-Quest: ";
  vivify += env && env->vivifyVersion ? "v" + *env->vivifyVersion : "<color=#ff6060>not installed</color>";
  if (env && !env->GameSupported()) vivify += "   <color=#ff6060>" + env->GameMessage() + "</color>";
  gMain.vivify->set_text(vivify);
}

// =========================================================================== Right
void RightViewController::DidActivate(bool firstActivation, bool, bool) {
  if (firstActivation) {
    auto* root = Group(BSML::Lite::CreateVerticalLayoutGroup(get_transform()), 1.0f);
    root->set_padding(RectOffset::New_ctor(3, 3, 2, 2));
    root->get_gameObject()->AddComponent<BSML::Backgroundable*>()->ApplyBackground("round-rect-panel");
    Text(root->get_transform(), "Output", 5, true);
    auto* area = Group(BSML::Lite::CreateVerticalLayoutGroup(root->get_transform()));
    area->set_childAlignment(TextAnchor::MiddleCenter);
    SetHeight(area->get_gameObject(), 30);
    gRight.previewAnchor = area->get_transform();
    gRight.placeholder = Text(area->get_transform(), "<color=#aaaaaa>No converted saber yet</color>", 3.2f);
    gRight.placeholder->set_alignment(TMPro::TextAlignmentOptions::Center);
    gRight.shaders = Text(root->get_transform(), "", 3.2f);
    gRight.mesh = Text(root->get_transform(), "", 3.2f);
    gRight.materials = Text(root->get_transform(), "", 3.2f);
    gRight.animations = Text(root->get_transform(), "", 3.2f);
    BSML::Lite::AddHoverHint(gRight.animations->get_gameObject(),
                             "ReeSabers has no keyframe animation. Steady spins, scale and colour loops and texture "
                             "scrolls are converted; other movement is listed under the warnings.");
    gRight.fps = Text(root->get_transform(), "", 3.2f);
    BSML::Lite::AddHoverHint(gRight.fps->get_gameObject(),
                             "An estimate, not a measurement: Quest 2 at 90 Hz, ~1.2M triangles per frame, 0.02 ms "
                             "per draw, 0.12 ms per trail, 9 ms for the rest of the map. Both hands counted.");
    gRight.warnings = Text(root->get_transform(), "", 2.8f);
    gRight.status = Text(root->get_transform(), "", 2.8f);
    gRight.tryOn = BSML::Lite::CreateUIButton(root->get_transform(), "Try On", []() { Controller::Get().StartTryOn(); });
    BSML::Lite::AddHoverHint(gRight.tryOn->get_gameObject(),
                             "Installs the converted preset into ReeSabers (never overwrites presets VTR did not make). "
                             "Your current saber is not changed.");
    Controller::Get().Subscribe(this, [this]() { Refresh(); });
  }
  Preview::SetVisible(true);
  Refresh();
}

void RightViewController::DidDeactivate(bool, bool) { Preview::SetVisible(false); }

void RightViewController::OnDestroy() {
  Controller::Get().Unsubscribe(this);
  Preview::Clear();
  gRight = {};
}

void RightViewController::Refresh() {
  if (!gRight.shaders) return;
  auto& c = Controller::Get();
  auto const* r = c.result ? &*c.result : nullptr;
  if (r != gRight.shownResult) {
    gRight.shownResult = r;
    if (r && Config::Get().showPreview) Preview::Show(gRight.previewAnchor, r->preview);
    else Preview::Clear();
  }
  bool hasModel = r && !r->preview.empty();
  gRight.placeholder->get_gameObject()->SetActive(!hasModel);
  if (r && !hasModel) {
    // Say why there is no model: the first model error, else the first
    // renderer that could not be converted.
    std::string why;
    for (auto const& d : r->report.diagnostics)
      if (d.severity == vtr::Severity::Error && (d.code.starts_with("model.") || d.code.starts_with("mesh.") ||
                                                 d.code.starts_with("extract."))) {
        why = d.message;
        break;
      }
    if (why.empty())
      for (auto const& p : r->report.properties)
        if (p.feature == "model" && p.status == vtr::PropertyStatus::Unsupported) {
          why = p.property;
          break;
        }
    std::string head = r->packages.empty() ? "<color=#ff6060>No output</color>" : "<color=#ffd060>Trail only: no model converted</color>";
    gRight.placeholder->set_text(head + (why.empty() ? "" : "\n<size=80%>" + why + "</size>"));
  }

  auto na = [](std::optional<size_t> const& v) { return v ? Count(*v) : std::string("N/A"); };
  auto const& m = r ? r->metrics : vtr::metrics::Metrics{};
  gRight.shaders->set_text("Shaders (converted): " + na(m.convertedShaderCount) +
                           (m.sourceShaderCount ? "  <color=#aaaaaa>(map used " + Count(*m.sourceShaderCount) + ")</color>" : ""));
  bool polys = Config::Get().meshCountMode == MeshCountMode::Polygons;
  gRight.mesh->set_text(std::string(polys ? "Polygons: " : "Triangles: ") + na(polys ? m.polygons : m.triangles));
  gRight.materials->set_text("Materials: " + na(m.materials) + "   Textures: " + na(m.textures));
  if (m.animationTracks && *m.animationTracks > 0)
    gRight.animations->set_text("Animations: " + Count(*m.animationsConverted) + " of " + Count(*m.animationTracks) +
                                " animated values converted");
  else
    gRight.animations->set_text(r ? "Animations: none found" : "Animations: N/A");
  if (m.fps)
    gRight.fps->set_text("Est. FPS impact: ~" + Fmt("%.2f", m.fps->costMs) + " ms/frame (" +
                         Fmt("%.1f", m.fps->budgetPercent) + "% of 90 Hz), est. " + Fmt("%.0f", m.fps->estimatedFps) +
                         " FPS <color=#aaaaaa>(estimate)</color>");
  else
    gRight.fps->set_text("Est. FPS impact: N/A");

  std::string warn;
  if (r) {
    size_t approx = r->report.Count(vtr::PropertyStatus::Approximated);
    size_t skipped = r->report.Count(vtr::PropertyStatus::Skipped);
    size_t unsupported = r->report.Count(vtr::PropertyStatus::Unsupported);
    warn = "<color=#ffd060>" + std::to_string(approx) + " approximated, " + std::to_string(skipped) + " skipped, " +
           std::to_string(unsupported) + " unsupported</color>";
    size_t lines = 0;
    for (auto const& p : r->report.properties) {
      if (p.status == vtr::PropertyStatus::Converted || lines >= 4) continue;
      warn += "\n- " + p.feature + " " + p.property + ": " + vtr::ToString(p.status);
      lines++;
    }
  }
  gRight.warnings->set_text(warn);
  std::string status = c.status;
  if (c.install.attempted) status += "\n" + c.install.message;
  if (!c.CanTryOn() && r && !r->packages.empty()) status += "\n<color=#ffd060>" + c.TryOnBlocker() + "</color>";
  gRight.status->set_text(status);
  gRight.tryOn->set_interactable(c.CanTryOn());
}

// =========================================================================== Flow
void VTRFlowCoordinator::DidActivate(bool firstActivation, bool, bool) {
  if (firstActivation) {
    SetTitle("VTR - Vivify to ReeSabers", HMUI::ViewController::AnimationType::None);
    set_showBackButton(true);
    left = BSML::Helpers::CreateViewController<LeftViewController*>();
    main = BSML::Helpers::CreateViewController<MainViewController*>();
    right = BSML::Helpers::CreateViewController<RightViewController*>();
    ProvideInitialViewControllers(main, left, right, nullptr, nullptr);
  }
  auto& c = Controller::Get();
  c.RefreshEnvironment();
  c.CheckUpdates();
}

void VTRFlowCoordinator::BackButtonWasPressed(HMUI::ViewController*) {
  _parentFlowCoordinator->DismissFlowCoordinator(this, HMUI::ViewController::AnimationDirection::Horizontal, nullptr,
                                                 false);
}

void Register() {
  BSML::Register::RegisterMainMenu<VTRFlowCoordinator*>("VTR", "Convert Vivify map sabers into ReeSabers presets");
}

}  // namespace VTR::UI
