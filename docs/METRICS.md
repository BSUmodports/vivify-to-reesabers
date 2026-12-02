# Output statistics

Every figure in the Output panel is computed from the converted output (`vtr::ConversionResult`), not from guesses about the source. A figure that cannot be computed shows **N/A**.

| Figure | Definition |
|---|---|
| Shaders (converted) | Distinct ReeSabers material kinds in the generated presets: one per shader category used by model modules (lit, unlit, additive, transparent, custom) plus one per trail blending mode. |
| (map used N) | Distinct Unity shader names on the materials of the converted parts and trail. Context only. |
| Triangles | Triangles written to the generated `.glb` models (left + right when VTR made separate presets). The FPS estimate counts a shared preset twice, once per hand. |
| Polygons | Triangles with coplanar pairs that share an edge merged into quads (normals within 0.5°). Unity stores only triangles, so this is derived. Shown when the VTR fallback toggle "Show polygons" is on; no Beat Saber mod setting for this was found to follow. |
| Est. FPS impact | A heuristic, never a measurement. Assumes Quest 2 at 90 Hz (11.1 ms per frame), multiview stereo, ~1.2 M triangles per frame for the whole game, 0.02 ms per draw call, 0.12 ms per transparent trail, and 9 ms used by the rest of a typical Vivify map. Cost = triangles × 11.1/1.2 M + draws × 0.02 + trails × 0.12 (both hands). Estimated FPS = 90 if 9 ms + cost fits in 11.1 ms, else 1000 / (9 + cost). Constants live in `core/src/Metrics.cpp`. |
| Materials | Model modules written (one per material, and per spin group that material appears in). |
| Textures | Distinct images embedded in the presets (identical images are stored once). |
| Animations | Animated values found when sampling clips, and how many became spins, Time-loop drivers or UV scrolls. "none found" when the prefab has no clips. |
