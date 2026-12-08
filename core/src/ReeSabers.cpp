#include "vtr/ReeSabers.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>

#include "vtr/Glb.hpp"
#include "vtr/Hash.hpp"
#include "vtr/Paths.hpp"

namespace vtr::reesabers {

namespace {

json::Value V3(float x, float y, float z) {
  json::Value o = json::Value::MakeObject();
  o.Set("x", x);
  o.Set("y", y);
  o.Set("z", z);
  return o;
}

json::Value Rgba(float r, float g, float b, float a) {
  json::Value o = json::Value::MakeObject();
  o.Set("r", r);
  o.Set("g", g);
  o.Set("b", b);
  o.Set("a", a);
  return o;
}

json::Value Curve1(json::Value value) {
  json::Value point = json::Value::MakeObject();
  point.Set("time", 0.0);
  point.Set("value", std::move(value));
  json::Value c = json::Value::MakeObject();
  c.Set("interpolationType", 0);
  c.Set("controlPoints", json::Value(json::Array{std::move(point)}));
  return c;
}

// Curve through (time, value) points; smooth (type 3) when there are several,
// as in ReeSabers' own exports.
json::Value CurveN(std::vector<std::pair<double, json::Value>> points) {
  json::Value list = json::Value::MakeArray();
  for (auto& [t, v] : points) {
    json::Value point = json::Value::MakeObject();
    point.Set("time", t);
    point.Set("value", std::move(v));
    list.Push(std::move(point));
  }
  json::Value c = json::Value::MakeObject();
  c.Set("interpolationType", points.size() > 1 ? 3 : 0);
  c.Set("controlPoints", std::move(list));
  return c;
}

json::Value MappingBlock() {
  json::Value m = json::Value::MakeObject();
  m.Set("colorOverValue", Curve1(Rgba(1, 1, 1, 1)));
  m.Set("alphaOverValue", Curve1(1.0));
  m.Set("scaleOverValue", Curve1(1.0));
  m.Set("valueFrom", 0.0);
  m.Set("valueTo", 1.0);
  return m;
}

json::Value Layout(float x, float y, float z, float w) {
  json::Value o = json::Value::MakeObject();
  o.Set("x", x);
  o.Set("y", y);
  o.Set("z", z);
  o.Set("w", w);
  return o;
}

json::Value Vec2(float x, float y) {
  json::Value o = json::Value::MakeObject();
  o.Set("x", x);
  o.Set("y", y);
  return o;
}

json::Value AnimationLayout() {
  json::Value o = json::Value::MakeObject();
  o.Set("totalFrames", 1);
  o.Set("framesPerRow", 1);
  o.Set("framesPerColumn", 1);
  o.Set("frameDuration", 1.0);
  return o;
}

// Common tail every exported module config carries (observed in all samples).
void AddTail(json::Value& cfg, std::string const& name) {
  cfg.Set("Enabled", true);
  cfg.Set("Name", name);
  cfg.Set("LocalTransform", Transform());
  cfg.Set("ForceColorOverride", false);
  json::Value co = json::Value::MakeObject();
  co.Set("type", 0);
  co.Set("hue", 0.0);
  co.Set("saturation", 1.0);
  co.Set("value", 1.0);
  co.Set("hueShiftPerSecond", 0.0);
  co.Set("fakeGlowMultiplier", 1.0);
  co.Set("colorSource", 0);
  cfg.Set("ColorOverride", std::move(co));
}

json::Value Module(char const* id, int version, json::Value config) {
  json::Value m = json::Value::MakeObject();
  m.Set("ModuleId", id);
  m.Set("Version", version);
  m.Set("Config", std::move(config));
  m.Set("Children", json::Value::MakeArray());
  return m;
}

// Every "...TextureId" string in a module config, recursively.
void CollectTextureIds(json::Value const& v, std::vector<std::string>& out) {
  if (v.IsArray()) {
    for (auto const& x : v.AsArray()) CollectTextureIds(x, out);
  } else if (v.IsObject()) {
    for (auto const& [k, x] : v.AsObject()) {
      if (x.IsString() && k.size() >= 9 && k.compare(k.size() - 9, 9, "TextureId") == 0) {
        if (!x.AsString().empty() && x.AsString() != "None") out.push_back(x.AsString());
      } else {
        CollectTextureIds(x, out);
      }
    }
  }
}

std::string Fmt(float f) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.3g", f);
  return buf;
}

}  // namespace

