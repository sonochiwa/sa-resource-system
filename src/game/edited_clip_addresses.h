#pragma once

#include <cstddef>
#include <cstdint>

namespace game {

constexpr size_t kEditedClipHierarchy = 0x14;
constexpr size_t kEditedClipNameHash = 0;
constexpr size_t kEditedClipSequenceBinding = 0;
constexpr size_t kEditedClipTime = 0x20;
constexpr uint16_t kEditedClipPlayCommand = 0x0605;
constexpr uint16_t kEditedClipClearCommand = 0x0687;
constexpr uint8_t kEditedClipInteger = 1;
constexpr uint8_t kEditedClipFloat = 6;
constexpr uint8_t kEditedClipText = 14;
constexpr int16_t kEditedClipBone = 23;
constexpr float kEditedClipRotationScale = 4096.0f;

}  // namespace game
