#pragma once

#include "converter/gltf/gltf_document.h"

#include <string>

namespace gltf {

// Adds the textures array to the JSON cgltf wrote for the document, since
// cgltf's writer has no MSFT_texture_dds (format.md 13.1): every texture of
// the document in order, each naming its image's DDS, then a texture for
// each image with a DDS that no texture uses. MSFT_texture_dds joins
// extensionsUsed. False when the JSON has no closing brace.
bool AddTextureArray(const Document& document, std::string& json, std::string& error);

}
