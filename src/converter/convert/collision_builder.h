#pragma once

#include "converter/formats/collision.h"
#include "converter/gltf/gltf_document.h"
#include "converter/json_writer.h"

#include <string>
#include <vector>

namespace convert {

// Adds a collision model as nodes below the model root: an empty node per
// sphere and box, a mesh node for the faces and one for the COL3 shadow
// faces, with collision materials per surface and lighting.
bool BuildCollision(gltf::Document& document, const formats::ColModel& collision, int rootNode,
                    std::vector<std::string>& notes, std::string& error);

// The root's collisionBounds object (vanilla bounds, GTA axes).
void WriteCollisionBounds(JsonWriter& json, const formats::ColModel& collision);

}
