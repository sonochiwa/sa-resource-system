#pragma once

#include "model/gltf_document.h"
#include "object/object_tree.h"

#include <cstdint>
#include <string>
#include <vector>

namespace object {

// The Breakable plugin stream (geometry plugin 0x253F2FD) of a fragment
// mesh node (format.md 9.2): its positions in root space, texture
// coordinates, vertex colours, triangles with material indices in
// first-use order, and per material the texture name and the base colour
// factor as the plugin's colour floats. Mask names are empty. Empty on failure.
std::vector<uint8_t> BuildBreakableStream(const model::GltfDocument& document,
                                          const DataNode& breakable, std::string& error);

}  // namespace object
