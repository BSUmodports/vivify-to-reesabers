#include "VTR/Preview.hpp"

#include <algorithm>
#include <cmath>

#include "UnityEngine/Color.hpp"
#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Material.hpp"
#include "UnityEngine/Mesh.hpp"
#include "UnityEngine/MeshFilter.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Rendering/IndexFormat.hpp"
#include "UnityEngine/Shader.hpp"
#include "UnityEngine/Time.hpp"
#include "UnityEngine/Vector3.hpp"
#include "VTR/Common.hpp"

DEFINE_TYPE(VTR, PreviewSpinner);

void VTR::PreviewSpinner::Update() {
  get_transform()->Rotate(UnityEngine::Vector3(0, 1, 0), degreesPerSecond * UnityEngine::Time::get_deltaTime());
}

namespace VTR::Preview {

namespace {

SafePtrUnity<UnityEngine::GameObject> gRoot;

// Built-in shaders present in every Unity player build come last.
UnityEngine::Shader* FindShader() {
  for (char const* name : {"Custom/SimpleLit", "Unlit/Color", "Sprites/Default", "UI/Default"}) {
    auto s = UnityEngine::Shader::Find(name);
    if (s) return s.unsafePtr();
  }
  return nullptr;
}

UnityEngine::Mesh* BuildMesh(vtr::MeshData const& data) {
  auto* mesh = UnityEngine::Mesh::New_ctor();
  size_t const n = data.VertexCount();
  if (n > 65535) mesh->set_indexFormat(UnityEngine::Rendering::IndexFormat::UInt32);
  auto vertices = ArrayW<UnityEngine::Vector3>(static_cast<il2cpp_array_size_t>(n));
  for (size_t i = 0; i < n; i++)
    vertices[i] = UnityEngine::Vector3(data.positions[i * 3], data.positions[i * 3 + 1], data.positions[i * 3 + 2]);
  mesh->set_vertices(vertices);
  mesh->set_subMeshCount(static_cast<int>(data.submeshes.size()));
  for (size_t s = 0; s < data.submeshes.size(); s++) {
    auto tris = ArrayW<int32_t>(static_cast<il2cpp_array_size_t>(data.submeshes[s].size()));
    for (size_t i = 0; i < data.submeshes[s].size(); i++) tris[i] = static_cast<int32_t>(data.submeshes[s][i]);
    mesh->SetTriangles(tris, static_cast<int>(s));
  }
  mesh->RecalculateNormals();
  mesh->RecalculateBounds();
  return mesh;
}

}  // namespace

void Clear() {
  if (gRoot) UnityEngine::Object::Destroy(gRoot.ptr());
  gRoot.emplace(nullptr);
}

void SetVisible(bool visible) {
  if (gRoot) gRoot->SetActive(visible);
}

void Show(UnityEngine::Transform* anchor, std::vector<vtr::PreviewModel> const& models) {
  Clear();
  if (anchor == nullptr || models.empty()) return;

  // Bounds of everything, in saber space (+Z along the blade).
  float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
  for (auto const& m : models)
    for (size_t i = 0; i + 2 < m.mesh.positions.size(); i += 3)
      for (int k = 0; k < 3; k++) {
        mn[k] = std::min(mn[k], m.mesh.positions[i + k]);
        mx[k] = std::max(mx[k], m.mesh.positions[i + k]);
      }
  float extent = std::max({mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2], 0.01f});

  auto* root = UnityEngine::GameObject::New_ctor("VTR Output Preview");
  gRoot = root;
  auto* rootTransform = root->get_transform().unsafePtr();
  rootTransform->SetParent(anchor, false);
  // Size the preview to ~0.45 m in world space whatever the canvas scale, and
  // sit it just in front of the panel.
  float parentScale = std::max(anchor->get_lossyScale().y, 1e-5f);
  rootTransform->set_localPosition(UnityEngine::Vector3(0, 0, -0.12f / parentScale));
  float scale = 0.45f / extent / parentScale;
  rootTransform->set_localScale(UnityEngine::Vector3(scale, scale, scale));
  auto* spinner = root->AddComponent<VTR::PreviewSpinner*>();
  spinner->degreesPerSecond = 20.0f;  // "slowly"

  auto* shader = FindShader();
  float spacing = models.size() > 1 ? extent * 0.35f : 0.0f;
  for (size_t i = 0; i < models.size(); i++) {
    auto* child = UnityEngine::GameObject::New_ctor(StringW("Model " + models[i].hand));
    auto* t = child->get_transform().unsafePtr();
    t->SetParent(rootTransform, false);
    // Blade (+Z) points up; centre the model on the pivot.
    t->set_localRotation(UnityEngine::Quaternion::Euler(-90.0f, 0.0f, 0.0f));
    float cx = (mn[0] + mx[0]) * 0.5f, cz = (mn[2] + mx[2]) * 0.5f;
    float side = models.size() > 1 ? (i == 0 ? -spacing : spacing) : 0.0f;
    t->set_localPosition(UnityEngine::Vector3(-cx + side, -cz, 0));
    auto* filter = child->AddComponent<UnityEngine::MeshFilter*>();
    filter->set_sharedMesh(BuildMesh(models[i].mesh));
    auto* renderer = child->AddComponent<UnityEngine::MeshRenderer*>();
    if (shader != nullptr) {
      // One material per module, coloured as it will look: the material's
      // fixed colour, or the game's default saber colour when it follows it.
      auto mats = ArrayW<UnityEngine::Material*>(static_cast<il2cpp_array_size_t>(models[i].mesh.submeshes.size()));
      for (size_t s = 0; s < mats.size(); s++) {
        vtr::Color c = s < models[i].submeshColors.size() ? models[i].submeshColors[s] : vtr::Color{0.85f, 0.88f, 0.95f, 1};
        auto* material = UnityEngine::Material::New_ctor(shader);
        material->set_color(UnityEngine::Color(c.r, c.g, c.b, 1.0f));
        mats[s] = material;
      }
      renderer->set_sharedMaterials(mats);
    } else {
      Log.warn("Preview: no usable shader found; the model is not drawn");
    }
  }
}

}  // namespace VTR::Preview