json::Value Transform(index::Vec3 position, index::Vec3 rotation, index::Vec3 scale) {
  json::Value t = json::Value::MakeObject();
  t.Set("Position", V3(position.x, position.y, position.z));
  t.Set("Rotation", V3(rotation.x, rotation.y, rotation.z));
  t.Set("Scale", V3(scale.x, scale.y, scale.z));
  return t;
}

json::Value CustomModelModule(std::string const& name, std::string const& modelId, std::string const& textureId) {
  // Field set and defaults as ReeSaber Studio's 0.4 "Model" template.
  json::Value cfg = json::Value::MakeObject();
  json::Value mesh = json::Value::MakeObject();
  mesh.Set("modelId", modelId);
  mesh.Set("scale", 1.0);
  mesh.Set("inflate", 0.0);
  mesh.Set("flipNormals", false);
  mesh.Set("mirrorX", false);
  mesh.Set("mirrorY", false);
  mesh.Set("mirrorZ", false);
  cfg.Set("MeshSettings", std::move(mesh));
  AddTail(cfg, name);
  json::Value mat = json::Value::MakeObject();
  mat.Set("color", Rgba(1, 1, 1, 0));
  mat.Set("reflectionColor", Rgba(1, 1, 1, 1));
  mat.Set("envLightColor", Rgba(1, 1, 1, 1));
  mat.Set("opacity", 1.0);
  mat.Set("fresnelPower", 5.0);
  mat.Set("metallic", 0.0);
  mat.Set("roughness", 0.5);
  mat.Set("envLightIntensity", 1.0);
  mat.Set("reflectionIntensity", 1.0);
  mat.Set("normalMapIntensity", 1.0);
  mat.Set("sceneReflections", false);
  mat.Set("sceneLights", false);
  mat.Set("renderQueue", 2990);
  mat.Set("cullMode", 0);
  mat.Set("depthWrite", true);
  mat.Set("opaque", true);
  json::Value mask = json::Value::MakeObject();
  mask.Set("driversMaskResolution", 32);
  mask.Set("driversSampleMode", 0);
  mask.Set("viewingAngleMappings", MappingBlock());
  mask.Set("surfaceAngleMappings", MappingBlock());
  json::Value drivers = json::Value::MakeArray();
  for (int i = 0; i < 4; i++) {
    json::Value d = json::Value::MakeObject();
    d.Set("valueType", 0);
    d.Set("increaseResistance", 0.0);
    d.Set("decreaseResistance", 0.0);
    d.Set("mappings", MappingBlock());
    drivers.Push(std::move(d));
  }
  mask.Set("drivers", std::move(drivers));
  mat.Set("maskSettings", std::move(mask));
  cfg.Set("MaterialSettings", std::move(mat));
  json::Value tex = json::Value::MakeObject();
  for (char const* k : {"mainTextureId", "normalMapTextureId", "glowMapTextureId", "colorMapTextureId",
                        "metallicMapTextureId", "roughnessMapTextureId", "opacityTextureId", "envMapTextureId"})
    tex.Set(k, "None");
  if (!textureId.empty()) tex.Set("mainTextureId", textureId);
  tex.Set("animationLayout", AnimationLayout());
  tex.Set("tilingLayout", Layout(1, 1, 0, 0));
  tex.Set("uvScroll", Vec2(0, 0));
  tex.Set("opacityTilingLayout", Layout(1, 1, 0, 0));
  tex.Set("opacityUvScroll", Vec2(0, 0));
  tex.Set("mappingType", 0);
  cfg.Set("TexturesSettings", std::move(tex));
  return Module(kModuleCustomModel, 1, std::move(cfg));
}

std::string AddTexture(Package& pkg, std::string const& name, std::string const& png) {
  std::string digest = hash::Sha256Hex(png);
  for (auto const& t : pkg.textures)
    if (hash::Sha256Hex(t.data) == digest) return t.name.substr(std::string("textures/").size());
  std::string id = paths::Slug(name, 40, "texture") + "-" + digest.substr(0, 8) + ".png";
  pkg.textures.push_back({"textures/" + id, png});
  return id;
}

