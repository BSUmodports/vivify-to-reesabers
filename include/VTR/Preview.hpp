#pragma once
// Output preview (0.1.0, rebuilt): the converted saber is drawn on the CPU by
// vtr::render into an image shown in a normal UI image on the right panel,
// turning slowly. Nothing is created in the game world: no GameObjects,
// meshes, materials or custom components (the earlier in-world preview was
// the one step every crashing model conversion had in common).

#include <vector>

#include "HMUI/ImageView.hpp"
#include "vtr/Converter.hpp"

namespace VTR::Preview {

void Attach(HMUI::ImageView* image);  // the UI image to draw into
void Show(std::vector<vtr::PreviewModel> const& models);
void Clear();
void SetVisible(bool visible);

}  // namespace VTR::Preview
