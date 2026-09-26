#pragma once

#include "autotest/dump_text.h"

#include <cstdint>

namespace autotest {

// The textures of a loaded TXD slot, sorted: name, size, raster format and
// mip level count, filter and addressing.
Lines DictionaryBlock(const char* label, int32_t txdIndex);

// The texture lines of DictionaryBlock for any dictionary.
Lines TextureLines(const game::RwTexDictionary* dictionary);

}  // namespace autotest
