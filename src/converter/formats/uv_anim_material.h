#pragma once

#include "converter/formats/byte_reader.h"

#include <cstdint>
#include <string>
#include <vector>

// UV Animation material plugin (0x135): which animations of the current UV
// animation dictionary a material plays, one per set bit of an eight-bit
// slot mask.
namespace formats {

struct UvAnimSlot {
    uint32_t slot = 0;
    std::string name;
};

// data is the plugin payload: a Struct chunk with the mask and the names.
ParseStatus ParseUvAnimMaterial(ByteSpan data, std::vector<UvAnimSlot>& slots);

}
