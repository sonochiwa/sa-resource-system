#pragma once

#include <cstdint>
#include <string>

namespace convert {

// Collision surface names (eSurfaceType 0-178), as gtasa-extras.schema.json
// lists them. nullptr and -1 for values outside the table.
const char* SurfaceName(uint32_t surface);
int SurfaceIndex(const std::string& name);

}
