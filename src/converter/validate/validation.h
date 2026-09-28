#pragma once

#include "converter/validate/report.h"
#include "converter/validate/schemas.h"
#include "converter/validate/validate_input.h"

#include <cstddef>

namespace validate {

// Checks every asset and cutscene data folder of the input's target layers,
// then runs the loader's registry over all layers and adds its verdict on the
// target assets: model names, IDs, IDE lines, basedOn and handling names.
// Returns the number of
// assets checked.
size_t Validate(const ValidationInput& input, const Schemas& schemas, Report& report);

}  // namespace validate
