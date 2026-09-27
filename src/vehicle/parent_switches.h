#pragma once

#include <cstdint>

// The model switches that must see a new vehicle's parent while the rest of
// their function keeps the vehicle's own model (game/parent_addresses.h):
// each load of the model ID calls plugin code that maps it.
namespace vehicle {

using ModelMap = int32_t (*)(int32_t modelId);

// Compares every switch site with the running image; all or none.
bool VerifySwitchSites();

// Patches the switch sites to read their model through `map`.
bool PatchSwitchSites(ModelMap map);

}  // namespace vehicle
