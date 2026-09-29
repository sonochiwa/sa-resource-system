#pragma once

#include "autotest/dump_text.h"

namespace autotest {

// A model's CColModel: exact bounds and flags, the collision data flags and
// counts, every sphere and box with its exact floats and four surface bytes,
// and every face and shadow face with its compressed corner coordinates,
// material and lighting, in the order the collision data holds them. Flag
// bits no loader writes are left out (game/debug_addresses.h).
Lines CollisionBlock(const uint8_t* colModel);

}  // namespace autotest
