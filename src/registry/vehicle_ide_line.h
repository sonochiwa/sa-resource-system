#pragma once

#include "core/json.h"
#include "registry/ide_lines.h"

#include <string>

namespace registry {

// vehicles.ide cars columns 4-15 from a vehicle manifest (format.md 14.1).
bool BuildVehicleTail(const core::JsonValue& manifest, const IdLookup& lookup, std::string& tail,
                      std::string& error);

}  // namespace registry
