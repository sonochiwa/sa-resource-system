#pragma once

#include "model/extras.h"
#include "model/gltf_document.h"
#include "model/material_builder.h"
#include "texture/txd_builder.h"

#include <functional>
#include <string>
#include <vector>

namespace vehicle {

// Realises the vehicle material keys the way the stock vehicle code
// recognises them (format.md 7.5): magic colours for paint and lamps, the
// shared vehiclelights128, carplate, carpback and vehiclegrunge256 textures,
// the remap prefix of paintjob placeholders and env texture names that match
// the env map mode. SetClump and SetEditableMaterials then do the rest.
void ApplyVehicleConventions(const model::MaterialExtras& extras, model::MaterialSpec& spec);

// The renamed copies the model's dictionary needs for the names
// ApplyVehicleConventions binds: remap-prefixed placeholders, env textures
// renamed to match their mode and the white wave env texture. Names the
// engine finds elsewhere first need no copy.
std::vector<texture::TextureCopy> ConventionCopies(
    const model::GltfDocument& document,
    const std::function<bool(const std::string&)>& providedElsewhere);

}  // namespace vehicle
