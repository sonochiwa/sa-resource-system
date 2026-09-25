#pragma once

#include "converter/formats/effect2d.h"
#include "converter/gltf/gltf_document.h"

#include <string>
#include <vector>

namespace convert {

// Adds a geometry's 2dfx light entries as KHR_lights_punctual nodes with
// corona extras below the model root. The engine reads vehicle effects in
// vehicle space, so positions are written relative to the root unchanged.
// Other effect types are listed in notes.
void BuildEffects(gltf::Document& document, const std::vector<formats::Effect2d>& effects,
                  int rootNode, const std::string& where, std::vector<std::string>& notes);

}
