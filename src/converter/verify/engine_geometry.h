#pragma once

#include "converter/verify/engine_state.h"
#include "converter/verify/state_compare.h"

#include <cstddef>
#include <string>
#include <vector>

// The geometry half of the engine comparison (engine_compare.h).
namespace verify {

// Compares one atomic's geometry exactly: the vertex bits, the mesh header
// (strips or lists, mesh order, indices), the material list and the skin.
// `where` starts every line of the report.
void CompareEngineGeometry(const std::string& where, const EngineGeometry& reference,
                           const EngineGeometry& converted, CompareReport& report);

// "[a, b, c]".
std::string JoinedNames(const std::vector<std::string>& names);

// The values with nine significant digits, separated by spaces.
std::string FloatText(const float* values, size_t count);

}
