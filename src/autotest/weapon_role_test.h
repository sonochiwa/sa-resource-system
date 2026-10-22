#pragma once

#include "game/rw_types.h"

namespace autotest {

bool CreateWeaponRoleTestHooks();
game::RwFrame* WeaponRoleFrame(game::RpClump* clump, const char* name);
float WeaponRolePoseDelta(const game::RwMatrix& left, const game::RwMatrix& right);

}  // namespace autotest
