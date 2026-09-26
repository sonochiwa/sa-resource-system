#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace gltf {

// A glb file: the 12-byte header, the JSON chunk padded with spaces and,
// when there is binary data, the BIN chunk padded with zeros.
std::vector<uint8_t> BuildGlbContainer(const std::string& json,
                                       const std::vector<uint8_t>& binary);

}
