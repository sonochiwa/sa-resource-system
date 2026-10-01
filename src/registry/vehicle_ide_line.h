#pragma once

#include "core/json.h"
#include "registry/ide_lines.h"

#include <string>

namespace registry {

// vehicles.ide cars columns 4-15 from a vehicle manifest (format.md 14.1).
// The handling column of a vehicle whose manifest names no handling.cfg line,
// until the registry picks one.
constexpr char kNoHandlingName[] = "-";

bool BuildVehicleTail(const core::JsonValue& manifest, const IdLookup& lookup, std::string& tail,
                      std::string& error);

// The IDE column of a game name: 1-7 characters, each space written as _.
// The IDE line splits its columns at spaces, CFileLoader::LoadLine
// (0x536F80) turns commas and control characters into spaces, and
// CFileLoader::LoadVehicleObject (0x5B6F30) turns every _ of the game name
// into a space, so a space comes back as written and a comma or control
// character cannot be carried. False with error otherwise.
bool IdeGameName(const std::string& gameName, std::string& column, std::string& error);

}  // namespace registry
