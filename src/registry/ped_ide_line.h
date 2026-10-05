#pragma once

#include "core/json.h"

#include <string>

namespace registry {

// peds.ide columns 4-14 from a ped's data (format.md 4).
bool BuildPedTail(const core::JsonValue& data, std::string& tail, std::string& error);

}  // namespace registry
