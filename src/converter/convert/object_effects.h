#pragma once

#include "converter/formats/effect2d.h"
#include "converter/gltf/gltf_document.h"

#include <string>
#include <vector>

namespace convert {

// Adds every 2dfx entry of a geometry below the model root in stream order:
// lights as KHR_lights_punctual nodes with corona extras, the other types as
// empty nodes with extras.gtasa.effect (format.md 10). Offsets that the
// format stores relative to the effect position are written with the
// digits that give the stored value back when added in double precision.
void BuildObjectEffects(gltf::Document& document, const std::vector<formats::Effect2d>& effects,
                        int rootNode, const std::string& where, std::vector<std::string>& notes);

}
