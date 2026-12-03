#include "VTR/UI.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <thread>
#include <set>
#include <map>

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
#include "TMPro/TextOverflowModes.hpp"
#include "UnityEngine/HideFlags.hpp"
#include "UnityEngine/Rect.hpp"
#include "UnityEngine/Sprite.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/UI/Button.hpp"
#include "UnityEngine/UI/ContentSizeFitter.hpp"
#include "UnityEngine/UI/HorizontalLayoutGroup.hpp"
#include "UnityEngine/UI/LayoutElement.hpp"
#include "UnityEngine/UI/Toggle.hpp"
#include "UnityEngine/UI/VerticalLayoutGroup.hpp"
#include "UnityEngine/Vector2.hpp"
#include "UnityEngine/Vector3.hpp"
#include "VTR/Common.hpp"
#include "VTR/Config.hpp"
#include "VTR/Controller.hpp"
#include "VTR/DebugLog.hpp"
#include "VTR/Preview.hpp"
#include "VTR/UpdateCheck.hpp"
#include "bsml/shared/BSML/MainThreadScheduler.hpp"
#include "vtr/Paths.hpp"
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

UnityEngine::UI::LayoutElement* Layout(GameObject* go) {
  auto* le = go->GetComponent<UnityEngine::UI::LayoutElement*>();
  if (!le) le = go->AddComponent<UnityEngine::UI::LayoutElement*>();
  return le;
}

void SetHeight(GameObject* go, float h, float w = -1) {
  auto* le = Layout(go);
  le->set_preferredHeight(h);
  if (w > 0) {
    le->set_preferredWidth(w);
    le->set_minWidth(w);
    le->set_flexibleWidth(0);
  }
}

// A fixed width (preferred = min = w). The LayoutElement outranks the text's
// own preferred width, so long text wraps instead of widening its panel.
void SetWidth(GameObject* go, float w) {
  auto* le = Layout(go);
  le->set_preferredWidth(w);
  le->set_minWidth(w);
  le->set_flexibleWidth(0);
}

// Text that wraps inside `width`; with maxHeight > 0 it is also cut off with "..."
// at that height so it can never push the controls below it out of the panel.
HMUI::CurvedTextMeshPro* Text(BSML::Lite::TransformWrapper const& parent, std::string const& text, float size = 3.5f,
                              bool bold = false, float width = 0, float maxHeight = 0) {
  auto* t = BSML::Lite::CreateText(parent, text, bold ? TMPro::FontStyles::Bold : TMPro::FontStyles::Normal, size);
  t->set_richText(true);
  t->set_enableWordWrapping(true);
  if (width > 0) SetWidth(t->get_gameObject(), width);
  if (maxHeight > 0) {
    Layout(t->get_gameObject())->set_preferredHeight(maxHeight);
    t->set_overflowMode(TMPro::TextOverflowModes::Ellipsis);
  }
  return t;
}

// BSML layout groups come with a ContentSizeFitter set to preferred size, which
// makes the group as wide as its widest unwrapped line. Turn that off and pin
// the group to a fixed width instead.
template <typename L>
L* Group(L* g, float spacing = 1.0f, float width = 0) {
  g->set_spacing(spacing);
  g->set_childForceExpandHeight(false);
  g->set_childForceExpandWidth(false);
  g->set_childControlHeight(true);
  g->set_childControlWidth(true);
  if (width > 0) {
    if (auto* fitter = g->get_gameObject()->template GetComponent<UnityEngine::UI::ContentSizeFitter*>())
      fitter->set_horizontalFit(UnityEngine::UI::ContentSizeFitter::FitMode::Unconstrained);
    SetWidth(g->get_gameObject(), width);
  }
  return g;
}

// Usable inner width of a view controller's screen, in UI units.
float InnerWidth(HMUI::ViewController* vc, float fallback) {
  float w = vc->get_rectTransform()->get_rect().get_width();
  return w > 10.0f ? w - 8.0f : fallback;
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
  float width = 60;
  HMUI::CurvedTextMeshPro* devInfo = nullptr;  // dev builds: the dev build last seen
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
  int listedGeneration = -1;
} gMain;

