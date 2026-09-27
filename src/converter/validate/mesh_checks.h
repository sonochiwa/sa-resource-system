#pragma once

#include "converter/validate/glb_check.h"

namespace validate {

// Vertex data rules of format.md 3.5 for every mesh of the model: primitive
// modes, POSITION, colour storage, extra UV sets, skin influences, morph
// targets and the per-geometry vertex limit.
void CheckMeshes(const GlbCheck& glb);

// Collision nodes carry a collision object in their extras.gtasa.
bool IsCollisionNode(const GlbCheck& glb, const cgltf_node* node);

}  // namespace validate
