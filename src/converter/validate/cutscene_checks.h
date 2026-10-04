#pragma once

#include "converter/validate/glb_check.h"
#include "converter/validate/validate_input.h"

#include <cstddef>
#include <vector>

namespace validate {

// The cutscene data folders of the target layers (format.md 2.2:
// cutscene/<name>/<name>.cut and .dat, the animations in the library
// anims/<name>): file names the cutscene manager can find, a definition the
// game's parser reads, and the files a playable cutscene needs. Returns the
// number of cutscenes checked.
size_t CheckCutsceneData(const CheckContext& context, const ValidationInput& input);

// Role breakable nodes of a clump model, which the game never breaks: a
// warning on each.
void WarnIgnoredBreakables(const GlbCheck& glb, const std::vector<const cgltf_node*>& nodes);

// A clump loaded by name (format.md 9.3): the loader's frame, hierarchy and
// skin steps (cutscene/clump_plan.cpp) over the glb, with a note on each node
// the loader reads as a joint's mesh and a warning on each breakable node it
// ignores.
void CheckNamedClump(const GlbCheck& glb);

}  // namespace validate
