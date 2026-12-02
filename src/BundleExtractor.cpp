#include "VTR/BundleExtractor.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>

#include "UnityEngine/AssetBundle.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Color32.hpp"
#include "UnityEngine/Resources.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/MeshFilter.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/MeshTopology.hpp"
#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/Shader.hpp"
#include "UnityEngine/SkinnedMeshRenderer.hpp"
#include "UnityEngine/Texture.hpp"
#include "UnityEngine/Transform.hpp"
#include "UnityEngine/Vector2.hpp"
#include "UnityEngine/Vector3.hpp"
#include "VTR/AnimationSampler.hpp"
#include "VTR/Common.hpp"
#include "VTR/Config.hpp"
#include "VTR/Trace.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-utils.hpp"
#include "vtr/Png.hpp"
#include "vtr/TextureDecode.hpp"

namespace VTR {

namespace {

constexpr size_t kMaxVertices = 2'000'000;
constexpr size_t kMaxRenderers = 512;
constexpr size_t kMaxNodes = 512;

using Mat4 = std::array<float, 16>;  // column-major

Mat4 Identity() { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; }

Mat4 Multiply(Mat4 const& a, Mat4 const& b) {
  Mat4 r{};
  for (int c = 0; c < 4; c++)
    for (int row = 0; row < 4; row++) {
      float s = 0;
      for (int k = 0; k < 4; k++) s += a[k * 4 + row] * b[c * 4 + k];
      r[c * 4 + row] = s;
    }
  return r;
}

Mat4 Trs(UnityEngine::Vector3 t, UnityEngine::Quaternion q, UnityEngine::Vector3 s) {
  float x = q.x, y = q.y, z = q.z, w = q.w;
  float xx = x * x, yy = y * y, zz = z * z, xy = x * y, xz = x * z, yz = y * z, wx = w * x, wy = w * y, wz = w * z;
  Mat4 m = Identity();
  m[0] = (1 - 2 * (yy + zz)) * s.x;
  m[1] = (2 * (xy + wz)) * s.x;
  m[2] = (2 * (xz - wy)) * s.x;
  m[4] = (2 * (xy - wz)) * s.y;
  m[5] = (1 - 2 * (xx + zz)) * s.y;
  m[6] = (2 * (yz + wx)) * s.y;
  m[8] = (2 * (xz + wy)) * s.z;
  m[9] = (2 * (yz - wx)) * s.z;
  m[10] = (1 - 2 * (xx + yy)) * s.z;
  m[12] = t.x;
  m[13] = t.y;
  m[14] = t.z;
  return m;
}

// Transform from `node` space to the prefab root's parent space (the saber),
// including the root's own local transform, as Vivify places the prefab
// under the saber with its local transform kept.
Mat4 ToSaberSpace(UnityEngine::Transform* node, UnityEngine::Transform* root) {
  std::vector<UnityEngine::Transform*> chain;
  for (auto* t = node; t != nullptr; t = t->get_parent().unsafePtr()) {
    chain.push_back(t);
    if (t == root) break;
  }
  Mat4 m = Identity();
  for (auto it = chain.rbegin(); it != chain.rend(); ++it)
    m = Multiply(m, Trs((*it)->get_localPosition(), (*it)->get_localRotation(), (*it)->get_localScale()));
  return m;
}

std::string Lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
  return s;
}

std::string NodePath(UnityEngine::Transform* node, UnityEngine::Transform* root) {
  std::string path;
  for (auto* t = node; t != nullptr && t != root; t = t->get_parent().unsafePtr()) {
    std::string name = static_cast<std::string>(t->get_name());
    path = path.empty() ? name : name + "/" + path;
  }
  return path.empty() ? static_cast<std::string>(root->get_name()) : path;
}

// Reads a texture's pixels on the CPU and encodes a PNG. No GPU work: the
// earlier GPU readback (blit + ReadPixels) could hand the GPU texture formats
// a Quest cannot sample (PC BC formats in Vivify-converted bundles). Textures
// are readable because the bundle copy has Texture2D m_IsReadable set; only
// Texture2D is handled (cubemaps, 3D and render textures are skipped).
constexpr uint32_t kMaxTextureSize = 1024;
constexpr int64_t kMaxTexturePixels = 4096ll * 4096ll;

std::string TextureToPng(UnityEngine::Texture* tex, bool& downscaled, std::string& why,
                         std::string* trailNote = nullptr) {
  downscaled = false;
  auto t2d = il2cpp_utils::try_cast<UnityEngine::Texture2D>(tex);
  if (!t2d) {
    why = "not a 2D texture";
    return {};
  }
  auto* texture = *t2d;
  if (!texture->get_isReadable()) {
    why = "texture is not readable";
    return {};
  }
  int w = texture->get_width(), h = texture->get_height();
  if (w <= 0 || h <= 0 || static_cast<int64_t>(w) * h > kMaxTexturePixels) {
    why = "texture size " + std::to_string(w) + "x" + std::to_string(h) + " is out of range";
    return {};
  }
  // Unity rows run bottom to top; PNG rows top to bottom.
  std::string rgba(static_cast<size_t>(w) * h * 4, '\0');
  auto const bc = vtr::texdecode::FromUnityTextureFormat(texture->get_format().value__);
  if (bc != vtr::texdecode::Format::Unsupported) {
    // PC block-compressed formats (BC1/3/4/5/6H/7) from PC bundles: decode the
    // raw blocks of the top mip on the CPU (Quest GPUs cannot sample them).
    auto raw = texture->GetRawTextureData();
    std::vector<uint8_t> decoded;
    if (!raw || !vtr::texdecode::DecodeToRgba32(bc, reinterpret_cast<uint8_t const*>(raw.begin()), raw.size(), w, h, 1,
                                                decoded) ||
        decoded.size() < static_cast<size_t>(w) * h * 4) {
      why = std::string(vtr::texdecode::FormatName(bc)) + " data could not be decoded";
      return {};
    }
    if (vtr::texdecode::IsAllZero(reinterpret_cast<uint8_t const*>(raw.begin()), raw.size())) {
      why = "texture data is empty (not readable in this bundle)";
      return {};
    }
    for (int y = 0; y < h; y++)
      std::memcpy(rgba.data() + static_cast<size_t>(h - 1 - y) * w * 4, decoded.data() + static_cast<size_t>(y) * w * 4,
                  static_cast<size_t>(w) * 4);
  } else {
    auto pixels = texture->GetPixels32(0);
    if (!pixels || pixels.size() != static_cast<size_t>(w) * static_cast<size_t>(h)) {
      why = "Unity returned no pixels for this texture format";
      return {};
    }
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++) {
        auto const& c = pixels[static_cast<size_t>(y) * w + x];
        size_t o = (static_cast<size_t>(h - 1 - y) * w + x) * 4;
        rgba[o] = static_cast<char>(c.r);
        rgba[o + 1] = static_cast<char>(c.g);
        rgba[o + 2] = static_cast<char>(c.b);
        rgba[o + 3] = static_cast<char>(c.a);
      }
  }
  uint32_t ow = static_cast<uint32_t>(w), oh = static_cast<uint32_t>(h);
  std::string small;
  if (vtr::png::Downscale(ow, oh, reinterpret_cast<uint8_t const*>(rgba.data()), kMaxTextureSize, ow, oh, small)) {
    rgba.swap(small);
    downscaled = true;
  }
  if (trailNote != nullptr) {
    switch (vtr::png::PrepareTrailTexture(rgba)) {
      case vtr::png::TrailTextureFix::Invisible:
        *trailNote = "it is transparent or black, which would hide the trail in ReeSabers";
        why = *trailNote;
        return {};
      case vtr::png::TrailTextureFix::AlphaFromBrightness:
        *trailNote = "it had no alpha, so alpha was taken from brightness";
        break;
      case vtr::png::TrailTextureFix::Unchanged:
        break;
    }
  }
  return vtr::png::EncodeRgba(ow, oh, reinterpret_cast<uint8_t const*>(rgba.data()));
}

