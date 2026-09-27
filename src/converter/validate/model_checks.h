#pragma once

#include "converter/validate/glb_check.h"

#include <cstdint>

namespace validate {

// The rules of the non-vehicle asset types (format.md 6, 9): allowed roles,
// damage and tag flags of objects, weapon roles, animation clips, and the
// ped and clothing rules of ped_checks.cpp.
void CheckModelRules(const GlbCheck& glb);

// Ped skeleton (format.md 6.1) and clothing body shapes (6.2).
void CheckPed(const GlbCheck& glb);
void CheckClothing(const GlbCheck& glb);

// True for the 32 bone IDs of the stock ped skeleton.
bool IsPedBone(int32_t boneId);

}  // namespace validate