TrailConversion ConvertTrail(TrailSource const& trail, Report& report, std::string const& subject, Package* pkg,
                             bool useTexture) {
  auto const& a = trail.assignment;
  char const* feature = "trail";

  // Beat Saber's own SaberTrail defaults, which Vivify keeps when a field is absent.
  constexpr float kDefaultDuration = 0.4f;
  constexpr int kDefaultGranularity = 60;

  float length = kDefaultDuration;
  if (a.duration && std::isfinite(*a.duration) && *a.duration > 0) {
    length = std::clamp(*a.duration, 0.01f, 5.0f);
    report.Property(feature, "trailDuration", PropertyStatus::Approximated,
                    Fmt(*a.duration) + " s -> TrailLength " + Fmt(length) +
                        " (assumes ReeSabers' TrailLength is the same time span; not yet verified in-game)");
  } else {
    report.Property(feature, "trailDuration", PropertyStatus::Approximated,
                    "not set by the map; used Beat Saber's default " + Fmt(kDefaultDuration) + " s");
  }

  int vertical = kDefaultGranularity;
  if (a.granularity && *a.granularity > 0) {
    vertical = std::clamp(*a.granularity, 2, 200);
    report.Property(feature, "trailGranularity", PropertyStatus::Approximated,
                    std::to_string(*a.granularity) + " -> VerticalResolution " + std::to_string(vertical) +
                        " (both set trail segment count)");
  } else {
    report.Property(feature, "trailGranularity", PropertyStatus::Approximated,
                    "not set; VerticalResolution " + std::to_string(vertical) + " (Beat Saber default)");
  }

  if (a.samplingFrequency)
    report.Property(feature, "trailSamplingFrequency", PropertyStatus::Skipped,
                    std::to_string(*a.samplingFrequency) + " Hz: ReeSabers has no verified equivalent");

  // Trail span along the blade. Vivify gives points in saber space (metres,
  // +Z along the blade); ReeSabers' offset/width are fractions of its blade,
  // whose default runs z = 0..1. VTR treats 1 m as one blade length.
  int trailType = 1;  // full blade
  float offset = 1.0f, width = 1.0f;
  index::Vec3 pos{};
  if (a.topPos && a.bottomPos) {
    float top = a.topPos->z, bottom = a.bottomPos->z;
    if (top < bottom) std::swap(top, bottom);
    offset = std::clamp(top, -1.0f, 3.0f);
    width = std::clamp(top - bottom, 0.001f, 3.0f);
    pos.x = (a.topPos->x + a.bottomPos->x) * 0.5f;
    pos.y = (a.topPos->y + a.bottomPos->y) * 0.5f;
    report.Property(feature, "trailTopPos/trailBottomPos", PropertyStatus::Approximated,
                    "z " + Fmt(bottom) + ".." + Fmt(top) + " m -> offset " + Fmt(offset) + ", width " + Fmt(width) +
                        " (1 m = one ReeSabers blade length)");
    if (std::fabs(pos.x) > 1e-4f || std::fabs(pos.y) > 1e-4f)
      report.Property(feature, "trail x/y offset", PropertyStatus::Approximated,
                      "moved with LocalTransform.Position (" + Fmt(pos.x) + ", " + Fmt(pos.y) + ")");
  } else {
    report.Property(feature, "trailTopPos/trailBottomPos", PropertyStatus::Approximated,
                    "not set by the map; trail covers the full blade");
  }

  std::string textureId, opacityId;
  std::optional<Color> fixedColor;  // nullopt: the game's saber colour
  int blending = 0;  // additive glow, like Beat Saber's own trail
  float scrollU = 0, scrollV = 0;
  float tiling[4] = {1, 1, 0, 0};
  if (trail.materialFound && trail.material) {
    auto const& tm = *trail.material;
    blending = materials::TrailBlending(tm);
    bool fromBlend = tm.Float("_SrcBlend") && tm.Float("_DstBlend");
    report.Property(feature, "trail shader", PropertyStatus::Approximated,
                    "'" + tm.shader + "' -> ReeSabers trail material, blending " +
                        (blending == 0 ? "additive" : blending == 1 ? "normal" : "multiply") +
                        (fromBlend ? " (from _SrcBlend/_DstBlend)" : " (from the shader name)") +
                        "; custom trail shader math is not reproduced");
    // Texture: _MainTex slot (0.1.0 sources) or the legacy main-texture fields.
    TextureSlot main{"_MainTex", tm.mainTextureName, tm.mainTexturePng, tm.mainTextureDownscaled, 1, 1, 0, 0, "", ""};
    if (auto const* slot = tm.Texture("_MainTex"); slot != nullptr && !slot->name.empty()) {
      main = *slot;
    } else {
      for (auto const& t : tm.textures)  // the slot the main texture came from (custom property names)
        if (!t.name.empty() && t.name == tm.mainTextureName) main = t;
    }
    if (!main.name.empty() && !useTexture) {
      report.Property(feature, "trail texture", PropertyStatus::Skipped,
                      "'" + main.name + "' left out: trail textures are turned off in Config");
    } else if (!main.name.empty() && main.png.empty() && !main.note.empty()) {
      report.Property(feature, "trail texture", PropertyStatus::Skipped, "'" + main.name + "' left out: " + main.note);
    } else if (!main.name.empty()) {
      if (pkg != nullptr && !main.png.empty()) {
        textureId = AddTexture(*pkg, main.name, main.png);
        if (!main.opacityPng.empty()) opacityId = AddTexture(*pkg, main.name + " opacity", main.opacityPng);
        tiling[0] = main.scaleX;
        tiling[1] = main.scaleY;
        tiling[2] = main.offsetX;
        tiling[3] = main.offsetY;
        report.Property(feature, "trail texture", PropertyStatus::Approximated,
                        "'" + main.name + "' embedded as " + textureId +
                            (main.downscaled ? " (downscaled to 1024 px)" : "") +
                            (main.note.empty() ? "" : "; " + main.note));
      } else {
        report.Property(feature, "trail texture", PropertyStatus::Unsupported,
                        "'" + main.name + "' could not be read from the bundle");
      }
    }
    Report scratch;
    auto mapping = materials::Map(tm, scratch, "trail");
    scrollU = mapping.uvScroll[0];
    scrollV = mapping.uvScroll[1];
    if (scrollU != 0 || scrollV != 0)
      report.Property(feature, "trail uv scroll", PropertyStatus::Approximated,
                      Fmt(scrollU) + ", " + Fmt(scrollV) + " per second from shader properties");
    // Colour. Vivify-Quest writes the saber colour to _Color and Beat Saber
    // puts it in the trail mesh's vertex colours; a shader that reads
    // neither draws its own colour, which ReeSabers can only force.
    if (tm.colors.count("_Color") > 0) {
      report.Property(feature, "trail color", PropertyStatus::Converted,
                      "follows the game's saber colour (Vivify sets the trail material's _Color)");
    } else if (!tm.usesVertexColor.has_value()) {
      report.Property(feature, "trail color", PropertyStatus::Approximated,
                      "follows the game's saber colour (the trail shader could not be inspected)");
    } else if (*tm.usesVertexColor) {
      report.Property(feature, "trail color", PropertyStatus::Converted,
                      "follows the game's saber colour (the trail shader uses the trail's vertex colour)");
    } else {
      std::string from;
      Color c{1, 1, 1, 1};
      auto score = [](std::string const& n) {
        std::string l;
        for (char ch : n) l.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
        if (l.find("emission") != std::string::npos || l.find("glow") != std::string::npos ||
            l.find("outline") != std::string::npos || l.find("fog") != std::string::npos)
          return 0;
        if (l.find("trail") != std::string::npos) return 4;
        if (l.find("tint") != std::string::npos || l.find("main") != std::string::npos ||
            l.find("base") != std::string::npos)
          return 3;
        return 1;
      };
      int best = 0;
      for (auto const& [name, col] : tm.colors)
        if (score(name) > best) {
          best = score(name);
          from = name;
          c = col;
        }
      fixedColor = c;
      report.Property(feature, "trail color", PropertyStatus::Approximated,
                      from.empty() ? "the trail shader ignores the saber colour and has no colour property: white"
                                   : "the trail shader ignores the saber colour: its own " + from + " (" +
                                         Fmt(c.r) + ", " + Fmt(c.g) + ", " + Fmt(c.b) + ") is forced");
    }
  } else {
    report.Warn("trail.material_missing", subject,
                "trail material '" + a.asset + "' was not found in the bundle; a default trail was used");
    report.Property(feature, "trail material", PropertyStatus::Approximated,
                    "'" + a.asset + "' not found; default additive trail");
  }

  json::Value cfg = json::Value::MakeObject();
  json::Value mesh = json::Value::MakeObject();
  mesh.Set("TrailLength", length);
  mesh.Set("HorizontalResolution", 4);
  mesh.Set("VerticalResolution", vertical);
  cfg.Set("MeshSettings", std::move(mesh));
  json::Value mat = json::Value::MakeObject();
  mat.Set("trailType", trailType);
  mat.Set("materialType", 0);
  mat.Set("mappingType", 0);
  mat.Set("offset", offset);
  mat.Set("width", width);
  mat.Set("distortionMultiplier", 1.0);
  json::Value general = json::Value::MakeObject();
  general.Set("customTextureId", textureId);
  general.Set("opacityTextureId", opacityId);
  general.Set("animationLayout", AnimationLayout());
  general.Set("tilingLayout", Layout(tiling[0], tiling[1], tiling[2], tiling[3]));
  general.Set("uvScroll", Vec2(scrollU, scrollV));
  general.Set("blendingMode", blending);
  general.Set("alwaysOnTop", false);
  general.Set("renderQueue", 2999);
  mat.Set("generalSettings", std::move(general));
  json::Value mask = json::Value::MakeObject();
  mask.Set("mainMaskResolution", 24);  // as ReeSabers' own exports
  mask.Set("driversMaskResolution", 16);
  // Mask curves. In ReeSabers' exports the colour curves' alpha is glow and
  // is 0 on trails (1 blooms the whole trail into a white sheet); opacity is
  // alphaOverValue. A textured trail takes its shape from the texture; a
  // plain one fades along its length like Beat Saber's.
  json::Value lengthMap = MappingBlock(), widthMap = MappingBlock();
  if (textureId.empty()) {
    lengthMap.Set("colorOverValue", CurveN({{0.0, Rgba(1, 1, 1, 0)}, {1.0, Rgba(0.2f, 0.2f, 0.2f, 0)}}));
    lengthMap.Set("alphaOverValue", CurveN({{0.0, json::Value(1.0)}, {1.0, json::Value(0.0)}}));
  } else {
    lengthMap.Set("colorOverValue", Curve1(Rgba(1, 1, 1, 0)));
  }
  widthMap.Set("colorOverValue", Curve1(Rgba(1, 1, 1, 0)));
  mask.Set("lengthMappings", std::move(lengthMap));
  mask.Set("widthMappings", std::move(widthMap));
  mask.Set("driversSampleMode", 0);
  mask.Set("viewingAngleMappings", MappingBlock());
  mask.Set("surfaceAngleMappings", MappingBlock());
  // Four unused driver slots, as in every real ReeSabers trail export.
  json::Value drivers = json::Value::MakeArray();
  for (int i = 0; i < 4; i++) {
    json::Value d = json::Value::MakeObject();
    d.Set("valueType", 0);
    d.Set("increaseResistance", 0.0);
    d.Set("decreaseResistance", 0.0);
    d.Set("mappings", MappingBlock());
    drivers.Push(std::move(d));
  }
  mask.Set("drivers", std::move(drivers));
  mat.Set("maskSettings", std::move(mask));
  cfg.Set("MaterialSettings", std::move(mat));
  AddTail(cfg, "Trail (Vivify)");
  cfg.Set("LocalTransform", Transform(pos));
  if (fixedColor) {
    // Replace the colour with the trail's own (hue/saturation/value 0..1).
    float r = std::clamp(fixedColor->r, 0.0f, 1.0f), g = std::clamp(fixedColor->g, 0.0f, 1.0f),
          b = std::clamp(fixedColor->b, 0.0f, 1.0f);
    float mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn, h = 0;
    if (d > 1e-6f) {
      if (mx == r) h = std::fmod((g - b) / d + 6.0f, 6.0f);
      else if (mx == g) h = (b - r) / d + 2.0f;
      else h = (r - g) / d + 4.0f;
      h /= 6.0f;
    }
    cfg.Set("ForceColorOverride", true);
    auto* co = cfg.FindMut("ColorOverride");
    co->Set("type", 3);  // Replace
    co->Set("hue", h);
    co->Set("saturation", mx > 1e-6f ? d / mx : 0.0f);
    co->Set("value", mx);
    co->Set("colorSource", 0);  // this override
  }
  return {Module(kModuleSimpleTrail, 1, std::move(cfg))};
}

