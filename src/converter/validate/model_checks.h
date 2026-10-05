#pragma once

#include "converter/validate/glb_check.h"

#include <cstdint>

namespace validate {

// The rules of the non-vehicle asset types (format.md 8, 9): allowed roles,
// damage and tag flags of objects, weapon roles, animation clips, and the
// ped and clothing rules of ped_checks.cpp.
void CheckModelRules(const GlbCheck& glb);

// Ped skeleton (format.md 8.1) and clothing body shapes (8.2).
void CheckPed(const GlbCheck& glb);
void CheckClothing(const GlbCheck& glb);

}  // namespace validate