// Texture properties whose pixels VTR embeds (they have a ReeSabers slot).
bool WantsPixels(std::string const& property) {
  static char const* const kSlots[] = {"_MainTex", "_BaseMap",     "_MainTexture", "_Albedo",      "_BumpMap",
                                       "_NormalMap", "_Normal",    "_EmissionMap", "_GlowMap",     "_EmissionTex",
                                       "_MetallicGlossMap", "_MetallicMap"};
  for (char const* k : kSlots)
    if (property == k) return true;
  return false;
}

// Reads every property the material's shader declares (0.1.0), plus pixels of
// the textures that have a ReeSabers slot. Never runs the shader.
vtr::MaterialInfo ReadMaterial(UnityEngine::Material* material, bool forTrail = false) {
  vtr::MaterialInfo info;
  info.name = static_cast<std::string>(material->get_name());
  info.renderQueue = material->get_renderQueue();
  if (auto kw = material->get_shaderKeywords())
    for (auto const& k : kw) info.keywords.push_back(static_cast<std::string>(k));
  auto shader = material->get_shader();
  bool const readPixels = Config::Get().readTextures;
  if (shader) {
    info.shader = static_cast<std::string>(shader->get_name());
    int count = std::min(shader->GetPropertyCount(), 128);
    bool havePixels = false;
    for (int i = 0; i < count; i++) {
      StringW nameW = shader->GetPropertyName(i);
      std::string name = static_cast<std::string>(nameW);
      int type = shader->GetPropertyType(i).value__;
      switch (type) {
        case 0: {  // Color
          auto c = material->GetColor(nameW);
          info.colors[name] = vtr::Color{c.r, c.g, c.b, c.a};
          break;
        }
        case 1: {  // Vector
          auto v = material->GetVector(nameW);
          info.vectors[name] = {v.x, v.y, v.z, v.w};
          break;
        }
        case 2:
        case 3:
        case 5:  // Float, Range, Int
          info.floats[name] = material->GetFloat(nameW);
          break;
        case 4: {  // Texture
          vtr::TextureSlot slot;
          slot.property = name;
          auto tex = material->GetTexture(nameW);
          auto scale = material->GetTextureScale(nameW);
          auto offset = material->GetTextureOffset(nameW);
          slot.scaleX = scale.x;
          slot.scaleY = scale.y;
          slot.offsetX = offset.x;
          slot.offsetY = offset.y;
          if (tex) {
            slot.name = static_cast<std::string>(tex->get_name());
            if (slot.name.empty()) slot.name = info.name + name;
            // Pixels for slots ReeSabers has, or the first texture when none of those exist.
            bool want = WantsPixels(name) || !havePixels;
            if (readPixels && want) {
              Trace::Step("texture " + slot.name + " (" + name + " of material " + info.name + ")");
              std::string why;
              slot.png = TextureToPng(tex.unsafePtr(), slot.downscaled, why, forTrail ? &slot.note : nullptr);
              if (slot.png.empty()) Log.info("texture {} not read: {}", slot.name, why);
              havePixels |= !slot.png.empty();
            }
          }
          info.textures.push_back(std::move(slot));
          break;
        }
        default:
          break;
      }
    }
  }
  if (auto it = info.colors.find("_Color"); it != info.colors.end()) info.color = it->second;
  // Legacy main-texture fields (kept for 0.0.x consumers): _MainTex, else the first read texture.
  vtr::TextureSlot const* main = info.Texture("_MainTex");
  if (main == nullptr || main->name.empty())
    for (auto const& t : info.textures)
      if (!t.png.empty() || !t.note.empty()) {
        main = &t;
        break;
      }
  if (main != nullptr && !main->name.empty()) {
    info.mainTextureName = main->name;
    info.mainTexturePng = main->png;
    info.mainTextureDownscaled = main->downscaled;
  }
  return info;
}

