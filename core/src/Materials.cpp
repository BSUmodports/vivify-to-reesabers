#include "vtr/Materials.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace vtr::materials {

namespace {

std::string Lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool Has(std::string const& haystack, char const* needle) { return haystack.find(needle) != std::string::npos; }

std::string Fmt(float f) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.3g", f);
  return buf;
}

// UnityEngine.Rendering.BlendMode values.
constexpr int kBlendZero = 0, kBlendOne = 1, kBlendDstColor = 2, kBlendSrcAlpha = 5, kBlendOneMinusSrcAlpha = 10;

std::optional<TextureSlot> FirstTexture(MaterialInfo const& m, std::initializer_list<char const*> names) {
  for (char const* n : names)
    if (auto const* t = m.Texture(n); t != nullptr && !t->name.empty()) return *t;
  return std::nullopt;
}

std::optional<float> FirstFloat(MaterialInfo const& m, std::initializer_list<char const*> names) {
  for (char const* n : names)
    if (auto f = m.Float(n)) return f;
  return std::nullopt;
}

}  // namespace

char const* ToString(Category c) {
  switch (c) {
    case Category::Lit: return "lit";
    case Category::Unlit: return "unlit";
    case Category::Additive: return "additive";
    case Category::Transparent: return "transparent";
    case Category::Custom: return "custom";
  }
  return "?";
}

int TrailBlending(MaterialInfo const& m) {
  auto src = m.Float("_SrcBlend"), dst = m.Float("_DstBlend");
  if (src && dst) {
    int s = static_cast<int>(*src), d = static_cast<int>(*dst);
    if (d == kBlendOne) return 0;                                       // additive
    if (s == kBlendDstColor || (s == kBlendZero && d != kBlendZero)) return 2;  // multiply
    if (s == kBlendSrcAlpha && d == kBlendOneMinusSrcAlpha) return 1;   // alpha
  }
  std::string shader = Lower(m.shader);
  if (Has(shader, "multiply")) return 2;
  if (!Has(shader, "additive") && (Has(shader, "alpha") || Has(shader, "transparent"))) return 1;
  return 0;
}

