#include "vtr/Converter.hpp"

#include <algorithm>
#include <cmath>

#include <map>
#include <set>

#include "vtr/Animation.hpp"
#include "vtr/Glb.hpp"
#include "vtr/Materials.hpp"
#include "vtr/Hash.hpp"
#include "vtr/Paths.hpp"

namespace vtr {

namespace {

// Puts the model modules under one group turned by `rotation`, and moves the
// trail's offset the same way, so the whole saber turns together.
void OrientSaber(reesabers::Package& pkg, index::Vec3 rotation, Report& report) {
  if (rotation.x == 0 && rotation.y == 0 && rotation.z == 0) return;
  auto* roots = pkg.preset.FindMut("Roots");
  if (roots == nullptr || roots->AsArray().empty()) return;
  auto* modules = roots->MutArray().front().FindMut("Modules");
  if (modules == nullptr) return;
  std::vector<json::Value> models, rest;
  for (auto& m : modules->MutArray()) {
    std::string id = m.GetString("ModuleId").value_or("");
    (id == "reezonate.simple-trail" ? rest : models).push_back(std::move(m));
  }
  // Unity Euler (Z, then X, then Y), degrees.
  constexpr double kRad = 3.14159265358979 / 180.0;
  auto turn = [&](double& x, double& y, double& z) {
    double cz = std::cos(rotation.z * kRad), sz = std::sin(rotation.z * kRad);
    double cx = std::cos(rotation.x * kRad), sx = std::sin(rotation.x * kRad);
    double cy = std::cos(rotation.y * kRad), sy = std::sin(rotation.y * kRad);
    double x1 = cz * x - sz * y, y1 = sz * x + cz * y, z1 = z;
    double y2 = cx * y1 - sx * z1, z2 = sx * y1 + cx * z1, x2 = x1;
    x = cy * x2 + sy * z2;
    z = -sy * x2 + cy * z2;
    y = y2;
    auto snap = [](double& v) {
      if (std::fabs(v) < 1e-9) v = 0;
    };
    snap(x);
    snap(y);
    snap(z);
  };
  for (auto& t : rest) {
    auto* lt = t.FindMut("Config") ? t.FindMut("Config")->FindMut("LocalTransform") : nullptr;
    auto* pos = lt ? lt->FindMut("Position") : nullptr;
    if (pos == nullptr) continue;
    double x = pos->GetNumber("x").value_or(0), y = pos->GetNumber("y").value_or(0), z = pos->GetNumber("z").value_or(0);
    turn(x, y, z);
    pos->Set("x", x);
    pos->Set("y", y);
    pos->Set("z", z);
  }
  json::Value result = json::Value::MakeArray();
  if (!models.empty()) {
    json::Value group = reesabers::GroupModule("Model (Vivify)", {0, 0, 0}, {0, 0, 0}, std::move(models));
    auto* rot = group.FindMut("Config")->FindMut("LocalTransform")->FindMut("Rotation");
    rot->Set("x", rotation.x);
    rot->Set("y", rotation.y);
    rot->Set("z", rotation.z);
    result.Push(std::move(group));
  }
  for (auto& t : rest) result.Push(std::move(t));
  *modules = std::move(result);
  report.Property("model", "orientation", PropertyStatus::Approximated,
                  "turned (" + std::to_string(static_cast<int>(rotation.x)) + ", " +
                      std::to_string(static_cast<int>(rotation.y)) + ", " + std::to_string(static_cast<int>(rotation.z)) +
                      ") degrees so it stands the right way up in ReeSabers (change in Export Settings)");
}

}  // namespace

char const* ToString(ConversionStatus s) {
  switch (s) {
    case ConversionStatus::Success: return "success";
    case ConversionStatus::PartialSuccess: return "partial-success";
    case ConversionStatus::Failed: return "failed";
  }
  return "?";
}

namespace {

struct HandOutput {
  std::optional<reesabers::Package> package;
  PreviewModel preview;
  size_t triangles = 0, polygons = 0, vertices = 0, draws = 0, trails = 0;
  std::set<std::string> sourceShaders;
  std::set<std::string> outputMaterials;
  bool lostContent = false;  // something the map asked for did not make it
  size_t materials = 0, animationTracks = 0, animationsConverted = 0;
  json::Value materialColors = json::Value::MakeArray();
};

// The game's default saber colours (Beat Saber's default scheme), used only to
// show "follows the saber colour" in the preview.
Color DefaultSaberColor(std::string const& hand) {
  return hand == "left" ? Color{0.784f, 0.078f, 0.078f, 1} : Color{0.157f, 0.557f, 0.824f, 1};
}

// Copy of `mesh` moved by -pivot (geometry inside a spin group is relative to its pivot).
MeshData Offset(MeshData const& mesh, index::Vec3 pivot) {
  MeshData m = mesh;
  for (size_t i = 0; i + 2 < m.positions.size(); i += 3) {
    m.positions[i] -= pivot.x;
    m.positions[i + 1] -= pivot.y;
    m.positions[i + 2] -= pivot.z;
  }
  return m;
}

bool SameTrail(std::optional<TrailSource> const& a, std::optional<TrailSource> const& b) {
  if (a.has_value() != b.has_value()) return false;
  if (!a) return true;
  auto eqv = [](std::optional<index::Vec3> const& x, std::optional<index::Vec3> const& y) {
    if (x.has_value() != y.has_value()) return false;
    return !x || (x->x == y->x && x->y == y->y && x->z == y->z);
  };
  return a->assignment.asset == b->assignment.asset && a->assignment.duration == b->assignment.duration &&
         a->assignment.granularity == b->assignment.granularity &&
         a->assignment.samplingFrequency == b->assignment.samplingFrequency &&
         eqv(a->assignment.topPos, b->assignment.topPos) && eqv(a->assignment.bottomPos, b->assignment.bottomPos);
}

HandOutput BuildHand(std::string const& label, std::string const& presetName, std::string const& fileStem,
                     std::string const& description, HandSource const* hand, TrailSource const* trail,
                     ConvertOptions const& options, Report& report) {
  HandOutput out;
  out.preview.hand = label;
  auto pkg = reesabers::NewPackage(presetName, fileStem, description);
  size_t modules = 0;

  if (options.convertModels && hand != nullptr) {
    std::string const subject = hand->assetPath.empty() ? label : hand->assetPath;
    if (!hand->prefabFound) {
      report.Error("model.prefab_missing", subject,
                   "The saber prefab '" + hand->assetPath + "' was not found in the map's bundle");
      out.lostContent = true;
    } else {
      for (auto const& skipped : hand->skippedRenderers) {
        report.Property("model", skipped, PropertyStatus::Unsupported, "renderer not converted");
        out.lostContent = true;
      }
      // 0.1.0: animations decide grouping (parts under a spinning node go in a
      // spinning group); materials decide one model module per material.
      animation::Plan anim = animation::Analyze(*hand, report, subject);
      out.animationTracks += anim.tracks;
      out.animationsConverted += anim.converted;
      if (anim.tracks > 0 || anim.converted > 0) out.lostContent |= anim.unsupported > 0;

      struct Key {
        int spin;  // index into anim.spins, -1 = none
        int mat;
        bool operator<(Key const& o) const { return spin != o.spin ? spin < o.spin : mat < o.mat; }
      };
      std::map<Key, std::vector<std::pair<size_t, size_t>>> groups;
      for (size_t p = 0; p < hand->parts.size(); p++) {
        auto const& part = hand->parts[p];
        std::string err = part.mesh.Validate();
        if (!err.empty()) {
          report.Error("mesh.invalid", subject + "/" + part.name, "Mesh skipped: " + err);
          out.lostContent = true;
          continue;
        }
        if (part.skinned)
          report.Property("model", part.name, PropertyStatus::Approximated,
                          "skinned mesh converted in its bind pose (no bones/animation)");
        auto const* spin = anim.SpinFor(*hand, part.node);
        int spinIndex = spin ? static_cast<int>(spin - anim.spins.data()) : -1;
        for (size_t s = 0; s < part.mesh.submeshes.size(); s++) {
          if (part.mesh.submeshes[s].empty()) continue;
          int mat = s < part.materialIndices.size() ? part.materialIndices[s] : -1;
          if (mat >= static_cast<int>(hand->materials.size())) mat = -1;
          groups[{spinIndex, mat}].emplace_back(p, s);
        }
      }

      std::map<int, std::vector<json::Value>> spinChildren;  // spin index -> model modules
      std::map<int, materials::Mapping> mappings;            // per material, mapped once
      std::set<std::string> reportedTextures;               // report each texture once
      size_t k = 0;
      for (auto const& [key, members] : groups) {
        int const mat = key.mat;
        std::string matName = mat >= 0 ? hand->materials[mat].name : std::string("Default");
        if (mat >= 0 && !hand->materials[mat].shader.empty()) out.sourceShaders.insert(hand->materials[mat].shader);
        if (mat >= 0 && !mappings.count(mat)) {
          mappings[mat] = materials::Map(hand->materials[mat], report, subject + "/" + matName);
          auto const& mp = mappings[mat];
          json::Value mc = json::Value::MakeObject();
          mc.Set("hand", label);
          mc.Set("material", matName);
          mc.Set("followsSaberColor", mp.followsSaberColor);
          mc.Set("fixedColor", mp.followsSaberColor ? json::Value() : json::Value(ToHex(mp.fixedColor)));
          auto const& src = hand->materials[mat];
          mc.Set("materialColor", src.color ? json::Value(ToHex(*src.color)) : json::Value());
          out.materialColors.Push(std::move(mc));
        }
        materials::Mapping const fallback;
        materials::Mapping const& mapping = mat >= 0 ? mappings[mat] : fallback;
        animation::Spin const* spin = key.spin >= 0 ? &anim.spins[static_cast<size_t>(key.spin)] : nullptr;

        std::vector<MeshData> moved;  // keeps offset copies alive for glb::Write
        moved.reserve(members.size());
        std::vector<glb::Primitive> prims;
        std::vector<uint32_t> previewTris;
        for (auto const& [p, s] : members) {
          auto const& mesh = hand->parts[p].mesh;
          moved.push_back(spin ? Offset(mesh, spin->pivot) : mesh);
          prims.push_back({&moved.back(), s, Color{}, matName});
          out.triangles += mesh.submeshes[s].size() / 3;
          MeshData single;
          single.positions = mesh.positions;
          single.submeshes = {mesh.submeshes[s]};
          out.polygons += metrics::PolygonCount(single);
          // Preview (rest pose, saber space).
          uint32_t at = static_cast<uint32_t>(out.preview.mesh.VertexCount());
          out.preview.mesh.positions.insert(out.preview.mesh.positions.end(), mesh.positions.begin(),
                                            mesh.positions.end());
          if (!mesh.normals.empty())
            out.preview.mesh.normals.insert(out.preview.mesh.normals.end(), mesh.normals.begin(), mesh.normals.end());
          else
            out.preview.mesh.normals.resize(out.preview.mesh.positions.size(), 0.0f);
          for (uint32_t i : mesh.submeshes[s]) previewTris.push_back(at + i);
        }
        out.preview.mesh.submeshes.push_back(std::move(previewTris));
        out.preview.submeshColors.push_back(mapping.followsSaberColor ? DefaultSaberColor(label) : mapping.fixedColor);
        std::string modelId = label + "-" + std::to_string(k++) + ".glb";
        std::string glbBytes = glb::Write(prims, matName);
        std::string err;
        auto summary = glb::Inspect(glbBytes, err);
        if (!summary) {
          report.Error("model.glb", subject, "Generated model failed validation: " + err);
          out.lostContent = true;
          continue;
        }
        out.vertices += summary->vertices;
        out.draws += prims.size();
        pkg.geometry.push_back({"geometry/" + modelId, std::move(glbBytes)});

        // Textures for every mapped slot.
        reesabers::MaterialTextures tex;
        auto add = [&](std::optional<TextureSlot> const& slot, std::string& id, char const* what) {
          if (!slot) return;
          bool first = reportedTextures.insert(std::string(what) + "|" + slot->name).second;
          if (slot->png.empty()) {
            if (first)
              report.Property("model", std::string(what) + " " + slot->name, PropertyStatus::Unsupported,
                              "could not be read from the bundle");
            return;
          }
          id = reesabers::AddTexture(pkg, slot->name, slot->png);
          if (first)
            report.Property("model", std::string(what) + " " + slot->name, PropertyStatus::Converted,
                            "embedded as " + id + (slot->downscaled ? " (downscaled to 1024 px)" : ""));
        };
        add(mapping.main, tex.main, "texture");
        add(mapping.normal, tex.normal, "normal map");
        add(mapping.glow, tex.glow, "glow map");
        add(mapping.metallicMap, tex.metallic, "metallic map");

        json::Value module = reesabers::CustomModelModule(matName, modelId);
        reesabers::ApplyMaterial(module, mapping, tex);
        // Animation on these parts: first matching loop driver / UV scroll.
        for (auto const& loop : anim.loops) {
          bool applies = false;
          for (auto const& [p, s] : members) applies |= hand->IsUnder(hand->parts[p].node, loop.node);
          if (applies) {
            reesabers::ApplyLoopDriver(module, loop);
            break;
          }
        }
        for (auto const& scroll : anim.scrolls) {
          bool applies = false;
          for (auto const& [p, s] : members) applies |= hand->parts[p].node == scroll.node;
          if (applies) {
            reesabers::ApplyUvScroll(module, scroll.u, scroll.v);
            break;
          }
        }
        out.materials++;
        out.outputMaterials.insert(std::string("model-") + materials::ToString(mapping.category));
        std::vector<json::Value> made;
        if (mapping.outlineColor) {  // drawn first, behind the model
          float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
          for (auto const& mesh : moved)
            for (size_t i = 0; i + 2 < mesh.positions.size(); i += 3)
              for (int a = 0; a < 3; a++) {
                lo[a] = std::min(lo[a], mesh.positions[i + a]);
                hi[a] = std::max(hi[a], mesh.positions[i + a]);
              }
          float size = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], 0.0f});
          made.push_back(reesabers::OutlineModule(matName + " (outline)", modelId, *mapping.outlineColor,
                                                  mapping.outlineWidth, size));
        }
        made.push_back(std::move(module));
        for (auto& m : made) {
          if (spin) spinChildren[key.spin].push_back(std::move(m));
          else reesabers::AddModule(pkg, std::move(m));
        }
        modules++;
      }
      for (auto& [spinIndex, children] : spinChildren) {
        auto const& spin = anim.spins[static_cast<size_t>(spinIndex)];
        std::string node = spin.node >= 0 && spin.node < static_cast<int>(hand->nodes.size())
                               ? hand->nodes[spin.node].path
                               : std::string("spin");
        reesabers::AddModule(pkg, reesabers::GroupModule("Spin: " + node, spin.pivot, spin.degreesPerSec,
                                                         std::move(children)));
      }
      if (!groups.empty()) {
        report.Property("model", "geometry", PropertyStatus::Converted,
                        std::to_string(out.triangles) + " triangles in " + std::to_string(groups.size()) +
                            " model module(s)");
      } else if (hand->parts.empty()) {
        report.Error("model.no_geometry", subject,
                     "The saber prefab has no mesh VTR could read; see the skipped renderers for why");
        out.lostContent = true;
      }
    }
  }

  if (options.convertTrails && trail != nullptr) {
    auto converted = reesabers::ConvertTrail(*trail, report, trail->assignment.asset, &pkg, options.trailTextures);
    auto const* mat = converted.module.Find("Config")->Find("MaterialSettings");
    int blend = static_cast<int>(mat->Find("generalSettings")->GetNumber("blendingMode").value_or(0));
    out.outputMaterials.insert("trail-blend" + std::to_string(blend));
    if (trail->materialFound && trail->material && !trail->material->shader.empty())
      out.sourceShaders.insert(trail->material->shader);
    reesabers::AddModule(pkg, std::move(converted.module));
    out.trails++;
    out.draws++;
    modules++;
  } else if (!options.convertTrails && trail != nullptr) {
    report.Property("trail", trail->assignment.asset, PropertyStatus::Skipped, "trail conversion is disabled");
  }

  if (modules > 0) {
    OrientSaber(pkg, options.modelRotation, report);
    pkg.Finish();
    out.package = std::move(pkg);
  }
  return out;
}

}  // namespace

