#pragma once

#include "converter/convert/clothes_model.h"
#include "converter/convert/material_builder.h"
#include "converter/gltf/gltf_document.h"

#include <string>
#include <vector>

// The glTF form of a clothes item (format.md 6.2).
namespace convert {
// Adds the item to the document: a root, the joints of the normal clump, one
// skin and three skinned mesh nodes marked bodyShape. All three meshes hold
// the vanilla vertices in vanilla order with a _VERTEX_ID attribute, and
// share the index buffers of normal's triangles.
bool BuildClothesScene(const ClothesModel& model, const std::string& item,
                       MaterialBuilder& materials, gltf::Document& document,
                       std::vector<std::string>& notes, std::string& error);

}
