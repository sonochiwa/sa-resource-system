#pragma once

#include "core/patch.h"

namespace game {

// FxManager_c::LoadFxProject: open the project after loading the derived
// effectsPC.txd dictionary. Keep the project name used to derive it unchanged.
inline constexpr auto kEffectsProjectOpenCall = core::Site(
    "LoadFxProject: open project", 0x5C24B1, "\xE8\x8A\x8D\xEE\xFF");

}  // namespace game