ConversionResult Convert(index::MapEntry const& map, SaberSource const& source, ConvertOptions const& options) {
  ConversionResult result;
  result.report.Append(source.extraction);
  std::string const song = map.songName.empty() ? map.folderName : map.songName;

  bool const hasLeft = source.left.has_value() || source.leftTrail.has_value();
  bool const hasRight = source.right.has_value() || source.rightTrail.has_value();
  if (!hasLeft && !hasRight) {
    result.report.Error("convert.nothing", map.folderName, "The map assigns no saber model or trail VTR can convert");
    result.status = ConversionStatus::Failed;
    return result;
  }

  bool const shared = hasLeft && hasRight && source.left.has_value() == source.right.has_value() &&
                      (!source.left || source.left->assetPath == source.right->assetPath) &&
                      SameTrail(source.leftTrail, source.rightTrail);

  std::string const description = "Converted by VTR " + options.vtrVersion + " from the Vivify map '" + song +
                                  "' (" + map.folderName + "). Source map files were not modified.";
  std::vector<HandOutput> hands;
  if (shared) {
    hands.push_back(BuildHand("saber", "VTR - " + song, "VTR " + song, description,
                              source.right ? &*source.right : nullptr, source.rightTrail ? &*source.rightTrail : nullptr,
                              options, result.report));
  } else {
    if (hasLeft && hasRight)
      result.report.Warn("convert.two_presets", map.folderName,
                         "Left and right sabers differ. ReeSabers applies one preset to both hands, so VTR made a "
                         "Left and a Right preset; pick the one you want in ReeSabers.");
    if (hasLeft)
      hands.push_back(BuildHand("left", "VTR - " + song + " (Left)", "VTR " + song + " L", description,
                                source.left ? &*source.left : nullptr, source.leftTrail ? &*source.leftTrail : nullptr,
                                options, result.report));
    if (hasRight)
      hands.push_back(BuildHand("right", "VTR - " + song + " (Right)", "VTR " + song + " R", description,
                                source.right ? &*source.right : nullptr,
                                source.rightTrail ? &*source.rightTrail : nullptr, options, result.report));
  }

  size_t tris = 0, polys = 0, verts = 0, draws = 0, trails = 0, mats = 0, texs = 0, animTracks = 0, animConverted = 0;
  json::Value materialColors = json::Value::MakeArray();
  std::set<std::string> sourceShaders, outputMaterials;
  bool lost = false;
  for (auto& h : hands) {
    lost |= h.lostContent;
    if (!h.package) continue;
    auto validation = reesabers::Validate(h.package->bytes);
    if (!validation.ok) {
      result.report.Error("package.invalid", h.package->fileName,
                          "Generated preset failed validation and was discarded: " + validation.error);
      lost = true;
      continue;
    }
    mats += h.materials;
    texs += h.package->textures.size();
    animTracks += h.animationTracks;
    animConverted += h.animationsConverted;
    for (auto const& c : h.materialColors.AsArray()) materialColors.Push(c);
    tris += h.triangles;
    polys += h.polygons;
    verts += h.vertices;
    draws += h.draws;
    trails += h.trails;
    sourceShaders.insert(h.sourceShaders.begin(), h.sourceShaders.end());
    outputMaterials.insert(h.outputMaterials.begin(), h.outputMaterials.end());
    result.validations.push_back(validation);
    if (!h.preview.mesh.positions.empty()) result.preview.push_back(std::move(h.preview));
    result.packages.push_back(std::move(*h.package));
  }

  if (result.packages.empty()) {
    result.status = ConversionStatus::Failed;
    if (!result.report.HasErrors())
      result.report.Error("convert.empty", map.folderName, "Nothing could be converted for this map");
  } else {
    result.status = lost ? ConversionStatus::PartialSuccess : ConversionStatus::Success;
    // Rendered on both hands, so the per-frame cost doubles when one preset is used for both.
    size_t const handFactor = hands.size() == 1 ? 2 : 1;
    if (tris > 0) {
      result.metrics.triangles = tris;
      result.metrics.polygons = polys;
      result.metrics.vertices = verts;
    }
    result.metrics.convertedShaderCount = outputMaterials.size();
    result.metrics.sourceShaderCount = sourceShaders.size();
    result.metrics.fps = metrics::EstimateFps({tris * handFactor, draws * handFactor, trails * handFactor});
    result.metrics.materials = mats;
    result.metrics.textures = texs;
    result.metrics.animationTracks = animTracks;
    result.metrics.animationsConverted = animConverted;
  }

  // Colours (0.1.0): what the map and its materials ask for, kept for the
  // Color/Original export modes of VTR 0.4.0.
  json::Value colors = json::Value::MakeObject();
  json::Value schemes = json::Value::MakeArray();
  for (auto const& c : map.colorSchemes) {
    json::Value co = json::Value::MakeObject();
    co.Set("difficulty", c.difficulty);
    co.Set("difficultyFile", c.difficultyFile);
    co.Set("left", c.left ? json::Value(ToHex(*c.left)) : json::Value());
    co.Set("right", c.right ? json::Value(ToHex(*c.right)) : json::Value());
    co.Set("source", c.source);
    schemes.Push(std::move(co));
  }
  colors.Set("mapColorSchemes", std::move(schemes));
  colors.Set("materials", std::move(materialColors));
  colors.Set("trail", "follows the saber colour");
  result.colors = colors;
  if (!map.colorSchemes.empty())
    result.report.Property("color", "map colour schemes", PropertyStatus::Converted,
                           std::to_string(map.colorSchemes.size()) +
                               " difficulty colour scheme(s) recorded for export; in play, ReeSabers uses the game's "
                               "active saber colours");

  // Provenance: which local source was used, and what was produced.
  json::Value prov = json::Value::MakeObject();
  prov.Set("format", "vtr-provenance/1");
  prov.Set("vtrVersion", options.vtrVersion);
  prov.Set("map", map.folderName);
  json::Value sources = json::Value::MakeArray();
  json::Value installed = json::Value::MakeObject();
  installed.Set("kind", "installed-vivify-bundle");
  installed.Set("origin", source.bundleOrigin);
  installed.Set("file", source.bundleFile);
  installed.Set("sha256", source.bundleSha256);
  installed.Set("status", "selected");
  sources.Push(std::move(installed));
  json::Value bs = json::Value::MakeObject();
  bs.Set("kind", "beatsaver");
  bs.Set("status", "not-used");
  bs.Set("detail", "The BeatSaver and linked-GitHub sources are not implemented in VTR 0.0.x; see docs/ASSESSMENT.md");
  sources.Push(std::move(bs));
  prov.Set("sources", std::move(sources));
  json::Value outputs = json::Value::MakeArray();
  for (auto const& p : result.packages) {
    json::Value o = json::Value::MakeObject();
    o.Set("file", p.fileName);
    o.Set("presetName", p.presetName);
    o.Set("sha256", hash::Sha256Hex(p.bytes));
    outputs.Push(std::move(o));
  }
  prov.Set("outputs", std::move(outputs));
  prov.Set("colors", result.colors);
  result.provenance = std::move(prov);
  return result;
}

