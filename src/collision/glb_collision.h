#pragma once

#include "collision/col_entry.h"
#include "model/gltf_document.h"

#include <string>

namespace collision {

// Reads the collision of a world object glb (format.md 8): spheres and boxes
// from their nodes, the collision and shadow meshes from their triangles
// with each primitive's collision material, all relative to the root in GTA
// axes, and the root's collisionBounds, or bounds around the shapes without
// them. False with a reason when a shape cannot be expressed as COL data.
bool ReadGlbCollision(const model::GltfDocument& document, Model& model, std::string& error);

}  // namespace collision