// Reads one mesh into saber space. Returns an error string when it cannot.
std::string ReadMesh(UnityEngine::Mesh* mesh, Mat4 const& m, vtr::MeshData& out) {
  if (!mesh->get_isReadable())
    return "mesh '" + static_cast<std::string>(mesh->get_name()) +
           "' is not readable (Read/Write was disabled when the bundle was built)";
  auto vertices = mesh->get_vertices();
  if (!vertices || vertices.size() == 0) return "mesh has no vertices";
  if (vertices.size() > kMaxVertices) return "mesh has more than 2,000,000 vertices";
  auto normals = mesh->get_normals();
  auto uv = mesh->get_uv();
  bool hasNormals = normals && normals.size() == vertices.size();
  bool hasUv = uv && uv.size() == vertices.size();
  out.name = static_cast<std::string>(mesh->get_name());
  out.positions.reserve(vertices.size() * 3);
  for (auto const& v : vertices) {
    out.positions.push_back(m[0] * v.x + m[4] * v.y + m[8] * v.z + m[12]);
    out.positions.push_back(m[1] * v.x + m[5] * v.y + m[9] * v.z + m[13]);
    out.positions.push_back(m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14]);
  }
  if (hasNormals) {
    // Normals use the upper 3x3; for non-uniform scale the inverse-transpose
    // would be exact. Re-normalised in the glTF writer.
    for (auto const& n : normals) {
      out.normals.push_back(m[0] * n.x + m[4] * n.y + m[8] * n.z);
      out.normals.push_back(m[1] * n.x + m[5] * n.y + m[9] * n.z);
      out.normals.push_back(m[2] * n.x + m[6] * n.y + m[10] * n.z);
    }
  }
  if (hasUv)
    for (auto const& t : uv) {
      out.uv0.push_back(t.x);
      out.uv0.push_back(t.y);
    }
  bool mirrored = (m[0] * (m[5] * m[10] - m[9] * m[6]) - m[4] * (m[1] * m[10] - m[9] * m[2]) +
                   m[8] * (m[1] * m[6] - m[5] * m[2])) < 0;
  int const subMeshes = mesh->get_subMeshCount();
  for (int s = 0; s < subMeshes; s++) {
    std::vector<uint32_t> tris;
    if (mesh->GetTopology(s) == UnityEngine::MeshTopology::Triangles) {
      auto idx = mesh->GetTriangles(s);
      if (idx) {
        tris.reserve(idx.size());
        for (size_t i = 0; i + 2 < idx.size(); i += 3) {
          int32_t a = idx[i], b = idx[i + 1], c = idx[i + 2];
          if (a < 0 || b < 0 || c < 0) continue;
          if (mirrored) std::swap(b, c);  // keep front faces after a negative scale
          tris.insert(tris.end(), {static_cast<uint32_t>(a), static_cast<uint32_t>(b), static_cast<uint32_t>(c)});
        }
      }
    }
    out.submeshes.push_back(std::move(tris));  // non-triangle submeshes stay empty (reported by caller)
  }
  return {};
}

