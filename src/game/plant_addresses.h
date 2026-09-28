#pragma once

#include "core/patch.h"

// CPlantMgr's grass model loader (companion of game/addresses.h). The loader
// at 0x5DD220 (arguments in registers) formats "models\grass\<file>" for
// each grass DFF, opens it, finds the clump chunk, reads the clump and keeps
// a copy of its first atomic.
namespace game {

// call RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, path).
inline constexpr auto kPlantStreamOpen =
    core::Site("CPlantMgr model loader: call RwStreamOpen", 0x5DD272, "\xE8\x79\xFC\x20\x00");
// call RpClumpStreamRead(stream).
inline constexpr auto kPlantClumpRead =
    core::Site("CPlantMgr model loader: call RpClumpStreamRead", 0x5DD292, "\xE8\x89\xE1\x16\x00");

}  // namespace game