json::Value OutlineModule(std::string const& name, std::string const& modelId, Color color, float widthMetres,
                          float modelSize) {
  json::Value m = CustomModelModule(name, modelId);
  auto* cfg = m.FindMut("Config");
  float const cap = std::max(0.5f, modelSize * 1000.0f * 0.02f);
  cfg->FindMut("MeshSettings")->Set("inflate", std::clamp(widthMetres * 1000.0f, 0.5f, cap));
  auto* mat = cfg->FindMut("MaterialSettings");
  mat->Set("color", Rgba(color.r, color.g, color.b, 0));
  mat->Set("cullMode", 1);
  mat->Set("depthWrite", false);
  mat->Set("renderQueue", 2989);
  // Keep the outline's own colour: multiply by white.
  cfg->Set("ForceColorOverride", true);
  auto* co = cfg->FindMut("ColorOverride");
  co->Set("type", 0);
  co->Set("hue", 0.0);
  co->Set("saturation", 0.0);
  co->Set("value", 1.0);
  co->Set("colorSource", 0);
  return m;
}

json::Value GroupModule(std::string const& name, index::Vec3 pivot, index::Vec3 degreesPerSec,
                        std::vector<json::Value> children) {
  json::Value cfg = json::Value::MakeObject();
  AddTail(cfg, name);
  cfg.Set("LocalTransform", Transform(pivot));
  if (degreesPerSec.x != 0 || degreesPerSec.y != 0 || degreesPerSec.z != 0)
    cfg.Set("RotationSpeed", V3(degreesPerSec.x, degreesPerSec.y, degreesPerSec.z));
  json::Value m = Module(kModuleGroup, 1, std::move(cfg));
  m.Set("Children", json::Value(json::Array(std::make_move_iterator(children.begin()),
                                            std::make_move_iterator(children.end()))));
  return m;
}

