#pragma once

#include "core/json.h"

#include <string>

namespace registry {

// peds.ide columns 4-14 from a ped manifest (format.md 14.1).
bool BuildPedTail(const core::JsonValue& manifest, std::string& tail, std::string& error);

}  // namespace registry
