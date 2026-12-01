#include "vtr/Converter.hpp"

#include <map>
#include <set>

#include "vtr/Glb.hpp"
#include "vtr/Hash.hpp"
#include "vtr/Paths.hpp"

namespace vtr {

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
};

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
      // Group (part, submesh) by material: one ReeSabers model module per material.
      std::map<int, std::vector<std::pair<size_t, size_t>>> groups;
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
        for (size_t s = 0; s < part.mesh.submeshes.size(); s++) {
          if (part.mesh.submeshes[s].empty()) continue;
          int mat = s < part.materialIndices.size() ? part.materialIndices[s] : -1;
          if (mat >= static_cast<int>(hand->materials.size())) mat = -1;
          groups[mat].emplace_back(p, s);
        }
      }
      size_t k = 0;
      for (auto const& [mat, members] : groups) {
        std::string matName = mat >= 0 ? hand->materials[mat].name : std::string("Default");
        if (mat >= 0 && !hand->materials[mat].shader.empty()) out.sourceShaders.insert(hand->materials[mat].shader);
        std::vector<glb::Primitive> prims;
        uint32_t base = static_cast<uint32_t>(out.preview.mesh.VertexCount());
        std::vector<uint32_t> previewTris;
        for (auto const& [p, s] : members) {
          auto const& mesh = hand->parts[p].mesh;
          prims.push_back({&mesh, s, Color{}, matName});
          out.triangles += mesh.submeshes[s].size() / 3;
          MeshData single;
          single.positions = mesh.positions;
          single.submeshes = {mesh.submeshes[s]};
          out.polygons += metrics::PolygonCount(single);
          // Preview: append this submesh's vertices.
          uint32_t at = static_cast<uint32_t>(out.preview.mesh.VertexCount());
          out.preview.mesh.positions.insert(out.preview.mesh.positions.end(), mesh.positions.begin(),
                                            mesh.positions.end());
          if (!mesh.normals.empty())
            out.preview.mesh.normals.insert(out.preview.mesh.normals.end(), mesh.normals.begin(), mesh.normals.end());
          else
            out.preview.mesh.normals.resize(out.preview.mesh.positions.size(), 0.0f);
          for (uint32_t i : mesh.submeshes[s]) previewTris.push_back(at + i);
        }
        (void)base;
        out.preview.mesh.submeshes.push_back(std::move(previewTris));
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
        std::string textureId;
        if (mat >= 0) {
          auto const& m = hand->materials[mat];
          if (!m.mainTexturePng.empty()) {
            textureId = reesabers::AddTexture(pkg, m.mainTextureName, m.mainTexturePng);
            report.Property("model", "texture " + m.mainTextureName, PropertyStatus::Approximated,
                            "embedded as " + textureId + " (main texture only" +
                                (m.mainTextureDownscaled ? ", downscaled to 1024 px" : "") + ")");
          } else if (!m.mainTextureName.empty()) {
            report.Property("model", "texture " + m.mainTextureName, PropertyStatus::Unsupported,
                            "could not be read from the bundle");
          }
        }
        reesabers::AddModule(pkg, reesabers::CustomModelModule(matName, modelId, textureId));
        out.outputMaterials.insert("model-lit");
        modules++;
      }
      if (!groups.empty()) {
        report.Property("model", "geometry", PropertyStatus::Converted,
                        std::to_string(out.triangles) + " triangles in " + std::to_string(groups.size()) +
                            " model module(s)");
        report.Property("model", "materials", PropertyStatus::Approximated,
                        "ReeSabers' lit model material replaces the map's shaders; main textures are kept (full "
                        "shader conversion arrives with VTR 0.1.0)");
        report.Property("model", "colors", PropertyStatus::Skipped,
                        "material and saber colors arrive with VTR 0.1.0; ReeSabers' default model color is used");
      } else if (hand->parts.empty()) {
        report.Error("model.no_geometry", subject,
                     "The saber prefab has no mesh VTR could read; see the skipped renderers for why");
        out.lostContent = true;
      }
    }
  }

  if (options.convertTrails && trail != nullptr) {
    auto converted = reesabers::ConvertTrail(*trail, report, trail->assignment.asset, &pkg);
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

  size_t tris = 0, polys = 0, verts = 0, draws = 0, trails = 0;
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
  }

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
  result.provenance = std::move(prov);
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
    }
    pkgs.Push(std::move(po));
  }
  o.Set("packages", std::move(pkgs));
  o.Set("metrics", metrics.ToJson());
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