std::optional<vtr::HandSource> ExtractHand(UnityEngine::AssetBundle* bundle, std::string const& assetPath,
                                           vtr::Report& report) {
  vtr::HandSource hand;
  hand.assetPath = assetPath;
  Trace::Step("load prefab " + assetPath);
  auto asset = bundle->LoadAsset(Lower(assetPath), csTypeOf(UnityEngine::GameObject*));
  auto* go = asset ? il2cpp_utils::try_cast<UnityEngine::GameObject>(asset.unsafePtr()).value_or(nullptr) : nullptr;
  if (go == nullptr) return hand;  // prefabFound = false
  hand.prefabFound = true;
  auto* root = go->get_transform().unsafePtr();

  // 0.1.0: the hierarchy (parents before children), for animation grouping.
  std::vector<UnityEngine::Transform*> nodes;
  auto transforms = go->GetComponentsInChildren(csTypeOf(UnityEngine::Transform*), true);
  for (auto const& c : transforms) {
    auto* t = il2cpp_utils::try_cast<UnityEngine::Transform>(const_cast<UnityEngine::Component*>(c.unsafePtr())).value_or(nullptr);
    if (t == nullptr || nodes.size() >= kMaxNodes) continue;
    vtr::NodeInfo n;
    n.path = t == root ? std::string() : NodePath(t, root);
    auto parent = t->get_parent().unsafePtr();
    auto pit = std::find(nodes.begin(), nodes.end(), parent);
    n.parent = t == root || pit == nodes.end() ? -1 : static_cast<int>(pit - nodes.begin());
    auto p = t->get_localPosition();
    auto q = t->get_localRotation();
    auto sc = t->get_localScale();
    n.position = {p.x, p.y, p.z};
    n.rotation = {q.x, q.y, q.z, q.w};
    n.scale = {sc.x, sc.y, sc.z};
    nodes.push_back(t);
    hand.nodes.push_back(std::move(n));
  }
  auto nodeIndex = [&](UnityEngine::Transform* t) {
    auto it = std::find(nodes.begin(), nodes.end(), t);
    return it == nodes.end() ? -1 : static_cast<int>(it - nodes.begin());
  };

  auto renderers = go->GetComponentsInChildren<UnityEngine::Renderer*>(true);
  hand.rendererCount = renderers.size();
  size_t count = 0;
  for (auto* renderer : renderers) {
    if (renderer == nullptr) continue;
    if (++count > kMaxRenderers) {
      report.Warn("extract.limit", assetPath, "more than 512 renderers; the rest were skipped");
      break;
    }
    auto* node = renderer->get_transform().unsafePtr();
    std::string name = NodePath(node, root);
    UnityEngine::Mesh* mesh = nullptr;
    bool skinned = false;
    if (auto mr = il2cpp_utils::try_cast<UnityEngine::MeshRenderer>(renderer)) {
      auto filter = renderer->get_gameObject()->GetComponent<UnityEngine::MeshFilter*>();
      if (filter) mesh = filter->get_sharedMesh().unsafePtr();
    } else if (auto smr = il2cpp_utils::try_cast<UnityEngine::SkinnedMeshRenderer>(renderer)) {
      mesh = (*smr)->get_sharedMesh().unsafePtr();
      skinned = true;
    } else {
      auto* klass = il2cpp_functions::object_get_class(reinterpret_cast<Il2CppObject*>(renderer));
      hand.skippedRenderers.push_back(name + ": " + std::string(klass ? klass->name : "renderer") +
                                      " is not supported");
      continue;
    }
    if (mesh == nullptr) {
      hand.skippedRenderers.push_back(name + ": has no mesh");
      continue;
    }
    Trace::Step("read mesh " + name);
    vtr::MeshPart part;
    part.name = name;
    part.skinned = skinned;
    part.node = nodeIndex(node);
    std::string error = ReadMesh(mesh, ToSaberSpace(node, root), part.mesh);
    if (!error.empty()) {
      hand.skippedRenderers.push_back(name + ": " + error);
      continue;
    }
    auto materials = renderer->get_sharedMaterials();
    for (size_t s = 0; s < part.mesh.submeshes.size(); s++) {
      if (part.mesh.submeshes[s].empty())
        report.Property("model", name + " submesh " + std::to_string(s), vtr::PropertyStatus::Unsupported,
                        "not a triangle list");
      UnityEngine::Material* mat = materials && s < materials.size() ? materials[s].unsafePtr() : nullptr;
      if (mat == nullptr) {
        part.materialIndices.push_back(-1);
        continue;
      }
      std::string matName = static_cast<std::string>(mat->get_name());
      auto it = std::find_if(hand.materials.begin(), hand.materials.end(),
                             [&](vtr::MaterialInfo const& m) { return m.name == matName; });
      if (it == hand.materials.end()) {
        hand.materials.push_back(ReadMaterial(mat));
        part.materialIndices.push_back(static_cast<int>(hand.materials.size() - 1));
      } else {
        part.materialIndices.push_back(static_cast<int>(it - hand.materials.begin()));
      }
    }
    hand.parts.push_back(std::move(part));
  }
  if (Config::Get().readAnimations) {
    Trace::Step("sample animations of " + assetPath);
    SampleAnimations(go, nodes, hand, report);
  }
  return hand;
}