void ApplyMaterial(json::Value& module, materials::Mapping const& map, MaterialTextures const& tex) {
  auto* cfg = module.FindMut("Config");
  auto* mat = cfg->FindMut("MaterialSettings");
  Color base = map.followsSaberColor ? Color{1, 1, 1, 0} : Color{map.fixedColor.r, map.fixedColor.g, map.fixedColor.b, 0};
  mat->Set("color", Rgba(base.r, base.g, base.b, base.a));
  mat->Set("opacity", map.opacity);
  mat->Set("metallic", map.metallic);
  mat->Set("roughness", map.roughness);
  mat->Set("renderQueue", map.renderQueue);
  mat->Set("cullMode", map.cullMode);
  mat->Set("depthWrite", map.depthWrite);
  mat->Set("opaque", map.opaque);
  auto* ts = cfg->FindMut("TexturesSettings");
  auto slot = [&](char const* key, std::string const& id) { ts->Set(key, id.empty() ? std::string("None") : id); };
  slot("mainTextureId", tex.main);
  slot("normalMapTextureId", tex.normal);
  slot("glowMapTextureId", tex.glow);
  slot("metallicMapTextureId", tex.metallic);
  ts->Set("tilingLayout", Layout(map.tiling[0], map.tiling[1], map.tiling[2], map.tiling[3]));
  ts->Set("uvScroll", Vec2(map.uvScroll[0], map.uvScroll[1]));
  // Colour: follow the game's saber colour (as Vivify-Quest tints _Color), or
  // force the material's own colour: Multiply by white keeps base colour.
  auto* co = cfg->FindMut("ColorOverride");
  if (map.followsSaberColor) {
    // Exactly what ReeSabers' own exported presets carry on every layer that
    // takes the game colour: no forced override, source 0. (Community tools
    // disagree on what the source numbers mean; in game, VTR's earlier
    // source 1/2 settings left note layers white.)
    cfg->Set("ForceColorOverride", false);
    co->Set("type", 0);
    co->Set("hue", 0.0);
    co->Set("saturation", 1.0);
    co->Set("value", 1.0);
    co->Set("colorSource", 0);
  } else {
    cfg->Set("ForceColorOverride", true);
    co->Set("type", 0);  // Multiply
    co->Set("hue", 0.0);
    co->Set("saturation", 0.0);
    co->Set("value", 1.0);
    co->Set("colorSource", 0);  // this override
  }
}