// --------------------------------------------------------------------------- covers
// Map covers, loaded in the background (file read) and turned into sprites on
// the main thread a few at a time; kept for the session.
std::map<std::string, SafePtrUnity<UnityEngine::Sprite>> gCovers;  // by map folder
std::set<std::string> gCoverRequested;
bool gCoversDirty = false;

UnityEngine::Sprite* CoverFor(std::string const& folder) {
  auto it = gCovers.find(folder);
  return it != gCovers.end() && it->second ? it->second.ptr() : nullptr;
}

void ApplyCovers() {
  gCoversDirty = false;
  auto& c = Controller::Get();
  if (!gMain.list || !c.index) return;
  auto& data = gMain.list->data;
  for (size_t i = 0; i < c.index->maps.size() && i < static_cast<size_t>(data.size()); i++)
    if (auto* sprite = CoverFor(c.index->maps[i].folder.string())) data[i]->icon = sprite;
  gMain.list->tableView->RefreshCellsContent();
}

void RequestCovers(std::vector<std::pair<std::string, std::filesystem::path>> wanted) {
  if (wanted.empty()) return;
  std::thread([wanted = std::move(wanted)]() {
    for (auto const& [folder, file] : wanted) {
      std::string error;
      auto bytes = vtr::paths::ReadFileBounded(file, 4 * 1024 * 1024, error);
      if (!bytes) continue;
      BSML::MainThreadScheduler::Schedule([folder, data = std::move(*bytes)]() {
        try {
          auto arr = ArrayW<uint8_t>(static_cast<il2cpp_array_size_t>(data.size()));
          std::memcpy(arr.begin(), data.data(), data.size());
          auto* sprite = BSML::Utilities::LoadSpriteRaw(arr);
          if (sprite == nullptr) return;
          sprite->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
          if (auto tex = sprite->get_texture()) tex->set_hideFlags(UnityEngine::HideFlags::DontUnloadUnusedAsset);
          gCovers[folder] = sprite;
          if (!gCoversDirty) {
            gCoversDirty = true;
            BSML::MainThreadScheduler::Schedule([]() {
              try {
                ApplyCovers();
              } catch (...) {
              }
            });
          }
        } catch (...) {
        }
      });
    }
  }).detach();
}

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
    float const W = InnerWidth(this, 60.0f);
    gLeft.width = W;
    Text(parent, "Config", 5, true, W);
    auto& config = Config::Get();
    // Settings rows are sized for the wider main screen; pin them to this panel.
    auto row = [W](BSML::ToggleSetting* t) {
      SetWidth(t->get_gameObject(), W);
      return t->get_gameObject();
    };
    BSML::Lite::AddHoverHint(
        row(BSML::Lite::CreateToggle(parent, "Trails", config.convertTrails,
                                     [](bool v) {
                                       Config::Get().convertTrails = v;
                                       Config::Get().Save();
                                     })),
        "Also convert the map's saber trail (VTR 0.0.2). Models convert either way.");
    BSML::Lite::AddHoverHint(
        row(BSML::Lite::CreateToggle(parent, "Notes", config.convertNotes,
                                     [](bool v) {
                                       Config::Get().convertNotes = v;
                                       Config::Get().Save();
                                     })),
        "Also convert the map's custom notes, chains and bombs into ReeSabers Note and Bomb presets (VTR 0.2.0, "
        "needs ReeSabers 0.4). Sabers convert either way.");
    BSML::Lite::AddHoverHint(
        row(BSML::Lite::CreateToggle(parent, "Trail texture", config.trailTextures,
                                     [](bool v) {
                                       Config::Get().trailTextures = v;
                                       Config::Get().Save();
                                     })),
        "Use the map's trail texture. Turn off if a converted trail does not show up: the trail is then drawn plain "
        "in your saber colour.");
    BSML::Lite::AddHoverHint(row(BSML::Lite::CreateToggle(parent, "Mirror trail X", config.trailMirrorX,
                                                          [](bool v) {
                                                            Config::Get().trailMirrorX = v;
                                                            Config::Get().Save();
                                                          })),
                             "Mirror trail textures left-right. Convert again after changing.");
    BSML::Lite::AddHoverHint(row(BSML::Lite::CreateToggle(parent, "Mirror trail Y", config.trailMirrorY,
                                                          [](bool v) {
                                                            Config::Get().trailMirrorY = v;
                                                            Config::Get().Save();
                                                          })),
                             "Mirror trail textures top-bottom. Convert again after changing.");
    BSML::Lite::AddHoverHint(row(BSML::Lite::CreateToggle(parent, "Mirror model X", config.modelMirrorX,
                                                          [](bool v) {
                                                            Config::Get().modelMirrorX = v;
                                                            Config::Get().Save();
                                                          })),
                             "Mirror saber and note model textures left-right. Convert again after changing.");
    BSML::Lite::AddHoverHint(row(BSML::Lite::CreateToggle(parent, "Mirror model Y", config.modelMirrorY,
                                                          [](bool v) {
                                                            Config::Get().modelMirrorY = v;
                                                            Config::Get().Save();
                                                          })),
                             "Mirror saber and note model textures top-bottom. Convert again after changing.");
    BSML::Lite::AddHoverHint(
        row(BSML::Lite::CreateToggle(parent, "Count polygons", config.meshCountMode == MeshCountMode::Polygons,
                                     [](bool v) {
                                       Config::Get().meshCountMode = v ? MeshCountMode::Polygons : MeshCountMode::Triangles;
                                       Config::Get().Save();
                                       Controller::Get().Select(Controller::Get().selected);  // refresh panels
                                     })),
        "VTR's own setting: no Beat Saber mod setting for triangle vs polygon display was found to follow. Polygons "
        "merge coplanar triangle pairs into quads.");
    row(BSML::Lite::CreateToggle(parent, "Update check", config.checkForUpdates, [](bool v) {
      Config::Get().checkForUpdates = v;
      Config::Get().Save();
    }));
    BSML::Lite::AddHoverHint(row(BSML::Lite::CreateToggle(parent, "Nightly updates", config.nightlyUpdates,
                                                          [](bool v) {
                                                            Config::Get().nightlyUpdates = v;
                                                            Config::Get().Save();
                                                          })),
                             "Installs the newest nightly build of VTR by itself when you open this menu. It takes "
                             "effect the next time Beat Saber starts. The previous version is kept in "
                             "Mods/VTR/backup.");
    // Crash-recovery switches. VTR turns one off by itself if a conversion
    // crashed in that step; turn it back on here.
    BSML::Lite::AddHoverHint(row(BSML::Lite::CreateToggle(parent, "Textures", config.readTextures,
                                                          [](bool v) {
                                                            Config::Get().readTextures = v;
                                                            Config::Get().Save();
                                                          })),
                             "Embed the map's saber and trail textures in the preset.");
    BSML::Lite::AddHoverHint(row(BSML::Lite::CreateToggle(parent, "Animations", config.readAnimations,
                                                          [](bool v) {
                                                            Config::Get().readAnimations = v;
                                                            Config::Get().Save();
                                                          })),
                             "Sample the saber's animations so spins, pulses, colour loops and texture scrolls "
                             "can be converted.");
    row(BSML::Lite::CreateToggle(parent, "3D preview", config.showPreview, [](bool v) {
      Config::Get().showPreview = v;
      Config::Get().Save();
    }));

    Text(parent, "Export Settings", 5, true, W);
    BSML::Lite::AddHoverHint(row(BSML::Lite::CreateToggle(parent, "Turn saber 180\u00b0 (Z)", config.turnSaber,
                                                          [](bool v) {
                                                            Config::Get().turnSaber = v;
                                                            Config::Get().Save();
                                                          })),
                             "Converted models showed upside down in ReeSabers. On: the saber is turned 180 degrees "
                             "around its blade, as players did by hand. Turn off if it is upside down now.");
    BSML::Lite::AddHoverHint(row(BSML::Lite::CreateToggle(parent, "Re-lay trail texture", config.relayTrailTextures,
                                                          [](bool v) {
                                                            Config::Get().relayTrailTextures = v;
                                                            Config::Get().Save();
                                                          })),
                             "Beat Saber trails run their texture along the trail, ReeSabers' across it. On: the "
                             "texture is turned to match. Turn off if trail textures look sideways.");
    {
      auto* turn = BSML::Lite::CreateIncrementSetting(parent, "Trail texture turn", 0, 90.0f,
                                                      static_cast<float>(config.trailTextureTurns * 90), 0.0f, 270.0f,
                                                      [](float v) {
                                                        Config::Get().trailTextureTurns =
                                                            (static_cast<int>(v + 0.5f) / 90) % 4;
                                                        Config::Get().Save();
                                                      });
      SetWidth(turn->get_gameObject(), W);
      BSML::Lite::AddHoverHint(turn->get_gameObject(),
                               "Extra counter-clockwise turn (degrees) for trail textures. 90 puts the texture's "
                               "saber edge on the saber (found in game with 0.2.0). Convert again after changing.");
    }
    Text(parent,
         "<color=#bbbbbb>Color and Original export arrive in VTR 0.4.0. Until then, use Try On in the Output panel to "
         "install a converted preset into ReeSabers.</color>",
         3, false, W);

    if (DebugLog::IsDevBuild()) {
      Text(parent, "<color=#ff9f1a>Developer</color>", 5, true, W);
      BSML::Lite::AddHoverHint(row(BSML::Lite::CreateToggle(parent, "Debug logging", config.debugLogging,
                                                            [](bool v) {
                                                              Config::Get().debugLogging = v;
                                                              Config::Get().Save();
                                                              DebugLog::Line("config", v ? "debug logging on" : "debug logging off");
                                                            })),
                               "Logs everything VTR does and every conversion in detail to Mods/VTR/logs "
                               "(vtr-debug.txt, and a folder per conversion with the presets made).");
      BSML::Lite::AddHoverHint(row(BSML::Lite::CreateToggle(parent, "Auto-install dev", config.devAutoInstall,
                                                            [](bool v) {
                                                              Config::Get().devAutoInstall = v;
                                                              Config::Get().Save();
                                                            })),
                               "Install a newer dev build by itself when this menu opens (next launch).");
      BSML::Lite::AddHoverHint(row(BSML::Lite::CreateToggle(parent, "Use nightly", config.devUseNightly,
                                                            [](bool v) {
                                                              Config::Get().devUseNightly = v;
                                                              Config::Get().Save();
                                                              Controller::Get().DevUpdate(UpdateAction::CheckOnly);
                                                            })),
                               "Take builds from the nightly release instead of the dev branch's.");
      auto* buttons = Group(BSML::Lite::CreateHorizontalLayoutGroup(parent), 1.0f, W);
      SetHeight(buttons->get_gameObject(), 8, W);
      BSML::Lite::CreateUIButton(buttons->get_transform(), "Check", []() {
        if (!Controller::Get().devBusy) Controller::Get().DevUpdate(UpdateAction::CheckOnly);
      });
      BSML::Lite::AddHoverHint(BSML::Lite::CreateUIButton(buttons->get_transform(), "Install",
                                                          []() {
                                                            if (!Controller::Get().devBusy)
                                                              Controller::Get().DevUpdate(UpdateAction::InstallLatest);
                                                          })
                                   ->get_gameObject(),
                               "Install the latest dev build now, even an unreleased or older one, unless it is the "
                               "build you are running. Takes effect next launch; the current one is backed up.");
      gLeft.devInfo = Text(parent, "", 3, false, W, 16);
    }

    gLeft.errorsHeader = Text(parent, "Errors", 5, true, W)->get_gameObject();
    gLeft.errors = Text(parent, "", 3, false, W);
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
  if (gLeft.devInfo) {
    auto const& c = Controller::Get();
    auto const& d = c.dev;
    std::string text = "<color=#ff9f1a>Running " + (BuildCommit().empty() ? std::string("a local build") : BuildCommit().substr(0, 7)) +
                       " from '" + c.DevTag() + "' updates</color>\n";
    if (!d.commit.empty()) {
      text += "Latest: " + d.commit.substr(0, 7) + (d.branch.empty() ? "" : " on " + d.branch);
      if (!d.subject.empty()) text += "\n<color=#bbbbbb>" + d.subject + "</color>";
      text += "\n";
    }
    text += c.devBusy ? "Working..." : d.message;
    gLeft.devInfo->set_text(text);
  }
  auto problems = Controller::Get().Problems();
  gLeft.errorsHeader->SetActive(!problems.empty());
  gLeft.errors->get_gameObject()->SetActive(!problems.empty());
  std::string text;
  size_t shown = 0;
  for (auto const& p : problems) {
    if (p.severity == vtr::Severity::Info) continue;
    if (++shown > 8) {
      text += "... and " + std::to_string(problems.size() - 8) + " more (see VTR's log)\n";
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
    float const W = InnerWidth(this, 100.0f);
    float const P = std::min(92.0f, W);  // selection panel width
    auto* root = Group(BSML::Lite::CreateVerticalLayoutGroup(get_transform()), 1.0f, W);
    root->set_childAlignment(TextAnchor::UpperCenter);
    auto rootRect = root->get_rectTransform();
    rootRect->set_anchorMin(Vector2(0, 0));
    rootRect->set_anchorMax(Vector2(1, 1));
    rootRect->set_sizeDelta(Vector2(0, 0));

    // 1. Version line, highest, outside the selection panel.
    auto* header = Group(BSML::Lite::CreateHorizontalLayoutGroup(root->get_transform()), 2.0f);
    header->set_childAlignment(TextAnchor::MiddleCenter);
    SetHeight(header->get_gameObject(), 10);
    gMain.version = Text(header->get_transform(), "VTR v" + Version(), 5, true, P - 24, 10);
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
    gMain.progressLabel = Text(barHolder->get_transform(), "Idle", 3, false, P, 4.5f);
    gMain.progressLabel->set_alignment(TMPro::TextAlignmentOptions::Center);
    auto* white = BSML::Utilities::ImageResources::GetWhitePixel();
    auto* track = BSML::Lite::CreateImage(barHolder->get_transform(), white);
    track->set_color(Color(0.1f, 0.1f, 0.1f, 0.85f));
    SetHeight(track->get_gameObject(), 2.0f, 70.0f);
    auto* fill = BSML::Lite::CreateImage(track->get_transform(), white);
    // Dev builds: orange accent instead of the standard blue.
    fill->set_color(DebugLog::IsDevBuild() ? Color(1.0f, 0.62f, 0.1f, 1.0f) : Color(0.2f, 0.75f, 1.0f, 1.0f));
    gMain.progressFill = fill->get_rectTransform();
    gMain.progressFill->set_anchorMin(Vector2(0, 0));
    gMain.progressFill->set_anchorMax(Vector2(0, 1));
    gMain.progressFill->set_pivot(Vector2(0, 0.5f));
    gMain.progressFill->set_sizeDelta(Vector2(0, 0));
    gMain.progressFill->set_anchoredPosition(Vector2(0, 0));

    // 3. The selection panel.
    auto* panel = Group(BSML::Lite::CreateVerticalLayoutGroup(root->get_transform()), 1.0f, P);
    panel->set_padding(RectOffset::New_ctor(2, 2, 2, 2));
    panel->get_gameObject()->AddComponent<BSML::Backgroundable*>()->ApplyBackground("round-rect-panel");
    SetHeight(panel->get_gameObject(), 52, P);
    gMain.selection = Text(panel->get_transform(), "No map selected", 3.2f, false, P - 4, 8);
    gMain.list = BSML::Lite::CreateScrollableList(panel->get_transform(), Vector2(P - 4, 34), [](int i) {
      Controller::Get().Select(i);
    });
    auto* buttons = Group(BSML::Lite::CreateHorizontalLayoutGroup(panel->get_transform()), 3.0f);
    buttons->set_childAlignment(TextAnchor::MiddleCenter);
    gMain.index = BSML::Lite::CreateUIButton(buttons->get_transform(), "Rescan", []() { Controller::Get().StartIndex(true); });
    BSML::Lite::AddHoverHint(gMain.index->get_gameObject(),
                             "VTR finds new maps by itself when this menu opens. Rescan reads every map again.");
    gMain.convert = BSML::Lite::CreateUIButton(buttons->get_transform(), "Convert",
                                               []() { Controller::Get().StartConvert(); });

    // 4. Installed Vivify-Quest version, below the panel.
    gMain.vivify = Text(root->get_transform(), "", 3, false, W, 8);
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
  std::string build = BuildCommit().empty() ? std::string() : " <size=70%>(" + BuildCommit().substr(0, 7) + ")</size>";
  std::string badge = DebugLog::IsDevBuild() ? "<color=#ff9f1a>DEV</color> " : "";
  std::string line = badge + "VTR v" + Version() + build + (update ? "  (v" + c.update.latestVersion + " available)" : "");
  if (!c.nightly.message.empty())
    line += "\n<size=60%><color=" + std::string(c.nightly.installed ? "#7fff7f>" : "#ffd060>") + c.nightly.message +
            "</color></size>";
  gMain.version->set_text(line);
  gMain.version->set_color(update ? kRed : kWhite);
  gMain.upgrade->get_gameObject()->SetActive(update);

  float f = c.progress.phase == Phase::Idle ? (c.progress.label == "Idle" ? 0.0f : 1.0f) : c.progress.fraction;
  gMain.progressFill->set_anchorMax(Vector2(f, 1));
  gMain.progressFill->set_sizeDelta(Vector2(0, 0));
  gMain.progressLabel->set_text(c.progress.label);

  // List contents change only after an index. Only maps with custom sabers are
  // indexed into the list; each row shows the map's cover on the left.
  if (c.indexGeneration != gMain.listedGeneration) {
    gMain.listedGeneration = c.indexGeneration;
    gMain.list->data->Clear();
    std::vector<std::pair<std::string, std::filesystem::path>> wanted;
    if (c.index)
      for (auto const& m : c.index->maps) {
        std::string key = m.folder.string();
        if (!m.coverFile.empty() && !gCovers.count(key) && gCoverRequested.insert(key).second)
          if (auto file = vtr::paths::SafeJoin(m.folder, m.coverFile)) wanted.emplace_back(key, *file);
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
        gMain.list->data->Add(BSML::CustomCellInfo::construct(m.DisplayName(), sub, CoverFor(key)));
      }
    gMain.list->tableView->ReloadData();
    gMain.list->tableView->ClearSelection();
    if (c.selected >= 0) gMain.list->tableView->SelectCellWithIdx(c.selected, false);
    RequestCovers(std::move(wanted));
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
    // Fixed width and bounded text heights: long messages wrap and are cut
    // with "..." instead of stretching the panel, and Try On sits right under
    // the preview so no amount of text can push it out of reach.
    float const W = InnerWidth(this, 60.0f);
    float const T = W - 6.0f;  // text width inside the padding
    auto* root = Group(BSML::Lite::CreateVerticalLayoutGroup(get_transform()), 0.8f, W);
    root->set_childAlignment(TextAnchor::UpperCenter);
    root->set_padding(RectOffset::New_ctor(3, 3, 2, 2));
    root->get_gameObject()->AddComponent<BSML::Backgroundable*>()->ApplyBackground("round-rect-panel");
    Text(root->get_transform(), "Output", 5, true, T, 6);
    auto* area = Group(BSML::Lite::CreateVerticalLayoutGroup(root->get_transform()), 1.0f, T);
    area->set_childAlignment(TextAnchor::MiddleCenter);
    SetHeight(area->get_gameObject(), 26);
    gRight.previewAnchor = area->get_transform();
    // The preview is a plain UI image drawn on the CPU (see Preview.hpp).
    auto* image = BSML::Lite::CreateImage(area->get_transform(), BSML::Utilities::ImageResources::GetBlankSprite());
    image->set_preserveAspect(true);
    SetHeight(image->get_gameObject(), 24, 24);
    Preview::Attach(image);
    gRight.placeholder = Text(area->get_transform(), "<color=#aaaaaa>No converted saber yet</color>", 3.2f, false, T, 12);
    gRight.placeholder->set_alignment(TMPro::TextAlignmentOptions::Center);
    gRight.tryOn = BSML::Lite::CreateUIButton(root->get_transform(), "Try On", []() { Controller::Get().StartTryOn(); });
    BSML::Lite::AddHoverHint(gRight.tryOn->get_gameObject(),
                             "Installs the converted preset into ReeSabers (never overwrites presets VTR did not make). "
                             "Your current saber is not changed.");
    gRight.shaders = Text(root->get_transform(), "", 3.0f, false, T, 4);
    gRight.mesh = Text(root->get_transform(), "", 3.0f, false, T, 4);
    gRight.materials = Text(root->get_transform(), "", 3.0f, false, T, 4);
    gRight.animations = Text(root->get_transform(), "", 3.0f, false, T, 4);
    BSML::Lite::AddHoverHint(gRight.animations->get_gameObject(),
                             "ReeSabers has no keyframe animation. Steady spins, scale and colour loops and texture "
                             "scrolls are converted; other movement is listed under the warnings.");
    gRight.fps = Text(root->get_transform(), "", 3.0f, false, T, 8);
    BSML::Lite::AddHoverHint(gRight.fps->get_gameObject(),
                             "An estimate, not a measurement: Quest 2 at 90 Hz, ~1.2M triangles per frame, 0.02 ms "
                             "per draw, 0.12 ms per trail, 9 ms for the rest of the map. Both hands counted.");
    gRight.warnings = Text(root->get_transform(), "", 2.6f, false, T, 12);
    gRight.status = Text(root->get_transform(), "", 2.6f, false, T, 10);
    Controller::Get().Subscribe(this, [this]() { Refresh(); });
  }
  Preview::SetVisible(true);
  Refresh();
}

void RightViewController::DidDeactivate(bool, bool) { Preview::SetVisible(false); }

void RightViewController::OnDestroy() {
  Controller::Get().Unsubscribe(this);
  Preview::Clear();
  Preview::Attach(nullptr);
  gRight = {};
}

void RightViewController::Refresh() {
  if (!gRight.shaders) return;
  auto& c = Controller::Get();
  auto const* r = c.result ? &*c.result : nullptr;
  if (r != gRight.shownResult) {
    gRight.shownResult = r;
    if (r && Config::Get().showPreview) Preview::Show(r->preview);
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
    gRight.fps->set_text("Est. FPS: ~" + Fmt("%.0f", m.fps->estimatedFps) + " <color=#aaaaaa>(+" +
                         Fmt("%.2f", m.fps->costMs) + " ms, " + Fmt("%.1f", m.fps->budgetPercent) +
                         "% of 90 Hz; estimate)</color>");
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
      if (p.status == vtr::PropertyStatus::Converted || lines >= 3) continue;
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
    SetTitle(DebugLog::IsDevBuild() ? "VTR Dev - Vivify to ReeSabers" : "VTR - Vivify to ReeSabers",
             HMUI::ViewController::AnimationType::None);
    set_showBackButton(true);
    left = BSML::Helpers::CreateViewController<LeftViewController*>();
    main = BSML::Helpers::CreateViewController<MainViewController*>();
    right = BSML::Helpers::CreateViewController<RightViewController*>();
    ProvideInitialViewControllers(main, left, right, nullptr, nullptr);
  }
  auto& c = Controller::Get();
  c.RefreshEnvironment();
  c.CheckUpdates();
  c.AutoIndex();  // only new or changed map folders are read
}

void VTRFlowCoordinator::BackButtonWasPressed(HMUI::ViewController*) {
  _parentFlowCoordinator->DismissFlowCoordinator(this, HMUI::ViewController::AnimationDirection::Horizontal, nullptr,
                                                 false);
}

void Register() {
  BSML::Register::RegisterMainMenu<VTRFlowCoordinator*>(DebugLog::IsDevBuild() ? "VTR Dev" : "VTR",
                                                       "Convert Vivify map sabers into ReeSabers presets");
}

}  // namespace VTR::UI