std::optional<vtr::TrailSource> ExtractTrail(UnityEngine::AssetBundle* bundle, vtr::index::TrailAssignment const& a) {
  vtr::TrailSource trail;
  trail.assignment = a;
  Trace::Step("load trail material " + a.asset);
  auto asset = bundle->LoadAsset(Lower(a.asset), csTypeOf(UnityEngine::Material*));
  auto* material = asset ? il2cpp_utils::try_cast<UnityEngine::Material>(asset.unsafePtr()).value_or(nullptr) : nullptr;
  if (material != nullptr) {
    trail.materialFound = true;
    trail.material = ReadMaterial(material, true);
  }
  return trail;
}

// A bundle Vivify already loaded cannot be loaded twice; find and borrow it.
UnityEngine::AssetBundle* FindLoadedBundleWith(std::string const& assetPath) {
  std::string wanted = Lower(assetPath);
  auto all = UnityEngine::Resources::FindObjectsOfTypeAll(csTypeOf(UnityEngine::AssetBundle*));
  if (!all) return nullptr;
  for (auto const& obj : all) {
    if (!obj) continue;
    auto bundle = il2cpp_utils::try_cast<UnityEngine::AssetBundle>(const_cast<UnityEngine::Object*>(obj.unsafePtr()));
    if (!bundle) continue;
    auto names = (*bundle)->GetAllAssetNames();
    if (!names) continue;
    for (auto const& n : names)
      if (static_cast<std::string>(n) == wanted) return *bundle;
  }
  return nullptr;
}

}  // namespace

