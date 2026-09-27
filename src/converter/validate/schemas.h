#pragma once

#include "converter/validate/json_schema.h"

#include <string>

namespace validate {

// The format's schemas: asset.json and extras.gtasa.
struct Schemas {
    JsonSchema asset;
    JsonSchema extras;
};

// Loads both schemas from the RCDATA resources of the running executable.
bool LoadSchemas(Schemas& schemas, std::string& error);

}  // namespace validate
