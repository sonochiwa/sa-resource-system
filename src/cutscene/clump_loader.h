#pragma once

#include "game/rw_types.h"
#include "model/clump_record.h"
#include "model/gltf_document.h"

#include <string>

namespace cutscene {

// Plans the clump of a clump glb (clump_plan.h): frames with their names and
// HAnim data, one atomic per mesh node with its materials (paint and lamp
// magic colours and texture names restored as a DFF stores them), skin and
// pipeline. False with the reason on failure.
bool PlanNamedClump(const model::GltfDocument& document, model::ClumpRecord& record,
                    std::string& error);

// Plans the clump and builds it with the game's own RenderWare functions.
// Textures resolve in the model's own dictionary, which the streaming code
// makes current first. nullptr with the reason on failure.
game::RpClump* BuildNamedClump(const model::GltfDocument& document, std::string& error);

}  // namespace cutscene