vtr::SaberSource ExtractSaberSource(ExtractRequest const& request) {
  vtr::SaberSource source;
  source.mapFolderName = request.map.folderName;
  source.songName = request.map.songName;
  source.bundleFile = request.bundle.filename().string();
  source.bundleOrigin = request.bundleOrigin;
  source.bundleSha256 = request.bundleSha256;
  auto const left = request.map.PrimaryFor(vtr::index::Hand::Left);
  auto const right = request.map.PrimaryFor(vtr::index::Hand::Right);
  std::string probe = right && !right->asset.empty() ? right->asset : (left ? left->asset : "");
  if (probe.empty() && right && right->trail) probe = right->trail->asset;
  if (probe.empty() && left && left->trail) probe = left->trail->asset;

  bool owned = true;
  std::filesystem::path load = request.loadPath.empty() ? request.bundle : request.loadPath;
  Trace::Step(std::string("load bundle ") + (request.loadPath.empty() ? "(original)" : "(readable copy)"));
  auto bundle = UnityEngine::AssetBundle::LoadFromFile(load.string());
  UnityEngine::AssetBundle* b = bundle.unsafePtr();
  if (!bundle) {
    owned = false;
    Trace::Step("find bundle already loaded by Vivify");
    b = probe.empty() ? nullptr : FindLoadedBundleWith(probe);
    if (b != nullptr)
      source.extraction.Warn("extract.bundle_in_use", source.bundleFile,
                             "Vivify still has this map's bundle loaded, so VTR read Vivify's copy, whose meshes are "
                             "usually not readable. Restart the game and convert before playing the map.");
  }
  if (b == nullptr) {
    source.extraction.Error("extract.bundle", source.bundleFile,
                            "Unity could not load the map's bundle. If Vivify is converting it, wait and try again.");
    return source;
  }

  try {
    if (left && !left->asset.empty()) source.left = ExtractHand(b, left->asset, source.extraction);
    if (right && !right->asset.empty()) {
      // Most maps use one prefab for both hands: read it once.
      if (source.left && left->asset == right->asset) source.right = source.left;
      else source.right = ExtractHand(b, right->asset, source.extraction);
    }
    if (request.wantTrails) {
      if (left && left->trail) source.leftTrail = ExtractTrail(b, *left->trail);
      if (right && right->trail) source.rightTrail = ExtractTrail(b, *right->trail);
    }
  } catch (std::exception const& e) {
    source.extraction.Error("extract.exception", source.bundleFile, std::string("Reading the bundle failed: ") + e.what());
  } catch (...) {
    source.extraction.Error("extract.exception", source.bundleFile, "Reading the bundle failed (unknown error)");
  }
  Trace::Step("unload bundle");
  if (owned) b->Unload(true);  // frees what VTR loaded; Vivify's bundles are left untouched
  for (auto const* a : {left ? &*left : nullptr, right ? &*right : nullptr})
    if (a != nullptr && a->additive)
      source.extraction.Property("model", "loadMode", vtr::PropertyStatus::Approximated,
                                 "Additive (the map keeps the game's saber too); ReeSabers shows only the preset");
  return source;
}

}  // namespace VTR
