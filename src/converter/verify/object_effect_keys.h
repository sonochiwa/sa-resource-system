#pragma once

#include "converter/formats/effect2d.h"

#include <string>

// Canonical text of a 2dfx entry as the engine stores it (C2dEffect): the
// type, the position and every field, integers as integers, floats with all
// their digits, every road sign line slot and whether the optional light
// direction and entry times are stored. The vanilla side reads the plugin
// chunk; the glb side reads the entry the loader writes, so equal text
// means the loader rebuilds the vanilla entry exactly.
namespace verify {

std::string EffectKey(const formats::Effect2d& effect);

}