Mapping Map(MaterialInfo const& m, Report& report, std::string const& subject) {
  Mapping out;
  char const* feature = "material";
  std::string const shader = Lower(m.shader);
  auto prop = [&](std::string const& what, PropertyStatus st, std::string const& detail) {
    report.Property(feature, subject + ": " + what, st, detail);
  };

  // --- category ------------------------------------------------------------
  int blend = TrailBlending(m);
  bool hasBlend = m.Float("_SrcBlend") && m.Float("_DstBlend");
  bool transparentQueue = m.renderQueue >= 2450;
  if (Has(shader, "unlit")) out.category = Category::Unlit;
  else if (blend == 0 && (Has(shader, "additive") || (hasBlend && static_cast<int>(*m.Float("_DstBlend")) == kBlendOne)))
    out.category = Category::Additive;
  else if (transparentQueue || blend == 1 || Has(shader, "transparent")) out.category = Category::Transparent;
  else if (Has(shader, "standard") || m.Float("_Metallic") || m.Float("_Glossiness") || m.Float("_Smoothness"))
    out.category = Category::Lit;
  if (out.category == Category::Lit && Has(shader, "standard")) {
    prop("shader", PropertyStatus::Converted, "'" + m.shader + "' -> ReeSabers lit model material");
  } else {
    prop("shader", PropertyStatus::Approximated,
         "'" + m.shader + "' treated as " + ToString(out.category) +
             "; ReeSabers cannot run map shaders, so custom shading, vertex effects and keywords are not reproduced");
  }

  // --- colour ----------------------------------------------------------------
  out.followsSaberColor = m.FollowsSaberColor();
  if (out.followsSaberColor) {
    prop("color", PropertyStatus::Converted,
         "_Color is set to the saber colour by Vivify-Quest, so the model follows the game's saber colour");
  } else {
    std::optional<Color> fixed;
    std::string from;
    for (char const* n : {"_BaseColor", "_TintColor", "_MainColor", "_Tint"}) {
      auto it = m.colors.find(n);
      if (it != m.colors.end()) {
        fixed = it->second;
        from = n;
        break;
      }
    }
    // Otherwise the shader's own main colour property (Friends' cel shader
    // declares "_Colorrr"), skipping ones that are clearly not the base colour.
    if (!fixed)
      for (auto const& [n, c] : m.colors) {
        std::string l;
        for (char ch : n) l.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
        if (l.find("colo") == std::string::npos && l.find("tint") == std::string::npos) continue;
        bool other = false;
        for (char const* skip : {"emiss", "shade", "shadow", "rim", "outline", "fog", "spec", "glow", "decal", "ambient",
                                 "edge", "fresnel", "reflect", "highlight", "2nd", "1st", "secondary", "alt", "back"})
          other |= l.find(skip) != std::string::npos;
        if (other) continue;
        fixed = c;
        from = n;
        break;
      }
    // A shader with no colour or texture property draws one colour baked
    // into its code; its name is the only hint ("Unlit Black").
    std::optional<Color> named;
    bool hasTexture = false;
    for (auto const& t : m.textures) hasTexture |= !t.name.empty();
    if (!fixed && !hasTexture) {
      auto hasWord = [](std::string text, std::string const& word) {
        for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (size_t p = text.find(word); p != std::string::npos; p = text.find(word, p + 1)) {
          bool before = p == 0 || !std::isalpha(static_cast<unsigned char>(text[p - 1]));
          bool after = p + word.size() >= text.size() || !std::islower(static_cast<unsigned char>(text[p + word.size()]));
          if (before && after) return true;
        }
        return false;
      };
      std::string shaderName = m.shader.substr(m.shader.rfind('/') == std::string::npos ? 0 : m.shader.rfind('/') + 1);
      if (hasWord(shaderName, "black") || (shaderName.empty() && hasWord(m.name, "black"))) named = Color{0, 0, 0, 1};
      else if (hasWord(shaderName, "white") || (shaderName.empty() && hasWord(m.name, "white"))) named = Color{1, 1, 1, 1};
    }
    out.fixedColor = fixed.value_or(named.value_or(Color{1, 1, 1, 1}));
    if (!fixed && !named && !hasTexture) {
      // Nothing says what colour it is (the shader computes it): a white model
      // is never what the map shows, so follow the game's colour instead.
      out.followsSaberColor = true;
      prop("color", PropertyStatus::Approximated,
           "no colour or texture to go by (the shader computes its look): follows the game's colour");
    } else {
      prop("color", fixed ? PropertyStatus::Converted : PropertyStatus::Approximated,
           fixed   ? "fixed colour " + ToHex(*fixed) + " from " + from + " (the material has no _Color, so Vivify does not tint it)"
           : named ? "no colour property; the shader name says " + ToHex(*named) + ", so that colour is used"
                   : "no colour property: kept white so the texture shows unchanged");
    }
  }
  if (auto it = m.colors.find("_EmissionColor"); it != m.colors.end()) {
    Color e = it->second;
    if (e.r + e.g + e.b > 0.01f)
      prop("emission", PropertyStatus::Approximated,
           "_EmissionColor " + ToHex(e) + ": ReeSabers has no emission colour; an emission map becomes its glow map");
  }

  // --- surface ---------------------------------------------------------------
  if (auto metal = m.Float("_Metallic")) {
    out.metallic = std::clamp(*metal, 0.0f, 1.0f);
    prop("metallic", PropertyStatus::Converted, Fmt(out.metallic));
  }
  if (auto smooth = FirstFloat(m, {"_Glossiness", "_Smoothness"})) {
    out.roughness = std::clamp(1.0f - *smooth, 0.0f, 1.0f);
    prop("smoothness", PropertyStatus::Converted, "roughness " + Fmt(out.roughness) + " = 1 - smoothness");
  } else if (out.category == Category::Unlit || out.category == Category::Additive) {
    out.roughness = 1.0f;
    prop("lighting", PropertyStatus::Approximated,
         "unlit shader shown with ReeSabers' lit material at full roughness (no highlights)");
  }

  // --- transparency, depth, culling ------------------------------------------
  bool transparent = out.category == Category::Transparent || out.category == Category::Additive;
  if (transparent) {
    out.opaque = false;
    out.renderQueue = m.renderQueue >= 2000 && m.renderQueue <= 5000 ? m.renderQueue : 3000;
    Color c = out.followsSaberColor ? (m.color ? *m.color : Color{}) : out.fixedColor;
    out.opacity = std::clamp(std::isfinite(c.a) ? c.a : 1.0f, 0.0f, 1.0f);
    prop("transparency", PropertyStatus::Approximated,
         std::string(out.category == Category::Additive ? "additive" : "alpha") +
             " blending -> non-opaque model, opacity " + Fmt(out.opacity) + ", render queue " +
             std::to_string(out.renderQueue) + " (ReeSabers models have no additive blend)");
  } else if (m.renderQueue >= 2000 && m.renderQueue <= 5000) {
    out.renderQueue = m.renderQueue;
  }
  if (auto z = m.Float("_ZWrite")) out.depthWrite = *z >= 0.5f;
  else out.depthWrite = !transparent;
  if (auto cull = m.Float("_Cull")) {
    // UnityEngine.Rendering.CullMode: 0 Off, 1 Front (cull front, show back), 2 Back (show front).
    // ReeSabers: 0 both sides, 1 back faces only, 2 front faces only.
    out.cullMode = std::clamp(static_cast<int>(*cull), 0, 2);
    prop("culling", PropertyStatus::Converted, std::string(out.cullMode == 0 ? "both sides" : out.cullMode == 1 ? "back faces" : "front faces"));
  }

  // --- textures ---------------------------------------------------------------
  out.main = FirstTexture(m, {"_MainTex", "_BaseMap", "_MainTexture", "_Albedo"});
  if (!out.main && !m.mainTextureName.empty())  // sources from before 0.1.0 only carry the main texture
    out.main = TextureSlot{"_MainTex", m.mainTextureName, m.mainTexturePng, m.mainTextureDownscaled, 1, 1, 0, 0, "", ""};
  if (!out.main)
    for (auto const& t : m.textures)  // any other 2D texture the shader uses
      if (!t.name.empty() && !t.png.empty()) {
        out.main = t;
        prop("main texture", PropertyStatus::Approximated, t.property + " used as the main texture");
        break;
      }
  out.normal = FirstTexture(m, {"_BumpMap", "_NormalMap", "_Normal"});
  out.glow = FirstTexture(m, {"_EmissionMap", "_GlowMap", "_EmissionTex"});
  out.metallicMap = FirstTexture(m, {"_MetallicGlossMap", "_MetallicMap"});
  if (out.main) {
    out.tiling[0] = out.main->scaleX;
    out.tiling[1] = out.main->scaleY;
    out.tiling[2] = out.main->offsetX;
    out.tiling[3] = out.main->offsetY;
    if (out.tiling[0] != 1 || out.tiling[1] != 1 || out.tiling[2] != 0 || out.tiling[3] != 0)
      prop("tiling", PropertyStatus::Approximated,
           "scale " + Fmt(out.tiling[0]) + "x" + Fmt(out.tiling[1]) + ", offset " + Fmt(out.tiling[2]) + "," +
               Fmt(out.tiling[3]) + " -> tilingLayout (z/w taken as offset)");
  }
  for (auto const& t : m.textures) {
    if (t.name.empty()) continue;
    auto is = [&](std::optional<TextureSlot> const& s) { return s && s->property == t.property; };
    bool used = is(out.main) || is(out.normal) || is(out.glow) || is(out.metallicMap);
    if (!used) prop("texture " + t.property, PropertyStatus::Skipped, "'" + t.name + "' has no ReeSabers slot");
  }

  // --- UV scroll (a common shader-side material animation) --------------------
  float su = 0, sv = 0;
  bool scroll = false;
  for (auto [xn, yn] : {std::pair{"_ScrollX", "_ScrollY"}, std::pair{"_ScrollSpeedX", "_ScrollSpeedY"},
                        std::pair{"_UVScrollX", "_UVScrollY"}, std::pair{"_SpeedX", "_SpeedY"}}) {
    auto x = m.Float(xn), y = m.Float(yn);
    if (x || y) {
      su = x.value_or(0);
      sv = y.value_or(0);
      scroll = true;
      break;
    }
  }
  if (!scroll)
    for (char const* n : {"_ScrollSpeed", "_Scroll", "_UVScroll", "_ScrollDirection"}) {
      auto it = m.vectors.find(n);
      if (it != m.vectors.end()) {
        su = it->second[0];
        sv = it->second[1];
        scroll = true;
        break;
      }
    }
  if (scroll && (std::fabs(su) > 1e-6f || std::fabs(sv) > 1e-6f)) {
    out.uvScroll[0] = su;
    out.uvScroll[1] = sv;
    prop("uv scroll", PropertyStatus::Approximated,
         Fmt(su) + "," + Fmt(sv) + " per second from shader properties (assumes UV units per second)");
  }
  if (!m.keywords.empty()) {
    std::string k;
    for (size_t i = 0; i < m.keywords.size() && i < 6; i++) k += (i ? ", " : "") + m.keywords[i];
    prop("keywords", PropertyStatus::Skipped, k);
  }
  // --- outline (second shader pass) --------------------------------------------
  for (char const* c : {"_OutlineColor", "_OutlineColour", "_OutlineCol"}) {
    auto it = m.colors.find(c);
    if (it == m.colors.end()) continue;
    float width = 0;
    for (char const* w : {"_OutlineThickness", "_OutlineWidth", "_OutlineSize", "_Outline"})
      if (auto v = m.Float(w); v && *v > 0) {
        width = *v;
        break;
      }
    if (width > 0) {
      out.outlineColor = it->second;
      out.outlineWidth = width;
      prop("outline", PropertyStatus::Approximated,
           "the shader's " + ToHex(it->second) + " outline (" + std::to_string(width) +
               ") is drawn as an inflated copy of the model showing its back faces");
    }
    break;
  }
  return out;
}

}  // namespace vtr::materials
