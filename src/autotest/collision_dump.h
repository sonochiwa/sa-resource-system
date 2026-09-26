#pragma once

#include "autotest/dump_text.h"

namespace autotest {

// A model's CColModel: bounds, the collision data flags and counts, every
// sphere and box with its four surface bytes, and every face and shadow face
// with its compressed corner coordinates, material and lighting. Shapes and
// faces are sorted and each face starts at its smallest corner, so the order
// in which a loader wrote them does not show.
Lines CollisionBlock(const uint8_t* colModel);

}  // namespace autotest
