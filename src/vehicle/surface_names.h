#pragma once

#include <string>

namespace vehicle {

// eSurfaceType of a surfinfo.dat surface name (format.md 11), or -1.
int SurfaceIndex(const std::string& name);

}  // namespace vehicle
