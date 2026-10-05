#pragma once

#include "converter/validate/json_schema.h"

#include <string>

namespace validate {

// The format's schema: extras.gtasa, the root node's asset data included, and
// the asset.json of texture folders.
struct Schemas {
    JsonSchema extras;
};

// Loads the schema from the RCDATA resource of the running executable.
bool LoadSchemas(Schemas& schemas, std::string& error);

}  // namespace validate
