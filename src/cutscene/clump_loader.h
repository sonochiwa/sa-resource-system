#pragma once

#include "game/rw_types.h"
#include "model/gltf_document.h"

#include <string>

namespace cutscene {

// Builds the clump of a clump glb (clump_plan.h) with the game's own
// RenderWare functions: frames with their names and HAnim data, one atomic
// per mesh node with its materials (paint and lamp magic colours and texture
// names restored as a DFF stores them), skin and pipeline. Textures resolve
// in the model's own dictionary, which the streaming code makes current
// first. nullptr with the reason on failure.
game::RpClump* BuildNamedClump(const model::GltfDocument& document, std::string& error);

}  // namespace cutscene
