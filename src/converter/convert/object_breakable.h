#pragma once

#include "converter/convert/material_builder.h"
#include "converter/convert/texture_binder.h"
#include "converter/formats/breakable.h"
#include "converter/gltf/gltf_document.h"

#include <string>
#include <vector>

namespace convert {

// Adds the Breakable plugin's fragment mesh as a node with role breakable
// below parentNode (format.md 6.4): positions, texture coordinates and
// vertex colours (linear u16), one primitive per fragment material. The
// material colour floats become the base colour factor, the texture its
// base colour texture sampled as the dictionary stores it.
bool BuildBreakable(gltf::Document& document, MaterialBuilder& materials,
                    const TextureBinder& textures, const formats::Breakable& breakable,
                    int parentNode, const std::string& where, std::vector<std::string>& notes,
                    std::string& error);

}
