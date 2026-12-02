#include "VTR/AnimationSampler.hpp"

#include <algorithm>
#include <cmath>

#include "UnityEngine/AnimationClip.hpp"
#include "UnityEngine/Animation.hpp"
#include "UnityEngine/Animator.hpp"
#include "UnityEngine/Color.hpp"
#include "UnityEngine/Component.hpp"
#include "UnityEngine/MaterialPropertyBlock.hpp"
#include "UnityEngine/MeshRenderer.hpp"
#include "UnityEngine/Object.hpp"
#include "UnityEngine/Quaternion.hpp"
#include "UnityEngine/Renderer.hpp"
#include "UnityEngine/RuntimeAnimatorController.hpp"
#include "UnityEngine/Shader.hpp"
#include "UnityEngine/SkinnedMeshRenderer.hpp"
#include "UnityEngine/Vector3.hpp"
#include "UnityEngine/Vector4.hpp"
#include "VTR/Common.hpp"
#include "VTR/Trace.hpp"
#include "beatsaber-hook/shared/utils/il2cpp-utils.hpp"

namespace VTR {

namespace {

constexpr size_t kMaxClips = 8;
constexpr int kMaxSamples = 241;  // 8 s at 30 samples per second

using Q = std::array<float, 4>;
using V = std::array<float, 3>;

Q Mul(Q a, Q b) {
  return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
          a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}

V Rotate(Q q, V v) {
  Q p{v[0], v[1], v[2], 0};
  Q r = Mul(Mul(q, p), Q{-q[0], -q[1], -q[2], q[3]});
  return {r[0], r[1], r[2]};
}

struct Pose {
  V pos{0, 0, 0};
  Q rot{0, 0, 0, 1};
  V scale{1, 1, 1};
};

template <typename T>
T* Cast(UnityEngine::Object const* o) {
  return il2cpp_utils::try_cast<T>(const_cast<UnityEngine::Object*>(o)).value_or(nullptr);
}

std::string LastSegment(std::string const& path, std::string const& fallback) {
  if (path.empty()) return fallback;
  auto slash = path.rfind('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

}  // namespace

void SampleAnimations(UnityEngine::GameObject* prefab, std::vector<UnityEngine::Transform*> const& nodes,
                      vtr::HandSource& hand, vtr::Report& report) {
  if (prefab == nullptr || nodes.empty() || nodes.size() != hand.nodes.size()) return;
  auto indexOf = [&](UnityEngine::Transform* t) {
    auto it = std::find(nodes.begin(), nodes.end(), t);
    return it == nodes.end() ? -1 : static_cast<int>(it - nodes.begin());
  };

  // 1. Clips on Animator and legacy Animation components.
  struct Found {
    UnityEngine::AnimationClip* clip;
    int owner;
    char const* source;
  };
  std::vector<Found> found;
  auto addClip = [&](UnityEngine::AnimationClip* clip, int owner, char const* source) {
    if (clip == nullptr || owner < 0) return;
    for (auto const& f : found)
      if (f.clip == clip && f.owner == owner) return;
    if (found.size() >= kMaxClips) {
      report.Warn("animation.limit", hand.assetPath, "more than 8 animation clips; the rest were not read");
      return;
    }
    found.push_back({clip, owner, source});
  };
  for (auto const& c : prefab->GetComponentsInChildren(csTypeOf(UnityEngine::Animator*), true)) {
    auto* animator = Cast<UnityEngine::Animator>(c.unsafePtr());
    if (animator == nullptr) continue;
    auto controller = animator->get_runtimeAnimatorController();
    if (!controller) continue;
    int owner = indexOf(animator->get_transform().unsafePtr());
    if (auto clips = controller->get_animationClips())
      for (auto const& clip : clips) addClip(const_cast<UnityEngine::AnimationClip*>(clip.unsafePtr()), owner, "Animator");
  }
  for (auto const& c : prefab->GetComponentsInChildren(csTypeOf(UnityEngine::Animation*), true)) {
    auto* animation = Cast<UnityEngine::Animation>(c.unsafePtr());
    if (animation == nullptr) continue;
    addClip(const_cast<UnityEngine::AnimationClip*>(animation->get_clip().unsafePtr()), indexOf(animation->get_transform().unsafePtr()), "Animation");
  }
  if (found.empty()) return;

  // 2. VTR's own empty copy of the hierarchy, in rest pose.
  std::vector<UnityEngine::GameObject*> skel(nodes.size(), nullptr);
  std::vector<UnityEngine::Renderer*> skelRenderers(nodes.size(), nullptr);
  std::vector<std::vector<std::string>> trackedProps(nodes.size());
  for (size_t i = 0; i < nodes.size(); i++) {
    auto const& n = hand.nodes[i];
    auto* go = UnityEngine::GameObject::New_ctor(StringW(LastSegment(n.path, static_cast<std::string>(prefab->get_name()))));
    skel[i] = go;
    auto* t = go->get_transform().unsafePtr();
    if (n.parent >= 0 && static_cast<size_t>(n.parent) < i) t->SetParent(skel[n.parent]->get_transform().unsafePtr(), false);
    t->set_localPosition(UnityEngine::Vector3(n.position[0], n.position[1], n.position[2]));
    t->set_localRotation(UnityEngine::Quaternion(n.rotation[0], n.rotation[1], n.rotation[2], n.rotation[3]));
    t->set_localScale(UnityEngine::Vector3(n.scale[0], n.scale[1], n.scale[2]));
  }
  // Bare renderers (no mesh, so nothing draws) where the prefab renders, so
  // material curves bind; record which colour/tiling values to read back.
  for (auto const& part : hand.parts) {
    if (part.node < 0 || static_cast<size_t>(part.node) >= nodes.size() || skelRenderers[part.node] != nullptr) continue;
    auto added = part.skinned ? skel[part.node]->AddComponent(csTypeOf(UnityEngine::SkinnedMeshRenderer*))
                              : skel[part.node]->AddComponent(csTypeOf(UnityEngine::MeshRenderer*));
    skelRenderers[part.node] = Cast<UnityEngine::Renderer>(added.unsafePtr());
    for (int m : part.materialIndices) {
      if (m < 0 || static_cast<size_t>(m) >= hand.materials.size()) continue;
      for (auto const& [name, c] : hand.materials[m].colors) trackedProps[part.node].push_back(name);
      for (auto const& t : hand.materials[m].textures) trackedProps[part.node].push_back(t.property + "_ST");
    }
    auto& props = trackedProps[part.node];
    std::sort(props.begin(), props.end());
    props.erase(std::unique(props.begin(), props.end()), props.end());
  }

  // 3. Sample each clip and keep what moved.
  auto* block = UnityEngine::MaterialPropertyBlock::New_ctor();
  for (auto const& f : found) {
    std::string clipName = static_cast<std::string>(f.clip->get_name());
    Trace::Step("sample clip " + clipName);
    vtr::AnimationClipInfo info;
    info.name = clipName;
    info.source = f.source;
    info.ownerNode = f.owner;
    info.length = f.clip->get_length();
    info.frameRate = f.clip->get_frameRate();
    info.looping = f.clip->get_isLooping();
    int samples = std::clamp(static_cast<int>(std::ceil(info.length * 30.0f)) + 1, 2, kMaxSamples);
    if (info.length > (kMaxSamples - 1) / 30.0f)
      report.Property("animation", hand.assetPath + " clip '" + clipName + "'", vtr::PropertyStatus::Approximated,
                      "longer than 8 s; sampled less densely");
    std::vector<vtr::NodeTrack> tracks(nodes.size());
    std::vector<std::vector<vtr::MaterialTrack>> mats(nodes.size());
    for (size_t i = 0; i < nodes.size(); i++) {
      tracks[i].node = static_cast<int>(i);
      for (auto const& p : trackedProps[i]) mats[i].push_back({static_cast<int>(i), p, {}});
    }
    for (int s = 0; s < samples; s++) {
      float time = info.length * static_cast<float>(s) / static_cast<float>(samples - 1);
      info.times.push_back(time);
      f.clip->SampleAnimation(skel[f.owner], time);
      std::vector<Pose> world(nodes.size());
      for (size_t i = 0; i < nodes.size(); i++) {
        auto* t = skel[i]->get_transform().unsafePtr();
        auto lp = t->get_localPosition();
        auto lr = t->get_localRotation();
        auto ls = t->get_localScale();
        Pose local{{lp.x, lp.y, lp.z}, {lr.x, lr.y, lr.z, lr.w}, {ls.x, ls.y, ls.z}};
        int parent = hand.nodes[i].parent;
        if (parent >= 0 && static_cast<size_t>(parent) < i) {
          Pose const& pp = world[parent];
          V scaled{pp.scale[0] * local.pos[0], pp.scale[1] * local.pos[1], pp.scale[2] * local.pos[2]};
          V r = Rotate(pp.rot, scaled);
          world[i].pos = {pp.pos[0] + r[0], pp.pos[1] + r[1], pp.pos[2] + r[2]};
          world[i].rot = Mul(pp.rot, local.rot);
        } else {
          world[i].pos = local.pos;
          world[i].rot = local.rot;
        }
        world[i].scale = local.scale;
        tracks[i].position.push_back(world[i].pos);
        tracks[i].rotation.push_back(world[i].rot);
        tracks[i].scale.push_back(local.scale);
        if (skelRenderers[i] != nullptr && !mats[i].empty()) {
          block->Clear();
          skelRenderers[i]->GetPropertyBlock(block);
          for (auto& m : mats[i]) {
            int id = UnityEngine::Shader::PropertyToID(m.property);
            bool isST = m.property.size() > 3 && m.property.compare(m.property.size() - 3, 3, "_ST") == 0;
            if (isST) {
              auto v = block->GetVector(id);
              m.values.push_back({v.x, v.y, v.z, v.w});
            } else {
              auto c = block->GetColor(id);
              m.values.push_back({c.r, c.g, c.b, c.a});
            }
          }
        }
      }
    }
    auto moved = [](auto const& list) {
      for (auto const& a : list)
        for (size_t k = 0; k < a.size(); k++)
          if (std::fabs(a[k] - list.front()[k]) > 1e-5f) return true;
      return false;
    };
    for (auto& t : tracks)
      if (moved(t.position) || moved(t.rotation) || moved(t.scale)) info.nodes.push_back(std::move(t));
    for (auto& list : mats)
      for (auto& m : list) {
        bool set = false;  // an unset property-block value reads as all zeros
        for (auto const& v : m.values) set |= v[0] != 0 || v[1] != 0 || v[2] != 0 || v[3] != 0;
        if (set && moved(m.values)) info.materials.push_back(std::move(m));
      }
    Log.info("animation clip {}: {} s, {} samples, {} moving nodes, {} material values", clipName, info.length,
             samples, info.nodes.size(), info.materials.size());
    hand.clips.push_back(std::move(info));
  }

  // 4. Remove VTR's hierarchy.
  UnityEngine::Object::Destroy(skel[0]);
  for (size_t i = 1; i < skel.size(); i++)
    if (hand.nodes[i].parent < 0) UnityEngine::Object::Destroy(skel[i]);
}

}  // namespace VTR
