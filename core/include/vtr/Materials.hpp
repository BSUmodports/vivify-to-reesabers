#pragma once
// Shader/material conversion (VTR 0.1.0): maps a Unity material read from a
// map's bundle onto ReeSabers' lit model material. ReeSabers cannot run a
// map's shaders, so every mapping is a documented fallback; each decision is
// recorded in the report as converted, approximated, skipped or unsupported.

#include <optional>
#include <string>

#include "vtr/Diagnostics.hpp"
#include "vtr/SaberSource.hpp"

namespace vtr::materials {

enum class Category { Lit, Unlit, Additive, Transparent, Custom };
char const* ToString(Category c);

struct Mapping {
  Category category = Category::Custom;
  // Colour: follows the game's saber colour (Vivify-Quest sets _Color on
  // custom sabers) or keeps a fixed colour from the material.
  bool followsSaberColor = true;
  Color fixedColor;  // used when !followsSaberColor
  // ReeSabers MaterialSettings values.
  float metallic = 0.0f, roughness = 0.5f, opacity = 1.0f;
  bool opaque = true, depthWrite = true;
  int renderQueue = 2990;
  int cullMode = 0;  // 0 both sides, 1 back faces, 2 front faces
  // Texture slots chosen for ReeSabers (copies of the material's slots).
  std::optional<TextureSlot> main, normal, glow, metallicMap;
  // tilingLayout {x: scale u, y: scale v, z: offset u, w: offset v} and uvScroll (units/s).
  float tiling[4] = {1, 1, 0, 0};
  float uvScroll[2] = {0, 0};
  // A shader outline (a second pass drawn around the model, e.g.
  // _OutlineColor + _OutlineThickness). ReeSabers draws outlines as an
  // inflated copy of the model showing its back faces.
  std::optional<Color> outlineColor;
  float outlineWidth = 0;  // metres, as in the material
};

// `subject` names the material in report entries.
Mapping Map(MaterialInfo const& material, Report& report, std::string const& subject);

// Trail blending from the material: 0 additive, 1 normal (alpha), 2 multiply.
int TrailBlending(MaterialInfo const& material);

}  // namespace vtr::materials
