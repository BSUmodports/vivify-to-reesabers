#pragma once
// Output preview: renders the converted geometry (not the source prefab) in
// front of the right-hand panel and spins it slowly. Touches no gameplay or
// saber state.

#include <vector>

#include "UnityEngine/MonoBehaviour.hpp"
#include "UnityEngine/Transform.hpp"
#include "custom-types/shared/macros.hpp"
#include "vtr/Converter.hpp"

DECLARE_CLASS_CODEGEN(VTR, PreviewSpinner, UnityEngine::MonoBehaviour) {
  DECLARE_INSTANCE_FIELD(float, degreesPerSecond);
  DECLARE_INSTANCE_METHOD(void, Update);
  DECLARE_DEFAULT_CTOR();
};

namespace VTR::Preview {

// Replaces the preview under `anchor` with the given converted models.
void Show(UnityEngine::Transform* anchor, std::vector<vtr::PreviewModel> const& models);
void Clear();
void SetVisible(bool visible);

}  // namespace VTR::Preview
