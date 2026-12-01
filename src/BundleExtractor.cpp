#include "VTR/BundleExtractor.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

#include "UnityEngine/AssetBundle.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Graphics.hpp"
#include "UnityEngine/ImageConversion.hpp"
#include "UnityEngine/Rect.hpp"
#include "UnityEngine/RenderTexture.hpp"
#include "UnityEngine/RenderTextureFormat.hpp"
#include "UnityEngine/RenderTextureReadWrite.hpp"
#include "UnityEngine/Texture2D.hpp"
#include "UnityEngine/TextureFormat.hpp"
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
#include "VTR/Common.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-utils.hpp"
#include "System/Collections/Generic/IEnumerable_1.hpp"
#include "System/Collections/Generic/IEnumerator_1.hpp"
#include "System/Collections/IEnumerator.hpp"

namespace VTR {

namespace {

constexpr size_t kMaxVertices = 2'000'000;
constexpr size_t kMaxRenderers = 512;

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

// Reads any texture's pixels through the GPU: blit into a render texture and
// read that back. Works for compressed (ASTC/ETC) and non-readable textures,
// which is what map bundles contain. Returns PNG bytes, or "" on failure.
constexpr int kMaxTextureSize = 1024;

std::string TextureToPng(UnityEngine::Texture* tex, bool& downscaled) {
  int w = tex->get_width(), h = tex->get_height();
  if (w <= 0 || h <= 0) return {};
  downscaled = false;
  if (w > kMaxTextureSize || h > kMaxTextureSize) {
    float s = static_cast<float>(kMaxTextureSize) / static_cast<float>(std::max(w, h));
    w = std::max(1, static_cast<int>(w * s));
    h = std::max(1, static_cast<int>(h * s));
    downscaled = true;
  }
  auto rt = UnityEngine::RenderTexture::GetTemporary(w, h, 0, UnityEngine::RenderTextureFormat::ARGB32,
                                                     UnityEngine::RenderTextureReadWrite::sRGB);
  if (!rt) return {};
  auto previous = UnityEngine::RenderTexture::get_active();
  UnityEngine::Graphics::Blit(tex, rt.unsafePtr());
  UnityEngine::RenderTexture::set_active(rt.unsafePtr());
  auto* readback = UnityEngine::Texture2D::New_ctor(w, h, UnityEngine::TextureFormat::RGBA32, false, false);
  readback->ReadPixels(UnityEngine::Rect(0, 0, static_cast<float>(w), static_cast<float>(h)), 0, 0);
  readback->Apply();
  UnityEngine::RenderTexture::set_active(previous.unsafePtr());
  UnityEngine::RenderTexture::ReleaseTemporary(rt.unsafePtr());
  auto png = UnityEngine::ImageConversion::EncodeToPNG(readback);
  UnityEngine::Object::Destroy(readback);
  if (!png || png.size() == 0) return {};
  return std::string(reinterpret_cast<char const*>(png.begin()), png.size());
}

vtr::MaterialInfo ReadMaterial(UnityEngine::Material* material) {
  vtr::MaterialInfo info;
  info.name = static_cast<std::string>(material->get_name());
  auto shader = material->get_shader();
  if (shader) info.shader = static_cast<std::string>(shader->get_name());
  if (material->HasProperty("_Color")) {
    auto c = material->GetColor("_Color");
    info.color = vtr::Color{c.r, c.g, c.b, c.a};
  }
  // _MainTex first; custom map shaders often name their texture differently,
  // so fall back to the first texture property that is set.
  UnityW<UnityEngine::Texture> tex;
  if (material->HasProperty("_MainTex")) tex = material->get_mainTexture();
  if (!tex) {
    auto names = material->GetTexturePropertyNames();
    if (names)
      for (auto const& n : names) {
        tex = material->GetTexture(n);
        if (tex) break;
      }
  }
  if (tex) {
    info.mainTextureName = static_cast<std::string>(tex->get_name());
    if (info.mainTextureName.empty()) info.mainTextureName = info.name + "_texture";
    info.mainTextureReadable = tex->get_isReadable();
    info.mainTexturePng = TextureToPng(tex.unsafePtr(), info.mainTextureDownscaled);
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
  auto asset = bundle->LoadAsset(Lower(assetPath), csTypeOf(UnityEngine::GameObject*));
  auto* go = asset ? il2cpp_utils::try_cast<UnityEngine::GameObject>(asset.unsafePtr()).value_or(nullptr) : nullptr;
  if (go == nullptr) return hand;  // prefabFound = false
  hand.prefabFound = true;
  auto* root = go->get_transform().unsafePtr();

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
    vtr::MeshPart part;
    part.name = name;
    part.skinned = skinned;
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
  return hand;
}

std::optional<vtr::TrailSource> ExtractTrail(UnityEngine::AssetBundle* bundle, vtr::index::TrailAssignment const& a) {
  vtr::TrailSource trail;
  trail.assignment = a;
  auto asset = bundle->LoadAsset(Lower(a.asset), csTypeOf(UnityEngine::Material*));
  auto* material = asset ? il2cpp_utils::try_cast<UnityEngine::Material>(asset.unsafePtr()).value_or(nullptr) : nullptr;
  if (material != nullptr) {
    trail.materialFound = true;
    trail.material = ReadMaterial(material);
  }
  return trail;
}

// A bundle Vivify already loaded cannot be loaded twice; find and borrow it.
UnityEngine::AssetBundle* FindLoadedBundleWith(std::string const& assetPath) {
  std::string wanted = Lower(assetPath);
  auto* enumerable = UnityEngine::AssetBundle::GetAllLoadedAssetBundles();
  if (enumerable == nullptr) return nullptr;
  auto* enumerator = enumerable->GetEnumerator();
  auto* plain = reinterpret_cast<System::Collections::IEnumerator*>(enumerator);
  while (plain->MoveNext()) {
    auto bundle = enumerator->get_Current();
    if (!bundle) continue;
    auto names = bundle->GetAllAssetNames();
    if (!names) continue;
    for (auto const& n : names)
      if (static_cast<std::string>(n) == wanted) return bundle.unsafePtr();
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
  auto bundle = UnityEngine::AssetBundle::LoadFromFile(load.string());
  UnityEngine::AssetBundle* b = bundle.unsafePtr();
  if (!bundle) {
    owned = false;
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
    if (right && !right->asset.empty()) source.right = ExtractHand(b, right->asset, source.extraction);
    if (request.wantTrails) {
      if (left && left->trail) source.leftTrail = ExtractTrail(b, *left->trail);
      if (right && right->trail) source.rightTrail = ExtractTrail(b, *right->trail);
    }
  } catch (std::exception const& e) {
    source.extraction.Error("extract.exception", source.bundleFile, std::string("Reading the bundle failed: ") + e.what());
  }
  if (owned) b->Unload(true);  // frees what VTR loaded; Vivify's bundles are left untouched
  for (auto const* a : {left ? &*left : nullptr, right ? &*right : nullptr})
    if (a != nullptr && a->additive)
      source.extraction.Property("model", "loadMode", vtr::PropertyStatus::Approximated,
                                 "Additive (the map keeps the game's saber too); ReeSabers shows only the preset");
  return source;
}

}  // namespace VTR
