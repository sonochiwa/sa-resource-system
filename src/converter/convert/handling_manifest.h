#pragma once

#include "converter/convert/handling_definition.h"
#include "converter/json_writer.h"

#include <string>

namespace convert {

// Writes the manifest's "handling" object: the car columns under the
// asset.schema.json names, plus boat, bike and flying blocks when present.
bool WriteHandlingManifest(JsonWriter& json, const HandlingDefinition& handling,
                           std::string& error);

}
