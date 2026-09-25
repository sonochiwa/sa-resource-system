#pragma once

#include "game/rw_types.h"
#include "model/gltf_document.h"

#include <string>

namespace texture {

// Builds the model's texture dictionary from the images embedded in the glb
// and the loose PNG files of the asset directory, named as format.md section
// 10 says. URI images are shared textures and resolve elsewhere.
game::RwTexDictionary* BuildDictionary(const model::GltfDocument& document,
                                       const std::wstring& assetDirectory);

}  // namespace texture
