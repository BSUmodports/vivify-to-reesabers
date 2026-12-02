#pragma once
// Samples a saber prefab's animation clips (VTR 0.1.0). Main thread only.
//
// Safety: map content is never instantiated. VTR builds its own hierarchy of
// empty GameObjects with the prefab's node names and rest pose (plus bare
// renderers where the prefab has them, so material curves have a target),
// plays each clip onto it with AnimationClip.SampleAnimation, records what
// moved, and destroys it again.

#include <vector>

#include "UnityEngine/GameObject.hpp"
#include "UnityEngine/Transform.hpp"
#include "vtr/SaberSource.hpp"

namespace VTR {

void SampleAnimations(UnityEngine::GameObject* prefab, std::vector<UnityEngine::Transform*> const& nodes,
                      vtr::HandSource& hand, vtr::Report& report);

}  // namespace VTR
