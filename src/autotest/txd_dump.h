#pragma once

#include "autotest/dump_text.h"

#include <cstdint>

namespace autotest {

// The textures of a loaded TXD slot in the order of the dictionary's list (a
// remap dictionary lends its first one): name, size, raster format, mip level
// count, filter and addressing, and a hash of the texel data; then each
// parent dictionary the engine searches after it, "parent <slot>: N textures".
Lines DictionaryBlock(const char* label, int32_t txdIndex);

// The texture lines of DictionaryBlock for any dictionary.
Lines TextureLines(const game::RwTexDictionary* dictionary);

// "txd users <ids>": the models whose materials can find a texture of the
// slot, those that use it or a dictionary below it in the parent chain
// (TxdStoreFindCB), a hundred IDs per line to stay within a log line.
Lines TxdUsersLines(int32_t slot);

}  // namespace autotest
