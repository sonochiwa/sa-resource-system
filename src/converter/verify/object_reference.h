#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/object_catalog.h"
#include "converter/convert/texture_library.h"
#include "converter/formats/collision.h"
#include "converter/verify/object_state.h"

#include <string>
#include <vector>

namespace verify {

// Describes the vanilla model as the engine holds it after loading the DFF:
// for objs and tobj the atomic and the damaged atomic that LoadAtomicFile
// keeps, with their geometry in its own space, for clump models the frame
// tree with its atomics; the 2dfx the engine reads, the breakable fragment
// meshes, UV animations, the tag layer material, the collision the engine
// binds and the textures the materials resolve to (textures holds every
// texture the model references from its own dictionaries, vehicleTextures
// those vehicle.txd gives it). Explanations list vanilla data the format
// drops on purpose.
void BuildObjectReference(const convert::SourceModel& model,
                          const convert::ModelDefinition& definition,
                          const formats::ColModel* collision,
                          const convert::TextureDictionary& textures,
                          const convert::TextureDictionary& vehicleTextures, ObjectState& state,
                          std::vector<std::string>& explanations);

// Shared with the glb side: one line per breakable triangle.
std::string BreakableTriangleKey(const std::string& owner,
                                 const std::array<std::array<float, 3>, 3>& positions,
                                 const std::array<std::array<float, 2>, 3>& texCoords,
                                 const std::array<std::array<uint8_t, 4>, 3>& colours,
                                 const std::string& texture, const std::array<uint8_t, 3>& colour);

}