namespace {
// Note parts follow the note's colour (ReeSabers colour source 2), where a
// saber part follows the saber's (1): Vivify-Quest tints note prefabs' _Color
// with the note colour.
void UseNoteColour(json::Value& module) {
  if (auto* cfg = module.FindMut("Config"))
    if (auto* co = cfg->FindMut("ColorOverride"))
      if (co->GetNumber("colorSource").value_or(0) == 1) {
        // On a note an unforced source is not applied (layers came out white
        // in game), so force it: multiply the white base by the note colour.
        co->Set("colorSource", 2);
        co->Set("type", 0);
        co->Set("hue", 0.0);
        co->Set("saturation", 1.0);
        co->Set("value", 1.0);
        cfg->Set("ForceColorOverride", true);
      }
  if (auto* kids = module.FindMut("Children"))
    for (auto& k : kids->MutArray()) UseNoteColour(k);
}
}  // namespace

ConversionResult ConvertNotes(index::MapEntry const& map, NotesSource const& source, ConvertOptions const& options) {
  ConversionResult result;
  result.report.Append(source.extraction);
  if (source.parts.empty()) {
    result.report.Error("notes.nothing", map.folderName, "The map assigns no note, chain or bomb prefab VTR can convert");
    result.status = ConversionStatus::Failed;
    return result;
  }
  std::string const song = map.songName.empty() ? map.folderName : map.songName;
  std::string const description = "Notes converted by VTR " + options.vtrVersion + " from the Vivify map '" + song +
                                  "' (" + map.folderName + "). Source map files were not modified.";
  auto notes = reesabers::NewPackage("VTR - " + song + " (Notes)", "VTR " + song + " Notes", description,
                                     reesabers::kRootNotes);
  auto bomb = reesabers::NewPackage("VTR - " + song + " (Bomb)", "VTR " + song + " Bomb", description,
                                    reesabers::kRootBomb);
  bool usedNotes = false, usedBomb = false, lost = false;
  size_t tris = 0, verts = 0;
  bool const haveDot = source.Part(index::NoteKind::Dot) != nullptr;
  struct Target {
    index::NoteKind kind;
    std::vector<int> roots;
    char const* label;
    char const* parts;
  };
  std::vector<Target> const targets = {
      // Without its own dot prefab, Vivify shows the arrow prefab on dot notes too.
      {index::NoteKind::Arrow,
       haveDot ? std::vector<int>{reesabers::kRootNoteArrow}
               : std::vector<int>{reesabers::kRootNoteArrow, reesabers::kRootNoteDot},
       "arrow", haveDot ? "Arrow" : "Arrow and Dot"},
      {index::NoteKind::Dot, {reesabers::kRootNoteDot}, "dot", "Dot"},
      {index::NoteKind::ChainHead, {reesabers::kRootChainHead}, "chainhead", "Chain head"},
      {index::NoteKind::ChainLink, {reesabers::kRootChainLink, reesabers::kRootChainTail}, "chainlink",
       "Chain link and Chain tail"},
      {index::NoteKind::Bomb, {reesabers::kRootBomb}, "bomb", "Bomb"},
  };
  ConvertOptions partOptions = options;
  partOptions.convertTrails = false;
  for (auto const& t : targets) {
    auto const* part = source.Part(t.kind);
    if (part == nullptr) continue;
    auto out = BuildHand(t.label, t.label, t.label, description, &part->prefab, nullptr, partOptions, result.report);
    lost |= out.lostContent;
    if (!out.package) continue;
    auto& dst = t.kind == index::NoteKind::Bomb ? bomb : notes;
    auto const& mods = out.package->preset.Find("Roots")->AsArray().front().Find("Modules")->AsArray();
    for (int root : t.roots)
      for (auto const& m : mods) {
        json::Value copy = m;
        UseNoteColour(copy);
        reesabers::AddModule(dst, root, std::move(copy));
      }
    auto merge = [](std::vector<zip::Entry>& into, std::vector<zip::Entry> const& from) {
      for (auto const& e : from)
        if (std::none_of(into.begin(), into.end(), [&](zip::Entry const& x) { return x.name == e.name; })) into.push_back(e);
    };
    merge(dst.geometry, out.package->geometry);
    merge(dst.textures, out.package->textures);
    (t.kind == index::NoteKind::Bomb ? usedBomb : usedNotes) = true;
    tris += out.triangles;
    verts += out.vertices;
    result.report.Property("notes", index::ToString(t.kind), PropertyStatus::Converted,
                           "'" + part->assignment.asset + "' -> ReeSabers " + t.parts + " part (" +
                               std::to_string(out.triangles) + " triangles, coloured with the note colour where "
                               "Vivify tints it)");
  }
  if (usedNotes) {
    result.report.Property("notes", "size", PropertyStatus::Approximated,
                           "kept at the map's size, in the note's own space as Vivify places it; not yet compared "
                           "with ReeSabers' note size in game");
    if (source.Part(index::NoteKind::Arrow) == nullptr && haveDot)
      result.report.Warn("notes.no_arrow", map.folderName,
                         "The map only restyles dot notes; arrow notes keep ReeSabers' default look");
  }
  for (auto* pkg : {&notes, &bomb}) {
    if (pkg == &notes ? !usedNotes : !usedBomb) continue;
    pkg->Finish();
    auto validation = reesabers::Validate(pkg->bytes);
    if (!validation.ok) {
      result.report.Error("package.invalid", pkg->fileName,
                          "Generated preset failed validation and was discarded: " + validation.error);
      lost = true;
      continue;
    }
    result.validations.push_back(validation);
    result.packages.push_back(std::move(*pkg));
  }
  if (result.packages.empty()) {
    result.status = ConversionStatus::Failed;
    if (!result.report.HasErrors())
      result.report.Error("notes.empty", map.folderName, "None of the map's note prefabs could be converted");
  } else {
    result.status = lost ? ConversionStatus::PartialSuccess : ConversionStatus::Success;
    result.metrics.triangles = tris;
    result.metrics.vertices = verts;
  }
  return result;
}

