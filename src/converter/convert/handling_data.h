#pragma once

#include "converter/convert/handling_definition.h"
#include "converter/json_writer.h"

#include <string>

namespace convert {

// Writes the vehicle data's "handling" object: the car columns under the
// gtasa-extras.schema.json names, plus boat, bike and flying blocks when
// present.
bool WriteHandlingData(JsonWriter& json, const HandlingDefinition& handling, std::string& error);

}
