#pragma once

#include "model/transform.h"

// Collision spheres and boxes placed by their node (format.md 11). The
// engine's spheres have one radius and its boxes are aligned with the model
// axes, so a node may scale a sphere evenly and a box along the model axes.
namespace collision {

// The centre is the node's origin and the radius takes the node's scale.
// False when the scale differs between the axes; the sphere then takes the
// largest, so it holds the scaled one.
bool PlaceSphere(const model::Mat4& world, float radius, model::Vec3& centre, float& placed);

// size is the full extent along the node's axes, centred on the node's
// origin. False when the node's axes do not lie along the model axes (any
// scale, mirroring or turn by right angles does); the box then holds the
// turned one.
bool PlaceBox(const model::Mat4& world, const model::Vec3& size, model::Vec3& min,
              model::Vec3& max);

}  // namespace collision