json::Value ConversionResult::ToParityJson() const {
  json::Value o = json::Value::MakeObject();
  o.Set("format", "vtr-parity/1");
  o.Set("status", ToString(status));
  json::Value pkgs = json::Value::MakeArray();
  for (size_t i = 0; i < packages.size(); i++) {
    auto const& p = packages[i];
    json::Value po = json::Value::MakeObject();
    po.Set("file", p.fileName);
    po.Set("presetSha256", hash::Sha256Hex(json::Write(p.preset, true)));
    json::Value models = json::Value::MakeArray();
    for (auto const& g : p.geometry) {
      json::Value m = json::Value::MakeObject();
      m.Set("name", g.name);
      m.Set("sha256", hash::Sha256Hex(g.data));
      models.Push(std::move(m));
    }
    po.Set("geometry", std::move(models));
    json::Value textures = json::Value::MakeArray();
    for (auto const& t : p.textures) {
      json::Value m = json::Value::MakeObject();
      m.Set("name", t.name);
      m.Set("sha256", hash::Sha256Hex(t.data));
      textures.Push(std::move(m));
    }
    po.Set("textures", std::move(textures));
    if (i < validations.size()) {
      po.Set("modules", static_cast<uint64_t>(validations[i].modules));
      po.Set("trails", static_cast<uint64_t>(validations[i].trails));
      po.Set("groups", static_cast<uint64_t>(validations[i].groups));
    }
    pkgs.Push(std::move(po));
  }
  o.Set("packages", std::move(pkgs));
  o.Set("metrics", metrics.ToJson());
  o.Set("colors", colors);
  json::Value diag = json::Value::MakeArray();
  for (auto const& d : report.diagnostics) diag.Push(std::string(vtr::ToString(d.severity)) + ":" + d.code);
  o.Set("diagnostics", std::move(diag));
  json::Value props = json::Value::MakeArray();
  for (auto const& p : report.properties)
    props.Push(p.feature + ":" + p.property + ":" + vtr::ToString(p.status));
  o.Set("properties", std::move(props));
  return o;
}

}  // namespace vtr
