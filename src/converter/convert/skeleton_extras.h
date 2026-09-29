#pragma once

#include <cstdint>
#include <string>

namespace convert {

// extras of the model root of a skinned model or animation library: role
// root and the format version.
std::string RootNodeExtras();

// extras of the root of an animation library whose vanilla file is an ANPK
// package: RootNodeExtras and floatKeys (format.md 12.4).
std::string FloatKeysRootExtras();

// extras of a joint: its bone tag (format.md 4.3).
std::string JointNodeExtras(int32_t boneId);

// The note for a joint whose frame matrix has shear or mirroring, which
// SetJointTransform drops (format.md 5.2).
std::string JointTransformNote(const std::string& jointName);

}
