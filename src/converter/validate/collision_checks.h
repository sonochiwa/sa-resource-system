#pragma once

#include "converter/validate/glb_check.h"

namespace validate {

// Collision nodes (format.md 11): mesh shapes need a mesh whose primitives
// all use collision materials and whose vertices lie within 255.99 m of the
// root; spheres and boxes are empty nodes, boxes axis-aligned.
void CheckCollision(const GlbCheck& glb);

// Runs the loader's compiler (collision::BuildModel and WriteCol3) on a world
// object's collision; what it rejects makes the object fall back to the next
// lower layer's collision, or have none (format.md 11).
void CheckWorldObjectCollision(const GlbCheck& glb);

// 2dfx nodes (format.md 10): a corona needs a KHR light on its node, a light
// without corona is ignored, effect and box nodes ignore rotation and scale.
void CheckEffects(const GlbCheck& glb);

// Number of collision nodes in the model.
size_t CountCollisionNodes(const GlbCheck& glb);

}  // namespace validate
