#pragma once

#include "converter/validate/glb_check.h"
#include "converter/validate/validate_input.h"

#include <cstddef>

namespace validate {

// The cutscene data folders of the target layers (format.md 2.2:
// cutscene/<name>/<name>.cut and .dat, the animations in the library
// anims/<name>): file names the cutscene manager can find, a definition the
// game's parser reads, and the files a playable cutscene needs. Returns the
// number of cutscenes checked.
size_t CheckCutsceneData(const CheckContext& context, const ValidationInput& input);

// A clump loaded by name (format.md 6.4): the loader's frame, hierarchy and
// skin steps (cutscene/clump_plan.cpp) over the glb.
void CheckNamedClump(const GlbCheck& glb);

}  // namespace validate