void ApplyUvScroll(json::Value& module, float u, float v) {
  module.FindMut("Config")->FindMut("TexturesSettings")->Set("uvScroll", Vec2(u, v));
}

void ApplyLoopDriver(json::Value& module, animation::Loop const& loop) {
  auto* drivers = module.FindMut("Config")->FindMut("MaterialSettings")->FindMut("maskSettings")->FindMut("drivers");
  if (drivers == nullptr || !drivers->IsArray() || drivers->AsArray().empty()) return;
  json::Value d = json::Value::MakeObject();
  d.Set("valueType", 9);  // Time loop
  d.Set("increaseResistance", 0.0);
  d.Set("decreaseResistance", 0.0);
  json::Value maps = MappingBlock();
  auto curve = [&](auto value) {
    json::Value points = json::Value::MakeArray();
    for (auto const& p : loop.curve) {
      json::Value pt = json::Value::MakeObject();
      pt.Set("time", p.time * loop.period);
      pt.Set("value", value(p));
      points.Push(std::move(pt));
    }
    json::Value c = json::Value::MakeObject();
    c.Set("interpolationType", 1);
    c.Set("controlPoints", std::move(points));
    return c;
  };
  if (loop.kind == animation::Loop::Kind::Scale) {
    maps.Set("scaleOverValue", curve([](animation::CurvePoint const& p) { return json::Value(p.value[0]); }));
  } else {
    maps.Set("colorOverValue", curve([](animation::CurvePoint const& p) {
               return Rgba(p.value[0], p.value[1], p.value[2], 1.0f);
             }));
    maps.Set("alphaOverValue", curve([](animation::CurvePoint const& p) { return json::Value(p.value[3]); }));
  }
  maps.Set("valueFrom", 0.0);
  maps.Set("valueTo", loop.period);
  d.Set("mappings", std::move(maps));
  drivers->MutArray()[0] = std::move(d);
}

