#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace convert {

// GTA data a DFF stores for a joint besides its bone tag (format.md 6.3).
struct JointData {
    // The flag and pad words of the joint's inverse bind matrix.
    std::array<uint32_t, 4> inverseBindWords{};
    // On the joint that carries the HAnim hierarchy: its flags and key frame
    // size.
    uint32_t hierarchyFlags = 0;
    int32_t keyFrameSize = 36;
};

// extras of the model root of a skinned model or animation library: role
// root and the format version.
std::string RootNodeExtras();

// extras of the root of an animation library whose vanilla file is an ANPK
// package: RootNodeExtras and floatKeys (format.md 12.4).
std::string FloatKeysRootExtras();

// extras of a joint: its bone tag (format.md 6.3).
std::string JointNodeExtras(int32_t boneId);

// extras of a joint of a skinned model: its bone tag and the joint data
// that differ from the defaults.
std::string JointNodeExtras(int32_t boneId, const JointData& data);

// The note for a joint whose frame matrix has shear or mirroring, which
// SetJointTransform drops (format.md 5.2).
std::string JointTransformNote(const std::string& jointName);

}
