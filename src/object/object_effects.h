#pragma once

#include "object/object_tree.h"

#include <cstdint>
#include <vector>

namespace object {

// The 2dfx plugin stream (geometry plugin 0x253F2F8) of every effect and
// corona node in tree order (format.md 10): positions relative to the root,
// light colours back to sRGB bytes, offsets the format stores relative to
// the effect position added back in double precision, each payload laid
// out as the game's own reader expects it. Empty when there are none.
std::vector<uint8_t> BuildEffectStream(const std::vector<DataNode>& effects);

}  // namespace object
