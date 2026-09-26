#pragma once

#include "converter/convert/dff_model.h"
#include "converter/convert/frame_plan.h"
#include "converter/convert/texture_library.h"
#include "converter/verify/model_state.h"

#include <vector>

namespace verify {

// Describes the vanilla model as the loader should rebuild it: the vanilla
// frames with the roles the converter reads from their names, under the
// format's frame rules (collapsed frames at identity, as the engine
// discards their transforms), geometry and materials as stored, and the
// textures the materials resolve to, vehicle.txd first. Explanations list
// every vanilla frame whose name or parent the frame rules change.
void BuildReferenceState(const convert::SourceModel& model,
                         const std::vector<convert::FramePlan>& plans,
                         convert::VehicleClass vehicleClass, const std::string& modelName,
                         const convert::TextureDictionary& shared,
                         const convert::TextureDictionary& modelTextures, ModelState& state,
                         std::vector<std::string>& explanations);

// A vanilla TXD texture as the engine holds it: the TXD's filter and
// addressing, raster format and mip levels, alpha and pixels.
TextureState DescribeTexture(const convert::TextureImage& image);

}
