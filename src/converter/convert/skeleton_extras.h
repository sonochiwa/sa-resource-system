#pragma once

#include <cstdint>
#include <string>

namespace convert {

// extras of the model root of a skinned model or animation library: role
// root and the format version.
std::string RootNodeExtras();

// extras of a joint: its bone tag (format.md 4.3).
std::string JointNodeExtras(int32_t boneId);

}