Package NewPackage(std::string const& presetName, std::string const& fileStem, std::string const& description,
                   int rootType) {
  Package p;
  p.presetName = presetName;
  p.fileName = paths::Slug(fileStem, 64, "vtr-saber") + kPackageExtension;
  json::Value preset = json::Value::MakeObject();
  preset.Set("ModVersion", kPresetModVersion);
  preset.Set("Version", 2);
  json::Value root = json::Value::MakeObject();
  root.Set("Type", rootType);
  root.Set("Description", description);
  preset.Set("RootSettings", std::move(root));
  preset.Set("LocalTransform", Transform());
  json::Value saberRoot = json::Value::MakeObject();
  saberRoot.Set("Type", rootType);
  saberRoot.Set("Modules", json::Value::MakeArray());
  preset.Set("Roots", json::Value(json::Array{std::move(saberRoot)}));
  p.preset = std::move(preset);
  return p;
}

void AddModule(Package& pkg, json::Value module) {
  auto* roots = pkg.preset.FindMut("Roots");
  auto& root = roots->MutArray().front();
  root.FindMut("Modules")->Push(std::move(module));
}

void AddModule(Package& pkg, int rootType, json::Value module) {
  auto* roots = pkg.preset.FindMut("Roots");
  for (auto& root : roots->MutArray())
    if (static_cast<int>(root.GetNumber("Type").value_or(-1)) == rootType) {
      root.FindMut("Modules")->Push(std::move(module));
      return;
    }
  json::Value root = json::Value::MakeObject();
  root.Set("Type", rootType);
  root.Set("Modules", json::Value(json::Array{std::move(module)}));
  roots->Push(std::move(root));
}

void Package::Finish() {
  std::vector<zip::Entry> entries;
  entries.push_back({"preset.json", json::Write(preset, true)});
  for (auto const& g : geometry) entries.push_back(g);
  for (auto const& t : textures) entries.push_back(t);
  bytes = zip::WriteStored(entries);
}

ValidationResult Validate(std::string const& packageBytes) {
  ValidationResult r;
  std::string error;
  auto files = zip::ReadStored(packageBytes, error);
  if (!files) {
    r.error = "package archive: " + error;
    return r;
  }
  auto it = files->find("preset.json");
  if (it == files->end()) {
    r.error = "package has no preset.json";
    return r;
  }
  auto parsed = json::Parse(it->second);
  if (!parsed.value) {
    r.error = "preset.json: " + parsed.error;
    return r;
  }
  auto const& preset = *parsed.value;
  if (preset.GetNumber("Version").value_or(0) != 2) {
    r.error = "preset.json Version must be 2 for the 0.4 package layout";
    return r;
  }
  auto const* rootSettings = preset.Find("RootSettings");
  int const presetType = rootSettings ? static_cast<int>(rootSettings->GetNumber("Type").value_or(-1)) : -1;
  if (presetType != kRootSaber && presetType != kRootNotes && presetType != kRootBomb) {
    r.error = "preset root type is not Saber (0), Notes (7) or Bomb (12)";
    return r;
  }
  auto partAllowed = [presetType](int t) {
    if (presetType == kRootNotes)
      return t == kRootNotes || t == kRootNoteArrow || t == kRootNoteDot || t == kRootChainHead ||
             t == kRootChainLink || t == kRootChainTail;
    return t == presetType;
  };
  auto const* roots = preset.Find("Roots");
  if (roots == nullptr || !roots->IsArray() || roots->AsArray().empty()) {
    r.error = "preset has no Roots";
    return r;
  }
  std::set<std::string> referenced;
  for (auto const& root : roots->AsArray()) {
    if (!partAllowed(static_cast<int>(root.GetNumber("Type").value_or(-1)))) {
      r.error = "root type " + std::to_string(static_cast<int>(root.GetNumber("Type").value_or(-1))) +
                " does not belong in this preset";
      return r;
    }
    std::vector<std::string> textureIds;
    if (auto const* mods = root.Find("Modules")) CollectTextureIds(*mods, textureIds);
    for (auto const& id : textureIds) {
      auto norm = paths::NormalizeRelative(id, 160);
      if (!norm || *norm != id) {
        r.error = "texture id '" + id + "' is not a safe relative path";
        return r;
      }
      auto t = files->find("textures/" + id);
      if (t == files->end()) {
        r.error = "texture '" + id + "' is missing from textures/";
        return r;
      }
      if (t->second.size() < 8 || t->second.compare(0, 8, "\x89PNG\r\n\x1a\n") != 0) {
        r.error = "texture '" + id + "' is not a PNG";
        return r;
      }
      if (referenced.insert("textures/" + id).second) r.textures++;
    }
    auto const* modules = root.Find("Modules");
    if (modules == nullptr || !modules->IsArray()) {
      r.error = "root has no Modules array";
      return r;
    }
    // Modules nest: groups (reezonate.empty) hold Children.
    std::function<bool(json::Value const&, int)> check = [&](json::Value const& m, int depth) -> bool {
      if (depth > 16) {
        r.error = "modules nest too deeply";
        return false;
      }
      r.modules++;
      std::string id = m.GetString("ModuleId").value_or("");
      auto const* cfg = m.Find("Config");
      if (cfg == nullptr || !cfg->IsObject()) {
        r.error = "module '" + id + "' has no Config";
        return false;
      }
      if (id == kModuleCustomModel) {
        r.models++;
        auto const* ms = cfg->Find("MeshSettings");
        std::string modelId = ms ? ms->GetString("modelId").value_or("") : "";
        auto norm = paths::NormalizeRelative(modelId, 160);
        if (!norm || *norm != modelId) {
          r.error = "model id '" + modelId + "' is not a safe relative path";
          return false;
        }
        auto g = files->find("geometry/" + modelId);
        if (g == files->end()) {
          r.error = "model '" + modelId + "' is missing from geometry/";
          return false;
        }
        auto summary = glb::Inspect(g->second, error);
        if (!summary) {
          r.error = "model '" + modelId + "': " + error;
          return false;
        }
        r.triangles += summary->triangles;
        r.vertices += summary->vertices;
        referenced.insert("geometry/" + modelId);
      } else if (id == kModuleSimpleTrail) {
        r.trails++;
        auto const* ms = cfg->Find("MeshSettings");
        double len = ms ? ms->GetNumber("TrailLength").value_or(-1) : -1;
        if (!(len > 0)) {
          r.error = "trail has no positive TrailLength";
          return false;
        }
      } else if (id == kModuleGroup) {
        r.groups++;
        if (auto const* spin = cfg->Find("RotationSpeed")) {
          for (char const* k : {"x", "y", "z"}) {
            auto v = spin->GetNumber(k);
            if (!v || !std::isfinite(*v)) {
              r.error = "group RotationSpeed is not a vector";
              return false;
            }
          }
        }
      } else {
        r.error = "unexpected module id '" + id + "'";
        return false;
      }
      if (auto const* children = m.Find("Children"); children != nullptr && children->IsArray())
        for (auto const& c : children->AsArray())
          if (!check(c, depth + 1)) return false;
      return true;
    };
    for (auto const& m : modules->AsArray())
      if (!check(m, 0)) return r;
  }
  for (auto const& [name, data] : *files) {
    if (name == "preset.json") continue;
    if (!referenced.count(name)) {
      r.error = "unreferenced file '" + name + "' in package";
      return r;
    }
  }
  if (r.modules == 0) {
    r.error = "preset has no modules";
    return r;
  }
  r.ok = true;
  return r;
}

}  // namespace vtr::reesabers
